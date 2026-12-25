#include "app/online_ui.hpp"

#include "app/audio.hpp"
#include "app/debug_ui.hpp"
#include "app/game_ui.hpp"
#include "app/game_ui_state.hpp"
#include "app/input_driver.hpp"
#include "app/move_list_data.hpp"
#include "app/renderer.hpp"
#include "app/ui_theme.hpp"
#include "app/updater.hpp"
#include "app/version.hpp"
#include "net/crypto.hpp"
#include "sim/character.hpp"
#include "sim/rules.hpp"
#include "sim/stage.hpp"

#include <SDL3/SDL.h>
#include <imgui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace edgecase::app {

namespace {

void wipe_password_buf(char* buf, std::size_t n) noexcept {
    secure_wipe_char_buffer(buf, n);
}

void reset_presentation_to_defaults(LabUiState& ui) noexcept {
    sanitize_local_color_slots(ui.frontend.local_color_slots);
    ui.online.presentation = MatchPresentationMeta{};
    ui.online.presentation.color_slots = ui.frontend.local_color_slots;
    ui.highlights.player_color_slots = ui.frontend.local_color_slots;
}

[[nodiscard]] const char* stage_label(const ContentMetadata& meta, uint8_t stage_id) noexcept {
    const std::size_t idx = std::min<std::size_t>(stage_id, sim::kStageCount - 1u);
    return meta.stage_names[idx].c_str();
}

[[nodiscard]] const char* character_label(const ContentMetadata& meta, uint8_t char_id) noexcept {
    const std::size_t idx = std::min<std::size_t>(char_id, sim::kCharacterCount - 1u);
    return meta.character_names[idx].c_str();
}

[[nodiscard]] std::string format_win_pct(uint32_t wins, uint32_t losses, uint32_t draws) {
    const uint32_t total = wins + losses + draws;
    if (total == 0u) {
        return "--";
    }
    const double pct = (100.0 * static_cast<double>(wins)) / static_cast<double>(total);
    char buf[16]{};
    std::snprintf(buf, sizeof(buf), "%.0f%%", pct);
    return std::string(buf);
}

void draw_update_banner_block(LabUiState& ui) {
    auto& oc = ui.online.client;
    const UpdateStatusSnapshot upd = ui.updater.snapshot();
    if (upd.phase == UpdaterPhase::ReadyToRestart) {
        ui.request_update_restart = true;
    }
    const bool proto_mismatch =
        (oc.last_error_code() == net::ErrorCode::ProtocolMismatch) ||
        (upd.checked_once && upd.manifest.protocol_version > net::kProtocolVersion);
    const bool show_update_banner =
        proto_mismatch ||
        upd.phase == UpdaterPhase::UpdateAvailable ||
        upd.phase == UpdaterPhase::Downloading ||
        upd.phase == UpdaterPhase::Verifying ||
        upd.phase == UpdaterPhase::Staging ||
        upd.phase == UpdaterPhase::ReadyToRestart ||
        (upd.phase == UpdaterPhase::Error && upd.manual_check) ||
        (upd.phase == UpdaterPhase::UpToDate && upd.manual_check);

    if (!show_update_banner) {
        return;
    }

    ImGui::PushStyleColor(
        ImGuiCol_ChildBg,
        ui::to_imvec4(proto_mismatch ? ui::rgba_hex(0x2E1818u) : ui::rgba_hex(0x241D12u)));
    ImGui::PushStyleColor(
        ImGuiCol_Border,
        ui::to_imvec4(proto_mismatch ? ui::kStatusDanger : ui::kAccentAmber));
    if (ImGui::BeginChild(
            "##EdgecaseUpdateBanner",
            ImVec2(0.0f, 0.0f),
            ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY)) {
        if (upd.phase == UpdaterPhase::UpToDate && !proto_mismatch) {
            ui::badge_pill("UP TO DATE", ui::rgba_hex(0x13261Bu), ui::kStatusSuccess, &ui.fonts, true);
            ImGui::SameLine(0.0f, 8.0f);
            ImGui::TextColored(
                ui::to_imvec4(ui::kTextPrimary),
                "You are running the latest version (v%.*s).",
                static_cast<int>(current_app_version().size()), current_app_version().data());
        } else if (upd.phase == UpdaterPhase::Error) {
            ui::badge_pill("UPDATE ERROR", ui::kStatusDanger, ui::kBgVoid, &ui.fonts, true);
            ImGui::SameLine(0.0f, 8.0f);
            ImGui::TextColored(ui::to_imvec4(ui::kTextPrimary), "%s", upd.error_message.c_str());
            if (!upd.manifest.release_url.empty()) {
                ImGui::SameLine(0.0f, 10.0f);
                if (ui::ghost_button("Open Releases", ImVec2(0.0f, 0.0f), true)) {
                    (void)SDL_OpenURL(upd.manifest.release_url.c_str());
                }
            }
        } else if (upd.phase == UpdaterPhase::Downloading ||
                   upd.phase == UpdaterPhase::Verifying ||
                   upd.phase == UpdaterPhase::Staging ||
                   upd.phase == UpdaterPhase::ReadyToRestart) {
            ui::badge_pill("UPDATING", ui::kAccentOrange, ui::kBgVoid, &ui.fonts, true);
            ImGui::SameLine(0.0f, 8.0f);
            const char* phase_lbl = "Downloading update...";
            if (upd.phase == UpdaterPhase::Verifying) phase_lbl = "Verifying SHA-256 signature...";
            else if (upd.phase == UpdaterPhase::Staging) phase_lbl = "Staging update package...";
            else if (upd.phase == UpdaterPhase::ReadyToRestart) phase_lbl = "Restarting Edgecase...";
            ImGui::TextColored(ui::to_imvec4(ui::kTextPrimary), "%s", phase_lbl);

            const float frac = (upd.bytes_total > 0u)
                                   ? std::clamp(
                                         static_cast<float>(upd.bytes_downloaded) /
                                             static_cast<float>(upd.bytes_total),
                                         0.0f, 1.0f)
                                   : 0.0f;
            char prog_lbl[64]{};
            if (upd.bytes_total > 0u) {
                const double dl_mb = static_cast<double>(upd.bytes_downloaded) / (1024.0 * 1024.0);
                const double tot_mb = static_cast<double>(upd.bytes_total) / (1024.0 * 1024.0);
                std::snprintf(prog_lbl, sizeof(prog_lbl), "%.2f / %.2f MB", dl_mb, tot_mb);
            }
            ImGui::ProgressBar(frac, ImVec2(-1.0f, 16.0f), prog_lbl[0] ? prog_lbl : nullptr);
        } else {
            if (proto_mismatch) {
                ui::badge_pill("UPDATE REQUIRED", ui::kStatusDanger, ui::kBgVoid, &ui.fonts, true);
            } else {
                ui::badge_pill("UPDATE AVAILABLE", ui::kAccentAmber, ui::kBgVoid, &ui.fonts, true);
            }
            ImGui::SameLine(0.0f, 8.0f);
            if (upd.phase == UpdaterPhase::UpdateAvailable) {
                ImGui::TextColored(
                    ui::to_imvec4(ui::kTextPrimary),
                    "v%.*s -> v%s%s",
                    static_cast<int>(current_app_version().size()), current_app_version().data(),
                    upd.manifest.version_str.c_str(),
                    proto_mismatch ? " (Required for online play)" : "");
                if (upd.apply_mode == UpdateApplyMode::SelfReplace && upd.manifest.has_platform_artifact) {
                    ImGui::SameLine(0.0f, 12.0f);
                    if (ui::primary_button("Update & Restart", ImVec2(0.0f, 0.0f), true)) {
                        ui.updater.start_download_and_stage();
                    }
                } else if (!upd.manifest.release_url.empty()) {
                    ImGui::SameLine(0.0f, 12.0f);
                    if (ui::primary_button("Download Release", ImVec2(0.0f, 0.0f), true)) {
                        (void)SDL_OpenURL(upd.manifest.release_url.c_str());
                    }
                    if (!upd.apply_mode_reason.empty() && ImGui::IsItemHovered()) {
                        ImGui::SetTooltip("%s", upd.apply_mode_reason.c_str());
                    }
                }
                if (!upd.manifest.notes.empty()) {
                    ImGui::TextColored(ui::to_imvec4(ui::kTextSecondary), "%s", upd.manifest.notes.c_str());
                }
            } else {
                ImGui::TextColored(
                    ui::to_imvec4(ui::kTextPrimary),
                    "Client update required for online play (protocol mismatch).");
                ImGui::SameLine(0.0f, 10.0f);
                if (ui::primary_button("Check Updates##ProtoChk", ImVec2(0.0f, 0.0f), true)) {
                    ui.updater.start_check(true);
                }
            }
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor(2);
    ImGui::Spacing();
}

void draw_match_results_overlay(
    SessionController& session,
    InputDriver& input,
    LabUiState& ui,
    uint64_t now_ms) {
    const MatchResult& mr = session.match_result();
    if (!mr.match_over || mr.dismissed) {
        return;
    }

    const ImGuiIO& io = ImGui::GetIO();
    const float disp_w = io.DisplaySize.x;
    const float disp_h = io.DisplaySize.y;
    const UiPlayfieldRect pf = resolve_playfield_rect(ui.ui_viewport, disp_w, disp_h);
    const float win_w = std::min(980.0f, std::max(540.0f, pf.w - 32.0f));

    ImGui::GetBackgroundDrawList()->AddRectFilled(
        ImVec2(0.0f, 0.0f), ImVec2(disp_w, disp_h),
        ui::to_col32(ui::kBgVoid.with_alpha(0.62f)));

    ImGui::SetNextWindowPos(
        ImVec2(pf.x + pf.w * 0.5f, pf.y + pf.h * 0.5f),
        ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(win_w, 0.0f), ImGuiCond_Always);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f, 18.0f));
    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings;

    if (ui.frontend.focus_tracker.reset_results) {
        ImGui::SetNextWindowFocus();
    }
    if (ImGui::Begin("##EdgecaseMatchResults", nullptr, flags)) {
        const ImVec2 wpos = ImGui::GetWindowPos();
        const ImVec2 wsz = ImGui::GetWindowSize();
        const bool is_draw = (mr.winner_slot == net::kDrawWinnerSlot);
        ui::UiColor top_accent = ui::kAccentAmber;
        if (!is_draw && mr.winner_slot < sim::kMaxPlayers) {
            const uint8_t cslot = static_cast<uint8_t>(ui.highlights.player_color_slots[mr.winner_slot] % sim::kMaxPlayers);
            const auto acc = player_accent_color(cslot);
            top_accent = ui::UiColor{acc[0], acc[1], acc[2], 1.0f};
        }
        ui::draw_chamfer_panel(
            ImGui::GetWindowDrawList(),
            wpos, ImVec2(wpos.x + wsz.x, wpos.y + wsz.y),
            ui::kBgPanel.with_alpha(0.96f),
            top_accent.with_alpha(0.75f),
            16.0f, 0.0f, 16.0f, 0.0f,
            ui::UiColor{0.0f, 0.0f, 0.0f, 0.0f}, 0.0f,
            top_accent, 4.0f);

        const bool is_online = (session.mode() == SessionMode::OnlineMatch);
        const bool is_ranked_match = is_online && (ui.online.client.active_match().ranked != 0u);
        const net::MatchRatedMsg* rated =
            is_online
                ? ui.online.client.match_rated_for(
                      ui.online.client.active_match().room_id,
                      ui.online.client.active_match().match_id)
                : nullptr;

        ui::badge_pill(
            is_ranked_match ? "RANKED MATCH COMPLETE"
                            : (is_online ? "ONLINE MATCH COMPLETE" : "MATCH COMPLETE"),
            ui::kAccentOrange, ui::kBgVoid, &ui.fonts);
        if (is_ranked_match) {
            ImGui::SameLine(0.0f, 8.0f);
            if (rated == nullptr) {
                ui::badge_pill("VERIFYING ELO...", ui::kAccentAmber, ui::kBgVoid, &ui.fonts, true);
            } else if (rated->consensus_ok != 0u) {
                ui::badge_pill("ELO VERIFIED", ui::rgba_hex(0x13261Bu), ui::kStatusSuccess, &ui.fonts, true);
            } else {
                ui::badge_pill("MATCH UNVERIFIED", ui::kDangerBg, ui::kDangerText, &ui.fonts, true);
            }
        }
        ImGui::Spacing();

        std::string headline;
        if (is_draw) {
            headline = "DRAW  -  DOUBLE K.O.!";
        } else if (mr.winner_slot < sim::kMaxPlayers) {
            if (ui.online.presentation.use_player_names &&
                !ui.online.presentation.player_names[mr.winner_slot].empty()) {
                headline = ui.online.presentation.player_names[mr.winner_slot] + " WINS!";
            } else {
                const uint8_t win_cpu =
                    (session.mode() == SessionMode::LocalVersus) ? session.cpu_level(mr.winner_slot) : 0u;
                headline = (win_cpu > 0u)
                               ? (format_local_slot_label(mr.winner_slot, win_cpu, false) + " WINS!")
                               : ("PLAYER " + std::to_string(static_cast<unsigned>(mr.winner_slot + 1u)) + " WINS!");
            }
        }
        {
            ui::ScopedFont tf(ui.fonts.title);
            ImGui::TextColored(ui::to_imvec4(top_accent), "%s", headline.c_str());
        }

        ImGui::Spacing();
        if (ui::begin_cyber_panel("##ResultsStandingsCard", "FINAL STANDINGS", ImVec2(0.0f, 0.0f), &ui.fonts, 10.0f, top_accent)) {
            std::vector<uint8_t> order;
            const uint8_t pcount = std::min<uint8_t>(mr.player_count, static_cast<uint8_t>(sim::kMaxPlayers));
            for (uint8_t i = 0u; i < pcount; ++i) {
                order.push_back(i);
            }
            std::sort(order.begin(), order.end(), [&](uint8_t a, uint8_t b) {
                if (mr.placement[a] != mr.placement[b]) {
                    return mr.placement[a] < mr.placement[b];
                }
                return a < b;
            });

            if (ImGui::BeginTable("##StandingsTbl", 11, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH)) {
                ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, 30.0f);
                ImGui::TableSetupColumn("Player", ImGuiTableColumnFlags_WidthStretch, 1.2f);
                ImGui::TableSetupColumn("Fighter", ImGuiTableColumnFlags_WidthFixed, 108.0f);
                ImGui::TableSetupColumn("KOs", ImGuiTableColumnFlags_WidthFixed, 38.0f);
                ImGui::TableSetupColumn("Falls", ImGuiTableColumnFlags_WidthFixed, 42.0f);
                ImGui::TableSetupColumn("SDs", ImGuiTableColumnFlags_WidthFixed, 38.0f);
                ImGui::TableSetupColumn("Dealt", ImGuiTableColumnFlags_WidthFixed, 54.0f);
                ImGui::TableSetupColumn("Taken", ImGuiTableColumnFlags_WidthFixed, 54.0f);
                ImGui::TableSetupColumn("Peak %", ImGuiTableColumnFlags_WidthFixed, 56.0f);
                ImGui::TableSetupColumn("Stk", ImGuiTableColumnFlags_WidthFixed, 34.0f);
                ImGui::TableSetupColumn("ELO", ImGuiTableColumnFlags_WidthFixed, 120.0f);
                ImGui::TableHeadersRow();

                for (uint8_t slot : order) {
                    ImGui::TableNextRow();
                    const uint8_t cslot = static_cast<uint8_t>(ui.highlights.player_color_slots[slot] % sim::kMaxPlayers);
                    const auto acc = player_accent_color(cslot);
                    const ImVec4 acc_v4(acc[0], acc[1], acc[2], 1.0f);

                    ImGui::TableSetColumnIndex(0);
                    {
                        ui::ScopedFont mf(ui.fonts.mono);
                        ImGui::TextColored(
                            ui::to_imvec4(mr.placement[slot] == 1u ? ui::kAccentAmber : ui::kTextSecondary),
                            "#%u", static_cast<unsigned>(mr.placement[slot]));
                    }

                    ImGui::TableSetColumnIndex(1);
                    if (ui.online.presentation.use_player_names &&
                        !ui.online.presentation.player_names[slot].empty()) {
                        ImGui::TextColored(acc_v4, "%s", ui.online.presentation.player_names[slot].c_str());
                    } else {
                        const uint8_t sl_cpu =
                            (session.mode() == SessionMode::LocalVersus) ? session.cpu_level(slot) : 0u;
                        const std::string sl_lbl = format_local_slot_label(slot, sl_cpu, false);
                        ImGui::TextColored(acc_v4, "%s", sl_lbl.c_str());
                    }

                    ImGui::TableSetColumnIndex(2);
                    const sim::CharacterId fcid = mr.characters[slot];
                    draw_fighter_portrait_widget(fcid, 20.0f, 20.0f, ui, false);
                    ImGui::SameLine(0.0f, 6.0f);
                    ImGui::TextUnformatted(character_label(ui.content_meta, static_cast<uint8_t>(fcid)));

                    ImGui::TableSetColumnIndex(3);
                    {
                        ui::ScopedFont mf(ui.fonts.mono);
                        ImGui::TextColored(ui::to_imvec4(ui::kStatusSuccess), "%u", static_cast<unsigned>(mr.kos[slot]));
                    }

                    ImGui::TableSetColumnIndex(4);
                    {
                        ui::ScopedFont mf(ui.fonts.mono);
                        ImGui::Text("%u", static_cast<unsigned>(mr.falls[slot]));
                    }

                    ImGui::TableSetColumnIndex(5);
                    {
                        ui::ScopedFont mf(ui.fonts.mono);
                        ImGui::TextColored(
                            ui::to_imvec4(mr.self_destructs[slot] > 0u ? ui::kStatusDanger : ui::kTextMuted),
                            "%u", static_cast<unsigned>(mr.self_destructs[slot]));
                    }

                    ImGui::TableSetColumnIndex(6);
                    {
                        ui::ScopedFont mf(ui.fonts.mono);
                        const uint32_t dealt_pct = (static_cast<uint32_t>(mr.damage_dealt_x10[slot]) + 5u) / 10u;
                        ImGui::Text("%u%%", dealt_pct);
                    }

                    ImGui::TableSetColumnIndex(7);
                    {
                        ui::ScopedFont mf(ui.fonts.mono);
                        const uint32_t taken_pct = (static_cast<uint32_t>(mr.damage_taken_x10[slot]) + 5u) / 10u;
                        ImGui::Text("%u%%", taken_pct);
                    }

                    ImGui::TableSetColumnIndex(8);
                    {
                        ui::ScopedFont mf(ui.fonts.mono);
                        const uint32_t peak_pct = (static_cast<uint32_t>(mr.peak_damage_x10[slot]) + 5u) / 10u;
                        ImGui::TextColored(
                            ui::to_imvec4(peak_pct >= 120u ? ui::kAccentAmber : ui::kTextSecondary),
                            "%u%%", peak_pct);
                    }

                    ImGui::TableSetColumnIndex(9);
                    {
                        ui::ScopedFont mf(ui.fonts.mono);
                        ImGui::Text("%u", static_cast<unsigned>(mr.remaining_stocks[slot]));
                    }

                    ImGui::TableSetColumnIndex(10);
                    {
                        ui::ScopedFont mf(ui.fonts.mono);
                        if (!is_ranked_match) {
                            ImGui::TextColored(ui::to_imvec4(ui::kTextMuted), "Unranked");
                        } else if (rated == nullptr) {
                            ImGui::TextColored(ui::to_imvec4(ui::kAccentAmber), "Verifying...");
                        } else if (rated->consensus_ok == 0u) {
                            ImGui::TextColored(ui::to_imvec4(ui::kStatusDanger), "Unverified");
                        } else {
                            const net::MatchRatedSlot* rslot = nullptr;
                            for (uint8_t si = 0u; si < rated->slot_count && si < sim::kMaxPlayers; ++si) {
                                if (rated->slots[si].slot_index == slot) {
                                    rslot = &rated->slots[si];
                                    break;
                                }
                            }
                            if (rslot == nullptr) {
                                ImGui::TextColored(ui::to_imvec4(ui::kTextMuted), "Unranked");
                            } else {
                                const ui::UiColor dcol =
                                    (rslot->elo_delta > 0)
                                        ? ui::kStatusSuccess
                                        : (rslot->elo_delta < 0 ? ui::kStatusDanger : ui::kTextSecondary);
                                ImGui::TextColored(
                                    ui::to_imvec4(dcol),
                                    "%d -> %d (%+d)",
                                    rslot->elo_before,
                                    rslot->elo_after,
                                    static_cast<int>(rslot->elo_delta));
                            }
                        }
                    }
                }
                ImGui::EndTable();
            }
        }
        ui::end_cyber_panel();

        // Match Callouts strip (deterministic medals)
        const std::vector<MatchCalloutBadge> callouts = compute_match_callouts(
            mr, ui.online.presentation.player_names, ui.online.presentation.use_player_names);
        if (!callouts.empty()) {
            ImGui::Spacing();
            if (ui::begin_cyber_panel("##ResultsCalloutsCard", "MATCH CALLOUTS", ImVec2(0.0f, 0.0f), &ui.fonts, 8.0f, ui::kAccentAmber)) {
                for (std::size_t ci = 0u; ci < callouts.size(); ++ci) {
                    const MatchCalloutBadge& b = callouts[ci];
                    const uint8_t bcol_slot = static_cast<uint8_t>(
                        ui.highlights.player_color_slots[b.player_slot % sim::kMaxPlayers] % sim::kMaxPlayers);
                    const auto bacc = player_accent_color(bcol_slot);
                    const ui::UiColor bcol{bacc[0], bacc[1], bacc[2], 1.0f};
                    if (ci > 0u && (ci % 3u) != 0u) {
                        ImGui::SameLine(0.0f, 10.0f);
                    }
                    ui::badge_pill(b.title.c_str(), bcol.with_alpha(0.18f), bcol, &ui.fonts, true, false);
                    if (ImGui::IsItemHovered()) {
                        ImGui::SetTooltip("%s", b.detail.c_str());
                    }
                    ImGui::SameLine(0.0f, 5.0f);
                    {
                        ui::ScopedFont mf(ui.fonts.mono);
                        ImGui::TextColored(ui::to_imvec4(ui::kTextSecondary), "%s", b.detail.c_str());
                    }
                }
            }
            ui::end_cyber_panel();
        }

        // Chronological KO Feed / Elimination Log
        if (mr.ko_log_count > 0u) {
            ImGui::Spacing();
            if (ui::begin_cyber_panel("##ResultsKoFeedCard", "KO BREAKDOWN", ImVec2(0.0f, 0.0f), &ui.fonts, 8.0f, top_accent)) {
                const float feed_h = std::min(126.0f, 22.0f * static_cast<float>(mr.ko_log_count) + 12.0f);
                ImGui::PushStyleColor(ImGuiCol_ChildBg, ui::to_imvec4(ui::kBgVoid.with_alpha(0.70f)));
                if (ImGui::BeginChild("##KoFeedScroll", ImVec2(0.0f, feed_h), ImGuiChildFlags_Borders)) {
                    ui::ScopedFont mf(ui.fonts.mono);
                    const uint8_t cnt = std::min<uint8_t>(mr.ko_log_count, static_cast<uint8_t>(sim::kMaxKoEvents));
                    for (uint8_t ei = 0u; ei < cnt; ++ei) {
                        const sim::KoEvent& ev = mr.ko_log[ei];
                        const bool is_sd = ((ev.flags & 0x01u) != 0u || ev.killer_slot < 0);
                        const std::string line = format_ko_feed_line(
                            ev, mr, ui.online.presentation.player_names, ui.online.presentation.use_player_names);
                        ImGui::TextColored(
                            ui::to_imvec4(is_sd ? ui::kStatusDanger : ui::kTextPrimary),
                            "%s", line.c_str());
                    }
                }
                ImGui::EndChild();
                ImGui::PopStyleColor();
            }
            ui::end_cyber_panel();
        }

        if (is_online) {
            const auto rstats = session.rollback_stats();
            ImGui::Spacing();
            {
                ui::ScopedFont mf(ui.fonts.mono);
                ImGui::TextColored(
                    ui::to_imvec4(ui::kTextSecondary),
                    "Ping %ums  |  Rollbacks %llu  |",
                    ui.online.client.ping_ms(),
                    static_cast<unsigned long long>(rstats.rollback_count));
                ImGui::SameLine(0.0f, 6.0f);
                ImGui::TextColored(
                    ui::to_imvec4(rstats.desync_count == 0u ? ui::kStatusSuccess : ui::kStatusDanger),
                    "Desyncs %llu",
                    static_cast<unsigned long long>(rstats.desync_count));
            }
            ImGui::Spacing();
            if (ui::cyber_button("RETURN TO LOBBY##ResLob", ImVec2(196.0f, 40.0f), ui::CyberButtonStyle::Primary, &ui.fonts)) {
                reset_potg_for_new_match(ui);
                session.end_online_match();
                reset_presentation_to_defaults(ui);
                ui.online.client.return_to_lobby(now_ms);
                enter_online_screen(ui.frontend, ui.online.modal_open);
                ui.online.match_end_reported = false;
                ui.online.leaderboard_fetched = false;
                ui.online.profile_fetched = false;
            }
            if (ui.frontend.focus_tracker.reset_results) {
                ImGui::SetItemDefaultFocus();
            }
            if (ui.potg_recorder.has_highlight() &&
                !should_abort_online_potg(session.mode(), ui.online.client.state())) {
                ImGui::SameLine(0.0f, 10.0f);
                if (ui::cyber_button("REPLAY POTG##ResPotgOn", ImVec2(146.0f, 40.0f), ui::CyberButtonStyle::Secondary, &ui.fonts)) {
                    ui.potg_replay_requested = true;
                }
            }
            ImGui::SameLine(0.0f, 10.0f);
            if (ui::cyber_button("LEAVE ROOM##ResLeave", ImVec2(146.0f, 40.0f), ui::CyberButtonStyle::Secondary, &ui.fonts)) {
                leave_online_match_to_hub(session, ui, now_ms);
            }
            ImGui::SameLine(0.0f, 10.0f);
            if (ui::cyber_button("MAIN MENU##ResMainOn", ImVec2(142.0f, 40.0f), ui::CyberButtonStyle::Danger, &ui.fonts)) {
                reset_potg_for_new_match(ui);
                session.end_online_match();
                reset_presentation_to_defaults(ui);
                ui.online.client.leave_room(now_ms);
                leave_online_screen(ui.frontend, ui.online.modal_open);
                ui.show_lab_drawer = false;
                ui.online.match_end_reported = false;
                ui.online.leaderboard_fetched = false;
                ui.online.profile_fetched = false;
            }
        } else {
            ImGui::Spacing();
            if (ui::cyber_button("REMATCH##ResRematch", ImVec2(170.0f, 40.0f), ui::CyberButtonStyle::Primary, &ui.fonts)) {
                reset_potg_for_new_match(ui);
                session.reset_match(session.mode(), session.player_count(), session.starting_stocks());
                session.set_paused(false);
                ui.frontend.pause_menu_open = false;
                ui.hud_impact.reset();
                ui.callout_splash.clear();
            }
            if (ui.frontend.focus_tracker.reset_results) {
                ImGui::SetItemDefaultFocus();
            }
            ImGui::SameLine(0.0f, 10.0f);
            if (ui::cyber_button("CHANGE FIGHTERS##ResSetup", ImVec2(178.0f, 40.0f), ui::CyberButtonStyle::Secondary, &ui.fonts)) {
                session.dismiss_local_match_result();
                enter_local_setup_screen(session, input, ui);
            }
            if (ui.potg_recorder.has_highlight()) {
                ImGui::SameLine(0.0f, 10.0f);
                if (ui::cyber_button("REPLAY POTG##ResPotgLoc", ImVec2(146.0f, 40.0f), ui::CyberButtonStyle::Secondary, &ui.fonts)) {
                    ui.potg_replay_requested = true;
                }
            }
            ImGui::SameLine(0.0f, 10.0f);
            if (ui::cyber_button("MAIN MENU##ResMainLoc", ImVec2(142.0f, 40.0f), ui::CyberButtonStyle::Danger, &ui.fonts)) {
                reset_potg_for_new_match(ui);
                session.dismiss_local_match_result();
                session.set_paused(false);
                ui.frontend.pause_menu_open = false;
                ui.show_lab_drawer = false;
                ui.frontend.screen = FrontEndScreen::Title;
            }
        }
        ImGui::Spacing();
        {
            ui::ScopedFont mf(ui.fonts.mono);
            ImGui::TextColored(ui::to_imvec4(ui::kTextMuted), "%s", "[A] Confirm   [D-Pad] Select Action");
        }
    }
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);
}

void draw_auth_gate_view(
    SessionController& session,
    LabUiState& ui,
    uint64_t now_ms,
    uint64_t active_rchk) {
    auto& oc = ui.online.client;
    const net::OnlineClientState cstate = oc.state();
    const ImGuiIO& io = ImGui::GetIO();
    const float disp_w = io.DisplaySize.x;
    const float disp_h = io.DisplaySize.y;
    const UiPlayfieldRect pf = resolve_playfield_rect(ui.ui_viewport, disp_w, disp_h);

    const float gate_w = std::min(548.0f, std::max(400.0f, pf.w - 40.0f));
    ImGui::SetNextWindowPos(
        ImVec2(pf.x + pf.w * 0.5f, pf.y + pf.h * 0.5f),
        ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(gate_w, 0.0f), ImGuiCond_Always);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(22.0f, 20.0f));

    const ImGuiWindowFlags mflags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;

    if (ui.frontend.focus_tracker.reset_online) {
        ImGui::SetNextWindowFocus();
    }
    if (ImGui::Begin("##EdgecaseOnlineAuthGate", nullptr, mflags)) {
        const ImVec2 wpos = ImGui::GetWindowPos();
        const ImVec2 wsz = ImGui::GetWindowSize();
        ui::draw_chamfer_panel(
            ImGui::GetWindowDrawList(),
            wpos, ImVec2(wpos.x + wsz.x, wpos.y + wsz.y),
            ui::kBgPanel.with_alpha(0.96f),
            ui::kBorderStrong.with_alpha(0.88f),
            16.0f, 0.0f, 16.0f, 0.0f,
            ui::UiColor{0.0f, 0.0f, 0.0f, 0.0f}, 0.0f,
            ui::kAccentOrange, 3.5f);

        // Header Row
        const float hdr_y = ImGui::GetCursorPosY();
        {
            ui::ScopedFont tf(ui.fonts.title);
            ImGui::TextColored(ui::to_imvec4(ui::kTextPrimary), "EDGECASE ONLINE");
        }
        const float back_w = 104.0f;
        const float back_x = std::max(260.0f, wsz.x - ImGui::GetStyle().WindowPadding.x - back_w);
        ImGui::SameLine(back_x);
        ImGui::SetCursorPosY(hdr_y);
        if (ui::cyber_button("BACK##AuthBack", ImVec2(back_w, 34.0f), ui::CyberButtonStyle::Secondary, &ui.fonts)) {
            wipe_all_online_passwords(ui.online);
            if (cstate == net::OnlineClientState::Connecting) {
                oc.disconnect();
            }
            leave_online_screen(ui.frontend, ui.online.modal_open);
        }

        // Version + Update Check row (vertically aligned to frame height)
        {
            char vpill[32]{};
            std::snprintf(
                vpill, sizeof(vpill), "v%.*s",
                static_cast<int>(current_app_version().size()), current_app_version().data());
            ui::badge_pill(vpill, ui::kBgInput, ui::kTextSecondary, &ui.fonts, true, true);
        }
        ImGui::SameLine(0.0f, 8.0f);
        {
            const UpdateStatusSnapshot upd_hdr = ui.updater.snapshot();
            const bool upd_busy =
                upd_hdr.phase == UpdaterPhase::Checking ||
                upd_hdr.phase == UpdaterPhase::Downloading ||
                upd_hdr.phase == UpdaterPhase::Verifying ||
                upd_hdr.phase == UpdaterPhase::Staging ||
                upd_hdr.phase == UpdaterPhase::ReadyToRestart;
            ImGui::BeginDisabled(upd_busy);
            if (ui::ghost_button(
                    upd_hdr.phase == UpdaterPhase::Checking ? "Checking..." : "Check Updates",
                    ImVec2(0.0f, 0.0f), false)) {
                ui.updater.start_check(true);
            }
            ImGui::EndDisabled();
        }
        ImGui::Spacing();

        draw_update_banner_block(ui);

        if (!oc.last_error().empty()) {
            ui::status_banner("Error: " + oc.last_error());
            ImGui::Spacing();
        } else if (!ui.online.status_banner_msg.empty()) {
            ui::status_banner(ui.online.status_banner_msg);
            ImGui::Spacing();
        }

        if (cstate == net::OnlineClientState::Connecting) {
            if (ui::begin_cyber_panel("##AuthConnectingCard", "CONNECTING TO SERVER", ImVec2(0.0f, 0.0f), &ui.fonts, 10.0f, ui::kAccentAmber)) {
                ImGui::TextColored(
                    ui::to_imvec4(ui::kTextPrimary),
                    "Connecting to %s...",
                    ui.online.config.server_address.c_str());
                ImGui::Spacing();
                if (ui::cyber_button("CANCEL##AuthCancelConn", ImVec2(140.0f, 36.0f), ui::CyberButtonStyle::Danger, &ui.fonts)) {
                    oc.disconnect();
                }
            }
            ui::end_cyber_panel();
        } else {
            // Fast-path Quick Sign In if saved token exists for this server
            net::Bytes32 saved_tok{};
            if (has_saved_token_for_server(ui.online.config, saved_tok)) {
                char qbtn[80]{};
                std::snprintf(qbtn, sizeof(qbtn), "QUICK SIGN IN  -  %s##QuickSignIn", ui.online.config.auth_username.c_str());
                if (ui::cyber_button(
                        qbtn,
                        ImVec2(-1.0f, 52.0f),
                        ui::CyberButtonStyle::Primary,
                        &ui.fonts,
                        "RESUME SAVED ACCOUNT SESSION")) {
                    ui.online.status_banner_msg.clear();
                    wipe_password_buf(ui.online.auth_password, sizeof(ui.online.auth_password));
                    (void)oc.connect_with_token(
                        ui.online.config.server_address,
                        ui.online.config.auth_username,
                        saved_tok,
                        active_rchk,
                        now_ms);
                }
                ImGui::Spacing();
                {
                    ui::ScopedFont mf(ui.fonts.mono);
                    ImGui::TextColored(ui::to_imvec4(ui::kTextMuted), "OR SIGN IN / SWITCH ACCOUNT:");
                }
                ImGui::Spacing();
            }

            // 3-Way Segmented Mode Selector
            if (ui::toggle_pill("SIGN IN", ui.online.auth_mode == 0, false)) {
                ui.online.auth_mode = 0;
                ui.online.config.prefer_guest = false;
                ui.online.config_dirty = true;
            }
            ImGui::SameLine(0.0f, 6.0f);
            if (ui::toggle_pill("CREATE ACCOUNT", ui.online.auth_mode == 1, false)) {
                ui.online.auth_mode = 1;
                ui.online.config.prefer_guest = false;
                ui.online.config_dirty = true;
            }
            ImGui::SameLine(0.0f, 6.0f);
            if (ui::toggle_pill("PLAY AS GUEST", ui.online.auth_mode == 2, false)) {
                wipe_password_buf(ui.online.auth_password, sizeof(ui.online.auth_password));
                ui.online.auth_mode = 2;
                ui.online.config.prefer_guest = true;
                ui.online.config_dirty = true;
            }
            ImGui::Spacing();

            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10.0f, 7.0f));
            if (ui.online.auth_mode == 2) {
                char name_buf[32]{};
                std::snprintf(name_buf, sizeof(name_buf), "%s", ui.online.config.player_name.c_str());
                ImGui::TextColored(ui::to_imvec4(ui::kTextSecondary), "Display Name");
                ImGui::SetNextItemWidth(-1.0f);
                const bool enter_guest = ImGui::InputTextWithHint(
                    "##OnGuestName", "Choose a guest name...", name_buf, sizeof(name_buf),
                    ImGuiInputTextFlags_EnterReturnsTrue);
                if (std::strcmp(name_buf, ui.online.config.player_name.c_str()) != 0) {
                    ui.online.config.player_name = name_buf;
                    ui.online.config_dirty = true;
                }
                ImGui::PopStyleVar();
                ImGui::Spacing();
                ImGui::TextColored(
                    ui::to_imvec4(ui::kTextMuted),
                    "Guest sessions play Casual matches immediately (no password needed).");
                ImGui::Spacing();
                const bool guest_clicked = ui::cyber_button("CONNECT AS GUEST##GuestCta", ImVec2(-1.0f, 44.0f), ui::CyberButtonStyle::Primary, &ui.fonts);
                if (ui.frontend.focus_tracker.reset_online) {
                    ImGui::SetItemDefaultFocus();
                }
                if (enter_guest || guest_clicked) {
                    sanitize_online_config(ui.online.config);
                    ui.online.config_dirty = true;
                    ui.online.status_banner_msg.clear();
                    (void)oc.connect_guest(
                        ui.online.config.server_address,
                        ui.online.config.player_name,
                        active_rchk,
                        now_ms);
                }
            } else {
                char user_buf[net::kMaxPlayerNameLen + 1u]{};
                std::snprintf(user_buf, sizeof(user_buf), "%s", ui.online.auth_form_draft.username.c_str());
                ImGui::TextColored(ui::to_imvec4(ui::kTextSecondary), "Username");
                ImGui::SetNextItemWidth(-1.0f);
                if (ImGui::InputTextWithHint("##AuthUser", "Enter username...", user_buf, sizeof(user_buf))) {
                    ui.online.auth_form_draft.set_username(user_buf);
                }
                ImGui::Spacing();
                ImGui::TextColored(ui::to_imvec4(ui::kTextSecondary), "Password");
                ImGui::SetNextItemWidth(-1.0f);
                const bool enter_pw = ImGui::InputTextWithHint(
                    "##AuthPass", "Enter password...", ui.online.auth_password, sizeof(ui.online.auth_password),
                    ImGuiInputTextFlags_Password | ImGuiInputTextFlags_EnterReturnsTrue);
                ImGui::PopStyleVar();

                ImGui::Spacing();
                const char* cta_lbl = (ui.online.auth_mode == 0) ? "SIGN IN##AuthSubmit" : "CREATE ACCOUNT##AuthSubmit";
                const bool submit_clicked = ui::cyber_button(cta_lbl, ImVec2(-1.0f, 44.0f), ui::CyberButtonStyle::Primary, &ui.fonts);
                if (ui.frontend.focus_tracker.reset_online) {
                    ImGui::SetItemDefaultFocus();
                }
                if (enter_pw || submit_clicked) {
                    ui.online.status_banner_msg.clear();
                    std::string pw_copy(ui.online.auth_password);
                    wipe_password_buf(ui.online.auth_password, sizeof(ui.online.auth_password));
                    if (ui.online.auth_mode == 0) {
                        (void)oc.connect_login(
                            ui.online.config.server_address,
                            ui.online.auth_form_draft.username,
                            pw_copy,
                            active_rchk,
                            now_ms);
                    } else {
                        (void)oc.connect_register(
                            ui.online.config.server_address,
                            ui.online.auth_form_draft.username,
                            pw_copy,
                            active_rchk,
                            now_ms);
                    }
                    net::secure_wipe(pw_copy);
                }
            }

            // Collapsible Server Address Footer
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();
            {
                ImGui::AlignTextToFramePadding();
                ui::ScopedFont mf(ui.fonts.mono);
                ImGui::TextColored(
                    ui::to_imvec4(ui::kTextMuted),
                    "Server: %s",
                    ui.online.config.server_address.c_str());
            }
            ImGui::SameLine(0.0f, 10.0f);
            if (ui::ghost_button(ui.frontend.show_server_editor ? "Hide##SrvTog" : "Change##SrvTog", ImVec2(0.0f, 0.0f), false)) {
                ui.frontend.show_server_editor = !ui.frontend.show_server_editor;
            }
            if (ui.frontend.show_server_editor) {
                ImGui::Spacing();
                char srv_buf[100]{};
                std::snprintf(srv_buf, sizeof(srv_buf), "%s", ui.online.config.server_address.c_str());
                ImGui::SetNextItemWidth(260.0f);
                if (ImGui::InputText("Host:Port##OnSrv", srv_buf, sizeof(srv_buf))) {
                    ui.online.config.server_address = srv_buf;
                    ui.online.config.custom_server_address = true;
                    ui.online.config_dirty = true;
                }
                if (ui.online.config.custom_server_address &&
                    ui.online.config.server_address != EDGECASE_DEFAULT_SERVER) {
                    ImGui::SameLine(0.0f, 8.0f);
                    if (ui::ghost_button("Reset Default##SrvRst", ImVec2(0.0f, 0.0f), false)) {
                        ui.online.config.server_address = EDGECASE_DEFAULT_SERVER;
                        ui.online.config.custom_server_address = false;
                        ui.online.config_dirty = true;
                    }
                }
            }
        }
        (void)session;
    }
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);
}

void draw_leaderboard_tab(LabUiState& ui, uint64_t now_ms) {
    auto& oc = ui.online.client;
    const bool in_browser = (oc.state() == net::OnlineClientState::InBrowser);
    const float body_h = std::max(240.0f, ImGui::GetContentRegionAvail().y - 4.0f);

    if (ui::begin_cyber_panel("##LeaderboardPane", "GLOBAL LEADERBOARD", ImVec2(0.0f, body_h), &ui.fonts, 12.0f, ui::kAccentAmber)) {
        ImGui::BeginDisabled(!in_browser);
        if (ui::ghost_button("Refresh##LbRef", ImVec2(0.0f, 0.0f), false)) {
            oc.request_leaderboard(now_ms);
        }
        ImGui::EndDisabled();
        ImGui::SameLine(0.0f, 12.0f);
        {
            ImGui::AlignTextToFramePadding();
            ui::ScopedFont mf(ui.fonts.mono);
            ImGui::TextColored(
                ui::to_imvec4(ui::kTextMuted),
                "%u Ranked Accounts  (click any player to inspect profile)",
                oc.total_accounts());
        }
        ImGui::Spacing();

        const auto& entries = oc.leaderboard();
        const std::string self_lower =
            oc.is_guest() ? std::string{} : net::lowercase_ascii(oc.player_name());

        const float tbl_h = std::max(140.0f, ImGui::GetContentRegionAvail().y - 24.0f);
        if (ImGui::BeginTable(
                "##LeaderboardTbl", 6,
                ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_ScrollY,
                ImVec2(0.0f, tbl_h))) {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, 48.0f);
            ImGui::TableSetupColumn("Player", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("ELO", ImGuiTableColumnFlags_WidthFixed, 92.0f);
            ImGui::TableSetupColumn("W-L-D", ImGuiTableColumnFlags_WidthFixed, 108.0f);
            ImGui::TableSetupColumn("Win %", ImGuiTableColumnFlags_WidthFixed, 76.0f);
            ImGui::TableSetupColumn("Main", ImGuiTableColumnFlags_WidthFixed, 118.0f);
            ImGui::TableHeadersRow();

            for (const net::LeaderboardEntry& e : entries) {
                const bool is_self = !self_lower.empty() && (net::lowercase_ascii(e.username) == self_lower);
                ImGui::TableNextRow();
                if (is_self) {
                    ImGui::TableSetBgColor(
                        ImGuiTableBgTarget_RowBg1,
                        ui::to_col32(ui::kAccentAmber.with_alpha(0.14f)));
                }

                ImGui::TableSetColumnIndex(0);
                {
                    ui::ScopedFont mf(ui.fonts.mono);
                    const ui::UiColor rcol =
                        (e.rank == 1u) ? ui::kAccentAmber
                                       : (e.rank <= 3u ? ui::kAccentOrange : ui::kTextSecondary);
                    char rk_lbl[32]{};
                    std::snprintf(rk_lbl, sizeof(rk_lbl), "#%u##LbRow%u",
                                  static_cast<unsigned>(e.rank), static_cast<unsigned>(e.rank));
                    ImGui::PushStyleColor(ImGuiCol_Text, ui::to_imvec4(rcol));
                    if (ImGui::Selectable(rk_lbl, is_self, ImGuiSelectableFlags_SpanAllColumns)) {
                        std::snprintf(ui.online.profile_lookup, sizeof(ui.online.profile_lookup),
                                      "%s", e.username.c_str());
                        ui.online.browser_tab = 2;
                        ui.online.profile_fetched = true;
                        if (in_browser) {
                            oc.request_profile(e.username, now_ms);
                        }
                    }
                    ImGui::PopStyleColor();
                }

                ImGui::TableSetColumnIndex(1);
                ImGui::TextColored(
                    ui::to_imvec4(is_self ? ui::kAccentAmber : ui::kTextPrimary),
                    "%s%s", e.username.c_str(), is_self ? "  (You)" : "");

                ImGui::TableSetColumnIndex(2);
                {
                    ui::ScopedFont mf(ui.fonts.mono);
                    ImGui::TextColored(ui::to_imvec4(ui::kAccentAmber), "%d", e.elo);
                }

                ImGui::TableSetColumnIndex(3);
                {
                    ui::ScopedFont mf(ui.fonts.mono);
                    ImGui::Text("%u-%u-%u", e.wins, e.losses, e.draws);
                }

                ImGui::TableSetColumnIndex(4);
                {
                    ui::ScopedFont mf(ui.fonts.mono);
                    const std::string pct = format_win_pct(e.wins, e.losses, e.draws);
                    ImGui::TextUnformatted(pct.c_str());
                }

                ImGui::TableSetColumnIndex(5);
                ImGui::TextUnformatted(character_label(ui.content_meta, e.favorite_char));
            }
            ImGui::EndTable();
        }

        if (entries.empty()) {
            ImGui::TextColored(
                ui::to_imvec4(ui::kTextMuted),
                "No registered accounts yet - create an account and play a Ranked match!");
        }
    }
    ui::end_cyber_panel();
}

void draw_profile_tab(LabUiState& ui, uint64_t now_ms) {
    auto& oc = ui.online.client;
    const bool in_browser = (oc.state() == net::OnlineClientState::InBrowser);
    const float body_h = std::max(240.0f, ImGui::GetContentRegionAvail().y - 4.0f);

    if (ui::begin_cyber_panel("##ProfilePane", "PLAYER PROFILE & RECENT MATCHES", ImVec2(0.0f, body_h), &ui.fonts, 12.0f)) {
        ImGui::SetNextItemWidth(210.0f);
        const bool enter_lookup = ImGui::InputTextWithHint(
            "##ProfLookup", "Lookup username...", ui.online.profile_lookup, sizeof(ui.online.profile_lookup),
            ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::SameLine(0.0f, 8.0f);
        ImGui::BeginDisabled(!in_browser);
        if (enter_lookup || ui::primary_button("View##ProfView", ImVec2(72.0f, 0.0f), false)) {
            oc.request_profile(ui.online.profile_lookup, now_ms);
        }
        if (!oc.is_guest()) {
            ImGui::SameLine(0.0f, 8.0f);
            if (ui::ghost_button("My Profile", ImVec2(0.0f, 0.0f), false)) {
                std::snprintf(ui.online.profile_lookup, sizeof(ui.online.profile_lookup),
                              "%s", oc.player_name().c_str());
                oc.request_profile(oc.player_name(), now_ms);
            }
        }
        ImGui::SameLine(0.0f, 8.0f);
        if (ui::ghost_button("Refresh##ProfRef", ImVec2(0.0f, 0.0f), false)) {
            const std::string target = (ui.online.profile_lookup[0] != '\0')
                                           ? std::string(ui.online.profile_lookup)
                                           : (oc.is_guest() ? std::string{} : oc.player_name());
            if (!target.empty()) {
                oc.request_profile(target, now_ms);
            }
        }
        ImGui::EndDisabled();

        ImGui::Spacing();
        const net::ProfileRespMsg& prof = oc.profile();
        if (prof.found == 0u) {
            ImGui::TextColored(
                ui::to_imvec4(ui::kTextMuted),
                oc.is_guest()
                    ? "You are signed in as a Guest. Sign in with an account or look up a player above."
                    : "No profile loaded yet - enter a username above or click My Profile.");
        } else {
            if (ui::begin_card("##ProfileSummaryCard", nullptr, &ui.fonts)) {
                {
                    ui::ScopedFont hf(ui.fonts.heading);
                    ImGui::TextColored(ui::to_imvec4(ui::kTextPrimary), "%s", prof.username.c_str());
                }
                ImGui::SameLine(0.0f, 10.0f);
                char rank_pill[28]{};
                std::snprintf(rank_pill, sizeof(rank_pill), "RANK #%u", prof.rank);
                ui::badge_pill(rank_pill, ui::kAccentOrange, ui::kBgVoid, &ui.fonts, true);

                ImGui::SameLine(0.0f, 20.0f);
                {
                    ui::ScopedFont df(ui.fonts.display);
                    ImGui::TextColored(ui::to_imvec4(ui::kAccentAmber), "%d ELO", prof.elo);
                }

                {
                    ui::ScopedFont mf(ui.fonts.mono);
                    const std::string pct = format_win_pct(prof.wins, prof.losses, prof.draws);
                    ImGui::TextColored(
                        ui::to_imvec4(ui::kTextSecondary),
                        "Ranked Record: %uW - %uL - %uD  |  Win Rate: %s  |  Main: %s",
                        prof.wins, prof.losses, prof.draws,
                        pct.c_str(),
                        character_label(ui.content_meta, prof.favorite_char));
                }
            }
            ui::end_card();

            ImGui::Spacing();
            ui::section_label("RECENT MATCHES", &ui.fonts);
            const float tbl_h = std::max(100.0f, ImGui::GetContentRegionAvail().y - 10.0f);
            if (ImGui::BeginTable(
                    "##RecentMatchesTbl", 7,
                    ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_ScrollY,
                    ImVec2(0.0f, tbl_h))) {
                ImGui::TableSetupScrollFreeze(0, 1);
                ImGui::TableSetupColumn("Match", ImGuiTableColumnFlags_WidthFixed, 62.0f);
                ImGui::TableSetupColumn("Mode", ImGuiTableColumnFlags_WidthFixed, 76.0f);
                ImGui::TableSetupColumn("Place", ImGuiTableColumnFlags_WidthFixed, 64.0f);
                ImGui::TableSetupColumn("Stage", ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableSetupColumn("Fighter", ImGuiTableColumnFlags_WidthFixed, 96.0f);
                ImGui::TableSetupColumn("Winner", ImGuiTableColumnFlags_WidthFixed, 120.0f);
                ImGui::TableSetupColumn("ELO Delta", ImGuiTableColumnFlags_WidthFixed, 86.0f);
                ImGui::TableHeadersRow();

                for (const net::RecentMatchSummary& rm : prof.recent_matches) {
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    {
                        ui::ScopedFont mf(ui.fonts.mono);
                        ImGui::TextColored(ui::to_imvec4(ui::kTextMuted), "#%u", rm.match_seq);
                    }

                    ImGui::TableSetColumnIndex(1);
                    if (rm.ranked != 0u) {
                        ui::badge_pill("RANKED", ui::kAccentOrange, ui::kBgVoid, &ui.fonts, true);
                    } else {
                        ui::badge_pill("CASUAL", ui::kBgInput, ui::kTextMuted, &ui.fonts, true);
                    }

                    ImGui::TableSetColumnIndex(2);
                    {
                        ui::ScopedFont mf(ui.fonts.mono);
                        ImGui::TextColored(
                            ui::to_imvec4(rm.placement == 1u ? ui::kAccentAmber : ui::kTextSecondary),
                            "#%u / %u",
                            static_cast<unsigned>(rm.placement),
                            static_cast<unsigned>(rm.player_count));
                    }

                    ImGui::TableSetColumnIndex(3);
                    ImGui::TextUnformatted(stage_label(ui.content_meta, rm.stage_id));

                    ImGui::TableSetColumnIndex(4);
                    ImGui::TextUnformatted(character_label(ui.content_meta, rm.character_id));

                    ImGui::TableSetColumnIndex(5);
                    ImGui::TextUnformatted(rm.winner_name.c_str());

                    ImGui::TableSetColumnIndex(6);
                    {
                        ui::ScopedFont mf(ui.fonts.mono);
                        if (rm.ranked == 0u) {
                            ImGui::TextColored(ui::to_imvec4(ui::kTextMuted), "--");
                        } else {
                            const ui::UiColor dcol =
                                (rm.elo_delta > 0)
                                    ? ui::kStatusSuccess
                                    : (rm.elo_delta < 0 ? ui::kStatusDanger : ui::kTextSecondary);
                            ImGui::TextColored(ui::to_imvec4(dcol), "%+d", static_cast<int>(rm.elo_delta));
                        }
                    }
                }
                ImGui::EndTable();
            }

            if (prof.recent_matches.empty()) {
                ImGui::TextColored(ui::to_imvec4(ui::kTextMuted), "No completed matches recorded yet.");
            }
        }
    }
    ui::end_cyber_panel();
}

}  // namespace

uint64_t effective_online_rules_checksum(
    const SessionController& session,
    const OnlineUiState& online) noexcept {
    if (online.config.use_default_online_rules) {
        return sim::checksum_rules(sim::default_rules());
    }
    return sim::checksum_rules(session.rules());
}

void wipe_online_password_buffer(OnlineUiState& online) noexcept {
    wipe_password_buf(online.auth_password, sizeof(online.auth_password));
}

void wipe_all_online_passwords(OnlineUiState& online) noexcept {
    wipe_password_buf(online.auth_password, sizeof(online.auth_password));
    wipe_password_buf(online.join_password, sizeof(online.join_password));
    wipe_password_buf(online.create_password, sizeof(online.create_password));
    online.show_join_pw_prompt = false;
    online.pending_join_room_id = 0u;
}

void sync_online_client_and_session(
    SessionController& session,
    InputDriver& /*input*/,
    LabUiState& ui,
    uint64_t now_ms) {
    ui.online.client.set_rules_checksum(effective_online_rules_checksum(session, ui.online));
    ui.online.client.poll(now_ms);

    // 0a. Persist newly issued session token scoped strictly to config.server_address
    {
        std::string tok_user;
        net::Bytes32 tok_bytes{};
        if (ui.online.client.consume_issued_session_token(tok_user, tok_bytes)) {
            ui.online.config.auth_username = tok_user;
            ui.online.config.auth_token_hex = net::to_hex(tok_bytes.data(), tok_bytes.size());
            ui.online.config.auth_token_server = ui.online.config.server_address;
            ui.online.config.prefer_guest = false;
            ui.online.auth_form_draft.initialized = true;
            ui.online.auth_form_draft.set_username(tok_user);
            ui.online.config_dirty = true;
        }
    }

    if (ui.online.client.state() == net::OnlineClientState::Disconnected) {
        ui.online.leaderboard_fetched = false;
        ui.online.profile_fetched = false;
    }

    // 0b. Apply saved fighter & color preferences once on entering a new lobby
    if (ui.online.client.state() == net::OnlineClientState::InLobby) {
        const net::RoomSnapshotMsg& room = ui.online.client.current_room();
        if (room.room_id != 0u && room.room_id != ui.online.applied_prefs_room_id) {
            ui.online.applied_prefs_room_id = room.room_id;
            const uint8_t pref_char = static_cast<uint8_t>(std::clamp(
                ui.online.config.preferred_character, 0, static_cast<int>(sim::kCharacterCount) - 1));
            const uint8_t pref_col = static_cast<uint8_t>(std::clamp(
                ui.online.config.preferred_color, 0, static_cast<int>(sim::kMaxPlayers) - 1));
            uint8_t chosen_col = pref_col;
            uint8_t current_assigned_col = pref_col;
            bool pref_col_taken = false;
            for (const auto& m : room.members) {
                if (m.client_id == ui.online.client.client_id()) {
                    current_assigned_col = m.color_slot;
                } else if (m.color_slot == pref_col) {
                    pref_col_taken = true;
                }
            }
            if (pref_col_taken) {
                chosen_col = current_assigned_col;
            }
            ui.online.client.update_member(pref_char, chosen_col, false, now_ms);
        }
    } else if (ui.online.client.state() == net::OnlineClientState::InBrowser ||
               ui.online.client.state() == net::OnlineClientState::Disconnected) {
        ui.online.applied_prefs_room_id = 0u;
    }

    // 1. Handle MatchStart transition -> verify rules checksum & launch live online rollback match
    net::MatchStartMsg ms{};
    if (ui.online.client.consume_match_start_event(ms)) {
        const uint64_t def_chk = sim::checksum_rules(sim::default_rules());
        const uint64_t cur_chk = sim::checksum_rules(session.rules());
        bool use_default_for_match = ui.online.config.use_default_online_rules;
        if (ms.rules_checksum == def_chk) {
            use_default_for_match = true;
        } else if (ms.rules_checksum == cur_chk) {
            use_default_for_match = false;
        } else {
            ui.online.client.leave_room(now_ms);
            ui.online.status_banner_msg =
                "Error: Rules mismatch with host on MatchStart - left room to prevent desync.";
            enter_online_screen(ui.frontend, ui.online.modal_open);
            return;
        }

        exit_move_preview(session, ui);

        OnlineMatchParams mp{};
        mp.player_count = static_cast<uint8_t>(std::clamp<std::size_t>(ms.slots.size(), 2u, sim::kMaxPlayers));
        mp.local_slot = ui.online.client.local_match_slot();
        mp.starting_stocks = ms.stocks;
        mp.input_delay = ms.input_delay;
        mp.stage = static_cast<sim::StageId>(
            std::min<uint32_t>(ms.stage_id, static_cast<uint32_t>(sim::kStageCount - 1u)));
        mp.seed = ms.match_seed;
        mp.roster.fill(sim::CharacterId::Base);
        mp.use_default_rules = use_default_for_match;
        mp.hazards_enabled = (ms.hazards_enabled != 0u);
        mp.items_mode = static_cast<sim::ItemsMode>(
            std::min<uint8_t>(ms.items_mode, sim::kItemsModeCount - 1u));
        mp.ultimates_enabled = (ms.ultimates_enabled != 0u);
        mp.countdown_frames = 180u;

        ui.online.presentation = MatchPresentationMeta{};
        ui.online.presentation.use_player_names = true;
        ui.highlights.player_color_slots = {0u, 1u, 2u, 3u, 4u, 5u};
        for (const net::MatchStartSlot& sl : ms.slots) {
            if (sl.slot_index < sim::kMaxPlayers) {
                mp.roster[sl.slot_index] = static_cast<sim::CharacterId>(
                    std::min<uint32_t>(sl.character_id, static_cast<uint32_t>(sim::kCharacterCount - 1u)));
                const uint8_t cslot = static_cast<uint8_t>(sl.color_slot % sim::kMaxPlayers);
                ui.online.presentation.color_slots[sl.slot_index] = cslot;
                ui.online.presentation.player_names[sl.slot_index] = sl.name;
                ui.highlights.player_color_slots[sl.slot_index] = cslot;
            }
        }

        session.start_online_match(mp, ui.online.client.relay_transport());
        reset_potg_for_new_match(ui);
        ui.hud_impact.reset();
        ui.callout_splash.clear();
        ui.online.modal_open = false;
        ui.frontend.pause_menu_open = false;
        ui.frontend.screen = FrontEndScreen::InMatch;
        ui.show_lab_drawer = false;
        ui.online.waiting_for_peers = false;
        ui.online.match_end_reported = false;
        ui.online.status_banner_msg.clear();
    }

    // 2. Handle mid-match peer disconnect -> cleanly return to Online screen with banner
    std::string dc_reason;
    if (ui.online.client.consume_peer_disconnected_event(dc_reason)) {
        const bool was_in_online_match = (session.mode() == SessionMode::OnlineMatch);
        if (was_in_online_match) {
            reset_potg_for_new_match(ui);
            session.end_online_match();
            reset_presentation_to_defaults(ui);
        }
        ui.online.waiting_for_peers = false;
        ui.online.match_end_reported = false;
        if (was_in_online_match || ui.frontend.screen == FrontEndScreen::Online) {
            ui.online.status_banner_msg = "Error: " + dc_reason;
            enter_online_screen(ui.frontend, ui.online.modal_open);
            ui.show_lab_drawer = false;
        }
    }

    // 3. Report confirmed online match completion with full placements & remaining stocks
    if (session.mode() == SessionMode::OnlineMatch &&
        session.match_result().match_over &&
        !ui.online.match_end_reported) {
        ui.online.match_end_reported = true;
        const MatchResult& mr = session.match_result();
        ui.online.client.report_match_end(
            mr.winner_slot,
            mr.final_frame,
            mr.final_checksum,
            mr.player_count,
            mr.placement,
            mr.remaining_stocks,
            now_ms);
    }
}

void leave_online_match_to_hub(
    SessionController& session,
    LabUiState& ui,
    uint64_t now_ms) {
    reset_potg_for_new_match(ui);
    session.end_online_match();
    reset_presentation_to_defaults(ui);
    reset_online_leave_match_flags(
        ui.online.presentation.use_player_names,
        ui.online.match_end_reported,
        ui.online.leaderboard_fetched,
        ui.online.profile_fetched,
        ui.highlights.player_color_slots,
        ui.frontend.local_color_slots);
    ui.frontend.online_match_menu_open = false;
    ui.frontend.show_controls_cheatsheet = false;
    ui.show_lab_drawer = false;
    ui.hud_impact.reset();
    ui.callout_splash.clear();
    ui.online.client.leave_room(now_ms);
    enter_online_screen(ui.frontend, ui.online.modal_open);
}

void draw_online_overlay_and_results(
    SessionController& session,
    InputDriver& input,
    FeelAudio& audio,
    LabUiState& ui,
    uint64_t now_ms) {
    (void)audio;
    if (ui.potg_player.is_active()) {
        return;
    }
    // 1. Match Results Overlay (both OnlineMatch and LocalVersus stock matches)
    if (session.match_result().match_over && !session.match_result().dismissed) {
        draw_match_results_overlay(session, input, ui, now_ms);
        return;
    }

    // 2. Online Auth Gate, Browser Hub & Pre-Match Ready Room
    if ((!ui.online.modal_open && ui.frontend.screen != FrontEndScreen::Online) ||
        session.mode() == SessionMode::OnlineMatch) {
        return;
    }

    if (!ui.online.auth_mode_initialized) {
        ui.online.auth_mode_initialized = true;
        ui.online.auth_mode = ui.online.config.prefer_guest ? 2 : 0;
    }
    ui.online.auth_form_draft.sync_initial_from(ui.online.config);

    const ImGuiIO& io = ImGui::GetIO();
    const float disp_w = io.DisplaySize.x;
    const float disp_h = io.DisplaySize.y;

    ImGui::GetBackgroundDrawList()->AddRectFilled(
        ImVec2(0.0f, 0.0f), ImVec2(disp_w, disp_h),
        ui::to_col32(ui::kBgVoid.with_alpha(0.66f)));

    auto& oc = ui.online.client;
    const net::OnlineClientState cstate = oc.state();
    const uint64_t def_rules_chk = sim::checksum_rules(sim::default_rules());
    const uint64_t active_rchk = effective_online_rules_checksum(session, ui.online);

    // ---- VIEW 0: FOCUSED AUTH GATE (Disconnected / Connecting) ----
    if (cstate == net::OnlineClientState::Disconnected || cstate == net::OnlineClientState::Connecting) {
        draw_auth_gate_view(session, ui, now_ms, active_rchk);
        return;
    }

    // ---- VIEWS 1 & 2: CONNECTED HUB & PRE-MATCH READY ROOM ----
    const UiPlayfieldRect pf = resolve_playfield_rect(ui.ui_viewport, disp_w, disp_h);
    const float modal_w = std::min(1080.0f, std::max(680.0f, pf.w - 36.0f));
    const float modal_h = std::min(684.0f, std::max(470.0f, pf.h - 32.0f));

    ImGui::SetNextWindowPos(
        ImVec2(pf.x + pf.w * 0.5f, pf.y + pf.h * 0.5f),
        ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(modal_w, modal_h), ImGuiCond_Always);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f, 16.0f));
    const ImGuiWindowFlags mflags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;

    if (ui.frontend.focus_tracker.reset_online && !ui.online.show_lobby_move_list) {
        ImGui::SetNextWindowFocus();
    }
    if (ImGui::Begin("##EdgecaseOnlineModal", nullptr, mflags)) {
        const ImVec2 wpos = ImGui::GetWindowPos();
        const ImVec2 wsz = ImGui::GetWindowSize();
        ui::draw_chamfer_panel(
            ImGui::GetWindowDrawList(),
            wpos, ImVec2(wpos.x + wsz.x, wpos.y + wsz.y),
            ui::kBgPanel.with_alpha(0.96f),
            ui::kBorderStrong.with_alpha(0.86f),
            16.0f, 0.0f, 16.0f, 0.0f,
            ui::UiColor{0.0f, 0.0f, 0.0f, 0.0f}, 0.0f,
            ui::kAccentOrange, 3.5f);

        // ---- Connected Identity & Utility Strip (2-group aligned bar with overlap-free wrapping) ----
        if (ui::begin_cyber_panel("##OnlineHeaderCard", nullptr, ImVec2(0.0f, 0.0f), &ui.fonts, 10.0f)) {
            const float hdr_start_x = ImGui::GetCursorPosX();
            const float hdr_row_y = ImGui::GetCursorPosY();
            const float hdr_avail_w = ImGui::GetContentRegionAvail().x;
            const float frame_h = ImGui::GetFrameHeight();
            const bool compact_hdr = (modal_w < 890.0f);

            const std::string disp_name = truncate_ui_label(oc.player_name(), compact_hdr ? 14u : 20u);
            char elo_pill[32]{};
            const bool has_account = !oc.is_guest() && oc.account_id() != 0u;
            if (has_account) {
                std::snprintf(elo_pill, sizeof(elo_pill), "%d ELO", oc.elo());
            } else {
                std::snprintf(elo_pill, sizeof(elo_pill), "GUEST");
            }
            char ping_lbl[32]{};
            std::snprintf(ping_lbl, sizeof(ping_lbl), "ONLINE  %ums", oc.ping_ms());
            char vpill[32]{};
            std::snprintf(
                vpill, sizeof(vpill), "v%.*s",
                static_cast<int>(current_app_version().size()), current_app_version().data());

            const UpdateStatusSnapshot upd_hdr = ui.updater.snapshot();
            const bool upd_busy =
                upd_hdr.phase == UpdaterPhase::Checking ||
                upd_hdr.phase == UpdaterPhase::Downloading ||
                upd_hdr.phase == UpdaterPhase::Verifying ||
                upd_hdr.phase == UpdaterPhase::Staging ||
                upd_hdr.phase == UpdaterPhase::ReadyToRestart;
            const char* upd_lbl = (upd_hdr.phase == UpdaterPhase::Checking) ? "Checking..." : "Updates";
            const float pad_x2 = ImGui::GetStyle().FramePadding.x * 2.0f;
            const float upd_btn_w = std::max(72.0f, ImGui::CalcTextSize(upd_lbl).x + pad_x2);
            const float signout_w = 82.0f;
            const float disc_w = 90.0f;
            const float back_title_w = 108.0f;

            float name_w = 0.0f;
            float name_h = ImGui::GetTextLineHeight();
            {
                ui::ScopedFont hf(ui.fonts.heading);
                const ImVec2 nsz = ImGui::CalcTextSize(disp_name.c_str());
                name_w = nsz.x;
                name_h = nsz.y;
            }
            const float left_group_w =
                ui::calc_badge_pill_width("EDGECASE ONLINE", &ui.fonts, false) + 10.0f +
                name_w + 8.0f +
                ui::calc_badge_pill_width(elo_pill, &ui.fonts, true) + 8.0f +
                ui::calc_badge_pill_width(ping_lbl, &ui.fonts, true);
            float right_group_w =
                ui::calc_badge_pill_width(vpill, &ui.fonts, true) + 8.0f +
                upd_btn_w + 8.0f +
                disc_w;
            if (!oc.is_guest()) {
                right_group_w += signout_w + 6.0f;
            }
            if (cstate == net::OnlineClientState::InBrowser) {
                right_group_w += back_title_w + 8.0f;
            }

            const OnlineHeaderLayout hdr_lay =
                compute_online_header_layout(hdr_avail_w, left_group_w, right_group_w, 16.0f);

            // Left Group: Brand pill + Username + ELO/Guest + Online Ping
            ui::badge_pill("EDGECASE ONLINE", ui::kAccentOrange, ui::kBgVoid, &ui.fonts, false, true);
            ImGui::SameLine(0.0f, 10.0f);
            ImGui::SetCursorPosY(hdr_row_y + std::max(0.0f, std::floor((frame_h - name_h) * 0.5f)));
            {
                ui::ScopedFont hf(ui.fonts.heading);
                ImGui::TextColored(ui::to_imvec4(ui::kTextPrimary), "%s", disp_name.c_str());
            }
            ImGui::SameLine(0.0f, 8.0f);
            ImGui::SetCursorPosY(hdr_row_y);
            if (has_account) {
                ui::badge_pill(elo_pill, ui::rgba_hex(0x2B2214u), ui::kAccentAmber, &ui.fonts, true, true);
            } else {
                ui::badge_pill(elo_pill, ui::kBgInput, ui::kTextMuted, &ui.fonts, true, true);
            }
            ImGui::SameLine(0.0f, 8.0f);
            ImGui::SetCursorPosY(hdr_row_y);
            ui::badge_pill(ping_lbl, ui::rgba_hex(0x13261Bu), ui::kStatusSuccess, &ui.fonts, true, true);

            // Right Group: Version + Updates + Account Actions (right-aligned or cleanly wrapped to Row 2)
            float util_y = hdr_row_y;
            if (!hdr_lay.two_row) {
                ImGui::SameLine(hdr_start_x + hdr_lay.right_group_x);
                ImGui::SetCursorPosY(hdr_row_y);
            } else {
                ImGui::Spacing();
                util_y = ImGui::GetCursorPosY();
            }

            ui::badge_pill(vpill, ui::kBgInput, ui::kTextSecondary, &ui.fonts, true, true);
            ImGui::SameLine(0.0f, 8.0f);
            ImGui::SetCursorPosY(util_y);
            ImGui::BeginDisabled(upd_busy);
            if (ui::ghost_button(upd_lbl, ImVec2(upd_btn_w, 0.0f), false)) {
                ui.updater.start_check(true);
            }
            ImGui::EndDisabled();
            ImGui::SameLine(0.0f, 8.0f);
            ImGui::SetCursorPosY(util_y);
            if (!oc.is_guest()) {
                if (ui::danger_button("Sign Out", ImVec2(signout_w, 0.0f))) {
                    clear_saved_auth_token(ui.online.config);
                    ui.online.config_dirty = true;
                    wipe_all_online_passwords(ui.online);
                    oc.disconnect();
                    ui.online.status_banner_msg.clear();
                }
                ImGui::SameLine(0.0f, 6.0f);
                ImGui::SetCursorPosY(util_y);
            }
            if (ui::ghost_button("Disconnect", ImVec2(disc_w, 0.0f))) {
                wipe_all_online_passwords(ui.online);
                oc.disconnect();
                ui.online.status_banner_msg.clear();
            }
            if (cstate == net::OnlineClientState::InBrowser) {
                ImGui::SameLine(0.0f, 8.0f);
                ImGui::SetCursorPosY(util_y);
                if (ui::ghost_button("Back to Title", ImVec2(back_title_w, 0.0f))) {
                    wipe_all_online_passwords(ui.online);
                    leave_online_screen(ui.frontend, ui.online.modal_open);
                }
            }
        }
        ui::end_cyber_panel();
        ImGui::Spacing();

        draw_update_banner_block(ui);

        if (!oc.last_error().empty()) {
            ui::status_banner("Error: " + oc.last_error());
            ImGui::Spacing();
        } else if (!ui.online.status_banner_msg.empty()) {
            ui::status_banner(ui.online.status_banner_msg);
            ImGui::Spacing();
        } else if (!oc.motd().empty() && cstate == net::OnlineClientState::InBrowser) {
            ui::status_banner(oc.motd());
            ImGui::Spacing();
        }

        // ---- VIEW 2: PRE-MATCH READY ROOM (InLobby) ----
        if (cstate == net::OnlineClientState::InLobby) {
            const net::RoomSnapshotMsg& room = oc.current_room();
            const bool is_host = oc.is_host();

            bool any_guest_in_room = false;
            for (const auto& m : room.members) {
                if (m.is_guest != 0u || m.account_id == 0u) {
                    any_guest_in_room = true;
                    break;
                }
            }

            if (ui::begin_cyber_panel("##LobbyHeaderCard", nullptr, ImVec2(0.0f, 0.0f), &ui.fonts, 10.0f)) {
                const float title_row_y = ImGui::GetCursorPosY();
                float title_h = 28.0f;
                {
                    ui::ScopedFont tf(ui.fonts.title);
                    title_h = ImGui::GetTextLineHeight();
                    ImGui::TextColored(ui::to_imvec4(ui::kTextPrimary), "%s", room.room_name.c_str());
                }
                const float pill_y = title_row_y + std::max(0.0f, std::floor((title_h - ImGui::GetFrameHeight()) * 0.5f));
                ImGui::SameLine(0.0f, 12.0f);
                ImGui::SetCursorPosY(pill_y);
                ui::badge_pill(
                    is_host ? "HOST" : "MEMBER",
                    is_host ? ui::kAccentOrange : ui::kBgInput,
                    is_host ? ui::kBgVoid : ui::kTextSecondary,
                    &ui.fonts, true, true);
                ImGui::SameLine(0.0f, 8.0f);
                ImGui::SetCursorPosY(pill_y);
                if (room.ranked != 0u) {
                    ui::badge_pill("RANKED (ELO)", ui::kAccentOrange, ui::kBgVoid, &ui.fonts, true, true);
                } else {
                    ui::badge_pill("CASUAL", ui::kBgInput, ui::kTextMuted, &ui.fonts, true, true);
                }
                ImGui::SameLine(0.0f, 8.0f);
                ImGui::SetCursorPosY(pill_y);
                if (room.hazards_enabled != 0u) {
                    ui::badge_pill("HAZARDS ON", ui::rgba_hex(0x2B2214u), ui::kAccentAmber, &ui.fonts, true, true);
                } else {
                    ui::badge_pill("HAZARDS OFF", ui::kBgInput, ui::kTextMuted, &ui.fonts, true, true);
                }
                ImGui::SameLine(0.0f, 8.0f);
                ImGui::SetCursorPosY(pill_y);
                {
                    static constexpr std::array<const char*, 4> kLobItemBadges = {
                        "ITEMS OFF", "ITEMS: LOW", "ITEMS: MED", "ITEMS: HIGH"
                    };
                    const uint8_t im_cl = std::min<uint8_t>(room.items_mode, sim::kItemsModeCount - 1u);
                    ui::badge_pill(
                        kLobItemBadges[im_cl],
                        im_cl != 0u ? ui::rgba_hex(0x162530u) : ui::kBgInput,
                        im_cl != 0u ? ui::rgba_hex(0x36F0FFu) : ui::kTextMuted,
                        &ui.fonts, true, true);
                }
                ImGui::SameLine(0.0f, 8.0f);
                ImGui::SetCursorPosY(pill_y);
                ui::badge_pill(
                    room.ultimates_enabled != 0u ? "ULTIMATES ON" : "ULTIMATES OFF",
                    room.ultimates_enabled != 0u ? ui::rgba_hex(0x13261Bu) : ui::kBgInput,
                    room.ultimates_enabled != 0u ? ui::rgba_hex(0x22E58Bu) : ui::kTextMuted,
                    &ui.fonts, true, true);
                ImGui::SameLine(0.0f, 8.0f);
                ImGui::SetCursorPosY(pill_y);
                if (room.rules_checksum == active_rchk) {
                    ui::badge_pill("RULES SYNCED", ui::rgba_hex(0x13261Bu), ui::kStatusSuccess, &ui.fonts, true, true);
                } else {
                    ui::badge_pill("RULES MISMATCH", ui::kDangerBg, ui::kDangerText, &ui.fonts, true, true);
                    ImGui::SameLine(0.0f, 8.0f);
                    ImGui::SetCursorPosY(pill_y);
                    if (ImGui::Checkbox("Use Default Online Rules##LobDef", &ui.online.config.use_default_online_rules)) {
                        ui.online.config_dirty = true;
                    }
                }

                ImGui::Spacing();
                if (is_host) {
                    int st_i = static_cast<int>(room.stage_id);
                    int stk_i = static_cast<int>(room.stocks);
                    int maxp_i = static_cast<int>(room.max_players);
                    int dly_i = static_cast<int>(room.input_delay);
                    bool ranked_b = (room.ranked != 0u);
                    bool hazards_b = (room.hazards_enabled != 0u);
                    int items_i = static_cast<int>(std::min<uint8_t>(room.items_mode, sim::kItemsModeCount - 1u));
                    bool ult_b = (room.ultimates_enabled != 0u);
                    bool settings_dirty = false;

                    // Row A: Visual Stage Thumbnail Cards (0 dropdowns)
                    const int lob_cols = (modal_w >= 920.0f) ? 8 : 4;
                    if (draw_stage_thumb_card_picker("LobStCards", st_i, ui, lob_cols, 38.0f, true)) {
                        settings_dirty = true;
                    }

                    // Row B: Core Match Parameters (Stocks, Max Players, Input Delay, Ranked, Hazards, Items, Ultimates)
                    ImGui::Spacing();
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextColored(ui::to_imvec4(ui::kTextSecondary), "Stocks");
                    ImGui::SameLine(0.0f, 4.0f);
                    ImGui::SetNextItemWidth(76.0f);
                    if (ImGui::SliderInt("##LobStk", &stk_i, 1, 9)) {
                        settings_dirty = true;
                    }
                    ImGui::SameLine(0.0f, 10.0f);
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextColored(ui::to_imvec4(ui::kTextSecondary), "Max");
                    ImGui::SameLine(0.0f, 4.0f);
                    ImGui::SetNextItemWidth(72.0f);
                    if (ImGui::SliderInt("##LobMax", &maxp_i, std::max(2, static_cast<int>(room.members.size())), 6)) {
                        settings_dirty = true;
                    }
                    ImGui::SameLine(0.0f, 10.0f);
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextColored(ui::to_imvec4(ui::kTextSecondary), "Delay");
                    ImGui::SameLine(0.0f, 4.0f);
                    ImGui::SetNextItemWidth(68.0f);
                    if (ImGui::SliderInt("##LobDly", &dly_i, 1, 4, "%df")) {
                        settings_dirty = true;
                    }

                    const bool can_toggle_ranked = !any_guest_in_room && (room.rules_checksum == def_rules_chk);
                    ImGui::SameLine(0.0f, 12.0f);
                    ImGui::BeginDisabled(!can_toggle_ranked && !ranked_b);
                    if (ImGui::Checkbox("Ranked##LobRnk", &ranked_b)) {
                        settings_dirty = true;
                        if (ranked_b) {
                            ult_b = false;
                            items_i = 0;
                        }
                    }
                    ImGui::EndDisabled();
                    if (!can_toggle_ranked && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                        ImGui::SetTooltip("Ranked requires all players signed in and Default Online Rules");
                    }
                    ImGui::SameLine(0.0f, 10.0f);
                    if (ImGui::Checkbox("Hazards##LobHz", &hazards_b)) {
                        settings_dirty = true;
                    }

                    ImGui::SameLine(0.0f, 10.0f);
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextColored(ui::to_imvec4(ui::kTextSecondary), "Items");
                    ImGui::SameLine(0.0f, 4.0f);
                    static constexpr const char* kItemModeNames[] = {"Off", "Low", "Med", "High"};
                    const int display_items_i = ranked_b ? 0 : items_i;
                    const int it_d = draw_cyber_stepper("LobItmStep", kItemModeNames[std::clamp(display_items_i, 0, 3)], 96.0f, !ranked_b);
                    if (it_d != 0 && !ranked_b) {
                        items_i = (items_i + it_d + 4) % 4;
                        settings_dirty = true;
                    }
                    if (ranked_b && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                        ImGui::SetTooltip("Items are disabled in Ranked matches");
                    }

                    ImGui::SameLine(0.0f, 10.0f);
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextColored(ui::to_imvec4(ui::kTextSecondary), "Ultimates");
                    ImGui::SameLine(0.0f, 4.0f);
                    const bool display_ult_b = ranked_b ? false : ult_b;
                    const int ult_d = draw_cyber_stepper("LobUltStep", display_ult_b ? "ON" : "OFF", 88.0f, !ranked_b);
                    if (ult_d != 0 && !ranked_b) {
                        ult_b = !ult_b;
                        settings_dirty = true;
                    }
                    if (ranked_b && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                        ImGui::SetTooltip("Ultimates are locked OFF in Ranked matches");
                    }

                    if (settings_dirty) {
                        oc.update_room_settings(
                            static_cast<uint8_t>(st_i),
                            static_cast<uint8_t>(stk_i),
                            static_cast<uint8_t>(maxp_i),
                            static_cast<uint8_t>(dly_i),
                            ranked_b,
                            hazards_b,
                            static_cast<uint8_t>(ranked_b ? 0 : items_i),
                            ranked_b ? false : ult_b,
                            now_ms);
                    }
                } else {
                    const StageProfileMeta& sm = stage_profile_meta(static_cast<sim::StageId>(
                        std::min<uint8_t>(room.stage_id, static_cast<uint8_t>(sim::kStageCount - 1u))));
                    draw_stage_thumb_widget(sm.id, 112.0f, 63.0f, ui, true);
                    ImGui::SameLine(0.0f, 12.0f);
                    ImGui::BeginGroup();
                    {
                        ui::ScopedFont hf(ui.fonts.heading);
                        ImGui::TextColored(ui::to_imvec4(ui::kTextPrimary), "%s", stage_label(ui.content_meta, room.stage_id));
                    }
                    ImGui::SameLine(0.0f, 8.0f);
                    ui::badge_pill(sm.hazard_badge, ui::rgba_hex(0x2B2214u), ui::kAccentAmber, &ui.fonts, true, false);
                    ImGui::TextColored(ui::to_imvec4(ui::kTextMuted), "%s", sm.blurb);
                    {
                        ui::ScopedFont mf(ui.fonts.mono);
                        static constexpr std::array<const char*, 4> kItemLbls = {"OFF", "LOW", "MED", "HIGH"};
                        const uint8_t im_cl = std::min<uint8_t>(room.items_mode, sim::kItemsModeCount - 1u);
                        ImGui::TextColored(
                            ui::to_imvec4(ui::kTextSecondary),
                            "Stocks: %u  |  Players: %zu/%u  |  Delay: %uf  |  Hazards: %s  |  Items: %s  |  Ultimates: %s",
                            static_cast<unsigned>(room.stocks),
                            room.members.size(),
                            static_cast<unsigned>(room.max_players),
                            static_cast<unsigned>(room.input_delay),
                            room.hazards_enabled != 0u ? "ON" : "OFF",
                            kItemLbls[im_cl],
                            room.ultimates_enabled != 0u ? "ON" : "OFF");
                    }
                    ImGui::EndGroup();
                }
            }
            ui::end_cyber_panel();
            ImGui::Spacing();

            const float body_h = std::max(200.0f, ImGui::GetContentRegionAvail().y - 58.0f);
            const float body_w = ImGui::GetContentRegionAvail().x;
            const SplitPaneWidths lob_split = compute_split_pane_widths(body_w, 0.62f, 12.0f, 200.0f);
            const float left_w = lob_split.left_w;
            const float right_w = lob_split.right_w;

            const net::LobbyMemberInfo* my_member = nullptr;
            for (const auto& m : room.members) {
                if (m.client_id == oc.client_id()) {
                    my_member = &m;
                    break;
                }
            }

            // Left: Stacked Angled Fighter Loadout Cards
            if (ui::begin_cyber_panel("##LobbyRosterPane", "FIGHTERS & LOADOUTS", ImVec2(left_w, body_h), &ui.fonts, 12.0f)) {
                for (uint8_t slot = 0u; slot < room.max_players && slot < sim::kMaxPlayers; ++slot) {
                    ImGui::PushID(400 + static_cast<int>(slot));
                    if (slot < room.members.size()) {
                        const net::LobbyMemberInfo& m = room.members[slot];
                        const bool is_me = (m.client_id == oc.client_id());
                        const bool m_host = (m.client_id == room.host_client_id);
                        const auto acc = player_accent_color(m.color_slot);
                        const ui::UiColor acc_col{acc[0], acc[1], acc[2], 1.0f};

                        const float card_h = is_me ? 0.0f : 66.0f;
                        char cid[32]{};
                        std::snprintf(cid, sizeof(cid), "##LobSlot%u", static_cast<unsigned>(slot));
                        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
                        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f, 10.0f));
                        const ImGuiChildFlags card_cflags =
                            is_me ? (ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_AutoResizeY)
                                  : ImGuiChildFlags_AlwaysUseWindowPadding;
                        const ImGuiWindowFlags card_wflags =
                            is_me ? ImGuiWindowFlags_None
                                  : (ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
                        if (ImGui::BeginChild(cid, ImVec2(0.0f, card_h), card_cflags, card_wflags)) {
                            const ImVec2 cpos = ImGui::GetWindowPos();
                            const ImVec2 csz = ImGui::GetWindowSize();
                            ui::draw_chamfer_panel(
                                ImGui::GetWindowDrawList(),
                                cpos, ImVec2(cpos.x + csz.x, cpos.y + csz.y),
                                is_me ? ui::rgba_hex(0x202530u, 0.96f) : ui::kBgPanel.with_alpha(0.92f),
                                is_me ? acc_col.with_alpha(0.75f) : ui::kBorderSubtle,
                                8.0f, 0.0f, 8.0f, 0.0f,
                                acc_col, 4.0f);

                            const char* status_txt =
                                (m.in_results != 0u) ? "RESULTS" : ((m_host || m.ready != 0u) ? "READY" : "WAITING");
                            const ui::UiColor status_bg =
                                (m.in_results != 0u)
                                    ? ui::kAccentAmber
                                    : ((m_host || m.ready != 0u) ? ui::rgba_hex(0x13261Bu) : ui::kBgInput);
                            const ui::UiColor status_fg =
                                (m.in_results != 0u)
                                    ? ui::kBgVoid
                                    : ((m_host || m.ready != 0u) ? ui::kStatusSuccess : ui::kTextMuted);
                            const std::size_t max_name_chars = (csz.x < 460.0f) ? 10u : 16u;
                            const std::string short_name = truncate_ui_label(m.name, max_name_chars);

                            const float row1_y = ImGui::GetCursorPosY();
                            const float slot_fh = ImGui::GetFrameHeight();
                            {
                                ui::ScopedFont hf(ui.fonts.heading);
                                const float th = ImGui::GetTextLineHeight();
                                ImGui::SetCursorPosY(row1_y + std::max(0.0f, std::floor((slot_fh - th) * 0.5f)));
                                ImGui::TextColored(
                                    ui::to_imvec4(acc_col),
                                    "P%u  %s%s",
                                    static_cast<unsigned>(slot + 1u),
                                    short_name.c_str(),
                                    is_me ? " (YOU)" : "");
                            }
                            if (m_host) {
                                ImGui::SameLine(0.0f, 6.0f);
                                ImGui::SetCursorPosY(row1_y);
                                ui::badge_pill("HOST", ui::kAccentOrange, ui::kBgVoid, &ui.fonts, true, true);
                            }
                            ImGui::SameLine(0.0f, 6.0f);
                            ImGui::SetCursorPosY(row1_y);
                            if (m.is_guest == 0u && m.account_id != 0u) {
                                char ebuf[24]{};
                                std::snprintf(ebuf, sizeof(ebuf), "%d ELO", m.elo);
                                ui::badge_pill(ebuf, ui::rgba_hex(0x2B2214u), ui::kAccentAmber, &ui.fonts, true, true);
                            } else {
                                ui::badge_pill("GUEST", ui::kBgInput, ui::kTextMuted, &ui.fonts, true, true);
                            }
                            ImGui::SameLine(0.0f, 6.0f);
                            ImGui::SetCursorPosY(row1_y);
                            {
                                char pbuf[20]{};
                                const uint32_t disp_ping = is_me ? oc.ping_ms() : static_cast<uint32_t>(m.ping_ms);
                                std::snprintf(pbuf, sizeof(pbuf), "%ums", disp_ping);
                                ui::badge_pill(pbuf, ui::kBgInput, ui::kTextSecondary, &ui.fonts, true, true);
                            }
                            {
                                const float badge_w = ui::calc_badge_pill_width(status_txt, &ui.fonts, true);
                                const float right_x = std::max(ImGui::GetCursorPosX() + 8.0f, csz.x - badge_w - 14.0f);
                                ImGui::SameLine(right_x);
                                ImGui::SetCursorPosY(row1_y);
                            }
                            ui::badge_pill(status_txt, status_bg, status_fg, &ui.fonts, true, true);

                            if (is_me) {
                                ImGui::Spacing();
                                sim::CharacterId my_cid = static_cast<sim::CharacterId>(
                                    std::min<uint8_t>(m.character_id, static_cast<uint8_t>(sim::kCharacterCount - 1u)));
                                bool mem_changed = draw_fighter_portrait_card_picker(
                                    "LobMyChar", my_cid, ui, 58.0f, 48.0f, true);
                                const uint8_t new_char = static_cast<uint8_t>(my_cid);
                                const FighterProfileMeta& fm = fighter_profile_meta(my_cid);
                                const ui::UiColor fam_col{fm.accent_rgb[0], fm.accent_rgb[1], fm.accent_rgb[2], 1.0f};
                                ui::badge_pill(fm.archetype, ui::kBgInput, fam_col, &ui.fonts, true, false);
                                ImGui::SameLine(0.0f, 6.0f);
                                ImGui::TextColored(ui::to_imvec4(ui::kTextPrimary), "%s", fm.name);
                                ImGui::SameLine(0.0f, 8.0f);
                                if (ui::ghost_button("View Moves##LobVM", ImVec2(92.0f, 0.0f), true)) {
                                    ui.move_list_preview_char = my_cid;
                                    ui.online.show_lobby_move_list = true;
                                }
                                {
                                    ui::ScopedFont mf(ui.fonts.mono);
                                    ImGui::PushTextWrapPos(0.0f);
                                    ImGui::TextColored(ui::to_imvec4(ui::kTextMuted), "%s", fm.blurb);
                                    ImGui::PopTextWrapPos();
                                }
                                uint8_t new_col = m.color_slot;
                                bool col_changed = false;
                                ui::draw_color_swatch_row("LobSw", m.color_slot, true, new_col, col_changed);
                                ImGui::Dummy(ImVec2(0.0f, 2.0f));
                                if (mem_changed || col_changed) {
                                    ui.online.config.preferred_character = static_cast<int>(new_char);
                                    ui.online.config.preferred_color = static_cast<int>(new_col);
                                    ui.online.config_dirty = true;
                                    oc.update_member(new_char, new_col, m.ready != 0u, now_ms);
                                }
                            } else {
                                const auto mcid = static_cast<sim::CharacterId>(
                                    std::min<uint8_t>(m.character_id, static_cast<uint8_t>(sim::kCharacterCount - 1u)));
                                draw_fighter_portrait_widget(mcid, 22.0f, 22.0f, ui, false);
                                ImGui::SameLine(0.0f, 8.0f);
                                ImGui::TextColored(
                                    ui::to_imvec4(ui::kTextSecondary),
                                    "Fighter: %s", character_label(ui.content_meta, m.character_id));
                            }
                        }
                        ImGui::EndChild();
                        ImGui::PopStyleVar();
                        ImGui::PopStyleColor();
                    } else {
                        char eid[32]{};
                        std::snprintf(eid, sizeof(eid), "##LobOpen%u", static_cast<unsigned>(slot));
                        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
                        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f, 10.0f));
                        const ImGuiWindowFlags open_wflags =
                            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
                        if (ImGui::BeginChild(eid, ImVec2(0.0f, 44.0f), ImGuiChildFlags_AlwaysUseWindowPadding, open_wflags)) {
                            const ImVec2 cpos = ImGui::GetWindowPos();
                            const ImVec2 csz = ImGui::GetWindowSize();
                            ui::draw_chamfer_panel(
                                ImGui::GetWindowDrawList(),
                                cpos, ImVec2(cpos.x + csz.x, cpos.y + csz.y),
                                ui::kBgInput.with_alpha(0.65f),
                                ui::kBorderSubtle.with_alpha(0.60f),
                                6.0f, 0.0f, 6.0f, 0.0f);
                            ImGui::AlignTextToFramePadding();
                            ImGui::TextColored(
                                ui::to_imvec4(ui::kTextMuted),
                                "P%u  -  OPEN SLOT", static_cast<unsigned>(slot + 1u));
                        }
                        ImGui::EndChild();
                        ImGui::PopStyleVar();
                        ImGui::PopStyleColor();
                    }
                    ImGui::Dummy(ImVec2(0.0f, 5.0f));
                    ImGui::PopID();
                }
            }
            ui::end_cyber_panel();

            ImGui::SameLine(0.0f, 12.0f);

            // Right: Lobby Chat
            if (ui::begin_cyber_panel("##LobbyChatPane", "LOBBY CHAT", ImVec2(right_w, body_h), &ui.fonts, 12.0f)) {
                const float chat_h = std::max(100.0f, ImGui::GetContentRegionAvail().y - 38.0f);
                ImGui::PushStyleColor(ImGuiCol_ChildBg, ui::to_imvec4(ui::kBgVoid));
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 8.0f));
                if (ImGui::BeginChild("##ChatScroll", ImVec2(0.0f, chat_h), ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding)) {
                    for (const auto& entry : oc.chat_log()) {
                        ImGui::TextColored(ui::to_imvec4(ui::kAccentAmber), "%s:", entry.sender_name.c_str());
                        ImGui::SameLine(0.0f, 6.0f);
                        ImGui::TextWrapped("%s", entry.text.c_str());
                    }
                    if (oc.chat_log().size() != ui.online.last_chat_count) {
                        ui.online.last_chat_count = oc.chat_log().size();
                        ImGui::SetScrollHereY(1.0f);
                    }
                }
                ImGui::EndChild();
                ImGui::PopStyleVar();
                ImGui::PopStyleColor();

                ImGui::Spacing();
                ImGui::SetNextItemWidth(std::max(100.0f, ImGui::GetContentRegionAvail().x - 66.0f));
                const bool send_enter = ImGui::InputTextWithHint(
                    "##ChatInput", "Type a message...", ui.online.chat_input, sizeof(ui.online.chat_input),
                    ImGuiInputTextFlags_EnterReturnsTrue);
                ImGui::SameLine(0.0f, 6.0f);
                const bool send_btn = ui::primary_button("Send##ChatBtn", ImVec2(58.0f, 0.0f));
                if ((send_enter || send_btn) && ui.online.chat_input[0] != '\0') {
                    oc.send_chat(ui.online.chat_input, now_ms);
                    ui.online.chat_input[0] = '\0';
                    if (send_enter) {
                        ImGui::SetKeyboardFocusHere(-1);
                    }
                }
            }
            ui::end_cyber_panel();

            // Footer Actions (primary left, status hint centered, Leave Room right-aligned)
            ImGui::Spacing();
            const float ftr_y = ImGui::GetCursorPosY();
            if (!is_host && my_member != nullptr) {
                const bool cur_ready = (my_member->ready != 0u);
                if (ui::cyber_button(
                        cur_ready ? "READY!##LobReadyBtn" : "READY UP##LobReadyBtn",
                        ImVec2(190.0f, 44.0f),
                        cur_ready ? ui::CyberButtonStyle::Success : ui::CyberButtonStyle::Primary,
                        &ui.fonts)) {
                    oc.update_member(my_member->character_id, my_member->color_slot, !cur_ready, now_ms);
                }
            }
            if (is_host) {
                bool all_ready = (room.members.size() >= 2u);
                const char* block_hint = nullptr;
                if (room.rules_checksum != active_rchk) {
                    all_ready = false;
                    block_hint = "Rules mismatch - enable Default Online Rules to start";
                } else if (room.members.size() < 2u) {
                    block_hint = "Waiting for at least 1 friend to join...";
                } else {
                    for (const auto& m : room.members) {
                        if (m.in_results != 0u) {
                            all_ready = false;
                            block_hint = "Waiting for players to return from Match Results...";
                            break;
                        }
                        if (m.client_id != room.host_client_id && m.ready == 0u) {
                            all_ready = false;
                            block_hint = "Waiting for all players to click Ready Up...";
                            break;
                        }
                    }
                }
                ImGui::BeginDisabled(!all_ready);
                if (ui::cyber_button("START MATCH##LobStart", ImVec2(204.0f, 44.0f), ui::CyberButtonStyle::Primary, &ui.fonts)) {
                    oc.request_start_match(now_ms);
                }
                ImGui::EndDisabled();
                if (block_hint != nullptr) {
                    ImGui::SameLine(0.0f, 14.0f);
                    ImGui::SetCursorPosY(ftr_y + std::floor((44.0f - ImGui::GetTextLineHeight()) * 0.5f));
                    ImGui::TextColored(ui::to_imvec4(ui::kTextMuted), "%s", block_hint);
                }
            }
            const float leave_w = 148.0f;
            ImGui::SameLine(std::max(ImGui::GetCursorPosX() + 14.0f, ImGui::GetWindowContentRegionMax().x - leave_w));
            ImGui::SetCursorPosY(ftr_y);
            if (ui::cyber_button("LEAVE ROOM##LobLeave", ImVec2(leave_w, 44.0f), ui::CyberButtonStyle::Danger, &ui.fonts)) {
                oc.leave_room(now_ms);
                ui.online.status_banner_msg.clear();
            }
        } else {
            // ---- VIEW 1: ONLINE HUB (Open Games | Leaderboard | Profile & History) ----
            const bool in_browser = (cstate == net::OnlineClientState::InBrowser);
            if (in_browser && !io.WantTextInput) {
                const int tab_delta =
                    (ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false) ? 1 : 0) -
                    (ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false) ? 1 : 0);
                if (tab_delta != 0) {
                    ui.online.browser_tab = cycle_tab_index(ui.online.browser_tab, tab_delta, 3);
                    if (ui.online.browser_tab == 0) {
                        oc.request_room_list(now_ms);
                    } else if (ui.online.browser_tab == 1) {
                        ui.online.leaderboard_fetched = false;
                    } else if (ui.online.browser_tab == 2) {
                        ui.online.profile_fetched = false;
                    }
                }
            }

            ui::badge_pill("[LB]", ui::kBgInput, ui::kTextMuted, &ui.fonts, true, true);
            ImGui::SameLine(0.0f, 6.0f);
            if (ui::toggle_pill("OPEN GAMES##TabGames", ui.online.browser_tab == 0, false)) {
                ui.online.browser_tab = 0;
                if (in_browser) {
                    oc.request_room_list(now_ms);
                }
            }
            if (ui.frontend.focus_tracker.reset_online && ui.online.browser_tab == 0) {
                ImGui::SetItemDefaultFocus();
            }
            ImGui::SameLine(0.0f, 8.0f);
            if (ui::toggle_pill("LEADERBOARD", ui.online.browser_tab == 1, false)) {
                ui.online.browser_tab = 1;
            }
            if (ui.frontend.focus_tracker.reset_online && ui.online.browser_tab == 1) {
                ImGui::SetItemDefaultFocus();
            }
            ImGui::SameLine(0.0f, 8.0f);
            if (ui::toggle_pill("PROFILE & HISTORY", ui.online.browser_tab == 2, false)) {
                ui.online.browser_tab = 2;
            }
            if (ui.frontend.focus_tracker.reset_online && ui.online.browser_tab == 2) {
                ImGui::SetItemDefaultFocus();
            }
            ImGui::SameLine(0.0f, 6.0f);
            ui::badge_pill("[RB]", ui::kBgInput, ui::kTextMuted, &ui.fonts, true, true);
            ImGui::Spacing();

            // Auto-fetch once whenever entering/re-entering InBrowser on Leaderboard or Profile
            {
                std::string auto_prof_target{};
                const BrowserAutoFetch fetch = consume_browser_tab_auto_fetch(
                    ui.online.browser_tab,
                    in_browser,
                    ui.online.leaderboard_fetched,
                    ui.online.profile_fetched,
                    oc.is_guest(),
                    oc.player_name(),
                    ui.online.profile_lookup,
                    auto_prof_target);
                if (fetch == BrowserAutoFetch::Leaderboard) {
                    oc.request_leaderboard(now_ms);
                } else if (fetch == BrowserAutoFetch::Profile && !auto_prof_target.empty()) {
                    if (ui.online.profile_lookup[0] == '\0') {
                        std::snprintf(
                            ui.online.profile_lookup, sizeof(ui.online.profile_lookup),
                            "%s", auto_prof_target.c_str());
                    }
                    oc.request_profile(auto_prof_target, now_ms);
                }
            }

            if (ui.online.browser_tab == 1) {
                draw_leaderboard_tab(ui, now_ms);
            } else if (ui.online.browser_tab == 2) {
                draw_profile_tab(ui, now_ms);
            } else {
                const float body_h = std::max(220.0f, ImGui::GetContentRegionAvail().y - 4.0f);
                const float body_w = ImGui::GetContentRegionAvail().x;
                const float left_w = std::floor((body_w - 12.0f) * 0.61f);
                const float right_w = std::max(260.0f, body_w - left_w - 12.0f);

                // Left: Stylized Chamfered Open Games Room Cards
                if (ui::begin_cyber_panel("##BrowserRoomsPane", "OPEN GAMES", ImVec2(left_w, body_h), &ui.fonts, 12.0f)) {
                    const auto& rooms = oc.rooms();
                    if (ui.online.selected_room_idx >= static_cast<int>(rooms.size())) {
                        ui.online.selected_room_idx = -1;
                    }

                    if (ui::ghost_button("Refresh Rooms##RefRms", ImVec2(0.0f, 0.0f), false)) {
                        oc.request_room_list(now_ms);
                    }
                    ImGui::SameLine(0.0f, 12.0f);
                    {
                        ImGui::AlignTextToFramePadding();
                        ui::ScopedFont mf(ui.fonts.mono);
                        ImGui::TextColored(
                            ui::to_imvec4(ui::kTextMuted),
                            "%zu active %s",
                            rooms.size(),
                            rooms.size() == 1u ? "room" : "rooms");
                    }
                    ImGui::Spacing();

                    const float list_h = std::max(
                        110.0f, ImGui::GetContentRegionAvail().y - (ui.online.show_join_pw_prompt ? 42.0f : 4.0f));
                    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
                    if (ImGui::BeginChild("##RoomCardsScroll", ImVec2(0.0f, list_h), ImGuiChildFlags_None)) {
                        if (rooms.empty()) {
                            ImGui::Dummy(ImVec2(0.0f, 36.0f));
                            ImGui::TextColored(
                                ui::to_imvec4(ui::kTextSecondary),
                                "No open games right now.");
                            ImGui::Spacing();
                            ImGui::TextColored(
                                ui::to_imvec4(ui::kTextMuted),
                                "Host a room on the right to invite your friends!");
                        } else {
                            for (int idx = 0; idx < static_cast<int>(rooms.size()); ++idx) {
                                const net::RoomSummary& rs = rooms[static_cast<std::size_t>(idx)];
                                const bool is_sel = (ui.online.selected_room_idx == idx);
                                const bool r_ok = (rs.rules_checksum == active_rchk);
                                const ui::UiColor edge_col =
                                    (rs.in_match != 0u)
                                        ? ui::kAccentAmber
                                        : (rs.ranked != 0u ? ui::kAccentOrange : ui::kBorderStrong);

                                ImGui::PushID(900 + idx);
                                char rcid[32]{};
                                std::snprintf(rcid, sizeof(rcid), "##RmCard%u", rs.room_id);
                                ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
                                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f, 10.0f));
                                const ImGuiWindowFlags rm_wflags =
                                    ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
                                if (ImGui::BeginChild(rcid, ImVec2(0.0f, 82.0f), ImGuiChildFlags_AlwaysUseWindowPadding, rm_wflags)) {
                                    const ImVec2 cpos = ImGui::GetWindowPos();
                                    const ImVec2 csz = ImGui::GetWindowSize();
                                    ImDrawList* dl = ImGui::GetWindowDrawList();
                                    ui::draw_chamfer_panel(
                                        dl,
                                        cpos, ImVec2(cpos.x + csz.x, cpos.y + csz.y),
                                        is_sel ? ui::rgba_hex(0x222733u, 0.96f) : ui::kBgPanel.with_alpha(0.92f),
                                        is_sel ? ui::kAccentOrange : ui::kBorderSubtle,
                                        8.0f, 0.0f, 8.0f, 0.0f,
                                        edge_col, 4.0f);

                                    // Row 1: Lock + truncated Room Name + Mode + Status (clipped before JOIN button)
                                    const float join_w = 80.0f;
                                    const float join_x = std::max(180.0f, csz.x - join_w - 14.0f);
                                    const float r1_y = ImGui::GetCursorPosY();
                                    const float r1_h = 28.0f;
                                    dl->PushClipRect(
                                        cpos,
                                        ImVec2(cpos.x + join_x - 8.0f, cpos.y + 44.0f),
                                        true);
                                    if (rs.has_password != 0u) {
                                        ImGui::SetCursorPosY(r1_y + 2.0f);
                                        ui::badge_pill("LOCK", ui::kBgInput, ui::kAccentAmber, &ui.fonts, true, true);
                                        ImGui::SameLine(0.0f, 6.0f);
                                    }
                                    {
                                        ui::ScopedFont hf(ui.fonts.heading);
                                        const float th = ImGui::GetTextLineHeight();
                                        ImGui::SetCursorPosY(r1_y + std::max(0.0f, std::floor((r1_h - th) * 0.5f)));
                                        const std::size_t max_rm_chars = (csz.x < 460.0f) ? 14u : 22u;
                                        const std::string short_rm = truncate_ui_label(rs.room_name, max_rm_chars);
                                        ImGui::TextColored(ui::to_imvec4(ui::kTextPrimary), "%s", short_rm.c_str());
                                    }
                                    ImGui::SameLine(0.0f, 6.0f);
                                    ImGui::SetCursorPosY(r1_y + 2.0f);
                                    if (rs.ranked != 0u) {
                                        ui::badge_pill("RANKED", ui::kAccentOrange, ui::kBgVoid, &ui.fonts, true, true);
                                    } else {
                                        ui::badge_pill("CASUAL", ui::kBgInput, ui::kTextMuted, &ui.fonts, true, true);
                                    }
                                    ImGui::SameLine(0.0f, 6.0f);
                                    ImGui::SetCursorPosY(r1_y + 2.0f);
                                    ui::badge_pill(
                                        rs.in_match != 0u ? "IN MATCH" : "OPEN",
                                        rs.in_match != 0u ? ui::rgba_hex(0x2B2214u) : ui::rgba_hex(0x13261Bu),
                                        rs.in_match != 0u ? ui::kAccentAmber : ui::kStatusSuccess,
                                        &ui.fonts, true, true);
                                    dl->PopClipRect();

                                    // Right-aligned direct JOIN button
                                    ImGui::SameLine(join_x);
                                    ImGui::SetCursorPosY(r1_y);
                                    if (ui::cyber_button("JOIN##RmJoin", ImVec2(join_w, r1_h), ui::CyberButtonStyle::Primary, &ui.fonts)) {
                                        ui.online.selected_room_idx = idx;
                                        if (rs.has_password != 0u) {
                                            ui.online.show_join_pw_prompt = true;
                                            ui.online.pending_join_room_id = rs.room_id;
                                            wipe_password_buf(ui.online.join_password, sizeof(ui.online.join_password));
                                        } else {
                                            oc.join_room(rs.room_id, "", now_ms);
                                        }
                                    }

                                    // Row 2: Host, Stage, Rules Sync (clipped cleanly left of player pips)
                                    const int max_p = std::clamp<int>(static_cast<int>(rs.max_players), 2, 6);
                                    const int cur_p = std::clamp<int>(static_cast<int>(rs.player_count), 0, max_p);
                                    const float pips_x = cpos.x + csz.x - 14.0f - static_cast<float>(max_p) * 11.0f - 34.0f;
                                    const float pips_y = cpos.y + csz.y - 20.0f;
                                    const float r2_y = ImGui::GetCursorPosY() + 2.0f;

                                    dl->PushClipRect(
                                        ImVec2(cpos.x, cpos.y + 40.0f),
                                        ImVec2(std::max(cpos.x + 80.0f, pips_x - 10.0f), cpos.y + csz.y),
                                        true);
                                    ImGui::SetCursorPosY(r2_y);
                                    ImGui::AlignTextToFramePadding();
                                    const std::string short_host = truncate_ui_label(rs.host_name, (csz.x < 460.0f) ? 10u : 16u);
                                    ImGui::TextColored(
                                        ui::to_imvec4(ui::kTextSecondary),
                                        "Host: %s  |  %s",
                                        short_host.c_str(),
                                        stage_label(ui.content_meta, rs.stage_id));
                                    ImGui::SameLine(0.0f, 8.0f);
                                    ImGui::SetCursorPosY(r2_y);
                                    ui::badge_pill(
                                        r_ok ? "SYNCED" : "DIFF",
                                        r_ok ? ui::rgba_hex(0x13261Bu) : ui::kDangerBg,
                                        r_ok ? ui::kStatusSuccess : ui::kDangerText,
                                        &ui.fonts, true, true);
                                    ImGui::SameLine(0.0f, 6.0f);
                                    ImGui::SetCursorPosY(r2_y);
                                    ui::badge_pill(
                                        rs.hazards_enabled != 0u ? "HAZARDS" : "NO HAZARDS",
                                        rs.hazards_enabled != 0u ? ui::rgba_hex(0x2B2214u) : ui::kBgInput,
                                        rs.hazards_enabled != 0u ? ui::kAccentAmber : ui::kTextMuted,
                                        &ui.fonts, true, true);
                                    ImGui::SameLine(0.0f, 6.0f);
                                    ImGui::SetCursorPosY(r2_y);
                                    {
                                        static constexpr std::array<const char*, 4> kRmItemPills = {
                                            "NO ITEMS", "ITEMS:LOW", "ITEMS:MED", "ITEMS:HIGH"
                                        };
                                        const uint8_t rim = std::min<uint8_t>(rs.items_mode, sim::kItemsModeCount - 1u);
                                        ui::badge_pill(
                                            kRmItemPills[rim],
                                            rim != 0u ? ui::rgba_hex(0x162530u) : ui::kBgInput,
                                            rim != 0u ? ui::rgba_hex(0x36F0FFu) : ui::kTextMuted,
                                            &ui.fonts, true, true);
                                    }
                                    dl->PopClipRect();

                                    // Visual player slot pips on bottom-right
                                    for (int pi = 0; pi < max_p; ++pi) {
                                        const ImVec2 pc(pips_x + static_cast<float>(pi) * 11.0f, pips_y);
                                        if (pi < cur_p) {
                                            dl->AddCircleFilled(pc, 4.0f, ui::to_col32(ui::kAccentOrange), 12);
                                        } else {
                                            dl->AddCircle(pc, 3.8f, ui::to_col32(ui::kBorderStrong), 12, 1.3f);
                                        }
                                    }
                                    {
                                        char pcnt[16]{};
                                        std::snprintf(pcnt, sizeof(pcnt), "%d/%d", cur_p, max_p);
                                        ImFont* mf = (ui.fonts.mono != nullptr) ? ui.fonts.mono : ImGui::GetFont();
                                        const float mpx = mf->FontSize * io.FontGlobalScale;
                                        dl->AddText(
                                            mf, mpx,
                                            ImVec2(pips_x + static_cast<float>(max_p) * 11.0f + 4.0f, pips_y - mpx * 0.5f),
                                            ui::to_col32(ui::kTextSecondary),
                                            pcnt);
                                    }

                                    if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                                        ui.online.selected_room_idx = idx;
                                    }
                                }
                                ImGui::EndChild();
                                ImGui::PopStyleVar();
                                ImGui::PopStyleColor();
                                ImGui::Dummy(ImVec2(0.0f, 6.0f));
                                ImGui::PopID();
                            }
                        }
                    }
                    ImGui::EndChild();
                    ImGui::PopStyleColor();

                    if (ui.online.show_join_pw_prompt && in_browser) {
                        ImGui::SetNextItemWidth(210.0f);
                        const bool enter_pw = ImGui::InputTextWithHint(
                            "##JoinPw", "Enter room password...", ui.online.join_password, sizeof(ui.online.join_password),
                            ImGuiInputTextFlags_Password | ImGuiInputTextFlags_EnterReturnsTrue);
                        ImGui::SameLine(0.0f, 8.0f);
                        if (enter_pw || ui::primary_button("Join Locked Room", ImVec2(0.0f, 0.0f), false)) {
                            oc.join_room(ui.online.pending_join_room_id, ui.online.join_password, now_ms);
                            ui.online.show_join_pw_prompt = false;
                            wipe_password_buf(ui.online.join_password, sizeof(ui.online.join_password));
                        }
                        ImGui::SameLine(0.0f, 6.0f);
                        if (ui::ghost_button("Cancel##Pw", ImVec2(0.0f, 0.0f), false)) {
                            ui.online.show_join_pw_prompt = false;
                            wipe_password_buf(ui.online.join_password, sizeof(ui.online.join_password));
                        }
                    }
                }
                ui::end_cyber_panel();

                ImGui::SameLine(0.0f, 12.0f);

                // Right: Host New Game (2-column aligned settings table)
                if (ui::begin_cyber_panel("##CreateRoomPane", "HOST NEW GAME", ImVec2(right_w, body_h), &ui.fonts, 12.0f)) {
                    ImGui::SetNextItemWidth(-1.0f);
                    ImGui::InputTextWithHint("##CRName", "Room Name", ui.online.create_room_name, sizeof(ui.online.create_room_name));
                    ImGui::SetNextItemWidth(-1.0f);
                    ImGui::InputTextWithHint("##CRPass", "Password (optional)", ui.online.create_password, sizeof(ui.online.create_password), ImGuiInputTextFlags_Password);
                    ImGui::Spacing();

                    const bool can_rank = in_browser && !oc.is_guest() && (active_rchk == def_rules_chk);
                    bool display_ranked = can_rank && ui.online.create_ranked;
                    if (!ui.online.create_hazards_manual) {
                        ui.online.create_hazards_enabled = !display_ranked;
                    }
                    if (!ui.online.create_items_manual) {
                        ui.online.create_items_mode = display_ranked ? 0 : static_cast<int>(sim::ItemsMode::Med);
                    }
                    if (!ui.online.create_ultimates_manual) {
                        ui.online.create_ultimates_enabled = !display_ranked;
                    }
                    int display_cr_items = display_ranked ? 0 : std::clamp(ui.online.create_items_mode, 0, 3);
                    bool display_cr_ult = display_ranked ? false : ui.online.create_ultimates_enabled;
                    static constexpr const char* kCrItemNames[] = {"Off", "Low", "Med", "High"};

                    // Visual Stage Thumbnail Cards (scrollable 2-col grid, 0 dropdowns)
                    ImGui::PushStyleColor(ImGuiCol_ChildBg, ui::to_imvec4(ui::kBgVoid.with_alpha(0.45f)));
                    if (ImGui::BeginChild("##CRStageCards", ImVec2(0.0f, 146.0f), ImGuiChildFlags_Borders)) {
                        (void)draw_stage_thumb_card_picker("CRStCards", ui.online.create_stage, ui, 2, 46.0f, true);
                    }
                    ImGui::EndChild();
                    ImGui::PopStyleColor();
                    {
                        const StageProfileMeta& csm = stage_profile_meta(static_cast<sim::StageId>(
                            std::clamp(ui.online.create_stage, 0, static_cast<int>(sim::kStageCount - 1u))));
                        ui::ScopedFont mf(ui.fonts.mono);
                        ImGui::PushTextWrapPos(0.0f);
                        ImGui::TextColored(ui::to_imvec4(ui::kTextMuted), "%s", csm.blurb);
                        ImGui::PopTextWrapPos();
                    }

                    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(4.0f, 3.0f));
                    if (ImGui::BeginTable("##CRSettingsTbl", 2, ImGuiTableFlags_SizingFixedFit)) {
                        ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 96.0f);
                        ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch);

                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        ImGui::AlignTextToFramePadding();
                        ImGui::TextColored(ui::to_imvec4(ui::kTextSecondary), "Stocks");
                        ImGui::TableSetColumnIndex(1);
                        ImGui::SetNextItemWidth(-FLT_MIN);
                        ImGui::SliderInt("##CRStk", &ui.online.create_stocks, 1, 9);

                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        ImGui::AlignTextToFramePadding();
                        ImGui::TextColored(ui::to_imvec4(ui::kTextSecondary), "Max Players");
                        ImGui::TableSetColumnIndex(1);
                        ImGui::SetNextItemWidth(-FLT_MIN);
                        ImGui::SliderInt("##CRMax", &ui.online.create_max_players, 2, 6);

                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        ImGui::AlignTextToFramePadding();
                        ImGui::TextColored(ui::to_imvec4(ui::kTextSecondary), "Input Delay");
                        ImGui::TableSetColumnIndex(1);
                        ImGui::SetNextItemWidth(-FLT_MIN);
                        ImGui::SliderInt("##CRDly", &ui.online.create_input_delay, 1, 4, "%df");

                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        ImGui::AlignTextToFramePadding();
                        ImGui::TextColored(ui::to_imvec4(ui::kTextSecondary), "Items");
                        ImGui::TableSetColumnIndex(1);
                        const int cr_it_d = draw_cyber_stepper(
                            "CRItmStep", kCrItemNames[display_cr_items], 132.0f, !display_ranked);
                        if (cr_it_d != 0 && !display_ranked) {
                            ui.online.create_items_mode = (display_cr_items + cr_it_d + 4) % 4;
                            ui.online.create_items_manual = true;
                        }
                        if (display_ranked && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                            ImGui::SetTooltip("Items are disabled in Ranked matches");
                        }

                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        ImGui::AlignTextToFramePadding();
                        ImGui::TextColored(ui::to_imvec4(ui::kTextSecondary), "Ultimates");
                        ImGui::TableSetColumnIndex(1);
                        const int cr_ult_d = draw_cyber_stepper(
                            "CRUltStep",
                            display_ranked ? "OFF (Ranked)" : (display_cr_ult ? "ON" : "OFF"),
                            132.0f,
                            !display_ranked);
                        if (cr_ult_d != 0 && !display_ranked) {
                            ui.online.create_ultimates_enabled = !ui.online.create_ultimates_enabled;
                            ui.online.create_ultimates_manual = true;
                        }
                        if (display_ranked && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                            ImGui::SetTooltip("Ultimates are locked OFF in Ranked matches");
                        }

                        ImGui::EndTable();
                    }
                    ImGui::PopStyleVar();

                    ImGui::Spacing();
                    ImGui::BeginDisabled(!can_rank);
                    if (ImGui::Checkbox("Ranked (ELO)##CRRank", &display_ranked)) {
                        ui.online.create_ranked = display_ranked;
                        if (!ui.online.create_hazards_manual) {
                            ui.online.create_hazards_enabled = !display_ranked;
                        }
                        if (!ui.online.create_ultimates_manual) {
                            ui.online.create_ultimates_enabled = !display_ranked;
                        }
                    }
                    ImGui::EndDisabled();
                    if (!can_rank && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                        ImGui::SetTooltip("Sign in with an account and use Default Online Rules for Ranked matches");
                    }
                    ImGui::SameLine(0.0f, 18.0f);
                    if (ImGui::Checkbox("Stage Hazards##CRHz", &ui.online.create_hazards_enabled)) {
                        ui.online.create_hazards_manual = true;
                    }
                    if (ImGui::IsItemHovered()) {
                        ImGui::SetTooltip("Casual defaults ON, Ranked defaults OFF (always toggleable)");
                    }

                    if (ImGui::Checkbox("Use Default Online Rules", &ui.online.config.use_default_online_rules)) {
                        ui.online.config_dirty = true;
                    }
                    if (ui.frontend.show_perf_telemetry || !ui.online.config.use_default_online_rules) {
                        ui::ScopedFont mf(ui.fonts.mono);
                        ImGui::TextColored(
                            ui::to_imvec4(ui::kTextMuted),
                            "Rules CHK: 0x%016llX",
                            static_cast<unsigned long long>(active_rchk));
                    }

                    ImGui::Spacing();
                    ImGui::BeginDisabled(!in_browser);
                    if (ui::cyber_button("CREATE GAME##CRCreate", ImVec2(-1.0f, 40.0f), ui::CyberButtonStyle::Primary, &ui.fonts)) {
                        std::string cr_pw(ui.online.create_password);
                        wipe_password_buf(ui.online.create_password, sizeof(ui.online.create_password));
                        const bool final_ranked = can_rank && ui.online.create_ranked;
                        oc.create_room(
                            ui.online.create_room_name,
                            cr_pw,
                            static_cast<uint8_t>(ui.online.create_stage),
                            static_cast<uint8_t>(ui.online.create_stocks),
                            static_cast<uint8_t>(ui.online.create_max_players),
                            static_cast<uint8_t>(ui.online.create_input_delay),
                            final_ranked,
                            ui.online.create_hazards_enabled,
                            static_cast<uint8_t>(final_ranked ? 0 : std::clamp(ui.online.create_items_mode, 0, 3)),
                            final_ranked ? false : ui.online.create_ultimates_enabled,
                            now_ms);
                        net::secure_wipe(cr_pw);
                    }
                    ImGui::EndDisabled();
                }
                ui::end_cyber_panel();
            }
        }
    }
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);

    // Optional Move List Modal triggered from Online Lobby "View Moves"
    if (cstate == net::OnlineClientState::InLobby && ui.online.show_lobby_move_list) {
        const float mw = std::min(940.0f, std::max(640.0f, pf.w - 36.0f));
        const float mh = std::min(600.0f, std::max(440.0f, pf.h - 36.0f));
        ImGui::SetNextWindowPos(
            ImVec2(pf.x + pf.w * 0.5f, pf.y + pf.h * 0.5f),
            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(ImVec2(mw, mh), ImGuiCond_Always);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f, 12.0f));
        if (ui.frontend.focus_tracker.reset_move_list_modal) {
            ImGui::SetNextWindowFocus();
        }
        if (ImGui::Begin("##EdgecaseLobbyMoveListModal", nullptr, mflags)) {
            const ImVec2 wpos = ImGui::GetWindowPos();
            const ImVec2 wsz = ImGui::GetWindowSize();
            ui::draw_chamfer_panel(
                ImGui::GetWindowDrawList(),
                wpos, ImVec2(wpos.x + wsz.x, wpos.y + wsz.y),
                ui::kBgPanel.with_alpha(0.98f),
                ui::kAccentOrange.with_alpha(0.82f),
                14.0f, 0.0f, 14.0f, 0.0f,
                ui::UiColor{0.0f, 0.0f, 0.0f, 0.0f}, 0.0f,
                ui::kAccentOrange, 3.5f);
            const float hdr_y = ImGui::GetCursorPosY();
            {
                ui::ScopedFont tf(ui.fonts.heading);
                ImGui::TextColored(ui::to_imvec4(ui::kAccentOrange), "FIGHTER MOVE LIST");
            }
            const float cl_w = 104.0f;
            ImGui::SameLine(std::max(260.0f, wsz.x - 18.0f - cl_w));
            ImGui::SetCursorPosY(hdr_y);
            if (ui::cyber_button("CLOSE##LobMLClose", ImVec2(cl_w, 28.0f), ui::CyberButtonStyle::Secondary, &ui.fonts)) {
                ui.online.show_lobby_move_list = false;
            }
            if (ui.frontend.focus_tracker.reset_move_list_modal) {
                ImGui::SetItemDefaultFocus();
            }
            ImGui::Spacing();
            const bool p1_gp = (input.slots()[0].kind == InputSourceKind::Gamepad);
            draw_move_list_panel(ui.move_list_preview_char, input.controls(), 0u, p1_gp, ui, true);
        }
        ImGui::End();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(2);
    }
}

}  // namespace edgecase::app

#include "app/online_ui.hpp"

#include "app/debug_ui.hpp"
#include "app/input_driver.hpp"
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
    volatile char* p = buf;
    for (std::size_t i = 0u; i < n; ++i) {
        p[i] = '\0';
    }
}

void reset_presentation_to_defaults(LabUiState& ui) noexcept {
    ui.online.presentation = MatchPresentationMeta{};
    ui.highlights.player_color_slots = {0u, 1u, 2u, 3u, 4u, 5u};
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

void draw_color_swatch_row(uint8_t current_color, bool editable, uint8_t& out_color, bool& out_changed) {
    out_color = current_color;
    out_changed = false;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (uint8_t c = 0u; c < static_cast<uint8_t>(sim::kMaxPlayers); ++c) {
        if (c > 0u) {
            ImGui::SameLine(0.0f, 4.0f);
        }
        const auto rgba = player_accent_color(c);
        const ui::UiColor col{rgba[0], rgba[1], rgba[2], 1.0f};
        const ImVec2 p = ImGui::GetCursorScreenPos();
        constexpr float kSz = 16.0f;
        char id_buf[24]{};
        std::snprintf(id_buf, sizeof(id_buf), "##ColSw%u", static_cast<unsigned>(c));
        if (editable) {
            if (ImGui::InvisibleButton(id_buf, ImVec2(kSz, kSz))) {
                out_color = c;
                out_changed = true;
            }
        } else {
            ImGui::Dummy(ImVec2(kSz, kSz));
        }
        const bool sel = (c == current_color);
        dl->AddCircleFilled(
            ImVec2(p.x + kSz * 0.5f, p.y + kSz * 0.5f),
            sel ? 6.8f : 5.4f,
            ui::to_col32(col), 16);
        if (sel) {
            dl->AddCircle(
                ImVec2(p.x + kSz * 0.5f, p.y + kSz * 0.5f),
                7.6f, ui::to_col32(ui::kTextPrimary), 16, 1.8f);
        }
    }
}

void draw_match_results_overlay(SessionController& session, LabUiState& ui, uint64_t now_ms) {
    const MatchResult& mr = session.match_result();
    if (!mr.match_over || mr.dismissed) {
        return;
    }

    const ImGuiIO& io = ImGui::GetIO();
    const float disp_w = io.DisplaySize.x;
    const float disp_h = io.DisplaySize.y;
    const float win_w = std::min(640.0f, std::max(400.0f, disp_w - 40.0f));

    ImGui::GetBackgroundDrawList()->AddRectFilled(
        ImVec2(0.0f, 0.0f), ImVec2(disp_w, disp_h),
        ui::to_col32(ui::kBgVoid.with_alpha(0.58f)));

    ImGui::SetNextWindowPos(ImVec2(disp_w * 0.5f, disp_h * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(win_w, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.96f);
    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings;

    if (ImGui::Begin("##EdgecaseMatchResults", nullptr, flags)) {
        const ImVec2 wpos = ImGui::GetWindowPos();
        const ImVec2 wsz = ImGui::GetWindowSize();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const bool is_draw = (mr.winner_slot == net::kDrawWinnerSlot);
        ui::UiColor top_accent = ui::kAccentAmber;
        if (!is_draw && mr.winner_slot < sim::kMaxPlayers) {
            const auto acc = player_accent_color(ui.online.presentation.color_slots[mr.winner_slot]);
            top_accent = ui::UiColor{acc[0], acc[1], acc[2], 1.0f};
        }
        dl->AddRectFilled(
            wpos, ImVec2(wpos.x + wsz.x, wpos.y + 4.0f),
            ui::to_col32(top_accent), 6.0f, ImDrawFlags_RoundCornersTop);

        ImGui::Spacing();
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
            headline = "DRAW  -  DOUBLE KO!";
        } else if (mr.winner_slot < sim::kMaxPlayers) {
            if (ui.online.presentation.use_player_names &&
                !ui.online.presentation.player_names[mr.winner_slot].empty()) {
                headline = ui.online.presentation.player_names[mr.winner_slot] + " WINS!";
            } else {
                headline = "PLAYER " + std::to_string(static_cast<unsigned>(mr.winner_slot + 1u)) + " WINS!";
            }
        }
        {
            ui::ScopedFont df(ui.fonts.display);
            ImGui::TextColored(ui::to_imvec4(top_accent), "%s", headline.c_str());
        }

        ImGui::Spacing();
        if (ui::begin_card("##ResultsStandingsCard", "FINAL STANDINGS", &ui.fonts)) {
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

            if (ImGui::BeginTable("##StandingsTbl", 6, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH)) {
                ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, 32.0f);
                ImGui::TableSetupColumn("Player", ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableSetupColumn("Fighter", ImGuiTableColumnFlags_WidthFixed, 86.0f);
                ImGui::TableSetupColumn("Stocks", ImGuiTableColumnFlags_WidthFixed, 52.0f);
                ImGui::TableSetupColumn("Dmg", ImGuiTableColumnFlags_WidthFixed, 56.0f);
                ImGui::TableSetupColumn("ELO", ImGuiTableColumnFlags_WidthFixed, 142.0f);
                ImGui::TableHeadersRow();

                for (uint8_t slot : order) {
                    ImGui::TableNextRow();
                    const auto acc = player_accent_color(ui.online.presentation.color_slots[slot]);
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
                        ImGui::TextColored(acc_v4, "P%u", static_cast<unsigned>(slot + 1u));
                    }

                    ImGui::TableSetColumnIndex(2);
                    ImGui::TextUnformatted(
                        character_label(ui.content_meta, static_cast<uint8_t>(session.active_roster()[slot])));

                    ImGui::TableSetColumnIndex(3);
                    {
                        ui::ScopedFont mf(ui.fonts.mono);
                        ImGui::Text("%u", static_cast<unsigned>(mr.remaining_stocks[slot]));
                    }

                    ImGui::TableSetColumnIndex(4);
                    {
                        ui::ScopedFont mf(ui.fonts.mono);
                        ImGui::Text("%.0f%%", static_cast<double>(mr.final_damage_pct[slot]));
                    }

                    ImGui::TableSetColumnIndex(5);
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
        ui::end_card();

        if (is_online) {
            const auto rstats = session.rollback_stats();
            {
                ui::ScopedFont mf(ui.fonts.mono);
                ImGui::TextColored(
                    ui::to_imvec4(ui::kTextSecondary),
                    "Frame %u  |  Ping %ums  |  Rollbacks %llu  |",
                    mr.final_frame,
                    ui.online.client.ping_ms(),
                    static_cast<unsigned long long>(rstats.rollback_count));
                ImGui::SameLine(0.0f, 6.0f);
                ImGui::TextColored(
                    ui::to_imvec4(rstats.desync_count == 0u ? ui::kStatusSuccess : ui::kStatusDanger),
                    "Desyncs %llu",
                    static_cast<unsigned long long>(rstats.desync_count));
            }
            ImGui::Spacing();
            if (ui::primary_button("Return to Lobby", ImVec2(170.0f, 32.0f))) {
                session.end_online_match();
                reset_presentation_to_defaults(ui);
                ui.online.client.return_to_lobby(now_ms);
                ui.online.modal_open = true;
                ui.online.match_end_reported = false;
                ui.online.leaderboard_fetched = false;
                ui.online.profile_fetched = false;
            }
            ImGui::SameLine(0.0f, 10.0f);
            if (ui::danger_button("Leave Room", ImVec2(120.0f, 32.0f))) {
                session.end_online_match();
                reset_presentation_to_defaults(ui);
                ui.online.client.leave_room(now_ms);
                ui.online.modal_open = true;
                ui.online.match_end_reported = false;
                ui.online.leaderboard_fetched = false;
                ui.online.profile_fetched = false;
            }
        } else {
            ImGui::Spacing();
            if (ui::primary_button("Rematch", ImVec2(140.0f, 32.0f))) {
                session.reset_match(session.mode(), session.player_count(), session.starting_stocks());
            }
            ImGui::SameLine(0.0f, 10.0f);
            if (ui::ghost_button("Close", ImVec2(100.0f, 32.0f))) {
                session.dismiss_local_match_result();
            }
        }
    }
    ImGui::End();
}

void draw_leaderboard_tab(LabUiState& ui, uint64_t now_ms) {
    auto& oc = ui.online.client;
    const bool in_browser = (oc.state() == net::OnlineClientState::InBrowser);
    const float body_h = std::max(240.0f, ImGui::GetContentRegionAvail().y - 4.0f);

    ImGui::PushStyleColor(ImGuiCol_ChildBg, ui::to_imvec4(ui::kBgCard));
    ImGui::PushStyleColor(ImGuiCol_Border, ui::to_imvec4(ui::kBorderSubtle));
    if (ImGui::BeginChild("##LeaderboardPane", ImVec2(0.0f, body_h), ImGuiChildFlags_Borders)) {
        ui::section_label("GLOBAL LEADERBOARD", &ui.fonts);
        ImGui::SameLine(0.0f, 12.0f);
        ImGui::BeginDisabled(!in_browser);
        if (ui::ghost_button("Refresh##LbRef", ImVec2(0.0f, 0.0f), true)) {
            oc.request_leaderboard(now_ms);
        }
        ImGui::EndDisabled();
        ImGui::SameLine(0.0f, 12.0f);
        {
            ui::ScopedFont mf(ui.fonts.mono);
            ImGui::TextColored(
                ui::to_imvec4(ui::kTextMuted),
                "%u Ranked Accounts  (click any player to inspect profile)",
                oc.total_accounts());
        }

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
                in_browser ? "No registered accounts yet — register above and play a Ranked match!"
                           : "Connect to a server above to view the global leaderboard.");
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor(2);
}

void draw_profile_tab(LabUiState& ui, uint64_t now_ms) {
    auto& oc = ui.online.client;
    const bool in_browser = (oc.state() == net::OnlineClientState::InBrowser);
    const float body_h = std::max(240.0f, ImGui::GetContentRegionAvail().y - 4.0f);

    ImGui::PushStyleColor(ImGuiCol_ChildBg, ui::to_imvec4(ui::kBgCard));
    ImGui::PushStyleColor(ImGuiCol_Border, ui::to_imvec4(ui::kBorderSubtle));
    if (ImGui::BeginChild("##ProfilePane", ImVec2(0.0f, body_h), ImGuiChildFlags_Borders)) {
        ui::section_label("PLAYER PROFILE & RECENT MATCHES", &ui.fonts);

        ImGui::SetNextItemWidth(190.0f);
        const bool enter_lookup = ImGui::InputTextWithHint(
            "##ProfLookup", "Lookup username...", ui.online.profile_lookup, sizeof(ui.online.profile_lookup),
            ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::SameLine(0.0f, 6.0f);
        ImGui::BeginDisabled(!in_browser);
        if (enter_lookup || ui::primary_button("View##ProfView", ImVec2(64.0f, 0.0f), true)) {
            oc.request_profile(ui.online.profile_lookup, now_ms);
        }
        if (!oc.is_guest()) {
            ImGui::SameLine(0.0f, 6.0f);
            if (ui::ghost_button("My Profile", ImVec2(0.0f, 0.0f), true)) {
                std::snprintf(ui.online.profile_lookup, sizeof(ui.online.profile_lookup),
                              "%s", oc.player_name().c_str());
                oc.request_profile(oc.player_name(), now_ms);
            }
        }
        ImGui::SameLine(0.0f, 6.0f);
        if (ui::ghost_button("Refresh##ProfRef", ImVec2(0.0f, 0.0f), true)) {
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
        if (!in_browser) {
            ImGui::TextColored(
                ui::to_imvec4(ui::kTextMuted),
                "Connect to a server above to inspect player profiles and match history.");
        } else if (prof.found == 0u) {
            ImGui::TextColored(
                ui::to_imvec4(ui::kTextMuted),
                oc.is_guest()
                    ? "You are signed in as a Guest. Sign in with an account or look up a player above."
                    : "No profile loaded yet — enter a username above or click My Profile.");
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
    ImGui::EndChild();
    ImGui::PopStyleColor(2);
}

}  // namespace

uint64_t effective_online_rules_checksum(
    const SessionController& session,
    const OnlineUiState& online) noexcept {
    if (online.config.use_default_online_rules) {
        return sim::checksum_rules(sim::SimRules::defaults());
    }
    return sim::checksum_rules(session.rules());
}

void wipe_online_password_buffer(OnlineUiState& online) noexcept {
    wipe_password_buf(online.auth_password, sizeof(online.auth_password));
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
        const uint64_t def_chk = sim::checksum_rules(sim::SimRules::defaults());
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
            ui.online.modal_open = true;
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
        ui.online.modal_open = false;
        ui.show_lab_drawer = false;
        ui.online.waiting_for_peers = false;
        ui.online.match_end_reported = false;
        ui.online.status_banner_msg.clear();
    }

    // 2. Handle mid-match peer disconnect -> cleanly return to Lobby with banner
    std::string dc_reason;
    if (ui.online.client.consume_peer_disconnected_event(dc_reason)) {
        if (session.mode() == SessionMode::OnlineMatch) {
            session.end_online_match();
        }
        reset_presentation_to_defaults(ui);
        ui.online.waiting_for_peers = false;
        ui.online.match_end_reported = false;
        ui.online.status_banner_msg = "Error: " + dc_reason;
        ui.online.modal_open = true;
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

void draw_online_overlay_and_results(
    SessionController& session,
    LabUiState& ui,
    uint64_t now_ms) {
    // 1. Match Results Overlay (both OnlineMatch and LocalVersus stock matches)
    if (session.match_result().match_over && !session.match_result().dismissed) {
        draw_match_results_overlay(session, ui, now_ms);
        return;
    }

    // 2. Online Server Browser, Auth, Leaderboard, Profile & Pre-Match Lobby Modal
    if (!ui.online.modal_open || session.mode() == SessionMode::OnlineMatch) {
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
    const float modal_w = std::min(1040.0f, std::max(660.0f, disp_w - 44.0f));
    const float modal_h = std::min(660.0f, std::max(460.0f, disp_h - 44.0f));

    ImGui::GetBackgroundDrawList()->AddRectFilled(
        ImVec2(0.0f, 0.0f), ImVec2(disp_w, disp_h),
        ui::to_col32(ui::kBgVoid.with_alpha(0.68f)));

    ImGui::SetNextWindowPos(ImVec2(disp_w * 0.5f, disp_h * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(modal_w, modal_h), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.97f);
    const ImGuiWindowFlags mflags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings;

    if (ImGui::Begin("##EdgecaseOnlineModal", nullptr, mflags)) {
        auto& oc = ui.online.client;
        const net::OnlineClientState cstate = oc.state();
        const uint64_t def_rules_chk = sim::checksum_rules(sim::SimRules::defaults());
        const uint64_t active_rchk = effective_online_rules_checksum(session, ui.online);

        // ---- Top Connection & Account Header Card ----
        if (ui::begin_card("##OnlineHeaderCard", nullptr, &ui.fonts)) {
            ui::badge_pill("EDGECASE ONLINE", ui::kAccentOrange, ui::kBgVoid, &ui.fonts);
            ImGui::SameLine(0.0f, 10.0f);

            if (cstate == net::OnlineClientState::Disconnected) {
                if (ui::toggle_pill("Sign In", ui.online.auth_mode == 0, true)) {
                    ui.online.auth_mode = 0;
                    ui.online.config.prefer_guest = false;
                    ui.online.config_dirty = true;
                }
                ImGui::SameLine(0.0f, 4.0f);
                if (ui::toggle_pill("Register", ui.online.auth_mode == 1, true)) {
                    ui.online.auth_mode = 1;
                    ui.online.config.prefer_guest = false;
                    ui.online.config_dirty = true;
                }
                ImGui::SameLine(0.0f, 4.0f);
                if (ui::toggle_pill("Guest", ui.online.auth_mode == 2, true)) {
                    ui.online.auth_mode = 2;
                    ui.online.config.prefer_guest = true;
                    ui.online.config_dirty = true;
                }

                ImGui::SameLine(0.0f, 12.0f);
                char srv_buf[100]{};
                std::snprintf(srv_buf, sizeof(srv_buf), "%s", ui.online.config.server_address.c_str());
                ImGui::SetNextItemWidth(175.0f);
                if (ImGui::InputText("Server##OnSrv", srv_buf, sizeof(srv_buf))) {
                    ui.online.config.server_address = srv_buf;
                    ui.online.config.custom_server_address = true;
                    ui.online.config_dirty = true;
                }
                if (ui.online.config.custom_server_address &&
                    ui.online.config.server_address != EDGECASE_DEFAULT_SERVER) {
                    ImGui::SameLine(0.0f, 4.0f);
                    if (ui::ghost_button("Default##SrvRst", ImVec2(0.0f, 0.0f), true)) {
                        ui.online.config.server_address = EDGECASE_DEFAULT_SERVER;
                        ui.online.config.custom_server_address = false;
                        ui.online.config_dirty = true;
                    }
                }

                ImGui::SameLine(0.0f, 8.0f);
                ui::badge_pill("OFFLINE", ui::kBgInput, ui::kTextMuted, &ui.fonts, true);
                ImGui::SameLine(0.0f, 6.0f);
                {
                    char vpill[32]{};
                    std::snprintf(
                        vpill, sizeof(vpill), "v%.*s",
                        static_cast<int>(current_app_version().size()), current_app_version().data());
                    ui::badge_pill(vpill, ui::kBgInput, ui::kTextSecondary, &ui.fonts, true);
                }
                ImGui::SameLine(0.0f, 6.0f);
                {
                    const UpdateStatusSnapshot upd_hdr = ui.updater.snapshot();
                    const bool upd_busy =
                        upd_hdr.phase == UpdaterPhase::Checking ||
                        upd_hdr.phase == UpdaterPhase::Downloading ||
                        upd_hdr.phase == UpdaterPhase::Verifying ||
                        upd_hdr.phase == UpdaterPhase::Staging ||
                        upd_hdr.phase == UpdaterPhase::ReadyToRestart;
                    ImGui::BeginDisabled(upd_busy);
                    if (ui::ghost_button(upd_hdr.phase == UpdaterPhase::Checking ? "Checking..." : "Check Updates", ImVec2(0.0f, 0.0f), true)) {
                        ui.updater.start_check(true);
                    }
                    ImGui::EndDisabled();
                }
                ImGui::SameLine(0.0f, 8.0f);
                if (ui::ghost_button("Back to Arena")) {
                    wipe_password_buf(ui.online.auth_password, sizeof(ui.online.auth_password));
                    ui.online.modal_open = false;
                }

                // Row 2: Credentials / Guest Name + CTA + Quick Sign In
                ImGui::Spacing();
                if (ui.online.auth_mode == 2) {
                    char name_buf[32]{};
                    std::snprintf(name_buf, sizeof(name_buf), "%s", ui.online.config.player_name.c_str());
                    ImGui::SetNextItemWidth(160.0f);
                    const bool enter_guest = ImGui::InputTextWithHint(
                        "##OnGuestName", "Guest name...", name_buf, sizeof(name_buf),
                        ImGuiInputTextFlags_EnterReturnsTrue);
                    if (std::strcmp(name_buf, ui.online.config.player_name.c_str()) != 0) {
                        ui.online.config.player_name = name_buf;
                        ui.online.config_dirty = true;
                    }
                    ImGui::SameLine(0.0f, 8.0f);
                    if (enter_guest || ui::primary_button("Connect as Guest", ImVec2(148.0f, 0.0f))) {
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
                    ImGui::SetNextItemWidth(145.0f);
                    if (ImGui::InputTextWithHint("##AuthUser", "Username", user_buf, sizeof(user_buf))) {
                        ui.online.auth_form_draft.set_username(user_buf);
                    }
                    ImGui::SameLine(0.0f, 8.0f);
                    ImGui::SetNextItemWidth(145.0f);
                    const bool enter_pw = ImGui::InputTextWithHint(
                        "##AuthPass", "Password", ui.online.auth_password, sizeof(ui.online.auth_password),
                        ImGuiInputTextFlags_Password | ImGuiInputTextFlags_EnterReturnsTrue);
                    ImGui::SameLine(0.0f, 8.0f);
                    const char* cta_lbl = (ui.online.auth_mode == 0) ? "Sign In" : "Create Account";
                    if (enter_pw || ui::primary_button(cta_lbl, ImVec2(128.0f, 0.0f))) {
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

                net::Bytes32 saved_tok{};
                if (has_saved_token_for_server(ui.online.config, saved_tok)) {
                    ImGui::SameLine(0.0f, 12.0f);
                    char qbtn[64]{};
                    std::snprintf(qbtn, sizeof(qbtn), "Quick Sign In (%s)", ui.online.config.auth_username.c_str());
                    if (ui::primary_button(qbtn)) {
                        ui.online.status_banner_msg.clear();
                        wipe_password_buf(ui.online.auth_password, sizeof(ui.online.auth_password));
                        (void)oc.connect_with_token(
                            ui.online.config.server_address,
                            ui.online.config.auth_username,
                            saved_tok,
                            active_rchk,
                            now_ms);
                    }
                }
            } else {
                // Connected / Connecting compact identity bar
                {
                    ui::ScopedFont hf(ui.fonts.heading);
                    ImGui::TextColored(ui::to_imvec4(ui::kTextPrimary), "%s", oc.player_name().c_str());
                }
                ImGui::SameLine(0.0f, 8.0f);
                if (!oc.is_guest() && oc.account_id() != 0u) {
                    char elo_pill[32]{};
                    std::snprintf(elo_pill, sizeof(elo_pill), "%d ELO", oc.elo());
                    ui::badge_pill(elo_pill, ui::rgba_hex(0x2B2214u), ui::kAccentAmber, &ui.fonts, true);
                } else {
                    ui::badge_pill("GUEST", ui::kBgInput, ui::kTextMuted, &ui.fonts, true);
                }

                ImGui::SameLine(0.0f, 8.0f);
                if (cstate == net::OnlineClientState::Connecting) {
                    ui::badge_pill("CONNECTING...", ui::kAccentAmber, ui::kBgVoid, &ui.fonts, true);
                } else {
                    char ping_lbl[32]{};
                    std::snprintf(ping_lbl, sizeof(ping_lbl), "ONLINE  %ums", oc.ping_ms());
                    ui::badge_pill(ping_lbl, ui::rgba_hex(0x13261Bu), ui::kStatusSuccess, &ui.fonts, true);
                }

                ImGui::SameLine(0.0f, 12.0f);
                if (!oc.is_guest()) {
                    if (ui::danger_button("Sign Out", ImVec2(82.0f, 0.0f))) {
                        clear_saved_auth_token(ui.online.config);
                        ui.online.config_dirty = true;
                        oc.disconnect();
                        ui.online.status_banner_msg.clear();
                    }
                    ImGui::SameLine(0.0f, 6.0f);
                }
                if (ui::ghost_button("Disconnect", ImVec2(92.0f, 0.0f))) {
                    oc.disconnect();
                    ui.online.status_banner_msg.clear();
                }
                ImGui::SameLine(0.0f, 8.0f);
                {
                    char vpill[32]{};
                    std::snprintf(
                        vpill, sizeof(vpill), "v%.*s",
                        static_cast<int>(current_app_version().size()), current_app_version().data());
                    ui::badge_pill(vpill, ui::kBgInput, ui::kTextSecondary, &ui.fonts, true);
                }
                ImGui::SameLine(0.0f, 6.0f);
                {
                    const UpdateStatusSnapshot upd_hdr = ui.updater.snapshot();
                    const bool upd_busy =
                        upd_hdr.phase == UpdaterPhase::Checking ||
                        upd_hdr.phase == UpdaterPhase::Downloading ||
                        upd_hdr.phase == UpdaterPhase::Verifying ||
                        upd_hdr.phase == UpdaterPhase::Staging ||
                        upd_hdr.phase == UpdaterPhase::ReadyToRestart;
                    ImGui::BeginDisabled(upd_busy);
                    if (ui::ghost_button(upd_hdr.phase == UpdaterPhase::Checking ? "Checking..." : "Check Updates", ImVec2(0.0f, 0.0f), true)) {
                        ui.updater.start_check(true);
                    }
                    ImGui::EndDisabled();
                }
                ImGui::SameLine(0.0f, 8.0f);
                if (ui::ghost_button("Back to Arena")) {
                    ui.online.modal_open = false;
                }
            }
        }
        ui::end_card();

        // Update / Protocol-Mismatch Notice Banner (Milestone 3.3)
        {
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

            if (show_update_banner) {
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
                        ImGui::TextColored(
                            ui::to_imvec4(ui::kTextPrimary),
                            "%s", upd.error_message.c_str());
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
                                ImGui::TextColored(
                                    ui::to_imvec4(ui::kTextSecondary),
                                    "%s", upd.manifest.notes.c_str());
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
        }

        // Status / Error / MOTD Banner
        if (!oc.last_error().empty()) {
            ui::status_banner("Error: " + oc.last_error());
        } else if (!ui.online.status_banner_msg.empty()) {
            ui::status_banner(ui.online.status_banner_msg);
        } else if (!oc.motd().empty() && cstate == net::OnlineClientState::InBrowser) {
            ui::status_banner(oc.motd());
        }

        // ---- VIEW A: PRE-MATCH LOBBY ----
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

            if (ui::begin_card("##LobbyHeaderCard", "PRE-MATCH LOBBY", &ui.fonts)) {
                {
                    ui::ScopedFont hf(ui.fonts.heading);
                    ImGui::TextColored(ui::to_imvec4(ui::kTextPrimary), "%s", room.room_name.c_str());
                }
                ImGui::SameLine(0.0f, 10.0f);
                ui::badge_pill(is_host ? "YOU ARE HOST" : "MEMBER",
                               is_host ? ui::kAccentOrange : ui::kBgInput,
                               is_host ? ui::kBgVoid : ui::kTextSecondary,
                               &ui.fonts, true);
                ImGui::SameLine(0.0f, 8.0f);
                if (room.ranked != 0u) {
                    ui::badge_pill("RANKED (ELO)", ui::kAccentOrange, ui::kBgVoid, &ui.fonts, true);
                } else {
                    ui::badge_pill("CASUAL", ui::kBgInput, ui::kTextMuted, &ui.fonts, true);
                }
                ImGui::SameLine(0.0f, 8.0f);
                if (room.rules_checksum == active_rchk) {
                    ui::badge_pill("RULES SYNCED", ui::rgba_hex(0x13261Bu), ui::kStatusSuccess, &ui.fonts, true);
                } else {
                    ui::badge_pill("RULES MISMATCH", ui::kDangerBg, ui::kDangerText, &ui.fonts, true);
                    ImGui::SameLine(0.0f, 8.0f);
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
                    bool settings_dirty = false;

                    ImGui::SetNextItemWidth(165.0f);
                    if (ImGui::BeginCombo("Stage##LobSt", stage_label(ui.content_meta, static_cast<uint8_t>(st_i)))) {
                        for (int s = 0; s < static_cast<int>(sim::kStageCount); ++s) {
                            const bool sel = (s == st_i);
                            if (ImGui::Selectable(stage_label(ui.content_meta, static_cast<uint8_t>(s)), sel)) {
                                st_i = s;
                                settings_dirty = true;
                            }
                        }
                        ImGui::EndCombo();
                    }
                    ImGui::SameLine(0.0f, 10.0f);
                    ImGui::SetNextItemWidth(85.0f);
                    if (ImGui::SliderInt("Stocks##LobStk", &stk_i, 1, 9)) {
                        settings_dirty = true;
                    }
                    ImGui::SameLine(0.0f, 10.0f);
                    ImGui::SetNextItemWidth(85.0f);
                    if (ImGui::SliderInt("Max##LobMax", &maxp_i, std::max(2, static_cast<int>(room.members.size())), 6)) {
                        settings_dirty = true;
                    }
                    ImGui::SameLine(0.0f, 10.0f);
                    ImGui::SetNextItemWidth(85.0f);
                    if (ImGui::SliderInt("Delay(f)##LobDly", &dly_i, 1, 4)) {
                        settings_dirty = true;
                    }
                    ImGui::SameLine(0.0f, 12.0f);
                    const bool can_toggle_ranked = !any_guest_in_room && (room.rules_checksum == def_rules_chk);
                    ImGui::BeginDisabled(!can_toggle_ranked && !ranked_b);
                    if (ImGui::Checkbox("Ranked##LobRnk", &ranked_b)) {
                        settings_dirty = true;
                    }
                    ImGui::EndDisabled();
                    if (!can_toggle_ranked && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                        ImGui::SetTooltip("Ranked requires all players signed in and Default Online Rules");
                    }
                    if (settings_dirty) {
                        oc.update_room_settings(
                            static_cast<uint8_t>(st_i),
                            static_cast<uint8_t>(stk_i),
                            static_cast<uint8_t>(maxp_i),
                            static_cast<uint8_t>(dly_i),
                            ranked_b,
                            now_ms);
                    }
                } else {
                    ui::ScopedFont mf(ui.fonts.mono);
                    ImGui::TextColored(
                        ui::to_imvec4(ui::kTextSecondary),
                        "Stage: %s  |  Stocks: %u  |  Players: %zu/%u  |  Input Delay: %uf",
                        stage_label(ui.content_meta, room.stage_id),
                        static_cast<unsigned>(room.stocks),
                        room.members.size(),
                        static_cast<unsigned>(room.max_players),
                        static_cast<unsigned>(room.input_delay));
                }
            }
            ui::end_card();

            const float body_h = std::max(210.0f, ImGui::GetContentRegionAvail().y - 54.0f);
            const float body_w = ImGui::GetContentRegionAvail().x;
            const float left_w = std::floor(body_w * 0.62f);
            const float right_w = std::max(200.0f, body_w - left_w - 10.0f);

            const net::LobbyMemberInfo* my_member = nullptr;
            for (const auto& m : room.members) {
                if (m.client_id == oc.client_id()) {
                    my_member = &m;
                    break;
                }
            }

            // Left: Player Roster
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ui::to_imvec4(ui::kBgCard));
            ImGui::PushStyleColor(ImGuiCol_Border, ui::to_imvec4(ui::kBorderSubtle));
            if (ImGui::BeginChild("##LobbyRosterPane", ImVec2(left_w, body_h), ImGuiChildFlags_Borders)) {
                ui::section_label("PLAYERS & LOADOUTS", &ui.fonts);
                for (uint8_t slot = 0u; slot < room.max_players && slot < sim::kMaxPlayers; ++slot) {
                    ImGui::PushID(400 + static_cast<int>(slot));
                    if (slot < room.members.size()) {
                        const net::LobbyMemberInfo& m = room.members[slot];
                        const bool is_me = (m.client_id == oc.client_id());
                        const bool m_host = (m.client_id == room.host_client_id);
                        const auto acc = player_accent_color(m.color_slot);

                        ImGui::TextColored(
                            ImVec4(acc[0], acc[1], acc[2], 1.0f),
                            "P%u  %s",
                            static_cast<unsigned>(slot + 1u), m.name.c_str());
                        if (m_host) {
                            ImGui::SameLine(0.0f, 6.0f);
                            ui::badge_pill("HOST", ui::kAccentOrange, ui::kBgVoid, &ui.fonts, true);
                        }
                        ImGui::SameLine(0.0f, 6.0f);
                        if (m.is_guest == 0u && m.account_id != 0u) {
                            char ebuf[24]{};
                            std::snprintf(ebuf, sizeof(ebuf), "%d ELO", m.elo);
                            ui::badge_pill(ebuf, ui::rgba_hex(0x2B2214u), ui::kAccentAmber, &ui.fonts, true);
                        } else {
                            ui::badge_pill("GUEST", ui::kBgInput, ui::kTextMuted, &ui.fonts, true);
                        }
                        ImGui::SameLine(0.0f, 6.0f);
                        {
                            char pbuf[20]{};
                            const uint32_t disp_ping = is_me ? oc.ping_ms() : static_cast<uint32_t>(m.ping_ms);
                            std::snprintf(pbuf, sizeof(pbuf), "%ums", disp_ping);
                            ui::badge_pill(pbuf, ui::kBgInput, ui::kTextSecondary, &ui.fonts, true);
                        }
                        ImGui::SameLine(0.0f, 6.0f);
                        if (m.in_results != 0u) {
                            ui::badge_pill("VIEWING RESULTS", ui::kAccentAmber, ui::kBgVoid, &ui.fonts, true);
                        } else if (m_host || m.ready != 0u) {
                            ui::badge_pill("READY", ui::rgba_hex(0x13261Bu), ui::kStatusSuccess, &ui.fonts, true);
                        } else {
                            ui::badge_pill("WAITING", ui::kBgInput, ui::kTextMuted, &ui.fonts, true);
                        }

                        if (is_me) {
                            ImGui::SetNextItemWidth(140.0f);
                            uint8_t new_char = m.character_id;
                            bool mem_changed = false;
                            if (ImGui::BeginCombo("##MyChar", character_label(ui.content_meta, m.character_id))) {
                                for (uint8_t ci = 0u; ci < static_cast<uint8_t>(sim::kCharacterCount); ++ci) {
                                    const bool sel = (ci == m.character_id);
                                    if (ImGui::Selectable(character_label(ui.content_meta, ci), sel)) {
                                        new_char = ci;
                                        mem_changed = true;
                                    }
                                }
                                ImGui::EndCombo();
                            }
                            ImGui::SameLine(0.0f, 10.0f);
                            uint8_t new_col = m.color_slot;
                            bool col_changed = false;
                            draw_color_swatch_row(m.color_slot, true, new_col, col_changed);
                            if (mem_changed || col_changed) {
                                ui.online.config.preferred_character = static_cast<int>(new_char);
                                ui.online.config.preferred_color = static_cast<int>(new_col);
                                ui.online.config_dirty = true;
                                oc.update_member(new_char, new_col, m.ready != 0u, now_ms);
                            }
                        } else {
                            ImGui::TextColored(
                                ui::to_imvec4(ui::kTextSecondary),
                                "    Fighter: %s", character_label(ui.content_meta, m.character_id));
                        }
                    } else {
                        ImGui::TextColored(
                            ui::to_imvec4(ui::kTextMuted),
                            "P%u  -  Open Slot", static_cast<unsigned>(slot + 1u));
                    }
                    ImGui::Separator();
                    ImGui::PopID();
                }
            }
            ImGui::EndChild();
            ImGui::PopStyleColor(2);

            ImGui::SameLine(0.0f, 10.0f);

            // Right: Lobby Chat
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ui::to_imvec4(ui::kBgCard));
            ImGui::PushStyleColor(ImGuiCol_Border, ui::to_imvec4(ui::kBorderSubtle));
            if (ImGui::BeginChild("##LobbyChatPane", ImVec2(right_w, body_h), ImGuiChildFlags_Borders)) {
                ui::section_label("LOBBY CHAT", &ui.fonts);
                const float chat_h = std::max(100.0f, ImGui::GetContentRegionAvail().y - 34.0f);
                ImGui::PushStyleColor(ImGuiCol_ChildBg, ui::to_imvec4(ui::kBgVoid));
                if (ImGui::BeginChild("##ChatScroll", ImVec2(0.0f, chat_h), ImGuiChildFlags_Borders)) {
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
                ImGui::PopStyleColor();

                ImGui::SetNextItemWidth(std::max(100.0f, ImGui::GetContentRegionAvail().x - 62.0f));
                const bool send_enter = ImGui::InputTextWithHint(
                    "##ChatInput", "Type a message...", ui.online.chat_input, sizeof(ui.online.chat_input),
                    ImGuiInputTextFlags_EnterReturnsTrue);
                ImGui::SameLine(0.0f, 6.0f);
                const bool send_btn = ImGui::Button("Send##ChatBtn", ImVec2(54.0f, 0.0f));
                if ((send_enter || send_btn) && ui.online.chat_input[0] != '\0') {
                    oc.send_chat(ui.online.chat_input, now_ms);
                    ui.online.chat_input[0] = '\0';
                    if (send_enter) {
                        ImGui::SetKeyboardFocusHere(-1);
                    }
                }
            }
            ImGui::EndChild();
            ImGui::PopStyleColor(2);

            // Footer Actions
            ImGui::Spacing();
            if (!is_host && my_member != nullptr) {
                const bool cur_ready = (my_member->ready != 0u);
                if (ui::toggle_pill(cur_ready ? "Ready!" : "Ready Up", cur_ready, false)) {
                    oc.update_member(my_member->character_id, my_member->color_slot, !cur_ready, now_ms);
                }
                ImGui::SameLine(0.0f, 10.0f);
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
                if (ui::primary_button("Start Match", ImVec2(140.0f, 30.0f))) {
                    oc.request_start_match(now_ms);
                }
                ImGui::EndDisabled();
                if (block_hint != nullptr) {
                    ImGui::SameLine(0.0f, 10.0f);
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextColored(ui::to_imvec4(ui::kTextMuted), "%s", block_hint);
                }
                ImGui::SameLine(0.0f, 12.0f);
            }
            if (ui::danger_button("Leave Room", ImVec2(112.0f, 30.0f))) {
                oc.leave_room(now_ms);
                ui.online.status_banner_msg.clear();
            }
        } else {
            // ---- VIEW B: ONLINE BROWSER TABS (Open Games | Leaderboard | Profile & History) ----
            const bool in_browser = (cstate == net::OnlineClientState::InBrowser);

            if (ui::toggle_pill("Open Games", ui.online.browser_tab == 0, false)) {
                ui.online.browser_tab = 0;
                if (in_browser) {
                    oc.request_room_list(now_ms);
                }
            }
            ImGui::SameLine(0.0f, 6.0f);
            if (ui::toggle_pill("Leaderboard", ui.online.browser_tab == 1, false)) {
                ui.online.browser_tab = 1;
            }
            ImGui::SameLine(0.0f, 6.0f);
            if (ui::toggle_pill("Profile & History", ui.online.browser_tab == 2, false)) {
                ui.online.browser_tab = 2;
            }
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
                const float left_w = std::floor(body_w * 0.63f);
                const float right_w = std::max(220.0f, body_w - left_w - 10.0f);

                // Left: Open Games Table
                ImGui::PushStyleColor(ImGuiCol_ChildBg, ui::to_imvec4(ui::kBgCard));
                ImGui::PushStyleColor(ImGuiCol_Border, ui::to_imvec4(ui::kBorderSubtle));
                if (ImGui::BeginChild("##BrowserRoomsPane", ImVec2(left_w, body_h), ImGuiChildFlags_Borders)) {
                    ui::section_label("OPEN GAMES", &ui.fonts);
                    ImGui::SameLine(0.0f, 12.0f);
                    ImGui::BeginDisabled(!in_browser);
                    if (ui::ghost_button("Refresh", ImVec2(0.0f, 0.0f), true)) {
                        oc.request_room_list(now_ms);
                    }
                    ImGui::EndDisabled();

                    const auto& rooms = oc.rooms();
                    if (ui.online.selected_room_idx >= static_cast<int>(rooms.size())) {
                        ui.online.selected_room_idx = -1;
                    }

                    const float tbl_h = std::max(
                        110.0f, ImGui::GetContentRegionAvail().y - (ui.online.show_join_pw_prompt ? 78.0f : 44.0f));
                    if (ImGui::BeginTable(
                            "##OpenGamesTbl", 7,
                            ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_ScrollY,
                            ImVec2(0.0f, tbl_h))) {
                        ImGui::TableSetupScrollFreeze(0, 1);
                        ImGui::TableSetupColumn("Room", ImGuiTableColumnFlags_WidthStretch);
                        ImGui::TableSetupColumn("Mode", ImGuiTableColumnFlags_WidthFixed, 68.0f);
                        ImGui::TableSetupColumn("Host", ImGuiTableColumnFlags_WidthFixed, 86.0f);
                        ImGui::TableSetupColumn("Stage", ImGuiTableColumnFlags_WidthFixed, 86.0f);
                        ImGui::TableSetupColumn("Players", ImGuiTableColumnFlags_WidthFixed, 54.0f);
                        ImGui::TableSetupColumn("Status", ImGuiTableColumnFlags_WidthFixed, 68.0f);
                        ImGui::TableSetupColumn("Rules", ImGuiTableColumnFlags_WidthFixed, 50.0f);
                        ImGui::TableHeadersRow();

                        for (int idx = 0; idx < static_cast<int>(rooms.size()); ++idx) {
                            const net::RoomSummary& rs = rooms[static_cast<std::size_t>(idx)];
                            ImGui::TableNextRow();
                            ImGui::TableSetColumnIndex(0);
                            char row_lbl[64]{};
                            std::snprintf(
                                row_lbl, sizeof(row_lbl), "%s%s##RmRow%u",
                                rs.has_password != 0u ? "[LOCK] " : "",
                                rs.room_name.c_str(),
                                rs.room_id);
                            const bool is_sel = (ui.online.selected_room_idx == idx);
                            if (ImGui::Selectable(row_lbl, is_sel, ImGuiSelectableFlags_SpanAllColumns)) {
                                ui.online.selected_room_idx = idx;
                                ui.online.show_join_pw_prompt = false;
                            }

                            ImGui::TableSetColumnIndex(1);
                            if (rs.ranked != 0u) {
                                ui::badge_pill("RANKED", ui::kAccentOrange, ui::kBgVoid, &ui.fonts, true);
                            } else {
                                ui::badge_pill("CASUAL", ui::kBgInput, ui::kTextMuted, &ui.fonts, true);
                            }

                            ImGui::TableSetColumnIndex(2);
                            ImGui::TextUnformatted(rs.host_name.c_str());

                            ImGui::TableSetColumnIndex(3);
                            ImGui::TextUnformatted(stage_label(ui.content_meta, rs.stage_id));

                            ImGui::TableSetColumnIndex(4);
                            {
                                ui::ScopedFont mf(ui.fonts.mono);
                                ImGui::Text("%u/%u", static_cast<unsigned>(rs.player_count), static_cast<unsigned>(rs.max_players));
                            }

                            ImGui::TableSetColumnIndex(5);
                            ImGui::TextColored(
                                ui::to_imvec4(rs.in_match != 0u ? ui::kAccentAmber : ui::kStatusSuccess),
                                "%s", rs.in_match != 0u ? "In Match" : "Open");

                            ImGui::TableSetColumnIndex(6);
                            const bool r_ok = (rs.rules_checksum == active_rchk);
                            ImGui::TextColored(
                                ui::to_imvec4(r_ok ? ui::kStatusSuccess : ui::kStatusDanger),
                                "%s", r_ok ? "Match" : "Diff");
                        }
                        ImGui::EndTable();
                    }

                    if (rooms.empty()) {
                        ImGui::TextColored(
                            ui::to_imvec4(ui::kTextMuted),
                            in_browser ? "No open games yet - create one on the right!"
                                       : "Sign in or connect as Guest above to browse or host games.");
                    }

                    const bool can_join = in_browser && ui.online.selected_room_idx >= 0 &&
                                          ui.online.selected_room_idx < static_cast<int>(rooms.size());
                    ImGui::BeginDisabled(!can_join);
                    if (ui::primary_button("Join Selected Game", ImVec2(170.0f, 28.0f))) {
                        const net::RoomSummary& rs = rooms[static_cast<std::size_t>(ui.online.selected_room_idx)];
                        if (rs.has_password != 0u) {
                            ui.online.show_join_pw_prompt = true;
                            ui.online.pending_join_room_id = rs.room_id;
                            ui.online.join_password[0] = '\0';
                        } else {
                            oc.join_room(rs.room_id, "", now_ms);
                        }
                    }
                    ImGui::EndDisabled();

                    if (ui.online.show_join_pw_prompt && in_browser) {
                        ImGui::SetNextItemWidth(170.0f);
                        const bool enter_pw = ImGui::InputTextWithHint(
                            "##JoinPw", "Room password...", ui.online.join_password, sizeof(ui.online.join_password),
                            ImGuiInputTextFlags_Password | ImGuiInputTextFlags_EnterReturnsTrue);
                        ImGui::SameLine(0.0f, 6.0f);
                        if (enter_pw || ui::primary_button("Enter", ImVec2(0.0f, 0.0f), true)) {
                            oc.join_room(ui.online.pending_join_room_id, ui.online.join_password, now_ms);
                            ui.online.show_join_pw_prompt = false;
                            ui.online.join_password[0] = '\0';
                        }
                        ImGui::SameLine(0.0f, 4.0f);
                        if (ui::ghost_button("Cancel##Pw", ImVec2(0.0f, 0.0f), true)) {
                            ui.online.show_join_pw_prompt = false;
                        }
                    }
                }
                ImGui::EndChild();
                ImGui::PopStyleColor(2);

                ImGui::SameLine(0.0f, 10.0f);

                // Right: Host New Game
                ImGui::PushStyleColor(ImGuiCol_ChildBg, ui::to_imvec4(ui::kBgCard));
                ImGui::PushStyleColor(ImGuiCol_Border, ui::to_imvec4(ui::kBorderSubtle));
                if (ImGui::BeginChild("##CreateRoomPane", ImVec2(right_w, body_h), ImGuiChildFlags_Borders)) {
                    ui::section_label("HOST NEW GAME", &ui.fonts);
                    ImGui::SetNextItemWidth(-1.0f);
                    ImGui::InputTextWithHint("##CRName", "Room Name", ui.online.create_room_name, sizeof(ui.online.create_room_name));
                    ImGui::SetNextItemWidth(-1.0f);
                    ImGui::InputTextWithHint("##CRPass", "Password (optional)", ui.online.create_password, sizeof(ui.online.create_password), ImGuiInputTextFlags_Password);

                    ImGui::SetNextItemWidth(175.0f);
                    if (ImGui::BeginCombo("Stage##CRSt", stage_label(ui.content_meta, static_cast<uint8_t>(ui.online.create_stage)))) {
                        for (int s = 0; s < static_cast<int>(sim::kStageCount); ++s) {
                            const bool sel = (s == ui.online.create_stage);
                            if (ImGui::Selectable(stage_label(ui.content_meta, static_cast<uint8_t>(s)), sel)) {
                                ui.online.create_stage = s;
                            }
                        }
                        ImGui::EndCombo();
                    }
                    ImGui::SetNextItemWidth(145.0f);
                    ImGui::SliderInt("Stocks##CRStk", &ui.online.create_stocks, 1, 9);
                    ImGui::SetNextItemWidth(145.0f);
                    ImGui::SliderInt("Max Players##CRMax", &ui.online.create_max_players, 2, 6);
                    ImGui::SetNextItemWidth(145.0f);
                    ImGui::SliderInt("Input Delay (f)##CRDly", &ui.online.create_input_delay, 1, 4);

                    ImGui::Spacing();
                    const bool can_rank = in_browser && !oc.is_guest() && (active_rchk == def_rules_chk);
                    bool display_ranked = can_rank && ui.online.create_ranked;
                    ImGui::BeginDisabled(!can_rank);
                    if (ImGui::Checkbox("Ranked (ELO)##CRRank", &display_ranked)) {
                        ui.online.create_ranked = display_ranked;
                    }
                    ImGui::EndDisabled();
                    if (!can_rank && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                        ImGui::SetTooltip("Sign in with an account and use Default Online Rules for Ranked matches");
                    }

                    if (ImGui::Checkbox("Use Default Online Rules", &ui.online.config.use_default_online_rules)) {
                        ui.online.config_dirty = true;
                    }
                    {
                        ui::ScopedFont mf(ui.fonts.mono);
                        ImGui::TextColored(
                            ui::to_imvec4(ui::kTextMuted),
                            "Rules CHK: 0x%016llX",
                            static_cast<unsigned long long>(active_rchk));
                    }

                    ImGui::Spacing();
                    ImGui::BeginDisabled(!in_browser);
                    if (ui::primary_button("Create Game", ImVec2(-1.0f, 32.0f))) {
                        oc.create_room(
                            ui.online.create_room_name,
                            ui.online.create_password,
                            static_cast<uint8_t>(ui.online.create_stage),
                            static_cast<uint8_t>(ui.online.create_stocks),
                            static_cast<uint8_t>(ui.online.create_max_players),
                            static_cast<uint8_t>(ui.online.create_input_delay),
                            can_rank && ui.online.create_ranked,
                            now_ms);
                    }
                    ImGui::EndDisabled();
                }
                ImGui::EndChild();
                ImGui::PopStyleColor(2);
            }
        }
    }
    ImGui::End();
}

}  // namespace edgecase::app

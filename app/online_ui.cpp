#include "app/online_ui.hpp"

#include "app/debug_ui.hpp"
#include "app/input_driver.hpp"
#include "app/renderer.hpp"
#include "app/ui_theme.hpp"
#include "sim/character.hpp"
#include "sim/rules.hpp"
#include "sim/stage.hpp"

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
    const float win_w = std::min(500.0f, std::max(340.0f, disp_w - 40.0f));

    // Dim backdrop scrim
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
        dl->AddRectFilled(wpos, ImVec2(wpos.x + wsz.x, wpos.y + 4.0f), ui::to_col32(top_accent), 6.0f, ImDrawFlags_RoundCornersTop);

        ImGui::Spacing();
        const bool is_online = (session.mode() == SessionMode::OnlineMatch);
        ui::badge_pill(is_online ? "ONLINE MATCH COMPLETE" : "MATCH COMPLETE", ui::kAccentOrange, ui::kBgVoid, &ui.fonts);
        ImGui::Spacing();

        std::string headline;
        if (is_draw) {
            headline = "DRAW  —  DOUBLE KO!";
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

            if (ImGui::BeginTable("##StandingsTbl", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH)) {
                ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, 34.0f);
                ImGui::TableSetupColumn("Player", ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableSetupColumn("Fighter", ImGuiTableColumnFlags_WidthFixed, 92.0f);
                ImGui::TableSetupColumn("Stocks", ImGuiTableColumnFlags_WidthFixed, 56.0f);
                ImGui::TableSetupColumn("Dmg", ImGuiTableColumnFlags_WidthFixed, 64.0f);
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
            }
            ImGui::SameLine(0.0f, 10.0f);
            if (ui::danger_button("Leave Room", ImVec2(120.0f, 32.0f))) {
                session.end_online_match();
                reset_presentation_to_defaults(ui);
                ui.online.client.leave_room(now_ms);
                ui.online.modal_open = true;
                ui.online.match_end_reported = false;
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

}  // namespace

uint64_t effective_online_rules_checksum(
    const SessionController& session,
    const OnlineUiState& online) noexcept {
    if (online.config.use_default_online_rules) {
        return sim::checksum_rules(sim::SimRules::defaults());
    }
    return sim::checksum_rules(session.rules());
}

void sync_online_client_and_session(
    SessionController& session,
    InputDriver& /*input*/,
    LabUiState& ui,
    uint64_t now_ms) {
    ui.online.client.set_rules_checksum(effective_online_rules_checksum(session, ui.online));
    ui.online.client.poll(now_ms);

    // 0. Apply saved fighter & color preferences once on entering a new lobby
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
                "Error: Rules mismatch with host on MatchStart — left room to prevent desync.";
            ui.online.modal_open = true;
            return;
        }

        exit_move_preview(session, ui);

        OnlineMatchParams mp{};
        mp.player_count = static_cast<uint8_t>(std::clamp<std::size_t>(ms.slots.size(), 2u, sim::kMaxPlayers));
        mp.local_slot = ui.online.client.local_match_slot();
        mp.starting_stocks = ms.stocks;
        mp.input_delay = ms.input_delay;
        mp.stage = static_cast<sim::StageId>(std::min<uint32_t>(ms.stage_id, static_cast<uint32_t>(sim::kStageCount - 1u)));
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

    // 3. Report confirmed online match completion once
    if (session.mode() == SessionMode::OnlineMatch &&
        session.match_result().match_over &&
        !ui.online.match_end_reported) {
        ui.online.match_end_reported = true;
        const MatchResult& mr = session.match_result();
        ui.online.client.report_match_end(mr.winner_slot, mr.final_frame, mr.final_checksum, now_ms);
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

    // 2. Battle.net Server Browser & Pre-Match Lobby Modal
    if (!ui.online.modal_open || session.mode() == SessionMode::OnlineMatch) {
        return;
    }

    const ImGuiIO& io = ImGui::GetIO();
    const float disp_w = io.DisplaySize.x;
    const float disp_h = io.DisplaySize.y;
    const float modal_w = std::min(1020.0f, std::max(640.0f, disp_w - 48.0f));
    const float modal_h = std::min(640.0f, std::max(440.0f, disp_h - 48.0f));

    ImGui::GetBackgroundDrawList()->AddRectFilled(
        ImVec2(0.0f, 0.0f), ImVec2(disp_w, disp_h),
        ui::to_col32(ui::kBgVoid.with_alpha(0.68f)));

    ImGui::SetNextWindowPos(ImVec2(disp_w * 0.5f, disp_h * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(modal_w, modal_h), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.97f);
    const ImGuiWindowFlags mflags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings;

    if (ImGui::Begin("##EdgecaseBattleNetModal", nullptr, mflags)) {
        auto& oc = ui.online.client;
        const net::OnlineClientState cstate = oc.state();
        const uint64_t active_rchk = effective_online_rules_checksum(session, ui.online);

        // ---- Top Connection Header Card ----
        if (ui::begin_card("##OnlineHeaderCard", nullptr, &ui.fonts)) {
            ui::badge_pill("EDGECASE ONLINE", ui::kAccentOrange, ui::kBgVoid, &ui.fonts);
            ImGui::SameLine(0.0f, 10.0f);

            const bool conn_locked = (cstate != net::OnlineClientState::Disconnected);
            ImGui::BeginDisabled(conn_locked);
            char name_buf[32]{};
            std::snprintf(name_buf, sizeof(name_buf), "%s", ui.online.config.player_name.c_str());
            ImGui::SetNextItemWidth(135.0f);
            if (ImGui::InputText("Name##OnName", name_buf, sizeof(name_buf))) {
                ui.online.config.player_name = name_buf;
                ui.online.config_dirty = true;
            }
            ImGui::SameLine(0.0f, 10.0f);
            char srv_buf[100]{};
            std::snprintf(srv_buf, sizeof(srv_buf), "%s", ui.online.config.server_address.c_str());
            ImGui::SetNextItemWidth(205.0f);
            if (ImGui::InputText("Server##OnSrv", srv_buf, sizeof(srv_buf))) {
                ui.online.config.server_address = srv_buf;
                ui.online.config_dirty = true;
            }
            ImGui::EndDisabled();

            ImGui::SameLine(0.0f, 10.0f);
            if (cstate == net::OnlineClientState::Disconnected) {
                if (ui::primary_button("Connect", ImVec2(92.0f, 0.0f))) {
                    sanitize_online_config(ui.online.config);
                    ui.online.config_dirty = true;
                    ui.online.status_banner_msg.clear();
                    (void)oc.connect(
                        ui.online.config.server_address,
                        ui.online.config.player_name,
                        active_rchk,
                        now_ms);
                }
            } else {
                if (ui::ghost_button("Disconnect", ImVec2(92.0f, 0.0f))) {
                    oc.disconnect();
                    ui.online.status_banner_msg.clear();
                }
            }

            ImGui::SameLine(0.0f, 10.0f);
            if (cstate == net::OnlineClientState::Disconnected) {
                ui::badge_pill("OFFLINE", ui::kBgInput, ui::kTextMuted, &ui.fonts, true);
            } else if (cstate == net::OnlineClientState::Connecting) {
                ui::badge_pill("CONNECTING...", ui::kAccentAmber, ui::kBgVoid, &ui.fonts, true);
            } else {
                char ping_lbl[32]{};
                std::snprintf(ping_lbl, sizeof(ping_lbl), "ONLINE  %ums", oc.ping_ms());
                ui::badge_pill(ping_lbl, ui::rgba_hex(0x13261Bu), ui::kStatusSuccess, &ui.fonts, true);
            }

            ImGui::SameLine(0.0f, 12.0f);
            if (ui::ghost_button("Back to Arena")) {
                ui.online.modal_open = false;
            }
        }
        ui::end_card();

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

            if (ui::begin_card("##LobbyHeaderCard", "PRE-MATCH LOBBY", &ui.fonts)) {
                {
                    ui::ScopedFont hf(ui.fonts.heading);
                    ImGui::TextColored(ui::to_imvec4(ui::kTextPrimary), "%s", room.room_name.c_str());
                }
                ImGui::SameLine(0.0f, 10.0f);
                ui::badge_pill(is_host ? "YOU ARE HOST" : "GUEST",
                               is_host ? ui::kAccentOrange : ui::kBgInput,
                               is_host ? ui::kBgVoid : ui::kTextSecondary,
                               &ui.fonts, true);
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
                    bool settings_dirty = false;

                    ImGui::SetNextItemWidth(175.0f);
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
                    ImGui::SetNextItemWidth(95.0f);
                    if (ImGui::SliderInt("Stocks##LobStk", &stk_i, 1, 9)) {
                        settings_dirty = true;
                    }
                    ImGui::SameLine(0.0f, 10.0f);
                    ImGui::SetNextItemWidth(95.0f);
                    if (ImGui::SliderInt("Max##LobMax", &maxp_i, std::max(2, static_cast<int>(room.members.size())), 6)) {
                        settings_dirty = true;
                    }
                    ImGui::SameLine(0.0f, 10.0f);
                    ImGui::SetNextItemWidth(95.0f);
                    if (ImGui::SliderInt("Delay(f)##LobDly", &dly_i, 1, 4)) {
                        settings_dirty = true;
                    }
                    if (settings_dirty) {
                        oc.update_room_settings(
                            static_cast<uint8_t>(st_i),
                            static_cast<uint8_t>(stk_i),
                            static_cast<uint8_t>(maxp_i),
                            static_cast<uint8_t>(dly_i),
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

            const float body_h = std::max(220.0f, ImGui::GetContentRegionAvail().y - 54.0f);
            const float body_w = ImGui::GetContentRegionAvail().x;
            const float left_w = std::floor(body_w * 0.62f);
            const float right_w = std::max(200.0f, body_w - left_w - 10.0f);

            // Local member quick reference
            const net::LobbyMemberInfo* my_member = nullptr;
            for (const auto& m : room.members) {
                if (m.client_id == oc.client_id()) {
                    my_member = &m;
                    break;
                }
            }

            // Left: Player Roster (up to max_players)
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

                        ImGui::TextColored(ImVec4(acc[0], acc[1], acc[2], 1.0f), "P%u  %s",
                                           static_cast<unsigned>(slot + 1u), m.name.c_str());
                        if (m_host) {
                            ImGui::SameLine(0.0f, 6.0f);
                            ui::badge_pill("HOST", ui::kAccentOrange, ui::kBgVoid, &ui.fonts, true);
                        }
                        ImGui::SameLine(0.0f, 6.0f);
                        {
                            char pbuf[20]{};
                            const uint32_t disp_ping = is_me ? oc.ping_ms() : static_cast<uint32_t>(m.ping_ms);
                            std::snprintf(pbuf, sizeof(pbuf), "%ums", disp_ping);
                            ui::badge_pill(pbuf, ui::kBgInput, ui::kTextSecondary, &ui.fonts, true);
                        }
                        ImGui::SameLine(0.0f, 8.0f);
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
                            "P%u  —  Open Slot", static_cast<unsigned>(slot + 1u));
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
                    block_hint = "Rules mismatch — enable Default Online Rules to start";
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
                            block_hint = "Waiting for all guests to click Ready Up...";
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
            // ---- VIEW B: BATTLE.NET SERVER BROWSER + CREATE GAME ----
            const float body_h = std::max(240.0f, ImGui::GetContentRegionAvail().y - 4.0f);
            const float body_w = ImGui::GetContentRegionAvail().x;
            const float left_w = std::floor(body_w * 0.62f);
            const float right_w = std::max(220.0f, body_w - left_w - 10.0f);
            const bool in_browser = (cstate == net::OnlineClientState::InBrowser);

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

                const float tbl_h = std::max(120.0f, ImGui::GetContentRegionAvail().y - (ui.online.show_join_pw_prompt ? 78.0f : 44.0f));
                if (ImGui::BeginTable(
                        "##OpenGamesTbl", 6,
                        ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_ScrollY,
                        ImVec2(0.0f, tbl_h))) {
                    ImGui::TableSetupScrollFreeze(0, 1);
                    ImGui::TableSetupColumn("Room", ImGuiTableColumnFlags_WidthStretch);
                    ImGui::TableSetupColumn("Host", ImGuiTableColumnFlags_WidthFixed, 92.0f);
                    ImGui::TableSetupColumn("Stage", ImGuiTableColumnFlags_WidthFixed, 96.0f);
                    ImGui::TableSetupColumn("Players", ImGuiTableColumnFlags_WidthFixed, 58.0f);
                    ImGui::TableSetupColumn("Status", ImGuiTableColumnFlags_WidthFixed, 72.0f);
                    ImGui::TableSetupColumn("Rules", ImGuiTableColumnFlags_WidthFixed, 56.0f);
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
                        ImGui::TextUnformatted(rs.host_name.c_str());

                        ImGui::TableSetColumnIndex(2);
                        ImGui::TextUnformatted(stage_label(ui.content_meta, rs.stage_id));

                        ImGui::TableSetColumnIndex(3);
                        {
                            ui::ScopedFont mf(ui.fonts.mono);
                            ImGui::Text("%u/%u", static_cast<unsigned>(rs.player_count), static_cast<unsigned>(rs.max_players));
                        }

                        ImGui::TableSetColumnIndex(4);
                        ImGui::TextColored(
                            ui::to_imvec4(rs.in_match != 0u ? ui::kAccentAmber : ui::kStatusSuccess),
                            "%s", rs.in_match != 0u ? "In Match" : "Open");

                        ImGui::TableSetColumnIndex(5);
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
                        in_browser ? "No open games yet — create one on the right!"
                                   : "Connect to a server above to browse or host games.");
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

                ImGui::SetNextItemWidth(180.0f);
                if (ImGui::BeginCombo("Stage##CRSt", stage_label(ui.content_meta, static_cast<uint8_t>(ui.online.create_stage)))) {
                    for (int s = 0; s < static_cast<int>(sim::kStageCount); ++s) {
                        const bool sel = (s == ui.online.create_stage);
                        if (ImGui::Selectable(stage_label(ui.content_meta, static_cast<uint8_t>(s)), sel)) {
                            ui.online.create_stage = s;
                        }
                    }
                    ImGui::EndCombo();
                }
                ImGui::SetNextItemWidth(150.0f);
                ImGui::SliderInt("Stocks##CRStk", &ui.online.create_stocks, 1, 9);
                ImGui::SetNextItemWidth(150.0f);
                ImGui::SliderInt("Max Players##CRMax", &ui.online.create_max_players, 2, 6);
                ImGui::SetNextItemWidth(150.0f);
                ImGui::SliderInt("Input Delay (f)##CRDly", &ui.online.create_input_delay, 1, 4);

                ImGui::Spacing();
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
                        now_ms);
                }
                ImGui::EndDisabled();
            }
            ImGui::EndChild();
            ImGui::PopStyleColor(2);
        }
    }
    ImGui::End();
}

}  // namespace edgecase::app

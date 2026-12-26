#include "app/game_ui.hpp"

#include "app/crash_log.hpp"
#include "app/move_list_data.hpp"
#include "app/renderer.hpp"
#include "app/ui_theme.hpp"
#include "app/updater.hpp"
#include "app/version.hpp"
#include "sim/character.hpp"
#include "sim/stage.hpp"

#include <SDL3/SDL.h>
#include <imgui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>

namespace edgecase::app {

namespace {

[[nodiscard]] ImTextureID gl_tex_to_imgui(uint32_t gl_tex) noexcept {
    return static_cast<ImTextureID>(static_cast<uintptr_t>(gl_tex));
}

[[nodiscard]] const char* stage_name_safe(const ContentMetadata& meta, int idx) noexcept {
    const std::size_t clamped = static_cast<std::size_t>(
        std::clamp(idx, 0, static_cast<int>(sim::kStageCount) - 1));
    return meta.stage_names[clamped].c_str();
}

void draw_controller_prompt_footer(const char* text, const ui::UiThemeFonts& fonts) {
    ui::ScopedFont mf(fonts.mono);
    ImGui::TextColored(ui::to_imvec4(ui::kTextMuted), "%s", text);
}

void draw_focus_highlight_rect(
    ImDrawList* dl,
    ImVec2 p0,
    ImVec2 p1,
    float rounding,
    float outer_thickness) noexcept {
    if (dl == nullptr) {
        return;
    }
    dl->AddRect(
        ImVec2(p0.x - 1.5f, p0.y - 1.5f),
        ImVec2(p1.x + 1.5f, p1.y + 1.5f),
        ui::to_col32(ui::kAccentAmber),
        rounding + 1.0f, 0, outer_thickness);
    dl->AddRect(
        ImVec2(p0.x + 0.5f, p0.y + 0.5f),
        ImVec2(p1.x - 0.5f, p1.y - 0.5f),
        ui::to_col32(ui::kTextPrimary.with_alpha(0.92f)),
        rounding, 0, 1.0f);
}

void draw_compact_wrapped_text(
    const char* text,
    ImFont* font,
    float px_size,
    ui::UiColor col,
    float wrap_w) {
    const float eff_w = std::max(40.0f, wrap_w);
    const char* safe_text = (text != nullptr) ? text : "";
    ImFont* f = (font != nullptr) ? font : ImGui::GetFont();
    const ImVec2 sz = f->CalcTextSizeA(px_size, FLT_MAX, eff_w, safe_text, nullptr);
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddText(
        f, px_size, pos, ui::to_col32(col), safe_text, nullptr, eff_w);
    ImGui::Dummy(ImVec2(eff_w, std::max(px_size, sz.y)));
}

void draw_move_section_header(
    const char* title,
    const char* note,
    ui::UiColor accent,
    const ui::UiThemeFonts& fonts,
    float col_w) {
    const ImGuiIO& io = ImGui::GetIO();
    ImFont* mf = (fonts.mono != nullptr) ? fonts.mono : ImGui::GetFont();
    const float title_px = mf->FontSize * io.FontGlobalScale * 0.92f;
    const float note_px = mf->FontSize * io.FontGlobalScale * 0.80f;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 tsz = mf->CalcTextSizeA(title_px, FLT_MAX, 0.0f, title, nullptr);
    dl->AddRectFilled(
        ImVec2(p.x, p.y + 1.0f),
        ImVec2(p.x + 3.0f, p.y + tsz.y),
        ui::to_col32(accent), 1.0f);
    dl->AddText(mf, title_px, ImVec2(p.x + 7.0f, p.y), ui::to_col32(accent), title);
    if (note != nullptr && note[0] != '\0') {
        const ImVec2 nsz = mf->CalcTextSizeA(note_px, FLT_MAX, 0.0f, note, nullptr);
        const float nx = std::max(p.x + 12.0f + tsz.x, p.x + col_w - nsz.x - 2.0f);
        if (nx + nsz.x <= p.x + col_w + 4.0f) {
            dl->AddText(
                mf, note_px,
                ImVec2(nx, p.y + (tsz.y - nsz.y) * 0.5f),
                ui::to_col32(ui::kTextMuted), note);
        }
    }
    const float line_y = p.y + tsz.y + 2.0f;
    dl->AddLine(
        ImVec2(p.x, line_y),
        ImVec2(p.x + col_w, line_y),
        ui::to_col32(accent.with_alpha(0.32f)), 1.0f);
    ImGui::Dummy(ImVec2(col_w, tsz.y + 5.0f));
}

void draw_move_single_line_row(
    const MoveListEntry& e,
    const ui::UiThemeFonts& fonts,
    float col_w) {
    const ImGuiIO& io = ImGui::GetIO();
    ImFont* bf = (fonts.body != nullptr) ? fonts.body : ImGui::GetFont();
    ImFont* mf = (fonts.mono != nullptr) ? fonts.mono : ImGui::GetFont();
    const float body_px = bf->FontSize * io.FontGlobalScale * 0.88f;
    const float mono_px = mf->FontSize * io.FontGlobalScale * 0.80f;
    const std::string combo = "[" + e.input_combo + "]";
    const ImVec2 nsz = bf->CalcTextSizeA(body_px, FLT_MAX, 0.0f, e.name.c_str(), nullptr);
    const ImVec2 csz = mf->CalcTextSizeA(mono_px, FLT_MAX, 0.0f, combo.c_str(), nullptr);
    const float row_h = std::max(nsz.y, csz.y) + 2.0f;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(p, ImVec2(p.x + col_w, p.y + row_h + 1.0f), true);
    dl->AddText(
        bf, body_px,
        ImVec2(p.x + 2.0f, p.y + (row_h - nsz.y) * 0.5f),
        ui::to_col32(ui::kTextPrimary), e.name.c_str());
    const float cx = std::max(p.x + nsz.x + 8.0f, p.x + col_w - csz.x - 2.0f);
    dl->AddText(
        mf, mono_px,
        ImVec2(cx, p.y + (row_h - csz.y) * 0.5f),
        ui::to_col32(ui::kAccentAmber), combo.c_str());
    dl->PopClipRect();
    ImGui::Dummy(ImVec2(col_w, row_h));
}

void draw_move_two_line_block(
    const MoveListEntry& e,
    ui::UiColor combo_col,
    const ui::UiThemeFonts& fonts,
    float col_w,
    float tip_scale = 0.80f,
    float bottom_gap = 2.5f) {
    const ImGuiIO& io = ImGui::GetIO();
    ImFont* bf = (fonts.body != nullptr) ? fonts.body : ImGui::GetFont();
    ImFont* mf = (fonts.mono != nullptr) ? fonts.mono : ImGui::GetFont();
    const float body_px = bf->FontSize * io.FontGlobalScale * 0.90f;
    const float mono_px = mf->FontSize * io.FontGlobalScale * 0.82f;
    const float tip_px = bf->FontSize * io.FontGlobalScale * tip_scale;
    const std::string combo = "[" + e.input_combo + "]";
    const ImVec2 csz = mf->CalcTextSizeA(mono_px, FLT_MAX, 0.0f, combo.c_str(), nullptr);
    const ImVec2 nsz = bf->CalcTextSizeA(body_px, FLT_MAX, 0.0f, e.name.c_str(), nullptr);
    const float line1_h = std::max(csz.y, nsz.y);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddText(
        mf, mono_px,
        ImVec2(p.x + 2.0f, p.y + (line1_h - csz.y) * 0.5f),
        ui::to_col32(combo_col), combo.c_str());
    dl->AddText(
        bf, body_px,
        ImVec2(p.x + csz.x + 8.0f, p.y + (line1_h - nsz.y) * 0.5f),
        ui::to_col32(ui::kTextPrimary), e.name.c_str());
    ImGui::Dummy(ImVec2(col_w, line1_h));
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 4.0f);
    draw_compact_wrapped_text(e.tip.c_str(), bf, tip_px, ui::kTextSecondary, col_w - 6.0f);
    if (bottom_gap > 0.0f) {
        ImGui::Dummy(ImVec2(0.0f, bottom_gap));
    }
}

[[nodiscard]] std::string format_input_source_label(const PlayerInputSlot& slot, const InputDriver& input) {
    if (slot.kind == InputSourceKind::KeyboardP1 || slot.kind == InputSourceKind::KeyboardP2) {
        return "Keyboard P1";
    }
    if (slot.kind == InputSourceKind::Cpu) {
        return "CPU";
    }
    if (slot.kind == InputSourceKind::Dummy) {
        return "Dummy";
    }
    if (slot.kind == InputSourceKind::Gamepad) {
        const int gp = std::clamp(slot.gamepad_slot, 0, 5);
        char buf[64]{};
        if (input.is_gamepad_slot_connected(static_cast<std::size_t>(gp))) {
            const std::string gname = truncate_ui_label(input.gamepad_name(static_cast<std::size_t>(gp)), 12u);
            std::snprintf(buf, sizeof(buf), "GP %d: %s", gp + 1, gname.c_str());
        } else {
            std::snprintf(buf, sizeof(buf), "Gamepad %d", gp + 1);
        }
        return std::string(buf);
    }
    return "None";
}

[[nodiscard]] int source_slot_to_stepper_idx(const PlayerInputSlot& slot) noexcept {
    if (slot.kind == InputSourceKind::KeyboardP1 || slot.kind == InputSourceKind::KeyboardP2) {
        return 1;
    }
    if (slot.kind == InputSourceKind::Cpu) {
        return 2;
    }
    if (slot.kind == InputSourceKind::Gamepad) {
        return 3 + std::clamp(slot.gamepad_slot, 0, 5);
    }
    return 0;
}

void apply_stepper_idx_to_slot(InputDriver& input, std::size_t ps, int idx) noexcept {
    const int wrapped = ((idx % 9) + 9) % 9;
    input.mark_slot_manually_edited(ps);
    auto& sl = input.slots()[ps];
    if (wrapped == 0) {
        input.assign_slot_source(ps, InputSourceKind::None, 0);
    } else if (wrapped == 1) {
        input.assign_slot_source(ps, InputSourceKind::KeyboardP1, 0);
    } else if (wrapped == 2) {
        input.assign_slot_source(ps, InputSourceKind::Cpu, 0);
        if (sl.cpu_level < sim::kMinCpuLevel || sl.cpu_level > sim::kMaxCpuLevel) {
            sl.cpu_level = sim::kDefaultCpuLevel;
        }
    } else {
        input.assign_slot_gamepad(ps, wrapped - 3);
    }
    input.sync_slot_tap_jump(ps);
}

void resolve_ui_playfield(const LabUiState& ui, float& ox, float& oy, float& pw, float& ph) noexcept {
    const ImGuiIO& io = ImGui::GetIO();
    const UiPlayfieldRect pf = resolve_playfield_rect(ui.ui_viewport, io.DisplaySize.x, io.DisplaySize.y);
    ox = pf.x;
    oy = pf.y;
    pw = pf.w;
    ph = pf.h;
}

void draw_title_screen(
    SessionController& session,
    InputDriver& input,
    LabUiState& ui) {
    const ImGuiIO& io = ImGui::GetIO();
    float pf_x = 0.0f;
    float pf_y = 0.0f;
    float disp_w = 0.0f;
    float disp_h = 0.0f;
    resolve_ui_playfield(ui, pf_x, pf_y, disp_w, disp_h);

    // Asymmetric left-to-right gradient scrim inside the 16:9 playfield leaving the glowing 3D arena visible on the right
    ImDrawList* bg = ImGui::GetBackgroundDrawList();
    const float scrim_mid_x = pf_x + std::min(disp_w * 0.62f, 680.0f);
    bg->AddRectFilledMultiColor(
        ImVec2(pf_x, pf_y),
        ImVec2(scrim_mid_x, pf_y + disp_h),
        ui::to_col32(ui::kBgVoid.with_alpha(0.86f)),
        ui::to_col32(ui::kBgVoid.with_alpha(0.32f)),
        ui::to_col32(ui::kBgVoid.with_alpha(0.32f)),
        ui::to_col32(ui::kBgVoid.with_alpha(0.86f)));
    bg->AddRectFilledMultiColor(
        ImVec2(scrim_mid_x, pf_y),
        ImVec2(pf_x + disp_w, pf_y + disp_h),
        ui::to_col32(ui::kBgVoid.with_alpha(0.32f)),
        ui::to_col32(ui::kBgVoid.with_alpha(0.08f)),
        ui::to_col32(ui::kBgVoid.with_alpha(0.08f)),
        ui::to_col32(ui::kBgVoid.with_alpha(0.32f)));

    // Subtle vertical cyber edge rail along the left margin of the 16:9 frame
    bg->AddRectFilled(
        ImVec2(pf_x, pf_y),
        ImVec2(pf_x + 4.0f, pf_y + disp_h),
        ui::to_col32(ui::kAccentOrange.with_alpha(0.90f)));

    // Subtle live arena indicator bottom-right inside 16:9 playfield
    {
        const char* hint = "LIVE ARENA  |  SELECT A MODE TO BEGIN";
        ImFont* mf = (ui.fonts.mono != nullptr) ? ui.fonts.mono : ImGui::GetFont();
        const float px = mf->FontSize * io.FontGlobalScale;
        const ImVec2 hsz = mf->CalcTextSizeA(px, FLT_MAX, 0.0f, hint, nullptr);
        const ImVec2 hpos(pf_x + disp_w - hsz.x - 24.0f, pf_y + disp_h - hsz.y - 18.0f);
        ui::draw_chamfer_panel(
            bg,
            ImVec2(hpos.x - 14.0f, hpos.y - 7.0f),
            ImVec2(hpos.x + hsz.x + 14.0f, hpos.y + hsz.y + 7.0f),
            ui::kBgPanel.with_alpha(0.76f),
            ui::kBorderStrong.with_alpha(0.65f),
            8.0f, 0.0f, 8.0f, 0.0f,
            ui::kAccentOrange, 3.0f);
        bg->AddText(mf, px, hpos, ui::to_col32(ui::kTextSecondary), hint);
    }

    const float col_w = std::min(442.0f, std::max(332.0f, disp_w - 52.0f));
#if EDGECASE_ENABLE_STUDIO
    constexpr float kMenuBlockH = 562.0f;
#else
    constexpr float kMenuBlockH = 502.0f;
#endif
    const float col_x = pf_x + std::max(12.0f, std::min(58.0f, std::max(20.0f, disp_w * 0.045f)) - 6.0f);
    const float col_y = pf_y + std::max(20.0f, (disp_h - kMenuBlockH) * 0.5f - 6.0f);

    ImGui::SetNextWindowPos(ImVec2(col_x, col_y), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(col_w, std::min(pf_y + disp_h - col_y - 12.0f, kMenuBlockH + 34.0f)), ImGuiCond_Always);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6.0f, 6.0f));
    const ImGuiWindowFlags tflags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings;

    if (ui.frontend.focus_tracker.reset_title) {
        ImGui::SetNextWindowFocus();
    }
    if (ImGui::Begin("##EdgecaseTitleColumn", nullptr, tflags)) {
        const ImVec2 wm_pos = ImGui::GetCursorScreenPos();
        ui::draw_edgecase_wordmark(ImGui::GetWindowDrawList(), wm_pos, ui.fonts, ui.ui_anim_time);
        ImGui::Dummy(ImVec2(col_w, 64.0f));

        // Subtitle + version + update notification chip
        {
            ui::ScopedFont mf(ui.fonts.mono);
            ImGui::TextColored(ui::to_imvec4(ui::kTextSecondary), "PLATFORM ARENA COMBAT");
        }
        ImGui::SameLine(0.0f, 10.0f);
        {
            char vpill[32]{};
            std::snprintf(
                vpill, sizeof(vpill), "v%.*s",
                static_cast<int>(current_app_version().size()), current_app_version().data());
            ui::badge_pill(vpill, ui::kBgCard, ui::kTextMuted, &ui.fonts, true);
        }
        const UpdateStatusSnapshot upd = ui.updater.snapshot();
        if (upd.phase == UpdaterPhase::UpdateAvailable) {
            ImGui::SameLine(0.0f, 8.0f);
            char ubtn[48]{};
            std::snprintf(ubtn, sizeof(ubtn), "v%s READY##TitleUpd", upd.manifest.version_str.c_str());
            if (ui::primary_button(ubtn, ImVec2(0.0f, 0.0f), true)) {
                enter_online_screen(ui.frontend, ui.online.modal_open);
            }
        }

        ImGui::Dummy(ImVec2(0.0f, 18.0f));

        const float btn_w = col_w - 28.0f;
        std::string online_sub = "BROWSE GAMES, LOBBIES & RANKED ELO";
        if (ui.online.client.state() == net::OnlineClientState::InBrowser) {
            online_sub = "CONNECTED AS " + ui.online.client.player_name() + "  -  OPEN BROWSER";
        }

        if (ui::cyber_button(
                "PLAY ONLINE##TitleOnline",
                ImVec2(btn_w, 56.0f),
                ui::CyberButtonStyle::Primary,
                &ui.fonts,
                online_sub.c_str())) {
            exit_move_preview(session, ui);
            enter_online_screen(ui.frontend, ui.online.modal_open);
        }
        if (ui.frontend.focus_tracker.reset_title) {
            ImGui::SetItemDefaultFocus();
        }

        ImGui::Dummy(ImVec2(0.0f, 8.0f));
        if (ui::cyber_button(
                "LOCAL VERSUS##TitleLocal",
                ImVec2(btn_w, 54.0f),
                ui::CyberButtonStyle::Secondary,
                &ui.fonts,
                "2-6 PLAYERS COUCH OR KEYBOARD")) {
            enter_local_setup_screen(session, input, ui);
        }

        ImGui::Dummy(ImVec2(0.0f, 8.0f));
        if (ui::cyber_button(
                "TRAINING LAB##TitleLab",
                ImVec2(btn_w, 54.0f),
                ui::CyberButtonStyle::Secondary,
                &ui.fonts,
                "PRACTICE MOVES, HITBOXES & COMBOS VS DUMMY")) {
            exit_move_preview(session, ui);
            reset_potg_for_new_match(ui);
            session.set_paused(false);
            session.set_items_mode(sim::ItemsMode::Off);
            session.reset_match(SessionMode::TrainingLab, 2u, 0u);
            input.configure_defaults_for_lab(false);
            sync_local_presentation_colors(session, ui);
            ui.frontend.pause_menu_open = false;
            ui.show_lab_drawer = true;
            ui.frontend.screen = FrontEndScreen::InMatch;
        }

#if EDGECASE_ENABLE_STUDIO
        ImGui::Dummy(ImVec2(0.0f, 8.0f));
        if (ui::cyber_button(
                "STUDIO LAB##TitleStudio",
                ImVec2(btn_w, 54.0f),
                ui::CyberButtonStyle::Secondary,
                &ui.fonts,
                "STAGE, FIGHTER, ANIMATION & MUSIC EDITORS")) {
            exit_move_preview(session, ui);
            reset_potg_for_new_match(ui);
            session.set_paused(false);
            session.set_items_mode(sim::ItemsMode::Off);
            session.reset_match(SessionMode::TrainingLab, 2u, 0u);
            input.configure_defaults_for_lab(false);
            sync_local_presentation_colors(session, ui);
            ui.frontend.pause_menu_open = false;
            ui.show_lab_drawer = true;
            ui.studio_expand_content_header = true;
            ui.frontend.screen = FrontEndScreen::InMatch;
        }
#endif

        ImGui::Dummy(ImVec2(0.0f, 8.0f));
        if (ui::cyber_button(
                "CONTROLS & AUDIO##TitleSettings",
                ImVec2(btn_w, 52.0f),
                ui::CyberButtonStyle::Secondary,
                &ui.fonts,
                "KEYBINDS, GAMEPADS, SOUND & DISPLAY")) {
            open_settings(ui.frontend);
        }

        ImGui::Dummy(ImVec2(0.0f, 12.0f));
        if (ui::cyber_button(
                "QUIT##TitleQuit",
                ImVec2(170.0f, 38.0f),
                ui::CyberButtonStyle::Danger,
                &ui.fonts)) {
            ui.frontend.request_quit = true;
        }
        ImGui::Dummy(ImVec2(0.0f, 10.0f));
        draw_controller_prompt_footer("[D-Pad/Stick] Navigate   [A] Select", ui.fonts);
    }
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);
}

void launch_local_versus_match(
    SessionController& session,
    InputDriver& input,
    LabUiState& ui,
    int pcount) {
    exit_move_preview(session, ui);
    reset_potg_for_new_match(ui);
    sync_local_presentation_colors(session, ui);
    input.configure_defaults_for_local(static_cast<uint8_t>(pcount), true);
    sync_input_slots_to_session_cpu(input.slots(), session);
    session.set_hazards_enabled(ui.local_hazards_enabled);
    session.set_items_mode(ui.local_items_mode);
    session.set_ultimates_enabled(ui.local_ultimates_enabled);
    session.reset_match(
        SessionMode::LocalVersus,
        static_cast<uint8_t>(pcount),
        static_cast<uint8_t>(ui.local_stocks));
    session.set_paused(false);
    input.swallow_all_held_gamepad_buttons();
    ui.show_setup_move_list = false;
    ui.frontend.local_player_ready.fill(false);
    ui.hud_impact.reset();
    ui.callout_splash.clear();
    ui.frontend.pause_menu_open = false;
    ui.show_lab_drawer = false;
    ui.frontend.screen = FrontEndScreen::InMatch;
}

void draw_local_setup_screen(
    SessionController& session,
    InputDriver& input,
    LabUiState& ui) {
    // 1. Drain newly plugged/woken wireless pads and auto-assign without disrupting existing players
    {
        bool hotplug_assigned = false;
        int new_gp = -1;
        while ((new_gp = input.consume_newly_connected_gp_slot()) >= 0) {
            if (auto_assign_gamepad_to_local_lobby(
                    input, new_gp, ui.local_player_count, ui.frontend.local_player_ready)) {
                hotplug_assigned = true;
            }
        }
        if (hotplug_assigned) {
            session.set_hazards_enabled(ui.local_hazards_enabled);
            session.set_items_mode(ui.local_items_mode);
            session.set_ultimates_enabled(ui.local_ultimates_enabled);
            session.reset_match(
                SessionMode::LocalVersus,
                static_cast<uint8_t>(ui.local_player_count),
                static_cast<uint8_t>(ui.local_stocks),
                0xED6ECA5Eu,
                0u);
            sync_input_slots_to_session_cpu(input.slots(), session);
            sync_local_presentation_colors(session, ui);
        }
    }

    // 2. Poll all connected pads simultaneously for independent fighter/color/Move List/READY! picking
    // On any transition frame back into LocalSetup (e.g. closing Settings with B), re-seed latches
    // and skip couch edge application so held buttons never emit phantom same-frame actions.
    if (ui.frontend.focus_tracker.reset_local_setup) {
        input.reset_couch_lobby_latches();
    } else if (!input.is_rebinding() && !input.is_claiming_controller()) {
        const auto couch_actions = input.poll_couch_lobby_actions();
        std::array<sim::CharacterId, sim::kMaxPlayers> roster_copy = session.active_roster();
        const CouchLobbyApplyResult couch_res = apply_couch_lobby_actions(
            couch_actions,
            input,
            ui.local_player_count,
            roster_copy,
            ui.frontend.local_color_slots,
            ui.frontend.local_player_ready,
            ui.show_setup_move_list,
            ui.move_list_owner_slot,
            ui.move_list_preview_char);
        if (couch_res.roster_or_rules_changed) {
            const int eff_pcount = std::clamp(ui.local_player_count, 2, 6);
            for (int p = 0; p < eff_pcount; ++p) {
                session.set_player_character(static_cast<std::size_t>(p), roster_copy[static_cast<std::size_t>(p)]);
            }
            sync_input_slots_to_session_cpu(input.slots(), session);
            session.set_hazards_enabled(ui.local_hazards_enabled);
            session.set_items_mode(ui.local_items_mode);
            session.set_ultimates_enabled(ui.local_ultimates_enabled);
            session.reset_match(
                SessionMode::LocalVersus,
                static_cast<uint8_t>(eff_pcount),
                static_cast<uint8_t>(ui.local_stocks),
                0xED6ECA5Eu,
                0u);
            sync_local_presentation_colors(session, ui);
        } else if (couch_res.colors_changed) {
            sync_local_presentation_colors(session, ui);
        }
        if (couch_res.request_launch_fight) {
            launch_local_versus_match(session, input, ui, std::clamp(ui.local_player_count, 2, 6));
            return;
        }
        if (couch_res.request_back_to_title) {
            ui.show_setup_move_list = false;
            ui.frontend.local_player_ready.fill(false);
            ui.frontend.screen = FrontEndScreen::Title;
            return;
        }
    }

    const ImGuiIO& io = ImGui::GetIO();
    const float disp_w = io.DisplaySize.x;
    const float disp_h = io.DisplaySize.y;
    const UiPlayfieldRect pf = resolve_playfield_rect(ui.ui_viewport, disp_w, disp_h);

    // Semi-transparent scrim so players can watch the live 3D stage & fighters update behind the board
    ImGui::GetBackgroundDrawList()->AddRectFilled(
        ImVec2(0.0f, 0.0f), ImVec2(disp_w, disp_h),
        ui::to_col32(ui::kBgVoid.with_alpha(0.54f)));

    const float win_w = std::min(1080.0f, std::max(720.0f, pf.w - 28.0f));
    const float win_h = std::min(704.0f, std::max(500.0f, pf.h - 20.0f));
    ImGui::SetNextWindowPos(
        ImVec2(pf.x + pf.w * 0.5f, pf.y + pf.h * 0.5f),
        ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(win_w, win_h), ImGuiCond_Always);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f, 12.0f));

    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings;

    if (ui.frontend.focus_tracker.reset_local_setup && !ui.show_setup_move_list) {
        ImGui::SetNextWindowFocus();
    }
    if (ImGui::Begin("##EdgecaseLocalSetup", nullptr, flags)) {
        const ImVec2 wpos = ImGui::GetWindowPos();
        const ImVec2 wsz = ImGui::GetWindowSize();
        ui::draw_chamfer_panel(
            ImGui::GetWindowDrawList(),
            wpos, ImVec2(wpos.x + wsz.x, wpos.y + wsz.y),
            ui::kBgPanel.with_alpha(0.95f),
            ui::kBorderStrong.with_alpha(0.85f),
            16.0f, 0.0f, 16.0f, 0.0f,
            ui::UiColor{0.0f, 0.0f, 0.0f, 0.0f}, 0.0f,
            ui::kAccentOrange, 3.5f);

        // Header Row
        const float hdr_y = ImGui::GetCursorPosY();
        float title_h = 30.0f;
        {
            ui::ScopedFont tf(ui.fonts.title);
            title_h = ImGui::GetTextLineHeight();
            ImGui::TextColored(ui::to_imvec4(ui::kTextPrimary), "LOCAL VERSUS");
        }
        ImGui::SameLine(0.0f, 14.0f);
        ImGui::SetCursorPosY(hdr_y + std::max(0.0f, std::floor((title_h - 20.0f) * 0.5f)));
        ui::badge_pill("LIVE ARENA PREVIEW", ui::rgba_hex(0x2B2214u), ui::kAccentAmber, &ui.fonts, true);

        const float back_w = 128.0f;
        ImGui::SameLine(std::max(360.0f, ImGui::GetWindowContentRegionMax().x - back_w));
        ImGui::SetCursorPosY(hdr_y);
        if (ui::cyber_button("BACK##LocBack", ImVec2(back_w, 32.0f), ui::CyberButtonStyle::Secondary, &ui.fonts)) {
            ui.show_setup_move_list = false;
            ui.frontend.screen = FrontEndScreen::Title;
        }

        ImGui::Spacing();

        // Stage Thumbnail Cards & Match Rules Strip (0 dropdowns)
        if (ui::begin_cyber_panel("##LocalRulesPanel", "STAGE & MATCH RULES", ImVec2(0.0f, 0.0f), &ui.fonts, 10.0f)) {
            int cur_stage = static_cast<int>(session.active_stage());
            const int stage_cols = (win_w >= 960.0f) ? 8 : 4;
            const float stage_thumb_h = (stage_cols == 8) ? 54.0f : 44.0f;
            if (draw_stage_thumb_card_picker(
                    "LocStg", cur_stage, ui, stage_cols, stage_thumb_h, true,
                    ui.frontend.focus_tracker.reset_local_setup)) {
                session.set_stage(static_cast<sim::StageId>(cur_stage));
                session.set_hazards_enabled(ui.local_hazards_enabled);
                session.set_items_mode(ui.local_items_mode);
                session.set_ultimates_enabled(ui.local_ultimates_enabled);
                session.reset_match(
                    SessionMode::LocalVersus,
                    static_cast<uint8_t>(ui.local_player_count),
                    static_cast<uint8_t>(ui.local_stocks),
                    0xED6ECA5Eu,
                    0u);
                sync_local_presentation_colors(session, ui);
#if EDGECASE_ENABLE_STUDIO
                ui.studio_stage_slot = cur_stage;
#endif
            }

            {
                const StageProfileMeta& sm = stage_profile_meta(static_cast<sim::StageId>(cur_stage));
                ui::badge_pill(sm.hazard_badge, ui::rgba_hex(0x2B2214u), ui::kAccentAmber, &ui.fonts, true, true);
                ImGui::SameLine(0.0f, 8.0f);
                ImGui::AlignTextToFramePadding();
                ui::ScopedFont mf(ui.fonts.mono);
                ImGui::TextColored(ui::to_imvec4(ui::kTextSecondary), "%s", sm.blurb);
            }

            ImGui::Spacing();
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(7.0f, 3.0f));
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(ui::to_imvec4(ui::kTextSecondary), "PLAYERS:");
            for (int pc = 2; pc <= 6; ++pc) {
                ImGui::SameLine(0.0f, 4.0f);
                char plbl[24]{};
                std::snprintf(plbl, sizeof(plbl), "%dP##LocPC%d", pc, pc);
                if (ui::toggle_pill(plbl, ui.local_player_count == pc, false)) {
                    ui.local_player_count = pc;
                    for (int rp = pc; rp < static_cast<int>(sim::kMaxPlayers); ++rp) {
                        ui.frontend.local_player_ready[static_cast<std::size_t>(rp)] = false;
                    }
                    session.set_hazards_enabled(ui.local_hazards_enabled);
                    session.set_items_mode(ui.local_items_mode);
                    session.set_ultimates_enabled(ui.local_ultimates_enabled);
                    session.reset_match(
                        SessionMode::LocalVersus,
                        static_cast<uint8_t>(ui.local_player_count),
                        static_cast<uint8_t>(ui.local_stocks),
                        0xED6ECA5Eu,
                        0u);
                    input.configure_defaults_for_local(static_cast<uint8_t>(ui.local_player_count), true);
                    sync_input_slots_to_session_cpu(input.slots(), session);
                    sync_local_presentation_colors(session, ui);
                }
            }

            ImGui::SameLine(0.0f, 14.0f);
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(ui::to_imvec4(ui::kTextSecondary), "STOCKS:");
            static constexpr std::array<int, 7> kStockChoices = {0, 2, 3, 4, 5, 6, 8};
            for (int sk : kStockChoices) {
                ImGui::SameLine(0.0f, 4.0f);
                char sklbl[24]{};
                if (sk == 0) {
                    std::snprintf(sklbl, sizeof(sklbl), "INF##LocSk0");
                } else {
                    std::snprintf(sklbl, sizeof(sklbl), "%d##LocSk%d", sk, sk);
                }
                if (ui::toggle_pill(sklbl, ui.local_stocks == sk, false)) {
                    ui.local_stocks = sk;
                    session.set_hazards_enabled(ui.local_hazards_enabled);
                    session.set_items_mode(ui.local_items_mode);
                    session.set_ultimates_enabled(ui.local_ultimates_enabled);
                    session.reset_match(
                        SessionMode::LocalVersus,
                        static_cast<uint8_t>(ui.local_player_count),
                        static_cast<uint8_t>(ui.local_stocks),
                        0xED6ECA5Eu,
                        0u);
                    sync_local_presentation_colors(session, ui);
                }
            }

            ImGui::Spacing();
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(ui::to_imvec4(ui::kTextSecondary), "HAZARDS:");
            ImGui::SameLine(0.0f, 6.0f);
            if (draw_cyber_stepper("LocHzStep", ui.local_hazards_enabled ? "ON" : "OFF", 96.0f, true) != 0) {
                ui.local_hazards_enabled = !ui.local_hazards_enabled;
                session.set_hazards_enabled(ui.local_hazards_enabled);
            }

            ImGui::SameLine(0.0f, 14.0f);
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(ui::to_imvec4(ui::kTextSecondary), "ITEMS:");
            static constexpr std::array<const char*, 4> kLocItemNames = {"OFF", "LOW", "MED", "HIGH"};
            ImGui::SameLine(0.0f, 6.0f);
            const int itm_delta = draw_cyber_stepper(
                "LocItmStep",
                kLocItemNames[std::min<uint8_t>(static_cast<uint8_t>(ui.local_items_mode), 3u)],
                108.0f, true);
            if (itm_delta != 0) {
                const int next_im = (static_cast<int>(ui.local_items_mode) + itm_delta + 4) % 4;
                ui.local_items_mode = static_cast<sim::ItemsMode>(next_im);
                session.set_items_mode(ui.local_items_mode);
            }

            ImGui::SameLine(0.0f, 14.0f);
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(ui::to_imvec4(ui::kTextSecondary), "ULTIMATES:");
            ImGui::SameLine(0.0f, 6.0f);
            if (draw_cyber_stepper("LocUltStep", ui.local_ultimates_enabled ? "ON" : "OFF", 96.0f, true) != 0) {
                ui.local_ultimates_enabled = !ui.local_ultimates_enabled;
                session.set_ultimates_enabled(ui.local_ultimates_enabled);
            }

            ImGui::SameLine(0.0f, 14.0f);
            ImGui::AlignTextToFramePadding();
            {
                ui::ScopedFont mf(ui.fonts.mono);
                ImGui::TextColored(
                    ui::to_imvec4(ui::kTextMuted),
                    "Pads: %zu",
                    input.connected_gamepad_count());
            }
            ImGui::PopStyleVar();
        }
        ui::end_cyber_panel();

        ImGui::Spacing();

        // Visual Fighter Loadout Grid (0 dropdowns)
        const int pcount = std::clamp(ui.local_player_count, 2, 6);
        const int cols = (pcount <= 4) ? 2 : 3;
        const float footer_h = 54.0f;
        const float grid_h = std::max(180.0f, ImGui::GetContentRegionAvail().y - footer_h);
        int active_input_count = 0;

        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        if (ImGui::BeginChild("##LocalFighterGrid", ImVec2(0.0f, grid_h), ImGuiChildFlags_None)) {
            const float avail_w = ImGui::GetContentRegionAvail().x;
            const float gap = 10.0f;
            const float card_w = std::floor((avail_w - gap * static_cast<float>(cols - 1)) / static_cast<float>(cols));
            const float card_h = (pcount <= 2) ? std::max(256.0f, std::min(324.0f, grid_h - 4.0f)) : 312.0f;
            auto& slots = input.slots();

            for (int p = 0; p < pcount; ++p) {
                if ((p % cols) != 0) {
                    ImGui::SameLine(0.0f, gap);
                }
                ImGui::PushID(700 + p);

                const std::size_t ps = static_cast<std::size_t>(p);
                if (slots[ps].kind != InputSourceKind::Gamepad) {
                    ui.frontend.local_player_ready[ps] = false;
                }
                const bool is_ready =
                    (slots[ps].kind == InputSourceKind::Gamepad) && ui.frontend.local_player_ready[ps];
                const uint8_t cur_col = static_cast<uint8_t>(ui.frontend.local_color_slots[ps] % sim::kMaxPlayers);
                const auto acc = player_accent_color(cur_col);
                const ui::UiColor acc_col{acc[0], acc[1], acc[2], 1.0f};
                const ui::UiColor card_accent = is_ready ? ui::kStatusSuccess : acc_col;

                char card_id[32]{};
                std::snprintf(card_id, sizeof(card_id), "##LocP%dCard", p);
                if (ui::begin_cyber_panel(card_id, nullptr, ImVec2(card_w, card_h), &ui.fonts, 10.0f, card_accent)) {
                    // Header row: Player title + optional READY! badge + color swatches + View Moves button
                    const float p_hdr_y = ImGui::GetCursorPosY();
                    {
                        ui::ScopedFont hf(ui.fonts.heading);
                        ImGui::TextColored(ui::to_imvec4(acc_col), "P%d", p + 1);
                    }
                    if (is_ready) {
                        ImGui::SameLine(0.0f, 6.0f);
                        ImGui::SetCursorPosY(p_hdr_y + 1.0f);
                        ui::badge_pill("READY!", ui::rgba_hex(0x13261Bu), ui::kStatusSuccess, &ui.fonts, true, false);
                    }
                    ImGui::SameLine(0.0f, 8.0f);
                    ImGui::SetCursorPosY(p_hdr_y);
                    uint8_t new_col = cur_col;
                    bool col_changed = false;
                    char sw_id[24]{};
                    std::snprintf(sw_id, sizeof(sw_id), "LocSwP%d", p);
                    ui::draw_color_swatch_row(sw_id, cur_col, true, new_col, col_changed);
                    if (col_changed) {
                        ui.frontend.local_player_ready[ps] = false;
                        ui.frontend.local_color_slots[ps] = new_col;
                        sync_local_presentation_colors(session, ui);
                    }
                    sim::CharacterId chosen_cid = session.active_roster()[ps];
                    {
                        const float vm_w = 96.0f;
                        const float vm_x = std::max(ImGui::GetCursorPosX() + 6.0f, card_w - 20.0f - vm_w);
                        ImGui::SameLine(vm_x);
                        ImGui::SetCursorPosY(p_hdr_y);
                        if (ui::ghost_button("View Moves##LocVM", ImVec2(vm_w, 0.0f), true)) {
                            ui.move_list_owner_slot = static_cast<uint8_t>(ps);
                            ui.move_list_preview_char = chosen_cid;
                            ui.show_setup_move_list = true;
                        }
                    }

                    // Visual Fighter Portrait Cards (0 dropdowns)
                    const float port_w = (pcount <= 2) ? 62.0f : ((pcount <= 4) ? 58.0f : 50.0f);
                    const float port_h = (pcount <= 2) ? 54.0f : 44.0f;
                    char pk_id[32]{};
                    std::snprintf(pk_id, sizeof(pk_id), "LocFP%d", p);
                    if (draw_fighter_portrait_card_picker(pk_id, chosen_cid, ui, port_w, port_h, true)) {
                        ui.frontend.local_player_ready[ps] = false;
                        session.set_player_character(ps, chosen_cid);
                        session.reset_match(
                            SessionMode::LocalVersus,
                            static_cast<uint8_t>(pcount),
                            static_cast<uint8_t>(ui.local_stocks),
                            0xED6ECA5Eu,
                            0u);
                        sync_local_presentation_colors(session, ui);
                    }

                    // Highlighted fighter name, archetype & 1-line blurb
                    const FighterProfileMeta& fm = fighter_profile_meta(chosen_cid);
                    const ui::UiColor fam_col{fm.accent_rgb[0], fm.accent_rgb[1], fm.accent_rgb[2], 1.0f};
                    ui::badge_pill(fm.archetype, ui::kBgInput, fam_col, &ui.fonts, true, false);
                    ImGui::SameLine(0.0f, 8.0f);
                    ImGui::TextColored(ui::to_imvec4(ui::kTextPrimary), "%s", fm.name);
                    {
                        ui::ScopedFont mf(ui.fonts.mono);
                        ImGui::PushTextWrapPos(0.0f);
                        ImGui::TextColored(ui::to_imvec4(ui::kTextMuted), "%s", fm.blurb);
                        ImGui::PopTextWrapPos();
                    }

                    // Input Source < Value > stepper + CPU Level stepper or TapJmp
                    int src_idx = source_slot_to_stepper_idx(slots[ps]);
                    if (src_idx != 0) {
                        ++active_input_count;
                    }
                    const bool is_cpu_slot = (slots[ps].kind == InputSourceKind::Cpu);
                    const bool is_human_slot =
                        (slots[ps].kind == InputSourceKind::KeyboardP1 ||
                         slots[ps].kind == InputSourceKind::KeyboardP2 ||
                         slots[ps].kind == InputSourceKind::Gamepad);
                    const float right_ctrl_w = is_cpu_slot ? 114.0f : (is_human_slot ? 84.0f : 0.0f);
                    const float step_w = std::max(120.0f, ImGui::GetContentRegionAvail().x - right_ctrl_w - 6.0f);
                    const std::string src_lbl = format_input_source_label(slots[ps], input);
                    char st_id[24]{};
                    std::snprintf(st_id, sizeof(st_id), "LocSrc%d", p);
                    const int src_delta = draw_cyber_stepper(st_id, src_lbl.c_str(), step_w, true);
                    if (src_delta != 0) {
                        const auto prev_slots = slots;
                        apply_stepper_idx_to_slot(input, ps, src_idx + src_delta);
                        for (std::size_t j = 0u; j < sim::kMaxPlayers; ++j) {
                            if (slots[j].kind != prev_slots[j].kind ||
                                slots[j].gamepad_slot != prev_slots[j].gamepad_slot) {
                                ui.frontend.local_player_ready[j] = false;
                            }
                        }
                        sync_input_slots_to_session_cpu(slots, session);
                    }

                    if (slots[ps].kind == InputSourceKind::Cpu) {
                        int cpu_lv = std::clamp<int>(
                            static_cast<int>(slots[ps].cpu_level),
                            static_cast<int>(sim::kMinCpuLevel),
                            static_cast<int>(sim::kMaxCpuLevel));
                        ImGui::SameLine(0.0f, 6.0f);
                        char lv_lbl[20]{};
                        std::snprintf(lv_lbl, sizeof(lv_lbl), "LV %d", cpu_lv);
                        char lv_id[24]{};
                        std::snprintf(lv_id, sizeof(lv_id), "LocLv%d", p);
                        const int lv_delta = draw_cyber_stepper(lv_id, lv_lbl, 108.0f, true);
                        if (lv_delta != 0) {
                            cpu_lv = std::clamp(
                                cpu_lv + lv_delta,
                                static_cast<int>(sim::kMinCpuLevel),
                                static_cast<int>(sim::kMaxCpuLevel));
                            slots[ps].cpu_level = static_cast<uint8_t>(cpu_lv);
                            session.set_cpu_level(ps, slots[ps].cpu_level);
                        }
                    } else if (is_human_slot) {
                        ImGui::SameLine(0.0f, 6.0f);
                        input.sync_slot_tap_jump(ps);
                        if (ImGui::Checkbox("TapJmp", &slots[ps].tap_jump_enabled)) {
                            if (slots[ps].kind == InputSourceKind::Gamepad) {
                                input.controls_mut().profiles[ps].gamepad.tap_jump =
                                    slots[ps].tap_jump_enabled ? 1u : 0u;
                                input.mark_controls_dirty();
                            } else if (slots[ps].kind == InputSourceKind::KeyboardP1 ||
                                       slots[ps].kind == InputSourceKind::KeyboardP2) {
                                input.controls_mut().profiles[ps].keyboard.tap_jump =
                                    slots[ps].tap_jump_enabled ? 1u : 0u;
                                input.mark_controls_dirty();
                            }
                        }
                    }

                    if (ps == 0u) {
                        ImGui::Dummy(ImVec2(0.0f, 2.0f));
                        ui::ScopedFont mf(ui.fonts.mono);
                        ImGui::PushTextWrapPos(0.0f);
                        ImGui::TextColored(
                            ui::to_imvec4(ui::kTextMuted),
                            "[LB/RB] Fighter  [Y] Color  [X] Moves  [Start] Fight");
                        ImGui::PopTextWrapPos();
                    } else if (slots[ps].kind == InputSourceKind::Gamepad) {
                        ImGui::Dummy(ImVec2(0.0f, 2.0f));
                        ui::ScopedFont mf(ui.fonts.mono);
                        ImGui::PushTextWrapPos(0.0f);
                        if (is_ready) {
                            ImGui::TextColored(
                                ui::to_imvec4(ui::kStatusSuccess),
                                "READY!  [B] Unlock  [X] Moves");
                        } else {
                            ImGui::TextColored(
                                ui::to_imvec4(ui::kTextMuted),
                                "[< >] Fighter  [Y] Color  [X] Moves  [A] Ready");
                        }
                        ImGui::PopTextWrapPos();
                    }
                }
                ui::end_cyber_panel();
                ImGui::PopID();
            }
        }
        ImGui::EndChild();
        ImGui::PopStyleColor();

        // Footer Action Bar
        ImGui::Spacing();
        const float ftr_y = ImGui::GetCursorPosY();
        const float fight_w = 240.0f;
        if (ui::cyber_button("FIGHT!##LocalStartMatch", ImVec2(fight_w, 44.0f), ui::CyberButtonStyle::Primary, &ui.fonts)) {
            launch_local_versus_match(session, input, ui, pcount);
        }
        ImGui::SameLine(0.0f, 14.0f);
        if (ui::cyber_button("CONTROLS##LocalCtrl", ImVec2(148.0f, 44.0f), ui::CyberButtonStyle::Secondary, &ui.fonts)) {
            open_settings(ui.frontend, 1);
        }
        if (active_input_count < 2) {
            ImGui::SameLine(0.0f, 14.0f);
            ImGui::SetCursorPosY(ftr_y + std::floor((44.0f - ImGui::GetTextLineHeight()) * 0.5f));
            ImGui::TextColored(
                ui::to_imvec4(ui::kAccentAmber),
                "Tip: Assign Keyboard, Gamepad, or CPU to at least 2 slots above.");
        } else {
            const char* loc_prompt = "[D-Pad] Stage/Rules  [Start] Fight  [A on extra pad] Join  [B] Back";
            float lp_w = 0.0f;
            {
                ui::ScopedFont mf(ui.fonts.mono);
                lp_w = ImGui::CalcTextSize(loc_prompt).x;
            }
            const float prev_right = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x;
            const float avail_right = ImGui::GetWindowContentRegionMax().x - 8.0f;
            if (prev_right + 16.0f + lp_w <= avail_right) {
                ImGui::SameLine(avail_right - lp_w);
                ImGui::SetCursorPosY(ftr_y + std::floor((44.0f - ImGui::GetTextLineHeight()) * 0.5f));
            } else {
                ImGui::Spacing();
            }
            draw_controller_prompt_footer(loc_prompt, ui.fonts);
        }
    }
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);

    // Optional Move List Drawer/Modal triggered from Local Setup "View Moves" or pad X button
    if (ui.show_setup_move_list) {
        const std::size_t ml_owner = std::min<std::size_t>(ui.move_list_owner_slot, sim::kMaxPlayers - 1u);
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
        if (ImGui::Begin("##EdgecaseSetupMoveListModal", nullptr, flags)) {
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
                ImGui::TextColored(
                    ui::to_imvec4(ui::kAccentOrange),
                    "P%u MOVE LIST",
                    static_cast<unsigned>(ml_owner + 1u));
            }
            const float cl_w = 104.0f;
            ImGui::SameLine(std::max(260.0f, wsz.x - 18.0f - cl_w));
            ImGui::SetCursorPosY(hdr_y);
            if (ui::cyber_button("CLOSE##SetupMLClose", ImVec2(cl_w, 28.0f), ui::CyberButtonStyle::Secondary, &ui.fonts)) {
                ui.show_setup_move_list = false;
            }
            if (ui.frontend.focus_tracker.reset_move_list_modal) {
                ImGui::SetItemDefaultFocus();
            }
            ImGui::Spacing();
            const bool owner_gp = (input.slots()[ml_owner].kind == InputSourceKind::Gamepad);
            draw_move_list_panel(ui.move_list_preview_char, input.controls(), ml_owner, owner_gp, ui, true);
        }
        ImGui::End();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(2);
    }
}

bool draw_settings_screen(
    SessionController& session,
    InputDriver& input,
    FeelAudio& audio,
    LabUiState& ui) {
    bool vsync_changed = false;
    int& settings_tab = ui.frontend.settings_tab;
    settings_tab = std::clamp(settings_tab, 0, 1);

    const ImGuiIO& io = ImGui::GetIO();
    const float disp_w = io.DisplaySize.x;
    const float disp_h = io.DisplaySize.y;
    const UiPlayfieldRect pf = resolve_playfield_rect(ui.ui_viewport, disp_w, disp_h);

    ImGui::GetBackgroundDrawList()->AddRectFilled(
        ImVec2(0.0f, 0.0f), ImVec2(disp_w, disp_h),
        ui::to_col32(ui::kBgVoid.with_alpha(0.68f)));

    const float win_w = std::min(920.0f, std::max(600.0f, pf.w - 44.0f));
    const float win_h = std::min(620.0f, std::max(440.0f, pf.h - 44.0f));
    ImGui::SetNextWindowPos(
        ImVec2(pf.x + pf.w * 0.5f, pf.y + pf.h * 0.5f),
        ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(win_w, win_h), ImGuiCond_Always);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f, 16.0f));

    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings;

    if (ui.frontend.focus_tracker.reset_settings) {
        ImGui::SetNextWindowFocus();
    }
    if (ImGui::Begin("##EdgecaseSettingsModal", nullptr, flags)) {
        if (!io.WantTextInput && !input.is_rebinding() && !input.is_claiming_controller()) {
            const int tab_delta =
                (ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false) ? 1 : 0) -
                (ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false) ? 1 : 0);
            if (tab_delta != 0) {
                settings_tab = cycle_tab_index(settings_tab, tab_delta, 2);
            }
        }
        const ImVec2 wpos = ImGui::GetWindowPos();
        const ImVec2 wsz = ImGui::GetWindowSize();
        ui::draw_chamfer_panel(
            ImGui::GetWindowDrawList(),
            wpos, ImVec2(wpos.x + wsz.x, wpos.y + wsz.y),
            ui::kBgPanel.with_alpha(0.96f),
            ui::kBorderStrong.with_alpha(0.85f),
            16.0f, 0.0f, 16.0f, 0.0f,
            ui::UiColor{0.0f, 0.0f, 0.0f, 0.0f}, 0.0f,
            ui::kAccentOrange, 3.5f);

        const float hdr_y = ImGui::GetCursorPosY();
        {
            ui::ScopedFont tf(ui.fonts.title);
            ImGui::TextColored(ui::to_imvec4(ui::kTextPrimary), "CONTROLS & AUDIO");
        }
        const float back_w = 132.0f;
        ImGui::SameLine(std::max(320.0f, ImGui::GetWindowContentRegionMax().x - back_w));
        ImGui::SetCursorPosY(hdr_y);
        if (ui::cyber_button("BACK##SetBack", ImVec2(back_w, 34.0f), ui::CyberButtonStyle::Secondary, &ui.fonts)) {
            if (input.is_rebinding()) {
                input.cancel_rebind();
            }
            close_settings(ui.frontend);
            if (ui.frontend.screen == FrontEndScreen::LocalSetup) {
                input.reset_couch_lobby_latches();
            }
        }

        ImGui::Spacing();
        ui::badge_pill("[LB]", ui::kBgInput, ui::kTextMuted, &ui.fonts, true, true);
        ImGui::SameLine(0.0f, 6.0f);
        if (ui::toggle_pill("DISPLAY & AUDIO", settings_tab == 0, false)) {
            settings_tab = 0;
        }
        if (ui.frontend.focus_tracker.reset_settings && settings_tab == 0) {
            ImGui::SetItemDefaultFocus();
        }
        ImGui::SameLine(0.0f, 8.0f);
        if (ui::toggle_pill("CONTROLS & REBINDING", settings_tab == 1, false)) {
            settings_tab = 1;
        }
        if (ui.frontend.focus_tracker.reset_settings && settings_tab == 1) {
            ImGui::SetItemDefaultFocus();
        }
        ImGui::SameLine(0.0f, 6.0f);
        ui::badge_pill("[RB]", ui::kBgInput, ui::kTextMuted, &ui.fonts, true, true);
        ImGui::Spacing();

        const float body_h = std::max(220.0f, ImGui::GetContentRegionAvail().y - 24.0f);
        if (settings_tab == 0) {
            if (ui::begin_cyber_panel("##SettingsDispAudio", "DISPLAY, AUDIO & UPDATES", ImVec2(0.0f, body_h), &ui.fonts, 12.0f)) {
                draw_display_and_version_block(session, input, audio, ui, vsync_changed);
            }
            ui::end_cyber_panel();
        } else {
            if (ui::begin_cyber_panel("##SettingsControls", "PER-PLAYER KEYBOARD & GAMEPAD BINDINGS", ImVec2(0.0f, body_h), &ui.fonts, 12.0f)) {
                draw_controls_editor_block(input, ui, &session);
            }
            ui::end_cyber_panel();
        }
        ImGui::Dummy(ImVec2(0.0f, 2.0f));
        draw_controller_prompt_footer("[LB/RB] Switch Tab   [B] Back", ui.fonts);
    }
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);
    return vsync_changed;
}

bool draw_shared_start_menu(
    SessionController& session,
    InputDriver& input,
    FeelAudio& audio,
    LabUiState& ui,
    uint64_t now_ms,
    bool is_online) {
    bool vsync_changed = false;
    const ImGuiIO& io = ImGui::GetIO();
    const float disp_w = io.DisplaySize.x;
    const float disp_h = io.DisplaySize.y;
    const UiPlayfieldRect pf = resolve_playfield_rect(ui.ui_viewport, disp_w, disp_h);

    ImGui::GetBackgroundDrawList()->AddRectFilled(
        ImVec2(0.0f, 0.0f), ImVec2(disp_w, disp_h),
        ui::to_col32(ui::kBgVoid.with_alpha(is_online ? 0.44f : 0.52f)));

    const float win_w = std::min(940.0f, std::max(640.0f, pf.w - 36.0f));
    const float win_h = std::min(620.0f, std::max(440.0f, pf.h - 36.0f));
    ImGui::SetNextWindowPos(
        ImVec2(pf.x + pf.w * 0.5f, pf.y + pf.h * 0.5f),
        ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(win_w, win_h), ImGuiCond_Always);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f, 12.0f));

    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings;

    const char* win_id = is_online ? "##EdgecaseOnlineMatchMenu" : "##EdgecasePauseMenu";
    if (ui.frontend.focus_tracker.reset_start_menu) {
        ImGui::SetNextWindowFocus();
    }
    if (ImGui::Begin(win_id, nullptr, flags)) {
        const ImVec2 wpos = ImGui::GetWindowPos();
        const ImVec2 wsz = ImGui::GetWindowSize();
        const bool sim_paused_now = (!is_online && ui.frontend.local_sim_paused);
        const ui::UiColor accent = is_online ? ui::kAccentOrange : (sim_paused_now ? ui::kStatusDanger : ui::kAccentAmber);
        ui::draw_chamfer_panel(
            ImGui::GetWindowDrawList(),
            wpos, ImVec2(wpos.x + wsz.x, wpos.y + wsz.y),
            ui::kBgPanel.with_alpha(0.96f),
            accent.with_alpha(0.84f),
            14.0f, 0.0f, 14.0f, 0.0f,
            ui::UiColor{0.0f, 0.0f, 0.0f, 0.0f}, 0.0f,
            accent, 3.5f);

        const std::size_t owner_slot = std::min<std::size_t>(
            is_online ? session.local_online_slot() : ui.frontend.start_menu_owner_slot,
            sim::kMaxPlayers - 1u);
        const sim::CharacterId owner_cid = session.state().fighters[owner_slot].character_id;
        static sim::CharacterId s_ml_cid = sim::CharacterId::Base;
        static sim::CharacterId s_ml_last_owner_cid = sim::CharacterId::Base;
        static bool s_ml_init = false;
        static std::size_t s_ml_owner = 99u;
        if (!s_ml_init || s_ml_owner != owner_slot || s_ml_last_owner_cid != owner_cid) {
            s_ml_cid = owner_cid;
            s_ml_last_owner_cid = owner_cid;
            s_ml_owner = owner_slot;
            s_ml_init = true;
        }

        // Compact 40px Header Row: portrait + P<n> Start Menu + live badge + mode/stage + Resume
        const float hdr_y = ImGui::GetCursorPosY();
        draw_fighter_portrait_widget(owner_cid, 40.0f, 40.0f, ui, true);
        ImGui::SameLine(0.0f, 10.0f);
        ImGui::SetCursorPosY(hdr_y);
        ImGui::BeginGroup();
        {
            ui::ScopedFont tf(ui.fonts.heading);
            ImGui::TextColored(
                ui::to_imvec4(accent),
                is_online ? "ONLINE MENU  -  P%zu" : "START MENU  -  P%zu",
                owner_slot + 1u);
        }
        ImGui::SameLine(0.0f, 10.0f);
        ui::badge_pill(
            sim_paused_now ? "SIMULATION PAUSED" : "LIVE - MATCH CONTINUES",
            sim_paused_now ? ui::kDangerBg : ui::rgba_hex(0x13261Bu),
            sim_paused_now ? ui::kDangerText : ui::kStatusSuccess,
            &ui.fonts, true);
        {
            const char* mode_lbl = is_online
                                       ? "ONLINE MATCH"
                                       : ((session.mode() == SessionMode::TrainingLab) ? "TRAINING LAB" : "LOCAL VERSUS");
            const char* stg_lbl = stage_name_safe(ui.content_meta, static_cast<int>(session.active_stage()));
            ui::ScopedFont mf(ui.fonts.mono);
            if (is_online) {
                ImGui::TextColored(
                    ui::to_imvec4(ui::kTextSecondary),
                    "%s  |  %s  |  PING %ums",
                    mode_lbl, stg_lbl, ui.online.client.ping_ms());
            } else {
                ImGui::TextColored(ui::to_imvec4(ui::kTextSecondary), "%s  |  %s", mode_lbl, stg_lbl);
            }
        }
        ImGui::EndGroup();
        const float res_w = 122.0f;
        ImGui::SameLine(std::max(380.0f, wsz.x - 18.0f - res_w));
        ImGui::SetCursorPosY(hdr_y + 3.0f);
        if (ui::cyber_button("RESUME##SMRes", ImVec2(res_w, 34.0f), ui::CyberButtonStyle::Primary, &ui.fonts)) {
            if (is_online) {
                ui.frontend.online_match_menu_open = false;
                ui.frontend.show_controls_cheatsheet = false;
                input.swallow_all_held_gamepad_buttons();
            } else {
                const bool was_paused = ui.frontend.local_sim_paused;
                ui.frontend.pause_menu_open = false;
                ui.frontend.local_sim_paused = false;
                session.set_paused(false);
                if (was_paused) {
                    input.swallow_all_held_gamepad_buttons();
                } else {
                    input.swallow_held_gamepad_buttons_for_player_slot(owner_slot);
                }
            }
        }

        // 4 Shared Tabs with LB/RB switching: Move List | Controller | Settings | Quit / Leave
        int& tab = ui.frontend.start_menu_tab;
        tab = std::clamp(tab, 0, 3);
        if (!io.WantTextInput && !input.is_rebinding() && !input.is_claiming_controller()) {
            const int tab_delta =
                (ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false) ? 1 : 0) -
                (ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false) ? 1 : 0);
            if (tab_delta != 0) {
                tab = cycle_tab_index(tab, tab_delta, 4);
                if (tab == 0) {
                    s_ml_cid = owner_cid;
                }
            }
        }
        const char* tab3_lbl = is_online ? "LEAVE MATCH##SMTab3" : "MATCH / QUIT##SMTab3";
        ui::badge_pill("[LB]", ui::kBgInput, ui::kTextMuted, &ui.fonts, true, true);
        ImGui::SameLine(0.0f, 6.0f);
        if (ui::toggle_pill("MOVE LIST##SMTab0", tab == 0, false)) {
            tab = 0;
            s_ml_cid = owner_cid;
        }
        if (ui.frontend.focus_tracker.reset_start_menu && tab == 0) {
            ImGui::SetItemDefaultFocus();
        }
        ImGui::SameLine(0.0f, 8.0f);
        if (ui::toggle_pill("CONTROLLER##SMTab1", tab == 1, false)) {
            tab = 1;
        }
        if (ui.frontend.focus_tracker.reset_start_menu && tab == 1) {
            ImGui::SetItemDefaultFocus();
        }
        ImGui::SameLine(0.0f, 8.0f);
        if (ui::toggle_pill("SETTINGS##SMTab2", tab == 2, false)) {
            tab = 2;
        }
        if (ui.frontend.focus_tracker.reset_start_menu && tab == 2) {
            ImGui::SetItemDefaultFocus();
        }
        ImGui::SameLine(0.0f, 8.0f);
        if (ui::toggle_pill(tab3_lbl, tab == 3, false)) {
            tab = 3;
        }
        if (ui.frontend.focus_tracker.reset_start_menu && tab == 3) {
            ImGui::SetItemDefaultFocus();
        }
        ImGui::SameLine(0.0f, 6.0f);
        ui::badge_pill("[RB]", ui::kBgInput, ui::kTextMuted, &ui.fonts, true, true);

        const float body_h = std::max(240.0f, ImGui::GetContentRegionAvail().y - 26.0f);
        const std::size_t input_slot = resolve_effective_input_slot(session.mode(), owner_slot);
        if (tab == 0) {
            if (ui::begin_cyber_panel("##SMMoveListCard", nullptr, ImVec2(0.0f, body_h), &ui.fonts, 10.0f, accent)) {
                const bool is_gp = (input.slots()[input_slot].kind == InputSourceKind::Gamepad);
                draw_move_list_panel(s_ml_cid, input.controls(), input_slot, is_gp, ui, true);
            }
            ui::end_cyber_panel();
        } else if (tab == 1) {
            if (ui::begin_cyber_panel("##SMCtrlCard", "LIVE CONTROLLER HOT-SWAP", ImVec2(0.0f, body_h), &ui.fonts, 10.0f, accent)) {
                draw_controller_hotswap_panel(
                    input, ui, input_slot, session.mode(), session.player_count(), &session);
            }
            ui::end_cyber_panel();
        } else if (tab == 2) {
            if (ui::begin_cyber_panel("##SMSetCard", "AUDIO & QUICK DISPLAY", ImVec2(0.0f, body_h), &ui.fonts, 10.0f, accent)) {
                draw_audio_controls_block(audio, ui);
                ImGui::Spacing();
                ImGui::Separator();
                ImGui::Spacing();
                if (ImGui::Checkbox("VSync##SMVsync", &ui.vsync_enabled)) {
                    vsync_changed = true;
                }
                ImGui::SameLine(0.0f, 16.0f);
                ImGui::Checkbox("Smooth Interp##SMInterp", &ui.render_interpolation);
                ImGui::SameLine(0.0f, 16.0f);
                ImGui::Checkbox("Visual FX##SMVfx", &ui.vfx_enabled);
                if (ImGui::Checkbox("Controller Rumble##SMRmb", &input.controls_mut().rumble_enabled)) {
                    input.mark_controls_dirty();
                    if (!input.controls().rumble_enabled) {
                        input.stop_all_rumble();
                    }
                }
            }
            ui::end_cyber_panel();
        } else {
            if (ui::begin_cyber_panel("##SMQuitCard", is_online ? "MATCH ACTIONS" : "MATCH & EXIT", ImVec2(0.0f, body_h), &ui.fonts, 10.0f, accent)) {
                if (!is_online) {
                    const char* ps_lbl = ui.frontend.local_sim_paused
                                             ? "RESUME SIMULATION##SMPauseSim"
                                             : "PAUSE SIMULATION##SMPauseSim";
                    if (ui::cyber_button(
                            ps_lbl,
                            ImVec2(-1.0f, 40.0f),
                            ui.frontend.local_sim_paused ? ui::CyberButtonStyle::Success : ui::CyberButtonStyle::Secondary,
                            &ui.fonts)) {
                        ui.frontend.local_sim_paused = !ui.frontend.local_sim_paused;
                        session.set_paused(ui.frontend.local_sim_paused);
                    }
                    ImGui::Dummy(ImVec2(0.0f, 6.0f));
                    if (ui::cyber_button("RESTART MATCH##PauseRematch", ImVec2(-1.0f, 38.0f), ui::CyberButtonStyle::Secondary, &ui.fonts)) {
                        exit_move_preview(session, ui);
                        reset_potg_for_new_match(ui);
                        session.reset_match(session.mode(), session.player_count(), session.starting_stocks());
                        session.set_paused(false);
                        ui.hud_impact.reset();
                        ui.callout_splash.clear();
                        ui.frontend.pause_menu_open = false;
                        ui.frontend.local_sim_paused = false;
                    }
                    ImGui::Dummy(ImVec2(0.0f, 6.0f));
                    if (ui::cyber_button("CONTROLS & AUDIO##PauseSettings", ImVec2(-1.0f, 38.0f), ui::CyberButtonStyle::Secondary, &ui.fonts)) {
                        open_settings(ui.frontend, 1);
                    }
                    if (session.mode() == SessionMode::LocalVersus) {
                        ImGui::Dummy(ImVec2(0.0f, 6.0f));
                        if (ui::cyber_button("RETURN TO SETUP##PauseLocalSetup", ImVec2(-1.0f, 38.0f), ui::CyberButtonStyle::Secondary, &ui.fonts)) {
                            enter_local_setup_screen(session, input, ui);
                        }
                    }
                    ImGui::Dummy(ImVec2(0.0f, 6.0f));
#if EDGECASE_ENABLE_STUDIO
                    const char* drawer_btn_lbl = "STUDIO / LAB DRAWER (F1)##PauseDrawer";
#else
                    const char* drawer_btn_lbl = "TRAINING / LAB TOOLS (F1)##PauseDrawer";
#endif
                    if (ui::cyber_button(drawer_btn_lbl, ImVec2(-1.0f, 38.0f), ui::CyberButtonStyle::Secondary, &ui.fonts)) {
                        ui.frontend.pause_menu_open = false;
                        ui.frontend.local_sim_paused = false;
                        session.set_paused(false);
                        ui.show_lab_drawer = true;
                    }
                    ImGui::Dummy(ImVec2(0.0f, 10.0f));
                    if (ui::cyber_button("EXIT TO TITLE##PauseMainMenu", ImVec2(-1.0f, 40.0f), ui::CyberButtonStyle::Danger, &ui.fonts)) {
                        exit_move_preview(session, ui);
                        reset_potg_for_new_match(ui);
                        session.set_paused(false);
                        ui.hud_impact.reset();
                        ui.callout_splash.clear();
                        ui.frontend.pause_menu_open = false;
                        ui.frontend.local_sim_paused = false;
                        ui.show_lab_drawer = false;
                        ui.frontend.screen = FrontEndScreen::Title;
                    }
                } else {
                    ImGui::TextColored(
                        ui::to_imvec4(ui::kTextSecondary),
                        "The online simulation continues running live for all players while this menu is open.");
                    ImGui::Dummy(ImVec2(0.0f, 10.0f));
                    if (ui::cyber_button("CONTROLS & AUDIO##OnlineSettings", ImVec2(-1.0f, 40.0f), ui::CyberButtonStyle::Secondary, &ui.fonts)) {
                        ui.frontend.online_match_menu_open = false;
                        ui.frontend.show_controls_cheatsheet = false;
                        open_settings(ui.frontend, 1);
                    }
                    ImGui::Dummy(ImVec2(0.0f, 6.0f));
                    if (ui::cyber_button("REPORT BUG / FEEDBACK##OnlineFeedback", ImVec2(-1.0f, 38.0f), ui::CyberButtonStyle::Secondary, &ui.fonts)) {
                        const std::string url = build_github_feedback_url(
                            current_app_version(), current_platform_key(), "Online Match");
                        (void)SDL_OpenURL(url.c_str());
                    }
                    ImGui::Dummy(ImVec2(0.0f, 12.0f));
                    if (ui::cyber_button("LEAVE MATCH##OnlineLeave", ImVec2(-1.0f, 42.0f), ui::CyberButtonStyle::Danger, &ui.fonts)) {
                        leave_online_match_to_hub(session, ui, now_ms);
                    }
                }
            }
            ui::end_cyber_panel();
        }

        // Persistent footer controller prompt bar
        {
            const char* sm_prompt = "[LB/RB] Tabs   [LT/RT] Fighter   [B / Start] Back to Fight";
            draw_controller_prompt_footer(sm_prompt, ui.fonts);
            const float prev_right = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x;
            const char* status_hint = sim_paused_now ? "SIM PAUSED" : "LIVE MATCH CONTINUES";
            float sw = 0.0f;
            {
                ui::ScopedFont mf(ui.fonts.mono);
                sw = ImGui::CalcTextSize(status_hint).x;
            }
            const float avail_right = ImGui::GetWindowContentRegionMax().x;
            if (prev_right + 16.0f + sw <= avail_right) {
                ImGui::SameLine(avail_right - sw);
            } else {
                ImGui::Spacing();
            }
            ui::ScopedFont mf(ui.fonts.mono);
            ImGui::TextColored(
                ui::to_imvec4(sim_paused_now ? ui::kAccentAmber : ui::kTextMuted),
                "%s", status_hint);
        }
    }
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);
    return vsync_changed;
}

bool draw_pause_overlay(
    SessionController& session,
    InputDriver& input,
    FeelAudio& audio,
    LabUiState& ui,
    uint64_t now_ms) {
    if (!ui.frontend.pause_menu_open || session.mode() == SessionMode::OnlineMatch) {
        return false;
    }
    return draw_shared_start_menu(session, input, audio, ui, now_ms, false);
}

bool draw_online_match_overlay(
    SessionController& session,
    InputDriver& input,
    FeelAudio& audio,
    LabUiState& ui,
    uint64_t now_ms) {
    if (!ui.frontend.online_match_menu_open || session.mode() != SessionMode::OnlineMatch) {
        return false;
    }
    return draw_shared_start_menu(session, input, audio, ui, now_ms, true);
}

}  // namespace

void draw_fighter_portrait_widget(
    sim::CharacterId cid,
    float w,
    float h,
    const LabUiState& ui,
    bool highlight_border) {
    const std::size_t idx = static_cast<std::size_t>(cid);
    const uint32_t tex = (idx < ui.fighter_portrait_tex.size()) ? ui.fighter_portrait_tex[idx] : 0u;
    const FighterProfileMeta& meta = fighter_profile_meta(cid);
    const ui::UiColor acc{meta.accent_rgb[0], meta.accent_rgb[1], meta.accent_rgb[2], 1.0f};
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 p1(p0.x + w, p0.y + h);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p0, p1, ui::to_col32(ui::kBgVoid), 4.0f);
    if (tex != 0u) {
        dl->AddImage(gl_tex_to_imgui(tex), ImVec2(p0.x + 1.0f, p0.y + 1.0f), ImVec2(p1.x - 1.0f, p1.y - 1.0f),
                     ImVec2(0.0f, 1.0f), ImVec2(1.0f, 0.0f));
    } else {
        dl->AddRectFilled(
            ImVec2(p0.x + 2.0f, p0.y + 2.0f), ImVec2(p1.x - 2.0f, p1.y - 2.0f),
            ui::to_col32(acc.with_alpha(0.24f)), 3.0f);
        char init[2]{meta.name[0], '\0'};
        ImFont* bf = (ui.fonts.heading != nullptr) ? ui.fonts.heading : ImGui::GetFont();
        const float px = std::min(h * 0.56f, bf->FontSize * 1.4f);
        const ImVec2 tsz = bf->CalcTextSizeA(px, FLT_MAX, 0.0f, init, nullptr);
        dl->AddText(
            bf, px,
            ImVec2(p0.x + (w - tsz.x) * 0.5f, p0.y + (h - tsz.y) * 0.5f),
            ui::to_col32(acc), init);
    }
    dl->AddRect(
        p0, p1,
        ui::to_col32(highlight_border ? acc : ui::kBorderStrong.with_alpha(0.80f)),
        4.0f, 0, highlight_border ? 2.0f : 1.0f);
    ImGui::Dummy(ImVec2(w, h));
}

void draw_stage_thumb_widget(
    sim::StageId sid,
    float w,
    float h,
    const LabUiState& ui,
    bool highlight_border) {
    const std::size_t idx = static_cast<std::size_t>(sid);
    const uint32_t tex = (idx < ui.stage_thumb_tex.size()) ? ui.stage_thumb_tex[idx] : 0u;
    const StageProfileMeta& meta = stage_profile_meta(sid);
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 p1(p0.x + w, p0.y + h);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p0, p1, ui::to_col32(ui::kBgVoid), 4.0f);
    if (tex != 0u) {
        dl->AddImage(gl_tex_to_imgui(tex), ImVec2(p0.x + 1.0f, p0.y + 1.0f), ImVec2(p1.x - 1.0f, p1.y - 1.0f),
                     ImVec2(0.0f, 1.0f), ImVec2(1.0f, 0.0f));
    } else {
        dl->AddRectFilledMultiColor(
            ImVec2(p0.x + 1.0f, p0.y + 1.0f), ImVec2(p1.x - 1.0f, p1.y - 1.0f),
            ui::to_col32(ui::rgba_hex(0x162436u)), ui::to_col32(ui::rgba_hex(0x1C3248u)),
            ui::to_col32(ui::rgba_hex(0x0D1520u)), ui::to_col32(ui::rgba_hex(0x121B28u)));
        char init[2]{meta.name[0], '\0'};
        ImFont* bf = (ui.fonts.heading != nullptr) ? ui.fonts.heading : ImGui::GetFont();
        const float px = std::min(h * 0.50f, bf->FontSize * 1.15f);
        const ImVec2 tsz = bf->CalcTextSizeA(px, FLT_MAX, 0.0f, init, nullptr);
        dl->AddText(
            bf, px,
            ImVec2(p0.x + (w - tsz.x) * 0.5f, p0.y + (h - tsz.y) * 0.5f),
            ui::to_col32(ui::kAccentAmber.with_alpha(0.85f)), init);
    }
    dl->AddRect(
        p0, p1,
        ui::to_col32(highlight_border ? ui::kAccentOrange : ui::kBorderStrong.with_alpha(0.75f)),
        4.0f, 0, highlight_border ? 2.2f : 1.0f);
    ImGui::Dummy(ImVec2(w, h));
}

int draw_cyber_stepper(
    const char* id_scope,
    const char* display_text,
    float total_w,
    bool enabled) {
    int delta = 0;
    ImGui::PushID(id_scope);
    ImGui::BeginDisabled(!enabled);
    const float btn_w = 24.0f;
    const float frame_h = ImGui::GetFrameHeight();
    const float eff_w = (total_w > 0.0f) ? std::max(btn_w * 2.0f + 42.0f, total_w) : std::max(108.0f, ImGui::CalcTextSize(display_text).x + btn_w * 2.0f + 18.0f);
    const float mid_w = eff_w - btn_w * 2.0f - 4.0f;

    if (ui::ghost_button("<##StepPrev", ImVec2(btn_w, frame_h), true)) {
        delta = -1;
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (ImGui::IsItemFocused()) {
        draw_focus_highlight_rect(dl, ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), 4.0f, 2.2f);
    }
    ImGui::SameLine(0.0f, 2.0f);
    const ImVec2 mp0 = ImGui::GetCursorScreenPos();
    const ImVec2 mp1(mp0.x + mid_w, mp0.y + frame_h);
    dl->AddRectFilled(mp0, mp1, ui::to_col32(ui::kBgInput.with_alpha(enabled ? 0.94f : 0.55f)), 3.0f);
    dl->AddRect(mp0, mp1, ui::to_col32(ui::kBorderSubtle), 3.0f, 0, 1.0f);
    ImFont* mf = ImGui::GetFont();
    const float fpx = mf->FontSize * 0.90f;
    const ImVec2 tsz = mf->CalcTextSizeA(fpx, FLT_MAX, 0.0f, display_text, nullptr);
    dl->PushClipRect(ImVec2(mp0.x + 2.0f, mp0.y), ImVec2(mp1.x - 2.0f, mp1.y), true);
    dl->AddText(
        mf, fpx,
        ImVec2(mp0.x + std::max(3.0f, (mid_w - tsz.x) * 0.5f), mp0.y + (frame_h - tsz.y) * 0.5f),
        ui::to_col32(enabled ? ui::kTextPrimary : ui::kTextMuted),
        display_text);
    dl->PopClipRect();
    ImGui::Dummy(ImVec2(mid_w, frame_h));
    ImGui::SameLine(0.0f, 2.0f);
    if (ui::ghost_button(">##StepNext", ImVec2(btn_w, frame_h), true)) {
        delta = 1;
    }
    if (ImGui::IsItemFocused()) {
        draw_focus_highlight_rect(dl, ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), 4.0f, 2.2f);
    }
    ImGui::EndDisabled();
    ImGui::PopID();
    return delta;
}

bool draw_fighter_portrait_card_picker(
    const char* id_scope,
    sim::CharacterId& selected_cid,
    const LabUiState& ui,
    float card_w,
    float card_h,
    bool show_custom_pills) {
    bool changed = false;
    ImGui::PushID(id_scope);
    const float gap = 4.0f;
    const float avail_w = std::max(card_w, ImGui::GetContentRegionAvail().x);
    const int cols = compute_portrait_picker_columns(
        avail_w, card_w, gap, sim::kBuiltInCharacterCount);
    const int rows = static_cast<int>(
        (sim::kBuiltInCharacterCount + static_cast<std::size_t>(cols) - 1u) /
        static_cast<std::size_t>(cols));
    // Compact-card heuristic: 54px (2P) uses full cards; 44px (3-6P) / 48px (Online) use compact cards.
    const bool compact_card = (card_h < 50.0f);
    const PortraitPickerCellHeight cell = compute_portrait_picker_cell_height(rows, compact_card);
    const float row_gap = cell.gap;
    const float eff_port_h = cell.port_h;
    const float label_h = cell.label_h;
    const float eff_w = std::max(
        44.0f,
        std::floor((avail_w - row_gap * static_cast<float>(cols - 1)) / static_cast<float>(cols)));
    const float full_h = eff_port_h + label_h;

    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(row_gap, row_gap));
    for (std::size_t ci = 0u; ci < sim::kBuiltInCharacterCount; ++ci) {
        if (ci > 0u && (static_cast<int>(ci) % cols) != 0) {
            ImGui::SameLine(0.0f, row_gap);
        }
        const auto cid = static_cast<sim::CharacterId>(ci);
        const FighterProfileMeta& meta = fighter_profile_meta(cid);
        const bool sel = (selected_cid == cid);
        const ui::UiColor acc{meta.accent_rgb[0], meta.accent_rgb[1], meta.accent_rgb[2], 1.0f};

        ImGui::PushID(static_cast<int>(ci));
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const ImVec2 p1(p0.x + eff_w, p0.y + full_h);
        if (ImGui::InvisibleButton("##FPBtn", ImVec2(eff_w, full_h), ImGuiButtonFlags_EnableNav)) {
            selected_cid = cid;
            changed = true;
        }
        const bool hov = ImGui::IsItemHovered();
        const bool focus = ImGui::IsItemFocused();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(
            p0, p1,
            ui::to_col32(sel ? ui::rgba_hex(0x232A38u) : ((hov || focus) ? ui::kBgCardHover : ui::kBgVoid)),
            4.0f);

        const uint32_t tex = ui.fighter_portrait_tex[ci];
        const ImVec2 ip0(p0.x + 2.0f, p0.y + 2.0f);
        const ImVec2 ip1(p1.x - 2.0f, p0.y + eff_port_h);
        if (tex != 0u) {
            dl->AddImage(gl_tex_to_imgui(tex), ip0, ip1, ImVec2(0.0f, 1.0f), ImVec2(1.0f, 0.0f));
        } else {
            dl->AddRectFilled(ip0, ip1, ui::to_col32(acc.with_alpha(0.24f)), 3.0f);
            char init[2]{meta.name[0], '\0'};
            ImFont* bf = (ui.fonts.heading != nullptr) ? ui.fonts.heading : ImGui::GetFont();
            const float bpx = std::min(eff_port_h * 0.52f, bf->FontSize * 1.25f);
            const ImVec2 isz = bf->CalcTextSizeA(bpx, FLT_MAX, 0.0f, init, nullptr);
            dl->AddText(
                bf, bpx,
                ImVec2(ip0.x + ((ip1.x - ip0.x) - isz.x) * 0.5f, ip0.y + ((ip1.y - ip0.y) - isz.y) * 0.5f),
                ui::to_col32(acc), init);
        }

        // Bottom signature accent strip + fighter short name
        dl->AddRectFilled(
            ImVec2(p0.x + 1.0f, p1.y - label_h),
            ImVec2(p1.x - 1.0f, p1.y - 1.0f),
            ui::to_col32(sel ? acc.with_alpha(0.28f) : ui::kBgPanel.with_alpha(0.95f)),
            2.0f);
        ImFont* mf = (ui.fonts.mono != nullptr) ? ui.fonts.mono : ImGui::GetFont();
        const float npx = std::min(label_h - 1.5f, std::max(9.5f, mf->FontSize * 0.78f));
        const std::string short_n = truncate_ui_label(meta.name, eff_w < 56.0f ? 6u : 9u);
        const ImVec2 tsz = mf->CalcTextSizeA(npx, FLT_MAX, 0.0f, short_n.c_str(), nullptr);
        dl->AddText(
            mf, npx,
            ImVec2(p0.x + std::max(2.0f, (eff_w - tsz.x) * 0.5f), p1.y - label_h + (label_h - tsz.y) * 0.5f),
            ui::to_col32(sel ? ui::kTextPrimary : ui::kTextSecondary),
            short_n.c_str());

        const ui::UiColor rim = sel ? acc : ((hov || focus) ? acc.with_alpha(0.75f) : ui::kBorderSubtle);
        dl->AddRect(p0, p1, ui::to_col32(rim), 4.0f, 0, sel ? 2.2f : 1.0f);
        if (focus) {
            draw_focus_highlight_rect(dl, p0, p1, 4.0f, 2.6f);
        }
        ImGui::PopID();
    }

    if (show_custom_pills && sim::kCharacterCount > sim::kBuiltInCharacterCount) {
        for (std::size_t ci = sim::kBuiltInCharacterCount; ci < sim::kCharacterCount; ++ci) {
            if (ci > sim::kBuiltInCharacterCount) {
                ImGui::SameLine(0.0f, 4.0f);
            }
            const auto cid = static_cast<sim::CharacterId>(ci);
            const std::string badge = format_custom_slot_badge(ci);
            char clbl[32]{};
            std::snprintf(clbl, sizeof(clbl), "%s##CustF%zu", badge.c_str(), ci);
            if (ui::toggle_pill(clbl, selected_cid == cid, true)) {
                selected_cid = cid;
                changed = true;
            }
        }
    }
    ImGui::PopStyleVar();
    ImGui::PopID();
    return changed;
}

bool draw_stage_thumb_card_picker(
    const char* id_scope,
    int& selected_stage,
    const LabUiState& ui,
    int columns,
    float thumb_h,
    bool show_custom_pills,
    bool default_focus_first) {
    bool changed = false;
    ImGui::PushID(id_scope);
    const int cols = std::clamp(columns, 1, 8);
    const float gap = 5.0f;
    const float avail_w = std::max(120.0f, ImGui::GetContentRegionAvail().x);
    const float card_w = std::max(84.0f, std::floor((avail_w - gap * static_cast<float>(cols - 1)) / static_cast<float>(cols)));
    const float footer_h = 28.0f;
    const float card_h = thumb_h + footer_h;

    for (int s = 0; s < 8; ++s) {
        if (s > 0 && (s % cols) != 0) {
            ImGui::SameLine(0.0f, gap);
        }
        const auto sid = static_cast<sim::StageId>(s);
        const StageProfileMeta& meta = stage_profile_meta(sid);
        const bool sel = (selected_stage == s);

        ImGui::PushID(s);
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const ImVec2 p1(p0.x + card_w, p0.y + card_h);
        if (ImGui::InvisibleButton("##STBtn", ImVec2(card_w, card_h), ImGuiButtonFlags_EnableNav)) {
            selected_stage = s;
            changed = true;
        }
        if (s == 0 && default_focus_first) {
            ImGui::SetItemDefaultFocus();
        }
        const bool hov = ImGui::IsItemHovered();
        const bool focus = ImGui::IsItemFocused();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(
            p0, p1,
            ui::to_col32(sel ? ui::rgba_hex(0x28231Au) : ((hov || focus) ? ui::kBgCardHover : ui::kBgVoid)),
            4.0f);

        const uint32_t tex = ui.stage_thumb_tex[static_cast<std::size_t>(s)];
        const ImVec2 ip0(p0.x + 2.0f, p0.y + 2.0f);
        const ImVec2 ip1(p1.x - 2.0f, p0.y + thumb_h);
        if (tex != 0u) {
            dl->AddImage(gl_tex_to_imgui(tex), ip0, ip1, ImVec2(0.0f, 1.0f), ImVec2(1.0f, 0.0f));
        } else {
            dl->AddRectFilledMultiColor(
                ip0, ip1,
                ui::to_col32(ui::rgba_hex(0x162436u)), ui::to_col32(ui::rgba_hex(0x1C3248u)),
                ui::to_col32(ui::rgba_hex(0x0D1520u)), ui::to_col32(ui::rgba_hex(0x121B28u)));
        }

        // Stage name + compact hazard badge below thumbnail
        ImFont* bf = (ui.fonts.body != nullptr) ? ui.fonts.body : ImGui::GetFont();
        ImFont* mf = (ui.fonts.mono != nullptr) ? ui.fonts.mono : ImGui::GetFont();
        const float bpx = std::max(10.0f, bf->FontSize * 0.74f);
        const float mpx = std::max(8.5f, mf->FontSize * 0.66f);
        const std::string short_name = truncate_ui_label(meta.name, card_w < 130.0f ? 14u : 20u);
        const std::string short_hz = truncate_ui_label(meta.hazard_badge, card_w < 130.0f ? 13u : 20u);
        dl->PushClipRect(ImVec2(p0.x + 3.0f, p0.y + thumb_h), ImVec2(p1.x - 3.0f, p1.y - 1.0f), true);
        dl->AddText(
            bf, bpx,
            ImVec2(p0.x + 5.0f, p0.y + thumb_h + 2.0f),
            ui::to_col32(sel ? ui::kTextPrimary : ui::kTextSecondary),
            short_name.c_str());
        dl->AddText(
            mf, mpx,
            ImVec2(p0.x + 5.0f, p0.y + thumb_h + 15.0f),
            ui::to_col32(sel ? ui::kAccentAmber : ui::kTextMuted),
            short_hz.c_str());
        dl->PopClipRect();

        const ui::UiColor rim = sel ? ui::kAccentOrange : ((hov || focus) ? ui::kAccentAmber.with_alpha(0.75f) : ui::kBorderSubtle);
        dl->AddRect(p0, p1, ui::to_col32(rim), 4.0f, 0, sel ? 2.2f : 1.0f);
        if (focus) {
            draw_focus_highlight_rect(dl, p0, p1, 4.0f, 2.6f);
        }
        if (hov) {
            ImGui::SetTooltip("%s\n%s", meta.name, meta.blurb);
        }
        ImGui::PopID();
    }

    if (show_custom_pills && sim::kStageCount > 8u) {
        for (int s = 8; s < static_cast<int>(sim::kStageCount); ++s) {
            if (s > 8) {
                ImGui::SameLine(0.0f, 4.0f);
            }
            const std::string sname = format_combo_slot_label(
                ui.content_meta.stage_names.data(),
                ui.content_meta.stage_names.size(),
                static_cast<std::size_t>(s));
            char slbl[64]{};
            std::snprintf(slbl, sizeof(slbl), "%s##CustStg%d", sname.c_str(), s);
            if (ui::toggle_pill(slbl, selected_stage == s, true)) {
                selected_stage = s;
                changed = true;
            }
        }
    }
    ImGui::PopID();
    return changed;
}

void draw_move_list_panel(
    sim::CharacterId& preview_cid,
    const ControlsConfig& cfg,
    std::size_t slot,
    bool is_gamepad,
    const LabUiState& ui,
    bool allow_cycle_fighter) {
    if (allow_cycle_fighter && !ImGui::GetIO().WantTextInput) {
        constexpr int kBuiltInCount = static_cast<int>(sim::kBuiltInCharacterCount);
        const int cur_i = (static_cast<int>(preview_cid) < kBuiltInCount) ? static_cast<int>(preview_cid) : 0;
        const int trig_d =
            (ImGui::IsKeyPressed(ImGuiKey_GamepadR2, false) ? 1 : 0) -
            (ImGui::IsKeyPressed(ImGuiKey_GamepadL2, false) ? 1 : 0);
        if (trig_d != 0) {
            preview_cid = static_cast<sim::CharacterId>((cur_i + trig_d + kBuiltInCount) % kBuiltInCount);
        }
    }

    const FighterProfileMeta& meta = fighter_profile_meta(preview_cid);
    const ui::UiColor acc{meta.accent_rgb[0], meta.accent_rgb[1], meta.accent_rgb[2], 1.0f};
    const ImGuiIO& io = ImGui::GetIO();

    // Compact Top Bar (~48px): 42x42 portrait + Fighter Name + Archetype + Device + < Fighter >
    const float top_y = ImGui::GetCursorPosY();
    draw_fighter_portrait_widget(preview_cid, 42.0f, 42.0f, ui, true);
    ImGui::SameLine(0.0f, 10.0f);
    ImGui::SetCursorPosY(top_y + 1.0f);
    ImGui::BeginGroup();
    {
        ui::ScopedFont hf(ui.fonts.heading);
        ImGui::TextColored(ui::to_imvec4(acc), "%s", meta.name);
    }
    ImGui::SameLine(0.0f, 8.0f);
    ui::badge_pill(meta.archetype, ui::kBgInput, acc, &ui.fonts, true, false);
    ImGui::SameLine(0.0f, 6.0f);
    ui::badge_pill(is_gamepad ? "GAMEPAD" : "KEYBOARD", ui::kBgInput, ui::kTextSecondary, &ui.fonts, true, false);
    {
        ImFont* mf = (ui.fonts.mono != nullptr) ? ui.fonts.mono : ImGui::GetFont();
        const float max_blurb_w = std::max(
            180.0f, ImGui::GetContentRegionAvail().x - (allow_cycle_fighter ? 228.0f : 8.0f));
        draw_compact_wrapped_text(
            meta.blurb, mf, mf->FontSize * io.FontGlobalScale * 0.78f, ui::kTextMuted, max_blurb_w);
    }
    ImGui::EndGroup();

    if (allow_cycle_fighter) {
        const float cyc_w = 170.0f;
        const float badge_w = 64.0f;
        ImGui::SameLine(std::max(ImGui::GetCursorPosX() + 8.0f, ImGui::GetWindowContentRegionMax().x - cyc_w - badge_w - 6.0f));
        ImGui::SetCursorPosY(top_y + 9.0f);
        ui::badge_pill("LT/RT", ui::kBgInput, ui::kTextMuted, &ui.fonts, true, true);
        ImGui::SameLine(0.0f, 6.0f);
        ImGui::SetCursorPosY(top_y + 9.0f);
        constexpr int kBuiltInCount = static_cast<int>(sim::kBuiltInCharacterCount);
        const int cur_i = (static_cast<int>(preview_cid) < kBuiltInCount) ? static_cast<int>(preview_cid) : 0;
        const int d = draw_cyber_stepper("MLCharCycle", meta.name, cyc_w, true);
        if (d != 0) {
            preview_cid = static_cast<sim::CharacterId>((cur_i + d + kBuiltInCount) % kBuiltInCount);
        }
    }

    ImGui::SetCursorPosY(std::max(ImGui::GetCursorPosY(), top_y + 44.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f, 0.0f));
    ImGui::Separator();
    ImGui::Dummy(ImVec2(0.0f, 4.0f));

    // Zero-Scroll 2-Column Reference Sheet (ItemSpacing.y = 0 so every gap is explicit)
    const std::vector<MoveListEntry> entries = get_fighter_move_list(preview_cid, cfg, slot, is_gamepad);
    const MoveListColumnSplit split = split_move_list_two_columns(entries);

    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(10.0f, 2.0f));
    if (ImGui::BeginTable(
            "##MoveList2Col", 2,
            ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_PadOuterX)) {
        ImGui::TableNextRow();

        // Left Column: Specials & Overdrive Ultimate
        ImGui::TableSetColumnIndex(0);
        const float left_col_w = std::max(180.0f, ImGui::GetContentRegionAvail().x);
        draw_move_section_header("SPECIALS", "UNIQUE KIT", ui::kAccentAmber, ui.fonts, left_col_w);

        const MoveListEntry* ult_entry = nullptr;
        for (const MoveListEntry& e : split.left_specials_and_ult) {
            if (e.category == MoveListCategory::Ultimate) {
                ult_entry = &e;
                continue;
            }
            draw_move_two_line_block(e, ui::kAccentAmber, ui.fonts, left_col_w, 0.80f, 2.5f);
        }

        if (ult_entry != nullptr) {
            ImGui::Dummy(ImVec2(0.0f, 6.0f));
            const ui::UiColor ult_col = ui::rgba_hex(0x22E58Bu);
            const ImVec2 box_p0 = ImGui::GetCursorScreenPos();
            ImFont* bf = (ui.fonts.body != nullptr) ? ui.fonts.body : ImGui::GetFont();
            ImFont* mf = (ui.fonts.mono != nullptr) ? ui.fonts.mono : ImGui::GetFont();
            const float hdr_px = mf->FontSize * io.FontGlobalScale * 0.82f;
            const float nm_px = bf->FontSize * io.FontGlobalScale * 0.94f;
            const float tip_px = bf->FontSize * io.FontGlobalScale * 0.80f;
            const float inner_w = std::max(120.0f, left_col_w - 18.0f);
            const ImVec2 hdr_sz = mf->CalcTextSizeA(hdr_px, FLT_MAX, 0.0f, "OVERDRIVE ULTIMATE", nullptr);
            const ImVec2 tip_sz = bf->CalcTextSizeA(tip_px, FLT_MAX, inner_w, ult_entry->tip.c_str(), nullptr);
            const float box_h = 7.0f + hdr_sz.y + 2.0f + nm_px + 2.0f + tip_sz.y + 7.0f;
            const ImVec2 box_p1(box_p0.x + left_col_w, box_p0.y + box_h);
            ImDrawList* dl = ImGui::GetWindowDrawList();
            ui::draw_chamfer_panel(
                dl, box_p0, box_p1,
                ui::rgba_hex(0x10241Cu, 0.95f),
                ult_col.with_alpha(0.75f),
                8.0f, 0.0f, 8.0f, 0.0f,
                ult_col, 3.5f);
            const float tx = box_p0.x + 11.0f;
            float ty = box_p0.y + 7.0f;
            dl->AddText(mf, hdr_px, ImVec2(tx, ty), ui::to_col32(ult_col), "OVERDRIVE ULTIMATE");
            const std::string ult_combo = "[" + ult_entry->input_combo + "]";
            const ImVec2 ucsz = mf->CalcTextSizeA(hdr_px, FLT_MAX, 0.0f, ult_combo.c_str(), nullptr);
            dl->AddText(
                mf, hdr_px,
                ImVec2(box_p1.x - ucsz.x - 8.0f, ty),
                ui::to_col32(ui::kAccentAmber), ult_combo.c_str());
            ty += hdr_sz.y + 2.0f;
            dl->AddText(bf, nm_px, ImVec2(tx, ty), ui::to_col32(ui::kTextPrimary), ult_entry->name.c_str());
            ty += nm_px + 2.0f;
            dl->AddText(bf, tip_px, ImVec2(tx, ty), ui::to_col32(ui::kTextSecondary), ult_entry->tip.c_str(), nullptr, inner_w);
            ImGui::Dummy(ImVec2(left_col_w, box_h));
        }

        // Right Column: Normals, Throws, Chargeable Strongs & Directional Aerials
        ImGui::TableSetColumnIndex(1);
        const float right_col_w = std::max(180.0f, ImGui::GetContentRegionAvail().x);
        draw_move_section_header("GROUNDED & THROWS", "~30% DRIFT FLUIDITY", ui::kTextPrimary, ui.fonts, right_col_w);
        for (const MoveListEntry& e : split.right_normals_strongs_aerials) {
            if (e.category == MoveListCategory::Normals || e.category == MoveListCategory::Throws) {
                draw_move_single_line_row(e, ui.fonts, right_col_w);
            }
        }

        ImGui::Dummy(ImVec2(0.0f, 5.0f));
        draw_move_section_header("CHARGEABLE STRONGS", "HOLD UP TO 60f -> 1.4x", ui::kAccentOrange, ui.fonts, right_col_w);
        for (const MoveListEntry& e : split.right_normals_strongs_aerials) {
            if (e.category == MoveListCategory::Strongs) {
                draw_move_single_line_row(e, ui.fonts, right_col_w);
            }
        }

        ImGui::Dummy(ImVec2(0.0f, 5.0f));
        draw_move_section_header("DIRECTIONAL AERIALS", "NAIR / FAIR / BAIR / UAIR / DAIR", ui::rgba_hex(0x36F0FFu), ui.fonts, right_col_w);
        for (const MoveListEntry& e : split.right_normals_strongs_aerials) {
            if (e.category == MoveListCategory::Aerials) {
                draw_move_two_line_block(e, ui::rgba_hex(0x36F0FFu), ui.fonts, right_col_w, 0.78f, 2.0f);
            }
        }

        ImGui::EndTable();
    }
    ImGui::PopStyleVar(2);
}

void draw_controller_hotswap_panel(
    InputDriver& input,
    LabUiState& ui,
    std::size_t focus_slot,
    SessionMode mode,
    int player_count,
    SessionController* session) {
    static bool s_prev_claiming = false;
    const bool claiming_now = input.is_claiming_controller();
    const bool claim_finished = (s_prev_claiming && !claiming_now);
    s_prev_claiming = claiming_now;
    if (claim_finished && session != nullptr && mode == SessionMode::LocalVersus) {
        sync_input_slots_to_session_cpu(input.slots(), *session);
    }

    // Connected gamepads live list
    {
        ui::section_label("CONNECTED GAMEPADS", &ui.fonts);
        std::size_t found = 0u;
        for (std::size_t gp = 0u; gp < GamepadSlotTable::kMaxSlots; ++gp) {
            if (!input.is_gamepad_slot_connected(gp)) {
                continue;
            }
            ++found;
            char badge[80]{};
            std::snprintf(badge, sizeof(badge), "GP %zu: %s", gp + 1u, input.gamepad_name(gp));
            ui::badge_pill(badge, ui::rgba_hex(0x13261Bu), ui::kStatusSuccess, &ui.fonts, true, false);
            if ((found % 2u) == 1u) {
                ImGui::SameLine(0.0f, 8.0f);
            }
        }
        if (found == 0u) {
            ImGui::TextColored(
                ui::to_imvec4(ui::kTextMuted),
                "No gamepads connected. Turn on a controller to hot-swap live with zero restart.");
        } else {
            ImGui::NewLine();
        }
    }

    ImGui::Spacing();
    if (input.is_claiming_controller()) {
        ui::status_banner("Press any button on the controller you want to use... (Esc to cancel)");
        if (ui::ghost_button("Cancel Claim (Esc)##CancelClaim", ImVec2(0.0f, 0.0f), false)) {
            input.cancel_claim_controller();
        }
        ImGui::Spacing();
    }

    const int max_slots = (mode == SessionMode::OnlineMatch) ? 1 : std::clamp(player_count, 1, static_cast<int>(sim::kMaxPlayers));
    ui::section_label("LIVE PLAYER ASSIGNMENTS", &ui.fonts);
    for (int i = 0; i < max_slots; ++i) {
        const std::size_t ps = (mode == SessionMode::OnlineMatch) ? 0u : static_cast<std::size_t>(i);
        ImGui::PushID(static_cast<int>(ps) + 1200);
        const auto acc = player_accent_color(static_cast<uint8_t>(ps % sim::kMaxPlayers));
        const ui::UiColor acc_col{acc[0], acc[1], acc[2], 1.0f};
        const bool is_focus = (ps == focus_slot);

        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(ui::to_imvec4(acc_col), "P%zu%s", ps + 1u, is_focus ? "*" : " ");
        ImGui::SameLine(46.0f);
        const int src_idx = source_slot_to_stepper_idx(input.slots()[ps]);
        const std::string src_lbl = format_input_source_label(input.slots()[ps], input);
        const int d = draw_cyber_stepper("HSSrc", src_lbl.c_str(), 196.0f, true);
        if (d != 0) {
            apply_stepper_idx_to_slot(input, ps, src_idx + d);
            if (session != nullptr && mode == SessionMode::LocalVersus) {
                sync_input_slots_to_session_cpu(input.slots(), *session);
            }
        }
        ImGui::SameLine(0.0f, 8.0f);
        char clm_lbl[48]{};
        std::snprintf(clm_lbl, sizeof(clm_lbl), "CLAIM CONTROLLER FOR P%zu##Clm%zu", ps + 1u, ps);
        if (ui::primary_button(clm_lbl, ImVec2(0.0f, 0.0f), true)) {
            input.begin_claim_controller_for_slot(ps);
        }
        ImGui::PopID();
    }
}

void draw_countdown_overlay(
    const SessionController& session,
    const LabUiState& ui) {
    if (ui.frontend.screen != FrontEndScreen::InMatch || session.is_move_preview_active()) {
        return;
    }
    const uint8_t cd = session.state().stage.countdown_frames;
    if (cd == 0u) {
        return;
    }

    const char* digit = "1";
    ui::UiColor accent = ui::kAccentOrange;
    if (cd > 120u) {
        digit = "3";
        accent = ui::kAccentAmber;
    } else if (cd > 60u) {
        digit = "2";
        accent = ui::rgba_hex(0x36F0FFu);
    }
    const float beat_pos = 1.0f - static_cast<float>((cd - 1u) % 60u) / 59.0f;  // 0 at beat start -> 1 at beat end
    const float ease_pop = (1.0f - beat_pos) * (1.0f - beat_pos);
    const float scale = 1.0f + 0.52f * ease_pop;
    const float alpha = std::clamp(0.45f + 0.55f * (1.0f - beat_pos * 0.65f), 0.0f, 1.0f);

    float pf_x = 0.0f;
    float pf_y = 0.0f;
    float disp_w = 0.0f;
    float disp_h = 0.0f;
    resolve_ui_playfield(ui, pf_x, pf_y, disp_w, disp_h);
    const ImVec2 center(pf_x + disp_w * 0.5f, pf_y + disp_h * 0.36f);

    ImDrawList* fg = ImGui::GetForegroundDrawList();
    ImFont* hf = (ui.fonts.hero != nullptr) ? ui.fonts.hero : ImGui::GetFont();
    ImFont* mf = (ui.fonts.mono != nullptr) ? ui.fonts.mono : ImGui::GetFont();

    // Subtle glowing chamfer ribbon behind countdown digit
    const float rx = 112.0f + 30.0f * ease_pop;
    const float ry = 56.0f + 10.0f * ease_pop;
    ui::draw_chamfer_panel(
        fg,
        ImVec2(center.x - rx, center.y - ry),
        ImVec2(center.x + rx, center.y + ry),
        ui::kBgVoid.with_alpha(0.76f * alpha),
        accent.with_alpha(0.92f * alpha),
        14.0f, 0.0f, 14.0f, 0.0f,
        accent.with_alpha(alpha), 4.0f);

    const float dpx = std::max(54.0f, hf->FontSize * 1.48f * scale);
    const ImVec2 dsz = hf->CalcTextSizeA(dpx, FLT_MAX, 0.0f, digit, nullptr);
    const ImVec2 dpos(center.x - dsz.x * 0.5f, center.y - dsz.y * 0.56f);
    fg->AddText(hf, dpx, ImVec2(dpos.x + 3.0f, dpos.y + 4.0f), ui::to_col32(ui::kBgVoid.with_alpha(0.9f * alpha)), digit);
    fg->AddText(hf, dpx, dpos, ui::to_col32(accent.with_alpha(alpha)), digit);

    const char* sub = "GET READY";
    const float spx = mf->FontSize * 1.0f;
    const ImVec2 ssz = mf->CalcTextSizeA(spx, FLT_MAX, 0.0f, sub, nullptr);
    fg->AddText(
        mf, spx,
        ImVec2(center.x - ssz.x * 0.5f, center.y + ry - ssz.y - 10.0f),
        ui::to_col32(ui::kTextPrimary.with_alpha(0.92f * alpha)), sub);
}

void enter_local_setup_screen(
    SessionController& session,
    InputDriver& input,
    LabUiState& ui) {
    exit_move_preview(session, ui);
    reset_potg_for_new_match(ui);
    ui.local_player_count = std::clamp(
        std::max(ui.local_player_count, static_cast<int>(input.connected_gamepad_count())),
        2, 6);
    input.configure_defaults_for_local(static_cast<uint8_t>(ui.local_player_count), true);
    auto& slots = input.slots();
    for (std::size_t g = 0u; g < GamepadSlotTable::kMaxSlots; ++g) {
        if (!input.is_gamepad_slot_connected(g) || input.find_player_slot_for_gamepad(static_cast<int>(g)) >= 0) {
            continue;
        }
        for (int p = 0; p < ui.local_player_count; ++p) {
            const std::size_t ps = static_cast<std::size_t>(p);
            if (slots[ps].kind == InputSourceKind::None || slots[ps].kind == InputSourceKind::Dummy) {
                input.assign_slot_gamepad(ps, static_cast<int>(g));
                break;
            }
        }
    }
    ui.frontend.local_player_ready.fill(false);
    ui.show_setup_move_list = false;
    input.reset_couch_lobby_latches();
    while (input.consume_newly_connected_gp_slot() >= 0) {}

    session.set_paused(false);
    session.set_hazards_enabled(ui.local_hazards_enabled);
    session.set_items_mode(ui.local_items_mode);
    session.set_ultimates_enabled(ui.local_ultimates_enabled);
    session.reset_match(
        SessionMode::LocalVersus,
        static_cast<uint8_t>(ui.local_player_count),
        static_cast<uint8_t>(ui.local_stocks),
        0xED6ECA5Eu,
        0u);
    sync_input_slots_to_session_cpu(input.slots(), session);
    sync_local_presentation_colors(session, ui);

    ui.frontend.pause_menu_open = false;
    ui.frontend.local_sim_paused = false;
    ui.show_lab_drawer = false;
    ui.frontend.screen = FrontEndScreen::LocalSetup;
}

bool draw_frontend_and_pause_overlays(
    SessionController& session,
    InputDriver& input,
    FeelAudio& audio,
    LabUiState& ui,
    uint64_t now_ms) {
    switch (ui.frontend.screen) {
        case FrontEndScreen::Title:
            draw_title_screen(session, input, ui);
            return false;
        case FrontEndScreen::LocalSetup:
            draw_local_setup_screen(session, input, ui);
            return false;
        case FrontEndScreen::Settings:
            return draw_settings_screen(session, input, audio, ui);
        case FrontEndScreen::Online:
            return false;
        case FrontEndScreen::InMatch: {
            bool vsync_changed = false;
            vsync_changed |= draw_pause_overlay(session, input, audio, ui, now_ms);
            vsync_changed |= draw_online_match_overlay(session, input, audio, ui, now_ms);
            return vsync_changed;
        }
    }
    return false;
}

void draw_callout_splash_overlay(const LabUiState& ui) {
    if (ui.frontend.screen != FrontEndScreen::InMatch || ui.frontend.pause_menu_open) {
        return;
    }
    const CalloutSplashSample sample = ui.callout_splash.sample();
    if (!sample.active) {
        return;
    }
    float pf_x = 0.0f;
    float pf_y = 0.0f;
    float disp_w = 0.0f;
    float disp_h = 0.0f;
    resolve_ui_playfield(ui, pf_x, pf_y, disp_w, disp_h);
    const ImVec2 center(pf_x + disp_w * 0.5f, pf_y + disp_h * 0.34f);
    ui::draw_callout_ribbon(ImGui::GetForegroundDrawList(), center, sample, ui.fonts);
}

void draw_offscreen_indicators_overlay(
    const SessionController& session,
    const ArenaCamera& camera,
    const LabUiState& ui) {
    const bool results_visible =
        session.match_result().match_over &&
        (session.mode() == SessionMode::OnlineMatch || !session.match_result().dismissed);
#if EDGECASE_ENABLE_STUDIO
    const bool anim_active = ui.anim_editor.active;
    const bool music_active = ui.music_editor.active;
#else
    const bool anim_active = false;
    const bool music_active = false;
#endif
    if (!should_draw_offscreen_indicators(
            ui.frontend.screen,
            ui.frontend.pause_menu_open,
            session.is_move_preview_active(),
            ui.online.modal_open,
            results_visible,
            anim_active,
            music_active,
            ui.potg_player.is_active())) {
        return;
    }

    const ImGuiIO& io = ImGui::GetIO();
    float pf_x = 0.0f;
    float pf_y = 0.0f;
    float disp_w = 0.0f;
    float disp_h = 0.0f;
    resolve_ui_playfield(ui, pf_x, pf_y, disp_w, disp_h);
    if (disp_w <= 1.0f || disp_h <= 1.0f) {
        return;
    }

    const float right_safe_margin = ui.show_lab_drawer ? (376.0f + 48.0f) : 38.0f;
    constexpr float kBottomSafeMargin = 140.0f;
    constexpr float kEdgeMargin = 38.0f;
    constexpr float kBadgeRadius = 22.0f;

    ImDrawList* fg = ImGui::GetForegroundDrawList();
    ImFont* bold_f = (ui.fonts.heading != nullptr) ? ui.fonts.heading : ImGui::GetFont();
    ImFont* mono_f = (ui.fonts.mono != nullptr) ? ui.fonts.mono : ImGui::GetFont();
    const float tag_px = std::max(11.0f, bold_f->FontSize * 0.72f * io.FontGlobalScale);
    const float dmg_px = std::max(10.0f, mono_f->FontSize * 0.80f * io.FontGlobalScale);

    const sim::GameState& st = session.state();
    const std::size_t count = std::min<std::size_t>(session.player_count(), sim::kMaxPlayers);
    const float pulse = 0.5f + 0.5f * std::sin(ui.ui_anim_time * 12.0f);

    for (std::size_t i = 0u; i < count; ++i) {
        const sim::FighterState& f = st.fighters[i];
        if (f.active == 0u ||
            f.action_state == sim::ActionState::Inactive ||
            f.action_state == sim::ActionState::Respawn ||
            f.action_state == sim::ActionState::Swallowed) {
            continue;
        }

        const Vec3f chest{
            static_cast<float>(f.pos.x.raw) / 65536.0f,
            static_cast<float>(f.pos.y.raw) / 65536.0f + 0.95f,
            0.0f,
        };
        float sx = 0.0f;
        float sy = 0.0f;
        const bool in_front = camera.world_to_screen(
            chest, static_cast<int>(disp_w), static_cast<int>(disp_h), sx, sy);
        const float dmg_pct = static_cast<float>(f.damage.raw) / 65536.0f;
        const uint8_t color_slot = ui.highlights.player_color_slots[i];

        const OffscreenIndicator ind = compute_offscreen_indicator(
            static_cast<uint8_t>(i),
            color_slot,
            sx,
            sy,
            in_front,
            dmg_pct,
            disp_w,
            disp_h,
            kEdgeMargin,
            kBottomSafeMargin,
            right_safe_margin);
        if (!ind.visible) {
            continue;
        }

        const auto acc = player_accent_color(ind.color_slot);
        const ui::UiColor p_col{acc[0], acc[1], acc[2], 1.0f};
        ui::UiColor rim_col = p_col;
        if (ind.urgent) {
            const ui::UiColor warn = (ind.damage_pct >= 100.0f) ? ui::kStatusDanger : ui::kAccentAmber;
            rim_col = ui::UiColor{
                p_col.r + (warn.r - p_col.r) * (0.35f + 0.55f * pulse),
                p_col.g + (warn.g - p_col.g) * (0.35f + 0.55f * pulse),
                p_col.b + (warn.b - p_col.b) * (0.35f + 0.55f * pulse),
                1.0f,
            };
        }

        const ImVec2 center(pf_x + ind.screen_x, pf_y + ind.screen_y);
        const float perp_x = -ind.dir_y;
        const float perp_y = ind.dir_x;

        // Soft outer glow halo + obsidian circular badge + glowing rim
        fg->AddCircleFilled(
            center,
            kBadgeRadius + (ind.urgent ? (4.5f + 2.5f * pulse) : 3.5f),
            ui::to_col32(rim_col.with_alpha(ind.urgent ? (0.28f + 0.16f * pulse) : 0.22f)),
            28);
        fg->AddCircleFilled(center, kBadgeRadius, ui::to_col32(ui::kBgVoid.with_alpha(0.92f)), 28);
        fg->AddCircle(center, kBadgeRadius, ui::to_col32(rim_col), 28, ind.urgent ? 3.0f : 2.4f);

        // Outward directional chevron triangle pointing toward off-screen fighter
        const ImVec2 tip(
            center.x + ind.dir_x * (kBadgeRadius + 12.0f),
            center.y + ind.dir_y * (kBadgeRadius + 12.0f));
        const ImVec2 wing_a(
            center.x + ind.dir_x * (kBadgeRadius + 2.0f) + perp_x * 8.5f,
            center.y + ind.dir_y * (kBadgeRadius + 2.0f) + perp_y * 8.5f);
        const ImVec2 wing_b(
            center.x + ind.dir_x * (kBadgeRadius + 2.0f) - perp_x * 8.5f,
            center.y + ind.dir_y * (kBadgeRadius + 2.0f) - perp_y * 8.5f);
        fg->AddTriangleFilled(tip, wing_a, wing_b, ui::to_col32(rim_col));
        fg->AddTriangle(tip, wing_a, wing_b, ui::to_col32(ui::kBgVoid.with_alpha(0.85f)), 1.2f);

        // Centered P<n> tag + <dmg>% readout
        char p_lbl[8]{};
        std::snprintf(p_lbl, sizeof(p_lbl), "P%u", static_cast<unsigned>(ind.player_slot + 1u));
        char d_lbl[16]{};
        std::snprintf(d_lbl, sizeof(d_lbl), "%d%%", static_cast<int>(std::round(ind.damage_pct)));

        const ImVec2 psz = bold_f->CalcTextSizeA(tag_px, FLT_MAX, 0.0f, p_lbl, nullptr);
        const ImVec2 dsz = mono_f->CalcTextSizeA(dmg_px, FLT_MAX, 0.0f, d_lbl, nullptr);
        fg->AddText(
            bold_f, tag_px,
            ImVec2(center.x - psz.x * 0.5f, center.y - psz.y * 0.92f),
            ui::to_col32(p_col), p_lbl);
        const ui::UiColor dmg_col =
            (ind.damage_pct >= 100.0f) ? ui::kStatusDanger
                                       : ((ind.damage_pct >= 60.0f) ? ui::kAccentAmber : ui::kTextPrimary);
        fg->AddText(
            mono_f, dmg_px,
            ImVec2(center.x - dsz.x * 0.5f, center.y + 1.5f),
            ui::to_col32(dmg_col), d_lbl);
    }
}

void reset_potg_for_new_match(LabUiState& ui) noexcept {
    reset_potg_lifecycle_state(
        ui.potg_recorder,
        ui.potg_player,
        ui.potg_auto_played_for_match,
        ui.potg_replay_requested,
        ui.potg_last_online_frame,
        ui.potg_has_prev_online_state);
}

void draw_potg_overlay(
    const SessionController& session,
    LabUiState& ui) {
    if (!ui.potg_player.is_active()) {
        return;
    }

    const ImGuiIO& io = ImGui::GetIO();
    float pf_x = 0.0f;
    float pf_y = 0.0f;
    float disp_w = 0.0f;
    float disp_h = 0.0f;
    resolve_ui_playfield(ui, pf_x, pf_y, disp_w, disp_h);
    if (disp_w <= 1.0f || disp_h <= 1.0f) {
        return;
    }

    const PotgHighlightMeta& meta = ui.potg_player.meta();
    const uint8_t star_slot = std::min<uint8_t>(meta.star_slot, static_cast<uint8_t>(sim::kMaxPlayers - 1u));
    const sim::CharacterId star_char = meta.star_char;
    const uint8_t cslot = static_cast<uint8_t>(ui.highlights.player_color_slots[star_slot] % sim::kMaxPlayers);
    const auto acc_rgb = player_accent_color(cslot);
    const ui::UiColor acc_col{acc_rgb[0], acc_rgb[1], acc_rgb[2], 1.0f};
    const FighterProfileMeta& fm = fighter_profile_meta(star_char);

    std::string star_name{};
    if (ui.online.presentation.use_player_names &&
        !ui.online.presentation.player_names[star_slot].empty()) {
        star_name = ui.online.presentation.player_names[star_slot];
    } else if (session.mode() == SessionMode::LocalVersus && session.cpu_level(star_slot) > 0u) {
        star_name = format_local_slot_label(star_slot, session.cpu_level(star_slot), false);
    } else {
        star_name = "PLAYER " + std::to_string(static_cast<unsigned>(star_slot + 1u));
    }

    std::string stats_line{};
    auto append_stat = [&](const char* part) {
        if (!stats_line.empty()) {
            stats_line += "  //  ";
        }
        stats_line += part;
    };
    if (meta.ko_count > 1u) {
        char ko_buf[24]{};
        std::snprintf(ko_buf, sizeof(ko_buf), "%u KOs", static_cast<unsigned>(meta.ko_count));
        append_stat(ko_buf);
    } else if (meta.ko_count == 1u) {
        append_stat("1 KO");
    }
    if (meta.used_ultimate != 0u) {
        append_stat("OVERDRIVE");
    }
    if (meta.had_reversal != 0u) {
        append_stat("REVERSAL");
    }
    if (meta.offstage_ko != 0u) {
        append_stat("OFFSTAGE");
    } else if (meta.final_stock_ko != 0u) {
        append_stat("MATCH CLINCHER");
    } else if (meta.clutch_ko != 0u) {
        append_stat("CLUTCH");
    }

    const PotgPhase phase = ui.potg_player.phase();
    if (phase == PotgPhase::IntroCard) {
        const float p = ui.potg_player.intro_progress();
        const float enter_t = std::clamp(p / 0.24f, 0.0f, 1.0f);
        const float inv = 1.0f - enter_t;
        const float ease_out = 1.0f - inv * inv * inv;
        const float exit_t = (p > 0.86f) ? std::clamp((p - 0.86f) / 0.14f, 0.0f, 1.0f) : 0.0f;
        const float slide_x = (1.0f - ease_out) * -96.0f + (exit_t * exit_t) * 72.0f;
        const float card_alpha = std::clamp(enter_t * 1.4f, 0.0f, 1.0f) * (1.0f - exit_t * 0.55f);

        ImDrawList* bg = ImGui::GetBackgroundDrawList();
        bg->AddRectFilled(
            ImVec2(pf_x, pf_y), ImVec2(pf_x + disp_w, pf_y + disp_h),
            ui::to_col32(ui::kBgVoid.with_alpha(0.68f * card_alpha)));

        // Angled broadcast energy bands framing the center card
        const float mid_y = pf_y + disp_h * 0.5f;
        const float band_h = 128.0f + 18.0f * ease_out;
        bg->AddQuadFilled(
            ImVec2(pf_x, mid_y - band_h * 0.65f + 22.0f),
            ImVec2(pf_x + disp_w, mid_y - band_h * 0.65f - 22.0f),
            ImVec2(pf_x + disp_w, mid_y + band_h * 0.65f - 22.0f),
            ImVec2(pf_x, mid_y + band_h * 0.65f + 22.0f),
            ui::to_col32(acc_col.with_alpha(0.11f * card_alpha)));
        bg->AddLine(
            ImVec2(pf_x, mid_y - band_h * 0.65f + 22.0f),
            ImVec2(pf_x + disp_w, mid_y - band_h * 0.65f - 22.0f),
            ui::to_col32(ui::kAccentAmber.with_alpha(0.45f * card_alpha)), 2.0f);
        bg->AddLine(
            ImVec2(pf_x, mid_y + band_h * 0.65f + 22.0f),
            ImVec2(pf_x + disp_w, mid_y + band_h * 0.65f - 22.0f),
            ui::to_col32(acc_col.with_alpha(0.45f * card_alpha)), 2.0f);

        const float card_w = std::min(760.0f, std::max(540.0f, disp_w - 64.0f));
        const float card_h = 248.0f;
        ImGui::SetNextWindowPos(
            ImVec2(pf_x + disp_w * 0.5f + slide_x, mid_y),
            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(ImVec2(card_w, card_h), ImGuiCond_Always);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(22.0f, 22.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, std::max(0.05f, card_alpha));
        const ImGuiWindowFlags flags =
            ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
            ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoNavFocus | ImGuiWindowFlags_NoScrollbar |
            ImGuiWindowFlags_NoScrollWithMouse;
        if (ImGui::Begin("##EdgecasePotgIntroCard", nullptr, flags)) {
            const ImVec2 wpos = ImGui::GetWindowPos();
            const ImVec2 wsz = ImGui::GetWindowSize();
            ui::draw_chamfer_panel(
                ImGui::GetWindowDrawList(),
                wpos, ImVec2(wpos.x + wsz.x, wpos.y + wsz.y),
                ui::kBgPanel.with_alpha(0.95f),
                acc_col.with_alpha(0.88f),
                20.0f, 0.0f, 20.0f, 0.0f,
                acc_col, 5.0f,
                ui::kAccentAmber, 3.0f);

            draw_fighter_portrait_widget(star_char, 200.0f, 200.0f, ui, true);

            ImGui::SameLine(0.0f, 24.0f);
            ImGui::BeginGroup();
            ui::badge_pill("PLAY OF THE GAME", ui::kAccentAmber, ui::kBgVoid, &ui.fonts);
            ImGui::Dummy(ImVec2(0.0f, 8.0f));

            {
                const std::string disp_star = truncate_ui_label(star_name, 16u);
                ui::ScopedFont hf(ui.fonts.hero != nullptr ? ui.fonts.hero : ui.fonts.title);
                ImGui::TextColored(ui::to_imvec4(acc_col), "%s", disp_star.c_str());
            }

            {
                const ui::UiColor fm_col{fm.accent_rgb[0], fm.accent_rgb[1], fm.accent_rgb[2], 1.0f};
                ui::ScopedFont hd(ui.fonts.heading);
                ImGui::TextColored(ui::to_imvec4(ui::kTextPrimary), "%s", fm.name);
                ImGui::SameLine(0.0f, 10.0f);
                ui::badge_pill(fm.archetype, ui::kBgInput, fm_col, &ui.fonts, true, false);
            }

            ImGui::Dummy(ImVec2(0.0f, 10.0f));
            const char* headline_txt = (meta.headline_cstr()[0] != '\0') ? meta.headline_cstr() : "HIGHLIGHT PLAY";
            ui::badge_pill(headline_txt, ui::kAccentOrange, ui::kBgVoid, &ui.fonts, false, false);

            if (!stats_line.empty()) {
                ImGui::Dummy(ImVec2(0.0f, 8.0f));
                ui::ScopedFont mf(ui.fonts.mono);
                ImGui::TextColored(ui::to_imvec4(ui::kTextSecondary), "%s", stats_line.c_str());
            }
            ImGui::EndGroup();

            constexpr float kSkipW = 148.0f;
            constexpr float kSkipH = 30.0f;
            ImGui::SetCursorPos(ImVec2(wsz.x - 22.0f - kSkipW, wsz.y - 20.0f - kSkipH));
            if (ui::ghost_button("SKIP [A / Start]##PotgIntroSkip", ImVec2(kSkipW, kSkipH), true)) {
                ui.potg_player.skip();
            }
        }
        ImGui::End();
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor(2);
        return;
    }

    // PotgPhase::Replaying — sleek cinema letterbox bars + chyron + slow-mo badge + clickable skip pill
    constexpr float kBarH = 34.0f;
    ImDrawList* fg = ImGui::GetForegroundDrawList();
    const ImVec2 top0(pf_x, pf_y);
    const ImVec2 top1(pf_x + disp_w, pf_y + kBarH);
    const ImVec2 bot0(pf_x, pf_y + disp_h - kBarH);
    const ImVec2 bot1(pf_x + disp_w, pf_y + disp_h);

    fg->AddRectFilled(top0, top1, ui::to_col32(ui::kBgVoid.with_alpha(0.92f)));
    fg->AddLine(ImVec2(top0.x, top1.y), ImVec2(top1.x, top1.y), ui::to_col32(acc_col.with_alpha(0.75f)), 2.0f);
    fg->AddRectFilled(bot0, bot1, ui::to_col32(ui::kBgVoid.with_alpha(0.92f)));
    fg->AddLine(ImVec2(bot0.x, bot0.y), ImVec2(bot1.x, bot0.y), ui::to_col32(ui::kAccentAmber.with_alpha(0.60f)), 2.0f);

    ImFont* mf = (ui.fonts.mono != nullptr) ? ui.fonts.mono : ImGui::GetFont();
    ImFont* bf = (ui.fonts.heading != nullptr) ? ui.fonts.heading : ImGui::GetFont();
    const float chyron_px = std::max(12.0f, bf->FontSize * 0.78f * io.FontGlobalScale);
    const float badge_px = std::max(10.5f, mf->FontSize * 0.88f * io.FontGlobalScale);

    // Top-left chyron + gold headline badge
    char chyron[128]{};
    std::snprintf(
        chyron, sizeof(chyron),
        "PLAY OF THE GAME  //  %s (%s)",
        truncate_ui_label(star_name, 18u).c_str(),
        fm.name);
    const ImVec2 csz = bf->CalcTextSizeA(chyron_px, FLT_MAX, 0.0f, chyron, nullptr);
    const float cx = pf_x + 16.0f;
    const float cy = pf_y + (kBarH - csz.y) * 0.5f;
    fg->AddText(bf, chyron_px, ImVec2(cx, cy), ui::to_col32(ui::kTextPrimary), chyron);

    const char* headline_txt = (meta.headline_cstr()[0] != '\0') ? meta.headline_cstr() : "HIGHLIGHT PLAY";
    const ImVec2 hsz = mf->CalcTextSizeA(badge_px, FLT_MAX, 0.0f, headline_txt, nullptr);
    const float hp_x0 = cx + csz.x + 12.0f;
    const float hp_y0 = pf_y + (kBarH - (hsz.y + 6.0f)) * 0.5f;
    const ImVec2 hp0(hp_x0, hp_y0);
    const ImVec2 hp1(hp_x0 + hsz.x + 14.0f, hp_y0 + hsz.y + 6.0f);
    fg->AddRectFilled(hp0, hp1, ui::to_col32(ui::kAccentAmber), 3.0f);
    fg->AddText(mf, badge_px, ImVec2(hp0.x + 7.0f, hp0.y + 3.0f), ui::to_col32(ui::kBgVoid), headline_txt);

    // Top-right pulsing amber "0.35x SLOW-MO" badge
    if (ui.potg_player.is_in_slow_mo()) {
        const float pulse = 0.65f + 0.35f * std::sin(ui.ui_anim_time * 12.0f);
        const char* sm_txt = "0.35x SLOW-MO";
        const ImVec2 sm_sz = mf->CalcTextSizeA(badge_px, FLT_MAX, 0.0f, sm_txt, nullptr);
        const float sw = sm_sz.x + 16.0f;
        const float sh = sm_sz.y + 6.0f;
        const ImVec2 s0(pf_x + disp_w - 16.0f - sw, pf_y + (kBarH - sh) * 0.5f);
        const ImVec2 s1(s0.x + sw, s0.y + sh);
        fg->AddRectFilled(s0, s1, ui::to_col32(ui::kAccentAmber.with_alpha(0.22f + 0.14f * pulse)), 3.0f);
        fg->AddRect(s0, s1, ui::to_col32(ui::kAccentAmber.with_alpha(0.75f + 0.25f * pulse)), 3.0f, 0, 1.5f);
        fg->AddText(mf, badge_px, ImVec2(s0.x + 8.0f, s0.y + 3.0f), ui::to_col32(ui::kAccentAmber), sm_txt);
    }

    // Bottom-left subtle replay indicator
    {
        const char* replay_lbl = stats_line.empty() ? "HIGHLIGHT REPLAY" : stats_line.c_str();
        const ImVec2 rsz = mf->CalcTextSizeA(badge_px, FLT_MAX, 0.0f, replay_lbl, nullptr);
        fg->AddText(
            mf, badge_px,
            ImVec2(pf_x + 16.0f, bot0.y + (kBarH - rsz.y) * 0.5f),
            ui::to_col32(ui::kTextMuted), replay_lbl);
    }

    // Bottom-right clickable SKIP [A / Start] pill (hit-test window + crisp foreground visual)
    constexpr float kSkipW = 148.0f;
    constexpr float kSkipH = 24.0f;
    const ImVec2 sk0(pf_x + disp_w - 16.0f - kSkipW, bot0.y + (kBarH - kSkipH) * 0.5f);
    const ImVec2 sk1(sk0.x + kSkipW, sk0.y + kSkipH);
    bool sk_hovered = false;
    ImGui::SetNextWindowPos(sk0, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(kSkipW, kSkipH), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    const ImGuiWindowFlags sk_flags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoNavFocus | ImGuiWindowFlags_NoBackground |
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
    if (ImGui::Begin("##EdgecasePotgSkipOverlay", nullptr, sk_flags)) {
        if (ImGui::InvisibleButton("##PotgSkipBtn", ImVec2(kSkipW, kSkipH))) {
            ui.potg_player.skip();
        }
        sk_hovered = ImGui::IsItemHovered();
    }
    ImGui::End();
    ImGui::PopStyleVar();

    const char* sk_txt = "SKIP [A / Start]";
    const ImVec2 sk_sz = mf->CalcTextSizeA(badge_px, FLT_MAX, 0.0f, sk_txt, nullptr);
    fg->AddRectFilled(
        sk0, sk1,
        ui::to_col32(sk_hovered ? ui::kBgCardHover : ui::kBgInput.with_alpha(0.92f)), 3.0f);
    fg->AddRect(
        sk0, sk1,
        ui::to_col32(sk_hovered ? ui::kAccentAmber : ui::kBorderStrong), 3.0f, 0, 1.2f);
    fg->AddText(
        mf, badge_px,
        ImVec2(sk0.x + (kSkipW - sk_sz.x) * 0.5f, sk0.y + (kSkipH - sk_sz.y) * 0.5f),
        ui::to_col32(sk_hovered ? ui::kAccentAmber : ui::kTextPrimary), sk_txt);
}

}  // namespace edgecase::app

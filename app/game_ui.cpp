#include "app/game_ui.hpp"

#include "app/crash_log.hpp"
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

[[nodiscard]] const char* stage_name_safe(const ContentMetadata& meta, int idx) noexcept {
    const std::size_t clamped = static_cast<std::size_t>(
        std::clamp(idx, 0, static_cast<int>(sim::kStageCount) - 1));
    return meta.stage_names[clamped].c_str();
}

[[nodiscard]] const char* character_name_safe(const ContentMetadata& meta, int idx) noexcept {
    const std::size_t clamped = static_cast<std::size_t>(
        std::clamp(idx, 0, static_cast<int>(sim::kCharacterCount) - 1));
    return meta.character_names[clamped].c_str();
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

    const float col_w = std::min(430.0f, std::max(320.0f, disp_w - 64.0f));
#if EDGECASE_ENABLE_STUDIO
    constexpr float kMenuBlockH = 526.0f;
#else
    constexpr float kMenuBlockH = 466.0f;
#endif
    const float col_x = pf_x + std::min(58.0f, std::max(20.0f, disp_w * 0.045f));
    const float col_y = pf_y + std::max(26.0f, (disp_h - kMenuBlockH) * 0.5f);

    ImGui::SetNextWindowPos(ImVec2(col_x, col_y), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(col_w, std::min(pf_y + disp_h - col_y - 16.0f, kMenuBlockH + 24.0f)), ImGuiCond_Always);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    const ImGuiWindowFlags tflags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings;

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

        const float btn_w = col_w - 16.0f;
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

        ImGui::Dummy(ImVec2(0.0f, 8.0f));
        if (ui::cyber_button(
                "LOCAL VERSUS##TitleLocal",
                ImVec2(btn_w, 54.0f),
                ui::CyberButtonStyle::Secondary,
                &ui.fonts,
                "2-6 PLAYERS COUCH OR KEYBOARD")) {
            exit_move_preview(session, ui);
            ui.local_player_count = std::clamp(ui.local_player_count, 2, 6);
            session.set_paused(false);
            session.set_hazards_enabled(ui.local_hazards_enabled);
            session.set_items_mode(ui.local_items_mode);
            session.reset_match(
                SessionMode::LocalVersus,
                static_cast<uint8_t>(ui.local_player_count),
                static_cast<uint8_t>(ui.local_stocks));
            input.configure_defaults_for_local(static_cast<uint8_t>(ui.local_player_count), true);
            sync_input_slots_to_session_cpu(input.slots(), session);
            sync_local_presentation_colors(session, ui);
            ui.frontend.pause_menu_open = false;
            ui.show_lab_drawer = false;
            ui.frontend.screen = FrontEndScreen::LocalSetup;
        }

        ImGui::Dummy(ImVec2(0.0f, 8.0f));
        if (ui::cyber_button(
                "TRAINING LAB##TitleLab",
                ImVec2(btn_w, 54.0f),
                ui::CyberButtonStyle::Secondary,
                &ui.fonts,
                "PRACTICE MOVES, HITBOXES & COMBOS VS DUMMY")) {
            exit_move_preview(session, ui);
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
    }
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);
}

void draw_local_setup_screen(
    SessionController& session,
    InputDriver& input,
    LabUiState& ui) {
    const ImGuiIO& io = ImGui::GetIO();
    const float disp_w = io.DisplaySize.x;
    const float disp_h = io.DisplaySize.y;
    const UiPlayfieldRect pf = resolve_playfield_rect(ui.ui_viewport, disp_w, disp_h);

    // Semi-transparent scrim so players can watch the live 3D stage & fighters update behind the board
    ImGui::GetBackgroundDrawList()->AddRectFilled(
        ImVec2(0.0f, 0.0f), ImVec2(disp_w, disp_h),
        ui::to_col32(ui::kBgVoid.with_alpha(0.54f)));

    const float win_w = std::min(1080.0f, std::max(680.0f, pf.w - 36.0f));
    const float win_h = std::min(684.0f, std::max(470.0f, pf.h - 32.0f));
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

        const float back_w = 132.0f;
        ImGui::SameLine(std::max(360.0f, ImGui::GetWindowContentRegionMax().x - back_w));
        ImGui::SetCursorPosY(hdr_y);
        if (ui::cyber_button("BACK##LocBack", ImVec2(back_w, 34.0f), ui::CyberButtonStyle::Secondary, &ui.fonts)) {
            ui.frontend.screen = FrontEndScreen::Title;
        }

        ImGui::Spacing();

        // Match Rules Strip (Uniform 4x3 Stage Grid + Players + Stocks + Stage Hazards + Items)
        if (ui::begin_cyber_panel("##LocalRulesPanel", "STAGE & MATCH RULES", ImVec2(0.0f, 0.0f), &ui.fonts, 10.0f)) {
            // Stage chips (4x3 uniform-width grid; clicking switches live 3D arena immediately!)
            const int cur_stage = static_cast<int>(session.active_stage());
            const float stg_gap = 6.0f;
            const float stg_w = std::max(100.0f, std::floor((ImGui::GetContentRegionAvail().x - stg_gap * 3.0f) / 4.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.0f, 3.0f));
            for (int s = 0; s < static_cast<int>(sim::kStageCount); ++s) {
                if (s > 0 && (s % 4) != 0) {
                    ImGui::SameLine(0.0f, stg_gap);
                }
                const std::string sname = format_combo_slot_label(
                    ui.content_meta.stage_names.data(),
                    ui.content_meta.stage_names.size(),
                    static_cast<std::size_t>(s));
                char slbl[96]{};
                std::snprintf(slbl, sizeof(slbl), "%s##LocStg%d", sname.c_str(), s);
                bool stg_clicked = false;
                if (s == cur_stage) {
                    stg_clicked = ui::primary_button(slbl, ImVec2(stg_w, 24.0f), false);
                } else {
                    ImGui::PushStyleColor(ImGuiCol_Button, ui::to_imvec4(ui::kBgInput));
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ui::to_imvec4(ui::kBgCardHover));
                    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ui::to_imvec4(ui::rgba_hex(0x2E3440u)));
                    ImGui::PushStyleColor(ImGuiCol_Text, ui::to_imvec4(ui::kTextSecondary));
                    ImGui::PushStyleColor(ImGuiCol_Border, ui::to_imvec4(ui::kBorderSubtle));
                    stg_clicked = ImGui::Button(slbl, ImVec2(stg_w, 24.0f));
                    ImGui::PopStyleColor(5);
                }
                if (stg_clicked) {
                    session.set_stage(static_cast<sim::StageId>(s));
                    session.set_hazards_enabled(ui.local_hazards_enabled);
                    session.set_items_mode(ui.local_items_mode);
                    session.reset_match(
                        SessionMode::LocalVersus,
                        static_cast<uint8_t>(ui.local_player_count),
                        static_cast<uint8_t>(ui.local_stocks));
                    sync_local_presentation_colors(session, ui);
#if EDGECASE_ENABLE_STUDIO
                    ui.studio_stage_slot = s;
#endif
                }
            }

            ImGui::Spacing();
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(ui::to_imvec4(ui::kTextSecondary), "PLAYERS:");
            for (int pc = 2; pc <= 6; ++pc) {
                ImGui::SameLine(0.0f, 5.0f);
                char plbl[24]{};
                std::snprintf(plbl, sizeof(plbl), "%dP##LocPC%d", pc, pc);
                if (ui::toggle_pill(plbl, ui.local_player_count == pc, false)) {
                    ui.local_player_count = pc;
                    session.set_hazards_enabled(ui.local_hazards_enabled);
                    session.set_items_mode(ui.local_items_mode);
                    session.reset_match(
                        SessionMode::LocalVersus,
                        static_cast<uint8_t>(ui.local_player_count),
                        static_cast<uint8_t>(ui.local_stocks));
                    input.configure_defaults_for_local(static_cast<uint8_t>(ui.local_player_count), true);
                    sync_input_slots_to_session_cpu(input.slots(), session);
                    sync_local_presentation_colors(session, ui);
                }
            }

            ImGui::SameLine(0.0f, 18.0f);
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
                    session.reset_match(
                        SessionMode::LocalVersus,
                        static_cast<uint8_t>(ui.local_player_count),
                        static_cast<uint8_t>(ui.local_stocks));
                    sync_local_presentation_colors(session, ui);
                }
            }

            ImGui::Spacing();
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(ui::to_imvec4(ui::kTextSecondary), "STAGE HAZARDS:");
            ImGui::SameLine(0.0f, 6.0f);
            if (ui::toggle_pill("ON##LocHzOn", ui.local_hazards_enabled, false)) {
                ui.local_hazards_enabled = true;
                session.set_hazards_enabled(true);
            }
            ImGui::SameLine(0.0f, 5.0f);
            if (ui::toggle_pill("OFF##LocHzOff", !ui.local_hazards_enabled, false)) {
                ui.local_hazards_enabled = false;
                session.set_hazards_enabled(false);
            }
            const bool active_stg_has_hz =
                sim::stage_has_hazards(session.rules().stage(session.active_stage()));
            if (!active_stg_has_hz) {
                ImGui::SameLine(0.0f, 8.0f);
                ImGui::AlignTextToFramePadding();
                ui::ScopedFont mf(ui.fonts.mono);
                ImGui::TextColored(ui::to_imvec4(ui::kTextMuted), "(PURE STAGE)");
            }

            ImGui::SameLine(0.0f, 18.0f);
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(ui::to_imvec4(ui::kTextSecondary), "ITEMS:");
            static constexpr std::array<const char*, 4> kLocItemPills = {
                "OFF##LocIt0", "LOW##LocIt1", "MED##LocIt2", "HIGH##LocIt3"
            };
            for (uint8_t im = 0u; im < sim::kItemsModeCount; ++im) {
                ImGui::SameLine(0.0f, 4.0f);
                if (ui::toggle_pill(kLocItemPills[im], ui.local_items_mode == static_cast<sim::ItemsMode>(im), false)) {
                    ui.local_items_mode = static_cast<sim::ItemsMode>(im);
                    session.set_items_mode(ui.local_items_mode);
                }
            }

            ImGui::SameLine(0.0f, 18.0f);
            ImGui::AlignTextToFramePadding();
            {
                ui::ScopedFont mf(ui.fonts.mono);
                ImGui::TextColored(
                    ui::to_imvec4(ui::kTextMuted),
                    "Gamepads: %zu",
                    input.connected_gamepad_count());
            }
            ImGui::PopStyleVar();
        }
        ui::end_cyber_panel();

        ImGui::Spacing();

        // Fighter Loadout Grid (2 columns for 2..4P, 3 columns for 5..6P)
        const int pcount = std::clamp(ui.local_player_count, 2, 6);
        const int cols = (pcount <= 4) ? 2 : 3;
        const float footer_h = 56.0f;
        const float grid_h = std::max(180.0f, ImGui::GetContentRegionAvail().y - footer_h);
        int active_input_count = 0;

        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        if (ImGui::BeginChild("##LocalFighterGrid", ImVec2(0.0f, grid_h), ImGuiChildFlags_None)) {
            const float avail_w = ImGui::GetContentRegionAvail().x;
            const float gap = 10.0f;
            const float card_w = std::floor((avail_w - gap * static_cast<float>(cols - 1)) / static_cast<float>(cols));
            const float card_h =
                (pcount <= 2)
                    ? std::min(206.0f, grid_h - 4.0f)
                    : std::min(176.0f, std::max(156.0f, std::floor((grid_h - 8.0f) * 0.5f)));
            auto& slots = input.slots();

            for (int p = 0; p < pcount; ++p) {
                if ((p % cols) != 0) {
                    ImGui::SameLine(0.0f, gap);
                }
                ImGui::PushID(700 + p);

                const std::size_t ps = static_cast<std::size_t>(p);
                const uint8_t cur_col = static_cast<uint8_t>(ui.frontend.local_color_slots[ps] % sim::kMaxPlayers);
                const auto acc = player_accent_color(cur_col);
                const ui::UiColor acc_col{acc[0], acc[1], acc[2], 1.0f};

                char card_id[32]{};
                std::snprintf(card_id, sizeof(card_id), "##LocP%dCard", p);
                if (ui::begin_cyber_panel(card_id, nullptr, ImVec2(card_w, card_h), &ui.fonts, 10.0f, acc_col)) {
                    // Header row: Player title + color tag
                    const float p_hdr_y = ImGui::GetCursorPosY();
                    {
                        ui::ScopedFont hf(ui.fonts.heading);
                        ImGui::TextColored(ui::to_imvec4(acc_col), "PLAYER %d", p + 1);
                    }
                    ImGui::SameLine(0.0f, 10.0f);
                    ImGui::SetCursorPosY(p_hdr_y);
                    uint8_t new_col = cur_col;
                    bool col_changed = false;
                    char sw_id[24]{};
                    std::snprintf(sw_id, sizeof(sw_id), "LocSwP%d", p);
                    ui::draw_color_swatch_row(sw_id, cur_col, true, new_col, col_changed);
                    if (col_changed) {
                        ui.frontend.local_color_slots[ps] = new_col;
                        sync_local_presentation_colors(session, ui);
                    }

                    ImGui::Spacing();

                    // Fighter picker
                    int char_idx = static_cast<int>(session.active_roster()[ps]);
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextColored(ui::to_imvec4(ui::kTextSecondary), "Fighter");
                    ImGui::SameLine(0.0f, 8.0f);
                    ImGui::SetNextItemWidth(-1.0f);
                    const std::string cur_fighter_lbl = format_combo_slot_label(
                        ui.content_meta.character_names.data(),
                        ui.content_meta.character_names.size(),
                        static_cast<std::size_t>(std::clamp(char_idx, 0, static_cast<int>(sim::kCharacterCount) - 1)));
                    if (ImGui::BeginCombo("##LocFighter", cur_fighter_lbl.c_str())) {
                        for (int ci = 0; ci < static_cast<int>(sim::kCharacterCount); ++ci) {
                            ImGui::PushID(ci);
                            const bool sel = (ci == char_idx);
                            const std::string item_lbl = format_combo_slot_label(
                                ui.content_meta.character_names.data(),
                                ui.content_meta.character_names.size(),
                                static_cast<std::size_t>(ci));
                            if (ImGui::Selectable(item_lbl.c_str(), sel)) {
                                session.set_player_character(ps, static_cast<sim::CharacterId>(ci));
                                session.reset_match(
                                    SessionMode::LocalVersus,
                                    static_cast<uint8_t>(pcount),
                                    static_cast<uint8_t>(ui.local_stocks));
                                sync_local_presentation_colors(session, ui);
                            }
                            if (sel) {
                                ImGui::SetItemDefaultFocus();
                            }
                            ImGui::PopID();
                        }
                        ImGui::EndCombo();
                    }
                    {
                        const std::string sp_hint = fighter_special_summary(
                            session.rules().character(static_cast<sim::CharacterId>(
                                std::clamp(char_idx, 0, static_cast<int>(sim::kCharacterCount) - 1))));
                        ui::ScopedFont mf(ui.fonts.mono);
                        ImGui::PushTextWrapPos(0.0f);
                        ImGui::TextColored(ui::to_imvec4(ui::kTextMuted), "%s", sp_hint.c_str());
                        ImGui::PopTextWrapPos();
                    }

                    // Input source selector (None / Keyboard / CPU / Gamepad 0..5) + inline CPU Level or TapJmp
                    const char* src_names[] = {
                        "None", "Keyboard", "CPU",
                        "Gamepad 0", "Gamepad 1", "Gamepad 2",
                        "Gamepad 3", "Gamepad 4", "Gamepad 5",
                    };
                    int src_idx = 0;
                    if (slots[ps].kind == InputSourceKind::KeyboardP1 ||
                        slots[ps].kind == InputSourceKind::KeyboardP2) {
                        src_idx = 1;
                    } else if (slots[ps].kind == InputSourceKind::Cpu) {
                        src_idx = 2;
                    } else if (slots[ps].kind == InputSourceKind::Gamepad) {
                        src_idx = 3 + std::clamp(slots[ps].gamepad_slot, 0, 5);
                    }
                    if (src_idx != 0) {
                        ++active_input_count;
                    }

                    const bool is_cpu_slot = (slots[ps].kind == InputSourceKind::Cpu);
                    const bool is_human_slot =
                        (slots[ps].kind == InputSourceKind::KeyboardP1 ||
                         slots[ps].kind == InputSourceKind::KeyboardP2 ||
                         slots[ps].kind == InputSourceKind::Gamepad);
                    const float right_ctrl_w = is_cpu_slot ? 116.0f : (is_human_slot ? 86.0f : 0.0f);
                    const float src_w = std::max(100.0f, ImGui::GetContentRegionAvail().x - right_ctrl_w);
                    ImGui::SetNextItemWidth(src_w);
                    if (ImGui::Combo("##LocSrc", &src_idx, src_names, IM_ARRAYSIZE(src_names))) {
                        input.mark_slot_manually_edited(ps);
                        if (src_idx == 0) {
                            slots[ps].kind = InputSourceKind::None;
                        } else if (src_idx == 1) {
                            slots[ps].kind = InputSourceKind::KeyboardP1;
                        } else if (src_idx == 2) {
                            slots[ps].kind = InputSourceKind::Cpu;
                            if (slots[ps].cpu_level < sim::kMinCpuLevel || slots[ps].cpu_level > sim::kMaxCpuLevel) {
                                slots[ps].cpu_level = sim::kDefaultCpuLevel;
                            }
                        } else {
                            slots[ps].kind = InputSourceKind::Gamepad;
                            slots[ps].gamepad_slot = src_idx - 3;
                        }
                        input.sync_slot_tap_jump(ps);
                        sync_input_slots_to_session_cpu(slots, session);
                    }

                    if (slots[ps].kind == InputSourceKind::Cpu) {
                        int cpu_lv = std::clamp<int>(
                            static_cast<int>(slots[ps].cpu_level),
                            static_cast<int>(sim::kMinCpuLevel),
                            static_cast<int>(sim::kMaxCpuLevel));
                        ImGui::SameLine(0.0f, 8.0f);
                        ImGui::BeginDisabled(cpu_lv <= static_cast<int>(sim::kMinCpuLevel));
                        if (ui::ghost_button("-##CpuDn", ImVec2(26.0f, 0.0f), false)) {
                            --cpu_lv;
                            slots[ps].cpu_level = static_cast<uint8_t>(cpu_lv);
                            session.set_cpu_level(ps, slots[ps].cpu_level);
                        }
                        ImGui::EndDisabled();
                        ImGui::SameLine(0.0f, 4.0f);
                        char lv_pill[16]{};
                        std::snprintf(lv_pill, sizeof(lv_pill), "LV %d", cpu_lv);
                        ui::badge_pill(lv_pill, ui::rgba_hex(0x2B2214u), ui::kAccentAmber, &ui.fonts, true, true);
                        if (ImGui::IsItemHovered()) {
                            ImGui::SetTooltip("CPU skill level 1 (Rookie) to 9 (Apex)");
                        }
                        ImGui::SameLine(0.0f, 4.0f);
                        ImGui::BeginDisabled(cpu_lv >= static_cast<int>(sim::kMaxCpuLevel));
                        if (ui::ghost_button("+##CpuUp", ImVec2(26.0f, 0.0f), false)) {
                            ++cpu_lv;
                            slots[ps].cpu_level = static_cast<uint8_t>(cpu_lv);
                            session.set_cpu_level(ps, slots[ps].cpu_level);
                        }
                        ImGui::EndDisabled();
                    } else if (is_human_slot) {
                        ImGui::SameLine(0.0f, 8.0f);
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
        if (ui::cyber_button("FIGHT!##LocalStartMatch", ImVec2(fight_w, 46.0f), ui::CyberButtonStyle::Primary, &ui.fonts)) {
            exit_move_preview(session, ui);
            sync_local_presentation_colors(session, ui);
            input.configure_defaults_for_local(static_cast<uint8_t>(pcount), true);
            sync_input_slots_to_session_cpu(input.slots(), session);
            session.set_hazards_enabled(ui.local_hazards_enabled);
            session.set_items_mode(ui.local_items_mode);
            session.reset_match(
                SessionMode::LocalVersus,
                static_cast<uint8_t>(pcount),
                static_cast<uint8_t>(ui.local_stocks));
            session.set_paused(false);
            ui.hud_impact.reset();
            ui.callout_splash.clear();
            ui.frontend.pause_menu_open = false;
            ui.show_lab_drawer = false;
            ui.frontend.screen = FrontEndScreen::InMatch;
        }
        ImGui::SameLine(0.0f, 14.0f);
        if (ui::cyber_button("CONTROLS##LocalCtrl", ImVec2(148.0f, 46.0f), ui::CyberButtonStyle::Secondary, &ui.fonts)) {
            open_settings(ui.frontend, 1);
        }
        if (active_input_count < 2) {
            ImGui::SameLine(0.0f, 14.0f);
            ImGui::SetCursorPosY(ftr_y + std::floor((46.0f - ImGui::GetTextLineHeight()) * 0.5f));
            ImGui::TextColored(
                ui::to_imvec4(ui::kAccentAmber),
                "Tip: Assign Keyboard, Gamepad, or CPU to at least 2 slots above.");
        }
    }
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);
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

    if (ImGui::Begin("##EdgecaseSettingsModal", nullptr, flags)) {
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
        }

        ImGui::Spacing();
        if (ui::toggle_pill("DISPLAY & AUDIO", settings_tab == 0, false)) {
            settings_tab = 0;
        }
        ImGui::SameLine(0.0f, 8.0f);
        if (ui::toggle_pill("CONTROLS & REBINDING", settings_tab == 1, false)) {
            settings_tab = 1;
        }
        ImGui::Spacing();

        const float body_h = std::max(220.0f, ImGui::GetContentRegionAvail().y - 4.0f);
        if (settings_tab == 0) {
            if (ui::begin_cyber_panel("##SettingsDispAudio", "DISPLAY, AUDIO & UPDATES", ImVec2(0.0f, body_h), &ui.fonts, 12.0f)) {
                draw_display_and_version_block(session, input, audio, ui, vsync_changed);
            }
            ui::end_cyber_panel();
        } else {
            if (ui::begin_cyber_panel("##SettingsControls", "PER-PLAYER KEYBOARD & GAMEPAD BINDINGS", ImVec2(0.0f, body_h), &ui.fonts, 12.0f)) {
                draw_controls_editor_block(input, ui);
            }
            ui::end_cyber_panel();
        }
    }
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);
    return vsync_changed;
}

void draw_pause_overlay(SessionController& session, LabUiState& ui) {
    if (!ui.frontend.pause_menu_open || session.mode() == SessionMode::OnlineMatch) {
        return;
    }

    const ImGuiIO& io = ImGui::GetIO();
    const float disp_w = io.DisplaySize.x;
    const float disp_h = io.DisplaySize.y;
    const UiPlayfieldRect pf = resolve_playfield_rect(ui.ui_viewport, disp_w, disp_h);

    ImGui::GetBackgroundDrawList()->AddRectFilled(
        ImVec2(0.0f, 0.0f), ImVec2(disp_w, disp_h),
        ui::to_col32(ui::kBgVoid.with_alpha(0.62f)));

    const float win_w = 392.0f;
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

    if (ImGui::Begin("##EdgecasePauseMenu", nullptr, flags)) {
        const ImVec2 wpos = ImGui::GetWindowPos();
        const ImVec2 wsz = ImGui::GetWindowSize();
        ui::draw_chamfer_panel(
            ImGui::GetWindowDrawList(),
            wpos, ImVec2(wpos.x + wsz.x, wpos.y + wsz.y),
            ui::kBgPanel.with_alpha(0.96f),
            ui::kBorderStrong.with_alpha(0.88f),
            14.0f, 0.0f, 14.0f, 0.0f,
            ui::UiColor{0.0f, 0.0f, 0.0f, 0.0f}, 0.0f,
            ui::kAccentAmber, 3.5f);

        const char* mode_lbl = (session.mode() == SessionMode::TrainingLab) ? "TRAINING LAB" : "LOCAL VERSUS";
        const char* stg_lbl = stage_name_safe(ui.content_meta, static_cast<int>(session.active_stage()));
        {
            ui::ScopedFont tf(ui.fonts.title);
            ImGui::TextColored(ui::to_imvec4(ui::kAccentAmber), "PAUSED");
        }
        {
            ui::ScopedFont mf(ui.fonts.mono);
            ImGui::TextColored(ui::to_imvec4(ui::kTextSecondary), "%s  /  %s", mode_lbl, stg_lbl);
        }
        ImGui::Dummy(ImVec2(0.0f, 10.0f));

        if (ui::cyber_button("RESUME##PauseResume", ImVec2(-1.0f, 44.0f), ui::CyberButtonStyle::Primary, &ui.fonts)) {
            ui.frontend.pause_menu_open = false;
            session.set_paused(false);
        }
        ImGui::Dummy(ImVec2(0.0f, 6.0f));
        if (ui::cyber_button("REMATCH##PauseRematch", ImVec2(-1.0f, 40.0f), ui::CyberButtonStyle::Secondary, &ui.fonts)) {
            exit_move_preview(session, ui);
            session.reset_match(session.mode(), session.player_count(), session.starting_stocks());
            session.set_paused(false);
            ui.hud_impact.reset();
            ui.callout_splash.clear();
            ui.frontend.pause_menu_open = false;
        }
        if (session.mode() == SessionMode::LocalVersus) {
            ImGui::Dummy(ImVec2(0.0f, 6.0f));
            if (ui::cyber_button("MATCH SETUP##PauseLocalSetup", ImVec2(-1.0f, 40.0f), ui::CyberButtonStyle::Secondary, &ui.fonts)) {
                exit_move_preview(session, ui);
                session.set_paused(false);
                ui.frontend.pause_menu_open = false;
                ui.show_lab_drawer = false;
                ui.frontend.screen = FrontEndScreen::LocalSetup;
            }
        }
        ImGui::Dummy(ImVec2(0.0f, 6.0f));
        if (ui::cyber_button("CONTROLS & AUDIO##PauseSettings", ImVec2(-1.0f, 40.0f), ui::CyberButtonStyle::Secondary, &ui.fonts)) {
            open_settings(ui.frontend);
        }
        ImGui::Dummy(ImVec2(0.0f, 6.0f));
#if EDGECASE_ENABLE_STUDIO
        const char* drawer_btn_lbl = "STUDIO / LAB DRAWER (F1)##PauseDrawer";
#else
        const char* drawer_btn_lbl = "TRAINING / LAB TOOLS (F1)##PauseDrawer";
#endif
        if (ui::cyber_button(drawer_btn_lbl, ImVec2(-1.0f, 40.0f), ui::CyberButtonStyle::Secondary, &ui.fonts)) {
            ui.frontend.pause_menu_open = false;
            session.set_paused(false);
            ui.show_lab_drawer = true;
        }
        ImGui::Dummy(ImVec2(0.0f, 10.0f));
        if (ui::cyber_button("MAIN MENU##PauseMainMenu", ImVec2(-1.0f, 40.0f), ui::CyberButtonStyle::Danger, &ui.fonts)) {
            exit_move_preview(session, ui);
            session.set_paused(false);
            ui.hud_impact.reset();
            ui.callout_splash.clear();
            ui.frontend.pause_menu_open = false;
            ui.show_lab_drawer = false;
            ui.frontend.screen = FrontEndScreen::Title;
        }
    }
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);
}

void draw_online_match_overlay(
    SessionController& session,
    const InputDriver& input,
    LabUiState& ui,
    uint64_t now_ms) {
    if (!ui.frontend.online_match_menu_open || session.mode() != SessionMode::OnlineMatch) {
        return;
    }

    const ImGuiIO& io = ImGui::GetIO();
    const float disp_w = io.DisplaySize.x;
    const float disp_h = io.DisplaySize.y;
    const UiPlayfieldRect pf = resolve_playfield_rect(ui.ui_viewport, disp_w, disp_h);

    ImGui::GetBackgroundDrawList()->AddRectFilled(
        ImVec2(0.0f, 0.0f), ImVec2(disp_w, disp_h),
        ui::to_col32(ui::kBgVoid.with_alpha(0.46f)));

    const float win_w = ui.frontend.show_controls_cheatsheet ? 560.0f : 408.0f;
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

    if (ImGui::Begin("##EdgecaseOnlineMatchMenu", nullptr, flags)) {
        const ImVec2 wpos = ImGui::GetWindowPos();
        const ImVec2 wsz = ImGui::GetWindowSize();
        ui::draw_chamfer_panel(
            ImGui::GetWindowDrawList(),
            wpos, ImVec2(wpos.x + wsz.x, wpos.y + wsz.y),
            ui::kBgPanel.with_alpha(0.96f),
            ui::kBorderStrong.with_alpha(0.88f),
            14.0f, 0.0f, 14.0f, 0.0f,
            ui::UiColor{0.0f, 0.0f, 0.0f, 0.0f}, 0.0f,
            ui::kAccentOrange, 3.5f);

        {
            ui::ScopedFont tf(ui.fonts.title);
            ImGui::TextColored(ui::to_imvec4(ui::kAccentOrange), "ONLINE MATCH");
        }
        ImGui::SameLine(0.0f, 10.0f);
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 6.0f);
        ui::badge_pill("LIVE - SIM RUNNING", ui::rgba_hex(0x2B2214u), ui::kAccentAmber, &ui.fonts, true);
        {
            ui::ScopedFont mf(ui.fonts.mono);
            ImGui::TextColored(
                ui::to_imvec4(ui::kTextSecondary),
                "%s  |  PING %ums",
                stage_name_safe(ui.content_meta, static_cast<int>(session.active_stage())),
                ui.online.client.ping_ms());
        }
        ImGui::Dummy(ImVec2(0.0f, 10.0f));

        if (ui::cyber_button("RESUME##OnlineResume", ImVec2(-1.0f, 44.0f), ui::CyberButtonStyle::Primary, &ui.fonts)) {
            ui.frontend.online_match_menu_open = false;
            ui.frontend.show_controls_cheatsheet = false;
        }
        ImGui::Dummy(ImVec2(0.0f, 6.0f));
        if (ui::cyber_button("CONTROLS & AUDIO##OnlineSettings", ImVec2(-1.0f, 40.0f), ui::CyberButtonStyle::Secondary, &ui.fonts)) {
            ui.frontend.online_match_menu_open = false;
            ui.frontend.show_controls_cheatsheet = false;
            open_settings(ui.frontend);
        }
        ImGui::Dummy(ImVec2(0.0f, 6.0f));
        const char* cs_lbl = ui.frontend.show_controls_cheatsheet
                                 ? "HIDE CONTROLS CHEAT-SHEET##OnlineCheat"
                                 : "CONTROLS CHEAT-SHEET##OnlineCheat";
        if (ui::cyber_button(cs_lbl, ImVec2(-1.0f, 38.0f), ui::CyberButtonStyle::Secondary, &ui.fonts)) {
            ui.frontend.show_controls_cheatsheet = !ui.frontend.show_controls_cheatsheet;
        }

        if (ui.frontend.show_controls_cheatsheet) {
            ImGui::Dummy(ImVec2(0.0f, 6.0f));
            if (ui::begin_cyber_panel("##OnlineCheatCard", "QUICK CONTROLS (P1)", ImVec2(0.0f, 0.0f), &ui.fonts, 8.0f, ui::kAccentAmber)) {
                const auto& kb = input.controls().profiles[0].keyboard;
                const auto& gp = input.controls().profiles[0].gamepad;
                ui::ScopedFont mf(ui.fonts.mono);
                const ImGuiTableFlags tflags =
                    ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp;
                if (ImGui::BeginTable("##CheatControlsTbl", 3, tflags)) {
                    ImGui::TableSetupColumn("ACTION", ImGuiTableColumnFlags_WidthStretch, 0.34f);
                    ImGui::TableSetupColumn("KEYBOARD", ImGuiTableColumnFlags_WidthStretch, 0.34f);
                    ImGui::TableSetupColumn("GAMEPAD", ImGuiTableColumnFlags_WidthStretch, 0.32f);
                    ImGui::TableHeadersRow();

                    auto add_row = [](const char* act, const std::string& kb_txt, const std::string& gp_txt) {
                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        ImGui::TextColored(ui::to_imvec4(ui::kTextSecondary), "%s", act);
                        ImGui::TableSetColumnIndex(1);
                        ImGui::TextUnformatted(kb_txt.c_str());
                        ImGui::TableSetColumnIndex(2);
                        ImGui::TextUnformatted(gp_txt.c_str());
                    };

                    const std::string mv_kb =
                        std::string(key_code_name(kb.move_up)) + "/" +
                        key_code_name(kb.move_left) + "/" +
                        key_code_name(kb.move_down) + "/" +
                        key_code_name(kb.move_right);
                    add_row("Move", mv_kb, "L-Stick / D-Pad");
                    add_row("Jump", key_code_name(kb.jump), gamepad_mask_compact_label(gp.jump_mask));
                    add_row("Attack", key_code_name(kb.attack), gamepad_mask_compact_label(gp.attack_mask));
                    add_row("Special", key_code_name(kb.special), gamepad_mask_compact_label(gp.special_mask));
                    add_row("Shield / Dodge", key_code_name(kb.shield), gamepad_mask_compact_label(gp.shield_mask));
                    add_row("Grab / Item", key_code_name(kb.grab), gamepad_mask_compact_label(gp.grab_mask));
                    add_row("Taunt", key_code_name(kb.taunt), gamepad_mask_compact_label(gp.taunt_mask));
                    ImGui::EndTable();
                }
            }
            ui::end_cyber_panel();
        }

        ImGui::Dummy(ImVec2(0.0f, 6.0f));
        if (ui::cyber_button("REPORT BUG / FEEDBACK##OnlineFeedback", ImVec2(-1.0f, 38.0f), ui::CyberButtonStyle::Secondary, &ui.fonts)) {
            const std::string url = build_github_feedback_url(
                current_app_version(), current_platform_key(), "Online Match");
            (void)SDL_OpenURL(url.c_str());
        }

        ImGui::Dummy(ImVec2(0.0f, 10.0f));
        if (ui::cyber_button("LEAVE MATCH##OnlineLeave", ImVec2(-1.0f, 40.0f), ui::CyberButtonStyle::Danger, &ui.fonts)) {
            leave_online_match_to_hub(session, ui, now_ms);
        }
    }
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);
}

}  // namespace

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
        case FrontEndScreen::InMatch:
            draw_pause_overlay(session, ui);
            draw_online_match_overlay(session, input, ui, now_ms);
            return false;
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
            music_active)) {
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

}  // namespace edgecase::app

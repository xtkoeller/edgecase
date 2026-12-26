#include "app/debug_ui.hpp"

#include "app/crash_log.hpp"
#include "app/game_ui.hpp"
#include "app/renderer.hpp"
#include "app/version.hpp"
#include "net/udp_socket.hpp"
#include "sim/moves.hpp"
#include "sim/rules.hpp"
#include "sim/sim.hpp"
#include "sim/skeleton.hpp"

#include <SDL3/SDL.h>
#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>

namespace edgecase::app {

namespace {

[[nodiscard]] float fx_to_f(sim::Fixed32 f) noexcept {
    return static_cast<float>(f.raw) / 65536.0f;
}

struct FluxoBadgeStyle {
    const char* full_label;
    const char* short_tag;
    ui::UiColor accent;
    ui::UiColor bg;
};

[[nodiscard]] FluxoBadgeStyle fluxo_badge_style(uint8_t form) noexcept {
    switch (form) {
        case sim::kFluxoFormBio:
            return {"BIO", "BIO", ui::rgba_hex(0x10B981u), ui::UiColor{0.04f, 0.16f, 0.11f, 0.94f}};
        case sim::kFluxoFormPyro:
            return {"PYRO", "PYR", ui::rgba_hex(0xFF4D1Au), ui::UiColor{0.20f, 0.08f, 0.04f, 0.94f}};
        case sim::kFluxoFormHydro:
        default:
            return {"HYDRO", "HYD", ui::rgba_hex(0x00D4FFu), ui::UiColor{0.03f, 0.14f, 0.20f, 0.94f}};
    }
}

#if EDGECASE_ENABLE_STUDIO
[[nodiscard]] sim::Fixed32 f_to_fx(float v) noexcept {
    const double scaled = static_cast<double>(v) * 65536.0;
    const double clamped = std::clamp(scaled, -2147483647.0, 2147483647.0);
    return sim::Fixed32::from_raw(static_cast<int32_t>(std::llround(clamped)));
}

[[nodiscard]] bool slider_fixed(
    const char* label,
    sim::Fixed32& val,
    float v_min,
    float v_max,
    const char* fmt = "%.3f") {
    float f = fx_to_f(val);
    if (ImGui::SliderFloat(label, &f, v_min, v_max, fmt)) {
        val = f_to_fx(f);
        return true;
    }
    return false;
}
#endif

[[nodiscard]] const char* action_state_name(sim::ActionState st) noexcept {
    switch (st) {
        case sim::ActionState::Inactive: return "Inactive";
        case sim::ActionState::Idle: return "Idle";
        case sim::ActionState::Run: return "Run";
        case sim::ActionState::Jump: return "Jump";
        case sim::ActionState::Fall: return "Fall";
        case sim::ActionState::Attack: return "Attack";
        case sim::ActionState::Hitlag: return "Hitlag";
        case sim::ActionState::Hitstun: return "Hitstun";
        case sim::ActionState::LedgeHang: return "LedgeHang";
        case sim::ActionState::Respawn: return "Respawn";
        case sim::ActionState::LedgeClimb: return "LedgeClimb";
        case sim::ActionState::LedgeAttack: return "LedgeAttack";
        case sim::ActionState::LedgeRoll: return "LedgeRoll";
        case sim::ActionState::LedgeDrop: return "LedgeDrop";
        case sim::ActionState::Walk: return "Walk";
        case sim::ActionState::Jumpsquat: return "Jumpsquat";
        case sim::ActionState::Crouch: return "Crouch";
        case sim::ActionState::Landing: return "Landing";
        case sim::ActionState::Shield: return "Shield";
        case sim::ActionState::ShieldBreak: return "ShieldBreak";
        case sim::ActionState::Roll: return "Roll";
        case sim::ActionState::Grab: return "Grab";
        case sim::ActionState::GrabHold: return "GrabHold";
        case sim::ActionState::Grabbed: return "Grabbed";
        case sim::ActionState::AirDodge: return "AirDodge";
        case sim::ActionState::SpotDodge: return "SpotDodge";
        case sim::ActionState::SpecialCharge: return "SpecialCharge";
        case sim::ActionState::InhaleCarry: return "InhaleCarry";
        case sim::ActionState::Swallowed: return "Swallowed";
        case sim::ActionState::SpitStar: return "SpitStar";
        case sim::ActionState::StrongCharge: return "StrongCharge";
        case sim::ActionState::Ultimate: return "Ultimate";
        case sim::ActionState::KoDelay: return "KoDelay";
    }
    return "Unknown";
}

[[nodiscard]] const char* move_id_name(uint16_t raw_id) noexcept {
    switch (static_cast<sim::MoveId>(raw_id)) {
        case sim::MoveId::None: return "None";
        case sim::MoveId::Jab: return "Jab";
        case sim::MoveId::ForwardTilt: return "FTilt";
        case sim::MoveId::UpTilt: return "UTilt";
        case sim::MoveId::DownTilt: return "DTilt";
        case sim::MoveId::ForwardStrong: return "FStrong";
        case sim::MoveId::UpStrong: return "UStrong";
        case sim::MoveId::DownStrong: return "DStrong";
        case sim::MoveId::NeutralAir: return "NAir";
        case sim::MoveId::ForwardAir: return "FAir";
        case sim::MoveId::BackAir: return "BAir";
        case sim::MoveId::UpAir: return "UAir";
        case sim::MoveId::DownAir: return "DAir";
        case sim::MoveId::NeutralSpecial: return "NSpecial";
        case sim::MoveId::UpSpecial: return "UpSpecial";
        case sim::MoveId::DownSpecial: return "DownSpecial";
        case sim::MoveId::LedgeAttack: return "LedgeAttack";
        case sim::MoveId::Grab: return "Grab";
        case sim::MoveId::ForwardThrow: return "FThrow";
        case sim::MoveId::BackThrow: return "BThrow";
        case sim::MoveId::NeutralSpecialProjectile: return "Projectile";
        case sim::MoveId::DashAttack: return "DashAttack";
        case sim::MoveId::SideSpecial: return "SideSpecial";
        case sim::MoveId::UpThrow: return "UpThrow";
        case sim::MoveId::DownThrow: return "DownThrow";
        default: return "Unknown";
    }
}

[[nodiscard]] ImVec4 damage_color(float pct) noexcept {
    if (pct >= 100.0f) {
        return ui::to_imvec4(ui::kStatusDanger);
    }
    if (pct >= 50.0f) {
        return ui::to_imvec4(ui::kAccentAmber);
    }
    return ui::to_imvec4(ui::kTextPrimary);
}

#if EDGECASE_ENABLE_STUDIO
[[nodiscard]] int mirrored_bone_partner(sim::BoneId b) noexcept {
    switch (b) {
        case sim::BoneId::ShoulderL: return static_cast<int>(sim::BoneId::ShoulderR);
        case sim::BoneId::ShoulderR: return static_cast<int>(sim::BoneId::ShoulderL);
        case sim::BoneId::ElbowL: return static_cast<int>(sim::BoneId::ElbowR);
        case sim::BoneId::ElbowR: return static_cast<int>(sim::BoneId::ElbowL);
        case sim::BoneId::HandL: return static_cast<int>(sim::BoneId::HandR);
        case sim::BoneId::HandR: return static_cast<int>(sim::BoneId::HandL);
        case sim::BoneId::HipL: return static_cast<int>(sim::BoneId::HipR);
        case sim::BoneId::HipR: return static_cast<int>(sim::BoneId::HipL);
        case sim::BoneId::KneeL: return static_cast<int>(sim::BoneId::KneeR);
        case sim::BoneId::KneeR: return static_cast<int>(sim::BoneId::KneeL);
        case sim::BoneId::FootL: return static_cast<int>(sim::BoneId::FootR);
        case sim::BoneId::FootR: return static_cast<int>(sim::BoneId::FootL);
        default: return -1;
    }
}
#endif

bool combo_stage_slot(
    const char* label,
    int& slot,
    const ContentMetadata& meta) {
    slot = std::clamp(slot, 0, static_cast<int>(sim::kStageCount) - 1);
    bool changed = false;
    char preview[80]{};
    std::snprintf(preview, sizeof(preview), "%d: %s", slot, meta.stage_names[static_cast<std::size_t>(slot)].c_str());
    if (ImGui::BeginCombo(label, preview)) {
        for (int i = 0; i < static_cast<int>(sim::kStageCount); ++i) {
            ImGui::PushID(i);
            char item[80]{};
            std::snprintf(item, sizeof(item), "%d: %s", i, meta.stage_names[static_cast<std::size_t>(i)].c_str());
            const bool sel = (slot == i);
            if (ImGui::Selectable(item, sel)) {
                slot = i;
                changed = true;
            }
            if (sel) {
                ImGui::SetItemDefaultFocus();
            }
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    return changed;
}

bool combo_character_slot(
    const char* label,
    int& slot,
    const ContentMetadata& meta) {
    slot = std::clamp(slot, 0, static_cast<int>(sim::kCharacterCount) - 1);
    bool changed = false;
    char preview[80]{};
    std::snprintf(preview, sizeof(preview), "%d: %s", slot, meta.character_names[static_cast<std::size_t>(slot)].c_str());
    if (ImGui::BeginCombo(label, preview)) {
        for (int i = 0; i < static_cast<int>(sim::kCharacterCount); ++i) {
            ImGui::PushID(i);
            char item[80]{};
            std::snprintf(item, sizeof(item), "%d: %s", i, meta.character_names[static_cast<std::size_t>(i)].c_str());
            const bool sel = (slot == i);
            if (ImGui::Selectable(item, sel)) {
                slot = i;
                changed = true;
            }
            if (sel) {
                ImGui::SetItemDefaultFocus();
            }
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    return changed;
}

#if EDGECASE_ENABLE_STUDIO
[[nodiscard]] bool combo_bone_id(const char* label, sim::BoneId& bone) {
    int idx = std::clamp(static_cast<int>(bone), 0, static_cast<int>(sim::kBoneCount) - 1);
    bool changed = false;
    if (ImGui::BeginCombo(label, bone_id_name(static_cast<sim::BoneId>(idx)))) {
        for (int b = 0; b < static_cast<int>(sim::kBoneCount); ++b) {
            const auto bid = static_cast<sim::BoneId>(b);
            const bool sel = (idx == b);
            if (ImGui::Selectable(bone_id_name(bid), sel)) {
                bone = bid;
                changed = true;
            }
            if (sel) {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }
    return changed;
}
#endif

void draw_online_disp_audio_separator() {
    ImGui::Separator();
}

}  // namespace

void sync_local_presentation_colors(SessionController& session, LabUiState& ui) noexcept {
    sanitize_local_color_slots(ui.frontend.local_color_slots);
    if (session.mode() != SessionMode::OnlineMatch) {
        ui.highlights.player_color_slots = ui.frontend.local_color_slots;
        ui.online.presentation.color_slots = ui.frontend.local_color_slots;
        ui.online.presentation.use_player_names = false;
    }
}

void draw_audio_controls_block(FeelAudio& audio, LabUiState& ui) {
    bool changed = false;
    const float avail_w = ImGui::GetContentRegionAvail().x;
    const float col_off = std::min(126.0f, std::max(98.0f, avail_w * 0.34f));
    const float slider_col_x = ImGui::GetCursorPosX() + col_off;
    const float slider_w = std::clamp(avail_w - col_off - 82.0f, 104.0f, 210.0f);
    if (ImGui::Checkbox("Mute All", &ui.audio_settings.master_muted)) {
        changed = true;
    }
    ImGui::SameLine(slider_col_x);
    ImGui::SetNextItemWidth(slider_w);
    if (ImGui::SliderFloat("Master", &ui.audio_settings.master_volume, 0.0f, 1.0f, "%.2f")) {
        changed = true;
    }

    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(ui::to_imvec4(ui::kTextSecondary), "Effects");
    ImGui::SameLine(slider_col_x);
    ImGui::SetNextItemWidth(slider_w);
    if (ImGui::SliderFloat("SFX Vol", &ui.audio_settings.sfx_volume, 0.0f, 1.0f, "%.2f")) {
        changed = true;
    }

    if (ImGui::Checkbox("Music", &ui.audio_settings.music_enabled)) {
        changed = true;
    }
    ImGui::SameLine(slider_col_x);
    ImGui::SetNextItemWidth(slider_w);
    ImGui::BeginDisabled(!ui.audio_settings.music_enabled);
    if (ImGui::SliderFloat("Music Vol", &ui.audio_settings.music_volume, 0.0f, 1.0f, "%.2f")) {
        changed = true;
    }
    ImGui::EndDisabled();

    if (ImGui::Checkbox("Announcer", &ui.audio_settings.announcer_enabled)) {
        changed = true;
    }
    ImGui::SameLine(slider_col_x);
    ImGui::SetNextItemWidth(slider_w);
    ImGui::BeginDisabled(!ui.audio_settings.announcer_enabled);
    if (ImGui::SliderFloat("Voice Vol", &ui.audio_settings.announcer_volume, 0.0f, 1.0f, "%.2f")) {
        changed = true;
    }
    ImGui::EndDisabled();

    if (ImGui::Checkbox("Fighter Callouts", &ui.audio_settings.voice_callouts_enabled)) {
        changed = true;
    }
    ImGui::SameLine(0.0f, 10.0f);
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(ui::to_imvec4(ui::kTextMuted), "Effort & action voice synth");

    if (changed) {
        sanitize_audio_settings(ui.audio_settings);
        audio.set_settings(ui.audio_settings);
        ui.audio_settings_dirty = true;
    }

    const MusicPlaybackSnapshot snap = audio.music_playback_snapshot();
    {
        ui::ScopedFont mf(ui.fonts.mono);
        if (!ui.audio_settings.music_enabled || ui.audio_settings.master_muted) {
            ImGui::TextColored(ui::to_imvec4(ui::kTextMuted), "Track: Music Off");
        } else {
            const ui::UiColor mode_col =
                (snap.intensity == MusicIntensity::Climax)
                    ? ui::kAccentOrange
                    : (snap.intensity == MusicIntensity::Tension ? ui::kAccentAmber : ui::kTextSecondary);
            ImGui::TextColored(ui::to_imvec4(ui::kTextMuted), "Track: %s ", music_track_name(snap.track));
            ImGui::SameLine(0.0f, 4.0f);
            ImGui::TextColored(ui::to_imvec4(mode_col), "[%s]", music_intensity_name(snap.intensity));
        }
    }
}

void draw_version_update_block(SessionController& session, LabUiState& ui, const char* id_suffix) {
    const UpdateStatusSnapshot upd = ui.updater.snapshot();
    {
        ui::ScopedFont mf(ui.fonts.mono);
        ImGui::TextColored(
            ui::to_imvec4(ui::kTextSecondary),
            "Edgecase v%.*s (%.*s)",
            static_cast<int>(current_app_version().size()), current_app_version().data(),
            static_cast<int>(current_platform_key().size()), current_platform_key().data());
    }
    const bool busy =
        upd.phase == UpdaterPhase::Checking ||
        upd.phase == UpdaterPhase::Downloading ||
        upd.phase == UpdaterPhase::Verifying ||
        upd.phase == UpdaterPhase::Staging ||
        upd.phase == UpdaterPhase::ReadyToRestart;
    char chk_lbl[48]{};
    std::snprintf(chk_lbl, sizeof(chk_lbl), "Check for Updates##%s", id_suffix);
    ImGui::BeginDisabled(busy);
    if (ui::ghost_button(chk_lbl, ImVec2(0.0f, 0.0f), false)) {
        ui.updater.start_check(true);
    }
    ImGui::EndDisabled();
    if (upd.phase == UpdaterPhase::UpdateAvailable) {
        ImGui::SameLine(0.0f, 6.0f);
        const bool in_online_match = (session.mode() == SessionMode::OnlineMatch);
        if (upd.apply_mode == UpdateApplyMode::SelfReplace && upd.manifest.has_platform_artifact) {
            char upd_lbl[48]{};
            std::snprintf(upd_lbl, sizeof(upd_lbl), "Update & Restart##%s", id_suffix);
            ImGui::BeginDisabled(in_online_match);
            if (ui::primary_button(upd_lbl, ImVec2(0.0f, 0.0f), true)) {
                ui.updater.start_download_and_stage();
            }
            ImGui::EndDisabled();
            if (in_online_match && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                ImGui::SetTooltip("Finish the online match before updating.");
            }
        } else if (!upd.manifest.release_url.empty()) {
            char dl_lbl[48]{};
            std::snprintf(dl_lbl, sizeof(dl_lbl), "Download Update##%s", id_suffix);
            if (ui::primary_button(dl_lbl, ImVec2(0.0f, 0.0f), true)) {
                (void)SDL_OpenURL(upd.manifest.release_url.c_str());
            }
            if (!upd.apply_mode_reason.empty() && ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", upd.apply_mode_reason.c_str());
            }
        }
        ImGui::TextColored(ui::to_imvec4(ui::kAccentAmber), "v%s available!", upd.manifest.version_str.c_str());
    } else if (upd.phase == UpdaterPhase::Downloading) {
        const float frac = (upd.bytes_total > 0u)
                               ? std::clamp(
                                     static_cast<float>(upd.bytes_downloaded) /
                                         static_cast<float>(upd.bytes_total),
                                     0.0f, 1.0f)
                               : 0.0f;
        ImGui::ProgressBar(frac, ImVec2(-1.0f, 16.0f), "Downloading...");
    } else if (upd.phase == UpdaterPhase::Verifying || upd.phase == UpdaterPhase::Staging) {
        ImGui::TextColored(ui::to_imvec4(ui::kAccentAmber), "Verifying SHA-256 & staging...");
    } else if (upd.phase == UpdaterPhase::ReadyToRestart) {
        if (should_request_restart_from_updater(upd.phase, session.mode())) {
            ui.request_update_restart = true;
            ImGui::TextColored(ui::to_imvec4(ui::kAccentAmber), "Restarting Edgecase...");
        } else {
            ImGui::TextColored(ui::to_imvec4(ui::kAccentAmber), "Update ready - restarts after match.");
        }
    } else if (upd.phase == UpdaterPhase::UpToDate && upd.manual_check) {
        ImGui::SameLine(0.0f, 8.0f);
        ImGui::TextColored(ui::to_imvec4(ui::kStatusSuccess), "Up to date");
    } else if (upd.phase == UpdaterPhase::Error && upd.manual_check && !upd.error_message.empty()) {
        ImGui::TextWrapped("%s", upd.error_message.c_str());
    }
}

void draw_display_and_version_block(
    SessionController& session,
    InputDriver& input,
    FeelAudio& audio,
    LabUiState& ui,
    bool& vsync_changed) {
    {
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(9.0f, 4.0f));
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(ui::to_imvec4(ui::kTextSecondary), "Display Mode");
        ImGui::SameLine(0.0f, 10.0f);
        static constexpr std::array<DisplayMode, 3> kModes = {
            DisplayMode::BorderlessFullscreen,
            DisplayMode::Fullscreen,
            DisplayMode::Windowed,
        };
        static constexpr std::array<const char*, 3> kLabels = {
            "BORDERLESS##DispMode0",
            "FULLSCREEN##DispMode1",
            "WINDOWED##DispMode2",
        };
        for (std::size_t mi = 0u; mi < kModes.size(); ++mi) {
            if (mi > 0u) {
                ImGui::SameLine(0.0f, 6.0f);
            }
            if (ui::toggle_pill(kLabels[mi], ui.display_config.mode == kModes[mi], false)) {
                ui.display_config.mode = kModes[mi];
                if (kModes[mi] != DisplayMode::Windowed) {
                    ui.display_config.last_fullscreen_mode = kModes[mi];
                }
                ui.display_config_dirty = true;
                ui.display_mode_apply_requested = true;
            }
        }
        ImGui::SameLine(0.0f, 10.0f);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(ui::to_imvec4(ui::kTextMuted), "(Alt+Enter)");
        ImGui::PopStyleVar();
    }
    ImGui::Spacing();
    if (ImGui::Checkbox("VSync", &ui.vsync_enabled)) {
        vsync_changed = true;
    }
    ImGui::SameLine(0.0f, 18.0f);
    ImGui::Checkbox("Smooth Interp (120Hz+)", &ui.render_interpolation);
    ImGui::Checkbox("Visual FX (Particles & Trails)", &ui.vfx_enabled);
    ImGui::SameLine(0.0f, 18.0f);
    if (ImGui::Checkbox("Controller Rumble", &input.controls_mut().rumble_enabled)) {
        input.mark_controls_dirty();
        if (!input.controls().rumble_enabled) {
            input.stop_all_rumble();
        }
    }
    ImGui::SameLine(0.0f, 10.0f);
    ImGui::BeginDisabled(!input.controls().rumble_enabled || input.connected_gamepad_count() == 0u);
    if (ui::ghost_button("TEST RUMBLE##TestRumbleBtn", ImVec2(0.0f, 0.0f), false)) {
        (void)input.trigger_test_rumble();
    }
    ImGui::EndDisabled();
    ImGui::Checkbox("Show Perf Telemetry", &ui.frontend.show_perf_telemetry);
    draw_online_disp_audio_separator();
    draw_audio_controls_block(audio, ui);
    draw_online_disp_audio_separator();
    draw_version_update_block(session, ui, "SetUpd");
    ImGui::Dummy(ImVec2(0.0f, 6.0f));
    if (ui::ghost_button("REPORT BUG / FEEDBACK##SettingsFeedback", ImVec2(0.0f, 0.0f), false)) {
        const std::string url = build_github_feedback_url(
            current_app_version(), current_platform_key(), "Settings");
        (void)SDL_OpenURL(url.c_str());
    }
    if (!ui.user_config_dir.empty()) {
        ImGui::SameLine(0.0f, 8.0f);
        if (ui::ghost_button("OPEN LOGS FOLDER##SettingsLogsDir", ImVec2(0.0f, 0.0f), false)) {
            const std::string folder_url = build_file_folder_url(ui.user_config_dir);
            if (!folder_url.empty()) {
                (void)SDL_OpenURL(folder_url.c_str());
            }
        }
    }
}

void draw_controls_editor_block(
    InputDriver& input,
    LabUiState& ui,
    SessionController* session) {
    ui.selected_controls_player =
        std::clamp(ui.selected_controls_player, 0, static_cast<int>(sim::kMaxPlayers) - 1);
    const std::size_t focus_slot = static_cast<std::size_t>(ui.selected_controls_player);
    if (ImGui::TreeNodeEx("Live Controller Hot-Swap", ImGuiTreeNodeFlags_DefaultOpen)) {
        const SessionMode eff_mode = (session != nullptr) ? session->mode() : SessionMode::LocalVersus;
        const int eff_pcount = (session != nullptr && eff_mode == SessionMode::LocalVersus)
                                   ? static_cast<int>(session->player_count())
                                   : static_cast<int>(sim::kMaxPlayers);
        draw_controller_hotswap_panel(input, ui, focus_slot, eff_mode, eff_pcount, session);
        ImGui::TreePop();
    }
    ImGui::Spacing();

    const char* slot_labels[] = {"P1", "P2", "P3", "P4", "P5", "P6"};
    ImGui::SetNextItemWidth(90.0f);
    ImGui::Combo("Edit Slot", &ui.selected_controls_player, slot_labels, IM_ARRAYSIZE(slot_labels));
    ImGui::SameLine();
    ImGui::TextColored(ui::to_imvec4(ui::kTextMuted), "Auto-saves JSON");

    if (input.is_rebinding()) {
        ImGui::TextColored(ui::to_imvec4(ui::kAccentAmber), "%s", input.rebind_status_text().c_str());
        if (ui::ghost_button("Cancel Capture (Esc)")) {
            input.cancel_rebind();
        }
    }

    const std::size_t ps = static_cast<std::size_t>(ui.selected_controls_player);
    PlayerControlProfile& prof = input.controls_mut().profiles[ps];

    if (ImGui::TreeNodeEx("Keyboard Bindings", ImGuiTreeNodeFlags_DefaultOpen)) {
        static constexpr std::array<ControlAction, 11> kKbActions = {
            ControlAction::MoveLeft, ControlAction::MoveRight,
            ControlAction::MoveUp, ControlAction::MoveDown,
            ControlAction::WalkMod, ControlAction::Jump,
            ControlAction::Attack, ControlAction::Special,
            ControlAction::Shield, ControlAction::Grab,
            ControlAction::Taunt,
        };
        for (ControlAction act : kKbActions) {
            ImGui::PushID(static_cast<int>(act));
            const sim::KeyCode* kc = keyboard_action_slot(prof.keyboard, act);
            const bool waiting = input.is_rebinding_action(ps, act, false, false);
            ImGui::AlignTextToFramePadding();
            ImGui::Text("%-10s", control_action_name(act));
            ImGui::SameLine(115.0f);
            const char* btn_txt = waiting
                                      ? "Press key... (Esc)"
                                      : (kc != nullptr ? key_code_name(*kc) : "None");
            if (waiting) {
                if (ui::primary_button(btn_txt, ImVec2(145.0f, 0.0f))) {
                    input.begin_rebind_keyboard(ps, act);
                }
            } else if (ImGui::Button(btn_txt, ImVec2(145.0f, 0.0f))) {
                input.begin_rebind_keyboard(ps, act);
            }
            ImGui::PopID();
        }

        int walk_mag = static_cast<int>(prof.keyboard.walk_stick_mag);
        if (ImGui::SliderInt("Walk Stick Mag", &walk_mag, 10, 127)) {
            prof.keyboard.walk_stick_mag = static_cast<int8_t>(walk_mag);
        }
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            input.mark_controls_dirty();
        }
        bool kb_tj = (prof.keyboard.tap_jump != 0u);
        if (ImGui::Checkbox("KB Tap Jump", &kb_tj)) {
            prof.keyboard.tap_jump = kb_tj ? 1u : 0u;
            input.sync_slot_tap_jump(ps);
            input.mark_controls_dirty();
        }
        if (ImGui::SmallButton("WASD Preset")) {
            prof.keyboard = sim::default_keyboard_p1_binding();
            input.sync_slot_tap_jump(ps);
            input.mark_controls_dirty();
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Arrows Preset")) {
            prof.keyboard = sim::default_keyboard_p2_binding();
            input.sync_slot_tap_jump(ps);
            input.mark_controls_dirty();
        }
        ImGui::TreePop();
    }

    if (ImGui::TreeNodeEx("Gamepad Bindings", ImGuiTreeNodeFlags_DefaultOpen)) {
        if (input.connected_gamepad_count() == 0u) {
            ImGui::TextColored(ui::to_imvec4(ui::kTextMuted), "Connect a gamepad for live button capture.");
        }
        static constexpr std::array<ControlAction, 6> kGpActions = {
            ControlAction::Jump, ControlAction::Attack,
            ControlAction::Special, ControlAction::Shield,
            ControlAction::Grab, ControlAction::Taunt,
        };
        for (ControlAction act : kGpActions) {
            ImGui::PushID(100 + static_cast<int>(act));
            uint16_t* mask_ptr = gamepad_action_mask(prof.gamepad, act);
            const uint16_t mask = (mask_ptr != nullptr) ? *mask_ptr : 0u;
            const std::string lbl = gamepad_mask_label(mask);
            ImGui::Text("%s: %s", control_action_name(act), lbl.c_str());

            const bool wait_set = input.is_rebinding_action(ps, act, true, false);
            const bool wait_alt = input.is_rebinding_action(ps, act, true, true);
            const bool can_cap = input.connected_gamepad_count() > 0u;
            if (!can_cap) {
                ImGui::BeginDisabled();
            }
            if (ImGui::SmallButton(wait_set ? "Press..." : "Set")) {
                input.begin_rebind_gamepad(ps, act, false);
            }
            ImGui::SameLine();
            if (ImGui::SmallButton(wait_alt ? "Press..." : "+Alt")) {
                input.begin_rebind_gamepad(ps, act, true);
            }
            if (!can_cap) {
                ImGui::EndDisabled();
            }
            ImGui::SameLine();
            if (ui::ghost_button("Clear", ImVec2(0.0f, 0.0f), true)) {
                if (mask_ptr != nullptr) {
                    *mask_ptr = 0u;
                    input.mark_controls_dirty();
                }
            }
            ImGui::PopID();
        }

        int dz = static_cast<int>(prof.gamepad.deadzone);
        if (ImGui::SliderInt("Stick Deadzone", &dz, 0, 28000)) {
            prof.gamepad.deadzone = static_cast<int16_t>(dz);
        }
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            input.mark_controls_dirty();
        }
        bool inv_y = (prof.gamepad.invert_y != 0u);
        if (ImGui::Checkbox("Invert Stick Y", &inv_y)) {
            prof.gamepad.invert_y = inv_y ? 1u : 0u;
            input.mark_controls_dirty();
        }
        bool dpad = (prof.gamepad.dpad_as_stick != 0u);
        if (ImGui::Checkbox("D-Pad as Stick", &dpad)) {
            prof.gamepad.dpad_as_stick = dpad ? 1u : 0u;
            input.mark_controls_dirty();
        }
        bool gp_tj = (prof.gamepad.tap_jump != 0u);
        if (ImGui::Checkbox("GP Tap Jump", &gp_tj)) {
            prof.gamepad.tap_jump = gp_tj ? 1u : 0u;
            input.sync_slot_tap_jump(ps);
            input.mark_controls_dirty();
        }
        ImGui::TreePop();
    }

    ImGui::Spacing();
    if (ui::danger_button("Reset Player")) {
        const ControlsConfig def = ControlsConfig::defaults();
        prof = def.profiles[ps];
        input.cancel_rebind();
        input.sync_slot_tap_jump(ps);
        input.mark_controls_dirty();
    }
    ImGui::SameLine();
    if (ui::danger_button("Reset All Controls")) {
        input.set_controls(ControlsConfig::defaults());
        input.mark_controls_dirty();
    }
}

void exit_move_preview(SessionController& session, LabUiState& ui) noexcept {
#if EDGECASE_ENABLE_STUDIO
    if (ui.anim_editor.active) {
        exit_anim_studio(session, ui);
    }
    if (ui.studio_move_preview || session.is_move_preview_active()) {
        session.end_move_preview();
        if (ui.studio_move_preview) {
            ui.overlays.show_hitboxes = ui.pre_preview_show_hitboxes;
            ui.overlays.show_hurtboxes = ui.pre_preview_show_hurtboxes;
        }
        ui.studio_move_preview = false;
    }
#else
    (void)ui;
    if (session.is_move_preview_active()) {
        session.end_move_preview();
    }
#endif
}

bool draw_match_hud_and_lab_ui(
    SessionController& session,
    InputDriver& input,
    FeelAudio& audio,
    LabUiState& ui,
    float current_fps,
    bool& request_step_forward,
    bool& request_step_back) {
    bool vsync_changed = false;

    // Clear per-frame Studio selection highlights so gold indicators never linger outside active tabs.
    ui.highlights.selected_platform = -1;
    ui.highlights.selected_hurtbox = -1;
    ui.highlights.selected_hitbox = -1;

    // Subtle Brutalist Prism trim rails along the 16:9 playfield seam when pillarboxed or letterboxed
    if (ui.ui_viewport.w > 0 && ui.ui_viewport.h > 0 &&
        (ui.ui_viewport.pillarboxed || ui.ui_viewport.letterboxed)) {
        ImDrawList* bg = ImGui::GetBackgroundDrawList();
        const float x0 = static_cast<float>(ui.ui_viewport.x);
        const float y0 = static_cast<float>(ui.ui_viewport.y);
        const float x1 = x0 + static_cast<float>(ui.ui_viewport.w);
        const float y1 = y0 + static_cast<float>(ui.ui_viewport.h);
        const StageVisualTheme st_theme = stage_visual_theme_for(
            static_cast<sim::StageId>(session.state().stage.stage_id));
        const ui::UiColor trim_col{st_theme.deck_rim[0], st_theme.deck_rim[1], st_theme.deck_rim[2], 0.42f};
        const ImU32 trim_u32 = ui::to_col32(trim_col);
        const ImU32 outer_u32 = ui::to_col32(ui::kBorderSubtle.with_alpha(0.55f));
        if (ui.ui_viewport.pillarboxed) {
            bg->AddLine(ImVec2(x0 - 1.0f, y0), ImVec2(x0 - 1.0f, y1), trim_u32, 2.0f);
            bg->AddLine(ImVec2(x0 - 5.0f, y0), ImVec2(x0 - 5.0f, y1), outer_u32, 1.0f);
            bg->AddLine(ImVec2(x1 + 1.0f, y0), ImVec2(x1 + 1.0f, y1), trim_u32, 2.0f);
            bg->AddLine(ImVec2(x1 + 5.0f, y0), ImVec2(x1 + 5.0f, y1), outer_u32, 1.0f);
        } else if (ui.ui_viewport.letterboxed) {
            bg->AddLine(ImVec2(x0, y0 - 1.0f), ImVec2(x1, y0 - 1.0f), trim_u32, 2.0f);
            bg->AddLine(ImVec2(x0, y1 + 1.0f), ImVec2(x1, y1 + 1.0f), trim_u32, 2.0f);
        }
    }

    const uint64_t now_ms = net::steady_now_ms();
    if (ui.frontend.screen != FrontEndScreen::InMatch) {
#if EDGECASE_ENABLE_STUDIO
        ui.music_editor.active = false;
#endif
        vsync_changed |= draw_frontend_and_pause_overlays(session, input, audio, ui, now_ms);
        if (ui.frontend.screen == FrontEndScreen::Online) {
            draw_online_overlay_and_results(session, input, audio, ui, now_ms);
        }
        return vsync_changed;
    }

    if (ui.potg_player.is_active()) {
        draw_potg_overlay(session, ui);
        return vsync_changed;
    }

    const sim::GameState& st = session.state();
    const uint64_t chk = sim::checksum(st);
    const ImGuiIO& io = ImGui::GetIO();
    const float pf_x = (ui.ui_viewport.w > 0) ? static_cast<float>(ui.ui_viewport.x) : 0.0f;
    const float pf_y = (ui.ui_viewport.h > 0) ? static_cast<float>(ui.ui_viewport.y) : 0.0f;
    const float disp_w = (ui.ui_viewport.w > 0) ? static_cast<float>(ui.ui_viewport.w) : io.DisplaySize.x;
    const float disp_h = (ui.ui_viewport.h > 0) ? static_cast<float>(ui.ui_viewport.h) : io.DisplaySize.y;
    constexpr float kDrawerW = 376.0f;

    // 1. Top-Left Minimal Cyber-Chamfer Match Header (anchored inside 16:9 playfield)
    {
        const float max_strip_w = ui.show_lab_drawer
                                      ? std::max(320.0f, disp_w - kDrawerW - 24.0f)
                                      : std::max(320.0f, disp_w - 24.0f);
        ImGui::SetNextWindowPos(ImVec2(pf_x + 12.0f, pf_y + 12.0f), ImGuiCond_Always);
        ImGui::SetNextWindowSizeConstraints(ImVec2(0.0f, 0.0f), ImVec2(max_strip_w, disp_h));
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 8.0f));
        const ImGuiWindowFlags flags =
            ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
            ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
            ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove;
        if (ImGui::Begin("##EdgecaseTopStrip", nullptr, flags)) {
            const ImVec2 wpos = ImGui::GetWindowPos();
            const ImVec2 wsz = ImGui::GetWindowSize();
            ui::draw_chamfer_panel(
                ImGui::GetWindowDrawList(),
                wpos, ImVec2(wpos.x + wsz.x, wpos.y + wsz.y),
                ui::kBgPanel.with_alpha(0.88f),
                ui::kBorderStrong.with_alpha(0.75f),
                0.0f, 0.0f, 11.0f, 0.0f,
                ui::kAccentOrange, 3.0f);

            const bool is_online_match = (session.mode() == SessionMode::OnlineMatch);
            const char* mode_lbl = "LOCAL VERSUS";
            if (session.mode() == SessionMode::TrainingLab) {
                mode_lbl = "TRAINING LAB";
            } else if (is_online_match) {
                mode_lbl = "ONLINE MATCH";
            }
            const std::size_t st_idx =
                std::min<std::size_t>(st.stage.stage_id, sim::kStageCount - 1u);

            ui::badge_pill("EDGECASE", ui::kAccentOrange, ui::kBgVoid, &ui.fonts);
            ImGui::SameLine(0.0f, 8.0f);
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(
                ui::to_imvec4(ui::kTextPrimary),
                "%s  /  %s",
                mode_lbl,
                ui.content_meta.stage_names[st_idx].c_str());

            if (ui.frontend.show_perf_telemetry) {
                ImGui::SameLine(0.0f, 10.0f);
                ui::ScopedFont mono_f(ui.fonts.mono);
                ImGui::TextColored(
                    ui::to_imvec4(ui::kTextSecondary),
                    "F%u  |  %.0f FPS  |  0x%016llX",
                    st.frame,
                    static_cast<double>(current_fps),
                    static_cast<unsigned long long>(chk));
            }

            // Quick clickable Menu & Lab/Studio pills (hide Pause toggle while Match Results overlay is visible)
            const bool results_visible =
                session.match_result().match_over &&
                (is_online_match || !session.match_result().dismissed);
            if (!results_visible) {
                ImGui::SameLine(0.0f, 12.0f);
                if (ui::ghost_button("MENU [ESC]##TopMenuBtn", ImVec2(0.0f, 0.0f), true)) {
                    if (is_online_match) {
                        (void)toggle_online_match_menu(
                            ui.frontend, ui.show_lab_drawer, session.mode(), results_visible);
                    } else if (can_toggle_local_pause_menu(ui.frontend.screen, session.mode(), results_visible)) {
                        if (session.is_move_preview_active()) {
                            exit_move_preview(session, ui);
                        }
                        ui.frontend.pause_menu_open = !ui.frontend.pause_menu_open;
                        session.set_paused(ui.frontend.pause_menu_open);
                    }
                }
            }
            if (!is_online_match) {
#if EDGECASE_ENABLE_STUDIO
                ImGui::SameLine(0.0f, 6.0f);
                if (ui::toggle_pill("STUDIO [F1]##TopLabBtn", ui.show_lab_drawer, true)) {
                    ui.show_lab_drawer = !ui.show_lab_drawer;
                }
#else
                if (session.mode() == SessionMode::TrainingLab) {
                    ImGui::SameLine(0.0f, 6.0f);
                    if (ui::toggle_pill("LAB [F1]##TopLabBtn", ui.show_lab_drawer, true)) {
                        ui.show_lab_drawer = !ui.show_lab_drawer;
                    }
                }
#endif
            }

            // Optional Row 2 for status & netplay badges
            const bool has_mode_badge =
                is_online_match ? ui.online.waiting_for_peers
                                : (session.is_move_preview_active() || session.is_paused());
            const bool has_net_badge = is_online_match || (ui.frontend.show_perf_telemetry && session.rollback_config().enabled);
            if (has_mode_badge || has_net_badge) {
                if (is_online_match) {
                    if (ui.online.waiting_for_peers) {
                        ui::badge_pill("WAITING FOR PEERS...", ui::kAccentAmber, ui::kBgVoid, &ui.fonts);
                    }
                } else if (session.is_move_preview_active()) {
#if EDGECASE_ENABLE_STUDIO
                    const char* plbl = ui.anim_editor.active ? "ANIM STUDIO (F2 EXIT)" : "MOVE PREVIEW (F2 EXIT)";
#else
                    const char* plbl = "PREVIEW (F2 EXIT)";
#endif
                    ui::badge_pill(plbl, ui::kAccentAmber, ui::kBgVoid, &ui.fonts);
                } else if (session.is_paused()) {
                    ui::badge_pill("PAUSED", ui::kAccentAmber, ui::kBgVoid, &ui.fonts);
                }

                if (has_net_badge) {
                    if (has_mode_badge) {
                        ImGui::SameLine(0.0f, 8.0f);
                    }
                    const auto rstats = session.rollback_stats();
                    char net_txt[64]{};
                    if (is_online_match && !ui.frontend.show_perf_telemetry) {
                        std::snprintf(net_txt, sizeof(net_txt), "PING %ums", ui.online.client.ping_ms());
                    } else if (is_online_match) {
                        std::snprintf(
                            net_txt, sizeof(net_txt),
                            "ONLINE %ums RB:%llu DSYNC:%llu",
                            ui.online.client.ping_ms(),
                            static_cast<unsigned long long>(rstats.rollback_count),
                            static_cast<unsigned long long>(rstats.desync_count));
                    } else {
                        std::snprintf(
                            net_txt, sizeof(net_txt),
                            "NET %ums RB:%llu DSYNC:%llu",
                            session.rollback_config().ping_rtt_ms,
                            static_cast<unsigned long long>(rstats.rollback_count),
                            static_cast<unsigned long long>(rstats.desync_count));
                    }
                    const ui::UiColor nbg = (rstats.desync_count == 0u) ? ui::rgba_hex(0x13261Bu) : ui::kDangerBg;
                    const ui::UiColor nfg = (rstats.desync_count == 0u) ? ui::kStatusSuccess : ui::kDangerText;
                    ui::badge_pill(net_txt, nbg, nfg, &ui.fonts, true);
                }
            }

            if (ui.frontend.show_perf_telemetry) {
                if (is_online_match) {
                    ImGui::TextColored(
                        ui::to_imvec4(ui::kTextMuted),
                        "Esc/Start Match Menu  |  F1 Telemetry Drawer  |  WASD+Space/J/K/L/I or Gamepad");
                } else {
#if EDGECASE_ENABLE_STUDIO
                    ImGui::TextColored(
                        ui::to_imvec4(ui::kTextMuted),
                        "F1 Studio Drawer  |  F2 Pause  |  F3/F4 Step  |  F5 Reset  |  Esc Menu");
#else
                    ImGui::TextColored(
                        ui::to_imvec4(ui::kTextMuted),
                        "Esc Pause Menu  |  F1 Lab Tools  |  F2 Pause  |  F5 Reset");
#endif
                }
            }
        }
        ImGui::End();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(2);
    }

    // 2. Bottom-Center Kinetic Cyber-Chamfer Fighter HUD Cards (hidden while a Studio bottom timeline is active)
#if EDGECASE_ENABLE_STUDIO
    if (!ui.anim_editor.active && !ui.music_editor.active)
#endif
    {
        const uint8_t count = session.player_count();
        const bool show_overdrive = (st.stage.ultimates_enabled != 0u);
        ui::HudCardLayout hud =
            ui::compute_hud_card_layout(static_cast<int>(count), disp_w, disp_h, ui.show_lab_drawer, kDrawerW);
        if (show_overdrive) {
            hud.y_pos = std::max(64.0f, hud.y_pos - 14.0f);
        }

        for (uint8_t i = 0u; i < count && i < sim::kMaxPlayers; ++i) {
            const sim::FighterState& f = st.fighters[i];
            const uint8_t col_slot = static_cast<uint8_t>(ui.highlights.player_color_slots[i] % sim::kMaxPlayers);
            const auto acc = player_accent_color(col_slot);
            const ui::UiColor acc_col{acc[0], acc[1], acc[2], 1.0f};
            const std::size_t cid_idx =
                std::min<std::size_t>(static_cast<std::size_t>(f.character_id), sim::kCharacterCount - 1u);
            const std::string& ch_name = ui.content_meta.character_names[cid_idx];
            const HudFighterVisual vis = ui.hud_impact.visual(i);

            const float base_x = pf_x + hud.start_x + static_cast<float>(i) * (hud.card_w + hud.gap);
            const ImVec2 win_pos(
                std::clamp(base_x + vis.shake_x, pf_x + 2.0f, std::max(pf_x + 2.0f, pf_x + disp_w - hud.card_w - 2.0f)),
                std::clamp(pf_y + hud.y_pos + vis.shake_y, pf_y + 2.0f, std::max(pf_y + 2.0f, pf_y + disp_h - hud.card_h - 2.0f)));
            ImGui::SetNextWindowPos(win_pos, ImGuiCond_Always);
            ImGui::SetNextWindowSize(ImVec2(hud.card_w, hud.card_h), ImGuiCond_Always);
            ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
            ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(hud.compact ? 8.0f : 10.0f, 8.0f));
            char win_id[32]{};
            std::snprintf(win_id, sizeof(win_id), "##HudCard%u", static_cast<unsigned>(i));
            const ImGuiWindowFlags cflags =
                ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
                ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav |
                ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoInputs;
            if (ImGui::Begin(win_id, nullptr, cflags)) {
                ImDrawList* dl = ImGui::GetWindowDrawList();
                const ImVec2 p_max(win_pos.x + hud.card_w, win_pos.y + hud.card_h);

                // Chamfered obsidian HUD plate with glowing player-accent top strip & reactive hit/KO flash
                ui::UiColor card_fill = ui::kBgPanel.with_alpha(0.92f);
                ui::UiColor card_border = ui::kBorderStrong.with_alpha(0.75f);
                if (vis.hit_flash > 0.01f) {
                    const float t = std::clamp(vis.hit_flash * 0.42f, 0.0f, 0.45f);
                    card_fill = ui::UiColor{
                        card_fill.r + (1.0f - card_fill.r) * t,
                        card_fill.g + (0.92f - card_fill.g) * t,
                        card_fill.b + (0.85f - card_fill.b) * t,
                        0.96f};
                    card_border = ui::kAccentAmber;
                }
                if (vis.ko_flash > 0.01f) {
                    const float t = std::clamp(vis.ko_flash * 0.55f, 0.0f, 0.55f);
                    card_fill = ui::UiColor{
                        card_fill.r + (ui::kStatusDanger.r - card_fill.r) * t,
                        card_fill.g + (ui::kStatusDanger.g - card_fill.g) * t,
                        card_fill.b + (ui::kStatusDanger.b - card_fill.b) * t,
                        0.97f};
                    card_border = ui::kStatusDanger;
                }
                ui::draw_chamfer_panel(
                    dl,
                    win_pos, p_max,
                    card_fill, card_border,
                    10.0f, 0.0f, 10.0f, 0.0f,
                    ui::UiColor{0.0f, 0.0f, 0.0f, 0.0f}, 0.0f,
                    acc_col, 3.5f);

                // Subtle accent wash right under top accent rail
                dl->AddRectFilledMultiColor(
                    ImVec2(win_pos.x + 10.0f, win_pos.y + 3.5f),
                    ImVec2(p_max.x - 1.0f, win_pos.y + 26.0f),
                    ui::to_col32(acc_col.with_alpha(0.15f)),
                    ui::to_col32(acc_col.with_alpha(0.08f)),
                    ui::to_col32(acc_col.with_alpha(0.0f)),
                    ui::to_col32(acc_col.with_alpha(0.0f)));

                const bool is_dummy = (session.mode() == SessionMode::TrainingLab && i == 1u);
                const uint8_t slot_cpu_lv =
                    (session.mode() == SessionMode::LocalVersus) ? session.cpu_level(i) : 0u;
                const float dmg = fx_to_f(f.damage);
                char dmg_buf[16]{};
                std::snprintf(dmg_buf, sizeof(dmg_buf), "%.0f%%", static_cast<double>(dmg));

                // Top row: Player + Character label (left)
                ImGui::SetCursorPosY(7.0f);
                {
                    const bool show_online_name =
                        ui.online.presentation.use_player_names &&
                        !ui.online.presentation.player_names[i].empty();
                    ui::ScopedFont name_f(
                        (hud.compact || is_dummy || slot_cpu_lv > 0u || show_online_name)
                            ? ui.fonts.body
                            : ui.fonts.heading);
                    if (show_online_name) {
                        ImGui::TextColored(
                            ui::to_imvec4(acc_col),
                            hud.compact ? "%.10s" : "%.13s",
                            ui.online.presentation.player_names[i].c_str());
                    } else if (is_dummy || slot_cpu_lv > 0u) {
                        const std::string slot_lbl = format_local_slot_label(i, slot_cpu_lv, is_dummy);
                        ImGui::TextColored(ui::to_imvec4(acc_col), "%s", slot_lbl.c_str());
                    } else if (hud.compact) {
                        ImGui::TextColored(
                            ui::to_imvec4(acc_col), "P%u %.6s",
                            static_cast<unsigned>(i + 1u), ch_name.c_str());
                    } else {
                        ImGui::TextColored(
                            ui::to_imvec4(acc_col), "P%u %.9s",
                            static_cast<unsigned>(i + 1u), ch_name.c_str());
                    }
                }

                // Draw pop-scaled Display 28px damage % anchored cleanly right with dark shadow
                {
                    ImFont* df = (ui.fonts.display != nullptr) ? ui.fonts.display : ImGui::GetFont();
                    const float base_px = df->FontSize * io.FontGlobalScale;
                    const float pop_px = base_px * (1.0f + 0.32f * vis.pop_amount);
                    const ImVec2 dsz = df->CalcTextSizeA(pop_px, FLT_MAX, 0.0f, dmg_buf, nullptr);
                    const float rx = win_pos.x + hud.card_w - dsz.x - (hud.compact ? 8.0f : 10.0f);
                    const float ry = win_pos.y + 26.0f - (pop_px - base_px) * 0.45f;
                    dl->AddText(df, pop_px, ImVec2(rx + 1.5f, ry + 2.0f), ui::to_col32(ui::kBgVoid.with_alpha(0.85f)), dmg_buf);
                    const ImVec4 dcol = (vis.hit_flash > 0.35f) ? ui::to_imvec4(ui::kTextPrimary) : damage_color(dmg);
                    dl->AddText(df, pop_px, ImVec2(rx, ry), ImGui::ColorConvertFloat4ToU32(dcol), dmg_buf);
                }

                // Copied-ability pill badge floated cleanly above the HUD card top-left (never collides with damage % or overflows 6P compact cards)
                if (f.copied_character >= 0 &&
                    static_cast<std::size_t>(f.copied_character) < sim::kCharacterCount) {
                    const bool copied_fluxo =
                        (f.copied_character == static_cast<int8_t>(sim::CharacterId::Fluxo));
                    const std::string& copy_name =
                        ui.content_meta.character_names[static_cast<std::size_t>(f.copied_character)];
                    const FluxoBadgeStyle fx_style = fluxo_badge_style(sim::fluxo_form(f));
                    char copy_lbl[32]{};
                    if (copied_fluxo) {
                        if (hud.compact) {
                            std::snprintf(copy_lbl, sizeof(copy_lbl), "CPY:Flx(%s)", fx_style.short_tag);
                        } else {
                            std::snprintf(copy_lbl, sizeof(copy_lbl), "COPY: Fluxo (%s)", fx_style.short_tag);
                        }
                    } else if (hud.compact) {
                        std::snprintf(copy_lbl, sizeof(copy_lbl), "CPY:%.5s", copy_name.c_str());
                    } else {
                        std::snprintf(copy_lbl, sizeof(copy_lbl), "COPY: %.8s", copy_name.c_str());
                    }
                    const HudCopyBadgeRect br =
                        compute_hud_copy_badge_rect(win_pos.x, win_pos.y, hud.card_w, hud.compact);
                    ImFont* mf = (ui.fonts.mono != nullptr) ? ui.fonts.mono : ImGui::GetFont();
                    const float fpx = (hud.compact ? 11.5f : 12.5f) * io.FontGlobalScale;
                    const ImVec2 tsz = mf->CalcTextSizeA(fpx, FLT_MAX, 0.0f, copy_lbl, nullptr);
                    const float pill_x1 = copied_fluxo
                        ? std::min(win_pos.x + hud.card_w, br.x0 + std::max(br.x1 - br.x0, tsz.x + 12.0f))
                        : br.x1;
                    const ui::UiColor pill_bg = copied_fluxo
                        ? fx_style.bg
                        : ui::UiColor{0.05f, 0.16f, 0.22f, 0.94f};
                    const ui::UiColor pill_border = copied_fluxo
                        ? fx_style.accent.with_alpha(0.92f)
                        : ui::UiColor{0.36f, 0.92f, 1.0f, 0.90f};
                    const ui::UiColor pill_fg = copied_fluxo
                        ? fx_style.accent
                        : ui::UiColor{0.52f, 0.98f, 1.0f, 1.0f};
                    ImDrawList* bg_dl = ImGui::GetBackgroundDrawList();
                    const ImVec2 b0(br.x0, br.y0);
                    const ImVec2 b1(pill_x1, br.y1);
                    bg_dl->AddRectFilled(b0, b1, ui::to_col32(pill_bg), 4.0f);
                    bg_dl->AddRect(b0, b1, ui::to_col32(pill_border), 4.0f, 0, 1.2f);
                    const float tx = br.x0 + std::max(4.0f, ((pill_x1 - br.x0) - tsz.x) * 0.5f);
                    const float ty = br.y0 + std::max(1.0f, ((br.y1 - br.y0) - tsz.y) * 0.5f);
                    bg_dl->PushClipRect(b0, b1, true);
                    bg_dl->AddText(mf, fpx, ImVec2(tx, ty), ui::to_col32(pill_fg), copy_lbl);
                    bg_dl->PopClipRect();
                }

                // Compact stance pill (Fluxo HYDRO/BIO/PYRO) or POCKET / HOLSTERED / MELEE badge above top-right corner
                const sim::CharacterId eff_ns_cid =
                    sim::effective_move_character(f, sim::MoveId::NeutralSpecial, session.rules());
                const sim::SpecialBehavior eff_ns_sb =
                    session.rules().move(eff_ns_cid, sim::MoveId::NeutralSpecial).special_behavior;
                if (f.character_id == sim::CharacterId::Fluxo) {
                    const FluxoBadgeStyle fx_style = fluxo_badge_style(sim::fluxo_form(f));
                    const bool on_cd = (sim::fluxo_swap_cd(f) > 0u);
                    char stance_lbl[20]{};
                    if (on_cd && !hud.compact) {
                        std::snprintf(stance_lbl, sizeof(stance_lbl), "%s CD", fx_style.full_label);
                    } else {
                        std::snprintf(stance_lbl, sizeof(stance_lbl), "%s", fx_style.full_label);
                    }
                    const float cd_alpha = on_cd ? 0.62f : 1.0f;
                    const ui::UiColor badge_bg = fx_style.bg.with_alpha(on_cd ? 0.76f : 0.94f);
                    const ui::UiColor badge_border = fx_style.accent.with_alpha(0.92f * cd_alpha);
                    const ui::UiColor badge_fg = fx_style.accent.with_alpha(cd_alpha);
                    ImFont* mf = (ui.fonts.mono != nullptr) ? ui.fonts.mono : ImGui::GetFont();
                    const float hpx = (hud.compact ? 10.5f : 11.5f) * io.FontGlobalScale;
                    const ImVec2 hsz = mf->CalcTextSizeA(hpx, FLT_MAX, 0.0f, stance_lbl, nullptr);
                    const float bw = hsz.x + 12.0f;
                    const float bh = hsz.y + 4.0f;
                    const float bx1 = win_pos.x + hud.card_w - 4.0f;
                    const float bx0 = bx1 - bw;
                    const float by1 = win_pos.y - 3.0f;
                    const float by0 = by1 - bh;
                    ImDrawList* bg_dl = ImGui::GetBackgroundDrawList();
                    bg_dl->AddRectFilled(
                        ImVec2(bx0, by0), ImVec2(bx1, by1),
                        ui::to_col32(badge_bg), 4.0f);
                    bg_dl->AddRect(
                        ImVec2(bx0, by0), ImVec2(bx1, by1),
                        ui::to_col32(badge_border), 4.0f, 0, 1.2f);
                    bg_dl->AddText(
                        mf, hpx,
                        ImVec2(bx0 + 6.0f, by0 + 2.0f),
                        ui::to_col32(badge_fg), stance_lbl);
                } else if (f.weapon_holstered != 0u &&
                           (eff_ns_sb == sim::SpecialBehavior::PocketVault ||
                            eff_ns_sb == sim::SpecialBehavior::BlasterChargeOrMelee)) {
                    const bool is_pocket = (eff_ns_sb == sim::SpecialBehavior::PocketVault);
                    const char* badge_lbl = is_pocket ? "POCKET" : (hud.compact ? "MELEE" : "HOLSTERED");
                    const auto civic_acc = character_signature_accent(sim::CharacterId::Civic);
                    const ui::UiColor badge_accent = is_pocket
                        ? ui::UiColor{civic_acc[0], civic_acc[1], civic_acc[2], 1.0f}
                        : ui::kAccentAmber;
                    const ui::UiColor badge_bg = is_pocket
                        ? ui::UiColor{0.10f, 0.16f, 0.05f, 0.94f}
                        : ui::UiColor{0.18f, 0.14f, 0.08f, 0.94f};
                    ImFont* mf = (ui.fonts.mono != nullptr) ? ui.fonts.mono : ImGui::GetFont();
                    const float hpx = (hud.compact ? 10.5f : 11.5f) * io.FontGlobalScale;
                    const ImVec2 hsz = mf->CalcTextSizeA(hpx, FLT_MAX, 0.0f, badge_lbl, nullptr);
                    const float bw = hsz.x + 12.0f;
                    const float bh = hsz.y + 4.0f;
                    const float bx1 = win_pos.x + hud.card_w - 4.0f;
                    const float bx0 = bx1 - bw;
                    const float by1 = win_pos.y - 3.0f;
                    const float by0 = by1 - bh;
                    ImDrawList* bg_dl = ImGui::GetBackgroundDrawList();
                    bg_dl->AddRectFilled(
                        ImVec2(bx0, by0), ImVec2(bx1, by1),
                        ui::to_col32(badge_bg), 4.0f);
                    bg_dl->AddRect(
                        ImVec2(bx0, by0), ImVec2(bx1, by1),
                        ui::to_col32(badge_accent.with_alpha(0.92f)), 4.0f, 0, 1.2f);
                    bg_dl->AddText(
                        mf, hpx,
                        ImVec2(bx0 + 6.0f, by0 + 2.0f),
                        ui::to_col32(badge_accent), badge_lbl);
                }

                // Bottom-left: Vector circle stock pips OR Training Lab state readout
                ImGui::SetCursorPosY(hud.card_h - 30.0f);
                if (f.active == 0u) {
                    ui::badge_pill("OUT", ui::kDangerBg, ui::kDangerText, &ui.fonts, true);
                } else if (session.starting_stocks() == 0u) {
                    ui::ScopedFont mf(ui.fonts.mono);
                    if (is_dummy) {
                        ImGui::TextColored(ui::to_imvec4(ui::kTextMuted), "%.7s", action_state_name(f.action_state));
                    } else if (hud.compact) {
                        ImGui::TextColored(ui::to_imvec4(ui::kTextMuted), "INF %.7s", action_state_name(f.action_state));
                    } else {
                        ImGui::TextColored(ui::to_imvec4(ui::kTextMuted), "INF %.11s", action_state_name(f.action_state));
                    }
                } else {
                    const int s_cnt = std::max<int>(0, static_cast<int>(f.stocks));
                    const float pip_r = hud.compact ? 4.2f : 4.8f;
                    const float pip_step = hud.compact ? 11.5f : 13.5f;
                    const ImVec2 p0 = ImGui::GetCursorScreenPos();
                    const float py = p0.y + 8.0f;
                    if (s_cnt <= 5) {
                        for (int k = 0; k < s_cnt; ++k) {
                            const ImVec2 center(p0.x + pip_r + static_cast<float>(k) * pip_step, py);
                            dl->AddCircleFilled(center, pip_r, ui::to_col32(acc_col), 16);
                            dl->AddCircle(center, pip_r, ui::to_col32(ui::kTextPrimary.with_alpha(0.55f)), 16, 1.0f);
                        }
                    } else {
                        const ImVec2 center(p0.x + pip_r, py);
                        dl->AddCircleFilled(center, pip_r, ui::to_col32(acc_col), 16);
                        ui::ScopedFont mf(ui.fonts.mono);
                        char sbuf[16]{};
                        std::snprintf(sbuf, sizeof(sbuf), "x%d", s_cnt);
                        dl->AddText(ImVec2(center.x + pip_r + 5.0f, p0.y + 1.0f), ui::to_col32(ui::kTextPrimary), sbuf);
                    }
                }

                // Sleek rounded HydroStream / ChargePunch windup gauge stacked cleanly above Shield gauge
                const sim::SpecialBehavior own_nb =
                    sim::effective_move_def(f, sim::MoveId::NeutralSpecial, session.rules()).special_behavior;
                const bool copied_charge =
                    (f.copied_character >= 0 &&
                     static_cast<std::size_t>(f.copied_character) < sim::kCharacterCount &&
                     session.rules().move(
                         static_cast<sim::CharacterId>(f.copied_character),
                         sim::MoveId::NeutralSpecial).special_behavior == sim::SpecialBehavior::ChargePunch);
                const bool is_charge_punch =
                    (own_nb == sim::SpecialBehavior::ChargePunch || copied_charge);
                const bool is_hydro_charge =
                    (f.special_charge > 0u &&
                     f.action_state == sim::ActionState::Attack &&
                     sim::effective_move_def(f, static_cast<sim::MoveId>(f.active_move_id), session.rules())
                             .special_behavior == sim::SpecialBehavior::HydroStream &&
                     f.special_phase == 0u);
                if (is_hydro_charge || is_charge_punch) {
                    const float max_chg = is_hydro_charge ? 45.0f : 100.0f;
                    const float chg_ratio = std::clamp(static_cast<float>(f.special_charge) / max_chg, 0.0f, 1.0f);
                    const float cx0 = win_pos.x + 8.0f;
                    const float cx1 = win_pos.x + hud.card_w - 8.0f;
                    const float cy0 = win_pos.y + hud.card_h - 15.0f;
                    const float cy1 = win_pos.y + hud.card_h - 11.0f;
                    dl->AddRectFilled(ImVec2(cx0, cy0), ImVec2(cx1, cy1), ui::to_col32(ui::kBgVoid), 2.0f);
                    if (chg_ratio > 0.0f) {
                        const bool ready = (f.special_charge >= 100u);
                        const float pulse = ready ? (0.78f + 0.22f * std::sin(static_cast<float>(now_ms) * 0.015f)) : 1.0f;
                        const ui::UiColor chg_col = is_hydro_charge
                            ? ui::rgba_hex(0x00D4FFu)
                            : (ready
                                ? ui::UiColor{1.0f, 0.92f * pulse, 0.30f * pulse, 1.0f}
                                : ui::kAccentAmber);
                        dl->AddRectFilled(
                            ImVec2(cx0, cy0),
                            ImVec2(cx0 + (cx1 - cx0) * chg_ratio, cy1),
                            ui::to_col32(chg_col), 2.0f);
                    }
                }

                // Sleek rounded shield gauge flush near bottom border
                const float sh_ratio = std::clamp(fx_to_f(f.shield_hp) / fx_to_f(sim::kShieldMaxHp), 0.0f, 1.0f);
                if (f.action_state == sim::ActionState::Shield || sh_ratio < 0.99f) {
                    const float bx0 = win_pos.x + 8.0f;
                    const float bx1 = win_pos.x + hud.card_w - 8.0f;
                    const float by0 = win_pos.y + hud.card_h - 9.0f;
                    const float by1 = win_pos.y + hud.card_h - 4.0f;
                    dl->AddRectFilled(ImVec2(bx0, by0), ImVec2(bx1, by1), ui::to_col32(ui::kBgVoid), 2.5f);
                    const ui::UiColor sh_col = (sh_ratio > 0.35f) ? acc_col : ui::kStatusDanger;
                    dl->AddRectFilled(
                        ImVec2(bx0, by0),
                        ImVec2(bx0 + (bx1 - bx0) * sh_ratio, by1),
                        ui::to_col32(sh_col), 2.5f);
                }

                // Segmented Overdrive Ultimate meter bar directly underneath each fighter HUD card
                if (show_overdrive) {
                    const float od_ratio = std::clamp(static_cast<float>(f.overdrive_meter) / 1000.0f, 0.0f, 1.0f);
                    const bool od_ready = (f.overdrive_meter >= 1000u);
                    const float od_x0 = win_pos.x + 4.0f;
                    const float od_x1 = win_pos.x + hud.card_w - 4.0f;
                    const float od_y0 = win_pos.y + hud.card_h + 3.0f;
                    const float od_y1 = od_y0 + 16.0f;
                    const float pulse = 0.5f + 0.5f * std::sin(ui.ui_anim_time * 10.0f);
                    ImDrawList* bg_dl = ImGui::GetBackgroundDrawList();
                    bg_dl->AddRectFilled(
                        ImVec2(od_x0, od_y0), ImVec2(od_x1, od_y1),
                        ui::to_col32(ui::kBgVoid.with_alpha(0.92f)), 3.0f);
                    if (od_ratio > 0.0f) {
                        const ui::UiColor fill_l = od_ready
                            ? ui::UiColor{0.98f, 0.78f, 0.16f, 0.96f}
                            : ui::UiColor{0.10f, 0.58f, 0.78f, 0.92f};
                        const ui::UiColor fill_r = od_ready
                            ? ui::UiColor{0.18f, 0.95f, 0.58f, 0.96f}
                            : ui::UiColor{0.18f, 0.90f, 0.72f, 0.95f};
                        bg_dl->AddRectFilledMultiColor(
                            ImVec2(od_x0 + 1.0f, od_y0 + 1.0f),
                            ImVec2(od_x0 + 1.0f + (od_x1 - od_x0 - 2.0f) * od_ratio, od_y1 - 1.0f),
                            ui::to_col32(fill_l), ui::to_col32(fill_r),
                            ui::to_col32(fill_r), ui::to_col32(fill_l));
                    }
                    // 4 segment dividers (25% / 50% / 75%)
                    for (int seg = 1; seg < 4; ++seg) {
                        const float sx = od_x0 + (od_x1 - od_x0) * (static_cast<float>(seg) * 0.25f);
                        bg_dl->AddLine(
                            ImVec2(sx, od_y0 + 1.0f), ImVec2(sx, od_y1 - 1.0f),
                            ui::to_col32(ui::kBgVoid.with_alpha(0.75f)), 1.2f);
                    }
                    const ui::UiColor od_border = od_ready
                        ? ui::UiColor{0.98f, 0.85f + 0.15f * pulse, 0.28f + 0.35f * pulse, 1.0f}
                        : ui::kBorderStrong.with_alpha(0.80f);
                    if (od_ready) {
                        bg_dl->AddRect(
                            ImVec2(od_x0 - 1.5f, od_y0 - 1.5f), ImVec2(od_x1 + 1.5f, od_y1 + 1.5f),
                            ui::to_col32(od_border.with_alpha(0.32f + 0.28f * pulse)), 4.0f, 0, 2.5f);
                    }
                    bg_dl->AddRect(
                        ImVec2(od_x0, od_y0), ImVec2(od_x1, od_y1),
                        ui::to_col32(od_border), 3.0f, 0, od_ready ? 1.8f : 1.0f);

                    ImFont* mf = (ui.fonts.mono != nullptr) ? ui.fonts.mono : ImGui::GetFont();
                    const float mpx = (hud.compact ? 10.5f : 11.5f) * io.FontGlobalScale;
                    char od_txt[48]{};
                    if (od_ready) {
                        const bool show_bind = should_show_overdrive_binding_hint(
                            session.mode(), session.local_online_slot(), static_cast<std::size_t>(i));
                        if (show_bind) {
                            const std::size_t bind_slot =
                                resolve_effective_input_slot(session.mode(), static_cast<std::size_t>(i));
                            const bool is_gp = (input.slots()[bind_slot].kind == InputSourceKind::Gamepad);
                            const PlayerControlProfile& prof = input.controls().profiles[bind_slot];
                            const std::string atk_s = is_gp
                                                          ? gamepad_mask_compact_label(prof.gamepad.attack_mask)
                                                          : std::string(key_code_name(prof.keyboard.attack));
                            const std::string spc_s = is_gp
                                                          ? gamepad_mask_compact_label(prof.gamepad.special_mask)
                                                          : std::string(key_code_name(prof.keyboard.special));
                            std::snprintf(od_txt, sizeof(od_txt), "READY [%s+%s]", atk_s.c_str(), spc_s.c_str());
                        } else {
                            std::snprintf(od_txt, sizeof(od_txt), "READY");
                        }
                    } else {
                        const int pct = static_cast<int>(f.overdrive_meter / 10u);
                        std::snprintf(od_txt, sizeof(od_txt), "OD %d%%", pct);
                    }
                    const ImVec2 tsz = mf->CalcTextSizeA(mpx, FLT_MAX, 0.0f, od_txt, nullptr);
                    const float tx = od_x0 + std::max(4.0f, ((od_x1 - od_x0) - tsz.x) * 0.5f);
                    const float ty = od_y0 + std::max(0.5f, ((od_y1 - od_y0) - tsz.y) * 0.5f);
                    bg_dl->AddText(
                        mf, mpx, ImVec2(tx + 1.0f, ty + 1.0f),
                        ui::to_col32(ui::kBgVoid.with_alpha(0.90f)), od_txt);
                    bg_dl->AddText(
                        mf, mpx, ImVec2(tx, ty),
                        ui::to_col32(od_ready ? ui::kBgVoid : ui::kTextPrimary), od_txt);
                }
            }
            ImGui::End();
            ImGui::PopStyleVar();
            ImGui::PopStyleColor(2);
        }
    }

    // 3. Collapsible Right-Side Drawer (toggled via F1 / Esc)
    if (!ui.show_lab_drawer) {
#if EDGECASE_ENABLE_STUDIO
        if (session.mode() == SessionMode::OnlineMatch) {
            ui.music_editor.active = false;
        }
        if (ui.anim_editor.active && session.mode() != SessionMode::OnlineMatch) {
            draw_anim_editor_bottom_timeline(session, ui, disp_w, disp_h, 0.0f);
        } else if (ui.music_editor.active && session.mode() != SessionMode::OnlineMatch) {
            draw_music_editor_bottom_timeline(audio, ui, disp_w, disp_h, 0.0f);
        }
#endif
        draw_online_overlay_and_results(session, input, audio, ui, now_ms);
        vsync_changed |= draw_frontend_and_pause_overlays(session, input, audio, ui, now_ms);
        draw_countdown_overlay(session, ui);
        draw_callout_splash_overlay(ui);
        return vsync_changed;
    }

    // 3b. Locked-Down Online Match Telemetry Drawer (F1; mutually exclusive with Esc/Start Online Overlay)
    if (session.mode() == SessionMode::OnlineMatch) {
#if EDGECASE_ENABLE_STUDIO
        ui.music_editor.active = false;
#endif
        const float drawer_w = kDrawerW;
        float dr_x = 0.0f;
        float dr_y = 0.0f;
        const PresentationViewport eff_pv =
            (ui.ui_viewport.w > 0)
                ? ui.ui_viewport
                : PresentationViewport{0, 0, static_cast<int>(disp_w), static_cast<int>(disp_h),
                                       static_cast<int>(disp_w), static_cast<int>(disp_h), false, false};
        compute_right_drawer_origin(eff_pv, drawer_w, 10.0f, 10.0f, dr_x, dr_y);
        ImGui::SetNextWindowPos(ImVec2(dr_x, dr_y), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(drawer_w, std::max(200.0f, disp_h - 20.0f)), ImGuiCond_Always);
        const ImGuiWindowFlags dflags =
            ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse;
        if (ImGui::Begin("ONLINE TELEMETRY (F1)", &ui.show_lab_drawer, dflags)) {
            if (ui::begin_card("##OnlineLiveCard", "ACTIVE ONLINE MATCH", &ui.fonts)) {
                const auto& room = ui.online.client.current_room();
                ImGui::TextColored(
                    ui::to_imvec4(ui::kTextPrimary),
                    "%s", room.room_name.empty() ? "Online Room" : room.room_name.c_str());
                const auto rstats = session.rollback_stats();
                {
                    ui::ScopedFont mf(ui.fonts.mono);
                    ImGui::Text("Ping: %ums  |  Rollbacks: %llu",
                                ui.online.client.ping_ms(),
                                static_cast<unsigned long long>(rstats.rollback_count));
                    ImGui::TextColored(
                        ui::to_imvec4(rstats.desync_count == 0u ? ui::kStatusSuccess : ui::kStatusDanger),
                        "Desyncs: %llu  |  Local Slot: P%u",
                        static_cast<unsigned long long>(rstats.desync_count),
                        static_cast<unsigned>(session.local_online_slot() + 1u));
                }
                ImGui::Spacing();
                if (ui::danger_button("Leave Online Match", ImVec2(-1.0f, 30.0f))) {
                    leave_online_match_to_hub(session, ui, now_ms);
                }
            }
            ui::end_card();

            if (ui::begin_card("##OnlineDispCard", "DISPLAY & AUDIO", &ui.fonts)) {
                if (ImGui::Checkbox("VSync", &ui.vsync_enabled)) {
                    vsync_changed = true;
                }
                ImGui::Checkbox("Smooth Interp (120Hz+)", &ui.render_interpolation);
                ImGui::Checkbox("Visual FX (Particles & Trails)", &ui.vfx_enabled);
                if (ImGui::Checkbox("Controller Rumble", &input.controls_mut().rumble_enabled)) {
                    input.mark_controls_dirty();
                    if (!input.controls().rumble_enabled) {
                        input.stop_all_rumble();
                    }
                }
                ImGui::Checkbox("Show Perf Telemetry", &ui.frontend.show_perf_telemetry);
                draw_online_disp_audio_separator();
                draw_audio_controls_block(audio, ui);
            }
            ui::end_card();

            if (ui::begin_card("##OnlineCamCard", "CAMERA", &ui.fonts)) {
                ImGui::Checkbox("Manual Camera Lock", &ui.camera_cfg.manual_lock);
                if (ui.camera_cfg.manual_lock) {
                    ImGui::SliderFloat("Cam X", &ui.camera_cfg.manual_x, -20.0f, 20.0f, "%.1f");
                    ImGui::SliderFloat("Cam Y", &ui.camera_cfg.manual_y, -6.0f, 18.0f, "%.1f");
                    ImGui::SliderFloat("Zoom Z", &ui.camera_cfg.manual_z, 8.0f, 52.0f, "%.1f");
                }
            }
            ui::end_card();
        }
        ImGui::End();
        draw_online_overlay_and_results(session, input, audio, ui, now_ms);
        vsync_changed |= draw_frontend_and_pause_overlays(session, input, audio, ui, now_ms);
        draw_countdown_overlay(session, ui);
        draw_callout_splash_overlay(ui);
        return vsync_changed;
    }

#if EDGECASE_ENABLE_STUDIO
    bool moves_tab_open = false;
    bool anim_tab_open = false;
    bool music_tab_open = false;
#endif

    const float drawer_w = kDrawerW;
    float dr_x = 0.0f;
    float dr_y = 0.0f;
    const PresentationViewport eff_pv_lab =
        (ui.ui_viewport.w > 0)
            ? ui.ui_viewport
            : PresentationViewport{0, 0, static_cast<int>(disp_w), static_cast<int>(disp_h),
                                   static_cast<int>(disp_w), static_cast<int>(disp_h), false, false};
    compute_right_drawer_origin(eff_pv_lab, drawer_w, 10.0f, 10.0f, dr_x, dr_y);
    ImGui::SetNextWindowPos(ImVec2(dr_x, dr_y), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(drawer_w, std::max(200.0f, disp_h - 20.0f)), ImGuiCond_Always);

    const ImGuiWindowFlags dflags =
        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse;
#if EDGECASE_ENABLE_STUDIO
    constexpr const char* kDrawerTitle = "EDGECASE STUDIO (F1 Hide)";
#else
    constexpr const char* kDrawerTitle = "EDGECASE MENU (F1/Esc)";
#endif
    if (ImGui::Begin(kDrawerTitle, &ui.show_lab_drawer, dflags)) {
        // ---- Section 1: Session, Stage, Roster & Inputs ----
        if (ImGui::CollapsingHeader("Session & Inputs", ImGuiTreeNodeFlags_DefaultOpen)) {
            if (ui::begin_card("##SessionRosterCard", "MATCH & ROSTER", &ui.fonts)) {
                if (ui::primary_button("Play Online", ImVec2(-1.0f, 30.0f))) {
                    exit_move_preview(session, ui);
                    enter_online_screen(ui.frontend, ui.online.modal_open);
                }
                if (ui::ghost_button("Main Menu", ImVec2(-1.0f, 26.0f))) {
                    exit_move_preview(session, ui);
                    session.set_paused(false);
                    ui.frontend.pause_menu_open = false;
                    ui.show_lab_drawer = false;
                    ui.frontend.screen = FrontEndScreen::Title;
                }
                ImGui::Spacing();
                const bool is_lab = (session.mode() == SessionMode::TrainingLab);
                if (ui::toggle_pill("Training Lab (1P+Dummy)", is_lab, true)) {
                    exit_move_preview(session, ui);
                    session.set_items_mode(sim::ItemsMode::Off);
                    session.reset_match(SessionMode::TrainingLab, 2u, 0u);
                    input.configure_defaults_for_lab(false);
                }
                ImGui::SameLine(0.0f, 6.0f);
                if (ui::toggle_pill("Local 2-6P", !is_lab, true)) {
                    exit_move_preview(session, ui);
                    session.set_items_mode(ui.local_items_mode);
                    session.reset_match(
                        SessionMode::LocalVersus,
                        static_cast<uint8_t>(ui.local_player_count),
                        static_cast<uint8_t>(ui.local_stocks));
                    input.configure_defaults_for_local(static_cast<uint8_t>(ui.local_player_count));
                    sync_input_slots_to_session_cpu(input.slots(), session);
                }

                if (session.mode() == SessionMode::LocalVersus) {
                    if (ImGui::SliderInt("Players", &ui.local_player_count, 2, 6)) {
                        exit_move_preview(session, ui);
                        session.reset_match(
                            SessionMode::LocalVersus,
                            static_cast<uint8_t>(ui.local_player_count),
                            static_cast<uint8_t>(ui.local_stocks));
                        input.configure_defaults_for_local(static_cast<uint8_t>(ui.local_player_count));
                    sync_input_slots_to_session_cpu(input.slots(), session);
                    }
                    if (ImGui::SliderInt("Stocks (0=Inf)", &ui.local_stocks, 0, 9)) {
                        exit_move_preview(session, ui);
                        session.reset_match(
                            SessionMode::LocalVersus,
                            static_cast<uint8_t>(ui.local_player_count),
                            static_cast<uint8_t>(ui.local_stocks));
                    }
                }

                // Stage Picker (all 12 slots)
                int active_st = static_cast<int>(session.active_stage());
                ImGui::SetNextItemWidth(190.0f);
                if (combo_stage_slot("Stage", active_st, ui.content_meta)) {
                    exit_move_preview(session, ui);
                    session.set_stage(static_cast<sim::StageId>(active_st));
                    session.set_hazards_enabled(ui.local_hazards_enabled);
                    session.reset_match(session.mode(), session.player_count(), session.starting_stocks());
#if EDGECASE_ENABLE_STUDIO
                    ui.studio_stage_slot = active_st;
#endif
                }
                bool live_hz = (st.stage.hazards_enabled != 0u);
                if (ImGui::Checkbox("Stage Hazards##DrwHz", &live_hz)) {
                    exit_move_preview(session, ui);
                    ui.local_hazards_enabled = live_hz;
                    session.set_hazards_enabled(live_hz);
                } else {
                    ui.local_hazards_enabled = live_hz;
                }
                if (!sim::stage_has_hazards(session.rules().stage(session.active_stage()))) {
                    ImGui::SameLine(0.0f, 8.0f);
                    ImGui::TextColored(ui::to_imvec4(ui::kTextMuted), "(Pure stage)");
                }

                // Per-Player Character Pickers (P1..P6, including P2 Dummy!)
                const uint8_t pcount = session.player_count();
                for (uint8_t p = 0u; p < pcount && p < sim::kMaxPlayers; ++p) {
                    ImGui::PushID(200 + static_cast<int>(p));
                    int char_idx = static_cast<int>(session.active_roster()[p]);
                    char clbl[32]{};
                    if (session.mode() == SessionMode::TrainingLab && p == 1u) {
                        std::snprintf(clbl, sizeof(clbl), "P2 Dummy");
                    } else {
                        std::snprintf(clbl, sizeof(clbl), "P%u Fighter", static_cast<unsigned>(p + 1u));
                    }
                    ImGui::SetNextItemWidth(190.0f);
                    if (combo_character_slot(clbl, char_idx, ui.content_meta)) {
                        exit_move_preview(session, ui);
                        session.set_player_character(p, static_cast<sim::CharacterId>(char_idx));
                        session.reset_match(session.mode(), session.player_count(), session.starting_stocks());
                    }
                    uint8_t next_col = ui.frontend.local_color_slots[p];
                    bool col_changed = false;
                    char sw_id[24]{};
                    std::snprintf(sw_id, sizeof(sw_id), "DrwColP%u", static_cast<unsigned>(p));
                    ui::draw_color_swatch_row(sw_id, ui.frontend.local_color_slots[p], true, next_col, col_changed);
                    if (col_changed) {
                        ui.frontend.local_color_slots[p] = next_col;
                        sync_local_presentation_colors(session, ui);
                    }
                    ImGui::PopID();
                }
            }
            ui::end_card();

            if (ui::begin_card("##SessionInputCard", "INPUT SLOTS", &ui.fonts)) {
                ImGui::TextColored(
                    ui::to_imvec4(ui::kTextMuted),
                    "Connected Gamepads: %zu", input.connected_gamepad_count());
                for (std::size_t g = 0; g < GamepadSlotTable::kMaxSlots; ++g) {
                    if (input.is_gamepad_slot_connected(g)) {
                        ImGui::Text("  GP%zu: %s", g, input.gamepad_name(g));
                    }
                }

                const uint8_t pcount = session.player_count();
                auto& slots = input.slots();
                for (uint8_t p = 0u; p < pcount && p < sim::kMaxPlayers; ++p) {
                    ImGui::PushID(static_cast<int>(p));
                    const bool locked_dummy = (session.mode() == SessionMode::TrainingLab && p == 1u);
                    if (locked_dummy) {
                        ImGui::TextColored(ui::to_imvec4(ui::kTextMuted), "P2 Input: Training Dummy AI");
                    } else {
                        const char* src_names[] = {
                            "None", "Keyboard", "CPU",
                            "Gamepad 0", "Gamepad 1", "Gamepad 2",
                            "Gamepad 3", "Gamepad 4", "Gamepad 5",
                        };
                        int cur_idx = 0;
                        if (slots[p].kind == InputSourceKind::KeyboardP1 ||
                            slots[p].kind == InputSourceKind::KeyboardP2) {
                            cur_idx = 1;
                        } else if (slots[p].kind == InputSourceKind::Cpu) {
                            cur_idx = 2;
                        } else if (slots[p].kind == InputSourceKind::Gamepad) {
                            cur_idx = 3 + std::clamp(slots[p].gamepad_slot, 0, 5);
                        }

                        char combo_lbl[24]{};
                        std::snprintf(combo_lbl, sizeof(combo_lbl), "P%u Input", static_cast<unsigned>(p + 1u));
                        ImGui::SetNextItemWidth(120.0f);
                        if (ImGui::Combo(combo_lbl, &cur_idx, src_names, IM_ARRAYSIZE(src_names))) {
                            input.mark_slot_manually_edited(p);
                            if (cur_idx == 0) {
                                slots[p].kind = InputSourceKind::None;
                            } else if (cur_idx == 1) {
                                slots[p].kind = InputSourceKind::KeyboardP1;
                            } else if (cur_idx == 2) {
                                slots[p].kind = InputSourceKind::Cpu;
                                if (slots[p].cpu_level < sim::kMinCpuLevel || slots[p].cpu_level > sim::kMaxCpuLevel) {
                                    slots[p].cpu_level = sim::kDefaultCpuLevel;
                                }
                            } else {
                                slots[p].kind = InputSourceKind::Gamepad;
                                slots[p].gamepad_slot = cur_idx - 3;
                            }
                            input.sync_slot_tap_jump(p);
                            sync_input_slots_to_session_cpu(slots, session);
                        }
                        ImGui::SameLine();
                        if (slots[p].kind == InputSourceKind::Cpu) {
                            int lv = static_cast<int>(std::clamp<uint8_t>(
                                slots[p].cpu_level, sim::kMinCpuLevel, sim::kMaxCpuLevel));
                            ImGui::SetNextItemWidth(76.0f);
                            if (ImGui::SliderInt("##CpuLv", &lv, 1, 9, "Lv %d")) {
                                slots[p].cpu_level = static_cast<uint8_t>(lv);
                                sync_input_slots_to_session_cpu(slots, session);
                            }
                        } else {
                            input.sync_slot_tap_jump(p);
                            if (ImGui::Checkbox("TapJmp", &slots[p].tap_jump_enabled)) {
                                if (slots[p].kind == InputSourceKind::Gamepad) {
                                    input.controls_mut().profiles[p].gamepad.tap_jump =
                                        slots[p].tap_jump_enabled ? 1u : 0u;
                                    input.mark_controls_dirty();
                                } else if (slots[p].kind == InputSourceKind::KeyboardP1 ||
                                           slots[p].kind == InputSourceKind::KeyboardP2) {
                                    input.controls_mut().profiles[p].keyboard.tap_jump =
                                        slots[p].tap_jump_enabled ? 1u : 0u;
                                    input.mark_controls_dirty();
                                }
                            }
                        }
                    }
                    ImGui::PopID();
                }
            }
            ui::end_card();

            if (ui::begin_card("##SessionDisplayCard", "DISPLAY & AUDIO", &ui.fonts)) {
                if (ui::danger_button("Reset Match (F5)")) {
                    exit_move_preview(session, ui);
                    session.reset_match(session.mode(), session.player_count(), session.starting_stocks());
                }
                ImGui::SameLine();
                if (ImGui::Checkbox("VSync", &ui.vsync_enabled)) {
                    vsync_changed = true;
                }
                ImGui::Checkbox("Smooth Interp (120Hz+)", &ui.render_interpolation);
                ImGui::Checkbox("Visual FX (Particles & Trails)", &ui.vfx_enabled);
                if (ImGui::Checkbox("Controller Rumble", &input.controls_mut().rumble_enabled)) {
                    input.mark_controls_dirty();
                    if (!input.controls().rumble_enabled) {
                        input.stop_all_rumble();
                    }
                }
                ImGui::Checkbox("Show Perf Telemetry", &ui.frontend.show_perf_telemetry);
                draw_online_disp_audio_separator();
                draw_audio_controls_block(audio, ui);
            }
            ui::end_card();

#if !EDGECASE_ENABLE_STUDIO
            if (ui::begin_card("##PlayerClientVersionCard", "VERSION & UPDATES", &ui.fonts)) {
                draw_version_update_block(session, ui, "DrwUpd");
            }
            ui::end_card();
#endif
        }

#if EDGECASE_ENABLE_STUDIO
        // ---- Section 1c: Content Studio (Stage / Fighter / Moves / Animation / Music) ----
        if (ui.studio_expand_content_header) {
            ImGui::SetNextItemOpen(true, ImGuiCond_Always);
            ui.studio_expand_content_header = false;
        }
        if (ImGui::CollapsingHeader("Content Studio (Stage / Fighter / Moves / Anim / Music)")) {
            if (!ui.studio_status_msg.empty()) {
                ui::status_banner(ui.studio_status_msg);
            }

            if (ImGui::BeginTabBar("##ContentStudioTabs")) {
                // ======== STAGE TAB ========
                if (ImGui::BeginTabItem("Stage")) {
                    auto edited_storage = std::make_unique<sim::SimRules>(session.rules());
                    sim::SimRules& edited = *edited_storage;
                    bool changed = false;

                    if (ui::begin_card("##StageTargetCard", "STAGE TARGET & FILES", &ui.fonts)) {
                        ImGui::SetNextItemWidth(195.0f);
                        const bool stage_slot_changed =
                            combo_stage_slot("Stage Slot", ui.studio_stage_slot, ui.content_meta);
                        const std::size_t cur_sidx = static_cast<std::size_t>(
                            std::clamp(ui.studio_stage_slot, 0, static_cast<int>(sim::kStageCount) - 1));
                        if (stage_slot_changed && session.mode() != SessionMode::OnlineMatch) {
                            exit_move_preview(session, ui);
                            ui.studio_platform_idx = 0;
                            session.set_stage(static_cast<sim::StageId>(cur_sidx));
                            session.reset_match(session.mode(), session.player_count(), session.starting_stocks());
                        }
                        sim::StageDef& cur_st = edited.stages[cur_sidx];

                        char sname_buf[64]{};
                        std::snprintf(sname_buf, sizeof(sname_buf), "%s", ui.content_meta.stage_names[cur_sidx].c_str());
                        ImGui::SetNextItemWidth(195.0f);
                        if (ImGui::InputText("Stage Name", sname_buf, sizeof(sname_buf))) {
                            ui.content_meta.stage_names[cur_sidx] = sname_buf;
                        }

                        ImGui::SetNextItemWidth(135.0f);
                        combo_stage_slot("##CloneStageSrc", ui.studio_stage_clone_src, ui.content_meta);
                        ImGui::SameLine();
                        if (ImGui::SmallButton("Clone")) {
                            cur_st = edited.stages[static_cast<std::size_t>(ui.studio_stage_clone_src)];
                            changed = true;
                            ui.studio_status_msg = "Cloned stage slot.";
                        }
                        ImGui::SameLine();
                        if (ui::danger_button("Reset", ImVec2(0.0f, 0.0f), true)) {
                            cur_st = sim::default_rules().stages[cur_sidx];
                            ui.content_meta.stage_names[cur_sidx] = ContentMetadata::defaults().stage_names[cur_sidx];
                            changed = true;
                            ui.studio_status_msg = "Reset stage slot to defaults.";
                        }

                        if (!ui.stage_files_loaded) {
                            ui.cached_stage_files = list_json_files("data/stages");
                            ui.stage_files_loaded = true;
                        }
                        if (ui::primary_button("Save Stage JSON", ImVec2(0.0f, 0.0f), true)) {
                            const int pref = ui.studio_stage_slot;
                            std::string saved_path;
                            if (save_stage_file("data/stages", ui.content_meta.stage_names[cur_sidx], cur_st, pref, &saved_path)) {
                                ui.studio_status_msg = "Saved: " + saved_path;
                                ui.cached_stage_files = list_json_files("data/stages");
                            } else {
                                ui.studio_status_msg = "Failed to save stage JSON!";
                            }
                        }
                        ImGui::SameLine();
                        if (ImGui::SmallButton("Reload Stage") && session.mode() != SessionMode::OnlineMatch) {
                            exit_move_preview(session, ui);
                            session.set_stage(static_cast<sim::StageId>(cur_sidx));
                            session.reset_match(session.mode(), session.player_count(), session.starting_stocks());
                        }

                        if (!ui.cached_stage_files.empty()) {
                            ui.selected_stage_file_idx = std::clamp(
                                ui.selected_stage_file_idx, 0, static_cast<int>(ui.cached_stage_files.size()) - 1);
                            ImGui::SetNextItemWidth(165.0f);
                            if (ImGui::BeginCombo("##StageFileCombo", ui.cached_stage_files[static_cast<std::size_t>(ui.selected_stage_file_idx)].c_str())) {
                                for (int fi = 0; fi < static_cast<int>(ui.cached_stage_files.size()); ++fi) {
                                    const bool sel = (fi == ui.selected_stage_file_idx);
                                    if (ImGui::Selectable(ui.cached_stage_files[static_cast<std::size_t>(fi)].c_str(), sel)) {
                                        ui.selected_stage_file_idx = fi;
                                    }
                                }
                                ImGui::EndCombo();
                            }
                            ImGui::SameLine();
                            if (ImGui::SmallButton("Load##St")) {
                                const std::string fpath =
                                    "data/stages/" + ui.cached_stage_files[static_cast<std::size_t>(ui.selected_stage_file_idx)];
                                std::string lname;
                                sim::StageDef lst{};
                                int lpref = -1;
                                if (load_stage_file(fpath, lname, lst, lpref)) {
                                    cur_st = lst;
                                    ui.content_meta.stage_names[cur_sidx] = lname;
                                    changed = true;
                                    ui.studio_status_msg = "Loaded stage: " + lname;
                                } else {
                                    ui.studio_status_msg = "Failed to load stage JSON!";
                                }
                            }
                            ImGui::SameLine();
                        }
                        if (ui::ghost_button("Refresh##St", ImVec2(0.0f, 0.0f), true)) {
                            ui.cached_stage_files = list_json_files("data/stages");
                        }
                    }
                    ui::end_card();

                    const std::size_t active_sidx = static_cast<std::size_t>(
                        std::clamp(ui.studio_stage_slot, 0, static_cast<int>(sim::kStageCount) - 1));
                    sim::StageDef& edit_st = edited.stages[active_sidx];

                    if (ui::begin_card("##StageGeomCard", "GEOMETRY & PLATFORMS", &ui.fonts)) {
                        const bool is_multi_solid = (edit_st.solid_count > 0u);
                        if (is_multi_solid) {
                            ImGui::TextColored(
                                ui::to_imvec4(ui::kAccentAmber),
                                "Multi-solid sloped stage (%u blocks, envelope read-only)",
                                static_cast<unsigned>(edit_st.solid_count));
                        }
                        bool deck_edited = false;
                        ImGui::BeginDisabled(is_multi_solid);
                        deck_edited |= slider_fixed("Floor X Min", edit_st.floor_x_min, -40.0f, -2.0f, "%.2f");
                        deck_edited |= slider_fixed("Floor X Max", edit_st.floor_x_max, 2.0f, 40.0f, "%.2f");
                        deck_edited |= slider_fixed("Floor Y", edit_st.floor_y, -10.0f, 10.0f, "%.2f");
                        deck_edited |= slider_fixed("Bottom Y", edit_st.bottom_y, -20.0f, 5.0f, "%.2f");
                        ImGui::Checkbox("Auto-Sync Ledges to Deck", &ui.studio_auto_sync_ledges);
                        ImGui::EndDisabled();
                        if (!is_multi_solid && deck_edited) {
                            changed = true;
                            if (ui.studio_auto_sync_ledges) {
                                edit_st.ledges[0].grab_pos = sim::Vec2{edit_st.floor_x_min, edit_st.floor_y};
                                edit_st.ledges[0].stand_pos = sim::Vec2{edit_st.floor_x_min + sim::Fixed32::one(), edit_st.floor_y};
                                edit_st.ledges[0].facing = 1;
                                edit_st.ledges[1].grab_pos = sim::Vec2{edit_st.floor_x_max, edit_st.floor_y};
                                edit_st.ledges[1].stand_pos = sim::Vec2{edit_st.floor_x_max - sim::Fixed32::one(), edit_st.floor_y};
                                edit_st.ledges[1].facing = -1;
                            }
                        }

                        if (ImGui::TreeNode("Manual Ledges")) {
                            const std::size_t ln = std::min<std::size_t>(edit_st.ledge_count, sim::kMaxLedges);
                            for (std::size_t l = 0; l < ln; ++l) {
                                ImGui::PushID(static_cast<int>(l));
                                ImGui::Text(
                                    "Ledge #%zu (%s)",
                                    l + 1u,
                                    edit_st.ledges[l].facing >= 0 ? "Left" : "Right");
                                changed |= slider_fixed("Grab X", edit_st.ledges[l].grab_pos.x, -40.0f, 40.0f, "%.2f");
                                changed |= slider_fixed("Grab Y", edit_st.ledges[l].grab_pos.y, -15.0f, 15.0f, "%.2f");
                                changed |= slider_fixed("Stand X", edit_st.ledges[l].stand_pos.x, -40.0f, 40.0f, "%.2f");
                                changed |= slider_fixed("Stand Y", edit_st.ledges[l].stand_pos.y, -15.0f, 15.0f, "%.2f");
                                ImGui::PopID();
                            }
                            ImGui::TreePop();
                        }

                        if (ImGui::TreeNodeEx("Platforms (0-6)", ImGuiTreeNodeFlags_DefaultOpen)) {
                            if (ImGui::SmallButton("+ Add Platform") && edit_st.platform_count < sim::kMaxPlatforms) {
                                const uint8_t idx = edit_st.platform_count++;
                                edit_st.platforms[idx] = sim::PlatformDef{
                                    sim::Fixed32::from_int(-4),
                                    sim::Fixed32::from_int(4),
                                    edit_st.floor_y + sim::Fixed32::from_int(4 + static_cast<int>(idx) * 2),
                                };
                                ui.studio_platform_idx = static_cast<int>(idx);
                                changed = true;
                            }
                            ImGui::SameLine();
                            if (ui::danger_button("- Remove Platform", ImVec2(0.0f, 0.0f), true) && edit_st.platform_count > 0u) {
                                const int rm = std::clamp(ui.studio_platform_idx, 0, static_cast<int>(edit_st.platform_count) - 1);
                                for (int p = rm; p + 1 < static_cast<int>(edit_st.platform_count); ++p) {
                                    edit_st.platforms[static_cast<std::size_t>(p)] =
                                        edit_st.platforms[static_cast<std::size_t>(p + 1)];
                                }
                                --edit_st.platform_count;
                                ui.studio_platform_idx = std::max(0, static_cast<int>(edit_st.platform_count) - 1);
                                changed = true;
                            }

                            if (edit_st.platform_count > 0u) {
                                ui.studio_platform_idx = std::clamp(
                                    ui.studio_platform_idx, 0, static_cast<int>(edit_st.platform_count) - 1);
                                ImGui::SliderInt(
                                    "Select Platform",
                                    &ui.studio_platform_idx,
                                    0,
                                    static_cast<int>(edit_st.platform_count) - 1,
                                    "Platform %d");
                                sim::PlatformDef& pl = edit_st.platforms[static_cast<std::size_t>(ui.studio_platform_idx)];
                                changed |= slider_fixed("Plat X Min", pl.x_min, -35.0f, 34.0f, "%.2f");
                                changed |= slider_fixed("Plat X Max", pl.x_max, -34.0f, 35.0f, "%.2f");
                                changed |= slider_fixed("Plat Y", pl.y, -5.0f, 22.0f, "%.2f");
                                if (static_cast<int>(session.active_stage()) == ui.studio_stage_slot) {
                                    ui.highlights.selected_platform = ui.studio_platform_idx;
                                }
                            } else {
                                ImGui::TextColored(ui::to_imvec4(ui::kTextMuted), "No pass-through platforms.");
                            }
                            ImGui::TreePop();
                        }

                        if (ImGui::TreeNode("Blast Zones & Respawn")) {
                            changed |= slider_fixed("Blast X Min", edit_st.blast_x_min, -80.0f, -10.0f, "%.1f");
                            changed |= slider_fixed("Blast X Max", edit_st.blast_x_max, 10.0f, 80.0f, "%.1f");
                            changed |= slider_fixed("Blast Y Min", edit_st.blast_y_min, -60.0f, -6.0f, "%.1f");
                            changed |= slider_fixed("Blast Y Max", edit_st.blast_y_max, 12.0f, 70.0f, "%.1f");
                            changed |= slider_fixed("Respawn X", edit_st.respawn_pos.x, -30.0f, 30.0f, "%.2f");
                            changed |= slider_fixed("Respawn Y", edit_st.respawn_pos.y, 2.0f, 30.0f, "%.2f");
                            ImGui::TreePop();
                        }
                    }
                    ui::end_card();

                    if (changed) {
                        sim::sanitize_stage_def(edit_st);
                        session.set_rules(edited);
                    }
                    ImGui::EndTabItem();
                }

                // ======== FIGHTER TAB ========
                if (ImGui::BeginTabItem("Fighter")) {
                    auto edited_storage = std::make_unique<sim::SimRules>(session.rules());
                    sim::SimRules& edited = *edited_storage;
                    bool changed = false;

                    if (ui::begin_card("##FighterMetaCard", "FIGHTER TARGET & FILES", &ui.fonts)) {
                        ImGui::SetNextItemWidth(195.0f);
                        combo_character_slot("Fighter Slot", ui.studio_char_slot, ui.content_meta);
                        const std::size_t cidx = static_cast<std::size_t>(ui.studio_char_slot);
                        sim::CharacterDef& ch = edited.characters[cidx];

                        char cname_buf[64]{};
                        std::snprintf(cname_buf, sizeof(cname_buf), "%s", ui.content_meta.character_names[cidx].c_str());
                        ImGui::SetNextItemWidth(195.0f);
                        if (ImGui::InputText("Fighter Name", cname_buf, sizeof(cname_buf))) {
                            ui.content_meta.character_names[cidx] = cname_buf;
                        }

                        const char* style_names[] = {
                            "Balanced", "Rushdown", "Spacie", "Floaty", "Heavy", "Siege", "Psychic", "Architect",
                            "FluxHydro", "FluxBio", "FluxPyro"};
                        static_assert(IM_ARRAYSIZE(style_names) == static_cast<std::size_t>(sim::AnimStyle::FluxPyro) + 1u);
                        int st_int = static_cast<int>(ch.anim_style);
                        ImGui::SetNextItemWidth(160.0f);
                        if (ImGui::Combo("Anim Style", &st_int, style_names, IM_ARRAYSIZE(style_names))) {
                            ch.anim_style = static_cast<sim::AnimStyle>(st_int);
                            changed = true;
                        }

                        ImGui::SetNextItemWidth(135.0f);
                        combo_character_slot("##CloneCharSrc", ui.studio_char_clone_src, ui.content_meta);
                        ImGui::SameLine();
                        if (ImGui::SmallButton("Clone##Ch")) {
                            ch = edited.characters[static_cast<std::size_t>(ui.studio_char_clone_src)];
                            session.clone_character_anims(
                                static_cast<sim::CharacterId>(ui.studio_char_clone_src),
                                static_cast<sim::CharacterId>(cidx));
                            changed = true;
                            ui.studio_status_msg = "Cloned fighter slot (+ custom anims).";
                        }
                        ImGui::SameLine();
                        if (ui::danger_button("Reset##Ch", ImVec2(0.0f, 0.0f), true)) {
                            ch = sim::default_rules().characters[cidx];
                            ui.content_meta.character_names[cidx] = ContentMetadata::defaults().character_names[cidx];
                            auto bank = std::make_unique<sim::AnimBank>(session.anim_bank());
                            bank->characters[cidx] = sim::CharacterAnimOverrides{};
                            session.set_anim_bank(*bank);
                            changed = true;
                            ui.studio_status_msg = "Reset fighter slot & anims to defaults.";
                        }

                        ImGui::TextColored(ui::to_imvec4(ui::kTextMuted), "Copy to Custom:");
                        const int first_custom = static_cast<int>(sim::CharacterId::Custom1);
                        for (int dst = first_custom; dst < static_cast<int>(sim::kCharacterCount); ++dst) {
                            const int local_idx = dst - first_custom;
                            if (local_idx % 3 != 0) {
                                ImGui::SameLine(0.0f, 4.0f);
                            }
                            char btn_lbl[20]{};
                            std::snprintf(btn_lbl, sizeof(btn_lbl), "C%d##CopyC%d", local_idx + 1, dst);
                            if (ImGui::SmallButton(btn_lbl) && is_valid_custom_character_copy_target(dst)) {
                                edited.characters[static_cast<std::size_t>(dst)] = ch;
                                sim::sanitize_character_def(edited.characters[static_cast<std::size_t>(dst)]);
                                session.set_rules(edited);
                                session.clone_character_anims(
                                    static_cast<sim::CharacterId>(cidx),
                                    static_cast<sim::CharacterId>(dst));
                                ui.content_meta.character_names[static_cast<std::size_t>(dst)] =
                                    ui.content_meta.character_names[cidx] + " Copy";
                                ui.studio_char_slot = dst;
                                ui.studio_status_msg = "Copied fighter (+ anims) -> Custom " + std::to_string(local_idx + 1);
                            }
                        }

                        if (!ui.char_files_loaded) {
                            ui.cached_char_files = list_json_files("data/characters");
                            ui.char_files_loaded = true;
                        }
                        if (ui::primary_button("Save Fighter JSON", ImVec2(0.0f, 0.0f), true)) {
                            const int pref = ui.studio_char_slot;
                            std::string saved_path;
                            if (save_character_file(
                                    "data/characters",
                                    ui.content_meta.character_names[cidx],
                                    ch,
                                    pref,
                                    &saved_path,
                                    &session.anim_bank().characters[cidx])) {
                                ui.studio_status_msg = "Saved: " + saved_path;
                                ui.cached_char_files = list_json_files("data/characters");
                            } else {
                                ui.studio_status_msg = "Failed to save fighter JSON!";
                            }
                        }
                        ImGui::SameLine();
                        if (ImGui::SmallButton("Assign to P1")) {
                            exit_move_preview(session, ui);
                            session.set_player_character(0u, static_cast<sim::CharacterId>(cidx));
                            session.reset_match(session.mode(), session.player_count(), session.starting_stocks());
                        }

                        if (!ui.cached_char_files.empty()) {
                            ui.selected_char_file_idx = std::clamp(
                                ui.selected_char_file_idx, 0, static_cast<int>(ui.cached_char_files.size()) - 1);
                            ImGui::SetNextItemWidth(165.0f);
                            if (ImGui::BeginCombo("##CharFileCombo", ui.cached_char_files[static_cast<std::size_t>(ui.selected_char_file_idx)].c_str())) {
                                for (int fi = 0; fi < static_cast<int>(ui.cached_char_files.size()); ++fi) {
                                    const bool sel = (fi == ui.selected_char_file_idx);
                                    if (ImGui::Selectable(ui.cached_char_files[static_cast<std::size_t>(fi)].c_str(), sel)) {
                                        ui.selected_char_file_idx = fi;
                                    }
                                }
                                ImGui::EndCombo();
                            }
                            ImGui::SameLine();
                            if (ImGui::SmallButton("Load##Ch")) {
                                const std::string fpath =
                                    "data/characters/" + ui.cached_char_files[static_cast<std::size_t>(ui.selected_char_file_idx)];
                                std::string lname;
                                sim::CharacterDef lch{};
                                int lpref = -1;
                                auto loaded_anims = std::make_unique<sim::CharacterAnimOverrides>();
                                if (load_character_file(fpath, lname, lch, lpref, loaded_anims.get())) {
                                    ch = lch;
                                    ui.content_meta.character_names[cidx] = lname;
                                    auto bank = std::make_unique<sim::AnimBank>(session.anim_bank());
                                    bank->characters[cidx] = *loaded_anims;
                                    session.set_anim_bank(*bank);
                                    changed = true;
                                    ui.studio_status_msg = "Loaded fighter (+ anims): " + lname;
                                } else {
                                    ui.studio_status_msg = "Failed to load fighter JSON!";
                                }
                            }
                            ImGui::SameLine();
                        }
                        if (ui::ghost_button("Refresh##Ch", ImVec2(0.0f, 0.0f), true)) {
                            ui.cached_char_files = list_json_files("data/characters");
                        }
                    }
                    ui::end_card();

                    const std::size_t cidx = static_cast<std::size_t>(
                        std::clamp(ui.studio_char_slot, 0, static_cast<int>(sim::kCharacterCount) - 1));
                    sim::CharacterDef& ch = edited.characters[cidx];

                    if (ui::begin_card("##FighterTuningCard", "ATTRIBUTES, RIG & HURTBOXES", &ui.fonts)) {
                        if (ImGui::TreeNodeEx("Attributes (Movement / Jumps / ECB)", ImGuiTreeNodeFlags_DefaultOpen)) {
                            changed |= slider_fixed("Weight Factor", ch.weight_factor, 0.45f, 1.60f, "%.2f");
                            changed |= slider_fixed("Gravity", ch.gravity, 0.008f, 0.080f, "%.4f");
                            changed |= slider_fixed("Max Fall", ch.max_fall_speed, 0.15f, 1.00f, "%.2f");
                            changed |= slider_fixed("Fast Fall", ch.fast_fall_speed, 0.25f, 1.40f, "%.2f");
                            changed |= slider_fixed("Walk Speed", ch.walk_speed, 0.05f, 0.40f, "%.2f");
                            changed |= slider_fixed("Run Speed", ch.run_speed, 0.10f, 0.65f, "%.2f");
                            changed |= slider_fixed("Ground Accel", ch.ground_accel, 0.01f, 0.15f, "%.3f");
                            changed |= slider_fixed("Ground Friction", ch.ground_friction, 0.005f, 0.12f, "%.3f");
                            changed |= slider_fixed("Air Speed", ch.air_speed, 0.05f, 0.50f, "%.2f");
                            changed |= slider_fixed("Air Accel", ch.air_accel, 0.005f, 0.10f, "%.3f");
                            changed |= slider_fixed("Air Friction", ch.air_friction, 0.000f, 0.05f, "%.4f");
                            changed |= slider_fixed("Full Hop Vel", ch.full_hop_vel, 0.25f, 1.00f, "%.2f");
                            changed |= slider_fixed("Short Hop Vel", ch.short_hop_vel, 0.15f, 0.75f, "%.2f");
                            changed |= slider_fixed("Double Jump Vel", ch.double_jump_vel, 0.25f, 1.00f, "%.2f");
                            int jsq = static_cast<int>(ch.jumpsquat_frames);
                            if (ImGui::SliderInt("Jumpsquat (f)", &jsq, 1, 10)) {
                                ch.jumpsquat_frames = static_cast<uint8_t>(jsq);
                                changed = true;
                            }
                            int mj = static_cast<int>(ch.max_jumps);
                            if (ImGui::SliderInt("Max Jumps", &mj, 1, 8)) {
                                ch.max_jumps = static_cast<uint8_t>(mj);
                                changed = true;
                            }
                            changed |= slider_fixed("ECB Half Width", ch.ecb_half_width, 0.20f, 1.00f, "%.2f");
                            changed |= slider_fixed("ECB Height", ch.ecb_height, 0.80f, 3.00f, "%.2f");
                            changed |= slider_fixed("Ledge Off X", ch.ledge_grab_offset_x, 0.10f, 1.50f, "%.2f");
                            changed |= slider_fixed("Ledge Off Y", ch.ledge_grab_offset_y, 0.30f, 2.50f, "%.2f");
                            changed |= slider_fixed("Ledge Half W", ch.ledge_grab_half_w, 0.10f, 1.20f, "%.2f");
                            changed |= slider_fixed("Ledge Half H", ch.ledge_grab_half_h, 0.10f, 1.20f, "%.2f");
                            ImGui::TreePop();
                        }

                        if (ImGui::TreeNode("19-Bone Proportions")) {
                            ImGui::Checkbox("Mirror L <-> R", &ui.studio_mirror_bones);
                            auto sel_bone = static_cast<sim::BoneId>(
                                std::clamp(ui.studio_bone_idx, 0, static_cast<int>(sim::kBoneCount) - 1));
                            if (combo_bone_id("Bone", sel_bone)) {
                                ui.studio_bone_idx = static_cast<int>(sel_bone);
                            }
                            sim::Vec3& off = ch.rest_offsets[static_cast<std::size_t>(sel_bone)];
                            bool bone_changed = false;
                            bone_changed |= slider_fixed("Rest X", off.x, -1.0f, 1.0f, "%.3f");
                            bone_changed |= slider_fixed("Rest Y", off.y, -1.5f, 1.8f, "%.3f");
                            bone_changed |= slider_fixed("Rest Z", off.z, -1.0f, 1.0f, "%.3f");
                            if (bone_changed) {
                                changed = true;
                                if (ui.studio_mirror_bones) {
                                    const int partner = mirrored_bone_partner(sel_bone);
                                    if (partner >= 0) {
                                        ch.rest_offsets[static_cast<std::size_t>(partner)] =
                                            sim::Vec3{off.x, off.y, -off.z};
                                    }
                                }
                            }
                            ImGui::TreePop();
                        }

                        if (ImGui::TreeNode("Hurtboxes (7)")) {
                            ui.studio_hurtbox_idx = std::clamp(
                                ui.studio_hurtbox_idx, 0, static_cast<int>(sim::kMaxHurtboxes) - 1);
                            ImGui::SliderInt(
                                "Hurtbox",
                                &ui.studio_hurtbox_idx,
                                0,
                                static_cast<int>(sim::kMaxHurtboxes) - 1,
                                "Hurtbox %d");
                            sim::HurtboxDef& hb = ch.hurtboxes[static_cast<std::size_t>(ui.studio_hurtbox_idx)];
                            changed |= combo_bone_id("Attach Bone", hb.bone);
                            changed |= slider_fixed("Off X##Hb", hb.local_offset.x, -1.0f, 1.0f, "%.2f");
                            changed |= slider_fixed("Off Y##Hb", hb.local_offset.y, -1.0f, 1.0f, "%.2f");
                            changed |= slider_fixed("Off Z##Hb", hb.local_offset.z, -1.0f, 1.0f, "%.2f");
                            changed |= slider_fixed("Radius##Hb", hb.radius, 0.06f, 1.00f, "%.2f");
                            ui.highlights.selected_hurtbox = ui.studio_hurtbox_idx;
                            ImGui::TreePop();
                        }
                    }
                    ui::end_card();

                    if (changed) {
                        sim::sanitize_character_def(ch);
                        session.set_rules(edited);
                    }
                    ImGui::EndTabItem();
                }

                // ======== MOVES TAB ========
                if (ImGui::BeginTabItem("Moves")) {
                    moves_tab_open = true;
                    auto edited_storage = std::make_unique<sim::SimRules>(session.rules());
                    sim::SimRules& edited = *edited_storage;
                    bool changed = false;

                    if (ui::begin_card("##MoveTargetCard", "MOVE & ISOLATED PREVIEW", &ui.fonts)) {
                        ImGui::SetNextItemWidth(195.0f);
                        combo_character_slot("Character##Mv", ui.studio_char_slot, ui.content_meta);
                        const std::size_t cidx = static_cast<std::size_t>(ui.studio_char_slot);
                        sim::CharacterDef& ch = edited.characters[cidx];

                        ui.studio_move_idx = std::clamp(ui.studio_move_idx, 1, static_cast<int>(sim::kMoveCount) - 1);
                        ImGui::SetNextItemWidth(195.0f);
                        if (ImGui::BeginCombo("Move", move_id_name(static_cast<uint16_t>(ui.studio_move_idx)))) {
                            for (int m = 1; m < static_cast<int>(sim::kMoveCount); ++m) {
                                const bool sel = (m == ui.studio_move_idx);
                                if (ImGui::Selectable(move_id_name(static_cast<uint16_t>(m)), sel)) {
                                    ui.studio_move_idx = m;
                                    ui.studio_hitbox_idx = 0;
                                }
                                if (sel) {
                                    ImGui::SetItemDefaultFocus();
                                }
                            }
                            ImGui::EndCombo();
                        }

                        sim::MoveDef& mv = ch.moves[static_cast<std::size_t>(ui.studio_move_idx)];
                        const int max_pf = std::max<int>(1, static_cast<int>(mv.total_frames));
                        ui.studio_preview_frame = std::clamp(ui.studio_preview_frame, 0, max_pf);

                        if (ui::toggle_pill("Preview on P1", ui.studio_move_preview, true)) {
                            if (!ui.studio_move_preview) {
                                ui.pre_preview_show_hitboxes = ui.overlays.show_hitboxes;
                                ui.pre_preview_show_hurtboxes = ui.overlays.show_hurtboxes;
                                ui.overlays.show_hitboxes = true;
                                ui.overlays.show_hurtboxes = true;
                                ui.studio_move_preview = true;
                                session.begin_move_preview(
                                    static_cast<sim::CharacterId>(cidx),
                                    static_cast<sim::MoveId>(ui.studio_move_idx),
                                    static_cast<uint16_t>(ui.studio_preview_frame));
                            } else {
                                exit_move_preview(session, ui);
                            }
                        }
                        ImGui::SameLine(0.0f, 6.0f);
                        ImGui::Checkbox("Arrows", &ui.highlights.show_launch_arrows);
                        ImGui::SameLine(0.0f, 6.0f);
                        if (ui::primary_button("Save##Mv", ImVec2(0.0f, 0.0f), true)) {
                            const int pref = ui.studio_char_slot;
                            std::string saved_path;
                            if (save_character_file(
                                    "data/characters",
                                    ui.content_meta.character_names[cidx],
                                    ch,
                                    pref,
                                    &saved_path,
                                    &session.anim_bank().characters[cidx])) {
                                ui.studio_status_msg = "Saved: " + saved_path;
                                ui.cached_char_files = list_json_files("data/characters");
                            } else {
                                ui.studio_status_msg = "Failed to save fighter JSON!";
                            }
                        }

                        if (ui.studio_move_preview) {
                            ImGui::SetNextItemWidth(175.0f);
                            ImGui::SliderInt("Frame", &ui.studio_preview_frame, 0, max_pf);
                            ImGui::SameLine(0.0f, 4.0f);
                            if (ImGui::SmallButton("-1##PF")) {
                                ui.studio_preview_frame = std::max(0, ui.studio_preview_frame - 1);
                            }
                            ImGui::SameLine(0.0f, 3.0f);
                            if (ImGui::SmallButton("+1##PF")) {
                                ui.studio_preview_frame = std::min(max_pf, ui.studio_preview_frame + 1);
                            }
                        }
                    }
                    ui::end_card();

                    const std::size_t cidx = static_cast<std::size_t>(
                        std::clamp(ui.studio_char_slot, 0, static_cast<int>(sim::kCharacterCount) - 1));
                    sim::CharacterDef& ch = edited.characters[cidx];
                    sim::MoveDef& mv = ch.moves[static_cast<std::size_t>(ui.studio_move_idx)];
                    const int max_pf = std::max<int>(1, static_cast<int>(mv.total_frames));

                    if (ui::begin_card("##MoveDataCard", "TIMING, BOOST & HITBOXES", &ui.fonts)) {
                        const char* spec_labels[] = {
                            "Standard", "ChargePunch", "SeismicWave", "InhaleCopy", "Reflector",
                            "MultiHitRise", "CounterRiposte", "CommandGrabRise", "SplitDiveKick",
                            "AimableDashRise", "ArcPlungeWave", "MonolithDrop", "HelicopterSpin",
                            "DrumSlam", "ArmoredRise", "CitadelAnchor",
                            "BlasterChargeOrMelee", "PsiFlash", "PsiBurn", "PsiRocket", "PsiMagnet",
                            "PocketVault", "DroneRocket", "BalloonLift", "HoloTree",
                            "PhaseShift", "HydroStream", "HydroSlide", "HydroSpiral",
                            "SolarBurst", "BioDisc", "VineTether", "PyroFlame", "FlareBlitz", "PyroAscent"};
                        static_assert(IM_ARRAYSIZE(spec_labels) == sim::kSpecialBehaviorCount);
                        int spb = static_cast<int>(mv.special_behavior);
                        ImGui::SetNextItemWidth(195.0f);
                        if (ImGui::Combo("Special Behavior", &spb, spec_labels, IM_ARRAYSIZE(spec_labels))) {
                            const auto new_sb = static_cast<sim::SpecialBehavior>(spb);
                            if (sim::is_state_machine_special_behavior(new_sb)) {
                                sim::apply_special_behavior_preset(mv, new_sb);
                            } else {
                                mv.special_behavior = new_sb;
                            }
                            changed = true;
                        }
                        const bool state_machine_driven =
                            sim::is_state_machine_special_behavior(mv.special_behavior);
                        if (state_machine_driven) {
                            ImGui::TextColored(
                                ui::to_imvec4(ui::kAccentAmber),
                                "Driven by SpecialBehavior state machine");
                        }

                        ImGui::BeginDisabled(state_machine_driven);
                        int tot_f = static_cast<int>(mv.total_frames);
                        if (ImGui::SliderInt("Total Frames", &tot_f, 1, 120)) {
                            mv.total_frames = static_cast<uint16_t>(tot_f);
                            changed = true;
                        }
                        int lag_f = static_cast<int>(mv.landing_lag_frames);
                        if (ImGui::SliderInt("Landing Lag", &lag_f, 0, 40)) {
                            mv.landing_lag_frames = static_cast<uint16_t>(lag_f);
                            changed = true;
                        }
                        bool is_air = (mv.is_aerial != 0u);
                        if (ImGui::Checkbox("Is Aerial", &is_air)) {
                            mv.is_aerial = is_air ? 1u : 0u;
                            changed = true;
                        }
                        ImGui::SameLine();
                        bool spawns_proj = (mv.spawns_projectile != 0u);
                        if (ImGui::Checkbox("Spawns Projectile", &spawns_proj)) {
                            mv.spawns_projectile = spawns_proj ? 1u : 0u;
                            if (spawns_proj && mv.proj_speed.raw <= 0) {
                                mv.proj_speed = sim::Fixed32::from_ratio(42, 100);
                                mv.proj_lifetime = 90u;
                                mv.projectile_spawn_frame = 10u;
                            }
                            changed = true;
                        }
                        if (mv.spawns_projectile != 0u) {
                            int spf = static_cast<int>(mv.projectile_spawn_frame);
                            if (ImGui::SliderInt("Proj Spawn Frame", &spf, 1, std::max(1, static_cast<int>(mv.total_frames)))) {
                                mv.projectile_spawn_frame = static_cast<uint8_t>(spf);
                                changed = true;
                            }
                            changed |= slider_fixed("Proj Speed", mv.proj_speed, 0.05f, 1.50f, "%.2f");
                            int plife = static_cast<int>(mv.proj_lifetime);
                            if (ImGui::SliderInt("Proj Lifetime (f)", &plife, 5, 240)) {
                                mv.proj_lifetime = static_cast<uint16_t>(plife);
                                changed = true;
                            }
                        }

                        const char* boost_labels[] = {"None", "Up-B Helpless", "Lunge (No Helpless)"};
                        int bmode = static_cast<int>(mv.boost_mode);
                        ImGui::SetNextItemWidth(175.0f);
                        if (ImGui::Combo("Velocity Boost", &bmode, boost_labels, IM_ARRAYSIZE(boost_labels))) {
                            mv.boost_mode = static_cast<sim::MoveBoostMode>(bmode);
                            changed = true;
                        }
                        if (mv.boost_mode != sim::MoveBoostMode::None) {
                            int bf = static_cast<int>(mv.boost_frame);
                            if (ImGui::SliderInt("Boost Frame", &bf, 1, std::max(1, static_cast<int>(mv.total_frames)))) {
                                mv.boost_frame = static_cast<uint8_t>(bf);
                                changed = true;
                            }
                            changed |= slider_fixed("Boost Vel X", mv.boost_vel_x, -1.20f, 1.20f, "%.2f");
                            changed |= slider_fixed("Boost Vel Y", mv.boost_vel_y, -1.20f, 1.40f, "%.2f");
                        }

                        ui::section_label("HITBOXES", &ui.fonts);
                        ImGui::TextColored(
                            ui::to_imvec4(ui::kTextSecondary),
                            "%u / %zu active",
                            static_cast<unsigned>(mv.hitbox_count), sim::kMaxHitboxesPerMove);
                        ImGui::SameLine();
                        if (ImGui::SmallButton("+ Add##HB") && mv.hitbox_count < sim::kMaxHitboxesPerMove) {
                            const uint8_t idx = mv.hitbox_count++;
                            mv.hitboxes[idx] = sim::HitboxDef{
                                sim::BoneId::HandR, sim::Vec3::zero(),
                                sim::Fixed32::from_ratio(40, 100), 5u, 10u,
                                sim::Fixed32::from_int(10), sim::Fixed32::from_int(22),
                                sim::Fixed32::from_ratio(80, 100), sim::degrees_to_bam(45),
                                idx, 0u, 0u};
                            ui.studio_hitbox_idx = static_cast<int>(idx);
                            changed = true;
                        }
                        ImGui::SameLine();
                        if (ui::danger_button("- Remove##HB", ImVec2(0.0f, 0.0f), true) && mv.hitbox_count > 0u) {
                            const int rm = std::clamp(ui.studio_hitbox_idx, 0, static_cast<int>(mv.hitbox_count) - 1);
                            for (int h = rm; h + 1 < static_cast<int>(mv.hitbox_count); ++h) {
                                mv.hitboxes[static_cast<std::size_t>(h)] =
                                    mv.hitboxes[static_cast<std::size_t>(h + 1)];
                            }
                            --mv.hitbox_count;
                            ui.studio_hitbox_idx = std::max(0, static_cast<int>(mv.hitbox_count) - 1);
                            changed = true;
                        }

                        if (mv.hitbox_count > 0u) {
                            ui.studio_hitbox_idx = std::clamp(
                                ui.studio_hitbox_idx, 0, static_cast<int>(mv.hitbox_count) - 1);
                            if (mv.hitbox_count > 1u) {
                                ImGui::SliderInt("Select Hitbox", &ui.studio_hitbox_idx, 0, static_cast<int>(mv.hitbox_count) - 1, "HB %d");
                            }
                            sim::HitboxDef& hb = mv.hitboxes[static_cast<std::size_t>(ui.studio_hitbox_idx)];
                            changed |= combo_bone_id("Bone##Hit", hb.bone);
                            changed |= slider_fixed("Off X##Hit", hb.local_offset.x, -1.5f, 1.5f, "%.2f");
                            changed |= slider_fixed("Off Y##Hit", hb.local_offset.y, -1.5f, 1.5f, "%.2f");
                            changed |= slider_fixed("Off Z##Hit", hb.local_offset.z, -1.5f, 1.5f, "%.2f");
                            changed |= slider_fixed("Radius##Hit", hb.radius, 0.08f, 1.50f, "%.2f");

                            int sf = static_cast<int>(hb.start_frame);
                            int ef = static_cast<int>(hb.end_frame);
                            if (ImGui::SliderInt("Start Frame", &sf, 0, max_pf)) {
                                hb.start_frame = static_cast<uint16_t>(sf);
                                if (hb.end_frame < hb.start_frame) {
                                    hb.end_frame = hb.start_frame;
                                }
                                changed = true;
                            }
                            if (ImGui::SliderInt("End Frame", &ef, sf, max_pf)) {
                                hb.end_frame = static_cast<uint16_t>(ef);
                                changed = true;
                            }
                            changed |= slider_fixed("Damage (%)", hb.damage, 0.0f, 50.0f, "%.1f");
                            changed |= slider_fixed("KB Base", hb.kb_base, 0.0f, 120.0f, "%.1f");
                            changed |= slider_fixed("KB Scaling", hb.kb_scaling, 0.0f, 2.50f, "%.2f");

                            int ang_deg = static_cast<int>(std::lround(
                                static_cast<double>(hb.launch_angle) * 360.0 / 65536.0)) % 360;
                            if (ImGui::SliderInt("Launch Angle (deg)", &ang_deg, 0, 359)) {
                                hb.launch_angle = sim::degrees_to_bam(ang_deg);
                                changed = true;
                            }
                            int prio = static_cast<int>(hb.priority);
                            if (ImGui::SliderInt("Priority", &prio, 0, 7)) {
                                hb.priority = static_cast<uint8_t>(prio);
                                changed = true;
                            }
                            bool grab_b = (hb.is_grab != 0u);
                            if (ImGui::Checkbox("Is Grab", &grab_b)) {
                                hb.is_grab = grab_b ? 1u : 0u;
                                changed = true;
                            }
                            ImGui::SameLine();
                            bool unblk = (hb.unblockable != 0u);
                            if (ImGui::Checkbox("Unblockable", &unblk)) {
                                hb.unblockable = unblk ? 1u : 0u;
                                changed = true;
                            }
                            ui.highlights.selected_hitbox = ui.studio_hitbox_idx;
                        }
                        ImGui::EndDisabled();
                    }
                    ui::end_card();

                    if (changed) {
                        sim::sanitize_character_def(ch);
                        session.set_rules(edited);
                    }
                    if (ui.studio_move_preview) {
                        session.update_move_preview(
                            static_cast<sim::CharacterId>(cidx),
                            static_cast<sim::MoveId>(ui.studio_move_idx),
                            static_cast<uint16_t>(ui.studio_preview_frame));
                    }
                    ImGui::EndTabItem();
                }

                // ======== ANIMATION TAB (3D Keyframe & Bezier Motion Studio) ========
                if (ImGui::BeginTabItem("Animation")) {
                    anim_tab_open = true;
                    if (!ui.anim_tab_was_open && !ui.anim_editor.active) {
                        enter_anim_studio(session, ui);
                    }
                    draw_anim_editor_inspector_tab(session, ui);
                    ImGui::EndTabItem();
                }

                // ======== MUSIC TAB (Scale-Locked Adaptive Music Studio) ========
                if (ImGui::BeginTabItem("Music")) {
                    music_tab_open = true;
                    if (!ui.music_tab_was_open && !ui.music_editor.active) {
                        ui.music_editor.active = true;
                    }
                    draw_music_editor_studio_tab(audio, ui);
                    ImGui::EndTabItem();
                }

                ImGui::EndTabBar();
            }
        }

        // Auto-exit Move Preview / Animation Studio / Music Editor when user collapses Content Studio or switches tabs.
        if (ui.studio_move_preview && !moves_tab_open) {
            exit_move_preview(session, ui);
        }
        if (ui.anim_editor.active && !anim_tab_open) {
            exit_anim_studio(session, ui);
        }
        if (ui.music_editor.active && !music_tab_open) {
            ui.music_editor.active = false;
        }
        ui.anim_tab_was_open = anim_tab_open;
        ui.music_tab_was_open = music_tab_open;
#endif

        // ---- Section 1b: Controls & Rebinding (Per-Player P1..P6) ----
        if (ImGui::CollapsingHeader("Controls & Rebinding")) {
            if (ui::begin_card("##ControlsCard", "PER-PLAYER BINDINGS", &ui.fonts)) {
                draw_controls_editor_block(input, ui, &session);
            }
            ui::end_card();
        }

        // ---- Section 2: Training Dummy ----
        if (session.mode() == SessionMode::TrainingLab &&
            ImGui::CollapsingHeader("Training Dummy", ImGuiTreeNodeFlags_DefaultOpen)) {
            if (ui::begin_card("##DummyCard", nullptr, &ui.fonts)) {
                const char* beh_names[] = {
                    "Stand", "Crouch", "Full Hop", "Short Hop", "Shield", "Jab Spam", "Up-B Recover", "CPU Fight"
                };
                int beh = static_cast<int>(ui.dummy_cfg.behavior);
                if (ImGui::Combo("Behavior", &beh, beh_names, IM_ARRAYSIZE(beh_names))) {
                    ui.dummy_cfg.behavior = static_cast<DummyBehavior>(beh);
                }
                if (ui.dummy_cfg.behavior == DummyBehavior::CpuFight) {
                    ui.dummy_cfg.cpu_level = std::clamp(
                        ui.dummy_cfg.cpu_level,
                        static_cast<int>(sim::kMinCpuLevel),
                        static_cast<int>(sim::kMaxCpuLevel));
                    ImGui::SliderInt("CPU Level", &ui.dummy_cfg.cpu_level, 1, 9, "Lv %d");
                }

                const char* di_names[] = {"Neutral", "Toward Center", "Away From Center", "Up", "Down"};
                int di = static_cast<int>(ui.dummy_cfg.di_mode);
                if (ImGui::Combo("DI / SDI Mode", &di, di_names, IM_ARRAYSIZE(di_names))) {
                    ui.dummy_cfg.di_mode = static_cast<DummyDIMode>(di);
                }
                if (ui.dummy_cfg.behavior == DummyBehavior::CpuFight && ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("Neutral lets the CPU use its own level-scaled DI; other directions override DI for combo labbing.");
                }

                const char* dmg_names[] = {"Normal", "Auto-Reset (45f)", "Locked %"};
                int dm = static_cast<int>(ui.dummy_cfg.damage_mode);
                if (ImGui::Combo("Damage Mode", &dm, dmg_names, IM_ARRAYSIZE(dmg_names))) {
                    ui.dummy_cfg.damage_mode = static_cast<DummyDamageMode>(dm);
                }
                ImGui::SliderInt("Reset %", &ui.dummy_cfg.reset_damage_percent, 0, 200);
                if (session.is_damage_override_suspended()) {
                    ImGui::TextColored(
                        ui::to_imvec4(ui::kAccentAmber),
                        "Auto-Reset/Locked paused in Rollback Stress");
                }
                if (ImGui::Button("Reset Dummy Position & %")) {
                    session.reset_dummy(1u, sim::Fixed32::from_int(ui.dummy_cfg.reset_damage_percent));
                }
            }
            ui::end_card();
        }

        // ---- Section 2b: Items Spawner (Training Lab; available in both Studio and Player builds!) ----
        if (session.mode() == SessionMode::TrainingLab &&
            ImGui::CollapsingHeader("Items", ImGuiTreeNodeFlags_DefaultOpen)) {
            if (ui::begin_card("##ItemsLabCard", nullptr, &ui.fonts)) {
                const char* im_names[] = {"Off", "Low", "Med", "High"};
                int im_idx = static_cast<int>(std::min<uint8_t>(st.stage.items_mode, sim::kItemsModeCount - 1u));
                ImGui::SetNextItemWidth(130.0f);
                if (ImGui::Combo("Auto Spawn##LabItemsMode", &im_idx, im_names, IM_ARRAYSIZE(im_names))) {
                    session.set_items_mode(static_cast<sim::ItemsMode>(im_idx));
                }
                int active_item_cnt = 0;
                for (const sim::ItemState& it : st.items) {
                    if (it.kind != sim::ItemKind::None && it.phase != sim::ItemPhase::Inactive) {
                        ++active_item_cnt;
                    }
                }
                ImGui::SameLine(0.0f, 10.0f);
                {
                    ui::ScopedFont mf(ui.fonts.mono);
                    ImGui::TextColored(ui::to_imvec4(ui::kTextMuted), "%d / %zu", active_item_cnt, sim::kMaxItems);
                }

                ImGui::Spacing();
                struct SpawnBtnDef {
                    const char* label;
                    sim::ItemKind kind;
                };
                static constexpr std::array<SpawnBtnDef, 8> kLabSpawnBtns = {{
                    {"Data Crate", sim::ItemKind::DataCrate},
                    {"Prism Blade", sim::ItemKind::PrismBlade},
                    {"Arc Blaster", sim::ItemKind::ArcBlaster},
                    {"Pulse Mine", sim::ItemKind::PulseMine},
                    {"Void Bomb", sim::ItemKind::VoidBomb},
                    {"Mend Core", sim::ItemKind::MendCore},
                    {"Overclock", sim::ItemKind::OverclockShard},
                    {"Singularity", sim::ItemKind::SingularityCore},
                }};
                const float btn_w = std::floor((ImGui::GetContentRegionAvail().x - 6.0f) * 0.5f);
                for (std::size_t bi = 0u; bi < kLabSpawnBtns.size(); ++bi) {
                    if ((bi & 1u) != 0u) {
                        ImGui::SameLine(0.0f, 6.0f);
                    }
                    char id_lbl[48]{};
                    std::snprintf(id_lbl, sizeof(id_lbl), "%s##LabSpn%zu", kLabSpawnBtns[bi].label, bi);
                    if (ImGui::Button(id_lbl, ImVec2(btn_w, 0.0f))) {
                        exit_move_preview(session, ui);
                        (void)session.spawn_lab_item(kLabSpawnBtns[bi].kind);
                    }
                }
                ImGui::Spacing();
                if (ui::danger_button("Clear Items##LabClrItems", ImVec2(-1.0f, 0.0f))) {
                    exit_move_preview(session, ui);
                    session.clear_lab_items();
                }
            }
            ui::end_card();
        }

        // ---- Section 3: Timeline & Rewind (600 frames) ----
        if (ImGui::CollapsingHeader("Timeline & Rewind (10s)", ImGuiTreeNodeFlags_DefaultOpen)) {
            if (ui::begin_card("##RewindCard", nullptr, &ui.fonts)) {
                if (ui::toggle_pill(session.is_paused() ? "Resume (F2)" : "Pause (F2)", session.is_paused(), false)) {
                    if (session.is_move_preview_active()) {
                        exit_move_preview(session, ui);
                    } else {
                        session.set_paused(!session.is_paused());
                    }
                }
                ImGui::SameLine();
                if (ImGui::Button("-1f (F4)")) {
                    request_step_back = true;
                }
                ImGui::SameLine();
                if (ImGui::Button("+1f (F3)")) {
                    request_step_forward = true;
                }

                const int max_off = session.history_count() > 0u
                                        ? static_cast<int>(session.history_count() - 1u)
                                        : 0;
                int cur_off = static_cast<int>(session.history_cursor());
                char scrub_fmt[64]{};
                std::snprintf(
                    scrub_fmt, sizeof(scrub_fmt), "Frame %u (%%d / %d)",
                    st.frame, max_off);
                if (ImGui::SliderInt("Scrub", &cur_off, 0, max_off, scrub_fmt)) {
                    exit_move_preview(session, ui);
                    session.set_paused(true);
                    session.scrub_to_offset(static_cast<std::size_t>(cur_off));
                }
            }
            ui::end_card();
        }

        // ---- Section 4: Overlays & Camera ----
        if (ImGui::CollapsingHeader("Overlays & Camera", ImGuiTreeNodeFlags_DefaultOpen)) {
            if (ui::begin_card("##OverlaysCard", nullptr, &ui.fonts)) {
                ImGui::Checkbox("Hitboxes (Red/Purple)", &ui.overlays.show_hitboxes);
                ImGui::Checkbox("Hurtboxes (Green/Cyan)", &ui.overlays.show_hurtboxes);
                ImGui::Checkbox("19-Bone Skeleton", &ui.overlays.show_bones);
                ImGui::Checkbox("ECB & Ledge Snapbox", &ui.overlays.show_ecb_and_ledge);
                ImGui::Checkbox("Velocity & KB Vectors", &ui.overlays.show_velocity_vectors);
                ImGui::Checkbox("Blast Zones Perimeter", &ui.overlays.show_blast_zones);
                ImGui::Checkbox("Hitbox Launch Arrows", &ui.highlights.show_launch_arrows);
                ui::section_label("CAMERA", &ui.fonts);
                ImGui::Checkbox("Manual Camera Lock", &ui.camera_cfg.manual_lock);
                if (ui.camera_cfg.manual_lock) {
                    ImGui::SliderFloat("Cam X", &ui.camera_cfg.manual_x, -20.0f, 20.0f, "%.1f");
                    ImGui::SliderFloat("Cam Y", &ui.camera_cfg.manual_y, -6.0f, 18.0f, "%.1f");
                    ImGui::SliderFloat("Zoom Z", &ui.camera_cfg.manual_z, 8.0f, 52.0f, "%.1f");
                }
            }
            ui::end_card();
        }

#if EDGECASE_ENABLE_STUDIO
        // ---- Section 5: Live Physics Tuning (SimRules) ----
        if (ImGui::CollapsingHeader("Live Physics Tuning")) {
            auto edited_storage = std::make_unique<sim::SimRules>(session.rules());
            sim::SimRules& edited = *edited_storage;
            bool changed = false;
            const std::size_t p1_cid = static_cast<std::size_t>(session.active_roster()[0]);

            if (ui::begin_card("##PhysicsCard", "SIMRULES TUNING", &ui.fonts)) {
                if (ImGui::TreeNodeEx("Modernized Mechanics", ImGuiTreeNodeFlags_DefaultOpen)) {
                    bool ad_en = (edited.physics.air_dodge_enabled != 0u);
                    if (ImGui::Checkbox("Directional Air Dodge & Wavedash", &ad_en)) {
                        edited.physics.air_dodge_enabled = ad_en ? 1u : 0u;
                        changed = true;
                    }
                    bool ad_hlp = (edited.physics.air_dodge_helpless != 0u);
                    if (ImGui::Checkbox("Air Dodge Helpless", &ad_hlp)) {
                        edited.physics.air_dodge_helpless = ad_hlp ? 1u : 0u;
                        changed = true;
                    }
                    bool lc_en = (edited.physics.l_cancel_enabled != 0u);
                    if (ImGui::Checkbox("L-Cancel / Z-Cancel (50% Lag)", &lc_en)) {
                        edited.physics.l_cancel_enabled = lc_en ? 1u : 0u;
                        changed = true;
                    }
                    bool tc_en = (edited.physics.teching_enabled != 0u);
                    if (ImGui::Checkbox("Ground Teching (In-Place / Roll)", &tc_en)) {
                        edited.physics.teching_enabled = tc_en ? 1u : 0u;
                        changed = true;
                    }
                    ImGui::TreePop();
                }

                if (ImGui::TreeNodeEx("Combat / KB / DI", ImGuiTreeNodeFlags_DefaultOpen)) {
                    changed |= slider_fixed("KB->Vel Scale", edited.physics.kb_to_vel_scale, 0.001f, 0.020f, "%.4f");
                    changed |= slider_fixed("Launch Decay/f", edited.physics.launch_decay_per_frame, 0.001f, 0.030f, "%.4f");
                    changed |= slider_fixed("Hitstun Mult", edited.physics.hitstun_multiplier, 0.10f, 1.00f, "%.3f");
                    changed |= slider_fixed("Hitlag Scale", edited.physics.hitlag_scale, 0.00f, 2.50f, "%.2f");
                    changed |= slider_fixed("Hitlag SDI Dist", edited.physics.sdi_distance, 0.00f, 1.00f, "%.2f");

                    int di_deg = static_cast<int>(std::lround(
                        static_cast<double>(edited.physics.di_max_angle) * 360.0 / 65536.0));
                    if (ImGui::SliderInt("Traj DI Deg (0=Off)", &di_deg, 0, 35)) {
                        edited.physics.di_max_angle = sim::degrees_to_bam(di_deg);
                        changed = true;
                    }

                    changed |= slider_fixed("Crouch Cancel", edited.physics.crouch_cancel_ratio, 0.25f, 1.00f, "%.2f");
                    changed |= slider_fixed("Tumble KB", edited.physics.tumble_kb_threshold, 10.0f, 120.0f, "%.1f");
                    changed |= slider_fixed("Shield Drain/f", edited.physics.shield_drain_per_frame, 0.01f, 0.50f, "%.3f");
                    changed |= slider_fixed("Shield Regen/f", edited.physics.shield_regen_per_frame, 0.01f, 0.40f, "%.3f");
                    ImGui::TreePop();
                }

                char move_hdr[80]{};
                std::snprintf(
                    move_hdr, sizeof(move_hdr),
                    "P1 (%s) Movement & Jumps",
                    ui.content_meta.character_names[p1_cid].c_str());
                if (ImGui::TreeNode(move_hdr)) {
                    sim::CharacterDef& ch = edited.characters[p1_cid];
                    changed |= slider_fixed("Weight Factor", ch.weight_factor, 0.50f, 1.60f, "%.2f");
                    changed |= slider_fixed("Gravity", ch.gravity, 0.005f, 0.080f, "%.4f");
                    changed |= slider_fixed("Max Fall", ch.max_fall_speed, 0.15f, 1.00f, "%.2f");
                    changed |= slider_fixed("Fast Fall", ch.fast_fall_speed, 0.25f, 1.40f, "%.2f");
                    changed |= slider_fixed("Walk Speed", ch.walk_speed, 0.05f, 0.40f, "%.2f");
                    changed |= slider_fixed("Run Speed", ch.run_speed, 0.10f, 0.65f, "%.2f");
                    changed |= slider_fixed("Ground Accel", ch.ground_accel, 0.01f, 0.15f, "%.3f");
                    changed |= slider_fixed("Ground Friction", ch.ground_friction, 0.005f, 0.12f, "%.3f");
                    changed |= slider_fixed("Air Speed", ch.air_speed, 0.05f, 0.50f, "%.2f");
                    changed |= slider_fixed("Air Accel", ch.air_accel, 0.005f, 0.10f, "%.3f");
                    changed |= slider_fixed("Air Friction", ch.air_friction, 0.000f, 0.05f, "%.4f");
                    changed |= slider_fixed("Full Hop Vel", ch.full_hop_vel, 0.25f, 1.00f, "%.2f");
                    changed |= slider_fixed("Short Hop Vel", ch.short_hop_vel, 0.15f, 0.75f, "%.2f");
                    changed |= slider_fixed("Double Jump Vel", ch.double_jump_vel, 0.25f, 1.00f, "%.2f");

                    int jsq = static_cast<int>(ch.jumpsquat_frames);
                    if (ImGui::SliderInt("Jumpsquat (f)", &jsq, 1, 8)) {
                        ch.jumpsquat_frames = static_cast<uint8_t>(jsq);
                        changed = true;
                    }
                    int mj = static_cast<int>(ch.max_jumps);
                    if (ImGui::SliderInt("Max Jumps", &mj, 1, 8)) {
                        ch.max_jumps = static_cast<uint8_t>(mj);
                        changed = true;
                    }
                    ImGui::TreePop();
                }

                if (ImGui::TreeNode("P1 Ledge Snapbox")) {
                    sim::CharacterDef& ch = edited.characters[p1_cid];
                    changed |= slider_fixed("Ledge Offset X", ch.ledge_grab_offset_x, 0.0f, 1.50f, "%.2f");
                    changed |= slider_fixed("Ledge Offset Y", ch.ledge_grab_offset_y, 0.2f, 2.20f, "%.2f");
                    changed |= slider_fixed("Ledge Half W", ch.ledge_grab_half_w, 0.1f, 1.20f, "%.2f");
                    changed |= slider_fixed("Ledge Half H", ch.ledge_grab_half_h, 0.1f, 1.20f, "%.2f");
                    ImGui::TreePop();
                }

                ImGui::Spacing();
                if (ui::danger_button("Reset All Rules to Defaults")) {
                    edited = sim::default_rules();
                    ui.content_meta = ContentMetadata::defaults();
                    auto empty_bank = std::make_unique<sim::AnimBank>();
                    session.set_anim_bank(*empty_bank);
                    changed = true;
                }
                {
                    ui::ScopedFont mf(ui.fonts.mono);
                    ImGui::TextColored(
                        ui::to_imvec4(ui::kTextMuted),
                        "Rules CHK: 0x%016llX",
                        static_cast<unsigned long long>(sim::checksum_rules(edited)));
                }
            }
            ui::end_card();

            if (changed) {
                sim::sanitize_character_def(edited.characters[p1_cid]);
                session.set_rules(edited);
            }
        }
#endif

        // ---- Section 6: Live Fighter Telemetry ----
        if (ImGui::CollapsingHeader("Live Fighter Telemetry")) {
            if (ui::begin_card("##TelemetryCard", nullptr, &ui.fonts)) {
                const int max_p = std::max(0, static_cast<int>(session.player_count()) - 1);
                ui.selected_telemetry_player = std::clamp(ui.selected_telemetry_player, 0, max_p);
                ImGui::SliderInt("Inspect Player", &ui.selected_telemetry_player, 0, max_p, "P%d");
                const sim::FighterState& f = st.fighters[static_cast<std::size_t>(ui.selected_telemetry_player)];
                const std::size_t cid_idx =
                    std::min<std::size_t>(static_cast<std::size_t>(f.character_id), sim::kCharacterCount - 1u);
                {
                    ui::ScopedFont mf(ui.fonts.mono);
                    ImGui::Text("Fighter: %s (%s)",
                                ui.content_meta.character_names[cid_idx].c_str(),
                                anim_style_name(sim::effective_character_def(f, session.rules()).anim_style));
                    ImGui::Text("State:   %s (f=%u)", action_state_name(f.action_state), f.state_frame);
                    if (f.action_state == sim::ActionState::LedgeClimb) {
                        ImGui::Text("Move:    Ledge #%u", static_cast<unsigned>(f.active_move_id + 1u));
                    } else if (f.action_state == sim::ActionState::Attack ||
                               f.action_state == sim::ActionState::LedgeAttack ||
                               f.action_state == sim::ActionState::Grab ||
                               f.action_state == sim::ActionState::Landing ||
                               f.action_state == sim::ActionState::SpecialCharge) {
                        ImGui::Text("Move:    %s", move_id_name(f.active_move_id));
                    } else {
                        ImGui::Text("Move:    None");
                    }
                    const char* copy_lbl =
                        (f.copied_character >= 0 &&
                         static_cast<std::size_t>(f.copied_character) < sim::kCharacterCount)
                            ? ui.content_meta.character_names[static_cast<std::size_t>(f.copied_character)].c_str()
                            : "None";
                    ImGui::Text("Special: chg=%u%% rel=%u%% copy=%s",
                                static_cast<unsigned>(f.special_charge),
                                static_cast<unsigned>(f.release_charge),
                                copy_lbl);
                    ImGui::Text("Pos:     (%.3f, %.3f) %s",
                                static_cast<double>(fx_to_f(f.pos.x)),
                                static_cast<double>(fx_to_f(f.pos.y)),
                                f.grounded ? "GND" : "AIR");
                    ImGui::Text("Vel:     (%.3f, %.3f)",
                                static_cast<double>(fx_to_f(f.vel.x)),
                                static_cast<double>(fx_to_f(f.vel.y)));
                    ImGui::Text("KB:      (%.3f, %.3f)",
                                static_cast<double>(fx_to_f(f.knockback_vel.x)),
                                static_cast<double>(fx_to_f(f.knockback_vel.y)));
                    ImGui::Text("Dmg: %.1f%%  |  Shield: %.1f",
                                static_cast<double>(fx_to_f(f.damage)),
                                static_cast<double>(fx_to_f(f.shield_hp)));
                    ImGui::TextColored(
                        ui::to_imvec4(ui::kTextSecondary),
                        "Hitstun:%u  Hitlag:%u  Invuln:%u  Jumps:%u",
                        f.hitstun_frames, f.hitlag_frames, f.invuln_frames, f.jumps_remaining);
                }
            }
            ui::end_card();
        }

#if EDGECASE_ENABLE_STUDIO
        // ---- Section 7: Rollback Latency Simulator ----
        if (ImGui::CollapsingHeader("Rollback Latency Simulator")) {
            if (ui::begin_card("##RollbackCard", "NETPLAY STRESS", &ui.fonts)) {
                RollbackSimConfig rb = session.rollback_config();
                bool rb_changed = false;

                rb_changed |= ImGui::Checkbox("Enable Rollback Stress Mode", &rb.enabled);

                int ping_rtt = static_cast<int>(rb.ping_rtt_ms);
                if (ImGui::SliderInt("Ping RTT (ms)", &ping_rtt, 0, 240)) {
                    rb.ping_rtt_ms = static_cast<uint32_t>(ping_rtt);
                    rb_changed = true;
                }
                int jit = static_cast<int>(rb.jitter_ms);
                if (ImGui::SliderInt("One-Way Jitter (ms)", &jit, 0, 30)) {
                    rb.jitter_ms = static_cast<uint32_t>(jit);
                    rb_changed = true;
                }
                int drop = static_cast<int>(rb.packet_drop_percent);
                if (ImGui::SliderInt("Packet Loss (%)", &drop, 0, 15)) {
                    rb.packet_drop_percent = static_cast<uint32_t>(drop);
                    rb_changed = true;
                }
                int delay = static_cast<int>(rb.input_delay);
                if (ImGui::SliderInt("Input Delay (f)", &delay, 0, 4)) {
                    rb.input_delay = static_cast<uint32_t>(delay);
                    rb_changed = true;
                }
                if (rb_changed) {
                    ui.rollback_cfg = rb;
                    session.set_rollback_config(rb);
                }

                if (ImGui::Button("Force 6-Frame Spike")) {
                    session.trigger_rollback_spike(6u);
                }
                ImGui::SameLine();
                if (ui::ghost_button("Clear Net Stats")) {
                    session.clear_rollback_stats();
                }

                const net::RollbackStats stats = session.rollback_stats();
                {
                    ui::ScopedFont mf(ui.fonts.mono);
                    ImGui::Text("Rollbacks: %llu | Resim: %llu | Max: %u",
                                static_cast<unsigned long long>(stats.rollback_count),
                                static_cast<unsigned long long>(stats.frames_resimulated),
                                stats.max_rollback_depth);
                    ImGui::Text("Stalls: %llu | Tx:%llu Rx:%llu",
                                static_cast<unsigned long long>(stats.stall_frames),
                                static_cast<unsigned long long>(stats.packets_sent),
                                static_cast<unsigned long long>(stats.packets_received));
                    const ui::UiColor dcol = (stats.desync_count == 0u) ? ui::kStatusSuccess : ui::kStatusDanger;
                    ImGui::TextColored(
                        ui::to_imvec4(dcol), "Desyncs: %llu",
                        static_cast<unsigned long long>(stats.desync_count));
                }
            }
            ui::end_card();
        }
#endif
    }
    ImGui::End();

#if EDGECASE_ENABLE_STUDIO
    if (ui.anim_editor.active) {
        draw_anim_editor_bottom_timeline(session, ui, disp_w, disp_h, drawer_w);
    } else if (ui.music_editor.active) {
        draw_music_editor_bottom_timeline(audio, ui, disp_w, disp_h, drawer_w);
    }
#endif

    draw_online_overlay_and_results(session, input, audio, ui, now_ms);
    vsync_changed |= draw_frontend_and_pause_overlays(session, input, audio, ui, now_ms);
    draw_countdown_overlay(session, ui);
    draw_callout_splash_overlay(ui);

    return vsync_changed;
}

}  // namespace edgecase::app

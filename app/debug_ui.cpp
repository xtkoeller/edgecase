#include "app/debug_ui.hpp"

#include "sim/moves.hpp"
#include "sim/sim.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace edgecase::app {

namespace {

[[nodiscard]] float fx_to_f(sim::Fixed32 f) noexcept {
    return static_cast<float>(f.raw) / 65536.0f;
}

[[nodiscard]] sim::Fixed32 f_to_fx(float v) noexcept {
    const double scaled = static_cast<double>(v) * 65536.0;
    const double clamped = std::clamp(scaled, -2147483647.0, 2147483647.0);
    return sim::Fixed32::from_raw(static_cast<int32_t>(std::llround(clamped)));
}

[[nodiscard]] bool slider_fixed(const char* label, sim::Fixed32& val, float v_min, float v_max, const char* fmt = "%.3f") {
    float f = fx_to_f(val);
    if (ImGui::SliderFloat(label, &f, v_min, v_max, fmt)) {
        val = f_to_fx(f);
        return true;
    }
    return false;
}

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
        case sim::MoveId::ForwardSmash: return "FSmash";
        case sim::MoveId::UpSmash: return "USmash";
        case sim::MoveId::DownSmash: return "DSmash";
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
        default: return "Unknown";
    }
}

[[nodiscard]] ImVec4 damage_color(float pct) noexcept {
    if (pct >= 100.0f) {
        return ImVec4(0.98f, 0.28f, 0.30f, 1.0f);
    }
    if (pct >= 50.0f) {
        return ImVec4(0.98f, 0.75f, 0.20f, 1.0f);
    }
    return ImVec4(0.95f, 0.98f, 1.0f, 1.0f);
}

}  // namespace

void apply_telemetry_imgui_style() noexcept {
    ImGui::StyleColorsDark();
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding = 5.0f;
    s.FrameRounding = 3.0f;
    s.GrabRounding = 3.0f;
    s.WindowBorderSize = 1.0f;
    s.FrameBorderSize = 1.0f;
    s.WindowPadding = ImVec2(10.0f, 8.0f);
    s.ItemSpacing = ImVec2(8.0f, 5.0f);

    ImVec4* c = s.Colors;
    c[ImGuiCol_WindowBg] = ImVec4(0.043f, 0.071f, 0.125f, 0.90f);
    c[ImGuiCol_Border] = ImVec4(0.14f, 0.24f, 0.36f, 0.85f);
    c[ImGuiCol_Header] = ImVec4(0.09f, 0.21f, 0.31f, 0.85f);
    c[ImGuiCol_HeaderHovered] = ImVec4(0.13f, 0.34f, 0.48f, 0.95f);
    c[ImGuiCol_HeaderActive] = ImVec4(0.13f, 0.48f, 0.62f, 1.0f);
    c[ImGuiCol_FrameBg] = ImVec4(0.07f, 0.12f, 0.20f, 0.90f);
    c[ImGuiCol_FrameBgHovered] = ImVec4(0.11f, 0.20f, 0.32f, 0.95f);
    c[ImGuiCol_SliderGrab] = ImVec4(0.13f, 0.83f, 0.93f, 0.90f);
    c[ImGuiCol_SliderGrabActive] = ImVec4(0.40f, 0.92f, 0.99f, 1.0f);
    c[ImGuiCol_CheckMark] = ImVec4(0.13f, 0.83f, 0.93f, 1.0f);
    c[ImGuiCol_Button] = ImVec4(0.10f, 0.22f, 0.33f, 0.90f);
    c[ImGuiCol_ButtonHovered] = ImVec4(0.14f, 0.36f, 0.50f, 1.0f);
    c[ImGuiCol_ButtonActive] = ImVec4(0.13f, 0.52f, 0.68f, 1.0f);
    c[ImGuiCol_TitleBg] = ImVec4(0.04f, 0.08f, 0.14f, 0.95f);
    c[ImGuiCol_TitleBgActive] = ImVec4(0.07f, 0.16f, 0.26f, 0.98f);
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
    const sim::GameState& st = session.state();
    const uint64_t chk = sim::checksum(st);
    const ImGuiIO& io = ImGui::GetIO();
    const float disp_w = io.DisplaySize.x;
    const float disp_h = io.DisplaySize.y;

    // 1. Top-Left Minimal Telemetry Strip (always visible)
    {
        ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Always);
        ImGui::SetNextWindowBgAlpha(0.76f);
        const ImGuiWindowFlags flags =
            ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
            ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
            ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove;
        if (ImGui::Begin("##EdgecaseTopStrip", nullptr, flags)) {
            const char* mode_lbl =
                (session.mode() == SessionMode::TrainingLab) ? "TRAINING LAB" : "LOCAL VERSUS";
            ImGui::TextColored(ImVec4(0.22f, 0.86f, 0.96f, 1.0f), "EDGECASE // %s", mode_lbl);
            ImGui::SameLine();
            ImGui::Text("| FRAME %u | %.1f FPS | CHK 0x%016llX",
                        st.frame,
                        static_cast<double>(current_fps),
                        static_cast<unsigned long long>(chk));
            if (session.is_paused()) {
                ImGui::SameLine();
                ImGui::TextColored(ImVec4(0.98f, 0.75f, 0.18f, 1.0f), "[PAUSED]");
            }
            if (session.rollback_config().enabled) {
                const auto rstats = session.rollback_stats();
                ImGui::SameLine();
                const ImVec4 ncol = (rstats.desync_count == 0u)
                                        ? ImVec4(0.25f, 0.90f, 0.45f, 1.0f)
                                        : ImVec4(1.0f, 0.25f, 0.25f, 1.0f);
                ImGui::TextColored(
                    ncol, "| NET %ums RB:%llu DSYNC:%llu",
                    session.rollback_config().ping_rtt_ms,
                    static_cast<unsigned long long>(rstats.rollback_count),
                    static_cast<unsigned long long>(rstats.desync_count));
            }
            ImGui::TextDisabled("F1: Lab Drawer | F2/Start: Pause | F3: +1f | F4: -1f | F5: Reset | P1 KB: WASD + Space/J/K/L/I");
        }
        ImGui::End();
    }

    // 2. Bottom-Center Minimal Telemetry Fighter Cards (always visible)
    {
        const uint8_t count = session.player_count();
        const float card_w = 148.0f;
        const float card_h = 74.0f;
        const float gap = 12.0f;
        const float total_w = static_cast<float>(count) * card_w + static_cast<float>(count - 1) * gap;
        const float avail_w = ui.show_lab_drawer ? std::max(320.0f, disp_w - 350.0f) : disp_w;
        const float start_x = std::max(12.0f, 0.5f * (avail_w - total_w));
        const float y_pos = std::max(64.0f, disp_h - card_h - 14.0f);

        for (uint8_t i = 0u; i < count && i < sim::kMaxPlayers; ++i) {
            const sim::FighterState& f = st.fighters[i];
            const auto acc = player_accent_color(i);
            ImGui::SetNextWindowPos(
                ImVec2(start_x + static_cast<float>(i) * (card_w + gap), y_pos), ImGuiCond_Always);
            ImGui::SetNextWindowSize(ImVec2(card_w, card_h), ImGuiCond_Always);
            ImGui::SetNextWindowBgAlpha(0.84f);
            ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(acc[0], acc[1], acc[2], 0.90f));
            char win_id[32]{};
            std::snprintf(win_id, sizeof(win_id), "##HudCard%u", static_cast<unsigned>(i));
            const ImGuiWindowFlags cflags =
                ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
                ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav |
                ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoInputs;
            if (ImGui::Begin(win_id, nullptr, cflags)) {
                const bool is_dummy = (session.mode() == SessionMode::TrainingLab && i == 1u);
                ImGui::TextColored(
                    ImVec4(acc[0], acc[1], acc[2], 1.0f),
                    is_dummy ? "P%u DUMMY" : "P%u BASE",
                    static_cast<unsigned>(i + 1u));

                const float dmg = fx_to_f(f.damage);
                ImGui::SameLine(card_w - 64.0f);
                ImGui::TextColored(damage_color(dmg), "%3.0f%%", static_cast<double>(dmg));

                if (f.active == 0u) {
                    ImGui::TextDisabled("OUT");
                } else if (session.starting_stocks() == 0u) {
                    ImGui::TextDisabled("INF  [%s]", action_state_name(f.action_state));
                } else {
                    char stock_str[32]{};
                    const int s_cnt = std::min<int>(f.stocks, 9);
                    for (int k = 0; k < s_cnt; ++k) {
                        stock_str[k] = '*';
                    }
                    stock_str[s_cnt] = '\0';
                    ImGui::TextColored(
                        ImVec4(acc[0], acc[1], acc[2], 1.0f),
                        "%s", stock_str);
                }

                // Thin shield bar when shielding or damaged
                const float sh_ratio = std::clamp(fx_to_f(f.shield_hp) / fx_to_f(sim::kShieldMaxHp), 0.0f, 1.0f);
                if (f.action_state == sim::ActionState::Shield || sh_ratio < 0.99f) {
                    ImGui::PushStyleColor(
                        ImGuiCol_PlotHistogram,
                        ImVec4(1.0f - sh_ratio * 0.8f, sh_ratio * 0.85f, sh_ratio * 0.95f, 0.95f));
                    ImGui::ProgressBar(sh_ratio, ImVec2(-1.0f, 5.0f), "");
                    ImGui::PopStyleColor();
                }
            }
            ImGui::End();
            ImGui::PopStyleColor();
        }
    }

    // 3. Collapsible Right-Side Lab Drawer (toggled via F1)
    if (!ui.show_lab_drawer) {
        return false;
    }

    const float drawer_w = 340.0f;
    ImGui::SetNextWindowPos(ImVec2(std::max(12.0f, disp_w - drawer_w - 10.0f), 10.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(drawer_w, std::max(200.0f, disp_h - 20.0f)), ImGuiCond_Always);

    const ImGuiWindowFlags dflags =
        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse;
    if (ImGui::Begin("EDGECASE LAB (F1 Hide)", &ui.show_lab_drawer, dflags)) {
        // ---- Section 1: Session & Inputs ----
        if (ImGui::CollapsingHeader("Session & Inputs", ImGuiTreeNodeFlags_DefaultOpen)) {
            int mode_int = static_cast<int>(session.mode());
            if (ImGui::RadioButton("Training Lab (1P+Dummy)", &mode_int, 0)) {
                session.reset_match(SessionMode::TrainingLab, 2u, 0u);
                input.configure_defaults_for_lab(false);
            }
            ImGui::SameLine();
            if (ImGui::RadioButton("Local 2-6P", &mode_int, 1)) {
                session.reset_match(
                    SessionMode::LocalVersus,
                    static_cast<uint8_t>(ui.local_player_count),
                    static_cast<uint8_t>(ui.local_stocks));
                input.configure_defaults_for_local(static_cast<uint8_t>(ui.local_player_count));
            }

            if (session.mode() == SessionMode::LocalVersus) {
                if (ImGui::SliderInt("Players", &ui.local_player_count, 2, 6)) {
                    session.reset_match(
                        SessionMode::LocalVersus,
                        static_cast<uint8_t>(ui.local_player_count),
                        static_cast<uint8_t>(ui.local_stocks));
                    input.configure_defaults_for_local(static_cast<uint8_t>(ui.local_player_count));
                }
                if (ImGui::SliderInt("Stocks (0=Inf)", &ui.local_stocks, 0, 9)) {
                    session.reset_match(
                        SessionMode::LocalVersus,
                        static_cast<uint8_t>(ui.local_player_count),
                        static_cast<uint8_t>(ui.local_stocks));
                }
            }

            ImGui::TextDisabled("Connected Gamepads: %zu", input.connected_gamepad_count());
            for (std::size_t g = 0; g < GamepadSlotTable::kMaxSlots; ++g) {
                if (input.is_gamepad_slot_connected(g)) {
                    ImGui::Text("  GP%zu: %s", g, input.gamepad_name(g));
                }
            }

            auto& slots = input.slots();
            const uint8_t pcount = session.player_count();
            for (uint8_t p = 0u; p < pcount && p < sim::kMaxPlayers; ++p) {
                ImGui::PushID(static_cast<int>(p));
                const bool locked_dummy = (session.mode() == SessionMode::TrainingLab && p == 1u);
                if (locked_dummy) {
                    ImGui::TextDisabled("P2: Training Dummy");
                } else {
                    const char* src_names[] = {
                        "None", "Keyboard",
                        "Gamepad 0", "Gamepad 1", "Gamepad 2",
                        "Gamepad 3", "Gamepad 4", "Gamepad 5",
                    };
                    int cur_idx = 0;
                    if (slots[p].kind == InputSourceKind::KeyboardP1 ||
                        slots[p].kind == InputSourceKind::KeyboardP2) {
                        cur_idx = 1;
                    } else if (slots[p].kind == InputSourceKind::Gamepad) {
                        cur_idx = 2 + std::clamp(slots[p].gamepad_slot, 0, 5);
                    }

                    char combo_lbl[24]{};
                    std::snprintf(combo_lbl, sizeof(combo_lbl), "P%u Input", static_cast<unsigned>(p + 1u));
                    ImGui::SetNextItemWidth(135.0f);
                    if (ImGui::Combo(combo_lbl, &cur_idx, src_names, IM_ARRAYSIZE(src_names))) {
                        input.mark_slot_manually_edited(p);
                        if (cur_idx == 0) {
                            slots[p].kind = InputSourceKind::None;
                        } else if (cur_idx == 1) {
                            slots[p].kind = InputSourceKind::KeyboardP1;
                        } else {
                            slots[p].kind = InputSourceKind::Gamepad;
                            slots[p].gamepad_slot = cur_idx - 2;
                        }
                        input.sync_slot_tap_jump(p);
                    }
                    ImGui::SameLine();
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
                ImGui::PopID();
            }

            if (ImGui::Button("Reset Match (F5)")) {
                session.reset_match(session.mode(), session.player_count(), session.starting_stocks());
            }
            ImGui::SameLine();
            if (ImGui::Checkbox("VSync", &ui.vsync_enabled)) {
                vsync_changed = true;
            }
            ImGui::Checkbox("Smooth Interp (120Hz+)", &ui.render_interpolation);
            if (ImGui::Checkbox("Mute Audio", &ui.audio_muted)) {
                audio.set_muted(ui.audio_muted);
            }
            ImGui::SameLine();
            ImGui::SetNextItemWidth(130.0f);
            if (ImGui::SliderFloat("Vol", &ui.audio_volume, 0.0f, 1.0f, "%.2f")) {
                audio.set_volume(ui.audio_volume);
            }
        }

        // ---- Section 1b: Controls & Rebinding (Per-Player P1..P6) ----
        if (ImGui::CollapsingHeader("Controls & Rebinding")) {
            ui.selected_controls_player =
                std::clamp(ui.selected_controls_player, 0, static_cast<int>(sim::kMaxPlayers) - 1);
            const char* slot_labels[] = {"P1", "P2", "P3", "P4", "P5", "P6"};
            ImGui::SetNextItemWidth(90.0f);
            ImGui::Combo("Edit Slot", &ui.selected_controls_player, slot_labels, IM_ARRAYSIZE(slot_labels));
            ImGui::SameLine();
            ImGui::TextDisabled("Auto-saves JSON");

            if (input.is_rebinding()) {
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.98f, 0.80f, 0.20f, 1.0f));
                ImGui::TextWrapped("%s", input.rebind_status_text().c_str());
                ImGui::PopStyleColor();
                if (ImGui::Button("Cancel Capture (Esc)")) {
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
                    if (ImGui::Button(btn_txt, ImVec2(145.0f, 0.0f))) {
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
                    ImGui::TextDisabled("Connect a gamepad for live button capture.");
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
                    if (ImGui::SmallButton("Clear")) {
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

            if (ImGui::Button("Reset Player")) {
                const ControlsConfig def = ControlsConfig::defaults();
                prof = def.profiles[ps];
                input.cancel_rebind();
                input.sync_slot_tap_jump(ps);
                input.mark_controls_dirty();
            }
            ImGui::SameLine();
            if (ImGui::Button("Reset All Controls")) {
                input.set_controls(ControlsConfig::defaults());
                input.mark_controls_dirty();
            }
        }

        // ---- Section 2: Training Dummy ----
        if (session.mode() == SessionMode::TrainingLab &&
            ImGui::CollapsingHeader("Training Dummy", ImGuiTreeNodeFlags_DefaultOpen)) {
            const char* beh_names[] = {"Stand", "Crouch", "Full Hop", "Short Hop", "Shield", "Jab Spam", "Up-B Recover"};
            int beh = static_cast<int>(ui.dummy_cfg.behavior);
            if (ImGui::Combo("Behavior", &beh, beh_names, IM_ARRAYSIZE(beh_names))) {
                ui.dummy_cfg.behavior = static_cast<DummyBehavior>(beh);
            }

            const char* di_names[] = {"Neutral", "Toward Center", "Away From Center", "Up", "Down"};
            int di = static_cast<int>(ui.dummy_cfg.di_mode);
            if (ImGui::Combo("DI / SDI Mode", &di, di_names, IM_ARRAYSIZE(di_names))) {
                ui.dummy_cfg.di_mode = static_cast<DummyDIMode>(di);
            }

            const char* dmg_names[] = {"Normal", "Auto-Reset (45f)", "Locked %"};
            int dm = static_cast<int>(ui.dummy_cfg.damage_mode);
            if (ImGui::Combo("Damage Mode", &dm, dmg_names, IM_ARRAYSIZE(dmg_names))) {
                ui.dummy_cfg.damage_mode = static_cast<DummyDamageMode>(dm);
            }
            ImGui::SliderInt("Reset %", &ui.dummy_cfg.reset_damage_percent, 0, 200);
            if (session.is_damage_override_suspended()) {
                ImGui::TextColored(
                    ImVec4(0.98f, 0.78f, 0.22f, 1.0f),
                    "Auto-Reset/Locked paused in Rollback Stress");
            }
            if (ImGui::Button("Reset Dummy Position & %")) {
                session.reset_dummy(1u, sim::Fixed32::from_int(ui.dummy_cfg.reset_damage_percent));
            }
        }

        // ---- Section 3: Timeline & Rewind (600 frames) ----
        if (ImGui::CollapsingHeader("Timeline & Rewind (10s)", ImGuiTreeNodeFlags_DefaultOpen)) {
            if (ImGui::Button(session.is_paused() ? "Resume (F2)" : "Pause (F2)")) {
                session.set_paused(!session.is_paused());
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
                session.set_paused(true);
                session.scrub_to_offset(static_cast<std::size_t>(cur_off));
            }
        }

        // ---- Section 4: Overlays & Camera ----
        if (ImGui::CollapsingHeader("Overlays & Camera", ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::Checkbox("Hitboxes (Red/Purple)", &ui.overlays.show_hitboxes);
            ImGui::Checkbox("Hurtboxes (Green/Cyan)", &ui.overlays.show_hurtboxes);
            ImGui::Checkbox("19-Bone Skeleton", &ui.overlays.show_bones);
            ImGui::Checkbox("ECB & Ledge Snapbox", &ui.overlays.show_ecb_and_ledge);
            ImGui::Checkbox("Velocity & KB Vectors", &ui.overlays.show_velocity_vectors);
            ImGui::Checkbox("Blast Zones Perimeter", &ui.overlays.show_blast_zones);
            ImGui::Separator();
            ImGui::Checkbox("Manual Camera Lock", &ui.camera_cfg.manual_lock);
            if (ui.camera_cfg.manual_lock) {
                ImGui::SliderFloat("Cam X", &ui.camera_cfg.manual_x, -20.0f, 20.0f, "%.1f");
                ImGui::SliderFloat("Cam Y", &ui.camera_cfg.manual_y, -6.0f, 18.0f, "%.1f");
                ImGui::SliderFloat("Zoom Z", &ui.camera_cfg.manual_z, 8.0f, 52.0f, "%.1f");
            }
        }

        // ---- Section 5: Live Physics Tuning (SimRules) ----
        if (ImGui::CollapsingHeader("Live Physics Tuning")) {
            sim::SimRules edited = session.rules();
            bool changed = false;

            if (ImGui::TreeNodeEx("Combat / KB / DI", ImGuiTreeNodeFlags_DefaultOpen)) {
                changed |= slider_fixed("KB->Vel Scale", edited.physics.kb_to_vel_scale, 0.001f, 0.020f, "%.4f");
                changed |= slider_fixed("Launch Decay/f", edited.physics.launch_decay_per_frame, 0.001f, 0.030f, "%.4f");
                changed |= slider_fixed("Hitstun Mult", edited.physics.hitstun_multiplier, 0.10f, 1.00f, "%.3f");
                changed |= slider_fixed("Hitlag Scale", edited.physics.hitlag_scale, 0.00f, 2.50f, "%.2f");
                changed |= slider_fixed("Hitlag SDI Dist", edited.physics.sdi_distance, 0.00f, 1.00f, "%.2f");

                int di_deg = static_cast<int>(std::lround(
                    static_cast<double>(edited.physics.di_max_angle) * 360.0 / 65536.0));
                if (ImGui::SliderInt("Traj DI Deg (0=S64)", &di_deg, 0, 35)) {
                    edited.physics.di_max_angle = sim::degrees_to_bam(di_deg);
                    changed = true;
                }

                changed |= slider_fixed("Crouch Cancel", edited.physics.crouch_cancel_ratio, 0.25f, 1.00f, "%.2f");
                changed |= slider_fixed("Tumble KB", edited.physics.tumble_kb_threshold, 10.0f, 120.0f, "%.1f");
                changed |= slider_fixed("Shield Drain/f", edited.physics.shield_drain_per_frame, 0.01f, 0.50f, "%.3f");
                changed |= slider_fixed("Shield Regen/f", edited.physics.shield_regen_per_frame, 0.01f, 0.40f, "%.3f");
                ImGui::TreePop();
            }

            if (ImGui::TreeNode("Base Fighter Movement & Jumps")) {
                sim::CharacterDef& ch = edited.characters[0];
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
                if (ImGui::SliderInt("Max Jumps", &mj, 1, 6)) {
                    ch.max_jumps = static_cast<uint8_t>(mj);
                    changed = true;
                }
                ImGui::TreePop();
            }

            if (ImGui::TreeNode("Ledge Snapbox")) {
                sim::CharacterDef& ch = edited.characters[0];
                changed |= slider_fixed("Ledge Offset X", ch.ledge_grab_offset_x, 0.0f, 1.50f, "%.2f");
                changed |= slider_fixed("Ledge Offset Y", ch.ledge_grab_offset_y, 0.2f, 2.20f, "%.2f");
                changed |= slider_fixed("Ledge Half W", ch.ledge_grab_half_w, 0.1f, 1.20f, "%.2f");
                changed |= slider_fixed("Ledge Half H", ch.ledge_grab_half_h, 0.1f, 1.20f, "%.2f");
                ImGui::TreePop();
            }

            if (ImGui::Button("Reset to Smash 64 Defaults")) {
                edited = sim::SimRules::defaults();
                changed = true;
            }
            ImGui::TextDisabled("Rules CHK: 0x%016llX",
                                static_cast<unsigned long long>(sim::checksum_rules(edited)));

            if (changed) {
                session.set_rules(edited);
            }
        }

        // ---- Section 6: Live Fighter Telemetry ----
        if (ImGui::CollapsingHeader("Live Fighter Telemetry")) {
            const int max_p = std::max(0, static_cast<int>(session.player_count()) - 1);
            ui.selected_telemetry_player = std::clamp(ui.selected_telemetry_player, 0, max_p);
            ImGui::SliderInt("Inspect Player", &ui.selected_telemetry_player, 0, max_p, "P%d");
            const sim::FighterState& f = st.fighters[static_cast<std::size_t>(ui.selected_telemetry_player)];
            ImGui::Text("State: %s (f=%u)", action_state_name(f.action_state), f.state_frame);
            ImGui::Text("Move:  %s", move_id_name(f.active_move_id));
            ImGui::Text("Pos:   (%.3f, %.3f) %s",
                        static_cast<double>(fx_to_f(f.pos.x)),
                        static_cast<double>(fx_to_f(f.pos.y)),
                        f.grounded ? "GND" : "AIR");
            ImGui::Text("Vel:   (%.3f, %.3f)",
                        static_cast<double>(fx_to_f(f.vel.x)),
                        static_cast<double>(fx_to_f(f.vel.y)));
            ImGui::Text("KB:    (%.3f, %.3f)",
                        static_cast<double>(fx_to_f(f.knockback_vel.x)),
                        static_cast<double>(fx_to_f(f.knockback_vel.y)));
            ImGui::Text("Dmg: %.1f%% | Shield: %.1f",
                        static_cast<double>(fx_to_f(f.damage)),
                        static_cast<double>(fx_to_f(f.shield_hp)));
            ImGui::Text("Hitstun:%u Hitlag:%u Invuln:%u Jumps:%u",
                        f.hitstun_frames, f.hitlag_frames, f.invuln_frames, f.jumps_remaining);
        }

        // ---- Section 7: Rollback Latency Simulator ----
        if (ImGui::CollapsingHeader("Rollback Latency Simulator")) {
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
            if (ImGui::Button("Clear Net Stats")) {
                session.clear_rollback_stats();
            }

            const net::RollbackStats stats = session.rollback_stats();
            ImGui::Text("Rollbacks: %llu | Resim: %llu | MaxDepth: %u",
                        static_cast<unsigned long long>(stats.rollback_count),
                        static_cast<unsigned long long>(stats.frames_resimulated),
                        stats.max_rollback_depth);
            ImGui::Text("Stalls: %llu | Pkts Tx:%llu Rx:%llu",
                        static_cast<unsigned long long>(stats.stall_frames),
                        static_cast<unsigned long long>(stats.packets_sent),
                        static_cast<unsigned long long>(stats.packets_received));
            const ImVec4 dcol = (stats.desync_count == 0u)
                                    ? ImVec4(0.25f, 0.92f, 0.45f, 1.0f)
                                    : ImVec4(1.0f, 0.25f, 0.25f, 1.0f);
            ImGui::TextColored(dcol, "Desyncs: %llu", static_cast<unsigned long long>(stats.desync_count));
        }
    }
    ImGui::End();

    return vsync_changed;
}

}  // namespace edgecase::app

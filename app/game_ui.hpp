#pragma once

#include "app/audio.hpp"
#include "app/camera.hpp"
#include "app/debug_ui.hpp"
#include "app/input_driver.hpp"
#include "app/session_controller.hpp"

#include <cstdint>

namespace edgecase::app {

// Enters LocalSetup with auto-expanded player count, hot-plug auto-binding, cleared ready locks & fresh latches.
void enter_local_setup_screen(
    SessionController& session,
    InputDriver& input,
    LabUiState& ui);

// Renders Title Screen, Local Versus Setup, Settings Modal, and non-online Pause Menu.
// Returns true if VSync changed so the main loop can call SDL_GL_SetSwapInterval.
bool draw_frontend_and_pause_overlays(
    SessionController& session,
    InputDriver& input,
    FeelAudio& audio,
    LabUiState& ui,
    uint64_t now_ms);

// Renders foreground center-screen animated neon announcer callout splashes (non-interactive).
void draw_callout_splash_overlay(const LabUiState& ui);

// Renders viewport-clamped directional edge indicators for active off-screen fighters.
void draw_offscreen_indicators_overlay(
    const SessionController& session,
    const ArenaCamera& camera,
    const LabUiState& ui);

// Renders animated center-screen 3-2-1 countdown banner while stage.countdown_frames > 0.
void draw_countdown_overlay(
    const SessionController& session,
    const LabUiState& ui);

// Renders Play of the Game IntroCard broadcast splash and Replaying slow-mo letterbox chyron.
void draw_potg_overlay(
    const SessionController& session,
    LabUiState& ui);

// Shared GPU-rendered thumbnail widgets (standard GL bottom-left UV flip with crisp fallback).
void draw_fighter_portrait_widget(
    sim::CharacterId cid,
    float w,
    float h,
    const LabUiState& ui,
    bool highlight_border = false);

void draw_stage_thumb_widget(
    sim::StageId sid,
    float w,
    float h,
    const LabUiState& ui,
    bool highlight_border = false);

// Shared dynamic Move List panel (live keyboard/gamepad bindings + portrait + categorized table).
void draw_move_list_panel(
    sim::CharacterId& preview_cid,
    const ControlsConfig& cfg,
    std::size_t slot,
    bool is_gamepad,
    const LabUiState& ui,
    bool allow_cycle_fighter = true);

// Shared live controller hot-swap & "Claim Controller" panel (no restart required).
void draw_controller_hotswap_panel(
    InputDriver& input,
    LabUiState& ui,
    std::size_t focus_slot,
    SessionMode mode,
    int player_count,
    SessionController* session = nullptr);

// Shared visual fighter portrait card picker (0 dropdowns). Returns true when selection changed.
bool draw_fighter_portrait_card_picker(
    const char* id_scope,
    sim::CharacterId& selected_cid,
    const LabUiState& ui,
    float card_w,
    float card_h,
    bool show_custom_pills = true);

// Shared visual stage thumbnail card picker (0 dropdowns). Returns true when selection changed.
bool draw_stage_thumb_card_picker(
    const char* id_scope,
    int& selected_stage,
    const LabUiState& ui,
    int columns,
    float thumb_h,
    bool show_custom_pills = true,
    bool default_focus_first = false);

// Shared < Label > stepper control replacing dropdowns. Returns -1 (prev), 0 (none), or +1 (next).
int draw_cyber_stepper(
    const char* id_scope,
    const char* display_text,
    float total_w = 0.0f,
    bool enabled = true);

}  // namespace edgecase::app

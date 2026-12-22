#pragma once

#include "app/audio.hpp"
#include "app/camera.hpp"
#include "app/debug_ui.hpp"
#include "app/input_driver.hpp"
#include "app/session_controller.hpp"

#include <cstdint>

namespace edgecase::app {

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

}  // namespace edgecase::app

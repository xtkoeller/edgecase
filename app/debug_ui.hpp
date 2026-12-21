#pragma once

#include "app/audio.hpp"
#include "app/camera.hpp"
#include "app/dummy_driver.hpp"
#include "app/input_driver.hpp"
#include "app/renderer.hpp"
#include "app/session_controller.hpp"

namespace edgecase::app {

struct LabUiState {
    bool show_lab_drawer{true};
    bool vsync_enabled{true};
    bool render_interpolation{true};
    bool audio_muted{false};
    float audio_volume{0.65f};
    int selected_controls_player{0};
    int selected_telemetry_player{0};
    int local_player_count{2};
    int local_stocks{4};
    RenderOverlays overlays{};
    CameraConfig camera_cfg{};
    DummyConfig dummy_cfg{};
    RollbackSimConfig rollback_cfg{};
};

void apply_telemetry_imgui_style() noexcept;

// Returns true if VSync setting changed so main loop can call SDL_GL_SetSwapInterval.
bool draw_match_hud_and_lab_ui(
    SessionController& session,
    InputDriver& input,
    FeelAudio& audio,
    LabUiState& ui,
    float current_fps,
    bool& request_step_forward,
    bool& request_step_back);

}  // namespace edgecase::app

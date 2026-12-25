#pragma once

#ifndef EDGECASE_ENABLE_STUDIO
#define EDGECASE_ENABLE_STUDIO 1
#endif

#if EDGECASE_ENABLE_STUDIO
#include "app/anim_editor_ui.hpp"
#include "app/music_editor_ui.hpp"
#endif

#include "app/audio.hpp"
#include "app/camera.hpp"
#include "app/content_io.hpp"
#include "app/display_config.hpp"
#include "app/dummy_driver.hpp"
#include "app/game_ui_state.hpp"
#include "app/input_driver.hpp"
#include "app/online_ui.hpp"
#include "app/potg.hpp"
#include "app/renderer.hpp"
#include "app/session_controller.hpp"
#include "app/ui_theme.hpp"
#include "app/updater.hpp"
#include "app/vfx.hpp"

#include <string>
#include <vector>

namespace edgecase::app {

struct LabUiState {
    bool show_lab_drawer{true};
    bool vsync_enabled{true};
    bool render_interpolation{true};
    bool vfx_enabled{kDefaultVfxEnabled};
    DisplayConfig display_config{DisplayConfig::defaults()};
    bool display_config_dirty{false};
    bool display_mode_apply_requested{false};
    PresentationViewport ui_viewport{};
    std::string user_config_dir{};
    AudioSettings audio_settings{AudioSettings::defaults()};
    bool audio_settings_dirty{false};
    MusicBank music_bank{MusicBank::defaults()};
    int selected_controls_player{0};
    int selected_telemetry_player{0};
    int local_player_count{2};
    int local_stocks{4};
    bool local_hazards_enabled{true};
    bool local_ultimates_enabled{true};
    sim::ItemsMode local_items_mode{sim::ItemsMode::Med};
    std::array<uint32_t, TelemetryRenderer::kPortraitCount> fighter_portrait_tex{};
    std::array<uint32_t, TelemetryRenderer::kStageThumbCount> stage_thumb_tex{};
    bool show_setup_move_list{false};
    uint8_t move_list_owner_slot{0u};
    sim::CharacterId move_list_preview_char{sim::CharacterId::Base};
    RenderOverlays overlays{};
    CameraConfig camera_cfg{};
    DummyConfig dummy_cfg{};
    RollbackSimConfig rollback_cfg{};

    // Milestone 2.2c: Embedded UI typography & theme handles
    ui::UiThemeFonts fonts{};

    // Pass 5.1: Cyber-Arcade Front-End, Kinetic Combat HUD & Callout Splashes
    FrontEndState frontend{};
    HudImpactTracker hud_impact{};
    CalloutSplashState callout_splash{};
    float ui_anim_time{0.0f};

    // Pass 7.1: Play of the Game (POTG) Highlight Recorder & Playback
    PotgRecorder potg_recorder{};
    PotgPlayer potg_player{};
    bool potg_auto_played_for_match{false};
    bool potg_replay_requested{false};
    uint32_t potg_last_online_frame{0u};
    sim::GameState potg_prev_online_state{};
    bool potg_has_prev_online_state{false};

    // Milestone 3.1: Online Lobby UI & Live UDP Client
    OnlineUiState online{};

    // Milestone 3.3: Cross-Platform Verified Auto-Updater
    AutoUpdater updater{};
    bool request_update_restart{false};

    // Milestone 2.2a: Content Metadata, Tabbed Content Studio & 3D Highlights
    ContentMetadata content_meta{ContentMetadata::defaults()};
    EditorVisualHighlights highlights{};

#if EDGECASE_ENABLE_STUDIO
    int studio_stage_slot{0};
    int studio_stage_clone_src{0};
    int studio_platform_idx{0};
    bool studio_auto_sync_ledges{true};

    int studio_char_slot{0};
    int studio_char_clone_src{0};
    int studio_bone_idx{9};  // ShoulderR default
    bool studio_mirror_bones{true};
    int studio_hurtbox_idx{0};

    int studio_move_idx{1};  // MoveId::Jab
    int studio_hitbox_idx{0};
    bool studio_move_preview{false};
    int studio_preview_frame{0};
    bool pre_preview_show_hitboxes{false};
    bool pre_preview_show_hurtboxes{false};

    bool stage_files_loaded{false};
    bool char_files_loaded{false};
    std::vector<std::string> cached_stage_files{};
    std::vector<std::string> cached_char_files{};
    int selected_stage_file_idx{0};
    int selected_char_file_idx{0};
    std::string studio_status_msg{};

    // Milestone 2.2b: 3D Animation Studio State
    bool anim_tab_was_open{false};
    AnimEditorState anim_editor{};

    // Polish Pass 4.3: Studio Music Editor State
    bool music_tab_was_open{false};
    MusicEditorState music_editor{};
    bool studio_expand_content_header{false};
#endif
};

void exit_move_preview(SessionController& session, LabUiState& ui) noexcept;
void reset_potg_for_new_match(LabUiState& ui) noexcept;
void sync_local_presentation_colors(SessionController& session, LabUiState& ui) noexcept;

// Shared UI blocks reused across Session Drawer, Online Match Menu & Settings Modal
void draw_audio_controls_block(FeelAudio& audio, LabUiState& ui);
void draw_controls_editor_block(
    InputDriver& input,
    LabUiState& ui,
    SessionController* session = nullptr);
void draw_display_and_version_block(
    SessionController& session,
    InputDriver& input,
    FeelAudio& audio,
    LabUiState& ui,
    bool& vsync_changed);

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

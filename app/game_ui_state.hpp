#pragma once

#include "app/display_config.hpp"
#include "app/potg.hpp"
#include "app/session_controller.hpp"
#include "app/ui_theme_tokens.hpp"
#include "app/updater.hpp"
#include "app/voice_synth.hpp"
#include "net/online_client.hpp"
#include "sim/state.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace edgecase::app {

enum class FrontEndScreen : uint8_t {
    Title = 0,
    LocalSetup = 1,
    Online = 2,
    Settings = 3,
    InMatch = 4,
};

enum class OnlineEscapeAction : uint8_t {
    None = 0,
    CloseToTitleKeepConnection = 1,
    DisconnectAndCloseToTitle = 2,
    CloseToTitleWipePassword = 3,
};

struct ScreenFocusTracker {
    FrontEndScreen last_screen{FrontEndScreen::Title};
    bool last_pause_open{false};
    bool last_online_menu_open{false};
    bool last_results_visible{false};
    bool last_setup_ml_open{false};
    bool last_lobby_ml_open{false};
    bool last_online_in_browser{false};
    bool initialized{false};
    bool reset_title{true};
    bool reset_local_setup{false};
    bool reset_settings{false};
    bool reset_online{false};
    bool reset_start_menu{false};
    bool reset_results{false};
    bool reset_move_list_modal{false};

    void update(
        FrontEndScreen screen,
        bool pause_open,
        bool online_menu_open,
        bool results_visible,
        bool setup_ml_open,
        bool lobby_ml_open,
        bool online_in_browser = false) noexcept;
};

[[nodiscard]] int cycle_tab_index(int current, int delta, int tab_count) noexcept;

[[nodiscard]] constexpr bool should_drop_imgui_nav_windowing_key(
    int key_id,
    int gamepad_face_left_id) noexcept {
    return key_id == gamepad_face_left_id;
}

struct FrontEndState {
    FrontEndScreen screen{FrontEndScreen::Title};
    FrontEndScreen settings_return_screen{FrontEndScreen::Title};
    int settings_tab{0};
    bool pause_menu_open{false};
    bool online_match_menu_open{false};
    uint8_t start_menu_owner_slot{0u};
    int start_menu_tab{0};
    bool local_sim_paused{false};
    bool show_controls_cheatsheet{false};
    bool show_perf_telemetry{false};
    bool show_server_editor{false};
    bool request_quit{false};
    std::array<uint8_t, sim::kMaxPlayers> local_color_slots{0u, 1u, 2u, 3u, 4u, 5u};
    std::array<bool, sim::kMaxPlayers> local_player_ready{};
    ScreenFocusTracker focus_tracker{};
};

enum class GamepadCancelAction : uint8_t {
    None = 0,
    CloseSettings = 1,
    BackToTitle = 2,
    ClosePause = 3,
    CloseOnlineMatchMenu = 4,
    OnlineEscape = 5,
};

[[nodiscard]] bool should_enable_imgui_gamepad_nav(
    const FrontEndState& fe,
    bool online_modal_open,
    bool results_visible,
    bool rebinding_active,
    bool potg_active = false) noexcept;

[[nodiscard]] bool should_abort_online_potg(
    SessionMode mode,
    net::OnlineClientState client_state) noexcept;

void reset_potg_lifecycle_state(
    PotgRecorder& recorder,
    PotgPlayer& player,
    bool& auto_played_for_match,
    bool& replay_requested,
    uint32_t& last_online_frame,
    bool& has_prev_online_state) noexcept;

[[nodiscard]] GamepadCancelAction evaluate_gamepad_cancel_action(
    const FrontEndState& fe,
    bool online_modal_open,
    bool typing_text,
    bool rebinding_active,
    bool popup_open = false) noexcept;

[[nodiscard]] bool can_toggle_lab_drawer(
    const FrontEndState& fe,
    bool online_modal_open) noexcept;

// Toggles the Online Match Overlay cleanly and ensures mutual exclusivity with show_lab_drawer.
[[nodiscard]] bool toggle_online_match_menu(
    FrontEndState& fe,
    bool& show_lab_drawer,
    SessionMode mode,
    bool match_results_visible) noexcept;

void reset_online_leave_match_flags(
    bool& use_player_names,
    bool& match_end_reported,
    bool& leaderboard_fetched,
    bool& profile_fetched,
    std::array<uint8_t, sim::kMaxPlayers>& active_color_slots,
    const std::array<uint8_t, sim::kMaxPlayers>& local_color_slots) noexcept;

[[nodiscard]] bool is_frontend_blocking_gameplay(
    const FrontEndState& fe,
    bool online_modal_open) noexcept;

void open_settings(FrontEndState& fe, int initial_tab = 0) noexcept;
void close_settings(FrontEndState& fe) noexcept;
void enter_online_screen(FrontEndState& fe, bool& online_modal_open) noexcept;
void leave_online_screen(FrontEndState& fe, bool& online_modal_open) noexcept;
[[nodiscard]] OnlineEscapeAction evaluate_online_escape(net::OnlineClientState state) noexcept;

[[nodiscard]] bool should_clear_callout_splash_on_transition(
    SessionMode mode,
    bool in_preview,
    bool prev_in_preview,
    bool req_step_back,
    bool stage_changed,
    bool mode_changed,
    bool frame_rewound,
    bool just_triggered_this_frame) noexcept;

[[nodiscard]] bool can_toggle_local_pause_menu(
    FrontEndScreen screen,
    SessionMode mode,
    bool match_results_visible) noexcept;

[[nodiscard]] bool can_toggle_online_match_menu(
    FrontEndScreen screen,
    SessionMode mode,
    bool match_results_visible) noexcept;

[[nodiscard]] bool should_suppress_slot_gameplay_input(
    const FrontEndState& fe,
    bool online_modal_open,
    SessionMode mode,
    std::size_t slot) noexcept;

[[nodiscard]] constexpr std::size_t resolve_effective_input_slot(
    SessionMode mode,
    std::size_t fighter_slot) noexcept {
    return (mode == SessionMode::OnlineMatch) ? 0u : fighter_slot;
}

[[nodiscard]] constexpr bool should_show_overdrive_binding_hint(
    SessionMode mode,
    uint8_t local_online_slot,
    std::size_t fighter_slot) noexcept {
    return (mode != SessionMode::OnlineMatch) ||
           (fighter_slot == static_cast<std::size_t>(local_online_slot));
}

[[nodiscard]] uint8_t compute_suppressed_slot_mask(
    const FrontEndState& fe,
    bool online_modal_open,
    SessionMode mode) noexcept;

[[nodiscard]] bool should_suppress_local_match_inputs(
    const FrontEndState& fe,
    bool online_modal_open,
    SessionMode mode) noexcept;

[[nodiscard]] bool should_auto_close_online_match_menu(
    SessionMode mode,
    bool results_visible,
    bool peer_disconnected) noexcept;

[[nodiscard]] bool should_request_restart_from_updater(
    UpdaterPhase phase,
    SessionMode mode) noexcept;

void secure_wipe_char_buffer(char* buf, std::size_t len) noexcept;

[[nodiscard]] std::string truncate_ui_label(std::string_view text, std::size_t max_chars);

[[nodiscard]] std::size_t resolve_projectile_color_slot(
    int8_t owner,
    const std::array<uint8_t, sim::kMaxPlayers>& color_slots) noexcept;

void sanitize_local_color_slots(std::array<uint8_t, sim::kMaxPlayers>& slots) noexcept;

struct ChamferVec2 {
    float x{0.0f};
    float y{0.0f};
};

struct ChamferPoly {
    std::array<ChamferVec2, 8> pts{};
    int count{0};
};

[[nodiscard]] ChamferPoly compute_chamfer_polygon(
    float x0,
    float y0,
    float x1,
    float y1,
    float cut_tl,
    float cut_tr,
    float cut_br,
    float cut_bl) noexcept;

struct HudFighterVisual {
    float hit_flash{0.0f};
    float ko_flash{0.0f};
    float pop_amount{0.0f};
    float shake_x{0.0f};
    float shake_y{0.0f};
};

class HudImpactTracker {
public:
    HudImpactTracker() noexcept = default;

    void reset() noexcept;
    void observe(const sim::GameState& state, uint8_t player_count) noexcept;
    void tick(float dt) noexcept;
    [[nodiscard]] HudFighterVisual visual(std::size_t slot) const noexcept;

private:
    struct SlotState {
        float prev_damage{0.0f};
        uint8_t prev_stocks{0u};
        uint8_t prev_active{0u};
        uint8_t prev_respawn{0u};
        bool initialized{false};
        float hit_flash{0.0f};
        float ko_flash{0.0f};
        float pop_amount{0.0f};
        float shake_amp{0.0f};
        float shake_phase{0.0f};
    };

    bool has_last_frame_{false};
    uint32_t last_frame_{0u};
    std::array<SlotState, sim::kMaxPlayers> slots_{};
};

struct CalloutSplashSample {
    bool active{false};
    const char* text{""};
    ui::UiColor accent{};
    float alpha{0.0f};
    float text_scale{1.0f};
    float ribbon_expand{0.0f};
    float slide_x{0.0f};
};

class CalloutSplashState {
public:
    CalloutSplashState() noexcept = default;

    void trigger(AnnouncerCue cue) noexcept;
    void clear() noexcept;
    void tick(float dt) noexcept;
    [[nodiscard]] bool is_active() const noexcept { return active_; }
    [[nodiscard]] CalloutSplashSample sample() const noexcept;

private:
    bool active_{false};
    AnnouncerCue cue_{AnnouncerCue::Fight};
    float elapsed_{0.0f};
    float duration_{1.05f};
};

struct OffscreenIndicator {
    bool visible{false};
    uint8_t player_slot{0u};
    uint8_t color_slot{0u};
    float screen_x{0.0f};
    float screen_y{0.0f};
    float dir_x{0.0f};
    float dir_y{0.0f};
    float damage_pct{0.0f};
    bool urgent{false};
};

[[nodiscard]] bool should_draw_offscreen_indicators(
    FrontEndScreen screen,
    bool pause_menu_open,
    bool move_preview_active,
    bool online_modal_open,
    bool results_visible,
    bool anim_editor_active,
    bool music_editor_active,
    bool potg_active = false) noexcept;

[[nodiscard]] OffscreenIndicator compute_offscreen_indicator(
    uint8_t player_slot,
    uint8_t color_slot,
    float proj_sx,
    float proj_sy,
    bool in_front_of_camera,
    float damage_pct,
    float disp_w,
    float disp_h,
    float margin = 38.0f,
    float bottom_safe_margin = 140.0f,
    float right_safe_margin = 38.0f) noexcept;

[[nodiscard]] constexpr bool is_valid_custom_character_copy_target(int slot) noexcept {
    return slot >= static_cast<int>(sim::CharacterId::Custom1) &&
           slot < static_cast<int>(sim::kCharacterCount);
}

struct HudCopyBadgeRect {
    float x0{0.0f};
    float y0{0.0f};
    float x1{0.0f};
    float y1{0.0f};
};

[[nodiscard]] HudCopyBadgeRect compute_hud_copy_badge_rect(
    float card_x,
    float card_y,
    float card_w,
    bool compact) noexcept;

[[nodiscard]] std::string fighter_special_summary(const sim::CharacterDef& ch);

[[nodiscard]] std::string format_local_slot_label(
    std::size_t slot,
    uint8_t cpu_level,
    bool is_dummy);

struct OnlineHeaderLayout {
    bool two_row{false};
    float right_group_x{0.0f};
};

[[nodiscard]] OnlineHeaderLayout compute_online_header_layout(
    float content_w,
    float left_group_w,
    float right_group_w,
    float min_gap = 16.0f) noexcept;

struct UiPlayfieldRect {
    float x{0.0f};
    float y{0.0f};
    float w{0.0f};
    float h{0.0f};
};

[[nodiscard]] UiPlayfieldRect resolve_playfield_rect(
    const PresentationViewport& vp,
    float disp_w,
    float disp_h) noexcept;

struct SplitPaneWidths {
    float left_w{0.0f};
    float right_w{0.0f};
};

[[nodiscard]] SplitPaneWidths compute_split_pane_widths(
    float body_w,
    float left_ratio,
    float gap,
    float min_right_w) noexcept;

[[nodiscard]] std::string format_combo_slot_label(
    const std::string* names,
    std::size_t count,
    std::size_t idx);

// Maps custom fighter slot indices [kBuiltInCharacterCount..kCharacterCount) to "C1".."C6".
[[nodiscard]] std::string format_custom_slot_badge(std::size_t char_idx);

// Chooses a balanced column count (e.g., 9x1 or 3x3 for 9 fighters) avoiding orphan rows.
[[nodiscard]] int compute_portrait_picker_columns(
    float avail_w,
    float card_w,
    float gap,
    std::size_t builtin_count) noexcept;

struct PortraitPickerCellHeight {
    float port_h{44.0f};
    float label_h{15.0f};
    float gap{4.0f};
};

// Returns portrait height, label height, and inter-row gap so 3x3 grids fit inside setup cards with zero overflow.
[[nodiscard]] PortraitPickerCellHeight compute_portrait_picker_cell_height(
    int rows,
    bool compact_card) noexcept;

}  // namespace edgecase::app

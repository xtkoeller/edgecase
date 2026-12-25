#pragma once

#include "app/controls_config.hpp"
#include "app/rumble.hpp"
#include "app/session_controller.hpp"
#include "sim/cpu_ai.hpp"
#include "sim/input.hpp"
#include "sim/input_map.hpp"

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_gamepad.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace edgecase::app {

enum class InputSourceKind : uint8_t {
    None = 0,
    KeyboardP1 = 1,
    KeyboardP2 = 2,
    Gamepad = 3,
    Dummy = 4,
    Cpu = 5,
};

struct PlayerInputSlot {
    InputSourceKind kind{InputSourceKind::None};
    int gamepad_slot{0};
    bool tap_jump_enabled{false};
    uint8_t cpu_level{sim::kDefaultCpuLevel};
};

struct CouchPadAction {
    int gp_slot{-1};
    int assigned_player_slot{-1};
    int8_t fighter_delta{0};     // -1 / 0 / +1
    bool cycle_color{false};     // Y (North) edge
    bool toggle_moves{false};    // X (West) edge
    bool confirm_or_join{false}; // A (South) edge
    bool back_or_unready{false}; // B (East) edge
    bool start_pressed{false};   // Start edge
};

// Virtual couch state injection bits for deterministic unit testing
inline constexpr uint16_t kCouchBtnSouth  = 1u << 0;
inline constexpr uint16_t kCouchBtnEast   = 1u << 1;
inline constexpr uint16_t kCouchBtnWest   = 1u << 2;
inline constexpr uint16_t kCouchBtnNorth  = 1u << 3;
inline constexpr uint16_t kCouchBtnLB     = 1u << 4;
inline constexpr uint16_t kCouchBtnRB     = 1u << 5;
inline constexpr uint16_t kCouchBtnStart  = 1u << 6;
inline constexpr uint16_t kCouchBtnDLeft  = 1u << 7;
inline constexpr uint16_t kCouchBtnDRight = 1u << 8;

struct CouchLobbyApplyResult {
    bool roster_or_rules_changed{false};
    bool colors_changed{false};
    bool request_launch_fight{false};
    bool request_back_to_title{false};
    bool opened_or_toggled_move_list{false};
    uint8_t move_list_owner_slot{0u};
    sim::CharacterId move_list_char{sim::CharacterId::Base};
};

// Synchronizes per-slot InputSourceKind::Cpu + cpu_level into SessionController's local CPU state.
void sync_input_slots_to_session_cpu(
    const std::array<PlayerInputSlot, sim::kMaxPlayers>& slots,
    SessionController& session) noexcept;

// Fixed 6-slot non-compacting device table so hot-unplugging GP0 never shifts GP1..GP5.
class GamepadSlotTable {
public:
    static constexpr std::size_t kMaxSlots = sim::kMaxPlayers;

    int add_device(uint32_t id, const std::string& name);
    int remove_device(uint32_t id) noexcept;
    void clear() noexcept;

    [[nodiscard]] bool is_connected(std::size_t slot) const noexcept;
    [[nodiscard]] uint32_t instance_id(std::size_t slot) const noexcept;
    [[nodiscard]] const char* name(std::size_t slot) const noexcept;
    [[nodiscard]] std::size_t connected_count() const noexcept;
    [[nodiscard]] int first_connected_slot() const noexcept;

private:
    struct SlotEntry {
        bool connected{false};
        uint32_t instance_id{0};
        std::string name{};
    };

    std::array<SlotEntry, kMaxSlots> entries_{};
};

class InputDriver {
public:
    InputDriver() noexcept;
    ~InputDriver();

    InputDriver(const InputDriver&) = delete;
    InputDriver& operator=(const InputDriver&) = delete;

    void init();
    void shutdown();

    void handle_event(const SDL_Event& ev);
    void configure_defaults_for_lab(bool preserve_manual = false) noexcept;
    void configure_defaults_for_local(uint8_t player_count, bool preserve_manual = false) noexcept;

    [[nodiscard]] sim::FrameInputs poll_frame_inputs(
        bool suppress_keyboard,
        uint8_t suppressed_slot_mask = 0u);
    [[nodiscard]] bool consume_start_pressed() noexcept;
    [[nodiscard]] bool consume_start_pressed_owner(int& out_player_slot, int& out_gp_slot) noexcept;
    [[nodiscard]] bool consume_gamepad_cancel_pressed() noexcept;
    [[nodiscard]] bool consume_gamepad_cancel_pressed_owner(int& out_player_slot, int& out_gp_slot) noexcept;

    // Simultaneous multi-controller LocalSetup polling & hot-plug queue
    [[nodiscard]] std::array<CouchPadAction, GamepadSlotTable::kMaxSlots> poll_couch_lobby_actions() noexcept;
    void reset_couch_lobby_latches() noexcept;
    void reset_potg_skip_latches() noexcept;
    [[nodiscard]] bool consume_potg_skip_pressed() noexcept;
    [[nodiscard]] bool has_any_menu_swallowed_button() const noexcept;
    [[nodiscard]] bool has_any_potg_skip_swallowed_button() const noexcept;
    void inject_virtual_couch_state_for_test(int gp_slot, uint16_t couch_btn_mask, int8_t stick_x) noexcept;
    [[nodiscard]] int consume_newly_connected_gp_slot() noexcept;
    [[nodiscard]] int find_player_slot_for_gamepad(int gp_slot) const noexcept;

    void apply_rumble_events(
        const RumbleFrameEvents& events,
        SessionMode mode,
        uint8_t local_online_slot) noexcept;
    [[nodiscard]] bool trigger_test_rumble() noexcept;
    void stop_all_rumble() noexcept;

    [[nodiscard]] std::array<PlayerInputSlot, sim::kMaxPlayers>& slots() noexcept { return slots_; }
    [[nodiscard]] const std::array<PlayerInputSlot, sim::kMaxPlayers>& slots() const noexcept { return slots_; }
    void mark_slot_manually_edited(std::size_t slot) noexcept {
        if (slot < sim::kMaxPlayers) {
            slot_manual_[slot] = true;
        }
    }
    void assign_slot_gamepad(std::size_t player_slot, int gp_slot) noexcept;
    void assign_slot_source(std::size_t player_slot, InputSourceKind kind, int gp_slot = 0) noexcept;

    void begin_claim_controller_for_slot(std::size_t player_slot) noexcept;
    void cancel_claim_controller() noexcept;
    [[nodiscard]] bool is_claiming_controller() const noexcept { return claim_active_; }
    [[nodiscard]] std::size_t claim_target_slot() const noexcept { return claim_target_slot_; }

    // Deterministic virtual-device hooks for unit tests without physical gamepads.
    int register_virtual_gamepad_for_test(uint32_t instance_id, const std::string& name);
    void set_virtual_gamepad_handle_for_test(int gp_slot, SDL_Gamepad* handle) noexcept;
    void inject_gamepad_button_for_claim_test(int gp_slot, uint16_t button_mask) noexcept;
    void inject_gamepad_cancel_for_test(int gp_slot) noexcept;

    [[nodiscard]] std::size_t connected_gamepad_count() const noexcept { return slot_table_.connected_count(); }
    [[nodiscard]] bool is_gamepad_slot_connected(std::size_t idx) const noexcept { return slot_table_.is_connected(idx); }
    [[nodiscard]] const char* gamepad_name(std::size_t idx) const noexcept { return slot_table_.name(idx); }
    [[nodiscard]] bool gamepad_instance_belongs_to_slot(
        uint32_t instance_id,
        std::size_t player_slot) const noexcept;
    [[nodiscard]] int collect_imgui_gamepad_handles(
        bool non_pausing_local_start,
        std::size_t owner_slot,
        std::array<SDL_Gamepad*, GamepadSlotTable::kMaxSlots>& out_handles) const noexcept;

    // Per-player editable control profiles & live interactive rebind capture
    [[nodiscard]] const ControlsConfig& controls() const noexcept { return controls_; }
    [[nodiscard]] ControlsConfig& controls_mut() noexcept { return controls_; }
    void set_controls(const ControlsConfig& cfg) noexcept;
    void sync_slot_tap_jump(std::size_t slot) noexcept;
    void sync_all_slot_tap_jumps() noexcept;

    void begin_rebind_keyboard(std::size_t slot, ControlAction action) noexcept;
    void begin_rebind_gamepad(std::size_t slot, ControlAction action, bool add_secondary) noexcept;
    void cancel_rebind() noexcept;
    [[nodiscard]] bool is_rebinding() const noexcept { return rebind_.active; }
    [[nodiscard]] bool is_rebinding_action(
        std::size_t slot, ControlAction action, bool is_gamepad, bool add_secondary) const noexcept;
    [[nodiscard]] std::string rebind_status_text() const;

    void mark_controls_dirty() noexcept { controls_dirty_ = true; }
    [[nodiscard]] bool consume_controls_dirty() noexcept;

    // Post-rebind and post-menu-dismissal swallow-until-release helpers
    void apply_keyboard_swallow(sim::KeyboardState& kb, bool keyboard_suppressed) noexcept;
    void update_gamepad_swallow(int gp_slot, uint16_t curr_buttons) noexcept;
    void apply_gamepad_swallow(int gp_slot, sim::GamepadState& gs) const noexcept;
    void arm_gamepad_swallow_for_test(int gp_slot, uint16_t bit) noexcept;
    void arm_menu_exit_gamepad_swallow(int gp_slot, uint16_t held_mask) noexcept;
    void arm_menu_exit_gamepad_swallow_for_player_slot(std::size_t player_slot, uint16_t held_mask) noexcept;
    void swallow_held_gamepad_buttons_for_gp_slot(int gp_slot) noexcept;
    void swallow_held_gamepad_buttons_for_player_slot(std::size_t player_slot) noexcept;
    void swallow_all_held_gamepad_buttons() noexcept;

private:
    struct RebindState {
        bool active{false};
        bool is_gamepad{false};
        bool add_secondary{false};
        std::size_t player_slot{0u};
        int gamepad_slot{-1};
        ControlAction action{ControlAction::Jump};
        uint16_t prev_gamepad_mask{0u};
    };

    void open_gamepad(SDL_JoystickID id);
    void close_gamepad(SDL_JoystickID id);
    [[nodiscard]] int find_gamepad_slot_by_instance_id(uint32_t id) const noexcept;
    [[nodiscard]] int resolve_player_slot_for_gamepad(int gp_slot) const noexcept;
    void complete_claim_with_gamepad(int gp_slot, uint16_t curr_mask) noexcept;
    [[nodiscard]] sim::KeyboardState poll_keyboard_state() const noexcept;
    [[nodiscard]] sim::GamepadState poll_gamepad_state(SDL_Gamepad* handle) const noexcept;

    GamepadSlotTable slot_table_{};
    std::array<SDL_Gamepad*, GamepadSlotTable::kMaxSlots> handles_{};
    std::array<bool, GamepadSlotTable::kMaxSlots> virtual_pad_{};
    std::array<PlayerInputSlot, sim::kMaxPlayers> slots_{};
    std::array<bool, sim::kMaxPlayers> slot_manual_{};
    ControlsConfig controls_{ControlsConfig::defaults()};
    RebindState rebind_{};
    bool claim_active_{false};
    std::size_t claim_target_slot_{0u};
    std::array<uint16_t, GamepadSlotTable::kMaxSlots> claim_baseline_masks_{};
    sim::KeyCode swallow_key_{sim::KeyCode::None};
    int swallow_gamepad_slot_{-1};
    uint16_t swallow_gamepad_bit_{0u};
    std::array<uint16_t, GamepadSlotTable::kMaxSlots> menu_swallow_masks_{};
    bool controls_dirty_{false};
    std::array<bool, GamepadSlotTable::kMaxSlots> prev_gp_start_{};
    bool pending_start_press_{false};
    int pending_start_gp_slot_{-1};
    std::array<bool, GamepadSlotTable::kMaxSlots> prev_gp_cancel_{};
    bool pending_cancel_press_{false};
    int pending_cancel_gp_slot_{-1};
    std::array<uint16_t, GamepadSlotTable::kMaxSlots> prev_couch_buttons_{};
    std::array<uint16_t, GamepadSlotTable::kMaxSlots> prev_potg_skip_buttons_{};
    std::array<int8_t, GamepadSlotTable::kMaxSlots> couch_stick_dir_latched_{};
    std::array<bool, GamepadSlotTable::kMaxSlots> virtual_couch_active_{};
    std::array<uint16_t, GamepadSlotTable::kMaxSlots> virtual_couch_buttons_{};
    std::array<int8_t, GamepadSlotTable::kMaxSlots> virtual_couch_stick_x_{};
    uint8_t newly_connected_gp_mask_{0u};
};

struct NonPausingStartImGuiNavFlags {
    bool enable_gamepad{false};
    bool enable_keyboard{false};
};

[[nodiscard]] NonPausingStartImGuiNavFlags resolve_non_pausing_start_imgui_nav_flags(
    bool filter_active,
    InputSourceKind owner_kind) noexcept;

[[nodiscard]] bool should_forward_event_to_imgui_during_non_pausing_start(
    const SDL_Event& ev,
    const InputDriver& input,
    bool filter_active,
    std::size_t owner_slot,
    bool want_text_input) noexcept;

[[nodiscard]] bool should_forward_event_to_imgui_during_local_setup(
    const SDL_Event& ev,
    const InputDriver& input,
    bool local_setup_active,
    bool want_text_input) noexcept;

[[nodiscard]] bool auto_assign_gamepad_to_local_lobby(
    InputDriver& input,
    int gp_slot,
    int& local_player_count,
    std::array<bool, sim::kMaxPlayers>& local_player_ready) noexcept;

[[nodiscard]] CouchLobbyApplyResult apply_couch_lobby_actions(
    const std::array<CouchPadAction, GamepadSlotTable::kMaxSlots>& actions,
    InputDriver& input,
    int& local_player_count,
    std::array<sim::CharacterId, sim::kMaxPlayers>& roster,
    std::array<uint8_t, sim::kMaxPlayers>& local_color_slots,
    std::array<bool, sim::kMaxPlayers>& local_player_ready,
    bool& show_setup_move_list,
    uint8_t& move_list_owner_slot,
    sim::CharacterId& move_list_preview_char) noexcept;

}  // namespace edgecase::app

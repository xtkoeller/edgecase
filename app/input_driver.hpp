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

    [[nodiscard]] sim::FrameInputs poll_frame_inputs(bool suppress_keyboard);
    [[nodiscard]] bool consume_start_pressed() noexcept;
    [[nodiscard]] bool consume_gamepad_cancel_pressed() noexcept;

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

    [[nodiscard]] std::size_t connected_gamepad_count() const noexcept { return slot_table_.connected_count(); }
    [[nodiscard]] bool is_gamepad_slot_connected(std::size_t idx) const noexcept { return slot_table_.is_connected(idx); }
    [[nodiscard]] const char* gamepad_name(std::size_t idx) const noexcept { return slot_table_.name(idx); }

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
    [[nodiscard]] sim::KeyboardState poll_keyboard_state() const noexcept;
    [[nodiscard]] sim::GamepadState poll_gamepad_state(SDL_Gamepad* handle) const noexcept;

    GamepadSlotTable slot_table_{};
    std::array<SDL_Gamepad*, GamepadSlotTable::kMaxSlots> handles_{};
    std::array<PlayerInputSlot, sim::kMaxPlayers> slots_{};
    std::array<bool, sim::kMaxPlayers> slot_manual_{};
    ControlsConfig controls_{ControlsConfig::defaults()};
    RebindState rebind_{};
    sim::KeyCode swallow_key_{sim::KeyCode::None};
    int swallow_gamepad_slot_{-1};
    uint16_t swallow_gamepad_bit_{0u};
    std::array<uint16_t, GamepadSlotTable::kMaxSlots> menu_swallow_masks_{};
    bool controls_dirty_{false};
    bool prev_any_start_{false};
    bool pending_start_press_{false};
    bool prev_any_cancel_{false};
    bool pending_cancel_press_{false};
};

}  // namespace edgecase::app

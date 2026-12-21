#pragma once

#include "sim/input.hpp"
#include "sim/input_map.hpp"

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_gamepad.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace edgecase::app {

enum class InputSourceKind : uint8_t {
    None = 0,
    KeyboardP1 = 1,
    KeyboardP2 = 2,
    Gamepad = 3,
    Dummy = 4,
};

struct PlayerInputSlot {
    InputSourceKind kind{InputSourceKind::None};
    int gamepad_slot{0};
    bool tap_jump_enabled{false};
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
    void configure_defaults_for_local(uint8_t player_count) noexcept;

    [[nodiscard]] sim::FrameInputs poll_frame_inputs(bool suppress_keyboard);
    [[nodiscard]] bool consume_start_pressed() noexcept;

    [[nodiscard]] std::array<PlayerInputSlot, sim::kMaxPlayers>& slots() noexcept { return slots_; }
    [[nodiscard]] const std::array<PlayerInputSlot, sim::kMaxPlayers>& slots() const noexcept { return slots_; }
    void mark_slot_manually_edited(std::size_t slot) noexcept {
        if (slot < sim::kMaxPlayers) {
            slot_manual_[slot] = true;
        }
    }

    [[nodiscard]] std::size_t connected_gamepad_count() const noexcept { return gamepads_.size(); }
    [[nodiscard]] const char* gamepad_name(std::size_t idx) const noexcept;

private:
    struct GamepadEntry {
        SDL_JoystickID instance_id{0};
        SDL_Gamepad* handle{nullptr};
        std::string name{};
    };

    void open_gamepad(SDL_JoystickID id);
    void close_gamepad(SDL_JoystickID id);
    [[nodiscard]] sim::KeyboardState poll_keyboard_state() const noexcept;
    [[nodiscard]] sim::GamepadState poll_gamepad_state(const GamepadEntry& entry) const noexcept;

    std::vector<GamepadEntry> gamepads_{};
    std::array<PlayerInputSlot, sim::kMaxPlayers> slots_{};
    std::array<bool, sim::kMaxPlayers> slot_manual_{};
    bool prev_any_start_{false};
    bool pending_start_press_{false};
};

}  // namespace edgecase::app

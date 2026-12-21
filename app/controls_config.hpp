#pragma once

#include "sim/input.hpp"
#include "sim/input_map.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace edgecase::app {

enum class ControlAction : uint8_t {
    MoveLeft = 0,
    MoveRight = 1,
    MoveUp = 2,
    MoveDown = 3,
    WalkMod = 4,
    Jump = 5,
    Attack = 6,
    Special = 7,
    Shield = 8,
    Grab = 9,
    Taunt = 10,
};

struct PlayerControlProfile {
    sim::KeyboardBinding keyboard{sim::default_keyboard_p1_binding()};
    sim::GamepadBinding gamepad{sim::default_gamepad_binding()};
};

struct ControlsConfig {
    std::array<PlayerControlProfile, sim::kMaxPlayers> profiles{};

    [[nodiscard]] static ControlsConfig defaults() noexcept;
};

[[nodiscard]] const char* control_action_name(ControlAction action) noexcept;
[[nodiscard]] const char* key_code_name(sim::KeyCode key) noexcept;
[[nodiscard]] const char* gamepad_button_name(sim::GamepadButton btn) noexcept;
[[nodiscard]] std::string gamepad_mask_label(uint16_t mask);

[[nodiscard]] sim::KeyCode* keyboard_action_slot(sim::KeyboardBinding& kb, ControlAction action) noexcept;
[[nodiscard]] const sim::KeyCode* keyboard_action_slot(const sim::KeyboardBinding& kb, ControlAction action) noexcept;
[[nodiscard]] uint16_t* gamepad_action_mask(sim::GamepadBinding& gp, ControlAction action) noexcept;
[[nodiscard]] const uint16_t* gamepad_action_mask(const sim::GamepadBinding& gp, ControlAction action) noexcept;

// Returns the lowest newly-pressed bindable gamepad button bit (excluding Start), or 0 if none.
[[nodiscard]] uint16_t find_fresh_bindable_gamepad_button(uint16_t prev_mask, uint16_t curr_mask) noexcept;

[[nodiscard]] std::string serialize_controls_json(const ControlsConfig& cfg);
[[nodiscard]] bool deserialize_controls_json(const std::string& json_text, ControlsConfig& out_cfg);

[[nodiscard]] bool save_controls_file(const std::string& path, const ControlsConfig& cfg);
[[nodiscard]] bool load_controls_file(const std::string& path, ControlsConfig& out_cfg);

}  // namespace edgecase::app

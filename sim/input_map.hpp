#pragma once

#include "sim/input.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace edgecase::sim {

enum class KeyCode : uint16_t {
    None = 0,
    A, B, C, D, E, F, G, H, I, J, K, L, M,
    N, O, P, Q, R, S, T, U, V, W, X, Y, Z,
    Digit0, Digit1, Digit2, Digit3, Digit4,
    Digit5, Digit6, Digit7, Digit8, Digit9,
    ArrowUp, ArrowDown, ArrowLeft, ArrowRight,
    Space, Enter, LeftShift, RightShift, LeftCtrl, RightCtrl,
    Tab, Comma, Period, Slash, Semicolon, Quote,
    BracketLeft, BracketRight, Escape,
    Count,
};

inline constexpr std::size_t kKeyCodeCount = static_cast<std::size_t>(KeyCode::Count);

struct KeyboardState {
    std::array<uint8_t, kKeyCodeCount> down{};

    constexpr void set(KeyCode key, bool pressed) noexcept {
        const std::size_t idx = static_cast<std::size_t>(key);
        if (idx > 0u && idx < kKeyCodeCount) {
            down[idx] = pressed ? static_cast<uint8_t>(1u) : static_cast<uint8_t>(0u);
        }
    }

    [[nodiscard]] constexpr bool is_down(KeyCode key) const noexcept {
        const std::size_t idx = static_cast<std::size_t>(key);
        return idx > 0u && idx < kKeyCodeCount && down[idx] != 0u;
    }
};

struct KeyboardBinding {
    KeyCode move_left{KeyCode::A};
    KeyCode move_right{KeyCode::D};
    KeyCode move_up{KeyCode::W};
    KeyCode move_down{KeyCode::S};
    KeyCode walk_modifier{KeyCode::LeftShift};
    KeyCode jump{KeyCode::Space};
    KeyCode attack{KeyCode::J};
    KeyCode special{KeyCode::K};
    KeyCode shield{KeyCode::L};
    KeyCode grab{KeyCode::I};
    KeyCode taunt{KeyCode::U};
    int8_t walk_stick_mag{70};
    uint8_t tap_jump{0};
};

[[nodiscard]] constexpr KeyboardBinding default_keyboard_p1_binding() noexcept {
    return KeyboardBinding{};
}

[[nodiscard]] constexpr KeyboardBinding default_keyboard_p2_binding() noexcept {
    KeyboardBinding b{};
    b.move_left = KeyCode::ArrowLeft;
    b.move_right = KeyCode::ArrowRight;
    b.move_up = KeyCode::ArrowUp;
    b.move_down = KeyCode::ArrowDown;
    b.walk_modifier = KeyCode::RightShift;
    b.jump = KeyCode::Enter;
    b.attack = KeyCode::N;
    b.special = KeyCode::M;
    b.shield = KeyCode::Comma;
    b.grab = KeyCode::Period;
    b.taunt = KeyCode::Slash;
    b.walk_stick_mag = 70;
    b.tap_jump = 0;
    return b;
}

[[nodiscard]] constexpr PlayerInput map_keyboard_to_input(
    const KeyboardState& kb,
    const KeyboardBinding& binding) noexcept {
    PlayerInput out{};

    const bool left = kb.is_down(binding.move_left);
    const bool right = kb.is_down(binding.move_right);
    const bool up = kb.is_down(binding.move_up);
    const bool down = kb.is_down(binding.move_down);

    int32_t mag = kb.is_down(binding.walk_modifier)
                      ? static_cast<int32_t>(binding.walk_stick_mag)
                      : 127;
    if (mag < 1) {
        mag = 1;
    } else if (mag > 127) {
        mag = 127;
    }

    // SOCD neutralization: opposing keys cancel cleanly to neutral (0).
    if (left != right) {
        out.stick_x = static_cast<int8_t>(right ? mag : -mag);
        out.buttons = static_cast<uint16_t>(
            out.buttons | (right ? InputButton::Right : InputButton::Left));
    }
    if (up != down) {
        out.stick_y = static_cast<int8_t>(up ? mag : -mag);
        out.buttons = static_cast<uint16_t>(
            out.buttons | (up ? InputButton::Up : InputButton::Down));
    }

    if (kb.is_down(binding.jump)) {
        out.buttons = static_cast<uint16_t>(out.buttons | InputButton::Jump);
    }
    if (kb.is_down(binding.attack)) {
        out.buttons = static_cast<uint16_t>(out.buttons | InputButton::Attack);
    }
    if (kb.is_down(binding.special)) {
        out.buttons = static_cast<uint16_t>(out.buttons | InputButton::Special);
    }
    if (kb.is_down(binding.shield)) {
        out.buttons = static_cast<uint16_t>(out.buttons | InputButton::Shield);
    }
    if (kb.is_down(binding.grab)) {
        out.buttons = static_cast<uint16_t>(out.buttons | InputButton::Grab);
    }
    if (kb.is_down(binding.taunt)) {
        out.buttons = static_cast<uint16_t>(out.buttons | InputButton::Taunt);
    }
    if (binding.tap_jump != 0u) {
        out.buttons = static_cast<uint16_t>(out.buttons | InputButton::TapJumpEnabled);
    }

    return out;
}

enum class GamepadButton : uint8_t {
    South = 0,
    East = 1,
    West = 2,
    North = 3,
    LeftShoulder = 4,
    RightShoulder = 5,
    LeftTrigger = 6,
    RightTrigger = 7,
    DPadUp = 8,
    DPadDown = 9,
    DPadLeft = 10,
    DPadRight = 11,
    Select = 12,
    Start = 13,
    Count = 14,
};

[[nodiscard]] constexpr uint16_t gamepad_bit(GamepadButton btn) noexcept {
    const uint8_t idx = static_cast<uint8_t>(btn);
    if (idx >= static_cast<uint8_t>(GamepadButton::Count)) {
        return 0u;
    }
    return static_cast<uint16_t>(1u << idx);
}

struct GamepadState {
    int16_t left_stick_x{0};
    int16_t left_stick_y{0};
    uint16_t buttons{0};
};

struct GamepadBinding {
    uint16_t jump_mask{0};
    uint16_t attack_mask{0};
    uint16_t special_mask{0};
    uint16_t grab_mask{0};
    uint16_t shield_mask{0};
    uint16_t taunt_mask{0};
    int16_t deadzone{4915};
    uint8_t invert_y{0};
    uint8_t dpad_as_stick{1};
    uint8_t tap_jump{1};
};

[[nodiscard]] constexpr GamepadBinding default_gamepad_binding() noexcept {
    GamepadBinding b{};
    b.jump_mask = static_cast<uint16_t>(
        gamepad_bit(GamepadButton::North) | gamepad_bit(GamepadButton::West));
    b.attack_mask = gamepad_bit(GamepadButton::South);
    b.special_mask = gamepad_bit(GamepadButton::East);
    b.shield_mask = static_cast<uint16_t>(
        gamepad_bit(GamepadButton::LeftTrigger) |
        gamepad_bit(GamepadButton::RightTrigger));
    b.grab_mask = static_cast<uint16_t>(
        gamepad_bit(GamepadButton::LeftShoulder) |
        gamepad_bit(GamepadButton::RightShoulder));
    b.taunt_mask = gamepad_bit(GamepadButton::Select);
    b.deadzone = 4915;
    b.invert_y = 0;
    b.dpad_as_stick = 1;
    b.tap_jump = 1;
    return b;
}

namespace detail {

[[nodiscard]] constexpr int8_t rescale_gamepad_axis(
    int16_t raw_axis,
    int16_t deadzone,
    bool invert) noexcept {
    int32_t v = static_cast<int32_t>(raw_axis);
    if (v < -32767) {
        v = -32767;
    }
    if (invert) {
        v = -v;
    }
    int32_t dz = static_cast<int32_t>(deadzone);
    if (dz < 0) {
        dz = 0;
    }
    if (dz >= 32767) {
        return 0;
    }
    const int32_t mag = v < 0 ? -v : v;
    if (mag <= dz) {
        return 0;
    }
    const int32_t span = 32767 - dz;
    int32_t scaled = 1 + static_cast<int32_t>((static_cast<int64_t>(mag - dz) * 126) / span);
    if (scaled > 127) {
        scaled = 127;
    }
    return static_cast<int8_t>(v < 0 ? -scaled : scaled);
}

}  // namespace detail

[[nodiscard]] constexpr PlayerInput map_gamepad_to_input(
    const GamepadState& gp,
    const GamepadBinding& binding) noexcept {
    PlayerInput out{};

    out.stick_x = detail::rescale_gamepad_axis(gp.left_stick_x, binding.deadzone, false);
    out.stick_y = detail::rescale_gamepad_axis(
        gp.left_stick_y, binding.deadzone, binding.invert_y != 0u);

    const bool dpad_left = (gp.buttons & gamepad_bit(GamepadButton::DPadLeft)) != 0u;
    const bool dpad_right = (gp.buttons & gamepad_bit(GamepadButton::DPadRight)) != 0u;
    const bool dpad_up = (gp.buttons & gamepad_bit(GamepadButton::DPadUp)) != 0u;
    const bool dpad_down = (gp.buttons & gamepad_bit(GamepadButton::DPadDown)) != 0u;

    if (dpad_left) {
        out.buttons = static_cast<uint16_t>(out.buttons | InputButton::Left);
    }
    if (dpad_right) {
        out.buttons = static_cast<uint16_t>(out.buttons | InputButton::Right);
    }
    if (dpad_up) {
        out.buttons = static_cast<uint16_t>(out.buttons | InputButton::Up);
    }
    if (dpad_down) {
        out.buttons = static_cast<uint16_t>(out.buttons | InputButton::Down);
    }

    if (binding.dpad_as_stick != 0u && out.stick_x == 0 && out.stick_y == 0) {
        if (dpad_left != dpad_right) {
            out.stick_x = static_cast<int8_t>(dpad_right ? 127 : -127);
        }
        if (dpad_up != dpad_down) {
            out.stick_y = static_cast<int8_t>(dpad_up ? 127 : -127);
        }
    }

    if ((gp.buttons & binding.jump_mask) != 0u) {
        out.buttons = static_cast<uint16_t>(out.buttons | InputButton::Jump);
    }
    if ((gp.buttons & binding.attack_mask) != 0u) {
        out.buttons = static_cast<uint16_t>(out.buttons | InputButton::Attack);
    }
    if ((gp.buttons & binding.special_mask) != 0u) {
        out.buttons = static_cast<uint16_t>(out.buttons | InputButton::Special);
    }
    if ((gp.buttons & binding.shield_mask) != 0u) {
        out.buttons = static_cast<uint16_t>(out.buttons | InputButton::Shield);
    }
    if ((gp.buttons & binding.grab_mask) != 0u) {
        out.buttons = static_cast<uint16_t>(out.buttons | InputButton::Grab);
    }
    if ((gp.buttons & binding.taunt_mask) != 0u) {
        out.buttons = static_cast<uint16_t>(out.buttons | InputButton::Taunt);
    }
    if (binding.tap_jump != 0u) {
        out.buttons = static_cast<uint16_t>(out.buttons | InputButton::TapJumpEnabled);
    }

    return out;
}

}  // namespace edgecase::sim

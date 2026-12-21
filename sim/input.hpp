#pragma once

#include "sim/fixed.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace edgecase::sim {

inline constexpr std::size_t kMaxPlayers = 6;

namespace InputButton {
inline constexpr uint16_t None = 0u;
inline constexpr uint16_t Jump = static_cast<uint16_t>(1u << 0);
inline constexpr uint16_t Attack = static_cast<uint16_t>(1u << 1);
inline constexpr uint16_t Special = static_cast<uint16_t>(1u << 2);
inline constexpr uint16_t Grab = static_cast<uint16_t>(1u << 3);
inline constexpr uint16_t Shield = static_cast<uint16_t>(1u << 4);
inline constexpr uint16_t Up = static_cast<uint16_t>(1u << 5);
inline constexpr uint16_t Down = static_cast<uint16_t>(1u << 6);
inline constexpr uint16_t Left = static_cast<uint16_t>(1u << 7);
inline constexpr uint16_t Right = static_cast<uint16_t>(1u << 8);
inline constexpr uint16_t Taunt = static_cast<uint16_t>(1u << 9);
inline constexpr uint16_t TapJumpEnabled = static_cast<uint16_t>(1u << 10);
}  // namespace InputButton

struct PlayerInput {
    uint16_t buttons{0};
    int8_t stick_x{0};
    int8_t stick_y{0};

    [[nodiscard]] constexpr bool has_button(uint16_t mask) const noexcept {
        return (buttons & mask) != 0u;
    }

    [[nodiscard]] constexpr bool pressed(PlayerInput prev, uint16_t mask) const noexcept {
        return has_button(mask) && !prev.has_button(mask);
    }

    [[nodiscard]] constexpr bool released(PlayerInput prev, uint16_t mask) const noexcept {
        return !has_button(mask) && prev.has_button(mask);
    }

    [[nodiscard]] static constexpr Fixed32 stick_axis_to_fixed(int8_t axis) noexcept {
        const int32_t clamped = (axis == -128) ? -127 : static_cast<int32_t>(axis);
        return Fixed32::from_ratio(clamped, 127);
    }

    [[nodiscard]] constexpr Fixed32 stick_x_fixed() const noexcept {
        return stick_axis_to_fixed(stick_x);
    }

    [[nodiscard]] constexpr Fixed32 stick_y_fixed() const noexcept {
        return stick_axis_to_fixed(stick_y);
    }

    [[nodiscard]] constexpr bool operator==(const PlayerInput&) const noexcept = default;
};

static_assert(sizeof(PlayerInput) == 4);
static_assert(std::is_trivially_copyable_v<PlayerInput>);
static_assert(std::is_standard_layout_v<PlayerInput>);
static_assert(std::has_unique_object_representations_v<PlayerInput>);

struct FrameInputs {
    std::array<PlayerInput, kMaxPlayers> players{};

    [[nodiscard]] constexpr bool operator==(const FrameInputs&) const noexcept = default;
};

static_assert(sizeof(FrameInputs) == 24);
static_assert(std::is_trivially_copyable_v<FrameInputs>);
static_assert(std::is_standard_layout_v<FrameInputs>);
static_assert(std::has_unique_object_representations_v<FrameInputs>);

}  // namespace edgecase::sim

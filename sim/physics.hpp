#pragma once

#include "sim/fixed.hpp"
#include "sim/input.hpp"
#include "sim/state.hpp"

#include <cstddef>
#include <cstdint>

namespace edgecase::sim {

// World-scaled 1:5 from Smash 64 internal units (0.03 / 5 = 0.006, 0.051 / 5 = 0.0102)
// so decay frames (0.588 * KB) preserve Smash 64's exact ratio against hitstun (0.533 * KB).
inline constexpr Fixed32 kKbToVelScale = Fixed32::from_ratio(6, 1000);
inline constexpr Fixed32 kLaunchDecayPerFrame = Fixed32::from_ratio(51, 5000);
inline constexpr Fixed32 kTumbleKbThreshold = Fixed32::from_int(55);
inline constexpr Fixed32 kHitstunBounceRestitution = Fixed32::from_ratio(3, 4);
inline constexpr Fixed32 kHitstunMultiplier = Fixed32::from_ratio(533, 1000);
inline constexpr Fixed32 kCrouchCancelRatio = Fixed32::from_ratio(67, 100);

inline constexpr Fixed32 kShieldDrainPerFrame = Fixed32::from_ratio(12, 100);
inline constexpr Fixed32 kShieldRegenPerFrame = Fixed32::from_ratio(8, 100);

inline constexpr Fixed32 kStickDeadzone = Fixed32::from_ratio(20, 100);
inline constexpr Fixed32 kSmashStickThreshold = Fixed32::from_ratio(75, 100);
inline constexpr uint8_t kSmashTapWindow = 5u;

void release_ledge(GameState& state, std::size_t player_idx) noexcept;
void release_grab_pair(GameState& state, std::size_t player_idx) noexcept;

void step_physics_pre_combat(GameState& state, const FrameInputs& inputs) noexcept;
void step_blast_zones(GameState& state) noexcept;

}  // namespace edgecase::sim

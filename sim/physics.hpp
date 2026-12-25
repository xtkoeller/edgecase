#pragma once

#include "sim/fixed.hpp"
#include "sim/input.hpp"
#include "sim/rules.hpp"
#include "sim/state.hpp"

#include <cstddef>
#include <cstdint>

namespace edgecase::sim {

void release_ledge(GameState& state, std::size_t player_idx) noexcept;
void release_grab_pair(GameState& state, std::size_t player_idx, const SimRules& rules) noexcept;
void release_grab_pair(GameState& state, std::size_t player_idx) noexcept;

void apply_external_fighter_pull(
    FighterState& tgt,
    Fixed32 dx,
    Fixed32 dy,
    const CharacterDef& def,
    const StageDef& stage) noexcept;

bool try_trigger_ultimates(GameState& state, const FrameInputs& inputs, const SimRules& rules) noexcept;
void step_super_flash(GameState& state, const SimRules& rules) noexcept;

void step_physics_pre_combat(GameState& state, const FrameInputs& inputs, const SimRules& rules) noexcept;
void step_physics_pre_combat(GameState& state, const FrameInputs& inputs) noexcept;

void step_blast_zones(GameState& state, const SimRules& rules) noexcept;
void step_blast_zones(GameState& state) noexcept;

}  // namespace edgecase::sim

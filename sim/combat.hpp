#pragma once

#include "sim/fixed.hpp"
#include "sim/rules.hpp"
#include "sim/state.hpp"

namespace edgecase::sim {

[[nodiscard]] Fixed32 compute_smash64_knockback(
    Fixed32 post_hit_percent,
    Fixed32 damage,
    Fixed32 weight_factor,
    Fixed32 kb_scaling,
    Fixed32 kb_base,
    Fixed32 ratio) noexcept;

void step_combat(GameState& state, const SimRules& rules) noexcept;
void step_combat(GameState& state) noexcept;

}  // namespace edgecase::sim

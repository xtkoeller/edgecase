#pragma once

#include "sim/character.hpp"
#include "sim/input.hpp"
#include "sim/items.hpp"
#include "sim/rules.hpp"
#include "sim/state.hpp"

#include <array>
#include <cstdint>

namespace edgecase::sim {

[[nodiscard]] GameState init_game_state(
    uint32_t seed,
    uint8_t player_count,
    const std::array<CharacterId, kMaxPlayers>& roster,
    uint8_t starting_stocks,
    StageId stage_id,
    const SimRules& rules = default_rules(),
    bool hazards_enabled = true,
    ItemsMode items_mode = ItemsMode::Off,
    bool ultimates_enabled = false,
    uint8_t countdown_frames = 0u) noexcept;

[[nodiscard]] GameState init_game_state(
    uint32_t seed,
    uint8_t player_count,
    const std::array<CharacterId, kMaxPlayers>& roster,
    uint8_t starting_stocks = 4,
    const SimRules& rules = default_rules()) noexcept;

void step_frame(GameState& state, const FrameInputs& inputs, const SimRules& rules) noexcept;
void step_frame(GameState& state, const FrameInputs& inputs) noexcept;

[[nodiscard]] uint64_t checksum(const GameState& state) noexcept;

}  // namespace edgecase::sim

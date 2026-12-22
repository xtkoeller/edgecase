#pragma once

#include "app/session_controller.hpp"
#include "sim/rules.hpp"
#include "sim/state.hpp"

#include <array>
#include <cstdint>

namespace edgecase::app {

struct RumblePulse {
    uint16_t low_freq{0u};
    uint16_t high_freq{0u};
    uint32_t duration_ms{0u};
};

struct RumbleFrameEvents {
    std::array<RumblePulse, sim::kMaxPlayers> pulses{};
};

// Pure deterministic per-player rumble pulse computation for one simulation step.
// Filters out light hits, isolates OnlineMatch to local_online_slot, and obeys rumble_enabled.
[[nodiscard]] RumbleFrameEvents compute_rumble_pulses(
    const sim::GameState& prev,
    const sim::GameState& curr,
    const sim::SimRules& rules,
    SessionMode mode,
    uint8_t local_online_slot,
    bool rumble_enabled) noexcept;

}  // namespace edgecase::app

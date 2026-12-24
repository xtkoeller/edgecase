#pragma once

#include "sim/input.hpp"
#include "sim/rules.hpp"
#include "sim/state.hpp"

#include <cstddef>
#include <cstdint>

namespace edgecase::app {

enum class DummyBehavior : uint8_t {
    Stand = 0,
    Crouch = 1,
    FullHop = 2,
    ShortHop = 3,
    Shield = 4,
    JabSpam = 5,
    UpSpecialRecover = 6,
    CpuFight = 7,
};

enum class DummyDIMode : uint8_t {
    Neutral = 0,
    TowardCenter = 1,
    AwayFromCenter = 2,
    Up = 3,
    Down = 4,
};

enum class DummyDamageMode : uint8_t {
    Normal = 0,
    AutoReset = 1,
    Locked = 2,
};

struct DummyConfig {
    DummyBehavior behavior{DummyBehavior::Stand};
    DummyDIMode di_mode{DummyDIMode::Neutral};
    DummyDamageMode damage_mode{DummyDamageMode::Normal};
    int reset_damage_percent{0};
    int cpu_level{5};
};

void apply_dummy_di_stick(
    sim::PlayerInput& out,
    const sim::FighterState& f,
    DummyDIMode mode) noexcept;

class DummyDriver {
public:
    void reset() noexcept {
        was_in_hitlag_ = false;
        last_seen_frame_ = 0xFFFFFFFFu;
    }

    [[nodiscard]] sim::PlayerInput compute_input(
        const sim::GameState& state,
        std::size_t slot,
        const DummyConfig& cfg,
        const sim::SimRules& rules) noexcept;

private:
    bool was_in_hitlag_{false};
    uint32_t last_seen_frame_{0xFFFFFFFFu};
};

}  // namespace edgecase::app

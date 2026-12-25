#pragma once

#include "sim/fixed.hpp"
#include "sim/input.hpp"
#include "sim/rng.hpp"
#include "sim/rules.hpp"
#include "sim/state.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace edgecase::sim {

inline constexpr uint8_t kMinCpuLevel = 1u;
inline constexpr uint8_t kMaxCpuLevel = 9u;
inline constexpr uint8_t kDefaultCpuLevel = 5u;
inline constexpr std::size_t kCpuPerceptionFrames = 24u;

struct CpuLevelProfile {
    uint8_t reaction_delay_frames{12u};
    uint8_t action_cooldown_frames{11u};
    uint8_t aggression_pct{62u};
    uint8_t defense_pct{48u};
    uint8_t di_accuracy_pct{65u};
    uint8_t recovery_skill_pct{92u};
    uint8_t special_pct{50u};
    uint8_t item_interest_pct{72u};
    uint8_t edgeguard_pct{25u};
    uint8_t kill_confirm_pct{55u};
};

[[nodiscard]] constexpr CpuLevelProfile cpu_level_profile(uint8_t level) noexcept {
    constexpr std::array<CpuLevelProfile, 9> kTable = {{
        // Lv 1: Chill beginner — slow reactions, generous openings, still plays & recovers
        CpuLevelProfile{22u, 28u, 28u, 10u, 15u, 55u, 15u, 30u, 0u, 15u},
        // Lv 2
        CpuLevelProfile{19u, 23u, 36u, 17u, 25u, 68u, 22u, 40u, 4u, 22u},
        // Lv 3: Casual
        CpuLevelProfile{17u, 18u, 45u, 25u, 35u, 78u, 30u, 50u, 10u, 30u},
        // Lv 4
        CpuLevelProfile{14u, 14u, 54u, 36u, 50u, 86u, 40u, 62u, 17u, 42u},
        // Lv 5: Balanced default playtest opponent
        CpuLevelProfile{12u, 11u, 62u, 48u, 65u, 92u, 50u, 72u, 25u, 55u},
        // Lv 6
        CpuLevelProfile{10u, 8u, 69u, 58u, 76u, 95u, 59u, 79u, 37u, 67u},
        // Lv 7: Veteran
        CpuLevelProfile{9u, 6u, 76u, 68u, 85u, 98u, 68u, 85u, 50u, 78u},
        // Lv 8
        CpuLevelProfile{7u, 4u, 81u, 75u, 90u, 99u, 74u, 89u, 61u, 85u},
        // Lv 9: Sharp ace — human reaction floor (6f / 100ms), never frame-1 input reading
        CpuLevelProfile{6u, 3u, 86u, 82u, 95u, 100u, 80u, 92u, 72u, 92u},
    }};
    if (level <= kMinCpuLevel) {
        return kTable[0];
    }
    if (level >= kMaxCpuLevel) {
        return kTable[8];
    }
    return kTable[static_cast<std::size_t>(level - 1u)];
}

struct PerceivedFighter {
    Vec2 pos{};
    Vec2 vel{};
    Fixed32 damage{};
    Fixed32 shield_hp{};
    uint16_t active_move_id{0u};
    uint16_t state_frame{0u};
    ActionState action_state{ActionState::Inactive};
    int8_t facing{1};
    uint8_t grounded{0u};
    uint8_t active{0u};
    int8_t held_item{-1};
};

struct PerceivedProjectile {
    Vec2 pos{};
    Vec2 vel{};
    uint16_t move_id{0u};
    int8_t owner{-1};
    uint8_t active{0u};
    uint8_t flags{0u};
};

struct PerceivedItem {
    Vec2 pos{};
    ItemKind kind{ItemKind::None};
    ItemPhase phase{ItemPhase::Inactive};
    int8_t owner{-1};
    uint8_t flags{0u};
};

struct PerceivedWorld {
    uint32_t frame{0u};
    uint32_t stage_timer{0u};
    uint8_t hazards_enabled{0u};
    std::array<PerceivedFighter, kMaxPlayers> fighters{};
    std::array<PerceivedProjectile, kMaxProjectiles> projectiles{};
    std::array<PerceivedItem, kMaxItems> items{};
};

// Zero-allocation, pure fixed-point deterministic platform-fighter CPU controller.
class CpuBrain {
public:
    void reset(uint32_t seed) noexcept;

    [[nodiscard]] PlayerInput compute_input(
        const GameState& state,
        std::size_t self_slot,
        uint8_t level,
        const SimRules& rules) noexcept;

private:
    void record_snapshot(const GameState& state) noexcept;
    [[nodiscard]] const PerceivedWorld& read_delayed_world(uint8_t delay_frames) const noexcept;
    [[nodiscard]] bool roll_pct(uint8_t pct) noexcept;

    Xorshift32 rng_{Xorshift32::from_seed(0xC0FFEE11u)};
    std::array<PerceivedWorld, kCpuPerceptionFrames> history_{};
    std::size_t history_write_{0u};
    std::size_t history_count_{0u};
    uint32_t last_seen_frame_{0xFFFFFFFFu};

    // Hitstun / DI state
    bool was_in_hitlag_{false};
    bool di_latched_{false};
    int8_t di_stick_x_{0};
    int8_t di_stick_y_{0};

    // Recovery & ledge timers
    uint8_t ledge_wait_frames_{0u};
    uint8_t ledge_choice_{0u};
    uint8_t air_jump_cooldown_{0u};
    uint8_t up_special_delay_{0u};

    // Defense timers
    uint8_t shield_hold_frames_{0u};
    uint8_t dodge_cooldown_{0u};
    uint8_t pending_dodge_kind_{0u};  // 0 = none, 1 = roll, 2 = spotdodge
    int8_t pending_dodge_dir_{0};

    // Neutral / combat / navigation timers
    int8_t target_slot_{-1};
    uint16_t target_lock_frames_{0u};
    uint8_t decision_cooldown_{0u};
    uint8_t jump_hold_frames_{0u};
    uint8_t drop_through_cooldown_{0u};
    uint8_t cliff_jump_frames_{0u};
    uint8_t charge_hold_frames_{0u};
    uint8_t inhale_hold_frames_{0u};
    uint8_t carry_wait_frames_{0u};
    uint8_t carry_decision_{0u};  // 0 = undecided, 1 = swallow-copy, 2 = spit-star
    uint8_t last_chosen_move_{0u};
    uint8_t repeat_count_{0u};
    int8_t strafe_bias_{1};
    uint8_t strafe_timer_{0u};
    int8_t tier_exit_dir_{0};
    uint8_t tier_exit_mode_{0u};  // 0 = none, 1 = climb, 2 = drop
};

}  // namespace edgecase::sim

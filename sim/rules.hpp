#pragma once

#include "sim/character.hpp"
#include "sim/fixed.hpp"
#include "sim/moves.hpp"
#include "sim/stage.hpp"

#include <array>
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
inline constexpr Fixed32 kDefaultSdiDistance = Fixed32::from_ratio(35, 100);
inline constexpr Angle16 kDefaultDiMaxAngle = degrees_to_bam(18);

inline constexpr Fixed32 kShieldDrainPerFrame = Fixed32::from_ratio(12, 100);
inline constexpr Fixed32 kShieldRegenPerFrame = Fixed32::from_ratio(8, 100);

inline constexpr Fixed32 kStickDeadzone = Fixed32::from_ratio(20, 100);
inline constexpr Fixed32 kSmashStickThreshold = Fixed32::from_ratio(75, 100);
inline constexpr uint8_t kSmashTapWindow = 5u;

struct PhysicsTuning {
    Fixed32 kb_to_vel_scale{kKbToVelScale};
    Fixed32 launch_decay_per_frame{kLaunchDecayPerFrame};
    Fixed32 tumble_kb_threshold{kTumbleKbThreshold};
    Fixed32 hitstun_bounce_restitution{kHitstunBounceRestitution};
    Fixed32 hitstun_multiplier{kHitstunMultiplier};
    Fixed32 crouch_cancel_ratio{kCrouchCancelRatio};
    Fixed32 hitlag_scale{Fixed32::one()};
    Fixed32 sdi_distance{kDefaultSdiDistance};
    Angle16 di_max_angle{kDefaultDiMaxAngle};
    uint16_t _pad_angle{0};
    Fixed32 shield_drain_per_frame{kShieldDrainPerFrame};
    Fixed32 shield_regen_per_frame{kShieldRegenPerFrame};
    Fixed32 stick_deadzone{kStickDeadzone};
    Fixed32 smash_stick_threshold{kSmashStickThreshold};
    uint8_t smash_tap_window{kSmashTapWindow};
    std::array<uint8_t, 3> _pad_tail{0, 0, 0};
};

// Read-only match configuration bundle (lives strictly outside GameState / rollback snapshots).
struct SimRules {
    PhysicsTuning physics{};
    std::array<CharacterDef, kCharacterCount> characters{};
    std::array<StageDef, kStageCount> stages{};
    std::array<MoveDef, kMoveCount> moves{};

    [[nodiscard]] static constexpr SimRules defaults() noexcept {
        SimRules r{};
        r.physics = PhysicsTuning{};
        r.characters = detail::kCharacterDefs;
        r.stages = detail::kStageDefs;
        r.moves = detail::kMoveDefs;
        return r;
    }

    [[nodiscard]] constexpr const CharacterDef& character(CharacterId id) const noexcept {
        const std::size_t idx = static_cast<std::size_t>(id);
        if (idx < kCharacterCount) {
            return characters[idx];
        }
        return characters[static_cast<std::size_t>(CharacterId::Base)];
    }

    [[nodiscard]] constexpr const StageDef& stage(StageId id) const noexcept {
        const std::size_t idx = static_cast<std::size_t>(id);
        if (idx < kStageCount) {
            return stages[idx];
        }
        return stages[static_cast<std::size_t>(StageId::Arena)];
    }

    [[nodiscard]] constexpr const MoveDef& move(MoveId id) const noexcept {
        const std::size_t idx = static_cast<std::size_t>(id);
        if (idx < kMoveCount) {
            return moves[idx];
        }
        return moves[static_cast<std::size_t>(MoveId::None)];
    }
};

namespace detail {

inline constexpr SimRules kDefaultSimRules = SimRules::defaults();

constexpr void fnv1a_mix_u64(uint64_t& hash, uint64_t value) noexcept {
    constexpr uint64_t kFnvPrime = 1099511628211ULL;
    for (int i = 0; i < 8; ++i) {
        hash ^= static_cast<uint64_t>((value >> (i * 8)) & 0xFFu);
        hash *= kFnvPrime;
    }
}

constexpr void fnv1a_mix_i32(uint64_t& hash, int32_t value) noexcept {
    fnv1a_mix_u64(hash, static_cast<uint32_t>(value));
}

constexpr void fnv1a_mix_fixed(uint64_t& hash, Fixed32 value) noexcept {
    fnv1a_mix_i32(hash, value.raw);
}

constexpr void fnv1a_mix_vec2(uint64_t& hash, Vec2 v) noexcept {
    fnv1a_mix_fixed(hash, v.x);
    fnv1a_mix_fixed(hash, v.y);
}

constexpr void fnv1a_mix_vec3(uint64_t& hash, Vec3 v) noexcept {
    fnv1a_mix_fixed(hash, v.x);
    fnv1a_mix_fixed(hash, v.y);
    fnv1a_mix_fixed(hash, v.z);
}

}  // namespace detail

[[nodiscard]] constexpr const SimRules& default_rules() noexcept {
    return detail::kDefaultSimRules;
}

[[nodiscard]] constexpr uint64_t checksum_rules(const SimRules& rules) noexcept {
    uint64_t h = 14695981039346656037ULL;

    const PhysicsTuning& p = rules.physics;
    detail::fnv1a_mix_fixed(h, p.kb_to_vel_scale);
    detail::fnv1a_mix_fixed(h, p.launch_decay_per_frame);
    detail::fnv1a_mix_fixed(h, p.tumble_kb_threshold);
    detail::fnv1a_mix_fixed(h, p.hitstun_bounce_restitution);
    detail::fnv1a_mix_fixed(h, p.hitstun_multiplier);
    detail::fnv1a_mix_fixed(h, p.crouch_cancel_ratio);
    detail::fnv1a_mix_fixed(h, p.hitlag_scale);
    detail::fnv1a_mix_fixed(h, p.sdi_distance);
    detail::fnv1a_mix_u64(h, p.di_max_angle);
    detail::fnv1a_mix_fixed(h, p.shield_drain_per_frame);
    detail::fnv1a_mix_fixed(h, p.shield_regen_per_frame);
    detail::fnv1a_mix_fixed(h, p.stick_deadzone);
    detail::fnv1a_mix_fixed(h, p.smash_stick_threshold);
    detail::fnv1a_mix_u64(h, p.smash_tap_window);

    for (const CharacterDef& c : rules.characters) {
        detail::fnv1a_mix_fixed(h, c.weight_factor);
        detail::fnv1a_mix_fixed(h, c.gravity);
        detail::fnv1a_mix_fixed(h, c.max_fall_speed);
        detail::fnv1a_mix_fixed(h, c.fast_fall_speed);
        detail::fnv1a_mix_fixed(h, c.walk_speed);
        detail::fnv1a_mix_fixed(h, c.run_speed);
        detail::fnv1a_mix_fixed(h, c.ground_accel);
        detail::fnv1a_mix_fixed(h, c.ground_friction);
        detail::fnv1a_mix_fixed(h, c.air_speed);
        detail::fnv1a_mix_fixed(h, c.air_accel);
        detail::fnv1a_mix_fixed(h, c.air_friction);
        detail::fnv1a_mix_fixed(h, c.full_hop_vel);
        detail::fnv1a_mix_fixed(h, c.short_hop_vel);
        detail::fnv1a_mix_fixed(h, c.double_jump_vel);
        detail::fnv1a_mix_fixed(h, c.ecb_half_width);
        detail::fnv1a_mix_fixed(h, c.ecb_height);
        detail::fnv1a_mix_fixed(h, c.ledge_grab_offset_x);
        detail::fnv1a_mix_fixed(h, c.ledge_grab_offset_y);
        detail::fnv1a_mix_fixed(h, c.ledge_grab_half_w);
        detail::fnv1a_mix_fixed(h, c.ledge_grab_half_h);
        detail::fnv1a_mix_u64(h, c.max_jumps);
        detail::fnv1a_mix_u64(h, c.jumpsquat_frames);
        for (const Vec3& off : c.rest_offsets) {
            detail::fnv1a_mix_vec3(h, off);
        }
        for (const HurtboxDef& hb : c.hurtboxes) {
            detail::fnv1a_mix_u64(h, static_cast<uint8_t>(hb.bone));
            detail::fnv1a_mix_vec3(h, hb.local_offset);
            detail::fnv1a_mix_fixed(h, hb.radius);
        }
    }

    for (const StageDef& s : rules.stages) {
        detail::fnv1a_mix_fixed(h, s.floor_x_min);
        detail::fnv1a_mix_fixed(h, s.floor_x_max);
        detail::fnv1a_mix_fixed(h, s.floor_y);
        detail::fnv1a_mix_fixed(h, s.bottom_y);
        detail::fnv1a_mix_u64(h, s.platform_count);
        for (const PlatformDef& pl : s.platforms) {
            detail::fnv1a_mix_fixed(h, pl.x_min);
            detail::fnv1a_mix_fixed(h, pl.x_max);
            detail::fnv1a_mix_fixed(h, pl.y);
        }
        for (const LedgeDef& ld : s.ledges) {
            detail::fnv1a_mix_vec2(h, ld.grab_pos);
            detail::fnv1a_mix_vec2(h, ld.stand_pos);
            detail::fnv1a_mix_i32(h, ld.facing);
        }
        detail::fnv1a_mix_fixed(h, s.blast_x_min);
        detail::fnv1a_mix_fixed(h, s.blast_x_max);
        detail::fnv1a_mix_fixed(h, s.blast_y_min);
        detail::fnv1a_mix_fixed(h, s.blast_y_max);
        detail::fnv1a_mix_vec2(h, s.respawn_pos);
    }

    for (const MoveDef& m : rules.moves) {
        detail::fnv1a_mix_u64(h, static_cast<uint16_t>(m.id));
        detail::fnv1a_mix_u64(h, m.total_frames);
        detail::fnv1a_mix_u64(h, m.landing_lag_frames);
        detail::fnv1a_mix_u64(h, m.is_aerial);
        detail::fnv1a_mix_u64(h, m.spawns_projectile);
        detail::fnv1a_mix_u64(h, m.projectile_spawn_frame);
        detail::fnv1a_mix_u64(h, m.grants_up_special_boost);
        detail::fnv1a_mix_fixed(h, m.boost_vel_x);
        detail::fnv1a_mix_fixed(h, m.boost_vel_y);
        detail::fnv1a_mix_fixed(h, m.proj_speed);
        detail::fnv1a_mix_u64(h, m.proj_lifetime);
        detail::fnv1a_mix_u64(h, m.hitbox_count);
        for (const HitboxDef& hb : m.hitboxes) {
            detail::fnv1a_mix_u64(h, static_cast<uint8_t>(hb.bone));
            detail::fnv1a_mix_vec3(h, hb.local_offset);
            detail::fnv1a_mix_fixed(h, hb.radius);
            detail::fnv1a_mix_u64(h, hb.start_frame);
            detail::fnv1a_mix_u64(h, hb.end_frame);
            detail::fnv1a_mix_fixed(h, hb.damage);
            detail::fnv1a_mix_fixed(h, hb.kb_base);
            detail::fnv1a_mix_fixed(h, hb.kb_scaling);
            detail::fnv1a_mix_u64(h, hb.launch_angle);
            detail::fnv1a_mix_u64(h, hb.priority);
            detail::fnv1a_mix_u64(h, hb.is_grab);
            detail::fnv1a_mix_u64(h, hb.unblockable);
        }
    }

    return h;
}

}  // namespace edgecase::sim

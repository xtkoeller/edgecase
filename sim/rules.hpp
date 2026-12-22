#pragma once

#include "sim/anim_bank.hpp"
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
    uint8_t air_dodge_enabled{1};
    uint8_t air_dodge_helpless{1};
    uint8_t l_cancel_enabled{1};
    uint8_t teching_enabled{1};
    std::array<uint8_t, 3> _pad_tail{0, 0, 0};
};

// Read-only match configuration bundle (lives strictly outside GameState / rollback snapshots).
struct SimRules {
    PhysicsTuning physics{};
    std::array<CharacterDef, kCharacterCount> characters{};
    std::array<StageDef, kStageCount> stages{};
    const AnimBank* anim_bank{nullptr};

    [[nodiscard]] static constexpr SimRules defaults() noexcept {
        SimRules r{};
        r.physics = PhysicsTuning{};
        r.characters = detail::kCharacterDefs;
        r.stages = detail::kStageDefs;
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

    [[nodiscard]] constexpr const MoveDef& move(CharacterId cid, MoveId mid) const noexcept {
        const CharacterDef& ch = character(cid);
        const std::size_t idx = static_cast<std::size_t>(mid);
        if (idx < kMoveCount) {
            return ch.moves[idx];
        }
        return ch.moves[static_cast<std::size_t>(MoveId::None)];
    }

    [[nodiscard]] constexpr const MoveDef& move(MoveId mid) const noexcept {
        return move(CharacterId::Base, mid);
    }
};

static_assert(sizeof(SimRules) <= 48u * 1024u);

constexpr void sanitize_stage_def(StageDef& s) noexcept {
    using F = Fixed32;
    s.floor_x_min = clamp(s.floor_x_min, F::from_int(-60), F::from_int(56));
    s.floor_x_max = clamp(s.floor_x_max, F::from_int(-56), F::from_int(60));
    if (s.floor_x_max < s.floor_x_min + F::from_int(4)) {
        const F mid = (s.floor_x_min + s.floor_x_max) / F::from_int(2);
        s.floor_x_min = clamp(mid - F::from_int(2), F::from_int(-60), F::from_int(56));
        s.floor_x_max = s.floor_x_min + F::from_int(4);
    }

    s.floor_y = clamp(s.floor_y, F::from_int(-20), F::from_int(20));
    s.bottom_y = clamp(s.bottom_y, s.floor_y - F::from_int(25), s.floor_y - F::one());

    if (s.platform_count > static_cast<uint8_t>(kMaxPlatforms)) {
        s.platform_count = static_cast<uint8_t>(kMaxPlatforms);
    }
    for (std::size_t p = 0; p < static_cast<std::size_t>(s.platform_count); ++p) {
        PlatformDef& pl = s.platforms[p];
        pl.x_min = clamp(pl.x_min, F::from_int(-60), F::from_int(59));
        pl.x_max = clamp(pl.x_max, F::from_int(-59), F::from_int(60));
        if (pl.x_max < pl.x_min + F::one()) {
            pl.x_max = pl.x_min + F::one();
        }
        pl.y = clamp(pl.y, s.floor_y + F::from_ratio(5, 10), s.floor_y + F::from_int(25));
    }
    for (std::size_t p = static_cast<std::size_t>(s.platform_count); p < kMaxPlatforms; ++p) {
        s.platforms[p] = PlatformDef{};
    }

    for (std::size_t l = 0; l < kMaxLedges; ++l) {
        LedgeDef& ld = s.ledges[l];
        ld.grab_pos.x = clamp(ld.grab_pos.x, F::from_int(-60), F::from_int(60));
        ld.grab_pos.y = clamp(ld.grab_pos.y, F::from_int(-25), F::from_int(25));
        ld.stand_pos.x = clamp(ld.stand_pos.x, s.floor_x_min, s.floor_x_max);
        ld.stand_pos.y = clamp(ld.stand_pos.y, F::from_int(-25), F::from_int(25));
        if (ld.facing == 0) {
            ld.facing = (l == 0u) ? static_cast<int8_t>(1) : static_cast<int8_t>(-1);
        } else {
            ld.facing = (ld.facing > 0) ? static_cast<int8_t>(1) : static_cast<int8_t>(-1);
        }
    }

    s.blast_x_min = clamp(s.blast_x_min, F::from_int(-120), s.floor_x_min - F::from_int(4));
    s.blast_x_max = clamp(s.blast_x_max, s.floor_x_max + F::from_int(4), F::from_int(120));
    s.blast_y_min = clamp(s.blast_y_min, F::from_int(-120), s.bottom_y - F::from_int(4));
    s.blast_y_max = clamp(s.blast_y_max, s.floor_y + F::from_int(10), F::from_int(120));

    s.respawn_pos.x = clamp(s.respawn_pos.x, s.floor_x_min + F::one(), s.floor_x_max - F::one());
    s.respawn_pos.y = clamp(s.respawn_pos.y, s.floor_y + F::from_int(2), s.blast_y_max - F::from_int(2));
}

constexpr void sanitize_character_def(CharacterDef& c) noexcept {
    using F = Fixed32;
    c.weight_factor = clamp(c.weight_factor, F::from_ratio(25, 100), F::from_int(3));
    c.gravity = clamp(c.gravity, F::from_ratio(4, 1000), F::from_ratio(25, 100));
    c.max_fall_speed = clamp(c.max_fall_speed, F::from_ratio(10, 100), F::from_int(2));
    c.fast_fall_speed = clamp(c.fast_fall_speed, c.max_fall_speed, F::from_ratio(25, 10));

    c.walk_speed = clamp(c.walk_speed, F::from_ratio(2, 100), F::one());
    c.run_speed = clamp(c.run_speed, c.walk_speed, F::from_ratio(15, 10));
    c.ground_accel = clamp(c.ground_accel, F::from_ratio(5, 1000), F::from_ratio(5, 10));
    c.ground_friction = clamp(c.ground_friction, F::from_ratio(2, 1000), F::from_ratio(5, 10));

    c.air_speed = clamp(c.air_speed, F::from_ratio(2, 100), F::one());
    c.air_accel = clamp(c.air_accel, F::from_ratio(2, 1000), F::from_ratio(5, 10));
    c.air_friction = clamp(c.air_friction, F::zero(), F::from_ratio(5, 10));

    c.full_hop_vel = clamp(c.full_hop_vel, F::from_ratio(10, 100), F::from_int(2));
    c.short_hop_vel = clamp(c.short_hop_vel, F::from_ratio(5, 100), c.full_hop_vel);
    c.double_jump_vel = clamp(c.double_jump_vel, F::from_ratio(10, 100), F::from_int(2));

    c.ecb_half_width = clamp(c.ecb_half_width, F::from_ratio(15, 100), F::from_int(2));
    c.ecb_height = clamp(c.ecb_height, F::from_ratio(50, 100), F::from_int(4));

    c.ledge_grab_offset_x = clamp(c.ledge_grab_offset_x, F::zero(), F::from_int(3));
    c.ledge_grab_offset_y = clamp(c.ledge_grab_offset_y, F::from_ratio(20, 100), F::from_int(4));
    c.ledge_grab_half_w = clamp(c.ledge_grab_half_w, F::from_ratio(10, 100), F::from_int(2));
    c.ledge_grab_half_h = clamp(c.ledge_grab_half_h, F::from_ratio(10, 100), F::from_int(2));

    if (c.max_jumps < 1u) {
        c.max_jumps = 1u;
    } else if (c.max_jumps > 8u) {
        c.max_jumps = 8u;
    }
    if (c.jumpsquat_frames < 1u) {
        c.jumpsquat_frames = 1u;
    } else if (c.jumpsquat_frames > 15u) {
        c.jumpsquat_frames = 15u;
    }
    if (static_cast<uint8_t>(c.anim_style) > static_cast<uint8_t>(AnimStyle::Heavy)) {
        c.anim_style = AnimStyle::Balanced;
    }

    for (std::size_t b = 0; b < kBoneCount; ++b) {
        c.rest_offsets[b].x = clamp(c.rest_offsets[b].x, F::from_int(-2), F::from_int(2));
        c.rest_offsets[b].y = clamp(c.rest_offsets[b].y, F::from_int(-2), F::from_int(2));
        c.rest_offsets[b].z = clamp(c.rest_offsets[b].z, F::from_int(-2), F::from_int(2));
    }

    for (std::size_t h = 0; h < kMaxHurtboxes; ++h) {
        HurtboxDef& hb = c.hurtboxes[h];
        if (static_cast<std::size_t>(hb.bone) >= kBoneCount) {
            hb.bone = BoneId::Pelvis;
        }
        hb.local_offset.x = clamp(hb.local_offset.x, F::from_int(-2), F::from_int(2));
        hb.local_offset.y = clamp(hb.local_offset.y, F::from_int(-2), F::from_int(2));
        hb.local_offset.z = clamp(hb.local_offset.z, F::from_int(-2), F::from_int(2));
        hb.radius = clamp(hb.radius, F::from_ratio(5, 100), F::from_ratio(15, 10));
    }

    for (std::size_t idx = 0; idx < kMoveCount; ++idx) {
        MoveDef& m = c.moves[idx];
        m.id = static_cast<MoveId>(idx);
        if (idx == 0u) {
            m.total_frames = 0u;
            m.hitbox_count = 0u;
            for (std::size_t h = 0; h < kMaxHitboxesPerMove; ++h) {
                m.hitboxes[h] = HitboxDef{};
            }
            continue;
        }
        if (m.total_frames < 1u) {
            m.total_frames = 1u;
        } else if (m.total_frames > 240u) {
            m.total_frames = 240u;
        }
        if (m.landing_lag_frames > 60u) {
            m.landing_lag_frames = 60u;
        }
        m.is_aerial = (m.is_aerial != 0u) ? 1u : 0u;
        m.spawns_projectile = (m.spawns_projectile != 0u) ? 1u : 0u;
        if (m.spawns_projectile != 0u) {
            if (m.projectile_spawn_frame < 1u) {
                m.projectile_spawn_frame = 1u;
            } else if (m.projectile_spawn_frame > m.total_frames) {
                m.projectile_spawn_frame = static_cast<uint8_t>(m.total_frames > 255u ? 255u : m.total_frames);
            }
            m.proj_speed = clamp(m.proj_speed, F::from_ratio(5, 100), F::from_int(2));
            if (m.proj_lifetime < 1u) {
                m.proj_lifetime = 1u;
            } else if (m.proj_lifetime > 300u) {
                m.proj_lifetime = 300u;
            }
        }
        if (static_cast<uint8_t>(m.boost_mode) > static_cast<uint8_t>(MoveBoostMode::LungeNoHelpless)) {
            m.boost_mode = MoveBoostMode::None;
        }
        if (m.boost_frame < 1u) {
            m.boost_frame = 1u;
        } else if (m.boost_frame > m.total_frames) {
            m.boost_frame = static_cast<uint8_t>(m.total_frames > 255u ? 255u : m.total_frames);
        }
        m.boost_vel_x = clamp(m.boost_vel_x, F::from_int(-2), F::from_int(2));
        m.boost_vel_y = clamp(m.boost_vel_y, F::from_int(-2), F::from_int(2));

        if (m.hitbox_count > static_cast<uint8_t>(kMaxHitboxesPerMove)) {
            m.hitbox_count = static_cast<uint8_t>(kMaxHitboxesPerMove);
        }
        for (uint8_t h = 0u; h < m.hitbox_count; ++h) {
            HitboxDef& hb = m.hitboxes[h];
            if (static_cast<std::size_t>(hb.bone) >= kBoneCount) {
                hb.bone = BoneId::HandR;
            }
            hb.local_offset.x = clamp(hb.local_offset.x, F::from_int(-3), F::from_int(3));
            hb.local_offset.y = clamp(hb.local_offset.y, F::from_int(-3), F::from_int(3));
            hb.local_offset.z = clamp(hb.local_offset.z, F::from_int(-3), F::from_int(3));
            hb.radius = clamp(hb.radius, F::from_ratio(5, 100), F::from_ratio(25, 10));
            if (hb.start_frame > m.total_frames) {
                hb.start_frame = m.total_frames;
            }
            if (hb.end_frame < hb.start_frame) {
                hb.end_frame = hb.start_frame;
            } else if (hb.end_frame > m.total_frames) {
                hb.end_frame = m.total_frames;
            }
            hb.damage = clamp(hb.damage, F::zero(), F::from_int(99));
            hb.kb_base = clamp(hb.kb_base, F::zero(), F::from_int(250));
            hb.kb_scaling = clamp(hb.kb_scaling, F::zero(), F::from_int(5));
            hb.is_grab = (hb.is_grab != 0u) ? 1u : 0u;
            hb.unblockable = (hb.unblockable != 0u) ? 1u : 0u;
        }
        for (std::size_t h = static_cast<std::size_t>(m.hitbox_count); h < kMaxHitboxesPerMove; ++h) {
            m.hitboxes[h] = HitboxDef{};
        }
    }
}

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
    detail::fnv1a_mix_u64(h, p.air_dodge_enabled);
    detail::fnv1a_mix_u64(h, p.air_dodge_helpless);
    detail::fnv1a_mix_u64(h, p.l_cancel_enabled);
    detail::fnv1a_mix_u64(h, p.teching_enabled);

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
        detail::fnv1a_mix_u64(h, static_cast<uint8_t>(c.anim_style));
        for (const Vec3& off : c.rest_offsets) {
            detail::fnv1a_mix_vec3(h, off);
        }
        for (const HurtboxDef& hb : c.hurtboxes) {
            detail::fnv1a_mix_u64(h, static_cast<uint8_t>(hb.bone));
            detail::fnv1a_mix_vec3(h, hb.local_offset);
            detail::fnv1a_mix_fixed(h, hb.radius);
        }
        for (const MoveDef& m : c.moves) {
            detail::fnv1a_mix_u64(h, static_cast<uint16_t>(m.id));
            detail::fnv1a_mix_u64(h, m.total_frames);
            detail::fnv1a_mix_u64(h, m.landing_lag_frames);
            detail::fnv1a_mix_u64(h, m.is_aerial);
            detail::fnv1a_mix_u64(h, m.spawns_projectile);
            detail::fnv1a_mix_u64(h, m.projectile_spawn_frame);
            detail::fnv1a_mix_u64(h, static_cast<uint8_t>(m.boost_mode));
            detail::fnv1a_mix_u64(h, m.boost_frame);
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

    if (rules.anim_bank != nullptr) {
        auto mix_clip = [&](uint64_t domain_tag, std::size_t c_idx, std::size_t slot_idx, const AnimClip& clip) {
            detail::fnv1a_mix_u64(h, domain_tag);
            detail::fnv1a_mix_u64(h, static_cast<uint64_t>(c_idx));
            detail::fnv1a_mix_u64(h, static_cast<uint64_t>(slot_idx));
            detail::fnv1a_mix_u64(h, clip.loop);
            const std::size_t kfc = (clip.keyframe_count > static_cast<uint8_t>(kMaxKeyframesPerClip))
                ? kMaxKeyframesPerClip
                : static_cast<std::size_t>(clip.keyframe_count);
            detail::fnv1a_mix_u64(h, static_cast<uint64_t>(kfc));
            for (std::size_t k = 0; k < kfc; ++k) {
                const AnimKeyframe& kf = clip.keyframes[k];
                detail::fnv1a_mix_u64(h, kf.frame);
                detail::fnv1a_mix_i32(h, kf.ease_out.p1x);
                detail::fnv1a_mix_i32(h, kf.ease_out.p1y);
                detail::fnv1a_mix_i32(h, kf.ease_out.p2x);
                detail::fnv1a_mix_i32(h, kf.ease_out.p2y);
                const std::size_t bc = (kf.key_count > static_cast<uint8_t>(kMaxKeysPerKeyframe))
                    ? kMaxKeysPerKeyframe
                    : static_cast<std::size_t>(kf.key_count);
                detail::fnv1a_mix_u64(h, static_cast<uint64_t>(bc));
                for (std::size_t b = 0; b < bc; ++b) {
                    const BoneKey& bk = kf.keys[b];
                    detail::fnv1a_mix_u64(h, static_cast<uint8_t>(bk.bone));
                    detail::fnv1a_mix_vec3(h, bk.offset);
                    detail::fnv1a_mix_u64(h, bk.rx);
                    detail::fnv1a_mix_u64(h, bk.ry);
                    detail::fnv1a_mix_u64(h, bk.rz);
                }
            }
        };

        for (std::size_t c = 0; c < kCharacterCount; ++c) {
            const CharacterAnimOverrides& co = rules.anim_bank->characters[c];
            for (std::size_t m = 0; m < kMoveCount; ++m) {
                if (co.moves[m].has_override != 0u) {
                    mix_clip(0xA11B0001ULL, c, m, co.moves[m].clip);
                }
            }
            for (std::size_t s_i = 0; s_i < kEditableAnimStateCount; ++s_i) {
                if (co.states[s_i].has_override != 0u) {
                    mix_clip(0xA11B0002ULL, c, s_i, co.states[s_i].clip);
                }
            }
        }
    }

    return h;
}

}  // namespace edgecase::sim

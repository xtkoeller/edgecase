#pragma once

#include "sim/fixed.hpp"
#include "sim/skeleton.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace edgecase::sim {

enum class CharacterId : uint8_t {
    Base = 0,
    Count = 1,
};

inline constexpr std::size_t kCharacterCount = static_cast<std::size_t>(CharacterId::Count);
inline constexpr std::size_t kMaxHurtboxes = 7;

struct HurtboxDef {
    BoneId bone{BoneId::Pelvis};
    Vec3 local_offset{};
    Fixed32 radius{};
};

// Read-only fighter archetype definition (Smash 64 FTAttributes equivalent).
// Never mutated during simulation and never copied into rollback snapshots.
struct CharacterDef {
    Fixed32 weight_factor{};
    Fixed32 gravity{};
    Fixed32 max_fall_speed{};
    Fixed32 fast_fall_speed{};

    Fixed32 walk_speed{};
    Fixed32 run_speed{};
    Fixed32 ground_accel{};
    Fixed32 ground_friction{};

    Fixed32 air_speed{};
    Fixed32 air_accel{};
    Fixed32 air_friction{};

    Fixed32 full_hop_vel{};
    Fixed32 short_hop_vel{};
    Fixed32 double_jump_vel{};

    Fixed32 ecb_half_width{};
    Fixed32 ecb_height{};

    Fixed32 ledge_grab_offset_x{};
    Fixed32 ledge_grab_offset_y{};
    Fixed32 ledge_grab_half_w{};
    Fixed32 ledge_grab_half_h{};

    uint8_t max_jumps{2};
    uint8_t jumpsquat_frames{4};

    // Canonical 19-bone humanoid rest offsets (+X forward, +Y up, +Z right).
    std::array<Vec3, kBoneCount> rest_offsets{};

    // Bone-attached defensive hurtboxes covering head, torso, and limbs.
    std::array<HurtboxDef, kMaxHurtboxes> hurtboxes{};
};

namespace detail {

[[nodiscard]] constexpr CharacterDef make_base_character_def() noexcept {
    using F = Fixed32;
    CharacterDef def{};

    // Balanced Smash 64 Mario/Falcon-style baseline (units/frame at 60 Hz).
    def.weight_factor = F::from_ratio(100, 100);
    def.gravity = F::from_ratio(28, 1000);
    def.max_fall_speed = F::from_ratio(45, 100);
    def.fast_fall_speed = F::from_ratio(72, 100);

    def.walk_speed = F::from_ratio(16, 100);
    def.run_speed = F::from_ratio(30, 100);
    def.ground_accel = F::from_ratio(4, 100);
    def.ground_friction = F::from_ratio(3, 100);

    def.air_speed = F::from_ratio(22, 100);
    def.air_accel = F::from_ratio(2, 100);
    def.air_friction = F::from_ratio(5, 1000);

    def.full_hop_vel = F::from_ratio(58, 100);
    def.short_hop_vel = F::from_ratio(38, 100);
    def.double_jump_vel = F::from_ratio(54, 100);

    def.ecb_half_width = F::from_ratio(40, 100);
    def.ecb_height = F::from_ratio(175, 100);

    def.ledge_grab_offset_x = F::from_ratio(55, 100);
    def.ledge_grab_offset_y = F::from_ratio(140, 100);
    def.ledge_grab_half_w = F::from_ratio(35, 100);
    def.ledge_grab_half_h = F::from_ratio(40, 100);

    def.max_jumps = 2;
    def.jumpsquat_frames = 4;

    // Symmetric ~1.75-unit-tall humanoid bind rig (feet at y = 0.00, head at y = 1.75).
    def.rest_offsets[static_cast<std::size_t>(BoneId::Root)] = Vec3{F::zero(), F::zero(), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Pelvis)] = Vec3{F::zero(), F::from_ratio(90, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Spine)] = Vec3{F::zero(), F::from_ratio(20, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Chest)] = Vec3{F::zero(), F::from_ratio(25, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Neck)] = Vec3{F::zero(), F::from_ratio(15, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Head)] = Vec3{F::zero(), F::from_ratio(25, 100), F::zero()};

    def.rest_offsets[static_cast<std::size_t>(BoneId::ShoulderL)] =
        Vec3{F::zero(), F::from_ratio(5, 100), F::from_ratio(-22, 100)};
    def.rest_offsets[static_cast<std::size_t>(BoneId::ElbowL)] = Vec3{F::zero(), F::from_ratio(-30, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::HandL)] = Vec3{F::zero(), F::from_ratio(-30, 100), F::zero()};

    def.rest_offsets[static_cast<std::size_t>(BoneId::ShoulderR)] =
        Vec3{F::zero(), F::from_ratio(5, 100), F::from_ratio(22, 100)};
    def.rest_offsets[static_cast<std::size_t>(BoneId::ElbowR)] = Vec3{F::zero(), F::from_ratio(-30, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::HandR)] = Vec3{F::zero(), F::from_ratio(-30, 100), F::zero()};

    def.rest_offsets[static_cast<std::size_t>(BoneId::HipL)] =
        Vec3{F::zero(), F::from_ratio(-5, 100), F::from_ratio(-14, 100)};
    def.rest_offsets[static_cast<std::size_t>(BoneId::KneeL)] = Vec3{F::zero(), F::from_ratio(-42, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::FootL)] = Vec3{F::zero(), F::from_ratio(-43, 100), F::zero()};

    def.rest_offsets[static_cast<std::size_t>(BoneId::HipR)] =
        Vec3{F::zero(), F::from_ratio(-5, 100), F::from_ratio(14, 100)};
    def.rest_offsets[static_cast<std::size_t>(BoneId::KneeR)] = Vec3{F::zero(), F::from_ratio(-42, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::FootR)] = Vec3{F::zero(), F::from_ratio(-43, 100), F::zero()};

    def.rest_offsets[static_cast<std::size_t>(BoneId::Extra)] = Vec3{F::zero(), F::zero(), F::zero()};

    def.hurtboxes[0] = HurtboxDef{BoneId::Head, Vec3::zero(), F::from_ratio(24, 100)};
    def.hurtboxes[1] = HurtboxDef{BoneId::Chest, Vec3::zero(), F::from_ratio(28, 100)};
    def.hurtboxes[2] = HurtboxDef{BoneId::Pelvis, Vec3::zero(), F::from_ratio(26, 100)};
    def.hurtboxes[3] = HurtboxDef{BoneId::ElbowL, Vec3::zero(), F::from_ratio(16, 100)};
    def.hurtboxes[4] = HurtboxDef{BoneId::ElbowR, Vec3::zero(), F::from_ratio(16, 100)};
    def.hurtboxes[5] = HurtboxDef{BoneId::KneeL, Vec3::zero(), F::from_ratio(18, 100)};
    def.hurtboxes[6] = HurtboxDef{BoneId::KneeR, Vec3::zero(), F::from_ratio(18, 100)};

    return def;
}

inline constexpr std::array<CharacterDef, kCharacterCount> kCharacterDefs = {
    make_base_character_def(),
};

}  // namespace detail

[[nodiscard]] constexpr const CharacterDef& get_character_def(CharacterId id) noexcept {
    const std::size_t idx = static_cast<std::size_t>(id);
    if (idx < kCharacterCount) {
        return detail::kCharacterDefs[idx];
    }
    return detail::kCharacterDefs[static_cast<std::size_t>(CharacterId::Base)];
}

}  // namespace edgecase::sim

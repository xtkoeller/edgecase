#pragma once

#include "sim/fixed.hpp"
#include "sim/moves.hpp"
#include "sim/skeleton.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace edgecase::sim {

enum class CharacterId : uint8_t {
    Base = 0,     // Vanguard (Balanced All-Rounder)
    Striker = 1,  // Striker  (Fastfaller Rushdown)
    Blitz = 2,    // Blitz    (3f-Jumpsquat Glass Cannon)
    Zephyr = 3,   // Zephyr   (5-Jump Aerial Acrobat)
    Titan = 4,    // Titan    (Heavyweight Bruiser)
    Quake = 5,    // Quake    (Heavyweight Siege Sentinel)
    Esper = 6,    // Esper    (Agile Psychic Prodigy)
    Civic = 7,    // Civic    (Urban Architect Trap/Toolkit Zoner)
    Fluxo = 8,    // Fluxo    (Modular Prism Exo-Shifter: Hydro / Bio / Pyro)
    Custom1 = 9,
    Custom2 = 10,
    Custom3 = 11,
    Custom4 = 12,
    Custom5 = 13,
    Custom6 = 14,
    Count = 15,
};

inline constexpr std::size_t kBuiltInCharacterCount = 9u;
inline constexpr std::size_t kCharacterCount = static_cast<std::size_t>(CharacterId::Count);
inline constexpr std::size_t kMaxHurtboxes = 7;

enum class AnimStyle : uint8_t {
    Balanced = 0,
    Rushdown = 1,
    Spacie = 2,
    Floaty = 3,
    Heavy = 4,
    Siege = 5,
    Psychic = 6,
    Architect = 7,
    FluxHydro = 8,
    FluxBio = 9,
    FluxPyro = 10,
};

struct HurtboxDef {
    BoneId bone{BoneId::Pelvis};
    Vec3 local_offset{};
    Fixed32 radius{};
};

// Read-only fighter archetype definition (attributes, hurtboxes, rig & moveset).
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
    AnimStyle anim_style{AnimStyle::Balanced};

    // Canonical 19-bone humanoid rest offsets (+X forward, +Y up, +Z right).
    std::array<Vec3, kBoneCount> rest_offsets{};

    // Bone-attached defensive hurtboxes covering head, torso, and limbs.
    std::array<HurtboxDef, kMaxHurtboxes> hurtboxes{};

    // Complete independent 24-move kit (+ None) for this character slot.
    std::array<MoveDef, kMoveCount> moves{};
};

namespace detail {

[[nodiscard]] constexpr CharacterDef make_base_character_def() noexcept {
    using F = Fixed32;
    CharacterDef def{};

    // Balanced cyber-martial all-rounder (baseline defaults).
    def.weight_factor = F::from_ratio(100, 100);
    def.gravity = F::from_ratio(23, 1000);
    def.max_fall_speed = F::from_ratio(36, 100);
    def.fast_fall_speed = F::from_ratio(60, 100);

    def.walk_speed = F::from_ratio(16, 100);
    def.run_speed = F::from_ratio(30, 100);
    def.ground_accel = F::from_ratio(4, 100);
    def.ground_friction = F::from_ratio(3, 100);

    def.air_speed = F::from_ratio(22, 100);
    def.air_accel = F::from_ratio(2, 100);
    def.air_friction = F::from_ratio(5, 1000);

    def.full_hop_vel = F::from_ratio(53, 100);
    def.short_hop_vel = F::from_ratio(35, 100);
    def.double_jump_vel = F::from_ratio(49, 100);

    def.ecb_half_width = F::from_ratio(40, 100);
    def.ecb_height = F::from_ratio(175, 100);

    def.ledge_grab_offset_x = F::from_ratio(55, 100);
    def.ledge_grab_offset_y = F::from_ratio(140, 100);
    def.ledge_grab_half_w = F::from_ratio(68, 100);
    def.ledge_grab_half_h = F::from_ratio(70, 100);

    def.max_jumps = 2;
    def.jumpsquat_frames = 4;
    def.anim_style = AnimStyle::Balanced;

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

    def.moves = kMoveDefs;
    {
        // Differentiated Vanguard aerials: sweeping blade Fair + crisp reverse heel Bair
        auto& m = def.moves[static_cast<std::size_t>(MoveId::ForwardAir)];
        m.total_frames = 32;
        m.landing_lag_frames = 11;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(20, 100), F::zero(), F::zero()},
            F::from_ratio(44, 100), 7, 12,
            F::from_int(12), F::from_int(25), F::from_ratio(96, 100),
            degrees_to_bam(38), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::ElbowR, Vec3{F::from_ratio(6, 100), F::zero(), F::zero()},
            F::from_ratio(40, 100), 7, 12,
            F::from_int(10), F::from_int(21), F::from_ratio(86, 100),
            degrees_to_bam(38), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::BackAir)];
        m.total_frames = 29;
        m.landing_lag_frames = 11;
        m.hitboxes[0].start_frame = 6;
        m.hitboxes[0].end_frame = 10;
        m.hitboxes[0].launch_angle = degrees_to_bam(144);
        m.hitboxes[1].start_frame = 6;
        m.hitboxes[1].end_frame = 10;
        m.hitboxes[1].launch_angle = degrees_to_bam(144);
    }
    {
        // Vanguard plasma blaster charge or close melee burst (keeps spawns_projectile = 1)
        auto& m = def.moves[static_cast<std::size_t>(MoveId::NeutralSpecial)];
        m.spawns_projectile = 1;
        m.special_behavior = SpecialBehavior::BlasterChargeOrMelee;
    }
    {
        // Aegis Spiral multi-hit rising uppercut UpSpecial
        auto& m = def.moves[static_cast<std::size_t>(MoveId::UpSpecial)];
        m.total_frames = 36;
        m.special_behavior = SpecialBehavior::MultiHitRise;
        m.boost_mode = MoveBoostMode::UpSpecialHelpless;
        m.boost_frame = 4;
        m.boost_vel_x = F::from_ratio(18, 100);
        m.boost_vel_y = F::from_ratio(74, 100);
    }
    {
        // Aegis Counter timed reactive energy riposte DownSpecial
        auto& m = def.moves[static_cast<std::size_t>(MoveId::DownSpecial)];
        m.total_frames = 42;
        m.special_behavior = SpecialBehavior::CounterRiposte;
        m.boost_mode = MoveBoostMode::None;
        m.boost_vel_x = F::zero();
        m.boost_vel_y = F::zero();
    }
    return def;
}

[[nodiscard]] constexpr CharacterDef make_striker_character_def() noexcept {
    using F = Fixed32;
    CharacterDef def = make_base_character_def();

    // Tall high-velocity fastfaller rushdown archetype
    def.weight_factor = F::from_ratio(94, 100);
    def.gravity = F::from_ratio(31, 1000);
    def.max_fall_speed = F::from_ratio(45, 100);
    def.fast_fall_speed = F::from_ratio(74, 100);

    def.walk_speed = F::from_ratio(18, 100);
    def.run_speed = F::from_ratio(40, 100);
    def.ground_accel = F::from_ratio(52, 1000);
    def.ground_friction = F::from_ratio(26, 1000);

    def.air_speed = F::from_ratio(25, 100);
    def.air_accel = F::from_ratio(24, 1000);
    def.air_friction = F::from_ratio(4, 1000);

    def.full_hop_vel = F::from_ratio(58, 100);
    def.short_hop_vel = F::from_ratio(38, 100);
    def.double_jump_vel = F::from_ratio(53, 100);

    def.ecb_half_width = F::from_ratio(42, 100);
    def.ecb_height = F::from_ratio(192, 100);
    def.ledge_grab_offset_y = F::from_ratio(152, 100);

    def.max_jumps = 2;
    def.jumpsquat_frames = 4;
    def.anim_style = AnimStyle::Rushdown;

    // Taller 1.92u athletic sprinter proportions
    def.rest_offsets[static_cast<std::size_t>(BoneId::Pelvis)] = Vec3{F::zero(), F::from_ratio(99, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Spine)] = Vec3{F::zero(), F::from_ratio(23, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Chest)] = Vec3{F::zero(), F::from_ratio(28, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Neck)] = Vec3{F::zero(), F::from_ratio(16, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Head)] = Vec3{F::zero(), F::from_ratio(26, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::ShoulderL)] =
        Vec3{F::zero(), F::from_ratio(6, 100), F::from_ratio(-25, 100)};
    def.rest_offsets[static_cast<std::size_t>(BoneId::ShoulderR)] =
        Vec3{F::zero(), F::from_ratio(6, 100), F::from_ratio(25, 100)};
    def.rest_offsets[static_cast<std::size_t>(BoneId::ElbowL)] = Vec3{F::zero(), F::from_ratio(-33, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::HandL)] = Vec3{F::zero(), F::from_ratio(-32, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::ElbowR)] = Vec3{F::zero(), F::from_ratio(-33, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::HandR)] = Vec3{F::zero(), F::from_ratio(-32, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::KneeL)] = Vec3{F::zero(), F::from_ratio(-47, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::FootL)] = Vec3{F::zero(), F::from_ratio(-47, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::KneeR)] = Vec3{F::zero(), F::from_ratio(-47, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::FootR)] = Vec3{F::zero(), F::from_ratio(-47, 100), F::zero()};

    // Signature moves: Knee FAir, Stomp DAir, rapid tuck NAir, snapping BAir, flip UAir, Power Rush SideB, Dive Kick DownB
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::NeutralAir)];
        m.total_frames = 25;
        m.landing_lag_frames = 9;
        m.hitboxes[0] = HitboxDef{
            BoneId::KneeR, Vec3{F::from_ratio(8, 100), F::zero(), F::zero()},
            F::from_ratio(40, 100), 3, 11,
            F::from_int(8), F::from_int(17), F::from_ratio(70, 100),
            degrees_to_bam(50), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Pelvis, Vec3{F::from_ratio(6, 100), F::zero(), F::zero()},
            F::from_ratio(40, 100), 3, 11,
            F::from_int(7), F::from_int(15), F::from_ratio(64, 100),
            degrees_to_bam(50), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::BackAir)];
        m.total_frames = 27;
        m.landing_lag_frames = 10;
        m.hitboxes[0] = HitboxDef{
            BoneId::FootL, Vec3{F::from_ratio(-8, 100), F::zero(), F::zero()},
            F::from_ratio(44, 100), 5, 9,
            F::from_int(14), F::from_int(28), F::from_ratio(102, 100),
            degrees_to_bam(138), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::KneeL, Vec3::zero(),
            F::from_ratio(40, 100), 5, 9,
            F::from_int(11), F::from_int(24), F::from_ratio(92, 100),
            degrees_to_bam(138), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::UpAir)];
        m.total_frames = 26;
        m.landing_lag_frames = 9;
        m.hitboxes[0] = HitboxDef{
            BoneId::KneeR, Vec3{F::zero(), F::from_ratio(14, 100), F::zero()},
            F::from_ratio(42, 100), 4, 9,
            F::from_int(11), F::from_int(23), F::from_ratio(88, 100),
            degrees_to_bam(76), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::FootR, Vec3{F::zero(), F::from_ratio(10, 100), F::zero()},
            F::from_ratio(40, 100), 4, 9,
            F::from_int(10), F::from_int(20), F::from_ratio(80, 100),
            degrees_to_bam(76), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::ForwardAir)];
        m.total_frames = 34;
        m.landing_lag_frames = 14;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::KneeR, Vec3{F::from_ratio(18, 100), F::zero(), F::zero()},
            F::from_ratio(44, 100), 10, 13,
            F::from_int(18), F::from_int(34), F::from_ratio(115, 100),
            degrees_to_bam(32), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Pelvis, Vec3{F::from_ratio(10, 100), F::zero(), F::zero()},
            F::from_ratio(40, 100), 10, 13,
            F::from_int(12), F::from_int(24), F::from_ratio(90, 100),
            degrees_to_bam(36), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::DownAir)];
        m.total_frames = 36;
        m.landing_lag_frames = 14;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::FootR, Vec3{F::zero(), F::from_ratio(-12, 100), F::zero()},
            F::from_ratio(46, 100), 10, 15,
            F::from_int(15), F::from_int(26), F::from_ratio(105, 100),
            degrees_to_bam(270), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::KneeR, Vec3{F::zero(), F::from_ratio(-6, 100), F::zero()},
            F::from_ratio(42, 100), 10, 15,
            F::from_int(13), F::from_int(24), F::from_ratio(96, 100),
            degrees_to_bam(270), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::ForwardStrong)];
        m.total_frames = 42;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::ElbowR, Vec3{F::from_ratio(24, 100), F::zero(), F::zero()},
            F::from_ratio(48, 100), 14, 18,
            F::from_int(19), F::from_int(36), F::from_ratio(114, 100),
            degrees_to_bam(34), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Chest, Vec3{F::from_ratio(14, 100), F::zero(), F::zero()},
            F::from_ratio(44, 100), 14, 18,
            F::from_int(16), F::from_int(32), F::from_ratio(104, 100),
            degrees_to_bam(34), 1, 0, 0};
    }
    {
        // Power Punch melee burst (no projectile)
        auto& m = def.moves[static_cast<std::size_t>(MoveId::NeutralSpecial)];
        m.total_frames = 52;
        m.spawns_projectile = 0;
        m.boost_mode = MoveBoostMode::LungeNoHelpless;
        m.boost_frame = 24;
        m.boost_vel_x = F::from_ratio(28, 100);
        m.boost_vel_y = F::zero();
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(26, 100), F::zero(), F::zero()},
            F::from_ratio(56, 100), 26, 31,
            F::from_int(25), F::from_int(44), F::from_ratio(122, 100),
            degrees_to_bam(36), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Chest, Vec3{F::from_ratio(16, 100), F::zero(), F::zero()},
            F::from_ratio(48, 100), 26, 31,
            F::from_int(22), F::from_int(40), F::from_ratio(114, 100),
            degrees_to_bam(36), 1, 0, 0};
    }
    {
        // Power Rush lunging vertical launcher
        auto& m = def.moves[static_cast<std::size_t>(MoveId::SideSpecial)];
        m.total_frames = 34;
        m.boost_mode = MoveBoostMode::LungeNoHelpless;
        m.boost_frame = 6;
        m.boost_vel_x = F::from_ratio(44, 100);
        m.boost_vel_y = F::zero();
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(18, 100), F::from_ratio(6, 100), F::zero()},
            F::from_ratio(48, 100), 8, 16,
            F::from_int(11), F::from_int(28), F::from_ratio(82, 100),
            degrees_to_bam(80), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Chest, Vec3{F::from_ratio(12, 100), F::zero(), F::zero()},
            F::from_ratio(46, 100), 8, 16,
            F::from_int(11), F::from_int(28), F::from_ratio(82, 100),
            degrees_to_bam(80), 1, 0, 0};
    }
    {
        // Crimson Grapple rising command-grab leap UpSpecial
        auto& m = def.moves[static_cast<std::size_t>(MoveId::UpSpecial)];
        m.total_frames = 38;
        m.special_behavior = SpecialBehavior::CommandGrabRise;
        m.boost_mode = MoveBoostMode::UpSpecialHelpless;
        m.boost_frame = 4;
        m.boost_vel_x = F::from_ratio(22, 100);
        m.boost_vel_y = F::from_ratio(80, 100);
    }
    {
        // Apex Surge (ground) / Meteor Dive (air) split DownSpecial
        auto& m = def.moves[static_cast<std::size_t>(MoveId::DownSpecial)];
        m.total_frames = 34;
        m.landing_lag_frames = 10;
        m.special_behavior = SpecialBehavior::SplitDiveKick;
        m.boost_mode = MoveBoostMode::LungeNoHelpless;
        m.boost_frame = 5;
        m.boost_vel_x = F::from_ratio(60, 100);
        m.boost_vel_y = F::zero();
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::FootR, Vec3{F::from_ratio(16, 100), F::zero(), F::zero()},
            F::from_ratio(48, 100), 6, 18,
            F::from_int(13), F::from_int(28), F::from_ratio(90, 100),
            degrees_to_bam(36), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::KneeR, Vec3{F::from_ratio(8, 100), F::zero(), F::zero()},
            F::from_ratio(44, 100), 6, 18,
            F::from_int(11), F::from_int(25), F::from_ratio(84, 100),
            degrees_to_bam(36), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::DashAttack)];
        m.boost_vel_x = F::from_ratio(46, 100);
        m.hitboxes[0].damage = F::from_int(10);
        m.hitboxes[0].kb_base = F::from_int(24);
        m.hitboxes[1].damage = F::from_int(9);
        m.hitboxes[1].kb_base = F::from_int(22);
    }
    return def;
}

[[nodiscard]] constexpr CharacterDef make_blitz_character_def() noexcept {
    using F = Fixed32;
    CharacterDef def = make_base_character_def();

    // Agile 3f-jumpsquat glass-cannon striker archetype
    def.weight_factor = F::from_ratio(118, 100);
    def.gravity = F::from_ratio(34, 1000);
    def.max_fall_speed = F::from_ratio(47, 100);
    def.fast_fall_speed = F::from_ratio(78, 100);

    def.walk_speed = F::from_ratio(17, 100);
    def.run_speed = F::from_ratio(37, 100);
    def.ground_accel = F::from_ratio(55, 1000);
    def.ground_friction = F::from_ratio(34, 1000);

    def.air_speed = F::from_ratio(23, 100);
    def.air_accel = F::from_ratio(22, 1000);
    def.air_friction = F::from_ratio(5, 1000);

    def.full_hop_vel = F::from_ratio(60, 100);
    def.short_hop_vel = F::from_ratio(37, 100);
    def.double_jump_vel = F::from_ratio(54, 100);

    def.ecb_half_width = F::from_ratio(38, 100);
    def.ecb_height = F::from_ratio(158, 100);
    def.ledge_grab_offset_y = F::from_ratio(128, 100);

    def.max_jumps = 2;
    def.jumpsquat_frames = 3;
    def.anim_style = AnimStyle::Spacie;

    // Compact agile 1.58u spacie proportions
    def.rest_offsets[static_cast<std::size_t>(BoneId::Pelvis)] = Vec3{F::zero(), F::from_ratio(80, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Spine)] = Vec3{F::zero(), F::from_ratio(18, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Chest)] = Vec3{F::zero(), F::from_ratio(23, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Neck)] = Vec3{F::zero(), F::from_ratio(14, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Head)] = Vec3{F::zero(), F::from_ratio(23, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::ShoulderL)] =
        Vec3{F::zero(), F::from_ratio(4, 100), F::from_ratio(-20, 100)};
    def.rest_offsets[static_cast<std::size_t>(BoneId::ShoulderR)] =
        Vec3{F::zero(), F::from_ratio(4, 100), F::from_ratio(20, 100)};
    def.rest_offsets[static_cast<std::size_t>(BoneId::ElbowL)] = Vec3{F::zero(), F::from_ratio(-27, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::HandL)] = Vec3{F::zero(), F::from_ratio(-27, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::ElbowR)] = Vec3{F::zero(), F::from_ratio(-27, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::HandR)] = Vec3{F::zero(), F::from_ratio(-27, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::KneeL)] = Vec3{F::zero(), F::from_ratio(-38, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::FootL)] = Vec3{F::zero(), F::from_ratio(-37, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::KneeR)] = Vec3{F::zero(), F::from_ratio(-38, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::FootR)] = Vec3{F::zero(), F::from_ratio(-37, 100), F::zero()};

    // Signature moves: 2f Jab, lethal UpStrong, crisp BAir, Blaster Laser, Flash Dash SideB, Frame-2 Reflector DownB
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::Jab)];
        m.total_frames = 13;
        m.hitboxes[0].start_frame = 2;
        m.hitboxes[0].end_frame = 4;
        m.hitboxes[1].start_frame = 2;
        m.hitboxes[1].end_frame = 4;
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::UpStrong)];
        m.total_frames = 36;
        m.hitboxes[0].start_frame = 7;
        m.hitboxes[0].end_frame = 12;
        m.hitboxes[0].damage = F::from_int(17);
        m.hitboxes[0].kb_base = F::from_int(32);
        m.hitboxes[0].kb_scaling = F::from_ratio(118, 100);
        m.hitboxes[0].launch_angle = degrees_to_bam(86);
        m.hitboxes[1].start_frame = 7;
        m.hitboxes[1].end_frame = 12;
        m.hitboxes[1].damage = F::from_int(15);
        m.hitboxes[1].kb_base = F::from_int(28);
        m.hitboxes[1].kb_scaling = F::from_ratio(108, 100);
        m.hitboxes[1].launch_angle = degrees_to_bam(86);
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::BackAir)];
        m.total_frames = 26;
        m.landing_lag_frames = 10;
        m.hitboxes[0].start_frame = 4;
        m.hitboxes[0].end_frame = 10;
        m.hitboxes[0].damage = F::from_int(14);
        m.hitboxes[0].kb_scaling = F::from_ratio(102, 100);
        m.hitboxes[1].start_frame = 4;
        m.hitboxes[1].end_frame = 10;
        m.hitboxes[1].damage = F::from_int(12);
        m.hitboxes[1].kb_scaling = F::from_ratio(94, 100);
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::NeutralAir)];
        m.total_frames = 26;
        m.landing_lag_frames = 8;
        m.hitboxes[0] = HitboxDef{
            BoneId::FootR, Vec3::zero(),
            F::from_ratio(42, 100), 3, 18,
            F::from_int(9), F::from_int(18), F::from_ratio(68, 100),
            degrees_to_bam(40), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Pelvis, Vec3{F::from_ratio(6, 100), F::zero(), F::zero()},
            F::from_ratio(40, 100), 3, 18,
            F::from_int(7), F::from_int(15), F::from_ratio(60, 100),
            degrees_to_bam(40), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::ForwardAir)];
        m.total_frames = 28;
        m.landing_lag_frames = 10;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(14, 100), F::zero(), F::zero()},
            F::from_ratio(38, 100), 6, 10,
            F::from_int(10), F::from_int(22), F::from_ratio(86, 100),
            degrees_to_bam(42), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::ElbowR, Vec3::zero(),
            F::from_ratio(36, 100), 6, 10,
            F::from_int(8), F::from_int(18), F::from_ratio(78, 100),
            degrees_to_bam(42), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::UpAir)];
        m.total_frames = 27;
        m.landing_lag_frames = 9;
        m.hitboxes[0] = HitboxDef{
            BoneId::FootR, Vec3{F::zero(), F::from_ratio(16, 100), F::zero()},
            F::from_ratio(40, 100), 6, 11,
            F::from_int(12), F::from_int(26), F::from_ratio(96, 100),
            degrees_to_bam(86), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::KneeR, Vec3{F::zero(), F::from_ratio(8, 100), F::zero()},
            F::from_ratio(38, 100), 6, 11,
            F::from_int(9), F::from_int(20), F::from_ratio(84, 100),
            degrees_to_bam(86), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::DownAir)];
        m.total_frames = 30;
        m.landing_lag_frames = 11;
        m.hitboxes[0] = HitboxDef{
            BoneId::FootR, Vec3{F::zero(), F::from_ratio(-10, 100), F::zero()},
            F::from_ratio(38, 100), 5, 17,
            F::from_int(10), F::from_int(20), F::from_ratio(88, 100),
            degrees_to_bam(285), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::KneeR, Vec3{F::zero(), F::from_ratio(-6, 100), F::zero()},
            F::from_ratio(36, 100), 5, 17,
            F::from_int(8), F::from_int(17), F::from_ratio(80, 100),
            degrees_to_bam(285), 1, 0, 0};
    }
    {
        // Fast Blaster Laser (or charge/melee)
        auto& m = def.moves[static_cast<std::size_t>(MoveId::NeutralSpecial)];
        m.total_frames = 22;
        m.spawns_projectile = 1;
        m.special_behavior = SpecialBehavior::BlasterChargeOrMelee;
        m.projectile_spawn_frame = 8;
        m.proj_speed = F::from_ratio(78, 100);
        m.proj_lifetime = 55;
    }
    {
        auto& pm = def.moves[static_cast<std::size_t>(MoveId::NeutralSpecialProjectile)];
        pm.total_frames = 55;
        pm.hitboxes[0].radius = F::from_ratio(22, 100);
        pm.hitboxes[0].damage = F::from_int(3);
        pm.hitboxes[0].kb_base = F::from_int(4);
        pm.hitboxes[0].kb_scaling = F::from_ratio(10, 100);
    }
    {
        // Flash Dash horizontal burst
        auto& m = def.moves[static_cast<std::size_t>(MoveId::SideSpecial)];
        m.total_frames = 28;
        m.boost_mode = MoveBoostMode::LungeNoHelpless;
        m.boost_frame = 6;
        m.boost_vel_x = F::from_ratio(76, 100);
        m.boost_vel_y = F::zero();
        m.hitbox_count = 1;
        m.hitboxes[0] = HitboxDef{
            BoneId::Chest, Vec3::zero(),
            F::from_ratio(46, 100), 6, 13,
            F::from_int(7), F::from_int(22), F::from_ratio(55, 100),
            degrees_to_bam(68), 0, 0, 0};
    }
    {
        // Hyper-Vector Thruster hover-charge + 360-deg stick-aimed dash UpSpecial
        auto& m = def.moves[static_cast<std::size_t>(MoveId::UpSpecial)];
        m.total_frames = 40;
        m.special_behavior = SpecialBehavior::AimableDashRise;
        m.boost_mode = MoveBoostMode::UpSpecialHelpless;
        m.boost_frame = 19;
        m.boost_vel_x = F::zero();
        m.boost_vel_y = F::from_ratio(66, 100);
    }
    {
        // Frame-2 Reflector Pulse (True Projectile Reflector)
        auto& m = def.moves[static_cast<std::size_t>(MoveId::DownSpecial)];
        m.total_frames = 24;
        m.special_behavior = SpecialBehavior::Reflector;
        m.hitbox_count = 1;
        m.hitboxes[0] = HitboxDef{
            BoneId::Pelvis, Vec3::zero(),
            F::from_ratio(68, 100), 2, 5,
            F::from_int(5), F::from_int(26), F::from_ratio(15, 100),
            degrees_to_bam(18), 0, 0, 0};
    }
    return def;
}

[[nodiscard]] constexpr CharacterDef make_zephyr_character_def() noexcept {
    using F = Fixed32;
    CharacterDef def = make_base_character_def();

    // Compact 5-jump aerial acrobat archetype
    def.weight_factor = F::from_ratio(114, 100);
    def.gravity = F::from_ratio(15, 1000);
    def.max_fall_speed = F::from_ratio(28, 100);
    def.fast_fall_speed = F::from_ratio(48, 100);

    def.walk_speed = F::from_ratio(15, 100);
    def.run_speed = F::from_ratio(25, 100);
    def.ground_accel = F::from_ratio(38, 1000);
    def.ground_friction = F::from_ratio(32, 1000);

    def.air_speed = F::from_ratio(27, 100);
    def.air_accel = F::from_ratio(28, 1000);
    def.air_friction = F::from_ratio(4, 1000);

    def.full_hop_vel = F::from_ratio(44, 100);
    def.short_hop_vel = F::from_ratio(29, 100);
    def.double_jump_vel = F::from_ratio(40, 100);

    def.ecb_half_width = F::from_ratio(36, 100);
    def.ecb_height = F::from_ratio(136, 100);
    def.ledge_grab_offset_y = F::from_ratio(110, 100);

    def.max_jumps = 5;
    def.jumpsquat_frames = 4;
    def.anim_style = AnimStyle::Floaty;

    // Compact 1.34u nimble frame
    def.rest_offsets[static_cast<std::size_t>(BoneId::Pelvis)] = Vec3{F::zero(), F::from_ratio(66, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Spine)] = Vec3{F::zero(), F::from_ratio(16, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Chest)] = Vec3{F::zero(), F::from_ratio(20, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Neck)] = Vec3{F::zero(), F::from_ratio(12, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Head)] = Vec3{F::zero(), F::from_ratio(20, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::ShoulderL)] =
        Vec3{F::zero(), F::from_ratio(4, 100), F::from_ratio(-19, 100)};
    def.rest_offsets[static_cast<std::size_t>(BoneId::ShoulderR)] =
        Vec3{F::zero(), F::from_ratio(4, 100), F::from_ratio(19, 100)};
    def.rest_offsets[static_cast<std::size_t>(BoneId::ElbowL)] = Vec3{F::zero(), F::from_ratio(-22, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::HandL)] = Vec3{F::zero(), F::from_ratio(-22, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::ElbowR)] = Vec3{F::zero(), F::from_ratio(-22, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::HandR)] = Vec3{F::zero(), F::from_ratio(-22, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::KneeL)] = Vec3{F::zero(), F::from_ratio(-31, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::FootL)] = Vec3{F::zero(), F::from_ratio(-30, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::KneeR)] = Vec3{F::zero(), F::from_ratio(-31, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::FootR)] = Vec3{F::zero(), F::from_ratio(-30, 100), F::zero()};

    def.hurtboxes[0].radius = F::from_ratio(21, 100);
    def.hurtboxes[1].radius = F::from_ratio(24, 100);
    def.hurtboxes[2].radius = F::from_ratio(22, 100);

    // Signature moves: disjointed UTilt, lingering meteor DAir, Hammer SideB, Stone-Drop DownB
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::UpTilt)];
        m.total_frames = 20;
        m.hitboxes[0].start_frame = 4;
        m.hitboxes[0].end_frame = 9;
        m.hitboxes[0].radius = F::from_ratio(48, 100);
        m.hitboxes[0].damage = F::from_int(9);
        m.hitboxes[0].launch_angle = degrees_to_bam(88);
        m.hitboxes[1].start_frame = 4;
        m.hitboxes[1].end_frame = 9;
        m.hitboxes[1].damage = F::from_int(8);
        m.hitboxes[1].launch_angle = degrees_to_bam(88);
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::NeutralAir)];
        m.total_frames = 29;
        m.landing_lag_frames = 9;
        m.hitboxes[0] = HitboxDef{
            BoneId::FootR, Vec3::zero(),
            F::from_ratio(44, 100), 4, 19,
            F::from_int(10), F::from_int(19), F::from_ratio(74, 100),
            degrees_to_bam(48), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Pelvis, Vec3{F::from_ratio(6, 100), F::zero(), F::zero()},
            F::from_ratio(42, 100), 4, 19,
            F::from_int(8), F::from_int(16), F::from_ratio(66, 100),
            degrees_to_bam(48), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::ForwardAir)];
        m.total_frames = 29;
        m.landing_lag_frames = 10;
        m.hitboxes[0] = HitboxDef{
            BoneId::FootR, Vec3{F::from_ratio(12, 100), F::zero(), F::zero()},
            F::from_ratio(40, 100), 5, 14,
            F::from_int(9), F::from_int(20), F::from_ratio(80, 100),
            degrees_to_bam(46), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::KneeR, Vec3::zero(),
            F::from_ratio(38, 100), 5, 14,
            F::from_int(8), F::from_int(17), F::from_ratio(72, 100),
            degrees_to_bam(46), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::BackAir)];
        m.total_frames = 28;
        m.landing_lag_frames = 10;
        m.hitboxes[0] = HitboxDef{
            BoneId::FootL, Vec3::zero(),
            F::from_ratio(46, 100), 6, 12,
            F::from_int(13), F::from_int(26), F::from_ratio(98, 100),
            degrees_to_bam(140), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::KneeL, Vec3::zero(),
            F::from_ratio(40, 100), 6, 12,
            F::from_int(10), F::from_int(22), F::from_ratio(88, 100),
            degrees_to_bam(140), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::UpAir)];
        m.total_frames = 26;
        m.landing_lag_frames = 9;
        m.hitboxes[0] = HitboxDef{
            BoneId::FootR, Vec3{F::zero(), F::from_ratio(12, 100), F::zero()},
            F::from_ratio(44, 100), 5, 11,
            F::from_int(10), F::from_int(22), F::from_ratio(86, 100),
            degrees_to_bam(84), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::KneeR, Vec3{F::zero(), F::from_ratio(6, 100), F::zero()},
            F::from_ratio(40, 100), 5, 11,
            F::from_int(8), F::from_int(19), F::from_ratio(78, 100),
            degrees_to_bam(84), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::DownAir)];
        m.total_frames = 34;
        m.landing_lag_frames = 10;
        m.hitboxes[0].radius = F::from_ratio(40, 100);
        m.hitboxes[0].damage = F::from_int(11);
        m.hitboxes[0].start_frame = 7;
        m.hitboxes[0].end_frame = 15;
        m.hitboxes[0].launch_angle = degrees_to_bam(272);
        m.hitboxes[1].damage = F::from_int(9);
        m.hitboxes[1].start_frame = 7;
        m.hitboxes[1].end_frame = 15;
        m.hitboxes[1].launch_angle = degrees_to_bam(272);
    }
    {
        // Vortex Inhale & Copy Ability (no generic projectile)
        auto& m = def.moves[static_cast<std::size_t>(MoveId::NeutralSpecial)];
        m.total_frames = 38;
        m.spawns_projectile = 0;
        m.special_behavior = SpecialBehavior::InhaleCopy;
        m.hitbox_count = 0;
    }
    {
        // Hammer Swing KO SideSpecial
        auto& m = def.moves[static_cast<std::size_t>(MoveId::SideSpecial)];
        m.total_frames = 40;
        m.boost_mode = MoveBoostMode::None;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(24, 100), F::zero(), F::zero()},
            F::from_ratio(52, 100), 14, 18,
            F::from_int(19), F::from_int(36), F::from_ratio(112, 100),
            degrees_to_bam(38), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Chest, Vec3{F::from_ratio(14, 100), F::zero(), F::zero()},
            F::from_ratio(46, 100), 14, 18,
            F::from_int(16), F::from_int(32), F::from_ratio(102, 100),
            degrees_to_bam(38), 1, 0, 0};
    }
    {
        // Crescent Arc rise -> meteor plunge -> landing energy wave UpSpecial
        auto& m = def.moves[static_cast<std::size_t>(MoveId::UpSpecial)];
        m.total_frames = 44;
        m.special_behavior = SpecialBehavior::ArcPlungeWave;
        m.boost_mode = MoveBoostMode::UpSpecialHelpless;
        m.boost_frame = 4;
        m.boost_vel_x = F::from_ratio(14, 100);
        m.boost_vel_y = F::from_ratio(72, 100);
    }
    {
        // Monolith Drop heavy-armored prism-form plunge & cancelable stance DownSpecial
        auto& m = def.moves[static_cast<std::size_t>(MoveId::DownSpecial)];
        m.total_frames = 96;
        m.special_behavior = SpecialBehavior::MonolithDrop;
        m.boost_mode = MoveBoostMode::None;
        m.boost_frame = 8;
        m.boost_vel_x = F::zero();
        m.boost_vel_y = F::from_ratio(-78, 100);
        m.hitbox_count = 1;
        m.hitboxes[0] = HitboxDef{
            BoneId::Pelvis, Vec3::zero(),
            F::from_ratio(66, 100), 1, 42,
            F::from_int(18), F::from_int(36), F::from_ratio(106, 100),
            degrees_to_bam(60), 0, 0, 0};
    }
    return def;
}

[[nodiscard]] constexpr CharacterDef make_titan_character_def() noexcept {
    using F = Fixed32;
    CharacterDef def = make_base_character_def();

    // Towering heavyweight juggernaut bruiser archetype
    def.weight_factor = F::from_ratio(76, 100);
    def.gravity = F::from_ratio(24, 1000);
    def.max_fall_speed = F::from_ratio(39, 100);
    def.fast_fall_speed = F::from_ratio(65, 100);

    def.walk_speed = F::from_ratio(15, 100);
    def.run_speed = F::from_ratio(28, 100);
    def.ground_accel = F::from_ratio(32, 1000);
    def.ground_friction = F::from_ratio(28, 1000);

    def.air_speed = F::from_ratio(20, 100);
    def.air_accel = F::from_ratio(18, 1000);
    def.air_friction = F::from_ratio(5, 1000);

    def.full_hop_vel = F::from_ratio(53, 100);
    def.short_hop_vel = F::from_ratio(35, 100);
    def.double_jump_vel = F::from_ratio(47, 100);

    def.ecb_half_width = F::from_ratio(54, 100);
    def.ecb_height = F::from_ratio(208, 100);
    def.ledge_grab_offset_x = F::from_ratio(68, 100);
    def.ledge_grab_offset_y = F::from_ratio(165, 100);

    def.max_jumps = 2;
    def.jumpsquat_frames = 5;
    def.anim_style = AnimStyle::Heavy;

    // Towering 2.08u wide-shouldered heavyweight frame
    def.rest_offsets[static_cast<std::size_t>(BoneId::Pelvis)] = Vec3{F::zero(), F::from_ratio(102, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Spine)] = Vec3{F::zero(), F::from_ratio(26, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Chest)] = Vec3{F::zero(), F::from_ratio(34, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Neck)] = Vec3{F::zero(), F::from_ratio(16, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Head)] = Vec3{F::zero(), F::from_ratio(30, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::ShoulderL)] =
        Vec3{F::zero(), F::from_ratio(8, 100), F::from_ratio(-34, 100)};
    def.rest_offsets[static_cast<std::size_t>(BoneId::ShoulderR)] =
        Vec3{F::zero(), F::from_ratio(8, 100), F::from_ratio(34, 100)};
    def.rest_offsets[static_cast<std::size_t>(BoneId::ElbowL)] = Vec3{F::zero(), F::from_ratio(-38, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::HandL)] = Vec3{F::zero(), F::from_ratio(-36, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::ElbowR)] = Vec3{F::zero(), F::from_ratio(-38, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::HandR)] = Vec3{F::zero(), F::from_ratio(-36, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::HipL)] =
        Vec3{F::zero(), F::from_ratio(-6, 100), F::from_ratio(-19, 100)};
    def.rest_offsets[static_cast<std::size_t>(BoneId::HipR)] =
        Vec3{F::zero(), F::from_ratio(-6, 100), F::from_ratio(19, 100)};
    def.rest_offsets[static_cast<std::size_t>(BoneId::KneeL)] = Vec3{F::zero(), F::from_ratio(-48, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::FootL)] = Vec3{F::zero(), F::from_ratio(-48, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::KneeR)] = Vec3{F::zero(), F::from_ratio(-48, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::FootR)] = Vec3{F::zero(), F::from_ratio(-48, 100), F::zero()};

    def.hurtboxes[0].radius = F::from_ratio(29, 100);
    def.hurtboxes[1].radius = F::from_ratio(36, 100);
    def.hurtboxes[2].radius = F::from_ratio(33, 100);
    def.hurtboxes[3].radius = F::from_ratio(22, 100);
    def.hurtboxes[4].radius = F::from_ratio(22, 100);
    def.hurtboxes[5].radius = F::from_ratio(23, 100);
    def.hurtboxes[6].radius = F::from_ratio(23, 100);

    // Signature moves: Heavy Aerials, Giant Haymaker FStrong, Megaton Charge NSpecial, Headbutt SideB, Lariat UpB, DrumSlam DownB
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::NeutralAir)];
        m.total_frames = 34;
        m.landing_lag_frames = 12;
        m.hitboxes[0] = HitboxDef{
            BoneId::Chest, Vec3::zero(),
            F::from_ratio(52, 100), 6, 16,
            F::from_int(12), F::from_int(22), F::from_ratio(82, 100),
            degrees_to_bam(44), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Pelvis, Vec3::zero(),
            F::from_ratio(48, 100), 6, 16,
            F::from_int(10), F::from_int(19), F::from_ratio(74, 100),
            degrees_to_bam(44), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::ForwardAir)];
        m.total_frames = 36;
        m.landing_lag_frames = 14;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(20, 100), F::zero(), F::zero()},
            F::from_ratio(52, 100), 10, 15,
            F::from_int(15), F::from_int(28), F::from_ratio(102, 100),
            degrees_to_bam(36), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::ElbowR, Vec3{F::from_ratio(8, 100), F::zero(), F::zero()},
            F::from_ratio(46, 100), 10, 15,
            F::from_int(12), F::from_int(24), F::from_ratio(92, 100),
            degrees_to_bam(36), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::BackAir)];
        m.total_frames = 35;
        m.landing_lag_frames = 14;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandL, Vec3{F::from_ratio(-18, 100), F::zero(), F::zero()},
            F::from_ratio(54, 100), 9, 14,
            F::from_int(17), F::from_int(30), F::from_ratio(106, 100),
            degrees_to_bam(146), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::ElbowL, Vec3::zero(),
            F::from_ratio(46, 100), 9, 14,
            F::from_int(14), F::from_int(26), F::from_ratio(96, 100),
            degrees_to_bam(146), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::UpAir)];
        m.total_frames = 33;
        m.landing_lag_frames = 12;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::zero(), F::from_ratio(18, 100), F::zero()},
            F::from_ratio(52, 100), 8, 13,
            F::from_int(14), F::from_int(27), F::from_ratio(98, 100),
            degrees_to_bam(80), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::HandL, Vec3{F::zero(), F::from_ratio(14, 100), F::zero()},
            F::from_ratio(48, 100), 8, 13,
            F::from_int(12), F::from_int(24), F::from_ratio(90, 100),
            degrees_to_bam(80), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::DownAir)];
        m.total_frames = 38;
        m.landing_lag_frames = 16;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::zero(), F::from_ratio(-18, 100), F::zero()},
            F::from_ratio(50, 100), 11, 16,
            F::from_int(16), F::from_int(28), F::from_ratio(106, 100),
            degrees_to_bam(268), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::HandL, Vec3{F::zero(), F::from_ratio(-14, 100), F::zero()},
            F::from_ratio(46, 100), 11, 16,
            F::from_int(13), F::from_int(24), F::from_ratio(96, 100),
            degrees_to_bam(268), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::ForwardTilt)];
        m.hitboxes[0].radius = F::from_ratio(50, 100);
        m.hitboxes[0].damage = F::from_int(12);
        m.hitboxes[1].radius = F::from_ratio(48, 100);
        m.hitboxes[1].damage = F::from_int(11);
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::ForwardStrong)];
        m.total_frames = 44;
        m.hitboxes[0].start_frame = 15;
        m.hitboxes[0].end_frame = 19;
        m.hitboxes[0].radius = F::from_ratio(58, 100);
        m.hitboxes[0].damage = F::from_int(22);
        m.hitboxes[0].kb_base = F::from_int(38);
        m.hitboxes[0].kb_scaling = F::from_ratio(115, 100);
        m.hitboxes[1].start_frame = 15;
        m.hitboxes[1].end_frame = 19;
        m.hitboxes[1].radius = F::from_ratio(52, 100);
        m.hitboxes[1].damage = F::from_int(19);
        m.hitboxes[1].kb_base = F::from_int(34);
        m.hitboxes[1].kb_scaling = F::from_ratio(105, 100);
    }
    {
        // Megaton Windup Punch (storable chargeable NeutralB, no projectile)
        auto& m = def.moves[static_cast<std::size_t>(MoveId::NeutralSpecial)];
        m.total_frames = 44;
        m.spawns_projectile = 0;
        m.special_behavior = SpecialBehavior::ChargePunch;
        m.boost_mode = MoveBoostMode::LungeNoHelpless;
        m.boost_frame = 13;
        m.boost_vel_x = F::from_ratio(34, 100);
        m.boost_vel_y = F::zero();
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(26, 100), F::zero(), F::zero()},
            F::from_ratio(56, 100), 14, 19,
            F::from_int(12), F::from_int(24), F::from_ratio(82, 100),
            degrees_to_bam(34), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Chest, Vec3{F::from_ratio(14, 100), F::zero(), F::zero()},
            F::from_ratio(48, 100), 14, 19,
            F::from_int(10), F::from_int(20), F::from_ratio(75, 100),
            degrees_to_bam(34), 1, 0, 0};
    }
    {
        // Heavy Headbutt SideSpecial
        auto& m = def.moves[static_cast<std::size_t>(MoveId::SideSpecial)];
        m.total_frames = 36;
        m.boost_mode = MoveBoostMode::None;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::Head, Vec3{F::from_ratio(22, 100), F::zero(), F::zero()},
            F::from_ratio(54, 100), 12, 16,
            F::from_int(14), F::from_int(26), F::from_ratio(72, 100),
            degrees_to_bam(65), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Chest, Vec3{F::from_ratio(16, 100), F::zero(), F::zero()},
            F::from_ratio(48, 100), 12, 16,
            F::from_int(12), F::from_int(24), F::from_ratio(66, 100),
            degrees_to_bam(65), 1, 0, 0};
    }
    {
        // Cyclone Lariat sustained steerable 3-hit helicopter UpSpecial
        auto& m = def.moves[static_cast<std::size_t>(MoveId::UpSpecial)];
        m.total_frames = 44;
        m.special_behavior = SpecialBehavior::HelicopterSpin;
        m.boost_mode = MoveBoostMode::UpSpecialHelpless;
        m.boost_frame = 4;
        m.boost_vel_x = F::from_ratio(28, 100);
        m.boost_vel_y = F::from_ratio(48, 100);
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3::zero(),
            F::from_ratio(56, 100), 5, 27,
            F::from_int(8), F::from_int(32), F::from_ratio(92, 100),
            degrees_to_bam(46), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::HandL, Vec3::zero(),
            F::from_ratio(56, 100), 5, 27,
            F::from_int(8), F::from_int(32), F::from_ratio(92, 100),
            degrees_to_bam(134), 1, 0, 0};
    }
    {
        // Tremor-Slap (ground) / Meteor Hammer (air) DownSpecial
        auto& m = def.moves[static_cast<std::size_t>(MoveId::DownSpecial)];
        m.total_frames = 32;
        m.landing_lag_frames = 12;
        m.special_behavior = SpecialBehavior::DrumSlam;
        m.boost_mode = MoveBoostMode::None;
        m.hitbox_count = 1;
        m.hitboxes[0] = HitboxDef{
            BoneId::Pelvis, Vec3{F::zero(), F::from_ratio(-45, 100), F::zero()},
            F::from_ratio(118, 100), 8, 20,
            F::from_int(9), F::from_int(26), F::from_ratio(68, 100),
            degrees_to_bam(84), 0, 0, 0};
    }
    return def;
}

[[nodiscard]] constexpr CharacterDef make_quake_character_def() noexcept {
    using F = Fixed32;
    CharacterDef def = make_titan_character_def();

    // Heavy armored siege sentinel archetype (stockier & heavier than Titan)
    def.weight_factor = F::from_ratio(74, 100);
    def.gravity = F::from_ratio(25, 1000);
    def.max_fall_speed = F::from_ratio(40, 100);
    def.fast_fall_speed = F::from_ratio(66, 100);

    def.walk_speed = F::from_ratio(14, 100);
    def.run_speed = F::from_ratio(26, 100);
    def.ground_accel = F::from_ratio(30, 1000);
    def.ground_friction = F::from_ratio(30, 1000);

    def.air_speed = F::from_ratio(19, 100);
    def.air_accel = F::from_ratio(17, 1000);
    def.air_friction = F::from_ratio(5, 1000);

    def.full_hop_vel = F::from_ratio(52, 100);
    def.short_hop_vel = F::from_ratio(34, 100);
    def.double_jump_vel = F::from_ratio(46, 100);

    def.ecb_half_width = F::from_ratio(52, 100);
    def.ecb_height = F::from_ratio(194, 100);
    def.ledge_grab_offset_x = F::from_ratio(66, 100);
    def.ledge_grab_offset_y = F::from_ratio(156, 100);

    def.max_jumps = 2;
    def.jumpsquat_frames = 5;
    def.anim_style = AnimStyle::Siege;

    // Stocky 1.94u wide-plated siege rig (feet grounded at y = 0.00)
    def.rest_offsets[static_cast<std::size_t>(BoneId::Pelvis)] = Vec3{F::zero(), F::from_ratio(94, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Spine)] = Vec3{F::zero(), F::from_ratio(24, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Chest)] = Vec3{F::zero(), F::from_ratio(34, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Neck)] = Vec3{F::zero(), F::from_ratio(14, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Head)] = Vec3{F::zero(), F::from_ratio(28, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::ShoulderL)] =
        Vec3{F::zero(), F::from_ratio(8, 100), F::from_ratio(-36, 100)};
    def.rest_offsets[static_cast<std::size_t>(BoneId::ShoulderR)] =
        Vec3{F::zero(), F::from_ratio(8, 100), F::from_ratio(36, 100)};
    def.rest_offsets[static_cast<std::size_t>(BoneId::ElbowL)] = Vec3{F::zero(), F::from_ratio(-35, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::HandL)] = Vec3{F::zero(), F::from_ratio(-35, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::ElbowR)] = Vec3{F::zero(), F::from_ratio(-35, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::HandR)] = Vec3{F::zero(), F::from_ratio(-35, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::HipL)] =
        Vec3{F::zero(), F::from_ratio(-6, 100), F::from_ratio(-21, 100)};
    def.rest_offsets[static_cast<std::size_t>(BoneId::HipR)] =
        Vec3{F::zero(), F::from_ratio(-6, 100), F::from_ratio(21, 100)};
    def.rest_offsets[static_cast<std::size_t>(BoneId::KneeL)] = Vec3{F::zero(), F::from_ratio(-44, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::FootL)] = Vec3{F::zero(), F::from_ratio(-44, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::KneeR)] = Vec3{F::zero(), F::from_ratio(-44, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::FootR)] = Vec3{F::zero(), F::from_ratio(-44, 100), F::zero()};

    {
        // Armored Siege Aerials
        auto& m = def.moves[static_cast<std::size_t>(MoveId::NeutralAir)];
        m.total_frames = 36;
        m.landing_lag_frames = 13;
        m.hitboxes[0] = HitboxDef{
            BoneId::Chest, Vec3::zero(),
            F::from_ratio(54, 100), 7, 18,
            F::from_int(11), F::from_int(24), F::from_ratio(80, 100),
            degrees_to_bam(52), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::ShoulderR, Vec3::zero(),
            F::from_ratio(48, 100), 7, 18,
            F::from_int(10), F::from_int(20), F::from_ratio(72, 100),
            degrees_to_bam(52), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::ForwardAir)];
        m.total_frames = 38;
        m.landing_lag_frames = 15;
        m.hitboxes[0] = HitboxDef{
            BoneId::ShoulderR, Vec3{F::from_ratio(18, 100), F::zero(), F::zero()},
            F::from_ratio(54, 100), 11, 16,
            F::from_int(16), F::from_int(30), F::from_ratio(104, 100),
            degrees_to_bam(34), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Chest, Vec3{F::from_ratio(10, 100), F::zero(), F::zero()},
            F::from_ratio(48, 100), 11, 16,
            F::from_int(13), F::from_int(25), F::from_ratio(92, 100),
            degrees_to_bam(34), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::BackAir)];
        m.total_frames = 37;
        m.landing_lag_frames = 15;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandL, Vec3{F::from_ratio(-16, 100), F::zero(), F::zero()},
            F::from_ratio(50, 100), 10, 15,
            F::from_int(15), F::from_int(29), F::from_ratio(102, 100),
            degrees_to_bam(148), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::ShoulderL, Vec3::zero(),
            F::from_ratio(46, 100), 10, 15,
            F::from_int(12), F::from_int(25), F::from_ratio(92, 100),
            degrees_to_bam(148), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::UpAir)];
        m.total_frames = 35;
        m.landing_lag_frames = 13;
        m.hitboxes[0] = HitboxDef{
            BoneId::Head, Vec3{F::zero(), F::from_ratio(20, 100), F::zero()},
            F::from_ratio(50, 100), 8, 14,
            F::from_int(13), F::from_int(26), F::from_ratio(96, 100),
            degrees_to_bam(88), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Chest, Vec3{F::zero(), F::from_ratio(12, 100), F::zero()},
            F::from_ratio(46, 100), 8, 14,
            F::from_int(11), F::from_int(23), F::from_ratio(86, 100),
            degrees_to_bam(88), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::DownAir)];
        m.total_frames = 40;
        m.landing_lag_frames = 16;
        m.hitboxes[0] = HitboxDef{
            BoneId::FootR, Vec3{F::zero(), F::from_ratio(-16, 100), F::zero()},
            F::from_ratio(52, 100), 12, 18,
            F::from_int(17), F::from_int(30), F::from_ratio(108, 100),
            degrees_to_bam(270), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::FootL, Vec3{F::zero(), F::from_ratio(-12, 100), F::zero()},
            F::from_ratio(48, 100), 12, 18,
            F::from_int(14), F::from_int(26), F::from_ratio(98, 100),
            degrees_to_bam(270), 1, 0, 0};
    }
    {
        // Twin-Fist Hammer ForwardStrong
        auto& m = def.moves[static_cast<std::size_t>(MoveId::ForwardStrong)];
        m.total_frames = 44;
        m.hitboxes[0].start_frame = 15;
        m.hitboxes[0].end_frame = 19;
        m.hitboxes[0].damage = F::from_int(21);
        m.hitboxes[0].kb_base = F::from_int(36);
        m.hitboxes[0].kb_scaling = F::from_ratio(112, 100);
        m.hitboxes[1].start_frame = 15;
        m.hitboxes[1].end_frame = 19;
        m.hitboxes[1].damage = F::from_int(18);
        m.hitboxes[1].kb_base = F::from_int(32);
        m.hitboxes[1].kb_scaling = F::from_ratio(102, 100);
    }
    {
        // Seismic Wave: floor slam + terrain-hugging shockwave projectile
        auto& m = def.moves[static_cast<std::size_t>(MoveId::NeutralSpecial)];
        m.total_frames = 40;
        m.spawns_projectile = 1;
        m.projectile_spawn_frame = 15;
        m.special_behavior = SpecialBehavior::SeismicWave;
        m.boost_mode = MoveBoostMode::None;
        m.boost_vel_x = F::zero();
        m.boost_vel_y = F::zero();
        m.proj_speed = F::from_ratio(34, 100);
        m.proj_lifetime = 85;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(20, 100), F::from_ratio(-12, 100), F::zero()},
            F::from_ratio(50, 100), 14, 18,
            F::from_int(10), F::from_int(24), F::from_ratio(72, 100),
            degrees_to_bam(62), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Chest, Vec3{F::from_ratio(16, 100), F::from_ratio(-24, 100), F::zero()},
            F::from_ratio(48, 100), 14, 18,
            F::from_int(9), F::from_int(22), F::from_ratio(68, 100),
            degrees_to_bam(62), 1, 0, 0};
    }
    {
        auto& pm = def.moves[static_cast<std::size_t>(MoveId::NeutralSpecialProjectile)];
        pm.total_frames = 85;
        pm.hitbox_count = 1;
        pm.hitboxes[0] = HitboxDef{
            BoneId::Root, Vec3::zero(),
            F::from_ratio(46, 100), 1, 85,
            F::from_int(12), F::from_int(26), F::from_ratio(78, 100),
            degrees_to_bam(58), 0, 0, 0};
    }
    {
        // Armored Shoulder Ram SideSpecial
        auto& m = def.moves[static_cast<std::size_t>(MoveId::SideSpecial)];
        m.total_frames = 38;
        m.boost_mode = MoveBoostMode::LungeNoHelpless;
        m.boost_frame = 9;
        m.boost_vel_x = F::from_ratio(48, 100);
        m.boost_vel_y = F::zero();
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::ShoulderR, Vec3{F::from_ratio(20, 100), F::zero(), F::zero()},
            F::from_ratio(54, 100), 10, 18,
            F::from_int(15), F::from_int(30), F::from_ratio(88, 100),
            degrees_to_bam(40), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Chest, Vec3{F::from_ratio(14, 100), F::zero(), F::zero()},
            F::from_ratio(50, 100), 10, 18,
            F::from_int(13), F::from_int(26), F::from_ratio(80, 100),
            degrees_to_bam(40), 1, 0, 0};
    }
    {
        // Bastion Launch armored vertical fortress rocket UpSpecial
        auto& m = def.moves[static_cast<std::size_t>(MoveId::UpSpecial)];
        m.total_frames = 40;
        m.special_behavior = SpecialBehavior::ArmoredRise;
        m.boost_mode = MoveBoostMode::UpSpecialHelpless;
        m.boost_frame = 6;
        m.boost_vel_x = F::from_ratio(11, 100);
        m.boost_vel_y = F::from_ratio(80, 100);
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(10, 100), F::from_ratio(18, 100), F::zero()},
            F::from_ratio(60, 100), 12, 21,
            F::from_int(11), F::from_int(32), F::from_ratio(96, 100),
            degrees_to_bam(76), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Chest, Vec3{F::from_ratio(8, 100), F::from_ratio(8, 100), F::zero()},
            F::from_ratio(56, 100), 6, 11,
            F::from_int(6), F::from_int(22), F::from_ratio(22, 100),
            degrees_to_bam(86), 1, 0, 0};
    }
    {
        // Citadel Anchor armored gravity shock-dome & shield-breaker DownSpecial
        auto& m = def.moves[static_cast<std::size_t>(MoveId::DownSpecial)];
        m.total_frames = 42;
        m.landing_lag_frames = 0;
        m.special_behavior = SpecialBehavior::CitadelAnchor;
        m.boost_mode = MoveBoostMode::None;
        m.hitbox_count = 1;
        m.hitboxes[0] = HitboxDef{
            BoneId::Pelvis, Vec3{F::zero(), F::from_ratio(-35, 100), F::zero()},
            F::from_ratio(128, 100), 14, 20,
            F::from_int(13), F::from_int(30), F::from_ratio(86, 100),
            degrees_to_bam(72), 0, 0, 0};
    }
    return def;
}

[[nodiscard]] constexpr CharacterDef make_esper_character_def() noexcept {
    using F = Fixed32;
    CharacterDef def = make_base_character_def();

    // Compact agile psychic prodigy archetype (weight ~94 -> weight_factor 1.06, floaty tall midair jump)
    def.weight_factor = F::from_ratio(106, 100);
    def.gravity = F::from_ratio(18, 1000);
    def.max_fall_speed = F::from_ratio(30, 100);
    def.fast_fall_speed = F::from_ratio(52, 100);

    def.walk_speed = F::from_ratio(17, 100);
    def.run_speed = F::from_ratio(31, 100);
    def.ground_accel = F::from_ratio(44, 1000);
    def.ground_friction = F::from_ratio(28, 1000);

    def.air_speed = F::from_ratio(26, 100);
    def.air_accel = F::from_ratio(28, 1000);
    def.air_friction = F::from_ratio(4, 1000);

    def.full_hop_vel = F::from_ratio(54, 100);
    def.short_hop_vel = F::from_ratio(35, 100);
    def.double_jump_vel = F::from_ratio(58, 100);

    def.ecb_half_width = F::from_ratio(44, 100);
    def.ecb_height = F::from_ratio(172, 100);
    def.ledge_grab_offset_x = F::from_ratio(54, 100);
    def.ledge_grab_offset_y = F::from_ratio(138, 100);

    def.max_jumps = 2;
    def.jumpsquat_frames = 4;
    def.anim_style = AnimStyle::Psychic;

    // Compact 1.72u psychic prodigy rig (feet grounded at y = 0.00)
    def.rest_offsets[static_cast<std::size_t>(BoneId::Pelvis)] = Vec3{F::zero(), F::from_ratio(88, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Spine)] = Vec3{F::zero(), F::from_ratio(20, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Chest)] = Vec3{F::zero(), F::from_ratio(24, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Neck)] = Vec3{F::zero(), F::from_ratio(14, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Head)] = Vec3{F::zero(), F::from_ratio(26, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::ShoulderL)] =
        Vec3{F::zero(), F::from_ratio(4, 100), F::from_ratio(-21, 100)};
    def.rest_offsets[static_cast<std::size_t>(BoneId::ShoulderR)] =
        Vec3{F::zero(), F::from_ratio(4, 100), F::from_ratio(21, 100)};
    def.rest_offsets[static_cast<std::size_t>(BoneId::ElbowL)] = Vec3{F::zero(), F::from_ratio(-28, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::HandL)] = Vec3{F::zero(), F::from_ratio(-28, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::ElbowR)] = Vec3{F::zero(), F::from_ratio(-28, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::HandR)] = Vec3{F::zero(), F::from_ratio(-28, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::HipL)] =
        Vec3{F::zero(), F::from_ratio(-5, 100), F::from_ratio(-13, 100)};
    def.rest_offsets[static_cast<std::size_t>(BoneId::HipR)] =
        Vec3{F::zero(), F::from_ratio(-5, 100), F::from_ratio(13, 100)};
    def.rest_offsets[static_cast<std::size_t>(BoneId::KneeL)] = Vec3{F::zero(), F::from_ratio(-41, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::FootL)] = Vec3{F::zero(), F::from_ratio(-42, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::KneeR)] = Vec3{F::zero(), F::from_ratio(-41, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::FootR)] = Vec3{F::zero(), F::from_ratio(-42, 100), F::zero()};

    def.hurtboxes[0].radius = F::from_ratio(26, 100);
    def.hurtboxes[1].radius = F::from_ratio(26, 100);
    def.hurtboxes[2].radius = F::from_ratio(25, 100);

    // Distinct telekinetic aerials: spinning Nair, palm wave Fair, lethal Bair, flip-kick Uair, meteor Dair
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::NeutralAir)];
        m.total_frames = 28;
        m.landing_lag_frames = 9;
        m.hitboxes[0] = HitboxDef{
            BoneId::Pelvis, Vec3{F::from_ratio(10, 100), F::zero(), F::zero()},
            F::from_ratio(46, 100), 4, 14,
            F::from_int(9), F::from_int(20), F::from_ratio(76, 100),
            degrees_to_bam(52), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::HandR, Vec3::zero(),
            F::from_ratio(42, 100), 4, 14,
            F::from_int(8), F::from_int(17), F::from_ratio(68, 100),
            degrees_to_bam(52), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::ForwardAir)];
        m.total_frames = 31;
        m.landing_lag_frames = 11;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(24, 100), F::zero(), F::zero()},
            F::from_ratio(50, 100), 6, 15,
            F::from_int(11), F::from_int(24), F::from_ratio(86, 100),
            degrees_to_bam(40), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::ElbowR, Vec3{F::from_ratio(10, 100), F::zero(), F::zero()},
            F::from_ratio(44, 100), 6, 15,
            F::from_int(9), F::from_int(20), F::from_ratio(78, 100),
            degrees_to_bam(40), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::BackAir)];
        m.total_frames = 31;
        m.landing_lag_frames = 11;
        m.hitboxes[0] = HitboxDef{
            BoneId::FootL, Vec3{F::from_ratio(-12, 100), F::zero(), F::zero()},
            F::from_ratio(48, 100), 8, 12,
            F::from_int(16), F::from_int(32), F::from_ratio(114, 100),
            degrees_to_bam(144), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::KneeL, Vec3::zero(),
            F::from_ratio(42, 100), 8, 12,
            F::from_int(13), F::from_int(26), F::from_ratio(98, 100),
            degrees_to_bam(144), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::UpAir)];
        m.total_frames = 27;
        m.landing_lag_frames = 9;
        m.hitboxes[0] = HitboxDef{
            BoneId::FootR, Vec3{F::zero(), F::from_ratio(14, 100), F::zero()},
            F::from_ratio(44, 100), 6, 11,
            F::from_int(12), F::from_int(25), F::from_ratio(94, 100),
            degrees_to_bam(86), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Head, Vec3{F::zero(), F::from_ratio(10, 100), F::zero()},
            F::from_ratio(40, 100), 6, 11,
            F::from_int(10), F::from_int(22), F::from_ratio(86, 100),
            degrees_to_bam(86), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::DownAir)];
        m.total_frames = 35;
        m.landing_lag_frames = 13;
        m.hitboxes[0] = HitboxDef{
            BoneId::FootR, Vec3{F::zero(), F::from_ratio(-12, 100), F::zero()},
            F::from_ratio(46, 100), 10, 15,
            F::from_int(14), F::from_int(26), F::from_ratio(102, 100),
            degrees_to_bam(272), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::KneeR, Vec3{F::zero(), F::from_ratio(-6, 100), F::zero()},
            F::from_ratio(40, 100), 10, 15,
            F::from_int(11), F::from_int(22), F::from_ratio(92, 100),
            degrees_to_bam(272), 1, 0, 0};
    }

    // Crisp kinetic normals & strongs (bat-style ForwardStrong)
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::ForwardStrong)];
        m.total_frames = 40;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(26, 100), F::zero(), F::zero()},
            F::from_ratio(48, 100), 12, 15,
            F::from_int(18), F::from_int(35), F::from_ratio(114, 100),
            degrees_to_bam(34), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Chest, Vec3{F::from_ratio(14, 100), F::zero(), F::zero()},
            F::from_ratio(42, 100), 12, 15,
            F::from_int(14), F::from_int(28), F::from_ratio(98, 100),
            degrees_to_bam(34), 1, 0, 0};
    }

    // 4 Psychic Specials
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::NeutralSpecial)];
        m.total_frames = 40;
        m.spawns_projectile = 1;
        m.projectile_spawn_frame = 12;
        m.special_behavior = SpecialBehavior::PsiFlash;
        m.boost_mode = MoveBoostMode::None;
        m.boost_vel_x = F::zero();
        m.boost_vel_y = F::zero();
        m.proj_speed = F::from_ratio(34, 100);
        m.proj_lifetime = 90;
        m.hitbox_count = 0;
    }
    {
        auto& pm = def.moves[static_cast<std::size_t>(MoveId::NeutralSpecialProjectile)];
        pm.total_frames = 90;
        pm.hitbox_count = 1;
        pm.hitboxes[0] = HitboxDef{
            BoneId::Root, Vec3::zero(),
            F::from_ratio(44, 100), 1, 90,
            F::from_int(14), F::from_int(28), F::from_ratio(94, 100),
            degrees_to_bam(54), 0, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::SideSpecial)];
        m.total_frames = 38;
        m.spawns_projectile = 1;
        m.projectile_spawn_frame = 14;
        m.special_behavior = SpecialBehavior::PsiBurn;
        m.boost_mode = MoveBoostMode::None;
        m.boost_vel_x = F::zero();
        m.boost_vel_y = F::zero();
        m.proj_speed = F::from_ratio(48, 100);
        m.proj_lifetime = 50;
        m.hitbox_count = 0;
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::UpSpecial)];
        m.total_frames = 48;
        m.special_behavior = SpecialBehavior::PsiRocket;
        m.boost_mode = MoveBoostMode::UpSpecialHelpless;
        m.boost_frame = 12;
        m.boost_vel_x = F::zero();
        m.boost_vel_y = F::from_ratio(82, 100);
        m.hitbox_count = 1;
        m.hitboxes[0] = HitboxDef{
            BoneId::Chest, Vec3::zero(),
            F::from_ratio(54, 100), 12, 28,
            F::from_int(13), F::from_int(30), F::from_ratio(96, 100),
            degrees_to_bam(70), 0, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::DownSpecial)];
        m.total_frames = 36;
        m.special_behavior = SpecialBehavior::PsiMagnet;
        m.boost_mode = MoveBoostMode::None;
        m.hitbox_count = 1;
        m.hitboxes[0] = HitboxDef{
            BoneId::Pelvis, Vec3::zero(),
            F::from_ratio(68, 100), 6, 24,
            F::from_int(4), F::from_int(14), F::from_ratio(25, 100),
            degrees_to_bam(68), 0, 0, 0};
    }
    return def;
}

[[nodiscard]] constexpr CharacterDef make_civic_character_def() noexcept {
    using F = Fixed32;
    CharacterDef def = make_base_character_def();

    // Compact floaty-midweight Urban Architect trap/toolkit zoner (weight ~97 -> 1.03)
    def.weight_factor = F::from_ratio(103, 100);
    def.gravity = F::from_ratio(19, 1000);
    def.max_fall_speed = F::from_ratio(30, 100);
    def.fast_fall_speed = F::from_ratio(50, 100);

    def.walk_speed = F::from_ratio(16, 100);
    def.run_speed = F::from_ratio(28, 100);
    def.ground_accel = F::from_ratio(42, 1000);
    def.ground_friction = F::from_ratio(30, 1000);

    def.air_speed = F::from_ratio(25, 100);
    def.air_accel = F::from_ratio(26, 1000);
    def.air_friction = F::from_ratio(5, 1000);

    def.full_hop_vel = F::from_ratio(53, 100);
    def.short_hop_vel = F::from_ratio(34, 100);
    def.double_jump_vel = F::from_ratio(55, 100);

    def.ecb_half_width = F::from_ratio(44, 100);
    def.ecb_height = F::from_ratio(170, 100);
    def.ledge_grab_offset_x = F::from_ratio(54, 100);
    def.ledge_grab_offset_y = F::from_ratio(136, 100);

    def.max_jumps = 2;
    def.jumpsquat_frames = 4;
    def.anim_style = AnimStyle::Architect;

    // Compact 1.70u builder rig (feet grounded cleanly at y = 0.00, crown at y = 1.70)
    def.rest_offsets[static_cast<std::size_t>(BoneId::Pelvis)] = Vec3{F::zero(), F::from_ratio(87, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Spine)] = Vec3{F::zero(), F::from_ratio(20, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Chest)] = Vec3{F::zero(), F::from_ratio(24, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Neck)] = Vec3{F::zero(), F::from_ratio(14, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Head)] = Vec3{F::zero(), F::from_ratio(25, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::ShoulderL)] =
        Vec3{F::zero(), F::from_ratio(4, 100), F::from_ratio(-21, 100)};
    def.rest_offsets[static_cast<std::size_t>(BoneId::ShoulderR)] =
        Vec3{F::zero(), F::from_ratio(4, 100), F::from_ratio(21, 100)};
    def.rest_offsets[static_cast<std::size_t>(BoneId::ElbowL)] = Vec3{F::zero(), F::from_ratio(-27, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::HandL)] = Vec3{F::zero(), F::from_ratio(-27, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::ElbowR)] = Vec3{F::zero(), F::from_ratio(-27, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::HandR)] = Vec3{F::zero(), F::from_ratio(-27, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::HipL)] =
        Vec3{F::zero(), F::from_ratio(-5, 100), F::from_ratio(-13, 100)};
    def.rest_offsets[static_cast<std::size_t>(BoneId::HipR)] =
        Vec3{F::zero(), F::from_ratio(-5, 100), F::from_ratio(13, 100)};
    def.rest_offsets[static_cast<std::size_t>(BoneId::KneeL)] = Vec3{F::zero(), F::from_ratio(-41, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::FootL)] = Vec3{F::zero(), F::from_ratio(-41, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::KneeR)] = Vec3{F::zero(), F::from_ratio(-41, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::FootR)] = Vec3{F::zero(), F::from_ratio(-41, 100), F::zero()};

    def.hurtboxes[0] = HurtboxDef{BoneId::Head, Vec3::zero(), F::from_ratio(25, 100)};
    def.hurtboxes[1] = HurtboxDef{BoneId::Chest, Vec3::zero(), F::from_ratio(26, 100)};
    def.hurtboxes[2] = HurtboxDef{BoneId::Pelvis, Vec3::zero(), F::from_ratio(25, 100)};
    def.hurtboxes[3] = HurtboxDef{BoneId::ElbowL, Vec3::zero(), F::from_ratio(16, 100)};
    def.hurtboxes[4] = HurtboxDef{BoneId::ElbowR, Vec3::zero(), F::from_ratio(16, 100)};
    def.hurtboxes[5] = HurtboxDef{BoneId::KneeL, Vec3::zero(), F::from_ratio(18, 100)};
    def.hurtboxes[6] = HurtboxDef{BoneId::KneeR, Vec3::zero(), F::from_ratio(18, 100)};

    // Crisp utility ground normals (umbrella/wrench sweeps & quick pokes)
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::Jab)];
        m.total_frames = 14;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(14, 100), F::zero(), F::zero()},
            F::from_ratio(34, 100), 3, 5,
            F::from_int(3), F::from_int(11), F::from_ratio(32, 100),
            degrees_to_bam(48), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Chest, Vec3{F::from_ratio(14, 100), F::zero(), F::zero()},
            F::from_ratio(34, 100), 3, 5,
            F::from_int(3), F::from_int(10), F::from_ratio(30, 100),
            degrees_to_bam(48), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::ForwardTilt)];
        m.total_frames = 22;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(22, 100), F::zero(), F::zero()},
            F::from_ratio(40, 100), 5, 9,
            F::from_int(8), F::from_int(19), F::from_ratio(72, 100),
            degrees_to_bam(40), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::ElbowR, Vec3{F::from_ratio(8, 100), F::zero(), F::zero()},
            F::from_ratio(38, 100), 5, 9,
            F::from_int(7), F::from_int(17), F::from_ratio(66, 100),
            degrees_to_bam(40), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::UpTilt)];
        m.total_frames = 21;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(12, 100), F::from_ratio(16, 100), F::zero()},
            F::from_ratio(40, 100), 4, 9,
            F::from_int(7), F::from_int(23), F::from_ratio(74, 100),
            degrees_to_bam(86), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Chest, Vec3{F::from_ratio(10, 100), F::from_ratio(12, 100), F::zero()},
            F::from_ratio(38, 100), 4, 9,
            F::from_int(6), F::from_int(20), F::from_ratio(68, 100),
            degrees_to_bam(86), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::DownTilt)];
        m.total_frames = 20;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(18, 100), F::from_ratio(-10, 100), F::zero()},
            F::from_ratio(36, 100), 5, 8,
            F::from_int(6), F::from_int(17), F::from_ratio(62, 100),
            degrees_to_bam(74), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::KneeR, Vec3{F::from_ratio(8, 100), F::zero(), F::zero()},
            F::from_ratio(34, 100), 5, 8,
            F::from_int(5), F::from_int(15), F::from_ratio(58, 100),
            degrees_to_bam(74), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::DashAttack)];
        m.total_frames = 26;
        m.boost_mode = MoveBoostMode::LungeNoHelpless;
        m.boost_frame = 3;
        m.boost_vel_x = F::from_ratio(32, 100);
        m.boost_vel_y = F::zero();
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(16, 100), F::zero(), F::zero()},
            F::from_ratio(38, 100), 5, 12,
            F::from_int(8), F::from_int(21), F::from_ratio(68, 100),
            degrees_to_bam(52), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Chest, Vec3{F::from_ratio(10, 100), F::zero(), F::zero()},
            F::from_ratio(38, 100), 5, 12,
            F::from_int(7), F::from_int(19), F::from_ratio(64, 100),
            degrees_to_bam(52), 1, 0, 0};
    }

    // Strongs: Gravity Bowling Core F-Strong, Flare Up-Strong, Excavator Shovel D-Strong
    {
        // Chargeable Gravity Bowling Core (Task 2 spawns kProjMoveIdBowlingCore at frame 16)
        auto& m = def.moves[static_cast<std::size_t>(MoveId::ForwardStrong)];
        m.total_frames = 44;
        m.hitbox_count = 1;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(20, 100), F::from_ratio(-12, 100), F::zero()},
            F::from_ratio(38, 100), 16, 19,
            F::from_int(8), F::from_int(22), F::from_ratio(78, 100),
            degrees_to_bam(42), 0, 0, 0};
    }
    {
        // Upward burst flare sweep
        auto& m = def.moves[static_cast<std::size_t>(MoveId::UpStrong)];
        m.total_frames = 36;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::Head, Vec3{F::from_ratio(8, 100), F::from_ratio(24, 100), F::zero()},
            F::from_ratio(48, 100), 8, 13,
            F::from_int(14), F::from_int(29), F::from_ratio(106, 100),
            degrees_to_bam(88), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Chest, Vec3{F::from_ratio(8, 100), F::from_ratio(12, 100), F::zero()},
            F::from_ratio(44, 100), 8, 13,
            F::from_int(12), F::from_int(25), F::from_ratio(96, 100),
            degrees_to_bam(88), 1, 0, 0};
    }
    {
        // Dual-sided Excavator Shovel pop-up (82 deg, 12%)
        auto& m = def.moves[static_cast<std::size_t>(MoveId::DownStrong)];
        m.total_frames = 38;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(20, 100), F::from_ratio(-10, 100), F::zero()},
            F::from_ratio(42, 100), 8, 13,
            F::from_int(12), F::from_int(28), F::from_ratio(92, 100),
            degrees_to_bam(82), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::HandL, Vec3{F::from_ratio(-20, 100), F::from_ratio(-10, 100), F::zero()},
            F::from_ratio(42, 100), 8, 13,
            F::from_int(12), F::from_int(28), F::from_ratio(92, 100),
            degrees_to_bam(98), 1, 0, 0};
    }

    // Distinct aerials (paired uniqueness against all 7 other built-ins)
    {
        // 360 deg rapid spin poke
        auto& m = def.moves[static_cast<std::size_t>(MoveId::NeutralAir)];
        m.total_frames = 24;
        m.landing_lag_frames = 8;
        m.is_aerial = 1;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(10, 100), F::zero(), F::zero()},
            F::from_ratio(42, 100), 3, 15,
            F::from_int(8), F::from_int(16), F::from_ratio(66, 100),
            degrees_to_bam(50), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Pelvis, Vec3::zero(),
            F::from_ratio(40, 100), 3, 15,
            F::from_int(6), F::from_int(14), F::from_ratio(58, 100),
            degrees_to_bam(50), 1, 0, 0};
    }
    {
        // Holo-Slingshot forward (Task 2 spawns kProjMoveIdSlingshot at frame 8)
        auto& m = def.moves[static_cast<std::size_t>(MoveId::ForwardAir)];
        m.total_frames = 30;
        m.landing_lag_frames = 10;
        m.is_aerial = 1;
        m.hitbox_count = 1;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(16, 100), F::zero(), F::zero()},
            F::from_ratio(34, 100), 8, 11,
            F::from_int(7), F::from_int(16), F::from_ratio(64, 100),
            degrees_to_bam(40), 0, 0, 0};
    }
    {
        // Holo-Slingshot backward (Task 2 spawns kProjMoveIdSlingshot at frame 8)
        auto& m = def.moves[static_cast<std::size_t>(MoveId::BackAir)];
        m.total_frames = 30;
        m.landing_lag_frames = 10;
        m.is_aerial = 1;
        m.hitbox_count = 1;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandL, Vec3{F::from_ratio(-16, 100), F::zero(), F::zero()},
            F::from_ratio(34, 100), 8, 11,
            F::from_int(8), F::from_int(20), F::from_ratio(86, 100),
            degrees_to_bam(140), 0, 0, 0};
    }
    {
        // Data-Pod overhead arc (11%, 85 deg)
        auto& m = def.moves[static_cast<std::size_t>(MoveId::UpAir)];
        m.total_frames = 25;
        m.landing_lag_frames = 9;
        m.is_aerial = 1;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::zero(), F::from_ratio(16, 100), F::zero()},
            F::from_ratio(44, 100), 5, 10,
            F::from_int(11), F::from_int(24), F::from_ratio(90, 100),
            degrees_to_bam(85), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Head, Vec3{F::zero(), F::from_ratio(12, 100), F::zero()},
            F::from_ratio(40, 100), 5, 10,
            F::from_int(9), F::from_int(20), F::from_ratio(82, 100),
            degrees_to_bam(85), 1, 0, 0};
    }
    {
        // Data-Pod downward meteor spike (13%, 272 deg)
        auto& m = def.moves[static_cast<std::size_t>(MoveId::DownAir)];
        m.total_frames = 33;
        m.landing_lag_frames = 12;
        m.is_aerial = 1;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::FootR, Vec3{F::zero(), F::from_ratio(-12, 100), F::zero()},
            F::from_ratio(44, 100), 9, 14,
            F::from_int(13), F::from_int(25), F::from_ratio(98, 100),
            degrees_to_bam(272), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::KneeR, Vec3{F::zero(), F::from_ratio(-6, 100), F::zero()},
            F::from_ratio(40, 100), 9, 14,
            F::from_int(11), F::from_int(22), F::from_ratio(90, 100),
            degrees_to_bam(272), 1, 0, 0};
    }

    // Extended-reach Holo-Net Grab & rewarding throws
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::Grab)];
        m.total_frames = 28;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(52, 100), F::zero(), F::zero()},
            F::from_ratio(56, 100), 10, 15,
            F::zero(), F::zero(), F::zero(),
            0u, 0, 1, 1};
        m.hitboxes[1] = HitboxDef{
            BoneId::Chest, Vec3{F::from_ratio(26, 100), F::zero(), F::zero()},
            F::from_ratio(44, 100), 10, 15,
            F::zero(), F::zero(), F::zero(),
            0u, 1, 1, 1};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::ForwardThrow)];
        m.total_frames = 20;
        m.hitbox_count = 1;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3::zero(),
            F::from_ratio(50, 100), 8, 8,
            F::from_int(11), F::from_int(34), F::from_ratio(90, 100),
            degrees_to_bam(40), 0, 0, 1};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::BackThrow)];
        m.total_frames = 22;
        m.hitbox_count = 1;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandL, Vec3::zero(),
            F::from_ratio(50, 100), 9, 9,
            F::from_int(14), F::from_int(38), F::from_ratio(106, 100),
            degrees_to_bam(138), 0, 0, 1};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::UpThrow)];
        m.total_frames = 22;
        m.hitbox_count = 1;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::zero(), F::from_ratio(25, 100), F::zero()},
            F::from_ratio(50, 100), 8, 8,
            F::from_int(12), F::from_int(36), F::from_ratio(96, 100),
            degrees_to_bam(88), 0, 0, 1};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::DownThrow)];
        m.total_frames = 22;
        m.hitbox_count = 1;
        m.hitboxes[0] = HitboxDef{
            BoneId::Pelvis, Vec3{F::from_ratio(18, 100), F::zero(), F::zero()},
            F::from_ratio(50, 100), 9, 9,
            F::from_int(9), F::from_int(26), F::from_ratio(56, 100),
            degrees_to_bam(78), 0, 0, 1};
    }

    // 4 Urban Architect Specials (state machines implemented in Task 2)
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::NeutralSpecial)];
        m.total_frames = 28;
        m.spawns_projectile = 0;
        m.special_behavior = SpecialBehavior::PocketVault;
        m.boost_mode = MoveBoostMode::None;
        m.boost_vel_x = F::zero();
        m.boost_vel_y = F::zero();
        m.hitbox_count = 0;
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::SideSpecial)];
        m.total_frames = 32;
        m.spawns_projectile = 0;
        m.special_behavior = SpecialBehavior::DroneRocket;
        m.boost_mode = MoveBoostMode::None;
        m.boost_vel_x = F::zero();
        m.boost_vel_y = F::zero();
        m.hitbox_count = 0;
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::UpSpecial)];
        m.total_frames = 145;
        m.spawns_projectile = 0;
        m.special_behavior = SpecialBehavior::BalloonLift;
        m.boost_mode = MoveBoostMode::None;
        m.boost_vel_x = F::zero();
        m.boost_vel_y = F::zero();
        m.hitbox_count = 0;
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::DownSpecial)];
        m.total_frames = 28;
        m.spawns_projectile = 0;
        m.special_behavior = SpecialBehavior::HoloTree;
        m.boost_mode = MoveBoostMode::None;
        m.boost_vel_x = F::zero();
        m.boost_vel_y = F::zero();
        m.hitbox_count = 0;
    }

    return def;
}

[[nodiscard]] constexpr CharacterDef make_fluxo_hydro_character_def() noexcept {
    using F = Fixed32;
    CharacterDef def = make_base_character_def();

    // Form 0 (Hydro) — Compact Agile Speedster (weight ~86 -> 1.16)
    def.weight_factor = F::from_ratio(116, 100);
    def.gravity = F::from_ratio(23, 1000);
    def.max_fall_speed = F::from_ratio(36, 100);
    def.fast_fall_speed = F::from_ratio(58, 100);

    def.walk_speed = F::from_ratio(19, 100);
    def.run_speed = F::from_ratio(34, 100);
    def.ground_accel = F::from_ratio(46, 1000);
    def.ground_friction = F::from_ratio(32, 1000);

    def.air_speed = F::from_ratio(27, 100);
    def.air_accel = F::from_ratio(28, 1000);
    def.air_friction = F::from_ratio(5, 1000);

    def.full_hop_vel = F::from_ratio(54, 100);
    def.short_hop_vel = F::from_ratio(35, 100);
    def.double_jump_vel = F::from_ratio(52, 100);

    def.ecb_half_width = F::from_ratio(38, 100);
    def.ecb_height = F::from_ratio(155, 100);
    def.ledge_grab_offset_x = F::from_ratio(52, 100);
    def.ledge_grab_offset_y = F::from_ratio(124, 100);

    def.max_jumps = 2;
    def.jumpsquat_frames = 3;
    def.anim_style = AnimStyle::FluxHydro;

    // Compact 1.55u aero-speedster rig (feet grounded at y = 0.00, crown at y = 1.55)
    def.rest_offsets[static_cast<std::size_t>(BoneId::Pelvis)] = Vec3{F::zero(), F::from_ratio(78, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Spine)] = Vec3{F::zero(), F::from_ratio(18, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Chest)] = Vec3{F::zero(), F::from_ratio(22, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Neck)] = Vec3{F::zero(), F::from_ratio(13, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Head)] = Vec3{F::zero(), F::from_ratio(24, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::ShoulderL)] =
        Vec3{F::zero(), F::from_ratio(4, 100), F::from_ratio(-19, 100)};
    def.rest_offsets[static_cast<std::size_t>(BoneId::ShoulderR)] =
        Vec3{F::zero(), F::from_ratio(4, 100), F::from_ratio(19, 100)};
    def.rest_offsets[static_cast<std::size_t>(BoneId::ElbowL)] = Vec3{F::zero(), F::from_ratio(-25, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::HandL)] = Vec3{F::zero(), F::from_ratio(-25, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::ElbowR)] = Vec3{F::zero(), F::from_ratio(-25, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::HandR)] = Vec3{F::zero(), F::from_ratio(-25, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::HipL)] =
        Vec3{F::zero(), F::from_ratio(-4, 100), F::from_ratio(-12, 100)};
    def.rest_offsets[static_cast<std::size_t>(BoneId::HipR)] =
        Vec3{F::zero(), F::from_ratio(-4, 100), F::from_ratio(12, 100)};
    def.rest_offsets[static_cast<std::size_t>(BoneId::KneeL)] = Vec3{F::zero(), F::from_ratio(-37, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::FootL)] = Vec3{F::zero(), F::from_ratio(-37, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::KneeR)] = Vec3{F::zero(), F::from_ratio(-37, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::FootR)] = Vec3{F::zero(), F::from_ratio(-37, 100), F::zero()};

    def.hurtboxes[0] = HurtboxDef{BoneId::Head, Vec3::zero(), F::from_ratio(22, 100)};
    def.hurtboxes[1] = HurtboxDef{BoneId::Chest, Vec3::zero(), F::from_ratio(23, 100)};
    def.hurtboxes[2] = HurtboxDef{BoneId::Pelvis, Vec3::zero(), F::from_ratio(22, 100)};
    def.hurtboxes[3] = HurtboxDef{BoneId::ElbowL, Vec3::zero(), F::from_ratio(14, 100)};
    def.hurtboxes[4] = HurtboxDef{BoneId::ElbowR, Vec3::zero(), F::from_ratio(14, 100)};
    def.hurtboxes[5] = HurtboxDef{BoneId::KneeL, Vec3::zero(), F::from_ratio(16, 100)};
    def.hurtboxes[6] = HurtboxDef{BoneId::KneeR, Vec3::zero(), F::from_ratio(16, 100)};

    // Rapid wrist-blade normals
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::Jab)];
        m.total_frames = 12;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(16, 100), F::zero(), F::zero()},
            F::from_ratio(32, 100), 2, 4,
            F::from_int(3), F::from_int(12), F::from_ratio(30, 100),
            degrees_to_bam(52), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::ElbowR, Vec3{F::from_ratio(8, 100), F::zero(), F::zero()},
            F::from_ratio(28, 100), 2, 4,
            F::from_int(2), F::from_int(10), F::from_ratio(28, 100),
            degrees_to_bam(52), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::ForwardTilt)];
        m.total_frames = 18;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(24, 100), F::zero(), F::zero()},
            F::from_ratio(36, 100), 4, 7,
            F::from_int(7), F::from_int(18), F::from_ratio(66, 100),
            degrees_to_bam(38), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::ElbowR, Vec3{F::from_ratio(10, 100), F::zero(), F::zero()},
            F::from_ratio(32, 100), 4, 7,
            F::from_int(6), F::from_int(16), F::from_ratio(60, 100),
            degrees_to_bam(38), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::UpTilt)];
        m.total_frames = 19;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(10, 100), F::from_ratio(18, 100), F::zero()},
            F::from_ratio(36, 100), 4, 8,
            F::from_int(6), F::from_int(22), F::from_ratio(68, 100),
            degrees_to_bam(84), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Head, Vec3{F::zero(), F::from_ratio(10, 100), F::zero()},
            F::from_ratio(32, 100), 4, 8,
            F::from_int(5), F::from_int(19), F::from_ratio(62, 100),
            degrees_to_bam(84), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::DownTilt)];
        m.total_frames = 17;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::FootR, Vec3{F::from_ratio(18, 100), F::zero(), F::zero()},
            F::from_ratio(34, 100), 4, 7,
            F::from_int(6), F::from_int(16), F::from_ratio(58, 100),
            degrees_to_bam(76), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::KneeR, Vec3{F::from_ratio(8, 100), F::zero(), F::zero()},
            F::from_ratio(30, 100), 4, 7,
            F::from_int(5), F::from_int(14), F::from_ratio(54, 100),
            degrees_to_bam(76), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::DashAttack)];
        m.total_frames = 22;
        m.boost_mode = MoveBoostMode::LungeNoHelpless;
        m.boost_frame = 2;
        m.boost_vel_x = F::from_ratio(38, 100);
        m.boost_vel_y = F::zero();
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(18, 100), F::zero(), F::zero()},
            F::from_ratio(36, 100), 4, 10,
            F::from_int(7), F::from_int(20), F::from_ratio(66, 100),
            degrees_to_bam(58), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Chest, Vec3{F::from_ratio(10, 100), F::zero(), F::zero()},
            F::from_ratio(34, 100), 4, 10,
            F::from_int(6), F::from_int(18), F::from_ratio(62, 100),
            degrees_to_bam(58), 1, 0, 0};
    }
    // Agile blade strongs
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::ForwardStrong)];
        m.total_frames = 34;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(28, 100), F::zero(), F::zero()},
            F::from_ratio(42, 100), 8, 12,
            F::from_int(12), F::from_int(26), F::from_ratio(96, 100),
            degrees_to_bam(34), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::ElbowR, Vec3{F::from_ratio(12, 100), F::zero(), F::zero()},
            F::from_ratio(36, 100), 8, 12,
            F::from_int(10), F::from_int(22), F::from_ratio(86, 100),
            degrees_to_bam(34), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::UpStrong)];
        m.total_frames = 31;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(6, 100), F::from_ratio(24, 100), F::zero()},
            F::from_ratio(44, 100), 6, 11,
            F::from_int(11), F::from_int(26), F::from_ratio(94, 100),
            degrees_to_bam(86), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Head, Vec3{F::zero(), F::from_ratio(16, 100), F::zero()},
            F::from_ratio(40, 100), 6, 11,
            F::from_int(9), F::from_int(22), F::from_ratio(84, 100),
            degrees_to_bam(86), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::DownStrong)];
        m.total_frames = 30;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::FootR, Vec3{F::from_ratio(22, 100), F::from_ratio(-4, 100), F::zero()},
            F::from_ratio(38, 100), 6, 10,
            F::from_int(10), F::from_int(24), F::from_ratio(88, 100),
            degrees_to_bam(28), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::FootL, Vec3{F::from_ratio(-22, 100), F::from_ratio(-4, 100), F::zero()},
            F::from_ratio(38, 100), 6, 10,
            F::from_int(10), F::from_int(24), F::from_ratio(88, 100),
            degrees_to_bam(152), 1, 0, 0};
    }
    // Distinct Hydro aerials (ultra-snappy wrist-blade & skate slashes)
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::NeutralAir)];
        m.total_frames = 22;
        m.landing_lag_frames = 7;
        m.is_aerial = 1;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(14, 100), F::zero(), F::zero()},
            F::from_ratio(38, 100), 3, 12,
            F::from_int(6), F::from_int(15), F::from_ratio(58, 100),
            degrees_to_bam(55), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::HandL, Vec3{F::from_ratio(-14, 100), F::zero(), F::zero()},
            F::from_ratio(38, 100), 3, 12,
            F::from_int(6), F::from_int(15), F::from_ratio(58, 100),
            degrees_to_bam(125), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::ForwardAir)];
        m.total_frames = 24;
        m.landing_lag_frames = 8;
        m.is_aerial = 1;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(24, 100), F::zero(), F::zero()},
            F::from_ratio(38, 100), 5, 9,
            F::from_int(8), F::from_int(19), F::from_ratio(72, 100),
            degrees_to_bam(42), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::ElbowR, Vec3{F::from_ratio(10, 100), F::zero(), F::zero()},
            F::from_ratio(34, 100), 5, 9,
            F::from_int(7), F::from_int(17), F::from_ratio(66, 100),
            degrees_to_bam(42), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::BackAir)];
        m.total_frames = 23;
        m.landing_lag_frames = 8;
        m.is_aerial = 1;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::FootL, Vec3{F::from_ratio(-22, 100), F::zero(), F::zero()},
            F::from_ratio(38, 100), 5, 9,
            F::from_int(9), F::from_int(21), F::from_ratio(82, 100),
            degrees_to_bam(142), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::KneeL, Vec3{F::from_ratio(-10, 100), F::zero(), F::zero()},
            F::from_ratio(34, 100), 5, 9,
            F::from_int(7), F::from_int(18), F::from_ratio(74, 100),
            degrees_to_bam(142), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::UpAir)];
        m.total_frames = 21;
        m.landing_lag_frames = 7;
        m.is_aerial = 1;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::zero(), F::from_ratio(18, 100), F::zero()},
            F::from_ratio(40, 100), 4, 9,
            F::from_int(7), F::from_int(20), F::from_ratio(74, 100),
            degrees_to_bam(82), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Head, Vec3{F::zero(), F::from_ratio(10, 100), F::zero()},
            F::from_ratio(36, 100), 4, 9,
            F::from_int(6), F::from_int(18), F::from_ratio(66, 100),
            degrees_to_bam(82), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::DownAir)];
        m.total_frames = 27;
        m.landing_lag_frames = 10;
        m.is_aerial = 1;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::FootR, Vec3{F::zero(), F::from_ratio(-12, 100), F::zero()},
            F::from_ratio(38, 100), 7, 11,
            F::from_int(9), F::from_int(21), F::from_ratio(82, 100),
            degrees_to_bam(275), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::KneeR, Vec3{F::zero(), F::from_ratio(-6, 100), F::zero()},
            F::from_ratio(34, 100), 7, 11,
            F::from_int(7), F::from_int(18), F::from_ratio(74, 100),
            degrees_to_bam(275), 1, 0, 0};
    }
    // Crisp combo grab & throws
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::Grab)];
        m.total_frames = 24;
        m.hitbox_count = 1;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(22, 100), F::zero(), F::zero()},
            F::from_ratio(40, 100), 6, 9,
            F::zero(), F::zero(), F::zero(),
            0u, 0, 1, 1};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::ForwardThrow)];
        m.total_frames = 18;
        m.hitbox_count = 1;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3::zero(),
            F::from_ratio(46, 100), 6, 6,
            F::from_int(7), F::from_int(28), F::from_ratio(74, 100),
            degrees_to_bam(42), 0, 0, 1};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::BackThrow)];
        m.total_frames = 19;
        m.hitbox_count = 1;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandL, Vec3::zero(),
            F::from_ratio(46, 100), 7, 7,
            F::from_int(8), F::from_int(30), F::from_ratio(82, 100),
            degrees_to_bam(136), 0, 0, 1};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::UpThrow)];
        m.total_frames = 18;
        m.hitbox_count = 1;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::zero(), F::from_ratio(20, 100), F::zero()},
            F::from_ratio(46, 100), 6, 6,
            F::from_int(6), F::from_int(30), F::from_ratio(66, 100),
            degrees_to_bam(88), 0, 0, 1};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::DownThrow)];
        m.total_frames = 18;
        m.hitbox_count = 1;
        m.hitboxes[0] = HitboxDef{
            BoneId::Pelvis, Vec3{F::from_ratio(16, 100), F::zero(), F::zero()},
            F::from_ratio(46, 100), 7, 7,
            F::from_int(6), F::from_int(24), F::from_ratio(46, 100),
            degrees_to_bam(76), 0, 0, 1};
    }
    // 4 Hydro specials
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::NeutralSpecial)];
        m.total_frames = 28;
        m.spawns_projectile = 0;
        m.special_behavior = SpecialBehavior::HydroStream;
        m.boost_mode = MoveBoostMode::None;
        m.boost_vel_x = F::zero();
        m.boost_vel_y = F::zero();
        m.hitbox_count = 0;
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::SideSpecial)];
        m.total_frames = 26;
        m.spawns_projectile = 0;
        m.special_behavior = SpecialBehavior::HydroSlide;
        m.boost_mode = MoveBoostMode::None;
        m.boost_vel_x = F::zero();
        m.boost_vel_y = F::zero();
        m.hitbox_count = 0;
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::UpSpecial)];
        m.total_frames = 34;
        m.spawns_projectile = 0;
        m.special_behavior = SpecialBehavior::HydroSpiral;
        m.boost_mode = MoveBoostMode::None;
        m.boost_vel_x = F::zero();
        m.boost_vel_y = F::zero();
        m.hitbox_count = 0;
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::DownSpecial)];
        m.total_frames = 20;
        m.spawns_projectile = 0;
        m.special_behavior = SpecialBehavior::PhaseShift;
        m.boost_mode = MoveBoostMode::None;
        m.boost_vel_x = F::zero();
        m.boost_vel_y = F::zero();
        m.hitbox_count = 0;
    }
    return def;
}

[[nodiscard]] constexpr CharacterDef make_fluxo_bio_character_def() noexcept {
    using F = Fixed32;
    CharacterDef def = make_base_character_def();

    // Form 1 (Bio) — Midrange Whip-Zoner (weight ~100 -> 1.00)
    def.weight_factor = F::from_ratio(100, 100);
    def.gravity = F::from_ratio(20, 1000);
    def.max_fall_speed = F::from_ratio(32, 100);
    def.fast_fall_speed = F::from_ratio(52, 100);

    def.walk_speed = F::from_ratio(16, 100);
    def.run_speed = F::from_ratio(27, 100);
    def.ground_accel = F::from_ratio(40, 1000);
    def.ground_friction = F::from_ratio(30, 1000);

    def.air_speed = F::from_ratio(25, 100);
    def.air_accel = F::from_ratio(25, 1000);
    def.air_friction = F::from_ratio(5, 1000);

    def.full_hop_vel = F::from_ratio(52, 100);
    def.short_hop_vel = F::from_ratio(34, 100);
    def.double_jump_vel = F::from_ratio(50, 100);

    def.ecb_half_width = F::from_ratio(42, 100);
    def.ecb_height = F::from_ratio(176, 100);
    def.ledge_grab_offset_x = F::from_ratio(55, 100);
    def.ledge_grab_offset_y = F::from_ratio(140, 100);

    def.max_jumps = 2;
    def.jumpsquat_frames = 4;
    def.anim_style = AnimStyle::FluxBio;

    // Poised 1.76u whip-zoner rig (feet grounded at y = 0.00, crown at y = 1.76)
    def.rest_offsets[static_cast<std::size_t>(BoneId::Pelvis)] = Vec3{F::zero(), F::from_ratio(90, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Spine)] = Vec3{F::zero(), F::from_ratio(21, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Chest)] = Vec3{F::zero(), F::from_ratio(25, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Neck)] = Vec3{F::zero(), F::from_ratio(14, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Head)] = Vec3{F::zero(), F::from_ratio(26, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::ShoulderL)] =
        Vec3{F::zero(), F::from_ratio(5, 100), F::from_ratio(-22, 100)};
    def.rest_offsets[static_cast<std::size_t>(BoneId::ShoulderR)] =
        Vec3{F::zero(), F::from_ratio(5, 100), F::from_ratio(22, 100)};
    def.rest_offsets[static_cast<std::size_t>(BoneId::ElbowL)] = Vec3{F::zero(), F::from_ratio(-30, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::HandL)] = Vec3{F::zero(), F::from_ratio(-30, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::ElbowR)] = Vec3{F::zero(), F::from_ratio(-30, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::HandR)] = Vec3{F::zero(), F::from_ratio(-30, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::HipL)] =
        Vec3{F::zero(), F::from_ratio(-4, 100), F::from_ratio(-14, 100)};
    def.rest_offsets[static_cast<std::size_t>(BoneId::HipR)] =
        Vec3{F::zero(), F::from_ratio(-4, 100), F::from_ratio(14, 100)};
    def.rest_offsets[static_cast<std::size_t>(BoneId::KneeL)] = Vec3{F::zero(), F::from_ratio(-43, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::FootL)] = Vec3{F::zero(), F::from_ratio(-43, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::KneeR)] = Vec3{F::zero(), F::from_ratio(-43, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::FootR)] = Vec3{F::zero(), F::from_ratio(-43, 100), F::zero()};

    def.hurtboxes[0] = HurtboxDef{BoneId::Head, Vec3::zero(), F::from_ratio(24, 100)};
    def.hurtboxes[1] = HurtboxDef{BoneId::Chest, Vec3::zero(), F::from_ratio(26, 100)};
    def.hurtboxes[2] = HurtboxDef{BoneId::Pelvis, Vec3::zero(), F::from_ratio(25, 100)};
    def.hurtboxes[3] = HurtboxDef{BoneId::ElbowL, Vec3::zero(), F::from_ratio(16, 100)};
    def.hurtboxes[4] = HurtboxDef{BoneId::ElbowR, Vec3::zero(), F::from_ratio(16, 100)};
    def.hurtboxes[5] = HurtboxDef{BoneId::KneeL, Vec3::zero(), F::from_ratio(18, 100)};
    def.hurtboxes[6] = HurtboxDef{BoneId::KneeR, Vec3::zero(), F::from_ratio(18, 100)};

    // Extended whip normals
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::Jab)];
        m.total_frames = 15;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(24, 100), F::zero(), F::zero()},
            F::from_ratio(34, 100), 4, 6,
            F::from_int(4), F::from_int(13), F::from_ratio(34, 100),
            degrees_to_bam(46), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::ElbowR, Vec3{F::from_ratio(12, 100), F::zero(), F::zero()},
            F::from_ratio(30, 100), 4, 6,
            F::from_int(3), F::from_int(11), F::from_ratio(30, 100),
            degrees_to_bam(46), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::ForwardTilt)];
        m.total_frames = 24;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(42, 100), F::zero(), F::zero()},
            F::from_ratio(42, 100), 6, 10,
            F::from_int(9), F::from_int(21), F::from_ratio(76, 100),
            degrees_to_bam(38), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(16, 100), F::zero(), F::zero()},
            F::from_ratio(36, 100), 6, 10,
            F::from_int(7), F::from_int(18), F::from_ratio(68, 100),
            degrees_to_bam(38), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::UpTilt)];
        m.total_frames = 22;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(16, 100), F::from_ratio(24, 100), F::zero()},
            F::from_ratio(44, 100), 5, 10,
            F::from_int(8), F::from_int(24), F::from_ratio(76, 100),
            degrees_to_bam(86), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Chest, Vec3{F::from_ratio(8, 100), F::from_ratio(16, 100), F::zero()},
            F::from_ratio(38, 100), 5, 10,
            F::from_int(6), F::from_int(20), F::from_ratio(68, 100),
            degrees_to_bam(86), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::DownTilt)];
        m.total_frames = 21;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(36, 100), F::from_ratio(-10, 100), F::zero()},
            F::from_ratio(38, 100), 6, 9,
            F::from_int(7), F::from_int(18), F::from_ratio(64, 100),
            degrees_to_bam(72), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::ElbowR, Vec3{F::from_ratio(16, 100), F::from_ratio(-6, 100), F::zero()},
            F::from_ratio(34, 100), 6, 9,
            F::from_int(6), F::from_int(16), F::from_ratio(58, 100),
            degrees_to_bam(72), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::DashAttack)];
        m.total_frames = 27;
        m.boost_mode = MoveBoostMode::LungeNoHelpless;
        m.boost_frame = 3;
        m.boost_vel_x = F::from_ratio(30, 100);
        m.boost_vel_y = F::zero();
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(30, 100), F::zero(), F::zero()},
            F::from_ratio(40, 100), 6, 12,
            F::from_int(9), F::from_int(22), F::from_ratio(72, 100),
            degrees_to_bam(50), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Chest, Vec3{F::from_ratio(12, 100), F::zero(), F::zero()},
            F::from_ratio(36, 100), 6, 12,
            F::from_int(7), F::from_int(19), F::from_ratio(66, 100),
            degrees_to_bam(50), 1, 0, 0};
    }
    // Sweeping whip strongs
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::ForwardStrong)];
        m.total_frames = 40;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(52, 100), F::zero(), F::zero()},
            F::from_ratio(46, 100), 12, 16,
            F::from_int(14), F::from_int(28), F::from_ratio(102, 100),
            degrees_to_bam(38), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(22, 100), F::zero(), F::zero()},
            F::from_ratio(40, 100), 12, 16,
            F::from_int(11), F::from_int(24), F::from_ratio(90, 100),
            degrees_to_bam(38), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::UpStrong)];
        m.total_frames = 37;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(10, 100), F::from_ratio(34, 100), F::zero()},
            F::from_ratio(48, 100), 9, 14,
            F::from_int(13), F::from_int(28), F::from_ratio(100, 100),
            degrees_to_bam(88), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Head, Vec3{F::zero(), F::from_ratio(20, 100), F::zero()},
            F::from_ratio(42, 100), 9, 14,
            F::from_int(11), F::from_int(24), F::from_ratio(88, 100),
            degrees_to_bam(88), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::DownStrong)];
        m.total_frames = 36;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(38, 100), F::from_ratio(-8, 100), F::zero()},
            F::from_ratio(42, 100), 8, 13,
            F::from_int(12), F::from_int(26), F::from_ratio(92, 100),
            degrees_to_bam(36), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::HandL, Vec3{F::from_ratio(-38, 100), F::from_ratio(-8, 100), F::zero()},
            F::from_ratio(42, 100), 8, 13,
            F::from_int(12), F::from_int(26), F::from_ratio(92, 100),
            degrees_to_bam(144), 1, 0, 0};
    }
    // Distinct Bio aerials (midrange plasma-whip arcs)
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::NeutralAir)];
        m.total_frames = 27;
        m.landing_lag_frames = 9;
        m.is_aerial = 1;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(20, 100), F::zero(), F::zero()},
            F::from_ratio(46, 100), 5, 16,
            F::from_int(8), F::from_int(18), F::from_ratio(66, 100),
            degrees_to_bam(52), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Pelvis, Vec3::zero(),
            F::from_ratio(40, 100), 5, 16,
            F::from_int(6), F::from_int(15), F::from_ratio(58, 100),
            degrees_to_bam(52), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::ForwardAir)];
        m.total_frames = 28;
        m.landing_lag_frames = 9;
        m.is_aerial = 1;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(44, 100), F::zero(), F::zero()},
            F::from_ratio(42, 100), 7, 11,
            F::from_int(10), F::from_int(22), F::from_ratio(82, 100),
            degrees_to_bam(40), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(18, 100), F::zero(), F::zero()},
            F::from_ratio(36, 100), 7, 11,
            F::from_int(8), F::from_int(18), F::from_ratio(72, 100),
            degrees_to_bam(40), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::BackAir)];
        m.total_frames = 26;
        m.landing_lag_frames = 9;
        m.is_aerial = 1;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandL, Vec3{F::from_ratio(-42, 100), F::zero(), F::zero()},
            F::from_ratio(40, 100), 6, 10,
            F::from_int(10), F::from_int(23), F::from_ratio(86, 100),
            degrees_to_bam(140), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::HandL, Vec3{F::from_ratio(-18, 100), F::zero(), F::zero()},
            F::from_ratio(36, 100), 6, 10,
            F::from_int(8), F::from_int(19), F::from_ratio(76, 100),
            degrees_to_bam(140), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::UpAir)];
        m.total_frames = 25;
        m.landing_lag_frames = 8;
        m.is_aerial = 1;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::zero(), F::from_ratio(28, 100), F::zero()},
            F::from_ratio(46, 100), 6, 11,
            F::from_int(9), F::from_int(22), F::from_ratio(80, 100),
            degrees_to_bam(86), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Head, Vec3{F::zero(), F::from_ratio(14, 100), F::zero()},
            F::from_ratio(40, 100), 6, 11,
            F::from_int(7), F::from_int(19), F::from_ratio(72, 100),
            degrees_to_bam(86), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::DownAir)];
        m.total_frames = 30;
        m.landing_lag_frames = 11;
        m.is_aerial = 1;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::zero(), F::from_ratio(-26, 100), F::zero()},
            F::from_ratio(44, 100), 8, 13,
            F::from_int(11), F::from_int(23), F::from_ratio(90, 100),
            degrees_to_bam(274), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::KneeR, Vec3{F::zero(), F::from_ratio(-8, 100), F::zero()},
            F::from_ratio(38, 100), 8, 13,
            F::from_int(9), F::from_int(20), F::from_ratio(82, 100),
            degrees_to_bam(274), 1, 0, 0};
    }
    // Extended Plasma Whip Grab (Spec §2: local_offset.x = 0.65, radius = 0.50)
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::Grab)];
        m.total_frames = 30;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(65, 100), F::zero(), F::zero()},
            F::from_ratio(50, 100), 9, 14,
            F::zero(), F::zero(), F::zero(),
            0u, 0, 1, 1};
        m.hitboxes[1] = HitboxDef{
            BoneId::Chest, Vec3{F::from_ratio(30, 100), F::zero(), F::zero()},
            F::from_ratio(42, 100), 9, 14,
            F::zero(), F::zero(), F::zero(),
            0u, 1, 1, 1};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::ForwardThrow)];
        m.total_frames = 21;
        m.hitbox_count = 1;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3::zero(),
            F::from_ratio(50, 100), 8, 8,
            F::from_int(10), F::from_int(32), F::from_ratio(88, 100),
            degrees_to_bam(40), 0, 0, 1};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::BackThrow)];
        m.total_frames = 22;
        m.hitbox_count = 1;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandL, Vec3::zero(),
            F::from_ratio(50, 100), 9, 9,
            F::from_int(12), F::from_int(36), F::from_ratio(98, 100),
            degrees_to_bam(138), 0, 0, 1};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::UpThrow)];
        m.total_frames = 22;
        m.hitbox_count = 1;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::zero(), F::from_ratio(26, 100), F::zero()},
            F::from_ratio(50, 100), 8, 8,
            F::from_int(11), F::from_int(34), F::from_ratio(92, 100),
            degrees_to_bam(88), 0, 0, 1};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::DownThrow)];
        m.total_frames = 21;
        m.hitbox_count = 1;
        m.hitboxes[0] = HitboxDef{
            BoneId::Pelvis, Vec3{F::from_ratio(18, 100), F::zero(), F::zero()},
            F::from_ratio(50, 100), 8, 8,
            F::from_int(8), F::from_int(26), F::from_ratio(58, 100),
            degrees_to_bam(78), 0, 0, 1};
    }
    // 4 Bio specials
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::NeutralSpecial)];
        m.total_frames = 30;
        m.spawns_projectile = 0;
        m.special_behavior = SpecialBehavior::SolarBurst;
        m.boost_mode = MoveBoostMode::None;
        m.boost_vel_x = F::zero();
        m.boost_vel_y = F::zero();
        m.hitbox_count = 0;
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::SideSpecial)];
        m.total_frames = 28;
        m.spawns_projectile = 0;
        m.special_behavior = SpecialBehavior::BioDisc;
        m.boost_mode = MoveBoostMode::None;
        m.boost_vel_x = F::zero();
        m.boost_vel_y = F::zero();
        m.hitbox_count = 0;
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::UpSpecial)];
        m.total_frames = 32;
        m.spawns_projectile = 0;
        m.special_behavior = SpecialBehavior::VineTether;
        m.boost_mode = MoveBoostMode::None;
        m.boost_vel_x = F::zero();
        m.boost_vel_y = F::zero();
        m.hitbox_count = 0;
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::DownSpecial)];
        m.total_frames = 20;
        m.spawns_projectile = 0;
        m.special_behavior = SpecialBehavior::PhaseShift;
        m.boost_mode = MoveBoostMode::None;
        m.boost_vel_x = F::zero();
        m.boost_vel_y = F::zero();
        m.hitbox_count = 0;
    }
    return def;
}

[[nodiscard]] constexpr CharacterDef make_fluxo_pyro_character_def() noexcept {
    using F = Fixed32;
    CharacterDef def = make_base_character_def();

    // Form 2 (Pyro) — Towering Winged Heavy Finisher (weight ~118 -> 0.85)
    def.weight_factor = F::from_ratio(85, 100);
    def.gravity = F::from_ratio(21, 1000);
    def.max_fall_speed = F::from_ratio(35, 100);
    def.fast_fall_speed = F::from_ratio(56, 100);

    def.walk_speed = F::from_ratio(15, 100);
    def.run_speed = F::from_ratio(30, 100);
    def.ground_accel = F::from_ratio(36, 1000);
    def.ground_friction = F::from_ratio(28, 1000);

    def.air_speed = F::from_ratio(23, 100);
    def.air_accel = F::from_ratio(22, 1000);
    def.air_friction = F::from_ratio(6, 1000);

    def.full_hop_vel = F::from_ratio(52, 100);
    def.short_hop_vel = F::from_ratio(34, 100);
    def.double_jump_vel = F::from_ratio(48, 100);

    def.ecb_half_width = F::from_ratio(50, 100);
    def.ecb_height = F::from_ratio(208, 100);
    def.ledge_grab_offset_x = F::from_ratio(62, 100);
    def.ledge_grab_offset_y = F::from_ratio(166, 100);

    def.max_jumps = 3;
    def.jumpsquat_frames = 5;
    def.anim_style = AnimStyle::FluxPyro;

    // Towering 2.08u winged heavy rig (feet grounded at y = 0.00, crown at y = 2.08)
    def.rest_offsets[static_cast<std::size_t>(BoneId::Pelvis)] = Vec3{F::zero(), F::from_ratio(104, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Spine)] = Vec3{F::zero(), F::from_ratio(26, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Chest)] = Vec3{F::zero(), F::from_ratio(32, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Neck)] = Vec3{F::zero(), F::from_ratio(16, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::Head)] = Vec3{F::zero(), F::from_ratio(30, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::ShoulderL)] =
        Vec3{F::zero(), F::from_ratio(6, 100), F::from_ratio(-28, 100)};
    def.rest_offsets[static_cast<std::size_t>(BoneId::ShoulderR)] =
        Vec3{F::zero(), F::from_ratio(6, 100), F::from_ratio(28, 100)};
    def.rest_offsets[static_cast<std::size_t>(BoneId::ElbowL)] = Vec3{F::zero(), F::from_ratio(-34, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::HandL)] = Vec3{F::zero(), F::from_ratio(-34, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::ElbowR)] = Vec3{F::zero(), F::from_ratio(-34, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::HandR)] = Vec3{F::zero(), F::from_ratio(-34, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::HipL)] =
        Vec3{F::zero(), F::from_ratio(-6, 100), F::from_ratio(-17, 100)};
    def.rest_offsets[static_cast<std::size_t>(BoneId::HipR)] =
        Vec3{F::zero(), F::from_ratio(-6, 100), F::from_ratio(17, 100)};
    def.rest_offsets[static_cast<std::size_t>(BoneId::KneeL)] = Vec3{F::zero(), F::from_ratio(-49, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::FootL)] = Vec3{F::zero(), F::from_ratio(-49, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::KneeR)] = Vec3{F::zero(), F::from_ratio(-49, 100), F::zero()};
    def.rest_offsets[static_cast<std::size_t>(BoneId::FootR)] = Vec3{F::zero(), F::from_ratio(-49, 100), F::zero()};

    def.hurtboxes[0] = HurtboxDef{BoneId::Head, Vec3::zero(), F::from_ratio(28, 100)};
    def.hurtboxes[1] = HurtboxDef{BoneId::Chest, Vec3::zero(), F::from_ratio(34, 100)};
    def.hurtboxes[2] = HurtboxDef{BoneId::Pelvis, Vec3::zero(), F::from_ratio(31, 100)};
    def.hurtboxes[3] = HurtboxDef{BoneId::ElbowL, Vec3::zero(), F::from_ratio(20, 100)};
    def.hurtboxes[4] = HurtboxDef{BoneId::ElbowR, Vec3::zero(), F::from_ratio(20, 100)};
    def.hurtboxes[5] = HurtboxDef{BoneId::KneeL, Vec3::zero(), F::from_ratio(22, 100)};
    def.hurtboxes[6] = HurtboxDef{BoneId::KneeR, Vec3::zero(), F::from_ratio(22, 100)};

    // Heavy blazing gauntlet normals
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::Jab)];
        m.total_frames = 18;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(18, 100), F::zero(), F::zero()},
            F::from_ratio(42, 100), 5, 8,
            F::from_int(6), F::from_int(18), F::from_ratio(48, 100),
            degrees_to_bam(42), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Chest, Vec3{F::from_ratio(14, 100), F::zero(), F::zero()},
            F::from_ratio(40, 100), 5, 8,
            F::from_int(5), F::from_int(16), F::from_ratio(44, 100),
            degrees_to_bam(42), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::ForwardTilt)];
        m.total_frames = 28;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(28, 100), F::zero(), F::zero()},
            F::from_ratio(48, 100), 8, 13,
            F::from_int(13), F::from_int(28), F::from_ratio(96, 100),
            degrees_to_bam(34), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::ElbowR, Vec3{F::from_ratio(12, 100), F::zero(), F::zero()},
            F::from_ratio(42, 100), 8, 13,
            F::from_int(11), F::from_int(24), F::from_ratio(86, 100),
            degrees_to_bam(34), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::UpTilt)];
        m.total_frames = 27;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(12, 100), F::from_ratio(24, 100), F::zero()},
            F::from_ratio(50, 100), 7, 12,
            F::from_int(12), F::from_int(28), F::from_ratio(92, 100),
            degrees_to_bam(82), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Chest, Vec3{F::from_ratio(10, 100), F::from_ratio(16, 100), F::zero()},
            F::from_ratio(44, 100), 7, 12,
            F::from_int(10), F::from_int(24), F::from_ratio(82, 100),
            degrees_to_bam(82), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::DownTilt)];
        m.total_frames = 25;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::FootR, Vec3{F::from_ratio(24, 100), F::zero(), F::zero()},
            F::from_ratio(44, 100), 7, 11,
            F::from_int(11), F::from_int(24), F::from_ratio(84, 100),
            degrees_to_bam(32), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::KneeR, Vec3{F::from_ratio(10, 100), F::zero(), F::zero()},
            F::from_ratio(40, 100), 7, 11,
            F::from_int(9), F::from_int(20), F::from_ratio(74, 100),
            degrees_to_bam(32), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::DashAttack)];
        m.total_frames = 32;
        m.boost_mode = MoveBoostMode::LungeNoHelpless;
        m.boost_frame = 4;
        m.boost_vel_x = F::from_ratio(34, 100);
        m.boost_vel_y = F::zero();
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::Chest, Vec3{F::from_ratio(20, 100), F::zero(), F::zero()},
            F::from_ratio(50, 100), 7, 14,
            F::from_int(14), F::from_int(30), F::from_ratio(96, 100),
            degrees_to_bam(46), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(18, 100), F::zero(), F::zero()},
            F::from_ratio(46, 100), 7, 14,
            F::from_int(12), F::from_int(26), F::from_ratio(86, 100),
            degrees_to_bam(46), 1, 0, 0};
    }
    // Powerhouse finisher strongs
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::ForwardStrong)];
        m.total_frames = 46;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(36, 100), F::zero(), F::zero()},
            F::from_ratio(54, 100), 14, 19,
            F::from_int(20), F::from_int(38), F::from_ratio(116, 100),
            degrees_to_bam(34), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::ElbowR, Vec3{F::from_ratio(16, 100), F::zero(), F::zero()},
            F::from_ratio(48, 100), 14, 19,
            F::from_int(17), F::from_int(34), F::from_ratio(106, 100),
            degrees_to_bam(34), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::UpStrong)];
        m.total_frames = 42;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::Head, Vec3{F::from_ratio(8, 100), F::from_ratio(30, 100), F::zero()},
            F::from_ratio(56, 100), 11, 17,
            F::from_int(19), F::from_int(36), F::from_ratio(114, 100),
            degrees_to_bam(86), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Chest, Vec3{F::zero(), F::from_ratio(20, 100), F::zero()},
            F::from_ratio(50, 100), 11, 17,
            F::from_int(16), F::from_int(32), F::from_ratio(104, 100),
            degrees_to_bam(86), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::DownStrong)];
        m.total_frames = 44;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(32, 100), F::from_ratio(-10, 100), F::zero()},
            F::from_ratio(50, 100), 12, 17,
            F::from_int(17), F::from_int(34), F::from_ratio(108, 100),
            degrees_to_bam(30), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::HandL, Vec3{F::from_ratio(-32, 100), F::from_ratio(-10, 100), F::zero()},
            F::from_ratio(50, 100), 12, 17,
            F::from_int(17), F::from_int(34), F::from_ratio(108, 100),
            degrees_to_bam(150), 1, 0, 0};
    }
    // Distinct Pyro aerials (massive blazing wing & gauntlet hits)
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::NeutralAir)];
        m.total_frames = 35;
        m.landing_lag_frames = 12;
        m.is_aerial = 1;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::Chest, Vec3::zero(),
            F::from_ratio(56, 100), 7, 17,
            F::from_int(13), F::from_int(26), F::from_ratio(92, 100),
            degrees_to_bam(48), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Pelvis, Vec3::zero(),
            F::from_ratio(50, 100), 7, 17,
            F::from_int(11), F::from_int(22), F::from_ratio(82, 100),
            degrees_to_bam(48), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::ForwardAir)];
        m.total_frames = 34;
        m.landing_lag_frames = 12;
        m.is_aerial = 1;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(28, 100), F::zero(), F::zero()},
            F::from_ratio(50, 100), 10, 15,
            F::from_int(15), F::from_int(32), F::from_ratio(106, 100),
            degrees_to_bam(36), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::ElbowR, Vec3{F::from_ratio(14, 100), F::zero(), F::zero()},
            F::from_ratio(44, 100), 10, 15,
            F::from_int(13), F::from_int(28), F::from_ratio(96, 100),
            degrees_to_bam(36), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::BackAir)];
        m.total_frames = 33;
        m.landing_lag_frames = 12;
        m.is_aerial = 1;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandL, Vec3{F::from_ratio(-26, 100), F::zero(), F::zero()},
            F::from_ratio(50, 100), 9, 14,
            F::from_int(16), F::from_int(34), F::from_ratio(110, 100),
            degrees_to_bam(144), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Chest, Vec3{F::from_ratio(-12, 100), F::zero(), F::zero()},
            F::from_ratio(44, 100), 9, 14,
            F::from_int(13), F::from_int(28), F::from_ratio(98, 100),
            degrees_to_bam(144), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::UpAir)];
        m.total_frames = 31;
        m.landing_lag_frames = 11;
        m.is_aerial = 1;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::Head, Vec3{F::zero(), F::from_ratio(26, 100), F::zero()},
            F::from_ratio(52, 100), 8, 13,
            F::from_int(14), F::from_int(30), F::from_ratio(102, 100),
            degrees_to_bam(85), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Chest, Vec3{F::zero(), F::from_ratio(16, 100), F::zero()},
            F::from_ratio(46, 100), 8, 13,
            F::from_int(12), F::from_int(26), F::from_ratio(92, 100),
            degrees_to_bam(85), 1, 0, 0};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::DownAir)];
        m.total_frames = 38;
        m.landing_lag_frames = 14;
        m.is_aerial = 1;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::FootR, Vec3{F::zero(), F::from_ratio(-14, 100), F::zero()},
            F::from_ratio(52, 100), 12, 17,
            F::from_int(16), F::from_int(30), F::from_ratio(106, 100),
            degrees_to_bam(270), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::KneeR, Vec3{F::zero(), F::from_ratio(-6, 100), F::zero()},
            F::from_ratio(46, 100), 12, 17,
            F::from_int(14), F::from_int(26), F::from_ratio(96, 100),
            degrees_to_bam(270), 1, 0, 0};
    }
    // Heavy powerhouse grab & throws
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::Grab)];
        m.total_frames = 28;
        m.hitbox_count = 1;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(28, 100), F::zero(), F::zero()},
            F::from_ratio(48, 100), 8, 12,
            F::zero(), F::zero(), F::zero(),
            0u, 0, 1, 1};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::ForwardThrow)];
        m.total_frames = 24;
        m.hitbox_count = 1;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3::zero(),
            F::from_ratio(56, 100), 10, 10,
            F::from_int(14), F::from_int(40), F::from_ratio(104, 100),
            degrees_to_bam(36), 0, 0, 1};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::BackThrow)];
        m.total_frames = 25;
        m.hitbox_count = 1;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandL, Vec3::zero(),
            F::from_ratio(56, 100), 11, 11,
            F::from_int(16), F::from_int(42), F::from_ratio(112, 100),
            degrees_to_bam(142), 0, 0, 1};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::UpThrow)];
        m.total_frames = 24;
        m.hitbox_count = 1;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::zero(), F::from_ratio(28, 100), F::zero()},
            F::from_ratio(56, 100), 10, 10,
            F::from_int(15), F::from_int(40), F::from_ratio(108, 100),
            degrees_to_bam(88), 0, 0, 1};
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::DownThrow)];
        m.total_frames = 24;
        m.hitbox_count = 1;
        m.hitboxes[0] = HitboxDef{
            BoneId::Pelvis, Vec3{F::from_ratio(20, 100), F::zero(), F::zero()},
            F::from_ratio(56, 100), 10, 10,
            F::from_int(13), F::from_int(32), F::from_ratio(72, 100),
            degrees_to_bam(76), 0, 0, 1};
    }
    // 4 Pyro specials
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::NeutralSpecial)];
        m.total_frames = 66;
        m.spawns_projectile = 0;
        m.special_behavior = SpecialBehavior::PyroFlame;
        m.boost_mode = MoveBoostMode::None;
        m.boost_vel_x = F::zero();
        m.boost_vel_y = F::zero();
        m.hitbox_count = 0;
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::SideSpecial)];
        m.total_frames = 38;
        m.spawns_projectile = 0;
        m.special_behavior = SpecialBehavior::FlareBlitz;
        m.boost_mode = MoveBoostMode::None;
        m.boost_vel_x = F::zero();
        m.boost_vel_y = F::zero();
        m.hitbox_count = 0;
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::UpSpecial)];
        m.total_frames = 36;
        m.spawns_projectile = 0;
        m.special_behavior = SpecialBehavior::PyroAscent;
        m.boost_mode = MoveBoostMode::None;
        m.boost_vel_x = F::zero();
        m.boost_vel_y = F::zero();
        m.hitbox_count = 0;
    }
    {
        auto& m = def.moves[static_cast<std::size_t>(MoveId::DownSpecial)];
        m.total_frames = 20;
        m.spawns_projectile = 0;
        m.special_behavior = SpecialBehavior::PhaseShift;
        m.boost_mode = MoveBoostMode::None;
        m.boost_vel_x = F::zero();
        m.boost_vel_y = F::zero();
        m.hitbox_count = 0;
    }
    return def;
}

inline constexpr std::array<CharacterDef, kCharacterCount> kCharacterDefs = {
    make_base_character_def(),
    make_striker_character_def(),
    make_blitz_character_def(),
    make_zephyr_character_def(),
    make_titan_character_def(),
    make_quake_character_def(),
    make_esper_character_def(),
    make_civic_character_def(),
    make_fluxo_hydro_character_def(),
    make_base_character_def(),  // Custom1
    make_base_character_def(),  // Custom2
    make_base_character_def(),  // Custom3
    make_base_character_def(),  // Custom4
    make_base_character_def(),  // Custom5
    make_base_character_def(),  // Custom6
};

// Fluxo Bio (0) and Pyro (1) stance definitions live outside SimRules to keep sizeof(SimRules) <= 64 KiB.
inline constexpr std::array<CharacterDef, 2> kFluxoAltDefs = {{
    make_fluxo_bio_character_def(),
    make_fluxo_pyro_character_def(),
}};

}  // namespace detail

[[nodiscard]] constexpr const CharacterDef& get_character_def(CharacterId id) noexcept {
    const std::size_t idx = static_cast<std::size_t>(id);
    if (idx < kCharacterCount) {
        return detail::kCharacterDefs[idx];
    }
    return detail::kCharacterDefs[static_cast<std::size_t>(CharacterId::Base)];
}

}  // namespace edgecase::sim

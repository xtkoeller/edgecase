#pragma once

#include "sim/fixed.hpp"
#include "sim/skeleton.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace edgecase::sim {

enum class MoveId : uint16_t {
    None = 0,
    Jab = 1,
    ForwardTilt = 2,
    UpTilt = 3,
    DownTilt = 4,
    ForwardStrong = 5,
    UpStrong = 6,
    DownStrong = 7,
    NeutralAir = 8,
    ForwardAir = 9,
    BackAir = 10,
    UpAir = 11,
    DownAir = 12,
    NeutralSpecial = 13,
    UpSpecial = 14,
    DownSpecial = 15,
    LedgeAttack = 16,
    Grab = 17,
    ForwardThrow = 18,
    BackThrow = 19,
    NeutralSpecialProjectile = 20,
    DashAttack = 21,
    SideSpecial = 22,
    UpThrow = 23,
    DownThrow = 24,
    Count = 25,
};

inline constexpr std::size_t kMoveCount = static_cast<std::size_t>(MoveId::Count);
inline constexpr std::size_t kMaxHitboxesPerMove = 2;

enum class MoveBoostMode : uint8_t {
    None = 0,
    UpSpecialHelpless = 1,
    LungeNoHelpless = 2,
};

enum class SpecialBehavior : uint8_t {
    Standard = 0,
    ChargePunch = 1,
    SeismicWave = 2,
    InhaleCopy = 3,
    Reflector = 4,
    MultiHitRise = 5,
    CounterRiposte = 6,
    CommandGrabRise = 7,
    SplitDiveKick = 8,
    AimableDashRise = 9,
    ArcPlungeWave = 10,
    MonolithDrop = 11,
    HelicopterSpin = 12,
    DrumSlam = 13,
    ArmoredRise = 14,
    CitadelAnchor = 15,
    BlasterChargeOrMelee = 16,
    PsiFlash = 17,
    PsiBurn = 18,
    PsiRocket = 19,
    PsiMagnet = 20,
    PocketVault = 21,
    DroneRocket = 22,
    BalloonLift = 23,
    HoloTree = 24,
    PhaseShift = 25,
    HydroStream = 26,
    HydroSlide = 27,
    HydroSpiral = 28,
    SolarBurst = 29,
    BioDisc = 30,
    VineTether = 31,
    PyroFlame = 32,
    FlareBlitz = 33,
    PyroAscent = 34,
};

inline constexpr std::size_t kSpecialBehaviorCount = 35u;

[[nodiscard]] constexpr bool is_state_machine_special_behavior(SpecialBehavior sb) noexcept {
    const uint8_t v = static_cast<uint8_t>(sb);
    return (v >= static_cast<uint8_t>(SpecialBehavior::MultiHitRise) &&
            v <= static_cast<uint8_t>(SpecialBehavior::CitadelAnchor)) ||
           (v >= static_cast<uint8_t>(SpecialBehavior::PsiFlash) &&
            v <= static_cast<uint8_t>(SpecialBehavior::PyroAscent));
}

[[nodiscard]] constexpr bool is_recovery_up_behavior(SpecialBehavior sb) noexcept {
    switch (sb) {
        case SpecialBehavior::MultiHitRise:
        case SpecialBehavior::CommandGrabRise:
        case SpecialBehavior::AimableDashRise:
        case SpecialBehavior::ArcPlungeWave:
        case SpecialBehavior::HelicopterSpin:
        case SpecialBehavior::ArmoredRise:
        case SpecialBehavior::PsiRocket:
        case SpecialBehavior::BalloonLift:
        case SpecialBehavior::HydroSpiral:
        case SpecialBehavior::VineTether:
        case SpecialBehavior::PyroAscent:
            return true;
        default:
            return false;
    }
}

struct HitboxDef {
    BoneId bone{BoneId::HandR};
    Vec3 local_offset{};
    Fixed32 radius{};
    uint16_t start_frame{0};
    uint16_t end_frame{0};
    Fixed32 damage{};
    Fixed32 kb_base{};
    Fixed32 kb_scaling{};
    Angle16 launch_angle{0};
    uint8_t priority{0};
    uint8_t is_grab{0};
    uint8_t unblockable{0};
};

struct MoveDef {
    MoveId id{MoveId::None};
    uint16_t total_frames{0};
    uint16_t landing_lag_frames{0};
    uint8_t is_aerial{0};
    uint8_t spawns_projectile{0};
    uint8_t projectile_spawn_frame{0};
    MoveBoostMode boost_mode{MoveBoostMode::None};
    uint8_t boost_frame{4};
    SpecialBehavior special_behavior{SpecialBehavior::Standard};
    Fixed32 boost_vel_x{};
    Fixed32 boost_vel_y{};
    Fixed32 proj_speed{};
    uint16_t proj_lifetime{0};
    std::array<HitboxDef, kMaxHitboxesPerMove> hitboxes{};
    uint8_t hitbox_count{0};
};

namespace detail {

[[nodiscard]] constexpr std::array<MoveDef, kMoveCount> make_move_defs() noexcept {
    using F = Fixed32;
    std::array<MoveDef, kMoveCount> defs{};

    auto& none = defs[static_cast<std::size_t>(MoveId::None)];
    none.id = MoveId::None;

    // 1. Jab (fast HandR combo poke + inner ElbowR coverage for point-blank)
    {
        auto& m = defs[static_cast<std::size_t>(MoveId::Jab)];
        m.id = MoveId::Jab;
        m.total_frames = 16;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(12, 100), F::zero(), F::zero()},
            F::from_ratio(34, 100), 3, 5,
            F::from_int(4), F::from_int(12), F::from_ratio(35, 100),
            degrees_to_bam(45), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Chest, Vec3{F::from_ratio(16, 100), F::zero(), F::zero()},
            F::from_ratio(36, 100), 3, 5,
            F::from_int(4), F::from_int(12), F::from_ratio(35, 100),
            degrees_to_bam(45), 1, 0, 0};
    }

    // 2. ForwardTilt (tip sweetspot + inner KneeR sourspot)
    {
        auto& m = defs[static_cast<std::size_t>(MoveId::ForwardTilt)];
        m.id = MoveId::ForwardTilt;
        m.total_frames = 24;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::FootR, Vec3{F::from_ratio(15, 100), F::zero(), F::zero()},
            F::from_ratio(38, 100), 6, 9,
            F::from_int(9), F::from_int(20), F::from_ratio(75, 100),
            degrees_to_bam(38), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::KneeR, Vec3{F::from_ratio(6, 100), F::zero(), F::zero()},
            F::from_ratio(40, 100), 6, 9,
            F::from_int(8), F::from_int(18), F::from_ratio(68, 100),
            degrees_to_bam(38), 1, 0, 0};
    }

    // 3. UpTilt (vertical launcher + inner Chest coverage)
    {
        auto& m = defs[static_cast<std::size_t>(MoveId::UpTilt)];
        m.id = MoveId::UpTilt;
        m.total_frames = 24;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(10, 100), F::from_ratio(10, 100), F::zero()},
            F::from_ratio(42, 100), 5, 10,
            F::from_int(8), F::from_int(25), F::from_ratio(80, 100),
            degrees_to_bam(84), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Chest, Vec3{F::from_ratio(12, 100), F::from_ratio(12, 100), F::zero()},
            F::from_ratio(40, 100), 5, 10,
            F::from_int(7), F::from_int(22), F::from_ratio(74, 100),
            degrees_to_bam(84), 1, 0, 0};
    }

    // 4. DownTilt (low sweep + inner KneeR coverage)
    {
        auto& m = defs[static_cast<std::size_t>(MoveId::DownTilt)];
        m.id = MoveId::DownTilt;
        m.total_frames = 22;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::FootR, Vec3{F::from_ratio(16, 100), F::zero(), F::zero()},
            F::from_ratio(36, 100), 5, 8,
            F::from_int(7), F::from_int(18), F::from_ratio(65, 100),
            degrees_to_bam(72), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::KneeR, Vec3{F::from_ratio(6, 100), F::zero(), F::zero()},
            F::from_ratio(38, 100), 5, 8,
            F::from_int(6), F::from_int(16), F::from_ratio(60, 100),
            degrees_to_bam(72), 1, 0, 0};
    }

    // 5. ForwardStrong (primary horizontal KO + inner Chest/arm sourspot)
    {
        auto& m = defs[static_cast<std::size_t>(MoveId::ForwardStrong)];
        m.id = MoveId::ForwardStrong;
        m.total_frames = 38;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(20, 100), F::zero(), F::zero()},
            F::from_ratio(44, 100), 11, 15,
            F::from_int(16), F::from_int(32), F::from_ratio(108, 100),
            degrees_to_bam(36), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Chest, Vec3{F::from_ratio(18, 100), F::zero(), F::zero()},
            F::from_ratio(42, 100), 11, 15,
            F::from_int(13), F::from_int(28), F::from_ratio(96, 100),
            degrees_to_bam(36), 1, 0, 0};
    }

    // 6. UpStrong (primary vertical KO + inner Chest scoop)
    {
        auto& m = defs[static_cast<std::size_t>(MoveId::UpStrong)];
        m.id = MoveId::UpStrong;
        m.total_frames = 38;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::Head, Vec3{F::from_ratio(10, 100), F::from_ratio(18, 100), F::zero()},
            F::from_ratio(46, 100), 9, 13,
            F::from_int(15), F::from_int(30), F::from_ratio(110, 100),
            degrees_to_bam(86), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Chest, Vec3{F::from_ratio(8, 100), F::from_ratio(10, 100), F::zero()},
            F::from_ratio(44, 100), 9, 13,
            F::from_int(13), F::from_int(26), F::from_ratio(100, 100),
            degrees_to_bam(86), 1, 0, 0};
    }

    // 7. DownStrong (front & back sweep)
    {
        auto& m = defs[static_cast<std::size_t>(MoveId::DownStrong)];
        m.id = MoveId::DownStrong;
        m.total_frames = 36;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::FootR, Vec3{F::from_ratio(15, 100), F::zero(), F::zero()},
            F::from_ratio(38, 100), 8, 13,
            F::from_int(14), F::from_int(28), F::from_ratio(100, 100),
            degrees_to_bam(32), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::FootL, Vec3{F::from_ratio(-15, 100), F::zero(), F::zero()},
            F::from_ratio(38, 100), 8, 13,
            F::from_int(14), F::from_int(28), F::from_ratio(100, 100),
            degrees_to_bam(148), 1, 0, 0};
    }

    // 8. NeutralAir (extended foot + inner body sex-kick coverage)
    {
        auto& m = defs[static_cast<std::size_t>(MoveId::NeutralAir)];
        m.id = MoveId::NeutralAir;
        m.total_frames = 30;
        m.landing_lag_frames = 10;
        m.is_aerial = 1;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::FootR, Vec3::zero(),
            F::from_ratio(40, 100), 4, 16,
            F::from_int(9), F::from_int(18), F::from_ratio(72, 100),
            degrees_to_bam(45), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Pelvis, Vec3{F::from_ratio(8, 100), F::zero(), F::zero()},
            F::from_ratio(42, 100), 4, 16,
            F::from_int(8), F::from_int(16), F::from_ratio(66, 100),
            degrees_to_bam(45), 1, 0, 0};
    }

    // 9. ForwardAir (fist sweetspot + inner ElbowR coverage)
    {
        auto& m = defs[static_cast<std::size_t>(MoveId::ForwardAir)];
        m.id = MoveId::ForwardAir;
        m.total_frames = 32;
        m.landing_lag_frames = 12;
        m.is_aerial = 1;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(16, 100), F::zero(), F::zero()},
            F::from_ratio(42, 100), 8, 12,
            F::from_int(12), F::from_int(24), F::from_ratio(95, 100),
            degrees_to_bam(38), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::ElbowR, Vec3{F::from_ratio(4, 100), F::zero(), F::zero()},
            F::from_ratio(40, 100), 8, 12,
            F::from_int(10), F::from_int(21), F::from_ratio(86, 100),
            degrees_to_bam(38), 1, 0, 0};
    }

    // 10. BackAir (launches behind attacker + inner KneeL coverage)
    {
        auto& m = defs[static_cast<std::size_t>(MoveId::BackAir)];
        m.id = MoveId::BackAir;
        m.total_frames = 30;
        m.landing_lag_frames = 12;
        m.is_aerial = 1;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::FootL, Vec3::zero(),
            F::from_ratio(42, 100), 6, 11,
            F::from_int(13), F::from_int(26), F::from_ratio(98, 100),
            degrees_to_bam(142), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::KneeL, Vec3::zero(),
            F::from_ratio(38, 100), 6, 11,
            F::from_int(11), F::from_int(23), F::from_ratio(90, 100),
            degrees_to_bam(142), 1, 0, 0};
    }

    // 11. UpAir (overhead kick + inner KneeR coverage)
    {
        auto& m = defs[static_cast<std::size_t>(MoveId::UpAir)];
        m.id = MoveId::UpAir;
        m.total_frames = 28;
        m.landing_lag_frames = 10;
        m.is_aerial = 1;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::FootR, Vec3{F::zero(), F::from_ratio(12, 100), F::zero()},
            F::from_ratio(42, 100), 5, 10,
            F::from_int(10), F::from_int(22), F::from_ratio(85, 100),
            degrees_to_bam(82), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::KneeR, Vec3{F::zero(), F::from_ratio(6, 100), F::zero()},
            F::from_ratio(40, 100), 5, 10,
            F::from_int(9), F::from_int(20), F::from_ratio(80, 100),
            degrees_to_bam(82), 1, 0, 0};
    }

    // 12. DownAir (meteor spike downward + inner KneeR coverage)
    {
        auto& m = defs[static_cast<std::size_t>(MoveId::DownAir)];
        m.id = MoveId::DownAir;
        m.total_frames = 34;
        m.landing_lag_frames = 14;
        m.is_aerial = 1;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::FootR, Vec3{F::zero(), F::from_ratio(-10, 100), F::zero()},
            F::from_ratio(42, 100), 9, 14,
            F::from_int(12), F::from_int(22), F::from_ratio(92, 100),
            degrees_to_bam(275), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::KneeR, Vec3{F::zero(), F::from_ratio(-5, 100), F::zero()},
            F::from_ratio(40, 100), 9, 14,
            F::from_int(10), F::from_int(20), F::from_ratio(84, 100),
            degrees_to_bam(275), 1, 0, 0};
    }

    // 13. NeutralSpecial (spawns deterministic projectile on frame 12)
    {
        auto& m = defs[static_cast<std::size_t>(MoveId::NeutralSpecial)];
        m.id = MoveId::NeutralSpecial;
        m.total_frames = 32;
        m.spawns_projectile = 1;
        m.projectile_spawn_frame = 12;
        m.proj_speed = F::from_ratio(42, 100);
        m.proj_lifetime = 90;
    }

    // 14. UpSpecial (rising recovery burst -> helpless fall)
    {
        auto& m = defs[static_cast<std::size_t>(MoveId::UpSpecial)];
        m.id = MoveId::UpSpecial;
        m.total_frames = 34;
        m.boost_mode = MoveBoostMode::UpSpecialHelpless;
        m.boost_frame = 4;
        m.boost_vel_x = F::from_ratio(16, 100);
        m.boost_vel_y = F::from_ratio(72, 100);
        m.hitbox_count = 1;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3::zero(),
            F::from_ratio(40, 100), 5, 18,
            F::from_int(10), F::from_int(26), F::from_ratio(82, 100),
            degrees_to_bam(78), 0, 0, 0};
    }

    // 15. DownSpecial (fast radial burst around Chest)
    {
        auto& m = defs[static_cast<std::size_t>(MoveId::DownSpecial)];
        m.id = MoveId::DownSpecial;
        m.total_frames = 28;
        m.hitbox_count = 1;
        m.hitboxes[0] = HitboxDef{
            BoneId::Chest, Vec3::zero(),
            F::from_ratio(65, 100), 4, 10,
            F::from_int(8), F::from_int(24), F::from_ratio(68, 100),
            degrees_to_bam(65), 0, 0, 0};
    }

    // 16. LedgeAttack (extended fist + inner Chest coverage)
    {
        auto& m = defs[static_cast<std::size_t>(MoveId::LedgeAttack)];
        m.id = MoveId::LedgeAttack;
        m.total_frames = 26;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(16, 100), F::zero(), F::zero()},
            F::from_ratio(42, 100), 8, 12,
            F::from_int(8), F::from_int(20), F::from_ratio(65, 100),
            degrees_to_bam(40), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Chest, Vec3{F::from_ratio(14, 100), F::zero(), F::zero()},
            F::from_ratio(40, 100), 8, 12,
            F::from_int(7), F::from_int(18), F::from_ratio(60, 100),
            degrees_to_bam(40), 1, 0, 0};
    }

    // 17. Grab (beats shield; outer HandR + inner Chest point-blank grabbox)
    {
        auto& m = defs[static_cast<std::size_t>(MoveId::Grab)];
        m.id = MoveId::Grab;
        m.total_frames = 24;
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(14, 100), F::zero(), F::zero()},
            F::from_ratio(48, 100), 6, 8,
            F::zero(), F::zero(), F::zero(),
            0u, 0, 1, 1};
        m.hitboxes[1] = HitboxDef{
            BoneId::Chest, Vec3{F::from_ratio(16, 100), F::zero(), F::zero()},
            F::from_ratio(44, 100), 6, 8,
            F::zero(), F::zero(), F::zero(),
            0u, 1, 1, 1};
    }

    // 18. ForwardThrow (release frame 8)
    {
        auto& m = defs[static_cast<std::size_t>(MoveId::ForwardThrow)];
        m.id = MoveId::ForwardThrow;
        m.total_frames = 20;
        m.hitbox_count = 1;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3::zero(),
            F::from_ratio(50, 100), 8, 8,
            F::from_int(10), F::from_int(32), F::from_ratio(85, 100),
            degrees_to_bam(42), 0, 0, 1};
    }

    // 19. BackThrow (release frame 9)
    {
        auto& m = defs[static_cast<std::size_t>(MoveId::BackThrow)];
        m.id = MoveId::BackThrow;
        m.total_frames = 22;
        m.hitbox_count = 1;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandL, Vec3::zero(),
            F::from_ratio(50, 100), 9, 9,
            F::from_int(11), F::from_int(34), F::from_ratio(90, 100),
            degrees_to_bam(138), 0, 0, 1};
    }

    // 20. NeutralSpecialProjectile (hit properties for spawned ProjectileState)
    {
        auto& m = defs[static_cast<std::size_t>(MoveId::NeutralSpecialProjectile)];
        m.id = MoveId::NeutralSpecialProjectile;
        m.total_frames = 90;
        m.hitbox_count = 1;
        m.hitboxes[0] = HitboxDef{
            BoneId::Root, Vec3::zero(),
            F::from_ratio(28, 100), 0, 90,
            F::from_int(6), F::from_int(14), F::from_ratio(45, 100),
            degrees_to_bam(45), 0, 0, 0};
    }

    // 21. DashAttack (sliding kick/shoulder burst out of Run + inner Chest body box)
    {
        auto& m = defs[static_cast<std::size_t>(MoveId::DashAttack)];
        m.id = MoveId::DashAttack;
        m.total_frames = 28;
        m.boost_mode = MoveBoostMode::LungeNoHelpless;
        m.boost_frame = 3;
        m.boost_vel_x = F::from_ratio(36, 100);
        m.boost_vel_y = F::zero();
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::FootR, Vec3{F::from_ratio(14, 100), F::zero(), F::zero()},
            F::from_ratio(40, 100), 5, 13,
            F::from_int(9), F::from_int(22), F::from_ratio(72, 100),
            degrees_to_bam(50), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Chest, Vec3{F::from_ratio(10, 100), F::zero(), F::zero()},
            F::from_ratio(42, 100), 5, 13,
            F::from_int(8), F::from_int(20), F::from_ratio(68, 100),
            degrees_to_bam(50), 1, 0, 0};
    }

    // 22. SideSpecial (Vanguard Energy Sweep + inner Chest coverage)
    {
        auto& m = defs[static_cast<std::size_t>(MoveId::SideSpecial)];
        m.id = MoveId::SideSpecial;
        m.total_frames = 28;
        m.boost_mode = MoveBoostMode::LungeNoHelpless;
        m.boost_frame = 5;
        m.boost_vel_x = F::from_ratio(22, 100);
        m.boost_vel_y = F::zero();
        m.hitbox_count = 2;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::from_ratio(22, 100), F::zero(), F::zero()},
            F::from_ratio(48, 100), 7, 13,
            F::from_int(8), F::from_int(20), F::from_ratio(58, 100),
            degrees_to_bam(60), 0, 0, 0};
        m.hitboxes[1] = HitboxDef{
            BoneId::Chest, Vec3{F::from_ratio(14, 100), F::zero(), F::zero()},
            F::from_ratio(44, 100), 7, 13,
            F::from_int(8), F::from_int(20), F::from_ratio(58, 100),
            degrees_to_bam(60), 1, 0, 0};
    }

    // 23. UpThrow (vertical launcher)
    {
        auto& m = defs[static_cast<std::size_t>(MoveId::UpThrow)];
        m.id = MoveId::UpThrow;
        m.total_frames = 22;
        m.hitbox_count = 1;
        m.hitboxes[0] = HitboxDef{
            BoneId::HandR, Vec3{F::zero(), F::from_ratio(25, 100), F::zero()},
            F::from_ratio(50, 100), 8, 8,
            F::from_int(9), F::from_int(28), F::from_ratio(78, 100),
            degrees_to_bam(88), 0, 0, 1};
    }

    // 24. DownThrow (pop-up combo starter)
    {
        auto& m = defs[static_cast<std::size_t>(MoveId::DownThrow)];
        m.id = MoveId::DownThrow;
        m.total_frames = 24;
        m.hitbox_count = 1;
        m.hitboxes[0] = HitboxDef{
            BoneId::Pelvis, Vec3{F::from_ratio(18, 100), F::zero(), F::zero()},
            F::from_ratio(50, 100), 10, 10,
            F::from_int(8), F::from_int(24), F::from_ratio(52, 100),
            degrees_to_bam(76), 0, 0, 1};
    }

    return defs;
}

inline constexpr std::array<MoveDef, kMoveCount> kMoveDefs = make_move_defs();

}  // namespace detail

[[nodiscard]] constexpr const MoveDef& get_move_def(MoveId id) noexcept {
    const std::size_t idx = static_cast<std::size_t>(id);
    if (idx < kMoveCount) {
        return detail::kMoveDefs[idx];
    }
    return detail::kMoveDefs[static_cast<std::size_t>(MoveId::None)];
}

}  // namespace edgecase::sim

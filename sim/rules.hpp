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

// World-scaled 1:5 knockback velocity & linear decay (0.006 / 0.0102)
// so decay frames (0.588 * KB) align cleanly against hitstun (0.533 * KB).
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
inline constexpr Fixed32 kStrongStickThreshold = Fixed32::from_ratio(75, 100);
inline constexpr uint8_t kStrongTapWindow = 5u;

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
    Fixed32 strong_stick_threshold{kStrongStickThreshold};
    uint8_t strong_tap_window{kStrongTapWindow};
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

static_assert(sizeof(SimRules) <= 64u * 1024u);

[[nodiscard]] constexpr CharacterId effective_move_character(
    const FighterState& f,
    MoveId mid,
    const SimRules& /*rules*/) noexcept {
    if (mid == MoveId::NeutralSpecial &&
        (f.special_flags & kSpecialFlagUsingCopy) != 0u &&
        f.copied_character >= 0 &&
        static_cast<std::size_t>(f.copied_character) < kCharacterCount) {
        return static_cast<CharacterId>(f.copied_character);
    }
    return f.character_id;
}

// Strictly restricted to CharacterId::Fluxo so Custom1..Custom6 remain single-form custom slots.
[[nodiscard]] constexpr const CharacterDef& effective_character_def(
    const FighterState& f,
    const SimRules& rules) noexcept {
    if (f.character_id == CharacterId::Fluxo) {
        const uint8_t form = fluxo_form(f);
        if (form > 0u) {
            return detail::kFluxoAltDefs[form - 1u];
        }
        return rules.character(CharacterId::Fluxo);
    }
    return rules.character(f.character_id);
}

[[nodiscard]] constexpr const MoveDef& effective_move_def(
    const FighterState& f,
    MoveId mid,
    const SimRules& rules) noexcept {
    if (mid == MoveId::NeutralSpecial && (f.special_flags & kSpecialFlagUsingCopy) != 0u) {
        if (f.copied_character == static_cast<int8_t>(CharacterId::Fluxo)) {
            const uint8_t form = fluxo_form(f);
            const CharacterDef& src =
                (form > 0u) ? detail::kFluxoAltDefs[form - 1u] : rules.character(CharacterId::Fluxo);
            const std::size_t idx = static_cast<std::size_t>(mid);
            return (idx < kMoveCount) ? src.moves[idx] : src.moves[static_cast<std::size_t>(MoveId::None)];
        }
        return rules.move(effective_move_character(f, mid, rules), mid);
    }
    const CharacterDef& ch = effective_character_def(f, rules);
    const std::size_t idx = static_cast<std::size_t>(mid);
    return (idx < kMoveCount) ? ch.moves[idx] : ch.moves[static_cast<std::size_t>(MoveId::None)];
}

[[nodiscard]] constexpr HitboxDef scale_charge_punch_hitbox(
    const HitboxDef& hb,
    uint8_t release_charge) noexcept {
    if (release_charge == 0u) {
        return hb;
    }
    const uint8_t clamped_chg = release_charge > 100u ? 100u : release_charge;
    const Fixed32 c = Fixed32::from_ratio(clamped_chg, 100);
    HitboxDef out = hb;
    out.damage = clamp(hb.damage + (hb.damage * c), Fixed32::zero(), Fixed32::from_int(99));
    out.kb_base = clamp(
        hb.kb_base + ((hb.kb_base * c * Fixed32::from_int(3)) / Fixed32::from_int(4)),
        Fixed32::zero(), Fixed32::from_int(250));
    out.kb_scaling = clamp(
        hb.kb_scaling + ((hb.kb_scaling * c * Fixed32::from_int(55)) / Fixed32::from_int(100)),
        Fixed32::zero(), Fixed32::from_int(5));
    out.radius = clamp(
        hb.radius + (Fixed32::from_ratio(16, 100) * c),
        Fixed32::from_ratio(5, 100), Fixed32::from_ratio(25, 10));
    return out;
}

[[nodiscard]] constexpr Fixed32 scale_fixed_pct(Fixed32 v, int32_t pct) noexcept {
    return Fixed32::from_raw(
        detail::clamp_to_i32((static_cast<int64_t>(v.raw) * static_cast<int64_t>(pct)) / 100));
}

constexpr void add_overdrive(FighterState& f, uint16_t delta) noexcept {
    const uint32_t sum = static_cast<uint32_t>(f.overdrive_meter) + static_cast<uint32_t>(delta);
    f.overdrive_meter = (sum >= 1000u) ? static_cast<uint16_t>(1000u) : static_cast<uint16_t>(sum);
}

[[nodiscard]] constexpr bool is_absorbable_energy_projectile(const ProjectileState& p) noexcept {
    if (p.active == 0u || proj_is_spit_star(p) || proj_is_seismic(p)) {
        return false;
    }
    if (p.move_id == kProjMoveIdPocketShot) {
        const uint8_t cls = proj_pocket_class(p);
        return cls == 0u || cls == 1u || cls == 3u || cls == 4u;
    }
    if (is_civic_proj_sentinel(p.move_id)) {
        return false;
    }
    if (p.move_id == kProjMoveIdBioDisc) {
        return false;
    }
    if (p.move_id == static_cast<uint16_t>(MoveId::NeutralSpecialProjectile) ||
        p.move_id == kProjMoveIdArcBolt ||
        p.move_id == kProjMoveIdChargedBlast ||
        p.move_id == kProjMoveIdChargedBlastMid ||
        p.move_id == kProjMoveIdPsiFlash ||
        p.move_id == kProjMoveIdPsiFire ||
        p.move_id == kProjMoveIdPsiThunder ||
        p.move_id == kProjMoveIdHydroStream ||
        p.move_id == kProjMoveIdSolarBurst ||
        p.move_id == kProjMoveIdPyroFlame) {
        return true;
    }
    if (p.move_id == kProjMoveIdUltimate) {
        const CharacterId src = proj_source_char(p);
        return src != CharacterId::Titan && src != CharacterId::Quake;
    }
    return false;
}

[[nodiscard]] constexpr HitboxDef resolve_psi_flash_burst_hitbox(uint8_t release_charge) noexcept {
    using F = Fixed32;
    const int32_t chg = (release_charge < 10u) ? 10 : ((release_charge > 75u) ? 75 : static_cast<int32_t>(release_charge));
    const int32_t delta = chg - 10;  // 0..65
    return HitboxDef{
        BoneId::Root, Vec3::zero(),
        F::from_ratio(185 * 65 + 60 * delta, 6500), 1u, 6u,
        F::from_ratio(12 * 65 + 14 * delta, 65),
        F::from_ratio(34 * 65 + 10 * delta, 65),
        F::from_ratio(96 * 65 + 16 * delta, 6500),
        degrees_to_bam(58), 0u, 0u, 0u};
}

[[nodiscard]] constexpr bool resolve_projectile_hitbox(
    const ProjectileState& proj,
    const SimRules& rules,
    HitboxDef& out_hb) noexcept {
    if (proj.active == 0u) {
        return false;
    }
    if (proj_is_spit_star(proj)) {
        out_hb = HitboxDef{
            BoneId::Root, Vec3::zero(),
            Fixed32::from_ratio(44, 100), 1, 60,
            Fixed32::from_int(10), Fixed32::from_int(24), Fixed32::from_ratio(65, 100),
            degrees_to_bam(36), 0, 0, 0};
    } else if (proj_is_arc_bolt(proj)) {
        // ArcBlaster plasma bolt sentinel: must resolve before rules.move lookup!
        out_hb = HitboxDef{
            BoneId::Root, Vec3::zero(),
            Fixed32::from_ratio(24, 100), 1, 42,
            Fixed32::from_int(6), Fixed32::from_int(12), Fixed32::from_ratio(25, 100),
            degrees_to_bam(32), 0, 0, 0};
    } else if (proj.move_id == kProjMoveIdPsiFlash) {
        out_hb = HitboxDef{
            BoneId::Root, Vec3::zero(),
            Fixed32::from_ratio(48, 100), 1, 75,
            Fixed32::from_int(12), Fixed32::from_int(34), Fixed32::from_ratio(96, 100),
            degrees_to_bam(58), 0, 0, 0};
    } else if (proj.move_id == kProjMoveIdPsiFire) {
        out_hb = HitboxDef{
            BoneId::Root, Vec3::zero(),
            Fixed32::from_ratio(34, 100), 1, 50,
            Fixed32::from_int(2), Fixed32::from_int(10), Fixed32::from_ratio(10, 100),
            degrees_to_bam(88), 0, 0, 0};
    } else if (proj.move_id == kProjMoveIdPsiFirePillar) {
        const bool final_tick = (proj.lifetime_frames <= 7u);
        out_hb = HitboxDef{
            BoneId::Root, Vec3{Fixed32::zero(), Fixed32::from_ratio(70, 100), Fixed32::zero()},
            Fixed32::from_ratio(78, 100), 1, 28,
            Fixed32::from_int(final_tick ? 5 : 2),
            Fixed32::from_int(final_tick ? 28 : 10),
            Fixed32::from_ratio(final_tick ? 68 : 10, 100),
            degrees_to_bam(final_tick ? 72 : 88), 0, 0, 0};
    } else if (proj.move_id == kProjMoveIdPsiThunder) {
        out_hb = HitboxDef{
            BoneId::Root, Vec3::zero(),
            Fixed32::from_ratio(40, 100), 1, 70,
            Fixed32::from_int(10), Fixed32::from_int(24), Fixed32::from_ratio(68, 100),
            degrees_to_bam(65), 0, 0, 0};
    } else if (proj.move_id == kProjMoveIdSlingshot) {
        if ((proj.flags & kProjFlagSlingshotBack) != 0u) {
            out_hb = HitboxDef{
                BoneId::Root, Vec3::zero(),
                Fixed32::from_ratio(28, 100), 1, 28,
                Fixed32::from_int(8), Fixed32::from_int(24), Fixed32::from_ratio(92, 100),
                degrees_to_bam(38), 0, 0, 0};
        } else {
            const bool early = (proj.lifetime_frames >= 20u);
            out_hb = HitboxDef{
                BoneId::Root, Vec3::zero(),
                Fixed32::from_ratio(26, 100), 1, 28,
                Fixed32::from_int(early ? 7 : 5),
                Fixed32::from_int(early ? 16 : 12),
                Fixed32::from_ratio(early ? 55 : 45, 100),
                degrees_to_bam(40), 0, 0, 0};
        }
    } else if (proj.move_id == kProjMoveIdBowlingCore) {
        const uint8_t tier = proj_bowling_charge_tier(proj);
        out_hb = HitboxDef{
            BoneId::Root, Vec3::zero(),
            Fixed32::from_ratio(42, 100), 1, 65,
            Fixed32::from_int(17 + static_cast<int32_t>(tier)),
            Fixed32::from_int(34 + static_cast<int32_t>(tier)),
            Fixed32::from_ratio(115 + static_cast<int32_t>(tier) * 2, 100),
            degrees_to_bam(42), 0, 0, 0};
    } else if (proj.move_id == kProjMoveIdDroneRocket) {
        const bool ridden = proj_rocket_is_ridden(proj);
        out_hb = HitboxDef{
            BoneId::Root, Vec3::zero(),
            Fixed32::from_ratio(46, 100), 1, 110,
            Fixed32::from_int(ridden ? 14 : 10),
            Fixed32::from_int(ridden ? 32 : 24),
            Fixed32::from_ratio(ridden ? 95 : 80, 100),
            degrees_to_bam(ridden ? 45 : 48), 0, 0, 0};
    } else if (proj.move_id == kProjMoveIdHoloTreeSeed) {
        return false;
    } else if (proj.move_id == kProjMoveIdHoloTree) {
        if (proj.lifetime_frames < 717u || proj.lifetime_frames > 719u) {
            return false;
        }
        out_hb = HitboxDef{
            BoneId::Root, Vec3{Fixed32::zero(), Fixed32::from_ratio(145, 100), Fixed32::zero()},
            Fixed32::from_ratio(125, 100), 1, 720,
            Fixed32::from_int(15), Fixed32::from_int(34), Fixed32::from_ratio(105, 100),
            degrees_to_bam(86), 0, 0, 0};
    } else if (proj.move_id == kProjMoveIdHoloTreeFall) {
        if (proj.lifetime_frames < 7u || proj.lifetime_frames > 18u) {
            return false;
        }
        const int32_t step = 18 - static_cast<int32_t>(proj.lifetime_frames);  // 0..11
        const Fixed32 sweep_x = Fixed32::from_ratio(80 * 11 + 260 * step, 1100);
        out_hb = HitboxDef{
            BoneId::Root, Vec3{sweep_x, Fixed32::from_ratio(85, 100), Fixed32::zero()},
            Fixed32::from_ratio(90, 100), 1, 22,
            Fixed32::from_int(24), Fixed32::from_int(54), Fixed32::from_ratio(124, 100),
            degrees_to_bam(38), 0, 0, 0};
    } else if (proj.move_id == kProjMoveIdPocketShot) {
        const uint8_t cls = proj_pocket_class(proj);
        HitboxDef base_hb{};
        switch (cls) {
            case 1u: {
                const MoveDef& bm = rules.move(CharacterId::Base, MoveId::NeutralSpecialProjectile);
                base_hb = (bm.hitbox_count > 0u) ? bm.hitboxes[0]
                                                 : HitboxDef{BoneId::Root, Vec3::zero(),
                                                             Fixed32::from_ratio(28, 100), 1, 90,
                                                             Fixed32::from_int(6), Fixed32::from_int(14),
                                                             Fixed32::from_ratio(45, 100),
                                                             degrees_to_bam(45), 0, 0, 0};
                base_hb.radius = scale_fixed_pct(base_hb.radius, 220);
                base_hb.damage = scale_fixed_pct(base_hb.damage, 220);
                base_hb.kb_base = scale_fixed_pct(base_hb.kb_base, 220);
                base_hb.kb_scaling = scale_fixed_pct(base_hb.kb_scaling, 220);
                break;
            }
            case 2u:
                base_hb = HitboxDef{
                    BoneId::Root, Vec3::zero(),
                    Fixed32::from_ratio(44, 100), 1, 85,
                    Fixed32::from_int(14), Fixed32::from_int(28), Fixed32::from_ratio(94, 100),
                    degrees_to_bam(54), 0, 0, 0};
                break;
            case 3u:
                base_hb = HitboxDef{
                    BoneId::Root, Vec3::zero(),
                    Fixed32::from_ratio(24, 100), 1, 42,
                    Fixed32::from_int(6), Fixed32::from_int(12), Fixed32::from_ratio(25, 100),
                    degrees_to_bam(32), 0, 0, 0};
                break;
            case 4u:
                base_hb = HitboxDef{
                    BoneId::Root, Vec3::zero(),
                    Fixed32::from_ratio(42, 100), 1, 60,
                    Fixed32::from_int(10), Fixed32::from_int(28), Fixed32::from_ratio(85, 100),
                    degrees_to_bam(58), 0, 0, 0};
                break;
            case 5u:
                base_hb = HitboxDef{
                    BoneId::Root, Vec3::zero(),
                    Fixed32::from_ratio(46, 100), 1, 110,
                    Fixed32::from_int(10), Fixed32::from_int(24), Fixed32::from_ratio(80, 100),
                    degrees_to_bam(48), 0, 0, 0};
                break;
            case 6u:
                base_hb = HitboxDef{
                    BoneId::Root, Vec3::zero(),
                    Fixed32::from_ratio(42, 100), 1, 65,
                    Fixed32::from_int(17), Fixed32::from_int(34), Fixed32::from_ratio(115, 100),
                    degrees_to_bam(42), 0, 0, 0};
                break;
            case 7u:
                base_hb = HitboxDef{
                    BoneId::Root, Vec3::zero(),
                    Fixed32::from_ratio(44, 100), 1, 60,
                    Fixed32::from_int(10), Fixed32::from_int(24), Fixed32::from_ratio(65, 100),
                    degrees_to_bam(36), 0, 0, 0};
                break;
            case 0u:
            default: {
                const MoveDef& bm = rules.move(CharacterId::Base, MoveId::NeutralSpecialProjectile);
                base_hb = (bm.hitbox_count > 0u) ? bm.hitboxes[0]
                                                 : HitboxDef{BoneId::Root, Vec3::zero(),
                                                             Fixed32::from_ratio(28, 100), 1, 90,
                                                             Fixed32::from_int(6), Fixed32::from_int(14),
                                                             Fixed32::from_ratio(45, 100),
                                                             degrees_to_bam(45), 0, 0, 0};
                break;
            }
        }
        out_hb = base_hb;
        out_hb.damage = clamp(scale_fixed_pct(base_hb.damage, 150), Fixed32::zero(), Fixed32::from_int(99));
        out_hb.kb_base = clamp(scale_fixed_pct(base_hb.kb_base, 135), Fixed32::zero(), Fixed32::from_int(250));
    } else if (proj.move_id == kProjMoveIdHydroStream) {
        if (proj_hydro_is_charged(proj)) {
            out_hb = HitboxDef{
                BoneId::Root, Vec3::zero(),
                Fixed32::from_ratio(44, 100), 1, 40,
                Fixed32::from_int(10), Fixed32::from_int(42), Fixed32::from_ratio(85, 100),
                degrees_to_bam(24), 0, 0, 0};
        } else {
            out_hb = HitboxDef{
                BoneId::Root, Vec3::zero(),
                Fixed32::from_ratio(30, 100), 1, 32,
                Fixed32::from_int(6), Fixed32::from_int(16), Fixed32::from_ratio(48, 100),
                degrees_to_bam(36), 0, 0, 0};
        }
    } else if (proj.move_id == kProjMoveIdBioDisc) {
        out_hb = HitboxDef{
            BoneId::Root, Vec3::zero(),
            Fixed32::from_ratio(38, 100), 1, 55,
            Fixed32::from_int(9), Fixed32::from_int(22), Fixed32::from_ratio(65, 100),
            degrees_to_bam(48), 0, 0, 0};
    } else if (proj.move_id == kProjMoveIdSolarBurst) {
        out_hb = HitboxDef{
            BoneId::Root, Vec3::zero(),
            Fixed32::from_ratio(44, 100), 1, 54,
            Fixed32::from_int(12), Fixed32::from_int(30), Fixed32::from_ratio(92, 100),
            degrees_to_bam(84), 0, 0, 0};
    } else if (proj.move_id == kProjMoveIdPyroFlame) {
        out_hb = HitboxDef{
            BoneId::Root, Vec3::zero(),
            Fixed32::from_ratio(34, 100), 1, 18,
            Fixed32::from_int(3), Fixed32::from_int(10), Fixed32::from_ratio(25, 100),
            degrees_to_bam(42), 0, 0, 0};
    } else if (proj.move_id == kProjMoveIdUltimate) {
        switch (proj_source_char(proj)) {
            case CharacterId::Blitz:
                out_hb = HitboxDef{
                    BoneId::Root, Vec3::zero(),
                    Fixed32::from_ratio(72, 100), 1, 30,
                    Fixed32::from_int(14), Fixed32::from_int(34), Fixed32::from_ratio(96, 100),
                    degrees_to_bam(72), 0, 0, 0};
                break;
            case CharacterId::Zephyr:
                out_hb = HitboxDef{
                    BoneId::Root, Vec3::zero(),
                    Fixed32::from_ratio(115, 100), 1, 120,
                    Fixed32::from_int(32), Fixed32::from_int(52), Fixed32::from_ratio(122, 100),
                    degrees_to_bam(42), 0, 0, 0};
                break;
            case CharacterId::Titan:
                out_hb = HitboxDef{
                    BoneId::Root, Vec3::zero(),
                    Fixed32::from_ratio(92, 100), 1, 80,
                    Fixed32::from_int(34), Fixed32::from_int(50), Fixed32::from_ratio(118, 100),
                    degrees_to_bam(68), 0, 0, 0};
                break;
            case CharacterId::Quake:
                out_hb = HitboxDef{
                    BoneId::Root, Vec3::zero(),
                    Fixed32::from_ratio(95, 100), 1, 20,
                    Fixed32::from_int(28), Fixed32::from_int(46), Fixed32::from_ratio(110, 100),
                    degrees_to_bam(82), 0, 0, 0};
                break;
            case CharacterId::Esper:
                out_hb = HitboxDef{
                    BoneId::Root, Vec3::zero(),
                    Fixed32::from_ratio(68, 100), 1, 50,
                    Fixed32::from_int(15), Fixed32::from_int(30), Fixed32::from_ratio(88, 100),
                    degrees_to_bam(65), 0, 0, 0};
                break;
            default:
                out_hb = HitboxDef{
                    BoneId::Root, Vec3::zero(),
                    Fixed32::from_ratio(80, 100), 1, 60,
                    Fixed32::from_int(18), Fixed32::from_int(38), Fixed32::from_ratio(100, 100),
                    degrees_to_bam(55), 0, 0, 0};
                break;
        }
    } else if (proj_is_crescent(proj)) {
        out_hb = HitboxDef{
            BoneId::Root, Vec3::zero(),
            Fixed32::from_ratio(42, 100), 1, 60,
            Fixed32::from_int(9), Fixed32::from_int(24), Fixed32::from_ratio(68, 100),
            degrees_to_bam(48), 0, 0, 0};
    } else if (proj_is_charged_blast(proj)) {
        const CharacterId src = proj_source_char(proj);
        const MoveDef& pm = rules.move(src, MoveId::NeutralSpecialProjectile);
        if (pm.hitbox_count == 0u) {
            return false;
        }
        out_hb = pm.hitboxes[0];
        const int32_t scale_pct = (proj.move_id == kProjMoveIdChargedBlast) ? 220 : 150;
        out_hb.radius = scale_fixed_pct(out_hb.radius, scale_pct);
        out_hb.damage = scale_fixed_pct(out_hb.damage, scale_pct);
        out_hb.kb_base = scale_fixed_pct(out_hb.kb_base, scale_pct);
        out_hb.kb_scaling = scale_fixed_pct(out_hb.kb_scaling, scale_pct);
    } else if (proj_is_seismic(proj) &&
               rules.move(proj_source_char(proj), static_cast<MoveId>(proj.move_id)).special_behavior ==
                   SpecialBehavior::CitadelAnchor) {
        // CitadelAnchor dual short-range shockwaves resolve identically on Quake and any Custom/remapped slot.
        out_hb = HitboxDef{
            BoneId::Root, Vec3::zero(),
            Fixed32::from_ratio(42, 100), 1, 30,
            Fixed32::from_int(8), Fixed32::from_int(22), Fixed32::from_ratio(65, 100),
            degrees_to_bam(54), 0, 0, 0};
    } else {
        const MoveDef& pm = rules.move(proj_source_char(proj), static_cast<MoveId>(proj.move_id));
        if (pm.hitbox_count == 0u) {
            return false;
        }
        out_hb = pm.hitboxes[0];
    }
    if (proj_is_reflected(proj)) {
        out_hb.damage = clamp(
            (out_hb.damage * Fixed32::from_int(5)) / Fixed32::from_int(4),
            Fixed32::zero(), Fixed32::from_int(99));
        out_hb.kb_base = clamp(
            (out_hb.kb_base * Fixed32::from_int(6)) / Fixed32::from_int(5),
            Fixed32::zero(), Fixed32::from_int(250));
    }
    return true;
}

constexpr void apply_special_behavior_preset(MoveDef& m, SpecialBehavior sb) noexcept {
    using F = Fixed32;
    m.special_behavior = sb;
    switch (sb) {
        case SpecialBehavior::MultiHitRise:
            m.total_frames = 36u;
            m.landing_lag_frames = 0u;
            m.is_aerial = 0u;
            m.spawns_projectile = 0u;
            m.boost_mode = MoveBoostMode::UpSpecialHelpless;
            m.boost_frame = 4u;
            m.boost_vel_x = F::from_ratio(18, 100);
            m.boost_vel_y = F::from_ratio(74, 100);
            break;
        case SpecialBehavior::CounterRiposte:
            m.total_frames = 42u;
            m.landing_lag_frames = 0u;
            m.is_aerial = 0u;
            m.spawns_projectile = 0u;
            m.boost_mode = MoveBoostMode::None;
            m.boost_vel_x = F::zero();
            m.boost_vel_y = F::zero();
            break;
        case SpecialBehavior::CommandGrabRise:
            m.total_frames = 38u;
            m.landing_lag_frames = 0u;
            m.is_aerial = 0u;
            m.spawns_projectile = 0u;
            m.boost_mode = MoveBoostMode::UpSpecialHelpless;
            m.boost_frame = 4u;
            m.boost_vel_x = F::from_ratio(22, 100);
            m.boost_vel_y = F::from_ratio(80, 100);
            break;
        case SpecialBehavior::SplitDiveKick:
            m.total_frames = 34u;
            m.landing_lag_frames = 10u;
            m.is_aerial = 0u;
            m.spawns_projectile = 0u;
            m.boost_mode = MoveBoostMode::LungeNoHelpless;
            m.boost_frame = 5u;
            m.boost_vel_x = F::from_ratio(60, 100);
            m.boost_vel_y = F::zero();
            break;
        case SpecialBehavior::AimableDashRise:
            m.total_frames = 40u;
            m.landing_lag_frames = 0u;
            m.is_aerial = 0u;
            m.spawns_projectile = 0u;
            m.boost_mode = MoveBoostMode::UpSpecialHelpless;
            m.boost_frame = 19u;
            m.boost_vel_x = F::zero();
            m.boost_vel_y = F::from_ratio(66, 100);
            break;
        case SpecialBehavior::ArcPlungeWave:
            m.total_frames = 44u;
            m.landing_lag_frames = 0u;
            m.is_aerial = 0u;
            m.spawns_projectile = 0u;
            m.boost_mode = MoveBoostMode::UpSpecialHelpless;
            m.boost_frame = 4u;
            m.boost_vel_x = F::from_ratio(14, 100);
            m.boost_vel_y = F::from_ratio(72, 100);
            break;
        case SpecialBehavior::MonolithDrop:
            m.total_frames = 96u;
            m.landing_lag_frames = 0u;
            m.is_aerial = 0u;
            m.spawns_projectile = 0u;
            m.boost_mode = MoveBoostMode::None;
            m.boost_vel_x = F::zero();
            m.boost_vel_y = F::from_ratio(-78, 100);
            break;
        case SpecialBehavior::HelicopterSpin:
            m.total_frames = 44u;
            m.landing_lag_frames = 0u;
            m.is_aerial = 0u;
            m.spawns_projectile = 0u;
            m.boost_mode = MoveBoostMode::UpSpecialHelpless;
            m.boost_frame = 4u;
            m.boost_vel_x = F::from_ratio(28, 100);
            m.boost_vel_y = F::from_ratio(48, 100);
            break;
        case SpecialBehavior::DrumSlam:
            m.total_frames = 32u;
            m.landing_lag_frames = 12u;
            m.is_aerial = 0u;
            m.spawns_projectile = 0u;
            m.boost_mode = MoveBoostMode::None;
            m.boost_vel_x = F::zero();
            m.boost_vel_y = F::zero();
            break;
        case SpecialBehavior::ArmoredRise:
            m.total_frames = 40u;
            m.landing_lag_frames = 0u;
            m.is_aerial = 0u;
            m.spawns_projectile = 0u;
            m.boost_mode = MoveBoostMode::UpSpecialHelpless;
            m.boost_frame = 6u;
            m.boost_vel_x = F::from_ratio(11, 100);
            m.boost_vel_y = F::from_ratio(80, 100);
            break;
        case SpecialBehavior::CitadelAnchor:
            m.total_frames = 42u;
            m.landing_lag_frames = 0u;
            m.is_aerial = 0u;
            m.spawns_projectile = 0u;
            m.boost_mode = MoveBoostMode::None;
            m.boost_vel_x = F::zero();
            m.boost_vel_y = F::zero();
            break;
        case SpecialBehavior::PocketVault:
            m.total_frames = 28u;
            m.landing_lag_frames = 0u;
            m.is_aerial = 0u;
            m.spawns_projectile = 0u;
            m.boost_mode = MoveBoostMode::None;
            m.boost_vel_x = F::zero();
            m.boost_vel_y = F::zero();
            break;
        case SpecialBehavior::DroneRocket:
            m.total_frames = 32u;
            m.landing_lag_frames = 0u;
            m.is_aerial = 0u;
            m.spawns_projectile = 0u;
            m.boost_mode = MoveBoostMode::None;
            m.boost_vel_x = F::zero();
            m.boost_vel_y = F::zero();
            break;
        case SpecialBehavior::BalloonLift:
            m.total_frames = 145u;
            m.landing_lag_frames = 0u;
            m.is_aerial = 0u;
            m.spawns_projectile = 0u;
            m.boost_mode = MoveBoostMode::None;
            m.boost_vel_x = F::zero();
            m.boost_vel_y = F::zero();
            break;
        case SpecialBehavior::HoloTree:
            m.total_frames = 28u;
            m.landing_lag_frames = 0u;
            m.is_aerial = 0u;
            m.spawns_projectile = 0u;
            m.boost_mode = MoveBoostMode::None;
            m.boost_vel_x = F::zero();
            m.boost_vel_y = F::zero();
            break;
        case SpecialBehavior::PhaseShift:
            m.total_frames = 20u;
            m.landing_lag_frames = 0u;
            m.is_aerial = 0u;
            m.spawns_projectile = 0u;
            m.boost_mode = MoveBoostMode::None;
            m.boost_vel_x = F::zero();
            m.boost_vel_y = F::zero();
            break;
        case SpecialBehavior::HydroStream:
            m.total_frames = 28u;
            m.landing_lag_frames = 0u;
            m.is_aerial = 0u;
            m.spawns_projectile = 0u;
            m.boost_mode = MoveBoostMode::None;
            m.boost_vel_x = F::zero();
            m.boost_vel_y = F::zero();
            break;
        case SpecialBehavior::HydroSlide:
            m.total_frames = 26u;
            m.landing_lag_frames = 0u;
            m.is_aerial = 0u;
            m.spawns_projectile = 0u;
            m.boost_mode = MoveBoostMode::None;
            m.boost_vel_x = F::zero();
            m.boost_vel_y = F::zero();
            break;
        case SpecialBehavior::HydroSpiral:
            m.total_frames = 34u;
            m.landing_lag_frames = 0u;
            m.is_aerial = 0u;
            m.spawns_projectile = 0u;
            m.boost_mode = MoveBoostMode::None;
            m.boost_vel_x = F::zero();
            m.boost_vel_y = F::zero();
            break;
        case SpecialBehavior::SolarBurst:
            m.total_frames = 30u;
            m.landing_lag_frames = 0u;
            m.is_aerial = 0u;
            m.spawns_projectile = 0u;
            m.boost_mode = MoveBoostMode::None;
            m.boost_vel_x = F::zero();
            m.boost_vel_y = F::zero();
            break;
        case SpecialBehavior::BioDisc:
            m.total_frames = 28u;
            m.landing_lag_frames = 0u;
            m.is_aerial = 0u;
            m.spawns_projectile = 0u;
            m.boost_mode = MoveBoostMode::None;
            m.boost_vel_x = F::zero();
            m.boost_vel_y = F::zero();
            break;
        case SpecialBehavior::VineTether:
            m.total_frames = 32u;
            m.landing_lag_frames = 0u;
            m.is_aerial = 0u;
            m.spawns_projectile = 0u;
            m.boost_mode = MoveBoostMode::None;
            m.boost_vel_x = F::zero();
            m.boost_vel_y = F::zero();
            break;
        case SpecialBehavior::PyroFlame:
            m.total_frames = 66u;
            m.landing_lag_frames = 0u;
            m.is_aerial = 0u;
            m.spawns_projectile = 0u;
            m.boost_mode = MoveBoostMode::None;
            m.boost_vel_x = F::zero();
            m.boost_vel_y = F::zero();
            break;
        case SpecialBehavior::FlareBlitz:
            m.total_frames = 38u;
            m.landing_lag_frames = 0u;
            m.is_aerial = 0u;
            m.spawns_projectile = 0u;
            m.boost_mode = MoveBoostMode::None;
            m.boost_vel_x = F::zero();
            m.boost_vel_y = F::zero();
            break;
        case SpecialBehavior::PyroAscent:
            m.total_frames = 36u;
            m.landing_lag_frames = 0u;
            m.is_aerial = 0u;
            m.spawns_projectile = 0u;
            m.boost_mode = MoveBoostMode::None;
            m.boost_vel_x = F::zero();
            m.boost_vel_y = F::zero();
            break;
        default:
            break;
    }
}

[[nodiscard]] constexpr bool is_prism_blade_boosted_move(MoveId move_id) noexcept {
    switch (move_id) {
        case MoveId::Jab:
        case MoveId::DashAttack:
        case MoveId::ForwardTilt:
        case MoveId::UpTilt:
        case MoveId::DownTilt:
        case MoveId::ForwardStrong:
        case MoveId::UpStrong:
        case MoveId::DownStrong:
        case MoveId::NeutralAir:
        case MoveId::ForwardAir:
        case MoveId::BackAir:
        case MoveId::UpAir:
        case MoveId::DownAir:
        case MoveId::LedgeAttack:
            return true;
        default:
            return false;
    }
}

[[nodiscard]] constexpr uint8_t resolve_active_move_hitboxes(
    const FighterState& f,
    MoveId move_id,
    const SimRules& rules,
    std::array<HitboxDef, kMaxHitboxesPerMove>& out_hitboxes) noexcept {
    using F = Fixed32;
    out_hitboxes = {};
    if (move_id == MoveId::None) {
        return 0u;
    }
    const CharacterId eff_cid = effective_move_character(f, move_id, rules);
    const MoveDef& m = effective_move_def(f, move_id, rules);
    const uint16_t fr = f.state_frame;
    const uint8_t ph = f.special_phase;

    switch (m.special_behavior) {
        case SpecialBehavior::MultiHitRise:
            if (fr >= 3u && fr <= 6u) {
                out_hitboxes[0] = HitboxDef{
                    BoneId::HandR, Vec3{F::from_ratio(10, 100), F::from_ratio(10, 100), F::zero()},
                    F::from_ratio(52, 100), 3u, 6u,
                    F::from_int(4), F::from_int(115), F::from_ratio(6, 100),
                    degrees_to_bam(82), 0u, 0u, 0u};
                out_hitboxes[1] = HitboxDef{
                    BoneId::Chest, Vec3{F::from_ratio(10, 100), F::from_ratio(6, 100), F::zero()},
                    F::from_ratio(52, 100), 3u, 6u,
                    F::from_int(4), F::from_int(115), F::from_ratio(6, 100),
                    degrees_to_bam(82), 1u, 0u, 0u};
                return 2u;
            }
            if (fr >= 7u && fr <= 17u) {
                out_hitboxes[0] = HitboxDef{
                    BoneId::HandR, Vec3{F::from_ratio(12, 100), F::from_ratio(16, 100), F::zero()},
                    F::from_ratio(54, 100), 7u, 17u,
                    F::from_int(9), F::from_int(30), F::from_ratio(92, 100),
                    degrees_to_bam(76), 0u, 0u, 0u};
                out_hitboxes[1] = HitboxDef{
                    BoneId::Chest, Vec3{F::from_ratio(10, 100), F::from_ratio(8, 100), F::zero()},
                    F::from_ratio(54, 100), 7u, 17u,
                    F::from_int(9), F::from_int(30), F::from_ratio(92, 100),
                    degrees_to_bam(76), 1u, 0u, 0u};
                return 2u;
            }
            return 0u;

        case SpecialBehavior::CounterRiposte:
            if (ph == 1u && fr >= 3u && fr <= 8u) {
                const uint8_t dmg_i = (f.special_aux < 10u) ? 10u : (f.special_aux > 28u ? 28u : f.special_aux);
                out_hitboxes[0] = HitboxDef{
                    BoneId::Chest, Vec3{F::from_ratio(25, 100), F::zero(), F::zero()},
                    F::from_ratio(115, 100), 3u, 8u,
                    F::from_int(static_cast<int32_t>(dmg_i)), F::from_int(34), F::from_ratio(98, 100),
                    degrees_to_bam(40), 0u, 0u, 0u};
                return 1u;
            }
            return 0u;

        case SpecialBehavior::CommandGrabRise:
            if (ph == 0u && fr >= 4u && fr <= 18u) {
                out_hitboxes[0] = HitboxDef{
                    BoneId::HandR, Vec3::zero(),
                    F::from_ratio(56, 100), 4u, 18u,
                    F::from_int(15), F::from_int(38), F::from_ratio(104, 100),
                    degrees_to_bam(52), 0u, 1u, 1u};
                out_hitboxes[1] = HitboxDef{
                    BoneId::Chest, Vec3{F::from_ratio(15, 100), F::from_ratio(6, 100), F::zero()},
                    F::from_ratio(62, 100), 4u, 18u,
                    F::from_int(15), F::from_int(38), F::from_ratio(104, 100),
                    degrees_to_bam(52), 1u, 1u, 1u};
                return 2u;
            }
            return 0u;

        case SpecialBehavior::SplitDiveKick:
            if (ph == 0u && fr >= 6u && fr <= 18u) {
                out_hitboxes[0] = HitboxDef{
                    BoneId::FootR, Vec3{F::from_ratio(16, 100), F::zero(), F::zero()},
                    F::from_ratio(48, 100), 6u, 18u,
                    F::from_int(13), F::from_int(28), F::from_ratio(90, 100),
                    degrees_to_bam(36), 0u, 0u, 0u};
                out_hitboxes[1] = HitboxDef{
                    BoneId::KneeR, Vec3{F::from_ratio(8, 100), F::zero(), F::zero()},
                    F::from_ratio(44, 100), 6u, 18u,
                    F::from_int(11), F::from_int(25), F::from_ratio(84, 100),
                    degrees_to_bam(36), 1u, 0u, 0u};
                return 2u;
            }
            if (ph == 1u && fr >= 6u && fr <= 24u) {
                out_hitboxes[0] = HitboxDef{
                    BoneId::FootR, Vec3{F::from_ratio(12, 100), F::from_ratio(-8, 100), F::zero()},
                    F::from_ratio(48, 100), 6u, 24u,
                    F::from_int(14), F::from_int(28), F::from_ratio(96, 100),
                    degrees_to_bam(285), 0u, 0u, 0u};
                out_hitboxes[1] = HitboxDef{
                    BoneId::KneeR, Vec3{F::from_ratio(4, 100), F::zero(), F::zero()},
                    F::from_ratio(44, 100), 6u, 24u,
                    F::from_int(12), F::from_int(24), F::from_ratio(86, 100),
                    degrees_to_bam(48), 1u, 0u, 0u};
                return 2u;
            }
            if (ph == 2u && fr >= 1u && fr <= 3u) {
                out_hitboxes[0] = HitboxDef{
                    BoneId::FootR, Vec3{F::from_ratio(10, 100), F::zero(), F::zero()},
                    F::from_ratio(62, 100), 1u, 3u,
                    F::from_int(7), F::from_int(24), F::from_ratio(65, 100),
                    degrees_to_bam(62), 0u, 0u, 0u};
                return 1u;
            }
            return 0u;

        case SpecialBehavior::AimableDashRise:
            if (ph == 0u && fr >= 4u && fr <= 14u) {
                out_hitboxes[0] = HitboxDef{
                    BoneId::Chest, Vec3::zero(),
                    F::from_ratio(52, 100), 4u, 14u,
                    F::from_int(4), F::from_int(16), F::from_ratio(20, 100),
                    degrees_to_bam(78), 0u, 0u, 0u};
                return 1u;
            }
            if (ph == 1u && fr >= 19u && fr <= 32u) {
                out_hitboxes[0] = HitboxDef{
                    BoneId::Head, Vec3::zero(),
                    F::from_ratio(50, 100), 19u, 32u,
                    F::from_int(12), F::from_int(30), F::from_ratio(88, 100),
                    degrees_to_bam(56), 0u, 0u, 0u};
                out_hitboxes[1] = HitboxDef{
                    BoneId::Chest, Vec3::zero(),
                    F::from_ratio(48, 100), 19u, 32u,
                    F::from_int(11), F::from_int(28), F::from_ratio(82, 100),
                    degrees_to_bam(56), 1u, 0u, 0u};
                return 2u;
            }
            return 0u;

        case SpecialBehavior::ArcPlungeWave:
            if (ph == 0u && fr >= 5u && fr <= 14u) {
                out_hitboxes[0] = HitboxDef{
                    BoneId::HandR, Vec3{F::from_ratio(16, 100), F::from_ratio(12, 100), F::zero()},
                    F::from_ratio(48, 100), 5u, 14u,
                    F::from_int(6), F::from_int(24), F::from_ratio(25, 100),
                    degrees_to_bam(86), 0u, 0u, 0u};
                return 1u;
            }
            if (ph == 1u && fr >= 17u && fr <= 42u) {
                out_hitboxes[0] = HitboxDef{
                    BoneId::FootR, Vec3{F::from_ratio(12, 100), F::from_ratio(-10, 100), F::zero()},
                    F::from_ratio(50, 100), 17u, 42u,
                    F::from_int(8), F::from_int(26), F::from_ratio(72, 100),
                    degrees_to_bam(272), 0u, 0u, 0u};
                return 1u;
            }
            if (ph == 2u && fr >= 1u && fr <= 4u) {
                out_hitboxes[0] = HitboxDef{
                    BoneId::HandR, Vec3{F::from_ratio(18, 100), F::zero(), F::zero()},
                    F::from_ratio(56, 100), 1u, 4u,
                    F::from_int(7), F::from_int(24), F::from_ratio(70, 100),
                    degrees_to_bam(55), 0u, 0u, 0u};
                return 1u;
            }
            return 0u;

        case SpecialBehavior::MonolithDrop:
            if (ph == 1u && fr >= 1u && fr <= 42u) {
                out_hitboxes[0] = HitboxDef{
                    BoneId::Pelvis, Vec3::zero(),
                    F::from_ratio(66, 100), 1u, 42u,
                    F::from_int(18), F::from_int(36), F::from_ratio(106, 100),
                    degrees_to_bam(60), 0u, 0u, 0u};
                return 1u;
            }
            if (ph == 2u && fr >= 1u && fr <= 4u) {
                out_hitboxes[0] = HitboxDef{
                    BoneId::Pelvis, Vec3::zero(),
                    F::from_ratio(74, 100), 1u, 4u,
                    F::from_int(14), F::from_int(32), F::from_ratio(94, 100),
                    degrees_to_bam(65), 0u, 0u, 0u};
                return 1u;
            }
            return 0u;

        case SpecialBehavior::HelicopterSpin:
            if ((fr >= 5u && fr <= 10u) || (fr >= 12u && fr <= 17u)) {
                out_hitboxes[0] = HitboxDef{
                    BoneId::HandR, Vec3::zero(),
                    F::from_ratio(66, 100), 5u, 17u,
                    F::from_int(5), F::from_int(24), F::from_ratio(8, 100),
                    degrees_to_bam(72), 0u, 0u, 0u};
                out_hitboxes[1] = HitboxDef{
                    BoneId::HandL, Vec3::zero(),
                    F::from_ratio(66, 100), 5u, 17u,
                    F::from_int(5), F::from_int(24), F::from_ratio(8, 100),
                    degrees_to_bam(72), 1u, 0u, 0u};
                return 2u;
            }
            if (fr >= 19u && fr <= 27u) {
                out_hitboxes[0] = HitboxDef{
                    BoneId::HandR, Vec3::zero(),
                    F::from_ratio(64, 100), 19u, 27u,
                    F::from_int(8), F::from_int(32), F::from_ratio(92, 100),
                    degrees_to_bam(46), 0u, 0u, 0u};
                out_hitboxes[1] = HitboxDef{
                    BoneId::HandL, Vec3::zero(),
                    F::from_ratio(64, 100), 19u, 27u,
                    F::from_int(8), F::from_int(32), F::from_ratio(92, 100),
                    degrees_to_bam(134), 1u, 0u, 0u};
                return 2u;
            }
            return 0u;

        case SpecialBehavior::DrumSlam:
            if (ph == 0u && ((fr >= 8u && fr <= 11u) || (fr >= 17u && fr <= 20u))) {
                out_hitboxes[0] = HitboxDef{
                    BoneId::Pelvis, Vec3{F::zero(), F::from_ratio(-45, 100), F::zero()},
                    F::from_ratio(118, 100), 8u, 20u,
                    F::from_int(9), F::from_int(26), F::from_ratio(68, 100),
                    degrees_to_bam(84), 0u, 0u, 0u};
                return 1u;
            }
            if (ph == 1u && fr >= 9u && fr <= 15u) {
                out_hitboxes[0] = HitboxDef{
                    BoneId::HandR, Vec3{F::from_ratio(12, 100), F::from_ratio(-16, 100), F::zero()},
                    F::from_ratio(58, 100), 9u, 15u,
                    F::from_int(15), F::from_int(30), F::from_ratio(98, 100),
                    degrees_to_bam(270), 0u, 0u, 0u};
                out_hitboxes[1] = HitboxDef{
                    BoneId::Chest, Vec3{F::from_ratio(8, 100), F::from_ratio(-6, 100), F::zero()},
                    F::from_ratio(46, 100), 9u, 15u,
                    F::from_int(12), F::from_int(26), F::from_ratio(86, 100),
                    degrees_to_bam(58), 1u, 0u, 0u};
                return 2u;
            }
            return 0u;

        case SpecialBehavior::ArmoredRise:
            if (fr >= 6u && fr <= 11u) {
                out_hitboxes[0] = HitboxDef{
                    BoneId::Chest, Vec3{F::from_ratio(8, 100), F::from_ratio(8, 100), F::zero()},
                    F::from_ratio(56, 100), 6u, 11u,
                    F::from_int(6), F::from_int(22), F::from_ratio(22, 100),
                    degrees_to_bam(86), 0u, 0u, 0u};
                return 1u;
            }
            if (fr >= 12u && fr <= 21u) {
                out_hitboxes[0] = HitboxDef{
                    BoneId::HandR, Vec3{F::from_ratio(10, 100), F::from_ratio(18, 100), F::zero()},
                    F::from_ratio(60, 100), 12u, 21u,
                    F::from_int(11), F::from_int(32), F::from_ratio(96, 100),
                    degrees_to_bam(76), 0u, 0u, 0u};
                return 1u;
            }
            return 0u;

        case SpecialBehavior::CitadelAnchor:
            if (fr >= 14u && fr <= 20u) {
                out_hitboxes[0] = HitboxDef{
                    BoneId::Pelvis, Vec3{F::zero(), F::from_ratio(-35, 100), F::zero()},
                    F::from_ratio(128, 100), 14u, 20u,
                    F::from_int(13), F::from_int(30), F::from_ratio(86, 100),
                    degrees_to_bam(72), 0u, 0u, 0u};
                return 1u;
            }
            return 0u;

        case SpecialBehavior::PsiFlash:
        case SpecialBehavior::PsiBurn:
        case SpecialBehavior::PocketVault:
        case SpecialBehavior::DroneRocket:
        case SpecialBehavior::BalloonLift:
        case SpecialBehavior::PhaseShift:
        case SpecialBehavior::HydroStream:
        case SpecialBehavior::SolarBurst:
        case SpecialBehavior::BioDisc:
        case SpecialBehavior::PyroFlame:
            return 0u;

        case SpecialBehavior::HydroSlide:
            if (fr >= 6u && fr <= 20u) {
                out_hitboxes[0] = HitboxDef{
                    BoneId::FootR, Vec3{F::from_ratio(20, 100), F::zero(), F::zero()},
                    F::from_ratio(48, 100), 6u, 20u,
                    F::from_int(9), F::from_int(20), F::from_ratio(68, 100),
                    degrees_to_bam(68), 0u, 0u, 0u};
                out_hitboxes[1] = HitboxDef{
                    BoneId::Pelvis, Vec3{F::from_ratio(10, 100), F::from_ratio(8, 100), F::zero()},
                    F::from_ratio(44, 100), 6u, 20u,
                    F::from_int(9), F::from_int(20), F::from_ratio(68, 100),
                    degrees_to_bam(68), 1u, 0u, 0u};
                return 2u;
            }
            return 0u;

        case SpecialBehavior::HydroSpiral:
            if ((fr >= 5u && fr <= 8u) || (fr >= 10u && fr <= 13u) || (fr >= 15u && fr <= 18u)) {
                out_hitboxes[0] = HitboxDef{
                    BoneId::HandR, Vec3{F::from_ratio(10, 100), F::from_ratio(12, 100), F::zero()},
                    F::from_ratio(56, 100), 5u, 18u,
                    F::from_int(3), F::from_int(58), F::from_ratio(8, 100),
                    degrees_to_bam(86), 0u, 0u, 0u};
                out_hitboxes[1] = HitboxDef{
                    BoneId::Chest, Vec3::zero(),
                    F::from_ratio(52, 100), 5u, 18u,
                    F::from_int(3), F::from_int(58), F::from_ratio(8, 100),
                    degrees_to_bam(86), 1u, 0u, 0u};
                return 2u;
            }
            if (fr >= 20u && fr <= 26u) {
                out_hitboxes[0] = HitboxDef{
                    BoneId::HandR, Vec3{F::from_ratio(12, 100), F::from_ratio(16, 100), F::zero()},
                    F::from_ratio(60, 100), 20u, 26u,
                    F::from_int(6), F::from_int(30), F::from_ratio(88, 100),
                    degrees_to_bam(76), 0u, 0u, 0u};
                out_hitboxes[1] = HitboxDef{
                    BoneId::Head, Vec3::zero(),
                    F::from_ratio(54, 100), 20u, 26u,
                    F::from_int(6), F::from_int(30), F::from_ratio(88, 100),
                    degrees_to_bam(76), 1u, 0u, 0u};
                return 2u;
            }
            return 0u;

        case SpecialBehavior::VineTether:
            if (ph == 1u && fr >= 10u && fr <= 16u) {
                out_hitboxes[0] = HitboxDef{
                    BoneId::Root, Vec3{F::from_ratio(125, 100), F::from_ratio(185, 100), F::zero()},
                    F::from_ratio(60, 100), 10u, 16u,
                    F::from_int(13), F::from_int(30), F::from_ratio(94, 100),
                    degrees_to_bam(58), 0u, 0u, 0u};
                out_hitboxes[1] = HitboxDef{
                    BoneId::Root, Vec3{F::from_ratio(65, 100), F::from_ratio(135, 100), F::zero()},
                    F::from_ratio(48, 100), 10u, 16u,
                    F::from_int(10), F::from_int(24), F::from_ratio(80, 100),
                    degrees_to_bam(58), 1u, 0u, 0u};
                return 2u;
            }
            return 0u;

        case SpecialBehavior::FlareBlitz:
            if (ph == 1u && fr >= 12u && fr <= 34u) {
                out_hitboxes[0] = HitboxDef{
                    BoneId::Chest, Vec3{F::from_ratio(24, 100), F::zero(), F::zero()},
                    F::from_ratio(64, 100), 12u, 34u,
                    F::from_int(22), F::from_int(44), F::from_ratio(118, 100),
                    degrees_to_bam(42), 0u, 0u, 0u};
                return 1u;
            }
            return 0u;

        case SpecialBehavior::PyroAscent:
            if (fr >= 6u && fr <= 26u) {
                out_hitboxes[0] = HitboxDef{
                    BoneId::HandR, Vec3{F::from_ratio(14, 100), F::from_ratio(20, 100), F::zero()},
                    F::from_ratio(58, 100), 6u, 26u,
                    F::from_int(15), F::from_int(34), F::from_ratio(104, 100),
                    degrees_to_bam(78), 0u, 0u, 0u};
                out_hitboxes[1] = HitboxDef{
                    BoneId::Chest, Vec3{F::from_ratio(8, 100), F::from_ratio(8, 100), F::zero()},
                    F::from_ratio(54, 100), 6u, 26u,
                    F::from_int(13), F::from_int(30), F::from_ratio(94, 100),
                    degrees_to_bam(78), 1u, 0u, 0u};
                return 2u;
            }
            return 0u;

        case SpecialBehavior::HoloTree:
            if (ph == 2u && fr >= 7u && fr <= 12u) {
                out_hitboxes[0] = HitboxDef{
                    BoneId::HandR, Vec3{F::from_ratio(25, 100), F::zero(), F::zero()},
                    F::from_ratio(54, 100), 7u, 12u,
                    F::from_int(12), F::from_int(26), F::from_ratio(96, 100),
                    degrees_to_bam(42), 0u, 0u, 0u};
                return 1u;
            }
            return 0u;

        case SpecialBehavior::PsiRocket:
            if (ph == 1u && fr >= 1u && fr <= 18u) {
                out_hitboxes[0] = HitboxDef{
                    BoneId::Chest, Vec3::zero(),
                    F::from_ratio(95, 100), 1u, 18u,
                    F::from_int(22), F::from_int(44), F::from_ratio(112, 100),
                    degrees_to_bam(58), 0u, 0u, 0u};
                return 1u;
            }
            return 0u;

        case SpecialBehavior::PsiMagnet:
            if (ph == 1u && fr >= 1u && fr <= 5u) {
                out_hitboxes[0] = HitboxDef{
                    BoneId::Chest, Vec3::zero(),
                    F::from_ratio(135, 100), 1u, 5u,
                    F::from_int(6), F::from_int(22), F::from_ratio(45, 100),
                    degrees_to_bam(72), 0u, 0u, 0u};
                return 1u;
            }
            return 0u;

        case SpecialBehavior::Reflector:
            if (ph != 0u) {
                return 0u;
            }
            break;

        case SpecialBehavior::BlasterChargeOrMelee:
            if (ph == 2u) {
                if (eff_cid == CharacterId::Blitz) {
                    if (fr >= 5u && fr <= 9u) {
                        out_hitboxes[0] = HitboxDef{
                            BoneId::KneeR, Vec3{F::from_ratio(16, 100), F::zero(), F::zero()},
                            F::from_ratio(46, 100), 5u, 9u,
                            F::from_int(9), F::from_int(24), F::from_ratio(70, 100),
                            degrees_to_bam(72), 0u, 0u, 0u};
                        out_hitboxes[1] = HitboxDef{
                            BoneId::Pelvis, Vec3{F::from_ratio(12, 100), F::from_ratio(10, 100), F::zero()},
                            F::from_ratio(40, 100), 5u, 9u,
                            F::from_int(8), F::from_int(22), F::from_ratio(64, 100),
                            degrees_to_bam(72), 1u, 0u, 0u};
                        return 2u;
                    }
                } else if (fr >= 7u && fr <= 11u) {
                    out_hitboxes[0] = HitboxDef{
                        BoneId::HandR, Vec3{F::from_ratio(22, 100), F::zero(), F::zero()},
                        F::from_ratio(48, 100), 7u, 11u,
                        F::from_int(11), F::from_int(34), F::from_ratio(92, 100),
                        degrees_to_bam(32), 0u, 0u, 0u};
                    out_hitboxes[1] = HitboxDef{
                        BoneId::Chest, Vec3{F::from_ratio(18, 100), F::zero(), F::zero()},
                        F::from_ratio(44, 100), 7u, 11u,
                        F::from_int(10), F::from_int(30), F::from_ratio(86, 100),
                        degrees_to_bam(32), 1u, 0u, 0u};
                    return 2u;
                }
            }
            return 0u;

        default:
            break;
    }

    uint8_t count = 0u;
    const bool strong_boost =
        f.strong_charge > 0u &&
        (move_id == MoveId::ForwardStrong ||
         move_id == MoveId::UpStrong ||
         move_id == MoveId::DownStrong);
    const int32_t strong_pct =
        strong_boost ? (100 + (static_cast<int32_t>(f.strong_charge) * 40) / 60) : 100;
    const bool blade_boost =
        ((f.item_flags & kFighterItemFlagHoldingBlade) != 0u) && is_prism_blade_boosted_move(move_id);
    for (uint8_t h = 0u; h < m.hitbox_count && h < kMaxHitboxesPerMove; ++h) {
        const HitboxDef& raw_hb = m.hitboxes[h];
        if (fr < raw_hb.start_frame || fr > raw_hb.end_frame) {
            continue;
        }
        HitboxDef hb =
            (m.special_behavior == SpecialBehavior::ChargePunch && f.release_charge > 0u)
                ? scale_charge_punch_hitbox(raw_hb, f.release_charge)
                : raw_hb;
        if (strong_boost && hb.is_grab == 0u) {
            hb.damage = scale_fixed_pct(hb.damage, strong_pct);
            hb.kb_base = scale_fixed_pct(hb.kb_base, strong_pct);
            hb.kb_scaling = scale_fixed_pct(hb.kb_scaling, strong_pct);
        }
        if (blade_boost && hb.is_grab == 0u) {
            hb.radius += F::from_ratio(28, 100);
            hb.damage += F::from_int(5);
            hb.kb_base += F::from_int(14);
            hb.kb_scaling += F::from_ratio(18, 100);
        }
        out_hitboxes[count++] = hb;
    }
    return count;
}

[[nodiscard]] constexpr uint8_t special_behavior_phase_count(SpecialBehavior sb) noexcept {
    switch (sb) {
        case SpecialBehavior::CounterRiposte:
        case SpecialBehavior::CommandGrabRise:
        case SpecialBehavior::AimableDashRise:
        case SpecialBehavior::DrumSlam:
        case SpecialBehavior::PsiFlash:
        case SpecialBehavior::PsiRocket:
        case SpecialBehavior::PsiMagnet:
        case SpecialBehavior::PocketVault:
        case SpecialBehavior::DroneRocket:
        case SpecialBehavior::BalloonLift:
        case SpecialBehavior::PhaseShift:
        case SpecialBehavior::HydroStream:
        case SpecialBehavior::BioDisc:
        case SpecialBehavior::VineTether:
        case SpecialBehavior::PyroFlame:
        case SpecialBehavior::FlareBlitz:
            return 2u;
        case SpecialBehavior::SplitDiveKick:
        case SpecialBehavior::ArcPlungeWave:
        case SpecialBehavior::MonolithDrop:
        case SpecialBehavior::HoloTree:
            return 3u;
        default:
            return 1u;
    }
}

// Returns active hitbox category bitmask for Animation Editor timeline display:
//   bit 0 (0x01): melee hitbox active
//   bit 1 (0x02): grab hitbox active
//   bit 2 (0x04): counter stance active (CounterRiposte Phase 0 f4..21)
[[nodiscard]] constexpr uint8_t resolve_timeline_hitbox_mask(
    const SimRules& rules,
    CharacterId cid,
    MoveId mid,
    uint16_t timeline_frame,
    uint8_t phase_mode) noexcept {
    if (mid == MoveId::None) {
        return 0u;
    }
    const MoveDef& mv = rules.move(cid, mid);
    const SpecialBehavior sb = mv.special_behavior;
    if (!is_state_machine_special_behavior(sb)) {
        uint8_t mask = 0u;
        const uint8_t cnt = (mv.hitbox_count > static_cast<uint8_t>(kMaxHitboxesPerMove))
                                ? static_cast<uint8_t>(kMaxHitboxesPerMove)
                                : mv.hitbox_count;
        for (uint8_t h = 0u; h < cnt; ++h) {
            const HitboxDef& hb = mv.hitboxes[h];
            if (timeline_frame >= hb.start_frame && timeline_frame <= hb.end_frame) {
                mask = static_cast<uint8_t>(mask | ((hb.is_grab != 0u) ? 0x02u : 0x01u));
            }
        }
        return mask;
    }

    uint8_t mask = 0u;
    FighterState preview{};
    preview.character_id = cid;
    preview.copied_character = -1;
    preview.action_state = ActionState::Attack;
    preview.active_move_id = static_cast<uint16_t>(mid);
    preview.special_aux = 16u;

    if (phase_mode == 0u) {
        if (sb == SpecialBehavior::CounterRiposte) {
            if (timeline_frame >= 4u && timeline_frame <= 21u) {
                mask = static_cast<uint8_t>(mask | 0x04u);
            }
            preview.special_phase = 0u;
            preview.state_frame = timeline_frame;
        } else if (sb == SpecialBehavior::AimableDashRise && timeline_frame >= 19u) {
            preview.special_phase = 1u;
            preview.state_frame = timeline_frame;
        } else if (sb == SpecialBehavior::ArcPlungeWave && timeline_frame >= 16u) {
            preview.special_phase = 1u;
            preview.state_frame = timeline_frame;
        } else if (sb == SpecialBehavior::MonolithDrop && timeline_frame >= 8u) {
            preview.special_phase = 1u;
            preview.state_frame = static_cast<uint16_t>(timeline_frame - 7u);
        } else {
            preview.special_phase = 0u;
            preview.state_frame = timeline_frame;
        }
    } else {
        preview.special_phase = phase_mode;
        preview.state_frame = timeline_frame;
    }

    std::array<HitboxDef, kMaxHitboxesPerMove> resolved{};
    const uint8_t cnt = resolve_active_move_hitboxes(preview, mid, rules, resolved);
    for (uint8_t h = 0u; h < cnt && h < kMaxHitboxesPerMove; ++h) {
        mask = static_cast<uint8_t>(mask | ((resolved[h].is_grab != 0u) ? 0x02u : 0x01u));
    }
    return mask;
}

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

    if (s.solid_count > static_cast<uint8_t>(kMaxSolidBlocks)) {
        s.solid_count = static_cast<uint8_t>(kMaxSolidBlocks);
    }
    for (std::size_t b = 0; b < static_cast<std::size_t>(s.solid_count); ++b) {
        SolidBlockDef& blk = s.solids[b];
        blk.x_min = clamp(blk.x_min, F::from_int(-60), F::from_ratio(595, 10));
        blk.x_max = clamp(blk.x_max, F::from_ratio(-595, 10), F::from_int(60));
        if (blk.x_max < blk.x_min + F::from_ratio(5, 10)) {
            blk.x_max = blk.x_min + F::from_ratio(5, 10);
        }
        blk.top_y_left = clamp(blk.top_y_left, F::from_int(-20), F::from_int(20));
        blk.top_y_right = clamp(blk.top_y_right, F::from_int(-20), F::from_int(20));
        const F min_top = min(blk.top_y_left, blk.top_y_right);
        blk.bottom_y = clamp(blk.bottom_y, min_top - F::from_int(25), min_top - F::from_ratio(5, 10));
        if (blk.style_hint > 5u) {
            blk.style_hint = 0u;
        }
        blk._pad = {0u, 0u, 0u};
    }
    for (std::size_t b = static_cast<std::size_t>(s.solid_count); b < kMaxSolidBlocks; ++b) {
        s.solids[b] = SolidBlockDef{};
    }

    // Compute solid union envelope so multi-solid/cavern stages preserve lower platforms & outer ledges
    F env_x_min = s.floor_x_min;
    F env_x_max = s.floor_x_max;
    F env_top_min = s.floor_y;
    F env_top_max = s.floor_y;
    F env_bot_min = s.bottom_y;
    if (s.solid_count > 0u) {
        const SolidBlockDef& b0 = s.solids[0];
        env_x_min = b0.x_min;
        env_x_max = b0.x_max;
        env_top_min = min(b0.top_y_left, b0.top_y_right);
        env_top_max = max(b0.top_y_left, b0.top_y_right);
        env_bot_min = b0.bottom_y;
        for (std::size_t b = 1; b < static_cast<std::size_t>(s.solid_count); ++b) {
            const SolidBlockDef& blk = s.solids[b];
            env_x_min = min(env_x_min, blk.x_min);
            env_x_max = max(env_x_max, blk.x_max);
            env_top_min = min(env_top_min, min(blk.top_y_left, blk.top_y_right));
            env_top_max = max(env_top_max, max(blk.top_y_left, blk.top_y_right));
            env_bot_min = min(env_bot_min, blk.bottom_y);
        }
    }

    if (s.platform_count > static_cast<uint8_t>(kMaxPlatforms)) {
        s.platform_count = static_cast<uint8_t>(kMaxPlatforms);
    }
    const F plat_min_y = (s.solid_count > 0u ? env_top_min : s.floor_y) + F::from_ratio(5, 10);
    const F plat_max_y = (s.solid_count > 0u ? env_top_max : s.floor_y) + F::from_int(25);
    for (std::size_t p = 0; p < static_cast<std::size_t>(s.platform_count); ++p) {
        PlatformDef& pl = s.platforms[p];
        pl.x_min = clamp(pl.x_min, F::from_int(-60), F::from_int(59));
        pl.x_max = clamp(pl.x_max, F::from_int(-59), F::from_int(60));
        if (pl.x_max < pl.x_min + F::one()) {
            pl.x_max = pl.x_min + F::one();
        }
        pl.y = clamp(pl.y, plat_min_y, plat_max_y);
    }
    for (std::size_t p = static_cast<std::size_t>(s.platform_count); p < kMaxPlatforms; ++p) {
        s.platforms[p] = PlatformDef{};
    }

    if (s.ledge_count > static_cast<uint8_t>(kMaxLedges)) {
        s.ledge_count = static_cast<uint8_t>(kMaxLedges);
    }
    for (std::size_t l = 0; l < static_cast<std::size_t>(s.ledge_count); ++l) {
        LedgeDef& ld = s.ledges[l];
        ld.grab_pos.x = clamp(ld.grab_pos.x, F::from_int(-60), F::from_int(60));
        ld.grab_pos.y = clamp(ld.grab_pos.y, F::from_int(-25), F::from_int(25));
        ld.stand_pos.x = clamp(ld.stand_pos.x, env_x_min, env_x_max);
        ld.stand_pos.y = clamp(ld.stand_pos.y, F::from_int(-25), F::from_int(25));
        if (ld.facing == 0) {
            ld.facing = ((l & 1u) == 0u) ? static_cast<int8_t>(1) : static_cast<int8_t>(-1);
        } else {
            ld.facing = (ld.facing > 0) ? static_cast<int8_t>(1) : static_cast<int8_t>(-1);
        }
    }
    for (std::size_t l = static_cast<std::size_t>(s.ledge_count); l < kMaxLedges; ++l) {
        s.ledges[l] = LedgeDef{};
    }

    if (s.hazard_count > static_cast<uint8_t>(kMaxStageHazards)) {
        s.hazard_count = static_cast<uint8_t>(kMaxStageHazards);
    }
    for (std::size_t hi = 0; hi < static_cast<std::size_t>(s.hazard_count); ++hi) {
        StageHazardDef& hz = s.hazards[hi];
        if (static_cast<uint8_t>(hz.kind) > static_cast<uint8_t>(HazardKind::ThrusterBlast)) {
            hz.kind = HazardKind::None;
        }
        hz.dir_x = (hz.dir_x < 0) ? static_cast<int8_t>(-1) : static_cast<int8_t>(1);
        hz.unblockable = (hz.unblockable != 0u) ? 1u : 0u;
        hz._pad = 0u;
        hz._pad_ang = 0u;
        hz.x_min = clamp(hz.x_min, F::from_int(-80), F::from_int(80));
        hz.x_max = clamp(hz.x_max, hz.x_min, F::from_int(80));
        hz.y_min = clamp(hz.y_min, F::from_int(-40), F::from_int(40));
        hz.y_max = clamp(hz.y_max, hz.y_min, F::from_int(40));
        if (hz.kind == HazardKind::LavaZone) {
            hz.period_frames = 0u;
            hz.warning_frames = 0u;
            hz.active_frames = 1u;
        } else if (hz.kind != HazardKind::None) {
            if (hz.active_frames < 1u) {
                hz.active_frames = 1u;
            } else if (hz.active_frames > 600u) {
                hz.active_frames = 600u;
            }
            if (hz.warning_frames > 600u) {
                hz.warning_frames = 600u;
            }
            const uint32_t min_p = static_cast<uint32_t>(hz.warning_frames) + static_cast<uint32_t>(hz.active_frames);
            const uint32_t clamped_min = min_p < 1u ? 1u : min_p;
            if (static_cast<uint32_t>(hz.period_frames) < clamped_min) {
                hz.period_frames = static_cast<uint16_t>(clamped_min > 3600u ? 3600u : clamped_min);
            } else if (hz.period_frames > 3600u) {
                hz.period_frames = 3600u;
            }
            hz.phase_offset = static_cast<uint16_t>(hz.phase_offset % hz.period_frames);
        }
        hz.damage = clamp(hz.damage, F::zero(), F::from_int(40));
        hz.kb_base = clamp(hz.kb_base, F::zero(), F::from_int(200));
        hz.kb_scaling = clamp(hz.kb_scaling, F::zero(), F::from_int(4));
        hz.push_x = clamp(hz.push_x, F::from_ratio(-25, 100), F::from_ratio(25, 100));
        hz.push_y = clamp(hz.push_y, F::from_ratio(-25, 100), F::from_ratio(25, 100));
    }
    for (std::size_t hi = static_cast<std::size_t>(s.hazard_count); hi < kMaxStageHazards; ++hi) {
        s.hazards[hi] = StageHazardDef{};
    }

    s.blast_x_min = clamp(s.blast_x_min, F::from_int(-120), min(s.floor_x_min, env_x_min) - F::from_int(4));
    s.blast_x_max = clamp(s.blast_x_max, max(s.floor_x_max, env_x_max) + F::from_int(4), F::from_int(120));
    s.blast_y_min = clamp(s.blast_y_min, F::from_int(-120), min(s.bottom_y, env_bot_min) - F::from_int(4));
    s.blast_y_max = clamp(s.blast_y_max, max(s.floor_y, env_top_max) + F::from_int(10), F::from_int(120));

    const F r_min_x = env_x_min + F::one();
    const F r_max_x = env_x_max - F::one();
    s.respawn_pos.x = (r_min_x <= r_max_x)
                          ? clamp(s.respawn_pos.x, r_min_x, r_max_x)
                          : ((env_x_min + env_x_max) / F::from_int(2));
    s.respawn_pos.y = clamp(s.respawn_pos.y, max(s.floor_y, env_top_max) + F::from_int(2), s.blast_y_max - F::from_int(2));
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
    if (static_cast<uint8_t>(c.anim_style) > static_cast<uint8_t>(AnimStyle::FluxPyro)) {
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
        if (static_cast<uint8_t>(m.special_behavior) >= static_cast<uint8_t>(kSpecialBehaviorCount)) {
            m.special_behavior = SpecialBehavior::Standard;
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
    detail::fnv1a_mix_fixed(h, p.strong_stick_threshold);
    detail::fnv1a_mix_u64(h, p.strong_tap_window);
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
            detail::fnv1a_mix_u64(h, static_cast<uint8_t>(m.special_behavior));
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
        detail::fnv1a_mix_u64(h, s.solid_count);
        for (const SolidBlockDef& blk : s.solids) {
            detail::fnv1a_mix_fixed(h, blk.x_min);
            detail::fnv1a_mix_fixed(h, blk.x_max);
            detail::fnv1a_mix_fixed(h, blk.top_y_left);
            detail::fnv1a_mix_fixed(h, blk.top_y_right);
            detail::fnv1a_mix_fixed(h, blk.bottom_y);
            detail::fnv1a_mix_u64(h, blk.style_hint);
        }
        detail::fnv1a_mix_u64(h, s.platform_count);
        for (const PlatformDef& pl : s.platforms) {
            detail::fnv1a_mix_fixed(h, pl.x_min);
            detail::fnv1a_mix_fixed(h, pl.x_max);
            detail::fnv1a_mix_fixed(h, pl.y);
        }
        detail::fnv1a_mix_u64(h, s.ledge_count);
        for (const LedgeDef& ld : s.ledges) {
            detail::fnv1a_mix_vec2(h, ld.grab_pos);
            detail::fnv1a_mix_vec2(h, ld.stand_pos);
            detail::fnv1a_mix_i32(h, ld.facing);
        }
        detail::fnv1a_mix_u64(h, s.hazard_count);
        for (const StageHazardDef& hz : s.hazards) {
            detail::fnv1a_mix_u64(h, static_cast<uint8_t>(hz.kind));
            detail::fnv1a_mix_i32(h, hz.dir_x);
            detail::fnv1a_mix_u64(h, hz.unblockable);
            detail::fnv1a_mix_fixed(h, hz.x_min);
            detail::fnv1a_mix_fixed(h, hz.x_max);
            detail::fnv1a_mix_fixed(h, hz.y_min);
            detail::fnv1a_mix_fixed(h, hz.y_max);
            detail::fnv1a_mix_u64(h, hz.period_frames);
            detail::fnv1a_mix_u64(h, hz.warning_frames);
            detail::fnv1a_mix_u64(h, hz.active_frames);
            detail::fnv1a_mix_u64(h, hz.phase_offset);
            detail::fnv1a_mix_fixed(h, hz.damage);
            detail::fnv1a_mix_fixed(h, hz.kb_base);
            detail::fnv1a_mix_fixed(h, hz.kb_scaling);
            detail::fnv1a_mix_u64(h, hz.launch_angle);
            detail::fnv1a_mix_fixed(h, hz.push_x);
            detail::fnv1a_mix_fixed(h, hz.push_y);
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

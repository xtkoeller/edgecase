#include "sim/physics.hpp"

#include "sim/character.hpp"
#include "sim/items.hpp"
#include "sim/moves.hpp"
#include "sim/stage.hpp"

#include <limits>

namespace edgecase::sim {

namespace {

inline constexpr uint16_t kLedgeGraceFrames = 4u;
inline constexpr uint16_t kLedgeClimbFrames = 16u;
inline constexpr uint16_t kLedgeRollFrames = 28u;
inline constexpr uint16_t kRollFrames = 24u;
inline constexpr uint16_t kAirDodgeFrames = 26u;
inline constexpr uint16_t kSpotDodgeFrames = 22u;
inline constexpr uint16_t kWavedashLandingLag = 10u;
inline constexpr uint16_t kShieldBreakFrames = 180u;
inline constexpr uint16_t kKoRespawnDelayFrames = 48u;
inline constexpr uint16_t kRespawnDurationFrames = 150u;
inline constexpr uint16_t kRespawnMinWaitFrames = 24u;
inline constexpr uint16_t kRespawnInvulnFrames = 120u;
inline constexpr uint16_t kLastHitAttribFrames = 360u;

[[nodiscard]] constexpr uint16_t fixed_dmg_to_x10_phys(Fixed32 dmg) noexcept {
    if (dmg.raw <= 0) {
        return 0u;
    }
    const int64_t val = (static_cast<int64_t>(dmg.raw) * 10 + 32768) >> 16;
    if (val <= 0) {
        return 0u;
    }
    return (val >= 65535) ? static_cast<uint16_t>(65535u) : static_cast<uint16_t>(val);
}

[[nodiscard]] constexpr uint16_t sat_add_u16_phys(uint16_t a, uint16_t b) noexcept {
    const uint32_t sum = static_cast<uint32_t>(a) + static_cast<uint32_t>(b);
    return (sum > 65535u) ? static_cast<uint16_t>(65535u) : static_cast<uint16_t>(sum);
}

[[nodiscard]] constexpr uint8_t sat_inc_u8(uint8_t v) noexcept {
    return (v < 255u) ? static_cast<uint8_t>(v + 1u) : static_cast<uint8_t>(255u);
}

void record_physics_damage(
    GameState& state,
    std::size_t defender_idx,
    int8_t attacker_idx,
    Fixed32 dmg,
    uint16_t hit_move_id) noexcept {
    const uint16_t d_x10 = fixed_dmg_to_x10_phys(dmg);
    if (d_x10 == 0u) {
        return;
    }
    FighterState& def_f = state.fighters[defender_idx];
    def_f.damage_taken_x10 = sat_add_u16_phys(def_f.damage_taken_x10, d_x10);
    const uint16_t cur_x10 = fixed_dmg_to_x10_phys(def_f.damage);
    if (cur_x10 > def_f.peak_damage_x10) {
        def_f.peak_damage_x10 = cur_x10;
    }
    if (attacker_idx >= 0 &&
        static_cast<std::size_t>(attacker_idx) < kMaxPlayers &&
        static_cast<std::size_t>(attacker_idx) != defender_idx) {
        FighterState& atk_f = state.fighters[static_cast<std::size_t>(attacker_idx)];
        atk_f.damage_dealt_x10 = sat_add_u16_phys(atk_f.damage_dealt_x10, d_x10);
        def_f.last_hit_by = attacker_idx;
        def_f.last_hit_timer = kLastHitAttribFrames;
        def_f.last_hit_move_id = hit_move_id;
        if (state.stage.ultimates_enabled != 0u && dmg.raw > 0) {
            if (atk_f.action_state != ActionState::Ultimate && hit_move_id != kProjMoveIdUltimate) {
                const int32_t off_raw = static_cast<int32_t>((static_cast<int64_t>(dmg.raw) * 9) >> 16);
                const uint16_t off_gain = (off_raw < 5) ? static_cast<uint16_t>(5u) : static_cast<uint16_t>(off_raw);
                add_overdrive(atk_f, off_gain);
            }
            const uint16_t def_gain = static_cast<uint16_t>((static_cast<int64_t>(dmg.raw) * 3) >> 16);
            add_overdrive(def_f, def_gain);
        }
    }
}

[[nodiscard]] constexpr bool is_strong_move(MoveId id) noexcept {
    return id == MoveId::ForwardStrong ||
           id == MoveId::UpStrong ||
           id == MoveId::DownStrong;
}

[[nodiscard]] bool is_fluid_grounded_move(
    const FighterState& f,
    MoveId move_id,
    const SimRules& rules) noexcept {
    switch (move_id) {
        case MoveId::Jab:
        case MoveId::ForwardTilt:
        case MoveId::UpTilt:
        case MoveId::DownTilt:
        case MoveId::Grab:
            return true;
        case MoveId::NeutralSpecial: {
            if (f.special_phase != 0u) {
                return false;
            }
            const MoveDef& m = effective_move_def(f, move_id, rules);
            return m.spawns_projectile != 0u &&
                   (m.special_behavior == SpecialBehavior::Standard ||
                    m.special_behavior == SpecialBehavior::BlasterChargeOrMelee);
        }
        default:
            return false;
    }
}

void clamp_fluid_entry_vel(FighterState& f, const CharacterDef& def) noexcept {
    const Fixed32 max_entry_vx = (def.run_speed * Fixed32::from_int(35)) / Fixed32::from_int(100);
    f.vel.x = clamp(f.vel.x, -max_entry_vx, max_entry_vx);
}

inline constexpr uint8_t kLCancelledFlag = 0x80u;
inline constexpr uint8_t kWavedashLandingFlag = 0x40u;  // Shared 10f lag (Wavedash & Neutral Tech-Stand)
inline constexpr uint8_t kTechTimerMask = 0x3Fu;
inline constexpr uint8_t kTechLockoutFrames = 30u;
inline constexpr uint8_t kTechWindowFrames = 10u;
inline constexpr uint8_t kTechArmValue = static_cast<uint8_t>(kTechLockoutFrames + kTechWindowFrames);
inline constexpr uint8_t kLCancelArmValue = 10u;

void clear_transient_special_state(FighterState& f) noexcept {
    f.special_angle = 0u;
    f.special_phase = 0u;
    f.special_aux = 0u;
    f.special_flags = static_cast<uint8_t>(
        f.special_flags &
        static_cast<uint8_t>(~(kSpecialFlagReflector | kSpecialFlagArmor | kSpecialFlagCounterStance)));
}

void set_state(FighterState& f, ActionState next) noexcept {
    const bool leaving_blaster_charge =
        (f.action_state == ActionState::SpecialCharge && f.special_phase == 1u && next != ActionState::Attack);
    f.action_state = next;
    f.state_frame = 0u;
    if (next != ActionState::Attack && next != ActionState::LedgeAttack &&
        next != ActionState::Grab && next != ActionState::Landing &&
        next != ActionState::SpecialCharge && next != ActionState::StrongCharge) {
        f.active_move_id = static_cast<uint16_t>(MoveId::None);
    }
    if (next != ActionState::Attack && next != ActionState::StrongCharge) {
        f.strong_charge = 0u;
    }
    if (leaving_blaster_charge) {
        f.special_charge = 0u;
    }
    if (next != ActionState::Landing) {
        f.tech_window = static_cast<uint8_t>(f.tech_window & kTechTimerMask);
    }
    if (next != ActionState::Attack) {
        f.release_charge = 0u;
        clear_transient_special_state(f);
    }
    if (next != ActionState::Attack && next != ActionState::SpecialCharge) {
        f.special_flags = static_cast<uint8_t>(
            f.special_flags & static_cast<uint8_t>(~kSpecialFlagUsingCopy));
    }
}

void consume_prism_blade_swing(GameState& state, FighterState& f, MoveId move) noexcept {
    if ((f.item_flags & kFighterItemFlagHoldingBlade) == 0u || !is_prism_blade_boosted_move(move)) {
        return;
    }
    if (f.held_item >= 0 && static_cast<std::size_t>(f.held_item) < kMaxItems) {
        ItemState& it = state.items[static_cast<std::size_t>(f.held_item)];
        if (it.phase == ItemPhase::Held && it.kind == ItemKind::PrismBlade && it.aux > 0u) {
            --it.aux;
        }
    }
}

void shatter_spent_prism_blade(GameState& state, FighterState& f) noexcept {
    if ((f.item_flags & kFighterItemFlagHoldingBlade) == 0u) {
        return;
    }
    if (f.held_item >= 0 && static_cast<std::size_t>(f.held_item) < kMaxItems) {
        ItemState& it = state.items[static_cast<std::size_t>(f.held_item)];
        if (it.phase == ItemPhase::Held && it.kind == ItemKind::PrismBlade && it.aux == 0u) {
            it = ItemState{};
            f.held_item = -1;
            f.item_flags = static_cast<uint8_t>(
                f.item_flags & static_cast<uint8_t>(~kFighterItemFlagHoldingBlade));
        }
    }
}

[[nodiscard]] Fixed32 fighter_move_speed_mult(const GameState& state, const FighterState& f) noexcept {
    Fixed32 m = Fixed32::one();
    if (f.overclock_frames > 0u) {
        m = (m * Fixed32::from_int(5)) / Fixed32::from_int(4);
    }
    if (f.held_item >= 0 && static_cast<std::size_t>(f.held_item) < kMaxItems) {
        const ItemState& it = state.items[static_cast<std::size_t>(f.held_item)];
        if (it.phase == ItemPhase::Held && it.kind == ItemKind::DataCrate) {
            m = (m * Fixed32::from_ratio(78, 100));
        }
    }
    return m;
}

[[nodiscard]] Fixed32 fighter_jump_mult(const GameState& state, const FighterState& f) noexcept {
    if (f.held_item >= 0 && static_cast<std::size_t>(f.held_item) < kMaxItems) {
        const ItemState& it = state.items[static_cast<std::size_t>(f.held_item)];
        if (it.phase == ItemPhase::Held && it.kind == ItemKind::DataCrate) {
            return Fixed32::from_ratio(78, 100);
        }
    }
    return Fixed32::one();
}

void start_move(FighterState& f, ActionState state_kind, MoveId move) noexcept {
    f.action_state = state_kind;
    f.active_move_id = static_cast<uint16_t>(move);
    f.state_frame = 0u;
    f.hit_targets_mask = 0u;
    f.strong_charge = 0u;
    f.special_angle = 0u;
    f.special_phase = 0u;
    f.special_aux = 0u;
    if (state_kind != ActionState::Attack) {
        clear_transient_special_state(f);
    } else {
        f.special_flags = static_cast<uint8_t>(
            f.special_flags &
            static_cast<uint8_t>(~(kSpecialFlagReflector | kSpecialFlagArmor | kSpecialFlagCounterStance)));
    }
}

void start_special_move(FighterState& f, MoveId sp, const SimRules& rules) noexcept {
    f.release_charge = 0u;
    clear_transient_special_state(f);
    f.special_flags = static_cast<uint8_t>(
        f.special_flags & static_cast<uint8_t>(~kSpecialFlagUsingCopy));
    if (sp == MoveId::NeutralSpecial &&
        effective_move_def(f, MoveId::NeutralSpecial, rules).special_behavior == SpecialBehavior::InhaleCopy &&
        f.copied_character >= 0 &&
        static_cast<std::size_t>(f.copied_character) < kCharacterCount) {
        f.special_flags = static_cast<uint8_t>(f.special_flags | kSpecialFlagUsingCopy);
    }
    const MoveDef& sm = effective_move_def(f, sp, rules);
    if (sm.special_behavior == SpecialBehavior::ChargePunch) {
        if (f.special_charge >= 100u) {
            f.release_charge = 100u;
            f.special_charge = 0u;
            start_move(f, ActionState::Attack, sp);
        } else {
            start_move(f, ActionState::SpecialCharge, sp);
        }
    } else if (sm.special_behavior == SpecialBehavior::BlasterChargeOrMelee &&
               f.weapon_holstered != 0u &&
               (f.special_flags & kSpecialFlagUsingCopy) == 0u) {
        start_move(f, ActionState::Attack, sp);
        f.special_phase = 2u;
    } else {
        start_move(f, ActionState::Attack, sp);
        switch (sm.special_behavior) {
            case SpecialBehavior::Reflector:
                f.special_flags = static_cast<uint8_t>(f.special_flags | kSpecialFlagReflector);
                f.special_phase = 0u;
                break;
            case SpecialBehavior::SplitDiveKick:
            case SpecialBehavior::DrumSlam:
                f.special_phase = (f.grounded != 0u) ? 0u : 1u;
                f.special_aux = 0u;
                break;
            case SpecialBehavior::HelicopterSpin:
                f.special_aux = f.grounded;
                break;
            case SpecialBehavior::PocketVault:
                f.special_phase = (f.weapon_holstered != 0u) ? 2u : 0u;
                break;
            default:
                break;
        }
    }
}

void inc_state_frame(FighterState& f) noexcept {
    if (f.state_frame < std::numeric_limits<uint16_t>::max()) {
        ++f.state_frame;
    }
}

void update_flick_taps(FighterState& f, Fixed32 sx, Fixed32 sy) noexcept {
    const Fixed32 tap_deadzone = Fixed32::from_ratio(25, 100);
    if (abs(sx) < tap_deadzone) {
        f.flick_tap_x = 0u;
    } else if (f.flick_tap_x < 255u) {
        ++f.flick_tap_x;
    }

    if (abs(sy) < tap_deadzone) {
        f.flick_tap_y = 0u;
    } else if (f.flick_tap_y < 255u) {
        ++f.flick_tap_y;
    }
}

bool wants_tap_jump(const FighterState& f, const PlayerInput& in, Fixed32 sy, const PhysicsTuning& phys) noexcept {
    if (!in.has_button(InputButton::TapJumpEnabled)) {
        return false;
    }
    if (in.pressed(f.prev_input, InputButton::Attack) ||
        in.pressed(f.prev_input, InputButton::Special)) {
        return false;
    }
    const Fixed32 prev_sy = f.prev_input.stick_y_fixed();
    return sy >= phys.strong_stick_threshold && prev_sy < phys.strong_stick_threshold &&
           f.flick_tap_y >= 1u && f.flick_tap_y <= 3u;
}

MoveId select_ground_attack(FighterState& f, Fixed32 sx, Fixed32 sy, const PhysicsTuning& phys) noexcept {
    const Fixed32 dir_thresh = Fixed32::from_ratio(25, 100);
    if (abs(sx) >= abs(sy) && abs(sx) >= dir_thresh) {
        f.facing = sx > Fixed32::zero() ? static_cast<int8_t>(1) : static_cast<int8_t>(-1);
        if (abs(sx) >= phys.strong_stick_threshold && f.flick_tap_x <= phys.strong_tap_window) {
            return MoveId::ForwardStrong;
        }
        return MoveId::ForwardTilt;
    }
    if (sy >= dir_thresh) {
        if (sy >= phys.strong_stick_threshold && f.flick_tap_y <= phys.strong_tap_window) {
            return MoveId::UpStrong;
        }
        return MoveId::UpTilt;
    }
    if (sy <= -dir_thresh) {
        if (sy <= -phys.strong_stick_threshold && f.flick_tap_y <= phys.strong_tap_window) {
            return MoveId::DownStrong;
        }
        return MoveId::DownTilt;
    }
    return MoveId::Jab;
}

MoveId select_air_attack(const FighterState& f, Fixed32 sx, Fixed32 sy) noexcept {
    const Fixed32 dir_thresh = Fixed32::from_ratio(35, 100);
    if (sy >= dir_thresh && abs(sy) >= abs(sx)) {
        return MoveId::UpAir;
    }
    if (sy <= -dir_thresh && abs(sy) >= abs(sx)) {
        return MoveId::DownAir;
    }
    if (abs(sx) >= dir_thresh) {
        const bool same_dir = (sx > Fixed32::zero() && f.facing > 0) ||
                              (sx < Fixed32::zero() && f.facing < 0);
        return same_dir ? MoveId::ForwardAir : MoveId::BackAir;
    }
    return MoveId::NeutralAir;
}

MoveId select_special(FighterState& f, Fixed32 sx, Fixed32 sy, const PhysicsTuning& phys) noexcept {
    const Fixed32 dir_thresh = Fixed32::from_ratio(50, 100);
    if (sy >= dir_thresh && abs(sy) >= abs(sx)) {
        if (abs(sx) >= phys.stick_deadzone) {
            f.facing = sx > Fixed32::zero() ? static_cast<int8_t>(1) : static_cast<int8_t>(-1);
        }
        return MoveId::UpSpecial;
    }
    if (sy <= -dir_thresh && abs(sy) >= abs(sx)) {
        return MoveId::DownSpecial;
    }
    if (abs(sx) >= dir_thresh) {
        f.facing = sx > Fixed32::zero() ? static_cast<int8_t>(1) : static_cast<int8_t>(-1);
        return MoveId::SideSpecial;
    }
    if (abs(sx) >= phys.stick_deadzone) {
        f.facing = sx > Fixed32::zero() ? static_cast<int8_t>(1) : static_cast<int8_t>(-1);
    }
    return MoveId::NeutralSpecial;
}

void spawn_projectile(
    GameState& state,
    std::size_t owner_idx,
    CharacterId src_cid,
    const MoveDef& move) noexcept {
    const FighterState& owner = state.fighters[owner_idx];
    for (std::size_t p = 0; p < kMaxProjectiles; ++p) {
        ProjectileState& proj = state.projectiles[p];
        if (proj.active != 0u) {
            continue;
        }
        if (move.special_behavior == SpecialBehavior::SeismicWave) {
            if (owner.grounded != 0u) {
                proj.pos = Vec2{
                    owner.pos.x + (Fixed32::from_ratio(85, 100) * Fixed32::from_int(owner.facing)),
                    owner.pos.y + Fixed32::from_ratio(35, 100),
                };
                proj.vel = Vec2{move.proj_speed * Fixed32::from_int(owner.facing), Fixed32::zero()};
            } else {
                proj.pos = Vec2{
                    owner.pos.x + (Fixed32::from_ratio(75, 100) * Fixed32::from_int(owner.facing)),
                    owner.pos.y + Fixed32::from_ratio(55, 100),
                };
                proj.vel = Vec2{
                    move.proj_speed * Fixed32::from_int(owner.facing),
                    Fixed32::from_ratio(-22, 100),
                };
            }
            proj.flags = make_proj_flags(src_cid, kProjFlagSeismicWave);
        } else {
            proj.pos = Vec2{
                owner.pos.x + (Fixed32::from_ratio(75, 100) * Fixed32::from_int(owner.facing)),
                owner.pos.y + Fixed32::from_ratio(115, 100),
            };
            proj.vel = Vec2{move.proj_speed * Fixed32::from_int(owner.facing), Fixed32::zero()};
            proj.flags = make_proj_flags(src_cid, 0u);
        }
        proj.lifetime_frames = move.proj_lifetime;
        proj.move_id = static_cast<uint16_t>(MoveId::NeutralSpecialProjectile);
        proj.owner = static_cast<int8_t>(owner_idx);
        proj.facing = owner.facing;
        proj.active = 1u;
        return;
    }
}

void spawn_charged_blast_projectile(
    GameState& state,
    std::size_t owner_idx,
    CharacterId src_cid,
    const MoveDef& move,
    uint8_t release_charge) noexcept {
    const FighterState& owner = state.fighters[owner_idx];
    for (std::size_t p = 0; p < kMaxProjectiles; ++p) {
        ProjectileState& proj = state.projectiles[p];
        if (proj.active != 0u) {
            continue;
        }
        const bool high_tier = (release_charge >= 30u);
        const int32_t spd_pct = high_tier ? 135 : 112;
        const Fixed32 spd = scale_fixed_pct(move.proj_speed, spd_pct);
        proj.pos = Vec2{
            owner.pos.x + (Fixed32::from_ratio(82, 100) * Fixed32::from_int(owner.facing)),
            owner.pos.y + Fixed32::from_ratio(115, 100),
        };
        proj.vel = Vec2{spd * Fixed32::from_int(owner.facing), Fixed32::zero()};
        proj.lifetime_frames = static_cast<uint16_t>(move.proj_lifetime + (high_tier ? 20u : 10u));
        proj.move_id = high_tier ? kProjMoveIdChargedBlast : kProjMoveIdChargedBlastMid;
        proj.owner = static_cast<int8_t>(owner_idx);
        proj.facing = owner.facing;
        proj.flags = make_proj_flags(src_cid, 0u);
        proj.active = 1u;
        return;
    }
}

void spawn_special_wave(
    GameState& state,
    std::size_t owner_idx,
    CharacterId src_cid,
    MoveId move_id,
    int8_t dir,
    Fixed32 x_off,
    Fixed32 speed,
    uint16_t lifetime,
    uint8_t low_flags) noexcept {
    const FighterState& owner = state.fighters[owner_idx];
    for (std::size_t p = 0; p < kMaxProjectiles; ++p) {
        ProjectileState& proj = state.projectiles[p];
        if (proj.active != 0u) {
            continue;
        }
        proj.pos = Vec2{
            owner.pos.x + (x_off * Fixed32::from_int(dir)),
            owner.pos.y + Fixed32::from_ratio(35, 100),
        };
        proj.vel = Vec2{speed * Fixed32::from_int(dir), Fixed32::zero()};
        proj.lifetime_frames = lifetime;
        proj.move_id = static_cast<uint16_t>(move_id);
        proj.owner = static_cast<int8_t>(owner_idx);
        proj.facing = dir;
        proj.flags = make_proj_flags(src_cid, low_flags);
        proj.active = 1u;
        return;
    }
}

int8_t spawn_custom_projectile(
    GameState& state,
    std::size_t owner_idx,
    CharacterId src_cid,
    uint16_t move_id,
    Vec2 pos,
    Vec2 vel,
    uint16_t lifetime,
    uint8_t low_flags) noexcept {
    const FighterState& owner = state.fighters[owner_idx];
    for (std::size_t p = 0; p < kMaxProjectiles; ++p) {
        ProjectileState& proj = state.projectiles[p];
        if (proj.active != 0u) {
            continue;
        }
        proj = ProjectileState{};
        proj.pos = pos;
        proj.vel = vel;
        proj.lifetime_frames = lifetime;
        proj.move_id = move_id;
        proj.owner = static_cast<int8_t>(owner_idx);
        proj.facing = owner.facing;
        proj.flags = make_proj_flags(src_cid, low_flags);
        proj.active = 1u;
        return static_cast<int8_t>(p);
    }
    return -1;
}

[[nodiscard]] bool is_civic_counter_excluded_proj(const ProjectileState& p) noexcept {
    return p.move_id == kProjMoveIdHoloTreeSeed ||
           p.move_id == kProjMoveIdHoloTree ||
           p.move_id == kProjMoveIdHoloTreeFall ||
           proj_rocket_is_ridden(p);
}

[[nodiscard]] bool is_civic_pocketable_proj(const ProjectileState& p, int8_t owner_slot) noexcept {
    if (p.active == 0u || p.owner == owner_slot) {
        return false;
    }
    if (p.move_id == kProjMoveIdUltimate ||
        p.move_id == kProjMoveIdHoloTreeSeed ||
        p.move_id == kProjMoveIdHoloTree ||
        p.move_id == kProjMoveIdHoloTreeFall ||
        p.move_id == kProjMoveIdPsiThunder ||
        p.move_id == kProjMoveIdPsiFirePillar ||
        (p.move_id == kProjMoveIdPsiFlash && !proj_is_reflected(p)) ||
        proj_rocket_is_ridden(p)) {
        return false;
    }
    return true;
}

[[nodiscard]] uint8_t classify_pocket_projectile(const ProjectileState& p) noexcept {
    if (p.move_id == kProjMoveIdPocketShot) {
        return proj_pocket_class(p);
    }
    if (proj_is_spit_star(p) || p.move_id == kProjMoveIdBioDisc) {
        return 7u;
    }
    if (p.move_id == kProjMoveIdBowlingCore) {
        return 6u;
    }
    if (p.move_id == kProjMoveIdDroneRocket) {
        return 5u;
    }
    if (p.move_id == kProjMoveIdPsiFire ||
        p.move_id == kProjMoveIdSolarBurst ||
        p.move_id == kProjMoveIdPyroFlame ||
        (p.move_id == kProjMoveIdPsiFlash && proj_is_reflected(p))) {
        return 4u;
    }
    if (proj_is_arc_bolt(p)) {
        return 3u;
    }
    if (proj_is_seismic(p)) {
        return 2u;
    }
    if (proj_is_charged_blast(p) || proj_is_crescent(p) || proj_hydro_is_charged(p)) {
        return 1u;
    }
    return 0u;
}

[[nodiscard]] bool find_holo_tree_surface(
    const StageDef& stage,
    Fixed32 x,
    Fixed32 ref_y,
    Fixed32& out_y) noexcept {
    bool found = false;
    Fixed32 best_diff = Fixed32::max_val();
    Fixed32 best_y = ref_y;
    const Fixed32 min_y = ref_y - Fixed32::from_ratio(150, 100);
    const Fixed32 max_y = ref_y + Fixed32::from_ratio(80, 100);
    const uint8_t sc = effective_solid_count(stage);
    for (uint8_t s = 0u; s < sc; ++s) {
        const SolidBlockDef blk = effective_solid(stage, s);
        if (x >= blk.x_min && x <= blk.x_max) {
            const Fixed32 sy = sample_solid_top_y(blk, x);
            if (sy >= min_y && sy <= max_y) {
                const Fixed32 diff = abs(sy - ref_y);
                if (!found || diff < best_diff) {
                    found = true;
                    best_diff = diff;
                    best_y = sy;
                }
            }
        }
    }
    for (uint8_t pl = 0u; pl < stage.platform_count && pl < kMaxPlatforms; ++pl) {
        const PlatformDef& plat = stage.platforms[pl];
        if (x >= plat.x_min && x <= plat.x_max && plat.y >= min_y && plat.y <= max_y) {
            const Fixed32 diff = abs(plat.y - ref_y);
            if (!found || diff < best_diff) {
                found = true;
                best_diff = diff;
                best_y = plat.y;
            }
        }
    }
    out_y = best_y;
    return found;
}

[[nodiscard]] uint64_t phys_dist_sq_2d(Vec2 a, Vec2 b) noexcept {
    const uint64_t dx = detail::abs_raw_u64((a.x - b.x).raw) >> 2;
    const uint64_t dy = detail::abs_raw_u64((a.y - b.y).raw) >> 2;
    return (dx * dx) + (dy * dy);
}

[[nodiscard]] bool copy_uses_weapon_holstered(int8_t copied_char, const SimRules& rules) noexcept {
    if (copied_char < 0 || static_cast<std::size_t>(copied_char) >= kCharacterCount) {
        return false;
    }
    const CharacterId cc = static_cast<CharacterId>(copied_char);
    return cc == CharacterId::Fluxo ||
           rules.move(cc, MoveId::NeutralSpecial).special_behavior == SpecialBehavior::PocketVault;
}

[[nodiscard]] bool has_pocket_vault_neutral(const FighterState& f, const SimRules& rules) noexcept {
    if (effective_character_def(f, rules).moves[static_cast<std::size_t>(MoveId::NeutralSpecial)].special_behavior ==
        SpecialBehavior::PocketVault) {
        return true;
    }
    return copy_uses_weapon_holstered(f.copied_character, rules);
}

void start_ultimate_state(GameState& state, std::size_t idx, bool refund_blade) noexcept {
    FighterState& f = state.fighters[idx];
    release_ledge(state, idx);
    release_grab_pair(state, idx);
    if (refund_blade &&
        (f.item_flags & kFighterItemFlagHoldingBlade) != 0u &&
        f.held_item >= 0 && static_cast<std::size_t>(f.held_item) < kMaxItems) {
        ItemState& it = state.items[static_cast<std::size_t>(f.held_item)];
        const uint16_t max_aux = item_initial_aux(ItemKind::PrismBlade);
        if (it.phase == ItemPhase::Held && it.kind == ItemKind::PrismBlade && it.aux < max_aux) {
            ++it.aux;
        }
    }
    f.overdrive_meter = 0u;
    f.action_state = ActionState::Ultimate;
    f.active_move_id = static_cast<uint16_t>(MoveId::None);
    f.state_frame = 0u;
    f.special_phase = 0u;
    f.special_angle = 0u;
    f.special_aux = 0u;
    f.strong_charge = 0u;
    f.release_charge = 0u;
    f.hit_targets_mask = 0u;
    f.invuln_frames = 22u;
    f.vel = Vec2::zero();
    f.knockback_vel = Vec2::zero();
    f.fast_falling = 0u;
    f.special_flags = static_cast<uint8_t>(
        (f.special_flags &
         static_cast<uint8_t>(~(kSpecialFlagReflector | kSpecialFlagArmor |
                                kSpecialFlagCounterStance | kSpecialFlagUsingCopy))) |
        kSpecialFlagSpecialBurst);
    if (state.stage.super_flash_frames < 18u) {
        state.stage.super_flash_frames = 18u;
    }
}

void step_projectiles(GameState& state, const StageDef& stage) noexcept {
    const uint8_t sc = effective_solid_count(stage);
    const Fixed32 kWaveHover = Fixed32::from_ratio(35, 100);
    const Fixed32 kWaveSnapTol = Fixed32::from_ratio(90, 100);
    const Fixed32 kWaveWallMargin = Fixed32::from_ratio(55, 100);
    const Fixed32 kWaveGravity = Fixed32::from_ratio(35, 1000);
    const Fixed32 kWaveMaxFall = Fixed32::from_ratio(55, 100);

    for (std::size_t p = 0; p < kMaxProjectiles; ++p) {
        ProjectileState& proj = state.projectiles[p];
        if (proj.active == 0u) {
            continue;
        }
        // Stationary Civic HoloTree states: NEVER integrate vel so vel.y.raw preserves proj_tree_hit_mask!
        if (proj.move_id == kProjMoveIdHoloTreeSeed ||
            proj.move_id == kProjMoveIdHoloTree ||
            proj.move_id == kProjMoveIdHoloTreeFall) {
            if (proj.lifetime_frames > 0u) {
                --proj.lifetime_frames;
            }
            if (proj.lifetime_frames == 0u) {
                proj = ProjectileState{};
            }
            continue;
        }

        const Fixed32 prev_y = proj.pos.y;
        proj.pos += proj.vel;

        // PsiFirePillar: stationary planted pillar until lifetime expires
        if (proj.move_id == kProjMoveIdPsiFirePillar) {
            if (proj.lifetime_frames > 0u) {
                --proj.lifetime_frames;
            }
            if (proj.lifetime_frames == 0u) {
                proj = ProjectileState{};
            }
            continue;
        }

        // PsiThunder: passes through ALL solid terrain and pass-through platforms
        if (proj.move_id == kProjMoveIdPsiThunder) {
            if (proj.lifetime_frames > 0u) {
                --proj.lifetime_frames;
            }
            const bool out_of_bounds =
                proj.pos.x < stage.blast_x_min || proj.pos.x > stage.blast_x_max ||
                proj.pos.y < stage.blast_y_min || proj.pos.y > stage.blast_y_max;
            if (proj.lifetime_frames == 0u || out_of_bounds) {
                proj = ProjectileState{};
            }
            continue;
        }

        // Ultimate bespoke projectiles
        if (proj.move_id == kProjMoveIdUltimate && !proj_is_seismic(proj)) {
            const CharacterId src = proj_source_char(proj);
            if (src == CharacterId::Blitz) {
                // Orbital lasers descend through cavern ceilings and platforms
                if (proj.lifetime_frames > 0u) {
                    --proj.lifetime_frames;
                }
                if (proj.lifetime_frames == 0u || proj.pos.y < stage.blast_y_min) {
                    proj = ProjectileState{};
                }
                continue;
            }
            if (src == CharacterId::Zephyr) {
                // Supernova bouncing mega-star
                proj.vel.y -= Fixed32::from_ratio(18, 1000);
                if (proj.vel.y < Fixed32::from_ratio(-52, 100)) {
                    proj.vel.y = Fixed32::from_ratio(-52, 100);
                }
                for (uint8_t s = 0u; s < sc; ++s) {
                    const SolidBlockDef blk = effective_solid(stage, s);
                    if (proj.pos.x >= blk.x_min && proj.pos.x <= blk.x_max) {
                        const Fixed32 top_y = sample_solid_top_y(blk, proj.pos.x);
                        if (proj.vel.y < Fixed32::zero() && prev_y >= top_y &&
                            proj.pos.y <= top_y + Fixed32::from_ratio(90, 100)) {
                            proj.pos.y = top_y + Fixed32::from_ratio(95, 100);
                            proj.vel.y = Fixed32::from_ratio(28, 100);
                            break;
                        }
                    }
                }
                if (proj.lifetime_frames > 0u) {
                    --proj.lifetime_frames;
                }
                const bool oob =
                    proj.pos.x < stage.blast_x_min || proj.pos.x > stage.blast_x_max ||
                    proj.pos.y < stage.blast_y_min || proj.pos.y > stage.blast_y_max;
                if (proj.lifetime_frames == 0u || oob) {
                    proj = ProjectileState{};
                }
                continue;
            }
            if (src == CharacterId::Esper) {
                // Astral Comet Storm descending from upper sky
                if (proj.lifetime_frames > 0u) {
                    --proj.lifetime_frames;
                }
                const bool oob =
                    proj.pos.x < stage.blast_x_min || proj.pos.x > stage.blast_x_max ||
                    proj.pos.y < stage.blast_y_min;
                if (proj.lifetime_frames == 0u || oob) {
                    proj = ProjectileState{};
                }
                continue;
            }
        }

        if (proj.lifetime_frames > 0u) {
            --proj.lifetime_frames;
        }
        const bool expired = proj.lifetime_frames == 0u;
        const bool out_of_bounds =
            proj.pos.x < stage.blast_x_min || proj.pos.x > stage.blast_x_max ||
            proj.pos.y < stage.blast_y_min || proj.pos.y > stage.blast_y_max;
        bool hit_stage = false;

        if (proj.move_id == kProjMoveIdBowlingCore ||
            (proj.move_id == kProjMoveIdPocketShot && proj_pocket_class(proj) == 6u)) {
            const Fixed32 roll_spd = (proj.move_id == kProjMoveIdPocketShot)
                                         ? Fixed32::from_ratio(18, 100)
                                         : Fixed32::from_ratio(14, 100);
            bool landed = false;
            Fixed32 best_y = Fixed32::min_val();
            if (proj.vel.y <= Fixed32::zero()) {
                for (uint8_t pl = 0u; pl < stage.platform_count && pl < kMaxPlatforms; ++pl) {
                    const PlatformDef& plat = stage.platforms[pl];
                    if (proj.pos.x >= plat.x_min && proj.pos.x <= plat.x_max &&
                        prev_y >= plat.y - Fixed32::from_ratio(8, 100) && proj.pos.y <= plat.y) {
                        if (!landed || plat.y > best_y) {
                            landed = true;
                            best_y = plat.y;
                        }
                    }
                }
                for (uint8_t s = 0u; s < sc; ++s) {
                    const SolidBlockDef blk = effective_solid(stage, s);
                    if (proj.pos.x >= blk.x_min && proj.pos.x <= blk.x_max) {
                        const Fixed32 top_y = sample_solid_top_y(blk, proj.pos.x);
                        if (prev_y >= top_y - Fixed32::from_ratio(35, 100) &&
                            proj.pos.y <= top_y && proj.pos.y >= blk.bottom_y) {
                            if (!landed || top_y > best_y) {
                                landed = true;
                                best_y = top_y;
                            }
                        }
                    }
                }
            }
            if (landed) {
                proj.pos.y = best_y;
                proj.vel.y = Fixed32::zero();
                proj.vel.x = Fixed32::from_int(proj.facing) * roll_spd;
            } else {
                for (uint8_t s = 0u; s < sc; ++s) {
                    const SolidBlockDef blk = effective_solid(stage, s);
                    if (proj.pos.x >= blk.x_min && proj.pos.x <= blk.x_max) {
                        const Fixed32 top_y = sample_solid_top_y(blk, proj.pos.x);
                        if (proj.pos.y < top_y - Fixed32::from_ratio(35, 100) &&
                            proj.pos.y >= blk.bottom_y) {
                            hit_stage = true;
                            break;
                        }
                    }
                }
                if (!hit_stage) {
                    proj.vel.y -= Fixed32::from_ratio(28, 1000);
                    if (proj.vel.y < Fixed32::from_ratio(-48, 100)) {
                        proj.vel.y = Fixed32::from_ratio(-48, 100);
                    }
                }
            }
        } else if (proj.move_id == kProjMoveIdDroneRocket ||
                   (proj.move_id == kProjMoveIdPocketShot && proj_pocket_class(proj) == 5u)) {
            const Fixed32 accel = Fixed32::from_ratio(8, 1000);
            const Fixed32 max_spd = (proj.move_id == kProjMoveIdPocketShot)
                                        ? Fixed32::from_ratio(56, 100)
                                        : (proj_rocket_is_ridden(proj)
                                               ? Fixed32::from_ratio(52, 100)
                                               : Fixed32::from_ratio(48, 100));
            const Fixed32 target_vx = Fixed32::from_int(proj.facing) * max_spd;
            if (proj.facing > 0) {
                proj.vel.x = min(proj.vel.x + accel, target_vx);
            } else {
                proj.vel.x = max(proj.vel.x - accel, target_vx);
            }
            for (uint8_t s = 0u; s < sc; ++s) {
                const SolidBlockDef blk = effective_solid(stage, s);
                if (proj.pos.x >= blk.x_min && proj.pos.x <= blk.x_max) {
                    const Fixed32 top_y = sample_solid_top_y(blk, proj.pos.x);
                    if (proj.pos.y <= top_y && proj.pos.y >= blk.bottom_y) {
                        hit_stage = true;
                        break;
                    }
                }
            }
        } else if (proj.move_id == kProjMoveIdSolarBurst) {
            proj.vel.y -= Fixed32::from_ratio(22, 1000);
            for (uint8_t s = 0u; s < sc; ++s) {
                const SolidBlockDef blk = effective_solid(stage, s);
                if (proj.pos.x >= blk.x_min && proj.pos.x <= blk.x_max) {
                    const Fixed32 top_y = sample_solid_top_y(blk, proj.pos.x);
                    if (proj.pos.y <= top_y && proj.pos.y >= blk.bottom_y) {
                        hit_stage = true;
                        break;
                    }
                }
            }
        } else if (proj.move_id == kProjMoveIdBioDisc) {
            proj.vel.y -= Fixed32::from_ratio(2, 1000);
            for (uint8_t s = 0u; s < sc; ++s) {
                const SolidBlockDef blk = effective_solid(stage, s);
                if (proj.pos.x >= blk.x_min && proj.pos.x <= blk.x_max) {
                    const Fixed32 top_y = sample_solid_top_y(blk, proj.pos.x);
                    if (proj.pos.y <= top_y && proj.pos.y >= blk.bottom_y) {
                        hit_stage = true;
                        break;
                    }
                }
            }
        } else if (proj.move_id == kProjMoveIdPsiFlash) {
            // Source-faithful Psi Flash: passes cleanly through soft platforms,
            // dissipates harmlessly on any solid stage terrain (floor, slope, wall, or ceiling).
            for (uint8_t s = 0u; s < sc; ++s) {
                const SolidBlockDef blk = effective_solid(stage, s);
                if (proj.pos.x >= blk.x_min && proj.pos.x <= blk.x_max) {
                    const Fixed32 top_y = sample_solid_top_y(blk, proj.pos.x);
                    if (proj.pos.y <= top_y && proj.pos.y >= blk.bottom_y) {
                        hit_stage = true;
                        break;
                    }
                }
            }
        } else if (proj.move_id == kProjMoveIdPsiFire) {
            // Transition PsiFire bolt into stationary 5-tick PsiFirePillar on landing on terrain/platforms
            bool landed_pillar = false;
            Fixed32 surf_y = proj.pos.y;
            if (proj.vel.y < Fixed32::zero()) {
                for (uint8_t pl = 0u; pl < stage.platform_count && pl < kMaxPlatforms; ++pl) {
                    const PlatformDef& plat = stage.platforms[pl];
                    if (proj.pos.x >= plat.x_min && proj.pos.x <= plat.x_max &&
                        prev_y >= plat.y && proj.pos.y <= plat.y) {
                        landed_pillar = true;
                        surf_y = plat.y;
                        break;
                    }
                }
            }
            if (!landed_pillar) {
                for (uint8_t s = 0u; s < sc; ++s) {
                    const SolidBlockDef blk = effective_solid(stage, s);
                    if (proj.pos.x >= blk.x_min && proj.pos.x <= blk.x_max) {
                        const Fixed32 top_y = sample_solid_top_y(blk, proj.pos.x);
                        if (proj.pos.y <= top_y && proj.pos.y >= blk.bottom_y) {
                            landed_pillar = true;
                            surf_y = (prev_y >= top_y - Fixed32::from_ratio(20, 100)) ? top_y : proj.pos.y;
                            break;
                        }
                    }
                }
            }
            if (landed_pillar) {
                proj.pos.y = surf_y + Fixed32::from_ratio(15, 100);
                proj.vel = Vec2::zero();
                proj.move_id = kProjMoveIdPsiFirePillar;
                proj.lifetime_frames = 28u;
                continue;
            }
        } else if (proj_is_seismic(proj) || proj_is_crescent(proj)) {
            if (proj.move_id == kProjMoveIdUltimate && proj.vel.x.raw == 0 && proj.vel.y.raw == 0) {
                // Stationary Quake crystalline spire pillar stays planted until expired
                if (expired || out_of_bounds) {
                    proj = ProjectileState{};
                }
                continue;
            }
            const Fixed32 prev_foot = prev_y - kWaveHover;
            const Fixed32 curr_foot = proj.pos.y - kWaveHover;
            bool snapped = false;
            Fixed32 best_diff = Fixed32::max_val();
            Fixed32 best_y = Fixed32::min_val();

            auto consider_surface = [&](Fixed32 surf_y) noexcept {
                const Fixed32 diff = abs(prev_foot - surf_y);
                const bool within_step = (diff <= kWaveSnapTol);
                const bool landed = (proj.vel.y <= Fixed32::zero() &&
                                     prev_foot >= surf_y && curr_foot <= surf_y);
                if (!within_step && !landed) {
                    return;
                }
                if (!snapped || diff < best_diff || (diff == best_diff && surf_y > best_y)) {
                    snapped = true;
                    best_diff = diff;
                    best_y = surf_y;
                }
            };

            for (uint8_t s = 0u; s < sc; ++s) {
                const SolidBlockDef blk = effective_solid(stage, s);
                if (proj.pos.x >= blk.x_min && proj.pos.x <= blk.x_max) {
                    consider_surface(sample_solid_top_y(blk, proj.pos.x));
                }
            }
            for (uint8_t pl = 0u; pl < stage.platform_count && pl < kMaxPlatforms; ++pl) {
                const PlatformDef& plat = stage.platforms[pl];
                if (proj.pos.x >= plat.x_min && proj.pos.x <= plat.x_max) {
                    consider_surface(plat.y);
                }
            }

            if (snapped) {
                proj.pos.y = best_y + kWaveHover;
                proj.vel.y = Fixed32::zero();
            } else {
                for (uint8_t s = 0u; s < sc; ++s) {
                    const SolidBlockDef blk = effective_solid(stage, s);
                    if (proj.pos.x >= blk.x_min && proj.pos.x <= blk.x_max) {
                        const Fixed32 top_y = sample_solid_top_y(blk, proj.pos.x);
                        if (proj.pos.y < (top_y - kWaveWallMargin) && proj.pos.y >= blk.bottom_y) {
                            hit_stage = true;
                            break;
                        }
                    }
                }
                if (!hit_stage) {
                    proj.vel.y -= kWaveGravity;
                    if (proj.vel.y < -kWaveMaxFall) {
                        proj.vel.y = -kWaveMaxFall;
                    }
                }
            }
        } else {
            for (uint8_t s = 0u; s < sc; ++s) {
                const SolidBlockDef blk = effective_solid(stage, s);
                if (proj.pos.x >= blk.x_min && proj.pos.x <= blk.x_max) {
                    const Fixed32 top_y = sample_solid_top_y(blk, proj.pos.x);
                    if (proj.pos.y <= top_y && proj.pos.y >= blk.bottom_y) {
                        hit_stage = true;
                        break;
                    }
                }
            }
        }

        if (expired || out_of_bounds || hit_stage) {
            proj = ProjectileState{};
        }
    }
}

void apply_linear_knockback_decay(FighterState& f, Fixed32 decay_per_frame) noexcept {
    if (f.knockback_vel == Vec2::zero() || decay_per_frame.raw <= 0) {
        return;
    }
    const Fixed32 mag = f.knockback_vel.length();
    if (mag <= decay_per_frame || mag.raw <= 0) {
        f.knockback_vel = Vec2::zero();
        return;
    }
    const int64_t new_mag_raw =
        static_cast<int64_t>(mag.raw) - static_cast<int64_t>(decay_per_frame.raw);
    const int64_t mag_raw = static_cast<int64_t>(mag.raw);
    f.knockback_vel.x = Fixed32::from_raw(
        detail::clamp_to_i32((static_cast<int64_t>(f.knockback_vel.x.raw) * new_mag_raw) / mag_raw));
    f.knockback_vel.y = Fixed32::from_raw(
        detail::clamp_to_i32((static_cast<int64_t>(f.knockback_vel.y.raw) * new_mag_raw) / mag_raw));
}

bool snap_grounded_to_stage(FighterState& f, const StageDef& stage) noexcept;

void clamp_fighter_out_of_solids(
    FighterState& f,
    const Vec2& prev_pos,
    const CharacterDef& def,
    const StageDef& stage) noexcept {
    const uint8_t sc = effective_solid_count(stage);
    for (int pass = 0; pass < 2; ++pass) {
        for (uint8_t s = 0u; s < sc; ++s) {
            const SolidBlockDef blk = effective_solid(stage, s);
            const Fixed32 left_wall = blk.x_min - def.ecb_half_width;
            const Fixed32 right_wall = blk.x_max + def.ecb_half_width;
            if (f.pos.x <= left_wall || f.pos.x >= right_wall) {
                continue;
            }
            const Fixed32 top_at_x = sample_solid_top_y(blk, f.pos.x);
            if (f.pos.y >= top_at_x || (f.pos.y + def.ecb_height) <= blk.bottom_y) {
                continue;
            }
            const Fixed32 prev_top = sample_solid_top_y(blk, prev_pos.x);
            if (prev_pos.y >= prev_top - Fixed32::from_ratio(5, 100) &&
                f.pos.x >= blk.x_min && f.pos.x <= blk.x_max) {
                f.pos.y = top_at_x;
            } else if (prev_pos.y + def.ecb_height <= blk.bottom_y) {
                f.pos.y = blk.bottom_y - def.ecb_height;
            } else {
                const bool exp_l = is_solid_wall_exposed(stage, s, false, f.pos.y, f.pos.y + def.ecb_height);
                const bool exp_r = is_solid_wall_exposed(stage, s, true, f.pos.y, f.pos.y + def.ecb_height);
                const Fixed32 dist_left = f.pos.x - left_wall;
                const Fixed32 dist_right = right_wall - f.pos.x;
                if (exp_l && (!exp_r || prev_pos.x <= left_wall || (prev_pos.x < right_wall && dist_left <= dist_right))) {
                    f.pos.x = left_wall;
                } else if (exp_r) {
                    f.pos.x = right_wall;
                } else {
                    const Fixed32 d_top = top_at_x - f.pos.y;
                    const Fixed32 d_bot = (f.pos.y + def.ecb_height) - blk.bottom_y;
                    if (d_bot < d_top) {
                        f.pos.y = blk.bottom_y - def.ecb_height;
                    } else {
                        f.pos.y = top_at_x;
                    }
                }
            }
        }
    }
}

void apply_hitlag_sdi(
    FighterState& f,
    const CharacterDef& def,
    const StageDef& stage,
    const PhysicsTuning& phys,
    Fixed32 sx,
    Fixed32 sy) noexcept {
    if (phys.sdi_distance <= Fixed32::zero()) {
        return;
    }
    const Fixed32 sdi_thresh = Fixed32::from_ratio(70, 100);
    const Fixed32 sdi_delta_thresh = Fixed32::from_ratio(50, 100);
    const Fixed32 prev_sx = f.prev_input.stick_x_fixed();
    const Fixed32 prev_sy = f.prev_input.stick_y_fixed();

    const bool in_zone = (abs(sx) >= sdi_thresh) || (abs(sy) >= sdi_thresh);
    if (!in_zone) {
        return;
    }
    const bool was_neutral = (abs(prev_sx) < sdi_thresh) && (abs(prev_sy) < sdi_thresh);
    const bool shifted = (abs(sx - prev_sx) >= sdi_delta_thresh) ||
                         (abs(sy - prev_sy) >= sdi_delta_thresh);
    if (!was_neutral && !shifted) {
        return;
    }

    const Vec2 stick{sx, sy};
    const Fixed32 len = stick.length();
    if (len.raw <= 0) {
        return;
    }

    const Vec2 prev_pos = f.pos;
    const int64_t dist_raw = static_cast<int64_t>(phys.sdi_distance.raw);
    const int64_t len_raw = static_cast<int64_t>(len.raw);
    f.pos.x += Fixed32::from_raw(detail::clamp_to_i32((static_cast<int64_t>(sx.raw) * dist_raw) / len_raw));
    f.pos.y += Fixed32::from_raw(detail::clamp_to_i32((static_cast<int64_t>(sy.raw) * dist_raw) / len_raw));

    const uint8_t sc = effective_solid_count(stage);
    if (f.grounded != 0u) {
        // Clamp downward SDI against both solid stage tops and supporting pass-through platforms.
        for (uint8_t s = 0u; s < sc; ++s) {
            const SolidBlockDef blk = effective_solid(stage, s);
            if (f.pos.x >= blk.x_min && f.pos.x <= blk.x_max) {
                const Fixed32 prev_top = sample_solid_top_y(blk, prev_pos.x);
                const Fixed32 curr_top = sample_solid_top_y(blk, f.pos.x);
                if (prev_pos.y >= prev_top - Fixed32::from_ratio(5, 100) && f.pos.y < curr_top) {
                    f.pos.y = curr_top;
                }
            }
        }
        for (uint8_t p = 0u; p < stage.platform_count && p < kMaxPlatforms; ++p) {
            const PlatformDef& plat = stage.platforms[p];
            if (prev_pos.y >= plat.y && f.pos.y < plat.y &&
                f.pos.x >= plat.x_min && f.pos.x <= plat.x_max) {
                f.pos.y = plat.y;
                break;
            }
        }
    }

    // Clamp against all solid stage interiors (sloped tops, ceilings, exposed side walls)
    clamp_fighter_out_of_solids(f, prev_pos, def, stage);

    if (f.grounded != 0u && !snap_grounded_to_stage(f, stage)) {
        f.grounded = 0u;
    }
}

void apply_trajectory_di(
    FighterState& f,
    const PhysicsTuning& phys,
    Fixed32 sx,
    Fixed32 sy) noexcept {
    if (phys.di_max_angle == 0u || f.knockback_vel == Vec2::zero()) {
        return;
    }
    if (abs(sx) < phys.stick_deadzone && abs(sy) < phys.stick_deadzone) {
        return;
    }

    // Canonicalize X >= 0 so mirrored left/right launches with mirrored DI are bit-exact symmetric.
    const bool neg_x = f.knockback_vel.x < Fixed32::zero();
    const Vec2 canon_kb{neg_x ? -f.knockback_vel.x : f.knockback_vel.x, f.knockback_vel.y};
    const Fixed32 canon_sx = neg_x ? -sx : sx;

    const Fixed32 kb_speed = canon_kb.length();
    if (kb_speed.raw <= 0) {
        return;
    }
    const Angle16 kb_angle = atan2_bam(canon_kb.y, canon_kb.x);
    const Fixed32 ux = cos_bam(kb_angle);
    const Fixed32 uy = sin_bam(kb_angle);
    const Fixed32 perp = clamp((ux * sy) - (uy * canon_sx), -Fixed32::one(), Fixed32::one());

    const int32_t delta = static_cast<int32_t>(
        (static_cast<int64_t>(phys.di_max_angle) * static_cast<int64_t>(perp.raw)) >> kFracBits);
    const Angle16 new_angle = static_cast<Angle16>(static_cast<int32_t>(kb_angle) + delta);

    Fixed32 new_kx = cos_bam(new_angle) * kb_speed;
    Fixed32 new_ky = sin_bam(new_angle) * kb_speed;
    if (neg_x) {
        new_kx = -new_kx;
    }
    if (f.grounded != 0u) {
        if (new_ky < Fixed32::zero()) {
            new_ky = Fixed32::zero();
        } else if (new_ky > Fixed32::zero()) {
            f.grounded = 0u;
        }
    }
    f.knockback_vel = Vec2{new_kx, new_ky};
}

bool snap_grounded_to_stage(FighterState& f, const StageDef& stage) noexcept {
    const Fixed32 plat_tol = Fixed32::from_ratio(8, 100);
    if (f.drop_through_timer == 0u) {
        for (uint8_t p = 0u; p < stage.platform_count && p < kMaxPlatforms; ++p) {
            const PlatformDef& plat = stage.platforms[p];
            if (abs(f.pos.y - plat.y) <= plat_tol &&
                f.pos.x >= plat.x_min && f.pos.x <= plat.x_max) {
                f.pos.y = plat.y;
                return true;
            }
        }
    }

    const uint8_t sc = effective_solid_count(stage);
    const Fixed32 max_step_down = Fixed32::from_ratio(65, 100);
    const Fixed32 max_step_up = Fixed32::from_ratio(55, 100);
    bool found = false;
    Fixed32 best_diff = Fixed32::max_val();
    Fixed32 best_y = f.pos.y;

    for (uint8_t s = 0u; s < sc; ++s) {
        const SolidBlockDef blk = effective_solid(stage, s);
        if (f.pos.x < blk.x_min || f.pos.x > blk.x_max) {
            continue;
        }
        const Fixed32 sy = sample_solid_top_y(blk, f.pos.x);
        if (sy < (f.pos.y - max_step_down) || sy > (f.pos.y + max_step_up)) {
            continue;
        }
        const Fixed32 diff = abs(sy - f.pos.y);
        if (!found || diff < best_diff || (diff == best_diff && sy > best_y)) {
            found = true;
            best_diff = diff;
            best_y = sy;
        }
    }
    if (found) {
        f.pos.y = best_y;
        return true;
    }
    return false;
}

void clamp_grounded_against_cliff_walls(
    FighterState& f,
    const Vec2& prev_pos,
    const CharacterDef& def,
    const StageDef& stage) noexcept {
    const uint8_t sc = effective_solid_count(stage);
    const Fixed32 step_thresh = Fixed32::from_ratio(60, 100);
    const Fixed32 edge_tol = Fixed32::from_ratio(5, 100);

    for (uint8_t s = 0u; s < sc; ++s) {
        const SolidBlockDef blk = effective_solid(stage, s);
        if ((f.pos.y + def.ecb_height) <= blk.bottom_y) {
            continue;
        }
        const Fixed32 left_wall = blk.x_min - def.ecb_half_width;
        const Fixed32 right_wall = blk.x_max + def.ecb_half_width;
        if (f.pos.x <= left_wall || f.pos.x >= right_wall) {
            continue;
        }
        if (blk.top_y_left > (prev_pos.y + step_thresh) &&
            prev_pos.x <= (left_wall + edge_tol) &&
            is_solid_wall_exposed(stage, s, false, f.pos.y, f.pos.y + def.ecb_height)) {
            f.pos.x = left_wall;
            if (f.vel.x > Fixed32::zero()) {
                f.vel.x = Fixed32::zero();
            }
            if (f.knockback_vel.x > Fixed32::zero()) {
                f.knockback_vel.x = Fixed32::zero();
            }
        } else if (blk.top_y_right > (prev_pos.y + step_thresh) &&
                   prev_pos.x >= (right_wall - edge_tol) &&
                   is_solid_wall_exposed(stage, s, true, f.pos.y, f.pos.y + def.ecb_height)) {
            f.pos.x = right_wall;
            if (f.vel.x < Fixed32::zero()) {
                f.vel.x = Fixed32::zero();
            }
            if (f.knockback_vel.x < Fixed32::zero()) {
                f.knockback_vel.x = Fixed32::zero();
            }
        }
    }
}

bool is_on_passthrough_platform(const FighterState& f, const StageDef& stage) noexcept {
    const Fixed32 plat_tol = Fixed32::from_ratio(5, 100);
    for (uint8_t p = 0u; p < stage.platform_count && p < kMaxPlatforms; ++p) {
        const PlatformDef& plat = stage.platforms[p];
        if (abs(f.pos.y - plat.y) <= plat_tol && f.pos.x >= plat.x_min && f.pos.x <= plat.x_max) {
            return true;
        }
    }
    return false;
}

void try_grab_ledge(GameState& state, std::size_t idx, const CharacterDef& def,
                    const StageDef& stage, const SimRules& rules, Fixed32 sy) noexcept {
    FighterState& f = state.fighters[idx];
    if (f.grounded != 0u || f.ledge_cooldown > 0u) {
        return;
    }
    if (sy <= -Fixed32::from_ratio(50, 100)) {
        return;
    }

    bool valid_state = false;
    if (f.action_state == ActionState::Fall) {
        valid_state = (f.vel.y <= Fixed32::from_ratio(10, 100));
    } else if (f.action_state == ActionState::Jump) {
        valid_state = (f.vel.y <= Fixed32::from_ratio(25, 100));
    } else if (f.action_state == ActionState::Attack) {
        const MoveId mid = static_cast<MoveId>(f.active_move_id);
        const MoveDef& m = effective_move_def(f, mid, rules);
        if (mid == MoveId::UpSpecial || is_recovery_up_behavior(m.special_behavior)) {
            switch (m.special_behavior) {
                case SpecialBehavior::AimableDashRise:
                    valid_state = (f.special_phase == 1u && f.state_frame >= 20u);
                    break;
                case SpecialBehavior::CommandGrabRise:
                    valid_state = (f.state_frame >= 4u);
                    break;
                case SpecialBehavior::ArcPlungeWave:
                    valid_state = (f.special_phase == 0u) ? (f.state_frame >= 4u) : (f.special_phase == 1u);
                    break;
                case SpecialBehavior::PsiRocket:
                    valid_state = (f.special_phase == 1u) ||
                                  (f.state_frame >= 12u && f.vel.y <= Fixed32::zero());
                    break;
                case SpecialBehavior::BalloonLift:
                    valid_state = (f.special_phase == 1u);
                    break;
                case SpecialBehavior::VineTether:
                    valid_state = (f.special_phase == 1u && f.state_frame >= 11u);
                    break;
                default:
                    valid_state = (f.state_frame >= 3u);
                    break;
            }
        } else if (mid == MoveId::SideSpecial) {
            valid_state = (f.state_frame >= 4u && f.vel.y <= Fixed32::from_ratio(15, 100));
        }
    }
    if (!valid_state) {
        return;
    }

    const Fixed32 face_f = Fixed32::from_int(f.facing);
    const Fixed32 fwd_cx = f.pos.x + (def.ledge_grab_offset_x * face_f);
    const Fixed32 rear_cx =
        f.pos.x - ((def.ledge_grab_offset_x * Fixed32::from_ratio(65, 100)) * face_f);
    const Fixed32 box_cy = f.pos.y + def.ledge_grab_offset_y;
    const Fixed32 offstage_margin = Fixed32::from_ratio(35, 100);

    const std::size_t ledge_n =
        stage.ledge_count > static_cast<uint8_t>(kMaxLedges)
            ? kMaxLedges
            : static_cast<std::size_t>(stage.ledge_count);
    for (std::size_t l = 0; l < ledge_n; ++l) {
        if (state.stage.ledge_occupant[l] != -1) {
            continue;
        }
        const LedgeDef& ledge = stage.ledges[l];
        const Fixed32 dy = abs(box_cy - ledge.grab_pos.y);
        if (dy > def.ledge_grab_half_h) {
            continue;
        }
        const bool on_offstage_side =
            (ledge.facing > 0) ? (f.pos.x <= ledge.grab_pos.x + offstage_margin)
                               : (f.pos.x >= ledge.grab_pos.x - offstage_margin);
        if (!on_offstage_side) {
            continue;
        }
        const bool hit_fwd = abs(fwd_cx - ledge.grab_pos.x) <= def.ledge_grab_half_w;
        const bool hit_rear = abs(rear_cx - ledge.grab_pos.x) <= def.ledge_grab_half_w;

        if (hit_fwd || hit_rear) {
            state.stage.ledge_occupant[l] = static_cast<int8_t>(idx);
            f.grabbed_ledge = static_cast<int8_t>(l);
            f.pos = ledge.grab_pos;
            f.facing = ledge.facing;
            f.vel = Vec2::zero();
            f.knockback_vel = Vec2::zero();
            f.helpless = 0u;
            f.fast_falling = 0u;
            f.hit_targets_mask = 0u;
            f.jumps_remaining = def.max_jumps;
            f.invuln_frames = 30u;
            if (f.held_item >= 0 && static_cast<std::size_t>(f.held_item) < kMaxItems &&
                state.items[static_cast<std::size_t>(f.held_item)].kind == ItemKind::DataCrate) {
                drop_held_item(state, idx, false);
            }
            set_state(f, ActionState::LedgeHang);
            return;
        }
    }
}

void on_land_surface(
    FighterState& f,
    Fixed32 surface_y,
    const CharacterDef& def,
    const SimRules& rules) noexcept {
    f.pos.y = surface_y;
    f.vel.y = Fixed32::zero();
    f.grounded = 1u;
    f.fast_falling = 0u;
    f.helpless = 0u;
    f.jumps_remaining = def.max_jumps;

    if (f.action_state == ActionState::InhaleCarry) {
        f.special_aux = static_cast<uint8_t>(f.special_aux & static_cast<uint8_t>(~0x01u));
        return;
    }

    if (f.action_state == ActionState::AirDodge) {
        // Wavedash: keep horizontal momentum, clear remaining AirDodge invuln, and enter 10f landing lag.
        f.invuln_frames = 0u;
        f.tech_window = kWavedashLandingFlag;
        set_state(f, ActionState::Landing);
        return;
    }

    if (f.action_state == ActionState::Attack) {
        const MoveId mid = static_cast<MoveId>(f.active_move_id);
        const MoveDef& m = effective_move_def(f, mid, rules);
        switch (m.special_behavior) {
            case SpecialBehavior::SplitDiveKick:
                if (f.special_phase == 1u) {
                    if (f.state_frame <= 5u) {
                        f.special_phase = 0u;
                        if (f.state_frame == 5u) {
                            f.vel.x = Fixed32::from_int(f.facing) * Fixed32::from_ratio(60, 100);
                        }
                    } else if (f.state_frame <= 24u) {
                        f.special_phase = 2u;
                        f.state_frame = 0u;
                        f.hit_targets_mask = 0u;
                        f.vel.x = Fixed32::from_int(f.facing) * Fixed32::from_ratio(24, 100);
                        f.special_flags = static_cast<uint8_t>(f.special_flags | kSpecialFlagSpecialBurst);
                    } else {
                        f.hit_targets_mask = 0u;
                        f.tech_window = 0u;
                        set_state(f, ActionState::Landing);
                    }
                }
                return;
            case SpecialBehavior::ArcPlungeWave:
                if (f.special_phase == 1u) {
                    f.special_phase = 2u;
                    f.state_frame = 0u;
                    f.hit_targets_mask = 0u;
                    f.vel = Vec2::zero();
                    f.special_flags = static_cast<uint8_t>(f.special_flags | kSpecialFlagSpecialBurst);
                }
                return;
            case SpecialBehavior::MonolithDrop:
                if (f.special_phase == 1u) {
                    f.special_phase = 2u;
                    f.state_frame = 0u;
                    f.vel = Vec2::zero();
                    f.special_flags = static_cast<uint8_t>(f.special_flags | kSpecialFlagSpecialBurst);
                }
                return;
            case SpecialBehavior::DrumSlam:
                if (f.special_phase == 1u) {
                    f.hit_targets_mask = 0u;
                    f.tech_window = 0u;
                    set_state(f, ActionState::Landing);
                }
                return;
            case SpecialBehavior::AimableDashRise:
                return;
            case SpecialBehavior::BalloonLift:
                if (f.special_phase == 1u) {
                    set_state(f, ActionState::Idle);
                }
                return;
            case SpecialBehavior::DroneRocket:
                if (f.special_phase == 1u) {
                    return;
                }
                break;
            default:
                break;
        }
        if (m.is_aerial != 0u) {
            const uint8_t tap_timer = static_cast<uint8_t>(f.tech_window & kTechTimerMask);
            const bool l_cancelled =
                (rules.physics.l_cancel_enabled != 0u &&
                 tap_timer >= 4u && tap_timer <= kLCancelArmValue);
            f.hit_targets_mask = 0u;
            f.tech_window = l_cancelled ? kLCancelledFlag : 0u;
            set_state(f, ActionState::Landing);
            return;
        }
    }
    if (f.action_state == ActionState::Jump || f.action_state == ActionState::Fall ||
        f.action_state == ActionState::LedgeDrop) {
        set_state(f, ActionState::Idle);
    }
}

[[nodiscard]] bool try_ground_tech(
    FighterState& f,
    Fixed32 surface_y,
    const CharacterDef& def,
    const PhysicsTuning& phys,
    Fixed32 sx) noexcept {
    if (f.action_state != ActionState::Hitstun ||
        phys.teching_enabled == 0u ||
        static_cast<uint8_t>(f.tech_window & kTechTimerMask) <= kTechLockoutFrames) {
        return false;
    }
    f.pos.y = surface_y;
    f.vel = Vec2::zero();
    f.knockback_vel = Vec2::zero();
    f.hitstun_frames = 0u;
    f.grounded = 1u;
    f.fast_falling = 0u;
    f.helpless = 0u;
    f.jumps_remaining = def.max_jumps;
    f.invuln_frames = 14u;
    f.active_move_id = static_cast<uint16_t>(MoveId::None);
    if (abs(sx) >= Fixed32::from_ratio(50, 100)) {
        f.tech_window = 0u;
        f.facing = sx > Fixed32::zero() ? static_cast<int8_t>(1) : static_cast<int8_t>(-1);
        set_state(f, ActionState::Roll);
    } else {
        f.tech_window = kWavedashLandingFlag;
        set_state(f, ActionState::Landing);
    }
    return true;
}

Fixed32 interpolate_crossing_x(const Vec2& prev_pos, const Vec2& pos, Fixed32 surface_y) noexcept {
    const int64_t dy_total =
        static_cast<int64_t>(prev_pos.y.raw) - static_cast<int64_t>(pos.y.raw);
    if (dy_total <= 0) {
        return pos.x;
    }
    const int64_t dy_part =
        static_cast<int64_t>(prev_pos.y.raw) - static_cast<int64_t>(surface_y.raw);
    const int64_t dx =
        static_cast<int64_t>(pos.x.raw) - static_cast<int64_t>(prev_pos.x.raw);
    return Fixed32::from_raw(
        detail::clamp_to_i32(static_cast<int64_t>(prev_pos.x.raw) + ((dx * dy_part) / dy_total)));
}

void resolve_stage_collision(
    FighterState& f,
    const Vec2& prev_pos,
    const CharacterDef& def,
    const StageDef& stage,
    const SimRules& rules,
    Fixed32 sx) noexcept {
    const Fixed32 total_vy = f.vel.y + f.knockback_vel.y;
    const Fixed32 bounce_min = Fixed32::from_ratio(15, 100);
    const Fixed32 restitution = rules.physics.hitstun_bounce_restitution;

    // 1. Pass-through platforms (highest crossed platform wins; interpolated X prevents corner misses)
    if (f.action_state != ActionState::SpitStar && f.drop_through_timer == 0u && total_vy <= Fixed32::zero()) {
        int best_plat = -1;
        Fixed32 best_y = Fixed32::min_val();
        Fixed32 best_x = f.pos.x;
        for (uint8_t p = 0u; p < stage.platform_count && p < kMaxPlatforms; ++p) {
            const PlatformDef& plat = stage.platforms[p];
            if (prev_pos.y >= plat.y && f.pos.y <= plat.y) {
                const Fixed32 x_cross = interpolate_crossing_x(prev_pos, f.pos, plat.y);
                if (x_cross >= plat.x_min && x_cross <= plat.x_max && plat.y > best_y) {
                    best_plat = static_cast<int>(p);
                    best_y = plat.y;
                    best_x = x_cross;
                }
            }
        }
        if (best_plat >= 0) {
            const PlatformDef& plat = stage.platforms[static_cast<std::size_t>(best_plat)];
            f.pos.x = clamp(best_x, plat.x_min, plat.x_max);
            if (try_ground_tech(f, plat.y, def, rules.physics, sx)) {
                return;
            }
            if (f.action_state == ActionState::Hitstun && f.knockback_vel.y < -bounce_min) {
                f.pos.y = plat.y;
                f.knockback_vel.y = -(f.knockback_vel.y * restitution);
                f.vel.y = Fixed32::zero();
                f.grounded = 0u;
                return;
            }
            on_land_surface(f, plat.y, def, rules);
            return;
        }
    }

    // 2. Solid stage sloped/flat top surfaces (highest strictly crossed solid wins)
    const uint8_t sc = effective_solid_count(stage);
    {
        int best_solid = -1;
        Fixed32 best_y = Fixed32::min_val();
        Fixed32 best_x = f.pos.x;

        for (uint8_t s = 0u; s < sc; ++s) {
            const SolidBlockDef blk = effective_solid(stage, s);
            const Fixed32 top_prev = sample_solid_top_y(blk, prev_pos.x);
            const Fixed32 top_curr = sample_solid_top_y(blk, f.pos.x);
            const bool flat = (blk.top_y_left == blk.top_y_right);

            Fixed32 x_cross = f.pos.x;
            Fixed32 surf_y = top_curr;
            bool crossed = false;

            if (total_vy <= Fixed32::zero()) {
                // Descending or horizontal: require starting at/above the surface and crossing to/below it
                const Fixed32 prev_margin = flat ? Fixed32::zero() : Fixed32::from_ratio(5, 100);
                if (prev_pos.y >= (top_prev - prev_margin) && f.pos.y <= top_curr) {
                    if (flat) {
                        x_cross = interpolate_crossing_x(prev_pos, f.pos, blk.top_y_left);
                        surf_y = blk.top_y_left;
                    } else {
                        const int64_t d0 = static_cast<int64_t>(prev_pos.y.raw) - static_cast<int64_t>(top_prev.raw);
                        const int64_t d1 = static_cast<int64_t>(f.pos.y.raw) - static_cast<int64_t>(top_curr.raw);
                        const int64_t denom = d0 - d1;
                        if (denom > 0 && d0 >= 0) {
                            const int64_t dx = static_cast<int64_t>(f.pos.x.raw) - static_cast<int64_t>(prev_pos.x.raw);
                            x_cross = Fixed32::from_raw(detail::clamp_to_i32(
                                static_cast<int64_t>(prev_pos.x.raw) + ((dx * d0) / denom)));
                        } else {
                            x_cross = f.pos.x;
                        }
                        surf_y = sample_solid_top_y(blk, x_cross);
                    }
                    // Reject false upward cliff-snap when entering horizontally from outside below the edge lip
                    const bool from_outside_below =
                        (prev_pos.x < blk.x_min && prev_pos.y < blk.top_y_left) ||
                        (prev_pos.x > blk.x_max && prev_pos.y < blk.top_y_right);
                    if (!from_outside_below && x_cross >= blk.x_min && x_cross <= blk.x_max) {
                        crossed = true;
                    }
                }
            } else if (!flat && total_vy <= Fixed32::from_ratio(5, 100)) {
                // Gentle lateral skim onto an uphill slope strictly when already inside [x_min, x_max]
                if (prev_pos.x >= blk.x_min && prev_pos.x <= blk.x_max &&
                    f.pos.x >= blk.x_min && f.pos.x <= blk.x_max &&
                    prev_pos.y >= top_prev && f.pos.y <= top_curr) {
                    x_cross = f.pos.x;
                    surf_y = top_curr;
                    crossed = true;
                }
            }

            if (crossed && surf_y > best_y) {
                best_solid = static_cast<int>(s);
                best_y = surf_y;
                best_x = x_cross;
            }
        }

        if (best_solid >= 0) {
            const SolidBlockDef blk = effective_solid(stage, static_cast<uint8_t>(best_solid));
            f.pos.x = clamp(best_x, blk.x_min, blk.x_max);
            const Fixed32 land_y = sample_solid_top_y(blk, f.pos.x);
            if (f.action_state == ActionState::SpitStar) {
                f.pos.y = land_y;
                f.vel = Vec2::zero();
                f.knockback_vel = Vec2{
                    Fixed32::from_int(f.facing) * Fixed32::from_ratio(24, 100),
                    Fixed32::from_ratio(26, 100),
                };
                f.grounded = 0u;
                f.grab_timer = 0u;
                f.hitstun_frames = 18u;
                set_state(f, ActionState::Hitstun);
                return;
            }
            if (try_ground_tech(f, land_y, def, rules.physics, sx)) {
                return;
            }
            if (f.action_state == ActionState::Hitstun) {
                if (blk.top_y_left == blk.top_y_right) {
                    if (f.knockback_vel.y < -bounce_min) {
                        f.pos.y = land_y;
                        f.knockback_vel.y = -(f.knockback_vel.y * restitution);
                        f.vel.y = Fixed32::zero();
                        f.grounded = 0u;
                        return;
                    }
                } else {
                    const Fixed32 sl = sample_solid_slope(blk);
                    const Fixed32 nlen = sqrt_fixed(Fixed32::one() + (sl * sl));
                    const Fixed32 nx = -sl / nlen;
                    const Fixed32 ny = Fixed32::one() / nlen;
                    const Fixed32 vn = (f.knockback_vel.x * nx) + (f.knockback_vel.y * ny);
                    if (vn < -bounce_min) {
                        const Fixed32 factor = (Fixed32::one() + restitution) * vn;
                        f.pos.y = land_y;
                        f.knockback_vel.x -= factor * nx;
                        f.knockback_vel.y -= factor * ny;
                        f.vel.y = Fixed32::zero();
                        f.grounded = 0u;
                        return;
                    }
                }
            }
            on_land_surface(f, land_y, def, rules);
            return;
        }
    }

    // 3. Solid stage ceilings & exposed exterior side walls (2 relaxation passes for cavern corners)
    for (int pass = 0; pass < 2; ++pass) {
        for (uint8_t s = 0u; s < sc; ++s) {
            const SolidBlockDef blk = effective_solid(stage, s);
            const Fixed32 left_wall = blk.x_min - def.ecb_half_width;
            const Fixed32 right_wall = blk.x_max + def.ecb_half_width;
            if (f.pos.x <= left_wall || f.pos.x >= right_wall) {
                continue;
            }
            const Fixed32 top_at_x = sample_solid_top_y(blk, f.pos.x);
            if (f.pos.y >= top_at_x || (f.pos.y + def.ecb_height) <= blk.bottom_y) {
                continue;
            }
            if (prev_pos.y + def.ecb_height <= blk.bottom_y) {
                f.pos.y = blk.bottom_y - def.ecb_height;
                if (f.action_state == ActionState::SpitStar) {
                    f.vel = Vec2::zero();
                    f.knockback_vel = Vec2{
                        Fixed32::from_int(f.facing) * Fixed32::from_ratio(24, 100),
                        Fixed32::from_ratio(-18, 100),
                    };
                    f.grounded = 0u;
                    f.grab_timer = 0u;
                    f.hitstun_frames = 18u;
                    set_state(f, ActionState::Hitstun);
                    return;
                }
                if (f.action_state == ActionState::Hitstun && f.knockback_vel.y > bounce_min) {
                    f.knockback_vel.y = -(f.knockback_vel.y * restitution);
                }
                if (f.vel.y > Fixed32::zero()) {
                    f.vel.y = Fixed32::zero();
                }
            } else {
                const bool exp_l = is_solid_wall_exposed(stage, s, false, f.pos.y, f.pos.y + def.ecb_height);
                const bool exp_r = is_solid_wall_exposed(stage, s, true, f.pos.y, f.pos.y + def.ecb_height);
                const Fixed32 dist_left = f.pos.x - left_wall;
                const Fixed32 dist_right = right_wall - f.pos.x;
                if (exp_l && (!exp_r || prev_pos.x <= left_wall || (prev_pos.x < right_wall && dist_left <= dist_right))) {
                    f.pos.x = left_wall;
                    if (f.action_state == ActionState::SpitStar) {
                        f.vel = Vec2::zero();
                        f.knockback_vel = Vec2{
                            -Fixed32::from_ratio(24, 100),
                            Fixed32::from_ratio(26, 100),
                        };
                        f.grounded = 0u;
                        f.grab_timer = 0u;
                        f.hitstun_frames = 18u;
                        set_state(f, ActionState::Hitstun);
                        return;
                    }
                    if (f.action_state == ActionState::Hitstun && f.knockback_vel.x > Fixed32::zero()) {
                        f.knockback_vel.x = -(f.knockback_vel.x * restitution);
                    }
                    if (f.vel.x > Fixed32::zero()) {
                        f.vel.x = Fixed32::zero();
                    }
                } else if (exp_r) {
                    f.pos.x = right_wall;
                    if (f.action_state == ActionState::SpitStar) {
                        f.vel = Vec2::zero();
                        f.knockback_vel = Vec2{
                            Fixed32::from_ratio(24, 100),
                            Fixed32::from_ratio(26, 100),
                        };
                        f.grounded = 0u;
                        f.grab_timer = 0u;
                        f.hitstun_frames = 18u;
                        set_state(f, ActionState::Hitstun);
                        return;
                    }
                    if (f.action_state == ActionState::Hitstun && f.knockback_vel.x < Fixed32::zero()) {
                        f.knockback_vel.x = -(f.knockback_vel.x * restitution);
                    }
                    if (f.vel.x < Fixed32::zero()) {
                        f.vel.x = Fixed32::zero();
                    }
                } else {
                    // Both vertical seams are shielded by adjacent solids -> push out of ceiling/floor safely
                    const Fixed32 d_bot = (f.pos.y + def.ecb_height) - blk.bottom_y;
                    const Fixed32 d_top = top_at_x - f.pos.y;
                    if (d_bot <= d_top) {
                        f.pos.y = blk.bottom_y - def.ecb_height;
                        if (f.vel.y > Fixed32::zero()) {
                            f.vel.y = Fixed32::zero();
                        }
                    } else {
                        f.pos.y = top_at_x;
                        if (f.vel.y < Fixed32::zero()) {
                            f.vel.y = Fixed32::zero();
                        }
                    }
                }
            }
        }
    }
}

void apply_ground_friction(FighterState& f, const CharacterDef& def) noexcept {
    if (f.vel.x > def.ground_friction) {
        f.vel.x -= def.ground_friction;
    } else if (f.vel.x < -def.ground_friction) {
        f.vel.x += def.ground_friction;
    } else {
        f.vel.x = Fixed32::zero();
    }
}

void apply_grounded_fluid_or_friction(
    FighterState& f,
    MoveId move_id,
    const CharacterDef& def,
    const PhysicsTuning& phys,
    Fixed32 sx,
    const SimRules& rules) noexcept {
    if (!is_fluid_grounded_move(f, move_id, rules)) {
        apply_ground_friction(f, def);
        return;
    }
    if (abs(sx) >= phys.stick_deadzone) {
        const Fixed32 max_vx = (def.walk_speed * Fixed32::from_int(30)) / Fixed32::from_int(100);
        const Fixed32 target_vx = sx * max_vx;
        const Fixed32 accel = def.ground_accel / Fixed32::from_int(2);
        if (f.vel.x < target_vx) {
            f.vel.x = min(f.vel.x + accel, target_vx);
        } else if (f.vel.x > target_vx) {
            f.vel.x = max(f.vel.x - accel, target_vx);
        }
    } else {
        const Fixed32 gentle = def.ground_friction / Fixed32::from_int(2);
        if (f.vel.x > gentle) {
            f.vel.x -= gentle;
        } else if (f.vel.x < -gentle) {
            f.vel.x += gentle;
        } else {
            f.vel.x = Fixed32::zero();
        }
    }
}

[[nodiscard]] bool support_x_bounds(
    const StageDef& stage,
    const FighterState& f,
    Fixed32& out_min,
    Fixed32& out_max) noexcept {
    const Fixed32 tol = Fixed32::from_ratio(15, 100);
    const uint8_t sc = effective_solid_count(stage);
    for (uint8_t s = 0u; s < sc; ++s) {
        const SolidBlockDef blk = effective_solid(stage, s);
        if (f.pos.x >= blk.x_min && f.pos.x <= blk.x_max &&
            abs(f.pos.y - sample_solid_top_y(blk, f.pos.x)) <= tol) {
            out_min = blk.x_min;
            out_max = blk.x_max;
            Fixed32 out_min_y = blk.top_y_left;
            Fixed32 out_max_y = blk.top_y_right;
            const Fixed32 seam_tol = Fixed32::from_ratio(8, 100);
            bool grew = true;
            while (grew) {
                grew = false;
                for (uint8_t j = 0u; j < sc; ++j) {
                    const SolidBlockDef nb = effective_solid(stage, j);
                    if (nb.x_min < out_min && abs(nb.x_max - out_min) <= seam_tol &&
                        abs(nb.top_y_right - out_min_y) <= Fixed32::from_ratio(60, 100)) {
                        out_min = nb.x_min;
                        out_min_y = nb.top_y_left;
                        grew = true;
                    }
                    if (nb.x_max > out_max && abs(nb.x_min - out_max) <= seam_tol &&
                        abs(nb.top_y_left - out_max_y) <= Fixed32::from_ratio(60, 100)) {
                        out_max = nb.x_max;
                        out_max_y = nb.top_y_right;
                        grew = true;
                    }
                }
            }
            return true;
        }
    }
    for (uint8_t p = 0u; p < stage.platform_count && p < kMaxPlatforms; ++p) {
        const PlatformDef& pl = stage.platforms[p];
        if (abs(f.pos.y - pl.y) <= tol && f.pos.x >= pl.x_min && f.pos.x <= pl.x_max) {
            out_min = pl.x_min;
            out_max = pl.x_max;
            return true;
        }
    }
    return false;
}

void apply_air_drift_and_gravity(
    FighterState& f,
    const CharacterDef& def,
    const PhysicsTuning& phys,
    Fixed32 sx,
    bool allow_drift,
    Fixed32 spd_mult = Fixed32::one()) noexcept {
    if (allow_drift && abs(sx) >= phys.stick_deadzone) {
        const Fixed32 target = sx * def.air_speed * spd_mult;
        const Fixed32 eff_accel = def.air_accel * spd_mult;
        if (f.vel.x < target) {
            f.vel.x = min(f.vel.x + eff_accel, target);
        } else if (f.vel.x > target) {
            f.vel.x = max(f.vel.x - eff_accel, target);
        }
    } else {
        if (f.vel.x > def.air_friction) {
            f.vel.x -= def.air_friction;
        } else if (f.vel.x < -def.air_friction) {
            f.vel.x += def.air_friction;
        } else {
            f.vel.x = Fixed32::zero();
        }
    }

    const Fixed32 max_fall = f.fast_falling != 0u ? def.fast_fall_speed : def.max_fall_speed;
    f.vel.y -= def.gravity;
    if (f.vel.y < -max_fall) {
        f.vel.y = -max_fall;
    }
}

}  // namespace

void release_ledge(GameState& state, std::size_t player_idx) noexcept {
    if (player_idx >= kMaxPlayers) {
        return;
    }
    FighterState& f = state.fighters[player_idx];
    if (f.grabbed_ledge >= 0 && static_cast<std::size_t>(f.grabbed_ledge) < kMaxLedges) {
        const std::size_t l = static_cast<std::size_t>(f.grabbed_ledge);
        if (state.stage.ledge_occupant[l] == static_cast<int8_t>(player_idx)) {
            state.stage.ledge_occupant[l] = -1;
        }
    }
    f.grabbed_ledge = -1;
}

void release_grab_pair(GameState& state, std::size_t player_idx, const SimRules& rules) noexcept {
    if (player_idx >= kMaxPlayers) {
        return;
    }
    FighterState& f = state.fighters[player_idx];
    const int8_t partner = f.grab_partner;
    f.grab_partner = -1;
    f.grab_timer = 0u;
    if (partner >= 0 && static_cast<std::size_t>(partner) < kMaxPlayers) {
        FighterState& other = state.fighters[static_cast<std::size_t>(partner)];
        if (other.grab_partner == static_cast<int8_t>(player_idx)) {
            other.grab_partner = -1;
            other.grab_timer = 0u;
            const StageDef& stage = rules.stage(static_cast<StageId>(state.stage.stage_id));
            if (other.action_state == ActionState::Swallowed) {
                const CharacterDef& other_def = effective_character_def(other, rules);
                other.pos = Vec2{f.pos.x, f.pos.y + Fixed32::from_ratio(135, 100)};
                clamp_fighter_out_of_solids(other, f.pos, other_def, stage);
                other.vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(38, 100)};
                other.knockback_vel = Vec2::zero();
                other.grounded = 0u;
                other.fast_falling = 0u;
                other.helpless = 0u;
                if (other.invuln_frames < 14u) {
                    other.invuln_frames = 14u;
                }
                if (other.jumps_remaining < 1u) {
                    other.jumps_remaining = 1u;
                }
                set_state(other, ActionState::Fall);
            } else {
                const bool supported = snap_grounded_to_stage(other, stage);
                other.grounded = supported ? static_cast<uint8_t>(1u) : static_cast<uint8_t>(0u);
                if (other.action_state == ActionState::Grabbed ||
                    other.action_state == ActionState::GrabHold ||
                    other.action_state == ActionState::InhaleCarry) {
                    set_state(other, supported ? ActionState::Idle : ActionState::Fall);
                }
            }
        }
    }
}

void release_grab_pair(GameState& state, std::size_t player_idx) noexcept {
    release_grab_pair(state, player_idx, default_rules());
}

void apply_external_fighter_pull(
    FighterState& tgt,
    Fixed32 dx,
    Fixed32 dy,
    const CharacterDef& def,
    const StageDef& stage) noexcept {
    const Vec2 before_pull = tgt.pos;
    tgt.pos.x += dx;
    if (tgt.grounded != 0u) {
        clamp_grounded_against_cliff_walls(tgt, before_pull, def, stage);
        if (!snap_grounded_to_stage(tgt, stage)) {
            tgt.grounded = 0u;
            if (tgt.action_state == ActionState::Idle ||
                tgt.action_state == ActionState::Walk ||
                tgt.action_state == ActionState::Run ||
                tgt.action_state == ActionState::Crouch ||
                tgt.action_state == ActionState::Roll ||
                tgt.action_state == ActionState::SpotDodge ||
                tgt.action_state == ActionState::Landing ||
                tgt.action_state == ActionState::Jumpsquat ||
                tgt.action_state == ActionState::Grab) {
                set_state(tgt, ActionState::Fall);
            }
        }
    } else {
        tgt.pos.y += dy;
        clamp_fighter_out_of_solids(tgt, before_pull, def, stage);
    }
}

bool try_trigger_ultimates(GameState& state, const FrameInputs& inputs, const SimRules& rules) noexcept {
    if (state.stage.ultimates_enabled == 0u) {
        return false;
    }
    std::array<bool, kMaxPlayers> fire{};
    std::array<bool, kMaxPlayers> refund{};
    bool any_fired = false;

    for (std::size_t i = 0u; i < kMaxPlayers; ++i) {
        const FighterState& f = state.fighters[i];
        if (f.active == 0u || f.overdrive_meter < 1000u || f.helpless != 0u || f.hitlag_frames > 0u) {
            continue;
        }
        const PlayerInput& in = inputs.players[i];
        if (in.has_button(InputButton::Shield)) {
            continue;
        }
        const bool attack_pressed = in.pressed(f.prev_input, InputButton::Attack);
        const bool special_pressed = in.pressed(f.prev_input, InputButton::Special);

        bool actionable = false;
        switch (f.action_state) {
            case ActionState::Idle:
            case ActionState::Walk:
            case ActionState::Run:
            case ActionState::Crouch:
            case ActionState::Jump:
            case ActionState::Fall:
                actionable = true;
                break;
            default:
                break;
        }
        if (actionable) {
            if (attack_pressed && special_pressed) {
                fire[i] = true;
                any_fired = true;
            }
            continue;
        }

        const bool cancel_state =
            f.action_state == ActionState::Attack ||
            f.action_state == ActionState::StrongCharge ||
            f.action_state == ActionState::Grab;
        if (cancel_state && f.state_frame <= 2u &&
            f.special_phase == 0u && f.release_charge == 0u) {
            const MoveId mid = static_cast<MoveId>(f.active_move_id);
            const bool is_throw =
                mid == MoveId::ForwardThrow || mid == MoveId::BackThrow ||
                mid == MoveId::UpThrow || mid == MoveId::DownThrow;
            if (!is_throw &&
                ((in.has_button(InputButton::Attack) && special_pressed) ||
                 (in.has_button(InputButton::Special) && attack_pressed))) {
                fire[i] = true;
                refund[i] = (f.action_state == ActionState::Attack ||
                             f.action_state == ActionState::StrongCharge) &&
                            is_prism_blade_boosted_move(mid);
                any_fired = true;
            }
        }
    }

    if (!any_fired) {
        return false;
    }
    for (std::size_t i = 0u; i < kMaxPlayers; ++i) {
        if (fire[i]) {
            start_ultimate_state(state, i, refund[i]);
        }
    }
    (void)rules;
    return true;
}

void step_super_flash(GameState& state, const SimRules& /*rules*/) noexcept {
    if (state.stage.super_flash_frames == 0u) {
        return;
    }
    --state.stage.super_flash_frames;
    const bool ending = (state.stage.super_flash_frames == 0u);
    for (std::size_t i = 0u; i < kMaxPlayers; ++i) {
        FighterState& f = state.fighters[i];
        if (f.active == 0u || f.action_state != ActionState::Ultimate || f.special_phase != 0u) {
            continue;
        }
        f.special_flags = static_cast<uint8_t>(
            f.special_flags & static_cast<uint8_t>(~kSpecialFlagSpecialBurst));
        inc_state_frame(f);
        if (f.invuln_frames > 0u) {
            --f.invuln_frames;
        }
        if (ending) {
            f.special_phase = 1u;
            f.state_frame = 0u;
        }
    }
}

void step_physics_pre_combat(GameState& state, const FrameInputs& inputs, const SimRules& rules) noexcept {
    const StageDef& stage = rules.stage(static_cast<StageId>(state.stage.stage_id));
    const PhysicsTuning& phys = rules.physics;

    // Pre-pass: deterministic Swallowed victim mash-out (runs symmetrically before InhaleCarry ticks).
    for (std::size_t i = 0; i < kMaxPlayers; ++i) {
        const FighterState& vic = state.fighters[i];
        if (vic.active == 0u || vic.action_state != ActionState::Swallowed) {
            continue;
        }
        if (vic.grab_partner < 0 || static_cast<std::size_t>(vic.grab_partner) >= kMaxPlayers) {
            continue;
        }
        FighterState& holder = state.fighters[static_cast<std::size_t>(vic.grab_partner)];
        if (holder.active == 0u || holder.action_state != ActionState::InhaleCarry ||
            holder.special_phase != 0u || holder.grab_partner != static_cast<int8_t>(i)) {
            continue;
        }
        const PlayerInput& vin = inputs.players[i];
        const uint16_t mash_mask =
            InputButton::Jump | InputButton::Attack | InputButton::Special |
            InputButton::Grab | InputButton::Shield;
        const bool btn_mash =
            ((static_cast<uint16_t>(vin.buttons & static_cast<uint16_t>(~vic.prev_input.buttons))) & mash_mask) != 0u;
        const Fixed32 tap_deadzone = Fixed32::from_ratio(25, 100);
        const bool stick_mash =
            (abs(vin.stick_x_fixed()) >= tap_deadzone && vic.flick_tap_x == 0u) ||
            (abs(vin.stick_y_fixed()) >= tap_deadzone && vic.flick_tap_y == 0u);
        if (btn_mash || stick_mash) {
            holder.grab_timer = (holder.grab_timer > 7u)
                                    ? static_cast<uint16_t>(holder.grab_timer - 7u)
                                    : static_cast<uint16_t>(0u);
            holder.special_aux = static_cast<uint8_t>((5u << 1u) | (holder.special_aux & 0x01u));
        }
    }

    std::array<bool, kMaxPlayers> skip_physics_this_tick{};

    for (std::size_t i = 0; i < kMaxPlayers; ++i) {
        FighterState& f = state.fighters[i];
        if (f.active == 0u) {
            continue;
        }
        // Fluxo swap cooldown ticks unconditionally every 2nd sim frame (even during Hitlag/Hitstun/Swallowed/Respawn/KoDelay).
        if (f.character_id == CharacterId::Fluxo && (state.frame & 1u) == 0u) {
            const uint8_t cd = fluxo_swap_cd(f);
            if (cd > 0u) {
                f.weapon_holstered = make_fluxo_state(fluxo_form(f), static_cast<uint8_t>(cd - 1u));
            }
        }
        if (skip_physics_this_tick[i]) {
            // Run the exact same pre-state per-tick timers/flags/shield regen that ran for
            // Swallowed slots with index < holder, preserving bit-identical P0/P1 slot symmetry
            // without decrementing the freshly granted release invuln_frames.
            f.special_flags = static_cast<uint8_t>(
                f.special_flags &
                static_cast<uint8_t>(~(kSpecialFlagCopyBurst | kSpecialFlagReflectBurst |
                                       kSpecialFlagArmorHit | kSpecialFlagSpecialBurst)));
            f.item_flags = static_cast<uint8_t>(
                f.item_flags & static_cast<uint8_t>(~kFighterItemPulseMask));
            if (f.overclock_frames > 0u) {
                --f.overclock_frames;
            }
            shatter_spent_prism_blade(state, f);
            const PlayerInput& in = inputs.players[i];
            update_flick_taps(f, in.stick_x_fixed(), in.stick_y_fixed());
            if (f.ledge_cooldown > 0u) {
                --f.ledge_cooldown;
            }
            if (f.drop_through_timer > 0u) {
                --f.drop_through_timer;
            }
            const uint8_t tw_t = static_cast<uint8_t>(f.tech_window & kTechTimerMask);
            if (tw_t > 0u) {
                f.tech_window = static_cast<uint8_t>(
                    (f.tech_window & static_cast<uint8_t>(~kTechTimerMask)) | (tw_t - 1u));
            }
            if (f.shield_hp < kShieldMaxHp) {
                f.shield_hp = min(kShieldMaxHp, f.shield_hp + phys.shield_regen_per_frame);
            }
            continue;
        }

        // Clear 1-tick burst event flags unconditionally before hitlag early-continue.
        f.special_flags = static_cast<uint8_t>(
            f.special_flags &
            static_cast<uint8_t>(~(kSpecialFlagCopyBurst | kSpecialFlagReflectBurst |
                                   kSpecialFlagArmorHit | kSpecialFlagSpecialBurst)));
        f.item_flags = static_cast<uint8_t>(
            f.item_flags & static_cast<uint8_t>(~kFighterItemPulseMask));
        if (f.overclock_frames > 0u) {
            --f.overclock_frames;
        }
        // Shatter any spent (0-charge) PrismBlade whenever fighter exits Attack/LedgeAttack
        // (covers landing-canceled final aerials and low-KB hit interruptions!)
        if (f.action_state != ActionState::Attack && f.action_state != ActionState::LedgeAttack) {
            shatter_spent_prism_blade(state, f);
        }
        // Leak-proof classic ledge occupancy invariant: only LedgeHang and its three getup states
        // (LedgeClimb, LedgeRoll, LedgeAttack) may hold stage.ledge_occupant.
        if (f.grabbed_ledge >= 0 &&
            f.action_state != ActionState::LedgeHang &&
            f.action_state != ActionState::LedgeClimb &&
            f.action_state != ActionState::LedgeRoll &&
            f.action_state != ActionState::LedgeAttack) {
            release_ledge(state, i);
        }
        const Fixed32 spd_mult = fighter_move_speed_mult(state, f);
        const Fixed32 jmp_mult = fighter_jump_mult(state, f);

        const CharacterDef& def = effective_character_def(f, rules);
        const PlayerInput& in = inputs.players[i];
        const Fixed32 sx = in.stick_x_fixed();
        const Fixed32 sy = in.stick_y_fixed();

        update_flick_taps(f, sx, sy);

        if (f.invuln_frames > 0u &&
            f.action_state != ActionState::KoDelay &&
            f.action_state != ActionState::Respawn) {
            --f.invuln_frames;
        }
        if (f.last_hit_timer > 0u) {
            const bool grounded_unhit =
                f.grounded != 0u &&
                f.action_state != ActionState::Hitlag &&
                f.action_state != ActionState::Hitstun;
            const uint16_t decay = grounded_unhit ? 2u : 1u;
            f.last_hit_timer = (f.last_hit_timer > decay)
                                   ? static_cast<uint16_t>(f.last_hit_timer - decay)
                                   : static_cast<uint16_t>(0u);
            if (f.last_hit_timer == 0u) {
                f.last_hit_by = -1;
                f.last_hit_move_id = 0u;
            }
        }
        if (f.ledge_cooldown > 0u) {
            --f.ledge_cooldown;
        }
        if (f.drop_through_timer > 0u) {
            --f.drop_through_timer;
        }
        const uint8_t tw_timer = static_cast<uint8_t>(f.tech_window & kTechTimerMask);
        if (tw_timer > 0u) {
            f.tech_window = static_cast<uint8_t>(
                (f.tech_window & static_cast<uint8_t>(~kTechTimerMask)) | (tw_timer - 1u));
        }

        // Hitlag freezes fighter in place until hitlag_frames expires (with SDI & exit Trajectory DI).
        if (f.hitlag_frames > 0u) {
            if (f.action_state == ActionState::Hitlag) {
                apply_hitlag_sdi(f, def, stage, phys, sx, sy);
            }
            --f.hitlag_frames;
            if (f.hitlag_frames == 0u && f.action_state == ActionState::Hitlag) {
                apply_trajectory_di(f, phys, sx, sy);
                set_state(f, ActionState::Hitstun);
            }
            continue;
        }

        // Regenerate shield HP whenever not shielding or shield-broken.
        if (f.action_state != ActionState::Shield &&
            f.action_state != ActionState::ShieldBreak &&
            f.action_state != ActionState::KoDelay &&
            f.shield_hp < kShieldMaxHp) {
            f.shield_hp = min(kShieldMaxHp, f.shield_hp + phys.shield_regen_per_frame);
        }

        Vec2 prev_pos = f.pos;
        const bool jump_pressed = in.pressed(f.prev_input, InputButton::Jump);
        const bool attack_pressed = in.pressed(f.prev_input, InputButton::Attack);
        const bool special_pressed = in.pressed(f.prev_input, InputButton::Special);
        const bool shield_pressed = in.pressed(f.prev_input, InputButton::Shield);
        const bool shield_held = in.has_button(InputButton::Shield);
        const bool grab_pressed = in.pressed(f.prev_input, InputButton::Grab);
        const bool tap_jump = wants_tap_jump(f, in, sy, phys);

        // Fresh Shield tap during Hitstun arms 10f tech window + 30f anti-mash lockout (only when timer == 0).
        // Fresh Shield tap during airborne aerial arms 7f L-Cancel window (10..4 inclusive).
        if (shield_pressed) {
            if (f.action_state == ActionState::Hitstun) {
                if ((f.tech_window & kTechTimerMask) == 0u) {
                    f.tech_window = static_cast<uint8_t>(
                        (f.tech_window & static_cast<uint8_t>(~kTechTimerMask)) | kTechArmValue);
                }
            } else if (f.action_state == ActionState::Attack && f.grounded == 0u) {
                f.tech_window = static_cast<uint8_t>(
                    (f.tech_window & static_cast<uint8_t>(~kTechTimerMask)) | kLCancelArmValue);
            }
        }

        switch (f.action_state) {
            case ActionState::KoDelay: {
                inc_state_frame(f);
                f.vel = Vec2::zero();
                f.knockback_vel = Vec2::zero();
                f.grounded = 0u;
                if (f.ko_respawn_delay > 0u) {
                    --f.ko_respawn_delay;
                }
                if (f.ko_respawn_delay == 0u) {
                    f.pos = stage.respawn_pos;
                    f.invuln_frames = kRespawnInvulnFrames;
                    set_state(f, ActionState::Respawn);
                }
                break;
            }

            case ActionState::Respawn: {
                inc_state_frame(f);
                f.vel = Vec2::zero();
                f.knockback_vel = Vec2::zero();
                const bool has_exit_input =
                    f.state_frame >= kRespawnMinWaitFrames &&
                    (abs(sx) >= phys.stick_deadzone || abs(sy) >= phys.stick_deadzone ||
                     jump_pressed || attack_pressed || special_pressed);
                if (f.state_frame >= kRespawnDurationFrames || has_exit_input) {
                    f.grounded = 0u;
                    f.invuln_frames = kRespawnInvulnFrames;
                    set_state(f, ActionState::Fall);
                }
                break;
            }

            case ActionState::Idle:
            case ActionState::Walk:
            case ActionState::Run:
            case ActionState::Crouch: {
                if ((grab_pressed || attack_pressed) && !shield_held &&
                    try_fighter_item_interact(state, i, in, rules)) {
                    apply_ground_friction(f, def);
                    break;
                }
                if (grab_pressed || (shield_held && attack_pressed)) {
                    clamp_fluid_entry_vel(f, def);
                    start_move(f, ActionState::Grab, MoveId::Grab);
                } else if (shield_held && special_pressed &&
                           sy > Fixed32::from_ratio(-50, 100) &&
                           effective_move_def(f, MoveId::NeutralSpecial, rules).special_behavior ==
                               SpecialBehavior::BlasterChargeOrMelee) {
                    f.weapon_holstered = (f.weapon_holstered == 0u) ? 1u : 0u;
                    f.special_flags = static_cast<uint8_t>(f.special_flags | kSpecialFlagSpecialBurst);
                    apply_ground_friction(f, def);
                    f.shieldstun_frames = 10u;
                    set_state(f, ActionState::Shield);
                } else if (special_pressed) {
                    const MoveId sp = select_special(f, sx, sy, phys);
                    start_special_move(f, sp, rules);
                    if (is_fluid_grounded_move(f, sp, rules)) {
                        clamp_fluid_entry_vel(f, def);
                    }
                } else if (attack_pressed) {
                    if (f.action_state == ActionState::Run && abs(sy) < Fixed32::from_ratio(25, 100)) {
                        start_move(f, ActionState::Attack, MoveId::DashAttack);
                        consume_prism_blade_swing(state, f, MoveId::DashAttack);
                    } else {
                        const MoveId atk = select_ground_attack(f, sx, sy, phys);
                        start_move(f, ActionState::Attack, atk);
                        if (is_fluid_grounded_move(f, atk, rules)) {
                            clamp_fluid_entry_vel(f, def);
                        }
                        consume_prism_blade_swing(state, f, atk);
                    }
                } else if (shield_held) {
                    apply_ground_friction(f, def);
                    set_state(f, ActionState::Shield);
                } else if (jump_pressed || tap_jump) {
                    set_state(f, ActionState::Jumpsquat);
                } else if (is_on_passthrough_platform(f, stage) &&
                           sy <= -phys.strong_stick_threshold && f.flick_tap_y >= 1u && f.flick_tap_y <= 4u) {
                    f.drop_through_timer = 10u;
                    f.grounded = 0u;
                    f.pos.y -= Fixed32::from_ratio(5, 100);
                    set_state(f, ActionState::Fall);
                } else if (sy <= -Fixed32::from_ratio(50, 100)) {
                    apply_ground_friction(f, def);
                    if (f.action_state != ActionState::Crouch) {
                        set_state(f, ActionState::Crouch);
                    } else {
                        inc_state_frame(f);
                    }
                } else if (abs(sx) >= phys.stick_deadzone) {
                    f.facing = sx > Fixed32::zero() ? static_cast<int8_t>(1) : static_cast<int8_t>(-1);
                    const bool running = abs(sx) >= Fixed32::from_ratio(70, 100);
                    const Fixed32 max_spd = (running ? def.run_speed : def.walk_speed) * spd_mult;
                    const Fixed32 eff_accel = def.ground_accel * spd_mult;
                    const Fixed32 target_vx = running ? (Fixed32::from_int(f.facing) * max_spd)
                                                      : (sx * max_spd);
                    if (f.vel.x < target_vx) {
                        f.vel.x = min(f.vel.x + eff_accel, target_vx);
                    } else if (f.vel.x > target_vx) {
                        f.vel.x = max(f.vel.x - eff_accel, target_vx);
                    }
                    const ActionState target_state = running ? ActionState::Run : ActionState::Walk;
                    if (f.action_state != target_state) {
                        set_state(f, target_state);
                    } else {
                        inc_state_frame(f);
                    }
                } else {
                    apply_ground_friction(f, def);
                    if (f.action_state != ActionState::Idle) {
                        set_state(f, ActionState::Idle);
                    } else {
                        inc_state_frame(f);
                    }
                }
                break;
            }

            case ActionState::Jumpsquat: {
                apply_ground_friction(f, def);
                // Jumpsquat jump-cancel into UpStrong or UpSpecial
                if (attack_pressed && sy >= Fixed32::from_ratio(50, 100)) {
                    start_move(f, ActionState::Attack, MoveId::UpStrong);
                    consume_prism_blade_swing(state, f, MoveId::UpStrong);
                    break;
                }
                if (special_pressed && sy >= Fixed32::from_ratio(50, 100)) {
                    start_special_move(f, MoveId::UpSpecial, rules);
                    break;
                }
                inc_state_frame(f);
                if (f.state_frame >= def.jumpsquat_frames) {
                    const bool full_hop =
                        in.has_button(InputButton::Jump) ||
                        (in.has_button(InputButton::TapJumpEnabled) && sy >= phys.strong_stick_threshold);
                    f.vel.y = (full_hop ? def.full_hop_vel : def.short_hop_vel) * jmp_mult;
                    if (abs(sx) >= phys.stick_deadzone) {
                        f.vel.x = sx * def.air_speed * spd_mult;
                    }
                    f.grounded = 0u;
                    f.fast_falling = 0u;
                    if (f.jumps_remaining > 0u) {
                        --f.jumps_remaining;
                    }
                    set_state(f, ActionState::Jump);
                }
                break;
            }

            case ActionState::Jump:
            case ActionState::Fall: {
                inc_state_frame(f);
                if (f.helpless == 0u && shield_pressed && phys.air_dodge_enabled != 0u) {
                    const Fixed32 ad_speed = Fixed32::from_ratio(62, 100);
                    const Vec2 stick{sx, sy};
                    const Fixed32 slen = stick.length();
                    if (slen >= phys.stick_deadzone && slen.raw > 0) {
                        f.vel.x = Fixed32::from_raw(
                            detail::clamp_to_i32((static_cast<int64_t>(sx.raw) * ad_speed.raw) / slen.raw));
                        f.vel.y = Fixed32::from_raw(
                            detail::clamp_to_i32((static_cast<int64_t>(sy.raw) * ad_speed.raw) / slen.raw));
                    } else {
                        f.vel = Vec2::zero();
                    }
                    f.fast_falling = 0u;
                    set_state(f, ActionState::AirDodge);
                } else if (f.helpless == 0u && special_pressed) {
                    const MoveId sp = select_special(f, sx, sy, phys);
                    start_special_move(f, sp, rules);
                    apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                    if ((f.special_flags & kSpecialFlagReflector) != 0u &&
                        f.vel.y < Fixed32::from_ratio(-5, 100)) {
                        f.vel.y = Fixed32::from_ratio(-5, 100);
                    }
                } else if (f.helpless == 0u && (grab_pressed || attack_pressed) &&
                           try_fighter_item_interact(state, i, in, rules)) {
                    apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                } else if (f.helpless == 0u && attack_pressed) {
                    const MoveId air = select_air_attack(f, sx, sy);
                    start_move(f, ActionState::Attack, air);
                    consume_prism_blade_swing(state, f, air);
                    apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                } else if (f.helpless == 0u && (jump_pressed || tap_jump) && f.jumps_remaining > 0u) {
                    --f.jumps_remaining;
                    f.vel.y = def.double_jump_vel * jmp_mult;
                    if (abs(sx) >= phys.stick_deadzone) {
                        f.vel.x = sx * def.air_speed * spd_mult;
                    }
                    f.fast_falling = 0u;
                    set_state(f, ActionState::Jump);
                } else {
                    if (f.vel.y < Fixed32::zero() && f.fast_falling == 0u &&
                        sy <= -phys.strong_stick_threshold && f.flick_tap_y >= 1u && f.flick_tap_y <= 4u) {
                        f.fast_falling = 1u;
                        f.vel.y = -def.fast_fall_speed;
                    }
                    apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                    if (f.action_state == ActionState::Jump && f.vel.y < Fixed32::zero()) {
                        set_state(f, ActionState::Fall);
                    }
                }
                break;
            }

            case ActionState::Landing: {
                apply_ground_friction(f, def);
                inc_state_frame(f);
                uint16_t lag = 4u;
                if ((f.tech_window & kWavedashLandingFlag) != 0u) {
                    lag = kWavedashLandingLag;
                } else if (f.active_move_id != static_cast<uint16_t>(MoveId::None)) {
                    const MoveId mid = static_cast<MoveId>(f.active_move_id);
                    const MoveDef& m = effective_move_def(f, mid, rules);
                    if (m.landing_lag_frames > 0u) {
                        lag = m.landing_lag_frames;
                    }
                    if ((f.tech_window & kLCancelledFlag) != 0u) {
                        lag = static_cast<uint16_t>(lag / 2u);
                        if (lag < 2u) {
                            lag = 2u;
                        }
                    }
                }
                if (f.state_frame >= lag) {
                    set_state(f, ActionState::Idle);
                }
                break;
            }

            case ActionState::AirDodge: {
                inc_state_frame(f);
                if (f.state_frame == 3u) {
                    f.invuln_frames = 16u;
                }
                f.vel.x = f.vel.x * Fixed32::from_ratio(90, 100);
                f.vel.y = f.vel.y * Fixed32::from_ratio(90, 100);
                if (f.state_frame >= kAirDodgeFrames) {
                    if (phys.air_dodge_helpless != 0u) {
                        f.helpless = 1u;
                    }
                    set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                }
                break;
            }

            case ActionState::SpotDodge: {
                apply_ground_friction(f, def);
                inc_state_frame(f);
                if (f.state_frame == 3u) {
                    f.invuln_frames = 12u;
                }
                if (f.state_frame >= kSpotDodgeFrames) {
                    set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                }
                break;
            }

            case ActionState::Shield: {
                apply_ground_friction(f, def);
                inc_state_frame(f);
                if (f.shieldstun_frames > 0u) {
                    --f.shieldstun_frames;
                } else if (f.copied_character >= 0 && special_pressed &&
                           sy <= -Fixed32::from_ratio(50, 100)) {
                    if (copy_uses_weapon_holstered(f.copied_character, rules)) {
                        f.weapon_holstered = 0u;
                    }
                    f.copied_character = -1;
                    f.special_charge = 0u;
                    f.special_flags = static_cast<uint8_t>(f.special_flags | kSpecialFlagCopyBurst);
                    set_state(f, ActionState::Idle);
                    break;
                } else if (special_pressed && sy > Fixed32::from_ratio(-50, 100) &&
                           effective_move_def(f, MoveId::NeutralSpecial, rules).special_behavior ==
                               SpecialBehavior::BlasterChargeOrMelee) {
                    f.weapon_holstered = (f.weapon_holstered == 0u) ? 1u : 0u;
                    f.special_flags = static_cast<uint8_t>(f.special_flags | kSpecialFlagSpecialBurst);
                    f.shieldstun_frames = 10u;
                    break;
                } else if (attack_pressed || grab_pressed) {
                    clamp_fluid_entry_vel(f, def);
                    start_move(f, ActionState::Grab, MoveId::Grab);
                    break;
                } else if (jump_pressed || tap_jump) {
                    set_state(f, ActionState::Jumpsquat);
                    break;
                } else if (sy <= -phys.strong_stick_threshold &&
                           f.flick_tap_y >= 1u && f.flick_tap_y <= 4u) {
                    set_state(f, ActionState::SpotDodge);
                    break;
                } else if (abs(sx) >= phys.strong_stick_threshold &&
                           f.flick_tap_x >= 1u && f.flick_tap_x <= 4u) {
                    f.facing = sx > Fixed32::zero() ? static_cast<int8_t>(1) : static_cast<int8_t>(-1);
                    set_state(f, ActionState::Roll);
                    break;
                } else if (!shield_held) {
                    set_state(f, ActionState::Idle);
                    break;
                }
                f.shield_hp -= phys.shield_drain_per_frame;
                if (f.shield_hp <= Fixed32::zero()) {
                    f.shield_hp = Fixed32::zero();
                    f.vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(45, 100)};
                    f.grounded = 0u;
                    f.shieldstun_frames = 0u;
                    drop_held_item(state, i, true);
                    set_state(f, ActionState::ShieldBreak);
                }
                break;
            }

            case ActionState::ShieldBreak: {
                inc_state_frame(f);
                if (f.grounded != 0u) {
                    apply_ground_friction(f, def);
                } else {
                    apply_air_drift_and_gravity(f, def, phys, sx, false);
                }
                if (f.state_frame >= kShieldBreakFrames) {
                    f.shield_hp = kShieldMaxHp / Fixed32::from_int(2);
                    set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                }
                break;
            }

            case ActionState::Roll: {
                inc_state_frame(f);
                if (f.state_frame == 3u) {
                    f.invuln_frames = 13u;
                }
                if (f.state_frame >= 3u && f.state_frame <= 19u) {
                    f.vel.x = Fixed32::from_int(f.facing) * Fixed32::from_ratio(22, 100);
                } else {
                    apply_ground_friction(f, def);
                }
                if (f.state_frame >= kRollFrames) {
                    f.vel.x = Fixed32::zero();
                    set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                }
                break;
            }

            case ActionState::Grab: {
                apply_grounded_fluid_or_friction(f, MoveId::Grab, def, phys, sx, rules);
                inc_state_frame(f);
                const MoveDef& m = effective_move_def(f, MoveId::Grab, rules);
                if (f.state_frame >= m.total_frames) {
                    set_state(f, ActionState::Idle);
                }
                break;
            }

            case ActionState::GrabHold: {
                apply_ground_friction(f, def);
                inc_state_frame(f);
                const bool partner_valid =
                    f.grab_partner >= 0 &&
                    static_cast<std::size_t>(f.grab_partner) < kMaxPlayers &&
                    state.fighters[static_cast<std::size_t>(f.grab_partner)].active != 0u &&
                    state.fighters[static_cast<std::size_t>(f.grab_partner)].action_state == ActionState::Grabbed;
                if (!partner_valid) {
                    release_grab_pair(state, i, rules);
                    set_state(f, ActionState::Idle);
                    break;
                }
                if (f.grab_timer > 0u) {
                    --f.grab_timer;
                }
                const Fixed32 toward = sx * Fixed32::from_int(f.facing);
                if (sy >= Fixed32::from_ratio(50, 100) && abs(sy) >= abs(sx)) {
                    start_move(f, ActionState::Attack, MoveId::UpThrow);
                } else if (sy <= -Fixed32::from_ratio(50, 100) && abs(sy) >= abs(sx)) {
                    start_move(f, ActionState::Attack, MoveId::DownThrow);
                } else if (toward >= Fixed32::from_ratio(50, 100) || attack_pressed) {
                    start_move(f, ActionState::Attack, MoveId::ForwardThrow);
                } else if (toward <= -Fixed32::from_ratio(50, 100)) {
                    start_move(f, ActionState::Attack, MoveId::BackThrow);
                } else if (f.grab_timer == 0u) {
                    release_grab_pair(state, i, rules);
                    set_state(f, ActionState::Idle);
                }
                break;
            }

            case ActionState::Grabbed: {
                inc_state_frame(f);
                const bool holder_valid =
                    f.grab_partner >= 0 &&
                    static_cast<std::size_t>(f.grab_partner) < kMaxPlayers &&
                    state.fighters[static_cast<std::size_t>(f.grab_partner)].active != 0u;
                if (!holder_valid) {
                    release_grab_pair(state, i, rules);
                    set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                    break;
                }
                const FighterState& holder = state.fighters[static_cast<std::size_t>(f.grab_partner)];
                const bool holding_state =
                    holder.action_state == ActionState::GrabHold ||
                    (holder.action_state == ActionState::Attack &&
                     (holder.active_move_id == static_cast<uint16_t>(MoveId::ForwardThrow) ||
                      holder.active_move_id == static_cast<uint16_t>(MoveId::BackThrow) ||
                      holder.active_move_id == static_cast<uint16_t>(MoveId::UpThrow) ||
                      holder.active_move_id == static_cast<uint16_t>(MoveId::DownThrow)));
                if (!holding_state) {
                    release_grab_pair(state, i, rules);
                    set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                    break;
                }
                f.pos = Vec2{
                    holder.pos.x + (Fixed32::from_ratio(85, 100) * Fixed32::from_int(holder.facing)),
                    holder.pos.y,
                };
                f.vel = Vec2::zero();
                f.knockback_vel = Vec2::zero();
                f.facing = static_cast<int8_t>(-holder.facing);
                break;
            }

            case ActionState::LedgeHang: {
                inc_state_frame(f);
                f.vel = Vec2::zero();
                f.knockback_vel = Vec2::zero();
                if (f.state_frame >= kLedgeGraceFrames &&
                    f.grabbed_ledge >= 0 && static_cast<std::size_t>(f.grabbed_ledge) < kMaxLedges) {
                    const LedgeDef& ledge = stage.ledges[static_cast<std::size_t>(f.grabbed_ledge)];
                    const Fixed32 toward = sx * Fixed32::from_int(f.facing);

                    if (attack_pressed || special_pressed) {
                        // Classic style: keep ledge_occupant held through LedgeAttack until completion or interrupt
                        f.pos = ledge.stand_pos;
                        f.grounded = 1u;
                        f.invuln_frames = 10u;
                        start_move(f, ActionState::LedgeAttack, MoveId::LedgeAttack);
                        consume_prism_blade_swing(state, f, MoveId::LedgeAttack);
                    } else if (shield_pressed || grab_pressed) {
                        // Classic style: keep ledge_occupant held through LedgeRoll until completion or interrupt
                        f.pos = ledge.stand_pos;
                        f.grounded = 1u;
                        f.invuln_frames = 16u;
                        set_state(f, ActionState::LedgeRoll);
                    } else if (toward >= phys.stick_deadzone || jump_pressed) {
                        // Classic style: keep ledge_occupant held through LedgeClimb until completion or interrupt
                        const uint16_t climb_ledge_idx = static_cast<uint16_t>(f.grabbed_ledge);
                        f.invuln_frames = 12u;
                        set_state(f, ActionState::LedgeClimb);
                        f.active_move_id = climb_ledge_idx;
                    } else if (sy <= -Fixed32::from_ratio(50, 100) || toward <= -phys.stick_deadzone) {
                        release_ledge(state, i);
                        f.pos.x = ledge.grab_pos.x -
                                  (Fixed32::from_int(f.facing) *
                                   (def.ecb_half_width + Fixed32::from_ratio(5, 100)));
                        f.pos.y = ledge.grab_pos.y - Fixed32::from_ratio(20, 100);
                        prev_pos = f.pos;
                        f.vel = Vec2{Fixed32::zero(), -def.gravity};
                        f.ledge_cooldown = 20u;
                        f.grounded = 0u;
                        set_state(f, ActionState::LedgeDrop);
                    }
                }
                break;
            }

            case ActionState::LedgeClimb: {
                inc_state_frame(f);
                const std::size_t ledge_n =
                    stage.ledge_count > static_cast<uint8_t>(kMaxLedges)
                        ? kMaxLedges
                        : static_cast<std::size_t>(stage.ledge_count);
                if (ledge_n == 0u) {
                    release_ledge(state, i);
                    f.vel = Vec2::zero();
                    f.grounded = 1u;
                    set_state(f, ActionState::Idle);
                    break;
                }
                const std::size_t li = (static_cast<std::size_t>(f.active_move_id) < ledge_n)
                                           ? static_cast<std::size_t>(f.active_move_id)
                                           : (ledge_n - 1u);
                const LedgeDef& ledge = stage.ledges[li];
                const Fixed32 t = Fixed32::from_ratio(f.state_frame, kLedgeClimbFrames);
                f.pos.x = lerp(ledge.grab_pos.x, ledge.stand_pos.x, t);
                f.pos.y = lerp(ledge.grab_pos.y, ledge.stand_pos.y, t);
                f.vel = Vec2::zero();
                if (f.state_frame >= kLedgeClimbFrames) {
                    release_ledge(state, i);
                    f.pos = ledge.stand_pos;
                    f.grounded = 1u;
                    set_state(f, ActionState::Idle);
                }
                break;
            }

            case ActionState::LedgeRoll: {
                inc_state_frame(f);
                const Fixed32 step_x =
                    Fixed32::from_ratio(35, 10) / Fixed32::from_int(kLedgeRollFrames);
                f.vel = Vec2{step_x * Fixed32::from_int(f.facing), Fixed32::zero()};
                if (f.state_frame >= kLedgeRollFrames) {
                    release_ledge(state, i);
                    f.vel = Vec2::zero();
                    f.grounded = 1u;
                    set_state(f, ActionState::Idle);
                }
                break;
            }

            case ActionState::LedgeDrop: {
                f.grounded = 0u;
                apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                set_state(f, ActionState::Fall);
                break;
            }

            case ActionState::StrongCharge: {
                inc_state_frame(f);
                apply_ground_friction(f, def);
                if (f.grounded == 0u) {
                    set_state(f, ActionState::Fall);
                    break;
                }
                if (!in.has_button(InputButton::Attack) || f.strong_charge >= 60u) {
                    f.action_state = ActionState::Attack;
                    f.state_frame = 3u;
                    break;
                }
                if (f.strong_charge < 60u) {
                    ++f.strong_charge;
                }
                break;
            }

            case ActionState::SpecialCharge: {
                inc_state_frame(f);
                if (f.grounded != 0u) {
                    apply_ground_friction(f, def);
                } else {
                    apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                }
                if (f.special_phase == 1u) {
                    if (f.special_charge < 45u) {
                        ++f.special_charge;
                    }
                    if (f.state_frame >= 1u) {
                        if (f.grounded != 0u && shield_pressed && abs(sx) >= phys.strong_stick_threshold) {
                            f.facing = sx > Fixed32::zero() ? static_cast<int8_t>(1) : static_cast<int8_t>(-1);
                            f.special_charge = 0u;
                            set_state(f, ActionState::Roll);
                            break;
                        }
                        if (shield_pressed) {
                            f.special_charge = 0u;
                            if (f.grounded != 0u) {
                                set_state(f, ActionState::Shield);
                            } else if (phys.air_dodge_enabled != 0u) {
                                const Fixed32 ad_speed = Fixed32::from_ratio(62, 100);
                                const Vec2 stick{sx, sy};
                                const Fixed32 slen = stick.length();
                                if (slen >= phys.stick_deadzone && slen.raw > 0) {
                                    f.vel.x = Fixed32::from_raw(
                                        detail::clamp_to_i32((static_cast<int64_t>(sx.raw) * ad_speed.raw) / slen.raw));
                                    f.vel.y = Fixed32::from_raw(
                                        detail::clamp_to_i32((static_cast<int64_t>(sy.raw) * ad_speed.raw) / slen.raw));
                                } else {
                                    f.vel = Vec2::zero();
                                }
                                f.fast_falling = 0u;
                                set_state(f, ActionState::AirDodge);
                            } else {
                                set_state(f, ActionState::Fall);
                            }
                            break;
                        }
                        if (jump_pressed || tap_jump) {
                            if (f.grounded != 0u) {
                                f.special_charge = 0u;
                                set_state(f, ActionState::Jumpsquat);
                                break;
                            }
                            if (f.jumps_remaining > 0u) {
                                --f.jumps_remaining;
                                f.vel.y = def.double_jump_vel;
                                if (abs(sx) >= phys.stick_deadzone) {
                                    f.vel.x = sx * def.air_speed;
                                }
                                f.fast_falling = 0u;
                                f.special_charge = 0u;
                                set_state(f, ActionState::Jump);
                                break;
                            }
                        }
                    }
                    if (!in.has_button(InputButton::Special) || f.state_frame >= 90u) {
                        f.release_charge = f.special_charge;
                        f.special_charge = 0u;
                        f.action_state = ActionState::Attack;
                        f.state_frame = 0u;
                        f.special_phase = 1u;
                    }
                    break;
                }
                if (f.special_charge < 100u) {
                    ++f.special_charge;
                }
                if (f.state_frame >= 6u && (special_pressed || attack_pressed)) {
                    f.release_charge = f.special_charge;
                    f.special_charge = 0u;
                    start_move(f, ActionState::Attack, static_cast<MoveId>(f.active_move_id));
                    break;
                }
                if (f.state_frame >= 4u) {
                    if (f.grounded != 0u && shield_pressed && abs(sx) >= phys.strong_stick_threshold) {
                        f.facing = sx > Fixed32::zero() ? static_cast<int8_t>(1) : static_cast<int8_t>(-1);
                        set_state(f, ActionState::Roll);
                        break;
                    }
                    if (shield_pressed) {
                        if (f.grounded != 0u) {
                            set_state(f, ActionState::Shield);
                        } else if (phys.air_dodge_enabled != 0u) {
                            const Fixed32 ad_speed = Fixed32::from_ratio(62, 100);
                            const Vec2 stick{sx, sy};
                            const Fixed32 slen = stick.length();
                            if (slen >= phys.stick_deadzone && slen.raw > 0) {
                                f.vel.x = Fixed32::from_raw(
                                    detail::clamp_to_i32((static_cast<int64_t>(sx.raw) * ad_speed.raw) / slen.raw));
                                f.vel.y = Fixed32::from_raw(
                                    detail::clamp_to_i32((static_cast<int64_t>(sy.raw) * ad_speed.raw) / slen.raw));
                            } else {
                                f.vel = Vec2::zero();
                            }
                            f.fast_falling = 0u;
                            set_state(f, ActionState::AirDodge);
                        } else {
                            set_state(f, ActionState::Fall);
                        }
                        break;
                    }
                    if (jump_pressed || tap_jump) {
                        if (f.grounded != 0u) {
                            set_state(f, ActionState::Jumpsquat);
                            break;
                        }
                        if (f.jumps_remaining > 0u) {
                            --f.jumps_remaining;
                            f.vel.y = def.double_jump_vel;
                            if (abs(sx) >= phys.stick_deadzone) {
                                f.vel.x = sx * def.air_speed;
                            }
                            f.fast_falling = 0u;
                            set_state(f, ActionState::Jump);
                            break;
                        }
                    }
                }
                if (f.special_charge >= 100u) {
                    set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                }
                break;
            }

            case ActionState::LedgeAttack:
            case ActionState::Attack: {
                inc_state_frame(f);
                const MoveId move_id = static_cast<MoveId>(f.active_move_id);
                const CharacterId eff_cid = effective_move_character(f, move_id, rules);
                const MoveDef& m = effective_move_def(f, move_id, rules);

                if (f.action_state == ActionState::Attack &&
                    f.grounded != 0u &&
                    f.strong_charge == 0u &&
                    f.state_frame == 2u &&
                    is_strong_move(move_id) &&
                    in.has_button(InputButton::Attack)) {
                    f.action_state = ActionState::StrongCharge;
                    f.state_frame = 0u;
                    f.strong_charge = 1u;
                    break;
                }

                if (m.special_behavior == SpecialBehavior::BlasterChargeOrMelee) {
                    f.special_flags = static_cast<uint8_t>(
                        f.special_flags & static_cast<uint8_t>(~(kSpecialFlagReflector | kSpecialFlagArmor)));
                    if (f.special_phase == 2u) {
                        const bool is_blitz = (eff_cid == CharacterId::Blitz);
                        if (is_blitz) {
                            if (f.state_frame == 3u) {
                                f.grounded = 0u;
                                f.fast_falling = 0u;
                                f.vel.x = Fixed32::from_int(f.facing) * Fixed32::from_ratio(28, 100);
                                f.vel.y = Fixed32::from_ratio(22, 100);
                            }
                        } else if (f.state_frame == 5u) {
                            f.vel.x = Fixed32::from_int(f.facing) * Fixed32::from_ratio(24, 100);
                        }
                        if (f.grounded != 0u) {
                            apply_ground_friction(f, def);
                        } else {
                            apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                        }
                        const uint16_t end_f = is_blitz ? 24u : 26u;
                        if (f.state_frame >= end_f) {
                            set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                        }
                        break;
                    }
                    if (f.special_phase == 1u) {
                        if (f.state_frame == 2u) {
                            spawn_charged_blast_projectile(state, i, eff_cid, m, f.release_charge);
                            f.special_flags = static_cast<uint8_t>(f.special_flags | kSpecialFlagSpecialBurst);
                        }
                        if (f.grounded != 0u) {
                            apply_ground_friction(f, def);
                        } else {
                            apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                        }
                        if (f.state_frame >= 16u) {
                            set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                        }
                        break;
                    }
                    if (f.state_frame == 6u && in.has_button(InputButton::Special)) {
                        f.action_state = ActionState::SpecialCharge;
                        f.state_frame = 0u;
                        f.special_phase = 1u;
                        f.special_charge = 1u;
                        break;
                    }
                }

                if (is_state_machine_special_behavior(m.special_behavior)) {
                    f.special_flags = static_cast<uint8_t>(
                        f.special_flags & static_cast<uint8_t>(~kSpecialFlagReflector));
                    switch (m.special_behavior) {
                        case SpecialBehavior::MultiHitRise: {
                            if (f.state_frame == 4u) {
                                f.grounded = 0u;
                                f.fast_falling = 0u;
                                f.vel.y = Fixed32::from_ratio(74, 100);
                                f.vel.x = (abs(sx) >= phys.stick_deadzone)
                                              ? (sx * Fixed32::from_ratio(36, 100))
                                              : (Fixed32::from_int(f.facing) * Fixed32::from_ratio(18, 100));
                            }
                            if (f.state_frame == 7u) {
                                f.hit_targets_mask = 0u;
                            }
                            if (f.grounded != 0u) {
                                apply_ground_friction(f, def);
                            } else {
                                apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                            }
                            if (f.state_frame >= 36u) {
                                if (f.grounded == 0u) {
                                    f.helpless = 1u;
                                }
                                set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                            }
                            break;
                        }
                        case SpecialBehavior::CounterRiposte: {
                            if (f.special_phase == 0u) {
                                if (f.state_frame >= 4u && f.state_frame <= 21u) {
                                    f.special_flags = static_cast<uint8_t>(
                                        f.special_flags | kSpecialFlagCounterStance);
                                } else {
                                    f.special_flags = static_cast<uint8_t>(
                                        f.special_flags & static_cast<uint8_t>(~kSpecialFlagCounterStance));
                                }
                                if (f.grounded != 0u) {
                                    apply_ground_friction(f, def);
                                } else {
                                    apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                                    if (f.state_frame <= 12u && f.vel.y < Fixed32::from_ratio(-6, 100)) {
                                        f.vel.y = Fixed32::from_ratio(-6, 100);
                                    }
                                }
                                if (f.state_frame >= 42u) {
                                    set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                                }
                            } else {
                                f.special_flags = static_cast<uint8_t>(
                                    f.special_flags & static_cast<uint8_t>(~kSpecialFlagCounterStance));
                                if (f.grounded != 0u) {
                                    apply_ground_friction(f, def);
                                } else if (f.state_frame <= 10u) {
                                    f.vel = Vec2::zero();
                                } else {
                                    apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                                }
                                if (f.state_frame >= 20u) {
                                    set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                                }
                            }
                            break;
                        }
                        case SpecialBehavior::CommandGrabRise: {
                            if (f.special_phase == 0u) {
                                if (f.state_frame == 4u) {
                                    f.grounded = 0u;
                                    f.fast_falling = 0u;
                                    f.vel.y = Fixed32::from_ratio(80, 100);
                                    f.vel.x = (abs(sx) >= phys.stick_deadzone)
                                                  ? (sx * Fixed32::from_ratio(44, 100))
                                                  : (Fixed32::from_int(f.facing) * Fixed32::from_ratio(22, 100));
                                }
                                if (f.grounded != 0u) {
                                    apply_ground_friction(f, def);
                                } else {
                                    apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                                }
                                if (f.state_frame >= 38u) {
                                    if (f.grounded == 0u) {
                                        f.helpless = 1u;
                                    }
                                    set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                                }
                            } else {
                                if (f.state_frame == 2u) {
                                    f.grounded = 0u;
                                    f.fast_falling = 0u;
                                    f.helpless = 0u;
                                    f.vel.x = Fixed32::from_int(-f.facing) * Fixed32::from_ratio(16, 100);
                                    f.vel.y = Fixed32::from_ratio(52, 100);
                                } else if (f.state_frame > 2u) {
                                    if (f.grounded != 0u) {
                                        apply_ground_friction(f, def);
                                    } else {
                                        apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                                    }
                                }
                                if (f.state_frame >= 18u) {
                                    f.helpless = 0u;
                                    set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                                }
                            }
                            break;
                        }
                        case SpecialBehavior::SplitDiveKick: {
                            if (f.special_phase == 0u) {
                                if (f.state_frame == 5u) {
                                    f.vel.x = Fixed32::from_int(f.facing) * Fixed32::from_ratio(60, 100);
                                    if (f.grounded != 0u) {
                                        f.vel.y = Fixed32::zero();
                                    }
                                }
                                if (f.grounded != 0u) {
                                    if (f.state_frame >= 18u) {
                                        apply_ground_friction(f, def);
                                    } else if (f.state_frame > 5u) {
                                        const Fixed32 half_fric = def.ground_friction / Fixed32::from_int(2);
                                        if (f.vel.x > half_fric) {
                                            f.vel.x -= half_fric;
                                        } else if (f.vel.x < -half_fric) {
                                            f.vel.x += half_fric;
                                        } else {
                                            f.vel.x = Fixed32::zero();
                                        }
                                    }
                                } else {
                                    apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                                }
                                if (f.state_frame >= 34u) {
                                    set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                                }
                            } else if (f.special_phase == 1u) {
                                if (f.state_frame < 5u) {
                                    apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                                } else if (f.state_frame <= 24u) {
                                    f.fast_falling = 0u;
                                    f.vel.x = Fixed32::from_int(f.facing) * Fixed32::from_ratio(30, 100);
                                    f.vel.y = Fixed32::from_ratio(-68, 100);
                                } else {
                                    apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                                }
                                if (f.state_frame >= 34u) {
                                    set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                                }
                            } else {
                                if (f.grounded != 0u) {
                                    apply_ground_friction(f, def);
                                } else {
                                    apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                                }
                                if (f.state_frame >= 12u) {
                                    set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                                }
                            }
                            break;
                        }
                        case SpecialBehavior::AimableDashRise: {
                            if (f.special_phase == 0u) {
                                f.vel.x = (f.vel.x * Fixed32::from_ratio(72, 100));
                                f.vel.y = (f.vel.y * Fixed32::from_ratio(72, 100));
                                if (f.state_frame >= 19u) {
                                    const Vec2 stick{sx, sy};
                                    Angle16 ang = kAngle90;
                                    if (stick.length() >= phys.stick_deadzone) {
                                        ang = atan2_bam(sy, sx);
                                        if (sx.raw > 0) {
                                            f.facing = 1;
                                        } else if (sx.raw < 0) {
                                            f.facing = -1;
                                        }
                                    }
                                    f.special_angle = ang;
                                    f.special_phase = 1u;
                                    f.hit_targets_mask = 0u;
                                    f.fast_falling = 0u;
                                    f.special_flags = static_cast<uint8_t>(
                                        f.special_flags | kSpecialFlagSpecialBurst);
                                    const Fixed32 dash_spd = Fixed32::from_ratio(66, 100);
                                    const Fixed32 vx = cos_bam(ang) * dash_spd;
                                    Fixed32 vy = sin_bam(ang) * dash_spd;
                                    if (vy > Fixed32::zero()) {
                                        f.grounded = 0u;
                                    } else if (f.grounded != 0u) {
                                        vy = Fixed32::zero();
                                    }
                                    f.vel = Vec2{vx, vy};
                                }
                            } else {
                                if (f.state_frame <= 32u) {
                                    const Fixed32 dash_spd = Fixed32::from_ratio(66, 100);
                                    const Fixed32 vx = cos_bam(f.special_angle) * dash_spd;
                                    Fixed32 vy = sin_bam(f.special_angle) * dash_spd;
                                    if (f.grounded != 0u && vy < Fixed32::zero()) {
                                        vy = Fixed32::zero();
                                    }
                                    f.vel = Vec2{vx, vy};
                                } else {
                                    f.vel.x = f.vel.x * Fixed32::from_ratio(80, 100);
                                    f.vel.y = f.vel.y * Fixed32::from_ratio(80, 100);
                                    if (f.grounded != 0u && f.vel.y < Fixed32::zero()) {
                                        f.vel.y = Fixed32::zero();
                                    }
                                }
                                if (f.state_frame >= 40u) {
                                    if (f.grounded == 0u) {
                                        f.helpless = 1u;
                                    }
                                    set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                                }
                            }
                            break;
                        }
                        case SpecialBehavior::ArcPlungeWave: {
                            if (f.special_phase == 0u) {
                                if (f.state_frame == 4u) {
                                    f.grounded = 0u;
                                    f.fast_falling = 0u;
                                    f.vel.y = Fixed32::from_ratio(72, 100);
                                    f.vel.x = (abs(sx) >= phys.stick_deadzone)
                                                  ? (sx * Fixed32::from_ratio(24, 100))
                                                  : (Fixed32::from_int(f.facing) * Fixed32::from_ratio(14, 100));
                                }
                                if (f.state_frame >= 16u) {
                                    f.special_phase = 1u;
                                    f.hit_targets_mask = 0u;
                                    f.grounded = 0u;
                                    f.fast_falling = 0u;
                                    f.vel.x = Fixed32::from_int(f.facing) * Fixed32::from_ratio(10, 100);
                                    f.vel.y = Fixed32::from_ratio(-68, 100);
                                } else if (f.grounded != 0u) {
                                    apply_ground_friction(f, def);
                                } else {
                                    apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                                }
                            } else if (f.special_phase == 1u) {
                                f.fast_falling = 0u;
                                f.vel.x = Fixed32::from_int(f.facing) * Fixed32::from_ratio(10, 100);
                                f.vel.y = Fixed32::from_ratio(-68, 100);
                                if (f.state_frame >= 44u) {
                                    if (f.grounded == 0u) {
                                        f.helpless = 1u;
                                    }
                                    set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                                }
                            } else {
                                if (f.state_frame == 1u) {
                                    spawn_special_wave(
                                        state, i, eff_cid, move_id, f.facing,
                                        Fixed32::from_ratio(85, 100), Fixed32::from_ratio(48, 100),
                                        38u, kProjFlagCrescentWave);
                                }
                                if (f.grounded != 0u) {
                                    apply_ground_friction(f, def);
                                } else {
                                    apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                                }
                                if (f.state_frame >= 14u) {
                                    f.helpless = 0u;
                                    set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                                }
                            }
                            break;
                        }
                        case SpecialBehavior::MonolithDrop: {
                            if (f.special_phase == 0u) {
                                f.vel = Vec2::zero();
                                if (f.state_frame >= 5u) {
                                    f.special_flags = static_cast<uint8_t>(
                                        f.special_flags | kSpecialFlagArmor);
                                }
                                if (f.state_frame >= 7u) {
                                    f.hit_targets_mask = 0u;
                                    f.state_frame = 0u;
                                    if (f.grounded != 0u) {
                                        f.special_phase = 2u;
                                        f.special_flags = static_cast<uint8_t>(
                                            f.special_flags | kSpecialFlagArmor | kSpecialFlagSpecialBurst);
                                    } else {
                                        f.special_phase = 1u;
                                        f.fast_falling = 0u;
                                        f.vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(-78, 100)};
                                        f.special_flags = static_cast<uint8_t>(
                                            f.special_flags | kSpecialFlagArmor);
                                    }
                                }
                            } else if (f.special_phase == 1u) {
                                f.special_flags = static_cast<uint8_t>(
                                    f.special_flags | kSpecialFlagArmor);
                                f.fast_falling = 0u;
                                f.vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(-78, 100)};
                                if ((f.state_frame >= 16u && (special_pressed || jump_pressed)) ||
                                    f.state_frame >= 42u) {
                                    f.special_phase = 3u;
                                    f.state_frame = 0u;
                                    f.special_flags = static_cast<uint8_t>(
                                        f.special_flags & static_cast<uint8_t>(~kSpecialFlagArmor));
                                }
                            } else if (f.special_phase == 2u) {
                                f.special_flags = static_cast<uint8_t>(
                                    f.special_flags | kSpecialFlagArmor);
                                f.vel = Vec2::zero();
                                if ((f.state_frame >= 14u && (special_pressed || jump_pressed)) ||
                                    f.state_frame >= 75u) {
                                    f.special_phase = 3u;
                                    f.state_frame = 0u;
                                    f.special_flags = static_cast<uint8_t>(
                                        f.special_flags & static_cast<uint8_t>(~kSpecialFlagArmor));
                                }
                            } else {
                                f.special_flags = static_cast<uint8_t>(
                                    f.special_flags & static_cast<uint8_t>(~kSpecialFlagArmor));
                                if (f.state_frame == 1u) {
                                    f.grounded = 0u;
                                    f.fast_falling = 0u;
                                    f.helpless = 0u;
                                    f.vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(42, 100)};
                                } else if (f.grounded != 0u) {
                                    apply_ground_friction(f, def);
                                } else {
                                    apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                                }
                                if (f.state_frame >= 14u) {
                                    set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                                }
                            }
                            break;
                        }
                        case SpecialBehavior::HelicopterSpin: {
                            if (f.special_aux != 0u && f.state_frame >= 4u && f.state_frame <= 10u) {
                                f.special_flags = static_cast<uint8_t>(f.special_flags | kSpecialFlagArmor);
                            } else {
                                f.special_flags = static_cast<uint8_t>(
                                    f.special_flags & static_cast<uint8_t>(~kSpecialFlagArmor));
                            }
                            if (f.state_frame == 4u) {
                                if (f.grounded == 0u) {
                                    f.fast_falling = 0u;
                                    f.vel.y = Fixed32::from_ratio(48, 100);
                                    f.vel.x = (abs(sx) >= phys.stick_deadzone)
                                                  ? (sx * Fixed32::from_ratio(36, 100))
                                                  : (Fixed32::from_int(f.facing) * Fixed32::from_ratio(28, 100));
                                } else {
                                    f.vel.x = (abs(sx) >= phys.stick_deadzone)
                                                  ? (sx * Fixed32::from_ratio(16, 100))
                                                  : (Fixed32::from_int(f.facing) * Fixed32::from_ratio(14, 100));
                                }
                            }
                            if (f.state_frame == 12u || f.state_frame == 19u) {
                                f.hit_targets_mask = 0u;
                            }
                            if (f.grounded != 0u) {
                                if (f.state_frame >= 5u && f.state_frame <= 27u && abs(sx) >= phys.stick_deadzone) {
                                    const Fixed32 target_vx = sx * Fixed32::from_ratio(16, 100);
                                    const Fixed32 accel = Fixed32::from_ratio(25, 1000);
                                    if (f.vel.x < target_vx) {
                                        f.vel.x = min(target_vx, f.vel.x + accel);
                                    } else {
                                        f.vel.x = max(target_vx, f.vel.x - accel);
                                    }
                                } else {
                                    apply_ground_friction(f, def);
                                }
                            } else if (f.state_frame >= 5u && f.state_frame <= 30u) {
                                const Fixed32 target_vx =
                                    (abs(sx) >= phys.stick_deadzone) ? (sx * Fixed32::from_ratio(34, 100)) : f.vel.x;
                                const Fixed32 accel = Fixed32::from_ratio(35, 1000);
                                if (f.vel.x < target_vx) {
                                    f.vel.x = min(target_vx, f.vel.x + accel);
                                } else {
                                    f.vel.x = max(target_vx, f.vel.x - accel);
                                }
                                const Fixed32 grav = (def.gravity * Fixed32::from_ratio(45, 100));
                                f.vel.y -= grav;
                                if (f.vel.y < -def.max_fall_speed) {
                                    f.vel.y = -def.max_fall_speed;
                                }
                            } else {
                                apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                            }
                            if (f.state_frame >= 44u) {
                                if (f.grounded == 0u) {
                                    f.helpless = 1u;
                                }
                                set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                            }
                            break;
                        }
                        case SpecialBehavior::DrumSlam: {
                            if (f.special_phase == 0u) {
                                if (f.state_frame == 8u || f.state_frame == 17u) {
                                    f.hit_targets_mask = 0u;
                                    f.special_flags = static_cast<uint8_t>(
                                        f.special_flags | kSpecialFlagSpecialBurst);
                                }
                                if (f.grounded != 0u) {
                                    apply_ground_friction(f, def);
                                } else {
                                    apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                                }
                                if (f.state_frame == 22u &&
                                    in.has_button(InputButton::Special) &&
                                    f.special_aux < 2u &&
                                    f.grounded != 0u) {
                                    ++f.special_aux;
                                    f.state_frame = 6u;
                                } else if (f.state_frame >= 32u) {
                                    set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                                }
                            } else {
                                if (f.state_frame == 6u && f.vel.y > Fixed32::from_ratio(-34, 100)) {
                                    f.vel.y = Fixed32::from_ratio(-34, 100);
                                }
                                if (f.grounded != 0u) {
                                    apply_ground_friction(f, def);
                                } else {
                                    apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                                }
                                if (f.state_frame >= 34u) {
                                    set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                                }
                            }
                            break;
                        }
                        case SpecialBehavior::ArmoredRise: {
                            if (f.state_frame >= 3u && f.state_frame <= 12u) {
                                f.special_flags = static_cast<uint8_t>(f.special_flags | kSpecialFlagArmor);
                            } else {
                                f.special_flags = static_cast<uint8_t>(
                                    f.special_flags & static_cast<uint8_t>(~kSpecialFlagArmor));
                            }
                            if (f.state_frame == 6u) {
                                f.grounded = 0u;
                                f.fast_falling = 0u;
                                f.vel.y = Fixed32::from_ratio(80, 100);
                                f.vel.x = (abs(sx) >= phys.stick_deadzone)
                                              ? (sx * Fixed32::from_ratio(22, 100))
                                              : (Fixed32::from_int(f.facing) * Fixed32::from_ratio(12, 100));
                                f.special_flags = static_cast<uint8_t>(
                                    f.special_flags | kSpecialFlagSpecialBurst);
                            }
                            if (f.state_frame == 12u) {
                                f.hit_targets_mask = 0u;
                            }
                            if (f.grounded != 0u) {
                                apply_ground_friction(f, def);
                            } else {
                                apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                            }
                            if (f.state_frame >= 40u) {
                                if (f.grounded == 0u) {
                                    f.helpless = 1u;
                                }
                                set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                            }
                            break;
                        }
                        case SpecialBehavior::CitadelAnchor: {
                            if (f.state_frame >= 5u && f.state_frame <= 14u) {
                                f.special_flags = static_cast<uint8_t>(f.special_flags | kSpecialFlagArmor);
                            } else {
                                f.special_flags = static_cast<uint8_t>(
                                    f.special_flags & static_cast<uint8_t>(~kSpecialFlagArmor));
                            }
                            if (f.state_frame == 14u) {
                                f.special_flags = static_cast<uint8_t>(
                                    f.special_flags | kSpecialFlagSpecialBurst);
                                if (f.grounded != 0u) {
                                    spawn_special_wave(
                                        state, i, eff_cid, move_id, 1,
                                        Fixed32::from_ratio(115, 100), Fixed32::from_ratio(34, 100),
                                        22u, kProjFlagSeismicWave);
                                    spawn_special_wave(
                                        state, i, eff_cid, move_id, -1,
                                        Fixed32::from_ratio(115, 100), Fixed32::from_ratio(34, 100),
                                        22u, kProjFlagSeismicWave);
                                }
                            }
                            if (f.grounded == 0u && f.state_frame >= 4u && f.state_frame <= 13u) {
                                f.fast_falling = 0u;
                                f.vel.x = f.vel.x * Fixed32::from_ratio(85, 100);
                                const Fixed32 drop = f.vel.y - Fixed32::from_ratio(6, 100);
                                f.vel.y = (drop < Fixed32::from_ratio(-46, 100))
                                              ? drop
                                              : Fixed32::from_ratio(-46, 100);
                            } else if (f.grounded != 0u) {
                                apply_ground_friction(f, def);
                            } else {
                                apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                            }
                            if (f.state_frame >= 42u) {
                                set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                            }
                            break;
                        }
                        case SpecialBehavior::PsiFlash: {
                            if (f.special_phase == 0u) {
                                const bool releasing = !in.has_button(InputButton::Special) && f.state_frame >= 10u;
                                if (!releasing && f.special_charge < 75u) {
                                    ++f.special_charge;
                                }
                                if (f.state_frame == 4u) {
                                    spawn_custom_projectile(
                                        state, i, eff_cid, kProjMoveIdPsiFlash,
                                        Vec2{f.pos.x + Fixed32::from_int(f.facing) * Fixed32::from_ratio(65, 100),
                                             f.pos.y + Fixed32::from_ratio(155, 100)},
                                        Vec2{Fixed32::from_int(f.facing) * Fixed32::from_ratio(8, 100),
                                             Fixed32::from_ratio(6, 100)},
                                        76u, 0u);
                                }
                                ProjectileState* owned_orb = nullptr;
                                for (std::size_t p = 0u; p < kMaxProjectiles; ++p) {
                                    ProjectileState& pr = state.projectiles[p];
                                    if (pr.active != 0u && pr.move_id == kProjMoveIdPsiFlash &&
                                        pr.owner == static_cast<int8_t>(i) && !proj_is_reflected(pr)) {
                                        owned_orb = &pr;
                                        break;
                                    }
                                }
                                if (owned_orb != nullptr) {
                                    if (abs(sx) >= phys.stick_deadzone) {
                                        const Fixed32 max_vx = Fixed32::from_ratio(95, 1000);
                                        const Fixed32 target_vx = sx * max_vx;
                                        const Fixed32 accel = Fixed32::from_ratio(22, 1000);
                                        if (owned_orb->vel.x < target_vx) {
                                            owned_orb->vel.x = min(owned_orb->vel.x + accel, target_vx);
                                        } else {
                                            owned_orb->vel.x = max(owned_orb->vel.x - accel, target_vx);
                                        }
                                    }
                                    owned_orb->vel.y -= Fixed32::from_ratio(22, 10000);
                                    if (owned_orb->vel.y < Fixed32::from_ratio(-25, 1000)) {
                                        owned_orb->vel.y = Fixed32::from_ratio(-25, 1000);
                                    }
                                }
                                if (f.grounded != 0u) {
                                    apply_ground_friction(f, def);
                                } else {
                                    apply_air_drift_and_gravity(f, def, phys, sx, true, Fixed32::from_ratio(45, 100));
                                }
                                const bool orb_lost = (f.state_frame >= 5u && owned_orb == nullptr);
                                if (releasing || f.state_frame >= 75u || orb_lost) {
                                    if (owned_orb != nullptr) {
                                        const uint8_t chg = (f.special_charge < 10u) ? 10u
                                                          : ((f.special_charge > 75u) ? 75u : f.special_charge);
                                        f.release_charge = chg;
                                        owned_orb->vel = Vec2::zero();
                                        owned_orb->lifetime_frames = 7u;
                                        f.special_flags = static_cast<uint8_t>(
                                            f.special_flags | kSpecialFlagSpecialBurst);
                                    } else {
                                        f.release_charge = 0u;
                                    }
                                    f.special_charge = 0u;
                                    f.special_phase = 1u;
                                    f.state_frame = 0u;
                                    f.hit_targets_mask = 0u;
                                }
                            } else {
                                if (f.grounded != 0u) {
                                    apply_ground_friction(f, def);
                                } else {
                                    apply_air_drift_and_gravity(f, def, phys, sx, true, Fixed32::from_ratio(45, 100));
                                }
                                if (f.state_frame >= 18u) {
                                    set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                                }
                            }
                            break;
                        }
                        case SpecialBehavior::PsiBurn: {
                            if (f.state_frame == 14u) {
                                const Fixed32 dir_f = Fixed32::from_int(f.facing);
                                if (f.grounded != 0u) {
                                    spawn_custom_projectile(
                                        state, i, eff_cid, kProjMoveIdPsiFire,
                                        Vec2{f.pos.x + dir_f * Fixed32::from_ratio(85, 100),
                                             f.pos.y + Fixed32::from_ratio(72, 100)},
                                        Vec2{dir_f * Fixed32::from_ratio(50, 100), Fixed32::zero()},
                                        50u, 0u);
                                } else {
                                    const Fixed32 spd = Fixed32::from_ratio(52, 100);
                                    const Angle16 ang = degrees_to_bam(28);
                                    spawn_custom_projectile(
                                        state, i, eff_cid, kProjMoveIdPsiFire,
                                        Vec2{f.pos.x + dir_f * Fixed32::from_ratio(80, 100),
                                             f.pos.y + Fixed32::from_ratio(90, 100)},
                                        Vec2{dir_f * cos_bam(ang) * spd, -sin_bam(ang) * spd},
                                        50u, 0u);
                                }
                            }
                            if (f.grounded != 0u) {
                                apply_ground_friction(f, def);
                            } else {
                                apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                            }
                            if (f.state_frame >= 38u) {
                                set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                            }
                            break;
                        }
                        case SpecialBehavior::PsiRocket: {
                            if (f.special_phase == 0u) {
                                if (f.state_frame == 4u) {
                                    f.special_angle = kAngle90;
                                    spawn_custom_projectile(
                                        state, i, eff_cid, kProjMoveIdPsiThunder,
                                        Vec2{f.pos.x, f.pos.y + Fixed32::from_ratio(185, 100)},
                                        Vec2{Fixed32::zero(), Fixed32::from_ratio(42, 100)},
                                        70u, 0u);
                                }
                                ProjectileState* owned_th = nullptr;
                                for (std::size_t p = 0u; p < kMaxProjectiles; ++p) {
                                    ProjectileState& pr = state.projectiles[p];
                                    if (pr.active != 0u && pr.move_id == kProjMoveIdPsiThunder &&
                                        pr.owner == static_cast<int8_t>(i) && !proj_is_reflected(pr)) {
                                        owned_th = &pr;
                                        break;
                                    }
                                }
                                if (owned_th != nullptr && f.state_frame >= 4u) {
                                    const Vec2 stick{sx, sy};
                                    if (stick.length() >= phys.stick_deadzone) {
                                        const Angle16 target_ang = atan2_bam(sy, sx);
                                        const int32_t diff = static_cast<int32_t>(
                                            static_cast<int16_t>(target_ang - f.special_angle));
                                        const int32_t max_turn = static_cast<int32_t>(degrees_to_bam(12));
                                        const int32_t step = (diff > max_turn) ? max_turn
                                                           : ((diff < -max_turn) ? -max_turn : diff);
                                        f.special_angle = static_cast<Angle16>(
                                            static_cast<int32_t>(f.special_angle) + step);
                                    }
                                    const Fixed32 spd = Fixed32::from_ratio(42, 100);
                                    owned_th->vel = Vec2{cos_bam(f.special_angle) * spd,
                                                         sin_bam(f.special_angle) * spd};
                                }
                                if (f.grounded != 0u) {
                                    apply_ground_friction(f, def);
                                } else {
                                    // Hover gravity (25% of Esper gravity) + gentle vertical velocity arrest
                                    if (abs(sx) >= phys.stick_deadzone) {
                                        const Fixed32 drift = sx * (def.air_speed / Fixed32::from_int(4));
                                        const Fixed32 accel = def.air_accel / Fixed32::from_int(4);
                                        if (f.vel.x < drift) {
                                            f.vel.x = min(f.vel.x + accel, drift);
                                        } else {
                                            f.vel.x = max(f.vel.x - accel, drift);
                                        }
                                    } else {
                                        f.vel.x = f.vel.x * Fixed32::from_ratio(85, 100);
                                    }
                                    if (f.vel.y < Fixed32::zero()) {
                                        f.vel.y = f.vel.y * Fixed32::from_ratio(82, 100);
                                    }
                                    f.vel.y -= def.gravity / Fixed32::from_int(4);
                                    const Fixed32 hover_max_fall = Fixed32::from_ratio(-10, 100);
                                    if (f.vel.y < hover_max_fall) {
                                        f.vel.y = hover_max_fall;
                                    }
                                }
                                const bool orb_gone = (f.state_frame >= 5u && owned_th == nullptr);
                                if (orb_gone || f.state_frame >= 74u) {
                                    if (f.grounded == 0u) {
                                        f.helpless = 1u;
                                    }
                                    set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                                }
                            } else {
                                // Phase 1: Psi Rocket Launch (22f total, decays smoothly after frame 8)
                                if (f.state_frame > 8u) {
                                    f.vel.x = f.vel.x * Fixed32::from_ratio(85, 100);
                                    f.vel.y = f.vel.y * Fixed32::from_ratio(85, 100);
                                }
                                if (f.state_frame >= 22u) {
                                    if (f.grounded == 0u) {
                                        f.helpless = 1u;
                                    }
                                    set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                                }
                            }
                            break;
                        }
                        case SpecialBehavior::PsiMagnet: {
                            if (f.special_phase == 0u) {
                                if (f.grounded != 0u) {
                                    apply_ground_friction(f, def);
                                } else {
                                    apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                                    if (f.state_frame >= 1u && f.state_frame <= 14u &&
                                        f.vel.y < Fixed32::from_ratio(-5, 100)) {
                                        f.vel.y = Fixed32::from_ratio(-5, 100);
                                    }
                                }
                                if ((!in.has_button(InputButton::Special) && f.state_frame >= 10u) ||
                                    f.state_frame >= 120u) {
                                    f.special_phase = 1u;
                                    f.state_frame = 0u;
                                    f.hit_targets_mask = 0u;
                                    f.special_flags = static_cast<uint8_t>(
                                        f.special_flags | kSpecialFlagSpecialBurst);
                                }
                            } else {
                                if (f.grounded != 0u) {
                                    apply_ground_friction(f, def);
                                } else {
                                    apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                                }
                                if (f.state_frame >= 10u) {
                                    set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                                }
                            }
                            break;
                        }
                        case SpecialBehavior::PocketVault: {
                            const Fixed32 dir_f = Fixed32::from_int(f.facing);
                            if (f.grounded != 0u) {
                                apply_ground_friction(f, def);
                            } else {
                                apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                            }
                            if (f.special_phase == 2u) {
                                // Loaded release cast (26f total; releases on frame 8)
                                if (f.state_frame == 8u && f.weapon_holstered != 0u) {
                                    const uint8_t val = f.weapon_holstered;
                                    if ((val & 0x80u) != 0u) {
                                        const uint8_t cls = static_cast<uint8_t>(val & 0x07u);
                                        const Fixed32 shot_spd = (cls == 6u) ? Fixed32::from_ratio(16, 100)
                                                               : (cls == 5u) ? Fixed32::from_ratio(26, 100)
                                                                             : Fixed32::from_ratio(66, 100);
                                        const Vec2 shot_vel = (cls == 6u)
                                                                  ? Vec2{dir_f * shot_spd, Fixed32::from_ratio(-4, 100)}
                                                                  : Vec2{dir_f * shot_spd, Fixed32::zero()};
                                        const uint16_t life = (cls == 5u) ? 110u : (cls == 6u) ? 70u : 85u;
                                        if (spawn_custom_projectile(
                                                state, i, eff_cid, kProjMoveIdPocketShot,
                                                Vec2{f.pos.x + dir_f * Fixed32::from_ratio(72, 100),
                                                     f.pos.y + Fixed32::from_ratio(cls == 6u ? 55 : 100, 100)},
                                                shot_vel, life, static_cast<uint8_t>(cls << 1u)) >= 0) {
                                            f.weapon_holstered = 0u;
                                            f.special_flags = static_cast<uint8_t>(
                                                f.special_flags | kSpecialFlagSpecialBurst);
                                        }
                                    } else if (val < static_cast<uint8_t>(kItemKindCount)) {
                                        if (try_release_pocketed_item(
                                                state, i, static_cast<ItemKind>(val), stage)) {
                                            f.weapon_holstered = 0u;
                                            f.special_flags = static_cast<uint8_t>(
                                                f.special_flags | kSpecialFlagSpecialBurst);
                                        }
                                    }
                                }
                                if (f.state_frame >= 26u) {
                                    set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                                }
                            } else {
                                // Empty snatch (28f total; invuln frames 4..13; snatch frames 5..14)
                                if (f.state_frame >= 4u && f.state_frame <= 13u) {
                                    if (f.invuln_frames < 1u) {
                                        f.invuln_frames = 1u;
                                    }
                                }
                                if (f.special_phase == 0u &&
                                    f.state_frame >= 5u && f.state_frame <= 14u) {
                                    const Vec2 center{
                                        f.pos.x + dir_f * Fixed32::from_ratio(75, 100),
                                        f.pos.y + Fixed32::from_ratio(95, 100),
                                    };
                                    const uint64_t r_raw = static_cast<uint64_t>(
                                        Fixed32::from_ratio(185, 100).raw) >> 2;
                                    const uint64_t max_d2 = r_raw * r_raw;

                                    int best_p = -1;
                                    uint64_t best_pd2 = UINT64_MAX;
                                    for (std::size_t p = 0u; p < kMaxProjectiles; ++p) {
                                        const ProjectileState& pr = state.projectiles[p];
                                        if (!is_civic_pocketable_proj(pr, static_cast<int8_t>(i))) {
                                            continue;
                                        }
                                        const uint64_t d2 = phys_dist_sq_2d(center, pr.pos);
                                        if (d2 <= max_d2 && (best_p < 0 || d2 < best_pd2)) {
                                            best_p = static_cast<int>(p);
                                            best_pd2 = d2;
                                        }
                                    }
                                    if (best_p >= 0) {
                                        ProjectileState& pr = state.projectiles[static_cast<std::size_t>(best_p)];
                                        const uint8_t cls = classify_pocket_projectile(pr);
                                        f.weapon_holstered = static_cast<uint8_t>(0x80u | (cls & 0x07u));
                                        pr = ProjectileState{};
                                        f.special_flags = static_cast<uint8_t>(
                                            f.special_flags | kSpecialFlagReflectBurst);
                                        f.special_phase = 1u;
                                    } else {
                                        int best_it = -1;
                                        uint64_t best_id2 = UINT64_MAX;
                                        for (std::size_t s = 0u; s < kMaxItems; ++s) {
                                            const ItemState& it = state.items[s];
                                            if (it.kind == ItemKind::None ||
                                                static_cast<std::size_t>(it.kind) >= kItemKindCount) {
                                                continue;
                                            }
                                            const bool valid_phase =
                                                (it.phase == ItemPhase::Grounded ||
                                                 it.phase == ItemPhase::Falling ||
                                                 it.phase == ItemPhase::Thrown ||
                                                 (it.phase == ItemPhase::Armed &&
                                                  (it.kind == ItemKind::PulseMine ||
                                                   it.kind == ItemKind::VoidBomb ||
                                                   it.kind == ItemKind::SingularityCore)));
                                            if (!valid_phase) {
                                                continue;
                                            }
                                            const uint64_t d2 = phys_dist_sq_2d(center, it.pos);
                                            if (d2 <= max_d2 && (best_it < 0 || d2 < best_id2)) {
                                                best_it = static_cast<int>(s);
                                                best_id2 = d2;
                                            }
                                        }
                                        if (best_it >= 0) {
                                            ItemState& it = state.items[static_cast<std::size_t>(best_it)];
                                            f.weapon_holstered = static_cast<uint8_t>(it.kind);
                                            it = ItemState{};
                                            f.special_flags = static_cast<uint8_t>(
                                                f.special_flags | kSpecialFlagCopyBurst);
                                            f.special_phase = 1u;
                                        }
                                    }
                                }
                                if (f.state_frame >= 28u) {
                                    set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                                }
                            }
                            break;
                        }
                        case SpecialBehavior::DroneRocket: {
                            const Fixed32 dir_f = Fixed32::from_int(f.facing);
                            auto find_owned_rocket = [&]() noexcept -> ProjectileState* {
                                for (std::size_t p = 0u; p < kMaxProjectiles; ++p) {
                                    ProjectileState& pr = state.projectiles[p];
                                    if (pr.active != 0u && pr.move_id == kProjMoveIdDroneRocket &&
                                        pr.owner == static_cast<int8_t>(i)) {
                                        return &pr;
                                    }
                                }
                                return nullptr;
                            };
                            if (f.special_phase == 0u && f.state_frame == 1u &&
                                find_owned_rocket() != nullptr) {
                                f.special_phase = 2u;  // Dry-fire wobble (max 1 cap)
                            }
                            if (f.special_phase == 2u) {
                                if (f.grounded != 0u) {
                                    apply_ground_friction(f, def);
                                } else {
                                    apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                                }
                                if (f.state_frame >= 16u) {
                                    set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                                }
                            } else if (f.special_phase == 1u) {
                                ProjectileState* rocket = find_owned_rocket();
                                if (rocket == nullptr || !proj_rocket_is_ridden(*rocket)) {
                                    set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                                    break;
                                }
                                if (jump_pressed) {
                                    const Fixed32 rvx = rocket->vel.x;
                                    rocket->flags = static_cast<uint8_t>(
                                        rocket->flags & static_cast<uint8_t>(~kProjFlagRocketRidden));
                                    f.vel = Vec2{rvx * Fixed32::from_ratio(65, 100),
                                                 Fixed32::from_ratio(44, 100)};
                                    f.grounded = 0u;
                                    f.fast_falling = 0u;
                                    set_state(f, ActionState::Jump);
                                    break;
                                }
                                // Actual position & velocity sync runs right after step_projectiles
                                f.vel = Vec2::zero();
                                f.grounded = 0u;
                            } else {
                                if (f.grounded != 0u) {
                                    apply_ground_friction(f, def);
                                } else {
                                    f.vel.x = f.vel.x * Fixed32::from_ratio(88, 100);
                                    f.vel.y = f.vel.y * Fixed32::from_ratio(88, 100);
                                }
                                if (f.state_frame == 12u) {
                                    if (find_owned_rocket() != nullptr) {
                                        f.special_phase = 2u;
                                    } else {
                                        const bool riding = in.has_button(InputButton::Special);
                                        const uint8_t lf = riding ? kProjFlagRocketRidden : 0u;
                                        const int8_t slot = spawn_custom_projectile(
                                            state, i, eff_cid, kProjMoveIdDroneRocket,
                                            Vec2{f.pos.x + dir_f * Fixed32::from_ratio(78, 100),
                                                 f.pos.y + Fixed32::from_ratio(90, 100)},
                                            Vec2{dir_f * Fixed32::from_ratio(22, 100), Fixed32::zero()},
                                            110u, lf);
                                        f.special_flags = static_cast<uint8_t>(
                                            f.special_flags | kSpecialFlagSpecialBurst);
                                        if (riding && slot >= 0) {
                                            f.special_phase = 1u;
                                            f.grounded = 0u;
                                            f.fast_falling = 0u;
                                            f.vel = Vec2::zero();
                                        }
                                    }
                                }
                                if (f.special_phase == 0u && f.state_frame >= 32u) {
                                    set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                                }
                            }
                            break;
                        }
                        case SpecialBehavior::BalloonLift: {
                            if (f.special_phase == 0u) {
                                if (f.grounded == 0u) {
                                    if (f.vel.y < Fixed32::zero()) {
                                        f.vel.y = f.vel.y * Fixed32::from_ratio(78, 100);
                                    }
                                    apply_air_drift_and_gravity(f, def, phys, sx, true, Fixed32::from_ratio(50, 100));
                                } else {
                                    apply_ground_friction(f, def);
                                }
                                if (f.state_frame == 8u) {
                                    f.special_aux = 2u;
                                    f.special_phase = 1u;
                                    f.grounded = 0u;
                                    f.fast_falling = 0u;
                                    f.vel.y = Fixed32::from_ratio(8, 100);
                                    f.special_flags = static_cast<uint8_t>(
                                        f.special_flags | kSpecialFlagSpecialBurst);
                                }
                            } else {
                                if (f.special_aux == 0u || f.state_frame >= 143u || shield_pressed) {
                                    f.helpless = 1u;
                                    set_state(f, ActionState::Fall);
                                    break;
                                }
                                const bool two_balloons = (f.special_aux >= 2u);
                                const Fixed32 max_hx = two_balloons ? Fixed32::from_ratio(24, 100)
                                                                    : Fixed32::from_ratio(17, 100);
                                const Fixed32 h_accel = Fixed32::from_ratio(28, 1000);
                                const Fixed32 h_fric = Fixed32::from_ratio(14, 1000);
                                if (abs(sx) >= phys.stick_deadzone) {
                                    const Fixed32 target_vx = sx * max_hx;
                                    if (f.vel.x < target_vx) {
                                        f.vel.x = min(f.vel.x + h_accel, target_vx);
                                    } else {
                                        f.vel.x = max(f.vel.x - h_accel, target_vx);
                                    }
                                    f.facing = (sx > Fixed32::zero()) ? static_cast<int8_t>(1)
                                                                      : static_cast<int8_t>(-1);
                                } else if (f.vel.x > Fixed32::zero()) {
                                    f.vel.x = max(Fixed32::zero(), f.vel.x - h_fric);
                                } else if (f.vel.x < Fixed32::zero()) {
                                    f.vel.x = min(Fixed32::zero(), f.vel.x + h_fric);
                                }

                                const bool thrust = (sy > Fixed32::from_ratio(25, 100)) ||
                                                    in.has_button(InputButton::Jump) ||
                                                    in.has_button(InputButton::Special);
                                if (thrust) {
                                    const Fixed32 acc_y = two_balloons ? Fixed32::from_ratio(22, 1000)
                                                                       : Fixed32::from_ratio(14, 1000);
                                    const Fixed32 max_up = two_balloons ? Fixed32::from_ratio(26, 100)
                                                                        : Fixed32::from_ratio(16, 100);
                                    f.vel.y = min(f.vel.y + acc_y, max_up);
                                } else {
                                    f.vel.y = max(f.vel.y - Fixed32::from_ratio(10, 1000),
                                                  Fixed32::from_ratio(-10, 100));
                                }
                            }
                            break;
                        }
                        case SpecialBehavior::HoloTree: {
                            const Fixed32 dir_f = Fixed32::from_int(f.facing);
                            auto find_owned_tree = [&]() noexcept -> ProjectileState* {
                                for (std::size_t p = 0u; p < kMaxProjectiles; ++p) {
                                    ProjectileState& pr = state.projectiles[p];
                                    if (pr.active != 0u && pr.owner == static_cast<int8_t>(i) &&
                                        (pr.move_id == kProjMoveIdHoloTreeSeed ||
                                         pr.move_id == kProjMoveIdHoloTree ||
                                         pr.move_id == kProjMoveIdHoloTreeFall)) {
                                        return &pr;
                                    }
                                }
                                return nullptr;
                            };
                            if (f.state_frame == 1u) {
                                ProjectileState* t = find_owned_tree();
                                if (t != nullptr && t->move_id == kProjMoveIdHoloTreeFall) {
                                    f.special_phase = 3u;
                                    f.special_aux = 0u;  // 14f dry whiff
                                } else if (t != nullptr && t->move_id == kProjMoveIdHoloTree) {
                                    f.special_phase = 2u;  // Laser Hatchet (28f)
                                    f.special_aux = 0u;
                                } else if (t != nullptr && t->move_id == kProjMoveIdHoloTreeSeed) {
                                    f.special_phase = 1u;  // Water/Charge Spray (30f)
                                    f.special_aux = 0u;
                                } else if (f.grounded != 0u) {
                                    f.special_phase = 0u;  // Plant (28f)
                                    f.special_aux = 0u;
                                } else {
                                    f.special_phase = 3u;
                                    f.special_aux = 1u;  // 16f airborne whiff
                                }
                            }
                            if (f.grounded != 0u) {
                                apply_ground_friction(f, def);
                            } else {
                                apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                            }
                            if (f.special_phase == 3u) {
                                const uint16_t end_f = (f.special_aux != 0u) ? 16u : 14u;
                                if (f.state_frame >= end_f) {
                                    set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                                }
                            } else if (f.special_phase == 0u) {
                                if (f.state_frame == 10u && find_owned_tree() == nullptr) {
                                    Fixed32 seed_x = f.pos.x + dir_f * Fixed32::from_ratio(115, 100);
                                    Fixed32 seed_y = f.pos.y;
                                    if (!find_holo_tree_surface(stage, seed_x, f.pos.y, seed_y)) {
                                        seed_x = f.pos.x;
                                        (void)find_holo_tree_surface(stage, seed_x, f.pos.y, seed_y);
                                    }
                                    spawn_custom_projectile(
                                        state, i, eff_cid, kProjMoveIdHoloTreeSeed,
                                        Vec2{seed_x, seed_y}, Vec2::zero(), 720u, 0u);
                                    f.special_flags = static_cast<uint8_t>(
                                        f.special_flags | kSpecialFlagSpecialBurst);
                                }
                                if (f.state_frame >= 28u) {
                                    set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                                }
                            } else if (f.special_phase == 1u) {
                                if (f.state_frame >= 7u && f.state_frame <= 20u) {
                                    const Fixed32 max_r = Fixed32::from_ratio(280, 100);
                                    for (std::size_t d = 0u; d < kMaxPlayers; ++d) {
                                        if (d == i || state.fighters[d].active == 0u) {
                                            continue;
                                        }
                                        FighterState& tgt = state.fighters[d];
                                        if (tgt.invuln_frames > 0u ||
                                            tgt.action_state == ActionState::Respawn ||
                                            tgt.action_state == ActionState::KoDelay ||
                                            tgt.action_state == ActionState::LedgeHang ||
                                            tgt.action_state == ActionState::Swallowed) {
                                            continue;
                                        }
                                        const Fixed32 dx_fwd = (tgt.pos.x - f.pos.x) * dir_f;
                                        const Fixed32 dy = abs(tgt.pos.y - f.pos.y);
                                        if (dx_fwd > Fixed32::zero() && dx_fwd <= max_r &&
                                            dy <= Fixed32::from_ratio(140, 100)) {
                                            apply_external_fighter_pull(
                                                tgt, dir_f * Fixed32::from_ratio(45, 1000),
                                                Fixed32::zero(),
                                                effective_character_def(tgt, rules), stage);
                                        }
                                    }
                                    ProjectileState* t = find_owned_tree();
                                    if (t != nullptr && t->move_id == kProjMoveIdHoloTreeSeed) {
                                        const Fixed32 dx_fwd = (t->pos.x - f.pos.x) * dir_f;
                                        const Fixed32 dy = abs(t->pos.y - f.pos.y);
                                        if (dx_fwd >= -Fixed32::from_ratio(25, 100) && dx_fwd <= max_r &&
                                            dy <= Fixed32::from_ratio(120, 100)) {
                                            t->move_id = kProjMoveIdHoloTree;
                                            t->lifetime_frames = 720u;
                                            t->vel = Vec2::zero();
                                            t->flags = make_proj_flags(eff_cid, 0u);
                                            f.special_flags = static_cast<uint8_t>(
                                                f.special_flags | kSpecialFlagSpecialBurst);
                                        }
                                    }
                                }
                                if (f.state_frame >= 30u) {
                                    set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                                }
                            } else {
                                // Stage 2: Laser Hatchet (28f; melee hitbox in combat.cpp frames 7..12)
                                if (f.special_aux == 0u &&
                                    f.state_frame >= 7u && f.state_frame <= 12u) {
                                    ProjectileState* t = find_owned_tree();
                                    if (t != nullptr && t->move_id == kProjMoveIdHoloTree &&
                                        abs(t->pos.x - f.pos.x) <= Fixed32::from_ratio(185, 100) &&
                                        abs(t->pos.y - f.pos.y) <= Fixed32::from_ratio(160, 100)) {
                                        f.special_aux = 1u;
                                        if (!proj_tree_is_chipped(*t)) {
                                            t->flags = static_cast<uint8_t>(t->flags | kProjFlagTreeChipped);
                                        } else {
                                            t->move_id = kProjMoveIdHoloTreeFall;
                                            t->facing = f.facing;
                                            t->lifetime_frames = 22u;
                                            t->vel = Vec2::zero();
                                            t->flags = static_cast<uint8_t>(
                                                t->flags & static_cast<uint8_t>(~kProjFlagTreeChipped));
                                        }
                                        f.special_flags = static_cast<uint8_t>(
                                            f.special_flags | kSpecialFlagSpecialBurst);
                                    }
                                }
                                if (f.state_frame >= 28u) {
                                    set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                                }
                            }
                            break;
                        }
                        case SpecialBehavior::PhaseShift: {
                            if (f.state_frame == 1u &&
                                (f.character_id != CharacterId::Fluxo || fluxo_swap_cd(f) > 0u)) {
                                f.special_phase = 2u;
                            }
                            if (f.special_phase == 2u) {
                                if (f.grounded != 0u) {
                                    apply_ground_friction(f, def);
                                } else {
                                    apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                                }
                                if (f.state_frame >= 10u) {
                                    set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                                }
                                break;
                            }
                            if (f.grounded != 0u) {
                                apply_ground_friction(f, def);
                            } else {
                                f.vel.x = (f.vel.x * Fixed32::from_ratio(88, 100));
                                f.vel.y = (f.vel.y * Fixed32::from_ratio(75, 100));
                            }
                            if (f.state_frame >= 1u && f.state_frame <= 11u && f.invuln_frames < 1u) {
                                f.invuln_frames = 1u;
                            }
                            if (f.state_frame == 8u) {
                                const uint8_t next_form =
                                    static_cast<uint8_t>((fluxo_form(f) + 1u) % kFluxoFormCount);
                                f.weapon_holstered = make_fluxo_state(next_form, kFluxoSwapCooldownTicks);
                                if (f.special_charge > 0u) {
                                    f.special_charge = 0u;
                                }
                                f.special_phase = 1u;
                                f.special_flags = static_cast<uint8_t>(
                                    f.special_flags | kSpecialFlagSpecialBurst);
                                const CharacterDef& new_def = effective_character_def(f, rules);
                                if (f.grounded == 0u) {
                                    const uint8_t max_air =
                                        (new_def.max_jumps > 0u)
                                            ? static_cast<uint8_t>(new_def.max_jumps - 1u)
                                            : 0u;
                                    if (f.jumps_remaining > max_air) {
                                        f.jumps_remaining = max_air;
                                    }
                                } else {
                                    f.jumps_remaining = new_def.max_jumps;
                                }
                            }
                            if (f.state_frame >= 20u) {
                                set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                            }
                            break;
                        }
                        case SpecialBehavior::HydroStream: {
                            const Fixed32 dir_f = Fixed32::from_int(f.facing);
                            if (f.grounded != 0u) {
                                apply_ground_friction(f, def);
                            } else {
                                apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                            }
                            if (f.special_phase == 0u) {
                                if (f.state_frame == 1u) {
                                    f.special_charge = 0u;
                                }
                                if (in.has_button(InputButton::Special) && f.state_frame < 45u) {
                                    if (f.special_charge < 45u) {
                                        ++f.special_charge;
                                    }
                                } else {
                                    if (in.has_button(InputButton::Special) && f.special_charge < 45u) {
                                        ++f.special_charge;
                                    }
                                    const bool charged = (f.special_charge >= 24u);
                                    const Fixed32 spd = charged
                                                            ? Fixed32::from_ratio(72, 100)
                                                            : Fixed32::from_ratio(55, 100);
                                    const uint16_t life = charged ? 40u : 32u;
                                    const uint8_t lf = charged ? kProjFlagHydroCharged : 0u;
                                    spawn_custom_projectile(
                                        state, i, eff_cid, kProjMoveIdHydroStream,
                                        Vec2{f.pos.x + dir_f * Fixed32::from_ratio(78, 100),
                                             f.pos.y + Fixed32::from_ratio(92, 100)},
                                        Vec2{dir_f * spd, Fixed32::zero()},
                                        life, lf);
                                    f.special_charge = 0u;
                                    f.special_aux = charged ? 1u : 0u;
                                    f.special_phase = 1u;
                                    f.state_frame = 0u;
                                    f.special_flags = static_cast<uint8_t>(
                                        f.special_flags | kSpecialFlagSpecialBurst);
                                }
                            } else {
                                if (f.state_frame >= 12u) {
                                    set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                                }
                            }
                            break;
                        }
                        case SpecialBehavior::HydroSlide: {
                            const Fixed32 dir_f = Fixed32::from_int(f.facing);
                            if (f.hit_targets_mask != 0u && (jump_pressed || tap_jump)) {
                                if (f.grounded != 0u) {
                                    f.grounded = 0u;
                                    f.fast_falling = 0u;
                                    f.vel.y = def.full_hop_vel;
                                    if (f.jumps_remaining > 0u) {
                                        --f.jumps_remaining;
                                    }
                                    set_state(f, ActionState::Jump);
                                    break;
                                }
                                if (f.jumps_remaining > 0u) {
                                    --f.jumps_remaining;
                                    f.vel.y = def.double_jump_vel;
                                    f.fast_falling = 0u;
                                    set_state(f, ActionState::Jump);
                                    break;
                                }
                            }
                            if (f.state_frame >= 6u && f.state_frame <= 20u) {
                                f.vel.x = dir_f * Fixed32::from_ratio(42, 100);
                                if (f.grounded == 0u) {
                                    f.vel.y = max(f.vel.y - Fixed32::from_ratio(12, 1000),
                                                  Fixed32::from_ratio(-12, 100));
                                }
                            } else if (f.grounded != 0u) {
                                apply_ground_friction(f, def);
                            } else {
                                apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                            }
                            if (f.state_frame >= 26u) {
                                set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                            }
                            break;
                        }
                        case SpecialBehavior::HydroSpiral: {
                            const Fixed32 dir_f = Fixed32::from_int(f.facing);
                            if (f.state_frame == 5u) {
                                f.grounded = 0u;
                                f.fast_falling = 0u;
                                f.vel.y = Fixed32::from_ratio(48, 100);
                            }
                            if (f.state_frame == 10u || f.state_frame == 15u || f.state_frame == 20u) {
                                f.hit_targets_mask = 0u;
                            }
                            if (f.state_frame >= 5u && f.state_frame <= 26u) {
                                if (f.state_frame > 5u) {
                                    f.vel.y -= Fixed32::from_ratio(20, 1000);
                                }
                                f.vel.x = (abs(sx) >= phys.stick_deadzone)
                                              ? (sx * Fixed32::from_ratio(22, 100))
                                              : (dir_f * Fixed32::from_ratio(10, 100));
                            } else if (f.grounded != 0u) {
                                apply_ground_friction(f, def);
                            } else {
                                apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                            }
                            if (f.state_frame >= 32u) {
                                if (f.grounded == 0u) {
                                    f.helpless = 1u;
                                }
                                set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                            }
                            break;
                        }
                        case SpecialBehavior::SolarBurst: {
                            const Fixed32 dir_f = Fixed32::from_int(f.facing);
                            if (f.grounded != 0u) {
                                apply_ground_friction(f, def);
                            } else {
                                apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                            }
                            if (f.state_frame == 12u) {
                                spawn_custom_projectile(
                                    state, i, eff_cid, kProjMoveIdSolarBurst,
                                    Vec2{f.pos.x + dir_f * Fixed32::from_ratio(65, 100),
                                         f.pos.y + Fixed32::from_ratio(115, 100)},
                                    Vec2{dir_f * Fixed32::from_ratio(18, 100),
                                         Fixed32::from_ratio(42, 100)},
                                    54u, 0u);
                                f.special_flags = static_cast<uint8_t>(
                                    f.special_flags | kSpecialFlagSpecialBurst);
                            }
                            if (f.state_frame >= 30u) {
                                set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                            }
                            break;
                        }
                        case SpecialBehavior::BioDisc: {
                            const Fixed32 dir_f = Fixed32::from_int(f.facing);
                            if (f.state_frame == 1u) {
                                for (std::size_t p = 0u; p < kMaxProjectiles; ++p) {
                                    const ProjectileState& pr = state.projectiles[p];
                                    if (pr.active != 0u && pr.move_id == kProjMoveIdBioDisc &&
                                        pr.owner == static_cast<int8_t>(i)) {
                                        f.special_phase = 2u;
                                        break;
                                    }
                                }
                            }
                            if (f.grounded != 0u) {
                                apply_ground_friction(f, def);
                            } else {
                                apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                            }
                            if (f.special_phase == 2u) {
                                if (f.state_frame >= 14u) {
                                    set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                                }
                                break;
                            }
                            if (f.state_frame == 10u) {
                                spawn_custom_projectile(
                                    state, i, eff_cid, kProjMoveIdBioDisc,
                                    Vec2{f.pos.x + dir_f * Fixed32::from_ratio(72, 100),
                                         f.pos.y + Fixed32::from_ratio(100, 100)},
                                    Vec2{dir_f * Fixed32::from_ratio(36, 100),
                                         Fixed32::from_ratio(2, 100)},
                                    55u, 0u);
                                f.special_flags = static_cast<uint8_t>(
                                    f.special_flags | kSpecialFlagSpecialBurst);
                            }
                            if (f.state_frame >= 28u) {
                                set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                            }
                            break;
                        }
                        case SpecialBehavior::VineTether: {
                            const Fixed32 dir_f = Fixed32::from_int(f.facing);
                            if (f.special_phase == 0u && f.state_frame < 10u) {
                                if (f.grounded != 0u) {
                                    apply_ground_friction(f, def);
                                } else {
                                    f.vel.x = (f.vel.x * Fixed32::from_ratio(88, 100));
                                    f.vel.y = max((f.vel.y * Fixed32::from_ratio(85, 100)) -
                                                      Fixed32::from_ratio(8, 1000),
                                                  Fixed32::from_ratio(-18, 100));
                                }
                                break;
                            }
                            if (f.special_phase == 0u && f.state_frame == 10u) {
                                int best_l = -1;
                                Fixed32 best_dist = Fixed32::max_val();
                                if (f.grounded == 0u && f.ledge_cooldown == 0u) {
                                    const Vec2 los_start{f.pos.x, f.pos.y + Fixed32::from_ratio(110, 100)};
                                    const uint8_t sc = effective_solid_count(stage);
                                    const std::size_t ln =
                                        stage.ledge_count > static_cast<uint8_t>(kMaxLedges)
                                            ? kMaxLedges
                                            : static_cast<std::size_t>(stage.ledge_count);
                                    const Fixed32 max_range = Fixed32::from_ratio(460, 100);
                                    for (std::size_t l = 0u; l < ln; ++l) {
                                        if (state.stage.ledge_occupant[l] >= 0) {
                                            continue;
                                        }
                                        const LedgeDef& ledge = stage.ledges[l];
                                        if ((ledge.grab_pos.x - f.pos.x) * dir_f < Fixed32::from_ratio(-35, 100)) {
                                            continue;
                                        }
                                        if (ledge.grab_pos.y < f.pos.y - Fixed32::from_ratio(50, 100)) {
                                            continue;
                                        }
                                        const Vec2 diff{ledge.grab_pos.x - f.pos.x, ledge.grab_pos.y - f.pos.y};
                                        const Fixed32 dist = diff.length();
                                        if (dist > max_range) {
                                            continue;
                                        }
                                        bool los_blocked = false;
                                        for (int k = 1; k <= 4 && !los_blocked; ++k) {
                                            const Fixed32 sx_p =
                                                los_start.x +
                                                ((ledge.grab_pos.x - los_start.x) * Fixed32::from_int(k)) /
                                                    Fixed32::from_int(5);
                                            const Fixed32 sy_p =
                                                los_start.y +
                                                ((ledge.grab_pos.y - los_start.y) * Fixed32::from_int(k)) /
                                                    Fixed32::from_int(5);
                                            for (uint8_t s = 0u; s < sc; ++s) {
                                                const SolidBlockDef blk = effective_solid(stage, s);
                                                if (sx_p > blk.x_min && sx_p < blk.x_max &&
                                                    sy_p > blk.bottom_y &&
                                                    sy_p < sample_solid_top_y(blk, sx_p)) {
                                                    los_blocked = true;
                                                    break;
                                                }
                                            }
                                        }
                                        if (!los_blocked && dist < best_dist) {
                                            best_l = static_cast<int>(l);
                                            best_dist = dist;
                                        }
                                    }
                                }
                                if (best_l >= 0) {
                                    const LedgeDef& ledge = stage.ledges[static_cast<std::size_t>(best_l)];
                                    state.stage.ledge_occupant[static_cast<std::size_t>(best_l)] =
                                        static_cast<int8_t>(i);
                                    f.grabbed_ledge = static_cast<int8_t>(best_l);
                                    f.pos = ledge.grab_pos;
                                    f.vel = Vec2::zero();
                                    f.knockback_vel = Vec2::zero();
                                    f.facing = ledge.facing;
                                    if (f.invuln_frames < 30u) {
                                        f.invuln_frames = 30u;
                                    }
                                    f.helpless = 0u;
                                    f.fast_falling = 0u;
                                    f.hit_targets_mask = 0u;
                                    f.jumps_remaining = def.max_jumps;
                                    if (f.held_item >= 0 && static_cast<std::size_t>(f.held_item) < kMaxItems &&
                                        state.items[static_cast<std::size_t>(f.held_item)].kind ==
                                            ItemKind::DataCrate) {
                                        drop_held_item(state, i, false);
                                    }
                                    f.special_flags = static_cast<uint8_t>(
                                        f.special_flags | kSpecialFlagSpecialBurst);
                                    set_state(f, ActionState::LedgeHang);
                                    break;
                                }
                                f.special_phase = 1u;
                                f.grounded = 0u;
                                f.fast_falling = 0u;
                                f.vel.y = Fixed32::from_ratio(42, 100);
                                f.special_flags = static_cast<uint8_t>(
                                    f.special_flags | kSpecialFlagSpecialBurst);
                                break;
                            }
                            if (f.grounded != 0u) {
                                apply_ground_friction(f, def);
                            } else {
                                apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                            }
                            if (f.state_frame >= 28u) {
                                if (f.grounded == 0u) {
                                    f.helpless = 1u;
                                }
                                set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                            }
                            break;
                        }
                        case SpecialBehavior::PyroFlame: {
                            const Fixed32 dir_f = Fixed32::from_int(f.facing);
                            if (f.grounded != 0u) {
                                apply_ground_friction(f, def);
                            } else {
                                apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                            }
                            if (f.special_phase == 0u && f.state_frame == 8u) {
                                f.special_phase = 1u;
                            }
                            if (f.special_phase == 1u) {
                                if (((f.state_frame - 8u) % 5u) == 0u) {
                                    spawn_custom_projectile(
                                        state, i, eff_cid, kProjMoveIdPyroFlame,
                                        Vec2{f.pos.x + dir_f * Fixed32::from_ratio(90, 100),
                                             f.pos.y + Fixed32::from_ratio(118, 100)},
                                        Vec2{dir_f * Fixed32::from_ratio(34, 100),
                                             Fixed32::from_ratio(2, 100)},
                                        18u, 0u);
                                    f.special_flags = static_cast<uint8_t>(
                                        f.special_flags | kSpecialFlagSpecialBurst);
                                }
                                if (!in.has_button(InputButton::Special) || f.state_frame >= 55u) {
                                    f.special_phase = 2u;
                                    f.state_frame = 56u;
                                }
                            } else if (f.special_phase == 2u) {
                                if (f.state_frame >= 66u) {
                                    set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                                }
                            }
                            break;
                        }
                        case SpecialBehavior::FlareBlitz: {
                            const Fixed32 dir_f = Fixed32::from_int(f.facing);
                            if (f.special_phase == 0u) {
                                f.special_flags = static_cast<uint8_t>(
                                    f.special_flags & static_cast<uint8_t>(~kSpecialFlagArmor));
                                if (f.grounded != 0u) {
                                    apply_ground_friction(f, def);
                                } else {
                                    f.vel.x = (f.vel.x * Fixed32::from_ratio(88, 100));
                                    f.vel.y = max(f.vel.y - Fixed32::from_ratio(10, 1000),
                                                  Fixed32::from_ratio(-12, 100));
                                }
                                if (f.state_frame >= 12u) {
                                    f.special_phase = 1u;
                                    f.special_flags = static_cast<uint8_t>(
                                        f.special_flags | kSpecialFlagArmor);
                                    f.vel.x = dir_f * Fixed32::from_ratio(48, 100);
                                    f.vel.y = Fixed32::zero();
                                    f.fast_falling = 0u;
                                }
                            } else if (f.special_phase == 1u) {
                                f.special_flags = static_cast<uint8_t>(
                                    f.special_flags | kSpecialFlagArmor);
                                f.vel.x = dir_f * Fixed32::from_ratio(48, 100);
                                f.vel.y = Fixed32::zero();
                                f.fast_falling = 0u;
                                if (f.state_frame >= 35u) {
                                    f.special_phase = 2u;
                                    f.special_flags = static_cast<uint8_t>(
                                        f.special_flags & static_cast<uint8_t>(~kSpecialFlagArmor));
                                }
                            } else {
                                f.special_flags = static_cast<uint8_t>(
                                    f.special_flags & static_cast<uint8_t>(~kSpecialFlagArmor));
                                if (f.grounded != 0u) {
                                    apply_ground_friction(f, def);
                                } else {
                                    apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                                }
                                if (f.state_frame >= 38u) {
                                    set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                                }
                            }
                            break;
                        }
                        case SpecialBehavior::PyroAscent: {
                            const Fixed32 dir_f = Fixed32::from_int(f.facing);
                            if (f.state_frame >= 4u && f.state_frame <= 10u) {
                                f.special_flags = static_cast<uint8_t>(
                                    f.special_flags | kSpecialFlagArmor);
                            } else {
                                f.special_flags = static_cast<uint8_t>(
                                    f.special_flags & static_cast<uint8_t>(~kSpecialFlagArmor));
                            }
                            if (f.state_frame == 6u) {
                                f.grounded = 0u;
                                f.fast_falling = 0u;
                                f.vel.y = Fixed32::from_ratio(54, 100);
                            }
                            if (f.state_frame >= 6u && f.state_frame <= 26u) {
                                if (f.state_frame > 6u) {
                                    f.vel.y -= Fixed32::from_ratio(12, 1000);
                                }
                                f.vel.x = (abs(sx) >= phys.stick_deadzone)
                                              ? (sx * Fixed32::from_ratio(18, 100))
                                              : (dir_f * Fixed32::from_ratio(10, 100));
                            } else if (f.grounded != 0u) {
                                apply_ground_friction(f, def);
                            } else {
                                apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                            }
                            if (f.state_frame >= 36u) {
                                if (f.grounded == 0u) {
                                    f.helpless = 1u;
                                }
                                set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                            }
                            break;
                        }
                        default:
                            break;
                    }
                    break;
                }

                if (m.special_behavior == SpecialBehavior::ChargePunch &&
                    f.release_charge >= 80u && m.hitbox_count > 0u) {
                    const uint16_t arm_start =
                        (m.hitboxes[0].start_frame > 7u)
                            ? static_cast<uint16_t>(m.hitboxes[0].start_frame - 6u)
                            : static_cast<uint16_t>(1u);
                    if (f.state_frame >= arm_start && f.state_frame <= m.hitboxes[0].end_frame) {
                        f.special_flags = static_cast<uint8_t>(f.special_flags | kSpecialFlagArmor);
                    } else {
                        f.special_flags = static_cast<uint8_t>(f.special_flags & static_cast<uint8_t>(~kSpecialFlagArmor));
                    }
                } else {
                    f.special_flags = static_cast<uint8_t>(f.special_flags & static_cast<uint8_t>(~kSpecialFlagArmor));
                }

                if (m.special_behavior == SpecialBehavior::Reflector) {
                    if (f.special_phase == 0u) {
                        f.special_flags = static_cast<uint8_t>(f.special_flags | kSpecialFlagReflector);
                        if (f.state_frame >= 4u && (jump_pressed || tap_jump)) {
                            if (f.grounded != 0u) {
                                set_state(f, ActionState::Jumpsquat);
                                break;
                            }
                            if (f.jumps_remaining > 0u) {
                                --f.jumps_remaining;
                                f.vel.y = def.double_jump_vel;
                                if (abs(sx) >= phys.stick_deadzone) {
                                    f.vel.x = sx * def.air_speed;
                                }
                                f.fast_falling = 0u;
                                set_state(f, ActionState::Jump);
                                break;
                            }
                        }
                        if (f.grounded != 0u) {
                            apply_ground_friction(f, def);
                        } else {
                            apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                            if (f.state_frame >= 1u && f.state_frame <= 12u &&
                                f.vel.y < Fixed32::from_ratio(-5, 100)) {
                                f.vel.y = Fixed32::from_ratio(-5, 100);
                            }
                        }
                        if ((f.state_frame >= 14u && !in.has_button(InputButton::Special)) ||
                            f.state_frame >= 45u) {
                            f.special_phase = 1u;
                            f.state_frame = 0u;
                            f.special_flags = static_cast<uint8_t>(
                                f.special_flags & static_cast<uint8_t>(~kSpecialFlagReflector));
                        }
                    } else {
                        f.special_flags = static_cast<uint8_t>(
                            f.special_flags & static_cast<uint8_t>(~kSpecialFlagReflector));
                        if (f.grounded != 0u) {
                            apply_ground_friction(f, def);
                        } else {
                            apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                        }
                        if (f.state_frame >= 6u) {
                            set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                        }
                    }
                    break;
                } else {
                    f.special_flags = static_cast<uint8_t>(f.special_flags & static_cast<uint8_t>(~kSpecialFlagReflector));
                }

                if (m.special_behavior == SpecialBehavior::InhaleCopy &&
                    (f.special_flags & kSpecialFlagUsingCopy) == 0u) {
                    if (f.grounded != 0u) {
                        apply_ground_friction(f, def);
                    } else {
                        apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                    }
                    if (f.special_phase == 0u && f.state_frame >= 6u) {
                        const bool special_held = in.has_button(InputButton::Special);
                        if (special_held && f.special_aux < 120u) {
                            ++f.special_aux;
                            if (f.state_frame >= 26u) {
                                f.state_frame = 10u;
                            }
                        } else if ((!special_held && f.state_frame >= 18u) || f.special_aux >= 120u) {
                            f.special_phase = 1u;
                            f.state_frame = 29u;
                        }
                    }
                    if (m.total_frames == 0u || f.state_frame >= m.total_frames) {
                        set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                    }
                    break;
                }

                if (m.spawns_projectile != 0u && f.state_frame == m.projectile_spawn_frame) {
                    spawn_projectile(state, i, eff_cid, m);
                }
                if (eff_cid == CharacterId::Civic) {
                    const Fixed32 dir_f = Fixed32::from_int(f.facing);
                    if (move_id == MoveId::ForwardAir && f.state_frame == 8u) {
                        spawn_custom_projectile(
                            state, i, eff_cid, kProjMoveIdSlingshot,
                            Vec2{f.pos.x + dir_f * Fixed32::from_ratio(52, 100),
                                 f.pos.y + Fixed32::from_ratio(98, 100)},
                            Vec2{dir_f * Fixed32::from_ratio(58, 100), Fixed32::zero()},
                            28u, 0u);
                    } else if (move_id == MoveId::BackAir && f.state_frame == 8u) {
                        const int8_t slot = spawn_custom_projectile(
                            state, i, eff_cid, kProjMoveIdSlingshot,
                            Vec2{f.pos.x - dir_f * Fixed32::from_ratio(52, 100),
                                 f.pos.y + Fixed32::from_ratio(98, 100)},
                            Vec2{-dir_f * Fixed32::from_ratio(58, 100), Fixed32::zero()},
                            28u, kProjFlagSlingshotBack);
                        if (slot >= 0) {
                            state.projectiles[static_cast<std::size_t>(slot)].facing =
                                static_cast<int8_t>(-f.facing);
                        }
                    } else if (move_id == MoveId::ForwardStrong && f.state_frame == 16u) {
                        const uint32_t raw_tier =
                            (static_cast<uint32_t>(f.strong_charge) * 7u + 30u) / 60u;
                        const uint8_t tier = (raw_tier > 7u) ? 7u : static_cast<uint8_t>(raw_tier);
                        spawn_custom_projectile(
                            state, i, eff_cid, kProjMoveIdBowlingCore,
                            Vec2{f.pos.x + dir_f * Fixed32::from_ratio(72, 100),
                                 f.pos.y + Fixed32::from_ratio(45, 100)},
                            Vec2{dir_f * Fixed32::from_ratio(10, 100),
                                 Fixed32::from_ratio(-4, 100)},
                            65u, static_cast<uint8_t>(tier << 1u));
                    }
                }
                if (m.boost_mode == MoveBoostMode::UpSpecialHelpless && f.state_frame == m.boost_frame) {
                    f.grounded = 0u;
                    f.fast_falling = 0u;
                    f.vel.y = m.boost_vel_y;
                    f.vel.x = (abs(sx) >= phys.stick_deadzone)
                                  ? (sx * m.boost_vel_x * Fixed32::from_int(2))
                                  : (Fixed32::from_int(f.facing) * m.boost_vel_x);
                } else if (m.boost_mode == MoveBoostMode::LungeNoHelpless && f.state_frame == m.boost_frame) {
                    f.vel.x = Fixed32::from_int(f.facing) * m.boost_vel_x;
                    if (f.grounded == 0u || m.boost_vel_y > Fixed32::zero()) {
                        f.vel.y = m.boost_vel_y;
                        if (m.boost_vel_y > Fixed32::zero()) {
                            f.grounded = 0u;
                        }
                    }
                }
                if (f.grounded != 0u) {
                    apply_grounded_fluid_or_friction(f, move_id, def, phys, sx, rules);
                } else {
                    apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                    if (m.special_behavior == SpecialBehavior::Reflector &&
                        f.state_frame >= 1u && f.state_frame <= 6u &&
                        f.vel.y < Fixed32::from_ratio(-5, 100)) {
                        f.vel.y = Fixed32::from_ratio(-5, 100);
                    }
                }
                if (m.total_frames == 0u || f.state_frame >= m.total_frames) {
                    if (m.boost_mode == MoveBoostMode::UpSpecialHelpless && f.grounded == 0u) {
                        f.helpless = 1u;
                    }
                    if (m.id == MoveId::ForwardThrow || m.id == MoveId::BackThrow ||
                        m.id == MoveId::UpThrow || m.id == MoveId::DownThrow) {
                        release_grab_pair(state, i, rules);
                    }
                    shatter_spent_prism_blade(state, f);
                    if (f.action_state == ActionState::LedgeAttack) {
                        release_ledge(state, i);
                    }
                    set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                }
                break;
            }

            case ActionState::InhaleCarry: {
                inc_state_frame(f);
                if (f.special_phase == 0u) {
                    const bool partner_valid =
                        f.grab_partner >= 0 &&
                        static_cast<std::size_t>(f.grab_partner) < kMaxPlayers &&
                        state.fighters[static_cast<std::size_t>(f.grab_partner)].active != 0u &&
                        state.fighters[static_cast<std::size_t>(f.grab_partner)].action_state == ActionState::Swallowed &&
                        state.fighters[static_cast<std::size_t>(f.grab_partner)].grab_partner == static_cast<int8_t>(i);
                    if (!partner_valid) {
                        release_grab_pair(state, i, rules);
                        set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                        break;
                    }

                    const std::size_t vic_idx = static_cast<std::size_t>(f.grab_partner);
                    FighterState& vic = state.fighters[vic_idx];

                    if (f.grab_timer > 0u) {
                        --f.grab_timer;
                    }
                    const uint8_t jitter = static_cast<uint8_t>(f.special_aux >> 1u);
                    if (jitter > 0u) {
                        f.special_aux = static_cast<uint8_t>(
                            (static_cast<uint8_t>(jitter - 1u) << 1u) | (f.special_aux & 0x01u));
                    }

                    if (f.grab_timer == 0u) {
                        f.grab_partner = -1;
                        f.grab_timer = 0u;
                        vic.grab_partner = -1;
                        vic.grab_timer = 0u;
                        vic.pos = Vec2{f.pos.x, f.pos.y + Fixed32::from_ratio(135, 100)};
                        clamp_fighter_out_of_solids(vic, f.pos, effective_character_def(vic, rules), stage);
                        vic.vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(42, 100)};
                        vic.knockback_vel = Vec2::zero();
                        vic.grounded = 0u;
                        vic.fast_falling = 0u;
                        vic.helpless = 0u;
                        if (vic.invuln_frames < 14u) {
                            vic.invuln_frames = 14u;
                        }
                        if (vic.jumps_remaining < 1u) {
                            vic.jumps_remaining = 1u;
                        }
                        set_state(vic, ActionState::Fall);
                        if (vic_idx > i) {
                            skip_physics_this_tick[vic_idx] = true;
                        }

                        f.special_flags = static_cast<uint8_t>(f.special_flags | kSpecialFlagSpecialBurst);
                        f.special_phase = 3u;
                        f.state_frame = 0u;
                        f.vel = Vec2{
                            -Fixed32::from_int(f.facing) * Fixed32::from_ratio(14, 100),
                            (f.grounded != 0u) ? Fixed32::from_ratio(18, 100) : Fixed32::from_ratio(8, 100),
                        };
                        f.grounded = 0u;
                        break;
                    }

                    if (f.state_frame >= 10u) {
                        if (sy <= -Fixed32::from_ratio(50, 100)) {
                            if (effective_move_def(vic, MoveId::NeutralSpecial, rules).special_behavior !=
                                SpecialBehavior::InhaleCopy) {
                                if (copy_uses_weapon_holstered(f.copied_character, rules)) {
                                    f.weapon_holstered = 0u;
                                }
                                f.copied_character = static_cast<int8_t>(vic.character_id);
                                if (vic.character_id == CharacterId::Fluxo) {
                                    f.weapon_holstered = static_cast<uint8_t>(fluxo_form(vic) & 0x03u);
                                }
                                f.special_charge = 0u;
                            }
                            f.special_flags = static_cast<uint8_t>(f.special_flags | kSpecialFlagCopyBurst);
                            vic.damage = clamp(
                                vic.damage + Fixed32::from_int(5), Fixed32::zero(), Fixed32::from_int(999));
                            record_physics_damage(
                                state, vic_idx, static_cast<int8_t>(i),
                                Fixed32::from_int(5), static_cast<uint16_t>(MoveId::NeutralSpecial));

                            f.grab_partner = -1;
                            f.grab_timer = 0u;
                            vic.grab_partner = -1;
                            vic.grab_timer = 0u;
                            vic.pos = Vec2{f.pos.x, f.pos.y + Fixed32::from_ratio(135, 100)};
                            clamp_fighter_out_of_solids(vic, f.pos, effective_character_def(vic, rules), stage);
                            vic.vel = Vec2{
                                -Fixed32::from_int(f.facing) * Fixed32::from_ratio(8, 100),
                                Fixed32::from_ratio(38, 100),
                            };
                            vic.knockback_vel = Vec2::zero();
                            vic.grounded = 0u;
                            vic.fast_falling = 0u;
                            vic.helpless = 0u;
                            if (vic.invuln_frames < 12u) {
                                vic.invuln_frames = 12u;
                            }
                            if (vic.jumps_remaining < 1u) {
                                vic.jumps_remaining = 1u;
                            }
                            set_state(vic, ActionState::Fall);
                            if (vic_idx > i) {
                                skip_physics_this_tick[vic_idx] = true;
                            }

                            f.special_phase = 1u;
                            f.state_frame = 0u;
                            f.vel.x = Fixed32::zero();
                            break;
                        }
                        if (attack_pressed || special_pressed) {
                            if (abs(sx) >= phys.stick_deadzone) {
                                f.facing = sx > Fixed32::zero() ? static_cast<int8_t>(1) : static_cast<int8_t>(-1);
                            }
                            f.grab_partner = -1;
                            f.grab_timer = 0u;
                            vic.grab_partner = -1;
                            vic.damage = clamp(
                                vic.damage + Fixed32::from_int(10), Fixed32::zero(), Fixed32::from_int(999));
                            record_physics_damage(
                                state, vic_idx, static_cast<int8_t>(i),
                                Fixed32::from_int(10), static_cast<uint16_t>(MoveId::NeutralSpecial));
                            vic.pos = Vec2{
                                f.pos.x + (Fixed32::from_ratio(95, 100) * Fixed32::from_int(f.facing)),
                                f.pos.y + Fixed32::from_ratio(45, 100),
                            };
                            clamp_fighter_out_of_solids(vic, f.pos, effective_character_def(vic, rules), stage);
                            vic.facing = f.facing;
                            vic.vel = Vec2{
                                Fixed32::from_int(f.facing) * Fixed32::from_ratio(62, 100),
                                Fixed32::from_ratio(4, 100),
                            };
                            vic.knockback_vel = Vec2::zero();
                            vic.grounded = 0u;
                            vic.fast_falling = 0u;
                            vic.helpless = 0u;
                            vic.invuln_frames = 0u;
                            vic.hit_targets_mask = 0u;
                            set_state(vic, ActionState::SpitStar);
                            vic.special_aux = static_cast<uint8_t>(i);
                            vic.grab_timer = 26u;
                            if (vic_idx > i) {
                                skip_physics_this_tick[vic_idx] = true;
                            }

                            f.special_flags = static_cast<uint8_t>(f.special_flags | kSpecialFlagSpecialBurst);
                            f.special_phase = 2u;
                            f.state_frame = 0u;
                            f.vel.x = -Fixed32::from_int(f.facing) * Fixed32::from_ratio(14, 100);
                            break;
                        }
                    }

                    if (f.grounded != 0u) {
                        if ((f.special_aux & 0x01u) == 0u && (jump_pressed || tap_jump)) {
                            f.vel.y = Fixed32::from_ratio(44, 100);
                            if (abs(sx) >= phys.stick_deadzone) {
                                f.facing = sx > Fixed32::zero() ? static_cast<int8_t>(1) : static_cast<int8_t>(-1);
                                f.vel.x = sx * def.air_speed * Fixed32::from_ratio(50, 100) * spd_mult;
                            }
                            f.grounded = 0u;
                            f.fast_falling = 0u;
                            f.special_aux = static_cast<uint8_t>(f.special_aux | 0x01u);
                        } else if (abs(sx) >= phys.stick_deadzone) {
                            f.facing = sx > Fixed32::zero() ? static_cast<int8_t>(1) : static_cast<int8_t>(-1);
                            const Fixed32 max_spd = def.walk_speed * Fixed32::from_ratio(55, 100) * spd_mult;
                            const Fixed32 eff_accel = def.ground_accel * Fixed32::from_ratio(65, 100) * spd_mult;
                            const Fixed32 target_vx = sx * max_spd;
                            if (f.vel.x < target_vx) {
                                f.vel.x = min(f.vel.x + eff_accel, target_vx);
                            } else if (f.vel.x > target_vx) {
                                f.vel.x = max(f.vel.x - eff_accel, target_vx);
                            }
                        } else {
                            apply_ground_friction(f, def);
                        }
                    } else {
                        const Fixed32 carry_air_mult = Fixed32::from_ratio(50, 100) * spd_mult;
                        if (abs(sx) >= phys.stick_deadzone) {
                            const Fixed32 target = sx * def.air_speed * carry_air_mult;
                            const Fixed32 eff_accel = def.air_accel * carry_air_mult;
                            if (f.vel.x < target) {
                                f.vel.x = min(f.vel.x + eff_accel, target);
                            } else if (f.vel.x > target) {
                                f.vel.x = max(f.vel.x - eff_accel, target);
                            }
                        } else {
                            if (f.vel.x > def.air_friction) {
                                f.vel.x -= def.air_friction;
                            } else if (f.vel.x < -def.air_friction) {
                                f.vel.x += def.air_friction;
                            } else {
                                f.vel.x = Fixed32::zero();
                            }
                        }
                        const Fixed32 carry_grav = def.gravity * Fixed32::from_ratio(85, 100);
                        const Fixed32 carry_max_fall = def.max_fall_speed * Fixed32::from_ratio(85, 100);
                        f.vel.y -= carry_grav;
                        if (f.vel.y < -carry_max_fall) {
                            f.vel.y = -carry_max_fall;
                        }
                    }
                } else {
                    if (f.grounded != 0u) {
                        apply_ground_friction(f, def);
                    } else {
                        apply_air_drift_and_gravity(f, def, phys, sx, true, spd_mult);
                    }
                    const uint16_t rec_len = (f.special_phase == 3u) ? 16u : 14u;
                    if (f.state_frame >= rec_len) {
                        set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                    }
                }
                break;
            }

            case ActionState::Swallowed: {
                inc_state_frame(f);
                const bool holder_valid =
                    f.grab_partner >= 0 &&
                    static_cast<std::size_t>(f.grab_partner) < kMaxPlayers &&
                    state.fighters[static_cast<std::size_t>(f.grab_partner)].active != 0u &&
                    state.fighters[static_cast<std::size_t>(f.grab_partner)].action_state == ActionState::InhaleCarry &&
                    state.fighters[static_cast<std::size_t>(f.grab_partner)].special_phase == 0u &&
                    state.fighters[static_cast<std::size_t>(f.grab_partner)].grab_partner == static_cast<int8_t>(i);
                if (!holder_valid) {
                    release_grab_pair(state, i, rules);
                    set_state(f, ActionState::Fall);
                    break;
                }
                const FighterState& holder = state.fighters[static_cast<std::size_t>(f.grab_partner)];
                f.pos = holder.pos;
                f.vel = Vec2::zero();
                f.knockback_vel = Vec2::zero();
                f.grounded = 0u;
                break;
            }

            case ActionState::SpitStar: {
                inc_state_frame(f);
                f.grounded = 0u;
                f.fast_falling = 0u;
                f.vel.y -= Fixed32::from_ratio(4, 1000);
                if (f.vel.y < Fixed32::from_ratio(-35, 100)) {
                    f.vel.y = Fixed32::from_ratio(-35, 100);
                }
                if (f.grab_timer > 0u) {
                    --f.grab_timer;
                }
                if (f.grab_timer == 0u) {
                    f.vel = Vec2::zero();
                    f.knockback_vel = Vec2{
                        Fixed32::from_int(f.facing) * Fixed32::from_ratio(24, 100),
                        Fixed32::from_ratio(26, 100),
                    };
                    f.hitstun_frames = 18u;
                    set_state(f, ActionState::Hitstun);
                }
                break;
            }

            case ActionState::Ultimate: {
                inc_state_frame(f);
                if (f.special_phase == 0u) {
                    f.vel = Vec2::zero();
                    if (f.state_frame >= 18u) {
                        f.special_phase = 1u;
                        f.state_frame = 0u;
                    }
                    break;
                }
                const CharacterId cid = f.character_id;
                const Fixed32 dir_f = Fixed32::from_int(f.facing);
                switch (cid) {
                    case CharacterId::Striker: {
                        // Crimson Overdrive: 10f wind-up, 14f horizontal dash (~9.1u), 5-hit burst if connected
                        if (f.state_frame <= 10u) {
                            f.vel = Vec2::zero();
                        } else if (f.state_frame <= 24u) {
                            if (f.special_aux == 0u) {
                                f.vel = Vec2{dir_f * Fixed32::from_ratio(65, 100), Fixed32::zero()};
                            } else {
                                f.vel = Vec2::zero();
                            }
                        } else if (f.special_aux > 0u) {
                            f.vel = Vec2::zero();
                        } else {
                            if (f.grounded != 0u) {
                                apply_ground_friction(f, def);
                            } else {
                                apply_air_drift_and_gravity(f, def, phys, sx, false);
                            }
                        }
                        const uint16_t end_f = (f.special_aux > 0u) ? 54u : 46u;
                        if (f.state_frame >= end_f) {
                            set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                        }
                        break;
                    }
                    case CharacterId::Blitz: {
                        // Orbital Laser Volley: 10f lock-on, 4 staggered orbital beams at x + facing * 3, 6, 9, 12u
                        f.vel = Vec2::zero();
                        if (f.state_frame == 11u || f.state_frame == 17u ||
                            f.state_frame == 23u || f.state_frame == 29u) {
                            const int32_t idx = static_cast<int32_t>((f.state_frame - 11u) / 6u);
                            const Fixed32 off_x = Fixed32::from_int(3 * (idx + 1));
                            spawn_custom_projectile(
                                state, i, CharacterId::Blitz, kProjMoveIdUltimate,
                                Vec2{f.pos.x + dir_f * off_x, f.pos.y + Fixed32::from_int(14)},
                                Vec2{dir_f * Fixed32::from_ratio(3, 100), Fixed32::from_ratio(-115, 100)},
                                22u, 0u);
                            f.special_flags = static_cast<uint8_t>(f.special_flags | kSpecialFlagSpecialBurst);
                        }
                        if (f.state_frame >= 56u) {
                            set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                        }
                        break;
                    }
                    case CharacterId::Zephyr: {
                        // Supernova Star Cannon: 10f suction pulse (r = 4.5u), then mega bouncing star
                        f.vel = Vec2::zero();
                        if (f.state_frame >= 1u && f.state_frame <= 10u) {
                            const Fixed32 pull_r = Fixed32::from_ratio(450, 100);
                            const Fixed32 step = Fixed32::from_ratio(12, 100);
                            for (std::size_t d = 0u; d < kMaxPlayers; ++d) {
                                if (d == i) {
                                    continue;
                                }
                                FighterState& tgt = state.fighters[d];
                                if (tgt.active == 0u || tgt.invuln_frames > 0u ||
                                    tgt.action_state == ActionState::KoDelay ||
                                    tgt.action_state == ActionState::Respawn ||
                                    tgt.action_state == ActionState::Shield) {
                                    continue;
                                }
                                const Vec2 diff{f.pos.x - tgt.pos.x, f.pos.y - tgt.pos.y};
                                if (diff.length() <= pull_r && diff.length().raw > 0) {
                                    const Vec2 n = diff.normalized();
                                    apply_external_fighter_pull(
                                        tgt, n.x * step, n.y * step, effective_character_def(tgt, rules), stage);
                                }
                            }
                        } else if (f.state_frame == 11u) {
                            spawn_custom_projectile(
                                state, i, CharacterId::Zephyr, kProjMoveIdUltimate,
                                Vec2{f.pos.x + dir_f * Fixed32::from_ratio(135, 100),
                                     f.pos.y + Fixed32::from_ratio(125, 100)},
                                Vec2{dir_f * Fixed32::from_ratio(52, 100), Fixed32::from_ratio(-18, 100)},
                                110u, 0u);
                            f.special_flags = static_cast<uint8_t>(f.special_flags | kSpecialFlagSpecialBurst);
                        }
                        if (f.state_frame >= 56u) {
                            set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                        }
                        break;
                    }
                    case CharacterId::Titan: {
                        // Colossus Tremor: 12f armored leap-and-slam, dual ground shockwaves left & right
                        if (f.state_frame <= 22u) {
                            f.special_flags = static_cast<uint8_t>(f.special_flags | kSpecialFlagArmor);
                        } else {
                            f.special_flags = static_cast<uint8_t>(
                                f.special_flags & static_cast<uint8_t>(~kSpecialFlagArmor));
                        }
                        if (f.state_frame == 2u) {
                            f.grounded = 0u;
                            f.vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(36, 100)};
                        } else if (f.state_frame == 8u) {
                            f.vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(-68, 100)};
                        } else if (f.state_frame >= 13u && f.special_aux == 0u &&
                                   (f.grounded != 0u || f.state_frame >= 18u)) {
                            f.special_aux = 1u;
                            f.vel = Vec2::zero();
                            spawn_custom_projectile(
                                state, i, CharacterId::Titan, kProjMoveIdUltimate,
                                Vec2{f.pos.x + Fixed32::from_ratio(120, 100),
                                     f.pos.y + Fixed32::from_ratio(35, 100)},
                                Vec2{Fixed32::from_ratio(42, 100), Fixed32::zero()},
                                65u, kProjFlagSeismicWave);
                            spawn_custom_projectile(
                                state, i, CharacterId::Titan, kProjMoveIdUltimate,
                                Vec2{f.pos.x - Fixed32::from_ratio(120, 100),
                                     f.pos.y + Fixed32::from_ratio(35, 100)},
                                Vec2{Fixed32::from_ratio(-42, 100), Fixed32::zero()},
                                65u, kProjFlagSeismicWave);
                            f.special_flags = static_cast<uint8_t>(f.special_flags | kSpecialFlagSpecialBurst);
                        } else if (f.grounded == 0u) {
                            apply_air_drift_and_gravity(f, def, phys, sx, false);
                        } else {
                            apply_ground_friction(f, def);
                        }
                        if (f.state_frame >= 62u) {
                            set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                        }
                        break;
                    }
                    case CharacterId::Quake: {
                        // Tectonic Spire Barrage: 12f wind-up, 5 sequential violet shock-pillars outward
                        f.vel = Vec2::zero();
                        if (f.state_frame == 13u || f.state_frame == 18u || f.state_frame == 23u ||
                            f.state_frame == 28u || f.state_frame == 33u) {
                            const int32_t idx = static_cast<int32_t>((f.state_frame - 13u) / 5u);
                            const Fixed32 px = f.pos.x + dir_f * Fixed32::from_ratio(25 * (idx + 1), 10);
                            Fixed32 py = f.pos.y;
                            const uint8_t sc = effective_solid_count(stage);
                            for (uint8_t s = 0u; s < sc; ++s) {
                                const SolidBlockDef blk = effective_solid(stage, s);
                                if (px >= blk.x_min && px <= blk.x_max) {
                                    const Fixed32 ty = sample_solid_top_y(blk, px);
                                    if (abs(ty - f.pos.y) <= Fixed32::from_int(4)) {
                                        py = ty;
                                        break;
                                    }
                                }
                            }
                            spawn_custom_projectile(
                                state, i, CharacterId::Quake, kProjMoveIdUltimate,
                                Vec2{px, py + Fixed32::from_ratio(85, 100)},
                                Vec2::zero(),
                                14u, kProjFlagSeismicWave);
                            f.special_flags = static_cast<uint8_t>(f.special_flags | kSpecialFlagSpecialBurst);
                        }
                        if (f.state_frame >= 60u) {
                            set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                        }
                        break;
                    }
                    case CharacterId::Esper: {
                        // Astral Comet Storm: 12f Psi-Halo wind-up, 7 angled emerald comets over ~36f
                        f.vel = Vec2::zero();
                        if (f.state_frame == 13u || f.state_frame == 19u || f.state_frame == 25u ||
                            f.state_frame == 31u || f.state_frame == 37u || f.state_frame == 43u ||
                            f.state_frame == 49u) {
                            static constexpr std::array<int32_t, 7> kOffsets10 = {-60, -20, 20, 60, -40, 0, 40};
                            const std::size_t idx = static_cast<std::size_t>((f.state_frame - 13u) / 6u);
                            const Fixed32 cx = f.pos.x + dir_f * Fixed32::from_int(2) +
                                               Fixed32::from_ratio(kOffsets10[idx], 10);
                            spawn_custom_projectile(
                                state, i, CharacterId::Esper, kProjMoveIdUltimate,
                                Vec2{cx, f.pos.y + Fixed32::from_ratio(135, 10)},
                                Vec2{dir_f * Fixed32::from_ratio(24, 100), Fixed32::from_ratio(-68, 100)},
                                45u, 0u);
                            f.special_flags = static_cast<uint8_t>(f.special_flags | kSpecialFlagSpecialBurst);
                        }
                        if (f.state_frame >= 64u) {
                            set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                        }
                        break;
                    }
                    case CharacterId::Civic: {
                        // Tower Blitz: 10f wind-up, 14f horizontal lunge, 5-hit holo-tower slam if connected
                        if (f.state_frame <= 10u) {
                            f.vel = Vec2::zero();
                        } else if (f.state_frame <= 24u) {
                            if (f.special_aux == 0u) {
                                f.vel = Vec2{dir_f * Fixed32::from_ratio(62, 100), Fixed32::zero()};
                            } else {
                                f.vel = Vec2::zero();
                            }
                        } else if (f.special_aux > 0u) {
                            f.vel = Vec2::zero();
                        } else {
                            if (f.grounded != 0u) {
                                apply_ground_friction(f, def);
                            } else {
                                apply_air_drift_and_gravity(f, def, phys, sx, false);
                            }
                        }
                        const uint16_t end_f = (f.special_aux > 0u) ? 54u : 46u;
                        if (f.state_frame >= end_f) {
                            set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                        }
                        break;
                    }
                    case CharacterId::Fluxo: {
                        // Tri-Core Convergence: hover invulnerable for 60f; 6 wave bursts on 18..48;
                        // hit_targets_mask holds wave bits 0..5 so do NOT clear it here.
                        f.vel = Vec2::zero();
                        if (f.invuln_frames < 2u) {
                            f.invuln_frames = 2u;
                        }
                        if (f.state_frame == 18u || f.state_frame == 24u || f.state_frame == 30u ||
                            f.state_frame == 36u || f.state_frame == 42u || f.state_frame == 48u) {
                            f.special_flags = static_cast<uint8_t>(f.special_flags | kSpecialFlagSpecialBurst);
                        }
                        if (f.state_frame >= 60u) {
                            set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                        }
                        break;
                    }
                    case CharacterId::Base:
                    default: {
                        // Vanguard: Aegis Hyperbeam (10f wind-up, 11..38 beam handled in combat, 54f total)
                        f.vel = Vec2::zero();
                        if (f.state_frame == 12u || f.state_frame == 18u || f.state_frame == 24u ||
                            f.state_frame == 30u || f.state_frame == 36u) {
                            f.hit_targets_mask = 0u;
                            f.special_flags = static_cast<uint8_t>(f.special_flags | kSpecialFlagSpecialBurst);
                        }
                        if (f.state_frame >= 54u) {
                            set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                        }
                        break;
                    }
                }
                break;
            }

            case ActionState::Hitstun: {
                inc_state_frame(f);
                if (f.grounded != 0u) {
                    apply_ground_friction(f, def);
                } else {
                    apply_air_drift_and_gravity(f, def, phys, sx, false);
                }
                if (f.hitstun_frames > 0u) {
                    --f.hitstun_frames;
                }
                if (f.hitstun_frames == 0u) {
                    f.tech_window = 0u;
                    set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall);
                }
                break;
            }

            default:
                inc_state_frame(f);
                break;
        }

        // Linear knockback decay & position integration for non-pinned states
        if (f.action_state != ActionState::Respawn &&
            f.action_state != ActionState::KoDelay &&
            f.action_state != ActionState::LedgeHang &&
            f.action_state != ActionState::LedgeClimb &&
            f.action_state != ActionState::Grabbed &&
            f.action_state != ActionState::Swallowed) {
            if (state.stage.hazards_enabled != 0u && f.grounded == 0u) {
                const uint8_t hc = stage.hazard_count > static_cast<uint8_t>(kMaxStageHazards)
                                       ? static_cast<uint8_t>(kMaxStageHazards)
                                       : stage.hazard_count;
                const Fixed32 max_fall = f.fast_falling != 0u ? def.fast_fall_speed : def.max_fall_speed;
                for (uint8_t hi = 0u; hi < hc; ++hi) {
                    const StageHazardDef& h = stage.hazards[hi];
                    if (h.kind != HazardKind::WaterfallCurrent) {
                        continue;
                    }
                    const HazardRuntimeState hrs = evaluate_stage_hazard(h, state.stage.stage_timer);
                    const bool overlaps =
                        (f.pos.x + def.ecb_half_width) >= hrs.cur_x_min &&
                        (f.pos.x - def.ecb_half_width) <= hrs.cur_x_max &&
                        (f.pos.y + def.ecb_height) >= hrs.cur_y_min &&
                        f.pos.y <= hrs.cur_y_max;
                    if (!overlaps) {
                        continue;
                    }
                    const Fixed32 mult =
                        (hrs.phase == HazardPhase::Active) ? Fixed32::from_ratio(21, 10) : Fixed32::one();
                    f.vel.x += h.push_x * mult;
                    f.vel.y += h.push_y * mult;
                    if (h.push_y < Fixed32::zero() && f.vel.y < -max_fall) {
                        f.vel.y = -max_fall;
                    }
                }
            }

            bool edge_clamped_fluid = false;
            if (f.grounded != 0u &&
                f.knockback_vel.x.raw == 0 &&
                (f.action_state == ActionState::Grab || f.action_state == ActionState::Attack) &&
                is_fluid_grounded_move(f, static_cast<MoveId>(f.active_move_id), rules)) {
                Fixed32 sup_min{}, sup_max{};
                if (support_x_bounds(stage, f, sup_min, sup_max)) {
                    const Fixed32 next_x = f.pos.x + f.vel.x;
                    if (next_x < sup_min || next_x > sup_max) {
                        f.pos.x = clamp(next_x, sup_min, sup_max);
                        f.vel.x = Fixed32::zero();
                        edge_clamped_fluid = true;
                    }
                }
            }
            const Fixed32 pre_pos_x = f.pos.x;
            const Fixed32 pre_vel_x = f.vel.x;
            const bool was_flare_blitz_rush =
                f.action_state == ActionState::Attack &&
                f.special_phase == 1u &&
                effective_move_def(f, static_cast<MoveId>(f.active_move_id), rules).special_behavior ==
                    SpecialBehavior::FlareBlitz;
            if (!edge_clamped_fluid) {
                f.pos.x += f.vel.x + f.knockback_vel.x;
            }
            f.pos.y += f.vel.y + f.knockback_vel.y;
            apply_linear_knockback_decay(f, phys.launch_decay_per_frame);

            if (f.grounded == 0u) {
                resolve_stage_collision(f, prev_pos, def, stage, rules, sx);
                try_grab_ledge(state, i, def, stage, rules, sy);
            } else {
                clamp_grounded_against_cliff_walls(f, prev_pos, def, stage);
                if (!snap_grounded_to_stage(f, stage)) {
                    f.grounded = 0u;
                    if (f.action_state == ActionState::InhaleCarry && f.special_phase == 0u) {
                        f.special_aux = static_cast<uint8_t>(f.special_aux | 0x01u);
                    } else if (f.action_state == ActionState::GrabHold) {
                        release_grab_pair(state, i, rules);
                        set_state(f, ActionState::Fall);
                    } else if (f.action_state == ActionState::Shield) {
                        f.shieldstun_frames = 0u;
                        set_state(f, ActionState::Fall);
                    } else if (f.action_state == ActionState::Idle ||
                               f.action_state == ActionState::Walk ||
                               f.action_state == ActionState::Run ||
                               f.action_state == ActionState::Crouch ||
                               f.action_state == ActionState::Roll ||
                               f.action_state == ActionState::SpotDodge ||
                               f.action_state == ActionState::Landing ||
                               f.action_state == ActionState::Jumpsquat ||
                               f.action_state == ActionState::Grab ||
                               f.action_state == ActionState::LedgeRoll) {
                        if (f.action_state == ActionState::LedgeRoll) {
                            release_ledge(state, i);
                        }
                        set_state(f, ActionState::Fall);
                    }
                }
            }
            if (was_flare_blitz_rush &&
                f.action_state == ActionState::Attack &&
                f.special_phase == 1u) {
                const Fixed32 dx_actual = f.pos.x - pre_pos_x;
                if (abs(pre_vel_x) > Fixed32::from_ratio(20, 100) &&
                    abs(dx_actual) < Fixed32::from_ratio(5, 100)) {
                    f.vel = Vec2{-Fixed32::from_int(f.facing) * Fixed32::from_ratio(16, 100),
                                 Fixed32::from_ratio(24, 100)};
                    f.grounded = 0u;
                    f.fast_falling = 0u;
                    f.special_phase = 2u;
                    f.state_frame = 35u;
                    f.special_flags = static_cast<uint8_t>(
                        (f.special_flags & static_cast<uint8_t>(~kSpecialFlagArmor)) |
                        kSpecialFlagSpecialBurst);
                    if ((f.special_aux & 0x01u) == 0u) {
                        f.special_aux = static_cast<uint8_t>(f.special_aux | 0x01u);
                        f.damage = clamp(f.damage + Fixed32::from_int(5),
                                         Fixed32::zero(), Fixed32::from_int(999));
                    }
                }
            }
        }
    }

    // Soft symmetric grounded fighter-to-fighter body pushbox (allows dashing/rolling/jumping through,
    // prevents overlapping idle/standing bodies from stacking at dx = 0, and never pushes off ledges).
    {
        auto can_pushbox = [](const FighterState& f) noexcept -> bool {
            if (f.active == 0u || f.grounded == 0u) {
                return false;
            }
            switch (f.action_state) {
                case ActionState::Inactive:
                case ActionState::Respawn:
                case ActionState::KoDelay:
                case ActionState::LedgeHang:
                case ActionState::LedgeClimb:
                case ActionState::LedgeDrop:
                case ActionState::LedgeRoll:
                case ActionState::Roll:
                case ActionState::SpotDodge:
                case ActionState::AirDodge:
                case ActionState::Grabbed:
                case ActionState::GrabHold:
                case ActionState::Swallowed:
                case ActionState::SpitStar:
                case ActionState::Hitlag:
                case ActionState::Hitstun:
                    return false;
                default:
                    return true;
            }
        };

        std::array<Fixed32, kMaxPlayers> push_dx{};
        const Fixed32 push_scale = Fixed32::from_ratio(85, 100);
        const Fixed32 max_push = Fixed32::from_ratio(7, 100);
        for (std::size_t i = 0; i < kMaxPlayers; ++i) {
            if (!can_pushbox(state.fighters[i])) {
                continue;
            }
            const Fixed32 ri = effective_character_def(state.fighters[i], rules).ecb_half_width * push_scale;
            for (std::size_t j = i + 1u; j < kMaxPlayers; ++j) {
                if (!can_pushbox(state.fighters[j])) {
                    continue;
                }
                if (abs(state.fighters[i].pos.y - state.fighters[j].pos.y) >= Fixed32::one()) {
                    continue;
                }
                const Fixed32 rj = effective_character_def(state.fighters[j], rules).ecb_half_width * push_scale;
                const Fixed32 min_dist = ri + rj;
                const Fixed32 dx = state.fighters[j].pos.x - state.fighters[i].pos.x;
                const Fixed32 adx = abs(dx);
                if (adx >= min_dist) {
                    continue;
                }
                const Fixed32 overlap = min_dist - adx;
                const Fixed32 half_ov = Fixed32::from_raw((overlap.raw + 1) >> 1);
                const Fixed32 push = (half_ov < max_push) ? half_ov : max_push;

                int32_t dir_j = 1;
                if (dx.raw > 0) {
                    dir_j = 1;
                } else if (dx.raw < 0) {
                    dir_j = -1;
                } else if (state.fighters[i].facing != state.fighters[j].facing) {
                    // Exact overlap facing each other: push each backward away from the other
                    dir_j = (state.fighters[j].facing < 0) ? 1 : -1;
                } else {
                    dir_j = 1;
                }

                const Fixed32 signed_push = (dir_j > 0) ? push : -push;
                push_dx[i] -= signed_push;
                push_dx[j] += signed_push;
            }
        }

        for (std::size_t i = 0; i < kMaxPlayers; ++i) {
            if (push_dx[i].raw == 0) {
                continue;
            }
            FighterState& f = state.fighters[i];
            Fixed32 sup_min{}, sup_max{};
            if (support_x_bounds(stage, f, sup_min, sup_max)) {
                const Vec2 before_push = f.pos;
                f.pos.x = clamp(f.pos.x + push_dx[i], sup_min, sup_max);
                clamp_grounded_against_cliff_walls(f, before_push, effective_character_def(f, rules), stage);
                (void)snap_grounded_to_stage(f, stage);
            }
        }
    }

    // Sync Swallowed fighters to their InhaleCarry holder after position integration & pushbox (slot-order invariant).
    for (std::size_t i = 0; i < kMaxPlayers; ++i) {
        FighterState& f = state.fighters[i];
        if (f.active == 0u || f.action_state != ActionState::Swallowed) {
            continue;
        }
        if (f.grab_partner >= 0 && static_cast<std::size_t>(f.grab_partner) < kMaxPlayers) {
            const FighterState& holder = state.fighters[static_cast<std::size_t>(f.grab_partner)];
            if (holder.active != 0u && holder.action_state == ActionState::InhaleCarry &&
                holder.special_phase == 0u && holder.grab_partner == static_cast<int8_t>(i)) {
                f.pos = holder.pos;
                f.vel = Vec2::zero();
                f.knockback_vel = Vec2::zero();
                f.grounded = 0u;
                continue;
            }
        }
        release_grab_pair(state, i, rules);
        set_state(f, ActionState::Fall);
    }

    // Symmetric InhaleCopy fighter vortex pull (applied after pushbox).
    {
        std::array<Fixed32, kMaxPlayers> pull_dx{};
        std::array<Fixed32, kMaxPlayers> pull_dy{};
        const Fixed32 kConeMinX = Fixed32::from_ratio(20, 100);
        const Fixed32 kConeMaxX = Fixed32::from_ratio(340, 100);
        const Fixed32 kConeMinY = Fixed32::from_ratio(-80, 100);
        const Fixed32 kConeMaxY = Fixed32::from_ratio(185, 100);
        const Fixed32 kPullStepX = Fixed32::from_ratio(18, 100);
        const Fixed32 kPullStepY = Fixed32::from_ratio(8, 100);

        for (std::size_t i = 0; i < kMaxPlayers; ++i) {
            const FighterState& inh = state.fighters[i];
            if (inh.active == 0u || inh.hitlag_frames > 0u ||
                inh.action_state != ActionState::Attack ||
                inh.active_move_id != static_cast<uint16_t>(MoveId::NeutralSpecial) ||
                (inh.special_flags & kSpecialFlagUsingCopy) != 0u ||
                inh.special_phase != 0u ||
                inh.state_frame < 6u || inh.state_frame > 28u) {
                continue;
            }
            if (effective_move_def(inh, MoveId::NeutralSpecial, rules).special_behavior !=
                SpecialBehavior::InhaleCopy) {
                continue;
            }
            const Fixed32 mouth_x = inh.pos.x + (Fixed32::from_ratio(70, 100) * Fixed32::from_int(inh.facing));
            const Fixed32 mouth_y = inh.pos.y + Fixed32::from_ratio(70, 100);
            for (std::size_t d = 0; d < kMaxPlayers; ++d) {
                if (d == i) {
                    continue;
                }
                const FighterState& tgt = state.fighters[d];
                if (tgt.active == 0u || tgt.invuln_frames > 0u ||
                    tgt.action_state == ActionState::Shield ||
                    tgt.action_state == ActionState::Grabbed ||
                    tgt.action_state == ActionState::GrabHold ||
                    tgt.action_state == ActionState::InhaleCarry ||
                    tgt.action_state == ActionState::Swallowed ||
                    tgt.action_state == ActionState::SpitStar ||
                    tgt.action_state == ActionState::LedgeHang ||
                    tgt.action_state == ActionState::LedgeClimb ||
                    tgt.action_state == ActionState::Respawn ||
                    tgt.action_state == ActionState::KoDelay ||
                    tgt.action_state == ActionState::Inactive ||
                    (inh.hit_targets_mask & static_cast<uint8_t>(1u << d)) != 0u) {
                    continue;
                }
                const Fixed32 dx_fwd = (tgt.pos.x - inh.pos.x) * Fixed32::from_int(inh.facing);
                const Fixed32 dy = tgt.pos.y - inh.pos.y;
                if (dx_fwd < kConeMinX || dx_fwd > kConeMaxX || dy < kConeMinY || dy > kConeMaxY) {
                    continue;
                }
                const Fixed32 rem_x = mouth_x - tgt.pos.x;
                if (rem_x > kPullStepX) {
                    pull_dx[d] += kPullStepX;
                } else if (rem_x < -kPullStepX) {
                    pull_dx[d] -= kPullStepX;
                } else {
                    pull_dx[d] += rem_x;
                }
                if (tgt.grounded == 0u) {
                    const Fixed32 target_y = mouth_y - Fixed32::from_ratio(50, 100);
                    const Fixed32 rem_y = target_y - tgt.pos.y;
                    if (rem_y > kPullStepY) {
                        pull_dy[d] += kPullStepY;
                    } else if (rem_y < -kPullStepY) {
                        pull_dy[d] -= kPullStepY;
                    } else {
                        pull_dy[d] += rem_y;
                    }
                }
            }
        }

        for (std::size_t d = 0; d < kMaxPlayers; ++d) {
            if (pull_dx[d].raw == 0 && pull_dy[d].raw == 0) {
                continue;
            }
            FighterState& tgt = state.fighters[d];
            apply_external_fighter_pull(tgt, pull_dx[d], pull_dy[d], effective_character_def(tgt, rules), stage);
        }
    }

    step_projectiles(state, stage);

    // Sync ridden DroneRocket owners (and detach cleanly if owner stopped riding or was interrupted).
    for (std::size_t p = 0u; p < kMaxProjectiles; ++p) {
        ProjectileState& pr = state.projectiles[p];
        if (!proj_rocket_is_ridden(pr)) {
            continue;
        }
        bool still_riding = false;
        if (pr.owner >= 0 && static_cast<std::size_t>(pr.owner) < kMaxPlayers) {
            FighterState& ow = state.fighters[static_cast<std::size_t>(pr.owner)];
            if (ow.active != 0u &&
                ow.action_state == ActionState::Attack &&
                ow.active_move_id == static_cast<uint16_t>(MoveId::SideSpecial) &&
                ow.special_phase == 1u &&
                effective_move_def(ow, MoveId::SideSpecial, rules).special_behavior == SpecialBehavior::DroneRocket) {
                still_riding = true;
                Fixed32 sync_y = pr.pos.y - Fixed32::from_ratio(55, 100);
                const uint8_t sc = effective_solid_count(stage);
                for (uint8_t s = 0u; s < sc; ++s) {
                    const SolidBlockDef blk = effective_solid(stage, s);
                    if (pr.pos.x >= blk.x_min && pr.pos.x <= blk.x_max) {
                        const Fixed32 top_y = sample_solid_top_y(blk, pr.pos.x);
                        if (sync_y < top_y && pr.pos.y >= blk.bottom_y) {
                            sync_y = top_y;
                        }
                    }
                }
                ow.pos = Vec2{pr.pos.x, sync_y};
                ow.vel = pr.vel;
                ow.grounded = 0u;
            }
        }
        if (!still_riding) {
            pr.flags = static_cast<uint8_t>(pr.flags & static_cast<uint8_t>(~kProjFlagRocketRidden));
        }
    }

    // Esper Psi Rocket Phase 0 -> Phase 1 self-collision launch (after step_projectiles so orb pos is fresh)
    for (std::size_t i = 0u; i < kMaxPlayers; ++i) {
        FighterState& f = state.fighters[i];
        if (f.active == 0u || f.action_state != ActionState::Attack || f.special_phase != 0u ||
            f.state_frame < 10u) {
            continue;
        }
        const MoveId mid = static_cast<MoveId>(f.active_move_id);
        if (effective_move_def(f, mid, rules).special_behavior !=
            SpecialBehavior::PsiRocket) {
            continue;
        }
        const CharacterDef& def = effective_character_def(f, rules);
        const Vec2 body{f.pos.x, f.pos.y + (def.ecb_height / Fixed32::from_int(2))};
        for (std::size_t p = 0u; p < kMaxProjectiles; ++p) {
            ProjectileState& pr = state.projectiles[p];
            if (pr.active == 0u || pr.move_id != kProjMoveIdPsiThunder ||
                pr.owner != static_cast<int8_t>(i) || proj_is_reflected(pr)) {
                continue;
            }
            const Vec2 diff{body.x - pr.pos.x, body.y - pr.pos.y};
            if (diff.length() <= Fixed32::from_ratio(85, 100)) {
                Vec2 launch_dir = diff.normalized();
                if (launch_dir == Vec2::zero()) {
                    launch_dir = (-pr.vel).normalized();
                }
                if (launch_dir == Vec2::zero()) {
                    launch_dir = Vec2{Fixed32::zero(), Fixed32::one()};
                }
                const Fixed32 rocket_spd = Fixed32::from_ratio(92, 100);
                f.vel = launch_dir * rocket_spd;
                f.special_angle = atan2_bam(f.vel.y, f.vel.x);
                if (f.vel.x.raw > 0) {
                    f.facing = 1;
                } else if (f.vel.x.raw < 0) {
                    f.facing = -1;
                }
                f.special_phase = 1u;
                f.state_frame = 0u;
                f.hit_targets_mask = 0u;
                f.grounded = 0u;
                f.fast_falling = 0u;
                f.special_flags = static_cast<uint8_t>(f.special_flags | kSpecialFlagSpecialBurst);
                pr = ProjectileState{};
                break;
            }
        }
    }

    // Safety sweep: dissipate orphaned unreflected PsiFlash orbs whose owner stopped channeling
    for (std::size_t p = 0u; p < kMaxProjectiles; ++p) {
        ProjectileState& pr = state.projectiles[p];
        if (pr.active == 0u || pr.move_id != kProjMoveIdPsiFlash || proj_is_reflected(pr)) {
            continue;
        }
        bool keep = false;
        if (pr.owner >= 0 && static_cast<std::size_t>(pr.owner) < kMaxPlayers) {
            const FighterState& ow = state.fighters[static_cast<std::size_t>(pr.owner)];
            if (ow.active != 0u && ow.action_state == ActionState::Attack) {
                const MoveId mid = static_cast<MoveId>(ow.active_move_id);
                if (effective_move_def(ow, mid, rules).special_behavior ==
                        SpecialBehavior::PsiFlash &&
                    (ow.special_phase == 0u || (ow.special_phase == 1u && ow.release_charge > 0u))) {
                    keep = true;
                }
            }
        }
        if (!keep) {
            pr = ProjectileState{};
        }
    }

    // Symmetric InhaleCopy projectile vortex pull (runs after step_projectiles so pulled projectiles
    // do not prematurely clip stage walls before step_combat checks swallow).
    {
        std::array<Fixed32, kMaxProjectiles> proj_pull_x{};
        std::array<Fixed32, kMaxProjectiles> proj_pull_y{};
        const Fixed32 kProjConeMaxX = Fixed32::from_ratio(360, 100);
        const Fixed32 kProjConeMaxY = Fixed32::from_ratio(140, 100);
        const Fixed32 kProjStepX = Fixed32::from_ratio(24, 100);
        const Fixed32 kProjStepY = Fixed32::from_ratio(14, 100);

        for (std::size_t i = 0; i < kMaxPlayers; ++i) {
            const FighterState& inh = state.fighters[i];
            if (inh.active == 0u || inh.hitlag_frames > 0u ||
                inh.action_state != ActionState::Attack ||
                inh.active_move_id != static_cast<uint16_t>(MoveId::NeutralSpecial) ||
                (inh.special_flags & kSpecialFlagUsingCopy) != 0u ||
                inh.special_phase != 0u ||
                inh.state_frame < 6u || inh.state_frame > 28u) {
                continue;
            }
            if (effective_move_def(inh, MoveId::NeutralSpecial, rules).special_behavior !=
                SpecialBehavior::InhaleCopy) {
                continue;
            }
            const Fixed32 mouth_x = inh.pos.x + (Fixed32::from_ratio(70, 100) * Fixed32::from_int(inh.facing));
            const Fixed32 mouth_y = inh.pos.y + Fixed32::from_ratio(70, 100);
            for (std::size_t p = 0; p < kMaxProjectiles; ++p) {
                const ProjectileState& proj = state.projectiles[p];
                if (proj.active == 0u || proj.owner == static_cast<int8_t>(i) ||
                    is_civic_counter_excluded_proj(proj)) {
                    continue;
                }
                const Fixed32 dx_fwd = (proj.pos.x - inh.pos.x) * Fixed32::from_int(inh.facing);
                const Fixed32 dy = abs(proj.pos.y - mouth_y);
                if (dx_fwd < Fixed32::zero() || dx_fwd > kProjConeMaxX || dy > kProjConeMaxY) {
                    continue;
                }
                const Fixed32 rx = mouth_x - proj.pos.x;
                const Fixed32 ry = mouth_y - proj.pos.y;
                proj_pull_x[p] += clamp(rx, -kProjStepX, kProjStepX);
                proj_pull_y[p] += clamp(ry, -kProjStepY, kProjStepY);
            }
        }
        for (std::size_t p = 0; p < kMaxProjectiles; ++p) {
            if (state.projectiles[p].active != 0u) {
                state.projectiles[p].pos.x += proj_pull_x[p];
                state.projectiles[p].pos.y += proj_pull_y[p];
            }
        }
    }
}

void step_physics_pre_combat(GameState& state, const FrameInputs& inputs) noexcept {
    step_physics_pre_combat(state, inputs, default_rules());
}

void step_blast_zones(GameState& state, const SimRules& rules) noexcept {
    const StageDef& stage = rules.stage(static_cast<StageId>(state.stage.stage_id));

    auto apply_fighter_ko = [&](std::size_t i, uint8_t blast_zone) noexcept {
        FighterState& f = state.fighters[i];
        const uint16_t victim_dmg_x10 = fixed_dmg_to_x10_phys(f.damage);
        release_ledge(state, i);
        release_grab_pair(state, i, rules);
        clear_fighter_held_item_on_ko(state, i);

        f.falls = sat_inc_u8(f.falls);
        int8_t killer_slot = -1;
        uint8_t ko_flags = 0u;
        if (f.last_hit_by >= 0 &&
            static_cast<std::size_t>(f.last_hit_by) < kMaxPlayers &&
            static_cast<std::size_t>(f.last_hit_by) != i &&
            f.last_hit_timer > 0u) {
            killer_slot = f.last_hit_by;
            FighterState& killer = state.fighters[static_cast<std::size_t>(killer_slot)];
            killer.kos = sat_inc_u8(killer.kos);
            if (state.stage.ultimates_enabled != 0u) {
                add_overdrive(killer, 120u);
            }
        } else {
            f.self_destructs = sat_inc_u8(f.self_destructs);
            ko_flags = 0x01u;
        }
        if (state.ko_log_count < static_cast<uint8_t>(kMaxKoEvents)) {
            state.ko_log[state.ko_log_count++] = KoEvent{
                state.frame,
                f.last_hit_move_id,
                victim_dmg_x10,
                killer_slot,
                static_cast<uint8_t>(i),
                blast_zone,
                ko_flags,
            };
        }
        f.last_hit_by = -1;
        f.last_hit_timer = 0u;
        f.last_hit_move_id = 0u;
        f.strong_charge = 0u;

        const bool clear_pocket_vault =
            (f.character_id != CharacterId::Fluxo) && has_pocket_vault_neutral(f, rules);
        const bool infinite_stocks = (f.stocks == 0u);
        if (!infinite_stocks) {
            --f.stocks;
            if (f.stocks == 0u) {
                f.active = 0u;
                f.vel = Vec2::zero();
                f.knockback_vel = Vec2::zero();
                f.hitlag_frames = 0u;
                f.hitstun_frames = 0u;
                f.special_charge = 0u;
                f.release_charge = 0u;
                f.copied_character = -1;
                if (clear_pocket_vault) {
                    f.weapon_holstered = 0u;
                }
                f.special_flags = 0u;
                set_state(f, ActionState::Inactive);
                return;
            }
        }

        if (f.character_id == CharacterId::Fluxo) {
            f.weapon_holstered = make_fluxo_state(
                static_cast<uint8_t>((fluxo_form(f) + 1u) % kFluxoFormCount), 0u);
        } else if (clear_pocket_vault) {
            f.weapon_holstered = 0u;
        }
        const CharacterDef& def = effective_character_def(f, rules);
        f.pos = stage.respawn_pos;
        f.vel = Vec2::zero();
        f.knockback_vel = Vec2::zero();
        f.damage = Fixed32::zero();
        f.shield_hp = kShieldMaxHp;
        f.hitlag_frames = 0u;
        f.hitstun_frames = 0u;
        f.shieldstun_frames = 0u;
        f.invuln_frames = 0u;
        f.ko_respawn_delay = kKoRespawnDelayFrames;
        f.ledge_cooldown = 0u;
        f.drop_through_timer = 0u;
        f.fast_falling = 0u;
        f.helpless = 0u;
        f.grounded = 0u;
        f.jumps_remaining = def.max_jumps;
        f.hit_targets_mask = 0u;
        f.special_charge = 0u;
        f.release_charge = 0u;
        f.copied_character = -1;
        f.special_flags = 0u;
        set_state(f, ActionState::KoDelay);
    };

    auto classify_blast_zone = [&](const FighterState& f) noexcept -> uint8_t {
        if (f.pos.y < stage.blast_y_min) {
            return 0u;
        }
        if (f.pos.x < stage.blast_x_min) {
            return 1u;
        }
        if (f.pos.x > stage.blast_x_max) {
            return 2u;
        }
        return 3u;
    };

    // Pass 1: Swallowed victims KO first on frame T, sparing their InhaleCarry holder for frame T
    // (clean last-stock 1v1 carry-drop tiebreak; multi-stock/3-6P holders KO cleanly on T+1).
    std::array<bool, kMaxPlayers> spared_holder{};
    for (std::size_t i = 0; i < kMaxPlayers; ++i) {
        FighterState& f = state.fighters[i];
        if (f.active == 0u || f.action_state != ActionState::Swallowed) {
            continue;
        }
        const bool out_side_or_bottom =
            f.pos.x < stage.blast_x_min ||
            f.pos.x > stage.blast_x_max ||
            f.pos.y < stage.blast_y_min;
        if (!out_side_or_bottom) {
            continue;
        }
        if (f.grab_partner >= 0 && static_cast<std::size_t>(f.grab_partner) < kMaxPlayers) {
            const std::size_t h_idx = static_cast<std::size_t>(f.grab_partner);
            FighterState& holder = state.fighters[h_idx];
            if (holder.active != 0u && holder.action_state == ActionState::InhaleCarry &&
                holder.grab_partner == static_cast<int8_t>(i)) {
                spared_holder[h_idx] = true;
                holder.grab_partner = -1;
                holder.grab_timer = 0u;
                set_state(holder, ActionState::Fall);
                f.grab_partner = -1;
                f.grab_timer = 0u;
            }
        }
        apply_fighter_ko(i, classify_blast_zone(f));
    }

    // Pass 2: All remaining fighters (skipping spared holders for frame T).
    for (std::size_t i = 0; i < kMaxPlayers; ++i) {
        FighterState& f = state.fighters[i];
        if (spared_holder[i] || f.active == 0u ||
            f.action_state == ActionState::Respawn ||
            f.action_state == ActionState::KoDelay ||
            f.action_state == ActionState::Swallowed) {
            continue;
        }

        const bool out_side_or_bottom =
            f.pos.x < stage.blast_x_min ||
            f.pos.x > stage.blast_x_max ||
            f.pos.y < stage.blast_y_min;
        const bool out_top_ko =
            f.pos.y > stage.blast_y_max &&
            (f.action_state == ActionState::Hitstun ||
             f.action_state == ActionState::Hitlag ||
             f.action_state == ActionState::SpitStar);

        if (!out_side_or_bottom && !out_top_ko) {
            continue;
        }

        apply_fighter_ko(i, classify_blast_zone(f));
    }
}

void step_blast_zones(GameState& state) noexcept {
    step_blast_zones(state, default_rules());
}

}  // namespace edgecase::sim

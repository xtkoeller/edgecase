#include "sim/combat.hpp"

#include "sim/anim.hpp"
#include "sim/character.hpp"
#include "sim/items.hpp"
#include "sim/moves.hpp"
#include "sim/physics.hpp"
#include "sim/skeleton.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace edgecase::sim {

namespace {

inline constexpr uint16_t kLastHitAttribFrames = 360u;

[[nodiscard]] constexpr uint16_t fixed_dmg_to_x10(Fixed32 dmg) noexcept {
    if (dmg.raw <= 0) {
        return 0u;
    }
    const int64_t val = (static_cast<int64_t>(dmg.raw) * 10 + 32768) >> 16;
    if (val <= 0) {
        return 0u;
    }
    return (val >= 65535) ? static_cast<uint16_t>(65535u) : static_cast<uint16_t>(val);
}

[[nodiscard]] constexpr uint16_t sat_add_u16(uint16_t a, uint16_t b) noexcept {
    const uint32_t sum = static_cast<uint32_t>(a) + static_cast<uint32_t>(b);
    return (sum > 65535u) ? static_cast<uint16_t>(65535u) : static_cast<uint16_t>(sum);
}

[[nodiscard]] bool is_over_safe_stage(const StageDef& stage, Vec2 pos) noexcept {
    const Fixed32 tol = Fixed32::from_ratio(30, 100);
    const uint8_t sc = effective_solid_count(stage);
    for (uint8_t s = 0u; s < sc; ++s) {
        const SolidBlockDef blk = effective_solid(stage, s);
        if (pos.x >= blk.x_min && pos.x <= blk.x_max &&
            pos.y >= sample_solid_top_y(blk, pos.x) - tol) {
            return true;
        }
    }
    for (uint8_t p = 0u; p < stage.platform_count && p < kMaxPlatforms; ++p) {
        const PlatformDef& plat = stage.platforms[p];
        if (pos.x >= plat.x_min && pos.x <= plat.x_max && pos.y >= plat.y - tol) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] bool is_civic_counter_excluded_proj(const ProjectileState& p) noexcept {
    return p.move_id == kProjMoveIdHoloTreeSeed ||
           p.move_id == kProjMoveIdHoloTree ||
           p.move_id == kProjMoveIdHoloTreeFall ||
           proj_rocket_is_ridden(p);
}

void clear_channeling_psi_flash(GameState& state, std::size_t owner_idx, const SimRules& rules) noexcept {
    const FighterState& ow = state.fighters[owner_idx];
    if (ow.action_state != ActionState::Attack || ow.special_phase != 0u) {
        return;
    }
    const MoveId mid = static_cast<MoveId>(ow.active_move_id);
    if (effective_move_def(ow, mid, rules).special_behavior !=
        SpecialBehavior::PsiFlash) {
        return;
    }
    for (std::size_t p = 0u; p < kMaxProjectiles; ++p) {
        ProjectileState& pr = state.projectiles[p];
        if (pr.active != 0u && pr.move_id == kProjMoveIdPsiFlash &&
            pr.owner == static_cast<int8_t>(owner_idx) && !proj_is_reflected(pr)) {
            pr = ProjectileState{};
        }
    }
}

[[nodiscard]] bool is_detonating_psi_flash(
    const GameState& state,
    const ProjectileState& proj,
    const SimRules& rules,
    uint8_t& out_release_charge) noexcept {
    if (proj.move_id != kProjMoveIdPsiFlash || proj_is_reflected(proj)) {
        return false;
    }
    if (proj.owner < 0 || static_cast<std::size_t>(proj.owner) >= kMaxPlayers) {
        return false;
    }
    const FighterState& ow = state.fighters[static_cast<std::size_t>(proj.owner)];
    if (ow.action_state != ActionState::Attack || ow.special_phase != 1u ||
        ow.release_charge == 0u) {
        return false;
    }
    const MoveId ow_mid = static_cast<MoveId>(ow.active_move_id);
    if (effective_move_def(ow, ow_mid, rules).special_behavior !=
        SpecialBehavior::PsiFlash) {
        return false;
    }
    out_release_charge = ow.release_charge;
    return true;
}

void award_hit_overdrive(
    GameState& state,
    std::size_t defender_idx,
    int8_t attacker_idx,
    Fixed32 dmg,
    uint16_t move_id,
    bool bonus_hitstun_or_offstage) noexcept {
    if (state.stage.ultimates_enabled == 0u || dmg.raw <= 0) {
        return;
    }
    FighterState& def_f = state.fighters[defender_idx];
    const uint16_t def_gain = static_cast<uint16_t>((static_cast<int64_t>(dmg.raw) * 3) >> 16);
    add_overdrive(def_f, def_gain);
    if (attacker_idx >= 0 &&
        static_cast<std::size_t>(attacker_idx) < kMaxPlayers &&
        static_cast<std::size_t>(attacker_idx) != defender_idx) {
        FighterState& atk_f = state.fighters[static_cast<std::size_t>(attacker_idx)];
        if (atk_f.action_state != ActionState::Ultimate && move_id != kProjMoveIdUltimate) {
            const int32_t base_raw = static_cast<int32_t>((static_cast<int64_t>(dmg.raw) * 9) >> 16);
            const uint16_t base_gain = (base_raw < 5) ? static_cast<uint16_t>(5u) : static_cast<uint16_t>(base_raw);
            const uint16_t bonus = bonus_hitstun_or_offstage ? static_cast<uint16_t>(35u) : static_cast<uint16_t>(0u);
            add_overdrive(atk_f, static_cast<uint16_t>(base_gain + bonus));
        }
    }
}

void record_damage_stats(
    GameState& state,
    std::size_t defender_idx,
    int8_t attacker_idx,
    Fixed32 dmg,
    uint16_t hit_move_id) noexcept {
    const uint16_t d_x10 = fixed_dmg_to_x10(dmg);
    if (d_x10 == 0u) {
        return;
    }
    FighterState& def_f = state.fighters[defender_idx];
    def_f.damage_taken_x10 = sat_add_u16(def_f.damage_taken_x10, d_x10);
    const uint16_t cur_x10 = fixed_dmg_to_x10(def_f.damage);
    if (cur_x10 > def_f.peak_damage_x10) {
        def_f.peak_damage_x10 = cur_x10;
    }
    if (attacker_idx >= 0 &&
        static_cast<std::size_t>(attacker_idx) < kMaxPlayers &&
        static_cast<std::size_t>(attacker_idx) != defender_idx) {
        FighterState& atk_f = state.fighters[static_cast<std::size_t>(attacker_idx)];
        atk_f.damage_dealt_x10 = sat_add_u16(atk_f.damage_dealt_x10, d_x10);
        def_f.last_hit_by = attacker_idx;
        def_f.last_hit_timer = kLastHitAttribFrames;
        def_f.last_hit_move_id = hit_move_id;
    }
}

[[nodiscard]] constexpr bool is_chargeable_strong_move(MoveId id) noexcept {
    return id == MoveId::ForwardStrong ||
           id == MoveId::UpStrong ||
           id == MoveId::DownStrong;
}

struct PendingHit {
    bool valid{false};
    int8_t attacker{-1};
    int8_t attacker_facing{1};
    int8_t projectile_slot{-1};
    uint16_t min_def_hitlag{0};
    uint16_t move_id{0};
    uint8_t extra_hitlag{0};
    HitboxDef hitbox{};
};

[[nodiscard]] uint64_t dist_sq_2d(Fixed32 ax, Fixed32 ay, Fixed32 bx, Fixed32 by) noexcept {
    const uint64_t dx = detail::abs_raw_u64((ax - bx).raw) >> 2;
    const uint64_t dy = detail::abs_raw_u64((ay - by).raw) >> 2;
    return (dx * dx) + (dy * dy);
}

[[nodiscard]] bool circles_overlap_2d(
    Fixed32 ax, Fixed32 ay, Fixed32 ra,
    Fixed32 bx, Fixed32 by, Fixed32 rb) noexcept {
    const uint64_t dx = detail::abs_raw_u64((ax - bx).raw);
    const uint64_t dy = detail::abs_raw_u64((ay - by).raw);
    const Fixed32 r_sum_f = ra + rb;
    if (r_sum_f.raw <= 0) {
        return false;
    }
    const uint64_t r_sum = static_cast<uint64_t>(r_sum_f.raw);
    if (dx > r_sum || dy > r_sum) {
        return false;
    }
    constexpr uint64_t kSafe = uint64_t{1} << 30;
    if (r_sum >= kSafe) {
        const uint64_t sdx = dx >> 1;
        const uint64_t sdy = dy >> 1;
        const uint64_t sr = r_sum >> 1;
        return (sdx * sdx + sdy * sdy) <= (sr * sr);
    }
    return (dx * dx + dy * dy) <= (r_sum * r_sum);
}

[[nodiscard]] bool is_in_balloon_lift_with_balloons(
    const FighterState& f,
    const SimRules& rules) noexcept {
    if (f.active == 0u || f.action_state != ActionState::Attack ||
        f.special_phase != 1u || f.special_aux == 0u) {
        return false;
    }
    const MoveId mid = static_cast<MoveId>(f.active_move_id);
    return effective_move_def(f, mid, rules).special_behavior ==
           SpecialBehavior::BalloonLift;
}

[[nodiscard]] bool try_pop_balloon_hurtbox(
    Fixed32 hx,
    Fixed32 hy,
    Fixed32 h_rad,
    FighterState& def_f,
    const SimRules& rules) noexcept {
    if (!is_in_balloon_lift_with_balloons(def_f, rules)) {
        return false;
    }
    const Fixed32 balloon_cy = def_f.pos.y + Fixed32::from_ratio(235, 100);
    const Fixed32 balloon_r = Fixed32::from_ratio(62, 100);
    if (!circles_overlap_2d(hx, hy, h_rad, def_f.pos.x, balloon_cy, balloon_r)) {
        return false;
    }
    --def_f.special_aux;
    if (def_f.hitlag_frames < 4u) {
        def_f.hitlag_frames = 4u;
    }
    def_f.special_flags = static_cast<uint8_t>(def_f.special_flags | kSpecialFlagSpecialBurst);
    if (def_f.special_aux == 0u) {
        def_f.helpless = 1u;
        def_f.action_state = ActionState::Fall;
        def_f.active_move_id = static_cast<uint16_t>(MoveId::None);
        def_f.state_frame = 0u;
        def_f.special_phase = 0u;
    }
    return true;
}

[[nodiscard]] bool hitbox_overlaps_defender(
    Fixed32 hx, Fixed32 hy, Fixed32 h_rad,
    const FighterState& def_f,
    const CharacterDef& def_char,
    const SkeletonWorldPose& def_pose) noexcept {
    for (std::size_t h = 0; h < kMaxHurtboxes; ++h) {
        const HurtboxDef& hurt = def_char.hurtboxes[h];
        const Vec3 h_pos = bone_world_point(def_pose, hurt.bone, hurt.local_offset);
        if (circles_overlap_2d(hx, hy, h_rad, h_pos.x, h_pos.y, hurt.radius)) {
            return true;
        }
    }
    // While hanging on a ledge (once invulnerability expires), the hands gripping the ledge lip
    // are exposed to low ledge-poking attacks (matching the sculpted gauntlets on the ledge corner).
    if (def_f.action_state == ActionState::LedgeHang) {
        const Fixed32 kLedgeHandRadius = Fixed32::from_ratio(22, 100);
        const Vec3 hl = def_pose.bones[static_cast<std::size_t>(BoneId::HandL)].pos;
        const Vec3 hr = def_pose.bones[static_cast<std::size_t>(BoneId::HandR)].pos;
        if (circles_overlap_2d(hx, hy, h_rad, hl.x, hl.y, kLedgeHandRadius) ||
            circles_overlap_2d(hx, hy, h_rad, hr.x, hr.y, kLedgeHandRadius)) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] uint16_t compute_hitlag_frames(Fixed32 damage, Fixed32 hitlag_scale) noexcept {
    int32_t hl_i = floor_int(damage / Fixed32::from_int(3)) + 3;
    if (hl_i < 3) {
        hl_i = 3;
    }
    if (hitlag_scale != Fixed32::one()) {
        hl_i = floor_int(Fixed32::from_int(hl_i) * hitlag_scale);
        if (hl_i < 0) {
            hl_i = 0;
        } else if (hl_i > 65535) {
            hl_i = 65535;
        }
    }
    return static_cast<uint16_t>(hl_i);
}

}  // namespace

Fixed32 compute_knockback(
    Fixed32 post_hit_percent,
    Fixed32 damage,
    Fixed32 weight_factor,
    Fixed32 kb_scaling,
    Fixed32 kb_base,
    Fixed32 ratio) noexcept {
    const int64_t pd_scaled =
        (static_cast<int64_t>(post_hit_percent.raw) * static_cast<int64_t>(damage.raw)) >> kFracBits;
    const Fixed32 pd_div_20 = Fixed32::from_raw(detail::clamp_to_i32(pd_scaled / 20));
    const Fixed32 term = (post_hit_percent / Fixed32::from_int(10)) + pd_div_20;
    const Fixed32 inner =
        (term * weight_factor * Fixed32::from_ratio(14, 10)) + Fixed32::from_int(18);
    return ((inner * kb_scaling) + kb_base) * ratio;
}

void step_combat(GameState& state, const SimRules& rules) noexcept {
    const PhysicsTuning& phys = rules.physics;

    // 1. Evaluate start-of-combat 3D bone poses symmetrically before mutating any state.
    std::array<SkeletonWorldPose, kMaxPlayers> poses{};
    std::array<bool, kMaxPlayers> vulnerable{};
    for (std::size_t i = 0; i < kMaxPlayers; ++i) {
        const FighterState& f = state.fighters[i];
        if (f.active == 0u) {
            continue;
        }
        poses[i] = sample_fighter_pose(f, rules, static_cast<uint16_t>(i * kIdleSlotPhaseStep));
        vulnerable[i] =
            f.invuln_frames == 0u &&
            f.action_state != ActionState::Respawn &&
            f.action_state != ActionState::KoDelay &&
            f.action_state != ActionState::Inactive &&
            f.action_state != ActionState::Swallowed;
    }

    std::array<PendingHit, kMaxPlayers> pending{};
    std::array<bool, kMaxProjectiles> consume_proj{};
    std::array<bool, kMaxProjectiles> reflected_this_frame{};
    std::array<bool, kMaxProjectiles> spawned_this_frame{};

    // 2. Throw release frames hit the currently grabbed partner directly as unblockable.
    for (std::size_t i = 0; i < kMaxPlayers; ++i) {
        FighterState& atk = state.fighters[i];
        if (atk.active == 0u || atk.hitlag_frames > 0u || atk.action_state != ActionState::Attack) {
            continue;
        }
        const MoveId move_id = static_cast<MoveId>(atk.active_move_id);
        if (move_id != MoveId::ForwardThrow && move_id != MoveId::BackThrow &&
            move_id != MoveId::UpThrow && move_id != MoveId::DownThrow) {
            continue;
        }
        const MoveDef& m = effective_move_def(atk, move_id, rules);
        if (m.hitbox_count == 0u || atk.state_frame != m.hitboxes[0].start_frame) {
            continue;
        }
        if (atk.grab_partner < 0 || static_cast<std::size_t>(atk.grab_partner) >= kMaxPlayers) {
            continue;
        }
        const std::size_t victim = static_cast<std::size_t>(atk.grab_partner);
        if (state.fighters[victim].active == 0u || pending[victim].valid) {
            continue;
        }
        const uint8_t mask = static_cast<uint8_t>(1u << victim);
        if ((atk.hit_targets_mask & mask) != 0u) {
            continue;
        }
        atk.hit_targets_mask = static_cast<uint8_t>(atk.hit_targets_mask | mask);
        if (state.stage.ultimates_enabled != 0u) {
            add_overdrive(atk, 65u);
        }
        pending[victim] = PendingHit{
            true, static_cast<int8_t>(i), atk.facing, -1, 0u, static_cast<uint16_t>(move_id), 0u, m.hitboxes[0]};
    }

    // 3. Active projectile reflector deflection (runs before InhaleCopy & projectile hits).
    {
        const Fixed32 kReflectRadius = Fixed32::from_ratio(95, 100);
        const Fixed32 kReflectSpeedClamp = Fixed32::from_ratio(180, 100);
        const Fixed32 kReflectFallbackSpeed = Fixed32::from_ratio(45, 100);

        for (std::size_t p = 0; p < kMaxProjectiles; ++p) {
            ProjectileState& proj = state.projectiles[p];
            if (proj.move_id == kProjMoveIdPsiFirePillar ||
                is_civic_counter_excluded_proj(proj) ||
                (proj.move_id == kProjMoveIdUltimate && proj_is_seismic(proj) &&
                 proj.vel.x.raw == 0 && proj.vel.y.raw == 0)) {
                continue;
            }
            uint8_t flash_chg = 0u;
            if (is_detonating_psi_flash(state, proj, rules, flash_chg)) {
                continue;
            }
            HitboxDef phb{};
            if (!resolve_projectile_hitbox(proj, rules, phb)) {
                continue;
            }
            for (std::size_t d = 0; d < kMaxPlayers; ++d) {
                FighterState& ref_f = state.fighters[d];
                if (ref_f.active == 0u ||
                    static_cast<int8_t>(d) == proj.owner ||
                    ref_f.hitlag_frames > 0u ||
                    (ref_f.special_flags & kSpecialFlagReflector) == 0u) {
                    continue;
                }
                const CharacterDef& ref_char = effective_character_def(ref_f, rules);
                const Fixed32 ref_cy = ref_f.pos.y + (ref_char.ecb_height / Fixed32::from_int(2));
                if (circles_overlap_2d(proj.pos.x, proj.pos.y, phb.radius, ref_f.pos.x, ref_cy, kReflectRadius)) {
                    proj.owner = static_cast<int8_t>(d);
                    if (proj.vel.x.raw != 0) {
                        proj.facing = (proj.vel.x.raw > 0) ? static_cast<int8_t>(-1) : static_cast<int8_t>(1);
                    } else {
                        proj.facing = ref_f.facing;
                    }
                    Fixed32 new_vx = -(proj.vel.x * Fixed32::from_ratio(135, 100));
                    if (new_vx.raw == 0) {
                        new_vx = Fixed32::from_int(proj.facing) * kReflectFallbackSpeed;
                    }
                    proj.vel.x = clamp(new_vx, -kReflectSpeedClamp, kReflectSpeedClamp);
                    uint16_t life = proj.lifetime_frames < 45u ? static_cast<uint16_t>(45u) : proj.lifetime_frames;
                    if (life > 120u) {
                        life = 120u;
                    }
                    proj.lifetime_frames = life;
                    proj.flags = static_cast<uint8_t>(proj.flags | kProjFlagReflected);
                    ref_f.special_flags = static_cast<uint8_t>(ref_f.special_flags | kSpecialFlagReflectBurst);
                    if (ref_f.hitlag_frames < 4u) {
                        ref_f.hitlag_frames = 4u;
                    }
                    if (state.stage.ultimates_enabled != 0u) {
                        add_overdrive(ref_f, 65u);
                    }
                    reflected_this_frame[p] = true;
                    break;
                }
            }
        }
    }

    // 3b. Esper Psi Magnet energy projectile absorption (runs before InhaleCopy & projectile hits).
    {
        const Fixed32 kMagnetRadius = Fixed32::from_ratio(145, 100);
        for (std::size_t p = 0u; p < kMaxProjectiles; ++p) {
            if (consume_proj[p] || reflected_this_frame[p]) {
                continue;
            }
            const ProjectileState& proj = state.projectiles[p];
            if (!is_absorbable_energy_projectile(proj)) {
                continue;
            }
            HitboxDef phb{};
            uint8_t flash_chg = 0u;
            if (is_detonating_psi_flash(state, proj, rules, flash_chg)) {
                phb = resolve_psi_flash_burst_hitbox(flash_chg);
            } else if (!resolve_projectile_hitbox(proj, rules, phb)) {
                continue;
            }
            for (std::size_t d = 0u; d < kMaxPlayers; ++d) {
                FighterState& mag_f = state.fighters[d];
                if (mag_f.active == 0u || static_cast<int8_t>(d) == proj.owner ||
                    mag_f.action_state != ActionState::Attack ||
                    mag_f.special_phase != 0u) {
                    continue;
                }
                const MoveId mid = static_cast<MoveId>(mag_f.active_move_id);
                if (effective_move_def(mag_f, mid, rules).special_behavior !=
                    SpecialBehavior::PsiMagnet) {
                    continue;
                }
                const CharacterDef& mag_char = effective_character_def(mag_f, rules);
                const Fixed32 mag_cy = mag_f.pos.y + (mag_char.ecb_height / Fixed32::from_int(2));
                if (circles_overlap_2d(proj.pos.x, proj.pos.y, phb.radius, mag_f.pos.x, mag_cy, kMagnetRadius)) {
                    const Fixed32 heal = clamp(
                        (phb.damage * Fixed32::from_int(3)) / Fixed32::from_int(2),
                        Fixed32::from_int(8), Fixed32::from_int(25));
                    mag_f.damage = max(Fixed32::zero(), mag_f.damage - heal);
                    mag_f.special_flags = static_cast<uint8_t>(mag_f.special_flags | kSpecialFlagReflectBurst);
                    if (mag_f.hitlag_frames < 4u) {
                        mag_f.hitlag_frames = 4u;
                    }
                    if (state.stage.ultimates_enabled != 0u) {
                        add_overdrive(mag_f, 65u);
                    }
                    consume_proj[p] = true;
                    break;
                }
            }
        }
    }

    // 4. InhaleCopy projectile swallow (in-place SpitStar reuse) & 2-pass symmetric fighter capture into InhaleCarry.
    {
        const Fixed32 kProjSwallowRadius = Fixed32::from_ratio(105, 100);
        const Fixed32 kFighterSwallowRadius = Fixed32::from_ratio(95, 100);

        std::array<bool, kMaxPlayers> swallowed_proj{};
        std::array<int8_t, kMaxPlayers> inh_target{};
        inh_target.fill(-1);
        std::array<uint64_t, kMaxPlayers> inh_dist2{};
        inh_dist2.fill(0u);
        std::array<bool, kMaxPlayers> inh_clash{};

        for (std::size_t i = 0; i < kMaxPlayers; ++i) {
            FighterState& atk = state.fighters[i];
            if (atk.active == 0u || atk.hitlag_frames > 0u ||
                atk.action_state != ActionState::Attack ||
                atk.active_move_id != static_cast<uint16_t>(MoveId::NeutralSpecial) ||
                (atk.special_flags & kSpecialFlagUsingCopy) != 0u ||
                atk.special_phase != 0u ||
                atk.state_frame < 6u || atk.state_frame > 28u) {
                continue;
            }
            const MoveDef& m = effective_move_def(atk, MoveId::NeutralSpecial, rules);
            if (m.special_behavior != SpecialBehavior::InhaleCopy) {
                continue;
            }
            const Fixed32 mouth_x = atk.pos.x + (Fixed32::from_ratio(70, 100) * Fixed32::from_int(atk.facing));
            const Fixed32 mouth_y = atk.pos.y + Fixed32::from_ratio(70, 100);
            uint16_t rec_frame = (m.total_frames > 8u)
                                     ? static_cast<uint16_t>(m.total_frames - 8u)
                                     : m.total_frames;
            if (rec_frame < 29u) {
                rec_frame = 29u;
            }
            if (rec_frame > m.total_frames) {
                rec_frame = m.total_frames;
            }

            for (std::size_t p = 0; p < kMaxProjectiles; ++p) {
                ProjectileState& proj = state.projectiles[p];
                if (proj.active == 0u || consume_proj[p] || reflected_this_frame[p] ||
                    spawned_this_frame[p] || proj.owner == static_cast<int8_t>(i) ||
                    is_civic_counter_excluded_proj(proj)) {
                    continue;
                }
                if (circles_overlap_2d(mouth_x, mouth_y, kProjSwallowRadius,
                                       proj.pos.x, proj.pos.y, Fixed32::from_ratio(1, 100))) {
                    proj.owner = static_cast<int8_t>(i);
                    proj.facing = atk.facing;
                    proj.move_id = static_cast<uint16_t>(MoveId::NeutralSpecialProjectile);
                    proj.flags = make_proj_flags(atk.character_id, kProjFlagSpitStar);
                    proj.pos = Vec2{
                        mouth_x + (Fixed32::from_ratio(25, 100) * Fixed32::from_int(atk.facing)),
                        mouth_y,
                    };
                    proj.vel = Vec2{
                        Fixed32::from_ratio(58, 100) * Fixed32::from_int(atk.facing),
                        Fixed32::zero(),
                    };
                    proj.lifetime_frames = 50u;
                    proj.active = 1u;
                    consume_proj[p] = false;
                    spawned_this_frame[p] = true;

                    atk.damage = max(Fixed32::zero(), atk.damage - Fixed32::from_int(4));
                    atk.special_flags = static_cast<uint8_t>(atk.special_flags | kSpecialFlagCopyBurst);
                    atk.special_phase = 1u;
                    atk.state_frame = rec_frame;
                    swallowed_proj[i] = true;
                    break;
                }
            }
            if (swallowed_proj[i] || atk.state_frame < 7u) {
                continue;
            }

            int8_t best_d = -1;
            uint64_t best_d2 = UINT64_MAX;
            for (std::size_t d = 0; d < kMaxPlayers; ++d) {
                if (d == i || !vulnerable[d] || pending[d].valid) {
                    continue;
                }
                const uint8_t bit = static_cast<uint8_t>(1u << d);
                if ((atk.hit_targets_mask & bit) != 0u) {
                    continue;
                }
                const FighterState& def_f = state.fighters[d];
                if (def_f.action_state == ActionState::Shield ||
                    def_f.action_state == ActionState::Grabbed ||
                    def_f.action_state == ActionState::GrabHold ||
                    def_f.action_state == ActionState::InhaleCarry ||
                    def_f.action_state == ActionState::Swallowed ||
                    def_f.action_state == ActionState::SpitStar ||
                    def_f.action_state == ActionState::LedgeHang ||
                    def_f.action_state == ActionState::LedgeClimb) {
                    continue;
                }
                const CharacterDef& def_char = effective_character_def(def_f, rules);
                const Fixed32 cy = def_f.pos.y + (def_char.ecb_height / Fixed32::from_int(2));
                if (circles_overlap_2d(mouth_x, mouth_y, kFighterSwallowRadius,
                                       def_f.pos.x, cy, Fixed32::from_ratio(1, 100))) {
                    const uint64_t d2 = dist_sq_2d(mouth_x, mouth_y, def_f.pos.x, cy);
                    if (best_d < 0 || d2 < best_d2) {
                        best_d = static_cast<int8_t>(d);
                        best_d2 = d2;
                    }
                }
            }
            inh_target[i] = best_d;
            inh_dist2[i] = best_d2;
        }

        // Pass 2a: Mutual same-tick mirror inhales clash symmetrically (zero slot-index bias).
        for (std::size_t a = 0; a < kMaxPlayers; ++a) {
            if (inh_target[a] < 0) {
                continue;
            }
            const std::size_t ta = static_cast<std::size_t>(inh_target[a]);
            if (inh_target[ta] == static_cast<int8_t>(a)) {
                inh_clash[a] = true;
                inh_clash[ta] = true;
            }
        }
        for (std::size_t a = 0; a < kMaxPlayers; ++a) {
            if (inh_clash[a] ||
                (inh_target[a] >= 0 && inh_clash[static_cast<std::size_t>(inh_target[a])])) {
                inh_target[a] = -1;
            }
        }

        // Pass 2b: Multi-inhaler contention on same victim -> closest wins; tie clashes both.
        for (std::size_t t = 0; t < kMaxPlayers; ++t) {
            uint64_t best_d2 = UINT64_MAX;
            int best_count = 0;
            for (std::size_t a = 0; a < kMaxPlayers; ++a) {
                if (inh_target[a] != static_cast<int8_t>(t)) {
                    continue;
                }
                if (inh_dist2[a] < best_d2) {
                    best_d2 = inh_dist2[a];
                    best_count = 1;
                } else if (inh_dist2[a] == best_d2) {
                    ++best_count;
                }
            }
            if (best_count == 0) {
                continue;
            }
            for (std::size_t a = 0; a < kMaxPlayers; ++a) {
                if (inh_target[a] != static_cast<int8_t>(t)) {
                    continue;
                }
                if (best_count > 1) {
                    if (inh_dist2[a] == best_d2) {
                        inh_clash[a] = true;
                    }
                    inh_target[a] = -1;
                } else if (inh_dist2[a] != best_d2) {
                    inh_target[a] = -1;
                }
            }
        }

        // Pass 2c: Apply mirror inhale clashes and confirmed captures into InhaleCarry / Swallowed.
        constexpr uint8_t kClearInhaleSpecialFlags = static_cast<uint8_t>(
            ~(kSpecialFlagReflector | kSpecialFlagArmor | kSpecialFlagUsingCopy | kSpecialFlagCounterStance));
        for (std::size_t i = 0; i < kMaxPlayers; ++i) {
            if (inh_clash[i]) {
                FighterState& f = state.fighters[i];
                const MoveDef& m = effective_move_def(f, MoveId::NeutralSpecial, rules);
                uint16_t rec_frame = (m.total_frames > 8u)
                                         ? static_cast<uint16_t>(m.total_frames - 8u)
                                         : m.total_frames;
                if (rec_frame < 29u) {
                    rec_frame = 29u;
                }
                if (rec_frame > m.total_frames) {
                    rec_frame = m.total_frames;
                }
                f.vel = Vec2{
                    Fixed32::from_int(-f.facing) * Fixed32::from_ratio(22, 100),
                    Fixed32::from_ratio(18, 100),
                };
                f.knockback_vel = Vec2::zero();
                f.grounded = 0u;
                if (f.hitlag_frames < 5u) {
                    f.hitlag_frames = 5u;
                }
                f.special_phase = 1u;
                f.state_frame = rec_frame;
                f.special_flags = static_cast<uint8_t>(f.special_flags | kSpecialFlagSpecialBurst);
                continue;
            }
            if (inh_target[i] < 0) {
                continue;
            }
            const std::size_t d = static_cast<std::size_t>(inh_target[i]);
            if (inh_clash[d] || pending[d].valid || !vulnerable[d]) {
                continue;
            }
            FighterState& atk = state.fighters[i];
            FighterState& vic = state.fighters[d];

            drop_held_item(state, d, false);
            release_ledge(state, d);
            release_grab_pair(state, d, rules);

            int32_t hold_i = 75 + floor_int(vic.damage * Fixed32::from_ratio(90, 100));
            if (hold_i < 75) {
                hold_i = 75;
            } else if (hold_i > 210) {
                hold_i = 210;
            }
            const uint16_t hold = static_cast<uint16_t>(hold_i);

            atk.action_state = ActionState::InhaleCarry;
            atk.active_move_id = static_cast<uint16_t>(MoveId::None);
            atk.state_frame = 0u;
            atk.hit_targets_mask = 0u;
            atk.grab_partner = static_cast<int8_t>(d);
            atk.grab_timer = hold;
            atk.release_charge = 0u;
            atk.special_angle = 0u;
            atk.special_phase = 0u;
            atk.special_aux = (atk.grounded == 0u) ? static_cast<uint8_t>(1u) : static_cast<uint8_t>(0u);
            atk.special_flags = static_cast<uint8_t>(
                (atk.special_flags & kClearInhaleSpecialFlags) | kSpecialFlagSpecialBurst);

            if (vic.action_state == ActionState::SpecialCharge && vic.special_phase == 1u) {
                vic.special_charge = 0u;
            }
            vic.action_state = ActionState::Swallowed;
            vic.active_move_id = static_cast<uint16_t>(MoveId::None);
            vic.state_frame = 0u;
            vic.hit_targets_mask = 0u;
            vic.grab_partner = static_cast<int8_t>(i);
            vic.grab_timer = hold;
            vic.pos = atk.pos;
            vic.vel = Vec2::zero();
            vic.knockback_vel = Vec2::zero();
            vic.grounded = 0u;
            vic.fast_falling = 0u;
            vic.helpless = 0u;
            vic.hitlag_frames = 0u;
            vic.hitstun_frames = 0u;
            vic.release_charge = 0u;
            vic.special_angle = 0u;
            vic.special_phase = 0u;
            vic.special_aux = 0u;
            vic.special_flags = static_cast<uint8_t>(vic.special_flags & kClearInhaleSpecialFlags);
            vic.strong_charge = 0u;
            vulnerable[d] = false;
        }
    }

    // 4b. 2-pass symmetric CommandGrabRise latch & clash resolution (beats Shield & same-tick melee).
    {
        std::array<int8_t, kMaxPlayers> cmd_target{};
        cmd_target.fill(-1);
        std::array<uint64_t, kMaxPlayers> cmd_dist2{};
        cmd_dist2.fill(0u);
        std::array<bool, kMaxPlayers> cmd_clash{};

        for (std::size_t i = 0; i < kMaxPlayers; ++i) {
            const FighterState& atk = state.fighters[i];
            if (atk.active == 0u || atk.hitlag_frames > 0u ||
                atk.action_state != ActionState::Attack ||
                atk.special_phase != 0u ||
                atk.state_frame < 4u || atk.state_frame > 18u) {
                continue;
            }
            const MoveId move_id = static_cast<MoveId>(atk.active_move_id);
            const MoveDef& m = effective_move_def(atk, move_id, rules);
            if (m.special_behavior != SpecialBehavior::CommandGrabRise) {
                continue;
            }
            std::array<HitboxDef, kMaxHitboxesPerMove> grab_hbs{};
            const uint8_t gc = resolve_active_move_hitboxes(atk, move_id, rules, grab_hbs);
            int8_t best_d = -1;
            uint64_t best_d2 = UINT64_MAX;
            for (std::size_t d = 0; d < kMaxPlayers; ++d) {
                if (d == i || !vulnerable[d] || pending[d].valid) {
                    continue;
                }
                const uint8_t bit = static_cast<uint8_t>(1u << d);
                if ((atk.hit_targets_mask & bit) != 0u) {
                    continue;
                }
                const FighterState& def_f = state.fighters[d];
                if (def_f.action_state == ActionState::Grabbed ||
                    def_f.action_state == ActionState::GrabHold) {
                    continue;
                }
                const CharacterDef& def_char = effective_character_def(def_f, rules);
                bool hit_any = false;
                for (uint8_t h = 0u; h < gc; ++h) {
                    const Vec3 hp = bone_world_point(poses[i], grab_hbs[h].bone, grab_hbs[h].local_offset);
                    if (hitbox_overlaps_defender(hp.x, hp.y, grab_hbs[h].radius, def_f, def_char, poses[d])) {
                        hit_any = true;
                        break;
                    }
                }
                if (hit_any) {
                    const uint64_t d2 = dist_sq_2d(atk.pos.x, atk.pos.y, def_f.pos.x, def_f.pos.y);
                    if (best_d < 0 || d2 < best_d2) {
                        best_d = static_cast<int8_t>(d);
                        best_d2 = d2;
                    }
                }
            }
            cmd_target[i] = best_d;
            cmd_dist2[i] = best_d2;
        }

        // Pass 2a: Detect all mutual grabs symmetrically from the unmodified cmd_target snapshot.
        for (std::size_t a = 0; a < kMaxPlayers; ++a) {
            if (cmd_target[a] < 0) {
                continue;
            }
            const std::size_t ta = static_cast<std::size_t>(cmd_target[a]);
            if (cmd_target[ta] == static_cast<int8_t>(a)) {
                cmd_clash[a] = true;
                cmd_clash[ta] = true;
            }
        }
        for (std::size_t a = 0; a < kMaxPlayers; ++a) {
            if (cmd_clash[a] ||
                (cmd_target[a] >= 0 && cmd_clash[static_cast<std::size_t>(cmd_target[a])])) {
                cmd_target[a] = -1;
            }
        }

        // Pass 2b: Resolve same-target multi-contender distance priority/ties per defender (slot-order invariant).
        for (std::size_t t = 0; t < kMaxPlayers; ++t) {
            uint64_t best_d2 = UINT64_MAX;
            int best_count = 0;
            for (std::size_t a = 0; a < kMaxPlayers; ++a) {
                if (cmd_target[a] != static_cast<int8_t>(t)) {
                    continue;
                }
                if (cmd_dist2[a] < best_d2) {
                    best_d2 = cmd_dist2[a];
                    best_count = 1;
                } else if (cmd_dist2[a] == best_d2) {
                    ++best_count;
                }
            }
            if (best_count == 0) {
                continue;
            }
            for (std::size_t a = 0; a < kMaxPlayers; ++a) {
                if (cmd_target[a] != static_cast<int8_t>(t)) {
                    continue;
                }
                if (best_count > 1) {
                    if (cmd_dist2[a] == best_d2) {
                        cmd_clash[a] = true;
                    }
                    cmd_target[a] = -1;
                } else if (cmd_dist2[a] != best_d2) {
                    cmd_target[a] = -1;
                }
            }
        }

        for (std::size_t i = 0; i < kMaxPlayers; ++i) {
            if (cmd_clash[i]) {
                FighterState& f = state.fighters[i];
                f.vel = Vec2{
                    Fixed32::from_int(-f.facing) * Fixed32::from_ratio(22, 100),
                    Fixed32::from_ratio(28, 100),
                };
                f.knockback_vel = Vec2::zero();
                if (f.hitlag_frames < 6u) {
                    f.hitlag_frames = 6u;
                }
                f.helpless = 0u;
                f.grounded = 0u;
                f.special_angle = 0u;
                f.special_phase = 0u;
                f.special_aux = 0u;
                f.special_flags = static_cast<uint8_t>(f.special_flags | kSpecialFlagSpecialBurst);
                f.action_state = ActionState::Fall;
                f.active_move_id = static_cast<uint16_t>(MoveId::None);
                f.state_frame = 0u;
                vulnerable[i] = false;
                continue;
            }
            if (cmd_target[i] < 0) {
                continue;
            }
            const std::size_t d = static_cast<std::size_t>(cmd_target[i]);
            if (cmd_clash[d] || pending[d].valid) {
                continue;
            }
            FighterState& atk = state.fighters[i];
            atk.special_phase = 1u;
            atk.state_frame = 0u;
            atk.vel = Vec2::zero();
            atk.knockback_vel = Vec2::zero();
            if (atk.invuln_frames < 14u) {
                atk.invuln_frames = 14u;
            }
            if (atk.hitlag_frames < 8u) {
                atk.hitlag_frames = 8u;
            }
            atk.helpless = 0u;
            atk.hit_targets_mask = static_cast<uint8_t>(atk.hit_targets_mask | static_cast<uint8_t>(1u << d));
            atk.special_flags = static_cast<uint8_t>(atk.special_flags | kSpecialFlagSpecialBurst);
            vulnerable[i] = false;

            HitboxDef blast_hb{};
            blast_hb.damage = Fixed32::from_int(15);
            blast_hb.kb_base = Fixed32::from_int(38);
            blast_hb.kb_scaling = Fixed32::from_ratio(104, 100);
            blast_hb.launch_angle = degrees_to_bam(52);
            blast_hb.unblockable = 1u;
            pending[d] = PendingHit{
                true, static_cast<int8_t>(i), atk.facing, -1, 10u,
                static_cast<uint16_t>(atk.active_move_id), 0u, blast_hb};
        }
    }

    // 4c. SpitStar bowling hitbox (3-6P: bowls through other fighters, never hits self or spitter).
    {
        const Fixed32 kStarRadius = Fixed32::from_ratio(85, 100);
        HitboxDef bowl_hb{};
        bowl_hb.damage = Fixed32::from_int(12);
        bowl_hb.kb_base = Fixed32::from_int(42);
        bowl_hb.kb_scaling = Fixed32::from_ratio(85, 100);
        bowl_hb.launch_angle = degrees_to_bam(34);

        for (std::size_t i = 0; i < kMaxPlayers; ++i) {
            FighterState& star = state.fighters[i];
            if (star.active == 0u || star.hitlag_frames > 0u ||
                star.action_state != ActionState::SpitStar) {
                continue;
            }
            const int8_t spitter = (star.special_aux < static_cast<uint8_t>(kMaxPlayers))
                                       ? static_cast<int8_t>(star.special_aux)
                                       : static_cast<int8_t>(-1);
            const Fixed32 star_x = star.pos.x;
            const Fixed32 star_y = star.pos.y + Fixed32::from_ratio(55, 100);
            for (std::size_t d = 0; d < kMaxPlayers; ++d) {
                if (d == i || static_cast<int8_t>(d) == spitter || !vulnerable[d] || pending[d].valid) {
                    continue;
                }
                const uint8_t bit = static_cast<uint8_t>(1u << d);
                if ((star.hit_targets_mask & bit) != 0u) {
                    continue;
                }
                const CharacterDef& def_char = effective_character_def(state.fighters[d], rules);
                if (hitbox_overlaps_defender(star_x, star_y, kStarRadius, state.fighters[d], def_char, poses[d])) {
                    star.hit_targets_mask = static_cast<uint8_t>(star.hit_targets_mask | bit);
                    const int8_t atk_credit = (spitter >= 0) ? spitter : static_cast<int8_t>(i);
                    pending[d] = PendingHit{
                        true, atk_credit, star.facing, 0, 0u,
                        static_cast<uint16_t>(MoveId::NeutralSpecial), 0u, bowl_hb};
                }
            }
        }
    }

    // 5. Active melee & grab hitboxes attached to 3D skeleton bones.
    for (std::size_t i = 0; i < kMaxPlayers; ++i) {
        FighterState& atk = state.fighters[i];
        if (atk.active == 0u || atk.hitlag_frames > 0u) {
            continue;
        }
        const bool attacking =
            atk.action_state == ActionState::Attack ||
            atk.action_state == ActionState::LedgeAttack ||
            atk.action_state == ActionState::Grab;
        if (!attacking) {
            continue;
        }
        const MoveId move_id = static_cast<MoveId>(atk.active_move_id);
        if (move_id == MoveId::None ||
            move_id == MoveId::ForwardThrow || move_id == MoveId::BackThrow ||
            move_id == MoveId::UpThrow || move_id == MoveId::DownThrow) {
            continue;
        }
        const MoveDef& m = effective_move_def(atk, move_id, rules);
        if (m.special_behavior == SpecialBehavior::CommandGrabRise) {
            continue;
        }
        uint16_t hit_move_id = static_cast<uint16_t>(move_id);
        switch (m.special_behavior) {
            case SpecialBehavior::HydroSlide: hit_move_id = kProjMoveIdHydroSlide; break;
            case SpecialBehavior::HydroSpiral: hit_move_id = kProjMoveIdHydroSpiral; break;
            case SpecialBehavior::VineTether: hit_move_id = kProjMoveIdVineTether; break;
            case SpecialBehavior::FlareBlitz: hit_move_id = kProjMoveIdFlareBlitz; break;
            case SpecialBehavior::PyroAscent: hit_move_id = kProjMoveIdPyroAscent; break;
            default: break;
        }

        std::array<HitboxDef, kMaxHitboxesPerMove> active_hbs{};
        const uint8_t active_hb_count = resolve_active_move_hitboxes(atk, move_id, rules, active_hbs);
        if (active_hb_count == 0u) {
            continue;
        }

        // Evaluate hitboxes in ascending priority order (lower priority value wins ties).
        int32_t prev_prio = -1;
        while (true) {
            int32_t next_prio = 256;
            for (uint8_t h = 0u; h < active_hb_count; ++h) {
                const int32_t pv = static_cast<int32_t>(active_hbs[h].priority);
                if (pv > prev_prio && pv < next_prio) {
                    next_prio = pv;
                }
            }
            if (next_prio > 255) {
                break;
            }
            prev_prio = next_prio;

            for (uint8_t h = 0u; h < active_hb_count; ++h) {
                HitboxDef hb = active_hbs[h];
                if (static_cast<int32_t>(hb.priority) != next_prio) {
                    continue;
                }
                if (atk.overclock_frames > 0u && hb.is_grab == 0u) {
                    hb.damage = (hb.damage * Fixed32::from_int(6)) / Fixed32::from_int(5);
                    hb.kb_base = (hb.kb_base * Fixed32::from_int(6)) / Fixed32::from_int(5);
                    hb.kb_scaling = (hb.kb_scaling * Fixed32::from_int(6)) / Fixed32::from_int(5);
                }
                const Vec3 hb_pos = bone_world_point(poses[i], hb.bone, hb.local_offset);

                // Fighter melee hitboxes can shatter DataCrates or detonate PulseMines & VoidBombs
                if (hb.is_grab == 0u) {
                    for (std::size_t s = 0u; s < kMaxItems; ++s) {
                        ItemState& it = state.items[s];
                        if (it.phase != ItemPhase::Grounded && it.phase != ItemPhase::Falling &&
                            it.phase != ItemPhase::Armed) {
                            continue;
                        }
                        if (it.kind != ItemKind::DataCrate &&
                            it.kind != ItemKind::PulseMine &&
                            it.kind != ItemKind::VoidBomb) {
                            continue;
                        }
                        if ((it.flags & kItemFlagPickupGrace) != 0u) {
                            continue;
                        }
                        const Fixed32 ir = (it.kind == ItemKind::DataCrate)
                                               ? Fixed32::from_ratio(55, 100)
                                               : Fixed32::from_ratio(45, 100);
                        const Fixed32 top_y = (it.kind == ItemKind::DataCrate)
                                                  ? (it.pos.y + Fixed32::from_ratio(95, 100))
                                                  : (it.pos.y + Fixed32::from_ratio(80, 100));
                        const Fixed32 item_cy = clamp(hb_pos.y, it.pos.y + Fixed32::from_ratio(20, 100), top_y);
                        if (!circles_overlap_2d(hb_pos.x, hb_pos.y, hb.radius, it.pos.x, item_cy, ir)) {
                            continue;
                        }
                        if (it.kind == ItemKind::DataCrate) {
                            const uint8_t bit = static_cast<uint8_t>(1u << i);
                            if ((it.hit_targets_mask & bit) != 0u) {
                                continue;
                            }
                            it.hit_targets_mask = static_cast<uint8_t>(it.hit_targets_mask | bit);
                            const int32_t dmg_hp = (round_int(hb.damage) > 1) ? round_int(hb.damage) : 1;
                            if (static_cast<uint32_t>(dmg_hp) >= it.aux) {
                                it.aux = 0u;
                                it.phase = ItemPhase::Exploding;
                                it.hit_targets_mask = 0u;
                                if ((it.flags & kItemFlagVolatileCrate) != 0u) {
                                    it.flags = static_cast<uint8_t>(it.flags | kItemFlagBlastHitsAll);
                                }
                            } else {
                                it.aux = static_cast<uint16_t>(it.aux - static_cast<uint16_t>(dmg_hp));
                            }
                        } else {
                            // PulseMine or VoidBomb struck by melee explodes hitting everyone in range!
                            it.phase = ItemPhase::Exploding;
                            it.flags = static_cast<uint8_t>(it.flags | kItemFlagBlastHitsAll);
                            it.hit_targets_mask = 0u;
                        }
                    }
                }

                for (std::size_t d = 0; d < kMaxPlayers; ++d) {
                    if (d == i || !vulnerable[d] || pending[d].valid) {
                        continue;
                    }
                    const uint8_t bit = static_cast<uint8_t>(1u << d);
                    if ((atk.hit_targets_mask & bit) != 0u) {
                        continue;
                    }
                    const FighterState& def_f = state.fighters[d];
                    if (hb.is_grab != 0u) {
                        if (def_f.grounded == 0u ||
                            def_f.action_state == ActionState::Grabbed ||
                            def_f.action_state == ActionState::GrabHold) {
                            continue;
                        }
                    }
                    const CharacterDef& def_char = effective_character_def(def_f, rules);
                    if (hitbox_overlaps_defender(hb_pos.x, hb_pos.y, hb.radius, def_f, def_char, poses[d])) {
                        atk.hit_targets_mask = static_cast<uint8_t>(atk.hit_targets_mask | bit);
                        const uint8_t extra_hl =
                            (atk.strong_charge > 0u && is_chargeable_strong_move(move_id) && hb.is_grab == 0u)
                                ? static_cast<uint8_t>(3u + (static_cast<uint32_t>(atk.strong_charge) * 3u) / 60u)
                                : static_cast<uint8_t>(0u);
                        pending[d] = PendingHit{
                            true, static_cast<int8_t>(i), atk.facing, -1, 0u,
                            hit_move_id, extra_hl, hb};
                    } else if (hb.is_grab == 0u &&
                               try_pop_balloon_hurtbox(hb_pos.x, hb_pos.y, hb.radius,
                                                       state.fighters[d], rules)) {
                        atk.hit_targets_mask = static_cast<uint8_t>(atk.hit_targets_mask | bit);
                        if (atk.hitlag_frames < 4u) {
                            atk.hitlag_frames = 4u;
                        }
                    }
                }
            }
        }
    }

    // 5b. Active Ultimate melee/beam attacks (Vanguard Aegis Hyperbeam, Striker Crimson Overdrive & Civic Tower Blitz).
    for (std::size_t i = 0u; i < kMaxPlayers; ++i) {
        FighterState& atk = state.fighters[i];
        if (atk.active == 0u || atk.hitlag_frames > 0u ||
            atk.action_state != ActionState::Ultimate || atk.special_phase != 1u) {
            continue;
        }
        const CharacterId cid = atk.character_id;
        if (cid == CharacterId::Striker) {
            if (atk.special_aux == 0u && atk.state_frame >= 11u && atk.state_frame <= 24u) {
                const Fixed32 chest_y = atk.pos.y + Fixed32::from_ratio(95, 100);
                for (std::size_t d = 0u; d < kMaxPlayers; ++d) {
                    if (d == i || !vulnerable[d] || pending[d].valid) {
                        continue;
                    }
                    const CharacterDef& dc = effective_character_def(state.fighters[d], rules);
                    if (hitbox_overlaps_defender(atk.pos.x, chest_y, Fixed32::from_ratio(85, 100),
                                                 state.fighters[d], dc, poses[d])) {
                        atk.special_aux = static_cast<uint8_t>(d + 1u);
                        atk.state_frame = 25u;
                        atk.hit_targets_mask = 0u;
                        atk.vel = Vec2::zero();
                        if (atk.invuln_frames < 28u) {
                            atk.invuln_frames = 28u;
                        }
                        HitboxDef hb{};
                        hb.damage = Fixed32::from_int(5);
                        hb.kb_base = Fixed32::from_int(8);
                        hb.kb_scaling = Fixed32::from_ratio(8, 100);
                        hb.launch_angle = degrees_to_bam(75);
                        pending[d] = PendingHit{true, static_cast<int8_t>(i), atk.facing, -1, 4u,
                                                kProjMoveIdUltimate, 0u, hb};
                        break;
                    }
                }
            } else if (atk.special_aux > 0u &&
                       (atk.state_frame == 29u || atk.state_frame == 33u ||
                        atk.state_frame == 37u || atk.state_frame == 41u)) {
                const std::size_t vic = static_cast<std::size_t>(atk.special_aux - 1u);
                const bool vic_trapped =
                    vic < kMaxPlayers && state.fighters[vic].active != 0u &&
                    (state.fighters[vic].action_state == ActionState::Hitlag ||
                     state.fighters[vic].action_state == ActionState::Hitstun);
                if (!vic_trapped) {
                    atk.special_aux = 0u;
                } else if (vulnerable[vic] && !pending[vic].valid) {
                    const uint8_t flurry_idx = static_cast<uint8_t>((atk.state_frame - 29u) / 4u);
                    const uint8_t flurry_bit = static_cast<uint8_t>(1u << flurry_idx);
                    if ((atk.hit_targets_mask & flurry_bit) == 0u) {
                        atk.hit_targets_mask = static_cast<uint8_t>(atk.hit_targets_mask | flurry_bit);
                        const bool final_hit = (atk.state_frame == 41u);
                        if (!final_hit) {
                            const Vec2 desired{
                                atk.pos.x + Fixed32::from_int(atk.facing) * Fixed32::from_ratio(115, 100),
                                atk.pos.y,
                            };
                            const StageDef& st = rules.stage(static_cast<StageId>(state.stage.stage_id));
                            apply_external_fighter_pull(
                                state.fighters[vic],
                                desired.x - state.fighters[vic].pos.x,
                                desired.y - state.fighters[vic].pos.y,
                                effective_character_def(state.fighters[vic], rules),
                                st);
                        }
                        HitboxDef hb{};
                        hb.damage = Fixed32::from_int(final_hit ? 16 : 5);
                        hb.kb_base = Fixed32::from_int(final_hit ? 52 : 8);
                        hb.kb_scaling = Fixed32::from_ratio(final_hit ? 124 : 8, 100);
                        hb.launch_angle = degrees_to_bam(final_hit ? 72 : 75);
                        pending[vic] = PendingHit{true, static_cast<int8_t>(i), atk.facing, -1, 4u,
                                                  kProjMoveIdUltimate, 0u, hb};
                    }
                }
            }
        } else if (cid == CharacterId::Civic) {
            // Tower Blitz: lunge catch frames 11..24, 4 bit-latched prism-wall slams (29, 33, 37, 41), total 37%
            if (atk.special_aux == 0u && atk.state_frame >= 11u && atk.state_frame <= 24u) {
                const Fixed32 chest_y = atk.pos.y + Fixed32::from_ratio(95, 100);
                for (std::size_t d = 0u; d < kMaxPlayers; ++d) {
                    if (d == i || !vulnerable[d] || pending[d].valid) {
                        continue;
                    }
                    const CharacterDef& dc = effective_character_def(state.fighters[d], rules);
                    if (hitbox_overlaps_defender(atk.pos.x, chest_y, Fixed32::from_ratio(85, 100),
                                                 state.fighters[d], dc, poses[d])) {
                        atk.special_aux = static_cast<uint8_t>(d + 1u);
                        atk.state_frame = 25u;
                        atk.hit_targets_mask = 0u;
                        atk.vel = Vec2::zero();
                        if (atk.invuln_frames < 28u) {
                            atk.invuln_frames = 28u;
                        }
                        HitboxDef hb{};
                        hb.damage = Fixed32::from_int(5);
                        hb.kb_base = Fixed32::from_int(8);
                        hb.kb_scaling = Fixed32::from_ratio(8, 100);
                        hb.launch_angle = degrees_to_bam(75);
                        pending[d] = PendingHit{true, static_cast<int8_t>(i), atk.facing, -1, 4u,
                                                kProjMoveIdUltimate, 0u, hb};
                        break;
                    }
                }
            } else if (atk.special_aux > 0u &&
                       (atk.state_frame == 29u || atk.state_frame == 33u ||
                        atk.state_frame == 37u || atk.state_frame == 41u)) {
                const std::size_t vic = static_cast<std::size_t>(atk.special_aux - 1u);
                const bool vic_trapped =
                    vic < kMaxPlayers && state.fighters[vic].active != 0u &&
                    (state.fighters[vic].action_state == ActionState::Hitlag ||
                     state.fighters[vic].action_state == ActionState::Hitstun);
                if (!vic_trapped) {
                    atk.special_aux = 0u;
                } else if (vulnerable[vic] && !pending[vic].valid) {
                    const uint8_t flurry_idx = static_cast<uint8_t>((atk.state_frame - 29u) / 4u);
                    const uint8_t flurry_bit = static_cast<uint8_t>(1u << flurry_idx);
                    if ((atk.hit_targets_mask & flurry_bit) == 0u) {
                        atk.hit_targets_mask = static_cast<uint8_t>(atk.hit_targets_mask | flurry_bit);
                        const bool final_hit = (atk.state_frame == 41u);
                        if (!final_hit) {
                            const Vec2 desired{
                                atk.pos.x + Fixed32::from_int(atk.facing) * Fixed32::from_ratio(115, 100),
                                atk.pos.y,
                            };
                            const StageDef& st = rules.stage(static_cast<StageId>(state.stage.stage_id));
                            apply_external_fighter_pull(
                                state.fighters[vic],
                                desired.x - state.fighters[vic].pos.x,
                                desired.y - state.fighters[vic].pos.y,
                                effective_character_def(state.fighters[vic], rules),
                                st);
                        }
                        HitboxDef hb{};
                        hb.damage = Fixed32::from_int(final_hit ? 17 : 5);
                        hb.kb_base = Fixed32::from_int(final_hit ? 54 : 8);
                        hb.kb_scaling = Fixed32::from_ratio(final_hit ? 126 : 8, 100);
                        hb.launch_angle = degrees_to_bam(final_hit ? 74 : 78);
                        pending[vic] = PendingHit{true, static_cast<int8_t>(i), atk.facing, -1, 4u,
                                                  kProjMoveIdUltimate, 0u, hb};
                    }
                }
            }
        } else if (cid == CharacterId::Fluxo) {
            // Tri-Core Convergence: 6 waves (18,24,30,36,42,48) across 16u x +-1.85u beam corridor.
            // Latch wave_bit AFTER the inner defender loop so all overlapping FFA targets are hit once per wave.
            const uint16_t sf = atk.state_frame;
            if (sf != 18u && sf != 24u && sf != 30u && sf != 36u && sf != 42u && sf != 48u) {
                continue;
            }
            const uint8_t wave_idx = static_cast<uint8_t>((sf - 18u) / 6u);
            const uint8_t wave_bit = static_cast<uint8_t>(1u << wave_idx);
            if ((atk.hit_targets_mask & wave_bit) != 0u) {
                continue;
            }
            const bool final_wave = (wave_idx == 5u);
            const Fixed32 chest_y =
                atk.pos.y + (effective_character_def(atk, rules).ecb_height / Fixed32::from_int(2));
            const Fixed32 bx0 = (atk.facing > 0) ? (atk.pos.x + Fixed32::from_ratio(40, 100))
                                                 : (atk.pos.x - Fixed32::from_int(16));
            const Fixed32 bx1 = (atk.facing > 0) ? (atk.pos.x + Fixed32::from_int(16))
                                                 : (atk.pos.x - Fixed32::from_ratio(40, 100));
            const Fixed32 by0 = chest_y - Fixed32::from_ratio(185, 100);
            const Fixed32 by1 = chest_y + Fixed32::from_ratio(185, 100);
            HitboxDef hb{};
            hb.damage = Fixed32::from_int(final_wave ? 20 : 4);
            hb.kb_base = Fixed32::from_int(final_wave ? 56 : 12);
            hb.kb_scaling = Fixed32::from_ratio(final_wave ? 128 : 10, 100);
            hb.launch_angle = degrees_to_bam(36);
            for (std::size_t d = 0u; d < kMaxPlayers; ++d) {
                if (d == i || !vulnerable[d] || pending[d].valid) {
                    continue;
                }
                const FighterState& df = state.fighters[d];
                const CharacterDef& dc = effective_character_def(df, rules);
                const bool overlap =
                    (df.pos.x + dc.ecb_half_width) >= bx0 &&
                    (df.pos.x - dc.ecb_half_width) <= bx1 &&
                    (df.pos.y + dc.ecb_height) >= by0 &&
                    df.pos.y <= by1;
                if (overlap) {
                    // projectile_slot=0 is a non-negative sentinel (>= 0) to suppress attacker hitlag freeze; never indexed into state.projectiles.
                    pending[d] = PendingHit{true, static_cast<int8_t>(i), atk.facing, 0, 0u,
                                            kProjMoveIdUltimate, 0u, hb};
                }
            }
            atk.hit_targets_mask = static_cast<uint8_t>(atk.hit_targets_mask | wave_bit);
        } else if (cid != CharacterId::Blitz && cid != CharacterId::Zephyr &&
                   cid != CharacterId::Titan && cid != CharacterId::Quake &&
                   cid != CharacterId::Esper && cid != CharacterId::Civic &&
                   cid != CharacterId::Fluxo) {
            // Vanguard (and Custom slots): Aegis Hyperbeam horizontal multi-hit beam
            const bool multi_tick = (atk.state_frame == 12u || atk.state_frame == 18u ||
                                     atk.state_frame == 24u || atk.state_frame == 30u);
            const bool final_tick = (atk.state_frame == 36u);
            if (!multi_tick && !final_tick) {
                continue;
            }
            const Fixed32 bx0 = (atk.facing > 0) ? (atk.pos.x + Fixed32::from_ratio(50, 100))
                                                 : (atk.pos.x - Fixed32::from_int(14));
            const Fixed32 bx1 = (atk.facing > 0) ? (atk.pos.x + Fixed32::from_int(14))
                                                 : (atk.pos.x - Fixed32::from_ratio(50, 100));
            const Fixed32 by0 = atk.pos.y + Fixed32::from_ratio(15, 100);
            const Fixed32 by1 = atk.pos.y + Fixed32::from_ratio(195, 100);
            for (std::size_t d = 0u; d < kMaxPlayers; ++d) {
                if (d == i || !vulnerable[d] || pending[d].valid) {
                    continue;
                }
                const uint8_t bit = static_cast<uint8_t>(1u << d);
                if ((atk.hit_targets_mask & bit) != 0u) {
                    continue;
                }
                const FighterState& df = state.fighters[d];
                const CharacterDef& dc = effective_character_def(df, rules);
                const bool overlap =
                    (df.pos.x + dc.ecb_half_width) >= bx0 &&
                    (df.pos.x - dc.ecb_half_width) <= bx1 &&
                    (df.pos.y + dc.ecb_height) >= by0 &&
                    df.pos.y <= by1;
                if (overlap) {
                    atk.hit_targets_mask = static_cast<uint8_t>(atk.hit_targets_mask | bit);
                    HitboxDef hb{};
                    hb.damage = Fixed32::from_int(final_tick ? 14 : 6);
                    hb.kb_base = Fixed32::from_int(final_tick ? 52 : 14);
                    hb.kb_scaling = Fixed32::from_ratio(final_tick ? 125 : 12, 100);
                    hb.launch_angle = degrees_to_bam(final_tick ? 36 : 35);
                    pending[d] = PendingHit{true, static_cast<int8_t>(i), atk.facing, -1, 0u,
                                            kProjMoveIdUltimate, 0u, hb};
                }
            }
        }
    }

    // 6. Active projectiles (never self-hit their owner; skip reflected/newly-spawned/consumed).
    for (std::size_t p = 0; p < kMaxProjectiles; ++p) {
        if (consume_proj[p] || reflected_this_frame[p] || spawned_this_frame[p]) {
            continue;
        }
        ProjectileState& proj = state.projectiles[p];
        if (proj.active == 0u) {
            continue;
        }

        // Passive Civic HoloTreeSeed never hits fighters or world items.
        if (proj.move_id == kProjMoveIdHoloTreeSeed) {
            continue;
        }

        // Civic HoloTree sprout pop-up (lifetime 719..717) & HoloTreeFall TIMBER! sweep (lifetime 18..7):
        // multi-target via 6-bit victim mask in vel.y.raw; NEVER consumed on hit!
        if (proj.move_id == kProjMoveIdHoloTree || proj.move_id == kProjMoveIdHoloTreeFall) {
            HitboxDef thb{};
            if (!resolve_projectile_hitbox(proj, rules, thb)) {
                continue;
            }
            if (proj.owner >= 0 && static_cast<std::size_t>(proj.owner) < kMaxPlayers &&
                state.fighters[static_cast<std::size_t>(proj.owner)].overclock_frames > 0u) {
                thb.damage = (thb.damage * Fixed32::from_int(6)) / Fixed32::from_int(5);
                thb.kb_base = (thb.kb_base * Fixed32::from_int(6)) / Fixed32::from_int(5);
                thb.kb_scaling = (thb.kb_scaling * Fixed32::from_int(6)) / Fixed32::from_int(5);
            }
            const Fixed32 tcx = proj.pos.x + (thb.local_offset.x * Fixed32::from_int(proj.facing));
            const Fixed32 tcy = proj.pos.y + thb.local_offset.y;
            if (proj.move_id == kProjMoveIdHoloTreeFall) {
                // Falling TIMBER! breaks/detonates world items without consuming the sweeping tree.
                for (std::size_t s = 0u; s < kMaxItems; ++s) {
                    ItemState& it = state.items[s];
                    if (it.phase != ItemPhase::Grounded && it.phase != ItemPhase::Falling &&
                        it.phase != ItemPhase::Armed && it.phase != ItemPhase::Thrown) {
                        continue;
                    }
                    if (it.kind != ItemKind::DataCrate &&
                        it.kind != ItemKind::PulseMine &&
                        it.kind != ItemKind::VoidBomb) {
                        continue;
                    }
                    if ((it.flags & kItemFlagPickupGrace) != 0u) {
                        continue;
                    }
                    const Fixed32 ir = (it.kind == ItemKind::DataCrate)
                                           ? Fixed32::from_ratio(55, 100)
                                           : Fixed32::from_ratio(45, 100);
                    const Fixed32 top_y = (it.kind == ItemKind::DataCrate)
                                              ? (it.pos.y + Fixed32::from_ratio(95, 100))
                                              : (it.pos.y + Fixed32::from_ratio(80, 100));
                    const Fixed32 item_cy = clamp(tcy, it.pos.y + Fixed32::from_ratio(20, 100), top_y);
                    if (!circles_overlap_2d(tcx, tcy, thb.radius, it.pos.x, item_cy, ir)) {
                        continue;
                    }
                    if (it.kind == ItemKind::DataCrate) {
                        const int32_t dmg_hp = (round_int(thb.damage) > 1) ? round_int(thb.damage) : 1;
                        if (static_cast<uint32_t>(dmg_hp) >= it.aux) {
                            it.aux = 0u;
                            it.phase = ItemPhase::Exploding;
                            it.hit_targets_mask = 0u;
                            if ((it.flags & kItemFlagVolatileCrate) != 0u) {
                                it.flags = static_cast<uint8_t>(it.flags | kItemFlagBlastHitsAll);
                            }
                        } else {
                            it.aux = static_cast<uint16_t>(it.aux - static_cast<uint16_t>(dmg_hp));
                        }
                    } else {
                        it.phase = ItemPhase::Exploding;
                        it.flags = static_cast<uint8_t>(it.flags | kItemFlagBlastHitsAll);
                        it.hit_targets_mask = 0u;
                    }
                }
            }
            for (std::size_t d = 0u; d < kMaxPlayers; ++d) {
                if (static_cast<int8_t>(d) == proj.owner || !vulnerable[d] || pending[d].valid) {
                    continue;
                }
                const uint8_t bit = static_cast<uint8_t>(1u << d);
                if ((proj_tree_hit_mask(proj) & bit) != 0u) {
                    continue;
                }
                const CharacterDef& dc = effective_character_def(state.fighters[d], rules);
                if (hitbox_overlaps_defender(tcx, tcy, thb.radius, state.fighters[d], dc, poses[d])) {
                    proj_tree_mark_hit(proj, static_cast<uint8_t>(d));
                    pending[d] = PendingHit{true, proj.owner, proj.facing, static_cast<int8_t>(p), 0u,
                                            proj.move_id, 0u, thb};
                } else if (try_pop_balloon_hurtbox(tcx, tcy, thb.radius, state.fighters[d], rules)) {
                    proj_tree_mark_hit(proj, static_cast<uint8_t>(d));
                }
            }
            continue;
        }

        // PsiFlash: skip direct hit while channeling; radial emerald burst on Phase 1 release
        if (proj.move_id == kProjMoveIdPsiFlash && !proj_is_reflected(proj)) {
            if (proj.owner < 0 || static_cast<std::size_t>(proj.owner) >= kMaxPlayers) {
                continue;
            }
            FighterState& ow = state.fighters[static_cast<std::size_t>(proj.owner)];
            if (ow.action_state != ActionState::Attack) {
                continue;
            }
            const MoveId ow_mid = static_cast<MoveId>(ow.active_move_id);
            if (effective_move_def(ow, ow_mid, rules).special_behavior !=
                SpecialBehavior::PsiFlash) {
                continue;
            }
            if (ow.special_phase == 0u) {
                continue;
            }
            if (ow.release_charge == 0u) {
                continue;
            }
            HitboxDef bhb = resolve_psi_flash_burst_hitbox(ow.release_charge);
            if (ow.overclock_frames > 0u) {
                bhb.damage = (bhb.damage * Fixed32::from_int(6)) / Fixed32::from_int(5);
                bhb.kb_base = (bhb.kb_base * Fixed32::from_int(6)) / Fixed32::from_int(5);
                bhb.kb_scaling = (bhb.kb_scaling * Fixed32::from_int(6)) / Fixed32::from_int(5);
            }
            for (std::size_t d = 0u; d < kMaxPlayers; ++d) {
                if (static_cast<int8_t>(d) == proj.owner || !vulnerable[d] || pending[d].valid) {
                    continue;
                }
                const uint8_t bit = static_cast<uint8_t>(1u << d);
                if ((ow.hit_targets_mask & bit) != 0u) {
                    continue;
                }
                const CharacterDef& dc = effective_character_def(state.fighters[d], rules);
                if (hitbox_overlaps_defender(proj.pos.x, proj.pos.y, bhb.radius,
                                             state.fighters[d], dc, poses[d])) {
                    ow.hit_targets_mask = static_cast<uint8_t>(ow.hit_targets_mask | bit);
                    const int8_t b_face = (state.fighters[d].pos.x >= proj.pos.x)
                                              ? static_cast<int8_t>(1) : static_cast<int8_t>(-1);
                    pending[d] = PendingHit{true, proj.owner, b_face, static_cast<int8_t>(p), 0u,
                                            kProjMoveIdPsiFlash, 0u, bhb};
                }
            }
            continue;
        }

        // PsiFirePillar: 5 discrete trapping ticks at lifetime {27, 22, 17, 12, 7}
        if (proj.move_id == kProjMoveIdPsiFirePillar) {
            const uint16_t lf = proj.lifetime_frames;
            if (lf != 27u && lf != 22u && lf != 17u && lf != 12u && lf != 7u) {
                continue;
            }
            HitboxDef phb{};
            if (!resolve_projectile_hitbox(proj, rules, phb)) {
                continue;
            }
            const bool final_tick = (lf == 7u);
            const Fixed32 pillar_cx = proj.pos.x + phb.local_offset.x;
            const Fixed32 pillar_cy = proj.pos.y + phb.local_offset.y;
            for (std::size_t d = 0u; d < kMaxPlayers; ++d) {
                if (static_cast<int8_t>(d) == proj.owner || !vulnerable[d] || pending[d].valid) {
                    continue;
                }
                const CharacterDef& dc = effective_character_def(state.fighters[d], rules);
                if (hitbox_overlaps_defender(pillar_cx, pillar_cy, phb.radius,
                                             state.fighters[d], dc, poses[d])) {
                    const int8_t t_face = final_tick
                                              ? proj.facing
                                              : ((state.fighters[d].pos.x >= proj.pos.x)
                                                     ? static_cast<int8_t>(-1) : static_cast<int8_t>(1));
                    pending[d] = PendingHit{true, proj.owner, t_face, static_cast<int8_t>(p), 0u,
                                            kProjMoveIdPsiFirePillar, 0u, phb};
                }
            }
            continue;
        }

        HitboxDef hb{};
        if (!resolve_projectile_hitbox(proj, rules, hb)) {
            continue;
        }
        if (proj.owner >= 0 && static_cast<std::size_t>(proj.owner) < kMaxPlayers &&
            state.fighters[static_cast<std::size_t>(proj.owner)].overclock_frames > 0u) {
            hb.damage = (hb.damage * Fixed32::from_int(6)) / Fixed32::from_int(5);
            hb.kb_base = (hb.kb_base * Fixed32::from_int(6)) / Fixed32::from_int(5);
            hb.kb_scaling = (hb.kb_scaling * Fixed32::from_int(6)) / Fixed32::from_int(5);
        }

        // Projectiles can damage DataCrates or detonate PulseMines & VoidBombs
        bool hit_item = false;
        for (std::size_t s = 0u; s < kMaxItems; ++s) {
            ItemState& it = state.items[s];
            if (it.phase != ItemPhase::Grounded && it.phase != ItemPhase::Falling &&
                it.phase != ItemPhase::Armed && it.phase != ItemPhase::Thrown) {
                continue;
            }
            if (it.kind != ItemKind::DataCrate &&
                it.kind != ItemKind::PulseMine &&
                it.kind != ItemKind::VoidBomb) {
                continue;
            }
            if ((it.flags & kItemFlagPickupGrace) != 0u) {
                continue;
            }
            const Fixed32 ir = (it.kind == ItemKind::DataCrate)
                                   ? Fixed32::from_ratio(55, 100)
                                   : Fixed32::from_ratio(45, 100);
            const Fixed32 top_y = (it.kind == ItemKind::DataCrate)
                                      ? (it.pos.y + Fixed32::from_ratio(95, 100))
                                      : (it.pos.y + Fixed32::from_ratio(80, 100));
            const Fixed32 item_cy = clamp(proj.pos.y, it.pos.y + Fixed32::from_ratio(20, 100), top_y);
            if (!circles_overlap_2d(proj.pos.x, proj.pos.y, hb.radius, it.pos.x, item_cy, ir)) {
                continue;
            }
            consume_proj[p] = true;
            hit_item = true;
            if (it.kind == ItemKind::DataCrate) {
                const int32_t dmg_hp = (round_int(hb.damage) > 1) ? round_int(hb.damage) : 1;
                if (static_cast<uint32_t>(dmg_hp) >= it.aux) {
                    it.aux = 0u;
                    it.phase = ItemPhase::Exploding;
                    it.hit_targets_mask = 0u;
                    if ((it.flags & kItemFlagVolatileCrate) != 0u) {
                        it.flags = static_cast<uint8_t>(it.flags | kItemFlagBlastHitsAll);
                    }
                } else {
                    it.aux = static_cast<uint16_t>(it.aux - static_cast<uint16_t>(dmg_hp));
                }
            } else {
                it.phase = ItemPhase::Exploding;
                it.flags = static_cast<uint8_t>(it.flags | kItemFlagBlastHitsAll);
                it.hit_targets_mask = 0u;
            }
            break;
        }
        if (hit_item) {
            continue;
        }

        for (std::size_t d = 0; d < kMaxPlayers; ++d) {
            if (static_cast<int8_t>(d) == proj.owner || !vulnerable[d] || pending[d].valid) {
                continue;
            }
            // Anti-repeat-hit guard: unreflected move-spawned shockwaves (CitadelAnchor/ArcPlungeWave)
            // skip targets already struck/shielded by the spawning move on ANY slot (including Custom/remapped).
            if (!proj_is_arc_bolt(proj) && !proj_is_reflected(proj) &&
                proj.owner >= 0 && static_cast<std::size_t>(proj.owner) < kMaxPlayers) {
                const FighterState& ow = state.fighters[static_cast<std::size_t>(proj.owner)];
                if (ow.action_state == ActionState::Attack &&
                    ow.active_move_id == proj.move_id &&
                    (ow.hit_targets_mask & static_cast<uint8_t>(1u << d)) != 0u) {
                    const MoveId ow_mid = static_cast<MoveId>(ow.active_move_id);
                    const SpecialBehavior ow_sb =
                        effective_move_def(ow, ow_mid, rules).special_behavior;
                    if (ow_sb == SpecialBehavior::CitadelAnchor || ow_sb == SpecialBehavior::ArcPlungeWave) {
                        continue;
                    }
                }
            }
            const CharacterDef& def_char = effective_character_def(state.fighters[d], rules);
            if (hitbox_overlaps_defender(proj.pos.x, proj.pos.y, hb.radius, state.fighters[d], def_char, poses[d])) {
                if (proj.move_id == kProjMoveIdPsiFire) {
                    const int8_t t_face = (state.fighters[d].pos.x >= proj.pos.x)
                                              ? static_cast<int8_t>(-1) : static_cast<int8_t>(1);
                    pending[d] = PendingHit{
                        true, proj.owner, t_face, static_cast<int8_t>(p), 0u,
                        kProjMoveIdPsiFirePillar, 0u, hb};
                    proj.pos = Vec2{state.fighters[d].pos.x,
                                    state.fighters[d].pos.y + Fixed32::from_ratio(15, 100)};
                    proj.vel = Vec2::zero();
                    proj.move_id = kProjMoveIdPsiFirePillar;
                    proj.lifetime_frames = 26u;
                    break;
                }
                pending[d] = PendingHit{
                    true, proj.owner, proj.facing, static_cast<int8_t>(p), 0u,
                    proj.move_id, 0u, hb};
                consume_proj[p] = true;
                break;
            }
            if (try_pop_balloon_hurtbox(proj.pos.x, proj.pos.y, hb.radius,
                                        state.fighters[d], rules)) {
                consume_proj[p] = true;
                break;
            }
        }
    }

    // 5. Deactivate projectiles that connected.
    for (std::size_t p = 0; p < kMaxProjectiles; ++p) {
        if (consume_proj[p]) {
            state.projectiles[p] = ProjectileState{};
        }
    }

    // 5b. Active damaging stage hazards (when enabled on this match).
    if (state.stage.hazards_enabled != 0u) {
        const StageDef& stage = rules.stage(static_cast<StageId>(state.stage.stage_id));
        const uint8_t hc = stage.hazard_count > static_cast<uint8_t>(kMaxStageHazards)
                               ? static_cast<uint8_t>(kMaxStageHazards)
                               : stage.hazard_count;
        for (uint8_t hi = 0u; hi < hc; ++hi) {
            const StageHazardDef& h = stage.hazards[hi];
            if (h.kind == HazardKind::None || h.kind == HazardKind::WaterfallCurrent) {
                continue;
            }
            const HazardRuntimeState hrs = evaluate_stage_hazard(h, state.stage.stage_timer);
            if (hrs.phase != HazardPhase::Active) {
                continue;
            }
            HitboxDef hazard_hb{};
            hazard_hb.damage = h.damage;
            hazard_hb.kb_base = h.kb_base;
            hazard_hb.kb_scaling = h.kb_scaling;
            hazard_hb.launch_angle = h.launch_angle;
            hazard_hb.unblockable = h.unblockable;
            const int8_t hazard_facing = (h.dir_x < 0) ? static_cast<int8_t>(-1) : static_cast<int8_t>(1);

            for (std::size_t d = 0; d < kMaxPlayers; ++d) {
                if (!vulnerable[d] || pending[d].valid) {
                    continue;
                }
                const FighterState& def_f = state.fighters[d];
                const CharacterDef& def_char = effective_character_def(def_f, rules);
                const bool overlaps =
                    (def_f.pos.x + def_char.ecb_half_width) >= hrs.cur_x_min &&
                    (def_f.pos.x - def_char.ecb_half_width) <= hrs.cur_x_max &&
                    (def_f.pos.y + def_char.ecb_height) >= hrs.cur_y_min &&
                    def_f.pos.y <= hrs.cur_y_max;
                if (overlaps) {
                    pending[d] = PendingHit{true, -1, hazard_facing, -1, 0u, 0u, 0u, hazard_hb};
                }
            }
        }
    }

    // 5c. Thrown items vs vulnerable fighters (nearest target tie-break)
    for (std::size_t s = 0u; s < kMaxItems; ++s) {
        ItemState& it = state.items[s];
        if (it.phase != ItemPhase::Thrown) {
            continue;
        }
        const Fixed32 hit_r = item_thrown_hit_radius(it.kind);
        if (hit_r <= Fixed32::zero()) {
            continue;
        }

        int best_d = -1;
        uint64_t best_d2 = UINT64_MAX;
        for (std::size_t d = 0u; d < kMaxPlayers; ++d) {
            if (static_cast<int8_t>(d) == it.owner || !vulnerable[d] || pending[d].valid) {
                continue;
            }
            if ((it.hit_targets_mask & static_cast<uint8_t>(1u << d)) != 0u) {
                continue;
            }
            const CharacterDef& def_char = effective_character_def(state.fighters[d], rules);
            if (hitbox_overlaps_defender(it.pos.x, it.pos.y, hit_r, state.fighters[d], def_char, poses[d])) {
                const uint64_t d2 = dist_sq_2d(it.pos.x, it.pos.y, state.fighters[d].pos.x, state.fighters[d].pos.y);
                if (best_d < 0 || d2 < best_d2) {
                    best_d = static_cast<int>(d);
                    best_d2 = d2;
                }
            }
        }
        if (best_d < 0) {
            continue;
        }
        const std::size_t d = static_cast<std::size_t>(best_d);
        const int8_t throw_owner = it.owner;
        const int8_t hit_face = (it.vel.x.raw != 0)
                                    ? ((it.vel.x.raw > 0) ? static_cast<int8_t>(1) : static_cast<int8_t>(-1))
                                    : it.facing;
        if (it.kind == ItemKind::VoidBomb) {
            it.phase = ItemPhase::Exploding;
            it.hit_targets_mask = 0u;  // Spares thrower owner
            continue;
        }
        if (it.kind == ItemKind::SingularityCore) {
            it.phase = ItemPhase::Armed;
            it.timer = 150u;
            it.vel = Vec2::zero();
            it.hit_targets_mask = 0u;
            continue;
        }

        const bool pocket_boosted = (it.flags & kItemFlagPocketBoosted) != 0u;
        HitboxDef ihb{};
        if (it.kind == ItemKind::DataCrate) {
            ihb.damage = Fixed32::from_int(16);
            ihb.kb_base = Fixed32::from_int(34);
            ihb.kb_scaling = Fixed32::from_ratio(95, 100);
            ihb.launch_angle = degrees_to_bam(48);
            it.phase = ItemPhase::Exploding;
            it.hit_targets_mask = static_cast<uint8_t>(1u << d);
            if ((it.flags & kItemFlagVolatileCrate) != 0u) {
                it.flags = static_cast<uint8_t>(it.flags | kItemFlagBlastHitsAll);
            }
        } else if (it.kind == ItemKind::PrismBlade) {
            ihb.damage = Fixed32::from_int(13);
            ihb.kb_base = Fixed32::from_int(30);
            ihb.kb_scaling = Fixed32::from_ratio(88, 100);
            ihb.launch_angle = degrees_to_bam(42);
            if (it.aux == 0u) {
                it = ItemState{};
            } else {
                it.phase = ItemPhase::Falling;
                it.owner = -1;
                it.flags = static_cast<uint8_t>(it.flags & static_cast<uint8_t>(~kItemFlagPocketBoosted));
                it.timer = 1080u;
                it.vel = Vec2{Fixed32::from_int(-hit_face) * Fixed32::from_ratio(12, 100), Fixed32::from_ratio(24, 100)};
            }
        } else if (it.kind == ItemKind::ArcBlaster) {
            const bool empty = (it.aux == 0u);
            ihb.damage = Fixed32::from_int(empty ? 11 : 9);
            ihb.kb_base = Fixed32::from_int(empty ? 26 : 22);
            ihb.kb_scaling = Fixed32::from_ratio(empty ? 80 : 72, 100);
            ihb.launch_angle = degrees_to_bam(50);
            if (empty) {
                it = ItemState{};
            } else {
                it.phase = ItemPhase::Falling;
                it.owner = -1;
                it.flags = static_cast<uint8_t>(it.flags & static_cast<uint8_t>(~kItemFlagPocketBoosted));
                it.timer = 1080u;
                it.vel = Vec2{Fixed32::from_int(-hit_face) * Fixed32::from_ratio(12, 100), Fixed32::from_ratio(22, 100)};
            }
        } else if (it.kind == ItemKind::PulseMine) {
            ihb.damage = Fixed32::from_int(7);
            ihb.kb_base = Fixed32::from_int(18);
            ihb.kb_scaling = Fixed32::from_ratio(55, 100);
            ihb.launch_angle = degrees_to_bam(52);
            it.phase = ItemPhase::Falling;  // Retains owner >= 0 so landing sticks & arms!
            it.hit_targets_mask = static_cast<uint8_t>(it.hit_targets_mask | static_cast<uint8_t>(1u << d));
            it.vel = Vec2{Fixed32::from_int(-hit_face) * Fixed32::from_ratio(14, 100), Fixed32::from_ratio(20, 100)};
        }

        if (pocket_boosted) {
            ihb.damage = clamp(scale_fixed_pct(ihb.damage, 150), Fixed32::zero(), Fixed32::from_int(99));
            ihb.kb_base = clamp(scale_fixed_pct(ihb.kb_base, 135), Fixed32::zero(), Fixed32::from_int(250));
        }

        pending[d] = PendingHit{true, throw_owner, hit_face, 0, 0u, 0u, 0u, ihb};
    }

    // 5d. Symmetric ItemPhase::Exploding blast pass (interacts with Shield, CounterRiposte & Armor)
    for (std::size_t s = 0u; s < kMaxItems; ++s) {
        ItemState& it = state.items[s];
        if (it.phase != ItemPhase::Exploding) {
            continue;
        }
        const Fixed32 blast_r = item_blast_radius(it);
        if (blast_r <= Fixed32::zero()) {
            continue;  // Normal crate shatter or non-explosive item has no damage blast
        }
        HitboxDef bhb{};
        if (it.kind == ItemKind::DataCrate) {
            bhb.damage = Fixed32::from_int(18);
            bhb.kb_base = Fixed32::from_int(42);
            bhb.kb_scaling = Fixed32::from_ratio(102, 100);
            bhb.launch_angle = degrees_to_bam(72);
        } else if (it.kind == ItemKind::PulseMine) {
            bhb.damage = Fixed32::from_int(22);
            bhb.kb_base = Fixed32::from_int(44);
            bhb.kb_scaling = Fixed32::from_ratio(108, 100);
            bhb.launch_angle = degrees_to_bam(76);
        } else if (it.kind == ItemKind::VoidBomb) {
            bhb.damage = Fixed32::from_int(26);
            bhb.kb_base = Fixed32::from_int(52);
            bhb.kb_scaling = Fixed32::from_ratio(114, 100);
            bhb.launch_angle = degrees_to_bam(68);
        } else if (it.kind == ItemKind::SingularityCore) {
            bhb.damage = Fixed32::from_int(16);
            bhb.kb_base = Fixed32::from_int(42);
            bhb.kb_scaling = Fixed32::from_ratio(102, 100);
            bhb.launch_angle = degrees_to_bam(45);
        } else {
            continue;
        }

        if ((it.flags & kItemFlagPocketBoosted) != 0u) {
            bhb.damage = clamp(scale_fixed_pct(bhb.damage, 150), Fixed32::zero(), Fixed32::from_int(99));
            bhb.kb_base = clamp(scale_fixed_pct(bhb.kb_base, 135), Fixed32::zero(), Fixed32::from_int(250));
        }

        const bool hits_all = (it.flags & kItemFlagBlastHitsAll) != 0u;
        for (std::size_t d = 0u; d < kMaxPlayers; ++d) {
            if (!vulnerable[d] || pending[d].valid) {
                continue;
            }
            if ((it.hit_targets_mask & static_cast<uint8_t>(1u << d)) != 0u) {
                continue;
            }
            if (!hits_all && static_cast<int8_t>(d) == it.owner) {
                continue;
            }
            const FighterState& def_f = state.fighters[d];
            const CharacterDef& def_char = effective_character_def(def_f, rules);
            if (!hitbox_overlaps_defender(it.pos.x, it.pos.y, blast_r, def_f, def_char, poses[d])) {
                continue;
            }
            const int8_t blast_face = (def_f.pos.x >= it.pos.x) ? static_cast<int8_t>(1) : static_cast<int8_t>(-1);
            HitboxDef local_hb = bhb;
            if (it.kind == ItemKind::SingularityCore) {
                const Fixed32 dx = abs(def_f.pos.x - it.pos.x);
                const Fixed32 dy = (def_f.pos.y + Fixed32::from_ratio(90, 100)) - it.pos.y;
                if (dx.raw != 0 || dy.raw != 0) {
                    local_hb.launch_angle = atan2_bam(dy, dx);
                }
            }
            it.hit_targets_mask = static_cast<uint8_t>(it.hit_targets_mask | static_cast<uint8_t>(1u << d));
            pending[d] = PendingHit{true, hits_all ? static_cast<int8_t>(-1) : it.owner, blast_face, 0, 0u, 0u, 0u, local_hb};
        }
    }

    // 6. Apply all collected hits symmetrically.
    const StageDef& active_stage = rules.stage(static_cast<StageId>(state.stage.stage_id));
    for (std::size_t d = 0; d < kMaxPlayers; ++d) {
        if (!pending[d].valid) {
            continue;
        }
        const PendingHit& hit = pending[d];
        FighterState& def_f = state.fighters[d];
        const HitboxDef& hb = hit.hitbox;
        const bool was_hitstun_or_offstage =
            (def_f.action_state == ActionState::Hitstun) ||
            (def_f.grounded == 0u && !is_over_safe_stage(active_stage, def_f.pos));

        // Clear any ledge or grab links on struck defender before transitioning.
        release_ledge(state, d);
        release_grab_pair(state, d, rules);

        constexpr uint8_t kClearActiveSpecialFlags = static_cast<uint8_t>(
            ~(kSpecialFlagReflector | kSpecialFlagArmor | kSpecialFlagUsingCopy | kSpecialFlagCounterStance));

        // Pre-Case A: Timed CounterRiposte trigger (beats melee & projectiles; beaten by Grabs & unblockables).
        if ((def_f.special_flags & kSpecialFlagCounterStance) != 0u &&
            hb.is_grab == 0u && hb.unblockable == 0u) {
            def_f.special_flags = static_cast<uint8_t>(
                (def_f.special_flags & static_cast<uint8_t>(~kSpecialFlagCounterStance)) |
                kSpecialFlagSpecialBurst);
            def_f.special_phase = 1u;
            def_f.state_frame = 0u;
            def_f.hit_targets_mask = 0u;
            def_f.vel = Vec2::zero();
            def_f.knockback_vel = Vec2::zero();
            def_f.fast_falling = 0u;
            if (def_f.invuln_frames < 16u) {
                def_f.invuln_frames = 16u;
            }
            if (def_f.hitlag_frames < 8u) {
                def_f.hitlag_frames = 8u;
            }
            if (state.stage.ultimates_enabled != 0u) {
                add_overdrive(def_f, 65u);
            }
            int32_t riposte_dmg = round_int(hb.damage * Fixed32::from_ratio(13, 10));
            if (riposte_dmg < 10) {
                riposte_dmg = 10;
            } else if (riposte_dmg > 28) {
                riposte_dmg = 28;
            }
            def_f.special_aux = static_cast<uint8_t>(riposte_dmg);
            if (hit.attacker >= 0 && static_cast<std::size_t>(hit.attacker) < kMaxPlayers) {
                FighterState& atk_f = state.fighters[static_cast<std::size_t>(hit.attacker)];
                if (atk_f.action_state == ActionState::Ultimate &&
                    (atk_f.character_id == CharacterId::Striker ||
                     atk_f.character_id == CharacterId::Civic) &&
                    atk_f.special_aux == static_cast<uint8_t>(d + 1u)) {
                    atk_f.special_aux = 0u;
                }
                def_f.facing = (atk_f.pos.x >= def_f.pos.x) ? static_cast<int8_t>(1) : static_cast<int8_t>(-1);
                if (hit.projectile_slot < 0 && atk_f.hitlag_frames < 6u) {
                    atk_f.hitlag_frames = 6u;
                }
            }
            continue;
        }

        // Case A: Grab connect (beats Shield, Counter & Heavy Armor; single target per grabber).
        if (hb.is_grab != 0u) {
            if (hit.attacker >= 0 && static_cast<std::size_t>(hit.attacker) < kMaxPlayers) {
                const std::size_t a_idx = static_cast<std::size_t>(hit.attacker);
                FighterState& atk_f = state.fighters[a_idx];
                if (pending[a_idx].valid || atk_f.grab_partner >= 0) {
                    continue;
                }
                atk_f.action_state = ActionState::GrabHold;
                atk_f.active_move_id = static_cast<uint16_t>(MoveId::None);
                atk_f.state_frame = 0u;
                atk_f.grab_partner = static_cast<int8_t>(d);
                atk_f.grab_timer = 90u;
                atk_f.release_charge = 0u;
                atk_f.special_angle = 0u;
                atk_f.special_phase = 0u;
                atk_f.special_aux = 0u;
                atk_f.special_flags = static_cast<uint8_t>(atk_f.special_flags & kClearActiveSpecialFlags);

                if ((def_f.action_state == ActionState::SpecialCharge && def_f.special_phase == 1u) ||
                    (def_f.action_state == ActionState::Attack &&
                     effective_move_def(def_f, static_cast<MoveId>(def_f.active_move_id), rules).special_behavior ==
                         SpecialBehavior::HydroStream)) {
                    def_f.special_charge = 0u;
                }
                clear_channeling_psi_flash(state, d, rules);
                def_f.action_state = ActionState::Grabbed;
                def_f.active_move_id = static_cast<uint16_t>(MoveId::None);
                def_f.state_frame = 0u;
                def_f.grab_partner = static_cast<int8_t>(a_idx);
                def_f.vel = Vec2::zero();
                def_f.knockback_vel = Vec2::zero();
                def_f.facing = static_cast<int8_t>(-atk_f.facing);
                def_f.pos = Vec2{
                    atk_f.pos.x + (Fixed32::from_ratio(85, 100) * Fixed32::from_int(atk_f.facing)),
                    atk_f.pos.y,
                };
                def_f.release_charge = 0u;
                def_f.special_angle = 0u;
                def_f.special_phase = 0u;
                def_f.special_aux = 0u;
                def_f.special_flags = static_cast<uint8_t>(def_f.special_flags & kClearActiveSpecialFlags);
                def_f.strong_charge = 0u;
                drop_held_item(state, d, true);
            }
            continue;
        }

        // Case B: Shield block.
        if (def_f.action_state == ActionState::Shield && hb.unblockable == 0u) {
            const uint16_t hl = compute_hitlag_frames(hb.damage, phys.hitlag_scale);
            Fixed32 shield_dmg = hb.damage;
            if (hit.projectile_slot < 0 &&
                hit.attacker >= 0 && static_cast<std::size_t>(hit.attacker) < kMaxPlayers) {
                FighterState& atk_f = state.fighters[static_cast<std::size_t>(hit.attacker)];
                if (atk_f.hitlag_frames < hl) {
                    atk_f.hitlag_frames = hl;
                }
                const MoveId amid = static_cast<MoveId>(atk_f.active_move_id);
                const MoveDef& am = effective_move_def(atk_f, amid, rules);
                if (am.special_behavior == SpecialBehavior::CitadelAnchor) {
                    shield_dmg = (hb.damage * Fixed32::from_int(5)) / Fixed32::from_int(2);
                }
                if (hit.move_id == kProjMoveIdFlareBlitz && (atk_f.special_aux & 0x01u) == 0u) {
                    atk_f.special_aux = static_cast<uint8_t>(atk_f.special_aux | 0x01u);
                    atk_f.damage = clamp(atk_f.damage + Fixed32::from_int(5),
                                         Fixed32::zero(), Fixed32::from_int(999));
                }
            }

            def_f.shield_hp -= shield_dmg;
            if (def_f.shield_hp <= Fixed32::zero()) {
                def_f.shield_hp = Fixed32::zero();
                def_f.vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(45, 100)};
                def_f.knockback_vel = Vec2::zero();
                def_f.grounded = 0u;
                def_f.shieldstun_frames = 0u;
                if (def_f.hitlag_frames < hl) {
                    def_f.hitlag_frames = hl;
                }
                def_f.action_state = ActionState::ShieldBreak;
                def_f.active_move_id = static_cast<uint16_t>(MoveId::None);
                def_f.state_frame = 0u;
                def_f.release_charge = 0u;
                def_f.special_angle = 0u;
                def_f.special_phase = 0u;
                def_f.special_aux = 0u;
                def_f.special_flags = static_cast<uint8_t>(def_f.special_flags & kClearActiveSpecialFlags);
                def_f.strong_charge = 0u;
                drop_held_item(state, d, true);
            } else {
                int32_t stun_i = floor_int(hb.damage * Fixed32::from_ratio(6, 10)) + 3;
                if (stun_i < 4) {
                    stun_i = 4;
                }
                def_f.shieldstun_frames = static_cast<uint16_t>(stun_i);
                if (def_f.hitlag_frames < hl) {
                    def_f.hitlag_frames = hl;
                }
                def_f.vel.x = Fixed32::from_int(hit.attacker_facing) * Fixed32::from_ratio(22, 100);
            }
            continue;
        }

        // Case C: Normal / Throw hit -> evaluate knockback first to check Heavy Armor threshold.
        const bool crouch_cancel =
            def_f.action_state == ActionState::Crouch &&
            def_f.grounded != 0u &&
            hb.unblockable == 0u;
        const Fixed32 ratio = crouch_cancel ? phys.crouch_cancel_ratio : Fixed32::one();

        const Fixed32 post_hit_dmg = clamp(def_f.damage + hb.damage, Fixed32::zero(), Fixed32::from_int(999));
        const CharacterDef& def_char = effective_character_def(def_f, rules);
        const Fixed32 kb = compute_knockback(
            post_hit_dmg, hb.damage, def_char.weight_factor,
            hb.kb_scaling, hb.kb_base, ratio);

        bool breaks_armor = false;
        if (hit.projectile_slot < 0 &&
            hit.attacker >= 0 && static_cast<std::size_t>(hit.attacker) < kMaxPlayers) {
            FighterState& atk_f = state.fighters[static_cast<std::size_t>(hit.attacker)];
            if (atk_f.action_state == ActionState::Attack && atk_f.special_phase == 1u) {
                const MoveId amid = static_cast<MoveId>(atk_f.active_move_id);
                if (effective_move_def(atk_f, amid, rules).special_behavior ==
                    SpecialBehavior::PsiRocket) {
                    breaks_armor = true;
                }
            }
            if (hit.move_id == kProjMoveIdFlareBlitz && (atk_f.special_aux & 0x01u) == 0u) {
                atk_f.special_aux = static_cast<uint8_t>(atk_f.special_aux | 0x01u);
                atk_f.damage = clamp(atk_f.damage + Fixed32::from_int(5),
                                     Fixed32::zero(), Fixed32::from_int(999));
            }
        }
        if ((def_f.special_flags & kSpecialFlagArmor) != 0u &&
            hb.unblockable == 0u &&
            !breaks_armor &&
            kb < Fixed32::from_int(150)) {
            const Fixed32 armor_dmg = hb.damage / Fixed32::from_int(2);
            def_f.damage = clamp(
                def_f.damage + armor_dmg,
                Fixed32::zero(), Fixed32::from_int(999));
            record_damage_stats(state, d, hit.attacker, armor_dmg, hit.move_id);
            award_hit_overdrive(state, d, hit.attacker, armor_dmg, hit.move_id, was_hitstun_or_offstage);
            def_f.special_flags = static_cast<uint8_t>(def_f.special_flags | kSpecialFlagArmorHit);
            if (def_f.hitlag_frames < 3u) {
                def_f.hitlag_frames = 3u;
            }
            if (hit.projectile_slot < 0 &&
                hit.attacker >= 0 && static_cast<std::size_t>(hit.attacker) < kMaxPlayers) {
                FighterState& atk_f = state.fighters[static_cast<std::size_t>(hit.attacker)];
                if (atk_f.hitlag_frames < 3u) {
                    atk_f.hitlag_frames = 3u;
                }
            }
            continue;
        }

        def_f.damage = post_hit_dmg;
        record_damage_stats(state, d, hit.attacker, hb.damage, hit.move_id);
        award_hit_overdrive(state, d, hit.attacker, hb.damage, hit.move_id, was_hitstun_or_offstage);
        clear_channeling_psi_flash(state, d, rules);
        if (kb >= Fixed32::from_int(55)) {
            drop_held_item(state, d, true);
        }
        if (def_f.copied_character >= 0 && kb >= Fixed32::from_int(85)) {
            if (static_cast<std::size_t>(def_f.copied_character) < kCharacterCount) {
                const CharacterId cc = static_cast<CharacterId>(def_f.copied_character);
                if (cc == CharacterId::Fluxo ||
                    rules.move(cc, MoveId::NeutralSpecial).special_behavior == SpecialBehavior::PocketVault) {
                    def_f.weapon_holstered = 0u;
                }
            }
            def_f.copied_character = -1;
            def_f.special_charge = 0u;
            def_f.special_flags = static_cast<uint8_t>(def_f.special_flags | kSpecialFlagCopyBurst);
        }
        if ((def_f.action_state == ActionState::SpecialCharge && def_f.special_phase == 1u) ||
            (def_f.action_state == ActionState::Attack &&
             effective_move_def(def_f, static_cast<MoveId>(def_f.active_move_id), rules).special_behavior ==
                 SpecialBehavior::HydroStream)) {
            def_f.special_charge = 0u;
        }
        def_f.release_charge = 0u;
        def_f.special_angle = 0u;
        def_f.special_phase = 0u;
        def_f.special_aux = 0u;
        def_f.special_flags = static_cast<uint8_t>(def_f.special_flags & kClearActiveSpecialFlags);
        def_f.strong_charge = 0u;

        int32_t stun_i = floor_int(kb * phys.hitstun_multiplier);
        if (stun_i < 1) {
            stun_i = 1;
        } else if (stun_i > 65535) {
            stun_i = 65535;
        }

        uint16_t hl = compute_hitlag_frames(hb.damage, phys.hitlag_scale);
        if (hit.extra_hitlag > 0u) {
            hl = sat_add_u16(hl, static_cast<uint16_t>(hit.extra_hitlag));
        }
        if (hl < hit.min_def_hitlag) {
            hl = hit.min_def_hitlag;
        }

        const Fixed32 launch_speed = kb * phys.kb_to_vel_scale;
        // Compute from canonical launch_angle and mirror X symmetrically so facing -1
        // has bit-exact negated X velocity without arithmetic-shift 1-LSB bias.
        Fixed32 kbx = cos_bam(hb.launch_angle) * launch_speed;
        if (hit.attacker_facing < 0) {
            kbx = -kbx;
        }
        Fixed32 kby = sin_bam(hb.launch_angle) * launch_speed;

        if (def_f.grounded != 0u && kby < Fixed32::zero()) {
            // Grounded meteor bounce (e.g. DownAir): reflect downward KB upward and lift airborne.
            kby = -(kby * phys.hitstun_bounce_restitution);
            def_f.grounded = 0u;
        } else if (def_f.grounded != 0u && kb < phys.tumble_kb_threshold &&
                   sin_bam(hb.launch_angle) < Fixed32::from_ratio(25, 100)) {
            // Low-KB shallow/crouch-canceled grounded poke slides horizontally along floor.
            kby = Fixed32::zero();
            def_f.grounded = 1u;
        } else {
            def_f.grounded = 0u;
        }

        def_f.vel = Vec2::zero();
        def_f.knockback_vel = Vec2{kbx, kby};
        def_f.hitstun_frames = static_cast<uint16_t>(stun_i);
        if (def_f.hitlag_frames < hl) {
            def_f.hitlag_frames = hl;
        }
        if (hit.attacker < 0) {
            const uint16_t escape_invuln = static_cast<uint16_t>(def_f.hitlag_frames + 16u);
            if (def_f.invuln_frames < escape_invuln) {
                def_f.invuln_frames = escape_invuln;
            }
        }
        def_f.fast_falling = 0u;
        def_f.helpless = 0u;
        def_f.action_state =
            (def_f.hitlag_frames > 0u) ? ActionState::Hitlag : ActionState::Hitstun;
        def_f.active_move_id = static_cast<uint16_t>(MoveId::None);
        def_f.state_frame = 0u;

        // Apply melee hitlag to attacker (not for projectiles or throws).
        if (hit.projectile_slot < 0 && hb.unblockable == 0u &&
            hit.attacker >= 0 && static_cast<std::size_t>(hit.attacker) < kMaxPlayers) {
            FighterState& atk_f = state.fighters[static_cast<std::size_t>(hit.attacker)];
            if (atk_f.hitlag_frames < hl) {
                atk_f.hitlag_frames = hl;
            }
        }
    }
}

void step_combat(GameState& state) noexcept {
    step_combat(state, default_rules());
}

}  // namespace edgecase::sim

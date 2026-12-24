#include "sim/cpu_ai.hpp"

#include "sim/character.hpp"
#include "sim/items.hpp"
#include "sim/moves.hpp"
#include "sim/stage.hpp"

#include <algorithm>
#include <cstdint>

namespace edgecase::sim {

namespace {

[[nodiscard]] constexpr int8_t clamp_stick_i32(int32_t v) noexcept {
    if (v > 127) {
        return 127;
    }
    if (v < -127) {
        return -127;
    }
    return static_cast<int8_t>(v);
}

[[nodiscard]] constexpr int8_t sign_stick(Fixed32 delta) noexcept {
    if (delta.raw > 0) {
        return 127;
    }
    if (delta.raw < 0) {
        return -127;
    }
    return 0;
}

void scale_vector_to_stick(Fixed32 dx, Fixed32 dy, int8_t& out_x, int8_t& out_y) noexcept {
    const int64_t ax = (dx.raw >= 0) ? static_cast<int64_t>(dx.raw) : -static_cast<int64_t>(dx.raw);
    const int64_t ay = (dy.raw >= 0) ? static_cast<int64_t>(dy.raw) : -static_cast<int64_t>(dy.raw);
    const int64_t m = (ax > ay) ? ax : ay;
    if (m <= 64) {
        out_x = 0;
        out_y = 127;
        return;
    }
    out_x = clamp_stick_i32(static_cast<int32_t>((static_cast<int64_t>(dx.raw) * 127) / m));
    out_y = clamp_stick_i32(static_cast<int32_t>((static_cast<int64_t>(dy.raw) * 127) / m));
}

[[nodiscard]] bool is_over_safe_solid(const StageDef& stage, Vec2 pos, Fixed32 y_tol) noexcept {
    if (is_point_inside_lava(stage, pos.x, pos.y)) {
        return false;
    }
    const uint8_t sc = effective_solid_count(stage);
    for (uint8_t s = 0u; s < sc; ++s) {
        const SolidBlockDef blk = effective_solid(stage, s);
        if (pos.x >= blk.x_min && pos.x <= blk.x_max) {
            const Fixed32 surf_y = sample_solid_top_y(blk, pos.x);
            if (pos.y >= surf_y - y_tol && !is_point_inside_lava(stage, pos.x, surf_y)) {
                return true;
            }
        }
    }
    return false;
}

[[nodiscard]] bool find_blocking_overhang(
    const StageDef& stage,
    Vec2 pos,
    Fixed32 ecb_height,
    Fixed32& out_escape_x) noexcept {
    const uint8_t sc = effective_solid_count(stage);
    const Fixed32 head_y = pos.y + ecb_height;
    const Fixed32 margin = Fixed32::from_ratio(115, 100);
    for (uint8_t s = 0u; s < sc; ++s) {
        const SolidBlockDef blk = effective_solid(stage, s);
        if (pos.x >= blk.x_min - Fixed32::from_ratio(25, 100) &&
            pos.x <= blk.x_max + Fixed32::from_ratio(25, 100)) {
            const Fixed32 top_y = sample_solid_top_y(blk, pos.x);
            // Fighter is underneath a solid ceiling/overhang (head below top, feet below bottom + small grace)
            if (pos.y < blk.bottom_y + Fixed32::from_ratio(40, 100) &&
                head_y < top_y) {
                const Fixed32 dist_left = abs(pos.x - blk.x_min);
                const Fixed32 dist_right = abs(blk.x_max - pos.x);
                out_escape_x = (dist_left <= dist_right) ? (blk.x_min - margin) : (blk.x_max + margin);
                return true;
            }
        }
    }
    return false;
}

[[nodiscard]] Vec2 nearest_recovery_target(const StageDef& stage, Vec2 pos) noexcept {
    bool found = false;
    Vec2 best{Fixed32::zero(), stage.floor_y};
    int64_t best_score = 0;

    const uint8_t lc = (stage.ledge_count > static_cast<uint8_t>(kMaxLedges))
                           ? static_cast<uint8_t>(kMaxLedges)
                           : stage.ledge_count;
    for (uint8_t l = 0u; l < lc; ++l) {
        const Vec2 g = stage.ledges[l].grab_pos;
        const int64_t dx = static_cast<int64_t>(abs(g.x - pos.x).raw);
        const int64_t dy = static_cast<int64_t>(abs(g.y - pos.y).raw);
        const int64_t score = dx + (dy / 2);
        if (!found || score < best_score) {
            found = true;
            best_score = score;
            best = g;
        }
    }
    if (found) {
        return best;
    }

    const uint8_t sc = effective_solid_count(stage);
    for (uint8_t s = 0u; s < sc; ++s) {
        const SolidBlockDef blk = effective_solid(stage, s);
        const Vec2 left_pt{blk.x_min, blk.top_y_left};
        const Vec2 right_pt{blk.x_max, blk.top_y_right};
        const std::array<Vec2, 2> pts = {left_pt, right_pt};
        for (const Vec2& pt : pts) {
            if (is_point_inside_lava(stage, pt.x, pt.y)) {
                continue;
            }
            const int64_t score = static_cast<int64_t>(abs(pt.x - pos.x).raw) +
                                  static_cast<int64_t>(abs(pt.y - pos.y).raw);
            if (!found || score < best_score) {
                found = true;
                best_score = score;
                best = pt;
            }
        }
    }
    return best;
}

[[nodiscard]] Fixed32 distance_to_ground_below(const StageDef& stage, Vec2 pos) noexcept {
    Fixed32 best_dist = Fixed32::from_int(100);
    const uint8_t sc = effective_solid_count(stage);
    for (uint8_t s = 0u; s < sc; ++s) {
        const SolidBlockDef blk = effective_solid(stage, s);
        if (pos.x >= blk.x_min && pos.x <= blk.x_max) {
            const Fixed32 sy = sample_solid_top_y(blk, pos.x);
            if (pos.y >= sy && (pos.y - sy) < best_dist) {
                best_dist = pos.y - sy;
            }
        }
    }
    for (uint8_t p = 0u; p < stage.platform_count && p < kMaxPlatforms; ++p) {
        const PlatformDef& plat = stage.platforms[p];
        if (pos.x >= plat.x_min && pos.x <= plat.x_max) {
            if (pos.y >= plat.y && (pos.y - plat.y) < best_dist) {
                best_dist = pos.y - plat.y;
            }
        }
    }
    return best_dist;
}

[[nodiscard]] bool fighter_is_vulnerable_target(const PerceivedFighter& f) noexcept {
    return f.active != 0u &&
           f.action_state != ActionState::Inactive &&
           f.action_state != ActionState::Respawn;
}

}  // namespace

void CpuBrain::reset(uint32_t seed) noexcept {
    rng_ = Xorshift32::from_seed(seed);
    history_ = {};
    history_write_ = 0u;
    history_count_ = 0u;
    last_seen_frame_ = 0xFFFFFFFFu;
    was_in_hitlag_ = false;
    di_latched_ = false;
    di_stick_x_ = 0;
    di_stick_y_ = 0;
    ledge_wait_frames_ = 0u;
    ledge_choice_ = 0u;
    air_jump_cooldown_ = 0u;
    up_special_delay_ = 0u;
    shield_hold_frames_ = 0u;
    dodge_cooldown_ = 0u;
    target_slot_ = -1;
    target_lock_frames_ = 0u;
    decision_cooldown_ = 0u;
    jump_hold_frames_ = 0u;
    drop_through_cooldown_ = 0u;
    cliff_jump_frames_ = 0u;
    charge_hold_frames_ = 0u;
    last_chosen_move_ = 0u;
    repeat_count_ = 0u;
    strafe_bias_ = 1;
    strafe_timer_ = 0u;
}

void CpuBrain::record_snapshot(const GameState& state) noexcept {
    PerceivedWorld snap{};
    snap.frame = state.frame;
    snap.stage_timer = state.stage.stage_timer;
    snap.hazards_enabled = state.stage.hazards_enabled;

    for (std::size_t i = 0u; i < kMaxPlayers; ++i) {
        const FighterState& f = state.fighters[i];
        snap.fighters[i] = PerceivedFighter{
            f.pos,
            f.vel,
            f.damage,
            f.shield_hp,
            f.active_move_id,
            f.state_frame,
            f.action_state,
            f.facing,
            f.grounded,
            f.active,
            f.held_item,
        };
    }
    for (std::size_t p = 0u; p < kMaxProjectiles; ++p) {
        const ProjectileState& pr = state.projectiles[p];
        snap.projectiles[p] = PerceivedProjectile{
            pr.pos,
            pr.vel,
            pr.owner,
            pr.active,
        };
    }
    for (std::size_t it = 0u; it < kMaxItems; ++it) {
        const ItemState& item = state.items[it];
        snap.items[it] = PerceivedItem{
            item.pos,
            item.kind,
            item.phase,
            item.owner,
            item.flags,
        };
    }

    history_[history_write_] = snap;
    history_write_ = (history_write_ + 1u) % kCpuPerceptionFrames;
    if (history_count_ < kCpuPerceptionFrames) {
        ++history_count_;
    }
}

const PerceivedWorld& CpuBrain::read_delayed_world(uint8_t delay_frames) const noexcept {
    if (history_count_ == 0u) {
        return history_[0];
    }
    const std::size_t latest = (history_write_ + kCpuPerceptionFrames - 1u) % kCpuPerceptionFrames;
    const std::size_t max_back = history_count_ - 1u;
    const std::size_t back = (static_cast<std::size_t>(delay_frames) <= max_back)
                                 ? static_cast<std::size_t>(delay_frames)
                                 : max_back;
    const std::size_t idx = (latest + kCpuPerceptionFrames - back) % kCpuPerceptionFrames;
    return history_[idx];
}

bool CpuBrain::roll_pct(uint8_t pct) noexcept {
    if (pct >= 100u) {
        return true;
    }
    if (pct == 0u) {
        return false;
    }
    return (rng_.next_u32() % 100u) < static_cast<uint32_t>(pct);
}

PlayerInput CpuBrain::compute_input(
    const GameState& state,
    std::size_t self_slot,
    uint8_t level,
    const SimRules& rules) noexcept {
    PlayerInput out{};
    if (self_slot >= kMaxPlayers) {
        return out;
    }

    const FighterState& self = state.fighters[self_slot];
    if (self.active == 0u ||
        self.action_state == ActionState::Inactive ||
        self.action_state == ActionState::Respawn) {
        was_in_hitlag_ = false;
        di_latched_ = false;
        shield_hold_frames_ = 0u;
        ledge_wait_frames_ = 0u;
        last_seen_frame_ = state.frame;
        record_snapshot(state);
        return out;
    }

    const bool contiguous = (last_seen_frame_ != 0xFFFFFFFFu) && (state.frame == last_seen_frame_ + 1u);
    if (!contiguous) {
        history_write_ = 0u;
        history_count_ = 0u;
        was_in_hitlag_ = false;
        di_latched_ = false;
        ledge_wait_frames_ = 0u;
        air_jump_cooldown_ = 0u;
        up_special_delay_ = 0u;
        shield_hold_frames_ = 0u;
        dodge_cooldown_ = 0u;
        decision_cooldown_ = 0u;
        jump_hold_frames_ = 0u;
        drop_through_cooldown_ = 0u;
        cliff_jump_frames_ = 0u;
        charge_hold_frames_ = 0u;
    }
    last_seen_frame_ = state.frame;

    record_snapshot(state);

    if (air_jump_cooldown_ > 0u) {
        --air_jump_cooldown_;
    }
    if (dodge_cooldown_ > 0u) {
        --dodge_cooldown_;
    }
    if (decision_cooldown_ > 0u) {
        --decision_cooldown_;
    }
    if (drop_through_cooldown_ > 0u) {
        --drop_through_cooldown_;
    }
    if (target_lock_frames_ > 0u) {
        --target_lock_frames_;
    }

    const CpuLevelProfile prof = cpu_level_profile(level);
    const PerceivedWorld& delayed = read_delayed_world(prof.reaction_delay_frames);
    const StageDef& stage = rules.stage(static_cast<StageId>(state.stage.stage_id));
    const CharacterDef& ch = rules.character(self.character_id);
    const Fixed32 stage_mid_x = (stage.floor_x_min + stage.floor_x_max) / Fixed32::from_int(2);

    // =========================================================================
    // LAYER 0: Hitlag / Hitstun Survival DI, Tech, & Grabbed (physics untouched)
    // =========================================================================
    if (self.action_state == ActionState::Grabbed) {
        was_in_hitlag_ = false;
        di_latched_ = false;
        shield_hold_frames_ = 0u;
        return out;
    }

    if (self.action_state == ActionState::Hitlag || self.action_state == ActionState::Hitstun) {
        shield_hold_frames_ = 0u;
        if (!di_latched_) {
            di_latched_ = true;
            if (roll_pct(prof.di_accuracy_pct)) {
                di_stick_x_ = (self.pos.x >= stage_mid_x) ? static_cast<int8_t>(-127)
                                                          : static_cast<int8_t>(127);
                di_stick_y_ = (self.pos.y < stage.floor_y + Fixed32::from_int(3))
                                  ? static_cast<int8_t>(100)
                                  : static_cast<int8_t>(-45);
            } else {
                di_stick_x_ = 0;
                di_stick_y_ = 0;
            }
        }

        if (self.action_state == ActionState::Hitlag) {
            const bool first_hitlag_tick = !was_in_hitlag_;
            was_in_hitlag_ = true;
            if (!first_hitlag_tick) {
                out.stick_x = di_stick_x_;
                out.stick_y = di_stick_y_;
            }
            return out;
        }

        was_in_hitlag_ = false;
        out.stick_x = di_stick_x_;
        out.stick_y = di_stick_y_;

        // Ground tech attempt right before impact
        if (self.grounded == 0u && self.vel.y < Fixed32::zero()) {
            const Fixed32 gdist = distance_to_ground_below(stage, self.pos);
            if (gdist <= Fixed32::from_ratio(65, 100) &&
                !self.prev_input.has_button(InputButton::Shield) &&
                roll_pct(prof.defense_pct)) {
                out.buttons |= InputButton::Shield;
            }
        }
        return out;
    }
    was_in_hitlag_ = false;
    di_latched_ = false;

    // =========================================================================
    // LAYER 1: Active UpSpecial Steering, Ledge Hang & Overhang-Aware Recovery
    // =========================================================================
    if (self.action_state == ActionState::Attack &&
        self.active_move_id == static_cast<uint16_t>(MoveId::UpSpecial)) {
        const Vec2 target_ledge = nearest_recovery_target(stage, self.pos);
        const MoveDef& up_m = ch.moves[static_cast<std::size_t>(MoveId::UpSpecial)];
        if (up_m.special_behavior == SpecialBehavior::AimableDashRise) {
            const Fixed32 aim_dx = target_ledge.x - self.pos.x;
            const Fixed32 aim_dy = (target_ledge.y + Fixed32::from_ratio(160, 100)) - self.pos.y;
            scale_vector_to_stick(aim_dx, aim_dy, out.stick_x, out.stick_y);
        } else {
            out.stick_x = sign_stick(target_ledge.x - self.pos.x);
            out.stick_y = 64;
        }
        return out;
    }

    if (self.action_state == ActionState::LedgeHang) {
        shield_hold_frames_ = 0u;
        if (self.state_frame < 8u) {
            ledge_wait_frames_ = 0u;
            return out;
        }
        if (ledge_wait_frames_ == 0u) {
            ledge_wait_frames_ = static_cast<uint8_t>(6u + (rng_.next_u32() % 11u));
            // Choose ledge option based on nearest delayed opponent
            Fixed32 nearest_dx = Fixed32::from_int(100);
            for (std::size_t i = 0u; i < kMaxPlayers; ++i) {
                if (i == self_slot || !fighter_is_vulnerable_target(delayed.fighters[i])) {
                    continue;
                }
                const Fixed32 dx = abs(delayed.fighters[i].pos.x - self.pos.x);
                const Fixed32 dy = abs(delayed.fighters[i].pos.y - self.pos.y);
                if (dy < Fixed32::from_int(3) && dx < nearest_dx) {
                    nearest_dx = dx;
                }
            }
            if (nearest_dx < Fixed32::from_ratio(220, 100) && roll_pct(prof.aggression_pct)) {
                ledge_choice_ = 1u;  // LedgeAttack
            } else if (nearest_dx < Fixed32::from_ratio(430, 100) && roll_pct(prof.defense_pct)) {
                ledge_choice_ = 2u;  // LedgeRoll
            } else {
                ledge_choice_ = 0u;  // LedgeClimb
            }
        }
        if (ledge_wait_frames_ > 1u) {
            --ledge_wait_frames_;
            return out;
        }
        ledge_wait_frames_ = 0u;
        if (ledge_choice_ == 1u && !self.prev_input.has_button(InputButton::Attack)) {
            out.buttons |= InputButton::Attack;
        } else if (ledge_choice_ == 2u && !self.prev_input.has_button(InputButton::Shield)) {
            out.buttons |= InputButton::Shield;
        } else {
            out.stick_x = (self.facing >= 0) ? static_cast<int8_t>(127) : static_cast<int8_t>(-127);
        }
        return out;
    }
    ledge_wait_frames_ = 0u;

    const bool over_safe = is_over_safe_solid(stage, self.pos, Fixed32::from_ratio(30, 100));
    if (self.grounded == 0u && !over_safe) {
        shield_hold_frames_ = 0u;
        const Vec2 rec_target = nearest_recovery_target(stage, self.pos);

        // Overhang / ceiling clearance: steer outward horizontally before burning vertical jumps/UpB
        Fixed32 escape_x{};
        if (find_blocking_overhang(stage, self.pos, ch.ecb_height, escape_x)) {
            out.stick_x = sign_stick(escape_x - self.pos.x);
            if (self.jumps_remaining > 0u &&
                self.vel.y < -Fixed32::from_ratio(22, 100) &&
                air_jump_cooldown_ == 0u &&
                !self.prev_input.has_button(InputButton::Jump)) {
                out.buttons |= InputButton::Jump;
                air_jump_cooldown_ = (ch.max_jumps > 2u) ? 11u : 7u;
            }
            return out;
        }

        const Fixed32 dx_to_ledge = rec_target.x - self.pos.x;
        const Fixed32 dy_to_ledge = rec_target.y - self.pos.y;
        const int8_t inward_x = sign_stick(dx_to_ledge);
        out.stick_x = inward_x;

        // Horizontal SideSpecial recovery option (e.g. Blitz Flash Dash) when far and high
        const MoveDef& side_m = ch.moves[static_cast<std::size_t>(MoveId::SideSpecial)];
        if (side_m.boost_mode == MoveBoostMode::LungeNoHelpless &&
            side_m.boost_vel_x >= Fixed32::from_ratio(45, 100) &&
            abs(dx_to_ledge) > Fixed32::from_ratio(540, 100) &&
            self.pos.y >= rec_target.y - Fixed32::from_ratio(60, 100) &&
            self.helpless == 0u &&
            prof.recovery_skill_pct >= 80u &&
            !self.prev_input.has_button(InputButton::Special)) {
            out.stick_x = inward_x;
            out.stick_y = 0;
            out.buttons |= InputButton::Special;
            return out;
        }

        // Midair jump when falling or below ledge height
        const bool want_air_jump =
            (self.jumps_remaining > 0u) &&
            (air_jump_cooldown_ == 0u) &&
            !self.prev_input.has_button(InputButton::Jump) &&
            (self.vel.y <= Fixed32::from_ratio(4, 100) ||
             dy_to_ledge > Fixed32::from_ratio(180, 100));
        if (want_air_jump) {
            out.buttons |= InputButton::Jump;
            air_jump_cooldown_ = (ch.max_jumps > 2u) ? 11u : 6u;
            return out;
        }

        // Up-Special once jumps spent or critically low
        const bool need_up_special =
            self.helpless == 0u &&
            !self.prev_input.has_button(InputButton::Special) &&
            ((self.jumps_remaining == 0u &&
              (dy_to_ledge > -Fixed32::from_ratio(40, 100) || self.vel.y < -Fixed32::from_ratio(18, 100))) ||
             dy_to_ledge > Fixed32::from_ratio(360, 100));
        if (need_up_special) {
            if (prof.recovery_skill_pct < 90u && up_special_delay_ == 0u && !roll_pct(prof.recovery_skill_pct)) {
                up_special_delay_ = static_cast<uint8_t>(4u + (100u - prof.recovery_skill_pct) / 8u);
            }
            if (up_special_delay_ > 0u) {
                --up_special_delay_;
            } else {
                out.stick_x = static_cast<int8_t>(inward_x >= 0 ? 45 : -45);
                out.stick_y = 127;
                out.buttons |= InputButton::Special;
                return out;
            }
        }
        return out;
    }
    up_special_delay_ = 0u;

    // =========================================================================
    // LAYER 2: Stage Hazard & Incoming Projectile Avoidance (Delayed World)
    // =========================================================================
    if (delayed.hazards_enabled != 0u) {
        const uint8_t hc = (stage.hazard_count > static_cast<uint8_t>(kMaxStageHazards))
                               ? static_cast<uint8_t>(kMaxStageHazards)
                               : stage.hazard_count;
        const Fixed32 pad_x = Fixed32::from_ratio(110, 100);
        const Fixed32 pad_y = Fixed32::from_ratio(60, 100);
        for (uint8_t hi = 0u; hi < hc; ++hi) {
            const StageHazardDef& hdef = stage.hazards[hi];
            if (hdef.kind == HazardKind::None) {
                continue;
            }
            const HazardRuntimeState hrs = evaluate_stage_hazard(hdef, delayed.stage_timer);
            if (hrs.phase != HazardPhase::Warning && hrs.phase != HazardPhase::Active) {
                continue;
            }
            const bool in_x = (self.pos.x >= hrs.cur_x_min - pad_x) &&
                              (self.pos.x <= hrs.cur_x_max + pad_x);
            const bool in_y = (self.pos.y + ch.ecb_height >= hrs.cur_y_min - pad_y) &&
                              (self.pos.y <= hrs.cur_y_max + pad_y);
            if (in_x && in_y) {
                const Fixed32 hmid_x = (hrs.cur_x_min + hrs.cur_x_max) / Fixed32::from_int(2);
                int8_t esc_dir = (self.pos.x >= hmid_x) ? static_cast<int8_t>(127)
                                                        : static_cast<int8_t>(-127);
                // Don't escape straight off an outer stage edge if center is clear
                if ((esc_dir > 0 && self.pos.x > stage.floor_x_max - Fixed32::from_int(3)) ||
                    (esc_dir < 0 && self.pos.x < stage.floor_x_min + Fixed32::from_int(3))) {
                    esc_dir = static_cast<int8_t>(-esc_dir);
                }
                out.stick_x = esc_dir;
                if ((hdef.kind == HazardKind::PassingVehicle ||
                     hdef.kind == HazardKind::LavaZone ||
                     hdef.kind == HazardKind::WaterfallCurrent) &&
                    !self.prev_input.has_button(InputButton::Jump) &&
                    (self.grounded != 0u || self.jumps_remaining > 0u)) {
                    out.buttons |= InputButton::Jump;
                }
                return out;
            }
        }
    }

    // Incoming projectile defense (delayed snapshot)
    if (dodge_cooldown_ == 0u) {
        const Fixed32 chest_y = self.pos.y + Fixed32::from_ratio(95, 100);
        for (std::size_t pi = 0u; pi < kMaxProjectiles; ++pi) {
            const PerceivedProjectile& pr = delayed.projectiles[pi];
            if (pr.active == 0u || pr.owner == static_cast<int8_t>(self_slot)) {
                continue;
            }
            const Fixed32 to_self_x = self.pos.x - pr.pos.x;
            const bool heading_toward =
                (to_self_x.raw > 0 && pr.vel.x.raw > 0) ||
                (to_self_x.raw < 0 && pr.vel.x.raw < 0);
            if (!heading_toward) {
                continue;
            }
            const Fixed32 adx = abs(to_self_x);
            const Fixed32 ady = abs(chest_y - pr.pos.y);
            if (adx <= Fixed32::from_ratio(550, 100) && ady <= Fixed32::from_ratio(185, 100)) {
                dodge_cooldown_ = 14u;
                if (roll_pct(prof.defense_pct)) {
                    const MoveDef& down_m = ch.moves[static_cast<std::size_t>(MoveId::DownSpecial)];
                    if (down_m.special_behavior == SpecialBehavior::Reflector &&
                        !self.prev_input.has_button(InputButton::Special) &&
                        roll_pct(static_cast<uint8_t>(std::min<int>(100, static_cast<int>(prof.special_pct) + 20)))) {
                        out.stick_y = -127;
                        out.buttons |= InputButton::Special;
                        return out;
                    }
                    if (self.grounded != 0u && self.shield_hp > Fixed32::from_int(18) && roll_pct(55u)) {
                        shield_hold_frames_ = 12u;
                        out.buttons |= InputButton::Shield;
                        return out;
                    }
                    if ((self.grounded != 0u || self.jumps_remaining > 0u) &&
                        !self.prev_input.has_button(InputButton::Jump)) {
                        out.stick_x = sign_stick(pr.pos.x - self.pos.x);
                        out.buttons |= InputButton::Jump;
                        return out;
                    }
                }
                break;
            }
        }
    }

    // =========================================================================
    // LAYER 3: Close-Range Delayed Defense, CounterRiposte & Shield Safety
    // =========================================================================
    if (shield_hold_frames_ > 0u) {
        --shield_hold_frames_;
        if (self.shield_hp < Fixed32::from_int(14)) {
            shield_hold_frames_ = 0u;
            out.buttons |= InputButton::Shield;
            out.stick_x = (self.pos.x >= stage_mid_x) ? static_cast<int8_t>(-127)
                                                      : static_cast<int8_t>(127);
            return out;
        }
        out.buttons |= InputButton::Shield;
        return out;
    }

    if (dodge_cooldown_ == 0u) {
        for (std::size_t i = 0u; i < kMaxPlayers; ++i) {
            if (i == self_slot || !fighter_is_vulnerable_target(delayed.fighters[i])) {
                continue;
            }
            const PerceivedFighter& opp = delayed.fighters[i];
            if (opp.action_state != ActionState::Attack) {
                continue;
            }
            const Fixed32 dx = self.pos.x - opp.pos.x;
            const Fixed32 dy = abs(self.pos.y - opp.pos.y);
            const bool opp_facing_me =
                (dx.raw >= 0 && opp.facing > 0) || (dx.raw <= 0 && opp.facing < 0);
            if (opp_facing_me && abs(dx) <= Fixed32::from_ratio(320, 100) && dy <= Fixed32::from_ratio(200, 100)) {
                dodge_cooldown_ = static_cast<uint8_t>(12u + prof.action_cooldown_frames / 2u);
                if (roll_pct(prof.defense_pct)) {
                    const MoveDef& down_m = ch.moves[static_cast<std::size_t>(MoveId::DownSpecial)];
                    if (down_m.special_behavior == SpecialBehavior::CounterRiposte &&
                        !self.prev_input.has_button(InputButton::Special) &&
                        roll_pct(prof.special_pct)) {
                        out.stick_y = -127;
                        out.buttons |= InputButton::Special;
                        return out;
                    }
                    if (self.grounded != 0u && self.shield_hp > Fixed32::from_int(18)) {
                        const uint32_t pick = rng_.next_u32() % 100u;
                        if (pick < 60u) {
                            shield_hold_frames_ = static_cast<uint8_t>(10u + (rng_.next_u32() % 7u));
                            out.buttons |= InputButton::Shield;
                            return out;
                        }
                        if (pick < 82u) {
                            // Roll away from attacker
                            out.buttons |= InputButton::Shield;
                            out.stick_x = (dx.raw >= 0) ? static_cast<int8_t>(127) : static_cast<int8_t>(-127);
                            return out;
                        }
                        // Spot dodge
                        out.buttons |= InputButton::Shield;
                        out.stick_y = -127;
                        return out;
                    }
                    if (self.grounded != 0u && !self.prev_input.has_button(InputButton::Jump)) {
                        out.stick_x = (dx.raw >= 0) ? static_cast<int8_t>(127) : static_cast<int8_t>(-127);
                        out.buttons |= InputButton::Jump;
                        return out;
                    }
                }
                break;
            }
        }
    }

    return out;
}

}  // namespace edgecase::sim

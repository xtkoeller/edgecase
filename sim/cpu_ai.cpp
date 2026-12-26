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

struct SolidDeckSpan {
    Fixed32 x_min{};
    Fixed32 x_max{};
    Fixed32 bottom_y{};
    Fixed32 top_y_max{};
};

[[nodiscard]] SolidDeckSpan find_contiguous_solid_deck_span(
    const StageDef& stage,
    uint8_t seed_idx) noexcept {
    const uint8_t sc = effective_solid_count(stage);
    std::array<bool, kMaxSolidBlocks> in_span{};
    const uint8_t safe_seed = (seed_idx < sc) ? seed_idx : 0u;
    in_span[safe_seed] = true;

    const Fixed32 x_tol = Fixed32::from_ratio(15, 100);
    const Fixed32 y_tol = Fixed32::from_ratio(25, 100);
    for (uint8_t pass = 0u; pass < sc; ++pass) {
        bool expanded = false;
        for (uint8_t j = 0u; j < sc; ++j) {
            if (in_span[j]) {
                continue;
            }
            const SolidBlockDef b = effective_solid(stage, j);
            for (uint8_t k = 0u; k < sc; ++k) {
                if (!in_span[k]) {
                    continue;
                }
                const SolidBlockDef a = effective_solid(stage, k);
                if (b.x_min > a.x_max + x_tol || b.x_max < a.x_min - x_tol) {
                    continue;
                }
                const Fixed32 ov_min = max(a.x_min, b.x_min);
                const Fixed32 ov_max = min(a.x_max, b.x_max);
                const Fixed32 seam_x = (ov_min + ov_max) / Fixed32::from_int(2);
                const Fixed32 a_top = sample_solid_top_y(a, clamp(seam_x, a.x_min, a.x_max));
                const Fixed32 b_top = sample_solid_top_y(b, clamp(seam_x, b.x_min, b.x_max));
                if (b.bottom_y <= a_top + y_tol && b_top >= a.bottom_y - y_tol) {
                    in_span[j] = true;
                    expanded = true;
                    break;
                }
            }
        }
        if (!expanded) {
            break;
        }
    }

    const SolidBlockDef seed = effective_solid(stage, safe_seed);
    SolidDeckSpan span{
        seed.x_min,
        seed.x_max,
        seed.bottom_y,
        max(seed.top_y_left, seed.top_y_right),
    };
    for (uint8_t j = 0u; j < sc; ++j) {
        if (!in_span[j]) {
            continue;
        }
        const SolidBlockDef b = effective_solid(stage, j);
        const Fixed32 b_top = max(b.top_y_left, b.top_y_right);
        if (b.x_min < span.x_min) {
            span.x_min = b.x_min;
        }
        if (b.x_max > span.x_max) {
            span.x_max = b.x_max;
        }
        if (b.bottom_y < span.bottom_y) {
            span.bottom_y = b.bottom_y;
        }
        if (b_top > span.top_y_max) {
            span.top_y_max = b_top;
        }
    }
    return span;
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
    for (uint8_t p = 0u; p < stage.platform_count && p < kMaxPlatforms; ++p) {
        const PlatformDef& plat = stage.platforms[p];
        if (pos.x >= plat.x_min && pos.x <= plat.x_max &&
            pos.y >= plat.y - y_tol && !is_point_inside_lava(stage, pos.x, plat.y)) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] bool is_standing_on_pass_through_platform(const StageDef& stage, Vec2 pos) noexcept {
    const Fixed32 tol = Fixed32::from_ratio(22, 100);
    for (uint8_t p = 0u; p < stage.platform_count && p < kMaxPlatforms; ++p) {
        const PlatformDef& plat = stage.platforms[p];
        if (pos.x >= plat.x_min && pos.x <= plat.x_max && abs(pos.y - plat.y) <= tol) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] bool has_safe_surface_at_x(const StageDef& stage, Fixed32 x, Fixed32 ref_y) noexcept {
    const uint8_t sc = effective_solid_count(stage);
    for (uint8_t s = 0u; s < sc; ++s) {
        const SolidBlockDef blk = effective_solid(stage, s);
        if (x >= blk.x_min && x <= blk.x_max) {
            const Fixed32 sy = sample_solid_top_y(blk, x);
            if (!is_point_inside_lava(stage, x, sy) &&
                sy >= ref_y - Fixed32::from_ratio(280, 100)) {
                return true;
            }
        }
    }
    for (uint8_t p = 0u; p < stage.platform_count && p < kMaxPlatforms; ++p) {
        const PlatformDef& plat = stage.platforms[p];
        if (x >= plat.x_min && x <= plat.x_max &&
            plat.y >= ref_y - Fixed32::from_ratio(280, 100)) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] bool has_safe_solid_below_tier(
    const StageDef& stage,
    Fixed32 x,
    Fixed32 ceiling_bottom_y) noexcept {
    const uint8_t sc = effective_solid_count(stage);
    const Fixed32 pad = Fixed32::from_ratio(35, 100);
    for (uint8_t s = 0u; s < sc; ++s) {
        const SolidBlockDef blk = effective_solid(stage, s);
        if (x >= blk.x_min + pad && x <= blk.x_max - pad) {
            const Fixed32 sy = sample_solid_top_y(blk, x);
            if (sy < ceiling_bottom_y - Fixed32::from_ratio(50, 100) &&
                !is_point_inside_lava(stage, x, sy)) {
                return true;
            }
        }
    }
    return false;
}

[[nodiscard]] bool find_exit_stepping_platform(
    const StageDef& stage,
    Fixed32 exit_x,
    int8_t exit_dir,
    Fixed32 self_y,
    Fixed32 target_top_y,
    PlatformDef& out_plat) noexcept {
    bool found = false;
    Fixed32 best_y = Fixed32::zero();
    for (uint8_t p = 0u; p < stage.platform_count && p < kMaxPlatforms; ++p) {
        const PlatformDef& plat = stage.platforms[p];
        if (plat.y <= self_y + Fixed32::from_ratio(30, 100) ||
            plat.y >= target_top_y - Fixed32::from_ratio(30, 100)) {
            continue;
        }
        const bool near_exit =
            (exit_dir > 0)
                ? (plat.x_max >= exit_x + Fixed32::from_ratio(60, 100) &&
                   plat.x_min <= exit_x + Fixed32::from_ratio(360, 100))
                : (plat.x_min <= exit_x - Fixed32::from_ratio(60, 100) &&
                   plat.x_max >= exit_x - Fixed32::from_ratio(360, 100));
        if (!near_exit) {
            continue;
        }
        if (!found || plat.y < best_y) {
            found = true;
            best_y = plat.y;
            out_plat = plat;
        }
    }
    return found;
}

[[nodiscard]] bool find_standing_solid_deck_span(
    const StageDef& stage,
    Vec2 pos,
    SolidDeckSpan& out_span) noexcept {
    const uint8_t sc = effective_solid_count(stage);
    const Fixed32 tol = Fixed32::from_ratio(50, 100);
    for (uint8_t s = 0u; s < sc; ++s) {
        const SolidBlockDef blk = effective_solid(stage, s);
        if (pos.x >= blk.x_min - Fixed32::from_ratio(15, 100) &&
            pos.x <= blk.x_max + Fixed32::from_ratio(15, 100)) {
            const Fixed32 sy = sample_solid_top_y(blk, pos.x);
            if (abs(pos.y - sy) <= tol) {
                out_span = find_contiguous_solid_deck_span(stage, s);
                return true;
            }
        }
    }
    return false;
}

[[nodiscard]] bool find_tier_separator(
    const StageDef& stage,
    Vec2 self_pos,
    Vec2 goal_pos,
    SolidDeckSpan& out_span,
    bool& out_climbing_up) noexcept {
    const uint8_t sc = effective_solid_count(stage);
    for (uint8_t s = 0u; s < sc; ++s) {
        const SolidDeckSpan span = find_contiguous_solid_deck_span(stage, s);

        // Case 1: Climbing UP from beneath or beside the outer rim of an elevated solid deck
        // Must genuinely be an elevated deck over a lower solid tier (or have an adjacent stepping platform),
        // so split ground-anchored cliffs (e.g. CascadeGorge) are never misclassified as solid ceilings.
        const bool goal_on_or_above_deck =
            (goal_pos.y >= span.bottom_y - Fixed32::from_ratio(15, 100)) &&
            (goal_pos.x >= span.x_min - Fixed32::from_ratio(50, 100)) &&
            (goal_pos.x <= span.x_max + Fixed32::from_ratio(50, 100));
        const bool self_under_ceiling =
            (self_pos.y < span.bottom_y + Fixed32::from_ratio(15, 100));
        const bool self_climbing_outer_rim =
            (self_pos.y < span.top_y_max - Fixed32::from_ratio(30, 100)) &&
            (self_pos.x < span.x_min - Fixed32::from_ratio(10, 100) ||
             self_pos.x > span.x_max + Fixed32::from_ratio(10, 100));
        if (goal_on_or_above_deck && (self_under_ceiling || self_climbing_outer_rim)) {
            const bool left_below = has_safe_solid_below_tier(
                stage, span.x_min - Fixed32::from_ratio(135, 100), span.bottom_y);
            const bool right_below = has_safe_solid_below_tier(
                stage, span.x_max + Fixed32::from_ratio(135, 100), span.bottom_y);
            const bool under_self_below = has_safe_solid_below_tier(
                stage, clamp(self_pos.x, span.x_min, span.x_max), span.bottom_y);
            PlatformDef dummy_plat{};
            const bool has_step_plat =
                find_exit_stepping_platform(stage, span.x_min, -1, self_pos.y, span.top_y_max, dummy_plat) ||
                find_exit_stepping_platform(stage, span.x_max, 1, self_pos.y, span.top_y_max, dummy_plat);
            if (left_below || right_below || under_self_below || has_step_plat) {
                out_span = span;
                out_climbing_up = true;
                return true;
            }
        }

        // Case 2: Dropping DOWN from a solid upper deck (or mid-drop just outside its rim) to a lower solid tier
        // Requires goal_pos to actually be over a safe lower surface (never dropping off for an offstage target).
        const bool self_on_upper_deck =
            (self_pos.y >= span.bottom_y - Fixed32::from_ratio(15, 100)) &&
            (self_pos.x >= span.x_min - Fixed32::from_ratio(450, 100)) &&
            (self_pos.x <= span.x_max + Fixed32::from_ratio(450, 100));
        const bool goal_below_ceiling =
            (goal_pos.y < span.bottom_y - Fixed32::from_ratio(40, 100)) &&
            is_over_safe_solid(stage, goal_pos, Fixed32::from_ratio(40, 100));
        if (self_on_upper_deck && goal_below_ceiling) {
            const bool left_safe = has_safe_solid_below_tier(
                stage, span.x_min - Fixed32::from_ratio(135, 100), span.bottom_y);
            const bool right_safe = has_safe_solid_below_tier(
                stage, span.x_max + Fixed32::from_ratio(135, 100), span.bottom_y);
            if (left_safe || right_safe) {
                out_span = span;
                out_climbing_up = false;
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
            if (pos.y < blk.bottom_y + Fixed32::from_ratio(40, 100) &&
                head_y < top_y) {
                const SolidDeckSpan span = find_contiguous_solid_deck_span(stage, s);
                const Fixed32 dist_left = abs(pos.x - span.x_min);
                const Fixed32 dist_right = abs(span.x_max - pos.x);
                out_escape_x = (dist_left <= dist_right) ? (span.x_min - margin) : (span.x_max + margin);
                return true;
            }
        }
    }
    return false;
}

// Detects a step-up wall/cliff ahead (such as Starship Cruiser's 4.8u dorsal fin sheer drop cliff)
// so the CPU climbs over it with full-hop + midair-jump instead of running against the wall.
[[nodiscard]] bool detect_cliff_wall_ahead(
    const StageDef& stage,
    Vec2 pos,
    int8_t dir,
    Fixed32& out_cliff_top_y,
    Fixed32& out_cliff_x) noexcept {
    if (dir == 0) {
        return false;
    }
    const Fixed32 step_rise_min = Fixed32::from_ratio(80, 100);
    const uint8_t sc = effective_solid_count(stage);
    static constexpr std::array<int32_t, 4> kProbeDist100 = {55, 120, 200, 290};
    for (int32_t d100 : kProbeDist100) {
        const Fixed32 px = pos.x + Fixed32::from_int(dir > 0 ? 1 : -1) * Fixed32::from_ratio(d100, 100);
        for (uint8_t s = 0u; s < sc; ++s) {
            const SolidBlockDef blk = effective_solid(stage, s);
            if (px >= blk.x_min && px <= blk.x_max) {
                const Fixed32 sy = sample_solid_top_y(blk, px);
                // Solid top rises steeply above our current feet, and our body overlaps its side wall
                if (sy > pos.y + step_rise_min && pos.y >= blk.bottom_y - Fixed32::from_ratio(40, 100)) {
                    // Make sure we aren't already smoothly standing on this same sloped block
                    const bool already_on_blk =
                        (pos.x >= blk.x_min && pos.x <= blk.x_max &&
                         abs(pos.y - sample_solid_top_y(blk, pos.x)) <= Fixed32::from_ratio(45, 100));
                    if (!already_on_blk) {
                        out_cliff_top_y = (dir > 0) ? blk.top_y_left : blk.top_y_right;
                        if (sy > out_cliff_top_y) {
                            out_cliff_top_y = sy;
                        }
                        out_cliff_x = (dir > 0) ? blk.x_min : blk.x_max;
                        return true;
                    }
                }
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
        const std::array<Vec2, 2> pts = {
            Vec2{blk.x_min, blk.top_y_left},
            Vec2{blk.x_max, blk.top_y_right},
        };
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
           f.action_state != ActionState::Respawn &&
           f.action_state != ActionState::Swallowed;
}

[[nodiscard]] bool point_in_active_or_warning_hazard(
    const StageDef& stage,
    uint8_t hazards_enabled,
    uint32_t stage_timer,
    Vec2 pos) noexcept {
    if (is_point_inside_lava(stage, pos.x, pos.y)) {
        return true;
    }
    if (hazards_enabled == 0u) {
        return false;
    }
    const uint8_t hc = (stage.hazard_count > static_cast<uint8_t>(kMaxStageHazards))
                           ? static_cast<uint8_t>(kMaxStageHazards)
                           : stage.hazard_count;
    for (uint8_t i = 0u; i < hc; ++i) {
        const StageHazardDef& h = stage.hazards[i];
        if (h.kind == HazardKind::None) {
            continue;
        }
        const HazardRuntimeState hrs = evaluate_stage_hazard(h, stage_timer);
        if (hrs.phase != HazardPhase::Warning && hrs.phase != HazardPhase::Active) {
            continue;
        }
        if (pos.x >= hrs.cur_x_min - Fixed32::from_ratio(60, 100) &&
            pos.x <= hrs.cur_x_max + Fixed32::from_ratio(60, 100) &&
            pos.y >= hrs.cur_y_min - Fixed32::from_ratio(40, 100) &&
            pos.y <= hrs.cur_y_max + Fixed32::from_ratio(40, 100)) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] const MoveDef& effective_neutral_special_move(
    const FighterState& self,
    const SimRules& rules) noexcept {
    if (self.copied_character >= 0 &&
        static_cast<std::size_t>(self.copied_character) < kCharacterCount) {
        if (self.copied_character == static_cast<int8_t>(CharacterId::Fluxo)) {
            const uint8_t form = fluxo_form(self);
            if (form > 0u) {
                return detail::kFluxoAltDefs[form - 1u]
                    .moves[static_cast<std::size_t>(MoveId::NeutralSpecial)];
            }
            return rules.character(CharacterId::Fluxo)
                .moves[static_cast<std::size_t>(MoveId::NeutralSpecial)];
        }
        return rules.character(static_cast<CharacterId>(self.copied_character))
            .moves[static_cast<std::size_t>(MoveId::NeutralSpecial)];
    }
    return effective_move_def(self, MoveId::NeutralSpecial, rules);
}

[[nodiscard]] bool has_tether_los(
    const StageDef& stage,
    Vec2 self_pos,
    Vec2 ledge_pos) noexcept {
    const Vec2 los_start{self_pos.x, self_pos.y + Fixed32::from_ratio(110, 100)};
    const uint8_t sc = effective_solid_count(stage);
    for (int k = 1; k <= 4; ++k) {
        const Fixed32 sx_p =
            los_start.x + ((ledge_pos.x - los_start.x) * Fixed32::from_int(k)) / Fixed32::from_int(5);
        const Fixed32 sy_p =
            los_start.y + ((ledge_pos.y - los_start.y) * Fixed32::from_int(k)) / Fixed32::from_int(5);
        for (uint8_t s = 0u; s < sc; ++s) {
            const SolidBlockDef blk = effective_solid(stage, s);
            if (sx_p > blk.x_min && sx_p < blk.x_max &&
                sy_p > blk.bottom_y && sy_p < sample_solid_top_y(blk, sx_p)) {
                return false;
            }
        }
    }
    return true;
}

[[nodiscard]] const ProjectileState* find_owned_proj(
    const GameState& state,
    std::size_t self_slot,
    uint16_t move_id) noexcept {
    for (std::size_t p = 0u; p < kMaxProjectiles; ++p) {
        const ProjectileState& pr = state.projectiles[p];
        if (pr.active != 0u && pr.owner == static_cast<int8_t>(self_slot) && pr.move_id == move_id) {
            return &pr;
        }
    }
    return nullptr;
}

[[nodiscard]] const ProjectileState* find_owned_holo_tree(
    const GameState& state,
    std::size_t self_slot) noexcept {
    for (std::size_t p = 0u; p < kMaxProjectiles; ++p) {
        const ProjectileState& pr = state.projectiles[p];
        if (pr.active != 0u && pr.owner == static_cast<int8_t>(self_slot) &&
            (pr.move_id == kProjMoveIdHoloTreeSeed ||
             pr.move_id == kProjMoveIdHoloTree ||
             pr.move_id == kProjMoveIdHoloTreeFall)) {
            return &pr;
        }
    }
    return nullptr;
}

[[nodiscard]] bool is_civic_pocketable_proj_ai(
    const PerceivedProjectile& p,
    int8_t self_slot) noexcept {
    if (p.active == 0u || p.owner == self_slot) {
        return false;
    }
    ProjectileState tmp{};
    tmp.active = p.active;
    tmp.move_id = p.move_id;
    tmp.flags = p.flags;
    if (p.move_id == kProjMoveIdUltimate ||
        p.move_id == kProjMoveIdHoloTreeSeed ||
        p.move_id == kProjMoveIdHoloTree ||
        p.move_id == kProjMoveIdHoloTreeFall ||
        p.move_id == kProjMoveIdPsiThunder ||
        p.move_id == kProjMoveIdPsiFirePillar ||
        (p.move_id == kProjMoveIdPsiFlash && !proj_is_reflected(tmp)) ||
        proj_rocket_is_ridden(tmp)) {
        return false;
    }
    return true;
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
    pending_dodge_kind_ = 0u;
    pending_dodge_dir_ = 0;
    target_slot_ = -1;
    target_lock_frames_ = 0u;
    decision_cooldown_ = 0u;
    jump_hold_frames_ = 0u;
    drop_through_cooldown_ = 0u;
    cliff_jump_frames_ = 0u;
    charge_hold_frames_ = 0u;
    inhale_hold_frames_ = 0u;
    carry_wait_frames_ = 0u;
    carry_decision_ = 0u;
    last_chosen_move_ = 0u;
    repeat_count_ = 0u;
    strafe_bias_ = 1;
    strafe_timer_ = 0u;
    tier_exit_dir_ = 0;
    tier_exit_mode_ = 0u;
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
            pr.move_id,
            pr.owner,
            pr.active,
            pr.flags,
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
        pending_dodge_kind_ = 0u;
        pending_dodge_dir_ = 0;
        ledge_wait_frames_ = 0u;
        jump_hold_frames_ = 0u;
        cliff_jump_frames_ = 0u;
        inhale_hold_frames_ = 0u;
        carry_wait_frames_ = 0u;
        carry_decision_ = 0u;
        tier_exit_dir_ = 0;
        tier_exit_mode_ = 0u;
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
        pending_dodge_kind_ = 0u;
        pending_dodge_dir_ = 0;
        decision_cooldown_ = 0u;
        jump_hold_frames_ = 0u;
        drop_through_cooldown_ = 0u;
        cliff_jump_frames_ = 0u;
        charge_hold_frames_ = 0u;
        inhale_hold_frames_ = 0u;
        carry_wait_frames_ = 0u;
        carry_decision_ = 0u;
        tier_exit_dir_ = 0;
        tier_exit_mode_ = 0u;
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
    if (cliff_jump_frames_ > 0u) {
        --cliff_jump_frames_;
    }
    if (target_lock_frames_ > 0u) {
        --target_lock_frames_;
    }
    if (strafe_timer_ > 0u) {
        --strafe_timer_;
    }

    const CpuLevelProfile prof = cpu_level_profile(level);
    const PerceivedWorld& delayed = read_delayed_world(prof.reaction_delay_frames);
    const StageDef& stage = rules.stage(static_cast<StageId>(state.stage.stage_id));
    const CharacterDef& ch = effective_character_def(self, rules);
    const Fixed32 stage_mid_x = (stage.floor_x_min + stage.floor_x_max) / Fixed32::from_int(2);

    // =========================================================================
    // LAYER 0: Hitlag / Hitstun Survival DI, Tech, Grabbed, Swallowed, SpitStar & InhaleCarry
    // =========================================================================
    const uint8_t eff_level = (level < kMinCpuLevel)
                                  ? kMinCpuLevel
                                  : ((level > kMaxCpuLevel) ? kMaxCpuLevel : level);

    if (self.action_state == ActionState::Swallowed) {
        was_in_hitlag_ = false;
        di_latched_ = false;
        shield_hold_frames_ = 0u;
        pending_dodge_kind_ = 0u;
        pending_dodge_dir_ = 0;
        jump_hold_frames_ = 0u;
        inhale_hold_frames_ = 0u;
        carry_wait_frames_ = 0u;
        carry_decision_ = 0u;
        tier_exit_dir_ = 0;
        tier_exit_mode_ = 0u;
        const uint8_t period = (eff_level >= 9u) ? static_cast<uint8_t>(2u)
                                                 : static_cast<uint8_t>(11u - eff_level);
        if ((self.state_frame % period) == 0u) {
            const bool use_attack = ((self.state_frame / period) & 1u) == 0u;
            if (use_attack && !self.prev_input.has_button(InputButton::Attack)) {
                out.buttons |= InputButton::Attack;
            } else if (!self.prev_input.has_button(InputButton::Jump)) {
                out.buttons |= InputButton::Jump;
            } else {
                out.buttons |= InputButton::Special;
            }
            out.stick_x = use_attack ? static_cast<int8_t>(127) : static_cast<int8_t>(-127);
        }
        return out;
    }

    if (self.action_state == ActionState::SpitStar) {
        was_in_hitlag_ = false;
        shield_hold_frames_ = 0u;
        pending_dodge_kind_ = 0u;
        pending_dodge_dir_ = 0;
        jump_hold_frames_ = 0u;
        inhale_hold_frames_ = 0u;
        carry_wait_frames_ = 0u;
        carry_decision_ = 0u;
        tier_exit_dir_ = 0;
        tier_exit_mode_ = 0u;
        if (roll_pct(prof.di_accuracy_pct)) {
            out.stick_x = (self.pos.x >= stage_mid_x) ? static_cast<int8_t>(-127)
                                                      : static_cast<int8_t>(127);
            out.stick_y = 64;
        }
        return out;
    }

    if (self.action_state == ActionState::InhaleCarry) {
        was_in_hitlag_ = false;
        di_latched_ = false;
        shield_hold_frames_ = 0u;
        pending_dodge_kind_ = 0u;
        pending_dodge_dir_ = 0;
        jump_hold_frames_ = 0u;
        inhale_hold_frames_ = 0u;
        tier_exit_dir_ = 0;
        tier_exit_mode_ = 0u;
        if (self.special_phase == 0u) {
            if (carry_decision_ == 0u) {
                carry_wait_frames_ = static_cast<uint8_t>(
                    12u + (10u - eff_level) + static_cast<uint8_t>(rng_.next_u32() % 4u));
                bool can_copy = false;
                uint8_t copy_pct = 55u;
                if (self.copied_character < 0 &&
                    self.grab_partner >= 0 &&
                    static_cast<std::size_t>(self.grab_partner) < kMaxPlayers) {
                    const FighterState& vic = state.fighters[static_cast<std::size_t>(self.grab_partner)];
                    const MoveDef& v_neut = effective_move_def(vic, MoveId::NeutralSpecial, rules);
                    if (v_neut.special_behavior != SpecialBehavior::InhaleCopy) {
                        can_copy = true;
                        if (v_neut.spawns_projectile != 0u ||
                            v_neut.special_behavior == SpecialBehavior::SeismicWave ||
                            v_neut.special_behavior == SpecialBehavior::ChargePunch ||
                            v_neut.special_behavior == SpecialBehavior::HydroStream ||
                            v_neut.special_behavior == SpecialBehavior::SolarBurst ||
                            v_neut.special_behavior == SpecialBehavior::PyroFlame) {
                            copy_pct = 65u;
                        }
                    }
                }
                carry_decision_ = (can_copy && roll_pct(copy_pct)) ? 1u : 2u;
            }

            if (self.state_frame >= carry_wait_frames_ && self.state_frame >= 10u) {
                if (carry_decision_ == 1u) {
                    out.stick_y = -127;  // Swallow & Copy
                } else {
                    // Aim SpitStar toward a 3-6P bystander to bowl them, else toward nearest outer blast zone
                    int8_t spit_dir = (self.pos.x >= stage_mid_x) ? static_cast<int8_t>(127)
                                                                  : static_cast<int8_t>(-127);
                    Fixed32 best_bystander_dx = Fixed32::from_int(12);
                    for (std::size_t i = 0u; i < kMaxPlayers; ++i) {
                        if (i == self_slot || static_cast<int8_t>(i) == self.grab_partner ||
                            !fighter_is_vulnerable_target(delayed.fighters[i])) {
                            continue;
                        }
                        const Fixed32 adx_b = abs(delayed.fighters[i].pos.x - self.pos.x);
                        const Fixed32 ady_b = abs(delayed.fighters[i].pos.y - self.pos.y);
                        if (adx_b < best_bystander_dx && ady_b <= Fixed32::from_ratio(320, 100)) {
                            best_bystander_dx = adx_b;
                            spit_dir = sign_stick(delayed.fighters[i].pos.x - self.pos.x);
                        }
                    }
                    out.stick_x = (spit_dir != 0) ? spit_dir : static_cast<int8_t>(127);
                    if (!self.prev_input.has_button(InputButton::Attack)) {
                        out.buttons |= InputButton::Attack;
                    }
                }
                return out;
            }

            if (self.grounded == 0u) {
                out.stick_x = sign_stick(stage_mid_x - self.pos.x);
            }
            return out;
        }
        carry_wait_frames_ = 0u;
        carry_decision_ = 0u;
    } else {
        carry_wait_frames_ = 0u;
        carry_decision_ = 0u;
    }

    if (self.action_state == ActionState::Grabbed) {
        was_in_hitlag_ = false;
        di_latched_ = false;
        shield_hold_frames_ = 0u;
        pending_dodge_kind_ = 0u;
        pending_dodge_dir_ = 0;
        jump_hold_frames_ = 0u;
        tier_exit_dir_ = 0;
        tier_exit_mode_ = 0u;
        return out;
    }

    if (self.action_state == ActionState::Hitlag || self.action_state == ActionState::Hitstun) {
        shield_hold_frames_ = 0u;
        pending_dodge_kind_ = 0u;
        pending_dodge_dir_ = 0;
        jump_hold_frames_ = 0u;
        tier_exit_dir_ = 0;
        tier_exit_mode_ = 0u;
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
    // LAYER 1: Active UpSpecial Steering, Stance/Charge Safety, Ledge & Recovery
    // =========================================================================
    if (self.action_state == ActionState::Attack &&
        self.active_move_id == static_cast<uint16_t>(MoveId::UpSpecial)) {
        const Vec2 target_ledge = nearest_recovery_target(stage, self.pos);
        const MoveDef& up_m = effective_move_def(self, MoveId::UpSpecial, rules);
        if (up_m.special_behavior == SpecialBehavior::PsiRocket) {
            if (self.special_phase == 0u) {
                const ProjectileState* orb = nullptr;
                for (std::size_t p = 0u; p < kMaxProjectiles; ++p) {
                    const ProjectileState& pr = state.projectiles[p];
                    if (pr.active != 0u && pr.move_id == kProjMoveIdPsiThunder &&
                        pr.owner == static_cast<int8_t>(self_slot) && !proj_is_reflected(pr)) {
                        orb = &pr;
                        break;
                    }
                }
                const Vec2 body{self.pos.x, self.pos.y + (ch.ecb_height / Fixed32::from_int(2))};
                const Vec2 to_ledge{target_ledge.x - body.x, target_ledge.y - body.y};
                Vec2 launch_dir = to_ledge.normalized();
                if (launch_dir == Vec2::zero()) {
                    launch_dir = Vec2{Fixed32::zero(), Fixed32::one()};
                }
                if (orb == nullptr || self.state_frame < 10u) {
                    // Brief 6f pull away from target ledge so the loop sets up behind Esper
                    scale_vector_to_stick(-launch_dir.x, -launch_dir.y, out.stick_x, out.stick_y);
                } else {
                    const Vec2 to_body{body.x - orb->pos.x, body.y - orb->pos.y};
                    const Fixed32 to_body_len = to_body.length();
                    const Fixed32 aim_dot = (to_body.x * launch_dir.x) + (to_body.y * launch_dir.y);
                    if (aim_dot >= (to_body_len * Fixed32::from_ratio(75, 100))) {
                        scale_vector_to_stick(to_body.x, to_body.y, out.stick_x, out.stick_y);
                    } else {
                        const Vec2 behind{
                            body.x - launch_dir.x * Fixed32::from_ratio(240, 100),
                            body.y - launch_dir.y * Fixed32::from_ratio(240, 100),
                        };
                        scale_vector_to_stick(behind.x - orb->pos.x, behind.y - orb->pos.y,
                                              out.stick_x, out.stick_y);
                    }
                }
            }
            return out;
        }
        if (up_m.special_behavior == SpecialBehavior::BalloonLift) {
            const bool safe_above =
                is_over_safe_solid(stage, self.pos, Fixed32::from_ratio(30, 100)) &&
                self.pos.y > target_ledge.y + Fixed32::from_ratio(180, 100);
            if (self.special_phase == 1u) {
                if (safe_above) {
                    out.stick_x = sign_stick(stage_mid_x - self.pos.x);
                } else {
                    out.stick_x = sign_stick(target_ledge.x - self.pos.x);
                    out.stick_y = 127;
                    out.buttons |= InputButton::Jump;
                }
            } else {
                out.stick_x = sign_stick(target_ledge.x - self.pos.x);
                out.stick_y = 127;
            }
            return out;
        }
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

    // Active DroneRocket hold-ride & safe ledge bail (Civic SideSpecial)
    if (self.action_state == ActionState::Attack &&
        self.active_move_id == static_cast<uint16_t>(MoveId::SideSpecial) &&
        effective_move_def(self, MoveId::SideSpecial, rules).special_behavior ==
            SpecialBehavior::DroneRocket) {
        const bool over_safe_now = is_over_safe_solid(stage, self.pos, Fixed32::from_ratio(30, 100));
        const Vec2 rec_target = nearest_recovery_target(stage, self.pos);
        const Fixed32 dx_to_ledge = rec_target.x - self.pos.x;
        const int8_t inward_x = sign_stick(dx_to_ledge);
        if (self.special_phase == 1u) {
            const ProjectileState* rocket = find_owned_proj(state, self_slot, kProjMoveIdDroneRocket);
            const bool flying_away =
                (rocket != nullptr) && (inward_x != 0) &&
                ((rocket->facing > 0 && inward_x < 0) || (rocket->facing < 0 && inward_x > 0));
            const bool close_to_ledge = abs(dx_to_ledge) <= Fixed32::from_ratio(220, 100);
            const bool expiring_soon = (rocket != nullptr && rocket->lifetime_frames <= 14u);
            out.stick_x = inward_x;
            if (over_safe_now || close_to_ledge || flying_away || expiring_soon) {
                if (!self.prev_input.has_button(InputButton::Jump)) {
                    out.buttons |= InputButton::Jump;
                }
            } else {
                out.buttons |= InputButton::Special;
            }
        } else if (self.special_phase == 0u && !over_safe_now) {
            // Keep Special held across startup frame 12 to mount DroneRocket for offstage recovery.
            out.stick_x = inward_x;
            out.buttons |= InputButton::Special;
        }
        return out;
    }

    // Holdable PsiFlash orb steering & detonation right over target
    if (self.action_state == ActionState::Attack &&
        self.active_move_id == static_cast<uint16_t>(MoveId::NeutralSpecial) &&
        self.special_phase == 0u &&
        effective_neutral_special_move(self, rules).special_behavior == SpecialBehavior::PsiFlash) {
        const ProjectileState* orb = nullptr;
        for (std::size_t p = 0u; p < kMaxProjectiles; ++p) {
            const ProjectileState& pr = state.projectiles[p];
            if (pr.active != 0u && pr.move_id == kProjMoveIdPsiFlash &&
                pr.owner == static_cast<int8_t>(self_slot) && !proj_is_reflected(pr)) {
                orb = &pr;
                break;
            }
        }
        Fixed32 best_d = Fixed32::from_int(100);
        Vec2 aim_pos = self.pos;
        bool found_t = false;
        for (std::size_t i = 0u; i < kMaxPlayers; ++i) {
            if (i == self_slot || !fighter_is_vulnerable_target(delayed.fighters[i])) {
                continue;
            }
            const Fixed32 d = abs(delayed.fighters[i].pos.x - self.pos.x);
            if (d < best_d) {
                best_d = d;
                aim_pos = delayed.fighters[i].pos;
                found_t = true;
            }
        }
        const Fixed32 ref_x = (orb != nullptr) ? orb->pos.x : self.pos.x;
        if (found_t) {
            out.stick_x = sign_stick(aim_pos.x - ref_x);
        }
        const bool close_det = found_t && self.state_frame >= 14u &&
                               abs(ref_x - aim_pos.x) <= Fixed32::from_ratio(165, 100);
        if (!close_det && self.state_frame < 48u) {
            out.buttons |= InputButton::Special;
        }
        return out;
    }

    // Holdable PsiMagnet sustain while enemy energy projectile approaches
    if (self.action_state == ActionState::Attack &&
        self.active_move_id == static_cast<uint16_t>(MoveId::DownSpecial) &&
        self.special_phase == 0u &&
        effective_move_def(self, MoveId::DownSpecial, rules).special_behavior == SpecialBehavior::PsiMagnet) {
        bool proj_near = false;
        for (std::size_t pi = 0u; pi < kMaxProjectiles; ++pi) {
            const PerceivedProjectile& pr = delayed.projectiles[pi];
            if (pr.active == 0u || pr.owner == static_cast<int8_t>(self_slot)) {
                continue;
            }
            ProjectileState tmp{};
            tmp.active = pr.active;
            tmp.move_id = pr.move_id;
            tmp.flags = pr.flags;
            if (is_absorbable_energy_projectile(tmp) &&
                abs(pr.pos.x - self.pos.x) <= Fixed32::from_ratio(350, 100)) {
                proj_near = true;
                break;
            }
        }
        if (proj_near && self.state_frame < 30u) {
            out.buttons |= InputButton::Special;
        }
        return out;
    }

    // Holdable HydroStream charge/release (Fluxo Hydro & Zephyr copy)
    if (self.action_state == ActionState::Attack &&
        self.active_move_id == static_cast<uint16_t>(MoveId::NeutralSpecial) &&
        self.special_phase == 0u &&
        effective_neutral_special_move(self, rules).special_behavior == SpecialBehavior::HydroStream) {
        Fixed32 nearest_adx = Fixed32::from_int(100);
        for (std::size_t i = 0u; i < kMaxPlayers; ++i) {
            if (i == self_slot || !fighter_is_vulnerable_target(delayed.fighters[i])) {
                continue;
            }
            const Fixed32 d = abs(delayed.fighters[i].pos.x - self.pos.x);
            if (d < nearest_adx) {
                nearest_adx = d;
            }
        }
        if (nearest_adx >= Fixed32::from_ratio(500, 100) &&
            self.special_charge < 25u &&
            self.state_frame < 26u) {
            out.buttons |= InputButton::Special;
        }
        return out;
    }

    // Holdable PyroFlame sustained stream while target is in front close/mid range (Fluxo Pyro & Zephyr copy)
    if (self.action_state == ActionState::Attack &&
        self.active_move_id == static_cast<uint16_t>(MoveId::NeutralSpecial) &&
        self.special_phase <= 1u &&
        effective_neutral_special_move(self, rules).special_behavior == SpecialBehavior::PyroFlame) {
        bool target_in_flame = false;
        for (std::size_t i = 0u; i < kMaxPlayers; ++i) {
            if (i == self_slot || !fighter_is_vulnerable_target(delayed.fighters[i])) {
                continue;
            }
            const Fixed32 dx_fwd =
                (delayed.fighters[i].pos.x - self.pos.x) * Fixed32::from_int(self.facing);
            const Fixed32 ady_t = abs(delayed.fighters[i].pos.y - self.pos.y);
            if (dx_fwd >= Fixed32::from_ratio(-30, 100) &&
                dx_fwd <= Fixed32::from_ratio(520, 100) &&
                ady_t <= Fixed32::from_ratio(240, 100)) {
                target_in_flame = true;
                break;
            }
        }
        if (target_in_flame && self.state_frame < 26u) {
            out.buttons |= InputButton::Special;
        }
        return out;
    }

    const bool over_safe = is_over_safe_solid(stage, self.pos, Fixed32::from_ratio(30, 100));

    // Holdable InhaleCopy vortex sustain while a vulnerable target is inside the suction cone!
    if (self.action_state == ActionState::Attack &&
        self.active_move_id == static_cast<uint16_t>(MoveId::NeutralSpecial) &&
        (self.special_flags & kSpecialFlagUsingCopy) == 0u &&
        self.special_phase == 0u &&
        effective_move_def(self, MoveId::NeutralSpecial, rules).special_behavior ==
            SpecialBehavior::InhaleCopy) {
        bool target_in_cone = false;
        for (std::size_t i = 0u; i < kMaxPlayers; ++i) {
            if (i == self_slot || !fighter_is_vulnerable_target(delayed.fighters[i])) {
                continue;
            }
            const Fixed32 dx_fwd =
                (delayed.fighters[i].pos.x - self.pos.x) * Fixed32::from_int(self.facing);
            const Fixed32 dy_t = delayed.fighters[i].pos.y - self.pos.y;
            if (dx_fwd >= Fixed32::from_ratio(-20, 100) &&
                dx_fwd <= Fixed32::from_ratio(360, 100) &&
                dy_t >= Fixed32::from_ratio(-120, 100) &&
                dy_t <= Fixed32::from_ratio(220, 100)) {
                target_in_cone = true;
                break;
            }
        }
        if (target_in_cone && inhale_hold_frames_ < 26u) {
            ++inhale_hold_frames_;
            out.buttons |= InputButton::Special;
        }
        return out;
    }
    inhale_hold_frames_ = 0u;

    // MonolithDrop (Zephyr DownSpecial) safe cancel: never sit frozen on ground or plummet offstage!
    if (self.action_state == ActionState::Attack &&
        self.active_move_id == static_cast<uint16_t>(MoveId::DownSpecial) &&
        effective_move_def(self, MoveId::DownSpecial, rules).special_behavior ==
            SpecialBehavior::MonolithDrop) {
        const bool need_cancel =
            (self.special_phase == 2u && self.state_frame >= 14u) ||
            (self.special_phase == 1u && self.state_frame >= 16u && !over_safe) ||
            (self.special_phase == 1u && self.state_frame >= 22u);
        if (need_cancel && !self.prev_input.has_button(InputButton::Special)) {
            out.buttons |= InputButton::Special;
        }
        return out;
    }

    // SpecialCharge (Titan ChargePunch) safe release/cancel when threat closes or fully banked
    if (self.action_state == ActionState::SpecialCharge) {
        Fixed32 nearest_dist = Fixed32::from_int(100);
        int8_t toward_x = self.facing >= 0 ? static_cast<int8_t>(127) : static_cast<int8_t>(-127);
        for (std::size_t i = 0u; i < kMaxPlayers; ++i) {
            if (i == self_slot || !fighter_is_vulnerable_target(delayed.fighters[i])) {
                continue;
            }
            const Fixed32 d = abs(delayed.fighters[i].pos.x - self.pos.x) +
                              abs(delayed.fighters[i].pos.y - self.pos.y);
            if (d < nearest_dist) {
                nearest_dist = d;
                toward_x = sign_stick(delayed.fighters[i].pos.x - self.pos.x);
            }
        }
        if (nearest_dist <= Fixed32::from_ratio(280, 100) &&
            self.state_frame >= 6u &&
            self.special_charge >= 30u &&
            !self.prev_input.has_button(InputButton::Special)) {
            out.stick_x = toward_x;
            out.buttons |= InputButton::Special;
            return out;
        }
        if ((nearest_dist <= Fixed32::from_ratio(450, 100) || self.special_charge >= 94u) &&
            self.state_frame >= 4u &&
            !self.prev_input.has_button(InputButton::Shield)) {
            out.buttons |= InputButton::Shield;
            out.stick_x = (nearest_dist <= Fixed32::from_ratio(350, 100))
                              ? static_cast<int8_t>(-toward_x)
                              : static_cast<int8_t>(0);
            return out;
        }
        return out;
    }

    if (self.action_state == ActionState::LedgeHang) {
        shield_hold_frames_ = 0u;
        jump_hold_frames_ = 0u;
        tier_exit_dir_ = 0;
        tier_exit_mode_ = 0u;
        if (self.state_frame < 8u) {
            ledge_wait_frames_ = 0u;
            return out;
        }
        if (ledge_wait_frames_ == 0u) {
            ledge_wait_frames_ = static_cast<uint8_t>(6u + (rng_.next_u32() % 11u));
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

    const bool in_interior_gap_arc =
        (self.pos.x >= stage.floor_x_min + Fixed32::from_int(1)) &&
        (self.pos.x <= stage.floor_x_max - Fixed32::from_int(1)) &&
        (self.pos.y >= stage.floor_y - Fixed32::from_ratio(50, 100)) &&
        (self.jumps_remaining > 0u || self.vel.y > -Fixed32::from_ratio(10, 100));

    if (self.grounded == 0u && !over_safe && !in_interior_gap_arc) {
        shield_hold_frames_ = 0u;
        pending_dodge_kind_ = 0u;
        pending_dodge_dir_ = 0;
        jump_hold_frames_ = 0u;
        tier_exit_dir_ = 0;
        tier_exit_mode_ = 0u;
        const Vec2 rec_target = nearest_recovery_target(stage, self.pos);

        // Overhang / ceiling clearance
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

        // Horizontal SideSpecial recovery option when far and high
        const MoveDef& side_m = effective_move_def(self, MoveId::SideSpecial, rules);
        const MoveDef& up_m = effective_move_def(self, MoveId::UpSpecial, rules);
        const Fixed32 dist_past_edge =
            (self.pos.x > stage.floor_x_max)
                ? (self.pos.x - stage.floor_x_max)
                : ((self.pos.x < stage.floor_x_min) ? (stage.floor_x_min - self.pos.x)
                                                    : Fixed32::zero());
        if (side_m.special_behavior == SpecialBehavior::HydroSlide &&
            dist_past_edge > Fixed32::from_ratio(300, 100) &&
            self.pos.y > stage.blast_y_min + Fixed32::from_int(3) &&
            dy_to_ledge <= Fixed32::from_ratio(500, 100) &&
            self.helpless == 0u &&
            prof.recovery_skill_pct >= 65u &&
            !self.prev_input.has_button(InputButton::Special)) {
            out.stick_x = inward_x;
            out.stick_y = 0;
            out.buttons |= InputButton::Special;
            return out;
        }
        if (side_m.special_behavior == SpecialBehavior::FlareBlitz &&
            dist_past_edge > Fixed32::from_ratio(450, 100) &&
            self.pos.y > stage.blast_y_min + Fixed32::from_int(3) &&
            dy_to_ledge <= Fixed32::from_ratio(300, 100) &&
            self.helpless == 0u &&
            prof.recovery_skill_pct >= 65u &&
            !self.prev_input.has_button(InputButton::Special)) {
            out.stick_x = inward_x;
            out.stick_y = 0;
            out.buttons |= InputButton::Special;
            return out;
        }
        if (side_m.special_behavior == SpecialBehavior::DroneRocket &&
            dist_past_edge > Fixed32::from_ratio(450, 100) &&
            self.pos.y > stage.blast_y_min + Fixed32::from_int(3) &&
            self.helpless == 0u &&
            find_owned_proj(state, self_slot, kProjMoveIdDroneRocket) == nullptr &&
            prof.recovery_skill_pct >= 65u &&
            !self.prev_input.has_button(InputButton::Special)) {
            out.stick_x = inward_x;
            out.stick_y = 0;
            out.buttons |= InputButton::Special;
            return out;
        }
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

        // Bio VineTether ledge grapple when within ~4.2u with clear LOS
        if (up_m.special_behavior == SpecialBehavior::VineTether &&
            self.helpless == 0u &&
            self.ledge_cooldown == 0u &&
            prof.recovery_skill_pct >= 60u &&
            !self.prev_input.has_button(InputButton::Special)) {
            const Fixed32 tether_dist = Vec2{dx_to_ledge, dy_to_ledge}.length();
            if (tether_dist <= Fixed32::from_ratio(420, 100) &&
                dy_to_ledge >= -Fixed32::from_ratio(45, 100) &&
                (self.jumps_remaining == 0u || dy_to_ledge <= Fixed32::from_ratio(300, 100)) &&
                has_tether_los(stage, self.pos, rec_target)) {
                out.stick_x = (dx_to_ledge.raw != 0)
                                  ? (dx_to_ledge.raw > 0 ? static_cast<int8_t>(45) : static_cast<int8_t>(-45))
                                  : (stage_mid_x >= self.pos.x ? static_cast<int8_t>(45) : static_cast<int8_t>(-45));
                out.stick_y = 127;
                out.buttons |= InputButton::Special;
                return out;
            }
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

        // Up-Special once jumps spent or critically close to bottom blast zone (let Pyro spend its 3rd jump first)
        const bool up_sp_deep_override =
            (up_m.special_behavior == SpecialBehavior::PyroAscent)
                ? (self.pos.y <= stage.blast_y_min + Fixed32::from_int(6))
                : (dy_to_ledge > Fixed32::from_ratio(360, 100));
        const bool need_up_special =
            self.helpless == 0u &&
            !self.prev_input.has_button(InputButton::Special) &&
            ((self.jumps_remaining == 0u &&
              (dy_to_ledge > -Fixed32::from_ratio(40, 100) || self.vel.y < -Fixed32::from_ratio(18, 100))) ||
             up_sp_deep_override);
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
                    jump_hold_frames_ = 5u;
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
                    const MoveDef& down_m = effective_move_def(self, MoveId::DownSpecial, rules);
                    if (down_m.special_behavior == SpecialBehavior::Reflector &&
                        !self.prev_input.has_button(InputButton::Special) &&
                        roll_pct(static_cast<uint8_t>(std::min<int>(100, static_cast<int>(prof.special_pct) + 20)))) {
                        out.stick_y = -127;
                        out.buttons |= InputButton::Special;
                        return out;
                    }
                    if (down_m.special_behavior == SpecialBehavior::PsiMagnet &&
                        !self.prev_input.has_button(InputButton::Special)) {
                        ProjectileState tmp{};
                        tmp.active = pr.active;
                        tmp.move_id = pr.move_id;
                        tmp.flags = pr.flags;
                        if (is_absorbable_energy_projectile(tmp) &&
                            roll_pct(static_cast<uint8_t>(std::min<int>(100, static_cast<int>(prof.special_pct) + 25)))) {
                            out.stick_y = -127;
                            out.buttons |= InputButton::Special;
                            return out;
                        }
                    }
                    const MoveDef& neut_m = effective_neutral_special_move(self, rules);
                    if (neut_m.special_behavior == SpecialBehavior::PocketVault &&
                        self.weapon_holstered == 0u &&
                        self.action_state != ActionState::Attack &&
                        is_civic_pocketable_proj_ai(pr, static_cast<int8_t>(self_slot))) {
                        const uint8_t pocket_pct = static_cast<uint8_t>(std::min<int>(
                            100, (level >= 5u) ? (static_cast<int>(prof.special_pct) + 25)
                                               : static_cast<int>(prof.special_pct)));
                        if (roll_pct(pocket_pct)) {
                            const bool in_front =
                                ((pr.pos.x - self.pos.x) * Fixed32::from_int(self.facing)).raw >= 0;
                            if (!in_front) {
                                if (self.grounded != 0u) {
                                    // Turn toward projectile first; next tick triggers NeutralSpecial cleanly.
                                    dodge_cooldown_ = 0u;
                                    out.stick_x = sign_stick(pr.pos.x - self.pos.x);
                                    return out;
                                }
                            } else if (!self.prev_input.has_button(InputButton::Special)) {
                                out.stick_x = 0;
                                out.stick_y = 0;
                                out.buttons |= InputButton::Special;
                                return out;
                            }
                        }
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
                        jump_hold_frames_ = 5u;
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
    if (pending_dodge_kind_ != 0u) {
        const uint8_t dkind = pending_dodge_kind_;
        const int8_t ddir = pending_dodge_dir_;
        pending_dodge_kind_ = 0u;
        pending_dodge_dir_ = 0;
        if (self.action_state == ActionState::Shield) {
            out.buttons |= InputButton::Shield;
            if (dkind == 1u) {
                out.stick_x = (ddir != 0) ? ddir : static_cast<int8_t>(127);
            } else {
                out.stick_y = -127;
            }
            return out;
        }
    }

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
                    const MoveDef& down_m = effective_move_def(self, MoveId::DownSpecial, rules);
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
                            const int8_t roll_dir =
                                (dx.raw >= 0) ? static_cast<int8_t>(127) : static_cast<int8_t>(-127);
                            out.buttons |= InputButton::Shield;
                            if (self.action_state == ActionState::Shield) {
                                out.stick_x = roll_dir;
                            } else {
                                // Frame T enters Shield with neutral stick; frame T+1 flicks to trigger Roll.
                                pending_dodge_kind_ = 1u;
                                pending_dodge_dir_ = roll_dir;
                            }
                            return out;
                        }
                        out.buttons |= InputButton::Shield;
                        if (self.action_state == ActionState::Shield) {
                            out.stick_y = -127;
                        } else {
                            // Frame T enters Shield with neutral stick; frame T+1 flicks down for SpotDodge.
                            pending_dodge_kind_ = 2u;
                            pending_dodge_dir_ = 0;
                        }
                        return out;
                    }
                    if (self.grounded != 0u && !self.prev_input.has_button(InputButton::Jump)) {
                        out.stick_x = (dx.raw >= 0) ? static_cast<int8_t>(127) : static_cast<int8_t>(-127);
                        out.buttons |= InputButton::Jump;
                        jump_hold_frames_ = 5u;
                        return out;
                    }
                }
                break;
            }
        }
    }

    // Sustain full-hop button hold across Jumpsquat so jumps actually reach full height
    if (jump_hold_frames_ > 0u) {
        --jump_hold_frames_;
        if (self.action_state == ActionState::Jumpsquat || self.grounded != 0u) {
            out.buttons |= InputButton::Jump;
        }
    }

    // Shared terrain/cliff/platform/multi-tier navigation helper (pure fixed-point)
    auto navigate_toward = [&](Vec2 goal, bool allow_gap_jump) {
        Vec2 nav_goal = goal;
        bool nav_allow_gap = allow_gap_jump;

        // 0. General multi-tier solid ceiling / deck separator routing (Obsidian Citadel, Starship Cruiser, etc.)
        SolidDeckSpan sep_span{};
        bool climbing_up = false;
        if (find_tier_separator(stage, self.pos, goal, sep_span, climbing_up)) {
            const Fixed32 left_probe_x = sep_span.x_min - Fixed32::from_ratio(135, 100);
            const Fixed32 right_probe_x = sep_span.x_max + Fixed32::from_ratio(135, 100);

            PlatformDef left_plat{};
            PlatformDef right_plat{};
            const bool left_has_plat = find_exit_stepping_platform(
                stage, sep_span.x_min, -1, self.pos.y, sep_span.top_y_max, left_plat);
            const bool right_has_plat = find_exit_stepping_platform(
                stage, sep_span.x_max, 1, self.pos.y, sep_span.top_y_max, right_plat);
            const bool left_has_lower = has_safe_solid_below_tier(stage, left_probe_x, sep_span.bottom_y);
            const bool right_has_lower = has_safe_solid_below_tier(stage, right_probe_x, sep_span.bottom_y);

            const bool left_ok = climbing_up ? (left_has_lower || left_has_plat) : left_has_lower;
            const bool right_ok = climbing_up ? (right_has_lower || right_has_plat) : right_has_lower;

            const uint8_t cur_mode = climbing_up ? 1u : 2u;
            int8_t exit_dir = (tier_exit_mode_ == cur_mode) ? tier_exit_dir_ : static_cast<int8_t>(0);
            // Invalidate latch if bot is already standing clear outside the opposite rim
            if (exit_dir == -1 && self.pos.x >= sep_span.x_max - Fixed32::from_ratio(50, 100)) {
                exit_dir = 0;
            } else if (exit_dir == 1 && self.pos.x <= sep_span.x_min + Fixed32::from_ratio(50, 100)) {
                exit_dir = 0;
            }
            if (exit_dir == -1 && !left_ok) {
                exit_dir = 0;
            } else if (exit_dir == 1 && !right_ok) {
                exit_dir = 0;
            }
            if (exit_dir == 0) {
                if (left_ok && !right_ok) {
                    exit_dir = -1;
                } else if (right_ok && !left_ok) {
                    exit_dir = 1;
                } else if (left_ok && right_ok) {
                    auto score_exit = [&](Fixed32 ex, int8_t ed) -> int64_t {
                        int64_t sc_val =
                            static_cast<int64_t>(abs(self.pos.x - ex).raw) +
                            (static_cast<int64_t>(abs(goal.x - ex).raw) / 4);
                        // Prefer interior exits that have wider safe floor beyond them (e.g., Starship dorsal fin vs aft edge)
                        const Fixed32 deep_x = ex + Fixed32::from_int(ed) * Fixed32::from_ratio(300, 100);
                        if (has_safe_solid_below_tier(stage, deep_x, sep_span.bottom_y)) {
                            sc_val -= static_cast<int64_t>(Fixed32::from_int(3).raw);
                        }
                        return sc_val;
                    };
                    const int64_t sl = score_exit(sep_span.x_min, -1);
                    const int64_t sr = score_exit(sep_span.x_max, 1);
                    exit_dir = (sl <= sr) ? static_cast<int8_t>(-1) : static_cast<int8_t>(1);
                } else {
                    const Fixed32 dl = abs(self.pos.x - sep_span.x_min);
                    const Fixed32 dr = abs(sep_span.x_max - self.pos.x);
                    exit_dir = (dl <= dr) ? static_cast<int8_t>(-1) : static_cast<int8_t>(1);
                }
                tier_exit_dir_ = exit_dir;
                tier_exit_mode_ = cur_mode;
            }

            const Fixed32 exit_x = (exit_dir > 0) ? sep_span.x_max : sep_span.x_min;
            if (climbing_up) {
                const bool under_ceiling =
                    (self.pos.y < sep_span.bottom_y + Fixed32::from_ratio(15, 100)) &&
                    ((exit_dir > 0) ? (self.pos.x < exit_x + Fixed32::from_ratio(85, 100))
                                    : (self.pos.x > exit_x - Fixed32::from_ratio(85, 100)));
                if (under_ceiling) {
                    // Run straight out from underneath the solid ceiling without bonking overhead
                    out.stick_x = (exit_dir > 0) ? static_cast<int8_t>(127) : static_cast<int8_t>(-127);
                    return;
                }

                // Clear of the ceiling overhang: use any adjacent stepping platform first, then clear the upper rim
                PlatformDef step_plat{};
                if (find_exit_stepping_platform(stage, exit_x, exit_dir, self.pos.y, sep_span.top_y_max, step_plat)) {
                    const Fixed32 inner_x = (exit_dir > 0)
                                                ? max(step_plat.x_min + Fixed32::from_ratio(65, 100),
                                                      exit_x + Fixed32::from_ratio(115, 100))
                                                : min(step_plat.x_max - Fixed32::from_ratio(65, 100),
                                                      exit_x - Fixed32::from_ratio(115, 100));
                    const Fixed32 dx_step = inner_x - self.pos.x;
                    if (abs(dx_step) > Fixed32::from_ratio(140, 100)) {
                        // Delegate long horizontal approach to normal cliff/gap/hazard navigation below
                        nav_goal = Vec2{inner_x, self.pos.y};
                        nav_allow_gap = true;
                    } else {
                        if (abs(dx_step) > Fixed32::from_ratio(35, 100)) {
                            out.stick_x = sign_stick(dx_step);
                        }
                        if (self.grounded != 0u && !self.prev_input.has_button(InputButton::Jump)) {
                            out.buttons |= InputButton::Jump;
                            jump_hold_frames_ = 7u;
                        } else if (self.grounded == 0u &&
                                   self.jumps_remaining > 0u &&
                                   air_jump_cooldown_ == 0u &&
                                   self.vel.y <= Fixed32::from_ratio(8, 100) &&
                                   self.pos.y < step_plat.y + Fixed32::from_ratio(30, 100) &&
                                   !self.prev_input.has_button(InputButton::Jump)) {
                            out.buttons |= InputButton::Jump;
                            air_jump_cooldown_ = (ch.max_jumps > 2u) ? 9u : 7u;
                        }
                        return;
                    }
                } else {
                    // Ready to hop directly up onto the upper deck (from stepping platform or open ramp)
                    const Fixed32 launch_x = exit_x + Fixed32::from_int(exit_dir) * Fixed32::from_ratio(135, 100);
                    const Fixed32 dx_launch = launch_x - self.pos.x;
                    if (self.grounded != 0u && abs(dx_launch) > Fixed32::from_ratio(110, 100)) {
                        // Delegate long horizontal approach (e.g. bow hull / wing spoiler -> dorsal fin -> bridge)
                        // to Steps 1-2 below so cliffs, gaps, and hazards are negotiated cleanly.
                        nav_goal = Vec2{launch_x, self.pos.y};
                        nav_allow_gap = true;
                    } else if (self.grounded == 0u && abs(dx_launch) > Fixed32::from_ratio(160, 100)) {
                        nav_goal = Vec2{launch_x, self.pos.y};
                        nav_allow_gap = true;
                    } else if (self.grounded != 0u) {
                        out.stick_x = (abs(dx_launch) > Fixed32::from_ratio(30, 100))
                                          ? static_cast<int8_t>(dx_launch.raw > 0 ? 60 : -60)
                                          : static_cast<int8_t>(0);
                        if (!self.prev_input.has_button(InputButton::Jump)) {
                            out.buttons |= InputButton::Jump;
                            jump_hold_frames_ = 7u;
                        }
                        return;
                    } else {
                        // Airborne clearing the upper deck lip
                        if (self.pos.y >= sep_span.top_y_max - Fixed32::from_ratio(25, 100)) {
                            out.stick_x = (exit_dir > 0) ? static_cast<int8_t>(-127) : static_cast<int8_t>(127);
                        } else {
                            const Fixed32 clear_x = exit_x + Fixed32::from_int(exit_dir) * Fixed32::from_ratio(115, 100);
                            const Fixed32 dx_clear = clear_x - self.pos.x;
                            out.stick_x = (abs(dx_clear) > Fixed32::from_ratio(30, 100))
                                              ? sign_stick(dx_clear)
                                              : static_cast<int8_t>(0);
                            if (self.jumps_remaining > 0u &&
                                air_jump_cooldown_ == 0u &&
                                self.vel.y <= Fixed32::from_ratio(12, 100) &&
                                !self.prev_input.has_button(InputButton::Jump)) {
                                out.buttons |= InputButton::Jump;
                                air_jump_cooldown_ = (ch.max_jumps > 2u) ? 9u : 7u;
                            }
                        }
                        return;
                    }
                }
            } else {
                // Dropping DOWN cleanly off the upper rim onto a verified lower solid deck
                const Fixed32 drop_x = exit_x + Fixed32::from_int(exit_dir) * Fixed32::from_ratio(145, 100);
                const Fixed32 dx_drop = drop_x - self.pos.x;
                if (self.grounded != 0u && is_standing_on_pass_through_platform(stage, self.pos) &&
                    drop_through_cooldown_ == 0u) {
                    out.stick_x = 0;
                    out.stick_y = -127;
                    drop_through_cooldown_ = 16u;
                    return;
                }
                if (abs(dx_drop) > Fixed32::from_ratio(25, 100)) {
                    out.stick_x = sign_stick(dx_drop);
                }
                const bool past_rim =
                    (exit_dir > 0) ? (self.pos.x >= exit_x - Fixed32::from_ratio(10, 100))
                                   : (self.pos.x <= exit_x + Fixed32::from_ratio(10, 100));
                if (self.grounded == 0u && past_rim) {
                    // Suppress upper rim ledge-grab and fall cleanly below the deck underside
                    out.stick_y = -127;
                }
                return;
            }
        } else {
            tier_exit_dir_ = 0;
            tier_exit_mode_ = 0u;
        }

        const Fixed32 dx = nav_goal.x - self.pos.x;
        const Fixed32 dy = nav_goal.y - self.pos.y;
        const int8_t dir = (dx.raw > Fixed32::from_ratio(22, 100).raw)
                               ? static_cast<int8_t>(1)
                               : ((dx.raw < -Fixed32::from_ratio(22, 100).raw) ? static_cast<int8_t>(-1)
                                                                               : static_cast<int8_t>(0));

        // 1. Cliff / dorsal-fin step-up climb!
        Fixed32 cliff_top_y{};
        Fixed32 cliff_x{};
        if (dir != 0 && detect_cliff_wall_ahead(stage, self.pos, dir, cliff_top_y, cliff_x)) {
            cliff_jump_frames_ = 18u;
            const Fixed32 dist_to_wall = abs(self.pos.x - cliff_x);
            if (self.grounded != 0u) {
                // If pressed flush against a steep vertical wall, step slightly back while jumping so we clear the lip
                if (dist_to_wall < Fixed32::from_ratio(75, 100) && cliff_top_y > self.pos.y + Fixed32::from_int(2)) {
                    out.stick_x = static_cast<int8_t>(dir > 0 ? -90 : 90);
                } else {
                    out.stick_x = static_cast<int8_t>(dir > 0 ? 127 : -127);
                }
                if (!self.prev_input.has_button(InputButton::Jump)) {
                    out.buttons |= InputButton::Jump;
                    jump_hold_frames_ = 7u;
                }
                return;
            }
            // Airborne climbing the cliff: rise high enough to clear cliff_top_y before drifting inward
            if (self.pos.y < cliff_top_y - Fixed32::from_ratio(15, 100) &&
                dist_to_wall < Fixed32::from_ratio(85, 100)) {
                out.stick_x = static_cast<int8_t>(dir > 0 ? -40 : 40);
            } else {
                out.stick_x = static_cast<int8_t>(dir > 0 ? 127 : -127);
            }
            if (self.jumps_remaining > 0u &&
                air_jump_cooldown_ == 0u &&
                self.vel.y <= Fixed32::from_ratio(14, 100) &&
                self.pos.y < cliff_top_y + Fixed32::from_ratio(25, 100) &&
                !self.prev_input.has_button(InputButton::Jump)) {
                out.buttons |= InputButton::Jump;
                air_jump_cooldown_ = 8u;
            }
            return;
        }

        // Continue mid-air climb momentum right after launching up a cliff
        if (cliff_jump_frames_ > 0u && self.grounded == 0u && dir != 0) {
            out.stick_x = static_cast<int8_t>(dir > 0 ? 127 : -127);
            if (self.jumps_remaining > 0u &&
                air_jump_cooldown_ == 0u &&
                self.vel.y <= Fixed32::from_ratio(10, 100) &&
                dy > Fixed32::from_ratio(40, 100) &&
                !self.prev_input.has_button(InputButton::Jump)) {
                out.buttons |= InputButton::Jump;
                air_jump_cooldown_ = 8u;
            }
            return;
        }

        // 2. Grounded horizontal safety & lava-trench/gap jump
        if (dir != 0) {
            const Fixed32 probe_x = self.pos.x + Fixed32::from_int(dir) * Fixed32::from_ratio(125, 100);
            const bool safe_ahead = has_safe_surface_at_x(stage, probe_x, self.pos.y);
            const bool hazard_ahead = point_in_active_or_warning_hazard(
                stage, delayed.hazards_enabled, delayed.stage_timer, Vec2{probe_x, self.pos.y});

            if (self.grounded != 0u && (!safe_ahead || hazard_ahead)) {
                // Check if goal lies across an interior gap (e.g. Caldera lava pit) -> jump across!
                const bool goal_inside_stage =
                    (nav_goal.x >= stage.floor_x_min + Fixed32::from_int(1)) &&
                    (nav_goal.x <= stage.floor_x_max - Fixed32::from_int(1));
                if (nav_allow_gap && goal_inside_stage && abs(dx) > Fixed32::from_ratio(150, 100)) {
                    out.stick_x = static_cast<int8_t>(dir > 0 ? 127 : -127);
                    if (!self.prev_input.has_button(InputButton::Jump)) {
                        out.buttons |= InputButton::Jump;
                        jump_hold_frames_ = 6u;
                    }
                    return;
                }
                // Otherwise stop safely before walking off an outer edge!
                out.stick_x = 0;
                return;
            }
            out.stick_x = static_cast<int8_t>(dir > 0 ? 127 : -127);
        }

        // 3. Vertical platform ascent / pass-through drop
        if (self.grounded != 0u) {
            if (dy > Fixed32::from_ratio(220, 100) &&
                abs(dx) < Fixed32::from_ratio(550, 100) &&
                !self.prev_input.has_button(InputButton::Jump)) {
                out.buttons |= InputButton::Jump;
                jump_hold_frames_ = 6u;
            } else if (dy < -Fixed32::from_ratio(200, 100) &&
                       drop_through_cooldown_ == 0u &&
                       is_standing_on_pass_through_platform(stage, self.pos)) {
                out.stick_x = 0;
                out.stick_y = -127;
                drop_through_cooldown_ = 16u;
            }
        } else if (((!over_safe && self.pos.y < stage.floor_y + Fixed32::from_ratio(90, 100)) ||
                    dy > Fixed32::from_ratio(180, 100)) &&
                   self.jumps_remaining > 0u &&
                   air_jump_cooldown_ == 0u &&
                   self.vel.y <= Fixed32::zero() &&
                   !self.prev_input.has_button(InputButton::Jump)) {
            out.buttons |= InputButton::Jump;
            air_jump_cooldown_ = (ch.max_jumps > 2u) ? 11u : 7u;
        }
    };

    // =========================================================================
    // Target Selection with Hysteresis (2-6P Free-For-All Stable Targeting)
    // =========================================================================
    {
        bool keep_current = false;
        Fixed32 current_dist = Fixed32::from_int(200);
        if (target_slot_ >= 0 && static_cast<std::size_t>(target_slot_) < kMaxPlayers &&
            static_cast<std::size_t>(target_slot_) != self_slot &&
            fighter_is_vulnerable_target(delayed.fighters[static_cast<std::size_t>(target_slot_)])) {
            const PerceivedFighter& cur = delayed.fighters[static_cast<std::size_t>(target_slot_)];
            current_dist = abs(cur.pos.x - self.pos.x) + abs(cur.pos.y - self.pos.y);
            if (target_lock_frames_ > 0u) {
                keep_current = true;
            }
        }

        int8_t best_slot = -1;
        Fixed32 best_dist = Fixed32::from_int(200);
        for (std::size_t i = 0u; i < kMaxPlayers; ++i) {
            if (i == self_slot || !fighter_is_vulnerable_target(delayed.fighters[i])) {
                continue;
            }
            const PerceivedFighter& cand = delayed.fighters[i];
            const Fixed32 d = abs(cand.pos.x - self.pos.x) + abs(cand.pos.y - self.pos.y);
            if (best_slot < 0 || d < best_dist) {
                best_slot = static_cast<int8_t>(i);
                best_dist = d;
            }
        }

        const bool close_intruder =
            (best_slot >= 0 && best_slot != target_slot_ &&
             best_dist < Fixed32::from_ratio(280, 100) &&
             best_dist + Fixed32::from_ratio(180, 100) < current_dist);
        if (!keep_current || close_intruder) {
            if (best_slot != target_slot_) {
                tier_exit_dir_ = 0;
                tier_exit_mode_ = 0u;
            }
            target_slot_ = best_slot;
            target_lock_frames_ = static_cast<uint16_t>(95u + (rng_.next_u32() % 55u));
        }
    }

    const bool has_target =
        (target_slot_ >= 0 && static_cast<std::size_t>(target_slot_) < kMaxPlayers &&
         fighter_is_vulnerable_target(delayed.fighters[static_cast<std::size_t>(target_slot_)]));
    const PerceivedFighter target =
        has_target ? delayed.fighters[static_cast<std::size_t>(target_slot_)] : PerceivedFighter{};

    // =========================================================================
    // LAYER 4: Arena Items — Held Weapon Usage & Safe Ground Pickup Pursuit
    // =========================================================================
    bool holding_blade = false;
    if (self.held_item >= 0 && static_cast<std::size_t>(self.held_item) < kMaxItems) {
        const ItemState& held = state.items[static_cast<std::size_t>(self.held_item)];
        if (held.phase == ItemPhase::Held && held.owner == static_cast<int8_t>(self_slot)) {
            if (held.kind == ItemKind::PrismBlade) {
                holding_blade = true;
            } else if (has_target) {
                const Fixed32 dx = target.pos.x - self.pos.x;
                const Fixed32 dy = target.pos.y - self.pos.y;
                const Fixed32 adx = abs(dx);
                const Fixed32 ady = abs(dy);
                const int8_t toward = sign_stick(dx);

                if (held.kind == ItemKind::ArcBlaster) {
                    if (held.aux == 0u) {
                        // Empty blaster -> toss at opponent
                        if (adx <= Fixed32::from_int(9) && !self.prev_input.has_button(InputButton::Grab)) {
                            out.stick_x = toward;
                            out.stick_y = 28;
                            out.buttons |= InputButton::Grab;
                            return out;
                        }
                    } else if (adx >= Fixed32::from_ratio(180, 100) &&
                               adx <= Fixed32::from_ratio(1200, 100) &&
                               ady <= Fixed32::from_ratio(195, 100) &&
                               decision_cooldown_ == 0u &&
                               !self.prev_input.has_button(InputButton::Attack)) {
                        out.stick_x = toward;
                        out.buttons |= InputButton::Attack;
                        decision_cooldown_ = static_cast<uint8_t>(6u + prof.action_cooldown_frames / 2u);
                        return out;
                    }
                } else {
                    // Throwable items: VoidBomb, PulseMine, DataCrate, SingularityCore
                    if (adx >= Fixed32::from_ratio(160, 100) &&
                        adx <= Fixed32::from_ratio(920, 100) &&
                        ady <= Fixed32::from_ratio(300, 100) &&
                        decision_cooldown_ == 0u &&
                        !self.prev_input.has_button(InputButton::Grab)) {
                        out.stick_x = toward;
                        out.stick_y = (dy > Fixed32::from_ratio(120, 100)) ? static_cast<int8_t>(75)
                                                                           : static_cast<int8_t>(26);
                        out.buttons |= InputButton::Grab;
                        decision_cooldown_ = static_cast<uint8_t>(8u + prof.action_cooldown_frames);
                        return out;
                    }
                }
            }
        }
    } else if (prof.item_interest_pct > 0u) {
        // Empty-handed: scan delayed items for a safe, valuable pickup
        int best_item = -1;
        int64_t best_score = 0;
        const bool need_heal = (self.damage >= Fixed32::from_int(45));
        const Fixed32 max_seek = need_heal ? Fixed32::from_int(12) : Fixed32::from_ratio(920, 100);

        for (std::size_t it = 0u; it < kMaxItems; ++it) {
            const PerceivedItem& pi = delayed.items[it];
            if (pi.kind == ItemKind::None ||
                (pi.phase != ItemPhase::Grounded && pi.phase != ItemPhase::Falling)) {
                continue;
            }
            if (point_in_active_or_warning_hazard(stage, delayed.hazards_enabled, delayed.stage_timer, pi.pos)) {
                continue;
            }
            if (!has_safe_surface_at_x(stage, pi.pos.x, pi.pos.y)) {
                continue;
            }
            const Fixed32 d = abs(pi.pos.x - self.pos.x) + abs(pi.pos.y - self.pos.y);
            if (d > max_seek) {
                continue;
            }
            int64_t score = static_cast<int64_t>(d.raw);
            if (pi.kind == ItemKind::MendCore && need_heal) {
                score -= static_cast<int64_t>(Fixed32::from_int(5).raw);
            } else if (pi.kind == ItemKind::PrismBlade || pi.kind == ItemKind::ArcBlaster ||
                       pi.kind == ItemKind::OverclockShard) {
                score -= static_cast<int64_t>(Fixed32::from_int(2).raw);
            }
            if (best_item < 0 || score < best_score) {
                best_item = static_cast<int>(it);
                best_score = score;
            }
        }

        if (best_item >= 0) {
            const PerceivedItem& pi = delayed.items[static_cast<std::size_t>(best_item)];
            const Fixed32 idx = abs(pi.pos.x - self.pos.x);
            const Fixed32 idy = abs(pi.pos.y - self.pos.y);
            if (idx <= Fixed32::from_ratio(145, 100) &&
                idy <= Fixed32::from_ratio(160, 100) &&
                !self.prev_input.has_button(InputButton::Grab)) {
                out.stick_x = sign_stick(pi.pos.x - self.pos.x);
                out.buttons |= InputButton::Grab;
                return out;
            }
            // Pursue if within level-scaled pursuit distance (so Lv 1 rarely chases far items, Lv 7+ chases briskly)
            const Fixed32 lv_seek = Fixed32::from_ratio(
                320 + static_cast<int32_t>(prof.item_interest_pct) * 7, 100);
            if (idx <= lv_seek) {
                navigate_toward(pi.pos, true);
                return out;
            }
        }
    }

    // =========================================================================
    // LAYER 5: Neutral Spacing, Terrain Navigation & Data-Driven Combat
    // =========================================================================
    if (!has_target) {
        // Drift calmly toward stage center while waiting for respawns
        if (abs(self.pos.x - stage_mid_x) > Fixed32::from_int(2)) {
            navigate_toward(Vec2{stage_mid_x, stage.floor_y}, false);
        }
        return out;
    }

    const Fixed32 dx = target.pos.x - self.pos.x;
    const Fixed32 dy = target.pos.y - self.pos.y;
    const Fixed32 adx = abs(dx);
    const Fixed32 ady = abs(dy);
    const int8_t toward_x = (dx.raw >= 0) ? static_cast<int8_t>(127) : static_cast<int8_t>(-127);
    const int8_t toward_dir = (dx.raw >= 0) ? static_cast<int8_t>(1) : static_cast<int8_t>(-1);
    const bool facing_target = (self.facing == toward_dir);

    const MoveDef& neut_sp = effective_neutral_special_move(self, rules);
    const MoveDef& side_sp = effective_move_def(self, MoveId::SideSpecial, rules);
    const MoveDef& down_sp = effective_move_def(self, MoveId::DownSpecial, rules);
    const bool is_fluxo_bio =
        (self.character_id == CharacterId::Fluxo && fluxo_form(self) == kFluxoFormBio);
    const bool has_loaded_pocket =
        (neut_sp.special_behavior == SpecialBehavior::PocketVault && self.weapon_holstered != 0u);
    const bool has_projectile_sp =
        (neut_sp.spawns_projectile != 0u ||
         neut_sp.special_behavior == SpecialBehavior::SeismicWave ||
         has_loaded_pocket);

    // Helper to record move selection & enforce cooldown + variety
    auto commit_move = [&](uint8_t move_tag) {
        if (move_tag == last_chosen_move_) {
            if (repeat_count_ < 10u) {
                ++repeat_count_;
            }
        } else {
            last_chosen_move_ = move_tag;
            repeat_count_ = 1u;
        }
        const uint8_t jitter = static_cast<uint8_t>(rng_.next_u32() % 5u);
        decision_cooldown_ = static_cast<uint8_t>(prof.action_cooldown_frames + jitter);
    };

    // Cross-tier solid separator guard: route around solid ceilings/floors instead of throwing blind hits into stone
    {
        SolidDeckSpan combat_sep{};
        bool combat_climbing = false;
        if (find_tier_separator(stage, self.pos, target.pos, combat_sep, combat_climbing)) {
            navigate_toward(target.pos, true);
            return out;
        }
    }

    // Edgeguard check: if target is offstage, Lv 5+ may throw a projectile or jump/edgeguard safely
    const bool target_offstage = !is_over_safe_solid(stage, target.pos, Fixed32::from_ratio(40, 100));
    if (target_offstage && self.grounded != 0u) {
        if (self.character_id == CharacterId::Civic &&
            prof.edgeguard_pct > 0u &&
            target.pos.y < nearest_recovery_target(stage, target.pos).y &&
            adx <= Fixed32::from_ratio(520, 100) &&
            decision_cooldown_ == 0u) {
            Fixed32 deck_min_x = stage.floor_x_min;
            Fixed32 deck_max_x = stage.floor_x_max;
            SolidDeckSpan cur_deck{};
            if (find_standing_solid_deck_span(stage, self.pos, cur_deck)) {
                deck_min_x = cur_deck.x_min;
                deck_max_x = cur_deck.x_max;
            }
            const Fixed32 edge_x = (target.pos.x >= stage_mid_x) ? deck_max_x : deck_min_x;
            const Fixed32 drop_x = (target.pos.x >= stage_mid_x)
                                       ? (deck_max_x - Fixed32::from_ratio(115, 100))
                                       : (deck_min_x + Fixed32::from_ratio(115, 100));
            const Fixed32 dist_to_edge = abs(self.pos.x - edge_x);
            if (dist_to_edge <= Fixed32::from_ratio(220, 100)) {
                if (!facing_target) {
                    out.stick_x = static_cast<int8_t>(toward_dir > 0 ? 75 : -75);
                    return out;
                }
                if (self.action_state == ActionState::Run || self.flick_tap_x > 2u) {
                    // Reset flick_tap_x and exit Run so ForwardStrong fires instead of Tilt/DashAttack.
                    out.stick_x = 0;
                    return out;
                }
                if (!self.prev_input.has_button(InputButton::Attack) &&
                    roll_pct(static_cast<uint8_t>(
                        std::min<int>(100, static_cast<int>(prof.edgeguard_pct) + 25)))) {
                    out.stick_x = toward_x;
                    out.buttons |= InputButton::Attack;
                    commit_move(4u);
                    return out;
                }
            } else if (dist_to_edge <= Fixed32::from_ratio(480, 100)) {
                navigate_toward(Vec2{drop_x, self.pos.y}, false);
                return out;
            }
        }
        if (has_projectile_sp && facing_target && decision_cooldown_ == 0u &&
            adx <= Fixed32::from_int(11) && ady <= Fixed32::from_int(3) &&
            !self.prev_input.has_button(InputButton::Special) &&
            roll_pct(prof.special_pct)) {
            out.buttons |= InputButton::Special;
            commit_move(10u);
            return out;
        }
        // Fluxo (and Zephyr-copied-Fluxo) offstage edgeguards / ledge traps
        if (facing_target && decision_cooldown_ == 0u &&
            !self.prev_input.has_button(InputButton::Special)) {
            if (neut_sp.special_behavior == SpecialBehavior::HydroStream &&
                adx <= Fixed32::from_int(10) && ady <= Fixed32::from_int(3) &&
                roll_pct(prof.special_pct)) {
                out.buttons |= InputButton::Special;
                commit_move(10u);
                return out;
            }
            if (side_sp.special_behavior == SpecialBehavior::BioDisc &&
                find_owned_proj(state, self_slot, kProjMoveIdBioDisc) == nullptr &&
                adx <= Fixed32::from_int(10) && ady <= Fixed32::from_ratio(260, 100) &&
                roll_pct(prof.special_pct)) {
                out.stick_x = toward_x;
                out.stick_y = 0;
                out.buttons |= InputButton::Special;
                commit_move(13u);
                return out;
            }
            if (neut_sp.special_behavior == SpecialBehavior::PyroFlame &&
                adx >= Fixed32::from_ratio(150, 100) && adx <= Fixed32::from_ratio(450, 100) &&
                ady <= Fixed32::from_ratio(220, 100) &&
                roll_pct(prof.special_pct)) {
                out.buttons |= InputButton::Special;
                commit_move(10u);
                return out;
            }
        }
        // Titan banks ChargePunch while target recovers far offstage!
        if (neut_sp.special_behavior == SpecialBehavior::ChargePunch &&
            self.special_charge < 85u &&
            adx > Fixed32::from_ratio(550, 100) &&
            decision_cooldown_ == 0u &&
            !self.prev_input.has_button(InputButton::Special) &&
            roll_pct(prof.special_pct)) {
            out.buttons |= InputButton::Special;
            commit_move(11u);
            return out;
        }
        // Hold stage control near the edge of the bot's current solid deck without jumping blindly offstage
        Fixed32 deck_min_x = stage.floor_x_min;
        Fixed32 deck_max_x = stage.floor_x_max;
        SolidDeckSpan cur_deck{};
        if (find_standing_solid_deck_span(stage, self.pos, cur_deck)) {
            deck_min_x = cur_deck.x_min;
            deck_max_x = cur_deck.x_max;
        }
        const Fixed32 guard_x = (target.pos.x >= stage_mid_x)
                                    ? (deck_max_x - Fixed32::from_ratio(220, 100))
                                    : (deck_min_x + Fixed32::from_ratio(220, 100));
        if (abs(self.pos.x - guard_x) > Fixed32::from_ratio(160, 100)) {
            navigate_toward(Vec2{guard_x, self.pos.y}, false);
            return out;
        }
        if (adx <= Fixed32::from_ratio(420, 100) &&
            self.jumps_remaining >= 1u &&
            decision_cooldown_ == 0u &&
            roll_pct(prof.edgeguard_pct) &&
            !self.prev_input.has_button(InputButton::Jump)) {
            out.stick_x = toward_x;
            out.buttons |= InputButton::Jump;
            jump_hold_frames_ = 4u;
            decision_cooldown_ = static_cast<uint8_t>(14u + prof.action_cooldown_frames);
            return out;
        }
        out.stick_x = static_cast<int8_t>(toward_dir > 0 ? 30 : -30);
        return out;
    }

    // Smart Overdrive Ultimate Activation (Lv 5+, ultimates_enabled, aligned grounded/safe target)
    const Fixed32 ult_max_dx =
        (self.character_id == CharacterId::Civic)
            ? Fixed32::from_int(6)
            : ((self.character_id == CharacterId::Fluxo) ? Fixed32::from_int(12)
                                                         : Fixed32::from_int(9));
    const Fixed32 ult_max_dy =
        (self.character_id == CharacterId::Civic || self.character_id == CharacterId::Fluxo)
            ? Fixed32::from_ratio(220, 100)
            : Fixed32::from_int(3);
    if (state.stage.ultimates_enabled != 0u &&
        self.overdrive_meter >= 1000u &&
        self.helpless == 0u &&
        level >= 5u &&
        !target_offstage &&
        (self.grounded != 0u || over_safe) &&
        adx <= ult_max_dx &&
        ady <= ult_max_dy &&
        (facing_target || adx <= Fixed32::from_ratio(250, 100)) &&
        decision_cooldown_ == 0u) {
        if (roll_pct(prof.kill_confirm_pct)) {
            out.buttons |= static_cast<uint16_t>(InputButton::Attack | InputButton::Special);
            out.buttons &= static_cast<uint16_t>(~InputButton::Shield);
            commit_move(30u);
            return out;
        }
        decision_cooldown_ = prof.action_cooldown_frames;
    }

    // ---- Airborne Combat ----
    if (self.grounded == 0u && decision_cooldown_ == 0u &&
        self.action_state != ActionState::Attack) {
        // Directly above target over safe deck -> DownSpecial plunge or DownAir
        if (dy < -Fixed32::from_ratio(160, 100) && adx <= Fixed32::from_ratio(220, 100) && over_safe) {
            if ((down_sp.special_behavior == SpecialBehavior::MonolithDrop ||
                 down_sp.special_behavior == SpecialBehavior::DrumSlam ||
                 down_sp.special_behavior == SpecialBehavior::SplitDiveKick) &&
                !self.prev_input.has_button(InputButton::Special) &&
                roll_pct(prof.special_pct)) {
                out.stick_y = -127;
                out.buttons |= InputButton::Special;
                commit_move(20u);
                return out;
            }
            if (!self.prev_input.has_button(InputButton::Attack) && roll_pct(prof.aggression_pct)) {
                out.stick_y = -127;
                out.buttons |= InputButton::Attack;
                commit_move(21u);
                return out;
            }
        }
        // Civic mid-range Holo-Slingshot spacing (ForwardAir / BackAir projectile)
        if (self.character_id == CharacterId::Civic &&
            adx >= Fixed32::from_ratio(220, 100) && adx <= Fixed32::from_ratio(650, 100) &&
            ady <= Fixed32::from_ratio(185, 100) &&
            !self.prev_input.has_button(InputButton::Attack) &&
            roll_pct(prof.aggression_pct)) {
            out.stick_x = toward_x;
            out.buttons |= InputButton::Attack;
            commit_move(facing_target ? 24u : 23u);
            return out;
        }
        // Mid-air melee engagement (extended reach for PrismBlade or Fluxo Bio whip aerials)
        const Fixed32 air_reach = holding_blade
                                      ? Fixed32::from_ratio(300, 100)
                                      : (is_fluxo_bio ? Fixed32::from_ratio(270, 100)
                                                      : Fixed32::from_ratio(235, 100));
        if (adx <= air_reach && ady <= Fixed32::from_ratio(200, 100) &&
            !self.prev_input.has_button(InputButton::Attack) &&
            roll_pct(prof.aggression_pct)) {
            out.buttons |= InputButton::Attack;
            if (dy > Fixed32::from_ratio(95, 100)) {
                out.stick_y = 127;  // UpAir
                commit_move(22u);
            } else if (dy < -Fixed32::from_ratio(95, 100)) {
                out.stick_y = -127;  // DownAir
                commit_move(21u);
            } else if (!facing_target && adx > Fixed32::from_ratio(40, 100)) {
                out.stick_x = toward_x;  // BackAir
                commit_move(23u);
            } else if (adx > Fixed32::from_ratio(55, 100)) {
                out.stick_x = toward_x;  // ForwardAir
                commit_move(24u);
            } else {
                commit_move(25u);  // NeutralAir
            }
            return out;
        }
        // Drift toward target while airborne over safe ground
        navigate_toward(target.pos, false);
        return out;
    }

    // ---- Grounded Combat ----
    if (self.grounded != 0u && decision_cooldown_ == 0u &&
        self.action_state != ActionState::Attack) {
        const Fixed32 melee_reach = holding_blade ? Fixed32::from_ratio(315, 100) : Fixed32::from_ratio(235, 100);
        const bool target_killable = (target.damage >= Fixed32::from_int(85));

        // 0. PocketVault loaded release & HoloTree Stage 1 (water) / Stage 2 (chop -> TIMBER!)
        if (has_loaded_pocket &&
            adx >= Fixed32::from_ratio(280, 100) && adx <= Fixed32::from_ratio(1200, 100) &&
            ady <= Fixed32::from_ratio(240, 100) &&
            !self.prev_input.has_button(InputButton::Special) &&
            roll_pct(static_cast<uint8_t>(std::min<int>(100, static_cast<int>(prof.special_pct) + 20)))) {
            if (!facing_target) {
                out.stick_x = static_cast<int8_t>(toward_dir > 0 ? 75 : -75);
                return out;
            }
            out.stick_x = 0;
            out.stick_y = 0;
            out.buttons |= InputButton::Special;
            commit_move(10u);
            return out;
        }

        const ProjectileState* owned_tree =
            (down_sp.special_behavior == SpecialBehavior::HoloTree)
                ? find_owned_holo_tree(state, self_slot)
                : nullptr;
        if (over_safe && owned_tree != nullptr) {
            if (owned_tree->move_id == kProjMoveIdHoloTreeSeed && adx > Fixed32::from_ratio(220, 100)) {
                const Fixed32 dx_seed = owned_tree->pos.x - self.pos.x;
                const Fixed32 ady_seed = abs(owned_tree->pos.y - self.pos.y);
                if (abs(dx_seed) > Fixed32::from_ratio(240, 100) ||
                    ady_seed > Fixed32::from_ratio(110, 100)) {
                    navigate_toward(owned_tree->pos, false);
                    return out;
                }
                if (abs(dx_seed) > Fixed32::from_ratio(25, 100) &&
                    ((dx_seed.raw > 0 && self.facing < 0) || (dx_seed.raw < 0 && self.facing > 0))) {
                    out.stick_x = static_cast<int8_t>(dx_seed.raw > 0 ? 75 : -75);
                    return out;
                }
                if (!self.prev_input.has_button(InputButton::Special) &&
                    roll_pct(static_cast<uint8_t>(
                        std::min<int>(100, static_cast<int>(prof.special_pct) + 20)))) {
                    out.stick_x = 0;
                    out.stick_y = -127;
                    out.buttons |= InputButton::Special;
                    commit_move(14u);
                    return out;
                }
            } else if (owned_tree->move_id == kProjMoveIdHoloTree) {
                const Fixed32 opp_from_tree = target.pos.x - owned_tree->pos.x;
                if (abs(opp_from_tree) <= Fixed32::from_ratio(380, 100) &&
                    abs(target.pos.y - owned_tree->pos.y) <= Fixed32::from_ratio(300, 100)) {
                    const int8_t opp_side = (opp_from_tree.raw >= 0) ? static_cast<int8_t>(1)
                                                                     : static_cast<int8_t>(-1);
                    const Fixed32 chop_x =
                        owned_tree->pos.x - Fixed32::from_int(opp_side) * Fixed32::from_ratio(95, 100);
                    const bool chop_spot_safe = has_safe_surface_at_x(stage, chop_x, owned_tree->pos.y);
                    const bool on_good_side =
                        !chop_spot_safe ||
                        ((self.pos.x - owned_tree->pos.x).raw * static_cast<int32_t>(opp_side)) <=
                            Fixed32::from_ratio(15, 100).raw;
                    const bool in_chop_range =
                        abs(owned_tree->pos.x - self.pos.x) <= Fixed32::from_ratio(170, 100) &&
                        abs(owned_tree->pos.y - self.pos.y) <= Fixed32::from_ratio(140, 100);
                    if (!in_chop_range || !on_good_side) {
                        navigate_toward(
                            Vec2{chop_spot_safe ? chop_x : owned_tree->pos.x, owned_tree->pos.y},
                            false);
                        return out;
                    }
                    if (self.facing != opp_side) {
                        out.stick_x = static_cast<int8_t>(opp_side > 0 ? 75 : -75);
                        return out;
                    }
                    if (!self.prev_input.has_button(InputButton::Special) &&
                        roll_pct(static_cast<uint8_t>(
                            std::min<int>(100, static_cast<int>(prof.special_pct) + 20)))) {
                        out.stick_x = 0;
                        out.stick_y = -127;
                        out.buttons |= InputButton::Special;
                        commit_move(14u);
                        return out;
                    }
                }
            }
        }

        // 0b. Fluxo Tactical Stance Switching (PhaseShift Down-B when safe & off cooldown)
        if (self.character_id == CharacterId::Fluxo &&
            down_sp.special_behavior == SpecialBehavior::PhaseShift &&
            over_safe &&
            level >= 4u &&
            adx > Fixed32::from_ratio(320, 100) &&
            fluxo_swap_cd(self) == 0u &&
            !self.prev_input.has_button(InputButton::Special)) {
            const uint8_t desired_form =
                (target.damage >= Fixed32::from_int(95) || self.damage >= Fixed32::from_int(105))
                    ? kFluxoFormPyro
                    : ((target.damage >= Fixed32::from_int(45)) ? kFluxoFormBio : kFluxoFormHydro);
            const uint8_t shift_pct = static_cast<uint8_t>(
                std::min<int>(100, static_cast<int>(prof.special_pct) + 20));
            if (fluxo_form(self) != desired_form && roll_pct(shift_pct)) {
                out.stick_x = 0;
                out.stick_y = -127;
                out.buttons |= InputButton::Special;
                commit_move(14u);
                return out;
            }
        }

        // 1. Close-Range Combat (Melee / Grab / Close Specials / Kill Confirms)
        if (adx <= melee_reach && ady <= Fixed32::from_ratio(210, 100)) {
            if (!facing_target && adx > Fixed32::from_ratio(45, 100)) {
                // Turn cleanly toward target first (or UpTilt if above)
                if (dy > Fixed32::from_ratio(95, 100) && !self.prev_input.has_button(InputButton::Attack)) {
                    out.stick_y = 127;
                    out.buttons |= InputButton::Attack;
                    commit_move(3u);
                    return out;
                }
                out.stick_x = static_cast<int8_t>(toward_dir > 0 ? 75 : -75);
                return out;
            }

            if (roll_pct(prof.aggression_pct)) {
                // Shielding opponent -> Grab or CitadelAnchor shield-breaker!
                if (target.action_state == ActionState::Shield && level >= 4u) {
                    if (down_sp.special_behavior == SpecialBehavior::CitadelAnchor &&
                        !self.prev_input.has_button(InputButton::Special) &&
                        roll_pct(prof.special_pct)) {
                        out.stick_y = -127;
                        out.buttons |= InputButton::Special;
                        commit_move(14u);
                        return out;
                    }
                    const Fixed32 shield_grab_reach =
                        is_fluxo_bio ? Fixed32::from_ratio(215, 100) : Fixed32::from_ratio(175, 100);
                    if (adx <= shield_grab_reach &&
                        !self.prev_input.has_button(InputButton::Grab)) {
                        out.stick_x = toward_x;
                        out.buttons |= InputButton::Grab;
                        commit_move(9u);
                        return out;
                    }
                }

                // Target overhead -> UpStrong (if killable) or UpTilt
                if (dy > Fixed32::from_ratio(105, 100) && !self.prev_input.has_button(InputButton::Attack)) {
                    out.stick_y = 127;
                    out.buttons |= InputButton::Attack;
                    commit_move(3u);
                    return out;
                }

                // Kill confirms at high target damage
                if (target_killable && roll_pct(prof.kill_confirm_pct)) {
                    if (neut_sp.special_behavior == SpecialBehavior::ChargePunch &&
                        self.special_charge >= 45u &&
                        !self.prev_input.has_button(InputButton::Special)) {
                        out.buttons |= InputButton::Special;
                        commit_move(11u);
                        return out;
                    }
                    if (side_sp.boost_mode == MoveBoostMode::None &&
                        side_sp.hitbox_count > 0u &&
                        !self.prev_input.has_button(InputButton::Special) &&
                        roll_pct(prof.special_pct)) {
                        out.stick_x = toward_x;
                        out.buttons |= InputButton::Special;
                        commit_move(13u);
                        return out;
                    }
                    if (!self.prev_input.has_button(InputButton::Attack)) {
                        out.stick_x = toward_x;
                        out.buttons |= InputButton::Attack;
                        commit_move(4u);
                        return out;
                    }
                }

                // Character-specific close specials (InhaleCopy, DrumSlam, CitadelAnchor, Reflector mixup)
                if (!self.prev_input.has_button(InputButton::Special) &&
                    repeat_count_ < 2u &&
                    roll_pct(static_cast<uint8_t>(prof.special_pct / 2u + 8u))) {
                    if (neut_sp.special_behavior == SpecialBehavior::InhaleCopy &&
                        self.copied_character < 0 &&
                        adx >= Fixed32::from_ratio(110, 100)) {
                        out.buttons |= InputButton::Special;
                        commit_move(12u);
                        return out;
                    }
                    if ((down_sp.special_behavior == SpecialBehavior::DrumSlam ||
                         down_sp.special_behavior == SpecialBehavior::CitadelAnchor ||
                         (down_sp.special_behavior == SpecialBehavior::Reflector &&
                          adx <= Fixed32::from_ratio(155, 100)))) {
                        out.stick_y = -127;
                        out.buttons |= InputButton::Special;
                        commit_move(14u);
                        return out;
                    }
                    // Heavy NeutralSpecial melee burst (e.g. Striker Power Punch) as occasional bold read
                    if (neut_sp.spawns_projectile == 0u &&
                        neut_sp.special_behavior == SpecialBehavior::Standard &&
                        neut_sp.total_frames >= 48u &&
                        target_killable &&
                        roll_pct(22u)) {
                        out.buttons |= InputButton::Special;
                        commit_move(15u);
                        return out;
                    }
                }

                // Standard varied melee mix (anti-spam: avoid repeating same tag 3x in a row)
                const uint32_t roll = rng_.next_u32() % 100u;
                const Fixed32 grab_reach =
                    is_fluxo_bio ? Fixed32::from_ratio(215, 100) : Fixed32::from_ratio(160, 100);
                if (roll < 16u && adx <= grab_reach &&
                    !self.prev_input.has_button(InputButton::Grab) && last_chosen_move_ != 9u) {
                    out.buttons |= InputButton::Grab;
                    commit_move(9u);
                    return out;
                }
                if (!self.prev_input.has_button(InputButton::Attack)) {
                    if (roll < 36u && !(last_chosen_move_ == 1u && repeat_count_ >= 2u)) {
                        // Jab (neutral stick)
                        out.buttons |= InputButton::Attack;
                        commit_move(1u);
                        return out;
                    }
                    if (roll < 62u && !(last_chosen_move_ == 2u && repeat_count_ >= 2u)) {
                        // ForwardTilt / ForwardStrong
                        out.stick_x = (roll < 48u) ? static_cast<int8_t>(toward_dir > 0 ? 75 : -75) : toward_x;
                        out.buttons |= InputButton::Attack;
                        commit_move(2u);
                        return out;
                    }
                    if (roll < 82u && !(last_chosen_move_ == 5u && repeat_count_ >= 2u)) {
                        // DownTilt
                        out.stick_y = -127;
                        out.buttons |= InputButton::Attack;
                        commit_move(5u);
                        return out;
                    }
                    // Short-hop aerial approach or UpTilt
                    if (!self.prev_input.has_button(InputButton::Jump)) {
                        out.stick_x = toward_x;
                        out.buttons |= InputButton::Jump;
                        jump_hold_frames_ = 0u;  // Short-hop!
                        commit_move(6u);
                        return out;
                    }
                }
            } else {
                // Brief neutral pause at lower levels so bots leave openings
                decision_cooldown_ = static_cast<uint8_t>(prof.action_cooldown_frames);
            }
        }

        // 1b. Fluxo (and Zephyr-copied-Fluxo) Per-Stance Neutral, Zoning & Finisher Specials
        if (!self.prev_input.has_button(InputButton::Special)) {
            // Bio SolarBurst anti-air juggle & mid-range arc
            if (neut_sp.special_behavior == SpecialBehavior::SolarBurst) {
                const bool in_anti_air =
                    dy > Fixed32::from_ratio(110, 100) && dy <= Fixed32::from_ratio(500, 100) &&
                    adx <= Fixed32::from_ratio(580, 100);
                const bool in_mid_arc =
                    adx >= Fixed32::from_ratio(300, 100) && adx <= Fixed32::from_ratio(620, 100) &&
                    dy >= -Fixed32::from_ratio(40, 100) && dy <= Fixed32::from_ratio(320, 100);
                const uint8_t burst_pct =
                    in_anti_air
                        ? static_cast<uint8_t>(std::min<int>(100, static_cast<int>(prof.special_pct) + 15))
                        : prof.special_pct;
                if ((in_anti_air || in_mid_arc) &&
                    !(last_chosen_move_ == 10u && repeat_count_ >= 2u) &&
                    roll_pct(burst_pct)) {
                    if (!facing_target) {
                        out.stick_x = static_cast<int8_t>(toward_dir > 0 ? 75 : -75);
                        return out;
                    }
                    out.buttons |= InputButton::Special;
                    commit_move(10u);
                    return out;
                }
            }
            // Bio BioDisc horizontal zoning (strictly skip while an owned BioDisc is active)
            if (side_sp.special_behavior == SpecialBehavior::BioDisc &&
                find_owned_proj(state, self_slot, kProjMoveIdBioDisc) == nullptr &&
                adx >= Fixed32::from_ratio(320, 100) && adx <= Fixed32::from_ratio(1050, 100) &&
                ady <= Fixed32::from_ratio(240, 100) &&
                !(last_chosen_move_ == 13u && repeat_count_ >= 2u) &&
                roll_pct(prof.special_pct)) {
                out.stick_x = toward_x;
                out.stick_y = 0;
                out.buttons |= InputButton::Special;
                commit_move(13u);
                return out;
            }
            // Hydro HydroStream tap/charge spacing (5.0 - 10.0u)
            if (neut_sp.special_behavior == SpecialBehavior::HydroStream &&
                adx >= Fixed32::from_ratio(500, 100) && adx <= Fixed32::from_ratio(1000, 100) &&
                ady <= Fixed32::from_ratio(240, 100) &&
                !(last_chosen_move_ == 10u && repeat_count_ >= 2u) &&
                roll_pct(prof.special_pct)) {
                if (!facing_target) {
                    out.stick_x = static_cast<int8_t>(toward_dir > 0 ? 75 : -75);
                    return out;
                }
                out.buttons |= InputButton::Special;
                commit_move(10u);
                return out;
            }
            // Hydro HydroSlide edge-safe approach (2.5 - 5.2u)
            if (side_sp.special_behavior == SpecialBehavior::HydroSlide &&
                adx >= Fixed32::from_ratio(250, 100) && adx <= Fixed32::from_ratio(520, 100) &&
                ady <= Fixed32::from_ratio(160, 100) &&
                !(last_chosen_move_ == 13u && repeat_count_ >= 2u)) {
                const Fixed32 slide_end_x = self.pos.x + Fixed32::from_int(toward_dir) * Fixed32::from_ratio(420, 100);
                const bool safe_slide =
                    has_safe_surface_at_x(stage, slide_end_x, self.pos.y) &&
                    !point_in_active_or_warning_hazard(stage, delayed.hazards_enabled, delayed.stage_timer,
                                                       Vec2{slide_end_x, self.pos.y});
                if (safe_slide && roll_pct(prof.special_pct)) {
                    out.stick_x = toward_x;
                    out.stick_y = 0;
                    out.buttons |= InputButton::Special;
                    commit_move(13u);
                    return out;
                }
            }
            // Pyro PyroFlame close-front / ledge-trap stream (1.5 - 4.5u)
            if (neut_sp.special_behavior == SpecialBehavior::PyroFlame &&
                adx >= Fixed32::from_ratio(150, 100) && adx <= Fixed32::from_ratio(450, 100) &&
                ady <= Fixed32::from_ratio(220, 100) &&
                !(last_chosen_move_ == 10u && repeat_count_ >= 2u) &&
                roll_pct(prof.special_pct)) {
                if (!facing_target) {
                    out.stick_x = static_cast<int8_t>(toward_dir > 0 ? 75 : -75);
                    return out;
                }
                out.buttons |= InputButton::Special;
                commit_move(10u);
                return out;
            }
            // Pyro FlareBlitz high-reward edge-safe mid-range punish (3.2 - 6.8u, boosted at high opponent %)
            if (side_sp.special_behavior == SpecialBehavior::FlareBlitz &&
                adx >= Fixed32::from_ratio(320, 100) && adx <= Fixed32::from_ratio(680, 100) &&
                ady <= Fixed32::from_ratio(180, 100) &&
                !(last_chosen_move_ == 13u && repeat_count_ >= 2u)) {
                const Fixed32 blitz_end_x = self.pos.x + Fixed32::from_int(toward_dir) * Fixed32::from_ratio(520, 100);
                const bool safe_blitz =
                    has_safe_surface_at_x(stage, blitz_end_x, self.pos.y) &&
                    !point_in_active_or_warning_hazard(stage, delayed.hazards_enabled, delayed.stage_timer,
                                                       Vec2{blitz_end_x, self.pos.y});
                const uint8_t blitz_pct =
                    (target.damage >= Fixed32::from_int(70))
                        ? static_cast<uint8_t>(std::min<int>(100, static_cast<int>(prof.special_pct) + 20))
                        : static_cast<uint8_t>(prof.special_pct / 2u);
                if (safe_blitz && roll_pct(blitz_pct)) {
                    out.stick_x = toward_x;
                    out.stick_y = 0;
                    out.buttons |= InputButton::Special;
                    commit_move(13u);
                    return out;
                }
            }
        }

        // 2. Mid-to-Far Range Specials (Projectiles, SeismicWave, PsiBurn, PsiFlash, Gap-Closers, ChargePunch)
        if (adx >= Fixed32::from_ratio(320, 100) && adx <= Fixed32::from_ratio(1150, 100) &&
            ady <= Fixed32::from_ratio(240, 100) &&
            !self.prev_input.has_button(InputButton::Special)) {
            // Civic DroneRocket far-range zoning (6.0 - 11.5u; single active rocket cap)
            if (side_sp.special_behavior == SpecialBehavior::DroneRocket &&
                over_safe &&
                adx >= Fixed32::from_ratio(600, 100) && adx <= Fixed32::from_ratio(1150, 100) &&
                find_owned_proj(state, self_slot, kProjMoveIdDroneRocket) == nullptr &&
                !(last_chosen_move_ == 13u && repeat_count_ >= 2u) &&
                roll_pct(prof.special_pct)) {
                out.stick_x = toward_x;
                out.stick_y = 0;
                out.buttons |= InputButton::Special;
                commit_move(13u);
                return out;
            }
            // Esper PsiBurn at mid-range (3.5 - 8.0u)
            if (side_sp.special_behavior == SpecialBehavior::PsiBurn &&
                adx >= Fixed32::from_ratio(350, 100) && adx <= Fixed32::from_ratio(800, 100) &&
                !(last_chosen_move_ == 13u && repeat_count_ >= 2u) &&
                roll_pct(prof.special_pct)) {
                out.stick_x = toward_x;
                out.buttons |= InputButton::Special;
                commit_move(13u);
                return out;
            }
            // Esper PsiFlash at mid-far range (5.0 - 10.5u)
            if (neut_sp.special_behavior == SpecialBehavior::PsiFlash &&
                adx >= Fixed32::from_ratio(500, 100) && adx <= Fixed32::from_ratio(1050, 100) &&
                !(last_chosen_move_ == 10u && repeat_count_ >= 2u) &&
                roll_pct(prof.special_pct)) {
                if (!facing_target) {
                    out.stick_x = static_cast<int8_t>(toward_dir > 0 ? 75 : -75);
                    return out;
                }
                out.buttons |= InputButton::Special;
                commit_move(10u);
                return out;
            }
            // Projectile / SeismicWave zoning
            if (has_projectile_sp && neut_sp.special_behavior != SpecialBehavior::PsiFlash &&
                adx >= Fixed32::from_ratio(400, 100) &&
                !(last_chosen_move_ == 10u && repeat_count_ >= 2u) &&
                roll_pct(prof.special_pct)) {
                if (!facing_target) {
                    out.stick_x = static_cast<int8_t>(toward_dir > 0 ? 75 : -75);
                    return out;
                }
                out.buttons |= InputButton::Special;
                commit_move(10u);
                return out;
            }

            // Titan ChargePunch banking when opponent is far away
            if (neut_sp.special_behavior == SpecialBehavior::ChargePunch &&
                self.special_charge < 90u &&
                adx >= Fixed32::from_ratio(720, 100) &&
                roll_pct(prof.special_pct)) {
                out.buttons |= InputButton::Special;
                commit_move(11u);
                return out;
            }

            // Edge-safe gap-closing lunge specials (SideSpecial LungeNoHelpless or Striker SplitDiveKick)
            const Fixed32 lunge_end_x = self.pos.x + Fixed32::from_int(toward_dir) * Fixed32::from_ratio(420, 100);
            const bool safe_lunge =
                has_safe_surface_at_x(stage, lunge_end_x, self.pos.y) &&
                !point_in_active_or_warning_hazard(stage, delayed.hazards_enabled, delayed.stage_timer,
                                                   Vec2{lunge_end_x, self.pos.y});
            if (safe_lunge && adx >= Fixed32::from_ratio(330, 100) && adx <= Fixed32::from_ratio(660, 100) &&
                ady <= Fixed32::from_ratio(160, 100) &&
                !(last_chosen_move_ == 13u && repeat_count_ >= 2u) &&
                roll_pct(static_cast<uint8_t>(prof.special_pct / 2u + 10u))) {
                if (side_sp.boost_mode == MoveBoostMode::LungeNoHelpless && side_sp.hitbox_count > 0u) {
                    out.stick_x = toward_x;
                    out.buttons |= InputButton::Special;
                    commit_move(13u);
                    return out;
                }
                if (down_sp.special_behavior == SpecialBehavior::SplitDiveKick) {
                    if (!facing_target) {
                        out.stick_x = static_cast<int8_t>(toward_dir > 0 ? 75 : -75);
                        return out;
                    }
                    out.stick_y = -127;
                    out.buttons |= InputButton::Special;
                    commit_move(13u);
                    return out;
                }
            }
        }

        // 3. Civic HoloTree Stage 0 seed planting & mid-range short-hop Holo-Slingshot spacing
        bool incoming_proj_visible = false;
        if (over_safe &&
            down_sp.special_behavior == SpecialBehavior::HoloTree &&
            owned_tree == nullptr) {
            for (std::size_t pi = 0u; pi < kMaxProjectiles; ++pi) {
                const PerceivedProjectile& pr = delayed.projectiles[pi];
                if (pr.active == 0u || pr.owner == static_cast<int8_t>(self_slot)) {
                    continue;
                }
                const Fixed32 to_self_x = self.pos.x - pr.pos.x;
                if (((to_self_x.raw > 0 && pr.vel.x.raw > 0) ||
                     (to_self_x.raw < 0 && pr.vel.x.raw < 0)) &&
                    abs(to_self_x) <= Fixed32::from_int(7)) {
                    incoming_proj_visible = true;
                    break;
                }
            }
        }
        if (over_safe &&
            down_sp.special_behavior == SpecialBehavior::HoloTree &&
            owned_tree == nullptr &&
            !incoming_proj_visible &&
            adx >= Fixed32::from_ratio(260, 100) && adx <= Fixed32::from_ratio(950, 100) &&
            ady <= Fixed32::from_ratio(300, 100) &&
            last_chosen_move_ != 14u &&
            !self.prev_input.has_button(InputButton::Special) &&
            has_safe_surface_at_x(
                stage,
                self.pos.x + Fixed32::from_int(self.facing) * Fixed32::from_ratio(115, 100),
                self.pos.y) &&
            roll_pct(static_cast<uint8_t>(prof.special_pct / 2u + 15u))) {
            out.stick_x = 0;
            out.stick_y = -127;
            out.buttons |= InputButton::Special;
            commit_move(14u);
            return out;
        }
        if (self.character_id == CharacterId::Civic &&
            adx >= Fixed32::from_ratio(250, 100) && adx <= Fixed32::from_ratio(650, 100) &&
            ady <= Fixed32::from_ratio(220, 100) &&
            !(last_chosen_move_ == 6u && repeat_count_ >= 2u) &&
            !self.prev_input.has_button(InputButton::Jump) &&
            roll_pct(static_cast<uint8_t>(prof.aggression_pct / 2u + 12u))) {
            out.stick_x = toward_x;
            out.buttons |= InputButton::Jump;
            jump_hold_frames_ = 0u;  // Short-hop into ForwardAir / BackAir Holo-Slingshot
            commit_move(6u);
            return out;
        }
    }

    // ---- Neutral Movement, Footsies & Terrain Navigation ----
    // Lower-level bots pause briefly or walk occasionally rather than hyper-dashing 100% of frames
    if (level <= 3u && strafe_timer_ == 0u && adx < Fixed32::from_ratio(500, 100)) {
        if (!roll_pct(prof.aggression_pct)) {
            strafe_timer_ = static_cast<uint8_t>(10u + (rng_.next_u32() % 14u));
            strafe_bias_ = (rng_.next_u32() & 1u) != 0u ? static_cast<int8_t>(1) : static_cast<int8_t>(-1);
        }
    }
    if (level <= 3u && strafe_timer_ > 0u && adx < Fixed32::from_ratio(420, 100) && self.grounded != 0u) {
        const Fixed32 probe_x = self.pos.x + Fixed32::from_int(strafe_bias_) * Fixed32::from_ratio(140, 100);
        if (has_safe_surface_at_x(stage, probe_x, self.pos.y)) {
            out.stick_x = static_cast<int8_t>(strafe_bias_ > 0 ? 55 : -55);
        }
        return out;
    }

    navigate_toward(target.pos, true);
    return out;
}

}  // namespace edgecase::sim

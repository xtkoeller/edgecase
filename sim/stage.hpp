#pragma once

#include "sim/fixed.hpp"
#include "sim/state.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace edgecase::sim {

enum class StageId : uint8_t {
    Arena = 0,            // Forge Tri-Deck: classic symmetric 3-platform (no hazards)
    Dreamscape = 1,       // Skyward Sanctuary: wide high-ceiling sky isle (no hazards)
    FinalGrid = 2,        // Hexgrid Core: flat competitive synth deck (no hazards)
    Spire = 3,            // Obsidian Citadel: sloped castle + enclosed cavern below (no hazards)
    StarshipCruiser = 4,  // Two-deck sloped starship hull + dorsal fin cliff + Aft Thruster
    NeonOverpass = 5,     // Sloped cyber-highway + Hover-Train / Cyber-Car fly-bys
    CalderaForge = 6,     // Twin volcanic basalt islands + Lava Trench & Magma Geysers
    CascadeGorge = 7,     // Stepped canyon cliffs + rushing Hydro-Waterfall current
    Custom1 = 8,
    Custom2 = 9,
    Custom3 = 10,
    Custom4 = 11,
    Count = 12,
};

inline constexpr std::size_t kStageCount = static_cast<std::size_t>(StageId::Count);
inline constexpr std::size_t kMaxSolidBlocks = 6;
inline constexpr std::size_t kMaxPlatforms = 6;
inline constexpr std::size_t kMaxStageHazards = 4;

struct SolidBlockDef {
    Fixed32 x_min{};
    Fixed32 x_max{};
    Fixed32 top_y_left{};
    Fixed32 top_y_right{};
    Fixed32 bottom_y{};
    uint8_t style_hint{0u};  // 0=Deck, 1=HullFin, 2=StoneArch, 3=Basalt, 4=Overpass, 5=Canyon
    std::array<uint8_t, 3> _pad{0, 0, 0};
};

struct PlatformDef {
    Fixed32 x_min{};
    Fixed32 x_max{};
    Fixed32 y{};
};

struct LedgeDef {
    Vec2 grab_pos{};
    Vec2 stand_pos{};
    int8_t facing{1};
};

enum class HazardKind : uint8_t {
    None = 0,
    PassingVehicle = 1,    // Neon Overpass: telegraphed horizontal Hover-Train / Cyber-Car
    LavaZone = 2,          // Caldera Forge: persistent bubbling lava bed in trench
    MagmaGeyser = 3,       // Caldera Forge: telegraphed vertical erupting magma pillar
    WaterfallCurrent = 4,  // Cascade Gorge: continuous downward hydro pull + periodic surge
    ThrusterBlast = 5,     // Starship Cruiser: telegraphed aft plasma exhaust cone
};

enum class HazardPhase : uint8_t {
    Dormant = 0,
    Warning = 1,
    Active = 2,
};

struct StageHazardDef {
    HazardKind kind{HazardKind::None};
    int8_t dir_x{1};
    uint8_t unblockable{1u};
    uint8_t _pad{0u};
    Fixed32 x_min{};
    Fixed32 x_max{};
    Fixed32 y_min{};
    Fixed32 y_max{};
    uint16_t period_frames{360u};
    uint16_t warning_frames{90u};
    uint16_t active_frames{60u};
    uint16_t phase_offset{0u};
    Fixed32 damage{};
    Fixed32 kb_base{};
    Fixed32 kb_scaling{};
    Angle16 launch_angle{degrees_to_bam(65)};
    uint16_t _pad_ang{0u};
    Fixed32 push_x{};
    Fixed32 push_y{};
};

struct HazardRuntimeState {
    HazardPhase phase{HazardPhase::Dormant};
    Fixed32 cur_x_min{};
    Fixed32 cur_x_max{};
    Fixed32 cur_y_min{};
    Fixed32 cur_y_max{};
    Fixed32 progress{};  // [0, 1] within current Warning or Active window
};

struct StageDef {
    // Legacy flat envelope (also used directly as 1 implicit flat solid when solid_count == 0)
    Fixed32 floor_x_min{};
    Fixed32 floor_x_max{};
    Fixed32 floor_y{};
    Fixed32 bottom_y{};

    std::array<SolidBlockDef, kMaxSolidBlocks> solids{};
    uint8_t solid_count{0};

    std::array<PlatformDef, kMaxPlatforms> platforms{};
    uint8_t platform_count{0};

    std::array<LedgeDef, kMaxLedges> ledges{};
    uint8_t ledge_count{2};

    std::array<StageHazardDef, kMaxStageHazards> hazards{};
    uint8_t hazard_count{0};

    Fixed32 blast_x_min{};
    Fixed32 blast_x_max{};
    Fixed32 blast_y_min{};
    Fixed32 blast_y_max{};

    Vec2 respawn_pos{};
};

// ============================================================================
// Pure Deterministic Multi-Solid Terrain, Spawn & Hazard Helpers
// ============================================================================

[[nodiscard]] constexpr uint8_t effective_solid_count(const StageDef& stage) noexcept {
    if (stage.solid_count == 0u) {
        return 1u;
    }
    return stage.solid_count > static_cast<uint8_t>(kMaxSolidBlocks)
               ? static_cast<uint8_t>(kMaxSolidBlocks)
               : stage.solid_count;
}

[[nodiscard]] constexpr SolidBlockDef effective_solid(const StageDef& stage, uint8_t idx) noexcept {
    if (stage.solid_count == 0u) {
        return SolidBlockDef{
            stage.floor_x_min,
            stage.floor_x_max,
            stage.floor_y,
            stage.floor_y,
            stage.bottom_y,
            0u,
            {0u, 0u, 0u},
        };
    }
    const uint8_t sc = effective_solid_count(stage);
    const std::size_t safe = (idx < sc) ? static_cast<std::size_t>(idx) : 0u;
    return stage.solids[safe];
}

[[nodiscard]] constexpr Fixed32 sample_solid_top_y(const SolidBlockDef& blk, Fixed32 x) noexcept {
    if (blk.top_y_left == blk.top_y_right || blk.x_max <= blk.x_min) {
        return blk.top_y_left;
    }
    const Fixed32 cx = clamp(x, blk.x_min, blk.x_max);
    const int64_t dx = static_cast<int64_t>(cx.raw) - static_cast<int64_t>(blk.x_min.raw);
    const int64_t span = static_cast<int64_t>(blk.x_max.raw) - static_cast<int64_t>(blk.x_min.raw);
    const int64_t dy = static_cast<int64_t>(blk.top_y_right.raw) - static_cast<int64_t>(blk.top_y_left.raw);
    return Fixed32::from_raw(detail::clamp_to_i32(static_cast<int64_t>(blk.top_y_left.raw) + ((dx * dy) / span)));
}

[[nodiscard]] constexpr Fixed32 sample_solid_slope(const SolidBlockDef& blk) noexcept {
    if (blk.top_y_left == blk.top_y_right || blk.x_max <= blk.x_min) {
        return Fixed32::zero();
    }
    return (blk.top_y_right - blk.top_y_left) / (blk.x_max - blk.x_min);
}

// Returns false when another solid block shares this vertical seam and completely shields
// the queried vertical span [fy_min, fy_max], preventing internal-seam ping-pong.
[[nodiscard]] constexpr bool is_solid_wall_exposed(
    const StageDef& stage,
    uint8_t solid_idx,
    bool right_face,
    Fixed32 fy_min,
    Fixed32 fy_max) noexcept {
    const uint8_t sc = effective_solid_count(stage);
    if (sc <= 1u || solid_idx >= sc) {
        return true;
    }
    const SolidBlockDef a = effective_solid(stage, solid_idx);
    const Fixed32 seam_x = right_face ? a.x_max : a.x_min;
    const Fixed32 a_top = right_face ? a.top_y_right : a.top_y_left;
    const Fixed32 tol = Fixed32::from_ratio(5, 100);
    const Fixed32 need_top = min(a_top, fy_max) - tol;
    const Fixed32 need_bot = max(a.bottom_y, fy_min) + tol;

    for (uint8_t j = 0u; j < sc; ++j) {
        if (j == solid_idx) {
            continue;
        }
        const SolidBlockDef b = effective_solid(stage, j);
        const Fixed32 b_seam_x = right_face ? b.x_min : b.x_max;
        if (abs(b_seam_x - seam_x) > tol) {
            continue;
        }
        const Fixed32 b_top = right_face ? b.top_y_left : b.top_y_right;
        if (b_top >= need_top && b.bottom_y <= need_bot) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] constexpr bool stage_has_hazards(const StageDef& stage) noexcept {
    const uint8_t hc = stage.hazard_count > static_cast<uint8_t>(kMaxStageHazards)
                           ? static_cast<uint8_t>(kMaxStageHazards)
                           : stage.hazard_count;
    for (uint8_t i = 0u; i < hc; ++i) {
        if (stage.hazards[i].kind != HazardKind::None) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] constexpr HazardRuntimeState evaluate_stage_hazard(
    const StageHazardDef& h,
    uint32_t stage_timer) noexcept {
    HazardRuntimeState out{};
    out.cur_x_min = h.x_min;
    out.cur_x_max = h.x_max;
    out.cur_y_min = h.y_min;
    out.cur_y_max = h.y_max;

    if (h.kind == HazardKind::None) {
        return out;
    }

    if (h.kind == HazardKind::LavaZone || h.period_frames == 0u) {
        out.phase = (h.kind == HazardKind::LavaZone) ? HazardPhase::Active : HazardPhase::Dormant;
        out.progress = Fixed32::one();
        return out;
    }

    const uint32_t period = static_cast<uint32_t>(h.period_frames);
    const uint32_t warn_len = static_cast<uint32_t>(h.warning_frames);
    const uint32_t act_len = h.active_frames > 0u ? static_cast<uint32_t>(h.active_frames) : 1u;
    const uint32_t total_window = warn_len + act_len;
    const uint32_t active_start = (period > act_len) ? (period - act_len) : 0u;
    const uint32_t warn_start = (period > total_window) ? (period - total_window) : 0u;
    const uint32_t cyc = (stage_timer + static_cast<uint32_t>(h.phase_offset)) % period;

    if (cyc >= active_start) {
        out.phase = HazardPhase::Active;
        const uint32_t elapsed = cyc - active_start;
        out.progress = Fixed32::from_ratio(static_cast<int64_t>(elapsed), static_cast<int64_t>(act_len));

        if (h.kind == HazardKind::PassingVehicle) {
            const Fixed32 car_len = Fixed32::from_int(9);
            const Fixed32 start_x = (h.dir_x >= 0) ? (h.x_min - car_len) : h.x_max;
            const Fixed32 end_x = (h.dir_x >= 0) ? h.x_max : (h.x_min - car_len);
            const Fixed32 lead = lerp(start_x, end_x, out.progress);
            out.cur_x_min = lead;
            out.cur_x_max = lead + car_len;
        } else if (h.kind == HazardKind::MagmaGeyser) {
            Fixed32 height_frac = Fixed32::one();
            const Fixed32 rise_end = Fixed32::from_ratio(25, 100);
            const Fixed32 fall_start = Fixed32::from_ratio(80, 100);
            if (out.progress < rise_end) {
                height_frac = out.progress / rise_end;
            } else if (out.progress > fall_start) {
                height_frac = (Fixed32::one() - out.progress) / (Fixed32::one() - fall_start);
            }
            height_frac = clamp(height_frac, Fixed32::from_ratio(15, 100), Fixed32::one());
            out.cur_y_min = h.y_min;
            out.cur_y_max = lerp(h.y_min, h.y_max, height_frac);
        }
    } else if (warn_len > 0u && cyc >= warn_start) {
        out.phase = HazardPhase::Warning;
        const uint32_t elapsed = cyc - warn_start;
        out.progress = Fixed32::from_ratio(static_cast<int64_t>(elapsed), static_cast<int64_t>(warn_len));
    } else {
        out.phase = HazardPhase::Dormant;
        out.progress = Fixed32::zero();
    }
    return out;
}

[[nodiscard]] constexpr bool is_point_inside_lava(const StageDef& stage, Fixed32 x, Fixed32 y) noexcept {
    const uint8_t hc = stage.hazard_count > static_cast<uint8_t>(kMaxStageHazards)
                           ? static_cast<uint8_t>(kMaxStageHazards)
                           : stage.hazard_count;
    const Fixed32 margin = Fixed32::from_ratio(50, 100);
    for (uint8_t i = 0u; i < hc; ++i) {
        const StageHazardDef& h = stage.hazards[i];
        if (h.kind == HazardKind::LavaZone &&
            x >= (h.x_min - margin) && x <= (h.x_max + margin) &&
            y <= (h.y_max + margin)) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] constexpr Vec2 sample_stage_spawn_pos(
    const StageDef& stage,
    std::size_t slot_idx,
    uint8_t player_count) noexcept {
    const uint8_t count = (player_count < 1u) ? 1u : player_count;
    const Fixed32 spawn_min_x = stage.floor_x_min + Fixed32::one();
    const Fixed32 spawn_max_x = stage.floor_x_max - Fixed32::one();
    const Fixed32 deck_mid_x = (stage.floor_x_min + stage.floor_x_max) / Fixed32::from_int(2);

    const Fixed32 half_spacing = Fixed32::from_ratio(3, 2);
    const int32_t slot_offset =
        (2 * static_cast<int32_t>(slot_idx)) - (static_cast<int32_t>(count) - 1);
    const Fixed32 ideal_x = deck_mid_x + (Fixed32::from_int(slot_offset) * half_spacing);
    const Fixed32 clamped_x =
        (spawn_min_x <= spawn_max_x) ? clamp(ideal_x, spawn_min_x, spawn_max_x) : deck_mid_x;

    if (stage.solid_count == 0u) {
        return Vec2{clamped_x, stage.floor_y};
    }

    const uint8_t sc = effective_solid_count(stage);
    auto try_highest_safe_at = [&](Fixed32 x, Vec2& out_p) noexcept -> bool {
        bool found = false;
        Fixed32 best_y = Fixed32::min_val();
        for (uint8_t s = 0u; s < sc; ++s) {
            const SolidBlockDef blk = effective_solid(stage, s);
            const Fixed32 pad = min(Fixed32::from_ratio(75, 100), (blk.x_max - blk.x_min) / Fixed32::from_int(4));
            if (x >= (blk.x_min + pad) && x <= (blk.x_max - pad)) {
                const Fixed32 sy = sample_solid_top_y(blk, x);
                if (!is_point_inside_lava(stage, x, sy) && (!found || sy > best_y)) {
                    found = true;
                    best_y = sy;
                }
            }
        }
        if (found) {
            out_p = Vec2{x, best_y};
        }
        return found;
    };

    Vec2 result{};
    if (try_highest_safe_at(clamped_x, result)) {
        return result;
    }

    // If ideal_x falls over a split-island gap or lava trench, step outward symmetrically by slot parity
    const int32_t pref_dir = ((slot_idx & 1u) == 0u) ? -1 : 1;
    for (int32_t step = 1; step <= 24; ++step) {
        const Fixed32 off = Fixed32::from_int(step);
        const Fixed32 cand_a = clamp(clamped_x + Fixed32::from_int(pref_dir) * off, spawn_min_x, spawn_max_x);
        if (try_highest_safe_at(cand_a, result)) {
            return result;
        }
        const Fixed32 cand_b = clamp(clamped_x - Fixed32::from_int(pref_dir) * off, spawn_min_x, spawn_max_x);
        if (try_highest_safe_at(cand_b, result)) {
            return result;
        }
    }

    const SolidBlockDef fb = effective_solid(stage, 0u);
    const Fixed32 mid = (fb.x_min + fb.x_max) / Fixed32::from_int(2);
    return Vec2{mid, sample_solid_top_y(fb, mid)};
}

namespace detail {

[[nodiscard]] constexpr StageDef make_arena_stage_def() noexcept {
    using F = Fixed32;
    StageDef s{};

    s.floor_x_min = F::from_int(-14);
    s.floor_x_max = F::from_int(14);
    s.floor_y = F::zero();
    s.bottom_y = F::from_int(-6);
    s.solid_count = 0u;

    s.platform_count = 3u;
    s.platforms[0] = PlatformDef{F::from_int(-10), F::from_int(-4), F::from_int(4)};
    s.platforms[1] = PlatformDef{F::from_int(4), F::from_int(10), F::from_int(4)};
    s.platforms[2] = PlatformDef{F::from_ratio(-35, 10), F::from_ratio(35, 10), F::from_int(8)};

    s.ledge_count = 2u;
    s.ledges[0] = LedgeDef{Vec2{F::from_int(-14), F::zero()}, Vec2{F::from_int(-13), F::zero()}, 1};
    s.ledges[1] = LedgeDef{Vec2{F::from_int(14), F::zero()}, Vec2{F::from_int(13), F::zero()}, -1};

    s.blast_x_min = F::from_int(-32);
    s.blast_x_max = F::from_int(32);
    s.blast_y_min = F::from_int(-18);
    s.blast_y_max = F::from_int(28);
    s.respawn_pos = Vec2{F::zero(), F::from_int(10)};
    return s;
}

[[nodiscard]] constexpr StageDef make_dreamscape_stage_def() noexcept {
    using F = Fixed32;
    StageDef s{};

    s.floor_x_min = F::from_int(-16);
    s.floor_x_max = F::from_int(16);
    s.floor_y = F::zero();
    s.bottom_y = F::from_int(-7);
    s.solid_count = 0u;

    s.platform_count = 3u;
    s.platforms[0] = PlatformDef{F::from_ratio(-115, 10), F::from_int(-5), F::from_ratio(42, 10)};
    s.platforms[1] = PlatformDef{F::from_int(5), F::from_ratio(115, 10), F::from_ratio(42, 10)};
    s.platforms[2] = PlatformDef{F::from_int(-4), F::from_int(4), F::from_ratio(92, 10)};

    s.ledge_count = 2u;
    s.ledges[0] = LedgeDef{Vec2{F::from_int(-16), F::zero()}, Vec2{F::from_int(-15), F::zero()}, 1};
    s.ledges[1] = LedgeDef{Vec2{F::from_int(16), F::zero()}, Vec2{F::from_int(15), F::zero()}, -1};

    s.blast_x_min = F::from_int(-36);
    s.blast_x_max = F::from_int(36);
    s.blast_y_min = F::from_int(-20);
    s.blast_y_max = F::from_int(32);
    s.respawn_pos = Vec2{F::zero(), F::from_int(12)};
    return s;
}

[[nodiscard]] constexpr StageDef make_final_grid_stage_def() noexcept {
    using F = Fixed32;
    StageDef s{};

    s.floor_x_min = F::from_ratio(-155, 10);
    s.floor_x_max = F::from_ratio(155, 10);
    s.floor_y = F::zero();
    s.bottom_y = F::from_int(-5);
    s.solid_count = 0u;

    s.platform_count = 0u;
    s.ledge_count = 2u;
    s.ledges[0] = LedgeDef{Vec2{s.floor_x_min, F::zero()}, Vec2{F::from_ratio(-145, 10), F::zero()}, 1};
    s.ledges[1] = LedgeDef{Vec2{s.floor_x_max, F::zero()}, Vec2{F::from_ratio(145, 10), F::zero()}, -1};

    s.blast_x_min = F::from_int(-32);
    s.blast_x_max = F::from_int(32);
    s.blast_y_min = F::from_int(-18);
    s.blast_y_max = F::from_int(27);
    s.respawn_pos = Vec2{F::zero(), F::from_int(9)};
    return s;
}

[[nodiscard]] constexpr StageDef make_spire_stage_def() noexcept {
    // Obsidian Citadel (StageId::Spire): multi-tier castle battlements + enclosed cavernous fighting chamber below (NO hazards)
    using F = Fixed32;
    StageDef s{};

    s.floor_x_min = F::from_ratio(-175, 10);
    s.floor_x_max = F::from_ratio(175, 10);
    s.floor_y = F::zero();
    s.bottom_y = F::from_ratio(-92, 10);

    s.solid_count = 5u;
    // Upper sloped castle battlements (30u wide, leaving open-air lower outer terraces beyond x = +-15.0)
    s.solids[0] = SolidBlockDef{F::from_int(-15), F::from_int(-5), F::from_int(1), F::zero(), F::from_ratio(-18, 10), 2u};
    s.solids[1] = SolidBlockDef{F::from_int(-5), F::from_int(5), F::zero(), F::zero(), F::from_ratio(-18, 10), 2u};
    s.solids[2] = SolidBlockDef{F::from_int(5), F::from_int(15), F::zero(), F::from_int(1), F::from_ratio(-18, 10), 2u};
    // Lower cavernous stone floor + open-air outer stone terraces (35u wide, 3.9u-4.8u cavern headroom)
    s.solids[3] = SolidBlockDef{F::from_ratio(-175, 10), F::zero(), F::from_ratio(-56, 10), F::from_ratio(-66, 10), F::from_ratio(-92, 10), 3u};
    s.solids[4] = SolidBlockDef{F::zero(), F::from_ratio(175, 10), F::from_ratio(-66, 10), F::from_ratio(-56, 10), F::from_ratio(-92, 10), 3u};

    s.platform_count = 6u;
    s.platforms[0] = PlatformDef{F::from_ratio(-122, 10), F::from_ratio(-68, 10), F::from_int(5)};
    s.platforms[1] = PlatformDef{F::from_ratio(68, 10), F::from_ratio(122, 10), F::from_int(5)};
    s.platforms[2] = PlatformDef{F::from_ratio(-42, 10), F::from_ratio(42, 10), F::from_ratio(85, 10)};
    s.platforms[3] = PlatformDef{F::from_int(-4), F::from_int(4), F::from_ratio(-45, 10)};
    s.platforms[4] = PlatformDef{F::from_ratio(-192, 10), F::from_ratio(-154, 10), F::from_ratio(-24, 10)};
    s.platforms[5] = PlatformDef{F::from_ratio(154, 10), F::from_ratio(192, 10), F::from_ratio(-24, 10)};

    s.ledge_count = 4u;
    s.ledges[0] = LedgeDef{Vec2{F::from_int(-15), F::from_int(1)},
                           Vec2{F::from_int(-14), sample_solid_top_y(s.solids[0], F::from_int(-14))}, 1};
    s.ledges[1] = LedgeDef{Vec2{F::from_int(15), F::from_int(1)},
                           Vec2{F::from_int(14), sample_solid_top_y(s.solids[2], F::from_int(14))}, -1};
    s.ledges[2] = LedgeDef{Vec2{F::from_ratio(-175, 10), F::from_ratio(-56, 10)},
                           Vec2{F::from_ratio(-165, 10), sample_solid_top_y(s.solids[3], F::from_ratio(-165, 10))}, 1};
    s.ledges[3] = LedgeDef{Vec2{F::from_ratio(175, 10), F::from_ratio(-56, 10)},
                           Vec2{F::from_ratio(165, 10), sample_solid_top_y(s.solids[4], F::from_ratio(165, 10))}, -1};

    s.blast_x_min = F::from_int(-38);
    s.blast_x_max = F::from_int(38);
    s.blast_y_min = F::from_int(-22);
    s.blast_y_max = F::from_int(34);
    s.respawn_pos = Vec2{F::zero(), F::from_int(12)};
    return s;
}

[[nodiscard]] constexpr StageDef make_starship_cruiser_stage_def() noexcept {
    // Starship Cruiser: two solid hull decks + uneven ramp + central dorsal fin hook cliff + Aft Thruster hazard
    using F = Fixed32;
    StageDef s{};

    s.floor_x_min = F::from_ratio(-165, 10);
    s.floor_x_max = F::from_ratio(175, 10);
    s.floor_y = F::zero();
    s.bottom_y = F::from_ratio(-48, 10);

    s.solid_count = 5u;
    // Lower aft hull sloping gently up into midship dorsal fin (full 4.2u headroom under aft bridge)
    s.solids[0] = SolidBlockDef{F::from_ratio(-165, 10), F::from_ratio(-45, 10), F::from_ratio(-12, 10), F::zero(), F::from_ratio(-48, 10), 1u};
    // Center dorsal fin hook cliff (runnable sloped left flank, iconic 4.8u sheer drop cliff just clearable by lowest full-hopper)
    s.solids[1] = SolidBlockDef{F::from_ratio(-45, 10), F::from_ratio(12, 10), F::zero(), F::from_ratio(46, 10), F::from_ratio(-48, 10), 1u};
    // Forward bow hull deck sloping gently down to prow
    s.solids[2] = SolidBlockDef{F::from_ratio(12, 10), F::from_ratio(175, 10), F::from_ratio(-2, 10), F::from_ratio(-18, 10), F::from_ratio(-46, 10), 1u};
    // Elevated upper aft bridge solid deck (second main fighting level with real ceiling)
    s.solids[3] = SolidBlockDef{F::from_int(-14), F::from_ratio(-45, 10), F::from_ratio(54, 10), F::from_ratio(62, 10), F::from_ratio(42, 10), 1u};
    // Forward wing spoiler / cannon deck
    s.solids[4] = SolidBlockDef{F::from_ratio(75, 10), F::from_ratio(145, 10), F::from_ratio(42, 10), F::from_ratio(34, 10), F::from_ratio(28, 10), 1u};

    s.platform_count = 1u;
    s.platforms[0] = PlatformDef{F::from_ratio(-115, 10), F::from_ratio(-65, 10), F::from_ratio(94, 10)};

    s.ledge_count = 4u;
    s.ledges[0] = LedgeDef{Vec2{F::from_ratio(-165, 10), F::from_ratio(-12, 10)},
                           Vec2{F::from_ratio(-155, 10), sample_solid_top_y(s.solids[0], F::from_ratio(-155, 10))}, 1};
    s.ledges[1] = LedgeDef{Vec2{F::from_ratio(175, 10), F::from_ratio(-18, 10)},
                           Vec2{F::from_ratio(165, 10), sample_solid_top_y(s.solids[2], F::from_ratio(165, 10))}, -1};
    s.ledges[2] = LedgeDef{Vec2{F::from_int(-14), F::from_ratio(54, 10)},
                           Vec2{F::from_int(-13), sample_solid_top_y(s.solids[3], F::from_int(-13))}, 1};
    s.ledges[3] = LedgeDef{Vec2{F::from_ratio(145, 10), F::from_ratio(34, 10)},
                           Vec2{F::from_ratio(135, 10), sample_solid_top_y(s.solids[4], F::from_ratio(135, 10))}, -1};

    s.hazard_count = 1u;
    s.hazards[0] = StageHazardDef{
        HazardKind::ThrusterBlast,
        static_cast<int8_t>(-1),
        1u, 0u,
        F::from_ratio(-235, 10), F::from_ratio(-162, 10),
        F::from_ratio(-42, 10), F::from_ratio(-6, 10),
        390u, 85u, 65u, 40u,
        F::from_int(12), F::from_int(46), F::from_ratio(92, 100),
        degrees_to_bam(25), 0u,
        F::zero(), F::zero(),
    };

    s.blast_x_min = F::from_int(-38);
    s.blast_x_max = F::from_int(38);
    s.blast_y_min = F::from_int(-20);
    s.blast_y_max = F::from_int(32);
    s.respawn_pos = Vec2{F::from_int(-2), F::from_int(12)};
    return s;
}

[[nodiscard]] constexpr StageDef make_neon_overpass_stage_def() noexcept {
    // Neon Overpass: sloped highway ramps + express deck + elevated catwalks + Hover-Train / Cyber-Car fly-bys
    using F = Fixed32;
    StageDef s{};

    s.floor_x_min = F::from_ratio(-165, 10);
    s.floor_x_max = F::from_ratio(165, 10);
    s.floor_y = F::zero();
    s.bottom_y = F::from_ratio(-52, 10);

    s.solid_count = 3u;
    s.solids[0] = SolidBlockDef{F::from_ratio(-165, 10), F::from_int(-10), F::from_ratio(-14, 10), F::zero(), F::from_ratio(-52, 10), 4u};
    s.solids[1] = SolidBlockDef{F::from_int(-10), F::from_int(10), F::zero(), F::zero(), F::from_ratio(-52, 10), 4u};
    s.solids[2] = SolidBlockDef{F::from_int(10), F::from_ratio(165, 10), F::zero(), F::from_ratio(-14, 10), F::from_ratio(-52, 10), 4u};

    s.platform_count = 3u;
    s.platforms[0] = PlatformDef{F::from_int(-12), F::from_ratio(-55, 10), F::from_ratio(46, 10)};
    s.platforms[1] = PlatformDef{F::from_ratio(55, 10), F::from_int(12), F::from_ratio(46, 10)};
    s.platforms[2] = PlatformDef{F::from_ratio(-38, 10), F::from_ratio(38, 10), F::from_ratio(78, 10)};

    s.ledge_count = 2u;
    s.ledges[0] = LedgeDef{Vec2{F::from_ratio(-165, 10), F::from_ratio(-14, 10)},
                           Vec2{F::from_ratio(-155, 10), sample_solid_top_y(s.solids[0], F::from_ratio(-155, 10))}, 1};
    s.ledges[1] = LedgeDef{Vec2{F::from_ratio(165, 10), F::from_ratio(-14, 10)},
                           Vec2{F::from_ratio(155, 10), sample_solid_top_y(s.solids[2], F::from_ratio(155, 10))}, -1};

    s.hazard_count = 2u;
    s.hazards[0] = StageHazardDef{
        HazardKind::PassingVehicle,
        static_cast<int8_t>(1),
        1u, 0u,
        F::from_int(-26), F::from_int(26),
        F::zero(), F::from_ratio(26, 10),
        420u, 90u, 58u, 0u,
        F::from_int(14), F::from_int(52), F::from_ratio(105, 100),
        degrees_to_bam(55), 0u,
        F::zero(), F::zero(),
    };
    s.hazards[1] = StageHazardDef{
        HazardKind::PassingVehicle,
        static_cast<int8_t>(-1),
        1u, 0u,
        F::from_int(-26), F::from_int(26),
        F::zero(), F::from_ratio(22, 10),
        420u, 90u, 48u, 210u,
        F::from_int(12), F::from_int(48), F::from_ratio(95, 100),
        degrees_to_bam(58), 0u,
        F::zero(), F::zero(),
    };

    s.blast_x_min = F::from_int(-36);
    s.blast_x_max = F::from_int(36);
    s.blast_y_min = F::from_int(-19);
    s.blast_y_max = F::from_int(30);
    s.respawn_pos = Vec2{F::zero(), F::from_int(11)};
    return s;
}

[[nodiscard]] constexpr StageDef make_caldera_forge_stage_def() noexcept {
    // Caldera Forge: split sloped volcanic basalt islands + central lava pit + telegraphed magma geyser
    using F = Fixed32;
    StageDef s{};

    s.floor_x_min = F::from_int(-17);
    s.floor_x_max = F::from_int(17);
    s.floor_y = F::zero();
    s.bottom_y = F::from_ratio(-65, 10);

    s.solid_count = 3u;
    s.solids[0] = SolidBlockDef{F::from_int(-17), F::from_ratio(-32, 10), F::from_ratio(14, 10), F::from_ratio(-4, 10), F::from_ratio(-65, 10), 3u};
    s.solids[1] = SolidBlockDef{F::from_ratio(-32, 10), F::from_ratio(32, 10), F::from_ratio(-36, 10), F::from_ratio(-36, 10), F::from_ratio(-65, 10), 3u};
    s.solids[2] = SolidBlockDef{F::from_ratio(32, 10), F::from_int(17), F::from_ratio(-4, 10), F::from_ratio(14, 10), F::from_ratio(-65, 10), 3u};

    s.platform_count = 3u;
    s.platforms[0] = PlatformDef{F::from_ratio(-38, 10), F::from_ratio(38, 10), F::from_ratio(26, 10)};
    s.platforms[1] = PlatformDef{F::from_int(-12), F::from_ratio(-62, 10), F::from_ratio(54, 10)};
    s.platforms[2] = PlatformDef{F::from_ratio(62, 10), F::from_int(12), F::from_ratio(54, 10)};

    s.ledge_count = 2u;
    s.ledges[0] = LedgeDef{Vec2{F::from_int(-17), F::from_ratio(14, 10)},
                           Vec2{F::from_int(-16), sample_solid_top_y(s.solids[0], F::from_int(-16))}, 1};
    s.ledges[1] = LedgeDef{Vec2{F::from_int(17), F::from_ratio(14, 10)},
                           Vec2{F::from_int(16), sample_solid_top_y(s.solids[2], F::from_int(16))}, -1};

    s.hazard_count = 2u;
    s.hazards[0] = StageHazardDef{
        HazardKind::LavaZone,
        static_cast<int8_t>(1),
        1u, 0u,
        F::from_ratio(-31, 10), F::from_ratio(31, 10),
        F::from_ratio(-36, 10), F::from_ratio(-20, 10),
        0u, 0u, 1u, 0u,
        F::from_int(10), F::from_int(48), F::from_ratio(90, 100),
        degrees_to_bam(82), 0u,
        F::zero(), F::zero(),
    };
    s.hazards[1] = StageHazardDef{
        HazardKind::MagmaGeyser,
        static_cast<int8_t>(1),
        1u, 0u,
        F::from_int(-2), F::from_int(2),
        F::from_ratio(-36, 10), F::from_ratio(88, 10),
        360u, 75u, 50u, 90u,
        F::from_int(13), F::from_int(50), F::from_ratio(95, 100),
        degrees_to_bam(80), 0u,
        F::zero(), F::zero(),
    };

    s.blast_x_min = F::from_int(-36);
    s.blast_x_max = F::from_int(36);
    s.blast_y_min = F::from_int(-20);
    s.blast_y_max = F::from_int(30);
    s.respawn_pos = Vec2{F::from_ratio(-85, 10), F::from_int(10)};
    return s;
}

[[nodiscard]] constexpr StageDef make_cascade_gorge_stage_def() noexcept {
    // Cascade Gorge: stepped sloped canyon cliffs + mossy gorge boulder + 4 outer/inner ledges + Hydro-Waterfall
    using F = Fixed32;
    StageDef s{};

    s.floor_x_min = F::from_int(-17);
    s.floor_x_max = F::from_int(17);
    s.floor_y = F::zero();
    s.bottom_y = F::from_ratio(-65, 10);

    s.solid_count = 3u;
    s.solids[0] = SolidBlockDef{F::from_int(-17), F::from_ratio(-35, 10), F::from_ratio(22, 10), F::from_ratio(-2, 10), F::from_ratio(-65, 10), 5u};
    s.solids[1] = SolidBlockDef{F::from_ratio(35, 10), F::from_int(17), F::from_ratio(-8, 10), F::from_ratio(12, 10), F::from_ratio(-65, 10), 5u};
    s.solids[2] = SolidBlockDef{F::from_ratio(-22, 10), F::from_ratio(22, 10), F::from_ratio(-22, 10), F::from_ratio(-20, 10), F::from_ratio(-65, 10), 5u};

    s.platform_count = 3u;
    s.platforms[0] = PlatformDef{F::from_ratio(-42, 10), F::from_ratio(42, 10), F::from_ratio(36, 10)};
    s.platforms[1] = PlatformDef{F::from_int(-13), F::from_ratio(-72, 10), F::from_ratio(64, 10)};
    s.platforms[2] = PlatformDef{F::from_int(7), F::from_ratio(128, 10), F::from_ratio(54, 10)};

    s.ledge_count = 4u;
    s.ledges[0] = LedgeDef{Vec2{F::from_int(-17), F::from_ratio(22, 10)},
                           Vec2{F::from_int(-16), sample_solid_top_y(s.solids[0], F::from_int(-16))}, 1};
    s.ledges[1] = LedgeDef{Vec2{F::from_int(17), F::from_ratio(12, 10)},
                           Vec2{F::from_int(16), sample_solid_top_y(s.solids[1], F::from_int(16))}, -1};
    s.ledges[2] = LedgeDef{Vec2{F::from_ratio(-35, 10), F::from_ratio(-2, 10)},
                           Vec2{F::from_ratio(-45, 10), sample_solid_top_y(s.solids[0], F::from_ratio(-45, 10))}, -1};
    s.ledges[3] = LedgeDef{Vec2{F::from_ratio(35, 10), F::from_ratio(-8, 10)},
                           Vec2{F::from_ratio(45, 10), sample_solid_top_y(s.solids[1], F::from_ratio(45, 10))}, 1};

    s.hazard_count = 1u;
    s.hazards[0] = StageHazardDef{
        HazardKind::WaterfallCurrent,
        static_cast<int8_t>(1),
        0u, 0u,
        F::from_ratio(-34, 10), F::from_ratio(34, 10),
        F::from_int(-18), F::from_int(22),
        300u, 60u, 75u, 0u,
        F::zero(), F::zero(), F::zero(),
        degrees_to_bam(270), 0u,
        F::zero(), F::from_ratio(-20, 1000),
    };

    s.blast_x_min = F::from_int(-36);
    s.blast_x_max = F::from_int(36);
    s.blast_y_min = F::from_int(-20);
    s.blast_y_max = F::from_int(32);
    s.respawn_pos = Vec2{F::from_int(-8), F::from_int(11)};
    return s;
}

inline constexpr std::array<StageDef, kStageCount> kStageDefs = {
    make_arena_stage_def(),
    make_dreamscape_stage_def(),
    make_final_grid_stage_def(),
    make_spire_stage_def(),
    make_starship_cruiser_stage_def(),
    make_neon_overpass_stage_def(),
    make_caldera_forge_stage_def(),
    make_cascade_gorge_stage_def(),
    make_arena_stage_def(),  // Custom1
    make_arena_stage_def(),  // Custom2
    make_arena_stage_def(),  // Custom3
    make_arena_stage_def(),  // Custom4
};

}  // namespace detail

[[nodiscard]] constexpr const StageDef& get_stage_def(StageId id) noexcept {
    const std::size_t idx = static_cast<std::size_t>(id);
    if (idx < kStageCount) {
        return detail::kStageDefs[idx];
    }
    return detail::kStageDefs[static_cast<std::size_t>(StageId::Arena)];
}

}  // namespace edgecase::sim

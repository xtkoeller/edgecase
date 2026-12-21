#pragma once

#include "sim/fixed.hpp"
#include "sim/state.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace edgecase::sim {

enum class StageId : uint8_t {
    Arena = 0,       // Classic Battlefield tri-platform
    Dreamscape = 1,  // Dream Land 64-inspired wide high-ceiling tri-plat
    FinalGrid = 2,   // Final Destination-style flat competitive deck
    Spire = 3,       // Hyrule/Congo-inspired asymmetric 4-platform arena
    Custom1 = 4,
    Custom2 = 5,
    Custom3 = 6,
    Custom4 = 7,
    Count = 8,
};

inline constexpr std::size_t kStageCount = static_cast<std::size_t>(StageId::Count);
inline constexpr std::size_t kMaxPlatforms = 4;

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

struct StageDef {
    Fixed32 floor_x_min{};
    Fixed32 floor_x_max{};
    Fixed32 floor_y{};
    Fixed32 bottom_y{};

    std::array<PlatformDef, kMaxPlatforms> platforms{};
    uint8_t platform_count{0};

    std::array<LedgeDef, kMaxLedges> ledges{};

    Fixed32 blast_x_min{};
    Fixed32 blast_x_max{};
    Fixed32 blast_y_min{};
    Fixed32 blast_y_max{};

    Vec2 respawn_pos{};
};

namespace detail {

[[nodiscard]] constexpr StageDef make_arena_stage_def() noexcept {
    using F = Fixed32;
    StageDef s{};

    s.floor_x_min = F::from_int(-14);
    s.floor_x_max = F::from_int(14);
    s.floor_y = F::zero();
    s.bottom_y = F::from_int(-6);

    s.platform_count = 3;
    s.platforms[0] = PlatformDef{F::from_int(-10), F::from_int(-4), F::from_int(4)};
    s.platforms[1] = PlatformDef{F::from_int(4), F::from_int(10), F::from_int(4)};
    s.platforms[2] = PlatformDef{F::from_ratio(-35, 10), F::from_ratio(35, 10), F::from_int(8)};

    // Left ledge (index 0) faces +1 onto stage; right ledge (index 1) faces -1 onto stage.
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

    s.platform_count = 3;
    s.platforms[0] = PlatformDef{F::from_ratio(-115, 10), F::from_int(-5), F::from_ratio(42, 10)};
    s.platforms[1] = PlatformDef{F::from_int(5), F::from_ratio(115, 10), F::from_ratio(42, 10)};
    s.platforms[2] = PlatformDef{F::from_int(-4), F::from_int(4), F::from_ratio(92, 10)};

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

    s.platform_count = 0;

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
    using F = Fixed32;
    StageDef s{};

    s.floor_x_min = F::from_ratio(-175, 10);
    s.floor_x_max = F::from_ratio(175, 10);
    s.floor_y = F::zero();
    s.bottom_y = F::from_int(-7);

    s.platform_count = 4;
    s.platforms[0] = PlatformDef{F::from_int(-14), F::from_int(-8), F::from_ratio(35, 10)};
    s.platforms[1] = PlatformDef{F::from_int(6), F::from_int(13), F::from_ratio(52, 10)};
    s.platforms[2] = PlatformDef{F::from_int(-6), F::from_ratio(15, 10), F::from_ratio(88, 10)};
    s.platforms[3] = PlatformDef{F::from_int(10), F::from_int(16), F::from_ratio(96, 10)};

    s.ledges[0] = LedgeDef{Vec2{s.floor_x_min, F::zero()}, Vec2{F::from_ratio(-165, 10), F::zero()}, 1};
    s.ledges[1] = LedgeDef{Vec2{s.floor_x_max, F::zero()}, Vec2{F::from_ratio(165, 10), F::zero()}, -1};

    s.blast_x_min = F::from_int(-38);
    s.blast_x_max = F::from_int(38);
    s.blast_y_min = F::from_int(-20);
    s.blast_y_max = F::from_int(34);

    s.respawn_pos = Vec2{F::zero(), F::from_int(13)};
    return s;
}

inline constexpr std::array<StageDef, kStageCount> kStageDefs = {
    make_arena_stage_def(),
    make_dreamscape_stage_def(),
    make_final_grid_stage_def(),
    make_spire_stage_def(),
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

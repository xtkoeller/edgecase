#pragma once

#include "sim/input.hpp"
#include "sim/rules.hpp"
#include "sim/state.hpp"

#include <cstddef>
#include <cstdint>

namespace edgecase::sim {

[[nodiscard]] constexpr uint16_t item_initial_aux(ItemKind kind) noexcept {
    switch (kind) {
        case ItemKind::DataCrate: return 14u;
        case ItemKind::PrismBlade: return 12u;
        case ItemKind::ArcBlaster: return 10u;
        default: return 0u;
    }
}

[[nodiscard]] constexpr bool item_is_instant_pickup(ItemKind kind) noexcept {
    return kind == ItemKind::MendCore || kind == ItemKind::OverclockShard;
}

[[nodiscard]] constexpr bool item_is_holdable(ItemKind kind) noexcept {
    return kind == ItemKind::DataCrate ||
           kind == ItemKind::PrismBlade ||
           kind == ItemKind::ArcBlaster ||
           kind == ItemKind::PulseMine ||
           kind == ItemKind::VoidBomb ||
           kind == ItemKind::SingularityCore;
}

[[nodiscard]] constexpr bool item_is_catchable_thrown(ItemKind kind) noexcept {
    return kind == ItemKind::PrismBlade ||
           kind == ItemKind::ArcBlaster ||
           kind == ItemKind::PulseMine ||
           kind == ItemKind::VoidBomb;
}

inline constexpr Fixed32 kPulseMineTriggerRadius = Fixed32::from_ratio(115, 100);
inline constexpr Fixed32 kSingularityPullRadius = Fixed32::from_ratio(460, 100);

[[nodiscard]] constexpr Fixed32 item_thrown_hit_radius(ItemKind kind) noexcept {
    switch (kind) {
        case ItemKind::DataCrate: return Fixed32::from_ratio(58, 100);
        case ItemKind::PrismBlade:
        case ItemKind::VoidBomb: return Fixed32::from_ratio(45, 100);
        case ItemKind::ArcBlaster:
        case ItemKind::PulseMine: return Fixed32::from_ratio(38, 100);
        case ItemKind::SingularityCore: return Fixed32::from_ratio(42, 100);
        default: return Fixed32::zero();
    }
}

[[nodiscard]] constexpr Fixed32 item_blast_radius(const ItemState& it) noexcept {
    switch (it.kind) {
        case ItemKind::DataCrate:
            return ((it.flags & kItemFlagVolatileCrate) != 0u)
                       ? Fixed32::from_ratio(240, 100)
                       : Fixed32::zero();
        case ItemKind::PulseMine: return Fixed32::from_ratio(260, 100);
        case ItemKind::VoidBomb: return Fixed32::from_ratio(320, 100);
        case ItemKind::SingularityCore: return Fixed32::from_ratio(290, 100);
        default: return Fixed32::zero();
    }
}

[[nodiscard]] constexpr bool pulse_mine_is_live(const ItemState& it) noexcept {
    return it.kind == ItemKind::PulseMine &&
           it.phase == ItemPhase::Armed &&
           (it.flags & kItemFlagArmedLive) != 0u;
}

// Spawns an item in Falling state into the first empty slot (returns 0..5, or -1 if pool full).
int8_t spawn_item(
    GameState& state,
    ItemKind kind,
    Vec2 pos,
    const StageDef& stage,
    bool pickup_grace = false) noexcept;

// Clears any held item owned by fighter_idx, popping it cleanly into Falling (or live drop for VoidBomb).
void drop_held_item(GameState& state, std::size_t fighter_idx, bool forced_pop) noexcept;

// Safely drops/clears held item & Overclock state when a fighter is KO'd or respawns.
void clear_fighter_held_item_on_ko(GameState& state, std::size_t fighter_idx) noexcept;

// Releases a pocketed item from Civic's PocketVault. Returns false without modifying items
// when all kMaxItems slots are occupied and the item requires a pool slot.
[[nodiscard]] bool try_release_pocketed_item(
    GameState& state,
    std::size_t fighter_idx,
    ItemKind kind,
    const StageDef& stage) noexcept;

// Handles Attack / Grab item pickup, catch, throw, and ArcBlaster firing in actionable states.
// Returns true if the fighter's input was consumed by an item action.
[[nodiscard]] bool try_fighter_item_interact(
    GameState& state,
    std::size_t fighter_idx,
    const PlayerInput& inp,
    const SimRules& rules) noexcept;

// Advances item spawner, 1-tick Exploding expiration, Falling/Thrown/Held/Armed physics, and Singularity pull.
void step_items_pre_combat(GameState& state, const SimRules& rules) noexcept;

}  // namespace edgecase::sim

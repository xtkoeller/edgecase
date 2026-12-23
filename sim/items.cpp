#include "sim/items.hpp"

#include <cstddef>

namespace edgecase::sim {

int8_t spawn_item(
    GameState& state,
    ItemKind kind,
    Vec2 pos,
    const StageDef& /*stage*/,
    bool pickup_grace) noexcept {
    if (kind == ItemKind::None || static_cast<std::size_t>(kind) >= kItemKindCount) {
        return -1;
    }
    for (std::size_t s = 0u; s < kMaxItems; ++s) {
        ItemState& it = state.items[s];
        if (it.phase != ItemPhase::Inactive) {
            continue;
        }
        it = ItemState{};
        it.pos = pos;
        it.vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(-4, 100)};
        it.timer = 1080u;
        it.aux = item_initial_aux(kind);
        it.spin_angle = 0u;
        it.kind = kind;
        it.phase = ItemPhase::Falling;
        it.owner = -1;
        it.facing = 1;
        it.hit_targets_mask = 0u;
        it.flags = pickup_grace ? kItemFlagPickupGrace : 0u;
        if (kind == ItemKind::DataCrate && (state.rng.next_u32() % 100u) < 10u) {
            it.flags = static_cast<uint8_t>(it.flags | kItemFlagVolatileCrate);
        }
        return static_cast<int8_t>(s);
    }
    return -1;
}

void drop_held_item(GameState& state, std::size_t fighter_idx, bool forced_pop) noexcept {
    if (fighter_idx >= kMaxPlayers) {
        return;
    }
    FighterState& f = state.fighters[fighter_idx];
    const int8_t slot = f.held_item;
    f.held_item = -1;
    f.item_flags = static_cast<uint8_t>(f.item_flags & static_cast<uint8_t>(~kFighterItemFlagHoldingBlade));
    if (slot < 0 || static_cast<std::size_t>(slot) >= kMaxItems) {
        return;
    }
    ItemState& it = state.items[static_cast<std::size_t>(slot)];
    if (it.phase != ItemPhase::Held) {
        return;
    }
    it.phase = ItemPhase::Falling;
    it.hit_targets_mask = 0u;
    if (it.kind != ItemKind::VoidBomb || (it.flags & kItemFlagArmedLive) == 0u) {
        it.owner = -1;
        it.timer = 1080u;
    }
    it.vel = forced_pop
                 ? Vec2{Fixed32::from_int(-f.facing) * Fixed32::from_ratio(10, 100), Fixed32::from_ratio(26, 100)}
                 : Vec2{Fixed32::from_int(f.facing) * Fixed32::from_ratio(6, 100), Fixed32::from_ratio(12, 100)};
}

void clear_fighter_held_item_on_ko(GameState& state, std::size_t fighter_idx) noexcept {
    if (fighter_idx >= kMaxPlayers) {
        return;
    }
    FighterState& f = state.fighters[fighter_idx];
    f.overclock_frames = 0u;
    const int8_t slot = f.held_item;
    f.held_item = -1;
    f.item_flags = static_cast<uint8_t>(f.item_flags & static_cast<uint8_t>(~kFighterItemFlagHoldingBlade));
    if (slot >= 0 && static_cast<std::size_t>(slot) < kMaxItems) {
        ItemState& it = state.items[static_cast<std::size_t>(slot)];
        if (it.phase == ItemPhase::Held && it.owner == static_cast<int8_t>(fighter_idx)) {
            it = ItemState{};
        }
    }
}

bool try_fighter_item_interact(
    GameState& /*state*/,
    std::size_t /*fighter_idx*/,
    const PlayerInput& /*inp*/,
    const SimRules& /*rules*/) noexcept {
    return false;
}

void step_items_pre_combat(GameState& /*state*/, const SimRules& /*rules*/) noexcept {}

}  // namespace edgecase::sim

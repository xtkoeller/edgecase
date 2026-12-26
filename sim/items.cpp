#include "sim/items.hpp"

#include "sim/physics.hpp"
#include "sim/stage.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace edgecase::sim {

namespace {

[[nodiscard]] bool fighter_is_item_actionable(const FighterState& f) noexcept {
    if (f.active == 0u || f.hitlag_frames > 0u) {
        return false;
    }
    switch (f.action_state) {
        case ActionState::Idle:
        case ActionState::Walk:
        case ActionState::Run:
        case ActionState::Crouch:
        case ActionState::Landing:
        case ActionState::Jump:
        case ActionState::Fall:
        case ActionState::Jumpsquat:
            return true;
        default:
            return false;
    }
}

[[nodiscard]] bool fighter_can_be_singularity_pulled(const FighterState& f) noexcept {
    if (f.active == 0u || f.invuln_frames > 0u) {
        return false;
    }
    switch (f.action_state) {
        case ActionState::Shield:
        case ActionState::ShieldBreak:
        case ActionState::Grabbed:
        case ActionState::GrabHold:
        case ActionState::InhaleCarry:
        case ActionState::Swallowed:
        case ActionState::LedgeHang:
        case ActionState::LedgeClimb:
        case ActionState::LedgeAttack:
        case ActionState::LedgeRoll:
        case ActionState::Respawn:
        case ActionState::KoDelay:
        case ActionState::Inactive:
            return false;
        default:
            return true;
    }
}

[[nodiscard]] uint64_t item_dist_sq(Vec2 a, Vec2 b) noexcept {
    const uint64_t dx = detail::abs_raw_u64((a.x - b.x).raw) >> 2;
    const uint64_t dy = detail::abs_raw_u64((a.y - b.y).raw) >> 2;
    return (dx * dx) + (dy * dy);
}

[[nodiscard]] uint64_t radius_sq_shifted(Fixed32 r) noexcept {
    if (r.raw <= 0) {
        return 0u;
    }
    const uint64_t sr = static_cast<uint64_t>(r.raw) >> 2;
    return sr * sr;
}

[[nodiscard]] Vec2 fighter_pickup_center(const FighterState& f) noexcept {
    return Vec2{f.pos.x, f.pos.y + Fixed32::from_ratio(95, 100)};
}

[[nodiscard]] Vec2 fighter_hand_reach_point(const FighterState& f, int8_t reach_dir) noexcept {
    return Vec2{
        f.pos.x + Fixed32::from_int(reach_dir) * Fixed32::from_ratio(35, 100),
        f.pos.y + Fixed32::from_ratio(55, 100),
    };
}

[[nodiscard]] ItemKind roll_weighted_item_kind(Xorshift32& rng, bool allow_crate) noexcept {
    if (!allow_crate) {
        // Non-crate weights summing to 82: Blade 13, Blaster 13, Mine 12, Bomb 12, Mend 11, Overclock 11, Singularity 10
        const uint32_t r = rng.next_u32() % 82u;
        if (r < 13u) return ItemKind::PrismBlade;
        if (r < 26u) return ItemKind::ArcBlaster;
        if (r < 38u) return ItemKind::PulseMine;
        if (r < 50u) return ItemKind::VoidBomb;
        if (r < 61u) return ItemKind::MendCore;
        if (r < 72u) return ItemKind::OverclockShard;
        return ItemKind::SingularityCore;
    }
    // Full weights summing to 100: Crate 18, Blade 13, Blaster 13, Mine 12, Bomb 12, Mend 11, Overclock 11, Singularity 10
    const uint32_t r = rng.next_u32() % 100u;
    if (r < 18u) return ItemKind::DataCrate;
    if (r < 31u) return ItemKind::PrismBlade;
    if (r < 44u) return ItemKind::ArcBlaster;
    if (r < 56u) return ItemKind::PulseMine;
    if (r < 68u) return ItemKind::VoidBomb;
    if (r < 79u) return ItemKind::MendCore;
    if (r < 90u) return ItemKind::OverclockShard;
    return ItemKind::SingularityCore;
}

[[nodiscard]] uint16_t roll_spawn_interval(ItemsMode mode, Xorshift32& rng) noexcept {
    switch (mode) {
        case ItemsMode::Low: return static_cast<uint16_t>(600u + (rng.next_u32() % 301u));
        case ItemsMode::Med: return static_cast<uint16_t>(330u + (rng.next_u32() % 211u));
        case ItemsMode::High: return static_cast<uint16_t>(165u + (rng.next_u32() % 136u));
        case ItemsMode::Off:
        default:
            return 0u;
    }
}

[[nodiscard]] std::size_t max_active_items_for_mode(ItemsMode mode) noexcept {
    switch (mode) {
        case ItemsMode::Low: return 2u;
        case ItemsMode::Med: return 4u;
        case ItemsMode::High: return 6u;
        case ItemsMode::Off:
        default:
            return 0u;
    }
}

[[nodiscard]] bool find_surface_at_x(const StageDef& stage, Fixed32 x, Fixed32& out_y) noexcept {
    bool found = false;
    Fixed32 best_y = Fixed32::min_val();
    const uint8_t sc = effective_solid_count(stage);
    for (uint8_t s = 0u; s < sc; ++s) {
        const SolidBlockDef blk = effective_solid(stage, s);
        if (x >= blk.x_min && x <= blk.x_max) {
            const Fixed32 sy = sample_solid_top_y(blk, x);
            if (!found || sy > best_y) {
                found = true;
                best_y = sy;
            }
        }
    }
    for (uint8_t p = 0u; p < stage.platform_count && p < kMaxPlatforms; ++p) {
        const PlatformDef& plat = stage.platforms[p];
        if (x >= plat.x_min && x <= plat.x_max) {
            if (!found || plat.y > best_y) {
                found = true;
                best_y = plat.y;
            }
        }
    }
    out_y = best_y;
    return found;
}

[[nodiscard]] bool check_item_landing_surface(
    const StageDef& stage,
    Vec2 prev_pos,
    Vec2& pos,
    Fixed32 vel_y,
    Angle16& out_slope_bam) noexcept {
    out_slope_bam = 0u;
    if (vel_y > Fixed32::zero()) {
        return false;
    }
    bool landed = false;
    Fixed32 best_y = Fixed32::min_val();
    Angle16 best_slope = 0u;

    const Fixed32 tol = Fixed32::from_ratio(12, 100);
    for (uint8_t p = 0u; p < stage.platform_count && p < kMaxPlatforms; ++p) {
        const PlatformDef& plat = stage.platforms[p];
        if (pos.x >= plat.x_min && pos.x <= plat.x_max &&
            prev_pos.y >= plat.y - tol && pos.y <= plat.y) {
            if (!landed || plat.y > best_y) {
                landed = true;
                best_y = plat.y;
                best_slope = 0u;
            }
        }
    }
    const uint8_t sc = effective_solid_count(stage);
    for (uint8_t s = 0u; s < sc; ++s) {
        const SolidBlockDef blk = effective_solid(stage, s);
        if (pos.x >= blk.x_min && pos.x <= blk.x_max) {
            const Fixed32 sy = sample_solid_top_y(blk, pos.x);
            if (prev_pos.y >= sy - Fixed32::from_ratio(25, 100) && pos.y <= sy && pos.y >= blk.bottom_y) {
                if (!landed || sy > best_y) {
                    landed = true;
                    best_y = sy;
                    const Fixed32 dx = blk.x_max - blk.x_min;
                    const Fixed32 dy = blk.top_y_right - blk.top_y_left;
                    best_slope = (dx.raw > 0 && dy.raw != 0) ? atan2_bam(dy, dx) : 0u;
                }
            }
        }
    }
    if (landed) {
        pos.y = best_y;
        out_slope_bam = best_slope;
    }
    return landed;
}

[[nodiscard]] bool check_item_solid_wall_hit(const StageDef& stage, Vec2 pos) noexcept {
    const uint8_t sc = effective_solid_count(stage);
    const Fixed32 pad = Fixed32::from_ratio(20, 100);
    for (uint8_t s = 0u; s < sc; ++s) {
        const SolidBlockDef blk = effective_solid(stage, s);
        if (pos.x >= blk.x_min - pad && pos.x <= blk.x_max + pad && pos.y >= blk.bottom_y) {
            const Fixed32 cx = clamp(pos.x, blk.x_min, blk.x_max);
            const Fixed32 top_y = sample_solid_top_y(blk, cx);
            if (pos.y <= top_y) {
                return true;
            }
        }
    }
    return false;
}

void apply_instant_pickup(GameState& state, FighterState& f, ItemState& it) noexcept {
    if (it.kind == ItemKind::MendCore) {
        f.damage = max(Fixed32::zero(), f.damage - Fixed32::from_int(25));
        f.item_flags = static_cast<uint8_t>(f.item_flags | kFighterItemFlagMendPulse);
        if (state.stage.ultimates_enabled != 0u) {
            add_overdrive(f, 45u);
        }
        it = ItemState{};
    } else if (it.kind == ItemKind::OverclockShard) {
        f.overclock_frames = 480u;
        f.item_flags = static_cast<uint8_t>(f.item_flags | kFighterItemFlagOverclockPulse);
        if (state.stage.ultimates_enabled != 0u) {
            add_overdrive(f, 45u);
        }
        it = ItemState{};
    }
}

void equip_item_on_fighter(GameState& state, std::size_t fighter_idx, std::size_t slot) noexcept {
    FighterState& f = state.fighters[fighter_idx];
    ItemState& it = state.items[slot];
    it.phase = ItemPhase::Held;
    it.owner = static_cast<int8_t>(fighter_idx);
    it.facing = f.facing;
    it.vel = Vec2::zero();
    it.hit_targets_mask = 0u;
    it.flags = static_cast<uint8_t>((it.flags & static_cast<uint8_t>(~kItemFlagPickupGrace)) | kItemFlagPickupBurst);
    if (it.kind == ItemKind::VoidBomb && (it.flags & kItemFlagArmedLive) == 0u) {
        it.flags = static_cast<uint8_t>(it.flags | kItemFlagArmedLive);
        it.timer = 240u;
    }
    if (it.kind == ItemKind::ArcBlaster) {
        it.timer = 0u;
    }
    f.held_item = static_cast<int8_t>(slot);
    f.item_flags = static_cast<uint8_t>(f.item_flags | kFighterItemFlagPickupPulse);
    if (it.kind == ItemKind::PrismBlade) {
        f.item_flags = static_cast<uint8_t>(f.item_flags | kFighterItemFlagHoldingBlade);
    } else {
        f.item_flags = static_cast<uint8_t>(f.item_flags & static_cast<uint8_t>(~kFighterItemFlagHoldingBlade));
    }
    if (state.stage.ultimates_enabled != 0u) {
        add_overdrive(f, 45u);
    }
}

}  // namespace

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

bool try_release_pocketed_item(
    GameState& state,
    std::size_t fighter_idx,
    ItemKind kind,
    const StageDef& /*stage*/) noexcept {
    if (fighter_idx >= kMaxPlayers || kind == ItemKind::None ||
        static_cast<std::size_t>(kind) >= kItemKindCount) {
        return false;
    }
    FighterState& f = state.fighters[fighter_idx];
    if (kind == ItemKind::MendCore) {
        f.damage = max(Fixed32::zero(), f.damage - Fixed32::from_int(25));
        f.item_flags = static_cast<uint8_t>(f.item_flags | kFighterItemFlagMendPulse);
        if (state.stage.ultimates_enabled != 0u) {
            add_overdrive(f, 45u);
        }
        return true;
    }
    if (kind == ItemKind::OverclockShard) {
        f.overclock_frames = 480u;
        f.item_flags = static_cast<uint8_t>(f.item_flags | kFighterItemFlagOverclockPulse);
        if (state.stage.ultimates_enabled != 0u) {
            add_overdrive(f, 45u);
        }
        return true;
    }

    std::size_t free_slot = kMaxItems;
    for (std::size_t s = 0u; s < kMaxItems; ++s) {
        if (state.items[s].phase == ItemPhase::Inactive) {
            free_slot = s;
            break;
        }
    }
    if (free_slot >= kMaxItems) {
        return false;
    }

    ItemState& it = state.items[free_slot];
    it = ItemState{};
    it.kind = kind;
    it.owner = static_cast<int8_t>(fighter_idx);
    it.facing = f.facing;
    it.pos = Vec2{
        f.pos.x + Fixed32::from_int(f.facing) * Fixed32::from_ratio(55, 100),
        f.pos.y + Fixed32::from_ratio(100, 100),
    };

    const bool is_weapon = (kind == ItemKind::PrismBlade || kind == ItemKind::ArcBlaster);
    if (is_weapon) {
        const uint16_t half_aux = static_cast<uint16_t>(item_initial_aux(kind) / 2u);
        it.aux = (half_aux > 0u) ? half_aux : 1u;
        if (f.held_item < 0) {
            equip_item_on_fighter(state, fighter_idx, free_slot);
            return true;
        }
    } else {
        it.aux = item_initial_aux(kind);
    }

    // Thrown release at 1.5x throw velocity with kItemFlagPocketBoosted (DataCrate is never volatile).
    const Fixed32 boosted_spd = (kind == ItemKind::DataCrate)
                                    ? Fixed32::from_ratio(72, 100)
                                    : Fixed32::from_ratio(102, 100);
    it.phase = ItemPhase::Thrown;
    it.vel = Vec2{
        Fixed32::from_int(f.facing) * Fixed32::from_ratio(96, 100) * boosted_spd,
        Fixed32::from_ratio(24, 100) * boosted_spd,
    };
    it.flags = kItemFlagPocketBoosted;
    if (kind == ItemKind::VoidBomb) {
        it.flags = static_cast<uint8_t>(it.flags | kItemFlagArmedLive);
        it.timer = 240u;
    } else if (kind == ItemKind::SingularityCore) {
        it.timer = 22u;
    } else {
        it.timer = 120u;
    }
    f.item_flags = static_cast<uint8_t>(f.item_flags | kFighterItemFlagThrowPulse);
    return true;
}

bool try_fighter_item_interact(
    GameState& state,
    std::size_t fighter_idx,
    const PlayerInput& inp,
    const SimRules& rules) noexcept {
    if (fighter_idx >= kMaxPlayers) {
        return false;
    }
    FighterState& f = state.fighters[fighter_idx];
    if (!fighter_is_item_actionable(f)) {
        return false;
    }

    const bool attack_pressed = inp.pressed(f.prev_input, InputButton::Attack);
    const bool grab_pressed = inp.pressed(f.prev_input, InputButton::Grab);
    if (!attack_pressed && !grab_pressed) {
        return false;
    }

    const Fixed32 sx = inp.stick_x_fixed();
    const Fixed32 sy = inp.stick_y_fixed();
    const PhysicsTuning& phys = rules.physics;

    // 1. Fighter already holding an item: throw or fire ArcBlaster
    if (f.held_item >= 0 && static_cast<std::size_t>(f.held_item) < kMaxItems) {
        ItemState& it = state.items[static_cast<std::size_t>(f.held_item)];
        if (it.phase != ItemPhase::Held || it.owner != static_cast<int8_t>(fighter_idx)) {
            f.held_item = -1;
            f.item_flags = static_cast<uint8_t>(
                f.item_flags & static_cast<uint8_t>(~kFighterItemFlagHoldingBlade));
        } else {
            const bool is_throw_on_attack =
                (it.kind == ItemKind::DataCrate ||
                 it.kind == ItemKind::PulseMine ||
                 it.kind == ItemKind::VoidBomb ||
                 it.kind == ItemKind::SingularityCore ||
                 (it.kind == ItemKind::ArcBlaster && it.aux == 0u));

            if (grab_pressed || (attack_pressed && is_throw_on_attack)) {
                if (abs(sx) >= phys.stick_deadzone) {
                    f.facing = (sx > Fixed32::zero()) ? static_cast<int8_t>(1) : static_cast<int8_t>(-1);
                }
                const Fixed32 throw_spd = (it.kind == ItemKind::DataCrate)
                                              ? Fixed32::from_ratio(48, 100)
                                              : Fixed32::from_ratio(68, 100);
                Vec2 tvel{};
                if (abs(sx) < phys.stick_deadzone && abs(sy) < phys.stick_deadzone) {
                    tvel = Vec2{
                        Fixed32::from_int(f.facing) * Fixed32::from_ratio(96, 100) * throw_spd,
                        Fixed32::from_ratio(24, 100) * throw_spd,
                    };
                } else if (sy <= Fixed32::from_ratio(-75, 100) && abs(sx) < Fixed32::from_ratio(35, 100)) {
                    tvel = Vec2{
                        Fixed32::from_int(f.facing) * Fixed32::from_ratio(8, 100),
                        Fixed32::from_ratio(-22, 100),
                    };
                } else {
                    const Angle16 ang = atan2_bam(sy, sx);
                    tvel = Vec2{cos_bam(ang) * throw_spd, sin_bam(ang) * throw_spd};
                }

                it.phase = ItemPhase::Thrown;
                it.owner = static_cast<int8_t>(fighter_idx);
                it.facing = f.facing;
                it.hit_targets_mask = 0u;
                it.pos = Vec2{
                    f.pos.x + Fixed32::from_int(f.facing) * Fixed32::from_ratio(50, 100),
                    f.pos.y + Fixed32::from_ratio(100, 100),
                };
                it.vel = tvel;
                if (it.kind == ItemKind::SingularityCore) {
                    it.timer = 22u;
                } else if (it.kind == ItemKind::VoidBomb) {
                    if ((it.flags & kItemFlagArmedLive) == 0u || it.timer == 0u) {
                        it.flags = static_cast<uint8_t>(it.flags | kItemFlagArmedLive);
                        it.timer = 240u;
                    }
                } else {
                    it.timer = 120u;
                }

                f.held_item = -1;
                f.item_flags = static_cast<uint8_t>(
                    (f.item_flags & static_cast<uint8_t>(~kFighterItemFlagHoldingBlade)) |
                    kFighterItemFlagThrowPulse);
                return true;
            }

            if (attack_pressed && it.kind == ItemKind::ArcBlaster && it.aux > 0u) {
                if (it.timer > 9u) {
                    it.timer = 0u;
                }
                if (it.timer == 0u) {
                    if (abs(sx) >= phys.stick_deadzone) {
                        f.facing = (sx > Fixed32::zero()) ? static_cast<int8_t>(1) : static_cast<int8_t>(-1);
                    }
                    for (std::size_t p = 0u; p < kMaxProjectiles; ++p) {
                        ProjectileState& proj = state.projectiles[p];
                        if (proj.active != 0u) {
                            continue;
                        }
                        proj = ProjectileState{};
                        proj.pos = Vec2{
                            f.pos.x + Fixed32::from_int(f.facing) * Fixed32::from_ratio(72, 100),
                            f.pos.y + Fixed32::from_ratio(105, 100),
                        };
                        proj.vel = Vec2{
                            Fixed32::from_int(f.facing) * Fixed32::from_ratio(110, 100),
                            Fixed32::zero(),
                        };
                        proj.lifetime_frames = 42u;
                        proj.move_id = kProjMoveIdArcBolt;
                        proj.owner = static_cast<int8_t>(fighter_idx);
                        proj.facing = f.facing;
                        proj.active = 1u;
                        proj.flags = make_proj_flags(f.character_id, 0u);
                        break;
                    }
                    --it.aux;
                    it.timer = 9u;
                }
                return true;
            }

            // PrismBlade with Attack falls through to normal physical attack!
            return false;
        }
    }

    // 2. Not holding an item: Priority A = Grab catch thrown catchable item mid-flight
    const Vec2 f_center = fighter_pickup_center(f);
    const bool stick_neutral =
        (abs(sx) < phys.stick_deadzone && abs(sy) < phys.stick_deadzone);
    const int8_t reach_dir =
        (abs(sx) >= phys.stick_deadzone)
            ? ((sx > Fixed32::zero()) ? static_cast<int8_t>(1) : static_cast<int8_t>(-1))
            : f.facing;
    const Vec2 f_hand = fighter_hand_reach_point(f, reach_dir);

    if (grab_pressed) {
        const uint64_t catch_r2 = radius_sq_shifted(Fixed32::from_ratio(125, 100));
        int best_slot = -1;
        uint64_t best_d2 = UINT64_MAX;
        for (std::size_t s = 0u; s < kMaxItems; ++s) {
            const ItemState& it = state.items[s];
            if (it.phase != ItemPhase::Thrown || !item_is_catchable_thrown(it.kind) ||
                it.owner == static_cast<int8_t>(fighter_idx)) {
                continue;
            }
            const uint64_t d2_body = item_dist_sq(f_center, it.pos);
            const uint64_t d2_hand = item_dist_sq(f_hand, it.pos);
            const uint64_t d2 = (d2_body < d2_hand) ? d2_body : d2_hand;
            if (d2 <= catch_r2 && (best_slot < 0 || d2 < best_d2)) {
                best_slot = static_cast<int>(s);
                best_d2 = d2;
            }
        }
        if (best_slot >= 0) {
            if (abs(sx) >= phys.stick_deadzone) {
                f.facing = reach_dir;
            }
            equip_item_on_fighter(state, fighter_idx, static_cast<std::size_t>(best_slot));
            return true;
        }
    }

    // Priority B = Pick up Grounded/Falling item:
    // Grab (grounded or airborne): 1.25u radius against feet, body center, and forward hand reach.
    // Grounded Attack:
    //   - Normal holdable/instant items: 1.05u radius against feet, body center, and forward hand reach.
    //   - Heavy DataCrate: neutral stick only, 0.85u radius against feet/body so directional Attacks smash crates.
    const bool allow_pickup = grab_pressed || (attack_pressed && f.grounded != 0u);
    if (!allow_pickup) {
        return false;
    }
    const uint64_t grab_r2 = radius_sq_shifted(Fixed32::from_ratio(125, 100));
    const uint64_t atk_normal_r2 = radius_sq_shifted(Fixed32::from_ratio(105, 100));
    const uint64_t atk_crate_r2 = radius_sq_shifted(Fixed32::from_ratio(85, 100));

    int best_slot = -1;
    uint64_t best_d2 = UINT64_MAX;
    for (std::size_t s = 0u; s < kMaxItems; ++s) {
        const ItemState& it = state.items[s];
        if ((it.phase != ItemPhase::Grounded && it.phase != ItemPhase::Falling) ||
            (it.flags & kItemFlagPickupGrace) != 0u) {
            continue;
        }
        if (!item_is_holdable(it.kind) && !item_is_instant_pickup(it.kind)) {
            continue;
        }
        const bool is_crate = (it.kind == ItemKind::DataCrate);
        if (!grab_pressed && is_crate && !stick_neutral) {
            continue;
        }
        // Measure distance against feet, body center, and (except Attack on DataCrate) forward hand reach.
        const uint64_t d2_feet = item_dist_sq(f.pos, it.pos);
        const uint64_t d2_body = item_dist_sq(f_center, it.pos);
        uint64_t d2 = (d2_feet < d2_body) ? d2_feet : d2_body;
        if (grab_pressed || !is_crate) {
            const uint64_t d2_hand = item_dist_sq(f_hand, it.pos);
            if (d2_hand < d2) {
                d2 = d2_hand;
            }
        }
        const uint64_t max_r2 = grab_pressed ? grab_r2 : (is_crate ? atk_crate_r2 : atk_normal_r2);
        if (d2 <= max_r2 && (best_slot < 0 || d2 < best_d2)) {
            best_slot = static_cast<int>(s);
            best_d2 = d2;
        }
    }
    if (best_slot < 0) {
        return false;
    }

    if (abs(sx) >= phys.stick_deadzone) {
        f.facing = reach_dir;
    }
    ItemState& chosen = state.items[static_cast<std::size_t>(best_slot)];
    if (item_is_instant_pickup(chosen.kind)) {
        apply_instant_pickup(state, f, chosen);
        return true;
    }
    equip_item_on_fighter(state, fighter_idx, static_cast<std::size_t>(best_slot));
    return true;
}

void step_items_pre_combat(GameState& state, const SimRules& rules) noexcept {
    const StageDef& stage = rules.stage(static_cast<StageId>(state.stage.stage_id));

    // 1. Expire previous tick's 1-tick Exploding items (and pop loot out of non-volatile DataCrates)
    struct CrateDrop {
        bool valid{false};
        Vec2 pos{};
    };
    std::array<CrateDrop, kMaxItems> crate_drops{};
    for (std::size_t s = 0u; s < kMaxItems; ++s) {
        ItemState& it = state.items[s];
        if (it.phase == ItemPhase::Exploding) {
            if (it.kind == ItemKind::DataCrate && (it.flags & kItemFlagVolatileCrate) == 0u) {
                crate_drops[s] = CrateDrop{true, it.pos};
            }
            it = ItemState{};
        } else if (it.phase != ItemPhase::Inactive) {
            it.flags = static_cast<uint8_t>(it.flags & static_cast<uint8_t>(~kItemFlagPickupBurst));
        }
    }
    for (std::size_t s = 0u; s < kMaxItems; ++s) {
        if (!crate_drops[s].valid) {
            continue;
        }
        const int count = ((state.rng.next_u32() % 100u) < 25u) ? 2 : 1;
        for (int c = 0; c < count; ++c) {
            const ItemKind drop_kind = roll_weighted_item_kind(state.rng, false);
            const Vec2 spawn_p{
                crate_drops[s].pos.x + Fixed32::from_ratio(c == 0 ? -15 : 15, 100),
                crate_drops[s].pos.y + Fixed32::from_ratio(35, 100),
            };
            const int8_t ns = spawn_item(state, drop_kind, spawn_p, stage, true);
            if (ns >= 0) {
                ItemState& nit = state.items[static_cast<std::size_t>(ns)];
                const int dir = (c == 0) ? ((state.rng.next_u32() & 1u) ? 1 : -1) : -1;
                nit.vel = Vec2{
                    Fixed32::from_int(dir) * Fixed32::from_ratio(14, 100),
                    Fixed32::from_ratio(28, 100),
                };
            }
        }
    }

    // 2. Clear attacker bits on grounded/falling crates once that attacker leaves Attack/LedgeAttack
    uint8_t attacking_mask = 0u;
    for (std::size_t p = 0u; p < kMaxPlayers; ++p) {
        const FighterState& f = state.fighters[p];
        if (f.active != 0u &&
            (f.action_state == ActionState::Attack || f.action_state == ActionState::LedgeAttack)) {
            attacking_mask = static_cast<uint8_t>(attacking_mask | static_cast<uint8_t>(1u << p));
        }
    }
    for (std::size_t s = 0u; s < kMaxItems; ++s) {
        ItemState& it = state.items[s];
        if (it.kind == ItemKind::DataCrate &&
            (it.phase == ItemPhase::Grounded || it.phase == ItemPhase::Falling)) {
            it.hit_targets_mask = static_cast<uint8_t>(it.hit_targets_mask & attacking_mask);
        }
    }

    // 3. Auto-spawner driven deterministically by state.rng
    const ItemsMode imode =
        (state.stage.items_mode < kItemsModeCount)
            ? static_cast<ItemsMode>(state.stage.items_mode)
            : ItemsMode::Off;
    if (imode != ItemsMode::Off) {
        if (state.stage.item_spawn_timer > 0u) {
            --state.stage.item_spawn_timer;
        }
        if (state.stage.item_spawn_timer == 0u) {
            std::size_t active_cnt = 0u;
            for (const ItemState& it : state.items) {
                if (it.phase != ItemPhase::Inactive) {
                    ++active_cnt;
                }
            }
            if (active_cnt < max_active_items_for_mode(imode)) {
                const Fixed32 min_x = stage.floor_x_min + Fixed32::from_ratio(150, 100);
                const Fixed32 max_x = stage.floor_x_max - Fixed32::from_ratio(150, 100);
                const int32_t span = (max_x > min_x) ? (max_x - min_x).raw : Fixed32::one().raw;
                for (int attempt = 0; attempt < 8; ++attempt) {
                    const uint32_t rv = state.rng.next_u32();
                    const int32_t off = static_cast<int32_t>(
                        (static_cast<uint64_t>(rv) * static_cast<uint64_t>(span)) >> 32u);
                    const Fixed32 cand_x = min_x + Fixed32::from_raw(off);
                    Fixed32 surf_y = Fixed32::zero();
                    if (!find_surface_at_x(stage, cand_x, surf_y)) {
                        continue;
                    }
                    if (state.stage.hazards_enabled != 0u &&
                        is_point_inside_lava(stage, cand_x, surf_y)) {
                        continue;
                    }
                    const ItemKind kind = roll_weighted_item_kind(state.rng, true);
                    spawn_item(state, kind, Vec2{cand_x, surf_y + Fixed32::from_ratio(750, 100)}, stage, false);
                    break;
                }
            }
            state.stage.item_spawn_timer = roll_spawn_interval(imode, state.rng);
        }
    }

    // 4. Advance all active items
    std::array<Fixed32, kMaxPlayers> sing_pull_x{};
    std::array<Fixed32, kMaxPlayers> sing_pull_y{};

    for (std::size_t s = 0u; s < kMaxItems; ++s) {
        ItemState& it = state.items[s];
        if (it.phase == ItemPhase::Inactive || it.phase == ItemPhase::Exploding) {
            continue;
        }

        switch (it.phase) {
            case ItemPhase::Held: {
                const bool valid_owner =
                    it.owner >= 0 && static_cast<std::size_t>(it.owner) < kMaxPlayers &&
                    state.fighters[static_cast<std::size_t>(it.owner)].active != 0u &&
                    state.fighters[static_cast<std::size_t>(it.owner)].held_item == static_cast<int8_t>(s);
                if (!valid_owner) {
                    it.phase = ItemPhase::Falling;
                    it.owner = -1;
                    it.timer = 1080u;
                    it.vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(12, 100)};
                    break;
                }
                FighterState& ow = state.fighters[static_cast<std::size_t>(it.owner)];
                it.pos = Vec2{
                    ow.pos.x + Fixed32::from_int(ow.facing) * Fixed32::from_ratio(45, 100),
                    ow.pos.y + Fixed32::from_ratio(95, 100),
                };
                it.facing = ow.facing;
                it.vel = Vec2::zero();

                if (it.kind == ItemKind::ArcBlaster && it.timer > 0u) {
                    --it.timer;
                } else if (it.kind == ItemKind::VoidBomb) {
                    if ((it.flags & kItemFlagArmedLive) == 0u) {
                        it.flags = static_cast<uint8_t>(it.flags | kItemFlagArmedLive);
                        it.timer = 240u;
                    }
                    if (it.timer > 0u) {
                        --it.timer;
                    }
                    if (it.timer == 0u) {
                        ow.held_item = -1;
                        ow.item_flags = static_cast<uint8_t>(
                            ow.item_flags & static_cast<uint8_t>(~kFighterItemFlagHoldingBlade));
                        it.phase = ItemPhase::Exploding;
                        it.flags = static_cast<uint8_t>(it.flags | kItemFlagBlastHitsAll);
                        it.hit_targets_mask = 0u;
                    }
                }
                break;
            }

            case ItemPhase::Falling: {
                if (it.timer > 0u) {
                    --it.timer;
                }
                if (it.timer <= 1070u) {
                    it.flags = static_cast<uint8_t>(it.flags & static_cast<uint8_t>(~kItemFlagPickupGrace));
                }
                if (it.kind == ItemKind::VoidBomb && (it.flags & kItemFlagArmedLive) != 0u && it.timer == 0u) {
                    it.phase = ItemPhase::Exploding;
                    it.flags = static_cast<uint8_t>(it.flags | kItemFlagBlastHitsAll);
                    it.hit_targets_mask = 0u;
                    break;
                }

                it.vel.y -= Fixed32::from_ratio(25, 1000);
                if (it.vel.y < Fixed32::from_ratio(-35, 100)) {
                    it.vel.y = Fixed32::from_ratio(-35, 100);
                }
                const Vec2 prev_p = it.pos;
                it.pos += it.vel;
                it.spin_angle = static_cast<Angle16>(it.spin_angle + 256u);

                if (it.pos.x < stage.blast_x_min || it.pos.x > stage.blast_x_max ||
                    it.pos.y < stage.blast_y_min) {
                    it = ItemState{};
                    break;
                }

                Angle16 slope_bam = 0u;
                if (check_item_landing_surface(stage, prev_p, it.pos, it.vel.y, slope_bam)) {
                    it.vel = Vec2::zero();
                    if (it.kind == ItemKind::VoidBomb && (it.flags & kItemFlagArmedLive) != 0u) {
                        it.phase = ItemPhase::Exploding;
                        it.flags = static_cast<uint8_t>(it.flags | kItemFlagBlastHitsAll);
                        it.hit_targets_mask = 0u;
                    } else if (it.kind == ItemKind::PulseMine && it.owner >= 0) {
                        it.phase = ItemPhase::Armed;
                        it.timer = 1200u;
                        it.flags = static_cast<uint8_t>(it.flags & static_cast<uint8_t>(~kItemFlagArmedLive));
                        it.spin_angle = slope_bam;
                        it.hit_targets_mask = 0u;
                    } else {
                        it.phase = ItemPhase::Grounded;
                        if (it.timer == 0u) {
                            it.timer = 1080u;
                        }
                        it.spin_angle = 0u;
                    }
                }
                break;
            }

            case ItemPhase::Grounded: {
                if (it.timer > 0u) {
                    --it.timer;
                }
                if (it.timer <= 1070u) {
                    it.flags = static_cast<uint8_t>(it.flags & static_cast<uint8_t>(~kItemFlagPickupGrace));
                }
                if (it.timer == 0u) {
                    it = ItemState{};
                    break;
                }
                it.spin_angle = static_cast<Angle16>(it.spin_angle + 360u);
                break;
            }

            case ItemPhase::Thrown: {
                if (it.kind != ItemKind::SingularityCore) {
                    it.vel.y -= Fixed32::from_ratio(22, 1000);
                    if (it.vel.y < Fixed32::from_ratio(-55, 100)) {
                        it.vel.y = Fixed32::from_ratio(-55, 100);
                    }
                }
                const Vec2 prev_p = it.pos;
                it.pos += it.vel;
                it.spin_angle = static_cast<Angle16>(
                    static_cast<int32_t>(it.spin_angle) + (it.facing > 0 ? 1800 : -1800));

                if (it.pos.x < stage.blast_x_min || it.pos.x > stage.blast_x_max ||
                    it.pos.y < stage.blast_y_min || it.pos.y > stage.blast_y_max) {
                    it = ItemState{};
                    break;
                }

                if (it.timer > 0u) {
                    --it.timer;
                }
                if (it.kind == ItemKind::VoidBomb && it.timer == 0u) {
                    it.phase = ItemPhase::Exploding;
                    it.flags = static_cast<uint8_t>(it.flags | kItemFlagBlastHitsAll);
                    it.hit_targets_mask = 0u;
                    break;
                }
                if (it.kind == ItemKind::SingularityCore && it.timer == 0u) {
                    it.phase = ItemPhase::Armed;
                    it.timer = 150u;
                    it.vel = Vec2::zero();
                    it.hit_targets_mask = 0u;
                    break;
                }

                Angle16 slope_bam = 0u;
                const bool hit_floor = check_item_landing_surface(stage, prev_p, it.pos, it.vel.y, slope_bam);
                const bool hit_wall = !hit_floor && check_item_solid_wall_hit(stage, it.pos);
                if (hit_floor || hit_wall) {
                    if (it.kind == ItemKind::DataCrate) {
                        it.phase = ItemPhase::Exploding;
                        if ((it.flags & kItemFlagVolatileCrate) != 0u) {
                            it.flags = static_cast<uint8_t>(it.flags | kItemFlagBlastHitsAll);
                        }
                        it.hit_targets_mask = 0u;
                    } else if (it.kind == ItemKind::VoidBomb) {
                        it.phase = ItemPhase::Exploding;
                        it.hit_targets_mask = 0u;  // Thrown impact spares thrower owner
                    } else if (it.kind == ItemKind::PulseMine) {
                        it.phase = ItemPhase::Armed;
                        it.timer = 1200u;
                        it.vel = Vec2::zero();
                        it.flags = static_cast<uint8_t>(it.flags & static_cast<uint8_t>(~kItemFlagArmedLive));
                        it.spin_angle = hit_floor ? slope_bam : degrees_to_bam(90);
                        it.hit_targets_mask = 0u;
                    } else if (it.kind == ItemKind::SingularityCore) {
                        it.phase = ItemPhase::Armed;
                        it.timer = 150u;
                        it.vel = Vec2::zero();
                        it.hit_targets_mask = 0u;
                    } else if ((it.kind == ItemKind::ArcBlaster || it.kind == ItemKind::PrismBlade) &&
                               it.aux == 0u) {
                        it = ItemState{};
                    } else {
                        it.phase = ItemPhase::Falling;
                        it.owner = -1;
                        it.flags = static_cast<uint8_t>(it.flags & static_cast<uint8_t>(~kItemFlagPocketBoosted));
                        it.timer = 1080u;
                        it.vel = Vec2{
                            (it.vel.x * Fixed32::from_ratio(40, 100)) * Fixed32::from_int(hit_wall ? -1 : 1),
                            Fixed32::from_ratio(22, 100),
                        };
                    }
                    break;
                }

                if (it.timer == 0u) {
                    it.phase = ItemPhase::Falling;
                    it.owner = -1;
                    it.flags = static_cast<uint8_t>(it.flags & static_cast<uint8_t>(~kItemFlagPocketBoosted));
                    it.timer = 1080u;
                }
                break;
            }

            case ItemPhase::Armed: {
                if (it.kind == ItemKind::PulseMine) {
                    if (it.timer > 0u) {
                        --it.timer;
                    }
                    if (it.timer <= 1170u) {
                        it.flags = static_cast<uint8_t>(it.flags | kItemFlagArmedLive);
                    }
                    if (pulse_mine_is_live(it)) {
                        const uint64_t prox_r2 = radius_sq_shifted(kPulseMineTriggerRadius);
                        bool triggered = false;
                        for (std::size_t p = 0u; p < kMaxPlayers; ++p) {
                            const FighterState& tf = state.fighters[p];
                            if (tf.active == 0u || tf.invuln_frames > 0u ||
                                tf.action_state == ActionState::Respawn ||
                                tf.action_state == ActionState::KoDelay ||
                                tf.action_state == ActionState::Inactive) {
                                continue;
                            }
                            const uint64_t d2_feet = item_dist_sq(tf.pos, it.pos);
                            const uint64_t d2_body = item_dist_sq(fighter_pickup_center(tf), it.pos);
                            if (d2_feet <= prox_r2 || d2_body <= prox_r2) {
                                triggered = true;
                                break;
                            }
                        }
                        if (triggered) {
                            it.phase = ItemPhase::Exploding;
                            it.flags = static_cast<uint8_t>(it.flags | kItemFlagBlastHitsAll);
                            it.hit_targets_mask = 0u;
                            break;
                        }
                    }
                    if (it.timer == 0u) {
                        it = ItemState{};
                    }
                } else if (it.kind == ItemKind::SingularityCore) {
                    it.spin_angle = static_cast<Angle16>(it.spin_angle + 1600u);
                    const Fixed32 pull_r = kSingularityPullRadius;
                    const uint64_t pull_r2 = radius_sq_shifted(pull_r);
                    const Fixed32 pull_step = Fixed32::from_ratio(65, 1000);
                    for (std::size_t p = 0u; p < kMaxPlayers; ++p) {
                        if (static_cast<int8_t>(p) == it.owner) {
                            continue;
                        }
                        const FighterState& tf = state.fighters[p];
                        if (!fighter_can_be_singularity_pulled(tf)) {
                            continue;
                        }
                        const Vec2 tc = fighter_pickup_center(tf);
                        if (item_dist_sq(tc, it.pos) > pull_r2) {
                            continue;
                        }
                        const Vec2 diff{it.pos.x - tc.x, it.pos.y - tc.y};
                        const Fixed32 dist = diff.length();
                        if (dist.raw <= 0) {
                            continue;
                        }
                        if (tf.grounded != 0u) {
                            const Fixed32 rem_x = it.pos.x - tf.pos.x;
                            sing_pull_x[p] += clamp(rem_x, -pull_step, pull_step);
                        } else {
                            const Fixed32 step = (dist < pull_step) ? dist : pull_step;
                            const Angle16 ang = atan2_bam(diff.y, diff.x);
                            sing_pull_x[p] += cos_bam(ang) * step;
                            sing_pull_y[p] += sin_bam(ang) * step;
                        }
                    }
                    if (it.timer > 0u) {
                        --it.timer;
                    }
                    if (it.timer == 0u) {
                        it.phase = ItemPhase::Exploding;
                        it.hit_targets_mask = 0u;  // Spares owner
                    }
                } else {
                    it = ItemState{};
                }
                break;
            }

            case ItemPhase::Inactive:
            case ItemPhase::Exploding:
                break;
        }
    }

    // Apply accumulated SingularityCore pulls symmetrically with shared solid-wall clamping
    for (std::size_t p = 0u; p < kMaxPlayers; ++p) {
        if (sing_pull_x[p].raw == 0 && sing_pull_y[p].raw == 0) {
            continue;
        }
        FighterState& tf = state.fighters[p];
        apply_external_fighter_pull(tf, sing_pull_x[p], sing_pull_y[p], effective_character_def(tf, rules), stage);
    }

    // 5. Instant touch pickup for MendCore & OverclockShard
    const uint64_t touch_r2 = radius_sq_shifted(Fixed32::from_ratio(85, 100));
    for (std::size_t s = 0u; s < kMaxItems; ++s) {
        ItemState& it = state.items[s];
        if (!item_is_instant_pickup(it.kind) ||
            (it.phase != ItemPhase::Grounded && it.phase != ItemPhase::Falling) ||
            (it.flags & kItemFlagPickupGrace) != 0u) {
            continue;
        }
        int best_p = -1;
        uint64_t best_d2 = UINT64_MAX;
        for (std::size_t p = 0u; p < kMaxPlayers; ++p) {
            const FighterState& tf = state.fighters[p];
            if (!fighter_is_item_actionable(tf)) {
                continue;
            }
            const uint64_t d2_feet = item_dist_sq(tf.pos, it.pos);
            const uint64_t d2_body = item_dist_sq(fighter_pickup_center(tf), it.pos);
            const uint64_t d2 = (d2_feet < d2_body) ? d2_feet : d2_body;
            if (d2 <= touch_r2 && (best_p < 0 || d2 < best_d2)) {
                best_p = static_cast<int>(p);
                best_d2 = d2;
            }
        }
        if (best_p >= 0) {
            apply_instant_pickup(state, state.fighters[static_cast<std::size_t>(best_p)], it);
        }
    }
}

}  // namespace edgecase::sim

#include "sim/sim.hpp"

#include "sim/combat.hpp"
#include "sim/physics.hpp"

#include <cstddef>
#include <limits>

namespace edgecase::sim {

GameState init_game_state(
    uint32_t seed,
    uint8_t player_count,
    const std::array<CharacterId, kMaxPlayers>& roster,
    uint8_t starting_stocks,
    StageId stage_id,
    const SimRules& rules,
    bool hazards_enabled,
    ItemsMode items_mode,
    bool ultimates_enabled,
    uint8_t countdown_frames) noexcept {
    GameState state{};
    state.frame = 0u;
    state.rng = Xorshift32::from_seed(seed);
    state.stage.stage_timer = 0u;
    const std::size_t raw_sid = static_cast<std::size_t>(stage_id);
    const StageId valid_sid = raw_sid < kStageCount ? stage_id : StageId::Arena;
    state.stage.stage_id = static_cast<uint8_t>(valid_sid);
    state.stage.hazards_enabled = hazards_enabled ? 1u : 0u;
    const uint8_t raw_im = static_cast<uint8_t>(items_mode);
    const uint8_t valid_im = (raw_im < kItemsModeCount) ? raw_im : static_cast<uint8_t>(ItemsMode::Med);
    state.stage.items_mode = valid_im;
    state.stage.item_spawn_timer = (valid_im != 0u) ? 180u : 0u;
    state.stage.ultimates_enabled = ultimates_enabled ? 1u : 0u;
    state.stage.countdown_frames = countdown_frames;
    state.stage.super_flash_frames = 0u;
    state.stage.ledge_occupant.fill(-1);
    state.ko_log_count = 0u;
    state._pad = {0u, 0u};

    const StageDef& stage = rules.stage(valid_sid);
    const Fixed32 deck_mid_x = (stage.floor_x_min + stage.floor_x_max) / Fixed32::from_int(2);

    uint8_t clamped_count = player_count;
    if (clamped_count < 1u) {
        clamped_count = 1u;
    } else if (clamped_count > static_cast<uint8_t>(kMaxPlayers)) {
        clamped_count = static_cast<uint8_t>(kMaxPlayers);
    }
    state.active_player_count = clamped_count;

    for (std::size_t i = 0; i < static_cast<std::size_t>(clamped_count); ++i) {
        FighterState& f = state.fighters[i];
        const std::size_t raw_cid = static_cast<std::size_t>(roster[i]);
        const CharacterId cid = raw_cid < kCharacterCount ? roster[i] : CharacterId::Base;
        const CharacterDef& def = rules.character(cid);

        f.pos = sample_stage_spawn_pos(stage, i, clamped_count);
        f.vel = Vec2::zero();
        f.knockback_vel = Vec2::zero();
        f.damage = Fixed32::zero();
        f.shield_hp = kShieldMaxHp;
        f.prev_input = PlayerInput{};
        f.state_frame = 0u;
        f.hitlag_frames = 0u;
        f.hitstun_frames = 0u;
        f.invuln_frames = 0u;
        f.ledge_cooldown = 0u;
        f.active_move_id = 0u;
        f.shieldstun_frames = 0u;
        f.grab_timer = 0u;
        f.character_id = cid;
        f.action_state = ActionState::Idle;
        f.facing = (f.pos.x <= deck_mid_x) ? static_cast<int8_t>(1) : static_cast<int8_t>(-1);
        f.stocks = starting_stocks;
        f.jumps_remaining = def.max_jumps;
        f.grounded = 1u;
        f.active = 1u;
        f.grabbed_ledge = -1;
        f.hit_targets_mask = 0u;
        f.grab_partner = -1;
        f.drop_through_timer = 0u;
        f.fast_falling = 0u;
        f.flick_tap_x = 0u;
        f.flick_tap_y = 0u;
        f.helpless = 0u;
        f.tech_window = 0u;
        f.overclock_frames = 0u;
        f.held_item = -1;
        f.item_flags = 0u;
        f.overdrive_meter = 0u;
        f.ko_respawn_delay = 0u;
        f.last_hit_timer = 0u;
        f.last_hit_move_id = 0u;
        f.damage_dealt_x10 = 0u;
        f.damage_taken_x10 = 0u;
        f.peak_damage_x10 = 0u;
        f.last_hit_by = -1;
        f.kos = 0u;
        f.falls = 0u;
        f.self_destructs = 0u;
        f.weapon_holstered = 0u;
        f.strong_charge = 0u;
    }

    return state;
}

GameState init_game_state(
    uint32_t seed,
    uint8_t player_count,
    const std::array<CharacterId, kMaxPlayers>& roster,
    uint8_t starting_stocks,
    const SimRules& rules) noexcept {
    return init_game_state(seed, player_count, roster, starting_stocks, StageId::Arena, rules);
}

void step_frame(GameState& state, const FrameInputs& inputs, const SimRules& rules) noexcept {
    ++state.frame;
    if (state.stage.countdown_frames > 0u) {
        --state.stage.countdown_frames;
        for (std::size_t i = 0; i < kMaxPlayers; ++i) {
            FighterState& f = state.fighters[i];
            if (f.active == 0u) {
                continue;
            }
            if (f.action_state == ActionState::Idle &&
                f.state_frame < std::numeric_limits<uint16_t>::max()) {
                ++f.state_frame;
            }
            f.prev_input = PlayerInput{};
        }
        return;
    }
    if (state.stage.super_flash_frames > 0u) {
        step_super_flash(state, rules);
        return;
    }
    if (try_trigger_ultimates(state, inputs, rules)) {
        for (std::size_t i = 0; i < kMaxPlayers; ++i) {
            FighterState& f = state.fighters[i];
            if (f.active != 0u && f.action_state == ActionState::Ultimate && f.special_phase == 0u) {
                f.prev_input = inputs.players[i];
            }
        }
        return;
    }
    ++state.stage.stage_timer;

    step_physics_pre_combat(state, inputs, rules);
    step_items_pre_combat(state, rules);
    step_combat(state, rules);
    step_blast_zones(state, rules);

    for (std::size_t i = 0; i < kMaxPlayers; ++i) {
        FighterState& f = state.fighters[i];
        if (f.active == 0u) {
            continue;
        }
        f.prev_input = inputs.players[i];
    }
}

void step_frame(GameState& state, const FrameInputs& inputs) noexcept {
    step_frame(state, inputs, default_rules());
}

uint64_t checksum(const GameState& state) noexcept {
    return checksum_state(state);
}

}  // namespace edgecase::sim

#include "app/session_controller.hpp"

#include "sim/physics.hpp"
#include "sim/sim.hpp"

#include <algorithm>

namespace edgecase::app {

namespace {

void merge_rollback_stats(net::RollbackStats& dst, const net::RollbackStats& src) noexcept {
    dst.rollback_count += src.rollback_count;
    dst.frames_resimulated += src.frames_resimulated;
    if (src.max_rollback_depth > dst.max_rollback_depth) {
        dst.max_rollback_depth = src.max_rollback_depth;
    }
    dst.stall_frames += src.stall_frames;
    dst.packets_sent += src.packets_sent;
    dst.packets_received += src.packets_received;
    dst.desync_count += src.desync_count;
    if (src.first_desync_frame != net::kNoFrame) {
        if (dst.first_desync_frame == net::kNoFrame ||
            src.first_desync_frame < dst.first_desync_frame) {
            dst.first_desync_frame = src.first_desync_frame;
        }
    }
}

}  // namespace

SessionController::SessionController() {
    reset_match(SessionMode::TrainingLab, 2u, 0u, 0xED6ECA5Eu);
}

void SessionController::reset_match(
    SessionMode mode,
    uint8_t player_count,
    uint8_t stocks,
    uint32_t seed) {
    mode_ = mode;
    if (mode_ == SessionMode::TrainingLab) {
        player_count_ = 2u;
        starting_stocks_ = 0u;
    } else {
        player_count_ = static_cast<uint8_t>(
            std::clamp<int>(static_cast<int>(player_count), 2, static_cast<int>(sim::kMaxPlayers)));
        starting_stocks_ = stocks;
    }
    match_seed_ = seed;
    move_preview_active_ = false;
    pre_preview_paused_ = false;

    current_state_ = sim::init_game_state(
        match_seed_, player_count_, active_roster_, starting_stocks_, active_stage_, rules_);

    paused_ = false;
    scrubbed_since_step_ = false;
    history_start_ = 0u;
    history_count_ = 0u;
    history_cursor_ = 0u;
    push_history(current_state_);

    dummy_driver_.reset();
    dummy_calm_frames_ = 0u;
    accumulated_stats_ = net::RollbackStats{};
    destroy_rollback_peers();
    if (rollback_cfg_.enabled) {
        rebuild_rollback_peers();
    }
}

void SessionController::set_stage(sim::StageId stage) noexcept {
    if (static_cast<std::size_t>(stage) < sim::kStageCount) {
        active_stage_ = stage;
        if (move_preview_active_) {
            rebuild_move_preview_state();
        }
    }
}

void SessionController::set_player_character(std::size_t slot, sim::CharacterId ch) noexcept {
    if (slot < sim::kMaxPlayers && static_cast<std::size_t>(ch) < sim::kCharacterCount) {
        active_roster_[slot] = ch;
    }
}

void SessionController::begin_move_preview(sim::CharacterId ch, sim::MoveId move, uint16_t frame) noexcept {
    if (!move_preview_active_) {
        pre_preview_paused_ = paused_;
        move_preview_active_ = true;
    }
    update_move_preview(ch, move, frame);
}

void SessionController::update_move_preview(sim::CharacterId ch, sim::MoveId move, uint16_t frame) noexcept {
    if (static_cast<std::size_t>(ch) < sim::kCharacterCount) {
        preview_char_ = ch;
    }
    if (static_cast<std::size_t>(move) < sim::kMoveCount) {
        preview_move_ = move;
    }
    preview_frame_ = frame;
    if (move_preview_active_) {
        rebuild_move_preview_state();
    }
}

void SessionController::end_move_preview() noexcept {
    if (move_preview_active_) {
        move_preview_active_ = false;
        paused_ = pre_preview_paused_;
    }
}

void SessionController::rebuild_move_preview_state() noexcept {
    std::array<sim::CharacterId, sim::kMaxPlayers> preview_roster = active_roster_;
    preview_roster[0] = preview_char_;
    preview_state_ = sim::init_game_state(match_seed_, 2u, preview_roster, 0u, active_stage_, rules_);

    const sim::StageDef& st = rules_.stage(active_stage_);
    const sim::Fixed32 deck_mid = (st.floor_x_min + st.floor_x_max) / sim::Fixed32::from_int(2);
    const sim::Fixed32 min_x = st.floor_x_min + sim::Fixed32::one();
    const sim::Fixed32 max_x = st.floor_x_max - sim::Fixed32::one();
    const sim::Fixed32 p1_x = (min_x <= max_x) ? sim::clamp(deck_mid, min_x, max_x) : deck_mid;
    const sim::Fixed32 p2_x =
        (min_x <= max_x) ? sim::clamp(deck_mid + sim::Fixed32::from_ratio(22, 10), min_x, max_x) : deck_mid;

    const sim::MoveDef& mdef = rules_.move(preview_char_, preview_move_);

    sim::FighterState& p0 = preview_state_.fighters[0];
    p0.pos = sim::Vec2{p1_x, st.floor_y};
    p0.vel = sim::Vec2::zero();
    p0.knockback_vel = sim::Vec2::zero();
    p0.facing = 1;
    p0.grounded = (mdef.is_aerial != 0u) ? 0u : 1u;
    p0.active_move_id = static_cast<uint16_t>(preview_move_);
    p0.state_frame = (mdef.total_frames > 0u)
        ? std::min<uint16_t>(preview_frame_, mdef.total_frames)
        : preview_frame_;
    if (preview_move_ == sim::MoveId::Grab) {
        p0.action_state = sim::ActionState::Grab;
    } else if (preview_move_ == sim::MoveId::LedgeAttack) {
        p0.action_state = sim::ActionState::LedgeAttack;
    } else if (preview_move_ == sim::MoveId::None) {
        p0.action_state = sim::ActionState::Idle;
    } else {
        p0.action_state = sim::ActionState::Attack;
    }

    sim::FighterState& p1 = preview_state_.fighters[1];
    p1.pos = sim::Vec2{p2_x, st.floor_y};
    p1.vel = sim::Vec2::zero();
    p1.knockback_vel = sim::Vec2::zero();
    p1.facing = -1;
    p1.grounded = 1u;
    p1.action_state = sim::ActionState::Idle;
    p1.state_frame = 0u;
    p1.active_move_id = 0u;
}

void SessionController::reset_dummy(std::size_t dummy_slot, sim::Fixed32 reset_damage) {
    if (dummy_slot >= sim::kMaxPlayers || dummy_slot >= static_cast<std::size_t>(player_count_)) {
        return;
    }

    truncate_history_if_scrubbed();

    sim::release_ledge(current_state_, dummy_slot);
    sim::release_grab_pair(current_state_, dummy_slot, rules_);

    sim::FighterState& f = current_state_.fighters[dummy_slot];
    const sim::CharacterDef& def = rules_.character(f.character_id);
    const sim::StageDef& st = rules_.stage(static_cast<sim::StageId>(current_state_.stage.stage_id));
    const sim::Fixed32 clamped_dmg = sim::clamp(reset_damage, sim::Fixed32::zero(), sim::Fixed32::from_int(999));

    const sim::Fixed32 deck_mid = (st.floor_x_min + st.floor_x_max) / sim::Fixed32::from_int(2);
    const sim::Fixed32 min_x = st.floor_x_min + sim::Fixed32::one();
    const sim::Fixed32 max_x = st.floor_x_max - sim::Fixed32::one();
    const sim::Fixed32 spawn_x =
        (min_x <= max_x) ? sim::clamp(deck_mid + sim::Fixed32::from_ratio(3, 2), min_x, max_x) : deck_mid;

    f.pos = sim::Vec2{spawn_x, st.floor_y};
    f.vel = sim::Vec2::zero();
    f.knockback_vel = sim::Vec2::zero();
    f.damage = clamped_dmg;
    f.shield_hp = sim::kShieldMaxHp;
    f.prev_input = sim::PlayerInput{};
    f.state_frame = 0u;
    f.hitlag_frames = 0u;
    f.hitstun_frames = 0u;
    f.invuln_frames = 0u;
    f.ledge_cooldown = 0u;
    f.active_move_id = 0u;
    f.shieldstun_frames = 0u;
    f.grab_timer = 0u;
    f.action_state = sim::ActionState::Idle;
    f.facing = -1;
    f.jumps_remaining = def.max_jumps;
    f.grounded = 1u;
    f.active = 1u;
    f.grabbed_ledge = -1;
    f.hit_targets_mask = 0u;
    f.grab_partner = -1;
    f.drop_through_timer = 0u;
    f.fast_falling = 0u;
    f.smash_tap_x = 0u;
    f.smash_tap_y = 0u;
    f.helpless = 0u;
    f.tech_window = 0u;

    dummy_driver_.reset();
    dummy_calm_frames_ = 0u;

    if (history_count_ > 0u) {
        history_[(history_start_ + history_cursor_) % kRewindCapacity] = current_state_;
    }

    if (rollback_cfg_.enabled) {
        bank_active_peer_stats();
        rebuild_rollback_peers();
    }
}

void SessionController::truncate_history_if_scrubbed() noexcept {
    if (scrubbed_since_step_ && history_count_ > 0u) {
        history_count_ = history_cursor_ + 1u;
        scrubbed_since_step_ = false;
        dummy_driver_.reset();
    }
}

void SessionController::set_rules(const sim::SimRules& rules) {
    rules_ = rules;
    if (move_preview_active_) {
        rebuild_move_preview_state();
    }
    truncate_history_if_scrubbed();
    if (rollback_cfg_.enabled) {
        bank_active_peer_stats();
        rebuild_rollback_peers();
    }
}

void SessionController::set_rollback_config(const RollbackSimConfig& cfg) {
    RollbackSimConfig clamped = cfg;
    if (clamped.ping_rtt_ms > 240u) {
        clamped.ping_rtt_ms = 240u;
    }
    if (clamped.jitter_ms > 40u) {
        clamped.jitter_ms = 40u;
    }
    if (clamped.packet_drop_percent > 100u) {
        clamped.packet_drop_percent = 100u;
    }
    if (clamped.input_delay > 4u) {
        clamped.input_delay = 4u;
    }

    const bool was_enabled = rollback_cfg_.enabled;
    const uint32_t old_delay = rollback_cfg_.input_delay;
    rollback_cfg_ = clamped;

    if (!rollback_cfg_.enabled) {
        if (was_enabled) {
            bank_active_peer_stats();
            destroy_rollback_peers();
        }
        return;
    }

    // Live latency/jitter/drop changes mutate LoopbackNetwork directly without rebuilding peers.
    if (was_enabled && network_ != nullptr && peers_[0] != nullptr &&
        old_delay == rollback_cfg_.input_delay) {
        network_->set_one_way_latency_ms(rollback_cfg_.ping_rtt_ms / 2u);
        network_->set_jitter_ms(rollback_cfg_.jitter_ms);
        network_->set_packet_drop_percent(rollback_cfg_.packet_drop_percent);
        return;
    }

    if (was_enabled) {
        bank_active_peer_stats();
    }
    truncate_history_if_scrubbed();
    rebuild_rollback_peers();
}

void SessionController::trigger_rollback_spike(uint32_t hold_ticks) {
    if (network_ != nullptr) {
        network_->trigger_spike(hold_ticks);
    }
}

void SessionController::clear_rollback_stats() {
    accumulated_stats_ = net::RollbackStats{};
    truncate_history_if_scrubbed();
    if (rollback_cfg_.enabled) {
        rebuild_rollback_peers();
    }
}

net::RollbackStats SessionController::rollback_stats() const noexcept {
    net::RollbackStats out = accumulated_stats_;
    if (peers_[0] != nullptr) {
        merge_rollback_stats(out, peers_[0]->stats());
    }
    return out;
}

void SessionController::push_history(const sim::GameState& st) noexcept {
    if (history_count_ > 0u && history_cursor_ + 1u < history_count_) {
        history_count_ = history_cursor_ + 1u;
    }
    if (history_count_ < kRewindCapacity) {
        history_[(history_start_ + history_count_) % kRewindCapacity] = st;
        ++history_count_;
        history_cursor_ = history_count_ - 1u;
    } else {
        history_[history_start_] = st;
        history_start_ = (history_start_ + 1u) % kRewindCapacity;
        history_cursor_ = kRewindCapacity - 1u;
    }
}

const sim::GameState& SessionController::history_at(std::size_t offset) const noexcept {
    return history_[(history_start_ + offset) % kRewindCapacity];
}

void SessionController::bank_active_peer_stats() noexcept {
    if (peers_[0] != nullptr) {
        merge_rollback_stats(accumulated_stats_, peers_[0]->stats());
    }
}

void SessionController::destroy_rollback_peers() noexcept {
    for (std::size_t i = 0; i < sim::kMaxPlayers; ++i) {
        peers_[i].reset();
        transports_[i].reset();
    }
    network_.reset();
}

void SessionController::rebuild_rollback_peers() {
    destroy_rollback_peers();
    if (!rollback_cfg_.enabled) {
        return;
    }
    ++peer_rebuild_count_;

    net::NetworkSimConfig ncfg{};
    ncfg.seed = match_seed_ ^ (rollback_seed_counter_++ * 0x9E3779B9u);
    ncfg.one_way_latency_ms = rollback_cfg_.ping_rtt_ms / 2u;
    ncfg.jitter_ms = rollback_cfg_.jitter_ms;
    ncfg.packet_drop_percent = rollback_cfg_.packet_drop_percent;

    network_ = std::make_unique<net::LoopbackNetwork>(player_count_, ncfg);
    for (uint8_t p = 0u; p < player_count_; ++p) {
        transports_[p] = std::make_unique<net::LoopbackPeerTransport>(*network_, p);
        net::RollbackConfig rcfg{};
        rcfg.player_count = player_count_;
        rcfg.local_player = p;
        rcfg.input_delay = rollback_cfg_.input_delay;
        rcfg.max_rollback = net::kMaxRollbackFrames;
        peers_[p] = std::make_unique<net::RollbackSession>(
            current_state_, rcfg, transports_[p].get(), &rules_);
    }
}

void SessionController::step_forward_internal(
    const sim::FrameInputs& live_inputs,
    const DummyConfig& dummy_cfg,
    std::size_t dummy_slot) {
    if (scrubbed_since_step_) {
        truncate_history_if_scrubbed();
        if (rollback_cfg_.enabled) {
            bank_active_peer_stats();
            rebuild_rollback_peers();
        }
    }

    sim::FrameInputs inputs = live_inputs;

    if (!rollback_cfg_.enabled) {
        if (mode_ == SessionMode::TrainingLab && dummy_slot < static_cast<std::size_t>(player_count_)) {
            inputs.players[dummy_slot] =
                dummy_driver_.compute_input(current_state_, dummy_slot, dummy_cfg, rules_);
        }
        sim::step_frame(current_state_, inputs, rules_);

        // Apply local Training Lab damage overrides (suspended during Rollback Stress Mode).
        if (mode_ == SessionMode::TrainingLab &&
            dummy_slot < static_cast<std::size_t>(player_count_) &&
            current_state_.fighters[dummy_slot].active != 0u) {
            sim::FighterState& df = current_state_.fighters[dummy_slot];
            const int pct = std::clamp(dummy_cfg.reset_damage_percent, 0, 999);
            const sim::Fixed32 target_dmg = sim::Fixed32::from_int(pct);

            if (dummy_cfg.damage_mode == DummyDamageMode::Locked) {
                df.damage = target_dmg;
                dummy_calm_frames_ = 0u;
            } else if (dummy_cfg.damage_mode == DummyDamageMode::AutoReset) {
                const bool in_combo =
                    df.action_state == sim::ActionState::Hitlag ||
                    df.action_state == sim::ActionState::Hitstun ||
                    df.action_state == sim::ActionState::Grabbed;
                if (in_combo) {
                    dummy_calm_frames_ = 0u;
                } else {
                    ++dummy_calm_frames_;
                    if (dummy_calm_frames_ >= 45u) {
                        df.damage = target_dmg;
                        dummy_calm_frames_ = 0u;
                    }
                }
            } else {
                dummy_calm_frames_ = 0u;
            }
        }

        push_history(current_state_);
        return;
    }

    // Rollback Stress Mode: step all N real RollbackSession peers over LoopbackNetwork.
    if (network_ == nullptr || peers_[0] == nullptr) {
        rebuild_rollback_peers();
    }

    if (mode_ == SessionMode::TrainingLab &&
        dummy_slot < static_cast<std::size_t>(player_count_) &&
        peers_[dummy_slot] != nullptr) {
        inputs.players[dummy_slot] =
            dummy_driver_.compute_input(peers_[dummy_slot]->state(), dummy_slot, dummy_cfg, rules_);
    }

    for (uint8_t p = 0u; p < player_count_; ++p) {
        if (peers_[p] != nullptr) {
            (void)peers_[p]->advance_frame(inputs.players[p]);
        }
    }
    network_->advance_network_tick();
    for (uint8_t p = 0u; p < player_count_; ++p) {
        if (peers_[p] != nullptr) {
            peers_[p]->poll_and_resimulate();
        }
    }

    const uint32_t prev_frame = current_state_.frame;
    current_state_ = peers_[0]->state();
    if (history_count_ == 0u || current_state_.frame != prev_frame) {
        push_history(current_state_);
    }
}

bool SessionController::step_one_frame(
    const sim::FrameInputs& live_inputs,
    const DummyConfig& dummy_cfg,
    std::size_t dummy_slot) {
    if (move_preview_active_) {
        return false;
    }
    // If paused and viewing historical frames behind head, stepping forward walks history first
    // so scrubbing back and stepping +1f replays recorded frames cleanly; at head, steps live!
    if (history_count_ > 0u && history_cursor_ + 1u < history_count_) {
        ++history_cursor_;
        current_state_ = history_at(history_cursor_);
        scrubbed_since_step_ = (history_cursor_ + 1u < history_count_);
        return true;
    }
    step_forward_internal(live_inputs, dummy_cfg, dummy_slot);
    return true;
}

bool SessionController::step_back_one_frame() noexcept {
    if (move_preview_active_ || history_count_ <= 1u || history_cursor_ == 0u) {
        return false;
    }
    --history_cursor_;
    current_state_ = history_at(history_cursor_);
    scrubbed_since_step_ = true;
    return true;
}

bool SessionController::scrub_to_offset(std::size_t offset_from_oldest) noexcept {
    if (move_preview_active_ || history_count_ == 0u || offset_from_oldest >= history_count_) {
        return false;
    }
    history_cursor_ = offset_from_oldest;
    current_state_ = history_at(history_cursor_);
    scrubbed_since_step_ = (history_cursor_ + 1u < history_count_);
    return true;
}

void SessionController::advance_live_tick(
    const sim::FrameInputs& live_inputs,
    const DummyConfig& dummy_cfg,
    std::size_t dummy_slot) {
    if (paused_ || move_preview_active_) {
        return;
    }
    step_forward_internal(live_inputs, dummy_cfg, dummy_slot);
}

}  // namespace edgecase::app

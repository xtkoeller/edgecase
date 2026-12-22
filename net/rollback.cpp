#include "net/rollback.hpp"

#include "sim/sim.hpp"

#include <algorithm>

namespace edgecase::net {

namespace {

[[nodiscard]] constexpr uint32_t next_frame_after(uint32_t frame) noexcept {
    return (frame == kNoFrame) ? 0u : (frame + 1u);
}

[[nodiscard]] constexpr bool frame_gt(uint32_t a, uint32_t b) noexcept {
    if (a == kNoFrame) {
        return false;
    }
    if (b == kNoFrame) {
        return true;
    }
    return a > b;
}

}  // namespace

RollbackSession::RollbackSession(
    const sim::GameState& initial_state,
    const RollbackConfig& config,
    ITransport* transport,
    const sim::SimRules* rules) noexcept
    : current_state_(initial_state),
      config_(config),
      transport_(transport),
      rules_(rules != nullptr ? rules : &sim::default_rules()),
      local_frame_(initial_state.frame) {
    if (config_.player_count < 1u) {
        config_.player_count = 1u;
    } else if (config_.player_count > static_cast<uint8_t>(sim::kMaxPlayers)) {
        config_.player_count = static_cast<uint8_t>(sim::kMaxPlayers);
    }
    if (config_.local_player >= config_.player_count) {
        config_.local_player = 0u;
    }
    if (config_.input_delay > 4u) {
        config_.input_delay = 4u;
    }
    if (config_.max_rollback < 1u) {
        config_.max_rollback = 1u;
    } else if (config_.max_rollback > kMaxRollbackFrames) {
        config_.max_rollback = kMaxRollbackFrames;
    }

    confirmed_frame_.fill(kNoFrame);
    remote_ack_frame_.fill(kNoFrame);
    has_remote_frame_.fill(false);
    highest_remote_frame_.fill(0u);
    remote_reported_adv_.fill(0);

    snapshots_[local_frame_ % kSnapshotBufferSize] = SnapshotSlot{current_state_, true};

    if (local_frame_ > 0u) {
        last_synced_input_frame_ = local_frame_ - 1u;
        confirmed_checksums_[local_frame_ % kInputHistorySize] =
            ChecksumSlot{local_frame_, sim::checksum(current_state_), true};
    }

    // Pre-confirm neutral inputs for startup delay frames [local_frame .. local_frame + input_delay - 1].
    if (config_.input_delay > 0u) {
        for (uint8_t p = 0u; p < config_.player_count; ++p) {
            for (uint32_t d = 0u; d < config_.input_delay; ++d) {
                const uint32_t f = local_frame_ + d;
                InputSlot& slot = input_history_[p][f % kInputHistorySize];
                slot = InputSlot{};
                slot.frame = f;
                slot.confirmed_input = sim::PlayerInput{};
                slot.has_confirmed = true;
            }
            confirmed_frame_[p] = local_frame_ + config_.input_delay - 1u;
            remote_ack_frame_[p] = local_frame_ + config_.input_delay - 1u;
        }
    } else if (local_frame_ > 0u) {
        for (uint8_t p = 0u; p < config_.player_count; ++p) {
            confirmed_frame_[p] = local_frame_ - 1u;
            remote_ack_frame_[p] = local_frame_ - 1u;
        }
    }
}

uint32_t RollbackSession::last_synced_state_frame() const noexcept {
    if (last_synced_input_frame_ == kNoFrame) {
        return 0u;
    }
    return last_synced_input_frame_ + 1u;
}

bool RollbackSession::confirmed_checksum(uint32_t state_frame, uint64_t& out_hash) const noexcept {
    const ChecksumSlot& slot = confirmed_checksums_[state_frame % kInputHistorySize];
    if (slot.valid && slot.state_frame == state_frame) {
        out_hash = slot.hash;
        return true;
    }
    return false;
}

const sim::GameState* RollbackSession::confirmed_state(uint32_t state_frame) const noexcept {
    if (state_frame > last_synced_state_frame()) {
        return nullptr;
    }
    const SnapshotSlot& snap = snapshots_[state_frame % kSnapshotBufferSize];
    if (snap.valid && snap.state.frame == state_frame) {
        return &snap.state;
    }
    return nullptr;
}

int32_t RollbackSession::symmetric_frame_advantage() const noexcept {
    bool any = false;
    int32_t max_adv = 0;
    for (uint8_t p = 0u; p < config_.player_count; ++p) {
        if (p == config_.local_player || !has_remote_frame_[p]) {
            continue;
        }
        const int64_t raw_local =
            static_cast<int64_t>(local_frame_ + config_.input_delay) -
            static_cast<int64_t>(highest_remote_frame_[p]);
        const int64_t diff = raw_local - static_cast<int64_t>(remote_reported_adv_[p]);
        const int32_t sym = static_cast<int32_t>(std::clamp<int64_t>(diff / 2, -16, 16));
        if (!any || sym > max_adv) {
            max_adv = sym;
            any = true;
        }
    }
    return any ? max_adv : 0;
}

uint32_t RollbackSession::min_confirmed_input_frame() const noexcept {
    uint32_t result = kNoFrame;
    for (uint8_t p = 0u; p < config_.player_count; ++p) {
        if (confirmed_frame_[p] == kNoFrame) {
            return kNoFrame;
        }
        if (result == kNoFrame || confirmed_frame_[p] < result) {
            result = confirmed_frame_[p];
        }
    }
    return result;
}

void RollbackSession::record_remote_sync(
    uint8_t peer, uint32_t sync_state_frame, uint64_t sync_hash) noexcept {
    if (sync_state_frame == kNoFrame || peer >= config_.player_count) {
        return;
    }
    uint64_t local_hash = 0u;
    if (confirmed_checksum(sync_state_frame, local_hash)) {
        if (local_hash != sync_hash) {
            ++stats_.desync_count;
            if (stats_.first_desync_frame == kNoFrame || sync_state_frame < stats_.first_desync_frame) {
                stats_.first_desync_frame = sync_state_frame;
            }
        }
        return;
    }
    // If remote is ahead of our confirmed sync frame (within collision-free window),
    // cache for verification once we catch up.
    const uint32_t synced = last_synced_state_frame();
    if (sync_state_frame > synced &&
        (sync_state_frame - synced) < static_cast<uint32_t>(kPendingSyncSlots)) {
        auto& ring = pending_remote_sync_[peer];
        ring[sync_state_frame % kPendingSyncSlots] = ChecksumSlot{sync_state_frame, sync_hash, true};
    }
}

void RollbackSession::check_pending_remote_syncs(
    uint32_t confirmed_state_frame, uint64_t local_hash) noexcept {
    for (uint8_t p = 0u; p < config_.player_count; ++p) {
        if (p == config_.local_player) {
            continue;
        }
        ChecksumSlot& pend = pending_remote_sync_[p][confirmed_state_frame % kPendingSyncSlots];
        if (pend.valid && pend.state_frame == confirmed_state_frame) {
            if (pend.hash != local_hash) {
                ++stats_.desync_count;
                if (stats_.first_desync_frame == kNoFrame ||
                    confirmed_state_frame < stats_.first_desync_frame) {
                    stats_.first_desync_frame = confirmed_state_frame;
                }
            }
            pend.valid = false;
        }
    }
}

void RollbackSession::poll_remote_inputs() {
    if (transport_ == nullptr) {
        return;
    }

    InputPacket pkt{};
    while (transport_->poll_packet(pkt)) {
        ++stats_.packets_received;
        if (pkt.sender_player >= config_.player_count ||
            pkt.sender_player == config_.local_player) {
            continue;
        }
        const uint8_t p = pkt.sender_player;

        if (!has_remote_frame_[p] || pkt.latest_frame > highest_remote_frame_[p]) {
            highest_remote_frame_[p] = pkt.latest_frame;
            has_remote_frame_[p] = true;
        }
        remote_reported_adv_[p] = pkt.local_frame_advantage;

        if (frame_gt(pkt.ack_frame, remote_ack_frame_[p])) {
            remote_ack_frame_[p] = pkt.ack_frame;
        }

        const uint8_t count =
            pkt.count <= static_cast<uint8_t>(kRedundantInputCount)
                ? pkt.count
                : static_cast<uint8_t>(kRedundantInputCount);

        for (uint8_t k = 0u; k < count; ++k) {
            if (pkt.latest_frame < static_cast<uint32_t>(k)) {
                break;
            }
            const uint32_t f = pkt.latest_frame - static_cast<uint32_t>(k);

            // Guard against ring-buffer slot aliasing on already-synced or far-future frames.
            if (last_synced_input_frame_ != kNoFrame && f <= last_synced_input_frame_) {
                continue;
            }
            if (f >= local_frame_ + static_cast<uint32_t>(kInputHistorySize / 2u)) {
                continue;
            }

            InputSlot& slot = input_history_[p][f % kInputHistorySize];
            if (slot.frame == f && slot.has_confirmed) {
                continue;
            }

            const bool was_predicted = (slot.frame == f) && slot.simulated_with_prediction;
            const sim::PlayerInput prev_pred = slot.predicted_input;

            if (slot.frame != f) {
                slot = InputSlot{};
                slot.frame = f;
            }
            slot.confirmed_input = pkt.inputs[k];
            slot.has_confirmed = true;

            if (f < local_frame_ && was_predicted && !(prev_pred == pkt.inputs[k])) {
                if (earliest_mispredicted_frame_ == kNoFrame || f < earliest_mispredicted_frame_) {
                    earliest_mispredicted_frame_ = f;
                }
            }
        }

        // Advance contiguous confirmed frame for sender peer p.
        while (true) {
            const uint32_t next_f = next_frame_after(confirmed_frame_[p]);
            const InputSlot& s = input_history_[p][next_f % kInputHistorySize];
            if (s.frame == next_f && s.has_confirmed) {
                confirmed_frame_[p] = next_f;
            } else {
                break;
            }
        }

        record_remote_sync(p, pkt.sync_frame, pkt.sync_checksum);
    }
}

sim::PlayerInput RollbackSession::predict_input(uint8_t player, uint32_t frame) const noexcept {
    const uint32_t cf = confirmed_frame_[player];
    if (cf != kNoFrame && cf < frame) {
        const InputSlot& s = input_history_[player][cf % kInputHistorySize];
        if (s.frame == cf && s.has_confirmed) {
            return s.confirmed_input;
        }
    }
    return sim::PlayerInput{};
}

sim::FrameInputs RollbackSession::assemble_frame_inputs(uint32_t frame) noexcept {
    sim::FrameInputs fi{};
    for (uint8_t p = 0u; p < config_.player_count; ++p) {
        InputSlot& slot = input_history_[p][frame % kInputHistorySize];
        if (slot.frame == frame && slot.has_confirmed) {
            fi.players[p] = slot.confirmed_input;
            slot.simulated_with_prediction = false;
        } else {
            const sim::PlayerInput pred = predict_input(p, frame);
            if (slot.frame != frame) {
                slot = InputSlot{};
                slot.frame = frame;
            }
            slot.predicted_input = pred;
            slot.simulated_with_prediction = true;
            fi.players[p] = pred;
        }
    }
    return fi;
}

bool RollbackSession::apply_pending_rollback() {
    if (earliest_mispredicted_frame_ == kNoFrame) {
        return false;
    }
    if (earliest_mispredicted_frame_ >= local_frame_) {
        earliest_mispredicted_frame_ = kNoFrame;
        return false;
    }

    const uint32_t rollback_from = earliest_mispredicted_frame_;
    const uint32_t depth = local_frame_ - rollback_from;
    const SnapshotSlot& snap = snapshots_[rollback_from % kSnapshotBufferSize];
    if (!snap.valid || snap.state.frame != rollback_from) {
        earliest_mispredicted_frame_ = kNoFrame;
        return false;
    }

    current_state_ = snap.state;
    for (uint32_t f = rollback_from; f < local_frame_; ++f) {
        const sim::FrameInputs fi = assemble_frame_inputs(f);
        sim::step_frame(current_state_, fi, *rules_);
        snapshots_[(f + 1u) % kSnapshotBufferSize] = SnapshotSlot{current_state_, true};
    }

    ++stats_.rollback_count;
    stats_.frames_resimulated += depth;
    if (depth > stats_.max_rollback_depth) {
        stats_.max_rollback_depth = depth;
    }
    earliest_mispredicted_frame_ = kNoFrame;
    return true;
}

void RollbackSession::advance_confirmed_sync() {
    const uint32_t min_conf = min_confirmed_input_frame();
    if (min_conf == kNoFrame) {
        return;
    }

    while (true) {
        const uint32_t next_in_f = next_frame_after(last_synced_input_frame_);
        if (next_in_f > min_conf || next_in_f >= local_frame_) {
            break;
        }
        const uint32_t post_state_f = next_in_f + 1u;
        const SnapshotSlot& snap = snapshots_[post_state_f % kSnapshotBufferSize];
        if (!snap.valid || snap.state.frame != post_state_f) {
            break;
        }
        const uint64_t hash = sim::checksum(snap.state);
        confirmed_checksums_[post_state_f % kInputHistorySize] =
            ChecksumSlot{post_state_f, hash, true};
        last_synced_input_frame_ = next_in_f;
        check_pending_remote_syncs(post_state_f, hash);
    }
}

void RollbackSession::send_packet_to_peer(uint8_t dest_player) {
    if (transport_ == nullptr || dest_player == config_.local_player ||
        dest_player >= config_.player_count) {
        return;
    }
    const uint32_t latest_local = confirmed_frame_[config_.local_player];
    if (latest_local == kNoFrame) {
        return;
    }

    const uint32_t next_needed = next_frame_after(remote_ack_frame_[dest_player]);
    uint32_t end_frame = latest_local;
    if (next_needed <= latest_local &&
        (latest_local - next_needed) >= static_cast<uint32_t>(kRedundantInputCount)) {
        end_frame = next_needed + static_cast<uint32_t>(kRedundantInputCount) - 1u;
    }

    InputPacket pkt{};
    pkt.sender_player = config_.local_player;
    pkt.latest_frame = end_frame;
    pkt.ack_frame = confirmed_frame_[dest_player];

    const uint32_t sync_sf = last_synced_state_frame();
    uint64_t sync_hash = 0u;
    if (sync_sf > 0u && confirmed_checksum(sync_sf, sync_hash)) {
        pkt.sync_frame = sync_sf;
        pkt.sync_checksum = sync_hash;
    }

    uint8_t count = 0u;
    for (uint8_t k = 0u; k < static_cast<uint8_t>(kRedundantInputCount); ++k) {
        if (static_cast<uint32_t>(k) > end_frame) {
            break;
        }
        const uint32_t f = end_frame - static_cast<uint32_t>(k);
        const InputSlot& s = input_history_[config_.local_player][f % kInputHistorySize];
        if (s.frame != f || !s.has_confirmed) {
            break;
        }
        pkt.inputs[k] = s.confirmed_input;
        count = static_cast<uint8_t>(k + 1u);
    }
    if (count == 0u) {
        return;
    }
    pkt.count = count;
    if (has_remote_frame_[dest_player]) {
        const int64_t raw_adv =
            static_cast<int64_t>(local_frame_ + config_.input_delay) -
            static_cast<int64_t>(highest_remote_frame_[dest_player]);
        pkt.local_frame_advantage = static_cast<int8_t>(std::clamp<int64_t>(raw_adv, -127, 127));
    } else {
        pkt.local_frame_advantage = 0;
    }

    transport_->send_to_peer(dest_player, pkt);
    ++stats_.packets_sent;
}

void RollbackSession::send_keepalive() {
    for (uint8_t dest = 0u; dest < config_.player_count; ++dest) {
        if (dest != config_.local_player) {
            send_packet_to_peer(dest);
        }
    }
}

void RollbackSession::poll_and_resimulate() {
    poll_remote_inputs();
    apply_pending_rollback();
    advance_confirmed_sync();
}

StepStatus RollbackSession::advance_frame(const sim::PlayerInput& local_input) {
    poll_remote_inputs();
    apply_pending_rollback();
    advance_confirmed_sync();

    // Stall guard: never advance more than max_rollback frames past the oldest unconfirmed frame.
    const uint32_t min_conf = min_confirmed_input_frame();
    const uint32_t next_unconfirmed = next_frame_after(min_conf);
    if (local_frame_ >= next_unconfirmed &&
        (local_frame_ - next_unconfirmed) >= config_.max_rollback) {
        ++stats_.stall_frames;
        send_keepalive();
        return StepStatus::WaitingForPeers;
    }

    // Record local input with input_delay and send targeted per-peer redundant packets.
    const uint32_t target_frame = local_frame_ + config_.input_delay;
    InputSlot& local_slot = input_history_[config_.local_player][target_frame % kInputHistorySize];
    local_slot = InputSlot{};
    local_slot.frame = target_frame;
    local_slot.confirmed_input = local_input;
    local_slot.has_confirmed = true;
    confirmed_frame_[config_.local_player] = target_frame;

    for (uint8_t dest = 0u; dest < config_.player_count; ++dest) {
        if (dest != config_.local_player) {
            send_packet_to_peer(dest);
        }
    }

    // Snapshot pre-step state, step simulation, snapshot post-step state.
    snapshots_[local_frame_ % kSnapshotBufferSize] = SnapshotSlot{current_state_, true};
    const sim::FrameInputs fi = assemble_frame_inputs(local_frame_);
    sim::step_frame(current_state_, fi, *rules_);
    ++local_frame_;
    snapshots_[local_frame_ % kSnapshotBufferSize] = SnapshotSlot{current_state_, true};

    advance_confirmed_sync();
    return StepStatus::Advanced;
}

}  // namespace edgecase::net

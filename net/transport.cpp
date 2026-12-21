#include "net/transport.hpp"

#include <algorithm>

namespace edgecase::net {

namespace {

[[nodiscard]] uint32_t ms_to_ticks(uint32_t ms) noexcept {
    return static_cast<uint32_t>((static_cast<uint64_t>(ms) * 60u + 500u) / 1000u);
}

}  // namespace

LoopbackNetwork::LoopbackNetwork(uint8_t player_count, const NetworkSimConfig& config) noexcept
    : player_count_(player_count),
      config_(config),
      rng_(sim::Xorshift32::from_seed(config.seed)) {
    if (player_count_ < 1u) {
        player_count_ = 1u;
    } else if (player_count_ > static_cast<uint8_t>(sim::kMaxPlayers)) {
        player_count_ = static_cast<uint8_t>(sim::kMaxPlayers);
    }
}

void LoopbackNetwork::send(uint8_t src_player, uint8_t dest_player, const InputPacket& packet) {
    if (src_player >= player_count_ || dest_player >= player_count_) {
        return;
    }
    if (drop_outbound_[src_player]) {
        ++dropped_packets_;
        return;
    }
    if (config_.packet_drop_percent > 0u) {
        const uint32_t pct = config_.packet_drop_percent > 100u ? 100u : config_.packet_drop_percent;
        if (rng_.next_range(100u) < pct) {
            ++dropped_packets_;
            return;
        }
    }

    int64_t eff_ms = static_cast<int64_t>(config_.one_way_latency_ms);
    if (config_.jitter_ms > 0u) {
        const uint32_t span = (config_.jitter_ms * 2u) + 1u;
        const int64_t delta =
            static_cast<int64_t>(rng_.next_range(span)) - static_cast<int64_t>(config_.jitter_ms);
        eff_ms += delta;
        if (eff_ms < 0) {
            eff_ms = 0;
        }
    }

    const uint32_t base_delay = ms_to_ticks(static_cast<uint32_t>(eff_ms));
    uint32_t deliver_tick = current_tick_ + base_delay;

    // Periodic rotating forced-rollback spike burst: hold packets until the burst window closes.
    if (config_.forced_spike_period_ticks > 0u && config_.forced_spike_extra_frames > 0u) {
        const uint32_t cycle = current_tick_ / config_.forced_spike_period_ticks;
        const uint32_t phase = current_tick_ % config_.forced_spike_period_ticks;
        const uint8_t spiked_peer = static_cast<uint8_t>(cycle % player_count_);
        if (src_player == spiked_peer && phase < config_.forced_spike_extra_frames) {
            const uint32_t spike_end_tick =
                (cycle * config_.forced_spike_period_ticks) + config_.forced_spike_extra_frames;
            const uint32_t burst_deliver = spike_end_tick + base_delay;
            if (burst_deliver > deliver_tick) {
                deliver_tick = burst_deliver;
            }
        }
    }

    // One-shot manual spike burst: hold packets until manual_spike_end_tick_.
    if (current_tick_ < manual_spike_end_tick_) {
        const uint32_t burst_deliver = manual_spike_end_tick_ + base_delay;
        if (burst_deliver > deliver_tick) {
            deliver_tick = burst_deliver;
        }
    }

    InFlightPacket item{deliver_tick, next_seq_++, dest_player, packet};
    if (hold_outbound_[src_player]) {
        held_packets_[src_player].push_back(item);
        return;
    }

    if (deliver_tick <= current_tick_) {
        inbox_[dest_player].push_back(packet);
    } else {
        in_flight_.push_back(item);
    }
}

bool LoopbackNetwork::poll(uint8_t dest_player, InputPacket& out_packet) {
    if (dest_player >= player_count_ || inbox_[dest_player].empty()) {
        return false;
    }
    out_packet = inbox_[dest_player].front();
    inbox_[dest_player].pop_front();
    return true;
}

void LoopbackNetwork::advance_network_tick() {
    ++current_tick_;
    if (in_flight_.empty()) {
        return;
    }

    std::vector<InFlightPacket> due;
    std::vector<InFlightPacket> remaining;
    remaining.reserve(in_flight_.size());
    for (const auto& item : in_flight_) {
        if (item.deliver_tick <= current_tick_) {
            due.push_back(item);
        } else {
            remaining.push_back(item);
        }
    }
    in_flight_.swap(remaining);

    std::sort(due.begin(), due.end(), [](const InFlightPacket& a, const InFlightPacket& b) {
        if (a.deliver_tick != b.deliver_tick) {
            return a.deliver_tick < b.deliver_tick;
        }
        return a.seq < b.seq;
    });

    for (const auto& item : due) {
        inbox_[item.dest_player].push_back(item.packet);
    }
}

void LoopbackNetwork::set_drop_outbound(uint8_t src_player, bool drop) noexcept {
    if (src_player < sim::kMaxPlayers) {
        drop_outbound_[src_player] = drop;
    }
}

void LoopbackNetwork::set_hold_outbound(uint8_t src_player, bool hold) {
    if (src_player >= sim::kMaxPlayers) {
        return;
    }
    hold_outbound_[src_player] = hold;
    if (!hold && !held_packets_[src_player].empty()) {
        for (const auto& item : held_packets_[src_player]) {
            inbox_[item.dest_player].push_back(item.packet);
        }
        held_packets_[src_player].clear();
    }
}

void LoopbackNetwork::set_one_way_latency_ms(uint32_t ms) noexcept {
    config_.one_way_latency_ms = ms;
}

void LoopbackNetwork::set_jitter_ms(uint32_t ms) noexcept {
    config_.jitter_ms = ms;
}

void LoopbackNetwork::set_packet_drop_percent(uint32_t pct) noexcept {
    config_.packet_drop_percent = pct > 100u ? 100u : pct;
}

void LoopbackNetwork::trigger_spike(uint32_t hold_ticks) noexcept {
    const uint32_t target = current_tick_ + hold_ticks;
    if (target > manual_spike_end_tick_) {
        manual_spike_end_tick_ = target;
    }
}

}  // namespace edgecase::net

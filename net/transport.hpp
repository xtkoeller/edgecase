#pragma once

#include "sim/input.hpp"
#include "sim/rng.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <type_traits>
#include <vector>

namespace edgecase::net {

inline constexpr std::size_t kRedundantInputCount = 8;
inline constexpr uint32_t kNoFrame = 0xFFFFFFFFu;

struct InputPacket {
    uint64_t sync_checksum{0};
    uint32_t latest_frame{0};
    uint32_t ack_frame{kNoFrame};
    uint32_t sync_frame{kNoFrame};
    std::array<sim::PlayerInput, kRedundantInputCount> inputs{};
    uint8_t sender_player{0};
    uint8_t count{0};
    int8_t local_frame_advantage{0};
    uint8_t _pad{0};

    [[nodiscard]] constexpr bool operator==(const InputPacket&) const noexcept = default;
};

static_assert(sizeof(InputPacket) == 56);
static_assert(std::is_trivially_copyable_v<InputPacket>);
static_assert(std::is_standard_layout_v<InputPacket>);
static_assert(std::has_unique_object_representations_v<InputPacket>);

class ITransport {
public:
    virtual ~ITransport() = default;
    virtual void send_to_peer(uint8_t dest_player, const InputPacket& packet) = 0;
    virtual bool poll_packet(InputPacket& out_packet) = 0;
};

struct NetworkSimConfig {
    uint32_t seed{0x5A5A5A5Au};
    uint32_t one_way_latency_ms{40};
    uint32_t jitter_ms{15};
    uint32_t packet_drop_percent{0};
    uint32_t forced_spike_period_ticks{0};
    uint32_t forced_spike_extra_frames{0};
};

class LoopbackNetwork {
public:
    explicit LoopbackNetwork(uint8_t player_count, const NetworkSimConfig& config = {}) noexcept;

    void send(uint8_t src_player, uint8_t dest_player, const InputPacket& packet);
    bool poll(uint8_t dest_player, InputPacket& out_packet);
    void advance_network_tick();

    void set_drop_outbound(uint8_t src_player, bool drop) noexcept;
    void set_hold_outbound(uint8_t src_player, bool hold);

    void set_one_way_latency_ms(uint32_t ms) noexcept;
    void set_jitter_ms(uint32_t ms) noexcept;
    void set_packet_drop_percent(uint32_t pct) noexcept;
    void trigger_spike(uint32_t hold_ticks) noexcept;

    [[nodiscard]] uint32_t current_tick() const noexcept { return current_tick_; }
    [[nodiscard]] uint64_t dropped_packets() const noexcept { return dropped_packets_; }
    [[nodiscard]] std::size_t in_flight_count() const noexcept { return in_flight_.size(); }

private:
    struct InFlightPacket {
        uint32_t deliver_tick{0};
        uint64_t seq{0};
        uint8_t dest_player{0};
        InputPacket packet{};
    };

    uint8_t player_count_{2};
    NetworkSimConfig config_{};
    sim::Xorshift32 rng_{};
    uint32_t current_tick_{0};
    uint32_t manual_spike_end_tick_{0};
    uint64_t next_seq_{0};
    uint64_t dropped_packets_{0};
    std::array<bool, sim::kMaxPlayers> drop_outbound_{};
    std::array<bool, sim::kMaxPlayers> hold_outbound_{};
    std::vector<InFlightPacket> in_flight_{};
    std::array<std::vector<InFlightPacket>, sim::kMaxPlayers> held_packets_{};
    std::array<std::deque<InputPacket>, sim::kMaxPlayers> inbox_{};
};

class LoopbackPeerTransport final : public ITransport {
public:
    LoopbackPeerTransport(LoopbackNetwork& network, uint8_t peer_index) noexcept
        : network_(network), peer_index_(peer_index) {}

    void send_to_peer(uint8_t dest_player, const InputPacket& packet) override {
        network_.send(peer_index_, dest_player, packet);
    }

    bool poll_packet(InputPacket& out_packet) override {
        return network_.poll(peer_index_, out_packet);
    }

private:
    LoopbackNetwork& network_;
    uint8_t peer_index_{0};
};

}  // namespace edgecase::net

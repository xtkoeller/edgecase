#pragma once

#include "net/transport.hpp"
#include "sim/input.hpp"
#include "sim/rules.hpp"
#include "sim/state.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace edgecase::net {

inline constexpr std::size_t kSnapshotBufferSize = 16;
inline constexpr std::size_t kInputHistorySize = 64;
inline constexpr uint32_t kDefaultInputDelay = 2;
inline constexpr uint32_t kMaxRollbackFrames = 8;

struct RollbackConfig {
    uint8_t player_count{2};
    uint8_t local_player{0};
    uint32_t input_delay{kDefaultInputDelay};
    uint32_t max_rollback{kMaxRollbackFrames};
};

enum class StepStatus : uint8_t {
    Advanced = 0,
    WaitingForPeers = 1,
};

struct RollbackStats {
    uint64_t rollback_count{0};
    uint64_t frames_resimulated{0};
    uint32_t max_rollback_depth{0};
    uint64_t stall_frames{0};
    uint64_t packets_sent{0};
    uint64_t packets_received{0};
    uint64_t desync_count{0};
    uint32_t first_desync_frame{kNoFrame};
};

class RollbackSession {
public:
    RollbackSession(
        const sim::GameState& initial_state,
        const RollbackConfig& config,
        ITransport* transport,
        const sim::SimRules* rules = nullptr) noexcept;

    [[nodiscard]] StepStatus advance_frame(const sim::PlayerInput& local_input);
    void poll_and_resimulate();
    void send_keepalive();

    [[nodiscard]] const sim::GameState& state() const noexcept { return current_state_; }
    [[nodiscard]] uint32_t local_frame() const noexcept { return local_frame_; }
    [[nodiscard]] uint32_t last_synced_state_frame() const noexcept;
    [[nodiscard]] bool confirmed_checksum(uint32_t state_frame, uint64_t& out_hash) const noexcept;
    [[nodiscard]] const sim::GameState* confirmed_state(uint32_t state_frame) const noexcept;
    [[nodiscard]] int32_t symmetric_frame_advantage() const noexcept;
    [[nodiscard]] const RollbackStats& stats() const noexcept { return stats_; }
    [[nodiscard]] bool desync_detected() const noexcept { return stats_.desync_count > 0u; }

private:
    struct SnapshotSlot {
        sim::GameState state{};
        bool valid{false};
    };

    struct InputSlot {
        uint32_t frame{kNoFrame};
        sim::PlayerInput confirmed_input{};
        sim::PlayerInput predicted_input{};
        bool has_confirmed{false};
        bool simulated_with_prediction{false};
    };

    struct ChecksumSlot {
        uint32_t state_frame{kNoFrame};
        uint64_t hash{0};
        bool valid{false};
    };

    static constexpr std::size_t kPendingSyncSlots = 32;

    void poll_remote_inputs();
    bool apply_pending_rollback();
    void advance_confirmed_sync();
    void send_packet_to_peer(uint8_t dest_player);
    void record_remote_sync(uint8_t peer, uint32_t sync_state_frame, uint64_t sync_hash) noexcept;
    void check_pending_remote_syncs(uint32_t confirmed_state_frame, uint64_t local_hash) noexcept;
    [[nodiscard]] sim::PlayerInput predict_input(uint8_t player, uint32_t frame) const noexcept;
    [[nodiscard]] sim::FrameInputs assemble_frame_inputs(uint32_t frame) noexcept;
    [[nodiscard]] uint32_t min_confirmed_input_frame() const noexcept;

    sim::GameState current_state_{};
    RollbackConfig config_{};
    ITransport* transport_{nullptr};
    const sim::SimRules* rules_{nullptr};

    std::array<SnapshotSlot, kSnapshotBufferSize> snapshots_{};
    std::array<std::array<InputSlot, kInputHistorySize>, sim::kMaxPlayers> input_history_{};
    std::array<uint32_t, sim::kMaxPlayers> confirmed_frame_{};
    std::array<uint32_t, sim::kMaxPlayers> remote_ack_frame_{};
    std::array<bool, sim::kMaxPlayers> has_remote_frame_{};
    std::array<uint32_t, sim::kMaxPlayers> highest_remote_frame_{};
    std::array<int8_t, sim::kMaxPlayers> remote_reported_adv_{};
    std::array<ChecksumSlot, kInputHistorySize> confirmed_checksums_{};
    std::array<std::array<ChecksumSlot, kPendingSyncSlots>, sim::kMaxPlayers> pending_remote_sync_{};

    uint32_t local_frame_{0};
    uint32_t last_synced_input_frame_{kNoFrame};
    uint32_t earliest_mispredicted_frame_{kNoFrame};
    RollbackStats stats_{};
};

}  // namespace edgecase::net

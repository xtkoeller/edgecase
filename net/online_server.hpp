#pragma once

#include "net/protocol.hpp"
#include "net/udp_socket.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace edgecase::net {

struct OnlineServerConfig {
    uint16_t port{kDefaultServerPort};
    std::string bind_host{};
    std::string motd{"Edgecase Online Server"};
    uint32_t max_rooms{32u};
    uint32_t max_clients{256u};
    uint64_t client_timeout_ms{10000u};
    uint64_t post_match_relay_grace_ms{2000u};
};

class OnlineServer {
public:
    OnlineServer() = default;
    ~OnlineServer();

    OnlineServer(const OnlineServer&) = delete;
    OnlineServer& operator=(const OnlineServer&) = delete;

    [[nodiscard]] bool start(const OnlineServerConfig& cfg);
    void stop() noexcept;
    void poll_once(uint64_t now_ms);

    [[nodiscard]] bool is_running() const noexcept { return socket_.is_open(); }
    [[nodiscard]] uint16_t bound_port() const noexcept { return socket_.local_port(); }
    [[nodiscard]] std::size_t client_count() const noexcept { return clients_.size(); }
    [[nodiscard]] std::size_t room_count() const noexcept { return rooms_.size(); }

private:
    struct ClientRecord {
        uint32_t client_id{0u};
        uint64_t session_nonce{0u};
        uint64_t rules_checksum{0u};
        NetAddress addr{};
        std::string name{};
        uint32_t room_id{0u};
        uint64_t last_seen_ms{0u};
        uint16_t ping_ms{0u};
        uint32_t last_create_req_id{0u};
    };

    struct RoomMember {
        uint32_t client_id{0u};
        uint8_t slot_index{0u};
        uint8_t character_id{0u};
        uint8_t color_slot{0u};
        uint8_t ready{0u};
        uint8_t in_results{0u};
        bool acked_match_start{false};
    };

    struct RoomRecord {
        uint32_t room_id{0u};
        uint32_t revision{1u};
        uint32_t host_client_id{0u};
        std::string room_name{};
        uint64_t password_hash{0u};
        uint8_t stage_id{0u};
        uint8_t stocks{4u};
        uint8_t max_players{6u};
        uint8_t input_delay{2u};
        uint8_t in_match{0u};
        uint32_t match_id{0u};
        uint64_t rules_checksum{0u};
        std::vector<RoomMember> members{};
        MatchStartMsg active_match{};
        uint64_t match_start_last_retry_ms{0u};
        uint64_t match_start_deadline_ms{0u};
        uint64_t post_match_grace_until_ms{0u};
        uint64_t last_ping_broadcast_ms{0u};
        uint32_t last_start_req_id{0u};
    };

    ClientRecord* find_authenticated_client(uint32_t client_id, const NetAddress& src);
    void send_bytes(const NetAddress& dst, const std::vector<uint8_t>& bytes);
    void send_error(const NetAddress& dst, uint32_t req_id, ErrorCode code, std::string_view msg);
    [[nodiscard]] RoomSnapshotMsg build_room_snapshot(const RoomRecord& room, uint32_t req_id = 0u) const;
    void broadcast_room_snapshot(const RoomRecord& room, uint32_t req_id_for_sender = 0u, uint32_t sender_cid = 0u);
    [[nodiscard]] uint8_t pick_free_color_slot(const RoomRecord& room) const noexcept;
    void remove_client_from_room(uint32_t client_id, uint64_t now_ms, bool is_timeout);
    void handle_packet(const NetAddress& src, const uint8_t* data, std::size_t len, uint64_t now_ms);
    void handle_relay_input(const NetAddress& src, const uint8_t* data, std::size_t len, uint64_t now_ms);
    void tick_timeouts_and_retries(uint64_t now_ms);

    OnlineServerConfig cfg_{};
    UdpSocket socket_{};
    uint32_t next_client_id_{1u};
    uint32_t next_room_id_{1u};
    uint32_t seed_counter_{1u};
    std::unordered_map<uint32_t, ClientRecord> clients_{};
    std::unordered_map<uint32_t, RoomRecord> rooms_{};
};

}  // namespace edgecase::net

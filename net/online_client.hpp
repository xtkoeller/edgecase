#pragma once

#include "net/crypto.hpp"
#include "net/protocol.hpp"
#include "net/transport.hpp"
#include "net/udp_socket.hpp"

#include <array>
#include <cstdint>
#include <deque>
#include <string>
#include <string_view>
#include <vector>

namespace edgecase::net {

enum class OnlineClientState : uint8_t {
    Disconnected = 0,
    Connecting = 1,
    InBrowser = 2,
    InLobby = 3,
    InMatch = 4,
    PostMatch = 5,
};

struct LobbyChatEntry {
    uint32_t sender_client_id{0u};
    std::string sender_name{};
    std::string text{};
};

class OnlineClient {
public:
    OnlineClient();
    ~OnlineClient();

    OnlineClient(const OnlineClient&) = delete;
    OnlineClient& operator=(const OnlineClient&) = delete;

    [[nodiscard]] bool connect_guest(
        std::string_view server_addr,
        std::string_view player_name,
        uint64_t rules_checksum,
        uint64_t now_ms);
    [[nodiscard]] bool connect(
        std::string_view server_addr,
        std::string_view player_name,
        uint64_t rules_checksum,
        uint64_t now_ms) {
        return connect_guest(server_addr, player_name, rules_checksum, now_ms);
    }
    [[nodiscard]] bool connect_register(
        std::string_view server_addr,
        std::string_view username,
        std::string_view password,
        uint64_t rules_checksum,
        uint64_t now_ms);
    [[nodiscard]] bool connect_login(
        std::string_view server_addr,
        std::string_view username,
        std::string_view password,
        uint64_t rules_checksum,
        uint64_t now_ms);
    [[nodiscard]] bool connect_with_token(
        std::string_view server_addr,
        std::string_view username,
        const Bytes32& token,
        uint64_t rules_checksum,
        uint64_t now_ms);

    void disconnect() noexcept;
    void set_rules_checksum(uint64_t rules_checksum) noexcept { rules_checksum_ = rules_checksum; }

    void poll(uint64_t now_ms);

    void request_room_list(uint64_t now_ms);
    void request_leaderboard(uint64_t now_ms);
    void request_profile(std::string_view target_username, uint64_t now_ms);

    void create_room(
        std::string_view room_name,
        std::string_view password,
        uint8_t stage_id,
        uint8_t stocks,
        uint8_t max_players,
        uint8_t input_delay,
        bool ranked,
        bool hazards_enabled,
        uint8_t items_mode,
        bool ultimates_enabled,
        uint64_t now_ms);
    void create_room(
        std::string_view room_name,
        std::string_view password,
        uint8_t stage_id,
        uint8_t stocks,
        uint8_t max_players,
        uint8_t input_delay,
        bool ranked,
        bool hazards_enabled,
        uint8_t items_mode,
        uint64_t now_ms) {
        create_room(
            room_name, password, stage_id, stocks, max_players, input_delay,
            ranked, hazards_enabled, items_mode, !ranked, now_ms);
    }
    void create_room(
        std::string_view room_name,
        std::string_view password,
        uint8_t stage_id,
        uint8_t stocks,
        uint8_t max_players,
        uint8_t input_delay,
        bool ranked,
        bool hazards_enabled,
        uint64_t now_ms) {
        create_room(
            room_name, password, stage_id, stocks, max_players, input_delay,
            ranked, hazards_enabled, ranked ? 0u : 2u, !ranked, now_ms);
    }
    void create_room(
        std::string_view room_name,
        std::string_view password,
        uint8_t stage_id,
        uint8_t stocks,
        uint8_t max_players,
        uint8_t input_delay,
        bool ranked,
        uint64_t now_ms) {
        create_room(
            room_name, password, stage_id, stocks, max_players, input_delay,
            ranked, true, ranked ? 0u : 2u, !ranked, now_ms);
    }
    void create_room(
        std::string_view room_name,
        std::string_view password,
        uint8_t stage_id,
        uint8_t stocks,
        uint8_t max_players,
        uint8_t input_delay,
        uint64_t now_ms) {
        create_room(room_name, password, stage_id, stocks, max_players, input_delay, false, true, 2u, true, now_ms);
    }

    void join_room(uint32_t room_id, std::string_view password, uint64_t now_ms);
    void leave_room(uint64_t now_ms);
    void update_member(uint8_t character_id, uint8_t color_slot, bool ready, uint64_t now_ms);

    void update_room_settings(
        uint8_t stage_id,
        uint8_t stocks,
        uint8_t max_players,
        uint8_t input_delay,
        bool ranked,
        bool hazards_enabled,
        uint8_t items_mode,
        bool ultimates_enabled,
        uint64_t now_ms);
    void update_room_settings(
        uint8_t stage_id,
        uint8_t stocks,
        uint8_t max_players,
        uint8_t input_delay,
        bool ranked,
        bool hazards_enabled,
        uint8_t items_mode,
        uint64_t now_ms) {
        update_room_settings(
            stage_id, stocks, max_players, input_delay, ranked, hazards_enabled,
            items_mode, ranked ? false : (current_room_.ultimates_enabled != 0u), now_ms);
    }
    void update_room_settings(
        uint8_t stage_id,
        uint8_t stocks,
        uint8_t max_players,
        uint8_t input_delay,
        bool ranked,
        bool hazards_enabled,
        uint64_t now_ms) {
        update_room_settings(
            stage_id, stocks, max_players, input_delay, ranked, hazards_enabled,
            ranked ? 0u : current_room_.items_mode,
            ranked ? false : (current_room_.ultimates_enabled != 0u), now_ms);
    }
    void update_room_settings(
        uint8_t stage_id,
        uint8_t stocks,
        uint8_t max_players,
        uint8_t input_delay,
        bool ranked,
        uint64_t now_ms) {
        update_room_settings(
            stage_id, stocks, max_players, input_delay, ranked, current_room_.hazards_enabled != 0u,
            ranked ? 0u : current_room_.items_mode,
            ranked ? false : (current_room_.ultimates_enabled != 0u), now_ms);
    }
    void update_room_settings(
        uint8_t stage_id,
        uint8_t stocks,
        uint8_t max_players,
        uint8_t input_delay,
        uint64_t now_ms) {
        update_room_settings(
            stage_id, stocks, max_players, input_delay,
            current_room_.ranked != 0u, current_room_.hazards_enabled != 0u,
            current_room_.items_mode, current_room_.ultimates_enabled != 0u, now_ms);
    }

    void send_chat(std::string_view text, uint64_t now_ms);
    void request_start_match(uint64_t now_ms);
    void report_match_end(
        uint8_t winner_slot,
        uint32_t final_frame,
        uint64_t final_checksum,
        uint8_t player_count,
        const std::array<uint8_t, sim::kMaxPlayers>& placements,
        const std::array<uint8_t, sim::kMaxPlayers>& remaining_stocks,
        uint64_t now_ms);
    void report_match_end(
        uint8_t winner_slot,
        uint32_t final_frame,
        uint64_t final_checksum,
        uint64_t now_ms);
    void return_to_lobby(uint64_t now_ms);

    [[nodiscard]] OnlineClientState state() const noexcept { return state_; }
    [[nodiscard]] uint32_t client_id() const noexcept { return client_id_; }
    [[nodiscard]] bool is_guest() const noexcept { return is_guest_; }
    [[nodiscard]] uint32_t account_id() const noexcept { return account_id_; }
    [[nodiscard]] int32_t elo() const noexcept { return elo_; }
    [[nodiscard]] uint32_t wins() const noexcept { return wins_; }
    [[nodiscard]] uint32_t losses() const noexcept { return losses_; }
    [[nodiscard]] uint32_t draws() const noexcept { return draws_; }
    [[nodiscard]] uint32_t ping_ms() const noexcept { return ping_ms_; }
    [[nodiscard]] const std::string& motd() const noexcept { return motd_; }
    [[nodiscard]] const std::string& player_name() const noexcept { return player_name_; }
    [[nodiscard]] const std::string& server_address_text() const noexcept { return server_addr_text_; }
    [[nodiscard]] const std::string& last_error() const noexcept { return last_error_; }
    [[nodiscard]] ErrorCode last_error_code() const noexcept { return last_error_code_; }
    void clear_last_error() noexcept {
        last_error_.clear();
        last_error_code_ = ErrorCode::Ok;
    }

    [[nodiscard]] bool consume_issued_session_token(std::string& out_username, Bytes32& out_token);

    [[nodiscard]] const std::vector<RoomSummary>& rooms() const noexcept { return rooms_; }
    [[nodiscard]] const RoomSnapshotMsg& current_room() const noexcept { return current_room_; }
    [[nodiscard]] const std::deque<LobbyChatEntry>& chat_log() const noexcept { return chat_log_; }
    [[nodiscard]] const MatchStartMsg& active_match() const noexcept { return active_match_; }
    [[nodiscard]] uint8_t local_match_slot() const noexcept { return local_match_slot_; }
    [[nodiscard]] bool is_host() const noexcept {
        return client_id_ != 0u && current_room_.room_id != 0u && current_room_.host_client_id == client_id_;
    }

    [[nodiscard]] const std::vector<LeaderboardEntry>& leaderboard() const noexcept { return leaderboard_; }
    [[nodiscard]] uint32_t total_accounts() const noexcept { return total_accounts_; }
    [[nodiscard]] const ProfileRespMsg& profile() const noexcept { return profile_; }
    [[nodiscard]] const std::vector<RecentMatchSummary>& recent_matches() const noexcept {
        return profile_.recent_matches;
    }
    [[nodiscard]] const MatchRatedMsg* match_rated_for(uint32_t room_id, uint32_t match_id) const noexcept;

    [[nodiscard]] bool consume_match_start_event(MatchStartMsg& out);
    [[nodiscard]] bool consume_peer_disconnected_event(std::string& out_reason);
    [[nodiscard]] ITransport* relay_transport() noexcept { return &relay_transport_; }

private:
    class RelayTransport final : public ITransport {
    public:
        explicit RelayTransport(OnlineClient& owner) noexcept : owner_(owner) {}
        void send_to_peer(uint8_t dest_player, const InputPacket& packet) override;
        bool poll_packet(InputPacket& out_packet) override;

    private:
        OnlineClient& owner_;
    };

    struct PendingRequest {
        bool active{false};
        uint32_t req_id{0u};
        MsgType kind{MsgType::Hello};
        std::vector<uint8_t> bytes{};
        uint64_t last_sent_ms{0u};
        int retries_left{0};
    };

    [[nodiscard]] bool begin_connect_socket(
        std::string_view server_addr,
        uint64_t rules_checksum,
        uint64_t now_ms);
    void send_raw(const std::vector<uint8_t>& bytes);
    void send_reliable(uint32_t req_id, MsgType kind, std::vector<uint8_t> bytes, uint64_t now_ms);
    void clear_pending_if(uint32_t req_id) noexcept;
    void handle_packet(const uint8_t* data, std::size_t len, uint64_t now_ms);
    void update_rtt(uint32_t echoed_client_time_ms, uint64_t now_ms) noexcept;

    UdpSocket socket_{};
    NetAddress server_addr_{};
    std::string server_addr_text_{};
    std::string player_name_{"Player"};
    uint64_t session_nonce_{0u};
    uint64_t rules_checksum_{0u};

    OnlineClientState state_{OnlineClientState::Disconnected};
    uint32_t client_id_{0u};
    bool is_guest_{true};
    uint32_t account_id_{0u};
    int32_t elo_{1000};
    uint32_t wins_{0u};
    uint32_t losses_{0u};
    uint32_t draws_{0u};

    bool has_issued_token_{false};
    std::string issued_token_username_{};
    Bytes32 issued_session_token_{};

    std::string pending_login_username_{};
    std::string pending_login_password_{};

    uint32_t next_req_id_{1u};
    uint32_t ping_ms_{0u};
    bool has_rtt_{false};
    std::string motd_{};
    std::string last_error_{};
    ErrorCode last_error_code_{ErrorCode::Ok};

    PendingRequest pending_{};
    bool pending_match_end_{false};
    MatchEndReqMsg pending_match_end_msg_{};
    uint64_t pending_match_end_sent_ms_{0u};
    int pending_match_end_retries_{0};

    bool pending_return_lobby_{false};
    ReturnToLobbyReqMsg pending_return_lobby_msg_{};
    uint64_t pending_return_lobby_sent_ms_{0u};
    int pending_return_lobby_retries_{0};

    uint64_t last_heartbeat_ms_{0u};
    uint64_t last_server_rx_ms_{0u};

    std::vector<RoomSummary> rooms_{};
    RoomSnapshotMsg current_room_{};
    uint32_t last_room_revision_{0u};
    std::deque<LobbyChatEntry> chat_log_{};

    std::vector<LeaderboardEntry> leaderboard_{};
    uint32_t total_accounts_{0u};
    ProfileRespMsg profile_{};

    MatchStartMsg active_match_{};
    uint32_t last_started_match_id_{0u};
    uint8_t local_match_slot_{0u};
    bool has_match_start_event_{false};
    bool has_peer_disconnected_event_{false};
    std::string peer_disconnected_reason_{};

    bool has_match_rated_{false};
    MatchRatedMsg last_match_rated_{};

    std::deque<InputPacket> incoming_relay_{};
    RelayTransport relay_transport_;
};

}  // namespace edgecase::net

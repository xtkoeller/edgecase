#pragma once

#include "net/crypto.hpp"
#include "net/transport.hpp"
#include "sim/input.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace edgecase::net {

inline constexpr uint8_t kProtocolVersion = 12u;
inline constexpr std::size_t kHeaderBytes = 8u;
inline constexpr std::size_t kMaxDatagramBytes = 1200u;
inline constexpr std::size_t kMaxPlayerNameLen = 20u;
inline constexpr std::size_t kMaxRoomNameLen = 28u;
inline constexpr std::size_t kMaxChatTextLen = 96u;
inline constexpr std::size_t kMaxMotdLen = 64u;
inline constexpr std::size_t kMaxErrorMsgLen = 96u;
inline constexpr std::size_t kMaxRoomsPerList = 16u;
inline constexpr std::size_t kMaxLeaderboardEntries = 16u;
inline constexpr std::size_t kMaxRecentMatches = 10u;
inline constexpr uint8_t kDrawWinnerSlot = 0xFFu;

enum class MsgType : uint8_t {
    Ping = 1,
    Pong = 2,
    Hello = 3,
    Welcome = 4,
    Heartbeat = 5,
    HeartbeatAck = 6,
    ListRoomsReq = 7,
    RoomListResp = 8,
    CreateRoomReq = 9,
    JoinRoomReq = 10,
    LeaveRoomReq = 11,
    RoomLeftAck = 12,
    LobbyMemberUpdateReq = 13,
    RoomSettingsReq = 14,
    LobbyChatReq = 15,
    LobbyChatMsg = 16,
    StartMatchReq = 17,
    MatchStart = 18,
    MatchStartAck = 19,
    RelayInput = 20,
    PeerDisconnected = 21,
    MatchEndReq = 22,
    ReturnToLobbyReq = 23,
    RoomSnapshot = 24,
    ErrorResp = 25,
    AuthRegisterReq = 26,
    AuthChallengeReq = 27,
    AuthChallengeResp = 28,
    AuthLoginReq = 29,
    AuthTokenLoginReq = 30,
    AuthResultResp = 31,
    MatchRated = 32,
    LeaderboardReq = 33,
    LeaderboardResp = 34,
    ProfileReq = 35,
    ProfileResp = 36,
};

enum class ErrorCode : uint8_t {
    Ok = 0,
    InvalidRequest = 1,
    RoomNotFound = 2,
    RoomFull = 3,
    RoomInMatch = 4,
    WrongPassword = 5,
    RulesMismatch = 6,
    NotHost = 7,
    NotReady = 8,
    ServerFull = 9,
    ProtocolMismatch = 10,
    AccountRequired = 11,
    AuthFailed = 12,
    UsernameTaken = 13,
    InvalidUsername = 14,
};

struct PingMsg {
    uint32_t nonce{0u};
    uint32_t client_time_ms{0u};
};

struct PongMsg {
    uint32_t nonce{0u};
    uint32_t client_time_ms{0u};
    uint8_t server_protocol{kProtocolVersion};
};

struct HelloMsg {
    uint32_t req_id{0u};
    uint64_t session_nonce{0u};
    uint64_t rules_checksum{0u};
    std::string player_name{};
};

struct WelcomeMsg {
    uint32_t req_id{0u};
    uint32_t client_id{0u};
    std::string motd{};
};

struct HeartbeatMsg {
    uint32_t client_id{0u};
    uint32_t room_id{0u};
    uint32_t client_time_ms{0u};
    uint32_t last_seen_revision{0u};
    uint16_t measured_ping_ms{0u};
};

struct HeartbeatAckMsg {
    uint32_t client_time_ms{0u};
};

struct ListRoomsReqMsg {
    uint32_t client_id{0u};
    uint32_t req_id{0u};
};

struct RoomSummary {
    uint32_t room_id{0u};
    std::string room_name{};
    std::string host_name{};
    uint8_t stage_id{0u};
    uint8_t stocks{4u};
    uint8_t player_count{0u};
    uint8_t max_players{6u};
    uint8_t in_match{0u};
    uint8_t has_password{0u};
    uint64_t rules_checksum{0u};
    uint8_t ranked{0u};
    uint8_t hazards_enabled{1u};
    uint8_t items_mode{2u};
    uint8_t ultimates_enabled{1u};
};

struct RoomListRespMsg {
    uint32_t req_id{0u};
    std::vector<RoomSummary> rooms{};
};

struct CreateRoomReqMsg {
    uint32_t client_id{0u};
    uint32_t req_id{0u};
    std::string room_name{};
    uint64_t password_hash{0u};
    uint8_t stage_id{0u};
    uint8_t stocks{4u};
    uint8_t max_players{6u};
    uint8_t input_delay{2u};
    uint64_t rules_checksum{0u};
    uint8_t ranked{0u};
    uint8_t hazards_enabled{1u};
    uint8_t items_mode{2u};
    uint8_t ultimates_enabled{1u};
};

struct JoinRoomReqMsg {
    uint32_t client_id{0u};
    uint32_t req_id{0u};
    uint32_t room_id{0u};
    uint64_t password_hash{0u};
    uint64_t rules_checksum{0u};
};

struct LeaveRoomReqMsg {
    uint32_t client_id{0u};
    uint32_t req_id{0u};
    uint32_t room_id{0u};
};

struct RoomLeftAckMsg {
    uint32_t req_id{0u};
    uint32_t room_id{0u};
};

struct LobbyMemberUpdateReqMsg {
    uint32_t client_id{0u};
    uint32_t room_id{0u};
    uint8_t character_id{0u};
    uint8_t color_slot{0u};
    uint8_t ready{0u};
};

struct RoomSettingsReqMsg {
    uint32_t client_id{0u};
    uint32_t room_id{0u};
    uint8_t stage_id{0u};
    uint8_t stocks{4u};
    uint8_t max_players{6u};
    uint8_t input_delay{2u};
    uint8_t ranked{0u};
    uint8_t hazards_enabled{1u};
    uint8_t items_mode{2u};
    uint8_t ultimates_enabled{1u};
};

struct LobbyChatReqMsg {
    uint32_t client_id{0u};
    uint32_t room_id{0u};
    std::string text{};
};

struct LobbyChatBroadcastMsg {
    uint32_t room_id{0u};
    uint32_t sender_client_id{0u};
    std::string sender_name{};
    std::string text{};
};

struct StartMatchReqMsg {
    uint32_t client_id{0u};
    uint32_t req_id{0u};
    uint32_t room_id{0u};
};

struct MatchStartSlot {
    uint32_t client_id{0u};
    uint8_t slot_index{0u};
    uint8_t character_id{0u};
    uint8_t color_slot{0u};
    std::string name{};
};

struct MatchStartMsg {
    uint32_t room_id{0u};
    uint32_t match_id{0u};
    uint32_t match_seed{0u};
    uint8_t stage_id{0u};
    uint8_t stocks{4u};
    uint8_t input_delay{2u};
    uint64_t rules_checksum{0u};
    std::vector<MatchStartSlot> slots{};
    uint8_t ranked{0u};
    uint8_t hazards_enabled{1u};
    uint8_t items_mode{2u};
    uint8_t ultimates_enabled{1u};
};

struct MatchStartAckMsg {
    uint32_t client_id{0u};
    uint32_t room_id{0u};
    uint32_t match_id{0u};
};

struct RelayInputMsg {
    uint32_t room_id{0u};
    uint32_t match_id{0u};
    uint32_t sender_client_id{0u};
    uint8_t dest_slot{0u};
    InputPacket packet{};
};

struct PeerDisconnectedMsg {
    uint32_t room_id{0u};
    uint32_t match_id{0u};
    uint8_t slot_index{0u};
    std::string player_name{};
};

struct MatchEndReqMsg {
    uint32_t client_id{0u};
    uint32_t room_id{0u};
    uint32_t match_id{0u};
    uint8_t winner_slot{kDrawWinnerSlot};
    uint32_t final_frame{0u};
    uint64_t final_checksum{0u};
    uint8_t player_count{0u};
    std::array<uint8_t, sim::kMaxPlayers> placements{};
    std::array<uint8_t, sim::kMaxPlayers> remaining_stocks{};
};

struct ReturnToLobbyReqMsg {
    uint32_t client_id{0u};
    uint32_t room_id{0u};
    uint32_t match_id{0u};
};

struct LobbyMemberInfo {
    uint32_t client_id{0u};
    uint8_t slot_index{0u};
    uint8_t character_id{0u};
    uint8_t color_slot{0u};
    uint8_t ready{0u};
    uint8_t in_results{0u};
    uint16_t ping_ms{0u};
    std::string name{};
    uint32_t account_id{0u};
    int32_t elo{1000};
    uint8_t is_guest{1u};
};

struct RoomSnapshotMsg {
    uint32_t req_id{0u};
    uint32_t revision{0u};
    uint32_t room_id{0u};
    uint32_t host_client_id{0u};
    std::string room_name{};
    uint8_t stage_id{0u};
    uint8_t stocks{4u};
    uint8_t max_players{6u};
    uint8_t input_delay{2u};
    uint8_t in_match{0u};
    uint8_t has_password{0u};
    uint32_t match_id{0u};
    uint64_t rules_checksum{0u};
    std::vector<LobbyMemberInfo> members{};
    uint8_t ranked{0u};
    uint8_t hazards_enabled{1u};
    uint8_t items_mode{2u};
    uint8_t ultimates_enabled{1u};
};

struct ErrorRespMsg {
    uint32_t req_id{0u};
    ErrorCode code{ErrorCode::InvalidRequest};
    std::string message{};
};

struct AuthRegisterReqMsg {
    uint32_t req_id{0u};
    std::string username{};
    Bytes16 salt{};
    Bytes32 verifier{};
    uint64_t rules_checksum{0u};
};

struct AuthChallengeReqMsg {
    uint32_t req_id{0u};
    std::string username{};
};

struct AuthChallengeRespMsg {
    uint32_t req_id{0u};
    uint8_t found{0u};
    Bytes16 salt{};
    Bytes16 nonce{};
    std::string error_msg{};
};

struct AuthLoginReqMsg {
    uint32_t req_id{0u};
    std::string username{};
    Bytes32 proof{};
    uint64_t rules_checksum{0u};
};

struct AuthTokenLoginReqMsg {
    uint32_t req_id{0u};
    std::string username{};
    Bytes32 token{};
    uint64_t rules_checksum{0u};
};

struct AuthResultRespMsg {
    uint32_t req_id{0u};
    uint8_t ok{0u};
    ErrorCode error_code{ErrorCode::Ok};
    uint32_t client_id{0u};
    uint32_t account_id{0u};
    int32_t elo{1000};
    uint32_t wins{0u};
    uint32_t losses{0u};
    uint32_t draws{0u};
    uint8_t is_guest{1u};
    std::string username{};
    uint8_t has_token{0u};
    Bytes32 session_token{};
    std::string motd{};
    std::string error_msg{};
};

struct MatchRatedSlot {
    uint8_t slot_index{0u};
    uint32_t account_id{0u};
    int32_t elo_before{1000};
    int32_t elo_after{1000};
    int16_t elo_delta{0};
};

struct MatchRatedMsg {
    uint32_t room_id{0u};
    uint32_t match_id{0u};
    uint8_t ranked{0u};
    uint8_t consensus_ok{0u};
    uint8_t slot_count{0u};
    std::array<MatchRatedSlot, sim::kMaxPlayers> slots{};
};

struct LeaderboardReqMsg {
    uint32_t client_id{0u};
    uint32_t req_id{0u};
};

struct LeaderboardEntry {
    uint16_t rank{0u};
    std::string username{};
    int32_t elo{1000};
    uint32_t wins{0u};
    uint32_t losses{0u};
    uint32_t draws{0u};
    uint8_t favorite_char{0u};
};

struct LeaderboardRespMsg {
    uint32_t req_id{0u};
    uint32_t total_accounts{0u};
    std::vector<LeaderboardEntry> entries{};
};

struct ProfileReqMsg {
    uint32_t client_id{0u};
    uint32_t req_id{0u};
    std::string target_username{};
};

struct RecentMatchSummary {
    uint32_t match_seq{0u};
    uint8_t stage_id{0u};
    uint8_t player_count{0u};
    uint8_t ranked{0u};
    uint8_t placement{1u};
    uint8_t character_id{0u};
    int16_t elo_delta{0};
    std::string winner_name{};
};

struct ProfileRespMsg {
    uint32_t req_id{0u};
    uint8_t found{0u};
    std::string username{};
    int32_t elo{1000};
    uint32_t rank{0u};
    uint32_t wins{0u};
    uint32_t losses{0u};
    uint32_t draws{0u};
    uint8_t favorite_char{0u};
    std::vector<RecentMatchSummary> recent_matches{};
};

[[nodiscard]] std::string sanitize_wire_text(std::string_view text, std::size_t max_len);
[[nodiscard]] uint64_t hash_room_password(std::string_view pass) noexcept;
[[nodiscard]] bool peek_header_any_version(
    const uint8_t* data,
    std::size_t len,
    uint8_t& out_version,
    MsgType& out_type) noexcept;
[[nodiscard]] bool peek_header(const uint8_t* data, std::size_t len, MsgType& out_type) noexcept;

[[nodiscard]] std::vector<uint8_t> encode_ping(const PingMsg& m);
[[nodiscard]] bool decode_ping(const uint8_t* data, std::size_t len, PingMsg& out);

[[nodiscard]] std::vector<uint8_t> encode_pong(const PongMsg& m);
[[nodiscard]] bool decode_pong(const uint8_t* data, std::size_t len, PongMsg& out);

[[nodiscard]] std::vector<uint8_t> encode_hello(const HelloMsg& m);
[[nodiscard]] bool decode_hello(const uint8_t* data, std::size_t len, HelloMsg& out);

[[nodiscard]] std::vector<uint8_t> encode_welcome(const WelcomeMsg& m);
[[nodiscard]] bool decode_welcome(const uint8_t* data, std::size_t len, WelcomeMsg& out);

[[nodiscard]] std::vector<uint8_t> encode_heartbeat(const HeartbeatMsg& m);
[[nodiscard]] bool decode_heartbeat(const uint8_t* data, std::size_t len, HeartbeatMsg& out);

[[nodiscard]] std::vector<uint8_t> encode_heartbeat_ack(const HeartbeatAckMsg& m);
[[nodiscard]] bool decode_heartbeat_ack(const uint8_t* data, std::size_t len, HeartbeatAckMsg& out);

[[nodiscard]] std::vector<uint8_t> encode_list_rooms_req(const ListRoomsReqMsg& m);
[[nodiscard]] bool decode_list_rooms_req(const uint8_t* data, std::size_t len, ListRoomsReqMsg& out);

[[nodiscard]] std::vector<uint8_t> encode_room_list_resp(const RoomListRespMsg& m);
[[nodiscard]] bool decode_room_list_resp(const uint8_t* data, std::size_t len, RoomListRespMsg& out);

[[nodiscard]] std::vector<uint8_t> encode_create_room_req(const CreateRoomReqMsg& m);
[[nodiscard]] bool decode_create_room_req(const uint8_t* data, std::size_t len, CreateRoomReqMsg& out);

[[nodiscard]] std::vector<uint8_t> encode_join_room_req(const JoinRoomReqMsg& m);
[[nodiscard]] bool decode_join_room_req(const uint8_t* data, std::size_t len, JoinRoomReqMsg& out);

[[nodiscard]] std::vector<uint8_t> encode_leave_room_req(const LeaveRoomReqMsg& m);
[[nodiscard]] bool decode_leave_room_req(const uint8_t* data, std::size_t len, LeaveRoomReqMsg& out);

[[nodiscard]] std::vector<uint8_t> encode_room_left_ack(const RoomLeftAckMsg& m);
[[nodiscard]] bool decode_room_left_ack(const uint8_t* data, std::size_t len, RoomLeftAckMsg& out);

[[nodiscard]] std::vector<uint8_t> encode_lobby_member_update_req(const LobbyMemberUpdateReqMsg& m);
[[nodiscard]] bool decode_lobby_member_update_req(const uint8_t* data, std::size_t len, LobbyMemberUpdateReqMsg& out);

[[nodiscard]] std::vector<uint8_t> encode_room_settings_req(const RoomSettingsReqMsg& m);
[[nodiscard]] bool decode_room_settings_req(const uint8_t* data, std::size_t len, RoomSettingsReqMsg& out);

[[nodiscard]] std::vector<uint8_t> encode_lobby_chat_req(const LobbyChatReqMsg& m);
[[nodiscard]] bool decode_lobby_chat_req(const uint8_t* data, std::size_t len, LobbyChatReqMsg& out);

[[nodiscard]] std::vector<uint8_t> encode_lobby_chat_msg(const LobbyChatBroadcastMsg& m);
[[nodiscard]] bool decode_lobby_chat_msg(const uint8_t* data, std::size_t len, LobbyChatBroadcastMsg& out);

[[nodiscard]] std::vector<uint8_t> encode_start_match_req(const StartMatchReqMsg& m);
[[nodiscard]] bool decode_start_match_req(const uint8_t* data, std::size_t len, StartMatchReqMsg& out);

[[nodiscard]] std::vector<uint8_t> encode_match_start(const MatchStartMsg& m);
[[nodiscard]] bool decode_match_start(const uint8_t* data, std::size_t len, MatchStartMsg& out);

[[nodiscard]] std::vector<uint8_t> encode_match_start_ack(const MatchStartAckMsg& m);
[[nodiscard]] bool decode_match_start_ack(const uint8_t* data, std::size_t len, MatchStartAckMsg& out);

[[nodiscard]] std::vector<uint8_t> encode_relay_input(const RelayInputMsg& m);
[[nodiscard]] std::size_t encode_relay_input_into(const RelayInputMsg& m, uint8_t* dst, std::size_t cap) noexcept;
[[nodiscard]] bool decode_relay_input(const uint8_t* data, std::size_t len, RelayInputMsg& out);

[[nodiscard]] std::vector<uint8_t> encode_peer_disconnected(const PeerDisconnectedMsg& m);
[[nodiscard]] bool decode_peer_disconnected(const uint8_t* data, std::size_t len, PeerDisconnectedMsg& out);

[[nodiscard]] std::vector<uint8_t> encode_match_end_req(const MatchEndReqMsg& m);
[[nodiscard]] bool decode_match_end_req(const uint8_t* data, std::size_t len, MatchEndReqMsg& out);

[[nodiscard]] std::vector<uint8_t> encode_return_to_lobby_req(const ReturnToLobbyReqMsg& m);
[[nodiscard]] bool decode_return_to_lobby_req(const uint8_t* data, std::size_t len, ReturnToLobbyReqMsg& out);

[[nodiscard]] std::vector<uint8_t> encode_room_snapshot(const RoomSnapshotMsg& m);
[[nodiscard]] bool decode_room_snapshot(const uint8_t* data, std::size_t len, RoomSnapshotMsg& out);

[[nodiscard]] std::vector<uint8_t> encode_error_resp(
    const ErrorRespMsg& m,
    uint8_t header_version = kProtocolVersion);
[[nodiscard]] bool decode_error_resp(const uint8_t* data, std::size_t len, ErrorRespMsg& out);

[[nodiscard]] std::vector<uint8_t> encode_auth_register_req(const AuthRegisterReqMsg& m);
[[nodiscard]] bool decode_auth_register_req(const uint8_t* data, std::size_t len, AuthRegisterReqMsg& out);

[[nodiscard]] std::vector<uint8_t> encode_auth_challenge_req(const AuthChallengeReqMsg& m);
[[nodiscard]] bool decode_auth_challenge_req(const uint8_t* data, std::size_t len, AuthChallengeReqMsg& out);

[[nodiscard]] std::vector<uint8_t> encode_auth_challenge_resp(const AuthChallengeRespMsg& m);
[[nodiscard]] bool decode_auth_challenge_resp(const uint8_t* data, std::size_t len, AuthChallengeRespMsg& out);

[[nodiscard]] std::vector<uint8_t> encode_auth_login_req(const AuthLoginReqMsg& m);
[[nodiscard]] bool decode_auth_login_req(const uint8_t* data, std::size_t len, AuthLoginReqMsg& out);

[[nodiscard]] std::vector<uint8_t> encode_auth_token_login_req(const AuthTokenLoginReqMsg& m);
[[nodiscard]] bool decode_auth_token_login_req(const uint8_t* data, std::size_t len, AuthTokenLoginReqMsg& out);

[[nodiscard]] std::vector<uint8_t> encode_auth_result_resp(const AuthResultRespMsg& m);
[[nodiscard]] bool decode_auth_result_resp(const uint8_t* data, std::size_t len, AuthResultRespMsg& out);

[[nodiscard]] std::vector<uint8_t> encode_match_rated(const MatchRatedMsg& m);
[[nodiscard]] bool decode_match_rated(const uint8_t* data, std::size_t len, MatchRatedMsg& out);

[[nodiscard]] std::vector<uint8_t> encode_leaderboard_req(const LeaderboardReqMsg& m);
[[nodiscard]] bool decode_leaderboard_req(const uint8_t* data, std::size_t len, LeaderboardReqMsg& out);

[[nodiscard]] std::vector<uint8_t> encode_leaderboard_resp(const LeaderboardRespMsg& m);
[[nodiscard]] bool decode_leaderboard_resp(const uint8_t* data, std::size_t len, LeaderboardRespMsg& out);

[[nodiscard]] std::vector<uint8_t> encode_profile_req(const ProfileReqMsg& m);
[[nodiscard]] bool decode_profile_req(const uint8_t* data, std::size_t len, ProfileReqMsg& out);

[[nodiscard]] std::vector<uint8_t> encode_profile_resp(const ProfileRespMsg& m);
[[nodiscard]] bool decode_profile_resp(const uint8_t* data, std::size_t len, ProfileRespMsg& out);

}  // namespace edgecase::net

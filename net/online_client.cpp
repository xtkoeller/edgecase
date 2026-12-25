#include "net/online_client.hpp"

#include <algorithm>
#include <array>
#include <atomic>

namespace edgecase::net {

namespace {

std::atomic<uint64_t> g_nonce_counter{1u};

[[nodiscard]] uint64_t make_session_nonce(uint64_t now_ms) noexcept {
    const uint64_t seq = g_nonce_counter.fetch_add(1u, std::memory_order_relaxed);
    uint64_t x = (now_ms * 0x9E3779B97F4A7C15ULL) ^ (seq * 0xBF58476D1CE4E5B9ULL) ^ 0xED6ECA5E12345678ULL;
    x ^= (x >> 30u);
    x *= 0xBF58476D1CE4E5B9ULL;
    x ^= (x >> 27u);
    return (x == 0u) ? 1u : x;
}

[[nodiscard]] bool is_connect_msg(MsgType mt) noexcept {
    return mt == MsgType::Hello ||
           mt == MsgType::AuthRegisterReq ||
           mt == MsgType::AuthChallengeReq ||
           mt == MsgType::AuthLoginReq ||
           mt == MsgType::AuthTokenLoginReq;
}

}  // namespace

OnlineClient::OnlineClient() : relay_transport_(*this) {}

OnlineClient::~OnlineClient() {
    disconnect();
}

void OnlineClient::RelayTransport::send_to_peer(uint8_t dest_player, const InputPacket& packet) {
    if (!owner_.socket_.is_open() || owner_.client_id_ == 0u || owner_.active_match_.match_id == 0u) {
        return;
    }
    if (owner_.state_ != OnlineClientState::InMatch && owner_.state_ != OnlineClientState::PostMatch) {
        return;
    }
    RelayInputMsg msg{};
    msg.room_id = owner_.active_match_.room_id;
    msg.match_id = owner_.active_match_.match_id;
    msg.sender_client_id = owner_.client_id_;
    msg.dest_slot = dest_player;
    msg.packet = packet;
    std::array<uint8_t, 128> wire{};
    const std::size_t n = encode_relay_input_into(msg, wire.data(), wire.size());
    if (n > 0u) {
        (void)owner_.socket_.send_to(owner_.server_addr_, wire.data(), n);
    }
}

bool OnlineClient::RelayTransport::poll_packet(InputPacket& out_packet) {
    if (owner_.incoming_relay_.empty()) {
        return false;
    }
    out_packet = owner_.incoming_relay_.front();
    owner_.incoming_relay_.pop_front();
    return true;
}

void OnlineClient::send_raw(const std::vector<uint8_t>& bytes) {
    if (socket_.is_open() && server_addr_.is_valid() && !bytes.empty()) {
        (void)socket_.send_to(server_addr_, bytes.data(), bytes.size());
    }
}

void OnlineClient::send_reliable(
    uint32_t req_id,
    MsgType kind,
    std::vector<uint8_t> bytes,
    uint64_t now_ms) {
    pending_.active = true;
    pending_.req_id = req_id;
    pending_.kind = kind;
    pending_.bytes = std::move(bytes);
    pending_.last_sent_ms = now_ms;
    pending_.retries_left = 8;
    send_raw(pending_.bytes);
}

void OnlineClient::clear_pending_if(uint32_t req_id) noexcept {
    if (pending_.active && req_id != 0u && pending_.req_id == req_id) {
        pending_.active = false;
    }
}

bool OnlineClient::begin_connect_socket(
    std::string_view server_addr,
    uint64_t rules_checksum,
    uint64_t now_ms) {
    disconnect();

    std::string host;
    uint16_t port = kDefaultServerPort;
    if (!parse_host_port(server_addr, host, port)) {
        last_error_ = "Invalid server address (expected host:port)";
        last_error_code_ = ErrorCode::InvalidRequest;
        return false;
    }
    NetAddress resolved{};
    if (!resolve_ipv4(host, port, resolved)) {
        last_error_ = "Could not resolve server host: " + host;
        last_error_code_ = ErrorCode::InvalidRequest;
        return false;
    }
    if (!socket_.bind(0u)) {
        last_error_ = "Failed to open local UDP socket";
        last_error_code_ = ErrorCode::InvalidRequest;
        return false;
    }

    server_addr_ = resolved;
    server_addr_text_ = std::string(server_addr);
    rules_checksum_ = rules_checksum;
    session_nonce_ = make_session_nonce(now_ms);
    state_ = OnlineClientState::Connecting;
    last_heartbeat_ms_ = now_ms;
    last_server_rx_ms_ = now_ms;
    clear_last_error();
    return true;
}

bool OnlineClient::connect_guest(
    std::string_view server_addr,
    std::string_view player_name,
    uint64_t rules_checksum,
    uint64_t now_ms) {
    if (!begin_connect_socket(server_addr, rules_checksum, now_ms)) {
        return false;
    }
    player_name_ = sanitize_wire_text(player_name, kMaxPlayerNameLen);
    if (player_name_.empty()) {
        player_name_ = "Player";
    }
    is_guest_ = true;
    account_id_ = 0u;

    const uint32_t req_id = next_req_id_++;
    HelloMsg hm{};
    hm.req_id = req_id;
    hm.session_nonce = session_nonce_;
    hm.rules_checksum = rules_checksum_;
    hm.player_name = player_name_;
    send_reliable(req_id, MsgType::Hello, encode_hello(hm), now_ms);
    return true;
}

bool OnlineClient::connect_register(
    std::string_view server_addr,
    std::string_view username,
    std::string_view password,
    uint64_t rules_checksum,
    uint64_t now_ms) {
    if (!is_valid_username(username)) {
        last_error_ = "Username must be 3-20 chars (A-Z, 0-9, _, -)";
        last_error_code_ = ErrorCode::InvalidUsername;
        return false;
    }
    if (password.size() < 4u) {
        last_error_ = "Password must be at least 4 characters";
        last_error_code_ = ErrorCode::AuthFailed;
        return false;
    }
    if (!begin_connect_socket(server_addr, rules_checksum, now_ms)) {
        return false;
    }
    Bytes16 salt{};
    if (!random_bytes(salt.data(), salt.size())) {
        disconnect();
        last_error_ = "Failed to generate cryptographic salt";
        last_error_code_ = ErrorCode::InvalidRequest;
        return false;
    }
    const Bytes32 verifier = pbkdf2_hmac_sha256(password, salt, kPbkdf2Iterations);
    player_name_ = std::string(username);

    const uint32_t req_id = next_req_id_++;
    AuthRegisterReqMsg req{};
    req.req_id = req_id;
    req.username = player_name_;
    req.salt = salt;
    req.verifier = verifier;
    req.rules_checksum = rules_checksum_;
    send_reliable(req_id, MsgType::AuthRegisterReq, encode_auth_register_req(req), now_ms);
    return true;
}

bool OnlineClient::connect_login(
    std::string_view server_addr,
    std::string_view username,
    std::string_view password,
    uint64_t rules_checksum,
    uint64_t now_ms) {
    if (username.empty() || password.empty()) {
        last_error_ = "Enter both username and password";
        last_error_code_ = ErrorCode::AuthFailed;
        return false;
    }
    if (!begin_connect_socket(server_addr, rules_checksum, now_ms)) {
        return false;
    }
    pending_login_username_ = sanitize_wire_text(username, kMaxPlayerNameLen);
    pending_login_password_ = std::string(password);
    player_name_ = pending_login_username_;

    const uint32_t req_id = next_req_id_++;
    AuthChallengeReqMsg req{};
    req.req_id = req_id;
    req.username = pending_login_username_;
    send_reliable(req_id, MsgType::AuthChallengeReq, encode_auth_challenge_req(req), now_ms);
    return true;
}

bool OnlineClient::connect_with_token(
    std::string_view server_addr,
    std::string_view username,
    const Bytes32& token,
    uint64_t rules_checksum,
    uint64_t now_ms) {
    if (username.empty()) {
        last_error_ = "Missing username for saved session";
        last_error_code_ = ErrorCode::AuthFailed;
        return false;
    }
    if (!begin_connect_socket(server_addr, rules_checksum, now_ms)) {
        return false;
    }
    player_name_ = sanitize_wire_text(username, kMaxPlayerNameLen);

    const uint32_t req_id = next_req_id_++;
    AuthTokenLoginReqMsg req{};
    req.req_id = req_id;
    req.username = player_name_;
    req.token = token;
    req.rules_checksum = rules_checksum_;
    send_reliable(req_id, MsgType::AuthTokenLoginReq, encode_auth_token_login_req(req), now_ms);
    return true;
}

void OnlineClient::disconnect() noexcept {
    if (socket_.is_open() && client_id_ != 0u && current_room_.room_id != 0u) {
        LeaveRoomReqMsg lr{client_id_, next_req_id_++, current_room_.room_id};
        const std::vector<uint8_t> wire = encode_leave_room_req(lr);
        (void)socket_.send_to(server_addr_, wire.data(), wire.size());
    }
    secure_wipe(pending_login_password_);
    pending_login_username_.clear();
    socket_.close();
    server_addr_ = NetAddress{};
    state_ = OnlineClientState::Disconnected;
    client_id_ = 0u;
    is_guest_ = true;
    account_id_ = 0u;
    elo_ = 1000;
    wins_ = 0u;
    losses_ = 0u;
    draws_ = 0u;
    has_issued_token_ = false;
    issued_token_username_.clear();
    issued_session_token_.fill(0u);
    ping_ms_ = 0u;
    has_rtt_ = false;
    motd_.clear();
    pending_.active = false;
    pending_match_end_ = false;
    pending_return_lobby_ = false;
    rooms_.clear();
    current_room_ = RoomSnapshotMsg{};
    last_room_revision_ = 0u;
    chat_log_.clear();
    leaderboard_.clear();
    total_accounts_ = 0u;
    profile_ = ProfileRespMsg{};
    active_match_ = MatchStartMsg{};
    last_started_match_id_ = 0u;
    local_match_slot_ = 0u;
    has_match_start_event_ = false;
    has_peer_disconnected_event_ = false;
    peer_disconnected_reason_.clear();
    has_match_rated_ = false;
    last_match_rated_ = MatchRatedMsg{};
    incoming_relay_.clear();
}

bool OnlineClient::consume_issued_session_token(std::string& out_username, Bytes32& out_token) {
    if (!has_issued_token_) {
        return false;
    }
    out_username = issued_token_username_;
    out_token = issued_session_token_;
    has_issued_token_ = false;
    issued_token_username_.clear();
    issued_session_token_.fill(0u);
    return true;
}

const MatchRatedMsg* OnlineClient::match_rated_for(uint32_t room_id, uint32_t match_id) const noexcept {
    if (!has_match_rated_ || room_id == 0u || match_id == 0u) {
        return nullptr;
    }
    if (last_match_rated_.room_id == room_id && last_match_rated_.match_id == match_id) {
        return &last_match_rated_;
    }
    return nullptr;
}

void OnlineClient::request_room_list(uint64_t now_ms) {
    if (client_id_ == 0u || state_ == OnlineClientState::Disconnected) {
        return;
    }
    const uint32_t req_id = next_req_id_++;
    send_reliable(req_id, MsgType::ListRoomsReq, encode_list_rooms_req(ListRoomsReqMsg{client_id_, req_id}), now_ms);
}

void OnlineClient::request_leaderboard(uint64_t now_ms) {
    if (client_id_ == 0u || state_ == OnlineClientState::Disconnected) {
        return;
    }
    const uint32_t req_id = next_req_id_++;
    send_reliable(
        req_id, MsgType::LeaderboardReq,
        encode_leaderboard_req(LeaderboardReqMsg{client_id_, req_id}),
        now_ms);
}

void OnlineClient::request_profile(std::string_view target_username, uint64_t now_ms) {
    if (client_id_ == 0u || state_ == OnlineClientState::Disconnected) {
        return;
    }
    const uint32_t req_id = next_req_id_++;
    ProfileReqMsg req{};
    req.client_id = client_id_;
    req.req_id = req_id;
    req.target_username = sanitize_wire_text(target_username, kMaxPlayerNameLen);
    send_reliable(req_id, MsgType::ProfileReq, encode_profile_req(req), now_ms);
}

void OnlineClient::create_room(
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
    uint64_t now_ms) {
    if (client_id_ == 0u || state_ != OnlineClientState::InBrowser) {
        return;
    }
    clear_last_error();
    const uint32_t req_id = next_req_id_++;
    CreateRoomReqMsg req{};
    req.client_id = client_id_;
    req.req_id = req_id;
    req.room_name = sanitize_wire_text(room_name, kMaxRoomNameLen);
    req.password_hash = hash_room_password(password);
    req.stage_id = stage_id;
    req.stocks = stocks;
    req.max_players = max_players;
    req.input_delay = input_delay;
    req.rules_checksum = rules_checksum_;
    req.ranked = ranked ? 1u : 0u;
    req.hazards_enabled = hazards_enabled ? 1u : 0u;
    req.items_mode = items_mode;
    req.ultimates_enabled = ultimates_enabled ? 1u : 0u;
    send_reliable(req_id, MsgType::CreateRoomReq, encode_create_room_req(req), now_ms);
}

void OnlineClient::join_room(uint32_t room_id, std::string_view password, uint64_t now_ms) {
    if (client_id_ == 0u || state_ != OnlineClientState::InBrowser) {
        return;
    }
    clear_last_error();
    const uint32_t req_id = next_req_id_++;
    JoinRoomReqMsg req{};
    req.client_id = client_id_;
    req.req_id = req_id;
    req.room_id = room_id;
    req.password_hash = hash_room_password(password);
    req.rules_checksum = rules_checksum_;
    send_reliable(req_id, MsgType::JoinRoomReq, encode_join_room_req(req), now_ms);
}

void OnlineClient::leave_room(uint64_t now_ms) {
    if (client_id_ == 0u || current_room_.room_id == 0u) {
        return;
    }
    const uint32_t rid = current_room_.room_id;
    const uint32_t req_id = next_req_id_++;
    send_reliable(req_id, MsgType::LeaveRoomReq, encode_leave_room_req(LeaveRoomReqMsg{client_id_, req_id, rid}), now_ms);
    pending_match_end_ = false;
    pending_return_lobby_ = false;
    current_room_ = RoomSnapshotMsg{};
    last_room_revision_ = 0u;
    chat_log_.clear();
    active_match_ = MatchStartMsg{};
    last_started_match_id_ = 0u;
    has_match_rated_ = false;
    last_match_rated_ = MatchRatedMsg{};
    incoming_relay_.clear();
    state_ = OnlineClientState::InBrowser;
}

void OnlineClient::update_member(uint8_t character_id, uint8_t color_slot, bool ready, uint64_t /*now_ms*/) {
    if (client_id_ == 0u || current_room_.room_id == 0u || state_ != OnlineClientState::InLobby) {
        return;
    }
    LobbyMemberUpdateReqMsg req{};
    req.client_id = client_id_;
    req.room_id = current_room_.room_id;
    req.character_id = character_id;
    req.color_slot = color_slot;
    req.ready = ready ? 1u : 0u;
    send_raw(encode_lobby_member_update_req(req));
}

void OnlineClient::update_room_settings(
    uint8_t stage_id,
    uint8_t stocks,
    uint8_t max_players,
    uint8_t input_delay,
    bool ranked,
    bool hazards_enabled,
    uint8_t items_mode,
    bool ultimates_enabled,
    uint64_t /*now_ms*/) {
    if (!is_host() || state_ != OnlineClientState::InLobby) {
        return;
    }
    RoomSettingsReqMsg req{};
    req.client_id = client_id_;
    req.room_id = current_room_.room_id;
    req.stage_id = stage_id;
    req.stocks = stocks;
    req.max_players = max_players;
    req.input_delay = input_delay;
    req.ranked = ranked ? 1u : 0u;
    req.hazards_enabled = hazards_enabled ? 1u : 0u;
    req.items_mode = items_mode;
    req.ultimates_enabled = ultimates_enabled ? 1u : 0u;
    send_raw(encode_room_settings_req(req));
}

void OnlineClient::send_chat(std::string_view text, uint64_t /*now_ms*/) {
    if (client_id_ == 0u || current_room_.room_id == 0u) {
        return;
    }
    const std::string clean = sanitize_wire_text(text, kMaxChatTextLen);
    if (clean.empty()) {
        return;
    }
    send_raw(encode_lobby_chat_req(LobbyChatReqMsg{client_id_, current_room_.room_id, clean}));
}

void OnlineClient::request_start_match(uint64_t now_ms) {
    if (!is_host() || state_ != OnlineClientState::InLobby) {
        return;
    }
    clear_last_error();
    const uint32_t req_id = next_req_id_++;
    send_reliable(
        req_id, MsgType::StartMatchReq,
        encode_start_match_req(StartMatchReqMsg{client_id_, req_id, current_room_.room_id}),
        now_ms);
}

void OnlineClient::report_match_end(
    uint8_t winner_slot,
    uint32_t final_frame,
    uint64_t final_checksum,
    uint8_t player_count,
    const std::array<uint8_t, sim::kMaxPlayers>& placements,
    const std::array<uint8_t, sim::kMaxPlayers>& remaining_stocks,
    uint64_t now_ms) {
    if (client_id_ == 0u || active_match_.match_id == 0u) {
        return;
    }
    if (state_ == OnlineClientState::InMatch) {
        state_ = OnlineClientState::PostMatch;
    }
    MatchEndReqMsg req{};
    req.client_id = client_id_;
    req.room_id = active_match_.room_id;
    req.match_id = active_match_.match_id;
    req.winner_slot = winner_slot;
    req.final_frame = final_frame;
    req.final_checksum = final_checksum;
    req.player_count = player_count;
    req.placements = placements;
    req.remaining_stocks = remaining_stocks;
    pending_match_end_ = true;
    pending_match_end_msg_ = req;
    pending_match_end_sent_ms_ = now_ms;
    pending_match_end_retries_ = 16;  // Up to 4 s (covers 3 s server consensus window + self-healing)
    send_raw(encode_match_end_req(req));
}

void OnlineClient::report_match_end(
    uint8_t winner_slot,
    uint32_t final_frame,
    uint64_t final_checksum,
    uint64_t now_ms) {
    const uint8_t pcount = static_cast<uint8_t>(std::min<std::size_t>(active_match_.slots.size(), sim::kMaxPlayers));
    std::array<uint8_t, sim::kMaxPlayers> placements{};
    std::array<uint8_t, sim::kMaxPlayers> rem_stocks{};
    for (uint8_t i = 0u; i < pcount; ++i) {
        if (winner_slot == kDrawWinnerSlot) {
            placements[i] = 1u;
        } else {
            placements[i] = (i == winner_slot) ? 1u : 2u;
        }
    }
    report_match_end(winner_slot, final_frame, final_checksum, pcount, placements, rem_stocks, now_ms);
}

void OnlineClient::return_to_lobby(uint64_t now_ms) {
    if (client_id_ == 0u || current_room_.room_id == 0u) {
        return;
    }
    const uint32_t mid = (active_match_.match_id != 0u) ? active_match_.match_id : current_room_.match_id;
    ReturnToLobbyReqMsg req{client_id_, current_room_.room_id, mid};
    pending_match_end_ = false;
    pending_return_lobby_ = true;
    pending_return_lobby_msg_ = req;
    pending_return_lobby_sent_ms_ = now_ms;
    pending_return_lobby_retries_ = 8;
    send_raw(encode_return_to_lobby_req(req));
    incoming_relay_.clear();
    if (state_ == OnlineClientState::PostMatch || state_ == OnlineClientState::InMatch) {
        state_ = OnlineClientState::InLobby;
    }
}

bool OnlineClient::consume_match_start_event(MatchStartMsg& out) {
    if (!has_match_start_event_) {
        return false;
    }
    out = active_match_;
    has_match_start_event_ = false;
    return true;
}

bool OnlineClient::consume_peer_disconnected_event(std::string& out_reason) {
    if (!has_peer_disconnected_event_) {
        return false;
    }
    out_reason = peer_disconnected_reason_;
    peer_disconnected_reason_.clear();
    has_peer_disconnected_event_ = false;
    return true;
}

void OnlineClient::update_rtt(uint32_t echoed_client_time_ms, uint64_t now_ms) noexcept {
    const uint32_t now32 = static_cast<uint32_t>(now_ms & 0xFFFFFFFFu);
    const uint32_t sample = now32 - echoed_client_time_ms;
    if (sample > 5000u) {
        return;
    }
    if (!has_rtt_) {
        ping_ms_ = sample;
        has_rtt_ = true;
    } else {
        ping_ms_ = (ping_ms_ * 3u + sample) / 4u;
    }
}

void OnlineClient::handle_packet(const uint8_t* data, std::size_t len, uint64_t now_ms) {
    MsgType mt{};
    if (!peek_header(data, len, mt)) {
        return;
    }
    last_server_rx_ms_ = now_ms;

    if (mt == MsgType::RelayInput) {
        RelayInputMsg ri{};
        if (!decode_relay_input(data, len, ri)) {
            return;
        }
        if ((state_ == OnlineClientState::InMatch || state_ == OnlineClientState::PostMatch) &&
            ri.room_id == active_match_.room_id &&
            ri.match_id == active_match_.match_id) {
            if (incoming_relay_.size() < 256u) {
                incoming_relay_.push_back(ri.packet);
            }
        }
        return;
    }

    switch (mt) {
        case MsgType::Pong: {
            PongMsg pm{};
            if (decode_pong(data, len, pm)) {
                update_rtt(pm.client_time_ms, now_ms);
            }
            return;
        }

        case MsgType::Welcome: {
            WelcomeMsg wm{};
            if (!decode_welcome(data, len, wm)) {
                return;
            }
            clear_pending_if(wm.req_id);
            client_id_ = wm.client_id;
            account_id_ = 0u;
            is_guest_ = true;
            motd_ = wm.motd;
            if (state_ == OnlineClientState::Connecting) {
                state_ = OnlineClientState::InBrowser;
                request_room_list(now_ms);
            }
            return;
        }

        case MsgType::AuthChallengeResp: {
            AuthChallengeRespMsg resp{};
            if (!decode_auth_challenge_resp(data, len, resp)) {
                return;
            }
            if (state_ != OnlineClientState::Connecting ||
                !pending_.active ||
                pending_.kind != MsgType::AuthChallengeReq ||
                pending_.req_id != resp.req_id) {
                return;
            }
            clear_pending_if(resp.req_id);
            if (resp.found == 0u) {
                const std::string err_msg = resp.error_msg.empty()
                                                ? std::string("Invalid username or password")
                                                : resp.error_msg;
                disconnect();
                last_error_code_ = ErrorCode::AuthFailed;
                last_error_ = err_msg;
                return;
            }

            const Bytes32 verifier = pbkdf2_hmac_sha256(pending_login_password_, resp.salt, kPbkdf2Iterations);
            const Bytes32 proof = hmac_sha256(
                verifier.data(), verifier.size(),
                resp.nonce.data(), resp.nonce.size());
            secure_wipe(pending_login_password_);

            const uint32_t login_req_id = next_req_id_++;
            AuthLoginReqMsg lreq{};
            lreq.req_id = login_req_id;
            lreq.username = pending_login_username_;
            lreq.proof = proof;
            lreq.rules_checksum = rules_checksum_;
            send_reliable(login_req_id, MsgType::AuthLoginReq, encode_auth_login_req(lreq), now_ms);
            return;
        }

        case MsgType::AuthResultResp: {
            AuthResultRespMsg resp{};
            if (!decode_auth_result_resp(data, len, resp)) {
                return;
            }
            clear_pending_if(resp.req_id);
            if (resp.ok == 0u) {
                const ErrorCode code = resp.error_code;
                const std::string msg = resp.error_msg.empty()
                                            ? std::string("Authentication failed")
                                            : resp.error_msg;
                disconnect();
                last_error_code_ = code;
                last_error_ = msg;
                return;
            }
            client_id_ = resp.client_id;
            account_id_ = resp.account_id;
            is_guest_ = (resp.is_guest != 0u);
            elo_ = resp.elo;
            wins_ = resp.wins;
            losses_ = resp.losses;
            draws_ = resp.draws;
            player_name_ = resp.username;
            motd_ = resp.motd;
            if (resp.has_token != 0u) {
                has_issued_token_ = true;
                issued_token_username_ = resp.username;
                issued_session_token_ = resp.session_token;
            }
            if (state_ == OnlineClientState::Connecting) {
                state_ = OnlineClientState::InBrowser;
                request_room_list(now_ms);
            }
            return;
        }

        case MsgType::MatchRated: {
            MatchRatedMsg mr{};
            if (!decode_match_rated(data, len, mr)) {
                return;
            }
            if (current_room_.room_id != 0u && mr.room_id != current_room_.room_id) {
                return;
            }
            last_match_rated_ = mr;
            has_match_rated_ = true;
            if (mr.consensus_ok != 0u && mr.ranked != 0u && account_id_ != 0u) {
                for (uint8_t i = 0u; i < mr.slot_count && i < sim::kMaxPlayers; ++i) {
                    if (mr.slots[i].account_id == account_id_) {
                        elo_ = mr.slots[i].elo_after;
                        break;
                    }
                }
            }
            if (pending_match_end_ &&
                mr.room_id == pending_match_end_msg_.room_id &&
                mr.match_id == pending_match_end_msg_.match_id &&
                current_room_.in_match == 0u) {
                pending_match_end_ = false;
            }
            return;
        }

        case MsgType::LeaderboardResp: {
            LeaderboardRespMsg resp{};
            if (!decode_leaderboard_resp(data, len, resp)) {
                return;
            }
            clear_pending_if(resp.req_id);
            total_accounts_ = resp.total_accounts;
            leaderboard_ = std::move(resp.entries);
            return;
        }

        case MsgType::ProfileResp: {
            ProfileRespMsg resp{};
            if (!decode_profile_resp(data, len, resp)) {
                return;
            }
            clear_pending_if(resp.req_id);
            if (resp.found != 0u && account_id_ != 0u &&
                lowercase_ascii(resp.username) == lowercase_ascii(player_name_)) {
                elo_ = resp.elo;
                wins_ = resp.wins;
                losses_ = resp.losses;
                draws_ = resp.draws;
            }
            profile_ = std::move(resp);
            return;
        }

        case MsgType::HeartbeatAck: {
            HeartbeatAckMsg ack{};
            if (decode_heartbeat_ack(data, len, ack)) {
                update_rtt(ack.client_time_ms, now_ms);
            }
            return;
        }

        case MsgType::RoomListResp: {
            RoomListRespMsg resp{};
            if (!decode_room_list_resp(data, len, resp)) {
                return;
            }
            clear_pending_if(resp.req_id);
            rooms_ = std::move(resp.rooms);
            return;
        }

        case MsgType::RoomLeftAck: {
            RoomLeftAckMsg ack{};
            if (decode_room_left_ack(data, len, ack)) {
                clear_pending_if(ack.req_id);
            }
            return;
        }

        case MsgType::RoomSnapshot: {
            RoomSnapshotMsg snap{};
            if (!decode_room_snapshot(data, len, snap)) {
                return;
            }
            const bool expected_room_entry =
                pending_.active &&
                (pending_.kind == MsgType::CreateRoomReq || pending_.kind == MsgType::JoinRoomReq) &&
                snap.req_id != 0u && snap.req_id == pending_.req_id;
            if (state_ == OnlineClientState::InBrowser || state_ == OnlineClientState::Connecting) {
                if (!expected_room_entry) {
                    return;
                }
            }
            clear_pending_if(snap.req_id);
            const bool same_room = (current_room_.room_id != 0u && current_room_.room_id == snap.room_id);
            if (same_room && snap.revision < last_room_revision_) {
                return;
            }
            if (!same_room) {
                chat_log_.clear();
                last_started_match_id_ = 0u;
                has_match_rated_ = false;
                last_match_rated_ = MatchRatedMsg{};
            }
            current_room_ = std::move(snap);
            last_room_revision_ = current_room_.revision;
            if (account_id_ != 0u) {
                for (const LobbyMemberInfo& mi : current_room_.members) {
                    if (mi.client_id == client_id_ && mi.account_id == account_id_) {
                        elo_ = mi.elo;
                        break;
                    }
                }
            }
            if (expected_room_entry) {
                state_ = OnlineClientState::InLobby;
            }
            // Clear pending MatchEndReq once server confirms in_match == 0 AND MatchRated has arrived
            if (pending_match_end_ &&
                current_room_.room_id == pending_match_end_msg_.room_id &&
                current_room_.match_id == pending_match_end_msg_.match_id &&
                current_room_.in_match == 0u &&
                match_rated_for(pending_match_end_msg_.room_id, pending_match_end_msg_.match_id) != nullptr) {
                pending_match_end_ = false;
            }
            if (pending_return_lobby_ &&
                current_room_.room_id == pending_return_lobby_msg_.room_id) {
                for (const LobbyMemberInfo& mi : current_room_.members) {
                    if (mi.client_id == client_id_ && mi.in_results == 0u) {
                        pending_return_lobby_ = false;
                        break;
                    }
                }
            }
            return;
        }

        case MsgType::LobbyChatMsg: {
            LobbyChatBroadcastMsg cm{};
            if (!decode_lobby_chat_msg(data, len, cm)) {
                return;
            }
            if (current_room_.room_id == 0u || cm.room_id != current_room_.room_id) {
                return;
            }
            if (chat_log_.size() >= 64u) {
                chat_log_.pop_front();
            }
            chat_log_.push_back(LobbyChatEntry{cm.sender_client_id, std::move(cm.sender_name), std::move(cm.text)});
            return;
        }

        case MsgType::MatchStart: {
            MatchStartMsg ms{};
            if (!decode_match_start(data, len, ms)) {
                return;
            }
            if (current_room_.room_id != 0u && ms.room_id != current_room_.room_id) {
                return;
            }
            send_raw(encode_match_start_ack(MatchStartAckMsg{client_id_, ms.room_id, ms.match_id}));
            if (pending_.active && pending_.kind == MsgType::StartMatchReq) {
                pending_.active = false;
            }
            if (ms.match_id == last_started_match_id_) {
                return;
            }
            last_started_match_id_ = ms.match_id;
            active_match_ = std::move(ms);
            has_match_rated_ = false;
            last_match_rated_ = MatchRatedMsg{};
            local_match_slot_ = 0u;
            for (const MatchStartSlot& sl : active_match_.slots) {
                if (sl.client_id == client_id_) {
                    local_match_slot_ = sl.slot_index;
                    break;
                }
            }
            incoming_relay_.clear();
            state_ = OnlineClientState::InMatch;
            has_match_start_event_ = true;
            return;
        }

        case MsgType::PeerDisconnected: {
            PeerDisconnectedMsg pd{};
            if (!decode_peer_disconnected(data, len, pd)) {
                return;
            }
            if (state_ == OnlineClientState::InMatch &&
                pd.room_id == active_match_.room_id &&
                pd.match_id == active_match_.match_id) {
                peer_disconnected_reason_ = pd.player_name + " disconnected — returned to lobby.";
                has_peer_disconnected_event_ = true;
                incoming_relay_.clear();
                state_ = OnlineClientState::InLobby;
            }
            return;
        }

        case MsgType::ErrorResp: {
            ErrorRespMsg err{};
            if (!decode_error_resp(data, len, err)) {
                return;
            }
            clear_pending_if(err.req_id);
            if (err.code == ErrorCode::ProtocolMismatch && state_ == OnlineClientState::Connecting) {
                disconnect();
            }
            last_error_code_ = err.code;
            last_error_ = err.message;
            return;
        }

        default:
            return;
    }
}

void OnlineClient::poll(uint64_t now_ms) {
    if (!socket_.is_open() || state_ == OnlineClientState::Disconnected) {
        return;
    }

    std::array<uint8_t, kMaxDatagramBytes + 64u> buf{};
    NetAddress src{};
    std::size_t n = 0u;
    for (int iter = 0; iter < 256; ++iter) {
        if (!socket_.recv_from(src, buf.data(), buf.size(), n)) {
            break;
        }
        if (!(src == server_addr_)) {
            continue;
        }
        handle_packet(buf.data(), n, now_ms);
    }

    if (pending_.active && now_ms >= pending_.last_sent_ms + 250u) {
        if (pending_.retries_left > 0) {
            --pending_.retries_left;
            pending_.last_sent_ms = now_ms;
            send_raw(pending_.bytes);
        } else {
            const MsgType timed_out = pending_.kind;
            pending_.active = false;
            if (is_connect_msg(timed_out)) {
                disconnect();
                last_error_code_ = ErrorCode::InvalidRequest;
                last_error_ = "Server did not respond (timed out connecting)";
                return;
            }
            last_error_code_ = ErrorCode::InvalidRequest;
            last_error_ = "Request timed out — server not responding";
        }
    }

    if (pending_match_end_ && now_ms >= pending_match_end_sent_ms_ + 250u) {
        if (pending_match_end_retries_ > 0 && state_ == OnlineClientState::PostMatch) {
            --pending_match_end_retries_;
            pending_match_end_sent_ms_ = now_ms;
            send_raw(encode_match_end_req(pending_match_end_msg_));
        } else {
            pending_match_end_ = false;
        }
    }
    if (pending_return_lobby_ && now_ms >= pending_return_lobby_sent_ms_ + 250u) {
        if (pending_return_lobby_retries_ > 0 && state_ == OnlineClientState::InLobby) {
            --pending_return_lobby_retries_;
            pending_return_lobby_sent_ms_ = now_ms;
            send_raw(encode_return_to_lobby_req(pending_return_lobby_msg_));
        } else {
            pending_return_lobby_ = false;
        }
    }

    if (client_id_ != 0u && now_ms >= last_heartbeat_ms_ + 250u) {
        last_heartbeat_ms_ = now_ms;
        HeartbeatMsg hb{};
        hb.client_id = client_id_;
        hb.room_id = current_room_.room_id;
        hb.client_time_ms = static_cast<uint32_t>(now_ms & 0xFFFFFFFFu);
        hb.last_seen_revision = last_room_revision_;
        hb.measured_ping_ms = static_cast<uint16_t>(std::min<uint32_t>(ping_ms_, 9999u));
        send_raw(encode_heartbeat(hb));
    }

    if (state_ != OnlineClientState::Connecting &&
        now_ms > last_server_rx_ms_ &&
        (now_ms - last_server_rx_ms_) >= 12000u) {
        const bool was_in_match = (state_ == OnlineClientState::InMatch);
        disconnect();
        last_error_ = "Lost connection to server";
        last_error_code_ = ErrorCode::InvalidRequest;
        if (was_in_match) {
            peer_disconnected_reason_ = "Lost connection to server";
            has_peer_disconnected_event_ = true;
        }
    }
}

}  // namespace edgecase::net

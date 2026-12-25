#include "net/online_server.hpp"

#include "sim/character.hpp"
#include "sim/rules.hpp"
#include "sim/stage.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <utility>

namespace edgecase::net {

namespace {

constexpr uint64_t kChallengeTtlMs = 30000u;
constexpr std::size_t kMaxPendingChallenges = 256u;
constexpr uint64_t kConsensusDeadlineMs = 3000u;

[[nodiscard]] uint64_t wall_unix_seconds() noexcept {
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    const auto secs = std::chrono::duration_cast<std::chrono::seconds>(now).count();
    return (secs > 0) ? static_cast<uint64_t>(secs) : 0u;
}

[[nodiscard]] std::string challenge_key(const NetAddress& src, std::string_view username) {
    return src.to_string() + "|" + lowercase_ascii(username);
}

}  // namespace

OnlineServer::~OnlineServer() {
    stop();
}

bool OnlineServer::start(const OnlineServerConfig& cfg) {
    stop();
    cfg_ = cfg;
    if (cfg_.max_rooms < 1u) {
        cfg_.max_rooms = 1u;
    } else if (cfg_.max_rooms > 128u) {
        cfg_.max_rooms = 128u;
    }
    if (cfg_.max_clients < 2u) {
        cfg_.max_clients = 2u;
    } else if (cfg_.max_clients > 4096u) {
        cfg_.max_clients = 4096u;
    }
    if (cfg_.client_timeout_ms < 250u) {
        cfg_.client_timeout_ms = 250u;
    }
    if (!store_.init(cfg_.data_dir)) {
        return false;
    }
    default_rules_checksum_ = sim::checksum_rules(sim::default_rules());
    return socket_.bind(cfg_.port, cfg_.bind_host);
}

void OnlineServer::stop() noexcept {
    socket_.close();
    clients_.clear();
    rooms_.clear();
    pending_challenges_.clear();
}

OnlineServer::ClientRecord* OnlineServer::find_authenticated_client(
    uint32_t client_id,
    const NetAddress& src) {
    auto it = clients_.find(client_id);
    if (it == clients_.end()) {
        return nullptr;
    }
    if (!(it->second.addr == src)) {
        return nullptr;
    }
    return &it->second;
}

void OnlineServer::send_bytes(const NetAddress& dst, const std::vector<uint8_t>& bytes) {
    if (!bytes.empty()) {
        (void)socket_.send_to(dst, bytes.data(), bytes.size());
    }
}

void OnlineServer::send_error(
    const NetAddress& dst,
    uint32_t req_id,
    ErrorCode code,
    std::string_view msg) {
    ErrorRespMsg err{};
    err.req_id = req_id;
    err.code = code;
    err.message = sanitize_wire_text(msg, kMaxErrorMsgLen);
    send_bytes(dst, encode_error_resp(err));
}

void OnlineServer::send_auth_error(
    const NetAddress& dst,
    uint32_t req_id,
    ErrorCode code,
    std::string_view msg) {
    AuthResultRespMsg resp{};
    resp.req_id = req_id;
    resp.ok = 0u;
    resp.error_code = code;
    resp.error_msg = sanitize_wire_text(msg, kMaxErrorMsgLen);
    send_bytes(dst, encode_auth_result_resp(resp));
}

void OnlineServer::prune_challenges(uint64_t now_ms) {
    for (auto it = pending_challenges_.begin(); it != pending_challenges_.end(); ) {
        if (now_ms > it->second.created_ms && (now_ms - it->second.created_ms) > kChallengeTtlMs) {
            it = pending_challenges_.erase(it);
        } else {
            ++it;
        }
    }
}

void OnlineServer::evict_account_sessions(
    uint32_t account_id,
    uint32_t keep_client_id,
    uint64_t now_ms) {
    if (account_id == 0u) {
        return;
    }
    std::vector<uint32_t> stale;
    for (const auto& kv : clients_) {
        if (kv.second.account_id == account_id && kv.first != keep_client_id) {
            stale.push_back(kv.first);
        }
    }
    for (uint32_t cid : stale) {
        remove_client_from_room(cid, now_ms, false);
        clients_.erase(cid);
    }
}

void OnlineServer::complete_account_login(
    const NetAddress& src,
    uint32_t req_id,
    const AccountRecord& acc,
    bool has_token,
    const Bytes32& token,
    uint64_t rules_checksum,
    uint64_t now_ms) {
    // Idempotent retry if client re-sent the exact same auth request after dropped AuthResultResp
    for (auto& kv : clients_) {
        ClientRecord& c = kv.second;
        if (c.addr == src && c.account_id == acc.account_id && c.last_auth_req_id == req_id && req_id != 0u) {
            c.last_seen_ms = now_ms;
            send_bytes(src, encode_auth_result_resp(c.last_auth_resp));
            return;
        }
    }

    // Single active session per account: evict any stale connection for this account first
    evict_account_sessions(acc.account_id, 0u, now_ms);

    if (clients_.size() >= cfg_.max_clients) {
        send_auth_error(src, req_id, ErrorCode::ServerFull, "Server is full");
        return;
    }

    const uint32_t cid = next_client_id_++;
    AuthResultRespMsg resp{};
    resp.req_id = req_id;
    resp.ok = 1u;
    resp.error_code = ErrorCode::Ok;
    resp.client_id = cid;
    resp.account_id = acc.account_id;
    resp.elo = acc.elo;
    resp.wins = acc.wins;
    resp.losses = acc.losses;
    resp.draws = acc.draws;
    resp.is_guest = 0u;
    resp.username = acc.username;
    resp.has_token = has_token ? 1u : 0u;
    resp.session_token = has_token ? token : Bytes32{};
    resp.motd = cfg_.motd;

    ClientRecord rec{};
    rec.client_id = cid;
    rec.account_id = acc.account_id;
    rec.is_guest = 0u;
    rec.elo = acc.elo;
    rec.wins = acc.wins;
    rec.losses = acc.losses;
    rec.draws = acc.draws;
    rec.rules_checksum = rules_checksum;
    rec.addr = src;
    rec.name = acc.username;
    rec.last_seen_ms = now_ms;
    rec.last_auth_req_id = req_id;
    rec.last_auth_resp = resp;
    clients_.emplace(cid, std::move(rec));

    send_bytes(src, encode_auth_result_resp(resp));
}

void OnlineServer::broadcast_match_rated(const RoomRecord& room, const MatchRatedMsg& msg) {
    const std::vector<uint8_t> wire = encode_match_rated(msg);
    for (const RoomMember& rm : room.members) {
        auto cit = clients_.find(rm.client_id);
        if (cit != clients_.end()) {
            send_bytes(cit->second.addr, wire);
        }
    }
}

void OnlineServer::commit_unverified_match(RoomRecord& room) {
    MatchRatedMsg mr{};
    mr.room_id = room.room_id;
    mr.match_id = room.match_id;
    mr.ranked = room.ranked;
    mr.consensus_ok = 0u;
    mr.slot_count = static_cast<uint8_t>(std::min<std::size_t>(room.active_match.slots.size(), sim::kMaxPlayers));
    for (uint8_t i = 0u; i < mr.slot_count; ++i) {
        const MatchStartSlot& ms = room.active_match.slots[i];
        const uint32_t aid = room.active_match_account_ids[i];
        const AccountRecord* acc = (aid != 0u) ? store_.find_by_id(aid) : nullptr;
        const int32_t elo_now = (acc != nullptr) ? acc->elo : kDefaultElo;
        mr.slots[i] = MatchRatedSlot{ms.slot_index, aid, elo_now, elo_now, 0};
    }
    room.last_match_rated = mr;
    room.match_rated_committed = true;
    room.consensus_deadline_ms = 0u;
    broadcast_match_rated(room, mr);
}

RoomSnapshotMsg OnlineServer::build_room_snapshot(const RoomRecord& room, uint32_t req_id) const {
    RoomSnapshotMsg snap{};
    snap.req_id = req_id;
    snap.revision = room.revision;
    snap.room_id = room.room_id;
    snap.host_client_id = room.host_client_id;
    snap.room_name = room.room_name;
    snap.stage_id = room.stage_id;
    snap.stocks = room.stocks;
    snap.max_players = room.max_players;
    snap.input_delay = room.input_delay;
    snap.in_match = room.in_match;
    snap.has_password = (room.password_hash != 0u) ? 1u : 0u;
    snap.match_id = room.match_id;
    snap.rules_checksum = room.rules_checksum;
    snap.ranked = room.ranked;
    snap.hazards_enabled = room.hazards_enabled;
    snap.items_mode = room.items_mode;
    snap.ultimates_enabled = room.ultimates_enabled;
    snap.members.reserve(room.members.size());
    for (const RoomMember& rm : room.members) {
        LobbyMemberInfo info{};
        info.client_id = rm.client_id;
        info.slot_index = rm.slot_index;
        info.character_id = rm.character_id;
        info.color_slot = rm.color_slot;
        info.ready = rm.ready;
        info.in_results = rm.in_results;
        auto cit = clients_.find(rm.client_id);
        if (cit != clients_.end()) {
            info.ping_ms = cit->second.ping_ms;
            info.name = cit->second.name;
            info.account_id = cit->second.account_id;
            info.elo = cit->second.elo;
            info.is_guest = cit->second.is_guest;
        }
        snap.members.push_back(std::move(info));
    }
    return snap;
}

void OnlineServer::broadcast_room_snapshot(
    const RoomRecord& room,
    uint32_t req_id_for_sender,
    uint32_t sender_cid) {
    const std::vector<uint8_t> generic_wire = encode_room_snapshot(build_room_snapshot(room, 0u));
    std::vector<uint8_t> sender_wire{};
    if (req_id_for_sender != 0u && sender_cid != 0u) {
        sender_wire = encode_room_snapshot(build_room_snapshot(room, req_id_for_sender));
    }
    for (const RoomMember& rm : room.members) {
        auto cit = clients_.find(rm.client_id);
        if (cit == clients_.end()) {
            continue;
        }
        if (rm.client_id == sender_cid && !sender_wire.empty()) {
            send_bytes(cit->second.addr, sender_wire);
        } else {
            send_bytes(cit->second.addr, generic_wire);
        }
    }
}

uint8_t OnlineServer::pick_free_color_slot(const RoomRecord& room) const noexcept {
    std::array<bool, sim::kMaxPlayers> used{};
    for (const RoomMember& rm : room.members) {
        if (rm.color_slot < sim::kMaxPlayers) {
            used[rm.color_slot] = true;
        }
    }
    for (uint8_t c = 0u; c < static_cast<uint8_t>(sim::kMaxPlayers); ++c) {
        if (!used[c]) {
            return c;
        }
    }
    return static_cast<uint8_t>(room.members.size() % sim::kMaxPlayers);
}

void OnlineServer::remove_client_from_room(uint32_t client_id, uint64_t now_ms, bool /*is_timeout*/) {
    auto cit = clients_.find(client_id);
    const std::string leaving_name = (cit != clients_.end()) ? cit->second.name : std::string("Player");
    const uint32_t rid = (cit != clients_.end()) ? cit->second.room_id : 0u;
    if (cit != clients_.end()) {
        cit->second.room_id = 0u;
    }
    if (rid == 0u) {
        return;
    }

    auto rit = rooms_.find(rid);
    if (rit == rooms_.end()) {
        return;
    }
    RoomRecord& room = rit->second;

    uint8_t dropped_slot = 0u;
    bool found = false;
    for (auto mit = room.members.begin(); mit != room.members.end(); ++mit) {
        if (mit->client_id == client_id) {
            dropped_slot = mit->slot_index;
            room.members.erase(mit);
            found = true;
            break;
        }
    }
    if (!found) {
        return;
    }

    if (room.members.empty()) {
        rooms_.erase(rit);
        return;
    }

    for (std::size_t i = 0u; i < room.members.size(); ++i) {
        room.members[i].slot_index = static_cast<uint8_t>(i);
    }
    if (room.host_client_id == client_id) {
        room.host_client_id = room.members[0].client_id;
        room.members[0].ready = 0u;
    }

    const bool was_in_match = (room.in_match != 0u);
    const bool in_post_match_grace =
        !was_in_match && room.post_match_grace_until_ms != 0u && now_ms <= room.post_match_grace_until_ms;
    if (was_in_match || in_post_match_grace) {
        uint8_t dropped_match_slot = dropped_slot;
        for (const MatchStartSlot& ms_sl : room.active_match.slots) {
            if (ms_sl.client_id == client_id) {
                dropped_match_slot = ms_sl.slot_index;
                break;
            }
        }
        const uint32_t aborted_match_id = room.match_id;
        room.in_match = 0u;
        room.post_match_grace_until_ms = 0u;
        if (was_in_match) {
            // Mid-match abort: never award ELO
            room.consensus_deadline_ms = 0u;
            room.match_rated_committed = false;
            room.match_end_submissions.clear();
        }
        for (RoomMember& rm : room.members) {
            rm.ready = 0u;
            if (was_in_match) {
                rm.in_results = 0u;
            }
            rm.acked_match_start = false;
        }
        PeerDisconnectedMsg pd{};
        pd.room_id = room.room_id;
        pd.match_id = aborted_match_id;
        pd.slot_index = dropped_match_slot;
        pd.player_name = leaving_name;
        const std::vector<uint8_t> pd_wire = encode_peer_disconnected(pd);
        for (const RoomMember& rm : room.members) {
            auto scit = clients_.find(rm.client_id);
            if (scit != clients_.end()) {
                send_bytes(scit->second.addr, pd_wire);
            }
        }
    }

    ++room.revision;
    broadcast_room_snapshot(room);
}

void OnlineServer::handle_relay_input(
    const NetAddress& src,
    const uint8_t* data,
    std::size_t len,
    uint64_t now_ms) {
    RelayInputMsg msg{};
    if (!decode_relay_input(data, len, msg)) {
        return;
    }
    ClientRecord* sender = find_authenticated_client(msg.sender_client_id, src);
    if (sender == nullptr || sender->room_id == 0u || sender->room_id != msg.room_id) {
        return;
    }
    sender->last_seen_ms = now_ms;

    auto rit = rooms_.find(msg.room_id);
    if (rit == rooms_.end()) {
        return;
    }
    RoomRecord& room = rit->second;
    if (msg.match_id == 0u || msg.match_id != room.match_id) {
        return;
    }
    const bool relay_allowed =
        (room.in_match != 0u) || (room.post_match_grace_until_ms != 0u && now_ms <= room.post_match_grace_until_ms);
    if (!relay_allowed) {
        return;
    }

    uint8_t sender_slot = 0xFFu;
    uint32_t dest_client_id = 0u;
    for (const MatchStartSlot& ms_sl : room.active_match.slots) {
        if (ms_sl.client_id == sender->client_id) {
            sender_slot = ms_sl.slot_index;
        }
        if (ms_sl.slot_index == msg.dest_slot) {
            dest_client_id = ms_sl.client_id;
        }
    }
    if (sender_slot == 0xFFu || dest_client_id == 0u || dest_client_id == sender->client_id) {
        return;
    }
    for (RoomMember& rm : room.members) {
        if (rm.client_id == sender->client_id) {
            rm.acked_match_start = true;
            break;
        }
    }

    auto dst_it = clients_.find(dest_client_id);
    if (dst_it == clients_.end() || dst_it->second.room_id != room.room_id) {
        return;
    }

    msg.packet.sender_player = sender_slot;
    std::array<uint8_t, 128> wire{};
    const std::size_t n = encode_relay_input_into(msg, wire.data(), wire.size());
    if (n > 0u) {
        (void)socket_.send_to(dst_it->second.addr, wire.data(), n);
    }
}

void OnlineServer::handle_packet(
    const NetAddress& src,
    const uint8_t* data,
    std::size_t len,
    uint64_t now_ms) {
    MsgType mt{};
    if (!peek_header(data, len, mt)) {
        uint8_t client_ver = 0u;
        MsgType raw_mt{};
        if (peek_header_any_version(data, len, client_ver, raw_mt) &&
            client_ver != kProtocolVersion &&
            (raw_mt == MsgType::Hello ||
             raw_mt == MsgType::AuthRegisterReq ||
             raw_mt == MsgType::AuthChallengeReq ||
             raw_mt == MsgType::AuthTokenLoginReq)) {
            const std::string msg =
                "Client update required (server protocol v" + std::to_string(kProtocolVersion) + ")";
            send_bytes(src, encode_error_resp(ErrorRespMsg{0u, ErrorCode::ProtocolMismatch, msg}, client_ver));
        }
        return;
    }

    if (mt == MsgType::RelayInput) {
        handle_relay_input(src, data, len, now_ms);
        return;
    }

    switch (mt) {
        case MsgType::Ping: {
            PingMsg pm{};
            if (!decode_ping(data, len, pm)) {
                return;
            }
            send_bytes(src, encode_pong(PongMsg{pm.nonce, pm.client_time_ms, kProtocolVersion}));
            return;
        }

        case MsgType::Hello: {
            HelloMsg hm{};
            if (!decode_hello(data, len, hm)) {
                return;
            }
            std::string clean_name = sanitize_wire_text(hm.player_name, kMaxPlayerNameLen);
            if (clean_name.empty()) {
                clean_name = "Player";
            }

            ClientRecord* existing = nullptr;
            if (hm.session_nonce != 0u) {
                for (auto& kv : clients_) {
                    if (kv.second.session_nonce == hm.session_nonce && kv.second.is_guest != 0u) {
                        existing = &kv.second;
                        break;
                    }
                }
            }

            if (existing != nullptr) {
                existing->addr = src;
                existing->name = clean_name;
                existing->rules_checksum = hm.rules_checksum;
                existing->last_seen_ms = now_ms;
                send_bytes(src, encode_welcome(WelcomeMsg{hm.req_id, existing->client_id, cfg_.motd}));
                return;
            }

            if (clients_.size() >= cfg_.max_clients) {
                send_error(src, hm.req_id, ErrorCode::ServerFull, "Server is full");
                return;
            }

            const uint32_t cid = next_client_id_++;
            ClientRecord rec{};
            rec.client_id = cid;
            rec.account_id = 0u;
            rec.is_guest = 1u;
            rec.elo = kDefaultElo;
            rec.session_nonce = hm.session_nonce;
            rec.rules_checksum = hm.rules_checksum;
            rec.addr = src;
            rec.name = clean_name;
            rec.last_seen_ms = now_ms;
            clients_.emplace(cid, std::move(rec));
            send_bytes(src, encode_welcome(WelcomeMsg{hm.req_id, cid, cfg_.motd}));
            return;
        }

        case MsgType::AuthRegisterReq: {
            AuthRegisterReqMsg req{};
            if (!decode_auth_register_req(data, len, req)) {
                return;
            }
            const std::string lower = lowercase_ascii(req.username);
            for (auto& kv : clients_) {
                if (kv.second.addr == src && kv.second.last_auth_req_id == req.req_id &&
                    req.req_id != 0u && lowercase_ascii(kv.second.name) == lower) {
                    kv.second.last_seen_ms = now_ms;
                    send_bytes(src, encode_auth_result_resp(kv.second.last_auth_resp));
                    return;
                }
            }
            if (!is_valid_username(req.username)) {
                send_auth_error(src, req.req_id, ErrorCode::InvalidUsername, "Username must be 3-20 chars (A-Z, 0-9, _, -)");
                return;
            }
            if (store_.find_by_username(req.username) != nullptr) {
                send_auth_error(src, req.req_id, ErrorCode::UsernameTaken, "Username is already taken");
                return;
            }
            if (clients_.size() >= cfg_.max_clients) {
                send_auth_error(src, req.req_id, ErrorCode::ServerFull, "Server is full");
                return;
            }
            AccountRecord acc{};
            Bytes32 token{};
            std::string err{};
            if (!store_.register_account(req.username, req.salt, req.verifier, acc, token, err)) {
                send_auth_error(src, req.req_id, ErrorCode::InvalidRequest, err.empty() ? "Registration failed" : err);
                return;
            }
            complete_account_login(src, req.req_id, acc, true, token, req.rules_checksum, now_ms);
            return;
        }

        case MsgType::AuthChallengeReq: {
            AuthChallengeReqMsg req{};
            if (!decode_auth_challenge_req(data, len, req)) {
                return;
            }
            prune_challenges(now_ms);
            const AccountRecord* acc = store_.find_by_username(req.username);
            if (acc == nullptr) {
                AuthChallengeRespMsg resp{};
                resp.req_id = req.req_id;
                resp.found = 0u;
                resp.error_msg = "Invalid username or password";
                send_bytes(src, encode_auth_challenge_resp(resp));
                return;
            }
            const std::string key = challenge_key(src, acc->username);
            auto it = pending_challenges_.find(key);
            if (it != pending_challenges_.end() && it->second.req_id == req.req_id && req.req_id != 0u) {
                AuthChallengeRespMsg resp{};
                resp.req_id = req.req_id;
                resp.found = 1u;
                resp.salt = acc->salt;
                resp.nonce = it->second.nonce;
                send_bytes(src, encode_auth_challenge_resp(resp));
                return;
            }
            if (it == pending_challenges_.end() && pending_challenges_.size() >= kMaxPendingChallenges) {
                auto oldest = pending_challenges_.begin();
                for (auto cit = pending_challenges_.begin(); cit != pending_challenges_.end(); ++cit) {
                    if (cit->second.created_ms < oldest->second.created_ms) {
                        oldest = cit;
                    }
                }
                pending_challenges_.erase(oldest);
            }
            Bytes16 nonce{};
            if (!random_bytes(nonce.data(), nonce.size())) {
                AuthChallengeRespMsg resp{};
                resp.req_id = req.req_id;
                resp.found = 0u;
                resp.error_msg = "Server RNG failure";
                send_bytes(src, encode_auth_challenge_resp(resp));
                return;
            }
            pending_challenges_[key] = PendingChallenge{req.req_id, acc->account_id, nonce, now_ms};
            AuthChallengeRespMsg resp{};
            resp.req_id = req.req_id;
            resp.found = 1u;
            resp.salt = acc->salt;
            resp.nonce = nonce;
            send_bytes(src, encode_auth_challenge_resp(resp));
            return;
        }

        case MsgType::AuthLoginReq: {
            AuthLoginReqMsg req{};
            if (!decode_auth_login_req(data, len, req)) {
                return;
            }
            const std::string lower = lowercase_ascii(req.username);
            for (auto& kv : clients_) {
                if (kv.second.addr == src && kv.second.last_auth_req_id == req.req_id &&
                    req.req_id != 0u && lowercase_ascii(kv.second.name) == lower) {
                    kv.second.last_seen_ms = now_ms;
                    send_bytes(src, encode_auth_result_resp(kv.second.last_auth_resp));
                    return;
                }
            }
            const std::string key = challenge_key(src, req.username);
            auto it = pending_challenges_.find(key);
            if (it == pending_challenges_.end()) {
                send_auth_error(src, req.req_id, ErrorCode::AuthFailed, "Invalid username or password");
                return;
            }
            const PendingChallenge ch = it->second;
            pending_challenges_.erase(it);  // Strict one-time-use nonce
            if (now_ms > ch.created_ms && (now_ms - ch.created_ms) > kChallengeTtlMs) {
                send_auth_error(src, req.req_id, ErrorCode::AuthFailed, "Login challenge expired — try again");
                return;
            }
            const AccountRecord* acc = store_.find_by_id(ch.account_id);
            if (acc == nullptr) {
                send_auth_error(src, req.req_id, ErrorCode::AuthFailed, "Invalid username or password");
                return;
            }
            const Bytes32 expected = hmac_sha256(
                acc->verifier.data(), acc->verifier.size(),
                ch.nonce.data(), ch.nonce.size());
            if (!ct_equal_32(expected, req.proof)) {
                send_auth_error(src, req.req_id, ErrorCode::AuthFailed, "Invalid username or password");
                return;
            }
            Bytes32 token{};
            if (!store_.issue_new_token(acc->account_id, token)) {
                send_auth_error(src, req.req_id, ErrorCode::InvalidRequest, "Failed to issue session token");
                return;
            }
            const AccountRecord* refreshed = store_.find_by_id(acc->account_id);
            complete_account_login(
                src, req.req_id, refreshed != nullptr ? *refreshed : *acc,
                true, token, req.rules_checksum, now_ms);
            return;
        }

        case MsgType::AuthTokenLoginReq: {
            AuthTokenLoginReqMsg req{};
            if (!decode_auth_token_login_req(data, len, req)) {
                return;
            }
            const std::string lower = lowercase_ascii(req.username);
            for (auto& kv : clients_) {
                if (kv.second.addr == src && kv.second.last_auth_req_id == req.req_id &&
                    req.req_id != 0u && lowercase_ascii(kv.second.name) == lower) {
                    kv.second.last_seen_ms = now_ms;
                    send_bytes(src, encode_auth_result_resp(kv.second.last_auth_resp));
                    return;
                }
            }
            const AccountRecord* acc = store_.verify_token(req.username, req.token);
            if (acc == nullptr) {
                send_auth_error(src, req.req_id, ErrorCode::AuthFailed, "Saved session expired — please sign in");
                return;
            }
            complete_account_login(src, req.req_id, *acc, false, Bytes32{}, req.rules_checksum, now_ms);
            return;
        }

        case MsgType::Heartbeat: {
            HeartbeatMsg hb{};
            if (!decode_heartbeat(data, len, hb)) {
                return;
            }
            ClientRecord* c = find_authenticated_client(hb.client_id, src);
            if (c == nullptr) {
                return;
            }
            c->last_seen_ms = now_ms;
            const uint16_t old_ping = c->ping_ms;
            c->ping_ms = std::min<uint16_t>(hb.measured_ping_ms, static_cast<uint16_t>(9999u));
            send_bytes(src, encode_heartbeat_ack(HeartbeatAckMsg{hb.client_time_ms}));
            if (c->room_id != 0u) {
                auto rit = rooms_.find(c->room_id);
                if (rit != rooms_.end()) {
                    RoomRecord& room = rit->second;
                    const uint16_t ping_diff = (old_ping > c->ping_ms) ? (old_ping - c->ping_ms) : (c->ping_ms - old_ping);
                    if (room.in_match == 0u && ping_diff >= 4u &&
                        now_ms >= room.last_ping_broadcast_ms + 1000u) {
                        room.last_ping_broadcast_ms = now_ms;
                        ++room.revision;
                        broadcast_room_snapshot(room);
                    } else if (hb.last_seen_revision < room.revision) {
                        send_bytes(src, encode_room_snapshot(build_room_snapshot(room, 0u)));
                    }
                }
            }
            return;
        }

        case MsgType::ListRoomsReq: {
            ListRoomsReqMsg req{};
            if (!decode_list_rooms_req(data, len, req)) {
                return;
            }
            ClientRecord* c = find_authenticated_client(req.client_id, src);
            if (c == nullptr) {
                send_error(src, req.req_id, ErrorCode::InvalidRequest, "Not connected");
                return;
            }
            c->last_seen_ms = now_ms;

            RoomListRespMsg resp{};
            resp.req_id = req.req_id;
            std::vector<uint32_t> room_ids;
            room_ids.reserve(rooms_.size());
            for (const auto& kv : rooms_) {
                room_ids.push_back(kv.first);
            }
            std::sort(room_ids.begin(), room_ids.end());

            for (uint32_t rid : room_ids) {
                if (resp.rooms.size() >= kMaxRoomsPerList) {
                    break;
                }
                const RoomRecord& rm = rooms_.at(rid);
                RoomSummary rs{};
                rs.room_id = rm.room_id;
                rs.room_name = rm.room_name;
                auto hit = clients_.find(rm.host_client_id);
                rs.host_name = (hit != clients_.end()) ? hit->second.name : std::string("Host");
                rs.stage_id = rm.stage_id;
                rs.stocks = rm.stocks;
                rs.player_count = static_cast<uint8_t>(rm.members.size());
                rs.max_players = rm.max_players;
                rs.in_match = rm.in_match;
                rs.has_password = (rm.password_hash != 0u) ? 1u : 0u;
                rs.rules_checksum = rm.rules_checksum;
                rs.ranked = rm.ranked;
                rs.hazards_enabled = rm.hazards_enabled;
                rs.items_mode = rm.items_mode;
                rs.ultimates_enabled = rm.ultimates_enabled;
                resp.rooms.push_back(std::move(rs));
            }
            send_bytes(src, encode_room_list_resp(resp));
            return;
        }

        case MsgType::LeaderboardReq: {
            LeaderboardReqMsg req{};
            if (!decode_leaderboard_req(data, len, req)) {
                return;
            }
            ClientRecord* c = find_authenticated_client(req.client_id, src);
            if (c == nullptr) {
                send_error(src, req.req_id, ErrorCode::InvalidRequest, "Not connected");
                return;
            }
            c->last_seen_ms = now_ms;
            LeaderboardRespMsg resp{};
            resp.req_id = req.req_id;
            resp.total_accounts = static_cast<uint32_t>(store_.account_count());
            const auto top = store_.top_leaderboard(kMaxLeaderboardEntries);
            resp.entries.reserve(top.size());
            for (const StoreLeaderboardEntry& e : top) {
                LeaderboardEntry we{};
                we.rank = e.rank;
                we.username = e.username;
                we.elo = e.elo;
                we.wins = e.wins;
                we.losses = e.losses;
                we.draws = e.draws;
                we.favorite_char = e.favorite_char;
                resp.entries.push_back(std::move(we));
            }
            send_bytes(src, encode_leaderboard_resp(resp));
            return;
        }

        case MsgType::ProfileReq: {
            ProfileReqMsg req{};
            if (!decode_profile_req(data, len, req)) {
                return;
            }
            ClientRecord* c = find_authenticated_client(req.client_id, src);
            if (c == nullptr) {
                send_error(src, req.req_id, ErrorCode::InvalidRequest, "Not connected");
                return;
            }
            c->last_seen_ms = now_ms;
            std::string target = req.target_username;
            if (target.empty() && c->account_id != 0u) {
                target = c->name;
            }
            ProfileRespMsg resp{};
            resp.req_id = req.req_id;
            StoreProfileSummary prof{};
            std::vector<StoreRecentMatch> recent{};
            if (!target.empty() && store_.get_profile(target, prof, recent, kMaxRecentMatches)) {
                resp.found = 1u;
                resp.username = std::move(prof.username);
                resp.elo = prof.elo;
                resp.rank = prof.rank;
                resp.wins = prof.wins;
                resp.losses = prof.losses;
                resp.draws = prof.draws;
                resp.favorite_char = prof.favorite_char;
                resp.recent_matches.reserve(recent.size());
                for (StoreRecentMatch& rm : recent) {
                    RecentMatchSummary wrm{};
                    wrm.match_seq = rm.match_seq;
                    wrm.stage_id = rm.stage_id;
                    wrm.player_count = rm.player_count;
                    wrm.ranked = rm.ranked;
                    wrm.placement = rm.placement;
                    wrm.character_id = rm.character_id;
                    wrm.elo_delta = rm.elo_delta;
                    wrm.winner_name = std::move(rm.winner_name);
                    resp.recent_matches.push_back(std::move(wrm));
                }
            }
            send_bytes(src, encode_profile_resp(resp));
            return;
        }

        case MsgType::CreateRoomReq: {
            CreateRoomReqMsg req{};
            if (!decode_create_room_req(data, len, req)) {
                return;
            }
            ClientRecord* c = find_authenticated_client(req.client_id, src);
            if (c == nullptr) {
                send_error(src, req.req_id, ErrorCode::InvalidRequest, "Not connected");
                return;
            }
            c->last_seen_ms = now_ms;

            if (c->room_id != 0u && c->last_create_req_id == req.req_id) {
                auto rit = rooms_.find(c->room_id);
                if (rit != rooms_.end()) {
                    send_bytes(src, encode_room_snapshot(build_room_snapshot(rit->second, req.req_id)));
                    return;
                }
            }

            // Ranked room gating: signed-in account + official SimRules::defaults() required
            if (req.ranked != 0u) {
                if (c->account_id == 0u) {
                    send_error(src, req.req_id, ErrorCode::AccountRequired, "Sign in with an account to host Ranked matches");
                    return;
                }
                if (req.rules_checksum != default_rules_checksum_) {
                    send_error(src, req.req_id, ErrorCode::RulesMismatch, "Ranked rooms require Default Online Rules");
                    return;
                }
            }

            if (c->room_id != 0u) {
                remove_client_from_room(c->client_id, now_ms, false);
            }
            if (rooms_.size() >= cfg_.max_rooms) {
                send_error(src, req.req_id, ErrorCode::ServerFull, "Server room limit reached");
                return;
            }

            RoomRecord room{};
            room.room_id = next_room_id_++;
            room.revision = 1u;
            room.host_client_id = c->client_id;
            room.room_name = sanitize_wire_text(req.room_name, kMaxRoomNameLen);
            if (room.room_name.empty()) {
                room.room_name = c->name + "'s Room";
                room.room_name = sanitize_wire_text(room.room_name, kMaxRoomNameLen);
            }
            room.password_hash = req.password_hash;
            room.stage_id = static_cast<uint8_t>(std::min<uint32_t>(req.stage_id, static_cast<uint32_t>(sim::kStageCount - 1u)));
            room.stocks = static_cast<uint8_t>(std::clamp<int>(req.stocks, 1, 9));
            room.max_players = static_cast<uint8_t>(std::clamp<int>(req.max_players, 2, static_cast<int>(sim::kMaxPlayers)));
            room.input_delay = static_cast<uint8_t>(std::clamp<int>(req.input_delay, 1, 4));
            room.rules_checksum = req.rules_checksum;
            room.ranked = (req.ranked != 0u) ? 1u : 0u;
            room.hazards_enabled = (room.ranked != 0u) ? 0u : ((req.hazards_enabled != 0u) ? 1u : 0u);
            room.items_mode = (room.ranked != 0u)
                                  ? 0u
                                  : ((req.items_mode < sim::kItemsModeCount) ? req.items_mode : 2u);
            room.ultimates_enabled = (room.ranked != 0u) ? 0u : ((req.ultimates_enabled != 0u) ? 1u : 0u);

            RoomMember host_member{};
            host_member.client_id = c->client_id;
            host_member.slot_index = 0u;
            host_member.character_id = 0u;
            host_member.color_slot = 0u;
            host_member.ready = 0u;
            host_member.in_results = 0u;
            room.members.push_back(host_member);

            c->room_id = room.room_id;
            c->rules_checksum = req.rules_checksum;
            c->last_create_req_id = req.req_id;

            const uint32_t rid = room.room_id;
            rooms_.emplace(rid, std::move(room));
            broadcast_room_snapshot(rooms_.at(rid), req.req_id, c->client_id);
            return;
        }

        case MsgType::JoinRoomReq: {
            JoinRoomReqMsg req{};
            if (!decode_join_room_req(data, len, req)) {
                return;
            }
            ClientRecord* c = find_authenticated_client(req.client_id, src);
            if (c == nullptr) {
                send_error(src, req.req_id, ErrorCode::InvalidRequest, "Not connected");
                return;
            }
            c->last_seen_ms = now_ms;

            auto rit = rooms_.find(req.room_id);
            if (rit == rooms_.end()) {
                send_error(src, req.req_id, ErrorCode::RoomNotFound, "Room no longer exists");
                return;
            }
            RoomRecord& room = rit->second;

            if (c->room_id == room.room_id) {
                send_bytes(src, encode_room_snapshot(build_room_snapshot(room, req.req_id)));
                return;
            }
            if (room.in_match != 0u) {
                send_error(src, req.req_id, ErrorCode::RoomInMatch, "Match already in progress");
                return;
            }
            if (room.ranked != 0u && c->account_id == 0u) {
                send_error(src, req.req_id, ErrorCode::AccountRequired, "Sign in with an account to join Ranked matches");
                return;
            }
            if (room.members.size() >= room.max_players || room.members.size() >= sim::kMaxPlayers) {
                send_error(src, req.req_id, ErrorCode::RoomFull, "Room is full");
                return;
            }
            if (room.password_hash != 0u && room.password_hash != req.password_hash) {
                send_error(src, req.req_id, ErrorCode::WrongPassword, "Incorrect room password");
                return;
            }
            if (room.rules_checksum != req.rules_checksum) {
                send_error(
                    src, req.req_id, ErrorCode::RulesMismatch,
                    "Rules mismatch with host — enable Default Online Rules or match data/ files");
                return;
            }

            if (c->room_id != 0u) {
                remove_client_from_room(c->client_id, now_ms, false);
            }

            RoomMember member{};
            member.client_id = c->client_id;
            member.slot_index = static_cast<uint8_t>(room.members.size());
            member.character_id = 0u;
            member.color_slot = pick_free_color_slot(room);
            member.ready = 0u;
            member.in_results = 0u;
            room.members.push_back(member);
            c->room_id = room.room_id;
            c->rules_checksum = req.rules_checksum;
            ++room.revision;
            broadcast_room_snapshot(room, req.req_id, c->client_id);
            return;
        }

        case MsgType::LeaveRoomReq: {
            LeaveRoomReqMsg req{};
            if (!decode_leave_room_req(data, len, req)) {
                return;
            }
            ClientRecord* c = find_authenticated_client(req.client_id, src);
            if (c == nullptr) {
                return;
            }
            c->last_seen_ms = now_ms;
            if (c->room_id == req.room_id && c->room_id != 0u) {
                remove_client_from_room(c->client_id, now_ms, false);
            }
            send_bytes(src, encode_room_left_ack(RoomLeftAckMsg{req.req_id, req.room_id}));
            return;
        }

        case MsgType::LobbyMemberUpdateReq: {
            LobbyMemberUpdateReqMsg req{};
            if (!decode_lobby_member_update_req(data, len, req)) {
                return;
            }
            ClientRecord* c = find_authenticated_client(req.client_id, src);
            if (c == nullptr || c->room_id == 0u || c->room_id != req.room_id) {
                return;
            }
            c->last_seen_ms = now_ms;
            auto rit = rooms_.find(req.room_id);
            if (rit == rooms_.end() || rit->second.in_match != 0u) {
                return;
            }
            RoomRecord& room = rit->second;
            for (RoomMember& rm : room.members) {
                if (rm.client_id == c->client_id) {
                    rm.character_id = static_cast<uint8_t>(
                        std::min<uint32_t>(req.character_id, static_cast<uint32_t>(sim::kCharacterCount - 1u)));
                    rm.color_slot = static_cast<uint8_t>(req.color_slot % sim::kMaxPlayers);
                    rm.ready = (req.ready != 0u) ? 1u : 0u;
                    rm.in_results = 0u;
                    ++room.revision;
                    broadcast_room_snapshot(room);
                    break;
                }
            }
            return;
        }

        case MsgType::RoomSettingsReq: {
            RoomSettingsReqMsg req{};
            if (!decode_room_settings_req(data, len, req)) {
                return;
            }
            ClientRecord* c = find_authenticated_client(req.client_id, src);
            if (c == nullptr || c->room_id == 0u || c->room_id != req.room_id) {
                return;
            }
            c->last_seen_ms = now_ms;
            auto rit = rooms_.find(req.room_id);
            if (rit == rooms_.end() || rit->second.in_match != 0u) {
                return;
            }
            RoomRecord& room = rit->second;
            if (room.host_client_id != c->client_id) {
                return;
            }
            const uint8_t want_ranked = (req.ranked != 0u) ? 1u : 0u;
            if (want_ranked != 0u) {
                if (room.rules_checksum != default_rules_checksum_) {
                    send_error(src, 0u, ErrorCode::RulesMismatch, "Ranked rooms require Default Online Rules");
                    return;
                }
                for (const RoomMember& rm : room.members) {
                    auto mit = clients_.find(rm.client_id);
                    if (mit == clients_.end() || mit->second.account_id == 0u) {
                        send_error(src, 0u, ErrorCode::AccountRequired, "All players must be signed in for Ranked mode");
                        return;
                    }
                }
            }
            room.stage_id = static_cast<uint8_t>(std::min<uint32_t>(req.stage_id, static_cast<uint32_t>(sim::kStageCount - 1u)));
            room.stocks = static_cast<uint8_t>(std::clamp<int>(req.stocks, 1, 9));
            room.max_players = static_cast<uint8_t>(std::clamp<int>(
                req.max_players,
                std::max<int>(2, static_cast<int>(room.members.size())),
                static_cast<int>(sim::kMaxPlayers)));
            room.input_delay = static_cast<uint8_t>(std::clamp<int>(req.input_delay, 1, 4));
            room.ranked = want_ranked;
            room.hazards_enabled = (want_ranked != 0u) ? 0u : ((req.hazards_enabled != 0u) ? 1u : 0u);
            room.items_mode = (want_ranked != 0u)
                                  ? 0u
                                  : ((req.items_mode < sim::kItemsModeCount) ? req.items_mode : 2u);
            room.ultimates_enabled = (want_ranked != 0u) ? 0u : ((req.ultimates_enabled != 0u) ? 1u : 0u);
            for (RoomMember& rm : room.members) {
                if (rm.client_id != room.host_client_id) {
                    rm.ready = 0u;
                }
            }
            ++room.revision;
            broadcast_room_snapshot(room);
            return;
        }

        case MsgType::LobbyChatReq: {
            LobbyChatReqMsg req{};
            if (!decode_lobby_chat_req(data, len, req)) {
                return;
            }
            ClientRecord* c = find_authenticated_client(req.client_id, src);
            if (c == nullptr || c->room_id == 0u || c->room_id != req.room_id) {
                return;
            }
            c->last_seen_ms = now_ms;
            const std::string clean = sanitize_wire_text(req.text, kMaxChatTextLen);
            if (clean.empty()) {
                return;
            }
            auto rit = rooms_.find(req.room_id);
            if (rit == rooms_.end()) {
                return;
            }
            LobbyChatBroadcastMsg bmsg{};
            bmsg.room_id = req.room_id;
            bmsg.sender_client_id = c->client_id;
            bmsg.sender_name = c->name;
            bmsg.text = clean;
            const std::vector<uint8_t> wire = encode_lobby_chat_msg(bmsg);
            for (const RoomMember& rm : rit->second.members) {
                auto mit = clients_.find(rm.client_id);
                if (mit != clients_.end()) {
                    send_bytes(mit->second.addr, wire);
                }
            }
            return;
        }

        case MsgType::StartMatchReq: {
            StartMatchReqMsg req{};
            if (!decode_start_match_req(data, len, req)) {
                return;
            }
            ClientRecord* c = find_authenticated_client(req.client_id, src);
            if (c == nullptr || c->room_id == 0u || c->room_id != req.room_id) {
                send_error(src, req.req_id, ErrorCode::RoomNotFound, "Not in room");
                return;
            }
            c->last_seen_ms = now_ms;
            auto rit = rooms_.find(req.room_id);
            if (rit == rooms_.end()) {
                send_error(src, req.req_id, ErrorCode::RoomNotFound, "Room not found");
                return;
            }
            RoomRecord& room = rit->second;
            if (room.host_client_id != c->client_id) {
                send_error(src, req.req_id, ErrorCode::NotHost, "Only the host can start the match");
                return;
            }
            if (room.in_match != 0u) {
                if (room.last_start_req_id == req.req_id) {
                    send_bytes(src, encode_match_start(room.active_match));
                }
                return;
            }
            if (room.members.size() < 2u) {
                send_error(src, req.req_id, ErrorCode::NotReady, "Need at least 2 players to start");
                return;
            }
            for (const RoomMember& rm : room.members) {
                if (rm.in_results != 0u) {
                    send_error(src, req.req_id, ErrorCode::NotReady, "Waiting for all players to return from results");
                    return;
                }
                if (rm.client_id != room.host_client_id && rm.ready == 0u) {
                    send_error(src, req.req_id, ErrorCode::NotReady, "All players must be Ready");
                    return;
                }
                if (room.ranked != 0u) {
                    auto mit = clients_.find(rm.client_id);
                    if (mit == clients_.end() || mit->second.account_id == 0u) {
                        send_error(src, req.req_id, ErrorCode::AccountRequired, "All players must be signed in for Ranked");
                        return;
                    }
                }
            }

            ++room.match_id;
            room.in_match = 1u;
            room.last_start_req_id = req.req_id;
            room.post_match_grace_until_ms = 0u;
            room.match_start_last_retry_ms = now_ms;
            room.match_start_deadline_ms = now_ms + 5000u;
            room.match_end_submissions.clear();
            room.consensus_deadline_ms = 0u;
            room.match_rated_committed = false;
            room.last_match_rated = MatchRatedMsg{};
            room.active_match_account_ids.fill(0u);

            uint32_t seed = static_cast<uint32_t>(
                (now_ms & 0xFFFFFFFFu) ^ (room.room_id * 0x9E3779B9u) ^ (room.match_id * 0x85EBCA6Bu) ^
                (seed_counter_++ * 0xC2B2AE35u));
            if (seed == 0u) {
                seed = 0xED6ECA5Eu;
            }

            MatchStartMsg ms{};
            ms.room_id = room.room_id;
            ms.match_id = room.match_id;
            ms.match_seed = seed;
            ms.stage_id = room.stage_id;
            ms.stocks = room.stocks;
            ms.input_delay = room.input_delay;
            ms.rules_checksum = room.rules_checksum;
            ms.ranked = room.ranked;
            ms.hazards_enabled = room.hazards_enabled;
            ms.items_mode = room.items_mode;
            ms.ultimates_enabled = room.ultimates_enabled;
            ms.slots.reserve(room.members.size());
            for (std::size_t i = 0u; i < room.members.size(); ++i) {
                RoomMember& rm = room.members[i];
                rm.slot_index = static_cast<uint8_t>(i);
                rm.acked_match_start = false;
                rm.in_results = 0u;
                MatchStartSlot sl{};
                sl.client_id = rm.client_id;
                sl.slot_index = rm.slot_index;
                sl.character_id = rm.character_id;
                sl.color_slot = rm.color_slot;
                auto mit = clients_.find(rm.client_id);
                sl.name = (mit != clients_.end()) ? mit->second.name : std::string("Player");
                if (mit != clients_.end() && i < sim::kMaxPlayers) {
                    room.active_match_account_ids[i] = mit->second.account_id;
                }
                ms.slots.push_back(std::move(sl));
            }
            room.active_match = ms;
            ++room.revision;

            const std::vector<uint8_t> ms_wire = encode_match_start(ms);
            for (const RoomMember& rm : room.members) {
                auto mit = clients_.find(rm.client_id);
                if (mit != clients_.end()) {
                    send_bytes(mit->second.addr, ms_wire);
                }
            }
            broadcast_room_snapshot(room);
            return;
        }

        case MsgType::MatchStartAck: {
            MatchStartAckMsg ack{};
            if (!decode_match_start_ack(data, len, ack)) {
                return;
            }
            ClientRecord* c = find_authenticated_client(ack.client_id, src);
            if (c == nullptr || c->room_id != ack.room_id) {
                return;
            }
            c->last_seen_ms = now_ms;
            auto rit = rooms_.find(ack.room_id);
            if (rit == rooms_.end() || rit->second.match_id != ack.match_id) {
                return;
            }
            for (RoomMember& rm : rit->second.members) {
                if (rm.client_id == c->client_id) {
                    rm.acked_match_start = true;
                    break;
                }
            }
            return;
        }

        case MsgType::MatchEndReq: {
            MatchEndReqMsg req{};
            if (!decode_match_end_req(data, len, req)) {
                return;
            }
            ClientRecord* c = find_authenticated_client(req.client_id, src);
            if (c == nullptr || c->room_id == 0u || c->room_id != req.room_id) {
                return;
            }
            c->last_seen_ms = now_ms;
            auto rit = rooms_.find(req.room_id);
            if (rit == rooms_.end() || rit->second.match_id != req.match_id) {
                return;
            }
            RoomRecord& room = rit->second;

            // Verify sender was an actual participant of active_match
            bool is_participant = false;
            for (const MatchStartSlot& ms_sl : room.active_match.slots) {
                if (ms_sl.client_id == c->client_id) {
                    is_participant = true;
                    break;
                }
            }
            if (!is_participant) {
                return;
            }

            // Self-healing retry: if MatchRated already committed for this match_id, re-send it immediately
            if (room.match_rated_committed) {
                send_bytes(src, encode_match_rated(room.last_match_rated));
                if (room.in_match == 0u) {
                    send_bytes(src, encode_room_snapshot(build_room_snapshot(room, 0u)));
                }
                return;
            }

            if (room.in_match != 0u) {
                room.in_match = 0u;
                room.post_match_grace_until_ms = now_ms + cfg_.post_match_relay_grace_ms;
                room.consensus_deadline_ms = now_ms + kConsensusDeadlineMs;
                for (RoomMember& rm : room.members) {
                    rm.ready = 0u;
                    rm.in_results = 1u;
                    rm.acked_match_start = false;
                }
                ++room.revision;
                broadcast_room_snapshot(room);
            }

            const std::size_t expected_players = room.active_match.slots.size();
            if (expected_players < 2u || req.player_count != static_cast<uint8_t>(expected_players)) {
                return;
            }

            // Deduplicate per client_id (a single client can never self-agree)
            for (const MatchEndSubmission& sub : room.match_end_submissions) {
                if (sub.client_id == c->client_id) {
                    return;
                }
            }

            MatchEndSubmission sub{};
            sub.client_id = c->client_id;
            sub.winner_slot = req.winner_slot;
            sub.final_frame = req.final_frame;
            sub.final_checksum = req.final_checksum;
            sub.player_count = req.player_count;
            sub.placements = req.placements;
            sub.remaining_stocks = req.remaining_stocks;
            room.match_end_submissions.push_back(sub);

            // Count distinct participants agreeing on (winner_slot, final_frame, final_checksum, placements[0..N-1])
            std::size_t agree_count = 0u;
            for (const MatchEndSubmission& other : room.match_end_submissions) {
                bool match =
                    other.winner_slot == sub.winner_slot &&
                    other.final_frame == sub.final_frame &&
                    other.final_checksum == sub.final_checksum &&
                    other.player_count == sub.player_count;
                if (match) {
                    for (uint8_t i = 0u; i < sub.player_count; ++i) {
                        if (other.placements[i] != sub.placements[i]) {
                            match = false;
                            break;
                        }
                    }
                }
                if (match) {
                    ++agree_count;
                }
            }

            if (agree_count >= 2u) {
                MatchRecordInput mri{};
                mri.timestamp_unix_s = wall_unix_seconds();
                mri.stage_id = room.active_match.stage_id;
                mri.stocks = room.active_match.stocks;
                mri.ranked = room.ranked;
                mri.player_count = static_cast<uint8_t>(expected_players);
                mri.winner_slot = sub.winner_slot;
                mri.final_frame = sub.final_frame;
                for (uint8_t i = 0u; i < mri.player_count; ++i) {
                    const MatchStartSlot& ms = room.active_match.slots[i];
                    MatchRecordSlotInput si{};
                    si.slot_index = ms.slot_index;
                    si.account_id = room.active_match_account_ids[i];
                    si.username = ms.name;
                    si.character_id = ms.character_id;
                    si.placement = sub.placements[i];
                    si.remaining_stocks = sub.remaining_stocks[i];
                    mri.slots[i] = std::move(si);
                }

                MatchRatedBroadcastData rated{};
                if (!store_.record_completed_match(mri, rated)) {
                    std::fprintf(
                        stderr,
                        "[edgecase_server] Failed to persist match result for room=%u match=%u; marking unverified.\n",
                        room.room_id,
                        room.match_id);
                    commit_unverified_match(room);
                    return;
                }

                // Refresh live ELO/record on all connected clients whose accounts participated
                for (auto& kv : clients_) {
                    if (kv.second.account_id != 0u) {
                        if (const AccountRecord* updated = store_.find_by_id(kv.second.account_id)) {
                            kv.second.elo = updated->elo;
                            kv.second.wins = updated->wins;
                            kv.second.losses = updated->losses;
                            kv.second.draws = updated->draws;
                        }
                    }
                }

                MatchRatedMsg mr{};
                mr.room_id = room.room_id;
                mr.match_id = room.match_id;
                mr.ranked = rated.ranked;
                mr.consensus_ok = 1u;
                mr.slot_count = rated.slot_count;
                for (uint8_t i = 0u; i < rated.slot_count; ++i) {
                    mr.slots[i] = MatchRatedSlot{
                        rated.slots[i].slot_index,
                        rated.slots[i].account_id,
                        rated.slots[i].elo_before,
                        rated.slots[i].elo_after,
                        rated.slots[i].elo_delta,
                    };
                }
                room.last_match_rated = mr;
                room.match_rated_committed = true;
                room.consensus_deadline_ms = 0u;
                broadcast_match_rated(room, mr);
                ++room.revision;
                broadcast_room_snapshot(room);
            } else if (room.match_end_submissions.size() >= expected_players) {
                // Every participant submitted and no 2 agreed (e.g. 2P desync conflict)
                commit_unverified_match(room);
            }
            return;
        }

        case MsgType::ReturnToLobbyReq: {
            ReturnToLobbyReqMsg req{};
            if (!decode_return_to_lobby_req(data, len, req)) {
                return;
            }
            ClientRecord* c = find_authenticated_client(req.client_id, src);
            if (c == nullptr || c->room_id == 0u || c->room_id != req.room_id) {
                return;
            }
            c->last_seen_ms = now_ms;
            auto rit = rooms_.find(req.room_id);
            if (rit == rooms_.end()) {
                return;
            }
            RoomRecord& room = rit->second;
            if (room.in_match != 0u || req.match_id != room.match_id) {
                return;
            }
            // Note: ReturnToLobbyReq intentionally preserves post_match_grace_until_ms and consensus!
            bool changed = false;
            for (RoomMember& rm : room.members) {
                if (rm.client_id == c->client_id) {
                    if (rm.in_results != 0u) {
                        rm.in_results = 0u;
                        changed = true;
                    }
                    break;
                }
            }
            if (changed) {
                ++room.revision;
                broadcast_room_snapshot(room);
            } else {
                send_bytes(src, encode_room_snapshot(build_room_snapshot(room, 0u)));
            }
            return;
        }

        default:
            return;
    }
}

void OnlineServer::tick_timeouts_and_retries(uint64_t now_ms) {
    // 1. Prune silent clients past client_timeout_ms
    std::vector<uint32_t> expired;
    for (const auto& kv : clients_) {
        if (now_ms > kv.second.last_seen_ms &&
            (now_ms - kv.second.last_seen_ms) >= cfg_.client_timeout_ms) {
            expired.push_back(kv.first);
        }
    }
    for (uint32_t cid : expired) {
        remove_client_from_room(cid, now_ms, true);
        clients_.erase(cid);
    }

    // 2. Prune expired auth challenges
    prune_challenges(now_ms);

    // 3. Re-send MatchStart to unacked members AND resolve expired consensus deadlines
    for (auto& kv : rooms_) {
        RoomRecord& room = kv.second;

        if (!room.match_rated_committed &&
            room.consensus_deadline_ms != 0u &&
            now_ms >= room.consensus_deadline_ms) {
            commit_unverified_match(room);
        }

        if (room.in_match == 0u) {
            continue;
        }
        if (now_ms > room.match_start_deadline_ms) {
            continue;
        }
        if (now_ms >= room.match_start_last_retry_ms + 150u) {
            bool any_unacked = false;
            for (const RoomMember& rm : room.members) {
                if (!rm.acked_match_start) {
                    any_unacked = true;
                    break;
                }
            }
            if (any_unacked) {
                room.match_start_last_retry_ms = now_ms;
                const std::vector<uint8_t> ms_wire = encode_match_start(room.active_match);
                for (const RoomMember& rm : room.members) {
                    if (!rm.acked_match_start) {
                        auto cit = clients_.find(rm.client_id);
                        if (cit != clients_.end()) {
                            send_bytes(cit->second.addr, ms_wire);
                        }
                    }
                }
            }
        }
    }
}

void OnlineServer::poll_once(uint64_t now_ms) {
    if (!socket_.is_open()) {
        return;
    }
    std::array<uint8_t, kMaxDatagramBytes + 64u> buf{};
    NetAddress src{};
    std::size_t n = 0u;
    for (int iter = 0; iter < 512; ++iter) {
        if (!socket_.recv_from(src, buf.data(), buf.size(), n)) {
            break;
        }
        handle_packet(src, buf.data(), n, now_ms);
    }
    tick_timeouts_and_retries(now_ms);
}

}  // namespace edgecase::net

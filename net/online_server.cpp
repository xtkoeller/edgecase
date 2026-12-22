#include "net/online_server.hpp"

#include "sim/character.hpp"
#include "sim/stage.hpp"

#include <algorithm>
#include <array>
#include <utility>

namespace edgecase::net {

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
    return socket_.bind(cfg_.port, cfg_.bind_host);
}

void OnlineServer::stop() noexcept {
    socket_.close();
    clients_.clear();
    rooms_.clear();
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

    // Reassign contiguous lobby slot indices and migrate host if needed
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
        // Resolve departing player's fixed match slot from active_match (never the repacked lobby index)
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

    // Route strictly through immutable active_match.slots so lobby membership changes can never remap slots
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

    // Overwrite sender_player with server-verified match slot index (anti-spoof) and forward zero-alloc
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
        return;
    }

    // Fast path for 60 Hz rollback relay packets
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

            // Re-identify existing client by session_nonce (idempotent Hello retry or NAT rebind)
            ClientRecord* existing = nullptr;
            if (hm.session_nonce != 0u) {
                for (auto& kv : clients_) {
                    if (kv.second.session_nonce == hm.session_nonce) {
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
            rec.session_nonce = hm.session_nonce;
            rec.rules_checksum = hm.rules_checksum;
            rec.addr = src;
            rec.name = clean_name;
            rec.last_seen_ms = now_ms;
            clients_.emplace(cid, std::move(rec));
            send_bytes(src, encode_welcome(WelcomeMsg{hm.req_id, cid, cfg_.motd}));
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
                resp.rooms.push_back(std::move(rs));
            }
            send_bytes(src, encode_room_list_resp(resp));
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

            // Idempotent CreateRoomReq retry check
            if (c->room_id != 0u && c->last_create_req_id == req.req_id) {
                auto rit = rooms_.find(c->room_id);
                if (rit != rooms_.end()) {
                    send_bytes(src, encode_room_snapshot(build_room_snapshot(rit->second, req.req_id)));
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

            // Idempotent retry if client is already inside this room
            if (c->room_id == room.room_id) {
                send_bytes(src, encode_room_snapshot(build_room_snapshot(room, req.req_id)));
                return;
            }
            if (room.in_match != 0u) {
                send_error(src, req.req_id, ErrorCode::RoomInMatch, "Match already in progress");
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
            room.stage_id = static_cast<uint8_t>(std::min<uint32_t>(req.stage_id, static_cast<uint32_t>(sim::kStageCount - 1u)));
            room.stocks = static_cast<uint8_t>(std::clamp<int>(req.stocks, 1, 9));
            room.max_players = static_cast<uint8_t>(std::clamp<int>(
                req.max_players,
                std::max<int>(2, static_cast<int>(room.members.size())),
                static_cast<int>(sim::kMaxPlayers)));
            room.input_delay = static_cast<uint8_t>(std::clamp<int>(req.input_delay, 1, 4));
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
            }

            ++room.match_id;
            room.in_match = 1u;
            room.last_start_req_id = req.req_id;
            room.post_match_grace_until_ms = 0u;
            room.match_start_last_retry_ms = now_ms;
            room.match_start_deadline_ms = now_ms + 5000u;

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
            if (room.in_match != 0u) {
                room.in_match = 0u;
                room.post_match_grace_until_ms = now_ms + cfg_.post_match_relay_grace_ms;
                for (RoomMember& rm : room.members) {
                    rm.ready = 0u;
                    rm.in_results = 1u;
                    rm.acked_match_start = false;
                }
                ++room.revision;
                broadcast_room_snapshot(room);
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

    // 2. Re-send MatchStart to unacked members every 150 ms up to 5 s
    for (auto& kv : rooms_) {
        RoomRecord& room = kv.second;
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

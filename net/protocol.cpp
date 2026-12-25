#include "net/protocol.hpp"

#include "sim/input.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <utility>

namespace edgecase::net {

namespace {

constexpr std::array<uint8_t, 4> kMagic = {'E', 'D', 'G', 'C'};

class ByteWriter {
public:
    explicit ByteWriter(MsgType type) {
        buf_.reserve(160u);
        write_u8(kMagic[0]);
        write_u8(kMagic[1]);
        write_u8(kMagic[2]);
        write_u8(kMagic[3]);
        write_u8(kProtocolVersion);
        write_u8(static_cast<uint8_t>(type));
        write_u16(0u);
    }

    void write_u8(uint8_t v) { buf_.push_back(v); }
    void write_i8(int8_t v) { buf_.push_back(static_cast<uint8_t>(v)); }

    void write_u16(uint16_t v) {
        buf_.push_back(static_cast<uint8_t>(v & 0xFFu));
        buf_.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
    }

    void write_i16(int16_t v) {
        write_u16(static_cast<uint16_t>(v));
    }

    void write_u32(uint32_t v) {
        buf_.push_back(static_cast<uint8_t>(v & 0xFFu));
        buf_.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
        buf_.push_back(static_cast<uint8_t>((v >> 16u) & 0xFFu));
        buf_.push_back(static_cast<uint8_t>((v >> 24u) & 0xFFu));
    }

    void write_i32(int32_t v) {
        write_u32(static_cast<uint32_t>(v));
    }

    void write_u64(uint64_t v) {
        for (unsigned shift = 0u; shift < 64u; shift += 8u) {
            buf_.push_back(static_cast<uint8_t>((v >> shift) & 0xFFu));
        }
    }

    void write_bytes(const uint8_t* src, std::size_t n) {
        if (n > 0u && src != nullptr) {
            buf_.insert(buf_.end(), src, src + n);
        }
    }

    void write_str(std::string_view s, std::size_t max_len) {
        const std::string clean = sanitize_wire_text(s, max_len);
        const uint8_t n = static_cast<uint8_t>(std::min<std::size_t>(clean.size(), 255u));
        write_u8(n);
        for (uint8_t i = 0u; i < n; ++i) {
            buf_.push_back(static_cast<uint8_t>(clean[i]));
        }
    }

    [[nodiscard]] std::vector<uint8_t> take() { return std::move(buf_); }

private:
    std::vector<uint8_t> buf_{};
};

class ByteReader {
public:
    ByteReader(const uint8_t* data, std::size_t len, MsgType expected) noexcept
        : data_(data), len_(len) {
        MsgType actual{};
        if (!peek_header(data, len, actual) || actual != expected) {
            ok_ = false;
            return;
        }
        pos_ = kHeaderBytes;
    }

    [[nodiscard]] bool ok() const noexcept { return ok_; }
    [[nodiscard]] std::size_t remaining() const noexcept { return (pos_ <= len_) ? (len_ - pos_) : 0u; }

    bool read_u8(uint8_t& out) noexcept {
        if (!ok_ || remaining() < 1u) {
            ok_ = false;
            return false;
        }
        out = data_[pos_++];
        return true;
    }

    bool read_i8(int8_t& out) noexcept {
        uint8_t raw = 0u;
        if (!read_u8(raw)) {
            return false;
        }
        out = static_cast<int8_t>(raw);
        return true;
    }

    bool read_u16(uint16_t& out) noexcept {
        if (!ok_ || remaining() < 2u) {
            ok_ = false;
            return false;
        }
        out = static_cast<uint16_t>(data_[pos_]) |
              static_cast<uint16_t>(static_cast<uint16_t>(data_[pos_ + 1u]) << 8u);
        pos_ += 2u;
        return true;
    }

    bool read_i16(int16_t& out) noexcept {
        uint16_t raw = 0u;
        if (!read_u16(raw)) {
            return false;
        }
        out = static_cast<int16_t>(raw);
        return true;
    }

    bool read_u32(uint32_t& out) noexcept {
        if (!ok_ || remaining() < 4u) {
            ok_ = false;
            return false;
        }
        out = static_cast<uint32_t>(data_[pos_]) |
              (static_cast<uint32_t>(data_[pos_ + 1u]) << 8u) |
              (static_cast<uint32_t>(data_[pos_ + 2u]) << 16u) |
              (static_cast<uint32_t>(data_[pos_ + 3u]) << 24u);
        pos_ += 4u;
        return true;
    }

    bool read_i32(int32_t& out) noexcept {
        uint32_t raw = 0u;
        if (!read_u32(raw)) {
            return false;
        }
        out = static_cast<int32_t>(raw);
        return true;
    }

    bool read_u64(uint64_t& out) noexcept {
        if (!ok_ || remaining() < 8u) {
            ok_ = false;
            return false;
        }
        uint64_t acc = 0u;
        for (unsigned i = 0u; i < 8u; ++i) {
            acc |= (static_cast<uint64_t>(data_[pos_ + i]) << (i * 8u));
        }
        pos_ += 8u;
        out = acc;
        return true;
    }

    bool read_bytes(uint8_t* dst, std::size_t n) noexcept {
        if (!ok_ || remaining() < n) {
            ok_ = false;
            return false;
        }
        if (n > 0u) {
            std::memcpy(dst, data_ + pos_, n);
            pos_ += n;
        }
        return true;
    }

    bool read_str(std::string& out, std::size_t max_len) {
        uint8_t n = 0u;
        if (!read_u8(n) || n > max_len || remaining() < n) {
            ok_ = false;
            return false;
        }
        std::string raw(reinterpret_cast<const char*>(data_ + pos_), n);
        pos_ += n;
        out = sanitize_wire_text(raw, max_len);
        return true;
    }

    [[nodiscard]] bool finish() const noexcept { return ok_ && remaining() == 0u; }

private:
    const uint8_t* data_{nullptr};
    std::size_t len_{0u};
    std::size_t pos_{0u};
    bool ok_{true};
};

inline void put_u16_le(uint8_t* p, uint16_t v) noexcept {
    p[0] = static_cast<uint8_t>(v & 0xFFu);
    p[1] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
}

inline void put_u32_le(uint8_t* p, uint32_t v) noexcept {
    p[0] = static_cast<uint8_t>(v & 0xFFu);
    p[1] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
    p[2] = static_cast<uint8_t>((v >> 16u) & 0xFFu);
    p[3] = static_cast<uint8_t>((v >> 24u) & 0xFFu);
}

inline void put_u64_le(uint8_t* p, uint64_t v) noexcept {
    for (unsigned i = 0u; i < 8u; ++i) {
        p[i] = static_cast<uint8_t>((v >> (i * 8u)) & 0xFFu);
    }
}

}  // namespace

std::string sanitize_wire_text(std::string_view text, std::size_t max_len) {
    std::string out;
    out.reserve(std::min(text.size(), max_len));
    for (char ch : text) {
        const unsigned char uch = static_cast<unsigned char>(ch);
        if (uch >= 0x20u && uch <= 0x7Eu) {
            out.push_back(ch);
            if (out.size() >= max_len) {
                break;
            }
        }
    }
    return out;
}

uint64_t hash_room_password(std::string_view pass) noexcept {
    if (pass.empty()) {
        return 0u;
    }
    constexpr uint64_t kSalt = 0xED6ECA5E51A7F00DULL;
    uint64_t h = 14695981039346656037ULL ^ kSalt;
    for (char ch : pass) {
        h ^= static_cast<uint8_t>(ch);
        h *= 1099511628211ULL;
    }
    return (h == 0u) ? 1u : h;
}

bool peek_header_any_version(
    const uint8_t* data,
    std::size_t len,
    uint8_t& out_version,
    MsgType& out_type) noexcept {
    if (data == nullptr || len < kHeaderBytes || len > kMaxDatagramBytes) {
        return false;
    }
    if (data[0] != kMagic[0] || data[1] != kMagic[1] || data[2] != kMagic[2] || data[3] != kMagic[3]) {
        return false;
    }
    const uint8_t raw_type = data[5];
    if (raw_type < static_cast<uint8_t>(MsgType::Ping) || raw_type > static_cast<uint8_t>(MsgType::ProfileResp)) {
        return false;
    }
    out_version = data[4];
    out_type = static_cast<MsgType>(raw_type);
    return true;
}

bool peek_header(const uint8_t* data, std::size_t len, MsgType& out_type) noexcept {
    uint8_t ver = 0u;
    if (!peek_header_any_version(data, len, ver, out_type)) {
        return false;
    }
    return ver == kProtocolVersion;
}

std::vector<uint8_t> encode_ping(const PingMsg& m) {
    ByteWriter w(MsgType::Ping);
    w.write_u32(m.nonce);
    w.write_u32(m.client_time_ms);
    return w.take();
}

bool decode_ping(const uint8_t* data, std::size_t len, PingMsg& out) {
    ByteReader r(data, len, MsgType::Ping);
    r.read_u32(out.nonce);
    r.read_u32(out.client_time_ms);
    return r.finish();
}

std::vector<uint8_t> encode_pong(const PongMsg& m) {
    ByteWriter w(MsgType::Pong);
    w.write_u32(m.nonce);
    w.write_u32(m.client_time_ms);
    w.write_u8(m.server_protocol);
    return w.take();
}

bool decode_pong(const uint8_t* data, std::size_t len, PongMsg& out) {
    ByteReader r(data, len, MsgType::Pong);
    r.read_u32(out.nonce);
    r.read_u32(out.client_time_ms);
    r.read_u8(out.server_protocol);
    return r.finish();
}

std::vector<uint8_t> encode_hello(const HelloMsg& m) {
    ByteWriter w(MsgType::Hello);
    w.write_u32(m.req_id);
    w.write_u64(m.session_nonce);
    w.write_u64(m.rules_checksum);
    w.write_str(m.player_name, kMaxPlayerNameLen);
    return w.take();
}

bool decode_hello(const uint8_t* data, std::size_t len, HelloMsg& out) {
    ByteReader r(data, len, MsgType::Hello);
    r.read_u32(out.req_id);
    r.read_u64(out.session_nonce);
    r.read_u64(out.rules_checksum);
    r.read_str(out.player_name, kMaxPlayerNameLen);
    return r.finish();
}

std::vector<uint8_t> encode_welcome(const WelcomeMsg& m) {
    ByteWriter w(MsgType::Welcome);
    w.write_u32(m.req_id);
    w.write_u32(m.client_id);
    w.write_str(m.motd, kMaxMotdLen);
    return w.take();
}

bool decode_welcome(const uint8_t* data, std::size_t len, WelcomeMsg& out) {
    ByteReader r(data, len, MsgType::Welcome);
    r.read_u32(out.req_id);
    r.read_u32(out.client_id);
    r.read_str(out.motd, kMaxMotdLen);
    return r.finish();
}

std::vector<uint8_t> encode_heartbeat(const HeartbeatMsg& m) {
    ByteWriter w(MsgType::Heartbeat);
    w.write_u32(m.client_id);
    w.write_u32(m.room_id);
    w.write_u32(m.client_time_ms);
    w.write_u32(m.last_seen_revision);
    w.write_u16(m.measured_ping_ms);
    return w.take();
}

bool decode_heartbeat(const uint8_t* data, std::size_t len, HeartbeatMsg& out) {
    ByteReader r(data, len, MsgType::Heartbeat);
    r.read_u32(out.client_id);
    r.read_u32(out.room_id);
    r.read_u32(out.client_time_ms);
    r.read_u32(out.last_seen_revision);
    r.read_u16(out.measured_ping_ms);
    return r.finish();
}

std::vector<uint8_t> encode_heartbeat_ack(const HeartbeatAckMsg& m) {
    ByteWriter w(MsgType::HeartbeatAck);
    w.write_u32(m.client_time_ms);
    return w.take();
}

bool decode_heartbeat_ack(const uint8_t* data, std::size_t len, HeartbeatAckMsg& out) {
    ByteReader r(data, len, MsgType::HeartbeatAck);
    r.read_u32(out.client_time_ms);
    return r.finish();
}

std::vector<uint8_t> encode_list_rooms_req(const ListRoomsReqMsg& m) {
    ByteWriter w(MsgType::ListRoomsReq);
    w.write_u32(m.client_id);
    w.write_u32(m.req_id);
    return w.take();
}

bool decode_list_rooms_req(const uint8_t* data, std::size_t len, ListRoomsReqMsg& out) {
    ByteReader r(data, len, MsgType::ListRoomsReq);
    r.read_u32(out.client_id);
    r.read_u32(out.req_id);
    return r.finish();
}

std::vector<uint8_t> encode_room_list_resp(const RoomListRespMsg& m) {
    ByteWriter w(MsgType::RoomListResp);
    w.write_u32(m.req_id);
    const std::size_t cnt = std::min(m.rooms.size(), kMaxRoomsPerList);
    w.write_u8(static_cast<uint8_t>(cnt));
    for (std::size_t i = 0u; i < cnt; ++i) {
        const RoomSummary& rs = m.rooms[i];
        w.write_u32(rs.room_id);
        w.write_str(rs.room_name, kMaxRoomNameLen);
        w.write_str(rs.host_name, kMaxPlayerNameLen);
        w.write_u8(rs.stage_id);
        w.write_u8(rs.stocks);
        w.write_u8(rs.player_count);
        w.write_u8(rs.max_players);
        w.write_u8(rs.in_match);
        w.write_u8(rs.has_password);
        w.write_u64(rs.rules_checksum);
        w.write_u8(rs.ranked);
        w.write_u8(rs.hazards_enabled);
        w.write_u8(rs.items_mode);
        w.write_u8(rs.ultimates_enabled);
    }
    return w.take();
}

bool decode_room_list_resp(const uint8_t* data, std::size_t len, RoomListRespMsg& out) {
    ByteReader r(data, len, MsgType::RoomListResp);
    r.read_u32(out.req_id);
    uint8_t cnt = 0u;
    if (!r.read_u8(cnt) || cnt > kMaxRoomsPerList) {
        return false;
    }
    out.rooms.clear();
    out.rooms.reserve(cnt);
    for (uint8_t i = 0u; i < cnt; ++i) {
        RoomSummary rs{};
        r.read_u32(rs.room_id);
        r.read_str(rs.room_name, kMaxRoomNameLen);
        r.read_str(rs.host_name, kMaxPlayerNameLen);
        r.read_u8(rs.stage_id);
        r.read_u8(rs.stocks);
        r.read_u8(rs.player_count);
        r.read_u8(rs.max_players);
        r.read_u8(rs.in_match);
        r.read_u8(rs.has_password);
        r.read_u64(rs.rules_checksum);
        r.read_u8(rs.ranked);
        r.read_u8(rs.hazards_enabled);
        r.read_u8(rs.items_mode);
        r.read_u8(rs.ultimates_enabled);
        if (!r.ok()) {
            return false;
        }
        out.rooms.push_back(std::move(rs));
    }
    return r.finish();
}

std::vector<uint8_t> encode_create_room_req(const CreateRoomReqMsg& m) {
    ByteWriter w(MsgType::CreateRoomReq);
    w.write_u32(m.client_id);
    w.write_u32(m.req_id);
    w.write_str(m.room_name, kMaxRoomNameLen);
    w.write_u64(m.password_hash);
    w.write_u8(m.stage_id);
    w.write_u8(m.stocks);
    w.write_u8(m.max_players);
    w.write_u8(m.input_delay);
    w.write_u64(m.rules_checksum);
    w.write_u8(m.ranked);
    w.write_u8(m.hazards_enabled);
    w.write_u8(m.items_mode);
    w.write_u8(m.ultimates_enabled);
    return w.take();
}

bool decode_create_room_req(const uint8_t* data, std::size_t len, CreateRoomReqMsg& out) {
    ByteReader r(data, len, MsgType::CreateRoomReq);
    r.read_u32(out.client_id);
    r.read_u32(out.req_id);
    r.read_str(out.room_name, kMaxRoomNameLen);
    r.read_u64(out.password_hash);
    r.read_u8(out.stage_id);
    r.read_u8(out.stocks);
    r.read_u8(out.max_players);
    r.read_u8(out.input_delay);
    r.read_u64(out.rules_checksum);
    r.read_u8(out.ranked);
    r.read_u8(out.hazards_enabled);
    r.read_u8(out.items_mode);
    r.read_u8(out.ultimates_enabled);
    return r.finish();
}

std::vector<uint8_t> encode_join_room_req(const JoinRoomReqMsg& m) {
    ByteWriter w(MsgType::JoinRoomReq);
    w.write_u32(m.client_id);
    w.write_u32(m.req_id);
    w.write_u32(m.room_id);
    w.write_u64(m.password_hash);
    w.write_u64(m.rules_checksum);
    return w.take();
}

bool decode_join_room_req(const uint8_t* data, std::size_t len, JoinRoomReqMsg& out) {
    ByteReader r(data, len, MsgType::JoinRoomReq);
    r.read_u32(out.client_id);
    r.read_u32(out.req_id);
    r.read_u32(out.room_id);
    r.read_u64(out.password_hash);
    r.read_u64(out.rules_checksum);
    return r.finish();
}

std::vector<uint8_t> encode_leave_room_req(const LeaveRoomReqMsg& m) {
    ByteWriter w(MsgType::LeaveRoomReq);
    w.write_u32(m.client_id);
    w.write_u32(m.req_id);
    w.write_u32(m.room_id);
    return w.take();
}

bool decode_leave_room_req(const uint8_t* data, std::size_t len, LeaveRoomReqMsg& out) {
    ByteReader r(data, len, MsgType::LeaveRoomReq);
    r.read_u32(out.client_id);
    r.read_u32(out.req_id);
    r.read_u32(out.room_id);
    return r.finish();
}

std::vector<uint8_t> encode_room_left_ack(const RoomLeftAckMsg& m) {
    ByteWriter w(MsgType::RoomLeftAck);
    w.write_u32(m.req_id);
    w.write_u32(m.room_id);
    return w.take();
}

bool decode_room_left_ack(const uint8_t* data, std::size_t len, RoomLeftAckMsg& out) {
    ByteReader r(data, len, MsgType::RoomLeftAck);
    r.read_u32(out.req_id);
    r.read_u32(out.room_id);
    return r.finish();
}

std::vector<uint8_t> encode_lobby_member_update_req(const LobbyMemberUpdateReqMsg& m) {
    ByteWriter w(MsgType::LobbyMemberUpdateReq);
    w.write_u32(m.client_id);
    w.write_u32(m.room_id);
    w.write_u8(m.character_id);
    w.write_u8(m.color_slot);
    w.write_u8(m.ready);
    return w.take();
}

bool decode_lobby_member_update_req(const uint8_t* data, std::size_t len, LobbyMemberUpdateReqMsg& out) {
    ByteReader r(data, len, MsgType::LobbyMemberUpdateReq);
    r.read_u32(out.client_id);
    r.read_u32(out.room_id);
    r.read_u8(out.character_id);
    r.read_u8(out.color_slot);
    r.read_u8(out.ready);
    return r.finish();
}

std::vector<uint8_t> encode_room_settings_req(const RoomSettingsReqMsg& m) {
    ByteWriter w(MsgType::RoomSettingsReq);
    w.write_u32(m.client_id);
    w.write_u32(m.room_id);
    w.write_u8(m.stage_id);
    w.write_u8(m.stocks);
    w.write_u8(m.max_players);
    w.write_u8(m.input_delay);
    w.write_u8(m.ranked);
    w.write_u8(m.hazards_enabled);
    w.write_u8(m.items_mode);
    w.write_u8(m.ultimates_enabled);
    return w.take();
}

bool decode_room_settings_req(const uint8_t* data, std::size_t len, RoomSettingsReqMsg& out) {
    ByteReader r(data, len, MsgType::RoomSettingsReq);
    r.read_u32(out.client_id);
    r.read_u32(out.room_id);
    r.read_u8(out.stage_id);
    r.read_u8(out.stocks);
    r.read_u8(out.max_players);
    r.read_u8(out.input_delay);
    r.read_u8(out.ranked);
    r.read_u8(out.hazards_enabled);
    r.read_u8(out.items_mode);
    r.read_u8(out.ultimates_enabled);
    return r.finish();
}

std::vector<uint8_t> encode_lobby_chat_req(const LobbyChatReqMsg& m) {
    ByteWriter w(MsgType::LobbyChatReq);
    w.write_u32(m.client_id);
    w.write_u32(m.room_id);
    w.write_str(m.text, kMaxChatTextLen);
    return w.take();
}

bool decode_lobby_chat_req(const uint8_t* data, std::size_t len, LobbyChatReqMsg& out) {
    ByteReader r(data, len, MsgType::LobbyChatReq);
    r.read_u32(out.client_id);
    r.read_u32(out.room_id);
    r.read_str(out.text, kMaxChatTextLen);
    return r.finish();
}

std::vector<uint8_t> encode_lobby_chat_msg(const LobbyChatBroadcastMsg& m) {
    ByteWriter w(MsgType::LobbyChatMsg);
    w.write_u32(m.room_id);
    w.write_u32(m.sender_client_id);
    w.write_str(m.sender_name, kMaxPlayerNameLen);
    w.write_str(m.text, kMaxChatTextLen);
    return w.take();
}

bool decode_lobby_chat_msg(const uint8_t* data, std::size_t len, LobbyChatBroadcastMsg& out) {
    ByteReader r(data, len, MsgType::LobbyChatMsg);
    r.read_u32(out.room_id);
    r.read_u32(out.sender_client_id);
    r.read_str(out.sender_name, kMaxPlayerNameLen);
    r.read_str(out.text, kMaxChatTextLen);
    return r.finish();
}

std::vector<uint8_t> encode_start_match_req(const StartMatchReqMsg& m) {
    ByteWriter w(MsgType::StartMatchReq);
    w.write_u32(m.client_id);
    w.write_u32(m.req_id);
    w.write_u32(m.room_id);
    return w.take();
}

bool decode_start_match_req(const uint8_t* data, std::size_t len, StartMatchReqMsg& out) {
    ByteReader r(data, len, MsgType::StartMatchReq);
    r.read_u32(out.client_id);
    r.read_u32(out.req_id);
    r.read_u32(out.room_id);
    return r.finish();
}

std::vector<uint8_t> encode_match_start(const MatchStartMsg& m) {
    ByteWriter w(MsgType::MatchStart);
    w.write_u32(m.room_id);
    w.write_u32(m.match_id);
    w.write_u32(m.match_seed);
    w.write_u8(m.stage_id);
    w.write_u8(m.stocks);
    w.write_u8(m.input_delay);
    w.write_u64(m.rules_checksum);
    w.write_u8(m.ranked);
    w.write_u8(m.hazards_enabled);
    w.write_u8(m.items_mode);
    w.write_u8(m.ultimates_enabled);
    const std::size_t cnt = std::min<std::size_t>(m.slots.size(), sim::kMaxPlayers);
    w.write_u8(static_cast<uint8_t>(cnt));
    for (std::size_t i = 0u; i < cnt; ++i) {
        const MatchStartSlot& s = m.slots[i];
        w.write_u32(s.client_id);
        w.write_u8(s.slot_index);
        w.write_u8(s.character_id);
        w.write_u8(s.color_slot);
        w.write_str(s.name, kMaxPlayerNameLen);
    }
    return w.take();
}

bool decode_match_start(const uint8_t* data, std::size_t len, MatchStartMsg& out) {
    ByteReader r(data, len, MsgType::MatchStart);
    r.read_u32(out.room_id);
    r.read_u32(out.match_id);
    r.read_u32(out.match_seed);
    r.read_u8(out.stage_id);
    r.read_u8(out.stocks);
    r.read_u8(out.input_delay);
    r.read_u64(out.rules_checksum);
    r.read_u8(out.ranked);
    r.read_u8(out.hazards_enabled);
    r.read_u8(out.items_mode);
    r.read_u8(out.ultimates_enabled);
    uint8_t cnt = 0u;
    if (!r.read_u8(cnt) || cnt > sim::kMaxPlayers) {
        return false;
    }
    out.slots.clear();
    out.slots.reserve(cnt);
    for (uint8_t i = 0u; i < cnt; ++i) {
        MatchStartSlot s{};
        r.read_u32(s.client_id);
        r.read_u8(s.slot_index);
        r.read_u8(s.character_id);
        r.read_u8(s.color_slot);
        r.read_str(s.name, kMaxPlayerNameLen);
        if (!r.ok()) {
            return false;
        }
        out.slots.push_back(std::move(s));
    }
    return r.finish();
}

std::vector<uint8_t> encode_match_start_ack(const MatchStartAckMsg& m) {
    ByteWriter w(MsgType::MatchStartAck);
    w.write_u32(m.client_id);
    w.write_u32(m.room_id);
    w.write_u32(m.match_id);
    return w.take();
}

bool decode_match_start_ack(const uint8_t* data, std::size_t len, MatchStartAckMsg& out) {
    ByteReader r(data, len, MsgType::MatchStartAck);
    r.read_u32(out.client_id);
    r.read_u32(out.room_id);
    r.read_u32(out.match_id);
    return r.finish();
}

std::size_t encode_relay_input_into(const RelayInputMsg& m, uint8_t* dst, std::size_t cap) noexcept {
    const uint8_t cnt = std::min<uint8_t>(m.packet.count, static_cast<uint8_t>(kRedundantInputCount));
    const std::size_t total = kHeaderBytes + 13u + 23u + static_cast<std::size_t>(cnt) * 4u;
    if (dst == nullptr || cap < total) {
        return 0u;
    }
    dst[0] = kMagic[0];
    dst[1] = kMagic[1];
    dst[2] = kMagic[2];
    dst[3] = kMagic[3];
    dst[4] = kProtocolVersion;
    dst[5] = static_cast<uint8_t>(MsgType::RelayInput);
    dst[6] = 0u;
    dst[7] = 0u;
    std::size_t pos = kHeaderBytes;
    put_u32_le(dst + pos, m.room_id); pos += 4u;
    put_u32_le(dst + pos, m.match_id); pos += 4u;
    put_u32_le(dst + pos, m.sender_client_id); pos += 4u;
    dst[pos++] = m.dest_slot;
    put_u64_le(dst + pos, m.packet.sync_checksum); pos += 8u;
    put_u32_le(dst + pos, m.packet.latest_frame); pos += 4u;
    put_u32_le(dst + pos, m.packet.ack_frame); pos += 4u;
    put_u32_le(dst + pos, m.packet.sync_frame); pos += 4u;
    dst[pos++] = m.packet.sender_player;
    dst[pos++] = cnt;
    dst[pos++] = static_cast<uint8_t>(m.packet.local_frame_advantage);
    for (uint8_t i = 0u; i < cnt; ++i) {
        put_u16_le(dst + pos, m.packet.inputs[i].buttons); pos += 2u;
        dst[pos++] = static_cast<uint8_t>(m.packet.inputs[i].stick_x);
        dst[pos++] = static_cast<uint8_t>(m.packet.inputs[i].stick_y);
    }
    return pos;
}

std::vector<uint8_t> encode_relay_input(const RelayInputMsg& m) {
    std::array<uint8_t, 128> tmp{};
    const std::size_t n = encode_relay_input_into(m, tmp.data(), tmp.size());
    return std::vector<uint8_t>(tmp.data(), tmp.data() + n);
}

bool decode_relay_input(const uint8_t* data, std::size_t len, RelayInputMsg& out) {
    ByteReader r(data, len, MsgType::RelayInput);
    out = RelayInputMsg{};
    r.read_u32(out.room_id);
    r.read_u32(out.match_id);
    r.read_u32(out.sender_client_id);
    r.read_u8(out.dest_slot);
    r.read_u64(out.packet.sync_checksum);
    r.read_u32(out.packet.latest_frame);
    r.read_u32(out.packet.ack_frame);
    r.read_u32(out.packet.sync_frame);
    r.read_u8(out.packet.sender_player);
    r.read_u8(out.packet.count);
    r.read_i8(out.packet.local_frame_advantage);
    if (!r.ok() || out.packet.count > static_cast<uint8_t>(kRedundantInputCount)) {
        return false;
    }
    for (uint8_t i = 0u; i < out.packet.count; ++i) {
        r.read_u16(out.packet.inputs[i].buttons);
        r.read_i8(out.packet.inputs[i].stick_x);
        r.read_i8(out.packet.inputs[i].stick_y);
    }
    return r.finish();
}

std::vector<uint8_t> encode_peer_disconnected(const PeerDisconnectedMsg& m) {
    ByteWriter w(MsgType::PeerDisconnected);
    w.write_u32(m.room_id);
    w.write_u32(m.match_id);
    w.write_u8(m.slot_index);
    w.write_str(m.player_name, kMaxPlayerNameLen);
    return w.take();
}

bool decode_peer_disconnected(const uint8_t* data, std::size_t len, PeerDisconnectedMsg& out) {
    ByteReader r(data, len, MsgType::PeerDisconnected);
    r.read_u32(out.room_id);
    r.read_u32(out.match_id);
    r.read_u8(out.slot_index);
    r.read_str(out.player_name, kMaxPlayerNameLen);
    return r.finish();
}

std::vector<uint8_t> encode_match_end_req(const MatchEndReqMsg& m) {
    ByteWriter w(MsgType::MatchEndReq);
    w.write_u32(m.client_id);
    w.write_u32(m.room_id);
    w.write_u32(m.match_id);
    w.write_u8(m.winner_slot);
    w.write_u32(m.final_frame);
    w.write_u64(m.final_checksum);
    w.write_u8(m.player_count);
    w.write_bytes(m.placements.data(), m.placements.size());
    w.write_bytes(m.remaining_stocks.data(), m.remaining_stocks.size());
    return w.take();
}

bool decode_match_end_req(const uint8_t* data, std::size_t len, MatchEndReqMsg& out) {
    ByteReader r(data, len, MsgType::MatchEndReq);
    r.read_u32(out.client_id);
    r.read_u32(out.room_id);
    r.read_u32(out.match_id);
    r.read_u8(out.winner_slot);
    r.read_u32(out.final_frame);
    r.read_u64(out.final_checksum);
    r.read_u8(out.player_count);
    r.read_bytes(out.placements.data(), out.placements.size());
    r.read_bytes(out.remaining_stocks.data(), out.remaining_stocks.size());
    if (!r.ok() || out.player_count > sim::kMaxPlayers) {
        return false;
    }
    return r.finish();
}

std::vector<uint8_t> encode_return_to_lobby_req(const ReturnToLobbyReqMsg& m) {
    ByteWriter w(MsgType::ReturnToLobbyReq);
    w.write_u32(m.client_id);
    w.write_u32(m.room_id);
    w.write_u32(m.match_id);
    return w.take();
}

bool decode_return_to_lobby_req(const uint8_t* data, std::size_t len, ReturnToLobbyReqMsg& out) {
    ByteReader r(data, len, MsgType::ReturnToLobbyReq);
    r.read_u32(out.client_id);
    r.read_u32(out.room_id);
    r.read_u32(out.match_id);
    return r.finish();
}

std::vector<uint8_t> encode_room_snapshot(const RoomSnapshotMsg& m) {
    ByteWriter w(MsgType::RoomSnapshot);
    w.write_u32(m.req_id);
    w.write_u32(m.revision);
    w.write_u32(m.room_id);
    w.write_u32(m.host_client_id);
    w.write_str(m.room_name, kMaxRoomNameLen);
    w.write_u8(m.stage_id);
    w.write_u8(m.stocks);
    w.write_u8(m.max_players);
    w.write_u8(m.input_delay);
    w.write_u8(m.in_match);
    w.write_u8(m.has_password);
    w.write_u32(m.match_id);
    w.write_u64(m.rules_checksum);
    w.write_u8(m.ranked);
    w.write_u8(m.hazards_enabled);
    w.write_u8(m.items_mode);
    w.write_u8(m.ultimates_enabled);
    const std::size_t cnt = std::min<std::size_t>(m.members.size(), sim::kMaxPlayers);
    w.write_u8(static_cast<uint8_t>(cnt));
    for (std::size_t i = 0u; i < cnt; ++i) {
        const LobbyMemberInfo& mi = m.members[i];
        w.write_u32(mi.client_id);
        w.write_u8(mi.slot_index);
        w.write_u8(mi.character_id);
        w.write_u8(mi.color_slot);
        w.write_u8(mi.ready);
        w.write_u8(mi.in_results);
        w.write_u16(mi.ping_ms);
        w.write_str(mi.name, kMaxPlayerNameLen);
        w.write_u32(mi.account_id);
        w.write_i32(mi.elo);
        w.write_u8(mi.is_guest);
    }
    return w.take();
}

bool decode_room_snapshot(const uint8_t* data, std::size_t len, RoomSnapshotMsg& out) {
    ByteReader r(data, len, MsgType::RoomSnapshot);
    r.read_u32(out.req_id);
    r.read_u32(out.revision);
    r.read_u32(out.room_id);
    r.read_u32(out.host_client_id);
    r.read_str(out.room_name, kMaxRoomNameLen);
    r.read_u8(out.stage_id);
    r.read_u8(out.stocks);
    r.read_u8(out.max_players);
    r.read_u8(out.input_delay);
    r.read_u8(out.in_match);
    r.read_u8(out.has_password);
    r.read_u32(out.match_id);
    r.read_u64(out.rules_checksum);
    r.read_u8(out.ranked);
    r.read_u8(out.hazards_enabled);
    r.read_u8(out.items_mode);
    r.read_u8(out.ultimates_enabled);
    uint8_t cnt = 0u;
    if (!r.read_u8(cnt) || cnt > sim::kMaxPlayers) {
        return false;
    }
    out.members.clear();
    out.members.reserve(cnt);
    for (uint8_t i = 0u; i < cnt; ++i) {
        LobbyMemberInfo mi{};
        r.read_u32(mi.client_id);
        r.read_u8(mi.slot_index);
        r.read_u8(mi.character_id);
        r.read_u8(mi.color_slot);
        r.read_u8(mi.ready);
        r.read_u8(mi.in_results);
        r.read_u16(mi.ping_ms);
        r.read_str(mi.name, kMaxPlayerNameLen);
        r.read_u32(mi.account_id);
        r.read_i32(mi.elo);
        r.read_u8(mi.is_guest);
        if (!r.ok()) {
            return false;
        }
        out.members.push_back(std::move(mi));
    }
    return r.finish();
}

std::vector<uint8_t> encode_error_resp(const ErrorRespMsg& m, uint8_t header_version) {
    ByteWriter w(MsgType::ErrorResp);
    w.write_u32(m.req_id);
    w.write_u8(static_cast<uint8_t>(m.code));
    w.write_str(m.message, kMaxErrorMsgLen);
    std::vector<uint8_t> bytes = w.take();
    if (bytes.size() >= kHeaderBytes) {
        bytes[4] = header_version;
    }
    return bytes;
}

bool decode_error_resp(const uint8_t* data, std::size_t len, ErrorRespMsg& out) {
    ByteReader r(data, len, MsgType::ErrorResp);
    r.read_u32(out.req_id);
    uint8_t raw_code = 0u;
    if (!r.read_u8(raw_code) || raw_code > static_cast<uint8_t>(ErrorCode::InvalidUsername)) {
        return false;
    }
    out.code = static_cast<ErrorCode>(raw_code);
    r.read_str(out.message, kMaxErrorMsgLen);
    return r.finish();
}

std::vector<uint8_t> encode_auth_register_req(const AuthRegisterReqMsg& m) {
    ByteWriter w(MsgType::AuthRegisterReq);
    w.write_u32(m.req_id);
    w.write_str(m.username, kMaxPlayerNameLen);
    w.write_bytes(m.salt.data(), m.salt.size());
    w.write_bytes(m.verifier.data(), m.verifier.size());
    w.write_u64(m.rules_checksum);
    return w.take();
}

bool decode_auth_register_req(const uint8_t* data, std::size_t len, AuthRegisterReqMsg& out) {
    ByteReader r(data, len, MsgType::AuthRegisterReq);
    r.read_u32(out.req_id);
    r.read_str(out.username, kMaxPlayerNameLen);
    r.read_bytes(out.salt.data(), out.salt.size());
    r.read_bytes(out.verifier.data(), out.verifier.size());
    r.read_u64(out.rules_checksum);
    return r.finish();
}

std::vector<uint8_t> encode_auth_challenge_req(const AuthChallengeReqMsg& m) {
    ByteWriter w(MsgType::AuthChallengeReq);
    w.write_u32(m.req_id);
    w.write_str(m.username, kMaxPlayerNameLen);
    return w.take();
}

bool decode_auth_challenge_req(const uint8_t* data, std::size_t len, AuthChallengeReqMsg& out) {
    ByteReader r(data, len, MsgType::AuthChallengeReq);
    r.read_u32(out.req_id);
    r.read_str(out.username, kMaxPlayerNameLen);
    return r.finish();
}

std::vector<uint8_t> encode_auth_challenge_resp(const AuthChallengeRespMsg& m) {
    ByteWriter w(MsgType::AuthChallengeResp);
    w.write_u32(m.req_id);
    w.write_u8(m.found);
    w.write_bytes(m.salt.data(), m.salt.size());
    w.write_bytes(m.nonce.data(), m.nonce.size());
    w.write_str(m.error_msg, kMaxErrorMsgLen);
    return w.take();
}

bool decode_auth_challenge_resp(const uint8_t* data, std::size_t len, AuthChallengeRespMsg& out) {
    ByteReader r(data, len, MsgType::AuthChallengeResp);
    r.read_u32(out.req_id);
    r.read_u8(out.found);
    r.read_bytes(out.salt.data(), out.salt.size());
    r.read_bytes(out.nonce.data(), out.nonce.size());
    r.read_str(out.error_msg, kMaxErrorMsgLen);
    return r.finish();
}

std::vector<uint8_t> encode_auth_login_req(const AuthLoginReqMsg& m) {
    ByteWriter w(MsgType::AuthLoginReq);
    w.write_u32(m.req_id);
    w.write_str(m.username, kMaxPlayerNameLen);
    w.write_bytes(m.proof.data(), m.proof.size());
    w.write_u64(m.rules_checksum);
    return w.take();
}

bool decode_auth_login_req(const uint8_t* data, std::size_t len, AuthLoginReqMsg& out) {
    ByteReader r(data, len, MsgType::AuthLoginReq);
    r.read_u32(out.req_id);
    r.read_str(out.username, kMaxPlayerNameLen);
    r.read_bytes(out.proof.data(), out.proof.size());
    r.read_u64(out.rules_checksum);
    return r.finish();
}

std::vector<uint8_t> encode_auth_token_login_req(const AuthTokenLoginReqMsg& m) {
    ByteWriter w(MsgType::AuthTokenLoginReq);
    w.write_u32(m.req_id);
    w.write_str(m.username, kMaxPlayerNameLen);
    w.write_bytes(m.token.data(), m.token.size());
    w.write_u64(m.rules_checksum);
    return w.take();
}

bool decode_auth_token_login_req(const uint8_t* data, std::size_t len, AuthTokenLoginReqMsg& out) {
    ByteReader r(data, len, MsgType::AuthTokenLoginReq);
    r.read_u32(out.req_id);
    r.read_str(out.username, kMaxPlayerNameLen);
    r.read_bytes(out.token.data(), out.token.size());
    r.read_u64(out.rules_checksum);
    return r.finish();
}

std::vector<uint8_t> encode_auth_result_resp(const AuthResultRespMsg& m) {
    ByteWriter w(MsgType::AuthResultResp);
    w.write_u32(m.req_id);
    w.write_u8(m.ok);
    w.write_u8(static_cast<uint8_t>(m.error_code));
    w.write_u32(m.client_id);
    w.write_u32(m.account_id);
    w.write_i32(m.elo);
    w.write_u32(m.wins);
    w.write_u32(m.losses);
    w.write_u32(m.draws);
    w.write_u8(m.is_guest);
    w.write_str(m.username, kMaxPlayerNameLen);
    w.write_u8(m.has_token);
    w.write_bytes(m.session_token.data(), m.session_token.size());
    w.write_str(m.motd, kMaxMotdLen);
    w.write_str(m.error_msg, kMaxErrorMsgLen);
    return w.take();
}

bool decode_auth_result_resp(const uint8_t* data, std::size_t len, AuthResultRespMsg& out) {
    ByteReader r(data, len, MsgType::AuthResultResp);
    r.read_u32(out.req_id);
    r.read_u8(out.ok);
    uint8_t raw_code = 0u;
    if (!r.read_u8(raw_code) || raw_code > static_cast<uint8_t>(ErrorCode::InvalidUsername)) {
        return false;
    }
    out.error_code = static_cast<ErrorCode>(raw_code);
    r.read_u32(out.client_id);
    r.read_u32(out.account_id);
    r.read_i32(out.elo);
    r.read_u32(out.wins);
    r.read_u32(out.losses);
    r.read_u32(out.draws);
    r.read_u8(out.is_guest);
    r.read_str(out.username, kMaxPlayerNameLen);
    r.read_u8(out.has_token);
    r.read_bytes(out.session_token.data(), out.session_token.size());
    r.read_str(out.motd, kMaxMotdLen);
    r.read_str(out.error_msg, kMaxErrorMsgLen);
    return r.finish();
}

std::vector<uint8_t> encode_match_rated(const MatchRatedMsg& m) {
    ByteWriter w(MsgType::MatchRated);
    w.write_u32(m.room_id);
    w.write_u32(m.match_id);
    w.write_u8(m.ranked);
    w.write_u8(m.consensus_ok);
    const uint8_t cnt = std::min<uint8_t>(m.slot_count, static_cast<uint8_t>(sim::kMaxPlayers));
    w.write_u8(cnt);
    for (uint8_t i = 0u; i < cnt; ++i) {
        const MatchRatedSlot& s = m.slots[i];
        w.write_u8(s.slot_index);
        w.write_u32(s.account_id);
        w.write_i32(s.elo_before);
        w.write_i32(s.elo_after);
        w.write_i16(s.elo_delta);
    }
    return w.take();
}

bool decode_match_rated(const uint8_t* data, std::size_t len, MatchRatedMsg& out) {
    ByteReader r(data, len, MsgType::MatchRated);
    out = MatchRatedMsg{};
    r.read_u32(out.room_id);
    r.read_u32(out.match_id);
    r.read_u8(out.ranked);
    r.read_u8(out.consensus_ok);
    r.read_u8(out.slot_count);
    if (!r.ok() || out.slot_count > sim::kMaxPlayers) {
        return false;
    }
    for (uint8_t i = 0u; i < out.slot_count; ++i) {
        MatchRatedSlot& s = out.slots[i];
        r.read_u8(s.slot_index);
        r.read_u32(s.account_id);
        r.read_i32(s.elo_before);
        r.read_i32(s.elo_after);
        r.read_i16(s.elo_delta);
    }
    return r.finish();
}

std::vector<uint8_t> encode_leaderboard_req(const LeaderboardReqMsg& m) {
    ByteWriter w(MsgType::LeaderboardReq);
    w.write_u32(m.client_id);
    w.write_u32(m.req_id);
    return w.take();
}

bool decode_leaderboard_req(const uint8_t* data, std::size_t len, LeaderboardReqMsg& out) {
    ByteReader r(data, len, MsgType::LeaderboardReq);
    r.read_u32(out.client_id);
    r.read_u32(out.req_id);
    return r.finish();
}

std::vector<uint8_t> encode_leaderboard_resp(const LeaderboardRespMsg& m) {
    ByteWriter w(MsgType::LeaderboardResp);
    w.write_u32(m.req_id);
    w.write_u32(m.total_accounts);
    const std::size_t cnt = std::min(m.entries.size(), kMaxLeaderboardEntries);
    w.write_u8(static_cast<uint8_t>(cnt));
    for (std::size_t i = 0u; i < cnt; ++i) {
        const LeaderboardEntry& e = m.entries[i];
        w.write_u16(e.rank);
        w.write_str(e.username, kMaxPlayerNameLen);
        w.write_i32(e.elo);
        w.write_u32(e.wins);
        w.write_u32(e.losses);
        w.write_u32(e.draws);
        w.write_u8(e.favorite_char);
    }
    return w.take();
}

bool decode_leaderboard_resp(const uint8_t* data, std::size_t len, LeaderboardRespMsg& out) {
    ByteReader r(data, len, MsgType::LeaderboardResp);
    r.read_u32(out.req_id);
    r.read_u32(out.total_accounts);
    uint8_t cnt = 0u;
    if (!r.read_u8(cnt) || cnt > kMaxLeaderboardEntries) {
        return false;
    }
    out.entries.clear();
    out.entries.reserve(cnt);
    for (uint8_t i = 0u; i < cnt; ++i) {
        LeaderboardEntry e{};
        r.read_u16(e.rank);
        r.read_str(e.username, kMaxPlayerNameLen);
        r.read_i32(e.elo);
        r.read_u32(e.wins);
        r.read_u32(e.losses);
        r.read_u32(e.draws);
        r.read_u8(e.favorite_char);
        if (!r.ok()) {
            return false;
        }
        out.entries.push_back(std::move(e));
    }
    return r.finish();
}

std::vector<uint8_t> encode_profile_req(const ProfileReqMsg& m) {
    ByteWriter w(MsgType::ProfileReq);
    w.write_u32(m.client_id);
    w.write_u32(m.req_id);
    w.write_str(m.target_username, kMaxPlayerNameLen);
    return w.take();
}

bool decode_profile_req(const uint8_t* data, std::size_t len, ProfileReqMsg& out) {
    ByteReader r(data, len, MsgType::ProfileReq);
    r.read_u32(out.client_id);
    r.read_u32(out.req_id);
    r.read_str(out.target_username, kMaxPlayerNameLen);
    return r.finish();
}

std::vector<uint8_t> encode_profile_resp(const ProfileRespMsg& m) {
    ByteWriter w(MsgType::ProfileResp);
    w.write_u32(m.req_id);
    w.write_u8(m.found);
    w.write_str(m.username, kMaxPlayerNameLen);
    w.write_i32(m.elo);
    w.write_u32(m.rank);
    w.write_u32(m.wins);
    w.write_u32(m.losses);
    w.write_u32(m.draws);
    w.write_u8(m.favorite_char);
    const std::size_t cnt = std::min(m.recent_matches.size(), kMaxRecentMatches);
    w.write_u8(static_cast<uint8_t>(cnt));
    for (std::size_t i = 0u; i < cnt; ++i) {
        const RecentMatchSummary& rm = m.recent_matches[i];
        w.write_u32(rm.match_seq);
        w.write_u8(rm.stage_id);
        w.write_u8(rm.player_count);
        w.write_u8(rm.ranked);
        w.write_u8(rm.placement);
        w.write_u8(rm.character_id);
        w.write_i16(rm.elo_delta);
        w.write_str(rm.winner_name, kMaxPlayerNameLen);
    }
    return w.take();
}

bool decode_profile_resp(const uint8_t* data, std::size_t len, ProfileRespMsg& out) {
    ByteReader r(data, len, MsgType::ProfileResp);
    r.read_u32(out.req_id);
    r.read_u8(out.found);
    r.read_str(out.username, kMaxPlayerNameLen);
    r.read_i32(out.elo);
    r.read_u32(out.rank);
    r.read_u32(out.wins);
    r.read_u32(out.losses);
    r.read_u32(out.draws);
    r.read_u8(out.favorite_char);
    uint8_t cnt = 0u;
    if (!r.read_u8(cnt) || cnt > kMaxRecentMatches) {
        return false;
    }
    out.recent_matches.clear();
    out.recent_matches.reserve(cnt);
    for (uint8_t i = 0u; i < cnt; ++i) {
        RecentMatchSummary rm{};
        r.read_u32(rm.match_seq);
        r.read_u8(rm.stage_id);
        r.read_u8(rm.player_count);
        r.read_u8(rm.ranked);
        r.read_u8(rm.placement);
        r.read_u8(rm.character_id);
        r.read_i16(rm.elo_delta);
        r.read_str(rm.winner_name, kMaxPlayerNameLen);
        if (!r.ok()) {
            return false;
        }
        out.recent_matches.push_back(std::move(rm));
    }
    return r.finish();
}

}  // namespace edgecase::net

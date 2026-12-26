#include "net/account_store.hpp"
#include "net/crypto.hpp"
#include "net/online_client.hpp"
#include "net/online_server.hpp"
#include "net/protocol.hpp"
#include "net/rollback.hpp"
#include "net/transport.hpp"
#include "net/udp_socket.hpp"
#include "sim/sim.hpp"
#include "tests/test_harness.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

using namespace edgecase;
using namespace edgecase::net;

EDGECASE_TEST(test_protocol_roundtrip_and_bounds) {
    // 1. Ping / Pong
    {
        PingMsg in{0x12345678u, 987654u};
        std::vector<uint8_t> wire = encode_ping(in);
        EXPECT_TRUE(wire.size() <= kMaxDatagramBytes);
        MsgType mt = MsgType::ErrorResp;
        EXPECT_TRUE(peek_header(wire.data(), wire.size(), mt));
        EXPECT_EQ(mt, MsgType::Ping);
        PingMsg out{};
        EXPECT_TRUE(decode_ping(wire.data(), wire.size(), out));
        EXPECT_EQ(out.nonce, in.nonce);
        EXPECT_EQ(out.client_time_ms, in.client_time_ms);

        // Truncated packet rejected
        EXPECT_TRUE(!decode_ping(wire.data(), wire.size() - 1u, out));
        // Wrong magic rejected
        std::vector<uint8_t> bad_magic = wire;
        bad_magic[0] ^= 0xFFu;
        EXPECT_TRUE(!peek_header(bad_magic.data(), bad_magic.size(), mt));
        EXPECT_TRUE(!decode_ping(bad_magic.data(), bad_magic.size(), out));
        // Wrong version rejected
        std::vector<uint8_t> bad_ver = wire;
        bad_ver[4] = static_cast<uint8_t>(kProtocolVersion + 1u);
        EXPECT_TRUE(!peek_header(bad_ver.data(), bad_ver.size(), mt));
        EXPECT_TRUE(!decode_ping(bad_ver.data(), bad_ver.size(), out));
    }

    // 2. Hello / Welcome
    {
        HelloMsg in{};
        in.req_id = 42u;
        in.session_nonce = 0xDEADBEEFCAFEBABEULL;
        in.rules_checksum = 0x982B3902D5DF46CEULL;
        in.player_name = "Alex\n\tBad";
        const std::vector<uint8_t> wire = encode_hello(in);
        EXPECT_TRUE(wire.size() <= kMaxDatagramBytes);
        HelloMsg out{};
        EXPECT_TRUE(decode_hello(wire.data(), wire.size(), out));
        EXPECT_EQ(out.req_id, 42u);
        EXPECT_EQ(out.session_nonce, in.session_nonce);
        EXPECT_EQ(out.rules_checksum, in.rules_checksum);
        EXPECT_EQ(out.player_name, std::string("AlexBad"));

        WelcomeMsg win{42u, 7u, "Welcome to Edgecase"};
        const std::vector<uint8_t> wwire = encode_welcome(win);
        WelcomeMsg wout{};
        EXPECT_TRUE(decode_welcome(wwire.data(), wwire.size(), wout));
        EXPECT_EQ(wout.req_id, 42u);
        EXPECT_EQ(wout.client_id, 7u);
        EXPECT_EQ(wout.motd, std::string("Welcome to Edgecase"));
    }

    // 3. RoomListResp & CreateRoomReq & JoinRoomReq
    {
        RoomListRespMsg in{};
        in.req_id = 11u;
        RoomSummary rs{};
        rs.room_id = 100u;
        rs.room_name = "Friday Night Arena";
        rs.host_name = "Kyle";
        rs.stage_id = 2u;
        rs.stocks = 4u;
        rs.player_count = 3u;
        rs.max_players = 6u;
        rs.in_match = 0u;
        rs.has_password = 1u;
        rs.rules_checksum = 0x1122334455667788ULL;
        in.rooms.push_back(rs);
        const std::vector<uint8_t> wire = encode_room_list_resp(in);
        EXPECT_TRUE(wire.size() <= kMaxDatagramBytes);
        RoomListRespMsg out{};
        EXPECT_TRUE(decode_room_list_resp(wire.data(), wire.size(), out));
        EXPECT_EQ(out.req_id, 11u);
        EXPECT_EQ(out.rooms.size(), static_cast<std::size_t>(1u));
        EXPECT_EQ(out.rooms[0].room_name, rs.room_name);
        EXPECT_EQ(out.rooms[0].host_name, rs.host_name);
        EXPECT_EQ(out.rooms[0].rules_checksum, rs.rules_checksum);

        CreateRoomReqMsg cr{};
        cr.client_id = 7u;
        cr.req_id = 12u;
        cr.room_name = "Bros Lobby";
        cr.password_hash = hash_room_password("secret");
        cr.stage_id = 3u;
        cr.stocks = 5u;
        cr.max_players = 6u;
        cr.input_delay = 2u;
        cr.rules_checksum = 0xABCDEF0123456789ULL;
        EXPECT_TRUE(cr.password_hash != 0u);
        EXPECT_EQ(hash_room_password(""), 0ULL);
        const std::vector<uint8_t> cwire = encode_create_room_req(cr);
        CreateRoomReqMsg crout{};
        EXPECT_TRUE(decode_create_room_req(cwire.data(), cwire.size(), crout));
        EXPECT_EQ(crout.room_name, cr.room_name);
        EXPECT_EQ(crout.password_hash, cr.password_hash);
        EXPECT_EQ(crout.max_players, 6u);
    }

    // 4. RoomSnapshotMsg (with in_results)
    {
        RoomSnapshotMsg in{};
        in.revision = 9u;
        in.room_id = 55u;
        in.host_client_id = 7u;
        in.room_name = "Edge Room";
        in.stage_id = 1u;
        in.stocks = 4u;
        in.max_players = 6u;
        in.input_delay = 2u;
        in.in_match = 0u;
        in.has_password = 1u;
        in.match_id = 3u;
        in.rules_checksum = 0xCAFEBABE12345678ULL;
        LobbyMemberInfo m{};
        m.client_id = 7u;
        m.slot_index = 0u;
        m.character_id = 2u;
        m.color_slot = 4u;
        m.ready = 1u;
        m.in_results = 1u;
        m.ping_ms = 31u;
        m.name = "HostGuy";
        in.members.push_back(m);
        const std::vector<uint8_t> wire = encode_room_snapshot(in);
        EXPECT_TRUE(wire.size() <= kMaxDatagramBytes);
        RoomSnapshotMsg out{};
        EXPECT_TRUE(decode_room_snapshot(wire.data(), wire.size(), out));
        EXPECT_EQ(out.revision, 9u);
        EXPECT_EQ(out.members.size(), static_cast<std::size_t>(1u));
        EXPECT_EQ(out.members[0].color_slot, 4u);
        EXPECT_EQ(out.members[0].in_results, 1u);
        EXPECT_EQ(out.members[0].ping_ms, 31u);
        EXPECT_EQ(out.members[0].name, std::string("HostGuy"));
    }

    // 5. MatchStartMsg, RelayInputMsg (with local_frame_advantage), MatchEndReq (0xFF draw), PeerDisconnected, ErrorResp
    {
        MatchStartMsg ms{};
        ms.room_id = 55u;
        ms.match_id = 4u;
        ms.match_seed = 0x55AA1234u;
        ms.stage_id = 2u;
        ms.stocks = 3u;
        ms.input_delay = 2u;
        ms.rules_checksum = 0x1111222233334444ULL;
        for (uint8_t i = 0; i < 6u; ++i) {
            MatchStartSlot s{};
            s.client_id = 10u + i;
            s.slot_index = i;
            s.character_id = i;
            s.color_slot = static_cast<uint8_t>((5u - i) % 6u);
            s.name = "P" + std::to_string(i + 1u);
            ms.slots.push_back(s);
        }
        const std::vector<uint8_t> mwire = encode_match_start(ms);
        EXPECT_TRUE(mwire.size() <= kMaxDatagramBytes);
        MatchStartMsg msout{};
        EXPECT_TRUE(decode_match_start(mwire.data(), mwire.size(), msout));
        EXPECT_EQ(msout.slots.size(), static_cast<std::size_t>(6u));
        EXPECT_EQ(msout.slots[5].color_slot, 0u);
        EXPECT_EQ(msout.match_seed, 0x55AA1234u);

        RelayInputMsg ri{};
        ri.room_id = 55u;
        ri.match_id = 4u;
        ri.sender_client_id = 12u;
        ri.dest_slot = 3u;
        ri.packet.sync_checksum = 0x777788889999AAAAULL;
        ri.packet.latest_frame = 120u;
        ri.packet.ack_frame = 118u;
        ri.packet.sync_frame = 115u;
        ri.packet.sender_player = 2u;
        ri.packet.count = 3u;
        ri.packet.local_frame_advantage = -3;
        ri.packet.inputs[0] = sim::PlayerInput{sim::InputButton::Attack, -120, 64};
        ri.packet.inputs[1] = sim::PlayerInput{sim::InputButton::Jump, 0, 127};
        ri.packet.inputs[2] = sim::PlayerInput{sim::InputButton::Shield, 45, -30};
        const std::vector<uint8_t> rwire = encode_relay_input(ri);
        EXPECT_TRUE(rwire.size() <= 96u);
        RelayInputMsg riout{};
        EXPECT_TRUE(decode_relay_input(rwire.data(), rwire.size(), riout));
        EXPECT_EQ(riout.dest_slot, 3u);
        EXPECT_EQ(riout.packet.latest_frame, 120u);
        EXPECT_EQ(riout.packet.local_frame_advantage, static_cast<int8_t>(-3));
        EXPECT_EQ(riout.packet.count, 3u);
        EXPECT_TRUE(riout.packet.inputs[0] == ri.packet.inputs[0]);
        EXPECT_TRUE(riout.packet.inputs[2] == ri.packet.inputs[2]);

        MatchEndReqMsg me{12u, 55u, 4u, kDrawWinnerSlot, 405u, 0xF00DCAFE12345678ULL};
        const std::vector<uint8_t> mewire = encode_match_end_req(me);
        MatchEndReqMsg meout{};
        EXPECT_TRUE(decode_match_end_req(mewire.data(), mewire.size(), meout));
        EXPECT_EQ(meout.winner_slot, kDrawWinnerSlot);
        EXPECT_EQ(meout.final_frame, 405u);
        EXPECT_EQ(meout.final_checksum, me.final_checksum);

        PeerDisconnectedMsg pd{55u, 4u, 2u, "DropGuy"};
        const std::vector<uint8_t> pdwire = encode_peer_disconnected(pd);
        PeerDisconnectedMsg pdout{};
        EXPECT_TRUE(decode_peer_disconnected(pdwire.data(), pdwire.size(), pdout));
        EXPECT_EQ(pdout.slot_index, 2u);
        EXPECT_EQ(pdout.player_name, std::string("DropGuy"));

        ErrorRespMsg er{99u, ErrorCode::RulesMismatch, "Rules mismatch with host"};
        const std::vector<uint8_t> erwire = encode_error_resp(er);
        ErrorRespMsg erout{};
        EXPECT_TRUE(decode_error_resp(erwire.data(), erwire.size(), erout));
        EXPECT_EQ(erout.code, ErrorCode::RulesMismatch);
        EXPECT_EQ(erout.message, std::string("Rules mismatch with host"));

        // Oversized buffer rejected
        std::vector<uint8_t> huge(kMaxDatagramBytes + 16u, 0u);
        huge[0] = 'E'; huge[1] = 'D'; huge[2] = 'G'; huge[3] = 'C';
        huge[4] = kProtocolVersion;
        huge[5] = static_cast<uint8_t>(MsgType::Ping);
        MsgType mt{};
        EXPECT_TRUE(!peek_header(huge.data(), huge.size(), mt));
    }
}

EDGECASE_TEST(test_udp_socket_loopback_and_bind) {
    std::string host;
    uint16_t port = 0u;
    EXPECT_TRUE(parse_host_port("127.0.0.1:7777", host, port));
    EXPECT_EQ(host, std::string("127.0.0.1"));
    EXPECT_EQ(port, static_cast<uint16_t>(7777u));

    EXPECT_TRUE(parse_host_port("edgecase.fly.dev", host, port));
    EXPECT_EQ(host, std::string("edgecase.fly.dev"));
    EXPECT_EQ(port, kDefaultServerPort);

    EXPECT_TRUE(parse_host_port("localhost:8888", host, port));
    EXPECT_EQ(host, std::string("localhost"));
    EXPECT_EQ(port, static_cast<uint16_t>(8888u));

    EXPECT_TRUE(!parse_host_port("", host, port));
    EXPECT_TRUE(!parse_host_port("127.0.0.1:99999", host, port));
    EXPECT_TRUE(!parse_host_port("127.0.0.1:0", host, port));

    NetAddress lo_addr{};
    EXPECT_TRUE(resolve_ipv4("localhost", 7777u, lo_addr));
    EXPECT_TRUE(lo_addr.is_valid());
    EXPECT_EQ(lo_addr.to_string(), std::string("127.0.0.1:7777"));

    UdpSocket a{};
    UdpSocket b{};
    EXPECT_TRUE(a.bind(0u, "127.0.0.1"));
    EXPECT_TRUE(b.bind(0u, "127.0.0.1"));
    EXPECT_TRUE(a.local_port() != 0u);
    EXPECT_TRUE(b.local_port() != 0u);
    EXPECT_TRUE(a.local_port() != b.local_port());

    NetAddress src{};
    std::array<uint8_t, 64> buf{};
    std::size_t n = 0u;
    EXPECT_TRUE(!a.recv_from(src, buf.data(), buf.size(), n));

    NetAddress dst_b{};
    EXPECT_TRUE(resolve_ipv4("127.0.0.1", b.local_port(), dst_b));
    const std::vector<uint8_t> ping_wire = encode_ping(PingMsg{0xABCDu, 123u});
    EXPECT_TRUE(a.send_to(dst_b, ping_wire.data(), ping_wire.size()));

    bool got_b = false;
    for (int i = 0; i < 200; ++i) {
        if (b.recv_from(src, buf.data(), buf.size(), n)) {
            got_b = true;
            break;
        }
    }
    EXPECT_TRUE(got_b);
    EXPECT_EQ(src.port, a.local_port());
    PingMsg decoded{};
    EXPECT_TRUE(decode_ping(buf.data(), n, decoded));
    EXPECT_EQ(decoded.nonce, 0xABCDu);

    // Reply back to A
    const std::vector<uint8_t> pong_wire = encode_pong(PongMsg{0xABCDu, 123u, kProtocolVersion});
    EXPECT_TRUE(b.send_to(src, pong_wire.data(), pong_wire.size()));
    bool got_a = false;
    for (int i = 0; i < 200; ++i) {
        if (a.recv_from(src, buf.data(), buf.size(), n)) {
            got_a = true;
            break;
        }
    }
    EXPECT_TRUE(got_a);
    PongMsg pong_dec{};
    EXPECT_TRUE(decode_pong(buf.data(), n, pong_dec));
    EXPECT_EQ(pong_dec.nonce, 0xABCDu);
}

EDGECASE_TEST(test_symmetric_ggpo_pacing_and_confirmed_state_ring) {
    static_assert(sizeof(InputPacket) == 56);
    static_assert(std::is_trivially_copyable_v<InputPacket>);
    static_assert(std::is_standard_layout_v<InputPacket>);
    static_assert(std::has_unique_object_representations_v<InputPacket>);

    // 100 ms RTT (50 ms one-way = 3 ticks) with 2-frame input delay
    NetworkSimConfig ncfg{};
    ncfg.one_way_latency_ms = 50u;
    ncfg.jitter_ms = 0u;
    ncfg.packet_drop_percent = 0u;

    LoopbackNetwork net(2u, ncfg);
    LoopbackPeerTransport t0(net, 0u);
    LoopbackPeerTransport t1(net, 1u);

    const sim::SimRules rules = sim::SimRules::defaults();
    std::array<sim::CharacterId, sim::kMaxPlayers> roster{};
    roster.fill(sim::CharacterId::Base);
    const sim::GameState init = sim::init_game_state(0x12345u, 2u, roster, 4u, rules);

    RollbackConfig c0{2u, 0u, 2u, kMaxRollbackFrames};
    RollbackConfig c1{2u, 1u, 2u, kMaxRollbackFrames};
    RollbackSession p0(init, c0, &t0, &rules);
    RollbackSession p1(init, c1, &t1, &rules);

    // Synchronized lockstep at 100 ms RTT must report symmetric_frame_advantage() == 0 on both peers!
    for (int f = 0; f < 60; ++f) {
        sim::PlayerInput in0{};
        sim::PlayerInput in1{};
        in0.stick_x = (f % 10 < 5) ? static_cast<int8_t>(100) : static_cast<int8_t>(-100);
        in1.stick_x = (f % 8 < 4) ? static_cast<int8_t>(-80) : static_cast<int8_t>(80);
        EXPECT_EQ(p0.advance_frame(in0), StepStatus::Advanced);
        EXPECT_EQ(p1.advance_frame(in1), StepStatus::Advanced);
        net.advance_network_tick();
        p0.poll_and_resimulate();
        p1.poll_and_resimulate();
    }
    EXPECT_EQ(p0.symmetric_frame_advantage(), 0);
    EXPECT_EQ(p1.symmetric_frame_advantage(), 0);

    // Burst delivery: hold P1 outbound for 4 frames, advance both, then release burst and inspect every confirmed frame!
    const uint32_t synced_before = p0.last_synced_state_frame();
    net.set_hold_outbound(1u, true);
    for (int f = 0; f < 4; ++f) {
        (void)p0.advance_frame(sim::PlayerInput{});
        (void)p1.advance_frame(sim::PlayerInput{});
        net.advance_network_tick();
        p0.poll_and_resimulate();
        p1.poll_and_resimulate();
    }
    net.set_hold_outbound(1u, false);
    for (int f = 0; f < 4; ++f) {
        net.advance_network_tick();
        p0.poll_and_resimulate();
        p1.poll_and_resimulate();
    }
    const uint32_t synced_after = p0.last_synced_state_frame();
    EXPECT_TRUE(synced_after >= synced_before + 3u);
    for (uint32_t sf = synced_before + 1u; sf <= synced_after; ++sf) {
        const sim::GameState* s0 = p0.confirmed_state(sf);
        const sim::GameState* s1 = p1.confirmed_state(sf);
        EXPECT_TRUE(s0 != nullptr);
        EXPECT_TRUE(s1 != nullptr);
        EXPECT_EQ(s0->frame, sf);
        EXPECT_EQ(sim::checksum(*s0), sim::checksum(*s1));
    }
    // Unconfirmed future frame must return nullptr
    EXPECT_TRUE(p0.confirmed_state(synced_after + 1u) == nullptr);

    // Asymmetric drift: advance Peer 0 by 4 frames while Peer 1 stalls; after RTT exchanges, Peer 0 sees >= +2 advantage!
    for (int f = 0; f < 4; ++f) {
        (void)p0.advance_frame(sim::PlayerInput{});
    }
    for (int t = 0; t < 8; ++t) {
        p0.send_keepalive();
        p1.send_keepalive();
        net.advance_network_tick();
        p0.poll_and_resimulate();
        p1.poll_and_resimulate();
    }
    EXPECT_TRUE(p0.symmetric_frame_advantage() >= 2);
    EXPECT_TRUE(p1.symmetric_frame_advantage() <= -1);
}

namespace {

template <typename Pred>
bool pump_until(
    OnlineServer& server,
    std::vector<OnlineClient*>& clients,
    uint64_t& now_ms,
    int max_iters,
    Pred pred) {
    for (int i = 0; i < max_iters; ++i) {
        server.poll_once(now_ms);
        for (OnlineClient* c : clients) {
            if (c != nullptr) {
                c->poll(now_ms);
            }
        }
        server.poll_once(now_ms);
        if (pred()) {
            return true;
        }
        now_ms += 5u;
    }
    return pred();
}

}  // namespace

EDGECASE_TEST(test_server_lobby_lifecycle_rules_mismatch_and_host_migration) {
    OnlineServer server{};
    OnlineServerConfig scfg{};
    scfg.port = 0u;
    scfg.bind_host = "127.0.0.1";
    scfg.motd = "Test Server MOTD";
    scfg.client_timeout_ms = 5000u;
    EXPECT_TRUE(server.start(scfg));
    EXPECT_TRUE(server.bound_port() != 0u);

    const std::string addr = "127.0.0.1:" + std::to_string(server.bound_port());
    const uint64_t rules_a = sim::checksum_rules(sim::SimRules::defaults());
    const uint64_t rules_b = rules_a ^ 0x12345678ULL;

    OnlineClient c0{}, c1{}, c2{};
    std::vector<OnlineClient*> all = {&c0, &c1, &c2};
    uint64_t now_ms = 1000u;

    EXPECT_TRUE(c0.connect(addr, "HostAlex", rules_a, now_ms));
    EXPECT_TRUE(c1.connect(addr, "GuestBob", rules_a, now_ms));
    EXPECT_TRUE(c2.connect(addr, "ModMike", rules_b, now_ms));

    EXPECT_TRUE(pump_until(server, all, now_ms, 80, [&] {
        return c0.state() == OnlineClientState::InBrowser &&
               c1.state() == OnlineClientState::InBrowser &&
               c2.state() == OnlineClientState::InBrowser;
    }));
    EXPECT_EQ(c0.motd(), std::string("Test Server MOTD"));

    // Send malformed garbage datagram directly to server and verify zero disruption
    {
        UdpSocket rogue{};
        EXPECT_TRUE(rogue.bind(0u, "127.0.0.1"));
        NetAddress srv_addr{};
        EXPECT_TRUE(resolve_ipv4("127.0.0.1", server.bound_port(), srv_addr));
        const std::array<uint8_t, 5> junk = {0xFFu, 0x00u, 0xABu, 0xCDu, 0xEFu};
        (void)rogue.send_to(srv_addr, junk.data(), junk.size());
        server.poll_once(now_ms);
    }

    // Host creates a passworded room
    c0.create_room("Bros Arena", "arena64", 1u, 4u, 6u, 2u, now_ms);
    EXPECT_TRUE(pump_until(server, all, now_ms, 80, [&] {
        return c0.state() == OnlineClientState::InLobby && c0.current_room().room_id != 0u;
    }));
    const uint32_t room_id = c0.current_room().room_id;

    // Guest lists rooms and sees the new room
    c1.request_room_list(now_ms);
    EXPECT_TRUE(pump_until(server, all, now_ms, 80, [&] {
        return !c1.rooms().empty();
    }));
    EXPECT_EQ(c1.rooms()[0].room_id, room_id);
    EXPECT_EQ(c1.rooms()[0].has_password, 1u);

    // Wrong password rejected
    c1.clear_last_error();
    c1.join_room(room_id, "wrongpass", now_ms);
    EXPECT_TRUE(pump_until(server, all, now_ms, 80, [&] {
        return c1.last_error_code() == ErrorCode::WrongPassword;
    }));
    EXPECT_EQ(c1.state(), OnlineClientState::InBrowser);

    // Mismatched rules checksum rejected even with right password
    c2.clear_last_error();
    c2.join_room(room_id, "arena64", now_ms);
    EXPECT_TRUE(pump_until(server, all, now_ms, 80, [&] {
        return c2.last_error_code() == ErrorCode::RulesMismatch;
    }));
    EXPECT_EQ(c2.state(), OnlineClientState::InBrowser);

    // Guest joins with valid password & rules -> gets distinct color slot
    c1.clear_last_error();
    c1.join_room(room_id, "arena64", now_ms);
    EXPECT_TRUE(pump_until(server, all, now_ms, 80, [&] {
        return c1.state() == OnlineClientState::InLobby && c0.current_room().members.size() == 2u;
    }));
    EXPECT_TRUE(c0.current_room().members[0].color_slot != c0.current_room().members[1].color_slot);

    // Guest updates fighter/color/ready
    c1.update_member(2u, 3u, true, now_ms);
    EXPECT_TRUE(pump_until(server, all, now_ms, 80, [&] {
        return c0.current_room().members.size() == 2u &&
               c0.current_room().members[1].character_id == 2u &&
               c0.current_room().members[1].color_slot == 3u &&
               c0.current_room().members[1].ready == 1u;
    }));

    // Host changing room settings resets guest ready flag
    c0.update_room_settings(3u, 5u, 4u, 3u, now_ms);
    EXPECT_TRUE(pump_until(server, all, now_ms, 80, [&] {
        return c1.current_room().stage_id == 3u &&
               c1.current_room().stocks == 5u &&
               c1.current_room().members.size() == 2u &&
               c1.current_room().members[1].ready == 0u;
    }));

    // Lobby chat broadcasts to all room members
    c1.send_chat("Ready for Arena!", now_ms);
    EXPECT_TRUE(pump_until(server, all, now_ms, 80, [&] {
        return !c0.chat_log().empty() && !c1.chat_log().empty();
    }));
    EXPECT_EQ(c0.chat_log().back().text, std::string("Ready for Arena!"));

    // Host leaves -> Guest Bob automatically promoted to host
    c0.leave_room(now_ms);
    EXPECT_TRUE(pump_until(server, all, now_ms, 80, [&] {
        return c0.state() == OnlineClientState::InBrowser &&
               c1.current_room().host_client_id == c1.client_id() &&
               c1.current_room().members.size() == 1u;
    }));
}

EDGECASE_TEST(test_live_udp_6p_rollback_match_and_rematch) {
    OnlineServer server{};
    OnlineServerConfig scfg{};
    scfg.port = 0u;
    scfg.bind_host = "127.0.0.1";
    scfg.client_timeout_ms = 10000u;
    scfg.post_match_relay_grace_ms = 2000u;
    EXPECT_TRUE(server.start(scfg));

    const std::string addr = "127.0.0.1:" + std::to_string(server.bound_port());
    const sim::SimRules rules = sim::SimRules::defaults();
    const uint64_t rchk = sim::checksum_rules(rules);

    std::array<OnlineClient, 6> clients{};
    std::vector<OnlineClient*> ptrs;
    for (std::size_t i = 0; i < 6u; ++i) {
        ptrs.push_back(&clients[i]);
    }
    uint64_t now_ms = 2000u;
    for (std::size_t i = 0; i < 6u; ++i) {
        EXPECT_TRUE(clients[i].connect(addr, "P" + std::to_string(i + 1u), rchk, now_ms));
    }
    EXPECT_TRUE(pump_until(server, ptrs, now_ms, 120, [&] {
        for (const auto& c : clients) {
            if (c.state() != OnlineClientState::InBrowser) return false;
        }
        return true;
    }));

    clients[0].create_room("Six Player Chaos", "", 0u, 3u, 6u, 2u, now_ms);
    EXPECT_TRUE(pump_until(server, ptrs, now_ms, 80, [&] {
        return clients[0].state() == OnlineClientState::InLobby && clients[0].current_room().room_id != 0u;
    }));
    const uint32_t room_id = clients[0].current_room().room_id;

    for (std::size_t i = 1; i < 6u; ++i) {
        clients[i].join_room(room_id, "", now_ms);
    }
    EXPECT_TRUE(pump_until(server, ptrs, now_ms, 160, [&] {
        for (const auto& c : clients) {
            if (c.state() != OnlineClientState::InLobby) return false;
        }
        return clients[0].current_room().members.size() == 6u;
    }));

    for (std::size_t i = 1; i < 6u; ++i) {
        clients[i].update_member(static_cast<uint8_t>(i % 5u), static_cast<uint8_t>(i), true, now_ms);
    }
    EXPECT_TRUE(pump_until(server, ptrs, now_ms, 120, [&] {
        if (clients[0].current_room().members.size() != 6u) return false;
        for (std::size_t i = 1; i < 6u; ++i) {
            if (clients[0].current_room().members[i].ready == 0u) return false;
        }
        return true;
    }));

    clients[0].request_start_match(now_ms);
    std::array<MatchStartMsg, 6> starts{};
    std::array<bool, 6> got_start{};
    EXPECT_TRUE(pump_until(server, ptrs, now_ms, 200, [&] {
        for (std::size_t i = 0; i < 6u; ++i) {
            if (!got_start[i] && clients[i].consume_match_start_event(starts[i])) {
                got_start[i] = true;
            }
        }
        for (bool g : got_start) {
            if (!g) return false;
        }
        return true;
    }));

    // Build 6 real RollbackSession peers backed by each client's RelayTransport over real UDP
    std::array<std::unique_ptr<RollbackSession>, 6> peers{};
    for (std::size_t i = 0; i < 6u; ++i) {
        std::array<sim::CharacterId, sim::kMaxPlayers> roster{};
        roster.fill(sim::CharacterId::Base);
        for (const auto& sl : starts[i].slots) {
            if (sl.slot_index < sim::kMaxPlayers) {
                roster[sl.slot_index] = static_cast<sim::CharacterId>(sl.character_id);
            }
        }
        const sim::GameState init = sim::init_game_state(
            starts[i].match_seed,
            static_cast<uint8_t>(starts[i].slots.size()),
            roster,
            starts[i].stocks,
            static_cast<sim::StageId>(starts[i].stage_id),
            rules);
        RollbackConfig rcfg{};
        rcfg.player_count = static_cast<uint8_t>(starts[i].slots.size());
        rcfg.local_player = clients[i].local_match_slot();
        rcfg.input_delay = starts[i].input_delay;
        rcfg.max_rollback = kMaxRollbackFrames;
        peers[i] = std::make_unique<RollbackSession>(init, rcfg, clients[i].relay_transport(), &rules);
    }

    // Run 600 frames over live 127.0.0.1 UDP relay
    for (uint32_t f = 0u; f < 600u; ++f) {
        for (std::size_t i = 0; i < 6u; ++i) {
            sim::PlayerInput in{};
            in.stick_x = (((f + static_cast<uint32_t>(i) * 7u) % 30u) < 15u)
                             ? static_cast<int8_t>(110)
                             : static_cast<int8_t>(-110);
            if (((f + static_cast<uint32_t>(i) * 5u) % 19u) == 0u) {
                in.buttons = sim::InputButton::Attack;
            }
            if (((f + static_cast<uint32_t>(i) * 11u) % 23u) == 0u) {
                in.buttons = static_cast<uint16_t>(in.buttons | sim::InputButton::Jump);
            }
            (void)peers[i]->advance_frame(in);
        }
        for (int p = 0; p < 3; ++p) {
            server.poll_once(now_ms);
            for (auto& c : clients) {
                c.poll(now_ms);
            }
        }
        for (auto& peer : peers) {
            peer->poll_and_resimulate();
        }
        now_ms += 16u;
    }

    // Flush final confirmations
    for (int t = 0; t < 12; ++t) {
        for (auto& peer : peers) {
            peer->send_keepalive();
        }
        server.poll_once(now_ms);
        for (auto& c : clients) {
            c.poll(now_ms);
        }
        for (auto& peer : peers) {
            peer->poll_and_resimulate();
        }
        now_ms += 16u;
    }

    uint32_t common_synced = peers[0]->last_synced_state_frame();
    for (std::size_t i = 0; i < 6u; ++i) {
        EXPECT_EQ(peers[i]->stats().desync_count, 0ULL);
        EXPECT_TRUE(peers[i]->last_synced_state_frame() >= 590u);
        common_synced = std::min(common_synced, peers[i]->last_synced_state_frame());
    }
    uint64_t ref_hash = 0u;
    EXPECT_TRUE(peers[0]->confirmed_checksum(common_synced, ref_hash));
    for (std::size_t i = 1; i < 6u; ++i) {
        uint64_t h = 0u;
        EXPECT_TRUE(peers[i]->confirmed_checksum(common_synced, h));
        EXPECT_EQ(h, ref_hash);
    }

    // Report match end -> all peers enter PostMatch, host cannot start rematch while any peer is still in_results
    for (std::size_t i = 0; i < 6u; ++i) {
        clients[i].report_match_end(0u, common_synced, ref_hash, now_ms);
    }
    EXPECT_TRUE(pump_until(server, ptrs, now_ms, 80, [&] {
        return clients[0].state() == OnlineClientState::PostMatch &&
               clients[0].current_room().in_match == 0u;
    }));

    // Client 0 returns to lobby, tries to start rematch while others are still in PostMatch -> rejected!
    clients[0].return_to_lobby(now_ms);
    EXPECT_TRUE(pump_until(server, ptrs, now_ms, 60, [&] {
        return clients[0].state() == OnlineClientState::InLobby &&
               clients[0].current_room().members[0].in_results == 0u;
    }));
    clients[0].clear_last_error();
    clients[0].request_start_match(now_ms);
    EXPECT_TRUE(pump_until(server, ptrs, now_ms, 80, [&] {
        return clients[0].last_error_code() == ErrorCode::NotReady;
    }));

    // All remaining peers return to lobby & ready up -> rematch starts with match_id == 2!
    for (std::size_t i = 1; i < 6u; ++i) {
        clients[i].return_to_lobby(now_ms);
    }
    EXPECT_TRUE(pump_until(server, ptrs, now_ms, 120, [&] {
        for (const auto& c : clients) {
            if (c.state() != OnlineClientState::InLobby) return false;
        }
        for (const auto& m : clients[0].current_room().members) {
            if (m.in_results != 0u) return false;
        }
        return true;
    }));
    for (std::size_t i = 1; i < 6u; ++i) {
        clients[i].update_member(static_cast<uint8_t>(i % 5u), static_cast<uint8_t>(i), true, now_ms);
    }
    EXPECT_TRUE(pump_until(server, ptrs, now_ms, 120, [&] {
        for (std::size_t i = 1; i < 6u; ++i) {
            if (clients[0].current_room().members[i].ready == 0u) return false;
        }
        return true;
    }));

    clients[0].request_start_match(now_ms);
    MatchStartMsg rematch{};
    EXPECT_TRUE(pump_until(server, ptrs, now_ms, 120, [&] {
        return clients[0].consume_match_start_event(rematch);
    }));
    EXPECT_EQ(rematch.match_id, starts[0].match_id + 1u);
}

EDGECASE_TEST(test_mid_match_disconnect_recovery) {
    OnlineServer server{};
    OnlineServerConfig scfg{};
    scfg.port = 0u;
    scfg.bind_host = "127.0.0.1";
    scfg.client_timeout_ms = 500u;
    EXPECT_TRUE(server.start(scfg));

    const std::string addr = "127.0.0.1:" + std::to_string(server.bound_port());
    const uint64_t rchk = sim::checksum_rules(sim::SimRules::defaults());

    OnlineClient c0{}, c1{}, c2{};
    std::vector<OnlineClient*> all = {&c0, &c1, &c2};
    uint64_t now_ms = 5000u;

    EXPECT_TRUE(c0.connect(addr, "Alpha", rchk, now_ms));
    EXPECT_TRUE(c1.connect(addr, "Beta", rchk, now_ms));
    EXPECT_TRUE(c2.connect(addr, "Dropper", rchk, now_ms));
    EXPECT_TRUE(pump_until(server, all, now_ms, 100, [&] {
        return c0.state() == OnlineClientState::InBrowser &&
               c1.state() == OnlineClientState::InBrowser &&
               c2.state() == OnlineClientState::InBrowser;
    }));

    c0.create_room("Disconnect Test", "", 0u, 3u, 4u, 2u, now_ms);
    EXPECT_TRUE(pump_until(server, all, now_ms, 80, [&] {
        return c0.state() == OnlineClientState::InLobby && c0.current_room().room_id != 0u;
    }));
    const uint32_t room_id = c0.current_room().room_id;
    c1.join_room(room_id, "", now_ms);
    c2.join_room(room_id, "", now_ms);
    EXPECT_TRUE(pump_until(server, all, now_ms, 100, [&] {
        return c0.current_room().members.size() == 3u;
    }));
    c1.update_member(0u, 1u, true, now_ms);
    c2.update_member(0u, 2u, true, now_ms);
    EXPECT_TRUE(pump_until(server, all, now_ms, 100, [&] {
        return c0.current_room().members[1].ready == 1u && c0.current_room().members[2].ready == 1u;
    }));

    c0.request_start_match(now_ms);
    MatchStartMsg m0{}, m1{}, m2{};
    bool s0 = false, s1 = false, s2 = false;
    EXPECT_TRUE(pump_until(server, all, now_ms, 120, [&] {
        if (!s0) s0 = c0.consume_match_start_event(m0);
        if (!s1) s1 = c1.consume_match_start_event(m1);
        if (!s2) s2 = c2.consume_match_start_event(m2);
        return s0 && s1 && s2;
    }));

    // Drop Client 2 (stop polling/heartbeating it) and advance clock past 500 ms timeout
    std::vector<OnlineClient*> survivors = {&c0, &c1};
    std::string reason0{}, reason1{};
    bool d0 = false, d1 = false;
    for (int i = 0; i < 40; ++i) {
        now_ms += 40u;
        server.poll_once(now_ms);
        c0.poll(now_ms);
        c1.poll(now_ms);
        if (!d0) d0 = c0.consume_peer_disconnected_event(reason0);
        if (!d1) d1 = c1.consume_peer_disconnected_event(reason1);
        if (d0 && d1 && c0.state() == OnlineClientState::InLobby && c1.state() == OnlineClientState::InLobby) {
            break;
        }
    }
    EXPECT_TRUE(d0);
    EXPECT_TRUE(d1);
    EXPECT_TRUE(reason0.find("Dropper") != std::string::npos);
    EXPECT_EQ(c0.state(), OnlineClientState::InLobby);
    EXPECT_EQ(c1.state(), OnlineClientState::InLobby);
    EXPECT_EQ(c0.current_room().in_match, 0u);
    EXPECT_EQ(c0.current_room().members.size(), static_cast<std::size_t>(2u));
}

EDGECASE_TEST(test_pro_review_edge_cases_grace_leave_reliability_phantom_lobby_and_cap) {
    // 1. HeartbeatMsg measured_ping_ms roundtrip + OnlineServerConfig::max_clients cap
    {
        HeartbeatMsg hb{7u, 2u, 12345u, 4u, 37u};
        const std::vector<uint8_t> wire = encode_heartbeat(hb);
        HeartbeatMsg hbout{};
        EXPECT_TRUE(decode_heartbeat(wire.data(), wire.size(), hbout));
        EXPECT_EQ(hbout.measured_ping_ms, static_cast<uint16_t>(37u));
    }

    {
        OnlineServer srv{};
        OnlineServerConfig cfg{};
        cfg.port = 0u;
        cfg.bind_host = "127.0.0.1";
        cfg.max_clients = 2u;
        EXPECT_TRUE(srv.start(cfg));
        const std::string addr = "127.0.0.1:" + std::to_string(srv.bound_port());
        const uint64_t rchk = sim::checksum_rules(sim::SimRules::defaults());
        OnlineClient a{}, b{}, c{};
        std::vector<OnlineClient*> all = {&a, &b, &c};
        uint64_t now_ms = 1000u;
        EXPECT_TRUE(a.connect(addr, "A", rchk, now_ms));
        EXPECT_TRUE(b.connect(addr, "B", rchk, now_ms));
        EXPECT_TRUE(pump_until(srv, all, now_ms, 80, [&] {
            return a.state() == OnlineClientState::InBrowser && b.state() == OnlineClientState::InBrowser;
        }));
        EXPECT_TRUE(c.connect(addr, "C", rchk, now_ms));
        EXPECT_TRUE(pump_until(srv, all, now_ms, 80, [&] {
            return c.last_error_code() == ErrorCode::ServerFull;
        }));
        EXPECT_EQ(srv.client_count(), static_cast<std::size_t>(2u));
    }

    // 2. Grace-tail leave notifies lagging InMatch peer + ignores in-flight RoomSnapshot after leave_room
    {
        OnlineServer srv{};
        OnlineServerConfig cfg{};
        cfg.port = 0u;
        cfg.bind_host = "127.0.0.1";
        cfg.client_timeout_ms = 5000u;
        cfg.post_match_relay_grace_ms = 2000u;
        EXPECT_TRUE(srv.start(cfg));
        const std::string addr = "127.0.0.1:" + std::to_string(srv.bound_port());
        const uint64_t rchk = sim::checksum_rules(sim::SimRules::defaults());

        OnlineClient c0{}, c1{}, c2{};
        std::vector<OnlineClient*> all = {&c0, &c1, &c2};
        uint64_t now_ms = 2000u;
        EXPECT_TRUE(c0.connect(addr, "Winner", rchk, now_ms));
        EXPECT_TRUE(c1.connect(addr, "Reader", rchk, now_ms));
        EXPECT_TRUE(c2.connect(addr, "Lagger", rchk, now_ms));
        EXPECT_TRUE(pump_until(srv, all, now_ms, 100, [&] {
            return c0.state() == OnlineClientState::InBrowser &&
                   c1.state() == OnlineClientState::InBrowser &&
                   c2.state() == OnlineClientState::InBrowser;
        }));

        c0.create_room("Grace Room", "", 0u, 3u, 4u, 2u, now_ms);
        EXPECT_TRUE(pump_until(srv, all, now_ms, 80, [&] {
            return c0.state() == OnlineClientState::InLobby && c0.current_room().room_id != 0u;
        }));
        const uint32_t rid = c0.current_room().room_id;
        c1.join_room(rid, "", now_ms);
        c2.join_room(rid, "", now_ms);
        EXPECT_TRUE(pump_until(srv, all, now_ms, 100, [&] {
            return c0.current_room().members.size() == 3u;
        }));
        c1.update_member(0u, 1u, true, now_ms);
        c2.update_member(0u, 2u, true, now_ms);
        EXPECT_TRUE(pump_until(srv, all, now_ms, 100, [&] {
            return c0.current_room().members[1].ready == 1u && c0.current_room().members[2].ready == 1u;
        }));

        c0.request_start_match(now_ms);
        MatchStartMsg m0{}, m1{}, m2{};
        bool s0 = false, s1 = false, s2 = false;
        EXPECT_TRUE(pump_until(srv, all, now_ms, 120, [&] {
            if (!s0) s0 = c0.consume_match_start_event(m0);
            if (!s1) s1 = c1.consume_match_start_event(m1);
            if (!s2) s2 = c2.consume_match_start_event(m2);
            return s0 && s1 && s2;
        }));

        // Verify anti-spoof: c0 sends a RelayInput claiming sender_player = 2 to dest_slot = 1;
        // server MUST overwrite sender_player to 0 before forwarding to c1!
        {
            InputPacket spoof{};
            spoof.sender_player = 2u;
            spoof.latest_frame = 5u;
            spoof.count = 1u;
            c0.relay_transport()->send_to_peer(1u, spoof);
            InputPacket got{};
            bool got_pkt = false;
            EXPECT_TRUE(pump_until(srv, all, now_ms, 40, [&] {
                if (c1.relay_transport()->poll_packet(got)) {
                    got_pkt = true;
                    return true;
                }
                return false;
            }));
            EXPECT_TRUE(got_pkt);
            EXPECT_EQ(got.sender_player, static_cast<uint8_t>(0u));
        }

        // c0 & c1 confirm match-end (PostMatch), while c2 is still InMatch confirming final frames
        c0.report_match_end(0u, 120u, 0xABCDULL, now_ms);
        c1.report_match_end(0u, 120u, 0xABCDULL, now_ms);
        EXPECT_TRUE(pump_until(srv, all, now_ms, 60, [&] {
            return c0.state() == OnlineClientState::PostMatch &&
                   c1.state() == OnlineClientState::PostMatch &&
                   c0.current_room().in_match == 0u;
        }));
        EXPECT_EQ(c2.state(), OnlineClientState::InMatch);

        // Stale ReturnToLobbyReq with wrong match_id (0) MUST NOT clear c1's in_results!
        {
            UdpSocket spoof_sock{};
            EXPECT_TRUE(spoof_sock.bind(0u, "127.0.0.1"));
            NetAddress srv_addr{};
            EXPECT_TRUE(resolve_ipv4("127.0.0.1", srv.bound_port(), srv_addr));
            const auto bad_ret = encode_return_to_lobby_req(ReturnToLobbyReqMsg{c1.client_id(), rid, 0u});
            (void)spoof_sock.send_to(srv_addr, bad_ret.data(), bad_ret.size());
            srv.poll_once(now_ms);
        }

        // Winner (c0) leaves during the 2s grace tail -> lagging c2 MUST receive PeerDisconnected and exit InMatch!
        // Meanwhile c1 (already in PostMatch) stays safely in PostMatch viewing results!
        c0.leave_room(now_ms);
        std::string dc_reason{};
        bool got_dc = false;
        EXPECT_TRUE(pump_until(srv, all, now_ms, 80, [&] {
            if (!got_dc) got_dc = c2.consume_peer_disconnected_event(dc_reason);
            return got_dc && c2.state() == OnlineClientState::InLobby && c0.state() == OnlineClientState::InBrowser;
        }));
        EXPECT_TRUE(got_dc);
        EXPECT_EQ(c1.state(), OnlineClientState::PostMatch);

        // Phantom lobby prevention: c1 returns to lobby, then c2 calls leave_room() right as c1 updates member
        // (causing a broadcast RoomSnapshot to hit c2 while c2 is already in InBrowser). c2 MUST stay InBrowser!
        c1.return_to_lobby(now_ms);
        EXPECT_TRUE(pump_until(srv, all, now_ms, 80, [&] {
            return c1.state() == OnlineClientState::InLobby && c1.current_room().members[0].in_results == 0u;
        }));
        // c1 triggers a RoomSnapshot broadcast before server processes c2's leave
        c1.update_member(1u, 2u, false, now_ms);
        srv.poll_once(now_ms);  // server broadcasts RoomSnapshot to c2's OS UDP queue
        c2.leave_room(now_ms);  // c2 transitions to InBrowser BEFORE polling the in-flight snapshot!
        EXPECT_EQ(c2.state(), OnlineClientState::InBrowser);
        // Pump c2 + server: c2 MUST NOT bounce back into InLobby!
        for (int i = 0; i < 20; ++i) {
            c2.poll(now_ms);
            srv.poll_once(now_ms);
            c1.poll(now_ms);
            EXPECT_EQ(c2.state(), OnlineClientState::InBrowser);
            now_ms += 10u;
        }
    }
}

EDGECASE_TEST(test_crypto_rfc_vectors_and_rng) {
    // 1. FIPS 180-4 / RFC 6234 SHA-256 test vectors
    {
        const Bytes32 h_empty = sha256(nullptr, 0u);
        EXPECT_EQ(
            to_hex(h_empty.data(), h_empty.size()),
            std::string("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));

        const std::string abc = "abc";
        const Bytes32 h_abc = sha256(reinterpret_cast<const uint8_t*>(abc.data()), abc.size());
        EXPECT_EQ(
            to_hex(h_abc.data(), h_abc.size()),
            std::string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    }

    // 2. RFC 4231 HMAC-SHA256 Test Case 1 & Test Case 2
    {
        std::array<uint8_t, 20> key1{};
        key1.fill(0x0bu);
        const std::string msg1 = "Hi There";
        const Bytes32 mac1 = hmac_sha256(
            key1.data(), key1.size(),
            reinterpret_cast<const uint8_t*>(msg1.data()), msg1.size());
        EXPECT_EQ(
            to_hex(mac1.data(), mac1.size()),
            std::string("b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7"));

        const std::string key2 = "Jefe";
        const std::string msg2 = "what do ya want for nothing?";
        const Bytes32 mac2 = hmac_sha256(
            reinterpret_cast<const uint8_t*>(key2.data()), key2.size(),
            reinterpret_cast<const uint8_t*>(msg2.data()), msg2.size());
        EXPECT_EQ(
            to_hex(mac2.data(), mac2.size()),
            std::string("5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843"));
    }

    // 3. RFC 6070 / PBKDF2-HMAC-SHA256 ("password", "salt", c=1 and c=2) + Bytes16 overload
    {
        const std::string salt = "salt";
        const Bytes32 dk1 = pbkdf2_hmac_sha256(
            "password",
            reinterpret_cast<const uint8_t*>(salt.data()),
            salt.size(),
            1u);
        EXPECT_EQ(
            to_hex(dk1.data(), dk1.size()),
            std::string("120fb6cffcf8b32c43e7225256c4f837a86548c92ccc35480805987cb70be17b"));

        const Bytes32 dk2 = pbkdf2_hmac_sha256(
            "password",
            reinterpret_cast<const uint8_t*>(salt.data()),
            salt.size(),
            2u);
        EXPECT_EQ(
            to_hex(dk2.data(), dk2.size()),
            std::string("ae4d0c95af6b46d32d0adff928f06dd02a303f8ef3c251dfd6e2d85a95474c43"));

        Bytes16 salt16{};
        for (std::size_t i = 0; i < 16u; ++i) salt16[i] = static_cast<uint8_t>(i + 1u);
        const Bytes32 dk_a = pbkdf2_hmac_sha256("edgecase-pass", salt16, 16u);
        const Bytes32 dk_b = pbkdf2_hmac_sha256("edgecase-pass", salt16, 16u);
        const Bytes32 dk_c = pbkdf2_hmac_sha256("edgecase-other", salt16, 16u);
        EXPECT_TRUE(ct_equal_32(dk_a, dk_b));
        EXPECT_TRUE(!ct_equal_32(dk_a, dk_c));
    }

    // 4. Hex roundtrip, OS CSPRNG non-identical entropy, secure_wipe, and username validation
    {
        Bytes32 r1{}, r2{};
        EXPECT_TRUE(random_bytes(r1.data(), r1.size()));
        EXPECT_TRUE(random_bytes(r2.data(), r2.size()));
        EXPECT_TRUE(!ct_equal_32(r1, r2));

        const std::string hex = to_hex(r1.data(), r1.size());
        EXPECT_EQ(hex.size(), static_cast<std::size_t>(64u));
        Bytes32 decoded{};
        EXPECT_TRUE(from_hex(hex, decoded.data(), decoded.size()));
        EXPECT_TRUE(ct_equal_32(r1, decoded));
        EXPECT_TRUE(!from_hex("zz", decoded.data(), 1u));
        EXPECT_TRUE(!from_hex("abcd", decoded.data(), 4u));

        std::string secret = "SuperSecret123!";
        secure_wipe(secret);
        EXPECT_TRUE(secret.empty());

        EXPECT_TRUE(!is_valid_username("ab"));                      // < 3
        EXPECT_TRUE(is_valid_username("abc"));                      // == 3
        EXPECT_TRUE(is_valid_username("Valid_Name-20Chars01"));     // == 20
        EXPECT_TRUE(!is_valid_username("TooLongUsername_21Chr"));   // > 20
        EXPECT_TRUE(!is_valid_username("bad space"));
        EXPECT_TRUE(!is_valid_username("bad\ttab"));
        EXPECT_TRUE(!is_valid_username("bad!bang"));
        EXPECT_EQ(lowercase_ascii("AlEx_99-Z"), std::string("alex_99-z"));
    }
}

EDGECASE_TEST(test_pairwise_elo_and_account_store_persistence) {
    // 1. Pairwise ELO calculations: 1v1 equal, 1v1 draw, 1v1 upset, 6P FFA, 4P tied-1st
    {
        std::array<int32_t, sim::kMaxPlayers> r{1000, 1000, 1000, 1000, 1000, 1000};
        std::array<uint8_t, sim::kMaxPlayers> p{1u, 2u, 0u, 0u, 0u, 0u};
        const auto d_eq = compute_pairwise_elo_deltas(2u, r, p);
        EXPECT_EQ(d_eq[0], static_cast<int16_t>(16));
        EXPECT_EQ(d_eq[1], static_cast<int16_t>(-16));

        std::array<uint8_t, sim::kMaxPlayers> p_draw{1u, 1u, 0u, 0u, 0u, 0u};
        const auto d_draw = compute_pairwise_elo_deltas(2u, r, p_draw);
        EXPECT_EQ(d_draw[0], static_cast<int16_t>(0));
        EXPECT_EQ(d_draw[1], static_cast<int16_t>(0));

        std::array<int32_t, sim::kMaxPlayers> r_upset{900, 1200, 1000, 1000, 1000, 1000};
        const auto d_upset = compute_pairwise_elo_deltas(2u, r_upset, p);
        EXPECT_EQ(d_upset[0], static_cast<int16_t>(27));
        EXPECT_EQ(d_upset[1], static_cast<int16_t>(-27));

        std::array<uint8_t, sim::kMaxPlayers> p6{1u, 2u, 3u, 4u, 5u, 6u};
        const auto d6 = compute_pairwise_elo_deltas(6u, r, p6);
        EXPECT_EQ(d6[0], static_cast<int16_t>(16));
        EXPECT_EQ(d6[1], static_cast<int16_t>(10));
        EXPECT_EQ(d6[2], static_cast<int16_t>(3));
        EXPECT_EQ(d6[3], static_cast<int16_t>(-3));
        EXPECT_EQ(d6[4], static_cast<int16_t>(-10));
        EXPECT_EQ(d6[5], static_cast<int16_t>(-16));

        std::array<uint8_t, sim::kMaxPlayers> p4_tie{1u, 1u, 3u, 4u, 0u, 0u};
        const auto d4_tie = compute_pairwise_elo_deltas(4u, r, p4_tie);
        EXPECT_EQ(d4_tie[0], static_cast<int16_t>(11));
        EXPECT_EQ(d4_tie[1], static_cast<int16_t>(11));
        EXPECT_EQ(d4_tie[2], static_cast<int16_t>(-5));
        EXPECT_EQ(d4_tie[3], static_cast<int16_t>(-16));
    }

    // 2. AccountStore registration, uniqueness, auth tokens, ranked/casual/tie W-L-D, floor clamp, and atomic reload
    const std::filesystem::path tmp_dir =
        std::filesystem::temp_directory_path() / "edgecase_test_account_store_3_2";
    std::error_code ec{};
    std::filesystem::remove_all(tmp_dir, ec);

    Bytes32 alice_tok{};
    Bytes16 alice_salt{};
    Bytes32 alice_verifier{};
    uint32_t alice_id = 0u;
    uint32_t bob_id = 0u;
    uint32_t cara_id = 0u;
    uint32_t dave_id = 0u;
    const std::string alice_pw = "PlaintextSecretMustNeverAppear!";

    {
        AccountStore store{};
        EXPECT_TRUE(store.init(tmp_dir.string()));

        EXPECT_TRUE(random_bytes(alice_salt.data(), alice_salt.size()));
        alice_verifier = pbkdf2_hmac_sha256(alice_pw, alice_salt, 16u);
        AccountRecord rec{};
        std::string err{};
        EXPECT_TRUE(store.register_account("Alice", alice_salt, alice_verifier, rec, alice_tok, err));
        alice_id = rec.account_id;
        EXPECT_EQ(rec.elo, kDefaultElo);
        EXPECT_TRUE(store.verify_token("alice", alice_tok) != nullptr);

        // Case-insensitive duplicate rejected
        AccountRecord dup{};
        Bytes32 dup_tok{};
        EXPECT_TRUE(!store.register_account("ALICE", alice_salt, alice_verifier, dup, dup_tok, err));

        // Register Bob, Cara, Dave
        Bytes16 s{};
        Bytes32 v{}, t{};
        EXPECT_TRUE(store.register_account("Bob", s, v, rec, t, err));
        bob_id = rec.account_id;
        EXPECT_TRUE(store.register_account("Cara", s, v, rec, t, err));
        cara_id = rec.account_id;
        EXPECT_TRUE(store.register_account("Dave", s, v, rec, t, err));
        dave_id = rec.account_id;

        // Verify challenge-response HMAC matches stored verifier
        Bytes16 nonce{};
        EXPECT_TRUE(random_bytes(nonce.data(), nonce.size()));
        const Bytes32 client_proof = hmac_sha256(
            alice_verifier.data(), alice_verifier.size(), nonce.data(), nonce.size());
        const AccountRecord* found = store.find_by_username("ALICE");
        EXPECT_TRUE(found != nullptr);
        const Bytes32 server_expected = hmac_sha256(
            found->verifier.data(), found->verifier.size(), nonce.data(), nonce.size());
        EXPECT_TRUE(ct_equal_32(client_proof, server_expected));

        // Issue new token and ensure old token is invalidated
        Bytes32 new_tok{};
        EXPECT_TRUE(store.issue_new_token(alice_id, new_tok));
        EXPECT_TRUE(store.verify_token("Alice", alice_tok) == nullptr);
        EXPECT_TRUE(store.verify_token("Alice", new_tok) != nullptr);
        alice_tok = new_tok;

        // Casual match: appears in Recent Matches & updates char_picks, MUST NOT change ELO/wins/losses/draws!
        MatchRecordInput casual{};
        casual.timestamp_unix_s = 1700000001u;
        casual.stage_id = 1u;
        casual.stocks = 4u;
        casual.ranked = 0u;
        casual.player_count = 2u;
        casual.winner_slot = 0u;
        casual.final_frame = 300u;
        casual.slots[0] = MatchRecordSlotInput{0u, alice_id, "Alice", 2u, 1u, 3u};
        casual.slots[1] = MatchRecordSlotInput{1u, bob_id, "Bob", 3u, 2u, 0u};
        MatchRatedBroadcastData rated{};
        EXPECT_TRUE(store.record_completed_match(casual, rated));
        EXPECT_EQ(rated.ranked, 0u);
        EXPECT_EQ(rated.slots[0].elo_delta, static_cast<int16_t>(0));
        EXPECT_EQ(store.find_by_id(alice_id)->elo, kDefaultElo);
        EXPECT_EQ(store.find_by_id(alice_id)->wins, 0u);
        EXPECT_EQ(store.find_by_id(alice_id)->matches_played, 0u);
        EXPECT_EQ(store.find_by_id(alice_id)->favorite_character(), static_cast<uint8_t>(2u));

        // Ranked 4P simultaneous 1st-place KO tie [1, 1, 3, 4]:
        // Alice & Bob tied 1st -> draws++ (+11), Cara 3rd -> losses++ (-5), Dave 4th -> losses++ (-16)
        MatchRecordInput tie4{};
        tie4.timestamp_unix_s = 1700000002u;
        tie4.stage_id = 0u;
        tie4.stocks = 4u;
        tie4.ranked = 1u;
        tie4.player_count = 4u;
        tie4.winner_slot = kDrawWinnerSlot;
        tie4.final_frame = 900u;
        tie4.slots[0] = MatchRecordSlotInput{0u, alice_id, "Alice", 2u, 1u, 0u};
        tie4.slots[1] = MatchRecordSlotInput{1u, bob_id, "Bob", 1u, 1u, 0u};
        tie4.slots[2] = MatchRecordSlotInput{2u, cara_id, "Cara", 4u, 3u, 0u};
        tie4.slots[3] = MatchRecordSlotInput{3u, dave_id, "Dave", 0u, 4u, 0u};
        EXPECT_TRUE(store.record_completed_match(tie4, rated));
        EXPECT_EQ(rated.ranked, 1u);
        EXPECT_EQ(store.find_by_id(alice_id)->elo, 1011);
        EXPECT_EQ(store.find_by_id(alice_id)->draws, 1u);
        EXPECT_EQ(store.find_by_id(alice_id)->wins, 0u);
        EXPECT_EQ(store.find_by_id(bob_id)->elo, 1011);
        EXPECT_EQ(store.find_by_id(bob_id)->draws, 1u);
        EXPECT_EQ(store.find_by_id(cara_id)->elo, 995);
        EXPECT_EQ(store.find_by_id(cara_id)->losses, 1u);
        EXPECT_EQ(store.find_by_id(cara_id)->draws, 0u);
        EXPECT_EQ(store.find_by_id(dave_id)->elo, 984);
        EXPECT_EQ(store.find_by_id(dave_id)->losses, 1u);

        // Ranked 1v1: Alice beats Bob
        MatchRecordInput m1v1{};
        m1v1.timestamp_unix_s = 1700000003u;
        m1v1.stage_id = 2u;
        m1v1.stocks = 4u;
        m1v1.ranked = 1u;
        m1v1.player_count = 2u;
        m1v1.winner_slot = 0u;
        m1v1.final_frame = 650u;
        m1v1.slots[0] = MatchRecordSlotInput{0u, alice_id, "Alice", 2u, 1u, 2u};
        m1v1.slots[1] = MatchRecordSlotInput{1u, bob_id, "Bob", 1u, 2u, 0u};
        EXPECT_TRUE(store.record_completed_match(m1v1, rated));
        EXPECT_EQ(store.find_by_id(alice_id)->elo, 1027);
        EXPECT_EQ(store.find_by_id(alice_id)->wins, 1u);
        EXPECT_EQ(store.find_by_id(bob_id)->elo, 995);
        EXPECT_EQ(store.find_by_id(bob_id)->losses, 1u);

        // Floor clamp test: repeatedly beat Dave until his ELO hits kMinElo (100) and never drops below
        for (int k = 0; k < 80; ++k) {
            MatchRecordInput stomp{};
            stomp.timestamp_unix_s = static_cast<uint64_t>(1700000100 + k);
            stomp.stage_id = 0u;
            stomp.stocks = 4u;
            stomp.ranked = 1u;
            stomp.player_count = 2u;
            stomp.winner_slot = 0u;
            stomp.final_frame = 120u;
            stomp.slots[0] = MatchRecordSlotInput{0u, cara_id, "Cara", 4u, 1u, 4u};
            stomp.slots[1] = MatchRecordSlotInput{1u, dave_id, "Dave", 0u, 2u, 0u};
            EXPECT_TRUE(store.record_completed_match(stomp, rated));
        }
        EXPECT_TRUE(store.find_by_id(dave_id)->elo >= kMinElo);

        // Disk hygiene: accounts.tsv MUST NOT contain plaintext password or raw session token hex!
        std::ifstream acc_in(tmp_dir / "accounts.tsv");
        std::stringstream acc_buf;
        acc_buf << acc_in.rdbuf();
        const std::string acc_text = acc_buf.str();
        EXPECT_TRUE(acc_text.find(alice_pw) == std::string::npos);
        EXPECT_TRUE(acc_text.find(to_hex(alice_tok.data(), alice_tok.size())) == std::string::npos);
    }

    // Reload from disk in a brand-new AccountStore and verify exact state survival
    {
        AccountStore reloaded{};
        EXPECT_TRUE(reloaded.init(tmp_dir.string()));
        EXPECT_EQ(reloaded.account_count(), static_cast<std::size_t>(4u));
        EXPECT_TRUE(reloaded.verify_token("Alice", alice_tok) != nullptr);
        const AccountRecord* a = reloaded.find_by_username("alice");
        EXPECT_TRUE(a != nullptr);
        EXPECT_EQ(a->elo, 1027);
        EXPECT_EQ(a->wins, 1u);
        EXPECT_EQ(a->draws, 1u);
        EXPECT_EQ(a->losses, 0u);
        EXPECT_EQ(a->favorite_character(), static_cast<uint8_t>(2u));

        const auto lb = reloaded.top_leaderboard(16u);
        EXPECT_EQ(lb.size(), static_cast<std::size_t>(4u));
        EXPECT_EQ(lb[0].rank, static_cast<uint16_t>(1u));
        // Cara beat Dave 80 times, Alice is 1027, Bob is 995, Dave is floored
        EXPECT_TRUE(lb[0].elo >= lb[1].elo);
        EXPECT_TRUE(lb[1].elo >= lb[2].elo);
        EXPECT_TRUE(lb[2].elo >= lb[3].elo);

        StoreProfileSummary prof{};
        std::vector<StoreRecentMatch> recent{};
        EXPECT_TRUE(reloaded.get_profile("Alice", prof, recent, 10u));
        EXPECT_EQ(prof.username, std::string("Alice"));
        EXPECT_EQ(prof.elo, 1027);
        EXPECT_EQ(prof.wins, 1u);
        EXPECT_EQ(prof.draws, 1u);
        // Alice participated in 3 matches (1 casual + 1 4P tie + 1 1v1 ranked), newest first
        EXPECT_EQ(recent.size(), static_cast<std::size_t>(3u));
        EXPECT_EQ(recent[0].ranked, 1u);
        EXPECT_EQ(recent[0].elo_delta, static_cast<int16_t>(16));
        EXPECT_EQ(recent[1].ranked, 1u);
        EXPECT_EQ(recent[1].elo_delta, static_cast<int16_t>(11));
        EXPECT_EQ(recent[2].ranked, 0u);
        EXPECT_EQ(recent[2].elo_delta, static_cast<int16_t>(0));
    }

    std::filesystem::remove_all(tmp_dir, ec);
}

EDGECASE_TEST(test_live_udp_auth_ranked_consensus_leaderboard_and_restart) {
    const std::filesystem::path tmp_dir =
        std::filesystem::temp_directory_path() / "edgecase_test_live_udp_3_2";
    std::error_code ec{};
    std::filesystem::remove_all(tmp_dir, ec);

    const uint64_t def_rules = sim::checksum_rules(sim::SimRules::defaults());
    const uint64_t custom_rules = def_rules ^ 0x55AA1234ULL;

    Bytes32 alice_token{};
    std::string alice_token_user{};
    Bytes32 bob_token{};
    std::string bob_token_user{};

    // Phase 1: Register, challenge-response login, token login, single-session eviction,
    // Ranked gating, multi-peer consensus (single -> no commit, mismatch -> unverified, agree -> +16/-16),
    // Leaderboard & Profile queries, and 3s consensus deadline!
    {
        OnlineServer server{};
        OnlineServerConfig scfg{};
        scfg.port = 0u;
        scfg.bind_host = "127.0.0.1";
        scfg.data_dir = tmp_dir.string();
        scfg.client_timeout_ms = 10000u;
        scfg.post_match_relay_grace_ms = 2000u;
        EXPECT_TRUE(server.start(scfg));
        const std::string addr = "127.0.0.1:" + std::to_string(server.bound_port());

        OnlineClient alice{}, bob{}, guest{}, alice2{};
        std::vector<OnlineClient*> all = {&alice, &bob, &guest, &alice2};
        uint64_t now_ms = 10000u;

        // 1. Register Alice & Bob
        EXPECT_TRUE(alice.connect_register(addr, "Alice", "CorrectHorse1!", def_rules, now_ms));
        EXPECT_TRUE(bob.connect_register(addr, "Bob", "BatteryStaple2!", def_rules, now_ms));
        EXPECT_TRUE(pump_until(server, all, now_ms, 120, [&] {
            return alice.state() == OnlineClientState::InBrowser &&
                   bob.state() == OnlineClientState::InBrowser;
        }));
        EXPECT_TRUE(!alice.is_guest());
        EXPECT_TRUE(alice.account_id() != 0u);
        EXPECT_EQ(alice.elo(), kDefaultElo);
        EXPECT_TRUE(alice.consume_issued_session_token(alice_token_user, alice_token));
        EXPECT_EQ(alice_token_user, std::string("Alice"));
        EXPECT_TRUE(bob.consume_issued_session_token(bob_token_user, bob_token));
        EXPECT_EQ(bob_token_user, std::string("Bob"));

        // 2. Disconnect Alice; wrong password -> AuthFailed; right password -> InBrowser;
        //    then token login -> InBrowser; then 2nd Alice login evicts stale Alice session!
        alice.disconnect();
        EXPECT_TRUE(alice.connect_login(addr, "Alice", "WrongPassword!", def_rules, now_ms));
        EXPECT_TRUE(pump_until(server, all, now_ms, 120, [&] {
            return alice.state() == OnlineClientState::Disconnected &&
                   alice.last_error_code() == ErrorCode::AuthFailed;
        }));

        EXPECT_TRUE(alice.connect_login(addr, "Alice", "CorrectHorse1!", def_rules, now_ms));
        EXPECT_TRUE(pump_until(server, all, now_ms, 120, [&] {
            return alice.state() == OnlineClientState::InBrowser && alice.account_id() != 0u;
        }));
        EXPECT_TRUE(alice.consume_issued_session_token(alice_token_user, alice_token));

        alice.disconnect();
        EXPECT_TRUE(alice.connect_with_token(addr, "Alice", alice_token, def_rules, now_ms));
        EXPECT_TRUE(pump_until(server, all, now_ms, 120, [&] {
            return alice.state() == OnlineClientState::InBrowser && alice.account_id() != 0u;
        }));
        const std::size_t count_before_evict = server.client_count();
        EXPECT_TRUE(alice2.connect_with_token(addr, "Alice", alice_token, def_rules, now_ms));
        EXPECT_TRUE(pump_until(server, all, now_ms, 120, [&] {
            return alice2.state() == OnlineClientState::InBrowser && alice2.account_id() != 0u;
        }));
        // Stale Alice session was evicted so total client count stays identical (no duplicate account session)
        EXPECT_EQ(server.client_count(), count_before_evict);
        alice.disconnect();
        alice2.disconnect();
        EXPECT_TRUE(alice.connect_with_token(addr, "Alice", alice_token, def_rules, now_ms));
        EXPECT_TRUE(pump_until(server, all, now_ms, 120, [&] {
            return alice.state() == OnlineClientState::InBrowser;
        }));

        // 3. Ranked gating: Guest blocked from creating/joining Ranked; non-default rules blocked from Ranked
        EXPECT_TRUE(guest.connect_guest(addr, "GuestGuy", def_rules, now_ms));
        EXPECT_TRUE(pump_until(server, all, now_ms, 120, [&] {
            return guest.state() == OnlineClientState::InBrowser;
        }));
        EXPECT_TRUE(guest.is_guest());
        guest.clear_last_error();
        guest.create_room("Guest Ranked Attempt", "", 0u, 4u, 4u, 2u, true, now_ms);
        EXPECT_TRUE(pump_until(server, all, now_ms, 100, [&] {
            return guest.last_error_code() == ErrorCode::AccountRequired;
        }));
        EXPECT_EQ(guest.state(), OnlineClientState::InBrowser);

        alice.set_rules_checksum(custom_rules);
        alice.clear_last_error();
        alice.create_room("Modded Ranked Attempt", "", 0u, 4u, 4u, 2u, true, now_ms);
        EXPECT_TRUE(pump_until(server, all, now_ms, 100, [&] {
            return alice.last_error_code() == ErrorCode::RulesMismatch;
        }));
        EXPECT_EQ(alice.state(), OnlineClientState::InBrowser);
        alice.set_rules_checksum(def_rules);

        // 4. Alice creates Ranked room; Guest is blocked from joining; Bob joins
        alice.create_room("Ranked Finals", "", 0u, 4u, 2u, 2u, true, now_ms);
        EXPECT_TRUE(pump_until(server, all, now_ms, 100, [&] {
            return alice.state() == OnlineClientState::InLobby &&
                   alice.current_room().room_id != 0u &&
                   alice.current_room().ranked == 1u;
        }));
        const uint32_t room_id = alice.current_room().room_id;

        guest.clear_last_error();
        guest.join_room(room_id, "", now_ms);
        EXPECT_TRUE(pump_until(server, all, now_ms, 100, [&] {
            return guest.last_error_code() == ErrorCode::AccountRequired;
        }));

        bob.join_room(room_id, "", now_ms);
        EXPECT_TRUE(pump_until(server, all, now_ms, 100, [&] {
            return bob.state() == OnlineClientState::InLobby &&
                   alice.current_room().members.size() == 2u;
        }));
        bob.update_member(1u, 1u, true, now_ms);
        EXPECT_TRUE(pump_until(server, all, now_ms, 100, [&] {
            return alice.current_room().members[1].ready == 1u;
        }));

        // Ranked Match #1: Single report must NOT commit; conflicting Bob report -> consensus_ok=0, ELO unchanged
        alice.request_start_match(now_ms);
        MatchStartMsg m1a{}, m1b{};
        bool g1a = false, g1b = false;
        EXPECT_TRUE(pump_until(server, all, now_ms, 120, [&] {
            if (!g1a) g1a = alice.consume_match_start_event(m1a);
            if (!g1b) g1b = bob.consume_match_start_event(m1b);
            return g1a && g1b;
        }));
        EXPECT_EQ(m1a.ranked, 1u);

        const std::array<uint8_t, sim::kMaxPlayers> p_alice_win{1u, 2u, 0u, 0u, 0u, 0u};
        const std::array<uint8_t, sim::kMaxPlayers> s_alice_win{2u, 0u, 0u, 0u, 0u, 0u};
        alice.report_match_end(0u, 500u, 0x1111222233334444ULL, 2u, p_alice_win, s_alice_win, now_ms);
        EXPECT_TRUE(pump_until(server, all, now_ms, 40, [&] {
            return alice.current_room().in_match == 0u;
        }));
        // Single peer submission MUST NOT commit ELO yet!
        EXPECT_TRUE(alice.match_rated_for(room_id, m1a.match_id) == nullptr);

        // Bob submits a MISMATCHED checksum -> immediate MatchRated(consensus_ok = 0), ELO unchanged at 1000
        bob.report_match_end(0u, 500u, 0x9999888877776666ULL, 2u, p_alice_win, s_alice_win, now_ms);
        EXPECT_TRUE(pump_until(server, all, now_ms, 80, [&] {
            return alice.match_rated_for(room_id, m1a.match_id) != nullptr &&
                   bob.match_rated_for(room_id, m1b.match_id) != nullptr;
        }));
        EXPECT_EQ(alice.match_rated_for(room_id, m1a.match_id)->consensus_ok, 0u);
        EXPECT_EQ(alice.elo(), kDefaultElo);
        EXPECT_EQ(bob.elo(), kDefaultElo);

        // Ranked Match #2: Both return to lobby, ready up, start, and submit AGREEING results -> +16 / -16!
        alice.return_to_lobby(now_ms);
        bob.return_to_lobby(now_ms);
        EXPECT_TRUE(pump_until(server, all, now_ms, 80, [&] {
            return alice.state() == OnlineClientState::InLobby &&
                   bob.state() == OnlineClientState::InLobby &&
                   alice.current_room().members[0].in_results == 0u &&
                   alice.current_room().members[1].in_results == 0u;
        }));
        bob.update_member(1u, 1u, true, now_ms);
        EXPECT_TRUE(pump_until(server, all, now_ms, 80, [&] {
            return alice.current_room().members[1].ready == 1u;
        }));
        alice.request_start_match(now_ms);
        MatchStartMsg m2a{}, m2b{};
        bool g2a = false, g2b = false;
        EXPECT_TRUE(pump_until(server, all, now_ms, 120, [&] {
            if (!g2a) g2a = alice.consume_match_start_event(m2a);
            if (!g2b) g2b = bob.consume_match_start_event(m2b);
            return g2a && g2b;
        }));

        alice.report_match_end(0u, 620u, 0xCAFEBABE00001234ULL, 2u, p_alice_win, s_alice_win, now_ms);
        bob.report_match_end(0u, 620u, 0xCAFEBABE00001234ULL, 2u, p_alice_win, s_alice_win, now_ms);
        EXPECT_TRUE(pump_until(server, all, now_ms, 100, [&] {
            return alice.match_rated_for(room_id, m2a.match_id) != nullptr &&
                   bob.match_rated_for(room_id, m2b.match_id) != nullptr;
        }));
        const MatchRatedMsg* mr = alice.match_rated_for(room_id, m2a.match_id);
        EXPECT_TRUE(mr != nullptr);
        EXPECT_EQ(mr->consensus_ok, 1u);
        EXPECT_EQ(mr->ranked, 1u);
        EXPECT_EQ(mr->slot_count, 2u);
        EXPECT_EQ(mr->slots[0].elo_before, 1000);
        EXPECT_EQ(mr->slots[0].elo_after, 1016);
        EXPECT_EQ(mr->slots[0].elo_delta, static_cast<int16_t>(16));
        EXPECT_EQ(mr->slots[1].elo_before, 1000);
        EXPECT_EQ(mr->slots[1].elo_after, 984);
        EXPECT_EQ(mr->slots[1].elo_delta, static_cast<int16_t>(-16));
        EXPECT_EQ(alice.elo(), 1016);
        EXPECT_EQ(bob.elo(), 984);

        // Leaderboard & Profile RPCs
        alice.request_leaderboard(now_ms);
        EXPECT_TRUE(pump_until(server, all, now_ms, 80, [&] {
            return alice.leaderboard().size() == 2u;
        }));
        EXPECT_EQ(alice.total_accounts(), 2u);
        EXPECT_EQ(alice.leaderboard()[0].rank, static_cast<uint16_t>(1u));
        EXPECT_EQ(alice.leaderboard()[0].username, std::string("Alice"));
        EXPECT_EQ(alice.leaderboard()[0].elo, 1016);
        EXPECT_EQ(alice.leaderboard()[0].wins, 1u);
        EXPECT_EQ(alice.leaderboard()[1].username, std::string("Bob"));
        EXPECT_EQ(alice.leaderboard()[1].elo, 984);
        EXPECT_EQ(alice.leaderboard()[1].losses, 1u);

        alice.request_profile("Alice", now_ms);
        EXPECT_TRUE(pump_until(server, all, now_ms, 80, [&] {
            return alice.profile().found != 0u && !alice.recent_matches().empty();
        }));
        EXPECT_EQ(alice.profile().rank, 1u);
        EXPECT_EQ(alice.profile().elo, 1016);
        EXPECT_EQ(alice.recent_matches().size(), static_cast<std::size_t>(1u));
        EXPECT_EQ(alice.recent_matches()[0].ranked, 1u);
        EXPECT_EQ(alice.recent_matches()[0].elo_delta, static_cast<int16_t>(16));

        // Ranked Match #3: 3-second consensus deadline emits MatchRated(consensus_ok = 0) if only 1 client submits
        alice.return_to_lobby(now_ms);
        bob.return_to_lobby(now_ms);
        EXPECT_TRUE(pump_until(server, all, now_ms, 80, [&] {
            return alice.state() == OnlineClientState::InLobby &&
                   bob.state() == OnlineClientState::InLobby &&
                   alice.current_room().members[0].in_results == 0u &&
                   alice.current_room().members[1].in_results == 0u;
        }));
        bob.update_member(1u, 1u, true, now_ms);
        EXPECT_TRUE(pump_until(server, all, now_ms, 80, [&] {
            return alice.current_room().members[1].ready == 1u;
        }));
        alice.request_start_match(now_ms);
        MatchStartMsg m3a{}, m3b{};
        bool g3a = false, g3b = false;
        EXPECT_TRUE(pump_until(server, all, now_ms, 120, [&] {
            if (!g3a) g3a = alice.consume_match_start_event(m3a);
            if (!g3b) g3b = bob.consume_match_start_event(m3b);
            return g3a && g3b;
        }));
        alice.report_match_end(0u, 700u, 0xABCD000011112222ULL, 2u, p_alice_win, s_alice_win, now_ms);
        // Advance > 3000 ms (keeping heartbeats alive) without Bob ever submitting
        for (int step = 0; step < 80; ++step) {
            now_ms += 50u;
            server.poll_once(now_ms);
            alice.poll(now_ms);
            bob.poll(now_ms);
            if (alice.match_rated_for(room_id, m3a.match_id) != nullptr) {
                break;
            }
        }
        const MatchRatedMsg* mr3 = alice.match_rated_for(room_id, m3a.match_id);
        EXPECT_TRUE(mr3 != nullptr);
        EXPECT_EQ(mr3->consensus_ok, 0u);
        EXPECT_EQ(alice.elo(), 1016);
    }

    // Phase 2: Restart a fresh OnlineServer on the exact same --data-dir and verify token login + ELO + Leaderboard persist!
    {
        OnlineServer restarted{};
        OnlineServerConfig scfg{};
        scfg.port = 0u;
        scfg.bind_host = "127.0.0.1";
        scfg.data_dir = tmp_dir.string();
        EXPECT_TRUE(restarted.start(scfg));
        const std::string addr = "127.0.0.1:" + std::to_string(restarted.bound_port());

        OnlineClient alice_re{};
        std::vector<OnlineClient*> all = {&alice_re};
        uint64_t now_ms = 50000u;

        EXPECT_TRUE(alice_re.connect_with_token(addr, "Alice", alice_token, def_rules, now_ms));
        EXPECT_TRUE(pump_until(restarted, all, now_ms, 120, [&] {
            return alice_re.state() == OnlineClientState::InBrowser;
        }));
        EXPECT_EQ(alice_re.elo(), 1016);
        EXPECT_EQ(alice_re.wins(), 1u);

        alice_re.request_leaderboard(now_ms);
        EXPECT_TRUE(pump_until(restarted, all, now_ms, 80, [&] {
            return alice_re.leaderboard().size() == 2u;
        }));
        EXPECT_EQ(alice_re.leaderboard()[0].username, std::string("Alice"));
        EXPECT_EQ(alice_re.leaderboard()[0].elo, 1016);
        EXPECT_EQ(alice_re.leaderboard()[1].username, std::string("Bob"));
        EXPECT_EQ(alice_re.leaderboard()[1].elo, 984);
    }

    std::filesystem::remove_all(tmp_dir, ec);
}

EDGECASE_TEST(test_account_store_and_server_rollback_on_disk_write_failure) {
    // Review Fix (Important #3): Failed disk persistence in record_completed_match MUST roll back
    // all in-memory account stats & match history, and OnlineServer MUST report consensus_ok = 0!
    const std::filesystem::path tmp_dir =
        std::filesystem::temp_directory_path() / "edgecase_test_disk_fail_rollback_3_2";
    std::error_code ec{};
    std::filesystem::remove_all(tmp_dir, ec);

    // Part A: AccountStore direct rollback when accounts.tsv.tmp or matches.tsv.tmp cannot be opened
    {
        AccountStore store{};
        EXPECT_TRUE(store.init(tmp_dir.string()));
        Bytes16 s{};
        Bytes32 v{}, tok{};
        AccountRecord ra{}, rb{};
        std::string err{};
        EXPECT_TRUE(store.register_account("Alice", s, v, ra, tok, err));
        EXPECT_TRUE(store.register_account("Bob", s, v, rb, tok, err));

        MatchRecordInput mri{};
        mri.timestamp_unix_s = 1700000500u;
        mri.stage_id = 0u;
        mri.stocks = 4u;
        mri.ranked = 1u;
        mri.player_count = 2u;
        mri.winner_slot = 0u;
        mri.final_frame = 400u;
        mri.slots[0] = MatchRecordSlotInput{0u, ra.account_id, "Alice", 2u, 1u, 3u};
        mri.slots[1] = MatchRecordSlotInput{1u, rb.account_id, "Bob", 1u, 2u, 0u};

        // Case 1: Block accounts.tsv.tmp with a directory
        std::filesystem::create_directories(tmp_dir / "accounts.tsv.tmp", ec);
        MatchRatedBroadcastData rated{};
        EXPECT_TRUE(!store.record_completed_match(mri, rated));
        EXPECT_EQ(store.match_count(), static_cast<std::size_t>(0u));
        EXPECT_EQ(store.find_by_id(ra.account_id)->elo, kDefaultElo);
        EXPECT_EQ(store.find_by_id(ra.account_id)->wins, 0u);
        EXPECT_EQ(store.find_by_id(ra.account_id)->matches_played, 0u);
        EXPECT_EQ(store.find_by_id(ra.account_id)->char_picks[2], 0u);
        EXPECT_EQ(store.find_by_id(rb.account_id)->elo, kDefaultElo);
        EXPECT_EQ(store.find_by_id(rb.account_id)->losses, 0u);
        std::filesystem::remove_all(tmp_dir / "accounts.tsv.tmp", ec);

        // Case 2: Block matches.tsv.tmp with a directory (accounts.tsv must also stay rolled back on disk & RAM!)
        std::filesystem::create_directories(tmp_dir / "matches.tsv.tmp", ec);
        EXPECT_TRUE(!store.record_completed_match(mri, rated));
        EXPECT_EQ(store.match_count(), static_cast<std::size_t>(0u));
        EXPECT_EQ(store.find_by_id(ra.account_id)->elo, kDefaultElo);
        EXPECT_EQ(store.find_by_id(ra.account_id)->wins, 0u);
        EXPECT_EQ(store.find_by_id(rb.account_id)->elo, kDefaultElo);
        std::filesystem::remove_all(tmp_dir / "matches.tsv.tmp", ec);

        // Reloading from disk MUST match rolled-back state (zero divergence between accounts.tsv and matches.tsv)
        AccountStore check_reload{};
        EXPECT_TRUE(check_reload.init(tmp_dir.string()));
        EXPECT_EQ(check_reload.find_by_id(ra.account_id)->elo, kDefaultElo);
        EXPECT_EQ(check_reload.find_by_id(ra.account_id)->wins, 0u);
        EXPECT_EQ(check_reload.match_count(), static_cast<std::size_t>(0u));
    }

    std::filesystem::remove_all(tmp_dir, ec);

    // Part B: OnlineServer live UDP emits consensus_ok = 0 when persistence fails instead of bogus ELO VERIFIED!
    {
        OnlineServer server{};
        OnlineServerConfig scfg{};
        scfg.port = 0u;
        scfg.bind_host = "127.0.0.1";
        scfg.data_dir = tmp_dir.string();
        EXPECT_TRUE(server.start(scfg));
        const std::string addr = "127.0.0.1:" + std::to_string(server.bound_port());
        const uint64_t def_rules = sim::checksum_rules(sim::SimRules::defaults());

        OnlineClient alice{}, bob{};
        std::vector<OnlineClient*> all = {&alice, &bob};
        uint64_t now_ms = 20000u;

        EXPECT_TRUE(alice.connect_register(addr, "Alice", "PassWord1!", def_rules, now_ms));
        EXPECT_TRUE(bob.connect_register(addr, "Bob", "PassWord2!", def_rules, now_ms));
        EXPECT_TRUE(pump_until(server, all, now_ms, 120, [&] {
            return alice.state() == OnlineClientState::InBrowser &&
                   bob.state() == OnlineClientState::InBrowser;
        }));

        alice.create_room("DiskFail Test", "", 0u, 4u, 2u, 2u, true, now_ms);
        EXPECT_TRUE(pump_until(server, all, now_ms, 100, [&] {
            return alice.state() == OnlineClientState::InLobby && alice.current_room().room_id != 0u;
        }));
        const uint32_t room_id = alice.current_room().room_id;
        bob.join_room(room_id, "", now_ms);
        EXPECT_TRUE(pump_until(server, all, now_ms, 100, [&] {
            return bob.state() == OnlineClientState::InLobby && alice.current_room().members.size() == 2u;
        }));
        bob.update_member(0u, 1u, true, now_ms);
        EXPECT_TRUE(pump_until(server, all, now_ms, 100, [&] {
            return alice.current_room().members[1].ready == 1u;
        }));
        alice.request_start_match(now_ms);
        MatchStartMsg ma{}, mb{};
        bool ga = false, gb = false;
        EXPECT_TRUE(pump_until(server, all, now_ms, 120, [&] {
            if (!ga) ga = alice.consume_match_start_event(ma);
            if (!gb) gb = bob.consume_match_start_event(mb);
            return ga && gb;
        }));

        // Block matches.tsv.tmp so persistence fails when consensus agrees
        std::filesystem::create_directories(tmp_dir / "matches.tsv.tmp", ec);
        const std::array<uint8_t, sim::kMaxPlayers> p_win{1u, 2u, 0u, 0u, 0u, 0u};
        const std::array<uint8_t, sim::kMaxPlayers> s_win{2u, 0u, 0u, 0u, 0u, 0u};
        alice.report_match_end(0u, 333u, 0x123456789ABCDEF0ULL, 2u, p_win, s_win, now_ms);
        bob.report_match_end(0u, 333u, 0x123456789ABCDEF0ULL, 2u, p_win, s_win, now_ms);
        EXPECT_TRUE(pump_until(server, all, now_ms, 100, [&] {
            return alice.match_rated_for(room_id, ma.match_id) != nullptr &&
                   bob.match_rated_for(room_id, mb.match_id) != nullptr;
        }));
        EXPECT_EQ(alice.match_rated_for(room_id, ma.match_id)->consensus_ok, 0u);
        EXPECT_EQ(alice.elo(), kDefaultElo);
        EXPECT_EQ(bob.elo(), kDefaultElo);
    }

    std::filesystem::remove_all(tmp_dir, ec);
}

EDGECASE_TEST(test_sha256_hasher_streaming_equivalence) {
    // 1. Empty input matches FIPS 180-4 empty vector
    {
        Sha256Hasher h{};
        const Bytes32 d = h.finalize();
        EXPECT_EQ(
            to_hex(d.data(), d.size()),
            std::string("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
    }

    // 2. Irregular chunk boundaries (1, 7, 63, 64, 65, 131 bytes) match single-shot sha256
    {
        std::vector<uint8_t> payload(200u * 1024u);
        for (std::size_t i = 0; i < payload.size(); ++i) {
            payload[i] = static_cast<uint8_t>((i * 73u + 19u) & 0xFFu);
        }
        const Bytes32 expected = sha256(payload.data(), payload.size());

        const std::array<std::size_t, 6> chunks = {1u, 7u, 63u, 64u, 65u, 131u};
        Sha256Hasher h{};
        std::size_t off = 0u;
        std::size_t ci = 0u;
        while (off < payload.size()) {
            const std::size_t take = std::min(chunks[ci % chunks.size()], payload.size() - off);
            h.update(payload.data() + off, take);
            off += take;
            ++ci;
        }
        const Bytes32 actual = h.finalize();
        EXPECT_TRUE(ct_equal_32(expected, actual));
    }

    // 3. Exact 55, 56, 63, 64, 65-byte boundary lengths match single-shot sha256
    for (std::size_t n : {std::size_t{55}, std::size_t{56}, std::size_t{63}, std::size_t{64}, std::size_t{65}}) {
        std::vector<uint8_t> buf(n, static_cast<uint8_t>(0xA5u));
        Sha256Hasher h{};
        for (std::size_t i = 0; i < n; ++i) {
            h.update(&buf[i], 1u);
        }
        EXPECT_TRUE(ct_equal_32(sha256(buf.data(), buf.size()), h.finalize()));
    }
}

EDGECASE_TEST(test_protocol_mismatch_hello_handshake) {
    // 1. peek_header_any_version accepts any version with valid EDGC magic + MsgType
    {
        HelloMsg hm{};
        hm.req_id = 1u;
        hm.player_name = "OldClient";
        std::vector<uint8_t> wire = encode_hello(hm);
        wire[4] = 1u;  // Simulate older protocol v1 client

        uint8_t ver = 0u;
        MsgType mt{};
        EXPECT_TRUE(peek_header_any_version(wire.data(), wire.size(), ver, mt));
        EXPECT_EQ(ver, 1u);
        EXPECT_EQ(mt, MsgType::Hello);

        // Normal peek_header still rejects mismatched version
        MsgType strict_mt{};
        EXPECT_TRUE(!peek_header(wire.data(), wire.size(), strict_mt));

        // Bad magic, short buffer, or invalid msg type rejected
        std::vector<uint8_t> bad = wire;
        bad[0] = 'X';
        EXPECT_TRUE(!peek_header_any_version(bad.data(), bad.size(), ver, mt));
        EXPECT_TRUE(!peek_header_any_version(wire.data(), 4u, ver, mt));
        std::vector<uint8_t> bad_mt = wire;
        bad_mt[5] = 250u;
        EXPECT_TRUE(!peek_header_any_version(bad_mt.data(), bad_mt.size(), ver, mt));
    }

    // 2. OnlineServer replies with version-matched ErrorResp(ProtocolMismatch) on Hello & Auth handshakes,
    //    and drops non-handshake mismatched packets silently (no amplification).
    OnlineServer srv{};
    OnlineServerConfig cfg{};
    cfg.port = 0u;
    cfg.bind_host = "127.0.0.1";
    EXPECT_TRUE(srv.start(cfg));
    NetAddress srv_addr{};
    EXPECT_TRUE(resolve_ipv4("127.0.0.1", srv.bound_port(), srv_addr));

    UdpSocket raw_sock{};
    EXPECT_TRUE(raw_sock.bind(0u, "127.0.0.1"));

    // 2a. Mismatched Hello (v1) -> single ErrorResp stamped with v1 header
    {
        HelloMsg hm{};
        hm.req_id = 7u;
        hm.player_name = "LegacyGuest";
        std::vector<uint8_t> v1_hello = encode_hello(hm);
        v1_hello[4] = 1u;
        EXPECT_TRUE(raw_sock.send_to(srv_addr, v1_hello.data(), v1_hello.size()));

        std::array<uint8_t, kMaxDatagramBytes> rx{};
        NetAddress from{};
        std::size_t rx_len = 0u;
        bool got_reply = false;
        for (int i = 0; i < 40 && !got_reply; ++i) {
            srv.poll_once(1000u + static_cast<uint64_t>(i * 10));
            got_reply = raw_sock.recv_from(from, rx.data(), rx.size(), rx_len);
        }
        EXPECT_TRUE(got_reply);
        uint8_t reply_ver = 0u;
        MsgType reply_mt{};
        EXPECT_TRUE(peek_header_any_version(rx.data(), rx_len, reply_ver, reply_mt));
        EXPECT_EQ(reply_ver, 1u);
        EXPECT_EQ(reply_mt, MsgType::ErrorResp);

        // Normalize header version byte to decode with current v2 decoder
        rx[4] = kProtocolVersion;
        ErrorRespMsg err{};
        EXPECT_TRUE(decode_error_resp(rx.data(), rx_len, err));
        EXPECT_EQ(err.code, ErrorCode::ProtocolMismatch);
        EXPECT_TRUE(!err.message.empty());
    }

    // 2b. Mismatched AuthChallengeReq (v1) -> also replies ProtocolMismatch
    {
        AuthChallengeReqMsg req{};
        req.req_id = 8u;
        req.username = "Alice";
        std::vector<uint8_t> v1_auth = encode_auth_challenge_req(req);
        v1_auth[4] = 1u;
        EXPECT_TRUE(raw_sock.send_to(srv_addr, v1_auth.data(), v1_auth.size()));

        std::array<uint8_t, kMaxDatagramBytes> rx{};
        NetAddress from{};
        std::size_t rx_len = 0u;
        bool got_reply = false;
        for (int i = 0; i < 40 && !got_reply; ++i) {
            srv.poll_once(2000u + static_cast<uint64_t>(i * 10));
            got_reply = raw_sock.recv_from(from, rx.data(), rx.size(), rx_len);
        }
        EXPECT_TRUE(got_reply);
        uint8_t reply_ver = 0u;
        MsgType reply_mt{};
        EXPECT_TRUE(peek_header_any_version(rx.data(), rx_len, reply_ver, reply_mt));
        EXPECT_EQ(reply_ver, 1u);
        EXPECT_EQ(reply_mt, MsgType::ErrorResp);
    }

    // 2c. Mismatched non-handshake packets (Heartbeat, ListRoomsReq) -> zero replies
    {
        std::vector<uint8_t> v1_hb = encode_heartbeat(HeartbeatMsg{1u, 0u, 100u, 0u, 0u});
        v1_hb[4] = 1u;
        std::vector<uint8_t> v1_list = encode_list_rooms_req(ListRoomsReqMsg{1u, 9u});
        v1_list[4] = 1u;
        EXPECT_TRUE(raw_sock.send_to(srv_addr, v1_hb.data(), v1_hb.size()));
        EXPECT_TRUE(raw_sock.send_to(srv_addr, v1_list.data(), v1_list.size()));

        std::array<uint8_t, kMaxDatagramBytes> rx{};
        NetAddress from{};
        std::size_t rx_len = 0u;
        bool got_any = false;
        for (int i = 0; i < 20; ++i) {
            srv.poll_once(3000u + static_cast<uint64_t>(i * 10));
            if (raw_sock.recv_from(from, rx.data(), rx.size(), rx_len)) {
                got_any = true;
            }
        }
        EXPECT_TRUE(!got_any);
    }

    // 3. OnlineClient receiving ProtocolMismatch ErrorResp while Connecting disconnects cleanly
    //    and preserves last_error_code() == ErrorCode::ProtocolMismatch (instead of timing out).
    {
        UdpSocket fake_future_srv{};
        EXPECT_TRUE(fake_future_srv.bind(0u, "127.0.0.1"));
        const std::string fake_addr = "127.0.0.1:" + std::to_string(fake_future_srv.local_port());

        OnlineClient client{};
        uint64_t now_ms = 5000u;
        EXPECT_TRUE(client.connect_guest(fake_addr, "Tester", 0x1234ULL, now_ms));
        EXPECT_EQ(client.state(), OnlineClientState::Connecting);

        std::array<uint8_t, kMaxDatagramBytes> req_buf{};
        NetAddress cli_addr{};
        std::size_t req_len = 0u;
        bool got_hello = false;
        for (int i = 0; i < 20 && !got_hello; ++i) {
            got_hello = fake_future_srv.recv_from(cli_addr, req_buf.data(), req_buf.size(), req_len);
            if (!got_hello) {
                now_ms += 20u;
                client.poll(now_ms);
            }
        }
        EXPECT_TRUE(got_hello);

        const std::vector<uint8_t> mismatch = encode_error_resp(
            ErrorRespMsg{0u, ErrorCode::ProtocolMismatch, "Client update required (server protocol v3)"},
            kProtocolVersion);
        EXPECT_TRUE(fake_future_srv.send_to(cli_addr, mismatch.data(), mismatch.size()));

        for (int i = 0; i < 20 && client.state() != OnlineClientState::Disconnected; ++i) {
            now_ms += 20u;
            client.poll(now_ms);
        }
        EXPECT_EQ(client.state(), OnlineClientState::Disconnected);
        EXPECT_EQ(client.last_error_code(), ErrorCode::ProtocolMismatch);
        EXPECT_TRUE(client.last_error().find("update") != std::string::npos);
    }
}

EDGECASE_TEST(test_protocol_v3_hazards_enabled_roundtrip_lobby_sync_and_v2_rejection) {
    EXPECT_EQ(kProtocolVersion, static_cast<uint8_t>(13u));

    // 1. Wire round-trip for hazards_enabled = 0u and 1u across all 5 room/match messages
    for (uint8_t hz = 0u; hz <= 1u; ++hz) {
        CreateRoomReqMsg cr{};
        cr.client_id = 11u;
        cr.req_id = 22u;
        cr.room_name = "Hazard Room";
        cr.password_hash = 0u;
        cr.stage_id = static_cast<uint8_t>(edgecase::sim::StageId::StarshipCruiser);
        cr.stocks = 3u;
        cr.max_players = 4u;
        cr.input_delay = 2u;
        cr.rules_checksum = 0x1122334455667788ULL;
        cr.ranked = 0u;
        cr.hazards_enabled = hz;
        CreateRoomReqMsg cr_out{};
        const auto cr_wire = encode_create_room_req(cr);
        EXPECT_TRUE(decode_create_room_req(cr_wire.data(), cr_wire.size(), cr_out));
        EXPECT_EQ(cr_out.hazards_enabled, hz);

        RoomListRespMsg rl{};
        rl.req_id = 33u;
        RoomSummary rs{};
        rs.room_id = 7u;
        rs.room_name = "Neon Express";
        rs.host_name = "Host";
        rs.stage_id = static_cast<uint8_t>(edgecase::sim::StageId::NeonOverpass);
        rs.stocks = 4u;
        rs.player_count = 1u;
        rs.max_players = 6u;
        rs.ranked = 0u;
        rs.hazards_enabled = hz;
        rl.rooms.push_back(rs);
        RoomListRespMsg rl_out{};
        const auto rl_wire = encode_room_list_resp(rl);
        EXPECT_TRUE(decode_room_list_resp(rl_wire.data(), rl_wire.size(), rl_out));
        EXPECT_EQ(rl_out.rooms.size(), static_cast<std::size_t>(1u));
        EXPECT_EQ(rl_out.rooms[0].hazards_enabled, hz);

        RoomSettingsReqMsg rset{};
        rset.client_id = 11u;
        rset.room_id = 7u;
        rset.stage_id = static_cast<uint8_t>(edgecase::sim::StageId::CalderaForge);
        rset.stocks = 3u;
        rset.max_players = 4u;
        rset.input_delay = 2u;
        rset.ranked = 0u;
        rset.hazards_enabled = hz;
        RoomSettingsReqMsg rset_out{};
        const auto rset_wire = encode_room_settings_req(rset);
        EXPECT_TRUE(decode_room_settings_req(rset_wire.data(), rset_wire.size(), rset_out));
        EXPECT_EQ(rset_out.hazards_enabled, hz);

        RoomSnapshotMsg snap{};
        snap.req_id = 44u;
        snap.revision = 5u;
        snap.room_id = 7u;
        snap.host_client_id = 11u;
        snap.room_name = "Caldera";
        snap.stage_id = static_cast<uint8_t>(edgecase::sim::StageId::CalderaForge);
        snap.stocks = 3u;
        snap.max_players = 4u;
        snap.input_delay = 2u;
        snap.ranked = 0u;
        snap.hazards_enabled = hz;
        RoomSnapshotMsg snap_out{};
        const auto snap_wire = encode_room_snapshot(snap);
        EXPECT_TRUE(decode_room_snapshot(snap_wire.data(), snap_wire.size(), snap_out));
        EXPECT_EQ(snap_out.hazards_enabled, hz);

        MatchStartMsg ms{};
        ms.room_id = 7u;
        ms.match_id = 2u;
        ms.match_seed = 999u;
        ms.stage_id = static_cast<uint8_t>(edgecase::sim::StageId::CascadeGorge);
        ms.stocks = 3u;
        ms.input_delay = 2u;
        ms.rules_checksum = 0xAABBCCDDULL;
        ms.ranked = 0u;
        ms.hazards_enabled = hz;
        MatchStartMsg ms_out{};
        const auto ms_wire = encode_match_start(ms);
        EXPECT_TRUE(decode_match_start(ms_wire.data(), ms_wire.size(), ms_out));
        EXPECT_EQ(ms_out.hazards_enabled, hz);
    }

    // 2. End-to-end lobby sync: host creates with hazards ON, toggles OFF -> peer sees OFF in RoomList, Snapshot, MatchStart
    OnlineServer srv{};
    OnlineServerConfig cfg{};
    cfg.port = 0u;
    cfg.bind_host = "127.0.0.1";
    EXPECT_TRUE(srv.start(cfg));
    const std::string addr = "127.0.0.1:" + std::to_string(srv.bound_port());
    const uint64_t def_chk = edgecase::sim::checksum_rules(edgecase::sim::SimRules::defaults());

    OnlineClient host{};
    OnlineClient peer{};
    std::vector<OnlineClient*> both = {&host, &peer};
    uint64_t now_ms = 1000u;

    EXPECT_TRUE(host.connect_guest(addr, "HostA", def_chk, now_ms));
    EXPECT_TRUE(peer.connect_guest(addr, "PeerB", def_chk, now_ms));
    EXPECT_TRUE(pump_until(srv, both, now_ms, 80, [&] {
        return host.state() == OnlineClientState::InBrowser &&
               peer.state() == OnlineClientState::InBrowser;
    }));

    host.create_room(
        "Hazard Lab", "",
        static_cast<uint8_t>(edgecase::sim::StageId::NeonOverpass),
        3u, 4u, 2u, false, true, now_ms);
    EXPECT_TRUE(pump_until(srv, both, now_ms, 80, [&] {
        return host.state() == OnlineClientState::InLobby && host.current_room().room_id != 0u;
    }));
    EXPECT_EQ(host.current_room().hazards_enabled, static_cast<uint8_t>(1u));

    // Host updates to StarshipCruiser with hazards OFF
    host.update_room_settings(
        static_cast<uint8_t>(edgecase::sim::StageId::StarshipCruiser),
        3u, 4u, 2u, false, false, now_ms);
    EXPECT_TRUE(pump_until(srv, both, now_ms, 80, [&] {
        return host.current_room().stage_id == static_cast<uint8_t>(edgecase::sim::StageId::StarshipCruiser) &&
               host.current_room().hazards_enabled == 0u;
    }));

    // Legacy 5-arg update_room_settings overload must preserve hazards_enabled == 0u!
    host.update_room_settings(
        static_cast<uint8_t>(edgecase::sim::StageId::StarshipCruiser),
        4u, 4u, 2u, now_ms);
    EXPECT_TRUE(pump_until(srv, both, now_ms, 80, [&] {
        return host.current_room().stocks == 4u;
    }));
    EXPECT_EQ(host.current_room().hazards_enabled, static_cast<uint8_t>(0u));

    peer.request_room_list(now_ms);
    EXPECT_TRUE(pump_until(srv, both, now_ms, 80, [&] {
        return !peer.rooms().empty();
    }));
    EXPECT_EQ(peer.rooms()[0].stage_id, static_cast<uint8_t>(edgecase::sim::StageId::StarshipCruiser));
    EXPECT_EQ(peer.rooms()[0].hazards_enabled, static_cast<uint8_t>(0u));

    peer.join_room(host.current_room().room_id, "", now_ms);
    EXPECT_TRUE(pump_until(srv, both, now_ms, 80, [&] {
        return peer.state() == OnlineClientState::InLobby &&
               peer.current_room().members.size() == 2u;
    }));
    EXPECT_EQ(peer.current_room().hazards_enabled, static_cast<uint8_t>(0u));

    peer.update_member(1u, 1u, true, now_ms);
    EXPECT_TRUE(pump_until(srv, both, now_ms, 80, [&] {
        return host.current_room().members.size() == 2u &&
               host.current_room().members[1].ready == 1u;
    }));

    host.request_start_match(now_ms);
    MatchStartMsg m_host{};
    MatchStartMsg m_peer{};
    bool got_h = false;
    bool got_p = false;
    EXPECT_TRUE(pump_until(srv, both, now_ms, 80, [&] {
        if (!got_h) got_h = host.consume_match_start_event(m_host);
        if (!got_p) got_p = peer.consume_match_start_event(m_peer);
        return got_h && got_p;
    }));
    EXPECT_EQ(m_host.hazards_enabled, static_cast<uint8_t>(0u));
    EXPECT_EQ(m_peer.hazards_enabled, static_cast<uint8_t>(0u));
    EXPECT_EQ(m_peer.stage_id, static_cast<uint8_t>(edgecase::sim::StageId::StarshipCruiser));

    // 3. Protocol v2 Hello rejected cleanly with ProtocolMismatch (echoing v2 in ErrorResp header)
    {
        UdpSocket raw_sock{};
        EXPECT_TRUE(raw_sock.bind(0u, "127.0.0.1"));
        NetAddress srv_addr{};
        EXPECT_TRUE(resolve_ipv4("127.0.0.1", srv.bound_port(), srv_addr));
        HelloMsg old_hello{77u, 12345ULL, def_chk, "OldV2"};
        std::vector<uint8_t> v2_wire = encode_hello(old_hello);
        v2_wire[4] = 2u;  // Protocol v2 client
        EXPECT_TRUE(raw_sock.send_to(srv_addr, v2_wire.data(), v2_wire.size()));

        std::array<uint8_t, kMaxDatagramBytes> rx{};
        NetAddress from{};
        std::size_t rx_len = 0u;
        bool got_reply = false;
        for (int i = 0; i < 40 && !got_reply; ++i) {
            now_ms += 10u;
            srv.poll_once(now_ms);
            got_reply = raw_sock.recv_from(from, rx.data(), rx.size(), rx_len);
        }
        EXPECT_TRUE(got_reply);
        uint8_t reply_ver = 0u;
        MsgType reply_mt{};
        EXPECT_TRUE(peek_header_any_version(rx.data(), rx_len, reply_ver, reply_mt));
        EXPECT_EQ(reply_ver, static_cast<uint8_t>(2u));
        EXPECT_EQ(reply_mt, MsgType::ErrorResp);
        rx[4] = kProtocolVersion;
        ErrorRespMsg err{};
        EXPECT_TRUE(decode_error_resp(rx.data(), rx_len, err));
        EXPECT_EQ(err.code, ErrorCode::ProtocolMismatch);
    }
}

EDGECASE_TEST(test_pass54_protocol_v4_12_slot_lobby_and_legacy_account_store) {
    // 1. Review Focus #5: AccountStore loads legacy 18-column (8-character) accounts.tsv rows into 12 slots cleanly
    {
        const std::filesystem::path tmp_dir =
            std::filesystem::temp_directory_path() / "edgecase_test_account_store_pass54";
        std::error_code ec{};
        std::filesystem::remove_all(tmp_dir, ec);
        std::filesystem::create_directories(tmp_dir, ec);

        // Build valid hex salt (16B = 32 hex), verifier (32B = 64 hex), token_hash (32B = 64 hex)
        const std::string hex16(32u, 'a');
        const std::string hex32(64u, 'b');
        const std::string hex32_zero(64u, '0');
        {
            std::ofstream ofs(tmp_dir / "accounts.tsv", std::ios::binary | std::ios::trunc);
            ofs << "#EDGECASE_ACCOUNTS_V1\n";
            // 10 core cols + 8 legacy char_picks cols = 18 cols total
            ofs << "1\tLegacyPilot\t" << hex16 << "\t" << hex32 << "\t" << hex32_zero
                << "\t1150\t4\t2\t1\t7\t1\t0\t3\t2\t1\t0\t0\t0\n";
        }

        AccountStore store{};
        EXPECT_TRUE(store.init(tmp_dir.string()));
        EXPECT_EQ(store.account_count(), static_cast<std::size_t>(1u));
        const AccountRecord* leg = store.find_by_username("LegacyPilot");
        EXPECT_TRUE(leg != nullptr);
        const uint32_t leg_id = (leg != nullptr) ? leg->account_id : 0u;
        if (leg != nullptr) {
            EXPECT_EQ(leg->elo, 1150);
            EXPECT_EQ(leg->char_picks[2], 3u);
            EXPECT_EQ(leg->char_picks[3], 2u);
            for (std::size_t c = 9u; c < edgecase::sim::kCharacterCount; ++c) {
                EXPECT_EQ(leg->char_picks[c], 0u);
            }
        }

        // Record a match using Quake (5) and Custom6 (11), reload from disk, verify all 12 slots survive
        std::string err{};
        Bytes16 salt{};
        Bytes32 ver{}, tok{};
        AccountRecord q_created{};
        EXPECT_TRUE(store.register_account("QuakeMain", salt, ver, q_created, tok, err));
        const uint32_t second_id = q_created.account_id;

        MatchRecordInput m{};
        m.timestamp_unix_s = 1700005400u;
        m.stage_id = static_cast<uint8_t>(edgecase::sim::StageId::StarshipCruiser);
        m.stocks = 3u;
        m.ranked = 1u;
        m.player_count = 2u;
        m.winner_slot = 0u;
        m.final_frame = 500u;
        m.slots[0] = MatchRecordSlotInput{
            0u, second_id, "QuakeMain",
            static_cast<uint8_t>(edgecase::sim::CharacterId::Quake), 1u, 2u};
        m.slots[1] = MatchRecordSlotInput{
            1u, leg_id, "LegacyPilot",
            static_cast<uint8_t>(edgecase::sim::CharacterId::Custom6), 2u, 0u};
        MatchRatedBroadcastData rated{};
        EXPECT_TRUE(store.record_completed_match(m, rated));

        AccountStore reloaded{};
        EXPECT_TRUE(reloaded.init(tmp_dir.string()));
        EXPECT_EQ(reloaded.account_count(), static_cast<std::size_t>(2u));
        const AccountRecord* q_rec = reloaded.find_by_username("QuakeMain");
        const AccountRecord* l_rec = reloaded.find_by_username("LegacyPilot");
        EXPECT_TRUE(q_rec != nullptr && l_rec != nullptr);
        EXPECT_EQ(q_rec->char_picks[static_cast<std::size_t>(edgecase::sim::CharacterId::Quake)], 1u);
        EXPECT_EQ(l_rec->char_picks[static_cast<std::size_t>(edgecase::sim::CharacterId::Custom6)], 1u);
        EXPECT_EQ(l_rec->char_picks[2], 3u);
        std::filesystem::remove_all(tmp_dir, ec);
    }

    // 2. Online lobby preserves Quake (5) & Custom6 (11) character selections without clamping to 7
    {
        OnlineServer srv{};
        OnlineServerConfig cfg{};
        cfg.port = 0u;
        cfg.bind_host = "127.0.0.1";
        EXPECT_TRUE(srv.start(cfg));
        const std::string addr = "127.0.0.1:" + std::to_string(srv.bound_port());
        OnlineClient host{};
        OnlineClient peer{};
        const uint64_t def_chk = edgecase::sim::checksum_rules(edgecase::sim::default_rules());
        uint64_t now_ms = 5000u;
        EXPECT_TRUE(host.connect_guest(addr, "QuakeHost", def_chk, now_ms));
        EXPECT_TRUE(peer.connect_guest(addr, "CustomPeer", def_chk, now_ms));
        std::vector<OnlineClient*> both = {&host, &peer};
        EXPECT_TRUE(pump_until(srv, both, now_ms, 80, [&] {
            return host.state() == OnlineClientState::InBrowser &&
                   peer.state() == OnlineClientState::InBrowser;
        }));

        host.create_room("TwelveSlots", "", 0u, 3u, 4u, 2u, false, true, now_ms);
        EXPECT_TRUE(pump_until(srv, both, now_ms, 80, [&] {
            return host.state() == OnlineClientState::InLobby;
        }));
        peer.join_room(host.current_room().room_id, "", now_ms);
        EXPECT_TRUE(pump_until(srv, both, now_ms, 80, [&] {
            return peer.state() == OnlineClientState::InLobby &&
                   host.current_room().members.size() == 2u;
        }));

        const uint8_t quake_id = static_cast<uint8_t>(edgecase::sim::CharacterId::Quake);
        const uint8_t custom6_id = static_cast<uint8_t>(edgecase::sim::CharacterId::Custom6);
        host.update_member(quake_id, 0u, true, now_ms);
        peer.update_member(custom6_id, 1u, true, now_ms);
        EXPECT_TRUE(pump_until(srv, both, now_ms, 80, [&] {
            return host.current_room().members.size() == 2u &&
                   host.current_room().members[0].character_id == quake_id &&
                   host.current_room().members[1].character_id == custom6_id &&
                   host.current_room().members[0].ready == 1u &&
                   host.current_room().members[1].ready == 1u;
        }));
        EXPECT_EQ(peer.current_room().members[0].character_id, quake_id);
        EXPECT_EQ(peer.current_room().members[1].character_id, custom6_id);
    }
}

EDGECASE_TEST(test_pass63_protocol_v5_items_mode_roundtrip_lobby_and_ranked_lock) {
    // 1. Wire round-trip for items_mode = 0..3 across all 5 room/match messages
    for (uint8_t im = 0u; im <= 3u; ++im) {
        CreateRoomReqMsg cr{};
        cr.client_id = 11u;
        cr.req_id = 22u;
        cr.room_name = "Items Room";
        cr.stage_id = 0u;
        cr.stocks = 3u;
        cr.max_players = 4u;
        cr.input_delay = 2u;
        cr.rules_checksum = 0x1122334455667788ULL;
        cr.ranked = 0u;
        cr.hazards_enabled = 1u;
        cr.items_mode = im;
        CreateRoomReqMsg cr_out{};
        const auto cr_wire = encode_create_room_req(cr);
        EXPECT_TRUE(decode_create_room_req(cr_wire.data(), cr_wire.size(), cr_out));
        EXPECT_EQ(cr_out.items_mode, im);

        RoomListRespMsg rl{};
        rl.req_id = 33u;
        RoomSummary rs{};
        rs.room_id = 7u;
        rs.room_name = "Items Room";
        rs.host_name = "Host";
        rs.max_players = 4u;
        rs.items_mode = im;
        rl.rooms.push_back(rs);
        RoomListRespMsg rl_out{};
        const auto rl_wire = encode_room_list_resp(rl);
        EXPECT_TRUE(decode_room_list_resp(rl_wire.data(), rl_wire.size(), rl_out));
        EXPECT_EQ(rl_out.rooms[0].items_mode, im);

        RoomSettingsReqMsg rset{};
        rset.client_id = 11u;
        rset.room_id = 7u;
        rset.stocks = 3u;
        rset.max_players = 4u;
        rset.input_delay = 2u;
        rset.items_mode = im;
        RoomSettingsReqMsg rset_out{};
        const auto rset_wire = encode_room_settings_req(rset);
        EXPECT_TRUE(decode_room_settings_req(rset_wire.data(), rset_wire.size(), rset_out));
        EXPECT_EQ(rset_out.items_mode, im);

        RoomSnapshotMsg snap{};
        snap.room_id = 7u;
        snap.room_name = "Items Room";
        snap.items_mode = im;
        RoomSnapshotMsg snap_out{};
        const auto snap_wire = encode_room_snapshot(snap);
        EXPECT_TRUE(decode_room_snapshot(snap_wire.data(), snap_wire.size(), snap_out));
        EXPECT_EQ(snap_out.items_mode, im);

        MatchStartMsg ms{};
        ms.room_id = 7u;
        ms.match_id = 2u;
        ms.items_mode = im;
        MatchStartMsg ms_out{};
        const auto ms_wire = encode_match_start(ms);
        EXPECT_TRUE(decode_match_start(ms_wire.data(), ms_wire.size(), ms_out));
        EXPECT_EQ(ms_out.items_mode, im);
    }

    // 2. End-to-end lobby sync + legacy overload preservation + Review Focus #5 Ranked forces items_mode == 0u
    OnlineServer srv{};
    OnlineServerConfig cfg{};
    cfg.port = 0u;
    cfg.bind_host = "127.0.0.1";
    EXPECT_TRUE(srv.start(cfg));
    const std::string addr = "127.0.0.1:" + std::to_string(srv.bound_port());
    const uint64_t def_chk = edgecase::sim::checksum_rules(edgecase::sim::default_rules());

    OnlineClient host{};
    OnlineClient peer{};
    std::vector<OnlineClient*> both = {&host, &peer};
    uint64_t now_ms = 6000u;

    EXPECT_TRUE(host.connect_register(addr, "ItemHost", "SecretPass123", def_chk, now_ms));
    EXPECT_TRUE(peer.connect_register(addr, "ItemPeer", "SecretPass456", def_chk, now_ms));
    EXPECT_TRUE(pump_until(srv, both, now_ms, 120, [&] {
        return host.state() == OnlineClientState::InBrowser &&
               peer.state() == OnlineClientState::InBrowser;
    }));

    // Create casual room with items_mode = High (3)
    host.create_room("Chaos Arena", "", 0u, 3u, 4u, 2u, false, true, 3u, now_ms);
    EXPECT_TRUE(pump_until(srv, both, now_ms, 80, [&] {
        return host.state() == OnlineClientState::InLobby && host.current_room().room_id != 0u;
    }));
    EXPECT_EQ(host.current_room().items_mode, static_cast<uint8_t>(3u));

    // Legacy 5-arg update_room_settings must preserve items_mode == 3u
    host.update_room_settings(0u, 4u, 4u, 2u, now_ms);
    EXPECT_TRUE(pump_until(srv, both, now_ms, 80, [&] {
        return host.current_room().stocks == 4u;
    }));
    EXPECT_EQ(host.current_room().items_mode, static_cast<uint8_t>(3u));

    // Toggle Ranked ON while requesting items_mode == 3u -> server MUST force items_mode == 0u!
    host.update_room_settings(0u, 4u, 4u, 2u, true, false, 3u, now_ms);
    EXPECT_TRUE(pump_until(srv, both, now_ms, 80, [&] {
        return host.current_room().ranked == 1u;
    }));
    EXPECT_EQ(host.current_room().items_mode, static_cast<uint8_t>(0u));

    // Toggle back to Casual with items_mode = Low (1) -> peer sees 1 in RoomList, Snapshot, and MatchStart
    host.update_room_settings(0u, 3u, 4u, 2u, false, true, 1u, now_ms);
    EXPECT_TRUE(pump_until(srv, both, now_ms, 80, [&] {
        return host.current_room().ranked == 0u && host.current_room().items_mode == 1u;
    }));

    peer.request_room_list(now_ms);
    EXPECT_TRUE(pump_until(srv, both, now_ms, 80, [&] { return !peer.rooms().empty(); }));
    EXPECT_EQ(peer.rooms()[0].items_mode, static_cast<uint8_t>(1u));

    peer.join_room(host.current_room().room_id, "", now_ms);
    EXPECT_TRUE(pump_until(srv, both, now_ms, 80, [&] {
        return peer.state() == OnlineClientState::InLobby && peer.current_room().members.size() == 2u;
    }));
    EXPECT_EQ(peer.current_room().items_mode, static_cast<uint8_t>(1u));

    peer.update_member(0u, 1u, true, now_ms);
    EXPECT_TRUE(pump_until(srv, both, now_ms, 80, [&] {
        return host.current_room().members.size() == 2u && host.current_room().members[1].ready == 1u;
    }));
    host.request_start_match(now_ms);
    MatchStartMsg m_h{};
    MatchStartMsg m_p{};
    bool gh = false;
    bool gp = false;
    EXPECT_TRUE(pump_until(srv, both, now_ms, 80, [&] {
        if (!gh) gh = host.consume_match_start_event(m_h);
        if (!gp) gp = peer.consume_match_start_event(m_p);
        return gh && gp;
    }));
    EXPECT_EQ(m_h.items_mode, static_cast<uint8_t>(1u));
    EXPECT_EQ(m_p.items_mode, static_cast<uint8_t>(1u));

    // Creating a Ranked room directly while sending items_mode = 3u -> server MUST force items_mode == 0u!
    host.leave_room(now_ms);
    peer.leave_room(now_ms);
    EXPECT_TRUE(pump_until(srv, both, now_ms, 80, [&] {
        return host.state() == OnlineClientState::InBrowser && peer.state() == OnlineClientState::InBrowser;
    }));
    host.create_room("Ranked Pure", "", 0u, 3u, 2u, 2u, true, false, 3u, now_ms);
    EXPECT_TRUE(pump_until(srv, both, now_ms, 80, [&] {
        return host.state() == OnlineClientState::InLobby && host.current_room().room_id != 0u;
    }));
    EXPECT_EQ(host.current_room().ranked, static_cast<uint8_t>(1u));
    EXPECT_EQ(host.current_room().items_mode, static_cast<uint8_t>(0u));
}

EDGECASE_TEST(test_pass70_protocol_v9_ultimates_ranked_lock_and_slot_migration) {
    EXPECT_EQ(kProtocolVersion, static_cast<uint8_t>(13u));

    // 1. ultimates_enabled wire round-trip across all 5 room/match messages
    for (uint8_t ult = 0u; ult <= 1u; ++ult) {
        CreateRoomReqMsg cr{};
        cr.client_id = 1u;
        cr.req_id = 2u;
        cr.room_name = "Ult Room";
        cr.stage_id = 0u;
        cr.stocks = 3u;
        cr.max_players = 4u;
        cr.input_delay = 2u;
        cr.rules_checksum = 0x1234ULL;
        cr.ranked = 0u;
        cr.hazards_enabled = 1u;
        cr.items_mode = 2u;
        cr.ultimates_enabled = ult;
        CreateRoomReqMsg cr_out{};
        const auto cr_w = encode_create_room_req(cr);
        EXPECT_TRUE(decode_create_room_req(cr_w.data(), cr_w.size(), cr_out));
        EXPECT_EQ(cr_out.ultimates_enabled, ult);

        RoomListRespMsg rl{};
        rl.req_id = 3u;
        RoomSummary rs{};
        rs.room_id = 10u;
        rs.room_name = "Ult List";
        rs.host_name = "Host";
        rs.ultimates_enabled = ult;
        rl.rooms.push_back(rs);
        RoomListRespMsg rl_out{};
        const auto rl_w = encode_room_list_resp(rl);
        EXPECT_TRUE(decode_room_list_resp(rl_w.data(), rl_w.size(), rl_out));
        EXPECT_EQ(rl_out.rooms.size(), static_cast<std::size_t>(1u));
        EXPECT_EQ(rl_out.rooms[0].ultimates_enabled, ult);

        RoomSettingsReqMsg rset{};
        rset.client_id = 1u;
        rset.room_id = 10u;
        rset.ultimates_enabled = ult;
        RoomSettingsReqMsg rset_out{};
        const auto rset_w = encode_room_settings_req(rset);
        EXPECT_TRUE(decode_room_settings_req(rset_w.data(), rset_w.size(), rset_out));
        EXPECT_EQ(rset_out.ultimates_enabled, ult);

        RoomSnapshotMsg snap{};
        snap.room_id = 10u;
        snap.ultimates_enabled = ult;
        RoomSnapshotMsg snap_out{};
        const auto snap_w = encode_room_snapshot(snap);
        EXPECT_TRUE(decode_room_snapshot(snap_w.data(), snap_w.size(), snap_out));
        EXPECT_EQ(snap_out.ultimates_enabled, ult);

        MatchStartMsg ms{};
        ms.room_id = 10u;
        ms.match_id = 1u;
        ms.ultimates_enabled = ult;
        MatchStartMsg ms_out{};
        const auto ms_w = encode_match_start(ms);
        EXPECT_TRUE(decode_match_start(ms_w.data(), ms_w.size(), ms_out));
        EXPECT_EQ(ms_out.ultimates_enabled, ult);
    }

    // 2. Ranked locks hazards_enabled=0, items_mode=0, ultimates_enabled=0; lobby accepts Esper(6) & Custom6(12)
    OnlineServer srv{};
    OnlineServerConfig cfg{};
    cfg.port = 0u;
    cfg.bind_host = "127.0.0.1";
    EXPECT_TRUE(srv.start(cfg));
    const std::string addr = "127.0.0.1:" + std::to_string(srv.bound_port());
    const uint64_t def_chk = edgecase::sim::checksum_rules(edgecase::sim::default_rules());

    OnlineClient host{};
    OnlineClient peer{};
    std::vector<OnlineClient*> both = {&host, &peer};
    uint64_t now_ms = 9000u;
    EXPECT_TRUE(host.connect_register(addr, "UltHost", "Pass1234", def_chk, now_ms));
    EXPECT_TRUE(peer.connect_register(addr, "UltPeer", "Pass5678", def_chk, now_ms));
    EXPECT_TRUE(pump_until(srv, both, now_ms, 120, [&] {
        return host.state() == OnlineClientState::InBrowser &&
               peer.state() == OnlineClientState::InBrowser;
    }));

    host.create_room("Ranked Lock", "", 0u, 3u, 2u, 2u, true, true, 3u, true, now_ms);
    EXPECT_TRUE(pump_until(srv, both, now_ms, 80, [&] {
        return host.state() == OnlineClientState::InLobby && host.current_room().room_id != 0u;
    }));
    EXPECT_EQ(host.current_room().ranked, static_cast<uint8_t>(1u));
    EXPECT_EQ(host.current_room().hazards_enabled, static_cast<uint8_t>(0u));
    EXPECT_EQ(host.current_room().items_mode, static_cast<uint8_t>(0u));
    EXPECT_EQ(host.current_room().ultimates_enabled, static_cast<uint8_t>(0u));

    // Switch to unranked with all three enabled and wait for a fresh snapshot + RoomListResp
    const uint32_t rev_ranked_create = host.current_room().revision;
    host.update_room_settings(0u, 3u, 2u, 2u, false, true, 2u, true, now_ms);
    EXPECT_TRUE(pump_until(srv, both, now_ms, 80, [&] {
        return host.current_room().revision > rev_ranked_create &&
               host.current_room().ranked == 0u &&
               host.current_room().hazards_enabled == 1u &&
               host.current_room().items_mode == 2u &&
               host.current_room().ultimates_enabled == 1u;
    }));
    peer.request_room_list(now_ms);
    EXPECT_TRUE(pump_until(srv, both, now_ms, 80, [&] {
        return !peer.rooms().empty();
    }));
    EXPECT_EQ(peer.rooms()[0].ultimates_enabled, static_cast<uint8_t>(1u));

    // Switch back to ranked while requesting hazards=true, items=3, ultimates=true; wait for fresh snapshot
    const uint32_t rev_unranked = host.current_room().revision;
    host.update_room_settings(0u, 3u, 2u, 2u, true, true, 3u, true, now_ms);
    EXPECT_TRUE(pump_until(srv, both, now_ms, 80, [&] {
        return host.current_room().revision > rev_unranked &&
               host.current_room().ranked == 1u;
    }));
    EXPECT_EQ(host.current_room().hazards_enabled, static_cast<uint8_t>(0u));
    EXPECT_EQ(host.current_room().items_mode, static_cast<uint8_t>(0u));
    EXPECT_EQ(host.current_room().ultimates_enabled, static_cast<uint8_t>(0u));

    peer.join_room(host.current_room().room_id, "", now_ms);
    EXPECT_TRUE(pump_until(srv, both, now_ms, 80, [&] {
        return peer.state() == OnlineClientState::InLobby && peer.current_room().members.size() == 2u;
    }));
    host.update_member(static_cast<uint8_t>(edgecase::sim::CharacterId::Esper), 0u, false, now_ms);
    peer.update_member(static_cast<uint8_t>(edgecase::sim::CharacterId::Custom6), 1u, true, now_ms);
    EXPECT_TRUE(pump_until(srv, both, now_ms, 80, [&] {
        return host.current_room().members.size() == 2u &&
               host.current_room().members[0].character_id == 6u &&
               host.current_room().members[1].character_id == static_cast<uint8_t>(edgecase::sim::CharacterId::Custom6);
    }));

    // 3. Legacy 12->14 slot migration in accounts.tsv and matches.tsv (#schema=3)
    const std::filesystem::path tmp_dir =
        std::filesystem::temp_directory_path() / "edgecase_test_account_store_pass70";
    std::error_code ec{};
    std::filesystem::remove_all(tmp_dir, ec);
    std::filesystem::create_directories(tmp_dir, ec);

    const std::string hex16(32u, 'a');
    const std::string hex32(64u, 'b');
    const std::string hex32_zero(64u, '0');
    {
        std::ofstream ofs(tmp_dir / "accounts.tsv", std::ios::binary | std::ios::trunc);
        ofs << "#EDGECASE_ACCOUNTS_V1\n";
        // 10 core cols + 12 legacy char_picks cols (indices 0..11)
        ofs << "1\tOldCustom\t" << hex16 << "\t" << hex32 << "\t" << hex32_zero
            << "\t1200\t3\t1\t0\t4\t1\t2\t3\t4\t5\t6\t7\t8\t9\t10\t11\t12\n";
    }
    {
        std::ofstream ofs(tmp_dir / "matches.tsv", std::ios::binary | std::ios::trunc);
        ofs << "#EDGECASE_MATCHES_V1\n";
        // Legacy match without #schema=2/#schema=3: char 5 stays 5 (Quake), char 6 (old Custom1) shifts -> 8!
        ofs << "1\t1700000000\t0\t3\t0\t2\t0\t300"
            << "\t1\tOldCustom\t6\t1\t1200\t0\t2"
            << "\t0\tGuest\t5\t2\t1000\t0\t0\n";
    }

    AccountStore store{};
    EXPECT_TRUE(store.init(tmp_dir.string()));
    const AccountRecord* acc = store.find_by_username("OldCustom");
    EXPECT_TRUE(acc != nullptr);
    if (acc != nullptr) {
        EXPECT_EQ(acc->char_picks[0], 1u);
        EXPECT_EQ(acc->char_picks[5], 6u);
        EXPECT_EQ(acc->char_picks[6], 0u);   // Esper inserted as 0!
        EXPECT_EQ(acc->char_picks[7], 0u);   // Civic inserted as 0!
        EXPECT_EQ(acc->char_picks[8], 0u);   // Fluxo inserted as 0!
        EXPECT_EQ(acc->char_picks[9], 7u);   // old Custom1 -> Custom1 (9)
        EXPECT_EQ(acc->char_picks[14], 12u); // old Custom6 -> Custom6 (14)
    }
    StoreProfileSummary prof{};
    std::vector<StoreRecentMatch> recent{};
    EXPECT_TRUE(store.get_profile("OldCustom", prof, recent, 5u));
    EXPECT_EQ(recent.size(), static_cast<std::size_t>(1u));
    EXPECT_EQ(recent[0].character_id, static_cast<uint8_t>(9u));

    // Recording a new match with Esper (6) writes #schema=4 so reload MUST NOT shift Esper!
    MatchRecordInput nm{};
    nm.timestamp_unix_s = 1700000010u;
    nm.stage_id = 0u;
    nm.stocks = 3u;
    nm.ranked = 0u;
    nm.player_count = 2u;
    nm.winner_slot = 0u;
    nm.final_frame = 200u;
    nm.slots[0] = MatchRecordSlotInput{0u, acc->account_id, "OldCustom", 6u, 1u, 1u};
    nm.slots[1] = MatchRecordSlotInput{1u, 0u, "Guest", 5u, 2u, 0u};
    MatchRatedBroadcastData rated{};
    EXPECT_TRUE(store.record_completed_match(nm, rated));

    AccountStore reloaded{};
    EXPECT_TRUE(reloaded.init(tmp_dir.string()));
    EXPECT_TRUE(reloaded.get_profile("OldCustom", prof, recent, 5u));
    EXPECT_EQ(recent.size(), static_cast<std::size_t>(2u));
    EXPECT_EQ(recent[0].character_id, static_cast<uint8_t>(6u));  // Esper stayed 6!
    EXPECT_EQ(recent[1].character_id, static_cast<uint8_t>(9u));  // Legacy Custom1 stayed 9!
    std::filesystem::remove_all(tmp_dir, ec);
}

EDGECASE_TEST(AccountStoreDualMigration12And13To14SchemaV3) {
    EXPECT_EQ(kProtocolVersion, static_cast<uint8_t>(13u));
    const std::filesystem::path tmp_dir =
        std::filesystem::temp_directory_path() / "edgecase_test_account_store_pass80";
    std::error_code ec{};
    std::filesystem::remove_all(tmp_dir, ec);
    std::filesystem::create_directories(tmp_dir, ec);

    const std::string hex16(32u, 'c');
    const std::string hex32(64u, 'd');
    const std::string hex32_zero(64u, '0');
    {
        std::ofstream ofs(tmp_dir / "accounts.tsv", std::ios::binary | std::ios::trunc);
        ofs << "#EDGECASE_ACCOUNTS_V1\n";
        // Row 1: pre-v0.7.0 12-col pick history (0..5 built-ins, 6..11 Custom1..6)
        ofs << "1\tLegacyV6\t" << hex16 << "\t" << hex32 << "\t" << hex32_zero
            << "\t1100\t1\t0\t0\t1\t10\t20\t30\t40\t50\t60\t70\t80\t90\t100\t110\t120\n";
        // Row 2: v0.7.x 13-col pick history (0..6 built-ins incl. Esper=6, 7..12 Custom1..6)
        ofs << "2\tLegacyV7\t" << hex16 << "\t" << hex32 << "\t" << hex32_zero
            << "\t1250\t2\t1\t0\t3\t1\t2\t3\t4\t5\t6\t7\t8\t9\t10\t11\t12\t13\n";
        // Row 3: v0.7.x 13-col account to verify #schema=2 cid 12 (Custom6) -> 14
        ofs << "3\tLegacyC6\t" << hex16 << "\t" << hex32 << "\t" << hex32_zero
            << "\t1050\t0\t1\t0\t1\t0\t0\t0\t0\t0\t0\t0\t0\t0\t0\t0\t0\t1\n";
    }
    {
        // First load v1 (unversioned) match file: cid 5 stays 5, cid 6 shifts +3 -> 9
        std::ofstream ofs(tmp_dir / "matches.tsv", std::ios::binary | std::ios::trunc);
        ofs << "#EDGECASE_MATCHES_V1\n";
        ofs << "1\t1700001000\t0\t3\t0\t2\t0\t250"
            << "\t1\tLegacyV6\t6\t1\t1100\t0\t2"
            << "\t2\tLegacyV7\t5\t2\t1250\t0\t0\n";
    }

    AccountStore store_v1{};
    EXPECT_TRUE(store_v1.init(tmp_dir.string()));
    const AccountRecord* v6 = store_v1.find_by_username("LegacyV6");
    const AccountRecord* v7 = store_v1.find_by_username("LegacyV7");
    EXPECT_TRUE(v6 != nullptr && v7 != nullptr);
    if (v6 != nullptr) {
        EXPECT_EQ(v6->char_picks[5], 60u);
        EXPECT_EQ(v6->char_picks[6], 0u);
        EXPECT_EQ(v6->char_picks[7], 0u);
        EXPECT_EQ(v6->char_picks[8], 0u);
        EXPECT_EQ(v6->char_picks[9], 70u);
        EXPECT_EQ(v6->char_picks[14], 120u);
    }
    if (v7 != nullptr) {
        EXPECT_EQ(v7->char_picks[5], 6u);
        EXPECT_EQ(v7->char_picks[6], 7u);
        EXPECT_EQ(v7->char_picks[7], 0u);
        EXPECT_EQ(v7->char_picks[8], 0u);
        EXPECT_EQ(v7->char_picks[9], 8u);
        EXPECT_EQ(v7->char_picks[14], 13u);
    }
    StoreProfileSummary prof{};
    std::vector<StoreRecentMatch> recent{};
    EXPECT_TRUE(store_v1.get_profile("LegacyV6", prof, recent, 5u));
    EXPECT_EQ(recent.size(), static_cast<std::size_t>(1u));
    EXPECT_EQ(recent[0].character_id, static_cast<uint8_t>(9u));
    EXPECT_TRUE(store_v1.get_profile("LegacyV7", prof, recent, 5u));
    EXPECT_EQ(recent[0].character_id, static_cast<uint8_t>(5u));

    // Now test v0.7.x #schema=2 matches: Esper (6) stays 6, v0.7.x Custom1 (7) shifts +2 -> 9, Custom6 (12) -> 14
    {
        std::ofstream ofs(tmp_dir / "matches.tsv", std::ios::binary | std::ios::trunc);
        ofs << "#EDGECASE_MATCHES_V1\n#schema=2\n";
        ofs << "2\t1700002000\t0\t3\t0\t3\t0\t260"
            << "\t2\tLegacyV7\t6\t1\t1250\t0\t1"
            << "\t1\tLegacyV6\t7\t2\t1100\t0\t0"
            << "\t3\tLegacyC6\t12\t3\t1050\t0\t0\n";
    }
    AccountStore store_v2{};
    EXPECT_TRUE(store_v2.init(tmp_dir.string()));
    EXPECT_TRUE(store_v2.get_profile("LegacyV7", prof, recent, 5u));
    EXPECT_EQ(recent[0].character_id, static_cast<uint8_t>(6u));
    EXPECT_TRUE(store_v2.get_profile("LegacyV6", prof, recent, 5u));
    EXPECT_EQ(recent[0].character_id, static_cast<uint8_t>(9u));
    EXPECT_TRUE(store_v2.get_profile("LegacyC6", prof, recent, 5u));
    EXPECT_EQ(recent[0].character_id, static_cast<uint8_t>(14u));

    // Save a new match with Civic (7) and Custom6 (14) -> writes #schema=4 and reloads unchanged!
    MatchRecordInput nm{};
    nm.timestamp_unix_s = 1700003000u;
    nm.stage_id = 0u;
    nm.stocks = 3u;
    nm.ranked = 0u;
    nm.player_count = 2u;
    nm.winner_slot = 0u;
    nm.final_frame = 270u;
    nm.slots[0] = MatchRecordSlotInput{0u, 1u, "LegacyV6", static_cast<uint8_t>(edgecase::sim::CharacterId::Civic), 1u, 2u};
    nm.slots[1] = MatchRecordSlotInput{1u, 2u, "LegacyV7", static_cast<uint8_t>(edgecase::sim::CharacterId::Custom6), 2u, 0u};
    MatchRatedBroadcastData rated{};
    EXPECT_TRUE(store_v2.record_completed_match(nm, rated));

    {
        std::ifstream ifs(tmp_dir / "matches.tsv");
        std::string hdr1, hdr2;
        std::getline(ifs, hdr1);
        std::getline(ifs, hdr2);
        EXPECT_EQ(hdr1, std::string("#EDGECASE_MATCHES_V1"));
        EXPECT_EQ(hdr2, std::string("#schema=4"));
    }

    AccountStore reloaded{};
    EXPECT_TRUE(reloaded.init(tmp_dir.string()));
    EXPECT_TRUE(reloaded.get_profile("LegacyV6", prof, recent, 5u));
    EXPECT_EQ(recent.size(), static_cast<std::size_t>(2u));
    EXPECT_EQ(recent[0].character_id, static_cast<uint8_t>(7u));   // Civic stays 7
    EXPECT_EQ(recent[1].character_id, static_cast<uint8_t>(9u));   // migrated Custom1 stays 9
    EXPECT_TRUE(reloaded.get_profile("LegacyV7", prof, recent, 5u));
    EXPECT_EQ(recent[0].character_id, static_cast<uint8_t>(14u));  // Custom6 stays 14
    EXPECT_EQ(recent[1].character_id, static_cast<uint8_t>(6u));   // Esper stays 6
    const AccountRecord* reloaded_v6 = reloaded.find_by_username("LegacyV6");
    EXPECT_TRUE(reloaded_v6 != nullptr);
    if (reloaded_v6 != nullptr) {
        EXPECT_EQ(reloaded_v6->char_picks[7], 1u);
    }
    std::filesystem::remove_all(tmp_dir, ec);
}

EDGECASE_TEST(AccountStoreTripleMigration12And13And14To15SchemaV4) {
    EXPECT_EQ(kProtocolVersion, static_cast<uint8_t>(13u));
    const std::filesystem::path tmp_dir =
        std::filesystem::temp_directory_path() / "edgecase_test_account_store_pass90";
    std::error_code ec{};
    std::filesystem::remove_all(tmp_dir, ec);
    std::filesystem::create_directories(tmp_dir, ec);

    const std::string hex16(32u, 'e');
    const std::string hex32(64u, 'f');
    const std::string hex32_zero(64u, '0');
    {
        std::ofstream ofs(tmp_dir / "accounts.tsv", std::ios::binary | std::ios::trunc);
        ofs << "#EDGECASE_ACCOUNTS_V1\n";
        // Row 1: pre-v0.7.0 12-col pick history (0..5 built-ins, 6..11 Custom1..6)
        ofs << "1\tTriV6\t" << hex16 << "\t" << hex32 << "\t" << hex32_zero
            << "\t1100\t1\t0\t0\t1\t1\t2\t3\t4\t5\t6\t7\t8\t9\t10\t11\t12\n";
        // Row 2: v0.7.x 13-col pick history (0..6 built-ins incl. Esper=6, 7..12 Custom1..6)
        ofs << "2\tTriV7\t" << hex16 << "\t" << hex32 << "\t" << hex32_zero
            << "\t1200\t2\t1\t0\t3\t10\t11\t12\t13\t14\t15\t16\t17\t18\t19\t20\t21\t22\n";
        // Row 3: v0.8.0 14-col pick history (0..7 built-ins incl. Civic=7, 8..13 Custom1..6)
        ofs << "3\tTriV8\t" << hex16 << "\t" << hex32 << "\t" << hex32_zero
            << "\t1300\t3\t0\t0\t3\t21\t22\t23\t24\t25\t26\t27\t28\t29\t30\t31\t32\t33\t34\n";
    }
    // Check accounts.tsv triple migration on init
    AccountStore store{};
    EXPECT_TRUE(store.init(tmp_dir.string()));
    const AccountRecord* v6 = store.find_by_username("TriV6");
    const AccountRecord* v7 = store.find_by_username("TriV7");
    const AccountRecord* v8 = store.find_by_username("TriV8");
    EXPECT_TRUE(v6 != nullptr && v7 != nullptr && v8 != nullptr);
    if (v6 != nullptr) {
        EXPECT_EQ(v6->char_picks[5], 6u);
        EXPECT_EQ(v6->char_picks[6], 0u);   // Esper
        EXPECT_EQ(v6->char_picks[7], 0u);   // Civic
        EXPECT_EQ(v6->char_picks[8], 0u);   // Fluxo
        EXPECT_EQ(v6->char_picks[9], 7u);   // Custom1
        EXPECT_EQ(v6->char_picks[14], 12u); // Custom6
    }
    if (v7 != nullptr) {
        EXPECT_EQ(v7->char_picks[6], 16u);  // Esper
        EXPECT_EQ(v7->char_picks[7], 0u);   // Civic
        EXPECT_EQ(v7->char_picks[8], 0u);   // Fluxo
        EXPECT_EQ(v7->char_picks[9], 17u);  // Custom1
        EXPECT_EQ(v7->char_picks[14], 22u); // Custom6
    }
    if (v8 != nullptr) {
        EXPECT_EQ(v8->char_picks[6], 27u);  // Esper
        EXPECT_EQ(v8->char_picks[7], 28u);  // Civic
        EXPECT_EQ(v8->char_picks[8], 0u);   // Fluxo
        EXPECT_EQ(v8->char_picks[9], 29u);  // Custom1
        EXPECT_EQ(v8->char_picks[14], 34u); // Custom6
    }

    StoreProfileSummary prof{};
    std::vector<StoreRecentMatch> recent{};

    // Schema 1 (no #schema tag): cid 11 (Custom6) -> 14 (+3), cid 6 (Custom1) -> 9 (+3), cid 5 stays 5
    {
        std::ofstream ofs(tmp_dir / "matches.tsv", std::ios::binary | std::ios::trunc);
        ofs << "#EDGECASE_MATCHES_V1\n";
        ofs << "1\t1700004000\t0\t3\t0\t3\t0\t200"
            << "\t1\tTriV6\t11\t1\t1100\t0\t2"
            << "\t2\tTriV7\t6\t2\t1200\t0\t0"
            << "\t3\tTriV8\t5\t3\t1300\t0\t0\n";
    }
    AccountStore s1{};
    EXPECT_TRUE(s1.init(tmp_dir.string()));
    EXPECT_TRUE(s1.get_profile("TriV6", prof, recent, 5u));
    EXPECT_EQ(recent[0].character_id, static_cast<uint8_t>(14u));
    EXPECT_TRUE(s1.get_profile("TriV7", prof, recent, 5u));
    EXPECT_EQ(recent[0].character_id, static_cast<uint8_t>(9u));
    EXPECT_TRUE(s1.get_profile("TriV8", prof, recent, 5u));
    EXPECT_EQ(recent[0].character_id, static_cast<uint8_t>(5u));

    // Schema 2 (first_line tag #schema=2): cid 6 stays 6, cid 7 -> 9 (+2), cid 12 -> 14 (+2)
    {
        std::ofstream ofs(tmp_dir / "matches.tsv", std::ios::binary | std::ios::trunc);
        ofs << "#schema=2\n";
        ofs << "2\t1700004100\t0\t3\t0\t3\t0\t210"
            << "\t1\tTriV6\t6\t1\t1100\t0\t2"
            << "\t2\tTriV7\t7\t2\t1200\t0\t0"
            << "\t3\tTriV8\t12\t3\t1300\t0\t0\n";
    }
    AccountStore s2{};
    EXPECT_TRUE(s2.init(tmp_dir.string()));
    EXPECT_TRUE(s2.get_profile("TriV6", prof, recent, 5u));
    EXPECT_EQ(recent[0].character_id, static_cast<uint8_t>(6u));
    EXPECT_TRUE(s2.get_profile("TriV7", prof, recent, 5u));
    EXPECT_EQ(recent[0].character_id, static_cast<uint8_t>(9u));
    EXPECT_TRUE(s2.get_profile("TriV8", prof, recent, 5u));
    EXPECT_EQ(recent[0].character_id, static_cast<uint8_t>(14u));

    // Schema 3 (both header line + #schema=3 comment line): cid 7 stays 7, cid 8 -> 9 (+1), cid 13 -> 14 (+1)
    {
        std::ofstream ofs(tmp_dir / "matches.tsv", std::ios::binary | std::ios::trunc);
        ofs << "#EDGECASE_MATCHES_V1\n#schema=3\n";
        ofs << "3\t1700004200\t0\t3\t0\t3\t0\t220"
            << "\t1\tTriV6\t7\t1\t1100\t0\t2"
            << "\t2\tTriV7\t8\t2\t1200\t0\t0"
            << "\t3\tTriV8\t13\t3\t1300\t0\t0\n";
    }
    AccountStore s3{};
    EXPECT_TRUE(s3.init(tmp_dir.string()));
    EXPECT_TRUE(s3.get_profile("TriV6", prof, recent, 5u));
    EXPECT_EQ(recent[0].character_id, static_cast<uint8_t>(7u));
    EXPECT_TRUE(s3.get_profile("TriV7", prof, recent, 5u));
    EXPECT_EQ(recent[0].character_id, static_cast<uint8_t>(9u));
    EXPECT_TRUE(s3.get_profile("TriV8", prof, recent, 5u));
    EXPECT_EQ(recent[0].character_id, static_cast<uint8_t>(14u));

    // Schema 4 via first_line path: Fluxo (8) & Custom6 (14) stay unchanged!
    {
        std::ofstream ofs(tmp_dir / "matches.tsv", std::ios::binary | std::ios::trunc);
        ofs << "#schema=4\n";
        ofs << "4\t1700004300\t0\t3\t0\t2\t0\t230"
            << "\t1\tTriV6\t8\t1\t1100\t0\t2"
            << "\t3\tTriV8\t14\t2\t1300\t0\t0\n";
    }
    AccountStore s4{};
    EXPECT_TRUE(s4.init(tmp_dir.string()));
    EXPECT_TRUE(s4.get_profile("TriV6", prof, recent, 5u));
    EXPECT_EQ(recent[0].character_id, static_cast<uint8_t>(8u));
    EXPECT_TRUE(s4.get_profile("TriV8", prof, recent, 5u));
    EXPECT_EQ(recent[0].character_id, static_cast<uint8_t>(14u));

    // Re-saving writes #schema=4 and reloads idempotently
    MatchRecordInput nm{};
    nm.timestamp_unix_s = 1700004400u;
    nm.stage_id = 0u;
    nm.stocks = 3u;
    nm.ranked = 0u;
    nm.player_count = 2u;
    nm.winner_slot = 0u;
    nm.final_frame = 240u;
    nm.slots[0] = MatchRecordSlotInput{0u, 1u, "TriV6", static_cast<uint8_t>(edgecase::sim::CharacterId::Fluxo), 1u, 2u};
    nm.slots[1] = MatchRecordSlotInput{1u, 3u, "TriV8", static_cast<uint8_t>(edgecase::sim::CharacterId::Custom6), 2u, 0u};
    MatchRatedBroadcastData rated{};
    EXPECT_TRUE(s4.record_completed_match(nm, rated));
    {
        std::ifstream ifs(tmp_dir / "matches.tsv");
        std::string hdr1, hdr2;
        std::getline(ifs, hdr1);
        std::getline(ifs, hdr2);
        EXPECT_EQ(hdr1, std::string("#EDGECASE_MATCHES_V1"));
        EXPECT_EQ(hdr2, std::string("#schema=4"));
    }
    AccountStore reloaded{};
    EXPECT_TRUE(reloaded.init(tmp_dir.string()));
    EXPECT_TRUE(reloaded.get_profile("TriV6", prof, recent, 5u));
    EXPECT_EQ(recent.size(), static_cast<std::size_t>(2u));
    EXPECT_EQ(recent[0].character_id, static_cast<uint8_t>(8u));
    EXPECT_EQ(recent[1].character_id, static_cast<uint8_t>(8u));
    EXPECT_TRUE(reloaded.get_profile("TriV8", prof, recent, 5u));
    EXPECT_EQ(recent[0].character_id, static_cast<uint8_t>(14u));
    EXPECT_EQ(recent[1].character_id, static_cast<uint8_t>(14u));
    const AccountRecord* reloaded_v6 = reloaded.find_by_username("TriV6");
    EXPECT_TRUE(reloaded_v6 != nullptr);
    if (reloaded_v6 != nullptr) {
        EXPECT_EQ(reloaded_v6->char_picks[static_cast<std::size_t>(edgecase::sim::CharacterId::Fluxo)], 1u);
    }
    std::filesystem::remove_all(tmp_dir, ec);
}

int main() {
    return edgecase::test::run_all();
}

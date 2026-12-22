#include "net/protocol.hpp"
#include "net/rollback.hpp"
#include "net/transport.hpp"
#include "net/udp_socket.hpp"
#include "sim/sim.hpp"
#include "tests/test_harness.hpp"

#include <array>
#include <cstdint>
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
        rs.room_name = "Friday Night Smash";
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

int main() {
    return edgecase::test::run_all();
}

#include "net/rollback.hpp"
#include "net/transport.hpp"
#include "sim/sim.hpp"
#include "tests/test_harness.hpp"

#include <array>
#include <cstdint>
#include <type_traits>
#include <vector>

using namespace edgecase;
using namespace edgecase::net;

EDGECASE_TEST(test_input_packet_layout_and_loopback_delivery) {
    static_assert(sizeof(InputPacket) == 56);
    static_assert(std::is_trivially_copyable_v<InputPacket>);
    static_assert(std::is_standard_layout_v<InputPacket>);
    static_assert(std::has_unique_object_representations_v<InputPacket>);

    // 40 ms one-way latency (80 ms RTT), 0 jitter -> delay_ticks = round(40 * 60 / 1000) = 2 ticks
    NetworkSimConfig cfg{};
    cfg.one_way_latency_ms = 40;
    cfg.jitter_ms = 0;
    cfg.packet_drop_percent = 0;

    LoopbackNetwork net(2, cfg);
    LoopbackPeerTransport t0(net, 0);
    LoopbackPeerTransport t1(net, 1);

    InputPacket pkt{};
    pkt.sender_player = 0;
    pkt.latest_frame = 7;
    pkt.count = 1;
    pkt.inputs[0] = sim::PlayerInput{sim::InputButton::Attack, 127, 0};
    t0.send_to_peer(1, pkt);

    InputPacket recv{};
    EXPECT_TRUE(!t1.poll_packet(recv));  // tick 0: in-flight
    net.advance_network_tick();          // tick 1
    EXPECT_TRUE(!t1.poll_packet(recv));  // still in-flight
    net.advance_network_tick();          // tick 2
    EXPECT_TRUE(t1.poll_packet(recv));
    EXPECT_EQ(recv.latest_frame, 7u);
    EXPECT_EQ(recv.inputs[0].stick_x, static_cast<int8_t>(127));
    EXPECT_TRUE(!t1.poll_packet(recv));

    // Deterministic jitter: two identical-seed LoopbackNetworks deliver on identical ticks
    NetworkSimConfig jcfg{};
    jcfg.seed = 0xCAFEBABEu;
    jcfg.one_way_latency_ms = 40;
    jcfg.jitter_ms = 15;
    LoopbackNetwork na(2, jcfg);
    LoopbackNetwork nb(2, jcfg);
    for (uint32_t f = 0; f < 30; ++f) {
        InputPacket p{};
        p.latest_frame = f;
        p.count = 1;
        na.send(0, 1, p);
        nb.send(0, 1, p);
        na.advance_network_tick();
        nb.advance_network_tick();
        InputPacket ra{};
        InputPacket rb{};
        bool ga = na.poll(1, ra);
        bool gb = nb.poll(1, rb);
        EXPECT_EQ(ga, gb);
        while (ga && gb) {
            EXPECT_EQ(ra.latest_frame, rb.latest_frame);
            ga = na.poll(1, ra);
            gb = nb.poll(1, rb);
            EXPECT_EQ(ga, gb);
        }
    }

    // Forced spike burst delays rotating peer's packet by >= forced_spike_extra_frames
    NetworkSimConfig scfg{};
    scfg.one_way_latency_ms = 40;
    scfg.jitter_ms = 0;
    scfg.forced_spike_period_ticks = 20;
    scfg.forced_spike_extra_frames = 6;
    LoopbackNetwork snet(2, scfg);
    InputPacket sp{};
    sp.latest_frame = 42;
    sp.count = 1;
    // Tick 0 is inside peer 0's spike window [0..5]
    snet.send(0, 1, sp);
    uint32_t arrival_tick = 0;
    for (uint32_t tick = 1; tick <= 15; ++tick) {
        snet.advance_network_tick();
        InputPacket got{};
        if (snet.poll(1, got)) {
            arrival_tick = tick;
            break;
        }
    }
    EXPECT_TRUE(arrival_tick >= 8u);  // 6-frame spike + 2-frame base latency

    // Outbound drop toggle drops cleanly until cleared
    snet.set_drop_outbound(0, true);
    snet.send(0, 1, sp);
    EXPECT_TRUE(snet.dropped_packets() >= 1u);
    snet.set_drop_outbound(0, false);
}

static sim::GameState make_net_match(uint8_t players, uint8_t stocks = 0) {
    const std::array<sim::CharacterId, sim::kMaxPlayers> roster = {
        sim::CharacterId::Base, sim::CharacterId::Base, sim::CharacterId::Base,
        sim::CharacterId::Base, sim::CharacterId::Base, sim::CharacterId::Base,
    };
    return sim::init_game_state(0xBEEF1234u, players, roster, stocks);
}

EDGECASE_TEST(test_rollback_ring_buffer_and_input_delay_startup) {
    // 2-player zero-latency sessions with input_delay = 2 run 120 frames (wrapping 16-frame
    // snapshots and 64-frame input history cleanly).
    const sim::GameState init = make_net_match(2);
    NetworkSimConfig zero_net{};
    zero_net.one_way_latency_ms = 0;
    zero_net.jitter_ms = 0;
    LoopbackNetwork net(2, zero_net);
    LoopbackPeerTransport t0(net, 0);
    LoopbackPeerTransport t1(net, 1);

    RollbackConfig c0{2, 0, kDefaultInputDelay, kMaxRollbackFrames};
    RollbackConfig c1{2, 1, kDefaultInputDelay, kMaxRollbackFrames};
    RollbackSession s0(init, c0, &t0);
    RollbackSession s1(init, c1, &t1);

    sim::GameState ref = init;
    std::vector<sim::FrameInputs> ref_inputs(130);

    for (uint32_t f = 0; f < 120u; ++f) {
        sim::PlayerInput i0{static_cast<uint16_t>((f % 7u == 0u) ? sim::InputButton::Attack : 0u),
                            static_cast<int8_t>((f % 20u < 10u) ? 127 : -127), 0};
        sim::PlayerInput i1{static_cast<uint16_t>((f % 9u == 0u) ? sim::InputButton::Jump : 0u),
                            static_cast<int8_t>((f % 16u < 8u) ? -127 : 127), 0};
        ref_inputs[f + kDefaultInputDelay].players[0] = i0;
        ref_inputs[f + kDefaultInputDelay].players[1] = i1;

        EXPECT_EQ(s0.advance_frame(i0), StepStatus::Advanced);
        EXPECT_EQ(s1.advance_frame(i1), StepStatus::Advanced);
        s0.poll_and_resimulate();
        s1.poll_and_resimulate();

        sim::step_frame(ref, ref_inputs[f]);
        EXPECT_EQ(sim::checksum(s0.state()), sim::checksum(ref));
        EXPECT_EQ(sim::checksum(s1.state()), sim::checksum(ref));
    }
    EXPECT_EQ(s0.local_frame(), 120u);
    EXPECT_EQ(s0.last_synced_state_frame(), 120u);
    EXPECT_TRUE(!s0.desync_detected());
    EXPECT_TRUE(!s1.desync_detected());

    // Review Focus #5: input_delay == 0 boundary runs 30 frames cleanly without kNoFrame wrap bugs.
    LoopbackNetwork net0(2, zero_net);
    LoopbackPeerTransport d0(net0, 0);
    LoopbackPeerTransport d1(net0, 1);
    RollbackSession z0(init, RollbackConfig{2, 0, 0, kMaxRollbackFrames}, &d0);
    RollbackSession z1(init, RollbackConfig{2, 1, 0, kMaxRollbackFrames}, &d1);
    sim::GameState ref0 = init;
    for (uint32_t f = 0; f < 30u; ++f) {
        sim::PlayerInput i0{sim::InputButton::None, 127, 0};
        sim::PlayerInput i1{sim::InputButton::None, -127, 0};
        EXPECT_EQ(z0.advance_frame(i0), StepStatus::Advanced);
        EXPECT_EQ(z1.advance_frame(i1), StepStatus::Advanced);
        z0.poll_and_resimulate();
        z1.poll_and_resimulate();
        sim::FrameInputs fi{};
        fi.players[0] = i0;
        fi.players[1] = i1;
        sim::step_frame(ref0, fi);
        EXPECT_EQ(sim::checksum(z0.state()), sim::checksum(ref0));
        EXPECT_EQ(sim::checksum(z1.state()), sim::checksum(ref0));
    }
}

EDGECASE_TEST(test_rollback_misprediction_matches_ground_truth) {
    const sim::GameState init = make_net_match(2);
    NetworkSimConfig zero_net{};
    zero_net.one_way_latency_ms = 0;
    zero_net.jitter_ms = 0;
    LoopbackNetwork net(2, zero_net);
    LoopbackPeerTransport t0(net, 0);
    LoopbackPeerTransport t1(net, 1);

    RollbackSession s0(init, RollbackConfig{2, 0, 2, 8}, &t0);
    RollbackSession s1(init, RollbackConfig{2, 1, 2, 8}, &t1);
    sim::GameState ref = init;
    std::vector<sim::FrameInputs> ref_in(40);

    // Warm up 5 frames cleanly
    for (uint32_t f = 0; f < 5u; ++f) {
        sim::PlayerInput i0{0, 127, 0};
        sim::PlayerInput i1{0, 0, 0};
        ref_in[f + 2].players[0] = i0;
        ref_in[f + 2].players[1] = i1;
        EXPECT_EQ(s0.advance_frame(i0), StepStatus::Advanced);
        EXPECT_EQ(s1.advance_frame(i1), StepStatus::Advanced);
        s0.poll_and_resimulate();
        s1.poll_and_resimulate();
        sim::step_frame(ref, ref_in[f]);
    }

    // Hold P1's outbound packets for 7 frames (with input_delay=2, creates 5 frames of misprediction!)
    net.set_hold_outbound(1, true);
    for (uint32_t f = 5u; f < 12u; ++f) {
        sim::PlayerInput i0{sim::InputButton::Attack, 127, 0};
        // P1 starts pressing Attack+Left on f=5 (sim frame 7), which P0 mispredicts as neutral!
        sim::PlayerInput i1{sim::InputButton::Attack, -127, 0};
        ref_in[f + 2].players[0] = i0;
        ref_in[f + 2].players[1] = i1;
        EXPECT_EQ(s0.advance_frame(i0), StepStatus::Advanced);
        EXPECT_EQ(s1.advance_frame(i1), StepStatus::Advanced);
        sim::step_frame(ref, ref_in[f]);
    }
    EXPECT_TRUE(sim::checksum(s0.state()) != sim::checksum(ref));  // Mispredicted!

    // Release P1's packets -> P0 rolls back 5 frames (sim frames 7..11) and matches ground truth!
    net.set_hold_outbound(1, false);
    s0.poll_and_resimulate();
    s1.poll_and_resimulate();
    EXPECT_TRUE(s0.stats().rollback_count >= 1u);
    EXPECT_EQ(s0.stats().max_rollback_depth, 5u);
    EXPECT_EQ(sim::checksum(s0.state()), sim::checksum(ref));
    EXPECT_EQ(sim::checksum(s1.state()), sim::checksum(ref));

    // Review Focus #1: 4-player multi-peer staggered misprediction + re-prediction of still-unconfirmed peer
    const sim::GameState init4 = make_net_match(4);
    LoopbackNetwork net4(4, zero_net);
    LoopbackPeerTransport p0t(net4, 0), p1t(net4, 1), p2t(net4, 2), p3t(net4, 3);
    RollbackSession p0(init4, RollbackConfig{4, 0, 2, 8}, &p0t);
    RollbackSession p1(init4, RollbackConfig{4, 1, 2, 8}, &p1t);
    RollbackSession p2(init4, RollbackConfig{4, 2, 2, 8}, &p2t);
    RollbackSession p3(init4, RollbackConfig{4, 3, 2, 8}, &p3t);
    sim::GameState ref4 = init4;
    std::vector<sim::FrameInputs> ref4_in(30);

    net4.set_hold_outbound(1, true);
    net4.set_hold_outbound(2, true);
    net4.set_hold_outbound(3, true);
    for (uint32_t f = 0; f < 6u; ++f) {
        sim::PlayerInput i0{0, 127, 0};
        sim::PlayerInput i1{(f >= 1u) ? sim::InputButton::Jump : sim::InputButton::None, -127, 0};
        sim::PlayerInput i2{(f >= 3u) ? sim::InputButton::Attack : sim::InputButton::None, 127, 0};
        sim::PlayerInput i3{(f >= 2u) ? sim::InputButton::Special : sim::InputButton::None, -127, 0};
        ref4_in[f + 2].players[0] = i0;
        ref4_in[f + 2].players[1] = i1;
        ref4_in[f + 2].players[2] = i2;
        ref4_in[f + 2].players[3] = i3;
        EXPECT_EQ(p0.advance_frame(i0), StepStatus::Advanced);
        EXPECT_EQ(p1.advance_frame(i1), StepStatus::Advanced);
        EXPECT_EQ(p2.advance_frame(i2), StepStatus::Advanced);
        EXPECT_EQ(p3.advance_frame(i3), StepStatus::Advanced);
        sim::step_frame(ref4, ref4_in[f]);
    }
    // Release P2 and P1 simultaneously while P3 stays held -> P0 rolls back to earliest (P1's frame 3)
    // and MUST keep P3 marked simulated_with_prediction = true!
    net4.set_hold_outbound(2, false);
    net4.set_hold_outbound(1, false);
    p0.poll_and_resimulate();
    // Now release P3 -> P0 must STILL detect P3's misprediction at frame 4 and roll back again!
    net4.set_hold_outbound(3, false);
    p0.poll_and_resimulate();
    p1.poll_and_resimulate();
    p2.poll_and_resimulate();
    p3.poll_and_resimulate();
    EXPECT_EQ(sim::checksum(p0.state()), sim::checksum(ref4));
    EXPECT_EQ(sim::checksum(p1.state()), sim::checksum(ref4));
    EXPECT_EQ(sim::checksum(p2.state()), sim::checksum(ref4));
    EXPECT_EQ(sim::checksum(p3.state()), sim::checksum(ref4));
}

EDGECASE_TEST(test_rollback_cap_stall_and_stale_packet_guard) {
    const sim::GameState init = make_net_match(2);
    NetworkSimConfig zero_net{};
    zero_net.one_way_latency_ms = 0;
    zero_net.jitter_ms = 0;
    LoopbackNetwork net(2, zero_net);
    LoopbackPeerTransport t0(net, 0);
    LoopbackPeerTransport t1(net, 1);

    RollbackSession s0(init, RollbackConfig{2, 0, 2, 8}, &t0);
    RollbackSession s1(init, RollbackConfig{2, 1, 2, 8}, &t1);
    sim::GameState ref = init;
    std::vector<sim::FrameInputs> ref_in(60);

    // Advance 4 clean frames first so frames 0..3 are confirmed
    for (uint32_t f = 0; f < 4u; ++f) {
        sim::PlayerInput i0{0, 64, 0};
        sim::PlayerInput i1{0, -64, 0};
        ref_in[f + 2].players[0] = i0;
        ref_in[f + 2].players[1] = i1;
        EXPECT_EQ(s0.advance_frame(i0), StepStatus::Advanced);
        EXPECT_EQ(s1.advance_frame(i1), StepStatus::Advanced);
        s0.poll_and_resimulate();
        s1.poll_and_resimulate();
        sim::step_frame(ref, ref_in[f]);
    }

    // Hold P1's packets for 20 ticks -> P0 must stall at max_rollback = 8!
    net.set_hold_outbound(1, true);
    uint32_t p0_stalls = 0;
    for (uint32_t step = 0; step < 20u; ++step) {
        const uint32_t lf = s0.local_frame();
        sim::PlayerInput i0{sim::InputButton::Jump, 127, 0};
        const StepStatus st = s0.advance_frame(i0);
        if (st == StepStatus::Advanced) {
            ref_in[lf + 2].players[0] = i0;
        } else {
            ++p0_stalls;
        }
    }
    EXPECT_TRUE(p0_stalls > 0u);
    EXPECT_TRUE(s0.stats().stall_frames >= p0_stalls);

    // Review Focus #4: inject stale duplicate (frame 1 <= last_synced) and far-future (local + 40)
    // packets -> must be ignored without corrupting live slots or causing spurious rollbacks.
    InputPacket stale{};
    stale.sender_player = 1;
    stale.latest_frame = 1;
    stale.count = 1;
    stale.inputs[0] = sim::PlayerInput{sim::InputButton::Taunt, 127, 127};
    net.send(1, 0, stale);  // goes into held queue? Use direct unheld injection via a second packet after release?
    // Even cleaner: release P1, let P1 catch up to s0.local_frame(), and also inject stale & far-future directly!
    net.set_hold_outbound(1, false);
    InputPacket far_future{};
    far_future.sender_player = 1;
    far_future.latest_frame = s0.local_frame() + 40u;
    far_future.count = 1;
    far_future.inputs[0] = sim::PlayerInput{sim::InputButton::Taunt, 127, 127};
    net.send(1, 0, stale);
    net.send(1, 0, far_future);

    while (s1.local_frame() < s0.local_frame()) {
        const uint32_t lf = s1.local_frame();
        sim::PlayerInput i1{sim::InputButton::Attack, -127, 0};
        const StepStatus st = s1.advance_frame(i1);
        if (st == StepStatus::Advanced) {
            ref_in[lf + 2].players[1] = i1;
        }
        s0.poll_and_resimulate();
        s1.poll_and_resimulate();
    }
    s0.send_keepalive();
    s1.send_keepalive();
    s0.poll_and_resimulate();
    s1.poll_and_resimulate();

    while (ref.frame < s0.local_frame()) {
        sim::step_frame(ref, ref_in[ref.frame]);
    }
    EXPECT_TRUE(s0.stats().max_rollback_depth <= kMaxRollbackFrames);
    EXPECT_EQ(sim::checksum(s0.state()), sim::checksum(ref));
    EXPECT_EQ(sim::checksum(s1.state()), sim::checksum(ref));
}

int main() {
    return edgecase::test::run_all();
}

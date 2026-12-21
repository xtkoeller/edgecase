#include "net/rollback.hpp"
#include "net/transport.hpp"
#include "sim/sim.hpp"
#include "tests/test_harness.hpp"

#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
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

    // Release P1 and let both peers catch up and advance past frame 66 (> kInputHistorySize = 64)
    // so we can genuinely exercise ring-buffer slot aliasing (Review Focus #4).
    net.set_hold_outbound(1, false);
    while (s1.local_frame() < s0.local_frame()) {
        const uint32_t lf = s1.local_frame();
        sim::PlayerInput i1{sim::InputButton::Attack, -127, 0};
        if (s1.advance_frame(i1) == StepStatus::Advanced) {
            ref_in[lf + 2].players[1] = i1;
        }
        s0.poll_and_resimulate();
        s1.poll_and_resimulate();
    }
    ref_in.resize(120);
    while (s0.local_frame() < 66u) {
        const uint32_t lf = s0.local_frame();
        sim::PlayerInput i0{0, 64, 0};
        sim::PlayerInput i1{0, -64, 0};
        ref_in[lf + 2].players[0] = i0;
        ref_in[lf + 2].players[1] = i1;
        EXPECT_EQ(s0.advance_frame(i0), StepStatus::Advanced);
        EXPECT_EQ(s1.advance_frame(i1), StepStatus::Advanced);
        s0.poll_and_resimulate();
        s1.poll_and_resimulate();
    }

    // Hold P1 for 4 frames so live unconfirmed slots 66..69 exist (66 % 64 == 2!).
    net.set_hold_outbound(1, true);
    for (int k = 0; k < 4; ++k) {
        const uint32_t lf = s0.local_frame();
        sim::PlayerInput i0{sim::InputButton::Jump, 127, 0};
        sim::PlayerInput i1{sim::InputButton::Attack, -127, 0};
        ref_in[lf + 2].players[0] = i0;
        ref_in[lf + 2].players[1] = i1;
        EXPECT_EQ(s0.advance_frame(i0), StepStatus::Advanced);
        EXPECT_EQ(s1.advance_frame(i1), StepStatus::Advanced);
    }

    // Review Focus #4: inject BOTH a stale frame (f=2, aliasing live slot 66 % 64) AND a
    // far-future frame (f=130 = 66 + 64, also aliasing live slot 66 % 64) directly to P0.
    net.set_hold_outbound(1, false);
    InputPacket stale_alias{};
    stale_alias.sender_player = 1;
    stale_alias.latest_frame = 2u;  // 2 % 64 == 66 % 64 (live slot!)
    stale_alias.count = 1;
    stale_alias.inputs[0] = sim::PlayerInput{sim::InputButton::Taunt, 127, 127};
    net.send(1, 0, stale_alias);

    InputPacket future_alias{};
    future_alias.sender_player = 1;
    future_alias.latest_frame = 66u + static_cast<uint32_t>(kInputHistorySize);  // 130 % 64 == 2!
    future_alias.count = 1;
    future_alias.inputs[0] = sim::PlayerInput{sim::InputButton::Taunt, -127, -127};
    net.send(1, 0, future_alias);

    s0.poll_and_resimulate();
    s1.poll_and_resimulate();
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

static sim::PlayerInput synth_combat_input(uint32_t frame, uint8_t player) noexcept {
    sim::PlayerInput in{};
    const uint32_t phase = frame + static_cast<uint32_t>(player) * 19u;
    in.stick_x = ((phase / 17u) % 2u == 0u) ? static_cast<int8_t>(127) : static_cast<int8_t>(-127);
    if ((phase % 29u) < 4u) {
        in.stick_y = 127;
    } else if ((phase % 37u) < 3u) {
        in.stick_y = -127;
    }
    if ((phase % 11u) == 0u) {
        in.buttons = static_cast<uint16_t>(in.buttons | sim::InputButton::Attack);
    }
    if ((phase % 23u) == 0u) {
        in.buttons = static_cast<uint16_t>(in.buttons | sim::InputButton::Special);
    }
    if ((phase % 19u) == 0u) {
        in.buttons = static_cast<uint16_t>(in.buttons | sim::InputButton::Jump);
    }
    if ((phase % 31u) < 3u) {
        in.buttons = static_cast<uint16_t>(in.buttons | sim::InputButton::Shield);
    }
    if ((phase % 43u) == 0u) {
        in.buttons = static_cast<uint16_t>(in.buttons | sim::InputButton::Grab);
    }
    return in;
}

EDGECASE_TEST(test_packet_drop_reordering_and_burst_recovery) {
    constexpr uint8_t kPlayers = 4;
    constexpr uint32_t kTargetFrames = 500;
    const sim::GameState init = make_net_match(kPlayers, 0);

    NetworkSimConfig cfg{};
    cfg.seed = 0x7777AAAAu;
    cfg.one_way_latency_ms = 40;
    cfg.jitter_ms = 15;
    cfg.packet_drop_percent = 15;

    LoopbackNetwork net(kPlayers, cfg);
    std::array<LoopbackPeerTransport, kPlayers> transports = {
        LoopbackPeerTransport(net, 0), LoopbackPeerTransport(net, 1),
        LoopbackPeerTransport(net, 2), LoopbackPeerTransport(net, 3),
    };
    std::array<RollbackSession, kPlayers> sessions = {
        RollbackSession(init, RollbackConfig{kPlayers, 0, kDefaultInputDelay, kMaxRollbackFrames}, &transports[0]),
        RollbackSession(init, RollbackConfig{kPlayers, 1, kDefaultInputDelay, kMaxRollbackFrames}, &transports[1]),
        RollbackSession(init, RollbackConfig{kPlayers, 2, kDefaultInputDelay, kMaxRollbackFrames}, &transports[2]),
        RollbackSession(init, RollbackConfig{kPlayers, 3, kDefaultInputDelay, kMaxRollbackFrames}, &transports[3]),
    };

    // Golden ground-truth reference + scheduled input table.
    sim::GameState ref = init;
    std::vector<sim::FrameInputs> scheduled(kTargetFrames + 16u);
    std::vector<uint64_t> golden_hash(kTargetFrames + 1u, 0u);
    golden_hash[0] = sim::checksum(ref);
    uint32_t ref_computed_to = 0u;

    std::array<uint32_t, kPlayers> verified_up_to{};
    uint64_t mismatches = 0u;

    auto verify_synced = [&]() {
        uint32_t max_needed = 0u;
        for (uint8_t p = 0; p < kPlayers; ++p) {
            const uint32_t sf = sessions[p].last_synced_state_frame();
            if (sf > max_needed) {
                max_needed = sf;
            }
        }
        if (max_needed > kTargetFrames) {
            max_needed = kTargetFrames;
        }
        while (ref_computed_to < max_needed) {
            sim::step_frame(ref, scheduled[ref_computed_to]);
            ++ref_computed_to;
            golden_hash[ref_computed_to] = sim::checksum(ref);
        }
        for (uint8_t p = 0; p < kPlayers; ++p) {
            uint32_t sf = sessions[p].last_synced_state_frame();
            if (sf > kTargetFrames) {
                sf = kTargetFrames;
            }
            while (verified_up_to[p] < sf) {
                ++verified_up_to[p];
                uint64_t h = 0u;
                const bool ok = sessions[p].confirmed_checksum(verified_up_to[p], h);
                if (!ok || h != golden_hash[verified_up_to[p]]) {
                    ++mismatches;
                }
            }
        }
    };

    for (uint32_t tick = 0; tick < 3000u; ++tick) {
        // Review Focus #2: 12-tick total outbound drop burst on P1 (> kRedundantInputCount = 8!)
        net.set_drop_outbound(1, tick >= 200u && tick < 212u);

        bool all_reached = true;
        for (uint8_t p = 0; p < kPlayers; ++p) {
            if (sessions[p].local_frame() < kTargetFrames) {
                all_reached = false;
                const uint32_t lf = sessions[p].local_frame();
                const sim::PlayerInput pi = synth_combat_input(lf, p);
                if (sessions[p].advance_frame(pi) == StepStatus::Advanced) {
                    scheduled[lf + kDefaultInputDelay].players[p] = pi;
                }
            } else {
                sessions[p].poll_and_resimulate();
                sessions[p].send_keepalive();
            }
        }
        net.advance_network_tick();
        verify_synced();

        bool all_synced = all_reached;
        for (uint8_t p = 0; p < kPlayers; ++p) {
            if (sessions[p].last_synced_state_frame() < kTargetFrames) {
                all_synced = false;
            }
        }
        if (all_synced) {
            break;
        }
    }

    EXPECT_TRUE(net.dropped_packets() > 50u);
    EXPECT_EQ(mismatches, 0u);
    for (uint8_t p = 0; p < kPlayers; ++p) {
        EXPECT_EQ(sessions[p].local_frame(), kTargetFrames);
        EXPECT_EQ(sessions[p].last_synced_state_frame(), kTargetFrames);
        EXPECT_EQ(verified_up_to[p], kTargetFrames);
        EXPECT_EQ(sim::checksum(sessions[p].state()), golden_hash[kTargetFrames]);
        EXPECT_TRUE(!sessions[p].desync_detected());
    }
}

namespace {

class CorruptingTransport final : public ITransport {
public:
    CorruptingTransport(ITransport& inner, uint32_t corrupt_sync_frame) noexcept
        : inner_(inner), corrupt_sync_frame_(corrupt_sync_frame) {}

    void send_to_peer(uint8_t dest_player, const InputPacket& packet) override {
        InputPacket copy = packet;
        if (copy.sync_frame == corrupt_sync_frame_) {
            copy.sync_checksum ^= 1ULL;
        }
        inner_.send_to_peer(dest_player, copy);
    }

    bool poll_packet(InputPacket& out_packet) override {
        return inner_.poll_packet(out_packet);
    }

private:
    ITransport& inner_;
    uint32_t corrupt_sync_frame_{kNoFrame};
};

}  // namespace

EDGECASE_TEST(test_live_desync_detection) {
    const sim::GameState init = make_net_match(2);
    NetworkSimConfig zero_net{};
    zero_net.one_way_latency_ms = 0;
    zero_net.jitter_ms = 0;

    // 1. In-order desync detection (P0 already confirmed frame 8 when P1's corrupted sync_frame=8 arrives)
    {
        LoopbackNetwork net(2, zero_net);
        LoopbackPeerTransport t0(net, 0);
        LoopbackPeerTransport raw_t1(net, 1);
        CorruptingTransport bad_t1(raw_t1, 8u);

        RollbackSession s0(init, RollbackConfig{2, 0, 2, 8}, &t0);
        RollbackSession s1(init, RollbackConfig{2, 1, 2, 8}, &bad_t1);

        for (uint32_t f = 0; f < 15u; ++f) {
            EXPECT_EQ(s0.advance_frame(sim::PlayerInput{0, 64, 0}), StepStatus::Advanced);
            EXPECT_EQ(s1.advance_frame(sim::PlayerInput{0, -64, 0}), StepStatus::Advanced);
            s0.poll_and_resimulate();
            s1.poll_and_resimulate();
        }
        EXPECT_TRUE(s0.desync_detected());
        EXPECT_TRUE(s0.stats().desync_count >= 1u);
        EXPECT_EQ(s0.stats().first_desync_frame, 8u);
    }

    // 2. Review Focus #3: Out-of-order desync detection (corrupted sync_frame=10 arrives at P0
    //    BEFORE P0 has confirmed frame 10; P0 caches it and flags desync once frame 10 confirms!)
    {
        LoopbackNetwork net(2, zero_net);
        LoopbackPeerTransport t0(net, 0);
        LoopbackPeerTransport raw_t1(net, 1);
        CorruptingTransport bad_t1(raw_t1, 10u);

        RollbackSession s0(init, RollbackConfig{2, 0, 2, 8}, &t0);
        RollbackSession s1(init, RollbackConfig{2, 1, 2, 8}, &bad_t1);

        // Advance both to frame 8 cleanly.
        for (uint32_t f = 0; f < 8u; ++f) {
            EXPECT_EQ(s0.advance_frame(sim::PlayerInput{0, 64, 0}), StepStatus::Advanced);
            EXPECT_EQ(s1.advance_frame(sim::PlayerInput{0, -64, 0}), StepStatus::Advanced);
            s0.poll_and_resimulate();
            s1.poll_and_resimulate();
        }
        // Hold P1's packets while P0 advances frames 8 & 9, so P1 receives P0's frames 10..11 first!
        // Then let P1 advance to frame 11 (confirming state frame 10 and emitting corrupted sync_frame=10)
        // while P0 is still at local_frame 9 (last_synced_state_frame == 9 < 10)!
        EXPECT_EQ(s0.advance_frame(sim::PlayerInput{0, 64, 0}), StepStatus::Advanced);
        // s0 is at local_frame 9 (sent input for frame 10); advance s1 twice (8 -> 9 -> 10)
        // so s1 confirms state frame 10 while s0 is still at local_frame 9!
        EXPECT_EQ(s1.advance_frame(sim::PlayerInput{0, -64, 0}), StepStatus::Advanced);
        EXPECT_EQ(s1.advance_frame(sim::PlayerInput{0, -64, 0}), StepStatus::Advanced);
        EXPECT_EQ(s1.last_synced_state_frame(), 10u);
        s1.send_keepalive();  // Emits corrupted sync_frame = 10 while s0 is still at local_frame = 9!

        // Review Fix #3: Injecting a bogus/aliasing future sync_frame (10 + 8 = 18 AND 10 + 32 = 42)
        // must NOT evict the cached pending desync for frame 10!
        InputPacket alias8{};
        alias8.sender_player = 1;
        alias8.latest_frame = 10u;
        alias8.count = 0;
        alias8.sync_frame = 18u;
        alias8.sync_checksum = 0x12345678ULL;
        net.send(1, 0, alias8);

        InputPacket alias32{};
        alias32.sender_player = 1;
        alias32.latest_frame = 10u;
        alias32.count = 0;
        alias32.sync_frame = 42u;
        alias32.sync_checksum = 0x87654321ULL;
        net.send(1, 0, alias32);

        s0.poll_and_resimulate();
        EXPECT_EQ(s0.last_synced_state_frame(), 9u);
        EXPECT_TRUE(!s0.desync_detected());  // Not yet at frame 10, cached in pending_remote_sync_!

        // Now P0 advances frame 9 -> 10 (confirming state frame 10) -> must trigger cached desync!
        EXPECT_EQ(s0.advance_frame(sim::PlayerInput{0, 64, 0}), StepStatus::Advanced);
        EXPECT_EQ(s0.last_synced_state_frame(), 10u);
        EXPECT_TRUE(s0.desync_detected());
        EXPECT_EQ(s0.stats().first_desync_frame, 10u);
    }

    // 3. Review Fix #2: Mid-match session initialization (initial_state.frame > 0) must track
    //    confirmed sync frames and checksums properly for both input_delay = 2 and input_delay = 0.
    for (uint32_t delay : {2u, 0u}) {
        sim::GameState mid = init;
        for (int k = 0; k < 25; ++k) {
            sim::step_frame(mid, sim::FrameInputs{});
        }
        EXPECT_EQ(mid.frame, 25u);

        LoopbackNetwork net(2, zero_net);
        LoopbackPeerTransport t0(net, 0);
        LoopbackPeerTransport t1(net, 1);
        RollbackSession m0(mid, RollbackConfig{2, 0, delay, 8}, &t0);
        RollbackSession m1(mid, RollbackConfig{2, 1, delay, 8}, &t1);
        EXPECT_EQ(m0.last_synced_state_frame(), 25u);

        for (int k = 0; k < 10; ++k) {
            EXPECT_EQ(m0.advance_frame(sim::PlayerInput{0, 64, 0}), StepStatus::Advanced);
            EXPECT_EQ(m1.advance_frame(sim::PlayerInput{0, -64, 0}), StepStatus::Advanced);
            m0.poll_and_resimulate();
            m1.poll_and_resimulate();
        }
        EXPECT_EQ(m0.local_frame(), 35u);
        EXPECT_EQ(m0.last_synced_state_frame(), 35u);
        uint64_t h0 = 0u, h1 = 0u;
        EXPECT_TRUE(m0.confirmed_checksum(35u, h0));
        EXPECT_TRUE(m1.confirmed_checksum(35u, h1));
        EXPECT_EQ(h0, h1);
        EXPECT_TRUE(!m0.desync_detected());
    }
}

EDGECASE_TEST(test_six_player_10000_frame_soak_exit_gate) {
    constexpr uint8_t kPlayers = 6;
    constexpr uint32_t kTargetFrames = 10000;
    const sim::GameState init = make_net_match(kPlayers, 0);  // Infinite stocks for 10,000f active brawl

    NetworkSimConfig cfg{};
    cfg.seed = 0xED6ECA5Eu;
    cfg.one_way_latency_ms = 40;  // 80 ms RTT ping
    cfg.jitter_ms = 15;           // +/- 15 ms jitter
    cfg.packet_drop_percent = 0;
    cfg.forced_spike_period_ticks = 250;
    cfg.forced_spike_extra_frames = 6;  // Forces genuine 6-frame rollbacks!

    LoopbackNetwork net(kPlayers, cfg);
    std::array<LoopbackPeerTransport, kPlayers> transports = {
        LoopbackPeerTransport(net, 0), LoopbackPeerTransport(net, 1),
        LoopbackPeerTransport(net, 2), LoopbackPeerTransport(net, 3),
        LoopbackPeerTransport(net, 4), LoopbackPeerTransport(net, 5),
    };
    std::array<RollbackSession, kPlayers> sessions = {
        RollbackSession(init, RollbackConfig{kPlayers, 0, kDefaultInputDelay, kMaxRollbackFrames}, &transports[0]),
        RollbackSession(init, RollbackConfig{kPlayers, 1, kDefaultInputDelay, kMaxRollbackFrames}, &transports[1]),
        RollbackSession(init, RollbackConfig{kPlayers, 2, kDefaultInputDelay, kMaxRollbackFrames}, &transports[2]),
        RollbackSession(init, RollbackConfig{kPlayers, 3, kDefaultInputDelay, kMaxRollbackFrames}, &transports[3]),
        RollbackSession(init, RollbackConfig{kPlayers, 4, kDefaultInputDelay, kMaxRollbackFrames}, &transports[4]),
        RollbackSession(init, RollbackConfig{kPlayers, 5, kDefaultInputDelay, kMaxRollbackFrames}, &transports[5]),
    };

    // 7th zero-latency golden reference GameState stepped linearly with the exact same inputs.
    sim::GameState ref = init;
    std::vector<sim::FrameInputs> scheduled(kTargetFrames + 16u);
    std::vector<uint64_t> golden_hash(kTargetFrames + 1u, 0u);
    golden_hash[0] = sim::checksum(ref);
    uint32_t ref_computed_to = 0u;

    std::array<uint32_t, kPlayers> verified_up_to{};
    uint64_t checksum_mismatches = 0u;
    int64_t total_client_us = 0;

    auto verify_all_synced = [&]() {
        uint32_t max_needed = 0u;
        for (uint8_t p = 0; p < kPlayers; ++p) {
            const uint32_t sf = sessions[p].last_synced_state_frame();
            if (sf > max_needed) {
                max_needed = sf;
            }
        }
        if (max_needed > kTargetFrames) {
            max_needed = kTargetFrames;
        }
        while (ref_computed_to < max_needed) {
            sim::step_frame(ref, scheduled[ref_computed_to]);
            ++ref_computed_to;
            golden_hash[ref_computed_to] = sim::checksum(ref);
        }
        for (uint8_t p = 0; p < kPlayers; ++p) {
            uint32_t sf = sessions[p].last_synced_state_frame();
            if (sf > kTargetFrames) {
                sf = kTargetFrames;
            }
            while (verified_up_to[p] < sf) {
                ++verified_up_to[p];
                uint64_t h = 0u;
                const bool ok = sessions[p].confirmed_checksum(verified_up_to[p], h);
                if (!ok || h != golden_hash[verified_up_to[p]]) {
                    ++checksum_mismatches;
                }
            }
        }
    };

    constexpr uint32_t kMaxTicks = 20000u;
    for (uint32_t tick = 0; tick < kMaxTicks; ++tick) {
        bool all_reached = true;
        const auto t0 = std::chrono::steady_clock::now();
        for (uint8_t p = 0; p < kPlayers; ++p) {
            if (sessions[p].local_frame() < kTargetFrames) {
                all_reached = false;
                const uint32_t lf = sessions[p].local_frame();
                const sim::PlayerInput pi = synth_combat_input(lf, p);
                if (sessions[p].advance_frame(pi) == StepStatus::Advanced) {
                    scheduled[lf + kDefaultInputDelay].players[p] = pi;
                }
            } else {
                sessions[p].poll_and_resimulate();
                if (sessions[p].last_synced_state_frame() < kTargetFrames) {
                    sessions[p].send_keepalive();
                }
            }
        }
        const auto t1 = std::chrono::steady_clock::now();
        total_client_us += std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count();

        net.advance_network_tick();
        verify_all_synced();

        bool all_synced = all_reached;
        for (uint8_t p = 0; p < kPlayers; ++p) {
            if (sessions[p].last_synced_state_frame() < kTargetFrames) {
                all_synced = false;
            }
        }
        if (all_synced) {
            break;
        }
    }

    uint64_t total_rollbacks = 0u;
    uint64_t total_resim_frames = 0u;
    uint32_t max_depth = 0u;
    uint64_t total_stalls = 0u;

    for (uint8_t p = 0; p < kPlayers; ++p) {
        const RollbackStats& st = sessions[p].stats();
        total_rollbacks += st.rollback_count;
        total_resim_frames += st.frames_resimulated;
        if (st.max_rollback_depth > max_depth) {
            max_depth = st.max_rollback_depth;
        }
        total_stalls += st.stall_frames;

        EXPECT_EQ(sessions[p].local_frame(), kTargetFrames);
        EXPECT_EQ(sessions[p].last_synced_state_frame(), kTargetFrames);
        EXPECT_EQ(verified_up_to[p], kTargetFrames);
        EXPECT_EQ(sim::checksum(sessions[p].state()), golden_hash[kTargetFrames]);
        EXPECT_TRUE(!sessions[p].desync_detected());
    }

    const uint64_t total_stepped_frames =
        (static_cast<uint64_t>(kPlayers) * kTargetFrames) + total_resim_frames;
    const int64_t avg_us_per_frame =
        total_stepped_frames > 0u ? (total_client_us / static_cast<int64_t>(total_stepped_frames)) : 0;

    std::printf(
        "  [soak] 6p x 10,000f: mismatches=%llu, rollbacks=%llu, resim_frames=%llu, max_depth=%u, stalls=%llu, avg=%lld us/frame\n",
        static_cast<unsigned long long>(checksum_mismatches),
        static_cast<unsigned long long>(total_rollbacks),
        static_cast<unsigned long long>(total_resim_frames),
        max_depth,
        static_cast<unsigned long long>(total_stalls),
        static_cast<long long>(avg_us_per_frame));

    EXPECT_EQ(checksum_mismatches, 0u);
    EXPECT_TRUE(total_rollbacks > 100u);
    EXPECT_TRUE(max_depth >= 6u);
    EXPECT_TRUE(max_depth <= kMaxRollbackFrames);
#ifdef NDEBUG
    EXPECT_TRUE(avg_us_per_frame < 1000);
#endif
}

EDGECASE_TEST(test_rollback_custom_sim_rules_parity) {
    sim::SimRules custom = sim::SimRules::defaults();
    custom.characters[0].gravity = custom.characters[0].gravity * sim::Fixed32::from_ratio(16, 10);
    custom.physics.kb_to_vel_scale = custom.physics.kb_to_vel_scale * sim::Fixed32::from_ratio(14, 10);
    custom.physics.di_max_angle = 0u;

    const std::array<sim::CharacterId, sim::kMaxPlayers> roster = {
        sim::CharacterId::Base, sim::CharacterId::Base, sim::CharacterId::Base,
        sim::CharacterId::Base, sim::CharacterId::Base, sim::CharacterId::Base,
    };
    const sim::GameState init = sim::init_game_state(0x9999u, 2, roster, 0, custom);

    NetworkSimConfig cfg{};
    cfg.seed = 0x2468u;
    cfg.one_way_latency_ms = 40;
    cfg.jitter_ms = 10;
    LoopbackNetwork net(2, cfg);
    LoopbackPeerTransport t0(net, 0);
    LoopbackPeerTransport t1(net, 1);

    RollbackSession s0(init, RollbackConfig{2, 0, kDefaultInputDelay, kMaxRollbackFrames}, &t0, &custom);
    RollbackSession s1(init, RollbackConfig{2, 1, kDefaultInputDelay, kMaxRollbackFrames}, &t1, &custom);

    constexpr uint32_t kFrames = 300u;
    std::vector<sim::FrameInputs> scheduled(kFrames + 16u);
    sim::GameState ref_custom = init;
    sim::GameState ref_default = init;

    for (uint32_t tick = 0; tick < 600u; ++tick) {
        for (uint8_t p = 0; p < 2u; ++p) {
            RollbackSession& s = (p == 0u) ? s0 : s1;
            if (s.local_frame() < kFrames) {
                const uint32_t lf = s.local_frame();
                const sim::PlayerInput pi = synth_combat_input(lf, p);
                if (s.advance_frame(pi) == StepStatus::Advanced) {
                    scheduled[lf + kDefaultInputDelay].players[p] = pi;
                }
            } else {
                s.poll_and_resimulate();
                s.send_keepalive();
            }
        }
        net.advance_network_tick();
        if (s0.last_synced_state_frame() >= kFrames && s1.last_synced_state_frame() >= kFrames) {
            break;
        }
    }

    for (uint32_t f = 0; f < kFrames; ++f) {
        sim::step_frame(ref_custom, scheduled[f], custom);
        sim::step_frame(ref_default, scheduled[f], sim::default_rules());
    }

    EXPECT_EQ(s0.local_frame(), kFrames);
    EXPECT_EQ(s1.local_frame(), kFrames);
    EXPECT_EQ(s0.last_synced_state_frame(), kFrames);
    EXPECT_EQ(s1.last_synced_state_frame(), kFrames);
    EXPECT_EQ(sim::checksum(s0.state()), sim::checksum(ref_custom));
    EXPECT_EQ(sim::checksum(s1.state()), sim::checksum(ref_custom));
    EXPECT_TRUE(sim::checksum(ref_custom) != sim::checksum(ref_default));
    EXPECT_EQ(s0.stats().desync_count, 0u);
    EXPECT_EQ(s1.stats().desync_count, 0u);
}

EDGECASE_TEST(test_loopback_live_setters_and_manual_spike) {
    const sim::GameState init = make_net_match(2, 0);
    NetworkSimConfig cfg{};
    cfg.seed = 0x1357u;
    cfg.one_way_latency_ms = 0;
    cfg.jitter_ms = 0;
    cfg.packet_drop_percent = 0;

    LoopbackNetwork net(2, cfg);
    LoopbackPeerTransport t0(net, 0);
    LoopbackPeerTransport t1(net, 1);
    RollbackSession s0(init, RollbackConfig{2, 0, kDefaultInputDelay, kMaxRollbackFrames}, &t0);
    RollbackSession s1(init, RollbackConfig{2, 1, kDefaultInputDelay, kMaxRollbackFrames}, &t1);

    constexpr uint32_t kTarget = 240u;
    std::vector<sim::FrameInputs> scheduled(kTarget + 16u);
    bool applied_live_changes = false;

    for (uint32_t tick = 0; tick < 600u; ++tick) {
        if (!applied_live_changes && s0.local_frame() >= 60u) {
            applied_live_changes = true;
            net.set_one_way_latency_ms(50u);
            net.set_jitter_ms(10u);
            net.set_packet_drop_percent(5u);
            net.trigger_spike(6u);
        }
        for (uint8_t p = 0; p < 2u; ++p) {
            RollbackSession& s = (p == 0u) ? s0 : s1;
            if (s.local_frame() < kTarget) {
                const uint32_t lf = s.local_frame();
                const sim::PlayerInput pi = synth_combat_input(lf, p);
                if (s.advance_frame(pi) == StepStatus::Advanced) {
                    scheduled[lf + kDefaultInputDelay].players[p] = pi;
                }
            } else {
                s.poll_and_resimulate();
                s.send_keepalive();
            }
        }
        net.advance_network_tick();
        if (s0.last_synced_state_frame() >= kTarget && s1.last_synced_state_frame() >= kTarget) {
            break;
        }
    }

    sim::GameState ref = init;
    for (uint32_t f = 0; f < kTarget; ++f) {
        sim::step_frame(ref, scheduled[f]);
    }

    EXPECT_TRUE(applied_live_changes);
    EXPECT_EQ(s0.local_frame(), kTarget);
    EXPECT_EQ(s1.local_frame(), kTarget);
    EXPECT_EQ(s0.last_synced_state_frame(), kTarget);
    EXPECT_EQ(s1.last_synced_state_frame(), kTarget);
    EXPECT_EQ(sim::checksum(s0.state()), sim::checksum(ref));
    EXPECT_EQ(sim::checksum(s1.state()), sim::checksum(ref));
    EXPECT_TRUE(s0.stats().rollback_count > 0u || s1.stats().rollback_count > 0u);
    EXPECT_TRUE(s0.stats().max_rollback_depth >= 4u || s1.stats().max_rollback_depth >= 4u);
    EXPECT_EQ(s0.stats().desync_count, 0u);
    EXPECT_EQ(s1.stats().desync_count, 0u);
}

int main() {
    return edgecase::test::run_all();
}

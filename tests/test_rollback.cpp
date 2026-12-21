#include "net/transport.hpp"
#include "tests/test_harness.hpp"

#include <cstdint>
#include <type_traits>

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

int main() {
    return edgecase::test::run_all();
}

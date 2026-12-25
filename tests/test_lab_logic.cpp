#include "app/dummy_driver.hpp"
#include "app/session_controller.hpp"
#include "sim/anim.hpp"
#include "sim/anim_bank.hpp"
#include "sim/fixed.hpp"
#include "sim/input.hpp"
#include "sim/rules.hpp"
#include "sim/sim.hpp"
#include "sim/state.hpp"
#include "tests/test_harness.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

using namespace edgecase::app;
using namespace edgecase::sim;

EDGECASE_TEST(test_dummy_behaviors_and_hitlag_di_edge) {
    const SimRules rules = SimRules::defaults();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };

    // 1. Crouch holds down stick
    {
        DummyDriver drv{};
        DummyConfig cfg{};
        cfg.behavior = DummyBehavior::Crouch;
        GameState s = init_game_state(1u, 2u, roster, 0u, rules);
        const PlayerInput in = drv.compute_input(s, 1u, cfg, rules);
        EXPECT_TRUE(in.stick_y <= -100);
    }

    // 2. FullHop vs ShortHop produce different apexes through real sim::step_frame
    auto measure_hop_apex = [&](DummyBehavior beh) -> Fixed32 {
        DummyDriver drv{};
        DummyConfig cfg{};
        cfg.behavior = beh;
        GameState s = init_game_state(1u, 2u, roster, 0u, rules);
        s.fighters[1].pos = Vec2::zero();
        Fixed32 apex = Fixed32::zero();
        for (int f = 0; f < 45; ++f) {
            FrameInputs fi{};
            fi.players[1] = drv.compute_input(s, 1u, cfg, rules);
            step_frame(s, fi, rules);
            if (s.fighters[1].pos.y > apex) {
                apex = s.fighters[1].pos.y;
            }
        }
        return apex;
    };
    const Fixed32 sh_apex = measure_hop_apex(DummyBehavior::ShortHop);
    const Fixed32 fh_apex = measure_hop_apex(DummyBehavior::FullHop);
    EXPECT_TRUE(sh_apex > Fixed32::from_int(1));
    EXPECT_TRUE(fh_apex > sh_apex + Fixed32::from_int(2));

    // 3. Shield holds Shield button; JabSpam presses Attack periodically
    {
        DummyDriver drv{};
        DummyConfig cfg{};
        cfg.behavior = DummyBehavior::Shield;
        GameState s = init_game_state(1u, 2u, roster, 0u, rules);
        const PlayerInput in = drv.compute_input(s, 1u, cfg, rules);
        EXPECT_TRUE(in.has_button(InputButton::Shield));
    }
    {
        DummyDriver drv{};
        DummyConfig cfg{};
        cfg.behavior = DummyBehavior::JabSpam;
        GameState s = init_game_state(1u, 2u, roster, 0u, rules);
        int atk_frames = 0;
        for (int f = 0; f < 40; ++f) {
            FrameInputs fi{};
            fi.players[1] = drv.compute_input(s, 1u, cfg, rules);
            if (fi.players[1].has_button(InputButton::Attack)) {
                ++atk_frames;
            }
            step_frame(s, fi, rules);
        }
        EXPECT_TRUE(atk_frames >= 1 && atk_frames < 40);
    }

    // 4. UpSpecialRecover steers toward center and presses Jump/Up-Special off-stage below floor
    {
        DummyDriver drv{};
        DummyConfig cfg{};
        cfg.behavior = DummyBehavior::UpSpecialRecover;
        GameState s = init_game_state(1u, 2u, roster, 0u, rules);
        s.fighters[1].pos = Vec2{Fixed32::from_int(18), Fixed32::from_int(-4)};
        s.fighters[1].grounded = 0u;
        s.fighters[1].action_state = ActionState::Fall;
        s.fighters[1].jumps_remaining = 1u;
        const PlayerInput jump_in = drv.compute_input(s, 1u, cfg, rules);
        EXPECT_TRUE(jump_in.stick_x < 0);
        EXPECT_TRUE(jump_in.has_button(InputButton::Jump));

        s.fighters[1].jumps_remaining = 0u;
        const PlayerInput upb_in = drv.compute_input(s, 1u, cfg, rules);
        EXPECT_TRUE(upb_in.stick_x < 0);
        EXPECT_TRUE(upb_in.stick_y >= 100);
        EXPECT_TRUE(upb_in.has_button(InputButton::Special));
    }

    // 5. Non-Neutral DI emits neutral on Hitlag entry tick, then snaps to DI direction on tick 2+
    //    so BOTH Hitlag SDI and Hitlag-exit Trajectory DI fire cleanly in sim::step_frame.
    {
        DummyDriver drv{};
        DummyConfig cfg{};
        cfg.behavior = DummyBehavior::Stand;
        cfg.di_mode = DummyDIMode::Up;

        GameState s = init_game_state(1u, 2u, roster, 0u, rules);
        s.fighters[1].pos = Vec2{Fixed32::zero(), Fixed32::from_int(4)};
        s.fighters[1].grounded = 0u;
        s.fighters[1].action_state = ActionState::Hitlag;
        s.fighters[1].hitlag_frames = 4u;
        s.fighters[1].hitstun_frames = 25u;
        s.fighters[1].knockback_vel = Vec2{Fixed32::from_int(1), Fixed32::zero()};

        const Vec2 start_pos = s.fighters[1].pos;

        // Tick 1 of hitlag: neutral entry frame so next frame produces a clean SDI tap edge
        const PlayerInput hl0 = drv.compute_input(s, 1u, cfg, rules);
        EXPECT_EQ(hl0.stick_x, static_cast<int8_t>(0));
        EXPECT_EQ(hl0.stick_y, static_cast<int8_t>(0));
        FrameInputs fi0{};
        fi0.players[1] = hl0;
        step_frame(s, fi0, rules);

        // Remaining hitlag ticks: snaps Up (+127), triggering SDI and Trajectory DI on exit
        for (int f = 0; f < 3; ++f) {
            const PlayerInput hli = drv.compute_input(s, 1u, cfg, rules);
            EXPECT_EQ(hli.stick_y, static_cast<int8_t>(127));
            FrameInputs fi{};
            fi.players[1] = hli;
            step_frame(s, fi, rules);
        }
        EXPECT_EQ(s.fighters[1].action_state, ActionState::Hitstun);
        EXPECT_TRUE(s.fighters[1].pos.y > start_pos.y + Fixed32::from_ratio(20, 100));  // SDI shifted up
        EXPECT_TRUE(s.fighters[1].knockback_vel.y > Fixed32::from_ratio(20, 100));      // Trajectory DI tilted up
    }
}

EDGECASE_TEST(test_rewind_buffer_wrap_600_and_scrub_resume) {
    SessionController ctrl{};
    ctrl.reset_match(SessionMode::TrainingLab, 2u, 0u, 0x1111u);
    DummyConfig dummy_cfg{};

    EXPECT_EQ(ctrl.history_count(), static_cast<std::size_t>(1));
    EXPECT_EQ(ctrl.state().frame, 0u);

    // Advance 720 frames (> 600 rewind capacity)
    for (int f = 0; f < 720; ++f) {
        FrameInputs in{};
        in.players[0].stick_x = ((f % 40) < 20) ? static_cast<int8_t>(127) : static_cast<int8_t>(-127);
        ctrl.advance_live_tick(in, dummy_cfg);
    }
    EXPECT_EQ(ctrl.state().frame, 720u);
    EXPECT_EQ(ctrl.history_count(), SessionController::kRewindCapacity);
    EXPECT_EQ(ctrl.history_cursor(), SessionController::kRewindCapacity - 1u);

    // Pause and step back 30 frames -> frame 690
    ctrl.set_paused(true);
    for (int i = 0; i < 30; ++i) {
        EXPECT_TRUE(ctrl.step_back_one_frame());
    }
    EXPECT_EQ(ctrl.state().frame, 690u);

    // Scrub to oldest slot (offset 0 -> frame 121)
    EXPECT_TRUE(ctrl.scrub_to_offset(0u));
    EXPECT_EQ(ctrl.state().frame, 121u);
    EXPECT_TRUE(!ctrl.step_back_one_frame());

    // Scrub to offset 570 (frame 691), resume, and advance 10 frames -> tail truncated cleanly
    EXPECT_TRUE(ctrl.scrub_to_offset(570u));
    EXPECT_EQ(ctrl.state().frame, 691u);
    ctrl.set_paused(false);
    for (int i = 0; i < 10; ++i) {
        FrameInputs in{};
        in.players[0].buttons = InputButton::Jump;
        ctrl.advance_live_tick(in, dummy_cfg);
    }
    EXPECT_EQ(ctrl.state().frame, 701u);
    EXPECT_EQ(ctrl.history_count(), static_cast<std::size_t>(581));
    EXPECT_EQ(ctrl.history_cursor(), static_cast<std::size_t>(580));
}

EDGECASE_TEST(test_dummy_damage_auto_reset_locked_and_rollback_suspension) {
    SessionController ctrl{};
    ctrl.reset_match(SessionMode::TrainingLab, 2u, 0u, 0x2222u);

    auto position_for_jab = [&]() {
        DummyConfig idle{};
        // Walk P0 toward P1 until within ~0.95 units, then stop cleanly before swinging.
        for (int f = 0; f < 40 && (ctrl.state().fighters[1].pos.x - ctrl.state().fighters[0].pos.x) > Fixed32::from_ratio(95, 100); ++f) {
            FrameInputs in{};
            in.players[0].stick_x = 64;  // Controlled walk so P0 does not overshoot past P1
            ctrl.advance_live_tick(in, idle);
        }
        for (int f = 0; f < 10 && ctrl.state().fighters[0].vel.x != Fixed32::zero(); ++f) {
            ctrl.advance_live_tick(FrameInputs{}, idle);
        }
    };
    position_for_jab();

    // 1. Locked mode keeps dummy at reset_damage_percent (60%) right after hit while still launching
    DummyConfig locked_cfg{};
    locked_cfg.damage_mode = DummyDamageMode::Locked;
    locked_cfg.reset_damage_percent = 60;
    ctrl.advance_live_tick(FrameInputs{}, locked_cfg);  // Apply initial lock to 60%
    EXPECT_EQ(ctrl.state().fighters[1].damage, Fixed32::from_int(60));

    bool saw_hitlag = false;
    for (int f = 0; f < 10; ++f) {
        FrameInputs in{};
        if (f == 0) {
            in.players[0].buttons = InputButton::Attack;
        }
        ctrl.advance_live_tick(in, locked_cfg);
        if (ctrl.state().fighters[1].action_state == ActionState::Hitlag ||
            ctrl.state().fighters[1].action_state == ActionState::Hitstun) {
            saw_hitlag = true;
            // Damage remains locked at 60%, while KB velocity was computed from 60% + 4% = 64%!
            EXPECT_EQ(ctrl.state().fighters[1].damage, Fixed32::from_int(60));
            EXPECT_TRUE(ctrl.state().fighters[1].knockback_vel.length() > Fixed32::zero());
            break;
        }
    }
    EXPECT_TRUE(saw_hitlag);

    // 2. AutoReset restores damage to reset_damage_percent (25%) after 45 frames outside Hitlag/Hitstun
    ctrl.reset_match(SessionMode::TrainingLab, 2u, 0u, 0x3333u);
    position_for_jab();
    DummyConfig auto_cfg{};
    auto_cfg.damage_mode = DummyDamageMode::AutoReset;
    auto_cfg.reset_damage_percent = 25;
    ctrl.reset_dummy(1u, Fixed32::from_int(25));
    EXPECT_EQ(ctrl.state().fighters[1].damage, Fixed32::from_int(25));

    // Land a Jab -> damage climbs above 25%
    for (int f = 0; f < 10; ++f) {
        FrameInputs in{};
        if (f == 0) {
            in.players[0].buttons = InputButton::Attack;
        }
        ctrl.advance_live_tick(in, auto_cfg);
    }
    EXPECT_TRUE(ctrl.state().fighters[1].damage > Fixed32::from_int(25));

    // Wait out hitlag/hitstun + 45 neutral frames -> damage resets cleanly to 25%
    for (int f = 0; f < 90; ++f) {
        ctrl.advance_live_tick(FrameInputs{}, auto_cfg);
    }
    EXPECT_EQ(ctrl.state().fighters[1].damage, Fixed32::from_int(25));

    // 3. Rollback Stress Mode suspends continuous damage overrides so peers never desync
    RollbackSimConfig rb{};
    rb.enabled = true;
    rb.ping_rtt_ms = 80u;
    rb.jitter_ms = 10u;
    rb.input_delay = 2u;
    ctrl.set_rollback_config(rb);
    EXPECT_TRUE(ctrl.is_damage_override_suspended());

    // Even with Locked mode set to 99%, Rollback Stress Mode must not mutate Peer 0 damage externally
    DummyConfig locked99{};
    locked99.damage_mode = DummyDamageMode::Locked;
    locked99.reset_damage_percent = 99;
    for (int f = 0; f < 20; ++f) {
        ctrl.advance_live_tick(FrameInputs{}, locked99);
    }
    EXPECT_TRUE(ctrl.state().fighters[1].damage != Fixed32::from_int(99));
    EXPECT_EQ(ctrl.rollback_stats().desync_count, 0u);
}

EDGECASE_TEST(test_rollback_stress_mode_live_tuning_rules_rebuild_and_scrub_resume) {
    SessionController ctrl{};
    ctrl.reset_match(SessionMode::TrainingLab, 2u, 0u, 0x4444u);

    RollbackSimConfig rb{};
    rb.enabled = true;
    rb.ping_rtt_ms = 80u;
    rb.jitter_ms = 15u;
    rb.packet_drop_percent = 0u;
    rb.input_delay = 2u;
    ctrl.set_rollback_config(rb);

    DummyConfig dummy_cfg{};
    dummy_cfg.behavior = DummyBehavior::JabSpam;

    auto feed_active_frame = [&](int f) {
        FrameInputs in{};
        in.players[0].stick_x = ((f % 24) < 12) ? static_cast<int8_t>(127) : static_cast<int8_t>(-127);
        if ((f % 17) == 0) {
            in.players[0].buttons = InputButton::Attack;
        }
        if ((f % 29) == 0) {
            in.players[0].buttons = static_cast<uint16_t>(in.players[0].buttons | InputButton::Jump);
        }
        ctrl.advance_live_tick(in, dummy_cfg);
    };

    for (int f = 0; f < 120; ++f) {
        if (f == 40) {
            ctrl.trigger_rollback_spike(6u);
        }
        if (f == 70) {
            // Live Ping/Jitter/Drop drag: updates LoopbackNetwork WITHOUT rebuilding peers
            const uint64_t rebuilds_before = ctrl.peer_rebuild_count();
            rb.ping_rtt_ms = 120u;
            rb.jitter_ms = 20u;
            rb.packet_drop_percent = 3u;
            ctrl.set_rollback_config(rb);
            EXPECT_EQ(ctrl.peer_rebuild_count(), rebuilds_before);
        }
        feed_active_frame(f);
    }

    const uint64_t rb_before_rules_edit = ctrl.rollback_stats().rollback_count;
    const uint64_t rebuilds_before_rules = ctrl.peer_rebuild_count();
    EXPECT_TRUE(rb_before_rules_edit > 0u);
    EXPECT_EQ(ctrl.rollback_stats().desync_count, 0u);

    // Edit input_delay mid-match -> cleanly rebuilds peers and preserves cumulative rollback stats
    rb.input_delay = 3u;
    ctrl.set_rollback_config(rb);
    EXPECT_EQ(ctrl.peer_rebuild_count(), rebuilds_before_rules + 1u);
    EXPECT_TRUE(ctrl.rollback_stats().rollback_count >= rb_before_rules_edit);
    for (int f = 120; f < 145; ++f) {
        feed_active_frame(f);
    }
    EXPECT_EQ(ctrl.rollback_stats().desync_count, 0u);

    // Edit SimRules gravity mid-match -> cleanly rebuilds peers and preserves cumulative rollback stats
    SimRules tuned = ctrl.rules();
    tuned.characters[0].gravity = tuned.characters[0].gravity * Fixed32::from_ratio(15, 10);
    ctrl.set_rules(tuned);
    EXPECT_TRUE(ctrl.rollback_stats().rollback_count >= rb_before_rules_edit);

    for (int f = 145; f < 170; ++f) {
        feed_active_frame(f);
    }
    EXPECT_EQ(ctrl.rollback_stats().desync_count, 0u);

    // Review Fix (Important #1): Pause, scrub back 15 frames, edit SimRules while scrubbed, then step +1f (F3)
    // Must truncate stale future history immediately so stepping advances monotonically under new rules without jumping backward!
    ctrl.set_paused(true);
    for (int i = 0; i < 15; ++i) {
        EXPECT_TRUE(ctrl.step_back_one_frame());
    }
    const uint32_t scrubbed_frame = ctrl.state().frame;
    SimRules tuned2 = ctrl.rules();
    tuned2.characters[0].gravity = tuned2.characters[0].gravity * Fixed32::from_ratio(12, 10);
    ctrl.set_rules(tuned2);
    EXPECT_EQ(ctrl.history_cursor() + 1u, ctrl.history_count());
    for (int s = 1; s <= 12; ++s) {
        FrameInputs in{};
        in.players[0].stick_x = 127;
        EXPECT_TRUE(ctrl.step_one_frame(in, dummy_cfg));
        EXPECT_EQ(ctrl.state().frame, scrubbed_frame + static_cast<uint32_t>(s));
    }
    EXPECT_EQ(ctrl.rollback_stats().desync_count, 0u);

    // Resume live play after scrubbed step -> zero desyncs
    ctrl.set_paused(false);
    for (int f = 0; f < 40; ++f) {
        feed_active_frame(f + 220);
    }
    EXPECT_EQ(ctrl.rollback_stats().desync_count, 0u);
    EXPECT_TRUE(ctrl.rollback_stats().rollback_count >= rb_before_rules_edit);

    // Explicit reset_dummy in Rollback Stress Mode rebuilds peers cleanly with zero desyncs
    ctrl.reset_dummy(1u, Fixed32::from_int(50));
    EXPECT_EQ(ctrl.state().fighters[1].damage, Fixed32::from_int(50));
    for (int f = 0; f < 30; ++f) {
        feed_active_frame(f + 300);
    }
    EXPECT_EQ(ctrl.rollback_stats().desync_count, 0u);
}

EDGECASE_TEST(test_multislot_stage_roster_persistence_and_move_preview_isolation) {
    SessionController ctrl{};
    ctrl.set_stage(StageId::FinalGrid);
    ctrl.set_player_character(0u, CharacterId::Striker);
    ctrl.set_player_character(1u, CharacterId::Titan);
    ctrl.reset_match(SessionMode::TrainingLab, 2u, 0u, 0x5555u);

    EXPECT_EQ(static_cast<int>(ctrl.active_stage()), static_cast<int>(StageId::FinalGrid));
    EXPECT_EQ(static_cast<int>(ctrl.state().stage.stage_id), static_cast<int>(StageId::FinalGrid));
    EXPECT_EQ(static_cast<int>(ctrl.active_roster()[0]), static_cast<int>(CharacterId::Striker));
    EXPECT_EQ(static_cast<int>(ctrl.active_roster()[1]), static_cast<int>(CharacterId::Titan));
    EXPECT_EQ(static_cast<int>(ctrl.state().fighters[0].character_id), static_cast<int>(CharacterId::Striker));
    EXPECT_EQ(static_cast<int>(ctrl.state().fighters[1].character_id), static_cast<int>(CharacterId::Titan));

    // Custom elevated narrow stage deck: reset_dummy must spawn on floor_y and inside [floor_x_min+1, floor_x_max-1]
    SimRules custom = ctrl.rules();
    StageDef& fg = custom.stages[static_cast<std::size_t>(StageId::FinalGrid)];
    fg.floor_x_min = Fixed32::from_int(-3);
    fg.floor_x_max = Fixed32::from_int(3);
    fg.floor_y = Fixed32::from_int(3);
    fg.bottom_y = Fixed32::from_int(-2);
    sanitize_stage_def(fg);
    ctrl.set_rules(custom);

    ctrl.reset_dummy(1u, Fixed32::from_int(15));
    EXPECT_EQ(ctrl.state().fighters[1].pos.y, Fixed32::from_int(3));
    EXPECT_TRUE(ctrl.state().fighters[1].pos.x >= Fixed32::from_int(-2));
    EXPECT_TRUE(ctrl.state().fighters[1].pos.x <= Fixed32::from_int(2));
    EXPECT_EQ(ctrl.state().fighters[1].damage, Fixed32::from_int(15));

    // Reset to Arena for Rollback Stress + Move Preview isolation test
    ctrl.set_stage(StageId::Arena);
    ctrl.reset_match(SessionMode::TrainingLab, 2u, 0u, 0x6666u);
    RollbackSimConfig rb{};
    rb.enabled = true;
    rb.ping_rtt_ms = 60u;
    rb.jitter_ms = 10u;
    rb.input_delay = 2u;
    ctrl.set_rollback_config(rb);

    DummyConfig dummy_cfg{};
    for (int f = 0; f < 15; ++f) {
        FrameInputs in{};
        in.players[0].stick_x = 127;
        ctrl.advance_live_tick(in, dummy_cfg);
    }

    const uint64_t pre_chk = checksum(ctrl.state());
    const std::size_t pre_hist = ctrl.history_count();
    const uint64_t pre_rebuilds = ctrl.peer_rebuild_count();
    EXPECT_TRUE(!ctrl.is_paused());

    // Enter Move Preview -> isolated preview_state_, zero mutation to live state/history/peers!
    ctrl.begin_move_preview(CharacterId::Blitz, MoveId::UpStrong, 10u);
    EXPECT_TRUE(ctrl.is_move_preview_active());
    EXPECT_EQ(static_cast<int>(ctrl.preview_state().fighters[0].character_id), static_cast<int>(CharacterId::Blitz));
    EXPECT_EQ(ctrl.preview_state().fighters[0].state_frame, static_cast<uint16_t>(10u));
    EXPECT_EQ(ctrl.preview_state().fighters[0].active_move_id, static_cast<uint16_t>(MoveId::UpStrong));
    EXPECT_EQ(ctrl.preview_state().fighters[0].action_state, ActionState::Attack);

    // Calling advance_live_tick during Move Preview must NOT step live match or touch history/peers
    ctrl.advance_live_tick(FrameInputs{}, dummy_cfg);
    EXPECT_EQ(checksum(ctrl.state()), pre_chk);
    EXPECT_EQ(ctrl.history_count(), pre_hist);
    EXPECT_EQ(ctrl.peer_rebuild_count(), pre_rebuilds);

    // Scrub preview to Grab move
    ctrl.update_move_preview(CharacterId::Blitz, MoveId::Grab, 7u);
    EXPECT_EQ(ctrl.preview_state().fighters[0].action_state, ActionState::Grab);
    EXPECT_EQ(ctrl.preview_state().fighters[0].state_frame, static_cast<uint16_t>(7u));
    EXPECT_EQ(checksum(ctrl.state()), pre_chk);

    // Exit Move Preview -> live state and unpaused flag restored intact; stepping resumes with 0 desyncs
    ctrl.end_move_preview();
    EXPECT_TRUE(!ctrl.is_move_preview_active());
    EXPECT_TRUE(!ctrl.is_paused());
    EXPECT_EQ(checksum(ctrl.state()), pre_chk);
    EXPECT_EQ(ctrl.history_count(), pre_hist);
    EXPECT_EQ(ctrl.peer_rebuild_count(), pre_rebuilds);

    for (int f = 0; f < 25; ++f) {
        FrameInputs in{};
        in.players[0].stick_x = ((f % 10) < 5) ? static_cast<int8_t>(127) : static_cast<int8_t>(-127);
        ctrl.advance_live_tick(in, dummy_cfg);
    }
    EXPECT_EQ(ctrl.rollback_stats().desync_count, 0u);

    // Pause preservation check across preview enter/exit
    ctrl.set_paused(true);
    ctrl.begin_move_preview(CharacterId::Titan, MoveId::LedgeAttack, 9u);
    EXPECT_EQ(ctrl.preview_state().fighters[0].action_state, ActionState::LedgeAttack);
    ctrl.end_move_preview();
    EXPECT_TRUE(ctrl.is_paused());
}

EDGECASE_TEST(test_anim_bank_preview_isolation_cloning_and_rollback_sync) {
    SessionController ctrl{};
    EXPECT_TRUE(ctrl.rules().anim_bank == &ctrl.anim_bank());

    // set_rules MUST keep rules().anim_bank pinned to SessionController's owned AnimBank!
    ctrl.set_rules(SimRules::defaults());
    EXPECT_TRUE(ctrl.rules().anim_bank == &ctrl.anim_bank());

    // Set custom ForwardStrong override on Base, clone to Custom1 -> Custom1 inherits override identically
    AnimClip custom_fs = get_builtin_clip(AnimStyle::Balanced, ActionState::Attack, MoveId::ForwardStrong);
    custom_fs.keyframes[0].ease_out = EaseCurve::anticipate();
    ctrl.set_character_move_anim(CharacterId::Base, MoveId::ForwardStrong, custom_fs);
    EXPECT_EQ(
        ctrl.anim_bank().characters[0].moves[static_cast<std::size_t>(MoveId::ForwardStrong)].has_override,
        static_cast<uint8_t>(1));

    ctrl.clone_character_anims(CharacterId::Base, CharacterId::Custom1);
    const auto& c1_slot = ctrl.anim_bank()
        .characters[static_cast<std::size_t>(CharacterId::Custom1)]
        .moves[static_cast<std::size_t>(MoveId::ForwardStrong)];
    EXPECT_EQ(c1_slot.has_override, static_cast<uint8_t>(1));
    EXPECT_EQ(c1_slot.clip.keyframes[0].ease_out, EaseCurve::anticipate());

    // Enable Rollback Stress, step 10 frames, enter isolated State Preview (Run, show_dummy = false)
    RollbackSimConfig rb{};
    rb.enabled = true;
    rb.ping_rtt_ms = 60u;
    rb.jitter_ms = 10u;
    rb.input_delay = 2u;
    ctrl.set_rollback_config(rb);
    DummyConfig dummy_cfg{};
    for (int f = 0; f < 10; ++f) {
        FrameInputs in{};
        in.players[0].stick_x = 127;
        ctrl.advance_live_tick(in, dummy_cfg);
    }
    const uint64_t pre_chk = checksum(ctrl.state());
    const std::size_t pre_hist = ctrl.history_count();
    const uint64_t pre_rebuilds = ctrl.peer_rebuild_count();

    ctrl.begin_anim_preview(CharacterId::Custom1, ActionState::Run, MoveId::None, 8u, false);
    EXPECT_TRUE(ctrl.is_move_preview_active());
    EXPECT_EQ(ctrl.preview_state().fighters[0].action_state, ActionState::Run);
    EXPECT_EQ(ctrl.preview_state().fighters[0].state_frame, static_cast<uint16_t>(8u));
    EXPECT_EQ(ctrl.preview_state().fighters[1].active, static_cast<uint8_t>(0));
    EXPECT_EQ(checksum(ctrl.state()), pre_chk);
    EXPECT_EQ(ctrl.history_count(), pre_hist);
    EXPECT_EQ(ctrl.peer_rebuild_count(), pre_rebuilds);

    ctrl.end_move_preview();
    EXPECT_TRUE(!ctrl.is_move_preview_active());
    EXPECT_EQ(checksum(ctrl.state()), pre_chk);

    // 6-player Rollback Stress with active AnimBank overrides -> 0 desyncs
    ctrl.reset_match(SessionMode::LocalVersus, 6u, 3u, 0x22B6u);
    ctrl.set_character_state_anim(
        CharacterId::Base, EditableAnimState::Run,
        get_builtin_clip(AnimStyle::Balanced, ActionState::Run, MoveId::None));
    for (int f = 0; f < 30; ++f) {
        FrameInputs in{};
        for (std::size_t p = 0; p < 6u; ++p) {
            in.players[p].stick_x = (((f + static_cast<int>(p) * 3) % 12) < 6)
                                        ? static_cast<int8_t>(127)
                                        : static_cast<int8_t>(-127);
            if ((f + static_cast<int>(p)) % 9 == 0) {
                in.players[p].buttons = InputButton::Attack;
            }
        }
        ctrl.advance_live_tick(in, dummy_cfg);
    }
    EXPECT_EQ(ctrl.rollback_stats().desync_count, 0u);

    ctrl.clear_character_move_anim(CharacterId::Base, MoveId::ForwardStrong);
    EXPECT_EQ(
        ctrl.anim_bank().characters[0].moves[static_cast<std::size_t>(MoveId::ForwardStrong)].has_override,
        static_cast<uint8_t>(0));
}

EDGECASE_TEST(test_session_online_match_confirmed_results_and_draw) {
    // 1. Custom Studio rules backup/restore & pause/scrub lockout in OnlineMatch
    SessionController p0{}, p1{};
    SimRules custom = SimRules::defaults();
    custom.physics.hitlag_scale = Fixed32::from_ratio(18, 10);
    p0.set_rules(custom);
    const uint64_t custom_chk = checksum_rules(p0.rules());
    const uint64_t default_chk = checksum_rules(SimRules::defaults());
    EXPECT_TRUE(custom_chk != default_chk);

    edgecase::net::NetworkSimConfig ncfg{};
    ncfg.one_way_latency_ms = 20u;
    ncfg.jitter_ms = 0u;
    edgecase::net::LoopbackNetwork loop(2u, ncfg);
    edgecase::net::LoopbackPeerTransport t0(loop, 0u);
    edgecase::net::LoopbackPeerTransport t1(loop, 1u);

    OnlineMatchParams mp{};
    mp.player_count = 2u;
    mp.starting_stocks = 1u;
    mp.input_delay = 2u;
    mp.stage = StageId::Arena;
    mp.seed = 0x313131u;
    mp.roster.fill(CharacterId::Base);
    mp.use_default_rules = true;

    mp.local_slot = 0u;
    p0.start_online_match(mp, &t0);
    mp.local_slot = 1u;
    p1.start_online_match(mp, &t1);

    EXPECT_EQ(p0.mode(), SessionMode::OnlineMatch);
    EXPECT_EQ(checksum_rules(p0.rules()), default_chk);

    // Pause, rewind, scrub, and live Studio mutations MUST be locked out in OnlineMatch
    p0.set_paused(true);
    EXPECT_TRUE(!p0.is_paused());
    EXPECT_TRUE(!p0.step_back_one_frame());
    EXPECT_TRUE(!p0.scrub_to_offset(0u));
    p0.set_rules(custom);
    EXPECT_EQ(checksum_rules(p0.rules()), default_chk);
    p0.set_stage(static_cast<StageId>(1));
    EXPECT_EQ(p0.active_stage(), StageId::Arena);
    p0.begin_anim_preview(CharacterId::Titan, ActionState::Attack, MoveId::Jab, 4u);
    EXPECT_TRUE(!p0.is_move_preview_active());

    // Drive P2 (slot 1) straight right off the Arena ledge to KO while P1 stands safely on stage;
    // inject a brief burst hold on P1's packets so frames confirm in multi-frame bursts!
    PlayerInput stay{};
    PlayerInput walk_right{};
    walk_right.stick_x = 127;
    walk_right.stick_y = 0;

    bool both_over = false;
    for (int f = 0; f < 450; ++f) {
        // Hold P0 outbound for 3 frames every 40 frames to exercise burst confirmation
        loop.set_hold_outbound(0u, (f % 40) >= 35 && (f % 40) < 38);
        (void)p0.advance_online_tick(stay);
        (void)p1.advance_online_tick(walk_right);
        loop.advance_network_tick();
        p0.poll_online_network();
        p1.poll_online_network();
        if (p0.match_result().match_over && p1.match_result().match_over) {
            both_over = true;
            break;
        }
    }
    EXPECT_TRUE(both_over);
    EXPECT_EQ(p0.match_result().winner_slot, static_cast<uint8_t>(0u));
    EXPECT_EQ(p1.match_result().winner_slot, static_cast<uint8_t>(0u));
    EXPECT_EQ(p0.match_result().final_frame, p1.match_result().final_frame);
    EXPECT_EQ(p0.match_result().final_checksum, p1.match_result().final_checksum);
    EXPECT_EQ(p0.match_result().placement[0], static_cast<uint8_t>(1u));
    EXPECT_EQ(p0.match_result().placement[1], static_cast<uint8_t>(2u));
    EXPECT_EQ(p0.rollback_stats().desync_count, 0ULL);

    // End online match -> restores custom Studio rules intact!
    p0.end_online_match();
    p1.end_online_match();
    EXPECT_EQ(checksum_rules(p0.rules()), custom_chk);

    // 2. Simultaneous double-KO (mirrored walk off left & right blast zones) -> kDrawWinnerSlot (0xFF)
    edgecase::net::LoopbackNetwork loop2(2u, ncfg);
    edgecase::net::LoopbackPeerTransport d0(loop2, 0u);
    edgecase::net::LoopbackPeerTransport d1(loop2, 1u);
    mp.seed = 0x555555u;
    mp.local_slot = 0u;
    p0.start_online_match(mp, &d0);
    mp.local_slot = 1u;
    p1.start_online_match(mp, &d1);

    PlayerInput walk_left{};
    walk_left.stick_x = -127;
    walk_left.stick_y = 0;

    bool draw_over = false;
    for (int f = 0; f < 450; ++f) {
        (void)p0.advance_online_tick(walk_left);
        (void)p1.advance_online_tick(walk_right);
        loop2.advance_network_tick();
        p0.poll_online_network();
        p1.poll_online_network();
        if (p0.match_result().match_over && p1.match_result().match_over) {
            draw_over = true;
            break;
        }
    }
    EXPECT_TRUE(draw_over);
    EXPECT_EQ(p0.match_result().winner_slot, edgecase::net::kDrawWinnerSlot);
    EXPECT_EQ(p1.match_result().winner_slot, edgecase::net::kDrawWinnerSlot);
    EXPECT_EQ(p0.match_result().final_frame, p1.match_result().final_frame);
    EXPECT_EQ(p0.match_result().final_checksum, p1.match_result().final_checksum);
    EXPECT_EQ(p0.match_result().placement[0], static_cast<uint8_t>(1u));
    EXPECT_EQ(p0.match_result().placement[1], static_cast<uint8_t>(1u));
}

EDGECASE_TEST(test_session_controller_hazards_toggle_and_multi_island_dummy_reset) {
    SessionController ctrl{};
    EXPECT_TRUE(ctrl.hazards_enabled());
    EXPECT_EQ(ctrl.state().stage.hazards_enabled, static_cast<uint8_t>(1u));

    // Toggle hazards OFF -> persists across reset_match and sets stage.hazards_enabled == 0u
    ctrl.set_hazards_enabled(false);
    EXPECT_TRUE(!ctrl.hazards_enabled());
    ctrl.set_stage(StageId::NeonOverpass);
    ctrl.reset_match(SessionMode::LocalVersus, 2u, 3u, 0x777u);
    EXPECT_TRUE(!ctrl.hazards_enabled());
    EXPECT_EQ(ctrl.state().stage.hazards_enabled, static_cast<uint8_t>(0u));

    // reset_dummy & begin_move_preview on CalderaForge and StarshipCruiser place fighters on safe solid terrain
    const std::array<StageId, 2> multi_stages = {StageId::CalderaForge, StageId::StarshipCruiser};
    for (StageId sid : multi_stages) {
        ctrl.set_hazards_enabled(true);
        ctrl.set_stage(sid);
        ctrl.reset_match(SessionMode::TrainingLab, 2u, 0u, 0x888u);
        EXPECT_EQ(ctrl.state().stage.hazards_enabled, static_cast<uint8_t>(1u));

        ctrl.reset_dummy(1u, Fixed32::from_int(35));
        const FighterState& dum = ctrl.state().fighters[1];
        const StageDef& st = ctrl.rules().stage(sid);
        EXPECT_TRUE(!is_point_inside_lava(st, dum.pos.x, dum.pos.y));
        bool supported_dum = false;
        const uint8_t sc = effective_solid_count(st);
        for (uint8_t s = 0u; s < sc; ++s) {
            const SolidBlockDef blk = effective_solid(st, s);
            if (dum.pos.x >= blk.x_min && dum.pos.x <= blk.x_max &&
                abs(dum.pos.y - sample_solid_top_y(blk, dum.pos.x)) <= Fixed32::from_ratio(10, 100)) {
                supported_dum = true;
                break;
            }
        }
        EXPECT_TRUE(supported_dum);

        // Move preview on hazard stage forces hazards_enabled == 0u and spawns safely on solid terrain
        ctrl.begin_move_preview(CharacterId::Base, MoveId::Jab, 4u);
        EXPECT_EQ(ctrl.preview_state().stage.hazards_enabled, static_cast<uint8_t>(0u));
        const FighterState& p0 = ctrl.preview_state().fighters[0];
        const FighterState& p1 = ctrl.preview_state().fighters[1];
        EXPECT_TRUE(!is_point_inside_lava(st, p0.pos.x, p0.pos.y));
        EXPECT_TRUE(!is_point_inside_lava(st, p1.pos.x, p1.pos.y));
        ctrl.end_move_preview();
    }

    // OnlineMatchParams::hazards_enabled propagates cleanly into start_online_match
    {
        edgecase::net::NetworkSimConfig ncfg{};
        edgecase::net::LoopbackNetwork loop(2u, ncfg);
        edgecase::net::LoopbackPeerTransport t0(loop, 0u);
        OnlineMatchParams mp{};
        mp.player_count = 2u;
        mp.local_slot = 0u;
        mp.starting_stocks = 3u;
        mp.stage = StageId::CalderaForge;
        mp.hazards_enabled = false;
        ctrl.start_online_match(mp, &t0);
        EXPECT_EQ(ctrl.state().stage.hazards_enabled, static_cast<uint8_t>(0u));
        ctrl.end_online_match();
    }

    // DummyDriver UpSpecialRecover inside Obsidian Citadel (Spire) cavern vs true offstage
    {
        DummyDriver drv{};
        DummyConfig dcfg{};
        dcfg.behavior = DummyBehavior::UpSpecialRecover;
        const SimRules r = SimRules::defaults();
        std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState cav = init_game_state(99u, 2u, roster, 3u, StageId::Spire, r, true);
        // Airborne inside cavern above lower cavern floor (x=0, y=-3.5; cavern floor at y=-6.0)
        cav.fighters[1].pos = Vec2{Fixed32::zero(), Fixed32::from_ratio(-35, 10)};
        cav.fighters[1].vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(-20, 100)};
        cav.fighters[1].grounded = 0u;
        cav.fighters[1].jumps_remaining = 0u;
        cav.fighters[1].action_state = ActionState::Fall;
        const PlayerInput in_cavern = drv.compute_input(cav, 1u, dcfg, r);
        EXPECT_EQ(static_cast<uint16_t>(in_cavern.buttons), static_cast<uint16_t>(0u));

        // Truly offstage outside cavern (x=-22, y=-8) -> triggers UpSpecial recovery
        cav.fighters[1].pos = Vec2{Fixed32::from_int(-22), Fixed32::from_int(-8)};
        const PlayerInput in_offstage = drv.compute_input(cav, 1u, dcfg, r);
        EXPECT_TRUE(in_offstage.has_button(InputButton::Special));
        EXPECT_TRUE(in_offstage.stick_y > 0);
    }
}

EDGECASE_TEST(test_pass_5_3_review_fix_hazards_toggle_truncates_scrubbed_history) {
    SessionController ctrl{};
    ctrl.set_stage(StageId::NeonOverpass);
    ctrl.set_hazards_enabled(true);
    ctrl.reset_match(SessionMode::TrainingLab, 2u, 0u, 0x999u);

    DummyConfig dummy_cfg{};
    for (int f = 0; f < 12; ++f) {
        ctrl.advance_live_tick(FrameInputs{}, dummy_cfg);
    }
    EXPECT_EQ(ctrl.history_count(), static_cast<std::size_t>(13u));

    // Rewind 6 frames into history
    for (int b = 0; b < 6; ++b) {
        EXPECT_TRUE(ctrl.step_back_one_frame());
    }
    EXPECT_EQ(ctrl.history_cursor(), static_cast<std::size_t>(6u));
    EXPECT_EQ(ctrl.history_count(), static_cast<std::size_t>(13u));

    // Toggling hazards OFF while scrubbed MUST truncate future history so branch stays consistent
    ctrl.set_hazards_enabled(false);
    EXPECT_EQ(ctrl.history_count(), static_cast<std::size_t>(7u));
    EXPECT_EQ(ctrl.history_cursor(), static_cast<std::size_t>(6u));
    EXPECT_EQ(ctrl.state().stage.hazards_enabled, static_cast<uint8_t>(0u));

    // Stepping forward preserves hazards_enabled == 0u
    ctrl.advance_live_tick(FrameInputs{}, dummy_cfg);
    EXPECT_EQ(ctrl.state().stage.hazards_enabled, static_cast<uint8_t>(0u));
}

EDGECASE_TEST(test_pass54_reset_dummy_clears_special_state) {
    SessionController ctrl{};
    ctrl.set_player_character(1u, CharacterId::Zephyr);
    ctrl.reset_match(SessionMode::TrainingLab, 2u, 0u, 0x5454u);

    // Manually seed special fields via combat/preview-free live simulation: charge/copy via step
    // Use Titan on P0 and Zephyr on P1: let P1 inhale P0, then reset_dummy and assert all 4 special fields cleared!
    ctrl.set_player_character(0u, CharacterId::Titan);
    ctrl.set_player_character(1u, CharacterId::Zephyr);
    ctrl.reset_match(SessionMode::TrainingLab, 2u, 0u, 0x5455u);
    DummyConfig dcfg{};
    dcfg.behavior = DummyBehavior::Stand;
    // Walk P0 close to P1 and let P0 charge NeutralB while we test P1 reset_dummy directly after P1 copies P0
    for (int f = 0; f < 40; ++f) {
        FrameInputs in{};
        in.players[0].stick_x = 127;
        ctrl.advance_live_tick(in, dcfg);
    }
    // P1 inhales P0? Instead test reset_dummy via Titan on P1 charging NeutralB via dummy or direct manual input!
    // In TrainingLab, slot 1 is overridden by DummyDriver, whereas in LocalVersus slot 1 accepts FrameInputs[1],
    // AND reset_dummy works on slot 1 in any mode with player_count >= 2!
    ctrl.reset_match(SessionMode::LocalVersus, 2u, 3u, 0x5456u);
    FrameInputs p1_sp{};
    p1_sp.players[1].buttons = InputButton::Special;
    // Give P1 Titan so NeutralB charges special_charge cleanly
    ctrl.set_player_character(1u, CharacterId::Titan);
    ctrl.reset_match(SessionMode::LocalVersus, 2u, 3u, 0x5457u, 0u);
    ctrl.advance_live_tick(p1_sp, dcfg);
    for (int f = 0; f < 10; ++f) {
        ctrl.advance_live_tick(FrameInputs{}, dcfg);
    }
    EXPECT_TRUE(ctrl.state().fighters[1].special_charge >= static_cast<uint8_t>(10u));

    ctrl.reset_dummy(1u, Fixed32::zero());
    EXPECT_EQ(ctrl.state().fighters[1].special_charge, static_cast<uint8_t>(0u));
    EXPECT_EQ(ctrl.state().fighters[1].release_charge, static_cast<uint8_t>(0u));
    EXPECT_EQ(ctrl.state().fighters[1].copied_character, static_cast<int8_t>(-1));
    EXPECT_EQ(ctrl.state().fighters[1].special_flags, static_cast<uint8_t>(0u));
}

EDGECASE_TEST(test_pass63_session_items_mode_lab_spawner_and_rewind_safety) {
    SessionController ctrl{};
    DummyConfig dummy_cfg{};
    dummy_cfg.behavior = DummyBehavior::Stand;

    // 1. set_items_mode persists across reset_match, updates live state, and truncates scrubbed history
    ctrl.set_items_mode(ItemsMode::High);
    EXPECT_EQ(ctrl.items_mode(), ItemsMode::High);
    ctrl.reset_match(SessionMode::LocalVersus, 2u, 3u, 0x6350u);
    EXPECT_EQ(ctrl.state().stage.items_mode, static_cast<uint8_t>(ItemsMode::High));
    EXPECT_TRUE(ctrl.state().stage.item_spawn_timer > 0u);

    for (int f = 0; f < 10; ++f) {
        ctrl.advance_live_tick(FrameInputs{}, dummy_cfg);
    }
    for (int b = 0; b < 5; ++b) {
        EXPECT_TRUE(ctrl.step_back_one_frame());
    }
    EXPECT_EQ(ctrl.history_cursor(), static_cast<std::size_t>(5u));
    ctrl.set_items_mode(ItemsMode::Low);
    EXPECT_EQ(ctrl.history_count(), static_cast<std::size_t>(6u));
    EXPECT_EQ(ctrl.state().stage.items_mode, static_cast<uint8_t>(ItemsMode::Low));

    // 2. Move preview forces preview_state().stage.items_mode == Off (0u)
    ctrl.begin_move_preview(CharacterId::Base, MoveId::Jab, 4u);
    EXPECT_EQ(ctrl.preview_state().stage.items_mode, static_cast<uint8_t>(ItemsMode::Off));
    ctrl.end_move_preview();

    // 3. OnlineMatchParams::items_mode propagates into start_online_match
    {
        edgecase::net::NetworkSimConfig ncfg{};
        ncfg.seed = 6351u;
        edgecase::net::LoopbackNetwork lnet(2u, ncfg);
        edgecase::net::LoopbackPeerTransport tr(lnet, 0u);

        OnlineMatchParams params{};
        params.player_count = 2u;
        params.local_slot = 0u;
        params.starting_stocks = 3u;
        params.stage = StageId::Arena;
        params.seed = 0x6351u;
        params.items_mode = ItemsMode::Med;
        ctrl.start_online_match(params, &tr);
        EXPECT_EQ(ctrl.state().stage.items_mode, static_cast<uint8_t>(ItemsMode::Med));
        ctrl.end_online_match();
    }

    // 4. Training Lab spawn_lab_item, clear_lab_items, and rewind snapshot restoration (Review Focus #5)
    ctrl.set_items_mode(ItemsMode::Off);
    ctrl.reset_match(SessionMode::TrainingLab, 2u, 0u, 0x6352u);
    EXPECT_TRUE(ctrl.spawn_lab_item(ItemKind::PrismBlade));

    bool found_blade = false;
    for (const ItemState& it : ctrl.state().items) {
        if (it.kind == ItemKind::PrismBlade && it.phase == ItemPhase::Falling) {
            found_blade = true;
            break;
        }
    }
    EXPECT_TRUE(found_blade);

    // Step forward 20 frames so the blade falls toward the deck, then rewind 10 frames and verify prior Y restored
    for (int f = 0; f < 20; ++f) {
        ctrl.advance_live_tick(FrameInputs{}, dummy_cfg);
    }
    const Fixed32 y_after_20 = ctrl.state().items[0].pos.y;
    for (int b = 0; b < 10; ++b) {
        EXPECT_TRUE(ctrl.step_back_one_frame());
    }
    const Fixed32 y_at_10 = ctrl.state().items[0].pos.y;
    EXPECT_TRUE(y_at_10 > y_after_20);

    // Clear items clears all item slots and fighter held-item state cleanly
    ctrl.clear_lab_items();
    for (const ItemState& it : ctrl.state().items) {
        EXPECT_EQ(it.kind, ItemKind::None);
        EXPECT_EQ(it.phase, ItemPhase::Inactive);
    }
    for (const FighterState& f : ctrl.state().fighters) {
        EXPECT_EQ(f.held_item, static_cast<int8_t>(-1));
        EXPECT_EQ(static_cast<uint8_t>(f.item_flags & kFighterItemFlagHoldingBlade), static_cast<uint8_t>(0u));
    }
}

EDGECASE_TEST(test_pass70_training_lab_esper_and_online_defaults) {
    SessionController ctrl{};
    ctrl.set_player_character(0u, CharacterId::Esper);
    ctrl.reset_match(SessionMode::TrainingLab, 2u, 0u, 0x70E5u);
    EXPECT_EQ(ctrl.state().stage.countdown_frames, static_cast<uint8_t>(0u));
    EXPECT_TRUE(ctrl.ultimates_enabled());
    EXPECT_EQ(ctrl.state().stage.ultimates_enabled, static_cast<uint8_t>(1u));
    EXPECT_EQ(ctrl.active_roster()[0], CharacterId::Esper);
    EXPECT_EQ(ctrl.state().fighters[0].character_id, CharacterId::Esper);

    // LocalVersus defaults to 180f countdown unless overridden explicitly with 0u
    ctrl.reset_match(SessionMode::LocalVersus, 2u, 3u, 0x70E6u);
    EXPECT_EQ(ctrl.state().stage.countdown_frames, static_cast<uint8_t>(180u));
    ctrl.reset_match(SessionMode::LocalVersus, 2u, 3u, 0x70E7u, 0u);
    EXPECT_EQ(ctrl.state().stage.countdown_frames, static_cast<uint8_t>(0u));

    // OnlineMatchParams defaults countdown_frames == 180u & ultimates_enabled == true and propagates both
    OnlineMatchParams mp{};
    EXPECT_EQ(mp.countdown_frames, static_cast<uint8_t>(180u));
    EXPECT_TRUE(mp.ultimates_enabled);

    edgecase::net::NetworkSimConfig ncfg{};
    ncfg.seed = 7070u;
    edgecase::net::LoopbackNetwork lnet(2u, ncfg);
    edgecase::net::LoopbackPeerTransport tr(lnet, 0u);
    mp.player_count = 2u;
    mp.local_slot = 0u;
    mp.starting_stocks = 3u;
    mp.stage = StageId::Arena;
    mp.seed = 0x70E8u;
    mp.roster[0] = CharacterId::Esper;
    ctrl.start_online_match(mp, &tr);
    EXPECT_EQ(ctrl.state().stage.countdown_frames, static_cast<uint8_t>(180u));
    EXPECT_EQ(ctrl.state().stage.ultimates_enabled, static_cast<uint8_t>(1u));
    EXPECT_EQ(ctrl.state().fighters[0].character_id, CharacterId::Esper);
    ctrl.end_online_match();

    mp.ultimates_enabled = false;
    mp.countdown_frames = 0u;
    ctrl.start_online_match(mp, &tr);
    EXPECT_EQ(ctrl.state().stage.countdown_frames, static_cast<uint8_t>(0u));
    EXPECT_EQ(ctrl.state().stage.ultimates_enabled, static_cast<uint8_t>(0u));
    ctrl.end_online_match();
}

int main() {
    return edgecase::test::run_all();
}

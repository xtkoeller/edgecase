#include "sim/anim.hpp"
#include "sim/character.hpp"
#include "sim/combat.hpp"
#include "sim/fixed.hpp"
#include "sim/input.hpp"
#include "sim/input_map.hpp"
#include "sim/moves.hpp"
#include "sim/physics.hpp"
#include "sim/sim.hpp"
#include "sim/skeleton.hpp"
#include "sim/stage.hpp"
#include "sim/state.hpp"
#include "tests/test_harness.hpp"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>

using namespace edgecase::sim;

EDGECASE_TEST(test_stage_def_arena_and_bounds) {
    const StageDef& arena = get_stage_def(StageId::Arena);
    EXPECT_EQ(arena.floor_x_min, Fixed32::from_int(-14));
    EXPECT_EQ(arena.floor_x_max, Fixed32::from_int(14));
    EXPECT_EQ(arena.floor_y, Fixed32::zero());
    EXPECT_EQ(arena.platform_count, static_cast<uint8_t>(3));

    EXPECT_EQ(arena.ledges[0].facing, static_cast<int8_t>(1));
    EXPECT_EQ(arena.ledges[1].facing, static_cast<int8_t>(-1));
    EXPECT_EQ(arena.ledges[0].grab_pos.x, arena.floor_x_min);
    EXPECT_EQ(arena.ledges[1].grab_pos.x, arena.floor_x_max);

    EXPECT_TRUE(arena.blast_x_min < arena.floor_x_min);
    EXPECT_TRUE(arena.blast_x_max > arena.floor_x_max);
    EXPECT_TRUE(arena.blast_y_min < arena.bottom_y);
    EXPECT_TRUE(arena.blast_y_max > arena.platforms[2].y);

    const StageDef& fallback = get_stage_def(static_cast<StageId>(99));
    EXPECT_EQ(&fallback, &arena);
}

EDGECASE_TEST(test_moves_table_and_hurtboxes) {
    const CharacterDef& base = get_character_def(CharacterId::Base);
    for (std::size_t i = 0; i < kMaxHurtboxes; ++i) {
        EXPECT_TRUE(base.hurtboxes[i].radius > Fixed32::zero());
        EXPECT_TRUE(static_cast<std::size_t>(base.hurtboxes[i].bone) < kBoneCount);
    }

    const MoveDef& none = get_move_def(MoveId::None);
    EXPECT_EQ(none.id, MoveId::None);
    const MoveDef& oob = get_move_def(static_cast<MoveId>(999));
    EXPECT_EQ(&oob, &none);

    for (uint16_t m = 1; m < static_cast<uint16_t>(MoveId::Count); ++m) {
        const MoveDef& def = get_move_def(static_cast<MoveId>(m));
        EXPECT_EQ(static_cast<uint16_t>(def.id), m);
        EXPECT_TRUE(def.hitbox_count >= 1u || def.spawns_projectile != 0u);
        if (def.id != MoveId::NeutralSpecialProjectile) {
            EXPECT_TRUE(def.total_frames > 0u);
        } else {
            EXPECT_TRUE(def.hitboxes[0].radius > Fixed32::zero());
        }
    }

    const MoveDef& dair = get_move_def(MoveId::DownAir);
    EXPECT_TRUE(dair.hitboxes[0].launch_angle >= degrees_to_bam(240));
    EXPECT_TRUE(dair.hitboxes[0].launch_angle <= degrees_to_bam(300));

    const MoveDef& bair = get_move_def(MoveId::BackAir);
    EXPECT_TRUE(bair.hitboxes[0].launch_angle >= degrees_to_bam(110));
    EXPECT_TRUE(bair.hitboxes[0].launch_angle <= degrees_to_bam(170));

    const MoveDef& grab = get_move_def(MoveId::Grab);
    EXPECT_EQ(grab.hitboxes[0].is_grab, static_cast<uint8_t>(1));

    const MoveDef& fthrow = get_move_def(MoveId::ForwardThrow);
    const MoveDef& bthrow = get_move_def(MoveId::BackThrow);
    EXPECT_EQ(fthrow.hitboxes[0].unblockable, static_cast<uint8_t>(1));
    EXPECT_EQ(bthrow.hitboxes[0].unblockable, static_cast<uint8_t>(1));
}

EDGECASE_TEST(test_anim_angle_lerp_and_bone_poses) {
    // Shortest-path angle lerp wraps cleanly across 0/360
    const Angle16 mid = lerp_angle(degrees_to_bam(350), degrees_to_bam(10), Fixed32::from_ratio(1, 2));
    const int16_t err = static_cast<int16_t>(mid - static_cast<Angle16>(0));
    const int32_t abs_err = err < 0 ? -static_cast<int32_t>(err) : static_cast<int32_t>(err);
    EXPECT_TRUE(abs_err <= 8);

    FighterState f{};
    f.character_id = CharacterId::Base;
    f.facing = 1;
    f.action_state = ActionState::Idle;
    f.state_frame = 0;
    const SkeletonWorldPose idle_pose = sample_fighter_pose(f);

    f.action_state = ActionState::Crouch;
    f.state_frame = 5;
    const SkeletonWorldPose crouch_pose = sample_fighter_pose(f);
    const Fixed32 head_drop =
        idle_pose.bones[static_cast<std::size_t>(BoneId::Head)].pos.y -
        crouch_pose.bones[static_cast<std::size_t>(BoneId::Head)].pos.y;
    EXPECT_TRUE(head_drop >= Fixed32::from_ratio(30, 100));

    // Jab and ForwardStrong extend HandR forward (+X > 0.30 when facing +1)
    f.action_state = ActionState::Attack;
    f.active_move_id = static_cast<uint16_t>(MoveId::Jab);
    f.state_frame = 4;
    const SkeletonWorldPose jab_pose = sample_fighter_pose(f);
    EXPECT_TRUE(jab_pose.bones[static_cast<std::size_t>(BoneId::HandR)].pos.x >
                Fixed32::from_ratio(30, 100));

    f.active_move_id = static_cast<uint16_t>(MoveId::ForwardStrong);
    f.state_frame = 12;
    const SkeletonWorldPose fstrong_pose = sample_fighter_pose(f);
    EXPECT_TRUE(fstrong_pose.bones[static_cast<std::size_t>(BoneId::HandR)].pos.x >
                Fixed32::from_ratio(30, 100));

    // BackAir active frame extends FootL backward (-X < -0.25 when facing +1)
    f.active_move_id = static_cast<uint16_t>(MoveId::BackAir);
    f.state_frame = 8;
    const SkeletonWorldPose bair_pose = sample_fighter_pose(f);
    EXPECT_TRUE(bair_pose.bones[static_cast<std::size_t>(BoneId::FootL)].pos.x <
                Fixed32::from_ratio(-25, 100));

    // DownAir active frame keeps FootR below Pelvis.y
    f.active_move_id = static_cast<uint16_t>(MoveId::DownAir);
    f.state_frame = 11;
    const SkeletonWorldPose dair_pose = sample_fighter_pose(f);
    EXPECT_TRUE(dair_pose.bones[static_cast<std::size_t>(BoneId::FootR)].pos.y <
                dair_pose.bones[static_cast<std::size_t>(BoneId::Pelvis)].pos.y);
}

static GameState make_test_match(uint8_t players = 2, uint8_t stocks = 4) {
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };
    return init_game_state(0x1234u, players, roster, stocks);
}

EDGECASE_TEST(test_locomotion_walk_run_and_jumps) {
    // Walk vs Run displacement over 20 frames
    GameState walk_s = make_test_match(1);
    GameState run_s = make_test_match(1);
    walk_s.fighters[0].pos = Vec2::zero();
    run_s.fighters[0].pos = Vec2::zero();

    for (int f = 0; f < 20; ++f) {
        FrameInputs wi{};
        wi.players[0].stick_x = 64;
        step_frame(walk_s, wi);

        FrameInputs ri{};
        ri.players[0].stick_x = 127;
        step_frame(run_s, ri);
    }
    EXPECT_EQ(walk_s.fighters[0].action_state, ActionState::Walk);
    EXPECT_EQ(run_s.fighters[0].action_state, ActionState::Run);
    EXPECT_TRUE(walk_s.fighters[0].pos.x > Fixed32::zero());
    EXPECT_TRUE(run_s.fighters[0].pos.x > walk_s.fighters[0].pos.x);

    // Short-hop vs Full-hop apex
    GameState sh = make_test_match(1);
    GameState fh = make_test_match(1);
    sh.fighters[0].pos = Vec2::zero();
    fh.fighters[0].pos = Vec2::zero();

    Fixed32 sh_apex = Fixed32::zero();
    Fixed32 fh_apex = Fixed32::zero();
    for (int f = 0; f < 40; ++f) {
        FrameInputs si{};
        if (f == 0) {
            si.players[0].buttons = InputButton::Jump;
        }
        step_frame(sh, si);
        if (sh.fighters[0].pos.y > sh_apex) {
            sh_apex = sh.fighters[0].pos.y;
        }

        FrameInputs fi{};
        if (f < 8) {
            fi.players[0].buttons = InputButton::Jump;
        }
        step_frame(fh, fi);
        if (fh.fighters[0].pos.y > fh_apex) {
            fh_apex = fh.fighters[0].pos.y;
        }
    }
    EXPECT_TRUE(sh_apex > Fixed32::from_int(1));
    EXPECT_TRUE(fh_apex > sh_apex + Fixed32::from_int(2));

    // Double-jump works once in air, cannot triple-jump, resets on landing
    GameState dj = make_test_match(1);
    dj.fighters[0].pos = Vec2::zero();
    for (int f = 0; f < 6; ++f) {
        FrameInputs in{};
        if (f < 5) {
            in.players[0].buttons = InputButton::Jump;
        }
        step_frame(dj, in);
    }
    EXPECT_EQ(dj.fighters[0].grounded, static_cast<uint8_t>(0));
    EXPECT_EQ(dj.fighters[0].jumps_remaining, static_cast<uint8_t>(1));

    // Release jump 1 frame, then press double jump
    step_frame(dj, FrameInputs{});
    FrameInputs dj_press{};
    dj_press.players[0].buttons = InputButton::Jump;
    step_frame(dj, dj_press);
    EXPECT_EQ(dj.fighters[0].jumps_remaining, static_cast<uint8_t>(0));
    const Fixed32 after_dj_vy = dj.fighters[0].vel.y;
    EXPECT_TRUE(after_dj_vy > Fixed32::from_ratio(40, 100));

    // Cannot triple-jump
    step_frame(dj, FrameInputs{});
    step_frame(dj, dj_press);
    EXPECT_EQ(dj.fighters[0].jumps_remaining, static_cast<uint8_t>(0));

    // Fast-fall once descending
    const CharacterDef& base = get_character_def(CharacterId::Base);
    for (int f = 0; f < 40 && dj.fighters[0].vel.y >= Fixed32::zero(); ++f) {
        step_frame(dj, FrameInputs{});
    }
    FrameInputs ff{};
    ff.players[0].stick_y = -127;
    step_frame(dj, ff);
    EXPECT_EQ(dj.fighters[0].fast_falling, static_cast<uint8_t>(1));
    EXPECT_EQ(dj.fighters[0].vel.y, -base.fast_fall_speed);

    // Wait for landing -> jumps_remaining resets to max_jumps
    for (int f = 0; f < 60 && dj.fighters[0].grounded == 0u; ++f) {
        step_frame(dj, FrameInputs{});
    }
    EXPECT_EQ(dj.fighters[0].grounded, static_cast<uint8_t>(1));
    EXPECT_EQ(dj.fighters[0].jumps_remaining, base.max_jumps);
}

EDGECASE_TEST(test_tap_jump_per_player_and_jumpsquat_cancel) {
    // Keyboard default (TapJumpEnabled = 0): stick_y = 127 never burns jump
    GameState kb = make_test_match(1);
    kb.fighters[0].pos = Vec2::zero();
    for (int f = 0; f < 10; ++f) {
        FrameInputs in{};
        in.players[0].stick_y = 127;
        step_frame(kb, in);
    }
    EXPECT_EQ(kb.fighters[0].grounded, static_cast<uint8_t>(1));
    EXPECT_TRUE(kb.fighters[0].action_state != ActionState::Jumpsquat);
    EXPECT_TRUE(kb.fighters[0].action_state != ActionState::Jump);

    // Controller default (TapJumpEnabled = 1): stick_y = 127 enters Jumpsquat -> Jump
    GameState gp = make_test_match(1);
    gp.fighters[0].pos = Vec2::zero();
    FrameInputs tap_up{};
    tap_up.players[0].buttons = InputButton::TapJumpEnabled;
    tap_up.players[0].stick_y = 127;
    step_frame(gp, tap_up);
    EXPECT_EQ(gp.fighters[0].action_state, ActionState::Jumpsquat);
    for (int f = 0; f < 5; ++f) {
        step_frame(gp, tap_up);
    }
    EXPECT_EQ(gp.fighters[0].grounded, static_cast<uint8_t>(0));
    EXPECT_EQ(gp.fighters[0].action_state, ActionState::Jump);

    // Jumpsquat cancel into UpStrong
    GameState jc_ustrong = make_test_match(1);
    jc_ustrong.fighters[0].pos = Vec2::zero();
    step_frame(jc_ustrong, tap_up);
    EXPECT_EQ(jc_ustrong.fighters[0].action_state, ActionState::Jumpsquat);
    FrameInputs cancel_atk = tap_up;
    cancel_atk.players[0].buttons =
        static_cast<uint16_t>(InputButton::TapJumpEnabled | InputButton::Attack);
    step_frame(jc_ustrong, cancel_atk);
    EXPECT_EQ(jc_ustrong.fighters[0].action_state, ActionState::Attack);
    EXPECT_EQ(jc_ustrong.fighters[0].active_move_id, static_cast<uint16_t>(MoveId::UpStrong));

    // Jumpsquat cancel into UpSpecial
    GameState jc_upb = make_test_match(1);
    jc_upb.fighters[0].pos = Vec2::zero();
    step_frame(jc_upb, tap_up);
    EXPECT_EQ(jc_upb.fighters[0].action_state, ActionState::Jumpsquat);
    FrameInputs cancel_sp = tap_up;
    cancel_sp.players[0].buttons =
        static_cast<uint16_t>(InputButton::TapJumpEnabled | InputButton::Special);
    step_frame(jc_upb, cancel_sp);
    EXPECT_EQ(jc_upb.fighters[0].action_state, ActionState::Attack);
    EXPECT_EQ(jc_upb.fighters[0].active_move_id, static_cast<uint16_t>(MoveId::UpSpecial));
}

EDGECASE_TEST(test_stage_platforms_fastfall_sweep_and_dropthrough) {
    // Jump up from underneath left platform (x=-7, y=0 -> passes through y=4 -> lands on y=4)
    GameState s = make_test_match(1);
    s.fighters[0].pos = Vec2{Fixed32::from_int(-7), Fixed32::zero()};
    bool passed_above_plat = false;
    for (int f = 0; f < 60; ++f) {
        FrameInputs in{};
        if (f < 8) {
            in.players[0].buttons = InputButton::Jump;
        }
        step_frame(s, in);
        if (s.fighters[0].pos.y > Fixed32::from_int(4)) {
            passed_above_plat = true;
        }
        if (passed_above_plat && s.fighters[0].grounded == 1u) {
            break;
        }
    }
    EXPECT_TRUE(passed_above_plat);
    EXPECT_EQ(s.fighters[0].grounded, static_cast<uint8_t>(1));
    EXPECT_EQ(s.fighters[0].pos.y, Fixed32::from_int(4));

    // Pressing Down sharply on platform drops through back toward y=0
    FrameInputs drop{};
    drop.players[0].stick_y = -127;
    step_frame(s, drop);
    EXPECT_EQ(s.fighters[0].grounded, static_cast<uint8_t>(0));
    EXPECT_TRUE(s.fighters[0].drop_through_timer > 0u);
    for (int f = 0; f < 20; ++f) {
        step_frame(s, FrameInputs{});
    }
    EXPECT_TRUE(s.fighters[0].pos.y < Fixed32::from_int(3));

    // Review Focus #5: Fast-fall crossing platform y=4.0 in a single frame must not tunnel
    GameState ff = make_test_match(1);
    ff.fighters[0].pos = Vec2{Fixed32::from_int(-7), Fixed32::from_ratio(43, 10)};
    ff.fighters[0].vel = Vec2{Fixed32::zero(), -get_character_def(CharacterId::Base).fast_fall_speed};
    ff.fighters[0].grounded = 0;
    ff.fighters[0].action_state = ActionState::Fall;
    ff.fighters[0].fast_falling = 1;
    step_frame(ff, FrameInputs{});
    EXPECT_EQ(ff.fighters[0].grounded, static_cast<uint8_t>(1));
    EXPECT_EQ(ff.fighters[0].pos.y, Fixed32::from_int(4));

    // Running off right edge x > 14 transitions to Fall
    GameState edge = make_test_match(1);
    edge.fighters[0].pos = Vec2{Fixed32::from_ratio(139, 10), Fixed32::zero()};
    FrameInputs run_r{};
    run_r.players[0].stick_x = 127;
    for (int f = 0; f < 10 && edge.fighters[0].grounded == 1u; ++f) {
        step_frame(edge, run_r);
    }
    EXPECT_EQ(edge.fighters[0].grounded, static_cast<uint8_t>(0));
    EXPECT_EQ(edge.fighters[0].action_state, ActionState::Fall);
}

EDGECASE_TEST(test_single_occupant_ledges_and_four_options) {
    // P0 grabs left ledge; P1 at exact same ledge CANNOT grab (edgehogging)
    GameState s = make_test_match(2);
    s.fighters[0].pos = Vec2{Fixed32::from_ratio(-145, 10), Fixed32::from_ratio(-12, 10)};
    s.fighters[0].vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(-1, 10)};
    s.fighters[0].facing = 1;
    s.fighters[0].grounded = 0;
    s.fighters[0].action_state = ActionState::Fall;

    s.fighters[1].pos = s.fighters[0].pos;
    s.fighters[1].vel = s.fighters[0].vel;
    s.fighters[1].facing = 1;
    s.fighters[1].grounded = 0;
    s.fighters[1].action_state = ActionState::Fall;

    step_frame(s, FrameInputs{});
    EXPECT_EQ(s.fighters[0].action_state, ActionState::LedgeHang);
    EXPECT_EQ(s.fighters[0].grabbed_ledge, static_cast<int8_t>(0));
    EXPECT_EQ(s.stage.ledge_occupant[0], static_cast<int8_t>(0));
    EXPECT_TRUE(s.fighters[1].action_state != ActionState::LedgeHang);
    EXPECT_EQ(s.fighters[1].grabbed_ledge, static_cast<int8_t>(-1));

    // Advance past 4-frame ledge grace window
    for (int f = 0; f < 5; ++f) {
        step_frame(s, FrameInputs{});
    }

    // 1) LedgeDrop
    {
        GameState d = s;
        FrameInputs in{};
        in.players[0].stick_y = -127;
        step_frame(d, in);
        EXPECT_EQ(d.stage.ledge_occupant[0], static_cast<int8_t>(-1));
        EXPECT_EQ(d.fighters[0].grabbed_ledge, static_cast<int8_t>(-1));
        EXPECT_TRUE(d.fighters[0].action_state == ActionState::LedgeDrop ||
                    d.fighters[0].action_state == ActionState::Fall);
    }

    // 2) LedgeClimb (classic style: holds ledge occupancy until climb finishes)
    {
        GameState c = s;
        FrameInputs in{};
        in.players[0].stick_x = 127;
        step_frame(c, in);
        EXPECT_EQ(c.fighters[0].action_state, ActionState::LedgeClimb);
        EXPECT_EQ(c.stage.ledge_occupant[0], static_cast<int8_t>(0));
        EXPECT_EQ(c.fighters[0].grabbed_ledge, static_cast<int8_t>(0));
        for (int f = 0; f < 25; ++f) {
            step_frame(c, FrameInputs{});
        }
        EXPECT_EQ(c.fighters[0].action_state, ActionState::Idle);
        EXPECT_EQ(c.fighters[0].grounded, static_cast<uint8_t>(1));
        EXPECT_EQ(c.stage.ledge_occupant[0], static_cast<int8_t>(-1));
        EXPECT_EQ(c.fighters[0].grabbed_ledge, static_cast<int8_t>(-1));
        EXPECT_TRUE(c.fighters[0].pos.x >= Fixed32::from_int(-13));
    }

    // 3) LedgeAttack (classic style: holds ledge occupancy until attack finishes)
    {
        GameState a = s;
        FrameInputs in{};
        in.players[0].buttons = InputButton::Attack;
        step_frame(a, in);
        EXPECT_EQ(a.fighters[0].action_state, ActionState::LedgeAttack);
        EXPECT_EQ(a.fighters[0].active_move_id, static_cast<uint16_t>(MoveId::LedgeAttack));
        EXPECT_EQ(a.stage.ledge_occupant[0], static_cast<int8_t>(0));
        EXPECT_EQ(a.fighters[0].grabbed_ledge, static_cast<int8_t>(0));
        for (int f = 0; f < 40; ++f) {
            step_frame(a, FrameInputs{});
        }
        EXPECT_EQ(a.fighters[0].action_state, ActionState::Idle);
        EXPECT_EQ(a.stage.ledge_occupant[0], static_cast<int8_t>(-1));
        EXPECT_EQ(a.fighters[0].grabbed_ledge, static_cast<int8_t>(-1));
    }

    // 4) LedgeRoll (classic style: holds ledge occupancy until roll finishes)
    {
        GameState r = s;
        FrameInputs in{};
        in.players[0].buttons = InputButton::Shield;
        step_frame(r, in);
        EXPECT_EQ(r.fighters[0].action_state, ActionState::LedgeRoll);
        EXPECT_EQ(r.stage.ledge_occupant[0], static_cast<int8_t>(0));
        EXPECT_EQ(r.fighters[0].grabbed_ledge, static_cast<int8_t>(0));
        for (int f = 0; f < 35; ++f) {
            step_frame(r, FrameInputs{});
        }
        EXPECT_EQ(r.fighters[0].action_state, ActionState::Idle);
        EXPECT_EQ(r.stage.ledge_occupant[0], static_cast<int8_t>(-1));
        EXPECT_EQ(r.fighters[0].grabbed_ledge, static_cast<int8_t>(-1));
        EXPECT_TRUE(r.fighters[0].pos.x >= Fixed32::from_int(-10));
    }
}

EDGECASE_TEST(test_blast_zones_stocks_and_respawn) {
    const StageDef& arena = get_stage_def(StageId::Arena);

    // Side KO decrements stock, enters KoDelay (48f), then Respawn at respawn_pos with invuln (120f)
    GameState s = make_test_match(1, 3);
    s.fighters[0].pos = Vec2{arena.blast_x_max + Fixed32::from_int(3), Fixed32::zero()};
    s.fighters[0].grounded = 0;
    s.fighters[0].action_state = ActionState::Fall;
    step_frame(s, FrameInputs{});
    EXPECT_EQ(s.fighters[0].stocks, static_cast<uint8_t>(2));
    EXPECT_EQ(s.fighters[0].action_state, ActionState::KoDelay);
    EXPECT_EQ(s.fighters[0].ko_respawn_delay, 48u);
    for (int f = 0; f < 48; ++f) {
        step_frame(s, FrameInputs{});
    }
    EXPECT_EQ(s.fighters[0].action_state, ActionState::Respawn);
    EXPECT_EQ(s.fighters[0].pos, arena.respawn_pos);
    EXPECT_EQ(s.fighters[0].invuln_frames, 120u);

    // Top blast zone in Jump/Fall SURVIVES (no star KO without Hitstun/Hitlag)
    GameState top_safe = make_test_match(1, 3);
    top_safe.fighters[0].pos = Vec2{Fixed32::zero(), arena.blast_y_max + Fixed32::from_int(2)};
    top_safe.fighters[0].grounded = 0;
    top_safe.fighters[0].action_state = ActionState::Jump;
    step_frame(top_safe, FrameInputs{});
    EXPECT_EQ(top_safe.fighters[0].stocks, static_cast<uint8_t>(3));

    // Top blast zone in Hitstun DOES KO
    GameState top_ko = make_test_match(1, 3);
    top_ko.fighters[0].pos = Vec2{Fixed32::zero(), arena.blast_y_max + Fixed32::from_int(2)};
    top_ko.fighters[0].grounded = 0;
    top_ko.fighters[0].action_state = ActionState::Hitstun;
    top_ko.fighters[0].hitstun_frames = 30;
    step_frame(top_ko, FrameInputs{});
    EXPECT_EQ(top_ko.fighters[0].stocks, static_cast<uint8_t>(2));
    EXPECT_EQ(top_ko.fighters[0].action_state, ActionState::KoDelay);
    for (int f = 0; f < 48; ++f) {
        step_frame(top_ko, FrameInputs{});
    }
    EXPECT_EQ(top_ko.fighters[0].action_state, ActionState::Respawn);

    // Last stock (1 -> 0) eliminates fighter
    GameState last = make_test_match(1, 1);
    last.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_int(-25)};
    last.fighters[0].grounded = 0;
    last.fighters[0].action_state = ActionState::Fall;
    step_frame(last, FrameInputs{});
    EXPECT_EQ(last.fighters[0].stocks, static_cast<uint8_t>(0));
    EXPECT_EQ(last.fighters[0].active, static_cast<uint8_t>(0));
    EXPECT_EQ(last.fighters[0].action_state, ActionState::Inactive);

    // Infinite-stock training mode (stocks == 0) respawns cleanly after KoDelay
    GameState inf = make_test_match(1, 0);
    inf.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_int(-25)};
    inf.fighters[0].grounded = 0;
    inf.fighters[0].action_state = ActionState::Fall;
    step_frame(inf, FrameInputs{});
    EXPECT_EQ(inf.fighters[0].stocks, static_cast<uint8_t>(0));
    EXPECT_EQ(inf.fighters[0].active, static_cast<uint8_t>(1));
    EXPECT_EQ(inf.fighters[0].action_state, ActionState::KoDelay);
    for (int f = 0; f < 48; ++f) {
        step_frame(inf, FrameInputs{});
    }
    EXPECT_EQ(inf.fighters[0].action_state, ActionState::Respawn);
}

EDGECASE_TEST(test_all_ground_tilts_strongs_and_jab) {
    auto run_ground_attack = [](int8_t sx, int8_t sy, int hold_frames) -> MoveId {
        GameState s = make_test_match(1);
        s.fighters[0].pos = Vec2::zero();
        s.fighters[0].facing = 1;
        for (int f = 0; f < hold_frames; ++f) {
            FrameInputs hold{};
            hold.players[0].stick_x = sx;
            hold.players[0].stick_y = sy;
            step_frame(s, hold);
        }
        FrameInputs atk{};
        atk.players[0].stick_x = sx;
        atk.players[0].stick_y = sy;
        atk.players[0].buttons = InputButton::Attack;
        step_frame(s, atk);
        EXPECT_EQ(s.fighters[0].action_state, ActionState::Attack);
        return static_cast<MoveId>(s.fighters[0].active_move_id);
    };

    EXPECT_EQ(run_ground_attack(0, 0, 0), MoveId::Jab);
    EXPECT_EQ(run_ground_attack(64, 0, 8), MoveId::ForwardTilt);
    EXPECT_EQ(run_ground_attack(127, 0, 8), MoveId::DashAttack);
    EXPECT_EQ(run_ground_attack(0, 127, 8), MoveId::UpTilt);
    EXPECT_EQ(run_ground_attack(0, -127, 8), MoveId::DownTilt);

    // Fresh tap (hold_frames = 0 -> flick_tap == 1 <= 5) triggers Strong attacks
    EXPECT_EQ(run_ground_attack(127, 0, 0), MoveId::ForwardStrong);
    EXPECT_EQ(run_ground_attack(0, 127, 0), MoveId::UpStrong);
    EXPECT_EQ(run_ground_attack(0, -127, 0), MoveId::DownStrong);
}

EDGECASE_TEST(test_all_aerials_and_landing_lag) {
    auto run_air_attack = [](int8_t sx, int8_t sy) -> MoveId {
        GameState s = make_test_match(1);
        s.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_int(6)};
        s.fighters[0].facing = 1;
        s.fighters[0].grounded = 0;
        s.fighters[0].action_state = ActionState::Fall;
        FrameInputs atk{};
        atk.players[0].stick_x = sx;
        atk.players[0].stick_y = sy;
        atk.players[0].buttons = InputButton::Attack;
        step_frame(s, atk);
        EXPECT_EQ(s.fighters[0].action_state, ActionState::Attack);
        return static_cast<MoveId>(s.fighters[0].active_move_id);
    };

    EXPECT_EQ(run_air_attack(0, 0), MoveId::NeutralAir);
    EXPECT_EQ(run_air_attack(127, 0), MoveId::ForwardAir);
    EXPECT_EQ(run_air_attack(-127, 0), MoveId::BackAir);
    EXPECT_EQ(run_air_attack(0, 127), MoveId::UpAir);
    EXPECT_EQ(run_air_attack(0, -127), MoveId::DownAir);

    // Landing mid-aerial cancels into Landing for landing_lag_frames (14f for DownAir) then Idle
    GameState land = make_test_match(1);
    land.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_ratio(30, 100)};
    land.fighters[0].vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(-20, 100)};
    land.fighters[0].grounded = 0;
    land.fighters[0].action_state = ActionState::Fall;
    FrameInputs dair{};
    dair.players[0].stick_y = -127;
    dair.players[0].buttons = InputButton::Attack;
    step_frame(land, dair);
    EXPECT_EQ(land.fighters[0].active_move_id, static_cast<uint16_t>(MoveId::DownAir));

    for (int f = 0; f < 5 && land.fighters[0].grounded == 0u; ++f) {
        step_frame(land, FrameInputs{});
    }
    EXPECT_EQ(land.fighters[0].grounded, static_cast<uint8_t>(1));
    EXPECT_EQ(land.fighters[0].action_state, ActionState::Landing);

    const uint16_t lag = get_move_def(MoveId::DownAir).landing_lag_frames;
    for (uint16_t f = 0; f < lag; ++f) {
        step_frame(land, FrameInputs{});
    }
    EXPECT_EQ(land.fighters[0].action_state, ActionState::Idle);
}

EDGECASE_TEST(test_specials_projectiles_and_pool_exhaustion) {
    // NeutralSpecial spawns projectile on frame 12 moving along facing (+1)
    GameState s = make_test_match(1);
    s.fighters[0].pos = Vec2::zero();
    s.fighters[0].facing = 1;
    FrameInputs nb{};
    nb.players[0].buttons = InputButton::Special;
    step_frame(s, nb);
    EXPECT_EQ(s.fighters[0].active_move_id, static_cast<uint16_t>(MoveId::NeutralSpecial));

    bool spawned = false;
    Fixed32 first_x = Fixed32::zero();
    for (int f = 0; f < 20; ++f) {
        step_frame(s, FrameInputs{});
        if (!spawned && s.projectiles[0].active == 1u) {
            spawned = true;
            first_x = s.projectiles[0].pos.x;
        }
    }
    EXPECT_TRUE(spawned);
    EXPECT_TRUE(s.projectiles[0].pos.x > first_x);
    EXPECT_EQ(s.projectiles[0].owner, static_cast<int8_t>(0));

    // Advance until projectile expires / exits blast zone
    for (int f = 0; f < 100; ++f) {
        step_frame(s, FrameInputs{});
    }
    EXPECT_EQ(s.projectiles[0].active, static_cast<uint8_t>(0));

    // Review Focus #3: full 16-slot pool gracefully rejects 17th spawn without corrupting slots
    GameState full = make_test_match(1);
    full.fighters[0].pos = Vec2::zero();
    for (std::size_t p = 0; p < kMaxProjectiles; ++p) {
        full.projectiles[p].active = 1u;
        full.projectiles[p].owner = 0;
        full.projectiles[p].lifetime_frames = 50;
        full.projectiles[p].move_id = static_cast<uint16_t>(MoveId::NeutralSpecialProjectile);
        full.projectiles[p].pos = Vec2{Fixed32::zero(), Fixed32::from_int(5)};
        full.projectiles[p].vel = Vec2::zero();
    }
    step_frame(full, nb);
    for (int f = 0; f < 15; ++f) {
        step_frame(full, FrameInputs{});
    }
    for (std::size_t p = 0; p < kMaxProjectiles; ++p) {
        EXPECT_EQ(full.projectiles[p].active, static_cast<uint8_t>(1));
        EXPECT_EQ(full.projectiles[p].pos.y, Fixed32::from_int(5));
        EXPECT_EQ(full.projectiles[p].move_id, static_cast<uint16_t>(MoveId::NeutralSpecialProjectile));
    }

    // UpSpecial boosts upward on frame 4 and finishes in helpless Fall
    GameState upb = make_test_match(1);
    upb.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_int(5)};
    upb.fighters[0].grounded = 0;
    upb.fighters[0].action_state = ActionState::Fall;
    FrameInputs up_sp{};
    up_sp.players[0].stick_y = 127;
    up_sp.players[0].buttons = InputButton::Special;
    step_frame(upb, up_sp);
    EXPECT_EQ(upb.fighters[0].active_move_id, static_cast<uint16_t>(MoveId::UpSpecial));
    Fixed32 peak_y = upb.fighters[0].pos.y;
    for (int f = 0; f < 40; ++f) {
        step_frame(upb, FrameInputs{});
        if (upb.fighters[0].pos.y > peak_y) {
            peak_y = upb.fighters[0].pos.y;
        }
    }
    EXPECT_TRUE(peak_y > Fixed32::from_int(9));
    EXPECT_EQ(upb.fighters[0].helpless, static_cast<uint8_t>(1));
    EXPECT_EQ(upb.fighters[0].action_state, ActionState::Fall);

    // DownSpecial initiates and completes cleanly back to Idle (CounterRiposte whiff = 42f)
    GameState db = make_test_match(1);
    db.fighters[0].pos = Vec2::zero();
    FrameInputs down_sp{};
    down_sp.players[0].stick_y = -127;
    down_sp.players[0].buttons = InputButton::Special;
    step_frame(db, down_sp);
    EXPECT_EQ(db.fighters[0].active_move_id, static_cast<uint16_t>(MoveId::DownSpecial));
    for (int f = 0; f < 45; ++f) {
        step_frame(db, FrameInputs{});
    }
    EXPECT_EQ(db.fighters[0].action_state, ActionState::Idle);
}

EDGECASE_TEST(test_shield_drain_regen_roll_and_grab_input) {
    // Holding Shield drains shield_hp; releasing regenerates toward kShieldMaxHp
    GameState s = make_test_match(1);
    s.fighters[0].pos = Vec2::zero();
    FrameInputs hold_sh{};
    hold_sh.players[0].buttons = InputButton::Shield;
    for (int f = 0; f < 20; ++f) {
        step_frame(s, hold_sh);
    }
    EXPECT_EQ(s.fighters[0].action_state, ActionState::Shield);
    const Fixed32 drained_hp = s.fighters[0].shield_hp;
    EXPECT_TRUE(drained_hp < kShieldMaxHp);

    for (int f = 0; f < 40; ++f) {
        step_frame(s, FrameInputs{});
    }
    EXPECT_EQ(s.fighters[0].action_state, ActionState::Idle);
    EXPECT_TRUE(s.fighters[0].shield_hp > drained_hp);

    // Shield + horizontal tap triggers Roll with invulnerability and horizontal movement
    GameState roll = make_test_match(1);
    roll.fighters[0].pos = Vec2::zero();
    step_frame(roll, hold_sh);
    FrameInputs roll_in{};
    roll_in.players[0].buttons = InputButton::Shield;
    roll_in.players[0].stick_x = 127;
    step_frame(roll, roll_in);
    EXPECT_EQ(roll.fighters[0].action_state, ActionState::Roll);
    bool saw_invuln = false;
    for (int f = 0; f < 26; ++f) {
        step_frame(roll, FrameInputs{});
        if (roll.fighters[0].invuln_frames > 0u) {
            saw_invuln = true;
        }
    }
    EXPECT_TRUE(saw_invuln);
    EXPECT_TRUE(roll.fighters[0].pos.x > Fixed32::from_int(2));
    EXPECT_EQ(roll.fighters[0].action_state, ActionState::Idle);

    // Grab button OR (Shield + Attack) initiates Grab
    GameState g1 = make_test_match(1);
    g1.fighters[0].pos = Vec2::zero();
    FrameInputs grab_btn{};
    grab_btn.players[0].buttons = InputButton::Grab;
    step_frame(g1, grab_btn);
    EXPECT_EQ(g1.fighters[0].action_state, ActionState::Grab);
    EXPECT_EQ(g1.fighters[0].active_move_id, static_cast<uint16_t>(MoveId::Grab));

    GameState g2 = make_test_match(1);
    g2.fighters[0].pos = Vec2::zero();
    step_frame(g2, hold_sh);
    FrameInputs sh_atk{};
    sh_atk.players[0].buttons = static_cast<uint16_t>(InputButton::Shield | InputButton::Attack);
    step_frame(g2, sh_atk);
    EXPECT_EQ(g2.fighters[0].action_state, ActionState::Grab);
    EXPECT_EQ(g2.fighters[0].active_move_id, static_cast<uint16_t>(MoveId::Grab));
}

EDGECASE_TEST(test_knockback_crouch_cancel_hitlag_and_linear_decay) {
    // 1. Exact KB formula & hitstun check
    const Fixed32 kb = compute_knockback(
        Fixed32::from_int(100), Fixed32::from_int(16), Fixed32::one(),
        Fixed32::from_ratio(108, 100), Fixed32::from_int(32), Fixed32::one());
    // (((10 + 80) * 1.4 + 18) * 1.08 + 32) = (144 * 1.08 + 32) = 187.52
    // Q16.16 truncation of 1.4 and 1.08 accumulates ~0.0025 KB (~165 raw).
    EXPECT_NEAR_RAW(kb.raw, Fixed32::from_ratio(18752, 100).raw, 256);

    // 2. Crouch-cancel applies 0.67 ratio to KB and hitstun
    GameState idle_hit = make_test_match(2);
    GameState crouch_hit = make_test_match(2);
    idle_hit.fighters[0].pos = Vec2::zero();
    idle_hit.fighters[0].facing = 1;
    idle_hit.fighters[1].pos = Vec2{Fixed32::from_ratio(85, 100), Fixed32::zero()};
    idle_hit.fighters[1].facing = -1;
    idle_hit.fighters[1].damage = Fixed32::from_int(60);

    crouch_hit = idle_hit;
    crouch_hit.fighters[1].action_state = ActionState::Crouch;

    FrameInputs jab_in{};
    jab_in.players[0].buttons = InputButton::Attack;
    FrameInputs crouch_in = jab_in;
    crouch_in.players[1].stick_y = -127;

    step_frame(idle_hit, jab_in);
    step_frame(crouch_hit, crouch_in);
    for (int f = 0; f < 5; ++f) {
        FrameInputs hold_crouch{};
        hold_crouch.players[1].stick_y = -127;
        step_frame(idle_hit, FrameInputs{});
        step_frame(crouch_hit, hold_crouch);
        if (idle_hit.fighters[1].action_state == ActionState::Hitlag) {
            break;
        }
    }

    EXPECT_EQ(idle_hit.fighters[1].action_state, ActionState::Hitlag);
    EXPECT_EQ(crouch_hit.fighters[1].action_state, ActionState::Hitlag);
    // Jab d=4 -> hitlag = floor(4/3)+3 = 4
    EXPECT_EQ(idle_hit.fighters[1].hitlag_frames, static_cast<uint16_t>(4));
    EXPECT_EQ(idle_hit.fighters[0].hitlag_frames, static_cast<uint16_t>(4));
    EXPECT_TRUE(crouch_hit.fighters[1].hitstun_frames < idle_hit.fighters[1].hitstun_frames);
    EXPECT_TRUE(crouch_hit.fighters[1].knockback_vel.length() <
                idle_hit.fighters[1].knockback_vel.length());

    // 3. Hitlag freezes defender until expiry, then launches and decays linearly by kLaunchDecayPerFrame
    const Vec2 frozen_pos = idle_hit.fighters[1].pos;
    for (int f = 0; f < 3; ++f) {
        step_frame(idle_hit, FrameInputs{});
        EXPECT_EQ(idle_hit.fighters[1].pos, frozen_pos);
    }
    step_frame(idle_hit, FrameInputs{});  // 4th hitlag tick exits Hitlag -> Hitstun
    EXPECT_EQ(idle_hit.fighters[1].action_state, ActionState::Hitstun);
    const Fixed32 mag0 = idle_hit.fighters[1].knockback_vel.length();
    step_frame(idle_hit, FrameInputs{});
    const Fixed32 mag1 = idle_hit.fighters[1].knockback_vel.length();
    EXPECT_NEAR_RAW((mag0 - mag1).raw, kLaunchDecayPerFrame.raw, 4);
    for (int f = 0; f < 100; ++f) {
        step_frame(idle_hit, FrameInputs{});
    }
    EXPECT_EQ(idle_hit.fighters[1].knockback_vel, Vec2::zero());

    // 4. ForwardStrong at 110% from center KOs defender past blast_x_max
    GameState fko = make_test_match(2, 3);
    fko.fighters[0].pos = Vec2::zero();
    fko.fighters[0].facing = 1;
    fko.fighters[1].pos = Vec2{Fixed32::from_ratio(90, 100), Fixed32::zero()};
    fko.fighters[1].facing = -1;
    fko.fighters[1].damage = Fixed32::from_int(110);
    FrameInputs fstrong{};
    fstrong.players[0].stick_x = 127;
    fstrong.players[0].buttons = InputButton::Attack;
    step_frame(fko, fstrong);
    for (int f = 0; f < 160 && fko.fighters[1].stocks == 3u; ++f) {
        step_frame(fko, FrameInputs{});
    }
    EXPECT_EQ(fko.fighters[1].stocks, static_cast<uint8_t>(2));

    // 5. UpStrong at 135% KOs defender past blast_y_max
    GameState uko = make_test_match(2, 3);
    uko.fighters[0].pos = Vec2::zero();
    uko.fighters[0].facing = 1;
    uko.fighters[1].pos = Vec2{Fixed32::from_ratio(45, 100), Fixed32::zero()};
    uko.fighters[1].facing = -1;
    uko.fighters[1].damage = Fixed32::from_int(135);
    FrameInputs ustrong{};
    ustrong.players[0].stick_y = 127;
    ustrong.players[0].buttons = InputButton::Attack;
    step_frame(uko, ustrong);
    for (int f = 0; f < 160 && uko.fighters[1].stocks == 3u; ++f) {
        step_frame(uko, FrameInputs{});
    }
    EXPECT_EQ(uko.fighters[1].stocks, static_cast<uint8_t>(2));
}

EDGECASE_TEST(test_bone_hitboxes_backair_meteor_and_projectile_hit) {
    // 1. BackAir facing +1 launches defender behind attacker (-X)
    GameState ba = make_test_match(2);
    ba.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_int(2)};
    ba.fighters[0].facing = 1;
    ba.fighters[0].grounded = 0;
    ba.fighters[0].action_state = ActionState::Fall;
    ba.fighters[1].pos = Vec2{Fixed32::from_ratio(-90, 100), Fixed32::from_int(2)};
    ba.fighters[1].grounded = 0;
    ba.fighters[1].action_state = ActionState::Fall;
    ba.fighters[1].damage = Fixed32::from_int(40);

    FrameInputs bair{};
    bair.players[0].stick_x = -127;
    bair.players[0].buttons = InputButton::Attack;
    step_frame(ba, bair);
    for (int f = 0; f < 12 && ba.fighters[1].action_state != ActionState::Hitlag; ++f) {
        step_frame(ba, FrameInputs{});
    }
    EXPECT_EQ(ba.fighters[1].action_state, ActionState::Hitlag);
    EXPECT_TRUE(ba.fighters[1].knockback_vel.x < Fixed32::zero());

    // 2. Grounded DownAir meteor bounces grounded defender upward (+Y knockback, airborne)
    GameState da = make_test_match(2);
    da.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_ratio(18, 10)};
    da.fighters[0].facing = 1;
    da.fighters[0].grounded = 0;
    da.fighters[0].action_state = ActionState::Jump;
    da.fighters[0].vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(20, 100)};
    da.fighters[1].pos = Vec2::zero();
    da.fighters[1].grounded = 1;
    da.fighters[1].damage = Fixed32::from_int(50);

    FrameInputs dair{};
    dair.players[0].stick_y = -127;
    dair.players[0].buttons = InputButton::Attack;
    step_frame(da, dair);
    for (int f = 0; f < 16 && da.fighters[1].action_state != ActionState::Hitlag; ++f) {
        step_frame(da, FrameInputs{});
    }
    EXPECT_EQ(da.fighters[1].action_state, ActionState::Hitlag);
    EXPECT_TRUE(da.fighters[1].knockback_vel.y > Fixed32::zero());
    EXPECT_EQ(da.fighters[1].grounded, static_cast<uint8_t>(0));

    // 3. NeutralSpecial projectile hits opponent and deactivates; never hits its owner (Review Focus #3)
    GameState pr = make_test_match(2);
    pr.fighters[0].pos = Vec2{Fixed32::from_int(-4), Fixed32::zero()};
    pr.fighters[0].facing = 1;
    pr.fighters[1].pos = Vec2{Fixed32::from_int(2), Fixed32::zero()};
    pr.fighters[1].facing = -1;
    FrameInputs nb{};
    nb.players[0].buttons = InputButton::Special;
    step_frame(pr, nb);
    for (int f = 0; f < 40; ++f) {
        step_frame(pr, FrameInputs{});
    }
    EXPECT_EQ(pr.fighters[0].damage, Fixed32::zero());
    EXPECT_TRUE(pr.fighters[1].damage > Fixed32::zero());
    EXPECT_EQ(pr.projectiles[0].active, static_cast<uint8_t>(0));
}

EDGECASE_TEST(test_shield_block_shieldbreak_and_grab_beats_shield) {
    // 1. ForwardStrong vs Shield deals 0% damage, drains shield_hp, applies shieldstun & pushback
    GameState sh = make_test_match(2);
    sh.fighters[0].pos = Vec2::zero();
    sh.fighters[0].facing = 1;
    sh.fighters[1].pos = Vec2{Fixed32::from_ratio(90, 100), Fixed32::zero()};
    sh.fighters[1].facing = -1;
    sh.fighters[1].action_state = ActionState::Shield;
    sh.fighters[1].shield_hp = kShieldMaxHp;

    FrameInputs fstrong_and_sh{};
    fstrong_and_sh.players[0].stick_x = 127;
    fstrong_and_sh.players[0].buttons = InputButton::Attack;
    fstrong_and_sh.players[1].buttons = InputButton::Shield;
    step_frame(sh, fstrong_and_sh);

    FrameInputs hold_sh{};
    hold_sh.players[1].buttons = InputButton::Shield;
    for (int f = 0; f < 16 && sh.fighters[1].shieldstun_frames == 0u; ++f) {
        step_frame(sh, hold_sh);
    }
    EXPECT_EQ(sh.fighters[1].damage, Fixed32::zero());
    EXPECT_TRUE(sh.fighters[1].shield_hp < kShieldMaxHp - Fixed32::from_int(10));
    EXPECT_TRUE(sh.fighters[1].shieldstun_frames > 0u);
    EXPECT_TRUE(sh.fighters[1].vel.x > Fixed32::zero());

    // 2. Low shield_hp hit breaks shield -> ShieldBreak
    GameState brk = make_test_match(2);
    brk.fighters[0].pos = Vec2::zero();
    brk.fighters[0].facing = 1;
    brk.fighters[1].pos = Vec2{Fixed32::from_ratio(90, 100), Fixed32::zero()};
    brk.fighters[1].facing = -1;
    brk.fighters[1].action_state = ActionState::Shield;
    brk.fighters[1].shield_hp = Fixed32::from_int(10);
    step_frame(brk, fstrong_and_sh);
    for (int f = 0; f < 16 && brk.fighters[1].action_state != ActionState::ShieldBreak; ++f) {
        step_frame(brk, hold_sh);
    }
    EXPECT_EQ(brk.fighters[1].action_state, ActionState::ShieldBreak);

    // 3. Grab beats Shield -> GrabHold/Grabbed -> ForwardThrow & BackThrow launch opposite ways
    GameState gr = make_test_match(2);
    gr.fighters[0].pos = Vec2::zero();
    gr.fighters[0].facing = 1;
    gr.fighters[1].pos = Vec2{Fixed32::from_ratio(85, 100), Fixed32::zero()};
    gr.fighters[1].facing = -1;
    gr.fighters[1].action_state = ActionState::Shield;
    FrameInputs grab_in{};
    grab_in.players[0].buttons = InputButton::Grab;
    grab_in.players[1].buttons = InputButton::Shield;
    step_frame(gr, grab_in);
    for (int f = 0; f < 10 && gr.fighters[0].action_state != ActionState::GrabHold; ++f) {
        step_frame(gr, hold_sh);
    }
    EXPECT_EQ(gr.fighters[0].action_state, ActionState::GrabHold);
    EXPECT_EQ(gr.fighters[1].action_state, ActionState::Grabbed);
    EXPECT_EQ(gr.fighters[0].grab_partner, static_cast<int8_t>(1));
    EXPECT_EQ(gr.fighters[1].grab_partner, static_cast<int8_t>(0));

    // ForwardThrow launches +X and clears grab_partner
    {
        GameState ft = gr;
        FrameInputs fth{};
        fth.players[0].stick_x = 127;
        step_frame(ft, fth);
        for (int f = 0; f < 12; ++f) {
            step_frame(ft, FrameInputs{});
        }
        EXPECT_TRUE(ft.fighters[1].damage > Fixed32::zero());
        EXPECT_TRUE(ft.fighters[1].knockback_vel.x > Fixed32::zero());
        EXPECT_EQ(ft.fighters[0].grab_partner, static_cast<int8_t>(-1));
        EXPECT_EQ(ft.fighters[1].grab_partner, static_cast<int8_t>(-1));
    }

    // BackThrow launches -X and clears grab_partner
    {
        GameState bt = gr;
        FrameInputs bth{};
        bth.players[0].stick_x = -127;
        step_frame(bt, bth);
        for (int f = 0; f < 12; ++f) {
            step_frame(bt, FrameInputs{});
        }
        EXPECT_TRUE(bt.fighters[1].damage > Fixed32::zero());
        EXPECT_TRUE(bt.fighters[1].knockback_vel.x < Fixed32::zero());
        EXPECT_EQ(bt.fighters[0].grab_partner, static_cast<int8_t>(-1));
        EXPECT_EQ(bt.fighters[1].grab_partner, static_cast<int8_t>(-1));
    }

    // Review Focus #1: Third fighter P2 hitting holder P0 releases victim P1 cleanly
    {
        GameState ffa = make_test_match(3);
        ffa.fighters[0] = gr.fighters[0];
        ffa.fighters[1] = gr.fighters[1];
        ffa.fighters[2].pos = Vec2{Fixed32::from_ratio(-85, 100), Fixed32::zero()};
        ffa.fighters[2].facing = 1;
        FrameInputs p2_jab{};
        p2_jab.players[2].buttons = InputButton::Attack;
        step_frame(ffa, p2_jab);
        for (int f = 0; f < 6; ++f) {
            step_frame(ffa, FrameInputs{});
        }
        EXPECT_EQ(ffa.fighters[0].grab_partner, static_cast<int8_t>(-1));
        EXPECT_EQ(ffa.fighters[1].grab_partner, static_cast<int8_t>(-1));
        EXPECT_TRUE(ffa.fighters[1].action_state != ActionState::Grabbed);
    }
}

EDGECASE_TEST(test_hit_once_mask_and_simultaneous_trade_symmetry) {
    // Review Focus #2: multi-frame ForwardStrong hits P1 once, while still hitting P2 on a later active frame
    GameState mask_s = make_test_match(3);
    mask_s.fighters[0].pos = Vec2::zero();
    mask_s.fighters[0].facing = 1;
    mask_s.fighters[1].pos = Vec2{Fixed32::from_ratio(85, 100), Fixed32::zero()};
    mask_s.fighters[2].pos = Vec2{Fixed32::from_int(5), Fixed32::zero()};

    FrameInputs fstrong{};
    fstrong.players[0].stick_x = 127;
    fstrong.players[0].buttons = InputButton::Attack;
    step_frame(mask_s, fstrong);

    // Step until P1 is hit on active frame 11
    for (int f = 0; f < 15 && mask_s.fighters[1].damage == Fixed32::zero(); ++f) {
        step_frame(mask_s, FrameInputs{});
    }
    const Fixed32 dmg_p1 = mask_s.fighters[1].damage;
    EXPECT_EQ(dmg_p1, Fixed32::from_int(16));

    // Wait out attacker hitlag, keep P1 inside hitbox range and move P2 into range for remaining active frames
    for (int f = 0; f < 10; ++f) {
        mask_s.fighters[1].pos = Vec2{Fixed32::from_ratio(85, 100), Fixed32::zero()};
        mask_s.fighters[1].invuln_frames = 0;
        if (mask_s.fighters[0].hitlag_frames == 0u) {
            mask_s.fighters[2].pos = Vec2{Fixed32::from_ratio(90, 100), Fixed32::zero()};
        }
        step_frame(mask_s, FrameInputs{});
    }
    EXPECT_EQ(mask_s.fighters[1].damage, dmg_p1);  // Never double-hit!
    EXPECT_EQ(mask_s.fighters[2].damage, Fixed32::from_int(16));  // Third fighter still hit!

    // Review Focus #2: Same-frame simultaneous trade hits BOTH P0 and P1 symmetrically
    GameState trade = make_test_match(2);
    trade.fighters[0].pos = Vec2{Fixed32::from_ratio(-45, 100), Fixed32::zero()};
    trade.fighters[0].facing = 1;
    trade.fighters[1].pos = Vec2{Fixed32::from_ratio(45, 100), Fixed32::zero()};
    trade.fighters[1].facing = -1;

    FrameInputs both_jab{};
    both_jab.players[0].buttons = InputButton::Attack;
    both_jab.players[1].buttons = InputButton::Attack;
    step_frame(trade, both_jab);
    for (int f = 0; f < 6 && trade.fighters[0].damage == Fixed32::zero(); ++f) {
        step_frame(trade, FrameInputs{});
    }
    EXPECT_EQ(trade.fighters[0].damage, Fixed32::from_int(4));
    EXPECT_EQ(trade.fighters[1].damage, Fixed32::from_int(4));
    EXPECT_EQ(trade.fighters[0].hitlag_frames, trade.fighters[1].hitlag_frames);
    EXPECT_EQ(trade.fighters[0].knockback_vel.x, -trade.fighters[1].knockback_vel.x);
    EXPECT_EQ(trade.fighters[0].knockback_vel.y, trade.fighters[1].knockback_vel.y);
}

EDGECASE_TEST(test_six_player_combat_determinism_and_frame_budget) {
    GameState sim_a = make_test_match(6, 4);
    GameState sim_b = make_test_match(6, 4);
    EXPECT_EQ(checksum(sim_a), checksum(sim_b));

    const KeyboardBinding kb_bind = default_keyboard_p1_binding();
    const GamepadBinding gp_bind = default_gamepad_binding();

    constexpr int kFrames = 600;
    bool combat_occurred = false;

    const auto t0 = std::chrono::steady_clock::now();
    for (int f = 0; f < kFrames; ++f) {
        FrameInputs in{};

        // P0 driven by Keyboard mapper
        KeyboardState kb{};
        kb.set(KeyCode::D, (f % 40) < 25);
        kb.set(KeyCode::A, (f % 40) >= 25);
        kb.set(KeyCode::J, (f % 11) == 0);
        kb.set(KeyCode::K, (f % 29) == 0);
        kb.set(KeyCode::Space, (f % 37) == 0);
        in.players[0] = map_keyboard_to_input(kb, kb_bind);

        // P1 driven by Gamepad mapper
        GamepadState gp{};
        gp.left_stick_x = ((f % 46) < 23) ? static_cast<int16_t>(-28000) : static_cast<int16_t>(28000);
        gp.left_stick_y = ((f % 31) == 0) ? static_cast<int16_t>(30000) : static_cast<int16_t>(0);
        if ((f % 13) == 0) {
            gp.buttons = static_cast<uint16_t>(gp.buttons | gamepad_bit(GamepadButton::South));
        }
        if ((f % 31) == 0) {
            gp.buttons = static_cast<uint16_t>(gp.buttons | gamepad_bit(GamepadButton::East));
        }
        if ((f % 23) < 4) {
            gp.buttons = static_cast<uint16_t>(gp.buttons | gamepad_bit(GamepadButton::RightShoulder));
        }
        in.players[1] = map_gamepad_to_input(gp, gp_bind);

        // P2..P4 deterministic combat inputs (attacks, specials, grabs, jumps)
        for (std::size_t p = 2; p <= 4; ++p) {
            PlayerInput& pi = in.players[p];
            const bool go_left = (sim_a.fighters[p].pos.x > Fixed32::zero());
            pi.stick_x = go_left ? static_cast<int8_t>(-127) : static_cast<int8_t>(127);
            if (((f + static_cast<int>(p) * 5) % 17) == 0) {
                pi.buttons = static_cast<uint16_t>(pi.buttons | InputButton::Attack);
            }
            if (((f + static_cast<int>(p) * 7) % 33) == 0) {
                pi.stick_y = 127;
                pi.buttons = static_cast<uint16_t>(pi.buttons | InputButton::Special);
            }
            if (((f + static_cast<int>(p) * 3) % 41) == 0) {
                pi.buttons = static_cast<uint16_t>(pi.buttons | InputButton::Grab);
            }
            if (((f + static_cast<int>(p) * 11) % 27) == 0) {
                pi.buttons = static_cast<uint16_t>(pi.buttons | InputButton::Jump);
            }
        }

        // P5 stays neutral (single-player training dummy pattern)
        in.players[5] = PlayerInput{};

        step_frame(sim_a, in);
        step_frame(sim_b, in);
        EXPECT_EQ(checksum(sim_a), checksum(sim_b));

        for (std::size_t p = 0; p < kMaxPlayers; ++p) {
            const FighterState& fa = sim_a.fighters[p];
            if (fa.damage > Fixed32::zero() || fa.stocks < 4u) {
                combat_occurred = true;
            }
            // Invariant: grab_partner is always reciprocated and in bounds.
            if (fa.grab_partner >= 0) {
                EXPECT_TRUE(static_cast<std::size_t>(fa.grab_partner) < kMaxPlayers);
                EXPECT_EQ(sim_a.fighters[static_cast<std::size_t>(fa.grab_partner)].grab_partner,
                          static_cast<int8_t>(p));
            }
        }
        // Invariant: ledge_occupant always matches fighter.grabbed_ledge.
        for (std::size_t l = 0; l < kMaxLedges; ++l) {
            const int8_t occ = sim_a.stage.ledge_occupant[l];
            if (occ >= 0) {
                EXPECT_TRUE(static_cast<std::size_t>(occ) < kMaxPlayers);
                EXPECT_EQ(sim_a.fighters[static_cast<std::size_t>(occ)].grabbed_ledge,
                          static_cast<int8_t>(l));
            }
        }
        // Reverse invariants: grabbed_ledge -> ledge_occupant, inactive -> clean links.
        for (std::size_t p = 0; p < kMaxPlayers; ++p) {
            const FighterState& fa = sim_a.fighters[p];
            if (fa.grabbed_ledge >= 0) {
                EXPECT_TRUE(static_cast<std::size_t>(fa.grabbed_ledge) < kMaxLedges);
                EXPECT_EQ(sim_a.stage.ledge_occupant[static_cast<std::size_t>(fa.grabbed_ledge)],
                          static_cast<int8_t>(p));
            }
            if (fa.active == 0u) {
                EXPECT_EQ(fa.grab_partner, static_cast<int8_t>(-1));
                EXPECT_EQ(fa.grabbed_ledge, static_cast<int8_t>(-1));
            }
        }
    }
    const auto t1 = std::chrono::steady_clock::now();
    const auto elapsed_us =
        std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count();
    const long long avg_us_per_frame = elapsed_us / (kFrames * 2);
    std::printf("  [perf] 6-player active combat avg = %lld us/frame (budget < 1000 us)\n",
                avg_us_per_frame);

    EXPECT_TRUE(combat_occurred);
    EXPECT_EQ(sim_a.frame, static_cast<uint32_t>(kFrames));
#ifdef NDEBUG
    EXPECT_TRUE(avg_us_per_frame < 1000);
#endif
}

EDGECASE_TEST(test_review_fixes_asymmetric_trade_stage_clip_and_edge_cases) {
    // Fix #1: Asymmetric same-frame trade (Jab hl=4 vs ForwardStrong hl=8) must be slot-order independent.
    auto run_asym_trade = [](bool strong_in_slot_0) -> std::array<uint16_t, 2> {
        GameState s = make_test_match(2);
        const std::size_t strong_slot = strong_in_slot_0 ? 0u : 1u;
        const std::size_t jab_slot = strong_in_slot_0 ? 1u : 0u;
        s.fighters[strong_slot].pos = Vec2{Fixed32::from_ratio(-45, 100), Fixed32::zero()};
        s.fighters[strong_slot].facing = 1;
        s.fighters[jab_slot].pos = Vec2{Fixed32::from_ratio(45, 100), Fixed32::zero()};
        s.fighters[jab_slot].facing = -1;

        // ForwardStrong activates on frame 11; Jab activates on frame 3.
        // Start ForwardStrong on tick 0, then start Jab 8 ticks later so both connect on the exact same tick!
        FrameInputs f0{};
        f0.players[strong_slot].stick_x = 127;
        f0.players[strong_slot].buttons = InputButton::Attack;
        step_frame(s, f0);
        for (int f = 1; f < 8; ++f) {
            step_frame(s, FrameInputs{});
        }
        FrameInputs f8{};
        f8.players[jab_slot].buttons = InputButton::Attack;
        step_frame(s, f8);
        for (int f = 0; f < 5 && s.fighters[jab_slot].damage == Fixed32::zero(); ++f) {
            step_frame(s, FrameInputs{});
        }
        EXPECT_EQ(s.fighters[jab_slot].damage, Fixed32::from_int(16));
        EXPECT_EQ(s.fighters[strong_slot].damage, Fixed32::from_int(4));
        return {s.fighters[strong_slot].hitlag_frames, s.fighters[jab_slot].hitlag_frames};
    };
    const auto order_ab = run_asym_trade(true);
    const auto order_ba = run_asym_trade(false);
    EXPECT_EQ(order_ab[0], static_cast<uint16_t>(8));
    EXPECT_EQ(order_ab[1], static_cast<uint16_t>(8));
    EXPECT_EQ(order_ba[0], order_ab[0]);
    EXPECT_EQ(order_ba[1], order_ab[1]);

    // Fix #2: Walking/drifting off right edge into (14.0, 14.4) and drifting inward cannot clip inside stage.
    GameState clip = make_test_match(1);
    const CharacterDef& base = get_character_def(CharacterId::Base);
    const StageDef& arena = get_stage_def(StageId::Arena);
    const Fixed32 right_wall = arena.floor_x_max + base.ecb_half_width;
    clip.fighters[0].pos = Vec2{Fixed32::from_ratio(142, 10), Fixed32::from_ratio(-10, 100)};
    clip.fighters[0].vel = Vec2{Fixed32::from_ratio(-20, 100), Fixed32::from_ratio(-20, 100)};
    clip.fighters[0].grounded = 0;
    clip.fighters[0].action_state = ActionState::Fall;
    for (int f = 0; f < 10; ++f) {
        FrameInputs left{};
        left.players[0].stick_x = -127;
        step_frame(clip, left);
        if (clip.fighters[0].pos.y < arena.floor_y &&
            (clip.fighters[0].pos.y + base.ecb_height) > arena.bottom_y) {
            EXPECT_TRUE(clip.fighters[0].pos.x >= right_wall);
        }
    }

    // Fix #3: Sliding off a platform edge during Landing immediately drops to Fall with gravity (no floating).
    GameState slide = make_test_match(1);
    slide.fighters[0].pos = Vec2{Fixed32::from_ratio(-41, 10), Fixed32::from_int(4)};
    slide.fighters[0].vel = Vec2{Fixed32::from_ratio(22, 100), Fixed32::zero()};
    slide.fighters[0].grounded = 1;
    slide.fighters[0].action_state = ActionState::Landing;
    slide.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::DownAir);
    step_frame(slide, FrameInputs{});
    EXPECT_EQ(slide.fighters[0].grounded, static_cast<uint8_t>(0));
    EXPECT_EQ(slide.fighters[0].action_state, ActionState::Fall);
    step_frame(slide, FrameInputs{});
    EXPECT_TRUE(slide.fighters[0].pos.y < Fixed32::from_int(4));

    // Fix #4: Releasing a grabbed victim pinned off-stage immediately sets grounded = 0 and Fall.
    GameState off_grab = make_test_match(2);
    off_grab.fighters[0].pos = Vec2{Fixed32::from_ratio(138, 10), Fixed32::zero()};
    off_grab.fighters[0].facing = 1;
    off_grab.fighters[0].grounded = 1;
    off_grab.fighters[0].action_state = ActionState::GrabHold;
    off_grab.fighters[0].grab_partner = 1;
    off_grab.fighters[0].grab_timer = 30;
    off_grab.fighters[1].pos = Vec2{Fixed32::from_ratio(1465, 100), Fixed32::zero()};
    off_grab.fighters[1].grounded = 1;
    off_grab.fighters[1].action_state = ActionState::Grabbed;
    off_grab.fighters[1].grab_partner = 0;
    release_grab_pair(off_grab, 0u);
    EXPECT_EQ(off_grab.fighters[1].grounded, static_cast<uint8_t>(0));
    EXPECT_EQ(off_grab.fighters[1].action_state, ActionState::Fall);

    // Fix #5: Diagonal downward sweep across left platform corner uses crossing X rather than endpoint X.
    GameState diag = make_test_match(1);
    // Start at (-4.1, 4.1) moving (+0.3, -0.3) -> crosses y=4.0 at x=-4.0 (on platform [-10, -4]),
    // even though endpoint is (-3.8, 3.8) (past x_max = -4.0)!
    diag.fighters[0].pos = Vec2{Fixed32::from_ratio(-41, 10), Fixed32::from_ratio(41, 10)};
    diag.fighters[0].vel = Vec2{Fixed32::from_ratio(30, 100), Fixed32::from_ratio(-30, 100)};
    diag.fighters[0].grounded = 0;
    diag.fighters[0].action_state = ActionState::Fall;
    step_frame(diag, FrameInputs{});
    EXPECT_EQ(diag.fighters[0].grounded, static_cast<uint8_t>(1));
    EXPECT_EQ(diag.fighters[0].pos.y, Fixed32::from_int(4));

    // Fix #6: Right ledge (index 1, facing -1), hit clearing ledge_occupant, and KO clearing grab_partner.
    GameState rl = make_test_match(2);
    rl.fighters[0].pos = Vec2{Fixed32::from_ratio(145, 10), Fixed32::from_ratio(-12, 10)};
    rl.fighters[0].vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(-1, 10)};
    rl.fighters[0].facing = -1;
    rl.fighters[0].grounded = 0;
    rl.fighters[0].action_state = ActionState::Fall;
    step_frame(rl, FrameInputs{});
    EXPECT_EQ(rl.fighters[0].action_state, ActionState::LedgeHang);
    EXPECT_EQ(rl.fighters[0].grabbed_ledge, static_cast<int8_t>(1));
    EXPECT_EQ(rl.stage.ledge_occupant[1], static_cast<int8_t>(0));
    EXPECT_EQ(rl.fighters[0].facing, static_cast<int8_t>(-1));

    // Striking a vulnerable LedgeHang fighter clears stage.ledge_occupant cleanly.
    rl.fighters[0].invuln_frames = 0;
    rl.fighters[1].pos = Vec2{Fixed32::from_ratio(134, 10), Fixed32::zero()};
    rl.fighters[1].facing = 1;
    FrameInputs ledge_hit{};
    ledge_hit.players[1].stick_y = -127;
    ledge_hit.players[1].buttons = InputButton::Attack;  // DownStrong hits near ledge
    step_frame(rl, ledge_hit);
    for (int f = 0; f < 14 && rl.stage.ledge_occupant[1] != -1; ++f) {
        step_frame(rl, FrameInputs{});
    }
    EXPECT_EQ(rl.stage.ledge_occupant[1], static_cast<int8_t>(-1));
    EXPECT_EQ(rl.fighters[0].grabbed_ledge, static_cast<int8_t>(-1));

    // KO'ing a fighter in GrabHold clears partner's grab_partner and releases them cleanly.
    GameState ko_grab = make_test_match(2, 3);
    ko_grab.fighters[0].pos = Vec2{get_stage_def(StageId::Arena).blast_x_max + Fixed32::from_int(3), Fixed32::zero()};
    ko_grab.fighters[0].action_state = ActionState::GrabHold;
    ko_grab.fighters[0].grab_partner = 1;
    ko_grab.fighters[0].grab_timer = 50;
    ko_grab.fighters[1].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
    ko_grab.fighters[1].action_state = ActionState::Grabbed;
    ko_grab.fighters[1].grab_partner = 0;
    step_blast_zones(ko_grab);
    EXPECT_EQ(ko_grab.fighters[0].grab_partner, static_cast<int8_t>(-1));
    EXPECT_EQ(ko_grab.fighters[1].grab_partner, static_cast<int8_t>(-1));
    EXPECT_TRUE(ko_grab.fighters[1].action_state != ActionState::Grabbed);

    // Non-trade left/right knockback mirror symmetry (facing +1 vs facing -1).
    auto run_single_fstrong = [](int8_t dir) -> Vec2 {
        GameState s = make_test_match(2);
        s.fighters[0].pos = Vec2::zero();
        s.fighters[0].facing = dir;
        s.fighters[1].pos = Vec2{Fixed32::from_ratio(90, 100) * Fixed32::from_int(dir), Fixed32::zero()};
        s.fighters[1].damage = Fixed32::from_int(50);
        FrameInputs in{};
        in.players[0].stick_x = static_cast<int8_t>(127 * dir);
        in.players[0].buttons = InputButton::Attack;
        step_frame(s, in);
        for (int f = 0; f < 16 && s.fighters[1].action_state != ActionState::Hitlag; ++f) {
            step_frame(s, FrameInputs{});
        }
        return s.fighters[1].knockback_vel;
    };
    const Vec2 kb_r = run_single_fstrong(1);
    const Vec2 kb_l = run_single_fstrong(-1);
    EXPECT_TRUE(kb_r.x > Fixed32::zero());
    EXPECT_EQ(kb_l.x, -kb_r.x);
    EXPECT_EQ(kb_l.y, kb_r.y);
}

EDGECASE_TEST(test_modernized_platform_mechanics_air_dodge_spot_dodge_oos_throws_lcancel_tech) {
    // 1. Directional Air Dodge + Wavedash (Review Focus #2)
    {
        GameState s = make_test_match(1);
        s.fighters[0].pos = Vec2::zero();
        s.fighters[0].facing = 1;
        FrameInputs jmp{};
        jmp.players[0].buttons = InputButton::Jump;
        step_frame(s, jmp);
        // Wait through 4f jumpsquat until airborne Jump frame
        for (int f = 0; f < 5 && s.fighters[0].action_state != ActionState::Jump; ++f) {
            step_frame(s, FrameInputs{});
        }
        EXPECT_EQ(s.fighters[0].action_state, ActionState::Jump);

        // Press Shield + shallow down-right diagonal (low-angle wavedash vector)
        FrameInputs wd{};
        wd.players[0].stick_x = 120;
        wd.players[0].stick_y = -45;
        wd.players[0].buttons = InputButton::Shield;
        step_frame(s, wd);
        EXPECT_EQ(s.fighters[0].action_state, ActionState::AirDodge);

        bool saw_landing = false;
        Fixed32 landing_x = Fixed32::zero();
        for (int f = 0; f < 16; ++f) {
            step_frame(s, FrameInputs{});
            EXPECT_TRUE(s.fighters[0].pos.y >= Fixed32::zero());  // Never clips below floor
            if (!saw_landing && s.fighters[0].action_state == ActionState::Landing) {
                saw_landing = true;
                landing_x = s.fighters[0].pos.x;
            }
        }
        EXPECT_TRUE(saw_landing);
        EXPECT_TRUE(s.fighters[0].pos.x > landing_x + Fixed32::from_ratio(15, 100));  // Slid across deck!

        // Midair AirDodge completion: helpless when air_dodge_helpless=1, free when 0
        auto run_midair_airdodge = [](uint8_t helpless_flag) -> FighterState {
            SimRules r = SimRules::defaults();
            r.physics.air_dodge_helpless = helpless_flag;
            GameState m = make_test_match(1);
            m.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_int(12)};
            m.fighters[0].grounded = 0u;
            m.fighters[0].action_state = ActionState::Fall;
            FrameInputs ad{};
            ad.players[0].stick_x = 127;
            ad.players[0].buttons = InputButton::Shield;
            step_frame(m, ad, r);
            EXPECT_EQ(m.fighters[0].action_state, ActionState::AirDodge);
            bool saw_invuln = false;
            for (int f = 0; f < 28; ++f) {
                step_frame(m, FrameInputs{}, r);
                if (m.fighters[0].invuln_frames > 0u) {
                    saw_invuln = true;
                }
            }
            EXPECT_TRUE(saw_invuln);
            return m.fighters[0];
        };
        EXPECT_EQ(run_midair_airdodge(1u).helpless, static_cast<uint8_t>(1));
        EXPECT_EQ(run_midair_airdodge(0u).helpless, static_cast<uint8_t>(0));
    }

    // 2. Spot Dodge (Shield + Down tap)
    {
        GameState s = make_test_match(1);
        s.fighters[0].pos = Vec2::zero();
        FrameInputs sh{};
        sh.players[0].buttons = InputButton::Shield;
        step_frame(s, sh);
        EXPECT_EQ(s.fighters[0].action_state, ActionState::Shield);

        FrameInputs spot = sh;
        spot.players[0].stick_y = -127;
        step_frame(s, spot);
        EXPECT_EQ(s.fighters[0].action_state, ActionState::SpotDodge);
        bool saw_invuln = false;
        for (int f = 0; f < 22; ++f) {
            step_frame(s, FrameInputs{});
            if (s.fighters[0].invuln_frames > 0u) {
                saw_invuln = true;
            }
        }
        EXPECT_TRUE(saw_invuln);
        EXPECT_EQ(s.fighters[0].action_state, ActionState::Idle);
    }

    // 3. Jump Out of Shield
    {
        GameState s = make_test_match(1);
        s.fighters[0].pos = Vec2::zero();
        FrameInputs sh{};
        sh.players[0].buttons = InputButton::Shield;
        step_frame(s, sh);
        EXPECT_EQ(s.fighters[0].action_state, ActionState::Shield);

        FrameInputs oos = sh;
        oos.players[0].buttons = static_cast<uint16_t>(InputButton::Shield | InputButton::Jump);
        step_frame(s, oos);
        EXPECT_EQ(s.fighters[0].action_state, ActionState::Jumpsquat);
    }

    // 4. Side Special & Dash Attack
    {
        GameState s = make_test_match(1);
        s.fighters[0].pos = Vec2::zero();
        FrameInputs sb{};
        sb.players[0].stick_x = 127;
        sb.players[0].buttons = InputButton::Special;
        step_frame(s, sb);
        EXPECT_EQ(s.fighters[0].active_move_id, static_cast<uint16_t>(MoveId::SideSpecial));

        GameState da = make_test_match(1);
        da.fighters[0].pos = Vec2::zero();
        FrameInputs run_in{};
        run_in.players[0].stick_x = 127;
        for (int f = 0; f < 4; ++f) {
            step_frame(da, run_in);
        }
        EXPECT_EQ(da.fighters[0].action_state, ActionState::Run);
        run_in.players[0].buttons = InputButton::Attack;
        step_frame(da, run_in);
        EXPECT_EQ(da.fighters[0].active_move_id, static_cast<uint16_t>(MoveId::DashAttack));
    }

    // 5. Up Throw & Down Throw
    {
        auto run_throw = [](int8_t sy) -> GameState {
            GameState s = make_test_match(2);
            s.fighters[0].pos = Vec2::zero();
            s.fighters[0].facing = 1;
            s.fighters[0].action_state = ActionState::GrabHold;
            s.fighters[0].grab_partner = 1;
            s.fighters[0].grab_timer = 60;
            s.fighters[1].pos = Vec2{Fixed32::from_ratio(85, 100), Fixed32::zero()};
            s.fighters[1].action_state = ActionState::Grabbed;
            s.fighters[1].grab_partner = 0;

            FrameInputs dir{};
            dir.players[0].stick_y = sy;
            step_frame(s, dir);
            for (int f = 0; f < 14; ++f) {
                step_frame(s, FrameInputs{});
            }
            return s;
        };
        const GameState ut = run_throw(127);
        EXPECT_TRUE(ut.fighters[1].damage > Fixed32::zero());
        EXPECT_TRUE(ut.fighters[1].knockback_vel.y > Fixed32::from_ratio(15, 100));

        const GameState dt = run_throw(-127);
        EXPECT_TRUE(dt.fighters[1].damage > Fixed32::zero());
        EXPECT_TRUE(dt.fighters[1].knockback_vel.y > Fixed32::zero());
    }

    // 6. L-Cancel / Z-Cancel (fresh Shield tap halves aerial landing lag; continuous hold does NOT)
    {
        auto measure_dair_landing_lag = [](bool fresh_tap, bool continuous_hold, uint8_t enabled) -> int {
            SimRules r = SimRules::defaults();
            r.physics.l_cancel_enabled = enabled;
            GameState s = make_test_match(1);
            s.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_ratio(14, 10)};
            s.fighters[0].vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(-25, 100)};
            s.fighters[0].grounded = 0u;
            s.fighters[0].action_state = ActionState::Attack;
            s.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::DownAir);
            s.fighters[0].state_frame = 2u;
            if (continuous_hold) {
                s.fighters[0].prev_input.buttons = InputButton::Shield;
            }

            int landing_frames = 0;
            bool landed = false;
            for (int f = 0; f < 40; ++f) {
                FrameInputs in{};
                if (fresh_tap && f == 2) {
                    in.players[0].buttons = InputButton::Shield;
                } else if (continuous_hold) {
                    in.players[0].buttons = InputButton::Shield;
                }
                step_frame(s, in, r);
                if (s.fighters[0].action_state == ActionState::Landing) {
                    landed = true;
                    ++landing_frames;
                } else if (landed) {
                    break;
                }
            }
            EXPECT_TRUE(landed);
            return landing_frames;
        };

        const int normal_lag = measure_dair_landing_lag(false, false, 1u);
        const int lcancel_lag = measure_dair_landing_lag(true, false, 1u);
        const int held_lag = measure_dair_landing_lag(false, true, 1u);
        const int disabled_lag = measure_dair_landing_lag(true, false, 0u);
        EXPECT_TRUE(normal_lag >= 12);
        EXPECT_TRUE(lcancel_lag <= (normal_lag / 2) + 1);
        EXPECT_EQ(held_lag, normal_lag);
        EXPECT_EQ(disabled_lag, normal_lag);
    }

    // 7. Ground Teching (cancels hitstun bounce with fresh Shield tap -> Landing or Roll + invuln)
    {
        auto run_hitstun_floor_impact = [](bool tap_tech, int8_t roll_sx) -> FighterState {
            GameState s = make_test_match(1);
            s.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_ratio(12, 10)};
            s.fighters[0].grounded = 0u;
            s.fighters[0].action_state = ActionState::Hitstun;
            s.fighters[0].hitstun_frames = 30u;
            s.fighters[0].knockback_vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(-50, 100)};
            for (int f = 0; f < 6; ++f) {
                FrameInputs in{};
                in.players[0].stick_x = roll_sx;
                if (tap_tech && f == 1) {
                    in.players[0].buttons = InputButton::Shield;
                }
                step_frame(s, in);
                if (s.fighters[0].grounded != 0u || s.fighters[0].knockback_vel.y > Fixed32::zero()) {
                    break;
                }
            }
            return s.fighters[0];
        };

        const FighterState bounced = run_hitstun_floor_impact(false, 0);
        EXPECT_TRUE(bounced.knockback_vel.y > Fixed32::zero());
        EXPECT_EQ(bounced.action_state, ActionState::Hitstun);

        const FighterState tech_stand = run_hitstun_floor_impact(true, 0);
        EXPECT_EQ(tech_stand.action_state, ActionState::Landing);
        EXPECT_EQ(tech_stand.hitstun_frames, static_cast<uint16_t>(0));
        EXPECT_EQ(tech_stand.knockback_vel, Vec2::zero());
        EXPECT_TRUE(tech_stand.invuln_frames >= 12u);

        const FighterState tech_roll = run_hitstun_floor_impact(true, 127);
        EXPECT_EQ(tech_roll.action_state, ActionState::Roll);
        EXPECT_EQ(tech_roll.hitstun_frames, static_cast<uint16_t>(0));
        EXPECT_TRUE(tech_roll.invuln_frames >= 12u);
    }
}

EDGECASE_TEST(test_review_fixes_tech_stand_lag_wavedash_invuln_and_tech_lockout) {
    // Review Fix (Important #1): Neutral Tech-Stand lasts 10 frames (not 4 frames),
    // preventing 10 actionable invulnerable frames.
    {
        GameState s = make_test_match(1);
        s.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_ratio(12, 10)};
        s.fighters[0].grounded = 0u;
        s.fighters[0].action_state = ActionState::Hitstun;
        s.fighters[0].hitstun_frames = 30u;
        s.fighters[0].knockback_vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(-50, 100)};

        bool entered_landing = false;
        int landing_frames = 0;
        for (int f = 0; f < 25; ++f) {
            FrameInputs in{};
            if (f == 1) {
                in.players[0].buttons = InputButton::Shield;
            }
            step_frame(s, in);
            if (s.fighters[0].action_state == ActionState::Landing) {
                entered_landing = true;
                ++landing_frames;
            } else if (entered_landing) {
                break;
            }
        }
        EXPECT_TRUE(entered_landing);
        EXPECT_EQ(landing_frames, 10);
    }

    // Review Fix (Important #2): Wavedashing clears remaining AirDodge invulnerability on landing.
    {
        GameState s = make_test_match(1);
        s.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_ratio(14, 10)};
        s.fighters[0].grounded = 0u;
        s.fighters[0].action_state = ActionState::Fall;

        FrameInputs ad{};
        ad.players[0].stick_x = 110;
        ad.players[0].stick_y = -65;
        ad.players[0].buttons = InputButton::Shield;
        step_frame(s, ad);
        EXPECT_EQ(s.fighters[0].action_state, ActionState::AirDodge);

        bool saw_airdodge_invuln = false;
        bool saw_wavedash_land = false;
        for (int f = 0; f < 16; ++f) {
            step_frame(s, FrameInputs{});
            if (s.fighters[0].action_state == ActionState::AirDodge && s.fighters[0].invuln_frames > 0u) {
                saw_airdodge_invuln = true;
            }
            if (s.fighters[0].action_state == ActionState::Landing) {
                saw_wavedash_land = true;
                EXPECT_EQ(s.fighters[0].invuln_frames, static_cast<uint16_t>(0));
                break;
            }
        }
        EXPECT_TRUE(saw_airdodge_invuln);
        EXPECT_TRUE(saw_wavedash_land);
    }

    // Review Fix (Important #5): 30-frame Ground Tech lockout blocks Shield-mashing in Hitstun,
    // and re-enables cleanly after lockout expires.
    {
        // Case A: Shield tap at f=0, expires after 10f, mashed at f=12/14/16 during 30f lockout,
        // hits floor at f=18 -> MUST bounce (no tech)!
        GameState s = make_test_match(1);
        s.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_int(14)};
        s.fighters[0].grounded = 0u;
        s.fighters[0].action_state = ActionState::Hitstun;
        s.fighters[0].hitstun_frames = 60u;
        s.fighters[0].knockback_vel = Vec2{Fixed32::zero(), Fixed32::zero()};

        for (int f = 0; f < 17; ++f) {
            FrameInputs in{};
            if (f == 0 || f == 12 || f == 14 || f == 16) {
                in.players[0].buttons = InputButton::Shield;
            }
            step_frame(s, in);
        }
        // Now slam into floor while still inside the 30f lockout window!
        s.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_ratio(30, 100)};
        s.fighters[0].vel = Vec2::zero();
        s.fighters[0].knockback_vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(-50, 100)};
        step_frame(s, FrameInputs{});
        EXPECT_EQ(s.fighters[0].action_state, ActionState::Hitstun);
        EXPECT_TRUE(s.fighters[0].knockback_vel.y > Fixed32::zero());

        // Case B: Shield tap at f=0, wait 41 frames (10f window + 30f lockout expired),
        // tap fresh Shield right before floor impact -> techs cleanly into Landing!
        GameState s2 = make_test_match(1);
        s2.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_int(25)};
        s2.fighters[0].grounded = 0u;
        s2.fighters[0].action_state = ActionState::Hitstun;
        s2.fighters[0].hitstun_frames = 80u;
        for (int f = 0; f < 41; ++f) {
            FrameInputs in{};
            if (f == 0) {
                in.players[0].buttons = InputButton::Shield;
            }
            step_frame(s2, in);
            s2.fighters[0].pos.y = Fixed32::from_int(20);
            s2.fighters[0].vel = Vec2::zero();
        }
        s2.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_ratio(30, 100)};
        s2.fighters[0].knockback_vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(-50, 100)};
        FrameInputs fresh_tech{};
        fresh_tech.players[0].buttons = InputButton::Shield;
        step_frame(s2, fresh_tech);
        EXPECT_EQ(s2.fighters[0].action_state, ActionState::Landing);
    }
}

EDGECASE_TEST(test_forgiving_ledge_grab_sweetspots_and_anti_magnet) {
    // 1. Rear-facing offstage fighter falling near left ledge snaps to LedgeHang and turns inward (+1)
    {
        GameState s = make_test_match(1);
        s.fighters[0].pos = Vec2{Fixed32::from_ratio(-148, 10), Fixed32::from_ratio(-12, 10)};
        s.fighters[0].vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(-10, 100)};
        s.fighters[0].facing = -1;
        s.fighters[0].grounded = 0u;
        s.fighters[0].action_state = ActionState::Fall;
        step_frame(s, FrameInputs{});
        EXPECT_EQ(s.fighters[0].action_state, ActionState::LedgeHang);
        EXPECT_EQ(s.fighters[0].grabbed_ledge, static_cast<int8_t>(0));
        EXPECT_EQ(s.fighters[0].facing, static_cast<int8_t>(1));
    }

    // 2. Rising UpSpecial (state_frame >= 3, vel.y > 0) near left ledge sweetspots cleanly to LedgeHang
    {
        GameState s = make_test_match(1);
        s.fighters[0].pos = Vec2{Fixed32::from_ratio(-146, 10), Fixed32::from_ratio(-17, 10)};
        s.fighters[0].vel = Vec2{Fixed32::from_ratio(12, 100), Fixed32::from_ratio(55, 100)};
        s.fighters[0].facing = 1;
        s.fighters[0].grounded = 0u;
        s.fighters[0].action_state = ActionState::Attack;
        s.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::UpSpecial);
        s.fighters[0].state_frame = 4u;
        step_frame(s, FrameInputs{});
        EXPECT_EQ(s.fighters[0].action_state, ActionState::LedgeHang);
        EXPECT_EQ(s.fighters[0].grabbed_ledge, static_cast<int8_t>(0));
    }

    // 3. Helpless Fall (helpless = 1) near right ledge grabs cleanly and clears helpless
    {
        GameState s = make_test_match(1);
        s.fighters[0].pos = Vec2{Fixed32::from_ratio(148, 10), Fixed32::from_ratio(-13, 10)};
        s.fighters[0].vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(-15, 100)};
        s.fighters[0].facing = 1;  // Facing away from right ledge (rear sweetspot!)
        s.fighters[0].grounded = 0u;
        s.fighters[0].helpless = 1u;
        s.fighters[0].action_state = ActionState::Fall;
        step_frame(s, FrameInputs{});
        EXPECT_EQ(s.fighters[0].action_state, ActionState::LedgeHang);
        EXPECT_EQ(s.fighters[0].grabbed_ledge, static_cast<int8_t>(1));
        EXPECT_EQ(s.fighters[0].facing, static_cast<int8_t>(-1));
        EXPECT_EQ(s.fighters[0].helpless, static_cast<uint8_t>(0));
    }

    // 4. SideSpecial (state_frame >= 4, vel.y <= 0.15) lunging toward left ledge grabs cleanly
    {
        GameState s = make_test_match(1);
        s.fighters[0].pos = Vec2{Fixed32::from_ratio(-148, 10), Fixed32::from_ratio(-13, 10)};
        s.fighters[0].vel = Vec2{Fixed32::from_ratio(35, 100), Fixed32::from_ratio(5, 100)};
        s.fighters[0].facing = 1;
        s.fighters[0].grounded = 0u;
        s.fighters[0].action_state = ActionState::Attack;
        s.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::SideSpecial);
        s.fighters[0].state_frame = 5u;
        step_frame(s, FrameInputs{});
        EXPECT_EQ(s.fighters[0].action_state, ActionState::LedgeHang);
        EXPECT_EQ(s.fighters[0].grabbed_ledge, static_cast<int8_t>(0));
    }

    // 5. Holding Down (stick_y = -127) near ledge suppresses ledge grab cleanly
    {
        GameState s = make_test_match(1);
        s.fighters[0].pos = Vec2{Fixed32::from_ratio(-146, 10), Fixed32::from_ratio(-13, 10)};
        s.fighters[0].vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(-10, 100)};
        s.fighters[0].facing = 1;
        s.fighters[0].grounded = 0u;
        s.fighters[0].action_state = ActionState::Fall;
        FrameInputs down{};
        down.players[0].stick_y = -127;
        step_frame(s, down);
        EXPECT_TRUE(s.fighters[0].action_state != ActionState::LedgeHang);
        EXPECT_EQ(s.fighters[0].grabbed_ledge, static_cast<int8_t>(-1));
    }

    // 6. Anti-magnet on-stage guards (using elevated custom ledge grab_pos.y = +1.0 so dy <= 0.70 holds on-stage!)
    {
        SimRules custom_rules = SimRules::defaults();
        StageDef& st = custom_rules.stages[static_cast<std::size_t>(StageId::Custom1)];
        st.ledges[0].grab_pos = Vec2{Fixed32::from_int(-14), Fixed32::from_int(1)};
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };

        // 6a. On-stage rising Jump near edge (vel.y = +0.15 <= 0.25, dy = 0.50 <= 0.70) must NOT grab
        {
            GameState s = init_game_state(1u, 1u, roster, 4u, StageId::Custom1, custom_rules);
            s.fighters[0].pos = Vec2{Fixed32::from_ratio(-132, 10), Fixed32::from_ratio(10, 100)};
            s.fighters[0].vel = Vec2{Fixed32::from_ratio(-10, 100), Fixed32::from_ratio(15, 100)};
            s.fighters[0].facing = -1;
            s.fighters[0].grounded = 0u;
            s.fighters[0].action_state = ActionState::Jump;
            step_frame(s, FrameInputs{}, custom_rules);
            EXPECT_TRUE(s.fighters[0].action_state != ActionState::LedgeHang);
            EXPECT_EQ(s.fighters[0].grabbed_ledge, static_cast<int8_t>(-1));
        }

        // 6b. On-stage descending Fall facing outward (-1) inside deck (x = -13.2 > -13.65, dy = 0.50 <= 0.70)
        //     must NOT magnet-snap forward onto the ledge!
        {
            GameState s = init_game_state(1u, 1u, roster, 4u, StageId::Custom1, custom_rules);
            s.fighters[0].pos = Vec2{Fixed32::from_ratio(-132, 10), Fixed32::from_ratio(10, 100)};
            s.fighters[0].vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(-5, 100)};
            s.fighters[0].facing = -1;
            s.fighters[0].grounded = 0u;
            s.fighters[0].action_state = ActionState::Fall;
            step_frame(s, FrameInputs{}, custom_rules);
            EXPECT_TRUE(s.fighters[0].action_state != ActionState::LedgeHang);
            EXPECT_EQ(s.fighters[0].grabbed_ledge, static_cast<int8_t>(-1));
        }

        // 6c. On-stage descending Fall facing inward (+1) inside deck (rear_cx within 0.68 of ledge)
        //     must NOT trigger rear sweetspot grab!
        {
            GameState s = init_game_state(1u, 1u, roster, 4u, StageId::Custom1, custom_rules);
            s.fighters[0].pos = Vec2{Fixed32::from_ratio(-134, 10), Fixed32::from_ratio(10, 100)};
            s.fighters[0].vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(-5, 100)};
            s.fighters[0].facing = 1;
            s.fighters[0].grounded = 0u;
            s.fighters[0].action_state = ActionState::Fall;
            step_frame(s, FrameInputs{}, custom_rules);
            EXPECT_TRUE(s.fighters[0].action_state != ActionState::LedgeHang);
            EXPECT_EQ(s.fighters[0].grabbed_ledge, static_cast<int8_t>(-1));
        }
    }

    // 7. Early-frame UpSpecial / SideSpecial and fast-rising SideSpecial negative checks
    {
        // 7a. UpSpecial at state_frame = 1 (< 3) must NOT grab
        GameState s1 = make_test_match(1);
        s1.fighters[0].pos = Vec2{Fixed32::from_ratio(-146, 10), Fixed32::from_ratio(-14, 10)};
        s1.fighters[0].vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(40, 100)};
        s1.fighters[0].facing = 1;
        s1.fighters[0].grounded = 0u;
        s1.fighters[0].action_state = ActionState::Attack;
        s1.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::UpSpecial);
        s1.fighters[0].state_frame = 0u;
        step_frame(s1, FrameInputs{});
        EXPECT_TRUE(s1.fighters[0].action_state != ActionState::LedgeHang);

        // 7b. SideSpecial at state_frame = 2 (< 4) must NOT grab
        GameState s2 = make_test_match(1);
        s2.fighters[0].pos = Vec2{Fixed32::from_ratio(-146, 10), Fixed32::from_ratio(-13, 10)};
        s2.fighters[0].vel = Vec2{Fixed32::from_ratio(20, 100), Fixed32::zero()};
        s2.fighters[0].facing = 1;
        s2.fighters[0].grounded = 0u;
        s2.fighters[0].action_state = ActionState::Attack;
        s2.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::SideSpecial);
        s2.fighters[0].state_frame = 1u;
        step_frame(s2, FrameInputs{});
        EXPECT_TRUE(s2.fighters[0].action_state != ActionState::LedgeHang);

        // 7c. SideSpecial rising too fast (vel.y = +0.30 > 0.15) at state_frame = 5 must NOT grab
        GameState s3 = make_test_match(1);
        s3.fighters[0].pos = Vec2{Fixed32::from_ratio(-146, 10), Fixed32::from_ratio(-15, 10)};
        s3.fighters[0].vel = Vec2{Fixed32::from_ratio(20, 100), Fixed32::from_ratio(30, 100)};
        s3.fighters[0].facing = 1;
        s3.fighters[0].grounded = 0u;
        s3.fighters[0].action_state = ActionState::Attack;
        s3.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::SideSpecial);
        s3.fighters[0].state_frame = 5u;
        step_frame(s3, FrameInputs{});
        EXPECT_TRUE(s3.fighters[0].action_state != ActionState::LedgeHang);
    }
}

EDGECASE_TEST(test_grounded_pushbox_separation_and_point_blank_hitboxes) {
    const SimRules rules = SimRules::defaults();
    const std::array<CharacterId, 5> chars = {
        CharacterId::Base,
        CharacterId::Striker,
        CharacterId::Blitz,
        CharacterId::Zephyr,
        CharacterId::Titan,
    };

    // 1. Point-blank strikes & Grab MUST connect at dx = 0.00 and dx = +0.25 across ALL 5 archetypes
    const std::array<MoveId, 8> close_moves = {
        MoveId::Jab,
        MoveId::ForwardTilt,
        MoveId::UpTilt,
        MoveId::DownTilt,
        MoveId::ForwardStrong,
        MoveId::UpStrong,
        MoveId::DashAttack,
        MoveId::Grab,
    };
    for (CharacterId cid : chars) {
        for (MoveId mid : close_moves) {
            const MoveDef& m = rules.move(cid, mid);
            const uint16_t active_f = m.hitboxes[0].start_frame;
            for (int dx_cm : {0, 25}) {
                GameState s = make_test_match(2);
                s.fighters[0].character_id = cid;
                s.fighters[1].character_id = CharacterId::Base;
                s.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
                s.fighters[1].pos = Vec2{Fixed32::from_ratio(dx_cm, 100), Fixed32::zero()};
                s.fighters[0].facing = 1;
                s.fighters[1].facing = -1;
                s.fighters[0].grounded = 1u;
                s.fighters[1].grounded = 1u;
                s.fighters[0].action_state = (mid == MoveId::Grab) ? ActionState::Grab : ActionState::Attack;
                s.fighters[0].active_move_id = static_cast<uint16_t>(mid);
                s.fighters[0].state_frame = active_f;
                s.fighters[0].hit_targets_mask = 0u;
                s.fighters[1].action_state = ActionState::Idle;
                s.fighters[1].invuln_frames = 0u;

                step_combat(s, rules);
                if (mid == MoveId::Grab) {
                    EXPECT_EQ(s.fighters[1].action_state, ActionState::Grabbed);
                } else {
                    EXPECT_TRUE(s.fighters[1].damage > Fixed32::zero());
                }
            }
        }
    }

    // 2. Soft grounded pushbox smoothly separates overlapping fighters shoulder-to-shoulder
    {
        GameState s = make_test_match(2);
        s.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        s.fighters[1].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        s.fighters[0].facing = 1;
        s.fighters[1].facing = -1;
        s.fighters[0].grounded = 1u;
        s.fighters[1].grounded = 1u;

        for (int f = 0; f < 10; ++f) {
            step_frame(s, FrameInputs{}, rules);
        }
        const Fixed32 sep = abs(s.fighters[1].pos.x - s.fighters[0].pos.x);
        EXPECT_TRUE(sep >= Fixed32::from_ratio(55, 100));
        // Facing each other at dx=0 pushes P0 left (-facing) and P1 right (-facing) symmetrically
        EXPECT_TRUE(s.fighters[0].pos.x < Fixed32::zero());
        EXPECT_TRUE(s.fighters[1].pos.x > Fixed32::zero());
    }

    // 3. Pushbox NEVER pushes a grounded fighter off the stage edge
    {
        const StageDef& st = rules.stage(StageId::Arena);
        GameState s = make_test_match(2);
        s.fighters[0].pos = Vec2{st.floor_x_max - Fixed32::from_ratio(20, 100), st.floor_y};
        s.fighters[1].pos = Vec2{st.floor_x_max - Fixed32::from_ratio(5, 100), st.floor_y};
        s.fighters[0].grounded = 1u;
        s.fighters[1].grounded = 1u;
        for (int f = 0; f < 10; ++f) {
            step_frame(s, FrameInputs{}, rules);
        }
        EXPECT_EQ(s.fighters[0].grounded, static_cast<uint8_t>(1));
        EXPECT_EQ(s.fighters[1].grounded, static_cast<uint8_t>(1));
        EXPECT_TRUE(s.fighters[1].pos.x <= st.floor_x_max);
    }

    // 4. Airborne fighters and different platform heights exert zero pushbox force
    {
        GameState s = make_test_match(2);
        s.fighters[0].pos = Vec2{Fixed32::from_int(-7), Fixed32::zero()};
        s.fighters[1].pos = Vec2{Fixed32::from_int(-7), Fixed32::from_int(4)};
        s.fighters[0].grounded = 1u;
        s.fighters[1].grounded = 1u;
        step_frame(s, FrameInputs{}, rules);
        EXPECT_EQ(s.fighters[0].pos.x, Fixed32::from_int(-7));
        EXPECT_EQ(s.fighters[1].pos.x, Fixed32::from_int(-7));

        GameState air = make_test_match(2);
        air.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        air.fighters[0].grounded = 1u;
        air.fighters[1].pos = Vec2{Fixed32::zero(), Fixed32::from_ratio(50, 100)};
        air.fighters[1].grounded = 0u;
        air.fighters[1].action_state = ActionState::Fall;
        step_frame(air, FrameInputs{}, rules);
        EXPECT_EQ(air.fighters[0].pos.x, Fixed32::zero());
        EXPECT_EQ(air.fighters[1].pos.x, Fixed32::zero());
    }
}

EDGECASE_TEST(test_sloped_multi_solid_terrain_seams_cavern_4ledges_and_sanitizer) {
    const SimRules rules = SimRules::defaults();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Base, CharacterId::Striker, CharacterId::Blitz,
        CharacterId::Zephyr, CharacterId::Titan, CharacterId::Base,
    };

    // 1. StarshipCruiser sloped ramp: continuous seam walk/run uphill & downhill, cliff wall clamp, uphill jump
    {
        const StageDef& ship = rules.stage(StageId::StarshipCruiser);
        EXPECT_TRUE(ship.solid_count >= 5u);
        EXPECT_EQ(ship.ledge_count, static_cast<uint8_t>(4));
        EXPECT_TRUE(stage_has_hazards(ship));

        // Grounded run right across continuous seam x = -3.5 from solids[0] onto sloped dorsal fin solids[1]
        GameState s = init_game_state(1u, 1u, roster, 4u, StageId::StarshipCruiser, rules, false);
        const Fixed32 start_x = Fixed32::from_int(-6);
        s.fighters[0].pos = Vec2{start_x, sample_solid_top_y(ship.solids[0], start_x)};
        s.fighters[0].grounded = 1u;
        s.fighters[0].facing = 1;
        const Fixed32 start_y = s.fighters[0].pos.y;

        FrameInputs right{};
        right.players[0].stick_x = 127;
        bool reached_fin = false;
        for (int f = 0; f < 30; ++f) {
            step_frame(s, right, rules);
            if (s.fighters[0].pos.x > Fixed32::from_ratio(-30, 10) &&
                s.fighters[0].pos.x < Fixed32::from_ratio(8, 10)) {
                reached_fin = true;
                EXPECT_EQ(s.fighters[0].grounded, static_cast<uint8_t>(1));
                EXPECT_TRUE(s.fighters[0].pos.y > start_y + Fixed32::from_ratio(25, 100));
            }
        }
        EXPECT_TRUE(reached_fin);

        // Jumping while moving uphill on steep dorsal fin must stay airborne (never snap back mid-jump)
        GameState jmp = init_game_state(1u, 1u, roster, 4u, StageId::StarshipCruiser, rules, false);
        const Fixed32 jx = Fixed32::from_int(-2);
        jmp.fighters[0].pos = Vec2{jx, sample_solid_top_y(ship.solids[1], jx)};
        jmp.fighters[0].grounded = 1u;
        jmp.fighters[0].facing = 1;
        FrameInputs jump_right{};
        jump_right.players[0].stick_x = 127;
        jump_right.players[0].buttons = InputButton::Jump;
        step_frame(jmp, jump_right, rules);
        for (int f = 0; f < 10; ++f) {
            step_frame(jmp, right, rules);
        }
        EXPECT_EQ(jmp.fighters[0].grounded, static_cast<uint8_t>(0));
        EXPECT_TRUE(jmp.fighters[0].pos.y > sample_solid_top_y(ship.solids[1], jmp.fighters[0].pos.x));

        // Running left from bow deck (solids[2]) into exposed vertical cliff face of dorsal fin (x = 1.2) stops cleanly
        GameState wall = init_game_state(1u, 1u, roster, 4u, StageId::StarshipCruiser, rules, false);
        const CharacterDef& base_def = rules.character(CharacterId::Base);
        const Fixed32 wx = Fixed32::from_int(3);
        wall.fighters[0].pos = Vec2{wx, sample_solid_top_y(ship.solids[2], wx)};
        wall.fighters[0].grounded = 1u;
        wall.fighters[0].facing = -1;
        FrameInputs left{};
        left.players[0].stick_x = -127;
        for (int f = 0; f < 25; ++f) {
            step_frame(wall, left, rules);
        }
        const Fixed32 cliff_face = ship.solids[1].x_max + base_def.ecb_half_width;
        EXPECT_TRUE(wall.fighters[0].pos.x >= cliff_face - Fixed32::from_ratio(2, 100));

        // No pass-through platform overlapping the open space immediately right of the fin (x in [1.2, 7.5])
        for (uint8_t p = 0u; p < ship.platform_count && p < kMaxPlatforms; ++p) {
            const bool overlaps_fin_space =
                ship.platforms[p].x_max > ship.solids[1].x_max &&
                ship.platforms[p].x_min < ship.solids[4].x_min;
            EXPECT_TRUE(!overlaps_fin_space);
        }

        // Dorsal fin drop-down cliff is tall & iconic (>= 4.5u), so short-hop CANNOT clear it,
        // while the lowest full-hoppers (Blitz & Quake) can JUST clear it with a single full-hop from the bow deck.
        const Fixed32 cliff_drop = ship.solids[1].top_y_right - ship.solids[2].top_y_left;
        EXPECT_TRUE(cliff_drop >= Fixed32::from_ratio(45, 10));

        // 1a. Short-hop from bow deck must NOT clear the tall fin cliff
        {
            std::array<CharacterId, kMaxPlayers> blitz_roster = roster;
            blitz_roster[0] = CharacterId::Blitz;
            GameState sh = init_game_state(11u, 1u, blitz_roster, 4u, StageId::StarshipCruiser, rules, false);
            const Fixed32 start_bow_x = Fixed32::from_ratio(19, 10);
            sh.fighters[0].pos = Vec2{start_bow_x, sample_solid_top_y(ship.solids[2], start_bow_x)};
            sh.fighters[0].grounded = 1u;
            sh.fighters[0].facing = -1;
            FrameInputs tap_jump{};
            tap_jump.players[0].buttons = InputButton::Jump;
            tap_jump.players[0].stick_x = -127;
            step_frame(sh, tap_jump, rules);  // 1-frame tap -> short hop
            bool cleared_short_hop = false;
            for (int f = 0; f < 35; ++f) {
                step_frame(sh, left, rules);
                if (sh.fighters[0].pos.x < ship.solids[1].x_max - Fixed32::from_ratio(2, 10)) {
                    cleared_short_hop = true;
                    break;
                }
            }
            EXPECT_TRUE(!cleared_short_hop);
        }

        // 1b. Lowest single full-hoppers (Blitz & Quake) clear the fin cliff from both standing spacing and cliff-hug,
        //     with a tight skill-testing apex margin (< 1.1u above the fin lip).
        for (CharacterId cid : {CharacterId::Blitz, CharacterId::Quake}) {
            std::array<CharacterId, kMaxPlayers> r = roster;
            r[0] = cid;
            const CharacterDef& cdef = rules.character(cid);
            const std::array<Fixed32, 2> start_xs = {
                ship.solids[1].x_max + cdef.ecb_half_width,
                Fixed32::from_ratio(20, 10),
            };
            for (Fixed32 sx : start_xs) {
                GameState fh = init_game_state(12u, 1u, r, 4u, StageId::StarshipCruiser, rules, false);
                fh.fighters[0].pos = Vec2{sx, sample_solid_top_y(ship.solids[2], sx)};
                fh.fighters[0].grounded = 1u;
                fh.fighters[0].facing = -1;

                FrameInputs hold_jump_left{};
                hold_jump_left.players[0].buttons = InputButton::Jump;
                hold_jump_left.players[0].stick_x = -127;

                bool cleared_to_fin = false;
                bool landed_on_fin = false;
                Fixed32 peak_y = fh.fighters[0].pos.y;
                for (int f = 0; f < 55; ++f) {
                    // Hold Jump strictly through jumpsquat so it triggers a single Full Hop (never a double jump!)
                    const FrameInputs& inp =
                        (f <= static_cast<int>(cdef.jumpsquat_frames)) ? hold_jump_left : left;
                    step_frame(fh, inp, rules);
                    if (fh.fighters[0].pos.y > peak_y) {
                        peak_y = fh.fighters[0].pos.y;
                    }
                    if (fh.fighters[0].pos.x < ship.solids[1].x_max - Fixed32::from_ratio(2, 10)) {
                        cleared_to_fin = true;
                        if (fh.fighters[0].grounded != 0u) {
                            landed_on_fin = true;
                            break;
                        }
                    }
                }
                EXPECT_TRUE(cleared_to_fin);
                EXPECT_TRUE(landed_on_fin);
                EXPECT_EQ(fh.fighters[0].jumps_remaining, cdef.max_jumps);
                EXPECT_TRUE(peak_y < ship.solids[1].top_y_right + Fixed32::from_ratio(11, 10));
            }
        }
    }

    // 2. Obsidian Citadel (StageId::Spire): cavern ceiling bounce, sloped floor landing, no seam ping-pong, cavern platform survives sanitize
    {
        StageDef cit = rules.stage(StageId::Spire);
        EXPECT_TRUE(!stage_has_hazards(cit));
        EXPECT_EQ(cit.ledge_count, static_cast<uint8_t>(4));
        EXPECT_EQ(cit.platform_count, static_cast<uint8_t>(4));

        // Cavern platform below y = 0 survives sanitize_stage_def untouched
        const Fixed32 orig_cav_plat_y = cit.platforms[3].y;
        EXPECT_TRUE(orig_cav_plat_y < Fixed32::zero());
        sanitize_stage_def(cit);
        EXPECT_EQ(cit.platforms[3].y, orig_cav_plat_y);

        // Launched upward inside lower cavern bounces off bridge underside (solids[1].bottom_y) and lands on cavern floor
        GameState cav = init_game_state(1u, 1u, roster, 4u, StageId::Spire, rules, false);
        cav.fighters[0].pos = Vec2{Fixed32::from_int(-1), Fixed32::from_int(-5)};
        cav.fighters[0].grounded = 0u;
        cav.fighters[0].action_state = ActionState::Hitstun;
        cav.fighters[0].hitstun_frames = 35u;
        cav.fighters[0].knockback_vel = Vec2{Fixed32::from_ratio(15, 100), Fixed32::from_ratio(90, 100)};
        bool bounced_ceiling = false;
        for (int f = 0; f < 20; ++f) {
            step_frame(cav, FrameInputs{}, rules);
            if (cav.fighters[0].knockback_vel.y < Fixed32::zero()) {
                bounced_ceiling = true;
            }
            // Fighter inside cavern must never warp above the cavern ceiling
            EXPECT_TRUE(cav.fighters[0].pos.y + rules.character(CharacterId::Base).ecb_height <=
                        cit.solids[1].bottom_y + Fixed32::from_ratio(5, 100));
        }
        EXPECT_TRUE(bounced_ceiling);

        // Straddling internal seam x = 0 above cavern floor must fall smoothly onto cavern floor with zero ping-pong
        GameState seam = init_game_state(1u, 1u, roster, 4u, StageId::Spire, rules, false);
        seam.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_int(-6)};
        seam.fighters[0].grounded = 0u;
        seam.fighters[0].action_state = ActionState::Fall;
        for (int f = 0; f < 40; ++f) {
            step_frame(seam, FrameInputs{}, rules);
        }
        EXPECT_EQ(seam.fighters[0].grounded, static_cast<uint8_t>(1));
        EXPECT_TRUE(abs(seam.fighters[0].pos.x) < Fixed32::from_ratio(5, 100));
        EXPECT_TRUE(abs(seam.fighters[0].pos.y - cit.solids[3].top_y_right) < Fixed32::from_ratio(5, 100));
    }

    // 3. 4-ledge grab & climb reaches exact ledges[2] and ledges[3] stand_pos; ledge_count == 0 never underflows
    {
        const StageDef& cit = rules.stage(StageId::Spire);
        for (std::size_t li : {static_cast<std::size_t>(2), static_cast<std::size_t>(3)}) {
            GameState s = init_game_state(1u, 1u, roster, 4u, StageId::Spire, rules, false);
            const LedgeDef& ld = cit.ledges[li];
            s.fighters[0].pos = Vec2{
                ld.grab_pos.x - Fixed32::from_int(ld.facing) * Fixed32::from_ratio(20, 100),
                ld.grab_pos.y - Fixed32::from_int(1),
            };
            s.fighters[0].vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(-10, 100)};
            s.fighters[0].grounded = 0u;
            s.fighters[0].facing = ld.facing;
            s.fighters[0].action_state = ActionState::Fall;

            step_frame(s, FrameInputs{}, rules);
            EXPECT_EQ(s.fighters[0].action_state, ActionState::LedgeHang);
            EXPECT_EQ(s.fighters[0].grabbed_ledge, static_cast<int8_t>(li));

            for (int g = 0; g < 5; ++g) {
                step_frame(s, FrameInputs{}, rules);
            }
            FrameInputs climb{};
            climb.players[0].buttons = InputButton::Jump;
            step_frame(s, climb, rules);
            EXPECT_EQ(s.fighters[0].action_state, ActionState::LedgeClimb);

            for (int c = 0; c < 20; ++c) {
                step_frame(s, FrameInputs{}, rules);
            }
            EXPECT_EQ(s.fighters[0].action_state, ActionState::Idle);
            EXPECT_EQ(s.fighters[0].grounded, static_cast<uint8_t>(1));
            EXPECT_EQ(s.fighters[0].pos.x, ld.stand_pos.x);
            EXPECT_EQ(s.fighters[0].pos.y, ld.stand_pos.y);
        }

        // Zero-ledge custom stage in LedgeClimb must recover safely to Idle without underflow
        SimRules zero_ledge_rules = rules;
        zero_ledge_rules.stages[static_cast<std::size_t>(StageId::Custom1)].ledge_count = 0u;
        GameState zl = init_game_state(1u, 1u, roster, 4u, StageId::Custom1, zero_ledge_rules, false);
        zl.fighters[0].action_state = ActionState::LedgeClimb;
        zl.fighters[0].active_move_id = 3u;
        step_frame(zl, FrameInputs{}, zero_ledge_rules);
        EXPECT_EQ(zl.fighters[0].action_state, ActionState::Idle);
    }

    // 4. Safe multi-island spawns across all 8 built-in stages for 2..6 players (never inside LavaZone or empty pit)
    {
        const std::array<StageId, 8> all_builtins = {
            StageId::Arena, StageId::Dreamscape, StageId::FinalGrid, StageId::Spire,
            StageId::StarshipCruiser, StageId::NeonOverpass, StageId::CalderaForge, StageId::CascadeGorge,
        };
        for (StageId sid : all_builtins) {
            const StageDef& st = rules.stage(sid);
            for (uint8_t pc = 2u; pc <= 6u; ++pc) {
                const GameState gs = init_game_state(7u, pc, roster, 4u, sid, rules, true);
                for (uint8_t p = 0u; p < pc; ++p) {
                    const FighterState& f = gs.fighters[p];
                    bool on_solid = false;
                    const uint8_t sc = effective_solid_count(st);
                    for (uint8_t s = 0u; s < sc; ++s) {
                        const SolidBlockDef blk = effective_solid(st, s);
                        if (f.pos.x >= blk.x_min && f.pos.x <= blk.x_max &&
                            abs(f.pos.y - sample_solid_top_y(blk, f.pos.x)) <= Fixed32::from_ratio(2, 100)) {
                            on_solid = true;
                        }
                    }
                    EXPECT_TRUE(on_solid);
                    for (uint8_t h = 0u; h < st.hazard_count && h < kMaxStageHazards; ++h) {
                        if (st.hazards[h].kind == HazardKind::LavaZone) {
                            const bool in_lava =
                                f.pos.x >= st.hazards[h].x_min && f.pos.x <= st.hazards[h].x_max &&
                                f.pos.y <= st.hazards[h].y_max;
                            EXPECT_TRUE(!in_lava);
                        }
                    }
                }
            }
        }
    }

    // 5. Degenerate sanitizer & pure helper safety (zero divide/mod-by-zero)
    {
        StageDef bad = rules.stage(StageId::Arena);
        bad.solid_count = 99u;
        bad.solids[0] = SolidBlockDef{
            Fixed32::from_int(5), Fixed32::from_int(5),
            Fixed32::from_int(0), Fixed32::from_int(0),
            Fixed32::from_int(2), 99u};
        bad.ledge_count = 99u;
        bad.hazard_count = 99u;
        bad.hazards[0].kind = HazardKind::PassingVehicle;
        bad.hazards[0].period_frames = 0u;
        bad.hazards[0].warning_frames = 50u;
        bad.hazards[0].active_frames = 0u;
        bad.hazards[0].dir_x = 0;

        // Pure helpers must also stay safe even on unsanitized degenerate inputs
        (void)sample_solid_top_y(bad.solids[0], Fixed32::from_int(5));
        EXPECT_EQ(sample_solid_slope(bad.solids[0]), Fixed32::zero());
        (void)evaluate_stage_hazard(bad.hazards[0], 123u);

        sanitize_stage_def(bad);
        EXPECT_EQ(bad.solid_count, static_cast<uint8_t>(kMaxSolidBlocks));
        EXPECT_TRUE(bad.solids[0].x_max >= bad.solids[0].x_min + Fixed32::from_ratio(5, 10));
        EXPECT_TRUE(bad.solids[0].bottom_y <= bad.solids[0].top_y_left - Fixed32::from_ratio(5, 10));
        EXPECT_TRUE(bad.solids[0].style_hint <= 5u);
        EXPECT_EQ(bad.ledge_count, static_cast<uint8_t>(kMaxLedges));
        EXPECT_EQ(bad.hazard_count, static_cast<uint8_t>(kMaxStageHazards));
        EXPECT_TRUE(bad.hazards[0].period_frames >= bad.hazards[0].warning_frames + bad.hazards[0].active_frames);
        EXPECT_TRUE(bad.hazards[0].active_frames >= 1u);
        EXPECT_TRUE(bad.hazards[0].dir_x == 1 || bad.hazards[0].dir_x == -1);
    }
}

EDGECASE_TEST(test_stage_hazards_telegraph_damage_waterfall_invuln_and_toggle_off) {
    const SimRules rules = default_rules();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };

    // 0. Non-hazard vs hazard stage classification
    EXPECT_TRUE(!stage_has_hazards(rules.stage(StageId::Arena)));
    EXPECT_TRUE(!stage_has_hazards(rules.stage(StageId::Dreamscape)));
    EXPECT_TRUE(!stage_has_hazards(rules.stage(StageId::FinalGrid)));
    EXPECT_TRUE(!stage_has_hazards(rules.stage(StageId::Spire)));
    EXPECT_TRUE(stage_has_hazards(rules.stage(StageId::StarshipCruiser)));
    EXPECT_TRUE(stage_has_hazards(rules.stage(StageId::NeonOverpass)));
    EXPECT_TRUE(stage_has_hazards(rules.stage(StageId::CalderaForge)));
    EXPECT_TRUE(stage_has_hazards(rules.stage(StageId::CascadeGorge)));

    // 1. NeonOverpass PassingVehicle: Dormant -> Warning -> Active hit + hl+16 escape invuln (no double-hit)
    {
        GameState st = init_game_state(201u, 2u, roster, 3u, StageId::NeonOverpass, rules, true);
        const StageDef& sd = rules.stage(StageId::NeonOverpass);
        st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        st.fighters[0].vel = Vec2::zero();
        st.fighters[0].grounded = 1u;
        st.fighters[1].pos = Vec2{Fixed32::from_int(0), Fixed32::from_ratio(78, 10)};
        st.fighters[1].grounded = 1u;

        bool saw_dormant = false;
        bool saw_warning = false;
        bool hit_during_active = false;
        Fixed32 damage_at_hit = Fixed32::zero();
        uint32_t hit_frame = 0u;

        FrameInputs neutral{};
        for (uint32_t t = 0u; t < 440u; ++t) {
            const HazardRuntimeState hrs1 = evaluate_stage_hazard(sd.hazards[1], st.stage.stage_timer);
            if (hrs1.phase == HazardPhase::Dormant) {
                saw_dormant = true;
            } else if (hrs1.phase == HazardPhase::Warning) {
                saw_warning = true;
            }
            if (!hit_during_active) {
                // Keep P0 standing on the highway center deck until struck
                st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
                st.fighters[0].vel = Vec2::zero();
                st.fighters[0].grounded = 1u;
                st.fighters[0].action_state = ActionState::Idle;
            }
            step_frame(st, neutral, rules);
            if (!hit_during_active && st.fighters[0].damage > Fixed32::zero()) {
                hit_during_active = true;
                hit_frame = t;
                damage_at_hit = st.fighters[0].damage;
                EXPECT_TRUE(st.fighters[0].knockback_vel != Vec2::zero());
                EXPECT_TRUE(st.fighters[0].invuln_frames >=
                            static_cast<uint16_t>(st.fighters[0].hitlag_frames + 16u));
                break;
            }
        }
        EXPECT_TRUE(saw_dormant);
        EXPECT_TRUE(saw_warning);
        EXPECT_TRUE(hit_during_active);
        EXPECT_TRUE(hit_frame > 100u);

        // Consecutive active frames while pinned back into the vehicle path must not double-hit during escape invuln
        for (int k = 0; k < 10; ++k) {
            st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
            step_frame(st, neutral, rules);
        }
        EXPECT_EQ(st.fighters[0].damage, damage_at_hit);
    }

    // 2. CalderaForge LavaZone (always active) & MagmaGeyser (active window only)
    {
        GameState st = init_game_state(202u, 2u, roster, 3u, StageId::CalderaForge, rules, true);
        st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_ratio(-32, 10)};
        st.fighters[0].vel = Vec2::zero();
        st.fighters[0].grounded = 0u;
        st.fighters[0].action_state = ActionState::Fall;

        FrameInputs neutral{};
        step_frame(st, neutral, rules);
        EXPECT_TRUE(st.fighters[0].damage > Fixed32::zero());
        EXPECT_TRUE(st.fighters[0].knockback_vel.y > Fixed32::zero());
        EXPECT_TRUE(st.fighters[0].invuln_frames >=
                    static_cast<uint16_t>(st.fighters[0].hitlag_frames + 16u));

        // MagmaGeyser above lava trench: Dormant -> 0 damage, Active -> hits
        GameState sg = init_game_state(203u, 2u, roster, 3u, StageId::CalderaForge, rules, true);
        sg.stage.stage_timer = 10u;  // cyc = (10+90)%360 = 100 (Dormant; active_start = 310)
        sg.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_int(4)};
        sg.fighters[0].vel = Vec2::zero();
        sg.fighters[0].grounded = 0u;
        sg.fighters[0].action_state = ActionState::Fall;
        step_frame(sg, neutral, rules);
        EXPECT_EQ(sg.fighters[0].damage, Fixed32::zero());

        sg.stage.stage_timer = 240u;  // +1 in step_frame -> 241; cyc = (241+90)%360 = 331 (peak eruption, full height 8.8)
        sg.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_int(4)};
        sg.fighters[0].vel = Vec2::zero();
        sg.fighters[0].grounded = 0u;
        sg.fighters[0].action_state = ActionState::Fall;
        step_frame(sg, neutral, rules);
        EXPECT_TRUE(sg.fighters[0].damage > Fixed32::zero());
        EXPECT_TRUE(sg.fighters[0].knockback_vel.y > Fixed32::zero());
    }

    // 3. StarshipCruiser ThrusterBlast: active window only, blasts outward (-X)
    {
        GameState st = init_game_state(204u, 2u, roster, 3u, StageId::StarshipCruiser, rules, true);
        FrameInputs neutral{};
        // Dormant: period=390, warn=85, act=65, offset=40 -> active_start=325
        st.stage.stage_timer = 5u;
        st.fighters[0].pos = Vec2{Fixed32::from_int(-19), Fixed32::from_int(-2)};
        st.fighters[0].vel = Vec2::zero();
        st.fighters[0].grounded = 0u;
        st.fighters[0].action_state = ActionState::Fall;
        step_frame(st, neutral, rules);
        EXPECT_EQ(st.fighters[0].damage, Fixed32::zero());

        // Warning: cyc = 260 (warn_start = 240, active_start = 325)
        st.stage.stage_timer = 219u;
        st.fighters[0].pos = Vec2{Fixed32::from_int(-19), Fixed32::from_int(-2)};
        st.fighters[0].vel = Vec2::zero();
        step_frame(st, neutral, rules);
        EXPECT_EQ(st.fighters[0].damage, Fixed32::zero());

        // Active: stage_timer becomes 290 -> cyc = 330 >= 325
        st.stage.stage_timer = 289u;
        st.fighters[0].pos = Vec2{Fixed32::from_int(-19), Fixed32::from_int(-2)};
        st.fighters[0].vel = Vec2::zero();
        step_frame(st, neutral, rules);
        EXPECT_TRUE(st.fighters[0].damage > Fixed32::zero());
        EXPECT_TRUE(st.fighters[0].knockback_vel.x < Fixed32::zero());
    }

    // 4. CascadeGorge WaterfallCurrent: airborne faster fall + surge + cap + pinned immunity
    {
        const CharacterDef& cdef = rules.character(CharacterId::Base);
        GameState st = init_game_state(205u, 2u, roster, 3u, StageId::CascadeGorge, rules, true);
        st.stage.stage_timer = 10u;  // Dormant normal waterfall flow
        st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_int(12)};
        st.fighters[0].vel = Vec2::zero();
        st.fighters[0].grounded = 0u;
        st.fighters[0].action_state = ActionState::Fall;

        st.fighters[1].pos = Vec2{Fixed32::from_int(10), Fixed32::from_int(12)};
        st.fighters[1].vel = Vec2::zero();
        st.fighters[1].grounded = 0u;
        st.fighters[1].action_state = ActionState::Fall;

        FrameInputs neutral{};
        step_frame(st, neutral, rules);
        const Fixed32 vel_normal_in_wf = st.fighters[0].vel.y;
        const Fixed32 vel_outside_wf = st.fighters[1].vel.y;
        EXPECT_TRUE(vel_normal_in_wf < vel_outside_wf);

        // Surge window (period=300, active=75 -> active_start=225) pulls even stronger than normal flow
        GameState surge = init_game_state(206u, 2u, roster, 3u, StageId::CascadeGorge, rules, true);
        surge.stage.stage_timer = 230u;
        surge.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_int(12)};
        surge.fighters[0].vel = Vec2::zero();
        surge.fighters[0].grounded = 0u;
        surge.fighters[0].action_state = ActionState::Fall;
        step_frame(surge, neutral, rules);
        EXPECT_TRUE(surge.fighters[0].vel.y < vel_normal_in_wf);

        // Clamped safely to -max_fall_speed over sustained fall
        for (int f = 0; f < 30; ++f) {
            surge.fighters[0].pos.y = Fixed32::from_int(12);
            step_frame(surge, neutral, rules);
            EXPECT_TRUE(surge.fighters[0].vel.y >= -cdef.max_fall_speed);
        }

        // Pinned states (LedgeHang, Respawn, Hitlag) inside waterfall are NOT displaced
        GameState pinned = init_game_state(207u, 2u, roster, 3u, StageId::CascadeGorge, rules, true);
        pinned.stage.stage_timer = 230u;
        pinned.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_int(10)};
        pinned.fighters[0].vel = Vec2::zero();
        pinned.fighters[0].grounded = 0u;
        pinned.fighters[0].action_state = ActionState::Respawn;
        pinned.fighters[0].state_frame = 1u;

        pinned.fighters[1].pos = Vec2{Fixed32::zero(), Fixed32::from_int(10)};
        pinned.fighters[1].vel = Vec2::zero();
        pinned.fighters[1].grounded = 0u;
        pinned.fighters[1].action_state = ActionState::Hitlag;
        pinned.fighters[1].hitlag_frames = 5u;

        step_frame(pinned, neutral, rules);
        EXPECT_EQ(pinned.fighters[0].pos, (Vec2{Fixed32::zero(), Fixed32::from_int(10)}));
        EXPECT_EQ(pinned.fighters[0].vel, Vec2::zero());
        EXPECT_EQ(pinned.fighters[1].pos, (Vec2{Fixed32::zero(), Fixed32::from_int(10)}));
        EXPECT_EQ(pinned.fighters[1].vel, Vec2::zero());
    }

    // 5. hazards_enabled == false -> 0 damage, 0 knockback, 0 waterfall pull across full 500f cycle on ALL 4 hazard stages
    {
        struct Probe {
            StageId sid;
            Vec2 pos;
            uint8_t grounded;
        };
        const std::array<Probe, 4> probes = {{
            {StageId::StarshipCruiser, Vec2{Fixed32::from_int(-19), Fixed32::from_int(-2)}, 0u},
            {StageId::NeonOverpass, Vec2{Fixed32::zero(), Fixed32::zero()}, 1u},
            {StageId::CalderaForge, Vec2{Fixed32::zero(), Fixed32::from_ratio(-32, 10)}, 0u},
            {StageId::CascadeGorge, Vec2{Fixed32::zero(), Fixed32::from_int(12)}, 0u},
        }};
        FrameInputs neutral{};
        for (const Probe& pr : probes) {
            GameState st = init_game_state(210u, 2u, roster, 3u, pr.sid, rules, false);
            EXPECT_EQ(st.stage.hazards_enabled, static_cast<uint8_t>(0u));
            for (int f = 0; f < 500; ++f) {
                st.fighters[0].pos = pr.pos;
                st.fighters[0].vel = Vec2::zero();
                st.fighters[0].grounded = pr.grounded;
                st.fighters[0].action_state = pr.grounded ? ActionState::Idle : ActionState::Fall;

                st.fighters[1].pos = Vec2{Fixed32::from_int(10), Fixed32::from_int(12)};
                st.fighters[1].vel = Vec2::zero();
                st.fighters[1].grounded = 0u;
                st.fighters[1].action_state = ActionState::Fall;

                step_frame(st, neutral, rules);
                EXPECT_EQ(st.fighters[0].damage, Fixed32::zero());
                EXPECT_EQ(st.fighters[0].knockback_vel, Vec2::zero());
                if (pr.sid == StageId::CascadeGorge) {
                    EXPECT_EQ(st.fighters[0].vel.y, st.fighters[1].vel.y);
                }
            }
        }
    }
}

EDGECASE_TEST(test_pass_5_3_review_fixes_sdi_pushbox_sanitizer_and_blockable_hazard) {
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };

    // 1. Important #3: apply_hitlag_sdi ejects fighter embedded in a doubly-shielded interior solid block
    {
        const SimRules rules = default_rules();
        GameState st = init_game_state(301u, 2u, roster, 3u, StageId::Spire, rules, true);
        const CharacterDef& cdef = rules.character(CharacterId::Base);
        // Spire solids[2] spans [-5, 5], top = -0.8, bottom = -1.6; both left & right seams shielded by solids[1]/[3]
        st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_ratio(-12, 10)};
        st.fighters[0].vel = Vec2::zero();
        st.fighters[0].knockback_vel = Vec2{Fixed32::from_ratio(30, 100), Fixed32::zero()};
        st.fighters[0].grounded = 0u;
        st.fighters[0].action_state = ActionState::Hitlag;
        st.fighters[0].hitlag_frames = 4u;
        st.fighters[0].prev_input = PlayerInput{};

        FrameInputs sdi_in{};
        sdi_in.players[0].stick_x = 127;  // Horizontal SDI inside shielded interior
        step_frame(st, sdi_in, rules);

        const Fixed32 fy = st.fighters[0].pos.y;
        const bool ejected_out = (fy >= Fixed32::from_ratio(-8, 10)) ||
                                 ((fy + cdef.ecb_height) <= Fixed32::from_ratio(-16, 10));
        EXPECT_TRUE(ejected_out);
    }

    // 2. Important #4: support_x_bounds pushbox expansion chains edge Y across 3+ sloped solids
    {
        SimRules rules = default_rules();
        StageDef& stg = rules.stages[static_cast<std::size_t>(StageId::Custom1)];
        stg = rules.stage(StageId::Arena);
        stg.solid_count = 3u;
        stg.solids[0] = SolidBlockDef{Fixed32::zero(), Fixed32::from_int(2), Fixed32::zero(), Fixed32::from_ratio(35, 100), Fixed32::from_int(-4), 0u};
        stg.solids[1] = SolidBlockDef{Fixed32::from_int(2), Fixed32::from_ratio(225, 100), Fixed32::from_ratio(35, 100), Fixed32::from_int(1), Fixed32::from_int(-4), 0u};
        stg.solids[2] = SolidBlockDef{Fixed32::from_ratio(225, 100), Fixed32::from_int(5), Fixed32::from_int(1), Fixed32::from_ratio(120, 100), Fixed32::from_int(-4), 0u};
        stg.floor_x_min = Fixed32::zero();
        stg.floor_x_max = Fixed32::from_int(5);

        // 6P stacked slightly left of P0 on solids[0] -> push_dx[0] = +0.35u (target x = 2.34 > 2.25 seam!)
        GameState st = init_game_state(302u, 6u, roster, 3u, StageId::Custom1, rules, false);
        const Fixed32 x0 = Fixed32::from_ratio(199, 100);
        const Fixed32 x_crowd = Fixed32::from_ratio(192, 100);
        st.fighters[0].pos = Vec2{x0, sample_solid_top_y(stg.solids[0], x0)};
        st.fighters[0].grounded = 1u;
        st.fighters[0].action_state = ActionState::Idle;
        for (std::size_t p = 1u; p < 6u; ++p) {
            st.fighters[p].pos = Vec2{x_crowd, sample_solid_top_y(stg.solids[0], x_crowd)};
            st.fighters[p].grounded = 1u;
            st.fighters[p].action_state = ActionState::Idle;
        }

        FrameInputs neutral{};
        step_frame(st, neutral, rules);
        // Before fix, out_max stopped at 2.25 (|1.00 - 0.35| = 0.65 > 0.60); after fix, expands cleanly to 5.0!
        EXPECT_TRUE(st.fighters[0].pos.x > Fixed32::from_ratio(228, 100));
    }

    // 3. Important #5: sanitize_stage_def clamps respawn_pos.x inside narrow (< 2.0u) single-solid stage
    {
        StageDef narrow = default_rules().stage(StageId::Arena);
        narrow.solid_count = 1u;
        narrow.solids[0] = SolidBlockDef{
            Fixed32::from_int(5), Fixed32::from_ratio(55, 10),
            Fixed32::zero(), Fixed32::zero(),
            Fixed32::from_int(-2), 0u};
        narrow.respawn_pos = Vec2{Fixed32::from_int(20), Fixed32::from_int(8)};
        sanitize_stage_def(narrow);
        EXPECT_TRUE(narrow.respawn_pos.x >= narrow.solids[0].x_min);
        EXPECT_TRUE(narrow.respawn_pos.x <= narrow.solids[0].x_max);
    }

    // 4. Blockable custom hazard (unblockable == 0u) drains shield in Case B without granting Case C escape invuln
    {
        SimRules rules = default_rules();
        StageDef& stg = rules.stages[static_cast<std::size_t>(StageId::Custom2)];
        stg = rules.stage(StageId::Arena);
        stg.hazard_count = 1u;
        stg.hazards[0] = StageHazardDef{
            HazardKind::LavaZone,
            static_cast<int8_t>(1),
            0u, 0u,  // unblockable = 0u (blockable!)
            Fixed32::from_int(-3), Fixed32::from_int(3),
            Fixed32::from_int(-1), Fixed32::from_int(3),
            0u, 0u, 1u, 0u,
            Fixed32::from_int(8), Fixed32::from_int(40), Fixed32::from_ratio(80, 100),
            degrees_to_bam(65), 0u,
            Fixed32::zero(), Fixed32::zero(),
        };
        sanitize_stage_def(stg);

        GameState st = init_game_state(304u, 2u, roster, 3u, StageId::Custom2, rules, true);
        st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        st.fighters[0].grounded = 1u;
        st.fighters[0].action_state = ActionState::Shield;
        const Fixed32 shield_before = st.fighters[0].shield_hp;

        FrameInputs hold_shield{};
        hold_shield.players[0].buttons = InputButton::Shield;
        step_frame(st, hold_shield, rules);
        EXPECT_EQ(st.fighters[0].damage, Fixed32::zero());
        EXPECT_TRUE(st.fighters[0].shield_hp < shield_before - Fixed32::from_int(5));
        EXPECT_EQ(st.fighters[0].invuln_frames, static_cast<uint16_t>(0u));
    }
}

EDGECASE_TEST(test_pass54_charge_punch_windup_cancels_release_and_armor) {
    const SimRules& rules = default_rules();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Titan, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };

    // 1. Charge windup, Shield/Roll/Jump/AirDodge cancel banking, and auto-bank at 100
    {
        GameState st = init_game_state(5401u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        st.fighters[1].pos = Vec2{Fixed32::from_int(8), Fixed32::zero()};

        FrameInputs sp{};
        sp.players[0].buttons = InputButton::Special;
        step_frame(st, sp, rules);
        EXPECT_EQ(st.fighters[0].action_state, ActionState::SpecialCharge);

        for (int f = 0; f < 10; ++f) {
            step_frame(st, FrameInputs{}, rules);
        }
        EXPECT_EQ(st.fighters[0].action_state, ActionState::SpecialCharge);
        EXPECT_EQ(st.fighters[0].special_charge, static_cast<uint8_t>(10u));

        // Shield cancel preserves charge
        FrameInputs sh{};
        sh.players[0].buttons = InputButton::Shield;
        step_frame(st, sh, rules);
        EXPECT_EQ(st.fighters[0].action_state, ActionState::Shield);
        EXPECT_EQ(st.fighters[0].special_charge, static_cast<uint8_t>(11u));

        // Release shield -> re-enter SpecialCharge -> Roll cancel
        step_frame(st, FrameInputs{}, rules);
        step_frame(st, sp, rules);
        for (int f = 0; f < 5; ++f) {
            step_frame(st, FrameInputs{}, rules);
        }
        FrameInputs roll{};
        roll.players[0].buttons = InputButton::Shield;
        roll.players[0].stick_x = 127;
        step_frame(st, roll, rules);
        EXPECT_EQ(st.fighters[0].action_state, ActionState::Roll);
        EXPECT_TRUE(st.fighters[0].special_charge >= static_cast<uint8_t>(16u));

        // Let roll finish -> Jump cancel from SpecialCharge
        for (int f = 0; f < 26; ++f) {
            step_frame(st, FrameInputs{}, rules);
        }
        step_frame(st, sp, rules);
        for (int f = 0; f < 5; ++f) {
            step_frame(st, FrameInputs{}, rules);
        }
        FrameInputs jmp{};
        jmp.players[0].buttons = InputButton::Jump;
        step_frame(st, jmp, rules);
        EXPECT_EQ(st.fighters[0].action_state, ActionState::Jumpsquat);
        const uint8_t banked = st.fighters[0].special_charge;
        EXPECT_TRUE(banked >= static_cast<uint8_t>(20u));

        // Airborne AirDodge cancel from SpecialCharge
        for (int f = 0; f < 8; ++f) {
            step_frame(st, FrameInputs{}, rules);
        }
        EXPECT_EQ(st.fighters[0].grounded, static_cast<uint8_t>(0u));
        step_frame(st, sp, rules);
        EXPECT_EQ(st.fighters[0].action_state, ActionState::SpecialCharge);
        for (int f = 0; f < 5; ++f) {
            step_frame(st, FrameInputs{}, rules);
        }
        FrameInputs ad{};
        ad.players[0].buttons = InputButton::Shield;
        ad.players[0].stick_x = 127;
        step_frame(st, ad, rules);
        EXPECT_EQ(st.fighters[0].action_state, ActionState::AirDodge);
        EXPECT_TRUE(st.fighters[0].vel.x > Fixed32::from_ratio(40, 100));
        EXPECT_TRUE(st.fighters[0].special_charge > banked);
    }

    // 2. Auto-bank at 100 vs Manual release on exact frame 100, and 0% vs 100% damage/KB scaling
    {
        // Auto-bank at 100
        GameState ab = init_game_state(5402u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        ab.fighters[0].special_charge = 98u;
        FrameInputs sp{};
        sp.players[0].buttons = InputButton::Special;
        step_frame(ab, sp, rules);
        EXPECT_EQ(ab.fighters[0].action_state, ActionState::SpecialCharge);
        step_frame(ab, FrameInputs{}, rules);  // 99
        step_frame(ab, FrameInputs{}, rules);  // 100 -> auto-bank to Idle
        EXPECT_EQ(ab.fighters[0].special_charge, static_cast<uint8_t>(100u));
        EXPECT_EQ(ab.fighters[0].action_state, ActionState::Idle);

        // Manual release on exact frame charge reaches 100 unleashes instead of banking
        GameState mr = init_game_state(5403u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        mr.fighters[0].special_charge = 92u;
        step_frame(mr, sp, rules);
        for (int f = 0; f < 7; ++f) {
            step_frame(mr, FrameInputs{}, rules);  // charge -> 99, state_frame -> 7
        }
        step_frame(mr, sp, rules);  // charge -> 100 + Special pressed on frame 8 >= 6 -> Attack!
        EXPECT_EQ(mr.fighters[0].action_state, ActionState::Attack);
        EXPECT_EQ(mr.fighters[0].release_charge, static_cast<uint8_t>(100u));
        EXPECT_EQ(mr.fighters[0].special_charge, static_cast<uint8_t>(0u));

        // Full-charge hit deals 24% vs uncharged immediate release (~13%)
        GameState low = init_game_state(5404u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        low.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        low.fighters[0].facing = 1;
        low.fighters[1].pos = Vec2{Fixed32::from_ratio(16, 10), Fixed32::zero()};
        low.fighters[1].facing = -1;
        step_frame(low, sp, rules);
        for (int f = 0; f < 6; ++f) {
            step_frame(low, FrameInputs{}, rules);
        }
        step_frame(low, sp, rules);  // Release at low charge (~7%)
        for (int f = 0; f < 24; ++f) {
            step_frame(low, FrameInputs{}, rules);
        }

        GameState full = init_game_state(5405u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        full.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        full.fighters[0].facing = 1;
        full.fighters[0].special_charge = 100u;
        full.fighters[1].pos = Vec2{Fixed32::from_ratio(16, 10), Fixed32::zero()};
        full.fighters[1].facing = -1;
        step_frame(full, sp, rules);  // Immediate full-charge Attack!
        EXPECT_EQ(full.fighters[0].action_state, ActionState::Attack);
        EXPECT_EQ(full.fighters[0].release_charge, static_cast<uint8_t>(100u));
        for (int f = 0; f < 24; ++f) {
            step_frame(full, FrameInputs{}, rules);
        }
        EXPECT_TRUE(low.fighters[1].damage >= Fixed32::from_int(10));
        EXPECT_EQ(full.fighters[1].damage, Fixed32::from_int(24));
        EXPECT_TRUE(full.fighters[1].damage > low.fighters[1].damage);
        EXPECT_TRUE(full.fighters[1].knockback_vel.length() > low.fighters[1].knockback_vel.length());
    }

    // 3. Heavy Armor tanks light Jab (50% dmg + kSpecialFlagArmorHit, stays Attack), breaks on >= 150 KB, Grab bypasses, KO clears
    {
        GameState arm = init_game_state(5406u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        arm.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        arm.fighters[0].facing = 1;
        arm.fighters[0].special_charge = 100u;
        arm.fighters[1].pos = Vec2{Fixed32::from_ratio(11, 10), Fixed32::zero()};
        arm.fighters[1].facing = -1;

        FrameInputs sp{};
        sp.players[0].buttons = InputButton::Special;
        step_frame(arm, sp, rules);  // Attack frame 0 -> 1
        for (int f = 0; f < 6; ++f) {
            step_frame(arm, FrameInputs{}, rules);
        }
        // Now Titan is approaching armor window (frames 8..19); Base starts 3f Jab
        FrameInputs jab{};
        jab.players[1].buttons = InputButton::Attack;
        step_frame(arm, jab, rules);
        bool saw_armor_tank = false;
        for (int f = 0; f < 6; ++f) {
            step_frame(arm, FrameInputs{}, rules);
            if ((arm.fighters[0].special_flags & kSpecialFlagArmorHit) != 0u) {
                saw_armor_tank = true;
                EXPECT_EQ(arm.fighters[0].action_state, ActionState::Attack);
                EXPECT_EQ(arm.fighters[0].damage, Fixed32::from_int(2));  // 50% of 4% Jab
            }
        }
        EXPECT_TRUE(saw_armor_tank);

        // Armor breaks on >= 150 KB hit (Titan at high damage struck by ForwardStrong)
        GameState brk = init_game_state(5407u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        brk.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        brk.fighters[0].facing = 1;
        brk.fighters[0].damage = Fixed32::from_int(140);
        brk.fighters[0].special_charge = 100u;
        brk.fighters[1].pos = Vec2{Fixed32::from_ratio(11, 10), Fixed32::zero()};
        brk.fighters[1].facing = -1;
        // Start Base FStrong first (active frames 12..15) so it hits Titan during armor window (frames 8..19)
        FrameInputs fs{};
        fs.players[1].buttons = InputButton::Attack;
        fs.players[1].stick_x = -127;
        step_frame(brk, fs, rules);
        step_frame(brk, FrameInputs{}, rules);
        step_frame(brk, FrameInputs{}, rules);
        step_frame(brk, sp, rules);
        bool armor_broken = false;
        for (int f = 0; f < 16; ++f) {
            step_frame(brk, FrameInputs{}, rules);
            if (brk.fighters[0].action_state == ActionState::Hitlag ||
                brk.fighters[0].action_state == ActionState::Hitstun) {
                armor_broken = true;
                EXPECT_EQ(brk.fighters[0].release_charge, static_cast<uint8_t>(0u));
                EXPECT_EQ(static_cast<uint8_t>(brk.fighters[0].special_flags & kSpecialFlagArmor), static_cast<uint8_t>(0u));
                break;
            }
        }
        EXPECT_TRUE(armor_broken);

        // Grab bypasses armor cleanly and clears armor flags
        GameState grb = init_game_state(5408u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        grb.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        grb.fighters[0].facing = 1;
        grb.fighters[0].special_charge = 100u;
        grb.fighters[1].pos = Vec2{Fixed32::from_ratio(95, 100), Fixed32::zero()};
        grb.fighters[1].facing = -1;
        step_frame(grb, sp, rules);
        for (int f = 0; f < 4; ++f) {
            step_frame(grb, FrameInputs{}, rules);
        }
        FrameInputs gr{};
        gr.players[1].buttons = InputButton::Grab;
        step_frame(grb, gr, rules);
        bool was_grabbed = false;
        for (int f = 0; f < 10; ++f) {
            step_frame(grb, FrameInputs{}, rules);
            if (grb.fighters[0].action_state == ActionState::Grabbed) {
                was_grabbed = true;
                EXPECT_EQ(grb.fighters[0].release_charge, static_cast<uint8_t>(0u));
                EXPECT_EQ(static_cast<uint8_t>(grb.fighters[0].special_flags & kSpecialFlagArmor), static_cast<uint8_t>(0u));
                break;
            }
        }
        EXPECT_TRUE(was_grabbed);

        // Blast-zone KO clears special_charge, release_charge, copied_character, special_flags
        GameState ko = init_game_state(5409u, 2u, roster, 2u, StageId::FinalGrid, rules, false);
        ko.fighters[0].special_charge = 85u;
        ko.fighters[0].release_charge = 40u;
        ko.fighters[0].copied_character = static_cast<int8_t>(CharacterId::Blitz);
        ko.fighters[0].special_flags = kSpecialFlagArmor;
        ko.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_int(-50)};
        step_frame(ko, FrameInputs{}, rules);
        EXPECT_EQ(ko.fighters[0].special_charge, static_cast<uint8_t>(0u));
        EXPECT_EQ(ko.fighters[0].release_charge, static_cast<uint8_t>(0u));
        EXPECT_EQ(ko.fighters[0].copied_character, static_cast<int8_t>(-1));
        EXPECT_EQ(ko.fighters[0].special_flags, static_cast<uint8_t>(0u));
    }
}

EDGECASE_TEST(test_pass54_seismic_wave_slopes_low_platform_wall_and_ledge) {
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Quake, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };

    // 1. Climbs StarshipCruiser sloped dorsal fin smoothly
    {
        const SimRules& rules = default_rules();
        GameState st = init_game_state(5410u, 2u, roster, 3u, StageId::StarshipCruiser, rules, false);
        const StageDef& cruiser = rules.stage(StageId::StarshipCruiser);
        const Fixed32 start_x = Fixed32::from_int(-5);
        st.fighters[0].pos = Vec2{start_x, sample_solid_top_y(cruiser.solids[0], start_x)};
        st.fighters[0].grounded = 1u;
        st.fighters[0].facing = 1;
        st.fighters[1].pos = Vec2{Fixed32::from_int(14), Fixed32::from_int(6)};

        FrameInputs sp{};
        sp.players[0].buttons = InputButton::Special;
        step_frame(st, sp, rules);

        Fixed32 min_wave_y = Fixed32::from_int(100);
        Fixed32 max_wave_y = Fixed32::from_int(-100);
        bool saw_seismic = false;
        for (int f = 0; f < 45; ++f) {
            step_frame(st, FrameInputs{}, rules);
            for (const ProjectileState& p : st.projectiles) {
                if (p.active != 0u && p.owner == 0 && proj_is_seismic(p)) {
                    saw_seismic = true;
                    EXPECT_EQ(proj_source_char(p), CharacterId::Quake);
                    if (p.pos.y < min_wave_y) min_wave_y = p.pos.y;
                    if (p.pos.y > max_wave_y) max_wave_y = p.pos.y;
                }
            }
        }
        EXPECT_TRUE(saw_seismic);
        EXPECT_TRUE((max_wave_y - min_wave_y) >= Fixed32::from_ratio(50, 100));
    }

    // 2. Review Focus #4: SeismicWave riding floor under a low pass-through platform (y=0.70) does NOT teleport up
    {
        auto custom_rules = std::make_unique<SimRules>(default_rules());
        StageDef& stg = custom_rules->stages[static_cast<std::size_t>(StageId::Custom1)];
        stg = custom_rules->stage(StageId::FinalGrid);
        stg.platform_count = 1u;
        stg.platforms[0] = PlatformDef{Fixed32::from_int(-2), Fixed32::from_int(6), Fixed32::from_ratio(70, 100)};
        sanitize_stage_def(stg);

        GameState st = init_game_state(5411u, 2u, roster, 3u, StageId::Custom1, *custom_rules, false);
        st.fighters[0].pos = Vec2{Fixed32::from_int(-5), Fixed32::zero()};
        st.fighters[0].facing = 1;
        st.fighters[1].pos = Vec2{Fixed32::from_int(9), Fixed32::from_int(5)};

        FrameInputs sp{};
        sp.players[0].buttons = InputButton::Special;
        step_frame(st, sp, *custom_rules);
        bool passed_under_plat = false;
        for (int f = 0; f < 45; ++f) {
            step_frame(st, FrameInputs{}, *custom_rules);
            for (const ProjectileState& p : st.projectiles) {
                if (p.active != 0u && proj_is_seismic(p)) {
                    EXPECT_TRUE(p.pos.y <= Fixed32::from_ratio(50, 100));
                    if (p.pos.x >= Fixed32::zero() && p.pos.x <= Fixed32::from_int(4)) {
                        passed_under_plat = true;
                    }
                }
            }
        }
        EXPECT_TRUE(passed_under_plat);
    }

    // 3. Expires on tall cliff wall (> 0.90u step) and drops under gravity off ledge
    {
        auto custom_rules = std::make_unique<SimRules>(default_rules());
        StageDef& stg = custom_rules->stages[static_cast<std::size_t>(StageId::Custom2)];
        stg = custom_rules->stage(StageId::FinalGrid);
        stg.solid_count = 2u;
        stg.solids[0] = SolidBlockDef{Fixed32::from_int(-8), Fixed32::from_int(2), Fixed32::zero(), Fixed32::zero(), Fixed32::from_int(-4), 0u};
        stg.solids[1] = SolidBlockDef{Fixed32::from_int(2), Fixed32::from_int(6), Fixed32::from_int(3), Fixed32::from_int(3), Fixed32::from_int(-4), 0u};
        sanitize_stage_def(stg);

        // Shoot right into tall wall at x = 2 -> must expire cleanly
        GameState wall_st = init_game_state(5412u, 2u, roster, 3u, StageId::Custom2, *custom_rules, false);
        wall_st.fighters[0].pos = Vec2{Fixed32::from_int(-2), Fixed32::zero()};
        wall_st.fighters[0].facing = 1;
        wall_st.fighters[1].pos = Vec2{Fixed32::from_int(5), Fixed32::from_int(3)};
        FrameInputs sp{};
        sp.players[0].buttons = InputButton::Special;
        step_frame(wall_st, sp, *custom_rules);
        bool spawned = false;
        bool expired_at_wall = false;
        for (int f = 0; f < 40; ++f) {
            step_frame(wall_st, FrameInputs{}, *custom_rules);
            bool any_active = false;
            for (const ProjectileState& p : wall_st.projectiles) {
                if (p.active != 0u && proj_is_seismic(p)) {
                    spawned = true;
                    any_active = true;
                    EXPECT_TRUE(p.pos.x < Fixed32::from_ratio(25, 10));
                }
            }
            if (spawned && !any_active) {
                expired_at_wall = true;
                break;
            }
        }
        EXPECT_TRUE(spawned);
        EXPECT_TRUE(expired_at_wall);

        // Shoot left off ledge x = -8 -> must drop under gravity below y = 0
        GameState ledge_st = init_game_state(5413u, 2u, roster, 3u, StageId::Custom2, *custom_rules, false);
        ledge_st.fighters[0].pos = Vec2{Fixed32::from_int(-5), Fixed32::zero()};
        ledge_st.fighters[0].facing = -1;
        ledge_st.fighters[1].pos = Vec2{Fixed32::from_int(5), Fixed32::from_int(3)};
        step_frame(ledge_st, sp, *custom_rules);
        bool fell_off_ledge = false;
        for (int f = 0; f < 50; ++f) {
            step_frame(ledge_st, FrameInputs{}, *custom_rules);
            for (const ProjectileState& p : ledge_st.projectiles) {
                if (p.active != 0u && proj_is_seismic(p) && p.pos.x < Fixed32::from_int(-8) &&
                    p.pos.y < Fixed32::zero() && p.vel.y < Fixed32::zero()) {
                    fell_off_ledge = true;
                }
            }
        }
        EXPECT_TRUE(fell_off_ledge);
    }
}

EDGECASE_TEST(test_pass54_inhale_copy_swallow_recovery_full_pool_and_discard) {
    const SimRules& rules = default_rules();

    // 1. Review Focus #1: Swallowing Striker copies Striker without morphing mid-recovery into Power Punch
    {
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Zephyr, CharacterId::Striker, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(5420u, 3u, roster, 3u, StageId::FinalGrid, rules, false);
        st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        st.fighters[0].facing = 1;
        st.fighters[1].pos = Vec2{Fixed32::from_ratio(16, 10), Fixed32::zero()};
        st.fighters[1].facing = -1;
        // Bystander standing right in front of Zephyr to detect any accidental frame-31 Striker Power Punch
        st.fighters[2].pos = Vec2{Fixed32::from_ratio(11, 10), Fixed32::zero()};
        st.fighters[2].facing = -1;
        st.fighters[2].action_state = ActionState::Shield;

        FrameInputs sp{};
        sp.players[0].buttons = InputButton::Special;
        sp.players[2].buttons = InputButton::Shield;
        step_frame(st, sp, rules);

        bool captured = false;
        bool swallowed = false;
        Fixed32 shield_before_recovery = st.fighters[2].shield_hp;
        for (int f = 0; f < 45; ++f) {
            FrameInputs hold{};
            hold.players[2].buttons = InputButton::Shield;
            if (st.fighters[0].action_state == ActionState::InhaleCarry &&
                st.fighters[0].special_phase == 0u) {
                captured = true;
                if (st.fighters[0].state_frame >= 10u) {
                    hold.players[0].stick_y = -127;  // Down -> Swallow & Copy
                }
            }
            step_frame(st, hold, rules);
            if (!swallowed && st.fighters[0].copied_character == static_cast<int8_t>(CharacterId::Striker)) {
                swallowed = true;
                EXPECT_EQ(static_cast<uint8_t>(st.fighters[0].special_flags & kSpecialFlagUsingCopy), static_cast<uint8_t>(0u));
                EXPECT_TRUE((st.fighters[0].special_flags & kSpecialFlagCopyBurst) != 0u);
                EXPECT_EQ(st.fighters[1].damage, Fixed32::from_int(5));
                shield_before_recovery = st.fighters[2].shield_hp;
            }
            if (swallowed) {
                EXPECT_EQ(static_cast<uint8_t>(st.fighters[0].special_flags & kSpecialFlagUsingCopy), static_cast<uint8_t>(0u));
            }
        }
        EXPECT_TRUE(captured);
        EXPECT_TRUE(swallowed);
        // Bystander shield must NOT take Striker's 25% Power Punch damage during Zephyr's recovery
        EXPECT_TRUE(st.fighters[2].shield_hp > shield_before_recovery - Fixed32::from_int(5));
    }

    // 2. Zephyr copies Titan (ChargePunch) & Quake (SeismicWave), and inhaling Zephyr does not loop
    {
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Zephyr, CharacterId::Titan, CharacterId::Quake,
            CharacterId::Zephyr, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(5421u, 4u, roster, 3u, StageId::FinalGrid, rules, false);
        st.fighters[0].copied_character = static_cast<int8_t>(CharacterId::Titan);
        st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        st.fighters[1].pos = Vec2{Fixed32::from_int(8), Fixed32::zero()};
        st.fighters[2].pos = Vec2{Fixed32::from_int(-8), Fixed32::zero()};
        st.fighters[3].pos = Vec2{Fixed32::from_int(4), Fixed32::zero()};

        // Copied Titan ChargePunch enters SpecialCharge with kSpecialFlagUsingCopy latched
        FrameInputs sp{};
        sp.players[0].buttons = InputButton::Special;
        step_frame(st, sp, rules);
        EXPECT_EQ(st.fighters[0].action_state, ActionState::SpecialCharge);
        EXPECT_TRUE((st.fighters[0].special_flags & kSpecialFlagUsingCopy) != 0u);
        for (int f = 0; f < 7; ++f) {
            step_frame(st, FrameInputs{}, rules);
        }
        EXPECT_TRUE(st.fighters[0].special_charge >= static_cast<uint8_t>(7u));
        step_frame(st, sp, rules);  // Release copied ChargePunch
        EXPECT_EQ(st.fighters[0].action_state, ActionState::Attack);
        EXPECT_TRUE((st.fighters[0].special_flags & kSpecialFlagUsingCopy) != 0u);
        EXPECT_TRUE(st.fighters[0].release_charge >= static_cast<uint8_t>(7u));

        // Copied Quake spawns SeismicWave with source_char == Quake & owner == 0
        GameState qst = init_game_state(5422u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        qst.fighters[0].copied_character = static_cast<int8_t>(CharacterId::Quake);
        qst.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        qst.fighters[0].facing = 1;
        qst.fighters[1].pos = Vec2{Fixed32::from_int(8), Fixed32::zero()};
        step_frame(qst, sp, rules);
        bool saw_copied_wave = false;
        for (int f = 0; f < 20; ++f) {
            step_frame(qst, FrameInputs{}, rules);
            for (const ProjectileState& p : qst.projectiles) {
                if (p.active != 0u && p.owner == 0 && proj_is_seismic(p)) {
                    saw_copied_wave = true;
                    EXPECT_EQ(proj_source_char(p), CharacterId::Quake);
                }
            }
        }
        EXPECT_TRUE(saw_copied_wave);

        // Inhaling another Zephyr captures into InhaleCarry; swallowing does NOT set copied_character
        GameState zz = init_game_state(5423u, 2u,
            {CharacterId::Zephyr, CharacterId::Zephyr, CharacterId::Base, CharacterId::Base, CharacterId::Base, CharacterId::Base},
            3u, StageId::FinalGrid, rules, false);
        zz.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        zz.fighters[0].facing = 1;
        zz.fighters[1].pos = Vec2{Fixed32::from_ratio(11, 10), Fixed32::zero()};
        zz.fighters[1].facing = -1;
        step_frame(zz, sp, rules);
        for (int f = 0; f < 35; ++f) {
            FrameInputs fi{};
            if (zz.fighters[0].action_state == ActionState::InhaleCarry &&
                zz.fighters[0].special_phase == 0u &&
                zz.fighters[0].state_frame >= 10u) {
                fi.players[0].stick_y = -127;
            }
            step_frame(zz, fi, rules);
        }
        EXPECT_EQ(zz.fighters[0].copied_character, static_cast<int8_t>(-1));
        EXPECT_EQ(zz.fighters[1].damage, Fixed32::from_int(5));
    }

    // 3. Review Focus #3: Swallowing projectile at 16/16 full pool heals 4% & spawns SpitStar in place without frame-0 self-hit
    {
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Zephyr, CharacterId::Base, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(5424u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        st.fighters[0].facing = 1;
        st.fighters[0].damage = Fixed32::from_int(20);
        st.fighters[1].pos = Vec2{Fixed32::from_int(8), Fixed32::zero()};
        st.fighters[1].facing = -1;

        // Fill all 16 projectile slots; slot 15 is right in front of Zephyr's mouth
        for (std::size_t p = 0; p < kMaxProjectiles; ++p) {
            st.projectiles[p].active = 1u;
            st.projectiles[p].owner = 1;
            st.projectiles[p].facing = -1;
            st.projectiles[p].move_id = static_cast<uint16_t>(MoveId::NeutralSpecialProjectile);
            st.projectiles[p].flags = make_proj_flags(CharacterId::Base, 0u);
            st.projectiles[p].lifetime_frames = 80u;
            st.projectiles[p].pos = Vec2{Fixed32::from_int(-12), Fixed32::from_int(6)};
            st.projectiles[p].vel = Vec2{Fixed32::zero(), Fixed32::zero()};
        }
        st.projectiles[15].pos = Vec2{Fixed32::from_ratio(14, 10), Fixed32::from_ratio(7, 10)};
        st.projectiles[15].vel = Vec2{Fixed32::from_ratio(-10, 100), Fixed32::zero()};

        FrameInputs sp{};
        sp.players[0].buttons = InputButton::Special;
        step_frame(st, sp, rules);
        bool spawned_star = false;
        for (int f = 0; f < 10; ++f) {
            step_frame(st, FrameInputs{}, rules);
            if (proj_is_spit_star(st.projectiles[15])) {
                spawned_star = true;
                EXPECT_EQ(st.projectiles[15].owner, static_cast<int8_t>(0));
                EXPECT_EQ(st.projectiles[15].facing, static_cast<int8_t>(1));
                EXPECT_TRUE(st.projectiles[15].vel.x > Fixed32::zero());
                EXPECT_EQ(st.fighters[0].damage, Fixed32::from_int(16));  // 20 - 4 heal!
                break;
            }
        }
        EXPECT_TRUE(spawned_star);
    }

    // 4. Manual Shield+Down+Special discard (not shadowed by SpotDodge), heavy-hit (>=85 KB) loss, final-stock KO clear
    {
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Zephyr, CharacterId::Titan, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState ds = init_game_state(5425u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        ds.fighters[0].copied_character = static_cast<int8_t>(CharacterId::Titan);
        ds.fighters[0].special_charge = 50u;
        ds.fighters[0].action_state = ActionState::Shield;
        ds.fighters[0].flick_tap_y = 2u;  // Would trigger SpotDodge if discard didn't take priority!

        FrameInputs disc{};
        disc.players[0].buttons = InputButton::Shield | InputButton::Special;
        disc.players[0].stick_y = -127;
        step_frame(ds, disc, rules);
        EXPECT_EQ(ds.fighters[0].action_state, ActionState::Idle);
        EXPECT_EQ(ds.fighters[0].copied_character, static_cast<int8_t>(-1));
        EXPECT_EQ(ds.fighters[0].special_charge, static_cast<uint8_t>(0u));
        EXPECT_TRUE((ds.fighters[0].special_flags & kSpecialFlagCopyBurst) != 0u);

        // Heavy hit (>= 85 KB) knocks copy loose
        GameState hh = init_game_state(5426u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        hh.fighters[0].copied_character = static_cast<int8_t>(CharacterId::Blitz);
        hh.fighters[0].damage = Fixed32::from_int(70);
        hh.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        hh.fighters[1].pos = Vec2{Fixed32::from_ratio(14, 10), Fixed32::zero()};
        hh.fighters[1].facing = -1;
        FrameInputs fs{};
        fs.players[1].buttons = InputButton::Attack;
        fs.players[1].stick_x = -127;
        step_frame(hh, fs, rules);
        bool lost_copy = false;
        for (int f = 0; f < 22; ++f) {
            step_frame(hh, FrameInputs{}, rules);
            if (hh.fighters[0].copied_character == static_cast<int8_t>(-1) &&
                (hh.fighters[0].special_flags & kSpecialFlagCopyBurst) != 0u) {
                lost_copy = true;
                break;
            }
        }
        EXPECT_TRUE(lost_copy);

        // Final-stock KO (stocks == 1 -> 0) clears copied_character too
        GameState fko = init_game_state(5427u, 2u, roster, 1u, StageId::FinalGrid, rules, false);
        fko.fighters[0].copied_character = static_cast<int8_t>(CharacterId::Quake);
        fko.fighters[0].special_charge = 40u;
        fko.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_int(-50)};
        step_frame(fko, FrameInputs{}, rules);
        EXPECT_EQ(fko.fighters[0].active, static_cast<uint8_t>(0u));
        EXPECT_EQ(fko.fighters[0].copied_character, static_cast<int8_t>(-1));
        EXPECT_EQ(fko.fighters[0].special_charge, static_cast<uint8_t>(0u));
    }
}

EDGECASE_TEST(test_pass54_reflector_deflect_ping_pong_jump_cancel_and_hitlag_flag_clear) {
    const SimRules& rules = default_rules();

    // 1. Blitz reflects Quake's SeismicWave (preserves source_char=Quake, boosts vel -1.35x & dmg 1.25x) + Review Focus #2 (1-tick flag clears during hitlag)
    {
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Blitz, CharacterId::Quake, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(5430u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        st.fighters[0].facing = 1;
        st.fighters[1].pos = Vec2{Fixed32::from_int(3), Fixed32::zero()};
        st.fighters[1].facing = -1;

        st.projectiles[0].active = 1u;
        st.projectiles[0].owner = 1;
        st.projectiles[0].facing = -1;
        st.projectiles[0].move_id = static_cast<uint16_t>(MoveId::NeutralSpecialProjectile);
        st.projectiles[0].flags = make_proj_flags(CharacterId::Quake, kProjFlagSeismicWave);
        st.projectiles[0].pos = Vec2{Fixed32::from_ratio(80, 100), Fixed32::from_ratio(35, 100)};
        st.projectiles[0].vel = Vec2{Fixed32::from_ratio(-34, 100), Fixed32::zero()};
        st.projectiles[0].lifetime_frames = 30u;

        FrameInputs dn_b{};
        dn_b.players[0].buttons = InputButton::Special;
        dn_b.players[0].stick_y = -127;
        step_frame(st, dn_b, rules);
        EXPECT_EQ(st.projectiles[0].owner, static_cast<int8_t>(0));
        EXPECT_EQ(st.projectiles[0].facing, static_cast<int8_t>(1));
        EXPECT_TRUE(proj_is_reflected(st.projectiles[0]));
        EXPECT_TRUE(proj_is_seismic(st.projectiles[0]));
        EXPECT_EQ(proj_source_char(st.projectiles[0]), CharacterId::Quake);
        EXPECT_TRUE(st.projectiles[0].vel.x > Fixed32::from_ratio(44, 100));
        EXPECT_TRUE(st.projectiles[0].lifetime_frames >= 45u);
        EXPECT_TRUE((st.fighters[0].special_flags & kSpecialFlagReflectBurst) != 0u);
        EXPECT_TRUE(st.fighters[0].hitlag_frames >= 4u);

        // Review Focus #2: next tick clears kSpecialFlagReflectBurst even while hitlag_frames > 0!
        step_frame(st, FrameInputs{}, rules);
        EXPECT_TRUE(st.fighters[0].hitlag_frames > 0u);
        EXPECT_EQ(static_cast<uint8_t>(st.fighters[0].special_flags & kSpecialFlagReflectBurst), static_cast<uint8_t>(0u));

        // Let reflected SeismicWave travel into Quake and deal boosted 1.25x damage (12 -> 15%)
        for (int f = 0; f < 16; ++f) {
            step_frame(st, FrameInputs{}, rules);
        }
        EXPECT_EQ(st.fighters[1].damage, Fixed32::from_int(15));
    }

    // 2. Double-reflector ping-pong clamps speed cleanly at <= 1.80 without overflow, and reflects SpitStar
    {
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Blitz, CharacterId::Blitz, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState pp = init_game_state(5431u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        pp.fighters[0].pos = Vec2{Fixed32::from_ratio(-10, 10), Fixed32::zero()};
        pp.fighters[0].facing = 1;
        pp.fighters[1].pos = Vec2{Fixed32::from_ratio(10, 10), Fixed32::zero()};
        pp.fighters[1].facing = -1;

        pp.projectiles[0].active = 1u;
        pp.projectiles[0].owner = 1;
        pp.projectiles[0].facing = -1;
        pp.projectiles[0].move_id = static_cast<uint16_t>(MoveId::NeutralSpecialProjectile);
        pp.projectiles[0].flags = make_proj_flags(CharacterId::Zephyr, kProjFlagSpitStar);
        pp.projectiles[0].pos = Vec2{Fixed32::from_ratio(-20, 100), Fixed32::from_ratio(75, 100)};
        pp.projectiles[0].vel = Vec2{Fixed32::from_ratio(-160, 100), Fixed32::zero()};
        pp.projectiles[0].lifetime_frames = 50u;

        FrameInputs dn_b{};
        dn_b.players[0].buttons = InputButton::Special;
        dn_b.players[0].stick_y = -127;
        dn_b.players[1].buttons = InputButton::Special;
        dn_b.players[1].stick_y = -127;
        step_frame(pp, dn_b, rules);
        EXPECT_EQ(pp.projectiles[0].owner, static_cast<int8_t>(0));
        EXPECT_TRUE(proj_is_spit_star(pp.projectiles[0]));
        EXPECT_TRUE(proj_is_reflected(pp.projectiles[0]));
        EXPECT_EQ(pp.projectiles[0].vel.x, Fixed32::from_ratio(180, 100));  // Clamped!
    }

    // 3. Jump-cancel frames 4..18 and brief aerial reflector-stall (vel.y >= -0.05) on frames 1..6
    {
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Blitz, CharacterId::Base, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState jc = init_game_state(5432u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        jc.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        jc.fighters[1].pos = Vec2{Fixed32::from_int(8), Fixed32::zero()};

        FrameInputs dn_b{};
        dn_b.players[0].buttons = InputButton::Special;
        dn_b.players[0].stick_y = -127;
        step_frame(jc, dn_b, rules);
        for (int f = 0; f < 4; ++f) {
            step_frame(jc, FrameInputs{}, rules);
        }
        FrameInputs jmp{};
        jmp.players[0].buttons = InputButton::Jump;
        step_frame(jc, jmp, rules);
        EXPECT_EQ(jc.fighters[0].action_state, ActionState::Jumpsquat);
        EXPECT_EQ(static_cast<uint8_t>(jc.fighters[0].special_flags & kSpecialFlagReflector), static_cast<uint8_t>(0u));

        // Airborne reflector-stall clamps downward velocity >= -0.05 on frames 1..6
        GameState air = init_game_state(5433u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        air.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_int(5)};
        air.fighters[0].vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(-50, 100)};
        air.fighters[0].grounded = 0u;
        air.fighters[0].action_state = ActionState::Fall;
        step_frame(air, dn_b, rules);
        EXPECT_TRUE(air.fighters[0].vel.y >= Fixed32::from_ratio(-5, 100));
        step_frame(air, FrameInputs{}, rules);
        EXPECT_TRUE(air.fighters[0].vel.y >= Fixed32::from_ratio(-5, 100));
    }
}

EDGECASE_TEST(test_pass54_review_fix_airborne_inhale_pull_clamps_against_solid_walls) {
    // Important #2: Airborne opponent pulled by InhaleCopy across a tall solid wall must stay outside the solid
    auto custom_rules = std::make_unique<SimRules>(default_rules());
    StageDef& stg = custom_rules->stages[static_cast<std::size_t>(StageId::Custom1)];
    stg = custom_rules->stage(StageId::FinalGrid);
    stg.solid_count = 2u;
    stg.solids[0] = SolidBlockDef{
        Fixed32::from_int(-10), Fixed32::from_int(10),
        Fixed32::zero(), Fixed32::zero(), Fixed32::from_int(-4), 0u};
    // Raised solid pillar at x in [0.5, 1.5], y in [0.0, 4.0] between Zephyr and airborne Base
    stg.solids[1] = SolidBlockDef{
        Fixed32::from_ratio(5, 10), Fixed32::from_ratio(15, 10),
        Fixed32::from_int(4), Fixed32::from_int(4), Fixed32::zero(), 0u};
    sanitize_stage_def(stg);

    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Zephyr, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };
    GameState st = init_game_state(5490u, 2u, roster, 3u, StageId::Custom1, *custom_rules, false);
    const CharacterDef& base_def = custom_rules->character(CharacterId::Base);
    st.fighters[0].pos = Vec2{Fixed32::from_ratio(-2, 10), Fixed32::zero()};
    st.fighters[0].facing = 1;
    // Airborne Base just to the right of the solid pillar right wall (1.5 + ecb_half_width = 1.90)
    const Fixed32 right_wall = stg.solids[1].x_max + base_def.ecb_half_width;
    st.fighters[1].pos = Vec2{right_wall + Fixed32::from_ratio(5, 100), Fixed32::from_ratio(12, 10)};
    st.fighters[1].vel = Vec2::zero();
    st.fighters[1].grounded = 0u;
    st.fighters[1].action_state = ActionState::Fall;

    FrameInputs sp{};
    sp.players[0].buttons = InputButton::Special;
    step_frame(st, sp, *custom_rules);
    for (int f = 0; f < 10; ++f) {
        step_frame(st, FrameInputs{}, *custom_rules);
        // Must NEVER penetrate left of right_wall while vertically overlapping the solid pillar [0..4]
        if (st.fighters[1].pos.y < stg.solids[1].top_y_right &&
            (st.fighters[1].pos.y + base_def.ecb_height) > stg.solids[1].bottom_y) {
            EXPECT_TRUE(st.fighters[1].pos.x >= right_wall);
        }
    }
}

EDGECASE_TEST(test_pass62_vanguard_multihit_rise_and_counter_riposte) {
    const SimRules& rules = default_rules();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };

    // 1. MultiHitRise 2-hit link (f4..7 scoop 4% + f8..17 uppercut 9% = 13%) + helpless Fall
    {
        GameState st = init_game_state(6201u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        st.fighters[0].facing = 1;
        st.fighters[1].pos = Vec2{Fixed32::from_ratio(55, 100), Fixed32::zero()};
        st.fighters[1].facing = -1;

        FrameInputs up_b{};
        up_b.players[0].stick_y = 127;
        up_b.players[0].buttons = InputButton::Special;
        step_frame(st, up_b, rules);
        int hit_jumps = 0;
        bool saw_helpless = false;
        Fixed32 prev_dmg = Fixed32::zero();
        for (int f = 0; f < 55; ++f) {
            step_frame(st, FrameInputs{}, rules);
            if (st.fighters[1].damage > prev_dmg) {
                ++hit_jumps;
                prev_dmg = st.fighters[1].damage;
            }
            if (st.fighters[0].helpless != 0u) {
                saw_helpless = true;
            }
        }
        EXPECT_EQ(hit_jumps, 2);
        EXPECT_EQ(st.fighters[1].damage, Fixed32::from_int(13));
        EXPECT_TRUE(saw_helpless);
    }

    // 2. CounterRiposte: melee trigger negates damage, sets burst + invuln + scaled riposte, Grab beats counter
    {
        GameState st = init_game_state(6202u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        st.fighters[0].facing = -1;  // Intentionally facing away to verify facing snap!
        st.fighters[1].pos = Vec2{Fixed32::from_ratio(75, 100), Fixed32::zero()};
        st.fighters[1].facing = -1;

        FrameInputs dn_b{};
        dn_b.players[0].stick_y = -127;
        dn_b.players[0].buttons = InputButton::Special;
        step_frame(st, dn_b, rules);
        for (int f = 0; f < 4; ++f) {
            step_frame(st, FrameInputs{}, rules);
        }
        EXPECT_TRUE((st.fighters[0].special_flags & kSpecialFlagCounterStance) != 0u);

        // P1 uses ForwardStrong (16% -> round(16 * 1.3) = 21% riposte!)
        FrameInputs fs{};
        fs.players[1].stick_x = -127;
        fs.players[1].buttons = InputButton::Attack;
        step_frame(st, fs, rules);

        bool triggered_burst = false;
        for (int f = 0; f < 35; ++f) {
            step_frame(st, FrameInputs{}, rules);
            if ((st.fighters[0].special_flags & kSpecialFlagSpecialBurst) != 0u) {
                triggered_burst = true;
                EXPECT_EQ(st.fighters[0].special_phase, static_cast<uint8_t>(1u));
                EXPECT_EQ(st.fighters[0].facing, static_cast<int8_t>(1));  // Snapped toward P1!
                EXPECT_EQ(st.fighters[0].damage, Fixed32::zero());
                EXPECT_TRUE(st.fighters[0].invuln_frames >= 14u);
            }
        }
        EXPECT_TRUE(triggered_burst);
        EXPECT_EQ(st.fighters[0].damage, Fixed32::zero());
        EXPECT_EQ(st.fighters[1].damage, Fixed32::from_int(21));

        // Grab beats CounterStance cleanly
        GameState gb = init_game_state(6203u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        gb.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        gb.fighters[1].pos = Vec2{Fixed32::from_ratio(55, 100), Fixed32::zero()};
        gb.fighters[1].facing = -1;
        step_frame(gb, dn_b, rules);
        for (int f = 0; f < 4; ++f) {
            step_frame(gb, FrameInputs{}, rules);
        }
        FrameInputs gr{};
        gr.players[1].buttons = InputButton::Grab;
        step_frame(gb, gr, rules);
        for (int f = 0; f < 10; ++f) {
            step_frame(gb, FrameInputs{}, rules);
        }
        EXPECT_EQ(gb.fighters[0].action_state, ActionState::Grabbed);
        EXPECT_EQ(static_cast<uint8_t>(gb.fighters[0].special_flags & kSpecialFlagCounterStance), static_cast<uint8_t>(0u));
    }

    // 3. Review Focus #3: Midair late counter (f16, falling fast) stalls vel/gravity so riposte hits,
    //    AND Counter-vs-Counter chain terminates cleanly with damage capped <= 28%
    {
        GameState air = init_game_state(6204u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        air.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_int(6)};
        air.fighters[0].vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(-45, 100)};
        air.fighters[0].grounded = 0u;
        air.fighters[0].action_state = ActionState::Attack;
        air.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::DownSpecial);
        air.fighters[0].state_frame = 15u;
        air.fighters[0].special_flags = kSpecialFlagCounterStance;

        air.fighters[1].pos = Vec2{Fixed32::from_ratio(75, 100), Fixed32::from_int(6)};
        air.fighters[1].vel = Vec2::zero();
        air.fighters[1].grounded = 0u;
        air.fighters[1].facing = -1;
        air.fighters[1].action_state = ActionState::Attack;
        air.fighters[1].active_move_id = static_cast<uint16_t>(MoveId::NeutralAir);
        air.fighters[1].state_frame = 4u;

        step_frame(air, FrameInputs{}, rules);
        EXPECT_EQ(air.fighters[0].special_phase, static_cast<uint8_t>(1u));
        EXPECT_EQ(air.fighters[0].vel, Vec2::zero());
        for (int f = 0; f < 22; ++f) {
            step_frame(air, FrameInputs{}, rules);
        }
        EXPECT_TRUE(air.fighters[1].damage >= Fixed32::from_int(10));

        // Counter-vs-Counter cap (<= 28%)
        GameState cc = init_game_state(6205u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        cc.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        cc.fighters[0].facing = 1;
        cc.fighters[0].action_state = ActionState::Attack;
        cc.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::DownSpecial);
        cc.fighters[0].special_phase = 1u;
        cc.fighters[0].state_frame = 2u;
        cc.fighters[0].special_aux = 26u;  // 26 * 1.3 = 33.8 -> must cap at 28!

        cc.fighters[1].pos = Vec2{Fixed32::from_ratio(70, 100), Fixed32::zero()};
        cc.fighters[1].facing = -1;
        cc.fighters[1].action_state = ActionState::Attack;
        cc.fighters[1].active_move_id = static_cast<uint16_t>(MoveId::DownSpecial);
        cc.fighters[1].special_phase = 0u;
        cc.fighters[1].state_frame = 8u;
        cc.fighters[1].special_flags = kSpecialFlagCounterStance;

        for (int f = 0; f < 30; ++f) {
            step_frame(cc, FrameInputs{}, rules);
        }
        EXPECT_EQ(cc.fighters[1].damage, Fixed32::zero());
        EXPECT_TRUE(cc.fighters[0].damage <= Fixed32::from_int(28));
        EXPECT_EQ(cc.fighters[0].damage, Fixed32::from_int(28));
    }
}

EDGECASE_TEST(test_pass62_striker_command_grab_rise_and_split_dive_kick) {
    const SimRules& rules = default_rules();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Striker, CharacterId::Striker, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };

    // 1. CommandGrabRise beats Shield, grabs airborne foe, explodes + vaults + refreshes recovery (helpless == 0)
    {
        GameState st = init_game_state(6210u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_int(3)};
        st.fighters[0].grounded = 0u;
        st.fighters[0].action_state = ActionState::Fall;
        st.fighters[0].facing = 1;
        st.fighters[1].pos = Vec2{Fixed32::from_ratio(60, 100), Fixed32::from_ratio(46, 10)};
        st.fighters[1].grounded = 0u;
        st.fighters[1].action_state = ActionState::Fall;
        st.fighters[1].facing = -1;

        FrameInputs up_b{};
        up_b.players[0].stick_y = 127;
        up_b.players[0].buttons = InputButton::Special;
        step_frame(st, up_b, rules);

        bool saw_burst = false;
        for (int f = 0; f < 35; ++f) {
            step_frame(st, FrameInputs{}, rules);
            if ((st.fighters[0].special_flags & kSpecialFlagSpecialBurst) != 0u) {
                saw_burst = true;
                EXPECT_EQ(st.fighters[0].special_phase, static_cast<uint8_t>(1u));
            }
        }
        EXPECT_TRUE(saw_burst);
        EXPECT_EQ(st.fighters[1].damage, Fixed32::from_int(15));
        EXPECT_EQ(st.fighters[0].helpless, static_cast<uint8_t>(0u));

        // Beats grounded Shield
        GameState sh = init_game_state(6211u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        sh.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        sh.fighters[0].facing = 1;
        sh.fighters[1].pos = Vec2{Fixed32::from_ratio(60, 100), Fixed32::zero()};
        sh.fighters[1].facing = -1;
        sh.fighters[1].action_state = ActionState::Shield;
        step_frame(sh, up_b, rules);
        FrameInputs hold_sh{};
        hold_sh.players[1].buttons = InputButton::Shield;
        for (int f = 0; f < 20; ++f) {
            step_frame(sh, hold_sh, rules);
        }
        EXPECT_EQ(sh.fighters[1].damage, Fixed32::from_int(15));

        // Whiff goes helpless
        GameState wh = init_game_state(6212u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        wh.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_int(8)};
        wh.fighters[0].grounded = 0u;
        wh.fighters[0].action_state = ActionState::Fall;
        wh.fighters[1].pos = Vec2{Fixed32::from_int(10), Fixed32::zero()};
        step_frame(wh, up_b, rules);
        for (int f = 0; f < 42; ++f) {
            step_frame(wh, FrameInputs{}, rules);
        }
        EXPECT_EQ(wh.fighters[0].helpless, static_cast<uint8_t>(1u));
    }

    // 2. Review Focus #2: Same-tick Striker-vs-Striker CommandGrabRise mirror -> symmetric clash bounce
    {
        auto run_mirror = [&](bool swap_slots) {
            GameState m = init_game_state(6213u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
            const std::size_t left_i = swap_slots ? 1u : 0u;
            const std::size_t right_i = swap_slots ? 0u : 1u;
            m.fighters[left_i].pos = Vec2{Fixed32::from_ratio(-25, 100), Fixed32::from_int(4)};
            m.fighters[left_i].facing = 1;
            m.fighters[left_i].grounded = 0u;
            m.fighters[left_i].action_state = ActionState::Attack;
            m.fighters[left_i].active_move_id = static_cast<uint16_t>(MoveId::UpSpecial);
            m.fighters[left_i].state_frame = 7u;

            m.fighters[right_i].pos = Vec2{Fixed32::from_ratio(25, 100), Fixed32::from_int(4)};
            m.fighters[right_i].facing = -1;
            m.fighters[right_i].grounded = 0u;
            m.fighters[right_i].action_state = ActionState::Attack;
            m.fighters[right_i].active_move_id = static_cast<uint16_t>(MoveId::UpSpecial);
            m.fighters[right_i].state_frame = 7u;

            step_frame(m, FrameInputs{}, rules);
            EXPECT_EQ(m.fighters[left_i].damage, Fixed32::zero());
            EXPECT_EQ(m.fighters[right_i].damage, Fixed32::zero());
            EXPECT_EQ(m.fighters[left_i].vel.x, -m.fighters[right_i].vel.x);
            EXPECT_TRUE(m.fighters[left_i].vel.x < Fixed32::zero());
            EXPECT_EQ(m.fighters[left_i].vel.y, m.fighters[right_i].vel.y);
            EXPECT_EQ(m.fighters[left_i].helpless, static_cast<uint8_t>(0u));
            EXPECT_EQ(m.fighters[right_i].helpless, static_cast<uint8_t>(0u));
        };
        run_mirror(false);
        run_mirror(true);
    }

    // 3. SplitDiveKick: Grounded Apex Surge vs Aerial Locked Meteor Dive + Phase 2 skid + Review Focus #5 f1..5 land
    {
        // Grounded Apex Surge
        GameState g = init_game_state(6214u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        g.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        g.fighters[0].facing = 1;
        g.fighters[1].pos = Vec2{Fixed32::from_int(8), Fixed32::zero()};
        FrameInputs dn_b{};
        dn_b.players[0].stick_y = -127;
        dn_b.players[0].buttons = InputButton::Special;
        step_frame(g, dn_b, rules);
        EXPECT_EQ(g.fighters[0].special_phase, static_cast<uint8_t>(0u));
        for (int f = 0; f < 5; ++f) {
            step_frame(g, FrameInputs{}, rules);
        }
        EXPECT_TRUE(g.fighters[0].vel.x > Fixed32::from_ratio(50, 100));

        // Aerial Locked Meteor Dive (-0.68 bypasses max_fall_speed 0.56) -> Phase 2 skid on touchdown
        GameState a = init_game_state(6215u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        a.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_int(5)};
        a.fighters[0].grounded = 0u;
        a.fighters[0].action_state = ActionState::Fall;
        a.fighters[0].facing = 1;
        a.fighters[1].pos = Vec2{Fixed32::from_int(8), Fixed32::zero()};
        step_frame(a, dn_b, rules);
        EXPECT_EQ(a.fighters[0].special_phase, static_cast<uint8_t>(1u));
        bool saw_locked_vy = false;
        bool saw_skid_p2 = false;
        for (int f = 0; f < 25; ++f) {
            step_frame(a, FrameInputs{}, rules);
            if (a.fighters[0].special_phase == 1u && a.fighters[0].vel.y == Fixed32::from_ratio(-68, 100)) {
                saw_locked_vy = true;
            }
            if (a.fighters[0].special_phase == 2u) {
                saw_skid_p2 = true;
                EXPECT_TRUE((a.fighters[0].special_flags & kSpecialFlagSpecialBurst) != 0u || a.fighters[0].state_frame > 0u);
            }
        }
        EXPECT_TRUE(saw_locked_vy);
        EXPECT_TRUE(saw_skid_p2);

        // Review Focus #5: Landing on frames 1..5 switches Phase 1 -> Phase 0 grounded Apex Surge!
        GameState low = init_game_state(6216u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        low.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_ratio(20, 100)};
        low.fighters[0].vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(-25, 100)};
        low.fighters[0].grounded = 0u;
        low.fighters[0].action_state = ActionState::Fall;
        low.fighters[0].facing = 1;
        low.fighters[1].pos = Vec2{Fixed32::from_int(8), Fixed32::zero()};
        step_frame(low, dn_b, rules);
        step_frame(low, FrameInputs{}, rules);
        EXPECT_EQ(low.fighters[0].grounded, static_cast<uint8_t>(1u));
        EXPECT_EQ(low.fighters[0].special_phase, static_cast<uint8_t>(0u));
    }
}

EDGECASE_TEST(test_pass62_blitz_aimable_dash_rise_and_sustained_reflector) {
    const SimRules& rules = default_rules();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Blitz, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };

    // 1. AimableDashRise: hover zero-grav f1..18, 360-deg stick aim on f18->19, helpless at f40
    auto test_aim = [&](int8_t sx, int8_t sy, Fixed32 exp_vx_sign, Fixed32 exp_vy_sign) {
        GameState st = init_game_state(6220u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_int(5)};
        st.fighters[0].grounded = 0u;
        st.fighters[0].action_state = ActionState::Fall;
        st.fighters[0].facing = 1;
        st.fighters[1].pos = Vec2{Fixed32::from_int(10), Fixed32::zero()};

        FrameInputs up_b{};
        up_b.players[0].stick_y = 127;
        up_b.players[0].buttons = InputButton::Special;
        step_frame(st, up_b, rules);
        for (int f = 0; f < 18; ++f) {
            step_frame(st, FrameInputs{}, rules);
        }
        EXPECT_EQ(st.fighters[0].special_phase, static_cast<uint8_t>(0u));
        // Hover should hold altitude cleanly around y=5
        EXPECT_TRUE(abs(st.fighters[0].pos.y - Fixed32::from_int(5)) < Fixed32::from_ratio(5, 10));

        FrameInputs aim{};
        aim.players[0].stick_x = sx;
        aim.players[0].stick_y = sy;
        step_frame(st, aim, rules);
        EXPECT_EQ(st.fighters[0].special_phase, static_cast<uint8_t>(1u));
        EXPECT_TRUE((st.fighters[0].special_flags & kSpecialFlagSpecialBurst) != 0u);
        if (exp_vx_sign > Fixed32::zero()) EXPECT_TRUE(st.fighters[0].vel.x > Fixed32::from_ratio(40, 100));
        if (exp_vx_sign < Fixed32::zero()) EXPECT_TRUE(st.fighters[0].vel.x < Fixed32::from_ratio(-40, 100));
        if (exp_vy_sign > Fixed32::zero()) EXPECT_TRUE(st.fighters[0].vel.y > Fixed32::from_ratio(40, 100));
    };
    test_aim(127, 0, Fixed32::one(), Fixed32::zero());        // 0 deg right
    test_aim(100, 100, Fixed32::one(), Fixed32::one());       // 45 deg up-right
    test_aim(0, 0, Fixed32::zero(), Fixed32::one());          // Neutral default 90 deg up
    test_aim(-127, 0, -Fixed32::one(), Fixed32::zero());      // 180 deg left

    // 2. Review Focus #5: Diagonal-down AimableDashRise into deck glides without tunneling
    {
        GameState gd = init_game_state(6221u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        gd.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_ratio(12, 10)};
        gd.fighters[0].grounded = 0u;
        gd.fighters[0].action_state = ActionState::Fall;
        gd.fighters[1].pos = Vec2{Fixed32::from_int(10), Fixed32::zero()};
        FrameInputs up_b{};
        up_b.players[0].stick_y = 127;
        up_b.players[0].buttons = InputButton::Special;
        step_frame(gd, up_b, rules);
        for (int f = 0; f < 18; ++f) {
            step_frame(gd, FrameInputs{}, rules);
        }
        FrameInputs dn_right{};
        dn_right.players[0].stick_x = 100;
        dn_right.players[0].stick_y = -100;
        step_frame(gd, dn_right, rules);
        for (int f = 0; f < 25; ++f) {
            step_frame(gd, FrameInputs{}, rules);
            EXPECT_TRUE(gd.fighters[0].pos.y >= Fixed32::from_ratio(-1, 100));
        }
        EXPECT_EQ(gd.fighters[0].grounded, static_cast<uint8_t>(1u));
        EXPECT_EQ(gd.fighters[0].action_state, ActionState::Idle);
    }

    // 3. Reflector hold-to-sustain up to 45f, jump-cancelable during hold, 6f exit on release
    {
        GameState rf = init_game_state(6222u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        rf.fighters[0].pos = Vec2::zero();
        rf.fighters[1].pos = Vec2{Fixed32::from_int(8), Fixed32::zero()};
        FrameInputs hold_b{};
        hold_b.players[0].stick_y = -127;
        hold_b.players[0].buttons = InputButton::Special;
        step_frame(rf, hold_b, rules);
        FrameInputs just_b{};
        just_b.players[0].buttons = InputButton::Special;
        for (int f = 0; f < 30; ++f) {
            step_frame(rf, just_b, rules);
        }
        EXPECT_EQ(rf.fighters[0].action_state, ActionState::Attack);
        EXPECT_TRUE((rf.fighters[0].special_flags & kSpecialFlagReflector) != 0u);
        // Release Special -> enters Phase 1 exit (6 frames)
        step_frame(rf, FrameInputs{}, rules);
        EXPECT_EQ(rf.fighters[0].special_phase, static_cast<uint8_t>(1u));
        EXPECT_EQ(static_cast<uint8_t>(rf.fighters[0].special_flags & kSpecialFlagReflector), static_cast<uint8_t>(0u));
        for (int f = 0; f < 7; ++f) {
            step_frame(rf, FrameInputs{}, rules);
        }
        EXPECT_EQ(rf.fighters[0].action_state, ActionState::Idle);
    }
}

EDGECASE_TEST(test_pass62_zephyr_arc_plunge_wave_and_monolith_drop) {
    const SimRules& rules = default_rules();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Zephyr, CharacterId::Blitz, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };

    // 1. ArcPlungeWave: rise -> locked -0.68 plunge -> touchdown Phase 2 spawns kProjFlagCrescentWave
    {
        GameState st = init_game_state(6230u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        st.fighters[0].facing = 1;
        st.fighters[1].pos = Vec2{Fixed32::from_int(9), Fixed32::zero()};

        FrameInputs up_b{};
        up_b.players[0].stick_y = 127;
        up_b.players[0].buttons = InputButton::Special;
        step_frame(st, up_b, rules);
        bool saw_locked_plunge = false;
        bool spawned_wave = false;
        for (int f = 0; f < 55; ++f) {
            step_frame(st, FrameInputs{}, rules);
            if (st.fighters[0].special_phase == 1u &&
                st.fighters[0].vel.y == Fixed32::from_ratio(-68, 100)) {
                saw_locked_plunge = true;
            }
            for (const ProjectileState& p : st.projectiles) {
                if (p.active != 0u && proj_is_crescent(p)) {
                    spawned_wave = true;
                }
            }
        }
        EXPECT_TRUE(saw_locked_plunge);
        EXPECT_TRUE(spawned_wave);
        EXPECT_EQ(st.fighters[0].helpless, static_cast<uint8_t>(0u));
    }

    // 2. MonolithDrop: armor blocks <150 KB & halves dmg, Grab beats it, early cancel + offstage timeout,
    //    AND Review Focus #1: preserves copied Titan ChargePunch (65%) untouched!
    {
        GameState st = init_game_state(6231u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_int(4)};
        st.fighters[0].grounded = 0u;
        st.fighters[0].action_state = ActionState::Fall;
        st.fighters[0].copied_character = static_cast<int8_t>(CharacterId::Titan);
        st.fighters[0].special_charge = 65u;
        st.fighters[1].pos = Vec2{Fixed32::from_int(6), Fixed32::zero()};

        FrameInputs dn_b{};
        dn_b.players[0].stick_y = -127;
        dn_b.players[0].buttons = InputButton::Special;
        step_frame(st, dn_b, rules);
        bool saw_plunge_armor = false;
        bool saw_anchored_p2 = false;
        for (int f = 0; f < 30; ++f) {
            step_frame(st, FrameInputs{}, rules);
            if (st.fighters[0].special_phase == 1u) {
                EXPECT_TRUE((st.fighters[0].special_flags & kSpecialFlagArmor) != 0u);
                EXPECT_EQ(st.fighters[0].vel.y, Fixed32::from_ratio(-78, 100));
                saw_plunge_armor = true;
            }
            if (st.fighters[0].special_phase == 2u) {
                EXPECT_TRUE((st.fighters[0].special_flags & kSpecialFlagArmor) != 0u);
                saw_anchored_p2 = true;
            }
        }
        EXPECT_TRUE(saw_plunge_armor);
        EXPECT_TRUE(saw_anchored_p2);
        // Cancel out cleanly via Jump after f14 in Phase 2 -> Phase 3 hop
        FrameInputs jmp{};
        jmp.players[0].buttons = InputButton::Jump;
        step_frame(st, jmp, rules);
        EXPECT_EQ(st.fighters[0].special_phase, static_cast<uint8_t>(3u));
        EXPECT_EQ(static_cast<uint8_t>(st.fighters[0].special_flags & kSpecialFlagArmor), static_cast<uint8_t>(0u));
        step_frame(st, FrameInputs{}, rules);
        EXPECT_TRUE(st.fighters[0].vel.y > Fixed32::from_ratio(30, 100));
        // Review Focus #1: Copied Titan ChargePunch & 65% charge MUST survive untouched!
        EXPECT_EQ(st.fighters[0].copied_character, static_cast<int8_t>(CharacterId::Titan));
        EXPECT_EQ(st.fighters[0].special_charge, static_cast<uint8_t>(65u));

        // Phase 1 frame-42 offstage timeout auto-transitions to Phase 3 pop-out hop
        GameState to = init_game_state(6232u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        to.fighters[0].pos = Vec2{Fixed32::from_int(25), Fixed32::from_int(30)};
        to.fighters[0].grounded = 0u;
        to.fighters[0].action_state = ActionState::Fall;
        to.fighters[1].pos = Vec2::zero();
        step_frame(to, dn_b, rules);
        bool hit_phase3 = false;
        for (int f = 0; f < 55; ++f) {
            step_frame(to, FrameInputs{}, rules);
            if (to.fighters[0].special_phase == 3u) {
                hit_phase3 = true;
                break;
            }
        }
        EXPECT_TRUE(hit_phase3);
    }
}

EDGECASE_TEST(test_pass62_titan_helicopter_spin_and_drum_slam) {
    const SimRules& rules = default_rules();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Titan, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };

    // 1. HelicopterSpin: grounded startup armor f4..10, sustained airborne steer, 3-hit blender
    {
        GameState st = init_game_state(6240u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        st.fighters[0].facing = 1;
        st.fighters[1].pos = Vec2{Fixed32::from_ratio(75, 100), Fixed32::zero()};
        st.fighters[1].facing = -1;

        FrameInputs up_b{};
        up_b.players[0].stick_y = 127;
        up_b.players[0].buttons = InputButton::Special;
        step_frame(st, up_b, rules);

        bool saw_startup_armor = false;
        int hit_count = 0;
        Fixed32 prev_dmg = Fixed32::zero();
        FrameInputs steer_r{};
        steer_r.players[0].stick_x = 127;
        for (int f = 0; f < 44; ++f) {
            step_frame(st, steer_r, rules);
            if (st.fighters[0].state_frame >= 4u && st.fighters[0].state_frame <= 10u &&
                (st.fighters[0].special_flags & kSpecialFlagArmor) != 0u) {
                saw_startup_armor = true;
            }
            if (st.fighters[1].damage > prev_dmg) {
                ++hit_count;
                prev_dmg = st.fighters[1].damage;
            }
        }
        EXPECT_TRUE(saw_startup_armor);
        EXPECT_TRUE(hit_count >= 2);
        EXPECT_TRUE(st.fighters[1].damage >= Fixed32::from_int(10));
    }

    // 2. DrumSlam: Grounded hold-to-extend capped at 3 cycles vs Aerial Meteor Hammer (270 deg) + Landing lag
    {
        GameState gd = init_game_state(6241u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        gd.fighters[0].pos = Vec2::zero();
        gd.fighters[1].pos = Vec2{Fixed32::from_int(8), Fixed32::zero()};
        FrameInputs dn_b{};
        dn_b.players[0].stick_y = -127;
        dn_b.players[0].buttons = InputButton::Special;
        step_frame(gd, dn_b, rules);
        FrameInputs hold_b{};
        hold_b.players[0].buttons = InputButton::Special;
        int burst_count = 0;
        for (int f = 0; f < 75; ++f) {
            step_frame(gd, hold_b, rules);
            if ((gd.fighters[0].special_flags & kSpecialFlagSpecialBurst) != 0u) {
                ++burst_count;
            }
        }
        EXPECT_EQ(burst_count, 6);  // 3 cycles * 2 beats = 6 slaps max, then exits!
        EXPECT_EQ(gd.fighters[0].action_state, ActionState::Idle);

        // Aerial Phase 1 meteor hammer lands into 12f ActionState::Landing
        GameState air = init_game_state(6242u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        air.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_ratio(18, 10)};
        air.fighters[0].grounded = 0u;
        air.fighters[0].action_state = ActionState::Fall;
        air.fighters[1].pos = Vec2{Fixed32::from_int(8), Fixed32::zero()};
        step_frame(air, dn_b, rules);
        EXPECT_EQ(air.fighters[0].special_phase, static_cast<uint8_t>(1u));
        bool entered_landing = false;
        for (int f = 0; f < 25; ++f) {
            step_frame(air, FrameInputs{}, rules);
            if (air.fighters[0].action_state == ActionState::Landing) {
                entered_landing = true;
                break;
            }
        }
        EXPECT_TRUE(entered_landing);
    }
}

EDGECASE_TEST(test_pass62_quake_armored_rise_and_citadel_anchor) {
    const SimRules& rules = default_rules();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Quake, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };

    // 1. ArmoredRise: startup armor f3..12 + f6 vertical blast (vy == 0.80)
    {
        GameState st = init_game_state(6250u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        st.fighters[0].pos = Vec2::zero();
        st.fighters[1].pos = Vec2{Fixed32::from_int(8), Fixed32::zero()};
        FrameInputs up_b{};
        up_b.players[0].stick_y = 127;
        up_b.players[0].buttons = InputButton::Special;
        step_frame(st, up_b, rules);
        bool saw_armor = false;
        bool saw_takeoff = false;
        for (int f = 0; f < 15; ++f) {
            step_frame(st, FrameInputs{}, rules);
            if ((st.fighters[0].special_flags & kSpecialFlagArmor) != 0u) {
                saw_armor = true;
            }
            if ((st.fighters[0].special_flags & kSpecialFlagSpecialBurst) != 0u) {
                saw_takeoff = true;
                EXPECT_TRUE(st.fighters[0].vel.y >= Fixed32::from_ratio(75, 100));
            }
        }
        EXPECT_TRUE(saw_armor);
        EXPECT_TRUE(saw_takeoff);
    }

    // 2. CitadelAnchor: 2.5x shield shred + dual shockwaves + Review Focus #4 anti-double-hit & Custom1 Blitz
    {
        // 30-HP shield shatters cleanly (13 * 2.5 = 32.5 > 30) and is NOT double-hit by wave
        GameState sh = init_game_state(6251u, 3u, roster, 3u, StageId::FinalGrid, rules, false);
        sh.fighters[0].pos = Vec2::zero();
        sh.fighters[1].pos = Vec2{Fixed32::from_ratio(90, 100), Fixed32::zero()};  // Inside r=1.28 dome
        sh.fighters[1].action_state = ActionState::Shield;
        sh.fighters[1].shield_hp = Fixed32::from_int(30);
        sh.fighters[2].pos = Vec2{Fixed32::from_ratio(250, 100), Fixed32::zero()};  // Outside dome, hit by +1 wave!

        FrameInputs dn_b{};
        dn_b.players[0].stick_y = -127;
        dn_b.players[0].buttons = InputButton::Special;
        dn_b.players[1].buttons = InputButton::Shield;
        step_frame(sh, dn_b, rules);
        FrameInputs hold_sh{};
        hold_sh.players[1].buttons = InputButton::Shield;
        int wave_count = 0;
        for (int f = 0; f < 25; ++f) {
            step_frame(sh, hold_sh, rules);
            if (wave_count == 0 && sh.fighters[0].state_frame == 14u) {
                for (const ProjectileState& p : sh.projectiles) {
                    if (p.active != 0u && proj_is_seismic(p)) {
                        ++wave_count;
                    }
                }
            }
        }
        EXPECT_EQ(wave_count, 2);
        EXPECT_EQ(sh.fighters[1].action_state, ActionState::ShieldBreak);
        EXPECT_EQ(sh.fighters[1].damage, Fixed32::zero());  // ShieldBreak took 0% HP, NOT double-hit by wave!
        EXPECT_EQ(sh.fighters[2].damage, Fixed32::from_int(8));  // Outer defender hit by 8% wave!

        // Unshielded defender inside dome takes 13% ONLY (NOT 13+8 = 21% double-hit!)
        GameState no_dbl = init_game_state(6252u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        no_dbl.fighters[0].pos = Vec2::zero();
        no_dbl.fighters[1].pos = Vec2{Fixed32::from_ratio(95, 100), Fixed32::zero()};
        step_frame(no_dbl, dn_b, rules);
        for (int f = 0; f < 25; ++f) {
            step_frame(no_dbl, FrameInputs{}, rules);
        }
        EXPECT_EQ(no_dbl.fighters[1].damage, Fixed32::from_int(13));
    }
}

EDGECASE_TEST(test_pass62_review_fixes_remapped_slots_3way_clash_and_coverage) {
    // 1. Important #1: Custom1 (Blitz clone) with CitadelAnchor remapped to UpSpecial
    //    must spawn 8% shockwaves (not Blitz's 3% laser) and NEVER double-hit targets inside the dome!
    {
        auto rules = std::make_unique<SimRules>(default_rules());
        CharacterDef& c1 = rules->characters[static_cast<std::size_t>(CharacterId::Custom1)];
        c1 = rules->character(CharacterId::Blitz);
        apply_special_behavior_preset(
            c1.moves[static_cast<std::size_t>(MoveId::UpSpecial)],
            SpecialBehavior::CitadelAnchor);

        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Custom1, CharacterId::Base, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(6261u, 3u, roster, 3u, StageId::FinalGrid, *rules, false);
        st.fighters[0].pos = Vec2::zero();
        st.fighters[1].pos = Vec2{Fixed32::from_ratio(95, 100), Fixed32::zero()};   // Shielded inside dome
        st.fighters[1].action_state = ActionState::Shield;
        st.fighters[1].shield_hp = Fixed32::from_int(48);
        st.fighters[2].pos = Vec2{Fixed32::from_ratio(250, 100), Fixed32::zero()};  // Outer wave target

        FrameInputs up_b{};
        up_b.players[0].stick_y = 127;
        up_b.players[0].buttons = InputButton::Special;
        up_b.players[1].buttons = InputButton::Shield;
        step_frame(st, up_b, *rules);
        FrameInputs hold_sh{};
        hold_sh.players[1].buttons = InputButton::Shield;
        Fixed32 shield_after_dome = Fixed32::zero();
        for (int f = 0; f < 25; ++f) {
            step_frame(st, hold_sh, *rules);
            if (st.fighters[0].state_frame == 14u) {
                shield_after_dome = st.fighters[1].shield_hp;
            }
        }
        // P1 shielded inside dome (48 - 32.5 dome shred ~= 13 HP after passive drain):
        // wave must NOT double-hit P1 (which would drop another 8 HP -> < 5 HP)!
        EXPECT_TRUE(st.fighters[1].action_state != ActionState::ShieldBreak);
        EXPECT_TRUE(shield_after_dome > Fixed32::from_int(10));
        EXPECT_TRUE(st.fighters[1].shield_hp >= shield_after_dome - Fixed32::from_int(3));
        EXPECT_EQ(st.fighters[1].damage, Fixed32::zero());
        EXPECT_EQ(st.fighters[2].damage, Fixed32::from_int(8));   // 8% shockwave, NOT Blitz 3%!
    }

    // 2. Important #2: 3-way simultaneous CommandGrabRise is strictly slot-order invariant
    //    Setup: A and C mutually target each other (dist 0.70), while B also overlaps C (closer, dist 0.25)
    //    facing away from A so C targets A (not B). Both slot orderings (A=0,B=1,C=2) and (B=0,A=1,C=2)
    //    must produce identical clash outcomes for A and C and zero grab for B.
    {
        const SimRules& rules = default_rules();
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Striker, CharacterId::Striker, CharacterId::Striker,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        auto run_perm = [&](std::size_t idx_a, std::size_t idx_b, std::size_t idx_c) {
            GameState st = init_game_state(6262u, 3u, roster, 3u, StageId::FinalGrid, rules, false);
            auto place_cmd = [&](std::size_t slot, Fixed32 x, int8_t facing) {
                FighterState& f = st.fighters[slot];
                f.pos = Vec2{x, Fixed32::from_int(2)};
                f.vel = Vec2::zero();
                f.grounded = 0u;
                f.facing = facing;
                f.action_state = ActionState::Attack;
                f.active_move_id = static_cast<uint16_t>(MoveId::UpSpecial);
                f.special_phase = 0u;
                f.state_frame = 7u;
                f.hit_targets_mask = 0u;
                f.invuln_frames = 0u;
            };
            // A at -0.60 (+1) <-> C at 0.00 (-1) mutually target each other (d=0.60);
            // B at +0.40 (-1) targets C closer (d=0.40 < 0.60); C already hit B earlier (skipping B).
            place_cmd(idx_a, Fixed32::from_ratio(-60, 100), 1);
            place_cmd(idx_b, Fixed32::from_ratio(40, 100), -1);
            place_cmd(idx_c, Fixed32::zero(), -1);
            st.fighters[idx_c].hit_targets_mask = static_cast<uint8_t>(1u << idx_b);
            step_combat(st, rules);
            return std::tuple<ActionState, ActionState, ActionState>{
                st.fighters[idx_a].action_state,
                st.fighters[idx_b].action_state,
                st.fighters[idx_c].action_state,
            };
        };

        const auto [a1, b1, c1] = run_perm(0u, 1u, 2u);
        const auto [a2, b2, c2] = run_perm(1u, 0u, 2u);
        // A and C must mutually clash (Fall) in BOTH permutations, and B must NEVER steal C!
        EXPECT_EQ(a1, ActionState::Fall);
        EXPECT_EQ(c1, ActionState::Fall);
        EXPECT_EQ(a2, a1);
        EXPECT_EQ(b2, b1);
        EXPECT_EQ(c2, c1);
    }

    // 3. Re-graded Minor #1: SplitDiveKick landing on exact state_frame == 5 triggers full 0.60 surge burst
    {
        const SimRules& rules = default_rules();
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Striker, CharacterId::Base, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(6263u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_ratio(8, 100)};
        st.fighters[0].vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(-10, 100)};
        st.fighters[0].grounded = 0u;
        st.fighters[0].facing = 1;
        st.fighters[0].action_state = ActionState::Attack;
        st.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::DownSpecial);
        st.fighters[0].special_phase = 1u;
        st.fighters[0].state_frame = 4u;  // Next tick increments to exact f5 and touches floor!
        step_frame(st, FrameInputs{}, rules);
        EXPECT_EQ(st.fighters[0].grounded, 1u);
        EXPECT_EQ(st.fighters[0].special_phase, 0u);
        EXPECT_EQ(st.fighters[0].vel.x, Fixed32::from_ratio(60, 100));
    }

    // 4. Plan Task 2 coverage gaps (Minor #9):
    const SimRules& rules = default_rules();
    // 4a. HelicopterSpin delivers all 3 hits (5 + 5 + 8 = 18%) on a grounded heavy target
    {
        const std::array<CharacterId, kMaxPlayers> r = {
            CharacterId::Titan, CharacterId::Quake, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(6264u, 2u, r, 3u, StageId::FinalGrid, rules, false);
        st.fighters[0].pos = Vec2::zero();
        st.fighters[1].pos = Vec2{Fixed32::from_ratio(40, 100), Fixed32::zero()};
        FrameInputs up_b{};
        up_b.players[0].stick_y = 127;
        up_b.players[0].buttons = InputButton::Special;
        step_frame(st, up_b, rules);
        int hits = 0;
        Fixed32 prev_dmg = Fixed32::zero();
        for (int f = 0; f < 34; ++f) {
            FrameInputs drift{};
            drift.players[0].stick_x = 127;
            step_frame(st, drift, rules);
            if (st.fighters[1].damage > prev_dmg) {
                ++hits;
                prev_dmg = st.fighters[1].damage;
            }
        }
        EXPECT_EQ(hits, 3);
        EXPECT_EQ(st.fighters[1].damage, Fixed32::from_int(18));
    }

    // 4b. Projectile-triggered CounterRiposte (Vanguard counters incoming Blitz shot)
    {
        const std::array<CharacterId, kMaxPlayers> r = {
            CharacterId::Base, CharacterId::Blitz, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(6265u, 2u, r, 3u, StageId::FinalGrid, rules, false);
        st.fighters[0].pos = Vec2::zero();
        st.fighters[0].facing = 1;
        st.fighters[1].pos = Vec2{Fixed32::from_ratio(110, 100), Fixed32::zero()};
        st.fighters[1].facing = -1;
        FrameInputs inp{};
        inp.players[0].stick_y = -127;
        inp.players[0].buttons = InputButton::Special;
        inp.players[1].buttons = InputButton::Special;  // Blitz Neutral-B laser
        step_frame(st, inp, rules);
        bool triggered = false;
        for (int f = 0; f < 25; ++f) {
            step_frame(st, FrameInputs{}, rules);
            if (st.fighters[0].special_phase == 1u) {
                triggered = true;
            }
        }
        EXPECT_TRUE(triggered);
        EXPECT_EQ(st.fighters[0].damage, Fixed32::zero());
        EXPECT_TRUE(st.fighters[1].damage >= Fixed32::from_int(10));  // Floor 10% riposte hit Blitz
    }

    // 4c. Blitz reflecting & Zephyr swallowing kProjFlagCrescentWave
    {
        const std::array<CharacterId, kMaxPlayers> r = {
            CharacterId::Zephyr, CharacterId::Blitz, CharacterId::Zephyr,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        // Blitz reflects crescent wave
        GameState rf = init_game_state(6266u, 2u, r, 3u, StageId::FinalGrid, rules, false);
        rf.fighters[0].pos = Vec2{Fixed32::from_int(-4), Fixed32::zero()};
        rf.fighters[1].pos = Vec2{Fixed32::from_ratio(120, 100), Fixed32::zero()};
        rf.fighters[1].facing = -1;
        rf.projectiles[0].active = 1u;
        rf.projectiles[0].owner = 0;
        rf.projectiles[0].facing = 1;
        rf.projectiles[0].pos = Vec2{Fixed32::from_ratio(60, 100), Fixed32::from_ratio(45, 100)};
        rf.projectiles[0].vel = Vec2{Fixed32::from_ratio(48, 100), Fixed32::zero()};
        rf.projectiles[0].lifetime_frames = 35u;
        rf.projectiles[0].move_id = static_cast<uint16_t>(MoveId::UpSpecial);
        rf.projectiles[0].flags = make_proj_flags(CharacterId::Zephyr, kProjFlagCrescentWave);
        FrameInputs refl{};
        refl.players[1].stick_y = -127;
        refl.players[1].buttons = InputButton::Special;
        step_frame(rf, refl, rules);
        bool reflected = false;
        for (int f = 0; f < 10; ++f) {
            step_frame(rf, FrameInputs{}, rules);
            if (rf.projectiles[0].active != 0u && proj_is_reflected(rf.projectiles[0])) {
                reflected = true;
            }
        }
        EXPECT_TRUE(reflected);

        // Zephyr swallows crescent wave via Neutral-B InhaleCopy
        GameState sw = init_game_state(6267u, 2u, r, 3u, StageId::FinalGrid, rules, false);
        sw.fighters[0].pos = Vec2{Fixed32::from_int(-4), Fixed32::zero()};
        sw.fighters[1].character_id = CharacterId::Zephyr;
        sw.fighters[1].pos = Vec2{Fixed32::from_ratio(120, 100), Fixed32::zero()};
        sw.fighters[1].facing = -1;
        sw.projectiles[0] = rf.projectiles[0];
        sw.projectiles[0].flags = make_proj_flags(CharacterId::Zephyr, kProjFlagCrescentWave);
        sw.projectiles[0].pos = Vec2{Fixed32::from_ratio(40, 100), Fixed32::from_ratio(45, 100)};
        sw.projectiles[0].vel = Vec2{Fixed32::from_ratio(20, 100), Fixed32::zero()};
        FrameInputs inh{};
        inh.players[1].buttons = InputButton::Special;
        step_frame(sw, inh, rules);
        bool swallowed = false;
        for (int f = 0; f < 14; ++f) {
            FrameInputs hold{};
            hold.players[1].buttons = InputButton::Special;
            step_frame(sw, hold, rules);
            if (sw.projectiles[0].active == 0u && sw.fighters[1].damage == Fixed32::zero()) {
                swallowed = true;
                break;
            }
        }
        EXPECT_TRUE(swallowed);
    }

    // 4d. MonolithDrop: <150 KB armor + halved damage, Grab beats monolith, grounded start -> P2, P1 f>=16 cancel
    {
        const std::array<CharacterId, kMaxPlayers> r = {
            CharacterId::Zephyr, CharacterId::Base, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        // Grounded start transitions from Phase 0 hover (f7) straight to Phase 2 slam; armor halves light jab
        GameState g = init_game_state(6268u, 2u, r, 3u, StageId::FinalGrid, rules, false);
        g.fighters[0].pos = Vec2::zero();
        g.fighters[1].pos = Vec2{Fixed32::from_ratio(160, 100), Fixed32::zero()};
        g.fighters[1].facing = -1;
        FrameInputs dn{};
        dn.players[0].stick_y = -127;
        dn.players[0].buttons = InputButton::Special;
        step_frame(g, dn, rules);
        for (int f = 0; f < 13; ++f) {
            step_frame(g, FrameInputs{}, rules);
        }
        EXPECT_EQ(g.fighters[0].special_phase, 2u);
        // Move P1 into jab/grab range after the 4f slam hitbox has passed
        g.fighters[1].pos = Vec2{Fixed32::from_ratio(95, 100), Fixed32::zero()};
        // P1 jabs anchored monolith -> halved damage (2% instead of 4%), still in Attack (not Hitstun!)
        FrameInputs jab{};
        jab.players[1].buttons = InputButton::Attack;
        step_frame(g, jab, rules);
        for (int f = 0; f < 22; ++f) {
            step_frame(g, FrameInputs{}, rules);
        }
        EXPECT_EQ(g.fighters[0].action_state, ActionState::Attack);
        EXPECT_EQ(g.fighters[0].damage, Fixed32::from_int(2));

        // Grab beats anchored monolith!
        g.fighters[1].pos = Vec2{Fixed32::from_ratio(85, 100), Fixed32::zero()};
        FrameInputs gr{};
        gr.players[1].buttons = InputButton::Grab;
        step_frame(g, gr, rules);
        bool grabbed = false;
        for (int f = 0; f < 10; ++f) {
            step_frame(g, FrameInputs{}, rules);
            if (g.fighters[0].action_state == ActionState::Grabbed) {
                grabbed = true;
                break;
            }
        }
        EXPECT_TRUE(grabbed);

        // Aerial Phase 1 f>=16 offstage cancel exits via Phase 3 hop
        GameState off = init_game_state(6269u, 2u, r, 3u, StageId::FinalGrid, rules, false);
        off.fighters[0].pos = Vec2{
            rules.stage(StageId::FinalGrid).floor_x_max + Fixed32::from_int(4),
            Fixed32::from_int(12)};
        off.fighters[0].grounded = 0u;
        off.fighters[0].action_state = ActionState::Fall;
        step_frame(off, dn, rules);
        for (int f = 0; f < 25; ++f) {
            step_frame(off, FrameInputs{}, rules);
        }
        EXPECT_EQ(off.fighters[0].special_phase, 1u);
        FrameInputs cancel{};
        cancel.players[0].buttons = InputButton::Special;
        step_frame(off, cancel, rules);
        EXPECT_EQ(off.fighters[0].special_phase, 3u);
    }

    // 4e. AimableDashRise ledge-snap gating (blocked P0, allowed P1) + Reflector jump-cancel & 45f cap
    {
        const std::array<CharacterId, kMaxPlayers> r = {
            CharacterId::Blitz, CharacterId::Base, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        const StageDef& stg = rules.stage(StageId::FinalGrid);
        // Ledge snap blocked during Phase 0 hover, allowed in Phase 1 dash
        GameState lg = init_game_state(6270u, 2u, r, 3u, StageId::FinalGrid, rules, false);
        const Vec2 ledge_pos = stg.ledges[0].grab_pos;
        lg.fighters[0].pos = Vec2{ledge_pos.x - Fixed32::from_ratio(110, 100), ledge_pos.y - Fixed32::from_ratio(110, 100)};
        lg.fighters[0].grounded = 0u;
        lg.fighters[0].facing = 1;
        FrameInputs up_b{};
        up_b.players[0].stick_y = 127;
        up_b.players[0].buttons = InputButton::Special;
        step_frame(lg, up_b, rules);
        for (int f = 0; f < 17; ++f) {
            step_frame(lg, FrameInputs{}, rules);
            EXPECT_TRUE(lg.fighters[0].action_state != ActionState::LedgeHang);
        }
        // Now ignite toward ledge (right) and confirm Phase 1 snaps to ledge
        bool snapped = false;
        for (int f = 0; f < 12; ++f) {
            FrameInputs aim{};
            aim.players[0].stick_x = 127;
            step_frame(lg, aim, rules);
            if (lg.fighters[0].action_state == ActionState::LedgeHang) {
                snapped = true;
                break;
            }
        }
        EXPECT_TRUE(snapped);

        // Reflector jump-cancel during hold (f>=15) and 45f hard cap
        GameState rj = init_game_state(6271u, 2u, r, 3u, StageId::FinalGrid, rules, false);
        FrameInputs dn{};
        dn.players[0].stick_y = -127;
        dn.players[0].buttons = InputButton::Special;
        step_frame(rj, dn, rules);
        for (int f = 0; f < 18; ++f) {
            FrameInputs hold{};
            hold.players[0].buttons = InputButton::Special;
            step_frame(rj, hold, rules);
        }
        EXPECT_EQ(rj.fighters[0].action_state, ActionState::Attack);
        FrameInputs jc{};
        jc.players[0].buttons = InputButton::Special | InputButton::Jump;
        step_frame(rj, jc, rules);
        EXPECT_EQ(rj.fighters[0].action_state, ActionState::Jumpsquat);

        GameState rcap = init_game_state(6272u, 2u, r, 3u, StageId::FinalGrid, rules, false);
        step_frame(rcap, dn, rules);
        for (int f = 0; f < 55; ++f) {
            FrameInputs hold{};
            hold.players[0].buttons = InputButton::Special;
            step_frame(rcap, hold, rules);
        }
        EXPECT_EQ(rcap.fighters[0].action_state, ActionState::Idle);
    }

    // 4f. CitadelAnchor airborne windup drops at <= -0.46 even on floaty Zephyr-cloned Custom slot
    {
        auto crules = std::make_unique<SimRules>(default_rules());
        CharacterDef& c2 = crules->characters[static_cast<std::size_t>(CharacterId::Custom2)];
        c2 = crules->character(CharacterId::Zephyr);
        apply_special_behavior_preset(
            c2.moves[static_cast<std::size_t>(MoveId::DownSpecial)],
            SpecialBehavior::CitadelAnchor);
        const std::array<CharacterId, kMaxPlayers> r = {
            CharacterId::Custom2, CharacterId::Base, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(6273u, 2u, r, 3u, StageId::FinalGrid, *crules, false);
        st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_int(7)};
        st.fighters[0].grounded = 0u;
        FrameInputs dn{};
        dn.players[0].stick_y = -127;
        dn.players[0].buttons = InputButton::Special;
        step_frame(st, dn, *crules);
        for (int f = 0; f < 6; ++f) {
            step_frame(st, FrameInputs{}, *crules);
        }
        EXPECT_TRUE(st.fighters[0].vel.y <= Fixed32::from_ratio(-46, 100));
    }
}

EDGECASE_TEST(test_pass63_item_spawner_cadence_pickup_ties_and_instant_cores) {
    const SimRules& rules = default_rules();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };

    // 1. ItemsMode::Off spawns 0 items over 600 frames; High spawns deterministically & never over LavaZone
    {
        GameState off = init_game_state(6310u, 2u, roster, 3u, StageId::Arena, rules, true, ItemsMode::Off);
        for (int f = 0; f < 600; ++f) {
            step_frame(off, FrameInputs{}, rules);
        }
        int active_off = 0;
        for (const ItemState& it : off.items) {
            if (it.phase != ItemPhase::Inactive) ++active_off;
        }
        EXPECT_EQ(active_off, 0);

        GameState hi = init_game_state(6311u, 2u, roster, 3u, StageId::CalderaForge, rules, true, ItemsMode::High);
        const StageDef& caldera = rules.stage(StageId::CalderaForge);
        int max_seen = 0;
        for (int f = 0; f < 900; ++f) {
            step_frame(hi, FrameInputs{}, rules);
            int cur = 0;
            for (const ItemState& it : hi.items) {
                if (it.phase != ItemPhase::Inactive) {
                    ++cur;
                    if (it.phase == ItemPhase::Falling && it.timer == 1080u) {
                        EXPECT_TRUE(!is_point_inside_lava(caldera, it.pos.x, Fixed32::zero()));
                    }
                }
            }
            if (cur > max_seen) max_seen = cur;
        }
        EXPECT_TRUE(max_seen >= 2 && max_seen <= static_cast<int>(kMaxItems));
    }

    // 2. Review Focus #2: Simultaneous same-tick Attack pickup tie grants held_item to ONLY ONE fighter
    {
        GameState st = init_game_state(6312u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        st.fighters[0].pos = Vec2{Fixed32::from_ratio(-40, 100), Fixed32::zero()};
        st.fighters[1].pos = Vec2{Fixed32::from_ratio(40, 100), Fixed32::zero()};
        const int8_t slot = spawn_item(st, ItemKind::PrismBlade, Vec2::zero(), rules.stage(StageId::FinalGrid));
        EXPECT_EQ(slot, static_cast<int8_t>(0));
        st.items[0].phase = ItemPhase::Grounded;
        st.items[0].pos = Vec2::zero();

        FrameInputs both_atk{};
        both_atk.players[0].buttons = InputButton::Attack;
        both_atk.players[1].buttons = InputButton::Attack;
        step_frame(st, both_atk, rules);
        const int holders = (st.fighters[0].held_item == 0 ? 1 : 0) + (st.fighters[1].held_item == 0 ? 1 : 0);
        EXPECT_EQ(holders, 1);
        EXPECT_EQ(st.items[0].phase, ItemPhase::Held);
    }

    // 3. MendCore instant touch heals -25% clamped >= 0 with MendPulse
    {
        GameState st = init_game_state(6313u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        st.fighters[0].pos = Vec2::zero();
        st.fighters[0].damage = Fixed32::from_int(18);
        const int8_t slot = spawn_item(st, ItemKind::MendCore, Vec2{Fixed32::zero(), Fixed32::from_ratio(50, 100)}, rules.stage(StageId::FinalGrid));
        st.items[static_cast<std::size_t>(slot)].phase = ItemPhase::Grounded;
        st.items[static_cast<std::size_t>(slot)].pos = Vec2::zero();
        step_frame(st, FrameInputs{}, rules);
        EXPECT_EQ(st.fighters[0].damage, Fixed32::zero());
        EXPECT_TRUE((st.fighters[0].item_flags & kFighterItemFlagMendPulse) != 0u);
        EXPECT_EQ(st.items[static_cast<std::size_t>(slot)].phase, ItemPhase::Inactive);
    }

    // 4. OverclockShard: 480f duration, +25% speed, +20% melee dmg, expires cleanly & clears on KO
    {
        GameState st = init_game_state(6314u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        st.fighters[0].pos = Vec2::zero();
        st.fighters[1].pos = Vec2{Fixed32::from_ratio(85, 100), Fixed32::zero()};
        const int8_t slot = spawn_item(st, ItemKind::OverclockShard, Vec2::zero(), rules.stage(StageId::FinalGrid));
        st.items[static_cast<std::size_t>(slot)].phase = ItemPhase::Grounded;
        step_frame(st, FrameInputs{}, rules);
        EXPECT_TRUE(st.fighters[0].overclock_frames >= 479u);
        EXPECT_TRUE((st.fighters[0].item_flags & kFighterItemFlagOverclockPulse) != 0u);

        // Overclocked Jab (base 4% -> +20% = 4.8%)
        FrameInputs jab{};
        jab.players[0].buttons = InputButton::Attack;
        step_frame(st, jab, rules);
        for (int f = 0; f < 8; ++f) {
            step_frame(st, FrameInputs{}, rules);
        }
        EXPECT_EQ(st.fighters[1].damage, Fixed32::from_ratio(48, 10));

        // Overclock run speed > normal base run_speed
        GameState run_st = init_game_state(6315u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        run_st.fighters[0].overclock_frames = 200u;
        FrameInputs run_r{};
        run_r.players[0].stick_x = 127;
        for (int f = 0; f < 15; ++f) {
            step_frame(run_st, run_r, rules);
        }
        EXPECT_TRUE(run_st.fighters[0].vel.x > rules.character(CharacterId::Base).run_speed);

        // KO clears overclock_frames
        run_st.fighters[0].pos.y = rules.stage(StageId::FinalGrid).blast_y_min - Fixed32::one();
        step_frame(run_st, FrameInputs{}, rules);
        EXPECT_EQ(run_st.fighters[0].overclock_frames, static_cast<uint16_t>(0u));
    }
}

EDGECASE_TEST(test_pass63_data_crate_prism_blade_and_arc_blaster) {
    const SimRules& rules = default_rules();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Base, CharacterId::Blitz, CharacterId::Zephyr,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };
    const StageDef& fg = rules.stage(StageId::FinalGrid);

    // 1. DataCrate: damaged by melee attacks -> breaks at 0 HP -> 1-tick Exploding -> spawns 1-2 non-crate items
    {
        GameState st = init_game_state(6320u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        st.fighters[0].pos = Vec2::zero();
        st.fighters[0].facing = 1;
        st.fighters[1].pos = Vec2{Fixed32::from_int(8), Fixed32::zero()};
        const int8_t cslot = spawn_item(st, ItemKind::DataCrate, Vec2{Fixed32::from_ratio(95, 100), Fixed32::zero()}, fg);
        st.items[static_cast<std::size_t>(cslot)].phase = ItemPhase::Grounded;
        st.items[static_cast<std::size_t>(cslot)].flags = 0u;  // Non-volatile crate

        // ForwardStrong (16% >= 14 HP) shatters crate on hit!
        FrameInputs fstr{};
        fstr.players[0].stick_x = 127;
        fstr.players[0].buttons = InputButton::Attack;
        step_frame(st, fstr, rules);
        bool saw_exploding = false;
        int dropped_items = 0;
        for (int f = 0; f < 22; ++f) {
            step_frame(st, FrameInputs{}, rules);
            if (st.items[static_cast<std::size_t>(cslot)].phase == ItemPhase::Exploding) {
                saw_exploding = true;
            }
            if (saw_exploding) {
                int non_crates = 0;
                for (const ItemState& it : st.items) {
                    if (it.phase != ItemPhase::Inactive && it.phase != ItemPhase::Exploding &&
                        it.kind != ItemKind::DataCrate) {
                        ++non_crates;
                    }
                }
                if (non_crates > dropped_items) dropped_items = non_crates;
            }
        }
        EXPECT_TRUE(saw_exploding);
        EXPECT_TRUE(dropped_items >= 1 && dropped_items <= 2);

        // Volatile crate blasts nearby defender for 18% (placed outside ForwardStrong reach, inside r=2.4 blast)
        GameState vst = init_game_state(6321u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        vst.fighters[0].pos = Vec2::zero();
        vst.fighters[0].facing = 1;
        vst.fighters[1].pos = Vec2{Fixed32::from_ratio(240, 100), Fixed32::zero()};
        const int8_t vs = spawn_item(vst, ItemKind::DataCrate, Vec2{Fixed32::from_ratio(95, 100), Fixed32::zero()}, fg);
        vst.items[static_cast<std::size_t>(vs)].phase = ItemPhase::Grounded;
        vst.items[static_cast<std::size_t>(vs)].flags = kItemFlagVolatileCrate;
        step_frame(vst, fstr, rules);
        for (int f = 0; f < 22; ++f) {
            step_frame(vst, FrameInputs{}, rules);
        }
        EXPECT_EQ(vst.fighters[1].damage, Fixed32::from_int(18));
    }

    // 2. PrismBlade: pickup sets HoldingBlade, amplifies Jab (4% -> 9%), throw & midair Grab catch by P1
    {
        GameState st = init_game_state(6322u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        st.fighters[0].pos = Vec2::zero();
        st.fighters[0].facing = 1;
        st.fighters[1].pos = Vec2{Fixed32::from_ratio(95, 100), Fixed32::zero()};
        const int8_t bs = spawn_item(st, ItemKind::PrismBlade, Vec2::zero(), fg);
        st.items[static_cast<std::size_t>(bs)].phase = ItemPhase::Grounded;

        FrameInputs p0_atk{};
        p0_atk.players[0].buttons = InputButton::Attack;
        step_frame(st, p0_atk, rules);  // Picks up blade
        EXPECT_EQ(st.fighters[0].held_item, bs);
        EXPECT_TRUE((st.fighters[0].item_flags & kFighterItemFlagHoldingBlade) != 0u);

        step_frame(st, FrameInputs{}, rules);  // Release button
        step_frame(st, p0_atk, rules);         // Blade-boosted Jab!
        for (int f = 0; f < 10; ++f) {
            step_frame(st, FrameInputs{}, rules);
        }
        EXPECT_EQ(st.fighters[1].damage, Fixed32::from_int(9));  // Base 4% + 5% blade boost!
        EXPECT_EQ(st.items[static_cast<std::size_t>(bs)].aux, static_cast<uint16_t>(11u));

        // Throw PrismBlade with Grab -> P1 catches mid-flight with Grab!
        GameState cst = init_game_state(6323u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        cst.fighters[0].pos = Vec2::zero();
        cst.fighters[0].facing = 1;
        cst.fighters[1].pos = Vec2{Fixed32::from_ratio(220, 100), Fixed32::from_ratio(40, 100)};
        cst.fighters[1].grounded = 0u;
        cst.fighters[1].action_state = ActionState::Fall;
        cst.fighters[1].facing = -1;
        const int8_t cs = spawn_item(cst, ItemKind::PrismBlade, Vec2::zero(), fg);
        cst.items[static_cast<std::size_t>(cs)].phase = ItemPhase::Held;
        cst.items[static_cast<std::size_t>(cs)].owner = 0;
        cst.fighters[0].held_item = cs;
        cst.fighters[0].item_flags = kFighterItemFlagHoldingBlade;

        FrameInputs thr{};
        thr.players[0].stick_x = 127;
        thr.players[0].buttons = InputButton::Grab;
        step_frame(cst, thr, rules);
        EXPECT_EQ(cst.fighters[0].held_item, static_cast<int8_t>(-1));
        EXPECT_EQ(cst.items[static_cast<std::size_t>(cs)].phase, ItemPhase::Thrown);

        bool caught = false;
        for (int f = 0; f < 8; ++f) {
            FrameInputs cat{};
            if (f == 0) {
                cat.players[1].buttons = InputButton::Grab;
            }
            step_frame(cst, cat, rules);
            if (cst.fighters[1].held_item == cs) {
                caught = true;
                break;
            }
        }
        EXPECT_TRUE(caught);
        EXPECT_EQ(cst.fighters[1].damage, Fixed32::zero());
        EXPECT_TRUE((cst.fighters[1].item_flags & kFighterItemFlagHoldingBlade) != 0u);
    }

    // 3. ArcBlaster: rapid fire kProjMoveIdArcBolt (6%), Blitz reflect (7.5% - Review Focus #1), empty throw (11%)
    {
        GameState st = init_game_state(6324u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        st.fighters[0].pos = Vec2::zero();
        st.fighters[0].facing = 1;
        st.fighters[1].pos = Vec2{Fixed32::from_int(3), Fixed32::zero()};
        st.fighters[1].facing = -1;
        const int8_t gs = spawn_item(st, ItemKind::ArcBlaster, Vec2::zero(), fg);
        st.items[static_cast<std::size_t>(gs)].phase = ItemPhase::Held;
        st.items[static_cast<std::size_t>(gs)].owner = 0;
        st.items[static_cast<std::size_t>(gs)].timer = 0u;
        st.fighters[0].held_item = gs;

        FrameInputs fire{};
        fire.players[0].buttons = InputButton::Attack;
        fire.players[1].stick_y = -127;
        fire.players[1].buttons = InputButton::Special;  // Blitz Reflector!
        step_frame(st, fire, rules);
        EXPECT_EQ(st.items[static_cast<std::size_t>(gs)].aux, static_cast<uint16_t>(9u));
        EXPECT_TRUE(st.fighters[0].action_state != ActionState::Attack);  // Run-and-gun without Jab lock!

        bool saw_arc_bolt = false;
        for (int f = 0; f < 16; ++f) {
            FrameInputs hold_ref{};
            hold_ref.players[1].buttons = InputButton::Special;
            step_frame(st, hold_ref, rules);
            for (const ProjectileState& p : st.projectiles) {
                if (p.active != 0u && proj_is_arc_bolt(p)) saw_arc_bolt = true;
            }
        }
        EXPECT_TRUE(saw_arc_bolt);
        EXPECT_EQ(st.fighters[0].damage, Fixed32::from_ratio(75, 10));  // Reflected 6 * 1.25 = 7.5% hit P0!

        // Empty blaster (aux == 0) Attack throws it for 11% and shatters on hit
        GameState em = init_game_state(6325u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        em.fighters[0].pos = Vec2::zero();
        em.fighters[0].facing = 1;
        em.fighters[1].pos = Vec2{Fixed32::from_ratio(160, 100), Fixed32::zero()};
        const int8_t es = spawn_item(em, ItemKind::ArcBlaster, Vec2::zero(), fg);
        em.items[static_cast<std::size_t>(es)].phase = ItemPhase::Held;
        em.items[static_cast<std::size_t>(es)].owner = 0;
        em.items[static_cast<std::size_t>(es)].aux = 0u;
        em.fighters[0].held_item = es;
        FrameInputs f0{};
        f0.players[0].buttons = InputButton::Attack;
        step_frame(em, f0, rules);
        EXPECT_EQ(em.fighters[0].held_item, static_cast<int8_t>(-1));
        for (int f = 0; f < 10; ++f) {
            step_frame(em, FrameInputs{}, rules);
        }
        EXPECT_EQ(em.fighters[1].damage, Fixed32::from_int(11));
        EXPECT_EQ(em.items[static_cast<std::size_t>(es)].phase, ItemPhase::Inactive);
    }
}

EDGECASE_TEST(test_pass63_pulse_mine_void_bomb_and_counter_riposte) {
    const SimRules& rules = default_rules();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };
    const StageDef& fg = rules.stage(StageId::FinalGrid);

    // 1. PulseMine: bonks fighter (7%) when thrown into them, sticks on terrain, arms after 30f, blasts for 22%
    {
        GameState bk = init_game_state(6330u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        bk.fighters[0].pos = Vec2::zero();
        bk.fighters[0].facing = 1;
        bk.fighters[1].pos = Vec2{Fixed32::from_ratio(150, 100), Fixed32::zero()};
        const int8_t ms = spawn_item(bk, ItemKind::PulseMine, Vec2::zero(), fg);
        bk.items[static_cast<std::size_t>(ms)].phase = ItemPhase::Held;
        bk.items[static_cast<std::size_t>(ms)].owner = 0;
        bk.fighters[0].held_item = ms;
        FrameInputs thr{};
        thr.players[0].stick_x = 127;
        thr.players[0].buttons = InputButton::Attack;
        step_frame(bk, thr, rules);
        for (int f = 0; f < 28; ++f) {
            step_frame(bk, FrameInputs{}, rules);
        }
        EXPECT_EQ(bk.fighters[1].damage, Fixed32::from_int(7));
        EXPECT_EQ(bk.items[static_cast<std::size_t>(ms)].phase, ItemPhase::Armed);

        // Armed mine ignores proximity before 30f, detonates after 30f (22% dmg, hitting anyone in r=2.6)
        GameState arm = init_game_state(6331u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        arm.fighters[0].pos = Vec2{Fixed32::from_int(-6), Fixed32::zero()};
        arm.fighters[1].pos = Vec2{Fixed32::from_ratio(50, 100), Fixed32::zero()};
        const int8_t as = spawn_item(arm, ItemKind::PulseMine, Vec2::zero(), fg);
        arm.items[static_cast<std::size_t>(as)].phase = ItemPhase::Armed;
        arm.items[static_cast<std::size_t>(as)].timer = 1200u;
        arm.items[static_cast<std::size_t>(as)].flags = 0u;  // Not live yet (<30f)
        for (int f = 0; f < 25; ++f) {
            step_frame(arm, FrameInputs{}, rules);
        }
        EXPECT_EQ(arm.fighters[1].damage, Fixed32::zero());  // Still arming!
        for (int f = 0; f < 12; ++f) {
            step_frame(arm, FrameInputs{}, rules);
        }
        EXPECT_EQ(arm.fighters[1].damage, Fixed32::from_int(22));
    }

    // 2. Review Focus #3: VoidBomb throw spares owner, 240f hand-timeout & melee strike blast all, CounterRiposte counters blast!
    {
        // Thrown VoidBomb impact spares owner (P0) while blasting P1 for 26%
        GameState th = init_game_state(6332u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        th.fighters[0].pos = Vec2::zero();
        th.fighters[0].facing = 1;
        th.fighters[1].pos = Vec2{Fixed32::from_ratio(140, 100), Fixed32::zero()};
        const int8_t bs = spawn_item(th, ItemKind::VoidBomb, Vec2::zero(), fg);
        th.items[static_cast<std::size_t>(bs)].phase = ItemPhase::Held;
        th.items[static_cast<std::size_t>(bs)].owner = 0;
        th.items[static_cast<std::size_t>(bs)].timer = 240u;
        th.items[static_cast<std::size_t>(bs)].flags = kItemFlagArmedLive;
        th.fighters[0].held_item = bs;
        FrameInputs t_in{};
        t_in.players[0].stick_x = 127;
        t_in.players[0].buttons = InputButton::Attack;
        step_frame(th, t_in, rules);
        for (int f = 0; f < 10; ++f) {
            step_frame(th, FrameInputs{}, rules);
        }
        EXPECT_EQ(th.fighters[0].damage, Fixed32::zero());  // Thrower spared!
        EXPECT_EQ(th.fighters[1].damage, Fixed32::from_int(26));

        // Fuse timeout in hand blasts holder (kItemFlagBlastHitsAll)
        GameState to = init_game_state(6333u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        to.fighters[0].pos = Vec2::zero();
        to.fighters[1].pos = Vec2{Fixed32::from_int(8), Fixed32::zero()};
        const int8_t ts = spawn_item(to, ItemKind::VoidBomb, Vec2::zero(), fg);
        to.items[static_cast<std::size_t>(ts)].phase = ItemPhase::Held;
        to.items[static_cast<std::size_t>(ts)].owner = 0;
        to.items[static_cast<std::size_t>(ts)].timer = 3u;
        to.items[static_cast<std::size_t>(ts)].flags = kItemFlagArmedLive;
        to.fighters[0].held_item = ts;
        for (int f = 0; f < 6; ++f) {
            step_frame(to, FrameInputs{}, rules);
        }
        EXPECT_EQ(to.fighters[0].damage, Fixed32::from_int(26));
        EXPECT_EQ(to.fighters[0].held_item, static_cast<int8_t>(-1));

        // Melee strike on grounded VoidBomb outside pickup reach blasts striker too (kItemFlagBlastHitsAll)
        GameState jb = init_game_state(6334u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        jb.fighters[0].pos = Vec2::zero();
        jb.fighters[0].facing = 1;
        jb.fighters[1].pos = Vec2{Fixed32::from_int(8), Fixed32::zero()};
        const int8_t js = spawn_item(jb, ItemKind::VoidBomb, Vec2{Fixed32::from_ratio(145, 100), Fixed32::zero()}, fg);
        jb.items[static_cast<std::size_t>(js)].phase = ItemPhase::Grounded;
        FrameInputs fstr{};
        fstr.players[0].stick_x = 127;
        fstr.players[0].buttons = InputButton::Attack;
        step_frame(jb, fstr, rules);
        for (int f = 0; f < 22; ++f) {
            step_frame(jb, FrameInputs{}, rules);
        }
        EXPECT_EQ(jb.fighters[0].damage, Fixed32::from_int(26));

        // Vanguard CounterRiposte cleanly counters PulseMine explosion with 0% damage taken
        GameState ctr = init_game_state(6335u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        ctr.fighters[0].pos = Vec2::zero();
        ctr.fighters[1].pos = Vec2{Fixed32::from_int(8), Fixed32::zero()};
        const int8_t cs = spawn_item(ctr, ItemKind::PulseMine, Vec2{Fixed32::from_ratio(40, 100), Fixed32::zero()}, fg);
        ctr.items[static_cast<std::size_t>(cs)].phase = ItemPhase::Armed;
        ctr.items[static_cast<std::size_t>(cs)].timer = 1175u;  // 25f elapsed -> arms in 5f right during Counter f4..21!
        ctr.items[static_cast<std::size_t>(cs)].flags = 0u;
        FrameInputs dn_b{};
        dn_b.players[0].stick_y = -127;
        dn_b.players[0].buttons = InputButton::Special;
        step_frame(ctr, dn_b, rules);
        bool countered = false;
        for (int f = 0; f < 14; ++f) {
            step_frame(ctr, FrameInputs{}, rules);
            if (ctr.fighters[0].special_phase == 1u) countered = true;
        }
        EXPECT_TRUE(countered);
        EXPECT_EQ(ctr.fighters[0].damage, Fixed32::zero());
    }
}

EDGECASE_TEST(test_pass63_singularity_core_forced_drops_and_6p_rollback_determinism) {
    const SimRules& rules = default_rules();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Base, CharacterId::Striker, CharacterId::Blitz,
        CharacterId::Zephyr, CharacterId::Titan, CharacterId::Quake,
    };
    const StageDef& fg = rules.stage(StageId::FinalGrid);

    // 1. Review Focus #4: SingularityCore pulls unshielded grounded foe (and off edge -> Fall), Shield resists, radial burst 16%
    {
        GameState st = init_game_state(6340u, 3u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        st.fighters[0].pos = Vec2{Fixed32::from_int(-8), Fixed32::zero()};  // Owner (spared)
        st.fighters[1].pos = Vec2{Fixed32::from_int(3), Fixed32::zero()};   // Unshielded grounded target
        st.fighters[2].pos = Vec2{Fixed32::from_int(-3), Fixed32::zero()};  // Shielded grounded target
        const int8_t ss = spawn_item(st, ItemKind::SingularityCore, Vec2{Fixed32::zero(), Fixed32::from_int(2)}, fg);
        st.items[static_cast<std::size_t>(ss)].phase = ItemPhase::Armed;
        st.items[static_cast<std::size_t>(ss)].owner = 0;
        st.items[static_cast<std::size_t>(ss)].timer = 150u;
        st.items[static_cast<std::size_t>(ss)].pos = Vec2{Fixed32::zero(), Fixed32::from_int(2)};

        FrameInputs hold_sh{};
        hold_sh.players[2].buttons = InputButton::Shield;
        for (int f = 0; f < 25; ++f) {
            step_frame(st, hold_sh, rules);
        }
        // P1 pulled inward toward x=0; P2 holding Shield resisted pull!
        EXPECT_TRUE(st.fighters[1].pos.x < Fixed32::from_ratio(200, 100));
        EXPECT_TRUE(st.fighters[2].pos.x <= Fixed32::from_ratio(-280, 100));

        // Step until 150f timer finishes -> radial outward 16% blast hits P1 (spares owner P0)
        for (int f = 0; f < 132; ++f) {
            step_frame(st, FrameInputs{}, rules);
        }
        EXPECT_EQ(st.fighters[0].damage, Fixed32::zero());
        EXPECT_EQ(st.fighters[1].damage, Fixed32::from_int(16));
        EXPECT_EQ(st.items[static_cast<std::size_t>(ss)].phase, ItemPhase::Inactive);
    }

    // 2. Review Focus #2: Forced drop on high KB (>= 55) and KO keeps held_item & HoldingBlade consistent
    {
        GameState fd = init_game_state(6341u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        fd.fighters[0].pos = Vec2::zero();
        fd.fighters[0].facing = 1;
        fd.fighters[1].pos = Vec2{Fixed32::from_ratio(95, 100), Fixed32::zero()};
        fd.fighters[1].damage = Fixed32::from_int(80);  // High % so FStrong KB >= 55 forces drop!
        const int8_t bs = spawn_item(fd, ItemKind::PrismBlade, Vec2::zero(), fg);
        fd.items[static_cast<std::size_t>(bs)].phase = ItemPhase::Held;
        fd.items[static_cast<std::size_t>(bs)].owner = 1;
        fd.fighters[1].held_item = bs;
        fd.fighters[1].item_flags = kFighterItemFlagHoldingBlade;

        FrameInputs fstr{};
        fstr.players[0].stick_x = 127;
        fstr.players[0].buttons = InputButton::Attack;
        step_frame(fd, fstr, rules);
        for (int f = 0; f < 18; ++f) {
            step_frame(fd, FrameInputs{}, rules);
        }
        EXPECT_EQ(fd.fighters[1].held_item, static_cast<int8_t>(-1));
        EXPECT_EQ(static_cast<uint8_t>(fd.fighters[1].item_flags & kFighterItemFlagHoldingBlade), static_cast<uint8_t>(0u));
        EXPECT_TRUE(fd.items[static_cast<std::size_t>(bs)].phase == ItemPhase::Falling ||
                    fd.items[static_cast<std::size_t>(bs)].phase == ItemPhase::Grounded);
    }

    // 3. 6-player 300-frame active match with ItemsMode::High is bit-identical across runs
    {
        auto run_6p = [&]() {
            GameState s = init_game_state(6342u, 6u, roster, 4u, StageId::Arena, rules, true, ItemsMode::High);
            for (uint32_t f = 0u; f < 300u; ++f) {
                FrameInputs in{};
                for (std::size_t p = 0u; p < 6u; ++p) {
                    const uint32_t h = (f * 31u + static_cast<uint32_t>(p) * 17u) % 24u;
                    in.players[p].stick_x = (h < 10u) ? 127 : ((h < 20u) ? -127 : 0);
                    if (h == 3u) in.players[p].buttons = InputButton::Attack;
                    if (h == 9u) in.players[p].buttons = InputButton::Grab;
                    if (h == 15u) in.players[p].buttons = InputButton::Jump;
                }
                step_frame(s, in, rules);
                // Verify held_item referential integrity on every single tick!
                for (std::size_t p = 0u; p < 6u; ++p) {
                    const int8_t hi = s.fighters[p].held_item;
                    if (hi >= 0) {
                        EXPECT_TRUE(hi < static_cast<int8_t>(kMaxItems));
                        EXPECT_EQ(s.items[static_cast<std::size_t>(hi)].phase, ItemPhase::Held);
                        EXPECT_EQ(s.items[static_cast<std::size_t>(hi)].owner, static_cast<int8_t>(p));
                    }
                }
            }
            return checksum(s);
        };
        const uint64_t chk_a = run_6p();
        const uint64_t chk_b = run_6p();
        EXPECT_EQ(chk_a, chk_b);
    }
}

EDGECASE_TEST(test_pass63_review_fixes_thrown_owner_blade_land_cancel_and_air_speed) {
    const SimRules& rules = default_rules();
    const StageDef& fg = rules.stage(StageId::FinalGrid);
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Base, CharacterId::Striker, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };

    // 1. Important #1: Thrown PrismBlade & empty ArcBlaster preserve thrower owner -> NO free escape_invuln!
    for (ItemKind tk : {ItemKind::PrismBlade, ItemKind::ArcBlaster}) {
        GameState st = init_game_state(6391u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        st.fighters[0].pos = Vec2{Fixed32::from_int(-2), Fixed32::zero()};
        st.fighters[1].pos = Vec2{Fixed32::from_ratio(100, 100), Fixed32::zero()};
        const int8_t slot = spawn_item(st, tk, Vec2{Fixed32::from_ratio(75, 100), Fixed32::from_ratio(80, 100)}, fg);
        ItemState& it = st.items[static_cast<std::size_t>(slot)];
        it.phase = ItemPhase::Thrown;
        it.owner = 0;
        it.facing = 1;
        it.vel = Vec2{Fixed32::from_ratio(45, 100), Fixed32::zero()};
        it.aux = (tk == ItemKind::ArcBlaster) ? 0u : 5u;

        bool hit_landed = false;
        for (int f = 0; f < 6; ++f) {
            step_frame(st, FrameInputs{}, rules);
            if (st.fighters[1].damage > Fixed32::zero()) {
                hit_landed = true;
                EXPECT_EQ(st.fighters[1].invuln_frames, static_cast<uint16_t>(0u));
                break;
            }
        }
        EXPECT_TRUE(hit_landed);
    }

    // 2. Important #2: Landing-canceling the 12th (final) PrismBlade aerial swing shatters the spent blade!
    {
        GameState st = init_game_state(6392u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_ratio(30, 100)};
        st.fighters[0].vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(-18, 100)};
        st.fighters[0].grounded = 0u;
        st.fighters[0].action_state = ActionState::Fall;
        st.fighters[1].pos = Vec2{Fixed32::from_int(6), Fixed32::zero()};
        const int8_t bs = spawn_item(st, ItemKind::PrismBlade, Vec2::zero(), fg);
        st.items[static_cast<std::size_t>(bs)].phase = ItemPhase::Held;
        st.items[static_cast<std::size_t>(bs)].owner = 0;
        st.items[static_cast<std::size_t>(bs)].aux = 1u;  // Final swing!
        st.fighters[0].held_item = bs;
        st.fighters[0].item_flags = kFighterItemFlagHoldingBlade;

        FrameInputs nair{};
        nair.players[0].buttons = InputButton::Attack;
        step_frame(st, nair, rules);  // Starts NeutralAir -> decrements aux 1 -> 0
        EXPECT_EQ(st.items[static_cast<std::size_t>(bs)].aux, static_cast<uint16_t>(0u));

        // Land within 2-4 frames while NeutralAir is still active -> enters Landing -> spent blade MUST shatter!
        for (int f = 0; f < 6; ++f) {
            step_frame(st, FrameInputs{}, rules);
        }
        EXPECT_EQ(st.fighters[0].grounded, static_cast<uint8_t>(1u));
        EXPECT_EQ(st.fighters[0].held_item, static_cast<int8_t>(-1));
        EXPECT_EQ(static_cast<uint8_t>(st.fighters[0].item_flags & kFighterItemFlagHoldingBlade), static_cast<uint8_t>(0u));
        EXPECT_EQ(st.items[static_cast<std::size_t>(bs)].phase, ItemPhase::Inactive);
    }

    // 3. Important #4: OverclockShard (+25%) and DataCrate (0.78x) scale airborne horizontal speed across frames
    {
        auto measure_air_vx = [&](bool overclock, bool carry_crate) {
            GameState s = init_game_state(6393u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
            s.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_int(4)};
            s.fighters[0].grounded = 0u;
            s.fighters[0].action_state = ActionState::Fall;
            s.fighters[1].pos = Vec2{Fixed32::from_int(-6), Fixed32::zero()};
            if (overclock) {
                s.fighters[0].overclock_frames = 300u;
            }
            if (carry_crate) {
                const int8_t cs = spawn_item(s, ItemKind::DataCrate, Vec2::zero(), fg);
                s.items[static_cast<std::size_t>(cs)].phase = ItemPhase::Held;
                s.items[static_cast<std::size_t>(cs)].owner = 0;
                s.fighters[0].held_item = cs;
            }
            FrameInputs right{};
            right.players[0].stick_x = 127;
            for (int f = 0; f < 14; ++f) {
                step_frame(s, right, rules);
            }
            return s.fighters[0].vel.x;
        };

        const Fixed32 base_vx = measure_air_vx(false, false);
        const Fixed32 oc_vx = measure_air_vx(true, false);
        const Fixed32 crate_vx = measure_air_vx(false, true);
        EXPECT_TRUE(oc_vx > base_vx * Fixed32::from_ratio(115, 100));
        EXPECT_TRUE(crate_vx < base_vx * Fixed32::from_ratio(85, 100));
    }
}

EDGECASE_TEST(test_zephyr_holdable_inhale_vortex_loops_and_caps) {
    const SimRules rules = default_rules();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Zephyr, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };

    // 1. Holding Special sustains suction past frame 26 and releases cleanly
    {
        GameState st = init_game_state(6701u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        st.fighters[0].pos = Vec2{Fixed32::from_int(-5), Fixed32::zero()};
        st.fighters[0].facing = 1;
        st.fighters[1].pos = Vec2{Fixed32::from_int(8), Fixed32::zero()};

        FrameInputs hold_sp{};
        hold_sp.players[0].buttons = InputButton::Special;
        for (int f = 0; f < 45; ++f) {
            step_frame(st, hold_sp, rules);
        }
        EXPECT_EQ(st.fighters[0].action_state, ActionState::Attack);
        EXPECT_EQ(st.fighters[0].special_phase, static_cast<uint8_t>(0u));
        EXPECT_TRUE(st.fighters[0].state_frame >= 6u && st.fighters[0].state_frame <= 28u);

        // Release Special -> transitions to recovery -> Idle within 14 frames
        for (int f = 0; f < 16; ++f) {
            step_frame(st, FrameInputs{}, rules);
        }
        EXPECT_EQ(st.fighters[0].action_state, ActionState::Idle);
    }

    // 2. Continuous Special hold hits 120f cap and exits cleanly
    {
        GameState st = init_game_state(6702u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        st.fighters[0].pos = Vec2{Fixed32::from_int(-5), Fixed32::zero()};
        st.fighters[0].facing = 1;
        st.fighters[1].pos = Vec2{Fixed32::from_int(8), Fixed32::zero()};

        FrameInputs hold_sp{};
        hold_sp.players[0].buttons = InputButton::Special;
        for (int f = 0; f < 150; ++f) {
            step_frame(st, hold_sp, rules);
        }
        EXPECT_TRUE(st.fighters[0].action_state == ActionState::Idle);
    }
}

EDGECASE_TEST(test_zephyr_inhale_carry_grace_and_swallow_copy) {
    const SimRules rules = default_rules();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Zephyr, CharacterId::Striker, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };
    GameState st = init_game_state(6703u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
    st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
    st.fighters[0].facing = 1;
    st.fighters[1].pos = Vec2{Fixed32::from_ratio(115, 100), Fixed32::zero()};
    st.fighters[1].facing = -1;

    // Give Striker a held PrismBlade; capturing must cleanly drop it
    const StageDef& fg = rules.stage(StageId::FinalGrid);
    const int8_t item_slot = spawn_item(st, ItemKind::PrismBlade, st.fighters[1].pos, fg);
    st.items[static_cast<std::size_t>(item_slot)].phase = ItemPhase::Held;
    st.items[static_cast<std::size_t>(item_slot)].owner = 1;
    st.fighters[1].held_item = item_slot;
    st.fighters[1].item_flags = kFighterItemFlagHoldingBlade;

    // Start NeutralSpecial on frame 0, then hold Special + Down across capture and during grace frames 0..9!
    FrameInputs sp_start{};
    sp_start.players[0].buttons = InputButton::Special;
    step_frame(st, sp_start, rules);

    FrameInputs sp_down{};
    sp_down.players[0].buttons = InputButton::Special;
    sp_down.players[0].stick_y = -127;

    bool entered_carry = false;
    int carry_ticks_under_grace = 0;
    for (int f = 0; f < 30; ++f) {
        step_frame(st, sp_down, rules);
        if (st.fighters[0].action_state == ActionState::InhaleCarry &&
            st.fighters[0].special_phase == 0u) {
            if (!entered_carry) {
                entered_carry = true;
                EXPECT_EQ(st.fighters[1].action_state, ActionState::Swallowed);
                EXPECT_EQ(st.fighters[1].held_item, static_cast<int8_t>(-1));
            }
            if (st.fighters[0].state_frame < 10u) {
                ++carry_ticks_under_grace;
                EXPECT_EQ(st.fighters[0].copied_character, static_cast<int8_t>(-1));
            }
        }
        if (st.fighters[0].copied_character == static_cast<int8_t>(CharacterId::Striker)) {
            break;
        }
    }
    EXPECT_TRUE(entered_carry);
    EXPECT_EQ(carry_ticks_under_grace, 10);
    EXPECT_EQ(st.fighters[0].copied_character, static_cast<int8_t>(CharacterId::Striker));
    EXPECT_EQ(st.fighters[1].damage, Fixed32::from_int(5));
    EXPECT_EQ(st.fighters[1].action_state, ActionState::Fall);
    EXPECT_TRUE(st.fighters[1].invuln_frames >= 10u);
    EXPECT_EQ(st.fighters[0].grab_partner, static_cast<int8_t>(-1));
    EXPECT_EQ(st.fighters[1].grab_partner, static_cast<int8_t>(-1));
}

EDGECASE_TEST(test_zephyr_spit_star_bowling_wall_bounce_and_uniform_range) {
    const SimRules rules = default_rules();

    // 1. Bowling through a 3rd player, passing through platforms, never hitting spitter, no copy
    {
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Zephyr, CharacterId::Blitz, CharacterId::Titan,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(6704u, 3u, roster, 3u, StageId::Arena, rules, false);
        st.fighters[0].pos = Vec2{Fixed32::from_int(-6), Fixed32::zero()};
        st.fighters[0].facing = 1;
        st.fighters[0].action_state = ActionState::InhaleCarry;
        st.fighters[0].state_frame = 12u;
        st.fighters[0].grab_partner = 1;
        st.fighters[0].grab_timer = 70u;
        st.fighters[1].pos = st.fighters[0].pos;
        st.fighters[1].action_state = ActionState::Swallowed;
        st.fighters[1].grab_partner = 0;
        st.fighters[1].grounded = 0u;
        // 3rd fighter standing down-range to be bowled over!
        st.fighters[2].pos = Vec2{Fixed32::from_int(1), Fixed32::zero()};
        st.fighters[2].facing = -1;

        FrameInputs spit{};
        spit.players[0].buttons = InputButton::Attack;
        step_frame(st, spit, rules);
        EXPECT_EQ(st.fighters[0].copied_character, static_cast<int8_t>(-1));
        EXPECT_EQ(st.fighters[1].action_state, ActionState::SpitStar);
        EXPECT_EQ(st.fighters[1].damage, Fixed32::from_int(10));

        bool bowled_p2 = false;
        for (int f = 0; f < 30; ++f) {
            step_frame(st, FrameInputs{}, rules);
            if (st.fighters[2].damage >= Fixed32::from_int(12)) {
                bowled_p2 = true;
            }
        }
        EXPECT_TRUE(bowled_p2);
        EXPECT_EQ(st.fighters[0].damage, Fixed32::zero());  // Never hits spitter
        EXPECT_TRUE(st.fighters[1].action_state != ActionState::SpitStar);
    }

    // 2. Uniform horizontal SpitStar flight range for fast-faller Blitz vs floaty Zephyr
    auto measure_spit_travel = [&](CharacterId victim_cid) -> Fixed32 {
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Zephyr, victim_cid, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(6705u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        st.fighters[0].pos = Vec2{Fixed32::from_int(-10), Fixed32::zero()};
        st.fighters[0].facing = 1;
        st.fighters[0].action_state = ActionState::InhaleCarry;
        st.fighters[0].state_frame = 12u;
        st.fighters[0].grab_partner = 1;
        st.fighters[0].grab_timer = 70u;
        st.fighters[1].pos = st.fighters[0].pos;
        st.fighters[1].action_state = ActionState::Swallowed;
        st.fighters[1].grab_partner = 0;
        st.fighters[1].grounded = 0u;

        FrameInputs spit{};
        spit.players[0].buttons = InputButton::Special;
        step_frame(st, spit, rules);
        const Fixed32 start_x = st.fighters[1].pos.x;
        Fixed32 end_x = start_x;
        for (int f = 0; f < 30; ++f) {
            step_frame(st, FrameInputs{}, rules);
            end_x = st.fighters[1].pos.x;
            if (st.fighters[1].action_state != ActionState::SpitStar) {
                break;
            }
        }
        return end_x - start_x;
    };
    const Fixed32 blitz_dist = measure_spit_travel(CharacterId::Blitz);
    const Fixed32 zephyr_dist = measure_spit_travel(CharacterId::Zephyr);
    EXPECT_TRUE(blitz_dist > Fixed32::from_int(11));
    EXPECT_TRUE(abs(blitz_dist - zephyr_dist) < Fixed32::from_ratio(150, 100));

    // 3. Solid wall hit reverses X cleanly into Hitstun (Starship Cruiser dorsal fin wall)
    {
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Zephyr, CharacterId::Base, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(6706u, 2u, roster, 3u, StageId::StarshipCruiser, rules, false);
        // Right of dorsal fin sheer wall facing left into wall
        st.fighters[0].pos = Vec2{Fixed32::from_int(5), Fixed32::from_ratio(-240, 100)};
        st.fighters[0].facing = -1;
        st.fighters[0].grounded = 1u;
        st.fighters[0].action_state = ActionState::InhaleCarry;
        st.fighters[0].state_frame = 12u;
        st.fighters[0].grab_partner = 1;
        st.fighters[0].grab_timer = 70u;
        st.fighters[1].pos = st.fighters[0].pos;
        st.fighters[1].action_state = ActionState::Swallowed;
        st.fighters[1].grab_partner = 0;
        st.fighters[1].grounded = 0u;

        FrameInputs spit{};
        spit.players[0].buttons = InputButton::Attack;
        step_frame(st, spit, rules);
        bool bounced_right = false;
        for (int f = 0; f < 25; ++f) {
            step_frame(st, FrameInputs{}, rules);
            if (st.fighters[1].action_state == ActionState::Hitstun &&
                st.fighters[1].knockback_vel.x > Fixed32::zero()) {
                bounced_right = true;
                break;
            }
        }
        EXPECT_TRUE(bounced_right);
    }
}

EDGECASE_TEST(test_zephyr_swallowed_mash_out_and_third_party_interrupt) {
    const SimRules rules = default_rules();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Zephyr, CharacterId::Base, CharacterId::Titan,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };

    // 1. Victim mashing shortens grab_timer by 7f/tick and breaks free overhead with invuln
    {
        GameState st = init_game_state(6707u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        st.fighters[0].action_state = ActionState::InhaleCarry;
        st.fighters[0].state_frame = 5u;
        st.fighters[0].grab_partner = 1;
        st.fighters[0].grab_timer = 80u;
        st.fighters[1].pos = st.fighters[0].pos;
        st.fighters[1].action_state = ActionState::Swallowed;
        st.fighters[1].grab_partner = 0;
        st.fighters[1].grounded = 0u;

        int escape_frame = -1;
        for (int f = 0; f < 30; ++f) {
            FrameInputs fi{};
            fi.players[1].buttons = ((f & 1) == 0) ? InputButton::Attack : InputButton::Jump;
            step_frame(st, fi, rules);
            if (st.fighters[1].action_state != ActionState::Swallowed) {
                escape_frame = f;
                break;
            }
        }
        EXPECT_TRUE(escape_frame >= 0 && escape_frame <= 15);
        EXPECT_EQ(st.fighters[1].action_state, ActionState::Fall);
        EXPECT_TRUE(st.fighters[1].invuln_frames >= 12u);
        EXPECT_EQ(st.fighters[0].grab_partner, static_cast<int8_t>(-1));
        EXPECT_EQ(st.fighters[1].grab_partner, static_cast<int8_t>(-1));
    }

    // 2. Third-party hit on InhaleCarry holder frees Swallowed victim cleanly with 0 damage & invuln
    {
        GameState st = init_game_state(6708u, 3u, roster, 3u, StageId::FinalGrid, rules, false);
        st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        st.fighters[0].action_state = ActionState::InhaleCarry;
        st.fighters[0].state_frame = 10u;
        st.fighters[0].grab_partner = 1;
        st.fighters[0].grab_timer = 90u;
        st.fighters[1].pos = st.fighters[0].pos;
        st.fighters[1].action_state = ActionState::Swallowed;
        st.fighters[1].grab_partner = 0;
        st.fighters[1].grounded = 0u;
        st.fighters[2].pos = Vec2{Fixed32::from_ratio(140, 100), Fixed32::zero()};
        st.fighters[2].facing = -1;

        FrameInputs atk{};
        atk.players[2].buttons = InputButton::Attack;
        step_frame(st, atk, rules);
        for (int f = 0; f < 12; ++f) {
            step_frame(st, FrameInputs{}, rules);
        }
        EXPECT_TRUE(st.fighters[0].damage > Fixed32::zero());
        EXPECT_EQ(st.fighters[1].damage, Fixed32::zero());
        EXPECT_TRUE(st.fighters[1].action_state != ActionState::Swallowed);
        EXPECT_EQ(st.fighters[0].grab_partner, static_cast<int8_t>(-1));
        EXPECT_EQ(st.fighters[1].grab_partner, static_cast<int8_t>(-1));
    }
}

EDGECASE_TEST(test_zephyr_offstage_carry_drop_tiebreak_and_symmetric_clash) {
    const SimRules rules = default_rules();

    // 1. Offstage carry-drop: no midair multi-jump; victim KOs on frame T while holder spared on T, KOs T+1
    {
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Zephyr, CharacterId::Base, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(6709u, 2u, roster, 1u, StageId::Arena, rules, false);
        const StageDef& arena = rules.stage(StageId::Arena);
        st.fighters[0].pos = Vec2{arena.floor_x_max + Fixed32::from_int(3), arena.blast_y_min + Fixed32::from_ratio(50, 100)};
        st.fighters[0].vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(-35, 100)};
        st.fighters[0].grounded = 0u;
        st.fighters[0].action_state = ActionState::InhaleCarry;
        st.fighters[0].state_frame = 15u;
        st.fighters[0].special_aux = 1u;  // Airborne offstage carry
        st.fighters[0].jumps_remaining = 4u;
        st.fighters[0].grab_partner = 1;
        st.fighters[0].grab_timer = 90u;
        st.fighters[1].pos = st.fighters[0].pos;
        st.fighters[1].action_state = ActionState::Swallowed;
        st.fighters[1].grab_partner = 0;
        st.fighters[1].grounded = 0u;

        // Pressing Jump offstage while carrying must NOT grant a midair jump!
        FrameInputs try_jmp{};
        try_jmp.players[0].buttons = InputButton::Jump;
        step_frame(st, try_jmp, rules);
        EXPECT_TRUE(st.fighters[0].vel.y < Fixed32::zero());

        // Step until Swallowed victim crosses blast_y_min
        bool victim_ko_first = false;
        for (int f = 0; f < 10; ++f) {
            step_frame(st, FrameInputs{}, rules);
            if (st.fighters[1].stocks == 0u && st.fighters[0].stocks == 1u) {
                victim_ko_first = true;
                break;
            }
        }
        EXPECT_TRUE(victim_ko_first);
        // Stepping 1 more frame KOs Zephyr cleanly too if match kept running
        step_frame(st, FrameInputs{}, rules);
        EXPECT_EQ(st.fighters[0].stocks, static_cast<uint8_t>(0u));
    }

    // 2. Symmetric double-Zephyr mutual inhale clash -> neither enters InhaleCarry
    {
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Zephyr, CharacterId::Zephyr, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(6710u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        st.fighters[0].pos = Vec2{Fixed32::from_ratio(-65, 100), Fixed32::zero()};
        st.fighters[0].facing = 1;
        st.fighters[1].pos = Vec2{Fixed32::from_ratio(65, 100), Fixed32::zero()};
        st.fighters[1].facing = -1;

        FrameInputs both_sp{};
        both_sp.players[0].buttons = InputButton::Special;
        both_sp.players[1].buttons = InputButton::Special;
        for (int f = 0; f < 18; ++f) {
            step_frame(st, both_sp, rules);
            EXPECT_TRUE(st.fighters[0].action_state != ActionState::InhaleCarry);
            EXPECT_TRUE(st.fighters[1].action_state != ActionState::InhaleCarry);
        }
    }
}

EDGECASE_TEST(test_pass67_review_fixes_singularity_helpless_slot_symmetry_and_platform) {
    const SimRules rules = default_rules();

    // 1. Important #1: Active SingularityCore must NOT pull Swallowed victim out of InhaleCarry holder
    {
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Zephyr, CharacterId::Base, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(6751u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Med);
        const StageDef& fg = rules.stage(StageId::FinalGrid);
        st.fighters[0].pos = Vec2{Fixed32::from_int(-2), Fixed32::zero()};
        st.fighters[0].facing = 1;
        st.fighters[0].action_state = ActionState::InhaleCarry;
        st.fighters[0].state_frame = 5u;
        st.fighters[0].grab_partner = 1;
        st.fighters[0].grab_timer = 90u;
        st.fighters[1].pos = st.fighters[0].pos;
        st.fighters[1].action_state = ActionState::Swallowed;
        st.fighters[1].grab_partner = 0;
        st.fighters[1].grounded = 0u;

        const int8_t slot = spawn_item(
            st, ItemKind::SingularityCore,
            Vec2{Fixed32::from_ratio(50, 100), Fixed32::from_ratio(60, 100)}, fg, false);
        EXPECT_TRUE(slot >= 0);
        st.items[static_cast<std::size_t>(slot)].phase = ItemPhase::Armed;
        st.items[static_cast<std::size_t>(slot)].timer = 120u;
        st.items[static_cast<std::size_t>(slot)].owner = 1;

        for (int f = 0; f < 15; ++f) {
            step_frame(st, FrameInputs{}, rules);
            EXPECT_EQ(st.fighters[1].pos.x.raw, st.fighters[0].pos.x.raw);
            EXPECT_EQ(st.fighters[1].pos.y.raw, st.fighters[0].pos.y.raw);
            EXPECT_EQ(st.fighters[0].pos.x.raw, Fixed32::from_int(-2).raw);
        }
    }

    // 2. Important #2: Capturing/releasing a helpless==1u fighter clears helpless so granted jump works
    {
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Zephyr, CharacterId::Base, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(6752u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_int(3)};
        st.fighters[0].grounded = 0u;
        st.fighters[0].action_state = ActionState::Attack;
        st.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::NeutralSpecial);
        st.fighters[0].state_frame = 8u;
        st.fighters[0].facing = 1;
        st.fighters[1].pos = Vec2{Fixed32::from_ratio(80, 100), Fixed32::from_int(3)};
        st.fighters[1].grounded = 0u;
        st.fighters[1].action_state = ActionState::Fall;
        st.fighters[1].helpless = 1u;
        st.fighters[1].jumps_remaining = 0u;

        FrameInputs hold_sp{};
        hold_sp.players[0].buttons = InputButton::Special;
        step_frame(st, hold_sp, rules);
        EXPECT_EQ(st.fighters[0].action_state, ActionState::InhaleCarry);
        EXPECT_EQ(st.fighters[1].action_state, ActionState::Swallowed);
        EXPECT_EQ(st.fighters[1].helpless, static_cast<uint8_t>(0u));

        // Now swallow-release P1 overhead and verify P1 can use the granted recovery jump!
        st.fighters[0].state_frame = 12u;
        FrameInputs down_in{};
        down_in.players[0].stick_y = -127;
        step_frame(st, down_in, rules);
        EXPECT_EQ(st.fighters[1].action_state, ActionState::Fall);
        EXPECT_EQ(st.fighters[1].helpless, static_cast<uint8_t>(0u));
        EXPECT_TRUE(st.fighters[1].jumps_remaining >= 1u);

        FrameInputs jmp{};
        jmp.players[1].buttons = InputButton::Jump;
        step_frame(st, jmp, rules);
        EXPECT_EQ(st.fighters[1].action_state, ActionState::Jump);
    }

    // 3. Important #3: P0=Zephyr/P1=Victim vs P0=Victim/P1=Zephyr release symmetry (timers & shield_hp bit-identical)
    {
        auto run_swallow_release = [&](bool zephyr_is_p0, bool do_spit) -> FighterState {
            const std::array<CharacterId, kMaxPlayers> roster = {
                zephyr_is_p0 ? CharacterId::Zephyr : CharacterId::Base,
                zephyr_is_p0 ? CharacterId::Base : CharacterId::Zephyr,
                CharacterId::Base, CharacterId::Base, CharacterId::Base, CharacterId::Base,
            };
            const std::size_t z = zephyr_is_p0 ? 0u : 1u;
            const std::size_t v = zephyr_is_p0 ? 1u : 0u;
            GameState st = init_game_state(6753u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
            st.fighters[z].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
            st.fighters[z].facing = 1;
            st.fighters[z].action_state = ActionState::InhaleCarry;
            st.fighters[z].state_frame = 12u;
            st.fighters[z].grab_partner = static_cast<int8_t>(v);
            st.fighters[z].grab_timer = 70u;

            st.fighters[v].pos = st.fighters[z].pos;
            st.fighters[v].action_state = ActionState::Swallowed;
            st.fighters[v].grab_partner = static_cast<int8_t>(z);
            st.fighters[v].grounded = 0u;
            st.fighters[v].overclock_frames = 30u;
            st.fighters[v].shield_hp = Fixed32::from_int(20);
            st.fighters[v].ledge_cooldown = 10u;

            FrameInputs fi{};
            if (do_spit) {
                fi.players[z].buttons = InputButton::Attack;
            } else {
                fi.players[z].stick_y = -127;
            }
            step_frame(st, fi, rules);
            return st.fighters[v];
        };

        for (bool do_spit : {false, true}) {
            const FighterState vic_when_z0 = run_swallow_release(true, do_spit);
            const FighterState vic_when_z1 = run_swallow_release(false, do_spit);
            EXPECT_EQ(vic_when_z0.action_state, vic_when_z1.action_state);
            EXPECT_EQ(vic_when_z0.overclock_frames, vic_when_z1.overclock_frames);
            EXPECT_EQ(vic_when_z0.shield_hp.raw, vic_when_z1.shield_hp.raw);
            EXPECT_EQ(vic_when_z0.ledge_cooldown, vic_when_z1.ledge_cooldown);
            EXPECT_EQ(vic_when_z0.invuln_frames, vic_when_z1.invuln_frames);
            EXPECT_EQ(vic_when_z0.pos.x.raw, vic_when_z1.pos.x.raw);
            EXPECT_EQ(vic_when_z0.pos.y.raw, vic_when_z1.pos.y.raw);
            EXPECT_EQ(vic_when_z0.vel.x.raw, vic_when_z1.vel.x.raw);
            EXPECT_EQ(vic_when_z0.vel.y.raw, vic_when_z1.vel.y.raw);
        }
    }

    // 4. Important #5: SpitStar genuinely crosses an Arena pass-through platform vertically without popping
    {
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Zephyr, CharacterId::Base, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(6754u, 2u, roster, 3u, StageId::Arena, rules, false);
        const StageDef& arena = rules.stage(StageId::Arena);
        const PlatformDef& plat = arena.platforms[0];  // Left side pass-through platform
        st.fighters[1].pos = Vec2{plat.x_min + Fixed32::from_ratio(50, 100), plat.y + Fixed32::from_ratio(10, 100)};
        st.fighters[1].vel = Vec2{Fixed32::from_ratio(40, 100), Fixed32::from_ratio(-12, 100)};
        st.fighters[1].facing = 1;
        st.fighters[1].grounded = 0u;
        st.fighters[1].action_state = ActionState::SpitStar;
        st.fighters[1].grab_timer = 18u;
        st.fighters[1].special_aux = 0u;

        bool crossed_below_plat_still_star = false;
        for (int f = 0; f < 6; ++f) {
            step_frame(st, FrameInputs{}, rules);
            if (st.fighters[1].pos.x >= plat.x_min && st.fighters[1].pos.x <= plat.x_max &&
                st.fighters[1].pos.y < plat.y &&
                st.fighters[1].action_state == ActionState::SpitStar) {
                crossed_below_plat_still_star = true;
                break;
            }
        }
        EXPECT_TRUE(crossed_below_plat_still_star);
    }
}

EDGECASE_TEST(test_pass68_gravity_calibration_and_citadel_climb) {
    const SimRules rules = default_rules();

    // 1. Calibrated calmer gravity & terminal fall speed across all 6 fighters
    struct GravExpect {
        CharacterId id;
        int grav_milli;
        int max_fall_centi;
        int min_apex_frames;
    };
    static constexpr std::array<GravExpect, 6> kExpect = {{
        {CharacterId::Base,    23, 36, 22},
        {CharacterId::Striker, 31, 45, 18},
        {CharacterId::Blitz,   34, 47, 17},
        {CharacterId::Zephyr,  15, 28, 28},
        {CharacterId::Titan,   24, 39, 21},
        {CharacterId::Quake,   25, 40, 20},
    }};

    for (const GravExpect& ge : kExpect) {
        const CharacterDef& cdef = rules.character(ge.id);
        EXPECT_EQ(cdef.gravity.raw, Fixed32::from_ratio(ge.grav_milli, 1000).raw);
        EXPECT_EQ(cdef.max_fall_speed.raw, Fixed32::from_ratio(ge.max_fall_centi, 100).raw);

        // Simulate a real full-hop on FinalGrid: verify preserved height >= 4.85u and calmer apex
        const std::array<CharacterId, kMaxPlayers> roster = {
            ge.id, CharacterId::Base, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(6801u, 1u, roster, 3u, StageId::FinalGrid, rules, false);
        st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        st.fighters[0].grounded = 1u;

        FrameInputs hold_jump{};
        hold_jump.players[0].buttons = InputButton::Jump;

        Fixed32 max_y = Fixed32::zero();
        int air_frames_to_apex = 0;
        bool left_ground = false;
        for (int f = 0; f < 60; ++f) {
            step_frame(st, (f < 10) ? hold_jump : FrameInputs{}, rules);
            if (!left_ground && st.fighters[0].grounded == 0u) {
                left_ground = true;
            }
            if (left_ground && st.fighters[0].pos.y > max_y) {
                max_y = st.fighters[0].pos.y;
                ++air_frames_to_apex;
            }
        }
        EXPECT_TRUE(max_y >= Fixed32::from_ratio(485, 100));
        EXPECT_TRUE(air_frames_to_apex >= ge.min_apex_frames);
    }

    // 2. Obsidian Citadel (Spire): 4 platforms (outer edge stepping platforms[4..5] removed in v0.7.0),
    //    lowest hopper Blitz climbs from lower outer stone terrace -> upper battlement cleanly with full hop + double jump.
    const StageDef& spire = rules.stage(StageId::Spire);
    EXPECT_EQ(spire.platform_count, static_cast<uint8_t>(4u));

    // 2a. Blitz climbs lower outer stone terrace -> upper battlement deck via full hop + double jump
    {
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Blitz, CharacterId::Base, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(6802u, 1u, roster, 3u, StageId::Spire, rules, false);
        const Fixed32 start_x = Fixed32::from_ratio(162, 10);
        st.fighters[0].pos = Vec2{start_x, sample_solid_top_y(spire.solids[4], start_x)};
        st.fighters[0].grounded = 1u;
        st.fighters[0].facing = 1;

        bool landed_on_upper = false;
        for (int f = 0; f < 90; ++f) {
            FrameInputs fi{};
            fi.players[0].stick_x = (f >= 20) ? static_cast<int8_t>(-127) : static_cast<int8_t>(64);
            if (f < 8 || (f >= 22 && f < 26)) {
                fi.players[0].buttons = InputButton::Jump;
            }
            step_frame(st, fi, rules);
            if (st.fighters[0].grounded != 0u && st.fighters[0].pos.y >= Fixed32::zero()) {
                landed_on_upper = true;
                break;
            }
        }
        EXPECT_TRUE(landed_on_upper);
    }

    // 2c. Tallest fighter Titan (ecb_height = 2.08u) stands & runs across cavern center cleanly below y = -1.8 ceiling
    {
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Titan, CharacterId::Base, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(6803u, 1u, roster, 3u, StageId::Spire, rules, false);
        st.fighters[0].pos = Vec2{Fixed32::from_int(-3), sample_solid_top_y(spire.solids[3], Fixed32::from_int(-3))};
        st.fighters[0].grounded = 1u;
        st.fighters[0].facing = 1;

        const Fixed32 ceil_y = spire.solids[1].bottom_y;  // -1.8
        const Fixed32 titan_h = rules.character(CharacterId::Titan).ecb_height;
        EXPECT_TRUE(ceil_y - (st.fighters[0].pos.y + titan_h) >= Fixed32::from_ratio(200, 100));

        for (int f = 0; f < 25; ++f) {
            FrameInputs fi{};
            fi.players[0].stick_x = 127;
            step_frame(st, fi, rules);
        }
        EXPECT_EQ(st.fighters[0].grounded, static_cast<uint8_t>(1u));
        EXPECT_TRUE(st.fighters[0].pos.x > Fixed32::zero());
        EXPECT_TRUE(st.fighters[0].pos.y < ceil_y - titan_h);

        // Tallest fighter Titan (2.08u) must also jump cleanly from cavern floor onto cavern platform platforms[3]
        st.fighters[0].pos = Vec2{Fixed32::zero(), sample_solid_top_y(spire.solids[4], Fixed32::zero())};
        st.fighters[0].vel = Vec2::zero();
        st.fighters[0].grounded = 1u;
        st.fighters[0].action_state = ActionState::Idle;
        bool titan_landed_cav_plat = false;
        for (int f = 0; f < 45; ++f) {
            FrameInputs fi{};
            if (f < 8) {
                fi.players[0].buttons = InputButton::Jump;
            }
            step_frame(st, fi, rules);
            if (st.fighters[0].grounded != 0u &&
                abs(st.fighters[0].pos.y - spire.platforms[3].y) < Fixed32::from_ratio(15, 100)) {
                titan_landed_cav_plat = true;
                break;
            }
        }
        EXPECT_TRUE(titan_landed_cav_plat);
        EXPECT_TRUE(ceil_y - (spire.platforms[3].y + titan_h) >= Fixed32::from_ratio(50, 100));
    }
}

EDGECASE_TEST(test_pass68_classic_ledge_hog_and_hand_alignment) {
    const SimRules rules = default_rules();
    const StageDef& arena = rules.stage(StageId::Arena);

    // 1. Classic ledge-hogging: rival P1 cannot grab ledge 0 while P0 is in LedgeRoll, LedgeClimb, or LedgeAttack,
    //    and once P0 finishes (or is interrupted by hitstun / Zephyr inhale), ledge 0 frees immediately for P1!
    for (int mode = 0; mode < 3; ++mode) {
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Base, CharacterId::Striker, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(6810u + static_cast<uint32_t>(mode), 2u, roster, 3u, StageId::Arena, rules, false);
        st.fighters[0].pos = arena.ledges[0].grab_pos;
        st.fighters[0].facing = arena.ledges[0].facing;
        st.fighters[0].grounded = 0u;
        st.fighters[0].action_state = ActionState::LedgeHang;
        st.fighters[0].state_frame = 6u;
        st.fighters[0].grabbed_ledge = 0;
        st.stage.ledge_occupant[0] = 0;

        // Keep P1 out of the way initially, then drop P1 directly onto ledge 0 mid-getup
        st.fighters[1].pos = Vec2{Fixed32::from_int(8), Fixed32::zero()};
        FrameInputs trig{};
        if (mode == 0) {
            trig.players[0].buttons = InputButton::Shield;  // LedgeRoll
        } else if (mode == 1) {
            trig.players[0].stick_x = 127;                  // LedgeClimb
        } else {
            trig.players[0].buttons = InputButton::Attack;  // LedgeAttack
        }
        step_frame(st, trig, rules);
        EXPECT_EQ(st.stage.ledge_occupant[0], static_cast<int8_t>(0));
        EXPECT_EQ(st.fighters[0].grabbed_ledge, static_cast<int8_t>(0));

        // Now drop P1 straight onto ledge 0 while P0 is mid-getup -> MUST BE BLOCKED!
        st.fighters[1].pos = Vec2{arena.ledges[0].grab_pos.x - Fixed32::from_ratio(40, 100),
                                  arena.ledges[0].grab_pos.y - Fixed32::from_int(1)};
        st.fighters[1].vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(-10, 100)};
        st.fighters[1].facing = 1;
        st.fighters[1].grounded = 0u;
        st.fighters[1].action_state = ActionState::Fall;
        step_frame(st, FrameInputs{}, rules);
        EXPECT_TRUE(st.fighters[1].action_state != ActionState::LedgeHang);
        EXPECT_EQ(st.fighters[1].grabbed_ledge, static_cast<int8_t>(-1));
        EXPECT_EQ(st.stage.ledge_occupant[0], static_cast<int8_t>(0));

        // Finish P0's getup -> ledge 0 frees immediately
        for (int f = 0; f < 40 && st.stage.ledge_occupant[0] != -1; ++f) {
            step_frame(st, FrameInputs{}, rules);
        }
        EXPECT_EQ(st.stage.ledge_occupant[0], static_cast<int8_t>(-1));
        EXPECT_EQ(st.fighters[0].grabbed_ledge, static_cast<int8_t>(-1));

        // Now P1 dropping onto ledge 0 grabs it immediately!
        st.fighters[1].pos = Vec2{arena.ledges[0].grab_pos.x - Fixed32::from_ratio(40, 100),
                                  arena.ledges[0].grab_pos.y - Fixed32::from_int(1)};
        st.fighters[1].vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(-10, 100)};
        st.fighters[1].facing = 1;
        st.fighters[1].grounded = 0u;
        st.fighters[1].ledge_cooldown = 0u;
        st.fighters[1].action_state = ActionState::Fall;
        step_frame(st, FrameInputs{}, rules);
        EXPECT_EQ(st.fighters[1].action_state, ActionState::LedgeHang);
        EXPECT_EQ(st.stage.ledge_occupant[0], static_cast<int8_t>(1));
    }

    // 2. Interrupting a fighter mid-LedgeRoll via strike OR Zephyr inhale frees ledge_occupant immediately (no leak!)
    {
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Base, CharacterId::Zephyr, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(6814u, 2u, roster, 3u, StageId::Arena, rules, false);
        st.fighters[0].pos = arena.ledges[0].stand_pos;
        st.fighters[0].facing = 1;
        st.fighters[0].grounded = 1u;
        st.fighters[0].action_state = ActionState::LedgeRoll;
        st.fighters[0].state_frame = 18u;
        st.fighters[0].invuln_frames = 0u;
        st.fighters[0].grabbed_ledge = 0;
        st.stage.ledge_occupant[0] = 0;

        // Zephyr inhales vulnerable rolling P0 directly in front
        st.fighters[1].pos = Vec2{st.fighters[0].pos.x + Fixed32::from_ratio(95, 100), Fixed32::zero()};
        st.fighters[1].facing = -1;
        st.fighters[1].grounded = 1u;
        FrameInputs inh{};
        inh.players[1].buttons = InputButton::Special;
        for (int f = 0; f < 16 && st.fighters[0].action_state != ActionState::Swallowed; ++f) {
            step_frame(st, inh, rules);
        }
        EXPECT_EQ(st.fighters[0].action_state, ActionState::Swallowed);
        EXPECT_EQ(st.stage.ledge_occupant[0], static_cast<int8_t>(-1));
        EXPECT_EQ(st.fighters[0].grabbed_ledge, static_cast<int8_t>(-1));
    }

    // 3. Universal bone-anchored LedgeHang alignment across all 6 fighters on BOTH left (+1) and right (-1) ledges
    static constexpr std::array<CharacterId, 6> kAllChars = {
        CharacterId::Base, CharacterId::Striker, CharacterId::Blitz,
        CharacterId::Zephyr, CharacterId::Titan, CharacterId::Quake,
    };
    for (CharacterId cid : kAllChars) {
        for (std::size_t li : {static_cast<std::size_t>(0u), static_cast<std::size_t>(1u)}) {
            const LedgeDef& ld = arena.ledges[li];
            FighterState f{};
            f.active = 1u;
            f.character_id = cid;
            f.pos = ld.grab_pos;
            f.facing = ld.facing;
            f.grounded = 0u;
            f.action_state = ActionState::LedgeHang;
            f.state_frame = 0u;

            const SkeletonWorldPose pose = sample_fighter_pose(f, rules, 0u);
            const Vec3 hand_l = pose.bones[static_cast<std::size_t>(BoneId::HandL)].pos;
            const Vec3 hand_r = pose.bones[static_cast<std::size_t>(BoneId::HandR)].pos;
            const Vec3 chest = pose.bones[static_cast<std::size_t>(BoneId::Chest)].pos;
            const Fixed32 hand_mid_x = (hand_l.x + hand_r.x) / Fixed32::from_int(2);
            const Fixed32 hand_mid_y = (hand_l.y + hand_r.y) / Fixed32::from_int(2);

            // Hands must grip right at the outer ledge lip (never floating 0.5u-1.0u above!)
            EXPECT_TRUE(abs(hand_mid_y - ld.grab_pos.y) <= Fixed32::from_ratio(12, 100));
            EXPECT_TRUE(abs(hand_mid_x - ld.grab_pos.x) <= Fixed32::from_ratio(36, 100));
            // Chest must hang cleanly BELOW the ledge (never grabbing from chest!)
            EXPECT_TRUE(chest.y < ld.grab_pos.y - Fixed32::from_ratio(30, 100));
            // Chest must hang cleanly offstage outside the solid stage wall
            EXPECT_TRUE((chest.x - ld.grab_pos.x) * Fixed32::from_int(ld.facing) < Fixed32::from_ratio(-28, 100));

            // LedgeClimb continuity: frame 0 matches LedgeHang closely, frame 16 blends offset cleanly to 0
            FighterState fc = f;
            fc.action_state = ActionState::LedgeClimb;
            fc.state_frame = 0u;
            const SkeletonWorldPose p_climb0 = sample_fighter_pose(fc, rules, 0u);
            const Fixed32 c0_hand_y =
                (p_climb0.bones[static_cast<std::size_t>(BoneId::HandL)].pos.y +
                 p_climb0.bones[static_cast<std::size_t>(BoneId::HandR)].pos.y) /
                Fixed32::from_int(2);
            EXPECT_TRUE(abs(c0_hand_y - hand_mid_y) <= Fixed32::from_ratio(22, 100));

            fc.state_frame = 16u;
            fc.pos = ld.stand_pos;
            const SkeletonWorldPose p_climb16 = sample_fighter_pose(fc, rules, 0u);
            const Fixed32 foot_y = p_climb16.bones[static_cast<std::size_t>(BoneId::FootL)].pos.y;
            EXPECT_TRUE(abs(foot_y - ld.stand_pos.y) <= Fixed32::from_ratio(12, 100));
        }
    }
}

EDGECASE_TEST(test_pass69_balanced_item_pickup_reach_and_crate_smash) {
    const SimRules& rules = default_rules();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Base, CharacterId::Blitz, CharacterId::Zephyr,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };
    const StageDef& fg = rules.stage(StageId::FinalGrid);

    // 1. Normal items pick up comfortably at 1.10u in front on BOTH neutral Attack and in-stride directional Attack
    {
        GameState st = init_game_state(6910u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        st.fighters[0].pos = Vec2::zero();
        st.fighters[0].facing = 1;
        st.fighters[1].pos = Vec2{Fixed32::from_int(8), Fixed32::zero()};
        const int8_t bs = spawn_item(st, ItemKind::PrismBlade, Vec2{Fixed32::from_ratio(110, 100), Fixed32::zero()}, fg);
        st.items[static_cast<std::size_t>(bs)].phase = ItemPhase::Grounded;
        FrameInputs atk{};
        atk.players[0].buttons = InputButton::Attack;
        step_frame(st, atk, rules);
        EXPECT_EQ(st.fighters[0].held_item, bs);

        GameState st2 = init_game_state(6911u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        st2.fighters[0].pos = Vec2::zero();
        st2.fighters[0].facing = 1;
        st2.fighters[0].action_state = ActionState::Run;
        st2.fighters[1].pos = Vec2{Fixed32::from_int(8), Fixed32::zero()};
        const int8_t gs = spawn_item(st2, ItemKind::ArcBlaster, Vec2{Fixed32::from_ratio(110, 100), Fixed32::zero()}, fg);
        st2.items[static_cast<std::size_t>(gs)].phase = ItemPhase::Grounded;
        FrameInputs run_atk{};
        run_atk.players[0].stick_x = 127;
        run_atk.players[0].buttons = InputButton::Attack;
        step_frame(st2, run_atk, rules);
        EXPECT_EQ(st2.fighters[0].held_item, gs);
    }

    // 2. Not overly magnetic: item at 1.70u ahead does NOT pick up on Attack
    {
        GameState st = init_game_state(6912u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        st.fighters[0].pos = Vec2::zero();
        st.fighters[0].facing = 1;
        st.fighters[1].pos = Vec2{Fixed32::from_int(8), Fixed32::zero()};
        const int8_t bs = spawn_item(st, ItemKind::PrismBlade, Vec2{Fixed32::from_ratio(170, 100), Fixed32::zero()}, fg);
        st.items[static_cast<std::size_t>(bs)].phase = ItemPhase::Grounded;
        FrameInputs atk{};
        atk.players[0].buttons = InputButton::Attack;
        step_frame(st, atk, rules);
        EXPECT_EQ(st.fighters[0].held_item, static_cast<int8_t>(-1));
        EXPECT_EQ(st.fighters[0].action_state, ActionState::Attack);
    }

    // 3. Forward-facing hand bias: 1.15u ahead picks up on Attack, 1.15u behind back does NOT
    {
        GameState fwd = init_game_state(6913u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        fwd.fighters[0].pos = Vec2::zero();
        fwd.fighters[0].facing = 1;
        fwd.fighters[1].pos = Vec2{Fixed32::from_int(8), Fixed32::zero()};
        const int8_t fs = spawn_item(fwd, ItemKind::PrismBlade, Vec2{Fixed32::from_ratio(115, 100), Fixed32::zero()}, fg);
        fwd.items[static_cast<std::size_t>(fs)].phase = ItemPhase::Grounded;
        FrameInputs atk{};
        atk.players[0].buttons = InputButton::Attack;
        step_frame(fwd, atk, rules);
        EXPECT_EQ(fwd.fighters[0].held_item, fs);

        GameState bwd = init_game_state(6914u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        bwd.fighters[0].pos = Vec2::zero();
        bwd.fighters[0].facing = 1;
        bwd.fighters[1].pos = Vec2{Fixed32::from_int(8), Fixed32::zero()};
        const int8_t bs = spawn_item(bwd, ItemKind::PrismBlade, Vec2{Fixed32::from_ratio(-115, 100), Fixed32::zero()}, fg);
        bwd.items[static_cast<std::size_t>(bs)].phase = ItemPhase::Grounded;
        step_frame(bwd, atk, rules);
        EXPECT_EQ(bwd.fighters[0].held_item, static_cast<int8_t>(-1));
    }

    // 4. Airborne Attack preserves aerial attacks; Airborne Grab picks up at 1.30u ahead
    {
        GameState air_a = init_game_state(6915u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        air_a.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_int(2)};
        air_a.fighters[0].grounded = 0u;
        air_a.fighters[0].action_state = ActionState::Fall;
        air_a.fighters[0].facing = 1;
        air_a.fighters[1].pos = Vec2{Fixed32::from_int(8), Fixed32::zero()};
        const int8_t s1 = spawn_item(air_a, ItemKind::PrismBlade, Vec2{Fixed32::from_ratio(60, 100), Fixed32::from_int(2)}, fg);
        air_a.items[static_cast<std::size_t>(s1)].phase = ItemPhase::Falling;
        FrameInputs atk{};
        atk.players[0].buttons = InputButton::Attack;
        step_frame(air_a, atk, rules);
        EXPECT_EQ(air_a.fighters[0].held_item, static_cast<int8_t>(-1));
        EXPECT_EQ(air_a.fighters[0].action_state, ActionState::Attack);

        GameState air_g = init_game_state(6916u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        air_g.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_int(2)};
        air_g.fighters[0].grounded = 0u;
        air_g.fighters[0].action_state = ActionState::Fall;
        air_g.fighters[0].facing = 1;
        air_g.fighters[1].pos = Vec2{Fixed32::from_int(8), Fixed32::zero()};
        const int8_t s2 = spawn_item(air_g, ItemKind::PrismBlade, Vec2{Fixed32::from_ratio(130, 100), Fixed32::from_int(2)}, fg);
        air_g.items[static_cast<std::size_t>(s2)].phase = ItemPhase::Falling;
        FrameInputs grb{};
        grb.players[0].buttons = InputButton::Grab;
        step_frame(air_g, grb, rules);
        EXPECT_EQ(air_g.fighters[0].held_item, s2);
    }

    // 5. DataCrate hoist vs. directional smash separation
    {
        // Neutral Attack at 0.75u hoists crate
        GameState hc = init_game_state(6917u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        hc.fighters[0].pos = Vec2::zero();
        hc.fighters[0].facing = 1;
        hc.fighters[1].pos = Vec2{Fixed32::from_int(8), Fixed32::zero()};
        const int8_t s1 = spawn_item(hc, ItemKind::DataCrate, Vec2{Fixed32::from_ratio(75, 100), Fixed32::zero()}, fg);
        hc.items[static_cast<std::size_t>(s1)].phase = ItemPhase::Grounded;
        FrameInputs atk{};
        atk.players[0].buttons = InputButton::Attack;
        step_frame(hc, atk, rules);
        EXPECT_EQ(hc.fighters[0].held_item, s1);

        // Directional ForwardStrong at 0.75u smashes crate (does NOT hoist!)
        GameState sc = init_game_state(6918u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        sc.fighters[0].pos = Vec2::zero();
        sc.fighters[0].facing = 1;
        sc.fighters[1].pos = Vec2{Fixed32::from_int(8), Fixed32::zero()};
        const int8_t s2 = spawn_item(sc, ItemKind::DataCrate, Vec2{Fixed32::from_ratio(75, 100), Fixed32::zero()}, fg);
        sc.items[static_cast<std::size_t>(s2)].phase = ItemPhase::Grounded;
        sc.items[static_cast<std::size_t>(s2)].flags = 0u;
        FrameInputs fstr{};
        fstr.players[0].stick_x = 127;
        fstr.players[0].buttons = InputButton::Attack;
        step_frame(sc, fstr, rules);
        EXPECT_EQ(sc.fighters[0].held_item, static_cast<int8_t>(-1));
        bool crate_shattered = false;
        for (int f = 0; f < 22; ++f) {
            step_frame(sc, FrameInputs{}, rules);
            if (sc.items[static_cast<std::size_t>(s2)].phase == ItemPhase::Exploding ||
                sc.items[static_cast<std::size_t>(s2)].phase == ItemPhase::Inactive) {
                crate_shattered = true;
            }
        }
        EXPECT_TRUE(crate_shattered);

        // Grab at 1.30u ahead hoists DataCrate cleanly
        GameState gc = init_game_state(6919u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        gc.fighters[0].pos = Vec2::zero();
        gc.fighters[0].facing = 1;
        gc.fighters[1].pos = Vec2{Fixed32::from_int(8), Fixed32::zero()};
        const int8_t s3 = spawn_item(gc, ItemKind::DataCrate, Vec2{Fixed32::from_ratio(130, 100), Fixed32::zero()}, fg);
        gc.items[static_cast<std::size_t>(s3)].phase = ItemPhase::Grounded;
        FrameInputs grb{};
        grb.players[0].buttons = InputButton::Grab;
        step_frame(gc, grb, rules);
        EXPECT_EQ(gc.fighters[0].held_item, s3);
    }

    // 6. VoidBomb: picks up cleanly at 0.90u ahead on Attack, detonates at 1.45u ahead on ForwardStrong
    {
        GameState vp = init_game_state(6920u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        vp.fighters[0].pos = Vec2::zero();
        vp.fighters[0].facing = 1;
        vp.fighters[1].pos = Vec2{Fixed32::from_int(8), Fixed32::zero()};
        const int8_t vs = spawn_item(vp, ItemKind::VoidBomb, Vec2{Fixed32::from_ratio(90, 100), Fixed32::zero()}, fg);
        vp.items[static_cast<std::size_t>(vs)].phase = ItemPhase::Grounded;
        FrameInputs atk{};
        atk.players[0].buttons = InputButton::Attack;
        step_frame(vp, atk, rules);
        EXPECT_EQ(vp.fighters[0].held_item, vs);
    }
}

EDGECASE_TEST(test_pass70_countdown_respawn_ko_stats_and_fluidity) {
    const SimRules& rules = default_rules();
    const StageDef& fg = rules.stage(StageId::FinalGrid);
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };

    // 1. 3-2-1-FIGHT! countdown freezes fighters, stage_timer, and item_spawn_timer
    {
        GameState st = init_game_state(
            7001u, 2u, roster, 3u, StageId::FinalGrid, rules, true, ItemsMode::Med, true, 180u);
        const Vec2 sp0 = st.fighters[0].pos;
        const Vec2 sp1 = st.fighters[1].pos;
        const uint16_t init_item_timer = st.stage.item_spawn_timer;

        FrameInputs mash{};
        mash.players[0].stick_x = 127;
        mash.players[0].buttons = InputButton::Attack | InputButton::Jump;
        for (int f = 0; f < 179; ++f) {
            step_frame(st, mash, rules);
        }
        EXPECT_EQ(st.frame, 179u);
        EXPECT_EQ(st.stage.countdown_frames, static_cast<uint8_t>(1u));
        EXPECT_EQ(st.stage.stage_timer, 0u);
        EXPECT_EQ(st.stage.item_spawn_timer, init_item_timer);
        EXPECT_EQ(st.fighters[0].pos, sp0);
        EXPECT_EQ(st.fighters[1].pos, sp1);
        EXPECT_EQ(st.fighters[0].action_state, ActionState::Idle);
        EXPECT_EQ(st.fighters[1].action_state, ActionState::Idle);

        // 180th tick drops countdown_frames to 0u, still frozen
        step_frame(st, mash, rules);
        EXPECT_EQ(st.frame, 180u);
        EXPECT_EQ(st.stage.countdown_frames, static_cast<uint8_t>(0u));
        EXPECT_EQ(st.stage.stage_timer, 0u);
        EXPECT_EQ(st.fighters[0].action_state, ActionState::Idle);

        // 181st tick runs full normal simulation seamlessly
        step_frame(st, mash, rules);
        EXPECT_EQ(st.frame, 181u);
        EXPECT_EQ(st.stage.stage_timer, 1u);
        EXPECT_EQ(st.fighters[0].action_state, ActionState::Attack);
    }

    // 2. Damage stats, last_hit attribution, grounded unhit 180f clear, KoDelay(48f), Respawn(24f/150f/120f)
    {
        GameState st = init_game_state(7002u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        st.fighters[0].pos = Vec2{Fixed32::from_ratio(-100, 100), Fixed32::zero()};
        st.fighters[0].facing = 1;
        st.fighters[1].pos = Vec2{Fixed32::from_ratio(40, 100), Fixed32::zero()};
        st.fighters[1].facing = -1;
        st.fighters[1].overdrive_meter = 550u;
        st.fighters[1].weapon_holstered = 1u;
        st.fighters[1].strong_charge = 12u;

        // P0 hits P1 with ForwardTilt (6f startup)
        FrameInputs ftilt{};
        ftilt.players[0].stick_x = 64;
        ftilt.players[0].buttons = InputButton::Attack;
        step_frame(st, ftilt, rules);
        bool hit_landed = false;
        for (int f = 0; f < 16; ++f) {
            step_frame(st, FrameInputs{}, rules);
            if (st.fighters[1].damage > Fixed32::zero()) {
                hit_landed = true;
                break;
            }
        }
        EXPECT_TRUE(hit_landed);
        EXPECT_TRUE(st.fighters[0].damage_dealt_x10 > 0u);
        EXPECT_EQ(st.fighters[1].damage_taken_x10, st.fighters[0].damage_dealt_x10);
        EXPECT_EQ(st.fighters[1].peak_damage_x10, st.fighters[1].damage_taken_x10);
        EXPECT_EQ(st.fighters[1].last_hit_by, static_cast<int8_t>(0));
        EXPECT_EQ(st.fighters[1].last_hit_timer, 360u);
        EXPECT_EQ(st.fighters[1].last_hit_move_id, static_cast<uint16_t>(MoveId::ForwardTilt));

        // Let P1 settle grounded unhit for 180f -> attribution clears
        st.fighters[1].pos = Vec2{Fixed32::from_int(6), Fixed32::zero()};
        st.fighters[1].vel = Vec2::zero();
        st.fighters[1].knockback_vel = Vec2::zero();
        st.fighters[1].grounded = 1u;
        st.fighters[1].hitlag_frames = 0u;
        st.fighters[1].hitstun_frames = 0u;
        st.fighters[1].action_state = ActionState::Idle;
        st.fighters[1].last_hit_timer = 360u;
        st.fighters[1].last_hit_by = 0;
        for (int f = 0; f < 180; ++f) {
            step_frame(st, FrameInputs{}, rules);
        }
        EXPECT_EQ(st.fighters[1].last_hit_timer, 0u);
        EXPECT_EQ(st.fighters[1].last_hit_by, static_cast<int8_t>(-1));

        // Re-attribute P1 to P0 and send P1 past right blast zone
        st.fighters[1].last_hit_by = 0;
        st.fighters[1].last_hit_timer = 200u;
        st.fighters[1].last_hit_move_id = static_cast<uint16_t>(MoveId::ForwardStrong);
        st.fighters[1].damage = Fixed32::from_int(115);
        st.fighters[1].pos = Vec2{fg.blast_x_max + Fixed32::from_int(2), Fixed32::zero()};
        st.fighters[1].grounded = 0u;
        st.fighters[1].action_state = ActionState::Hitstun;
        st.fighters[1].hitstun_frames = 40u;
        st.fighters[1].strong_charge = 20u;
        step_frame(st, FrameInputs{}, rules);

        EXPECT_EQ(st.fighters[1].stocks, static_cast<uint8_t>(2u));
        EXPECT_EQ(st.fighters[1].action_state, ActionState::KoDelay);
        EXPECT_EQ(st.fighters[1].ko_respawn_delay, 48u);
        EXPECT_EQ(st.fighters[1].falls, static_cast<uint8_t>(1u));
        EXPECT_EQ(st.fighters[0].kos, static_cast<uint8_t>(1u));
        EXPECT_EQ(st.fighters[1].self_destructs, static_cast<uint8_t>(0u));
        EXPECT_EQ(st.ko_log_count, static_cast<uint8_t>(1u));
        EXPECT_EQ(st.ko_log[0].killer_slot, static_cast<int8_t>(0));
        EXPECT_EQ(st.ko_log[0].victim_slot, static_cast<uint8_t>(1u));
        EXPECT_EQ(st.ko_log[0].blast_zone, static_cast<uint8_t>(2u));
        EXPECT_EQ(st.ko_log[0].flags, static_cast<uint8_t>(0u));
        EXPECT_EQ(st.ko_log[0].victim_damage_x10, 1150u);
        EXPECT_EQ(st.ko_log[0].move_id, static_cast<uint16_t>(MoveId::ForwardStrong));
        // Persists overdrive_meter & weapon_holstered across stocks; clears last_hit & strong_charge
        EXPECT_EQ(st.fighters[1].overdrive_meter, 550u);
        EXPECT_EQ(st.fighters[1].weapon_holstered, static_cast<uint8_t>(1u));
        EXPECT_EQ(st.fighters[1].strong_charge, static_cast<uint8_t>(0u));
        EXPECT_EQ(st.fighters[1].last_hit_by, static_cast<int8_t>(-1));
        EXPECT_EQ(st.fighters[1].last_hit_timer, 0u);
        EXPECT_EQ(st.fighters[1].damage.raw, 0);

        // No double-KO during KoDelay even if moved outside blast zone; transitions to Respawn on tick 48
        st.fighters[1].pos = Vec2{fg.blast_x_max + Fixed32::from_int(5), Fixed32::zero()};
        for (int f = 0; f < 47; ++f) {
            step_frame(st, FrameInputs{}, rules);
            EXPECT_EQ(st.fighters[1].action_state, ActionState::KoDelay);
            EXPECT_EQ(st.fighters[1].stocks, static_cast<uint8_t>(2u));
        }
        step_frame(st, FrameInputs{}, rules);
        EXPECT_EQ(st.fighters[1].action_state, ActionState::Respawn);
        EXPECT_EQ(st.fighters[1].pos, fg.respawn_pos);
        EXPECT_EQ(st.fighters[1].invuln_frames, 120u);

        // Respawn min wait 24f: stick held at frames 1..23 stays in Respawn, frame 24 exits keeping full 120f invuln
        FrameInputs left{};
        left.players[1].stick_x = -127;
        for (int f = 0; f < 23; ++f) {
            step_frame(st, left, rules);
            EXPECT_EQ(st.fighters[1].action_state, ActionState::Respawn);
        }
        step_frame(st, left, rules);
        EXPECT_EQ(st.fighters[1].action_state, ActionState::Fall);
        EXPECT_EQ(st.fighters[1].invuln_frames, static_cast<uint16_t>(120u));
        step_frame(st, FrameInputs{}, rules);
        EXPECT_EQ(st.fighters[1].invuln_frames, static_cast<uint16_t>(119u));

        // Respawn max wait 150f with neutral inputs still exits into Fall retaining full 120f invuln
        GameState mr = init_game_state(7003u, 1u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        mr.fighters[0].action_state = ActionState::Respawn;
        mr.fighters[0].pos = fg.respawn_pos;
        mr.fighters[0].grounded = 0u;
        mr.fighters[0].invuln_frames = 120u;
        for (int f = 0; f < 149; ++f) {
            step_frame(mr, FrameInputs{}, rules);
            EXPECT_EQ(mr.fighters[0].action_state, ActionState::Respawn);
        }
        step_frame(mr, FrameInputs{}, rules);
        EXPECT_EQ(mr.fighters[0].action_state, ActionState::Fall);
        EXPECT_EQ(mr.fighters[0].invuln_frames, static_cast<uint16_t>(120u));
        step_frame(mr, FrameInputs{}, rules);
        EXPECT_EQ(mr.fighters[0].invuln_frames, static_cast<uint16_t>(119u));

        // Unattributed SD off bottom blast zone & final-stock KO logs event
        GameState sd = init_game_state(7004u, 2u, roster, 1u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        sd.fighters[1].pos = Vec2{Fixed32::zero(), fg.blast_y_min - Fixed32::from_int(2)};
        sd.fighters[1].grounded = 0u;
        sd.fighters[1].action_state = ActionState::Fall;
        step_frame(sd, FrameInputs{}, rules);
        EXPECT_EQ(sd.fighters[1].active, static_cast<uint8_t>(0u));
        EXPECT_EQ(sd.fighters[1].action_state, ActionState::Inactive);
        EXPECT_EQ(sd.fighters[1].falls, static_cast<uint8_t>(1u));
        EXPECT_EQ(sd.fighters[1].self_destructs, static_cast<uint8_t>(1u));
        EXPECT_EQ(sd.fighters[0].kos, static_cast<uint8_t>(0u));
        EXPECT_EQ(sd.ko_log_count, static_cast<uint8_t>(1u));
        EXPECT_EQ(sd.ko_log[0].killer_slot, static_cast<int8_t>(-1));
        EXPECT_EQ(sd.ko_log[0].blast_zone, static_cast<uint8_t>(0u));
        EXPECT_EQ(sd.ko_log[0].flags, static_cast<uint8_t>(0x01u));
    }

    // 3. ~30% grounded light-attack & grab movement fluidity + critical edge clamp
    {
        const CharacterDef& vdef = rules.character(CharacterId::Base);
        // Grab entry preserves up to 35% run_speed instead of slamming to zero
        GameState gr = init_game_state(7005u, 1u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        gr.fighters[0].pos = Vec2::zero();
        gr.fighters[0].vel.x = vdef.run_speed;
        gr.fighters[0].action_state = ActionState::Run;
        FrameInputs grab_in{};
        grab_in.players[0].buttons = InputButton::Grab;
        grab_in.players[0].stick_x = 127;
        step_frame(gr, grab_in, rules);
        EXPECT_EQ(gr.fighters[0].action_state, ActionState::Grab);
        const Fixed32 max_entry = (vdef.run_speed * Fixed32::from_int(35)) / Fixed32::from_int(100);
        EXPECT_TRUE(gr.fighters[0].vel.x > Fixed32::zero());
        EXPECT_TRUE(gr.fighters[0].vel.x <= max_entry);

        // Standing Jab with stick held Right advances forward smoothly
        GameState jb = init_game_state(7006u, 1u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        jb.fighters[0].pos = Vec2::zero();
        FrameInputs jab_in{};
        jab_in.players[0].buttons = InputButton::Attack;
        step_frame(jb, jab_in, rules);
        EXPECT_EQ(jb.fighters[0].active_move_id, static_cast<uint16_t>(MoveId::Jab));
        FrameInputs steer_r{};
        steer_r.players[0].stick_x = 127;
        for (int f = 0; f < 6; ++f) {
            step_frame(jb, steer_r, rules);
        }
        EXPECT_TRUE(jb.fighters[0].pos.x > Fixed32::from_ratio(5, 100));

        // Edge clamp: Jabbing right at floor_x_max never slides off ledge
        GameState ed = init_game_state(7007u, 1u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        ed.fighters[0].pos = Vec2{fg.floor_x_max - Fixed32::from_ratio(5, 100), Fixed32::zero()};
        step_frame(ed, jab_in, rules);
        for (int f = 0; f < 10; ++f) {
            step_frame(ed, steer_r, rules);
        }
        EXPECT_EQ(ed.fighters[0].grounded, static_cast<uint8_t>(1u));
        EXPECT_TRUE(ed.fighters[0].pos.x <= fg.floor_x_max);
        EXPECT_EQ(ed.fighters[0].vel.x.raw, 0);

        // Heavy move (ForwardStrong) keeps firm ground friction (no 30% walk-steer)
        GameState hv = init_game_state(7008u, 1u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        hv.fighters[0].pos = Vec2::zero();
        FrameInputs fs_tap{};
        fs_tap.players[0].stick_x = 127;
        fs_tap.players[0].buttons = InputButton::Attack;
        step_frame(hv, fs_tap, rules);
        EXPECT_EQ(hv.fighters[0].active_move_id, static_cast<uint16_t>(MoveId::ForwardStrong));
        for (int f = 0; f < 6; ++f) {
            step_frame(hv, steer_r, rules);
        }
        EXPECT_EQ(hv.fighters[0].vel.x.raw, 0);
        EXPECT_EQ(hv.fighters[0].pos.x.raw, 0);
    }
}

EDGECASE_TEST(test_pass70_chargeable_strongs_and_holsterable_blasters) {
    const SimRules& rules = default_rules();
    const std::array<CharacterId, kMaxPlayers> v_roster = {
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };
    const std::array<CharacterId, kMaxPlayers> b_roster = {
        CharacterId::Blitz, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };

    // 1. Chargeable Heavy Strongs (tap vs 60f full charge, +40% dmg/kb, +6f extra hitlag)
    auto measure_fstrong_hit = [&](int hold_ticks, Fixed32& out_dmg, uint16_t& out_hl) {
        GameState s = init_game_state(7010u, 2u, v_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        s.fighters[0].pos = Vec2{Fixed32::from_ratio(-100, 100), Fixed32::zero()};
        s.fighters[0].facing = 1;
        s.fighters[1].pos = Vec2{Fixed32::from_ratio(40, 100), Fixed32::zero()};
        s.fighters[1].facing = -1;
        FrameInputs tap{};
        tap.players[0].stick_x = 127;
        tap.players[0].buttons = InputButton::Attack;
        step_frame(s, tap, rules);
        EXPECT_EQ(s.fighters[0].active_move_id, static_cast<uint16_t>(MoveId::ForwardStrong));

        FrameInputs hold{};
        hold.players[0].buttons = InputButton::Attack;
        for (int f = 0; f < hold_ticks; ++f) {
            step_frame(s, hold, rules);
            if (f == 1 && hold_ticks >= 2) {
                EXPECT_EQ(s.fighters[0].action_state, ActionState::StrongCharge);
            }
        }
        out_dmg = Fixed32::zero();
        out_hl = 0u;
        for (int f = 0; f < 25; ++f) {
            step_frame(s, FrameInputs{}, rules);
            if (s.fighters[1].damage > Fixed32::zero()) {
                out_dmg = s.fighters[1].damage;
                out_hl = s.fighters[1].hitlag_frames;
                break;
            }
        }
    };

    Fixed32 base_dmg{}, full_dmg{};
    uint16_t base_hl = 0u, full_hl = 0u;
    measure_fstrong_hit(0, base_dmg, base_hl);
    measure_fstrong_hit(65, full_dmg, full_hl);
    EXPECT_TRUE(base_dmg > Fixed32::zero());
    // 1.40x damage (16 -> 22.4) and noticeably higher hitlag (+6f extra plus scaled base hitlag)
    EXPECT_TRUE(full_dmg > (base_dmg * Fixed32::from_ratio(138, 100)));
    EXPECT_TRUE(full_dmg < (base_dmg * Fixed32::from_ratio(142, 100)));
    EXPECT_TRUE(full_hl >= static_cast<uint16_t>(base_hl + 6u));

    // UpStrong and DownStrong enter StrongCharge on hold
    for (int dir = 0; dir < 2; ++dir) {
        GameState us = init_game_state(7011u, 1u, v_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        FrameInputs in{};
        in.players[0].stick_y = (dir == 0) ? 127 : -127;
        in.players[0].buttons = InputButton::Attack;
        step_frame(us, in, rules);
        FrameInputs hold{};
        hold.players[0].buttons = InputButton::Attack;
        step_frame(us, hold, rules);
        step_frame(us, hold, rules);
        EXPECT_EQ(us.fighters[0].action_state, ActionState::StrongCharge);
        EXPECT_EQ(us.fighters[0].active_move_id,
                  static_cast<uint16_t>(dir == 0 ? MoveId::UpStrong : MoveId::DownStrong));
    }

    // 2. StrongCharge poses distinct & tremble; all 7 AnimStyles have distinct directional aerial poses
    {
        FighterState f_fs{};
        f_fs.action_state = ActionState::StrongCharge;
        f_fs.active_move_id = static_cast<uint16_t>(MoveId::ForwardStrong);
        f_fs.strong_charge = 10u;
        FighterState f_us = f_fs;
        f_us.active_move_id = static_cast<uint16_t>(MoveId::UpStrong);
        FighterState f_ds = f_fs;
        f_ds.active_move_id = static_cast<uint16_t>(MoveId::DownStrong);
        FighterState f_fs_t = f_fs;
        f_fs_t.strong_charge = 11u;
        auto world_poses_differ = [](const SkeletonWorldPose& a, const SkeletonWorldPose& b) {
            for (std::size_t bn = 0; bn < kBoneCount; ++bn) {
                if (a.bones[bn].pos != b.bones[bn].pos) {
                    return true;
                }
            }
            return false;
        };
        EXPECT_TRUE(world_poses_differ(sample_fighter_pose(f_fs, rules), sample_fighter_pose(f_us, rules)));
        EXPECT_TRUE(world_poses_differ(sample_fighter_pose(f_fs, rules), sample_fighter_pose(f_ds, rules)));
        EXPECT_TRUE(world_poses_differ(sample_fighter_pose(f_fs, rules), sample_fighter_pose(f_fs_t, rules)));

        const std::array<AnimStyle, 7> styles = {
            AnimStyle::Balanced, AnimStyle::Rushdown, AnimStyle::Spacie,
            AnimStyle::Floaty, AnimStyle::Heavy, AnimStyle::Siege, AnimStyle::Psychic,
        };
        const std::array<MoveId, 5> aerials = {
            MoveId::NeutralAir, MoveId::ForwardAir, MoveId::BackAir, MoveId::UpAir, MoveId::DownAir,
        };
        for (MoveId air : aerials) {
            for (std::size_t a = 0; a < styles.size(); ++a) {
                const SkeletonLocalPose pa = sample_local_pose(styles[a], ActionState::Attack, air, 9u);
                for (std::size_t b = a + 1u; b < styles.size(); ++b) {
                    const SkeletonLocalPose pb = sample_local_pose(styles[b], ActionState::Attack, air, 9u);
                    bool diff = false;
                    for (std::size_t bn = 0; bn < kBoneCount; ++bn) {
                        if (pa.bones[bn].rx != pb.bones[bn].rx ||
                            pa.bones[bn].ry != pb.bones[bn].ry ||
                            pa.bones[bn].rz != pb.bones[bn].rz) {
                            diff = true;
                            break;
                        }
                    }
                    EXPECT_TRUE(diff);
                }
            }
        }
    }

    // 3. Vanguard & Blitz holster toggle (Shield + Special non-Down), 10f lockout, persists across KO
    {
        GameState h = init_game_state(7012u, 2u, v_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        // Shield + Down + Special does NOT toggle
        FrameInputs sds{};
        sds.players[0].buttons = InputButton::Shield | InputButton::Special;
        sds.players[0].stick_y = -127;
        step_frame(h, sds, rules);
        EXPECT_EQ(h.fighters[0].weapon_holstered, static_cast<uint8_t>(0u));

        // Shield + Special (non-Down) toggles 0 -> 1 with burst pulse (release Special 1f first)
        step_frame(h, FrameInputs{}, rules);
        h.fighters[0].action_state = ActionState::Idle;
        h.fighters[0].shieldstun_frames = 0u;
        FrameInputs tog{};
        tog.players[0].buttons = InputButton::Shield | InputButton::Special;
        step_frame(h, tog, rules);
        EXPECT_EQ(h.fighters[0].weapon_holstered, static_cast<uint8_t>(1u));
        EXPECT_TRUE((h.fighters[0].special_flags & kSpecialFlagSpecialBurst) != 0u);
        // Immediate re-press during 10f lockout does NOT re-toggle
        step_frame(h, FrameInputs{}, rules);
        step_frame(h, tog, rules);
        EXPECT_EQ(h.fighters[0].weapon_holstered, static_cast<uint8_t>(1u));

        // Holstered Vanguard NeutralSpecial runs Aegis Palm Surge (no projectile, 26f, 11% dmg)
        for (int f = 0; f < 12; ++f) {
            step_frame(h, FrameInputs{}, rules);
        }
        h.fighters[0].pos = Vec2{Fixed32::from_ratio(-80, 100), Fixed32::zero()};
        h.fighters[0].facing = 1;
        h.fighters[1].pos = Vec2{Fixed32::from_ratio(50, 100), Fixed32::zero()};
        h.fighters[1].facing = -1;
        FrameInputs sp{};
        sp.players[0].buttons = InputButton::Special;
        step_frame(h, sp, rules);
        EXPECT_EQ(h.fighters[0].special_phase, static_cast<uint8_t>(2u));
        bool hit_palm = false;
        for (int f = 0; f < 28; ++f) {
            step_frame(h, FrameInputs{}, rules);
            EXPECT_EQ(h.projectiles[0].active, static_cast<uint8_t>(0u));
            if (!hit_palm && h.fighters[1].damage > Fixed32::zero()) {
                hit_palm = true;
                EXPECT_EQ(h.fighters[1].damage, Fixed32::from_int(11));
            }
        }
        EXPECT_TRUE(hit_palm);

        // Blitz holstered Pulse Knee Burst (short-hop vel.y = 0.22, no projectile, 9% dmg)
        GameState bh = init_game_state(7013u, 2u, b_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        bh.fighters[0].weapon_holstered = 1u;
        bh.fighters[0].pos = Vec2{Fixed32::from_ratio(-80, 100), Fixed32::zero()};
        bh.fighters[0].facing = 1;
        bh.fighters[1].pos = Vec2{Fixed32::from_ratio(40, 100), Fixed32::zero()};
        bh.fighters[1].facing = -1;
        step_frame(bh, sp, rules);
        EXPECT_EQ(bh.fighters[0].special_phase, static_cast<uint8_t>(2u));
        bool lifted = false;
        bool hit_knee = false;
        for (int f = 0; f < 26; ++f) {
            step_frame(bh, FrameInputs{}, rules);
            EXPECT_EQ(bh.projectiles[0].active, static_cast<uint8_t>(0u));
            if (bh.fighters[0].grounded == 0u) {
                lifted = true;
            }
            if (!hit_knee && bh.fighters[1].damage > Fixed32::zero()) {
                hit_knee = true;
                EXPECT_EQ(bh.fighters[1].damage, Fixed32::from_int(9));
            }
        }
        EXPECT_TRUE(lifted);
        EXPECT_TRUE(hit_knee);
    }

    // 4. Unholstered hold-to-charge blaster (kProjMoveIdChargedBlast), cancel discards, Zephyr copy works
    {
        GameState ch = init_game_state(7014u, 2u, v_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        ch.fighters[0].pos = Vec2{Fixed32::from_int(-3), Fixed32::zero()};
        ch.fighters[0].facing = 1;
        ch.fighters[1].pos = Vec2{Fixed32::from_int(3), Fixed32::zero()};
        ch.fighters[1].facing = -1;

        // Hold Special past frame 6 -> enters SpecialCharge (special_phase == 1u)
        FrameInputs sp{};
        sp.players[0].buttons = InputButton::Special;
        for (int f = 0; f < 8; ++f) {
            step_frame(ch, sp, rules);
        }
        EXPECT_EQ(ch.fighters[0].action_state, ActionState::SpecialCharge);
        EXPECT_EQ(ch.fighters[0].special_phase, static_cast<uint8_t>(1u));

        // Charge to full (45f) then release -> spawns kProjMoveIdChargedBlast with >1.2x speed & ~2.2x dmg
        for (int f = 0; f < 46; ++f) {
            step_frame(ch, sp, rules);
        }
        EXPECT_EQ(ch.fighters[0].special_charge, static_cast<uint8_t>(45u));
        step_frame(ch, FrameInputs{}, rules);
        bool saw_charged = false;
        const Fixed32 base_spd = rules.move(CharacterId::Base, MoveId::NeutralSpecial).proj_speed;
        for (int f = 0; f < 40; ++f) {
            step_frame(ch, FrameInputs{}, rules);
            if (!saw_charged && ch.projectiles[0].active != 0u) {
                saw_charged = true;
                EXPECT_EQ(ch.projectiles[0].move_id, kProjMoveIdChargedBlast);
                EXPECT_TRUE(abs(ch.projectiles[0].vel.x) > (base_spd * Fixed32::from_ratio(120, 100)));
            }
            if (ch.fighters[1].damage > Fixed32::zero()) {
                break;
            }
        }
        EXPECT_TRUE(saw_charged);
        EXPECT_TRUE(ch.fighters[1].damage > Fixed32::from_int(12));

        // Shield cancel discards charge (no banking!)
        GameState cc = init_game_state(7015u, 1u, v_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        for (int f = 0; f < 15; ++f) {
            step_frame(cc, sp, rules);
        }
        EXPECT_EQ(cc.fighters[0].action_state, ActionState::SpecialCharge);
        EXPECT_TRUE(cc.fighters[0].special_charge > 0u);
        FrameInputs sh{};
        sh.players[0].buttons = InputButton::Shield;
        step_frame(cc, sh, rules);
        EXPECT_EQ(cc.fighters[0].action_state, ActionState::Shield);
        EXPECT_EQ(cc.fighters[0].special_charge, static_cast<uint8_t>(0u));

        // Zephyr copying Vanguard cannot holster, CAN charge blaster
        const std::array<CharacterId, kMaxPlayers> z_roster = {
            CharacterId::Zephyr, CharacterId::Base, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState zc = init_game_state(7016u, 2u, z_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        zc.fighters[0].copied_character = static_cast<int8_t>(CharacterId::Base);
        FrameInputs tog{};
        tog.players[0].buttons = InputButton::Shield | InputButton::Special;
        step_frame(zc, tog, rules);
        EXPECT_EQ(zc.fighters[0].weapon_holstered, static_cast<uint8_t>(0u));

        step_frame(zc, FrameInputs{}, rules);
        zc.fighters[0].action_state = ActionState::Idle;
        zc.fighters[0].shieldstun_frames = 0u;
        for (int f = 0; f < 10; ++f) {
            step_frame(zc, sp, rules);
        }
        EXPECT_EQ(zc.fighters[0].action_state, ActionState::SpecialCharge);
        EXPECT_EQ(zc.fighters[0].special_phase, static_cast<uint8_t>(1u));
        EXPECT_TRUE((zc.fighters[0].special_flags & kSpecialFlagUsingCopy) != 0u);
    }
}

EDGECASE_TEST(test_pass70_fix_round1_interrupts_reflection_kb_and_edges) {
    const SimRules& rules = default_rules();
    const StageDef& fg = rules.stage(StageId::FinalGrid);
    const StageDef& arena = rules.stage(StageId::Arena);
    const std::array<CharacterId, kMaxPlayers> v_roster = {
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };
    const std::array<CharacterId, kMaxPlayers> z_roster = {
        CharacterId::Zephyr, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };
    const std::array<CharacterId, kMaxPlayers> vb_roster = {
        CharacterId::Base, CharacterId::Blitz, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };

    // 1. KoDelay immunity from hitboxes, stage hazards, InhaleCopy, PulseMine, and SingularityCore
    {
        auto hz_rules = std::make_unique<SimRules>(rules);
        StageDef& hz_fg = hz_rules->stages[static_cast<std::size_t>(StageId::FinalGrid)];
        hz_fg.hazard_count = 1u;
        hz_fg.hazards[0] = StageHazardDef{};
        hz_fg.hazards[0].kind = HazardKind::LavaZone;
        hz_fg.hazards[0].x_min = Fixed32::from_int(-4);
        hz_fg.hazards[0].x_max = Fixed32::from_int(4);
        hz_fg.hazards[0].y_min = Fixed32::from_int(-2);
        hz_fg.hazards[0].y_max = Fixed32::from_int(12);
        hz_fg.hazards[0].damage = Fixed32::from_int(15);
        hz_fg.hazards[0].kb_base = Fixed32::from_int(30);
        hz_fg.hazards[0].kb_scaling = Fixed32::from_ratio(80, 100);

        GameState s = init_game_state(7101u, 2u, z_roster, 3u, StageId::FinalGrid, *hz_rules, true, ItemsMode::Off);
        const Vec2 ko_pos{Fixed32::zero(), Fixed32::from_int(4)};
        s.fighters[1].pos = ko_pos;
        s.fighters[1].action_state = ActionState::KoDelay;
        s.fighters[1].ko_respawn_delay = 40u;
        s.fighters[1].grounded = 0u;

        // Zephyr inside InhaleCopy cone (3.4u) but outside PulseMine trigger radius
        s.fighters[0].pos = Vec2{Fixed32::from_ratio(-240, 100), ko_pos.y};
        s.fighters[0].facing = 1;
        s.fighters[0].grounded = 0u;
        s.fighters[0].action_state = ActionState::Attack;
        s.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::NeutralSpecial);
        s.fighters[0].state_frame = 8u;

        // Active PulseMine right on P1 and active SingularityCore beside P1
        s.items[0].kind = ItemKind::PulseMine;
        s.items[0].phase = ItemPhase::Armed;
        s.items[0].timer = 1100u;
        s.items[0].flags = kItemFlagArmedLive;
        s.items[0].owner = 0;
        s.items[0].pos = ko_pos;

        s.items[1].kind = ItemKind::SingularityCore;
        s.items[1].phase = ItemPhase::Armed;
        s.items[1].timer = 120u;
        s.items[1].owner = 0;
        s.items[1].pos = Vec2{Fixed32::from_int(2), ko_pos.y};

        // Direct projectile overlapping P1 head hurtbox (clears PulseMine at ko_pos.y: 1.65-0.80=0.85 > 0.73)
        s.projectiles[0].active = 1u;
        s.projectiles[0].owner = 0;
        s.projectiles[0].facing = 1;
        s.projectiles[0].move_id = static_cast<uint16_t>(MoveId::NeutralSpecialProjectile);
        s.projectiles[0].pos = Vec2{ko_pos.x, ko_pos.y + Fixed32::from_ratio(165, 100)};
        s.projectiles[0].vel = Vec2{Fixed32::from_ratio(40, 100), Fixed32::zero()};
        s.projectiles[0].lifetime_frames = 30u;
        s.projectiles[0].flags = make_proj_flags(CharacterId::Base, 0u);

        FrameInputs hold_sp{};
        hold_sp.players[0].buttons = InputButton::Special;
        for (int f = 0; f < 10; ++f) {
            step_frame(s, hold_sp, *hz_rules);
        }
        EXPECT_EQ(s.fighters[1].action_state, ActionState::KoDelay);
        EXPECT_EQ(s.fighters[1].pos, ko_pos);
        EXPECT_EQ(s.fighters[1].damage.raw, 0);
        EXPECT_EQ(s.items[0].phase, ItemPhase::Armed);
        EXPECT_EQ(s.fighters[1].ko_respawn_delay, 30u);
    }

    // 2. StrongCharge knockback scaling and reset on hit & fall interrupt
    {
        auto measure_fstrong_kb = [&](int hold_ticks) -> Fixed32 {
            GameState s = init_game_state(7102u, 2u, v_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
            s.fighters[0].pos = Vec2{Fixed32::from_ratio(-100, 100), Fixed32::zero()};
            s.fighters[0].facing = 1;
            s.fighters[1].pos = Vec2{Fixed32::from_ratio(40, 100), Fixed32::zero()};
            s.fighters[1].facing = -1;
            s.fighters[1].damage = Fixed32::from_int(40);
            FrameInputs tap{};
            tap.players[0].stick_x = 127;
            tap.players[0].buttons = InputButton::Attack;
            step_frame(s, tap, rules);
            FrameInputs hold{};
            hold.players[0].buttons = InputButton::Attack;
            for (int f = 0; f < hold_ticks; ++f) {
                step_frame(s, hold, rules);
            }
            for (int f = 0; f < 25; ++f) {
                step_frame(s, FrameInputs{}, rules);
                if (s.fighters[1].knockback_vel.length() > Fixed32::zero()) {
                    return s.fighters[1].knockback_vel.length();
                }
            }
            return Fixed32::zero();
        };
        const Fixed32 kb_base = measure_fstrong_kb(0);
        const Fixed32 kb_full = measure_fstrong_kb(65);
        EXPECT_TRUE(kb_base > Fixed32::zero());
        EXPECT_TRUE(kb_full > kb_base);

        // Hit interrupt clears strong_charge
        GameState sh = init_game_state(7103u, 2u, v_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        sh.fighters[0].pos = Vec2::zero();
        sh.fighters[0].action_state = ActionState::StrongCharge;
        sh.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::ForwardStrong);
        sh.fighters[0].strong_charge = 40u;
        sh.fighters[0].grounded = 1u;
        sh.projectiles[0].active = 1u;
        sh.projectiles[0].owner = 1;
        sh.projectiles[0].facing = -1;
        sh.projectiles[0].move_id = static_cast<uint16_t>(MoveId::NeutralSpecialProjectile);
        sh.projectiles[0].pos = Vec2{Fixed32::from_ratio(10, 100), Fixed32::from_int(1)};
        sh.projectiles[0].vel = Vec2{Fixed32::from_ratio(-30, 100), Fixed32::zero()};
        sh.projectiles[0].lifetime_frames = 20u;
        sh.projectiles[0].flags = make_proj_flags(CharacterId::Base, 0u);
        FrameInputs hold_atk{};
        hold_atk.players[0].buttons = InputButton::Attack;
        step_frame(sh, hold_atk, rules);
        EXPECT_EQ(sh.fighters[0].strong_charge, static_cast<uint8_t>(0u));

        // Fall interrupt clears strong_charge
        GameState sf = init_game_state(7104u, 1u, v_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        sf.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_int(3)};
        sf.fighters[0].action_state = ActionState::StrongCharge;
        sf.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::UpStrong);
        sf.fighters[0].strong_charge = 35u;
        sf.fighters[0].grounded = 0u;
        step_frame(sf, hold_atk, rules);
        EXPECT_EQ(sf.fighters[0].action_state, ActionState::Fall);
        EXPECT_EQ(sf.fighters[0].strong_charge, static_cast<uint8_t>(0u));
    }

    // 3. BlasterChargeOrMelee: 90f auto-fire, mid-tier reflection fidelity, Jump/Roll cancel, hit/grab/swallow interrupts
    {
        FrameInputs sp{};
        sp.players[0].buttons = InputButton::Special;

        // 90f hold auto-fires kProjMoveIdChargedBlast
        GameState af = init_game_state(7105u, 1u, v_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        af.fighters[0].pos = Vec2{Fixed32::from_int(-4), Fixed32::zero()};
        af.fighters[0].facing = 1;
        bool auto_fired = false;
        for (int f = 0; f < 105; ++f) {
            step_frame(af, sp, rules);
            if (af.projectiles[0].active != 0u) {
                auto_fired = true;
                EXPECT_EQ(af.projectiles[0].move_id, kProjMoveIdChargedBlast);
                break;
            }
        }
        EXPECT_TRUE(auto_fired);

        // Mid-charge (<30f) spawns kProjMoveIdChargedBlastMid; Blitz Reflector preserves 150% tier (NOT 220%)
        GameState mr = init_game_state(7106u, 2u, vb_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        mr.fighters[0].pos = Vec2{Fixed32::from_int(-2), Fixed32::zero()};
        mr.fighters[0].facing = 1;
        mr.fighters[1].pos = Vec2{Fixed32::from_ratio(80, 100), Fixed32::zero()};
        mr.fighters[1].facing = -1;
        for (int f = 0; f < 18; ++f) {
            step_frame(mr, sp, rules);
        }
        EXPECT_EQ(mr.fighters[0].action_state, ActionState::SpecialCharge);
        EXPECT_TRUE(mr.fighters[0].special_charge > 0u && mr.fighters[0].special_charge < 30u);

        FrameInputs p1_ref{};
        p1_ref.players[1].stick_y = -127;
        p1_ref.players[1].buttons = InputButton::Special;
        bool saw_mid = false;
        bool saw_reflected = false;
        bool p0_hit = false;
        const Fixed32 expected_mid_ref_dmg =
            (scale_fixed_pct(rules.move(CharacterId::Base, MoveId::NeutralSpecialProjectile).hitboxes[0].damage, 150) *
             Fixed32::from_int(5)) /
            Fixed32::from_int(4);
        for (int f = 0; f < 40; ++f) {
            FrameInputs in{};
            if (f == 0) {
                in.players[1] = p1_ref.players[1];
            } else if (f < 20) {
                in.players[1].buttons = InputButton::Special;
            }
            step_frame(mr, in, rules);
            if (mr.projectiles[0].active != 0u) {
                if (!saw_mid) {
                    saw_mid = true;
                    EXPECT_EQ(mr.projectiles[0].move_id, kProjMoveIdChargedBlastMid);
                }
                if (!saw_reflected && proj_is_reflected(mr.projectiles[0])) {
                    saw_reflected = true;
                    EXPECT_EQ(mr.projectiles[0].move_id, kProjMoveIdChargedBlastMid);
                    HitboxDef rhb{};
                    EXPECT_TRUE(resolve_projectile_hitbox(mr.projectiles[0], rules, rhb));
                    EXPECT_EQ(rhb.damage, expected_mid_ref_dmg);
                }
            }
            if (!p0_hit && mr.fighters[0].damage > Fixed32::zero()) {
                p0_hit = true;
                EXPECT_EQ(mr.fighters[0].damage, expected_mid_ref_dmg);
                break;
            }
        }
        EXPECT_TRUE(saw_mid);
        EXPECT_TRUE(saw_reflected);
        EXPECT_TRUE(p0_hit);

        // Jump cancel discards special_charge
        GameState jc = init_game_state(7107u, 1u, v_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        for (int f = 0; f < 15; ++f) {
            step_frame(jc, sp, rules);
        }
        EXPECT_TRUE(jc.fighters[0].special_charge > 0u);
        FrameInputs jmp{};
        jmp.players[0].buttons = InputButton::Jump | InputButton::Special;
        step_frame(jc, jmp, rules);
        EXPECT_EQ(jc.fighters[0].action_state, ActionState::Jumpsquat);
        EXPECT_EQ(jc.fighters[0].special_charge, static_cast<uint8_t>(0u));

        // Roll cancel discards special_charge
        GameState rc = init_game_state(7108u, 1u, v_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        for (int f = 0; f < 15; ++f) {
            step_frame(rc, sp, rules);
        }
        EXPECT_TRUE(rc.fighters[0].special_charge > 0u);
        FrameInputs roll{};
        roll.players[0].buttons = InputButton::Shield | InputButton::Special;
        roll.players[0].stick_x = 127;
        step_frame(rc, roll, rules);
        EXPECT_EQ(rc.fighters[0].action_state, ActionState::Roll);
        EXPECT_EQ(rc.fighters[0].special_charge, static_cast<uint8_t>(0u));

        // Combat hit interrupt clears non-bankable blaster special_charge
        GameState hi = init_game_state(7109u, 2u, v_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        hi.fighters[0].pos = Vec2::zero();
        hi.fighters[0].action_state = ActionState::SpecialCharge;
        hi.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::NeutralSpecial);
        hi.fighters[0].special_phase = 1u;
        hi.fighters[0].special_charge = 25u;
        hi.projectiles[0].active = 1u;
        hi.projectiles[0].owner = 1;
        hi.projectiles[0].facing = -1;
        hi.projectiles[0].move_id = static_cast<uint16_t>(MoveId::NeutralSpecialProjectile);
        hi.projectiles[0].pos = Vec2{Fixed32::from_ratio(10, 100), Fixed32::from_int(1)};
        hi.projectiles[0].vel = Vec2{Fixed32::from_ratio(-30, 100), Fixed32::zero()};
        hi.projectiles[0].lifetime_frames = 20u;
        hi.projectiles[0].flags = make_proj_flags(CharacterId::Base, 0u);
        step_frame(hi, sp, rules);
        EXPECT_EQ(hi.fighters[0].special_charge, static_cast<uint8_t>(0u));

        // Grab connect clears non-bankable blaster special_charge
        GameState gi = init_game_state(7110u, 2u, v_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        gi.fighters[0].pos = Vec2::zero();
        gi.fighters[0].facing = 1;
        gi.fighters[0].grounded = 1u;
        gi.fighters[0].action_state = ActionState::SpecialCharge;
        gi.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::NeutralSpecial);
        gi.fighters[0].special_phase = 1u;
        gi.fighters[0].special_charge = 25u;
        gi.fighters[1].pos = Vec2{Fixed32::from_ratio(80, 100), Fixed32::zero()};
        gi.fighters[1].facing = -1;
        gi.fighters[1].grounded = 1u;
        gi.fighters[1].action_state = ActionState::Grab;
        gi.fighters[1].active_move_id = static_cast<uint16_t>(MoveId::Grab);
        gi.fighters[1].state_frame = 5u;
        step_frame(gi, sp, rules);
        EXPECT_EQ(gi.fighters[0].action_state, ActionState::Grabbed);
        EXPECT_EQ(gi.fighters[0].special_charge, static_cast<uint8_t>(0u));

        // InhaleCopy swallow clears non-bankable blaster special_charge
        GameState ii = init_game_state(7111u, 2u, z_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        ii.fighters[0].pos = Vec2::zero();
        ii.fighters[0].facing = 1;
        ii.fighters[0].grounded = 1u;
        ii.fighters[0].action_state = ActionState::Attack;
        ii.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::NeutralSpecial);
        ii.fighters[0].state_frame = 8u;
        ii.fighters[1].pos = Vec2{Fixed32::from_ratio(90, 100), Fixed32::zero()};
        ii.fighters[1].facing = -1;
        ii.fighters[1].grounded = 1u;
        ii.fighters[1].action_state = ActionState::SpecialCharge;
        ii.fighters[1].active_move_id = static_cast<uint16_t>(MoveId::NeutralSpecial);
        ii.fighters[1].special_phase = 1u;
        ii.fighters[1].special_charge = 25u;
        FrameInputs p0_sp{};
        p0_sp.players[0].buttons = InputButton::Special;
        p0_sp.players[1].buttons = InputButton::Special;
        step_frame(ii, p0_sp, rules);
        EXPECT_EQ(ii.fighters[1].action_state, ActionState::Swallowed);
        EXPECT_EQ(ii.fighters[1].special_charge, static_cast<uint8_t>(0u));

        // Titan's banked ChargePunch (special_phase == 0u) survives combat hit interrupt
        const std::array<CharacterId, kMaxPlayers> t_roster = {
            CharacterId::Titan, CharacterId::Base, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState ti = init_game_state(7112u, 2u, t_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        ti.fighters[0].pos = Vec2::zero();
        ti.fighters[0].action_state = ActionState::SpecialCharge;
        ti.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::NeutralSpecial);
        ti.fighters[0].special_phase = 0u;
        ti.fighters[0].special_charge = 40u;
        ti.projectiles[0].active = 1u;
        ti.projectiles[0].owner = 1;
        ti.projectiles[0].facing = -1;
        ti.projectiles[0].move_id = static_cast<uint16_t>(MoveId::NeutralSpecialProjectile);
        ti.projectiles[0].pos = Vec2{Fixed32::from_ratio(10, 100), Fixed32::from_int(1)};
        ti.projectiles[0].vel = Vec2{Fixed32::from_ratio(-30, 100), Fixed32::zero()};
        ti.projectiles[0].lifetime_frames = 20u;
        ti.projectiles[0].flags = make_proj_flags(CharacterId::Base, 0u);
        step_frame(ti, sp, rules);
        EXPECT_EQ(ti.fighters[0].special_charge, static_cast<uint8_t>(41u));
    }

    // 4. Pass-through platform edge clamping during grounded light attack fluidity (StageId::Arena)
    {
        const PlatformDef& plat = arena.platforms[0];
        GameState pl = init_game_state(7113u, 1u, v_roster, 3u, StageId::Arena, rules, false, ItemsMode::Off);
        pl.fighters[0].pos = Vec2{plat.x_max - Fixed32::from_ratio(5, 100), plat.y};
        pl.fighters[0].facing = 1;
        pl.fighters[0].grounded = 1u;
        FrameInputs jab{};
        jab.players[0].buttons = InputButton::Attack;
        step_frame(pl, jab, rules);
        EXPECT_EQ(pl.fighters[0].active_move_id, static_cast<uint16_t>(MoveId::Jab));
        FrameInputs steer_r{};
        steer_r.players[0].stick_x = 127;
        for (int f = 0; f < 10; ++f) {
            step_frame(pl, steer_r, rules);
        }
        EXPECT_EQ(pl.fighters[0].grounded, static_cast<uint8_t>(1u));
        EXPECT_TRUE(pl.fighters[0].pos.x <= plat.x_max);
        EXPECT_EQ(pl.fighters[0].vel.x.raw, 0);
    }
    (void)fg;
}

EDGECASE_TEST(test_pass70_esper_special_kit_and_overdrive_ultimates) {
    const SimRules& rules = default_rules();
    const std::array<CharacterId, kMaxPlayers> e_roster = {
        CharacterId::Esper, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };
    const std::array<CharacterId, kMaxPlayers> eb_roster = {
        CharacterId::Esper, CharacterId::Blitz, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };
    const std::array<CharacterId, kMaxPlayers> ez_roster = {
        CharacterId::Zephyr, CharacterId::Esper, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };
    const std::array<CharacterId, kMaxPlayers> et_roster = {
        CharacterId::Esper, CharacterId::Titan, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };
    const std::array<CharacterId, kMaxPlayers> v_roster = {
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };

    // 1. Psi Flash: spawn frame 4, steer with sx, min(12%) vs full(26%) radial burst,
    //    interrupt dissipates orb harmlessly, Zephyr InhaleCopy works.
    {
        auto run_psi_flash = [&](int hold_ticks, int8_t steer_x, Fixed32 target_x) -> Fixed32 {
            GameState s = init_game_state(7301u, 2u, e_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
            s.fighters[0].pos = Vec2{Fixed32::from_int(-4), Fixed32::zero()};
            s.fighters[0].facing = 1;
            s.fighters[1].pos = Vec2{target_x, Fixed32::zero()};
            s.fighters[1].facing = -1;

            FrameInputs sp{};
            sp.players[0].buttons = InputButton::Special;
            for (int f = 0; f < hold_ticks; ++f) {
                sp.players[0].stick_x = (f == 0) ? static_cast<int8_t>(0) : steer_x;
                step_frame(s, sp, rules);
                if (f == 4) {
                    EXPECT_EQ(s.projectiles[0].active, static_cast<uint8_t>(1u));
                    EXPECT_EQ(s.projectiles[0].move_id, kProjMoveIdPsiFlash);
                }
            }
            for (int f = 0; f < 24; ++f) {
                step_frame(s, FrameInputs{}, rules);
                if (s.fighters[1].damage > Fixed32::zero()) {
                    return s.fighters[1].damage;
                }
            }
            return Fixed32::zero();
        };

        // Release at min charge (10f) -> 12% burst
        const Fixed32 dmg_min = run_psi_flash(11, 0, Fixed32::from_ratio(-220, 100));
        EXPECT_EQ(dmg_min, Fixed32::from_int(12));

        // Full hold (75f) steering right -> 26% burst at generous ~2.45u radius
        const Fixed32 dmg_full = run_psi_flash(76, 127, Fixed32::from_int(2));
        EXPECT_TRUE(dmg_full >= Fixed32::from_int(25) && dmg_full <= Fixed32::from_int(27));

        // Horizontal steering comparison
        GameState sl = init_game_state(7302u, 1u, e_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        GameState sr = init_game_state(7302u, 1u, e_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        FrameInputs inl{}, inr{};
        inl.players[0].buttons = InputButton::Special;
        inl.players[0].stick_x = -127;
        inr.players[0].buttons = InputButton::Special;
        inr.players[0].stick_x = 127;
        for (int f = 0; f < 20; ++f) {
            step_frame(sl, inl, rules);
            step_frame(sr, inr, rules);
        }
        EXPECT_TRUE(sr.projectiles[0].pos.x > sl.projectiles[0].pos.x + Fixed32::from_int(1));

        // Interrupt while channeling dissipates orb harmlessly
        GameState si = init_game_state(7303u, 2u, e_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        si.fighters[0].pos = Vec2::zero();
        si.fighters[0].facing = 1;
        FrameInputs hold_sp{};
        hold_sp.players[0].buttons = InputButton::Special;
        for (int f = 0; f < 14; ++f) {
            step_frame(si, hold_sp, rules);
        }
        EXPECT_EQ(si.projectiles[0].move_id, kProjMoveIdPsiFlash);
        si.projectiles[1].active = 1u;
        si.projectiles[1].owner = 1;
        si.projectiles[1].facing = -1;
        si.projectiles[1].move_id = static_cast<uint16_t>(MoveId::NeutralSpecialProjectile);
        si.projectiles[1].pos = Vec2{Fixed32::from_ratio(15, 100), Fixed32::from_int(1)};
        si.projectiles[1].vel = Vec2{Fixed32::from_ratio(-25, 100), Fixed32::zero()};
        si.projectiles[1].lifetime_frames = 20u;
        si.projectiles[1].flags = make_proj_flags(CharacterId::Base, 0u);
        step_frame(si, hold_sp, rules);
        EXPECT_EQ(si.projectiles[0].active, static_cast<uint8_t>(0u));

        // Zephyr copying Esper via InhaleCopy spawns & detonates Psi Flash
        GameState zf = init_game_state(7304u, 2u, ez_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        zf.fighters[0].copied_character = static_cast<int8_t>(CharacterId::Esper);
        zf.fighters[0].pos = Vec2{Fixed32::from_int(-3), Fixed32::zero()};
        zf.fighters[0].facing = 1;
        zf.fighters[1].pos = Vec2{Fixed32::from_ratio(-120, 100), Fixed32::zero()};
        zf.fighters[1].facing = -1;
        for (int f = 0; f < 12; ++f) {
            step_frame(zf, hold_sp, rules);
        }
        EXPECT_EQ(zf.projectiles[0].active, static_cast<uint8_t>(1u));
        EXPECT_EQ(zf.projectiles[0].move_id, kProjMoveIdPsiFlash);
        EXPECT_TRUE((zf.fighters[0].special_flags & kSpecialFlagUsingCopy) != 0u);
        bool z_hit = false;
        for (int f = 0; f < 22; ++f) {
            step_frame(zf, FrameInputs{}, rules);
            if (zf.fighters[1].damage > Fixed32::zero()) {
                z_hit = true;
                break;
            }
        }
        EXPECT_TRUE(z_hit);
    }

    // 2. Psi Burn: horizontal grounded bolt, -28 deg airborne bolt, stationary 5-tick Psi Pillar
    {
        // Grounded horizontal bolt
        GameState bg = init_game_state(7305u, 2u, e_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        bg.fighters[0].pos = Vec2{Fixed32::from_int(-6), Fixed32::zero()};
        bg.fighters[0].facing = 1;
        bg.fighters[1].pos = Vec2{Fixed32::from_int(1), Fixed32::zero()};
        bg.fighters[1].facing = -1;
        FrameInputs side_sp{};
        side_sp.players[0].stick_x = 127;
        side_sp.players[0].buttons = InputButton::Special;
        step_frame(bg, side_sp, rules);
        bool saw_bolt = false;
        bool saw_pillar = false;
        int tick_count = 0;
        Fixed32 prev_dmg = Fixed32::zero();
        for (int f = 0; f < 80; ++f) {
            step_frame(bg, FrameInputs{}, rules);
            if (bg.projectiles[0].active != 0u) {
                if (bg.projectiles[0].move_id == kProjMoveIdPsiFire && !saw_bolt) {
                    saw_bolt = true;
                    EXPECT_EQ(bg.projectiles[0].vel.y.raw, 0);
                }
                if (bg.projectiles[0].move_id == kProjMoveIdPsiFirePillar) {
                    saw_pillar = true;
                    EXPECT_EQ(bg.projectiles[0].vel.x.raw, 0);
                    EXPECT_EQ(bg.projectiles[0].vel.y.raw, 0);
                }
            }
            if (bg.fighters[1].damage > prev_dmg) {
                ++tick_count;
                prev_dmg = bg.fighters[1].damage;
            }
        }
        EXPECT_TRUE(saw_bolt);
        EXPECT_TRUE(saw_pillar);
        EXPECT_EQ(tick_count, 5);
        EXPECT_EQ(bg.fighters[0].damage.raw, 0);  // Never traps owner

        // Airborne downward-forward bolt (-28 deg) lands on floor and creates pillar
        GameState ba = init_game_state(7306u, 2u, e_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        ba.fighters[0].pos = Vec2{Fixed32::from_int(-4), Fixed32::from_int(3)};
        ba.fighters[0].grounded = 0u;
        ba.fighters[0].action_state = ActionState::Jump;
        ba.fighters[0].facing = 1;
        ba.fighters[1].pos = Vec2{Fixed32::from_int(8), Fixed32::zero()};
        step_frame(ba, side_sp, rules);
        bool saw_air_down = false;
        bool saw_ground_pillar = false;
        for (int f = 0; f < 65; ++f) {
            step_frame(ba, FrameInputs{}, rules);
            if (ba.projectiles[0].active != 0u && ba.projectiles[0].move_id == kProjMoveIdPsiFire) {
                if (ba.projectiles[0].vel.y < Fixed32::zero()) {
                    saw_air_down = true;
                }
            }
            if (ba.projectiles[0].active != 0u && ba.projectiles[0].move_id == kProjMoveIdPsiFirePillar) {
                saw_ground_pillar = true;
                break;
            }
        }
        EXPECT_TRUE(saw_air_down);
        EXPECT_TRUE(saw_ground_pillar);
    }

    // 3. Psi Rocket: terrain pass-through, hover gravity, enemy zap, Blitz reflect zaps Esper,
    //    self-hit launch (0.92u/f, 22% armor-breaking, helpless on finish)
    {
        // Passes through solid stage + hover gravity (~25%)
        GameState pr = init_game_state(7307u, 2u, e_roster, 3u, StageId::Arena, rules, false, ItemsMode::Off);
        pr.fighters[0].pos = Vec2{Fixed32::from_int(-4), Fixed32::from_int(4)};
        pr.fighters[0].grounded = 0u;
        pr.fighters[0].action_state = ActionState::Fall;
        pr.fighters[0].facing = 1;
        pr.fighters[1].pos = Vec2{Fixed32::from_int(10), Fixed32::zero()};
        FrameInputs up_sp{};
        up_sp.players[0].stick_y = 127;
        up_sp.players[0].buttons = InputButton::Special;
        step_frame(pr, up_sp, rules);
        FrameInputs steer_down{};
        steer_down.players[0].stick_y = -127;
        bool passed_below_floor = false;
        Fixed32 max_fall_during_steer = Fixed32::zero();
        for (int f = 0; f < 36; ++f) {
            // Put orb directly downward through Arena solid floor (y < 0)
            if (f == 4) {
                EXPECT_EQ(pr.projectiles[0].move_id, kProjMoveIdPsiThunder);
                pr.projectiles[0].pos = Vec2{Fixed32::from_int(0), Fixed32::from_ratio(20, 100)};
                pr.fighters[0].special_angle = degrees_to_bam(270);
                pr.projectiles[0].vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(-42, 100)};
            }
            step_frame(pr, steer_down, rules);
            if (pr.projectiles[0].active != 0u && pr.projectiles[0].pos.y < Fixed32::from_ratio(-50, 100)) {
                passed_below_floor = true;
            }
            if (pr.fighters[0].action_state == ActionState::Attack &&
                pr.fighters[0].special_phase == 0u &&
                pr.fighters[0].vel.y < max_fall_during_steer) {
                max_fall_during_steer = pr.fighters[0].vel.y;
            }
        }
        EXPECT_TRUE(passed_below_floor);
        EXPECT_TRUE(max_fall_during_steer > -rules.character(CharacterId::Esper).max_fall_speed);

        // Self-hit launch triggers Phase 1 (22% armor-breaking vs Titan armor, helpless after)
        GameState rk = init_game_state(7308u, 2u, et_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        rk.fighters[0].pos = Vec2{Fixed32::from_int(-2), Fixed32::from_int(6)};
        rk.fighters[0].grounded = 0u;
        rk.fighters[0].action_state = ActionState::Fall;
        rk.fighters[0].facing = 1;
        rk.fighters[1].pos = Vec2{Fixed32::from_int(1), Fixed32::from_int(6)};
        rk.fighters[1].grounded = 0u;
        rk.fighters[1].action_state = ActionState::Attack;
        rk.fighters[1].special_flags = kSpecialFlagArmor;
        step_frame(rk, up_sp, rules);
        bool entered_launch = false;
        bool saw_fast_vel = false;
        bool broke_armor = false;
        bool ended_helpless = false;
        for (int f = 0; f < 65; ++f) {
            // Keep Titan armored until struck
            if (!broke_armor) {
                rk.fighters[1].special_flags |= kSpecialFlagArmor;
            }
            if (f == 10 && rk.projectiles[0].active != 0u) {
                // Place owned orb just left of Esper's center with horizontal angle so launch aims right into Titan
                rk.fighters[0].special_angle = 0u;
                rk.projectiles[0].pos = Vec2{
                    rk.fighters[0].pos.x - Fixed32::from_ratio(50, 100),
                    rk.fighters[0].pos.y + Fixed32::from_ratio(86, 100),
                };
            }
            step_frame(rk, FrameInputs{}, rules);
            if (!entered_launch && rk.fighters[0].action_state == ActionState::Attack &&
                rk.fighters[0].special_phase == 1u) {
                entered_launch = true;
                if (rk.fighters[0].vel.length() >= Fixed32::from_ratio(85, 100)) {
                    saw_fast_vel = true;
                }
            }
            if (!broke_armor && rk.fighters[1].damage >= Fixed32::from_int(22)) {
                broke_armor = true;
                EXPECT_EQ(rk.fighters[1].action_state, ActionState::Hitlag);
            }
            if (entered_launch && rk.fighters[0].action_state == ActionState::Fall &&
                rk.fighters[0].helpless != 0u) {
                ended_helpless = true;
                break;
            }
        }
        EXPECT_TRUE(entered_launch);
        EXPECT_TRUE(saw_fast_vel);
        EXPECT_TRUE(broke_armor);
        EXPECT_TRUE(ended_helpless);

        // Blitz Reflector flips kProjMoveIdPsiThunder so returning orb ZAPS Esper instead of launching!
        GameState rt = init_game_state(7309u, 2u, eb_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        rt.fighters[0].pos = Vec2{Fixed32::from_int(-2), Fixed32::zero()};
        rt.fighters[0].facing = 1;
        rt.fighters[1].pos = Vec2{Fixed32::from_int(0), Fixed32::zero()};
        rt.fighters[1].facing = -1;
        step_frame(rt, up_sp, rules);
        for (int f = 0; f < 10; ++f) {
            FrameInputs in{};
            if (f == 5) {
                in.players[1].stick_y = -127;
                in.players[1].buttons = InputButton::Special;
                rt.fighters[0].special_angle = 0u;
                rt.projectiles[0].pos = Vec2{Fixed32::from_ratio(-20, 100), Fixed32::from_ratio(90, 100)};
                rt.projectiles[0].vel = Vec2{Fixed32::from_ratio(35, 100), Fixed32::zero()};
            } else if (f > 5) {
                in.players[1].buttons = InputButton::Special;
            }
            step_frame(rt, in, rules);
        }
        EXPECT_TRUE(rt.fighters[0].damage > Fixed32::zero());
        EXPECT_TRUE(rt.fighters[0].special_phase == 0u);
    }

    // 4. Psi Magnet: absorbs energy projectiles (+heal clamp [8,25], +65 overdrive, burst pulse),
    //    ignores seismic physical waves, release pop deals 6%.
    {
        GameState mg = init_game_state(7310u, 2u, e_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, true);
        mg.fighters[0].pos = Vec2::zero();
        mg.fighters[0].damage = Fixed32::from_int(40);
        mg.fighters[0].facing = 1;
        mg.fighters[1].pos = Vec2{Fixed32::from_int(5), Fixed32::zero()};
        FrameInputs dn_sp{};
        dn_sp.players[0].stick_y = -127;
        dn_sp.players[0].buttons = InputButton::Special;
        step_frame(mg, dn_sp, rules);
        // Spawn enemy energy projectile overlapping magnet sphere
        mg.projectiles[0].active = 1u;
        mg.projectiles[0].owner = 1;
        mg.projectiles[0].facing = -1;
        mg.projectiles[0].move_id = static_cast<uint16_t>(MoveId::NeutralSpecialProjectile);
        mg.projectiles[0].pos = Vec2{Fixed32::from_ratio(80, 100), Fixed32::from_ratio(90, 100)};
        mg.projectiles[0].vel = Vec2{Fixed32::from_ratio(-30, 100), Fixed32::zero()};
        mg.projectiles[0].lifetime_frames = 30u;
        mg.projectiles[0].flags = make_proj_flags(CharacterId::Base, 0u);
        // Spawn enemy physical seismic wave (must NOT be absorbed!)
        mg.projectiles[1].active = 1u;
        mg.projectiles[1].owner = 1;
        mg.projectiles[1].facing = -1;
        mg.projectiles[1].move_id = static_cast<uint16_t>(MoveId::NeutralSpecialProjectile);
        mg.projectiles[1].pos = Vec2{Fixed32::from_ratio(110, 100), Fixed32::from_ratio(35, 100)};
        mg.projectiles[1].vel = Vec2{Fixed32::from_ratio(-30, 100), Fixed32::zero()};
        mg.projectiles[1].lifetime_frames = 30u;
        mg.projectiles[1].flags = make_proj_flags(CharacterId::Quake, kProjFlagSeismicWave);

        FrameInputs hold_sp{};
        hold_sp.players[0].buttons = InputButton::Special;
        step_frame(mg, hold_sp, rules);
        EXPECT_EQ(mg.projectiles[0].active, static_cast<uint8_t>(0u));  // Absorbed!
        EXPECT_EQ(mg.projectiles[1].active, static_cast<uint8_t>(1u));  // Physical seismic wave NOT absorbed!
        EXPECT_EQ(mg.fighters[0].damage, Fixed32::from_int(31));  // 6*3/2 = 9 healed (40-9=31)
        EXPECT_TRUE((mg.fighters[0].special_flags & kSpecialFlagReflectBurst) != 0u);
        EXPECT_EQ(mg.fighters[0].overdrive_meter, static_cast<uint16_t>(65u));

        // Simultaneous + within-4f hitlag energy projectiles are ALL absorbed by PsiMagnet
        GameState mg2 = init_game_state(73101u, 2u, e_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, true);
        mg2.fighters[0].pos = Vec2::zero();
        mg2.fighters[0].damage = Fixed32::from_int(40);
        mg2.fighters[0].facing = 1;
        mg2.fighters[1].pos = Vec2{Fixed32::from_int(6), Fixed32::zero()};
        step_frame(mg2, dn_sp, rules);
        for (int s = 0; s < 2; ++s) {
            mg2.projectiles[s].active = 1u;
            mg2.projectiles[s].owner = 1;
            mg2.projectiles[s].facing = -1;
            mg2.projectiles[s].move_id = static_cast<uint16_t>(MoveId::NeutralSpecialProjectile);
            mg2.projectiles[s].pos = Vec2{Fixed32::from_ratio(80, 100), Fixed32::from_ratio(90, 100)};
            mg2.projectiles[s].vel = Vec2{Fixed32::from_ratio(-25, 100), Fixed32::zero()};
            mg2.projectiles[s].lifetime_frames = 30u;
            mg2.projectiles[s].flags = make_proj_flags(CharacterId::Base, 0u);
        }
        step_frame(mg2, hold_sp, rules);
        EXPECT_EQ(mg2.projectiles[0].active, static_cast<uint8_t>(0u));
        EXPECT_EQ(mg2.projectiles[1].active, static_cast<uint8_t>(0u));
        EXPECT_EQ(mg2.fighters[0].damage, Fixed32::from_int(22));  // 40 - 9 - 9
        EXPECT_EQ(mg2.fighters[0].overdrive_meter, static_cast<uint16_t>(130u));
        EXPECT_TRUE(mg2.fighters[0].hitlag_frames >= 3u);
        // Third projectile arriving 1 tick later (still inside absorb hitlag) is also absorbed!
        mg2.projectiles[2].active = 1u;
        mg2.projectiles[2].owner = 1;
        mg2.projectiles[2].facing = -1;
        mg2.projectiles[2].move_id = static_cast<uint16_t>(MoveId::NeutralSpecialProjectile);
        mg2.projectiles[2].pos = Vec2{Fixed32::from_ratio(80, 100), Fixed32::from_ratio(90, 100)};
        mg2.projectiles[2].vel = Vec2{Fixed32::from_ratio(-25, 100), Fixed32::zero()};
        mg2.projectiles[2].lifetime_frames = 30u;
        mg2.projectiles[2].flags = make_proj_flags(CharacterId::Base, 0u);
        step_frame(mg2, hold_sp, rules);
        EXPECT_EQ(mg2.projectiles[2].active, static_cast<uint8_t>(0u));
        EXPECT_EQ(mg2.fighters[0].damage, Fixed32::from_int(13));  // 22 - 9
        EXPECT_EQ(mg2.fighters[0].overdrive_meter, static_cast<uint16_t>(195u));

        // Single-source-of-truth: PsiFirePillar hitbox carries +0.70u local_offset.y
        ProjectileState pil{};
        pil.active = 1u;
        pil.move_id = kProjMoveIdPsiFirePillar;
        pil.lifetime_frames = 20u;
        HitboxDef pil_hb{};
        EXPECT_TRUE(resolve_projectile_hitbox(pil, rules, pil_hb));
        EXPECT_EQ(pil_hb.local_offset.y, Fixed32::from_ratio(70, 100));

        // Detonating full-charge PsiFlash: absorbed at full 2.45u radius (25% capped heal) by PsiMagnet,
        // and NOT reflected as a moving projectile by Blitz Reflector!
        GameState pm = init_game_state(73102u, 2u, e_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, true);
        pm.fighters[1].character_id = CharacterId::Esper;
        pm.fighters[0].pos = Vec2{Fixed32::from_int(-2), Fixed32::zero()};
        pm.fighters[0].facing = 1;
        pm.fighters[0].action_state = ActionState::Attack;
        pm.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::NeutralSpecial);
        pm.fighters[0].special_phase = 1u;
        pm.fighters[0].release_charge = 75u;
        pm.fighters[0].state_frame = 1u;
        pm.projectiles[0].active = 1u;
        pm.projectiles[0].owner = 0;
        pm.projectiles[0].facing = 1;
        pm.projectiles[0].move_id = kProjMoveIdPsiFlash;
        pm.projectiles[0].pos = Vec2{Fixed32::zero(), Fixed32::from_ratio(90, 100)};
        pm.projectiles[0].lifetime_frames = 6u;
        pm.projectiles[0].flags = make_proj_flags(CharacterId::Esper, 0u);
        pm.fighters[1].pos = Vec2{Fixed32::from_ratio(300, 100), Fixed32::zero()};  // Outside 0.48+1.45=1.93, inside 2.45+1.45=3.90
        pm.fighters[1].damage = Fixed32::from_int(40);
        pm.fighters[1].action_state = ActionState::Attack;
        pm.fighters[1].active_move_id = static_cast<uint16_t>(MoveId::DownSpecial);
        pm.fighters[1].special_phase = 0u;
        FrameInputs p1_hold{};
        p1_hold.players[1].buttons = InputButton::Special;
        step_frame(pm, p1_hold, rules);
        EXPECT_EQ(pm.projectiles[0].active, static_cast<uint8_t>(0u));
        EXPECT_EQ(pm.fighters[1].damage, Fixed32::from_int(15));  // 26*3/2=39 -> clamped heal 25 (40-25=15)
        EXPECT_EQ(pm.fighters[1].overdrive_meter, static_cast<uint16_t>(65u));

        GameState pr_f = init_game_state(73103u, 2u, eb_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, true);
        pr_f.fighters[0].pos = Vec2{Fixed32::from_int(-2), Fixed32::zero()};
        pr_f.fighters[0].action_state = ActionState::Attack;
        pr_f.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::NeutralSpecial);
        pr_f.fighters[0].special_phase = 1u;
        pr_f.fighters[0].release_charge = 75u;
        pr_f.fighters[0].state_frame = 1u;
        pr_f.projectiles[0].active = 1u;
        pr_f.projectiles[0].owner = 0;
        pr_f.projectiles[0].facing = 1;
        pr_f.projectiles[0].move_id = kProjMoveIdPsiFlash;
        pr_f.projectiles[0].pos = Vec2{Fixed32::zero(), Fixed32::from_ratio(90, 100)};
        pr_f.projectiles[0].lifetime_frames = 6u;
        pr_f.projectiles[0].flags = make_proj_flags(CharacterId::Esper, 0u);
        pr_f.fighters[1].pos = Vec2{Fixed32::from_ratio(50, 100), Fixed32::zero()};
        pr_f.fighters[1].action_state = ActionState::Attack;
        pr_f.fighters[1].active_move_id = static_cast<uint16_t>(MoveId::DownSpecial);
        pr_f.fighters[1].special_phase = 0u;
        pr_f.fighters[1].special_flags = kSpecialFlagReflector;
        step_frame(pr_f, p1_hold, rules);
        EXPECT_TRUE(!proj_is_reflected(pr_f.projectiles[0]));
        EXPECT_EQ(pr_f.fighters[1].damage, Fixed32::from_int(26));

        // Release pop after 10f hits nearby foe for 6%
        GameState mp = init_game_state(7311u, 2u, e_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off);
        mp.fighters[0].pos = Vec2::zero();
        mp.fighters[0].facing = 1;
        mp.fighters[1].pos = Vec2{Fixed32::from_ratio(100, 100), Fixed32::zero()};
        step_frame(mp, dn_sp, rules);
        for (int f = 0; f < 10; ++f) {
            step_frame(mp, hold_sp, rules);
        }
        bool pop_hit = false;
        for (int f = 0; f < 10; ++f) {
            step_frame(mp, FrameInputs{}, rules);
            if (mp.fighters[1].damage > Fixed32::zero()) {
                pop_hit = true;
                EXPECT_EQ(mp.fighters[1].damage, Fixed32::from_int(6));
                break;
            }
        }
        EXPECT_TRUE(pop_hit);
    }

    // 5. Overdrive Meter gain rules, KO persistence, disabled when ultimates_enabled==0,
    //    Shield priority, 2f startup cancel + PrismBlade refund, simultaneous activation & 18f freeze
    {
        // Disabled -> meter stays 0
        GameState off_s = init_game_state(7312u, 2u, v_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        off_s.fighters[0].pos = Vec2::zero();
        off_s.fighters[1].pos = Vec2{Fixed32::from_ratio(70, 100), Fixed32::zero()};
        FrameInputs atk{};
        atk.players[0].buttons = InputButton::Attack;
        step_frame(off_s, atk, rules);
        for (int f = 0; f < 12; ++f) {
            step_frame(off_s, FrameInputs{}, rules);
        }
        EXPECT_EQ(off_s.fighters[0].overdrive_meter, static_cast<uint16_t>(0u));
        EXPECT_EQ(off_s.fighters[1].overdrive_meter, static_cast<uint16_t>(0u));

        // Enabled -> offensive hit (dmg*9 + 35 in Hitstun), defensive trickle (dmg*3), item (+45), KO (+120), persists across KO
        GameState on_s = init_game_state(7313u, 2u, v_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, true);
        on_s.fighters[0].pos = Vec2::zero();
        on_s.fighters[0].facing = 1;
        on_s.fighters[1].pos = Vec2{Fixed32::from_ratio(70, 100), Fixed32::zero()};
        on_s.fighters[1].facing = -1;
        step_frame(on_s, atk, rules);
        for (int f = 0; f < 10; ++f) {
            step_frame(on_s, FrameInputs{}, rules);
        }
        // Jab 4%: attacker gets max(5, 36)=36; defender gets 12
        EXPECT_EQ(on_s.fighters[0].overdrive_meter, static_cast<uint16_t>(36u));
        EXPECT_EQ(on_s.fighters[1].overdrive_meter, static_cast<uint16_t>(12u));

        // Item pickup grants +45
        on_s.fighters[0].overdrive_meter = 100u;
        on_s.fighters[0].action_state = ActionState::Idle;
        EXPECT_TRUE(spawn_item(on_s, ItemKind::MendCore, on_s.fighters[0].pos, rules.stage(StageId::FinalGrid), false) >= 0);
        step_frame(on_s, FrameInputs{}, rules);
        EXPECT_EQ(on_s.fighters[0].overdrive_meter, static_cast<uint16_t>(145u));

        // Attributed KO grants +120; victim retains overdrive_meter across stock loss!
        on_s.fighters[1].overdrive_meter = 420u;
        on_s.fighters[1].last_hit_by = 0;
        on_s.fighters[1].last_hit_timer = 100u;
        on_s.fighters[1].pos = Vec2{Fixed32::zero(), Fixed32::from_int(-60)};
        step_frame(on_s, FrameInputs{}, rules);
        EXPECT_EQ(on_s.fighters[0].overdrive_meter, static_cast<uint16_t>(265u));
        EXPECT_EQ(on_s.fighters[1].overdrive_meter, static_cast<uint16_t>(420u));

        // Shield + Attack+Special does NOT trigger Ultimate!
        GameState sh_u = init_game_state(7314u, 2u, v_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, true);
        sh_u.fighters[0].overdrive_meter = 1000u;
        FrameInputs sh_as{};
        sh_as.players[0].buttons = InputButton::Shield | InputButton::Attack | InputButton::Special;
        step_frame(sh_u, sh_as, rules);
        EXPECT_TRUE(sh_u.fighters[0].action_state != ActionState::Ultimate);
        EXPECT_EQ(sh_u.fighters[0].overdrive_meter, static_cast<uint16_t>(1000u));

        // Shield + Special (Holster) and Shield + Down + Special (Zephyr copy drop) do NOT misfire Ultimate
        GameState sh_h = init_game_state(73141u, 2u, v_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, true);
        sh_h.fighters[0].overdrive_meter = 1000u;
        FrameInputs sh_sp{};
        sh_sp.players[0].buttons = InputButton::Shield | InputButton::Special;
        step_frame(sh_h, sh_sp, rules);
        EXPECT_TRUE(sh_h.fighters[0].action_state != ActionState::Ultimate);
        EXPECT_EQ(sh_h.fighters[0].weapon_holstered, static_cast<uint8_t>(1u));
        EXPECT_EQ(sh_h.fighters[0].overdrive_meter, static_cast<uint16_t>(1000u));

        const std::array<CharacterId, kMaxPlayers> z_drop_r = {
            CharacterId::Zephyr, CharacterId::Base, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState sh_z = init_game_state(73142u, 2u, z_drop_r, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, true);
        sh_z.fighters[0].overdrive_meter = 1000u;
        sh_z.fighters[0].copied_character = static_cast<int8_t>(CharacterId::Base);
        sh_z.fighters[0].action_state = ActionState::Shield;
        FrameInputs sh_dn_sp{};
        sh_dn_sp.players[0].buttons = InputButton::Shield | InputButton::Special;
        sh_dn_sp.players[0].stick_y = -127;
        step_frame(sh_z, sh_dn_sp, rules);
        EXPECT_TRUE(sh_z.fighters[0].action_state != ActionState::Ultimate);
        EXPECT_EQ(sh_z.fighters[0].copied_character, static_cast<int8_t>(-1));
        EXPECT_EQ(sh_z.fighters[0].overdrive_meter, static_cast<uint16_t>(1000u));

        // Priority 1: Attack + Special while overlapping an arena item fires Ultimate BEFORE item pickup
        GameState p1_item = init_game_state(73143u, 2u, v_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, true);
        p1_item.fighters[0].overdrive_meter = 1000u;
        const int8_t gslot = spawn_item(p1_item, ItemKind::PrismBlade, p1_item.fighters[0].pos, rules.stage(StageId::FinalGrid), false);
        EXPECT_TRUE(gslot >= 0);
        p1_item.items[static_cast<std::size_t>(gslot)].phase = ItemPhase::Grounded;
        FrameInputs trig_as{};
        trig_as.players[0].buttons = InputButton::Attack | InputButton::Special;
        step_frame(p1_item, trig_as, rules);
        EXPECT_EQ(p1_item.fighters[0].action_state, ActionState::Ultimate);
        EXPECT_EQ(p1_item.fighters[0].overdrive_meter, static_cast<uint16_t>(0u));
        EXPECT_EQ(p1_item.fighters[0].held_item, static_cast<int8_t>(-1));
        EXPECT_EQ(p1_item.items[static_cast<std::size_t>(gslot)].phase, ItemPhase::Grounded);

        // Priority 2 guard: ActionState::Attack with special_phase == 1u & state_frame <= 2u CANNOT cancel into Ultimate
        GameState ph1_u = init_game_state(73144u, 2u, e_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, true);
        ph1_u.fighters[0].overdrive_meter = 1000u;
        ph1_u.fighters[0].action_state = ActionState::Attack;
        ph1_u.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::UpSpecial);
        ph1_u.fighters[0].special_phase = 1u;
        ph1_u.fighters[0].state_frame = 1u;
        ph1_u.fighters[0].grounded = 0u;
        ph1_u.fighters[0].prev_input.buttons = InputButton::Special;
        FrameInputs p2_add_atk{};
        p2_add_atk.players[0].buttons = InputButton::Special | InputButton::Attack;
        step_frame(ph1_u, p2_add_atk, rules);
        EXPECT_TRUE(ph1_u.fighters[0].action_state != ActionState::Ultimate);
        EXPECT_EQ(ph1_u.fighters[0].overdrive_meter, static_cast<uint16_t>(1000u));

        // +35 Hitstun/offstage bonus, +65 Throw, +65 Reflector, +65 CounterRiposte
        GameState bn_s = init_game_state(73145u, 2u, v_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, true);
        bn_s.fighters[0].pos = Vec2::zero();
        bn_s.fighters[0].facing = 1;
        bn_s.fighters[1].pos = Vec2{Fixed32::from_ratio(70, 100), Fixed32::zero()};
        bn_s.fighters[1].facing = -1;
        bn_s.fighters[1].action_state = ActionState::Hitstun;
        bn_s.fighters[1].hitstun_frames = 20u;
        step_frame(bn_s, atk, rules);
        for (int f = 0; f < 10; ++f) {
            step_frame(bn_s, FrameInputs{}, rules);
        }
        // Jab 4% -> 36 + 35 hitstun bonus = 71!
        EXPECT_EQ(bn_s.fighters[0].overdrive_meter, static_cast<uint16_t>(71u));

        GameState th_s = init_game_state(73146u, 2u, v_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, true);
        th_s.fighters[0].pos = Vec2::zero();
        th_s.fighters[0].facing = 1;
        th_s.fighters[0].action_state = ActionState::GrabHold;
        th_s.fighters[0].grab_partner = 1;
        th_s.fighters[0].grab_timer = 60u;
        th_s.fighters[1].pos = Vec2{Fixed32::from_ratio(85, 100), Fixed32::zero()};
        th_s.fighters[1].action_state = ActionState::Grabbed;
        th_s.fighters[1].grab_partner = 0;
        FrameInputs fth{};
        fth.players[0].stick_x = 127;
        step_frame(th_s, fth, rules);
        for (int f = 0; f < 12; ++f) {
            step_frame(th_s, FrameInputs{}, rules);
        }
        // ForwardThrow 10% -> +65 throw bonus + 90 damage = 155!
        EXPECT_EQ(th_s.fighters[0].overdrive_meter, static_cast<uint16_t>(155u));

        GameState rf_s = init_game_state(73147u, 2u, eb_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, true);
        rf_s.fighters[1].pos = Vec2::zero();
        rf_s.fighters[1].facing = -1;
        rf_s.fighters[1].action_state = ActionState::Attack;
        rf_s.fighters[1].active_move_id = static_cast<uint16_t>(MoveId::DownSpecial);
        rf_s.fighters[1].special_flags = kSpecialFlagReflector;
        rf_s.projectiles[0].active = 1u;
        rf_s.projectiles[0].owner = 0;
        rf_s.projectiles[0].facing = 1;
        rf_s.projectiles[0].move_id = static_cast<uint16_t>(MoveId::NeutralSpecialProjectile);
        rf_s.projectiles[0].pos = Vec2{Fixed32::from_ratio(-20, 100), Fixed32::from_ratio(90, 100)};
        rf_s.projectiles[0].vel = Vec2{Fixed32::from_ratio(25, 100), Fixed32::zero()};
        rf_s.projectiles[0].lifetime_frames = 30u;
        rf_s.projectiles[0].flags = make_proj_flags(CharacterId::Base, 0u);
        FrameInputs hold_p1_sp{};
        hold_p1_sp.players[1].buttons = InputButton::Special;
        step_frame(rf_s, hold_p1_sp, rules);
        EXPECT_EQ(rf_s.fighters[1].overdrive_meter, static_cast<uint16_t>(65u));

        GameState cr_s = init_game_state(73148u, 2u, v_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, true);
        cr_s.fighters[1].pos = Vec2::zero();
        cr_s.fighters[1].action_state = ActionState::Attack;
        cr_s.fighters[1].active_move_id = static_cast<uint16_t>(MoveId::DownSpecial);
        cr_s.fighters[1].state_frame = 4u;
        cr_s.fighters[1].special_flags = kSpecialFlagCounterStance;
        cr_s.projectiles[0].active = 1u;
        cr_s.projectiles[0].owner = 0;
        cr_s.projectiles[0].facing = 1;
        cr_s.projectiles[0].move_id = static_cast<uint16_t>(MoveId::NeutralSpecialProjectile);
        cr_s.projectiles[0].pos = Vec2{Fixed32::from_ratio(-10, 100), Fixed32::from_ratio(90, 100)};
        cr_s.projectiles[0].vel = Vec2{Fixed32::from_ratio(25, 100), Fixed32::zero()};
        cr_s.projectiles[0].lifetime_frames = 30u;
        cr_s.projectiles[0].flags = make_proj_flags(CharacterId::Base, 0u);
        step_frame(cr_s, FrameInputs{}, rules);
        EXPECT_EQ(cr_s.fighters[1].overdrive_meter, static_cast<uint16_t>(65u));

        // 2f startup cancel + PrismBlade durability refund
        GameState c_u = init_game_state(7315u, 2u, v_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, true);
        c_u.fighters[0].overdrive_meter = 1000u;
        const int8_t bslot = spawn_item(c_u, ItemKind::PrismBlade, c_u.fighters[0].pos, rules.stage(StageId::FinalGrid), false);
        EXPECT_TRUE(bslot >= 0);
        c_u.items[static_cast<std::size_t>(bslot)].phase = ItemPhase::Held;
        c_u.items[static_cast<std::size_t>(bslot)].owner = 0;
        const uint16_t init_aux = c_u.items[static_cast<std::size_t>(bslot)].aux;
        c_u.fighters[0].held_item = bslot;
        c_u.fighters[0].item_flags = kFighterItemFlagHoldingBlade;
        step_frame(c_u, atk, rules);  // frame 0 Jab, durability decremented by 1
        EXPECT_EQ(c_u.items[static_cast<std::size_t>(bslot)].aux, static_cast<uint16_t>(init_aux - 1u));
        FrameInputs add_sp{};
        add_sp.players[0].buttons = InputButton::Attack | InputButton::Special;
        step_frame(c_u, add_sp, rules);  // frame 1 -> startup cancel into Ultimate + refund!
        EXPECT_EQ(c_u.fighters[0].action_state, ActionState::Ultimate);
        EXPECT_EQ(c_u.fighters[0].overdrive_meter, static_cast<uint16_t>(0u));
        EXPECT_EQ(c_u.items[static_cast<std::size_t>(bslot)].aux, init_aux);
        EXPECT_EQ(c_u.stage.super_flash_frames, static_cast<uint8_t>(18u));

        // Simultaneous same-tick Ultimate activation + 18f freeze
        GameState sim_u = init_game_state(7316u, 3u, v_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, true);
        sim_u.fighters[0].overdrive_meter = 1000u;
        sim_u.fighters[1].overdrive_meter = 1000u;
        sim_u.fighters[2].pos = Vec2{Fixed32::from_int(5), Fixed32::from_int(2)};
        sim_u.fighters[2].grounded = 0u;
        sim_u.fighters[2].action_state = ActionState::Fall;
        const Vec2 frozen_p2_pos = sim_u.fighters[2].pos;
        const uint32_t frozen_timer = sim_u.stage.stage_timer;
        FrameInputs both{};
        both.players[0].buttons = InputButton::Attack | InputButton::Special;
        both.players[1].buttons = InputButton::Attack | InputButton::Special;
        step_frame(sim_u, both, rules);
        EXPECT_EQ(sim_u.fighters[0].action_state, ActionState::Ultimate);
        EXPECT_EQ(sim_u.fighters[1].action_state, ActionState::Ultimate);
        EXPECT_EQ(sim_u.fighters[0].invuln_frames, static_cast<uint16_t>(22u));
        EXPECT_EQ(sim_u.fighters[1].invuln_frames, static_cast<uint16_t>(22u));
        EXPECT_EQ(sim_u.stage.super_flash_frames, static_cast<uint8_t>(18u));
        for (int f = 0; f < 17; ++f) {
            step_frame(sim_u, FrameInputs{}, rules);
            EXPECT_EQ(sim_u.stage.stage_timer, frozen_timer);
            EXPECT_EQ(sim_u.fighters[2].pos, frozen_p2_pos);
        }
        step_frame(sim_u, FrameInputs{}, rules);  // 18th freeze tick -> phase flips to 1!
        EXPECT_EQ(sim_u.stage.super_flash_frames, static_cast<uint8_t>(0u));
        EXPECT_EQ(sim_u.fighters[0].special_phase, static_cast<uint8_t>(1u));
        EXPECT_EQ(sim_u.fighters[1].special_phase, static_cast<uint8_t>(1u));
        step_frame(sim_u, FrameInputs{}, rules);  // Resumes normal sim
        EXPECT_TRUE(sim_u.stage.stage_timer > frozen_timer);
        EXPECT_TRUE(sim_u.fighters[2].pos.y < frozen_p2_pos.y);
    }

    // 6. All 9 Bespoke Ultimates connect, deal heavy damage, use kProjMoveIdUltimate where projectile-based,
    //    and NEVER self-refill overdrive_meter!
    {
        const std::array<CharacterId, 9> chars = {
            CharacterId::Base, CharacterId::Striker, CharacterId::Blitz,
            CharacterId::Zephyr, CharacterId::Titan, CharacterId::Quake,
            CharacterId::Esper, CharacterId::Civic, CharacterId::Fluxo,
        };
        for (CharacterId cid : chars) {
            const std::array<CharacterId, kMaxPlayers> r = {
                cid, CharacterId::Base, CharacterId::Base,
                CharacterId::Base, CharacterId::Base, CharacterId::Base,
            };
            GameState u = init_game_state(7320u + static_cast<uint32_t>(cid), 2u, r, 3u,
                                          StageId::FinalGrid, rules, false, ItemsMode::Off, true);
            u.fighters[0].overdrive_meter = 1000u;
            u.fighters[0].pos = Vec2{Fixed32::from_int(-4), Fixed32::zero()};
            u.fighters[0].facing = 1;
            // Place target right in front (offset fits all 8 Ultimates: Base beam, Striker dash, Blitz x=-1, Zephyr, Titan, Quake x=-1.5, Esper comet, Civic lunge)
            const Fixed32 tx = (cid == CharacterId::Blitz) ? Fixed32::from_int(-1)
                             : (cid == CharacterId::Quake) ? Fixed32::from_ratio(-150, 100)
                             : (cid == CharacterId::Zephyr) ? Fixed32::from_int(1)
                             : (cid == CharacterId::Esper) ? Fixed32::from_int(1)
                             : Fixed32::from_int(-1);
            u.fighters[1].pos = Vec2{tx, Fixed32::zero()};
            u.fighters[1].facing = -1;

            FrameInputs trig{};
            trig.players[0].buttons = InputButton::Attack | InputButton::Special;
            step_frame(u, trig, rules);
            EXPECT_EQ(u.fighters[0].action_state, ActionState::Ultimate);
            bool saw_ult_proj = false;
            bool exited_ult = false;
            int exit_frame = -1;
            Fixed32 max_dmg = Fixed32::zero();
            for (int f = 1; f <= 95; ++f) {
                step_frame(u, FrameInputs{}, rules);
                for (const ProjectileState& pr : u.projectiles) {
                    if (pr.active != 0u && pr.move_id == kProjMoveIdUltimate) {
                        saw_ult_proj = true;
                    }
                }
                if (u.fighters[1].damage > max_dmg) {
                    max_dmg = u.fighters[1].damage;
                }
                if (!exited_ult && u.fighters[0].action_state != ActionState::Ultimate) {
                    exited_ult = true;
                    exit_frame = f;
                }
            }
            const Fixed32 min_expected = (cid == CharacterId::Base) ? Fixed32::from_int(36)
                                       : (cid == CharacterId::Striker) ? Fixed32::from_int(34)
                                       : (cid == CharacterId::Blitz) ? Fixed32::from_int(14)
                                       : (cid == CharacterId::Zephyr) ? Fixed32::from_int(30)
                                       : (cid == CharacterId::Titan) ? Fixed32::from_int(32)
                                       : (cid == CharacterId::Quake) ? Fixed32::from_int(26)
                                       : (cid == CharacterId::Civic) ? Fixed32::from_int(36)
                                       : (cid == CharacterId::Fluxo) ? Fixed32::from_int(40)
                                       : Fixed32::from_int(15);
            EXPECT_TRUE(max_dmg >= min_expected);
            if (cid == CharacterId::Civic) {
                EXPECT_EQ(max_dmg, Fixed32::from_int(37));
                EXPECT_TRUE(exited_ult);
                EXPECT_TRUE(exit_frame > 0 && exit_frame <= 90);
            }
            if (cid == CharacterId::Fluxo) {
                EXPECT_EQ(max_dmg, Fixed32::from_int(40));
                EXPECT_TRUE(exited_ult);
                EXPECT_TRUE(exit_frame > 0 && exit_frame <= 90);
            }
            EXPECT_EQ(u.fighters[0].overdrive_meter, static_cast<uint16_t>(0u));
            if (cid == CharacterId::Blitz || cid == CharacterId::Zephyr ||
                cid == CharacterId::Titan || cid == CharacterId::Quake || cid == CharacterId::Esper) {
                EXPECT_TRUE(saw_ult_proj);
            }
        }

        // Striker Crimson Overdrive vs CounterRiposte: defender triggers counter (+65) and is NOT locked into finisher!
        const std::array<CharacterId, kMaxPlayers> sv_r = {
            CharacterId::Striker, CharacterId::Base, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState sc_u = init_game_state(7330u, 2u, sv_r, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, true);
        sc_u.fighters[0].overdrive_meter = 1000u;
        sc_u.fighters[0].pos = Vec2{Fixed32::from_int(-4), Fixed32::zero()};
        sc_u.fighters[0].facing = 1;
        sc_u.fighters[1].pos = Vec2{Fixed32::from_int(-1), Fixed32::zero()};
        sc_u.fighters[1].facing = -1;
        FrameInputs trig_s{};
        trig_s.players[0].buttons = InputButton::Attack | InputButton::Special;
        step_frame(sc_u, trig_s, rules);
        for (int f = 0; f < 65; ++f) {
            if (sc_u.fighters[0].special_phase == 1u && sc_u.fighters[0].state_frame == 10u) {
                sc_u.fighters[1].action_state = ActionState::Attack;
                sc_u.fighters[1].active_move_id = static_cast<uint16_t>(MoveId::DownSpecial);
                sc_u.fighters[1].special_flags |= kSpecialFlagCounterStance;
            }
            step_frame(sc_u, FrameInputs{}, rules);
        }
        EXPECT_EQ(sc_u.fighters[0].special_aux, static_cast<uint8_t>(0u));
        EXPECT_EQ(sc_u.fighters[1].damage.raw, 0);
        EXPECT_TRUE(sc_u.fighters[1].overdrive_meter >= 65u);

        // Striker Crimson Overdrive near Obsidian Citadel cliff wall clamps victim out of solid block!
        const StageDef& spire = rules.stage(StageId::Spire);
        GameState sw_u = init_game_state(7331u, 2u, sv_r, 3u, StageId::Spire, rules, false, ItemsMode::Off, true);
        sw_u.fighters[0].pos = Vec2{Fixed32::from_ratio(1600, 100), Fixed32::from_ratio(-100, 100)};
        sw_u.fighters[0].facing = -1;
        sw_u.fighters[0].grounded = 0u;
        sw_u.fighters[0].action_state = ActionState::Ultimate;
        sw_u.fighters[0].special_phase = 1u;
        sw_u.fighters[0].state_frame = 28u;
        sw_u.fighters[0].special_aux = 2u;  // P1
        sw_u.fighters[1].pos = Vec2{Fixed32::from_ratio(1555, 100), Fixed32::from_ratio(-100, 100)};
        sw_u.fighters[1].grounded = 0u;
        sw_u.fighters[1].action_state = ActionState::Hitstun;
        sw_u.fighters[1].hitstun_frames = 20u;
        step_frame(sw_u, FrameInputs{}, rules);
        const SolidBlockDef& right_battlement = spire.solids[2];
        const bool inside_battlement =
            sw_u.fighters[1].pos.x > right_battlement.x_min - rules.character(CharacterId::Base).ecb_half_width &&
            sw_u.fighters[1].pos.x < right_battlement.x_max + rules.character(CharacterId::Base).ecb_half_width &&
            sw_u.fighters[1].pos.y < sample_solid_top_y(right_battlement, clamp(sw_u.fighters[1].pos.x, right_battlement.x_min, right_battlement.x_max)) &&
            sw_u.fighters[1].pos.y + rules.character(CharacterId::Base).ecb_height > right_battlement.bottom_y;
        EXPECT_TRUE(!inside_battlement);
    }
}

EDGECASE_TEST(test_pass71_striker_ult_finishes_cleanly_and_all_ults_terminate) {
    const SimRules& rules = default_rules();
    constexpr uint16_t kOverdriveMax = 1000u;

    // 1. Striker hitting P1 right in front on StageId::Arena:
    //    exits ActionState::Ultimate <= 90 frames, deals exactly 36% (5+5+5+5+16), and launches skyward on finisher.
    {
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Striker, CharacterId::Base, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(7101u, 2u, roster, 3u, StageId::Arena, rules, false, ItemsMode::Off, true);
        st.fighters[0].pos = Vec2{Fixed32::from_ratio(-150, 100), Fixed32::zero()};
        st.fighters[0].facing = 1;
        st.fighters[0].overdrive_meter = kOverdriveMax;
        st.fighters[1].pos = Vec2{Fixed32::from_ratio(150, 100), Fixed32::zero()};
        st.fighters[1].facing = -1;

        FrameInputs trig{};
        trig.players[0].buttons = InputButton::Attack | InputButton::Special;
        step_frame(st, trig, rules);
        EXPECT_EQ(st.fighters[0].action_state, ActionState::Ultimate);

        bool exited_ult = false;
        int exit_frame = -1;
        Fixed32 max_damage = Fixed32::zero();
        Fixed32 peak_upward_vel = Fixed32::zero();
        for (int f = 1; f <= 120; ++f) {
            step_frame(st, FrameInputs{}, rules);
            if (st.fighters[1].damage > max_damage) {
                max_damage = st.fighters[1].damage;
            }
            if (st.fighters[1].knockback_vel.y > peak_upward_vel) {
                peak_upward_vel = st.fighters[1].knockback_vel.y;
            }
            if (st.fighters[1].vel.y > peak_upward_vel) {
                peak_upward_vel = st.fighters[1].vel.y;
            }
            if (!exited_ult && st.fighters[0].action_state != ActionState::Ultimate) {
                exited_ult = true;
                exit_frame = f;
            }
        }
        EXPECT_TRUE(exited_ult);
        EXPECT_TRUE(exit_frame > 0 && exit_frame <= 90);
        EXPECT_EQ(max_damage, Fixed32::from_int(36));
        EXPECT_EQ(st.fighters[1].damage, Fixed32::from_int(36));
        EXPECT_TRUE(peak_upward_vel > Fixed32::zero());
    }

    // 2. Mid-flurry escape/KO safety: victim starts at 950% so an early flurry hit launches/KOs them out.
    {
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Striker, CharacterId::Base, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(7102u, 2u, roster, 3u, StageId::Arena, rules, false, ItemsMode::Off, true);
        st.fighters[0].pos = Vec2{Fixed32::from_ratio(-150, 100), Fixed32::zero()};
        st.fighters[0].facing = 1;
        st.fighters[0].overdrive_meter = kOverdriveMax;
        st.fighters[1].pos = Vec2{Fixed32::from_ratio(150, 100), Fixed32::zero()};
        st.fighters[1].facing = -1;
        st.fighters[1].damage = Fixed32::from_int(950);

        FrameInputs trig{};
        trig.players[0].buttons = InputButton::Attack | InputButton::Special;
        step_frame(st, trig, rules);
        EXPECT_EQ(st.fighters[0].action_state, ActionState::Ultimate);

        bool exited_ult = false;
        int exit_frame = -1;
        for (int f = 1; f <= 120; ++f) {
            step_frame(st, FrameInputs{}, rules);
            if (!exited_ult && st.fighters[0].action_state != ActionState::Ultimate) {
                exited_ult = true;
                exit_frame = f;
            }
        }
        EXPECT_TRUE(exited_ult);
        EXPECT_TRUE(exit_frame > 0 && exit_frame <= 90);
    }

    // 3. All 9 built-in fighters (Base..Fluxo) exit ActionState::Ultimate <= 120 ticks with victim damage < 200%.
    {
        const std::array<CharacterId, 9> chars = {
            CharacterId::Base, CharacterId::Striker, CharacterId::Blitz,
            CharacterId::Zephyr, CharacterId::Titan, CharacterId::Quake,
            CharacterId::Esper, CharacterId::Civic, CharacterId::Fluxo,
        };
        for (CharacterId cid : chars) {
            const std::array<CharacterId, kMaxPlayers> roster = {
                cid, CharacterId::Base, CharacterId::Base,
                CharacterId::Base, CharacterId::Base, CharacterId::Base,
            };
            GameState st = init_game_state(7110u + static_cast<uint32_t>(cid), 2u, roster, 3u,
                                           StageId::Arena, rules, false, ItemsMode::Off, true);
            st.fighters[0].pos = Vec2{Fixed32::from_ratio(-150, 100), Fixed32::zero()};
            st.fighters[0].facing = 1;
            st.fighters[0].overdrive_meter = kOverdriveMax;
            st.fighters[1].pos = Vec2{Fixed32::from_ratio(150, 100), Fixed32::zero()};
            st.fighters[1].facing = -1;

            FrameInputs trig{};
            trig.players[0].buttons = InputButton::Attack | InputButton::Special;
            step_frame(st, trig, rules);
            EXPECT_EQ(st.fighters[0].action_state, ActionState::Ultimate);

            bool exited_ult = false;
            int exit_frame = -1;
            Fixed32 max_damage = Fixed32::zero();
            for (int f = 1; f <= 140; ++f) {
                step_frame(st, FrameInputs{}, rules);
                if (st.fighters[1].damage > max_damage) {
                    max_damage = st.fighters[1].damage;
                }
                if (!exited_ult && st.fighters[0].action_state != ActionState::Ultimate) {
                    exited_ult = true;
                    exit_frame = f;
                }
            }
            EXPECT_TRUE(exited_ult);
            EXPECT_TRUE(exit_frame > 0 && exit_frame <= 120);
            EXPECT_TRUE(max_damage < Fixed32::from_int(200));
        }
    }
}

EDGECASE_TEST(test_pass72_esper_psi_flash_fizzles_on_solid_terrain_no_teleport) {
    const SimRules& rules = default_rules();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Esper, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };

    // 1. Starship Cruiser dorsal fin side wall: standing on the lower right bow deck (x = 2.6, y = -0.35)
    //    and steering Psi Flash left into the fin cliff (solids[1], x_max = 1.2, top_y = 4.6) must fizzle
    //    harmlessly on solid contact and NEVER teleport upward to the top of the fin.
    {
        GameState st = init_game_state(7201u, 2u, roster, 3u,
                                       StageId::StarshipCruiser, rules, false, ItemsMode::Off, false);
        const StageDef& stage = rules.stage(StageId::StarshipCruiser);
        const Fixed32 bow_y = sample_solid_top_y(stage.solids[2], Fixed32::from_ratio(260, 100));
        st.fighters[0].pos = Vec2{Fixed32::from_ratio(260, 100), bow_y};
        st.fighters[0].facing = -1;
        st.fighters[0].grounded = 1u;
        // Put opponent atop the dorsal fin peak to ensure a fizzled orb neither teleports nor hits them.
        st.fighters[1].pos = Vec2{Fixed32::from_ratio(60, 100),
                                  sample_solid_top_y(stage.solids[1], Fixed32::from_ratio(60, 100))};
        st.fighters[1].facing = 1;
        st.fighters[1].grounded = 1u;

        bool saw_orb = false;
        bool orb_fizzled = false;
        bool returned_to_idle = false;
        Fixed32 max_orb_y = Fixed32::from_int(-10);

        FrameInputs steer_left{};
        steer_left.players[0].buttons = InputButton::Special;
        for (int f = 0; f < 60; ++f) {
            steer_left.players[0].stick_x = (f == 0) ? static_cast<int8_t>(0) : static_cast<int8_t>(-127);
            step_frame(st, steer_left, rules);
            if (st.projectiles[0].active != 0u && st.projectiles[0].move_id == kProjMoveIdPsiFlash) {
                saw_orb = true;
                if (st.projectiles[0].pos.y > max_orb_y) {
                    max_orb_y = st.projectiles[0].pos.y;
                }
            } else if (saw_orb && !orb_fizzled) {
                orb_fizzled = true;
            }
            if (orb_fizzled && st.fighters[0].action_state != ActionState::Attack) {
                returned_to_idle = true;
                break;
            }
        }
        EXPECT_TRUE(saw_orb);
        EXPECT_TRUE(orb_fizzled);
        EXPECT_TRUE(returned_to_idle);
        EXPECT_TRUE(max_orb_y < Fixed32::from_int(3));
        EXPECT_EQ(st.fighters[1].damage, Fixed32::zero());
    }

    // 2. Solid ceiling impact: channeling Psi Flash directly under Starship Cruiser's upper aft bridge
    //    (solids[3], x = [-14, -4.5], bottom_y = 4.2, top_y = 5.4..6.2) must dissipate on hitting bottom_y
    //    instead of teleporting above the bridge roof.
    {
        GameState st = init_game_state(7202u, 2u, roster, 3u,
                                       StageId::StarshipCruiser, rules, false, ItemsMode::Off, false);
        st.fighters[0].pos = Vec2{Fixed32::from_int(-9), Fixed32::from_ratio(240, 100)};
        st.fighters[0].facing = 1;
        st.fighters[0].grounded = 0u;
        st.fighters[1].pos = Vec2{Fixed32::from_int(10), Fixed32::zero()};

        bool saw_orb = false;
        bool orb_fizzled = false;
        Fixed32 max_orb_y = Fixed32::from_int(-10);
        FrameInputs hold_sp{};
        hold_sp.players[0].buttons = InputButton::Special;
        for (int f = 0; f < 40; ++f) {
            step_frame(st, hold_sp, rules);
            if (st.projectiles[0].active != 0u && st.projectiles[0].move_id == kProjMoveIdPsiFlash) {
                saw_orb = true;
                if (st.projectiles[0].pos.y > max_orb_y) {
                    max_orb_y = st.projectiles[0].pos.y;
                }
            } else if (saw_orb) {
                orb_fizzled = true;
                break;
            }
        }
        EXPECT_TRUE(saw_orb);
        EXPECT_TRUE(orb_fizzled);
        EXPECT_TRUE(max_orb_y < Fixed32::from_ratio(430, 100));
    }

    // 3. Soft pass-through platform: on Arena, Psi Flash passes freely through soft platforms (y = 4.0)
    //    without dissipating and detonates cleanly on release.
    {
        GameState st = init_game_state(7203u, 2u, roster, 3u,
                                       StageId::Arena, rules, false, ItemsMode::Off, false);
        st.fighters[0].pos = Vec2{Fixed32::from_int(7), Fixed32::from_ratio(220, 100)};
        st.fighters[0].facing = 1;
        st.fighters[0].grounded = 0u;
        st.fighters[1].pos = Vec2{Fixed32::from_ratio(820, 100), Fixed32::from_int(4)};
        st.fighters[1].facing = -1;
        st.fighters[1].grounded = 1u;

        bool crossed_above_plat = false;
        FrameInputs hold_sp{};
        hold_sp.players[0].buttons = InputButton::Special;
        for (int f = 0; f < 22; ++f) {
            step_frame(st, hold_sp, rules);
            if (st.projectiles[0].active != 0u &&
                st.projectiles[0].move_id == kProjMoveIdPsiFlash &&
                st.projectiles[0].pos.y > Fixed32::from_int(4)) {
                crossed_above_plat = true;
            }
        }
        EXPECT_TRUE(crossed_above_plat);
        EXPECT_EQ(st.projectiles[0].active, static_cast<uint8_t>(1u));
        bool hit_foe = false;
        for (int f = 0; f < 20; ++f) {
            step_frame(st, FrameInputs{}, rules);
            if (st.fighters[1].damage > Fixed32::zero()) {
                hit_foe = true;
                break;
            }
        }
        EXPECT_TRUE(hit_foe);
    }
}

EDGECASE_TEST(CivicSlingshotAerialsAndChargeableLedgeBowlingCore) {
    const SimRules& rules = default_rules();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Civic, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };

    // 1. Fair Slingshot spawns forward at frame 8 with 7% early / 5% late damage.
    {
        GameState st = init_game_state(8001u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        st.fighters[0].pos = Vec2{Fixed32::from_int(-4), Fixed32::from_int(3)};
        st.fighters[0].grounded = 0u;
        st.fighters[0].action_state = ActionState::Fall;
        st.fighters[0].facing = 1;
        st.fighters[1].pos = Vec2{Fixed32::from_int(10), Fixed32::zero()};

        FrameInputs fair{};
        fair.players[0].stick_x = 100;
        fair.players[0].buttons = InputButton::Attack;
        step_frame(st, fair, rules);
        EXPECT_EQ(st.fighters[0].active_move_id, static_cast<uint16_t>(MoveId::ForwardAir));

        bool saw_pellet = false;
        HitboxDef early_hb{};
        HitboxDef late_hb{};
        for (int f = 0; f < 16; ++f) {
            step_frame(st, FrameInputs{}, rules);
            if (!saw_pellet && st.projectiles[0].active != 0u &&
                st.projectiles[0].move_id == kProjMoveIdSlingshot) {
                saw_pellet = true;
                EXPECT_TRUE(st.projectiles[0].vel.x > Fixed32::zero());
                EXPECT_TRUE(resolve_projectile_hitbox(st.projectiles[0], rules, early_hb));
                EXPECT_EQ(early_hb.damage, Fixed32::from_int(7));
                EXPECT_TRUE(!is_absorbable_energy_projectile(st.projectiles[0]));
            }
            if (saw_pellet && st.projectiles[0].active != 0u && st.projectiles[0].lifetime_frames < 20u) {
                EXPECT_TRUE(resolve_projectile_hitbox(st.projectiles[0], rules, late_hb));
                EXPECT_EQ(late_hb.damage, Fixed32::from_int(5));
                break;
            }
        }
        EXPECT_TRUE(saw_pellet);
    }

    // 2. Bair Slingshot spawns backward at frame 8 with 8% damage and strong KO KB.
    {
        GameState st = init_game_state(8002u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        st.fighters[0].pos = Vec2{Fixed32::from_int(0), Fixed32::from_int(3)};
        st.fighters[0].grounded = 0u;
        st.fighters[0].action_state = ActionState::Fall;
        st.fighters[0].facing = 1;
        st.fighters[1].pos = Vec2{Fixed32::from_int(-10), Fixed32::zero()};

        FrameInputs bair{};
        bair.players[0].stick_x = -100;
        bair.players[0].buttons = InputButton::Attack;
        step_frame(st, bair, rules);
        EXPECT_EQ(st.fighters[0].active_move_id, static_cast<uint16_t>(MoveId::BackAir));

        bool saw_back = false;
        for (int f = 0; f < 12; ++f) {
            step_frame(st, FrameInputs{}, rules);
            if (st.projectiles[0].active != 0u && st.projectiles[0].move_id == kProjMoveIdSlingshot) {
                saw_back = true;
                EXPECT_TRUE(st.projectiles[0].vel.x < Fixed32::zero());
                EXPECT_EQ(st.projectiles[0].facing, static_cast<int8_t>(-1));
                HitboxDef hb{};
                EXPECT_TRUE(resolve_projectile_hitbox(st.projectiles[0], rules, hb));
                EXPECT_EQ(hb.damage, Fixed32::from_int(8));
                EXPECT_EQ(hb.kb_base, Fixed32::from_int(24));
                break;
            }
        }
        EXPECT_TRUE(saw_back);
    }

    // 3. Chargeable BowlingCore scales uncharged (17%, tier 0) vs full charge (24%, tier 7) and drops straight off ledge!
    {
        auto run_bowling = [&](int hold_charge_frames, uint8_t& out_tier, Fixed32& out_dmg, bool& out_dropped_off) {
            const StageDef& fg = rules.stage(StageId::FinalGrid);
            GameState st = init_game_state(8003u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
            st.fighters[0].pos = Vec2{fg.floor_x_max - Fixed32::from_ratio(180, 100), Fixed32::zero()};
            st.fighters[0].facing = 1;
            st.fighters[0].grounded = 1u;
            st.fighters[1].pos = Vec2{fg.floor_x_min + Fixed32::from_int(2), Fixed32::zero()};

            FrameInputs press_fs{};
            press_fs.players[0].stick_x = 127;
            press_fs.players[0].buttons = InputButton::Attack;
            step_frame(st, press_fs, rules);
            for (int f = 0; f < hold_charge_frames; ++f) {
                FrameInputs hold{};
                hold.players[0].buttons = InputButton::Attack;
                step_frame(st, hold, rules);
            }
            bool spawned = false;
            out_dropped_off = false;
            for (int f = 0; f < 90; ++f) {
                step_frame(st, FrameInputs{}, rules);
                if (st.projectiles[0].active != 0u &&
                    st.projectiles[0].move_id == kProjMoveIdBowlingCore) {
                    if (!spawned) {
                        spawned = true;
                        out_tier = proj_bowling_charge_tier(st.projectiles[0]);
                        HitboxDef hb{};
                        EXPECT_TRUE(resolve_projectile_hitbox(st.projectiles[0], rules, hb));
                        out_dmg = hb.damage;
                        EXPECT_TRUE(!is_absorbable_energy_projectile(st.projectiles[0]));
                    }
                    if (st.projectiles[0].pos.x > fg.floor_x_max &&
                        st.projectiles[0].pos.y < Fixed32::from_ratio(-50, 100)) {
                        out_dropped_off = true;
                        break;
                    }
                }
            }
            EXPECT_TRUE(spawned);
        };

        uint8_t tier0 = 99u;
        Fixed32 dmg0 = Fixed32::zero();
        bool drop0 = false;
        run_bowling(0, tier0, dmg0, drop0);
        EXPECT_EQ(tier0, static_cast<uint8_t>(0u));
        EXPECT_EQ(dmg0, Fixed32::from_int(17));
        EXPECT_TRUE(drop0);

        uint8_t tier7 = 0u;
        Fixed32 dmg7 = Fixed32::zero();
        bool drop7 = false;
        run_bowling(65, tier7, dmg7, drop7);
        EXPECT_EQ(tier7, static_cast<uint8_t>(7u));
        EXPECT_EQ(dmg7, Fixed32::from_int(24));
        EXPECT_TRUE(drop7);
    }
}

EDGECASE_TEST(CivicPocketVaultProjectilesItemsAnd15xBoost) {
    const SimRules& rules = default_rules();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Civic, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };

    // 1. Snatch enemy energy bolt -> stored as 0x80|0, re-fire fires PocketShot with 1.5x dmg (9%) & absorbable.
    {
        GameState st = init_game_state(8010u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        st.fighters[0].pos = Vec2{Fixed32::from_int(-2), Fixed32::zero()};
        st.fighters[0].facing = 1;
        st.fighters[1].pos = Vec2{Fixed32::from_int(4), Fixed32::zero()};
        st.fighters[1].facing = -1;

        st.projectiles[0].active = 1u;
        st.projectiles[0].owner = 1;
        st.projectiles[0].facing = -1;
        st.projectiles[0].move_id = static_cast<uint16_t>(MoveId::NeutralSpecialProjectile);
        st.projectiles[0].flags = make_proj_flags(CharacterId::Base, 0u);
        st.projectiles[0].pos = Vec2{Fixed32::from_int(0), Fixed32::from_ratio(95, 100)};
        st.projectiles[0].vel = Vec2{Fixed32::from_ratio(-12, 100), Fixed32::zero()};
        st.projectiles[0].lifetime_frames = 50u;

        FrameInputs sp{};
        sp.players[0].buttons = InputButton::Special;
        step_frame(st, sp, rules);
        bool saw_invuln = false;
        for (int f = 0; f < 30; ++f) {
            step_frame(st, FrameInputs{}, rules);
            if (st.fighters[0].state_frame >= 4u && st.fighters[0].state_frame <= 13u &&
                st.fighters[0].invuln_frames > 0u) {
                saw_invuln = true;
            }
        }
        EXPECT_TRUE(saw_invuln);
        EXPECT_EQ(st.fighters[0].weapon_holstered, static_cast<uint8_t>(0x80u | 0u));
        EXPECT_EQ(st.projectiles[0].active, static_cast<uint8_t>(0u));

        // Release pocketed shot
        step_frame(st, sp, rules);
        bool fired = false;
        for (int f = 0; f < 16; ++f) {
            step_frame(st, FrameInputs{}, rules);
            if (st.projectiles[0].active != 0u && st.projectiles[0].move_id == kProjMoveIdPocketShot) {
                fired = true;
                EXPECT_EQ(proj_pocket_class(st.projectiles[0]), static_cast<uint8_t>(0u));
                EXPECT_TRUE(is_absorbable_energy_projectile(st.projectiles[0]));
                HitboxDef hb{};
                EXPECT_TRUE(resolve_projectile_hitbox(st.projectiles[0], rules, hb));
                EXPECT_EQ(hb.damage, Fixed32::from_int(9));
                EXPECT_EQ(st.fighters[0].weapon_holstered, static_cast<uint8_t>(0u));
                break;
            }
        }
        EXPECT_TRUE(fired);
    }

    // 2. Physical PocketShot classes (2, 5, 6, 7) are NOT absorbable by PsiMagnet.
    for (uint8_t cls : {uint8_t{2u}, uint8_t{5u}, uint8_t{6u}, uint8_t{7u}}) {
        ProjectileState p{};
        p.active = 1u;
        p.move_id = kProjMoveIdPocketShot;
        p.flags = make_proj_flags(CharacterId::Civic, static_cast<uint8_t>(cls << 1u));
        EXPECT_TRUE(!is_absorbable_energy_projectile(p));
    }
    for (uint8_t cls : {uint8_t{0u}, uint8_t{1u}, uint8_t{3u}, uint8_t{4u}}) {
        ProjectileState p{};
        p.active = 1u;
        p.move_id = kProjMoveIdPocketShot;
        p.flags = make_proj_flags(CharacterId::Civic, static_cast<uint8_t>(cls << 1u));
        EXPECT_TRUE(is_absorbable_energy_projectile(p));
    }

    // 3. Snatch grounded VoidBomb -> release throws it at 1.5x speed with kItemFlagPocketBoosted -> 1.5x blast dmg (39%).
    {
        GameState st = init_game_state(8011u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        st.fighters[0].pos = Vec2{Fixed32::from_int(-2), Fixed32::zero()};
        st.fighters[0].facing = 1;
        st.fighters[1].pos = Vec2{Fixed32::from_int(1), Fixed32::zero()};
        st.fighters[1].facing = -1;

        st.items[0] = ItemState{};
        st.items[0].kind = ItemKind::VoidBomb;
        st.items[0].phase = ItemPhase::Grounded;
        st.items[0].timer = 600u;
        st.items[0].pos = Vec2{Fixed32::from_ratio(-110, 100), Fixed32::zero()};

        FrameInputs sp{};
        sp.players[0].buttons = InputButton::Special;
        step_frame(st, sp, rules);
        for (int f = 0; f < 30; ++f) {
            step_frame(st, FrameInputs{}, rules);
        }
        EXPECT_EQ(st.fighters[0].weapon_holstered, static_cast<uint8_t>(ItemKind::VoidBomb));
        EXPECT_EQ(st.items[0].phase, ItemPhase::Inactive);

        step_frame(st, sp, rules);
        bool saw_boosted = false;
        Fixed32 hit_dmg = Fixed32::zero();
        for (int f = 0; f < 40; ++f) {
            step_frame(st, FrameInputs{}, rules);
            if (st.items[0].phase == ItemPhase::Thrown) {
                saw_boosted = ((st.items[0].flags & kItemFlagPocketBoosted) != 0u);
                EXPECT_TRUE(st.items[0].vel.x > Fixed32::from_ratio(80, 100));
            }
            if (st.fighters[1].damage > hit_dmg) {
                hit_dmg = st.fighters[1].damage;
            }
        }
        EXPECT_TRUE(saw_boosted);
        EXPECT_EQ(hit_dmg, Fixed32::from_int(39));
        EXPECT_EQ(st.fighters[0].weapon_holstered, static_cast<uint8_t>(0u));
    }

    // 4. Snatch MendCore -> instant heal without needing an item slot!
    {
        GameState st = init_game_state(8012u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        st.fighters[0].pos = Vec2{Fixed32::from_int(-2), Fixed32::zero()};
        st.fighters[0].facing = 1;
        st.fighters[0].damage = Fixed32::from_int(40);
        st.fighters[1].pos = Vec2{Fixed32::from_int(8), Fixed32::zero()};
        for (std::size_t s = 0u; s < kMaxItems; ++s) {
            st.items[s] = ItemState{};
            st.items[s].kind = ItemKind::DataCrate;
            st.items[s].phase = ItemPhase::Grounded;
            st.items[s].timer = 600u;
            st.items[s].pos = Vec2{Fixed32::from_int(-10 + static_cast<int>(s)), Fixed32::zero()};
        }
        st.fighters[0].weapon_holstered = static_cast<uint8_t>(ItemKind::MendCore);

        FrameInputs sp{};
        sp.players[0].buttons = InputButton::Special;
        step_frame(st, sp, rules);
        for (int f = 0; f < 16; ++f) {
            step_frame(st, FrameInputs{}, rules);
        }
        EXPECT_EQ(st.fighters[0].damage, Fixed32::from_int(15));
        EXPECT_EQ(st.fighters[0].weapon_holstered, static_cast<uint8_t>(0u));
    }

    // 5. Releasing a pocketed projectile when all 16 projectile slots are full preserves weapon_holstered!
    {
        GameState st = init_game_state(8013u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        st.fighters[0].facing = 1;
        st.fighters[1].pos = Vec2{Fixed32::from_int(10), Fixed32::zero()};
        st.fighters[0].weapon_holstered = static_cast<uint8_t>(0x80u | 0u);
        for (std::size_t p = 0u; p < kMaxProjectiles; ++p) {
            st.projectiles[p].active = 1u;
            st.projectiles[p].owner = 1;
            st.projectiles[p].facing = -1;
            st.projectiles[p].move_id = static_cast<uint16_t>(MoveId::NeutralSpecialProjectile);
            st.projectiles[p].flags = make_proj_flags(CharacterId::Base, 0u);
            st.projectiles[p].pos = Vec2{Fixed32::from_int(-14), Fixed32::from_int(6)};
            st.projectiles[p].vel = Vec2::zero();
            st.projectiles[p].lifetime_frames = 120u;
        }

        FrameInputs sp{};
        sp.players[0].buttons = InputButton::Special;
        step_frame(st, sp, rules);
        for (int f = 0; f < 28; ++f) {
            step_frame(st, FrameInputs{}, rules);
        }
        EXPECT_EQ(st.fighters[0].weapon_holstered, static_cast<uint8_t>(0x80u | 0u));
        for (const ProjectileState& pr : st.projectiles) {
            EXPECT_TRUE(pr.move_id != kProjMoveIdPocketShot);
        }
    }
}

EDGECASE_TEST(ZephyrCopiedPocketVaultClearsOnKoAndDropWithoutBreakingVanguardHolster) {
    const SimRules& rules = default_rules();

    // 1. Zephyr copying Civic's PocketVault clears weapon_holstered on drop-copy (Shield+Down+Special).
    {
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Zephyr, CharacterId::Civic, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(8020u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        st.fighters[0].copied_character = static_cast<int8_t>(CharacterId::Civic);
        st.fighters[0].weapon_holstered = static_cast<uint8_t>(0x80u | 1u);
        st.fighters[0].pos = Vec2{Fixed32::from_int(-2), Fixed32::zero()};

        FrameInputs hold_sh{};
        hold_sh.players[0].buttons = InputButton::Shield;
        step_frame(st, hold_sh, rules);
        FrameInputs drop{};
        drop.players[0].buttons = InputButton::Shield | InputButton::Special;
        drop.players[0].stick_y = -127;
        step_frame(st, drop, rules);
        EXPECT_EQ(st.fighters[0].copied_character, static_cast<int8_t>(-1));
        EXPECT_EQ(st.fighters[0].weapon_holstered, static_cast<uint8_t>(0u));
    }

    // 2. Zephyr copying Civic's PocketVault clears weapon_holstered on KO!
    {
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Zephyr, CharacterId::Civic, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(8021u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        st.fighters[0].copied_character = static_cast<int8_t>(CharacterId::Civic);
        st.fighters[0].weapon_holstered = static_cast<uint8_t>(ItemKind::VoidBomb);
        st.fighters[0].pos = Vec2{Fixed32::zero(), rules.stage(StageId::FinalGrid).blast_y_min - Fixed32::from_int(2)};
        step_frame(st, FrameInputs{}, rules);
        EXPECT_EQ(st.fighters[0].copied_character, static_cast<int8_t>(-1));
        EXPECT_EQ(st.fighters[0].weapon_holstered, static_cast<uint8_t>(0u));
    }

    // 3. Vanguard's stock-persistent weapon_holstered MUST remain preserved on KO!
    {
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Base, CharacterId::Civic, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(8022u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        st.fighters[0].weapon_holstered = 1u;
        st.fighters[0].pos = Vec2{Fixed32::zero(), rules.stage(StageId::FinalGrid).blast_y_min - Fixed32::from_int(2)};
        step_frame(st, FrameInputs{}, rules);
        EXPECT_EQ(st.fighters[0].weapon_holstered, static_cast<uint8_t>(1u));
    }
}

EDGECASE_TEST(PocketVaultItemReleaseFullPoolPreservesVaultAndCapsWeaponCharges) {
    const SimRules& rules = default_rules();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Civic, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };

    // 1. All 6 item slots occupied -> releasing pocketed VoidBomb preserves weapon_holstered!
    {
        GameState st = init_game_state(8030u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        for (std::size_t s = 0u; s < kMaxItems; ++s) {
            st.items[s] = ItemState{};
            st.items[s].kind = ItemKind::DataCrate;
            st.items[s].phase = ItemPhase::Grounded;
            st.items[s].timer = 600u;
            st.items[s].pos = Vec2{Fixed32::from_int(-8 + static_cast<int>(s) * 2), Fixed32::zero()};
        }
        st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        st.fighters[0].weapon_holstered = static_cast<uint8_t>(ItemKind::VoidBomb);

        FrameInputs sp{};
        sp.players[0].buttons = InputButton::Special;
        step_frame(st, sp, rules);
        for (int f = 0; f < 28; ++f) {
            step_frame(st, FrameInputs{}, rules);
        }
        EXPECT_EQ(st.fighters[0].weapon_holstered, static_cast<uint8_t>(ItemKind::VoidBomb));
    }

    // 2. Releasing PrismBlade when hands empty equips directly with half charges (6u)!
    {
        GameState st = init_game_state(8031u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        st.fighters[0].pos = Vec2{Fixed32::from_int(-2), Fixed32::zero()};
        st.fighters[0].held_item = -1;
        st.fighters[0].weapon_holstered = static_cast<uint8_t>(ItemKind::PrismBlade);

        FrameInputs sp{};
        sp.players[0].buttons = InputButton::Special;
        step_frame(st, sp, rules);
        for (int f = 0; f < 16; ++f) {
            step_frame(st, FrameInputs{}, rules);
        }
        EXPECT_EQ(st.fighters[0].weapon_holstered, static_cast<uint8_t>(0u));
        EXPECT_TRUE(st.fighters[0].held_item >= 0);
        const ItemState& held = st.items[static_cast<std::size_t>(st.fighters[0].held_item)];
        EXPECT_EQ(held.kind, ItemKind::PrismBlade);
        EXPECT_EQ(held.aux, static_cast<uint16_t>(item_initial_aux(ItemKind::PrismBlade) / 2u));
    }

    // 3. Releasing ArcBlaster while already holding an item throws it boosted at half charges (5u)!
    {
        GameState st = init_game_state(8032u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        st.fighters[0].pos = Vec2{Fixed32::from_int(-2), Fixed32::zero()};
        st.fighters[0].facing = 1;
        st.fighters[1].pos = Vec2{Fixed32::from_int(14), Fixed32::zero()};
        st.items[0] = ItemState{};
        st.items[0].kind = ItemKind::DataCrate;
        st.items[0].phase = ItemPhase::Held;
        st.items[0].owner = 0;
        st.items[0].aux = 14u;
        st.fighters[0].held_item = 0;
        st.fighters[0].weapon_holstered = static_cast<uint8_t>(ItemKind::ArcBlaster);

        FrameInputs sp{};
        sp.players[0].buttons = InputButton::Special;
        step_frame(st, sp, rules);
        for (int f = 0; f < 10; ++f) {
            step_frame(st, FrameInputs{}, rules);
        }
        EXPECT_EQ(st.fighters[0].weapon_holstered, static_cast<uint8_t>(0u));
        EXPECT_EQ(st.items[1].kind, ItemKind::ArcBlaster);
        EXPECT_EQ(st.items[1].phase, ItemPhase::Thrown);
        EXPECT_EQ(st.items[1].aux, static_cast<uint16_t>(item_initial_aux(ItemKind::ArcBlaster) / 2u));
        EXPECT_TRUE((st.items[1].flags & kItemFlagPocketBoosted) != 0u);
    }

    // 4. Fix Round 1: pocket-boosted thrown PrismBlade & ArcBlaster apply 1.5x dmg & 1.35x kb_base
    //    BEFORE clearing kItemFlagPocketBoosted on the dropped weapon!
    {
        auto verify_boosted_weapon = [&](ItemKind kind, uint16_t aux,
                                         Fixed32 base_dmg, Fixed32 base_kb_base, Fixed32 kb_scaling) {
            GameState st = init_game_state(8033u + static_cast<uint32_t>(kind), 2u, roster, 3u,
                                           StageId::FinalGrid, rules, false, ItemsMode::Off, false);
            st.fighters[0].pos = Vec2{Fixed32::from_int(-2), Fixed32::zero()};
            st.fighters[1].pos = Vec2{Fixed32::from_int(0), Fixed32::zero()};
            st.items[0] = ItemState{};
            st.items[0].kind = kind;
            st.items[0].phase = ItemPhase::Thrown;
            st.items[0].owner = 0;
            st.items[0].facing = 1;
            st.items[0].aux = aux;
            st.items[0].flags = kItemFlagPocketBoosted;
            st.items[0].pos = Vec2{Fixed32::from_int(0), Fixed32::from_ratio(95, 100)};
            st.items[0].vel = Vec2{Fixed32::from_ratio(98, 100), Fixed32::zero()};
            st.items[0].timer = 120u;

            step_combat(st, rules);

            const Fixed32 exp_dmg = scale_fixed_pct(base_dmg, 150);
            const Fixed32 exp_kb_base = scale_fixed_pct(base_kb_base, 135);
            const Fixed32 def_w = rules.character(CharacterId::Base).weight_factor;
            const Fixed32 unboosted_kb = compute_knockback(
                exp_dmg, exp_dmg, def_w, kb_scaling, base_kb_base, Fixed32::one());
            const Fixed32 boosted_kb = compute_knockback(
                exp_dmg, exp_dmg, def_w, kb_scaling, exp_kb_base, Fixed32::one());

            EXPECT_EQ(st.fighters[1].damage, exp_dmg);
            const Fixed32 actual_vel = st.fighters[1].knockback_vel.length();
            const Fixed32 unboosted_vel = unboosted_kb * rules.physics.kb_to_vel_scale;
            const Fixed32 boosted_vel = boosted_kb * rules.physics.kb_to_vel_scale;
            EXPECT_TRUE(actual_vel > unboosted_vel + Fixed32::from_ratio(1, 100));
            EXPECT_TRUE(abs(actual_vel - boosted_vel) <= Fixed32::from_ratio(1, 100));
            EXPECT_EQ(st.items[0].phase, ItemPhase::Falling);
            EXPECT_TRUE((st.items[0].flags & kItemFlagPocketBoosted) == 0u);
        };
        verify_boosted_weapon(ItemKind::PrismBlade, 6u,
                              Fixed32::from_int(13), Fixed32::from_int(30), Fixed32::from_ratio(88, 100));
        verify_boosted_weapon(ItemKind::ArcBlaster, 5u,
                              Fixed32::from_int(9), Fixed32::from_int(22), Fixed32::from_ratio(72, 100));
    }
}

EDGECASE_TEST(CivicDroneRocketTapRideBailAndMaxOneCap) {
    const SimRules& rules = default_rules();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Civic, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };

    // 1. Tap Side-B fires solo unmounted rocket (10% dmg); second press while active dry-fires (max 1 cap)!
    {
        GameState st = init_game_state(8040u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        st.fighters[0].pos = Vec2{Fixed32::from_int(-6), Fixed32::zero()};
        st.fighters[0].facing = 1;
        st.fighters[1].pos = Vec2{Fixed32::from_int(8), Fixed32::zero()};

        FrameInputs side{};
        side.players[0].stick_x = 127;
        side.players[0].buttons = InputButton::Special;
        step_frame(st, side, rules);
        for (int f = 0; f < 16; ++f) {
            step_frame(st, FrameInputs{}, rules);
        }
        EXPECT_EQ(st.projectiles[0].active, static_cast<uint8_t>(1u));
        EXPECT_EQ(st.projectiles[0].move_id, kProjMoveIdDroneRocket);
        EXPECT_TRUE(!proj_rocket_is_ridden(st.projectiles[0]));
        HitboxDef hb{};
        EXPECT_TRUE(resolve_projectile_hitbox(st.projectiles[0], rules, hb));
        EXPECT_EQ(hb.damage, Fixed32::from_int(10));

        // Wait until Civic exits SideSpecial and press SideSpecial again while rocket still flying
        for (int f = 0; f < 22; ++f) {
            step_frame(st, FrameInputs{}, rules);
        }
        step_frame(st, side, rules);
        int active_rockets = 0;
        for (int f = 0; f < 20; ++f) {
            step_frame(st, FrameInputs{}, rules);
            active_rockets = 0;
            for (const ProjectileState& pr : st.projectiles) {
                if (pr.active != 0u && pr.move_id == kProjMoveIdDroneRocket) {
                    ++active_rockets;
                }
            }
            EXPECT_TRUE(active_rockets <= 1);
        }
    }

    // 2. Hold Side-B mounts Civic onto rocket (14% dmg), Jump bails upward leaving unmanned rocket cruising!
    {
        GameState st = init_game_state(8041u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        st.fighters[0].pos = Vec2{Fixed32::from_int(-6), Fixed32::zero()};
        st.fighters[0].facing = 1;
        st.fighters[1].pos = Vec2{Fixed32::from_int(8), Fixed32::zero()};

        FrameInputs hold_side{};
        hold_side.players[0].stick_x = 127;
        hold_side.players[0].buttons = InputButton::Special;
        for (int f = 0; f < 16; ++f) {
            step_frame(st, hold_side, rules);
        }
        EXPECT_EQ(st.fighters[0].special_phase, static_cast<uint8_t>(1u));
        EXPECT_TRUE(proj_rocket_is_ridden(st.projectiles[0]));
        HitboxDef hb{};
        EXPECT_TRUE(resolve_projectile_hitbox(st.projectiles[0], rules, hb));
        EXPECT_EQ(hb.damage, Fixed32::from_int(14));
        const Fixed32 start_x = st.fighters[0].pos.x;
        for (int f = 0; f < 6; ++f) {
            step_frame(st, FrameInputs{}, rules);
        }
        EXPECT_TRUE(st.fighters[0].pos.x > start_x + Fixed32::from_ratio(80, 100));

        // Bail with Jump
        FrameInputs bail{};
        bail.players[0].buttons = InputButton::Jump;
        step_frame(st, bail, rules);
        EXPECT_EQ(st.fighters[0].action_state, ActionState::Jump);
        EXPECT_TRUE(st.fighters[0].vel.y > Fixed32::from_ratio(30, 100));
        EXPECT_EQ(st.projectiles[0].active, static_cast<uint8_t>(1u));
        EXPECT_TRUE(!proj_rocket_is_ridden(st.projectiles[0]));
    }
}

EDGECASE_TEST(CivicBalloonLiftSteeringPoppableBalloonsAndTimeout) {
    const SimRules& rules = default_rules();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Civic, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };

    // 1. Up-B inflates 2 balloons at frame 8, steers upward/horizontally, and times out into helpless Fall!
    {
        GameState st = init_game_state(8050u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        st.fighters[0].pos = Vec2{Fixed32::from_int(-28), Fixed32::from_int(-2)};
        st.fighters[0].grounded = 0u;
        st.fighters[0].action_state = ActionState::Fall;
        st.fighters[0].facing = 1;
        st.fighters[1].pos = Vec2{Fixed32::from_int(4), Fixed32::zero()};

        FrameInputs up_b{};
        up_b.players[0].stick_y = 127;
        up_b.players[0].buttons = InputButton::Special;
        step_frame(st, up_b, rules);
        FrameInputs steer{};
        steer.players[0].stick_x = 127;
        steer.players[0].stick_y = 127;
        for (int f = 0; f < 10; ++f) {
            step_frame(st, steer, rules);
        }
        EXPECT_EQ(st.fighters[0].special_phase, static_cast<uint8_t>(1u));
        EXPECT_EQ(st.fighters[0].special_aux, static_cast<uint8_t>(2u));
        const Fixed32 y_after_inflate = st.fighters[0].pos.y;
        const Fixed32 x_after_inflate = st.fighters[0].pos.x;
        for (int f = 0; f < 25; ++f) {
            step_frame(st, steer, rules);
        }
        EXPECT_TRUE(st.fighters[0].pos.y > y_after_inflate + Fixed32::from_int(2));
        EXPECT_TRUE(st.fighters[0].pos.x > x_after_inflate + Fixed32::from_int(2));

        // Neutral glide offstage until timeout (135f flight) -> helpless Fall!
        bool timed_out = false;
        for (int f = 0; f < 130; ++f) {
            step_frame(st, FrameInputs{}, rules);
            if (st.fighters[0].action_state == ActionState::Fall && st.fighters[0].helpless != 0u) {
                timed_out = true;
                break;
            }
        }
        EXPECT_TRUE(timed_out);
    }

    // 2. Popping upper balloon hurtbox twice (2 -> 1 -> 0) deals 0% dmg and sends Civic into helpless Fall!
    {
        GameState st = init_game_state(8051u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        st.fighters[0].pos = Vec2{Fixed32::from_int(-14), Fixed32::from_int(2)};
        st.fighters[0].grounded = 0u;
        st.fighters[0].action_state = ActionState::Attack;
        st.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::UpSpecial);
        st.fighters[0].special_phase = 1u;
        st.fighters[0].special_aux = 2u;
        st.fighters[0].state_frame = 20u;

        // First projectile hits upper balloon at y = 2 + 2.35 = 4.35
        st.projectiles[0].active = 1u;
        st.projectiles[0].owner = 1;
        st.projectiles[0].facing = -1;
        st.projectiles[0].move_id = static_cast<uint16_t>(MoveId::NeutralSpecialProjectile);
        st.projectiles[0].flags = make_proj_flags(CharacterId::Base, 0u);
        st.projectiles[0].pos = Vec2{Fixed32::from_int(-14), Fixed32::from_ratio(435, 100)};
        st.projectiles[0].vel = Vec2::zero();
        st.projectiles[0].lifetime_frames = 30u;
        step_combat(st, rules);
        EXPECT_EQ(st.fighters[0].special_aux, static_cast<uint8_t>(1u));
        EXPECT_EQ(st.fighters[0].damage, Fixed32::zero());
        EXPECT_EQ(st.fighters[0].action_state, ActionState::Attack);
        EXPECT_EQ(st.projectiles[0].active, static_cast<uint8_t>(0u));

        // Second projectile pops last balloon -> instant helpless Fall!
        st.fighters[0].hitlag_frames = 0u;
        st.projectiles[1].active = 1u;
        st.projectiles[1].owner = 1;
        st.projectiles[1].facing = -1;
        st.projectiles[1].move_id = static_cast<uint16_t>(MoveId::NeutralSpecialProjectile);
        st.projectiles[1].flags = make_proj_flags(CharacterId::Base, 0u);
        st.projectiles[1].pos = Vec2{Fixed32::from_int(-14), Fixed32::from_ratio(435, 100)};
        st.projectiles[1].vel = Vec2::zero();
        st.projectiles[1].lifetime_frames = 30u;
        step_combat(st, rules);
        EXPECT_EQ(st.fighters[0].special_aux, static_cast<uint8_t>(0u));
        EXPECT_EQ(st.fighters[0].damage, Fixed32::zero());
        EXPECT_EQ(st.fighters[0].action_state, ActionState::Fall);
        EXPECT_EQ(st.fighters[0].helpless, static_cast<uint8_t>(1u));
    }
}

EDGECASE_TEST(CivicHoloTreeThreeStagePlantWaterChipAndMultiTargetTimber) {
    const SimRules& rules = default_rules();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Civic, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };

    GameState st = init_game_state(8060u, 3u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
    st.fighters[0].pos = Vec2{Fixed32::from_int(-4), Fixed32::zero()};
    st.fighters[0].facing = 1;
    st.fighters[1].pos = Vec2{Fixed32::from_ratio(-285, 100), Fixed32::zero()};  // right over seed!
    st.fighters[1].facing = -1;
    st.fighters[2].pos = Vec2{Fixed32::from_int(8), Fixed32::zero()};

    // Stage 0: Plant seed
    FrameInputs down_b{};
    down_b.players[0].stick_y = -127;
    down_b.players[0].buttons = InputButton::Special;
    step_frame(st, down_b, rules);
    for (int f = 0; f < 30; ++f) {
        step_frame(st, FrameInputs{}, rules);
    }
    EXPECT_EQ(st.projectiles[0].active, static_cast<uint8_t>(1u));
    EXPECT_EQ(st.projectiles[0].move_id, kProjMoveIdHoloTreeSeed);

    // Stage 1: Water/Charge Spray sprouts seed -> 15% sprout pop-up on P1 (no double hit!)
    step_frame(st, down_b, rules);
    bool sprouted = false;
    for (int f = 0; f < 32; ++f) {
        step_frame(st, FrameInputs{}, rules);
        if (st.projectiles[0].move_id == kProjMoveIdHoloTree) {
            sprouted = true;
        }
    }
    EXPECT_TRUE(sprouted);
    EXPECT_EQ(st.fighters[1].damage, Fixed32::from_int(15));

    // Place P1 & P2 in front of tree to verify multi-target TIMBER! crush (24% each, zero double hit!)
    st.fighters[1].action_state = ActionState::Idle;
    st.fighters[1].hitstun_frames = 0u;
    st.fighters[1].hitlag_frames = 0u;
    st.fighters[1].damage = Fixed32::zero();
    st.fighters[1].knockback_vel = Vec2::zero();
    st.fighters[1].vel = Vec2::zero();
    st.fighters[1].grounded = 1u;
    st.fighters[1].pos = Vec2{st.projectiles[0].pos.x + Fixed32::from_ratio(160, 100), Fixed32::zero()};

    st.fighters[2].pos = Vec2{st.projectiles[0].pos.x + Fixed32::from_ratio(280, 100), Fixed32::zero()};
    st.fighters[2].damage = Fixed32::zero();

    // Stage 2, Chop 1: chips tree
    step_frame(st, down_b, rules);
    for (int f = 0; f < 30; ++f) {
        step_frame(st, FrameInputs{}, rules);
    }
    EXPECT_EQ(st.projectiles[0].move_id, kProjMoveIdHoloTree);
    EXPECT_TRUE(proj_tree_is_chipped(st.projectiles[0]));

    // Stage 2, Chop 2: fells tree into HoloTreeFall -> hits BOTH P1 & P2 for exactly 24% each!
    step_frame(st, down_b, rules);
    bool fell = false;
    for (int f = 0; f < 30; ++f) {
        step_frame(st, FrameInputs{}, rules);
        if (st.projectiles[0].move_id == kProjMoveIdHoloTreeFall) {
            fell = true;
        }
    }
    EXPECT_TRUE(fell);
    EXPECT_EQ(st.fighters[1].damage, Fixed32::from_int(24));
    EXPECT_EQ(st.fighters[2].damage, Fixed32::from_int(24));

    // Stage 1 water spray sprouts a seed positioned -0.15u slightly behind Civic's feet
    {
        GameState wst = init_game_state(8061u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        wst.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        wst.fighters[0].facing = 1;
        wst.fighters[1].pos = Vec2{Fixed32::from_int(8), Fixed32::zero()};
        wst.projectiles[0].active = 1u;
        wst.projectiles[0].owner = 0;
        wst.projectiles[0].facing = 1;
        wst.projectiles[0].move_id = kProjMoveIdHoloTreeSeed;
        wst.projectiles[0].flags = make_proj_flags(CharacterId::Civic, 0u);
        wst.projectiles[0].pos = Vec2{Fixed32::from_ratio(-15, 100), Fixed32::zero()};
        wst.projectiles[0].vel = Vec2::zero();
        wst.projectiles[0].lifetime_frames = 720u;

        step_frame(wst, down_b, rules);
        bool sprouted_behind = false;
        for (int f = 0; f < 32; ++f) {
            step_frame(wst, FrameInputs{}, rules);
            if (wst.projectiles[0].move_id == kProjMoveIdHoloTree) {
                sprouted_behind = true;
                break;
            }
        }
        EXPECT_TRUE(sprouted_behind);
    }
}

EDGECASE_TEST(CrossCharacterCountersSafeAgainstHoloTreeAndRiddenDroneRocket) {
    const SimRules& rules = default_rules();

    // 1. Blitz Reflector & Zephyr InhaleCopy must NOT reflect/swallow HoloTree or ridden DroneRocket!
    {
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Blitz, CharacterId::Zephyr, CharacterId::Civic,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(8070u, 3u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        // Position Blitz (x=1.15) and Zephyr (x=-1.00) so the ridden rocket at x=0 is inside BOTH
        // Blitz's Reflector radius (0.95+0.46=1.41) and Zephyr's swallow mouth cone (-0.30, r=1.05),
        // without overlapping either fighter's body hurtbox (<=0.72)!
        st.fighters[0].pos = Vec2{Fixed32::from_ratio(115, 100), Fixed32::zero()};
        st.fighters[0].special_flags = kSpecialFlagReflector;
        st.fighters[1].pos = Vec2{Fixed32::from_int(-1), Fixed32::zero()};
        st.fighters[1].facing = 1;
        st.fighters[1].action_state = ActionState::Attack;
        st.fighters[1].active_move_id = static_cast<uint16_t>(MoveId::NeutralSpecial);
        st.fighters[1].special_phase = 0u;
        st.fighters[1].state_frame = 10u;
        st.fighters[2].pos = Vec2{Fixed32::from_int(0), Fixed32::from_ratio(35, 100)};
        st.fighters[2].facing = 1;
        st.fighters[2].action_state = ActionState::Attack;
        st.fighters[2].active_move_id = static_cast<uint16_t>(MoveId::SideSpecial);
        st.fighters[2].special_phase = 1u;

        // Ridden DroneRocket owned by P2
        st.projectiles[0].active = 1u;
        st.projectiles[0].owner = 2;
        st.projectiles[0].facing = 1;
        st.projectiles[0].move_id = kProjMoveIdDroneRocket;
        st.projectiles[0].flags = make_proj_flags(CharacterId::Civic, kProjFlagRocketRidden);
        st.projectiles[0].pos = Vec2{Fixed32::from_int(0), Fixed32::from_ratio(90, 100)};
        st.projectiles[0].vel = Vec2{Fixed32::from_ratio(30, 100), Fixed32::zero()};
        st.projectiles[0].lifetime_frames = 80u;

        // Falling HoloTreeFall owned by P2
        st.projectiles[1].active = 1u;
        st.projectiles[1].owner = 2;
        st.projectiles[1].facing = 1;
        st.projectiles[1].move_id = kProjMoveIdHoloTreeFall;
        st.projectiles[1].flags = make_proj_flags(CharacterId::Civic, 0u);
        st.projectiles[1].pos = Vec2{Fixed32::from_ratio(-180, 100), Fixed32::zero()};
        st.projectiles[1].vel = Vec2::zero();
        st.projectiles[1].lifetime_frames = 12u;

        // Passive HoloTreeSeed owned by P2 beside a live PulseMine
        st.projectiles[2].active = 1u;
        st.projectiles[2].owner = 2;
        st.projectiles[2].facing = 1;
        st.projectiles[2].move_id = kProjMoveIdHoloTreeSeed;
        st.projectiles[2].flags = make_proj_flags(CharacterId::Civic, 0u);
        st.projectiles[2].pos = Vec2{Fixed32::from_int(4), Fixed32::zero()};
        st.projectiles[2].vel = Vec2::zero();
        st.projectiles[2].lifetime_frames = 600u;

        st.items[0] = ItemState{};
        st.items[0].kind = ItemKind::PulseMine;
        st.items[0].phase = ItemPhase::Armed;
        st.items[0].flags = kItemFlagArmedLive;
        st.items[0].timer = 600u;
        st.items[0].pos = Vec2{Fixed32::from_int(4), Fixed32::zero()};

        // Run step_combat: ridden rocket MUST stay owner=2 and NOT reflected/swallowed!
        // Falling tree MUST stay kProjMoveIdHoloTreeFall, owner=2!
        // PulseMine next to passive HoloTreeSeed MUST stay Armed!
        step_combat(st, rules);
        EXPECT_EQ(st.projectiles[0].owner, static_cast<int8_t>(2));
        EXPECT_TRUE(!proj_is_reflected(st.projectiles[0]));
        EXPECT_EQ(st.projectiles[0].move_id, kProjMoveIdDroneRocket);
        EXPECT_EQ(st.projectiles[1].owner, static_cast<int8_t>(2));
        EXPECT_EQ(st.projectiles[1].move_id, kProjMoveIdHoloTreeFall);
        EXPECT_EQ(st.items[0].phase, ItemPhase::Armed);
    }

    // 2. If Civic is hitstunned while riding DroneRocket, kProjFlagRocketRidden detaches cleanly!
    {
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Civic, CharacterId::Base, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(8071u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_int(2)};
        st.fighters[0].action_state = ActionState::Hitstun;
        st.fighters[0].hitstun_frames = 20u;
        st.projectiles[0].active = 1u;
        st.projectiles[0].owner = 0;
        st.projectiles[0].facing = 1;
        st.projectiles[0].move_id = kProjMoveIdDroneRocket;
        st.projectiles[0].flags = make_proj_flags(CharacterId::Civic, kProjFlagRocketRidden);
        st.projectiles[0].pos = Vec2{Fixed32::zero(), Fixed32::from_ratio(255, 100)};
        st.projectiles[0].vel = Vec2{Fixed32::from_ratio(30, 100), Fixed32::zero()};
        st.projectiles[0].lifetime_frames = 60u;

        step_frame(st, FrameInputs{}, rules);
        EXPECT_EQ(st.projectiles[0].active, static_cast<uint8_t>(1u));
        EXPECT_TRUE(!proj_rocket_is_ridden(st.projectiles[0]));
    }

    // 3. Fix Round 1: non-sprout HoloTree spares adjacent PulseMine, while HoloTreeFall (TIMBER!)
    //    breaks/detonates DataCrate & PulseMine AND still hits fighters without consuming the tree!
    {
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Civic, CharacterId::Base, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(8072u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        st.fighters[0].pos = Vec2{Fixed32::from_int(-6), Fixed32::zero()};
        st.fighters[1].pos = Vec2{Fixed32::from_ratio(220, 100), Fixed32::zero()};

        // Non-sprout grown HoloTree (lifetime=600) next to armed PulseMine -> PulseMine stays Armed!
        st.projectiles[0].active = 1u;
        st.projectiles[0].owner = 0;
        st.projectiles[0].facing = 1;
        st.projectiles[0].move_id = kProjMoveIdHoloTree;
        st.projectiles[0].flags = make_proj_flags(CharacterId::Civic, 0u);
        st.projectiles[0].pos = Vec2{Fixed32::from_int(0), Fixed32::zero()};
        st.projectiles[0].vel = Vec2::zero();
        st.projectiles[0].lifetime_frames = 600u;

        st.items[0] = ItemState{};
        st.items[0].kind = ItemKind::PulseMine;
        st.items[0].phase = ItemPhase::Armed;
        st.items[0].flags = kItemFlagArmedLive;
        st.items[0].timer = 600u;
        st.items[0].pos = Vec2{Fixed32::from_int(0), Fixed32::zero()};

        st.items[1] = ItemState{};
        st.items[1].kind = ItemKind::DataCrate;
        st.items[1].phase = ItemPhase::Grounded;
        st.items[1].aux = 14u;
        st.items[1].timer = 600u;
        st.items[1].pos = Vec2{Fixed32::from_ratio(210, 100), Fixed32::zero()};

        step_combat(st, rules);
        EXPECT_EQ(st.items[0].phase, ItemPhase::Armed);
        EXPECT_EQ(st.items[1].phase, ItemPhase::Grounded);

        // Now transform tree into HoloTreeFall (lifetime=12 -> sweep_x = 2.22, r = 0.90)
        // Put PulseMine at x=1.90, DataCrate at x=2.10, P1 at x=2.20 -> ALL triggered/hit, tree NOT consumed!
        st.projectiles[0].move_id = kProjMoveIdHoloTreeFall;
        st.projectiles[0].lifetime_frames = 12u;
        st.items[0].pos = Vec2{Fixed32::from_ratio(190, 100), Fixed32::zero()};

        step_combat(st, rules);
        EXPECT_EQ(st.items[0].phase, ItemPhase::Exploding);
        EXPECT_EQ(st.items[1].phase, ItemPhase::Exploding);
        EXPECT_EQ(st.fighters[1].damage, Fixed32::from_int(24));
        EXPECT_EQ(st.projectiles[0].active, static_cast<uint8_t>(1u));
        EXPECT_EQ(st.projectiles[0].move_id, kProjMoveIdHoloTreeFall);
    }
}

EDGECASE_TEST(FluxoPhaseShiftCooldownAirJumpClampAndKoAutoSwitchJumps) {
    const SimRules& rules = default_rules();

    // 1. Grounded PhaseShift: invuln frames 1..11, morphs on frame 8 -> Bio (cd = 45), exits frame 20.
    {
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Fluxo, CharacterId::Base, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(9001u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        st.fighters[0].pos = Vec2{Fixed32::from_int(-2), Fixed32::zero()};
        st.fighters[0].facing = 1;
        st.fighters[1].pos = Vec2{Fixed32::from_int(8), Fixed32::zero()};
        EXPECT_EQ(fluxo_form(st.fighters[0]), kFluxoFormHydro);
        EXPECT_EQ(fluxo_swap_cd(st.fighters[0]), static_cast<uint8_t>(0u));
        EXPECT_EQ(effective_character_def(st.fighters[0], rules).ecb_height, Fixed32::from_ratio(155, 100));

        FrameInputs down_b{};
        down_b.players[0].buttons = InputButton::Special;
        down_b.players[0].stick_y = -127;
        step_frame(st, down_b, rules);
        EXPECT_EQ(st.fighters[0].action_state, ActionState::Attack);

        bool saw_burst = false;
        bool invuln_ok = true;
        for (int f = 1; f <= 20; ++f) {
            step_frame(st, FrameInputs{}, rules);
            if (f >= 1 && f <= 11 && st.fighters[0].invuln_frames == 0u) {
                invuln_ok = false;
            }
            if (f == 7) {
                EXPECT_EQ(fluxo_form(st.fighters[0]), kFluxoFormHydro);
            }
            if (f == 8) {
                EXPECT_EQ(fluxo_form(st.fighters[0]), kFluxoFormBio);
                EXPECT_EQ(fluxo_swap_cd(st.fighters[0]), kFluxoSwapCooldownTicks);
                EXPECT_EQ(st.fighters[0].special_phase, static_cast<uint8_t>(1u));
                saw_burst = (st.fighters[0].special_flags & kSpecialFlagSpecialBurst) != 0u;
                EXPECT_EQ(effective_character_def(st.fighters[0], rules).ecb_height, Fixed32::from_ratio(176, 100));
            }
        }
        EXPECT_TRUE(invuln_ok);
        EXPECT_TRUE(saw_burst);
        EXPECT_EQ(st.fighters[0].action_state, ActionState::Idle);

        // Cooldown dry-fizzle (10f, no invuln, no morph).
        EXPECT_TRUE(fluxo_swap_cd(st.fighters[0]) > 0u);
        const uint8_t cd_before = fluxo_swap_cd(st.fighters[0]);
        step_frame(st, down_b, rules);
        EXPECT_EQ(st.fighters[0].action_state, ActionState::Attack);
        for (int f = 1; f <= 10; ++f) {
            step_frame(st, FrameInputs{}, rules);
            if (f < 10) {
                EXPECT_EQ(st.fighters[0].special_phase, static_cast<uint8_t>(2u));
                EXPECT_EQ(st.fighters[0].invuln_frames, static_cast<uint16_t>(0u));
            }
        }
        EXPECT_EQ(fluxo_form(st.fighters[0]), kFluxoFormBio);
        EXPECT_EQ(st.fighters[0].action_state, ActionState::Idle);
        EXPECT_TRUE(fluxo_swap_cd(st.fighters[0]) < cd_before);

        // Swap cooldown ticks every 2nd sim frame even during Hitlag / Hitstun.
        st.fighters[0].weapon_holstered = make_fluxo_state(kFluxoFormBio, 20u);
        st.fighters[0].action_state = ActionState::Hitlag;
        st.fighters[0].hitlag_frames = 10u;
        const uint8_t cd_hl_start = fluxo_swap_cd(st.fighters[0]);
        for (int f = 0; f < 10; ++f) {
            step_frame(st, FrameInputs{}, rules);
        }
        EXPECT_EQ(fluxo_swap_cd(st.fighters[0]), static_cast<uint8_t>(cd_hl_start - 5u));
    }

    // 2. Respawn invuln (120u) is never overwritten by shorter PhaseShift invuln.
    {
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Fluxo, CharacterId::Base, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(9002u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        st.fighters[0].invuln_frames = 120u;
        FrameInputs down_b{};
        down_b.players[0].buttons = InputButton::Special;
        down_b.players[0].stick_y = -127;
        step_frame(st, down_b, rules);
        for (int f = 0; f < 8; ++f) {
            step_frame(st, FrameInputs{}, rules);
        }
        EXPECT_TRUE(st.fighters[0].invuln_frames > 100u);
    }

    // 3. Custom slot with PhaseShift dry-fizzles (10f) without morphing.
    {
        SimRules custom_rules = default_rules();
        custom_rules.characters[static_cast<std::size_t>(CharacterId::Custom1)]
            .moves[static_cast<std::size_t>(MoveId::DownSpecial)]
            .special_behavior = SpecialBehavior::PhaseShift;
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Custom1, CharacterId::Base, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(9003u, 2u, roster, 3u, StageId::FinalGrid, custom_rules, false, ItemsMode::Off, false);
        FrameInputs down_b{};
        down_b.players[0].buttons = InputButton::Special;
        down_b.players[0].stick_y = -127;
        step_frame(st, down_b, custom_rules);
        for (int f = 1; f <= 10; ++f) {
            step_frame(st, FrameInputs{}, custom_rules);
            if (f < 10) {
                EXPECT_EQ(st.fighters[0].special_phase, static_cast<uint8_t>(2u));
            }
        }
        EXPECT_EQ(st.fighters[0].weapon_holstered, static_cast<uint8_t>(0u));
        EXPECT_EQ(st.fighters[0].action_state, ActionState::Idle);
    }

    // 4. Airborne jump anti-exploit: Bio(0)->Pyro stays 0; Pyro(2)->Hydro clamps to 1.
    {
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Fluxo, CharacterId::Base, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(9004u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_int(6)};
        st.fighters[0].grounded = 0u;
        st.fighters[0].action_state = ActionState::Fall;
        st.fighters[0].weapon_holstered = make_fluxo_state(kFluxoFormBio, 0u);
        st.fighters[0].jumps_remaining = 0u;
        FrameInputs down_b{};
        down_b.players[0].buttons = InputButton::Special;
        down_b.players[0].stick_y = -127;
        step_frame(st, down_b, rules);
        for (int f = 0; f < 8; ++f) {
            step_frame(st, FrameInputs{}, rules);
        }
        EXPECT_EQ(fluxo_form(st.fighters[0]), kFluxoFormPyro);
        EXPECT_EQ(st.fighters[0].jumps_remaining, static_cast<uint8_t>(0u));

        // Pyro airborne with 2 jumps -> Hydro clamps to min(2, 2 - 1) = 1.
        GameState st2 = init_game_state(9005u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        st2.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_int(6)};
        st2.fighters[0].grounded = 0u;
        st2.fighters[0].action_state = ActionState::Fall;
        st2.fighters[0].weapon_holstered = make_fluxo_state(kFluxoFormPyro, 0u);
        st2.fighters[0].jumps_remaining = 2u;
        step_frame(st2, down_b, rules);
        for (int f = 0; f < 8; ++f) {
            step_frame(st2, FrameInputs{}, rules);
        }
        EXPECT_EQ(fluxo_form(st2.fighters[0]), kFluxoFormHydro);
        EXPECT_EQ(st2.fighters[0].jumps_remaining, static_cast<uint8_t>(1u));
    }

    // 5. Auto-switch on KO: Hydro->Bio(2j), Bio->Pyro(3j!), Pyro->Hydro(2j) with cd cleared to 0.
    {
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Fluxo, CharacterId::Base, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        const std::array<uint8_t, 3> expect_form = {kFluxoFormBio, kFluxoFormPyro, kFluxoFormHydro};
        const std::array<uint8_t, 3> expect_jumps = {2u, 3u, 2u};
        GameState st = init_game_state(9006u, 2u, roster, 5u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        for (std::size_t cycle = 0u; cycle < 3u; ++cycle) {
            st.fighters[0].weapon_holstered = make_fluxo_state(static_cast<uint8_t>(cycle), 40u);
            st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_int(-40)};
            st.fighters[0].action_state = ActionState::Fall;
            step_blast_zones(st, rules);
            EXPECT_EQ(fluxo_form(st.fighters[0]), expect_form[cycle]);
            EXPECT_EQ(fluxo_swap_cd(st.fighters[0]), static_cast<uint8_t>(0u));
            EXPECT_EQ(st.fighters[0].jumps_remaining, expect_jumps[cycle]);
        }
    }
}

EDGECASE_TEST(FluxoHydroStanceStreamSlideAndSpiral) {
    const SimRules& rules = default_rules();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Fluxo, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };

    // 1. HydroStream tap (6%, uncharged, speed 0.55) vs charged (10%, kProjFlagHydroCharged, speed 0.72).
    {
        GameState tap = init_game_state(9010u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        tap.fighters[0].pos = Vec2{Fixed32::from_int(-3), Fixed32::zero()};
        tap.fighters[0].facing = 1;
        tap.fighters[1].pos = Vec2{Fixed32::from_int(0), Fixed32::zero()};
        FrameInputs b_tap{};
        b_tap.players[0].buttons = InputButton::Special;
        step_frame(tap, b_tap, rules);
        step_frame(tap, FrameInputs{}, rules);
        bool saw_tap = false;
        Fixed32 tap_vx = Fixed32::zero();
        for (int f = 0; f < 25; ++f) {
            for (const ProjectileState& p : tap.projectiles) {
                if (p.active != 0u && p.move_id == kProjMoveIdHydroStream) {
                    saw_tap = true;
                    EXPECT_TRUE(!proj_hydro_is_charged(p));
                    tap_vx = p.vel.x;
                }
            }
            step_frame(tap, FrameInputs{}, rules);
        }
        EXPECT_TRUE(saw_tap);
        EXPECT_EQ(tap_vx, Fixed32::from_ratio(55, 100));
        EXPECT_EQ(tap.fighters[1].damage, Fixed32::from_int(6));

        GameState chg = init_game_state(9011u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        chg.fighters[0].pos = Vec2{Fixed32::from_int(-3), Fixed32::zero()};
        chg.fighters[0].facing = 1;
        chg.fighters[1].pos = Vec2{Fixed32::from_int(0), Fixed32::zero()};
        for (int f = 0; f < 30; ++f) {
            step_frame(chg, b_tap, rules);
        }
        step_frame(chg, FrameInputs{}, rules);
        bool saw_chg = false;
        Fixed32 chg_vx = Fixed32::zero();
        for (int f = 0; f < 25; ++f) {
            for (const ProjectileState& p : chg.projectiles) {
                if (p.active != 0u && p.move_id == kProjMoveIdHydroStream) {
                    saw_chg = true;
                    EXPECT_TRUE(proj_hydro_is_charged(p));
                    chg_vx = p.vel.x;
                }
            }
            step_frame(chg, FrameInputs{}, rules);
        }
        EXPECT_TRUE(saw_chg);
        EXPECT_EQ(chg_vx, Fixed32::from_ratio(72, 100));
        EXPECT_EQ(chg.fighters[1].damage, Fixed32::from_int(10));
        EXPECT_TRUE(chg.fighters[1].pos.x > tap.fighters[1].pos.x);
    }

    // 2. HydroSlide: 9% damage, records kProjMoveIdHydroSlide, jump-cancelable on hit into ActionState::Jump!
    {
        GameState st = init_game_state(9012u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        st.fighters[0].pos = Vec2{Fixed32::from_int(-2), Fixed32::zero()};
        st.fighters[0].facing = 1;
        st.fighters[1].pos = Vec2{Fixed32::from_ratio(-20, 100), Fixed32::zero()};
        FrameInputs side_b{};
        side_b.players[0].buttons = InputButton::Special;
        side_b.players[0].stick_x = 127;
        step_frame(st, side_b, rules);
        bool hit_registered = false;
        bool jump_cancelled = false;
        for (int f = 0; f < 26; ++f) {
            FrameInputs in{};
            if (hit_registered && !jump_cancelled && st.fighters[0].hitlag_frames == 0u) {
                in.players[0].buttons = InputButton::Jump;
            }
            step_frame(st, in, rules);
            if (!hit_registered && st.fighters[1].damage > Fixed32::zero()) {
                hit_registered = true;
                EXPECT_EQ(st.fighters[1].damage, Fixed32::from_int(9));
                EXPECT_EQ(st.fighters[1].last_hit_move_id, kProjMoveIdHydroSlide);
            } else if (hit_registered && st.fighters[0].action_state == ActionState::Jump) {
                jump_cancelled = true;
                break;
            }
        }
        EXPECT_TRUE(hit_registered);
        EXPECT_TRUE(jump_cancelled);
    }

    // 3. HydroSpiral: multi-hit rise recording kProjMoveIdHydroSpiral, exits frame 32 into helpless Fall.
    {
        GameState st = init_game_state(9013u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        st.fighters[0].facing = 1;
        st.fighters[1].pos = Vec2{Fixed32::from_ratio(40, 100), Fixed32::from_ratio(80, 100)};
        st.fighters[1].grounded = 0u;
        FrameInputs up_b{};
        up_b.players[0].buttons = InputButton::Special;
        up_b.players[0].stick_y = 127;
        step_frame(st, up_b, rules);
        bool became_helpless = false;
        for (int f = 0; f < 55; ++f) {
            step_frame(st, FrameInputs{}, rules);
            if (st.fighters[0].action_state == ActionState::Fall && st.fighters[0].helpless != 0u) {
                became_helpless = true;
                break;
            }
        }
        EXPECT_TRUE(st.fighters[1].damage >= Fixed32::from_int(6));
        EXPECT_EQ(st.fighters[1].last_hit_move_id, kProjMoveIdHydroSpiral);
        EXPECT_TRUE(became_helpless);
    }

    // 4. HydroStream special_charge clears immediately on melee hit and grab interrupt (Fluxo & Zephyr copy).
    {
        // 4a. Fluxo interrupted by enemy melee hit while charging HydroStream.
        GameState st = init_game_state(9014u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        st.fighters[0].facing = 1;
        st.fighters[1].pos = Vec2{Fixed32::from_ratio(90, 100), Fixed32::zero()};
        st.fighters[1].facing = -1;
        FrameInputs hold_b{};
        hold_b.players[0].buttons = InputButton::Special;
        for (int f = 0; f < 15; ++f) {
            step_frame(st, hold_b, rules);
        }
        EXPECT_TRUE(st.fighters[0].action_state == ActionState::Attack);
        EXPECT_TRUE(st.fighters[0].special_phase == 0u);
        EXPECT_TRUE(st.fighters[0].special_charge > 10u);
        FrameInputs hit_in = hold_b;
        hit_in.players[1].buttons = InputButton::Attack;
        bool got_hit = false;
        for (int f = 0; f < 16; ++f) {
            step_frame(st, hit_in, rules);
            hit_in.players[1].buttons = 0u;
            if (st.fighters[0].damage > Fixed32::zero()) {
                got_hit = true;
                EXPECT_EQ(st.fighters[0].special_charge, static_cast<uint8_t>(0u));
                break;
            }
        }
        EXPECT_TRUE(got_hit);
    }
    {
        // 4b. Fluxo interrupted by enemy grab while charging HydroStream.
        GameState st = init_game_state(9015u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        st.fighters[0].facing = 1;
        st.fighters[1].pos = Vec2{Fixed32::from_ratio(85, 100), Fixed32::zero()};
        st.fighters[1].facing = -1;
        FrameInputs hold_b{};
        hold_b.players[0].buttons = InputButton::Special;
        for (int f = 0; f < 15; ++f) {
            step_frame(st, hold_b, rules);
        }
        EXPECT_TRUE(st.fighters[0].action_state == ActionState::Attack);
        EXPECT_TRUE(st.fighters[0].special_phase == 0u);
        EXPECT_TRUE(st.fighters[0].special_charge > 10u);
        FrameInputs grab_in = hold_b;
        grab_in.players[1].buttons = InputButton::Grab;
        bool got_grabbed = false;
        for (int f = 0; f < 16; ++f) {
            step_frame(st, grab_in, rules);
            grab_in.players[1].buttons = 0u;
            if (st.fighters[0].action_state == ActionState::Grabbed) {
                got_grabbed = true;
                EXPECT_EQ(st.fighters[0].special_charge, static_cast<uint8_t>(0u));
                break;
            }
        }
        EXPECT_TRUE(got_grabbed);
    }
    {
        // 4c. Zephyr copying HydroStream interrupted by enemy melee hit clears special_charge.
        const std::array<CharacterId, kMaxPlayers> z_roster = {
            CharacterId::Zephyr, CharacterId::Base, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(9016u, 2u, z_roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        st.fighters[0].copied_character = static_cast<int8_t>(CharacterId::Fluxo);
        st.fighters[0].weapon_holstered = kFluxoFormHydro;
        st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        st.fighters[0].facing = 1;
        st.fighters[1].pos = Vec2{Fixed32::from_ratio(90, 100), Fixed32::zero()};
        st.fighters[1].facing = -1;
        FrameInputs hold_b{};
        hold_b.players[0].buttons = InputButton::Special;
        for (int f = 0; f < 15; ++f) {
            step_frame(st, hold_b, rules);
        }
        EXPECT_TRUE(st.fighters[0].action_state == ActionState::Attack);
        EXPECT_TRUE((st.fighters[0].special_flags & kSpecialFlagUsingCopy) != 0u);
        EXPECT_TRUE(st.fighters[0].special_phase == 0u);
        EXPECT_TRUE(st.fighters[0].special_charge > 10u);
        FrameInputs hit_in = hold_b;
        hit_in.players[1].buttons = InputButton::Attack;
        bool got_hit = false;
        for (int f = 0; f < 16; ++f) {
            step_frame(st, hit_in, rules);
            hit_in.players[1].buttons = 0u;
            if (st.fighters[0].damage > Fixed32::zero()) {
                got_hit = true;
                EXPECT_EQ(st.fighters[0].special_charge, static_cast<uint8_t>(0u));
                break;
            }
        }
        EXPECT_TRUE(got_hit);
    }
}

EDGECASE_TEST(FluxoBioStanceSolarBurstBioDiscMaxOneAndGrab) {
    const SimRules& rules = default_rules();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Fluxo, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };

    // 1. Bio form stats and extended whip grab outranges Hydro grab.
    {
        GameState hydro = init_game_state(9020u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        hydro.fighters[0].pos = Vec2{Fixed32::from_int(-2), Fixed32::zero()};
        hydro.fighters[0].facing = 1;
        hydro.fighters[1].pos = Vec2{Fixed32::from_ratio(-35, 100), Fixed32::zero()};
        GameState bio = hydro;
        bio.fighters[0].weapon_holstered = make_fluxo_state(kFluxoFormBio, 0u);
        EXPECT_EQ(effective_character_def(bio.fighters[0], rules).ecb_height, Fixed32::from_ratio(176, 100));
        EXPECT_EQ(effective_character_def(bio.fighters[0], rules).weight_factor, Fixed32::from_ratio(100, 100));

        FrameInputs grab{};
        grab.players[0].buttons = InputButton::Grab;
        step_frame(hydro, grab, rules);
        step_frame(bio, grab, rules);
        for (int f = 0; f < 16; ++f) {
            step_frame(hydro, FrameInputs{}, rules);
            step_frame(bio, FrameInputs{}, rules);
        }
        EXPECT_TRUE(hydro.fighters[0].action_state != ActionState::GrabHold);
        EXPECT_EQ(bio.fighters[0].action_state, ActionState::GrabHold);
    }

    // 2. SolarBurst launches upward-arcing projectile under gravity -0.022/f and hits for 12% upward.
    {
        GameState st = init_game_state(9021u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        st.fighters[0].weapon_holstered = make_fluxo_state(kFluxoFormBio, 0u);
        st.fighters[0].pos = Vec2{Fixed32::from_int(-2), Fixed32::zero()};
        st.fighters[0].facing = 1;
        st.fighters[1].pos = Vec2{Fixed32::from_ratio(50, 100), Fixed32::from_ratio(460, 100)};
        st.fighters[1].grounded = 0u;
        FrameInputs b{};
        b.players[0].buttons = InputButton::Special;
        step_frame(st, b, rules);
        bool saw_spawn = false;
        Fixed32 prev_vy = Fixed32::zero();
        bool saw_grav = false;
        for (int f = 0; f < 40; ++f) {
            step_frame(st, FrameInputs{}, rules);
            for (const ProjectileState& p : st.projectiles) {
                if (p.active != 0u && p.move_id == kProjMoveIdSolarBurst) {
                    if (!saw_spawn) {
                        saw_spawn = true;
                        prev_vy = p.vel.y;
                    } else if (p.vel.y == prev_vy - Fixed32::from_ratio(22, 1000)) {
                        saw_grav = true;
                    }
                }
            }
        }
        EXPECT_TRUE(saw_spawn);
        EXPECT_TRUE(saw_grav);
        EXPECT_EQ(st.fighters[1].damage, Fixed32::from_int(12));
    }

    // 3. BioDisc: max 1 active per owner; second Side-B dry-fizzles (special_phase == 2, 14f); hits for 9%.
    {
        GameState st = init_game_state(9022u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        st.fighters[0].weapon_holstered = make_fluxo_state(kFluxoFormBio, 0u);
        st.fighters[0].pos = Vec2{Fixed32::from_int(-4), Fixed32::zero()};
        st.fighters[0].facing = 1;
        st.fighters[1].pos = Vec2{Fixed32::from_int(8), Fixed32::zero()};
        FrameInputs side_b{};
        side_b.players[0].buttons = InputButton::Special;
        side_b.players[0].stick_x = 127;
        step_frame(st, side_b, rules);
        for (int f = 0; f < 29; ++f) {
            step_frame(st, FrameInputs{}, rules);
        }
        int disc_count = 0;
        for (const ProjectileState& p : st.projectiles) {
            if (p.active != 0u && p.move_id == kProjMoveIdBioDisc) {
                ++disc_count;
            }
        }
        EXPECT_EQ(disc_count, 1);

        // Press Side-B while first BioDisc is still active -> 14f dry-fizzle!
        step_frame(st, side_b, rules);
        step_frame(st, FrameInputs{}, rules);
        EXPECT_EQ(st.fighters[0].special_phase, static_cast<uint8_t>(2u));
        disc_count = 0;
        for (const ProjectileState& p : st.projectiles) {
            if (p.active != 0u && p.move_id == kProjMoveIdBioDisc) {
                ++disc_count;
            }
        }
        EXPECT_EQ(disc_count, 1);
        for (int f = 0; f < 25; ++f) {
            step_frame(st, FrameInputs{}, rules);
        }
        EXPECT_EQ(st.fighters[1].damage, Fixed32::from_int(9));
    }
}

EDGECASE_TEST(FluxoVineTetherLosHelplessAndFlareBlitzSingleRecoil) {
    const SimRules& rules = default_rules();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Fluxo, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };
    const StageDef& arena = rules.stage(StageId::Arena);

    // 1. VineTether clear LOS snaps to unoccupied Arena ledge on frame 10 with >=30f invuln and jumps restored.
    {
        GameState st = init_game_state(9030u, 2u, roster, 3u, StageId::Arena, rules, false, ItemsMode::Off, false);
        st.fighters[0].weapon_holstered = make_fluxo_state(kFluxoFormBio, 0u);
        st.fighters[0].pos = Vec2{arena.ledges[0].grab_pos.x - Fixed32::from_ratio(280, 100),
                                   arena.ledges[0].grab_pos.y - Fixed32::from_ratio(240, 100)};
        st.fighters[0].facing = 1;
        st.fighters[0].grounded = 0u;
        st.fighters[0].jumps_remaining = 0u;
        st.fighters[0].action_state = ActionState::Fall;
        FrameInputs up_b{};
        up_b.players[0].buttons = InputButton::Special;
        up_b.players[0].stick_y = 127;
        step_frame(st, up_b, rules);
        for (int f = 0; f < 10; ++f) {
            step_frame(st, FrameInputs{}, rules);
        }
        EXPECT_EQ(st.fighters[0].action_state, ActionState::LedgeHang);
        EXPECT_EQ(st.fighters[0].pos, arena.ledges[0].grab_pos);
        EXPECT_EQ(st.stage.ledge_occupant[0], static_cast<int8_t>(0));
        EXPECT_TRUE(st.fighters[0].invuln_frames >= 30u);
        EXPECT_EQ(st.fighters[0].jumps_remaining, static_cast<uint8_t>(2u));
        EXPECT_EQ(st.fighters[0].helpless, static_cast<uint8_t>(0u));
    }

    // 2. VineTether blocked LOS (solid wall between Bio and ledge) rejects snap and misses into helpless Fall!
    {
        SimRules blocked_rules = default_rules();
        StageDef& custom_stage = blocked_rules.stages[static_cast<std::size_t>(StageId::Arena)];
        custom_stage.solid_count = 2u;
        custom_stage.solids[1] = SolidBlockDef{
            Fixed32::from_ratio(-1620, 100), Fixed32::from_ratio(-1460, 100),
            Fixed32::from_ratio(200, 100), Fixed32::from_ratio(200, 100),
            Fixed32::from_ratio(-300, 100), 0u, {0u, 0u, 0u}};
        GameState st = init_game_state(9031u, 2u, roster, 3u, StageId::Arena, blocked_rules, false, ItemsMode::Off, false);
        st.fighters[0].weapon_holstered = make_fluxo_state(kFluxoFormBio, 0u);
        st.fighters[0].pos = Vec2{Fixed32::from_ratio(-1700, 100), Fixed32::from_ratio(-220, 100)};
        st.fighters[0].facing = 1;
        st.fighters[0].grounded = 0u;
        st.fighters[0].action_state = ActionState::Fall;
        FrameInputs up_b{};
        up_b.players[0].buttons = InputButton::Special;
        up_b.players[0].stick_y = 127;
        step_frame(st, up_b, blocked_rules);
        bool fell_helpless = false;
        for (int f = 0; f < 32; ++f) {
            step_frame(st, FrameInputs{}, blocked_rules);
            EXPECT_TRUE(st.fighters[0].action_state != ActionState::LedgeHang);
            if (st.fighters[0].action_state == ActionState::Fall && st.fighters[0].helpless != 0u) {
                fell_helpless = true;
            }
        }
        EXPECT_TRUE(fell_helpless);
    }

    // 3. VineTether miss cracks 13% diagonal whip (kProjMoveIdVineTether) and exits helpless.
    {
        GameState st = init_game_state(9032u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        st.fighters[0].weapon_holstered = make_fluxo_state(kFluxoFormBio, 0u);
        st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        st.fighters[0].facing = 1;
        st.fighters[1].pos = Vec2{Fixed32::from_ratio(120, 100), Fixed32::from_ratio(100, 100)};
        st.fighters[1].grounded = 0u;
        FrameInputs up_b{};
        up_b.players[0].buttons = InputButton::Special;
        up_b.players[0].stick_y = 127;
        step_frame(st, up_b, rules);
        bool hit_whip = false;
        bool fell_helpless = false;
        for (int f = 0; f < 35; ++f) {
            step_frame(st, FrameInputs{}, rules);
            if (st.fighters[1].damage == Fixed32::from_int(13) &&
                st.fighters[1].last_hit_move_id == kProjMoveIdVineTether) {
                hit_whip = true;
            }
            if (st.fighters[0].action_state == ActionState::Fall && st.fighters[0].helpless != 0u) {
                fell_helpless = true;
            }
        }
        EXPECT_TRUE(hit_whip);
        EXPECT_TRUE(fell_helpless);
    }

    // 4. FlareBlitz solid-wall crash: bonks back, 5% recoil ONCE, no last_hit_by, no self-Overdrive!
    {
        const StageDef& cruiser = rules.stage(StageId::StarshipCruiser);
        GameState st = init_game_state(9033u, 2u, roster, 3u, StageId::StarshipCruiser, rules, false, ItemsMode::Off, true);
        st.fighters[0].weapon_holstered = make_fluxo_state(kFluxoFormPyro, 0u);
        st.fighters[0].pos = Vec2{cruiser.solids[1].x_max + Fixed32::from_ratio(110, 100),
                                   sample_solid_top_y(cruiser.solids[2], cruiser.solids[1].x_max + Fixed32::from_ratio(110, 100))};
        st.fighters[0].facing = -1;
        st.fighters[0].grounded = 1u;
        st.fighters[0].last_hit_by = -1;
        st.fighters[0].overdrive_meter = 0u;
        st.fighters[1].pos = Vec2{Fixed32::from_int(14),
                                   sample_solid_top_y(cruiser.solids[2], Fixed32::from_int(14))};
        FrameInputs side_b{};
        side_b.players[0].buttons = InputButton::Special;
        side_b.players[0].stick_x = -127;
        step_frame(st, side_b, rules);
        bool bonked = false;
        for (int f = 0; f < 36; ++f) {
            step_frame(st, FrameInputs{}, rules);
            if (!bonked && st.fighters[0].vel.x > Fixed32::zero() && st.fighters[0].vel.y > Fixed32::zero()) {
                bonked = true;
            }
        }
        EXPECT_TRUE(bonked);
        EXPECT_EQ(st.fighters[0].damage, Fixed32::from_int(5));
        EXPECT_EQ(st.fighters[0].last_hit_by, static_cast<int8_t>(-1));
        EXPECT_EQ(st.fighters[0].overdrive_meter, static_cast<uint16_t>(0u));
    }

    // 5. FlareBlitz multi-fighter hit applies 5% recoil ONLY ONCE, records kProjMoveIdFlareBlitz, clamps <= 999%.
    {
        GameState st = init_game_state(9034u, 3u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, true);
        st.fighters[0].weapon_holstered = make_fluxo_state(kFluxoFormPyro, 0u);
        st.fighters[0].pos = Vec2{Fixed32::from_int(-3), Fixed32::zero()};
        st.fighters[0].facing = 1;
        st.fighters[0].damage = Fixed32::from_int(998);
        st.fighters[1].pos = Vec2{Fixed32::from_ratio(-180, 100), Fixed32::zero()};
        st.fighters[2].pos = Vec2{Fixed32::from_ratio(-160, 100), Fixed32::zero()};
        FrameInputs side_b{};
        side_b.players[0].buttons = InputButton::Special;
        side_b.players[0].stick_x = 127;
        step_frame(st, side_b, rules);
        for (int f = 0; f < 30; ++f) {
            step_frame(st, FrameInputs{}, rules);
        }
        EXPECT_EQ(st.fighters[1].damage, Fixed32::from_int(22));
        EXPECT_EQ(st.fighters[2].damage, Fixed32::from_int(22));
        EXPECT_EQ(st.fighters[1].last_hit_move_id, kProjMoveIdFlareBlitz);
        EXPECT_EQ(st.fighters[2].last_hit_move_id, kProjMoveIdFlareBlitz);
        EXPECT_EQ(st.fighters[0].damage, Fixed32::from_int(999));
        EXPECT_EQ(st.fighters[0].active, static_cast<uint8_t>(1u));
        EXPECT_EQ(st.fighters[0].last_hit_by, static_cast<int8_t>(-1));
    }

    // 6. FlareBlitz shield hit applies 5% recoil once and grants 0 self-Overdrive.
    {
        GameState st = init_game_state(9035u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, true);
        st.fighters[0].weapon_holstered = make_fluxo_state(kFluxoFormPyro, 0u);
        st.fighters[0].pos = Vec2{Fixed32::from_int(-3), Fixed32::zero()};
        st.fighters[0].facing = 1;
        st.fighters[1].pos = Vec2{Fixed32::from_ratio(-140, 100), Fixed32::zero()};
        FrameInputs side_b{};
        side_b.players[0].buttons = InputButton::Special;
        side_b.players[0].stick_x = 127;
        side_b.players[1].buttons = InputButton::Shield;
        step_frame(st, side_b, rules);
        for (int f = 0; f < 30; ++f) {
            FrameInputs hold_sh{};
            hold_sh.players[1].buttons = InputButton::Shield;
            step_frame(st, hold_sh, rules);
        }
        EXPECT_EQ(st.fighters[0].damage, Fixed32::from_int(5));
        EXPECT_EQ(st.fighters[0].overdrive_meter, static_cast<uint16_t>(0u));
        EXPECT_EQ(st.fighters[0].last_hit_by, static_cast<int8_t>(-1));
    }
}

EDGECASE_TEST(FluxoPyroStanceFlameBlitzAscentAndThreeJumps) {
    const SimRules& rules = default_rules();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Fluxo, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };

    // 1. Pyro has 2.08u height, 0.85 weight factor, and 3 total jumps!
    {
        GameState st = init_game_state(9040u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        st.fighters[0].weapon_holstered = make_fluxo_state(kFluxoFormPyro, 0u);
        st.fighters[0].jumps_remaining = 3u;
        EXPECT_EQ(effective_character_def(st.fighters[0], rules).ecb_height, Fixed32::from_ratio(208, 100));
        EXPECT_EQ(effective_character_def(st.fighters[0], rules).weight_factor, Fixed32::from_ratio(85, 100));
        EXPECT_EQ(effective_character_def(st.fighters[0], rules).max_jumps, static_cast<uint8_t>(3u));
        FrameInputs jmp{};
        jmp.players[0].buttons = InputButton::Jump;
        for (int j = 0; j < 3; ++j) {
            step_frame(st, jmp, rules);
            for (int f = 0; f < 6; ++f) {
                step_frame(st, FrameInputs{}, rules);
            }
        }
        EXPECT_EQ(st.fighters[0].jumps_remaining, static_cast<uint8_t>(0u));
        EXPECT_EQ(st.fighters[0].grounded, static_cast<uint8_t>(0u));
    }

    // 2. PyroFlame emits ember pulses every 5 frames while holding Special.
    {
        GameState st = init_game_state(9041u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        st.fighters[0].weapon_holstered = make_fluxo_state(kFluxoFormPyro, 0u);
        st.fighters[0].pos = Vec2{Fixed32::from_int(-4), Fixed32::zero()};
        st.fighters[0].facing = 1;
        st.fighters[1].pos = Vec2{Fixed32::from_int(0), Fixed32::zero()};
        FrameInputs hold_b{};
        hold_b.players[0].buttons = InputButton::Special;
        int max_active_flames = 0;
        for (int f = 0; f < 30; ++f) {
            step_frame(st, hold_b, rules);
            int cur = 0;
            for (const ProjectileState& p : st.projectiles) {
                if (p.active != 0u && p.move_id == kProjMoveIdPyroFlame) {
                    ++cur;
                }
            }
            if (cur > max_active_flames) {
                max_active_flames = cur;
            }
        }
        EXPECT_TRUE(max_active_flames >= 2);
        EXPECT_TRUE(st.fighters[1].damage >= Fixed32::from_int(3));
    }

    // 3. FlareBlitz has armor during frames 12..34 (halves incoming damage, not interrupted).
    {
        GameState st = init_game_state(9042u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        st.fighters[0].weapon_holstered = make_fluxo_state(kFluxoFormPyro, 0u);
        st.fighters[0].pos = Vec2{Fixed32::from_int(-2), Fixed32::zero()};
        st.fighters[0].facing = 1;
        st.fighters[1].pos = Vec2{Fixed32::from_int(6), Fixed32::zero()};
        FrameInputs side_b{};
        side_b.players[0].buttons = InputButton::Special;
        side_b.players[0].stick_x = 127;
        step_frame(st, side_b, rules);
        for (int f = 0; f < 14; ++f) {
            step_frame(st, FrameInputs{}, rules);
        }
        EXPECT_TRUE((st.fighters[0].special_flags & kSpecialFlagArmor) != 0u);
        st.projectiles[0].active = 1u;
        st.projectiles[0].owner = 1;
        st.projectiles[0].facing = -1;
        st.projectiles[0].move_id = static_cast<uint16_t>(MoveId::NeutralSpecialProjectile);
        st.projectiles[0].flags = make_proj_flags(CharacterId::Base, 0u);
        st.projectiles[0].pos = Vec2{st.fighters[0].pos.x + Fixed32::from_ratio(10, 100),
                                     st.fighters[0].pos.y + Fixed32::from_int(1)};
        st.projectiles[0].lifetime_frames = 30u;
        step_combat(st, rules);
        EXPECT_EQ(st.fighters[0].action_state, ActionState::Attack);
        EXPECT_EQ(st.fighters[0].damage, Fixed32::from_int(3));  // 6% halved by armor
    }

    // 4. PyroAscent: early armor (frames 4..10), 15% KO spiral (kProjMoveIdPyroAscent), exits helpless.
    {
        GameState st = init_game_state(9043u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        st.fighters[0].weapon_holstered = make_fluxo_state(kFluxoFormPyro, 0u);
        st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        st.fighters[0].facing = 1;
        st.fighters[1].pos = Vec2{Fixed32::from_ratio(45, 100), Fixed32::from_ratio(140, 100)};
        st.fighters[1].grounded = 0u;
        FrameInputs up_b{};
        up_b.players[0].buttons = InputButton::Special;
        up_b.players[0].stick_y = 127;
        step_frame(st, up_b, rules);
        bool saw_armor = false;
        bool fell_helpless = false;
        for (int f = 1; f <= 55; ++f) {
            step_frame(st, FrameInputs{}, rules);
            if (st.fighters[0].action_state == ActionState::Attack &&
                st.fighters[0].state_frame >= 4u && st.fighters[0].state_frame <= 10u &&
                (st.fighters[0].special_flags & kSpecialFlagArmor) != 0u) {
                saw_armor = true;
            }
            if (st.fighters[0].action_state == ActionState::Attack &&
                st.fighters[0].state_frame == 15u) {
                EXPECT_EQ(static_cast<uint8_t>(st.fighters[0].special_flags & kSpecialFlagArmor), static_cast<uint8_t>(0u));
            }
            if (st.fighters[0].action_state == ActionState::Fall && st.fighters[0].helpless != 0u) {
                fell_helpless = true;
            }
        }
        EXPECT_TRUE(saw_armor);
        EXPECT_EQ(st.fighters[1].damage, Fixed32::from_int(15));
        EXPECT_EQ(st.fighters[1].last_hit_move_id, kProjMoveIdPyroAscent);
        EXPECT_TRUE(fell_helpless);
    }
}

EDGECASE_TEST(ZephyrCopiedFluxoFormClearsOnAllCopyLossWithoutLeakingCivicPocketOrBreakingVanguard) {
    const SimRules& rules = default_rules();

    // 1. InhaleCopy from Fluxo Pyro (with swap_cd = 40) stores ONLY form bits (2u), zero cooldown bits!
    {
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Zephyr, CharacterId::Fluxo, CharacterId::Civic,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(9050u, 3u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        st.fighters[1].weapon_holstered = make_fluxo_state(kFluxoFormPyro, 40u);
        st.fighters[0].action_state = ActionState::InhaleCarry;
        st.fighters[0].special_phase = 0u;
        st.fighters[0].state_frame = 12u;
        st.fighters[0].grab_partner = 1;
        st.fighters[0].grab_timer = 60u;
        st.fighters[1].action_state = ActionState::Swallowed;
        st.fighters[1].grab_partner = 0;
        FrameInputs swallow{};
        swallow.players[0].stick_y = -127;
        step_frame(st, swallow, rules);
        EXPECT_EQ(st.fighters[0].copied_character, static_cast<int8_t>(CharacterId::Fluxo));
        EXPECT_EQ(st.fighters[0].weapon_holstered, static_cast<uint8_t>(kFluxoFormPyro));
        EXPECT_EQ(fluxo_swap_cd(st.fighters[0]), static_cast<uint8_t>(0u));

        // Verify Zephyr Neutral-B fires PyroFlame (NOT HydroStream)!
        st.fighters[0].action_state = ActionState::Idle;
        st.fighters[0].state_frame = 0u;
        FrameInputs hold_b{};
        hold_b.players[0].buttons = InputButton::Special;
        bool saw_pyro_flame = false;
        for (int f = 0; f < 16; ++f) {
            step_frame(st, hold_b, rules);
            for (const ProjectileState& p : st.projectiles) {
                if (p.active != 0u && p.move_id == kProjMoveIdPyroFlame) {
                    saw_pyro_flame = true;
                }
            }
        }
        EXPECT_TRUE(saw_pyro_flame);

        // Overwrite Fluxo Pyro copy by inhaling Civic -> weapon_holstered MUST clear to 0u!
        st.fighters[0].action_state = ActionState::InhaleCarry;
        st.fighters[0].special_phase = 0u;
        st.fighters[0].state_frame = 12u;
        st.fighters[0].grab_partner = 2;
        st.fighters[0].grab_timer = 60u;
        st.fighters[2].action_state = ActionState::Swallowed;
        st.fighters[2].grab_partner = 0;
        step_frame(st, swallow, rules);
        EXPECT_EQ(st.fighters[0].copied_character, static_cast<int8_t>(CharacterId::Civic));
        EXPECT_EQ(st.fighters[0].weapon_holstered, static_cast<uint8_t>(0u));
    }

    // 2. Drop-copy (Shield+Down+Special) clears Fluxo copy weapon_holstered = 0u.
    {
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Zephyr, CharacterId::Fluxo, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(9051u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        st.fighters[0].action_state = ActionState::Shield;
        st.fighters[0].copied_character = static_cast<int8_t>(CharacterId::Fluxo);
        st.fighters[0].weapon_holstered = kFluxoFormBio;
        FrameInputs drop{};
        drop.players[0].buttons = InputButton::Shield | InputButton::Special;
        drop.players[0].stick_y = -127;
        step_frame(st, drop, rules);
        EXPECT_EQ(st.fighters[0].copied_character, static_cast<int8_t>(-1));
        EXPECT_EQ(st.fighters[0].weapon_holstered, static_cast<uint8_t>(0u));
    }

    // 3. KO clears Fluxo copy weapon_holstered = 0u.
    {
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Zephyr, CharacterId::Fluxo, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(9052u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        st.fighters[0].copied_character = static_cast<int8_t>(CharacterId::Fluxo);
        st.fighters[0].weapon_holstered = kFluxoFormPyro;
        st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_int(-40)};
        step_blast_zones(st, rules);
        EXPECT_EQ(st.fighters[0].copied_character, static_cast<int8_t>(-1));
        EXPECT_EQ(st.fighters[0].weapon_holstered, static_cast<uint8_t>(0u));
    }

    // 4. Heavy-KB copy strip (kb >= 85) clears Fluxo copy weapon_holstered = 0u.
    {
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Zephyr, CharacterId::Titan, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(9053u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        st.fighters[0].copied_character = static_cast<int8_t>(CharacterId::Fluxo);
        st.fighters[0].weapon_holstered = kFluxoFormPyro;
        st.fighters[0].damage = Fixed32::from_int(140);
        st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        st.projectiles[0].active = 1u;
        st.projectiles[0].owner = 1;
        st.projectiles[0].facing = 1;
        st.projectiles[0].move_id = kProjMoveIdSolarBurst;
        st.projectiles[0].flags = make_proj_flags(CharacterId::Fluxo, 0u);
        st.projectiles[0].pos = Vec2{Fixed32::zero(), Fixed32::from_ratio(90, 100)};
        st.projectiles[0].lifetime_frames = 30u;
        step_combat(st, rules);
        EXPECT_EQ(st.fighters[0].copied_character, static_cast<int8_t>(-1));
        EXPECT_EQ(st.fighters[0].weapon_holstered, static_cast<uint8_t>(0u));
    }

    // 5. Vanguard stock-persistent holstered blaster is preserved across KO!
    {
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Base, CharacterId::Fluxo, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(9054u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        st.fighters[0].weapon_holstered = 1u;
        st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_int(-40)};
        step_blast_zones(st, rules);
        EXPECT_EQ(st.fighters[0].weapon_holstered, static_cast<uint8_t>(1u));
    }
}

EDGECASE_TEST(FluxoCrossCharacterCountersPocketReflectAndPsiMagnet) {
    const SimRules& rules = default_rules();

    // 1. Absorbability table: HydroStream, SolarBurst, PyroFlame absorbable; BioDisc NOT absorbable.
    {
        ProjectileState p{};
        p.active = 1u;
        p.move_id = kProjMoveIdHydroStream;
        EXPECT_TRUE(is_absorbable_energy_projectile(p));
        p.move_id = kProjMoveIdSolarBurst;
        EXPECT_TRUE(is_absorbable_energy_projectile(p));
        p.move_id = kProjMoveIdPyroFlame;
        EXPECT_TRUE(is_absorbable_energy_projectile(p));
        p.move_id = kProjMoveIdBioDisc;
        EXPECT_TRUE(!is_absorbable_energy_projectile(p));
    }

    // 2. Esper PsiMagnet absorbs HydroStream/SolarBurst/PyroFlame and ignores BioDisc.
    const std::array<uint16_t, 4> proj_ids = {
        kProjMoveIdHydroStream, kProjMoveIdSolarBurst, kProjMoveIdPyroFlame, kProjMoveIdBioDisc,
    };
    for (uint16_t mid : proj_ids) {
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Esper, CharacterId::Fluxo, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(9060u + mid, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        st.fighters[0].damage = Fixed32::from_int(30);
        st.fighters[0].action_state = ActionState::Attack;
        st.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::DownSpecial);
        st.fighters[0].special_phase = 0u;
        st.projectiles[0].active = 1u;
        st.projectiles[0].owner = 1;
        st.projectiles[0].facing = -1;
        st.projectiles[0].move_id = mid;
        st.projectiles[0].flags = make_proj_flags(CharacterId::Fluxo, 0u);
        st.projectiles[0].pos = Vec2{Fixed32::zero(), Fixed32::from_ratio(90, 100)};
        st.projectiles[0].vel = Vec2{Fixed32::from_ratio(-36, 100), Fixed32::zero()};
        st.projectiles[0].lifetime_frames = 30u;
        step_combat(st, rules);
        if (mid == kProjMoveIdBioDisc) {
            EXPECT_EQ(st.fighters[0].damage, Fixed32::from_int(39));
        } else {
            EXPECT_TRUE(st.fighters[0].damage < Fixed32::from_int(30));
            EXPECT_EQ(st.projectiles[0].active, static_cast<uint8_t>(0u));
        }
    }

    // 3. Blitz Reflector reflects all 4 Fluxo projectiles.
    for (uint16_t mid : proj_ids) {
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Blitz, CharacterId::Fluxo, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(9065u + mid, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        st.fighters[0].special_flags = kSpecialFlagReflector;
        st.projectiles[0].active = 1u;
        st.projectiles[0].owner = 1;
        st.projectiles[0].facing = -1;
        st.projectiles[0].move_id = mid;
        st.projectiles[0].flags = make_proj_flags(CharacterId::Fluxo, 0u);
        st.projectiles[0].pos = Vec2{Fixed32::from_ratio(30, 100), Fixed32::from_ratio(85, 100)};
        st.projectiles[0].vel = Vec2{Fixed32::from_ratio(-35, 100), Fixed32::zero()};
        st.projectiles[0].lifetime_frames = 30u;
        step_combat(st, rules);
        EXPECT_EQ(st.projectiles[0].owner, static_cast<int8_t>(0));
        EXPECT_TRUE(proj_is_reflected(st.projectiles[0]));
        EXPECT_TRUE(st.projectiles[0].vel.x > Fixed32::zero());
    }

    // 4. Civic PocketVault exact 8-class mapping: tap->0, charged->1, SolarBurst->4, PyroFlame->4, BioDisc->7.
    struct PocketCase {
        uint16_t move_id;
        uint8_t low_flags;
        uint8_t expected_cls;
    };
    const std::array<PocketCase, 5> cases = {{
        {kProjMoveIdHydroStream, 0u, 0u},
        {kProjMoveIdHydroStream, kProjFlagHydroCharged, 1u},
        {kProjMoveIdSolarBurst, 0u, 4u},
        {kProjMoveIdPyroFlame, 0u, 4u},
        {kProjMoveIdBioDisc, 0u, 7u},
    }};
    for (const PocketCase& tc : cases) {
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Civic, CharacterId::Fluxo, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState st = init_game_state(9070u + tc.expected_cls, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, false);
        st.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        st.fighters[0].facing = 1;
        st.fighters[0].action_state = ActionState::Attack;
        st.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::NeutralSpecial);
        st.fighters[0].special_phase = 0u;
        st.fighters[0].state_frame = 5u;
        st.projectiles[0].active = 1u;
        st.projectiles[0].owner = 1;
        st.projectiles[0].facing = -1;
        st.projectiles[0].move_id = tc.move_id;
        st.projectiles[0].flags = make_proj_flags(CharacterId::Fluxo, tc.low_flags);
        st.projectiles[0].pos = Vec2{Fixed32::from_ratio(80, 100), Fixed32::from_ratio(95, 100)};
        st.projectiles[0].vel = Vec2::zero();
        st.projectiles[0].lifetime_frames = 30u;
        step_frame(st, FrameInputs{}, rules);
        EXPECT_EQ(st.fighters[0].weapon_holstered, static_cast<uint8_t>(0x80u | tc.expected_cls));
        EXPECT_EQ(st.projectiles[0].active, static_cast<uint8_t>(0u));
    }
}

EDGECASE_TEST(FluxoTriCoreConvergenceMultiTargetFfaAndAll9Ultimates) {
    const SimRules& rules = default_rules();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Fluxo, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };
    GameState st = init_game_state(9080u, 5u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, true);
    st.fighters[0].overdrive_meter = 1000u;
    st.fighters[0].pos = Vec2{Fixed32::from_int(-6), Fixed32::from_ratio(100, 100)};
    st.fighters[0].facing = 1;
    st.fighters[0].grounded = 0u;
    // 3 overlapping opponents right inside the 16u x +-1.85u beam corridor
    st.fighters[1].pos = Vec2{Fixed32::from_int(-2), Fixed32::zero()};
    st.fighters[2].pos = Vec2{Fixed32::from_int(-2), Fixed32::zero()};
    st.fighters[3].pos = Vec2{Fixed32::from_ratio(-180, 100), Fixed32::zero()};
    // P4 behind Fluxo must take 0%
    st.fighters[4].pos = Vec2{Fixed32::from_int(-10), Fixed32::zero()};

    FrameInputs trig{};
    trig.players[0].buttons = InputButton::Attack | InputButton::Special;
    step_frame(st, trig, rules);
    EXPECT_EQ(st.fighters[0].action_state, ActionState::Ultimate);

    bool exited = false;
    int exit_frame = -1;
    for (int f = 1; f <= 95; ++f) {
        step_frame(st, FrameInputs{}, rules);
        if (st.fighters[0].action_state == ActionState::Ultimate &&
            st.fighters[0].special_phase == 1u) {
            EXPECT_EQ(st.fighters[0].vel, Vec2::zero());
            EXPECT_TRUE(st.fighters[0].invuln_frames > 0u);
        }
        if (!exited && st.fighters[0].action_state != ActionState::Ultimate) {
            exited = true;
            exit_frame = f;
        }
    }
    EXPECT_TRUE(exited);
    EXPECT_TRUE(exit_frame == 78);  // 18f Super-Flash + 60f active beam
    EXPECT_EQ(st.fighters[1].damage, Fixed32::from_int(40));
    EXPECT_EQ(st.fighters[2].damage, Fixed32::from_int(40));
    EXPECT_EQ(st.fighters[3].damage, Fixed32::from_int(40));
    EXPECT_EQ(st.fighters[4].damage, Fixed32::zero());
    EXPECT_EQ(st.fighters[0].overdrive_meter, static_cast<uint16_t>(0u));
}

int main() {
    return edgecase::test::run_all();
}

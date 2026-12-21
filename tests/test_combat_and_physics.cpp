#include "sim/anim.hpp"
#include "sim/character.hpp"
#include "sim/fixed.hpp"
#include "sim/input.hpp"
#include "sim/moves.hpp"
#include "sim/physics.hpp"
#include "sim/sim.hpp"
#include "sim/skeleton.hpp"
#include "sim/stage.hpp"
#include "sim/state.hpp"
#include "tests/test_harness.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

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

    // Jab and ForwardSmash extend HandR forward (+X > 0.30 when facing +1)
    f.action_state = ActionState::Attack;
    f.active_move_id = static_cast<uint16_t>(MoveId::Jab);
    f.state_frame = 4;
    const SkeletonWorldPose jab_pose = sample_fighter_pose(f);
    EXPECT_TRUE(jab_pose.bones[static_cast<std::size_t>(BoneId::HandR)].pos.x >
                Fixed32::from_ratio(30, 100));

    f.active_move_id = static_cast<uint16_t>(MoveId::ForwardSmash);
    f.state_frame = 12;
    const SkeletonWorldPose fsmash_pose = sample_fighter_pose(f);
    EXPECT_TRUE(fsmash_pose.bones[static_cast<std::size_t>(BoneId::HandR)].pos.x >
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

    // Jumpsquat cancel into UpSmash
    GameState jc_usmash = make_test_match(1);
    jc_usmash.fighters[0].pos = Vec2::zero();
    step_frame(jc_usmash, tap_up);
    EXPECT_EQ(jc_usmash.fighters[0].action_state, ActionState::Jumpsquat);
    FrameInputs cancel_atk = tap_up;
    cancel_atk.players[0].buttons =
        static_cast<uint16_t>(InputButton::TapJumpEnabled | InputButton::Attack);
    step_frame(jc_usmash, cancel_atk);
    EXPECT_EQ(jc_usmash.fighters[0].action_state, ActionState::Attack);
    EXPECT_EQ(jc_usmash.fighters[0].active_move_id, static_cast<uint16_t>(MoveId::UpSmash));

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

    // 2) LedgeClimb
    {
        GameState c = s;
        FrameInputs in{};
        in.players[0].stick_x = 127;
        step_frame(c, in);
        EXPECT_EQ(c.fighters[0].action_state, ActionState::LedgeClimb);
        EXPECT_EQ(c.stage.ledge_occupant[0], static_cast<int8_t>(-1));
        for (int f = 0; f < 25; ++f) {
            step_frame(c, FrameInputs{});
        }
        EXPECT_EQ(c.fighters[0].action_state, ActionState::Idle);
        EXPECT_EQ(c.fighters[0].grounded, static_cast<uint8_t>(1));
        EXPECT_TRUE(c.fighters[0].pos.x >= Fixed32::from_int(-13));
    }

    // 3) LedgeAttack
    {
        GameState a = s;
        FrameInputs in{};
        in.players[0].buttons = InputButton::Attack;
        step_frame(a, in);
        EXPECT_EQ(a.fighters[0].action_state, ActionState::LedgeAttack);
        EXPECT_EQ(a.fighters[0].active_move_id, static_cast<uint16_t>(MoveId::LedgeAttack));
        EXPECT_EQ(a.stage.ledge_occupant[0], static_cast<int8_t>(-1));
    }

    // 4) LedgeRoll
    {
        GameState r = s;
        FrameInputs in{};
        in.players[0].buttons = InputButton::Shield;
        step_frame(r, in);
        EXPECT_EQ(r.fighters[0].action_state, ActionState::LedgeRoll);
        EXPECT_EQ(r.stage.ledge_occupant[0], static_cast<int8_t>(-1));
        for (int f = 0; f < 35; ++f) {
            step_frame(r, FrameInputs{});
        }
        EXPECT_EQ(r.fighters[0].action_state, ActionState::Idle);
        EXPECT_TRUE(r.fighters[0].pos.x >= Fixed32::from_int(-10));
    }
}

EDGECASE_TEST(test_blast_zones_stocks_and_respawn) {
    const StageDef& arena = get_stage_def(StageId::Arena);

    // Side KO decrements stock and enters Respawn at respawn_pos with invuln
    GameState s = make_test_match(1, 3);
    s.fighters[0].pos = Vec2{Fixed32::from_int(35), Fixed32::zero()};
    s.fighters[0].grounded = 0;
    s.fighters[0].action_state = ActionState::Fall;
    step_frame(s, FrameInputs{});
    EXPECT_EQ(s.fighters[0].stocks, static_cast<uint8_t>(2));
    EXPECT_EQ(s.fighters[0].action_state, ActionState::Respawn);
    EXPECT_EQ(s.fighters[0].pos, arena.respawn_pos);
    EXPECT_TRUE(s.fighters[0].invuln_frames > 0u);

    // Top blast zone in Jump/Fall SURVIVES (no star KO without Hitstun/Hitlag)
    GameState top_safe = make_test_match(1, 3);
    top_safe.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_int(30)};
    top_safe.fighters[0].grounded = 0;
    top_safe.fighters[0].action_state = ActionState::Jump;
    step_frame(top_safe, FrameInputs{});
    EXPECT_EQ(top_safe.fighters[0].stocks, static_cast<uint8_t>(3));

    // Top blast zone in Hitstun DOES KO
    GameState top_ko = make_test_match(1, 3);
    top_ko.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_int(30)};
    top_ko.fighters[0].grounded = 0;
    top_ko.fighters[0].action_state = ActionState::Hitstun;
    top_ko.fighters[0].hitstun_frames = 30;
    step_frame(top_ko, FrameInputs{});
    EXPECT_EQ(top_ko.fighters[0].stocks, static_cast<uint8_t>(2));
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

    // Infinite-stock training mode (stocks == 0) respawns cleanly
    GameState inf = make_test_match(1, 0);
    inf.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_int(-25)};
    inf.fighters[0].grounded = 0;
    inf.fighters[0].action_state = ActionState::Fall;
    step_frame(inf, FrameInputs{});
    EXPECT_EQ(inf.fighters[0].stocks, static_cast<uint8_t>(0));
    EXPECT_EQ(inf.fighters[0].active, static_cast<uint8_t>(1));
    EXPECT_EQ(inf.fighters[0].action_state, ActionState::Respawn);
}

EDGECASE_TEST(test_all_ground_tilts_smashes_and_jab) {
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
    EXPECT_EQ(run_ground_attack(127, 0, 8), MoveId::ForwardTilt);
    EXPECT_EQ(run_ground_attack(0, 127, 8), MoveId::UpTilt);
    EXPECT_EQ(run_ground_attack(0, -127, 8), MoveId::DownTilt);

    // Fresh tap (hold_frames = 0 -> smash_tap == 1 <= 5) triggers Smashes
    EXPECT_EQ(run_ground_attack(127, 0, 0), MoveId::ForwardSmash);
    EXPECT_EQ(run_ground_attack(0, 127, 0), MoveId::UpSmash);
    EXPECT_EQ(run_ground_attack(0, -127, 0), MoveId::DownSmash);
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

    // DownSpecial initiates and completes cleanly back to Idle
    GameState db = make_test_match(1);
    db.fighters[0].pos = Vec2::zero();
    FrameInputs down_sp{};
    down_sp.players[0].stick_y = -127;
    down_sp.players[0].buttons = InputButton::Special;
    step_frame(db, down_sp);
    EXPECT_EQ(db.fighters[0].active_move_id, static_cast<uint16_t>(MoveId::DownSpecial));
    for (int f = 0; f < 35; ++f) {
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

int main() {
    return edgecase::test::run_all();
}

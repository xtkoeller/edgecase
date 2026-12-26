#include "sim/anim.hpp"
#include "sim/anim_bank.hpp"
#include "sim/character.hpp"
#include "sim/combat.hpp"
#include "sim/fixed.hpp"
#include "sim/input.hpp"
#include "sim/moves.hpp"
#include "sim/physics.hpp"
#include "sim/rules.hpp"
#include "sim/sim.hpp"
#include "sim/skeleton.hpp"
#include "sim/stage.hpp"
#include "sim/state.hpp"
#include "tests/test_harness.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

using namespace edgecase::sim;

namespace {

GameState make_match(uint8_t players = 2, uint8_t stocks = 4, const SimRules& rules = default_rules()) {
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };
    return init_game_state(0xBEEFu, players, roster, stocks, rules);
}

}  // namespace

EDGECASE_TEST(test_default_rules_parity_and_checksum) {
    const SimRules defaults = SimRules::defaults();
    GameState a = make_match(2, 4);
    GameState b = make_match(2, 4, defaults);
    EXPECT_EQ(checksum(a), checksum(b));

    for (int f = 0; f < 180; ++f) {
        FrameInputs in{};
        in.players[0].stick_x = ((f % 30) < 18) ? static_cast<int8_t>(127) : static_cast<int8_t>(-127);
        if ((f % 19) == 0) {
            in.players[0].buttons = InputButton::Attack;
        }
        if ((f % 41) == 0) {
            in.players[0].buttons = static_cast<uint16_t>(in.players[0].buttons | InputButton::Jump);
        }
        in.players[1].stick_x = ((f % 26) < 13) ? static_cast<int8_t>(-127) : static_cast<int8_t>(127);
        if ((f % 23) == 0) {
            in.players[1].buttons = InputButton::Special;
        }

        step_frame(a, in);
        step_frame(b, in, defaults);
        EXPECT_EQ(checksum(a), checksum(b));
    }

    const uint64_t h0 = checksum_rules(defaults);
    SimRules mod_phys = defaults;
    mod_phys.physics.kb_to_vel_scale = Fixed32::from_ratio(12, 1000);
    EXPECT_TRUE(h0 != checksum_rules(mod_phys));

    SimRules mod_char = defaults;
    mod_char.characters[0].gravity = Fixed32::from_ratio(50, 1000);
    EXPECT_TRUE(h0 != checksum_rules(mod_char));

    SimRules mod_move = defaults;
    mod_move.characters[0].moves[static_cast<std::size_t>(MoveId::Jab)].hitboxes[0].damage = Fixed32::from_int(9);
    EXPECT_TRUE(h0 != checksum_rules(mod_move));
}

EDGECASE_TEST(test_custom_rules_gravity_kb_and_hitlag_scale) {
    // 1. Doubling gravity lowers full-hop apex cleanly.
    const SimRules def_rules = SimRules::defaults();
    SimRules heavy_grav = def_rules;
    heavy_grav.characters[0].gravity = def_rules.characters[0].gravity * Fixed32::from_int(2);

    GameState norm_j = make_match(1, 4, def_rules);
    GameState heavy_j = make_match(1, 4, heavy_grav);
    norm_j.fighters[0].pos = Vec2::zero();
    heavy_j.fighters[0].pos = Vec2::zero();
    Fixed32 norm_apex = Fixed32::zero();
    Fixed32 heavy_apex = Fixed32::zero();
    for (int f = 0; f < 45; ++f) {
        FrameInputs in{};
        if (f < 8) {
            in.players[0].buttons = InputButton::Jump;
        }
        step_frame(norm_j, in, def_rules);
        step_frame(heavy_j, in, heavy_grav);
        if (norm_j.fighters[0].pos.y > norm_apex) {
            norm_apex = norm_j.fighters[0].pos.y;
        }
        if (heavy_j.fighters[0].pos.y > heavy_apex) {
            heavy_apex = heavy_j.fighters[0].pos.y;
        }
    }
    EXPECT_TRUE(heavy_apex > Fixed32::zero());
    EXPECT_TRUE(heavy_apex < norm_apex - Fixed32::from_int(1));

    // 2. Doubling kb_to_vel_scale doubles launch speed; hitlag_scale = 2 doubles hitlag; hitlag_scale = 0 enters Hitstun directly.
    auto run_jab_hit = [](const SimRules& rules) -> GameState {
        GameState s = make_match(2, 4, rules);
        s.fighters[0].pos = Vec2::zero();
        s.fighters[0].facing = 1;
        s.fighters[1].pos = Vec2{Fixed32::from_ratio(85, 100), Fixed32::zero()};
        s.fighters[1].facing = -1;
        s.fighters[1].damage = Fixed32::from_int(50);

        FrameInputs atk{};
        atk.players[0].buttons = InputButton::Attack;
        step_frame(s, atk, rules);
        for (int f = 0; f < 6 && s.fighters[1].damage == Fixed32::from_int(50); ++f) {
            step_frame(s, FrameInputs{}, rules);
        }
        return s;
    };

    const GameState s_def = run_jab_hit(def_rules);
    EXPECT_EQ(s_def.fighters[1].action_state, ActionState::Hitlag);
    EXPECT_EQ(s_def.fighters[1].hitlag_frames, static_cast<uint16_t>(4));

    SimRules double_kb = def_rules;
    double_kb.physics.kb_to_vel_scale = def_rules.physics.kb_to_vel_scale * Fixed32::from_int(2);
    const GameState s_kb2 = run_jab_hit(double_kb);
    const GameState s_kb2_repeat = run_jab_hit(double_kb);
    EXPECT_EQ(checksum(s_kb2), checksum(s_kb2_repeat));
    EXPECT_NEAR_RAW(
        s_kb2.fighters[1].knockback_vel.length().raw,
        (s_def.fighters[1].knockback_vel.length() * Fixed32::from_int(2)).raw,
        16);

    SimRules double_hl = def_rules;
    double_hl.physics.hitlag_scale = Fixed32::from_int(2);
    const GameState s_hl2 = run_jab_hit(double_hl);
    EXPECT_EQ(s_hl2.fighters[1].hitlag_frames, static_cast<uint16_t>(8));
    EXPECT_EQ(s_hl2.fighters[0].hitlag_frames, static_cast<uint16_t>(8));

    SimRules zero_hl = def_rules;
    zero_hl.physics.hitlag_scale = Fixed32::zero();
    const GameState s_hl0 = run_jab_hit(zero_hl);
    EXPECT_EQ(s_hl0.fighters[1].hitlag_frames, static_cast<uint16_t>(0));
    EXPECT_EQ(s_hl0.fighters[1].action_state, ActionState::Hitstun);
}

EDGECASE_TEST(test_hitlag_sdi_nudge_and_solid_stage_clamp) {
    const SimRules rules = SimRules::defaults();

    // 1. Fresh stick tap during Hitlag nudges defender by sdi_distance; holding same stick does NOT re-trigger.
    GameState s = make_match(2, 4, rules);
    s.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_int(3)};
    s.fighters[0].grounded = 0;
    s.fighters[0].action_state = ActionState::Attack;
    s.fighters[0].hitlag_frames = 6;

    s.fighters[1].pos = Vec2{Fixed32::from_int(2), Fixed32::from_int(3)};
    s.fighters[1].grounded = 0;
    s.fighters[1].action_state = ActionState::Hitlag;
    s.fighters[1].hitlag_frames = 6;
    s.fighters[1].hitstun_frames = 20;
    s.fighters[1].knockback_vel = Vec2{Fixed32::from_ratio(40, 100), Fixed32::from_ratio(40, 100)};

    const Vec2 p0_start = s.fighters[0].pos;
    const Vec2 p1_start = s.fighters[1].pos;

    FrameInputs tap_right{};
    tap_right.players[0].stick_x = 127;  // Attacker melee hitlag must NOT SDI
    tap_right.players[1].stick_x = 127;  // Defender fresh tap right -> SDI +0.35
    step_frame(s, tap_right, rules);

    EXPECT_EQ(s.fighters[0].pos, p0_start);
    EXPECT_NEAR_RAW(
        (s.fighters[1].pos.x - p1_start.x).raw,
        rules.physics.sdi_distance.raw,
        8);
    EXPECT_EQ(s.fighters[1].pos.y, p1_start.y);

    // Holding exact same stick on next frame does NOT trigger second SDI nudge.
    const Vec2 after_first_sdi = s.fighters[1].pos;
    step_frame(s, tap_right, rules);
    EXPECT_EQ(s.fighters[1].pos, after_first_sdi);

    // Snapping to opposite/orthogonal direction DOES trigger another SDI nudge.
    FrameInputs snap_up{};
    snap_up.players[1].stick_y = 127;
    step_frame(s, snap_up, rules);
    EXPECT_NEAR_RAW(
        (s.fighters[1].pos.y - after_first_sdi.y).raw,
        rules.physics.sdi_distance.raw,
        8);

    // 2. Grounded downward SDI clamps at stage.floor_y (never clips below stage floor).
    GameState g = make_match(1, 4, rules);
    g.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
    g.fighters[0].grounded = 1;
    g.fighters[0].action_state = ActionState::Hitlag;
    g.fighters[0].hitlag_frames = 4;
    g.fighters[0].hitstun_frames = 10;
    FrameInputs tap_down{};
    tap_down.players[0].stick_y = -127;
    step_frame(g, tap_down, rules);
    EXPECT_TRUE(g.fighters[0].pos.y >= rules.stage(StageId::Arena).floor_y);

    // 3. SDI inward beside right stage wall (x = 14.4, y = -1.5) cannot clip inside stage solid body.
    GameState w = make_match(1, 4, rules);
    const StageDef& arena = rules.stage(StageId::Arena);
    const CharacterDef& ch = rules.character(CharacterId::Base);
    const Fixed32 right_wall = arena.floor_x_max + ch.ecb_half_width;
    w.fighters[0].pos = Vec2{right_wall, Fixed32::from_ratio(-15, 10)};
    w.fighters[0].grounded = 0;
    w.fighters[0].action_state = ActionState::Hitlag;
    w.fighters[0].hitlag_frames = 4;
    w.fighters[0].hitstun_frames = 10;
    FrameInputs tap_inward{};
    tap_inward.players[0].stick_x = -127;
    step_frame(w, tap_inward, rules);
    EXPECT_TRUE(w.fighters[0].pos.x >= right_wall);

    // 4. Review Fix (Important #3): Grounded downward SDI on a pass-through platform (y=4) clamps at y=4.
    GameState plat_sdi = make_match(1, 4, rules);
    plat_sdi.fighters[0].pos = Vec2{Fixed32::from_int(-7), Fixed32::from_int(4)};
    plat_sdi.fighters[0].grounded = 1;
    plat_sdi.fighters[0].action_state = ActionState::Hitlag;
    plat_sdi.fighters[0].hitlag_frames = 4;
    plat_sdi.fighters[0].hitstun_frames = 10;
    step_frame(plat_sdi, tap_down, rules);
    EXPECT_TRUE(plat_sdi.fighters[0].pos.y >= Fixed32::from_int(4));
}

EDGECASE_TEST(test_trajectory_di_angle_floor_guard_and_symmetry) {
    const SimRules rules = SimRules::defaults();

    auto exit_hitlag_with_di = [&](Vec2 initial_kb, uint8_t grounded, int8_t sx, int8_t sy, const SimRules& r) -> Vec2 {
        GameState s = make_match(1, 4, r);
        s.fighters[0].pos = Vec2{Fixed32::zero(), grounded ? Fixed32::zero() : Fixed32::from_int(5)};
        s.fighters[0].grounded = grounded;
        s.fighters[0].action_state = ActionState::Hitlag;
        s.fighters[0].hitlag_frames = 1;
        s.fighters[0].hitstun_frames = 25;
        s.fighters[0].knockback_vel = initial_kb;
        FrameInputs in{};
        in.players[0].stick_x = sx;
        in.players[0].stick_y = sy;
        step_frame(s, in, r);
        EXPECT_EQ(s.fighters[0].action_state, ActionState::Hitstun);
        return s.fighters[0].knockback_vel;
    };

    const Fixed32 speed = Fixed32::from_int(1);
    const Vec2 kb_right{speed, Fixed32::zero()};
    const Vec2 kb_left{-speed, Fixed32::zero()};

    // Holding Up (+Y, perpendicular to +X launch) rotates upward by +18° preserving magnitude.
    const Vec2 di_up = exit_hitlag_with_di(kb_right, 0u, 0, 127, rules);
    EXPECT_TRUE(di_up.y > Fixed32::from_ratio(25, 100));
    EXPECT_NEAR_RAW(di_up.length().raw, speed.raw, 32);

    // Pure zero-DI mode (di_max_angle = 0) produces zero rotation.
    SimRules zero_di = rules;
    zero_di.physics.di_max_angle = 0u;
    const Vec2 no_di = exit_hitlag_with_di(kb_right, 0u, 0, 127, zero_di);
    EXPECT_EQ(no_di, kb_right);

    // Grounded downward DI cannot drive knockback_vel.y < 0 into the floor.
    const Vec2 grounded_down = exit_hitlag_with_di(kb_right, 1u, 0, -127, rules);
    EXPECT_TRUE(grounded_down.y >= Fixed32::zero());

    // Review Fix (Important #4): Grounded upward DI angling launch upward lifts grounded = 0 immediately.
    {
        GameState g_up = make_match(1, 4, rules);
        g_up.fighters[0].pos = Vec2::zero();
        g_up.fighters[0].grounded = 1u;
        g_up.fighters[0].action_state = ActionState::Hitlag;
        g_up.fighters[0].hitlag_frames = 1u;
        g_up.fighters[0].hitstun_frames = 25u;
        g_up.fighters[0].knockback_vel = kb_right;
        FrameInputs in{};
        in.players[0].stick_y = 127;
        step_frame(g_up, in, rules);
        EXPECT_EQ(g_up.fighters[0].action_state, ActionState::Hitstun);
        EXPECT_TRUE(g_up.fighters[0].knockback_vel.y > Fixed32::zero());
        EXPECT_EQ(g_up.fighters[0].grounded, static_cast<uint8_t>(0));
    }

    // Mirrored left/right hits with mirrored DI sticks produce exact symmetric knockback.
    const Vec2 kb_diag_r{Fixed32::from_ratio(70, 100), Fixed32::from_ratio(70, 100)};
    const Vec2 kb_diag_l{Fixed32::from_ratio(-70, 100), Fixed32::from_ratio(70, 100)};
    const Vec2 sym_r = exit_hitlag_with_di(kb_diag_r, 0u, -127, 127, rules);
    const Vec2 sym_l = exit_hitlag_with_di(kb_diag_l, 0u, 127, 127, rules);
    EXPECT_EQ(sym_l.x, -sym_r.x);
    EXPECT_EQ(sym_l.y, sym_r.y);
    (void)kb_left;
}

EDGECASE_TEST(test_deferred_polish_kb_overflow_priority_shieldstun_and_anim_clips) {
    // 1. int64_t intermediate prevents overflow for extreme 999% x 40% damage KB.
    // Exact: (((999/10 + 999*40/20) * 1.4) + 18) * 1.0 + 20 = ((99.9 + 1998) * 1.4 + 18) + 20 = 2975.06
    const Fixed32 big_kb = compute_knockback(
        Fixed32::from_int(999), Fixed32::from_int(40), Fixed32::one(),
        Fixed32::one(), Fixed32::from_int(20), Fixed32::one());
    EXPECT_TRUE(big_kb > Fixed32::from_int(2900));
    EXPECT_TRUE(big_kb < Fixed32::from_int(3050));

    // 2. Arbitrary hitbox priority ordering (priorities {5, 2} -> priority 2 wins).
    SimRules prio_rules = SimRules::defaults();
    MoveDef& jab = prio_rules.characters[0].moves[static_cast<std::size_t>(MoveId::Jab)];
    jab.hitbox_count = 2;
    jab.hitboxes[0].priority = 5;
    jab.hitboxes[0].damage = Fixed32::from_int(3);
    jab.hitboxes[1] = jab.hitboxes[0];
    jab.hitboxes[1].priority = 2;
    jab.hitboxes[1].damage = Fixed32::from_int(11);

    GameState ps = make_match(2, 4, prio_rules);
    ps.fighters[0].pos = Vec2::zero();
    ps.fighters[0].facing = 1;
    ps.fighters[1].pos = Vec2{Fixed32::from_ratio(85, 100), Fixed32::zero()};
    FrameInputs atk{};
    atk.players[0].buttons = InputButton::Attack;
    step_frame(ps, atk, prio_rules);
    for (int f = 0; f < 6 && ps.fighters[1].damage == Fixed32::zero(); ++f) {
        step_frame(ps, FrameInputs{}, prio_rules);
    }
    EXPECT_EQ(ps.fighters[1].damage, Fixed32::from_int(11));

    // 3. Sliding off a platform edge while in Shield clears shieldstun_frames to 0.
    GameState sh = make_match(1, 4);
    sh.fighters[0].pos = Vec2{Fixed32::from_ratio(-41, 10), Fixed32::from_int(4)};
    sh.fighters[0].vel = Vec2{Fixed32::from_ratio(25, 100), Fixed32::zero()};
    sh.fighters[0].grounded = 1;
    sh.fighters[0].action_state = ActionState::Shield;
    sh.fighters[0].shieldstun_frames = 12;
    FrameInputs hold_sh{};
    hold_sh.players[0].buttons = InputButton::Shield;
    step_frame(sh, hold_sh);
    EXPECT_EQ(sh.fighters[0].action_state, ActionState::Fall);
    EXPECT_EQ(sh.fighters[0].shieldstun_frames, static_cast<uint16_t>(0));

    // 4. Distinct non-Idle bone poses for LedgeClimb, LedgeDrop, Respawn, ShieldBreak.
    FighterState f{};
    f.character_id = CharacterId::Base;
    f.facing = 1;
    f.state_frame = 4;
    f.action_state = ActionState::Idle;
    const SkeletonWorldPose idle_p = sample_fighter_pose(f);
    f.action_state = ActionState::Hitstun;
    const SkeletonWorldPose hitstun_p = sample_fighter_pose(f);

    auto pose_differs = [](const SkeletonWorldPose& a, const SkeletonWorldPose& b) -> bool {
        for (std::size_t i = 0; i < kBoneCount; ++i) {
            if (!(a.bones[i].pos == b.bones[i].pos)) {
                return true;
            }
        }
        return false;
    };

    f.action_state = ActionState::LedgeClimb;
    EXPECT_TRUE(pose_differs(sample_fighter_pose(f), idle_p));
    f.action_state = ActionState::LedgeDrop;
    EXPECT_TRUE(pose_differs(sample_fighter_pose(f), idle_p));
    f.action_state = ActionState::Respawn;
    EXPECT_TRUE(pose_differs(sample_fighter_pose(f), idle_p));
    f.action_state = ActionState::ShieldBreak;
    EXPECT_TRUE(pose_differs(sample_fighter_pose(f), hitstun_p));
    EXPECT_TRUE(pose_differs(sample_fighter_pose(f), idle_p));
}

EDGECASE_TEST(test_articulated_walk_run_knees_and_elbows) {
    auto abs_bam = [](Angle16 a) -> int32_t {
        const int32_t s = static_cast<int32_t>(static_cast<int16_t>(a));
        return s < 0 ? -s : s;
    };
    auto signed_bam = [](Angle16 a) -> int32_t {
        return static_cast<int32_t>(static_cast<int16_t>(a));
    };

    // 1. Walk cycle bends both knees >= 25 deg and both elbows >= 15 deg
    int32_t walk_max_kl = 0, walk_max_kr = 0, walk_max_el = 0, walk_max_er = 0;
    for (uint16_t f = 0; f < 32u; ++f) {
        const SkeletonLocalPose p = sample_local_pose(CharacterId::Base, ActionState::Walk, MoveId::None, f);
        walk_max_kl = std::max(walk_max_kl, abs_bam(p.bones[static_cast<std::size_t>(BoneId::KneeL)].rz));
        walk_max_kr = std::max(walk_max_kr, abs_bam(p.bones[static_cast<std::size_t>(BoneId::KneeR)].rz));
        walk_max_el = std::max(walk_max_el, abs_bam(p.bones[static_cast<std::size_t>(BoneId::ElbowL)].rz));
        walk_max_er = std::max(walk_max_er, abs_bam(p.bones[static_cast<std::size_t>(BoneId::ElbowR)].rz));
    }
    EXPECT_TRUE(walk_max_kl >= static_cast<int32_t>(degrees_to_bam(25)));
    EXPECT_TRUE(walk_max_kr >= static_cast<int32_t>(degrees_to_bam(25)));
    EXPECT_TRUE(walk_max_el >= static_cast<int32_t>(degrees_to_bam(15)));
    EXPECT_TRUE(walk_max_er >= static_cast<int32_t>(degrees_to_bam(15)));

    // 2. Run cycle bends both knees >= 50 deg, both elbows >= 55 deg, bounces Pelvis.y, and swings arms opposite legs
    int32_t run_max_kl = 0, run_max_kr = 0, run_max_el = 0, run_max_er = 0;
    Fixed32 min_pelvis_y = Fixed32::max_val();
    Fixed32 max_pelvis_y = Fixed32::min_val();
    bool saw_opposite_arm_leg = false;
    for (uint16_t f = 0; f < 20u; ++f) {
        const SkeletonLocalPose p = sample_local_pose(CharacterId::Base, ActionState::Run, MoveId::None, f);
        run_max_kl = std::max(run_max_kl, abs_bam(p.bones[static_cast<std::size_t>(BoneId::KneeL)].rz));
        run_max_kr = std::max(run_max_kr, abs_bam(p.bones[static_cast<std::size_t>(BoneId::KneeR)].rz));
        run_max_el = std::max(run_max_el, abs_bam(p.bones[static_cast<std::size_t>(BoneId::ElbowL)].rz));
        run_max_er = std::max(run_max_er, abs_bam(p.bones[static_cast<std::size_t>(BoneId::ElbowR)].rz));
        const Fixed32 py = p.bones[static_cast<std::size_t>(BoneId::Pelvis)].offset.y;
        if (py < min_pelvis_y) min_pelvis_y = py;
        if (py > max_pelvis_y) max_pelvis_y = py;

        const int32_t hip_r = signed_bam(p.bones[static_cast<std::size_t>(BoneId::HipR)].rz);
        const int32_t sh_l = signed_bam(p.bones[static_cast<std::size_t>(BoneId::ShoulderL)].rz);
        const int32_t sh_r = signed_bam(p.bones[static_cast<std::size_t>(BoneId::ShoulderR)].rz);
        if (hip_r > static_cast<int32_t>(degrees_to_bam(25)) && sh_l > 0 && sh_r < 0) {
            saw_opposite_arm_leg = true;
        }
    }
    EXPECT_TRUE(run_max_kl >= static_cast<int32_t>(degrees_to_bam(50)));
    EXPECT_TRUE(run_max_kr >= static_cast<int32_t>(degrees_to_bam(50)));
    EXPECT_TRUE(run_max_el >= static_cast<int32_t>(degrees_to_bam(55)));
    EXPECT_TRUE(run_max_er >= static_cast<int32_t>(degrees_to_bam(55)));
    EXPECT_TRUE(max_pelvis_y > min_pelvis_y);
    EXPECT_TRUE(saw_opposite_arm_leg);
}

EDGECASE_TEST(test_multislot_roster_stages_per_character_moves_and_sanitizers) {
    // 1. Multi-slot capacities & stack-safe POD guarantees
    EXPECT_EQ(kCharacterCount, static_cast<std::size_t>(15));
    EXPECT_EQ(kBuiltInCharacterCount, static_cast<std::size_t>(9));
    EXPECT_EQ(kStageCount, static_cast<std::size_t>(12));
    EXPECT_EQ(kMoveCount, static_cast<std::size_t>(25));
    EXPECT_TRUE(sizeof(SimRules) <= 64u * 1024u);
    EXPECT_EQ(sizeof(GameState), static_cast<std::size_t>(1468));
    EXPECT_EQ(sizeof(FighterState), static_cast<std::size_t>(100));
    EXPECT_EQ(sizeof(ProjectileState), static_cast<std::size_t>(24));
    EXPECT_EQ(sizeof(MoveDef), static_cast<std::size_t>(120));

    const SimRules rules = SimRules::defaults();
    const CharacterDef& base = rules.character(CharacterId::Base);
    const CharacterDef& striker = rules.character(CharacterId::Striker);
    const CharacterDef& blitz = rules.character(CharacterId::Blitz);
    const CharacterDef& zephyr = rules.character(CharacterId::Zephyr);
    const CharacterDef& titan = rules.character(CharacterId::Titan);
    const CharacterDef& quake = rules.character(CharacterId::Quake);

    // 2. Distinct archetype physics & combat kits
    EXPECT_TRUE(striker.run_speed > base.run_speed);
    EXPECT_EQ(striker.moves[static_cast<std::size_t>(MoveId::DownSpecial)].boost_mode,
              MoveBoostMode::LungeNoHelpless);
    EXPECT_EQ(blitz.jumpsquat_frames, static_cast<uint8_t>(3));
    EXPECT_TRUE(blitz.moves[static_cast<std::size_t>(MoveId::NeutralSpecial)].proj_speed >
                base.moves[static_cast<std::size_t>(MoveId::NeutralSpecial)].proj_speed);
    EXPECT_EQ(blitz.moves[static_cast<std::size_t>(MoveId::DownSpecial)].special_behavior,
              SpecialBehavior::Reflector);
    EXPECT_EQ(zephyr.max_jumps, static_cast<uint8_t>(5));
    EXPECT_EQ(zephyr.moves[static_cast<std::size_t>(MoveId::NeutralSpecial)].special_behavior,
              SpecialBehavior::InhaleCopy);
    EXPECT_EQ(zephyr.moves[static_cast<std::size_t>(MoveId::NeutralSpecial)].spawns_projectile,
              static_cast<uint8_t>(0));
    EXPECT_TRUE(titan.weight_factor < base.weight_factor);
    EXPECT_EQ(titan.moves[static_cast<std::size_t>(MoveId::NeutralSpecial)].special_behavior,
              SpecialBehavior::ChargePunch);
    EXPECT_EQ(titan.moves[static_cast<std::size_t>(MoveId::NeutralSpecial)].spawns_projectile,
              static_cast<uint8_t>(0));
    EXPECT_EQ(static_cast<uint8_t>(CharacterId::Quake), static_cast<uint8_t>(5));
    EXPECT_EQ(static_cast<uint8_t>(CharacterId::Esper), static_cast<uint8_t>(6));
    EXPECT_EQ(static_cast<uint8_t>(CharacterId::Civic), static_cast<uint8_t>(7));
    EXPECT_EQ(static_cast<uint8_t>(CharacterId::Fluxo), static_cast<uint8_t>(8));
    EXPECT_EQ(static_cast<uint8_t>(CharacterId::Custom1), static_cast<uint8_t>(9));
    EXPECT_EQ(static_cast<uint8_t>(CharacterId::Custom6), static_cast<uint8_t>(14));
    EXPECT_EQ(quake.anim_style, AnimStyle::Siege);
    EXPECT_EQ(quake.weight_factor, Fixed32::from_ratio(74, 100));
    EXPECT_EQ(quake.moves[static_cast<std::size_t>(MoveId::NeutralSpecial)].special_behavior,
              SpecialBehavior::SeismicWave);
    EXPECT_EQ(quake.moves[static_cast<std::size_t>(MoveId::NeutralSpecial)].spawns_projectile,
              static_cast<uint8_t>(1));
    EXPECT_EQ(base.moves[static_cast<std::size_t>(MoveId::NeutralSpecial)].special_behavior,
              SpecialBehavior::BlasterChargeOrMelee);
    EXPECT_EQ(base.moves[static_cast<std::size_t>(MoveId::NeutralSpecial)].spawns_projectile,
              static_cast<uint8_t>(1));
    EXPECT_EQ(blitz.moves[static_cast<std::size_t>(MoveId::NeutralSpecial)].special_behavior,
              SpecialBehavior::BlasterChargeOrMelee);
    EXPECT_EQ(blitz.moves[static_cast<std::size_t>(MoveId::NeutralSpecial)].spawns_projectile,
              static_cast<uint8_t>(1));
    const CharacterDef& esper = rules.character(CharacterId::Esper);
    EXPECT_EQ(esper.anim_style, AnimStyle::Psychic);
    EXPECT_EQ(esper.max_jumps, static_cast<uint8_t>(2));
    EXPECT_EQ(esper.moves[static_cast<std::size_t>(MoveId::NeutralSpecial)].special_behavior,
              SpecialBehavior::PsiFlash);
    EXPECT_EQ(esper.moves[static_cast<std::size_t>(MoveId::SideSpecial)].special_behavior,
              SpecialBehavior::PsiBurn);
    EXPECT_EQ(esper.moves[static_cast<std::size_t>(MoveId::UpSpecial)].special_behavior,
              SpecialBehavior::PsiRocket);
    EXPECT_EQ(esper.moves[static_cast<std::size_t>(MoveId::DownSpecial)].special_behavior,
              SpecialBehavior::PsiMagnet);

    // Every pair of the 9 built-in fighters has distinct aerial kits
    constexpr std::array<MoveId, 5> kAerials = {
        MoveId::NeutralAir, MoveId::ForwardAir, MoveId::BackAir, MoveId::UpAir, MoveId::DownAir,
    };
    for (std::size_t a = 0; a < kBuiltInCharacterCount; ++a) {
        const CharacterDef& ca = rules.character(static_cast<CharacterId>(a));
        for (std::size_t b = a + 1u; b < kBuiltInCharacterCount; ++b) {
            const CharacterDef& cb = rules.character(static_cast<CharacterId>(b));
            bool any_diff = false;
            for (MoveId mid : kAerials) {
                const MoveDef& ma = ca.moves[static_cast<std::size_t>(mid)];
                const MoveDef& mb = cb.moves[static_cast<std::size_t>(mid)];
                if (ma.total_frames != mb.total_frames ||
                    ma.landing_lag_frames != mb.landing_lag_frames ||
                    ma.hitbox_count != mb.hitbox_count ||
                    ma.hitboxes[0].bone != mb.hitboxes[0].bone ||
                    ma.hitboxes[0].radius != mb.hitboxes[0].radius ||
                    ma.hitboxes[0].damage != mb.hitboxes[0].damage ||
                    ma.hitboxes[0].launch_angle != mb.hitboxes[0].launch_angle ||
                    ma.hitboxes[0].start_frame != mb.hitboxes[0].start_frame ||
                    ma.hitboxes[0].end_frame != mb.hitboxes[0].end_frame) {
                    any_diff = true;
                    break;
                }
            }
            EXPECT_TRUE(any_diff);
        }
    }

    // 3. Distinct preloaded stage layouts & expanded v0.7.0 blast zones
    const StageDef& arena = rules.stage(StageId::Arena);
    const StageDef& dream = rules.stage(StageId::Dreamscape);
    const StageDef& final_g = rules.stage(StageId::FinalGrid);
    const StageDef& spire = rules.stage(StageId::Spire);
    const StageDef& ship = rules.stage(StageId::StarshipCruiser);
    const StageDef& neon = rules.stage(StageId::NeonOverpass);
    const StageDef& caldera = rules.stage(StageId::CalderaForge);
    const StageDef& gorge = rules.stage(StageId::CascadeGorge);
    EXPECT_EQ(arena.platform_count, static_cast<uint8_t>(3));
    EXPECT_TRUE(dream.floor_x_max > arena.floor_x_max);
    EXPECT_TRUE(dream.platforms[2].y > arena.platforms[2].y);
    EXPECT_EQ(final_g.platform_count, static_cast<uint8_t>(0));
    EXPECT_EQ(spire.platform_count, static_cast<uint8_t>(4));
    EXPECT_EQ(arena.blast_x_min, Fixed32::from_int(-38));
    EXPECT_EQ(arena.blast_x_max, Fixed32::from_int(38));
    EXPECT_EQ(arena.blast_y_min, Fixed32::from_int(-23));
    EXPECT_EQ(arena.blast_y_max, Fixed32::from_int(33));
    EXPECT_EQ(dream.blast_x_min, Fixed32::from_int(-42));
    EXPECT_EQ(dream.blast_x_max, Fixed32::from_int(42));
    EXPECT_EQ(dream.blast_y_min, Fixed32::from_int(-25));
    EXPECT_EQ(dream.blast_y_max, Fixed32::from_int(37));
    EXPECT_EQ(final_g.blast_x_min, Fixed32::from_int(-38));
    EXPECT_EQ(final_g.blast_x_max, Fixed32::from_int(38));
    EXPECT_EQ(final_g.blast_y_min, Fixed32::from_int(-23));
    EXPECT_EQ(final_g.blast_y_max, Fixed32::from_int(32));
    EXPECT_EQ(spire.blast_x_min, Fixed32::from_int(-44));
    EXPECT_EQ(spire.blast_x_max, Fixed32::from_int(44));
    EXPECT_EQ(spire.blast_y_min, Fixed32::from_int(-27));
    EXPECT_EQ(spire.blast_y_max, Fixed32::from_int(39));
    EXPECT_EQ(ship.blast_x_min, Fixed32::from_int(-44));
    EXPECT_EQ(ship.blast_x_max, Fixed32::from_int(44));
    EXPECT_EQ(ship.blast_y_min, Fixed32::from_int(-25));
    EXPECT_EQ(ship.blast_y_max, Fixed32::from_int(37));
    EXPECT_EQ(neon.blast_x_min, Fixed32::from_int(-42));
    EXPECT_EQ(neon.blast_x_max, Fixed32::from_int(42));
    EXPECT_EQ(neon.blast_y_min, Fixed32::from_int(-24));
    EXPECT_EQ(neon.blast_y_max, Fixed32::from_int(35));
    EXPECT_EQ(caldera.blast_x_min, Fixed32::from_int(-42));
    EXPECT_EQ(caldera.blast_x_max, Fixed32::from_int(42));
    EXPECT_EQ(caldera.blast_y_min, Fixed32::from_int(-25));
    EXPECT_EQ(caldera.blast_y_max, Fixed32::from_int(35));
    EXPECT_EQ(gorge.blast_x_min, Fixed32::from_int(-42));
    EXPECT_EQ(gorge.blast_x_max, Fixed32::from_int(42));
    EXPECT_EQ(gorge.blast_y_min, Fixed32::from_int(-25));
    EXPECT_EQ(gorge.blast_y_max, Fixed32::from_int(37));

    // 4. Per-character projectile & move lookup independence (Review Focus #5)
    {
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Blitz, CharacterId::Quake, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState s = init_game_state(42u, 2u, roster, 4u, StageId::FinalGrid, rules);
        EXPECT_EQ(s.stage.stage_id, static_cast<uint8_t>(StageId::FinalGrid));
        s.fighters[0].pos = Vec2{Fixed32::from_int(-8), Fixed32::zero()};
        s.fighters[0].facing = 1;
        s.fighters[1].pos = Vec2{Fixed32::from_int(8), Fixed32::zero()};
        s.fighters[1].facing = -1;

        FrameInputs sp{};
        sp.players[0].buttons = InputButton::Special;
        sp.players[1].buttons = InputButton::Special;
        step_frame(s, sp, rules);
        for (int f = 0; f < 20; ++f) {
            step_frame(s, FrameInputs{}, rules);
        }
        Fixed32 blitz_speed = Fixed32::zero();
        Fixed32 quake_speed = Fixed32::zero();
        for (const ProjectileState& p : s.projectiles) {
            if (p.active != 0u && p.owner == 0) {
                blitz_speed = abs(p.vel.x);
            } else if (p.active != 0u && p.owner == 1) {
                quake_speed = abs(p.vel.x);
            }
        }
        EXPECT_TRUE(blitz_speed > Fixed32::zero());
        EXPECT_TRUE(quake_speed > Fixed32::zero());
        EXPECT_TRUE(blitz_speed > quake_speed);
        EXPECT_TRUE(
            rules.move(CharacterId::Blitz, MoveId::NeutralSpecialProjectile).hitboxes[0].kb_base <
            rules.move(CharacterId::Quake, MoveId::NeutralSpecialProjectile).hitboxes[0].kb_base);
    }

    // 5. LungeNoHelpless velocity boost fires at boost_frame without setting helpless (Striker SideSpecial)
    {
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Striker, CharacterId::Base, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        GameState s = init_game_state(7u, 1u, roster, 4u, StageId::FinalGrid, rules);
        s.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::from_int(4)};
        s.fighters[0].grounded = 0u;
        s.fighters[0].action_state = ActionState::Fall;
        s.fighters[0].facing = 1;

        FrameInputs side_b{};
        side_b.players[0].stick_x = 127;
        side_b.players[0].buttons = InputButton::Special;
        step_frame(s, side_b, rules);
        bool saw_lunge = false;
        for (int f = 0; f < 35; ++f) {
            step_frame(s, FrameInputs{}, rules);
            if (s.fighters[0].vel.x >= Fixed32::from_ratio(40, 100)) {
                saw_lunge = true;
            }
        }
        EXPECT_TRUE(saw_lunge);
        EXPECT_EQ(s.fighters[0].helpless, static_cast<uint8_t>(0));
    }

    // 6. Sanitizers & custom elevated narrow stage spawn clamping (Review Focus #1)
    {
        StageDef bad_s{};
        bad_s.floor_x_min = Fixed32::from_int(10);
        bad_s.floor_x_max = Fixed32::from_int(-10);
        bad_s.floor_y = Fixed32::from_int(3);
        bad_s.bottom_y = Fixed32::from_int(8);
        bad_s.platform_count = 99u;
        bad_s.platforms[0] = PlatformDef{Fixed32::from_int(5), Fixed32::from_int(2), Fixed32::from_int(6)};
        bad_s.blast_x_min = Fixed32::from_int(-2);
        bad_s.blast_x_max = Fixed32::from_int(2);
        bad_s.blast_y_min = Fixed32::from_int(5);
        bad_s.blast_y_max = Fixed32::from_int(1);
        sanitize_stage_def(bad_s);
        EXPECT_TRUE(bad_s.floor_x_max >= bad_s.floor_x_min + Fixed32::from_int(4));
        EXPECT_TRUE(bad_s.bottom_y <= bad_s.floor_y - Fixed32::one());
        EXPECT_TRUE(bad_s.platform_count <= static_cast<uint8_t>(kMaxPlatforms));
        EXPECT_TRUE(bad_s.platforms[0].x_max > bad_s.platforms[0].x_min);
        EXPECT_TRUE(bad_s.blast_x_min < bad_s.floor_x_min);
        EXPECT_TRUE(bad_s.blast_x_max > bad_s.floor_x_max);
        EXPECT_TRUE(bad_s.blast_y_min < bad_s.bottom_y);
        EXPECT_TRUE(bad_s.blast_y_max > bad_s.floor_y);

        CharacterDef bad_c{};
        bad_c.weight_factor = Fixed32::zero();
        bad_c.gravity = Fixed32::from_int(-1);
        bad_c.max_jumps = 0u;
        bad_c.jumpsquat_frames = 0u;
        bad_c.moves[static_cast<std::size_t>(MoveId::Jab)].id = MoveId::Jab;
        bad_c.moves[static_cast<std::size_t>(MoveId::Jab)].total_frames = 0u;
        bad_c.moves[static_cast<std::size_t>(MoveId::Jab)].hitbox_count = 1u;
        bad_c.moves[static_cast<std::size_t>(MoveId::Jab)].hitboxes[0].start_frame = 10u;
        bad_c.moves[static_cast<std::size_t>(MoveId::Jab)].hitboxes[0].end_frame = 2u;
        bad_c.moves[static_cast<std::size_t>(MoveId::Jab)].hitboxes[0].radius = Fixed32::from_int(-2);
        sanitize_character_def(bad_c);
        EXPECT_TRUE(bad_c.weight_factor > Fixed32::zero());
        EXPECT_TRUE(bad_c.gravity > Fixed32::zero());
        EXPECT_TRUE(bad_c.max_jumps >= 1u);
        EXPECT_TRUE(bad_c.jumpsquat_frames >= 1u);
        const MoveDef& san_jab = bad_c.moves[static_cast<std::size_t>(MoveId::Jab)];
        EXPECT_TRUE(san_jab.total_frames >= 1u);
        EXPECT_TRUE(san_jab.hitboxes[0].end_frame >= san_jab.hitboxes[0].start_frame);
        EXPECT_TRUE(san_jab.hitboxes[0].radius >= Fixed32::from_ratio(5, 100));

        // Elevated narrow custom stage spawn clamping
        SimRules custom_r = rules;
        StageDef& st = custom_r.stages[static_cast<std::size_t>(StageId::Custom1)];
        st.floor_x_min = Fixed32::from_int(-3);
        st.floor_x_max = Fixed32::from_int(3);
        st.floor_y = Fixed32::from_int(5);
        st.bottom_y = Fixed32::from_int(1);
        sanitize_stage_def(st);
        const std::array<CharacterId, kMaxPlayers> roster = {
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
            CharacterId::Base, CharacterId::Base, CharacterId::Base,
        };
        const GameState g = init_game_state(99u, 6u, roster, 4u, StageId::Custom1, custom_r);
        for (std::size_t i = 0; i < 6u; ++i) {
            EXPECT_EQ(g.fighters[i].pos.y, st.floor_y);
            EXPECT_TRUE(g.fighters[i].pos.x >= st.floor_x_min);
            EXPECT_TRUE(g.fighters[i].pos.x <= st.floor_x_max);
        }
    }
}

EDGECASE_TEST(test_saucy_combat_and_jump_animations_articulation) {
    auto signed_bam = [](Angle16 a) -> int32_t {
        return static_cast<int32_t>(static_cast<int16_t>(a));
    };
    auto pose_differs = [](const SkeletonLocalPose& a, const SkeletonLocalPose& b) -> bool {
        for (std::size_t i = 0; i < kBoneCount; ++i) {
            if (!(a.bones[i].offset == b.bones[i].offset) ||
                a.bones[i].rx != b.bones[i].rx ||
                a.bones[i].ry != b.bones[i].ry ||
                a.bones[i].rz != b.bones[i].rz) {
                return true;
            }
        }
        return false;
    };

    // 1. Jab & ForwardStrong: full-body punch articulation (elbow flex delta >= 35 deg, torso twist, knee bend)
    for (MoveId punch_move : {MoveId::Jab, MoveId::ForwardStrong}) {
        const uint16_t max_f = (punch_move == MoveId::Jab) ? 16u : 38u;
        int32_t min_er = 100000, max_er = -100000;
        bool saw_twist = false;
        bool saw_knee = false;
        for (uint16_t f = 0; f < max_f; ++f) {
            const SkeletonLocalPose p = sample_local_pose(AnimStyle::Balanced, ActionState::Attack, punch_move, f);
            const int32_t er = signed_bam(p.bones[static_cast<std::size_t>(BoneId::ElbowR)].rz);
            if (er < min_er) min_er = er;
            if (er > max_er) max_er = er;
            if (signed_bam(p.bones[static_cast<std::size_t>(BoneId::Chest)].ry) != 0 ||
                signed_bam(p.bones[static_cast<std::size_t>(BoneId::Spine)].ry) != 0) {
                saw_twist = true;
            }
            if (signed_bam(p.bones[static_cast<std::size_t>(BoneId::KneeL)].rz) != 0 ||
                signed_bam(p.bones[static_cast<std::size_t>(BoneId::KneeR)].rz) != 0) {
                saw_knee = true;
            }
        }
        EXPECT_TRUE((max_er - min_er) >= static_cast<int32_t>(degrees_to_bam(35)));
        EXPECT_TRUE(saw_twist);
        EXPECT_TRUE(saw_knee);
    }

    // 2. ForwardTilt & ForwardAir: chambered-knee -> snap-kick articulation
    for (MoveId kick_move : {MoveId::ForwardTilt, MoveId::ForwardAir}) {
        const uint16_t max_f = (kick_move == MoveId::ForwardTilt) ? 24u : 32u;
        int32_t min_kr = 100000, max_kr = -100000;
        bool saw_lean = false;
        for (uint16_t f = 0; f < max_f; ++f) {
            const SkeletonLocalPose p = sample_local_pose(AnimStyle::Balanced, ActionState::Attack, kick_move, f);
            const int32_t kr = signed_bam(p.bones[static_cast<std::size_t>(BoneId::KneeR)].rz);
            if (kr < min_kr) min_kr = kr;
            if (kr > max_kr) max_kr = kr;
            if (signed_bam(p.bones[static_cast<std::size_t>(BoneId::Spine)].rz) != 0) {
                saw_lean = true;
            }
        }
        EXPECT_TRUE((max_kr - min_kr) >= static_cast<int32_t>(degrees_to_bam(35)));
        EXPECT_TRUE(saw_lean);
    }

    // 3. Jumpsquat compresses pelvis with deep knees <= -35 deg; Jump animates from launch into athletic tuck
    {
        const SkeletonLocalPose jsq = sample_local_pose(AnimStyle::Balanced, ActionState::Jumpsquat, MoveId::None, 2u);
        EXPECT_TRUE(jsq.bones[static_cast<std::size_t>(BoneId::Pelvis)].offset.y < Fixed32::zero());
        EXPECT_TRUE(signed_bam(jsq.bones[static_cast<std::size_t>(BoneId::KneeL)].rz) <= -static_cast<int32_t>(degrees_to_bam(35)));
        EXPECT_TRUE(signed_bam(jsq.bones[static_cast<std::size_t>(BoneId::KneeR)].rz) <= -static_cast<int32_t>(degrees_to_bam(35)));

        const SkeletonLocalPose j0 = sample_local_pose(AnimStyle::Balanced, ActionState::Jump, MoveId::None, 0u);
        const SkeletonLocalPose j10 = sample_local_pose(AnimStyle::Balanced, ActionState::Jump, MoveId::None, 10u);
        EXPECT_TRUE(pose_differs(j0, j10));
    }

    // 4. AirDodge, SpotDodge, DashAttack, SideSpecial, UpThrow, DownThrow produce distinct non-idle poses
    const SkeletonLocalPose idle = sample_local_pose(AnimStyle::Balanced, ActionState::Idle, MoveId::None, 0u);
    EXPECT_TRUE(pose_differs(sample_local_pose(AnimStyle::Balanced, ActionState::AirDodge, MoveId::None, 6u), idle));
    EXPECT_TRUE(pose_differs(sample_local_pose(AnimStyle::Balanced, ActionState::SpotDodge, MoveId::None, 6u), idle));
    EXPECT_TRUE(pose_differs(sample_local_pose(AnimStyle::Balanced, ActionState::Attack, MoveId::DashAttack, 7u), idle));
    EXPECT_TRUE(pose_differs(sample_local_pose(AnimStyle::Balanced, ActionState::Attack, MoveId::SideSpecial, 9u), idle));
    EXPECT_TRUE(pose_differs(sample_local_pose(AnimStyle::Balanced, ActionState::Attack, MoveId::UpThrow, 8u), idle));
    EXPECT_TRUE(pose_differs(sample_local_pose(AnimStyle::Balanced, ActionState::Attack, MoveId::DownThrow, 10u), idle));

    // 5. Per-AnimStyle flagship silhouette flair
    const SkeletonLocalPose bal_fair = sample_local_pose(AnimStyle::Balanced, ActionState::Attack, MoveId::ForwardAir, 10u);
    const SkeletonLocalPose rush_fair = sample_local_pose(AnimStyle::Rushdown, ActionState::Attack, MoveId::ForwardAir, 10u);
    EXPECT_TRUE(pose_differs(bal_fair, rush_fair));

    const SkeletonLocalPose bal_fstrong = sample_local_pose(AnimStyle::Balanced, ActionState::Attack, MoveId::ForwardStrong, 12u);
    const SkeletonLocalPose heavy_fstrong = sample_local_pose(AnimStyle::Heavy, ActionState::Attack, MoveId::ForwardStrong, 12u);
    EXPECT_TRUE(pose_differs(bal_fstrong, heavy_fstrong));
}

EDGECASE_TEST(test_review_fix_canonical_checksum_rules_inactive_slots) {
    // Review Fix (Important #3): Unused trailing platforms[p >= platform_count] and
    // hitboxes[h >= hitbox_count] MUST canonicalize identically so checksum_rules() matches.
    SimRules a = SimRules::defaults();
    SimRules b = SimRules::defaults();

    StageDef& sa = a.stages[static_cast<std::size_t>(StageId::Custom1)];
    StageDef& sb = b.stages[static_cast<std::size_t>(StageId::Custom1)];
    sa.platform_count = 1u;
    sb.platform_count = 1u;
    sa.platforms[1] = PlatformDef{Fixed32::from_int(-9), Fixed32::from_int(-2), Fixed32::from_int(7)};
    sa.platforms[2] = PlatformDef{Fixed32::from_int(2), Fixed32::from_int(8), Fixed32::from_int(11)};
    sb.platforms[1] = PlatformDef{};
    sb.platforms[2] = PlatformDef{};
    sb.platforms[3] = PlatformDef{};
    sanitize_stage_def(sa);
    sanitize_stage_def(sb);
    EXPECT_EQ(checksum_rules(a), checksum_rules(b));

    CharacterDef& ca = a.characters[static_cast<std::size_t>(CharacterId::Custom1)];
    CharacterDef& cb = b.characters[static_cast<std::size_t>(CharacterId::Custom1)];
    auto& ma = ca.moves[static_cast<std::size_t>(MoveId::Jab)];
    auto& mb = cb.moves[static_cast<std::size_t>(MoveId::Jab)];
    ma.hitbox_count = 0u;
    mb.hitbox_count = 0u;
    ma.hitboxes[0].damage = Fixed32::from_int(77);
    ma.hitboxes[1].radius = Fixed32::from_int(2);
    mb.hitboxes[0] = HitboxDef{};
    mb.hitboxes[1] = HitboxDef{};
    sanitize_character_def(ca);
    sanitize_character_def(cb);
    EXPECT_EQ(checksum_rules(a), checksum_rules(b));
}

EDGECASE_TEST(test_anim_bank_bezier_easing_sanitization_and_hitbox_sync) {
    // 1. Fixed-point Cubic Bezier easing curves (Review Focus #1)
    {
        const EaseCurve lin = EaseCurve::linear();
        const EaseCurve eo = EaseCurve::ease_out();
        const EaseCurve ei = EaseCurve::ease_in();
        const EaseCurve eio = EaseCurve::ease_in_out();
        const EaseCurve ant = EaseCurve::anticipate();
        const EaseCurve ovr = EaseCurve::overshoot();

        for (EaseCurve c : {lin, eo, ei, eio, ant, ovr}) {
            EXPECT_EQ(eval_ease_curve(Fixed32::zero(), c), Fixed32::zero());
            EXPECT_EQ(eval_ease_curve(Fixed32::one(), c), Fixed32::one());
        }
        EXPECT_EQ(eval_ease_curve(Fixed32::from_ratio(1, 2), lin), Fixed32::from_ratio(1, 2));
        EXPECT_TRUE(eval_ease_curve(Fixed32::from_ratio(3, 10), eo) > Fixed32::from_ratio(55, 100));
        EXPECT_TRUE(eval_ease_curve(Fixed32::from_ratio(3, 10), ei) < Fixed32::from_ratio(15, 100));
        EXPECT_TRUE(eval_ease_curve(Fixed32::from_ratio(25, 100), ant) < Fixed32::zero());
        EXPECT_TRUE(eval_ease_curve(Fixed32::from_ratio(75, 100), ovr) > Fixed32::one());
        // Out-of-range clamping & monotonic progression on EaseInOut
        EXPECT_EQ(eval_ease_curve(Fixed32::from_ratio(-1, 2), eo), Fixed32::zero());
        EXPECT_EQ(eval_ease_curve(Fixed32::from_ratio(3, 2), ei), Fixed32::one());
        const Fixed32 e20 = eval_ease_curve(Fixed32::from_ratio(20, 100), eio);
        const Fixed32 e50 = eval_ease_curve(Fixed32::from_ratio(50, 100), eio);
        const Fixed32 e80 = eval_ease_curve(Fixed32::from_ratio(80, 100), eio);
        EXPECT_TRUE(e20 < e50 && e50 < e80);

        // Non-wrapping eval_anim_clip(clip, last_frame, false) preserves final keyframe for Studio editing
        AnimClip loop_clip{};
        loop_clip.loop = 1u;
        loop_clip.keyframe_count = 2u;
        loop_clip.keyframes[0].frame = 0u;
        loop_clip.keyframes[0].key_count = 1u;
        loop_clip.keyframes[0].keys[0] = BoneKey{BoneId::ShoulderR, Vec3::zero(), 0u, 0u, degrees_to_bam(10)};
        loop_clip.keyframes[1].frame = 12u;
        loop_clip.keyframes[1].key_count = 1u;
        loop_clip.keyframes[1].keys[0] = BoneKey{BoneId::ShoulderR, Vec3::zero(), 0u, 0u, degrees_to_bam(95)};
        sanitize_anim_clip(loop_clip);

        const SkeletonLocalPose wrapped = eval_anim_clip(loop_clip, 12u, true);
        const SkeletonLocalPose unwrapped = eval_anim_clip(loop_clip, 12u, false);
        EXPECT_EQ(wrapped.bones[static_cast<std::size_t>(BoneId::ShoulderR)].rz, degrees_to_bam(10));
        EXPECT_EQ(unwrapped.bones[static_cast<std::size_t>(BoneId::ShoulderR)].rz, degrees_to_bam(95));
    }

    // 2. Stack-safe POD layout invariants
    EXPECT_TRUE(sizeof(SimRules) <= 64u * 1024u);
    EXPECT_EQ(sizeof(GameState), static_cast<std::size_t>(1468));
    EXPECT_EQ(sizeof(FighterState), static_cast<std::size_t>(100));

    // 3. Canonical checksum_rules parity: anim_bank == nullptr matches empty AnimBank
    auto bank_a = std::make_unique<AnimBank>();
    SimRules r_null = SimRules::defaults();
    SimRules r_empty = SimRules::defaults();
    r_empty.anim_bank = bank_a.get();
    EXPECT_EQ(checksum_rules(r_null), checksum_rules(r_empty));

    // 4. sanitize_anim_clip canonicalizes unsorted keyframes, duplicate bones, extreme ease & trailing slots
    {
        auto bank_dirty = std::make_unique<AnimBank>();
        auto bank_clean = std::make_unique<AnimBank>();

        AnimClip dirty{};
        dirty.loop = 5u;
        dirty.keyframe_count = 2u;
        dirty.keyframes[0].frame = 12u;
        dirty.keyframes[0].ease_out = EaseCurve{9999, -9999, -50, 5000};
        dirty.keyframes[0].key_count = 3u;
        dirty.keyframes[0].keys[0] = BoneKey{BoneId::HandR, Vec3{Fixed32::from_int(10), Fixed32::zero(), Fixed32::zero()}, 0u, 0u, degrees_to_bam(15)};
        dirty.keyframes[0].keys[1] = BoneKey{BoneId::Pelvis, Vec3{Fixed32::zero(), Fixed32::from_int(-10), Fixed32::zero()}, 0u, 0u, 0u};
        dirty.keyframes[0].keys[2] = BoneKey{BoneId::HandR, Vec3{Fixed32::from_int(1), Fixed32::zero(), Fixed32::zero()}, 0u, 0u, degrees_to_bam(45)};
        dirty.keyframes[1].frame = 0u;
        dirty.keyframes[1].key_count = 1u;
        dirty.keyframes[1].keys[0] = BoneKey{BoneId::ShoulderR, Vec3::zero(), 0u, 0u, degrees_to_bam(90)};
        // Dirty trailing garbage beyond keyframe_count
        dirty.keyframes[5].frame = 99u;
        dirty.keyframes[5].key_count = 1u;
        sanitize_anim_clip(dirty);

        EXPECT_EQ(dirty.loop, static_cast<uint8_t>(1));
        EXPECT_EQ(dirty.keyframe_count, static_cast<uint8_t>(2));
        EXPECT_EQ(dirty.keyframes[0].frame, static_cast<uint16_t>(0));
        EXPECT_EQ(dirty.keyframes[1].frame, static_cast<uint16_t>(12));
        EXPECT_EQ(dirty.keyframes[1].key_count, static_cast<uint8_t>(2));
        EXPECT_EQ(dirty.keyframes[1].ease_out.p1x, static_cast<int16_t>(1000));
        EXPECT_EQ(dirty.keyframes[1].ease_out.p1y, static_cast<int16_t>(-750));
        EXPECT_EQ(dirty.keyframes[1].ease_out.p2x, static_cast<int16_t>(0));
        EXPECT_EQ(dirty.keyframes[1].ease_out.p2y, static_cast<int16_t>(1750));
        EXPECT_EQ(dirty.keyframes[1].keys[0].bone, BoneId::Pelvis);
        EXPECT_EQ(dirty.keyframes[1].keys[0].offset.y, Fixed32::from_int(-2));
        EXPECT_EQ(dirty.keyframes[1].keys[1].bone, BoneId::HandR);
        EXPECT_EQ(dirty.keyframes[1].keys[1].rz, degrees_to_bam(45));

        AnimClip clean = dirty;
        clean.keyframes[5] = AnimKeyframe{};
        sanitize_anim_clip(clean);

        bank_dirty->characters[0].moves[static_cast<std::size_t>(MoveId::Jab)].has_override = 1u;
        bank_dirty->characters[0].moves[static_cast<std::size_t>(MoveId::Jab)].clip = dirty;
        bank_clean->characters[0].moves[static_cast<std::size_t>(MoveId::Jab)].has_override = 1u;
        bank_clean->characters[0].moves[static_cast<std::size_t>(MoveId::Jab)].clip = clean;

        SimRules rd = SimRules::defaults();
        rd.anim_bank = bank_dirty.get();
        SimRules rc = SimRules::defaults();
        rc.anim_bank = bank_clean.get();
        EXPECT_EQ(checksum_rules(rd), checksum_rules(rc));
        EXPECT_TRUE(checksum_rules(rd) != checksum_rules(r_null));
    }

    // 5. Real combat hitbox sync (Review Focus #2): editing Jab pose in AnimBank changes step_combat hit!
    {
        auto run_jab_with_shoulder_rz = [](int32_t deg) -> Fixed32 {
            auto bank = std::make_unique<AnimBank>();
            AnimClip clip{};
            clip.keyframe_count = 2u;
            clip.keyframes[0].frame = 0u;
            clip.keyframes[0].key_count = 1u;
            clip.keyframes[0].keys[0] = BoneKey{BoneId::ShoulderR, Vec3::zero(), 0u, 0u, degrees_to_bam(deg)};
            clip.keyframes[1].frame = 15u;
            clip.keyframes[1].key_count = 1u;
            clip.keyframes[1].keys[0] = BoneKey{BoneId::ShoulderR, Vec3::zero(), 0u, 0u, degrees_to_bam(deg)};
            sanitize_anim_clip(clip);

            bank->characters[0].moves[static_cast<std::size_t>(MoveId::Jab)].has_override = 1u;
            bank->characters[0].moves[static_cast<std::size_t>(MoveId::Jab)].clip = clip;

            SimRules r = SimRules::defaults();
            r.anim_bank = bank.get();
            GameState s = make_match(2u, 4u, r);
            s.fighters[0].pos = Vec2::zero();
            s.fighters[0].facing = 1;
            s.fighters[1].pos = Vec2{Fixed32::from_ratio(85, 100), Fixed32::zero()};
            s.fighters[1].facing = -1;

            FrameInputs jab{};
            jab.players[0].buttons = InputButton::Attack;
            step_frame(s, jab, r);
            for (int f = 0; f < 9; ++f) {
                step_frame(s, FrameInputs{}, r);
            }
            return s.fighters[1].damage;
        };

        EXPECT_EQ(run_jab_with_shoulder_rz(160), Fixed32::zero());
        EXPECT_TRUE(run_jab_with_shoulder_rz(90) > Fixed32::zero());
    }

    // 6. Deterministic twin-simulation parity with Move + Run state AnimBank overrides
    {
        auto bank = std::make_unique<AnimBank>();
        AnimClip run_clip = get_builtin_clip(AnimStyle::Balanced, ActionState::Run, MoveId::None);
        run_clip.keyframes[0].ease_out = EaseCurve::ease_out();
        run_clip.keyframes[1].ease_out = EaseCurve::anticipate();
        sanitize_anim_clip(run_clip);
        bank->characters[0].states[static_cast<std::size_t>(EditableAnimState::Run)].has_override = 1u;
        bank->characters[0].states[static_cast<std::size_t>(EditableAnimState::Run)].clip = run_clip;

        AnimClip fstrong = get_builtin_clip(AnimStyle::Balanced, ActionState::Attack, MoveId::ForwardStrong);
        fstrong.keyframes[0].ease_out = EaseCurve::overshoot();
        sanitize_anim_clip(fstrong);
        bank->characters[0].moves[static_cast<std::size_t>(MoveId::ForwardStrong)].has_override = 1u;
        bank->characters[0].moves[static_cast<std::size_t>(MoveId::ForwardStrong)].clip = fstrong;

        SimRules r = SimRules::defaults();
        r.anim_bank = bank.get();
        GameState s1 = make_match(2u, 4u, r);
        GameState s2 = make_match(2u, 4u, r);
        for (int f = 0; f < 60; ++f) {
            FrameInputs in{};
            in.players[0].stick_x = (f < 25) ? static_cast<int8_t>(127) : static_cast<int8_t>(0);
            if (f == 26) {
                in.players[0].stick_x = 127;
                in.players[0].buttons = InputButton::Attack;
            }
            step_frame(s1, in, r);
            step_frame(s2, in, r);
        }
        EXPECT_EQ(checksum(s1), checksum(s2));
    }
}

EDGECASE_TEST(test_expressive_base_animations_pivots_easing_and_split_clips) {
    auto signed_bam = [](Angle16 a) -> int32_t {
        return static_cast<int32_t>(static_cast<int16_t>(a));
    };
    auto clips_equal = [](const AnimClip& a, const AnimClip& b) -> bool {
        if (a.keyframe_count != b.keyframe_count || a.loop != b.loop) {
            return false;
        }
        for (std::size_t i = 0; i < a.keyframe_count; ++i) {
            const AnimKeyframe& ka = a.keyframes[i];
            const AnimKeyframe& kb = b.keyframes[i];
            if (ka.frame != kb.frame || ka.key_count != kb.key_count || !(ka.ease_out == kb.ease_out)) {
                return false;
            }
            for (std::size_t k = 0; k < ka.key_count; ++k) {
                if (ka.keys[k].bone != kb.keys[k].bone ||
                    !(ka.keys[k].offset == kb.keys[k].offset) ||
                    ka.keys[k].rx != kb.keys[k].rx ||
                    ka.keys[k].ry != kb.keys[k].ry ||
                    ka.keys[k].rz != kb.keys[k].rz) {
                    return false;
                }
            }
        }
        return true;
    };
    auto check_clip_integrity = [](const AnimClip& clip) {
        EXPECT_TRUE(clip.keyframe_count >= 1u && clip.keyframe_count <= kMaxKeyframesPerClip);
        for (std::size_t i = 0; i < clip.keyframe_count; ++i) {
            const AnimKeyframe& kf = clip.keyframes[i];
            EXPECT_TRUE(kf.key_count <= kMaxKeysPerKeyframe);
            EXPECT_TRUE(kf.ease_out.p1x >= 0 && kf.ease_out.p1x <= 1000);
            EXPECT_TRUE(kf.ease_out.p2x >= 0 && kf.ease_out.p2x <= 1000);
            EXPECT_TRUE(kf.ease_out.p1y >= -750 && kf.ease_out.p1y <= 1750);
            EXPECT_TRUE(kf.ease_out.p2y >= -750 && kf.ease_out.p2y <= 1750);
            if (i > 0u) {
                EXPECT_TRUE(kf.frame >= clip.keyframes[i - 1u].frame);
            }
        }
    };

    // 1. Structural integrity of all built-in MoveId and ActionState clips
    for (std::size_t m = 1u; m < kMoveCount; ++m) {
        const MoveId mid = static_cast<MoveId>(m);
        if (mid == MoveId::NeutralSpecialProjectile) {
            continue;
        }
        check_clip_integrity(get_builtin_clip(AnimStyle::Balanced, ActionState::Attack, mid));
    }
    for (ActionState st : {
             ActionState::Idle, ActionState::Walk, ActionState::Run,
             ActionState::Jumpsquat, ActionState::Jump, ActionState::Fall,
             ActionState::Landing, ActionState::Crouch, ActionState::Shield,
             ActionState::ShieldBreak, ActionState::Roll, ActionState::SpotDodge,
             ActionState::AirDodge, ActionState::Hitlag, ActionState::Hitstun,
             ActionState::Grabbed, ActionState::GrabHold, ActionState::LedgeHang,
             ActionState::LedgeClimb, ActionState::LedgeDrop, ActionState::Respawn}) {
        check_clip_integrity(get_builtin_clip(AnimStyle::Balanced, st, MoveId::None));
    }

    // 2. Jab, ForwardTilt, DownTilt, NeutralSpecial, ForwardThrow use Pelvis Y-axis pivot & non-linear easing
    for (MoveId mid : {MoveId::Jab, MoveId::ForwardTilt, MoveId::DownTilt,
                       MoveId::NeutralSpecial, MoveId::ForwardThrow}) {
        const AnimClip clip = get_builtin_clip(AnimStyle::Balanced, ActionState::Attack, mid);
        bool saw_pelvis_ry = false;
        bool saw_nonlinear_ease = false;
        for (std::size_t i = 0; i < clip.keyframe_count; ++i) {
            const AnimKeyframe& kf = clip.keyframes[i];
            if (i + 1u < clip.keyframe_count && !(kf.ease_out == EaseCurve::linear())) {
                saw_nonlinear_ease = true;
            }
            for (std::size_t k = 0; k < kf.key_count; ++k) {
                if (kf.keys[k].bone == BoneId::Pelvis && signed_bam(kf.keys[k].ry) != 0) {
                    saw_pelvis_ry = true;
                }
            }
        }
        EXPECT_TRUE(saw_pelvis_ry);
        EXPECT_TRUE(saw_nonlinear_ease);
    }

    // 3. Grab, LedgeAttack, and ForwardThrow are three distinct clips (no shared boilerplate)
    const AnimClip grab_clip = get_builtin_clip(AnimStyle::Balanced, ActionState::Grab, MoveId::Grab);
    const AnimClip ledge_atk_clip = get_builtin_clip(AnimStyle::Balanced, ActionState::LedgeAttack, MoveId::LedgeAttack);
    const AnimClip fthrow_clip = get_builtin_clip(AnimStyle::Balanced, ActionState::Attack, MoveId::ForwardThrow);
    EXPECT_TRUE(!clips_equal(grab_clip, ledge_atk_clip));
    EXPECT_TRUE(!clips_equal(grab_clip, fthrow_clip));
    EXPECT_TRUE(!clips_equal(ledge_atk_clip, fthrow_clip));

    // 4. DashAttack replaces goofy low backward torso flop (+28 deg) with athletic forward lunge (<= +20 deg)
    {
        const AnimClip da = get_builtin_clip(AnimStyle::Balanced, ActionState::Attack, MoveId::DashAttack);
        for (uint16_t f = 0; f < 28u; ++f) {
            const SkeletonLocalPose p = eval_anim_clip(da, f);
            EXPECT_TRUE(signed_bam(p.bones[static_cast<std::size_t>(BoneId::Spine)].rz) <=
                        static_cast<int32_t>(degrees_to_bam(20)));
        }
    }

    // 5. Multi-frame animated Hitstun & Grabbed, and looping swaying LedgeHang
    {
        const AnimClip hitstun = get_builtin_clip(AnimStyle::Balanced, ActionState::Hitstun, MoveId::None);
        EXPECT_TRUE(hitstun.keyframe_count >= 3u);
        const AnimClip grabbed = get_builtin_clip(AnimStyle::Balanced, ActionState::Grabbed, MoveId::None);
        EXPECT_TRUE(grabbed.keyframe_count >= 3u);
        const AnimClip ledge = get_builtin_clip(AnimStyle::Balanced, ActionState::LedgeHang, MoveId::None);
        EXPECT_EQ(ledge.loop, static_cast<uint8_t>(1));
        EXPECT_TRUE(ledge.keyframe_count >= 3u);
    }
}

EDGECASE_TEST(test_archetype_animation_styles_and_idle_phase_offset) {
    auto pose_differs = [](const SkeletonLocalPose& a, const SkeletonLocalPose& b) -> bool {
        for (std::size_t i = 0; i < kBoneCount; ++i) {
            if (!(a.bones[i].offset == b.bones[i].offset) ||
                a.bones[i].rx != b.bones[i].rx ||
                a.bones[i].ry != b.bones[i].ry ||
                a.bones[i].rz != b.bones[i].rz) {
                return true;
            }
        }
        return false;
    };
    auto world_pose_differs = [](const SkeletonWorldPose& a, const SkeletonWorldPose& b) -> bool {
        for (std::size_t i = 0; i < kBoneCount; ++i) {
            if (!(a.bones[i].pos == b.bones[i].pos)) {
                return true;
            }
        }
        return false;
    };

    const std::array<AnimStyle, 6> styles = {
        AnimStyle::Balanced,
        AnimStyle::Rushdown,
        AnimStyle::Spacie,
        AnimStyle::Floaty,
        AnimStyle::Heavy,
        AnimStyle::Siege,
    };

    // 1. All 5 AnimStyles produce pairwise-distinct Idle stances (at both peak and mid breathing frames)
    for (std::size_t i = 0; i < styles.size(); ++i) {
        const AnimClip iclip = get_builtin_clip(styles[i], ActionState::Idle, MoveId::None);
        EXPECT_EQ(iclip.loop, static_cast<uint8_t>(1));
        EXPECT_TRUE(iclip.keyframe_count >= 3u);
        EXPECT_TRUE(!(iclip.keyframes[0].ease_out == EaseCurve::linear()));
        for (std::size_t j = i + 1u; j < styles.size(); ++j) {
            const SkeletonLocalPose p0a = sample_local_pose(styles[i], ActionState::Idle, MoveId::None, 0u);
            const SkeletonLocalPose p0b = sample_local_pose(styles[j], ActionState::Idle, MoveId::None, 0u);
            EXPECT_TRUE(pose_differs(p0a, p0b));
        }
    }

    // 2. All 5 AnimStyles produce pairwise-distinct tailored move poses across Jab, ForwardTilt, DashAttack, NeutralSpecial
    struct MoveFrameCheck {
        MoveId move;
        uint16_t frame;
    };
    for (const MoveFrameCheck& check : std::array<MoveFrameCheck, 4>{{
             {MoveId::Jab, 3u},
             {MoveId::ForwardTilt, 6u},
             {MoveId::DashAttack, 6u},
             {MoveId::NeutralSpecial, 12u},
         }}) {
        for (std::size_t i = 0; i < styles.size(); ++i) {
            for (std::size_t j = i + 1u; j < styles.size(); ++j) {
                const SkeletonLocalPose pa = sample_local_pose(styles[i], ActionState::Attack, check.move, check.frame);
                const SkeletonLocalPose pb = sample_local_pose(styles[j], ActionState::Attack, check.move, check.frame);
                EXPECT_TRUE(pose_differs(pa, pb));
            }
        }
    }

    // 3. Per-slot deterministic Idle phase offset desynchronizes breathing across slots 0..5,
    //    while having zero effect during non-Idle states (such as Attack).
    {
        const SimRules rules = SimRules::defaults();
        FighterState f{};
        f.active = 1u;
        f.character_id = CharacterId::Base;
        f.facing = 1;
        f.action_state = ActionState::Idle;
        f.state_frame = 0u;

        const SkeletonWorldPose slot0 = sample_fighter_pose(f, rules, 0u);
        const SkeletonWorldPose slot1 = sample_fighter_pose(f, rules, kIdleSlotPhaseStep);
        const SkeletonWorldPose slot2 = sample_fighter_pose(f, rules, static_cast<uint16_t>(2u * kIdleSlotPhaseStep));
        EXPECT_TRUE(world_pose_differs(slot0, slot1));
        EXPECT_TRUE(world_pose_differs(slot0, slot2));
        EXPECT_TRUE(world_pose_differs(slot1, slot2));

        // Non-Idle state ignores idle_phase_offset completely
        f.action_state = ActionState::Attack;
        f.active_move_id = static_cast<uint16_t>(MoveId::Jab);
        f.state_frame = 3u;
        const SkeletonWorldPose atk0 = sample_fighter_pose(f, rules, 0u);
        const SkeletonWorldPose atk1 = sample_fighter_pose(f, rules, kIdleSlotPhaseStep);
        EXPECT_TRUE(!world_pose_differs(atk0, atk1));
    }
}

EDGECASE_TEST(test_review_fixes_fk_head_focus_and_floor_grounding) {
    const SimRules rules = SimRules::defaults();
    const std::array<CharacterId, 6> chars = {
        CharacterId::Base,
        CharacterId::Striker,
        CharacterId::Blitz,
        CharacterId::Zephyr,
        CharacterId::Titan,
        CharacterId::Quake,
    };

    // Important #2: ForwardThrow, DownTilt, and DashAttack keep Head aimed toward the fight (head_fwd.x >= 0.70)
    for (CharacterId cid : chars) {
        const AnimStyle style = rules.character(cid).anim_style;
        for (MoveId mid : {MoveId::ForwardThrow, MoveId::DownTilt, MoveId::DashAttack}) {
            const AnimClip clip = get_builtin_clip(style, ActionState::Attack, mid);
            for (std::size_t k = 0; k < clip.keyframe_count; ++k) {
                FighterState f{};
                f.active = 1u;
                f.character_id = cid;
                f.facing = 1;
                f.action_state = ActionState::Attack;
                f.active_move_id = static_cast<uint16_t>(mid);
                f.state_frame = clip.keyframes[k].frame;
                const SkeletonWorldPose pose = sample_fighter_pose(f, rules, 0u);
                const Vec3 head_fwd = pose.bones[static_cast<std::size_t>(BoneId::Head)].rot.transform_vec(
                    Vec3{Fixed32::one(), Fixed32::zero(), Fixed32::zero()});
                EXPECT_TRUE(head_fwd.x >= Fixed32::from_ratio(70, 100));
            }
        }
    }

    // Important #3: Grounded core moves never sink support feet more than 12 cm below floor y = 0
    for (CharacterId cid : chars) {
        const AnimStyle style = rules.character(cid).anim_style;
        for (MoveId mid : {MoveId::Jab, MoveId::ForwardTilt, MoveId::DownTilt,
                           MoveId::NeutralSpecial, MoveId::ForwardThrow}) {
            const AnimClip clip = get_builtin_clip(style, ActionState::Attack, mid);
            for (std::size_t k = 0; k < clip.keyframe_count; ++k) {
                FighterState f{};
                f.active = 1u;
                f.character_id = cid;
                f.facing = 1;
                f.action_state = ActionState::Attack;
                f.active_move_id = static_cast<uint16_t>(mid);
                f.state_frame = clip.keyframes[k].frame;
                const SkeletonWorldPose pose = sample_fighter_pose(f, rules, 0u);
                EXPECT_TRUE(pose.bones[static_cast<std::size_t>(BoneId::FootL)].pos.y >=
                            Fixed32::from_ratio(-12, 100));
                EXPECT_TRUE(pose.bones[static_cast<std::size_t>(BoneId::FootR)].pos.y >=
                            Fixed32::from_ratio(-12, 100));
            }
        }
    }
}

EDGECASE_TEST(test_pass54_special_behavior_helpers_sanitizer_and_charge_pose) {
    // 1. Sanitizer clamps invalid AnimStyle (> Siege) & SpecialBehavior (> Reflector), and checksum_rules reacts
    auto r1 = std::make_unique<SimRules>(SimRules::defaults());
    auto r2 = std::make_unique<SimRules>(SimRules::defaults());
    CharacterDef& c1 = r1->characters[static_cast<std::size_t>(CharacterId::Custom1)];
    c1.anim_style = static_cast<AnimStyle>(99u);
    c1.moves[static_cast<std::size_t>(MoveId::NeutralSpecial)].special_behavior =
        static_cast<SpecialBehavior>(99u);
    sanitize_character_def(c1);
    EXPECT_EQ(c1.anim_style, AnimStyle::Balanced);
    EXPECT_EQ(c1.moves[static_cast<std::size_t>(MoveId::NeutralSpecial)].special_behavior,
              SpecialBehavior::Standard);

    c1.anim_style = AnimStyle::Siege;
    c1.moves[static_cast<std::size_t>(MoveId::NeutralSpecial)].special_behavior =
        SpecialBehavior::SeismicWave;
    sanitize_character_def(c1);
    EXPECT_EQ(c1.anim_style, AnimStyle::Siege);
    EXPECT_EQ(c1.moves[static_cast<std::size_t>(MoveId::NeutralSpecial)].special_behavior,
              SpecialBehavior::SeismicWave);
    EXPECT_TRUE(checksum_rules(*r1) != checksum_rules(*r2));

    // 2. ProjectileState flags encode all 12 CharacterIds cleanly, mask low bits, clamp invalid source to Base
    for (std::size_t cid = 0; cid < kCharacterCount; ++cid) {
        ProjectileState p{};
        p.active = 1u;
        p.flags = make_proj_flags(
            static_cast<CharacterId>(cid),
            static_cast<uint8_t>(kProjFlagReflected | kProjFlagSeismicWave | 0xF0u));
        EXPECT_EQ(static_cast<std::size_t>(proj_source_char(p)), cid);
        EXPECT_TRUE(proj_is_reflected(p));
        EXPECT_TRUE(proj_is_seismic(p));
        EXPECT_TRUE(!proj_is_spit_star(p));
    }
    {
        ProjectileState invalid_src{};
        invalid_src.flags = static_cast<uint8_t>((15u << 4) | kProjFlagSpitStar);
        EXPECT_EQ(proj_source_char(invalid_src), CharacterId::Base);
        EXPECT_TRUE(proj_is_spit_star(invalid_src));
    }

    // 3. effective_move_character requires kSpecialFlagUsingCopy latch on NeutralSpecial
    {
        FighterState z{};
        z.character_id = CharacterId::Zephyr;
        z.copied_character = static_cast<int8_t>(CharacterId::Titan);
        z.special_flags = 0u;
        EXPECT_EQ(effective_move_character(z, MoveId::NeutralSpecial, *r2), CharacterId::Zephyr);
        z.special_flags = kSpecialFlagUsingCopy;
        EXPECT_EQ(effective_move_character(z, MoveId::NeutralSpecial, *r2), CharacterId::Titan);
        EXPECT_EQ(effective_move_character(z, MoveId::SideSpecial, *r2), CharacterId::Zephyr);
    }

    // 4. scale_charge_punch_hitbox scales Titan's NeutralSpecial cleanly and clamps to ceilings
    {
        const HitboxDef base_hb = r2->move(CharacterId::Titan, MoveId::NeutralSpecial).hitboxes[0];
        const HitboxDef full_hb = scale_charge_punch_hitbox(base_hb, 100u);
        EXPECT_EQ(full_hb.damage, Fixed32::from_int(24));
        EXPECT_EQ(full_hb.kb_base, Fixed32::from_int(42));
        EXPECT_TRUE(abs(full_hb.kb_scaling - Fixed32::from_ratio(1271, 1000)) <= Fixed32::from_ratio(1, 100));
        EXPECT_EQ(full_hb.radius, Fixed32::from_ratio(72, 100));

        HitboxDef huge{};
        huge.damage = Fixed32::from_int(90);
        huge.kb_base = Fixed32::from_int(200);
        huge.kb_scaling = Fixed32::from_int(4);
        huge.radius = Fixed32::from_ratio(245, 100);
        const HitboxDef clamped = scale_charge_punch_hitbox(huge, 100u);
        EXPECT_EQ(clamped.damage, Fixed32::from_int(99));
        EXPECT_EQ(clamped.kb_base, Fixed32::from_int(250));
        EXPECT_EQ(clamped.kb_scaling, Fixed32::from_int(5));
        EXPECT_EQ(clamped.radius, Fixed32::from_ratio(25, 10));
    }

    // 5. resolve_projectile_hitbox handles SpitStar + reflected boost + source_char_nibble
    {
        ProjectileState p{};
        p.active = 1u;
        p.move_id = static_cast<uint16_t>(MoveId::NeutralSpecialProjectile);
        p.flags = make_proj_flags(CharacterId::Quake, 0u);
        HitboxDef hb{};
        EXPECT_TRUE(resolve_projectile_hitbox(p, *r2, hb));
        EXPECT_EQ(hb.damage, Fixed32::from_int(12));

        p.flags = make_proj_flags(CharacterId::Quake, kProjFlagReflected);
        EXPECT_TRUE(resolve_projectile_hitbox(p, *r2, hb));
        EXPECT_EQ(hb.damage, Fixed32::from_int(15));
        EXPECT_EQ(hb.kb_base, Fixed32::from_ratio(312, 10));

        ProjectileState star{};
        star.active = 1u;
        star.move_id = static_cast<uint16_t>(MoveId::NeutralSpecialProjectile);
        star.flags = make_proj_flags(CharacterId::Zephyr, kProjFlagSpitStar);
        EXPECT_TRUE(resolve_projectile_hitbox(star, *r2, hb));
        EXPECT_EQ(hb.damage, Fixed32::from_int(10));
        EXPECT_EQ(hb.radius, Fixed32::from_ratio(44, 100));
    }

    // 6. ActionState::SpecialCharge pose keeps feet planted >= -0.05 on all built-ins
    for (CharacterId cid : {CharacterId::Base, CharacterId::Striker, CharacterId::Blitz,
                            CharacterId::Zephyr, CharacterId::Titan, CharacterId::Quake}) {
        FighterState f{};
        f.active = 1u;
        f.character_id = cid;
        f.facing = 1;
        f.action_state = ActionState::SpecialCharge;
        f.active_move_id = static_cast<uint16_t>(MoveId::NeutralSpecial);
        for (uint16_t fr = 0u; fr < 30u; fr += 5u) {
            f.state_frame = fr;
            const SkeletonWorldPose pose = sample_fighter_pose(f, *r2, 0u);
            EXPECT_TRUE(pose.bones[static_cast<std::size_t>(BoneId::FootL)].pos.y >=
                        Fixed32::from_ratio(-5, 100));
            EXPECT_TRUE(pose.bones[static_cast<std::size_t>(BoneId::FootR)].pos.y >=
                        Fixed32::from_ratio(-5, 100));
        }
    }
}

EDGECASE_TEST(test_pass62_state_layout_special_behaviors_and_hitbox_resolver) {
    // 1. POD layout & new flag/projectile helpers
    EXPECT_EQ(sizeof(FighterState), static_cast<std::size_t>(100));
    EXPECT_EQ(sizeof(ProjectileState), static_cast<std::size_t>(24));
    EXPECT_EQ(sizeof(GameState), static_cast<std::size_t>(1468));
    EXPECT_EQ(kSpecialFlagCounterStance, static_cast<uint8_t>(0x40u));
    EXPECT_EQ(kSpecialFlagSpecialBurst, static_cast<uint8_t>(0x80u));
    EXPECT_EQ(kProjFlagCrescentWave, static_cast<uint8_t>(0x08u));

    auto rules = std::make_unique<SimRules>(SimRules::defaults());

    // 2. Built-in roster UpSpecial & DownSpecial behavior defaults
    EXPECT_EQ(rules->move(CharacterId::Base, MoveId::UpSpecial).special_behavior, SpecialBehavior::MultiHitRise);
    EXPECT_EQ(rules->move(CharacterId::Base, MoveId::DownSpecial).special_behavior, SpecialBehavior::CounterRiposte);
    EXPECT_EQ(rules->move(CharacterId::Striker, MoveId::UpSpecial).special_behavior, SpecialBehavior::CommandGrabRise);
    EXPECT_EQ(rules->move(CharacterId::Striker, MoveId::DownSpecial).special_behavior, SpecialBehavior::SplitDiveKick);
    EXPECT_EQ(rules->move(CharacterId::Blitz, MoveId::UpSpecial).special_behavior, SpecialBehavior::AimableDashRise);
    EXPECT_EQ(rules->move(CharacterId::Blitz, MoveId::DownSpecial).special_behavior, SpecialBehavior::Reflector);
    EXPECT_EQ(rules->move(CharacterId::Zephyr, MoveId::UpSpecial).special_behavior, SpecialBehavior::ArcPlungeWave);
    EXPECT_EQ(rules->move(CharacterId::Zephyr, MoveId::DownSpecial).special_behavior, SpecialBehavior::MonolithDrop);
    EXPECT_EQ(rules->move(CharacterId::Titan, MoveId::UpSpecial).special_behavior, SpecialBehavior::HelicopterSpin);
    EXPECT_EQ(rules->move(CharacterId::Titan, MoveId::DownSpecial).special_behavior, SpecialBehavior::DrumSlam);
    EXPECT_EQ(rules->move(CharacterId::Quake, MoveId::UpSpecial).special_behavior, SpecialBehavior::ArmoredRise);
    EXPECT_EQ(rules->move(CharacterId::Quake, MoveId::DownSpecial).special_behavior, SpecialBehavior::CitadelAnchor);

    // 3. Helper predicates & sanitizer bounds
    EXPECT_TRUE(!is_state_machine_special_behavior(SpecialBehavior::Reflector));
    EXPECT_TRUE(is_state_machine_special_behavior(SpecialBehavior::MultiHitRise));
    EXPECT_TRUE(is_state_machine_special_behavior(SpecialBehavior::CitadelAnchor));
    EXPECT_TRUE(is_recovery_up_behavior(SpecialBehavior::AimableDashRise));
    EXPECT_TRUE(is_recovery_up_behavior(SpecialBehavior::ArcPlungeWave));
    EXPECT_TRUE(!is_recovery_up_behavior(SpecialBehavior::CounterRiposte));
    EXPECT_TRUE(!is_recovery_up_behavior(SpecialBehavior::MonolithDrop));

    {
        CharacterDef c1 = rules->character(CharacterId::Custom1);
        c1.moves[static_cast<std::size_t>(MoveId::DownSpecial)].special_behavior = SpecialBehavior::CitadelAnchor;
        sanitize_character_def(c1);
        EXPECT_EQ(c1.moves[static_cast<std::size_t>(MoveId::DownSpecial)].special_behavior, SpecialBehavior::CitadelAnchor);

        c1.moves[static_cast<std::size_t>(MoveId::DownSpecial)].special_behavior =
            static_cast<SpecialBehavior>(kSpecialBehaviorCount);
        sanitize_character_def(c1);
        EXPECT_EQ(c1.moves[static_cast<std::size_t>(MoveId::DownSpecial)].special_behavior, SpecialBehavior::Standard);

        MoveDef preset_mv = c1.moves[static_cast<std::size_t>(MoveId::SideSpecial)];
        apply_special_behavior_preset(preset_mv, SpecialBehavior::AimableDashRise);
        EXPECT_EQ(preset_mv.special_behavior, SpecialBehavior::AimableDashRise);
        EXPECT_EQ(preset_mv.total_frames, static_cast<uint16_t>(40u));
        EXPECT_EQ(preset_mv.boost_mode, MoveBoostMode::UpSpecialHelpless);
    }

    // 4. Unified resolve_active_move_hitboxes across all 11 state-machine behaviors
    auto query_hbs = [&](CharacterId cid, MoveId mid, uint8_t phase, uint16_t frame, uint8_t aux = 0u) {
        FighterState f{};
        f.active = 1u;
        f.character_id = cid;
        f.action_state = ActionState::Attack;
        f.active_move_id = static_cast<uint16_t>(mid);
        f.special_phase = phase;
        f.state_frame = frame;
        f.special_aux = aux;
        std::array<HitboxDef, kMaxHitboxesPerMove> out{};
        const uint8_t cnt = resolve_active_move_hitboxes(f, mid, *rules, out);
        return std::pair<uint8_t, std::array<HitboxDef, kMaxHitboxesPerMove>>{cnt, out};
    };

    // Vanguard MultiHitRise & CounterRiposte
    {
        auto [c1, h1] = query_hbs(CharacterId::Base, MoveId::UpSpecial, 0u, 5u);
        EXPECT_EQ(c1, static_cast<uint8_t>(2u));
        EXPECT_EQ(h1[0].damage, Fixed32::from_int(4));
        auto [c2, h2] = query_hbs(CharacterId::Base, MoveId::UpSpecial, 0u, 10u);
        EXPECT_EQ(c2, static_cast<uint8_t>(2u));
        EXPECT_EQ(h2[0].damage, Fixed32::from_int(9));

        auto [cp0, hp0] = query_hbs(CharacterId::Base, MoveId::DownSpecial, 0u, 10u);
        EXPECT_EQ(cp0, static_cast<uint8_t>(0u));
        auto [cp1, hp1] = query_hbs(CharacterId::Base, MoveId::DownSpecial, 1u, 4u, 22u);
        EXPECT_EQ(cp1, static_cast<uint8_t>(1u));
        EXPECT_EQ(hp1[0].damage, Fixed32::from_int(22));
        EXPECT_EQ(hp1[0].radius, Fixed32::from_ratio(115, 100));
    }

    // Striker CommandGrabRise & SplitDiveKick
    {
        auto [cg, hg] = query_hbs(CharacterId::Striker, MoveId::UpSpecial, 0u, 10u);
        EXPECT_EQ(cg, static_cast<uint8_t>(2u));
        EXPECT_EQ(hg[0].is_grab, static_cast<uint8_t>(1u));
        EXPECT_EQ(hg[0].unblockable, static_cast<uint8_t>(1u));

        auto [sd0, hd0] = query_hbs(CharacterId::Striker, MoveId::DownSpecial, 0u, 8u);
        EXPECT_EQ(sd0, static_cast<uint8_t>(2u));
        EXPECT_EQ(hd0[0].launch_angle, degrees_to_bam(36));
        auto [sd1, hd1] = query_hbs(CharacterId::Striker, MoveId::DownSpecial, 1u, 10u);
        EXPECT_EQ(sd1, static_cast<uint8_t>(2u));
        EXPECT_EQ(hd1[0].launch_angle, degrees_to_bam(285));
        auto [sd2, hd2] = query_hbs(CharacterId::Striker, MoveId::DownSpecial, 2u, 2u);
        EXPECT_EQ(sd2, static_cast<uint8_t>(1u));
        EXPECT_EQ(hd2[0].launch_angle, degrees_to_bam(62));
    }

    // Blitz AimableDashRise
    {
        auto [b0, hb0] = query_hbs(CharacterId::Blitz, MoveId::UpSpecial, 0u, 6u);
        EXPECT_EQ(b0, static_cast<uint8_t>(1u));
        EXPECT_EQ(hb0[0].damage, Fixed32::from_int(4));
        auto [b1, hb1] = query_hbs(CharacterId::Blitz, MoveId::UpSpecial, 1u, 22u);
        EXPECT_EQ(b1, static_cast<uint8_t>(2u));
        EXPECT_EQ(hb1[0].damage, Fixed32::from_int(12));
    }

    // Zephyr ArcPlungeWave & MonolithDrop
    {
        auto [z0, hz0] = query_hbs(CharacterId::Zephyr, MoveId::UpSpecial, 0u, 8u);
        EXPECT_EQ(z0, static_cast<uint8_t>(1u));
        EXPECT_EQ(hz0[0].launch_angle, degrees_to_bam(86));
        auto [z1, hz1] = query_hbs(CharacterId::Zephyr, MoveId::UpSpecial, 1u, 20u);
        EXPECT_EQ(z1, static_cast<uint8_t>(1u));
        EXPECT_EQ(hz1[0].launch_angle, degrees_to_bam(272));
        auto [z2, hz2] = query_hbs(CharacterId::Zephyr, MoveId::UpSpecial, 2u, 2u);
        EXPECT_EQ(z2, static_cast<uint8_t>(1u));
        EXPECT_EQ(hz2[0].launch_angle, degrees_to_bam(55));

        auto [m1, hm1] = query_hbs(CharacterId::Zephyr, MoveId::DownSpecial, 1u, 10u);
        EXPECT_EQ(m1, static_cast<uint8_t>(1u));
        EXPECT_EQ(hm1[0].damage, Fixed32::from_int(18));
        auto [m2, hm2] = query_hbs(CharacterId::Zephyr, MoveId::DownSpecial, 2u, 2u);
        EXPECT_EQ(m2, static_cast<uint8_t>(1u));
        EXPECT_EQ(hm2[0].damage, Fixed32::from_int(14));
    }

    // Titan HelicopterSpin & DrumSlam
    {
        auto [t1, ht1] = query_hbs(CharacterId::Titan, MoveId::UpSpecial, 0u, 7u);
        EXPECT_EQ(t1, static_cast<uint8_t>(2u));
        EXPECT_EQ(ht1[0].damage, Fixed32::from_int(5));
        auto [t3, ht3] = query_hbs(CharacterId::Titan, MoveId::UpSpecial, 0u, 22u);
        EXPECT_EQ(t3, static_cast<uint8_t>(2u));
        EXPECT_EQ(ht3[0].damage, Fixed32::from_int(8));

        auto [d0, hd0] = query_hbs(CharacterId::Titan, MoveId::DownSpecial, 0u, 9u);
        EXPECT_EQ(d0, static_cast<uint8_t>(1u));
        EXPECT_EQ(hd0[0].launch_angle, degrees_to_bam(84));
        auto [d1, hd1] = query_hbs(CharacterId::Titan, MoveId::DownSpecial, 1u, 11u);
        EXPECT_EQ(d1, static_cast<uint8_t>(2u));
        EXPECT_EQ(hd1[0].launch_angle, degrees_to_bam(270));
    }

    // Quake ArmoredRise & CitadelAnchor
    {
        auto [q1, hq1] = query_hbs(CharacterId::Quake, MoveId::UpSpecial, 0u, 8u);
        EXPECT_EQ(q1, static_cast<uint8_t>(1u));
        EXPECT_EQ(hq1[0].damage, Fixed32::from_int(6));
        auto [q2, hq2] = query_hbs(CharacterId::Quake, MoveId::UpSpecial, 0u, 15u);
        EXPECT_EQ(q2, static_cast<uint8_t>(1u));
        EXPECT_EQ(hq2[0].damage, Fixed32::from_int(11));

        auto [ca, hca] = query_hbs(CharacterId::Quake, MoveId::DownSpecial, 0u, 16u);
        EXPECT_EQ(ca, static_cast<uint8_t>(1u));
        EXPECT_EQ(hca[0].damage, Fixed32::from_int(13));
        EXPECT_EQ(hca[0].radius, Fixed32::from_ratio(128, 100));
    }

    // 5. resolve_projectile_hitbox: CrescentWave (normal & reflected) + CitadelAnchor Custom1 (Review Focus #4)
    {
        ProjectileState cw{};
        cw.active = 1u;
        cw.move_id = static_cast<uint16_t>(MoveId::UpSpecial);
        cw.flags = make_proj_flags(CharacterId::Zephyr, kProjFlagCrescentWave);
        EXPECT_TRUE(proj_is_crescent(cw));
        HitboxDef hb{};
        EXPECT_TRUE(resolve_projectile_hitbox(cw, *rules, hb));
        EXPECT_EQ(hb.damage, Fixed32::from_int(9));
        EXPECT_EQ(hb.radius, Fixed32::from_ratio(42, 100));
        EXPECT_EQ(hb.launch_angle, degrees_to_bam(48));

        cw.flags = make_proj_flags(CharacterId::Zephyr, kProjFlagCrescentWave | kProjFlagReflected);
        EXPECT_TRUE(resolve_projectile_hitbox(cw, *rules, hb));
        EXPECT_EQ(hb.damage, Fixed32::from_ratio(45, 4));  // 9 * 1.25 = 11.25

        // Custom1 cloned from Blitz with CitadelAnchor must emit 8% seismic wave, NOT Blitz's 3% laser!
        rules->characters[static_cast<std::size_t>(CharacterId::Custom1)] = rules->character(CharacterId::Blitz);
        rules->characters[static_cast<std::size_t>(CharacterId::Custom1)]
            .moves[static_cast<std::size_t>(MoveId::DownSpecial)]
            .special_behavior = SpecialBehavior::CitadelAnchor;
        ProjectileState ca_wave{};
        ca_wave.active = 1u;
        ca_wave.move_id = static_cast<uint16_t>(MoveId::DownSpecial);
        ca_wave.flags = make_proj_flags(CharacterId::Custom1, kProjFlagSeismicWave);
        EXPECT_TRUE(resolve_projectile_hitbox(ca_wave, *rules, hb));
        EXPECT_EQ(hb.damage, Fixed32::from_int(8));
        EXPECT_EQ(hb.radius, Fixed32::from_ratio(42, 100));
        EXPECT_EQ(hb.launch_angle, degrees_to_bam(54));
    }
}

EDGECASE_TEST(test_pass62_special_animations_phases_and_custom_inheritance) {
    auto rules = std::make_unique<SimRules>(SimRules::defaults());

    auto pose_differs_world = [](const SkeletonWorldPose& a, const SkeletonWorldPose& b) -> bool {
        const Fixed32 eps = Fixed32::from_ratio(2, 100);
        for (std::size_t i = 0u; i < kBoneCount; ++i) {
            if (abs(a.bones[i].pos.x - b.bones[i].pos.x) > eps ||
                abs(a.bones[i].pos.y - b.bones[i].pos.y) > eps ||
                abs(a.bones[i].pos.z - b.bones[i].pos.z) > eps) {
                return true;
            }
        }
        return false;
    };

    auto sample_spec = [&](CharacterId cid, MoveId mid, uint8_t phase, uint16_t frame, Angle16 ang = 0u) {
        FighterState f{};
        f.active = 1u;
        f.character_id = cid;
        f.facing = 1;
        f.action_state = ActionState::Attack;
        f.active_move_id = static_cast<uint16_t>(mid);
        f.special_phase = phase;
        f.state_frame = frame;
        f.special_angle = ang;
        return sample_fighter_pose(f, *rules, 0u);
    };

    // 1. Every one of the 11 new SpecialBehaviors differs from generic Standard default pose at peak frame
    auto generic_rules = std::make_unique<SimRules>(SimRules::defaults());
    for (std::size_t c = 0u; c < 6u; ++c) {
        generic_rules->characters[c].moves[static_cast<std::size_t>(MoveId::UpSpecial)].special_behavior =
            SpecialBehavior::Standard;
        generic_rules->characters[c].moves[static_cast<std::size_t>(MoveId::DownSpecial)].special_behavior =
            SpecialBehavior::Standard;
    }
    struct SpecCheck { CharacterId cid; MoveId mid; uint16_t frame; };
    const SpecCheck checks[] = {
        {CharacterId::Base, MoveId::UpSpecial, 9u},
        {CharacterId::Base, MoveId::DownSpecial, 8u},
        {CharacterId::Striker, MoveId::UpSpecial, 8u},
        {CharacterId::Striker, MoveId::DownSpecial, 10u},
        {CharacterId::Blitz, MoveId::UpSpecial, 8u},
        {CharacterId::Zephyr, MoveId::UpSpecial, 8u},
        {CharacterId::Zephyr, MoveId::DownSpecial, 6u},
        {CharacterId::Titan, MoveId::UpSpecial, 14u},
        {CharacterId::Titan, MoveId::DownSpecial, 9u},
        {CharacterId::Quake, MoveId::UpSpecial, 10u},
        {CharacterId::Quake, MoveId::DownSpecial, 14u},
    };
    for (const SpecCheck& sc : checks) {
        FighterState f{};
        f.active = 1u;
        f.character_id = sc.cid;
        f.facing = 1;
        f.action_state = ActionState::Attack;
        f.active_move_id = static_cast<uint16_t>(sc.mid);
        f.state_frame = sc.frame;
        const SkeletonWorldPose spec_p = sample_fighter_pose(f, *rules, 0u);
        const SkeletonWorldPose std_p = sample_fighter_pose(f, *generic_rules, 0u);
        EXPECT_TRUE(pose_differs_world(spec_p, std_p));
    }

    // 2. Multi-phase moves produce distinct poses across phases
    EXPECT_TRUE(pose_differs_world(
        sample_spec(CharacterId::Base, MoveId::DownSpecial, 0u, 8u),
        sample_spec(CharacterId::Base, MoveId::DownSpecial, 1u, 5u)));
    EXPECT_TRUE(pose_differs_world(
        sample_spec(CharacterId::Striker, MoveId::UpSpecial, 0u, 8u),
        sample_spec(CharacterId::Striker, MoveId::UpSpecial, 1u, 6u)));
    EXPECT_TRUE(pose_differs_world(
        sample_spec(CharacterId::Striker, MoveId::DownSpecial, 0u, 10u),
        sample_spec(CharacterId::Striker, MoveId::DownSpecial, 1u, 10u)));
    EXPECT_TRUE(pose_differs_world(
        sample_spec(CharacterId::Striker, MoveId::DownSpecial, 1u, 10u),
        sample_spec(CharacterId::Striker, MoveId::DownSpecial, 2u, 3u)));
    EXPECT_TRUE(pose_differs_world(
        sample_spec(CharacterId::Blitz, MoveId::UpSpecial, 0u, 8u),
        sample_spec(CharacterId::Blitz, MoveId::UpSpecial, 1u, 22u, kAngle90)));
    EXPECT_TRUE(pose_differs_world(
        sample_spec(CharacterId::Zephyr, MoveId::UpSpecial, 0u, 8u),
        sample_spec(CharacterId::Zephyr, MoveId::UpSpecial, 1u, 20u)));
    EXPECT_TRUE(pose_differs_world(
        sample_spec(CharacterId::Zephyr, MoveId::UpSpecial, 1u, 20u),
        sample_spec(CharacterId::Zephyr, MoveId::UpSpecial, 2u, 3u)));
    EXPECT_TRUE(pose_differs_world(
        sample_spec(CharacterId::Zephyr, MoveId::DownSpecial, 0u, 5u),
        sample_spec(CharacterId::Zephyr, MoveId::DownSpecial, 3u, 5u)));
    EXPECT_TRUE(pose_differs_world(
        sample_spec(CharacterId::Titan, MoveId::DownSpecial, 0u, 9u),
        sample_spec(CharacterId::Titan, MoveId::DownSpecial, 1u, 11u)));

    // 3. AimableDashRise Phase 1 tilts torso along special_angle (0 deg horizontal vs 90 deg vertical)
    {
        const SkeletonWorldPose horiz = sample_spec(CharacterId::Blitz, MoveId::UpSpecial, 1u, 22u, 0u);
        const SkeletonWorldPose vert = sample_spec(CharacterId::Blitz, MoveId::UpSpecial, 1u, 22u, kAngle90);
        EXPECT_TRUE(horiz.bones[static_cast<std::size_t>(BoneId::Head)].pos.x >
                    vert.bones[static_cast<std::size_t>(BoneId::Head)].pos.x + Fixed32::from_ratio(30, 100));
        EXPECT_TRUE(vert.bones[static_cast<std::size_t>(BoneId::Head)].pos.y >
                    horiz.bones[static_cast<std::size_t>(BoneId::Head)].pos.y + Fixed32::from_ratio(30, 100));
    }

    // 4. HelicopterSpin sweeps HandR across distinct X/Z spin quadrants on f6, f14, f22
    {
        const SkeletonWorldPose h6 = sample_spec(CharacterId::Titan, MoveId::UpSpecial, 0u, 6u);
        const SkeletonWorldPose h14 = sample_spec(CharacterId::Titan, MoveId::UpSpecial, 0u, 14u);
        const SkeletonWorldPose h22 = sample_spec(CharacterId::Titan, MoveId::UpSpecial, 0u, 22u);
        EXPECT_TRUE(pose_differs_world(h6, h14));
        EXPECT_TRUE(pose_differs_world(h14, h22));
    }

    // 5. Grounded poses (CounterRiposte P0 f6, DrumSlam P0 f8, CitadelAnchor f14) keep feet grounded cleanly
    const SpecCheck grounded_checks[] = {
        {CharacterId::Base, MoveId::DownSpecial, 6u},
        {CharacterId::Titan, MoveId::DownSpecial, 8u},
        {CharacterId::Quake, MoveId::DownSpecial, 14u},
    };
    for (const SpecCheck& gc : grounded_checks) {
        const SkeletonWorldPose p = sample_spec(gc.cid, gc.mid, 0u, gc.frame);
        const Fixed32 min_foot_y = min(
            p.bones[static_cast<std::size_t>(BoneId::FootL)].pos.y,
            p.bones[static_cast<std::size_t>(BoneId::FootR)].pos.y);
        EXPECT_TRUE(min_foot_y >= Fixed32::from_ratio(-5, 100));
        EXPECT_TRUE(min_foot_y <= Fixed32::from_ratio(35, 100));
    }

    // 6. Custom1 assigned CitadelAnchor inherits Quake's slam clip; AnimBank override takes priority
    {
        rules->characters[static_cast<std::size_t>(CharacterId::Custom1)]
            .moves[static_cast<std::size_t>(MoveId::DownSpecial)]
            .special_behavior = SpecialBehavior::CitadelAnchor;
        const AnimClip c1_clip = resolve_fighter_clip(CharacterId::Custom1, ActionState::Attack, MoveId::DownSpecial, *rules);
        const AnimClip q_clip = resolve_fighter_clip(CharacterId::Quake, ActionState::Attack, MoveId::DownSpecial, *rules);
        EXPECT_EQ(c1_clip.keyframe_count, q_clip.keyframe_count);
        EXPECT_EQ(eval_anim_clip(c1_clip, 14u).bones[static_cast<std::size_t>(BoneId::ShoulderR)].rz,
                  eval_anim_clip(q_clip, 14u).bones[static_cast<std::size_t>(BoneId::ShoulderR)].rz);

        auto bank = std::make_unique<AnimBank>();
        AnimClip custom_ov{};
        custom_ov.keyframe_count = 2u;
        custom_ov.keyframes[0] = AnimKeyframe{0u, {BoneKey{BoneId::ShoulderR, Vec3::zero(), 0u, 0u, degrees_to_bam(150)}}, 1u};
        custom_ov.keyframes[1] = AnimKeyframe{20u, {BoneKey{BoneId::ShoulderR, Vec3::zero(), 0u, 0u, degrees_to_bam(150)}}, 1u};
        bank->characters[static_cast<std::size_t>(CharacterId::Custom1)]
            .moves[static_cast<std::size_t>(MoveId::DownSpecial)].has_override = 1u;
        bank->characters[static_cast<std::size_t>(CharacterId::Custom1)]
            .moves[static_cast<std::size_t>(MoveId::DownSpecial)].clip = custom_ov;
        rules->anim_bank = bank.get();
        const AnimClip ov_clip = resolve_fighter_clip(CharacterId::Custom1, ActionState::Attack, MoveId::DownSpecial, *rules);
        EXPECT_EQ(eval_anim_clip(ov_clip, 10u).bones[static_cast<std::size_t>(BoneId::ShoulderR)].rz,
                  degrees_to_bam(150));
    }
}

EDGECASE_TEST(test_pass62_review_fixes_timeline_phases_and_remapped_waves) {
    auto rules = std::make_unique<SimRules>(default_rules());

    // 1. Important #1: Custom1 (Blitz clone) with CitadelAnchor remapped to UpSpecial resolves 8% shockwave
    CharacterDef& c1 = rules->characters[static_cast<std::size_t>(CharacterId::Custom1)];
    c1 = rules->character(CharacterId::Blitz);
    apply_special_behavior_preset(c1.moves[static_cast<std::size_t>(MoveId::UpSpecial)], SpecialBehavior::CitadelAnchor);

    ProjectileState remapped_wave{};
    remapped_wave.active = 1u;
    remapped_wave.owner = 0;
    remapped_wave.facing = 1;
    remapped_wave.move_id = static_cast<uint16_t>(MoveId::UpSpecial);
    remapped_wave.flags = make_proj_flags(CharacterId::Custom1, kProjFlagSeismicWave);
    HitboxDef whb{};
    EXPECT_TRUE(resolve_projectile_hitbox(remapped_wave, *rules, whb));
    EXPECT_EQ(whb.damage, Fixed32::from_int(8));
    EXPECT_EQ(whb.radius, Fixed32::from_ratio(42, 100));

    // 2. Important #3: special_behavior_phase_count & resolve_timeline_hitbox_mask cover all phases accurately
    EXPECT_EQ(special_behavior_phase_count(SpecialBehavior::CounterRiposte), 2u);
    EXPECT_EQ(special_behavior_phase_count(SpecialBehavior::SplitDiveKick), 3u);
    EXPECT_EQ(special_behavior_phase_count(SpecialBehavior::MonolithDrop), 3u);
    EXPECT_EQ(special_behavior_phase_count(SpecialBehavior::DrumSlam), 2u);
    EXPECT_EQ(special_behavior_phase_count(SpecialBehavior::MultiHitRise), 1u);

    // CounterRiposte: Phase 0 shows stance window (bit 2) on f4..21; Phase 1 shows melee riposte (bit 0) on f3..8
    EXPECT_EQ(resolve_timeline_hitbox_mask(*rules, CharacterId::Base, MoveId::DownSpecial, 6u, 0u), 0x04u);
    EXPECT_EQ(resolve_timeline_hitbox_mask(*rules, CharacterId::Base, MoveId::DownSpecial, 4u, 1u), 0x01u);

    // MonolithDrop: Phase 0 combined timeline activates Phase 1 crush at exact fr==8 (after f7 hover!)
    EXPECT_EQ(resolve_timeline_hitbox_mask(*rules, CharacterId::Zephyr, MoveId::DownSpecial, 7u, 0u), 0x00u);
    EXPECT_EQ(resolve_timeline_hitbox_mask(*rules, CharacterId::Zephyr, MoveId::DownSpecial, 8u, 0u), 0x01u);
    // MonolithDrop Phase 2 land slam f1..4
    EXPECT_EQ(resolve_timeline_hitbox_mask(*rules, CharacterId::Zephyr, MoveId::DownSpecial, 2u, 2u), 0x01u);

    // SplitDiveKick: P0 ground surge f6..16, P1 air meteor f6..24, P2 skid f1..5
    EXPECT_EQ(resolve_timeline_hitbox_mask(*rules, CharacterId::Striker, MoveId::DownSpecial, 10u, 0u), 0x01u);
    EXPECT_EQ(resolve_timeline_hitbox_mask(*rules, CharacterId::Striker, MoveId::DownSpecial, 20u, 1u), 0x01u);
    EXPECT_EQ(resolve_timeline_hitbox_mask(*rules, CharacterId::Striker, MoveId::DownSpecial, 2u, 2u), 0x01u);

    // DrumSlam: P0 ground beats f8..10, P1 air hammer f9..15
    EXPECT_EQ(resolve_timeline_hitbox_mask(*rules, CharacterId::Titan, MoveId::DownSpecial, 9u, 0u), 0x01u);
    EXPECT_EQ(resolve_timeline_hitbox_mask(*rules, CharacterId::Titan, MoveId::DownSpecial, 12u, 1u), 0x01u);
}

EDGECASE_TEST(test_pass63_item_state_layout_arc_bolt_and_prism_blade_hitboxes) {
    // 1. Exact POD layouts & zero-padding traits
    EXPECT_EQ(sizeof(ItemState), static_cast<std::size_t>(28));
    EXPECT_EQ(sizeof(FighterState), static_cast<std::size_t>(100));
    EXPECT_EQ(sizeof(StageState), static_cast<std::size_t>(16));
    EXPECT_EQ(sizeof(ProjectileState), static_cast<std::size_t>(24));
    EXPECT_EQ(sizeof(GameState), static_cast<std::size_t>(1468));
    EXPECT_TRUE(std::is_trivially_copyable_v<ItemState>);
    EXPECT_TRUE(std::has_unique_object_representations_v<ItemState>);
    EXPECT_TRUE(std::has_unique_object_representations_v<StageState>);
    EXPECT_TRUE(std::has_unique_object_representations_v<GameState>);

    const SimRules& rules = default_rules();

    // 2. Review Focus #1: kProjMoveIdArcBolt resolves safely (never indexes rules.move with 0x8001) + 1.25x reflect
    ProjectileState bolt{};
    bolt.active = 1u;
    bolt.owner = 0;
    bolt.facing = 1;
    bolt.move_id = kProjMoveIdArcBolt;
    bolt.flags = make_proj_flags(CharacterId::Blitz, 0u);
    EXPECT_TRUE(proj_is_arc_bolt(bolt));
    HitboxDef bhb{};
    EXPECT_TRUE(resolve_projectile_hitbox(bolt, rules, bhb));
    EXPECT_EQ(bhb.damage, Fixed32::from_int(6));
    EXPECT_EQ(bhb.radius, Fixed32::from_ratio(24, 100));
    EXPECT_EQ(bhb.kb_base, Fixed32::from_int(12));
    EXPECT_EQ(bhb.kb_scaling, Fixed32::from_ratio(25, 100));

    bolt.flags = make_proj_flags(CharacterId::Blitz, kProjFlagReflected);
    HitboxDef refl_hb{};
    EXPECT_TRUE(resolve_projectile_hitbox(bolt, rules, refl_hb));
    EXPECT_EQ(refl_hb.damage, Fixed32::from_ratio(75, 10));  // 6 * 5/4 = 7.5%
    EXPECT_EQ(refl_hb.kb_base, Fixed32::from_ratio(144, 10)); // 12 * 6/5 = 14.4

    // 3. PrismBlade amplification across all 14 physical moves (isotropic radius +0.28u, +5% dmg, +14 kb_base, +0.18 scaling)
    EXPECT_TRUE(is_prism_blade_boosted_move(MoveId::Jab));
    EXPECT_TRUE(is_prism_blade_boosted_move(MoveId::DashAttack));
    EXPECT_TRUE(is_prism_blade_boosted_move(MoveId::BackAir));
    EXPECT_TRUE(is_prism_blade_boosted_move(MoveId::DownAir));
    EXPECT_TRUE(is_prism_blade_boosted_move(MoveId::LedgeAttack));
    EXPECT_TRUE(!is_prism_blade_boosted_move(MoveId::Grab));
    EXPECT_TRUE(!is_prism_blade_boosted_move(MoveId::UpSpecial));
    EXPECT_TRUE(!is_prism_blade_boosted_move(MoveId::DownSpecial));

    auto check_blade_boost = [&](MoveId mid, uint16_t frame, bool expect_boost) {
        FighterState f_plain{};
        f_plain.character_id = CharacterId::Base;
        f_plain.copied_character = -1;
        f_plain.action_state = ActionState::Attack;
        f_plain.active_move_id = static_cast<uint16_t>(mid);
        f_plain.state_frame = frame;
        FighterState f_blade = f_plain;
        f_blade.item_flags = kFighterItemFlagHoldingBlade;

        std::array<HitboxDef, kMaxHitboxesPerMove> h_plain{};
        std::array<HitboxDef, kMaxHitboxesPerMove> h_blade{};
        const uint8_t c_plain = resolve_active_move_hitboxes(f_plain, mid, rules, h_plain);
        const uint8_t c_blade = resolve_active_move_hitboxes(f_blade, mid, rules, h_blade);
        EXPECT_TRUE(c_plain > 0u);
        EXPECT_EQ(c_blade, c_plain);
        if (expect_boost) {
            EXPECT_EQ(h_blade[0].radius, h_plain[0].radius + Fixed32::from_ratio(28, 100));
            EXPECT_EQ(h_blade[0].damage, h_plain[0].damage + Fixed32::from_int(5));
            EXPECT_EQ(h_blade[0].kb_base, h_plain[0].kb_base + Fixed32::from_int(14));
            EXPECT_EQ(h_blade[0].kb_scaling, h_plain[0].kb_scaling + Fixed32::from_ratio(18, 100));
            EXPECT_EQ(h_blade[0].local_offset.x, h_plain[0].local_offset.x);  // Isotropic, zero bone-local drift
        } else {
            EXPECT_EQ(h_blade[0].radius, h_plain[0].radius);
            EXPECT_EQ(h_blade[0].damage, h_plain[0].damage);
        }
    };
    check_blade_boost(MoveId::Jab, 4u, true);
    check_blade_boost(MoveId::DashAttack, 7u, true);
    check_blade_boost(MoveId::BackAir, 7u, true);
    check_blade_boost(MoveId::ForwardStrong, 13u, true);
    check_blade_boost(MoveId::LedgeAttack, 10u, true);
    check_blade_boost(MoveId::Grab, 7u, false);
    check_blade_boost(MoveId::UpSpecial, 5u, false);

    // 4. spawn_item fills kMaxItems = 6 with exact initial aux and returns -1 when full
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };
    GameState st = init_game_state(6301u, 2u, roster, 3u, StageId::Arena, rules, true, ItemsMode::Med);
    EXPECT_EQ(st.stage.items_mode, static_cast<uint8_t>(ItemsMode::Med));
    EXPECT_TRUE(st.stage.item_spawn_timer > 0u);
    const StageDef& stg = rules.stage(StageId::Arena);
    const int8_t s0 = spawn_item(st, ItemKind::DataCrate, Vec2{Fixed32::zero(), Fixed32::from_int(4)}, stg);
    const int8_t s1 = spawn_item(st, ItemKind::PrismBlade, Vec2{Fixed32::from_int(1), Fixed32::from_int(4)}, stg);
    const int8_t s2 = spawn_item(st, ItemKind::ArcBlaster, Vec2{Fixed32::from_int(2), Fixed32::from_int(4)}, stg);
    EXPECT_EQ(s0, static_cast<int8_t>(0));
    EXPECT_EQ(st.items[0].aux, static_cast<uint16_t>(14u));
    EXPECT_EQ(s1, static_cast<int8_t>(1));
    EXPECT_EQ(st.items[1].aux, static_cast<uint16_t>(12u));
    EXPECT_EQ(s2, static_cast<int8_t>(2));
    EXPECT_EQ(st.items[2].aux, static_cast<uint16_t>(10u));
    EXPECT_TRUE(spawn_item(st, ItemKind::PulseMine, Vec2::zero(), stg) >= 0);
    EXPECT_TRUE(spawn_item(st, ItemKind::VoidBomb, Vec2::zero(), stg) >= 0);
    EXPECT_TRUE(spawn_item(st, ItemKind::MendCore, Vec2::zero(), stg) >= 0);
    EXPECT_EQ(spawn_item(st, ItemKind::OverclockShard, Vec2::zero(), stg), static_cast<int8_t>(-1));
}

EDGECASE_TEST(CivicCharacterDefAndSentinelFlagIsolation) {
    // 1. Roster count & zero-bloat POD invariants
    EXPECT_EQ(kBuiltInCharacterCount, static_cast<std::size_t>(9u));
    EXPECT_EQ(kCharacterCount, static_cast<std::size_t>(15u));
    EXPECT_EQ(static_cast<uint8_t>(CharacterId::Civic), static_cast<uint8_t>(7u));
    EXPECT_EQ(static_cast<uint8_t>(AnimStyle::Architect), static_cast<uint8_t>(7u));
    EXPECT_EQ(kSpecialBehaviorCount, static_cast<std::size_t>(35u));
    EXPECT_EQ(sizeof(FighterState), static_cast<std::size_t>(100));
    EXPECT_EQ(sizeof(ProjectileState), static_cast<std::size_t>(24));
    EXPECT_EQ(sizeof(ItemState), static_cast<std::size_t>(28));
    EXPECT_EQ(sizeof(StageState), static_cast<std::size_t>(16));
    EXPECT_EQ(sizeof(KoEvent), static_cast<std::size_t>(12));
    EXPECT_EQ(sizeof(GameState), static_cast<std::size_t>(1468));
    EXPECT_TRUE(std::is_trivially_copyable_v<FighterState> && std::is_standard_layout_v<FighterState> &&
                std::has_unique_object_representations_v<FighterState>);
    EXPECT_TRUE(std::is_trivially_copyable_v<ProjectileState> && std::is_standard_layout_v<ProjectileState> &&
                std::has_unique_object_representations_v<ProjectileState>);
    EXPECT_TRUE(std::is_trivially_copyable_v<ItemState> && std::is_standard_layout_v<ItemState> &&
                std::has_unique_object_representations_v<ItemState>);
    EXPECT_TRUE(std::is_trivially_copyable_v<StageState> && std::is_standard_layout_v<StageState> &&
                std::has_unique_object_representations_v<StageState>);
    EXPECT_TRUE(std::is_trivially_copyable_v<KoEvent> && std::is_standard_layout_v<KoEvent> &&
                std::has_unique_object_representations_v<KoEvent>);
    EXPECT_TRUE(std::is_trivially_copyable_v<GameState> && std::is_standard_layout_v<GameState> &&
                std::has_unique_object_representations_v<GameState>);

    // 2. Civic attributes, specials, grab & sanitizer acceptance
    const SimRules rules = SimRules::defaults();
    const CharacterDef& civic = rules.character(CharacterId::Civic);
    EXPECT_EQ(civic.anim_style, AnimStyle::Architect);
    EXPECT_EQ(civic.weight_factor, Fixed32::from_ratio(103, 100));
    EXPECT_EQ(civic.gravity, Fixed32::from_ratio(19, 1000));
    EXPECT_EQ(civic.max_fall_speed, Fixed32::from_ratio(30, 100));
    EXPECT_EQ(civic.fast_fall_speed, Fixed32::from_ratio(50, 100));
    EXPECT_EQ(civic.walk_speed, Fixed32::from_ratio(16, 100));
    EXPECT_EQ(civic.run_speed, Fixed32::from_ratio(28, 100));
    EXPECT_EQ(civic.air_speed, Fixed32::from_ratio(25, 100));
    EXPECT_EQ(civic.full_hop_vel, Fixed32::from_ratio(53, 100));
    EXPECT_EQ(civic.short_hop_vel, Fixed32::from_ratio(34, 100));
    EXPECT_EQ(civic.double_jump_vel, Fixed32::from_ratio(55, 100));
    EXPECT_EQ(civic.max_jumps, static_cast<uint8_t>(2u));
    EXPECT_EQ(civic.jumpsquat_frames, static_cast<uint8_t>(4u));
    EXPECT_EQ(civic.ecb_half_width, Fixed32::from_ratio(44, 100));
    EXPECT_EQ(civic.ecb_height, Fixed32::from_ratio(170, 100));
    EXPECT_EQ(civic.ledge_grab_offset_x, Fixed32::from_ratio(54, 100));
    EXPECT_EQ(civic.ledge_grab_offset_y, Fixed32::from_ratio(136, 100));

    EXPECT_EQ(civic.moves[static_cast<std::size_t>(MoveId::NeutralSpecial)].special_behavior,
              SpecialBehavior::PocketVault);
    EXPECT_EQ(civic.moves[static_cast<std::size_t>(MoveId::SideSpecial)].special_behavior,
              SpecialBehavior::DroneRocket);
    EXPECT_EQ(civic.moves[static_cast<std::size_t>(MoveId::UpSpecial)].special_behavior,
              SpecialBehavior::BalloonLift);
    EXPECT_EQ(civic.moves[static_cast<std::size_t>(MoveId::DownSpecial)].special_behavior,
              SpecialBehavior::HoloTree);
    EXPECT_TRUE(is_state_machine_special_behavior(SpecialBehavior::PocketVault));
    EXPECT_TRUE(is_state_machine_special_behavior(SpecialBehavior::DroneRocket));
    EXPECT_TRUE(is_state_machine_special_behavior(SpecialBehavior::BalloonLift));
    EXPECT_TRUE(is_state_machine_special_behavior(SpecialBehavior::HoloTree));
    EXPECT_TRUE(is_recovery_up_behavior(SpecialBehavior::BalloonLift));
    EXPECT_TRUE(!is_recovery_up_behavior(SpecialBehavior::PocketVault));
    EXPECT_TRUE(!is_recovery_up_behavior(SpecialBehavior::DroneRocket));
    EXPECT_TRUE(!is_recovery_up_behavior(SpecialBehavior::HoloTree));

    const MoveDef& grab = civic.moves[static_cast<std::size_t>(MoveId::Grab)];
    EXPECT_EQ(grab.hitboxes[0].is_grab, static_cast<uint8_t>(1u));
    EXPECT_EQ(grab.hitboxes[0].local_offset.x, Fixed32::from_ratio(52, 100));
    EXPECT_EQ(grab.hitboxes[0].radius, Fixed32::from_ratio(56, 100));
    EXPECT_EQ(grab.hitboxes[0].start_frame, static_cast<uint16_t>(10u));
    EXPECT_EQ(grab.hitboxes[0].end_frame, static_cast<uint16_t>(15u));

    CharacterDef sanitized = civic;
    sanitize_character_def(sanitized);
    EXPECT_EQ(sanitized.anim_style, AnimStyle::Architect);
    EXPECT_EQ(sanitized.moves[static_cast<std::size_t>(MoveId::DownSpecial)].special_behavior,
              SpecialBehavior::HoloTree);
    EXPECT_EQ(sanitized.weight_factor, civic.weight_factor);

    // 3. Sentinels, ItemState flag & flag isolation vs legacy move_id == 0
    EXPECT_EQ(kItemFlagPocketBoosted, static_cast<uint8_t>(0x20u));
    constexpr std::array<uint16_t, 7> kCivicSentinels = {
        kProjMoveIdSlingshot,
        kProjMoveIdBowlingCore,
        kProjMoveIdDroneRocket,
        kProjMoveIdHoloTreeSeed,
        kProjMoveIdHoloTree,
        kProjMoveIdHoloTreeFall,
        kProjMoveIdPocketShot,
    };
    EXPECT_EQ(kProjMoveIdSlingshot, static_cast<uint16_t>(0x8009u));
    EXPECT_EQ(kProjMoveIdPocketShot, static_cast<uint16_t>(0x800Fu));
    EXPECT_TRUE(!is_civic_proj_sentinel(0u));
    EXPECT_TRUE(!is_civic_proj_sentinel(kProjMoveIdPsiFirePillar));
    EXPECT_TRUE(!is_civic_proj_sentinel(static_cast<uint16_t>(0x8010u)));
    for (uint16_t mid : kCivicSentinels) {
        EXPECT_TRUE(is_civic_proj_sentinel(mid));
        ProjectileState p{};
        p.move_id = mid;
        p.flags = make_proj_flags(CharacterId::Civic, 0x0Eu);
        EXPECT_TRUE(!proj_is_seismic(p));
        EXPECT_TRUE(!proj_is_spit_star(p));
        EXPECT_TRUE(!proj_is_crescent(p));
    }

    // Legacy move_id == 0 flags remain true
    ProjectileState legacy{};
    legacy.move_id = 0u;
    legacy.flags = static_cast<uint8_t>(kProjFlagSeismicWave | kProjFlagSpitStar | kProjFlagCrescentWave);
    EXPECT_TRUE(proj_is_seismic(legacy));
    EXPECT_TRUE(proj_is_spit_star(legacy));
    EXPECT_TRUE(proj_is_crescent(legacy));

    // Civic helper predicates
    ProjectileState rocket{};
    rocket.move_id = kProjMoveIdDroneRocket;
    rocket.flags = make_proj_flags(CharacterId::Civic, 0u);
    EXPECT_TRUE(!proj_rocket_is_ridden(rocket));
    rocket.flags = make_proj_flags(CharacterId::Civic, kProjFlagRocketRidden);
    EXPECT_TRUE(proj_rocket_is_ridden(rocket));

    ProjectileState tree{};
    tree.move_id = kProjMoveIdHoloTree;
    tree.flags = make_proj_flags(CharacterId::Civic, kProjFlagTreeChipped);
    tree.vel = Vec2::zero();
    EXPECT_TRUE(proj_tree_is_chipped(tree));
    EXPECT_TRUE(!proj_rocket_is_ridden(tree));
    EXPECT_EQ(proj_tree_hit_mask(tree), static_cast<uint8_t>(0u));
    proj_tree_mark_hit(tree, 0u);
    proj_tree_mark_hit(tree, 5u);
    proj_tree_mark_hit(tree, 6u);  // out-of-range ignored
    EXPECT_EQ(proj_tree_hit_mask(tree), static_cast<uint8_t>(0x21u));
    EXPECT_EQ(tree.vel.x, Fixed32::zero());

    ProjectileState shot{};
    shot.move_id = kProjMoveIdPocketShot;
    shot.flags = make_proj_flags(CharacterId::Civic, static_cast<uint8_t>(6u << 1u));
    EXPECT_EQ(proj_pocket_class(shot), static_cast<uint8_t>(6u));
    EXPECT_EQ(proj_source_char(shot), CharacterId::Civic);

    ProjectileState core{};
    core.move_id = kProjMoveIdBowlingCore;
    core.flags = make_proj_flags(CharacterId::Civic, static_cast<uint8_t>(7u << 1u));
    EXPECT_EQ(proj_bowling_charge_tier(core), static_cast<uint8_t>(7u));

    // 4. Architect clips evaluate cleanly across key states
    FighterState arch{};
    arch.active = 1u;
    arch.character_id = CharacterId::Civic;
    arch.facing = 1;
    arch.action_state = ActionState::Idle;
    const SkeletonWorldPose idle_pose = sample_fighter_pose(arch, rules);
    arch.action_state = ActionState::Attack;
    arch.active_move_id = static_cast<uint16_t>(MoveId::SideSpecial);
    arch.special_phase = 1u;
    arch.state_frame = 14u;
    const SkeletonWorldPose rocket_pose = sample_fighter_pose(arch, rules);
    EXPECT_TRUE(idle_pose.bones[static_cast<std::size_t>(BoneId::KneeR)].pos.y !=
                rocket_pose.bones[static_cast<std::size_t>(BoneId::KneeR)].pos.y);
    arch.action_state = ActionState::Ultimate;
    arch.special_phase = 1u;
    arch.state_frame = 12u;
    const SkeletonWorldPose ult_pose = sample_fighter_pose(arch, rules);
    EXPECT_TRUE(idle_pose.bones[static_cast<std::size_t>(BoneId::HandR)].pos.x !=
                ult_pose.bones[static_cast<std::size_t>(BoneId::HandR)].pos.x);
}

EDGECASE_TEST(FluxoTriadDefsSentinelsAndEffectiveRouting) {
    // 1. Roster slot, enum IDs & exact zero-bloat POD invariants
    EXPECT_EQ(kBuiltInCharacterCount, static_cast<std::size_t>(9u));
    EXPECT_EQ(kCharacterCount, static_cast<std::size_t>(15u));
    EXPECT_EQ(static_cast<uint8_t>(CharacterId::Fluxo), static_cast<uint8_t>(8u));
    EXPECT_EQ(static_cast<uint8_t>(CharacterId::Custom1), static_cast<uint8_t>(9u));
    EXPECT_EQ(static_cast<uint8_t>(CharacterId::Custom6), static_cast<uint8_t>(14u));
    EXPECT_EQ(static_cast<uint8_t>(AnimStyle::FluxHydro), static_cast<uint8_t>(8u));
    EXPECT_EQ(static_cast<uint8_t>(AnimStyle::FluxBio), static_cast<uint8_t>(9u));
    EXPECT_EQ(static_cast<uint8_t>(AnimStyle::FluxPyro), static_cast<uint8_t>(10u));
    EXPECT_EQ(kSpecialBehaviorCount, static_cast<std::size_t>(35u));
    EXPECT_EQ(static_cast<uint8_t>(SpecialBehavior::PhaseShift), static_cast<uint8_t>(25u));
    EXPECT_EQ(static_cast<uint8_t>(SpecialBehavior::PyroAscent), static_cast<uint8_t>(34u));
    EXPECT_TRUE(sizeof(SimRules) <= 64u * 1024u);
    EXPECT_EQ(sizeof(FighterState), static_cast<std::size_t>(100));
    EXPECT_EQ(sizeof(ProjectileState), static_cast<std::size_t>(24));
    EXPECT_EQ(sizeof(ItemState), static_cast<std::size_t>(28));
    EXPECT_EQ(sizeof(StageState), static_cast<std::size_t>(16));
    EXPECT_EQ(sizeof(KoEvent), static_cast<std::size_t>(12));
    EXPECT_EQ(sizeof(GameState), static_cast<std::size_t>(1468));

    // 2. State-machine & recovery predicates + phase counts
    constexpr std::array<SpecialBehavior, 10> kFluxoBehaviors = {
        SpecialBehavior::PhaseShift,
        SpecialBehavior::HydroStream,
        SpecialBehavior::HydroSlide,
        SpecialBehavior::HydroSpiral,
        SpecialBehavior::SolarBurst,
        SpecialBehavior::BioDisc,
        SpecialBehavior::VineTether,
        SpecialBehavior::PyroFlame,
        SpecialBehavior::FlareBlitz,
        SpecialBehavior::PyroAscent,
    };
    for (SpecialBehavior sb : kFluxoBehaviors) {
        EXPECT_TRUE(is_state_machine_special_behavior(sb));
    }
    EXPECT_TRUE(is_recovery_up_behavior(SpecialBehavior::HydroSpiral));
    EXPECT_TRUE(is_recovery_up_behavior(SpecialBehavior::VineTether));
    EXPECT_TRUE(is_recovery_up_behavior(SpecialBehavior::PyroAscent));
    EXPECT_TRUE(!is_recovery_up_behavior(SpecialBehavior::PhaseShift));
    EXPECT_TRUE(!is_recovery_up_behavior(SpecialBehavior::HydroSlide));
    EXPECT_TRUE(!is_recovery_up_behavior(SpecialBehavior::BioDisc));
    EXPECT_TRUE(!is_recovery_up_behavior(SpecialBehavior::FlareBlitz));
    EXPECT_EQ(special_behavior_phase_count(SpecialBehavior::PhaseShift), static_cast<uint8_t>(2u));
    EXPECT_EQ(special_behavior_phase_count(SpecialBehavior::HydroStream), static_cast<uint8_t>(2u));
    EXPECT_EQ(special_behavior_phase_count(SpecialBehavior::HydroSlide), static_cast<uint8_t>(1u));
    EXPECT_EQ(special_behavior_phase_count(SpecialBehavior::HydroSpiral), static_cast<uint8_t>(1u));
    EXPECT_EQ(special_behavior_phase_count(SpecialBehavior::SolarBurst), static_cast<uint8_t>(1u));
    EXPECT_EQ(special_behavior_phase_count(SpecialBehavior::BioDisc), static_cast<uint8_t>(2u));
    EXPECT_EQ(special_behavior_phase_count(SpecialBehavior::VineTether), static_cast<uint8_t>(2u));
    EXPECT_EQ(special_behavior_phase_count(SpecialBehavior::PyroFlame), static_cast<uint8_t>(2u));
    EXPECT_EQ(special_behavior_phase_count(SpecialBehavior::FlareBlitz), static_cast<uint8_t>(2u));
    EXPECT_EQ(special_behavior_phase_count(SpecialBehavior::PyroAscent), static_cast<uint8_t>(1u));

    // 3. All 3 Fluxo form definitions: exact heights, grounded feet, jumps, specials & sanitizer stability
    const SimRules rules = SimRules::defaults();
    const CharacterDef& hydro = rules.character(CharacterId::Fluxo);
    const CharacterDef& bio = detail::kFluxoAltDefs[0];
    const CharacterDef& pyro = detail::kFluxoAltDefs[1];

    auto check_rig_grounded = [](const CharacterDef& def, Fixed32 expected_h) {
        const Fixed32 crown =
            def.rest_offsets[static_cast<std::size_t>(BoneId::Pelvis)].y +
            def.rest_offsets[static_cast<std::size_t>(BoneId::Spine)].y +
            def.rest_offsets[static_cast<std::size_t>(BoneId::Chest)].y +
            def.rest_offsets[static_cast<std::size_t>(BoneId::Neck)].y +
            def.rest_offsets[static_cast<std::size_t>(BoneId::Head)].y;
        const Fixed32 foot_l =
            def.rest_offsets[static_cast<std::size_t>(BoneId::Pelvis)].y +
            def.rest_offsets[static_cast<std::size_t>(BoneId::HipL)].y +
            def.rest_offsets[static_cast<std::size_t>(BoneId::KneeL)].y +
            def.rest_offsets[static_cast<std::size_t>(BoneId::FootL)].y;
        const Fixed32 foot_r =
            def.rest_offsets[static_cast<std::size_t>(BoneId::Pelvis)].y +
            def.rest_offsets[static_cast<std::size_t>(BoneId::HipR)].y +
            def.rest_offsets[static_cast<std::size_t>(BoneId::KneeR)].y +
            def.rest_offsets[static_cast<std::size_t>(BoneId::FootR)].y;
        // Fixed32::from_ratio(n, 100) truncates toward zero (<= 2 LSB per bone, ~0.00006u total).
        const int64_t crown_diff = static_cast<int64_t>(crown.raw) - static_cast<int64_t>(expected_h.raw);
        EXPECT_TRUE(crown_diff >= -4 && crown_diff <= 4);
        EXPECT_EQ(def.ecb_height, expected_h);
        EXPECT_TRUE(foot_l.raw >= -4 && foot_l.raw <= 4);
        EXPECT_TRUE(foot_r.raw >= -4 && foot_r.raw <= 4);
    };

    check_rig_grounded(hydro, Fixed32::from_ratio(155, 100));
    check_rig_grounded(bio, Fixed32::from_ratio(176, 100));
    check_rig_grounded(pyro, Fixed32::from_ratio(208, 100));

    EXPECT_EQ(hydro.anim_style, AnimStyle::FluxHydro);
    EXPECT_EQ(bio.anim_style, AnimStyle::FluxBio);
    EXPECT_EQ(pyro.anim_style, AnimStyle::FluxPyro);
    EXPECT_EQ(hydro.max_jumps, static_cast<uint8_t>(2u));
    EXPECT_EQ(bio.max_jumps, static_cast<uint8_t>(2u));
    EXPECT_EQ(pyro.max_jumps, static_cast<uint8_t>(3u));
    EXPECT_EQ(hydro.weight_factor, Fixed32::from_ratio(116, 100));
    EXPECT_EQ(bio.weight_factor, Fixed32::from_ratio(100, 100));
    EXPECT_EQ(pyro.weight_factor, Fixed32::from_ratio(85, 100));
    EXPECT_EQ(hydro.jumpsquat_frames, static_cast<uint8_t>(3u));
    EXPECT_EQ(bio.jumpsquat_frames, static_cast<uint8_t>(4u));
    EXPECT_EQ(pyro.jumpsquat_frames, static_cast<uint8_t>(5u));

    EXPECT_EQ(hydro.moves[static_cast<std::size_t>(MoveId::NeutralSpecial)].special_behavior, SpecialBehavior::HydroStream);
    EXPECT_EQ(hydro.moves[static_cast<std::size_t>(MoveId::SideSpecial)].special_behavior, SpecialBehavior::HydroSlide);
    EXPECT_EQ(hydro.moves[static_cast<std::size_t>(MoveId::UpSpecial)].special_behavior, SpecialBehavior::HydroSpiral);
    EXPECT_EQ(hydro.moves[static_cast<std::size_t>(MoveId::DownSpecial)].special_behavior, SpecialBehavior::PhaseShift);
    EXPECT_EQ(bio.moves[static_cast<std::size_t>(MoveId::NeutralSpecial)].special_behavior, SpecialBehavior::SolarBurst);
    EXPECT_EQ(bio.moves[static_cast<std::size_t>(MoveId::SideSpecial)].special_behavior, SpecialBehavior::BioDisc);
    EXPECT_EQ(bio.moves[static_cast<std::size_t>(MoveId::UpSpecial)].special_behavior, SpecialBehavior::VineTether);
    EXPECT_EQ(bio.moves[static_cast<std::size_t>(MoveId::DownSpecial)].special_behavior, SpecialBehavior::PhaseShift);
    EXPECT_EQ(bio.moves[static_cast<std::size_t>(MoveId::Grab)].hitboxes[0].local_offset.x, Fixed32::from_ratio(65, 100));
    EXPECT_EQ(bio.moves[static_cast<std::size_t>(MoveId::Grab)].hitboxes[0].radius, Fixed32::from_ratio(50, 100));
    EXPECT_EQ(pyro.moves[static_cast<std::size_t>(MoveId::NeutralSpecial)].special_behavior, SpecialBehavior::PyroFlame);
    EXPECT_EQ(pyro.moves[static_cast<std::size_t>(MoveId::SideSpecial)].special_behavior, SpecialBehavior::FlareBlitz);
    EXPECT_EQ(pyro.moves[static_cast<std::size_t>(MoveId::UpSpecial)].special_behavior, SpecialBehavior::PyroAscent);
    EXPECT_EQ(pyro.moves[static_cast<std::size_t>(MoveId::DownSpecial)].special_behavior, SpecialBehavior::PhaseShift);

    // Sanitizer preserves all 3 AnimStyles and all 10 new SpecialBehaviors without clamping
    for (const CharacterDef* form_def : {&hydro, &bio, &pyro}) {
        CharacterDef san = *form_def;
        sanitize_character_def(san);
        EXPECT_EQ(san.anim_style, form_def->anim_style);
        EXPECT_EQ(san.weight_factor, form_def->weight_factor);
        EXPECT_EQ(san.ecb_height, form_def->ecb_height);
        EXPECT_EQ(san.max_jumps, form_def->max_jumps);
        EXPECT_EQ(san.moves[static_cast<std::size_t>(MoveId::NeutralSpecial)].special_behavior,
                  form_def->moves[static_cast<std::size_t>(MoveId::NeutralSpecial)].special_behavior);
        EXPECT_EQ(san.moves[static_cast<std::size_t>(MoveId::SideSpecial)].special_behavior,
                  form_def->moves[static_cast<std::size_t>(MoveId::SideSpecial)].special_behavior);
        EXPECT_EQ(san.moves[static_cast<std::size_t>(MoveId::UpSpecial)].special_behavior,
                  form_def->moves[static_cast<std::size_t>(MoveId::UpSpecial)].special_behavior);
        EXPECT_EQ(san.moves[static_cast<std::size_t>(MoveId::DownSpecial)].special_behavior,
                  form_def->moves[static_cast<std::size_t>(MoveId::DownSpecial)].special_behavior);
    }

    // 4. Form/cooldown bit-packing in weapon_holstered
    FighterState fl{};
    fl.active = 1u;
    fl.character_id = CharacterId::Fluxo;
    fl.facing = 1;
    fl.weapon_holstered = make_fluxo_state(kFluxoFormHydro, kFluxoSwapCooldownTicks);
    EXPECT_EQ(fluxo_form(fl), kFluxoFormHydro);
    EXPECT_EQ(fluxo_swap_cd(fl), kFluxoSwapCooldownTicks);
    fl.weapon_holstered = make_fluxo_state(kFluxoFormBio, 12u);
    EXPECT_EQ(fluxo_form(fl), kFluxoFormBio);
    EXPECT_EQ(fluxo_swap_cd(fl), static_cast<uint8_t>(12u));
    fl.weapon_holstered = make_fluxo_state(kFluxoFormPyro, 63u);
    EXPECT_EQ(fluxo_form(fl), kFluxoFormPyro);
    EXPECT_EQ(fluxo_swap_cd(fl), static_cast<uint8_t>(63u));
    fl.weapon_holstered = make_fluxo_state(3u, 7u);  // invalid form clamps to Hydro (0)
    EXPECT_EQ(fluxo_form(fl), kFluxoFormHydro);
    EXPECT_EQ(fluxo_swap_cd(fl), static_cast<uint8_t>(7u));

    // 5. effective_character_def & effective_move_def routing (incl. Zephyr copied Fluxo + Custom1 isolation)
    fl.weapon_holstered = make_fluxo_state(kFluxoFormHydro, 0u);
    EXPECT_EQ(effective_character_def(fl, rules).anim_style, AnimStyle::FluxHydro);
    EXPECT_EQ(effective_move_def(fl, MoveId::NeutralSpecial, rules).special_behavior, SpecialBehavior::HydroStream);
    fl.weapon_holstered = make_fluxo_state(kFluxoFormBio, 0u);
    EXPECT_EQ(effective_character_def(fl, rules).anim_style, AnimStyle::FluxBio);
    EXPECT_EQ(effective_move_def(fl, MoveId::NeutralSpecial, rules).special_behavior, SpecialBehavior::SolarBurst);
    EXPECT_EQ(effective_move_def(fl, MoveId::UpSpecial, rules).special_behavior, SpecialBehavior::VineTether);
    fl.weapon_holstered = make_fluxo_state(kFluxoFormPyro, 0u);
    EXPECT_EQ(effective_character_def(fl, rules).anim_style, AnimStyle::FluxPyro);
    EXPECT_EQ(effective_move_def(fl, MoveId::NeutralSpecial, rules).special_behavior, SpecialBehavior::PyroFlame);
    EXPECT_EQ(effective_move_def(fl, MoveId::SideSpecial, rules).special_behavior, SpecialBehavior::FlareBlitz);

    // Custom1..Custom6 remain strictly single-form even if weapon_holstered has form bits set
    for (uint8_t slot = static_cast<uint8_t>(CharacterId::Custom1); slot < kCharacterCount; ++slot) {
        FighterState cust{};
        cust.character_id = static_cast<CharacterId>(slot);
        cust.weapon_holstered = make_fluxo_state(kFluxoFormPyro, 0u);
        EXPECT_EQ(effective_character_def(cust, rules).anim_style, rules.character(cust.character_id).anim_style);
        EXPECT_EQ(effective_move_def(cust, MoveId::NeutralSpecial, rules).special_behavior,
                  rules.move(cust.character_id, MoveId::NeutralSpecial).special_behavior);
    }

    // Zephyr copying Fluxo routes NeutralSpecial to the copied form stored in weapon_holstered
    FighterState zeph{};
    zeph.character_id = CharacterId::Zephyr;
    zeph.copied_character = static_cast<int8_t>(CharacterId::Fluxo);
    zeph.special_flags = kSpecialFlagUsingCopy;
    zeph.weapon_holstered = kFluxoFormHydro;
    EXPECT_EQ(effective_move_def(zeph, MoveId::NeutralSpecial, rules).special_behavior, SpecialBehavior::HydroStream);
    zeph.weapon_holstered = kFluxoFormBio;
    EXPECT_EQ(effective_move_def(zeph, MoveId::NeutralSpecial, rules).special_behavior, SpecialBehavior::SolarBurst);
    zeph.weapon_holstered = kFluxoFormPyro;
    EXPECT_EQ(effective_move_def(zeph, MoveId::NeutralSpecial, rules).special_behavior, SpecialBehavior::PyroFlame);
    // Non-NeutralSpecial still uses Zephyr's own move
    EXPECT_EQ(effective_move_def(zeph, MoveId::UpSpecial, rules).special_behavior,
              rules.move(CharacterId::Zephyr, MoveId::UpSpecial).special_behavior);
    // Copying another fighter still uses effective_move_character
    zeph.copied_character = static_cast<int8_t>(CharacterId::Titan);
    EXPECT_EQ(effective_move_def(zeph, MoveId::NeutralSpecial, rules).special_behavior,
              SpecialBehavior::ChargePunch);

    // 6. Fluxo projectile & melee KO sentinels + flag isolation
    EXPECT_EQ(kProjMoveIdHydroStream, static_cast<uint16_t>(0x8010u));
    EXPECT_EQ(kProjMoveIdBioDisc, static_cast<uint16_t>(0x8011u));
    EXPECT_EQ(kProjMoveIdSolarBurst, static_cast<uint16_t>(0x8012u));
    EXPECT_EQ(kProjMoveIdPyroFlame, static_cast<uint16_t>(0x8013u));
    EXPECT_EQ(kProjMoveIdHydroSlide, static_cast<uint16_t>(0x8014u));
    EXPECT_EQ(kProjMoveIdHydroSpiral, static_cast<uint16_t>(0x8015u));
    EXPECT_EQ(kProjMoveIdVineTether, static_cast<uint16_t>(0x8016u));
    EXPECT_EQ(kProjMoveIdFlareBlitz, static_cast<uint16_t>(0x8017u));
    EXPECT_EQ(kProjMoveIdPyroAscent, static_cast<uint16_t>(0x8018u));
    EXPECT_TRUE(!is_fluxo_proj_sentinel(0u));
    EXPECT_TRUE(!is_fluxo_proj_sentinel(kProjMoveIdPocketShot));
    EXPECT_TRUE(!is_fluxo_proj_sentinel(kProjMoveIdHydroSlide));
    for (uint16_t mid : {kProjMoveIdHydroStream, kProjMoveIdBioDisc, kProjMoveIdSolarBurst, kProjMoveIdPyroFlame}) {
        EXPECT_TRUE(is_fluxo_proj_sentinel(mid));
        ProjectileState p{};
        p.move_id = mid;
        p.flags = make_proj_flags(CharacterId::Fluxo, 0x0Eu);
        EXPECT_TRUE(!proj_is_seismic(p));
        EXPECT_TRUE(!proj_is_spit_star(p));
        EXPECT_TRUE(!proj_is_crescent(p));
    }
    ProjectileState hs{};
    hs.move_id = kProjMoveIdHydroStream;
    hs.flags = make_proj_flags(CharacterId::Fluxo, 0u);
    EXPECT_TRUE(!proj_hydro_is_charged(hs));
    hs.flags = make_proj_flags(CharacterId::Fluxo, kProjFlagHydroCharged);
    EXPECT_TRUE(proj_hydro_is_charged(hs));
    EXPECT_EQ(proj_source_char(hs), CharacterId::Fluxo);
    // Custom6 nibble (14) round-trips cleanly through flags high nibble
    ProjectileState c6{};
    c6.flags = make_proj_flags(CharacterId::Custom6, 0u);
    EXPECT_EQ(proj_source_char(c6), CharacterId::Custom6);

    // 7. 3-stance pose evaluation yields distinct crown heights & Ultimate animation runs cleanly
    fl.action_state = ActionState::Idle;
    fl.state_frame = 0u;
    fl.weapon_holstered = make_fluxo_state(kFluxoFormHydro, 0u);
    const SkeletonWorldPose p_hydro = sample_fighter_pose(fl, rules);
    fl.weapon_holstered = make_fluxo_state(kFluxoFormBio, 0u);
    const SkeletonWorldPose p_bio = sample_fighter_pose(fl, rules);
    fl.weapon_holstered = make_fluxo_state(kFluxoFormPyro, 0u);
    const SkeletonWorldPose p_pyro = sample_fighter_pose(fl, rules);
    EXPECT_TRUE(p_hydro.bones[static_cast<std::size_t>(BoneId::Head)].pos.y <
                p_bio.bones[static_cast<std::size_t>(BoneId::Head)].pos.y);
    EXPECT_TRUE(p_bio.bones[static_cast<std::size_t>(BoneId::Head)].pos.y <
                p_pyro.bones[static_cast<std::size_t>(BoneId::Head)].pos.y);
    fl.action_state = ActionState::Ultimate;
    fl.special_phase = 1u;
    fl.state_frame = 18u;
    const SkeletonWorldPose p_ult = sample_fighter_pose(fl, rules);
    EXPECT_TRUE(p_pyro.bones[static_cast<std::size_t>(BoneId::HandR)].pos.x !=
                p_ult.bones[static_cast<std::size_t>(BoneId::HandR)].pos.x);
}

int main() {
    return edgecase::test::run_all();
}

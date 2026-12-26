#include "sim/cpu_ai.hpp"

#include "sim/character.hpp"
#include "sim/items.hpp"
#include "sim/rules.hpp"
#include "sim/sim.hpp"
#include "sim/stage.hpp"
#include "sim/state.hpp"
#include "tests/test_harness.hpp"

#include <array>
#include <cstdint>

using namespace edgecase::sim;

namespace {

std::array<CharacterId, kMaxPlayers> make_roster(CharacterId p0, CharacterId p1) {
    return {p0, p1, CharacterId::Base, CharacterId::Base, CharacterId::Base, CharacterId::Base};
}

}  // namespace

EDGECASE_TEST(test_cpu_profiles_monotonic_and_human_reaction_floor) {
    const CpuLevelProfile p0 = cpu_level_profile(0u);
    const CpuLevelProfile p1 = cpu_level_profile(1u);
    const CpuLevelProfile p9 = cpu_level_profile(9u);
    const CpuLevelProfile p99 = cpu_level_profile(99u);

    EXPECT_EQ(p0.reaction_delay_frames, p1.reaction_delay_frames);
    EXPECT_EQ(p99.reaction_delay_frames, p9.reaction_delay_frames);
    EXPECT_EQ(p1.reaction_delay_frames, static_cast<uint8_t>(22u));
    EXPECT_EQ(p9.reaction_delay_frames, static_cast<uint8_t>(6u));
    EXPECT_TRUE(p9.reaction_delay_frames >= 6u);

    for (uint8_t lv = kMinCpuLevel; lv < kMaxCpuLevel; ++lv) {
        const CpuLevelProfile lo = cpu_level_profile(lv);
        const CpuLevelProfile hi = cpu_level_profile(static_cast<uint8_t>(lv + 1u));
        EXPECT_TRUE(hi.reaction_delay_frames <= lo.reaction_delay_frames);
        EXPECT_TRUE(hi.action_cooldown_frames <= lo.action_cooldown_frames);
        EXPECT_TRUE(hi.aggression_pct >= lo.aggression_pct);
        EXPECT_TRUE(hi.defense_pct >= lo.defense_pct);
        EXPECT_TRUE(hi.di_accuracy_pct >= lo.di_accuracy_pct);
        EXPECT_TRUE(hi.recovery_skill_pct >= lo.recovery_skill_pct);
        EXPECT_TRUE(hi.special_pct >= lo.special_pct);
        EXPECT_TRUE(hi.item_interest_pct >= lo.item_interest_pct);
        EXPECT_TRUE(hi.edgeguard_pct >= lo.edgeguard_pct);
        EXPECT_TRUE(hi.kill_confirm_pct >= lo.kill_confirm_pct);
    }
}

EDGECASE_TEST(test_cpu_determinism_bit_identical) {
    const SimRules rules = SimRules::defaults();
    const auto roster = make_roster(CharacterId::Base, CharacterId::Blitz);

    auto run_once = [&]() -> uint64_t {
        GameState gs = init_game_state(0x12345678u, 2u, roster, 3u, StageId::Arena, rules, true);
        CpuBrain b0{};
        CpuBrain b1{};
        b0.reset(0x12345678u ^ 0x9E3779B9u);
        b1.reset(0x12345678u ^ (0x9E3779B9u * 2u));

        for (int f = 0; f < 300; ++f) {
            FrameInputs in{};
            in.players[0] = b0.compute_input(gs, 0u, 5u, rules);
            in.players[1] = b1.compute_input(gs, 1u, 5u, rules);
            step_frame(gs, in, rules);
        }
        return checksum_state(gs);
    };

    const uint64_t chk_a = run_once();
    const uint64_t chk_b = run_once();
    EXPECT_EQ(chk_a, chk_b);
}

EDGECASE_TEST(test_cpu_reaction_delay_prevents_frame1_input_reading) {
    const SimRules rules = SimRules::defaults();
    const auto roster = make_roster(CharacterId::Base, CharacterId::Striker);
    GameState gs = init_game_state(0x55AA1122u, 2u, roster, 3u, StageId::Arena, rules, false);
    gs.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
    gs.fighters[0].facing = 1;
    gs.fighters[1].pos = Vec2{Fixed32::from_ratio(160, 100), Fixed32::zero()};
    gs.fighters[1].facing = -1;

    CpuBrain cpu0{};
    cpu0.reset(0x7777u);
    const uint8_t delay = cpu_level_profile(9u).reaction_delay_frames;
    EXPECT_EQ(delay, static_cast<uint8_t>(6u));

    // Fill 30 neutral frames of perception history while holding P0 calm in place
    for (int f = 0; f < 30; ++f) {
        (void)cpu0.compute_input(gs, 0u, 9u, rules);
        FrameInputs in{};
        step_frame(gs, in, rules);
        gs.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        gs.fighters[0].vel = Vec2::zero();
        gs.fighters[0].facing = 1;
        gs.fighters[1].pos = Vec2{Fixed32::from_ratio(160, 100), Fixed32::zero()};
        gs.fighters[1].vel = Vec2::zero();
        gs.fighters[1].facing = -1;
    }

    // Striker starts ForwardStrong right in Vanguard's face on frame 30.
    // During the first `delay` (6) ticks, delayed perception still sees Striker Idle,
    // so Vanguard MUST NOT reactively raise Shield or CounterRiposte early!
    bool premature_defensive_read = false;
    bool delayed_defensive_react = false;
    for (int t = 0; t < 16; ++t) {
        if (t == 0) {
            gs.fighters[1].action_state = ActionState::Attack;
            gs.fighters[1].active_move_id = static_cast<uint16_t>(MoveId::ForwardStrong);
            gs.fighters[1].state_frame = 1u;
        }
        const PlayerInput inp = cpu0.compute_input(gs, 0u, 9u, rules);
        const bool is_counter = inp.has_button(InputButton::Special) && inp.stick_y <= -60;
        const bool is_shield = inp.has_button(InputButton::Shield);
        if (t < static_cast<int>(delay)) {
            if (is_shield || is_counter) {
                premature_defensive_read = true;
            }
        } else if (is_shield || is_counter) {
            delayed_defensive_react = true;
        }
        FrameInputs in{};
        step_frame(gs, in, rules);
        gs.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        gs.fighters[0].vel = Vec2::zero();
        gs.fighters[0].action_state = ActionState::Idle;
        gs.fighters[0].facing = 1;
        gs.fighters[1].pos = Vec2{Fixed32::from_ratio(160, 100), Fixed32::zero()};
        gs.fighters[1].vel = Vec2::zero();
        gs.fighters[1].action_state = ActionState::Attack;
        gs.fighters[1].active_move_id = static_cast<uint16_t>(MoveId::ForwardStrong);
        gs.fighters[1].state_frame = static_cast<uint16_t>(t + 2);
        gs.fighters[1].facing = -1;
    }

    EXPECT_TRUE(!premature_defensive_read);
    EXPECT_TRUE(delayed_defensive_react);
}

EDGECASE_TEST(test_cpu_hitstun_survival_di_steers_inward) {
    const SimRules rules = SimRules::defaults();
    const auto roster = make_roster(CharacterId::Base, CharacterId::Striker);
    GameState gs = init_game_state(0x3344u, 2u, roster, 3u, StageId::Arena, rules, false);

    gs.fighters[0].pos = Vec2{Fixed32::from_int(7), Fixed32::from_int(2)};
    gs.fighters[0].vel = Vec2{Fixed32::from_ratio(45, 100), Fixed32::from_ratio(20, 100)};
    gs.fighters[0].knockback_vel = Vec2{Fixed32::from_ratio(55, 100), Fixed32::from_ratio(25, 100)};
    gs.fighters[0].grounded = 0u;
    gs.fighters[0].action_state = ActionState::Hitlag;
    gs.fighters[0].hitlag_frames = 4u;

    CpuBrain cpu0{};
    cpu0.reset(0xABCDu);

    const PlayerInput tick0 = cpu0.compute_input(gs, 0u, 9u, rules);
    EXPECT_EQ(tick0.stick_x, static_cast<int8_t>(0));

    gs.frame += 1u;
    const PlayerInput tick1 = cpu0.compute_input(gs, 0u, 9u, rules);
    EXPECT_TRUE(tick1.stick_x < -60);

    gs.frame += 1u;
    gs.fighters[0].action_state = ActionState::Hitstun;
    gs.fighters[0].hitlag_frames = 0u;
    gs.fighters[0].hitstun_frames = 20u;
    const PlayerInput tick2 = cpu0.compute_input(gs, 0u, 9u, rules);
    EXPECT_TRUE(tick2.stick_x < -60);
}

EDGECASE_TEST(test_cpu_offstage_recovery_all_six_fighters_and_overhangs) {
    const SimRules rules = SimRules::defaults();
    const std::array<CharacterId, 6> fighters = {
        CharacterId::Base, CharacterId::Striker, CharacterId::Blitz,
        CharacterId::Zephyr, CharacterId::Titan, CharacterId::Quake,
    };

    // 1. All 6 fighters recover from offstage right on Arena
    for (CharacterId cid : fighters) {
        const auto roster = make_roster(cid, CharacterId::Base);
        GameState gs = init_game_state(0x9001u, 2u, roster, 3u, StageId::Arena, rules, false);
        const StageDef& st = rules.stage(StageId::Arena);
        gs.fighters[0].pos = Vec2{st.floor_x_max + Fixed32::from_ratio(340, 100), Fixed32::from_ratio(-140, 100)};
        gs.fighters[0].vel = Vec2{Fixed32::from_ratio(8, 100), Fixed32::from_ratio(-14, 100)};
        gs.fighters[0].grounded = 0u;
        gs.fighters[0].action_state = ActionState::Fall;
        gs.fighters[0].jumps_remaining = static_cast<uint8_t>(rules.character(cid).max_jumps - 1u);
        gs.fighters[1].pos = Vec2{Fixed32::from_int(-6), Fixed32::zero()};

        CpuBrain cpu0{};
        cpu0.reset(0x5050u + static_cast<uint32_t>(cid));
        bool recovered = false;
        for (int f = 0; f < 240; ++f) {
            FrameInputs in{};
            in.players[0] = cpu0.compute_input(gs, 0u, 7u, rules);
            step_frame(gs, in, rules);
            if (gs.fighters[0].grounded != 0u || gs.fighters[0].action_state == ActionState::LedgeHang) {
                recovered = true;
                break;
            }
        }
        EXPECT_EQ(gs.fighters[0].stocks, static_cast<uint8_t>(3u));
        EXPECT_TRUE(recovered);
    }

    // 2. Overhang recovery from beneath Spire's underside
    {
        const auto roster = make_roster(CharacterId::Base, CharacterId::Titan);
        GameState gs = init_game_state(0x9002u, 2u, roster, 3u, StageId::Spire, rules, false);
        const StageDef& st = rules.stage(StageId::Spire);
        const SolidBlockDef blk0 = effective_solid(st, 0u);
        gs.fighters[0].pos = Vec2{blk0.x_max + Fixed32::from_ratio(180, 100), blk0.top_y_right - Fixed32::from_ratio(220, 100)};
        gs.fighters[0].vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(-10, 100)};
        gs.fighters[0].grounded = 0u;
        gs.fighters[0].action_state = ActionState::Fall;
        gs.fighters[0].jumps_remaining = 1u;
        gs.fighters[1].pos = Vec2{Fixed32::zero(), Fixed32::from_int(3)};

        CpuBrain cpu0{};
        cpu0.reset(0x6060u);
        bool recovered = false;
        for (int f = 0; f < 240; ++f) {
            FrameInputs in{};
            in.players[0] = cpu0.compute_input(gs, 0u, 7u, rules);
            step_frame(gs, in, rules);
            if (gs.fighters[0].grounded != 0u || gs.fighters[0].action_state == ActionState::LedgeHang) {
                recovered = true;
                break;
            }
        }
        EXPECT_EQ(gs.fighters[0].stocks, static_cast<uint8_t>(3u));
        EXPECT_TRUE(recovered);
    }

    // 3. Recovery from offstage right bow drop on Starship Cruiser
    {
        const auto roster = make_roster(CharacterId::Blitz, CharacterId::Base);
        GameState gs = init_game_state(0x9003u, 2u, roster, 3u, StageId::StarshipCruiser, rules, false);
        const StageDef& st = rules.stage(StageId::StarshipCruiser);
        gs.fighters[0].pos = Vec2{st.floor_x_max + Fixed32::from_ratio(300, 100), Fixed32::from_ratio(-260, 100)};
        gs.fighters[0].vel = Vec2{Fixed32::from_ratio(6, 100), Fixed32::from_ratio(-12, 100)};
        gs.fighters[0].grounded = 0u;
        gs.fighters[0].action_state = ActionState::Fall;
        gs.fighters[0].jumps_remaining = 1u;
        gs.fighters[1].pos = Vec2{Fixed32::from_int(-8), Fixed32::zero()};

        CpuBrain cpu0{};
        cpu0.reset(0x7070u);
        bool recovered = false;
        for (int f = 0; f < 240; ++f) {
            FrameInputs in{};
            in.players[0] = cpu0.compute_input(gs, 0u, 7u, rules);
            step_frame(gs, in, rules);
            if (gs.fighters[0].grounded != 0u || gs.fighters[0].action_state == ActionState::LedgeHang) {
                recovered = true;
                break;
            }
        }
        EXPECT_EQ(gs.fighters[0].stocks, static_cast<uint8_t>(3u));
        EXPECT_TRUE(recovered);
    }
}

EDGECASE_TEST(test_cpu_hazard_and_projectile_defense) {
    const SimRules rules = SimRules::defaults();

    // 1. Caldera Forge MagmaGeyser Warning avoidance:
    // Geyser period=360, warning=75, active=50, offset=90 -> warning starts when (timer+90)%360 == 235 -> timer == 145!
    {
        const auto roster = make_roster(CharacterId::Base, CharacterId::Titan);
        GameState gs = init_game_state(0x4141u, 2u, roster, 3u, StageId::CalderaForge, rules, true);
        const StageDef& st = rules.stage(StageId::CalderaForge);
        gs.stage.stage_timer = 148u;
        gs.fighters[0].pos = Vec2{Fixed32::from_ratio(20, 100), st.platforms[0].y};
        gs.fighters[0].grounded = 1u;
        gs.fighters[0].action_state = ActionState::Idle;
        gs.fighters[1].pos = Vec2{Fixed32::from_int(11), sample_solid_top_y(st.solids[2], Fixed32::from_int(11))};

        CpuBrain cpu0{};
        cpu0.reset(0x4242u);
        for (int f = 0; f < 105; ++f) {
            FrameInputs in{};
            in.players[0] = cpu0.compute_input(gs, 0u, 7u, rules);
            step_frame(gs, in, rules);
        }
        EXPECT_TRUE(abs(gs.fighters[0].pos.x) > Fixed32::from_int(2));
        EXPECT_EQ(gs.fighters[0].damage.raw, 0);
    }

    // 2. Incoming projectile defense by Lv 9 Blitz (Reflector / Shield / Jump)
    {
        const auto roster = make_roster(CharacterId::Blitz, CharacterId::Base);
        GameState gs = init_game_state(0x4343u, 2u, roster, 3u, StageId::Arena, rules, false);
        gs.fighters[0].pos = Vec2{Fixed32::from_int(-2), Fixed32::zero()};
        gs.fighters[0].facing = 1;
        gs.fighters[1].pos = Vec2{Fixed32::from_int(6), Fixed32::zero()};
        gs.fighters[1].facing = -1;

        CpuBrain cpu0{};
        cpu0.reset(0x4444u);
        for (int f = 0; f < 12; ++f) {
            (void)cpu0.compute_input(gs, 0u, 9u, rules);
            FrameInputs in{};
            step_frame(gs, in, rules);
        }

        gs.projectiles[0].active = 1u;
        gs.projectiles[0].owner = 1;
        gs.projectiles[0].facing = -1;
        gs.projectiles[0].lifetime_frames = 60u;
        gs.projectiles[0].move_id = static_cast<uint16_t>(MoveId::NeutralSpecialProjectile);
        gs.projectiles[0].pos = Vec2{Fixed32::from_ratio(300, 100), Fixed32::from_ratio(95, 100)};
        gs.projectiles[0].vel = Vec2{Fixed32::from_ratio(-26, 100), Fixed32::zero()};

        bool defended = false;
        for (int f = 0; f < 22; ++f) {
            const PlayerInput inp = cpu0.compute_input(gs, 0u, 9u, rules);
            const bool reflector = inp.has_button(InputButton::Special) && inp.stick_y <= -60;
            const bool shield_or_jump = inp.has_button(InputButton::Shield) || inp.has_button(InputButton::Jump);
            if (reflector || shield_or_jump) {
                defended = true;
            }
            FrameInputs in{};
            in.players[0] = inp;
            step_frame(gs, in, rules);
        }
        EXPECT_TRUE(defended);
    }
}

EDGECASE_TEST(test_cpu_starship_cruiser_climbs_dorsal_fin_cliff) {
    const SimRules rules = SimRules::defaults();
    const auto roster = make_roster(CharacterId::Base, CharacterId::Titan);
    GameState gs = init_game_state(0x6101u, 2u, roster, 3u, StageId::StarshipCruiser, rules, false);
    const StageDef& st = rules.stage(StageId::StarshipCruiser);

    // P0 (CPU Lv 6) on forward bow deck right of the 4.8u sheer dorsal fin cliff (x = +3.2)
    const Fixed32 start_x = Fixed32::from_ratio(320, 100);
    gs.fighters[0].pos = Vec2{start_x, sample_solid_top_y(st.solids[2], start_x)};
    gs.fighters[0].grounded = 1u;
    gs.fighters[0].facing = -1;
    gs.fighters[0].action_state = ActionState::Idle;

    // P1 (stationary target) up on the dorsal fin slope (x = -1.6)
    const Fixed32 target_x = Fixed32::from_ratio(-160, 100);
    gs.fighters[1].pos = Vec2{target_x, sample_solid_top_y(st.solids[1], target_x)};
    gs.fighters[1].grounded = 1u;
    gs.fighters[1].facing = 1;
    gs.fighters[1].action_state = ActionState::Idle;

    CpuBrain cpu0{};
    cpu0.reset(0x6102u);

    bool cleared_fin_cliff = false;
    for (int f = 0; f < 180; ++f) {
        FrameInputs in{};
        in.players[0] = cpu0.compute_input(gs, 0u, 6u, rules);
        step_frame(gs, in, rules);
        if (gs.fighters[0].pos.x < Fixed32::from_ratio(115, 100) &&
            gs.fighters[0].pos.y > Fixed32::from_ratio(150, 100)) {
            cleared_fin_cliff = true;
            break;
        }
    }
    EXPECT_TRUE(cleared_fin_cliff);
    EXPECT_EQ(gs.fighters[0].stocks, static_cast<uint8_t>(3u));
}

EDGECASE_TEST(test_cpu_picks_up_and_uses_arena_items) {
    const SimRules rules = SimRules::defaults();

    // 1. Pursues, picks up, and fires ArcBlaster
    {
        const auto roster = make_roster(CharacterId::Base, CharacterId::Titan);
        GameState gs = init_game_state(0x6201u, 2u, roster, 3u, StageId::Arena, rules, false, ItemsMode::Med);
        const StageDef& st = rules.stage(StageId::Arena);
        gs.fighters[0].pos = Vec2{Fixed32::from_int(-4), Fixed32::zero()};
        gs.fighters[0].facing = 1;
        gs.fighters[1].pos = Vec2{Fixed32::from_int(5), Fixed32::zero()};
        gs.fighters[1].facing = -1;

        const int8_t slot = spawn_item(gs, ItemKind::ArcBlaster, Vec2{Fixed32::from_ratio(-180, 100), Fixed32::zero()}, st, false);
        EXPECT_TRUE(slot >= 0);
        gs.items[static_cast<std::size_t>(slot)].phase = ItemPhase::Grounded;
        gs.items[static_cast<std::size_t>(slot)].pos = Vec2{Fixed32::from_ratio(-180, 100), Fixed32::zero()};

        CpuBrain cpu0{};
        cpu0.reset(0x6202u);
        bool picked_up = false;
        bool fired_bolt = false;
        for (int f = 0; f < 180; ++f) {
            FrameInputs in{};
            in.players[0] = cpu0.compute_input(gs, 0u, 7u, rules);
            step_frame(gs, in, rules);
            if (gs.fighters[0].held_item >= 0) {
                picked_up = true;
            }
            for (const ProjectileState& pr : gs.projectiles) {
                if (pr.active != 0u && pr.owner == 0 && pr.move_id == kProjMoveIdArcBolt) {
                    fired_bolt = true;
                }
            }
        }
        EXPECT_TRUE(picked_up);
        EXPECT_TRUE(fired_bolt);
    }

    // 2. High-damage CPU pursues MendCore and heals
    {
        const auto roster = make_roster(CharacterId::Striker, CharacterId::Base);
        GameState gs = init_game_state(0x6203u, 2u, roster, 3u, StageId::Arena, rules, false, ItemsMode::Med);
        const StageDef& st = rules.stage(StageId::Arena);
        gs.fighters[0].pos = Vec2{Fixed32::from_int(-4), Fixed32::zero()};
        gs.fighters[0].damage = Fixed32::from_int(80);
        gs.fighters[1].pos = Vec2{Fixed32::from_int(8), Fixed32::zero()};

        const int8_t slot = spawn_item(gs, ItemKind::MendCore, Vec2{Fixed32::from_ratio(-150, 100), Fixed32::zero()}, st, false);
        EXPECT_TRUE(slot >= 0);
        gs.items[static_cast<std::size_t>(slot)].phase = ItemPhase::Grounded;
        gs.items[static_cast<std::size_t>(slot)].pos = Vec2{Fixed32::from_ratio(-150, 100), Fixed32::zero()};

        CpuBrain cpu0{};
        cpu0.reset(0x6204u);
        for (int f = 0; f < 140; ++f) {
            FrameInputs in{};
            in.players[0] = cpu0.compute_input(gs, 0u, 7u, rules);
            step_frame(gs, in, rules);
        }
        EXPECT_TRUE(gs.fighters[0].damage < Fixed32::from_int(75));
    }
}

EDGECASE_TEST(test_cpu_data_driven_specials_and_stance_release) {
    const SimRules rules = SimRules::defaults();

    // 1. Zephyr cancels grounded MonolithDrop stance cleanly instead of sitting frozen
    {
        const auto roster = make_roster(CharacterId::Zephyr, CharacterId::Base);
        GameState gs = init_game_state(0x6301u, 2u, roster, 3u, StageId::Arena, rules, false);
        gs.fighters[0].pos = Vec2{Fixed32::from_int(-2), Fixed32::zero()};
        gs.fighters[0].grounded = 1u;
        gs.fighters[0].action_state = ActionState::Attack;
        gs.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::DownSpecial);
        gs.fighters[0].special_phase = 2u;
        gs.fighters[0].state_frame = 20u;
        gs.fighters[1].pos = Vec2{Fixed32::from_int(5), Fixed32::zero()};

        CpuBrain cpu0{};
        cpu0.reset(0x6302u);
        const PlayerInput inp = cpu0.compute_input(gs, 0u, 5u, rules);
        EXPECT_TRUE(inp.has_button(InputButton::Special) || inp.has_button(InputButton::Jump));
    }

    // 2. Titan aborts/releases SpecialCharge when opponent closes inside 4.5u
    {
        const auto roster = make_roster(CharacterId::Titan, CharacterId::Striker);
        GameState gs = init_game_state(0x6303u, 2u, roster, 3u, StageId::Arena, rules, false);
        gs.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        gs.fighters[0].facing = 1;
        gs.fighters[0].action_state = ActionState::SpecialCharge;
        gs.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::NeutralSpecial);
        gs.fighters[0].state_frame = 10u;
        gs.fighters[0].special_charge = 35u;
        gs.fighters[1].pos = Vec2{Fixed32::from_ratio(220, 100), Fixed32::zero()};
        gs.fighters[1].facing = -1;

        CpuBrain cpu0{};
        cpu0.reset(0x6304u);
        bool exited_charge = false;
        for (int f = 0; f < 25; ++f) {
            FrameInputs in{};
            in.players[0] = cpu0.compute_input(gs, 0u, 7u, rules);
            step_frame(gs, in, rules);
            if (gs.fighters[0].action_state != ActionState::SpecialCharge) {
                exited_charge = true;
                break;
            }
        }
        EXPECT_TRUE(exited_charge);
    }

    // 3. Quake fires terrain-hugging SeismicWave at mid-range
    {
        const auto roster = make_roster(CharacterId::Quake, CharacterId::Base);
        GameState gs = init_game_state(0x6305u, 2u, roster, 3u, StageId::Arena, rules, false);
        gs.fighters[0].pos = Vec2{Fixed32::from_int(-4), Fixed32::zero()};
        gs.fighters[0].facing = 1;
        gs.fighters[1].pos = Vec2{Fixed32::from_ratio(260, 100), Fixed32::zero()};
        gs.fighters[1].facing = -1;

        CpuBrain cpu0{};
        cpu0.reset(0x6306u);
        bool fired_seismic = false;
        for (int f = 0; f < 180; ++f) {
            FrameInputs in{};
            in.players[0] = cpu0.compute_input(gs, 0u, 7u, rules);
            step_frame(gs, in, rules);
            for (const ProjectileState& pr : gs.projectiles) {
                if (pr.active != 0u && pr.owner == 0 && (pr.flags & kProjFlagSeismicWave) != 0u) {
                    fired_seismic = true;
                }
            }
            if (fired_seismic) {
                break;
            }
        }
        EXPECT_TRUE(fired_seismic);
    }
}

EDGECASE_TEST(test_cpu_multiplayer_target_hysteresis_4p) {
    const SimRules rules = SimRules::defaults();
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Base, CharacterId::Striker, CharacterId::Blitz, CharacterId::Zephyr,
        CharacterId::Titan, CharacterId::Quake,
    };
    GameState gs = init_game_state(0x6401u, 4u, roster, 3u, StageId::Arena, rules, true, ItemsMode::Low);
    std::array<CpuBrain, 4> brains{};
    for (std::size_t i = 0u; i < 4u; ++i) {
        brains[i].reset(0x6410u + static_cast<uint32_t>(i * 97u));
    }

    Fixed32 total_damage = Fixed32::zero();
    for (int f = 0; f < 300; ++f) {
        FrameInputs in{};
        for (std::size_t i = 0u; i < 4u; ++i) {
            in.players[i] = brains[i].compute_input(gs, i, 5u, rules);
        }
        step_frame(gs, in, rules);
    }
    int alive_count = 0;
    for (std::size_t i = 0u; i < 4u; ++i) {
        total_damage = total_damage + gs.fighters[i].damage;
        if (gs.fighters[i].stocks > 0u) {
            ++alive_count;
        }
    }
    EXPECT_TRUE(alive_count >= 3);
    EXPECT_TRUE(total_damage > Fixed32::from_int(10));
}

EDGECASE_TEST(test_cpu_difficulty_progression_lv9_beats_lv1) {
    const SimRules rules = SimRules::defaults();
    const std::array<StageId, 3> stages = {StageId::Arena, StageId::StarshipCruiser, StageId::CalderaForge};
    int lv9_score = 0;
    int lv1_score = 0;
    Fixed32 lv1_damage_dealt = Fixed32::zero();

    for (std::size_t s = 0u; s < stages.size(); ++s) {
        const auto roster = make_roster(CharacterId::Base, CharacterId::Base);
        GameState gs = init_game_state(0x6500u + static_cast<uint32_t>(s), 2u, roster, 3u, stages[s], rules, true);
        CpuBrain cpu9{};
        CpuBrain cpu1{};
        cpu9.reset(0x6510u + static_cast<uint32_t>(s * 31u));
        cpu1.reset(0x6590u + static_cast<uint32_t>(s * 47u));

        for (int f = 0; f < 3000; ++f) {
            if (gs.fighters[0].stocks == 0u || gs.fighters[1].stocks == 0u) {
                break;
            }
            FrameInputs in{};
            in.players[0] = cpu9.compute_input(gs, 0u, 9u, rules);
            in.players[1] = cpu1.compute_input(gs, 1u, 1u, rules);
            step_frame(gs, in, rules);
        }
        lv1_damage_dealt = lv1_damage_dealt + gs.fighters[0].damage +
                           Fixed32::from_int(static_cast<int>(3u - gs.fighters[0].stocks) * 100);
        const int p0_val = static_cast<int>(gs.fighters[0].stocks) * 200 - static_cast<int>(gs.fighters[0].damage.raw >> 16);
        const int p1_val = static_cast<int>(gs.fighters[1].stocks) * 200 - static_cast<int>(gs.fighters[1].damage.raw >> 16);
        if (p0_val > p1_val) {
            ++lv9_score;
        } else if (p1_val > p0_val) {
            ++lv1_score;
        }
    }

    EXPECT_TRUE(lv9_score >= 2);
    EXPECT_TRUE(lv9_score > lv1_score);
    EXPECT_TRUE(lv1_damage_dealt > Fixed32::zero());
}

EDGECASE_TEST(test_cpu_custom_slot_adapts_dynamically) {
    SimRules rules = SimRules::defaults();
    // Give Custom1 Quake's SeismicWave NeutralSpecial dynamically
    rules.characters[static_cast<std::size_t>(CharacterId::Custom1)] =
        rules.character(CharacterId::Quake);

    const auto roster = make_roster(CharacterId::Custom1, CharacterId::Base);
    GameState gs = init_game_state(0x6601u, 2u, roster, 3u, StageId::Arena, rules, false);
    gs.fighters[0].pos = Vec2{Fixed32::from_int(-4), Fixed32::zero()};
    gs.fighters[0].facing = 1;
    gs.fighters[1].pos = Vec2{Fixed32::from_ratio(260, 100), Fixed32::zero()};
    gs.fighters[1].facing = -1;

    CpuBrain cpu0{};
    cpu0.reset(0x6602u);
    bool fired_seismic = false;
    for (int f = 0; f < 180; ++f) {
        FrameInputs in{};
        in.players[0] = cpu0.compute_input(gs, 0u, 7u, rules);
        step_frame(gs, in, rules);
        for (const ProjectileState& pr : gs.projectiles) {
            if (pr.active != 0u && pr.owner == 0 && (pr.flags & kProjFlagSeismicWave) != 0u) {
                fired_seismic = true;
            }
        }
        if (fired_seismic) {
            break;
        }
    }
    EXPECT_TRUE(fired_seismic);
}

EDGECASE_TEST(test_cpu_layer3_executes_real_roll_or_spotdodge) {
    const SimRules rules = SimRules::defaults();
    // Striker has no CounterRiposte on DownSpecial, so close-range grounded defense uses Shield / Roll / SpotDodge.
    const auto roster = make_roster(CharacterId::Striker, CharacterId::Base);
    bool observed_dodge = false;

    for (uint32_t seed = 0u; seed < 24u && !observed_dodge; ++seed) {
        GameState gs = init_game_state(0x7700u + seed, 2u, roster, 3u, StageId::Arena, rules, false);
        gs.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        gs.fighters[0].facing = 1;
        gs.fighters[1].pos = Vec2{Fixed32::from_ratio(185, 100), Fixed32::zero()};
        gs.fighters[1].facing = -1;

        CpuBrain cpu0{};
        cpu0.reset(0x8800u + seed * 37u);

        // Warm perception ring with calm neutral frames
        for (int f = 0; f < 24; ++f) {
            FrameInputs in{};
            in.players[0] = cpu0.compute_input(gs, 0u, 9u, rules);
            gs.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
            gs.fighters[0].vel = Vec2{};
            gs.fighters[0].grounded = 1u;
            gs.fighters[0].action_state = ActionState::Idle;
            gs.fighters[1].pos = Vec2{Fixed32::from_ratio(185, 100), Fixed32::zero()};
            gs.fighters[1].vel = Vec2{};
            gs.fighters[1].grounded = 1u;
            gs.fighters[1].action_state = ActionState::Idle;
            step_frame(gs, in, rules);
        }

        // Launch a close-range ForwardStrong from P1 toward P0
        for (int f = 0; f < 30; ++f) {
            FrameInputs in{};
            in.players[0] = cpu0.compute_input(gs, 0u, 9u, rules);
            if (f == 0) {
                in.players[1].stick_x = -127;
                in.players[1].buttons = InputButton::Attack;
            }
            step_frame(gs, in, rules);
            if (gs.fighters[0].action_state == ActionState::Roll ||
                gs.fighters[0].action_state == ActionState::SpotDodge) {
                observed_dodge = true;
                break;
            }
        }
    }
    EXPECT_TRUE(observed_dodge);
}

EDGECASE_TEST(test_cpu_caldera_forge_crosses_center_lava_pit_toward_opponent) {
    const SimRules rules = SimRules::defaults();
    const auto roster = make_roster(CharacterId::Base, CharacterId::Titan);
    GameState gs = init_game_state(0x7801u, 2u, roster, 3u, StageId::CalderaForge, rules, false);
    const StageDef& st = rules.stage(StageId::CalderaForge);
    const SolidBlockDef right_isl = effective_solid(st, 2u);
    // Airborne mid-jump directly over Caldera Forge's central lava trench heading toward right island
    gs.fighters[0].pos = Vec2{Fixed32::from_int(-2), Fixed32::from_ratio(110, 100)};
    gs.fighters[0].vel = Vec2{Fixed32::from_ratio(15, 100), Fixed32::from_ratio(10, 100)};
    gs.fighters[0].facing = 1;
    gs.fighters[0].grounded = 0u;
    gs.fighters[0].action_state = ActionState::Jump;
    gs.fighters[0].jumps_remaining = 1u;
    gs.fighters[1].pos = Vec2{Fixed32::from_int(8), sample_solid_top_y(right_isl, Fixed32::from_int(8))};
    gs.fighters[1].facing = -1;
    gs.fighters[1].grounded = 1u;

    CpuBrain cpu0{};
    cpu0.reset(0x7802u);
    const PlayerInput first_air_in = cpu0.compute_input(gs, 0u, 6u, rules);
    // Must keep steering forward right (+127) across the center pit instead of pulling back to outer ledge -17
    EXPECT_TRUE(first_air_in.stick_x > 0);

    bool crossed_to_right_island = false;
    for (int f = 0; f < 180; ++f) {
        FrameInputs in{};
        in.players[0] = (f == 0) ? first_air_in : cpu0.compute_input(gs, 0u, 6u, rules);
        step_frame(gs, in, rules);
        if (gs.fighters[0].pos.x > Fixed32::from_ratio(350, 100) && gs.fighters[0].grounded != 0u) {
            crossed_to_right_island = true;
            break;
        }
    }
    EXPECT_EQ(gs.fighters[0].stocks, static_cast<uint8_t>(3u));
    EXPECT_TRUE(crossed_to_right_island);
}

EDGECASE_TEST(test_cpu_overhang_clearance_under_arena_underside) {
    const SimRules rules = SimRules::defaults();
    const auto roster = make_roster(CharacterId::Base, CharacterId::Titan);
    GameState gs = init_game_state(0x7901u, 2u, roster, 3u, StageId::Arena, rules, false);
    const StageDef& st = rules.stage(StageId::Arena);
    // Directly beneath Arena's solid underside with void below (bottom_y = -6.0, floor_x_max = +14.0)
    gs.fighters[0].pos = Vec2{st.floor_x_max - Fixed32::from_ratio(260, 100), st.bottom_y - Fixed32::from_ratio(35, 100)};
    gs.fighters[0].vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(-8, 100)};
    gs.fighters[0].grounded = 0u;
    gs.fighters[0].action_state = ActionState::Fall;
    gs.fighters[0].jumps_remaining = 1u;
    gs.fighters[1].pos = Vec2{Fixed32::from_int(-6), Fixed32::zero()};

    CpuBrain cpu0{};
    cpu0.reset(0x7902u);
    bool steered_out_past_overhang = false;
    bool recovered = false;
    for (int f = 0; f < 240; ++f) {
        FrameInputs in{};
        in.players[0] = cpu0.compute_input(gs, 0u, 7u, rules);
        if (f == 0) {
            // Must steer outward right (+127) toward clear edge, NOT inward into ceiling
            EXPECT_TRUE(in.players[0].stick_x > 0);
        }
        step_frame(gs, in, rules);
        if (gs.fighters[0].pos.x > st.floor_x_max) {
            steered_out_past_overhang = true;
        }
        if (gs.fighters[0].grounded != 0u || gs.fighters[0].action_state == ActionState::LedgeHang) {
            recovered = true;
            break;
        }
    }
    EXPECT_TRUE(steered_out_past_overhang);
    EXPECT_EQ(gs.fighters[0].stocks, static_cast<uint8_t>(3u));
    EXPECT_TRUE(recovered);
}

EDGECASE_TEST(test_cpu_mashes_out_of_swallowed_scaled_by_level) {
    const SimRules rules = SimRules::defaults();
    const auto roster = make_roster(CharacterId::Zephyr, CharacterId::Base);

    auto run_escape = [&](uint8_t level, uint32_t seed) -> int {
        GameState gs = init_game_state(seed, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        gs.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        gs.fighters[0].facing = 1;
        gs.fighters[0].action_state = ActionState::InhaleCarry;
        gs.fighters[0].state_frame = 5u;
        gs.fighters[0].grab_partner = 1;
        gs.fighters[0].grab_timer = 75u;
        gs.fighters[1].pos = gs.fighters[0].pos;
        gs.fighters[1].action_state = ActionState::Swallowed;
        gs.fighters[1].grab_partner = 0;
        gs.fighters[1].grounded = 0u;

        CpuBrain victim_cpu{};
        victim_cpu.reset(seed ^ 0x4321u);
        for (int f = 0; f < 80; ++f) {
            FrameInputs in{};
            in.players[1] = victim_cpu.compute_input(gs, 1u, level, rules);
            step_frame(gs, in, rules);
            if (gs.fighters[1].action_state != ActionState::Swallowed) {
                return f;
            }
        }
        return 80;
    };

    const int lv1_escape = run_escape(1u, 0x6721u);
    const int lv9_escape = run_escape(9u, 0x6721u);
    EXPECT_TRUE(lv1_escape < 70);
    EXPECT_TRUE(lv9_escape < lv1_escape);
    EXPECT_TRUE(lv9_escape <= 28);
}

EDGECASE_TEST(test_cpu_zephyr_in_inhale_carry_copies_or_spits) {
    const SimRules rules = SimRules::defaults();
    const auto roster = make_roster(CharacterId::Zephyr, CharacterId::Titan);

    bool saw_copy = false;
    bool saw_spit = false;
    for (uint32_t seed = 0u; seed < 24u && !(saw_copy && saw_spit); ++seed) {
        GameState gs = init_game_state(0x6730u + seed, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        // Positioned on LEFT half (x = -4, facing RIGHT) -> deliberate spit must turn LEFT (-1) toward nearest edge!
        gs.fighters[0].pos = Vec2{Fixed32::from_int(-4), Fixed32::zero()};
        gs.fighters[0].facing = 1;
        gs.fighters[0].action_state = ActionState::InhaleCarry;
        gs.fighters[0].state_frame = 0u;
        gs.fighters[0].grab_partner = 1;
        gs.fighters[0].grab_timer = 85u;
        gs.fighters[1].pos = gs.fighters[0].pos;
        gs.fighters[1].action_state = ActionState::Swallowed;
        gs.fighters[1].grab_partner = 0;
        gs.fighters[1].grounded = 0u;

        CpuBrain zephyr_cpu{};
        zephyr_cpu.reset(0x7730u + seed * 53u);
        for (int f = 0; f < 40; ++f) {
            FrameInputs in{};
            in.players[0] = zephyr_cpu.compute_input(gs, 0u, 7u, rules);
            step_frame(gs, in, rules);
            if (gs.fighters[0].copied_character == static_cast<int8_t>(CharacterId::Titan)) {
                saw_copy = true;
                break;
            }
            if (gs.fighters[1].action_state == ActionState::SpitStar) {
                saw_spit = true;
                EXPECT_EQ(gs.fighters[1].facing, static_cast<int8_t>(-1));
                break;
            }
        }
    }
    EXPECT_TRUE(saw_copy);
    EXPECT_TRUE(saw_spit);

    // When Zephyr already has a copied ability, CPU prefers spitting toward nearest edge (-1) instead of re-swallowing
    {
        GameState gs = init_game_state(0x6739u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        gs.fighters[0].pos = Vec2{Fixed32::from_int(-4), Fixed32::zero()};
        gs.fighters[0].facing = 1;
        gs.fighters[0].copied_character = static_cast<int8_t>(CharacterId::Blitz);
        gs.fighters[0].action_state = ActionState::InhaleCarry;
        gs.fighters[0].state_frame = 0u;
        gs.fighters[0].grab_partner = 1;
        gs.fighters[0].grab_timer = 85u;
        gs.fighters[1].pos = gs.fighters[0].pos;
        gs.fighters[1].action_state = ActionState::Swallowed;
        gs.fighters[1].grab_partner = 0;
        gs.fighters[1].grounded = 0u;

        CpuBrain zephyr_cpu{};
        zephyr_cpu.reset(0x7739u);
        bool spat_left = false;
        for (int f = 0; f < 40; ++f) {
            FrameInputs in{};
            in.players[0] = zephyr_cpu.compute_input(gs, 0u, 7u, rules);
            step_frame(gs, in, rules);
            if (gs.fighters[1].action_state == ActionState::SpitStar) {
                spat_left = (gs.fighters[1].facing == static_cast<int8_t>(-1));
                break;
            }
        }
        EXPECT_TRUE(spat_left);
        EXPECT_EQ(gs.fighters[0].copied_character, static_cast<int8_t>(CharacterId::Blitz));
    }
}

EDGECASE_TEST(test_cpu_zephyr_sustains_inhale_vortex_to_capture) {
    const SimRules rules = SimRules::defaults();
    const auto roster = make_roster(CharacterId::Zephyr, CharacterId::Base);
    GameState gs = init_game_state(0x6740u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
    gs.fighters[0].pos = Vec2{Fixed32::from_int(-2), Fixed32::zero()};
    gs.fighters[0].facing = 1;
    gs.fighters[0].action_state = ActionState::Attack;
    gs.fighters[0].active_move_id = static_cast<uint16_t>(MoveId::NeutralSpecial);
    gs.fighters[0].state_frame = 3u;
    gs.fighters[0].special_phase = 0u;
    // Place opponent at 2.95u holding slow walk away so a non-held tap ends at f18 without capturing!
    gs.fighters[1].pos = Vec2{Fixed32::from_ratio(95, 100), Fixed32::zero()};
    gs.fighters[1].facing = 1;

    CpuBrain zephyr_cpu{};
    zephyr_cpu.reset(0x6741u);
    bool held_past_18 = false;
    bool captured = false;
    for (int f = 0; f < 36; ++f) {
        FrameInputs in{};
        in.players[0] = zephyr_cpu.compute_input(gs, 0u, 7u, rules);
        in.players[1].stick_x = 80;  // Slow walk away resisting suction
        if (gs.fighters[0].action_state == ActionState::Attack &&
            gs.fighters[0].state_frame >= 18u &&
            in.players[0].has_button(InputButton::Special)) {
            held_past_18 = true;
        }
        step_frame(gs, in, rules);
        if (gs.fighters[0].action_state == ActionState::InhaleCarry) {
            captured = true;
            break;
        }
    }
    EXPECT_TRUE(held_past_18);
    EXPECT_TRUE(captured);
}

EDGECASE_TEST(test_cpu_obsidian_citadel_multitier_climb_and_drop) {
    const SimRules rules = SimRules::defaults();
    const StageDef& spire = rules.stage(StageId::Spire);

    // 1. Cavern -> Upper Battlements for ALL 6 fighters (target gently strafes across x=+-1.5 to verify no oscillation)
    const std::array<CharacterId, 6> all_fighters = {
        CharacterId::Base, CharacterId::Striker, CharacterId::Blitz,
        CharacterId::Zephyr, CharacterId::Titan, CharacterId::Quake,
    };
    for (CharacterId cid : all_fighters) {
        const auto roster = make_roster(cid, CharacterId::Base);
        GameState gs = init_game_state(0x6901u + static_cast<uint32_t>(cid), 2u, roster, 3u, StageId::Spire, rules, false);
        const Fixed32 start_x = Fixed32::from_int(-1);
        gs.fighters[0].pos = Vec2{start_x, sample_solid_top_y(spire.solids[3], start_x)};
        gs.fighters[0].grounded = 1u;
        gs.fighters[0].action_state = ActionState::Idle;
        gs.fighters[0].facing = 1;

        gs.fighters[1].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        gs.fighters[1].grounded = 1u;
        gs.fighters[1].action_state = ActionState::Idle;

        CpuBrain cpu0{};
        cpu0.reset(0x6910u + static_cast<uint32_t>(cid) * 17u);
        bool reached_upper = false;
        for (int f = 0; f < 360; ++f) {
            FrameInputs in{};
            in.players[0] = cpu0.compute_input(gs, 0u, 6u, rules);
            // Gently shift P1 across x = +-1.5 while staying on upper deck to stress exit-side commitment
            const int32_t osc_x = ((f / 30) % 2 == 0) ? 150 : -150;
            gs.fighters[1].pos = Vec2{Fixed32::from_ratio(osc_x, 100), Fixed32::zero()};
            gs.fighters[1].vel = Vec2::zero();
            gs.fighters[1].grounded = 1u;
            gs.fighters[1].action_state = ActionState::Idle;

            step_frame(gs, in, rules);
            if (gs.fighters[0].pos.y >= Fixed32::from_ratio(-25, 100) &&
                abs(gs.fighters[0].pos.x) <= Fixed32::from_int(15)) {
                reached_upper = true;
                break;
            }
        }
        EXPECT_EQ(gs.fighters[0].stocks, static_cast<uint8_t>(3u));
        EXPECT_TRUE(reached_upper);
    }

    // 2. Upper Battlements -> Cavern for Vanguard & Titan
    for (CharacterId cid : {CharacterId::Base, CharacterId::Titan}) {
        const auto roster = make_roster(cid, CharacterId::Base);
        GameState gs = init_game_state(0x6920u + static_cast<uint32_t>(cid), 2u, roster, 3u, StageId::Spire, rules, false);
        gs.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        gs.fighters[0].grounded = 1u;
        gs.fighters[0].action_state = ActionState::Idle;

        gs.fighters[1].pos = Vec2{Fixed32::zero(), sample_solid_top_y(spire.solids[3], Fixed32::zero())};
        gs.fighters[1].grounded = 1u;
        gs.fighters[1].action_state = ActionState::Idle;

        CpuBrain cpu0{};
        cpu0.reset(0x6930u + static_cast<uint32_t>(cid) * 19u);
        bool reached_cavern = false;
        for (int f = 0; f < 300; ++f) {
            FrameInputs in{};
            in.players[0] = cpu0.compute_input(gs, 0u, 6u, rules);
            gs.fighters[1].pos = Vec2{Fixed32::zero(), sample_solid_top_y(spire.solids[3], Fixed32::zero())};
            gs.fighters[1].vel = Vec2::zero();
            gs.fighters[1].grounded = 1u;
            gs.fighters[1].action_state = ActionState::Idle;

            step_frame(gs, in, rules);
            if (gs.fighters[0].pos.y <= Fixed32::from_ratio(-480, 100) &&
                abs(gs.fighters[0].pos.x) <= Fixed32::from_int(6)) {
                reached_cavern = true;
                break;
            }
        }
        EXPECT_EQ(gs.fighters[0].stocks, static_cast<uint8_t>(3u));
        EXPECT_TRUE(reached_cavern);
    }

    // 3. Open-Air Right Lower Terrace -> Upper Battlements without back-tracking deep into cavern
    {
        const auto roster = make_roster(CharacterId::Base, CharacterId::Base);
        GameState gs = init_game_state(0x6940u, 2u, roster, 3u, StageId::Spire, rules, false);
        const Fixed32 tx = Fixed32::from_ratio(1640, 100);
        gs.fighters[0].pos = Vec2{tx, sample_solid_top_y(spire.solids[4], tx)};
        gs.fighters[0].grounded = 1u;
        gs.fighters[0].facing = -1;
        gs.fighters[0].action_state = ActionState::Idle;

        gs.fighters[1].pos = Vec2{Fixed32::from_int(-4), Fixed32::zero()};
        gs.fighters[1].grounded = 1u;
        gs.fighters[1].action_state = ActionState::Idle;

        CpuBrain cpu0{};
        cpu0.reset(0x6941u);
        Fixed32 min_x_below_ceiling = Fixed32::from_int(100);
        bool reached_upper = false;
        for (int f = 0; f < 240; ++f) {
            FrameInputs in{};
            in.players[0] = cpu0.compute_input(gs, 0u, 6u, rules);
            gs.fighters[1].pos = Vec2{Fixed32::from_int(-4), Fixed32::zero()};
            gs.fighters[1].vel = Vec2::zero();
            gs.fighters[1].grounded = 1u;
            gs.fighters[1].action_state = ActionState::Idle;

            step_frame(gs, in, rules);
            if (gs.fighters[0].pos.y < Fixed32::from_ratio(-180, 100) &&
                gs.fighters[0].pos.x < min_x_below_ceiling) {
                min_x_below_ceiling = gs.fighters[0].pos.x;
            }
            if (gs.fighters[0].pos.y >= Fixed32::from_ratio(-25, 100) &&
                gs.fighters[0].pos.x <= Fixed32::from_int(15)) {
                reached_upper = true;
                break;
            }
        }
        EXPECT_EQ(gs.fighters[0].stocks, static_cast<uint8_t>(3u));
        EXPECT_TRUE(min_x_below_ceiling >= Fixed32::from_int(13));
        EXPECT_TRUE(reached_upper);
    }

    // 4. Single-tier stage safety: FinalGrid bot NEVER walks offstage chasing a target beneath the deck
    {
        const StageDef& fg = rules.stage(StageId::FinalGrid);
        const auto roster = make_roster(CharacterId::Base, CharacterId::Base);
        GameState gs = init_game_state(0x6950u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        gs.fighters[0].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        gs.fighters[0].grounded = 1u;
        gs.fighters[0].action_state = ActionState::Idle;

        CpuBrain cpu0{};
        cpu0.reset(0x6951u);
        for (int f = 0; f < 120; ++f) {
            gs.fighters[1].pos = Vec2{Fixed32::zero(), Fixed32::from_int(-7)};
            gs.fighters[1].vel = Vec2::zero();
            gs.fighters[1].grounded = 0u;
            gs.fighters[1].action_state = ActionState::Fall;

            FrameInputs in{};
            in.players[0] = cpu0.compute_input(gs, 0u, 6u, rules);
            step_frame(gs, in, rules);
            EXPECT_TRUE(abs(gs.fighters[0].pos.x) <= fg.floor_x_max);
        }
        EXPECT_EQ(gs.fighters[0].stocks, static_cast<uint8_t>(3u));
    }

    // 5. Starship Cruiser Lower Aft Hull -> Upper Aft Bridge (routes out past solid ceiling instead of bonking)
    {
        const StageDef& sc = rules.stage(StageId::StarshipCruiser);
        const auto roster = make_roster(CharacterId::Base, CharacterId::Base);
        GameState gs = init_game_state(0x6960u, 2u, roster, 3u, StageId::StarshipCruiser, rules, false);
        const Fixed32 hx = Fixed32::from_int(-9);
        gs.fighters[0].pos = Vec2{hx, sample_solid_top_y(sc.solids[0], hx)};
        gs.fighters[0].grounded = 1u;
        gs.fighters[0].action_state = ActionState::Idle;

        const Fixed32 bx = Fixed32::from_int(-9);
        const Fixed32 by = sample_solid_top_y(sc.solids[3], bx);
        gs.fighters[1].pos = Vec2{bx, by};
        gs.fighters[1].grounded = 1u;
        gs.fighters[1].action_state = ActionState::Idle;

        CpuBrain cpu0{};
        cpu0.reset(0x6961u);
        bool reached_bridge = false;
        for (int f = 0; f < 300; ++f) {
            FrameInputs in{};
            in.players[0] = cpu0.compute_input(gs, 0u, 6u, rules);
            gs.fighters[1].pos = Vec2{bx, by};
            gs.fighters[1].vel = Vec2::zero();
            gs.fighters[1].grounded = 1u;
            gs.fighters[1].action_state = ActionState::Idle;

            step_frame(gs, in, rules);
            if (gs.fighters[0].pos.y >= Fixed32::from_ratio(450, 100) &&
                gs.fighters[0].pos.x >= Fixed32::from_ratio(-1450, 100) &&
                gs.fighters[0].pos.x <= Fixed32::from_int(-4)) {
                reached_bridge = true;
                break;
            }
        }
        EXPECT_EQ(gs.fighters[0].stocks, static_cast<uint8_t>(3u));
        EXPECT_TRUE(reached_bridge);
    }
}

EDGECASE_TEST(test_pass69_review_fixes_cascade_starship_latch_and_offstage) {
    const SimRules rules = SimRules::defaults();

    // 1. Critical #1: CascadeGorge split ground-anchored cliffs must NOT trigger tier-separator cliff walk-off
    //    or suppress cross-gap projectiles/combat!
    {
        const StageDef& cg = rules.stage(StageId::CascadeGorge);
        const auto roster = make_roster(CharacterId::Base, CharacterId::Base);
        GameState gs = init_game_state(0x6970u, 2u, roster, 3u, StageId::CascadeGorge, rules, false);
        const Fixed32 p0x = Fixed32::from_int(5);
        gs.fighters[0].pos = Vec2{p0x, sample_solid_top_y(cg.solids[1], p0x)};
        gs.fighters[0].grounded = 1u;
        gs.fighters[0].facing = -1;
        gs.fighters[0].action_state = ActionState::Idle;

        const Fixed32 p1x = Fixed32::from_int(-5);
        const Fixed32 p1y = sample_solid_top_y(cg.solids[0], p1x);
        gs.fighters[1].pos = Vec2{p1x, p1y};
        gs.fighters[1].grounded = 1u;
        gs.fighters[1].facing = 1;
        gs.fighters[1].action_state = ActionState::Idle;

        CpuBrain cpu0{};
        cpu0.reset(0x6971u);
        bool fired_cross_gap_proj = false;
        Fixed32 min_y = Fixed32::from_int(100);
        for (int f = 0; f < 60; ++f) {
            FrameInputs in{};
            in.players[0] = cpu0.compute_input(gs, 0u, 9u, rules);
            gs.fighters[1].pos = Vec2{p1x, p1y};
            gs.fighters[1].vel = Vec2::zero();
            gs.fighters[1].grounded = 1u;
            gs.fighters[1].action_state = ActionState::Idle;

            step_frame(gs, in, rules);
            if (gs.fighters[0].pos.y < min_y) {
                min_y = gs.fighters[0].pos.y;
            }
            for (const ProjectileState& pr : gs.projectiles) {
                if (pr.active != 0u && pr.owner == 0 &&
                    gs.fighters[0].pos.x >= Fixed32::from_ratio(350, 100)) {
                    fired_cross_gap_proj = true;
                }
            }
            if (fired_cross_gap_proj) {
                break;
            }
        }
        EXPECT_EQ(gs.fighters[0].stocks, static_cast<uint8_t>(3u));
        EXPECT_TRUE(min_y >= Fixed32::from_ratio(-180, 100));
        EXPECT_TRUE(fired_cross_gap_proj);
    }

    // 2. Critical #2: StarshipCruiser bow hull (solids[2]) & forward wing spoiler (solids[4]) -> upper aft bridge
    {
        const StageDef& sc = rules.stage(StageId::StarshipCruiser);
        const Fixed32 bx = Fixed32::from_int(-9);
        const Fixed32 by = sample_solid_top_y(sc.solids[3], bx);

        struct StartCase {
            Fixed32 sx;
            uint8_t solid_idx;
            int max_frames;
            uint32_t seed;
        };
        const std::array<StartCase, 2> cases = {{
            {Fixed32::from_int(6), 2u, 360, 0x6972u},
            {Fixed32::from_int(11), 4u, 420, 0x6974u},
        }};
        for (const StartCase& c : cases) {
            const auto roster = make_roster(CharacterId::Base, CharacterId::Base);
            GameState gs = init_game_state(c.seed, 2u, roster, 3u, StageId::StarshipCruiser, rules, false);
            gs.fighters[0].pos = Vec2{c.sx, sample_solid_top_y(sc.solids[c.solid_idx], c.sx)};
            gs.fighters[0].grounded = 1u;
            gs.fighters[0].facing = -1;
            gs.fighters[0].action_state = ActionState::Idle;
            gs.fighters[1].pos = Vec2{bx, by};
            gs.fighters[1].grounded = 1u;
            gs.fighters[1].action_state = ActionState::Idle;

            CpuBrain cpu0{};
            cpu0.reset(c.seed + 1u);
            bool reached_bridge = false;
            for (int f = 0; f < c.max_frames; ++f) {
                FrameInputs in{};
                in.players[0] = cpu0.compute_input(gs, 0u, 6u, rules);
                gs.fighters[1].pos = Vec2{bx, by};
                gs.fighters[1].vel = Vec2::zero();
                gs.fighters[1].grounded = 1u;
                gs.fighters[1].action_state = ActionState::Idle;

                step_frame(gs, in, rules);
                if (gs.fighters[0].pos.y >= Fixed32::from_ratio(450, 100) &&
                    gs.fighters[0].pos.x >= Fixed32::from_ratio(-1450, 100) &&
                    gs.fighters[0].pos.x <= Fixed32::from_int(-4)) {
                    reached_bridge = true;
                    break;
                }
            }
            EXPECT_EQ(gs.fighters[0].stocks, static_cast<uint8_t>(3u));
            EXPECT_TRUE(reached_bridge);
        }
    }

    // 3. Important #3: Stale tier_exit_dir_ clears on hitstun/knockback so Spire terrace bot climbs nearest right side
    {
        const StageDef& spire = rules.stage(StageId::Spire);
        const auto roster = make_roster(CharacterId::Base, CharacterId::Base);
        GameState gs = init_game_state(0x6976u, 2u, roster, 3u, StageId::Spire, rules, false);
        const Fixed32 cx = Fixed32::from_int(-2);
        gs.fighters[0].pos = Vec2{cx, sample_solid_top_y(spire.solids[3], cx)};
        gs.fighters[0].grounded = 1u;
        gs.fighters[0].action_state = ActionState::Idle;
        gs.fighters[1].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
        gs.fighters[1].grounded = 1u;
        gs.fighters[1].action_state = ActionState::Idle;

        CpuBrain cpu0{};
        cpu0.reset(0x6977u);
        // Step 25 frames in cavern so CPU commits to left exit (tier_exit_dir_ == -1)
        for (int f = 0; f < 25; ++f) {
            FrameInputs in{};
            in.players[0] = cpu0.compute_input(gs, 0u, 6u, rules);
            gs.fighters[1].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
            gs.fighters[1].vel = Vec2::zero();
            step_frame(gs, in, rules);
        }
        EXPECT_TRUE(gs.fighters[0].pos.x < cx);

        // Simulate knockback hitstun landing P0 on right open-air lower terrace (x = +16.4)
        gs.fighters[0].action_state = ActionState::Hitstun;
        gs.fighters[0].hitstun_frames = 3u;
        gs.fighters[0].grounded = 0u;
        for (int f = 0; f < 3; ++f) {
            FrameInputs in{};
            in.players[0] = cpu0.compute_input(gs, 0u, 6u, rules);
            step_frame(gs, in, rules);
        }
        const Fixed32 rx = Fixed32::from_ratio(1640, 100);
        gs.fighters[0].pos = Vec2{rx, sample_solid_top_y(spire.solids[4], rx)};
        gs.fighters[0].vel = Vec2::zero();
        gs.fighters[0].knockback_vel = Vec2::zero();
        gs.fighters[0].grounded = 1u;
        gs.fighters[0].action_state = ActionState::Idle;
        gs.fighters[0].hitstun_frames = 0u;

        Fixed32 min_x_below_ceiling = Fixed32::from_int(100);
        bool reached_upper = false;
        for (int f = 0; f < 240; ++f) {
            FrameInputs in{};
            in.players[0] = cpu0.compute_input(gs, 0u, 6u, rules);
            gs.fighters[1].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
            gs.fighters[1].vel = Vec2::zero();
            gs.fighters[1].grounded = 1u;
            gs.fighters[1].action_state = ActionState::Idle;
            step_frame(gs, in, rules);
            if (gs.fighters[0].pos.y < Fixed32::from_ratio(-180, 100) &&
                gs.fighters[0].pos.x < min_x_below_ceiling) {
                min_x_below_ceiling = gs.fighters[0].pos.x;
            }
            if (gs.fighters[0].pos.y >= Fixed32::from_ratio(-25, 100) &&
                abs(gs.fighters[0].pos.x) <= Fixed32::from_int(15)) {
                reached_upper = true;
                break;
            }
        }
        EXPECT_EQ(gs.fighters[0].stocks, static_cast<uint8_t>(3u));
        EXPECT_TRUE(min_x_below_ceiling >= Fixed32::from_int(13));
        EXPECT_TRUE(reached_upper);
    }

    // 4. Important #4: Spire upper-deck bot must NOT drop off battlements when opponent is far offstage below
    {
        const StageDef& spire = rules.stage(StageId::Spire);
        const auto roster = make_roster(CharacterId::Base, CharacterId::Base);
        GameState gs = init_game_state(0x6978u, 2u, roster, 3u, StageId::Spire, rules, false);
        const Fixed32 ux = Fixed32::from_int(8);
        gs.fighters[0].pos = Vec2{ux, sample_solid_top_y(spire.solids[2], ux)};
        gs.fighters[0].grounded = 1u;
        gs.fighters[0].action_state = ActionState::Idle;

        CpuBrain cpu0{};
        cpu0.reset(0x6979u);
        for (int f = 0; f < 120; ++f) {
            gs.fighters[1].pos = Vec2{Fixed32::from_int(24), Fixed32::from_int(-8)};
            gs.fighters[1].vel = Vec2::zero();
            gs.fighters[1].grounded = 0u;
            gs.fighters[1].action_state = ActionState::Fall;

            FrameInputs in{};
            in.players[0] = cpu0.compute_input(gs, 0u, 6u, rules);
            step_frame(gs, in, rules);
            EXPECT_TRUE(gs.fighters[0].pos.y >= Fixed32::from_ratio(-25, 100));
            EXPECT_TRUE(abs(gs.fighters[0].pos.x) <= Fixed32::from_int(15));
        }
        EXPECT_EQ(gs.fighters[0].stocks, static_cast<uint8_t>(3u));
    }
}

EDGECASE_TEST(test_pass70_esper_cpu_and_citadel_7_fighters_no_edge_plats) {
    const SimRules rules = SimRules::defaults();

    // 1. Esper offstage CPU steers Psi Thunder back into Esper to trigger Psi Rocket Launch & recover
    {
        const auto roster = make_roster(CharacterId::Esper, CharacterId::Base);
        GameState gs = init_game_state(0x7050u, 2u, roster, 3u, StageId::Arena, rules, false);
        gs.fighters[0].pos = Vec2{Fixed32::from_int(-20), Fixed32::from_int(-6)};
        gs.fighters[0].vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(-10, 100)};
        gs.fighters[0].grounded = 0u;
        gs.fighters[0].jumps_remaining = 0u;
        gs.fighters[0].facing = 1;
        gs.fighters[0].action_state = ActionState::Fall;

        gs.fighters[1].pos = Vec2{Fixed32::from_int(4), Fixed32::zero()};
        gs.fighters[1].grounded = 1u;
        gs.fighters[1].action_state = ActionState::Idle;

        CpuBrain cpu0{};
        cpu0.reset(0x7051u);
        bool saw_thunder = false;
        bool saw_rocket_launch = false;
        for (int f = 0; f < 180; ++f) {
            FrameInputs in{};
            in.players[0] = cpu0.compute_input(gs, 0u, 8u, rules);
            gs.fighters[1].pos = Vec2{Fixed32::from_int(4), Fixed32::zero()};
            gs.fighters[1].vel = Vec2::zero();
            step_frame(gs, in, rules);
            for (const ProjectileState& pr : gs.projectiles) {
                if (pr.active != 0u && pr.move_id == kProjMoveIdPsiThunder) {
                    saw_thunder = true;
                }
            }
            if (gs.fighters[0].action_state == ActionState::Attack &&
                gs.fighters[0].active_move_id == static_cast<uint16_t>(MoveId::UpSpecial) &&
                gs.fighters[0].special_phase == 1u) {
                saw_rocket_launch = true;
            }
            if (gs.fighters[0].pos.x >= Fixed32::from_int(-15) &&
                gs.fighters[0].pos.y >= Fixed32::from_ratio(-100, 100)) {
                break;
            }
        }
        EXPECT_TRUE(saw_thunder);
        EXPECT_TRUE(saw_rocket_launch);
        EXPECT_EQ(gs.fighters[0].stocks, static_cast<uint8_t>(3u));
        EXPECT_TRUE(gs.fighters[0].pos.y >= Fixed32::from_ratio(-100, 100));
    }

    // 2. Esper neutral/defensive AI: PsiBurn (3.5-8.0u), PsiFlash (5.0-10.5u), PsiMagnet vs energy proj
    {
        const auto roster = make_roster(CharacterId::Esper, CharacterId::Base);
        bool saw_burn = false;
        bool saw_flash = false;
        bool saw_magnet = false;

        GameState gs_b = init_game_state(0x7052u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        gs_b.fighters[0].pos = Vec2{Fixed32::from_int(-3), Fixed32::zero()};
        gs_b.fighters[0].facing = 1;
        gs_b.fighters[1].pos = Vec2{Fixed32::from_int(2), Fixed32::zero()};  // dx = 5.0u
        CpuBrain cb{};
        cb.reset(0x7053u);
        for (int f = 0; f < 120 && !saw_burn; ++f) {
            FrameInputs in{};
            in.players[0] = cb.compute_input(gs_b, 0u, 9u, rules);
            gs_b.fighters[0].pos = Vec2{Fixed32::from_int(-3), Fixed32::zero()};
            gs_b.fighters[1].pos = Vec2{Fixed32::from_int(2), Fixed32::zero()};
            step_frame(gs_b, in, rules);
            if (gs_b.fighters[0].active_move_id == static_cast<uint16_t>(MoveId::SideSpecial)) {
                saw_burn = true;
            }
        }
        EXPECT_TRUE(saw_burn);

        GameState gs_f = init_game_state(0x7054u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        gs_f.fighters[0].pos = Vec2{Fixed32::from_int(-5), Fixed32::zero()};
        gs_f.fighters[0].facing = 1;
        gs_f.fighters[1].pos = Vec2{Fixed32::from_int(4), Fixed32::zero()};  // dx = 9.0u
        CpuBrain cf{};
        cf.reset(0x7055u);
        for (int f = 0; f < 140 && !saw_flash; ++f) {
            FrameInputs in{};
            in.players[0] = cf.compute_input(gs_f, 0u, 9u, rules);
            gs_f.fighters[0].pos = Vec2{Fixed32::from_int(-5), Fixed32::zero()};
            gs_f.fighters[1].pos = Vec2{Fixed32::from_int(4), Fixed32::zero()};
            step_frame(gs_f, in, rules);
            if (gs_f.fighters[0].active_move_id == static_cast<uint16_t>(MoveId::NeutralSpecial)) {
                saw_flash = true;
            }
        }
        EXPECT_TRUE(saw_flash);

        int magnet_triggers = 0;
        for (uint32_t seed = 0x7057u; seed < 0x7061u; ++seed) {
            GameState gs_m = init_game_state(seed, 2u, roster, 3u, StageId::FinalGrid, rules, false);
            gs_m.fighters[0].pos = Vec2::zero();
            gs_m.fighters[0].facing = 1;
            gs_m.fighters[1].pos = Vec2{Fixed32::from_int(9), Fixed32::zero()};
            gs_m.projectiles[0].active = 1u;
            gs_m.projectiles[0].owner = 1;
            gs_m.projectiles[0].facing = -1;
            gs_m.projectiles[0].move_id = static_cast<uint16_t>(MoveId::NeutralSpecialProjectile);
            gs_m.projectiles[0].pos = Vec2{Fixed32::from_ratio(450, 100), Fixed32::from_ratio(95, 100)};
            gs_m.projectiles[0].vel = Vec2{Fixed32::from_ratio(-25, 100), Fixed32::zero()};
            gs_m.projectiles[0].lifetime_frames = 60u;
            gs_m.projectiles[0].flags = make_proj_flags(CharacterId::Base, 0u);
            CpuBrain cm{};
            cm.reset(seed);
            for (int f = 0; f < 30; ++f) {
                FrameInputs in{};
                in.players[0] = cm.compute_input(gs_m, 0u, 9u, rules);
                step_frame(gs_m, in, rules);
                if (gs_m.fighters[0].active_move_id == static_cast<uint16_t>(MoveId::DownSpecial)) {
                    ++magnet_triggers;
                    break;
                }
            }
        }
        EXPECT_TRUE(magnet_triggers >= 6);
        saw_magnet = (magnet_triggers >= 6);
        EXPECT_TRUE(saw_magnet);

        // Verify Esper does NOT pull PsiMagnet against a physical seismic wave
        GameState gs_phys = init_game_state(0x7058u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        gs_phys.fighters[0].pos = Vec2::zero();
        gs_phys.fighters[0].facing = 1;
        gs_phys.fighters[1].pos = Vec2{Fixed32::from_int(9), Fixed32::zero()};
        gs_phys.projectiles[0].active = 1u;
        gs_phys.projectiles[0].owner = 1;
        gs_phys.projectiles[0].facing = -1;
        gs_phys.projectiles[0].move_id = static_cast<uint16_t>(MoveId::NeutralSpecialProjectile);
        gs_phys.projectiles[0].pos = Vec2{Fixed32::from_ratio(450, 100), Fixed32::from_ratio(35, 100)};
        gs_phys.projectiles[0].vel = Vec2{Fixed32::from_ratio(-25, 100), Fixed32::zero()};
        gs_phys.projectiles[0].lifetime_frames = 60u;
        gs_phys.projectiles[0].flags = make_proj_flags(CharacterId::Quake, kProjFlagSeismicWave);
        CpuBrain cp{};
        cp.reset(0x7058u);
        bool magnet_on_seismic = false;
        for (int f = 0; f < 10; ++f) {
            FrameInputs in{};
            in.players[0] = cp.compute_input(gs_phys, 0u, 9u, rules);
            step_frame(gs_phys, in, rules);
            if (gs_phys.fighters[0].active_move_id == static_cast<uint16_t>(MoveId::DownSpecial)) {
                magnet_on_seismic = true;
            }
        }
        EXPECT_TRUE(!magnet_on_seismic);
    }

    // 3. Obsidian Citadel without platforms[4..5]: ALL 9 built-in fighters climb cleanly from x=-1.0 to upper battlements
    {
        const StageDef& spire = rules.stage(StageId::Spire);
        EXPECT_EQ(spire.platform_count, static_cast<uint8_t>(4u));
        const std::array<CharacterId, kBuiltInCharacterCount> chars = {
            CharacterId::Base, CharacterId::Striker, CharacterId::Blitz, CharacterId::Zephyr,
            CharacterId::Titan, CharacterId::Quake, CharacterId::Esper, CharacterId::Civic,
            CharacterId::Fluxo,
        };
        for (CharacterId cid : chars) {
            const auto roster = make_roster(cid, CharacterId::Base);
            GameState gs = init_game_state(0x7060u + static_cast<uint32_t>(cid), 2u, roster, 3u, StageId::Spire, rules, false);
            const Fixed32 start_x = Fixed32::from_int(-1);
            gs.fighters[0].pos = Vec2{start_x, sample_solid_top_y(spire.solids[3], start_x)};
            gs.fighters[0].grounded = 1u;
            gs.fighters[0].action_state = ActionState::Idle;
            gs.fighters[1].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
            gs.fighters[1].grounded = 1u;
            gs.fighters[1].action_state = ActionState::Idle;

            CpuBrain cpu0{};
            cpu0.reset(0x7070u + static_cast<uint32_t>(cid));
            bool reached_upper = false;
            for (int f = 0; f < 360; ++f) {
                FrameInputs in{};
                in.players[0] = cpu0.compute_input(gs, 0u, 6u, rules);
                gs.fighters[1].pos = Vec2{Fixed32::zero(), Fixed32::zero()};
                gs.fighters[1].vel = Vec2::zero();
                gs.fighters[1].grounded = 1u;
                gs.fighters[1].action_state = ActionState::Idle;
                step_frame(gs, in, rules);
                if (gs.fighters[0].pos.y >= Fixed32::from_ratio(-25, 100) &&
                    abs(gs.fighters[0].pos.x) <= Fixed32::from_int(15)) {
                    reached_upper = true;
                    break;
                }
            }
            EXPECT_EQ(gs.fighters[0].stocks, static_cast<uint8_t>(3u));
            EXPECT_TRUE(reached_upper);
        }
    }

    // 4. Smart Ultimate activation (Lv 5+, ultimates_enabled==1, meter==1000, aligned target)
    {
        const auto roster = make_roster(CharacterId::Base, CharacterId::Base);
        GameState gs = init_game_state(0x7080u, 2u, roster, 3u, StageId::FinalGrid, rules, false, ItemsMode::Off, true);
        gs.fighters[0].overdrive_meter = 1000u;
        gs.fighters[0].pos = Vec2{Fixed32::from_int(-3), Fixed32::zero()};
        gs.fighters[0].facing = 1;
        gs.fighters[1].pos = Vec2{Fixed32::from_int(2), Fixed32::zero()};
        gs.fighters[1].facing = -1;
        CpuBrain cpu0{};
        cpu0.reset(0x7081u);
        bool triggered_ult = false;
        for (int f = 0; f < 80; ++f) {
            FrameInputs in{};
            in.players[0] = cpu0.compute_input(gs, 0u, 7u, rules);
            gs.fighters[1].pos = Vec2{Fixed32::from_int(2), Fixed32::zero()};
            gs.fighters[1].vel = Vec2::zero();
            step_frame(gs, in, rules);
            if (gs.fighters[0].action_state == ActionState::Ultimate) {
                triggered_ult = true;
                break;
            }
        }
        EXPECT_TRUE(triggered_ult);
    }
}

EDGECASE_TEST(CivicCpuRecoveryAndToolkitBehavior) {
    const SimRules rules = SimRules::defaults();
    const auto roster = make_roster(CharacterId::Civic, CharacterId::Base);

    // 1. Far horizontal offstage recovery on Arena uses DroneRocket hold-ride & recovers safely
    {
        const StageDef& st = rules.stage(StageId::Arena);
        GameState gs = init_game_state(0x8001u, 2u, roster, 3u, StageId::Arena, rules, false);
        gs.fighters[0].pos = Vec2{st.floor_x_max + Fixed32::from_ratio(620, 100),
                                  Fixed32::from_ratio(-150, 100)};
        gs.fighters[0].vel = Vec2{Fixed32::from_ratio(6, 100), Fixed32::from_ratio(-6, 100)};
        gs.fighters[0].grounded = 0u;
        gs.fighters[0].action_state = ActionState::Fall;
        gs.fighters[0].jumps_remaining = 1u;
        gs.fighters[0].facing = -1;
        gs.fighters[1].pos = Vec2{Fixed32::from_int(-6), Fixed32::zero()};
        gs.fighters[1].grounded = 1u;
        gs.fighters[1].action_state = ActionState::Idle;

        CpuBrain cpu0{};
        cpu0.reset(0x8011u);
        bool saw_rocket_ride = false;
        bool recovered = false;
        for (int f = 0; f < 240; ++f) {
            FrameInputs in{};
            in.players[0] = cpu0.compute_input(gs, 0u, 7u, rules);
            gs.fighters[1].pos = Vec2{Fixed32::from_int(-6), Fixed32::zero()};
            gs.fighters[1].vel = Vec2::zero();
            step_frame(gs, in, rules);
            for (const ProjectileState& pr : gs.projectiles) {
                if (pr.active != 0u && pr.owner == 0 &&
                    pr.move_id == kProjMoveIdDroneRocket && proj_rocket_is_ridden(pr)) {
                    saw_rocket_ride = true;
                }
            }
            if (gs.fighters[0].grounded != 0u || gs.fighters[0].action_state == ActionState::LedgeHang) {
                recovered = true;
                break;
            }
        }
        EXPECT_TRUE(saw_rocket_ride);
        EXPECT_EQ(gs.fighters[0].stocks, static_cast<uint8_t>(3u));
        EXPECT_TRUE(recovered);
    }

    // 2. Deep below-ledge recovery on Arena uses BalloonLift steering back to deck/ledge
    {
        const StageDef& st = rules.stage(StageId::Arena);
        GameState gs = init_game_state(0x8002u, 2u, roster, 3u, StageId::Arena, rules, false);
        gs.fighters[0].pos = Vec2{st.floor_x_max + Fixed32::from_ratio(220, 100),
                                  Fixed32::from_ratio(-950, 100)};
        gs.fighters[0].vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(-8, 100)};
        gs.fighters[0].grounded = 0u;
        gs.fighters[0].action_state = ActionState::Fall;
        gs.fighters[0].jumps_remaining = 0u;
        gs.fighters[0].facing = -1;
        gs.fighters[1].pos = Vec2{Fixed32::from_int(-6), Fixed32::zero()};
        gs.fighters[1].grounded = 1u;
        gs.fighters[1].action_state = ActionState::Idle;

        CpuBrain cpu0{};
        cpu0.reset(0x8012u);
        bool saw_balloon_lift = false;
        bool recovered = false;
        for (int f = 0; f < 240; ++f) {
            FrameInputs in{};
            in.players[0] = cpu0.compute_input(gs, 0u, 7u, rules);
            gs.fighters[1].pos = Vec2{Fixed32::from_int(-6), Fixed32::zero()};
            gs.fighters[1].vel = Vec2::zero();
            step_frame(gs, in, rules);
            if (gs.fighters[0].action_state == ActionState::Attack &&
                gs.fighters[0].active_move_id == static_cast<uint16_t>(MoveId::UpSpecial) &&
                gs.fighters[0].special_phase == 1u) {
                saw_balloon_lift = true;
            }
            if (gs.fighters[0].grounded != 0u || gs.fighters[0].action_state == ActionState::LedgeHang) {
                recovered = true;
                break;
            }
        }
        EXPECT_TRUE(saw_balloon_lift);
        EXPECT_EQ(gs.fighters[0].stocks, static_cast<uint8_t>(3u));
        EXPECT_TRUE(recovered);
    }

    // 3. Reactive PocketVault catches an incoming blaster bolt & releases PocketShot toward foe
    {
        bool pocketed_bolt = false;
        for (uint32_t seed = 0x8020u; seed < 0x802Au && !pocketed_bolt; ++seed) {
            GameState gs = init_game_state(seed, 2u, roster, 3u, StageId::FinalGrid, rules, false);
            gs.fighters[0].pos = Vec2::zero();
            gs.fighters[0].facing = 1;
            gs.fighters[1].pos = Vec2{Fixed32::from_int(13), Fixed32::zero()};
            gs.fighters[1].facing = -1;

            CpuBrain cpu0{};
            cpu0.reset(seed ^ 0x1357u);
            // Warm perception ring calmly so Civic starts Idle (not mid-DroneRocket) when the bolt spawns.
            for (int f = 0; f < 12; ++f) {
                (void)cpu0.compute_input(gs, 0u, 7u, rules);
                FrameInputs in{};
                step_frame(gs, in, rules);
                gs.fighters[0].pos = Vec2::zero();
                gs.fighters[0].vel = Vec2::zero();
                gs.fighters[0].action_state = ActionState::Idle;
                gs.fighters[0].facing = 1;
                gs.fighters[1].pos = Vec2{Fixed32::from_int(13), Fixed32::zero()};
                gs.fighters[1].vel = Vec2::zero();
            }

            gs.projectiles[0].active = 1u;
            gs.projectiles[0].owner = 1;
            gs.projectiles[0].facing = -1;
            gs.projectiles[0].move_id = static_cast<uint16_t>(MoveId::NeutralSpecialProjectile);
            gs.projectiles[0].pos = Vec2{Fixed32::from_ratio(660, 100), Fixed32::from_ratio(95, 100)};
            gs.projectiles[0].vel = Vec2{Fixed32::from_ratio(-24, 100), Fixed32::zero()};
            gs.projectiles[0].lifetime_frames = 60u;
            gs.projectiles[0].flags = make_proj_flags(CharacterId::Base, 0u);

            for (int f = 0; f < 36; ++f) {
                FrameInputs in{};
                in.players[0] = cpu0.compute_input(gs, 0u, 7u, rules);
                step_frame(gs, in, rules);
                if (gs.fighters[0].weapon_holstered != 0u) {
                    pocketed_bolt = true;
                    break;
                }
            }
        }
        EXPECT_TRUE(pocketed_bolt);

        // Pre-loaded PocketVault releases boosted PocketShot toward mid-to-far opponent
        GameState gs_rel = init_game_state(0x802Fu, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        gs_rel.fighters[0].pos = Vec2{Fixed32::from_int(-4), Fixed32::zero()};
        gs_rel.fighters[0].facing = 1;
        gs_rel.fighters[0].weapon_holstered = 0x80u;  // Pocketed blaster bolt
        gs_rel.fighters[1].pos = Vec2{Fixed32::from_int(3), Fixed32::zero()};
        gs_rel.fighters[1].facing = -1;
        CpuBrain cpu_rel{};
        cpu_rel.reset(0x8030u);
        bool fired_pocket_shot = false;
        for (int f = 0; f < 80 && !fired_pocket_shot; ++f) {
            FrameInputs in{};
            in.players[0] = cpu_rel.compute_input(gs_rel, 0u, 7u, rules);
            gs_rel.fighters[1].pos = Vec2{Fixed32::from_int(3), Fixed32::zero()};
            gs_rel.fighters[1].vel = Vec2::zero();
            step_frame(gs_rel, in, rules);
            for (const ProjectileState& pr : gs_rel.projectiles) {
                if (pr.active != 0u && pr.owner == 0 && pr.move_id == kProjMoveIdPocketShot) {
                    fired_pocket_shot = true;
                    break;
                }
            }
        }
        EXPECT_TRUE(fired_pocket_shot);
    }

    // 4. Far-range DroneRocket zoning (without riding it off into opponent)
    {
        GameState gs = init_game_state(0x8040u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        gs.fighters[0].pos = Vec2{Fixed32::from_int(-5), Fixed32::zero()};
        gs.fighters[0].facing = 1;
        gs.fighters[1].pos = Vec2{Fixed32::from_ratio(350, 100), Fixed32::zero()};  // dx = 8.5u
        gs.fighters[1].facing = -1;
        CpuBrain cpu0{};
        cpu0.reset(0x8041u);
        bool launched_zoning_rocket = false;
        for (int f = 0; f < 100 && !launched_zoning_rocket; ++f) {
            FrameInputs in{};
            in.players[0] = cpu0.compute_input(gs, 0u, 7u, rules);
            gs.fighters[0].pos = Vec2{Fixed32::from_int(-5), Fixed32::zero()};
            gs.fighters[1].pos = Vec2{Fixed32::from_ratio(350, 100), Fixed32::zero()};
            step_frame(gs, in, rules);
            for (const ProjectileState& pr : gs.projectiles) {
                if (pr.active != 0u && pr.owner == 0 &&
                    pr.move_id == kProjMoveIdDroneRocket && !proj_rocket_is_ridden(pr)) {
                    launched_zoning_rocket = true;
                    break;
                }
            }
        }
        EXPECT_TRUE(launched_zoning_rocket);
    }

    // 5. HoloTree 3-stage loop: plant seed, water seed to sprout, chop grown tree to TIMBER!
    {
        // Stage 0: plant seed when safe & no active tree/seed
        GameState gs_p = init_game_state(0x8050u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        gs_p.fighters[0].pos = Vec2{Fixed32::from_int(-2), Fixed32::zero()};
        gs_p.fighters[0].facing = 1;
        gs_p.fighters[1].pos = Vec2{Fixed32::from_ratio(350, 100), Fixed32::zero()};  // dx = 5.5u
        CpuBrain cp{};
        cp.reset(0x8051u);
        bool planted_seed = false;
        for (int f = 0; f < 120 && !planted_seed; ++f) {
            FrameInputs in{};
            in.players[0] = cp.compute_input(gs_p, 0u, 7u, rules);
            gs_p.fighters[1].pos = Vec2{Fixed32::from_ratio(350, 100), Fixed32::zero()};
            gs_p.fighters[1].vel = Vec2::zero();
            step_frame(gs_p, in, rules);
            for (const ProjectileState& pr : gs_p.projectiles) {
                if (pr.active != 0u && pr.owner == 0 && pr.move_id == kProjMoveIdHoloTreeSeed) {
                    planted_seed = true;
                    break;
                }
            }
        }
        EXPECT_TRUE(planted_seed);

        // Stage 1: water existing seed to sprout HoloTree
        GameState gs_w = init_game_state(0x8052u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        gs_w.fighters[0].pos = Vec2{Fixed32::from_int(-2), Fixed32::zero()};
        gs_w.fighters[0].facing = 1;
        gs_w.fighters[1].pos = Vec2{Fixed32::from_int(3), Fixed32::zero()};
        gs_w.projectiles[0].active = 1u;
        gs_w.projectiles[0].owner = 0;
        gs_w.projectiles[0].move_id = kProjMoveIdHoloTreeSeed;
        gs_w.projectiles[0].pos = Vec2{Fixed32::from_ratio(-85, 100), Fixed32::zero()};
        gs_w.projectiles[0].lifetime_frames = 600u;
        gs_w.projectiles[0].flags = make_proj_flags(CharacterId::Civic, 0u);
        CpuBrain cw{};
        cw.reset(0x8053u);
        bool sprouted_tree = false;
        for (int f = 0; f < 100 && !sprouted_tree; ++f) {
            FrameInputs in{};
            in.players[0] = cw.compute_input(gs_w, 0u, 7u, rules);
            gs_w.fighters[1].pos = Vec2{Fixed32::from_int(3), Fixed32::zero()};
            gs_w.fighters[1].vel = Vec2::zero();
            step_frame(gs_w, in, rules);
            for (const ProjectileState& pr : gs_w.projectiles) {
                if (pr.active != 0u && pr.owner == 0 && pr.move_id == kProjMoveIdHoloTree) {
                    sprouted_tree = true;
                    break;
                }
            }
        }
        EXPECT_TRUE(sprouted_tree);

        // Stage 2: chop grown HoloTree twice when foe is on far side within ~3.8u -> HoloTreeFall!
        GameState gs_c = init_game_state(0x8054u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        gs_c.fighters[0].pos = Vec2{Fixed32::from_ratio(-100, 100), Fixed32::zero()};
        gs_c.fighters[0].facing = 1;
        gs_c.fighters[1].pos = Vec2{Fixed32::from_ratio(220, 100), Fixed32::zero()};  // 2.2u past tree
        gs_c.projectiles[0].active = 1u;
        gs_c.projectiles[0].owner = 0;
        gs_c.projectiles[0].move_id = kProjMoveIdHoloTree;
        gs_c.projectiles[0].pos = Vec2::zero();
        gs_c.projectiles[0].lifetime_frames = 600u;
        gs_c.projectiles[0].flags = make_proj_flags(CharacterId::Civic, 0u);
        CpuBrain cc{};
        cc.reset(0x8055u);
        bool felled_tree = false;
        for (int f = 0; f < 160 && !felled_tree; ++f) {
            FrameInputs in{};
            in.players[0] = cc.compute_input(gs_c, 0u, 7u, rules);
            gs_c.fighters[1].pos = Vec2{Fixed32::from_ratio(220, 100), Fixed32::zero()};
            gs_c.fighters[1].vel = Vec2::zero();
            step_frame(gs_c, in, rules);
            for (const ProjectileState& pr : gs_c.projectiles) {
                if (pr.active != 0u && pr.owner == 0 &&
                    pr.move_id == kProjMoveIdHoloTreeFall && pr.facing == 1) {
                    felled_tree = true;
                    break;
                }
            }
        }
        EXPECT_TRUE(felled_tree);
    }

    // 6. Ledge edgeguard drops Gravity Bowling Core (ForwardStrong) straight off the ledge
    {
        const StageDef& st = rules.stage(StageId::Arena);
        GameState gs = init_game_state(0x8060u, 2u, roster, 3u, StageId::Arena, rules, false);
        gs.fighters[0].pos = Vec2{st.floor_x_max - Fixed32::from_ratio(120, 100), Fixed32::zero()};
        gs.fighters[0].facing = 1;
        gs.fighters[0].grounded = 1u;
        gs.fighters[0].action_state = ActionState::Idle;
        gs.fighters[1].pos = Vec2{st.floor_x_max + Fixed32::from_ratio(130, 100),
                                  Fixed32::from_ratio(-280, 100)};
        gs.fighters[1].grounded = 0u;
        gs.fighters[1].action_state = ActionState::Fall;
        CpuBrain cpu0{};
        cpu0.reset(0x8061u);
        bool dropped_bowling_core = false;
        for (int f = 0; f < 100 && !dropped_bowling_core; ++f) {
            FrameInputs in{};
            in.players[0] = cpu0.compute_input(gs, 0u, 7u, rules);
            gs.fighters[1].pos = Vec2{st.floor_x_max + Fixed32::from_ratio(130, 100),
                                      Fixed32::from_ratio(-280, 100)};
            gs.fighters[1].vel = Vec2::zero();
            gs.fighters[1].grounded = 0u;
            gs.fighters[1].action_state = ActionState::Fall;
            step_frame(gs, in, rules);
            for (const ProjectileState& pr : gs.projectiles) {
                if (pr.active != 0u && pr.owner == 0 && pr.move_id == kProjMoveIdBowlingCore) {
                    dropped_bowling_core = true;
                    break;
                }
            }
        }
        EXPECT_TRUE(dropped_bowling_core);
    }

    // 7. Overdrive Tower Blitz triggers at overdrive_meter == 1000u within lunge range
    {
        GameState gs = init_game_state(0x8070u, 2u, roster, 3u, StageId::FinalGrid, rules,
                                       false, ItemsMode::Off, true);
        gs.fighters[0].overdrive_meter = 1000u;
        gs.fighters[0].pos = Vec2{Fixed32::from_int(-2), Fixed32::zero()};
        gs.fighters[0].facing = 1;
        gs.fighters[1].pos = Vec2{Fixed32::from_ratio(250, 100), Fixed32::zero()};  // dx = 4.5u
        gs.fighters[1].facing = -1;
        CpuBrain cpu0{};
        cpu0.reset(0x8071u);
        bool triggered_ult = false;
        for (int f = 0; f < 80; ++f) {
            FrameInputs in{};
            in.players[0] = cpu0.compute_input(gs, 0u, 7u, rules);
            gs.fighters[1].pos = Vec2{Fixed32::from_ratio(250, 100), Fixed32::zero()};
            gs.fighters[1].vel = Vec2::zero();
            step_frame(gs, in, rules);
            if (gs.fighters[0].action_state == ActionState::Ultimate) {
                triggered_ult = true;
                break;
            }
        }
        EXPECT_TRUE(triggered_ult);
    }

    // 8. Mid-range Holo-Slingshot spacing (ForwardAir / BackAir projectile)
    {
        GameState gs = init_game_state(0x8078u, 2u, roster, 3u, StageId::FinalGrid, rules, false);
        gs.fighters[0].pos = Vec2{Fixed32::from_int(-3), Fixed32::from_ratio(180, 100)};
        gs.fighters[0].grounded = 0u;
        gs.fighters[0].action_state = ActionState::Jump;
        gs.fighters[0].facing = 1;
        gs.fighters[1].pos = Vec2{Fixed32::from_ratio(150, 100), Fixed32::zero()};  // dx = 4.5u
        gs.fighters[1].facing = -1;
        CpuBrain cpu0{};
        cpu0.reset(0x8079u);
        bool fired_slingshot = false;
        for (int f = 0; f < 60 && !fired_slingshot; ++f) {
            FrameInputs in{};
            in.players[0] = cpu0.compute_input(gs, 0u, 7u, rules);
            gs.fighters[1].pos = Vec2{Fixed32::from_ratio(150, 100), Fixed32::zero()};
            gs.fighters[1].vel = Vec2::zero();
            step_frame(gs, in, rules);
            for (const ProjectileState& pr : gs.projectiles) {
                if (pr.active != 0u && pr.owner == 0 && pr.move_id == kProjMoveIdSlingshot) {
                    fired_slingshot = true;
                    break;
                }
            }
        }
        EXPECT_TRUE(fired_slingshot);
    }

    // 9. Bit-exact determinism: two independent 300-frame Lv 7 Civic-vs-Civic matches match identically
    {
        const auto civic_mirror = make_roster(CharacterId::Civic, CharacterId::Civic);
        auto run_match = [&]() -> GameState {
            GameState gs = init_game_state(0x8080u, 2u, civic_mirror, 3u, StageId::Arena,
                                           rules, false, ItemsMode::Off, true);
            CpuBrain b0{};
            CpuBrain b1{};
            b0.reset(0x8080u ^ 0x9E3779B9u);
            b1.reset(0x8080u ^ (0x9E3779B9u * 2u));
            for (int f = 0; f < 300; ++f) {
                FrameInputs in{};
                in.players[0] = b0.compute_input(gs, 0u, 7u, rules);
                in.players[1] = b1.compute_input(gs, 1u, 7u, rules);
                step_frame(gs, in, rules);
            }
            return gs;
        };
        const GameState a = run_match();
        const GameState b = run_match();
        EXPECT_EQ(checksum_state(a), checksum_state(b));
        EXPECT_TRUE(a == b);
    }
}

EDGECASE_TEST(FluxoCpuStanceSwitchingRecoveryAndDeterminism) {
    const SimRules rules = SimRules::defaults();
    const auto roster = make_roster(CharacterId::Fluxo, CharacterId::Base);

    // 1. Smart tactical stance switching via PhaseShift (Down-B)
    {
        auto run_shift_case = [&](uint8_t start_form, int self_dmg, int opp_dmg,
                                  int frames, uint8_t expected_form) {
            GameState gs = init_game_state(0x9100u + start_form * 17u + static_cast<uint32_t>(opp_dmg),
                                           2u, roster, 3u, StageId::FinalGrid, rules, false);
            gs.fighters[0].pos = Vec2{Fixed32::from_int(-4), Fixed32::zero()};
            gs.fighters[0].facing = 1;
            gs.fighters[0].weapon_holstered = make_fluxo_state(start_form, 0u);
            gs.fighters[0].damage = Fixed32::from_int(self_dmg);
            gs.fighters[1].pos = Vec2{Fixed32::from_int(2), Fixed32::zero()};  // adx = 6.0u > 3.2u
            gs.fighters[1].facing = -1;
            gs.fighters[1].damage = Fixed32::from_int(opp_dmg);

            CpuBrain cpu0{};
            cpu0.reset(0x9150u + start_form * 29u + static_cast<uint32_t>(self_dmg));
            bool saw_expected = false;
            for (int f = 0; f < frames; ++f) {
                FrameInputs in{};
                in.players[0] = cpu0.compute_input(gs, 0u, 7u, rules);
                gs.fighters[1].pos = Vec2{Fixed32::from_int(2), Fixed32::zero()};
                gs.fighters[1].vel = Vec2::zero();
                gs.fighters[1].damage = Fixed32::from_int(opp_dmg);
                step_frame(gs, in, rules);
                if (fluxo_form(gs.fighters[0]) == expected_form) {
                    saw_expected = true;
                    break;
                }
            }
            EXPECT_TRUE(saw_expected);
        };

        // Hydro -> Bio at opponent 65%
        run_shift_case(kFluxoFormHydro, 0, 65, 90, kFluxoFormBio);
        // Bio -> Pyro at opponent 115%
        run_shift_case(kFluxoFormBio, 0, 115, 90, kFluxoFormPyro);
        // Hydro -> Pyro (via Bio) when Fluxo self damage is 120% (survival)
        run_shift_case(kFluxoFormHydro, 120, 0, 220, kFluxoFormPyro);
        // Bio -> Hydro (via Pyro) when opponent is fresh (10%) and Fluxo is fresh (0%)
        run_shift_case(kFluxoFormBio, 0, 10, 220, kFluxoFormHydro);
    }

    // 2. Offstage recovery in ALL 3 stances
    {
        const StageDef& st = rules.stage(StageId::Arena);

        // 2a. Hydro far horizontal recovery uses HydroSlide then HydroSpiral
        {
            GameState gs = init_game_state(0x9201u, 2u, roster, 3u, StageId::Arena, rules, false);
            gs.fighters[0].weapon_holstered = make_fluxo_state(kFluxoFormHydro, 0u);
            gs.fighters[0].pos = Vec2{st.floor_x_max + Fixed32::from_ratio(450, 100),
                                      Fixed32::from_ratio(-120, 100)};
            gs.fighters[0].vel = Vec2{Fixed32::from_ratio(5, 100), Fixed32::from_ratio(-8, 100)};
            gs.fighters[0].grounded = 0u;
            gs.fighters[0].action_state = ActionState::Fall;
            gs.fighters[0].jumps_remaining = 1u;
            gs.fighters[0].facing = -1;
            gs.fighters[1].pos = Vec2{Fixed32::from_int(-6), Fixed32::zero()};

            CpuBrain cpu0{};
            cpu0.reset(0x9211u);
            bool saw_hydro_slide = false;
            bool saw_hydro_spiral = false;
            bool recovered = false;
            for (int f = 0; f < 240; ++f) {
                FrameInputs in{};
                in.players[0] = cpu0.compute_input(gs, 0u, 7u, rules);
                gs.fighters[1].pos = Vec2{Fixed32::from_int(-6), Fixed32::zero()};
                gs.fighters[1].vel = Vec2::zero();
                step_frame(gs, in, rules);
                if (gs.fighters[0].action_state == ActionState::Attack) {
                    if (gs.fighters[0].active_move_id == static_cast<uint16_t>(MoveId::SideSpecial)) {
                        saw_hydro_slide = true;
                    }
                    if (gs.fighters[0].active_move_id == static_cast<uint16_t>(MoveId::UpSpecial)) {
                        saw_hydro_spiral = true;
                    }
                }
                if (gs.fighters[0].grounded != 0u ||
                    gs.fighters[0].action_state == ActionState::LedgeHang) {
                    recovered = true;
                    break;
                }
            }
            EXPECT_TRUE(saw_hydro_slide);
            EXPECT_TRUE(saw_hydro_spiral);
            EXPECT_EQ(gs.fighters[0].stocks, static_cast<uint8_t>(3u));
            EXPECT_TRUE(recovered);
        }

        // 2b. Bio offstage recovery fires VineTether and snaps cleanly to LedgeHang
        {
            GameState gs = init_game_state(0x9202u, 2u, roster, 3u, StageId::Arena, rules, false);
            gs.fighters[0].weapon_holstered = make_fluxo_state(kFluxoFormBio, 0u);
            gs.fighters[0].pos = Vec2{st.floor_x_max + Fixed32::from_ratio(280, 100),
                                      Fixed32::from_ratio(-180, 100)};
            gs.fighters[0].vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(-6, 100)};
            gs.fighters[0].grounded = 0u;
            gs.fighters[0].action_state = ActionState::Fall;
            gs.fighters[0].jumps_remaining = 1u;
            gs.fighters[0].facing = 1;  // Intentionally facing away; AI must turn toward ledge
            gs.fighters[1].pos = Vec2{Fixed32::from_int(-6), Fixed32::zero()};

            CpuBrain cpu0{};
            cpu0.reset(0x9212u);
            bool saw_vine_tether = false;
            bool snapped_ledge = false;
            for (int f = 0; f < 120; ++f) {
                FrameInputs in{};
                in.players[0] = cpu0.compute_input(gs, 0u, 7u, rules);
                gs.fighters[1].pos = Vec2{Fixed32::from_int(-6), Fixed32::zero()};
                gs.fighters[1].vel = Vec2::zero();
                step_frame(gs, in, rules);
                if (gs.fighters[0].action_state == ActionState::Attack &&
                    gs.fighters[0].active_move_id == static_cast<uint16_t>(MoveId::UpSpecial)) {
                    saw_vine_tether = true;
                }
                if (gs.fighters[0].action_state == ActionState::LedgeHang) {
                    snapped_ledge = true;
                    break;
                }
            }
            EXPECT_TRUE(saw_vine_tether);
            EXPECT_TRUE(snapped_ledge);
            EXPECT_EQ(gs.fighters[0].stocks, static_cast<uint8_t>(3u));
        }

        // 2c. Pyro uses both mid-air wing flaps (3rd jump) before committing PyroAscent
        {
            GameState gs = init_game_state(0x9203u, 2u, roster, 3u, StageId::Arena, rules, false);
            gs.fighters[0].weapon_holstered = make_fluxo_state(kFluxoFormPyro, 0u);
            // Deep enough below ledge (y = -11.5u, well above blast_y_min = -23u) that both mid-air
            // wing flaps must be spent before PyroAscent finishes the recovery.
            gs.fighters[0].pos = Vec2{st.floor_x_max + Fixed32::from_ratio(280, 100),
                                      Fixed32::from_ratio(-1150, 100)};
            gs.fighters[0].vel = Vec2{Fixed32::zero(), Fixed32::from_ratio(-8, 100)};
            gs.fighters[0].grounded = 0u;
            gs.fighters[0].action_state = ActionState::Fall;
            gs.fighters[0].jumps_remaining = 2u;  // 2 mid-air wing flaps left
            gs.fighters[0].facing = -1;
            gs.fighters[1].pos = Vec2{Fixed32::from_int(-6), Fixed32::zero()};

            CpuBrain cpu0{};
            cpu0.reset(0x9213u);
            bool used_all_flaps_before_up_sp = false;
            bool saw_pyro_ascent = false;
            bool recovered = false;
            for (int f = 0; f < 240; ++f) {
                FrameInputs in{};
                in.players[0] = cpu0.compute_input(gs, 0u, 7u, rules);
                gs.fighters[1].pos = Vec2{Fixed32::from_int(-6), Fixed32::zero()};
                gs.fighters[1].vel = Vec2::zero();
                step_frame(gs, in, rules);
                if (gs.fighters[0].jumps_remaining == 0u && !saw_pyro_ascent) {
                    used_all_flaps_before_up_sp = true;
                }
                if (gs.fighters[0].action_state == ActionState::Attack &&
                    gs.fighters[0].active_move_id == static_cast<uint16_t>(MoveId::UpSpecial)) {
                    saw_pyro_ascent = true;
                }
                if (gs.fighters[0].grounded != 0u ||
                    gs.fighters[0].action_state == ActionState::LedgeHang) {
                    recovered = true;
                    break;
                }
            }
            EXPECT_TRUE(used_all_flaps_before_up_sp);
            EXPECT_TRUE(saw_pyro_ascent);
            EXPECT_EQ(gs.fighters[0].stocks, static_cast<uint8_t>(3u));
            EXPECT_TRUE(recovered);
        }

        // 2d. Pyro far horizontal recovery can use FlareBlitz inward above bottom blast zone
        {
            GameState gs = init_game_state(0x9204u, 2u, roster, 3u, StageId::Arena, rules, false);
            gs.fighters[0].weapon_holstered = make_fluxo_state(kFluxoFormPyro, 0u);
            gs.fighters[0].pos = Vec2{st.floor_x_max + Fixed32::from_ratio(580, 100),
                                      Fixed32::from_ratio(-100, 100)};
            gs.fighters[0].vel = Vec2{Fixed32::from_ratio(4, 100), Fixed32::from_ratio(-6, 100)};
            gs.fighters[0].grounded = 0u;
            gs.fighters[0].action_state = ActionState::Fall;
            gs.fighters[0].jumps_remaining = 2u;
            gs.fighters[0].facing = -1;
            gs.fighters[1].pos = Vec2{Fixed32::from_int(-6), Fixed32::zero()};

            CpuBrain cpu0{};
            cpu0.reset(0x9214u);
            bool saw_flare_blitz = false;
            bool recovered = false;
            for (int f = 0; f < 240; ++f) {
                FrameInputs in{};
                in.players[0] = cpu0.compute_input(gs, 0u, 7u, rules);
                gs.fighters[1].pos = Vec2{Fixed32::from_int(-6), Fixed32::zero()};
                gs.fighters[1].vel = Vec2::zero();
                step_frame(gs, in, rules);
                if (gs.fighters[0].action_state == ActionState::Attack &&
                    gs.fighters[0].active_move_id == static_cast<uint16_t>(MoveId::SideSpecial)) {
                    saw_flare_blitz = true;
                }
                if (gs.fighters[0].grounded != 0u ||
                    gs.fighters[0].action_state == ActionState::LedgeHang) {
                    recovered = true;
                    break;
                }
            }
            EXPECT_TRUE(saw_flare_blitz);
            EXPECT_EQ(gs.fighters[0].stocks, static_cast<uint8_t>(3u));
            EXPECT_TRUE(recovered);
        }
    }

    // 3. Per-stance toolkit moves (HydroStream/HydroSlide, BioDisc/SolarBurst, PyroFlame/FlareBlitz)
    {
        auto check_proj = [&](uint8_t form, int opp_dmg, Fixed32 p0_x, Fixed32 p1_x, Fixed32 p1_y,
                              uint16_t proj_id, uint32_t seed) -> bool {
            GameState gs = init_game_state(seed, 2u, roster, 3u, StageId::FinalGrid, rules, false);
            gs.fighters[0].weapon_holstered = make_fluxo_state(form, 45u);
            gs.fighters[0].pos = Vec2{p0_x, Fixed32::zero()};
            gs.fighters[0].facing = 1;
            gs.fighters[1].pos = Vec2{p1_x, p1_y};
            gs.fighters[1].facing = -1;
            gs.fighters[1].damage = Fixed32::from_int(opp_dmg);
            gs.fighters[1].grounded = (p1_y == Fixed32::zero()) ? 1u : 0u;
            gs.fighters[1].action_state = (p1_y == Fixed32::zero()) ? ActionState::Idle : ActionState::Fall;

            CpuBrain cpu0{};
            cpu0.reset(seed ^ 0x1234u);
            for (int f = 0; f < 140; ++f) {
                FrameInputs in{};
                in.players[0] = cpu0.compute_input(gs, 0u, 7u, rules);
                gs.fighters[1].pos = Vec2{p1_x, p1_y};
                gs.fighters[1].vel = Vec2::zero();
                gs.fighters[1].damage = Fixed32::from_int(opp_dmg);
                step_frame(gs, in, rules);
                for (const ProjectileState& pr : gs.projectiles) {
                    if (pr.active != 0u && pr.owner == 0 && pr.move_id == proj_id) {
                        return true;
                    }
                }
            }
            return false;
        };

        auto check_side_sp = [&](uint8_t form, int opp_dmg, Fixed32 p0_x, Fixed32 p1_x,
                                 uint32_t seed) -> bool {
            GameState gs = init_game_state(seed, 2u, roster, 3u, StageId::FinalGrid, rules, false);
            gs.fighters[0].weapon_holstered = make_fluxo_state(form, 45u);
            gs.fighters[0].pos = Vec2{p0_x, Fixed32::zero()};
            gs.fighters[0].facing = 1;
            gs.fighters[1].pos = Vec2{p1_x, Fixed32::zero()};
            gs.fighters[1].facing = -1;
            gs.fighters[1].damage = Fixed32::from_int(opp_dmg);

            CpuBrain cpu0{};
            cpu0.reset(seed ^ 0x5678u);
            for (int f = 0; f < 120; ++f) {
                FrameInputs in{};
                in.players[0] = cpu0.compute_input(gs, 0u, 7u, rules);
                gs.fighters[1].pos = Vec2{p1_x, Fixed32::zero()};
                gs.fighters[1].vel = Vec2::zero();
                gs.fighters[1].damage = Fixed32::from_int(opp_dmg);
                step_frame(gs, in, rules);
                if (gs.fighters[0].action_state == ActionState::Attack &&
                    gs.fighters[0].active_move_id == static_cast<uint16_t>(MoveId::SideSpecial)) {
                    return true;
                }
            }
            return false;
        };

        EXPECT_TRUE(check_proj(kFluxoFormHydro, 10, Fixed32::from_int(-4), Fixed32::from_int(3),
                               Fixed32::zero(), kProjMoveIdHydroStream, 0x9301u));
        EXPECT_TRUE(check_side_sp(kFluxoFormHydro, 10, Fixed32::from_int(-2),
                                  Fixed32::from_ratio(180, 100), 0x9302u));
        EXPECT_TRUE(check_proj(kFluxoFormBio, 65, Fixed32::from_int(-4), Fixed32::from_int(3),
                               Fixed32::zero(), kProjMoveIdBioDisc, 0x9303u));
        bool saw_solar_burst = false;
        for (uint32_t s = 0u; s < 4u && !saw_solar_burst; ++s) {
            saw_solar_burst = check_proj(kFluxoFormBio, 65, Fixed32::from_int(-2),
                                         Fixed32::from_int(1), Fixed32::from_ratio(280, 100),
                                         kProjMoveIdSolarBurst, 0x9304u + s);
        }
        EXPECT_TRUE(saw_solar_burst);
        EXPECT_TRUE(check_proj(kFluxoFormPyro, 105, Fixed32::from_int(-2), Fixed32::from_int(1),
                               Fixed32::zero(), kProjMoveIdPyroFlame, 0x9305u));
        EXPECT_TRUE(check_side_sp(kFluxoFormPyro, 105, Fixed32::from_int(-3), Fixed32::from_int(2),
                                  0x9306u));
    }

    // 4. Overdrive Tri-Core Convergence activates at overdrive_meter == 1000u (up to 12.0u ahead)
    {
        GameState gs = init_game_state(0x9401u, 2u, roster, 3u, StageId::FinalGrid, rules,
                                       false, ItemsMode::Off, true);
        gs.fighters[0].overdrive_meter = 1000u;
        gs.fighters[0].pos = Vec2{Fixed32::from_int(-5), Fixed32::zero()};
        gs.fighters[0].facing = 1;
        gs.fighters[1].pos = Vec2{Fixed32::from_int(5), Fixed32::zero()};  // adx = 10.0u <= 12.0u
        gs.fighters[1].facing = -1;
        CpuBrain cpu0{};
        cpu0.reset(0x9402u);
        bool triggered_ult = false;
        for (int f = 0; f < 80; ++f) {
            FrameInputs in{};
            in.players[0] = cpu0.compute_input(gs, 0u, 7u, rules);
            gs.fighters[1].pos = Vec2{Fixed32::from_int(5), Fixed32::zero()};
            gs.fighters[1].vel = Vec2::zero();
            step_frame(gs, in, rules);
            if (gs.fighters[0].action_state == ActionState::Ultimate) {
                triggered_ult = true;
                break;
            }
        }
        EXPECT_TRUE(triggered_ult);
    }

    // 5. Bit-exact determinism: two independent 300-frame Lv 7 Fluxo-vs-Fluxo matches match identically
    {
        const auto fluxo_mirror = make_roster(CharacterId::Fluxo, CharacterId::Fluxo);
        auto run_match = [&]() -> GameState {
            GameState gs = init_game_state(0x9501u, 2u, fluxo_mirror, 3u, StageId::Arena,
                                           rules, false, ItemsMode::Off, true);
            CpuBrain b0{};
            CpuBrain b1{};
            b0.reset(0x9501u ^ 0x9E3779B9u);
            b1.reset(0x9501u ^ (0x9E3779B9u * 2u));
            for (int f = 0; f < 300; ++f) {
                FrameInputs in{};
                in.players[0] = b0.compute_input(gs, 0u, 7u, rules);
                in.players[1] = b1.compute_input(gs, 1u, 7u, rules);
                step_frame(gs, in, rules);
            }
            return gs;
        };
        const GameState a = run_match();
        const GameState b = run_match();
        EXPECT_EQ(checksum_state(a), checksum_state(b));
        EXPECT_TRUE(a == b);
    }
}

int main() {
    return edgecase::test::run_all();
}

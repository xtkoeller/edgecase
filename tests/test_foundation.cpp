#include "sim/character.hpp"
#include "sim/combat.hpp"
#include "sim/fixed.hpp"
#include "sim/input.hpp"
#include "sim/rng.hpp"
#include "sim/rules.hpp"
#include "sim/sim.hpp"
#include "sim/skeleton.hpp"
#include "sim/state.hpp"
#include "tests/test_harness.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <new>
#include <type_traits>

using namespace edgecase::sim;

EDGECASE_TEST(test_fixed32_construction_and_traits) {
    static_assert(sizeof(Fixed32) == 4);
    static_assert(std::is_trivially_copyable_v<Fixed32>);
    static_assert(std::is_standard_layout_v<Fixed32>);
    static_assert(std::has_unique_object_representations_v<Fixed32>);

    EXPECT_EQ(Fixed32::from_int(0), Fixed32::zero());
    EXPECT_EQ(Fixed32::from_int(1), Fixed32::one());
    EXPECT_EQ(Fixed32::from_raw(65536), Fixed32::one());
    EXPECT_EQ(Fixed32::from_int(40000), Fixed32::max_val());
    EXPECT_EQ(Fixed32::from_int(-40000), Fixed32::min_val());
    EXPECT_EQ(Fixed32::from_ratio(533, 1000).raw, 34930);
    EXPECT_EQ(Fixed32::from_ratio(-533, 1000).raw, -34930);
    EXPECT_EQ(Fixed32::from_ratio(1, 0), Fixed32::max_val());
    EXPECT_EQ(Fixed32::from_ratio(-1, 0), Fixed32::min_val());
    EXPECT_EQ(Fixed32::from_ratio(0, 0), Fixed32::zero());
    constexpr Fixed32 min_div_neg1 =
        Fixed32::from_ratio(std::numeric_limits<int64_t>::min(), -1);
    EXPECT_EQ(min_div_neg1, Fixed32::max_val());
}

EDGECASE_TEST(test_fixed32_saturating_arithmetic) {
    EXPECT_EQ(Fixed32::from_int(3) + Fixed32::from_int(4), Fixed32::from_int(7));
    EXPECT_EQ(Fixed32::from_int(20000) + Fixed32::from_int(20000), Fixed32::max_val());
    EXPECT_EQ(Fixed32::from_int(-20000) - Fixed32::from_int(20000), Fixed32::min_val());

    // Review Focus #1: -INT32_MIN must saturate cleanly with zero UB
    EXPECT_EQ(-Fixed32::min_val(), Fixed32::max_val());
    EXPECT_EQ(abs(Fixed32::min_val()), Fixed32::max_val());
    EXPECT_EQ(abs(Fixed32::from_int(-7)), Fixed32::from_int(7));

    EXPECT_EQ(Fixed32::from_ratio(3, 2) * Fixed32::from_int(4), Fixed32::from_int(6));
    EXPECT_EQ(Fixed32::from_int(300) * Fixed32::from_int(300), Fixed32::max_val());
    EXPECT_EQ(Fixed32::from_int(-300) * Fixed32::from_int(300), Fixed32::min_val());

    EXPECT_EQ(Fixed32::from_int(7) / Fixed32::from_int(2), Fixed32::from_ratio(7, 2));
    EXPECT_EQ(Fixed32::from_int(5) / Fixed32::zero(), Fixed32::max_val());
    EXPECT_EQ(Fixed32::from_int(-5) / Fixed32::zero(), Fixed32::min_val());
    EXPECT_EQ(Fixed32::zero() / Fixed32::zero(), Fixed32::zero());

    EXPECT_EQ(min(Fixed32::from_int(2), Fixed32::from_int(5)), Fixed32::from_int(2));
    EXPECT_EQ(max(Fixed32::from_int(2), Fixed32::from_int(5)), Fixed32::from_int(5));
    EXPECT_EQ(clamp(Fixed32::from_int(10), Fixed32::from_int(0), Fixed32::from_int(5)),
              Fixed32::from_int(5));
    EXPECT_EQ(lerp(Fixed32::from_int(10), Fixed32::from_int(20), Fixed32::from_ratio(1, 4)),
              Fixed32::from_ratio(25, 2));
}

EDGECASE_TEST(test_fixed32_rounding_and_sqrt) {
    EXPECT_EQ(floor_int(Fixed32::from_ratio(7, 2)), 3);
    EXPECT_EQ(floor_int(Fixed32::from_ratio(-1, 2)), -1);
    EXPECT_EQ(floor_int(Fixed32::from_int(-2)), -2);

    EXPECT_EQ(ceil_int(Fixed32::from_ratio(1, 2)), 1);
    EXPECT_EQ(ceil_int(Fixed32::from_ratio(-3, 2)), -1);
    EXPECT_EQ(ceil_int(Fixed32::from_int(3)), 3);

    EXPECT_EQ(round_int(Fixed32::from_ratio(3, 2)), 2);
    EXPECT_EQ(round_int(Fixed32::from_ratio(-3, 2)), -2);
    EXPECT_EQ(round_int(Fixed32::from_ratio(5, 4)), 1);

    EXPECT_EQ(sqrt_fixed(Fixed32::zero()), Fixed32::zero());
    EXPECT_EQ(sqrt_fixed(Fixed32::from_int(-4)), Fixed32::zero());
    EXPECT_EQ(sqrt_fixed(Fixed32::one()), Fixed32::one());
    EXPECT_EQ(sqrt_fixed(Fixed32::from_int(4)), Fixed32::from_int(2));
    EXPECT_NEAR_RAW(sqrt_fixed(Fixed32::from_int(2)).raw, 92681, 1);
    EXPECT_EQ(sqrt_fixed(Fixed32::from_int(100)), Fixed32::from_int(10));
}

EDGECASE_TEST(test_fixed32_knockback_no_overflow) {
    // KB = (((((p/10 + p*d/20) * w * 1.4) + 18) * s + b) * r)
    const Fixed32 p = Fixed32::from_int(999);
    const Fixed32 d = Fixed32::from_int(25);
    const Fixed32 w = Fixed32::one();
    const Fixed32 s = Fixed32::one();
    const Fixed32 b = Fixed32::from_int(30);
    const Fixed32 r = Fixed32::one();

    const Fixed32 kb = compute_knockback(p, d, w, s, b, r);
    EXPECT_TRUE(kb < Fixed32::max_val());
    EXPECT_TRUE(kb > Fixed32::from_int(1900));
    EXPECT_TRUE(kb < Fixed32::from_int(1940));
    EXPECT_EQ(static_cast<uint8_t>(MoveId::ForwardStrong), static_cast<uint8_t>(5));
    EXPECT_EQ(kStrongStickThreshold, Fixed32::from_ratio(75, 100));
    EXPECT_EQ(kStrongTapWindow, static_cast<uint8_t>(5));

    const int32_t hitstun = floor_int(Fixed32::from_ratio(533, 1000) * kb);
    EXPECT_TRUE(hitstun > 1000);
    EXPECT_TRUE(hitstun < 1050);
}

EDGECASE_TEST(test_trig_cardinals_and_circle) {
    EXPECT_EQ(degrees_to_bam(0), static_cast<Angle16>(0));
    EXPECT_EQ(degrees_to_bam(90), kAngle90);
    EXPECT_EQ(degrees_to_bam(180), kAngle180);
    EXPECT_EQ(degrees_to_bam(-90), kAngle270);
    EXPECT_EQ(degrees_to_bam(360), static_cast<Angle16>(0));

    EXPECT_EQ(sin_bam(0), Fixed32::zero());
    EXPECT_EQ(cos_bam(0), Fixed32::one());
    EXPECT_EQ(sin_bam(kAngle90), Fixed32::one());
    EXPECT_EQ(cos_bam(kAngle90), Fixed32::zero());
    EXPECT_EQ(sin_bam(kAngle180), Fixed32::zero());
    EXPECT_EQ(cos_bam(kAngle180), -Fixed32::one());
    EXPECT_EQ(sin_bam(kAngle270), -Fixed32::one());
    EXPECT_EQ(cos_bam(kAngle270), Fixed32::zero());

    for (uint32_t i = 0; i < 65536u; ++i) {
        const Angle16 a = static_cast<Angle16>(i);
        const Fixed32 s = sin_bam(a);
        const Fixed32 c = cos_bam(a);
        const Fixed32 mag_sq = (s * s) + (c * c);
        EXPECT_NEAR_RAW(mag_sq.raw, Fixed32::one().raw, 128);
        const Angle16 neg_a = static_cast<Angle16>(0u - a);
        EXPECT_EQ(sin_bam(neg_a), -s);
    }
}

EDGECASE_TEST(test_atan2_all_octants) {
    EXPECT_EQ(atan2_bam(Fixed32::zero(), Fixed32::zero()), static_cast<Angle16>(0));
    EXPECT_EQ(atan2_bam(Fixed32::zero(), Fixed32::one()), static_cast<Angle16>(0));
    EXPECT_EQ(atan2_bam(Fixed32::one(), Fixed32::zero()), kAngle90);
    EXPECT_EQ(atan2_bam(Fixed32::zero(), -Fixed32::one()), kAngle180);
    EXPECT_EQ(atan2_bam(-Fixed32::one(), Fixed32::zero()), kAngle270);

    for (int32_t deg = 0; deg < 360; deg += 5) {
        const Angle16 expected = degrees_to_bam(deg);
        const Angle16 actual = atan2_bam(sin_bam(expected), cos_bam(expected));
        const int16_t signed_diff = static_cast<int16_t>(actual - expected);
        const int32_t abs_diff = signed_diff < 0 ? -static_cast<int32_t>(signed_diff)
                                                 : static_cast<int32_t>(signed_diff);
        EXPECT_TRUE(abs_diff <= 200);
    }
}

EDGECASE_TEST(test_vec2_vec3_and_large_length) {
    static_assert(std::has_unique_object_representations_v<Vec2>);
    static_assert(std::has_unique_object_representations_v<Vec3>);

    const Vec2 v2{Fixed32::from_int(3), Fixed32::from_int(4)};
    EXPECT_EQ(v2.length(), Fixed32::from_int(5));
    EXPECT_EQ((Vec2{Fixed32::zero(), Fixed32::zero()}).normalized(),
              (Vec2{Fixed32::zero(), Fixed32::zero()}));

    const Vec3 x_axis{Fixed32::one(), Fixed32::zero(), Fixed32::zero()};
    const Vec3 y_axis{Fixed32::zero(), Fixed32::one(), Fixed32::zero()};
    const Vec3 z_axis{Fixed32::zero(), Fixed32::zero(), Fixed32::one()};
    EXPECT_EQ(x_axis.cross(y_axis), z_axis);
    EXPECT_EQ(x_axis.dot(y_axis), Fixed32::zero());
    EXPECT_EQ(x_axis.dot(x_axis), Fixed32::one());

    // Review Focus #2: Large blast-zone vectors must not overflow length/normalized
    const Vec2 big2{Fixed32::from_int(300), Fixed32::from_int(400)};
    EXPECT_EQ(big2.length(), Fixed32::from_int(500));

    const Vec3 big3{Fixed32::from_int(300), Fixed32::from_int(400), Fixed32::zero()};
    const Vec3 big3_norm = big3.normalized();
    EXPECT_NEAR_RAW(big3_norm.x.raw, Fixed32::from_ratio(3, 5).raw, 4);
    EXPECT_NEAR_RAW(big3_norm.y.raw, Fixed32::from_ratio(4, 5).raw, 4);
    EXPECT_EQ(big3_norm.z, Fixed32::zero());
}

EDGECASE_TEST(test_mat3x3_rotations) {
    const Mat3x3 yaw180 = Mat3x3::from_euler_xyz(0, kAngle180, 0);
    const Vec3 v{Fixed32::from_int(1), Fixed32::from_int(2), Fixed32::from_int(3)};
    EXPECT_EQ(yaw180.transform_vec(v),
              (Vec3{Fixed32::from_int(-1), Fixed32::from_int(2), Fixed32::from_int(-3)}));

    const Mat3x3 roll90 = Mat3x3::from_euler_xyz(0, 0, kAngle90);
    EXPECT_EQ(roll90.transform_vec(Vec3{Fixed32::one(), Fixed32::zero(), Fixed32::zero()}),
              (Vec3{Fixed32::zero(), Fixed32::one(), Fixed32::zero()}));

    const Mat3x3 rot = Mat3x3::from_euler_xyz(
        degrees_to_bam(35), degrees_to_bam(120), degrees_to_bam(210));
    EXPECT_NEAR_RAW(rot.determinant().raw, Fixed32::one().raw, 512);
}

EDGECASE_TEST(test_rng_determinism_and_zero_guard) {
    static_assert(std::is_trivially_copyable_v<Xorshift32>);
    static_assert(std::is_standard_layout_v<Xorshift32>);
    static_assert(std::has_unique_object_representations_v<Xorshift32>);

    Xorshift32 zero_rng = Xorshift32::from_seed(0u);
    EXPECT_EQ(zero_rng.state, Xorshift32::kDefaultSeed);
    EXPECT_TRUE(zero_rng.next_u32() != 0u);

    // Also guard manually zeroed state
    Xorshift32 raw_zero{0u};
    EXPECT_TRUE(raw_zero.next_u32() != 0u);

    Xorshift32 a = Xorshift32::from_seed(0x12345678u);
    Xorshift32 b = Xorshift32::from_seed(0x12345678u);
    for (int i = 0; i < 1000; ++i) {
        EXPECT_EQ(a.next_u32(), b.next_u32());
    }

    EXPECT_EQ(a.next_range(0u), 0u);
    EXPECT_EQ(a.next_range(1u), 0u);
    EXPECT_TRUE(a.next_range(std::numeric_limits<uint32_t>::max()) <
                std::numeric_limits<uint32_t>::max());

    std::array<uint32_t, 7> buckets{};
    for (int i = 0; i < 10000; ++i) {
        const uint32_t v = a.next_range(7u);
        EXPECT_TRUE(v < 7u);
        if (v < 7u) {
            ++buckets[v];
        }
    }
    for (uint32_t count : buckets) {
        EXPECT_TRUE(count > 0u);
    }

    for (int i = 0; i < 1000; ++i) {
        const Fixed32 f = a.next_fixed_01();
        EXPECT_TRUE(f >= Fixed32::zero());
        EXPECT_TRUE(f < Fixed32::one());
    }
}

EDGECASE_TEST(test_input_packing_edges_and_stick_symmetry) {
    static_assert(sizeof(PlayerInput) == 4);
    static_assert(sizeof(FrameInputs) == 24);
    static_assert(std::is_trivially_copyable_v<PlayerInput>);
    static_assert(std::has_unique_object_representations_v<PlayerInput>);
    static_assert(std::is_trivially_copyable_v<FrameInputs>);
    static_assert(std::has_unique_object_representations_v<FrameInputs>);

    const PlayerInput prev{InputButton::Jump, 0, 0};
    const PlayerInput curr{InputButton::Attack, 0, 0};
    EXPECT_TRUE(curr.has_button(InputButton::Attack));
    EXPECT_TRUE(!curr.has_button(InputButton::Jump));
    EXPECT_TRUE(curr.pressed(prev, InputButton::Attack));
    EXPECT_TRUE(!curr.pressed(prev, InputButton::Jump));
    EXPECT_TRUE(curr.released(prev, InputButton::Jump));
    EXPECT_TRUE(!curr.released(prev, InputButton::Attack));

    EXPECT_EQ((PlayerInput{0, 127, 0}).stick_x_fixed(), Fixed32::one());
    EXPECT_EQ((PlayerInput{0, -127, 0}).stick_x_fixed(), -Fixed32::one());
    EXPECT_EQ((PlayerInput{0, 0, 0}).stick_x_fixed(), Fixed32::zero());

    // Review Focus #3: INT8_MIN (-128) must clamp to -127 so stick stays symmetric in [-1, +1]
    EXPECT_EQ((PlayerInput{0, -128, -128}).stick_x_fixed(), -Fixed32::one());
    EXPECT_EQ((PlayerInput{0, -128, -128}).stick_y_fixed(), -Fixed32::one());
}

EDGECASE_TEST(test_skeleton_topology_and_bind_pose) {
    static_assert(kBoneCount == 19);
    EXPECT_EQ(kBoneParents[0], static_cast<int8_t>(-1));
    for (std::size_t i = 1; i < kBoneCount; ++i) {
        EXPECT_TRUE(kBoneParents[i] >= 0);
        EXPECT_TRUE(static_cast<std::size_t>(kBoneParents[i]) < i);
    }

    const CharacterDef& base = get_character_def(CharacterId::Base);
    const SkeletonLocalPose identity_pose{};
    const SkeletonWorldPose world =
        evaluate_skeleton(Vec3::zero(), 1, base.rest_offsets, identity_pose);

    const Vec3 head = world.bones[static_cast<std::size_t>(BoneId::Head)].pos;
    const Vec3 chest = world.bones[static_cast<std::size_t>(BoneId::Chest)].pos;
    const Vec3 pelvis = world.bones[static_cast<std::size_t>(BoneId::Pelvis)].pos;
    const Vec3 foot_l = world.bones[static_cast<std::size_t>(BoneId::FootL)].pos;
    const Vec3 hand_l = world.bones[static_cast<std::size_t>(BoneId::HandL)].pos;
    const Vec3 hand_r = world.bones[static_cast<std::size_t>(BoneId::HandR)].pos;

    EXPECT_TRUE(head.y > chest.y);
    EXPECT_TRUE(chest.y > pelvis.y);
    EXPECT_TRUE(pelvis.y > foot_l.y);
    EXPECT_NEAR_RAW(head.y.raw, Fixed32::from_ratio(175, 100).raw, Fixed32::from_ratio(20, 100).raw);
    EXPECT_NEAR_RAW(foot_l.y.raw, Fixed32::zero().raw, Fixed32::from_ratio(10, 100).raw);
    EXPECT_EQ(hand_l.z, -hand_r.z);
    EXPECT_TRUE(hand_r.z != Fixed32::zero());
}

EDGECASE_TEST(test_skeleton_facing_and_limb_rotation) {
    const CharacterDef& base = get_character_def(CharacterId::Base);
    const SkeletonLocalPose rest_local{};
    const SkeletonWorldPose rest_world =
        evaluate_skeleton(Vec3::zero(), 1, base.rest_offsets, rest_local);

    SkeletonLocalPose punch_local{};
    punch_local.bones[static_cast<std::size_t>(BoneId::ShoulderR)].rz = kAngle90;

    const SkeletonWorldPose right_pose =
        evaluate_skeleton(Vec3::zero(), 1, base.rest_offsets, punch_local);
    const SkeletonWorldPose left_pose =
        evaluate_skeleton(Vec3::zero(), -1, base.rest_offsets, punch_local);

    const auto& rest_hand_r = rest_world.bones[static_cast<std::size_t>(BoneId::HandR)];
    const auto& right_hand_r = right_pose.bones[static_cast<std::size_t>(BoneId::HandR)];
    const auto& left_hand_r = left_pose.bones[static_cast<std::size_t>(BoneId::HandR)];

    // Swinging ShoulderR by +90 deg around Z raises HandR and extends it forward along +X.
    EXPECT_TRUE(right_hand_r.pos.y > rest_hand_r.pos.y);
    EXPECT_TRUE(right_hand_r.pos.x > Fixed32::zero());

    // Facing -1 (180 deg Y-yaw) mirrors X exactly, preserves Y, and keeps det(rot) == +1.
    EXPECT_EQ(left_hand_r.pos.x, -right_hand_r.pos.x);
    EXPECT_EQ(left_hand_r.pos.y, right_hand_r.pos.y);
    EXPECT_NEAR_RAW(right_hand_r.rot.determinant().raw, Fixed32::one().raw, 256);
    EXPECT_NEAR_RAW(left_hand_r.rot.determinant().raw, Fixed32::one().raw, 256);

    // bone_world_point applies bone rotation to local offset.
    const Vec3 local_tip{Fixed32::zero(), Fixed32::from_ratio(-20, 100), Fixed32::zero()};
    const Vec3 world_tip = bone_world_point(right_pose, BoneId::HandR, local_tip);
    EXPECT_TRUE(world_tip.x > right_hand_r.pos.x);
    EXPECT_NEAR_RAW(world_tip.y.raw, right_hand_r.pos.y.raw, 4);

    // Review Focus #4: invalid BoneId falls back safely to Root.
    const Vec3 fallback_pt = bone_world_point(
        right_pose, static_cast<BoneId>(255), Vec3{Fixed32::one(), Fixed32::zero(), Fixed32::zero()});
    const Vec3 root_pt = bone_world_point(
        right_pose, BoneId::Root, Vec3{Fixed32::one(), Fixed32::zero(), Fixed32::zero()});
    EXPECT_EQ(fallback_pt, root_pt);
}

EDGECASE_TEST(test_character_registry_and_bounds) {
    const CharacterDef& base = get_character_def(CharacterId::Base);
    EXPECT_TRUE(base.weight_factor > Fixed32::zero());
    EXPECT_TRUE(base.gravity > Fixed32::zero());
    EXPECT_TRUE(base.full_hop_vel > base.short_hop_vel);
    EXPECT_TRUE(base.short_hop_vel > Fixed32::zero());
    EXPECT_TRUE(base.double_jump_vel > Fixed32::zero());
    EXPECT_EQ(base.max_jumps, static_cast<uint8_t>(2));

    // Review Focus #4: out-of-range CharacterId safely returns Base character definition.
    const CharacterDef& invalid = get_character_def(static_cast<CharacterId>(99));
    EXPECT_EQ(&invalid, &base);
}

EDGECASE_TEST(test_gamestate_pod_and_poisoned_memory_checksum) {
    static_assert(sizeof(FighterState) == 100);
    static_assert(std::is_trivially_copyable_v<FighterState>);
    static_assert(std::is_standard_layout_v<FighterState>);
    static_assert(std::has_unique_object_representations_v<FighterState>);

    static_assert(sizeof(ProjectileState) == 24);
    static_assert(std::is_trivially_copyable_v<ProjectileState>);
    static_assert(std::is_standard_layout_v<ProjectileState>);
    static_assert(std::has_unique_object_representations_v<ProjectileState>);

    static_assert(sizeof(ItemState) == 28);
    static_assert(std::is_trivially_copyable_v<ItemState>);
    static_assert(std::is_standard_layout_v<ItemState>);
    static_assert(std::has_unique_object_representations_v<ItemState>);

    static_assert(sizeof(StageState) == 16);
    static_assert(std::is_trivially_copyable_v<StageState>);
    static_assert(std::is_standard_layout_v<StageState>);
    static_assert(std::has_unique_object_representations_v<StageState>);

    static_assert(sizeof(KoEvent) == 12);
    static_assert(std::is_trivially_copyable_v<KoEvent>);
    static_assert(std::is_standard_layout_v<KoEvent>);
    static_assert(std::has_unique_object_representations_v<KoEvent>);

    static_assert(sizeof(GameState) == 1468);
    static_assert(std::is_trivially_copyable_v<GameState>);
    static_assert(std::is_standard_layout_v<GameState>);
    static_assert(std::has_unique_object_representations_v<GameState>);

    EXPECT_EQ(static_cast<uint8_t>(ActionState::StrongCharge), static_cast<uint8_t>(30u));
    EXPECT_EQ(static_cast<uint8_t>(ActionState::Ultimate), static_cast<uint8_t>(31u));
    EXPECT_EQ(static_cast<uint8_t>(ActionState::KoDelay), static_cast<uint8_t>(32u));
    EXPECT_EQ(kProjMoveIdChargedBlast, static_cast<uint16_t>(0x8002u));
    EXPECT_EQ(kProjMoveIdPsiFlash, static_cast<uint16_t>(0x8003u));
    EXPECT_EQ(kProjMoveIdPsiFire, static_cast<uint16_t>(0x8004u));
    EXPECT_EQ(kProjMoveIdPsiThunder, static_cast<uint16_t>(0x8005u));
    EXPECT_EQ(kProjMoveIdUltimate, static_cast<uint16_t>(0x8006u));
    EXPECT_EQ(kMaxKoEvents, static_cast<std::size_t>(24u));

    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };

    const GameState clean = init_game_state(0xC0FFEEu, 6, roster, 4);

    // Review Focus #5: compile-time has_unique_object_representations_v proves zero implicit
    // padding; also verify direct placement-new into 0xAA-poisoned storage hashes identically
    // and every explicit _pad byte is zeroed by init_game_state.
    alignas(GameState) uint8_t poisoned_storage[sizeof(GameState)];
    std::memset(poisoned_storage, 0xAA, sizeof(poisoned_storage));
    GameState* poisoned = ::new (static_cast<void*>(poisoned_storage))
        GameState(init_game_state(0xC0FFEEu, 6, roster, 4));
    EXPECT_EQ(checksum(*poisoned), checksum(clean));

    EXPECT_EQ(clean.stage.hazards_enabled, static_cast<uint8_t>(1));
    EXPECT_EQ(clean.stage.ultimates_enabled, static_cast<uint8_t>(0));
    EXPECT_EQ(clean.stage.countdown_frames, static_cast<uint8_t>(0));
    EXPECT_EQ(clean.stage.super_flash_frames, static_cast<uint8_t>(0));
    EXPECT_EQ(clean.ko_log_count, static_cast<uint8_t>(0));
    EXPECT_EQ(clean._pad[0], static_cast<uint8_t>(0));
    EXPECT_EQ(clean._pad[1], static_cast<uint8_t>(0));
    for (const auto& f : clean.fighters) {
        EXPECT_EQ(f.tech_window, static_cast<uint8_t>(0));
        EXPECT_EQ(f.special_charge, static_cast<uint8_t>(0));
        EXPECT_EQ(f.release_charge, static_cast<uint8_t>(0));
        EXPECT_EQ(f.copied_character, static_cast<int8_t>(-1));
        EXPECT_EQ(f.special_flags, static_cast<uint8_t>(0));
        EXPECT_EQ(f.overdrive_meter, static_cast<uint16_t>(0));
        EXPECT_EQ(f.ko_respawn_delay, static_cast<uint16_t>(0));
        EXPECT_EQ(f.last_hit_timer, static_cast<uint16_t>(0));
        EXPECT_EQ(f.last_hit_move_id, static_cast<uint16_t>(0));
        EXPECT_EQ(f.damage_dealt_x10, static_cast<uint16_t>(0));
        EXPECT_EQ(f.damage_taken_x10, static_cast<uint16_t>(0));
        EXPECT_EQ(f.peak_damage_x10, static_cast<uint16_t>(0));
        EXPECT_EQ(f.last_hit_by, static_cast<int8_t>(-1));
        EXPECT_EQ(f.kos, static_cast<uint8_t>(0));
        EXPECT_EQ(f.falls, static_cast<uint8_t>(0));
        EXPECT_EQ(f.self_destructs, static_cast<uint8_t>(0));
        EXPECT_EQ(f.weapon_holstered, static_cast<uint8_t>(0));
        EXPECT_EQ(f.strong_charge, static_cast<uint8_t>(0));
    }
    const GameState with_opts = init_game_state(
        0xC0FFEEu, 2, roster, 3, StageId::Arena, default_rules(), false, ItemsMode::Low, true, 90u);
    EXPECT_EQ(with_opts.stage.hazards_enabled, static_cast<uint8_t>(0));
    EXPECT_EQ(with_opts.stage.items_mode, static_cast<uint8_t>(ItemsMode::Low));
    EXPECT_EQ(with_opts.stage.ultimates_enabled, static_cast<uint8_t>(1));
    EXPECT_EQ(with_opts.stage.countdown_frames, static_cast<uint8_t>(90u));
    EXPECT_EQ(with_opts.stage.super_flash_frames, static_cast<uint8_t>(0));
    for (const auto& proj : clean.projectiles) {
        EXPECT_EQ(proj.flags, static_cast<uint8_t>(0));
    }

    // memcpy round-trip produces identical state & checksum.
    alignas(GameState) uint8_t snapshot_bytes[sizeof(GameState)];
    std::memcpy(snapshot_bytes, &clean, sizeof(GameState));
    GameState restored{};
    std::memcpy(&restored, snapshot_bytes, sizeof(GameState));
    EXPECT_EQ(checksum(restored), checksum(clean));
    EXPECT_TRUE(restored == clean);
}

EDGECASE_TEST(test_gamestate_checksum_single_byte_sensitivity) {
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };
    const GameState base = init_game_state(0x1337u, 6, roster, 4);
    const uint64_t base_hash = checksum(base);

    for (std::size_t i = 0; i < sizeof(GameState); ++i) {
        GameState mutated = base;
        auto* bytes = reinterpret_cast<uint8_t*>(&mutated);
        bytes[i] ^= static_cast<uint8_t>(0x01u);
        EXPECT_TRUE(checksum(mutated) != base_hash);
    }
}

EDGECASE_TEST(test_init_and_step_frame_determinism) {
    const std::array<CharacterId, kMaxPlayers> roster = {
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
        CharacterId::Base, CharacterId::Base, CharacterId::Base,
    };

    // Review Focus #5: clamp player_count to [1, kMaxPlayers].
    const GameState clamped_low = init_game_state(1u, 0, roster, 3);
    EXPECT_EQ(clamped_low.active_player_count, static_cast<uint8_t>(1));
    EXPECT_EQ(clamped_low.fighters[0].active, static_cast<uint8_t>(1));
    EXPECT_EQ(clamped_low.fighters[1].active, static_cast<uint8_t>(0));

    const GameState clamped_high = init_game_state(1u, 12, roster, 3);
    EXPECT_EQ(clamped_high.active_player_count, static_cast<uint8_t>(kMaxPlayers));
    for (std::size_t i = 0; i < kMaxPlayers; ++i) {
        EXPECT_EQ(clamped_high.fighters[i].active, static_cast<uint8_t>(1));
        EXPECT_EQ(clamped_high.fighters[i].stocks, static_cast<uint8_t>(3));
    }

    GameState sim_a = init_game_state(0xDEADBEEFu, 6, roster, 4);
    GameState sim_b = init_game_state(0xDEADBEEFu, 6, roster, 4);
    EXPECT_EQ(checksum(sim_a), checksum(sim_b));

    for (uint32_t f = 0; f < 1000u; ++f) {
        FrameInputs in{};
        for (std::size_t p = 0; p < kMaxPlayers; ++p) {
            in.players[p].buttons = static_cast<uint16_t>((f + p) & 0x1Fu);
            in.players[p].stick_x = static_cast<int8_t>(static_cast<int32_t>((f * 3u + p * 17u) % 255u) - 127);
            in.players[p].stick_y = static_cast<int8_t>(static_cast<int32_t>((f * 5u + p * 11u) % 255u) - 127);
        }
        step_frame(sim_a, in);
        step_frame(sim_b, in);
        EXPECT_EQ(checksum(sim_a), checksum(sim_b));
    }

    EXPECT_EQ(sim_a.frame, 1000u);
    EXPECT_EQ(sim_a.stage.stage_timer, 1000u);

    // Neutral-input run preserves monotonic state_frame in Idle.
    GameState idle_sim = init_game_state(0x42u, 2, roster, 4);
    const FrameInputs neutral{};
    for (uint32_t f = 0; f < 60u; ++f) {
        step_frame(idle_sim, neutral);
    }
    EXPECT_EQ(idle_sim.fighters[0].state_frame, static_cast<uint16_t>(60u));

    // Diverge 1 button bit on player 5 on frame 500 -> checksums immediately diverge.
    GameState div_a = init_game_state(0x5555u, 6, roster, 4);
    GameState div_b = init_game_state(0x5555u, 6, roster, 4);
    for (uint32_t f = 0; f <= 500u; ++f) {
        FrameInputs in_a{};
        FrameInputs in_b{};
        if (f == 500u) {
            in_b.players[5].buttons = InputButton::Attack;
        }
        step_frame(div_a, in_a);
        step_frame(div_b, in_b);
        if (f < 500u) {
            EXPECT_EQ(checksum(div_a), checksum(div_b));
        } else {
            EXPECT_TRUE(checksum(div_a) != checksum(div_b));
        }
    }
}

int main() {
    return edgecase::test::run_all();
}

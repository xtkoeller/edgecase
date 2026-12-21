#include "sim/anim.hpp"
#include "sim/character.hpp"
#include "sim/fixed.hpp"
#include "sim/moves.hpp"
#include "sim/skeleton.hpp"
#include "sim/stage.hpp"
#include "sim/state.hpp"
#include "tests/test_harness.hpp"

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

int main() {
    return edgecase::test::run_all();
}

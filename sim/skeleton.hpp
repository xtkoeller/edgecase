#pragma once

#include "sim/fixed.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace edgecase::sim {

enum class BoneId : uint8_t {
    Root = 0,
    Pelvis = 1,
    Spine = 2,
    Chest = 3,
    Neck = 4,
    Head = 5,
    ShoulderL = 6,
    ElbowL = 7,
    HandL = 8,
    ShoulderR = 9,
    ElbowR = 10,
    HandR = 11,
    HipL = 12,
    KneeL = 13,
    FootL = 14,
    HipR = 15,
    KneeR = 16,
    FootR = 17,
    Extra = 18,
    Count = 19,
};

inline constexpr std::size_t kBoneCount = static_cast<std::size_t>(BoneId::Count);

// Strictly topological parent indices (parent < index for all i >= 1).
inline constexpr std::array<int8_t, kBoneCount> kBoneParents = {
    -1,  // 0  Root
    0,   // 1  Pelvis    -> Root
    1,   // 2  Spine     -> Pelvis
    2,   // 3  Chest     -> Spine
    3,   // 4  Neck      -> Chest
    4,   // 5  Head      -> Neck
    3,   // 6  ShoulderL -> Chest
    6,   // 7  ElbowL    -> ShoulderL
    7,   // 8  HandL     -> ElbowL
    3,   // 9  ShoulderR -> Chest
    9,   // 10 ElbowR    -> ShoulderR
    10,  // 11 HandR     -> ElbowR
    1,   // 12 HipL      -> Pelvis
    12,  // 13 KneeL     -> HipL
    13,  // 14 FootL     -> KneeL
    1,   // 15 HipR      -> Pelvis
    15,  // 16 KneeR     -> HipR
    16,  // 17 FootR     -> KneeR
    3,   // 18 Extra     -> Chest
};

struct BoneLocalPose {
    Vec3 offset{};
    Angle16 rx{0};
    Angle16 ry{0};
    Angle16 rz{0};
};

struct SkeletonLocalPose {
    std::array<BoneLocalPose, kBoneCount> bones{};
};

struct BoneWorldTransform {
    Vec3 pos{};
    Mat3x3 rot{Mat3x3::identity()};
};

struct SkeletonWorldPose {
    std::array<BoneWorldTransform, kBoneCount> bones{};
};

[[nodiscard]] constexpr SkeletonWorldPose evaluate_skeleton(
    Vec3 root_world_pos,
    int8_t facing,
    const std::array<Vec3, kBoneCount>& rest_offsets,
    const SkeletonLocalPose& local_pose) noexcept {
    SkeletonWorldPose world{};

    const Mat3x3 facing_rot = Mat3x3::from_euler_xyz(0u, facing < 0 ? kAngle180 : 0u, 0u);
    const BoneLocalPose& root_local = local_pose.bones[0];
    const Mat3x3 root_local_rot = Mat3x3::from_euler_xyz(root_local.rx, root_local.ry, root_local.rz);

    world.bones[0].pos = root_world_pos + facing_rot.transform_vec(rest_offsets[0] + root_local.offset);
    world.bones[0].rot = Mat3x3::mul(facing_rot, root_local_rot);

    for (std::size_t i = 1; i < kBoneCount; ++i) {
        const std::size_t parent_idx = static_cast<std::size_t>(kBoneParents[i]);
        const BoneWorldTransform& parent = world.bones[parent_idx];
        const BoneLocalPose& local = local_pose.bones[i];

        world.bones[i].pos = parent.pos + parent.rot.transform_vec(rest_offsets[i] + local.offset);
        world.bones[i].rot = Mat3x3::mul(
            parent.rot, Mat3x3::from_euler_xyz(local.rx, local.ry, local.rz));
    }

    return world;
}

[[nodiscard]] constexpr Vec3 bone_world_point(
    const SkeletonWorldPose& pose,
    BoneId bone,
    Vec3 local_offset) noexcept {
    const std::size_t raw_idx = static_cast<std::size_t>(bone);
    const std::size_t idx = raw_idx < kBoneCount ? raw_idx : 0u;
    const BoneWorldTransform& xform = pose.bones[idx];
    return xform.pos + xform.rot.transform_vec(local_offset);
}

}  // namespace edgecase::sim

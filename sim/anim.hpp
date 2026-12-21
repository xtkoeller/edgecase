#pragma once

#include "sim/character.hpp"
#include "sim/fixed.hpp"
#include "sim/moves.hpp"
#include "sim/rules.hpp"
#include "sim/skeleton.hpp"
#include "sim/state.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace edgecase::sim {

inline constexpr std::size_t kMaxKeysPerKeyframe = 19;
inline constexpr std::size_t kMaxKeyframesPerClip = 6;

struct BoneKey {
    BoneId bone{BoneId::Root};
    Vec3 offset{};
    Angle16 rx{0};
    Angle16 ry{0};
    Angle16 rz{0};
};

struct AnimKeyframe {
    uint16_t frame{0};
    std::array<BoneKey, kMaxKeysPerKeyframe> keys{};
    uint8_t key_count{0};
};

struct AnimClip {
    std::array<AnimKeyframe, kMaxKeyframesPerClip> keyframes{};
    uint8_t keyframe_count{0};
    uint8_t loop{0};
};

[[nodiscard]] constexpr Angle16 lerp_angle(Angle16 a, Angle16 b, Fixed32 t) noexcept {
    const int32_t diff = static_cast<int32_t>(static_cast<int16_t>(b - a));
    const int64_t delta = (static_cast<int64_t>(diff) * static_cast<int64_t>(t.raw)) >> kFracBits;
    return static_cast<Angle16>(static_cast<int32_t>(a) + static_cast<int32_t>(delta));
}

namespace detail {

[[nodiscard]] constexpr BoneKey bk(
    BoneId bone, int32_t ox_cm, int32_t oy_cm, int32_t oz_cm,
    int32_t rx_deg, int32_t ry_deg, int32_t rz_deg) noexcept {
    return BoneKey{
        bone,
        Vec3{Fixed32::from_ratio(ox_cm, 100), Fixed32::from_ratio(oy_cm, 100), Fixed32::from_ratio(oz_cm, 100)},
        degrees_to_bam(rx_deg),
        degrees_to_bam(ry_deg),
        degrees_to_bam(rz_deg),
    };
}

[[nodiscard]] constexpr SkeletonLocalPose keyframe_to_pose(const AnimKeyframe& kf) noexcept {
    SkeletonLocalPose pose{};
    for (std::size_t i = 0; i < kf.key_count && i < kMaxKeysPerKeyframe; ++i) {
        const std::size_t b = static_cast<std::size_t>(kf.keys[i].bone);
        if (b < kBoneCount) {
            pose.bones[b] = BoneLocalPose{
                kf.keys[i].offset, kf.keys[i].rx, kf.keys[i].ry, kf.keys[i].rz};
        }
    }
    return pose;
}

[[nodiscard]] constexpr SkeletonLocalPose lerp_pose(
    const SkeletonLocalPose& a,
    const SkeletonLocalPose& b,
    Fixed32 t) noexcept {
    SkeletonLocalPose out{};
    for (std::size_t i = 0; i < kBoneCount; ++i) {
        out.bones[i].offset = Vec3{
            lerp(a.bones[i].offset.x, b.bones[i].offset.x, t),
            lerp(a.bones[i].offset.y, b.bones[i].offset.y, t),
            lerp(a.bones[i].offset.z, b.bones[i].offset.z, t),
        };
        out.bones[i].rx = lerp_angle(a.bones[i].rx, b.bones[i].rx, t);
        out.bones[i].ry = lerp_angle(a.bones[i].ry, b.bones[i].ry, t);
        out.bones[i].rz = lerp_angle(a.bones[i].rz, b.bones[i].rz, t);
    }
    return out;
}

[[nodiscard]] constexpr SkeletonLocalPose eval_clip(const AnimClip& clip, uint16_t state_frame) noexcept {
    if (clip.keyframe_count == 0u) {
        return SkeletonLocalPose{};
    }
    if (clip.keyframe_count == 1u) {
        return keyframe_to_pose(clip.keyframes[0]);
    }

    const uint16_t last_frame = clip.keyframes[clip.keyframe_count - 1u].frame;
    uint16_t f = state_frame;
    if (clip.loop != 0u && last_frame > 0u) {
        f = static_cast<uint16_t>(state_frame % last_frame);
    }

    if (f <= clip.keyframes[0].frame) {
        return keyframe_to_pose(clip.keyframes[0]);
    }
    if (f >= last_frame) {
        return keyframe_to_pose(clip.keyframes[clip.keyframe_count - 1u]);
    }

    for (std::size_t i = 0; i + 1u < clip.keyframe_count; ++i) {
        const AnimKeyframe& k0 = clip.keyframes[i];
        const AnimKeyframe& k1 = clip.keyframes[i + 1u];
        if (f >= k0.frame && f <= k1.frame) {
            const uint16_t span = static_cast<uint16_t>(k1.frame - k0.frame);
            if (span == 0u) {
                return keyframe_to_pose(k1);
            }
            const Fixed32 t = Fixed32::from_ratio(f - k0.frame, span);
            return lerp_pose(keyframe_to_pose(k0), keyframe_to_pose(k1), t);
        }
    }
    return keyframe_to_pose(clip.keyframes[clip.keyframe_count - 1u]);
}

[[nodiscard]] constexpr AnimClip clip_for_move(MoveId move) noexcept {
    AnimClip c{};
    switch (move) {
        case MoveId::Jab:
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 20)}, 1};
            c.keyframes[1] = AnimKeyframe{3, {bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 92), bk(BoneId::Chest, 0, 0, 0, 0, -15, -5)}, 2};
            c.keyframes[2] = AnimKeyframe{15, {bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 10)}, 1};
            break;

        case MoveId::ForwardTilt:
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {bk(BoneId::HipR, 0, 0, 0, 0, 0, -15)}, 1};
            c.keyframes[1] = AnimKeyframe{6, {bk(BoneId::HipR, 0, 0, 0, 0, 0, 92), bk(BoneId::Spine, 0, 0, 0, 0, 0, 12)}, 2};
            c.keyframes[2] = AnimKeyframe{23, {bk(BoneId::HipR, 0, 0, 0, 0, 0, 0)}, 1};
            break;

        case MoveId::UpTilt:
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 35)}, 1};
            c.keyframes[1] = AnimKeyframe{6, {bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 165), bk(BoneId::Spine, 0, 0, 0, 0, 0, 10)}, 2};
            c.keyframes[2] = AnimKeyframe{23, {bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 15)}, 1};
            break;

        case MoveId::DownTilt:
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {bk(BoneId::Pelvis, 0, -35, 0, 0, 0, 0), bk(BoneId::HipR, 0, 0, 0, 0, 0, 25)}, 2};
            c.keyframes[1] = AnimKeyframe{6, {bk(BoneId::Pelvis, 0, -40, 0, 0, 0, 0), bk(BoneId::HipR, 0, 0, 0, 0, 0, 82)}, 2};
            c.keyframes[2] = AnimKeyframe{21, {bk(BoneId::Pelvis, 0, -30, 0, 0, 0, 0), bk(BoneId::HipR, 0, 0, 0, 0, 0, 10)}, 2};
            break;

        case MoveId::ForwardSmash:
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, -45), bk(BoneId::Spine, 0, 0, 0, 0, 20, 10)}, 2};
            c.keyframes[1] = AnimKeyframe{11, {bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 95), bk(BoneId::Spine, 0, 0, 0, 0, -20, -18)}, 2};
            c.keyframes[2] = AnimKeyframe{15, {bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 95), bk(BoneId::Spine, 0, 0, 0, 0, -20, -18)}, 2};
            c.keyframes[3] = AnimKeyframe{37, {bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 10)}, 1};
            break;

        case MoveId::UpSmash:
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {bk(BoneId::Pelvis, 0, -20, 0, 0, 0, 0), bk(BoneId::Spine, 0, 0, 0, 0, 0, -20)}, 2};
            c.keyframes[1] = AnimKeyframe{9, {bk(BoneId::Pelvis, 0, 12, 0, 0, 0, 0), bk(BoneId::Head, 0, 12, 0, 0, 0, 15), bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 150)}, 3};
            c.keyframes[2] = AnimKeyframe{13, {bk(BoneId::Pelvis, 0, 12, 0, 0, 0, 0), bk(BoneId::Head, 0, 12, 0, 0, 0, 15), bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 150)}, 3};
            c.keyframes[3] = AnimKeyframe{37, {bk(BoneId::Pelvis, 0, 0, 0, 0, 0, 0)}, 1};
            break;

        case MoveId::DownSmash:
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {bk(BoneId::Pelvis, 0, -35, 0, 0, 0, 0)}, 1};
            c.keyframes[1] = AnimKeyframe{9, {bk(BoneId::Pelvis, 0, -45, 0, 0, 0, 0), bk(BoneId::HipR, 0, 0, 0, 0, 0, 88), bk(BoneId::HipL, 0, 0, 0, 0, 0, -88)}, 3};
            c.keyframes[2] = AnimKeyframe{35, {bk(BoneId::Pelvis, 0, -10, 0, 0, 0, 0)}, 1};
            break;

        case MoveId::NeutralAir:
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {bk(BoneId::HipR, 0, 0, 0, 0, 0, 35), bk(BoneId::HipL, 0, 0, 0, 0, 0, -20)}, 2};
            c.keyframes[1] = AnimKeyframe{5, {bk(BoneId::HipR, 0, 0, 0, 0, 0, 85), bk(BoneId::HipL, 0, 0, 0, 0, 0, -30), bk(BoneId::KneeL, 0, 0, 0, 0, 0, -60)}, 3};
            c.keyframes[2] = AnimKeyframe{29, {bk(BoneId::HipR, 0, 0, 0, 0, 0, 15)}, 1};
            break;

        case MoveId::ForwardAir:
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 150)}, 1};
            c.keyframes[1] = AnimKeyframe{9, {bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 88), bk(BoneId::Spine, 0, 0, 0, 0, -15, -15)}, 2};
            c.keyframes[2] = AnimKeyframe{31, {bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 20)}, 1};
            break;

        case MoveId::BackAir:
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {bk(BoneId::HipL, 0, 0, 0, 0, 0, -25)}, 1};
            c.keyframes[1] = AnimKeyframe{7, {bk(BoneId::HipL, 0, 0, 0, 0, 0, -92), bk(BoneId::Spine, 0, 0, 0, 0, 0, -18)}, 2};
            c.keyframes[2] = AnimKeyframe{29, {bk(BoneId::HipL, 0, 0, 0, 0, 0, -10)}, 1};
            break;

        case MoveId::UpAir:
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {bk(BoneId::HipR, 0, 0, 0, 0, 0, 75)}, 1};
            c.keyframes[1] = AnimKeyframe{7, {bk(BoneId::HipR, 0, 0, 0, 0, 0, 155), bk(BoneId::Spine, 0, 0, 0, 0, 0, 20)}, 2};
            c.keyframes[2] = AnimKeyframe{27, {bk(BoneId::HipR, 0, 0, 0, 0, 0, 20)}, 1};
            break;

        case MoveId::DownAir:
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {bk(BoneId::HipR, 0, 0, 0, 0, 0, 45), bk(BoneId::KneeR, 0, 0, 0, 0, 0, -60)}, 2};
            c.keyframes[1] = AnimKeyframe{10, {bk(BoneId::HipR, 0, 0, 0, 0, 0, 10), bk(BoneId::KneeR, 0, 0, 0, 0, 0, -5), bk(BoneId::HipL, 0, 0, 0, 0, 0, -15)}, 3};
            c.keyframes[2] = AnimKeyframe{33, {bk(BoneId::HipR, 0, 0, 0, 0, 0, 10)}, 1};
            break;

        case MoveId::NeutralSpecial:
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, -25), bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, -25)}, 2};
            c.keyframes[1] = AnimKeyframe{12, {bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 90), bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 90)}, 2};
            c.keyframes[2] = AnimKeyframe{31, {bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 15)}, 1};
            break;

        case MoveId::UpSpecial:
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 40)}, 1};
            c.keyframes[1] = AnimKeyframe{6, {bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 175), bk(BoneId::HipL, 0, 0, 0, 0, 0, 45), bk(BoneId::KneeL, 0, 0, 0, 0, 0, -75)}, 3};
            c.keyframes[2] = AnimKeyframe{33, {bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 120)}, 1};
            break;

        case MoveId::DownSpecial:
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {bk(BoneId::Pelvis, 0, -15, 0, 0, 0, 0)}, 1};
            c.keyframes[1] = AnimKeyframe{6, {bk(BoneId::ShoulderL, 0, 0, 0, -85, 0, 0), bk(BoneId::ShoulderR, 0, 0, 0, 85, 0, 0), bk(BoneId::Chest, 0, 0, 0, 0, 90, 0)}, 3};
            c.keyframes[2] = AnimKeyframe{27, {bk(BoneId::Pelvis, 0, 0, 0, 0, 0, 0)}, 1};
            break;

        case MoveId::LedgeAttack:
        case MoveId::Grab:
        case MoveId::ForwardThrow:
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 30)}, 1};
            c.keyframes[1] = AnimKeyframe{7, {bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 92), bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 80)}, 2};
            c.keyframes[2] = AnimKeyframe{23, {bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 15)}, 1};
            break;

        case MoveId::BackThrow:
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 80)}, 1};
            c.keyframes[1] = AnimKeyframe{9, {bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, -90), bk(BoneId::Spine, 0, 0, 0, 0, 0, 20)}, 2};
            c.keyframes[2] = AnimKeyframe{21, {bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 0)}, 1};
            break;

        default:
            break;
    }
    return c;
}

[[nodiscard]] constexpr AnimClip clip_for_state(ActionState state, MoveId move) noexcept {
    if (state == ActionState::Attack || state == ActionState::Grab || state == ActionState::LedgeAttack) {
        return clip_for_move(move);
    }

    AnimClip c{};
    switch (state) {
        case ActionState::Walk:
            c.loop = 1;
            c.keyframe_count = 5;
            // Frame 0: Right stride plant / Left push-off (arms opposite legs, knees & elbows flexed)
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -4, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -6),
                bk(BoneId::Chest, 0, 0, 0, 0, -8, 0),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 28),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -14),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, -24),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -22),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 24),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 34),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, -20),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 24),
            }, 11};
            // Frame 8: Mid-stance (Left knee lifts forward, Right supports)
            c.keyframes[1] = AnimKeyframe{8, {
                bk(BoneId::Pelvis, 0, 1, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -5),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 4),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -8),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 18),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -44),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 4),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 26),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 4),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 32),
            }, 10};
            // Frame 16: Left stride plant / Right push-off
            c.keyframes[2] = AnimKeyframe{16, {
                bk(BoneId::Pelvis, 0, -4, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -6),
                bk(BoneId::Chest, 0, 0, 0, 0, 8, 0),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, -24),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -22),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 28),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -14),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, -20),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 24),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 24),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 34),
            }, 11};
            // Frame 24: Mid-stance (Right knee lifts forward, Left supports)
            c.keyframes[3] = AnimKeyframe{24, {
                bk(BoneId::Pelvis, 0, 1, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -5),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 18),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -44),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 4),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -8),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 4),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 32),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 4),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 26),
            }, 10};
            c.keyframes[4] = c.keyframes[0];
            c.keyframes[4].frame = 32;
            break;

        case ActionState::Run:
            c.loop = 1;
            c.keyframe_count = 5;
            // Frame 0: Right drive forward, Left trail tucked, athletic bent pumping elbows
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -9, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -20),
                bk(BoneId::Chest, 0, 0, 0, 0, -14, 0),
                bk(BoneId::Head, 0, 0, 0, 0, 10, 12),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 56),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -48),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, -42),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -56),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 46),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 88),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, -44),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 72),
            }, 12};
            // Frame 5: Airborne flight / Left knee high tuck
            c.keyframes[1] = AnimKeyframe{5, {
                bk(BoneId::Pelvis, 0, 4, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -18),
                bk(BoneId::Head, 0, 0, 0, 0, 0, 10),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 10),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -24),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 32),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -76),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 6),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 74),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 8),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 84),
            }, 11};
            // Frame 10: Left drive forward, Right trail tucked
            c.keyframes[2] = AnimKeyframe{10, {
                bk(BoneId::Pelvis, 0, -9, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -20),
                bk(BoneId::Chest, 0, 0, 0, 0, 14, 0),
                bk(BoneId::Head, 0, 0, 0, 0, -10, 12),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, -42),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -56),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 56),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -48),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, -44),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 72),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 46),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 88),
            }, 12};
            // Frame 15: Airborne flight / Right knee high tuck
            c.keyframes[3] = AnimKeyframe{15, {
                bk(BoneId::Pelvis, 0, 4, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -18),
                bk(BoneId::Head, 0, 0, 0, 0, 0, 10),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 32),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -76),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 10),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -24),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 8),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 84),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 6),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 74),
            }, 11};
            c.keyframes[4] = c.keyframes[0];
            c.keyframes[4].frame = 20;
            break;

        case ActionState::Crouch:
            c.keyframe_count = 1;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -45, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -25),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 55),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -95),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 55),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -95),
            }, 6};
            break;

        case ActionState::Jumpsquat:
        case ActionState::Landing:
            c.keyframe_count = 1;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -25, 0, 0, 0, 0),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 35),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -65),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 35),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -65),
            }, 5};
            break;

        case ActionState::Jump:
            c.keyframe_count = 1;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 48),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -78),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 12),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -35),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 115),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 42),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 115),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 42),
            }, 8};
            break;

        case ActionState::Fall:
            c.keyframe_count = 1;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 24),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -42),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, -10),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -28),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 132),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 32),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 132),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 32),
            }, 8};
            break;

        case ActionState::Shield:
            c.keyframe_count = 1;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -15, 0, 0, 0, 0),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 65),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 75),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 65),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 75),
            }, 5};
            break;

        case ActionState::ShieldBreak:
            c.loop = 1;
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -20, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -22),
                bk(BoneId::Head, 0, 0, 0, -25, 0, -15),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, -25),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, -25),
            }, 5};
            c.keyframes[1] = AnimKeyframe{20, {
                bk(BoneId::Pelvis, 0, -20, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -22),
                bk(BoneId::Head, 0, 0, 0, 25, 0, -15),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, -20),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, -20),
            }, 5};
            c.keyframes[2] = AnimKeyframe{40, {
                bk(BoneId::Pelvis, 0, -20, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -22),
                bk(BoneId::Head, 0, 0, 0, -25, 0, -15),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, -25),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, -25),
            }, 5};
            break;

        case ActionState::Hitlag:
        case ActionState::Hitstun:
        case ActionState::Grabbed:
            c.keyframe_count = 1;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Spine, 0, 0, 0, 0, 0, 28),
                bk(BoneId::Head, 0, 0, 0, 0, 0, 20),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 130),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 130),
            }, 4};
            break;

        case ActionState::LedgeHang:
            c.keyframe_count = 1;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -140, 0, 0, 0, 0),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 165),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 165),
            }, 3};
            break;

        case ActionState::LedgeClimb:
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -135, 0, 0, 0, 0),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 160),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 160),
            }, 3};
            c.keyframes[1] = AnimKeyframe{8, {
                bk(BoneId::Pelvis, 0, -55, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -25),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 65),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 65),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 55),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -85),
            }, 6};
            c.keyframes[2] = AnimKeyframe{16, {
                bk(BoneId::Pelvis, 0, 0, 0, 0, 0, 0),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 20),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 20),
            }, 3};
            break;

        case ActionState::LedgeDrop:
            c.keyframe_count = 1;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Spine, 0, 0, 0, 0, 0, 15),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 42),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -70),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 35),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -65),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 110),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 110),
            }, 7};
            break;

        case ActionState::Respawn:
            c.loop = 1;
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, 12, 0, 0, 0, 0),
                bk(BoneId::ShoulderL, 0, 0, 0, -25, 0, 35),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 65),
                bk(BoneId::ShoulderR, 0, 0, 0, 25, 0, 35),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 65),
                bk(BoneId::HipL, 0, 0, 0, -10, 0, 10),
                bk(BoneId::HipR, 0, 0, 0, 10, 0, -10),
            }, 7};
            c.keyframes[1] = AnimKeyframe{22, {
                bk(BoneId::Pelvis, 0, 20, 0, 0, 0, 0),
                bk(BoneId::ShoulderL, 0, 0, 0, -25, 0, 42),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 65),
                bk(BoneId::ShoulderR, 0, 0, 0, 25, 0, 42),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 65),
                bk(BoneId::HipL, 0, 0, 0, -10, 0, 10),
                bk(BoneId::HipR, 0, 0, 0, 10, 0, -10),
            }, 7};
            c.keyframes[2] = AnimKeyframe{44, {
                bk(BoneId::Pelvis, 0, 12, 0, 0, 0, 0),
                bk(BoneId::ShoulderL, 0, 0, 0, -25, 0, 35),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 65),
                bk(BoneId::ShoulderR, 0, 0, 0, 25, 0, 35),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 65),
                bk(BoneId::HipL, 0, 0, 0, -10, 0, 10),
                bk(BoneId::HipR, 0, 0, 0, 10, 0, -10),
            }, 7};
            break;

        case ActionState::GrabHold:
            c.keyframe_count = 1;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 82),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 82),
            }, 2};
            break;

        case ActionState::Roll:
        case ActionState::LedgeRoll:
            c.keyframe_count = 1;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -35, 0, 0, 0, -45),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -35),
            }, 2};
            break;

        default:
            c.loop = 1;
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -2, 0, 0, 0, 0),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 8),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -12),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, -6),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -8),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 14),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 24),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 14),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 24),
            }, 9};
            c.keyframes[1] = AnimKeyframe{30, {
                bk(BoneId::Pelvis, 0, -5, 0, 0, 0, 0),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 10),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -16),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, -6),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -12),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 20),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 30),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 20),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 30),
            }, 9};
            c.keyframes[2] = c.keyframes[0];
            c.keyframes[2].frame = 60;
            break;
    }
    return c;
}

}  // namespace detail

[[nodiscard]] constexpr SkeletonLocalPose sample_local_pose(
    CharacterId /*cid*/,
    ActionState state,
    MoveId move,
    uint16_t state_frame) noexcept {
    const AnimClip clip = detail::clip_for_state(state, move);
    return detail::eval_clip(clip, state_frame);
}

[[nodiscard]] constexpr SkeletonWorldPose sample_fighter_pose(
    const FighterState& fighter,
    const SimRules& rules) noexcept {
    const CharacterDef& def = rules.character(fighter.character_id);
    const MoveId move = static_cast<MoveId>(fighter.active_move_id);
    const SkeletonLocalPose local =
        sample_local_pose(fighter.character_id, fighter.action_state, move, fighter.state_frame);
    return evaluate_skeleton(
        Vec3{fighter.pos.x, fighter.pos.y, Fixed32::zero()},
        fighter.facing,
        def.rest_offsets,
        local);
}

[[nodiscard]] constexpr SkeletonWorldPose sample_fighter_pose(const FighterState& fighter) noexcept {
    return sample_fighter_pose(fighter, default_rules());
}

}  // namespace edgecase::sim

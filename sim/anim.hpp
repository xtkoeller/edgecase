#pragma once

#include "sim/anim_bank.hpp"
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

inline constexpr EaseCurve kEaseAnticipate{360, -320, 680, 120};
inline constexpr EaseCurve kEaseSnapOut{140, 1000, 280, 1060};
inline constexpr EaseCurve kEaseSmooth{420, 0, 580, 1000};
inline constexpr EaseCurve kEaseBreath{370, 0, 630, 1000};
inline constexpr uint16_t kIdleSlotPhaseStep = 17u;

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

[[nodiscard]] constexpr SkeletonLocalPose eval_clip(
    const AnimClip& clip,
    uint16_t state_frame,
    bool allow_loop = true) noexcept {
    if (clip.keyframe_count == 0u) {
        return SkeletonLocalPose{};
    }
    if (clip.keyframe_count == 1u) {
        return keyframe_to_pose(clip.keyframes[0]);
    }

    const uint16_t last_frame = clip.keyframes[clip.keyframe_count - 1u].frame;
    uint16_t f = state_frame;
    if (allow_loop && clip.loop != 0u && last_frame > 0u) {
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
            const Fixed32 eased_t = eval_ease_curve(t, k0.ease_out);
            return lerp_pose(keyframe_to_pose(k0), keyframe_to_pose(k1), eased_t);
        }
    }
    return keyframe_to_pose(clip.keyframes[clip.keyframe_count - 1u]);
}

[[nodiscard]] constexpr AnimClip clip_for_move(AnimStyle style, MoveId move) noexcept {
    AnimClip c{};

    // ---- Archetype signature flagship pose overrides ----
    if (style == AnimStyle::Rushdown && move == MoveId::ForwardAir) {
        // Striker: Driving Knee Strike (aerial coil -> driving knee forward, arms swept back!)
        c.keyframe_count = 4;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Spine, 0, 0, 0, 0, 0, 14),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 30),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -68),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, -10),
            bk(BoneId::KneeL, 0, 0, 0, 0, 0, -40),
            bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 48),
            bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 72),
            bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 48),
            bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 72),
        }, 9};
        c.keyframes[1] = AnimKeyframe{10, {
            bk(BoneId::Pelvis, 10, 0, 0, 0, 0, 0),
            bk(BoneId::Spine, 0, 0, 0, 0, -14, -24),
            bk(BoneId::Head, 0, 0, 0, 0, 10, 14),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 112),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -108),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, -44),
            bk(BoneId::KneeL, 0, 0, 0, 0, 0, -54),
            bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, -56),
            bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 62),
            bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, -52),
            bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 62),
        }, 11};
        c.keyframes[2] = c.keyframes[1];
        c.keyframes[2].frame = 15;
        c.keyframes[3] = AnimKeyframe{33, {
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 20),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -35),
            bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 40),
            bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 40),
        }, 4};
        return c;
    }

    if (style == AnimStyle::Rushdown && move == MoveId::DownAir) {
        // Striker: Two-Foot Stomp meteor!
        c.keyframe_count = 4;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Pelvis, 0, 10, 0, 0, 0, 0),
            bk(BoneId::Spine, 0, 0, 0, 0, 0, 14),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, 78),
            bk(BoneId::KneeL, 0, 0, 0, 0, 0, -112),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 78),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -112),
            bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 138),
            bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 48),
            bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 138),
            bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 48),
        }, 10};
        c.keyframes[1] = AnimKeyframe{10, {
            bk(BoneId::Pelvis, 0, -8, 0, 0, 0, 0),
            bk(BoneId::Spine, 0, 0, 0, 0, 0, -18),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, 10),
            bk(BoneId::KneeL, 0, 0, 0, 0, 0, -6),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 14),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -6),
            bk(BoneId::ShoulderL, 0, 0, 0, -25, 0, 152),
            bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 24),
            bk(BoneId::ShoulderR, 0, 0, 0, 25, 0, 152),
            bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 24),
        }, 10};
        c.keyframes[2] = c.keyframes[1];
        c.keyframes[2].frame = 17;
        c.keyframes[3] = AnimKeyframe{35, {
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 15),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -35),
        }, 2};
        return c;
    }

    if (style == AnimStyle::Heavy && move == MoveId::ForwardStrong) {
        // Titan: Two-Handed Giant Haymaker Slam!
        c.keyframe_count = 4;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Pelvis, -10, -14, 0, 0, 0, 0),
            bk(BoneId::Spine, 0, 0, 0, 0, 24, 24),
            bk(BoneId::Chest, 0, 0, 0, 0, 18, 0),
            bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 165),
            bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 82),
            bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 165),
            bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 82),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, 36),
            bk(BoneId::KneeL, 0, 0, 0, 0, 0, -48),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, -28),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -34),
        }, 11};
        c.keyframes[1] = AnimKeyframe{15, {
            bk(BoneId::Pelvis, 18, -16, 0, 0, 0, 0),
            bk(BoneId::Spine, 0, 0, 0, 0, -26, -30),
            bk(BoneId::Chest, 0, 0, 0, 0, -20, 0),
            bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 88),
            bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 18),
            bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 92),
            bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 14),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, 48),
            bk(BoneId::KneeL, 0, 0, 0, 0, 0, -56),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, -40),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -22),
        }, 11};
        c.keyframes[2] = c.keyframes[1];
        c.keyframes[2].frame = 20;
        c.keyframes[3] = AnimKeyframe{43, {
            bk(BoneId::Pelvis, 0, -4, 0, 0, 0, 0),
            bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 18),
            bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 26),
            bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 18),
            bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 26),
        }, 5};
        return c;
    }

    if (style == AnimStyle::Heavy && move == MoveId::UpSpecial) {
        // Titan: Spinning Lariat helicopter!
        c.keyframe_count = 5;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Chest, 0, 0, 0, 0, 0, 0),
            bk(BoneId::ShoulderL, 0, 0, 0, -88, 0, 0),
            bk(BoneId::ShoulderR, 0, 0, 0, 88, 0, 0),
            bk(BoneId::KneeL, 0, 0, 0, 0, 0, -35),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -35),
        }, 5};
        c.keyframes[1] = AnimKeyframe{8, {
            bk(BoneId::Chest, 0, 0, 0, 0, 150, 0),
            bk(BoneId::ShoulderL, 0, 0, 0, -90, 0, 0),
            bk(BoneId::ShoulderR, 0, 0, 0, 90, 0, 0),
            bk(BoneId::KneeL, 0, 0, 0, 0, 0, -45),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -45),
        }, 5};
        c.keyframes[2] = AnimKeyframe{16, {
            bk(BoneId::Chest, 0, 0, 0, 0, -60, 0),
            bk(BoneId::ShoulderL, 0, 0, 0, -90, 0, 0),
            bk(BoneId::ShoulderR, 0, 0, 0, 90, 0, 0),
        }, 3};
        c.keyframes[3] = AnimKeyframe{26, {
            bk(BoneId::Chest, 0, 0, 0, 0, 120, 0),
            bk(BoneId::ShoulderL, 0, 0, 0, -80, 0, 0),
            bk(BoneId::ShoulderR, 0, 0, 0, 80, 0, 0),
        }, 3};
        c.keyframes[4] = AnimKeyframe{39, {
            bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 35),
            bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 35),
        }, 2};
        return c;
    }

    if (style == AnimStyle::Spacie && move == MoveId::DownSpecial) {
        // Blitz: Low crouched Reflector pulse!
        c.keyframe_count = 3;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Pelvis, 0, -30, 0, 0, 0, 0),
            bk(BoneId::Spine, 0, 0, 0, 0, 0, -24),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, 48),
            bk(BoneId::KneeL, 0, 0, 0, 0, 0, -84),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 48),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -84),
            bk(BoneId::ShoulderL, 0, 0, 0, -30, 0, 62),
            bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 96),
            bk(BoneId::ShoulderR, 0, 0, 0, 30, 0, 62),
            bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 96),
        }, 10};
        c.keyframes[1] = c.keyframes[0];
        c.keyframes[1].frame = 6;
        c.keyframes[2] = AnimKeyframe{15, {
            bk(BoneId::Pelvis, 0, -8, 0, 0, 0, 0),
            bk(BoneId::KneeL, 0, 0, 0, 0, 0, -18),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -18),
        }, 3};
        return c;
    }

    if (style == AnimStyle::Floaty && move == MoveId::NeutralAir) {
        // Zephyr: Wide tucked aerial spin!
        c.keyframe_count = 4;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Spine, 0, 0, 0, 0, 0, -22),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 72),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -52),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, -55),
            bk(BoneId::KneeL, 0, 0, 0, 0, 0, -55),
            bk(BoneId::ShoulderL, 0, 0, 0, -55, 0, 95),
            bk(BoneId::ShoulderR, 0, 0, 0, 55, 0, 95),
        }, 7};
        c.keyframes[1] = AnimKeyframe{8, {
            bk(BoneId::Chest, 0, 0, 0, 0, 120, 0),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 88),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -18),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, -78),
            bk(BoneId::KneeL, 0, 0, 0, 0, 0, -24),
            bk(BoneId::ShoulderL, 0, 0, 0, -75, 0, 115),
            bk(BoneId::ShoulderR, 0, 0, 0, 75, 0, 115),
        }, 7};
        c.keyframes[2] = c.keyframes[1];
        c.keyframes[2].frame = 18;
        c.keyframes[3] = AnimKeyframe{29, {
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 15),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -30),
        }, 2, kEaseSmooth};
        return c;
    }

    // ---- Differentiated Directional Aerials across all 7 AnimStyle values ----
    if (style == AnimStyle::Rushdown && move == MoveId::NeutralAir) {
        // Striker: tight spinning midair bicycle tuck
        c.keyframe_count = 3;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Spine, 0, 0, 0, 0, -18, 18),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 82),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -98),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, 26),
            bk(BoneId::KneeL, 0, 0, 0, 0, 0, -76),
            bk(BoneId::ShoulderR, 0, 0, 0, 20, 0, -40),
            bk(BoneId::ShoulderL, 0, 0, 0, -24, 0, 62),
        }, 7};
        c.keyframes[1] = AnimKeyframe{5, {
            bk(BoneId::Spine, 0, 0, 0, 0, 22, 26),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 108),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -110),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, -28),
            bk(BoneId::KneeL, 0, 0, 0, 0, 0, -70),
            bk(BoneId::ShoulderR, 0, 0, 0, 32, 0, -54),
            bk(BoneId::ShoulderL, 0, 0, 0, -30, 0, 48),
        }, 7};
        c.keyframes[2] = AnimKeyframe{24, {
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 16),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -28),
        }, 2, kEaseSmooth};
        return c;
    }
    if (style == AnimStyle::Rushdown && move == MoveId::BackAir) {
        // Striker: snapping high reverse whip-kick
        c.keyframe_count = 3;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Spine, 0, 0, 0, 0, -34, -18),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, 36),
            bk(BoneId::KneeL, 0, 0, 0, 0, 0, -104),
            bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 56),
        }, 4};
        c.keyframes[1] = AnimKeyframe{5, {
            bk(BoneId::Spine, 0, 0, 0, 0, 42, -32),
            bk(BoneId::Head, 0, 0, 0, 0, -38, 12),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, -118),
            bk(BoneId::KneeL, 0, 0, 0, 0, 0, -4),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 62),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -96),
        }, 6};
        c.keyframes[2] = AnimKeyframe{26, {
            bk(BoneId::HipL, 0, 0, 0, 0, 0, -12),
            bk(BoneId::KneeL, 0, 0, 0, 0, 0, -28),
        }, 2, kEaseSmooth};
        return c;
    }
    if (style == AnimStyle::Rushdown && move == MoveId::UpAir) {
        // Striker: athletic snapping knee-flip skyward
        c.keyframe_count = 3;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Spine, 0, 0, 0, 0, 12, -24),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 68),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -112),
        }, 3};
        c.keyframes[1] = AnimKeyframe{5, {
            bk(BoneId::Spine, 0, 0, 0, 0, -18, 42),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 146),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -48),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, -38),
            bk(BoneId::KneeL, 0, 0, 0, 0, 0, -88),
        }, 5};
        c.keyframes[2] = AnimKeyframe{25, {
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 14),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -24),
        }, 2, kEaseSmooth};
        return c;
    }

    if (style == AnimStyle::Spacie && move == MoveId::NeutralAir) {
        // Blitz: crisp low-profile straight horizontal side-kick
        c.keyframe_count = 3;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Spine, 0, 0, 0, 0, -12, 8),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 48),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -86),
        }, 3};
        c.keyframes[1] = AnimKeyframe{4, {
            bk(BoneId::Spine, 0, 0, 0, 0, -28, 34),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 98),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -2),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, -46),
            bk(BoneId::KneeL, 0, 0, 0, 0, 0, -98),
            bk(BoneId::ShoulderR, 0, 0, 0, 36, 0, 18),
            bk(BoneId::ShoulderL, 0, 0, 0, -36, 0, -42),
        }, 7};
        c.keyframes[2] = AnimKeyframe{25, {
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 14),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -26),
        }, 2, kEaseSmooth};
        return c;
    }
    if (style == AnimStyle::Spacie && move == MoveId::ForwardAir) {
        // Blitz: rapid twin-claw forward slash lunge
        c.keyframe_count = 3;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Spine, 0, 0, 0, 0, 28, 12),
            bk(BoneId::ShoulderR, 0, 0, 0, 22, 0, 142),
            bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 88),
        }, 3};
        c.keyframes[1] = AnimKeyframe{6, {
            bk(BoneId::Spine, 0, 0, 0, 0, -32, -28),
            bk(BoneId::ShoulderR, 0, 0, 0, 18, 0, 74),
            bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 14),
            bk(BoneId::ShoulderL, 0, 0, 0, -18, 0, 92),
            bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 22),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, -30),
        }, 6};
        c.keyframes[2] = AnimKeyframe{27, {
            bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 20),
            bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 20),
        }, 2, kEaseSmooth};
        return c;
    }
    if (style == AnimStyle::Spacie && move == MoveId::BackAir) {
        // Blitz: snappy jet-propelled straight rear kick
        c.keyframe_count = 3;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Spine, 0, 0, 0, 0, -18, -22),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, 18),
            bk(BoneId::KneeL, 0, 0, 0, 0, 0, -96),
        }, 3};
        c.keyframes[1] = AnimKeyframe{4, {
            bk(BoneId::Spine, 0, 0, 0, 0, 32, -38),
            bk(BoneId::Head, 0, 0, 0, 0, -28, 16),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, -108),
            bk(BoneId::KneeL, 0, 0, 0, 0, 0, -2),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 52),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -104),
        }, 6};
        c.keyframes[2] = AnimKeyframe{25, {
            bk(BoneId::HipL, 0, 0, 0, 0, 0, -8),
            bk(BoneId::KneeL, 0, 0, 0, 0, 0, -22),
        }, 2, kEaseSmooth};
        return c;
    }
    if (style == AnimStyle::Spacie && move == MoveId::UpAir) {
        // Blitz: twin-scissor upward somersault snap
        c.keyframe_count = 3;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Spine, 0, 0, 0, 0, -12, -20),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 90),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, 74),
        }, 3};
        c.keyframes[1] = AnimKeyframe{6, {
            bk(BoneId::Spine, 0, 0, 0, 0, -18, 36),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 170),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -6),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, 134),
            bk(BoneId::KneeL, 0, 0, 0, 0, 0, -24),
        }, 5};
        c.keyframes[2] = AnimKeyframe{26, {
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 16),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, 10),
        }, 2, kEaseSmooth};
        return c;
    }
    if (style == AnimStyle::Spacie && move == MoveId::DownAir) {
        // Blitz: rapid drill-heel corkscrew downward
        c.keyframe_count = 3;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Spine, 0, 0, 0, 0, 48, 8),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 42),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -64),
        }, 3};
        c.keyframes[1] = AnimKeyframe{6, {
            bk(BoneId::Spine, 0, 0, 0, 0, -68, -14),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, -8),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -18),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, 32),
            bk(BoneId::KneeL, 0, 0, 0, 0, 0, -88),
        }, 5};
        c.keyframes[2] = AnimKeyframe{29, {
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 10),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -20),
        }, 2, kEaseSmooth};
        return c;
    }

    if (style == AnimStyle::Floaty && move == MoveId::ForwardAir) {
        // Zephyr: buoyant sweeping star-kick forward
        c.keyframe_count = 3;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Spine, 0, 0, 0, -12, -16, 10),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 44),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -62),
            bk(BoneId::ShoulderL, 0, 0, 0, -48, 0, 74),
            bk(BoneId::ShoulderR, 0, 0, 0, 48, 0, 74),
        }, 5};
        c.keyframes[1] = AnimKeyframe{6, {
            bk(BoneId::Spine, 0, 0, 0, 12, -26, -16),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 78),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -4),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, -42),
            bk(BoneId::ShoulderL, 0, 0, 0, -62, 0, 96),
            bk(BoneId::ShoulderR, 0, 0, 0, 62, 0, 96),
        }, 6};
        c.keyframes[2] = AnimKeyframe{28, {
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 12),
        }, 1, kEaseSmooth};
        return c;
    }
    if (style == AnimStyle::Floaty && move == MoveId::BackAir) {
        // Zephyr: buoyant arched reverse drop-kick
        c.keyframe_count = 3;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Spine, 0, 0, 0, 0, -28, -8),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, 32),
            bk(BoneId::ShoulderL, 0, 0, 0, -52, 0, 88),
        }, 3};
        c.keyframes[1] = AnimKeyframe{6, {
            bk(BoneId::Spine, 0, 0, 0, 0, 36, -18),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, -82),
            bk(BoneId::KneeL, 0, 0, 0, 0, 0, -6),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 34),
            bk(BoneId::ShoulderR, 0, 0, 0, 52, 0, 84),
        }, 5};
        c.keyframes[2] = AnimKeyframe{27, {
            bk(BoneId::HipL, 0, 0, 0, 0, 0, -10),
        }, 1, kEaseSmooth};
        return c;
    }
    if (style == AnimStyle::Floaty && move == MoveId::UpAir) {
        // Zephyr: joyous overhead rainbow crescent kick
        c.keyframe_count = 3;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Spine, 0, 0, 0, 16, 0, -18),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 62),
        }, 2};
        c.keyframes[1] = AnimKeyframe{6, {
            bk(BoneId::Spine, 0, 0, 0, -18, 0, 22),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 164),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -8),
            bk(BoneId::ShoulderL, 0, 0, 0, -68, 0, 108),
            bk(BoneId::ShoulderR, 0, 0, 0, 68, 0, 108),
        }, 5};
        c.keyframes[2] = AnimKeyframe{25, {
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 12),
        }, 1, kEaseSmooth};
        return c;
    }
    if (style == AnimStyle::Floaty && move == MoveId::DownAir) {
        // Zephyr: fluttering multi-tap downward pike
        c.keyframe_count = 3;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Spine, 0, 0, 0, 0, 0, 18),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 48),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, 48),
        }, 3};
        c.keyframes[1] = AnimKeyframe{7, {
            bk(BoneId::Spine, 0, 0, 0, 0, 14, -22),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, -14),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -12),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, -18),
            bk(BoneId::ShoulderL, 0, 0, 0, -72, 0, 132),
            bk(BoneId::ShoulderR, 0, 0, 0, 72, 0, 132),
        }, 6};
        c.keyframes[2] = AnimKeyframe{33, {
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 10),
        }, 1, kEaseSmooth};
        return c;
    }

    if (style == AnimStyle::Heavy && move == MoveId::NeutralAir) {
        // Titan: wide-armed brute belly-slam spin
        c.keyframe_count = 3;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Spine, 0, 0, 0, 0, -42, -16),
            bk(BoneId::ShoulderL, 0, 0, 0, -48, 0, 92),
            bk(BoneId::ShoulderR, 0, 0, 0, 48, 0, 92),
        }, 3};
        c.keyframes[1] = AnimKeyframe{6, {
            bk(BoneId::Spine, 0, 0, 0, 0, 48, 12),
            bk(BoneId::ShoulderL, 0, 0, 0, -68, 0, 118),
            bk(BoneId::ShoulderR, 0, 0, 0, 68, 0, 118),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 62),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, -48),
        }, 5};
        c.keyframes[2] = AnimKeyframe{29, {
            bk(BoneId::Spine, 0, 0, 0, 0, 0, 0),
        }, 1, kEaseSmooth};
        return c;
    }
    if (style == AnimStyle::Heavy && move == MoveId::ForwardAir) {
        // Titan: massive two-hand overhead meteor club smash
        c.keyframe_count = 3;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Spine, 0, 0, 0, 0, 26, 28),
            bk(BoneId::ShoulderR, 0, 0, 0, 18, 0, 174),
            bk(BoneId::ShoulderL, 0, 0, 0, -18, 0, 174),
        }, 3};
        c.keyframes[1] = AnimKeyframe{9, {
            bk(BoneId::Spine, 0, 0, 0, 0, -34, -38),
            bk(BoneId::ShoulderR, 0, 0, 0, 14, 0, 56),
            bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 18),
            bk(BoneId::ShoulderL, 0, 0, 0, -14, 0, 56),
            bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 18),
        }, 5};
        c.keyframes[2] = AnimKeyframe{32, {
            bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 24),
            bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 24),
        }, 2, kEaseSmooth};
        return c;
    }
    if (style == AnimStyle::Heavy && move == MoveId::BackAir) {
        // Titan: hulking reverse dropkick heave
        c.keyframe_count = 3;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Spine, 0, 0, 0, 0, -38, -28),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, 38),
        }, 2};
        c.keyframes[1] = AnimKeyframe{7, {
            bk(BoneId::Spine, 0, 0, 0, 0, 44, -42),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, -124),
            bk(BoneId::KneeL, 0, 0, 0, 0, 0, -6),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 38),
            bk(BoneId::ShoulderR, 0, 0, 0, 38, 0, 62),
        }, 5};
        c.keyframes[2] = AnimKeyframe{29, {
            bk(BoneId::HipL, 0, 0, 0, 0, 0, -10),
        }, 1, kEaseSmooth};
        return c;
    }
    if (style == AnimStyle::Heavy && move == MoveId::UpAir) {
        // Titan: ferocious overhead headbutt arch
        c.keyframe_count = 3;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Spine, 0, 0, 0, 0, 0, -34),
            bk(BoneId::Head, 0, 0, 0, 0, 0, -28),
            bk(BoneId::ShoulderL, 0, 0, 0, -24, 0, -36),
            bk(BoneId::ShoulderR, 0, 0, 0, 24, 0, -36),
        }, 4};
        c.keyframes[1] = AnimKeyframe{6, {
            bk(BoneId::Spine, 0, 0, 0, 0, 0, 48),
            bk(BoneId::Head, 0, 0, 0, 0, 0, 32),
            bk(BoneId::ShoulderL, 0, 0, 0, -34, 0, 128),
            bk(BoneId::ShoulderR, 0, 0, 0, 34, 0, 128),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 44),
        }, 5};
        c.keyframes[2] = AnimKeyframe{27, {
            bk(BoneId::Spine, 0, 0, 0, 0, 0, 0),
        }, 1, kEaseSmooth};
        return c;
    }
    if (style == AnimStyle::Heavy && move == MoveId::DownAir) {
        // Titan: colossal dual-boot anvil stomp
        c.keyframe_count = 3;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Spine, 0, 0, 0, 0, 0, 24),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 82),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -118),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, 76),
            bk(BoneId::KneeL, 0, 0, 0, 0, 0, -112),
        }, 5};
        c.keyframes[1] = AnimKeyframe{9, {
            bk(BoneId::Spine, 0, 0, 0, 0, 0, -28),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 2),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -4),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, 4),
            bk(BoneId::KneeL, 0, 0, 0, 0, 0, -4),
            bk(BoneId::ShoulderR, 0, 0, 0, 42, 0, 152),
            bk(BoneId::ShoulderL, 0, 0, 0, -42, 0, 152),
        }, 7};
        c.keyframes[2] = AnimKeyframe{33, {
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -18),
        }, 1, kEaseSmooth};
        return c;
    }

    if (style == AnimStyle::Siege && move == MoveId::NeutralAir) {
        // Quake: armored horizontal bastion brace kick
        c.keyframe_count = 3;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Spine, 0, 0, 0, 14, -22, 10),
            bk(BoneId::ShoulderL, 0, 0, 0, -36, 0, 64),
            bk(BoneId::ShoulderR, 0, 0, 0, 36, 0, 64),
        }, 3};
        c.keyframes[1] = AnimKeyframe{6, {
            bk(BoneId::Spine, 0, 0, 0, -14, 24, 16),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 84),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -14),
            bk(BoneId::ShoulderL, 0, 0, 0, -44, 0, 88),
            bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 92),
            bk(BoneId::ShoulderR, 0, 0, 0, 44, 0, 88),
        }, 6};
        c.keyframes[2] = AnimKeyframe{29, {
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 12),
        }, 1, kEaseSmooth};
        return c;
    }
    if (style == AnimStyle::Siege && move == MoveId::ForwardAir) {
        // Quake: fortified shield-forearm battering ram
        c.keyframe_count = 3;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Spine, 0, 0, 0, 0, 38, 8),
            bk(BoneId::ShoulderR, 0, 0, 0, 28, 0, 112),
            bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 108),
        }, 3};
        c.keyframes[1] = AnimKeyframe{8, {
            bk(BoneId::Spine, 0, 0, 0, 0, -42, -18),
            bk(BoneId::ShoulderR, 0, 0, 0, 22, 0, 82),
            bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 72),
            bk(BoneId::ShoulderL, 0, 0, 0, -28, 0, 66),
            bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 88),
        }, 5};
        c.keyframes[2] = AnimKeyframe{31, {
            bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 28),
        }, 1, kEaseSmooth};
        return c;
    }
    if (style == AnimStyle::Siege && move == MoveId::BackAir) {
        // Quake: ironclad reverse shoulder-and-heel check
        c.keyframe_count = 3;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Spine, 0, 0, 0, 0, -48, -12),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, 22),
        }, 2};
        c.keyframes[1] = AnimKeyframe{6, {
            bk(BoneId::Spine, 0, 0, 0, 0, 56, -24),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, -90),
            bk(BoneId::KneeL, 0, 0, 0, 0, 0, -14),
            bk(BoneId::ShoulderL, 0, 0, 0, -40, 0, 78),
            bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 96),
        }, 5};
        c.keyframes[2] = AnimKeyframe{29, {
            bk(BoneId::HipL, 0, 0, 0, 0, 0, -10),
        }, 1, kEaseSmooth};
        return c;
    }
    if (style == AnimStyle::Siege && move == MoveId::UpAir) {
        // Quake: overhead steel-gauntlet vault punch
        c.keyframe_count = 3;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Spine, 0, 0, 0, 0, 14, -18),
            bk(BoneId::ShoulderR, 0, 0, 0, 12, 0, 32),
            bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 118),
        }, 3};
        c.keyframes[1] = AnimKeyframe{6, {
            bk(BoneId::Spine, 0, 0, 0, 0, -18, 22),
            bk(BoneId::ShoulderR, 0, 0, 0, 12, 0, 168),
            bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 10),
            bk(BoneId::ShoulderL, 0, 0, 0, -16, 0, 152),
            bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 26),
        }, 5};
        c.keyframes[2] = AnimKeyframe{27, {
            bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 28),
        }, 1, kEaseSmooth};
        return c;
    }
    if (style == AnimStyle::Siege && move == MoveId::DownAir) {
        // Quake: seismic braced pile-driver knee drop
        c.keyframe_count = 3;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Spine, 0, 0, 0, 0, 0, 20),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 56),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -108),
        }, 3};
        c.keyframes[1] = AnimKeyframe{9, {
            bk(BoneId::Spine, 0, 0, 0, 0, 0, -34),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, -24),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -12),
            bk(BoneId::ShoulderR, 0, 0, 0, 32, 0, 48),
            bk(BoneId::ShoulderL, 0, 0, 0, -32, 0, 48),
        }, 5};
        c.keyframes[2] = AnimKeyframe{33, {
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 10),
        }, 1, kEaseSmooth};
        return c;
    }

    if (style == AnimStyle::Psychic && move == MoveId::NeutralAir) {
        // Esper: levitating radial psi-pulse cross-arm spin
        c.keyframe_count = 3;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Spine, 0, 0, 0, 10, -26, -6),
            bk(BoneId::ShoulderR, 0, 0, 0, 42, 0, 104),
            bk(BoneId::ShoulderL, 0, 0, 0, -42, 0, 104),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 34),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -56),
        }, 5};
        c.keyframes[1] = AnimKeyframe{5, {
            bk(BoneId::Spine, 0, 0, 0, -10, 34, 8),
            bk(BoneId::ShoulderR, 0, 0, 0, 74, 0, 132),
            bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 24),
            bk(BoneId::ShoulderL, 0, 0, 0, -74, 0, 132),
            bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 24),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, -22),
        }, 6};
        c.keyframes[2] = AnimKeyframe{28, {
            bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 22),
            bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 22),
        }, 2, kEaseSmooth};
        return c;
    }
    if (style == AnimStyle::Psychic && move == MoveId::ForwardAir) {
        // Esper: psychic-palm forward thrust kick
        c.keyframe_count = 3;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Spine, 0, 0, 0, 0, 16, 16),
            bk(BoneId::ShoulderR, 0, 0, 0, 12, 0, 48),
            bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 96),
        }, 3};
        c.keyframes[1] = AnimKeyframe{7, {
            bk(BoneId::Spine, 0, 0, 0, 0, -16, -24),
            bk(BoneId::ShoulderR, 0, 0, 0, 8, 0, 94),
            bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 4),
            bk(BoneId::ShoulderL, 0, 0, 0, -34, 0, -24),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 66),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -24),
        }, 6};
        c.keyframes[2] = AnimKeyframe{30, {
            bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 18),
        }, 1, kEaseSmooth};
        return c;
    }
    if (style == AnimStyle::Psychic && move == MoveId::BackAir) {
        // Esper: coiled telekinetic back-dropkick flare
        c.keyframe_count = 3;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Spine, 0, 0, 0, 0, -20, -14),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, 42),
            bk(BoneId::ShoulderL, 0, 0, 0, -48, 0, 66),
        }, 3};
        c.keyframes[1] = AnimKeyframe{6, {
            bk(BoneId::Spine, 0, 0, 0, 0, 20, -26),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, -96),
            bk(BoneId::KneeL, 0, 0, 0, 0, 0, -10),
            bk(BoneId::ShoulderL, 0, 0, 0, -64, 0, 118),
            bk(BoneId::ShoulderR, 0, 0, 0, 32, 0, -22),
        }, 5};
        c.keyframes[2] = AnimKeyframe{28, {
            bk(BoneId::HipL, 0, 0, 0, 0, 0, -10),
        }, 1, kEaseSmooth};
        return c;
    }
    if (style == AnimStyle::Psychic && move == MoveId::UpAir) {
        // Esper: psychic crown arc blast overhead
        c.keyframe_count = 3;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Spine, 0, 0, 0, 0, 0, -26),
            bk(BoneId::Head, 0, 0, 0, 0, 0, -22),
            bk(BoneId::ShoulderR, 0, 0, 0, 30, 0, 128),
            bk(BoneId::ShoulderL, 0, 0, 0, -30, 0, 128),
        }, 4};
        c.keyframes[1] = AnimKeyframe{5, {
            bk(BoneId::Spine, 0, 0, 0, 0, 0, 38),
            bk(BoneId::Head, 0, 0, 0, 0, 0, 24),
            bk(BoneId::ShoulderR, 0, 0, 0, 22, 0, 178),
            bk(BoneId::ShoulderL, 0, 0, 0, -22, 0, 178),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -48),
        }, 5};
        c.keyframes[2] = AnimKeyframe{26, {
            bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 20),
            bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 20),
        }, 2, kEaseSmooth};
        return c;
    }
    if (style == AnimStyle::Psychic && move == MoveId::DownAir) {
        // Esper: descending psi-comet heel spike
        c.keyframe_count = 3;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Spine, 0, 0, 0, 0, 12, 16),
            bk(BoneId::ShoulderR, 0, 0, 0, 56, 0, 164),
            bk(BoneId::ShoulderL, 0, 0, 0, -56, 0, 164),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 74),
        }, 4};
        c.keyframes[1] = AnimKeyframe{8, {
            bk(BoneId::Spine, 0, 0, 0, 0, -22, -18),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, -18),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -6),
            bk(BoneId::ShoulderR, 0, 0, 0, 68, 0, 146),
            bk(BoneId::ShoulderL, 0, 0, 0, -68, 0, 146),
        }, 5};
        c.keyframes[2] = AnimKeyframe{32, {
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 12),
        }, 1, kEaseSmooth};
        return c;
    }

    // ---- AnimStyle::Architect (Civic) signature aerials & strongs ----
    if (style == AnimStyle::Architect && move == MoveId::NeutralAir) {
        // Mischievous 360-deg rapid spin poke
        c.keyframe_count = 3;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Spine, 0, 0, 0, 12, -24, 14),
            bk(BoneId::ShoulderR, 0, 0, 0, 48, 0, 96),
            bk(BoneId::ShoulderL, 0, 0, 0, -48, 0, 96),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 52),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -74),
        }, 5};
        c.keyframes[1] = AnimKeyframe{5, {
            bk(BoneId::Spine, 0, 0, 0, -12, 160, 18),
            bk(BoneId::ShoulderR, 0, 0, 0, 82, 0, 114),
            bk(BoneId::ShoulderL, 0, 0, 0, -82, 0, 114),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, 44),
            bk(BoneId::KneeL, 0, 0, 0, 0, 0, -68),
        }, 5};
        c.keyframes[2] = AnimKeyframe{24, {
            bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 20),
            bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 20),
        }, 2, kEaseSmooth};
        return c;
    }
    if (style == AnimStyle::Architect && move == MoveId::ForwardAir) {
        // Holo-Slingshot draw forward
        c.keyframe_count = 4;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Spine, 0, 0, 0, 0, -18, 8),
            bk(BoneId::ShoulderR, 0, 0, 0, 10, 0, 88),
            bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 14),
            bk(BoneId::ShoulderL, 0, 0, 0, -14, 0, 74),
            bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 92),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 26),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -48),
        }, 7, kEaseAnticipate};
        c.keyframes[1] = AnimKeyframe{8, {
            bk(BoneId::Spine, 0, 0, 0, 0, -12, -8),
            bk(BoneId::ShoulderR, 0, 0, 0, 8, 0, 94),
            bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 6),
            bk(BoneId::ShoulderL, 0, 0, 0, -24, 0, 28),
            bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 118),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 32),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -56),
        }, 7, kEaseSnapOut};
        c.keyframes[2] = c.keyframes[1];
        c.keyframes[2].frame = 14;
        c.keyframes[3] = AnimKeyframe{29, {
            bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 22),
            bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 22),
        }, 2, kEaseSmooth};
        return c;
    }
    if (style == AnimStyle::Architect && move == MoveId::BackAir) {
        // Holo-Slingshot draw backward
        c.keyframe_count = 4;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Spine, 0, 0, 0, 0, 28, -8),
            bk(BoneId::Head, 0, 0, 0, 0, -34, 4),
            bk(BoneId::ShoulderL, 0, 0, 0, -12, 0, -86),
            bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 18),
            bk(BoneId::ShoulderR, 0, 0, 0, 14, 0, -54),
            bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 98),
        }, 6, kEaseAnticipate};
        c.keyframes[1] = AnimKeyframe{8, {
            bk(BoneId::Spine, 0, 0, 0, 0, 38, -14),
            bk(BoneId::Head, 0, 0, 0, 0, -44, 6),
            bk(BoneId::ShoulderL, 0, 0, 0, -8, 0, -94),
            bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 6),
            bk(BoneId::ShoulderR, 0, 0, 0, 22, 0, -24),
            bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 118),
        }, 6, kEaseSnapOut};
        c.keyframes[2] = c.keyframes[1];
        c.keyframes[2].frame = 14;
        c.keyframes[3] = AnimKeyframe{29, {
            bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 20),
            bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 20),
        }, 2, kEaseSmooth};
        return c;
    }
    if (style == AnimStyle::Architect && move == MoveId::UpAir) {
        // Data-Pod overhead arc
        c.keyframe_count = 3;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Spine, 0, 0, 0, 0, 0, -22),
            bk(BoneId::ShoulderR, 0, 0, 0, 24, 0, 124),
            bk(BoneId::ShoulderL, 0, 0, 0, -24, 0, 118),
        }, 3};
        c.keyframes[1] = AnimKeyframe{5, {
            bk(BoneId::Spine, 0, 0, 0, 0, 0, 32),
            bk(BoneId::Head, 0, 0, 0, 0, 0, 18),
            bk(BoneId::ShoulderR, 0, 0, 0, 18, 0, 174),
            bk(BoneId::ShoulderL, 0, 0, 0, -18, 0, 168),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -52),
        }, 5};
        c.keyframes[2] = AnimKeyframe{24, {
            bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 24),
            bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 24),
        }, 2, kEaseSmooth};
        return c;
    }
    if (style == AnimStyle::Architect && move == MoveId::DownAir) {
        // Data-Pod downward meteor spike
        c.keyframe_count = 3;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Spine, 0, 0, 0, 0, 0, 18),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 62),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -104),
            bk(BoneId::ShoulderR, 0, 0, 0, 38, 0, 152),
            bk(BoneId::ShoulderL, 0, 0, 0, -38, 0, 152),
        }, 5};
        c.keyframes[1] = AnimKeyframe{9, {
            bk(BoneId::Spine, 0, 0, 0, 0, 0, -24),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, -12),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -8),
            bk(BoneId::ShoulderR, 0, 0, 0, 56, 0, 138),
            bk(BoneId::ShoulderL, 0, 0, 0, -56, 0, 138),
        }, 5};
        c.keyframes[2] = AnimKeyframe{32, {
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 14),
        }, 1, kEaseSmooth};
        return c;
    }
    if (style == AnimStyle::Architect && move == MoveId::ForwardStrong) {
        // Gravity Bowling Core two-hand heave forward
        c.keyframe_count = 4;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Pelvis, -6, -16, 0, 0, 0, 0),
            bk(BoneId::Spine, 0, 0, 0, 0, 0, 18),
            bk(BoneId::ShoulderL, 0, 0, 0, -16, 0, 128),
            bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 64),
            bk(BoneId::ShoulderR, 0, 0, 0, 16, 0, 128),
            bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 64),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, 34),
            bk(BoneId::KneeL, 0, 0, 0, 0, 0, -52),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, -28),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -34),
        }, 10, kEaseAnticipate};
        c.keyframes[1] = AnimKeyframe{16, {
            bk(BoneId::Pelvis, 10, -20, 0, 0, 0, 0),
            bk(BoneId::Spine, 0, 0, 0, 0, 0, -38),
            bk(BoneId::ShoulderL, 0, 0, 0, -12, 0, 34),
            bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 18),
            bk(BoneId::ShoulderR, 0, 0, 0, 12, 0, 34),
            bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 18),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, 46),
            bk(BoneId::KneeL, 0, 0, 0, 0, 0, -58),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, -34),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -26),
        }, 10, kEaseSnapOut};
        c.keyframes[2] = c.keyframes[1];
        c.keyframes[2].frame = 24;
        c.keyframes[3] = AnimKeyframe{43, {
            bk(BoneId::Pelvis, 0, -4, 0, 0, 0, 0),
            bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 22),
            bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 22),
        }, 3, kEaseSmooth};
        return c;
    }
    if (style == AnimStyle::Architect && move == MoveId::DownStrong) {
        // Dual-sided Excavator Shovel scoop
        c.keyframe_count = 4;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Pelvis, 0, -24, 0, 0, 0, 0),
            bk(BoneId::Spine, 0, 0, 0, 0, 0, -18),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, 48),
            bk(BoneId::KneeL, 0, 0, 0, 0, 0, -78),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, -40),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -68),
            bk(BoneId::ShoulderR, 0, 0, 0, 14, 0, 32),
            bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 42),
            bk(BoneId::ShoulderL, 0, 0, 0, -14, 0, -32),
            bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 42),
        }, 10, kEaseAnticipate};
        c.keyframes[1] = AnimKeyframe{8, {
            bk(BoneId::Pelvis, 0, -12, 0, 0, 0, 0),
            bk(BoneId::Spine, 0, 0, 0, 0, 0, 14),
            bk(BoneId::ShoulderR, 0, 0, 0, 22, 0, 118),
            bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 14),
            bk(BoneId::ShoulderL, 0, 0, 0, -22, 0, -118),
            bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 14),
        }, 6, kEaseSnapOut};
        c.keyframes[2] = c.keyframes[1];
        c.keyframes[2].frame = 14;
        c.keyframes[3] = AnimKeyframe{37, {
            bk(BoneId::Pelvis, 0, -4, 0, 0, 0, 0),
            bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 24),
            bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 24),
        }, 3, kEaseSmooth};
        return c;
    }

    // ---- AnimStyle::FluxHydro (Fluxo Form 0): wrist-blade speedster slashes ----
    if (style == AnimStyle::FluxHydro && move == MoveId::NeutralAir) {
        c.keyframe_count = 3;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Spine, 0, 0, 0, 0, -28, -14),
            bk(BoneId::ShoulderR, 0, 0, 0, 56, 0, 108),
            bk(BoneId::ShoulderL, 0, 0, 0, -56, 0, -72),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 48),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -82),
        }, 5, kEaseAnticipate};
        c.keyframes[1] = AnimKeyframe{5, {
            bk(BoneId::Spine, 0, 0, 0, 0, 180, -10),
            bk(BoneId::ShoulderR, 0, 0, 0, 88, 0, 96),
            bk(BoneId::ShoulderL, 0, 0, 0, -88, 0, 96),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, 44),
            bk(BoneId::KneeL, 0, 0, 0, 0, 0, -76),
        }, 5, kEaseSnapOut};
        c.keyframes[2] = AnimKeyframe{21, {
            bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 20),
            bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 20),
        }, 2, kEaseSmooth};
        return c;
    }
    if (style == AnimStyle::FluxHydro && move == MoveId::ForwardAir) {
        c.keyframe_count = 3;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Spine, 0, 0, 0, 0, -32, -16),
            bk(BoneId::ShoulderR, 0, 0, 0, 22, 0, 132),
            bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 22),
            bk(BoneId::ShoulderL, 0, 0, 0, -24, 0, -36),
        }, 4, kEaseAnticipate};
        c.keyframes[1] = AnimKeyframe{5, {
            bk(BoneId::Spine, 0, 0, 0, 0, 34, -22),
            bk(BoneId::ShoulderR, 0, 0, 0, 16, 0, 38),
            bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 8),
            bk(BoneId::ShoulderL, 0, 0, 0, -30, 0, -52),
        }, 4, kEaseSnapOut};
        c.keyframes[2] = AnimKeyframe{23, {
            bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 22),
        }, 1, kEaseSmooth};
        return c;
    }
    if (style == AnimStyle::FluxHydro && move == MoveId::ForwardStrong) {
        // Crossed twin wrist-blade lunge slash
        c.keyframe_count = 3;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Pelvis, -6, -12, 0, 0, 0, 0),
            bk(BoneId::Spine, 0, 0, 0, 0, -34, -18),
            bk(BoneId::ShoulderR, 0, 0, 0, 34, 0, 128),
            bk(BoneId::ShoulderL, 0, 0, 0, -34, 0, 118),
        }, 4, kEaseAnticipate};
        c.keyframes[1] = AnimKeyframe{8, {
            bk(BoneId::Pelvis, 14, -10, 0, 0, 0, 0),
            bk(BoneId::Spine, 0, 0, 0, 0, 26, -34),
            bk(BoneId::ShoulderR, 0, 0, 0, 14, 0, 82),
            bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 6),
            bk(BoneId::ShoulderL, 0, 0, 0, -28, 0, -48),
        }, 5, kEaseSnapOut};
        c.keyframes[2] = AnimKeyframe{33, {
            bk(BoneId::Pelvis, 0, -2, 0, 0, 0, 0),
            bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 20),
        }, 2, kEaseSmooth};
        return c;
    }

    // ---- AnimStyle::FluxBio (Fluxo Form 1): wide plasma-whip swings ----
    if (style == AnimStyle::FluxBio && move == MoveId::Grab) {
        c.keyframe_count = 3;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Spine, 0, 0, 0, 0, -30, 8),
            bk(BoneId::ShoulderR, 0, 0, 0, 18, 0, 142),
            bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 34),
        }, 3, kEaseAnticipate};
        c.keyframes[1] = AnimKeyframe{9, {
            bk(BoneId::Pelvis, 8, -4, 0, 0, 0, 0),
            bk(BoneId::Spine, 0, 0, 0, 0, 28, -24),
            bk(BoneId::ShoulderR, 0, 0, 0, 6, 0, 92),
            bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 4),
            bk(BoneId::ShoulderL, 0, 0, 0, -22, 0, -36),
        }, 5, kEaseSnapOut};
        c.keyframes[2] = AnimKeyframe{29, {
            bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 20),
        }, 1, kEaseSmooth};
        return c;
    }
    if (style == AnimStyle::FluxBio && (move == MoveId::ForwardTilt || move == MoveId::ForwardStrong)) {
        const uint16_t hit_f = (move == MoveId::ForwardStrong) ? 12u : 6u;
        const uint16_t end_f = (move == MoveId::ForwardStrong) ? 39u : 23u;
        c.keyframe_count = 3;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Pelvis, -4, -6, 0, 0, 0, 0),
            bk(BoneId::Spine, 0, 0, 0, 0, -38, 10),
            bk(BoneId::ShoulderR, 0, 0, 0, 24, 0, 134),
            bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 42),
            bk(BoneId::ShoulderL, 0, 0, 0, -18, 0, 44),
        }, 5, kEaseAnticipate};
        c.keyframes[1] = AnimKeyframe{hit_f, {
            bk(BoneId::Pelvis, 10, -4, 0, 0, 0, 0),
            bk(BoneId::Spine, 0, 0, 0, 0, 34, -22),
            bk(BoneId::ShoulderR, 0, 0, 0, 8, 0, 86),
            bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 6),
            bk(BoneId::ShoulderL, 0, 0, 0, -28, 0, -42),
        }, 5, kEaseSnapOut};
        c.keyframes[2] = AnimKeyframe{end_f, {
            bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 22),
        }, 1, kEaseSmooth};
        return c;
    }
    if (style == AnimStyle::FluxBio && move == MoveId::ForwardAir) {
        c.keyframe_count = 3;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Spine, 0, 0, 0, 0, -32, 6),
            bk(BoneId::ShoulderR, 0, 0, 0, 26, 0, 146),
        }, 2, kEaseAnticipate};
        c.keyframes[1] = AnimKeyframe{7, {
            bk(BoneId::Spine, 0, 0, 0, 0, 36, -18),
            bk(BoneId::ShoulderR, 0, 0, 0, 8, 0, 84),
            bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 6),
        }, 3, kEaseSnapOut};
        c.keyframes[2] = AnimKeyframe{27, {
            bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 22),
        }, 1, kEaseSmooth};
        return c;
    }

    // ---- AnimStyle::FluxPyro (Fluxo Form 2): flaring wing claps & heavy slams ----
    if (style == AnimStyle::FluxPyro && move == MoveId::ForwardStrong) {
        c.keyframe_count = 4;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Pelvis, -10, -10, 0, 0, -26, 0),
            bk(BoneId::Spine, 0, 0, 0, 0, -28, 22),
            bk(BoneId::ShoulderR, 0, 0, 0, 42, 0, 162),
            bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 36),
            bk(BoneId::ShoulderL, 0, 0, 0, -32, 0, 134),
        }, 5, kEaseAnticipate};
        c.keyframes[1] = AnimKeyframe{14, {
            bk(BoneId::Pelvis, 16, -14, 0, 0, 28, 0),
            bk(BoneId::Spine, 0, 0, 0, 0, 32, -32),
            bk(BoneId::ShoulderR, 0, 0, 0, 12, 0, 74),
            bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 8),
            bk(BoneId::ShoulderL, 0, 0, 0, -24, 0, -38),
        }, 5, kEaseSnapOut};
        c.keyframes[2] = c.keyframes[1];
        c.keyframes[2].frame = 21;
        c.keyframes[3] = AnimKeyframe{45, {
            bk(BoneId::Pelvis, 0, -2, 0, 0, 0, 0),
            bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 20),
        }, 2, kEaseSmooth};
        return c;
    }
    if (style == AnimStyle::FluxPyro && move == MoveId::NeutralAir) {
        // Wing-burst radial flare
        c.keyframe_count = 3;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Spine, 0, 0, 0, 0, 0, 16),
            bk(BoneId::ShoulderR, 0, 0, 0, 24, 0, 48),
            bk(BoneId::ShoulderL, 0, 0, 0, -24, 0, 48),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 36),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, 36),
        }, 5, kEaseAnticipate};
        c.keyframes[1] = AnimKeyframe{7, {
            bk(BoneId::Spine, 0, 0, 0, 0, 0, -10),
            bk(BoneId::ShoulderR, 0, 0, 0, 84, 0, 118),
            bk(BoneId::ShoulderL, 0, 0, 0, -84, 0, 118),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, -18),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, -18),
        }, 5, kEaseSnapOut};
        c.keyframes[2] = AnimKeyframe{34, {
            bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 20),
            bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 20),
        }, 2, kEaseSmooth};
        return c;
    }
    if (style == AnimStyle::FluxPyro && move == MoveId::DownAir) {
        // Two-fist blazing meteor slam
        c.keyframe_count = 3;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Spine, 0, 0, 0, 0, 0, 22),
            bk(BoneId::ShoulderR, 0, 0, 0, 32, 0, 164),
            bk(BoneId::ShoulderL, 0, 0, 0, -32, 0, 164),
        }, 3, kEaseAnticipate};
        c.keyframes[1] = AnimKeyframe{12, {
            bk(BoneId::Spine, 0, 0, 0, 0, 0, -34),
            bk(BoneId::ShoulderR, 0, 0, 0, 18, 0, -12),
            bk(BoneId::ShoulderL, 0, 0, 0, -18, 0, -12),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, -18),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, -18),
        }, 5, kEaseSnapOut};
        c.keyframes[2] = AnimKeyframe{37, {
            bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 20),
            bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 20),
        }, 2, kEaseSmooth};
        return c;
    }

    // ---- Archetype-Tailored Core Combat Moves (Striker / Blitz / Zephyr / Titan) ----
    if (style == AnimStyle::Rushdown) {
        if (move == MoveId::Jab) {
            // Striker: snappy high-elbow snapping reverse-knuckle hook
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -6, -10, 0, 0, -34, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -16, -14),
                bk(BoneId::Head, 0, 0, 0, 0, 48, 8),
                bk(BoneId::ShoulderR, 0, 0, 0, 18, 0, -28),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 114),
                bk(BoneId::ShoulderL, 0, 0, 0, -12, 0, 64),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 96),
                bk(BoneId::HipL, 0, 0, 0, 0, 22, 28),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -40),
                bk(BoneId::HipR, 0, 0, 0, 0, 22, -22),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -32),
            }, 11, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{3, {
                bk(BoneId::Pelvis, 14, -10, 0, 0, 38, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 16, -18),
                bk(BoneId::Chest, 0, 0, 0, 0, 14, 0),
                bk(BoneId::Head, 0, 0, 0, 0, -62, 10),
                bk(BoneId::ShoulderR, 0, 0, 0, -54, 0, 102),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 14),
                bk(BoneId::ShoulderL, 0, 0, 0, 16, 0, -48),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 102),
                bk(BoneId::HipL, 0, 0, 0, 0, -26, 36),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -42),
                bk(BoneId::HipR, 0, 0, 0, 0, -24, -30),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -20),
            }, 12, kEaseSnapOut};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 6;
            c.keyframes[2].ease_out = kEaseSmooth;
            c.keyframes[3] = AnimKeyframe{15, {
                bk(BoneId::Pelvis, 0, -6, 0, 0, -14, 0),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 30),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 72),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -22),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -20),
            }, 5, kEaseSmooth};
            return c;
        }
        if (move == MoveId::ForwardTilt) {
            // Striker: razor-sharp high crescent whip kick
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -6, -10, 0, 0, -32, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 12, 14),
                bk(BoneId::HipL, 0, 0, 0, -10, 22, 18),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -36),
                bk(BoneId::HipR, 0, 0, 0, 22, 0, 86),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -112),
                bk(BoneId::ShoulderL, 0, 0, 0, -14, 0, 68),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 90),
                bk(BoneId::ShoulderR, 0, 0, 0, 12, 0, -28),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 80),
            }, 10, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{6, {
                bk(BoneId::Pelvis, 10, -4, 0, 0, -56, 0),
                bk(BoneId::Spine, 0, 0, 0, 14, 22, 28),
                bk(BoneId::Head, 0, 0, 0, -8, 32, -16),
                bk(BoneId::HipL, 0, 0, 0, -18, 42, 6),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -16),
                bk(BoneId::HipR, 0, 0, 0, 44, 0, 114),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -4),
                bk(BoneId::ShoulderL, 0, 0, 0, -24, 0, -58),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 52),
                bk(BoneId::ShoulderR, 0, 0, 0, 18, 0, 56),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 82),
            }, 11, kEaseSnapOut};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 10;
            c.keyframes[2].ease_out = kEaseSmooth;
            c.keyframes[3] = AnimKeyframe{23, {
                bk(BoneId::Pelvis, 0, -6, 0, 0, -16, 0),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -22),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -22),
            }, 3, kEaseSmooth};
            return c;
        }
        if (move == MoveId::DownTilt) {
            // Striker: low driving heel-slide poke
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -6, -30, 0, 0, 26, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 12, -22),
                bk(BoneId::Head, 0, 0, 0, 0, -34, 14),
                bk(BoneId::HipL, 0, 0, 0, 0, -18, 54),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -104),
                bk(BoneId::HipR, 0, 0, 0, 0, -14, 58),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -108),
            }, 7, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{5, {
                bk(BoneId::Pelvis, 14, -32, 0, 0, -46, 0),
                bk(BoneId::Spine, 0, 0, 0, 8, 20, 10),
                bk(BoneId::Head, 0, 0, 0, 0, 26, -6),
                bk(BoneId::HipL, 0, 0, 0, -12, 28, 54),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -106),
                bk(BoneId::HipR, 0, 0, 0, 36, 0, 94),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -4),
                bk(BoneId::ShoulderL, 0, 0, 0, -28, 0, -62),
                bk(BoneId::ShoulderR, 0, 0, 0, 18, 0, 56),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 82),
            }, 10, kEaseSnapOut};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 10;
            c.keyframes[2].ease_out = kEaseSmooth;
            c.keyframes[3] = AnimKeyframe{21, {
                bk(BoneId::Pelvis, 0, -8, 0, 0, -12, 0),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 18),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -34),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 16),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -32),
            }, 5, kEaseSmooth};
            return c;
        }
        if (move == MoveId::DashAttack) {
            // Striker: jet-propelled shoulder-check & driving knee lunge
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -6, -14, 0, 0, -30, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -14, -22),
                bk(BoneId::Head, 0, 0, 0, 0, 38, 16),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 62),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -96),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, -48),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 96),
            }, 7, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{5, {
                bk(BoneId::Pelvis, 18, -10, 0, 0, 40, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 18, -22),
                bk(BoneId::Head, 0, 0, 0, 0, -52, 16),
                bk(BoneId::HipR, 0, 0, 0, -26, 0, 104),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -68),
                bk(BoneId::HipL, 0, 0, 0, 0, -24, -52),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -48),
                bk(BoneId::ShoulderR, 0, 0, 0, -26, 0, 74),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 98),
                bk(BoneId::ShoulderL, 0, 0, 0, 18, 0, -64),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 64),
            }, 11, kEaseSnapOut};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 14;
            c.keyframes[2].ease_out = kEaseSmooth;
            c.keyframes[3] = AnimKeyframe{27, {
                bk(BoneId::Pelvis, 0, -6, 0, 0, -12, 0),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -22),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -22),
            }, 3, kEaseSmooth};
            return c;
        }
        if (move == MoveId::NeutralSpecial) {
            // Striker: colossal windup Power-Punch burst (peaks on frames 26..31!)
            c.keyframe_count = 5;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -10, -16, 0, 0, -46, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -20, 10),
                bk(BoneId::Chest, 0, 0, 0, 0, -18, 0),
                bk(BoneId::Head, 0, 0, 0, 0, 72, -4),
                bk(BoneId::ShoulderR, 0, 0, 0, 22, 0, -66),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 114),
                bk(BoneId::ShoulderL, 0, 0, 0, -16, 0, 78),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 64),
                bk(BoneId::HipL, 0, 0, 0, 0, 28, 44),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -60),
                bk(BoneId::HipR, 0, 0, 0, 0, 28, -36),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -46),
            }, 12, kEaseSmooth};
            c.keyframes[1] = AnimKeyframe{20, {
                bk(BoneId::Pelvis, -16, -22, 0, 0, -60, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -24, 14),
                bk(BoneId::Chest, 0, 0, 0, 0, -22, 0),
                bk(BoneId::Head, 0, 0, 0, 0, 88, -6),
                bk(BoneId::ShoulderR, 0, 0, 0, 28, 0, -82),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 122),
                bk(BoneId::ShoulderL, 0, 0, 0, -20, 0, 92),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 48),
                bk(BoneId::HipL, 0, 0, 0, 0, 36, 52),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -70),
                bk(BoneId::HipR, 0, 0, 0, 0, 36, -42),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -54),
            }, 12, kEaseAnticipate};
            c.keyframes[2] = AnimKeyframe{26, {
                bk(BoneId::Pelvis, 22, -12, 0, 0, 44, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 18, -26),
                bk(BoneId::Chest, 0, 0, 0, 0, 18, 0),
                bk(BoneId::Head, 0, 0, 0, 0, -72, 16),
                bk(BoneId::ShoulderR, 0, 0, 0, -58, 0, 98),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 4),
                bk(BoneId::ShoulderL, 0, 0, 0, 22, 0, -72),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 94),
                bk(BoneId::HipL, 0, 0, 0, 0, -28, 54),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -64),
                bk(BoneId::HipR, 0, 0, 0, 0, -28, -48),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -18),
            }, 12, kEaseSnapOut};
            c.keyframes[3] = c.keyframes[2];
            c.keyframes[3].frame = 33;
            c.keyframes[3].ease_out = kEaseSmooth;
            c.keyframes[4] = AnimKeyframe{51, {
                bk(BoneId::Pelvis, 0, -6, 0, 0, -14, 0),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 28),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 66),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -22),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -22),
            }, 5, kEaseSmooth};
            return c;
        }
        if (move == MoveId::ForwardThrow) {
            // Striker: explosive uppercut-shove toss
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -8, -18, 0, 0, -36, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -16, -14),
                bk(BoneId::Head, 0, 0, 0, 0, 46, 10),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 32),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 96),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 48),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 74),
                bk(BoneId::HipL, 0, 0, 0, 0, 20, 40),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -76),
                bk(BoneId::HipR, 0, 0, 0, 0, 20, 34),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -68),
            }, 11, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{8, {
                bk(BoneId::Pelvis, 16, -2, 0, 0, 48, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 20, -12),
                bk(BoneId::Head, 0, 0, 0, 0, -58, 12),
                bk(BoneId::ShoulderR, 0, 0, 0, -44, 0, 134),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 10),
                bk(BoneId::ShoulderL, 0, 0, 0, 16, 0, -52),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 76),
            }, 7, kEaseSnapOut};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 13;
            c.keyframes[2].ease_out = kEaseSmooth;
            c.keyframes[3] = AnimKeyframe{19, {
                bk(BoneId::Pelvis, 0, -6, 0, 0, -14, 0),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -24),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -24),
            }, 3, kEaseSmooth};
            return c;
        }
    }

    if (style == AnimStyle::Spacie) {
        if (move == MoveId::Jab) {
            // Blitz: lightning 2-frame snapping martial palm thrust
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -4, -14, 0, 0, -20, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -10, -10),
                bk(BoneId::Head, 0, 0, 0, 0, 28, 6),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 12),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 108),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 62),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 78),
                bk(BoneId::HipL, 0, 0, 0, 0, 14, 34),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -68),
                bk(BoneId::HipR, 0, 0, 0, 0, 14, 28),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -60),
            }, 11, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{2, {
                bk(BoneId::Pelvis, 10, -14, 0, 0, 36, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 14, -16),
                bk(BoneId::Chest, 0, 0, 0, 0, 12, 0),
                bk(BoneId::Head, 0, 0, 0, 0, -56, 10),
                bk(BoneId::ShoulderR, 0, 0, 0, -50, 0, 94),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 4),
                bk(BoneId::ShoulderL, 0, 0, 0, 14, 0, -44),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 92),
                bk(BoneId::HipL, 0, 0, 0, 0, -20, 36),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -68),
                bk(BoneId::HipR, 0, 0, 0, 0, -20, -22),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -48),
            }, 12, kEaseSnapOut};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 5;
            c.keyframes[2].ease_out = kEaseSmooth;
            c.keyframes[3] = AnimKeyframe{13, {
                bk(BoneId::Pelvis, 0, -10, 0, 0, -24, 0),
                bk(BoneId::HipL, 0, 0, 0, 0, 14, 26),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -52),
                bk(BoneId::HipR, 0, 0, 0, 0, 14, 20),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -44),
            }, 5, kEaseSmooth};
            return c;
        }
        if (move == MoveId::ForwardTilt) {
            // Blitz: crisp spinning back-side kick with wide -62 deg pivot
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -4, -14, 0, 0, -36, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 14, 8),
                bk(BoneId::HipR, 0, 0, 0, 24, 0, 72),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -108),
                bk(BoneId::HipL, 0, 0, 0, -10, 24, 34),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -66),
            }, 6, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{6, {
                bk(BoneId::Pelvis, 8, -12, 0, 0, -62, 0),
                bk(BoneId::Spine, 0, 0, 0, 16, 24, 18),
                bk(BoneId::Head, 0, 0, 0, -6, 36, -10),
                bk(BoneId::HipL, 0, 0, 0, -20, 44, 28),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -56),
                bk(BoneId::HipR, 0, 0, 0, 48, 0, 94),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -4),
                bk(BoneId::ShoulderL, 0, 0, 0, -22, 0, -44),
                bk(BoneId::ShoulderR, 0, 0, 0, 14, 0, 62),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 88),
            }, 10, kEaseSnapOut};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 10;
            c.keyframes[2].ease_out = kEaseSmooth;
            c.keyframes[3] = AnimKeyframe{21, {
                bk(BoneId::Pelvis, 0, -10, 0, 0, -28, 0),
                bk(BoneId::HipL, 0, 0, 0, 0, 14, 26),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -52),
                bk(BoneId::HipR, 0, 0, 0, 0, 14, 20),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -44),
            }, 5, kEaseSmooth};
            return c;
        }
        if (move == MoveId::DownTilt) {
            // Blitz: ultra-low sleek crouching trip-sweep
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -4, -28, 0, 0, 36, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 16, -24),
                bk(BoneId::Head, 0, 0, 0, 0, -46, 16),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 58),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -112),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 62),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -114),
            }, 7, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{5, {
                bk(BoneId::Pelvis, 10, -30, 0, 0, -56, 0),
                bk(BoneId::Spine, 0, 0, 0, 10, 24, 10),
                bk(BoneId::Head, 0, 0, 0, 0, 32, -6),
                bk(BoneId::HipL, 0, 0, 0, -16, 36, 58),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -112),
                bk(BoneId::HipR, 0, 0, 0, 44, 0, 86),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -4),
                bk(BoneId::ShoulderL, 0, 0, 0, -28, 0, -52),
                bk(BoneId::ShoulderR, 0, 0, 0, 16, 0, 52),
            }, 9, kEaseSnapOut};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 9;
            c.keyframes[2].ease_out = kEaseSmooth;
            c.keyframes[3] = AnimKeyframe{20, {
                bk(BoneId::Pelvis, 0, -10, 0, 0, -26, 0),
                bk(BoneId::Head, 0, 0, 0, 0, 20, 0),
                bk(BoneId::HipL, 0, 0, 0, 0, 14, 26),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -52),
                bk(BoneId::HipR, 0, 0, 0, 0, 14, 20),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -44),
            }, 6, kEaseSmooth};
            return c;
        }
        if (move == MoveId::DashAttack) {
            // Blitz: sleek low-altitude flying aerodynamic dropkick
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -4, -14, 0, 0, -28, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 10, -20),
                bk(BoneId::Head, 0, 0, 0, 0, 18, 14),
                bk(BoneId::HipR, 0, 0, 0, 18, 0, 80),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -108),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, -42),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -64),
            }, 7, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{5, {
                bk(BoneId::Pelvis, 16, -8, 0, 0, -48, 0),
                bk(BoneId::Spine, 0, 0, 0, 12, 22, 10),
                bk(BoneId::Head, 0, 0, 0, -6, 28, -6),
                bk(BoneId::HipR, 0, 0, 0, 38, 0, 100),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -4),
                bk(BoneId::HipL, 0, 0, 0, -16, 30, -54),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -78),
                bk(BoneId::ShoulderL, 0, 0, 0, -24, 0, -68),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 42),
                bk(BoneId::ShoulderR, 0, 0, 0, 22, 0, -58),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 52),
            }, 11, kEaseSnapOut};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 13;
            c.keyframes[2].ease_out = kEaseSmooth;
            c.keyframes[3] = AnimKeyframe{26, {
                bk(BoneId::Pelvis, 0, -10, 0, 0, -28, 0),
                bk(BoneId::Head, 0, 0, 0, 0, 20, 0),
                bk(BoneId::HipL, 0, 0, 0, 0, 14, 26),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -52),
                bk(BoneId::HipR, 0, 0, 0, 0, 14, 20),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -44),
            }, 6, kEaseSmooth};
            return c;
        }
        if (move == MoveId::NeutralSpecial) {
            // Blitz: quick-draw one-handed hip blaster (spawns laser on frame 8!)
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -4, -14, 0, 0, -44, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 12, -8),
                bk(BoneId::Head, 0, 0, 0, 0, 32, 4),
                bk(BoneId::ShoulderR, 0, 0, 0, 12, 0, -16),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 104),
                bk(BoneId::ShoulderL, 0, 0, 0, -12, 0, -26),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 74),
                bk(BoneId::HipL, 0, 0, 0, 0, 20, 36),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -72),
                bk(BoneId::HipR, 0, 0, 0, 0, 20, 30),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -64),
            }, 11, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{8, {
                bk(BoneId::Pelvis, 6, -14, 0, 0, -24, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 10, -10),
                bk(BoneId::Head, 0, 0, 0, 0, 16, 6),
                bk(BoneId::ShoulderR, 0, 0, 0, 18, 0, 92),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 6),
                bk(BoneId::ShoulderL, 0, 0, 0, -18, 0, -46),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 68),
                bk(BoneId::HipL, 0, 0, 0, 0, 14, 36),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -70),
                bk(BoneId::HipR, 0, 0, 0, 0, 14, 28),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -60),
            }, 11, kEaseSnapOut};
            c.keyframes[2] = AnimKeyframe{12, {
                bk(BoneId::Pelvis, 2, -15, 0, 0, -28, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 10, 6),
                bk(BoneId::Head, 0, 0, 0, 0, 18, -4),
                bk(BoneId::ShoulderR, 0, 0, 0, 20, 0, 110),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 24),
                bk(BoneId::ShoulderL, 0, 0, 0, -16, 0, -42),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 72),
                bk(BoneId::HipL, 0, 0, 0, 0, 14, 38),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -74),
                bk(BoneId::HipR, 0, 0, 0, 0, 14, 30),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -64),
            }, 11, kEaseSmooth};
            c.keyframes[3] = AnimKeyframe{22, {
                bk(BoneId::Pelvis, 0, -10, 0, 0, -28, 0),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 16),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 56),
                bk(BoneId::HipL, 0, 0, 0, 0, 14, 26),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -52),
                bk(BoneId::HipR, 0, 0, 0, 0, 14, 20),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -44),
            }, 7, kEaseSmooth};
            return c;
        }
        if (move == MoveId::ForwardThrow) {
            // Blitz: crisp low martial judo flip
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -6, -18, 0, 0, -42, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -16, -12),
                bk(BoneId::Head, 0, 0, 0, 0, 52, 8),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 52),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 52),
                bk(BoneId::HipL, 0, 0, 0, 0, 22, 44),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -84),
                bk(BoneId::HipR, 0, 0, 0, 0, 22, 42),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -80),
            }, 9, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{8, {
                bk(BoneId::Pelvis, 14, -14, 0, 0, 52, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 22, -28),
                bk(BoneId::Head, 0, 0, 0, 0, -64, 14),
                bk(BoneId::ShoulderR, 0, 0, 0, -42, 0, 108),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 14),
                bk(BoneId::ShoulderL, 0, 0, 0, -24, 0, 96),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 18),
                bk(BoneId::HipL, 0, 0, 0, 0, -26, 38),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -72),
                bk(BoneId::HipR, 0, 0, 0, 0, -26, -26),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -52),
            }, 11, kEaseSnapOut};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 13;
            c.keyframes[2].ease_out = kEaseSmooth;
            c.keyframes[3] = AnimKeyframe{19, {
                bk(BoneId::Pelvis, 0, -10, 0, 0, -28, 0),
                bk(BoneId::Head, 0, 0, 0, 0, 20, 0),
                bk(BoneId::HipL, 0, 0, 0, 0, 14, 26),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -52),
                bk(BoneId::HipR, 0, 0, 0, 0, 14, 20),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -44),
            }, 6, kEaseSmooth};
            return c;
        }
    }

    if (style == AnimStyle::Floaty) {
        if (move == MoveId::Jab) {
            // Zephyr: bouncy playful wide-arm slap
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -4, 2, 0, 0, -28, 6),
                bk(BoneId::Spine, 0, 0, 0, 0, -12, 8),
                bk(BoneId::ShoulderR, 0, 0, 0, 32, 0, -10),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 74),
                bk(BoneId::ShoulderL, 0, 0, 0, -34, 0, 44),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 52),
            }, 6, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{3, {
                bk(BoneId::Pelvis, 10, 6, 0, 0, 34, -8),
                bk(BoneId::Spine, 0, 0, 0, 0, 14, -10),
                bk(BoneId::Head, 0, 0, 0, 0, -42, 8),
                bk(BoneId::ShoulderR, 0, 0, 0, -34, 0, 96),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 8),
                bk(BoneId::ShoulderL, 0, 0, 0, -44, 0, -36),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 46),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, -18),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 24),
            }, 9, kEaseSnapOut};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 6;
            c.keyframes[2].ease_out = kEaseSmooth;
            c.keyframes[3] = AnimKeyframe{15, {
                bk(BoneId::Pelvis, 0, 2, 0, 0, 0, 0),
                bk(BoneId::ShoulderL, 0, 0, 0, -28, 0, 20),
                bk(BoneId::ShoulderR, 0, 0, 0, 28, 0, 20),
            }, 3, kEaseSmooth};
            return c;
        }
        if (move == MoveId::ForwardTilt) {
            // Zephyr: joyful whirling oversized-shoe star-kick
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -4, 4, 0, 0, -30, 8),
                bk(BoneId::Spine, 0, 0, 0, 0, 12, 16),
                bk(BoneId::HipR, 0, 0, 0, 20, 0, 82),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -86),
                bk(BoneId::ShoulderL, 0, 0, 0, -46, 0, 72),
                bk(BoneId::ShoulderR, 0, 0, 0, 46, 0, 72),
            }, 6, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{6, {
                bk(BoneId::Pelvis, 10, 6, 0, 0, -58, 12),
                bk(BoneId::Spine, 0, 0, 0, 16, 22, 28),
                bk(BoneId::Head, 0, 0, 0, -8, 34, -18),
                bk(BoneId::HipL, 0, 0, 0, -18, 40, -10),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -12),
                bk(BoneId::HipR, 0, 0, 0, 44, 0, 108),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -4),
                bk(BoneId::ShoulderL, 0, 0, 0, -64, 0, 96),
                bk(BoneId::ShoulderR, 0, 0, 0, 64, 0, 96),
            }, 9, kEaseSnapOut};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 10;
            c.keyframes[2].ease_out = kEaseSmooth;
            c.keyframes[3] = AnimKeyframe{23, {
                bk(BoneId::Pelvis, 0, 2, 0, 0, 0, 0),
                bk(BoneId::ShoulderL, 0, 0, 0, -28, 0, 20),
                bk(BoneId::ShoulderR, 0, 0, 0, 28, 0, 20),
            }, 3, kEaseSmooth};
            return c;
        }
        if (move == MoveId::DownTilt) {
            // Zephyr: bouncy low spin ankle-poke
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -2, -16, 0, 0, 24, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 10, -12),
                bk(BoneId::Head, 0, 0, 0, 0, -30, 8),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 52),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -100),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 56),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -104),
            }, 7, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{5, {
                bk(BoneId::Pelvis, 10, -18, 0, 0, -48, 8),
                bk(BoneId::Spine, 0, 0, 0, 10, 20, 16),
                bk(BoneId::Head, 0, 0, 0, -6, 26, -12),
                bk(BoneId::HipL, 0, 0, 0, -12, 26, 54),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -104),
                bk(BoneId::HipR, 0, 0, 0, 38, 0, 88),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -4),
                bk(BoneId::ShoulderL, 0, 0, 0, -56, 0, 48),
                bk(BoneId::ShoulderR, 0, 0, 0, 56, 0, 48),
            }, 9, kEaseSnapOut};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 9;
            c.keyframes[2].ease_out = kEaseSmooth;
            c.keyframes[3] = AnimKeyframe{21, {
                bk(BoneId::Pelvis, 0, 2, 0, 0, 0, 0),
            }, 1, kEaseSmooth};
            return c;
        }
        if (move == MoveId::DashAttack) {
            // Zephyr: playful tucked cannonball lunge-kick
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -4, 4, 0, 0, -24, -14),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -16),
                bk(BoneId::Head, 0, 0, 0, 0, 24, 24),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 76),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -96),
                bk(BoneId::ShoulderL, 0, 0, 0, -54, 0, 84),
                bk(BoneId::ShoulderR, 0, 0, 0, 54, 0, 84),
            }, 7, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{5, {
                bk(BoneId::Pelvis, 16, -6, 0, 0, 54, -18),
                bk(BoneId::Spine, 0, 0, 0, 0, 20, -10),
                bk(BoneId::Head, 0, 0, 0, 0, -66, 22),
                bk(BoneId::HipR, 0, 0, 0, -38, 0, 96),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -10),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, -44),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -68),
                bk(BoneId::ShoulderL, 0, 0, 0, -68, 0, 118),
                bk(BoneId::ShoulderR, 0, 0, 0, 68, 0, 118),
            }, 9, kEaseSnapOut};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 13;
            c.keyframes[2].ease_out = kEaseSmooth;
            c.keyframes[3] = AnimKeyframe{27, {
                bk(BoneId::Pelvis, 0, 2, 0, 0, 0, 0),
            }, 1, kEaseSmooth};
            return c;
        }
        if (move == MoveId::NeutralSpecial) {
            // Zephyr: puffed-up coil -> wide-armed radiant pulse heave
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -4, 6, 0, 0, -24, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, 12),
                bk(BoneId::ShoulderL, 0, 0, 0, -18, 0, 54),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 86),
                bk(BoneId::ShoulderR, 0, 0, 0, 18, 0, 54),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 86),
            }, 6, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{12, {
                bk(BoneId::Pelvis, 10, -6, 0, 0, 22, -6),
                bk(BoneId::Spine, 0, 0, 0, 0, 10, -14),
                bk(BoneId::Head, 0, 0, 0, 0, -24, 12),
                bk(BoneId::ShoulderL, 0, 0, 0, -48, 0, 104),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 12),
                bk(BoneId::ShoulderR, 0, 0, 0, 48, 0, 104),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 12),
            }, 7, kEaseSnapOut};
            c.keyframes[2] = AnimKeyframe{17, {
                bk(BoneId::Pelvis, 4, 4, 0, 0, 10, 8),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, 10),
                bk(BoneId::ShoulderL, 0, 0, 0, -56, 0, 124),
                bk(BoneId::ShoulderR, 0, 0, 0, 56, 0, 124),
            }, 4, kEaseSmooth};
            c.keyframes[3] = AnimKeyframe{31, {
                bk(BoneId::Pelvis, 0, 2, 0, 0, 0, 0),
            }, 1, kEaseSmooth};
            return c;
        }
        if (move == MoveId::ForwardThrow) {
            // Zephyr: spinning acrobatic sling toss
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -6, 2, 0, 0, -64, 8),
                bk(BoneId::Head, 0, 0, 0, 0, 58, -6),
                bk(BoneId::ShoulderL, 0, 0, 0, -44, 0, 74),
                bk(BoneId::ShoulderR, 0, 0, 0, 44, 0, 74),
            }, 4, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{8, {
                bk(BoneId::Pelvis, 14, 8, 0, 0, 64, -10),
                bk(BoneId::Spine, 0, 0, 0, 0, 16, -12),
                bk(BoneId::Head, 0, 0, 0, 0, -72, 18),
                bk(BoneId::ShoulderL, 0, 0, 0, -58, 0, 128),
                bk(BoneId::ShoulderR, 0, 0, 0, 58, 0, 128),
            }, 5, kEaseSnapOut};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 13;
            c.keyframes[2].ease_out = kEaseSmooth;
            c.keyframes[3] = AnimKeyframe{19, {
                bk(BoneId::Pelvis, 0, 2, 0, 0, 0, 0),
            }, 1, kEaseSmooth};
            return c;
        }
    }

    if (style == AnimStyle::Heavy) {
        if (move == MoveId::Jab) {
            // Titan: bone-crushing heavy backhand swing
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -8, -16, 0, 0, -42, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -18, -22),
                bk(BoneId::Head, 0, 0, 0, 0, 56, 12),
                bk(BoneId::ShoulderR, 0, 0, 0, 22, 0, -42),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 92),
                bk(BoneId::ShoulderL, 0, 0, 0, -24, 0, 58),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 68),
                bk(BoneId::HipL, 0, 0, 0, 0, 20, 34),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -68),
                bk(BoneId::HipR, 0, 0, 0, 0, 20, 26),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -58),
            }, 11, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{3, {
                bk(BoneId::Pelvis, 14, -16, 0, 0, 46, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 18, -24),
                bk(BoneId::Chest, 0, 0, 0, 0, 16, 0),
                bk(BoneId::Head, 0, 0, 0, 0, -72, 16),
                bk(BoneId::ShoulderR, 0, 0, 0, -56, 0, 96),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 16),
                bk(BoneId::ShoulderL, 0, 0, 0, -18, 0, -56),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 74),
                bk(BoneId::HipL, 0, 0, 0, 0, -24, 38),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -72),
                bk(BoneId::HipR, 0, 0, 0, 0, -22, -24),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -52),
            }, 12, kEaseSnapOut};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 6;
            c.keyframes[2].ease_out = kEaseSmooth;
            c.keyframes[3] = AnimKeyframe{15, {
                bk(BoneId::Pelvis, 0, -12, 0, 0, -16, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -22),
                bk(BoneId::HipL, 0, 0, 0, 0, 10, 28),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -56),
                bk(BoneId::HipR, 0, 0, 0, 0, 10, 24),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -52),
            }, 6, kEaseSmooth};
            return c;
        }
        if (move == MoveId::ForwardTilt) {
            // Titan: titanic grounded stomp-plant -> colossal boot-kick
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -8, -16, 0, 0, -22, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 10, -16),
                bk(BoneId::HipR, 0, 0, 0, 14, 0, 62),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -92),
                bk(BoneId::HipL, 0, 0, 0, -8, 16, 34),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -68),
                bk(BoneId::ShoulderL, 0, 0, 0, -28, 0, 44),
                bk(BoneId::ShoulderR, 0, 0, 0, 28, 0, -32),
            }, 8, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{6, {
                bk(BoneId::Pelvis, 10, -14, 0, 0, -44, 0),
                bk(BoneId::Spine, 0, 0, 0, 10, 16, 12),
                bk(BoneId::Head, 0, 0, 0, 0, 26, -6),
                bk(BoneId::HipL, 0, 0, 0, -16, 30, 32),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -62),
                bk(BoneId::HipR, 0, 0, 0, 34, 0, 88),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -8),
                bk(BoneId::ShoulderL, 0, 0, 0, -36, 0, -46),
                bk(BoneId::ShoulderR, 0, 0, 0, 34, 0, 52),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 62),
            }, 10, kEaseSnapOut};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 11;
            c.keyframes[2].ease_out = kEaseSmooth;
            c.keyframes[3] = AnimKeyframe{25, {
                bk(BoneId::Pelvis, 0, -12, 0, 0, -16, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -22),
                bk(BoneId::HipL, 0, 0, 0, 0, 10, 28),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -56),
                bk(BoneId::HipR, 0, 0, 0, 0, 10, 24),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -52),
            }, 6, kEaseSmooth};
            return c;
        }
        if (move == MoveId::DownTilt) {
            // Titan: ground-rattling wide low sweep
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -4, -30, 0, 0, 28, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 12, -28),
                bk(BoneId::Head, 0, 0, 0, 0, -36, 20),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 54),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -104),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 56),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -106),
            }, 7, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{5, {
                bk(BoneId::Pelvis, 12, -32, 0, 0, -40, 0),
                bk(BoneId::Spine, 0, 0, 0, 8, 18, -8),
                bk(BoneId::Head, 0, 0, 0, 0, 20, 6),
                bk(BoneId::HipL, 0, 0, 0, -14, 28, 56),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -108),
                bk(BoneId::HipR, 0, 0, 0, 32, 0, 84),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -6),
                bk(BoneId::ShoulderL, 0, 0, 0, -36, 0, -48),
                bk(BoneId::ShoulderR, 0, 0, 0, 32, 0, 42),
            }, 9, kEaseSnapOut};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 10;
            c.keyframes[2].ease_out = kEaseSmooth;
            c.keyframes[3] = AnimKeyframe{21, {
                bk(BoneId::Pelvis, 0, -12, 0, 0, -16, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -22),
                bk(BoneId::Head, 0, 0, 0, 0, 14, 16),
                bk(BoneId::HipL, 0, 0, 0, 0, 10, 28),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -56),
                bk(BoneId::HipR, 0, 0, 0, 0, 10, 24),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -52),
            }, 7, kEaseSmooth};
            return c;
        }
        if (move == MoveId::DashAttack) {
            // Titan: colossal freight-train shoulder tackle & heavy boot drive
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -8, -20, 0, 0, -34, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -16, -26),
                bk(BoneId::Head, 0, 0, 0, 0, 46, 18),
                bk(BoneId::ShoulderL, 0, 0, 0, -24, 0, 52),
                bk(BoneId::ShoulderR, 0, 0, 0, 24, 0, -48),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 58),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -86),
            }, 7, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{5, {
                bk(BoneId::Pelvis, 20, -16, 0, 0, 48, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 22, -24),
                bk(BoneId::Chest, 0, 0, 0, 0, 14, 0),
                bk(BoneId::Head, 0, 0, 0, 0, -66, 18),
                bk(BoneId::HipR, 0, 0, 0, -34, 0, 92),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -16),
                bk(BoneId::HipL, 0, 0, 0, 0, -28, -48),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -42),
                bk(BoneId::ShoulderR, 0, 0, 0, -38, 0, 76),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 88),
                bk(BoneId::ShoulderL, 0, 0, 0, -22, 0, -62),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 62),
            }, 12, kEaseSnapOut};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 14;
            c.keyframes[2].ease_out = kEaseSmooth;
            c.keyframes[3] = AnimKeyframe{27, {
                bk(BoneId::Pelvis, 0, -12, 0, 0, -16, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -22),
                bk(BoneId::Head, 0, 0, 0, 0, 14, 16),
                bk(BoneId::HipL, 0, 0, 0, 0, 10, 28),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -56),
                bk(BoneId::HipR, 0, 0, 0, 0, 10, 24),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -52),
            }, 7, kEaseSmooth};
            return c;
        }
        if (move == MoveId::NeutralSpecial) {
            // Titan: overhead thunder-clap hoist -> seismic forward shockwave (spawns on frame 16!)
            c.keyframe_count = 5;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -6, -16, 0, 0, -24, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -10, -14),
                bk(BoneId::ShoulderL, 0, 0, 0, -36, 0, 118),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 62),
                bk(BoneId::ShoulderR, 0, 0, 0, 36, 0, 118),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 62),
                bk(BoneId::HipL, 0, 0, 0, 0, 14, 36),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -72),
                bk(BoneId::HipR, 0, 0, 0, 0, 14, 36),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -72),
            }, 10, kEaseSmooth};
            c.keyframes[1] = AnimKeyframe{11, {
                bk(BoneId::Pelvis, -8, 4, 0, 0, -38, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -14, 18),
                bk(BoneId::Head, 0, 0, 0, 0, 42, 12),
                bk(BoneId::ShoulderL, 0, 0, 0, -44, 0, 154),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 48),
                bk(BoneId::ShoulderR, 0, 0, 0, 44, 0, 154),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 48),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -24),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -24),
            }, 9, kEaseAnticipate};
            c.keyframes[2] = AnimKeyframe{16, {
                bk(BoneId::Pelvis, 16, -22, 0, 0, 32, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 14, -32),
                bk(BoneId::Head, 0, 0, 0, 0, -38, 16),
                bk(BoneId::ShoulderL, 0, 0, 0, -10, 0, 88),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 16),
                bk(BoneId::ShoulderR, 0, 0, 0, -22, 0, 88),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 16),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 48),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -90),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, -34),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -56),
            }, 11, kEaseSnapOut};
            c.keyframes[3] = AnimKeyframe{22, {
                bk(BoneId::Pelvis, 8, -16, 0, 0, 20, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 8, -16),
                bk(BoneId::ShoulderL, 0, 0, 0, -20, 0, 102),
                bk(BoneId::ShoulderR, 0, 0, 0, 20, 0, 102),
                bk(BoneId::HipL, 0, 0, 0, 0, -12, 36),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -72),
                bk(BoneId::HipR, 0, 0, 0, 0, -12, 30),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -64),
            }, 8, kEaseSmooth};
            c.keyframes[4] = AnimKeyframe{35, {
                bk(BoneId::Pelvis, 0, -12, 0, 0, -16, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -22),
                bk(BoneId::HipL, 0, 0, 0, 0, 10, 28),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -56),
                bk(BoneId::HipR, 0, 0, 0, 0, 10, 24),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -52),
            }, 6, kEaseSmooth};
            return c;
        }
        if (move == MoveId::ForwardThrow) {
            // Titan: colossal two-handed catapult heave
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -12, -22, 0, 0, -56, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -20, 16),
                bk(BoneId::Head, 0, 0, 0, 0, 68, -10),
                bk(BoneId::ShoulderL, 0, 0, 0, -24, 0, 142),
                bk(BoneId::ShoulderR, 0, 0, 0, 24, 0, 142),
                bk(BoneId::HipL, 0, 0, 0, 0, 28, 46),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -88),
                bk(BoneId::HipR, 0, 0, 0, 0, 28, 46),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -88),
            }, 9, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{8, {
                bk(BoneId::Pelvis, 18, -16, 0, 0, 54, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 24, -30),
                bk(BoneId::Head, 0, 0, 0, 0, -68, 16),
                bk(BoneId::ShoulderL, 0, 0, 0, -24, 0, 106),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 14),
                bk(BoneId::ShoulderR, 0, 0, 0, -40, 0, 106),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 14),
                bk(BoneId::HipL, 0, 0, 0, 0, -26, 38),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -72),
                bk(BoneId::HipR, 0, 0, 0, 0, -24, -28),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -54),
            }, 11, kEaseSnapOut};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 14;
            c.keyframes[2].ease_out = kEaseSmooth;
            c.keyframes[3] = AnimKeyframe{19, {
                bk(BoneId::Pelvis, 0, -12, 0, 0, -16, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -22),
                bk(BoneId::Head, 0, 0, 0, 0, 14, 16),
                bk(BoneId::HipL, 0, 0, 0, 0, 10, 28),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -56),
                bk(BoneId::HipR, 0, 0, 0, 0, 10, 24),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -52),
            }, 7, kEaseSmooth};
            return c;
        }
    }

    if (style == AnimStyle::Siege) {
        if (move == MoveId::Jab) {
            // Quake: heavy armored forearm bash
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -4, -6, 0, 0, -34, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -14, -10),
                bk(BoneId::Head, 0, 0, 0, 0, 46, 6),
                bk(BoneId::ShoulderR, 0, 0, 0, 18, 0, -28),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 96),
                bk(BoneId::ShoulderL, 0, 0, 0, -20, 0, 62),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 64),
                bk(BoneId::HipL, 0, 0, 0, 0, 14, 24),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -40),
                bk(BoneId::HipR, 0, 0, 0, 0, 14, -16),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -34),
            }, 11, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{3, {
                bk(BoneId::Pelvis, 10, -6, 0, 0, 38, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 14, -14),
                bk(BoneId::Head, 0, 0, 0, 0, -50, 8),
                bk(BoneId::ShoulderR, 0, 0, 0, -42, 0, 88),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 26),
                bk(BoneId::ShoulderL, 0, 0, 0, -14, 0, -40),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 72),
                bk(BoneId::HipL, 0, 0, 0, 0, -18, 28),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -44),
                bk(BoneId::HipR, 0, 0, 0, 0, -16, -20),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -36),
            }, 11, kEaseSnapOut};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 6;
            c.keyframes[2].ease_out = kEaseSmooth;
            c.keyframes[3] = AnimKeyframe{15, {
                bk(BoneId::Pelvis, 0, -6, 0, 0, -12, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -12),
                bk(BoneId::Head, 0, 0, 0, 0, 12, 8),
                bk(BoneId::HipL, 0, 0, 0, 0, 10, 20),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -34),
                bk(BoneId::HipR, 0, 0, 0, 0, 10, -14),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -30),
            }, 7, kEaseSmooth};
            return c;
        }
        if (move == MoveId::ForwardTilt) {
            // Quake: braced two-arm seismic shove
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -6, -6, 0, 0, -20, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -8, -12),
                bk(BoneId::Head, 0, 0, 0, 0, 26, 8),
                bk(BoneId::ShoulderL, 0, 0, 0, -24, 0, 34),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 88),
                bk(BoneId::ShoulderR, 0, 0, 0, 24, 0, 34),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 88),
                bk(BoneId::HipL, 0, 0, 0, 0, 12, 24),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -40),
                bk(BoneId::HipR, 0, 0, 0, 0, 12, -16),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -34),
            }, 11, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{6, {
                bk(BoneId::Pelvis, 12, -8, 0, 0, 16, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 8, -20),
                bk(BoneId::Head, 0, 0, 0, 0, -22, 14),
                bk(BoneId::ShoulderL, 0, 0, 0, -16, 0, 94),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 14),
                bk(BoneId::ShoulderR, 0, 0, 0, 16, 0, 94),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 14),
                bk(BoneId::HipL, 0, 0, 0, 0, -10, 30),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -48),
                bk(BoneId::HipR, 0, 0, 0, 0, -10, -20),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -36),
            }, 11, kEaseSnapOut};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 11;
            c.keyframes[2].ease_out = kEaseSmooth;
            c.keyframes[3] = AnimKeyframe{23, {
                bk(BoneId::Pelvis, 0, -6, 0, 0, -12, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -12),
                bk(BoneId::HipL, 0, 0, 0, 0, 10, 20),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -34),
                bk(BoneId::HipR, 0, 0, 0, 0, 10, -14),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -30),
            }, 6, kEaseSmooth};
            return c;
        }
        if (move == MoveId::DashAttack) {
            // Quake: armored shoulder-barge blitz
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -4, -6, 0, 0, -36, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -16, -16),
                bk(BoneId::Head, 0, 0, 0, 0, 50, 12),
                bk(BoneId::ShoulderR, 0, 0, 0, 28, 0, 38),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 82),
                bk(BoneId::ShoulderL, 0, 0, 0, -28, 0, -24),
                bk(BoneId::HipL, 0, 0, 0, 0, 14, 24),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -40),
                bk(BoneId::HipR, 0, 0, 0, 0, 14, -18),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -36),
            }, 10, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{6, {
                bk(BoneId::Pelvis, 16, -8, 0, 0, -42, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -12, -26),
                bk(BoneId::Head, 0, 0, 0, 0, 54, 18),
                bk(BoneId::ShoulderR, 0, 0, 0, 34, 0, 68),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 96),
                bk(BoneId::ShoulderL, 0, 0, 0, -26, 0, -48),
                bk(BoneId::HipL, 0, 0, 0, 0, 18, 32),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -48),
                bk(BoneId::HipR, 0, 0, 0, 0, 18, -28),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -38),
            }, 10, kEaseSnapOut};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 14;
            c.keyframes[2].ease_out = kEaseSmooth;
            c.keyframes[3] = AnimKeyframe{27, {
                bk(BoneId::Pelvis, 0, -6, 0, 0, -12, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -12),
                bk(BoneId::Head, 0, 0, 0, 0, 12, 8),
                bk(BoneId::HipL, 0, 0, 0, 0, 10, 20),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -34),
                bk(BoneId::HipR, 0, 0, 0, 0, 10, -14),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -30),
            }, 7, kEaseSmooth};
            return c;
        }
        if (move == MoveId::NeutralSpecial) {
            // Quake: two-handed overhead hoist -> earth-shattering floor slam (spawns SeismicWave on frame 15!)
            c.keyframe_count = 5;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -4, -4, 0, 0, -12, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, 8),
                bk(BoneId::Head, 0, 0, 0, 0, 12, -4),
                bk(BoneId::ShoulderL, 0, 0, 0, -30, 0, 128),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 44),
                bk(BoneId::ShoulderR, 0, 0, 0, 30, 0, 128),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 44),
                bk(BoneId::HipL, 0, 0, 0, 0, 10, 20),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -36),
                bk(BoneId::HipR, 0, 0, 0, 0, 10, -14),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -32),
            }, 11, kEaseSmooth};
            c.keyframes[1] = AnimKeyframe{10, {
                bk(BoneId::Pelvis, -6, 2, 0, 0, -16, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, 22),
                bk(BoneId::Head, 0, 0, 0, 0, 16, -12),
                bk(BoneId::ShoulderL, 0, 0, 0, -24, 0, 164),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 28),
                bk(BoneId::ShoulderR, 0, 0, 0, 24, 0, 164),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 28),
                bk(BoneId::HipL, 0, 0, 0, 0, 8, 12),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -20),
                bk(BoneId::HipR, 0, 0, 0, 0, 8, -10),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -18),
            }, 11, kEaseAnticipate};
            c.keyframes[2] = AnimKeyframe{15, {
                bk(BoneId::Pelvis, 10, -10, 0, 0, 12, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -48),
                bk(BoneId::Head, 0, 0, 0, 0, -12, 24),
                bk(BoneId::ShoulderL, 0, 0, 0, -14, 0, 56),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 14),
                bk(BoneId::ShoulderR, 0, 0, 0, 14, 0, 56),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 14),
                bk(BoneId::HipL, 0, 0, 0, 0, -8, 34),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -56),
                bk(BoneId::HipR, 0, 0, 0, 0, -8, -18),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -44),
            }, 11, kEaseSnapOut};
            c.keyframes[3] = AnimKeyframe{24, {
                bk(BoneId::Pelvis, 6, -8, 0, 0, 6, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -30),
                bk(BoneId::Head, 0, 0, 0, 0, -6, 16),
                bk(BoneId::ShoulderL, 0, 0, 0, -22, 0, 74),
                bk(BoneId::ShoulderR, 0, 0, 0, 22, 0, 74),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 26),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -44),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, -14),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -38),
            }, 9, kEaseSmooth};
            c.keyframes[4] = AnimKeyframe{38, {
                bk(BoneId::Pelvis, 0, -6, 0, 0, -12, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -12),
                bk(BoneId::Head, 0, 0, 0, 0, 12, 8),
                bk(BoneId::HipL, 0, 0, 0, 0, 10, 20),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -34),
                bk(BoneId::HipR, 0, 0, 0, 0, 10, -14),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -30),
            }, 7, kEaseSmooth};
            return c;
        }
        if (move == MoveId::ForwardThrow) {
            // Quake: armored boulder heave
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -8, -8, 0, 0, -38, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -14, 12),
                bk(BoneId::Head, 0, 0, 0, 0, 50, -6),
                bk(BoneId::ShoulderL, 0, 0, 0, -22, 0, 126),
                bk(BoneId::ShoulderR, 0, 0, 0, 22, 0, 126),
                bk(BoneId::HipL, 0, 0, 0, 0, 16, 28),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -46),
                bk(BoneId::HipR, 0, 0, 0, 0, 16, -16),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -40),
            }, 9, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{8, {
                bk(BoneId::Pelvis, 14, -6, 0, 0, 40, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 16, -24),
                bk(BoneId::Head, 0, 0, 0, 0, -54, 12),
                bk(BoneId::ShoulderL, 0, 0, 0, -20, 0, 96),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 16),
                bk(BoneId::ShoulderR, 0, 0, 0, -32, 0, 96),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 16),
                bk(BoneId::HipL, 0, 0, 0, 0, -18, 28),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -44),
                bk(BoneId::HipR, 0, 0, 0, 0, -16, -20),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -36),
            }, 11, kEaseSnapOut};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 14;
            c.keyframes[2].ease_out = kEaseSmooth;
            c.keyframes[3] = AnimKeyframe{19, {
                bk(BoneId::Pelvis, 0, -6, 0, 0, -12, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -12),
                bk(BoneId::Head, 0, 0, 0, 0, 12, 8),
                bk(BoneId::HipL, 0, 0, 0, 0, 10, 20),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -34),
                bk(BoneId::HipR, 0, 0, 0, 0, 10, -14),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -30),
            }, 7, kEaseSmooth};
            return c;
        }
    }

    // ---- Overhauled Full-Body Expressive Base Combat Library ----
    switch (move) {
        case MoveId::Jab:
            // Boxing hip-opening coil -> snappy straight cross with pelvis drive & guard recoil
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -6, -7, 0, 0, -26, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -14, -8),
                bk(BoneId::Chest, 0, 0, 0, 0, -14, 0),
                bk(BoneId::Head, 0, 0, 0, 0, 48, 4),
                bk(BoneId::ShoulderR, 0, 0, 0, 12, 0, -18),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 106),
                bk(BoneId::ShoulderL, 0, 0, 0, -10, 0, 54),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 88),
                bk(BoneId::HipL, 0, 0, 0, 0, 18, 22),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -30),
                bk(BoneId::HipR, 0, 0, 0, 0, 18, -16),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -24),
            }, 12, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{3, {
                bk(BoneId::Pelvis, 12, -8, 0, 0, 28, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 14, -14),
                bk(BoneId::Chest, 0, 0, 0, 0, 16, 0),
                bk(BoneId::Head, 0, 0, 0, 0, -52, 8),
                bk(BoneId::ShoulderR, 0, 0, 0, -46, 0, 92),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 6),
                bk(BoneId::ShoulderL, 0, 0, 0, 14, 0, -38),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 96),
                bk(BoneId::HipL, 0, 0, 0, 0, -20, 32),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -36),
                bk(BoneId::HipR, 0, 0, 0, 0, -18, -26),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -18),
            }, 12, kEaseSnapOut};
            c.keyframes[2] = AnimKeyframe{6, {
                bk(BoneId::Pelvis, 10, -7, 0, 0, 32, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 14, -12),
                bk(BoneId::Chest, 0, 0, 0, 0, 16, 0),
                bk(BoneId::Head, 0, 0, 0, 0, -54, 6),
                bk(BoneId::ShoulderR, 0, 0, 0, -48, 0, 90),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 10),
                bk(BoneId::ShoulderL, 0, 0, 0, 12, 0, -34),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 94),
                bk(BoneId::HipL, 0, 0, 0, 0, -20, 30),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -34),
                bk(BoneId::HipR, 0, 0, 0, 0, -18, -24),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -18),
            }, 12, kEaseSmooth};
            c.keyframes[3] = AnimKeyframe{15, {
                bk(BoneId::Pelvis, 0, -2, 0, 0, -6, 0),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 18),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 36),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 18),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 36),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -14),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -12),
            }, 7, kEaseSmooth};
            break;

        case MoveId::ForwardTilt:
            // Martial-arts body-opening side kick: high chamber -> wide hip-open snap -> re-chamber -> plant
            c.keyframe_count = 5;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -6, -8, 0, 0, -26, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 10, 10),
                bk(BoneId::Head, 0, 0, 0, 0, 16, -4),
                bk(BoneId::HipL, 0, 0, 0, -8, 18, 16),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -32),
                bk(BoneId::HipR, 0, 0, 0, 18, 0, 78),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -106),
                bk(BoneId::ShoulderL, 0, 0, 0, -10, 0, 56),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 82),
                bk(BoneId::ShoulderR, 0, 0, 0, 10, 0, -18),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 72),
            }, 11, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{6, {
                bk(BoneId::Pelvis, 8, -6, 0, 0, -48, 0),
                bk(BoneId::Spine, 0, 0, 0, 12, 18, 24),
                bk(BoneId::Chest, 0, 0, 0, 0, 12, 0),
                bk(BoneId::Head, 0, 0, 0, -6, 26, -12),
                bk(BoneId::HipL, 0, 0, 0, -16, 36, 8),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -18),
                bk(BoneId::HipR, 0, 0, 0, 38, 0, 96),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -4),
                bk(BoneId::ShoulderL, 0, 0, 0, -20, 0, -48),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 64),
                bk(BoneId::ShoulderR, 0, 0, 0, 16, 0, 46),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 86),
            }, 12, kEaseSnapOut};
            c.keyframes[2] = AnimKeyframe{10, {
                bk(BoneId::Pelvis, 9, -6, 0, 0, -52, 0),
                bk(BoneId::Spine, 0, 0, 0, 14, 18, 26),
                bk(BoneId::Chest, 0, 0, 0, 0, 12, 0),
                bk(BoneId::Head, 0, 0, 0, -6, 28, -14),
                bk(BoneId::HipL, 0, 0, 0, -18, 38, 8),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -18),
                bk(BoneId::HipR, 0, 0, 0, 42, 0, 96),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -6),
                bk(BoneId::ShoulderL, 0, 0, 0, -22, 0, -52),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 62),
                bk(BoneId::ShoulderR, 0, 0, 0, 16, 0, 48),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 88),
            }, 12, kEaseSmooth};
            c.keyframes[3] = AnimKeyframe{15, {
                bk(BoneId::Pelvis, 2, -6, 0, 0, -22, 0),
                bk(BoneId::Spine, 0, 0, 0, 4, 10, 10),
                bk(BoneId::HipL, 0, 0, 0, -6, 16, 12),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -22),
                bk(BoneId::HipR, 0, 0, 0, 16, 0, 52),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -78),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 18),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 48),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 22),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 52),
            }, 10, kEaseSmooth};
            c.keyframes[4] = AnimKeyframe{23, {
                bk(BoneId::Pelvis, 0, -2, 0, 0, -4, 0),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 10),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -20),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -14),
            }, 4, kEaseSmooth};
            break;

        case MoveId::UpTilt:
            // Coiled crouch -> twisting skyward uppercut
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -22, 0, 0, -22, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 18, -18),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 16),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 96),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, -28),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 68),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 32),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -64),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 26),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -56),
            }, 10, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{6, {
                bk(BoneId::Pelvis, 4, 4, 0, 0, 24, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -22, 16),
                bk(BoneId::Chest, 0, 0, 0, 0, -16, 0),
                bk(BoneId::Head, 0, 0, 0, 0, 12, 14),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 168),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 14),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, -48),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 82),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 8),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -10),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, -12),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -14),
            }, 12, kEaseSnapOut};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 11;
            c.keyframes[2].ease_out = kEaseSmooth;
            c.keyframes[3] = AnimKeyframe{23, {
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 20),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 32),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -12),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -12),
            }, 4, kEaseSmooth};
            break;

        case MoveId::DownTilt:
            // Coiled low crouch -> martial-arts sweeping floor shin-sweep with hip pivot & bracing hand
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -4, -30, 0, 0, 32, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 14, -18),
                bk(BoneId::Head, 0, 0, 0, 0, -38, 12),
                bk(BoneId::HipL, 0, 0, 0, 0, -22, 56),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -108),
                bk(BoneId::HipR, 0, 0, 0, 0, -18, 60),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -112),
                bk(BoneId::ShoulderL, 0, 0, 0, -10, 0, 34),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 72),
                bk(BoneId::ShoulderR, 0, 0, 0, 10, 0, -24),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 62),
            }, 11, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{5, {
                bk(BoneId::Pelvis, 10, -32, 0, 0, -52, 0),
                bk(BoneId::Spine, 0, 0, 0, 10, 22, 14),
                bk(BoneId::Head, 0, 0, 0, -6, 30, -8),
                bk(BoneId::HipL, 0, 0, 0, -14, 30, 56),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -108),
                bk(BoneId::HipR, 0, 0, 0, 40, 0, 88),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -4),
                bk(BoneId::ShoulderL, 0, 0, 0, -26, 0, -56),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 36),
                bk(BoneId::ShoulderR, 0, 0, 0, 16, 0, 44),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 74),
            }, 11, kEaseSnapOut};
            c.keyframes[2] = AnimKeyframe{10, {
                bk(BoneId::Pelvis, 8, -30, 0, 0, -62, 0),
                bk(BoneId::Spine, 0, 0, 0, 12, 26, 12),
                bk(BoneId::Head, 0, 0, 0, -6, 34, -8),
                bk(BoneId::HipL, 0, 0, 0, -14, 36, 56),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -108),
                bk(BoneId::HipR, 0, 0, 0, 48, 0, 82),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -18),
                bk(BoneId::ShoulderL, 0, 0, 0, -24, 0, -52),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 40),
                bk(BoneId::ShoulderR, 0, 0, 0, 16, 0, 42),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 72),
            }, 11, kEaseSmooth};
            c.keyframes[3] = AnimKeyframe{21, {
                bk(BoneId::Pelvis, 0, -12, 0, 0, -10, 0),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 32),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -64),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 26),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -54),
            }, 5, kEaseSmooth};
            break;

        case MoveId::DashAttack:
            // Athletic flying-lunge sprint kick (replaces low backward flop)
            c.keyframe_count = 5;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -4, -12, 0, 0, -24, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 10, -18),
                bk(BoneId::Head, 0, 0, 0, 0, 16, 12),
                bk(BoneId::HipR, 0, 0, 0, 14, 0, 74),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -102),
                bk(BoneId::HipL, 0, 0, 0, 0, 16, -38),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -54),
                bk(BoneId::ShoulderL, 0, 0, 0, -12, 0, -44),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 80),
                bk(BoneId::ShoulderR, 0, 0, 0, 12, 0, 48),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 84),
            }, 11, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{5, {
                bk(BoneId::Pelvis, 14, -14, 0, 0, -36, 0),
                bk(BoneId::Spine, 0, 0, 0, 8, 16, 12),
                bk(BoneId::Chest, 0, 0, 0, 0, 10, 0),
                bk(BoneId::Head, 0, 0, 0, -4, 22, -8),
                bk(BoneId::HipR, 0, 0, 0, 30, 0, 94),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -6),
                bk(BoneId::HipL, 0, 0, 0, -14, 24, -48),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -66),
                bk(BoneId::ShoulderL, 0, 0, 0, -22, 0, -58),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 56),
                bk(BoneId::ShoulderR, 0, 0, 0, 18, 0, 54),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 68),
            }, 12, kEaseSnapOut};
            c.keyframes[2] = AnimKeyframe{13, {
                bk(BoneId::Pelvis, 16, -18, 0, 0, -40, 0),
                bk(BoneId::Spine, 0, 0, 0, 8, 18, 14),
                bk(BoneId::Head, 0, 0, 0, -4, 24, -8),
                bk(BoneId::HipR, 0, 0, 0, 32, 0, 88),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -12),
                bk(BoneId::HipL, 0, 0, 0, -14, 26, -42),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -74),
                bk(BoneId::ShoulderL, 0, 0, 0, -20, 0, -52),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 60),
                bk(BoneId::ShoulderR, 0, 0, 0, 16, 0, 48),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 72),
            }, 11, kEaseSmooth};
            c.keyframes[3] = AnimKeyframe{19, {
                bk(BoneId::Pelvis, 6, -16, 0, 0, -14, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 8, -12),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 36),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -54),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, -24),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -42),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 26),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 56),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, -16),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 48),
            }, 10, kEaseSmooth};
            c.keyframes[4] = AnimKeyframe{27, {
                bk(BoneId::Pelvis, 0, -4, 0, 0, 0, 0),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -16),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -16),
            }, 3, kEaseSmooth};
            break;

        case MoveId::ForwardStrong:
            // Deep coiled haymaker windup -> explosive full-body lunge cross -> follow-through
            c.keyframe_count = 5;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -10, -14, 0, 0, -28, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -16, 10),
                bk(BoneId::Chest, 0, 0, 0, 0, -18, 0),
                bk(BoneId::Head, 0, 0, 0, 0, 56, -4),
                bk(BoneId::ShoulderR, 0, 0, 0, 16, 0, -56),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 108),
                bk(BoneId::ShoulderL, 0, 0, 0, -14, 0, 64),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 68),
                bk(BoneId::HipL, 0, 0, 0, 0, 20, 40),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -52),
                bk(BoneId::HipR, 0, 0, 0, 0, 20, -32),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -38),
            }, 12, kEaseSmooth};
            c.keyframes[1] = AnimKeyframe{7, {
                bk(BoneId::Pelvis, -14, -18, 0, 0, -36, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -20, 12),
                bk(BoneId::Chest, 0, 0, 0, 0, -22, 0),
                bk(BoneId::Head, 0, 0, 0, 0, 68, -4),
                bk(BoneId::ShoulderR, 0, 0, 0, 20, 0, -68),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 114),
                bk(BoneId::ShoulderL, 0, 0, 0, -16, 0, 72),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 58),
                bk(BoneId::HipL, 0, 0, 0, 0, 24, 46),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -58),
                bk(BoneId::HipR, 0, 0, 0, 0, 24, -38),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -44),
            }, 12, kEaseAnticipate};
            c.keyframes[2] = AnimKeyframe{11, {
                bk(BoneId::Pelvis, 18, -12, 0, 0, 32, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 14, -22),
                bk(BoneId::Chest, 0, 0, 0, 0, 18, 0),
                bk(BoneId::Head, 0, 0, 0, 0, -58, 12),
                bk(BoneId::ShoulderR, 0, 0, 0, -50, 0, 96),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 6),
                bk(BoneId::ShoulderL, 0, 0, 0, 18, 0, -58),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 96),
                bk(BoneId::HipL, 0, 0, 0, 0, -22, 48),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -56),
                bk(BoneId::HipR, 0, 0, 0, 0, -22, -44),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -16),
            }, 12, kEaseSnapOut};
            c.keyframes[3] = c.keyframes[2];
            c.keyframes[3].frame = 17;
            c.keyframes[3].ease_out = kEaseSmooth;
            c.keyframes[4] = AnimKeyframe{37, {
                bk(BoneId::Pelvis, 0, -2, 0, 0, 0, 0),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 16),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 28),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 16),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 28),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -14),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -12),
            }, 7, kEaseSmooth};
            break;

        case MoveId::UpStrong:
            // Deep spring crouch -> soaring upward burst
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -28, 0, 0, -16, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -26),
                bk(BoneId::Head, 0, 0, 0, 0, 14, -18),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 46),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -82),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 46),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -82),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, -42),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 82),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, -42),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 82),
            }, 11, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{9, {
                bk(BoneId::Pelvis, 6, 12, 0, 0, 18, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -14, -8),
                bk(BoneId::Head, 0, 12, 0, 0, 0, 15),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 165),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 14),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 138),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 28),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, -8),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -10),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 10),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -14),
            }, 11, kEaseSnapOut};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 14;
            c.keyframes[2].ease_out = kEaseSmooth;
            c.keyframes[3] = AnimKeyframe{37, {
                bk(BoneId::Pelvis, 0, -2, 0, 0, 0, 0),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -12),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -12),
            }, 3, kEaseSmooth};
            break;

        case MoveId::DownStrong:
            // Coiled crouch -> explosive split sweep
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -36, 0, 0, 28, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 16, -18),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 52),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -90),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 52),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -90),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 48),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 76),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, -36),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 76),
            }, 10, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{8, {
                bk(BoneId::Pelvis, 0, -48, 0, 0, -32, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 16, -14),
                bk(BoneId::HipR, 0, 0, 0, 24, 0, 92),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -6),
                bk(BoneId::HipL, 0, 0, 0, -24, 0, -92),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -6),
                bk(BoneId::ShoulderL, 0, 0, 0, -48, 0, 56),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 42),
                bk(BoneId::ShoulderR, 0, 0, 0, 48, 0, -44),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 42),
            }, 10, kEaseSnapOut};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 14;
            c.keyframes[2].ease_out = kEaseSmooth;
            c.keyframes[3] = AnimKeyframe{35, {
                bk(BoneId::Pelvis, 0, -6, 0, 0, 0, 0),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -18),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -18),
            }, 3, kEaseSmooth};
            break;

        case MoveId::NeutralAir:
            // Lingering tucked aerial flying kick!
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Spine, 0, 0, 0, 0, 0, 14),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 58),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -94),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, -14),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -68),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 62),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 74),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, -28),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 74),
            }, 9};
            c.keyframes[1] = AnimKeyframe{4, {
                bk(BoneId::Spine, 0, 0, 0, 0, -18, 22),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 92),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -6),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, -32),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -82),
                bk(BoneId::ShoulderL, 0, 0, 0, -32, 0, -48),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 66),
                bk(BoneId::ShoulderR, 0, 0, 0, 24, 0, 52),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 72),
            }, 9};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 17;
            c.keyframes[3] = AnimKeyframe{29, {
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 18),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -36),
            }, 2};
            break;

        case MoveId::ForwardAir:
            // Coiled airborne dunk punch (high windup with tucked knee -> whip-slam forward!)
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Spine, 0, 0, 0, 0, 22, 18),
                bk(BoneId::Chest, 0, 0, 0, 0, 18, 0),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 162),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 78),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 44),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 68),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 58),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -90),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 22),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -56),
            }, 10};
            c.keyframes[1] = AnimKeyframe{8, {
                bk(BoneId::Spine, 0, 0, 0, 0, -24, -22),
                bk(BoneId::Chest, 0, 0, 0, 0, -26, 0),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 86),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 10),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, -54),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 82),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, -18),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -20),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 32),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -68),
            }, 10};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 13;
            c.keyframes[3] = AnimKeyframe{31, {
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 28),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 36),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -32),
            }, 3};
            break;

        case MoveId::BackAir:
            // Chambered twist -> vicious rear donkey-kick!
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Spine, 0, 0, 0, 0, -24, -12),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 26),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -92),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 42),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -76),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 48),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 74),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 48),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 74),
            }, 9};
            c.keyframes[1] = AnimKeyframe{6, {
                bk(BoneId::Spine, 0, 0, 0, 0, 28, -24),
                bk(BoneId::Head, 0, 0, 0, 0, -28, 0),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, -96),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -8),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 46),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -88),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 62),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 62),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, -34),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 74),
            }, 10};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 12;
            c.keyframes[3] = AnimKeyframe{29, {
                bk(BoneId::HipL, 0, 0, 0, 0, 0, -10),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -32),
            }, 2};
            break;

        case MoveId::UpAir:
            // Overhead bicycle flip-kick!
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -14),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 78),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -92),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, -22),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -64),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, -36),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 68),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, -36),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 68),
            }, 9};
            c.keyframes[1] = AnimKeyframe{5, {
                bk(BoneId::Spine, 0, 0, 0, 0, -14, 28),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 158),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -10),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 24),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -82),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, -52),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 56),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 38),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 62),
            }, 9};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 11;
            c.keyframes[3] = AnimKeyframe{27, {
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 18),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -34),
            }, 2};
            break;

        case MoveId::DownAir:
            // Chambered high knee -> downward meteor drive kick!
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, 8, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, 12),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 68),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -104),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 24),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -76),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 126),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 56),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 126),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 56),
            }, 10};
            c.keyframes[1] = AnimKeyframe{9, {
                bk(BoneId::Pelvis, 0, -6, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -16, -16),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 10),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -6),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, -28),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -76),
                bk(BoneId::ShoulderL, 0, 0, 0, -22, 0, 142),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 28),
                bk(BoneId::ShoulderR, 0, 0, 0, 22, 0, 142),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 28),
            }, 10};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 15;
            c.keyframes[3] = AnimKeyframe{33, {
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 16),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -34),
            }, 2};
            break;

        case MoveId::NeutralSpecial:
            // Coiled side-stance energy draw -> explosive hip-drive launch -> recoil kickback -> settle
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -8, -14, 0, 0, -48, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -16, 10),
                bk(BoneId::Chest, 0, 0, 0, 0, -12, 0),
                bk(BoneId::Head, 0, 0, 0, 0, 64, -6),
                bk(BoneId::ShoulderL, 0, 0, 0, 18, 0, -34),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 102),
                bk(BoneId::ShoulderR, 0, 0, 0, 12, 0, -44),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 108),
                bk(BoneId::HipL, 0, 0, 0, 0, 28, 34),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -48),
                bk(BoneId::HipR, 0, 0, 0, 0, 28, -26),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -38),
            }, 12, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{12, {
                bk(BoneId::Pelvis, 14, -10, 0, 0, 24, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 12, -16),
                bk(BoneId::Chest, 0, 0, 0, 0, 10, 0),
                bk(BoneId::Head, 0, 0, 0, 0, -42, 10),
                bk(BoneId::ShoulderL, 0, 0, 0, -18, 0, 92),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 10),
                bk(BoneId::ShoulderR, 0, 0, 0, -32, 0, 96),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 8),
                bk(BoneId::HipL, 0, 0, 0, 0, -18, 40),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -48),
                bk(BoneId::HipR, 0, 0, 0, 0, -18, -36),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -20),
            }, 12, kEaseSnapOut};
            c.keyframes[2] = AnimKeyframe{17, {
                bk(BoneId::Pelvis, 4, -15, 0, 0, 12, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 6, 12),
                bk(BoneId::Head, 0, 0, 0, 0, -18, -6),
                bk(BoneId::ShoulderL, 0, 0, 0, -10, 0, 110),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 28),
                bk(BoneId::ShoulderR, 0, 0, 0, -20, 0, 112),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 26),
                bk(BoneId::HipL, 0, 0, 0, 0, -10, 32),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -44),
                bk(BoneId::HipR, 0, 0, 0, 0, -10, -26),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -34),
            }, 11, kEaseSmooth};
            c.keyframes[3] = AnimKeyframe{31, {
                bk(BoneId::Pelvis, 0, -2, 0, 0, 0, 0),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 18),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 32),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 18),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 32),
            }, 5, kEaseSmooth};
            break;

        case MoveId::SideSpecial:
            // Explosive forward lunge strike (Deflect Sweep / Power Rush / Flash Dash / Hammer)
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -8, -14, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 28, -16),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, -52),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 92),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 52),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 74),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 42),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -58),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, -34),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -42),
            }, 10};
            c.keyframes[1] = AnimKeyframe{7, {
                bk(BoneId::Pelvis, 16, -10, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -32, -32),
                bk(BoneId::Chest, 0, 0, 0, 0, -22, 0),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 118),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 14),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, -64),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 88),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 48),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -64),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, -48),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -32),
            }, 11};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 15;
            c.keyframes[3] = AnimKeyframe{27, {
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 18),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 32),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -18),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -18),
            }, 4};
            break;

        case MoveId::UpSpecial:
            // Rising aerial spiral uppercut!
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -18, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 22, -16),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 24),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 102),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 38),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -72),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 22),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -56),
            }, 8};
            c.keyframes[1] = AnimKeyframe{5, {
                bk(BoneId::Spine, 0, 0, 0, 0, -26, 8),
                bk(BoneId::Chest, 0, 0, 0, 0, -18, 0),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 174),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 12),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, -48),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 92),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 68),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -104),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, -16),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -24),
            }, 10};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 19;
            c.keyframes[3] = AnimKeyframe{33, {
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 125),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 36),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 24),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -48),
            }, 4};
            break;

        case MoveId::DownSpecial:
            // Cyclone / Radial Burst / Dive Kick dynamic body pose
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -20, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -16),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -56),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -56),
            }, 4};
            c.keyframes[1] = AnimKeyframe{6, {
                bk(BoneId::Pelvis, 6, -14, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -22),
                bk(BoneId::Chest, 0, 0, 0, 0, 95, 0),
                bk(BoneId::ShoulderL, 0, 0, 0, -82, 0, 20),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 34),
                bk(BoneId::ShoulderR, 0, 0, 0, 82, 0, 20),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 34),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 74),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -18),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, -28),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -64),
            }, 11};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 15;
            c.keyframes[3] = AnimKeyframe{27, {
                bk(BoneId::Pelvis, 0, -2, 0, 0, 0, 0),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -16),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -16),
            }, 3};
            break;

        case MoveId::LedgeAttack:
            // Vault off the edge -> rising diagonal slash lunge onto the deck -> settle
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -8, -34, 0, 0, -38, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -14, -22),
                bk(BoneId::Head, 0, 0, 0, 0, 44, 10),
                bk(BoneId::ShoulderR, 0, 0, 0, 16, 0, -44),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 98),
                bk(BoneId::ShoulderL, 0, 0, 0, -14, 0, 56),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 78),
                bk(BoneId::HipL, 0, 0, 0, 0, 22, 54),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -96),
                bk(BoneId::HipR, 0, 0, 0, 0, 22, 46),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -88),
            }, 11, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{8, {
                bk(BoneId::Pelvis, 18, -4, 0, 0, 38, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 16, -16),
                bk(BoneId::Chest, 0, 0, 0, 0, 14, 0),
                bk(BoneId::Head, 0, 0, 0, 0, -56, 10),
                bk(BoneId::ShoulderR, 0, 0, 0, -42, 0, 112),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 10),
                bk(BoneId::ShoulderL, 0, 0, 0, 16, 0, -62),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 74),
                bk(BoneId::HipL, 0, 0, 0, 0, -24, 42),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -48),
                bk(BoneId::HipR, 0, 0, 0, 0, -22, -38),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -24),
            }, 12, kEaseSnapOut};
            c.keyframes[2] = AnimKeyframe{14, {
                bk(BoneId::Pelvis, 10, -10, 0, 0, 26, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 12, -10),
                bk(BoneId::Head, 0, 0, 0, 0, -34, 6),
                bk(BoneId::ShoulderR, 0, 0, 0, -30, 0, 128),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 24),
                bk(BoneId::ShoulderL, 0, 0, 0, 10, 0, -42),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 62),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -30),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -24),
            }, 9, kEaseSmooth};
            c.keyframes[3] = AnimKeyframe{25, {
                bk(BoneId::Pelvis, 0, -2, 0, 0, 0, 0),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 16),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 28),
            }, 3, kEaseSmooth};
            break;

        case MoveId::Grab:
            // Fast lunging pincer snatch -> whiff over-extension dip -> recoil
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -6, -12, 0, 0, -24, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -12, -10),
                bk(BoneId::Head, 0, 0, 0, 0, 32, 6),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 22),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 86),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 28),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 84),
                bk(BoneId::HipL, 0, 0, 0, 0, 16, 26),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -38),
                bk(BoneId::HipR, 0, 0, 0, 0, 16, -20),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -32),
            }, 11, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{6, {
                bk(BoneId::Pelvis, 16, -14, 0, 0, 26, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 12, -24),
                bk(BoneId::Head, 0, 0, 0, 0, -34, 14),
                bk(BoneId::ShoulderR, 0, 0, 0, -24, 0, 98),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 16),
                bk(BoneId::ShoulderL, 0, 0, 0, 12, 0, 84),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 28),
                bk(BoneId::HipL, 0, 0, 0, 0, -18, 42),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -52),
                bk(BoneId::HipR, 0, 0, 0, 0, -18, -36),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -26),
            }, 11, kEaseSnapOut};
            c.keyframes[2] = AnimKeyframe{11, {
                bk(BoneId::Pelvis, 12, -18, 0, 0, 22, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 10, -26),
                bk(BoneId::Head, 0, 0, 0, 0, -28, 12),
                bk(BoneId::ShoulderR, 0, 0, 0, -18, 0, 74),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 32),
                bk(BoneId::ShoulderL, 0, 0, 0, 10, 0, 68),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 38),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -48),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -30),
            }, 9, kEaseSmooth};
            c.keyframes[3] = AnimKeyframe{23, {
                bk(BoneId::Pelvis, 0, -2, 0, 0, 0, 0),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 18),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 30),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 18),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 30),
            }, 5, kEaseSmooth};
            break;

        case MoveId::ForwardThrow:
            // Two-handed hip-pivot judo heave with explosive rotational follow-through
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -10, -16, 0, 0, -50, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -18, 14),
                bk(BoneId::Head, 0, 0, 0, 0, 58, -6),
                bk(BoneId::ShoulderR, 0, 0, 0, 14, 0, 42),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 84),
                bk(BoneId::ShoulderL, 0, 0, 0, -10, 0, 38),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 88),
                bk(BoneId::HipL, 0, 0, 0, 0, 32, 38),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -54),
                bk(BoneId::HipR, 0, 0, 0, 0, 32, -24),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -44),
            }, 11, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{8, {
                bk(BoneId::Pelvis, 16, -8, 0, 0, 44, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 20, -22),
                bk(BoneId::Chest, 0, 0, 0, 0, 14, 0),
                bk(BoneId::Head, 0, 0, 0, 0, -62, 12),
                bk(BoneId::ShoulderR, 0, 0, 0, -38, 0, 112),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 10),
                bk(BoneId::ShoulderL, 0, 0, 0, -24, 0, 104),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 16),
                bk(BoneId::HipL, 0, 0, 0, 0, -28, 44),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -48),
                bk(BoneId::HipR, 0, 0, 0, 0, -26, -42),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -20),
            }, 12, kEaseSnapOut};
            c.keyframes[2] = AnimKeyframe{13, {
                bk(BoneId::Pelvis, 12, -6, 0, 0, 54, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 20, -14),
                bk(BoneId::Head, 0, 0, 0, 0, -64, 8),
                bk(BoneId::ShoulderR, 0, 0, 0, -36, 0, 126),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 18),
                bk(BoneId::ShoulderL, 0, 0, 0, -22, 0, 118),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 22),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -32),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -18),
            }, 9, kEaseSmooth};
            c.keyframes[3] = AnimKeyframe{19, {
                bk(BoneId::Pelvis, 0, -2, 0, 0, 0, 0),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 16),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 28),
            }, 3, kEaseSmooth};
            break;

        case MoveId::BackThrow:
            // Full reverse-pivot overhead suplex sling!
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 4, -14, 0, 0, 42, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 16, -16),
                bk(BoneId::Head, 0, 0, 0, 0, -48, 8),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 84),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 48),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 84),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 48),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -42),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -42),
            }, 9, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{9, {
                bk(BoneId::Pelvis, -12, -8, 0, 0, -64, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -24, 24),
                bk(BoneId::Head, 0, 0, 0, 0, 62, -10),
                bk(BoneId::ShoulderL, 0, 0, 0, 24, 0, -104),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 14),
                bk(BoneId::ShoulderR, 0, 0, 0, -18, 0, -86),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 20),
                bk(BoneId::HipR, 0, 0, 0, 0, 36, 40),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -46),
                bk(BoneId::HipL, 0, 0, 0, 0, 36, -34),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -28),
            }, 11, kEaseSnapOut};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 13;
            c.keyframes[2].ease_out = kEaseSmooth;
            c.keyframes[3] = AnimKeyframe{21, {
                bk(BoneId::Pelvis, 0, -2, 0, 0, 0, 0),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 12),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 12),
            }, 3, kEaseSmooth};
            break;

        case MoveId::UpThrow:
            // Deep coiled squat -> explosive twisting skyward heave!
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -26, 0, 0, -24, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -12, -24),
                bk(BoneId::Head, 0, 0, 0, 0, 28, 10),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 56),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 72),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 56),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 72),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 46),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -82),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 46),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -82),
            }, 11, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{8, {
                bk(BoneId::Pelvis, 2, 12, 0, 0, 26, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 12, 18),
                bk(BoneId::Head, 0, 0, 0, 0, -26, 22),
                bk(BoneId::ShoulderL, 0, 0, 0, -14, 0, 170),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 12),
                bk(BoneId::ShoulderR, 0, 0, 0, 14, 0, 170),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 12),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -8),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -8),
            }, 9, kEaseSnapOut};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 12;
            c.keyframes[2].ease_out = kEaseSmooth;
            c.keyframes[3] = AnimKeyframe{21, {
                bk(BoneId::Pelvis, 0, -2, 0, 0, 0, 0),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 18),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 18),
            }, 3, kEaseSmooth};
            break;

        case MoveId::DownThrow:
            // Rotational overhead hoist -> thunderous slam into the floor!
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -4, 8, 0, 0, -26, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -12, 20),
                bk(BoneId::Head, 0, 0, 0, 0, 28, 12),
                bk(BoneId::ShoulderL, 0, 0, 0, -12, 0, 158),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 48),
                bk(BoneId::ShoulderR, 0, 0, 0, 12, 0, 158),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 48),
            }, 7, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{10, {
                bk(BoneId::Pelvis, 10, -38, 0, 0, 36, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 16, -38),
                bk(BoneId::Head, 0, 0, 0, 0, -38, 18),
                bk(BoneId::ShoulderL, 0, 0, 0, -14, 0, 40),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 22),
                bk(BoneId::ShoulderR, 0, 0, 0, -22, 0, 40),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 22),
                bk(BoneId::HipL, 0, 0, 0, 0, -22, 56),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -96),
                bk(BoneId::HipR, 0, 0, 0, 0, -22, 42),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -82),
            }, 11, kEaseSnapOut};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 14;
            c.keyframes[2].ease_out = kEaseSmooth;
            c.keyframes[3] = AnimKeyframe{23, {
                bk(BoneId::Pelvis, 0, -4, 0, 0, 0, 0),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -16),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -16),
            }, 3, kEaseSmooth};
            break;

        default:
            break;
    }
    return c;
}

[[nodiscard]] constexpr AnimClip clip_for_state(AnimStyle style, ActionState state, MoveId move) noexcept {
    if (state == ActionState::Attack || state == ActionState::Grab || state == ActionState::LedgeAttack) {
        return clip_for_move(style, move);
    }

    AnimClip c{};
    switch (state) {
        case ActionState::Walk:
            if (style == AnimStyle::FluxHydro) {
                // Darting low-profile speedster stride
                c.loop = 1;
                c.keyframe_count = 3;
                c.keyframes[0] = AnimKeyframe{0, {
                    bk(BoneId::Pelvis, 0, -6, 0, 0, 0, 0),
                    bk(BoneId::Spine, 0, 0, 0, 0, 0, -22),
                    bk(BoneId::Head, 0, 0, 0, 0, 0, 18),
                    bk(BoneId::HipR, 0, 0, 0, 0, 0, 44),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -34),
                    bk(BoneId::HipL, 0, 0, 0, 0, 0, -38),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -32),
                    bk(BoneId::ShoulderR, 0, 0, 0, 18, 0, -38),
                    bk(BoneId::ShoulderL, 0, 0, 0, -18, 0, 34),
                }, 9, kEaseSmooth};
                c.keyframes[1] = AnimKeyframe{11, {
                    bk(BoneId::Pelvis, 0, 2, 0, 0, 0, 0),
                    bk(BoneId::Spine, 0, 0, 0, 0, 0, -18),
                    bk(BoneId::HipR, 0, 0, 0, 0, 0, -38),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -32),
                    bk(BoneId::HipL, 0, 0, 0, 0, 0, 44),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -34),
                    bk(BoneId::ShoulderR, 0, 0, 0, 18, 0, 34),
                    bk(BoneId::ShoulderL, 0, 0, 0, -18, 0, -38),
                }, 8, kEaseSmooth};
                c.keyframes[2] = c.keyframes[0];
                c.keyframes[2].frame = 22;
                break;
            }
            if (style == AnimStyle::FluxBio) {
                // Poised floating midrange whip-caster glide
                c.loop = 1;
                c.keyframe_count = 3;
                c.keyframes[0] = AnimKeyframe{0, {
                    bk(BoneId::Pelvis, 0, -2, 0, 0, 0, 0),
                    bk(BoneId::Spine, 0, 0, 0, 0, 10, -8),
                    bk(BoneId::HipR, 0, 0, 0, 0, 0, 28),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -16),
                    bk(BoneId::HipL, 0, 0, 0, 0, 0, -24),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -20),
                    bk(BoneId::ShoulderR, 0, 0, 0, -14, 0, 24),
                    bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 44),
                    bk(BoneId::ShoulderL, 0, 0, 0, 16, 0, -16),
                }, 9, kEaseSmooth};
                c.keyframes[1] = AnimKeyframe{15, {
                    bk(BoneId::Pelvis, 0, 3, 0, 0, 0, 0),
                    bk(BoneId::Spine, 0, 0, 0, 0, -10, -6),
                    bk(BoneId::HipR, 0, 0, 0, 0, 0, -24),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -20),
                    bk(BoneId::HipL, 0, 0, 0, 0, 0, 28),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -16),
                    bk(BoneId::ShoulderR, 0, 0, 0, -10, 0, -16),
                    bk(BoneId::ShoulderL, 0, 0, 0, 18, 0, 24),
                    bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 44),
                }, 9, kEaseSmooth};
                c.keyframes[2] = c.keyframes[0];
                c.keyframes[2].frame = 30;
                break;
            }
            if (style == AnimStyle::FluxPyro) {
                // Towering heavy stomping stride
                c.loop = 1;
                c.keyframe_count = 3;
                c.keyframes[0] = AnimKeyframe{0, {
                    bk(BoneId::Pelvis, 0, -6, 0, 0, -8, 0),
                    bk(BoneId::Spine, 0, 0, 0, 0, 10, -8),
                    bk(BoneId::HipR, 0, 0, 0, 0, 0, 30),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -26),
                    bk(BoneId::HipL, 0, 0, 0, 0, 0, -26),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -18),
                    bk(BoneId::ShoulderR, 0, 0, 0, 20, 0, -18),
                    bk(BoneId::ShoulderL, 0, 0, 0, -20, 0, 24),
                }, 8, kEaseSmooth};
                c.keyframes[1] = AnimKeyframe{18, {
                    bk(BoneId::Pelvis, 0, -2, 0, 0, 8, 0),
                    bk(BoneId::Spine, 0, 0, 0, 0, -10, -8),
                    bk(BoneId::HipR, 0, 0, 0, 0, 0, -26),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -18),
                    bk(BoneId::HipL, 0, 0, 0, 0, 0, 30),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -26),
                    bk(BoneId::ShoulderR, 0, 0, 0, 20, 0, 24),
                    bk(BoneId::ShoulderL, 0, 0, 0, -20, 0, -18),
                }, 8, kEaseSmooth};
                c.keyframes[2] = c.keyframes[0];
                c.keyframes[2].frame = 36;
                break;
            }
            if (style == AnimStyle::Architect) {
                // Mischievous compact builder jaunty stride
                c.loop = 1;
                c.keyframe_count = 5;
                c.keyframes[0] = AnimKeyframe{0, {
                    bk(BoneId::Pelvis, 0, -5, 0, 0, 0, 0),
                    bk(BoneId::Spine, 0, 0, 0, 0, 0, -10),
                    bk(BoneId::Head, 0, 0, 0, 0, 8, 8),
                    bk(BoneId::HipR, 0, 0, 0, 0, 0, 32),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -22),
                    bk(BoneId::HipL, 0, 0, 0, 0, 0, -26),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -28),
                    bk(BoneId::ShoulderL, 0, 0, 0, -12, 0, 36),
                    bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 48),
                    bk(BoneId::ShoulderR, 0, 0, 0, 12, 0, -28),
                    bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 42),
                }, 11, kEaseSmooth};
                c.keyframes[1] = AnimKeyframe{7, {
                    bk(BoneId::Pelvis, 0, 2, 0, 0, 0, 0),
                    bk(BoneId::Spine, 0, 0, 0, 0, 0, -6),
                    bk(BoneId::HipR, 0, 0, 0, 0, 0, 6),
                    bk(BoneId::HipL, 0, 0, 0, 0, 0, 22),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -52),
                    bk(BoneId::ShoulderL, 0, 0, 0, -8, 0, 12),
                    bk(BoneId::ShoulderR, 0, 0, 0, 8, 0, 12),
                }, 7, kEaseSmooth};
                c.keyframes[2] = AnimKeyframe{14, {
                    bk(BoneId::Pelvis, 0, -5, 0, 0, 0, 0),
                    bk(BoneId::Spine, 0, 0, 0, 0, 0, -10),
                    bk(BoneId::Head, 0, 0, 0, 0, -8, 8),
                    bk(BoneId::HipR, 0, 0, 0, 0, 0, -26),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -28),
                    bk(BoneId::HipL, 0, 0, 0, 0, 0, 32),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -22),
                    bk(BoneId::ShoulderL, 0, 0, 0, -12, 0, -28),
                    bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 42),
                    bk(BoneId::ShoulderR, 0, 0, 0, 12, 0, 36),
                    bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 48),
                }, 11, kEaseSmooth};
                c.keyframes[3] = AnimKeyframe{21, {
                    bk(BoneId::Pelvis, 0, 2, 0, 0, 0, 0),
                    bk(BoneId::Spine, 0, 0, 0, 0, 0, -6),
                    bk(BoneId::HipR, 0, 0, 0, 0, 0, 22),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -52),
                    bk(BoneId::HipL, 0, 0, 0, 0, 0, 6),
                    bk(BoneId::ShoulderL, 0, 0, 0, -8, 0, 12),
                    bk(BoneId::ShoulderR, 0, 0, 0, 8, 0, 12),
                }, 7, kEaseSmooth};
                c.keyframes[4] = c.keyframes[0];
                c.keyframes[4].frame = 28;
                break;
            }
            c.loop = 1;
            c.keyframe_count = 5;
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
            if (style == AnimStyle::FluxHydro) {
                // Crouched darting sprint leaning sharply forward with swept blades
                c.loop = 1;
                c.keyframe_count = 3;
                c.keyframes[0] = AnimKeyframe{0, {
                    bk(BoneId::Pelvis, 0, -12, 0, 0, 0, 0),
                    bk(BoneId::Spine, 0, 0, 0, 0, 0, -34),
                    bk(BoneId::Head, 0, 0, 0, 0, 0, 28),
                    bk(BoneId::HipR, 0, 0, 0, 0, 0, 68),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -56),
                    bk(BoneId::HipL, 0, 0, 0, 0, 0, -54),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -68),
                    bk(BoneId::ShoulderR, 0, 0, 0, 22, 0, -64),
                    bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 24),
                    bk(BoneId::ShoulderL, 0, 0, 0, -22, 0, -52),
                    bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 28),
                }, 11, kEaseSmooth};
                c.keyframes[1] = AnimKeyframe{7, {
                    bk(BoneId::Pelvis, 0, -4, 0, 0, 0, 0),
                    bk(BoneId::Spine, 0, 0, 0, 0, 0, -30),
                    bk(BoneId::Head, 0, 0, 0, 0, 0, 24),
                    bk(BoneId::HipR, 0, 0, 0, 0, 0, -54),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -68),
                    bk(BoneId::HipL, 0, 0, 0, 0, 0, 68),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -56),
                    bk(BoneId::ShoulderR, 0, 0, 0, 22, 0, -52),
                    bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 28),
                    bk(BoneId::ShoulderL, 0, 0, 0, -22, 0, -64),
                    bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 24),
                }, 11, kEaseSmooth};
                c.keyframes[2] = c.keyframes[0];
                c.keyframes[2].frame = 14;
                break;
            }
            if (style == AnimStyle::FluxBio) {
                c.loop = 1;
                c.keyframe_count = 3;
                c.keyframes[0] = AnimKeyframe{0, {
                    bk(BoneId::Pelvis, 0, -6, 0, 0, 0, 0),
                    bk(BoneId::Spine, 0, 0, 0, 0, -10, -20),
                    bk(BoneId::Head, 0, 0, 0, 0, 8, 14),
                    bk(BoneId::HipR, 0, 0, 0, 0, 0, 52),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -44),
                    bk(BoneId::HipL, 0, 0, 0, 0, 0, -44),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -52),
                    bk(BoneId::ShoulderR, 0, 0, 0, 18, 0, 42),
                    bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 64),
                    bk(BoneId::ShoulderL, 0, 0, 0, -18, 0, -34),
                }, 10, kEaseSmooth};
                c.keyframes[1] = AnimKeyframe{10, {
                    bk(BoneId::Pelvis, 0, 2, 0, 0, 0, 0),
                    bk(BoneId::Spine, 0, 0, 0, 0, 10, -18),
                    bk(BoneId::HipR, 0, 0, 0, 0, 0, -44),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -52),
                    bk(BoneId::HipL, 0, 0, 0, 0, 0, 52),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -44),
                    bk(BoneId::ShoulderR, 0, 0, 0, 18, 0, -34),
                    bk(BoneId::ShoulderL, 0, 0, 0, -18, 0, 42),
                    bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 64),
                }, 9, kEaseSmooth};
                c.keyframes[2] = c.keyframes[0];
                c.keyframes[2].frame = 20;
                break;
            }
            if (style == AnimStyle::FluxPyro) {
                c.loop = 1;
                c.keyframe_count = 3;
                c.keyframes[0] = AnimKeyframe{0, {
                    bk(BoneId::Pelvis, 0, -10, 0, 0, 0, 0),
                    bk(BoneId::Spine, 0, 0, 0, 0, -12, -26),
                    bk(BoneId::Head, 0, 0, 0, 0, 6, 18),
                    bk(BoneId::HipR, 0, 0, 0, 0, 0, 56),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -48),
                    bk(BoneId::HipL, 0, 0, 0, 0, 0, -46),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -52),
                    bk(BoneId::ShoulderR, 0, 0, 0, 26, 0, -42),
                    bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 58),
                    bk(BoneId::ShoulderL, 0, 0, 0, -26, 0, 52),
                    bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 64),
                }, 11, kEaseSmooth};
                c.keyframes[1] = AnimKeyframe{11, {
                    bk(BoneId::Pelvis, 0, -1, 0, 0, 0, 0),
                    bk(BoneId::Spine, 0, 0, 0, 0, 12, -22),
                    bk(BoneId::HipR, 0, 0, 0, 0, 0, -46),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -52),
                    bk(BoneId::HipL, 0, 0, 0, 0, 0, 56),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -48),
                    bk(BoneId::ShoulderR, 0, 0, 0, 26, 0, 52),
                    bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 64),
                    bk(BoneId::ShoulderL, 0, 0, 0, -26, 0, -42),
                    bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 58),
                }, 10, kEaseSmooth};
                c.keyframes[2] = c.keyframes[0];
                c.keyframes[2].frame = 22;
                break;
            }
            if (style == AnimStyle::Architect) {
                // Energetic compact builder hustle
                c.loop = 1;
                c.keyframe_count = 3;
                c.keyframes[0] = AnimKeyframe{0, {
                    bk(BoneId::Pelvis, 0, -8, 0, 0, 0, 0),
                    bk(BoneId::Spine, 0, 0, 0, 0, 0, -24),
                    bk(BoneId::Head, 0, 0, 0, 0, 10, 18),
                    bk(BoneId::HipR, 0, 0, 0, 0, 0, 62),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -54),
                    bk(BoneId::HipL, 0, 0, 0, 0, 0, -48),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -62),
                    bk(BoneId::ShoulderL, 0, 0, 0, -14, 0, 56),
                    bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 88),
                    bk(BoneId::ShoulderR, 0, 0, 0, 14, 0, -48),
                    bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 76),
                }, 11, kEaseSmooth};
                c.keyframes[1] = AnimKeyframe{9, {
                    bk(BoneId::Pelvis, 0, 4, 0, 0, 0, 0),
                    bk(BoneId::Spine, 0, 0, 0, 0, 0, -20),
                    bk(BoneId::Head, 0, 0, 0, 0, -10, 14),
                    bk(BoneId::HipR, 0, 0, 0, 0, 0, -48),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -62),
                    bk(BoneId::HipL, 0, 0, 0, 0, 0, 62),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -54),
                    bk(BoneId::ShoulderL, 0, 0, 0, -14, 0, -48),
                    bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 76),
                    bk(BoneId::ShoulderR, 0, 0, 0, 14, 0, 56),
                    bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 88),
                }, 11, kEaseSmooth};
                c.keyframes[2] = c.keyframes[0];
                c.keyframes[2].frame = 18;
                break;
            }
            c.loop = 1;
            c.keyframe_count = 5;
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
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 26),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 62),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 26),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 62),
            }, 10};
            break;

        case ActionState::Jumpsquat:
            // Coiled spring crouch with swept-back arms ready to explode upward
            c.keyframe_count = 2;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -14, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -14),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 26),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -48),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 26),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -48),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, -24),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 48),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, -24),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 48),
            }, 10};
            c.keyframes[1] = AnimKeyframe{3, {
                bk(BoneId::Pelvis, 0, -32, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -24),
                bk(BoneId::Head, 0, 0, 0, 0, 0, 14),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 46),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -82),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 46),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -82),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, -46),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 74),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, -46),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 74),
            }, 11};
            break;

        case ActionState::Landing:
            // Impact absorption compression -> spring back up
            c.keyframe_count = 2;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -30, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -22),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 44),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -78),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 44),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -78),
                bk(BoneId::ShoulderL, 0, 0, 0, -28, 0, 26),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 56),
                bk(BoneId::ShoulderR, 0, 0, 0, 28, 0, 26),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 56),
            }, 10};
            c.keyframes[1] = AnimKeyframe{7, {
                bk(BoneId::Pelvis, 0, -6, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -6),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 12),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -20),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 12),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -20),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 18),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 30),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 18),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 30),
            }, 10};
            break;

        case ActionState::Jump:
            if (style == AnimStyle::FluxPyro) {
                // Winged heavy ascending flap
                c.keyframe_count = 3;
                c.keyframes[0] = AnimKeyframe{0, {
                    bk(BoneId::Pelvis, 0, 6, 0, 0, 0, 0),
                    bk(BoneId::Spine, 0, 0, 0, 0, 0, 16),
                    bk(BoneId::ShoulderL, 0, 0, 0, -42, 0, 118),
                    bk(BoneId::ShoulderR, 0, 0, 0, 42, 0, 118),
                    bk(BoneId::HipR, 0, 0, 0, 0, 0, 42),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -68),
                }, 6, kEaseSnapOut};
                c.keyframes[1] = AnimKeyframe{10, {
                    bk(BoneId::Pelvis, 0, 2, 0, 0, 0, 0),
                    bk(BoneId::Spine, 0, 0, 0, 0, 0, -6),
                    bk(BoneId::ShoulderL, 0, 0, 0, -34, 0, 62),
                    bk(BoneId::ShoulderR, 0, 0, 0, 34, 0, 62),
                    bk(BoneId::HipL, 0, 0, 0, 0, 0, 28),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -54),
                }, 6, kEaseSmooth};
                c.keyframes[2] = AnimKeyframe{20, {
                    bk(BoneId::ShoulderL, 0, 0, 0, -28, 0, 96),
                    bk(BoneId::ShoulderR, 0, 0, 0, 28, 0, 96),
                }, 2, kEaseSmooth};
                break;
            }
            if (style == AnimStyle::Architect) {
                // Playful compact builder hop with buoyant arms
                c.keyframe_count = 3;
                c.keyframes[0] = AnimKeyframe{0, {
                    bk(BoneId::Pelvis, 0, 6, 0, 0, 0, 0),
                    bk(BoneId::Spine, 0, 0, 0, 0, 0, 12),
                    bk(BoneId::HipR, 0, 0, 0, 0, 0, 70),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -100),
                    bk(BoneId::HipL, 0, 0, 0, 0, 0, -14),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -26),
                    bk(BoneId::ShoulderL, 0, 0, 0, -28, 0, 134),
                    bk(BoneId::ShoulderR, 0, 0, 0, 28, 0, 142),
                }, 8};
                c.keyframes[1] = AnimKeyframe{9, {
                    bk(BoneId::Pelvis, 0, 2, 0, 0, 0, 0),
                    bk(BoneId::HipR, 0, 0, 0, 0, 0, 48),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -82),
                    bk(BoneId::HipL, 0, 0, 0, 0, 0, 34),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -70),
                    bk(BoneId::ShoulderL, 0, 0, 0, -34, 0, 108),
                    bk(BoneId::ShoulderR, 0, 0, 0, 34, 0, 108),
                }, 7};
                c.keyframes[2] = AnimKeyframe{18, {
                    bk(BoneId::HipR, 0, 0, 0, 0, 0, 22),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -44),
                    bk(BoneId::ShoulderL, 0, 0, 0, -24, 0, 118),
                    bk(BoneId::ShoulderR, 0, 0, 0, 24, 0, 118),
                }, 4};
                break;
            }
            // Explosive upward launch -> athletic tucked airborne apex -> poised crest!
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, 8, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -10, 8),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 62),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -88),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, -16),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -18),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 138),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 34),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 148),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 26),
            }, 10};
            c.keyframes[1] = AnimKeyframe{9, {
                bk(BoneId::Pelvis, 0, 2, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -14),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 58),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -96),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 36),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -76),
                bk(BoneId::ShoulderL, 0, 0, 0, -16, 0, 96),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 66),
                bk(BoneId::ShoulderR, 0, 0, 0, 16, 0, 96),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 66),
            }, 10};
            c.keyframes[2] = AnimKeyframe{20, {
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -6),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 30),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -56),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 12),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -40),
                bk(BoneId::ShoulderL, 0, 0, 0, -18, 0, 124),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 42),
                bk(BoneId::ShoulderR, 0, 0, 0, 18, 0, 124),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 42),
            }, 9};
            break;

        case ActionState::Fall:
            c.keyframe_count = 1;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -8),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 26),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -46),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, -12),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -32),
                bk(BoneId::ShoulderL, 0, 0, 0, -22, 0, 132),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 36),
                bk(BoneId::ShoulderR, 0, 0, 0, 22, 0, 132),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 36),
            }, 9};
            break;

        case ActionState::AirDodge:
            // Tight aerodynamic tucked evasive curl
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -10, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 18, -28),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 68),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -110),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 68),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -110),
                bk(BoneId::ShoulderL, 0, 0, 0, 22, 0, 72),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 108),
                bk(BoneId::ShoulderR, 0, 0, 0, -22, 0, 72),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 108),
            }, 10};
            c.keyframes[1] = c.keyframes[0];
            c.keyframes[1].frame = 16;
            c.keyframes[2] = AnimKeyframe{25, {
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -10),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 24),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -48),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 18),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -44),
            }, 5};
            break;

        case ActionState::SpotDodge:
            // Sharp Z-axis torso sidestep weave
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -16, -14, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 56, -16),
                bk(BoneId::Chest, 0, 0, 0, 0, 22, 0),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 32),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -56),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 24),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -48),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 52),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 96),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, -32),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 92),
            }, 11};
            c.keyframes[1] = c.keyframes[0];
            c.keyframes[1].frame = 14;
            c.keyframes[2] = AnimKeyframe{21, {
                bk(BoneId::Pelvis, 0, -2, 0, 0, 0, 0),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -14),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -14),
            }, 3};
            break;

        case ActionState::Shield:
            c.keyframe_count = 1;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -15, 0, 0, 0, 0),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -34),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -34),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 65),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 75),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 65),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 75),
            }, 7};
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
            // Sharp compressed impact crunch during hitstop
            c.keyframe_count = 1;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -10, -10, 0, 0, -28, 12),
                bk(BoneId::Spine, 0, 0, 0, 0, 12, 26),
                bk(BoneId::Head, 0, 0, 0, 0, 14, 26),
                bk(BoneId::ShoulderL, 0, 0, 0, -28, 0, 138),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 42),
                bk(BoneId::ShoulderR, 0, 0, 0, 28, 0, 132),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 46),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 32),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -58),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 18),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -48),
            }, 11, kEaseSnapOut};
            break;

        case ActionState::Hitstun:
            // Dynamic multi-frame whiplash & airborne reeling tumble loop
            c.loop = 1;
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -8, -4, 0, 0, -30, 24),
                bk(BoneId::Spine, 0, 0, 0, 0, 14, 28),
                bk(BoneId::Head, 0, 0, 0, 0, 12, 24),
                bk(BoneId::ShoulderL, 0, 0, 0, -34, 0, 144),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 34),
                bk(BoneId::ShoulderR, 0, 0, 0, 32, 0, 128),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 44),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 44),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -64),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, -18),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -36),
            }, 11, kEaseSnapOut};
            c.keyframes[1] = AnimKeyframe{7, {
                bk(BoneId::Pelvis, 4, -10, 0, 0, 26, -16),
                bk(BoneId::Spine, 0, 0, 0, 0, -16, -22),
                bk(BoneId::Head, 0, 0, 0, 0, -12, -14),
                bk(BoneId::ShoulderL, 0, 0, 0, -18, 0, 56),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 88),
                bk(BoneId::ShoulderR, 0, 0, 0, 24, 0, 152),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 26),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, -24),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -48),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 56),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -86),
            }, 11, kEaseSmooth};
            c.keyframes[2] = AnimKeyframe{15, {
                bk(BoneId::Pelvis, -4, -6, 0, 0, -22, 18),
                bk(BoneId::Spine, 0, 0, 0, 0, 10, 22),
                bk(BoneId::Head, 0, 0, 0, 0, 8, 18),
                bk(BoneId::ShoulderL, 0, 0, 0, -28, 0, 134),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 38),
                bk(BoneId::ShoulderR, 0, 0, 0, 22, 0, 74),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 76),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 36),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -54),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, -22),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -42),
            }, 11, kEaseSmooth};
            c.keyframes[3] = c.keyframes[0];
            c.keyframes[3].frame = 24;
            c.keyframes[3].ease_out = kEaseSmooth;
            break;

        case ActionState::Grabbed:
            // Expressive struggling / squirming loop while held
            c.loop = 1;
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -6, 0, 0, -20, 6),
                bk(BoneId::Spine, 0, 0, 0, 0, -14, 12),
                bk(BoneId::Head, 0, 0, 0, 0, 20, 10),
                bk(BoneId::ShoulderL, 0, 0, 0, -22, 0, 96),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 72),
                bk(BoneId::ShoulderR, 0, 0, 0, 26, 0, 48),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 84),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 42),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -76),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, -12),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -34),
            }, 11, kEaseSmooth};
            c.keyframes[1] = AnimKeyframe{10, {
                bk(BoneId::Pelvis, 0, -4, 0, 0, 20, -6),
                bk(BoneId::Spine, 0, 0, 0, 0, 14, -8),
                bk(BoneId::Head, 0, 0, 0, 0, -20, -6),
                bk(BoneId::ShoulderL, 0, 0, 0, -26, 0, 48),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 84),
                bk(BoneId::ShoulderR, 0, 0, 0, 22, 0, 96),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 72),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, -12),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -34),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 42),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -76),
            }, 11, kEaseSmooth};
            c.keyframes[2] = c.keyframes[0];
            c.keyframes[2].frame = 20;
            c.keyframes[2].ease_out = kEaseSmooth;
            break;

        case ActionState::LedgeHang:
            // Gently swaying athletic ledge hang: hands grip outer ledge lip while body hangs cleanly offstage
            c.loop = 1;
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -4, -140, 0, 0, -8, -6),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, 8),
                bk(BoneId::Head, 0, 0, 0, 0, 8, 12),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 128),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 38),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 128),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 38),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, -14),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -28),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 6),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -38),
            }, 11, kEaseBreath};
            c.keyframes[1] = AnimKeyframe{24, {
                bk(BoneId::Pelvis, 4, -138, 0, 0, 8, 4),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -2),
                bk(BoneId::Head, 0, 0, 0, 0, -8, 8),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 124),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 44),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 124),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 44),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 8),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -36),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, -12),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -24),
            }, 11, kEaseBreath};
            c.keyframes[2] = c.keyframes[0];
            c.keyframes[2].frame = 48;
            c.keyframes[2].ease_out = kEaseBreath;
            break;

        case ActionState::LedgeClimb:
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -4, -140, 0, 0, 0, -6),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, 8),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 128),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 38),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 128),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 38),
            }, 6};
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
                bk(BoneId::Pelvis, 0, -6, 0, 0, 0, 0),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 82),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 24),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 82),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 24),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -22),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -22),
            }, 7};
            break;

        case ActionState::InhaleCarry:
            // Puffed heavy-carry waddle: low knees, arms held wide clear of inflated core
            c.loop = 1;
            c.keyframe_count = 2;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -8, 0, 0, 0, -4),
                bk(BoneId::ShoulderL, 0, 0, 0, -35, 0, 26),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 28),
                bk(BoneId::ShoulderR, 0, 0, 0, 35, 0, 26),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 28),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 14),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, -14),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -28),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -28),
            }, 9};
            c.keyframes[1] = AnimKeyframe{12, {
                bk(BoneId::Pelvis, 0, -4, 0, 0, 0, 4),
                bk(BoneId::ShoulderL, 0, 0, 0, -35, 0, 18),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 22),
                bk(BoneId::ShoulderR, 0, 0, 0, 35, 0, 18),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 22),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, -14),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 14),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -28),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -28),
            }, 9};
            break;

        case ActionState::Swallowed:
        case ActionState::SpitStar:
            // Compact tucked orb/star curl
            c.keyframe_count = 1;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -18, 0, 0, 0, -30),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -25),
                bk(BoneId::ShoulderL, 0, 0, 0, 10, 0, 55),
                bk(BoneId::ShoulderR, 0, 0, 0, -10, 0, 55),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -85),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -85),
            }, 6};
            break;

        case ActionState::Roll:
        case ActionState::LedgeRoll:
            c.keyframe_count = 1;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -35, 0, 0, 0, -45),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -35),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -88),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -88),
            }, 4};
            break;

        case ActionState::StrongCharge:
            c.loop = 1;
            c.keyframe_count = 3;
            if (move == MoveId::UpStrong) {
                // Coiled spring crouch ready to explode upward
                c.keyframes[0] = AnimKeyframe{0, {
                    bk(BoneId::Pelvis, 0, -24, 0, 0, 0, 0),
                    bk(BoneId::Spine, 0, 0, 0, 0, 0, -28),
                    bk(BoneId::Head, 0, 0, 0, 0, 0, 32),
                    bk(BoneId::ShoulderR, 0, 0, 0, 26, 0, -24),
                    bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 108),
                    bk(BoneId::ShoulderL, 0, 0, 0, -26, 0, -24),
                    bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 108),
                    bk(BoneId::HipL, 0, 0, 0, 0, 0, 44),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -76),
                    bk(BoneId::HipR, 0, 0, 0, 0, 0, 38),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -70),
                }, 11, kEaseSmooth};
                c.keyframes[1] = AnimKeyframe{8, {
                    bk(BoneId::Pelvis, 0, -30, 0, 0, 0, 0),
                    bk(BoneId::Spine, 0, 0, 0, 0, 0, -36),
                    bk(BoneId::Head, 0, 0, 0, 0, 0, 38),
                    bk(BoneId::ShoulderR, 0, 0, 0, 34, 0, -38),
                    bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 118),
                    bk(BoneId::ShoulderL, 0, 0, 0, -34, 0, -38),
                    bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 118),
                    bk(BoneId::HipL, 0, 0, 0, 0, 0, 52),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -88),
                    bk(BoneId::HipR, 0, 0, 0, 0, 0, 46),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -82),
                }, 11, kEaseSmooth};
            } else if (move == MoveId::DownStrong) {
                // Wide low-center coiled leg sweep anticipation
                c.keyframes[0] = AnimKeyframe{0, {
                    bk(BoneId::Pelvis, 0, -34, 0, 0, -28, 0),
                    bk(BoneId::Spine, 0, 0, 0, 0, 20, -18),
                    bk(BoneId::Head, 0, 0, 0, 0, 12, 16),
                    bk(BoneId::ShoulderR, 0, 0, 0, 44, 0, 38),
                    bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 62),
                    bk(BoneId::ShoulderL, 0, 0, 0, -44, 0, 38),
                    bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 62),
                    bk(BoneId::HipL, 0, 0, 0, 0, 24, 56),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -96),
                    bk(BoneId::HipR, 0, 0, 0, 0, 24, 24),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -76),
                }, 11, kEaseSmooth};
                c.keyframes[1] = AnimKeyframe{8, {
                    bk(BoneId::Pelvis, 0, -40, 0, 0, -38, 0),
                    bk(BoneId::Spine, 0, 0, 0, 0, 28, -24),
                    bk(BoneId::Head, 0, 0, 0, 0, 16, 20),
                    bk(BoneId::ShoulderR, 0, 0, 0, 52, 0, 46),
                    bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 68),
                    bk(BoneId::ShoulderL, 0, 0, 0, -52, 0, 46),
                    bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 68),
                    bk(BoneId::HipL, 0, 0, 0, 0, 28, 62),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -104),
                    bk(BoneId::HipR, 0, 0, 0, 0, 28, 30),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -86),
                }, 11, kEaseSmooth};
            } else {
                // ForwardStrong: coiled back-twist shoulder pull with planted lead brace
                c.keyframes[0] = AnimKeyframe{0, {
                    bk(BoneId::Pelvis, -8, -12, 0, 0, -46, 0),
                    bk(BoneId::Spine, 0, 0, 0, 0, -24, 12),
                    bk(BoneId::Head, 0, 0, 0, 0, 62, -6),
                    bk(BoneId::ShoulderR, 0, 0, 0, 28, 0, -74),
                    bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 96),
                    bk(BoneId::ShoulderL, 0, 0, 0, -16, 0, 68),
                    bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 72),
                    bk(BoneId::HipL, 0, 0, 0, 0, 22, 26),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -42),
                    bk(BoneId::HipR, 0, 0, 0, 0, 18, -28),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -34),
                }, 11, kEaseSmooth};
                c.keyframes[1] = AnimKeyframe{8, {
                    bk(BoneId::Pelvis, -10, -16, 0, 0, -56, 0),
                    bk(BoneId::Spine, 0, 0, 0, 0, -32, 16),
                    bk(BoneId::Head, 0, 0, 0, 0, 74, -8),
                    bk(BoneId::ShoulderR, 0, 0, 0, 34, 0, -86),
                    bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 108),
                    bk(BoneId::ShoulderL, 0, 0, 0, -20, 0, 78),
                    bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 78),
                    bk(BoneId::HipL, 0, 0, 0, 0, 26, 32),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -48),
                    bk(BoneId::HipR, 0, 0, 0, 0, 22, -32),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -40),
                }, 11, kEaseSmooth};
            }
            c.keyframes[2] = c.keyframes[0];
            c.keyframes[2].frame = 16;
            break;

        case ActionState::SpecialCharge:
            // Rhythmic looping wind-up cock-back / fist-spin pose (planted feet >= -0.04 on all rigs)
            c.loop = 1;
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -2, -2, 0, 0, -34, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -12, -10),
                bk(BoneId::Head, 0, 0, 0, 0, 44, 6),
                bk(BoneId::ShoulderR, 0, 0, 0, 26, 0, -68),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 92),
                bk(BoneId::ShoulderL, 0, 0, 0, -18, 0, 62),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 66),
                bk(BoneId::HipL, 0, 0, 0, 0, 14, 16),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -24),
                bk(BoneId::HipR, 0, 0, 0, 0, 14, -12),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -22),
            }, 11, kEaseSmooth};
            c.keyframes[1] = AnimKeyframe{12, {
                bk(BoneId::Pelvis, -4, -3, 0, 0, -42, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -16, -16),
                bk(BoneId::Head, 0, 0, 0, 0, 56, 10),
                bk(BoneId::ShoulderR, 0, 0, 0, 38, 0, 148),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 74),
                bk(BoneId::ShoulderL, 0, 0, 0, -22, 0, 74),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 76),
                bk(BoneId::HipL, 0, 0, 0, 0, 18, 20),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -30),
                bk(BoneId::HipR, 0, 0, 0, 0, 18, -14),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -26),
            }, 11, kEaseSmooth};
            c.keyframes[2] = c.keyframes[0];
            c.keyframes[2].frame = 24;
            break;

        case ActionState::Ultimate:
            // Super-flash dramatic overdrive ignition stance (phase 0)
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -4, -12, 0, 0, -20, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, 14),
                bk(BoneId::Head, 0, 0, 0, 0, 0, -12),
                bk(BoneId::ShoulderL, 0, 0, 0, -42, 0, 118),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 48),
                bk(BoneId::ShoulderR, 0, 0, 0, 42, 0, 118),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 48),
                bk(BoneId::HipL, 0, 0, 0, 0, 18, 28),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -44),
                bk(BoneId::HipR, 0, 0, 0, 0, 18, -22),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -36),
            }, 11, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{10, {
                bk(BoneId::Pelvis, 0, -6, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, 22),
                bk(BoneId::Head, 0, 0, 0, 0, 0, -18),
                bk(BoneId::ShoulderL, 0, 0, 0, -56, 0, 148),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 22),
                bk(BoneId::ShoulderR, 0, 0, 0, 56, 0, 148),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 22),
                bk(BoneId::HipL, 0, 0, 0, 0, 18, 24),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -34),
                bk(BoneId::HipR, 0, 0, 0, 0, 18, -20),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -30),
            }, 11, kEaseSnapOut};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 20;
            break;

        default:
            c.loop = 1;
            c.keyframe_count = 3;
            switch (style) {
                case AnimStyle::Rushdown:
                    // Striker: agile low-sprinter combat bounce with high fists
                    c.keyframes[0] = AnimKeyframe{0, {
                        bk(BoneId::Pelvis, 0, -6, 0, 0, -24, 0),
                        bk(BoneId::Spine, 0, 0, 0, 0, 8, -12),
                        bk(BoneId::Head, 0, 0, 0, 0, 16, 8),
                        bk(BoneId::HipL, 0, 0, 0, 0, 16, 18),
                        bk(BoneId::KneeL, 0, 0, 0, 0, 0, -26),
                        bk(BoneId::HipR, 0, 0, 0, 0, 16, -14),
                        bk(BoneId::KneeR, 0, 0, 0, 0, 0, -20),
                        bk(BoneId::ShoulderL, 0, 0, 0, -8, 0, 44),
                        bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 86),
                        bk(BoneId::ShoulderR, 0, 0, 0, 8, 0, 38),
                        bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 92),
                    }, 11, kEaseBreath};
                    c.keyframes[1] = AnimKeyframe{24, {
                        bk(BoneId::Pelvis, 2, -12, 0, 0, -28, 0),
                        bk(BoneId::Spine, 0, 0, 0, 0, 10, -16),
                        bk(BoneId::Head, 0, 0, 0, 0, 18, 12),
                        bk(BoneId::HipL, 0, 0, 0, 0, 18, 24),
                        bk(BoneId::KneeL, 0, 0, 0, 0, 0, -36),
                        bk(BoneId::HipR, 0, 0, 0, 0, 18, -18),
                        bk(BoneId::KneeR, 0, 0, 0, 0, 0, -28),
                        bk(BoneId::ShoulderL, 0, 0, 0, -10, 0, 54),
                        bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 96),
                        bk(BoneId::ShoulderR, 0, 0, 0, 10, 0, 48),
                        bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 102),
                    }, 11, kEaseBreath};
                    c.keyframes[2] = c.keyframes[0];
                    c.keyframes[2].frame = 48;
                    break;

                case AnimStyle::Spacie:
                    // Blitz: crisp low martial-arts wide stance with taut lead guard
                    c.keyframes[0] = AnimKeyframe{0, {
                        bk(BoneId::Pelvis, 0, -14, 0, 0, -32, 0),
                        bk(BoneId::Spine, 0, 0, 0, 0, 12, -10),
                        bk(BoneId::Head, 0, 0, 0, 0, 20, 8),
                        bk(BoneId::HipL, 0, 0, 0, 0, 22, 26),
                        bk(BoneId::KneeL, 0, 0, 0, 0, 0, -38),
                        bk(BoneId::HipR, 0, 0, 0, 0, 22, -20),
                        bk(BoneId::KneeR, 0, 0, 0, 0, 0, -34),
                        bk(BoneId::ShoulderL, 0, 0, 0, -10, 0, 48),
                        bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 68),
                        bk(BoneId::ShoulderR, 0, 0, 0, 10, 0, 12),
                        bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 74),
                    }, 11, kEaseBreath};
                    c.keyframes[1] = AnimKeyframe{22, {
                        bk(BoneId::Pelvis, 1, -18, 0, 0, -36, 0),
                        bk(BoneId::Spine, 0, 0, 0, 0, 14, -14),
                        bk(BoneId::Head, 0, 0, 0, 0, 22, 10),
                        bk(BoneId::HipL, 0, 0, 0, 0, 24, 30),
                        bk(BoneId::KneeL, 0, 0, 0, 0, 0, -46),
                        bk(BoneId::HipR, 0, 0, 0, 0, 24, -22),
                        bk(BoneId::KneeR, 0, 0, 0, 0, 0, -42),
                        bk(BoneId::ShoulderL, 0, 0, 0, -12, 0, 56),
                        bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 76),
                        bk(BoneId::ShoulderR, 0, 0, 0, 12, 0, 18),
                        bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 82),
                    }, 11, kEaseBreath};
                    c.keyframes[2] = c.keyframes[0];
                    c.keyframes[2].frame = 44;
                    break;

                case AnimStyle::Floaty:
                    // Zephyr: playful buoyant bob with cheerful wide arms & gentle sway
                    c.keyframes[0] = AnimKeyframe{0, {
                        bk(BoneId::Pelvis, 0, 0, 0, 0, -8, -5),
                        bk(BoneId::Spine, 0, 0, 0, 0, 0, 4),
                        bk(BoneId::HipL, 0, 0, 0, 0, 0, 6),
                        bk(BoneId::KneeL, 0, 0, 0, 0, 0, -10),
                        bk(BoneId::HipR, 0, 0, 0, 0, 0, -4),
                        bk(BoneId::KneeR, 0, 0, 0, 0, 0, -8),
                        bk(BoneId::ShoulderL, 0, 0, 0, -28, 0, 18),
                        bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 24),
                        bk(BoneId::ShoulderR, 0, 0, 0, 28, 0, 18),
                        bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 24),
                    }, 10, kEaseBreath};
                    c.keyframes[1] = AnimKeyframe{26, {
                        bk(BoneId::Pelvis, 0, 6, 0, 0, 8, 5),
                        bk(BoneId::Spine, 0, 0, 0, 0, 0, -4),
                        bk(BoneId::HipL, 0, 0, 0, 0, 0, 12),
                        bk(BoneId::KneeL, 0, 0, 0, 0, 0, -16),
                        bk(BoneId::HipR, 0, 0, 0, 0, 0, -10),
                        bk(BoneId::KneeR, 0, 0, 0, 0, 0, -14),
                        bk(BoneId::ShoulderL, 0, 0, 0, -38, 0, 34),
                        bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 32),
                        bk(BoneId::ShoulderR, 0, 0, 0, 38, 0, 34),
                        bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 32),
                    }, 10, kEaseBreath};
                    c.keyframes[2] = c.keyframes[0];
                    c.keyframes[2].frame = 52;
                    break;

                case AnimStyle::Heavy:
                    // Titan: deep hulking gorilla hunch with slow powerful breathing
                    c.keyframes[0] = AnimKeyframe{0, {
                        bk(BoneId::Pelvis, 0, -14, 0, 0, -18, 0),
                        bk(BoneId::Spine, 0, 0, 0, 0, 6, -22),
                        bk(BoneId::Head, 0, 0, 0, 0, 12, 16),
                        bk(BoneId::HipL, 0, 0, 0, 0, 14, 24),
                        bk(BoneId::KneeL, 0, 0, 0, 0, 0, -34),
                        bk(BoneId::HipR, 0, 0, 0, 0, 14, -18),
                        bk(BoneId::KneeR, 0, 0, 0, 0, 0, -32),
                        bk(BoneId::ShoulderL, 0, 0, 0, -22, 0, 20),
                        bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 48),
                        bk(BoneId::ShoulderR, 0, 0, 0, 22, 0, 20),
                        bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 48),
                    }, 11, kEaseBreath};
                    c.keyframes[1] = AnimKeyframe{36, {
                        bk(BoneId::Pelvis, 0, -20, 0, 0, -22, 0),
                        bk(BoneId::Spine, 0, 0, 0, 0, 8, -26),
                        bk(BoneId::Head, 0, 0, 0, 0, 14, 20),
                        bk(BoneId::HipL, 0, 0, 0, 0, 16, 30),
                        bk(BoneId::KneeL, 0, 0, 0, 0, 0, -44),
                        bk(BoneId::HipR, 0, 0, 0, 0, 16, -22),
                        bk(BoneId::KneeR, 0, 0, 0, 0, 0, -42),
                        bk(BoneId::ShoulderL, 0, 0, 0, -28, 0, 28),
                        bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 58),
                        bk(BoneId::ShoulderR, 0, 0, 0, 28, 0, 28),
                        bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 58),
                    }, 11, kEaseBreath};
                    c.keyframes[2] = c.keyframes[0];
                    c.keyframes[2].frame = 72;
                    break;

                case AnimStyle::Siege:
                    // Quake: wide-planted upright armored siege bastion guard
                    c.keyframes[0] = AnimKeyframe{0, {
                        bk(BoneId::Pelvis, 0, -6, 0, 0, -12, 0),
                        bk(BoneId::Spine, 0, 0, 0, 0, 4, -12),
                        bk(BoneId::Head, 0, 0, 0, 0, 10, 8),
                        bk(BoneId::HipL, 0, 0, 0, 0, 12, 20),
                        bk(BoneId::KneeL, 0, 0, 0, 0, 0, -32),
                        bk(BoneId::HipR, 0, 0, 0, 0, 12, -16),
                        bk(BoneId::KneeR, 0, 0, 0, 0, 0, -28),
                        bk(BoneId::ShoulderL, 0, 0, 0, -26, 0, 38),
                        bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 68),
                        bk(BoneId::ShoulderR, 0, 0, 0, 26, 0, 34),
                        bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 64),
                    }, 11, kEaseBreath};
                    c.keyframes[1] = AnimKeyframe{28, {
                        bk(BoneId::Pelvis, 0, -10, 0, 0, -14, 0),
                        bk(BoneId::Spine, 0, 0, 0, 0, 6, -16),
                        bk(BoneId::Head, 0, 0, 0, 0, 10, 10),
                        bk(BoneId::HipL, 0, 0, 0, 0, 14, 24),
                        bk(BoneId::KneeL, 0, 0, 0, 0, 0, -38),
                        bk(BoneId::HipR, 0, 0, 0, 0, 14, -18),
                        bk(BoneId::KneeR, 0, 0, 0, 0, 0, -34),
                        bk(BoneId::ShoulderL, 0, 0, 0, -30, 0, 46),
                        bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 76),
                        bk(BoneId::ShoulderR, 0, 0, 0, 30, 0, 42),
                        bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 72),
                    }, 11, kEaseBreath};
                    c.keyframes[2] = c.keyframes[0];
                    c.keyframes[2].frame = 56;
                    break;

                case AnimStyle::Architect:
                    // Civic: open heroic builder guard keeping collared vest & hazard-chevron sash unobstructed
                    c.keyframes[0] = AnimKeyframe{0, {
                        bk(BoneId::Pelvis, 0, -4, 0, 0, -14, 0),
                        bk(BoneId::Spine, 0, 0, 0, 0, 8, -8),
                        bk(BoneId::Head, 0, 0, 0, 0, 12, 6),
                        bk(BoneId::HipL, 0, 0, 0, 0, 12, 16),
                        bk(BoneId::KneeL, 0, 0, 0, 0, 0, -22),
                        bk(BoneId::HipR, 0, 0, 0, 0, 12, -12),
                        bk(BoneId::KneeR, 0, 0, 0, 0, 0, -16),
                        bk(BoneId::ShoulderL, 0, 0, 0, 22, 0, 36),
                        bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 74),
                        bk(BoneId::ShoulderR, 0, 0, 0, -26, 0, -12),
                        bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 32),
                    }, 11, kEaseBreath};
                    c.keyframes[1] = AnimKeyframe{22, {
                        bk(BoneId::Pelvis, 0, -9, 0, 0, -18, 0),
                        bk(BoneId::Spine, 0, 0, 0, 0, 10, -12),
                        bk(BoneId::Head, 0, 0, 0, 0, 14, 10),
                        bk(BoneId::HipL, 0, 0, 0, 0, 14, 22),
                        bk(BoneId::KneeL, 0, 0, 0, 0, 0, -32),
                        bk(BoneId::HipR, 0, 0, 0, 0, 14, -16),
                        bk(BoneId::KneeR, 0, 0, 0, 0, 0, -24),
                        bk(BoneId::ShoulderL, 0, 0, 0, 26, 0, 44),
                        bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 82),
                        bk(BoneId::ShoulderR, 0, 0, 0, -30, 0, -8),
                        bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 40),
                    }, 11, kEaseBreath};
                    c.keyframes[2] = c.keyframes[0];
                    c.keyframes[2].frame = 44;
                    break;

                case AnimStyle::FluxHydro:
                    // Fluxo Hydro: crouched agile speedster stance with twin wrist-blades ready
                    c.keyframes[0] = AnimKeyframe{0, {
                        bk(BoneId::Pelvis, 0, -9, 0, 0, -18, 0),
                        bk(BoneId::Spine, 0, 0, 0, 0, 12, -16),
                        bk(BoneId::Head, 0, 0, 0, 0, 14, 14),
                        bk(BoneId::HipL, 0, 0, 0, 0, 16, 26),
                        bk(BoneId::KneeL, 0, 0, 0, 0, 0, -38),
                        bk(BoneId::HipR, 0, 0, 0, 0, 16, -18),
                        bk(BoneId::KneeR, 0, 0, 0, 0, 0, -28),
                        bk(BoneId::ShoulderL, 0, 0, 0, -22, 0, 48),
                        bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 74),
                        bk(BoneId::ShoulderR, 0, 0, 0, 24, 0, -24),
                        bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 44),
                    }, 11, kEaseBreath};
                    c.keyframes[1] = AnimKeyframe{18, {
                        bk(BoneId::Pelvis, 0, -13, 0, 0, -20, 0),
                        bk(BoneId::Spine, 0, 0, 0, 0, 14, -20),
                        bk(BoneId::Head, 0, 0, 0, 0, 16, 18),
                        bk(BoneId::HipL, 0, 0, 0, 0, 18, 32),
                        bk(BoneId::KneeL, 0, 0, 0, 0, 0, -48),
                        bk(BoneId::HipR, 0, 0, 0, 0, 18, -22),
                        bk(BoneId::KneeR, 0, 0, 0, 0, 0, -36),
                        bk(BoneId::ShoulderL, 0, 0, 0, -26, 0, 56),
                        bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 82),
                        bk(BoneId::ShoulderR, 0, 0, 0, 28, 0, -18),
                        bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 52),
                    }, 11, kEaseBreath};
                    c.keyframes[2] = c.keyframes[0];
                    c.keyframes[2].frame = 36;
                    break;

                case AnimStyle::FluxBio:
                    // Fluxo Bio: poised midrange whip-caster stance displaying emerald emitter rings
                    c.keyframes[0] = AnimKeyframe{0, {
                        bk(BoneId::Pelvis, 0, -3, 0, 0, -24, 0),
                        bk(BoneId::Spine, 0, 0, 0, 0, 16, 4),
                        bk(BoneId::Head, 0, 0, 0, 0, 12, -2),
                        bk(BoneId::HipL, 0, 0, 0, 0, 14, 14),
                        bk(BoneId::KneeL, 0, 0, 0, 0, 0, -18),
                        bk(BoneId::HipR, 0, 0, 0, 0, 12, -12),
                        bk(BoneId::KneeR, 0, 0, 0, 0, 0, -14),
                        bk(BoneId::ShoulderL, 0, 0, 0, 26, 0, 20),
                        bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 38),
                        bk(BoneId::ShoulderR, 0, 0, 0, -28, 0, -10),
                        bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 30),
                    }, 11, kEaseBreath};
                    c.keyframes[1] = AnimKeyframe{24, {
                        bk(BoneId::Pelvis, 0, -6, 0, 0, -26, 0),
                        bk(BoneId::Spine, 0, 0, 0, 0, 18, 2),
                        bk(BoneId::Head, 0, 0, 0, 0, 14, 0),
                        bk(BoneId::HipL, 0, 0, 0, 0, 16, 18),
                        bk(BoneId::KneeL, 0, 0, 0, 0, 0, -24),
                        bk(BoneId::HipR, 0, 0, 0, 0, 14, -14),
                        bk(BoneId::KneeR, 0, 0, 0, 0, 0, -18),
                        bk(BoneId::ShoulderL, 0, 0, 0, 30, 0, 28),
                        bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 46),
                        bk(BoneId::ShoulderR, 0, 0, 0, -32, 0, -6),
                        bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 36),
                    }, 11, kEaseBreath};
                    c.keyframes[2] = c.keyframes[0];
                    c.keyframes[2].frame = 48;
                    break;

                case AnimStyle::FluxPyro:
                    // Fluxo Pyro: towering heavy commanding stance showcasing molten core & wings
                    c.keyframes[0] = AnimKeyframe{0, {
                        bk(BoneId::Pelvis, 0, -4, 0, 0, -12, 0),
                        bk(BoneId::Spine, 0, 0, 0, 0, 8, 6),
                        bk(BoneId::Head, 0, 0, 0, 0, 6, -4),
                        bk(BoneId::HipL, 0, 0, 0, 0, 14, 18),
                        bk(BoneId::KneeL, 0, 0, 0, 0, 0, -20),
                        bk(BoneId::HipR, 0, 0, 0, 0, 14, -16),
                        bk(BoneId::KneeR, 0, 0, 0, 0, 0, -22),
                        bk(BoneId::ShoulderL, 0, 0, 0, 28, 0, 14),
                        bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 32),
                        bk(BoneId::ShoulderR, 0, 0, 0, -30, 0, -8),
                        bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 26),
                    }, 11, kEaseBreath};
                    c.keyframes[1] = AnimKeyframe{28, {
                        bk(BoneId::Pelvis, 0, -8, 0, 0, -14, 0),
                        bk(BoneId::Spine, 0, 0, 0, 0, 10, 4),
                        bk(BoneId::Head, 0, 0, 0, 0, 8, -2),
                        bk(BoneId::HipL, 0, 0, 0, 0, 16, 22),
                        bk(BoneId::KneeL, 0, 0, 0, 0, 0, -26),
                        bk(BoneId::HipR, 0, 0, 0, 0, 16, -20),
                        bk(BoneId::KneeR, 0, 0, 0, 0, 0, -28),
                        bk(BoneId::ShoulderL, 0, 0, 0, 32, 0, 20),
                        bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 38),
                        bk(BoneId::ShoulderR, 0, 0, 0, -34, 0, -4),
                        bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 32),
                    }, 11, kEaseBreath};
                    c.keyframes[2] = c.keyframes[0];
                    c.keyframes[2].frame = 56;
                    break;

                case AnimStyle::Balanced:
                default:
                    // Vanguard: poised cyber-martial guard with smooth breathing
                    c.keyframes[0] = AnimKeyframe{0, {
                        bk(BoneId::Pelvis, 0, -2, 0, 0, -16, 0),
                        bk(BoneId::Spine, 0, 0, 0, 0, 6, -4),
                        bk(BoneId::Head, 0, 0, 0, 0, 10, 4),
                        bk(BoneId::HipL, 0, 0, 0, 0, 10, 10),
                        bk(BoneId::KneeL, 0, 0, 0, 0, 0, -14),
                        bk(BoneId::HipR, 0, 0, 0, 0, 10, -8),
                        bk(BoneId::KneeR, 0, 0, 0, 0, 0, -10),
                        bk(BoneId::ShoulderL, 0, 0, 0, -6, 0, 22),
                        bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 54),
                        bk(BoneId::ShoulderR, 0, 0, 0, 6, 0, 18),
                        bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 58),
                    }, 11, kEaseBreath};
                    c.keyframes[1] = AnimKeyframe{30, {
                        bk(BoneId::Pelvis, 0, -5, 0, 0, -18, 0),
                        bk(BoneId::Spine, 0, 0, 0, 0, 8, -7),
                        bk(BoneId::Head, 0, 0, 0, 0, 10, 6),
                        bk(BoneId::HipL, 0, 0, 0, 0, 12, 14),
                        bk(BoneId::KneeL, 0, 0, 0, 0, 0, -20),
                        bk(BoneId::HipR, 0, 0, 0, 0, 12, -10),
                        bk(BoneId::KneeR, 0, 0, 0, 0, 0, -16),
                        bk(BoneId::ShoulderL, 0, 0, 0, -8, 0, 30),
                        bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 66),
                        bk(BoneId::ShoulderR, 0, 0, 0, 8, 0, 26),
                        bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 70),
                    }, 11, kEaseBreath};
                    c.keyframes[2] = c.keyframes[0];
                    c.keyframes[2].frame = 60;
                    break;
            }
            break;
    }
    return c;
}

[[nodiscard]] constexpr AnimClip clip_for_special_behavior(
    SpecialBehavior sb,
    uint8_t phase) noexcept {
    AnimClip c{};
    switch (sb) {
        case SpecialBehavior::MultiHitRise:
            // Vanguard: coiled crouch -> spiraling cyber-uppercut -> extended apex reach
            c.keyframe_count = 5;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -6, -14, 0, 0, -42, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -24, -18),
                bk(BoneId::ShoulderR, 0, 0, 0, 18, 0, -24),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 118),
                bk(BoneId::ShoulderL, 0, 0, 0, -18, 0, 62),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 88),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 44),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -68),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 26),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -56),
            }, 10, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{4, {
                bk(BoneId::Pelvis, 4, 2, 0, 0, 64, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 32, 10),
                bk(BoneId::Chest, 0, 0, 0, 0, 110, 0),
                bk(BoneId::ShoulderR, 0, 0, 0, -18, 0, 168),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 8),
                bk(BoneId::ShoulderL, 0, 0, 0, 22, 0, -52),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 96),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 84),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -112),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, -22),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -18),
            }, 11, kEaseSnapOut};
            c.keyframes[2] = AnimKeyframe{10, {
                bk(BoneId::Pelvis, 6, 4, 0, 0, 148, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 28, 12),
                bk(BoneId::Chest, 0, 0, 0, 0, -120, 0),
                bk(BoneId::ShoulderR, 0, 0, 0, -12, 0, 176),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 6),
                bk(BoneId::ShoulderL, 0, 0, 0, 26, 0, -64),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 84),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 74),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -96),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, -28),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -20),
            }, 11, kEaseSmooth};
            c.keyframes[3] = AnimKeyframe{20, {
                bk(BoneId::Pelvis, 2, 0, 0, 0, 16, 0),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 142),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 24),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 32),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -52),
            }, 5, kEaseSmooth};
            c.keyframes[4] = AnimKeyframe{35, {
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 22),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 48),
            }, 2, kEaseSmooth};
            return c;

        case SpecialBehavior::CounterRiposte:
            if (phase == 1u) {
                // Phase 1: Explosive radial energy riposte slash
                c.keyframe_count = 4;
                c.keyframes[0] = AnimKeyframe{0, {
                    bk(BoneId::Pelvis, -8, -8, 0, 0, -48, 0),
                    bk(BoneId::Spine, 0, 0, 0, 0, -24, -14),
                    bk(BoneId::ShoulderR, 0, 0, 0, 36, 0, 68),
                    bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 108),
                    bk(BoneId::ShoulderL, 0, 0, 0, -36, 0, 68),
                    bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 108),
                    bk(BoneId::HipL, 0, 0, 0, 0, 0, 28),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -42),
                    bk(BoneId::HipR, 0, 0, 0, 0, 0, -18),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -34),
                }, 10, kEaseAnticipate};
                c.keyframes[1] = AnimKeyframe{3, {
                    bk(BoneId::Pelvis, 14, -6, 0, 0, 56, 0),
                    bk(BoneId::Spine, 0, 0, 0, 0, 34, -18),
                    bk(BoneId::Chest, 0, 0, 0, 0, 36, 0),
                    bk(BoneId::Head, 0, 0, 0, 0, -68, 12),
                    bk(BoneId::ShoulderR, 0, 0, 0, -76, 0, 114),
                    bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 8),
                    bk(BoneId::ShoulderL, 0, 0, 0, 74, 0, -38),
                    bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 24),
                    bk(BoneId::HipL, 0, 0, 0, 0, 0, 34),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -40),
                    bk(BoneId::HipR, 0, 0, 0, 0, 0, -28),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -22),
                }, 12, kEaseSnapOut};
                c.keyframes[2] = c.keyframes[1];
                c.keyframes[2].frame = 9;
                c.keyframes[2].ease_out = kEaseSmooth;
                c.keyframes[3] = AnimKeyframe{19, {
                    bk(BoneId::Pelvis, 0, -2, 0, 0, 0, 0),
                    bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 24),
                    bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 54),
                }, 3, kEaseSmooth};
                return c;
            }
            // Phase 0: Grounded braced crossed-arm martial counter stance
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -2, -5, 0, 0, -18, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 8, -8),
                bk(BoneId::ShoulderL, 0, 0, 0, -24, 0, 68),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 96),
                bk(BoneId::ShoulderR, 0, 0, 0, 24, 0, 68),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 96),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 18),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -28),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, -14),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -24),
            }, 10, kEaseSnapOut};
            c.keyframes[1] = AnimKeyframe{4, {
                bk(BoneId::Pelvis, -4, -7, 0, 0, -24, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 12, -10),
                bk(BoneId::Head, 0, 0, 0, 0, 14, 8),
                bk(BoneId::ShoulderL, 0, 0, 0, -34, 0, 84),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 112),
                bk(BoneId::ShoulderR, 0, 0, 0, 34, 0, 78),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 108),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 22),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -34),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, -16),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -28),
            }, 11, kEaseSmooth};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 22;
            c.keyframes[3] = AnimKeyframe{41, {
                bk(BoneId::Pelvis, 0, -2, 0, 0, -12, 0),
                bk(BoneId::ShoulderL, 0, 0, 0, -6, 0, 22),
                bk(BoneId::ShoulderR, 0, 0, 0, 6, 0, 18),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -14),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -12),
            }, 5, kEaseSmooth};
            return c;

        case SpecialBehavior::CommandGrabRise:
            if (phase == 1u) {
                // Phase 1: Explosive kinetic detonation back-vault
                c.keyframe_count = 4;
                c.keyframes[0] = AnimKeyframe{0, {
                    bk(BoneId::Pelvis, -10, 4, 0, 0, 24, 24),
                    bk(BoneId::Spine, 0, 0, 0, 0, 16, 18),
                    bk(BoneId::ShoulderL, 0, 0, 0, -64, 0, 126),
                    bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 24),
                    bk(BoneId::ShoulderR, 0, 0, 0, 64, 0, 126),
                    bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 24),
                    bk(BoneId::HipL, 0, 0, 0, 0, 0, 74),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -104),
                    bk(BoneId::HipR, 0, 0, 0, 0, 0, 64),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -96),
                }, 10, kEaseSnapOut};
                c.keyframes[1] = AnimKeyframe{6, {
                    bk(BoneId::Pelvis, -6, 10, 0, 0, -18, 42),
                    bk(BoneId::Spine, 0, 0, 0, 0, 0, -24),
                    bk(BoneId::ShoulderL, 0, 0, 0, -48, 0, -34),
                    bk(BoneId::ShoulderR, 0, 0, 0, 48, 0, -34),
                    bk(BoneId::HipL, 0, 0, 0, 0, 0, 96),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -118),
                    bk(BoneId::HipR, 0, 0, 0, 0, 0, 88),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -112),
                }, 8, kEaseSmooth};
                c.keyframes[2] = c.keyframes[1];
                c.keyframes[2].frame = 12;
                c.keyframes[3] = AnimKeyframe{17, {
                    bk(BoneId::Pelvis, 0, 0, 0, 0, 0, 0),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -24),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -24),
                }, 3, kEaseSmooth};
                return c;
            }
            // Phase 0: Predatory rising lunge & twin-claw command grapple
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -8, -20, 0, 0, -28, -14),
                bk(BoneId::Spine, 0, 0, 0, 0, -16, -24),
                bk(BoneId::ShoulderR, 0, 0, 0, 12, 0, -36),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 108),
                bk(BoneId::ShoulderL, 0, 0, 0, -12, 0, -24),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 104),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 48),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -86),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 44),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -82),
            }, 10, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{5, {
                bk(BoneId::Pelvis, 10, 4, 0, 0, 26, -18),
                bk(BoneId::Spine, 0, 0, 0, 0, 18, -22),
                bk(BoneId::Head, 0, 0, 0, 0, -24, 24),
                bk(BoneId::ShoulderR, 0, 0, 0, -24, 0, 148),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 26),
                bk(BoneId::ShoulderL, 0, 0, 0, 20, 0, 126),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 34),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 86),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -104),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, -34),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -24),
            }, 11, kEaseSnapOut};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 18;
            c.keyframes[2].ease_out = kEaseSmooth;
            c.keyframes[3] = AnimKeyframe{37, {
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 84),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 68),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -48),
            }, 3, kEaseSmooth};
            return c;

        case SpecialBehavior::SplitDiveKick:
            if (phase == 1u) {
                // Phase 1: Aerial steep diagonal Meteor Dive spear
                c.keyframe_count = 4;
                c.keyframes[0] = AnimKeyframe{0, {
                    bk(BoneId::Pelvis, 0, 6, 0, 0, 0, 24),
                    bk(BoneId::HipR, 0, 0, 0, 0, 0, 84),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -112),
                    bk(BoneId::ShoulderL, 0, 0, 0, -34, 0, 68),
                    bk(BoneId::ShoulderR, 0, 0, 0, 34, 0, 68),
                }, 5, kEaseAnticipate};
                c.keyframes[1] = AnimKeyframe{6, {
                    bk(BoneId::Pelvis, 6, -4, 0, 0, 18, -48),
                    bk(BoneId::Spine, 0, 0, 0, 0, 12, -18),
                    bk(BoneId::Head, 0, 0, 0, 0, -18, 42),
                    bk(BoneId::ShoulderL, 0, 0, 0, -42, 0, -56),
                    bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 24),
                    bk(BoneId::ShoulderR, 0, 0, 0, 42, 0, -56),
                    bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 24),
                    bk(BoneId::HipR, 0, 0, 0, 0, 0, 56),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -6),
                    bk(BoneId::HipL, 0, 0, 0, 0, 0, 18),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -108),
                }, 11, kEaseSnapOut};
                c.keyframes[2] = c.keyframes[1];
                c.keyframes[2].frame = 24;
                c.keyframes[2].ease_out = kEaseSmooth;
                c.keyframes[3] = AnimKeyframe{33, {
                    bk(BoneId::Pelvis, 0, 0, 0, 0, 0, -10),
                    bk(BoneId::HipR, 0, 0, 0, 0, 0, 20),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -36),
                }, 3, kEaseSmooth};
                return c;
            }
            if (phase == 2u) {
                // Phase 2: Touchdown braced slide skid burst
                c.keyframe_count = 3;
                c.keyframes[0] = AnimKeyframe{0, {
                    bk(BoneId::Pelvis, 10, -14, 0, 0, 22, 16),
                    bk(BoneId::Spine, 0, 0, 0, 0, 0, -28),
                    bk(BoneId::ShoulderL, 0, 0, 0, -58, 0, 32),
                    bk(BoneId::ShoulderR, 0, 0, 0, 58, 0, 32),
                    bk(BoneId::HipR, 0, 0, 0, 0, 0, 54),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -64),
                    bk(BoneId::HipL, 0, 0, 0, 0, 0, -28),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -48),
                }, 8, kEaseSnapOut};
                c.keyframes[1] = c.keyframes[0];
                c.keyframes[1].frame = 5;
                c.keyframes[1].ease_out = kEaseSmooth;
                c.keyframes[2] = AnimKeyframe{11, {
                    bk(BoneId::Pelvis, 0, -4, 0, 0, 0, 0),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -18),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -18),
                }, 3, kEaseSmooth};
                return c;
            }
            // Phase 0: Grounded horizontal Apex Surge blazing kick
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -8, -14, 0, 0, -32, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -14, -22),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 56),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -88),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 22),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -52),
            }, 6, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{6, {
                bk(BoneId::Pelvis, 14, -14, 0, 0, 36, 26),
                bk(BoneId::Spine, 0, 0, 0, 0, 18, 22),
                bk(BoneId::Head, 0, 0, 0, 0, -42, -26),
                bk(BoneId::ShoulderL, 0, 0, 0, -48, 0, -44),
                bk(BoneId::ShoulderR, 0, 0, 0, 44, 0, -52),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 96),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -6),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, -24),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -96),
            }, 9, kEaseSnapOut};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 18;
            c.keyframes[2].ease_out = kEaseSmooth;
            c.keyframes[3] = AnimKeyframe{33, {
                bk(BoneId::Pelvis, 0, -4, 0, 0, 0, 0),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -18),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -18),
            }, 3, kEaseSmooth};
            return c;

        case SpecialBehavior::AimableDashRise:
            if (phase == 1u) {
                // Phase 1: Streamlined supersonic plasma lance torpedo (Pelvis.rz pitched to special_angle!)
                c.keyframe_count = 3;
                c.keyframes[0] = AnimKeyframe{19, {
                    bk(BoneId::Spine, 0, 0, 0, 0, 0, 6),
                    bk(BoneId::Head, 0, 0, 0, 0, 0, -8),
                    bk(BoneId::ShoulderL, 0, 0, 0, -22, 0, -28),
                    bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 14),
                    bk(BoneId::ShoulderR, 0, 0, 0, 22, 0, -28),
                    bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 14),
                    bk(BoneId::HipL, 0, 0, 0, 0, 0, -14),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -16),
                    bk(BoneId::HipR, 0, 0, 0, 0, 0, -10),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -14),
                }, 10, kEaseSnapOut};
                c.keyframes[1] = c.keyframes[0];
                c.keyframes[1].frame = 32;
                c.keyframes[1].ease_out = kEaseSmooth;
                c.keyframes[2] = AnimKeyframe{39, {
                    bk(BoneId::ShoulderL, 0, 0, 0, -14, 0, 24),
                    bk(BoneId::ShoulderR, 0, 0, 0, 14, 0, 24),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -32),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -32),
                }, 4, kEaseSmooth};
                return c;
            }
            // Phase 0: Tightly curled hovering plasma ignition charge coil
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -12, 0, 0, -20, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -36),
                bk(BoneId::Head, 0, 0, 0, 0, 18, 18),
                bk(BoneId::ShoulderL, 0, 0, 0, -28, 0, 82),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 114),
                bk(BoneId::ShoulderR, 0, 0, 0, 28, 0, 82),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 114),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 92),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -118),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 92),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -118),
            }, 11, kEaseSmooth};
            c.keyframes[1] = AnimKeyframe{10, {
                bk(BoneId::Pelvis, 0, -16, 0, 0, 24, -10),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -44),
                bk(BoneId::Head, 0, 0, 0, 0, -20, 24),
                bk(BoneId::ShoulderL, 0, 0, 0, -38, 0, 94),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 122),
                bk(BoneId::ShoulderR, 0, 0, 0, 38, 0, 94),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 122),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 102),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -124),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 102),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -124),
            }, 11, kEaseSmooth};
            c.keyframes[2] = c.keyframes[0];
            c.keyframes[2].frame = 18;
            return c;

        case SpecialBehavior::ArcPlungeWave:
            if (phase == 1u) {
                // Phase 1: Inverted downward crescent blade plunge
                c.keyframe_count = 3;
                c.keyframes[0] = AnimKeyframe{16, {
                    bk(BoneId::Pelvis, 4, 2, 0, 0, 22, -148),
                    bk(BoneId::Spine, 0, 0, 0, 0, 0, -18),
                    bk(BoneId::ShoulderR, 0, 0, 0, -24, 0, 164),
                    bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 12),
                    bk(BoneId::ShoulderL, 0, 0, 0, 32, 0, -42),
                    bk(BoneId::HipL, 0, 0, 0, 0, 0, -24),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -28),
                    bk(BoneId::HipR, 0, 0, 0, 0, 0, -18),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -24),
                }, 9, kEaseSnapOut};
                c.keyframes[1] = c.keyframes[0];
                c.keyframes[1].frame = 36;
                c.keyframes[2] = AnimKeyframe{43, {
                    bk(BoneId::Pelvis, 0, 0, 0, 0, 0, -90),
                }, 1, kEaseSmooth};
                return c;
            }
            if (phase == 2u) {
                // Phase 2: Touchdown wave chop follow-through
                c.keyframe_count = 3;
                c.keyframes[0] = AnimKeyframe{0, {
                    bk(BoneId::Pelvis, 10, -8, 0, 0, 34, -14),
                    bk(BoneId::Spine, 0, 0, 0, 0, 18, -28),
                    bk(BoneId::ShoulderR, 0, 0, 0, -42, 0, 56),
                    bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 14),
                    bk(BoneId::ShoulderL, 0, 0, 0, 38, 0, -48),
                    bk(BoneId::HipR, 0, 0, 0, 0, 0, 38),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -46),
                    bk(BoneId::HipL, 0, 0, 0, 0, 0, -24),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -34),
                }, 9, kEaseSnapOut};
                c.keyframes[1] = c.keyframes[0];
                c.keyframes[1].frame = 5;
                c.keyframes[2] = AnimKeyframe{13, {
                    bk(BoneId::Pelvis, 0, 0, 0, 0, 0, 0),
                }, 1, kEaseSmooth};
                return c;
            }
            // Phase 0: Rising crescent arc leap
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -4, -12, 0, 0, -36, 0),
                bk(BoneId::ShoulderR, 0, 0, 0, 18, 0, -36),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 92),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -64),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -64),
            }, 5, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{6, {
                bk(BoneId::Pelvis, 6, 4, 0, 0, 48, 22),
                bk(BoneId::Chest, 0, 0, 0, 0, 42, 0),
                bk(BoneId::ShoulderR, 0, 0, 0, -34, 0, 172),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 8),
                bk(BoneId::ShoulderL, 0, 0, 0, 38, 0, -44),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, -24),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 48),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -76),
            }, 8, kEaseSnapOut};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 15;
            return c;

        case SpecialBehavior::MonolithDrop:
            if (phase == 3u) {
                // Phase 3: Springy pop-out star hop
                c.keyframe_count = 3;
                c.keyframes[0] = AnimKeyframe{0, {
                    bk(BoneId::Pelvis, 0, -4, 0, 0, 0, 0),
                    bk(BoneId::ShoulderL, 0, 0, 0, -42, 0, 94),
                    bk(BoneId::ShoulderR, 0, 0, 0, 42, 0, 94),
                }, 3, kEaseSnapOut};
                c.keyframes[1] = AnimKeyframe{5, {
                    bk(BoneId::Pelvis, 0, 8, 0, 0, 18, 12),
                    bk(BoneId::ShoulderL, 0, 0, 0, -68, 0, 138),
                    bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 14),
                    bk(BoneId::ShoulderR, 0, 0, 0, 68, 0, 138),
                    bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 14),
                    bk(BoneId::HipL, 0, 0, 0, 0, 0, -36),
                    bk(BoneId::HipR, 0, 0, 0, 0, 0, 42),
                }, 7, kEaseSmooth};
                c.keyframes[2] = AnimKeyframe{13, {
                    bk(BoneId::Pelvis, 0, 0, 0, 0, 0, 0),
                }, 1, kEaseSmooth};
                return c;
            }
            // Phases 0..2: Rigid locked armored monolith prism tuck
            c.keyframe_count = 2;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -8, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -10),
                bk(BoneId::ShoulderL, 0, 0, 0, -14, 0, 18),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 96),
                bk(BoneId::ShoulderR, 0, 0, 0, 14, 0, 18),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 96),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 64),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -118),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 64),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -118),
            }, 10, kEaseSmooth};
            c.keyframes[1] = c.keyframes[0];
            c.keyframes[1].frame = 75;
            return c;

        case SpecialBehavior::HelicopterSpin:
            // Titan: 3-revolution continuous wide-arm helicopter lariat blender
            c.keyframe_count = 8;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Chest, 0, 0, 0, 0, 0, 0),
                bk(BoneId::ShoulderL, 0, 0, 0, -90, 0, 0),
                bk(BoneId::ShoulderR, 0, 0, 0, 90, 0, 0),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -34),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -34),
            }, 5};
            c.keyframes[1] = AnimKeyframe{5, {
                bk(BoneId::Chest, 0, 0, 0, 0, 120, 0),
                bk(BoneId::ShoulderL, 0, 0, 0, -90, 0, 0),
                bk(BoneId::ShoulderR, 0, 0, 0, 90, 0, 0),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -44),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -44),
            }, 5};
            c.keyframes[2] = AnimKeyframe{10, {
                bk(BoneId::Chest, 0, 0, 0, 0, 240, 0),
                bk(BoneId::ShoulderL, 0, 0, 0, -90, 0, 0),
                bk(BoneId::ShoulderR, 0, 0, 0, 90, 0, 0),
            }, 3};
            c.keyframes[3] = AnimKeyframe{14, {
                bk(BoneId::Chest, 0, 0, 0, 0, 0, 0),
                bk(BoneId::ShoulderL, 0, 0, 0, -90, 0, 0),
                bk(BoneId::ShoulderR, 0, 0, 0, 90, 0, 0),
            }, 3};
            c.keyframes[4] = AnimKeyframe{18, {
                bk(BoneId::Chest, 0, 0, 0, 0, 120, 0),
                bk(BoneId::ShoulderL, 0, 0, 0, -90, 0, 0),
                bk(BoneId::ShoulderR, 0, 0, 0, 90, 0, 0),
            }, 3};
            c.keyframes[5] = AnimKeyframe{23, {
                bk(BoneId::Chest, 0, 0, 0, 0, 240, 0),
                bk(BoneId::ShoulderL, 0, 0, 0, -90, 0, 0),
                bk(BoneId::ShoulderR, 0, 0, 0, 90, 0, 0),
            }, 3};
            c.keyframes[6] = AnimKeyframe{30, {
                bk(BoneId::Chest, 0, 0, 0, 0, 0, 0),
                bk(BoneId::ShoulderL, 0, 0, 0, -76, 0, 16),
                bk(BoneId::ShoulderR, 0, 0, 0, 76, 0, 16),
            }, 3, kEaseSmooth};
            c.keyframes[7] = AnimKeyframe{43, {
                bk(BoneId::ShoulderL, 0, 0, 0, -18, 0, 24),
                bk(BoneId::ShoulderR, 0, 0, 0, 18, 0, 24),
            }, 2, kEaseSmooth};
            return c;

        case SpecialBehavior::DrumSlam:
            if (phase == 1u) {
                // Phase 1: Aerial overhead clasped twin-fist Meteor Hammer
                c.keyframe_count = 4;
                c.keyframes[0] = AnimKeyframe{0, {
                    bk(BoneId::Pelvis, -4, 4, 0, 0, 0, 16),
                    bk(BoneId::Spine, 0, 0, 0, 0, 0, 22),
                    bk(BoneId::ShoulderL, 0, 0, 0, -16, 0, 168),
                    bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 28),
                    bk(BoneId::ShoulderR, 0, 0, 0, 16, 0, 168),
                    bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 28),
                    bk(BoneId::HipL, 0, 0, 0, 0, 0, 48),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -78),
                    bk(BoneId::HipR, 0, 0, 0, 0, 0, 48),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -78),
                }, 10, kEaseAnticipate};
                c.keyframes[1] = AnimKeyframe{9, {
                    bk(BoneId::Pelvis, 10, -4, 0, 0, 0, -18),
                    bk(BoneId::Spine, 0, 0, 0, 0, 0, -46),
                    bk(BoneId::Head, 0, 0, 0, 0, 0, 24),
                    bk(BoneId::ShoulderL, 0, 0, 0, -12, 0, 42),
                    bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 16),
                    bk(BoneId::ShoulderR, 0, 0, 0, 12, 0, 42),
                    bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 16),
                    bk(BoneId::HipL, 0, 0, 0, 0, 0, -28),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -44),
                    bk(BoneId::HipR, 0, 0, 0, 0, 0, -28),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -44),
                }, 11, kEaseSnapOut};
                c.keyframes[2] = c.keyframes[1];
                c.keyframes[2].frame = 16;
                c.keyframes[2].ease_out = kEaseSmooth;
                c.keyframes[3] = AnimKeyframe{33, {
                    bk(BoneId::Pelvis, 0, 0, 0, 0, 0, 0),
                    bk(BoneId::ShoulderL, 0, 0, 0, -20, 0, 28),
                    bk(BoneId::ShoulderR, 0, 0, 0, 20, 0, 28),
                }, 3, kEaseSmooth};
                return c;
            }
            // Phase 0: Grounded alternating rapid heavy palm drum beats (f8 Right, f17 Left)
            c.keyframe_count = 5;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -8, 0, 0, -18, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -12, -16),
                bk(BoneId::ShoulderR, 0, 0, 0, 28, 0, 152),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 34),
                bk(BoneId::ShoulderL, 0, 0, 0, -24, 0, 48),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 44),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 24),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -34),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, -16),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -28),
            }, 10, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{8, {
                bk(BoneId::Pelvis, 6, -7, 0, 0, 22, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 20, -36),
                bk(BoneId::Head, 0, 0, 0, 0, -18, 18),
                bk(BoneId::ShoulderR, 0, 0, 0, 16, 0, 44),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 14),
                bk(BoneId::ShoulderL, 0, 0, 0, -28, 0, 154),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 32),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 26),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -38),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, -18),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -32),
            }, 11, kEaseSnapOut};
            c.keyframes[2] = AnimKeyframe{17, {
                bk(BoneId::Pelvis, 6, -7, 0, 0, -22, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -20, -36),
                bk(BoneId::Head, 0, 0, 0, 0, 18, 18),
                bk(BoneId::ShoulderL, 0, 0, 0, -16, 0, 44),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 14),
                bk(BoneId::ShoulderR, 0, 0, 0, 28, 0, 154),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 32),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 24),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -36),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, -16),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -30),
            }, 11, kEaseSnapOut};
            c.keyframes[3] = AnimKeyframe{22, {
                bk(BoneId::Pelvis, 2, -10, 0, 0, -10, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -8, -22),
                bk(BoneId::ShoulderR, 0, 0, 0, 24, 0, 134),
                bk(BoneId::ShoulderL, 0, 0, 0, -24, 0, 62),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 22),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -32),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, -14),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -28),
            }, 8, kEaseSmooth};
            c.keyframes[4] = AnimKeyframe{31, {
                bk(BoneId::Pelvis, 0, -8, 0, 0, -12, 0),
                bk(BoneId::ShoulderL, 0, 0, 0, -20, 0, 24),
                bk(BoneId::ShoulderR, 0, 0, 0, 20, 0, 24),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -28),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -26),
            }, 5, kEaseSmooth};
            return c;

        case SpecialBehavior::ArmoredRise:
            // Quake: fortified crouch ignition -> dual-arm skyward rocket pillar launch
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -14, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -26),
                bk(BoneId::Head, 0, 0, 0, 0, 0, 16),
                bk(BoneId::ShoulderL, 0, 0, 0, -28, 0, 18),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 114),
                bk(BoneId::ShoulderR, 0, 0, 0, 28, 0, 18),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 114),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 36),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -56),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 36),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -56),
            }, 11, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{7, {
                bk(BoneId::Pelvis, 4, 4, 0, 0, 18, 6),
                bk(BoneId::Spine, 0, 0, 0, 0, 12, 10),
                bk(BoneId::ShoulderR, 0, 0, 0, -14, 0, 176),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 6),
                bk(BoneId::ShoulderL, 0, 0, 0, 18, 0, 152),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 18),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, -16),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -20),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, -10),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -16),
            }, 10, kEaseSnapOut};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 22;
            c.keyframes[2].ease_out = kEaseSmooth;
            c.keyframes[3] = AnimKeyframe{39, {
                bk(BoneId::ShoulderL, 0, 0, 0, -24, 0, 48),
                bk(BoneId::ShoulderR, 0, 0, 0, 24, 0, 48),
            }, 2, kEaseSmooth};
            return c;

        case SpecialBehavior::CitadelAnchor:
            // Quake: dual high-raised siege gauntlets -> earth-anchoring gravity shock-dome slam
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -2, -6, 0, 0, -10, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, 14),
                bk(BoneId::Head, 0, 0, 0, 0, 10, -8),
                bk(BoneId::ShoulderL, 0, 0, 0, -40, 0, 148),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 34),
                bk(BoneId::ShoulderR, 0, 0, 0, 40, 0, 148),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 34),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 18),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -26),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, -14),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -24),
            }, 11, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{14, {
                bk(BoneId::Pelvis, 6, -6, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -44),
                bk(BoneId::Head, 0, 0, 0, 0, 0, 22),
                bk(BoneId::ShoulderL, 0, 0, 0, -28, 0, 42),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 18),
                bk(BoneId::ShoulderR, 0, 0, 0, 28, 0, 42),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 18),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 26),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -40),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, -20),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -34),
            }, 11, kEaseSnapOut};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 22;
            c.keyframes[2].ease_out = kEaseSmooth;
            c.keyframes[3] = AnimKeyframe{41, {
                bk(BoneId::Pelvis, 0, -6, 0, 0, -10, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -12),
                bk(BoneId::ShoulderL, 0, 0, 0, -26, 0, 38),
                bk(BoneId::ShoulderR, 0, 0, 0, 26, 0, 34),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 20),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -32),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, -16),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -28),
            }, 8, kEaseSmooth};
            return c;

        case SpecialBehavior::PsiFlash:
            if (phase == 1u) {
                c.keyframe_count = 3;
                c.keyframes[0] = AnimKeyframe{0, {
                    bk(BoneId::Spine, 0, 0, 0, 0, 0, 18),
                    bk(BoneId::ShoulderL, 0, 0, 0, -46, 0, 118),
                    bk(BoneId::ShoulderR, 0, 0, 0, 46, 0, 118),
                    bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 18),
                    bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 18),
                }, 5, kEaseSnapOut};
                c.keyframes[1] = AnimKeyframe{8, {
                    bk(BoneId::Spine, 0, 0, 0, 0, 0, 8),
                    bk(BoneId::ShoulderL, 0, 0, 0, -24, 0, 84),
                    bk(BoneId::ShoulderR, 0, 0, 0, 24, 0, 84),
                }, 3, kEaseSmooth};
                c.keyframes[2] = AnimKeyframe{18, {
                    bk(BoneId::ShoulderL, 0, 0, 0, -10, 0, 28),
                    bk(BoneId::ShoulderR, 0, 0, 0, 10, 0, 28),
                }, 2, kEaseSmooth};
                return c;
            }
            c.loop = 1;
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, 2, 0, 0, 0, -6),
                bk(BoneId::Head, 0, 0, 0, 0, 0, 10),
                bk(BoneId::ShoulderL, 0, 0, 0, -22, 0, 146),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 26),
                bk(BoneId::ShoulderR, 0, 0, 0, 22, 0, 146),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 26),
            }, 6, kEaseSmooth};
            c.keyframes[1] = AnimKeyframe{14, {
                bk(BoneId::Pelvis, 0, 6, 0, 0, 0, -4),
                bk(BoneId::Head, 0, 0, 0, 0, 0, 12),
                bk(BoneId::ShoulderL, 0, 0, 0, -28, 0, 154),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 18),
                bk(BoneId::ShoulderR, 0, 0, 0, 28, 0, 154),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 18),
            }, 6, kEaseSmooth};
            c.keyframes[2] = c.keyframes[0];
            c.keyframes[2].frame = 28;
            return c;

        case SpecialBehavior::PsiBurn:
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Spine, 0, 0, 0, 0, -28, 6),
                bk(BoneId::ShoulderR, 0, 0, 0, 18, 0, 42),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 96),
                bk(BoneId::ShoulderL, 0, 0, 0, -14, 0, 56),
            }, 4, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{14, {
                bk(BoneId::Pelvis, 8, -4, 0, 0, 22, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 26, -16),
                bk(BoneId::ShoulderR, 0, 0, 0, 8, 0, 92),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 6),
                bk(BoneId::ShoulderL, 0, 0, 0, -18, 0, 42),
            }, 5, kEaseSnapOut};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 22;
            c.keyframes[2].ease_out = kEaseSmooth;
            c.keyframes[3] = AnimKeyframe{38, {
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 24),
            }, 1, kEaseSmooth};
            return c;

        case SpecialBehavior::PsiRocket:
            if (phase == 1u) {
                c.keyframe_count = 3;
                c.keyframes[0] = AnimKeyframe{0, {
                    bk(BoneId::Spine, 0, 0, 0, 0, 0, -20),
                    bk(BoneId::Head, 0, 0, 0, 0, 0, 18),
                    bk(BoneId::ShoulderL, 0, 0, 0, -16, 0, -54),
                    bk(BoneId::ShoulderR, 0, 0, 0, 16, 0, 168),
                    bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 8),
                    bk(BoneId::HipL, 0, 0, 0, 0, 0, -32),
                    bk(BoneId::HipR, 0, 0, 0, 0, 0, 28),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -82),
                }, 8, kEaseSnapOut};
                c.keyframes[1] = c.keyframes[0];
                c.keyframes[1].frame = 14;
                c.keyframes[2] = AnimKeyframe{22, {
                    bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 42),
                }, 1, kEaseSmooth};
                return c;
            }
            c.loop = 1;
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, 4, 0, 0, 0, 6),
                bk(BoneId::ShoulderL, 0, 0, 0, -28, 0, 108),
                bk(BoneId::ShoulderR, 0, 0, 0, 28, 0, 108),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -38),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -24),
            }, 5, kEaseSmooth};
            c.keyframes[1] = AnimKeyframe{12, {
                bk(BoneId::Pelvis, 0, 8, 0, 0, 0, 10),
                bk(BoneId::ShoulderL, 0, 0, 0, -36, 0, 128),
                bk(BoneId::ShoulderR, 0, 0, 0, 36, 0, 128),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -48),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -30),
            }, 5, kEaseSmooth};
            c.keyframes[2] = c.keyframes[0];
            c.keyframes[2].frame = 24;
            return c;

        case SpecialBehavior::PsiMagnet:
            if (phase == 1u) {
                c.keyframe_count = 2;
                c.keyframes[0] = AnimKeyframe{0, {
                    bk(BoneId::ShoulderL, 0, 0, 0, -54, 0, 96),
                    bk(BoneId::ShoulderR, 0, 0, 0, 54, 0, 96),
                }, 2, kEaseSnapOut};
                c.keyframes[1] = AnimKeyframe{10, {
                    bk(BoneId::ShoulderL, 0, 0, 0, -14, 0, 28),
                    bk(BoneId::ShoulderR, 0, 0, 0, 14, 0, 28),
                }, 2, kEaseSmooth};
                return c;
            }
            c.loop = 1;
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -6, 0, 0, 0, 0),
                bk(BoneId::ShoulderL, 0, 0, 0, -28, 0, 62),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 74),
                bk(BoneId::ShoulderR, 0, 0, 0, 28, 0, 62),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 74),
            }, 5, kEaseSmooth};
            c.keyframes[1] = AnimKeyframe{12, {
                bk(BoneId::Pelvis, 0, -4, 0, 0, 0, 0),
                bk(BoneId::ShoulderL, 0, 0, 0, -34, 0, 72),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 64),
                bk(BoneId::ShoulderR, 0, 0, 0, 34, 0, 72),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 64),
            }, 5, kEaseSmooth};
            c.keyframes[2] = c.keyframes[0];
            c.keyframes[2].frame = 24;
            return c;

        case SpecialBehavior::PocketVault:
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Spine, 0, 0, 0, 0, -18, 10),
                bk(BoneId::ShoulderR, 0, 0, 0, 18, 0, 118),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 22),
                bk(BoneId::ShoulderL, 0, 0, 0, -16, 0, 48),
            }, 4, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{8, {
                bk(BoneId::Pelvis, 6, -4, 0, 0, 16, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 18, -14),
                bk(BoneId::ShoulderR, 0, 0, 0, 12, 0, 82),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 12),
                bk(BoneId::ShoulderL, 0, 0, 0, -18, 0, 26),
            }, 5, kEaseSnapOut};
            c.keyframes[2] = AnimKeyframe{26, {
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 24),
            }, 1, kEaseSmooth};
            return c;

        case SpecialBehavior::DroneRocket:
            if (phase == 1u) {
                // Seated rocket-mount riding pose (knees tucked straddling drone)
                c.loop = 1;
                c.keyframe_count = 3;
                c.keyframes[0] = AnimKeyframe{0, {
                    bk(BoneId::Pelvis, 0, -10, 0, 0, 0, 0),
                    bk(BoneId::Spine, 0, 0, 0, 0, 0, -24),
                    bk(BoneId::Head, 0, 0, 0, 0, 0, 18),
                    bk(BoneId::ShoulderL, 0, 0, 0, -20, 0, 68),
                    bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 32),
                    bk(BoneId::ShoulderR, 0, 0, 0, 20, 0, 68),
                    bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 32),
                    bk(BoneId::HipL, 0, 0, 0, -18, 0, 62),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -96),
                    bk(BoneId::HipR, 0, 0, 0, 18, 0, 62),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -96),
                }, 11, kEaseSmooth};
                c.keyframes[1] = AnimKeyframe{8, {
                    bk(BoneId::Pelvis, 0, -8, 0, 0, 0, 0),
                    bk(BoneId::Spine, 0, 0, 0, 0, 0, -28),
                    bk(BoneId::Head, 0, 0, 0, 0, 0, 20),
                    bk(BoneId::ShoulderL, 0, 0, 0, -22, 0, 74),
                    bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 28),
                    bk(BoneId::ShoulderR, 0, 0, 0, 22, 0, 74),
                    bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 28),
                    bk(BoneId::HipL, 0, 0, 0, -18, 0, 64),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -98),
                    bk(BoneId::HipR, 0, 0, 0, 18, 0, 64),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -98),
                }, 11, kEaseSmooth};
                c.keyframes[2] = c.keyframes[0];
                c.keyframes[2].frame = 16;
                return c;
            }
            // Tap launch startup pose
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -4, -8, 0, 0, -20, 0),
                bk(BoneId::ShoulderR, 0, 0, 0, 14, 0, 38),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 88),
                bk(BoneId::ShoulderL, 0, 0, 0, -14, 0, 44),
            }, 4, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{12, {
                bk(BoneId::Pelvis, 6, -4, 0, 0, 14, 0),
                bk(BoneId::ShoulderR, 0, 0, 0, 10, 0, 92),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 8),
                bk(BoneId::ShoulderL, 0, 0, 0, -18, 0, 28),
            }, 4, kEaseSnapOut};
            c.keyframes[2] = AnimKeyframe{30, {
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 24),
            }, 1, kEaseSmooth};
            return c;

        case SpecialBehavior::BalloonLift:
            if (phase == 1u) {
                // Dangling-legs hover pose suspended beneath twin balloons
                c.loop = 1;
                c.keyframe_count = 3;
                c.keyframes[0] = AnimKeyframe{0, {
                    bk(BoneId::Spine, 0, 0, 0, 0, 0, 6),
                    bk(BoneId::ShoulderL, 0, 0, 0, -28, 0, 122),
                    bk(BoneId::ShoulderR, 0, 0, 0, 28, 0, 122),
                    bk(BoneId::HipL, 0, 0, 0, 0, 0, 12),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -26),
                    bk(BoneId::HipR, 0, 0, 0, 0, 0, -10),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -34),
                }, 7, kEaseSmooth};
                c.keyframes[1] = AnimKeyframe{14, {
                    bk(BoneId::Spine, 0, 0, 0, 0, 0, -4),
                    bk(BoneId::ShoulderL, 0, 0, 0, -22, 0, 114),
                    bk(BoneId::ShoulderR, 0, 0, 0, 22, 0, 114),
                    bk(BoneId::HipL, 0, 0, 0, 0, 0, -12),
                    bk(BoneId::KneeL, 0, 0, 0, 0, 0, -38),
                    bk(BoneId::HipR, 0, 0, 0, 0, 0, 14),
                    bk(BoneId::KneeR, 0, 0, 0, 0, 0, -22),
                }, 7, kEaseSmooth};
                c.keyframes[2] = c.keyframes[0];
                c.keyframes[2].frame = 28;
                return c;
            }
            c.keyframe_count = 2;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -8, 0, 0, 0, 0),
                bk(BoneId::ShoulderL, 0, 0, 0, -20, 0, 74),
                bk(BoneId::ShoulderR, 0, 0, 0, 20, 0, 74),
            }, 3, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{8, {
                bk(BoneId::Pelvis, 0, 4, 0, 0, 0, 0),
                bk(BoneId::ShoulderL, 0, 0, 0, -32, 0, 134),
                bk(BoneId::ShoulderR, 0, 0, 0, 32, 0, 134),
            }, 3, kEaseSnapOut};
            return c;

        case SpecialBehavior::HoloTree:
            if (phase == 1u) {
                // Water / charge spray forward hold
                c.keyframe_count = 3;
                c.keyframes[0] = AnimKeyframe{0, {
                    bk(BoneId::Pelvis, -4, -6, 0, 0, 0, 0),
                    bk(BoneId::Spine, 0, 0, 0, 0, 0, -10),
                    bk(BoneId::ShoulderR, 0, 0, 0, 10, 0, 78),
                    bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 22),
                    bk(BoneId::ShoulderL, 0, 0, 0, -14, 0, 68),
                    bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 36),
                }, 6, kEaseAnticipate};
                c.keyframes[1] = AnimKeyframe{10, {
                    bk(BoneId::Pelvis, 4, -8, 0, 0, 0, 0),
                    bk(BoneId::Spine, 0, 0, 0, 0, 0, -16),
                    bk(BoneId::ShoulderR, 0, 0, 0, 10, 0, 88),
                    bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 12),
                    bk(BoneId::ShoulderL, 0, 0, 0, -14, 0, 82),
                    bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 24),
                }, 6, kEaseSmooth};
                c.keyframes[2] = AnimKeyframe{28, {
                    bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 24),
                    bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 24),
                }, 2, kEaseSmooth};
                return c;
            }
            if (phase == 2u) {
                // Laser-hatchet chop swing
                c.keyframe_count = 4;
                c.keyframes[0] = AnimKeyframe{0, {
                    bk(BoneId::Pelvis, -6, -8, 0, 0, 28, 0),
                    bk(BoneId::Spine, 0, 0, 0, 0, 24, 16),
                    bk(BoneId::ShoulderR, 0, 0, 0, 24, 0, 152),
                    bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 48),
                    bk(BoneId::ShoulderL, 0, 0, 0, -24, 0, 144),
                    bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 48),
                }, 6, kEaseAnticipate};
                c.keyframes[1] = AnimKeyframe{8, {
                    bk(BoneId::Pelvis, 10, -12, 0, 0, -26, 0),
                    bk(BoneId::Spine, 0, 0, 0, 0, -22, -28),
                    bk(BoneId::ShoulderR, 0, 0, 0, 12, 0, 48),
                    bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 14),
                    bk(BoneId::ShoulderL, 0, 0, 0, -12, 0, 42),
                    bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 18),
                }, 6, kEaseSnapOut};
                c.keyframes[2] = c.keyframes[1];
                c.keyframes[2].frame = 14;
                c.keyframes[3] = AnimKeyframe{27, {
                    bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 24),
                    bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 24),
                }, 2, kEaseSmooth};
                return c;
            }
            // Phase 0: crouched seed-planting pose
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -24, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -28),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 56),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -88),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 32),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -76),
                bk(BoneId::ShoulderR, 0, 0, 0, 10, 0, 32),
                bk(BoneId::ShoulderL, 0, 0, 0, -10, 0, 32),
            }, 8, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{10, {
                bk(BoneId::Pelvis, 6, -30, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -34),
                bk(BoneId::ShoulderR, 0, 0, 0, 8, 0, 22),
                bk(BoneId::ShoulderL, 0, 0, 0, -8, 0, 22),
            }, 4, kEaseSnapOut};
            c.keyframes[2] = AnimKeyframe{26, {
                bk(BoneId::Pelvis, 0, -4, 0, 0, 0, 0),
            }, 1, kEaseSmooth};
            return c;

        case SpecialBehavior::PhaseShift:
            if (phase == 2u) {
                // Dry fizzle on cooldown
                c.keyframe_count = 2;
                c.keyframes[0] = AnimKeyframe{0, {
                    bk(BoneId::Spine, 0, 0, 0, 0, 12, -10),
                    bk(BoneId::ShoulderR, 0, 0, 0, 12, 0, 34),
                    bk(BoneId::ShoulderL, 0, 0, 0, -12, 0, 34),
                }, 3, kEaseSmooth};
                c.keyframes[1] = AnimKeyframe{10, {
                    bk(BoneId::Spine, 0, 0, 0, 0, 0, 0),
                }, 1, kEaseSmooth};
                return c;
            }
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -10, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -24),
                bk(BoneId::ShoulderR, 0, 0, 0, -18, 0, 52),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 96),
                bk(BoneId::ShoulderL, 0, 0, 0, 18, 0, 52),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 96),
            }, 6, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{8, {
                bk(BoneId::Pelvis, 0, 4, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, 18),
                bk(BoneId::ShoulderR, 0, 0, 0, 64, 0, 118),
                bk(BoneId::ShoulderL, 0, 0, 0, -64, 0, 118),
            }, 4, kEaseSnapOut};
            c.keyframes[2] = AnimKeyframe{19, {
                bk(BoneId::Pelvis, 0, 0, 0, 0, 0, 0),
            }, 1, kEaseSmooth};
            return c;

        case SpecialBehavior::HydroStream:
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -4, -8, 0, 0, -14, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 12, -14),
                bk(BoneId::ShoulderR, 0, 0, 0, 8, 0, 88),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 10),
                bk(BoneId::ShoulderL, 0, 0, 0, -12, 0, 74),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 26),
            }, 6, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{phase == 1u ? 4u : 10u, {
                bk(BoneId::Pelvis, -10, -10, 0, 0, -18, 0),
                bk(BoneId::ShoulderR, 0, 0, 0, 6, 0, 96),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 4),
                bk(BoneId::ShoulderL, 0, 0, 0, -8, 0, 86),
            }, 4, kEaseSnapOut};
            c.keyframes[2] = AnimKeyframe{27, {
                bk(BoneId::Pelvis, 0, 0, 0, 0, 0, 0),
            }, 1, kEaseSmooth};
            return c;

        case SpecialBehavior::HydroSlide:
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -4, -18, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -18, -36),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 72),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -18),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, -48),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -76),
                bk(BoneId::ShoulderR, 0, 0, 0, 14, 0, 94),
                bk(BoneId::ShoulderL, 0, 0, 0, -24, 0, -52),
            }, 8, kEaseSnapOut};
            c.keyframes[1] = c.keyframes[0];
            c.keyframes[1].frame = 16;
            c.keyframes[2] = AnimKeyframe{25, {
                bk(BoneId::Pelvis, 0, -4, 0, 0, 0, 0),
            }, 1, kEaseSmooth};
            return c;

        case SpecialBehavior::HydroSpiral:
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -12, 0, 0, 0, 0),
                bk(BoneId::ShoulderR, 0, 0, 0, 14, 0, 42),
            }, 2, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{6, {
                bk(BoneId::Spine, 0, 0, 0, 0, 120, 14),
                bk(BoneId::ShoulderR, 0, 0, 0, 16, 0, 168),
                bk(BoneId::ShoulderL, 0, 0, 0, -28, 0, 48),
            }, 3, kEaseSnapOut};
            c.keyframes[2] = AnimKeyframe{18, {
                bk(BoneId::Spine, 0, 0, 0, 0, 340, 10),
                bk(BoneId::ShoulderR, 0, 0, 0, 12, 0, 152),
            }, 2, kEaseSnapOut};
            c.keyframes[3] = AnimKeyframe{33, {
                bk(BoneId::Spine, 0, 0, 0, 0, 0, 0),
            }, 1, kEaseSmooth};
            return c;

        case SpecialBehavior::SolarBurst:
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -6, 0, 0, -20, 0),
                bk(BoneId::ShoulderR, 0, 0, 0, 28, 0, 144),
                bk(BoneId::ShoulderL, 0, 0, 0, -28, 0, 134),
            }, 3, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{12, {
                bk(BoneId::Spine, 0, 0, 0, 0, 18, 12),
                bk(BoneId::ShoulderR, 0, 0, 0, 20, 0, 118),
                bk(BoneId::ShoulderL, 0, 0, 0, -20, 0, -34),
            }, 3, kEaseSnapOut};
            c.keyframes[2] = AnimKeyframe{29, {
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 22),
            }, 1, kEaseSmooth};
            return c;

        case SpecialBehavior::BioDisc:
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Spine, 0, 0, 0, 0, -36, 0),
                bk(BoneId::ShoulderR, 0, 0, 0, 62, 0, 82),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 48),
            }, 3, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{phase == 1u ? 5u : 9u, {
                bk(BoneId::Spine, 0, 0, 0, 0, 32, -16),
                bk(BoneId::ShoulderR, 0, 0, 0, 8, 0, 92),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 6),
            }, 3, kEaseSnapOut};
            c.keyframes[2] = AnimKeyframe{27, {
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 20),
            }, 1, kEaseSmooth};
            return c;

        case SpecialBehavior::VineTether:
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Spine, 0, 0, 0, 0, -28, 12),
                bk(BoneId::ShoulderR, 0, 0, 0, 18, 0, 152),
                bk(BoneId::ShoulderL, 0, 0, 0, -24, 0, 34),
            }, 3, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{10, {
                bk(BoneId::Spine, 0, 0, 0, 0, 26, -14),
                bk(BoneId::ShoulderR, 0, 0, 0, 10, 0, 134),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 4),
            }, 3, kEaseSnapOut};
            c.keyframes[2] = AnimKeyframe{31, {
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 22),
            }, 1, kEaseSmooth};
            return c;

        case SpecialBehavior::PyroFlame:
            c.loop = (phase == 1u) ? 1u : 0u;
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -4, -6, 0, 0, -14, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 10, -12),
                bk(BoneId::ShoulderR, 0, 0, 0, 8, 0, 88),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 16),
                bk(BoneId::ShoulderL, 0, 0, 0, -10, 0, 84),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 18),
            }, 6, kEaseSmooth};
            c.keyframes[1] = AnimKeyframe{8, {
                bk(BoneId::Pelvis, -6, -8, 0, 0, -16, 0),
                bk(BoneId::ShoulderR, 0, 0, 0, 10, 0, 92),
                bk(BoneId::ShoulderL, 0, 0, 0, -12, 0, 88),
            }, 3, kEaseSmooth};
            c.keyframes[2] = c.keyframes[0];
            c.keyframes[2].frame = 16;
            return c;

        case SpecialBehavior::FlareBlitz:
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -6, -10, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -34),
                bk(BoneId::ShoulderR, 0, 0, 0, 26, 0, 62),
                bk(BoneId::ShoulderL, 0, 0, 0, -26, 0, -48),
            }, 4, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{8, {
                bk(BoneId::Pelvis, 14, -8, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -52),
                bk(BoneId::Head, 0, 0, 0, 0, 0, 38),
                bk(BoneId::ShoulderR, 0, 0, 0, 34, 0, -42),
                bk(BoneId::ShoulderL, 0, 0, 0, -34, 0, -42),
            }, 5, kEaseSnapOut};
            c.keyframes[2] = AnimKeyframe{37, {
                bk(BoneId::Pelvis, 0, 0, 0, 0, 0, 0),
            }, 1, kEaseSmooth};
            return c;

        case SpecialBehavior::PyroAscent:
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -14, 0, 0, 0, 0),
                bk(BoneId::ShoulderR, 0, 0, 0, 24, 0, 34),
                bk(BoneId::ShoulderL, 0, 0, 0, -24, 0, 34),
            }, 3, kEaseAnticipate};
            c.keyframes[1] = AnimKeyframe{6, {
                bk(BoneId::Spine, 0, 0, 0, 0, 90, 12),
                bk(BoneId::ShoulderR, 0, 0, 0, 20, 0, 172),
                bk(BoneId::ShoulderL, 0, 0, 0, -36, 0, 128),
            }, 3, kEaseSnapOut};
            c.keyframes[2] = AnimKeyframe{35, {
                bk(BoneId::Spine, 0, 0, 0, 0, 0, 0),
            }, 1, kEaseSmooth};
            return c;

        default:
            break;
    }
    return c;
}

[[nodiscard]] constexpr AnimClip clip_for_blaster_melee(bool is_blitz) noexcept {
    AnimClip c{};
    if (is_blitz) {
        // Blitz (Holstered): Pulse Knee Burst (short-hop advancing knee launcher, active 5..9)
        c.keyframe_count = 4;
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Pelvis, -4, -12, 0, 0, -14, 0),
            bk(BoneId::Spine, 0, 0, 0, 0, 0, 12),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 26),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -64),
            bk(BoneId::ShoulderR, 0, 0, 0, 12, 0, 44),
            bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 82),
            bk(BoneId::ShoulderL, 0, 0, 0, -12, 0, 38),
            bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 74),
        }, 8, kEaseAnticipate};
        c.keyframes[1] = AnimKeyframe{5, {
            bk(BoneId::Pelvis, 10, 8, 0, 0, 16, 0),
            bk(BoneId::Spine, 0, 0, 0, 0, -14, -22),
            bk(BoneId::Head, 0, 0, 0, 0, 10, 16),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 114),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -104),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, -36),
            bk(BoneId::KneeL, 0, 0, 0, 0, 0, -48),
            bk(BoneId::ShoulderR, 0, 0, 0, 18, 0, -46),
            bk(BoneId::ShoulderL, 0, 0, 0, -18, 0, -52),
        }, 9, kEaseSnapOut};
        c.keyframes[2] = c.keyframes[1];
        c.keyframes[2].frame = 9;
        c.keyframes[2].ease_out = kEaseSmooth;
        c.keyframes[3] = AnimKeyframe{23, {
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 16),
            bk(BoneId::KneeR, 0, 0, 0, 0, 0, -28),
        }, 2, kEaseSmooth};
        return c;
    }
    // Vanguard (Holstered): Aegis Palm Surge (forward palm shock, active 7..11)
    c.keyframe_count = 4;
    c.keyframes[0] = AnimKeyframe{0, {
        bk(BoneId::Pelvis, -8, -10, 0, 0, -42, 0),
        bk(BoneId::Spine, 0, 0, 0, 0, -18, 8),
        bk(BoneId::Head, 0, 0, 0, 0, 52, -4),
        bk(BoneId::ShoulderR, 0, 0, 0, 18, 0, -42),
        bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 102),
        bk(BoneId::ShoulderL, 0, 0, 0, -14, 0, 56),
        bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 74),
        bk(BoneId::HipL, 0, 0, 0, 0, 22, 26),
        bk(BoneId::KneeL, 0, 0, 0, 0, 0, -40),
        bk(BoneId::HipR, 0, 0, 0, 0, 18, -22),
        bk(BoneId::KneeR, 0, 0, 0, 0, 0, -30),
    }, 11, kEaseAnticipate};
    c.keyframes[1] = AnimKeyframe{7, {
        bk(BoneId::Pelvis, 14, -8, 0, 0, 28, 0),
        bk(BoneId::Spine, 0, 0, 0, 0, 22, -16),
        bk(BoneId::Chest, 0, 0, 0, 0, 14, 0),
        bk(BoneId::Head, 0, 0, 0, 0, -42, 10),
        bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 92),
        bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 4),
        bk(BoneId::ShoulderL, 0, 0, 0, -16, 0, -46),
        bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 76),
        bk(BoneId::HipL, 0, 0, 0, 0, -18, 42),
        bk(BoneId::KneeL, 0, 0, 0, 0, 0, -46),
        bk(BoneId::HipR, 0, 0, 0, 0, -18, -32),
        bk(BoneId::KneeR, 0, 0, 0, 0, 0, -18),
    }, 12, kEaseSnapOut};
    c.keyframes[2] = c.keyframes[1];
    c.keyframes[2].frame = 11;
    c.keyframes[2].ease_out = kEaseSmooth;
    c.keyframes[3] = AnimKeyframe{25, {
        bk(BoneId::Pelvis, 0, -2, 0, 0, 0, 0),
        bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 18),
        bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 32),
    }, 3, kEaseSmooth};
    return c;
}

[[nodiscard]] constexpr AnimClip clip_for_ultimate_active(CharacterId cid) noexcept {
    AnimClip c{};
    c.keyframe_count = 4;
    if (cid == CharacterId::Fluxo) {
        // Tri-Core Convergence: poised hovering prism stance channeling all 3 elements forward
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Pelvis, 0, 6, 0, 0, 0, 0),
            bk(BoneId::Spine, 0, 0, 0, 0, 0, 14),
            bk(BoneId::ShoulderR, 0, 0, 0, 58, 0, 134),
            bk(BoneId::ShoulderL, 0, 0, 0, -58, 0, 134),
        }, 4, kEaseAnticipate};
        c.keyframes[1] = AnimKeyframe{18, {
            bk(BoneId::Pelvis, 6, 12, 0, 0, 0, 0),
            bk(BoneId::Spine, 0, 0, 0, 0, 0, -18),
            bk(BoneId::ShoulderR, 0, 0, 0, 14, 0, 92),
            bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 4),
            bk(BoneId::ShoulderL, 0, 0, 0, -14, 0, 92),
            bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 4),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, -24),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, 18),
        }, 8, kEaseSnapOut};
        c.keyframes[2] = c.keyframes[1];
        c.keyframes[2].frame = 48;
        c.keyframes[3] = AnimKeyframe{60, {
            bk(BoneId::Pelvis, 0, 0, 0, 0, 0, 0),
        }, 1, kEaseSmooth};
        return c;
    }
    if (cid == CharacterId::Civic) {
        // Tower Blitz rapid horizontal dash + blueprint detonation pose
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Pelvis, -6, -12, 0, 0, -22, 0),
            bk(BoneId::Spine, 0, 0, 0, 0, 0, -20),
            bk(BoneId::ShoulderR, 0, 0, 0, 14, 0, 48),
            bk(BoneId::ShoulderL, 0, 0, 0, -14, 0, 62),
        }, 4, kEaseAnticipate};
        c.keyframes[1] = AnimKeyframe{11, {
            bk(BoneId::Pelvis, 14, -8, 0, 0, 16, 0),
            bk(BoneId::Spine, 0, 0, 0, 0, 0, -32),
            bk(BoneId::ShoulderR, 0, 0, 0, 8, 0, 104),
            bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 6),
            bk(BoneId::ShoulderL, 0, 0, 0, -24, 0, -38),
            bk(BoneId::HipR, 0, 0, 0, 0, 0, 48),
            bk(BoneId::HipL, 0, 0, 0, 0, 0, -42),
        }, 7, kEaseSnapOut};
        c.keyframes[2] = AnimKeyframe{41, {
            bk(BoneId::Pelvis, 0, 4, 0, 0, 0, 12),
            bk(BoneId::ShoulderR, 0, 0, 0, 28, 0, 158),
            bk(BoneId::ShoulderL, 0, 0, 0, -28, 0, 158),
        }, 3, kEaseSnapOut};
        c.keyframes[3] = AnimKeyframe{54, {
            bk(BoneId::Pelvis, 0, 0, 0, 0, 0, 0),
        }, 1, kEaseSmooth};
        return c;
    }
    if (cid == CharacterId::Titan || cid == CharacterId::Quake) {
        c.keyframes[0] = AnimKeyframe{0, {
            bk(BoneId::Pelvis, 0, 4, 0, 0, 0, 14),
            bk(BoneId::ShoulderL, 0, 0, 0, -28, 0, 168),
            bk(BoneId::ShoulderR, 0, 0, 0, 28, 0, 168),
        }, 3, kEaseAnticipate};
        c.keyframes[1] = AnimKeyframe{13, {
            bk(BoneId::Pelvis, 8, -14, 0, 0, 0, -38),
            bk(BoneId::ShoulderL, 0, 0, 0, -26, 0, 38),
            bk(BoneId::ShoulderR, 0, 0, 0, 26, 0, 38),
        }, 3, kEaseSnapOut};
        c.keyframes[2] = c.keyframes[1];
        c.keyframes[2].frame = 36;
        c.keyframes[3] = AnimKeyframe{60, {
            bk(BoneId::Pelvis, 0, -2, 0, 0, 0, 0),
        }, 1, kEaseSmooth};
        return c;
    }
    c.keyframes[0] = AnimKeyframe{0, {
        bk(BoneId::Pelvis, -6, -8, 0, 0, -28, 0),
        bk(BoneId::ShoulderL, 0, 0, 0, -18, 0, 56),
        bk(BoneId::ShoulderR, 0, 0, 0, 18, 0, 56),
    }, 3, kEaseAnticipate};
    c.keyframes[1] = AnimKeyframe{11, {
        bk(BoneId::Pelvis, 12, -4, 0, 0, 22, 0),
        bk(BoneId::Spine, 0, 0, 0, 0, 16, -18),
        bk(BoneId::ShoulderL, 0, 0, 0, -12, 0, 88),
        bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 10),
        bk(BoneId::ShoulderR, 0, 0, 0, 12, 0, 92),
        bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 8),
    }, 6, kEaseSnapOut};
    c.keyframes[2] = c.keyframes[1];
    c.keyframes[2].frame = 38;
    c.keyframes[3] = AnimKeyframe{56, {
        bk(BoneId::Pelvis, 0, 0, 0, 0, 0, 0),
    }, 1, kEaseSmooth};
    return c;
}

}  // namespace detail

[[nodiscard]] constexpr AnimClip get_builtin_clip(
    AnimStyle style,
    ActionState state,
    MoveId move) noexcept {
    return detail::clip_for_state(style, state, move);
}

[[nodiscard]] constexpr AnimClip resolve_fighter_clip(
    CharacterId cid,
    ActionState state,
    MoveId move,
    const SimRules& rules) noexcept {
    const std::size_t cidx = static_cast<std::size_t>(cid) < kCharacterCount
        ? static_cast<std::size_t>(cid)
        : 0u;
    if (rules.anim_bank != nullptr) {
        const CharacterAnimOverrides& co = rules.anim_bank->characters[cidx];
        if (state == ActionState::Attack || state == ActionState::Grab || state == ActionState::LedgeAttack) {
            const std::size_t midx = static_cast<std::size_t>(move);
            if (midx < kMoveCount && co.moves[midx].has_override != 0u) {
                return co.moves[midx].clip;
            }
        } else {
            const int es = action_state_to_editable(state);
            if (es >= 0 && static_cast<std::size_t>(es) < kEditableAnimStateCount &&
                co.states[static_cast<std::size_t>(es)].has_override != 0u) {
                return co.states[static_cast<std::size_t>(es)].clip;
            }
        }
    }
    if (state == ActionState::Attack) {
        const SpecialBehavior sb = rules.move(cid, move).special_behavior;
        if (is_state_machine_special_behavior(sb)) {
            return detail::clip_for_special_behavior(sb, 0u);
        }
        switch (sb) {
            case SpecialBehavior::ChargePunch:
                return detail::clip_for_state(AnimStyle::Heavy, state, move);
            case SpecialBehavior::SeismicWave:
                return detail::clip_for_state(AnimStyle::Siege, state, move);
            case SpecialBehavior::InhaleCopy:
                return detail::clip_for_state(AnimStyle::Floaty, state, move);
            case SpecialBehavior::Reflector:
                return detail::clip_for_state(AnimStyle::Spacie, state, move);
            case SpecialBehavior::Standard:
            default:
                break;
        }
    }
    return detail::clip_for_state(rules.character(cid).anim_style, state, move);
}

[[nodiscard]] constexpr SkeletonLocalPose eval_anim_clip(
    const AnimClip& clip,
    uint16_t state_frame,
    bool allow_loop = true) noexcept {
    return detail::eval_clip(clip, state_frame, allow_loop);
}

[[nodiscard]] constexpr SkeletonLocalPose sample_local_pose(
    AnimStyle style,
    ActionState state,
    MoveId move,
    uint16_t state_frame) noexcept {
    const AnimClip clip = detail::clip_for_state(style, state, move);
    return detail::eval_clip(clip, state_frame);
}

[[nodiscard]] constexpr SkeletonLocalPose sample_local_pose(
    CharacterId cid,
    ActionState state,
    MoveId move,
    uint16_t state_frame) noexcept {
    return sample_local_pose(get_character_def(cid).anim_style, state, move, state_frame);
}

[[nodiscard]] constexpr SkeletonWorldPose sample_fighter_pose(
    const FighterState& fighter,
    const SimRules& rules,
    uint16_t idle_phase_offset = 0u) noexcept {
    const CharacterDef& def = effective_character_def(fighter, rules);
    const MoveId move = static_cast<MoveId>(fighter.active_move_id);
    const CharacterId clip_cid =
        (fighter.action_state == ActionState::Attack || fighter.action_state == ActionState::SpecialCharge)
            ? effective_move_character(fighter, move, rules)
            : fighter.character_id;
    bool has_move_override = false;
    bool has_state_override = false;
    if (rules.anim_bank != nullptr) {
        const std::size_t cidx = static_cast<std::size_t>(clip_cid) < kCharacterCount
            ? static_cast<std::size_t>(clip_cid) : 0u;
        const CharacterAnimOverrides& co = rules.anim_bank->characters[cidx];
        if (fighter.action_state == ActionState::Attack ||
            fighter.action_state == ActionState::Grab ||
            fighter.action_state == ActionState::LedgeAttack) {
            const std::size_t midx = static_cast<std::size_t>(move);
            if (midx < kMoveCount && co.moves[midx].has_override != 0u) {
                has_move_override = true;
            }
        } else {
            const int es = action_state_to_editable(fighter.action_state);
            if (es >= 0 && static_cast<std::size_t>(es) < kEditableAnimStateCount &&
                co.states[static_cast<std::size_t>(es)].has_override != 0u) {
                has_state_override = true;
            }
        }
    }
    const SpecialBehavior active_sb =
        (fighter.action_state == ActionState::Attack)
            ? effective_move_def(fighter, move, rules).special_behavior
            : SpecialBehavior::Standard;
    const bool use_fluxo_alt_style =
        !has_move_override && !has_state_override &&
        clip_cid == fighter.character_id &&
        fighter.character_id == CharacterId::Fluxo &&
        fluxo_form(fighter) > 0u &&
        (fighter.action_state != ActionState::Attack || active_sb == SpecialBehavior::Standard);
    const AnimClip clip =
        (fighter.action_state == ActionState::Ultimate && fighter.special_phase == 1u)
            ? detail::clip_for_ultimate_active(fighter.character_id)
            : ((!has_move_override && fighter.action_state == ActionState::Attack &&
                is_state_machine_special_behavior(active_sb))
                   ? detail::clip_for_special_behavior(active_sb, fighter.special_phase)
                   : ((!has_move_override && fighter.action_state == ActionState::Attack &&
                       active_sb == SpecialBehavior::BlasterChargeOrMelee &&
                       fighter.special_phase == 2u)
                          ? detail::clip_for_blaster_melee(clip_cid == CharacterId::Blitz)
                          : (use_fluxo_alt_style
                                 ? detail::clip_for_state(def.anim_style, fighter.action_state, move)
                                 : resolve_fighter_clip(clip_cid, fighter.action_state, move, rules))));
    uint16_t eval_frame = fighter.state_frame;
    if (fighter.action_state == ActionState::Idle && clip.loop != 0u && idle_phase_offset != 0u &&
        clip.keyframe_count >= 2u) {
        const uint16_t last_frame = clip.keyframes[clip.keyframe_count - 1u].frame;
        if (last_frame > 0u) {
            const uint32_t shifted =
                static_cast<uint32_t>(fighter.state_frame) + static_cast<uint32_t>(idle_phase_offset);
            eval_frame = static_cast<uint16_t>(shifted % static_cast<uint32_t>(last_frame));
        }
    }
    SkeletonLocalPose local = detail::eval_clip(clip, eval_frame);
    if (fighter.action_state == ActionState::StrongCharge) {
        const int32_t amp = 1 + static_cast<int32_t>(fighter.strong_charge / 20u);
        const int32_t sgn = ((fighter.strong_charge & 1u) != 0u) ? 1 : -1;
        local.bones[static_cast<std::size_t>(BoneId::Pelvis)].offset.x +=
            Fixed32::from_ratio(sgn * amp, 100);
        local.bones[static_cast<std::size_t>(BoneId::Spine)].rz =
            static_cast<Angle16>(
                static_cast<int32_t>(local.bones[static_cast<std::size_t>(BoneId::Spine)].rz) +
                static_cast<int32_t>(degrees_to_bam(sgn * (1 + amp / 2))));
    }
    if (!has_move_override &&
        ((fighter.action_state == ActionState::Attack &&
          (active_sb == SpecialBehavior::AimableDashRise ||
           active_sb == SpecialBehavior::PsiRocket) &&
          fighter.special_phase == 1u))) {
        const Fixed32 local_x = cos_bam(fighter.special_angle) * Fixed32::from_int(fighter.facing);
        const Fixed32 local_y = sin_bam(fighter.special_angle);
        const Angle16 local_ang = atan2_bam(local_y, local_x);
        local.bones[static_cast<std::size_t>(BoneId::Pelvis)].rz =
            static_cast<Angle16>(static_cast<int32_t>(local_ang) - static_cast<int32_t>(kAngle90));
    }
    SkeletonWorldPose pose = evaluate_skeleton(
        Vec3{fighter.pos.x, fighter.pos.y, Fixed32::zero()},
        fighter.facing,
        def.rest_offsets,
        local);

    // Universal bone-anchored LedgeHang & smooth LedgeClimb hand alignment:
    // Shifts the evaluated skeleton so HandL/HandR midpoint grips squarely on the ledge lip
    // for every archetype height (from compact Zephyr to towering Titan/Quake) and custom slot!
    if (fighter.action_state == ActionState::LedgeHang ||
        (fighter.action_state == ActionState::LedgeClimb && fighter.state_frame < 16u)) {
        const SkeletonWorldPose ref_pose =
            (fighter.action_state == ActionState::LedgeHang)
                ? pose
                : evaluate_skeleton(
                      Vec3{fighter.pos.x, fighter.pos.y, Fixed32::zero()},
                      fighter.facing,
                      def.rest_offsets,
                      detail::eval_clip(
                          resolve_fighter_clip(clip_cid, ActionState::LedgeHang, MoveId::None, rules), 0u));
        const Vec3 hl = ref_pose.bones[static_cast<std::size_t>(BoneId::HandL)].pos;
        const Vec3 hr = ref_pose.bones[static_cast<std::size_t>(BoneId::HandR)].pos;
        const Fixed32 hand_mid_x = (hl.x + hr.x) / Fixed32::from_int(2);
        const Fixed32 hand_mid_y = (hl.y + hr.y) / Fixed32::from_int(2);
        const Fixed32 offstage_extra =
            (def.anim_style == AnimStyle::Floaty)
                ? Fixed32::from_ratio(-32, 100)
                : Fixed32::from_ratio(-18, 100);
        const Fixed32 target_x =
            fighter.pos.x + (offstage_extra * Fixed32::from_int(fighter.facing));
        const Fixed32 target_y = fighter.pos.y - Fixed32::from_ratio(6, 100);
        Fixed32 shift_x = target_x - hand_mid_x;
        Fixed32 shift_y = target_y - hand_mid_y;
        if (fighter.action_state == ActionState::LedgeClimb) {
            const Fixed32 blend = Fixed32::from_ratio(
                static_cast<int32_t>(16u - fighter.state_frame), 16);
            shift_x = shift_x * blend;
            shift_y = shift_y * blend;
        }
        for (std::size_t b = 0; b < kBoneCount; ++b) {
            pose.bones[b].pos.x += shift_x;
            pose.bones[b].pos.y += shift_y;
        }
    }
    return pose;
}

[[nodiscard]] constexpr SkeletonWorldPose sample_fighter_pose(const FighterState& fighter) noexcept {
    return sample_fighter_pose(fighter, default_rules(), 0u);
}

}  // namespace edgecase::sim

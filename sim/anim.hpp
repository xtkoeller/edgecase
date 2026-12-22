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
        // Striker: Knee of Justice (aerial coil -> driving knee forward, arms swept back!)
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

    if (style == AnimStyle::Heavy && move == MoveId::ForwardSmash) {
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
        // Blitz: Low crouched Shine reflector pulse!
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
        }, 2};
        return c;
    }

    // ---- Overhauled Full-Body Saucy Base Combat Library ----
    switch (move) {
        case MoveId::Jab:
            // Boxing coil -> snappy straight cross with hip twist & guard recoil
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -4, -6, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 12, -8),
                bk(BoneId::Chest, 0, 0, 0, 0, 18, 0),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, -14),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 102),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 48),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 84),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 22),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -28),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, -16),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -22),
            }, 11};
            c.keyframes[1] = AnimKeyframe{3, {
                bk(BoneId::Pelvis, 10, -8, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -14, -14),
                bk(BoneId::Chest, 0, 0, 0, 0, -26, 0),
                bk(BoneId::Head, 0, 0, 0, 0, 16, 8),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 94),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 8),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, -34),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 92),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 30),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -34),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, -24),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -18),
            }, 12};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 6;
            c.keyframes[3] = AnimKeyframe{15, {
                bk(BoneId::Pelvis, 0, -2, 0, 0, 0, 0),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 18),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 36),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 18),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 36),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -14),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -12),
            }, 7};
            break;

        case MoveId::ForwardTilt:
            // Chambered high knee -> explosive whip snap kick with leanback counterweight
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -4, -8, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 10, 12),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 14),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -28),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 74),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -98),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 52),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 78),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, -22),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 66),
            }, 10};
            c.keyframes[1] = AnimKeyframe{6, {
                bk(BoneId::Pelvis, 6, -6, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -18, 22),
                bk(BoneId::Chest, 0, 0, 0, 0, -14, 0),
                bk(BoneId::Head, 0, 0, 0, 0, 12, -12),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 6),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -18),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 96),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -6),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, -44),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 68),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 38),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 82),
            }, 12};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 10;
            c.keyframes[3] = AnimKeyframe{23, {
                bk(BoneId::Pelvis, 0, -2, 0, 0, 0, 0),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 12),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -24),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -14),
            }, 4};
            break;

        case MoveId::UpTilt:
            // Coiled crouch -> twisting skyward uppercut
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -22, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 18, -18),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 16),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 96),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, -28),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 68),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 32),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -64),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 26),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -56),
            }, 10};
            c.keyframes[1] = AnimKeyframe{6, {
                bk(BoneId::Pelvis, 4, 4, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -22, 16),
                bk(BoneId::Chest, 0, 0, 0, 0, -16, 0),
                bk(BoneId::Head, 0, 0, 0, 0, 0, 14),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 168),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 14),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, -48),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 82),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 8),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -10),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, -12),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -14),
            }, 12};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 11;
            c.keyframes[3] = AnimKeyframe{23, {
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 20),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 32),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -12),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -12),
            }, 4};
            break;

        case MoveId::DownTilt:
            // Deep crouch chamber -> sweeping low leg thrust
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -40, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 14, -18),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 56),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -98),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 62),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -102),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 28),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 62),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, -24),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 56),
            }, 10};
            c.keyframes[1] = AnimKeyframe{5, {
                bk(BoneId::Pelvis, 8, -44, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -18, 22),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 44),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -96),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 88),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -6),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, -48),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 42),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 32),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 68),
            }, 10};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 9;
            c.keyframes[3] = AnimKeyframe{21, {
                bk(BoneId::Pelvis, 0, -28, 0, 0, 0, 0),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 36),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -68),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 26),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -52),
            }, 5};
            break;

        case MoveId::DashAttack:
            // Sliding running dropkick burst!
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -16, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -22),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 68),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -92),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, -34),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -56),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, -38),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 74),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 42),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 82),
            }, 10};
            c.keyframes[1] = AnimKeyframe{5, {
                bk(BoneId::Pelvis, 10, -26, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -14, 28),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 92),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -8),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, -24),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -82),
                bk(BoneId::ShoulderL, 0, 0, 0, -24, 0, -48),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 56),
                bk(BoneId::ShoulderR, 0, 0, 0, 24, 0, 46),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 64),
            }, 10};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 13;
            c.keyframes[3] = AnimKeyframe{27, {
                bk(BoneId::Pelvis, 0, -4, 0, 0, 0, 0),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -18),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -18),
            }, 3};
            break;

        case MoveId::ForwardSmash:
            // Deep coiled haymaker windup -> explosive full-body lunge cross -> follow-through
            c.keyframe_count = 5;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -10, -14, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 26, 12),
                bk(BoneId::Chest, 0, 0, 0, 0, 24, 0),
                bk(BoneId::Head, 0, 0, 0, 0, -28, -4),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, -56),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 108),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 64),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 68),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 40),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -52),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, -32),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -38),
            }, 12};
            c.keyframes[1] = AnimKeyframe{7, {
                bk(BoneId::Pelvis, -14, -18, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 32, 14),
                bk(BoneId::Chest, 0, 0, 0, 0, 30, 0),
                bk(BoneId::Head, 0, 0, 0, 0, -34, -4),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, -68),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 114),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 72),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 58),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 46),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -58),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, -38),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -44),
            }, 12};
            c.keyframes[2] = AnimKeyframe{11, {
                bk(BoneId::Pelvis, 18, -12, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -24, -24),
                bk(BoneId::Chest, 0, 0, 0, 0, -34, 0),
                bk(BoneId::Head, 0, 0, 0, 0, 28, 12),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 96),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 6),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, -58),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 96),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 48),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -56),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, -44),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -16),
            }, 12};
            c.keyframes[3] = c.keyframes[2];
            c.keyframes[3].frame = 17;
            c.keyframes[4] = AnimKeyframe{37, {
                bk(BoneId::Pelvis, 0, -2, 0, 0, 0, 0),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 16),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 28),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 16),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 28),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -14),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -12),
            }, 7};
            break;

        case MoveId::UpSmash:
            // Deep spring crouch -> soaring upward burst
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -28, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -26),
                bk(BoneId::Head, 0, 0, 0, 0, 0, -18),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 46),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -82),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 46),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -82),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, -42),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 82),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, -42),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 82),
            }, 11};
            c.keyframes[1] = AnimKeyframe{9, {
                bk(BoneId::Pelvis, 6, 12, 0, 0, 0, 0),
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
            }, 11};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 14;
            c.keyframes[3] = AnimKeyframe{37, {
                bk(BoneId::Pelvis, 0, -2, 0, 0, 0, 0),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -12),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -12),
            }, 3};
            break;

        case MoveId::DownSmash:
            // Coiled crouch -> explosive split sweep
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -36, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 24, -18),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 52),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -90),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 52),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -90),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 48),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 76),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, -36),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 76),
            }, 10};
            c.keyframes[1] = AnimKeyframe{8, {
                bk(BoneId::Pelvis, 0, -48, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -28, -14),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 92),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -6),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, -92),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -6),
                bk(BoneId::ShoulderL, 0, 0, 0, -48, 0, 56),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 42),
                bk(BoneId::ShoulderR, 0, 0, 0, 48, 0, -44),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 42),
            }, 10};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 14;
            c.keyframes[3] = AnimKeyframe{35, {
                bk(BoneId::Pelvis, 0, -6, 0, 0, 0, 0),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -18),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -18),
            }, 3};
            break;

        case MoveId::NeutralAir:
            // Classic Smash 64 sex-kick (tucked coil -> lingering flying kick!)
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
            // Hadouken / Fireball windup coil -> two-palm thrust!
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -6, -10, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 24, -10),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, -32),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 98),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, -38),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 102),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 32),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -44),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, -26),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -36),
            }, 10};
            c.keyframes[1] = AnimKeyframe{12, {
                bk(BoneId::Pelvis, 12, -10, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -22, -18),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 90),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 12),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 94),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 10),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 38),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -48),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, -34),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -20),
            }, 10};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 17;
            c.keyframes[3] = AnimKeyframe{31, {
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 18),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 32),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 18),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 32),
            }, 4};
            break;

        case MoveId::SideSpecial:
            // Explosive forward lunge strike (Cape Sweep / Raptor Boost / Phantasm / Hammer)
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
            // Classic Shoryuken / Super Jump Punch rising uppercut!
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
        case MoveId::Grab:
        case MoveId::ForwardThrow:
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, -4, -8, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 14, -8),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 26),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 74),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 26),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 74),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -26),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -26),
            }, 8};
            c.keyframes[1] = AnimKeyframe{7, {
                bk(BoneId::Pelvis, 10, -10, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -18, -18),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 94),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 16),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 84),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 22),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 32),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -38),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, -26),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -22),
            }, 10};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 11;
            c.keyframes[3] = AnimKeyframe{23, {
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 16),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 28),
            }, 2};
            break;

        case MoveId::BackThrow:
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -12, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -20, -14),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 82),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 42),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 82),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 42),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -36),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -36),
            }, 8};
            c.keyframes[1] = AnimKeyframe{9, {
                bk(BoneId::Pelvis, -10, -8, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 32, 24),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, -96),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 16),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, -78),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 24),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 36),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -44),
            }, 8};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 13;
            c.keyframes[3] = AnimKeyframe{21, {
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 10),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 10),
            }, 2};
            break;

        case MoveId::UpThrow:
            // Low grab squat -> explosive skyward heave!
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -24, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, -22),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 56),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 68),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 56),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 68),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 42),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -76),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 42),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -76),
            }, 10};
            c.keyframes[1] = AnimKeyframe{8, {
                bk(BoneId::Pelvis, 0, 10, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, 18),
                bk(BoneId::Head, 0, 0, 0, 0, 0, 20),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 168),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 14),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 168),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 14),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -10),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -10),
            }, 9};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 12;
            c.keyframes[3] = AnimKeyframe{21, {
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 18),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 18),
            }, 2};
            break;

        case MoveId::DownThrow:
            // Lift opponent overhead -> slam down into floor!
            c.keyframe_count = 4;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, 6, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, 0, 18),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 154),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 48),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 154),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 48),
            }, 6};
            c.keyframes[1] = AnimKeyframe{10, {
                bk(BoneId::Pelvis, 8, -36, 0, 0, 0, 0),
                bk(BoneId::Spine, 0, 0, 0, 0, -12, -38),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 42),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 26),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 42),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 26),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 56),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -96),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, 42),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -82),
            }, 10};
            c.keyframes[2] = c.keyframes[1];
            c.keyframes[2].frame = 14;
            c.keyframes[3] = AnimKeyframe{23, {
                bk(BoneId::Pelvis, 0, -4, 0, 0, 0, 0),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -16),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -16),
            }, 3};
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
        case ActionState::Hitstun:
        case ActionState::Grabbed:
            c.keyframe_count = 1;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Spine, 0, 0, 0, 0, 0, 28),
                bk(BoneId::Head, 0, 0, 0, 0, 0, 20),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 130),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 130),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -32),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -42),
            }, 6};
            break;

        case ActionState::LedgeHang:
            c.keyframe_count = 1;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -140, 0, 0, 0, 0),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 165),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 165),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -24),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -34),
            }, 5};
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
                bk(BoneId::Pelvis, 0, -6, 0, 0, 0, 0),
                bk(BoneId::ShoulderL, 0, 0, 0, 0, 0, 82),
                bk(BoneId::ElbowL, 0, 0, 0, 0, 0, 24),
                bk(BoneId::ShoulderR, 0, 0, 0, 0, 0, 82),
                bk(BoneId::ElbowR, 0, 0, 0, 0, 0, 24),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -22),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -22),
            }, 7};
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

        default:
            c.loop = 1;
            c.keyframe_count = 3;
            c.keyframes[0] = AnimKeyframe{0, {
                bk(BoneId::Pelvis, 0, -1, 0, 0, 0, 0),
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
                bk(BoneId::Pelvis, 0, -2, 0, 0, 0, 0),
                bk(BoneId::HipL, 0, 0, 0, 0, 0, 10),
                bk(BoneId::KneeL, 0, 0, 0, 0, 0, -15),
                bk(BoneId::HipR, 0, 0, 0, 0, 0, -6),
                bk(BoneId::KneeR, 0, 0, 0, 0, 0, -11),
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
    const SimRules& rules) noexcept {
    const CharacterDef& def = rules.character(fighter.character_id);
    const MoveId move = static_cast<MoveId>(fighter.active_move_id);
    const AnimClip clip = resolve_fighter_clip(fighter.character_id, fighter.action_state, move, rules);
    const SkeletonLocalPose local = detail::eval_clip(clip, fighter.state_frame);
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

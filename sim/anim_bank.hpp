#pragma once

#include "sim/character.hpp"
#include "sim/fixed.hpp"
#include "sim/moves.hpp"
#include "sim/skeleton.hpp"
#include "sim/state.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace edgecase::sim {

inline constexpr std::size_t kMaxKeysPerKeyframe = 19;
inline constexpr std::size_t kMaxKeyframesPerClip = 8;

// Deterministic Cubic Bezier easing curve from P0=(0,0) to P3=(1,1).
// Coordinates are stored in milli-units (1000 = 1.0):
//   p1x, p2x in [0..1000] (guarantees strictly monotonic B_x(u))
//   p1y, p2y in [-750..1750] (supports Anticipation dips and Overshoot snaps)
struct EaseCurve {
    int16_t p1x{333};
    int16_t p1y{333};
    int16_t p2x{667};
    int16_t p2y{667};

    [[nodiscard]] static constexpr EaseCurve linear() noexcept { return EaseCurve{333, 333, 667, 667}; }
    [[nodiscard]] static constexpr EaseCurve ease_out() noexcept { return EaseCurve{160, 1000, 300, 1000}; }
    [[nodiscard]] static constexpr EaseCurve ease_in() noexcept { return EaseCurve{700, 0, 840, 0}; }
    [[nodiscard]] static constexpr EaseCurve ease_in_out() noexcept { return EaseCurve{420, 0, 580, 1000}; }
    [[nodiscard]] static constexpr EaseCurve anticipate() noexcept { return EaseCurve{360, -550, 660, 0}; }
    [[nodiscard]] static constexpr EaseCurve overshoot() noexcept { return EaseCurve{220, 1000, 360, 1320}; }

    [[nodiscard]] constexpr bool operator==(const EaseCurve&) const noexcept = default;
};

namespace detail {

[[nodiscard]] constexpr int16_t clamp_i16(int16_t v, int16_t lo, int16_t hi) noexcept {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

[[nodiscard]] constexpr int64_t bezier_eval_axis_q16(int64_t u_q16, int64_t p1_q16, int64_t p2_q16) noexcept {
    constexpr int64_t kOne = static_cast<int64_t>(kOneRaw);
    const int64_t inv = kOne - u_q16;
    const int64_t u2 = (u_q16 * u_q16) >> kFracBits;
    const int64_t u3 = (u2 * u_q16) >> kFracBits;
    const int64_t inv2 = (inv * inv) >> kFracBits;
    const int64_t w1 = (3 * inv2 * u_q16) >> kFracBits;
    const int64_t w2 = (3 * inv * u2) >> kFracBits;
    return ((w1 * p1_q16) + (w2 * p2_q16)) / kOne + u3;
}

}  // namespace detail

// Pure integer Cubic Bezier evaluation via 12-iteration bisection on monotonic B_x(u).
[[nodiscard]] constexpr Fixed32 eval_ease_curve(Fixed32 t, EaseCurve c) noexcept {
    if (t.raw <= 0) {
        return Fixed32::zero();
    }
    if (t.raw >= kOneRaw) {
        return Fixed32::one();
    }
    const int16_t x1 = detail::clamp_i16(c.p1x, 0, 1000);
    const int16_t y1 = detail::clamp_i16(c.p1y, -750, 1750);
    const int16_t x2 = detail::clamp_i16(c.p2x, 0, 1000);
    const int16_t y2 = detail::clamp_i16(c.p2y, -750, 1750);
    if (x1 == y1 && x2 == y2) {
        return t;
    }

    constexpr int64_t kOne = static_cast<int64_t>(kOneRaw);
    const int64_t p1x_q16 = (static_cast<int64_t>(x1) * kOne) / 1000;
    const int64_t p2x_q16 = (static_cast<int64_t>(x2) * kOne) / 1000;
    const int64_t target_x = static_cast<int64_t>(t.raw);

    int64_t lo = 0;
    int64_t hi = kOne;
    for (int iter = 0; iter < 12; ++iter) {
        const int64_t mid = (lo + hi) >> 1;
        const int64_t bx = detail::bezier_eval_axis_q16(mid, p1x_q16, p2x_q16);
        if (bx < target_x) {
            lo = mid;
        } else {
            hi = mid;
        }
    }

    const int64_t u = (lo + hi) >> 1;
    const int64_t p1y_q16 = (static_cast<int64_t>(y1) * kOne) / 1000;
    const int64_t p2y_q16 = (static_cast<int64_t>(y2) * kOne) / 1000;
    int64_t by = detail::bezier_eval_axis_q16(u, p1y_q16, p2y_q16);
    if (by < -kOne) {
        by = -kOne;
    } else if (by > 2 * kOne) {
        by = 2 * kOne;
    }
    return Fixed32::from_raw(static_cast<int32_t>(by));
}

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
    EaseCurve ease_out{};
};

struct AnimClip {
    std::array<AnimKeyframe, kMaxKeyframesPerClip> keyframes{};
    uint8_t keyframe_count{0};
    uint8_t loop{0};
};

enum class EditableAnimState : uint8_t {
    Idle = 0,
    Walk = 1,
    Run = 2,
    Jumpsquat = 3,
    Jump = 4,
    Fall = 5,
    Landing = 6,
    Crouch = 7,
    Shield = 8,
    Roll = 9,
    SpotDodge = 10,
    AirDodge = 11,
    Hitstun = 12,
    LedgeHang = 13,
    Count = 14,
};

inline constexpr std::size_t kEditableAnimStateCount = static_cast<std::size_t>(EditableAnimState::Count);

[[nodiscard]] constexpr int action_state_to_editable(ActionState st) noexcept {
    switch (st) {
        case ActionState::Idle: return static_cast<int>(EditableAnimState::Idle);
        case ActionState::Walk: return static_cast<int>(EditableAnimState::Walk);
        case ActionState::Run: return static_cast<int>(EditableAnimState::Run);
        case ActionState::Jumpsquat: return static_cast<int>(EditableAnimState::Jumpsquat);
        case ActionState::Jump: return static_cast<int>(EditableAnimState::Jump);
        case ActionState::Fall: return static_cast<int>(EditableAnimState::Fall);
        case ActionState::Landing: return static_cast<int>(EditableAnimState::Landing);
        case ActionState::Crouch: return static_cast<int>(EditableAnimState::Crouch);
        case ActionState::Shield: return static_cast<int>(EditableAnimState::Shield);
        case ActionState::Roll: return static_cast<int>(EditableAnimState::Roll);
        case ActionState::SpotDodge: return static_cast<int>(EditableAnimState::SpotDodge);
        case ActionState::AirDodge: return static_cast<int>(EditableAnimState::AirDodge);
        case ActionState::Hitstun: return static_cast<int>(EditableAnimState::Hitstun);
        case ActionState::LedgeHang: return static_cast<int>(EditableAnimState::LedgeHang);
        default: return -1;
    }
}

[[nodiscard]] constexpr ActionState editable_to_action_state(EditableAnimState es) noexcept {
    switch (es) {
        case EditableAnimState::Idle: return ActionState::Idle;
        case EditableAnimState::Walk: return ActionState::Walk;
        case EditableAnimState::Run: return ActionState::Run;
        case EditableAnimState::Jumpsquat: return ActionState::Jumpsquat;
        case EditableAnimState::Jump: return ActionState::Jump;
        case EditableAnimState::Fall: return ActionState::Fall;
        case EditableAnimState::Landing: return ActionState::Landing;
        case EditableAnimState::Crouch: return ActionState::Crouch;
        case EditableAnimState::Shield: return ActionState::Shield;
        case EditableAnimState::Roll: return ActionState::Roll;
        case EditableAnimState::SpotDodge: return ActionState::SpotDodge;
        case EditableAnimState::AirDodge: return ActionState::AirDodge;
        case EditableAnimState::Hitstun: return ActionState::Hitstun;
        case EditableAnimState::LedgeHang: return ActionState::LedgeHang;
        case EditableAnimState::Count: break;
    }
    return ActionState::Idle;
}

struct AnimClipSlot {
    uint8_t has_override{0};
    AnimClip clip{};
};

struct CharacterAnimOverrides {
    std::array<AnimClipSlot, kMoveCount> moves{};
    std::array<AnimClipSlot, kEditableAnimStateCount> states{};
};

// Fixed-size POD animation override bank (zero heap allocation inside sim/; allocate via unique_ptr in app/).
struct AnimBank {
    std::array<CharacterAnimOverrides, kCharacterCount> characters{};
};

constexpr void sanitize_anim_clip(AnimClip& clip) noexcept {
    clip.loop = (clip.loop != 0u) ? 1u : 0u;
    if (clip.keyframe_count == 0u) {
        clip.keyframe_count = 1u;
        clip.keyframes[0] = AnimKeyframe{};
    } else if (clip.keyframe_count > static_cast<uint8_t>(kMaxKeyframesPerClip)) {
        clip.keyframe_count = static_cast<uint8_t>(kMaxKeyframesPerClip);
    }

    const Fixed32 min_off = Fixed32::from_int(-2);
    const Fixed32 max_off = Fixed32::from_int(2);

    for (std::size_t i = 0; i < static_cast<std::size_t>(clip.keyframe_count); ++i) {
        AnimKeyframe& kf = clip.keyframes[i];
        if (kf.frame > 240u) {
            kf.frame = 240u;
        }
        kf.ease_out.p1x = detail::clamp_i16(kf.ease_out.p1x, 0, 1000);
        kf.ease_out.p1y = detail::clamp_i16(kf.ease_out.p1y, -750, 1750);
        kf.ease_out.p2x = detail::clamp_i16(kf.ease_out.p2x, 0, 1000);
        kf.ease_out.p2y = detail::clamp_i16(kf.ease_out.p2y, -750, 1750);

        const std::size_t raw_cnt =
            (kf.key_count > static_cast<uint8_t>(kMaxKeysPerKeyframe))
                ? kMaxKeysPerKeyframe
                : static_cast<std::size_t>(kf.key_count);

        // Deduplicate by BoneId (keeping last entry) and sort canonically by BoneId.
        std::array<uint8_t, kBoneCount> present{};
        std::array<BoneKey, kBoneCount> by_bone{};
        for (std::size_t k = 0; k < raw_cnt; ++k) {
            BoneKey bk = kf.keys[k];
            const std::size_t b = static_cast<std::size_t>(bk.bone);
            if (b >= kBoneCount) {
                continue;
            }
            bk.offset.x = clamp(bk.offset.x, min_off, max_off);
            bk.offset.y = clamp(bk.offset.y, min_off, max_off);
            bk.offset.z = clamp(bk.offset.z, min_off, max_off);
            by_bone[b] = bk;
            present[b] = 1u;
        }

        uint8_t out_cnt = 0u;
        for (std::size_t b = 0; b < kBoneCount; ++b) {
            if (present[b] != 0u) {
                kf.keys[out_cnt++] = by_bone[b];
            }
        }
        kf.key_count = out_cnt;
        for (std::size_t k = static_cast<std::size_t>(out_cnt); k < kMaxKeysPerKeyframe; ++k) {
            kf.keys[k] = BoneKey{};
        }
    }

    // Insertion-sort keyframes by ascending frame.
    for (std::size_t i = 1; i < static_cast<std::size_t>(clip.keyframe_count); ++i) {
        const AnimKeyframe cur = clip.keyframes[i];
        std::size_t j = i;
        while (j > 0u && clip.keyframes[j - 1u].frame > cur.frame) {
            clip.keyframes[j] = clip.keyframes[j - 1u];
            --j;
        }
        clip.keyframes[j] = cur;
    }

    for (std::size_t i = static_cast<std::size_t>(clip.keyframe_count); i < kMaxKeyframesPerClip; ++i) {
        clip.keyframes[i] = AnimKeyframe{};
    }
}

}  // namespace edgecase::sim

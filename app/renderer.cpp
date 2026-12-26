#include "app/renderer.hpp"

#include "app/anim_gizmo.hpp"
#include "app/fighter_meshes.hpp"
#include "app/game_ui_state.hpp"
#include "app/gl_loader.hpp"
#include "app/item_meshes.hpp"
#include "app/stage_meshes.hpp"
#include "app/vfx.hpp"
#include "sim/anim.hpp"
#include "sim/character.hpp"
#include "sim/items.hpp"
#include "sim/moves.hpp"
#include "sim/skeleton.hpp"
#include "sim/stage.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace edgecase::app {

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;

[[nodiscard]] float to_f(sim::Fixed32 f) noexcept {
    return static_cast<float>(f.raw) / 65536.0f;
}

[[nodiscard]] Vec3f to_v3(sim::Vec3 v) noexcept {
    return Vec3f{to_f(v.x), to_f(v.y), to_f(v.z)};
}

[[nodiscard]] Vec3f add(Vec3f a, Vec3f b) noexcept {
    return Vec3f{a.x + b.x, a.y + b.y, a.z + b.z};
}

[[nodiscard]] Vec3f sub(Vec3f a, Vec3f b) noexcept {
    return Vec3f{a.x - b.x, a.y - b.y, a.z - b.z};
}

[[nodiscard]] Vec3f scale_v(Vec3f v, float s) noexcept {
    return Vec3f{v.x * s, v.y * s, v.z * s};
}

[[nodiscard]] Vec3f cross_v(Vec3f a, Vec3f b) noexcept {
    return Vec3f{
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x,
    };
}

[[nodiscard]] float dot_v(Vec3f a, Vec3f b) noexcept {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

[[nodiscard]] Vec3f lerp_v(Vec3f a, Vec3f b, float t) noexcept {
    return Vec3f{
        a.x + (b.x - a.x) * t,
        a.y + (b.y - a.y) * t,
        a.z + (b.z - a.z) * t,
    };
}

[[nodiscard]] float len_v(Vec3f v) noexcept {
    return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
}

[[nodiscard]] Vec3f norm_v(Vec3f v) noexcept {
    const float l = len_v(v);
    if (l < 1e-6f) {
        return Vec3f{0.0f, 1.0f, 0.0f};
    }
    return Vec3f{v.x / l, v.y / l, v.z / l};
}

[[nodiscard]] Mat4 make_trs(Vec3f pos, Vec3f scale) noexcept {
    Mat4 out = Mat4::identity();
    out.m[0] = scale.x;
    out.m[5] = scale.y;
    out.m[10] = scale.z;
    out.m[12] = pos.x;
    out.m[13] = pos.y;
    out.m[14] = pos.z;
    return out;
}

[[nodiscard]] Mat4 make_euler_trs(Vec3f pos, Vec3f rot_rad, Vec3f scale) noexcept {
    const float cx = std::cos(rot_rad.x), sx = std::sin(rot_rad.x);
    const float cy = std::cos(rot_rad.y), sy = std::sin(rot_rad.y);
    const float cz = std::cos(rot_rad.z), sz = std::sin(rot_rad.z);

    // R = Rz * Ry * Rx (column vectors in column-major Mat4)
    const float r00 = cy * cz;
    const float r10 = cy * sz;
    const float r20 = -sy;

    const float r01 = sx * sy * cz - cx * sz;
    const float r11 = sx * sy * sz + cx * cz;
    const float r21 = sx * cy;

    const float r02 = cx * sy * cz + sx * sz;
    const float r12 = cx * sy * sz - sx * cz;
    const float r22 = cx * cy;

    Mat4 out = Mat4::identity();
    out.m[0] = r00 * scale.x;
    out.m[1] = r10 * scale.x;
    out.m[2] = r20 * scale.x;

    out.m[4] = r01 * scale.y;
    out.m[5] = r11 * scale.y;
    out.m[6] = r21 * scale.y;

    out.m[8] = r02 * scale.z;
    out.m[9] = r12 * scale.z;
    out.m[10] = r22 * scale.z;

    out.m[12] = pos.x;
    out.m[13] = pos.y;
    out.m[14] = pos.z;
    return out;
}

void build_orthonormal_basis(Vec3f normal, Vec3f& out_u, Vec3f& out_v) noexcept {
    const Vec3f n = norm_v(normal);
    const Vec3f ref = (std::fabs(n.y) < 0.9f) ? Vec3f{0.0f, 1.0f, 0.0f} : Vec3f{1.0f, 0.0f, 0.0f};
    out_u = norm_v(cross_v(ref, n));
    out_v = cross_v(n, out_u);
}

// Oriented transform aligning local +Y with segment (a -> b) and scaling X/Z by (rx, rz).
[[nodiscard]] Mat4 make_segment_mat(Vec3f a, Vec3f b, float rx, float rz) noexcept {
    const Vec3f d = sub(b, a);
    const float length = len_v(d);
    const Vec3f mid = scale_v(add(a, b), 0.5f);
    if (length < 1e-4f) {
        return make_trs(mid, Vec3f{rx, 0.05f, rz});
    }
    const Vec3f up = scale_v(d, 1.0f / length);
    const Vec3f ref = (std::fabs(up.z) < 0.9f) ? Vec3f{0.0f, 0.0f, 1.0f} : Vec3f{1.0f, 0.0f, 0.0f};
    const Vec3f right = norm_v(cross_v(up, ref));
    const Vec3f fwd = cross_v(right, up);

    Mat4 out = Mat4::identity();
    out.m[0] = right.x * rx;
    out.m[1] = right.y * rx;
    out.m[2] = right.z * rx;

    out.m[4] = up.x * length;
    out.m[5] = up.y * length;
    out.m[6] = up.z * length;

    out.m[8] = fwd.x * rz;
    out.m[9] = fwd.y * rz;
    out.m[10] = fwd.z * rz;

    out.m[12] = mid.x;
    out.m[13] = mid.y;
    out.m[14] = mid.z;
    return out;
}

// Right-handed segment transform aligning local +Y along (a -> b) and locking local +X to forward_hint.
// Preserves outward CCW winding (det > 0) for both facing == +1 and facing == -1.
[[nodiscard]] Mat4 make_oriented_segment_mat(
    Vec3f a,
    Vec3f b,
    Vec3f forward_hint,
    float sx,
    float sz) noexcept {
    const Vec3f d = sub(b, a);
    const float length = len_v(d);
    const Vec3f mid = scale_v(add(a, b), 0.5f);
    if (length < 1e-4f) {
        return make_trs(mid, Vec3f{sx, 0.05f, sz});
    }
    const Vec3f y_ax = scale_v(d, 1.0f / length);
    Vec3f x_ax = sub(forward_hint, scale_v(y_ax, dot_v(forward_hint, y_ax)));
    if (len_v(x_ax) < 1e-4f) {
        const Vec3f fb = (std::fabs(y_ax.x) < 0.9f) ? Vec3f{1.0f, 0.0f, 0.0f} : Vec3f{0.0f, 0.0f, 1.0f};
        x_ax = sub(fb, scale_v(y_ax, dot_v(fb, y_ax)));
    }
    x_ax = norm_v(x_ax);
    const Vec3f z_ax = cross_v(x_ax, y_ax);

    Mat4 out = Mat4::identity();
    out.m[0] = x_ax.x * sx;
    out.m[1] = x_ax.y * sx;
    out.m[2] = x_ax.z * sx;

    out.m[4] = y_ax.x * length;
    out.m[5] = y_ax.y * length;
    out.m[6] = y_ax.z * length;

    out.m[8] = z_ax.x * sz;
    out.m[9] = z_ax.y * sz;
    out.m[10] = z_ax.z * sz;

    out.m[12] = mid.x;
    out.m[13] = mid.y;
    out.m[14] = mid.z;
    return out;
}

[[nodiscard]] std::array<float, 3> norm_arr3(float x, float y, float z) noexcept {
    const float l = std::sqrt(x * x + y * y + z * z);
    if (l < 1e-6f) {
        return {0.0f, 1.0f, 0.0f};
    }
    return {x / l, y / l, z / l};
}

[[nodiscard]] std::array<float, 9> mat3_to_float(const sim::Mat3x3& m) noexcept {
    return {
        to_f(m.m[0]), to_f(m.m[1]), to_f(m.m[2]),
        to_f(m.m[3]), to_f(m.m[4]), to_f(m.m[5]),
        to_f(m.m[6]), to_f(m.m[7]), to_f(m.m[8]),
    };
}

[[nodiscard]] std::array<float, 9> make_orthonormal_rot(Vec3f x_hint, Vec3f y_axis) noexcept {
    const Vec3f y = norm_v(y_axis);
    Vec3f x = sub(x_hint, scale_v(y, dot_v(x_hint, y)));
    if (len_v(x) < 1e-4f) {
        const Vec3f fb = (std::fabs(y.x) < 0.9f) ? Vec3f{1.0f, 0.0f, 0.0f} : Vec3f{0.0f, 0.0f, 1.0f};
        x = sub(fb, scale_v(y, dot_v(fb, y)));
    }
    x = norm_v(x);
    const Vec3f z = cross_v(x, y);
    return {
        x.x, y.x, z.x,
        x.y, y.y, z.y,
        x.z, y.z, z.z,
    };
}

[[nodiscard]] Vec3f rotate_z_around(Vec3f p, Vec3f pivot, float c, float s) noexcept {
    const float dx = p.x - pivot.x;
    const float dy = p.y - pivot.y;
    return Vec3f{
        pivot.x + dx * c - dy * s,
        pivot.y + dx * s + dy * c,
        p.z,
    };
}

[[nodiscard]] std::array<float, 9> mul_rot_z_left(const std::array<float, 9>& r, float c, float s) noexcept {
    return {
        c * r[0] - s * r[3], c * r[1] - s * r[4], c * r[2] - s * r[5],
        s * r[0] + c * r[3], s * r[1] + c * r[4], s * r[2] + c * r[5],
        r[6],                r[7],                r[8],
    };
}

void sample_grounded_surface_at(
    const sim::StageDef& stage,
    float root_x,
    float query_x,
    float ref_y,
    float& out_y,
    float& out_slope) noexcept {
    out_y = ref_y;
    out_slope = 0.0f;

    // Standing on a flat pass-through platform -> flat level surface (0 slope).
    for (uint8_t p = 0u; p < stage.platform_count && p < sim::kMaxPlatforms; ++p) {
        const sim::PlatformDef& pl = stage.platforms[p];
        const float px0 = to_f(pl.x_min);
        const float px1 = to_f(pl.x_max);
        const float py = to_f(pl.y);
        if (root_x >= px0 - 0.15f && root_x <= px1 + 0.15f && std::fabs(ref_y - py) <= 0.14f) {
            out_y = ref_y;
            out_slope = 0.0f;
            return;
        }
    }

    const uint8_t sc = sim::effective_solid_count(stage);
    auto sample_blk_f = [](const sim::SolidBlockDef& blk, float x, float& sy, float& sl) noexcept {
        const float x0 = to_f(blk.x_min);
        const float x1 = to_f(blk.x_max);
        const float tl = to_f(blk.top_y_left);
        const float tr = to_f(blk.top_y_right);
        const float span = x1 - x0;
        if (span <= 1e-4f) {
            sy = tl;
            sl = 0.0f;
            return;
        }
        const float cx = std::clamp(x, x0, x1);
        const float t = (cx - x0) / span;
        sy = tl + (tr - tl) * t;
        sl = (tr - tl) / span;
    };

    // 1. Identify the solid block supporting the fighter's root.
    int root_blk = -1;
    float best_root_diff = 0.60f;
    for (uint8_t s = 0u; s < sc; ++s) {
        const sim::SolidBlockDef blk = sim::effective_solid(stage, s);
        const float x0 = to_f(blk.x_min);
        const float x1 = to_f(blk.x_max);
        if (root_x < x0 - 0.25f || root_x > x1 + 0.25f) {
            continue;
        }
        float sy = 0.0f;
        float sl = 0.0f;
        sample_blk_f(blk, root_x, sy, sl);
        const float diff = std::fabs(sy - ref_y);
        if (diff <= best_root_diff) {
            best_root_diff = diff;
            root_blk = static_cast<int>(s);
        }
    }
    if (root_blk < 0) {
        return;
    }

    // 2. Sample query_x on the continuous solid block containing query_x (or clamp to root_blk at cliff edges).
    int best_q_blk = -1;
    float best_q_diff = 1.25f;
    float best_q_y = ref_y;
    float best_q_sl = 0.0f;
    for (uint8_t s = 0u; s < sc; ++s) {
        const sim::SolidBlockDef blk = sim::effective_solid(stage, s);
        const float x0 = to_f(blk.x_min);
        const float x1 = to_f(blk.x_max);
        if (query_x < x0 || query_x > x1) {
            continue;
        }
        float sy = 0.0f;
        float sl = 0.0f;
        sample_blk_f(blk, query_x, sy, sl);
        const float diff = std::fabs(sy - ref_y);
        if (diff < best_q_diff) {
            best_q_diff = diff;
            best_q_blk = static_cast<int>(s);
            best_q_y = sy;
            best_q_sl = sl;
        }
    }
    if (best_q_blk >= 0) {
        out_y = best_q_y;
        out_slope = best_q_sl;
    } else {
        const sim::SolidBlockDef blk = sim::effective_solid(stage, static_cast<uint8_t>(root_blk));
        sample_blk_f(blk, query_x, out_y, out_slope);
    }
}

void apply_grounded_foot_ik(
    RenderSkeletonPose& pose,
    const sim::FighterState& curr,
    const sim::SimRules& rules,
    const sim::StageDef& stage) noexcept {
    if (curr.active == 0u || curr.grounded == 0u ||
        curr.action_state == sim::ActionState::Inactive ||
        curr.action_state == sim::ActionState::LedgeHang ||
        curr.action_state == sim::ActionState::LedgeDrop ||
        curr.action_state == sim::ActionState::Respawn) {
        return;
    }

    const sim::CharacterDef& def = sim::effective_character_def(curr, rules);
    const float floor_y = pose.root_pos.y;

    constexpr std::size_t kPelvis = static_cast<std::size_t>(sim::BoneId::Pelvis);
    constexpr std::size_t kSpine = static_cast<std::size_t>(sim::BoneId::Spine);
    constexpr std::size_t kChest = static_cast<std::size_t>(sim::BoneId::Chest);
    constexpr std::size_t kHandR = static_cast<std::size_t>(sim::BoneId::HandR);
    constexpr std::size_t kHipL = static_cast<std::size_t>(sim::BoneId::HipL);
    constexpr std::size_t kKneeL = static_cast<std::size_t>(sim::BoneId::KneeL);
    constexpr std::size_t kFootL = static_cast<std::size_t>(sim::BoneId::FootL);
    constexpr std::size_t kHipR = static_cast<std::size_t>(sim::BoneId::HipR);
    constexpr std::size_t kKneeR = static_cast<std::size_t>(sim::BoneId::KneeR);
    constexpr std::size_t kFootR = static_cast<std::size_t>(sim::BoneId::FootR);

    const float l1_l = len_v(to_v3(def.rest_offsets[kKneeL]));
    const float l2_l = len_v(to_v3(def.rest_offsets[kFootL]));
    const float l1_r = len_v(to_v3(def.rest_offsets[kKneeR]));
    const float l2_r = len_v(to_v3(def.rest_offsets[kFootR]));
    if (l1_l < 0.05f || l2_l < 0.05f || l1_r < 0.05f || l2_r < 0.05f) {
        return;
    }
    const float max_leg = std::min(l1_l + l2_l, l1_r + l2_r);
    const float max_foot_delta = 0.32f * max_leg;

    const float face_x = (curr.facing < 0) ? -1.0f : 1.0f;
    const auto& pelv_rot = pose.bones[kPelvis].rot;
    Vec3f pole_fwd{pelv_rot[0], 0.0f, pelv_rot[6]};
    if (len_v(pole_fwd) < 1e-4f || pole_fwd.x * face_x < 0.25f) {
        pole_fwd = Vec3f{face_x, 0.0f, 0.0f};
    } else {
        pole_fwd = norm_v(pole_fwd);
    }

    const bool is_idle = (curr.action_state == sim::ActionState::Idle);
    const bool two_foot = is_two_foot_planted_state(curr.action_state);

    Vec3f target_l{pose.bones[kFootL].pos.x, floor_y, pose.bones[kFootL].pos.z};
    Vec3f target_r{pose.bones[kFootR].pos.x, floor_y, pose.bones[kFootR].pos.z};
    float upper_y_drop = 0.0f;

    if (is_idle) {
        // Pivot Idle breathing from fixed frame-0 planted foot anchors on the ground (zero foot slide/lift/sink)
        sim::FighterState anchor_f = curr;
        anchor_f.state_frame = 0u;
        const sim::SkeletonWorldPose anchor_pose = sim::sample_fighter_pose(anchor_f, rules, 0u);
        const float anchor_rx = to_f(anchor_f.pos.x);
        const float anchor_ry = to_f(anchor_f.pos.y);

        const float dx_l = to_f(anchor_pose.bones[kFootL].pos.x) - anchor_rx;
        const float dz_l = to_f(anchor_pose.bones[kFootL].pos.z);
        const float dx_r = to_f(anchor_pose.bones[kFootR].pos.x) - anchor_rx;
        const float dz_r = to_f(anchor_pose.bones[kFootR].pos.z);

        target_l = Vec3f{pose.root_pos.x + dx_l, floor_y, dz_l};
        target_r = Vec3f{pose.root_pos.x + dx_r, floor_y, dz_r};

        // Ensure peak breathing frame stays within straight-leg reach while preserving full vertical bounce
        const sim::AnimClip clip = sim::resolve_fighter_clip(
            curr.character_id, sim::ActionState::Idle, sim::MoveId::None, rules);
        const std::size_t kf_count = std::min<std::size_t>(clip.keyframe_count, sim::kMaxKeyframesPerClip);
        const float reach_l = (l1_l + l2_l) * 0.985f;
        const float reach_r = (l1_r + l2_r) * 0.985f;
        for (std::size_t k = 0; k < kf_count; ++k) {
            anchor_f.state_frame = clip.keyframes[k].frame;
            const sim::SkeletonWorldPose kp = sim::sample_fighter_pose(anchor_f, rules, 0u);

            const float hly = to_f(kp.bones[kHipL].pos.y) - anchor_ry;
            const float hlx = to_f(kp.bones[kHipL].pos.x) - anchor_rx;
            const float hlz = to_f(kp.bones[kHipL].pos.z);
            const float horiz_l_sq = (dx_l - hlx) * (dx_l - hlx) + (dz_l - hlz) * (dz_l - hlz);
            const float max_hly = std::sqrt(std::max(0.01f, reach_l * reach_l - horiz_l_sq));
            if (hly > max_hly) {
                upper_y_drop = std::max(upper_y_drop, hly - max_hly);
            }

            const float hry = to_f(kp.bones[kHipR].pos.y) - anchor_ry;
            const float hrx = to_f(kp.bones[kHipR].pos.x) - anchor_rx;
            const float hrz = to_f(kp.bones[kHipR].pos.z);
            const float horiz_r_sq = (dx_r - hrx) * (dx_r - hrx) + (dz_r - hrz) * (dz_r - hrz);
            const float max_hry = std::sqrt(std::max(0.01f, reach_r * reach_r - horiz_r_sq));
            if (hry > max_hry) {
                upper_y_drop = std::max(upper_y_drop, hry - max_hry);
            }
        }
    }

    // Sample terrain height & slope independently under each foot
    float foot_y_l = floor_y;
    float slope_l = 0.0f;
    float foot_y_r = floor_y;
    float slope_r = 0.0f;
    sample_grounded_surface_at(stage, pose.root_pos.x, target_l.x, floor_y, foot_y_l, slope_l);
    sample_grounded_surface_at(stage, pose.root_pos.x, target_r.x, floor_y, foot_y_r, slope_r);

    // For two-foot planted stances on steep slopes, narrow stance slightly if needed so neither foot
    // exceeds max_foot_delta while still resting cleanly on the actual sloped surface.
    if (two_foot) {
        if (std::fabs(foot_y_l - floor_y) > max_foot_delta && std::fabs(target_l.x - pose.root_pos.x) > 1e-4f) {
            const float sc = max_foot_delta / std::fabs(foot_y_l - floor_y);
            target_l.x = pose.root_pos.x + (target_l.x - pose.root_pos.x) * sc;
            sample_grounded_surface_at(stage, pose.root_pos.x, target_l.x, floor_y, foot_y_l, slope_l);
        }
        if (std::fabs(foot_y_r - floor_y) > max_foot_delta && std::fabs(target_r.x - pose.root_pos.x) > 1e-4f) {
            const float sc = max_foot_delta / std::fabs(foot_y_r - floor_y);
            target_r.x = pose.root_pos.x + (target_r.x - pose.root_pos.x) * sc;
            sample_grounded_surface_at(stage, pose.root_pos.x, target_r.x, floor_y, foot_y_r, slope_r);
        }
    }
    target_l.y = foot_y_l;
    target_r.y = foot_y_r;

    const float avg_slope = 0.5f * (slope_l + slope_r);
    if (std::fabs(avg_slope) > 1e-4f) {
        // Pivoted Pelvis/Hip roll matching terrain slope, with slight upper-body counter-tilt toward gravity.
        const float tilt_rad = std::clamp(std::atan(avg_slope) * 0.38f, -0.24f, 0.24f);
        const float ct = std::cos(tilt_rad);
        const float st = std::sin(tilt_rad);
        const Vec3f pelv_pivot = pose.bones[kPelvis].pos;
        pose.bones[kPelvis].rot = mul_rot_z_left(pose.bones[kPelvis].rot, ct, st);
        for (std::size_t b = kPelvis + 1u; b < sim::kBoneCount; ++b) {
            pose.bones[b].pos = rotate_z_around(pose.bones[b].pos, pelv_pivot, ct, st);
            pose.bones[b].rot = mul_rot_z_left(pose.bones[b].rot, ct, st);
        }

        const float counter_rad = -0.25f * tilt_rad;
        const float cc = std::cos(counter_rad);
        const float sc_r = std::sin(counter_rad);
        const Vec3f spine_pivot = pose.bones[kSpine].pos;
        pose.bones[kSpine].rot = mul_rot_z_left(pose.bones[kSpine].rot, cc, sc_r);
        for (std::size_t b = kChest; b <= kHandR; ++b) {
            pose.bones[b].pos = rotate_z_around(pose.bones[b].pos, spine_pivot, cc, sc_r);
            pose.bones[b].rot = mul_rot_z_left(pose.bones[b].rot, cc, sc_r);
        }

        if (!two_foot) {
            // Re-sample slopes under post-tilt foot X for non-planted strides
            target_l = Vec3f{pose.bones[kFootL].pos.x, floor_y, pose.bones[kFootL].pos.z};
            target_r = Vec3f{pose.bones[kFootR].pos.x, floor_y, pose.bones[kFootR].pos.z};
            sample_grounded_surface_at(stage, pose.root_pos.x, target_l.x, floor_y, foot_y_l, slope_l);
            sample_grounded_surface_at(stage, pose.root_pos.x, target_r.x, floor_y, foot_y_r, slope_r);
            target_l.y = foot_y_l;
            target_r.y = foot_y_r;
        }
    }

    if (two_foot) {
        const float reach_l = (l1_l + l2_l) * 0.985f;
        const float reach_r = (l1_r + l2_r) * 0.985f;
        const float hdx_l = target_l.x - pose.bones[kHipL].pos.x;
        const float hdz_l = target_l.z - pose.bones[kHipL].pos.z;
        const float max_hly = std::sqrt(std::max(0.01f, reach_l * reach_l - (hdx_l * hdx_l + hdz_l * hdz_l)));
        const float hly = pose.bones[kHipL].pos.y - target_l.y;
        if (hly > max_hly) {
            upper_y_drop = std::max(upper_y_drop, hly - max_hly);
        }
        const float hdx_r = target_r.x - pose.bones[kHipR].pos.x;
        const float hdz_r = target_r.z - pose.bones[kHipR].pos.z;
        const float max_hry = std::sqrt(std::max(0.01f, reach_r * reach_r - (hdx_r * hdx_r + hdz_r * hdz_r)));
        const float hry = pose.bones[kHipR].pos.y - target_r.y;
        if (hry > max_hry) {
            upper_y_drop = std::max(upper_y_drop, hry - max_hry);
        }

        // Guard short-legged fighters (e.g. Zephyr): never sink hips below uphill foot + safe margin
        const float highest_foot = std::max(target_l.y, target_r.y);
        const float lowest_hip = std::min(pose.bones[kHipL].pos.y, pose.bones[kHipR].pos.y);
        const float max_safe_drop = std::max(0.0f, lowest_hip - (highest_foot + 0.16f * max_leg));
        upper_y_drop = std::min(upper_y_drop, max_safe_drop);
    }

    if (upper_y_drop > 0.0f) {
        for (std::size_t b = 1; b < sim::kBoneCount; ++b) {
            pose.bones[b].pos.y -= upper_y_drop;
        }
    } else if (!two_foot) {
        // Uphill stride protection: lift hips gently if uphill terrain rises close to either hip
        const float need_l = (pose.bones[kFootL].pos.y < foot_y_l) ? (foot_y_l + 0.16f * max_leg - pose.bones[kHipL].pos.y) : 0.0f;
        const float need_r = (pose.bones[kFootR].pos.y < foot_y_r) ? (foot_y_r + 0.16f * max_leg - pose.bones[kHipR].pos.y) : 0.0f;
        const float lift = std::max(0.0f, std::max(need_l, need_r));
        if (lift > 0.0f) {
            for (std::size_t b = 1; b < sim::kBoneCount; ++b) {
                pose.bones[b].pos.y += lift;
            }
        }
    }

    const Vec3f normal_l = norm_v(Vec3f{-slope_l, 1.0f, 0.0f});
    const Vec3f normal_r = norm_v(Vec3f{-slope_r, 1.0f, 0.0f});

    auto solve_leg = [&](std::size_t hip_i, std::size_t knee_i, std::size_t foot_i,
                         float l1, float l2, Vec3f target, Vec3f surf_normal) {
        const Vec3f hip_p = pose.bones[hip_i].pos;
        Vec3f diff = sub(target, hip_p);
        const float max_reach = (l1 + l2) * 0.996f;
        const float min_reach = std::fabs(l1 - l2) + 0.02f;

        float d = len_v(diff);
        if (d > max_reach && std::fabs(diff.y) < max_reach) {
            const float max_horiz = std::sqrt(std::max(0.0f, max_reach * max_reach - diff.y * diff.y));
            const float cur_horiz = std::hypot(diff.x, diff.z);
            if (cur_horiz > 1e-4f) {
                const float sc = max_horiz / cur_horiz;
                diff.x *= sc;
                diff.z *= sc;
                d = len_v(diff);
            }
        }
        if (d < 1e-4f) {
            return;
        }
        const float d_c = std::clamp(d, min_reach, max_reach);
        const Vec3f dir = scale_v(diff, 1.0f / d);

        Vec3f bend = sub(pole_fwd, scale_v(dir, dot_v(pole_fwd, dir)));
        if (len_v(bend) < 1e-4f) {
            const Vec3f fb{face_x, 0.0f, 0.0f};
            bend = sub(fb, scale_v(dir, dot_v(fb, dir)));
            if (len_v(bend) < 1e-4f) {
                bend = Vec3f{0.0f, 0.0f, 1.0f};
            }
        }
        bend = norm_v(bend);

        const float cos_a = std::clamp(
            (l1 * l1 + d_c * d_c - l2 * l2) / (2.0f * l1 * d_c), -1.0f, 1.0f);
        const float sin_a = std::sqrt(std::max(0.0f, 1.0f - cos_a * cos_a));

        const Vec3f new_knee = add(add(hip_p, scale_v(dir, l1 * cos_a)), scale_v(bend, l1 * sin_a));
        const Vec3f new_foot = add(hip_p, scale_v(dir, d_c));

        pose.bones[knee_i].pos = new_knee;
        pose.bones[foot_i].pos = new_foot;

        const Vec3f shin_up = norm_v(sub(new_knee, new_foot));
        pose.bones[knee_i].rot = make_orthonormal_rot(bend, shin_up);
        pose.bones[foot_i].rot = make_orthonormal_rot(pole_fwd, surf_normal);
    };

    if (two_foot) {
        solve_leg(kHipL, kKneeL, kFootL, l1_l, l2_l, target_l, normal_l);
        solve_leg(kHipR, kKneeR, kFootR, l1_r, l2_r, target_r, normal_r);
    } else {
        // Non-planted grounded actions (Walk, Run, Attacks): test each foot against its own sloped surface
        // and align resting soles to the local surface normal without touching raised kicking/striding feet.
        if (pose.bones[kFootL].pos.y < foot_y_l) {
            solve_leg(kHipL, kKneeL, kFootL, l1_l, l2_l, target_l, normal_l);
        } else if (pose.bones[kFootL].pos.y <= foot_y_l + 0.025f) {
            pose.bones[kFootL].rot = make_orthonormal_rot(pole_fwd, normal_l);
        }
        if (pose.bones[kFootR].pos.y < foot_y_r) {
            solve_leg(kHipR, kKneeR, kFootR, l1_r, l2_r, target_r, normal_r);
        } else if (pose.bones[kFootR].pos.y <= foot_y_r + 0.025f) {
            pose.bones[kFootR].rot = make_orthonormal_rot(pole_fwd, normal_r);
        }
    }
}

[[nodiscard]] std::array<float, 9> interpolate_rot3(
    const sim::Mat3x3& a,
    const sim::Mat3x3& b,
    float t) noexcept {
    const std::array<float, 9> ma = mat3_to_float(a);
    const std::array<float, 9> mb = mat3_to_float(b);
    // Columns of row-major 3x3 are local X, Y, Z axes in world space.
    const Vec3f ax{ma[0], ma[3], ma[6]};
    const Vec3f ay{ma[1], ma[4], ma[7]};
    const Vec3f bx{mb[0], mb[3], mb[6]};
    const Vec3f by{mb[1], mb[4], mb[7]};

    Vec3f x = lerp_v(ax, bx, t);
    const float lx = len_v(x);
    if (lx < 1e-4f) {
        return mb;
    }
    x = scale_v(x, 1.0f / lx);

    Vec3f y = lerp_v(ay, by, t);
    y = sub(y, scale_v(x, dot_v(x, y)));
    const float ly = len_v(y);
    if (ly < 1e-4f) {
        return mb;
    }
    y = scale_v(y, 1.0f / ly);

    const Vec3f z = cross_v(x, y);
    return {
        x.x, y.x, z.x,
        x.y, y.y, z.y,
        x.z, y.z, z.z,
    };
}

[[nodiscard]] RenderSkeletonPose to_render_pose(
    const sim::SkeletonWorldPose& sp,
    Vec3f root_pos,
    bool snapped) noexcept {
    RenderSkeletonPose out{};
    out.root_pos = root_pos;
    out.snapped = snapped;
    for (std::size_t b = 0; b < sim::kBoneCount; ++b) {
        out.bones[b].pos = to_v3(sp.bones[b].pos);
        out.bones[b].rot = mat3_to_float(sp.bones[b].rot);
    }
    return out;
}

[[nodiscard]] Mat4 make_bone_mat(const RenderBoneTransform& bt, Vec3f jitter, Vec3f local_off, Vec3f scale) noexcept {
    // Row-major rot[row * 3 + col].
    const float r00 = bt.rot[0], r01 = bt.rot[1], r02 = bt.rot[2];
    const float r10 = bt.rot[3], r11 = bt.rot[4], r12 = bt.rot[5];
    const float r20 = bt.rot[6], r21 = bt.rot[7], r22 = bt.rot[8];

    const Vec3f p = add(bt.pos, jitter);
    const Vec3f world_off{
        r00 * local_off.x + r01 * local_off.y + r02 * local_off.z,
        r10 * local_off.x + r11 * local_off.y + r12 * local_off.z,
        r20 * local_off.x + r21 * local_off.y + r22 * local_off.z,
    };

    Mat4 out = Mat4::identity();
    out.m[0] = r00 * scale.x;
    out.m[1] = r10 * scale.x;
    out.m[2] = r20 * scale.x;

    out.m[4] = r01 * scale.y;
    out.m[5] = r11 * scale.y;
    out.m[6] = r21 * scale.y;

    out.m[8] = r02 * scale.z;
    out.m[9] = r12 * scale.z;
    out.m[10] = r22 * scale.z;

    out.m[12] = p.x + world_off.x;
    out.m[13] = p.y + world_off.y;
    out.m[14] = p.z + world_off.z;
    return out;
}

void push_tri(std::vector<MeshVertex>& verts, Vec3f a, Vec3f b, Vec3f c) {
    const Vec3f n = norm_v(cross_v(sub(b, a), sub(c, a)));
    verts.push_back(MeshVertex{a.x, a.y, a.z, n.x, n.y, n.z});
    verts.push_back(MeshVertex{b.x, b.y, b.z, n.x, n.y, n.z});
    verts.push_back(MeshVertex{c.x, c.y, c.z, n.x, n.y, n.z});
}

void push_quad(std::vector<MeshVertex>& verts, Vec3f a, Vec3f b, Vec3f c, Vec3f d) {
    push_tri(verts, a, b, c);
    push_tri(verts, a, c, d);
}

uint32_t compile_shader(GLenum type, const char* src) {
    const GLuint sh = gl::CreateShader(type);
    gl::ShaderSource(sh, 1, &src, nullptr);
    gl::CompileShader(sh);
    GLint ok = 0;
    gl::GetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (ok == 0) {
        char log[512]{};
        gl::GetShaderInfoLog(sh, static_cast<GLsizei>(sizeof(log)), nullptr, log);
        std::fprintf(stderr, "[renderer] Shader compile error: %s\n", log);
        gl::DeleteShader(sh);
        return 0u;
    }
    return sh;
}

uint32_t link_program(const char* vs_src, const char* fs_src) {
    const GLuint vs = compile_shader(GL_VERTEX_SHADER, vs_src);
    if (vs == 0u) {
        return 0u;
    }
    const GLuint fs = compile_shader(GL_FRAGMENT_SHADER, fs_src);
    if (fs == 0u) {
        gl::DeleteShader(vs);
        return 0u;
    }
    const GLuint prog = gl::CreateProgram();
    gl::AttachShader(prog, vs);
    gl::AttachShader(prog, fs);
    gl::LinkProgram(prog);
    gl::DeleteShader(vs);
    gl::DeleteShader(fs);

    GLint ok = 0;
    gl::GetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (ok == 0) {
        char log[512]{};
        gl::GetProgramInfoLog(prog, static_cast<GLsizei>(sizeof(log)), nullptr, log);
        std::fprintf(stderr, "[renderer] Program link error: %s\n", log);
        gl::DeleteProgram(prog);
        return 0u;
    }
    return prog;
}

const char* kSolidVS = R"GLSL(
#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
uniform mat4 uViewProj;
uniform mat4 uModel;
out vec3 vWorldPos;
out vec3 vNormal;
out vec4 vClipPos;
void main() {
    vec4 wp = uModel * vec4(aPos, 1.0);
    vWorldPos = wp.xyz;
    vNormal = normalize(mat3(transpose(inverse(uModel))) * aNormal);
    vec4 cp = uViewProj * wp;
    vClipPos = cp;
    gl_Position = cp;
}
)GLSL";

const char* kSolidFS = R"GLSL(
#version 330 core
in vec3 vWorldPos;
in vec3 vNormal;
in vec4 vClipPos;
uniform vec3 uCamPos;
uniform vec3 uBaseColor;
uniform vec3 uRimColor;
uniform float uAlpha;
uniform float uSpecStrength;
uniform float uEmissive;
uniform float uFogWeight;
uniform vec3 uSkyZenith;
uniform vec3 uSkyHorizon;
uniform vec3 uSkyAbyss;
uniform vec3 uKeyLightDir;
uniform vec3 uKeyLightColor;
uniform vec3 uBounceColor;
uniform float uFacetContrast;
uniform float uBloomBoost;
layout(location = 0) out vec4 FragColor;
layout(location = 1) out vec4 BrightColor;
vec3 eval_sky_fog(float v) {
    vec3 low = mix(uSkyAbyss, uSkyHorizon, smoothstep(0.06, 0.36, v));
    return mix(low, uSkyZenith, smoothstep(0.36, 0.88, v));
}
void main() {
    vec3 N = normalize(vNormal);
    vec3 V = normalize(uCamPos - vWorldPos);
    vec3 L1 = normalize(uKeyLightDir);
    vec3 L2 = normalize(vec3(-L1.x * 0.85, 0.30, 0.52));
    float raw_d1 = max(dot(N, L1), 0.0);
    float diff1 = mix(raw_d1, smoothstep(0.06, 0.88, raw_d1) * 1.10, clamp(uFacetContrast, 0.0, 1.0));
    float diff2 = max(dot(N, L2), 0.0) * 0.34;
    // Obsidian hemisphere ambient (cool zenith fill + stage-tinted lower bounce)
    float hemi = N.y * 0.5 + 0.5;
    vec3 ambient = mix(uBounceColor * 0.72 + vec3(0.06, 0.07, 0.09), vec3(0.31, 0.35, 0.41), hemi);
    // Blinn-Phong specular sheen catching chamfered bevel edges
    vec3 H1 = normalize(L1 + V);
    vec3 H2 = normalize(L2 + V);
    float spec1 = pow(max(dot(N, H1), 0.0), 42.0);
    float spec2 = pow(max(dot(N, H2), 0.0), 28.0) * 0.40;
    vec3 spec_col = mix(uKeyLightColor * 0.94, uRimColor, 0.38) * ((spec1 + spec2) * uSpecStrength * 0.72);
    // Crisp Fresnel cyber rim
    float fresnel = pow(1.0 - max(dot(N, V), 0.0), 2.15);
    vec3 lit = uBaseColor * (ambient + uKeyLightColor * (diff1 * 0.76) + diff2) + uRimColor * (fresnel * 0.90) + spec_col;
    // Self-illuminated boost for visors, cyber seam strips, ledge caps, projectiles, and sparks
    vec3 em = mix(uBaseColor, uRimColor, 0.42) * (uEmissive * 1.22);
    vec3 col = lit + em;
    // Atmospheric depth fog strictly for distant backdrops matched to exact vertical sky band (uFogWeight == 0 on active combat)
    if (uFogWeight > 0.0001) {
        float sky_v = clamp((vClipPos.y / max(vClipPos.w, 0.0001)) * 0.5 + 0.5, 0.0, 1.0);
        vec3 fog_col = eval_sky_fog(sky_v);
        col = mix(col, fog_col, clamp(uFogWeight, 0.0, 0.92));
    }
    FragColor = vec4(col, uAlpha);
    // Selective MRT HDR bloom extraction (matte obsidian writes 0; visors/trim/sparks glow cleanly)
    float bloom_w = clamp((uEmissive - 0.34) * 1.48, 0.0, 2.5) * uBloomBoost * (1.0 - clamp(uFogWeight, 0.0, 0.95));
    vec3 bloom_rgb = (em * 1.15 + spec_col * 0.40 * step(0.84, uSpecStrength)) * bloom_w;
    BrightColor = vec4(bloom_rgb, uAlpha);
}
)GLSL";

const char* kLineVS = R"GLSL(
#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec4 aColor;
uniform mat4 uViewProj;
out vec4 vColor;
void main() {
    vColor = aColor;
    gl_Position = uViewProj * vec4(aPos, 1.0);
}
)GLSL";

const char* kLineFS = R"GLSL(
#version 330 core
in vec4 vColor;
layout(location = 0) out vec4 FragColor;
layout(location = 1) out vec4 BrightColor;
void main() {
    FragColor = vColor;
    float peak = max(vColor.r, max(vColor.g, vColor.b));
    float bw = smoothstep(0.76, 0.96, peak) * vColor.a * 0.62;
    BrightColor = vec4(vColor.rgb * bw, vColor.a);
}
)GLSL";

const char* kFullscreenVS = R"GLSL(
#version 330 core
out vec2 vUv;
void main() {
    vec2 p = vec2((gl_VertexID == 1) ? 3.0 : -1.0, (gl_VertexID == 2) ? 3.0 : -1.0);
    vUv = p * 0.5 + 0.5;
    gl_Position = vec4(p, 0.0, 1.0);
}
)GLSL";

const char* kSkyFS = R"GLSL(
#version 330 core
in vec2 vUv;
uniform vec3 uSkyZenith;
uniform vec3 uSkyHorizon;
uniform vec3 uSkyAbyss;
uniform vec3 uHorizonGlow;
uniform float uGlowStrength;
layout(location = 0) out vec4 FragColor;
layout(location = 1) out vec4 BrightColor;
void main() {
    vec3 low = mix(uSkyAbyss, uSkyHorizon, smoothstep(0.06, 0.36, vUv.y));
    vec3 sky = mix(low, uSkyZenith, smoothstep(0.36, 0.88, vUv.y));
    vec2 gd = vec2((vUv.x - 0.5) * 1.15, (vUv.y - 0.38) * 2.15);
    float glow = exp(-dot(gd, gd) * 2.25) * clamp(uGlowStrength, 0.0, 0.25);
    sky += uHorizonGlow * glow;
    FragColor = vec4(sky, 1.0);
    BrightColor = vec4(0.0, 0.0, 0.0, 0.0);
}
)GLSL";

const char* kBlurFS = R"GLSL(
#version 330 core
in vec2 vUv;
uniform sampler2D uTex;
uniform vec2 uTexelOffset;
out vec4 FragColor;
void main() {
    const float w0 = 0.2270270;
    const float w1 = 0.1945946;
    const float w2 = 0.1216216;
    const float w3 = 0.0540540;
    const float w4 = 0.0162162;
    vec3 sum = texture(uTex, vUv).rgb * w0;
    sum += texture(uTex, vUv + uTexelOffset * 1.0).rgb * w1;
    sum += texture(uTex, vUv - uTexelOffset * 1.0).rgb * w1;
    sum += texture(uTex, vUv + uTexelOffset * 2.0).rgb * w2;
    sum += texture(uTex, vUv - uTexelOffset * 2.0).rgb * w2;
    sum += texture(uTex, vUv + uTexelOffset * 3.0).rgb * w3;
    sum += texture(uTex, vUv - uTexelOffset * 3.0).rgb * w3;
    sum += texture(uTex, vUv + uTexelOffset * 4.0).rgb * w4;
    sum += texture(uTex, vUv - uTexelOffset * 4.0).rgb * w4;
    FragColor = vec4(sum, 1.0);
}
)GLSL";

const char* kCompositeFS = R"GLSL(
#version 330 core
in vec2 vUv;
uniform sampler2D uSceneTex;
uniform sampler2D uBloomTex;
uniform float uBloomStrength;
out vec4 FragColor;
void main() {
    vec3 scene = texture(uSceneTex, vUv).rgb;
    vec3 bloom = texture(uBloomTex, vUv).rgb;
    vec3 hdr = scene + bloom * uBloomStrength;
    // Gentle shoulder tone-mapping preserving vibrant player swatches without desaturating orange/cyan/pink
    float peak = max(hdr.r, max(hdr.g, hdr.b));
    vec3 mapped = hdr / (1.0 + 0.18 * peak);
    // Subtle corner vignette (max 8% darkening) keeping center fighters & HUD razor crisp
    vec2 centered = vUv * 2.0 - 1.0;
    float vig = 1.0 - 0.08 * clamp(dot(centered, centered) * 0.52, 0.0, 1.0);
    FragColor = vec4(mapped * vig, 1.0);
}
)GLSL";

}  // namespace

std::vector<MeshVertex> build_unit_box_mesh() {
    std::vector<MeshVertex> v;
    const Vec3f p000{-0.5f, -0.5f, -0.5f}, p100{0.5f, -0.5f, -0.5f};
    const Vec3f p110{0.5f, 0.5f, -0.5f}, p010{-0.5f, 0.5f, -0.5f};
    const Vec3f p001{-0.5f, -0.5f, 0.5f}, p101{0.5f, -0.5f, 0.5f};
    const Vec3f p111{0.5f, 0.5f, 0.5f}, p011{-0.5f, 0.5f, 0.5f};
    push_quad(v, p001, p101, p111, p011);  // +Z
    push_quad(v, p100, p000, p010, p110);  // -Z
    push_quad(v, p101, p100, p110, p111);  // +X
    push_quad(v, p000, p001, p011, p010);  // -X
    push_quad(v, p011, p111, p110, p010);  // +Y
    push_quad(v, p000, p100, p101, p001);  // -Y
    return v;
}

std::vector<MeshVertex> build_unit_prism_mesh() {
    std::vector<MeshVertex> v;
    constexpr int kSides = 8;
    const float r_bot = 0.44f;
    const float r_top = 0.52f;
    const Vec3f c_bot{0.0f, -0.5f, 0.0f};
    const Vec3f c_top{0.0f, 0.5f, 0.0f};
    for (int i = 0; i < kSides; ++i) {
        const float a0 = (static_cast<float>(i) / static_cast<float>(kSides)) * kTwoPi;
        const float a1 = (static_cast<float>(i + 1) / static_cast<float>(kSides)) * kTwoPi;
        const Vec3f b0{std::cos(a0) * r_bot, -0.5f, std::sin(a0) * r_bot};
        const Vec3f b1{std::cos(a1) * r_bot, -0.5f, std::sin(a1) * r_bot};
        const Vec3f t0{std::cos(a0) * r_top, 0.5f, std::sin(a0) * r_top};
        const Vec3f t1{std::cos(a1) * r_top, 0.5f, std::sin(a1) * r_top};
        // Outward CCW winding when viewed from outside
        push_quad(v, b0, t0, t1, b1);
        push_tri(v, c_top, t1, t0);
        push_tri(v, c_bot, b0, b1);
    }
    return v;
}

std::vector<MeshVertex> build_unit_sphere_mesh() {
    std::vector<MeshVertex> v;
    constexpr int kStacks = 8;
    constexpr int kSlices = 14;
    for (int s = 0; s < kStacks; ++s) {
        const float phi0 = -0.5f * kPi + kPi * (static_cast<float>(s) / static_cast<float>(kStacks));
        const float phi1 = -0.5f * kPi + kPi * (static_cast<float>(s + 1) / static_cast<float>(kStacks));
        for (int k = 0; k < kSlices; ++k) {
            const float th0 = kTwoPi * (static_cast<float>(k) / static_cast<float>(kSlices));
            const float th1 = kTwoPi * (static_cast<float>(k + 1) / static_cast<float>(kSlices));
            auto pt = [](float phi, float th) -> Vec3f {
                return Vec3f{std::cos(phi) * std::cos(th), std::sin(phi), std::cos(phi) * std::sin(th)};
            };
            const Vec3f p00 = pt(phi0, th0);
            const Vec3f p10 = pt(phi0, th1);
            const Vec3f p11 = pt(phi1, th1);
            const Vec3f p01 = pt(phi1, th0);
            // Outward CCW winding
            if (s > 0) {
                push_tri(v, p00, p11, p10);
            }
            if (s + 1 < kStacks) {
                push_tri(v, p00, p01, p11);
            }
        }
    }
    return v;
}

std::vector<MeshVertex> build_unit_octa_mesh() {
    std::vector<MeshVertex> v;
    const Vec3f top{0.0f, 1.0f, 0.0f}, bot{0.0f, -1.0f, 0.0f};
    const Vec3f px{1.0f, 0.0f, 0.0f}, nx{-1.0f, 0.0f, 0.0f};
    const Vec3f pz{0.0f, 0.0f, 1.0f}, nz{0.0f, 0.0f, -1.0f};
    push_tri(v, top, pz, px);
    push_tri(v, top, px, nz);
    push_tri(v, top, nz, nx);
    push_tri(v, top, nx, pz);
    push_tri(v, bot, px, pz);
    push_tri(v, bot, nz, px);
    push_tri(v, bot, nx, nz);
    push_tri(v, bot, pz, nx);
    return v;
}

std::vector<MeshVertex> build_unit_taper_mesh() {
    std::vector<MeshVertex> v;
    constexpr int kSides = 8;
    const float r_bot = 0.58f;
    const float r_top = 0.32f;
    const Vec3f c_bot{0.0f, -0.5f, 0.0f};
    const Vec3f c_top{0.0f, 0.5f, 0.0f};
    for (int i = 0; i < kSides; ++i) {
        const float a0 = (static_cast<float>(i) / static_cast<float>(kSides)) * kTwoPi;
        const float a1 = (static_cast<float>(i + 1) / static_cast<float>(kSides)) * kTwoPi;
        const Vec3f b0{std::cos(a0) * r_bot, -0.5f, std::sin(a0) * r_bot};
        const Vec3f b1{std::cos(a1) * r_bot, -0.5f, std::sin(a1) * r_bot};
        const Vec3f t0{std::cos(a0) * r_top, 0.5f, std::sin(a0) * r_top};
        const Vec3f t1{std::cos(a1) * r_top, 0.5f, std::sin(a1) * r_top};
        push_quad(v, b0, t0, t1, b1);
        push_tri(v, c_top, t1, t0);
        push_tri(v, c_bot, b0, b1);
    }
    return v;
}

std::vector<MeshVertex> build_chamfer_box_mesh(float bevel) {
    std::vector<MeshVertex> v;
    v.reserve(44u * 3u);
    const float b = std::isfinite(bevel) ? std::clamp(bevel, 0.02f, 0.42f) : 0.14f;
    constexpr float h = 0.5f;
    const float e = h - b;

    auto vx = [&](float sx, float sy, float sz) -> Vec3f { return Vec3f{sx * h, sy * e, sz * e}; };
    auto vy = [&](float sx, float sy, float sz) -> Vec3f { return Vec3f{sx * e, sy * h, sz * e}; };
    auto vz = [&](float sx, float sy, float sz) -> Vec3f { return Vec3f{sx * e, sy * e, sz * h}; };

    // 6 main inset faces (12 tris)
    push_quad(v, vz(-1, -1, +1), vz(+1, -1, +1), vz(+1, +1, +1), vz(-1, +1, +1));  // +Z
    push_quad(v, vz(+1, -1, -1), vz(-1, -1, -1), vz(-1, +1, -1), vz(+1, +1, -1));  // -Z
    push_quad(v, vx(+1, -1, +1), vx(+1, -1, -1), vx(+1, +1, -1), vx(+1, +1, +1));  // +X
    push_quad(v, vx(-1, -1, -1), vx(-1, -1, +1), vx(-1, +1, +1), vx(-1, +1, -1));  // -X
    push_quad(v, vy(-1, +1, +1), vy(+1, +1, +1), vy(+1, +1, -1), vy(-1, +1, -1));  // +Y
    push_quad(v, vy(-1, -1, -1), vy(+1, -1, -1), vy(+1, -1, +1), vy(-1, -1, +1));  // -Y

    // 4 vertical X-Z edge bevels (8 tris)
    push_quad(v, vz(+1, -1, +1), vx(+1, -1, +1), vx(+1, +1, +1), vz(+1, +1, +1));  // +X +Z
    push_quad(v, vx(+1, -1, -1), vz(+1, -1, -1), vz(+1, +1, -1), vx(+1, +1, -1));  // +X -Z
    push_quad(v, vz(-1, -1, -1), vx(-1, -1, -1), vx(-1, +1, -1), vz(-1, +1, -1));  // -X -Z
    push_quad(v, vx(-1, -1, +1), vz(-1, -1, +1), vz(-1, +1, +1), vx(-1, +1, +1));  // -X +Z

    // 4 horizontal Y-Z edge bevels (8 tris)
    push_quad(v, vz(-1, +1, +1), vz(+1, +1, +1), vy(+1, +1, +1), vy(-1, +1, +1));  // +Y +Z
    push_quad(v, vy(-1, -1, +1), vy(+1, -1, +1), vz(+1, -1, +1), vz(-1, -1, +1));  // -Y +Z
    push_quad(v, vz(+1, +1, -1), vz(-1, +1, -1), vy(-1, +1, -1), vy(+1, +1, -1));  // +Y -Z
    push_quad(v, vy(+1, -1, -1), vy(-1, -1, -1), vz(-1, -1, -1), vz(+1, -1, -1));  // -Y -Z

    // 4 horizontal X-Y edge bevels (8 tris)
    push_quad(v, vx(+1, +1, +1), vx(+1, +1, -1), vy(+1, +1, -1), vy(+1, +1, +1));  // +X +Y
    push_quad(v, vy(+1, -1, +1), vy(+1, -1, -1), vx(+1, -1, -1), vx(+1, -1, +1));  // +X -Y
    push_quad(v, vx(-1, +1, -1), vx(-1, +1, +1), vy(-1, +1, +1), vy(-1, +1, -1));  // -X +Y
    push_quad(v, vy(-1, -1, -1), vy(-1, -1, +1), vx(-1, -1, +1), vx(-1, -1, -1));  // -X -Y

    // 8 corner triangles (8 tris)
    for (float sx : {-1.0f, 1.0f}) {
        for (float sy : {-1.0f, 1.0f}) {
            for (float sz : {-1.0f, 1.0f}) {
                const Vec3f a = vx(sx, sy, sz);
                const Vec3f c_y = vy(sx, sy, sz);
                const Vec3f c_z = vz(sx, sy, sz);
                if (sx * sy * sz > 0.0f) {
                    push_tri(v, a, c_y, c_z);
                } else {
                    push_tri(v, a, c_z, c_y);
                }
            }
        }
    }
    return v;
}

std::vector<MeshVertex> build_bevel_slab_mesh() {
    std::vector<MeshVertex> v;
    v.reserve(20u * 3u);
    constexpr float tx = 0.5f;
    constexpr float tz = 0.5f;
    constexpr float y_top = 0.5f;
    constexpr float y_mid = 0.20f;
    constexpr float y_bot = -0.5f;
    constexpr float bx = 0.43f;
    constexpr float bz = 0.40f;

    const Vec3f t00{-tx, y_top, -tz}, t10{tx, y_top, -tz}, t11{tx, y_top, tz}, t01{-tx, y_top, tz};
    const Vec3f m00{-tx, y_mid, -tz}, m10{tx, y_mid, -tz}, m11{tx, y_mid, tz}, m01{-tx, y_mid, tz};
    const Vec3f b00{-bx, y_bot, -bz}, b10{bx, y_bot, -bz}, b11{bx, y_bot, bz}, b01{-bx, y_bot, bz};

    // Full-width flush top walking deck (+Y)
    push_quad(v, t01, t11, t10, t00);
    // Tapered bottom cap (-Y)
    push_quad(v, b00, b10, b11, b01);

    // Crisp upper rim band (full width)
    push_quad(v, m01, m11, t11, t01);  // +Z
    push_quad(v, m10, m00, t00, t10);  // -Z
    push_quad(v, m11, m10, t10, t11);  // +X
    push_quad(v, m00, m01, t01, t00);  // -X

    // Angled underside chamfer skirt
    push_quad(v, b01, b11, m11, m01);  // +Z
    push_quad(v, b10, b00, m00, m10);  // -Z
    push_quad(v, b11, b10, m10, m11);  // +X
    push_quad(v, b00, b01, m01, m00);  // -X
    return v;
}

std::vector<MeshVertex> build_faceted_armor_mesh() {
    std::vector<MeshVertex> v;
    constexpr int kSides = 10;
    v.reserve(static_cast<std::size_t>(kSides * 6 * 3));
    constexpr float y_bot = -0.5f;
    constexpr float y_mid = 0.16f;
    constexpr float y_top = 0.5f;
    const Vec3f c_bot{0.0f, y_bot, 0.0f};
    const Vec3f c_top{0.0f, y_top, 0.0f};

    auto ring_pt = [](float angle, float y, float base_r, float crest_boost) -> Vec3f {
        const float ca = std::cos(angle);
        const float sa = std::sin(angle);
        const float r = base_r + (ca > 0.0f ? crest_boost * ca : 0.0f);
        return Vec3f{ca * r, y, sa * r};
    };

    for (int i = 0; i < kSides; ++i) {
        const float a0 = (static_cast<float>(i) / static_cast<float>(kSides)) * kTwoPi;
        const float a1 = (static_cast<float>(i + 1) / static_cast<float>(kSides)) * kTwoPi;

        const Vec3f b0 = ring_pt(a0, y_bot, 0.40f, 0.02f);
        const Vec3f b1 = ring_pt(a1, y_bot, 0.40f, 0.02f);
        const Vec3f m0 = ring_pt(a0, y_mid, 0.54f, 0.06f);
        const Vec3f m1 = ring_pt(a1, y_mid, 0.54f, 0.06f);
        const Vec3f t0 = ring_pt(a0, y_top, 0.46f, 0.03f);
        const Vec3f t1 = ring_pt(a1, y_top, 0.46f, 0.03f);

        push_quad(v, b0, m0, m1, b1);
        push_quad(v, m0, t0, t1, m1);
        push_tri(v, c_top, t1, t0);
        push_tri(v, c_bot, b0, b1);
    }
    return v;
}

std::vector<MeshVertex> build_hex_shield_mesh() {
    std::vector<MeshVertex> v;
    v.reserve(80u * 3u);
    const float phi = (1.0f + std::sqrt(5.0f)) * 0.5f;
    const std::array<Vec3f, 12> base_verts = {{
        norm_v(Vec3f{-1.0f,  phi,  0.0f}),
        norm_v(Vec3f{ 1.0f,  phi,  0.0f}),
        norm_v(Vec3f{-1.0f, -phi,  0.0f}),
        norm_v(Vec3f{ 1.0f, -phi,  0.0f}),
        norm_v(Vec3f{ 0.0f, -1.0f,  phi}),
        norm_v(Vec3f{ 0.0f,  1.0f,  phi}),
        norm_v(Vec3f{ 0.0f, -1.0f, -phi}),
        norm_v(Vec3f{ 0.0f,  1.0f, -phi}),
        norm_v(Vec3f{  phi,  0.0f, -1.0f}),
        norm_v(Vec3f{  phi,  0.0f,  1.0f}),
        norm_v(Vec3f{ -phi,  0.0f, -1.0f}),
        norm_v(Vec3f{ -phi,  0.0f,  1.0f}),
    }};

    static constexpr std::array<std::array<int, 3>, 20> kFaces = {{
        {{0, 11, 5}}, {{0, 5, 1}}, {{0, 1, 7}}, {{0, 7, 10}}, {{0, 10, 11}},
        {{1, 5, 9}}, {{5, 11, 4}}, {{11, 10, 2}}, {{10, 7, 6}}, {{7, 1, 8}},
        {{3, 9, 4}}, {{3, 4, 2}}, {{3, 2, 6}}, {{3, 6, 8}}, {{3, 8, 9}},
        {{4, 9, 5}}, {{2, 4, 11}}, {{6, 2, 10}}, {{8, 6, 7}}, {{9, 8, 1}},
    }};

    for (const auto& f : kFaces) {
        Vec3f v0 = base_verts[static_cast<std::size_t>(f[0])];
        Vec3f v1 = base_verts[static_cast<std::size_t>(f[1])];
        Vec3f v2 = base_verts[static_cast<std::size_t>(f[2])];
        // Guarantee outward CCW winding before subdivision
        const Vec3f n = cross_v(sub(v1, v0), sub(v2, v0));
        if (dot_v(n, add(add(v0, v1), v2)) < 0.0f) {
            std::swap(v1, v2);
        }
        const Vec3f m01 = norm_v(add(v0, v1));
        const Vec3f m12 = norm_v(add(v1, v2));
        const Vec3f m20 = norm_v(add(v2, v0));
        push_tri(v, v0, m01, m20);
        push_tri(v, v1, m12, m01);
        push_tri(v, v2, m20, m12);
        push_tri(v, m01, m12, m20);
    }
    return v;
}

std::vector<MeshVertex> build_unit_wedge_mesh() {
    std::vector<MeshVertex> v;
    v.reserve(24u);
    const Vec3f blf{-0.5f, -0.5f,  0.5f};
    const Vec3f blb{-0.5f, -0.5f, -0.5f};
    const Vec3f brf{ 0.5f, -0.5f,  0.5f};
    const Vec3f brb{ 0.5f, -0.5f, -0.5f};
    const Vec3f trf{ 0.5f,  0.5f,  0.5f};
    const Vec3f trb{ 0.5f,  0.5f, -0.5f};

    push_tri(v, blf, brf, trf);       // +Z front face
    push_tri(v, brb, blb, trb);       // -Z back face
    push_quad(v, blb, brb, brf, blf); // -Y bottom face
    push_quad(v, brf, brb, trb, trf); // +X vertical right face
    push_quad(v, blf, trf, trb, blb); // (-1,+1,0)/sqrt(2) sloped top face
    return v;
}

void compute_dormant_lava_crust_box(float lava_y_min, float& out_center_y, float& out_height) noexcept {
    // Sits flush with the trench collision floor (top face at lava_y_min + 0.01f) so fighters never sink into it.
    out_height = 0.18f;
    out_center_y = lava_y_min - 0.08f;
}

StageVisualTheme stage_visual_theme_for(sim::StageId id) noexcept {
    StageVisualTheme t{};
    switch (id) {
        case sim::StageId::Arena:
            // Forge Tri-Deck: Midnight-Graphite, Dark Iron-Slate Deck, Cool Steel-Blue Struts, Burnt-Amber Rim, Sparing Cyan Nodes
            t.clear_color = {0.030f, 0.032f, 0.042f};
            t.sky_zenith = {0.022f, 0.028f, 0.038f};
            t.sky_horizon = {0.064f, 0.082f, 0.102f};
            t.sky_abyss = {0.018f, 0.022f, 0.030f};
            t.sky_glow = {0.14f, 0.18f, 0.22f};
            t.sky_glow_strength = 0.14f;
            t.grid_color = {0.16f, 0.14f, 0.15f};
            t.deck_base = {0.095f, 0.100f, 0.120f};
            t.under_base = {0.062f, 0.092f, 0.148f};
            t.deck_rim = {0.82f, 0.40f, 0.10f};
            t.deck_trim = {0.92f, 0.66f, 0.26f};
            t.accent_micro = {0.16f, 0.78f, 0.90f};
            t.plat_base = {0.185f, 0.118f, 0.082f};
            t.plat_rim = {0.90f, 0.48f, 0.14f};
            t.plat_rail = {0.94f, 0.68f, 0.28f};
            t.ledge_default = {0.92f, 0.46f, 0.14f};
            t.key_light_dir = norm_arr3(0.44f, 0.82f, 0.58f);
            t.key_light_color = {1.04f, 0.96f, 0.90f};
            t.bounce_color = {0.34f, 0.17f, 0.08f};
            t.backdrop_style = StageBackdropStyle::ForgeStruts;
            t.bg_grid_style = StageGridStyle::TechSquare;
            return t;

        case sim::StageId::Dreamscape:
            // Skyward Sanctuary: Deep Twilight-Indigo, Dark Sea-Slate Stone, Muted Plum-Indigo Hull, Jade-Teal Rim, Sparing Rose-Gold
            t.clear_color = {0.022f, 0.048f, 0.072f};
            t.sky_zenith = {0.022f, 0.026f, 0.068f};
            t.sky_horizon = {0.070f, 0.088f, 0.142f};
            t.sky_abyss = {0.018f, 0.024f, 0.052f};
            t.sky_glow = {0.12f, 0.24f, 0.28f};
            t.sky_glow_strength = 0.16f;
            t.grid_color = {0.10f, 0.22f, 0.28f};
            t.deck_base = {0.068f, 0.165f, 0.160f};
            t.under_base = {0.112f, 0.084f, 0.168f};
            t.deck_rim = {0.18f, 0.72f, 0.56f};
            t.deck_trim = {0.52f, 0.86f, 0.74f};
            t.accent_micro = {0.92f, 0.56f, 0.60f};
            t.plat_base = {0.078f, 0.235f, 0.205f};
            t.plat_rim = {0.24f, 0.80f, 0.64f};
            t.plat_rail = {0.50f, 0.90f, 0.78f};
            t.ledge_default = {0.20f, 0.78f, 0.60f};
            t.key_light_dir = norm_arr3(0.32f, 0.88f, 0.56f);
            t.key_light_color = {0.92f, 1.02f, 0.98f};
            t.bounce_color = {0.12f, 0.28f, 0.26f};
            t.backdrop_style = StageBackdropStyle::FloatingIsle;
            t.bg_grid_style = StageGridStyle::None;
            return t;

        case sim::StageId::FinalGrid:
            // Hexgrid Core: Nocturnal Obsidian-Violet, Dark Indigo Deck, Midnight Petrol-Teal Hull, Electric-Violet Rim, Sparing Ice-Cyan
            t.clear_color = {0.036f, 0.018f, 0.068f};
            t.sky_zenith = {0.028f, 0.014f, 0.058f};
            t.sky_horizon = {0.086f, 0.044f, 0.145f};
            t.sky_abyss = {0.022f, 0.012f, 0.044f};
            t.sky_glow = {0.26f, 0.12f, 0.42f};
            t.sky_glow_strength = 0.18f;
            t.grid_color = {0.24f, 0.11f, 0.36f};
            t.deck_base = {0.088f, 0.058f, 0.175f};
            t.under_base = {0.046f, 0.112f, 0.145f};
            t.deck_rim = {0.68f, 0.28f, 0.88f};
            t.deck_trim = {0.68f, 0.78f, 0.94f};
            t.accent_micro = {0.20f, 0.82f, 0.94f};
            t.plat_base = {0.165f, 0.085f, 0.295f};
            t.plat_rim = {0.76f, 0.36f, 0.92f};
            t.plat_rail = {0.84f, 0.58f, 0.94f};
            t.ledge_default = {0.82f, 0.26f, 0.78f};
            t.key_light_dir = norm_arr3(-0.36f, 0.80f, 0.62f);
            t.key_light_color = {0.96f, 0.94f, 1.06f};
            t.bounce_color = {0.26f, 0.12f, 0.34f};
            t.backdrop_style = StageBackdropStyle::SynthFins;
            t.bg_grid_style = StageGridStyle::HexSynth;
            return t;

        case sim::StageId::Spire:
            // Obsidian & Bronze Citadel: Deep Volcanic Dusk, Dark Basalt-Umber Deck, Weathered Gunmetal-Slate Masonry, Burnished-Gold Rim, Crimson-Ember Braziers
            t.clear_color = {0.054f, 0.036f, 0.026f};
            t.sky_zenith = {0.036f, 0.026f, 0.024f};
            t.sky_horizon = {0.105f, 0.064f, 0.046f};
            t.sky_abyss = {0.026f, 0.018f, 0.016f};
            t.sky_glow = {0.34f, 0.14f, 0.08f};
            t.sky_glow_strength = 0.16f;
            t.grid_color = {0.22f, 0.17f, 0.12f};
            t.deck_base = {0.195f, 0.145f, 0.102f};
            t.under_base = {0.105f, 0.115f, 0.135f};
            t.deck_rim = {0.84f, 0.64f, 0.22f};
            t.deck_trim = {0.92f, 0.82f, 0.56f};
            t.accent_micro = {0.90f, 0.24f, 0.20f};
            t.plat_base = {0.245f, 0.178f, 0.105f};
            t.plat_rim = {0.88f, 0.70f, 0.24f};
            t.plat_rail = {0.94f, 0.82f, 0.46f};
            t.ledge_default = {0.88f, 0.68f, 0.20f};
            t.key_light_dir = norm_arr3(0.48f, 0.76f, 0.58f);
            t.key_light_color = {1.05f, 0.97f, 0.86f};
            t.bounce_color = {0.32f, 0.22f, 0.12f};
            t.backdrop_style = StageBackdropStyle::CitadelPillars;
            t.bg_grid_style = StageGridStyle::None;
            return t;

        case sim::StageId::StarshipCruiser:
            // Orbital Interceptor: Deep Space Navy, Gunmetal-Blue Hull, Dark Titanium Underframe, Electric Sky-Blue Rim, Nav-Strobe Orange
            t.clear_color = {0.016f, 0.024f, 0.058f};
            t.sky_zenith = {0.012f, 0.018f, 0.044f};
            t.sky_horizon = {0.038f, 0.066f, 0.118f};
            t.sky_abyss = {0.010f, 0.016f, 0.036f};
            t.sky_glow = {0.08f, 0.22f, 0.36f};
            t.sky_glow_strength = 0.14f;
            t.grid_color = {0.10f, 0.17f, 0.28f};
            t.deck_base = {0.132f, 0.158f, 0.215f};
            t.under_base = {0.072f, 0.088f, 0.128f};
            t.deck_rim = {0.20f, 0.66f, 0.96f};
            t.deck_trim = {0.70f, 0.88f, 0.98f};
            t.accent_micro = {0.96f, 0.46f, 0.12f};
            t.plat_base = {0.105f, 0.175f, 0.255f};
            t.plat_rim = {0.28f, 0.76f, 0.98f};
            t.plat_rail = {0.64f, 0.90f, 1.00f};
            t.ledge_default = {0.26f, 0.78f, 0.96f};
            t.key_light_dir = norm_arr3(0.28f, 0.86f, 0.60f);
            t.key_light_color = {0.92f, 0.98f, 1.06f};
            t.bounce_color = {0.10f, 0.22f, 0.36f};
            t.backdrop_style = StageBackdropStyle::StarshipFleet;
            t.bg_grid_style = StageGridStyle::None;
            return t;

        case sim::StageId::NeonOverpass:
            // Cyber Express: Nocturnal Magenta-Dusk, Dark Asphalt-Plum Deck, Deep Teal Steel Girders, Hot Neon-Pink Rim, Acid-Lime Signals
            t.clear_color = {0.046f, 0.016f, 0.048f};
            t.sky_zenith = {0.038f, 0.014f, 0.050f};
            t.sky_horizon = {0.135f, 0.042f, 0.105f};
            t.sky_abyss = {0.024f, 0.012f, 0.036f};
            t.sky_glow = {0.42f, 0.12f, 0.28f};
            t.sky_glow_strength = 0.19f;
            t.grid_color = {0.24f, 0.10f, 0.24f};
            t.deck_base = {0.145f, 0.095f, 0.150f};
            t.under_base = {0.068f, 0.112f, 0.132f};
            t.deck_rim = {0.94f, 0.22f, 0.62f};
            t.deck_trim = {0.98f, 0.64f, 0.84f};
            t.accent_micro = {0.42f, 0.92f, 0.22f};
            t.plat_base = {0.200f, 0.088f, 0.172f};
            t.plat_rim = {0.96f, 0.30f, 0.68f};
            t.plat_rail = {0.98f, 0.66f, 0.86f};
            t.ledge_default = {0.96f, 0.28f, 0.66f};
            t.key_light_dir = norm_arr3(-0.42f, 0.78f, 0.62f);
            t.key_light_color = {1.02f, 0.92f, 1.02f};
            t.bounce_color = {0.34f, 0.12f, 0.28f};
            t.backdrop_style = StageBackdropStyle::NeonHighway;
            t.bg_grid_style = StageGridStyle::None;
            return t;

        case sim::StageId::CalderaForge:
            // Volcanic Crucible: Smoldering Ash-Crimson Sky, Charred Basalt-Red Deck, Obsidian Charcoal Underrock, Magma-Red Rim, Sulfur-Gold Vents
            t.clear_color = {0.068f, 0.018f, 0.014f};
            t.sky_zenith = {0.042f, 0.014f, 0.012f};
            t.sky_horizon = {0.145f, 0.046f, 0.022f};
            t.sky_abyss = {0.032f, 0.010f, 0.008f};
            t.sky_glow = {0.48f, 0.16f, 0.04f};
            t.sky_glow_strength = 0.20f;
            t.grid_color = {0.26f, 0.11f, 0.09f};
            t.deck_base = {0.165f, 0.078f, 0.065f};
            t.under_base = {0.075f, 0.072f, 0.085f};
            t.deck_rim = {0.96f, 0.26f, 0.10f};
            t.deck_trim = {0.98f, 0.66f, 0.24f};
            t.accent_micro = {0.98f, 0.82f, 0.18f};
            t.plat_base = {0.225f, 0.092f, 0.068f};
            t.plat_rim = {0.98f, 0.36f, 0.14f};
            t.plat_rail = {1.00f, 0.72f, 0.28f};
            t.ledge_default = {0.98f, 0.38f, 0.12f};
            t.key_light_dir = norm_arr3(0.40f, 0.74f, 0.62f);
            t.key_light_color = {1.06f, 0.92f, 0.84f};
            t.bounce_color = {0.44f, 0.16f, 0.06f};
            t.backdrop_style = StageBackdropStyle::CalderaVolcano;
            t.bg_grid_style = StageGridStyle::None;
            return t;

        case sim::StageId::CascadeGorge:
            // Misty Canyon: Deep Pine-Slate Dusk, Mossy Olive Rock Deck, Wet Slate-Indigo Undercliff, Hydro-Aqua Rim, Warm Lantern Amber
            t.clear_color = {0.016f, 0.052f, 0.040f};
            t.sky_zenith = {0.014f, 0.034f, 0.034f};
            t.sky_horizon = {0.056f, 0.098f, 0.092f};
            t.sky_abyss = {0.012f, 0.028f, 0.028f};
            t.sky_glow = {0.10f, 0.28f, 0.28f};
            t.sky_glow_strength = 0.16f;
            t.grid_color = {0.10f, 0.22f, 0.16f};
            t.deck_base = {0.098f, 0.155f, 0.092f};
            t.under_base = {0.070f, 0.086f, 0.124f};
            t.deck_rim = {0.16f, 0.86f, 0.88f};
            t.deck_trim = {0.64f, 0.96f, 0.94f};
            t.accent_micro = {0.94f, 0.62f, 0.16f};
            t.plat_base = {0.108f, 0.195f, 0.112f};
            t.plat_rim = {0.26f, 0.90f, 0.90f};
            t.plat_rail = {0.68f, 0.96f, 0.96f};
            t.ledge_default = {0.20f, 0.88f, 0.88f};
            t.key_light_dir = norm_arr3(0.36f, 0.84f, 0.58f);
            t.key_light_color = {0.92f, 1.02f, 0.98f};
            t.bounce_color = {0.10f, 0.30f, 0.32f};
            t.backdrop_style = StageBackdropStyle::CascadeCanyon;
            t.bg_grid_style = StageGridStyle::None;
            return t;

        default:
            // Custom1..4 & fallback: Carbon Blueprint — Deep Carbon-Navy, Dark Slate-Blue Deck, Graphite Understructure, Steel-Cyan Rim, Signal-Amber Callouts
            t.clear_color = {0.027f, 0.043f, 0.067f};
            t.sky_zenith = {0.020f, 0.032f, 0.054f};
            t.sky_horizon = {0.052f, 0.080f, 0.118f};
            t.sky_abyss = {0.016f, 0.026f, 0.044f};
            t.sky_glow = {0.10f, 0.22f, 0.34f};
            t.sky_glow_strength = 0.12f;
            t.grid_color = {0.11f, 0.16f, 0.22f};
            t.deck_base = {0.070f, 0.100f, 0.140f};
            t.under_base = {0.052f, 0.062f, 0.078f};
            t.deck_rim = {0.18f, 0.52f, 0.72f};
            t.deck_trim = {0.58f, 0.76f, 0.88f};
            t.accent_micro = {0.86f, 0.52f, 0.14f};
            t.plat_base = {0.085f, 0.145f, 0.205f};
            t.plat_rim = {0.22f, 0.62f, 0.82f};
            t.plat_rail = {0.34f, 0.72f, 0.88f};
            t.ledge_default = {0.18f, 0.72f, 0.84f};
            t.key_light_dir = norm_arr3(0.42f, 0.82f, 0.62f);
            t.key_light_color = {0.98f, 0.99f, 1.02f};
            t.bounce_color = {0.14f, 0.22f, 0.32f};
            t.backdrop_style = StageBackdropStyle::BlueprintGrid;
            t.bg_grid_style = StageGridStyle::Blueprint;
            return t;
    }
}

bool stage_matches_canonical_layout(sim::StageId id, const sim::StageDef& stage) noexcept {
    const std::size_t idx = static_cast<std::size_t>(id);
    if (idx >= static_cast<std::size_t>(sim::StageId::Custom1)) {
        return false;
    }
    const sim::StageDef& canon = sim::get_stage_def(id);
    constexpr float kTol = 0.05f;
    auto near_f = [](sim::Fixed32 a, sim::Fixed32 b) noexcept {
        return std::fabs(to_f(a) - to_f(b)) <= kTol;
    };
    if (stage.solid_count != canon.solid_count) {
        return false;
    }
    if (!near_f(stage.floor_x_min, canon.floor_x_min) ||
        !near_f(stage.floor_x_max, canon.floor_x_max) ||
        !near_f(stage.floor_y, canon.floor_y) ||
        !near_f(stage.bottom_y, canon.bottom_y)) {
        return false;
    }
    const uint8_t sc = sim::effective_solid_count(canon);
    for (uint8_t i = 0u; i < sc; ++i) {
        const sim::SolidBlockDef a = sim::effective_solid(stage, i);
        const sim::SolidBlockDef b = sim::effective_solid(canon, i);
        if (!near_f(a.x_min, b.x_min) ||
            !near_f(a.x_max, b.x_max) ||
            !near_f(a.top_y_left, b.top_y_left) ||
            !near_f(a.top_y_right, b.top_y_right) ||
            !near_f(a.bottom_y, b.bottom_y)) {
            return false;
        }
    }
    return true;
}

bool mat4_has_positive_det3(const Mat4& m) noexcept {
    const float det =
        m.m[0] * (m.m[5] * m.m[10] - m.m[6] * m.m[9]) -
        m.m[4] * (m.m[1] * m.m[10] - m.m[2] * m.m[9]) +
        m.m[8] * (m.m[1] * m.m[6] - m.m[2] * m.m[5]);
    return det > 1e-6f;
}

void resolve_stage_submesh_material(
    uint8_t role_raw,
    const StageVisualTheme& theme,
    const std::array<float, 3>& custom_base,
    const std::array<float, 3>& custom_rim,
    const std::array<float, 3>* override_trim,
    std::array<float, 3>& out_base,
    std::array<float, 3>& out_rim) noexcept {
    const StageMaterialRole role = static_cast<StageMaterialRole>(role_raw);
    out_base = custom_base;
    out_rim = custom_rim;
    switch (role) {
        case StageMaterialRole::DeckArmor:
            out_base = theme.deck_base;
            out_rim = theme.deck_rim;
            break;
        case StageMaterialRole::UnderStruct:
            out_base = theme.under_base;
            out_rim = theme.deck_rim;
            break;
        case StageMaterialRole::RimTrim:
            out_base = (override_trim != nullptr) ? *override_trim : theme.deck_rim;
            out_rim = (override_trim != nullptr) ? std::array<float, 3>{1.0f, 1.0f, 1.0f} : theme.deck_trim;
            break;
        case StageMaterialRole::MicroAccent:
            out_base = theme.accent_micro;
            out_rim = theme.deck_trim;
            break;
        case StageMaterialRole::HazardAccent:
        case StageMaterialRole::HazardEmissive:
            if (override_trim != nullptr) {
                out_base = *override_trim;
                out_rim = {1.0f, 0.94f, 0.68f};
            }
            break;
        case StageMaterialRole::HazardPrimary:
        default:
            break;
    }
}

BloomFboDims compute_bloom_fbo_dims(int viewport_w, int viewport_h) noexcept {
    if (viewport_w <= 0 || viewport_h <= 0) {
        return BloomFboDims{};
    }
    return BloomFboDims{
        true,
        viewport_w,
        viewport_h,
        std::max(1, viewport_w / 2),
        std::max(1, viewport_h / 2),
    };
}

bool should_attempt_bloom_fbo_alloc(
    int viewport_w,
    int viewport_h,
    int last_failed_w,
    int last_failed_h) noexcept {
    const BloomFboDims dims = compute_bloom_fbo_dims(viewport_w, viewport_h);
    if (!dims.valid) {
        return false;
    }
    if (dims.full_w == last_failed_w && dims.full_h == last_failed_h) {
        return false;
    }
    return true;
}

FighterDropShadow compute_fighter_drop_shadow(
    const sim::StageDef& stage,
    float fighter_x,
    float fighter_y,
    float base_radius_x,
    float base_radius_z) noexcept {
    constexpr float kMaxDropDist = 9.0f;
    constexpr float kSurfaceEps = 0.15f;

    bool found = false;
    float best_y = -1e9f;
    float best_slope = 0.0f;

    // 1. Check all solid terrain blocks (supports multi-solid & sloped decks)
    const uint8_t sc = sim::effective_solid_count(stage);
    for (uint8_t si = 0u; si < sc; ++si) {
        const sim::SolidBlockDef blk = sim::effective_solid(stage, si);
        const float x0 = to_f(blk.x_min);
        const float x1 = to_f(blk.x_max);
        if (fighter_x < x0 || fighter_x > x1) {
            continue;
        }
        const float span = x1 - x0;
        const float tl = to_f(blk.top_y_left);
        const float tr = to_f(blk.top_y_right);
        const float sy = (span > 1e-4f) ? (tl + (tr - tl) * ((fighter_x - x0) / span)) : tl;
        const float sl = (span > 1e-4f) ? ((tr - tl) / span) : 0.0f;
        if (sy <= fighter_y + kSurfaceEps && (!found || sy > best_y)) {
            found = true;
            best_y = sy;
            best_slope = sl;
        }
    }

    // 2. Check all flat pass-through platforms (highest surface beneath fighter wins!)
    for (uint8_t p = 0u; p < stage.platform_count && p < sim::kMaxPlatforms; ++p) {
        const sim::PlatformDef& pl = stage.platforms[p];
        const float px0 = to_f(pl.x_min);
        const float px1 = to_f(pl.x_max);
        const float py = to_f(pl.y);
        if (fighter_x >= px0 && fighter_x <= px1 && py <= fighter_y + kSurfaceEps) {
            if (!found || py > best_y) {
                found = true;
                best_y = py;
                best_slope = 0.0f;
            }
        }
    }

    if (!found) {
        return FighterDropShadow{};
    }

    const float height_above = std::max(0.0f, fighter_y - best_y);
    if (height_above > kMaxDropDist) {
        return FighterDropShadow{};
    }

    const float t = std::clamp(height_above / kMaxDropDist, 0.0f, 1.0f);
    const float sc_r = 1.0f - 0.52f * t;
    const float alpha = (1.0f - t) * (1.0f - t) * 0.54f;

    return FighterDropShadow{
        true,
        fighter_x,
        best_y,
        std::atan(best_slope),
        std::max(0.05f, base_radius_x * sc_r),
        std::max(0.05f, base_radius_z * sc_r),
        alpha,
    };
}

bool is_two_foot_planted_state(sim::ActionState st) noexcept {
    switch (st) {
        case sim::ActionState::Idle:
        case sim::ActionState::Crouch:
        case sim::ActionState::Jumpsquat:
        case sim::ActionState::Landing:
        case sim::ActionState::Shield:
        case sim::ActionState::ShieldBreak:
        case sim::ActionState::GrabHold:
        case sim::ActionState::InhaleCarry:
        case sim::ActionState::SpotDodge:
        case sim::ActionState::SpecialCharge:
            return true;
        default:
            return false;
    }
}

ProjectileVisualStyle projectile_visual_style_for(
    sim::CharacterId cid,
    sim::AnimStyle anim_style) noexcept {
    switch (cid) {
        case sim::CharacterId::Base:
            return ProjectileVisualStyle::CyberCrystal;
        case sim::CharacterId::Striker:
            return ProjectileVisualStyle::PlasmaDart;
        case sim::CharacterId::Blitz:
            return ProjectileVisualStyle::LaserLance;
        case sim::CharacterId::Titan:
        case sim::CharacterId::Quake:
            return ProjectileVisualStyle::SeismicCore;
        case sim::CharacterId::Zephyr:
            return ProjectileVisualStyle::VortexStar;
        case sim::CharacterId::Esper:
            return ProjectileVisualStyle::PsiOrb;
        case sim::CharacterId::Civic:
            return ProjectileVisualStyle::ArchitectPellet;
        case sim::CharacterId::Fluxo:
            return ProjectileVisualStyle::FluxPrism;
        default:
            break;
    }
    switch (anim_style) {
        case sim::AnimStyle::Rushdown:
            return ProjectileVisualStyle::PlasmaDart;
        case sim::AnimStyle::Spacie:
            return ProjectileVisualStyle::LaserLance;
        case sim::AnimStyle::Heavy:
        case sim::AnimStyle::Siege:
            return ProjectileVisualStyle::SeismicCore;
        case sim::AnimStyle::Floaty:
            return ProjectileVisualStyle::VortexStar;
        case sim::AnimStyle::Psychic:
            return ProjectileVisualStyle::PsiOrb;
        case sim::AnimStyle::Architect:
            return ProjectileVisualStyle::ArchitectPellet;
        case sim::AnimStyle::FluxHydro:
        case sim::AnimStyle::FluxBio:
        case sim::AnimStyle::FluxPyro:
            return ProjectileVisualStyle::FluxPrism;
        case sim::AnimStyle::Balanced:
        default:
            return ProjectileVisualStyle::CyberCrystal;
    }
}

std::vector<BackdropElement> compute_stage_backdrop_elements(
    sim::StageId id,
    float anim_time_sec) {
    const float t = std::isfinite(anim_time_sec) ? anim_time_sec : 0.0f;
    const StageVisualTheme theme = stage_visual_theme_for(id);
    std::vector<BackdropElement> out;
    out.reserve(16u);

    const std::array<float, 3> deep_base = {
        theme.under_base[0] * 0.78f,
        theme.under_base[1] * 0.78f,
        theme.under_base[2] * 0.78f,
    };

    switch (theme.backdrop_style) {
        case StageBackdropStyle::ForgeStruts: {
            // Twin overhead foundry reactor rings + distant deep ring + 4 brutalist foundry monoliths + rising ember/cyan motes
            for (float side : {-1.0f, 1.0f}) {
                out.push_back(BackdropElement{
                    BackdropShape::Ring, Vec3f{side * 12.0f, 12.2f, -19.5f}, Vec3f{5.8f, 5.8f, 1.0f},
                    0.52f + 0.08f * std::sin(t * 0.28f + side), 0.16f * std::cos(t * 0.22f), side * t * 0.18f,
                    deep_base, theme.accent_micro, 0.34f, 0.24f, 0.72f, 32u});
            }
            out.push_back(BackdropElement{
                BackdropShape::Ring, Vec3f{0.0f, 3.5f, -23.5f}, Vec3f{17.5f, 17.5f, 1.0f},
                -0.16f * std::cos(t * 0.20f), -0.18f * std::sin(t * 0.15f), -t * 0.10f,
                deep_base, theme.deck_rim, 0.24f, 0.20f, 0.78f, 40u});

            const std::array<float, 4> mxs = {-22.0f, -11.0f, 11.0f, 22.0f};
            for (int k = 0; k < 4; ++k) {
                const bool outer = (k == 0 || k == 3);
                const float z = outer ? -19.5f : -23.0f;
                const float h = outer ? 25.0f : 21.0f;
                const float pulse = 0.14f + 0.12f * (0.5f + 0.5f * std::sin(t * 0.9f + static_cast<float>(k) * 1.4f));
                out.push_back(BackdropElement{
                    BackdropShape::Monolith,
                    Vec3f{mxs[static_cast<std::size_t>(k)], 0.5f + std::sin(t * 0.25f + static_cast<float>(k)) * 0.28f, z},
                    Vec3f{outer ? 4.4f : 3.4f, h, outer ? 3.8f : 3.0f},
                    0.0f, (k < 2 ? 0.22f : -0.22f), 0.0f,
                    deep_base, theme.deck_rim, 1.0f, pulse, outer ? 0.74f : 0.80f, 40u});
                out.push_back(BackdropElement{
                    BackdropShape::ChamferBox,
                    Vec3f{mxs[static_cast<std::size_t>(k)], 2.0f, z + 1.95f},
                    Vec3f{0.34f, h * 0.52f, 0.22f},
                    0.0f, (k < 2 ? 0.22f : -0.22f), 0.0f,
                    theme.deck_rim, theme.deck_trim, 1.0f, 0.30f, outer ? 0.72f : 0.78f, 40u});
            }

            for (int m = 0; m < 6; ++m) {
                const float phase = static_cast<float>(m) * 4.7f;
                const float cycle = std::fmod(std::fabs(t * 1.15f + phase), 26.0f);
                const float mx = -22.0f + static_cast<float>(m) * 8.8f + std::sin(t * 0.45f + phase) * 1.6f;
                const float my = -10.0f + cycle;
                const float mz = -15.5f - static_cast<float>(m % 3) * 2.4f;
                const auto& mote_col = (m % 2 == 0) ? theme.accent_micro : theme.deck_rim;
                out.push_back(BackdropElement{
                    BackdropShape::Octa, Vec3f{mx, my, mz}, Vec3f{0.32f, 0.44f, 0.32f},
                    t * 0.4f, t * 0.7f + phase, 0.0f,
                    mote_col, theme.deck_trim, 1.0f, 0.48f, 0.72f, 40u});
            }
            break;
        }
        case StageBackdropStyle::FloatingIsle: {
            // Distant floating brutalist sky-spires bobbing out-of-phase + tilted luminous orbital halos
            const std::array<float, 5> sxs = {-22.0f, -11.5f, 0.0f, 11.5f, 22.0f};
            for (int k = 0; k < 5; ++k) {
                const float phase = static_cast<float>(k) * 1.35f;
                const float x = sxs[static_cast<std::size_t>(k)];
                const float base_y = (k % 2 == 0) ? 7.0f : 1.0f;
                const float bob = std::sin(t * 0.55f + phase) * 0.95f;
                const float z = -17.5f - static_cast<float>(k % 3) * 2.8f;
                out.push_back(BackdropElement{
                    BackdropShape::Spire,
                    Vec3f{x, base_y + bob, z},
                    (k % 2 == 0) ? Vec3f{3.2f, 9.6f, 3.0f} : Vec3f{2.4f, 6.8f, 2.4f},
                    0.0f, t * 0.16f + phase, 0.0f,
                    deep_base, (k % 2 == 0) ? theme.deck_rim : theme.accent_micro, 1.0f, 0.18f, 0.74f, 40u});
                if (k == 0 || k == 4) {
                    out.push_back(BackdropElement{
                        BackdropShape::Ring, Vec3f{x, base_y + bob + 0.6f, z}, Vec3f{4.2f, 4.2f, 1.0f},
                        0.55f, (k == 0 ? 0.32f : -0.32f), t * 0.20f,
                        deep_base, theme.accent_micro, 0.36f, 0.24f, 0.72f, 32u});
                }
            }
            // Subtle distant mist mountain silhouette ridge far behind
            for (int r = 0; r < 3; ++r) {
                const float rx = -24.0f + static_cast<float>(r) * 24.0f;
                out.push_back(BackdropElement{
                    BackdropShape::Spire, Vec3f{rx, -4.5f, -26.0f}, Vec3f{14.0f, 15.0f, 4.0f},
                    0.0f, 0.0f, 0.0f, deep_base, theme.deck_rim, 1.0f, 0.06f, 0.86f, 40u});
            }
            out.push_back(BackdropElement{
                BackdropShape::Ring, Vec3f{0.0f, 3.0f, -21.0f}, Vec3f{14.5f, 14.5f, 1.0f},
                0.36f + 0.06f * std::sin(t * 0.35f), 0.16f * std::cos(t * 0.25f), t * 0.14f,
                deep_base, theme.deck_rim, 0.30f, 0.22f, 0.76f, 40u});
            break;
        }
        case StageBackdropStyle::SynthFins: {
            // Iconic Hexgrid Core receding hexagonal tunnel rings (6 segments!) + overhead hex canopy + slanted neon pylons
            for (int r = 0; r < 3; ++r) {
                const float rf = static_cast<float>(r);
                out.push_back(BackdropElement{
                    BackdropShape::Ring,
                    Vec3f{0.0f, 3.2f + rf * 0.8f, -15.5f - rf * 4.2f},
                    Vec3f{10.8f + rf * 4.4f, 10.8f + rf * 4.4f, 1.0f},
                    0.10f * std::sin(t * 0.26f + rf),
                    0.12f * std::cos(t * 0.20f + rf * 1.1f),
                    (r % 2 == 0 ? 1.0f : -1.0f) * t * (0.10f - rf * 0.02f),
                    deep_base, (r == 1) ? theme.accent_micro : theme.deck_rim, 0.42f, 0.28f, 0.70f + rf * 0.04f, 6u});
            }
            // Overhead horizontal hexagonal halo crown
            out.push_back(BackdropElement{
                BackdropShape::Ring,
                Vec3f{0.0f, 13.0f, -20.5f},
                Vec3f{11.5f, 11.5f, 1.0f},
                0.44f, 0.0f, t * 0.08f,
                deep_base, theme.deck_rim, 0.40f, 0.26f, 0.74f, 6u});
            out.push_back(BackdropElement{
                BackdropShape::Ring,
                Vec3f{0.0f, 13.0f, -20.8f},
                Vec3f{7.2f, 7.2f, 1.0f},
                0.44f, 0.0f, -t * 0.12f,
                deep_base, theme.accent_micro, 0.38f, 0.26f, 0.74f, 6u});

            for (int k = 0; k < 6; ++k) {
                const float side = (k < 3) ? -1.0f : 1.0f;
                const int tier = k % 3;
                const float dist = 14.0f + static_cast<float>(tier) * 6.5f;
                const float pulse = 0.16f + 0.14f * (0.5f + 0.5f * std::sin(t * 1.05f + static_cast<float>(k) * 1.3f));
                out.push_back(BackdropElement{
                    BackdropShape::Monolith,
                    Vec3f{side * dist, 1.5f, -18.5f - static_cast<float>(tier) * 2.8f},
                    Vec3f{1.8f, 20.0f - static_cast<float>(tier) * 2.0f, 1.8f},
                    0.0f, 0.0f, side * -0.18f,
                    deep_base, (tier == 1) ? theme.accent_micro : theme.deck_rim, 1.0f, pulse, 0.74f + static_cast<float>(tier) * 0.03f, 40u});
            }
            break;
        }
        case StageBackdropStyle::CitadelPillars: {
            // Towering obsidian-prism obelisks + upward-climbing crimson conduit bands
            const std::array<float, 4> xs = {-23.0f, -10.5f, 10.5f, 23.0f};
            for (int k = 0; k < 4; ++k) {
                const bool outer = (k == 0 || k == 3);
                const float z = outer ? -18.5f : -23.5f;
                out.push_back(BackdropElement{
                    BackdropShape::Spire,
                    Vec3f{xs[static_cast<std::size_t>(k)], 2.0f, z},
                    Vec3f{outer ? 4.4f : 3.4f, outer ? 29.0f : 26.0f, outer ? 3.8f : 3.2f},
                    0.0f, 0.15f * static_cast<float>(k), 0.0f,
                    deep_base, theme.deck_rim, 1.0f, 0.10f, outer ? 0.74f : 0.80f, 40u});

                const float climb = std::fmod(std::fabs(t * 1.15f + static_cast<float>(k) * 3.8f), 13.0f) - 9.0f;
                const float band_w = outer ? 2.85f : 2.25f;
                out.push_back(BackdropElement{
                    BackdropShape::ChamferBox,
                    Vec3f{xs[static_cast<std::size_t>(k)], climb, z + 0.9f},
                    Vec3f{band_w, 0.42f, 1.4f},
                    0.0f, 0.0f, 0.0f,
                    theme.accent_micro, theme.deck_trim, 1.0f, 0.32f, outer ? 0.70f : 0.76f, 40u});
            }
            break;
        }
        case StageBackdropStyle::StarshipFleet: {
            // Gliding sculpted escort warships + colossal orbital drydock rings + drifting starfield beacons
            out.push_back(BackdropElement{
                BackdropShape::Ring, Vec3f{15.5f, 8.5f, -24.5f}, Vec3f{14.5f, 14.5f, 1.0f},
                0.22f, -0.20f, t * 0.07f,
                deep_base, theme.deck_rim, 0.34f, 0.22f, 0.78f, 36u});
            out.push_back(BackdropElement{
                BackdropShape::Ring, Vec3f{15.5f, 8.5f, -25.0f}, Vec3f{9.8f, 9.8f, 1.0f},
                0.22f, -0.20f, -t * 0.10f,
                deep_base, theme.deck_trim, 0.26f, 0.18f, 0.80f, 36u});
            for (int k = 0; k < 4; ++k) {
                const float kf = static_cast<float>(k);
                const float speed = (k % 2 == 0) ? 2.4f : -1.9f;
                const float raw_x = std::fmod(std::fabs(t * std::fabs(speed) + kf * 17.5f), 76.0f) - 38.0f;
                const float sx = (speed > 0.0f) ? raw_x : -raw_x;
                const float sy = 6.0f + static_cast<float>((k % 3) - 1) * 5.6f + std::sin(t * 0.55f + kf) * 0.45f;
                const float sz = -17.5f - kf * 2.2f;
                out.push_back(BackdropElement{
                    BackdropShape::Cruiser, Vec3f{sx, sy, sz}, Vec3f{6.2f, 1.55f, 2.5f},
                    0.0f, (speed > 0.0f) ? 0.0f : kPi, 0.0f,
                    deep_base, (k % 2 == 0) ? theme.deck_rim : theme.accent_micro, 1.0f, 0.18f, 0.76f, 40u});
            }
            for (int m = 0; m < 6; ++m) {
                const float mf = static_cast<float>(m);
                const float mx = std::fmod(std::fabs(t * 6.5f + mf * 12.5f), 72.0f) - 36.0f;
                out.push_back(BackdropElement{
                    BackdropShape::Octa, Vec3f{mx, -5.0f + mf * 4.2f, -15.5f - static_cast<float>(m % 2) * 3.0f},
                    Vec3f{0.26f, 0.26f, 0.26f}, t * 0.3f, t * 0.5f, 0.0f,
                    theme.deck_trim, theme.deck_rim, 1.0f, 0.46f, 0.74f, 40u});
            }
            break;
        }
        case StageBackdropStyle::NeonHighway: {
            // Layered brutalist cyberpunk skyline towers + pulsing neon sign strips + receding twin-lane traffic streaks
            const std::array<float, 6> txs = {-29.0f, -18.5f, -8.5f, 7.5f, 18.5f, 29.0f};
            for (int k = 0; k < 6; ++k) {
                const float kf = static_cast<float>(k);
                const float h = 21.0f + static_cast<float>((k * 5) % 4) * 4.0f;
                const float z = -20.5f - static_cast<float>(k % 2) * 3.8f;
                out.push_back(BackdropElement{
                    BackdropShape::Monolith, Vec3f{txs[static_cast<std::size_t>(k)], 3.0f, z},
                    Vec3f{4.2f + static_cast<float>(k % 2) * 1.1f, h, 3.2f}, 0.0f, 0.0f, 0.0f,
                    deep_base, (k % 2 == 0) ? theme.deck_rim : theme.accent_micro, 1.0f, 0.14f, 0.76f + static_cast<float>(k % 2) * 0.05f, 40u});
                const float band_y = 0.0f + std::fmod(std::fabs(t * 0.85f + kf * 3.9f), 14.0f);
                out.push_back(BackdropElement{
                    BackdropShape::ChamferBox, Vec3f{txs[static_cast<std::size_t>(k)], band_y, z + 1.85f},
                    Vec3f{4.0f, 0.38f, 0.28f}, 0.0f, 0.0f, 0.0f,
                    (k % 2 == 0) ? theme.deck_rim : theme.accent_micro, theme.deck_trim, 1.0f, 0.32f, 0.72f, 40u});
            }
            for (int c = 0; c < 4; ++c) {
                const float cf = static_cast<float>(c);
                const float dir = (c % 2 == 0) ? 1.0f : -1.0f;
                const float cx = (std::fmod(std::fabs(t * 11.5f + cf * 18.0f), 74.0f) - 37.0f) * dir;
                const float cy = (c % 2 == 0) ? 1.8f : 5.4f;
                out.push_back(BackdropElement{
                    BackdropShape::ChamferBox, Vec3f{cx, cy, -16.2f - static_cast<float>(c % 2) * 1.8f},
                    Vec3f{3.4f, 0.32f, 0.32f}, 0.0f, 0.0f, 0.0f,
                    (c % 2 == 0) ? theme.deck_rim : theme.accent_micro, theme.deck_trim, 1.0f, 0.32f, 0.72f, 40u});
            }
            break;
        }
        case StageBackdropStyle::CalderaVolcano: {
            // Jagged volcanic caldera peaks + secondary ridge + slow rising glowing ember prism motes
            const std::array<float, 5> pxs = {-27.0f, -13.5f, 0.0f, 13.5f, 27.0f};
            for (int k = 0; k < 5; ++k) {
                const bool main_peak = (k == 1 || k == 3);
                const float z = main_peak ? -21.5f : -25.0f;
                const float pulse = 0.12f + 0.10f * (0.5f + 0.5f * std::sin(t * 0.85f + static_cast<float>(k) * 1.5f));
                out.push_back(BackdropElement{
                    BackdropShape::Spire, Vec3f{pxs[static_cast<std::size_t>(k)], main_peak ? 3.0f : 1.0f, z},
                    Vec3f{main_peak ? 10.5f : 8.5f, main_peak ? 23.0f : 18.0f, 4.4f},
                    0.0f, 0.14f * (k % 2 == 0 ? 1.0f : -1.0f), 0.0f,
                    deep_base, theme.deck_rim, 1.0f, pulse, main_peak ? 0.76f : 0.82f, 40u});
            }
            for (int m = 0; m < 6; ++m) {
                const float mf = static_cast<float>(m);
                const float my = -10.0f + std::fmod(std::fabs(t * 2.0f + mf * 4.5f), 26.0f);
                const float mx = -20.0f + mf * 8.0f + std::sin(t * 0.7f + mf) * 1.8f;
                out.push_back(BackdropElement{
                    BackdropShape::Octa, Vec3f{mx, my, -15.5f - static_cast<float>(m % 3) * 2.0f},
                    Vec3f{0.34f, 0.46f, 0.34f}, t * 0.5f, t * 0.9f + mf, 0.0f,
                    (m % 2 == 0) ? theme.accent_micro : theme.deck_rim, theme.deck_trim, 1.0f, 0.46f, 0.72f, 40u});
            }
            break;
        }
        case StageBackdropStyle::CascadeCanyon: {
            // Terraced canyon cliff spires + distant falling mist ribbons + warm floating lantern prisms
            const std::array<float, 4> cxs = {-24.0f, -10.5f, 10.5f, 24.0f};
            for (int k = 0; k < 4; ++k) {
                const float z = -20.5f - static_cast<float>(k % 2) * 3.5f;
                out.push_back(BackdropElement{
                    BackdropShape::Spire, Vec3f{cxs[static_cast<std::size_t>(k)], 2.5f, z},
                    Vec3f{6.8f, 24.0f + static_cast<float>(k % 2) * 3.0f, 3.8f}, 0.0f, 0.16f * static_cast<float>(k), 0.0f,
                    deep_base, theme.deck_rim, 1.0f, 0.10f, 0.78f, 40u});
            }
            for (int w = 0; w < 4; ++w) {
                const float wf = static_cast<float>(w);
                const float wy = 16.0f - std::fmod(std::fabs(t * 3.8f + wf * 6.5f), 28.0f);
                const float wx = -3.8f + wf * 2.5f;
                out.push_back(BackdropElement{
                    BackdropShape::ChamferBox, Vec3f{wx, wy, -17.5f - static_cast<float>(w % 2) * 1.5f},
                    Vec3f{1.15f, 5.8f, 0.45f}, 0.0f, 0.0f, 0.0f,
                    theme.deck_rim, theme.deck_trim, 0.55f, 0.26f, 0.74f, 40u});
            }
            for (int l = 0; l < 4; ++l) {
                const float lf = static_cast<float>(l);
                const float lx = -19.5f + lf * 13.0f;
                const float ly = 7.0f + std::sin(t * 0.75f + lf * 2.0f) * 1.4f + static_cast<float>(l % 2) * 3.2f;
                out.push_back(BackdropElement{
                    BackdropShape::Octa, Vec3f{lx, ly, -16.0f - static_cast<float>(l % 2) * 2.0f},
                    Vec3f{0.44f, 0.62f, 0.44f}, 0.0f, t * 0.4f, 0.0f,
                    theme.accent_micro, theme.deck_trim, 1.0f, 0.48f, 0.70f, 40u});
            }
            break;
        }
        case StageBackdropStyle::BlueprintGrid:
        default: {
            // Clean slowly rotating steel-cyan & signal-amber drafting rings + sweeping scanline + technical monoliths
            out.push_back(BackdropElement{
                BackdropShape::Ring, Vec3f{0.0f, 3.0f, -16.5f}, Vec3f{13.0f, 13.0f, 1.0f},
                0.16f * std::sin(t * 0.28f), 0.22f * std::cos(t * 0.21f), t * 0.15f,
                deep_base, theme.deck_rim, 0.32f, 0.24f, 0.74f, 40u});
            out.push_back(BackdropElement{
                BackdropShape::Ring, Vec3f{0.0f, 3.0f, -21.5f}, Vec3f{18.5f, 18.5f, 1.0f},
                -0.18f * std::cos(t * 0.24f), -0.20f * std::sin(t * 0.17f), -t * 0.11f,
                deep_base, theme.accent_micro, 0.24f, 0.20f, 0.78f, 40u});

            const float scan_y = 3.0f + std::sin(t * 0.48f) * 11.0f;
            out.push_back(BackdropElement{
                BackdropShape::ChamferBox,
                Vec3f{0.0f, scan_y, -15.0f},
                Vec3f{48.0f, 0.22f, 0.22f},
                0.0f, 0.0f, 0.0f,
                theme.accent_micro, theme.deck_trim, 1.0f, 0.32f, 0.72f, 40u});

            for (float side : {-1.0f, 1.0f}) {
                out.push_back(BackdropElement{
                    BackdropShape::Monolith,
                    Vec3f{side * 22.0f, 2.0f, -22.0f},
                    Vec3f{2.8f, 24.0f, 2.6f},
                    0.0f, side * 0.25f, 0.0f,
                    deep_base, theme.deck_rim, 1.0f, 0.14f, 0.76f, 40u});
            }
            break;
        }
    }
    return out;
}

FighterSilhouetteSpec fighter_silhouette_for(sim::AnimStyle style) noexcept {
    FighterSilhouetteSpec s{};
    switch (style) {
        case sim::AnimStyle::Rushdown:
            // Striker: tall, lean aerodynamic V-taper, sharp knee greaves, swept helmet fin
            s.torso_rx = 0.23f;
            s.torso_rz = 0.27f;
            s.chest_rx = 0.34f;
            s.chest_rz = 0.45f;
            s.upper_arm_r = 0.11f;
            s.forearm_r = 0.10f;
            s.hand_scale = 0.20f;
            s.hand_boxy = false;
            s.thigh_r = 0.13f;
            s.shin_r = 0.125f;
            s.foot_len = 0.34f;
            s.foot_h = 0.11f;
            s.foot_w = 0.14f;
            s.foot_round = false;
            s.head_sx = 0.30f;
            s.head_sy = 0.32f;
            s.head_sz = 0.26f;
            s.visor_w = 0.24f;
            s.visor_h = 0.075f;
            s.shoulder_pad_scale = 0.16f;
            s.knee_guard = true;
            s.has_tail = false;
            s.round_core = false;
            s.accessory = HeadAccessory::SweptFin;
            return s;

        case sim::AnimStyle::Spacie:
            // Blitz: compact sci-fi flight jacket, twin ear/antenna fins, sleek tail
            s.torso_rx = 0.25f;
            s.torso_rz = 0.28f;
            s.chest_rx = 0.31f;
            s.chest_rz = 0.38f;
            s.upper_arm_r = 0.11f;
            s.forearm_r = 0.10f;
            s.hand_scale = 0.19f;
            s.hand_boxy = false;
            s.thigh_r = 0.13f;
            s.shin_r = 0.11f;
            s.foot_len = 0.27f;
            s.foot_h = 0.11f;
            s.foot_w = 0.14f;
            s.foot_round = false;
            s.head_sx = 0.31f;
            s.head_sy = 0.29f;
            s.head_sz = 0.29f;
            s.visor_w = 0.25f;
            s.visor_h = 0.08f;
            s.shoulder_pad_scale = 0.13f;
            s.knee_guard = false;
            s.has_tail = true;
            s.round_core = false;
            s.accessory = HeadAccessory::TwinEars;
            return s;

        case sim::AnimStyle::Floaty:
            // Zephyr: plump spherical body core, stubby rounded arms & mitts, oversized round shoes
            s.torso_rx = 0.38f;
            s.torso_rz = 0.40f;
            s.chest_rx = 0.44f;
            s.chest_rz = 0.46f;
            s.upper_arm_r = 0.095f;
            s.forearm_r = 0.095f;
            s.hand_scale = 0.21f;
            s.hand_boxy = false;
            s.thigh_r = 0.11f;
            s.shin_r = 0.10f;
            s.foot_len = 0.44f;
            s.foot_h = 0.21f;
            s.foot_w = 0.27f;
            s.foot_round = true;
            s.head_sx = 0.42f;
            s.head_sy = 0.42f;
            s.head_sz = 0.42f;
            s.visor_w = 0.30f;
            s.visor_h = 0.11f;
            s.shoulder_pad_scale = 0.0f;
            s.knee_guard = false;
            s.has_tail = false;
            s.round_core = true;
            s.accessory = HeadAccessory::RoundBody;
            return s;

        case sim::AnimStyle::Heavy:
            // Titan: massive barrel chest, hunched pauldrons, thick forearms, giant blocky fists & stompy boots
            s.torso_rx = 0.42f;
            s.torso_rz = 0.48f;
            s.chest_rx = 0.56f;
            s.chest_rz = 0.68f;
            s.upper_arm_r = 0.18f;
            s.forearm_r = 0.22f;
            s.hand_scale = 0.39f;
            s.hand_boxy = true;
            s.thigh_r = 0.21f;
            s.shin_r = 0.19f;
            s.foot_len = 0.38f;
            s.foot_h = 0.17f;
            s.foot_w = 0.24f;
            s.foot_round = false;
            s.head_sx = 0.38f;
            s.head_sy = 0.35f;
            s.head_sz = 0.38f;
            s.visor_w = 0.30f;
            s.visor_h = 0.085f;
            s.shoulder_pad_scale = 0.29f;
            s.knee_guard = true;
            s.has_tail = false;
            s.round_core = false;
            s.accessory = HeadAccessory::HeavyHorns;
            return s;

        case sim::AnimStyle::Siege:
            // Quake: stockier wide-plated armored siege golem, angular siege crown visor, broad pauldrons & boots
            s.torso_rx = 0.44f;
            s.torso_rz = 0.54f;
            s.chest_rx = 0.54f;
            s.chest_rz = 0.72f;
            s.upper_arm_r = 0.19f;
            s.forearm_r = 0.24f;
            s.hand_scale = 0.40f;
            s.hand_boxy = true;
            s.thigh_r = 0.22f;
            s.shin_r = 0.21f;
            s.foot_len = 0.40f;
            s.foot_h = 0.18f;
            s.foot_w = 0.26f;
            s.foot_round = false;
            s.head_sx = 0.39f;
            s.head_sy = 0.32f;
            s.head_sz = 0.40f;
            s.visor_w = 0.33f;
            s.visor_h = 0.070f;
            s.shoulder_pad_scale = 0.33f;
            s.knee_guard = true;
            s.has_tail = false;
            s.round_core = false;
            s.accessory = HeadAccessory::SiegeCrown;
            return s;

        case sim::AnimStyle::Psychic:
            // Esper (Concept A): compact agile psychic prodigy, cyber baseball cap, Psi-Halo, wrist rings, cyber sneakers
            s.torso_rx = 0.23f;
            s.torso_rz = 0.27f;
            s.chest_rx = 0.30f;
            s.chest_rz = 0.38f;
            s.upper_arm_r = 0.105f;
            s.forearm_r = 0.098f;
            s.hand_scale = 0.185f;
            s.hand_boxy = false;
            s.thigh_r = 0.125f;
            s.shin_r = 0.112f;
            s.foot_len = 0.34f;
            s.foot_h = 0.118f;
            s.foot_w = 0.156f;
            s.foot_round = false;
            s.head_sx = 0.30f;
            s.head_sy = 0.30f;
            s.head_sz = 0.29f;
            s.visor_w = 0.24f;
            s.visor_h = 0.085f;
            s.shoulder_pad_scale = 0.11f;
            s.knee_guard = true;
            s.has_tail = false;
            s.round_core = false;
            s.accessory = HeadAccessory::CyberCap;
            return s;

        case sim::AnimStyle::Architect:
            // Civic (Concept B): compact urban architect, hard-hat dome + glowing visor brim, collared vest, chunky boots
            s.torso_rx = 0.24f;
            s.torso_rz = 0.28f;
            s.chest_rx = 0.30f;
            s.chest_rz = 0.38f;
            s.upper_arm_r = 0.105f;
            s.forearm_r = 0.115f;
            s.hand_scale = 0.195f;
            s.hand_boxy = false;
            s.thigh_r = 0.125f;
            s.shin_r = 0.115f;
            s.foot_len = 0.36f;
            s.foot_h = 0.138f;
            s.foot_w = 0.174f;
            s.foot_round = false;
            s.head_sx = 0.34f;
            s.head_sy = 0.33f;
            s.head_sz = 0.34f;
            s.visor_w = 0.26f;
            s.visor_h = 0.085f;
            s.shoulder_pad_scale = 0.11f;
            s.knee_guard = true;
            s.has_tail = false;
            s.round_core = false;
            s.accessory = HeadAccessory::HardHat;
            return s;

        case sim::AnimStyle::FluxHydro:
            // Fluxo Hydro Stance (~1.55u compact crouched speedster)
            s.torso_rx = 0.21f;
            s.torso_rz = 0.24f;
            s.chest_rx = 0.28f;
            s.chest_rz = 0.35f;
            s.upper_arm_r = 0.095f;
            s.forearm_r = 0.095f;
            s.hand_scale = 0.175f;
            s.hand_boxy = false;
            s.thigh_r = 0.115f;
            s.shin_r = 0.105f;
            s.foot_len = 0.34f;
            s.foot_h = 0.120f;
            s.foot_w = 0.146f;
            s.foot_round = false;
            s.head_sx = 0.29f;
            s.head_sy = 0.29f;
            s.head_sz = 0.27f;
            s.visor_w = 0.23f;
            s.visor_h = 0.075f;
            s.shoulder_pad_scale = 0.12f;
            s.knee_guard = true;
            s.has_tail = false;
            s.round_core = false;
            s.accessory = HeadAccessory::HydroFins;
            return s;

        case sim::AnimStyle::FluxBio:
            // Fluxo Bio Stance (~1.76u poised midrange whip-zoner)
            s.torso_rx = 0.24f;
            s.torso_rz = 0.28f;
            s.chest_rx = 0.32f;
            s.chest_rz = 0.40f;
            s.upper_arm_r = 0.11f;
            s.forearm_r = 0.105f;
            s.hand_scale = 0.195f;
            s.hand_boxy = false;
            s.thigh_r = 0.13f;
            s.shin_r = 0.12f;
            s.foot_len = 0.36f;
            s.foot_h = 0.132f;
            s.foot_w = 0.162f;
            s.foot_round = false;
            s.head_sx = 0.31f;
            s.head_sy = 0.31f;
            s.head_sz = 0.29f;
            s.visor_w = 0.25f;
            s.visor_h = 0.080f;
            s.shoulder_pad_scale = 0.20f;
            s.knee_guard = true;
            s.has_tail = false;
            s.round_core = false;
            s.accessory = HeadAccessory::BioPetals;
            return s;

        case sim::AnimStyle::FluxPyro:
            // Fluxo Pyro Stance (~2.08u towering broad-shouldered winged heavy)
            s.torso_rx = 0.36f;
            s.torso_rz = 0.44f;
            s.chest_rx = 0.48f;
            s.chest_rz = 0.62f;
            s.upper_arm_r = 0.17f;
            s.forearm_r = 0.20f;
            s.hand_scale = 0.32f;
            s.hand_boxy = true;
            s.thigh_r = 0.19f;
            s.shin_r = 0.175f;
            s.foot_len = 0.42f;
            s.foot_h = 0.165f;
            s.foot_w = 0.225f;
            s.foot_round = false;
            s.head_sx = 0.36f;
            s.head_sy = 0.35f;
            s.head_sz = 0.35f;
            s.visor_w = 0.29f;
            s.visor_h = 0.085f;
            s.shoulder_pad_scale = 0.28f;
            s.knee_guard = true;
            s.has_tail = false;
            s.round_core = false;
            s.accessory = HeadAccessory::PyroHorns;
            return s;

        case sim::AnimStyle::Balanced:
        default:
            // Vanguard: athletic armored hero, crested visor helmet, mid gloves & boots
            s.torso_rx = 0.28f;
            s.torso_rz = 0.33f;
            s.chest_rx = 0.36f;
            s.chest_rz = 0.46f;
            s.upper_arm_r = 0.13f;
            s.forearm_r = 0.12f;
            s.hand_scale = 0.22f;
            s.hand_boxy = false;
            s.thigh_r = 0.15f;
            s.shin_r = 0.13f;
            s.foot_len = 0.30f;
            s.foot_h = 0.13f;
            s.foot_w = 0.16f;
            s.foot_round = false;
            s.head_sx = 0.33f;
            s.head_sy = 0.33f;
            s.head_sz = 0.31f;
            s.visor_w = 0.26f;
            s.visor_h = 0.09f;
            s.shoulder_pad_scale = 0.17f;
            s.knee_guard = false;
            s.has_tail = false;
            s.round_core = false;
            s.accessory = HeadAccessory::Crest;
            return s;
    }
}

RoundCoreLayout compute_round_core_layout(const FighterSilhouetteSpec& sil, float mod) noexcept {
    const float core_r = (sil.chest_rx > 0.05f ? sil.chest_rx * 1.045f : 0.46f) * mod;
    RoundCoreLayout out{};
    out.core_offset_y = -0.06f * mod;
    out.radius_x = core_r * 1.06f;
    out.radius_y = core_r * 1.02f;
    out.radius_z = core_r * 1.04f;
    out.visor_rel_y = 0.11f * mod;
    out.visor_depth_x = 0.11f * mod;
    // Front face clears radius_x by ~0.04*mod while back face stays embedded even at outer corners.
    out.visor_center_x = out.radius_x * 0.97f;
    return out;
}

Vec3f clamp_round_core_floating_hand(
    Vec3f chest_pos,
    Vec3f raw_hand_pos,
    Vec3f side_axis,
    float side_sign,
    float orb_radius,
    float clearance_pad) noexcept {
    const float min_r = std::max(0.0f, orb_radius) + std::max(0.0f, clearance_pad);
    const Vec3f v = sub(raw_hand_pos, chest_pos);
    const float d = len_v(v);
    if (d >= min_r) {
        return raw_hand_pos;
    }
    Vec3f dir{};
    if (d >= 1e-3f) {
        dir = scale_v(v, 1.0f / d);
    } else {
        const float s_len = len_v(side_axis);
        const float sgn = (side_sign < 0.0f) ? -1.0f : 1.0f;
        if (s_len >= 1e-4f) {
            dir = scale_v(side_axis, sgn / s_len);
        } else {
            dir = Vec3f{0.0f, 0.0f, sgn};
        }
    }
    return add(chest_pos, scale_v(dir, min_r));
}

std::array<float, 3> fighter_hand_draw_scale(const FighterSilhouetteSpec& sil, float mod) noexcept {
    const float hs = sil.hand_scale * mod;
    if (sil.hand_boxy) {
        return {hs * 1.12f, hs * 0.98f, hs * 1.02f};
    }
    // unit_sphere_ has radius 1.0 (diameter 2.0), so half-extent yields full diameter == hs.
    const float r = hs * 0.50f;
    return {r, r, r};
}

std::array<float, 3> fighter_foot_draw_scale(const FighterSilhouetteSpec& sil, float mod) noexcept {
    const float fl = sil.foot_len * mod;
    const float fh = sil.foot_h * mod;
    const float fw = sil.foot_w * mod;
    if (sil.foot_round) {
        // unit_sphere_ has diameter 2.0, so half-extents match full (fl, fh, fw).
        return {fl * 0.50f, fh * 0.50f, fw * 0.50f};
    }
    return {fl, fh, fw};
}

Vec3f transform_bone_local_point(const RenderBoneTransform& bt, Vec3f local_pt) noexcept {
    const auto& r = bt.rot;
    return Vec3f{
        bt.pos.x + r[0] * local_pt.x + r[1] * local_pt.y + r[2] * local_pt.z,
        bt.pos.y + r[3] * local_pt.x + r[4] * local_pt.y + r[5] * local_pt.z,
        bt.pos.z + r[6] * local_pt.x + r[7] * local_pt.y + r[8] * local_pt.z,
    };
}

RenderBoneTransform compute_builtin_blaster_transform(
    const RenderBoneTransform& anchor_bt,
    Vec3f jitter,
    float mod,
    bool holstered) noexcept {
    const Vec3f base_off = holstered
                               ? Vec3f{-0.04f * mod, -0.02f * mod, 0.20f * mod}
                               : Vec3f{0.10f * mod, 0.01f * mod, 0.06f * mod};
    const float pitch_rad = holstered ? -1.28f : 0.0f;
    const float cp = std::cos(pitch_rad);
    const float sp = std::sin(pitch_rad);
    const auto& r = anchor_bt.rot;

    RenderBoneTransform out{};
    out.pos = Vec3f{
        anchor_bt.pos.x + jitter.x + r[0] * base_off.x + r[1] * base_off.y + r[2] * base_off.z,
        anchor_bt.pos.y + jitter.y + r[3] * base_off.x + r[4] * base_off.y + r[5] * base_off.z,
        anchor_bt.pos.z + jitter.z + r[6] * base_off.x + r[7] * base_off.y + r[8] * base_off.z,
    };
    // Right-multiply orthonormal basis by Rz(pitch_rad) BEFORE any non-uniform part scale (zero shear).
    out.rot = {
        r[0] * cp + r[1] * sp, -r[0] * sp + r[1] * cp, r[2],
        r[3] * cp + r[4] * sp, -r[3] * sp + r[4] * cp, r[5],
        r[6] * cp + r[7] * sp, -r[6] * sp + r[7] * cp, r[8],
    };
    return out;
}

std::array<float, 4> player_accent_color(std::size_t slot) noexcept {
    static constexpr std::array<std::array<float, 4>, 6> kPalette = {{
        {0.133f, 0.827f, 0.933f, 1.0f},  // P1 Cyan (#22D3EE)
        {0.961f, 0.620f, 0.043f, 1.0f},  // P2 Amber (#F59E0B)
        {0.925f, 0.282f, 0.600f, 1.0f},  // P3 Magenta (#EC4899)
        {0.518f, 0.800f, 0.086f, 1.0f},  // P4 Lime (#84CC16)
        {0.659f, 0.333f, 0.969f, 1.0f},  // P5 Violet (#A855F7)
        {0.984f, 0.443f, 0.522f, 1.0f},  // P6 Coral (#FB7185)
    }};
    return kPalette[slot % kPalette.size()];
}

std::array<float, 4> character_signature_accent(sim::CharacterId cid) noexcept {
    switch (cid) {
        case sim::CharacterId::Base:    return {0.961f, 0.620f, 0.043f, 1.0f};  // Vanguard Amber-Orange (#F59E0B)
        case sim::CharacterId::Striker: return {0.957f, 0.247f, 0.369f, 1.0f};  // Striker Crimson-Rose (#F43F5E)
        case sim::CharacterId::Blitz:   return {0.133f, 0.827f, 0.933f, 1.0f};  // Blitz Electric Cyan (#22D3EE)
        case sim::CharacterId::Zephyr:  return {0.925f, 0.282f, 0.600f, 1.0f};  // Zephyr Magenta-Pink (#EC4899)
        case sim::CharacterId::Titan:   return {0.980f, 0.780f, 0.140f, 1.0f};  // Titan Juggernaut Gold (#FAC724)
        case sim::CharacterId::Quake:   return {0.659f, 0.333f, 0.969f, 1.0f};  // Quake Citadel Violet (#A855F7)
        case sim::CharacterId::Esper:   return {0.133f, 0.898f, 0.545f, 1.0f};  // Esper Emerald-Mint (#22E58B)
        case sim::CharacterId::Civic:   return {0.706f, 0.973f, 0.165f, 1.0f};  // Civic Electric Chartreuse-Lime (#B4F82A)
        case sim::CharacterId::Fluxo:   return {0.231f, 0.510f, 0.965f, 1.0f};  // Fluxo Electric Prism-Azure (#3B82F6)
        default:                        return {0.580f, 0.680f, 0.820f, 1.0f};  // Custom Steel-Cyan
    }
}

uint32_t TelemetryRenderer::fighter_portrait_gl_tex(sim::CharacterId cid) const noexcept {
    const std::size_t idx = static_cast<std::size_t>(cid);
    if (idx >= kPortraitCount) {
        return 0u;
    }
    return fighter_portrait_tex_[idx];
}

uint32_t TelemetryRenderer::stage_thumb_gl_tex(sim::StageId sid) const noexcept {
    const std::size_t idx = static_cast<std::size_t>(sid);
    if (idx >= kStageThumbCount) {
        return 0u;
    }
    return stage_thumb_tex_[idx];
}

RenderSkeletonPose interpolate_fighter_pose(
    const sim::FighterState& prev,
    const sim::FighterState& curr,
    const sim::SimRules& rules,
    float alpha,
    uint16_t idle_phase_offset,
    sim::StageId stage_id) noexcept {
    const float a = std::isfinite(alpha) ? std::clamp(alpha, 0.0f, 1.0f) : 1.0f;
    const Vec3f curr_root{to_f(curr.pos.x), to_f(curr.pos.y), 0.0f};
    const Vec3f prev_root{to_f(prev.pos.x), to_f(prev.pos.y), 0.0f};
    const Vec3f delta = sub(curr_root, prev_root);
    const float dist_sq = delta.x * delta.x + delta.y * delta.y;

    constexpr float kTeleportDist = 2.5f;
    const bool teleport_guard =
        (a >= 0.9999f) ||
        (prev.active == 0u) ||
        (curr.active == 0u) ||
        (prev.action_state == sim::ActionState::Inactive) ||
        (curr.action_state == sim::ActionState::Inactive) ||
        (prev.character_id != curr.character_id) ||
        (curr.character_id == sim::CharacterId::Fluxo && sim::fluxo_form(prev) != sim::fluxo_form(curr)) ||
        (curr.action_state == sim::ActionState::Respawn && prev.action_state != sim::ActionState::Respawn) ||
        (curr.action_state == sim::ActionState::LedgeHang && prev.action_state != sim::ActionState::LedgeHang) ||
        (dist_sq > kTeleportDist * kTeleportDist);

    const sim::StageDef& stage = rules.stage(stage_id);
    const sim::SkeletonWorldPose curr_pose = sim::sample_fighter_pose(curr, rules, idle_phase_offset);
    if (teleport_guard) {
        RenderSkeletonPose out = to_render_pose(curr_pose, curr_root, true);
        apply_grounded_foot_ik(out, curr, rules, stage);
        return out;
    }

    const sim::SkeletonWorldPose prev_pose = sim::sample_fighter_pose(prev, rules, idle_phase_offset);
    RenderSkeletonPose out{};
    out.root_pos = lerp_v(prev_root, curr_root, a);
    out.snapped = false;
    const bool facing_flipped = (prev.facing != curr.facing);
    for (std::size_t b = 0; b < sim::kBoneCount; ++b) {
        out.bones[b].pos = lerp_v(to_v3(prev_pose.bones[b].pos), to_v3(curr_pose.bones[b].pos), a);
        if (facing_flipped) {
            out.bones[b].rot = mat3_to_float(curr_pose.bones[b].rot);
        } else {
            out.bones[b].rot = interpolate_rot3(prev_pose.bones[b].rot, curr_pose.bones[b].rot, a);
        }
    }
    apply_grounded_foot_ik(out, curr, rules, stage);
    return out;
}

Vec3f interpolate_projectile_pos(
    const sim::ProjectileState& prev,
    const sim::ProjectileState& curr,
    float alpha) noexcept {
    const float a = std::isfinite(alpha) ? std::clamp(alpha, 0.0f, 1.0f) : 1.0f;
    const Vec3f curr_p{to_f(curr.pos.x), to_f(curr.pos.y), 0.0f};
    if (a >= 0.9999f || prev.active == 0u || curr.active == 0u ||
        prev.owner != curr.owner || prev.move_id != curr.move_id) {
        return curr_p;
    }
    const Vec3f prev_p{to_f(prev.pos.x), to_f(prev.pos.y), 0.0f};
    const Vec3f d = sub(curr_p, prev_p);
    constexpr float kTeleportDist = 2.5f;
    if (d.x * d.x + d.y * d.y > kTeleportDist * kTeleportDist) {
        return curr_p;
    }
    return lerp_v(prev_p, curr_p, a);
}

TelemetryRenderer::~TelemetryRenderer() {
    shutdown();
}

bool TelemetryRenderer::init() {
    shutdown();

    solid_prog_ = link_program(kSolidVS, kSolidFS);
    line_prog_ = link_program(kLineVS, kLineFS);
    sky_prog_ = link_program(kFullscreenVS, kSkyFS);
    if (solid_prog_ == 0u || line_prog_ == 0u || sky_prog_ == 0u) {
        shutdown();
        return false;
    }

    u_solid_vp_ = gl::GetUniformLocation(solid_prog_, "uViewProj");
    u_solid_model_ = gl::GetUniformLocation(solid_prog_, "uModel");
    u_solid_cam_ = gl::GetUniformLocation(solid_prog_, "uCamPos");
    u_solid_base_ = gl::GetUniformLocation(solid_prog_, "uBaseColor");
    u_solid_rim_ = gl::GetUniformLocation(solid_prog_, "uRimColor");
    u_solid_alpha_ = gl::GetUniformLocation(solid_prog_, "uAlpha");
    u_solid_spec_ = gl::GetUniformLocation(solid_prog_, "uSpecStrength");
    u_solid_emissive_ = gl::GetUniformLocation(solid_prog_, "uEmissive");
    u_solid_fog_weight_ = gl::GetUniformLocation(solid_prog_, "uFogWeight");
    u_solid_sky_zenith_ = gl::GetUniformLocation(solid_prog_, "uSkyZenith");
    u_solid_sky_horizon_ = gl::GetUniformLocation(solid_prog_, "uSkyHorizon");
    u_solid_sky_abyss_ = gl::GetUniformLocation(solid_prog_, "uSkyAbyss");
    u_solid_key_dir_ = gl::GetUniformLocation(solid_prog_, "uKeyLightDir");
    u_solid_key_col_ = gl::GetUniformLocation(solid_prog_, "uKeyLightColor");
    u_solid_bounce_col_ = gl::GetUniformLocation(solid_prog_, "uBounceColor");
    u_solid_facet_contrast_ = gl::GetUniformLocation(solid_prog_, "uFacetContrast");
    u_solid_bloom_boost_ = gl::GetUniformLocation(solid_prog_, "uBloomBoost");
    u_line_vp_ = gl::GetUniformLocation(line_prog_, "uViewProj");

    u_sky_zenith_ = gl::GetUniformLocation(sky_prog_, "uSkyZenith");
    u_sky_horizon_ = gl::GetUniformLocation(sky_prog_, "uSkyHorizon");
    u_sky_abyss_ = gl::GetUniformLocation(sky_prog_, "uSkyAbyss");
    u_sky_glow_ = gl::GetUniformLocation(sky_prog_, "uHorizonGlow");
    u_sky_glow_strength_ = gl::GetUniformLocation(sky_prog_, "uGlowStrength");

    // Unconditionally create empty_vao_ so fullscreen sky gradient works in both HDR bloom and direct backbuffer fallback
    gl::GenVertexArrays(1, &empty_vao_);

    if (gl_bloom_fbo_supported()) {
        blur_prog_ = link_program(kFullscreenVS, kBlurFS);
        composite_prog_ = link_program(kFullscreenVS, kCompositeFS);
        if (blur_prog_ != 0u && composite_prog_ != 0u) {
            u_blur_tex_ = gl::GetUniformLocation(blur_prog_, "uTex");
            u_blur_texel_ = gl::GetUniformLocation(blur_prog_, "uTexelOffset");
            u_comp_scene_ = gl::GetUniformLocation(composite_prog_, "uSceneTex");
            u_comp_bloom_ = gl::GetUniformLocation(composite_prog_, "uBloomTex");
            u_comp_strength_ = gl::GetUniformLocation(composite_prog_, "uBloomStrength");
        }
    }

    auto upload_mesh = [](const std::vector<MeshVertex>& verts) -> Mesh {
        Mesh m{};
        m.vertex_count = static_cast<int>(verts.size());
        gl::GenVertexArrays(1, &m.vao);
        gl::GenBuffers(1, &m.vbo);
        gl::BindVertexArray(m.vao);
        gl::BindBuffer(GL_ARRAY_BUFFER, m.vbo);
        gl::BufferData(
            GL_ARRAY_BUFFER,
            static_cast<GLsizeiptr>(verts.size() * sizeof(MeshVertex)),
            verts.data(),
            GL_STATIC_DRAW);
        gl::EnableVertexAttribArray(0);
        gl::VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(MeshVertex), nullptr);
        gl::EnableVertexAttribArray(1);
        gl::VertexAttribPointer(
            1, 3, GL_FLOAT, GL_FALSE, sizeof(MeshVertex),
            reinterpret_cast<const void*>(sizeof(float) * 3));
        gl::BindVertexArray(0);
        return m;
    };

    unit_box_ = upload_mesh(build_unit_box_mesh());
    unit_prism_ = upload_mesh(build_unit_prism_mesh());
    unit_sphere_ = upload_mesh(build_unit_sphere_mesh());
    unit_octa_ = upload_mesh(build_unit_octa_mesh());
    unit_taper_ = upload_mesh(build_unit_taper_mesh());
    chamfer_box_ = upload_mesh(build_chamfer_box_mesh());
    bevel_slab_ = upload_mesh(build_bevel_slab_mesh());
    faceted_armor_ = upload_mesh(build_faceted_armor_mesh());
    hex_shield_ = upload_mesh(build_hex_shield_mesh());
    unit_wedge_ = upload_mesh(build_unit_wedge_mesh());
    backdrop_monolith_ = upload_mesh(build_backdrop_monolith_mesh());
    backdrop_spire_ = upload_mesh(build_backdrop_spire_mesh());
    backdrop_cruiser_ = upload_mesh(build_backdrop_cruiser_mesh());

    // Upload all 8 sculpted Brutalist Prism archetype kits + copied headgear kits
    auto upload_submeshes = [&](const std::vector<SculptedSubMesh>& src) {
        std::vector<GpuSculptedSubMesh> dst;
        dst.reserve(src.size());
        for (const SculptedSubMesh& sm : src) {
            if (sm.vertices.empty()) {
                continue;
            }
            dst.push_back(GpuSculptedSubMesh{
                upload_mesh(sm.vertices),
                static_cast<uint8_t>(sm.role),
                sm.spec_strength,
                sm.emissive,
            });
        }
        return dst;
    };

    for (std::size_t s = 0u; s < kBuiltInArchetypeCount; ++s) {
        const sim::AnimStyle style = static_cast<sim::AnimStyle>(s);
        const ArchetypeMeshKitData cpu = build_archetype_mesh_kit(style);
        GpuArchetypeKit& gpu = fighter_kits_[s];
        gpu.head = upload_submeshes(cpu.head);
        gpu.head_accessory = upload_submeshes(cpu.head_accessory);
        gpu.chest = upload_submeshes(cpu.chest);
        gpu.back_gear = upload_submeshes(cpu.back_gear);
        gpu.pelvis = upload_submeshes(cpu.pelvis);
        gpu.tail = upload_submeshes(cpu.tail);
        gpu.pauldron_l = upload_submeshes(cpu.pauldron_l);
        gpu.pauldron_r = upload_submeshes(cpu.pauldron_r);
        gpu.upper_arm = upload_submeshes(cpu.upper_arm);
        gpu.forearm = upload_submeshes(cpu.forearm);
        gpu.hand = upload_submeshes(cpu.hand);
        gpu.thigh = upload_submeshes(cpu.thigh);
        gpu.knee_guard = upload_submeshes(cpu.knee_guard);
        gpu.shin = upload_submeshes(cpu.shin);
        gpu.foot = upload_submeshes(cpu.foot);

        copied_gear_round_[s] = upload_submeshes(build_copied_headgear_meshes(style, true));
        copied_gear_std_[s] = upload_submeshes(build_copied_headgear_meshes(style, false));
    }

    // Upload all 8 sculpted Brutalist Prism item mesh kits (Pass 6.3)
    for (std::size_t k = 1u; k < sim::kItemKindCount; ++k) {
        const ItemMeshKitData cpu = build_item_mesh_kit(static_cast<sim::ItemKind>(k));
        GpuItemKit& gpu = item_kits_[k];
        gpu.parts = upload_submeshes(cpu.parts);
        gpu.accent_rgb = cpu.accent_rgb;
        gpu.emissive_rgb = cpu.emissive_rgb;
    }

    // Upload all Brutalist Prism stage architecture, playable trim, and sculpted hazard kits (Pass 6.4)
    auto upload_stage_submeshes = [&](const StageArchKitData& src) {
        std::vector<GpuStageSubMesh> dst;
        dst.reserve(src.parts.size());
        for (const StageSubMesh& sm : src.parts) {
            if (sm.vertices.empty()) {
                continue;
            }
            dst.push_back(GpuStageSubMesh{
                upload_mesh(sm.vertices),
                static_cast<uint8_t>(sm.role),
                sm.custom_base,
                sm.custom_rim,
                sm.spec_strength,
                sm.emissive,
                sm.facet_contrast,
                sm.bloom_boost,
                sm.alpha,
                sm.additive,
            });
        }
        return dst;
    };
    for (std::size_t st = 0u; st < stage_arch_kits_.size(); ++st) {
        stage_arch_kits_[st] = upload_stage_submeshes(build_stage_arch_kit(static_cast<StageBackdropStyle>(st)));
    }
    platform_endcap_kit_ = upload_stage_submeshes(build_platform_endcap_kit());
    platform_arch_truss_kit_ = upload_stage_submeshes(build_platform_arch_truss_kit());
    ledge_cap_kit_ = upload_stage_submeshes(build_ledge_cap_kit());
    for (std::size_t hk = 0u; hk < hazard_kits_.size(); ++hk) {
        hazard_kits_[hk] = upload_stage_submeshes(build_hazard_mesh_kit(static_cast<StageHazardVisualKind>(hk)));
    }

    // 5. Dynamic line batch VAO/VBO
    gl::GenVertexArrays(1, &line_vao_);
    gl::GenBuffers(1, &line_vbo_);
    gl::BindVertexArray(line_vao_);
    gl::BindBuffer(GL_ARRAY_BUFFER, line_vbo_);
    line_vbo_capacity_ = 4096u;
    gl::BufferData(
        GL_ARRAY_BUFFER,
        static_cast<GLsizeiptr>(line_vbo_capacity_ * sizeof(LineVertex)),
        nullptr,
        GL_DYNAMIC_DRAW);
    gl::EnableVertexAttribArray(0);
    gl::VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(LineVertex), nullptr);
    gl::EnableVertexAttribArray(1);
    gl::VertexAttribPointer(
        1, 4, GL_FLOAT, GL_FALSE, sizeof(LineVertex),
        reinterpret_cast<const void*>(sizeof(float) * 3));
    gl::BindVertexArray(0);

    generate_thumbnails();
    return true;
}

void TelemetryRenderer::destroy_thumbnails() noexcept {
    for (uint32_t& tex : fighter_portrait_tex_) {
        if (tex != 0u) {
            glDeleteTextures(1, &tex);
            tex = 0u;
        }
    }
    for (uint32_t& tex : stage_thumb_tex_) {
        if (tex != 0u) {
            glDeleteTextures(1, &tex);
            tex = 0u;
        }
    }
    thumbnails_ready_ = false;
}

void TelemetryRenderer::generate_thumbnails() {
    destroy_thumbnails();
    if (solid_prog_ == 0u || sky_prog_ == 0u || !gl_bloom_fbo_supported()) {
        return;
    }

    GLint prev_fbo = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prev_fbo);
    GLint prev_vp[4] = {0, 0, 0, 0};
    glGetIntegerv(GL_VIEWPORT, prev_vp);
    const bool prev_scissor = (glIsEnabled(GL_SCISSOR_TEST) != GL_FALSE);
    const bool prev_depth = (glIsEnabled(GL_DEPTH_TEST) != GL_FALSE);
    const bool prev_blend = (glIsEnabled(GL_BLEND) != GL_FALSE);

    glDisable(GL_SCISSOR_TEST);
    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);

    uint32_t thumb_fbo = 0u;
    uint32_t thumb_rbo = 0u;
    gl::GenFramebuffers(1, &thumb_fbo);
    gl::GenRenderbuffers(1, &thumb_rbo);

    auto make_rgba8_tex = [](int w, int h) -> uint32_t {
        uint32_t tex = 0u;
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        return tex;
    };

    const sim::SimRules& rules = sim::default_rules();
    const RenderOverlays no_ov{};
    const EditorVisualHighlights no_hi{};
    const GLenum draw_buf0[1] = {GL_COLOR_ATTACHMENT0};
    bool all_ok = true;

    // 1. Render 9 Fighter Portraits (256x256 RGBA8)
    constexpr int kPortW = 256;
    constexpr int kPortH = 256;
    gl::BindFramebuffer(GL_FRAMEBUFFER, thumb_fbo);
    gl::BindRenderbuffer(GL_RENDERBUFFER, thumb_rbo);
    gl::RenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, kPortW, kPortH);
    gl::FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, thumb_rbo);
    gl::DrawBuffers(1, draw_buf0);

    for (std::size_t c = 0u; c < kPortraitCount; ++c) {
        const sim::CharacterId cid = static_cast<sim::CharacterId>(c);
        fighter_portrait_tex_[c] = make_rgba8_tex(kPortW, kPortH);
        gl::FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fighter_portrait_tex_[c], 0);
        if (gl::CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            all_ok = false;
            continue;
        }
        sim::GameState st{};
        st.active_player_count = 1u;
        st.stage.stage_id = 0u;
        st.stage.hazards_enabled = 0u;
        st.stage.ultimates_enabled = 0u;
        auto& f = st.fighters[0];
        f.active = 1u;
        f.character_id = cid;
        f.action_state = sim::ActionState::Idle;
        f.facing = 1;
        f.grounded = 1u;
        f.stocks = 3u;
        f.pos = sim::Vec2::zero();
        f.state_frame = 0u;

        CameraConfig ccfg{};
        ccfg.orbit_mode = true;
        ccfg.orbit_yaw_rad = 0.50f;
        ccfg.orbit_pitch_rad = 0.14f;
        if (cid == sim::CharacterId::Zephyr) {
            ccfg.orbit_target = Vec3f{0.0f, 0.58f, 0.0f};
            ccfg.orbit_distance = 2.85f;
        } else if (cid == sim::CharacterId::Titan || cid == sim::CharacterId::Quake) {
            ccfg.orbit_target = Vec3f{0.0f, 1.12f, 0.0f};
            ccfg.orbit_distance = 4.45f;
        } else if (cid == sim::CharacterId::Esper) {
            ccfg.orbit_target = Vec3f{-0.06f, 0.96f, 0.0f};
            ccfg.orbit_distance = 3.65f;
        } else if (cid == sim::CharacterId::Civic) {
            ccfg.orbit_yaw_rad = 0.76f;
            ccfg.orbit_pitch_rad = 0.10f;
            ccfg.orbit_target = Vec3f{0.02f, 1.02f, 0.0f};
            ccfg.orbit_distance = 3.05f;
        } else if (cid == sim::CharacterId::Fluxo) {
            ccfg.orbit_yaw_rad = 0.56f;
            ccfg.orbit_pitch_rad = 0.12f;
            ccfg.orbit_target = Vec3f{0.02f, 0.90f, 0.0f};
            ccfg.orbit_distance = 3.25f;
        } else {
            ccfg.orbit_target = Vec3f{0.0f, 0.98f, 0.0f};
            ccfg.orbit_distance = 3.70f;
        }
        ArenaCamera cam{};
        cam.set_config(ccfg);
        cam.update(st, rules.stage(sim::StageId::Arena), 0.0f);
        const PresentationViewport pv{0, 0, kPortW, kPortH, kPortW, kPortH, false, false};
        render_scene(st, st, 1.0f, rules, cam, pv, no_ov, 0u, no_hi, nullptr, 0.0f, true, true, cid);
    }

    // 2. Render 8 Stage Thumbnails (320x180 RGBA8)
    constexpr int kStageW = 320;
    constexpr int kStageH = 180;
    gl::BindRenderbuffer(GL_RENDERBUFFER, thumb_rbo);
    gl::RenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, kStageW, kStageH);
    gl::FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, thumb_rbo);
    gl::DrawBuffers(1, draw_buf0);

    for (std::size_t s = 0u; s < kStageThumbCount; ++s) {
        const sim::StageId sid = static_cast<sim::StageId>(s);
        stage_thumb_tex_[s] = make_rgba8_tex(kStageW, kStageH);
        gl::FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, stage_thumb_tex_[s], 0);
        if (gl::CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            all_ok = false;
            continue;
        }
        const sim::StageDef& st_def = rules.stage(sid);
        sim::GameState st{};
        st.active_player_count = 0u;
        st.stage.stage_id = static_cast<uint8_t>(s);
        st.stage.hazards_enabled = 1u;
        st.stage.stage_timer = 120u;

        const float fx0 = to_f(st_def.floor_x_min);
        const float fx1 = to_f(st_def.floor_x_max);
        const float fy = to_f(st_def.floor_y);
        const float by = to_f(st_def.bottom_y);
        const float span_x = (fx1 - fx0) + 12.0f;
        const float half_tan = std::tan((38.0f * (kPi / 180.0f)) * 0.5f);
        const float cam_z = std::clamp((span_x * 0.5f) / (half_tan * (16.0f / 9.0f)), 32.0f, 52.0f);
        const float cx = 0.5f * (fx0 + fx1);
        const float cy = (sid == sim::StageId::Spire) ? -0.8f : (0.5f * (fy + by) + 3.0f);

        CameraConfig ccfg{};
        ccfg.manual_lock = true;
        ccfg.manual_x = cx;
        ccfg.manual_y = cy + 1.8f;
        ccfg.manual_z = cam_z;
        ccfg.pitch_offset_y = -1.8f;
        ArenaCamera cam{};
        cam.set_config(ccfg);
        cam.update(st, st_def, 0.0f);
        const PresentationViewport pv{0, 0, kStageW, kStageH, kStageW, kStageH, false, false};
        render_scene(st, st, 1.0f, rules, cam, pv, no_ov, 0u, no_hi, nullptr, 2.0f, true, false, sim::CharacterId::Base);
    }

    gl::BindRenderbuffer(GL_RENDERBUFFER, 0);
    glBindTexture(GL_TEXTURE_2D, 0);
    gl::BindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(prev_fbo));
    gl::DeleteRenderbuffers(1, &thumb_rbo);
    gl::DeleteFramebuffers(1, &thumb_fbo);

    glViewport(prev_vp[0], prev_vp[1], prev_vp[2], prev_vp[3]);
    if (prev_scissor) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
    if (prev_depth) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
    if (prev_blend) glEnable(GL_BLEND); else glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
    gl::UseProgram(0);

    thumbnails_ready_ = all_ok;
}

void TelemetryRenderer::destroy_bloom_targets() noexcept {
    if (gl::DeleteFramebuffers != nullptr) {
        if (msaa_fbo_ != 0u) {
            gl::DeleteFramebuffers(1, &msaa_fbo_);
            msaa_fbo_ = 0u;
        }
        if (resolve_fbo_ != 0u) {
            gl::DeleteFramebuffers(1, &resolve_fbo_);
            resolve_fbo_ = 0u;
        }
        for (uint32_t& fb : bloom_fbo_) {
            if (fb != 0u) {
                gl::DeleteFramebuffers(1, &fb);
                fb = 0u;
            }
        }
    }
    if (gl::DeleteRenderbuffers != nullptr) {
        if (msaa_color_rbo_ != 0u) {
            gl::DeleteRenderbuffers(1, &msaa_color_rbo_);
            msaa_color_rbo_ = 0u;
        }
        if (msaa_bright_rbo_ != 0u) {
            gl::DeleteRenderbuffers(1, &msaa_bright_rbo_);
            msaa_bright_rbo_ = 0u;
        }
        if (msaa_depth_rbo_ != 0u) {
            gl::DeleteRenderbuffers(1, &msaa_depth_rbo_);
            msaa_depth_rbo_ = 0u;
        }
        if (resolve_depth_rbo_ != 0u) {
            gl::DeleteRenderbuffers(1, &resolve_depth_rbo_);
            resolve_depth_rbo_ = 0u;
        }
    }
    if (scene_color_tex_ != 0u) {
        glDeleteTextures(1, &scene_color_tex_);
        scene_color_tex_ = 0u;
    }
    if (scene_bright_tex_ != 0u) {
        glDeleteTextures(1, &scene_bright_tex_);
        scene_bright_tex_ = 0u;
    }
    for (uint32_t& tx : bloom_tex_) {
        if (tx != 0u) {
            glDeleteTextures(1, &tx);
            tx = 0u;
        }
    }
    bloom_ready_ = false;
    bloom_use_msaa_ = false;
    fbo_w_ = 0;
    fbo_h_ = 0;
    half_w_ = 0;
    half_h_ = 0;
}

bool TelemetryRenderer::ensure_bloom_targets(int viewport_w, int viewport_h) {
    if (blur_prog_ == 0u || composite_prog_ == 0u || empty_vao_ == 0u || !gl_bloom_fbo_supported()) {
        return false;
    }
    if (!should_attempt_bloom_fbo_alloc(viewport_w, viewport_h, bloom_failed_w_, bloom_failed_h_)) {
        return false;
    }
    const BloomFboDims dims = compute_bloom_fbo_dims(viewport_w, viewport_h);
    if (bloom_ready_ && fbo_w_ == dims.full_w && fbo_h_ == dims.full_h) {
        return true;
    }

    destroy_bloom_targets();

    auto make_hdr_tex = [](int w, int h) -> uint32_t {
        uint32_t tex = 0u;
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, w, h, 0, GL_RGBA, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        return tex;
    };

    // 1. Single-sample resolve MRT FBO (holds scene_color_tex_ & scene_bright_tex_)
    gl::GenFramebuffers(1, &resolve_fbo_);
    gl::BindFramebuffer(GL_FRAMEBUFFER, resolve_fbo_);
    scene_color_tex_ = make_hdr_tex(dims.full_w, dims.full_h);
    scene_bright_tex_ = make_hdr_tex(dims.full_w, dims.full_h);
    gl::FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, scene_color_tex_, 0);
    gl::FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, scene_bright_tex_, 0);
    const GLenum mrt_bufs[2] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
    gl::DrawBuffers(2, mrt_bufs);

    // 2. Try 4x MSAA MRT FBO first to preserve smooth diagonal Brutalist Prism polygon silhouettes
    bool msaa_ok = false;
    if (gl_msaa_blit_supported()) {
        GLint max_samples = 0;
        glGetIntegerv(GL_MAX_SAMPLES, &max_samples);
        const GLsizei samples = static_cast<GLsizei>(std::clamp<GLint>(max_samples, 0, 4));
        if (samples >= 2) {
            gl::GenFramebuffers(1, &msaa_fbo_);
            gl::BindFramebuffer(GL_FRAMEBUFFER, msaa_fbo_);

            gl::GenRenderbuffers(1, &msaa_color_rbo_);
            gl::BindRenderbuffer(GL_RENDERBUFFER, msaa_color_rbo_);
            gl::RenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_RGBA16F, dims.full_w, dims.full_h);
            gl::FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, msaa_color_rbo_);

            gl::GenRenderbuffers(1, &msaa_bright_rbo_);
            gl::BindRenderbuffer(GL_RENDERBUFFER, msaa_bright_rbo_);
            gl::RenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_RGBA16F, dims.full_w, dims.full_h);
            gl::FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_RENDERBUFFER, msaa_bright_rbo_);

            gl::GenRenderbuffers(1, &msaa_depth_rbo_);
            gl::BindRenderbuffer(GL_RENDERBUFFER, msaa_depth_rbo_);
            gl::RenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_DEPTH24_STENCIL8, dims.full_w, dims.full_h);
            gl::FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, msaa_depth_rbo_);

            gl::DrawBuffers(2, mrt_bufs);
            if (gl::CheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE) {
                msaa_ok = true;
            } else {
                // Clean up MSAA objects and drain any GL error before falling back to single-sample MRT
                gl::DeleteFramebuffers(1, &msaa_fbo_);
                msaa_fbo_ = 0u;
                gl::DeleteRenderbuffers(1, &msaa_color_rbo_);
                msaa_color_rbo_ = 0u;
                gl::DeleteRenderbuffers(1, &msaa_bright_rbo_);
                msaa_bright_rbo_ = 0u;
                gl::DeleteRenderbuffers(1, &msaa_depth_rbo_);
                msaa_depth_rbo_ = 0u;
                while (glGetError() != GL_NO_ERROR) {}
            }
        }
    }

    // Check resolve FBO completeness (attach depth RBO only if running single-sample fallback)
    gl::BindFramebuffer(GL_FRAMEBUFFER, resolve_fbo_);
    if (!msaa_ok) {
        gl::GenRenderbuffers(1, &resolve_depth_rbo_);
        gl::BindRenderbuffer(GL_RENDERBUFFER, resolve_depth_rbo_);
        gl::RenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, dims.full_w, dims.full_h);
        gl::FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, resolve_depth_rbo_);
    }
    const bool resolve_ok = (gl::CheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);

    // 3. Half-res ping-pong Gaussian blur FBOs
    bool blur_ok = resolve_ok;
    if (blur_ok) {
        for (std::size_t k = 0u; k < 2u; ++k) {
            gl::GenFramebuffers(1, &bloom_fbo_[k]);
            gl::BindFramebuffer(GL_FRAMEBUFFER, bloom_fbo_[k]);
            bloom_tex_[k] = make_hdr_tex(dims.half_w, dims.half_h);
            gl::FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, bloom_tex_[k], 0);
            if (gl::CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
                blur_ok = false;
                break;
            }
        }
    }

    gl::BindRenderbuffer(GL_RENDERBUFFER, 0);
    glBindTexture(GL_TEXTURE_2D, 0);
    gl::BindFramebuffer(GL_FRAMEBUFFER, 0);

    if (!blur_ok) {
        destroy_bloom_targets();
        bloom_failed_w_ = dims.full_w;
        bloom_failed_h_ = dims.full_h;
        while (glGetError() != GL_NO_ERROR) {}
        if (!bloom_logged_fallback_) {
            bloom_logged_fallback_ = true;
            std::fprintf(stderr, "[renderer] HDR bloom FBO unavailable; falling back to direct backbuffer.\n");
        }
        return false;
    }

    bloom_ready_ = true;
    bloom_use_msaa_ = msaa_ok;
    bloom_failed_w_ = 0;
    bloom_failed_h_ = 0;
    fbo_w_ = dims.full_w;
    fbo_h_ = dims.full_h;
    half_w_ = dims.half_w;
    half_h_ = dims.half_h;
    return true;
}

void TelemetryRenderer::shutdown() {
    destroy_thumbnails();
    destroy_bloom_targets();
    bloom_failed_w_ = 0;
    bloom_failed_h_ = 0;
    bloom_logged_fallback_ = false;

    auto free_mesh = [](Mesh& m) {
        if (m.vbo != 0u) {
            gl::DeleteBuffers(1, &m.vbo);
            m.vbo = 0u;
        }
        if (m.vao != 0u) {
            gl::DeleteVertexArrays(1, &m.vao);
            m.vao = 0u;
        }
        m.vertex_count = 0;
    };
    auto free_submeshes = [&](std::vector<GpuSculptedSubMesh>& list) {
        for (GpuSculptedSubMesh& sm : list) {
            free_mesh(sm.mesh);
        }
        list.clear();
    };

    free_mesh(unit_box_);
    free_mesh(unit_prism_);
    free_mesh(unit_sphere_);
    free_mesh(unit_octa_);
    free_mesh(unit_taper_);
    free_mesh(chamfer_box_);
    free_mesh(bevel_slab_);
    free_mesh(faceted_armor_);
    free_mesh(hex_shield_);
    free_mesh(unit_wedge_);
    free_mesh(backdrop_monolith_);
    free_mesh(backdrop_spire_);
    free_mesh(backdrop_cruiser_);

    auto free_stage_submeshes = [&](std::vector<GpuStageSubMesh>& list) {
        for (GpuStageSubMesh& sm : list) {
            free_mesh(sm.mesh);
        }
        list.clear();
    };
    for (auto& sk : stage_arch_kits_) {
        free_stage_submeshes(sk);
    }
    free_stage_submeshes(platform_endcap_kit_);
    free_stage_submeshes(platform_arch_truss_kit_);
    free_stage_submeshes(ledge_cap_kit_);
    for (auto& hk : hazard_kits_) {
        free_stage_submeshes(hk);
    }

    for (GpuArchetypeKit& kit : fighter_kits_) {
        free_submeshes(kit.head);
        free_submeshes(kit.head_accessory);
        free_submeshes(kit.chest);
        free_submeshes(kit.back_gear);
        free_submeshes(kit.pelvis);
        free_submeshes(kit.tail);
        free_submeshes(kit.pauldron_l);
        free_submeshes(kit.pauldron_r);
        free_submeshes(kit.upper_arm);
        free_submeshes(kit.forearm);
        free_submeshes(kit.hand);
        free_submeshes(kit.thigh);
        free_submeshes(kit.knee_guard);
        free_submeshes(kit.shin);
        free_submeshes(kit.foot);
    }
    for (auto& g : copied_gear_round_) {
        free_submeshes(g);
    }
    for (auto& g : copied_gear_std_) {
        free_submeshes(g);
    }
    for (GpuItemKit& ik : item_kits_) {
        free_submeshes(ik.parts);
    }

    if (empty_vao_ != 0u) {
        gl::DeleteVertexArrays(1, &empty_vao_);
        empty_vao_ = 0u;
    }
    if (line_vbo_ != 0u) {
        gl::DeleteBuffers(1, &line_vbo_);
        line_vbo_ = 0u;
    }
    if (line_vao_ != 0u) {
        gl::DeleteVertexArrays(1, &line_vao_);
        line_vao_ = 0u;
    }
    line_vbo_capacity_ = 0u;

    if (solid_prog_ != 0u) {
        gl::DeleteProgram(solid_prog_);
        solid_prog_ = 0u;
    }
    if (line_prog_ != 0u) {
        gl::DeleteProgram(line_prog_);
        line_prog_ = 0u;
    }
    if (sky_prog_ != 0u) {
        gl::DeleteProgram(sky_prog_);
        sky_prog_ = 0u;
    }
    if (blur_prog_ != 0u) {
        gl::DeleteProgram(blur_prog_);
        blur_prog_ = 0u;
    }
    if (composite_prog_ != 0u) {
        gl::DeleteProgram(composite_prog_);
        composite_prog_ = 0u;
    }
}

void TelemetryRenderer::push_line(
    std::vector<LineVertex>& target,
    Vec3f a, Vec3f b,
    float r, float g, float bl, float al) {
    target.push_back(LineVertex{a.x, a.y, a.z, r, g, bl, al});
    target.push_back(LineVertex{b.x, b.y, b.z, r, g, bl, al});
}

void TelemetryRenderer::push_rect_xy(
    std::vector<LineVertex>& target,
    float x0, float y0, float x1, float y1, float z,
    float r, float g, float b, float a) {
    const Vec3f p0{x0, y0, z}, p1{x1, y0, z}, p2{x1, y1, z}, p3{x0, y1, z};
    push_line(target, p0, p1, r, g, b, a);
    push_line(target, p1, p2, r, g, b, a);
    push_line(target, p2, p3, r, g, b, a);
    push_line(target, p3, p0, r, g, b, a);
}

void TelemetryRenderer::push_circle_xy(
    std::vector<LineVertex>& target,
    float cx, float cy, float z, float radius, int segments,
    float r, float g, float b, float a) {
    for (int i = 0; i < segments; ++i) {
        const float a0 = (static_cast<float>(i) / static_cast<float>(segments)) * kTwoPi;
        const float a1 = (static_cast<float>(i + 1) / static_cast<float>(segments)) * kTwoPi;
        push_line(
            target,
            Vec3f{cx + std::cos(a0) * radius, cy + std::sin(a0) * radius, z},
            Vec3f{cx + std::cos(a1) * radius, cy + std::sin(a1) * radius, z},
            r, g, b, a);
    }
}

void TelemetryRenderer::push_circle_xz(
    std::vector<LineVertex>& target,
    float cx, float cy, float cz, float radius, int segments,
    float r, float g, float b, float a) {
    for (int i = 0; i < segments; ++i) {
        const float a0 = (static_cast<float>(i) / static_cast<float>(segments)) * kTwoPi;
        const float a1 = (static_cast<float>(i + 1) / static_cast<float>(segments)) * kTwoPi;
        push_line(
            target,
            Vec3f{cx + std::cos(a0) * radius, cy, cz + std::sin(a0) * radius},
            Vec3f{cx + std::cos(a1) * radius, cy, cz + std::sin(a1) * radius},
            r, g, b, a);
    }
}

void TelemetryRenderer::push_arrow_xy(
    std::vector<LineVertex>& target,
    Vec3f start, float dx, float dy,
    float r, float g, float b, float a) {
    const float mag = std::sqrt(dx * dx + dy * dy);
    if (mag < 0.05f) {
        return;
    }
    const Vec3f end{start.x + dx, start.y + dy, start.z};
    push_line(target, start, end, r, g, b, a);
    const float ux = dx / mag;
    const float uy = dy / mag;
    const float head = std::min(0.35f, mag * 0.35f);
    const Vec3f h1{end.x - (ux * head) + (uy * head * 0.5f), end.y - (uy * head) - (ux * head * 0.5f), start.z};
    const Vec3f h2{end.x - (ux * head) - (uy * head * 0.5f), end.y - (uy * head) + (ux * head * 0.5f), start.z};
    push_line(target, end, h1, r, g, b, a);
    push_line(target, end, h2, r, g, b, a);
}

void TelemetryRenderer::push_ring_3d(
    std::vector<LineVertex>& target,
    Vec3f center, Vec3f axis_u, Vec3f axis_v, float radius, int segments,
    float r, float g, float b, float a) {
    if (segments < 3 || radius <= 0.0f) {
        return;
    }
    for (int i = 0; i < segments; ++i) {
        const float a0 = (static_cast<float>(i) / static_cast<float>(segments)) * kTwoPi;
        const float a1 = (static_cast<float>(i + 1) / static_cast<float>(segments)) * kTwoPi;
        const Vec3f p0 = add(
            center,
            add(scale_v(axis_u, std::cos(a0) * radius), scale_v(axis_v, std::sin(a0) * radius)));
        const Vec3f p1 = add(
            center,
            add(scale_v(axis_u, std::cos(a1) * radius), scale_v(axis_v, std::sin(a1) * radius)));
        push_line(target, p0, p1, r, g, b, a);
    }
}

void TelemetryRenderer::push_ghost_pose(
    const sim::SkeletonWorldPose& sp,
    float bulk,
    std::array<float, 3> tint,
    float alpha) {
    const float limb_s = 0.65f + 0.35f * bulk;
    const float cap_s = 0.80f + 0.20f * bulk;
    const std::array<float, 3> rim = {
        std::min(1.0f, tint[0] + 0.20f),
        std::min(1.0f, tint[1] + 0.20f),
        std::min(1.0f, tint[2] + 0.20f),
    };

    auto gpos = [&](sim::BoneId bid) -> Vec3f {
        return to_v3(sp.bones[static_cast<std::size_t>(bid)].pos);
    };
    auto add_ghost_limb = [&](sim::BoneId a_id, sim::BoneId b_id, float rx, float rz) {
        const Vec3f pa = gpos(a_id);
        const Vec3f pb = gpos(b_id);
        alpha_solids_.push_back(SolidDraw{
            &unit_prism_,
            make_segment_mat(pa, pb, rx, rz),
            tint,
            rim,
            alpha,
        });
        push_line(opaque_lines_, pa, pb, rim[0], rim[1], rim[2], std::min(0.65f, alpha * 2.2f));
    };

    add_ghost_limb(sim::BoneId::Pelvis, sim::BoneId::Spine, 0.22f * limb_s, 0.26f * bulk);
    add_ghost_limb(sim::BoneId::Spine, sim::BoneId::Chest, 0.28f * limb_s, 0.36f * bulk);
    add_ghost_limb(sim::BoneId::Chest, sim::BoneId::Neck, 0.11f * limb_s, 0.11f * limb_s);

    RenderBoneTransform head_bt{};
    head_bt.pos = gpos(sim::BoneId::Head);
    head_bt.rot = mat3_to_float(sp.bones[static_cast<std::size_t>(sim::BoneId::Head)].rot);
    alpha_solids_.push_back(SolidDraw{
        &unit_box_,
        make_bone_mat(head_bt, Vec3f{}, Vec3f{0.0f, 0.02f, 0.0f}, Vec3f{0.28f * cap_s, 0.28f * cap_s, 0.26f * cap_s}),
        tint,
        rim,
        alpha,
    });

    add_ghost_limb(sim::BoneId::Chest, sim::BoneId::ShoulderL, 0.10f * limb_s, 0.10f * limb_s);
    add_ghost_limb(sim::BoneId::ShoulderL, sim::BoneId::ElbowL, 0.10f * limb_s, 0.10f * limb_s);
    add_ghost_limb(sim::BoneId::ElbowL, sim::BoneId::HandL, 0.09f * limb_s, 0.09f * limb_s);
    add_ghost_limb(sim::BoneId::Chest, sim::BoneId::ShoulderR, 0.10f * limb_s, 0.10f * limb_s);
    add_ghost_limb(sim::BoneId::ShoulderR, sim::BoneId::ElbowR, 0.10f * limb_s, 0.10f * limb_s);
    add_ghost_limb(sim::BoneId::ElbowR, sim::BoneId::HandR, 0.09f * limb_s, 0.09f * limb_s);

    add_ghost_limb(sim::BoneId::Pelvis, sim::BoneId::HipL, 0.11f * limb_s, 0.11f * limb_s);
    add_ghost_limb(sim::BoneId::HipL, sim::BoneId::KneeL, 0.12f * limb_s, 0.12f * limb_s);
    add_ghost_limb(sim::BoneId::KneeL, sim::BoneId::FootL, 0.10f * limb_s, 0.10f * limb_s);
    add_ghost_limb(sim::BoneId::Pelvis, sim::BoneId::HipR, 0.11f * limb_s, 0.11f * limb_s);
    add_ghost_limb(sim::BoneId::HipR, sim::BoneId::KneeR, 0.12f * limb_s, 0.12f * limb_s);
    add_ghost_limb(sim::BoneId::KneeR, sim::BoneId::FootR, 0.10f * limb_s, 0.10f * limb_s);
}

void TelemetryRenderer::draw_solid_list(
    const std::vector<SolidDraw>& list,
    const Mat4& vp,
    Vec3f cam_pos,
    const StageVisualTheme& theme) {
    if (list.empty()) {
        return;
    }
    gl::UseProgram(solid_prog_);
    gl::UniformMatrix4fv(u_solid_vp_, 1, GL_FALSE, vp.m.data());
    gl::Uniform3f(u_solid_cam_, cam_pos.x, cam_pos.y, cam_pos.z);
    if (u_solid_sky_zenith_ >= 0) {
        gl::Uniform3f(u_solid_sky_zenith_, theme.sky_zenith[0], theme.sky_zenith[1], theme.sky_zenith[2]);
    }
    if (u_solid_sky_horizon_ >= 0) {
        gl::Uniform3f(u_solid_sky_horizon_, theme.sky_horizon[0], theme.sky_horizon[1], theme.sky_horizon[2]);
    }
    if (u_solid_sky_abyss_ >= 0) {
        gl::Uniform3f(u_solid_sky_abyss_, theme.sky_abyss[0], theme.sky_abyss[1], theme.sky_abyss[2]);
    }
    if (u_solid_key_dir_ >= 0) {
        gl::Uniform3f(u_solid_key_dir_, theme.key_light_dir[0], theme.key_light_dir[1], theme.key_light_dir[2]);
    }
    if (u_solid_key_col_ >= 0) {
        gl::Uniform3f(u_solid_key_col_, theme.key_light_color[0], theme.key_light_color[1], theme.key_light_color[2]);
    }
    if (u_solid_bounce_col_ >= 0) {
        gl::Uniform3f(u_solid_bounce_col_, theme.bounce_color[0], theme.bounce_color[1], theme.bounce_color[2]);
    }

    uint32_t bound_vao = 0u;
    for (const SolidDraw& d : list) {
        if (d.mesh == nullptr || d.mesh->vao == 0u) {
            continue;
        }
        if (bound_vao != d.mesh->vao) {
            gl::BindVertexArray(d.mesh->vao);
            bound_vao = d.mesh->vao;
        }
        gl::UniformMatrix4fv(u_solid_model_, 1, GL_FALSE, d.model.m.data());
        gl::Uniform3f(u_solid_base_, d.base_color[0], d.base_color[1], d.base_color[2]);
        gl::Uniform3f(u_solid_rim_, d.rim_color[0], d.rim_color[1], d.rim_color[2]);
        gl::Uniform1f(u_solid_alpha_, d.alpha);
        if (u_solid_spec_ >= 0) {
            gl::Uniform1f(u_solid_spec_, d.spec_strength);
        }
        if (u_solid_emissive_ >= 0) {
            gl::Uniform1f(u_solid_emissive_, d.emissive);
        }
        if (u_solid_fog_weight_ >= 0) {
            gl::Uniform1f(u_solid_fog_weight_, d.fog_weight);
        }
        if (u_solid_facet_contrast_ >= 0) {
            gl::Uniform1f(u_solid_facet_contrast_, d.facet_contrast);
        }
        if (u_solid_bloom_boost_ >= 0) {
            gl::Uniform1f(u_solid_bloom_boost_, d.bloom_boost);
        }
        glDrawArrays(GL_TRIANGLES, 0, d.mesh->vertex_count);
    }
    gl::BindVertexArray(0);
}

void TelemetryRenderer::flush_lines(const std::vector<LineVertex>& lines, const Mat4& vp) {
    if (lines.empty() || line_prog_ == 0u) {
        return;
    }
    gl::UseProgram(line_prog_);
    gl::UniformMatrix4fv(u_line_vp_, 1, GL_FALSE, vp.m.data());
    gl::BindVertexArray(line_vao_);
    gl::BindBuffer(GL_ARRAY_BUFFER, line_vbo_);
    if (lines.size() > line_vbo_capacity_) {
        line_vbo_capacity_ = lines.size() * 2u;
        gl::BufferData(
            GL_ARRAY_BUFFER,
            static_cast<GLsizeiptr>(line_vbo_capacity_ * sizeof(LineVertex)),
            nullptr,
            GL_DYNAMIC_DRAW);
    }
    gl::BufferSubData(
        GL_ARRAY_BUFFER,
        0,
        static_cast<GLsizeiptr>(lines.size() * sizeof(LineVertex)),
        lines.data());
    glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(lines.size()));
    gl::BindVertexArray(0);
}

void TelemetryRenderer::flush_colored_tris(const std::vector<LineVertex>& tris, const Mat4& vp) {
    if (tris.empty() || line_prog_ == 0u) {
        return;
    }
    gl::UseProgram(line_prog_);
    gl::UniformMatrix4fv(u_line_vp_, 1, GL_FALSE, vp.m.data());
    gl::BindVertexArray(line_vao_);
    gl::BindBuffer(GL_ARRAY_BUFFER, line_vbo_);
    if (tris.size() > line_vbo_capacity_) {
        line_vbo_capacity_ = tris.size() * 2u;
        gl::BufferData(
            GL_ARRAY_BUFFER,
            static_cast<GLsizeiptr>(line_vbo_capacity_ * sizeof(LineVertex)),
            nullptr,
            GL_DYNAMIC_DRAW);
    }
    gl::BufferSubData(
        GL_ARRAY_BUFFER,
        0,
        static_cast<GLsizeiptr>(tris.size() * sizeof(LineVertex)),
        tris.data());
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(tris.size()));
    gl::BindVertexArray(0);
}

void TelemetryRenderer::render(
    const sim::GameState& state,
    const sim::SimRules& rules,
    const ArenaCamera& camera,
    int viewport_w,
    int viewport_h,
    const RenderOverlays& overlays,
    uint32_t render_tick,
    const EditorVisualHighlights& highlights,
    const VfxSystem* vfx,
    float anim_time_sec) {
    render(state, state, 1.0f, rules, camera, viewport_w, viewport_h, overlays, render_tick, highlights, vfx, anim_time_sec);
}

void TelemetryRenderer::render(
    const sim::GameState& prev_state,
    const sim::GameState& state,
    float interp_alpha,
    const sim::SimRules& rules,
    const ArenaCamera& camera,
    int viewport_w,
    int viewport_h,
    const RenderOverlays& overlays,
    uint32_t render_tick,
    const EditorVisualHighlights& highlights,
    const VfxSystem* vfx,
    float anim_time_sec) {
    const PresentationViewport pv{0, 0, viewport_w, viewport_h, viewport_w, viewport_h, false, false};
    render(prev_state, state, interp_alpha, rules, camera, pv, overlays, render_tick, highlights, vfx, anim_time_sec);
}

void TelemetryRenderer::render(
    const sim::GameState& prev_state,
    const sim::GameState& state,
    float interp_alpha,
    const sim::SimRules& rules,
    const ArenaCamera& camera,
    const PresentationViewport& pv,
    const RenderOverlays& overlays,
    uint32_t render_tick,
    const EditorVisualHighlights& highlights,
    const VfxSystem* vfx,
    float anim_time_sec) {
    render_scene(
        prev_state, state, interp_alpha, rules, camera, pv, overlays, render_tick,
        highlights, vfx, anim_time_sec, false, false, sim::CharacterId::Base);
}

void TelemetryRenderer::render_scene(
    const sim::GameState& prev_state,
    const sim::GameState& state,
    float interp_alpha,
    const sim::SimRules& rules,
    const ArenaCamera& camera,
    const PresentationViewport& pv,
    const RenderOverlays& overlays,
    uint32_t render_tick,
    const EditorVisualHighlights& highlights,
    const VfxSystem* vfx,
    float anim_time_sec,
    bool use_bound_fbo,
    bool portrait_mode,
    sim::CharacterId portrait_cid) {
    const int viewport_w = pv.w;
    const int viewport_h = pv.h;
    const int full_w = (pv.full_w > 0) ? pv.full_w : viewport_w;
    const int full_h = (pv.full_h > 0) ? pv.full_h : viewport_h;
    const bool has_bars = !use_bound_fbo && (pv.pillarboxed || pv.letterboxed);

    if (viewport_w <= 0 || viewport_h <= 0 || solid_prog_ == 0u) {
        if (!use_bound_fbo && full_w > 0 && full_h > 0) {
            gl::BindFramebuffer(GL_FRAMEBUFFER, 0);
            glViewport(0, 0, full_w, full_h);
            glClearColor(0.032f, 0.038f, 0.052f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);
        }
        return;
    }

    const float anim_t = std::isfinite(anim_time_sec) ? anim_time_sec : 0.0f;
    const sim::StageId stage_id = static_cast<sim::StageId>(state.stage.stage_id);
    StageVisualTheme theme = stage_visual_theme_for(stage_id);
    if (portrait_mode) {
        const auto sig = character_signature_accent(portrait_cid);
        theme.clear_color = {0.025f, 0.030f, 0.044f};
        theme.sky_zenith = {0.020f + sig[0] * 0.03f, 0.024f + sig[1] * 0.03f, 0.038f + sig[2] * 0.03f};
        theme.sky_horizon = {0.055f + sig[0] * 0.14f, 0.062f + sig[1] * 0.14f, 0.088f + sig[2] * 0.14f};
        theme.sky_abyss = {0.016f, 0.020f, 0.030f};
        theme.sky_glow = {sig[0] * 0.65f, sig[1] * 0.65f, sig[2] * 0.65f};
        theme.sky_glow_strength = 0.22f;
        theme.key_light_dir = norm_arr3(0.45f, 0.72f, 0.56f);
        theme.key_light_color = {1.06f, 1.02f, 0.98f};
        theme.bounce_color = {sig[0] * 0.26f, sig[1] * 0.26f, sig[2] * 0.26f};
    }

    const bool use_bloom = (!use_bound_fbo) && ensure_bloom_targets(viewport_w, viewport_h);
    if (use_bound_fbo) {
        glViewport(0, 0, viewport_w, viewport_h);
        glDepthMask(GL_TRUE);
        glEnable(GL_DEPTH_TEST);
        glClearColor(theme.clear_color[0], theme.clear_color[1], theme.clear_color[2], 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    } else if (use_bloom) {
        const uint32_t scene_fbo = bloom_use_msaa_ ? msaa_fbo_ : resolve_fbo_;
        gl::BindFramebuffer(GL_FRAMEBUFFER, scene_fbo);
        glViewport(0, 0, fbo_w_, fbo_h_);
        glDrawBuffer(GL_COLOR_ATTACHMENT0);
        glClearColor(theme.clear_color[0], theme.clear_color[1], theme.clear_color[2], 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glDrawBuffer(GL_COLOR_ATTACHMENT1);
        glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        const GLenum mrt_bufs[2] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
        gl::DrawBuffers(2, mrt_bufs);
    } else {
        gl::BindFramebuffer(GL_FRAMEBUFFER, 0);
        if (has_bars) {
            glDisable(GL_SCISSOR_TEST);
            glViewport(0, 0, full_w, full_h);
            glClearColor(0.032f, 0.038f, 0.052f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);
            glEnable(GL_SCISSOR_TEST);
            glScissor(pv.x, pv.y, viewport_w, viewport_h);
        }
        glViewport(pv.x, pv.y, viewport_w, viewport_h);
        glClearColor(theme.clear_color[0], theme.clear_color[1], theme.clear_color[2], 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    }

    opaque_solids_.clear();
    alpha_solids_.clear();
    additive_solids_.clear();
    opaque_lines_.clear();
    additive_lines_.clear();
    additive_tris_.clear();
    overlay_lines_.clear();

    const sim::StageDef& stage = rules.stage(stage_id);
    const float fx0 = to_f(stage.floor_x_min);
    const float fx1 = to_f(stage.floor_x_max);
    const float fy = to_f(stage.floor_y);
    const float by = to_f(stage.bottom_y);
    const float bx0 = to_f(stage.blast_x_min);
    const float bx1 = to_f(stage.blast_x_max);
    const float by0 = to_f(stage.blast_y_min);
    const float by1 = to_f(stage.blast_y_max);

    // Shared helper to push a multi-material Brutalist Prism stage kit (arch set-pieces, platform caps, ledges, hazards)
    auto push_stage_kit = [&](const std::vector<GpuStageSubMesh>& parts,
                              const Mat4& model,
                              const std::array<float, 3>* override_trim = nullptr,
                              float emi_scale = 1.0f,
                              float alpha_scale = 1.0f,
                              float fog_w = 0.0f) {
        for (const GpuStageSubMesh& sm : parts) {
            if (sm.mesh.vao == 0u || sm.mesh.vertex_count <= 0) {
                continue;
            }
            std::array<float, 3> base{};
            std::array<float, 3> rim{};
            resolve_stage_submesh_material(
                sm.role, theme, sm.custom_base, sm.custom_rim, override_trim, base, rim);
            const float out_alpha = std::clamp(sm.alpha * alpha_scale, 0.0f, 1.0f);
            const float out_em = std::clamp(sm.emissive * emi_scale, 0.0f, 1.45f);
            const float out_bloom = sm.bloom_boost * std::clamp(emi_scale, 0.0f, 1.4f);
            auto& dst = sm.additive ? additive_solids_ : ((out_alpha < 0.99f) ? alpha_solids_ : opaque_solids_);
            dst.push_back(SolidDraw{
                &sm.mesh,
                model,
                base,
                rim,
                out_alpha,
                sm.spec_strength,
                out_em,
                fog_w,
                sm.facet_contrast,
                out_bloom,
            });
        }
    };

    // 1. Deep-depth subtle animated backdrop architecture (z in [-26, -14], fog_weight ~ 0.72)
    if (!portrait_mode) {
    {
        const std::vector<BackdropElement> bg = compute_stage_backdrop_elements(stage_id, anim_t);
        for (const BackdropElement& el : bg) {
            if (el.shape == BackdropShape::Ring) {
                const Mat4 rm = make_euler_trs(Vec3f{}, Vec3f{el.rot_x, el.rot_y, el.rot_z}, Vec3f{1.0f, 1.0f, 1.0f});
                const Vec3f u_ax{rm.m[0], rm.m[1], rm.m[2]};
                const Vec3f v_ax{rm.m[4], rm.m[5], rm.m[6]};
                const int segs = std::max<int>(3, static_cast<int>(el.ring_segments));
                const float al = el.alpha * (1.0f - el.fog_weight * 0.45f);
                push_ring_3d(opaque_lines_, el.pos, u_ax, v_ax, el.scale.x, segs,
                             el.rim_color[0], el.rim_color[1], el.rim_color[2], al);
                push_ring_3d(opaque_lines_, el.pos, u_ax, v_ax, el.scale.x * 0.97f, segs,
                             el.rim_color[0], el.rim_color[1], el.rim_color[2], al * 0.55f);
            } else {
                const Mesh* mesh = &chamfer_box_;
                if (el.shape == BackdropShape::FacetedArmor) {
                    mesh = &faceted_armor_;
                } else if (el.shape == BackdropShape::Taper) {
                    mesh = &unit_taper_;
                } else if (el.shape == BackdropShape::Octa) {
                    mesh = &unit_octa_;
                } else if (el.shape == BackdropShape::Monolith) {
                    mesh = &backdrop_monolith_;
                } else if (el.shape == BackdropShape::Spire) {
                    mesh = &backdrop_spire_;
                } else if (el.shape == BackdropShape::Cruiser) {
                    mesh = &backdrop_cruiser_;
                }
                opaque_solids_.push_back(SolidDraw{
                    mesh,
                    make_euler_trs(el.pos, Vec3f{el.rot_x, el.rot_y, el.rot_z}, el.scale),
                    el.base_color,
                    el.rim_color,
                    1.0f,
                    0.46f,
                    el.emissive,
                    el.fog_weight,
                    0.50f,
                    (el.emissive > 0.40f) ? 0.35f : 0.0f,
                });
            }
        }
    }

    // 1b. Stage-aware background grid at z = -8.5 (tech/blueprint arenas only; scenic arenas breathe cleanly)
    const float grid_pulse = 0.85f + 0.15f * std::sin(anim_t * 1.25f);
    if (theme.bg_grid_style == StageGridStyle::Blueprint || theme.bg_grid_style == StageGridStyle::TechSquare) {
        const float major_scale = (theme.bg_grid_style == StageGridStyle::Blueprint) ? 0.24f : 0.13f;
        const float minor_scale = (theme.bg_grid_style == StageGridStyle::Blueprint) ? 0.085f : 0.042f;
        for (int gx = -42; gx <= 42; gx += 2) {
            const bool major = (gx % 8 == 0);
            const float al = major ? (major_scale * grid_pulse) : minor_scale;
            push_line(
                opaque_lines_,
                Vec3f{static_cast<float>(gx), -24.0f, -8.5f},
                Vec3f{static_cast<float>(gx), 34.0f, -8.5f},
                theme.grid_color[0], theme.grid_color[1], theme.grid_color[2], al);
        }
        for (int gy = -24; gy <= 34; gy += 2) {
            const bool major = (gy % 8 == 0);
            const float al = major ? (major_scale * grid_pulse) : minor_scale;
            push_line(
                opaque_lines_,
                Vec3f{-42.0f, static_cast<float>(gy), -8.5f},
                Vec3f{42.0f, static_cast<float>(gy), -8.5f},
                theme.grid_color[0], theme.grid_color[1], theme.grid_color[2], al);
        }
    } else if (theme.bg_grid_style == StageGridStyle::HexSynth) {
        // Horizon-faded synth cyber grid on z = -8.5 + twin luminous horizon bands (zero keel intersection!)
        for (int gx = -36; gx <= 36; gx += 4) {
            const bool major = (gx % 12 == 0);
            const float al = (major ? 0.15f : 0.06f) * grid_pulse;
            push_line(
                opaque_lines_,
                Vec3f{static_cast<float>(gx), -12.0f, -8.5f},
                Vec3f{static_cast<float>(gx), 18.0f, -8.5f},
                theme.grid_color[0], theme.grid_color[1], theme.grid_color[2], al);
        }
        for (int gy = -12; gy <= 18; gy += 3) {
            const float dist = std::fabs(static_cast<float>(gy) - 3.0f) / 15.0f;
            const float fade = std::max(0.0f, 1.0f - dist * dist);
            push_line(
                opaque_lines_,
                Vec3f{-38.0f, static_cast<float>(gy), -8.5f},
                Vec3f{38.0f, static_cast<float>(gy), -8.5f},
                theme.grid_color[0], theme.grid_color[1], theme.grid_color[2], 0.16f * fade * grid_pulse);
        }
        push_line(opaque_lines_, Vec3f{-38.0f, 1.5f, -6.2f}, Vec3f{38.0f, 1.5f, -6.2f},
                  theme.deck_rim[0], theme.deck_rim[1], theme.deck_rim[2], 0.42f);
        push_line(opaque_lines_, Vec3f{-38.0f, 5.5f, -6.2f}, Vec3f{38.0f, 5.5f, -6.2f},
                  theme.accent_micro[0], theme.accent_micro[1], theme.accent_micro[2], 0.30f);
    }

    // Subtle blast-zone corner ticks (always on) + full dashed perimeter when toggled
    const float tick = 2.0f;
    push_line(opaque_lines_, Vec3f{bx0, by0, 0.0f}, Vec3f{bx0 + tick, by0, 0.0f}, 0.42f, 0.45f, 0.50f, 0.55f);
    push_line(opaque_lines_, Vec3f{bx0, by0, 0.0f}, Vec3f{bx0, by0 + tick, 0.0f}, 0.42f, 0.45f, 0.50f, 0.55f);
    push_line(opaque_lines_, Vec3f{bx1, by0, 0.0f}, Vec3f{bx1 - tick, by0, 0.0f}, 0.42f, 0.45f, 0.50f, 0.55f);
    push_line(opaque_lines_, Vec3f{bx1, by0, 0.0f}, Vec3f{bx1, by0 + tick, 0.0f}, 0.42f, 0.45f, 0.50f, 0.55f);
    push_line(opaque_lines_, Vec3f{bx0, by1, 0.0f}, Vec3f{bx0 + tick, by1, 0.0f}, 0.42f, 0.45f, 0.50f, 0.55f);
    push_line(opaque_lines_, Vec3f{bx0, by1, 0.0f}, Vec3f{bx0, by1 - tick, 0.0f}, 0.42f, 0.45f, 0.50f, 0.55f);
    push_line(opaque_lines_, Vec3f{bx1, by1, 0.0f}, Vec3f{bx1 - tick, by1, 0.0f}, 0.42f, 0.45f, 0.50f, 0.55f);
    push_line(opaque_lines_, Vec3f{bx1, by1, 0.0f}, Vec3f{bx1, by1 - tick, 0.0f}, 0.42f, 0.45f, 0.50f, 0.55f);

    if (overlays.show_blast_zones) {
        push_rect_xy(overlay_lines_, bx0, by0, bx1, by1, 0.0f, 0.96f, 0.25f, 0.35f, 0.85f);
    }

    // 2. Main solid Arena deck(s) (flat & multi-solid sloped geometry) + underside architecture + ledge caps
    {
        const float deck_w = fx1 - fx0;
        const float deck_cx = 0.5f * (fx0 + fx1);
        const float deck_cy = 0.5f * (fy + by);
        const std::array<float, 3> sub_base = theme.under_base;

        const std::array<float, 3> cap_base = {
            std::min(1.0f, theme.deck_base[0] * 1.12f + 0.015f),
            std::min(1.0f, theme.deck_base[1] * 1.12f + 0.015f),
            std::min(1.0f, theme.deck_base[2] * 1.12f + 0.015f),
        };

        const uint8_t sc = sim::effective_solid_count(stage);
        const bool is_multi_solid = (stage.solid_count > 0u);
        const std::size_t arch_idx = static_cast<std::size_t>(theme.backdrop_style);
        const bool use_canonical_arch =
            stage_matches_canonical_layout(stage_id, stage) &&
            arch_idx < stage_arch_kits_.size() &&
            !stage_arch_kits_[arch_idx].empty();
        const bool draw_legacy_box_wire = should_draw_legacy_solid_box_wireframe(use_canonical_arch);
        for (uint8_t si = 0u; si < sc; ++si) {
            const sim::SolidBlockDef blk = sim::effective_solid(stage, si);
            const float bx0_s = to_f(blk.x_min);
            const float bx1_s = to_f(blk.x_max);
            const float bw = bx1_s - bx0_s;
            if (bw <= 1e-4f) {
                continue;
            }
            const float bcx = 0.5f * (bx0_s + bx1_s);
            const float tl = to_f(blk.top_y_left);
            const float tr = to_f(blk.top_y_right);
            const float bot = to_f(blk.bottom_y);
            const float min_top = std::min(tl, tr);
            const float max_top = std::max(tl, tr);
            const float rise = max_top - min_top;
            const float cap_h = std::min(0.34f, std::max(0.0f, (min_top - bot) * 0.5f));
            const float body_h = (min_top - cap_h) - bot;

            std::array<float, 3> blk_body_col = theme.deck_base;
            std::array<float, 3> blk_cap_col = cap_base;
            std::array<float, 3> blk_rim_col = theme.deck_rim;
            if (blk.style_hint == 1u || blk.style_hint == 2u) {
                blk_body_col = {
                    0.5f * (theme.deck_base[0] + theme.under_base[0]),
                    0.5f * (theme.deck_base[1] + theme.under_base[1]),
                    0.5f * (theme.deck_base[2] + theme.under_base[2]),
                };
            }

            // Flush Y-sheared top armored cap (kSolidVS uses transpose(inverse(uModel)) for exact normals)
            if (cap_h > 1e-4f) {
                Mat4 cap_m = Mat4::identity();
                cap_m.m[0] = bw;
                cap_m.m[1] = tr - tl;
                cap_m.m[5] = cap_h;
                cap_m.m[10] = 3.04f;
                cap_m.m[12] = bcx;
                cap_m.m[13] = 0.5f * (tl + tr) - cap_h * 0.5f;
                opaque_solids_.push_back(SolidDraw{
                    &unit_box_,
                    cap_m,
                    blk_cap_col,
                    theme.deck_trim,
                    1.0f,
                    0.74f,
                    0.03f,
                    0.0f,
                    0.44f,
                    0.0f,
                });
            }

            // Sloped wedge fill between (min_top - cap_h) and (max_top - cap_h)
            if (rise > 1e-4f) {
                const float wy_mid = (min_top - cap_h) + rise * 0.5f;
                Mat4 wm = Mat4::identity();
                if (tr >= tl) {
                    wm = make_trs(Vec3f{bcx, wy_mid, 0.0f}, Vec3f{bw, rise, 3.00f});
                } else {
                    // Rotate unit_wedge_ 180 deg around Y (negating X and Z keeps det > 0 & CCW winding!)
                    wm.m[0] = -bw;
                    wm.m[5] = rise;
                    wm.m[10] = -3.00f;
                    wm.m[12] = bcx;
                    wm.m[13] = wy_mid;
                }
                opaque_solids_.push_back(SolidDraw{
                    &unit_wedge_,
                    wm,
                    blk_body_col,
                    blk_rim_col,
                    1.0f,
                    0.58f,
                    0.0f,
                    0.0f,
                    0.46f,
                    0.0f,
                });
            }

            // Flat base slab below min_top - cap_h
            if (body_h > 1e-4f) {
                opaque_solids_.push_back(SolidDraw{
                    is_multi_solid ? &unit_box_ : &bevel_slab_,
                    make_trs(Vec3f{bcx, bot + body_h * 0.5f, 0.0f}, Vec3f{bw, body_h, 3.00f}),
                    blk_body_col,
                    blk_rim_col,
                    1.0f,
                    0.58f,
                    0.0f,
                    0.0f,
                    0.46f,
                    0.0f,
                });
            }

            // Crisp luminous sloped top rails always on; lower rectangular box outlines only for Custom/edited stages
            push_line(opaque_lines_, Vec3f{bx0_s, tl + 0.02f, 1.54f}, Vec3f{bx1_s, tr + 0.02f, 1.54f},
                      theme.deck_trim[0], theme.deck_trim[1], theme.deck_trim[2], 0.98f);
            push_line(opaque_lines_, Vec3f{bx0_s, tl + 0.02f, -1.54f}, Vec3f{bx1_s, tr + 0.02f, -1.54f},
                      theme.deck_rim[0], theme.deck_rim[1], theme.deck_rim[2], 0.72f);
            if (draw_legacy_box_wire) {
                if (cap_h > 1e-4f) {
                    push_line(opaque_lines_, Vec3f{bx0_s, tl - cap_h, 1.54f}, Vec3f{bx1_s, tr - cap_h, 1.54f},
                              theme.deck_rim[0], theme.deck_rim[1], theme.deck_rim[2], 0.74f);
                }
                push_line(opaque_lines_, Vec3f{bx0_s, bot, 1.52f}, Vec3f{bx1_s, bot, 1.52f},
                          theme.deck_rim[0], theme.deck_rim[1], theme.deck_rim[2], 0.68f);
                if (sim::is_solid_wall_exposed(stage, si, false, blk.bottom_y, blk.top_y_left)) {
                    push_line(opaque_lines_, Vec3f{bx0_s, bot, 1.52f}, Vec3f{bx0_s, tl, 1.52f},
                              theme.deck_rim[0], theme.deck_rim[1], theme.deck_rim[2], 0.76f);
                }
                if (sim::is_solid_wall_exposed(stage, si, true, blk.bottom_y, blk.top_y_right)) {
                    push_line(opaque_lines_, Vec3f{bx1_s, bot, 1.52f}, Vec3f{bx1_s, tr, 1.52f},
                              theme.deck_rim[0], theme.deck_rim[1], theme.deck_rim[2], 0.76f);
                }
            }

            // Highway dashed centerline decoration on Neon Overpass
            if (blk.style_hint == 4u && bw > 2.5f) {
                const int dashes = std::max(2, static_cast<int>(bw * 0.45f));
                for (int d = 0; d < dashes; ++d) {
                    const float u0 = (static_cast<float>(d) + 0.15f) / static_cast<float>(dashes);
                    const float u1 = (static_cast<float>(d) + 0.62f) / static_cast<float>(dashes);
                    const float lx0 = bx0_s + bw * u0;
                    const float lx1 = bx0_s + bw * u1;
                    const float ly0 = tl + (tr - tl) * u0 - 0.16f;
                    const float ly1 = tl + (tr - tl) * u1 - 0.16f;
                    push_line(opaque_lines_, Vec3f{lx0, ly0, 1.55f}, Vec3f{lx1, ly1, 1.55f},
                              theme.accent_micro[0], theme.accent_micro[1], theme.accent_micro[2], 0.80f);
                }
            }
        }

        // Sculpted Brutalist Prism stage architecture set-pieces (canonical built-ins) OR dynamic trim (Custom / edited!)
        if (use_canonical_arch) {
            push_stage_kit(stage_arch_kits_[arch_idx], Mat4::identity());
            if (theme.backdrop_style == StageBackdropStyle::FloatingIsle) {
                // Concentric luminous levitation rings below Skyward Sanctuary's inverted crystal keel
                push_circle_xz(
                    opaque_lines_, deck_cx, by - 5.4f, 0.0f, deck_w * 0.34f, 32,
                    theme.deck_rim[0], theme.deck_rim[1], theme.deck_rim[2], 0.42f);
                push_circle_xz(
                    opaque_lines_, deck_cx, by - 7.1f, 0.0f, deck_w * 0.21f, 28,
                    theme.accent_micro[0], theme.accent_micro[1], theme.accent_micro[2], 0.36f);
            }
        } else {
            // Dynamic Brutalist Prism technical fascia & underside keel fitted cleanly to any Custom / Stage Studio layout
            for (uint8_t si = 0u; si < sc; ++si) {
                const sim::SolidBlockDef blk = sim::effective_solid(stage, si);
                const float bx0_s = to_f(blk.x_min);
                const float bx1_s = to_f(blk.x_max);
                const float bw = bx1_s - bx0_s;
                const float bcx = 0.5f * (bx0_s + bx1_s);
                const float tl = to_f(blk.top_y_left);
                const float tr = to_f(blk.top_y_right);
                const float bot = to_f(blk.bottom_y);
                const float min_top = std::min(tl, tr);
                const float bh = min_top - bot;
                if (bw > 2.0f && bh > 1.2f) {
                    opaque_solids_.push_back(SolidDraw{
                        &bevel_slab_,
                        make_trs(Vec3f{bcx, bot - 0.55f, 0.0f}, Vec3f{bw * 0.72f, 1.1f, 2.25f}),
                        sub_base, theme.deck_rim, 1.0f, 0.56f, 0.0f, 0.0f, 0.48f, 0.0f});
                    push_rect_xy(
                        opaque_lines_, bx0_s + 0.45f, bot + 0.40f, bx1_s - 0.45f, min_top - 0.45f, 1.55f,
                        theme.deck_rim[0], theme.deck_rim[1], theme.deck_rim[2], 0.58f);
                    const float mk = std::min(1.0f, bw * 0.14f);
                    push_line(opaque_lines_, Vec3f{bx0_s + 0.35f, tl - 0.35f, 1.57f}, Vec3f{bx0_s + 0.35f + mk, tl - 0.35f, 1.57f},
                              theme.accent_micro[0], theme.accent_micro[1], theme.accent_micro[2], 0.88f);
                    push_line(opaque_lines_, Vec3f{bx1_s - 0.35f, tr - 0.35f, 1.57f}, Vec3f{bx1_s - 0.35f - mk, tr - 0.35f, 1.57f},
                              theme.accent_micro[0], theme.accent_micro[1], theme.accent_micro[2], 0.88f);
                }
            }
            (void)deck_cy;
        }

        // Sculpted Brutalist Prism ledge grab-fangs (positive-det rot_y = 0 or pi; zero phantom ledges!)
        const std::size_t ledge_n = std::min<std::size_t>(stage.ledge_count, sim::kMaxLedges);
        for (std::size_t l = 0; l < ledge_n; ++l) {
            const sim::LedgeDef& ledge = stage.ledges[l];
            const float lx = to_f(ledge.grab_pos.x);
            const float ly = to_f(ledge.grab_pos.y);
            const int8_t occ = state.stage.ledge_occupant[l];
            std::array<float, 3> cap_col = theme.ledge_default;
            float emi_scale = 1.0f;
            if (occ >= 0 && static_cast<std::size_t>(occ) < sim::kMaxPlayers) {
                const auto acc = player_accent_color(highlights.player_color_slots[static_cast<std::size_t>(occ)]);
                cap_col = {acc[0], acc[1], acc[2]};
                emi_scale = 1.30f;
            }
            const Mat4 lm = make_euler_trs(
                Vec3f{lx, ly, 0.0f},
                Vec3f{0.0f, (ledge.facing > 0) ? 0.0f : kPi, 0.0f},
                Vec3f{1.0f, 1.0f, 1.0f});
            push_stage_kit(ledge_cap_kit_, lm, &cap_col, emi_scale);
        }
    }

    // 2b. Sculpted 3D Stage Hazards & Warning Telegraphs (active when hazards_enabled != 0u; calm dormant props when OFF)
    {
        const uint8_t hc = std::min<uint8_t>(stage.hazard_count, static_cast<uint8_t>(sim::kMaxStageHazards));
        const bool hz_on = (state.stage.hazards_enabled != 0u);
        for (uint8_t hi = 0u; hi < hc; ++hi) {
            const sim::StageHazardDef& h = stage.hazards[hi];
            if (h.kind == sim::HazardKind::None) {
                continue;
            }
            const sim::HazardRuntimeState hrs = sim::evaluate_stage_hazard(h, state.stage.stage_timer);
            const float hx0 = to_f(hrs.cur_x_min);
            const float hx1 = to_f(hrs.cur_x_max);
            const float hy0 = to_f(hrs.cur_y_min);
            const float hy1 = to_f(hrs.cur_y_max);
            const float hw = std::max(0.1f, hx1 - hx0);
            const float hh = std::max(0.1f, hy1 - hy0);
            const float hcx = 0.5f * (hx0 + hx1);
            const float hcy = 0.5f * (hy0 + hy1);
            const float pulse = 0.5f + 0.5f * std::sin(anim_time_sec * 16.0f + static_cast<float>(hi) * 1.7f);

            switch (h.kind) {
                case sim::HazardKind::PassingVehicle: {
                    const float edge_x = (h.dir_x >= 0) ? to_f(h.x_min) : to_f(h.x_max);
                    if (!hz_on) {
                        opaque_solids_.push_back(SolidDraw{
                            &chamfer_box_,
                            make_trs(Vec3f{edge_x * 0.62f, hy0 + 0.35f, -1.6f}, Vec3f{0.45f, 0.70f, 0.45f}),
                            theme.under_base, theme.deck_rim, 1.0f, 0.45f, 0.08f, 0.0f, 0.46f, 0.0f});
                        break;
                    }
                    if (hrs.phase == sim::HazardPhase::Warning) {
                        const float warn_a = 0.40f + 0.52f * pulse;
                        push_line(additive_lines_, Vec3f{to_f(h.x_min), hy0 + 0.08f, 1.56f},
                                  Vec3f{to_f(h.x_max), hy0 + 0.08f, 1.56f}, 1.0f, 0.22f, 0.38f, warn_a);
                        push_arrow_xy(additive_lines_,
                                      Vec3f{edge_x * 0.62f, hcy, 1.58f},
                                      (h.dir_x >= 0 ? 3.2f : -3.2f), 0.0f,
                                      1.0f, 0.72f, 0.18f, warn_a);
                        opaque_solids_.push_back(SolidDraw{
                            &unit_octa_,
                            make_trs(Vec3f{edge_x * 0.62f, hy1 + 0.5f, 0.0f}, Vec3f{0.65f, 0.65f, 0.65f}),
                            {1.0f, 0.25f, 0.35f}, {1.0f, 0.92f, 0.55f}, 1.0f, 0.90f, 0.65f + 0.25f * pulse});
                    } else if (hrs.phase == sim::HazardPhase::Active) {
                        // Sculpted angular Hover-Speeder (positive-det rot_y = pi when moving left!)
                        const Mat4 vm = make_euler_trs(
                            Vec3f{hcx, hcy, 0.0f},
                            Vec3f{0.0f, (h.dir_x >= 0) ? 0.0f : kPi, 0.0f},
                            Vec3f{hw, hh, 2.55f});
                        push_stage_kit(hazard_kits_[static_cast<std::size_t>(StageHazardVisualKind::HoverSpeeder)], vm);
                        push_line(additive_lines_, Vec3f{hx0, hy0 + 0.12f, 1.48f}, Vec3f{hx1, hy0 + 0.12f, 1.48f},
                                  1.0f, 0.35f, 0.75f, 0.95f);
                    }
                    break;
                }
                case sim::HazardKind::LavaZone: {
                    if (!hz_on) {
                        // Cooled dark basalt crust sitting flush with the trench collision floor (hy0)
                        float crust_cy = 0.0f;
                        float crust_h = 0.0f;
                        compute_dormant_lava_crust_box(hy0, crust_cy, crust_h);
                        opaque_solids_.push_back(SolidDraw{
                            &unit_box_,
                            make_trs(Vec3f{hcx, crust_cy, 0.0f}, Vec3f{hw, crust_h, 2.96f}),
                            theme.under_base, theme.deck_base, 1.0f, 0.30f, 0.02f, 0.0f, 0.52f, 0.0f});
                        push_line(opaque_lines_, Vec3f{hx0, hy0 + 0.02f, 1.50f}, Vec3f{hx1, hy0 + 0.02f, 1.50f},
                                  theme.deck_rim[0] * 0.35f, theme.deck_rim[1] * 0.35f, theme.deck_rim[2] * 0.35f, 0.50f);
                        break;
                    }
                    const float surf_y = hy1 - 0.06f + 0.05f * std::sin(anim_time_sec * 4.2f);
                    const Mat4 lm = make_trs(Vec3f{hcx, hcy, 0.0f}, Vec3f{hw, hh, 2.94f});
                    push_stage_kit(
                        hazard_kits_[static_cast<std::size_t>(StageHazardVisualKind::LavaCrustChunk)],
                        lm, nullptr, 0.92f + 0.16f * pulse);
                    push_line(additive_lines_, Vec3f{hx0, surf_y, 1.50f}, Vec3f{hx1, surf_y, 1.50f},
                              1.0f, 0.86f, 0.28f, 0.92f);
                    break;
                }
                case sim::HazardKind::MagmaGeyser: {
                    if (!hz_on) {
                        break;
                    }
                    if (hrs.phase == sim::HazardPhase::Warning) {
                        const float warn_a = 0.28f + 0.45f * pulse;
                        alpha_solids_.push_back(SolidDraw{
                            &unit_box_,
                            make_trs(Vec3f{hcx, hcy, 0.0f}, Vec3f{hw * 0.42f, hh, 0.9f}),
                            {1.0f, 0.48f, 0.10f}, {1.0f, 0.90f, 0.35f}, warn_a * 0.55f, 0.7f, 0.75f});
                        push_line(additive_lines_, Vec3f{hcx, hy0, 0.9f}, Vec3f{hcx, hy1, 0.9f},
                                  1.0f, 0.78f, 0.22f, warn_a);
                    } else if (hrs.phase == sim::HazardPhase::Active) {
                        const Mat4 gm = make_euler_trs(
                            Vec3f{hcx, hcy, 0.0f},
                            Vec3f{0.0f, anim_t * 1.4f, 0.0f},
                            Vec3f{hw * 0.92f, hh, 2.15f});
                        push_stage_kit(
                            hazard_kits_[static_cast<std::size_t>(StageHazardVisualKind::MagmaGeyserPlume)],
                            gm, nullptr, 0.95f + 0.15f * pulse);
                    }
                    break;
                }
                case sim::HazardKind::WaterfallCurrent: {
                    if (!hz_on) {
                        alpha_solids_.push_back(SolidDraw{
                            &unit_box_,
                            make_trs(Vec3f{hcx, hcy, -1.65f}, Vec3f{hw * 0.70f, hh, 0.25f}),
                            {0.18f, 0.48f, 0.52f}, {0.42f, 0.78f, 0.82f}, 0.14f, 0.35f, 0.08f, 0.0f, 0.30f, 0.0f});
                        break;
                    }
                    const bool surging = (hrs.phase == sim::HazardPhase::Active);
                    const bool warning = (hrs.phase == sim::HazardPhase::Warning);
                    const float wf_alpha_scale = surging ? 1.05f : (warning ? (0.85f + 0.15f * pulse) : 0.72f);
                    const float wf_emi_scale = surging ? 1.10f : (warning ? 0.90f : 0.70f);
                    const Mat4 wm = make_trs(Vec3f{hcx, hcy, -0.62f}, Vec3f{hw, hh, 1.35f});
                    push_stage_kit(
                        hazard_kits_[static_cast<std::size_t>(StageHazardVisualKind::WaterfallCurtain)],
                        wm, nullptr, wf_emi_scale, wf_alpha_scale);
                    const float fall_speed = surging ? 22.0f : 11.5f;
                    const float streak_z = waterfall_streak_render_z();
                    for (int st = 0; st < 8; ++st) {
                        const float u = (static_cast<float>(st) + 0.5f) / 8.0f;
                        const float sx = hx0 + hw * u;
                        const float drop = std::fmod(std::fabs(anim_time_sec * fall_speed + static_cast<float>(st) * 5.7f), hh);
                        const float sy1 = hy1 - drop;
                        const float sy0 = std::max(hy0, sy1 - (surging ? 4.8f : 3.0f));
                        push_line(additive_lines_, Vec3f{sx, sy1, streak_z}, Vec3f{sx, sy0, streak_z},
                                  0.65f, 0.96f, 1.0f, surging ? 0.76f : 0.42f);
                    }
                    break;
                }
                case sim::HazardKind::ThrusterBlast: {
                    const float noz_x = (h.dir_x < 0) ? hx1 : hx0;
                    const float rot_y = (h.dir_x < 0) ? 0.0f : kPi;
                    // Sculpted octagonal armored thruster nacelle mounted solidly to the stern
                    const Mat4 nm = make_euler_trs(
                        Vec3f{noz_x + (h.dir_x < 0 ? 0.72f : -0.72f), hcy, 0.0f},
                        Vec3f{0.0f, rot_y, 0.0f},
                        Vec3f{2.35f, hh * 0.96f, 2.70f});
                    if (!hz_on) {
                        push_stage_kit(
                            hazard_kits_[static_cast<std::size_t>(StageHazardVisualKind::ThrusterNacelle)],
                            nm, nullptr, 0.22f);
                        break;
                    }
                    if (hrs.phase == sim::HazardPhase::Warning) {
                        const float wa = 0.42f + 0.50f * pulse;
                        const std::array<float, 3> warn_col{1.0f, 0.58f, 0.14f};
                        push_stage_kit(
                            hazard_kits_[static_cast<std::size_t>(StageHazardVisualKind::ThrusterNacelle)],
                            nm, &warn_col, 1.10f + 0.25f * pulse);
                        push_rect_xy(additive_lines_, hx0, hy0, hx1, hy1, 0.9f, 1.0f, 0.58f, 0.18f, wa);
                    } else if (hrs.phase == sim::HazardPhase::Active) {
                        push_stage_kit(
                            hazard_kits_[static_cast<std::size_t>(StageHazardVisualKind::ThrusterNacelle)],
                            nm, nullptr, 1.25f);
                        const Mat4 pm = make_euler_trs(
                            Vec3f{hcx, hcy, 0.0f},
                            Vec3f{0.0f, rot_y, 0.0f},
                            Vec3f{hw, hh * 0.92f, 2.10f});
                        push_stage_kit(
                            hazard_kits_[static_cast<std::size_t>(StageHazardVisualKind::ThrusterPlume)],
                            pm, nullptr, 0.98f + 0.14f * pulse);
                        const float tip_x = (h.dir_x < 0) ? hx0 : hx1;
                        push_line(additive_lines_, Vec3f{noz_x, hcy, 1.1f}, Vec3f{tip_x, hcy, 1.1f},
                                  0.85f, 0.98f, 1.0f, 0.95f);
                    } else {
                        push_stage_kit(
                            hazard_kits_[static_cast<std::size_t>(StageHazardVisualKind::ThrusterNacelle)],
                            nm, nullptr, 0.52f);
                    }
                    break;
                }
                case sim::HazardKind::None:
                default:
                    break;
            }
        }
    }

    // 3. Pass-through platforms (faceted beveled slabs + sculpted Brutalist end-caps + dynamic chasm arch truss)
    for (uint8_t p = 0u; p < stage.platform_count && p < sim::kMaxPlatforms; ++p) {
        const sim::PlatformDef& plat = stage.platforms[p];
        const float px0 = to_f(plat.x_min);
        const float px1 = to_f(plat.x_max);
        const float pw = px1 - px0;
        const float py = to_f(plat.y);
        const bool is_sel = (static_cast<int>(p) == highlights.selected_platform);
        const std::array<float, 3> p_base = is_sel ? std::array<float, 3>{0.58f, 0.44f, 0.08f} : theme.plat_base;
        const std::array<float, 3> p_rim = is_sel ? std::array<float, 3>{1.0f, 0.85f, 0.15f} : theme.plat_rim;
        alpha_solids_.push_back(SolidDraw{
            &bevel_slab_,
            make_trs(Vec3f{0.5f * (px0 + px1), py - 0.09f, 0.0f}, Vec3f{pw, 0.18f, 2.25f}),
            p_base,
            p_rim,
            is_sel ? 0.72f : 0.56f,
            0.76f,
            is_sel ? 0.45f : 0.18f,
            0.0f,
            0.38f,
            0.0f,
        });
        if (pw >= 1.5f) {
            const std::array<float, 3> cap_trim = is_sel ? std::array<float, 3>{1.0f, 0.85f, 0.15f} : theme.plat_rim;
            const Mat4 cap_l = make_euler_trs(Vec3f{px0, py, 0.0f}, Vec3f{0.0f, kPi, 0.0f}, Vec3f{1.0f, 1.0f, 1.0f});
            const Mat4 cap_r = make_euler_trs(Vec3f{px1, py, 0.0f}, Vec3f{0.0f, 0.0f, 0.0f}, Vec3f{1.0f, 1.0f, 1.0f});
            push_stage_kit(platform_endcap_kit_, cap_l, &cap_trim, is_sel ? 1.25f : 0.95f);
            push_stage_kit(platform_endcap_kit_, cap_r, &cap_trim, is_sel ? 1.25f : 0.95f);
        }
        // Dynamic shallow arched bridge under-truss hugging platforms[0] on CalderaForge & CascadeGorge
        if (p == 0u && pw >= 2.0f &&
            (theme.backdrop_style == StageBackdropStyle::CalderaVolcano ||
             theme.backdrop_style == StageBackdropStyle::CascadeCanyon)) {
            const Mat4 am = make_trs(Vec3f{0.5f * (px0 + px1), py - 0.14f, 0.0f}, Vec3f{pw, 0.78f, 1.0f});
            push_stage_kit(platform_arch_truss_kit_, am);
        }
        if (is_sel) {
            push_rect_xy(overlay_lines_, px0, py - 0.18f, px1, py + 0.02f, 1.16f, 1.0f, 0.85f, 0.15f, 1.0f);
            push_line(overlay_lines_, Vec3f{px0, py + 0.02f, -1.16f}, Vec3f{px1, py + 0.02f, -1.16f}, 1.0f, 0.85f, 0.15f, 0.9f);
        } else {
            push_line(opaque_lines_, Vec3f{px0, py + 0.01f, 1.14f}, Vec3f{px1, py + 0.01f, 1.14f},
                      theme.plat_rail[0], theme.plat_rail[1], theme.plat_rail[2], 0.98f);
            push_line(opaque_lines_, Vec3f{px0, py + 0.01f, -1.14f}, Vec3f{px1, py + 0.01f, -1.14f},
                      theme.plat_rim[0] * 0.78f, theme.plat_rim[1] * 0.78f, theme.plat_rim[2] * 0.78f, 0.72f);
            push_line(opaque_lines_, Vec3f{px0, py + 0.01f, -1.14f}, Vec3f{px0, py + 0.01f, 1.14f},
                      theme.plat_rail[0], theme.plat_rail[1], theme.plat_rail[2], 0.82f);
            push_line(opaque_lines_, Vec3f{px1, py + 0.01f, -1.14f}, Vec3f{px1, py + 0.01f, 1.14f},
                      theme.plat_rail[0], theme.plat_rail[1], theme.plat_rail[2], 0.82f);
        }
    }
    }  // if (!portrait_mode)

    // Global 18f Super-Flash dramatic dim-vignette backdrop & spotlight flare centered on Ultimate users
    if (!portrait_mode && state.stage.super_flash_frames > 0u) {
        const float sf_t = std::clamp(static_cast<float>(state.stage.super_flash_frames) / 18.0f, 0.0f, 1.0f);
        const float dim_a = 0.62f * (0.45f + 0.55f * sf_t);
        alpha_solids_.push_back(SolidDraw{
            &unit_box_,
            make_trs(Vec3f{camera.target().x, camera.target().y, -2.4f}, Vec3f{160.0f, 100.0f, 0.05f}),
            {0.008f, 0.010f, 0.018f},
            {0.008f, 0.010f, 0.018f},
            dim_a, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
        });
        for (std::size_t si = 0u; si < sim::kMaxPlayers; ++si) {
            const sim::FighterState& uf = state.fighters[si];
            if (uf.active == 0u || uf.action_state != sim::ActionState::Ultimate || uf.special_phase != 0u) {
                continue;
            }
            const auto sig = character_signature_accent(uf.character_id);
            const Vec3f uc{to_f(uf.pos.x), to_f(uf.pos.y) + 1.0f, -0.3f};
            const float pulse_r = 2.1f + (1.0f - sf_t) * 3.8f;
            additive_solids_.push_back(SolidDraw{
                &unit_sphere_,
                make_trs(uc, Vec3f{1.35f * (0.7f + 0.5f * sf_t), 1.35f * (0.7f + 0.5f * sf_t), 0.15f}),
                {sig[0], sig[1], sig[2]},
                {1.0f, 1.0f, 1.0f},
                0.28f * sf_t, 0.95f, 1.0f,
            });
            push_circle_xy(additive_lines_, uc.x, uc.y, 0.18f, pulse_r, 32,
                           sig[0], sig[1], sig[2], 0.92f * sf_t);
            push_circle_xy(additive_lines_, uc.x, uc.y, 0.20f, pulse_r * 0.58f, 24,
                           1.0f, 0.98f, 0.88f, 0.88f * sf_t);
            for (int ray = 0; ray < 8; ++ray) {
                const float ra = (static_cast<float>(ray) / 8.0f) * kTwoPi + (1.0f - sf_t) * 0.45f;
                push_line(additive_lines_,
                          Vec3f{uc.x + std::cos(ra) * 0.9f, uc.y + std::sin(ra) * 0.9f, 0.16f},
                          Vec3f{uc.x + std::cos(ra) * (pulse_r * 1.65f), uc.y + std::sin(ra) * (pulse_r * 1.65f), 0.16f},
                          (ray % 2 == 0) ? 1.0f : sig[0],
                          (ray % 2 == 0) ? 0.98f : sig[1],
                          (ray % 2 == 0) ? 0.88f : sig[2],
                          0.82f * sf_t);
            }
        }
    }

    // Shared helper to push a multi-material Brutalist Prism item mesh kit (held or world)
    auto push_item_kit = [&](const GpuItemKit& ik,
                             const Mat4& model,
                             float alpha = 1.0f,
                             float emi_pulse = 1.0f,
                             const std::array<float, 3>* override_emi = nullptr) {
        auto& dst = (alpha < 0.99f) ? alpha_solids_ : opaque_solids_;
        const std::array<float, 3> emi_col =
            (override_emi != nullptr) ? *override_emi : ik.emissive_rgb;
        const std::array<float, 3> obs_base{0.095f, 0.108f, 0.132f};
        const std::array<float, 3> obs_rim{
            std::min(1.0f, emi_col[0] * 0.62f + 0.16f),
            std::min(1.0f, emi_col[1] * 0.62f + 0.16f),
            std::min(1.0f, emi_col[2] * 0.62f + 0.16f),
        };
        const std::array<float, 3> acc_rim{
            std::min(1.0f, emi_col[0] * 0.78f + 0.20f),
            std::min(1.0f, emi_col[1] * 0.78f + 0.20f),
            std::min(1.0f, emi_col[2] * 0.78f + 0.20f),
        };
        const std::array<float, 3> emi_rim{
            std::min(1.0f, emi_col[0] * 0.50f + 0.50f),
            std::min(1.0f, emi_col[1] * 0.50f + 0.50f),
            std::min(1.0f, emi_col[2] * 0.50f + 0.50f),
        };
        for (const GpuSculptedSubMesh& sm : ik.parts) {
            if (sm.mesh.vao == 0u || sm.mesh.vertex_count <= 0) {
                continue;
            }
            const ArmorMaterialRole role = static_cast<ArmorMaterialRole>(sm.role);
            std::array<float, 3> col = obs_base;
            std::array<float, 3> rim = obs_rim;
            float em = 0.0f;
            float fc = 0.55f;
            float bb = 0.0f;
            if (role == ArmorMaterialRole::Accent) {
                col = ik.accent_rgb;
                rim = acc_rim;
                em = sm.emissive * 0.45f * emi_pulse;
                fc = 0.42f;
                bb = 0.30f * emi_pulse;
            } else if (role == ArmorMaterialRole::Emissive) {
                col = emi_col;
                rim = emi_rim;
                em = std::clamp(sm.emissive * emi_pulse, 0.55f, 1.35f);
                fc = 0.16f;
                bb = 1.25f * emi_pulse;
            }
            dst.push_back(SolidDraw{
                &sm.mesh,
                model,
                col,
                rim,
                alpha,
                sm.spec_strength,
                em,
                0.0f,
                fc,
                bb,
            });
        }
    };

    // 4. Active 19-bone Archetype-Distinct Procedural 3D Fighters
    for (std::size_t i = 0; i < sim::kMaxPlayers; ++i) {
        const sim::FighterState& f = state.fighters[i];
        if (f.active == 0u ||
            f.action_state == sim::ActionState::Inactive ||
            f.action_state == sim::ActionState::Swallowed ||
            f.action_state == sim::ActionState::KoDelay) {
            continue;
        }

        const sim::CharacterDef& def = sim::effective_character_def(f, rules);
        const FighterSilhouetteSpec sil = fighter_silhouette_for(def.anim_style);
        const uint16_t slot_idle_phase = static_cast<uint16_t>(i * sim::kIdleSlotPhaseStep);
        const RenderSkeletonPose pose =
            (i == 0u && highlights.override_p0_pose)
                ? to_render_pose(highlights.p0_override_pose, Vec3f{to_f(f.pos.x), to_f(f.pos.y), 0.0f}, true)
                : interpolate_fighter_pose(
                      prev_state.fighters[i], f, rules, interp_alpha, slot_idle_phase,
                      static_cast<sim::StageId>(state.stage.stage_id));
        const auto acc = portrait_mode
                             ? character_signature_accent(portrait_cid)
                             : player_accent_color(highlights.player_color_slots[i]);

        Vec3f jitter{0.0f, 0.0f, 0.0f};
        if (f.hitlag_frames > 0u) {
            jitter.x = ((render_tick & 1u) != 0u) ? 0.06f : -0.06f;
        }

        auto bone_pos = [&](sim::BoneId bid) -> Vec3f {
            return add(pose.bones[static_cast<std::size_t>(bid)].pos, jitter);
        };

        // Brutalist Prism 3-role material palette tinted cleanly by player's selected 6-color swatch:
        // Rich sculpted gunmetal-obsidian facets + vibrant anodized accent plates + saturated glowing trim/visors!
        std::array<float, 3> obsidian_base = {
            0.118f + acc[0] * 0.042f,
            0.125f + acc[1] * 0.042f,
            0.148f + acc[2] * 0.042f,
        };
        std::array<float, 3> accent_base = {
            std::min(1.0f, 0.07f + acc[0] * 0.84f),
            std::min(1.0f, 0.07f + acc[1] * 0.84f),
            std::min(1.0f, 0.07f + acc[2] * 0.84f),
        };
        std::array<float, 3> emissive_base = {
            std::min(1.0f, acc[0] * 0.88f + 0.12f),
            std::min(1.0f, acc[1] * 0.88f + 0.12f),
            std::min(1.0f, acc[2] * 0.88f + 0.12f),
        };
        std::array<float, 3> body_rim = {acc[0] * 0.68f, acc[1] * 0.68f, acc[2] * 0.68f};
        std::array<float, 3> accent_rim = {
            std::min(1.0f, acc[0] * 0.90f + 0.16f),
            std::min(1.0f, acc[1] * 0.90f + 0.16f),
            std::min(1.0f, acc[2] * 0.90f + 0.16f),
        };
        std::array<float, 3> emissive_rim = {
            std::min(1.0f, acc[0] * 0.68f + 0.32f),
            std::min(1.0f, acc[1] * 0.68f + 0.32f),
            std::min(1.0f, acc[2] * 0.68f + 0.32f),
        };
        std::array<float, 3> shell_base = {
            std::min(1.0f, 0.72f + acc[0] * 0.08f),
            std::min(1.0f, 0.68f + acc[1] * 0.08f),
            std::min(1.0f, 0.58f + acc[2] * 0.08f),
        };
        std::array<float, 3> shell_rim = {
            body_rim[0] * 0.55f + 0.38f,
            body_rim[1] * 0.55f + 0.36f,
            body_rim[2] * 0.55f + 0.30f,
        };
        std::array<float, 3> hazard_amber_base = {0.961f, 0.620f, 0.043f};
        std::array<float, 3> hazard_amber_rim = {1.00f, 0.84f, 0.38f};
        // Concept B 3-stance material palettes for Fluxo (Hydro white-silver/aqua, Bio slate-teal/jade, Pyro charcoal/molten)
        if (def.anim_style == sim::AnimStyle::FluxHydro) {
            obsidian_base = {0.095f, 0.125f, 0.165f};
            shell_base = {0.81f, 0.86f, 0.92f};
            accent_base = {0.04f, 0.76f, 0.96f};
            emissive_base = {0.0f, 0.831f, 1.0f};
            body_rim = portrait_mode ? std::array<float, 3>{0.231f, 0.510f, 0.965f}
                                     : std::array<float, 3>{0.0f * 0.88f + acc[0] * 0.12f,
                                                            0.831f * 0.88f + acc[1] * 0.12f,
                                                            1.0f * 0.88f + acc[2] * 0.12f};
            accent_rim = {0.42f, 0.94f, 1.0f};
            emissive_rim = {0.58f, 0.96f, 1.0f};
            shell_rim = {0.66f, 0.86f, 0.98f};
        } else if (def.anim_style == sim::AnimStyle::FluxBio) {
            obsidian_base = {0.088f, 0.122f, 0.132f};
            shell_base = {0.23f, 0.44f, 0.42f};
            accent_base = {0.09f, 0.78f, 0.54f};
            emissive_base = {0.10f, 0.94f, 0.62f};
            body_rim = {0.063f * 0.88f + acc[0] * 0.12f,
                        0.725f * 0.88f + acc[1] * 0.12f,
                        0.506f * 0.88f + acc[2] * 0.12f};
            accent_rim = {0.38f, 0.96f, 0.72f};
            emissive_rim = {0.56f, 1.0f, 0.80f};
            shell_rim = {0.24f, 0.74f, 0.62f};
        } else if (def.anim_style == sim::AnimStyle::FluxPyro) {
            obsidian_base = {0.095f, 0.088f, 0.098f};
            shell_base = {0.235f, 0.205f, 0.205f};
            accent_base = {0.96f, 0.34f, 0.10f};
            emissive_base = {1.0f, 0.302f, 0.102f};
            body_rim = {1.0f * 0.88f + acc[0] * 0.12f,
                        0.302f * 0.88f + acc[1] * 0.12f,
                        0.102f * 0.88f + acc[2] * 0.12f};
            accent_rim = {1.0f, 0.62f, 0.22f};
            emissive_rim = {1.0f, 0.72f, 0.28f};
            shell_rim = {0.82f, 0.38f, 0.18f};
        }
        float body_alpha = 1.0f;
        float emissive_scale = 1.0f;
        float bloom_scale = 1.0f;

        if (f.helpless != 0u) {
            obsidian_base = {0.10f, 0.11f, 0.13f};
            accent_base = {0.18f, 0.20f, 0.24f};
            emissive_base = {0.32f, 0.36f, 0.42f};
            shell_base = {0.30f, 0.31f, 0.33f};
            hazard_amber_base = {0.28f, 0.26f, 0.22f};
            body_rim = {0.32f, 0.37f, 0.44f};
            accent_rim = {0.42f, 0.48f, 0.56f};
            emissive_rim = {0.50f, 0.56f, 0.64f};
            shell_rim = {0.44f, 0.46f, 0.50f};
            hazard_amber_rim = {0.42f, 0.40f, 0.36f};
            emissive_scale = 0.18f;
            bloom_scale = 0.0f;
        }
        if (f.hitlag_frames > 0u) {
            obsidian_base = {0.48f, 0.56f, 0.64f};
            accent_base = {0.80f, 0.88f, 0.94f};
            emissive_base = {1.0f, 1.0f, 1.0f};
            shell_base = {0.92f, 0.94f, 0.96f};
            hazard_amber_base = {1.0f, 0.94f, 0.82f};
            body_rim = {1.0f, 1.0f, 1.0f};
            accent_rim = {1.0f, 1.0f, 1.0f};
            emissive_rim = {1.0f, 1.0f, 1.0f};
            shell_rim = {1.0f, 1.0f, 1.0f};
            hazard_amber_rim = {1.0f, 1.0f, 1.0f};
            emissive_scale = 1.40f;
        } else if (f.invuln_frames > 0u && ((render_tick / 3u) & 1u) == 0u) {
            body_rim = {0.75f, 0.96f, 1.0f};
            accent_rim = {0.88f, 0.98f, 1.0f};
            shell_rim = {0.88f, 0.98f, 1.0f};
            body_alpha = 0.68f;
        }

        auto& target_solids = (body_alpha < 0.99f) ? alpha_solids_ : opaque_solids_;

        auto push_sculpted = [&](const std::vector<GpuSculptedSubMesh>& parts,
                                 const Mat4& model,
                                 const std::array<float, 3>* override_rim = nullptr) {
            for (const GpuSculptedSubMesh& sm : parts) {
                if (sm.mesh.vao == 0u || sm.mesh.vertex_count <= 0) {
                    continue;
                }
                const ArmorMaterialRole role = static_cast<ArmorMaterialRole>(sm.role);
                std::array<float, 3> col = obsidian_base;
                std::array<float, 3> rim = (override_rim != nullptr) ? *override_rim : body_rim;
                float em = 0.0f;
                float fc = 0.42f;
                float bb = 0.0f;
                if (role == ArmorMaterialRole::Accent) {
                    col = accent_base;
                    rim = (override_rim != nullptr) ? *override_rim : accent_rim;
                    em = sm.emissive * 0.55f * emissive_scale;
                    fc = 0.34f;
                    bb = 0.36f * bloom_scale;
                } else if (role == ArmorMaterialRole::Emissive) {
                    col = (override_rim != nullptr) ? *override_rim : emissive_base;
                    rim = (override_rim != nullptr) ? *override_rim : emissive_rim;
                    em = std::clamp(sm.emissive, 0.60f, 0.92f) * emissive_scale;
                    fc = 0.14f;
                    bb = 0.95f * bloom_scale;
                } else if (role == ArmorMaterialRole::Shell) {
                    col = shell_base;
                    rim = (override_rim != nullptr) ? *override_rim : shell_rim;
                    em = (f.hitlag_frames > 0u) ? 0.36f : (sm.emissive * 0.25f * emissive_scale);
                    fc = 0.44f;
                    bb = (f.hitlag_frames > 0u) ? 0.45f : 0.0f;
                } else if (role == ArmorMaterialRole::HazardAmber) {
                    col = hazard_amber_base;
                    rim = (override_rim != nullptr) ? *override_rim : hazard_amber_rim;
                    em = sm.emissive * 0.48f * emissive_scale;
                    fc = 0.32f;
                    bb = 0.28f * bloom_scale;
                } else if (f.hitlag_frames > 0u) {
                    em = 0.32f;
                    bb = 0.50f;
                }
                target_solids.push_back(SolidDraw{
                    &sm.mesh,
                    model,
                    col,
                    rim,
                    body_alpha,
                    sm.spec_strength,
                    em,
                    0.0f,
                    fc,
                    bb,
                });
            }
        };

        auto add_inner_joint = [&](sim::BoneId a_id, sim::BoneId b_id, float rx, float rz) {
            const Vec3f pa = bone_pos(a_id);
            const Vec3f pb = bone_pos(b_id);
            target_solids.push_back(SolidDraw{
                &unit_prism_,
                make_segment_mat(pa, pb, rx, rz),
                obsidian_base,
                body_rim,
                body_alpha,
                0.52f,
                0.0f,
                0.0f,
                0.24f,
                0.0f,
            });
        };

        // Subtle custom-slot breadth scaling around the archetype's baseline silhouette
        const float sh_z = std::fabs(to_f(def.rest_offsets[static_cast<std::size_t>(sim::BoneId::ShoulderR)].z));
        const float bulk = std::clamp((sh_z > 0.01f ? sh_z : 0.22f) / 0.22f, 0.78f, 1.48f);
        const float mod = 0.72f + 0.28f * bulk;

        const std::size_t kit_idx =
            (static_cast<std::size_t>(def.anim_style) < fighter_kits_.size())
                ? static_cast<std::size_t>(def.anim_style)
                : 0u;
        const GpuArchetypeKit& kit = fighter_kits_[kit_idx];

        const auto& head_bt = pose.bones[static_cast<std::size_t>(sim::BoneId::Head)];
        const auto& chest_bt = pose.bones[static_cast<std::size_t>(sim::BoneId::Chest)];
        const auto& pelvis_bt = pose.bones[static_cast<std::size_t>(sim::BoneId::Pelvis)];
        const Vec3f mod_scale{mod, mod, mod};
        const Mat4 chest_m = make_bone_mat(chest_bt, jitter, Vec3f{}, mod_scale);
        const Mat4 pelvis_m = make_bone_mat(pelvis_bt, jitter, Vec3f{}, mod_scale);
        // Seat helmet snugly onto Neck collar (sim Head sits 0.25u above Neck)
        const Mat4 head_m = make_bone_mat(head_bt, jitter, Vec3f{0.0f, -0.055f * mod, 0.0f}, mod_scale);

        auto bone_fwd = [](const RenderBoneTransform& bt) noexcept -> Vec3f {
            return Vec3f{bt.rot[0], bt.rot[3], bt.rot[6]};
        };

        const bool is_carrying = (f.action_state == sim::ActionState::InhaleCarry && f.special_phase == 0u);
        const float carry_inflate = is_carrying ? 1.26f : 1.0f;
        const float mash_pulse = is_carrying
                                     ? std::clamp(static_cast<float>(f.special_aux >> 1u) / 5.0f, 0.0f, 1.0f)
                                     : 0.0f;
        const float carry_wobble =
            is_carrying
                ? ((0.018f + 0.055f * mash_pulse) *
                   std::sin(anim_t * (mash_pulse > 0.01f ? 48.0f : 14.0f) + static_cast<float>(i)))
                : 0.0f;
        std::array<float, 3> vic_acc = {acc[0], acc[1], acc[2]};
        bool has_swallowed_vic = false;
        if (is_carrying && f.grab_partner >= 0 &&
            static_cast<std::size_t>(f.grab_partner) < sim::kMaxPlayers) {
            const auto va = player_accent_color(
                highlights.player_color_slots[static_cast<std::size_t>(f.grab_partner)]);
            vic_acc = {va[0], va[1], va[2]};
            has_swallowed_vic = true;
            body_rim = {
                body_rim[0] * 0.58f + vic_acc[0] * 0.42f,
                body_rim[1] * 0.58f + vic_acc[1] * 0.42f,
                body_rim[2] * 0.58f + vic_acc[2] * 0.42f,
            };
            accent_rim = {
                accent_rim[0] * 0.62f + vic_acc[0] * 0.38f,
                accent_rim[1] * 0.62f + vic_acc[1] * 0.38f,
                accent_rim[2] * 0.62f + vic_acc[2] * 0.38f,
            };
        }

        const Vec3f orb_scale{
            mod * (carry_inflate + carry_wobble),
            mod * (carry_inflate - carry_wobble * 0.70f),
            mod * (is_carrying ? (1.22f + carry_wobble * 0.45f) : 1.0f),
        };
        const Mat4 orb_chest_m = make_bone_mat(chest_bt, jitter, Vec3f{}, orb_scale);

        if (sil.round_core) {
            // Zephyr (Floaty): 80-triangle geodesic icosphere + slanted glowing eyes + rear hover-vent
            push_sculpted(kit.chest, orb_chest_m);
            push_sculpted(kit.back_gear, orb_chest_m);
        } else {
            // Slim dark matte obsidian inner joint connectors (including Neck -> Head so helmets never float!)
            add_inner_joint(sim::BoneId::Pelvis, sim::BoneId::Spine, sil.torso_rx * 0.40f * mod, sil.torso_rz * 0.40f * mod);
            add_inner_joint(sim::BoneId::Chest, sim::BoneId::Neck, 0.078f * mod, 0.078f * mod);
            add_inner_joint(sim::BoneId::Neck, sim::BoneId::Head, 0.068f * mod, 0.068f * mod);
            add_inner_joint(sim::BoneId::Chest, sim::BoneId::ShoulderL, sil.upper_arm_r * 0.45f * mod, sil.upper_arm_r * 0.45f * mod);
            add_inner_joint(sim::BoneId::Chest, sim::BoneId::ShoulderR, sil.upper_arm_r * 0.45f * mod, sil.upper_arm_r * 0.45f * mod);
            add_inner_joint(sim::BoneId::Pelvis, sim::BoneId::HipL, sil.thigh_r * 0.45f * mod, sil.thigh_r * 0.45f * mod);
            add_inner_joint(sim::BoneId::Pelvis, sim::BoneId::HipR, sil.thigh_r * 0.45f * mod, sil.thigh_r * 0.45f * mod);

            push_sculpted(kit.pelvis, pelvis_m);
            push_sculpted(kit.tail, pelvis_m);
            push_sculpted(kit.chest, is_carrying ? orb_chest_m : chest_m);
            push_sculpted(kit.back_gear, is_carrying ? orb_chest_m : chest_m);
            push_sculpted(kit.head, head_m);
            push_sculpted(kit.head_accessory, head_m);
        }

        // Copied Ability Sculpted Headgear (clears Zephyr's geodesic orb crown cleanly even when puffed!)
        if (f.copied_character >= 0 &&
            static_cast<std::size_t>(f.copied_character) < sim::kCharacterCount) {
            const sim::CharacterId copied_cid = static_cast<sim::CharacterId>(f.copied_character);
            const sim::AnimStyle copied_style =
                (copied_cid == sim::CharacterId::Fluxo)
                    ? static_cast<sim::AnimStyle>(static_cast<uint8_t>(sim::AnimStyle::FluxHydro) + sim::fluxo_form(f))
                    : rules.character(copied_cid).anim_style;
            const std::size_t c_idx =
                (static_cast<std::size_t>(copied_style) < copied_gear_round_.size())
                    ? static_cast<std::size_t>(copied_style)
                    : 0u;
            std::array<float, 3> copy_rim{0.98f, 0.90f, 0.30f};
            if (copied_cid == sim::CharacterId::Fluxo) {
                const uint8_t fm = sim::fluxo_form(f);
                copy_rim = (fm == sim::kFluxoFormHydro) ? std::array<float, 3>{0.0f, 0.831f, 1.0f}
                         : ((fm == sim::kFluxoFormBio) ? std::array<float, 3>{0.063f, 0.725f, 0.506f}
                                                       : std::array<float, 3>{1.0f, 0.302f, 0.102f});
            }
            if (sil.round_core) {
                const Mat4 crown_m = make_bone_mat(
                    chest_bt, jitter, Vec3f{0.0f, 0.38f * mod * carry_inflate, 0.0f}, mod_scale);
                push_sculpted(copied_gear_round_[c_idx], crown_m, &copy_rim);
            } else {
                const Mat4 copy_m = make_bone_mat(head_bt, jitter, Vec3f{0.0f, 0.05f * mod, 0.0f}, mod_scale);
                push_sculpted(copied_gear_std_[c_idx], copy_m, &copy_rim);
            }
        }

        // Puffed InhaleCarry inner victim-tinted energy core & compact overhead mash/hold arc
        if (is_carrying) {
            const Vec3f carry_c = bone_pos(sim::BoneId::Chest);
            const float core_r = (0.28f + 0.04f * std::sin(anim_t * 18.0f) + 0.06f * mash_pulse) * mod;
            additive_solids_.push_back(SolidDraw{
                &unit_sphere_,
                make_trs(carry_c, Vec3f{core_r, core_r, core_r}),
                has_swallowed_vic ? vic_acc : std::array<float, 3>{1.0f, 0.92f, 0.45f},
                {1.0f, 1.0f, 1.0f},
                0.55f + 0.25f * mash_pulse,
                0.96f,
                1.0f,
            });
            const float halo_r = (0.58f + 0.04f * mash_pulse) * mod;
            push_circle_xy(
                additive_lines_, carry_c.x, carry_c.y, 0.14f, halo_r, 20,
                vic_acc[0], vic_acc[1], vic_acc[2], 0.50f + 0.38f * mash_pulse);
            // Compact overhead escape gauge ring showing remaining swallow hold
            const float hold_frac = std::clamp(static_cast<float>(f.grab_timer) / 100.0f, 0.08f, 1.0f);
            const Vec3f gauge_c{carry_c.x, carry_c.y + (0.86f * mod * carry_inflate), 0.16f};
            const int segs = std::max(3, static_cast<int>(std::round(hold_frac * 18.0f)));
            const float gr = 0.24f + 0.04f * mash_pulse;
            for (int s = 0; s < segs; ++s) {
                const float a0 = kPi * 0.5f - (static_cast<float>(s) / 18.0f) * kTwoPi;
                const float a1 = kPi * 0.5f - (static_cast<float>(s + 1) / 18.0f) * kTwoPi;
                push_line(
                    additive_lines_,
                    Vec3f{gauge_c.x + std::cos(a0) * gr, gauge_c.y + std::sin(a0) * gr, gauge_c.z},
                    Vec3f{gauge_c.x + std::cos(a1) * gr, gauge_c.y + std::sin(a1) * gr, gauge_c.z},
                    mash_pulse > 0.1f ? 1.0f : vic_acc[0],
                    mash_pulse > 0.1f ? 0.94f : vic_acc[1],
                    mash_pulse > 0.1f ? 0.42f : vic_acc[2],
                    0.92f);
            }
        }

        // Asymmetric sculpted left/right shoulder pauldrons:
        // Anchor at ShoulderL/R position while inheriting Chest torso orientation so raised-guard poses
        // keep shoulder armor framed squarely like an armored fighter rather than swinging across the visor!
        if (!kit.pauldron_l.empty()) {
            RenderBoneTransform pad_l = chest_bt;
            pad_l.pos = pose.bones[static_cast<std::size_t>(sim::BoneId::ShoulderL)].pos;
            push_sculpted(kit.pauldron_l, make_bone_mat(pad_l, jitter, Vec3f{}, mod_scale));
        }
        if (!kit.pauldron_r.empty()) {
            RenderBoneTransform pad_r = chest_bt;
            pad_r.pos = pose.bones[static_cast<std::size_t>(sim::BoneId::ShoulderR)].pos;
            push_sculpted(kit.pauldron_r, make_bone_mat(pad_r, jitter, Vec3f{}, mod_scale));
        }

        // Arms & Forearms (oriented segment matrices preserve elbow spurs & outer seams for both facing +-1;
        // for round_core Zephyr, shift arms cleanly outward onto the orb's side sockets along chest +-Z!)
        const auto& sh_l_bt = pose.bones[static_cast<std::size_t>(sim::BoneId::ShoulderL)];
        const auto& sh_r_bt = pose.bones[static_cast<std::size_t>(sim::BoneId::ShoulderR)];
        const auto& el_l_bt = pose.bones[static_cast<std::size_t>(sim::BoneId::ElbowL)];
        const auto& el_r_bt = pose.bones[static_cast<std::size_t>(sim::BoneId::ElbowR)];

        const Vec3f chest_right{chest_bt.rot[2], chest_bt.rot[5], chest_bt.rot[8]};
        // Outward cosmetic arm clearance: Heavy/Siege (Titan & Quake) guard forearms clear breastplates;
        // round_core Zephyr omits upper_arm/forearm tubes completely in favor of sphere-clamped detached floating hands!
        const bool is_heavy_rig =
            (def.anim_style == sim::AnimStyle::Heavy ||
             def.anim_style == sim::AnimStyle::Siege ||
             def.anim_style == sim::AnimStyle::FluxPyro);
        const float arm_out_dist = sil.round_core
                                       ? (0.24f * mod)
                                       : ((def.anim_style == sim::AnimStyle::FluxPyro)
                                              ? (0.14f * mod)
                                              : (is_heavy_rig ? (0.09f * mod) : 0.0f));
        const Vec3f arm_off_r = scale_v(chest_right, arm_out_dist);
        const Vec3f arm_off_l = scale_v(chest_right, -arm_out_dist);

        Vec3f resolved_hand_l_pos = add(bone_pos(sim::BoneId::HandL), arm_off_l);
        Vec3f resolved_hand_r_pos = add(bone_pos(sim::BoneId::HandR), arm_off_r);

        if (sil.round_core) {
            // Detached floating gauntlet hands clamped cleanly outside normal & puffed geodesic orb!
            const Vec3f chest_world = bone_pos(sim::BoneId::Chest);
            const float eff_orb_r = 0.45f * mod * carry_inflate;
            resolved_hand_l_pos = clamp_round_core_floating_hand(
                chest_world, resolved_hand_l_pos, chest_right, -1.0f, eff_orb_r, 0.16f * mod);
            resolved_hand_r_pos = clamp_round_core_floating_hand(
                chest_world, resolved_hand_r_pos, chest_right, 1.0f, eff_orb_r, 0.16f * mod);

            RenderBoneTransform fl_bt = pose.bones[static_cast<std::size_t>(sim::BoneId::HandL)];
            fl_bt.pos = resolved_hand_l_pos;
            push_sculpted(kit.hand, make_bone_mat(fl_bt, Vec3f{}, Vec3f{}, mod_scale));

            RenderBoneTransform fr_bt = pose.bones[static_cast<std::size_t>(sim::BoneId::HandR)];
            fr_bt.pos = resolved_hand_r_pos;
            push_sculpted(kit.hand, make_bone_mat(fr_bt, Vec3f{}, Vec3f{}, mod_scale));
        } else {
            push_sculpted(kit.upper_arm, make_oriented_segment_mat(
                add(bone_pos(sim::BoneId::ShoulderL), arm_off_l),
                add(bone_pos(sim::BoneId::ElbowL), arm_off_l),
                bone_fwd(sh_l_bt), mod, mod));
            push_sculpted(kit.forearm, make_oriented_segment_mat(
                add(bone_pos(sim::BoneId::ElbowL), arm_off_l),
                resolved_hand_l_pos,
                bone_fwd(el_l_bt), mod, mod));
            push_sculpted(kit.upper_arm, make_oriented_segment_mat(
                add(bone_pos(sim::BoneId::ShoulderR), arm_off_r),
                add(bone_pos(sim::BoneId::ElbowR), arm_off_r),
                bone_fwd(sh_r_bt), mod, mod));
            push_sculpted(kit.forearm, make_oriented_segment_mat(
                add(bone_pos(sim::BoneId::ElbowR), arm_off_r),
                resolved_hand_r_pos,
                bone_fwd(el_r_bt), mod, mod));

            // Armored Fists / Mitts
            for (sim::BoneId hand_id : {sim::BoneId::HandL, sim::BoneId::HandR}) {
                const auto& hbt = pose.bones[static_cast<std::size_t>(hand_id)];
                const Vec3f h_off = (hand_id == sim::BoneId::HandR) ? arm_off_r : arm_off_l;
                push_sculpted(kit.hand, make_bone_mat(hbt, add(jitter, h_off), Vec3f{}, mod_scale));
            }
        }

        // Held Arena Item attached cleanly to HandR (or hoisted in front of Chest for DataCrate)
        if (f.held_item >= 0 && f.held_item < static_cast<int8_t>(sim::kMaxItems)) {
            const sim::ItemState& hit = state.items[static_cast<std::size_t>(f.held_item)];
            const std::size_t kind_idx = static_cast<std::size_t>(hit.kind);
            if (hit.kind != sim::ItemKind::None &&
                hit.phase == sim::ItemPhase::Held &&
                kind_idx < item_kits_.size()) {
                const GpuItemKit& ik = item_kits_[kind_idx];
                const Vec3f hand_r_pos = resolved_hand_r_pos;
                const float face_x = (f.facing < 0) ? -1.0f : 1.0f;
                const float face_yaw = (f.facing < 0) ? kPi : 0.0f;

                if (hit.kind == sim::ItemKind::DataCrate) {
                    const Vec3f chest_p = add(chest_bt.pos, jitter);
                    const Mat4 crate_m = make_euler_trs(
                        Vec3f{chest_p.x + face_x * (0.58f * mod * carry_inflate), chest_p.y - 0.16f * mod, chest_p.z},
                        Vec3f{0.0f, face_yaw + 0.16f * face_x, 0.0f},
                        Vec3f{0.92f, 0.92f, 0.92f});
                    const bool is_vol = (hit.flags & sim::kItemFlagVolatileCrate) != 0u;
                    const float vol_p = is_vol ? (0.95f + 0.35f * std::sin(anim_t * 14.0f)) : 1.0f;
                    push_item_kit(ik, crate_m, body_alpha, vol_p);
                } else if (hit.kind == sim::ItemKind::PrismBlade) {
                    // Project PrismBlade cleanly OUTWARD from the fist along forearm direction (ElbowR -> HandR)
                    // tilted slightly upward/forward so swings slash ahead of the fighter instead of back across the shoulder!
                    const Vec3f elbow_r_pos = add(add(pose.bones[static_cast<std::size_t>(sim::BoneId::ElbowR)].pos, jitter), arm_off_r);
                    Vec3f arm_dir = sub(hand_r_pos, elbow_r_pos);
                    if (len_v(arm_dir) < 1e-4f) {
                        arm_dir = Vec3f{face_x, 0.35f, 0.0f};
                    } else {
                        arm_dir = norm_v(arm_dir);
                    }
                    const bool swinging = (f.action_state == sim::ActionState::Attack) &&
                                          sim::is_prism_blade_boosted_move(static_cast<sim::MoveId>(f.active_move_id));
                    // Blend forearm extension with a crisp forward/up blade-ready angle
                    const Vec3f blade_up = norm_v(add(arm_dir, Vec3f{face_x * (swinging ? 0.55f : 0.45f), swinging ? 0.25f : 0.55f, 0.0f}));
                    // Build right-handed blade frame with +Y along blade_up and +X (cutting edge) pointing outward/forward
                    Vec3f blade_z{0.0f, 0.0f, face_x};
                    Vec3f blade_x = norm_v(cross_v(blade_up, blade_z));
                    blade_z = norm_v(cross_v(blade_x, blade_up));
                    Mat4 blade_m = Mat4::identity();
                    constexpr float kBladeScale = 1.04f;
                    blade_m.m[0] = blade_x.x * kBladeScale;
                    blade_m.m[1] = blade_x.y * kBladeScale;
                    blade_m.m[2] = blade_x.z * kBladeScale;
                    blade_m.m[4] = blade_up.x * kBladeScale;
                    blade_m.m[5] = blade_up.y * kBladeScale;
                    blade_m.m[6] = blade_up.z * kBladeScale;
                    blade_m.m[8] = blade_z.x * kBladeScale;
                    blade_m.m[9] = blade_z.y * kBladeScale;
                    blade_m.m[10] = blade_z.z * kBladeScale;
                    blade_m.m[12] = hand_r_pos.x + blade_up.x * 0.06f;
                    blade_m.m[13] = hand_r_pos.y + blade_up.y * 0.06f;
                    blade_m.m[14] = hand_r_pos.z + blade_up.z * 0.06f;

                    push_item_kit(ik, blade_m, body_alpha, swinging ? 1.25f : 1.05f);
                    if (swinging) {
                        const Vec3f tip_w{
                            blade_m.m[12] + blade_up.x * 1.20f,
                            blade_m.m[13] + blade_up.y * 1.20f,
                            blade_m.m[14] + blade_up.z * 1.20f,
                        };
                        push_line(additive_lines_, hand_r_pos, tip_w, 0.25f, 0.96f, 1.0f, 0.95f);
                        push_circle_xy(additive_lines_, tip_w.x, tip_w.y, tip_w.z + 0.04f,
                                       0.22f, 12, 0.20f, 0.95f, 1.0f, 0.85f);
                    }
                } else if (hit.kind == sim::ItemKind::ArcBlaster) {
                    // Keep ArcBlaster aimed cleanly along fighter facing from HandR
                    const Mat4 gun_m = make_euler_trs(
                        Vec3f{hand_r_pos.x + face_x * 0.08f, hand_r_pos.y + 0.04f, hand_r_pos.z},
                        Vec3f{0.0f, face_yaw, 0.0f},
                        Vec3f{0.96f, 0.96f, 0.96f});
                    const float shot_pulse = (hit.timer > 0u && hit.timer <= 9u) ? 1.35f : 1.0f;
                    push_item_kit(ik, gun_m, body_alpha, shot_pulse);
                } else {
                    // Held throwable prop (PulseMine, VoidBomb, SingularityCore) cradled at HandR
                    const float prop_spin = (hit.kind == sim::ItemKind::SingularityCore) ? (anim_t * 2.2f) : (anim_t * 0.9f);
                    const Mat4 prop_m = make_euler_trs(
                        Vec3f{hand_r_pos.x + face_x * 0.14f, hand_r_pos.y - 0.16f, hand_r_pos.z},
                        Vec3f{0.0f, prop_spin, 0.0f},
                        Vec3f{0.72f, 0.72f, 0.72f});
                    push_item_kit(ik, prop_m, body_alpha, 1.05f);
                }
            }
        }

        // Legs, Sculpted Knee Shields & Flared Shin Greaves
        const Vec3f pelv_fwd = bone_fwd(pelvis_bt);
        const auto& kn_l_bt = pose.bones[static_cast<std::size_t>(sim::BoneId::KneeL)];
        const auto& kn_r_bt = pose.bones[static_cast<std::size_t>(sim::BoneId::KneeR)];

        push_sculpted(kit.thigh, make_oriented_segment_mat(
            bone_pos(sim::BoneId::HipL), bone_pos(sim::BoneId::KneeL), pelv_fwd, mod, mod));
        push_sculpted(kit.shin, make_oriented_segment_mat(
            bone_pos(sim::BoneId::KneeL), bone_pos(sim::BoneId::FootL), bone_fwd(kn_l_bt), mod, mod));
        push_sculpted(kit.thigh, make_oriented_segment_mat(
            bone_pos(sim::BoneId::HipR), bone_pos(sim::BoneId::KneeR), pelv_fwd, mod, mod));
        push_sculpted(kit.shin, make_oriented_segment_mat(
            bone_pos(sim::BoneId::KneeR), bone_pos(sim::BoneId::FootR), bone_fwd(kn_r_bt), mod, mod));

        if (!kit.knee_guard.empty()) {
            push_sculpted(kit.knee_guard, make_bone_mat(kn_l_bt, jitter, Vec3f{}, mod_scale));
            push_sculpted(kit.knee_guard, make_bone_mat(kn_r_bt, jitter, Vec3f{}, mod_scale));
        }

        // Sculpted Armored Boots / Hover-Skates (flat soles built at y = 0.0 -> flush on flat & sloped ground!)
        for (sim::BoneId foot_id : {sim::BoneId::FootL, sim::BoneId::FootR}) {
            const auto& fbt = pose.bones[static_cast<std::size_t>(foot_id)];
            push_sculpted(kit.foot, make_bone_mat(fbt, jitter, Vec3f{}, mod_scale));
        }

        // Built-In Cyber Blaster for Vanguard / Blitz (holstered on Pelvis hip vs active on right hand/forearm)
        const bool has_builtin_blaster =
            (f.character_id == sim::CharacterId::Base ||
             f.character_id == sim::CharacterId::Blitz ||
             rules.move(f.character_id, sim::MoveId::NeutralSpecial).special_behavior ==
                 sim::SpecialBehavior::BlasterChargeOrMelee);
        if (has_builtin_blaster) {
            const bool charging_blaster =
                (f.action_state == sim::ActionState::Attack &&
                 f.active_move_id == static_cast<uint16_t>(sim::MoveId::NeutralSpecial) &&
                 f.special_phase == 1u);
            const float blaster_em = charging_blaster ? 1.15f : ((f.weapon_holstered == 0u) ? 0.85f : 0.28f);
            const RenderBoneTransform& anchor_bt =
                (f.weapon_holstered != 0u)
                    ? pelvis_bt
                    : pose.bones[static_cast<std::size_t>(sim::BoneId::HandR)];
            const RenderBoneTransform blaster_bt = compute_builtin_blaster_transform(
                anchor_bt, jitter, mod, f.weapon_holstered != 0u);
            auto emit_blaster_part = [&](const Mesh* mesh, Vec3f loff, Vec3f scl,
                                         const std::array<float, 3>& col,
                                         const std::array<float, 3>& rim,
                                         float spec, float em) {
                const Mat4 bm = make_bone_mat(
                    blaster_bt, Vec3f{},
                    Vec3f{loff.x * mod, loff.y * mod, loff.z * mod},
                    Vec3f{scl.x * mod, scl.y * mod, scl.z * mod});
                target_solids.push_back(SolidDraw{mesh, bm, col, rim, body_alpha, spec, em, 0.0f, 0.42f, em * 0.85f});
            };
            // Sleek Obsidian receiver + Accent upper rail + Emissive plasma core/muzzle tip
            emit_blaster_part(&chamfer_box_, Vec3f{0.06f, 0.01f, 0.0f}, Vec3f{0.26f, 0.11f, 0.085f},
                              obsidian_base, body_rim, 0.84f, 0.0f);
            emit_blaster_part(&unit_box_, Vec3f{0.10f, 0.055f, 0.0f}, Vec3f{0.28f, 0.036f, 0.065f},
                              accent_base, accent_rim, 0.90f, 0.25f);
            emit_blaster_part(&unit_box_, Vec3f{0.24f, 0.025f, 0.0f}, Vec3f{0.14f, 0.048f, 0.048f},
                              emissive_base, emissive_rim, 0.96f, blaster_em);
            // Charging muzzle energy orb centered dead-on the glowing barrel tip (0.24 + 0.14*0.5 = 0.31)
            if (charging_blaster && f.weapon_holstered == 0u) {
                const float chg_t = std::clamp(static_cast<float>(f.special_charge) / 45.0f, 0.0f, 1.0f);
                const float orb_r = (0.14f + 0.34f * chg_t) * (0.94f + 0.10f * std::sin(anim_t * 28.0f));
                const Vec3f muz_w = transform_bone_local_point(
                    blaster_bt, Vec3f{0.31f * mod, 0.025f * mod, 0.0f});
                additive_solids_.push_back(SolidDraw{
                    &unit_sphere_,
                    make_trs(muz_w, Vec3f{orb_r, orb_r, orb_r}),
                    emissive_base,
                    {1.0f, 1.0f, 1.0f},
                    0.55f + 0.35f * chg_t, 1.0f, 1.15f,
                });
                push_circle_xy(additive_lines_, muz_w.x, muz_w.y, muz_w.z + 0.06f,
                               orb_r * 1.45f, 18, emissive_rim[0], emissive_rim[1], emissive_rim[2], 0.92f);
            }
        }

        // Chargeable Strongs pulsing ring & glowing energy orb scaling with strong_charge (0..60)
        if (f.action_state == sim::ActionState::StrongCharge) {
            const float sc_t = std::clamp(static_cast<float>(f.strong_charge) / 60.0f, 0.0f, 1.0f);
            const Vec3f sc_c = add(bone_pos(sim::BoneId::Chest), jitter);
            const Vec3f sc_hand = sil.round_core ? resolved_hand_r_pos : add(bone_pos(sim::BoneId::HandR), jitter);
            const float pulse = 0.92f + 0.12f * std::sin(anim_t * (14.0f + 16.0f * sc_t));
            const float ring_r = (0.58f + 0.56f * sc_t) * pulse * mod;
            const std::array<float, 3> sc_col = {
                1.0f, 0.72f + 0.24f * sc_t, 0.20f + 0.48f * sc_t,
            };
            push_circle_xy(additive_lines_, sc_c.x, sc_c.y, 0.16f, ring_r, 20, sc_col[0], sc_col[1], sc_col[2], 0.72f + 0.26f * sc_t);
            push_circle_xz(additive_lines_, pose.root_pos.x, pose.root_pos.y + 0.05f, 0.0f,
                           ring_r * 0.92f, 20, sc_col[0], sc_col[1], sc_col[2], 0.65f + 0.28f * sc_t);
            const float orb_r = (0.12f + 0.22f * sc_t) * pulse;
            additive_solids_.push_back(SolidDraw{
                &unit_sphere_,
                make_trs(sc_hand, Vec3f{orb_r, orb_r, orb_r}),
                sc_col, {1.0f, 1.0f, 1.0f}, 0.50f + 0.30f * sc_t, 0.96f, 1.05f,
            });
        }

        // Overdrive Ready subtle pulsing aura (when ultimates are enabled)
        if (!portrait_mode && f.overdrive_meter >= 1000u && state.stage.ultimates_enabled != 0u) {
            const float ready_p = 0.5f + 0.5f * std::sin(anim_t * 6.5f + static_cast<float>(i) * 1.4f);
            const std::array<float, 3> r_col =
                (f.character_id == sim::CharacterId::Esper)
                    ? std::array<float, 3>{0.133f, 0.898f, 0.545f}
                    : ((f.character_id == sim::CharacterId::Civic)
                           ? std::array<float, 3>{0.706f, 0.973f, 0.165f}
                           : ((f.character_id == sim::CharacterId::Fluxo)
                                  ? ((sim::fluxo_form(f) == sim::kFluxoFormHydro)
                                         ? std::array<float, 3>{0.0f, 0.831f, 1.0f}
                                         : ((sim::fluxo_form(f) == sim::kFluxoFormBio)
                                                ? std::array<float, 3>{0.063f, 0.725f, 0.506f}
                                                : std::array<float, 3>{1.0f, 0.302f, 0.102f}))
                                  : std::array<float, 3>{1.0f, 0.90f, 0.42f}));
            push_circle_xz(additive_lines_, pose.root_pos.x, pose.root_pos.y + 0.07f, 0.0f,
                           (0.68f + 0.14f * ready_p) * mod, 22, r_col[0], r_col[1], r_col[2], 0.42f + 0.32f * ready_p);
            const Vec3f rc = add(bone_pos(sim::BoneId::Chest), jitter);
            push_circle_xy(additive_lines_, rc.x, rc.y, -0.06f,
                           (0.76f + 0.12f * ready_p) * mod, 20, r_col[0], r_col[1], r_col[2], 0.28f + 0.26f * ready_p);
        }

        // Civic Floating Pocket Vault Diamond Hip Tag (scales 1.6x & pulses lime/amber when loaded!)
        const sim::CharacterId eff_ns_cid =
            sim::effective_move_character(f, sim::MoveId::NeutralSpecial, rules);
        if (f.character_id == sim::CharacterId::Civic ||
            rules.move(eff_ns_cid, sim::MoveId::NeutralSpecial).special_behavior ==
                sim::SpecialBehavior::PocketVault) {
            const bool loaded = (f.weapon_holstered != 0u);
            const float bob = std::sin(anim_t * (loaded ? 7.5f : 3.2f) + static_cast<float>(i)) * 0.032f;
            const float pulse = loaded ? (0.94f + 0.14f * std::sin(anim_t * 14.0f)) : 1.0f;
            const float tag_s = (loaded ? 0.176f : 0.110f) * pulse * mod;
            const Vec3f tag_pos = transform_bone_local_point(
                pelvis_bt, Vec3f{0.02f * mod, (-0.02f + bob) * mod, 0.25f * mod});
            const std::array<float, 3> lime_c{0.706f, 0.973f, 0.165f};
            const std::array<float, 3> amber_c{0.961f, 0.620f, 0.043f};
            const std::array<float, 3> tag_col = loaded
                                                     ? ((std::sin(anim_t * 10.0f) > 0.2f) ? amber_c : lime_c)
                                                     : lime_c;
            alpha_solids_.push_back(SolidDraw{
                &unit_octa_,
                make_euler_trs(tag_pos, Vec3f{0.0f, anim_t * (loaded ? 3.0f : 1.1f), 0.0f},
                               Vec3f{tag_s * 0.72f, tag_s * 1.10f, tag_s * 0.42f}),
                tag_col,
                {0.92f, 1.0f, 0.74f},
                loaded ? 0.88f : 0.40f,
                0.96f,
                loaded ? 1.18f : 0.56f,
                0.0f, 0.18f, loaded ? 1.25f : 0.38f,
            });
            // Subtle holo frame ring & connector dot
            push_circle_xy(additive_lines_, tag_pos.x, tag_pos.y, tag_pos.z + 0.02f,
                           tag_s * 1.38f, 4, tag_col[0], tag_col[1], tag_col[2], loaded ? 0.96f : 0.45f);
            if (loaded) {
                push_circle_xy(additive_lines_, tag_pos.x, tag_pos.y, tag_pos.z + 0.04f,
                               tag_s * 1.78f, 4, lime_c[0], lime_c[1], lime_c[2], 0.78f);
            }
        }

        // Civic Hand-Held Holo-Slingshot (ForwardAir / BackAir) & Water-Spray / Laser Hatchet (DownSpecial)
        if (f.action_state == sim::ActionState::Attack) {
            const sim::MoveId act_mid = static_cast<sim::MoveId>(f.active_move_id);
            const sim::CharacterId act_cid = sim::effective_move_character(f, act_mid, rules);
            const sim::SpecialBehavior act_b = sim::effective_move_def(f, act_mid, rules).special_behavior;
            const float fdir = (f.facing < 0) ? -1.0f : 1.0f;
            const std::array<float, 3> lime_c{0.706f, 0.973f, 0.165f};
            const std::array<float, 3> amber_c{0.961f, 0.620f, 0.043f};
            const std::array<float, 3> cream_c{0.79f, 0.75f, 0.65f};
            const std::array<float, 3> obs_c{0.14f, 0.16f, 0.19f};
            const std::array<float, 3> water_c{0.18f, 0.92f, 0.76f};

            if (act_cid == sim::CharacterId::Civic &&
                (act_mid == sim::MoveId::ForwardAir || act_mid == sim::MoveId::BackAir) &&
                f.state_frame <= 20u) {
                const bool is_back = (act_mid == sim::MoveId::BackAir);
                const auto& sh_hand = pose.bones[static_cast<std::size_t>(is_back ? sim::BoneId::HandL : sim::BoneId::HandR)];
                const float aim_x = is_back ? -fdir : fdir;
                const Vec3f grip_p = add(sh_hand.pos, jitter);
                const Mat4 handle_m = make_euler_trs(
                    Vec3f{grip_p.x + aim_x * 0.10f, grip_p.y + 0.04f, grip_p.z + 0.04f},
                    Vec3f{0.0f, 0.0f, -aim_x * 0.22f},
                    Vec3f{0.08f, 0.24f, 0.07f});
                opaque_solids_.push_back(SolidDraw{&chamfer_box_, handle_m, obs_c, cream_c, body_alpha, 0.78f, 0.0f});
                // Y-fork prongs
                for (float z_side : {-1.0f, 1.0f}) {
                    const Vec3f fork_p{grip_p.x + aim_x * 0.14f, grip_p.y + 0.22f, grip_p.z + 0.04f + z_side * 0.09f};
                    opaque_solids_.push_back(SolidDraw{
                        &chamfer_box_,
                        make_euler_trs(fork_p, Vec3f{z_side * 0.42f, 0.0f, -aim_x * 0.20f}, Vec3f{0.055f, 0.22f, 0.055f}),
                        cream_c, lime_c, body_alpha, 0.72f, 0.10f,
                    });
                }
                // Glowing chartreuse elastic slingshot bands drawn back toward pouch
                const Vec3f pouch{grip_p.x - aim_x * (f.state_frame < 9u ? 0.22f : 0.02f), grip_p.y + 0.28f, grip_p.z + 0.04f};
                const Vec3f tip_l{grip_p.x + aim_x * 0.16f, grip_p.y + 0.30f, grip_p.z - 0.10f};
                const Vec3f tip_r{grip_p.x + aim_x * 0.16f, grip_p.y + 0.30f, grip_p.z + 0.18f};
                push_line(additive_lines_, tip_l, pouch, lime_c[0], lime_c[1], lime_c[2], 0.96f);
                push_line(additive_lines_, tip_r, pouch, lime_c[0], lime_c[1], lime_c[2], 0.96f);
                if (f.state_frame < 9u) {
                    additive_solids_.push_back(SolidDraw{
                        &unit_octa_, make_trs(pouch, Vec3f{0.09f, 0.09f, 0.09f}),
                        lime_c, {0.95f, 1.0f, 0.85f}, 0.90f, 1.0f, 1.25f,
                    });
                }
            } else if (act_b == sim::SpecialBehavior::BalloonLift && f.special_aux > 0u) {
                // Twin Hover-Balloons tethered live above Civic's thruster pack (aux==2: lime+amber; aux==1: lime only!)
                // Distinct horizontally separated saturated low-bloom geodesic orbs matching Concept B!
                const Vec3f mount_w = transform_bone_local_point(
                    chest_bt, Vec3f{-0.18f * mod, 0.12f * mod, 0.0f});
                const float bob_a = std::sin(anim_t * 6.0f + static_cast<float>(i)) * 0.06f;
                const float bob_b = std::sin(anim_t * 6.4f + 1.8f + static_cast<float>(i)) * 0.06f;
                const std::array<float, 3> bal_lime{0.44f, 0.86f, 0.09f};
                const std::array<float, 3> bal_amber{0.96f, 0.46f, 0.03f};
                // Balloon 1 (Chartreuse-Lime)
                const Vec3f b1_pos{mount_w.x - fdir * 0.50f, mount_w.y + 1.16f + bob_a, mount_w.z - 0.18f};
                alpha_solids_.push_back(SolidDraw{
                    &hex_shield_,
                    make_euler_trs(b1_pos, Vec3f{0.0f, anim_t * 0.5f, 0.0f}, Vec3f{0.40f, 0.47f, 0.40f}),
                    bal_lime, lime_c, 0.92f, 0.72f, 0.28f, 0.0f, 0.72f, 0.14f,
                });
                const Vec3f b1_knot{b1_pos.x, b1_pos.y - 0.44f, b1_pos.z};
                opaque_solids_.push_back(SolidDraw{
                    &unit_taper_, make_trs(b1_knot, Vec3f{0.10f, 0.10f, 0.10f}),
                    bal_lime, cream_c, body_alpha, 0.74f, 0.22f, 0.0f, 0.48f, 0.0f,
                });
                push_line(additive_lines_, mount_w, b1_knot, lime_c[0], lime_c[1], lime_c[2], 0.92f);
                push_circle_xy(additive_lines_, b1_pos.x, b1_pos.y, b1_pos.z, 0.46f, 12,
                               lime_c[0], lime_c[1], lime_c[2], 0.36f);
                // Balloon 2 (Safety-Amber)
                if (f.special_aux >= 2u) {
                    const Vec3f b2_pos{mount_w.x + fdir * 0.50f, mount_w.y + 1.24f + bob_b, mount_w.z + 0.18f};
                    alpha_solids_.push_back(SolidDraw{
                        &hex_shield_,
                        make_euler_trs(b2_pos, Vec3f{0.0f, -anim_t * 0.45f, 0.0f}, Vec3f{0.40f, 0.47f, 0.40f}),
                        bal_amber, {1.0f, 0.78f, 0.22f}, 0.92f, 0.72f, 0.28f, 0.0f, 0.72f, 0.14f,
                    });
                    const Vec3f b2_knot{b2_pos.x, b2_pos.y - 0.44f, b2_pos.z};
                    opaque_solids_.push_back(SolidDraw{
                        &unit_taper_, make_trs(b2_knot, Vec3f{0.10f, 0.10f, 0.10f}),
                        bal_amber, cream_c, body_alpha, 0.74f, 0.22f, 0.0f, 0.48f, 0.0f,
                    });
                    push_line(additive_lines_, mount_w, b2_knot, amber_c[0], amber_c[1], amber_c[2], 0.92f);
                    push_circle_xy(additive_lines_, b2_pos.x, b2_pos.y, b2_pos.z, 0.46f, 12,
                                   amber_c[0], amber_c[1], amber_c[2], 0.36f);
                }
            } else if (act_b == sim::SpecialBehavior::HoloTree) {
                const Vec3f hand_r_w = add(pose.bones[static_cast<std::size_t>(sim::BoneId::HandR)].pos, jitter);
                if (f.special_phase == 1u && f.state_frame >= 5u && f.state_frame <= 24u) {
                    // Water / charge emerald-cyan energy spray cone extending 2.8u forward
                    const Vec3f nozzle{hand_r_w.x + fdir * 0.16f, hand_r_w.y + 0.02f, hand_r_w.z};
                    const Vec3f cone_end{nozzle.x + fdir * 2.75f, nozzle.y - 0.18f, nozzle.z};
                    opaque_solids_.push_back(SolidDraw{
                        &chamfer_box_,
                        make_euler_trs(nozzle, Vec3f{0.0f, 0.0f, 0.0f}, Vec3f{0.22f, 0.12f, 0.12f}),
                        cream_c, water_c, body_alpha, 0.78f, 0.25f,
                    });
                    alpha_solids_.push_back(SolidDraw{
                        &unit_taper_,
                        make_segment_mat(cone_end, nozzle, 0.58f, 0.58f),
                        water_c, {0.82f, 1.0f, 0.96f}, 0.42f, 0.96f, 0.95f,
                    });
                    for (int st_i = 0; st_i < 4; ++st_i) {
                        const float off = (static_cast<float>(st_i) - 1.5f) * 0.26f;
                        push_line(additive_lines_, nozzle,
                                  Vec3f{cone_end.x, cone_end.y + off, cone_end.z + (st_i % 2 == 0 ? 0.12f : -0.12f)},
                                  water_c[0], water_c[1], water_c[2], 0.88f);
                    }
                } else if (f.special_phase == 2u && f.state_frame <= 22u) {
                    // Laser Hatchet (Concept B: curved obsidian handle, amber pommel, cream cheek, glowing lime laser blade!)
                    const Vec3f el_r_w = add(pose.bones[static_cast<std::size_t>(sim::BoneId::ElbowR)].pos, jitter);
                    Vec3f arm_d = sub(hand_r_w, el_r_w);
                    if (len_v(arm_d) < 1e-4f) {
                        arm_d = Vec3f{fdir, 0.35f, 0.0f};
                    } else {
                        arm_d = norm_v(arm_d);
                    }
                    const Vec3f axe_up = norm_v(add(arm_d, Vec3f{fdir * 0.38f, 0.42f, 0.0f}));
                    Vec3f axe_z{0.0f, 0.0f, fdir};
                    Vec3f axe_x = norm_v(cross_v(axe_up, axe_z));
                    axe_z = norm_v(cross_v(axe_x, axe_up));
                    auto make_axe_mat = [&](Vec3f loff, Vec3f lscl) -> Mat4 {
                        Mat4 m = Mat4::identity();
                        m.m[0] = axe_x.x * lscl.x; m.m[1] = axe_x.y * lscl.x; m.m[2] = axe_x.z * lscl.x;
                        m.m[4] = axe_up.x * lscl.y; m.m[5] = axe_up.y * lscl.y; m.m[6] = axe_up.z * lscl.y;
                        m.m[8] = axe_z.x * lscl.z; m.m[9] = axe_z.y * lscl.z; m.m[10] = axe_z.z * lscl.z;
                        m.m[12] = hand_r_w.x + axe_x.x * loff.x + axe_up.x * loff.y + axe_z.x * loff.z;
                        m.m[13] = hand_r_w.y + axe_x.y * loff.x + axe_up.y * loff.y + axe_z.y * loff.z;
                        m.m[14] = hand_r_w.z + axe_x.z * loff.x + axe_up.z * loff.y + axe_z.z * loff.z;
                        return m;
                    };
                    // Handle shaft, amber pommel, cream cheek housing, glowing chartreuse blade!
                    opaque_solids_.push_back(SolidDraw{
                        &chamfer_box_, make_axe_mat(Vec3f{0.0f, 0.28f, 0.0f}, Vec3f{0.075f, 0.86f, 0.075f}),
                        obs_c, cream_c, body_alpha, 0.82f, 0.0f,
                    });
                    opaque_solids_.push_back(SolidDraw{
                        &chamfer_box_, make_axe_mat(Vec3f{0.0f, -0.14f, 0.0f}, Vec3f{0.10f, 0.09f, 0.09f}),
                        amber_c, {1.0f, 0.90f, 0.55f}, body_alpha, 0.86f, 0.35f,
                    });
                    opaque_solids_.push_back(SolidDraw{
                        &chamfer_box_, make_axe_mat(Vec3f{0.07f, 0.62f, 0.0f}, Vec3f{0.22f, 0.28f, 0.105f}),
                        cream_c, lime_c, body_alpha, 0.72f, 0.08f,
                    });
                    opaque_solids_.push_back(SolidDraw{
                        &unit_wedge_, make_axe_mat(Vec3f{0.26f, 0.64f, 0.0f}, Vec3f{0.26f, 0.44f, 0.055f}),
                        {0.50f, 0.92f, 0.10f}, lime_c, body_alpha, 0.88f, 0.68f, 0.0f, 0.45f, 0.55f,
                    });
                    additive_solids_.push_back(SolidDraw{
                        &chamfer_box_, make_axe_mat(Vec3f{0.34f, 0.64f, 0.0f}, Vec3f{0.10f, 0.46f, 0.068f}),
                        lime_c, {0.92f, 1.0f, 0.72f}, 0.48f, 0.92f, 0.78f, 0.0f, 0.30f, 0.65f,
                    });
                }
            }
        }

        // Esper Specials & All 9 Bespoke Ultimates Fighter-Side VFX
        if (f.action_state == sim::ActionState::Attack) {
            const sim::MoveId esp_mid = static_cast<sim::MoveId>(f.active_move_id);
            const sim::SpecialBehavior esp_b = sim::effective_move_def(f, esp_mid, rules).special_behavior;
            if (esp_b == sim::SpecialBehavior::PsiMagnet && f.special_phase == 0u) {
                const Vec3f mc = add(bone_pos(sim::BoneId::Chest), jitter);
                const float pulse = 1.0f + 0.03f * std::sin(anim_t * 20.0f);
                const float mr = 1.45f * pulse;
                alpha_solids_.push_back(SolidDraw{
                    &hex_shield_,
                    make_euler_trs(mc, Vec3f{anim_t * 0.8f, anim_t * 1.4f, 0.0f}, Vec3f{mr, mr, mr}),
                    {0.133f, 0.898f, 0.545f},
                    {0.72f, 1.0f, 0.90f},
                    0.30f, 0.96f, 0.82f,
                });
                push_circle_xy(additive_lines_, mc.x, mc.y, 0.16f, mr * 1.02f, 28, 0.133f, 0.898f, 0.545f, 0.92f);
                const Mat4 mg_r = make_euler_trs(Vec3f{}, Vec3f{0.62f, anim_t * 2.8f, -0.34f}, Vec3f{1.0f, 1.0f, 1.0f});
                push_ring_3d(additive_lines_, mc,
                             Vec3f{mg_r.m[0], mg_r.m[1], mg_r.m[2]},
                             Vec3f{mg_r.m[4], mg_r.m[5], mg_r.m[6]},
                             mr * 0.92f, 24, 0.65f, 1.0f, 0.86f, 0.82f);
            } else if (esp_b == sim::SpecialBehavior::PsiRocket) {
                const Vec3f ec = add(bone_pos(sim::BoneId::Chest), jitter);
                if (f.special_phase == 0u) {
                    // Jagged crackling lightning segments back toward Esper from active PsiThunder orb
                    for (std::size_t pp_i = 0u; pp_i < sim::kMaxProjectiles; ++pp_i) {
                        const sim::ProjectileState& pr = state.projectiles[pp_i];
                        if (pr.active != 0u && pr.move_id == sim::kProjMoveIdPsiThunder &&
                            pr.owner == static_cast<int8_t>(i)) {
                            const Vec3f op{to_f(pr.pos.x), to_f(pr.pos.y), 0.0f};
                            const Vec3f d_op = sub(op, ec);
                            const float d_len = len_v(d_op);
                            if (d_len > 0.1f) {
                                const Vec3f perp{-d_op.y / d_len, d_op.x / d_len, 0.0f};
                                Vec3f prev_pt = ec;
                                constexpr int kSegs = 6;
                                for (int s = 1; s <= kSegs; ++s) {
                                    const float u = static_cast<float>(s) / static_cast<float>(kSegs);
                                    const float jag = (s == kSegs) ? 0.0f : std::sin(anim_t * 58.0f + static_cast<float>(s) * 3.1f) * 0.28f;
                                    const Vec3f next_pt = add(lerp_v(ec, op, u), scale_v(perp, jag));
                                    push_line(additive_lines_, prev_pt, next_pt, 0.45f, 1.0f, 0.78f, 0.92f);
                                    prev_pt = next_pt;
                                }
                            }
                            break;
                        }
                    }
                } else {
                    // Phase 1 Psi Rocket Launch: electric emerald comet envelope around Esper
                    const float vx = to_f(f.vel.x), vy = to_f(f.vel.y);
                    const float vlen = std::hypot(vx, vy);
                    const Vec3f vdir = (vlen > 1e-4f) ? Vec3f{vx / vlen, vy / vlen, 0.0f} : Vec3f{static_cast<float>(f.facing), 0.0f, 0.0f};
                    additive_solids_.push_back(SolidDraw{
                        &unit_taper_,
                        make_segment_mat(sub(ec, scale_v(vdir, 0.75f)), add(ec, scale_v(vdir, 0.95f)), 0.56f, 0.56f),
                        {0.133f, 0.898f, 0.545f}, {0.82f, 1.0f, 0.92f},
                        0.58f, 1.0f, 1.15f,
                    });
                    push_circle_xy(additive_lines_, ec.x, ec.y, 0.16f, 0.92f, 16, 0.62f, 1.0f, 0.84f, 0.94f);
                }
            }
        }

        if (f.action_state == sim::ActionState::Ultimate && f.special_phase == 1u) {
            const float fdir = static_cast<float>(f.facing);
            const Vec3f uc = add(bone_pos(sim::BoneId::Chest), jitter);
            switch (f.character_id) {
                case sim::CharacterId::Striker: {
                    // Crimson afterimage / flurry energy slashes
                    if (f.state_frame >= 10u && f.state_frame <= 46u) {
                        const float sf_ang = static_cast<float>(f.state_frame) * 0.9f;
                        for (int sl = 0; sl < 4; ++sl) {
                            const float a = sf_ang + static_cast<float>(sl) * 1.57f;
                            const Vec3f s0{uc.x + std::cos(a) * -1.2f, uc.y + std::sin(a) * -0.9f, 0.16f};
                            const Vec3f s1{uc.x + std::cos(a) * 1.5f, uc.y + std::sin(a) * 1.1f, 0.16f};
                            push_line(additive_lines_, s0, s1, 1.0f, 0.22f, 0.34f, 0.92f);
                        }
                        additive_solids_.push_back(SolidDraw{
                            &unit_octa_,
                            make_euler_trs(Vec3f{uc.x - fdir * 0.65f, uc.y, -0.10f}, Vec3f{0.0f, 0.0f, sf_ang}, Vec3f{0.95f, 0.22f, 0.22f}),
                            {1.0f, 0.18f, 0.30f}, {1.0f, 0.82f, 0.86f}, 0.56f, 0.96f, 1.10f,
                        });
                    }
                    break;
                }
                case sim::CharacterId::Zephyr: {
                    // Golden-magenta radial suction rings during state_frame 1..10
                    if (f.state_frame <= 10u) {
                        for (int r = 0; r < 3; ++r) {
                            const float ph = std::fmod(anim_t * 3.5f + static_cast<float>(r) * 0.333f, 1.0f);
                            const float rr = 4.5f * (1.0f - ph) + 0.6f * ph;
                            push_circle_xy(additive_lines_, uc.x, uc.y, 0.14f, rr, 28,
                                           (r % 2 == 0) ? 1.0f : 0.925f,
                                           (r % 2 == 0) ? 0.82f : 0.282f,
                                           (r % 2 == 0) ? 0.24f : 0.600f,
                                           0.40f + 0.50f * ph);
                        }
                    }
                    break;
                }
                case sim::CharacterId::Titan: {
                    // Heavy golden-amber armored dive flare
                    if (f.state_frame <= 22u) {
                        additive_solids_.push_back(SolidDraw{
                            &unit_octa_,
                            make_euler_trs(uc, Vec3f{0.2f, anim_t * 6.0f, 0.0f}, Vec3f{1.15f, 1.25f, 1.15f}),
                            {0.980f, 0.720f, 0.140f}, {1.0f, 0.96f, 0.76f}, 0.44f, 0.96f, 1.08f,
                        });
                        push_circle_xy(additive_lines_, uc.x, uc.y, 0.16f, 1.40f, 20, 1.0f, 0.82f, 0.22f, 0.92f);
                    }
                    break;
                }
                case sim::CharacterId::Esper: {
                    // Glowing emerald Psi-Halo flare behind Esper
                    const float flare_r = 1.05f + 0.25f * std::sin(anim_t * 16.0f);
                    push_circle_xy(additive_lines_, uc.x - fdir * 0.22f, uc.y + 0.22f, -0.10f,
                                   flare_r, 24, 0.133f, 0.898f, 0.545f, 0.96f);
                    push_circle_xy(additive_lines_, uc.x - fdir * 0.22f, uc.y + 0.22f, -0.12f,
                                   flare_r * 1.32f, 8, 0.68f, 1.0f, 0.86f, 0.84f);
                    break;
                }
                case sim::CharacterId::Civic: {
                    // Tower Blitz Ultimate: rapid stacking of chartreuse-lime & safety-amber holographic skyscraper tiers!
                    if (f.state_frame >= 25u && f.state_frame <= 50u) {
                        Vec3f vic_base{to_f(f.pos.x) + fdir * 1.15f, to_f(f.pos.y), 0.0f};
                        if (f.special_aux > 0u && static_cast<std::size_t>(f.special_aux - 1u) < sim::kMaxPlayers) {
                            const sim::FighterState& vf = state.fighters[static_cast<std::size_t>(f.special_aux - 1u)];
                            if (vf.active != 0u) {
                                vic_base = Vec3f{to_f(vf.pos.x), to_f(vf.pos.y), 0.0f};
                            }
                        }
                        const float build_t = std::clamp(static_cast<float>(f.state_frame - 25u) / 14.0f, 0.0f, 1.0f);
                        const bool detonating = (f.state_frame >= 40u && f.state_frame <= 45u);
                        const float fade = (f.state_frame > 42u)
                                               ? std::max(0.0f, static_cast<float>(50u - f.state_frame) / 8.0f)
                                               : 1.0f;
                        const std::array<float, 3> lime_c{0.706f, 0.973f, 0.165f};
                        const std::array<float, 3> amber_c{0.961f, 0.620f, 0.043f};
                        const float hw = detonating ? 1.32f : 0.98f;
                        const float hd = 0.78f;
                        const int tiers = 1 + static_cast<int>(build_t * 4.0f);
                        for (int tr = 0; tr < tiers; ++tr) {
                            const float y0 = vic_base.y + static_cast<float>(tr) * 1.05f;
                            const float y1 = y0 + 1.02f;
                            const auto& col = (tr % 2 == 0) ? lime_c : amber_c;
                            // Translucent glowing floor slab
                            alpha_solids_.push_back(SolidDraw{
                                &unit_box_,
                                make_trs(Vec3f{vic_base.x, y0 + 0.04f, 0.0f}, Vec3f{hw * 2.0f, 0.08f, hd * 1.6f}),
                                col, {0.95f, 1.0f, 0.80f},
                                (detonating ? 0.52f : 0.24f) * fade, 0.96f, detonating ? 1.35f : 0.85f,
                            });
                            // Corner columns + horizontal beams + diagonal cross-braces
                            const float xs[2] = {vic_base.x - hw, vic_base.x + hw};
                            const float zs[2] = {-hd, hd};
                            for (float cx : xs) {
                                for (float cz : zs) {
                                    push_line(additive_lines_, Vec3f{cx, y0, cz}, Vec3f{cx, y1, cz},
                                              col[0], col[1], col[2], 0.95f * fade);
                                }
                            }
                            push_rect_xy(additive_lines_, xs[0], y0, xs[1], y1, zs[1],
                                         col[0], col[1], col[2], 0.96f * fade);
                            push_rect_xy(additive_lines_, xs[0], y0, xs[1], y1, zs[0],
                                         col[0], col[1], col[2], 0.65f * fade);
                            push_line(additive_lines_, Vec3f{xs[0], y0, zs[1]}, Vec3f{xs[1], y1, zs[1]},
                                      col[0], col[1], col[2], 0.78f * fade);
                            push_line(additive_lines_, Vec3f{xs[1], y0, zs[1]}, Vec3f{xs[0], y1, zs[1]},
                                      col[0], col[1], col[2], 0.78f * fade);
                        }
                        if (detonating) {
                            const float burst_r = 2.4f + static_cast<float>(f.state_frame - 40u) * 0.45f;
                            push_circle_xy(additive_lines_, vic_base.x, vic_base.y + 1.8f, 0.20f,
                                           burst_r, 24, lime_c[0], lime_c[1], lime_c[2], 0.98f * fade);
                            additive_solids_.push_back(SolidDraw{
                                &unit_sphere_,
                                make_trs(Vec3f{vic_base.x, vic_base.y + 1.6f, 0.0f}, Vec3f{1.5f, 2.8f, 1.1f}),
                                lime_c, {1.0f, 1.0f, 1.0f}, 0.46f * fade, 1.0f, 1.40f,
                            });
                        }
                    }
                    break;
                }
                case sim::CharacterId::Fluxo: {
                    // Tri-Core Convergence Ultimate: flanking holographic stance clones + unified triple prism beam!
                    if (f.state_frame >= 14u) {
                        const uint8_t cur_fm = sim::fluxo_form(f);
                        const float fade = (f.state_frame > 48u)
                                               ? std::max(0.0f, static_cast<float>(60u - f.state_frame) / 12.0f)
                                               : 1.0f;
                        const std::array<float, 3> cols[3] = {
                            {0.0f, 0.831f, 1.0f},     // Hydro Aqua
                            {0.063f, 0.725f, 0.506f}, // Bio Jade
                            {1.0f, 0.302f, 0.102f},   // Pyro Molten
                        };
                        int slot = 0;
                        for (uint8_t fm = 0u; fm < sim::kFluxoFormCount; ++fm) {
                            if (fm == cur_fm) {
                                continue;
                            }
                            const float z_off = (slot == 0) ? -1.05f : 1.05f;
                            const Vec3f clone_pos{to_f(f.pos.x) - fdir * 0.72f, to_f(f.pos.y) + 0.92f, z_off};
                            const auto& ccol = cols[fm];
                            alpha_solids_.push_back(SolidDraw{
                                &faceted_armor_,
                                make_euler_trs(clone_pos, Vec3f{0.0f, (f.facing < 0 ? kPi : 0.0f), 0.0f},
                                               Vec3f{0.46f, 0.86f, 0.42f}),
                                ccol, {1.0f, 1.0f, 1.0f}, 0.34f * fade, 0.96f, 1.05f,
                            });
                            alpha_solids_.push_back(SolidDraw{
                                &unit_octa_,
                                make_trs(Vec3f{clone_pos.x, clone_pos.y + 0.58f, z_off}, Vec3f{0.24f, 0.24f, 0.24f}),
                                ccol, {1.0f, 1.0f, 1.0f}, 0.42f * fade, 0.96f, 1.15f,
                            });
                            push_circle_xy(additive_lines_, clone_pos.x, clone_pos.y, z_off,
                                           0.78f, 6, ccol[0], ccol[1], ccol[2], 0.85f * fade);
                            ++slot;
                        }
                        if (f.state_frame >= 18u && f.state_frame <= 52u) {
                            const float b_fade = (f.state_frame > 46u)
                                                     ? std::max(0.0f, static_cast<float>(52u - f.state_frame) / 6.0f)
                                                     : 1.0f;
                            const float beam_len = 16.0f;
                            const float beam_cx = to_f(f.pos.x) + fdir * (0.60f + beam_len * 0.5f);
                            const float beam_cy = to_f(f.pos.y) + 1.08f;
                            const float pulse_y = 1.0f + 0.08f * std::sin(anim_t * 52.0f);
                            // Triple stacked Aqua / Jade / Molten unified prism beams!
                            additive_solids_.push_back(SolidDraw{
                                &unit_box_,
                                make_trs(Vec3f{beam_cx, beam_cy + 0.48f, 0.0f}, Vec3f{beam_len, 0.58f * b_fade * pulse_y, 0.65f * b_fade}),
                                cols[0], {0.82f, 0.98f, 1.0f}, 0.66f * b_fade, 1.0f, 1.32f,
                            });
                            additive_solids_.push_back(SolidDraw{
                                &unit_box_,
                                make_trs(Vec3f{beam_cx, beam_cy, 0.0f}, Vec3f{beam_len, 0.72f * b_fade * pulse_y, 0.82f * b_fade}),
                                cols[1], {0.84f, 1.0f, 0.92f}, 0.72f * b_fade, 1.0f, 1.36f,
                            });
                            additive_solids_.push_back(SolidDraw{
                                &unit_box_,
                                make_trs(Vec3f{beam_cx, beam_cy - 0.48f, 0.0f}, Vec3f{beam_len, 0.58f * b_fade * pulse_y, 0.65f * b_fade}),
                                cols[2], {1.0f, 0.90f, 0.72f}, 0.66f * b_fade, 1.0f, 1.32f,
                            });
                            opaque_solids_.push_back(SolidDraw{
                                &unit_box_,
                                make_trs(Vec3f{beam_cx, beam_cy, 0.0f}, Vec3f{beam_len, 0.34f * b_fade, 0.32f * b_fade}),
                                {1.0f, 1.0f, 1.0f}, {1.0f, 1.0f, 1.0f}, 1.0f, 1.0f, 1.42f,
                            });
                            const Vec3f muz{to_f(f.pos.x) + fdir * 0.68f, beam_cy, 0.18f};
                            push_ring_3d(additive_lines_, muz, Vec3f{0.0f, 1.0f, 0.0f}, Vec3f{0.0f, 0.0f, 1.0f},
                                         1.25f * b_fade, 6, 0.231f, 0.510f, 0.965f, 0.96f * b_fade);
                        }
                    }
                    break;
                }
                case sim::CharacterId::Blitz:
                case sim::CharacterId::Quake:
                    break;
                case sim::CharacterId::Base:
                default: {
                    // Vanguard Aegis Hyperbeam: 14u x 1.8u golden-orange beam during state_frame 11..46
                    if (f.state_frame >= 11u && f.state_frame <= 46u) {
                        const float fade = (f.state_frame > 38u)
                                               ? std::max(0.0f, static_cast<float>(46u - f.state_frame) / 8.0f)
                                               : 1.0f;
                        const float beam_len = 13.5f;
                        const float beam_cx = to_f(f.pos.x) + fdir * (0.50f + beam_len * 0.5f);
                        const float beam_cy = to_f(f.pos.y) + 1.05f;
                        const float jitter_h = 1.0f + 0.08f * std::sin(anim_t * 48.0f);
                        additive_solids_.push_back(SolidDraw{
                            &unit_box_,
                            make_trs(Vec3f{beam_cx, beam_cy, 0.0f}, Vec3f{beam_len, 1.80f * fade * jitter_h, 0.90f * fade}),
                            {1.0f, 0.62f, 0.12f}, {1.0f, 0.92f, 0.58f},
                            0.62f * fade, 1.0f, 1.25f,
                        });
                        opaque_solids_.push_back(SolidDraw{
                            &unit_box_,
                            make_trs(Vec3f{beam_cx, beam_cy, 0.0f}, Vec3f{beam_len, 0.72f * fade * jitter_h, 0.42f * fade}),
                            {1.0f, 0.98f, 0.88f}, {1.0f, 1.0f, 1.0f},
                            1.0f, 1.0f, 1.35f,
                        });
                        const Vec3f muz{to_f(f.pos.x) + fdir * 0.60f, beam_cy, 0.18f};
                        push_ring_3d(additive_lines_, muz, Vec3f{0.0f, 1.0f, 0.0f}, Vec3f{0.0f, 0.0f, 1.0f},
                                     1.15f * fade, 18, 1.0f, 0.92f, 0.42f, 0.95f * fade);
                        push_line(additive_lines_, muz, Vec3f{to_f(f.pos.x) + fdir * 14.0f, beam_cy, 0.22f},
                                  1.0f, 0.98f, 0.92f, 0.96f * fade);
                    }
                    break;
                }
            }
        }

        // Overclock Shard Golden Aura (pulsing electric-gold wireframe rings + speed shimmer)
        if (f.overclock_frames > 0u) {
            const Vec3f oc_c = add(bone_pos(sim::BoneId::Chest), jitter);
            const bool expiring = (f.overclock_frames <= 90u);
            const float blink_freq = expiring ? 28.0f : 10.0f;
            const float oc_pulse = 0.72f + 0.28f * std::sin(anim_t * blink_freq + static_cast<float>(i));
            const float oc_r = 0.88f * mod + 0.06f * oc_pulse;
            const Mat4 r1 = make_euler_trs(Vec3f{}, Vec3f{0.42f, anim_t * 3.1f, 0.28f}, Vec3f{1.0f, 1.0f, 1.0f});
            const Mat4 r2 = make_euler_trs(Vec3f{}, Vec3f{-0.48f, -anim_t * 2.6f, -0.35f}, Vec3f{1.0f, 1.0f, 1.0f});
            push_ring_3d(additive_lines_, oc_c,
                         Vec3f{r1.m[0], r1.m[1], r1.m[2]},
                         Vec3f{r1.m[4], r1.m[5], r1.m[6]},
                         oc_r, 6, 1.0f, 0.86f, 0.16f, 0.92f * oc_pulse);
            push_ring_3d(additive_lines_, oc_c,
                         Vec3f{r2.m[0], r2.m[1], r2.m[2]},
                         Vec3f{r2.m[4], r2.m[5], r2.m[6]},
                         oc_r * 0.82f, 6, 1.0f, 0.96f, 0.58f, 0.82f * oc_pulse);
            // Crisp ground speed ring beneath overclocked fighter (keeps torso silhouette 100% readable!)
            push_circle_xz(additive_lines_, pose.root_pos.x, pose.root_pos.y + 0.06f, 0.0f,
                           0.78f * mod, 6, 1.0f, 0.86f, 0.16f, 0.78f * oc_pulse);
        }

        // Signature Special 3D Visuals: ChargePunch aura, Reflector hex shell, InhaleCopy vortex rings, SpitStar shell
        if (f.action_state == sim::ActionState::SpitStar) {
            const Vec3f sc = bone_pos(sim::BoneId::Chest);
            const float star_spin = anim_t * 18.0f * (f.facing < 0 ? 1.0f : -1.0f);
            // Crisp faceted 6-point spinning golden-magenta cyber-star shell around tucked fighter
            for (float off : {0.0f, kPi / 3.0f, (2.0f * kPi) / 3.0f}) {
                alpha_solids_.push_back(SolidDraw{
                    &unit_octa_,
                    make_euler_trs(sc, Vec3f{0.18f, 0.14f, star_spin + off}, Vec3f{1.36f, 0.28f, 0.26f}),
                    {1.0f, 0.74f, 0.14f},
                    {1.0f, 0.30f, 0.78f},
                    0.82f,
                    0.96f,
                    0.62f,
                    0.0f,
                    0.32f,
                    0.65f,
                });
            }
            additive_solids_.push_back(SolidDraw{
                &unit_sphere_,
                make_trs(sc, Vec3f{0.34f, 0.34f, 0.34f}),
                {1.0f, 0.38f, 0.84f},
                {1.0f, 0.94f, 0.62f},
                0.32f,
                0.96f,
                0.78f,
            });
            push_circle_xy(additive_lines_, sc.x, sc.y, 0.18f, 0.86f, 20, 1.0f, 0.84f, 0.22f, 0.94f);
            push_circle_xy(additive_lines_, sc.x, sc.y, 0.20f, 0.62f, 16, 1.0f, 0.34f, 0.86f, 0.88f);
        }

        if (f.action_state == sim::ActionState::SpecialCharge || f.special_charge >= 100u) {
            const float chg_t = std::clamp(static_cast<float>(f.special_charge) / 100.0f, 0.0f, 1.0f);
            const Vec3f hand_p = sil.round_core ? resolved_hand_r_pos : add(bone_pos(sim::BoneId::HandR), jitter);
            const float pulse = 1.0f + 0.12f * std::sin(anim_t * 18.0f + static_cast<float>(i));
            const float aura_r = (f.action_state == sim::ActionState::SpecialCharge)
                                     ? ((0.16f + 0.32f * chg_t) * pulse)
                                     : (0.28f * pulse);
            const std::array<float, 3> chg_col = (f.special_charge >= 100u)
                                                     ? std::array<float, 3>{1.0f, 0.88f, 0.25f}
                                                     : std::array<float, 3>{1.0f, 0.56f, 0.14f};
            additive_solids_.push_back(SolidDraw{
                &unit_sphere_,
                make_trs(hand_p, Vec3f{aura_r, aura_r, aura_r}),
                chg_col,
                {1.0f, 0.98f, 0.88f},
                (f.action_state == sim::ActionState::SpecialCharge) ? (0.36f + 0.32f * chg_t) : 0.48f,
                0.95f,
                0.95f,
            });
            push_circle_xy(
                additive_lines_, hand_p.x, hand_p.y, hand_p.z + 0.05f,
                aura_r * 1.25f, 18, chg_col[0], chg_col[1], chg_col[2], 0.92f);
        }

        if ((f.special_flags & sim::kSpecialFlagReflector) != 0u) {
            const Vec3f ref_c = add(bone_pos(sim::BoneId::Chest), jitter);
            const float ref_r = 0.92f + 0.04f * std::sin(anim_t * 28.0f);
            alpha_solids_.push_back(SolidDraw{
                &unit_octa_,
                make_euler_trs(ref_c, Vec3f{anim_t * 1.4f, anim_t * 2.8f, 0.0f}, Vec3f{ref_r, ref_r, ref_r}),
                {0.24f, 0.90f, 1.0f},
                {1.0f, 0.94f, 0.52f},
                0.38f,
                0.95f,
                0.85f,
            });
            push_circle_xy(additive_lines_, ref_c.x, ref_c.y, 0.12f, ref_r * 1.04f, 6, 0.45f, 0.96f, 1.0f, 0.96f);
            push_circle_xy(additive_lines_, ref_c.x, ref_c.y, 0.14f, ref_r * 0.72f, 6, 1.0f, 0.92f, 0.46f, 0.92f);
        }

        if ((f.special_flags & sim::kSpecialFlagCounterStance) != 0u) {
            const Vec3f cnt_c = add(bone_pos(sim::BoneId::Chest), jitter);
            const float cnt_r = 0.96f + 0.04f * std::sin(anim_t * 22.0f);
            alpha_solids_.push_back(SolidDraw{
                &unit_octa_,
                make_euler_trs(cnt_c, Vec3f{anim_t * 1.1f, -anim_t * 2.2f, 0.0f}, Vec3f{cnt_r, cnt_r * 1.12f, cnt_r}),
                {1.0f, 0.56f, 0.14f},
                {1.0f, 0.92f, 0.45f},
                0.34f,
                0.95f,
                0.88f,
            });
            push_circle_xy(additive_lines_, cnt_c.x, cnt_c.y, 0.14f, cnt_r * 1.08f, 6, 1.0f, 0.68f, 0.22f, 0.96f);
            push_circle_xy(additive_lines_, cnt_c.x, cnt_c.y, 0.16f, cnt_r * 0.76f, 6, 1.0f, 0.96f, 0.62f, 0.92f);
        }

        if (f.action_state == sim::ActionState::Attack) {
            const sim::MoveId sp_mid = static_cast<sim::MoveId>(f.active_move_id);
            const sim::SpecialBehavior sp_b = sim::effective_move_def(f, sp_mid, rules).special_behavior;
            if (sp_b == sim::SpecialBehavior::CounterRiposte && f.special_phase == 1u && f.state_frame <= 10u) {
                const Vec3f rip_c = add(bone_pos(sim::BoneId::Chest), jitter);
                const float rip_r = 0.55f + static_cast<float>(f.state_frame) * 0.11f;
                push_circle_xy(additive_lines_, rip_c.x, rip_c.y, 0.18f, rip_r, 18, 1.0f, 0.95f, 0.64f, 0.96f);
                push_circle_xy(additive_lines_, rip_c.x, rip_c.y, 0.15f, rip_r * 0.72f, 12, 1.0f, 0.58f, 0.16f, 0.88f);
            } else if (sp_b == sim::SpecialBehavior::MonolithDrop && f.special_phase <= 2u) {
                const Vec3f mon_c = add(bone_pos(sim::BoneId::Pelvis), jitter);
                opaque_solids_.push_back(SolidDraw{
                    &unit_octa_,
                    make_euler_trs(mon_c, Vec3f{0.0f, 0.35f, 0.0f}, Vec3f{0.78f, 0.96f, 0.78f}),
                    {0.12f, 0.09f, 0.16f},
                    {0.96f, 0.28f, 0.86f},
                    1.0f,
                    0.92f,
                    0.78f,
                });
                alpha_solids_.push_back(SolidDraw{
                    &faceted_armor_,
                    make_euler_trs(mon_c, Vec3f{0.0f, -0.45f, 0.0f}, Vec3f{0.92f, 1.04f, 0.92f}),
                    {0.88f, 0.24f, 0.78f},
                    {1.0f, 0.86f, 0.98f},
                    0.34f,
                    0.95f,
                    0.92f,
                });
                push_circle_xy(additive_lines_, mon_c.x, mon_c.y, 0.18f, 0.96f, 6, 0.98f, 0.36f, 0.88f, 0.94f);
            } else if (sp_b == sim::SpecialBehavior::AimableDashRise) {
                const Vec3f thr_c = add(bone_pos(sim::BoneId::Chest), jitter);
                if (f.special_phase == 0u) {
                    const float t = std::clamp(static_cast<float>(f.state_frame) / 18.0f, 0.0f, 1.0f);
                    const float cr = 1.15f - 0.62f * t;
                    additive_solids_.push_back(SolidDraw{
                        &unit_sphere_,
                        make_trs(thr_c, Vec3f{0.28f + 0.14f * t, 0.28f + 0.14f * t, 0.28f + 0.14f * t}),
                        {0.22f, 0.92f, 1.0f},
                        {1.0f, 1.0f, 1.0f},
                        0.45f + 0.35f * t,
                        1.0f,
                        1.0f,
                    });
                    push_circle_xy(additive_lines_, thr_c.x, thr_c.y, 0.16f, cr, 16, 0.32f, 0.96f, 1.0f, 0.94f);
                    push_circle_xy(additive_lines_, thr_c.x, thr_c.y, 0.18f, cr * 0.65f, 12, 1.0f, 0.98f, 0.72f, 0.86f);
                } else if (f.state_frame <= 34u) {
                    const float ang_rad = (static_cast<float>(f.special_angle) / 65536.0f) * kTwoPi;
                    const Vec3f dvec{std::cos(ang_rad), std::sin(ang_rad), 0.0f};
                    const Vec3f tail = sub(thr_c, scale_v(dvec, 0.55f));
                    const Vec3f tip = add(thr_c, scale_v(dvec, 1.05f));
                    additive_solids_.push_back(SolidDraw{
                        &unit_taper_,
                        make_segment_mat(tail, tip, 0.42f, 0.42f),
                        {0.24f, 0.94f, 1.0f},
                        {1.0f, 1.0f, 1.0f},
                        0.58f,
                        1.0f,
                        1.0f,
                    });
                    push_line(additive_lines_, sub(tail, scale_v(dvec, 0.45f)), tip, 0.65f, 0.98f, 1.0f, 0.96f);
                }
            } else if (sp_b == sim::SpecialBehavior::PhaseShift && f.special_phase != 2u &&
                       f.state_frame >= 5u && f.state_frame <= 16u) {
                // Expanding holographic hexagonal prism-shatter ring (Concept B Phase Shift inset!)
                const Vec3f pc = add(bone_pos(sim::BoneId::Chest), jitter);
                const float u = static_cast<float>(f.state_frame - 5u) / 11.0f;
                const float ring_r = 0.62f + u * 1.15f;
                const float fade = 1.0f - u * 0.65f;
                const uint8_t fm = sim::fluxo_form(f);
                const std::array<float, 3> fm_col =
                    (fm == sim::kFluxoFormHydro) ? std::array<float, 3>{0.0f, 0.831f, 1.0f}
                  : ((fm == sim::kFluxoFormBio) ? std::array<float, 3>{0.063f, 0.725f, 0.506f}
                                                : std::array<float, 3>{1.0f, 0.302f, 0.102f});
                push_circle_xy(additive_lines_, pc.x, pc.y, 0.16f, ring_r, 6, fm_col[0], fm_col[1], fm_col[2], 0.96f * fade);
                push_circle_xy(additive_lines_, pc.x, pc.y, 0.18f, ring_r * 0.76f, 6, 0.231f, 0.510f, 0.965f, 0.88f * fade);
                for (int h = 0; h < 6; ++h) {
                    const float a = static_cast<float>(h) * (kTwoPi / 6.0f) + u * 0.45f;
                    const Vec3f hp{pc.x + std::cos(a) * ring_r, pc.y + std::sin(a) * ring_r, 0.12f};
                    alpha_solids_.push_back(SolidDraw{
                        &chamfer_box_,
                        make_euler_trs(hp, Vec3f{0.25f, a, a + 0.52f}, Vec3f{0.26f, 0.34f, 0.04f}),
                        fm_col, {0.82f, 0.96f, 1.0f}, 0.52f * fade, 0.96f, 1.08f,
                    });
                }
            } else if (sp_b == sim::SpecialBehavior::FlareBlitz && f.special_phase == 1u &&
                       f.state_frame >= 12u && f.state_frame <= 34u) {
                // Blazing jagged molten-orange comet cone enveloping Pyro during rush
                const float fdir = (f.facing < 0) ? -1.0f : 1.0f;
                const Vec3f fc = add(bone_pos(sim::BoneId::Chest), jitter);
                const Vec3f tail{fc.x - fdir * 1.45f, fc.y, fc.z};
                const Vec3f nose{fc.x + fdir * 1.30f, fc.y, fc.z};
                additive_solids_.push_back(SolidDraw{
                    &unit_taper_,
                    make_segment_mat(tail, nose, 0.92f, 0.92f),
                    {1.0f, 0.302f, 0.102f}, {1.0f, 0.88f, 0.42f}, 0.58f, 1.0f, 1.30f,
                });
                push_circle_xy(additive_lines_, nose.x - fdir * 0.35f, nose.y, 0.16f, 0.86f, 6, 1.0f, 0.72f, 0.22f, 0.94f);
            }
            // Bio hard-light plasma whip arcs extending cleanly from wrist emitter ring
            if (sp_b == sim::SpecialBehavior::VineTether ||
                (def.anim_style == sim::AnimStyle::FluxBio &&
                 (sp_mid == sim::MoveId::ForwardTilt || sp_mid == sim::MoveId::ForwardAir ||
                  sp_mid == sim::MoveId::BackAir || sp_mid == sim::MoveId::Grab))) {
                const bool is_back = (sp_mid == sim::MoveId::BackAir);
                const float fdir = (f.facing < 0) ? -1.0f : 1.0f;
                const float aim_x = is_back ? -fdir : fdir;
                const Vec3f wrist = add(bone_pos(is_back ? sim::BoneId::HandL : sim::BoneId::HandR), jitter);
                const bool is_vine = (sp_b == sim::SpecialBehavior::VineTether);
                const float wlen = is_vine ? 3.20f : 2.35f;
                const float y_end = is_vine ? 1.85f : -0.15f;
                constexpr int kWhipSegs = 10;
                Vec3f prev_p = wrist;
                for (int ws = 1; ws <= kWhipSegs; ++ws) {
                    const float t = static_cast<float>(ws) / static_cast<float>(kWhipSegs);
                    const float wave = std::sin(t * 7.2f - anim_t * 18.0f) * (0.28f * t);
                    const Vec3f np{
                        wrist.x + aim_x * wlen * t,
                        wrist.y + y_end * t + wave,
                        wrist.z + std::sin(t * 4.5f) * 0.10f,
                    };
                    const float rad = (0.068f * (1.0f - t * 0.55f));
                    additive_solids_.push_back(SolidDraw{
                        &unit_taper_,
                        make_segment_mat(prev_p, np, rad, rad),
                        {0.063f, 0.90f, 0.58f}, {0.72f, 1.0f, 0.88f}, 0.86f, 0.98f, 1.24f,
                    });
                    push_line(additive_lines_, prev_p, np, 0.62f, 1.0f, 0.84f, 0.96f);
                    prev_p = np;
                }
            }
        }

        if (f.action_state == sim::ActionState::Attack &&
            f.active_move_id == static_cast<uint16_t>(sim::MoveId::NeutralSpecial) &&
            (f.special_flags & sim::kSpecialFlagUsingCopy) == 0u &&
            f.special_phase == 0u &&
            f.state_frame >= 6u && f.state_frame <= 28u &&
            rules.move(f.character_id, sim::MoveId::NeutralSpecial).special_behavior ==
                sim::SpecialBehavior::InhaleCopy) {
            const float fdir = static_cast<float>(f.facing);
            const Vec3f mouth{pose.root_pos.x + 0.70f * fdir, pose.root_pos.y + 0.70f, 0.0f};
            for (int r = 0; r < 3; ++r) {
                const float phase = std::fmod(anim_t * 3.8f + static_cast<float>(r) * 0.333f, 1.0f);
                const float inv = 1.0f - phase;
                const float dist = 0.25f + inv * 2.75f;
                const float ring_r = 0.22f + inv * 0.68f;
                const Vec3f rc_pos{mouth.x + fdir * dist, mouth.y, 0.0f};
                push_ring_3d(
                    additive_lines_, rc_pos,
                    Vec3f{0.0f, 1.0f, 0.0f}, Vec3f{0.0f, 0.0f, 1.0f},
                    ring_r, 18, 0.75f, 0.96f, 1.0f, 0.25f + 0.65f * phase);
            }
        }

        // Animated faceted geodesic energy shield with breathing, low-HP jitter & counter-rotating 3D bands
        if (f.action_state == sim::ActionState::Shield) {
            const float hp_ratio = std::clamp(to_f(f.shield_hp) / to_f(sim::kShieldMaxHp), 0.0f, 1.0f);
            const float breathe = 1.0f + 0.015f * std::sin(anim_t * 5.4f + static_cast<float>(i) * 1.7f);
            const float rad = (0.30f + 0.78f * hp_ratio) * breathe;
            const float low_amp = (hp_ratio < 0.25f) ? ((0.25f - hp_ratio) / 0.25f) * 0.045f : 0.0f;
            const Vec3f sh_jitter{
                std::sin(anim_t * 53.0f + static_cast<float>(i)) * low_amp,
                std::cos(anim_t * 61.0f + static_cast<float>(i)) * low_amp,
                0.0f,
            };
            const Vec3f chest_p = add(bone_pos(sim::BoneId::Chest), sh_jitter);
            const float red_mix = 1.0f - hp_ratio;
            const std::array<float, 3> sh_col = {
                acc[0] * hp_ratio + 0.95f * red_mix,
                acc[1] * hp_ratio + 0.18f * red_mix,
                acc[2] * hp_ratio + 0.22f * red_mix,
            };
            alpha_solids_.push_back(SolidDraw{
                &hex_shield_,
                make_euler_trs(chest_p, Vec3f{anim_t * 0.35f, anim_t * 0.78f, 0.0f}, Vec3f{rad, rad, rad}),
                sh_col,
                {1.0f, 1.0f, 1.0f},
                0.32f,
                0.90f,
                0.24f + 0.28f * red_mix,
            });
            // Two counter-rotating tilted 3D wireframe energy bands
            const Mat4 band1 = make_euler_trs(
                Vec3f{}, Vec3f{0.58f, anim_t * 1.65f, 0.32f}, Vec3f{1.0f, 1.0f, 1.0f});
            const Mat4 band2 = make_euler_trs(
                Vec3f{}, Vec3f{-0.64f, -anim_t * 1.35f, -0.45f}, Vec3f{1.0f, 1.0f, 1.0f});
            push_ring_3d(
                additive_lines_, chest_p,
                Vec3f{band1.m[0], band1.m[1], band1.m[2]},
                Vec3f{band1.m[4], band1.m[5], band1.m[6]},
                rad * 1.03f, 28, sh_col[0], sh_col[1], sh_col[2], 0.85f);
            push_ring_3d(
                additive_lines_, chest_p,
                Vec3f{band2.m[0], band2.m[1], band2.m[2]},
                Vec3f{band2.m[4], band2.m[5], band2.m[6]},
                rad * 1.06f, 28,
                std::min(1.0f, sh_col[0] + 0.25f),
                std::min(1.0f, sh_col[1] + 0.25f),
                std::min(1.0f, sh_col[2] + 0.25f),
                0.68f);
            push_circle_xy(opaque_lines_, chest_p.x, chest_p.y, 0.08f, rad, 24, sh_col[0], sh_col[1], sh_col[2], 0.45f);
        }

        // ShieldBreak dizzy ring orbiting above Head
        if (f.action_state == sim::ActionState::ShieldBreak) {
            const Vec3f hp = bone_pos(sim::BoneId::Head);
            const float ring_y = hp.y + 0.42f;
            push_circle_xz(opaque_lines_, hp.x, ring_y, hp.z, 0.42f, 18, 0.98f, 0.80f, 0.15f, 0.9f);
            for (int k = 0; k < 3; ++k) {
                const float ang = static_cast<float>(render_tick) * 0.12f + static_cast<float>(k) * (kTwoPi / 3.0f);
                const Vec3f dp{hp.x + std::cos(ang) * 0.42f, ring_y, hp.z + std::sin(ang) * 0.42f};
                opaque_solids_.push_back(SolidDraw{
                    &unit_octa_,
                    make_trs(dp, Vec3f{0.09f, 0.09f, 0.09f}),
                    {1.0f, 0.85f, 0.20f},
                    {1.0f, 1.0f, 1.0f},
                    1.0f,
                });
            }
        }

        // Dynamic Slope & Platform Projected Drop Shadow + Subtle Grounded Contact Ring
        if (!portrait_mode) {
            const float shadow_rx = (sil.round_core ? 0.50f : std::max(0.44f, sil.chest_rx * 1.18f)) * mod;
            const float shadow_rz = (sil.round_core ? 0.44f : std::max(0.36f, sil.chest_rz * 0.88f)) * mod;
            const FighterDropShadow ds = compute_fighter_drop_shadow(
                stage, pose.root_pos.x, pose.root_pos.y, shadow_rx, shadow_rz);
            if (ds.valid) {
                alpha_solids_.push_back(SolidDraw{
                    &unit_prism_,
                    make_euler_trs(
                        Vec3f{ds.world_x, ds.world_y + 0.015f, 0.0f},
                        Vec3f{0.0f, 0.0f, ds.slope_angle_rad},
                        Vec3f{ds.radius_x * 2.0f, 0.020f, ds.radius_z * 2.0f}),
                    {0.008f, 0.010f, 0.015f},
                    {0.008f, 0.010f, 0.015f},
                    ds.alpha,
                    0.0f,
                    0.0f,
                    0.0f,
                    0.0f,
                    0.0f,
                });

                const float h_above = std::fabs(pose.root_pos.y - ds.world_y);
                const Vec3f ring_u{std::cos(ds.slope_angle_rad), std::sin(ds.slope_angle_rad), 0.0f};
                const Vec3f ring_v{0.0f, 0.0f, 1.0f};
                if (h_above < 0.20f) {
                    push_ring_3d(
                        opaque_lines_,
                        Vec3f{ds.world_x, ds.world_y + 0.026f, 0.0f},
                        ring_u, ring_v,
                        ds.radius_x * 0.90f, 18,
                        acc[0], acc[1], acc[2], 0.36f);
                } else if (f.grounded == 0u) {
                    push_line(
                        opaque_lines_,
                        Vec3f{pose.root_pos.x, pose.root_pos.y, 0.0f},
                        Vec3f{ds.world_x, ds.world_y + 0.02f, 0.0f},
                        acc[0], acc[1], acc[2], 0.24f);
                    push_ring_3d(
                        opaque_lines_,
                        Vec3f{ds.world_x, ds.world_y + 0.026f, 0.0f},
                        ring_u, ring_v,
                        ds.radius_x * 0.92f, 16,
                        acc[0], acc[1], acc[2], 0.45f * std::clamp(ds.alpha / 0.54f, 0.25f, 1.0f));
                }
            }
        }

        // ---- Debug Overlays per Fighter (anchored on exact curr_state sim pose) ----
        sim::SkeletonWorldPose sim_pose{};
        if (overlays.show_hurtboxes || overlays.show_hitboxes ||
            (i == 0u && highlights.show_bone_gizmo)) {
            sim_pose = (i == 0u && highlights.override_p0_pose)
                           ? highlights.p0_override_pose
                           : sim::sample_fighter_pose(f, rules, slot_idle_phase);
        }

        // Animation Studio: Onion-skin prev (cyan) & next (magenta) keyframe ghosts on P0.
        if (i == 0u && highlights.show_onion_skin) {
            if (highlights.has_onion_prev) {
                push_ghost_pose(highlights.onion_prev_pose, bulk, {0.14f, 0.78f, 0.96f}, 0.20f);
            }
            if (highlights.has_onion_next) {
                push_ghost_pose(highlights.onion_next_pose, bulk, {0.96f, 0.34f, 0.74f}, 0.20f);
            }
        }

        // Animation Studio: 3D bone pivot rotation rings & Pelvis/Root translation arrows on P0.
        if (i == 0u && highlights.show_bone_gizmo &&
            highlights.selected_bone >= 0 &&
            highlights.selected_bone < static_cast<int>(sim::kBoneCount)) {
            const sim::BoneId sel_bone = static_cast<sim::BoneId>(highlights.selected_bone);
            const Vec3f pivot = to_v3(sim_pose.bones[static_cast<std::size_t>(sel_bone)].pos);

            // Subtle joint markers on all bones so clickable pivots are easy to spot.
            for (std::size_t b = 0; b < sim::kBoneCount; ++b) {
                const Vec3f jp = to_v3(sim_pose.bones[b].pos);
                const bool is_sel = (static_cast<int>(b) == highlights.selected_bone);
                if (is_sel) {
                    alpha_solids_.push_back(SolidDraw{
                        &unit_octa_,
                        make_trs(jp, Vec3f{0.07f, 0.07f, 0.07f}),
                        {1.0f, 0.85f, 0.18f},
                        {1.0f, 1.0f, 1.0f},
                        0.92f,
                    });
                    push_circle_xy(overlay_lines_, jp.x, jp.y, jp.z, 0.085f, 12, 1.0f, 0.88f, 0.22f, 1.0f);
                } else {
                    push_circle_xy(overlay_lines_, jp.x, jp.y, jp.z, 0.032f, 8, 0.72f, 0.92f, 1.0f, 0.65f);
                }
            }

            const sim::Mat3x3 parent_rot = gizmo_parent_world_rot(sim_pose, sel_bone);
            const GizmoEulerAxes axes = compute_gizmo_euler_axes(
                parent_rot, highlights.selected_bone_ry, highlights.selected_bone_rz);

            const auto is_axis_hi = [&](GizmoAxis a) -> bool {
                const int code = static_cast<int>(a);
                return highlights.active_gizmo_axis == code || highlights.hovered_gizmo_axis == code;
            };

            const float ring_r = 0.42f;
            auto draw_rot_ring = [&](GizmoAxis axis, Vec3f u, Vec3f v, float br, float bg, float bb) {
                const bool hi = is_axis_hi(axis);
                const float rr = hi ? 1.0f : br;
                const float rg = hi ? 0.88f : bg;
                const float rb = hi ? 0.20f : bb;
                const float al = hi ? 1.0f : 0.85f;
                push_ring_3d(overlay_lines_, pivot, u, v, ring_r, 36, rr, rg, rb, al);
                if (hi) {
                    push_ring_3d(overlay_lines_, pivot, u, v, ring_r + 0.018f, 36, 1.0f, 0.95f, 0.48f, 0.95f);
                }
            };

            draw_rot_ring(GizmoAxis::RotX, axes.x_u, axes.x_v, 0.98f, 0.28f, 0.30f);  // Red = X
            draw_rot_ring(GizmoAxis::RotY, axes.y_u, axes.y_v, 0.24f, 0.94f, 0.44f);  // Green = Y
            draw_rot_ring(GizmoAxis::RotZ, axes.z_u, axes.z_v, 0.30f, 0.64f, 1.00f);  // Blue = Z

            if (sel_bone == sim::BoneId::Pelvis || sel_bone == sim::BoneId::Root) {
                const bool hi_x = is_axis_hi(GizmoAxis::MoveX);
                const bool hi_y = is_axis_hi(GizmoAxis::MoveY);
                const Vec3f sx = add(pivot, Vec3f{0.12f, 0.0f, 0.0f});
                const Vec3f sy = add(pivot, Vec3f{0.0f, 0.12f, 0.0f});
                push_arrow_xy(
                    overlay_lines_, sx, 0.50f, 0.0f,
                    hi_x ? 1.0f : 0.98f, hi_x ? 0.88f : 0.30f, hi_x ? 0.20f : 0.30f, 1.0f);
                if (hi_x) {
                    push_arrow_xy(overlay_lines_, add(sx, Vec3f{0.0f, 0.015f, 0.0f}), 0.50f, 0.0f, 1.0f, 0.95f, 0.45f, 0.95f);
                }
                push_arrow_xy(
                    overlay_lines_, sy, 0.0f, 0.50f,
                    hi_y ? 1.0f : 0.26f, hi_y ? 0.88f : 0.96f, hi_y ? 0.20f : 0.44f, 1.0f);
                if (hi_y) {
                    push_arrow_xy(overlay_lines_, add(sy, Vec3f{0.015f, 0.0f, 0.0f}), 0.0f, 0.50f, 1.0f, 0.95f, 0.45f, 0.95f);
                }
            }
        }

        if (overlays.show_hurtboxes) {
            const bool inv = (f.invuln_frames > 0u);
            const std::array<float, 3> base_hcol = inv ? std::array<float, 3>{0.20f, 0.78f, 0.98f}
                                                       : std::array<float, 3>{0.18f, 0.88f, 0.38f};
            for (std::size_t h = 0; h < sim::kMaxHurtboxes; ++h) {
                const sim::HurtboxDef& hurt = def.hurtboxes[h];
                const Vec3f hp = to_v3(sim::bone_world_point(sim_pose, hurt.bone, hurt.local_offset));
                const float r = to_f(hurt.radius);
                const bool is_sel = (static_cast<int>(h) == highlights.selected_hurtbox);
                const std::array<float, 3> hcol = is_sel
                    ? std::array<float, 3>{1.0f, 0.85f, 0.15f}
                    : base_hcol;
                alpha_solids_.push_back(SolidDraw{
                    &unit_sphere_,
                    make_trs(hp, Vec3f{r, r, r}),
                    hcol,
                    {1.0f, 1.0f, 1.0f},
                    is_sel ? 0.36f : 0.22f,
                });
                push_circle_xy(overlay_lines_, hp.x, hp.y, 0.25f, r, 18, hcol[0], hcol[1], hcol[2], is_sel ? 1.0f : 0.85f);
                if (is_sel) {
                    push_circle_xy(overlay_lines_, hp.x, hp.y, 0.26f, r + 0.03f, 18, 1.0f, 0.92f, 0.35f, 1.0f);
                }
            }
        }

        if (overlays.show_hitboxes) {
            const bool attacking =
                f.action_state == sim::ActionState::Attack ||
                f.action_state == sim::ActionState::LedgeAttack ||
                f.action_state == sim::ActionState::Grab;
            if (attacking) {
                const sim::MoveId mid = static_cast<sim::MoveId>(f.active_move_id);
                std::array<sim::HitboxDef, sim::kMaxHitboxesPerMove> active_hbs{};
                const uint8_t active_hb_count =
                    sim::resolve_active_move_hitboxes(f, mid, rules, active_hbs);
                for (uint8_t h = 0u; h < active_hb_count; ++h) {
                    const sim::HitboxDef& hb = active_hbs[h];
                    const Vec3f hp = to_v3(sim::bone_world_point(sim_pose, hb.bone, hb.local_offset));
                    const float r = to_f(hb.radius);
                    const bool is_sel = (static_cast<int>(h) == highlights.selected_hitbox);
                    const std::array<float, 3> col = is_sel
                        ? std::array<float, 3>{1.0f, 0.85f, 0.15f}
                        : ((hb.is_grab != 0u) ? std::array<float, 3>{0.78f, 0.28f, 0.96f}
                                              : std::array<float, 3>{0.96f, 0.22f, 0.22f});
                    alpha_solids_.push_back(SolidDraw{
                        &unit_sphere_,
                        make_trs(hp, Vec3f{r, r, r}),
                        col,
                        {1.0f, 0.92f, 0.78f},
                        is_sel ? 0.44f : 0.34f,
                    });
                    push_circle_xy(overlay_lines_, hp.x, hp.y, 0.35f, r, 20, col[0], col[1], col[2], 0.98f);
                    if (is_sel) {
                        push_circle_xy(overlay_lines_, hp.x, hp.y, 0.36f, r + 0.03f, 20, 1.0f, 0.95f, 0.45f, 1.0f);
                    }
                    if (highlights.show_launch_arrows && hb.is_grab == 0u) {
                        const float rad = (static_cast<float>(hb.launch_angle) / 65536.0f) * kTwoPi;
                        const float dx = std::cos(rad) * static_cast<float>(f.facing);
                        const float dy = std::sin(rad);
                        const float arrow_len = std::clamp(0.7f + to_f(hb.kb_scaling), 0.7f, 2.5f);
                        push_arrow_xy(
                            overlay_lines_,
                            Vec3f{hp.x, hp.y, 0.40f},
                            dx * arrow_len,
                            dy * arrow_len,
                            1.0f, is_sel ? 0.96f : 0.82f, is_sel ? 0.28f : 0.22f, 1.0f);
                    }
                }
            }
        }

        if (overlays.show_bones) {
            for (std::size_t b = 1; b < sim::kBoneCount; ++b) {
                const int8_t parent = sim::kBoneParents[b];
                if (parent >= 0) {
                    push_line(
                        overlay_lines_,
                        bone_pos(static_cast<sim::BoneId>(parent)),
                        bone_pos(static_cast<sim::BoneId>(b)),
                        0.95f, 0.98f, 1.0f, 0.95f);
                }
            }
            for (std::size_t b = 0; b < sim::kBoneCount; ++b) {
                const Vec3f bp = bone_pos(static_cast<sim::BoneId>(b));
                push_circle_xy(overlay_lines_, bp.x, bp.y, bp.z, 0.045f, 8, 0.25f, 0.95f, 1.0f, 0.95f);
            }
        }

        if (overlays.show_ecb_and_ledge) {
            const float px = to_f(f.pos.x);
            const float py = to_f(f.pos.y);
            const float hw = to_f(def.ecb_half_width);
            const float eh = to_f(def.ecb_height);
            push_rect_xy(overlay_lines_, px - hw, py, px + hw, py + eh, 0.3f, 0.98f, 0.85f, 0.18f, 0.9f);

            if (f.grounded == 0u && f.ledge_cooldown == 0u) {
                const float lx = px + to_f(def.ledge_grab_offset_x) * static_cast<float>(f.facing);
                const float ly = py + to_f(def.ledge_grab_offset_y);
                const float lhw = to_f(def.ledge_grab_half_w);
                const float lhh = to_f(def.ledge_grab_half_h);
                push_rect_xy(overlay_lines_, lx - lhw, ly - lhh, lx + lhw, ly + lhh, 0.32f, 0.18f, 0.92f, 0.98f, 0.9f);
            }
        }

        if (overlays.show_velocity_vectors) {
            const Vec3f origin = bone_pos(sim::BoneId::Pelvis);
            push_arrow_xy(
                overlay_lines_, origin,
                to_f(f.vel.x) * 8.0f, to_f(f.vel.y) * 8.0f,
                0.22f, 0.96f, 0.45f, 0.95f);
            push_arrow_xy(
                overlay_lines_, origin,
                to_f(f.knockback_vel.x) * 8.0f, to_f(f.knockback_vel.y) * 8.0f,
                0.98f, 0.26f, 0.30f, 0.95f);
        }
    }

    // 5. Active Projectiles (Archetype-Distinct 3D Silhouettes + SeismicWave Crest + SpitStar + Reflected Flare)
    for (std::size_t p = 0; p < sim::kMaxProjectiles; ++p) {
        const sim::ProjectileState& proj = state.projectiles[p];
        if (proj.active == 0u) {
            continue;
        }
        const sim::CharacterId src_cid = sim::proj_source_char(proj);
        const sim::AnimStyle src_style = rules.character(src_cid).anim_style;
        const bool is_arc_bolt = sim::proj_is_arc_bolt(proj);
        const bool is_seismic = sim::proj_is_seismic(proj);
        const bool is_crescent = sim::proj_is_crescent(proj);
        const bool is_star = sim::proj_is_spit_star(proj);
        const bool is_reflected = sim::proj_is_reflected(proj);
        const ProjectileVisualStyle pstyle = is_star
            ? ProjectileVisualStyle::VortexStar
            : projectile_visual_style_for(src_cid, src_style);

        const auto acc = player_accent_color(
            resolve_projectile_color_slot(proj.owner, highlights.player_color_slots));
        const std::array<float, 3> p_col{acc[0], acc[1], acc[2]};
        const std::array<float, 3> core_col{
            std::min(1.0f, acc[0] * 0.35f + 0.65f),
            std::min(1.0f, acc[1] * 0.35f + 0.65f),
            std::min(1.0f, acc[2] * 0.35f + 0.65f),
        };
        const Vec3f pp = interpolate_projectile_pos(prev_state.projectiles[p], proj, interp_alpha);
        const Vec3f sim_pp{to_f(proj.pos.x), to_f(proj.pos.y), 0.0f};
        const float vx = to_f(proj.vel.x);
        const float vy = to_f(proj.vel.y);
        const float spd = std::hypot(vx, vy);
        const float flight_angle = (spd > 1e-4f) ? std::atan2(vy, vx) : ((proj.facing < 0) ? kPi : 0.0f);
        const Vec3f dir{std::cos(flight_angle), std::sin(flight_angle), 0.0f};
        const Vec3f perp{-dir.y, dir.x, 0.0f};
        const float spin = static_cast<float>(render_tick) * 0.22f;

        if (is_arc_bolt) {
            // ArcBlaster plasma rail-bolt: hot white core lance inside blazing neon-magenta energy shell + wake ring
            const Vec3f tail = sub(pp, scale_v(dir, 0.48f));
            const Vec3f nose = add(pp, scale_v(dir, 0.44f));
            opaque_solids_.push_back(SolidDraw{
                &unit_box_,
                make_euler_trs(pp, Vec3f{0.0f, 0.0f, flight_angle}, Vec3f{0.94f, 0.058f, 0.058f}),
                {1.0f, 0.88f, 0.96f},
                {1.0f, 1.0f, 1.0f},
                1.0f, 1.0f, 1.15f, 0.0f, 0.10f, 1.35f,
            });
            additive_solids_.push_back(SolidDraw{
                &chamfer_box_,
                make_euler_trs(pp, Vec3f{spin * 1.4f, 0.0f, flight_angle}, Vec3f{0.82f, 0.145f, 0.145f}),
                {1.0f, 0.18f, 0.65f},
                {1.0f, 0.72f, 0.94f},
                0.76f, 0.96f, 1.10f, 0.0f, 0.15f, 1.30f,
            });
            push_ring_3d(additive_lines_, tail, perp, Vec3f{0.0f, 0.0f, 1.0f},
                         0.24f, 12, 1.0f, 0.22f, 0.72f, 0.94f);
            push_line(additive_lines_, sub(tail, scale_v(dir, 0.36f)), nose, 1.0f, 0.72f, 0.94f, 0.96f);
        } else if (sim::proj_is_charged_blast(proj)) {
            const bool full_chg = (proj.move_id == sim::kProjMoveIdChargedBlast);
            const float sc = full_chg ? 2.2f : 1.5f;
            const Vec3f tail = sub(pp, scale_v(dir, 0.42f * sc));
            opaque_solids_.push_back(SolidDraw{
                &unit_sphere_,
                make_euler_trs(pp, Vec3f{0.0f, 0.0f, flight_angle}, Vec3f{0.26f * sc, 0.18f * sc, 0.18f * sc}),
                {1.0f, 0.98f, 0.88f}, {1.0f, 1.0f, 1.0f},
                1.0f, 1.0f, 1.35f, 0.0f, 0.10f, 1.40f,
            });
            additive_solids_.push_back(SolidDraw{
                &unit_taper_,
                make_segment_mat(tail, add(pp, scale_v(dir, 0.34f * sc)), 0.24f * sc, 0.24f * sc),
                p_col, {1.0f, 0.98f, 0.82f},
                0.74f, 0.96f, 1.25f, 0.0f, 0.14f, 1.35f,
            });
            push_ring_3d(additive_lines_, tail, perp, Vec3f{0.0f, 0.0f, 1.0f},
                         0.28f * sc, 18, p_col[0], p_col[1], p_col[2], 0.95f);
            if (full_chg) {
                push_ring_3d(additive_lines_, sub(tail, scale_v(dir, 0.45f)), perp, Vec3f{0.0f, 0.0f, 1.0f},
                             0.42f, 18, 1.0f, 0.96f, 0.72f, 0.88f);
            }
        } else if (proj.move_id == sim::kProjMoveIdPsiFlash) {
            const bool detonating = (proj.lifetime_frames <= 7u);
            const float pulse = 1.0f + 0.14f * std::sin(anim_t * 24.0f);
            const float orb_r = detonating ? (1.85f + static_cast<float>(7u - proj.lifetime_frames) * 0.22f)
                                           : (0.46f * pulse);
            alpha_solids_.push_back(SolidDraw{
                &hex_shield_,
                make_euler_trs(pp, Vec3f{spin * 0.9f, spin * 1.4f, 0.0f}, Vec3f{orb_r, orb_r, orb_r}),
                {0.133f, 0.898f, 0.545f}, {0.72f, 1.0f, 0.90f},
                detonating ? 0.56f : 0.72f, 0.96f, 1.25f,
            });
            opaque_solids_.push_back(SolidDraw{
                &unit_sphere_,
                make_trs(pp, Vec3f{orb_r * 0.42f, orb_r * 0.42f, orb_r * 0.42f}),
                {0.82f, 1.0f, 0.92f}, {1.0f, 1.0f, 1.0f},
                1.0f, 1.0f, 1.35f,
            });
            push_circle_xy(additive_lines_, pp.x, pp.y, 0.16f, orb_r * 1.24f, 22, 0.133f, 0.898f, 0.545f, 0.94f);
        } else if (proj.move_id == sim::kProjMoveIdPsiFire) {
            const Vec3f tail = sub(pp, scale_v(dir, 0.42f));
            additive_solids_.push_back(SolidDraw{
                &unit_taper_,
                make_segment_mat(tail, add(pp, scale_v(dir, 0.38f)), 0.24f, 0.24f),
                {0.133f, 0.898f, 0.545f}, {0.82f, 1.0f, 0.92f},
                0.80f, 0.96f, 1.20f,
            });
            opaque_solids_.push_back(SolidDraw{
                &unit_octa_,
                make_euler_trs(pp, Vec3f{spin, spin * 1.5f, flight_angle}, Vec3f{0.20f, 0.16f, 0.16f}),
                {0.82f, 1.0f, 0.92f}, {1.0f, 1.0f, 1.0f}, 1.0f, 1.0f, 1.30f,
            });
        } else if (proj.move_id == sim::kProjMoveIdPsiFirePillar) {
            const Vec3f pc{pp.x, pp.y + 0.70f, 0.0f};
            const float flicker = 0.88f + 0.16f * std::sin(anim_t * 36.0f + pp.x * 2.0f);
            alpha_solids_.push_back(SolidDraw{
                &unit_taper_,
                make_trs(pc, Vec3f{0.84f * flicker, 1.65f, 0.84f * flicker}),
                {0.133f, 0.898f, 0.545f}, {0.72f, 1.0f, 0.88f},
                0.68f, 0.96f, 1.18f,
            });
            additive_solids_.push_back(SolidDraw{
                &unit_taper_,
                make_trs(Vec3f{pc.x, pc.y - 0.10f, 0.0f}, Vec3f{0.44f, 1.40f * flicker, 0.44f}),
                {0.78f, 1.0f, 0.90f}, {1.0f, 1.0f, 1.0f},
                0.85f, 1.0f, 1.30f,
            });
            push_circle_xz(additive_lines_, pp.x, pp.y + 0.06f, 0.0f, 0.78f, 18, 0.133f, 0.898f, 0.545f, 0.92f);
            push_circle_xz(additive_lines_, pp.x, pp.y + 0.85f, 0.0f, 0.58f * flicker, 16, 0.68f, 1.0f, 0.86f, 0.82f);
        } else if (proj.move_id == sim::kProjMoveIdPsiThunder) {
            opaque_solids_.push_back(SolidDraw{
                &unit_octa_,
                make_euler_trs(pp, Vec3f{spin * 1.4f, spin * 1.9f, 0.0f}, Vec3f{0.34f, 0.34f, 0.34f}),
                {0.76f, 1.0f, 0.90f}, {1.0f, 1.0f, 1.0f}, 1.0f, 1.0f, 1.32f,
            });
            const Mat4 t_ring = make_euler_trs(Vec3f{}, Vec3f{0.55f, spin * 2.2f, -0.45f}, Vec3f{1.0f, 1.0f, 1.0f});
            push_ring_3d(additive_lines_, pp,
                         Vec3f{t_ring.m[0], t_ring.m[1], t_ring.m[2]},
                         Vec3f{t_ring.m[4], t_ring.m[5], t_ring.m[6]},
                         0.52f, 16, 0.133f, 0.898f, 0.545f, 0.95f);
            push_circle_xy(additive_lines_, pp.x, pp.y, 0.14f, 0.42f, 14, 0.72f, 1.0f, 0.88f, 0.90f);
        } else if (sim::is_civic_proj_sentinel(proj.move_id)) {
            const float fdir = (proj.facing < 0) ? -1.0f : 1.0f;
            const std::array<float, 3> lime_c{0.706f, 0.973f, 0.165f};
            const std::array<float, 3> amber_c{0.961f, 0.620f, 0.043f};
            const std::array<float, 3> cream_c{0.79f, 0.75f, 0.65f};
            const std::array<float, 3> obs_c{0.14f, 0.16f, 0.19f};
            const std::array<float, 3> bark_c{0.26f, 0.20f, 0.14f};

            auto draw_drone_rocket = [&](Vec3f rp, bool ridden, float aura_boost) {
                const float r_yaw = (proj.facing < 0) ? kPi : 0.0f;
                const Vec3f rc{rp.x, ridden ? (rp.y - 0.10f) : rp.y, rp.z};
                // Faceted titanium-cream torpedo-bot fuselage
                opaque_solids_.push_back(SolidDraw{
                    &chamfer_box_,
                    make_euler_trs(rc, Vec3f{0.0f, r_yaw, 0.0f}, Vec3f{0.96f, 0.44f, 0.44f}),
                    cream_c, lime_c, 1.0f, 0.68f, 0.08f * aura_boost, 0.0f, 0.42f, 0.18f,
                });
                // Dark obsidian nose cone (+facing, seated flush against cream fuselage with zero seam gap)
                opaque_solids_.push_back(SolidDraw{
                    &unit_taper_,
                    make_euler_trs(Vec3f{rc.x + fdir * 0.54f, rc.y, rc.z},
                                   Vec3f{0.0f, 0.0f, -fdir * kPi * 0.5f},
                                   Vec3f{0.52f, 0.50f, 0.52f}),
                    obs_c, lime_c, 1.0f, 0.86f, 0.0f,
                });
                // Mischievous glowing chartreuse visor eyes on nose cone sides
                for (float ez : {-1.0f, 1.0f}) {
                    opaque_solids_.push_back(SolidDraw{
                        &unit_box_,
                        make_euler_trs(Vec3f{rc.x + fdir * 0.54f, rc.y + 0.06f, rc.z + ez * 0.16f},
                                       Vec3f{0.0f, 0.0f, fdir * 0.25f},
                                       Vec3f{0.16f, 0.075f, 0.05f}),
                        lime_c, {0.95f, 1.0f, 0.82f}, 1.0f, 0.94f, 0.88f, 0.0f, 0.30f, 0.60f,
                    });
                }
                // Glowing chartreuse side status panel square framed in obsidian on each side of fuselage
                for (float sz : {-1.0f, 1.0f}) {
                    opaque_solids_.push_back(SolidDraw{
                        &unit_box_,
                        make_euler_trs(Vec3f{rc.x + fdir * 0.08f, rc.y + 0.03f, rc.z + sz * 0.220f},
                                       Vec3f{0.0f, r_yaw, 0.0f}, Vec3f{0.21f, 0.21f, 0.028f}),
                        obs_c, lime_c, 1.0f, 0.80f, 0.0f, 0.0f, 0.45f, 0.0f,
                    });
                    opaque_solids_.push_back(SolidDraw{
                        &unit_box_,
                        make_euler_trs(Vec3f{rc.x + fdir * 0.08f, rc.y + 0.03f, rc.z + sz * 0.232f},
                                       Vec3f{0.0f, r_yaw, 0.0f}, Vec3f{0.155f, 0.155f, 0.024f}),
                        {0.46f, 0.88f, 0.09f}, lime_c, 1.0f, 0.88f, 0.62f, 0.0f, 0.30f, 0.38f,
                    });
                }
                // Angled rear dorsal, side, and belly stabilizer fins
                opaque_solids_.push_back(SolidDraw{
                    &unit_wedge_,
                    make_euler_trs(Vec3f{rc.x - fdir * 0.40f, rc.y + 0.30f, rc.z},
                                   Vec3f{0.0f, r_yaw, 0.0f}, Vec3f{0.34f, 0.30f, 0.07f}),
                    obs_c, lime_c, 1.0f, 0.82f, 0.0f,
                });
                opaque_solids_.push_back(SolidDraw{
                    &unit_wedge_,
                    make_euler_trs(Vec3f{rc.x - fdir * 0.40f, rc.y - 0.24f, rc.z},
                                   Vec3f{kPi, r_yaw, 0.0f}, Vec3f{0.26f, 0.18f, 0.06f}),
                    obs_c, lime_c, 1.0f, 0.82f, 0.0f,
                });
                for (float fz : {-1.0f, 1.0f}) {
                    opaque_solids_.push_back(SolidDraw{
                        &chamfer_box_,
                        make_euler_trs(Vec3f{rc.x - fdir * 0.36f, rc.y - 0.02f, rc.z + fz * 0.32f},
                                       Vec3f{0.0f, fz * fdir * -0.45f, 0.0f}, Vec3f{0.36f, 0.07f, 0.28f}),
                        obs_c, cream_c, 1.0f, 0.82f, 0.0f,
                    });
                }
                // Plasma thruster exhaust plume trailing out rear
                const float plume_l = (ridden ? 0.95f : 0.72f) + 0.18f * std::sin(anim_t * 40.0f);
                additive_solids_.push_back(SolidDraw{
                    &unit_taper_,
                    make_segment_mat(Vec3f{rc.x - fdir * 0.48f, rc.y, rc.z},
                                     Vec3f{rc.x - fdir * (0.48f + plume_l), rc.y, rc.z},
                                     ridden ? 0.28f : 0.22f, ridden ? 0.28f : 0.22f),
                    lime_c, amber_c, 0.84f, 1.0f, 1.32f,
                });
                additive_solids_.push_back(SolidDraw{
                    &unit_octa_,
                    make_trs(Vec3f{rc.x - fdir * 0.56f, rc.y, rc.z}, Vec3f{0.24f, 0.18f, 0.18f}),
                    amber_c, {1.0f, 1.0f, 1.0f}, 0.88f, 1.0f, 1.36f,
                });
            };

            auto draw_bowling_core = [&](Vec3f bp, uint8_t tier, float extra_glow) {
                const float t_norm = static_cast<float>(tier) / 7.0f;
                const float glow_b = 0.72f + 0.58f * t_norm + extra_glow;
                const float roll_z = -fdir * spin * 2.2f;
                opaque_solids_.push_back(SolidDraw{
                    &hex_shield_,
                    make_euler_trs(bp, Vec3f{0.0f, spin * 0.4f, roll_z}, Vec3f{0.44f, 0.44f, 0.44f}),
                    obs_c, lime_c, 1.0f, 0.90f, 0.14f + 0.22f * t_norm,
                });
                // Glowing chartreuse-lime circular seam rings
                const Mat4 g1 = make_euler_trs(Vec3f{}, Vec3f{0.0f, 0.0f, roll_z}, Vec3f{1.0f, 1.0f, 1.0f});
                const Mat4 g2 = make_euler_trs(Vec3f{}, Vec3f{kPi * 0.5f, 0.0f, roll_z}, Vec3f{1.0f, 1.0f, 1.0f});
                const Mat4 g3 = make_euler_trs(Vec3f{}, Vec3f{0.42f, kPi * 0.5f, roll_z}, Vec3f{1.0f, 1.0f, 1.0f});
                push_ring_3d(additive_lines_, bp,
                             Vec3f{g1.m[0], g1.m[1], g1.m[2]}, Vec3f{g1.m[4], g1.m[5], g1.m[6]},
                             0.46f, 20, lime_c[0], lime_c[1], lime_c[2], std::min(1.0f, 0.75f + 0.25f * t_norm));
                push_ring_3d(additive_lines_, bp,
                             Vec3f{g2.m[0], g2.m[1], g2.m[2]}, Vec3f{g2.m[4], g2.m[5], g2.m[6]},
                             0.46f, 20, lime_c[0], lime_c[1], lime_c[2], std::min(1.0f, 0.65f + 0.30f * t_norm));
                push_ring_3d(additive_lines_, bp,
                             Vec3f{g3.m[0], g3.m[1], g3.m[2]}, Vec3f{g3.m[4], g3.m[5], g3.m[6]},
                             0.46f, 18, tier >= 4u ? amber_c[0] : lime_c[0],
                             tier >= 4u ? amber_c[1] : lime_c[1],
                             tier >= 4u ? amber_c[2] : lime_c[2], std::min(1.0f, 0.65f + 0.35f * t_norm));
                // Glowing recessed thumb/core spot
                additive_solids_.push_back(SolidDraw{
                    &unit_sphere_,
                    make_trs(Vec3f{bp.x, bp.y, bp.z + 0.38f}, Vec3f{0.11f, 0.11f, 0.08f}),
                    (tier >= 5u) ? amber_c : lime_c, {1.0f, 1.0f, 1.0f}, 0.85f, 1.0f, glow_b,
                });
            };

            auto draw_slingshot_pellet = [&](Vec3f sp, float scl) {
                opaque_solids_.push_back(SolidDraw{
                    &unit_octa_,
                    make_euler_trs(sp, Vec3f{spin * 1.4f, spin * 1.8f, 0.0f}, Vec3f{0.15f * scl, 0.15f * scl, 0.15f * scl}),
                    {0.62f, 0.96f, 0.14f}, lime_c, 1.0f, 0.92f, 0.80f, 0.0f, 0.45f, 0.55f,
                });
                alpha_solids_.push_back(SolidDraw{
                    &unit_octa_,
                    make_euler_trs(sp, Vec3f{-spin * 1.1f, spin * 1.2f, 0.0f}, Vec3f{0.26f * scl, 0.22f * scl, 0.22f * scl}),
                    {0.44f, 0.86f, 0.09f}, lime_c, 0.58f, 0.88f, 0.45f, 0.0f, 0.40f, 0.35f,
                });
                push_line(additive_lines_, sub(sp, scale_v(dir, 0.42f * scl)), add(sp, scale_v(dir, 0.22f * scl)),
                          lime_c[0], lime_c[1], lime_c[2], 0.90f);
            };

            if (proj.move_id == sim::kProjMoveIdHoloTreeSeed) {
                const float pulse = 0.92f + 0.14f * std::sin(anim_t * 9.0f);
                opaque_solids_.push_back(SolidDraw{
                    &unit_octa_,
                    make_trs(Vec3f{pp.x, pp.y + 0.16f, 0.0f}, Vec3f{0.26f * pulse, 0.20f * pulse, 0.26f * pulse}),
                    amber_c, lime_c, 1.0f, 0.90f, 0.85f,
                });
                // Small holographic triangular sprout wedges fanning upward
                for (float side : {-1.0f, 1.0f}) {
                    opaque_solids_.push_back(SolidDraw{
                        &unit_wedge_,
                        make_euler_trs(Vec3f{pp.x + side * 0.14f, pp.y + 0.34f, 0.0f},
                                       Vec3f{0.0f, (side < 0.0f) ? kPi : 0.0f, -side * 0.35f},
                                       Vec3f{0.22f, 0.26f, 0.08f}),
                        lime_c, {0.95f, 1.0f, 0.82f}, 1.0f, 0.96f, 1.05f,
                    });
                }
                push_circle_xz(additive_lines_, pp.x, pp.y + 0.04f, 0.0f, 0.46f * pulse, 16,
                               lime_c[0], lime_c[1], lime_c[2], 0.90f);
            } else if (proj.move_id == sim::kProjMoveIdHoloTree ||
                       proj.move_id == sim::kProjMoveIdHoloTreeFall) {
                const bool falling = (proj.move_id == sim::kProjMoveIdHoloTreeFall);
                const bool chipped = (!falling && sim::proj_tree_is_chipped(proj));
                float tilt_z = 0.0f;
                if (falling) {
                    const float fall_u = std::clamp(
                        static_cast<float>(22u - std::min<uint16_t>(proj.lifetime_frames, 22u)) / 22.0f,
                        0.0f, 1.0f);
                    // Smooth ease-in gravity pivot 0 deg -> 88 deg forward in proj.facing direction around stump base
                    tilt_z = -fdir * (fall_u * fall_u) * (88.0f * kPi / 180.0f);
                }
                const float ct = std::cos(tilt_z), st = std::sin(tilt_z);
                auto emit_tree_part = [&](const Mesh* mesh, Vec3f loff, Vec3f lrot, Vec3f lscl,
                                          const std::array<float, 3>& col, const std::array<float, 3>& rim,
                                          float spec, float em, bool alpha = false) {
                    // Apply chip notch offset on upper tree above y=0.65 when chipped!
                    Vec3f off = loff;
                    Vec3f rot = lrot;
                    if (chipped && loff.y > 0.65f) {
                        off.x += fdir * 0.14f;
                        rot.z -= fdir * 0.12f;
                    }
                    // Pivot around stump base (pp.x, pp.y, 0) by tilt_z
                    const Vec3f piv{
                        pp.x + (off.x * ct - off.y * st),
                        pp.y + (off.x * st + off.y * ct),
                        pp.z + off.z,
                    };
                    rot.z += tilt_z;
                    auto& dst = alpha ? alpha_solids_ : opaque_solids_;
                    dst.push_back(SolidDraw{
                        mesh, make_euler_trs(piv, rot, lscl),
                        col, rim, alpha ? 0.94f : 1.0f, spec, em, 0.0f, 0.68f, em * 0.32f,
                    });
                };

                // Flared root stump + twisting multi-segment dark bark/obsidian trunk
                emit_tree_part(&unit_taper_, Vec3f{0.0f, 0.34f, 0.0f}, Vec3f{}, Vec3f{0.82f, 0.68f, 0.72f},
                               bark_c, amber_c, 0.65f, 0.0f);
                emit_tree_part(&unit_prism_, Vec3f{0.02f, 1.02f, 0.0f}, Vec3f{0.0f, 0.0f, -0.06f}, Vec3f{0.44f, 1.06f, 0.44f},
                               bark_c, amber_c, 0.70f, 0.0f);
                emit_tree_part(&unit_prism_, Vec3f{-0.02f, 2.08f, 0.0f}, Vec3f{0.0f, 0.25f, 0.06f}, Vec3f{0.34f, 1.40f, 0.36f},
                               bark_c, lime_c, 0.72f, 0.0f);
                // Glowing safety-amber energy crack veins flush on roots & trunk
                emit_tree_part(&chamfer_box_, Vec3f{0.04f, 0.50f, 0.17f}, Vec3f{0.0f, 0.0f, 0.18f}, Vec3f{0.07f, 0.60f, 0.08f},
                               amber_c, {1.0f, 0.82f, 0.34f}, 0.88f, chipped ? 0.88f : 0.62f);
                emit_tree_part(&chamfer_box_, Vec3f{-0.06f, 1.18f, 0.14f}, Vec3f{0.0f, 0.0f, -0.24f}, Vec3f{0.06f, 0.56f, 0.07f},
                               amber_c, {1.0f, 0.82f, 0.34f}, 0.88f, chipped ? 0.88f : 0.58f);
                if (chipped) {
                    // Bright wedge chip notch flash on trunk mid-section
                    emit_tree_part(&unit_wedge_, Vec3f{fdir * 0.22f, 0.68f, 0.0f},
                                   Vec3f{0.0f, 0.0f, 0.0f}, Vec3f{0.36f, 0.26f, 0.42f},
                                   amber_c, {1.0f, 0.94f, 0.68f}, 0.92f, 0.92f);
                }
                // Angled side branch struts
                emit_tree_part(&chamfer_box_, Vec3f{-0.48f, 1.88f, 0.0f}, Vec3f{0.0f, 0.0f, 0.78f}, Vec3f{0.18f, 0.82f, 0.22f},
                               bark_c, lime_c, 0.72f, 0.0f);
                emit_tree_part(&chamfer_box_, Vec3f{0.46f, 1.98f, 0.0f}, Vec3f{0.0f, 0.0f, -0.74f}, Vec3f{0.18f, 0.78f, 0.22f},
                               bark_c, lime_c, 0.72f, 0.0f);
                // 3 stacked angular faceted chartreuse-lime cyber-bonsai canopy tiers (crisp low-bloom facets!)
                const std::array<float, 3> leaf_base{0.38f, 0.76f, 0.08f};
                emit_tree_part(&faceted_armor_, Vec3f{-0.82f, 2.24f, 0.0f}, Vec3f{0.0f, 0.35f, 0.06f}, Vec3f{1.42f, 0.38f, 1.08f},
                               leaf_base, lime_c, 0.70f, 0.22f, true);
                emit_tree_part(&faceted_armor_, Vec3f{0.80f, 2.34f, 0.0f}, Vec3f{0.0f, -0.40f, -0.06f}, Vec3f{1.38f, 0.38f, 1.04f},
                               leaf_base, lime_c, 0.70f, 0.24f, true);
                emit_tree_part(&faceted_armor_, Vec3f{0.0f, 2.86f, 0.0f}, Vec3f{0.0f, 0.12f, 0.0f}, Vec3f{2.10f, 0.46f, 1.32f},
                               {0.44f, 0.84f, 0.10f}, lime_c, 0.74f, 0.28f, true);
                // Base hologram ring
                push_circle_xz(additive_lines_, pp.x, pp.y + 0.04f, 0.0f, falling ? 0.96f : 0.72f, 18,
                               chipped ? amber_c[0] : lime_c[0],
                               chipped ? amber_c[1] : lime_c[1],
                               chipped ? amber_c[2] : lime_c[2], 0.88f);
            } else if (proj.move_id == sim::kProjMoveIdDroneRocket) {
                draw_drone_rocket(pp, sim::proj_rocket_is_ridden(proj), 1.0f);
            } else if (proj.move_id == sim::kProjMoveIdBowlingCore) {
                draw_bowling_core(pp, sim::proj_bowling_charge_tier(proj), 0.0f);
            } else if (proj.move_id == sim::kProjMoveIdSlingshot) {
                draw_slingshot_pellet(pp, 1.0f);
            } else if (proj.move_id == sim::kProjMoveIdPocketShot) {
                const uint8_t pcls = sim::proj_pocket_class(proj);
                if (pcls == 5u) {
                    draw_drone_rocket(pp, false, 1.45f);
                } else if (pcls == 6u) {
                    draw_bowling_core(pp, 7u, 0.35f);
                } else if (pcls == 2u) {
                    opaque_solids_.push_back(SolidDraw{
                        &unit_taper_,
                        make_euler_trs(Vec3f{pp.x, pp.y + 0.08f, 0.0f}, Vec3f{0.0f, 0.0f, -fdir * 0.28f}, Vec3f{0.62f, 0.86f, 0.48f}),
                        amber_c, lime_c, 1.0f, 0.94f, 1.08f,
                    });
                } else if (pcls == 1u) {
                    additive_solids_.push_back(SolidDraw{
                        &unit_sphere_, make_trs(pp, Vec3f{0.42f, 0.34f, 0.34f}),
                        lime_c, {1.0f, 1.0f, 1.0f}, 0.82f, 1.0f, 1.32f,
                    });
                } else if (pcls == 7u) {
                    opaque_solids_.push_back(SolidDraw{
                        &chamfer_box_, make_euler_trs(pp, Vec3f{0.2f, 0.1f, spin * 1.9f}, Vec3f{0.68f, 0.14f, 0.14f}),
                        lime_c, amber_c, 1.0f, 0.96f, 1.15f,
                    });
                } else {
                    draw_slingshot_pellet(pp, 1.42f);
                }
                // Boosted glowing Pocket Vault chartreuse/amber aura ring around every PocketShot!
                push_circle_xy(additive_lines_, pp.x, pp.y, 0.10f, 0.56f, 6,
                               lime_c[0], lime_c[1], lime_c[2], 0.95f);
                push_circle_xy(additive_lines_, pp.x, pp.y, 0.12f, 0.68f, 4,
                               amber_c[0], amber_c[1], amber_c[2], 0.82f);
            }
        } else if (sim::is_fluxo_proj_sentinel(proj.move_id)) {
            if (proj.move_id == sim::kProjMoveIdHydroStream) {
                const bool charged = sim::proj_hydro_is_charged(proj);
                const float w_s = charged ? 1.50f : 1.00f;
                const Vec3f tail = sub(pp, scale_v(dir, charged ? 0.92f : 0.64f));
                const Vec3f tip = add(pp, scale_v(dir, charged ? 0.78f : 0.54f));
                opaque_solids_.push_back(SolidDraw{
                    &unit_taper_,
                    make_segment_mat(tail, tip, 0.16f * w_s, 0.16f * w_s),
                    {0.68f, 0.96f, 1.0f}, {1.0f, 1.0f, 1.0f}, 1.0f, 1.0f, 1.28f,
                });
                additive_solids_.push_back(SolidDraw{
                    &unit_taper_,
                    make_segment_mat(sub(tail, scale_v(dir, 0.18f)), add(tip, scale_v(dir, 0.14f)),
                                     0.26f * w_s, 0.26f * w_s),
                    {0.0f, 0.831f, 1.0f}, {0.72f, 0.98f, 1.0f}, 0.72f, 0.98f, 1.32f,
                });
                if (charged) {
                    push_ring_3d(additive_lines_, sub(pp, scale_v(dir, 0.28f)), perp, Vec3f{0.0f, 0.0f, 1.0f},
                                 0.44f, 16, 0.0f, 0.831f, 1.0f, 0.96f);
                    push_ring_3d(additive_lines_, sub(pp, scale_v(dir, 0.62f)), perp, Vec3f{0.0f, 0.0f, 1.0f},
                                 0.34f, 16, 0.72f, 0.98f, 1.0f, 0.90f);
                }
            } else if (proj.move_id == sim::kProjMoveIdBioDisc) {
                const float d_spin = spin * 2.8f;
                opaque_solids_.push_back(SolidDraw{
                    &unit_octa_,
                    make_euler_trs(pp, Vec3f{0.0f, 0.0f, d_spin}, Vec3f{0.22f, 0.22f, 0.10f}),
                    {0.72f, 1.0f, 0.88f}, {1.0f, 1.0f, 1.0f}, 1.0f, 1.0f, 1.30f,
                });
                for (int b = 0; b < 4; ++b) {
                    const float ba = d_spin + static_cast<float>(b) * (kPi * 0.5f);
                    const Vec3f bp{pp.x + std::cos(ba) * 0.34f, pp.y + std::sin(ba) * 0.34f, pp.z};
                    additive_solids_.push_back(SolidDraw{
                        &unit_wedge_,
                        make_euler_trs(bp, Vec3f{0.0f, 0.0f, ba - 0.35f}, Vec3f{0.34f, 0.16f, 0.06f}),
                        {0.063f, 0.92f, 0.58f}, {0.82f, 1.0f, 0.90f}, 0.88f, 0.98f, 1.24f,
                    });
                }
                push_circle_xy(additive_lines_, pp.x, pp.y, 0.10f, 0.46f, 18, 0.063f, 0.725f, 0.506f, 0.96f);
            } else if (proj.move_id == sim::kProjMoveIdSolarBurst) {
                const float pulse = 0.90f + 0.16f * std::sin(anim_t * 22.0f);
                opaque_solids_.push_back(SolidDraw{
                    &unit_octa_,
                    make_euler_trs(pp, Vec3f{spin * 1.2f, spin * 1.7f, 0.0f}, Vec3f{0.30f * pulse, 0.30f * pulse, 0.30f * pulse}),
                    {0.62f, 0.98f, 0.36f}, {1.0f, 0.96f, 0.62f}, 1.0f, 0.98f, 1.32f,
                });
                for (int s = 0; s < 4; ++s) {
                    const float sa = anim_t * 6.0f + static_cast<float>(s) * (kPi * 0.5f);
                    const Vec3f sp{pp.x + std::cos(sa) * 0.48f, pp.y + std::sin(sa) * 0.48f, std::sin(sa * 2.0f) * 0.18f};
                    additive_solids_.push_back(SolidDraw{
                        &unit_octa_,
                        make_euler_trs(sp, Vec3f{sa, 0.0f, sa}, Vec3f{0.12f, 0.18f, 0.12f}),
                        {1.0f, 0.86f, 0.24f}, {1.0f, 1.0f, 1.0f}, 0.88f, 1.0f, 1.28f,
                    });
                }
                push_circle_xy(additive_lines_, pp.x, pp.y, 0.12f, 0.52f * pulse, 6, 0.063f, 0.92f, 0.58f, 0.94f);
            } else if (proj.move_id == sim::kProjMoveIdPyroFlame) {
                const float life_t = std::clamp(1.0f - static_cast<float>(proj.lifetime_frames) / 18.0f, 0.0f, 1.0f);
                const float fs = 0.26f + life_t * 0.32f;
                const float flick = 0.88f + 0.18f * std::sin(anim_t * 44.0f + pp.x * 3.1f);
                opaque_solids_.push_back(SolidDraw{
                    &unit_taper_,
                    make_euler_trs(pp, Vec3f{spin * 1.4f, spin * 1.1f, flight_angle}, Vec3f{fs * flick, fs * 1.25f, fs}),
                    {1.0f, 0.72f, 0.18f}, {1.0f, 1.0f, 0.82f}, 1.0f, 0.98f, 1.32f,
                });
                additive_solids_.push_back(SolidDraw{
                    &unit_octa_,
                    make_euler_trs(pp, Vec3f{-spin * 1.6f, spin * 1.4f, flight_angle}, Vec3f{fs * 1.38f, fs * 1.15f, fs * 1.15f}),
                    {1.0f, 0.302f, 0.102f}, {1.0f, 0.86f, 0.36f}, 0.78f, 1.0f, 1.34f,
                });
            }
        } else if (proj.move_id == sim::kProjMoveIdUltimate) {
            switch (src_cid) {
                case sim::CharacterId::Blitz: {
                    // High-bloom vertical cyan orbital laser shaft
                    additive_solids_.push_back(SolidDraw{
                        &unit_box_,
                        make_trs(Vec3f{pp.x, pp.y + 6.0f, 0.0f}, Vec3f{1.44f, 14.0f, 1.0f}),
                        {0.133f, 0.827f, 0.933f}, {0.82f, 0.98f, 1.0f},
                        0.72f, 1.0f, 1.30f,
                    });
                    opaque_solids_.push_back(SolidDraw{
                        &unit_box_,
                        make_trs(Vec3f{pp.x, pp.y + 6.0f, 0.0f}, Vec3f{0.56f, 14.0f, 0.42f}),
                        {0.92f, 0.99f, 1.0f}, {1.0f, 1.0f, 1.0f},
                        1.0f, 1.0f, 1.40f,
                    });
                    push_circle_xz(additive_lines_, pp.x, pp.y, 0.0f, 1.10f, 20, 0.45f, 0.98f, 1.0f, 0.95f);
                    break;
                }
                case sim::CharacterId::Zephyr: {
                    // Oversized spinning golden-magenta bouncing mega-star (r ~ 1.15u)
                    const float sr = spin * 1.9f;
                    for (float off : {0.0f, kPi * 0.333f, kPi * 0.666f}) {
                        opaque_solids_.push_back(SolidDraw{
                            &unit_octa_,
                            make_euler_trs(pp, Vec3f{0.18f, 0.14f, sr + off}, Vec3f{2.10f, 0.42f, 0.38f}),
                            {1.0f, 0.80f, 0.18f}, {1.0f, 0.30f, 0.78f}, 1.0f, 0.96f, 1.05f,
                        });
                    }
                    additive_solids_.push_back(SolidDraw{
                        &unit_sphere_,
                        make_trs(pp, Vec3f{0.82f, 0.82f, 0.82f}),
                        {0.96f, 0.30f, 0.72f}, {1.0f, 0.96f, 0.72f}, 0.56f, 1.0f, 1.25f,
                    });
                    push_circle_xy(additive_lines_, pp.x, pp.y, 0.16f, 1.22f, 24, 1.0f, 0.84f, 0.24f, 0.94f);
                    break;
                }
                case sim::CharacterId::Titan: {
                    // Massive dual-sided erupting golden-amber ground shockwave
                    const float fdir_u = (proj.facing < 0) ? -1.0f : 1.0f;
                    opaque_solids_.push_back(SolidDraw{
                        &unit_taper_,
                        make_euler_trs(Vec3f{pp.x, pp.y + 0.55f, 0.0f}, Vec3f{0.0f, 0.0f, -fdir_u * 0.22f}, Vec3f{1.35f, 1.85f, 1.05f}),
                        {0.980f, 0.680f, 0.120f}, {1.0f, 0.95f, 0.62f}, 1.0f, 0.96f, 1.10f,
                    });
                    additive_solids_.push_back(SolidDraw{
                        &unit_octa_,
                        make_trs(Vec3f{pp.x - fdir_u * 0.35f, pp.y + 0.30f, 0.0f}, Vec3f{1.25f, 1.25f, 0.90f}),
                        {1.0f, 0.86f, 0.30f}, {1.0f, 1.0f, 1.0f}, 0.65f, 1.0f, 1.25f,
                    });
                    push_circle_xz(additive_lines_, pp.x, pp.y - 0.18f, 0.0f, 1.18f, 20, 1.0f, 0.82f, 0.24f, 0.92f);
                    break;
                }
                case sim::CharacterId::Quake: {
                    // Towering crystalline violet seismic spire
                    opaque_solids_.push_back(SolidDraw{
                        &unit_taper_,
                        make_trs(Vec3f{pp.x, pp.y + 1.25f, 0.0f}, Vec3f{1.15f, 4.20f, 1.05f}),
                        {0.659f, 0.333f, 0.969f}, {0.92f, 0.78f, 1.0f}, 1.0f, 0.94f, 0.98f,
                    });
                    additive_solids_.push_back(SolidDraw{
                        &unit_octa_,
                        make_trs(Vec3f{pp.x, pp.y + 1.65f, 0.0f}, Vec3f{0.85f, 2.35f, 0.85f}),
                        {0.86f, 0.60f, 1.0f}, {1.0f, 1.0f, 1.0f}, 0.60f, 1.0f, 1.20f,
                    });
                    push_circle_xz(additive_lines_, pp.x, pp.y - 0.55f, 0.0f, 1.20f, 16, 0.78f, 0.44f, 1.0f, 0.94f);
                    break;
                }
                case sim::CharacterId::Esper:
                default: {
                    // Angled glowing emerald astral comet
                    const Vec3f tail = sub(pp, scale_v(dir, 1.25f));
                    opaque_solids_.push_back(SolidDraw{
                        &unit_sphere_,
                        make_trs(pp, Vec3f{0.58f, 0.58f, 0.58f}),
                        {0.78f, 1.0f, 0.90f}, {1.0f, 1.0f, 1.0f}, 1.0f, 1.0f, 1.35f,
                    });
                    additive_solids_.push_back(SolidDraw{
                        &unit_taper_,
                        make_segment_mat(tail, add(pp, scale_v(dir, 0.55f)), 0.64f, 0.64f),
                        {0.133f, 0.898f, 0.545f}, {0.72f, 1.0f, 0.88f}, 0.76f, 1.0f, 1.25f,
                    });
                    push_circle_xy(additive_lines_, pp.x, pp.y, 0.16f, 0.78f, 18, 0.133f, 0.898f, 0.545f, 0.94f);
                    break;
                }
            }
        } else if (is_crescent) {
            // Zephyr ArcPlungeWave CrescentWave: razor-swept glowing magenta crescent blade skimming terrain
            const float fdir = (proj.facing < 0) ? -1.0f : 1.0f;
            opaque_solids_.push_back(SolidDraw{
                &unit_taper_,
                make_euler_trs(
                    Vec3f{pp.x, pp.y + 0.14f, 0.0f},
                    Vec3f{0.0f, 0.0f, -fdir * 0.48f},
                    Vec3f{0.34f, 0.88f, 0.22f}),
                {0.96f, 0.26f, 0.82f},
                {1.0f, 0.90f, 0.98f},
                1.0f, 0.96f, 0.95f,
            });
            additive_solids_.push_back(SolidDraw{
                &chamfer_box_,
                make_euler_trs(
                    Vec3f{pp.x - fdir * 0.14f, pp.y + 0.04f, 0.0f},
                    Vec3f{0.0f, 0.0f, -fdir * 0.30f},
                    Vec3f{0.58f, 0.28f, 0.18f}),
                {1.0f, 0.56f, 0.94f},
                {1.0f, 1.0f, 1.0f},
                0.76f, 1.0f, 1.0f,
            });
            push_circle_xy(additive_lines_, pp.x, pp.y + 0.08f, 0.06f, 0.48f, 14, 1.0f, 0.42f, 0.92f, 0.92f);
        } else if (is_seismic) {
            // Quake SeismicWave: jagged low-slung terrain-hugging energy/stone shockwave crest
            const float fdir = (proj.facing < 0) ? -1.0f : 1.0f;
            opaque_solids_.push_back(SolidDraw{
                &unit_taper_,
                make_euler_trs(
                    Vec3f{pp.x, pp.y + 0.06f, 0.0f},
                    Vec3f{0.0f, 0.0f, -fdir * 0.28f},
                    Vec3f{0.54f, 0.72f, 0.42f}),
                {p_col[0] * 0.65f + 0.14f, p_col[1] * 0.50f + 0.10f, p_col[2] * 0.40f + 0.08f},
                core_col,
                1.0f, 0.90f, 0.72f,
            });
            additive_solids_.push_back(SolidDraw{
                &chamfer_box_,
                make_euler_trs(
                    Vec3f{pp.x - fdir * 0.22f, pp.y - 0.14f, 0.0f},
                    Vec3f{0.0f, 0.0f, -fdir * 0.14f},
                    Vec3f{0.68f, 0.24f, 0.46f}),
                p_col,
                {1.0f, 0.92f, 0.72f},
                0.78f, 0.94f, 0.92f,
            });
            push_circle_xz(additive_lines_, pp.x, pp.y - 0.26f, 0.0f, 0.52f, 16,
                           p_col[0], p_col[1], p_col[2], 0.90f);
        } else {
            switch (pstyle) {
            case ProjectileVisualStyle::PlasmaDart: {
                // Striker: luminous white core inside translucent forward-aimed tapered plasma shell + rear wake ring
                const Vec3f tail = sub(pp, scale_v(dir, 0.36f));
                const Vec3f nose = add(pp, scale_v(dir, 0.42f));
                opaque_solids_.push_back(SolidDraw{
                    &unit_taper_,
                    make_segment_mat(sub(pp, scale_v(dir, 0.18f)), add(pp, scale_v(dir, 0.44f)), 0.11f, 0.11f),
                    core_col,
                    {1.0f, 1.0f, 1.0f},
                    1.0f,
                    0.96f,
                    1.0f,
                });
                alpha_solids_.push_back(SolidDraw{
                    &unit_taper_,
                    make_segment_mat(tail, nose, 0.23f, 0.23f),
                    p_col,
                    {1.0f, 1.0f, 1.0f},
                    0.68f,
                    0.92f,
                    0.85f,
                });
                push_ring_3d(additive_lines_, tail, perp, Vec3f{0.0f, 0.0f, 1.0f}, 0.26f, 16,
                             p_col[0], p_col[1], p_col[2], 0.88f);
                push_line(additive_lines_, sub(tail, scale_v(dir, 0.30f)), nose,
                          core_col[0], core_col[1], core_col[2], 0.92f);
                break;
            }
            case ProjectileVisualStyle::LaserLance: {
                // Blitz: blazing white laser filament inside translucent high-speed energy jacket + swept twin chevron fins
                opaque_solids_.push_back(SolidDraw{
                    &unit_box_,
                    make_euler_trs(pp, Vec3f{0.0f, 0.0f, flight_angle}, Vec3f{0.90f, 0.048f, 0.048f}),
                    core_col,
                    {1.0f, 1.0f, 1.0f},
                    1.0f,
                    1.0f,
                    1.0f,
                });
                alpha_solids_.push_back(SolidDraw{
                    &chamfer_box_,
                    make_euler_trs(pp, Vec3f{spin * 0.9f, 0.0f, flight_angle}, Vec3f{0.82f, 0.11f, 0.11f}),
                    p_col,
                    {1.0f, 1.0f, 1.0f},
                    0.65f,
                    0.96f,
                    0.90f,
                });
                for (float side : {-1.0f, 1.0f}) {
                    const Vec3f fin_p = add(sub(pp, scale_v(dir, 0.14f)), scale_v(perp, side * 0.13f));
                    opaque_solids_.push_back(SolidDraw{
                        &chamfer_box_,
                        make_euler_trs(fin_p, Vec3f{0.0f, 0.0f, flight_angle - side * 0.42f}, Vec3f{0.34f, 0.06f, 0.09f}),
                        p_col,
                        core_col,
                        1.0f,
                        0.90f,
                        0.85f,
                    });
                }
                push_line(additive_lines_, sub(pp, scale_v(dir, 0.62f)), add(pp, scale_v(dir, 0.56f)),
                          core_col[0], core_col[1], core_col[2], 0.95f);
                break;
            }
            case ProjectileVisualStyle::SeismicCore: {
                // Titan: dense tumbling faceted armored core + glowing inner orb + orbiting tilted gyro ring
                opaque_solids_.push_back(SolidDraw{
                    &faceted_armor_,
                    make_euler_trs(pp, Vec3f{spin * 0.75f, spin * 1.15f, flight_angle}, Vec3f{0.38f, 0.38f, 0.38f}),
                    {p_col[0] * 0.55f + 0.08f, p_col[1] * 0.55f + 0.08f, p_col[2] * 0.55f + 0.08f},
                    p_col,
                    1.0f,
                    0.85f,
                    0.55f,
                });
                additive_solids_.push_back(SolidDraw{
                    &unit_sphere_,
                    make_trs(pp, Vec3f{0.21f, 0.21f, 0.21f}),
                    core_col,
                    {1.0f, 1.0f, 1.0f},
                    0.88f,
                    0.92f,
                    1.0f,
                });
                const Mat4 gyro = make_euler_trs(Vec3f{}, Vec3f{0.55f, spin * 1.3f, flight_angle}, Vec3f{1.0f, 1.0f, 1.0f});
                push_ring_3d(additive_lines_, pp, Vec3f{gyro.m[0], gyro.m[1], gyro.m[2]},
                             Vec3f{gyro.m[4], gyro.m[5], gyro.m[6]}, 0.46f, 20,
                             p_col[0], p_col[1], p_col[2], 0.92f);
                break;
            }
            case ProjectileVisualStyle::VortexStar: {
                // Zephyr: twin crossed spinning star blades + luminous spherical core + outer halo
                const float star_rot = spin * 1.75f;
                for (float off : {0.0f, kPi * 0.5f}) {
                    opaque_solids_.push_back(SolidDraw{
                        &chamfer_box_,
                        make_euler_trs(pp, Vec3f{0.22f, 0.18f, star_rot + off}, Vec3f{0.58f, 0.11f, 0.12f}),
                        p_col,
                        core_col,
                        1.0f,
                        0.92f,
                        0.82f,
                    });
                }
                additive_solids_.push_back(SolidDraw{
                    &unit_sphere_,
                    make_trs(pp, Vec3f{0.15f, 0.15f, 0.15f}),
                    core_col,
                    {1.0f, 1.0f, 1.0f},
                    0.95f,
                    1.0f,
                    1.0f,
                });
                push_circle_xy(additive_lines_, pp.x, pp.y, 0.0f, 0.38f, 20, p_col[0], p_col[1], p_col[2], 0.88f);
                break;
            }
            case ProjectileVisualStyle::PsiOrb: {
                alpha_solids_.push_back(SolidDraw{
                    &hex_shield_,
                    make_euler_trs(pp, Vec3f{spin * 0.9f, spin * 1.3f, 0.0f}, Vec3f{0.34f, 0.34f, 0.34f}),
                    {0.133f, 0.898f, 0.545f}, {0.72f, 1.0f, 0.88f}, 0.72f, 0.96f, 1.08f,
                });
                opaque_solids_.push_back(SolidDraw{
                    &unit_sphere_,
                    make_trs(pp, Vec3f{0.16f, 0.16f, 0.16f}),
                    {0.82f, 1.0f, 0.92f}, {1.0f, 1.0f, 1.0f}, 1.0f, 1.0f, 1.25f,
                });
                push_circle_xy(additive_lines_, pp.x, pp.y, 0.0f, 0.42f, 18, 0.133f, 0.898f, 0.545f, 0.90f);
                break;
            }
            case ProjectileVisualStyle::ArchitectPellet: {
                opaque_solids_.push_back(SolidDraw{
                    &unit_octa_,
                    make_euler_trs(pp, Vec3f{spin * 1.4f, spin * 1.8f, 0.0f}, Vec3f{0.16f, 0.16f, 0.16f}),
                    {0.92f, 1.0f, 0.72f}, {1.0f, 1.0f, 1.0f}, 1.0f, 1.0f, 1.32f,
                });
                alpha_solids_.push_back(SolidDraw{
                    &unit_octa_,
                    make_euler_trs(pp, Vec3f{-spin * 1.1f, spin * 1.2f, 0.0f}, Vec3f{0.27f, 0.22f, 0.22f}),
                    {0.706f, 0.973f, 0.165f}, {1.0f, 1.0f, 1.0f}, 0.68f, 0.96f, 1.08f,
                });
                push_line(additive_lines_, sub(pp, scale_v(dir, 0.42f)), add(pp, scale_v(dir, 0.22f)),
                          0.706f, 0.973f, 0.165f, 0.92f);
                break;
            }
            case ProjectileVisualStyle::CyberCrystal:
            default: {
                // Vanguard: hot white crystal core inside translucent faceted outer crystal + dual orthogonal holo rings
                opaque_solids_.push_back(SolidDraw{
                    &unit_octa_,
                    make_euler_trs(pp, Vec3f{-spin * 0.5f, spin * 0.8f, flight_angle}, Vec3f{0.17f, 0.13f, 0.13f}),
                    core_col,
                    {1.0f, 1.0f, 1.0f},
                    1.0f,
                    1.0f,
                    1.0f,
                });
                alpha_solids_.push_back(SolidDraw{
                    &unit_octa_,
                    make_euler_trs(pp, Vec3f{spin * 0.65f, spin * 1.05f, flight_angle}, Vec3f{0.35f, 0.25f, 0.25f}),
                    p_col,
                    {1.0f, 1.0f, 1.0f},
                    0.66f,
                    0.92f,
                    0.84f,
                });
                push_circle_xy(additive_lines_, pp.x, pp.y, 0.0f, 0.34f, 18, p_col[0], p_col[1], p_col[2], 0.88f);
                const Mat4 tilt = make_euler_trs(Vec3f{}, Vec3f{kPi * 0.38f, spin * 0.85f, flight_angle}, Vec3f{1.0f, 1.0f, 1.0f});
                push_ring_3d(additive_lines_, pp, Vec3f{tilt.m[0], tilt.m[1], tilt.m[2]},
                             Vec3f{tilt.m[4], tilt.m[5], tilt.m[6]}, 0.32f, 16,
                             core_col[0], core_col[1], core_col[2], 0.78f);
                break;
            }
            }
        }

        if (is_reflected) {
            // Hot electric-cyan/white outer flare shell on reflected projectiles
            additive_solids_.push_back(SolidDraw{
                &unit_octa_,
                make_euler_trs(pp, Vec3f{-spin * 1.4f, spin * 1.8f, flight_angle}, Vec3f{0.46f, 0.46f, 0.46f}),
                {0.45f, 0.96f, 1.0f},
                {1.0f, 1.0f, 1.0f},
                0.42f, 1.0f, 1.0f,
            });
            push_circle_xy(additive_lines_, pp.x, pp.y, 0.08f, 0.50f, 18, 0.65f, 0.98f, 1.0f, 0.96f);
        }

        if (overlays.show_hitboxes) {
            sim::HitboxDef phb{};
            if (sim::resolve_projectile_hitbox(proj, rules, phb)) {
                const float r = to_f(phb.radius);
                alpha_solids_.push_back(SolidDraw{
                    &unit_sphere_,
                    make_trs(sim_pp, Vec3f{r, r, r}),
                    {0.98f, 0.22f, 0.22f},
                    {1.0f, 0.85f, 0.85f},
                    0.32f,
                });
                push_circle_xy(overlay_lines_, sim_pp.x, sim_pp.y, 0.35f, r, 18, 0.98f, 0.25f, 0.25f, 0.98f);
            }
        }
    }

    // 5b. Active World Arena Items (Sculpted Brutalist Prism Meshes + Armed Rings + Drop Shadows)
    for (std::size_t s = 0u; s < sim::kMaxItems; ++s) {
        const sim::ItemState& it = state.items[s];
        const std::size_t kind_idx = static_cast<std::size_t>(it.kind);
        if (it.kind == sim::ItemKind::None ||
            it.phase == sim::ItemPhase::Inactive ||
            it.phase == sim::ItemPhase::Held ||
            kind_idx >= item_kits_.size()) {
            continue;
        }
        const Vec3f sim_ip{to_f(it.pos.x), to_f(it.pos.y), 0.0f};
        if (it.phase == sim::ItemPhase::Exploding) {
            if (overlays.show_hitboxes) {
                const float br = to_f(sim::item_blast_radius(it));
                if (br > 0.0f) {
                    push_circle_xy(overlay_lines_, sim_ip.x, sim_ip.y, 0.38f, br, 24, 1.0f, 0.35f, 0.14f, 0.98f);
                }
            }
            continue;
        }

        const sim::ItemState& prev_it = prev_state.items[s];
        Vec3f ip = sim_ip;
        if (prev_it.kind == it.kind &&
            prev_it.phase != sim::ItemPhase::Inactive &&
            prev_it.phase != sim::ItemPhase::Held) {
            const Vec3f prev_p{to_f(prev_it.pos.x), to_f(prev_it.pos.y), 0.0f};
            const Vec3f d = sub(sim_ip, prev_p);
            if (dot_v(d, d) < 9.0f) {
                ip = lerp_v(prev_p, sim_ip, interp_alpha);
            }
        }

        // Classic rapid despawn blink during final 2.5s on grounded items
        const bool despawn_blink_hide =
            (it.phase == sim::ItemPhase::Grounded) &&
            (it.timer > 0u && it.timer <= 150u) &&
            (((render_tick / 4u) & 1u) != 0u);

        const GpuItemKit& ik = item_kits_[kind_idx];
        const float spin_rad = static_cast<float>(it.spin_angle) * (kTwoPi / 65536.0f);
        const float phase_off = static_cast<float>(s) * 1.13f;

        // Grounded / Falling terrain drop shadow
        if (it.phase == sim::ItemPhase::Falling || it.phase == sim::ItemPhase::Grounded) {
            const float sh_r = (it.kind == sim::ItemKind::DataCrate) ? 0.46f : 0.32f;
            const FighterDropShadow ds = compute_fighter_drop_shadow(stage, ip.x, ip.y + 0.05f, sh_r, sh_r * 0.85f);
            if (ds.valid) {
                alpha_solids_.push_back(SolidDraw{
                    &unit_prism_,
                    make_euler_trs(
                        Vec3f{ds.world_x, ds.world_y + 0.015f, 0.0f},
                        Vec3f{0.0f, 0.0f, ds.slope_angle_rad},
                        Vec3f{ds.radius_x * 2.0f, 0.018f, ds.radius_z * 2.0f}),
                    {0.008f, 0.010f, 0.015f},
                    {0.008f, 0.010f, 0.015f},
                    ds.alpha * 0.88f,
                    0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                });
            }
        }

        if (!despawn_blink_hide) {
            Vec3f draw_p = ip;
            Vec3f rot_rad{0.0f, 0.0f, 0.0f};
            Vec3f scl{1.0f, 1.0f, 1.0f};
            float emi_pulse = 1.0f;
            std::array<float, 3> custom_emi = ik.emissive_rgb;
            const std::array<float, 3>* emi_ptr = nullptr;

            switch (it.kind) {
                case sim::ItemKind::DataCrate: {
                    if (it.phase == sim::ItemPhase::Thrown) {
                        draw_p.y += 0.35f;
                        rot_rad = Vec3f{0.18f, 0.32f, spin_rad};
                    } else {
                        rot_rad = Vec3f{0.0f, 0.24f, 0.0f};
                    }
                    if ((it.flags & sim::kItemFlagVolatileCrate) != 0u) {
                        const float vp = 0.5f + 0.5f * std::sin(anim_t * 10.0f + phase_off);
                        emi_pulse = 0.95f + 0.35f * vp;
                        custom_emi = {1.0f, 0.42f + 0.26f * (1.0f - vp), 0.10f};
                        emi_ptr = &custom_emi;
                    }
                    break;
                }
                case sim::ItemKind::PrismBlade: {
                    if (it.phase == sim::ItemPhase::Thrown) {
                        draw_p.y += 0.25f;
                        rot_rad = Vec3f{0.0f, 0.0f, spin_rad};
                    } else {
                        draw_p.y += 0.34f + 0.06f * std::sin(anim_t * 2.6f + phase_off);
                        rot_rad = Vec3f{0.0f, anim_t * 1.4f + phase_off, -0.58f};
                    }
                    break;
                }
                case sim::ItemKind::ArcBlaster: {
                    if (it.phase == sim::ItemPhase::Thrown) {
                        draw_p.y += 0.25f;
                        rot_rad = Vec3f{0.0f, 0.0f, spin_rad};
                    } else {
                        draw_p.y += 0.34f + 0.06f * std::sin(anim_t * 2.8f + phase_off);
                        rot_rad = Vec3f{0.0f, anim_t * 1.3f + phase_off, 0.16f};
                    }
                    break;
                }
                case sim::ItemKind::PulseMine: {
                    if (it.phase == sim::ItemPhase::Thrown) {
                        draw_p.y += 0.20f;
                        rot_rad = Vec3f{spin_rad * 0.5f, 0.0f, spin_rad};
                    } else if (it.phase == sim::ItemPhase::Armed) {
                        const bool live = sim::pulse_mine_is_live(it);
                        const float freq = live ? 16.0f : 7.0f;
                        const float p01 = 0.5f + 0.5f * std::sin(anim_t * freq + phase_off);
                        emi_pulse = live ? (0.85f + 0.55f * p01) : (0.65f + 0.35f * p01);
                        // Proximity sensor ground halo
                        const float ring_a = live ? (0.36f + 0.38f * p01) : 0.26f;
                        push_circle_xz(additive_lines_, ip.x, ip.y + 0.04f, 0.0f,
                                       to_f(sim::kPulseMineTriggerRadius), 24, 1.0f, live ? 0.16f : 0.58f, 0.20f, ring_a);
                        push_circle_xz(additive_lines_, ip.x, ip.y + 0.05f, 0.0f,
                                       0.38f + 0.16f * p01, 16, 1.0f, 0.28f, 0.30f, 0.85f);
                    } else {
                        rot_rad = Vec3f{0.0f, anim_t * 0.9f + phase_off, 0.0f};
                    }
                    break;
                }
                case sim::ItemKind::VoidBomb: {
                    if (it.phase == sim::ItemPhase::Thrown) {
                        rot_rad = Vec3f{spin_rad * 0.4f, anim_t * 2.0f, spin_rad};
                    } else {
                        rot_rad = Vec3f{0.0f, anim_t * 1.1f + phase_off, 0.0f};
                    }
                    if (it.phase == sim::ItemPhase::Armed) {
                        const float fuse_u = 1.0f - std::clamp(static_cast<float>(it.timer) / 240.0f, 0.0f, 1.0f);
                        const float freq = 8.0f + 26.0f * fuse_u;
                        const float p01 = 0.5f + 0.5f * std::sin(anim_t * freq);
                        emi_pulse = 0.95f + 0.50f * fuse_u + 0.35f * p01;
                        custom_emi = {
                            1.0f,
                            std::min(1.0f, 0.44f + 0.48f * fuse_u * p01),
                            std::min(1.0f, 0.08f + 0.55f * fuse_u * p01),
                        };
                        emi_ptr = &custom_emi;
                        const float scale_b = 1.0f + 0.08f * fuse_u * p01;
                        scl = Vec3f{scale_b, scale_b, scale_b};
                        push_circle_xy(additive_lines_, ip.x, ip.y + 0.40f, 0.10f,
                                       0.55f + 0.25f * p01, 18, 1.0f, 0.52f, 0.14f, 0.65f + 0.30f * fuse_u);
                    }
                    break;
                }
                case sim::ItemKind::MendCore: {
                    draw_p.y += 0.08f + 0.07f * std::sin(anim_t * 3.0f + phase_off);
                    rot_rad = Vec3f{0.0f, anim_t * 1.5f + phase_off, 0.0f};
                    emi_pulse = 0.95f + 0.20f * std::sin(anim_t * 4.5f + phase_off);
                    push_circle_xz(additive_lines_, ip.x, ip.y + 0.04f, 0.0f,
                                   0.42f, 16, 0.14f, 1.0f, 0.56f, 0.48f);
                    break;
                }
                case sim::ItemKind::OverclockShard: {
                    draw_p.y += 0.12f + 0.08f * std::sin(anim_t * 3.8f + phase_off);
                    rot_rad = Vec3f{0.0f, anim_t * 2.4f + phase_off, 0.0f};
                    emi_pulse = 1.0f + 0.25f * std::sin(anim_t * 7.5f + phase_off);
                    push_circle_xz(additive_lines_, ip.x, ip.y + 0.04f, 0.0f,
                                   0.42f, 12, 1.0f, 0.85f, 0.14f, 0.55f);
                    break;
                }
                case sim::ItemKind::SingularityCore: {
                    if (it.phase == sim::ItemPhase::Armed) {
                        rot_rad = Vec3f{anim_t * 1.2f, anim_t * 4.2f, anim_t * 0.9f};
                        emi_pulse = 1.30f;
                        const Vec3f vc{ip.x, ip.y + 0.46f, 0.0f};
                        // 3 nested inward-contracting gravitational pull rings (r: kSingularityPullRadius -> 0.55)
                        const float pull_r_f = to_f(sim::kSingularityPullRadius);
                        for (int ring = 0; ring < 3; ++ring) {
                            const float cycle = std::fmod(anim_t * 1.45f + static_cast<float>(ring) / 3.0f, 1.0f);
                            const float rr = pull_r_f * (1.0f - cycle) + 0.55f * cycle;
                            const float ra = std::sin(cycle * kPi) * 0.82f;
                            const bool inner_cyan = (ring == 1);
                            push_circle_xy(
                                additive_lines_, vc.x, vc.y, 0.12f, rr, 28,
                                inner_cyan ? 0.36f : 0.72f,
                                inner_cyan ? 0.86f : 0.24f,
                                1.0f,
                                ra);
                        }
                        // Inner event-horizon gyro wireframe rings (keeps pitch-dark faceted obsidian core crisp!)
                        const Mat4 sg_r = make_euler_trs(Vec3f{}, Vec3f{0.65f, anim_t * 3.6f, -0.42f}, Vec3f{1.0f, 1.0f, 1.0f});
                        push_ring_3d(additive_lines_, vc,
                                     Vec3f{sg_r.m[0], sg_r.m[1], sg_r.m[2]},
                                     Vec3f{sg_r.m[4], sg_r.m[5], sg_r.m[6]},
                                     0.66f, 6, 0.42f, 0.92f, 1.0f, 0.92f);
                    } else if (it.phase == sim::ItemPhase::Thrown) {
                        rot_rad = Vec3f{spin_rad * 0.4f, anim_t * 2.8f, spin_rad};
                    } else {
                        draw_p.y += 0.10f + 0.07f * std::sin(anim_t * 2.8f + phase_off);
                        rot_rad = Vec3f{0.0f, anim_t * 1.7f + phase_off, 0.0f};
                    }
                    break;
                }
                case sim::ItemKind::None:
                default:
                    break;
            }

            push_item_kit(ik, make_euler_trs(draw_p, rot_rad, scl), 1.0f, emi_pulse, emi_ptr);
        }

        if (overlays.show_hitboxes) {
            if (it.phase == sim::ItemPhase::Thrown) {
                const float r = to_f(sim::item_thrown_hit_radius(it.kind));
                if (r > 0.0f) {
                    push_circle_xy(overlay_lines_, sim_ip.x, sim_ip.y, 0.38f, r, 18, 1.0f, 0.32f, 0.22f, 0.95f);
                }
            } else if (it.phase == sim::ItemPhase::Armed && it.kind == sim::ItemKind::PulseMine) {
                push_circle_xy(overlay_lines_, sim_ip.x, sim_ip.y, 0.38f,
                               to_f(sim::kPulseMineTriggerRadius), 20, 1.0f, 0.20f, 0.30f, 0.95f);
            } else if (it.phase == sim::ItemPhase::Armed && it.kind == sim::ItemKind::SingularityCore) {
                push_circle_xy(overlay_lines_, sim_ip.x, sim_ip.y, 0.38f,
                               to_f(sim::kSingularityPullRadius), 28, 0.72f, 0.28f, 1.0f, 0.85f);
            }
        }
    }

    // 6. Client-Only VFX (Particles, Expanding 3D Shockwave Rings, KO Flares, Active Attack Limb Trails)
    if (vfx != nullptr) {
        // 6a. Particles (understated bevel dust puffs + luminous elongated impact sparks)
        for (const VfxParticle& p : vfx->particles()) {
            if (!p.active || p.lifetime <= 0.0001f) {
                continue;
            }
            const float u = std::clamp(p.age / p.lifetime, 0.0f, 1.0f);
            const float fade = (1.0f - u) * (1.0f - u);
            if (p.additive) {
                const float spd = len_v(p.vel);
                if (p.streak && spd > 0.18f) {
                    const float streak_len = std::clamp(spd * 0.042f, 0.12f, 0.72f) * (0.35f + 0.65f * (1.0f - u));
                    const Vec3f dir = scale_v(p.vel, 1.0f / spd);
                    const Vec3f tail = sub(p.pos, scale_v(dir, streak_len));
                    const float r = std::max(0.018f, p.size * 0.36f * (0.4f + 0.6f * (1.0f - u)));
                    additive_solids_.push_back(SolidDraw{
                        &unit_octa_,
                        make_segment_mat(tail, p.pos, r, r),
                        p.color,
                        {1.0f, 1.0f, 1.0f},
                        fade * 0.92f,
                        0.85f,
                        1.0f,
                    });
                    push_line(additive_lines_, tail, p.pos, p.color[0], p.color[1], p.color[2], fade * 0.95f);
                } else {
                    const float s = std::max(0.02f, p.size * (0.45f + 0.55f * (1.0f - u)));
                    additive_solids_.push_back(SolidDraw{
                        &unit_octa_,
                        make_trs(p.pos, Vec3f{s, s, s}),
                        p.color,
                        {1.0f, 1.0f, 1.0f},
                        fade * 0.85f,
                        0.85f,
                        0.95f,
                    });
                }
            } else {
                const float s = std::max(0.02f, p.size * (0.85f + 0.60f * u));
                alpha_solids_.push_back(SolidDraw{
                    &chamfer_box_,
                    make_euler_trs(p.pos, Vec3f{u * 1.4f, u * 2.1f, 0.0f}, Vec3f{s, s * 0.75f, s}),
                    p.color,
                    theme.deck_trim,
                    fade * 0.48f,
                    0.35f,
                    0.06f,
                });
            }
        }

        // 6b. Expanding 3D Shockwave & Holo Rings
        for (const VfxRing& r : vfx->rings()) {
            if (!r.active || r.lifetime <= 0.0001f) {
                continue;
            }
            const float u = std::clamp(r.age / r.lifetime, 0.0f, 1.0f);
            const float ease = 1.0f - (1.0f - u) * (1.0f - u);
            const float rad = r.start_radius + (r.end_radius - r.start_radius) * ease;
            const float al = (1.0f - u) * (1.0f - u);
            Vec3f u_ax{}, v_ax{};
            build_orthonormal_basis(r.normal, u_ax, v_ax);
            auto& line_dst = r.additive ? additive_lines_ : opaque_lines_;
            push_ring_3d(line_dst, r.pos, u_ax, v_ax, rad, 24, r.color[0], r.color[1], r.color[2], al * 0.92f);
            push_ring_3d(line_dst, r.pos, u_ax, v_ax, rad * 0.90f, 24, r.color[0], r.color[1], r.color[2], al * 0.45f);

            if (r.additive && rad > 0.05f) {
                constexpr int kRingSegs = 20;
                const float r_in = rad * 0.84f;
                for (int s = 0; s < kRingSegs; ++s) {
                    const float a0 = (static_cast<float>(s) / static_cast<float>(kRingSegs)) * kTwoPi;
                    const float a1 = (static_cast<float>(s + 1) / static_cast<float>(kRingSegs)) * kTwoPi;
                    const Vec3f d0 = add(scale_v(u_ax, std::cos(a0)), scale_v(v_ax, std::sin(a0)));
                    const Vec3f d1 = add(scale_v(u_ax, std::cos(a1)), scale_v(v_ax, std::sin(a1)));
                    const Vec3f o0 = add(r.pos, scale_v(d0, rad));
                    const Vec3f o1 = add(r.pos, scale_v(d1, rad));
                    const Vec3f i0 = add(r.pos, scale_v(d0, r_in));
                    const Vec3f i1 = add(r.pos, scale_v(d1, r_in));
                    const LineVertex vo0{o0.x, o0.y, o0.z, r.color[0], r.color[1], r.color[2], al * 0.40f};
                    const LineVertex vo1{o1.x, o1.y, o1.z, r.color[0], r.color[1], r.color[2], al * 0.40f};
                    const LineVertex vi0{i0.x, i0.y, i0.z, r.color[0], r.color[1], r.color[2], 0.0f};
                    const LineVertex vi1{i1.x, i1.y, i1.z, r.color[0], r.color[1], r.color[2], 0.0f};
                    additive_tris_.push_back(vi0);
                    additive_tris_.push_back(vo0);
                    additive_tris_.push_back(vo1);
                    additive_tris_.push_back(vi0);
                    additive_tris_.push_back(vo1);
                    additive_tris_.push_back(vi1);
                }
            }
        }

        // 6c. Dramatic Multi-Beam KO Blast-Zone Explosions (Primary Spear + +-24deg Cross-Rays + Origin Starburst)
        for (const VfxKoFlare& kf : vfx->ko_flares()) {
            if (!kf.active || kf.lifetime <= 0.0001f) {
                continue;
            }
            const float u = std::clamp(kf.age / kf.lifetime, 0.0f, 1.0f);
            const float fade = std::pow(1.0f - u, 1.55f);
            const float punch = 0.45f + 0.55f * (1.0f - std::pow(1.0f - u, 3.0f));
            const float cur_len = kf.length * punch;
            const float cur_w = kf.width * (1.15f - 0.65f * u);
            const Vec3f d = norm_v(kf.dir);
            const Vec3f tan_v{-d.y, d.x, 0.0f};
            const std::array<float, 3> bright_col{
                std::min(1.0f, kf.color[0] * 0.65f + 0.35f),
                std::min(1.0f, kf.color[1] * 0.65f + 0.35f),
                std::min(1.0f, kf.color[2] * 0.65f + 0.35f),
            };

            auto emit_dir_beam = [&](Vec3f ray_dir, float ray_len, float half_w, float tip_w,
                                     float cr, float cg, float cb, float alpha_base) {
                const Vec3f rt{-ray_dir.y, ray_dir.x, 0.0f};
                const Vec3f ray_tip = add(kf.origin, scale_v(ray_dir, ray_len));
                const Vec3f b0 = add(kf.origin, scale_v(rt, -half_w));
                const Vec3f b1 = add(kf.origin, scale_v(rt, half_w));
                const Vec3f t0 = add(ray_tip, scale_v(rt, -tip_w));
                const Vec3f t1 = add(ray_tip, scale_v(rt, tip_w));
                const LineVertex vb0{b0.x, b0.y, b0.z, cr, cg, cb, alpha_base};
                const LineVertex vb1{b1.x, b1.y, b1.z, cr, cg, cb, alpha_base};
                const LineVertex vt0{t0.x, t0.y, t0.z, cr, cg, cb, 0.0f};
                const LineVertex vt1{t1.x, t1.y, t1.z, cr, cg, cb, 0.0f};
                additive_tris_.push_back(vb0);
                additive_tris_.push_back(vb1);
                additive_tris_.push_back(vt1);
                additive_tris_.push_back(vb0);
                additive_tris_.push_back(vt1);
                additive_tris_.push_back(vt0);
            };

            // Primary beam + white-gold inner core spear
            emit_dir_beam(d, cur_len, cur_w * 0.55f, cur_w * 0.14f, kf.color[0], kf.color[1], kf.color[2], fade * 0.74f);
            emit_dir_beam(d, cur_len, cur_w * 0.22f, cur_w * 0.04f, 1.0f, 0.98f, 0.92f, fade * 0.92f);
            push_line(additive_lines_, kf.origin, add(kf.origin, scale_v(d, cur_len)), 1.0f, 0.98f, 0.94f, fade * 0.95f);

            // Flanking angled cross-rays (+-24 degrees, 0.68x length, 0.44x width)
            constexpr float kCrossAngle = 0.41887902f;  // 24 degrees
            const float ca = std::cos(kCrossAngle);
            const float sa = std::sin(kCrossAngle);
            for (float sgn : {-1.0f, 1.0f}) {
                const Vec3f ray_d = norm_v(Vec3f{
                    d.x * ca - d.y * (sa * sgn),
                    d.x * (sa * sgn) + d.y * ca,
                    0.0f,
                });
                const float rlen = cur_len * 0.68f;
                const float rw = cur_w * 0.44f;
                emit_dir_beam(ray_d, rlen, rw * 0.55f, rw * 0.12f, bright_col[0], bright_col[1], bright_col[2], fade * 0.58f);
                emit_dir_beam(ray_d, rlen, rw * 0.20f, rw * 0.03f, 1.0f, 0.94f, 0.74f, fade * 0.80f);
                push_line(additive_lines_, kf.origin, add(kf.origin, scale_v(ray_d, rlen)), 1.0f, 0.95f, 0.78f, fade * 0.82f);
            }

            // Expanding 4-point radial diamond origin blast starburst corona
            auto emit_diamond = [&](float major_r, float minor_r, float cr, float cg, float cb, float al) {
                const LineVertex vc{kf.origin.x, kf.origin.y, kf.origin.z, cr, cg, cb, al};
                const Vec3f pts[4] = {
                    add(kf.origin, scale_v(d, major_r)),
                    add(kf.origin, scale_v(tan_v, minor_r)),
                    sub(kf.origin, scale_v(d, major_r * 0.55f)),
                    sub(kf.origin, scale_v(tan_v, minor_r)),
                };
                for (int q = 0; q < 4; ++q) {
                    const Vec3f& p0 = pts[q];
                    const Vec3f& p1 = pts[(q + 1) % 4];
                    additive_tris_.push_back(vc);
                    additive_tris_.push_back(LineVertex{p0.x, p0.y, p0.z, cr, cg, cb, 0.0f});
                    additive_tris_.push_back(LineVertex{p1.x, p1.y, p1.z, cr, cg, cb, 0.0f});
                }
            };
            const float corona_r = cur_w * (0.95f + 0.55f * u);
            emit_diamond(corona_r * 1.45f, corona_r * 1.15f, bright_col[0], bright_col[1], bright_col[2], fade * 0.68f);
            emit_diamond(corona_r * 0.85f, corona_r * 0.65f, 1.0f, 0.97f, 0.88f, fade * 0.92f);
        }

        // 6d. Sleek Tapered Active-Attack Limb Trails
        for (const VfxFighterTrail& tr : vfx->trails()) {
            if (tr.count < 2u || tr.max_age <= 0.0001f) {
                continue;
            }
            for (std::size_t k = 0; k + 1u < tr.count && k + 1u < VfxFighterTrail::kCapacity; ++k) {
                const VfxTrailPoint& pt0 = tr.points[k];
                const VfxTrailPoint& pt1 = tr.points[k + 1u];
                if (!pt0.active || !pt1.active) {
                    continue;
                }
                const float f0 = std::clamp(1.0f - pt0.age / tr.max_age, 0.0f, 1.0f);
                const float f1 = std::clamp(1.0f - pt1.age / tr.max_age, 0.0f, 1.0f);
                const Vec3f seg = sub(pt1.pos, pt0.pos);
                const float seg_len = std::hypot(seg.x, seg.y);
                const Vec3f perp = (seg_len > 1e-4f)
                    ? Vec3f{-seg.y / seg_len, seg.x / seg_len, 0.0f}
                    : Vec3f{0.0f, 1.0f, 0.0f};
                const float w0 = 0.02f + 0.13f * f0;
                const float w1 = 0.02f + 0.13f * f1;
                const Vec3f a0 = add(pt0.pos, scale_v(perp, w0));
                const Vec3f b0 = add(pt0.pos, scale_v(perp, -w0));
                const Vec3f a1 = add(pt1.pos, scale_v(perp, w1));
                const Vec3f b1 = add(pt1.pos, scale_v(perp, -w1));

                const float al0 = f0 * f0 * 0.50f;
                const float al1 = f1 * f1 * 0.50f;
                const LineVertex va0{a0.x, a0.y, a0.z, tr.color[0], tr.color[1], tr.color[2], al0};
                const LineVertex vb0{b0.x, b0.y, b0.z, tr.color[0], tr.color[1], tr.color[2], al0};
                const LineVertex va1{a1.x, a1.y, a1.z, tr.color[0], tr.color[1], tr.color[2], al1};
                const LineVertex vb1{b1.x, b1.y, b1.z, tr.color[0], tr.color[1], tr.color[2], al1};
                additive_tris_.push_back(va0);
                additive_tris_.push_back(vb0);
                additive_tris_.push_back(vb1);
                additive_tris_.push_back(va0);
                additive_tris_.push_back(vb1);
                additive_tris_.push_back(va1);

                push_line(
                    additive_lines_, pt0.pos, pt1.pos,
                    std::min(1.0f, tr.color[0] + 0.35f),
                    std::min(1.0f, tr.color[1] + 0.35f),
                    std::min(1.0f, tr.color[2] + 0.35f),
                    f1 * 0.85f);
            }
        }
    }

    const Mat4 vp = camera.view_proj(viewport_w, viewport_h);
    const Vec3f cam_pos = camera.eye();

    // Pass 0: Fullscreen procedural atmospheric sky gradient (works in both HDR bloom and direct backbuffer fallback)
    if (sky_prog_ != 0u && empty_vao_ != 0u) {
        glDisable(GL_DEPTH_TEST);
        glDepthMask(GL_FALSE);
        glDisable(GL_BLEND);
        gl::UseProgram(sky_prog_);
        gl::BindVertexArray(empty_vao_);
        if (u_sky_zenith_ >= 0) {
            gl::Uniform3f(u_sky_zenith_, theme.sky_zenith[0], theme.sky_zenith[1], theme.sky_zenith[2]);
        }
        if (u_sky_horizon_ >= 0) {
            gl::Uniform3f(u_sky_horizon_, theme.sky_horizon[0], theme.sky_horizon[1], theme.sky_horizon[2]);
        }
        if (u_sky_abyss_ >= 0) {
            gl::Uniform3f(u_sky_abyss_, theme.sky_abyss[0], theme.sky_abyss[1], theme.sky_abyss[2]);
        }
        if (u_sky_glow_ >= 0) {
            gl::Uniform3f(u_sky_glow_, theme.sky_glow[0], theme.sky_glow[1], theme.sky_glow[2]);
        }
        if (u_sky_glow_strength_ >= 0) {
            gl::Uniform1f(u_sky_glow_strength_, theme.sky_glow_strength);
        }
        glDrawArrays(GL_TRIANGLES, 0, 3);
        gl::BindVertexArray(0);
    }

    // Pass 1: Opaque 3D solids
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    draw_solid_list(opaque_solids_, vp, cam_pos, theme);

    // Pass 2: Depth-tested telemetry grid, stage rails, drop lines
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    flush_lines(opaque_lines_, vp);

    // Pass 3: Translucent 3D solids (platforms, drop shadows, geodesic shields, dust puffs, hitboxes, hurtboxes)
    draw_solid_list(alpha_solids_, vp, cam_pos, theme);

    // Pass 3b: Additive luminous VFX (sparks, shockwave halos, KO flares, shield bands, limb trails)
    if (!additive_solids_.empty() || !additive_tris_.empty() || !additive_lines_.empty()) {
        glBlendFunc(GL_SRC_ALPHA, GL_ONE);
        draw_solid_list(additive_solids_, vp, cam_pos, theme);
        flush_colored_tris(additive_tris_, vp);
        flush_lines(additive_lines_, vp);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    }

    // Pass 4: Always-on-top debug wireframes (hitboxes, hurtboxes, bones, ECB, vectors, blast zones)
    glDisable(GL_DEPTH_TEST);
    flush_lines(overlay_lines_, vp);

    // Pass 5: Resolve 4x MSAA MRT -> 2-pass Half-Res 9-Tap Gaussian Blur -> HDR Tone-Map Composite to Backbuffer 0
    if (use_bloom) {
        glDisable(GL_BLEND);
        glDisable(GL_DEPTH_TEST);
        glDepthMask(GL_FALSE);

        if (bloom_use_msaa_) {
            gl::BindFramebuffer(GL_READ_FRAMEBUFFER, msaa_fbo_);
            gl::BindFramebuffer(GL_DRAW_FRAMEBUFFER, resolve_fbo_);
            glReadBuffer(GL_COLOR_ATTACHMENT0);
            glDrawBuffer(GL_COLOR_ATTACHMENT0);
            gl::BlitFramebuffer(
                0, 0, fbo_w_, fbo_h_, 0, 0, fbo_w_, fbo_h_, GL_COLOR_BUFFER_BIT, GL_NEAREST);
            glReadBuffer(GL_COLOR_ATTACHMENT1);
            glDrawBuffer(GL_COLOR_ATTACHMENT1);
            gl::BlitFramebuffer(
                0, 0, fbo_w_, fbo_h_, 0, 0, fbo_w_, fbo_h_, GL_COLOR_BUFFER_BIT, GL_NEAREST);
            glReadBuffer(GL_COLOR_ATTACHMENT0);
            glDrawBuffer(GL_COLOR_ATTACHMENT0);
        }

        // 2 ping-pong separable Gaussian blur passes at half resolution
        gl::UseProgram(blur_prog_);
        gl::BindVertexArray(empty_vao_);
        glViewport(0, 0, half_w_, half_h_);
        gl::ActiveTexture(GL_TEXTURE0);
        if (u_blur_tex_ >= 0) {
            gl::Uniform1i(u_blur_tex_, 0);
        }
        const float inv_w = 1.0f / static_cast<float>(half_w_);
        const float inv_h = 1.0f / static_cast<float>(half_h_);
        uint32_t src_tex = scene_bright_tex_;
        for (int pass = 0; pass < 2; ++pass) {
            // Horizontal pass -> bloom_fbo_[0]
            gl::BindFramebuffer(GL_FRAMEBUFFER, bloom_fbo_[0]);
            glBindTexture(GL_TEXTURE_2D, src_tex);
            if (u_blur_texel_ >= 0) {
                gl::Uniform2f(u_blur_texel_, inv_w, 0.0f);
            }
            glDrawArrays(GL_TRIANGLES, 0, 3);

            // Vertical pass -> bloom_fbo_[1]
            gl::BindFramebuffer(GL_FRAMEBUFFER, bloom_fbo_[1]);
            glBindTexture(GL_TEXTURE_2D, bloom_tex_[0]);
            if (u_blur_texel_ >= 0) {
                gl::Uniform2f(u_blur_texel_, 0.0f, inv_h);
            }
            glDrawArrays(GL_TRIANGLES, 0, 3);

            src_tex = bloom_tex_[1];
        }

        // Composite HDR scene + blurred bloom onto default backbuffer 0 (before Dear ImGui HUD)
        gl::BindFramebuffer(GL_FRAMEBUFFER, 0);
        if (has_bars) {
            glViewport(0, 0, full_w, full_h);
            glClearColor(0.032f, 0.038f, 0.052f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);
        }
        glViewport(pv.x, pv.y, viewport_w, viewport_h);
        gl::UseProgram(composite_prog_);
        gl::ActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, scene_color_tex_);
        if (u_comp_scene_ >= 0) {
            gl::Uniform1i(u_comp_scene_, 0);
        }
        gl::ActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, bloom_tex_[1]);
        if (u_comp_bloom_ >= 0) {
            gl::Uniform1i(u_comp_bloom_, 1);
        }
        if (u_comp_strength_ >= 0) {
            gl::Uniform1f(u_comp_strength_, 0.56f);
        }
        glDrawArrays(GL_TRIANGLES, 0, 3);

        gl::ActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, 0);
        gl::ActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, 0);
        gl::BindVertexArray(0);
    } else if (has_bars) {
        glDisable(GL_SCISSOR_TEST);
    }

    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
    gl::UseProgram(0);
    if (!use_bound_fbo) {
        // Restore full backbuffer viewport so Dear ImGui renders cleanly across the entire window
        glViewport(0, 0, full_w, full_h);
    }
}

}  // namespace edgecase::app

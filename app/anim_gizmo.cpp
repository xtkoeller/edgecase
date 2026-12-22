#include "app/anim_gizmo.hpp"

#include "sim/anim.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace edgecase::app {

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kRadToDeg = 180.0f / kPi;

[[nodiscard]] float fixed_to_f(sim::Fixed32 v) noexcept {
    return static_cast<float>(v.raw) / static_cast<float>(sim::kOneRaw);
}

[[nodiscard]] sim::Fixed32 f_to_fixed_clamped(float v, float lo, float hi) noexcept {
    if (!std::isfinite(v)) {
        return sim::Fixed32::zero();
    }
    const float clamped = std::clamp(v, lo, hi);
    return sim::Fixed32::from_raw(
        static_cast<int32_t>(std::lround(clamped * static_cast<float>(sim::kOneRaw))));
}

[[nodiscard]] Vec3f fixed_vec_to_f3(sim::Vec3 v) noexcept {
    return Vec3f{fixed_to_f(v.x), fixed_to_f(v.y), fixed_to_f(v.z)};
}

[[nodiscard]] Vec3f add3(Vec3f a, Vec3f b) noexcept {
    return Vec3f{a.x + b.x, a.y + b.y, a.z + b.z};
}

[[nodiscard]] Vec3f sub3(Vec3f a, Vec3f b) noexcept {
    return Vec3f{a.x - b.x, a.y - b.y, a.z - b.z};
}

[[nodiscard]] Vec3f mul3(Vec3f a, float s) noexcept {
    return Vec3f{a.x * s, a.y * s, a.z * s};
}

[[nodiscard]] float dot3(Vec3f a, Vec3f b) noexcept {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

[[nodiscard]] Vec3f cross3(Vec3f a, Vec3f b) noexcept {
    return Vec3f{
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x,
    };
}

[[nodiscard]] float len3(Vec3f v) noexcept {
    return std::sqrt(dot3(v, v));
}

[[nodiscard]] Vec3f norm3(Vec3f v) noexcept {
    const float l = len3(v);
    if (l < 1e-6f || !std::isfinite(l)) {
        return Vec3f{0.0f, 0.0f, 0.0f};
    }
    return mul3(v, 1.0f / l);
}

[[nodiscard]] Vec3f mat3_col(const sim::Mat3x3& m, std::size_t col) noexcept {
    return norm3(Vec3f{
        fixed_to_f(m.m[0 * 3 + col]),
        fixed_to_f(m.m[1 * 3 + col]),
        fixed_to_f(m.m[2 * 3 + col]),
    });
}

[[nodiscard]] sim::Angle16 negate_angle(sim::Angle16 a) noexcept {
    return static_cast<sim::Angle16>(-static_cast<int32_t>(static_cast<int16_t>(a)));
}

// Closest distance between ray (ro + t*rd, t >= 0) and segment [a, b].
// Writes ray parameter t_ray and distance out_dist.
void ray_segment_closest(
    Vec3f ro,
    Vec3f rd,
    Vec3f a,
    Vec3f b,
    float& out_t_ray,
    float& out_dist) noexcept {
    const Vec3f u = rd;
    const Vec3f v = sub3(b, a);
    const Vec3f w = sub3(ro, a);

    const float aa = dot3(u, u);
    const float bb = dot3(v, v);
    const float ab = dot3(u, v);
    const float aw = dot3(u, w);
    const float bw = dot3(v, w);
    const float denom = aa * bb - ab * ab;

    float s = 0.0f;
    float t = 0.0f;

    if (bb < 1e-8f) {
        s = std::max(0.0f, -aw / std::max(aa, 1e-8f));
        t = 0.0f;
    } else if (std::fabs(denom) < 1e-7f) {
        // Parallel ray and segment: test endpoints.
        const float t0 = std::max(0.0f, dot3(sub3(a, ro), u));
        const float t1 = std::max(0.0f, dot3(sub3(b, ro), u));
        const float d0 = len3(sub3(add3(ro, mul3(u, t0)), a));
        const float d1 = len3(sub3(add3(ro, mul3(u, t1)), b));
        if (d0 <= d1) {
            out_t_ray = t0;
            out_dist = d0;
        } else {
            out_t_ray = t1;
            out_dist = d1;
        }
        return;
    } else {
        s = (ab * bw - bb * aw) / denom;
        t = (aa * bw - ab * aw) / denom;
        if (s < 0.0f) {
            s = 0.0f;
            t = std::clamp(bw / bb, 0.0f, 1.0f);
        } else if (t < 0.0f) {
            t = 0.0f;
            s = std::max(0.0f, -aw / std::max(aa, 1e-8f));
        } else if (t > 1.0f) {
            t = 1.0f;
            s = std::max(0.0f, (ab - aw) / std::max(aa, 1e-8f));
        }
    }

    const Vec3f p_ray = add3(ro, mul3(u, s));
    const Vec3f p_seg = add3(a, mul3(v, t));
    out_t_ray = s;
    out_dist = len3(sub3(p_ray, p_seg));
}

[[nodiscard]] bool intersect_ray_plane(
    Vec3f ro,
    Vec3f rd,
    Vec3f plane_p,
    Vec3f plane_n,
    float& out_t,
    Vec3f& out_hit) noexcept {
    const float denom = dot3(rd, plane_n);
    if (std::fabs(denom) < 1e-5f) {
        return false;
    }
    const float t = dot3(sub3(plane_p, ro), plane_n) / denom;
    if (!std::isfinite(t) || t < 0.0f) {
        return false;
    }
    out_t = t;
    out_hit = add3(ro, mul3(rd, t));
    return true;
}

// Tests ray against a 3D circle centered at `pivot` with unit normal `axis_n` and basis `u, v`.
// Handles both front-facing plane intersection and edge-on chord distance so rings stay pickable at any orbit angle.
[[nodiscard]] bool hit_test_ring(
    Vec3f ro,
    Vec3f rd,
    Vec3f pivot,
    Vec3f axis_n,
    Vec3f axis_u,
    Vec3f axis_v,
    float radius,
    float tube_tol,
    float& out_t) noexcept {
    float best_t = std::numeric_limits<float>::infinity();
    bool hit = false;

    const float ndot = std::fabs(dot3(rd, axis_n));
    if (ndot >= 0.14f) {
        float t = 0.0f;
        Vec3f p{};
        if (intersect_ray_plane(ro, rd, pivot, axis_n, t, p)) {
            const float radial_err = std::fabs(len3(sub3(p, pivot)) - radius);
            if (radial_err <= tube_tol) {
                best_t = t;
                hit = true;
            }
        }
    } else {
        // Grazing view of the ring: test 24 ring chords directly.
        constexpr int kSegs = 24;
        for (int i = 0; i < kSegs; ++i) {
            const float a0 = (2.0f * kPi * static_cast<float>(i)) / static_cast<float>(kSegs);
            const float a1 = (2.0f * kPi * static_cast<float>(i + 1)) / static_cast<float>(kSegs);
            const Vec3f p0 = add3(
                pivot,
                add3(mul3(axis_u, std::cos(a0) * radius), mul3(axis_v, std::sin(a0) * radius)));
            const Vec3f p1 = add3(
                pivot,
                add3(mul3(axis_u, std::cos(a1) * radius), mul3(axis_v, std::sin(a1) * radius)));
            float t_ray = 0.0f;
            float dist = 0.0f;
            ray_segment_closest(ro, rd, p0, p1, t_ray, dist);
            if (dist <= tube_tol && t_ray < best_t) {
                best_t = t_ray;
                hit = true;
            }
        }
    }

    if (hit) {
        out_t = best_t;
    }
    return hit;
}

void write_single_bone_key(
    sim::AnimKeyframe& kf,
    sim::BoneId bone,
    sim::Vec3 offset,
    sim::Angle16 rx,
    sim::Angle16 ry,
    sim::Angle16 rz) noexcept {
    const sim::Fixed32 min_off = sim::Fixed32::from_int(-2);
    const sim::Fixed32 max_off = sim::Fixed32::from_int(2);
    const sim::Vec3 clamped_off{
        sim::clamp(offset.x, min_off, max_off),
        sim::clamp(offset.y, min_off, max_off),
        sim::clamp(offset.z, min_off, max_off),
    };

    const std::size_t cnt = std::min<std::size_t>(kf.key_count, sim::kMaxKeysPerKeyframe);
    for (std::size_t i = 0; i < cnt; ++i) {
        if (kf.keys[i].bone == bone) {
            kf.keys[i] = sim::BoneKey{bone, clamped_off, rx, ry, rz};
            return;
        }
    }
    if (cnt < sim::kMaxKeysPerKeyframe) {
        kf.keys[cnt] = sim::BoneKey{bone, clamped_off, rx, ry, rz};
        kf.key_count = static_cast<uint8_t>(cnt + 1u);
    }
}

[[nodiscard]] bool is_bone_local_nonzero(const sim::BoneLocalPose& b) noexcept {
    return b.offset.x.raw != 0 || b.offset.y.raw != 0 || b.offset.z.raw != 0 ||
           b.rx != 0u || b.ry != 0u || b.rz != 0u;
}

}  // namespace

GizmoEulerAxes compute_gizmo_euler_axes(
    const sim::Mat3x3& parent_rot,
    sim::Angle16 local_ry,
    sim::Angle16 local_rz) noexcept {
    // Mat3x3::from_euler_xyz composes Rz * Ry * Rx:
    //   RotZ rotates in parent frame
    //   RotY rotates in parent * Rz(rz) frame
    //   RotX rotates in parent * Rz(rz) * Ry(ry) frame
    const sim::Mat3x3 m_y = sim::Mat3x3::mul(parent_rot, sim::Mat3x3::from_euler_xyz(0u, 0u, local_rz));
    const sim::Mat3x3 m_x = sim::Mat3x3::mul(m_y, sim::Mat3x3::from_euler_xyz(0u, local_ry, 0u));

    GizmoEulerAxes out{};
    out.z_axis = mat3_col(parent_rot, 2u);
    out.z_u = mat3_col(parent_rot, 0u);
    out.z_v = mat3_col(parent_rot, 1u);

    out.y_axis = mat3_col(m_y, 1u);
    out.y_u = mat3_col(m_y, 2u);
    out.y_v = mat3_col(m_y, 0u);

    out.x_axis = mat3_col(m_x, 0u);
    out.x_u = mat3_col(m_x, 1u);
    out.x_v = mat3_col(m_x, 2u);
    return out;
}

sim::Mat3x3 gizmo_parent_world_rot(
    const sim::SkeletonWorldPose& pose,
    sim::BoneId bone) noexcept {
    const std::size_t idx = static_cast<std::size_t>(bone);
    if (idx >= sim::kBoneCount) {
        return sim::Mat3x3::identity();
    }
    const int8_t parent_idx = sim::kBoneParents[idx];
    if (parent_idx < 0 || static_cast<std::size_t>(parent_idx) >= sim::kBoneCount) {
        return sim::Mat3x3::identity();
    }
    return pose.bones[static_cast<std::size_t>(parent_idx)].rot;
}

sim::BoneId mirror_bone_id(sim::BoneId bone) noexcept {
    switch (bone) {
        case sim::BoneId::ShoulderL: return sim::BoneId::ShoulderR;
        case sim::BoneId::ShoulderR: return sim::BoneId::ShoulderL;
        case sim::BoneId::ElbowL: return sim::BoneId::ElbowR;
        case sim::BoneId::ElbowR: return sim::BoneId::ElbowL;
        case sim::BoneId::HandL: return sim::BoneId::HandR;
        case sim::BoneId::HandR: return sim::BoneId::HandL;
        case sim::BoneId::HipL: return sim::BoneId::HipR;
        case sim::BoneId::HipR: return sim::BoneId::HipL;
        case sim::BoneId::KneeL: return sim::BoneId::KneeR;
        case sim::BoneId::KneeR: return sim::BoneId::KneeL;
        case sim::BoneId::FootL: return sim::BoneId::FootR;
        case sim::BoneId::FootR: return sim::BoneId::FootL;
        default: return bone;
    }
}

int pick_bone_from_ray(
    Vec3f ray_origin,
    Vec3f ray_dir,
    const sim::SkeletonWorldPose& pose) noexcept {
    const Vec3f rd = norm3(ray_dir);
    if (len3(rd) < 0.5f) {
        return -1;
    }

    int best_bone = -1;
    float best_score = std::numeric_limits<float>::infinity();

    // 1. Direct joint sphere tests (highest precision when clicking directly on joints).
    for (std::size_t i = 0; i < sim::kBoneCount; ++i) {
        const Vec3f p = fixed_vec_to_f3(pose.bones[i].pos);
        const Vec3f oc = sub3(p, ray_origin);
        const float proj = dot3(oc, rd);
        if (proj < 0.0f) {
            continue;
        }
        const Vec3f closest = add3(ray_origin, mul3(rd, proj));
        const float dist = len3(sub3(closest, p));

        float radius = 0.11f;
        if (i == static_cast<std::size_t>(sim::BoneId::Head)) {
            radius = 0.145f;
        } else if (i == static_cast<std::size_t>(sim::BoneId::Pelvis) ||
                   i == static_cast<std::size_t>(sim::BoneId::Chest)) {
            radius = 0.125f;
        } else if (i == static_cast<std::size_t>(sim::BoneId::Neck) ||
                   i == static_cast<std::size_t>(sim::BoneId::Spine) ||
                   i == static_cast<std::size_t>(sim::BoneId::Extra)) {
            radius = 0.085f;
        }

        if (dist <= radius) {
            const float half_chord = std::sqrt(std::max(0.0f, radius * radius - dist * dist));
            const float t_enter = std::max(0.0f, proj - half_chord);
            // Slightly prefer bones with smaller ray-to-center distance when overlapping at similar depth.
            const float score = t_enter + dist * 0.25f;
            if (score < best_score) {
                best_score = score;
                best_bone = static_cast<int>(i);
            }
        }
    }

    if (best_bone >= 0) {
        return best_bone;
    }

    // 2. Limb capsule fallback: clicking along an upper/lower limb selects its driving joint.
    struct LimbCapsule {
        sim::BoneId a;
        sim::BoneId b;
        sim::BoneId pick;
        float radius;
    };
    static constexpr std::array<LimbCapsule, 12> kCapsules = {{
        {sim::BoneId::Pelvis, sim::BoneId::Spine, sim::BoneId::Pelvis, 0.11f},
        {sim::BoneId::Spine, sim::BoneId::Chest, sim::BoneId::Spine, 0.12f},
        {sim::BoneId::Chest, sim::BoneId::Neck, sim::BoneId::Chest, 0.11f},
        {sim::BoneId::Neck, sim::BoneId::Head, sim::BoneId::Head, 0.12f},
        {sim::BoneId::ShoulderL, sim::BoneId::ElbowL, sim::BoneId::ShoulderL, 0.085f},
        {sim::BoneId::ElbowL, sim::BoneId::HandL, sim::BoneId::ElbowL, 0.08f},
        {sim::BoneId::ShoulderR, sim::BoneId::ElbowR, sim::BoneId::ShoulderR, 0.085f},
        {sim::BoneId::ElbowR, sim::BoneId::HandR, sim::BoneId::ElbowR, 0.08f},
        {sim::BoneId::HipL, sim::BoneId::KneeL, sim::BoneId::HipL, 0.095f},
        {sim::BoneId::KneeL, sim::BoneId::FootL, sim::BoneId::KneeL, 0.085f},
        {sim::BoneId::HipR, sim::BoneId::KneeR, sim::BoneId::HipR, 0.095f},
        {sim::BoneId::KneeR, sim::BoneId::FootR, sim::BoneId::KneeR, 0.085f},
    }};

    for (const LimbCapsule& cap : kCapsules) {
        const Vec3f pa = fixed_vec_to_f3(pose.bones[static_cast<std::size_t>(cap.a)].pos);
        const Vec3f pb = fixed_vec_to_f3(pose.bones[static_cast<std::size_t>(cap.b)].pos);
        float t_ray = 0.0f;
        float dist = 0.0f;
        ray_segment_closest(ray_origin, rd, pa, pb, t_ray, dist);
        if (dist <= cap.radius && t_ray < best_score) {
            best_score = t_ray;
            best_bone = static_cast<int>(cap.pick);
        }
    }

    return best_bone;
}

GizmoAxis pick_gizmo_axis(
    Vec3f ray_origin,
    Vec3f ray_dir,
    const sim::SkeletonWorldPose& pose,
    sim::BoneId selected_bone,
    float ring_radius,
    sim::Angle16 local_ry,
    sim::Angle16 local_rz) noexcept {
    const std::size_t idx = static_cast<std::size_t>(selected_bone);
    if (idx >= sim::kBoneCount) {
        return GizmoAxis::None;
    }
    const Vec3f rd = norm3(ray_dir);
    if (len3(rd) < 0.5f) {
        return GizmoAxis::None;
    }

    const Vec3f pivot = fixed_vec_to_f3(pose.bones[idx].pos);
    const sim::Mat3x3 parent_rot = gizmo_parent_world_rot(pose, selected_bone);
    const GizmoEulerAxes axes = compute_gizmo_euler_axes(parent_rot, local_ry, local_rz);

    GizmoAxis best_axis = GizmoAxis::None;
    float best_t = std::numeric_limits<float>::infinity();

    // 1. Translation arrows for Pelvis and Root only.
    if (selected_bone == sim::BoneId::Pelvis || selected_bone == sim::BoneId::Root) {
        const float arrow_start = 0.12f;
        const float arrow_end = std::max(0.62f, ring_radius + 0.22f);
        const float arrow_tol = 0.08f;

        float tx = 0.0f;
        float dx = 0.0f;
        ray_segment_closest(
            ray_origin, rd,
            add3(pivot, Vec3f{arrow_start, 0.0f, 0.0f}),
            add3(pivot, Vec3f{arrow_end, 0.0f, 0.0f}),
            tx, dx);
        if (dx <= arrow_tol && tx < best_t) {
            best_t = tx;
            best_axis = GizmoAxis::MoveX;
        }

        float ty = 0.0f;
        float dy = 0.0f;
        ray_segment_closest(
            ray_origin, rd,
            add3(pivot, Vec3f{0.0f, arrow_start, 0.0f}),
            add3(pivot, Vec3f{0.0f, arrow_end, 0.0f}),
            ty, dy);
        if (dy <= arrow_tol && ty < best_t) {
            best_t = ty;
            best_axis = GizmoAxis::MoveY;
        }
    }

    // 2. Three intrinsic Euler rotation rings matching Rz * Ry * Rx.
    const float ring_tol = 0.075f;
    float t_hit = 0.0f;
    if (hit_test_ring(ray_origin, rd, pivot, axes.x_axis, axes.x_u, axes.x_v, ring_radius, ring_tol, t_hit) && t_hit < best_t) {
        best_t = t_hit;
        best_axis = GizmoAxis::RotX;
    }
    if (hit_test_ring(ray_origin, rd, pivot, axes.y_axis, axes.y_u, axes.y_v, ring_radius, ring_tol, t_hit) && t_hit < best_t) {
        best_t = t_hit;
        best_axis = GizmoAxis::RotY;
    }
    if (hit_test_ring(ray_origin, rd, pivot, axes.z_axis, axes.z_u, axes.z_v, ring_radius, ring_tol, t_hit) && t_hit < best_t) {
        best_t = t_hit;
        best_axis = GizmoAxis::RotZ;
    }

    return best_axis;
}

float compute_gizmo_rotation_delta_deg(
    GizmoAxis axis,
    Vec3f pivot,
    const sim::Mat3x3& parent_rot,
    Vec3f start_ray_o,
    Vec3f start_ray_d,
    Vec3f curr_ray_o,
    Vec3f curr_ray_d,
    float mouse_dx,
    float mouse_dy,
    sim::Angle16 local_ry,
    sim::Angle16 local_rz) noexcept {
    const GizmoEulerAxes axes = compute_gizmo_euler_axes(parent_rot, local_ry, local_rz);
    Vec3f axis_vec{};
    switch (axis) {
        case GizmoAxis::RotX: axis_vec = axes.x_axis; break;
        case GizmoAxis::RotY: axis_vec = axes.y_axis; break;
        case GizmoAxis::RotZ: axis_vec = axes.z_axis; break;
        default: return 0.0f;
    }
    if (len3(axis_vec) < 0.5f) {
        return 0.0f;
    }

    const Vec3f sd = norm3(start_ray_d);
    const Vec3f cd = norm3(curr_ray_d);

    // Latch grazing-angle screen fallback at drag start (start_ray_d) so drag mode never snaps mid-stroke.
    if (std::fabs(dot3(sd, axis_vec)) < 0.22f) {
        const float screen_delta = (mouse_dx - mouse_dy) * 0.6f;
        if (!std::isfinite(screen_delta)) {
            return 0.0f;
        }
        return std::clamp(screen_delta, -180.0f, 180.0f);
    }

    float t0 = 0.0f;
    float t1 = 0.0f;
    Vec3f h0{};
    Vec3f h1{};
    if (!intersect_ray_plane(start_ray_o, sd, pivot, axis_vec, t0, h0) ||
        !intersect_ray_plane(curr_ray_o, cd, pivot, axis_vec, t1, h1)) {
        const float screen_delta = (mouse_dx - mouse_dy) * 0.6f;
        return std::isfinite(screen_delta) ? std::clamp(screen_delta, -180.0f, 180.0f) : 0.0f;
    }

    const Vec3f v0 = norm3(sub3(h0, pivot));
    const Vec3f v1 = norm3(sub3(h1, pivot));
    if (len3(v0) < 0.5f || len3(v1) < 0.5f) {
        return 0.0f;
    }

    const float sin_a = dot3(cross3(v0, v1), axis_vec);
    const float cos_a = std::clamp(dot3(v0, v1), -1.0f, 1.0f);
    const float deg = std::atan2(sin_a, cos_a) * kRadToDeg;
    if (!std::isfinite(deg)) {
        return 0.0f;
    }
    return std::clamp(deg, -180.0f, 180.0f);
}

sim::Vec3 compute_gizmo_move_delta(
    GizmoAxis axis,
    Vec3f pivot,
    Vec3f start_ray_o,
    Vec3f start_ray_d,
    Vec3f curr_ray_o,
    Vec3f curr_ray_d) noexcept {
    if (axis != GizmoAxis::MoveX && axis != GizmoAxis::MoveY) {
        return sim::Vec3::zero();
    }
    const Vec3f sd = norm3(start_ray_d);
    const Vec3f cd = norm3(curr_ray_d);

    // Choose the camera-facing plane containing the active translation axis so MoveY works in Front view too!
    Vec3f plane_n{0.0f, 0.0f, 1.0f};
    if (axis == GizmoAxis::MoveY) {
        const Vec3f horiz = norm3(Vec3f{sd.x, 0.0f, sd.z});
        if (len3(horiz) > 0.5f) {
            plane_n = horiz;
        }
    } else {
        const Vec3f yz = norm3(Vec3f{0.0f, sd.y, sd.z});
        if (len3(yz) > 0.5f) {
            plane_n = yz;
        }
    }

    if (std::fabs(dot3(sd, plane_n)) < 0.12f || std::fabs(dot3(cd, plane_n)) < 0.12f) {
        return sim::Vec3::zero();
    }

    float t0 = 0.0f;
    float t1 = 0.0f;
    Vec3f h0{};
    Vec3f h1{};
    if (!intersect_ray_plane(start_ray_o, sd, pivot, plane_n, t0, h0) ||
        !intersect_ray_plane(curr_ray_o, cd, pivot, plane_n, t1, h1)) {
        return sim::Vec3::zero();
    }

    if (axis == GizmoAxis::MoveX) {
        return sim::Vec3{f_to_fixed_clamped(h1.x - h0.x, -2.0f, 2.0f), sim::Fixed32::zero(), sim::Fixed32::zero()};
    }
    return sim::Vec3{sim::Fixed32::zero(), f_to_fixed_clamped(h1.y - h0.y, -2.0f, 2.0f), sim::Fixed32::zero()};
}

int find_or_insert_keyframe_at(sim::AnimClip& clip, uint16_t frame) noexcept {
    if (frame > 240u) {
        frame = 240u;
    }
    if (clip.keyframe_count == 0u) {
        sim::sanitize_anim_clip(clip);
    }

    for (std::size_t i = 0; i < static_cast<std::size_t>(clip.keyframe_count); ++i) {
        if (clip.keyframes[i].frame == frame) {
            return static_cast<int>(i);
        }
    }

    if (clip.keyframe_count >= static_cast<uint8_t>(sim::kMaxKeyframesPerClip)) {
        int nearest = 0;
        int best_diff = std::numeric_limits<int>::max();
        for (std::size_t i = 0; i < static_cast<std::size_t>(clip.keyframe_count); ++i) {
            const int d = std::abs(static_cast<int>(clip.keyframes[i].frame) - static_cast<int>(frame));
            if (d < best_diff) {
                best_diff = d;
                nearest = static_cast<int>(i);
            }
        }
        return nearest;
    }

    sim::AnimClip eval_src = clip;
    if (clip.keyframe_count > 0u && frame >= clip.keyframes[clip.keyframe_count - 1u].frame) {
        eval_src.loop = 0u;
    }
    const sim::SkeletonLocalPose sampled = sim::eval_anim_clip(eval_src, frame);

    sim::AnimKeyframe nk{};
    nk.frame = frame;
    nk.ease_out = sim::EaseCurve::linear();
    uint8_t kcnt = 0u;
    for (std::size_t b = 0; b < sim::kBoneCount && kcnt < sim::kMaxKeysPerKeyframe; ++b) {
        if (is_bone_local_nonzero(sampled.bones[b])) {
            nk.keys[kcnt++] = sim::BoneKey{
                static_cast<sim::BoneId>(b),
                sampled.bones[b].offset,
                sampled.bones[b].rx,
                sampled.bones[b].ry,
                sampled.bones[b].rz,
            };
        }
    }
    nk.key_count = kcnt;

    clip.keyframes[clip.keyframe_count++] = nk;
    sim::sanitize_anim_clip(clip);

    for (std::size_t i = 0; i < static_cast<std::size_t>(clip.keyframe_count); ++i) {
        if (clip.keyframes[i].frame == frame) {
            return static_cast<int>(i);
        }
    }
    return 0;
}

sim::BoneKey get_bone_in_keyframe(const sim::AnimKeyframe& kf, sim::BoneId bone) noexcept {
    const std::size_t cnt = std::min<std::size_t>(kf.key_count, sim::kMaxKeysPerKeyframe);
    for (std::size_t i = 0; i < cnt; ++i) {
        if (kf.keys[i].bone == bone) {
            return kf.keys[i];
        }
    }
    return sim::BoneKey{bone, sim::Vec3::zero(), 0u, 0u, 0u};
}

void set_bone_in_keyframe(
    sim::AnimKeyframe& kf,
    sim::BoneId bone,
    sim::Vec3 offset,
    sim::Angle16 rx,
    sim::Angle16 ry,
    sim::Angle16 rz,
    bool mirror_lr) noexcept {
    write_single_bone_key(kf, bone, offset, rx, ry, rz);
    if (mirror_lr) {
        const sim::BoneId partner = mirror_bone_id(bone);
        if (partner != bone) {
            const sim::Vec3 mirrored_off{offset.x, offset.y, -offset.z};
            write_single_bone_key(kf, partner, mirrored_off, negate_angle(rx), negate_angle(ry), rz);
        }
    }
}

void mirror_pose_lr(sim::AnimKeyframe& kf) noexcept {
    const std::size_t cnt = std::min<std::size_t>(kf.key_count, sim::kMaxKeysPerKeyframe);
    std::array<uint8_t, sim::kBoneCount> present{};
    std::array<sim::BoneKey, sim::kBoneCount> by_bone{};

    for (std::size_t i = 0; i < cnt; ++i) {
        const sim::BoneKey src = kf.keys[i];
        if (static_cast<std::size_t>(src.bone) >= sim::kBoneCount) {
            continue;
        }
        const sim::BoneId dst_bone = mirror_bone_id(src.bone);
        const std::size_t db = static_cast<std::size_t>(dst_bone);
        by_bone[db] = sim::BoneKey{
            dst_bone,
            sim::Vec3{src.offset.x, src.offset.y, -src.offset.z},
            negate_angle(src.rx),
            negate_angle(src.ry),
            src.rz,
        };
        present[db] = 1u;
    }

    uint8_t out_cnt = 0u;
    for (std::size_t b = 0; b < sim::kBoneCount; ++b) {
        if (present[b] != 0u) {
            kf.keys[out_cnt++] = by_bone[b];
        }
    }
    kf.key_count = out_cnt;
    for (std::size_t k = static_cast<std::size_t>(out_cnt); k < sim::kMaxKeysPerKeyframe; ++k) {
        kf.keys[k] = sim::BoneKey{};
    }
}

int delete_keyframe(sim::AnimClip& clip, int kf_idx) noexcept {
    if (clip.keyframe_count <= 1u) {
        return 0;
    }
    const int count = static_cast<int>(clip.keyframe_count);
    if (kf_idx < 0 || kf_idx >= count) {
        return std::clamp(kf_idx, 0, count - 1);
    }

    for (int i = kf_idx; i + 1 < count; ++i) {
        clip.keyframes[static_cast<std::size_t>(i)] = clip.keyframes[static_cast<std::size_t>(i + 1)];
    }
    clip.keyframe_count = static_cast<uint8_t>(count - 1);
    clip.keyframes[static_cast<std::size_t>(clip.keyframe_count)] = sim::AnimKeyframe{};
    sim::sanitize_anim_clip(clip);
    return std::clamp(kf_idx, 0, static_cast<int>(clip.keyframe_count) - 1);
}

int retime_keyframe(sim::AnimClip& clip, int kf_idx, uint16_t new_frame) noexcept {
    if (clip.keyframe_count == 0u) {
        sim::sanitize_anim_clip(clip);
        return 0;
    }
    const int count = static_cast<int>(clip.keyframe_count);
    if (kf_idx < 0 || kf_idx >= count) {
        return std::clamp(kf_idx, 0, count - 1);
    }
    if (new_frame > 240u) {
        new_frame = 240u;
    }

    clip.keyframes[static_cast<std::size_t>(kf_idx)].frame = new_frame;

    // Insertion-sort tracking the moved keyframe's exact final slot.
    int tracked = kf_idx;
    for (int i = 1; i < count; ++i) {
        const sim::AnimKeyframe cur = clip.keyframes[static_cast<std::size_t>(i)];
        const bool cur_is_tracked = (i == tracked);
        int j = i;
        while (j > 0 && clip.keyframes[static_cast<std::size_t>(j - 1)].frame > cur.frame) {
            clip.keyframes[static_cast<std::size_t>(j)] = clip.keyframes[static_cast<std::size_t>(j - 1)];
            if (!cur_is_tracked && (j - 1) == tracked) {
                tracked = j;
            }
            --j;
        }
        clip.keyframes[static_cast<std::size_t>(j)] = cur;
        if (cur_is_tracked) {
            tracked = j;
        }
    }

    sim::sanitize_anim_clip(clip);
    return std::clamp(tracked, 0, static_cast<int>(clip.keyframe_count) - 1);
}

void compute_onion_skin_poses(
    const sim::AnimClip& clip,
    uint16_t frame,
    const sim::FighterState& fighter,
    const sim::CharacterDef& def,
    bool& out_has_prev,
    sim::SkeletonWorldPose& out_prev,
    bool& out_has_next,
    sim::SkeletonWorldPose& out_next) noexcept {
    out_has_prev = false;
    out_has_next = false;

    if (clip.keyframe_count == 0u) {
        return;
    }

    int prev_idx = -1;
    int next_idx = -1;
    for (int i = 0; i < static_cast<int>(clip.keyframe_count); ++i) {
        const uint16_t kf_f = clip.keyframes[static_cast<std::size_t>(i)].frame;
        if (kf_f < frame) {
            prev_idx = i;
        } else if (kf_f > frame && next_idx < 0) {
            next_idx = i;
        }
    }

    const sim::Vec3 root_pos{fighter.pos.x, fighter.pos.y, sim::Fixed32::zero()};
    if (prev_idx >= 0) {
        sim::AnimClip non_loop = clip;
        non_loop.loop = 0u;
        const sim::SkeletonLocalPose local =
            sim::eval_anim_clip(non_loop, clip.keyframes[static_cast<std::size_t>(prev_idx)].frame);
        out_prev = sim::evaluate_skeleton(root_pos, fighter.facing, def.rest_offsets, local);
        out_has_prev = true;
    }
    if (next_idx >= 0) {
        sim::AnimClip non_loop = clip;
        non_loop.loop = 0u;
        const sim::SkeletonLocalPose local =
            sim::eval_anim_clip(non_loop, clip.keyframes[static_cast<std::size_t>(next_idx)].frame);
        out_next = sim::evaluate_skeleton(root_pos, fighter.facing, def.rest_offsets, local);
        out_has_next = true;
    }
}

void AnimUndoStack::push(const sim::AnimClip& clip, int selected_kf) {
    redo_.clear();
    if (undo_.size() >= kMaxDepth) {
        undo_.erase(undo_.begin());
    }
    undo_.push_back(Entry{clip, selected_kf});
}

bool AnimUndoStack::undo(sim::AnimClip& cur_clip, int& cur_selected_kf) {
    if (undo_.empty()) {
        return false;
    }
    if (redo_.size() >= kMaxDepth) {
        redo_.erase(redo_.begin());
    }
    redo_.push_back(Entry{cur_clip, cur_selected_kf});
    const Entry prev = undo_.back();
    undo_.pop_back();
    cur_clip = prev.clip;
    cur_selected_kf = prev.selected_kf;
    return true;
}

bool AnimUndoStack::redo(sim::AnimClip& cur_clip, int& cur_selected_kf) {
    if (redo_.empty()) {
        return false;
    }
    if (undo_.size() >= kMaxDepth) {
        undo_.erase(undo_.begin());
    }
    undo_.push_back(Entry{cur_clip, cur_selected_kf});
    const Entry next = redo_.back();
    redo_.pop_back();
    cur_clip = next.clip;
    cur_selected_kf = next.selected_kf;
    return true;
}

void AnimUndoStack::clear() noexcept {
    undo_.clear();
    redo_.clear();
}

}  // namespace edgecase::app

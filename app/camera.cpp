#include "app/camera.hpp"

#include <algorithm>
#include <cmath>

namespace edgecase::app {

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kFovYDeg = 38.0f;
constexpr float kFovYRad = kFovYDeg * (kPi / 180.0f);

[[nodiscard]] float fixed_to_float(sim::Fixed32 f) noexcept {
    return static_cast<float>(f.raw) / 65536.0f;
}

[[nodiscard]] Vec3f sub(Vec3f a, Vec3f b) noexcept {
    return Vec3f{a.x - b.x, a.y - b.y, a.z - b.z};
}

[[nodiscard]] Vec3f cross(Vec3f a, Vec3f b) noexcept {
    return Vec3f{
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x,
    };
}

[[nodiscard]] float dot(Vec3f a, Vec3f b) noexcept {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

[[nodiscard]] Vec3f normalize(Vec3f v) noexcept {
    const float len = std::sqrt(dot(v, v));
    if (len < 1e-6f) {
        return Vec3f{0.0f, 0.0f, -1.0f};
    }
    return Vec3f{v.x / len, v.y / len, v.z / len};
}

}  // namespace

Mat4 Mat4::mul(const Mat4& a, const Mat4& b) noexcept {
    Mat4 out{};
    for (int col = 0; col < 4; ++col) {
        for (int row = 0; row < 4; ++row) {
            float sum = 0.0f;
            for (int k = 0; k < 4; ++k) {
                sum += a.m[static_cast<std::size_t>(k * 4 + row)] *
                       b.m[static_cast<std::size_t>(col * 4 + k)];
            }
            out.m[static_cast<std::size_t>(col * 4 + row)] = sum;
        }
    }
    return out;
}

Mat4 Mat4::perspective(float fov_y_rad, float aspect, float near_z, float far_z) noexcept {
    const float safe_aspect = (aspect > 0.05f && std::isfinite(aspect)) ? aspect : (16.0f / 9.0f);
    const float f = 1.0f / std::tan(fov_y_rad * 0.5f);
    Mat4 out{};
    out.m.fill(0.0f);
    out.m[0] = f / safe_aspect;
    out.m[5] = f;
    out.m[10] = (far_z + near_z) / (near_z - far_z);
    out.m[11] = -1.0f;
    out.m[14] = (2.0f * far_z * near_z) / (near_z - far_z);
    return out;
}

Mat4 Mat4::look_at(Vec3f eye, Vec3f target, Vec3f up) noexcept {
    const Vec3f f = normalize(sub(target, eye));
    const Vec3f s = normalize(cross(f, up));
    const Vec3f u = cross(s, f);

    Mat4 out = Mat4::identity();
    out.m[0] = s.x;
    out.m[4] = s.y;
    out.m[8] = s.z;
    out.m[12] = -dot(s, eye);

    out.m[1] = u.x;
    out.m[5] = u.y;
    out.m[9] = u.z;
    out.m[13] = -dot(u, eye);

    out.m[2] = -f.x;
    out.m[6] = -f.y;
    out.m[10] = -f.z;
    out.m[14] = dot(f, eye);
    return out;
}

void ArenaCamera::update(const sim::GameState& state, const sim::StageDef& stage, float dt_sec) noexcept {
    if (cfg_.orbit_mode) {
        const float pitch = std::clamp(cfg_.orbit_pitch_rad, -1.25f, 1.25f);
        const float dist = std::clamp(cfg_.orbit_distance, 2.2f, 20.0f);
        const float yaw = cfg_.orbit_yaw_rad;
        const float cp = std::cos(pitch);
        target_ = cfg_.orbit_target;
        eye_ = Vec3f{
            target_.x + dist * cp * std::sin(yaw),
            target_.y + dist * std::sin(pitch),
            target_.z + dist * cp * std::cos(yaw),
        };
        initialized_ = true;
        return;
    }

    if (cfg_.manual_lock) {
        const float z = std::clamp(cfg_.manual_z, 8.0f, 60.0f);
        eye_ = Vec3f{cfg_.manual_x, cfg_.manual_y, z};
        target_ = Vec3f{cfg_.manual_x, cfg_.manual_y + cfg_.pitch_offset_y, 0.0f};
        initialized_ = true;
        return;
    }

    const float bound_min_x = fixed_to_float(stage.floor_x_min) - 8.0f;
    const float bound_max_x = fixed_to_float(stage.floor_x_max) + 8.0f;
    const float bound_min_y = fixed_to_float(stage.bottom_y) - 2.0f;
    const float bound_max_y = fixed_to_float(stage.blast_y_max) - 4.0f;

    float min_x = 1e9f;
    float max_x = -1e9f;
    float min_y = 1e9f;
    float max_y = -1e9f;
    int active_found = 0;

    for (std::size_t i = 0; i < sim::kMaxPlayers; ++i) {
        const sim::FighterState& f = state.fighters[i];
        if (f.active == 0u || f.action_state == sim::ActionState::Inactive) {
            continue;
        }
        const float fx = std::clamp(fixed_to_float(f.pos.x), bound_min_x, bound_max_x);
        const float fy = std::clamp(fixed_to_float(f.pos.y), bound_min_y, bound_max_y);
        min_x = std::min(min_x, fx - 1.0f);
        max_x = std::max(max_x, fx + 1.0f);
        min_y = std::min(min_y, fy);
        max_y = std::max(max_y, fy + 2.2f);
        ++active_found;
    }

    Vec3f desired_target{0.0f, 3.0f, 0.0f};
    Vec3f desired_eye{0.0f, 4.2f, 24.0f};

    if (active_found > 0) {
        const float cx = 0.5f * (min_x + max_x);
        const float cy = 0.5f * (min_y + max_y);
        const float span_x = (max_x - min_x) + 9.0f;
        const float span_y = (max_y - min_y) + 6.0f;

        const float half_tan = std::tan(kFovYRad * 0.5f);
        const float z_y = (span_y * 0.5f) / half_tan;
        const float z_x = (span_x * 0.5f) / (half_tan * (16.0f / 9.0f));
        const float desired_z = std::clamp(std::max(z_x, z_y), 14.0f, 44.0f);

        desired_target = Vec3f{cx, cy, 0.0f};
        desired_eye = Vec3f{cx, cy + 1.4f + (desired_z - 14.0f) * 0.06f, desired_z};
    }

    const float clamped_dt = std::clamp(dt_sec, 0.0f, 0.1f);
    if (!initialized_ || clamped_dt <= 0.0f) {
        eye_ = desired_eye;
        target_ = desired_target;
        initialized_ = true;
        return;
    }

    const float alpha = 1.0f - std::exp(-7.5f * clamped_dt);
    eye_.x += (desired_eye.x - eye_.x) * alpha;
    eye_.y += (desired_eye.y - eye_.y) * alpha;
    eye_.z += (desired_eye.z - eye_.z) * alpha;
    target_.x += (desired_target.x - target_.x) * alpha;
    target_.y += (desired_target.y - target_.y) * alpha;
    target_.z = 0.0f;
}

Mat4 ArenaCamera::view_matrix() const noexcept {
    return Mat4::look_at(eye_, target_, Vec3f{0.0f, 1.0f, 0.0f});
}

Mat4 ArenaCamera::proj_matrix(int viewport_w, int viewport_h) const noexcept {
    const float aspect = (viewport_w > 0 && viewport_h > 0)
                             ? (static_cast<float>(viewport_w) / static_cast<float>(viewport_h))
                             : (16.0f / 9.0f);
    return Mat4::perspective(kFovYRad, aspect, 0.5f, 220.0f);
}

Mat4 ArenaCamera::view_proj(int viewport_w, int viewport_h) const noexcept {
    return Mat4::mul(proj_matrix(viewport_w, viewport_h), view_matrix());
}

void ArenaCamera::screen_point_to_ray(
    float mouse_x, float mouse_y,
    int viewport_w, int viewport_h,
    Vec3f& out_origin, Vec3f& out_dir) const noexcept {
    out_origin = eye_;
    const Vec3f f = normalize(sub(target_, eye_));
    const Vec3f s = normalize(cross(f, Vec3f{0.0f, 1.0f, 0.0f}));
    const Vec3f u = cross(s, f);
    if (viewport_w <= 0 || viewport_h <= 0) {
        out_dir = f;
        return;
    }
    const float ndc_x = (2.0f * mouse_x / static_cast<float>(viewport_w)) - 1.0f;
    const float ndc_y = 1.0f - (2.0f * mouse_y / static_cast<float>(viewport_h));
    const float aspect = static_cast<float>(viewport_w) / static_cast<float>(viewport_h);
    const float tan_half = std::tan(kFovYRad * 0.5f);
    const float rx = ndc_x * aspect * tan_half;
    const float ry = ndc_y * tan_half;
    out_dir = normalize(Vec3f{
        f.x + s.x * rx + u.x * ry,
        f.y + s.y * rx + u.y * ry,
        f.z + s.z * rx + u.z * ry,
    });
}

bool ArenaCamera::world_to_screen(
    Vec3f world_p,
    int viewport_w, int viewport_h,
    float& out_sx, float& out_sy) const noexcept {
    out_sx = 0.0f;
    out_sy = 0.0f;
    if (viewport_w <= 0 || viewport_h <= 0) {
        return false;
    }
    const Mat4 vp = view_proj(viewport_w, viewport_h);
    const float cx = vp.m[0] * world_p.x + vp.m[4] * world_p.y + vp.m[8] * world_p.z + vp.m[12];
    const float cy = vp.m[1] * world_p.x + vp.m[5] * world_p.y + vp.m[9] * world_p.z + vp.m[13];
    const float cz = vp.m[2] * world_p.x + vp.m[6] * world_p.y + vp.m[10] * world_p.z + vp.m[14];
    const float cw = vp.m[3] * world_p.x + vp.m[7] * world_p.y + vp.m[11] * world_p.z + vp.m[15];
    if (!std::isfinite(cw) || cw <= 1e-5f) {
        return false;
    }
    const float ndc_x = cx / cw;
    const float ndc_y = cy / cw;
    const float ndc_z = cz / cw;
    out_sx = (ndc_x * 0.5f + 0.5f) * static_cast<float>(viewport_w);
    out_sy = (0.5f - ndc_y * 0.5f) * static_cast<float>(viewport_h);
    return (ndc_z >= -1.0f && ndc_z <= 1.0f);
}

}  // namespace edgecase::app

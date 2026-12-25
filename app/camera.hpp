#pragma once

#include "sim/rules.hpp"
#include "sim/stage.hpp"
#include "sim/state.hpp"

#include <array>

namespace edgecase::app {

struct Vec3f {
    float x{0.0f};
    float y{0.0f};
    float z{0.0f};
};

// Column-major 4x4 matrix matching OpenGL conventions (m[col * 4 + row]).
struct Mat4 {
    std::array<float, 16> m{
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f,
    };

    [[nodiscard]] static Mat4 identity() noexcept { return Mat4{}; }
    [[nodiscard]] static Mat4 mul(const Mat4& a, const Mat4& b) noexcept;
    [[nodiscard]] static Mat4 perspective(float fov_y_rad, float aspect, float near_z, float far_z) noexcept;
    [[nodiscard]] static Mat4 look_at(Vec3f eye, Vec3f target, Vec3f up) noexcept;
};

struct CameraConfig {
    bool manual_lock{false};
    float manual_x{0.0f};
    float manual_y{3.5f};
    float manual_z{24.0f};
    float pitch_offset_y{-0.8f};

    bool orbit_mode{false};
    Vec3f orbit_target{0.0f, 1.0f, 0.0f};
    float orbit_yaw_rad{0.32f};
    float orbit_pitch_rad{0.18f};
    float orbit_distance{5.6f};
};

struct CameraShakeImpulse {
    float trauma{0.0f};
    float dir_x{0.0f};
    float dir_y{0.0f};
};

[[nodiscard]] CameraShakeImpulse compute_combat_camera_shake(
    const sim::GameState& prev,
    const sim::GameState& curr,
    const sim::SimRules& rules) noexcept;

struct LethalZoomImpulse {
    bool triggered{false};
    Vec3f focus_point{};
    float strength{0.0f};
    uint8_t victim_slot{0u};
};

[[nodiscard]] LethalZoomImpulse compute_lethal_hit_impulse(
    const sim::GameState& prev,
    const sim::GameState& curr,
    const sim::SimRules& rules) noexcept;

class ArenaCamera {
public:
    void set_config(const CameraConfig& cfg) noexcept { cfg_ = cfg; }
    [[nodiscard]] const CameraConfig& config() const noexcept { return cfg_; }
    [[nodiscard]] CameraConfig& config() noexcept { return cfg_; }

    void update(const sim::GameState& state, const sim::StageDef& stage, float dt_sec) noexcept;
    void update_potg(
        const sim::GameState& state,
        const sim::StageDef& stage,
        uint8_t star_slot,
        bool in_slow_mo,
        float dt_sec) noexcept;

    void add_shake(float trauma, float dir_x = 0.0f, float dir_y = 0.0f) noexcept;
    void clear_shake() noexcept;
    [[nodiscard]] Vec3f shake_offset() const noexcept { return shake_offset_; }

    void trigger_lethal_zoom(Vec3f focus_point, float strength) noexcept;
    void clear_lethal_zoom() noexcept;
    [[nodiscard]] bool is_lethal_zoom_active() const noexcept { return zoom_timer_ > 1e-5f; }

    [[nodiscard]] Mat4 view_matrix() const noexcept;
    [[nodiscard]] Mat4 proj_matrix(int viewport_w, int viewport_h) const noexcept;
    [[nodiscard]] Mat4 view_proj(int viewport_w, int viewport_h) const noexcept;

    void screen_point_to_ray(
        float mouse_x, float mouse_y,
        int viewport_w, int viewport_h,
        Vec3f& out_origin, Vec3f& out_dir) const noexcept;

    [[nodiscard]] bool world_to_screen(
        Vec3f world_p,
        int viewport_w, int viewport_h,
        float& out_sx, float& out_sy) const noexcept;

    [[nodiscard]] Vec3f eye() const noexcept { return eye_; }
    [[nodiscard]] Vec3f target() const noexcept { return target_; }

private:
    void tick_shake(float clamped_dt, bool suppress) noexcept;

    CameraConfig cfg_{};
    Vec3f track_eye_{0.0f, 4.5f, 24.0f};
    Vec3f track_target_{0.0f, 3.0f, 0.0f};
    Vec3f eye_{0.0f, 4.5f, 24.0f};
    Vec3f target_{0.0f, 3.0f, 0.0f};
    bool initialized_{false};
    float shake_trauma_{0.0f};
    float shake_phase_{0.0f};
    float shake_dir_x_{0.0f};
    float shake_dir_y_{0.0f};
    Vec3f shake_offset_{0.0f, 0.0f, 0.0f};
    float zoom_timer_{0.0f};
    float zoom_duration_{0.30f};
    Vec3f zoom_focus_{0.0f, 0.0f, 0.0f};
    float zoom_strength_{0.0f};
    uint8_t prev_ko_delay_mask_{0u};
    float ko_hold_timer_{0.0f};
};

}  // namespace edgecase::app

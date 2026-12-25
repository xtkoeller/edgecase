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

CameraShakeImpulse compute_combat_camera_shake(
    const sim::GameState& prev,
    const sim::GameState& curr,
    const sim::SimRules& rules) noexcept {
    if (curr.stage.stage_id != prev.stage.stage_id || curr.frame == 0u || curr.frame < prev.frame) {
        return {};
    }

    const sim::StageDef& stage = rules.stage(static_cast<sim::StageId>(curr.stage.stage_id));
    const float bx0 = fixed_to_float(stage.blast_x_min);
    const float bx1 = fixed_to_float(stage.blast_x_max);
    const float by0 = fixed_to_float(stage.blast_y_min);
    const float by1 = fixed_to_float(stage.blast_y_max);

    CameraShakeImpulse best{};
    for (std::size_t i = 0u; i < sim::kMaxPlayers; ++i) {
        const sim::FighterState& pf = prev.fighters[i];
        const sim::FighterState& cf = curr.fighters[i];

        const bool ko_triggered =
            (pf.active != 0u && cf.active == 0u) ||
            (pf.active != 0u && cf.stocks < pf.stocks) ||
            (cf.action_state == sim::ActionState::KoDelay && pf.action_state != sim::ActionState::KoDelay) ||
            (cf.action_state == sim::ActionState::Respawn &&
             pf.action_state != sim::ActionState::Respawn &&
             pf.action_state != sim::ActionState::KoDelay);
        if (ko_triggered) {
            const sim::Vec2 ko_ref =
                (cf.active == 0u)
                    ? cf.pos
                    : sim::Vec2{
                          pf.pos.x + pf.vel.x + pf.knockback_vel.x,
                          pf.pos.y + pf.vel.y + pf.knockback_vel.y};
            const float rx = fixed_to_float(ko_ref.x);
            const float ry = fixed_to_float(ko_ref.y);
            const float d_left = rx - bx0;
            const float d_right = bx1 - rx;
            const float d_bot = ry - by0;
            const float d_top = by1 - ry;

            float dx = 0.0f;
            float dy = 0.0f;
            if (d_left <= d_right && d_left <= d_bot && d_left <= d_top) {
                dx = 1.0f;
            } else if (d_right <= d_bot && d_right <= d_top) {
                dx = -1.0f;
            } else if (d_bot <= d_top) {
                dy = 1.0f;
            } else {
                dy = -1.0f;
            }
            if (0.92f > best.trauma) {
                best = CameraShakeImpulse{0.92f, dx, dy};
            }
            continue;
        }

        if (cf.active == 0u || cf.action_state == sim::ActionState::Inactive) {
            continue;
        }

        if (cf.action_state == sim::ActionState::ShieldBreak && pf.action_state != sim::ActionState::ShieldBreak) {
            if (0.66f > best.trauma) {
                best = CameraShakeImpulse{0.66f, 0.0f, -0.5f};
            }
        }

        if (pf.active != 0u && cf.damage > pf.damage) {
            const float dmg_delta = fixed_to_float(cf.damage - pf.damage);
            const float kbx = fixed_to_float(cf.knockback_vel.x);
            const float kby = fixed_to_float(cf.knockback_vel.y);
            const float kb_mag = std::hypot(kbx, kby);
            if (dmg_delta >= 9.0f || kb_mag >= 0.70f) {
                const float trauma = std::clamp(0.26f + dmg_delta * 0.020f + kb_mag * 0.22f, 0.26f, 0.76f);
                const float dx = (kb_mag > 1e-4f) ? (kbx / kb_mag) : 0.0f;
                const float dy = (kb_mag > 1e-4f) ? (kby / kb_mag) : 0.0f;
                if (trauma > best.trauma) {
                    best = CameraShakeImpulse{trauma, dx, dy};
                }
            }
        }
    }

    // Pass 6.3 Item Explosion trauma impulses
    for (std::size_t s = 0u; s < sim::kMaxItems; ++s) {
        const sim::ItemState& ci = curr.items[s];
        const sim::ItemState& pi = prev.items[s];
        if (ci.kind == sim::ItemKind::None ||
            ci.phase != sim::ItemPhase::Exploding ||
            pi.phase == sim::ItemPhase::Exploding) {
            continue;
        }
        float trauma = 0.0f;
        if (ci.kind == sim::ItemKind::VoidBomb) {
            trauma = 0.85f;
        } else if (ci.kind == sim::ItemKind::PulseMine) {
            trauma = 0.68f;
        } else if (ci.kind == sim::ItemKind::SingularityCore) {
            trauma = 0.60f;
        } else if (ci.kind == sim::ItemKind::DataCrate) {
            trauma = ((ci.flags & sim::kItemFlagVolatileCrate) != 0u) ? 0.58f : 0.24f;
        }
        if (trauma > best.trauma) {
            best = CameraShakeImpulse{trauma, 0.0f, 0.85f};
        }
    }

    return best;
}

LethalZoomImpulse compute_lethal_hit_impulse(
    const sim::GameState& prev,
    const sim::GameState& curr,
    const sim::SimRules& rules) noexcept {
    if (curr.stage.stage_id != prev.stage.stage_id || curr.frame == 0u || curr.frame < prev.frame) {
        return {};
    }

    const sim::StageDef& stage = rules.stage(static_cast<sim::StageId>(curr.stage.stage_id));
    const float bx0 = fixed_to_float(stage.blast_x_min);
    const float bx1 = fixed_to_float(stage.blast_x_max);
    const float by0 = fixed_to_float(stage.blast_y_min);
    const float by1 = fixed_to_float(stage.blast_y_max);

    LethalZoomImpulse best{};
    float best_kb = 0.0f;

    for (std::size_t i = 0u; i < sim::kMaxPlayers; ++i) {
        const sim::FighterState& pf = prev.fighters[i];
        const sim::FighterState& cf = curr.fighters[i];
        if (pf.active == 0u || cf.active == 0u || cf.action_state == sim::ActionState::Inactive) {
            continue;
        }

        // Exact fresh-hit victim gate matching sim/combat.cpp:620-639:
        // excludes melee attackers in hitlag, shield blocks, armor pokes (hitstun_frames == 0),
        // and subsequent flight frames where damage/hitstun did not freshly spike.
        const bool is_hit_state =
            (cf.action_state == sim::ActionState::Hitlag || cf.action_state == sim::ActionState::Hitstun);
        const bool fresh_hit =
            is_hit_state &&
            (cf.hitstun_frames > 0u) &&
            (cf.damage > pf.damage ||
             (cf.hitstun_frames > pf.hitstun_frames && cf.hitlag_frames > pf.hitlag_frames));
        if (!fresh_hit) {
            continue;
        }

        const float kbx = fixed_to_float(cf.knockback_vel.x);
        const float kby = fixed_to_float(cf.knockback_vel.y);
        const float kb_speed = std::hypot(kbx, kby);
        const float px = fixed_to_float(cf.pos.x);
        const float py = fixed_to_float(cf.pos.y);

        const float proj_x = px + kbx * 24.0f;
        const float proj_y = py + kby * 24.0f;
        const bool crosses_blast =
            (proj_x <= bx0 || proj_x >= bx1 || proj_y <= by0 || proj_y >= by1);

        float strength = 0.0f;
        if (cf.stocks == 1u && kb_speed >= 0.80f && crosses_blast) {
            strength = 1.0f;
        } else if (kb_speed >= 1.10f) {
            strength = std::clamp((kb_speed - 0.90f) / 0.60f, 0.65f, 1.0f);
        }

        if (strength > 0.0f &&
            (!best.triggered || strength > best.strength ||
             (std::fabs(strength - best.strength) < 1e-5f && kb_speed > best_kb))) {
            best.triggered = true;
            best.focus_point = Vec3f{px, py + 0.95f, 0.0f};
            best.strength = strength;
            best.victim_slot = static_cast<uint8_t>(i);
            best_kb = kb_speed;
        }
    }
    return best;
}

void ArenaCamera::trigger_lethal_zoom(Vec3f focus_point, float strength) noexcept {
    if (cfg_.orbit_mode || cfg_.manual_lock) {
        return;
    }
    if (!std::isfinite(strength) || strength <= 0.0f ||
        !std::isfinite(focus_point.x) || !std::isfinite(focus_point.y) || !std::isfinite(focus_point.z)) {
        return;
    }
    zoom_duration_ = 0.30f;
    zoom_timer_ = zoom_duration_;
    zoom_focus_ = focus_point;
    zoom_strength_ = std::clamp(strength, 0.5f, 1.0f);
}

void ArenaCamera::clear_lethal_zoom() noexcept {
    zoom_timer_ = 0.0f;
    zoom_strength_ = 0.0f;
    if (initialized_ && !cfg_.orbit_mode && !cfg_.manual_lock) {
        eye_ = track_eye_;
        target_ = track_target_;
    }
}

void ArenaCamera::add_shake(float trauma, float dir_x, float dir_y) noexcept {
    if (!std::isfinite(trauma) || trauma <= 0.0f) {
        return;
    }
    const float t = std::clamp(trauma, 0.0f, 1.0f);
    shake_trauma_ = std::clamp(shake_trauma_ + t * 0.75f, t, 1.0f);
    if (std::isfinite(dir_x) && std::isfinite(dir_y)) {
        const float dlen = std::hypot(dir_x, dir_y);
        if (dlen > 1e-4f) {
            shake_dir_x_ = dir_x / dlen;
            shake_dir_y_ = dir_y / dlen;
        }
    }
}

void ArenaCamera::clear_shake() noexcept {
    shake_trauma_ = 0.0f;
    shake_phase_ = 0.0f;
    shake_dir_x_ = 0.0f;
    shake_dir_y_ = 0.0f;
    shake_offset_ = Vec3f{0.0f, 0.0f, 0.0f};
}

void ArenaCamera::tick_shake(float clamped_dt, bool suppress) noexcept {
    if (clamped_dt > 0.0f && shake_trauma_ > 0.0f) {
        shake_trauma_ = std::max(0.0f, shake_trauma_ - clamped_dt * 2.85f);
        shake_phase_ = std::fmod(shake_phase_ + clamped_dt * 64.0f, kPi * 200.0f);
    }
    if (suppress || shake_trauma_ <= 1e-5f) {
        if (shake_trauma_ <= 1e-5f) {
            shake_trauma_ = 0.0f;
        }
        shake_offset_ = Vec3f{0.0f, 0.0f, 0.0f};
        return;
    }
    const float amp = shake_trauma_ * shake_trauma_ * 0.62f;
    shake_offset_ = Vec3f{
        shake_dir_x_ * amp * 0.55f + std::sin(shake_phase_) * amp * 0.65f,
        shake_dir_y_ * amp * 0.55f + std::cos(shake_phase_ * 1.43f) * amp * 0.55f,
        0.0f,
    };
}

void ArenaCamera::update(const sim::GameState& state, const sim::StageDef& stage, float dt_sec) noexcept {
    const float clamped_dt = (std::isfinite(dt_sec) && dt_sec > 0.0f) ? std::min(dt_sec, 0.1f) : 0.0f;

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
        track_eye_ = eye_;
        track_target_ = target_;
        zoom_timer_ = 0.0f;
        initialized_ = true;
        tick_shake(clamped_dt, true);
        return;
    }

    if (cfg_.manual_lock) {
        const float z = std::clamp(cfg_.manual_z, 8.0f, 60.0f);
        eye_ = Vec3f{cfg_.manual_x, cfg_.manual_y, z};
        target_ = Vec3f{cfg_.manual_x, cfg_.manual_y + cfg_.pitch_offset_y, 0.0f};
        track_eye_ = eye_;
        track_target_ = target_;
        zoom_timer_ = 0.0f;
        initialized_ = true;
        tick_shake(clamped_dt, true);
        return;
    }

    const float bound_min_x = fixed_to_float(stage.floor_x_min) - 13.0f;
    const float bound_max_x = fixed_to_float(stage.floor_x_max) + 13.0f;
    const float bound_min_y = fixed_to_float(stage.bottom_y) - 2.0f;
    const float bound_max_y = fixed_to_float(stage.blast_y_max) - 4.0f;

    uint8_t curr_ko_delay_mask = 0u;
    float min_x = 1e9f;
    float max_x = -1e9f;
    float min_y = 1e9f;
    float max_y = -1e9f;
    int active_found = 0;

    for (std::size_t i = 0; i < sim::kMaxPlayers; ++i) {
        const sim::FighterState& f = state.fighters[i];
        if (f.active != 0u && f.action_state == sim::ActionState::KoDelay) {
            curr_ko_delay_mask = static_cast<uint8_t>(curr_ko_delay_mask | (1u << i));
            continue;
        }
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

    const bool newly_ko = initialized_ && ((curr_ko_delay_mask & static_cast<uint8_t>(~prev_ko_delay_mask_)) != 0u);
    prev_ko_delay_mask_ = curr_ko_delay_mask;
    if (newly_ko) {
        ko_hold_timer_ = 0.35f;
    }
    const bool ko_hold_active = (ko_hold_timer_ > 0.0f);
    if (ko_hold_active && clamped_dt > 0.0f) {
        ko_hold_timer_ = std::max(0.0f, ko_hold_timer_ - clamped_dt);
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
        float desired_z = std::clamp(std::max(z_x, z_y), 14.0f, 52.0f);
        if (initialized_ && ko_hold_active) {
            desired_z = std::max(desired_z, track_eye_.z);
        }

        desired_target = Vec3f{cx, cy, 0.0f};
        desired_eye = Vec3f{cx, cy + 1.4f + (desired_z - 14.0f) * 0.06f, desired_z};
    }

    if (!initialized_ || clamped_dt <= 0.0f) {
        track_eye_ = desired_eye;
        track_target_ = desired_target;
        eye_ = track_eye_;
        target_ = track_target_;
        initialized_ = true;
        tick_shake(clamped_dt, false);
        return;
    }

    const bool widening = (desired_eye.z > track_eye_.z);
    const float alpha_z = widening
                              ? (1.0f - std::exp(-7.5f * clamped_dt))
                              : (1.0f - std::exp(-2.2f * clamped_dt));
    const float alpha_xy = widening
                               ? (1.0f - std::exp(-7.5f * clamped_dt))
                               : (1.0f - std::exp(-3.0f * clamped_dt));
    track_eye_.x += (desired_eye.x - track_eye_.x) * alpha_xy;
    track_eye_.y += (desired_eye.y - track_eye_.y) * alpha_xy;
    track_eye_.z += (desired_eye.z - track_eye_.z) * alpha_z;
    track_target_.x += (desired_target.x - track_target_.x) * alpha_xy;
    track_target_.y += (desired_target.y - track_target_.y) * alpha_xy;
    track_target_.z = 0.0f;

    eye_ = track_eye_;
    target_ = track_target_;

    if (zoom_timer_ > 0.0f) {
        zoom_timer_ = std::max(0.0f, zoom_timer_ - clamped_dt);
        if (zoom_timer_ > 1e-5f) {
            constexpr float kEaseInSec = 0.05f;
            const float elapsed = zoom_duration_ - zoom_timer_;
            float env = 0.0f;
            if (elapsed < kEaseInSec) {
                const float u = std::clamp(elapsed / kEaseInSec, 0.0f, 1.0f);
                env = u * (2.0f - u);
            } else {
                const float rem = std::max(0.01f, zoom_duration_ - kEaseInSec);
                const float u = std::clamp(zoom_timer_ / rem, 0.0f, 1.0f);
                env = u * u;
            }
            const float w = env * zoom_strength_;
            const float pull = 0.28f * w;
            target_.x += (zoom_focus_.x - target_.x) * pull;
            target_.y += (zoom_focus_.y - target_.y) * pull;
            eye_.x += (zoom_focus_.x - eye_.x) * pull;
            eye_.y += ((zoom_focus_.y + 0.6f) - eye_.y) * (0.22f * w);
            eye_.z = std::max(9.0f, eye_.z * (1.0f - 0.18f * w));
        } else {
            zoom_timer_ = 0.0f;
        }
    }
    tick_shake(clamped_dt, false);
}

void ArenaCamera::update_potg(
    const sim::GameState& state,
    const sim::StageDef& stage,
    uint8_t star_slot,
    bool in_slow_mo,
    float dt_sec) noexcept {
    if (cfg_.orbit_mode || cfg_.manual_lock) {
        update(state, stage, dt_sec);
        return;
    }

    const float clamped_dt = (std::isfinite(dt_sec) && dt_sec > 0.0f) ? std::min(dt_sec, 0.1f) : 0.0f;
    const float floor_min_x = fixed_to_float(stage.floor_x_min);
    const float floor_max_x = fixed_to_float(stage.floor_x_max);
    const float floor_y = fixed_to_float(stage.floor_y);
    const float bound_min_x = floor_min_x - 13.0f;
    const float bound_max_x = floor_max_x + 13.0f;
    const float bound_min_y = fixed_to_float(stage.bottom_y) - 2.0f;
    const float bound_max_y = fixed_to_float(stage.blast_y_max) - 4.0f;

    float star_x = 0.5f * (floor_min_x + floor_max_x);
    float star_y = floor_y + 2.5f;
    const bool valid_star =
        (star_slot < sim::kMaxPlayers) &&
        (state.fighters[star_slot].active != 0u) &&
        (state.fighters[star_slot].action_state != sim::ActionState::Inactive) &&
        (state.fighters[star_slot].action_state != sim::ActionState::KoDelay);
    if (valid_star) {
        const sim::FighterState& sf = state.fighters[star_slot];
        star_x = std::clamp(fixed_to_float(sf.pos.x), bound_min_x, bound_max_x);
        star_y = std::clamp(fixed_to_float(sf.pos.y) + 1.0f, bound_min_y, bound_max_y);
    }

    bool found_opp = false;
    float best_dist = 18.0f;
    float opp_x = star_x;
    float opp_y = star_y;
    for (std::size_t i = 0u; i < sim::kMaxPlayers; ++i) {
        if (i == static_cast<std::size_t>(star_slot)) {
            continue;
        }
        const sim::FighterState& of = state.fighters[i];
        if (of.active == 0u ||
            of.action_state == sim::ActionState::Inactive ||
            of.action_state == sim::ActionState::KoDelay) {
            continue;
        }
        const float ox = std::clamp(fixed_to_float(of.pos.x), bound_min_x, bound_max_x);
        const float oy = std::clamp(fixed_to_float(of.pos.y) + 1.0f, bound_min_y, bound_max_y);
        const float d = std::hypot(ox - star_x, oy - star_y);
        if (d <= best_dist) {
            best_dist = d;
            opp_x = ox;
            opp_y = oy;
            found_opp = true;
        }
    }

    float focus_x = star_x;
    float focus_y = star_y;
    float span_x = 12.0f;
    float span_y = 8.0f;
    if (found_opp) {
        focus_x = star_x * 0.72f + opp_x * 0.28f;
        focus_y = star_y * 0.72f + opp_y * 0.28f;
        span_x = std::fabs(star_x - opp_x) + 9.0f;
        span_y = std::fabs(star_y - opp_y) + 6.0f;
    }

    const float focus_min_x = floor_min_x - 6.0f;
    const float focus_max_x = floor_max_x + 6.0f;
    if (focus_min_x <= focus_max_x) {
        focus_x = std::clamp(focus_x, focus_min_x, focus_max_x);
    }
    if (bound_min_y + 1.0f <= bound_max_y) {
        focus_y = std::clamp(focus_y, bound_min_y + 1.0f, bound_max_y);
    }

    const float half_tan = std::tan(kFovYRad * 0.5f);
    const float z_y = (span_y * 0.5f) / half_tan;
    const float z_x = (span_x * 0.5f) / (half_tan * (16.0f / 9.0f));
    const float base_z = std::clamp(std::max(z_x, z_y), 14.0f, 52.0f);
    const float desired_z = std::clamp(base_z * (in_slow_mo ? 0.72f : 0.88f), 10.5f, 34.0f);

    const Vec3f desired_target{focus_x, focus_y, 0.0f};
    const Vec3f desired_eye{focus_x, focus_y + 1.1f + (desired_z - 10.5f) * 0.05f, desired_z};

    if (!initialized_ || clamped_dt <= 0.0f) {
        track_eye_ = desired_eye;
        track_target_ = desired_target;
    } else {
        const float alpha_xy = 1.0f - std::exp(-5.5f * clamped_dt);
        const float alpha_z = 1.0f - std::exp(-(in_slow_mo ? 6.5f : 4.0f) * clamped_dt);
        track_eye_.x += (desired_eye.x - track_eye_.x) * alpha_xy;
        track_eye_.y += (desired_eye.y - track_eye_.y) * alpha_xy;
        track_eye_.z += (desired_eye.z - track_eye_.z) * alpha_z;
        track_target_.x += (desired_target.x - track_target_.x) * alpha_xy;
        track_target_.y += (desired_target.y - track_target_.y) * alpha_xy;
        track_target_.z = 0.0f;
    }

    eye_ = track_eye_;
    target_ = track_target_;
    zoom_timer_ = 0.0f;
    initialized_ = true;
    tick_shake(clamped_dt, false);
}

Mat4 ArenaCamera::view_matrix() const noexcept {
    if (!cfg_.orbit_mode && !cfg_.manual_lock &&
        (shake_offset_.x != 0.0f || shake_offset_.y != 0.0f || shake_offset_.z != 0.0f)) {
        const Vec3f sh_eye{eye_.x + shake_offset_.x, eye_.y + shake_offset_.y, eye_.z + shake_offset_.z};
        const Vec3f sh_tgt{target_.x + shake_offset_.x, target_.y + shake_offset_.y, target_.z + shake_offset_.z};
        return Mat4::look_at(sh_eye, sh_tgt, Vec3f{0.0f, 1.0f, 0.0f});
    }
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

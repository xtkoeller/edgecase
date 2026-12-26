#include "app/vfx.hpp"

#include "app/game_ui_state.hpp"
#include "app/renderer.hpp"
#include "sim/anim.hpp"
#include "sim/moves.hpp"
#include "sim/skeleton.hpp"
#include "sim/stage.hpp"

#include <algorithm>
#include <cmath>

namespace edgecase::app {

namespace {

constexpr float kTwoPi = 6.28318530717958647692f;

[[nodiscard]] float to_f(sim::Fixed32 f) noexcept {
    return static_cast<float>(f.raw) / 65536.0f;
}

[[nodiscard]] Vec3f to_v3(sim::Vec3 v) noexcept {
    return Vec3f{to_f(v.x), to_f(v.y), to_f(v.z)};
}

}  // namespace

void VfxSystem::clear() noexcept {
    particles_ = {};
    rings_ = {};
    ko_flares_ = {};
    trails_ = {};
    rng_state_ = 0x6C8E9CF5u;
    particle_cursor_ = 0u;
    ring_cursor_ = 0u;
    flare_cursor_ = 0u;
}

float VfxSystem::next_unit() noexcept {
    uint32_t x = rng_state_;
    x ^= (x << 13);
    x ^= (x >> 17);
    x ^= (x << 5);
    rng_state_ = (x != 0u) ? x : 0x6C8E9CF5u;
    return static_cast<float>(rng_state_ & 0x00FFFFFFu) / 16777216.0f;
}

float VfxSystem::next_signed() noexcept {
    return next_unit() * 2.0f - 1.0f;
}

VfxParticle& VfxSystem::alloc_particle() noexcept {
    for (std::size_t n = 0; n < kMaxParticles; ++n) {
        const std::size_t idx = (particle_cursor_ + n) % kMaxParticles;
        if (!particles_[idx].active) {
            particle_cursor_ = (idx + 1u) % kMaxParticles;
            return particles_[idx];
        }
    }
    std::size_t oldest = particle_cursor_;
    float best_ratio = -1.0f;
    for (std::size_t n = 0; n < kMaxParticles; ++n) {
        const std::size_t idx = (particle_cursor_ + n) % kMaxParticles;
        const float denom = std::max(0.001f, particles_[idx].lifetime);
        const float ratio = particles_[idx].age / denom;
        if (ratio > best_ratio) {
            best_ratio = ratio;
            oldest = idx;
        }
    }
    particle_cursor_ = (oldest + 1u) % kMaxParticles;
    return particles_[oldest];
}

VfxRing& VfxSystem::alloc_ring() noexcept {
    for (std::size_t n = 0; n < kMaxRings; ++n) {
        const std::size_t idx = (ring_cursor_ + n) % kMaxRings;
        if (!rings_[idx].active) {
            ring_cursor_ = (idx + 1u) % kMaxRings;
            return rings_[idx];
        }
    }
    std::size_t oldest = ring_cursor_;
    float best_ratio = -1.0f;
    for (std::size_t n = 0; n < kMaxRings; ++n) {
        const std::size_t idx = (ring_cursor_ + n) % kMaxRings;
        const float denom = std::max(0.001f, rings_[idx].lifetime);
        const float ratio = rings_[idx].age / denom;
        if (ratio > best_ratio) {
            best_ratio = ratio;
            oldest = idx;
        }
    }
    ring_cursor_ = (oldest + 1u) % kMaxRings;
    return rings_[oldest];
}

VfxKoFlare& VfxSystem::alloc_ko_flare() noexcept {
    for (std::size_t n = 0; n < kMaxKoFlares; ++n) {
        const std::size_t idx = (flare_cursor_ + n) % kMaxKoFlares;
        if (!ko_flares_[idx].active) {
            flare_cursor_ = (idx + 1u) % kMaxKoFlares;
            return ko_flares_[idx];
        }
    }
    std::size_t oldest = flare_cursor_;
    float best_ratio = -1.0f;
    for (std::size_t n = 0; n < kMaxKoFlares; ++n) {
        const std::size_t idx = (flare_cursor_ + n) % kMaxKoFlares;
        const float denom = std::max(0.001f, ko_flares_[idx].lifetime);
        const float ratio = ko_flares_[idx].age / denom;
        if (ratio > best_ratio) {
            best_ratio = ratio;
            oldest = idx;
        }
    }
    flare_cursor_ = (oldest + 1u) % kMaxKoFlares;
    return ko_flares_[oldest];
}

void VfxSystem::spawn_particle(const VfxParticle& p) noexcept {
    VfxParticle& slot = alloc_particle();
    slot = p;
    slot.active = true;
    slot.age = 0.0f;
    if (slot.lifetime <= 0.001f) {
        slot.lifetime = 0.20f;
    }
}

void VfxSystem::spawn_ring(const VfxRing& r) noexcept {
    VfxRing& slot = alloc_ring();
    slot = r;
    slot.active = true;
    slot.age = 0.0f;
    if (slot.lifetime <= 0.001f) {
        slot.lifetime = 0.20f;
    }
}

void VfxSystem::spawn_ko_flare(const VfxKoFlare& f) noexcept {
    VfxKoFlare& slot = alloc_ko_flare();
    slot = f;
    slot.active = true;
    slot.age = 0.0f;
    if (slot.lifetime <= 0.001f) {
        slot.lifetime = 0.45f;
    }
}

void VfxSystem::clear_trail(std::size_t slot) noexcept {
    if (slot >= sim::kMaxPlayers) {
        return;
    }
    trails_[slot].count = 0u;
    for (auto& pt : trails_[slot].points) {
        pt.active = false;
        pt.age = 0.0f;
    }
}

void VfxSystem::push_trail_point(
    std::size_t slot,
    Vec3f pos,
    std::array<float, 3> color,
    uint16_t move_id,
    int8_t facing) noexcept {
    if (slot >= sim::kMaxPlayers) {
        return;
    }
    VfxFighterTrail& tr = trails_[slot];
    if (tr.last_move_id != move_id || tr.last_facing != facing) {
        clear_trail(slot);
    }
    tr.color = color;
    tr.last_move_id = move_id;
    tr.last_facing = facing;
    if (tr.count >= kMaxTrailPoints) {
        for (std::size_t k = 1; k < kMaxTrailPoints; ++k) {
            tr.points[k - 1u] = tr.points[k];
        }
        tr.count = kMaxTrailPoints - 1u;
    }
    tr.points[tr.count] = VfxTrailPoint{pos, 0.0f, true};
    ++tr.count;
}

void VfxSystem::on_state_step(
    const sim::GameState& prev,
    const sim::GameState& curr,
    const sim::SimRules& rules,
    const std::array<uint8_t, sim::kMaxPlayers>& color_slots) noexcept {
    if (prev.stage.stage_id != curr.stage.stage_id) {
        clear();
        return;
    }

    const sim::StageId stage_id = static_cast<sim::StageId>(curr.stage.stage_id);
    const sim::StageDef& stage = rules.stage(stage_id);
    const StageVisualTheme theme = stage_visual_theme_for(stage_id);
    const std::array<float, 3> dust_col = {
        0.34f + theme.deck_trim[0] * 0.34f,
        0.36f + theme.deck_trim[1] * 0.34f,
        0.40f + theme.deck_trim[2] * 0.34f,
    };

    const float bx0 = to_f(stage.blast_x_min);
    const float bx1 = to_f(stage.blast_x_max);
    const float by0 = to_f(stage.blast_y_min);
    const float by1 = to_f(stage.blast_y_max);

    // 0. Lethal-hit crimson-gold bloomed flash burst (expanding shockwave + radial speed-streak rays)
    const LethalZoomImpulse lethal = compute_lethal_hit_impulse(prev, curr, rules);
    if (lethal.triggered) {
        spawn_ring(VfxRing{
            lethal.focus_point, Vec3f{0.0f, 0.0f, 1.0f}, {1.0f, 0.20f, 0.24f},
            0.25f, 3.25f, 0.0f, 0.34f, true, true});
        spawn_ring(VfxRing{
            lethal.focus_point, Vec3f{0.0f, 0.0f, 1.0f}, {1.0f, 0.94f, 0.68f},
            0.12f, 1.95f, 0.0f, 0.22f, true, true});
        for (int k = 0; k < 10; ++k) {
            const float ang = (static_cast<float>(k) / 10.0f) * kTwoPi + next_signed() * 0.18f;
            const float spd = 13.5f + next_unit() * 7.5f;
            const std::array<float, 3> col =
                (k % 3 == 0) ? std::array<float, 3>{1.0f, 0.98f, 0.90f}
                             : ((k % 3 == 1) ? std::array<float, 3>{1.0f, 0.22f, 0.26f}
                                             : std::array<float, 3>{1.0f, 0.78f, 0.20f});
            spawn_particle(VfxParticle{
                lethal.focus_point,
                Vec3f{std::cos(ang) * spd, std::sin(ang) * spd, next_signed() * 2.2f},
                col,
                0.15f + next_unit() * 0.06f,
                0.0f,
                0.28f + next_unit() * 0.08f,
                0.0f,
                true,
                true,
                true});
        }
    }

    for (std::size_t i = 0; i < sim::kMaxPlayers; ++i) {
        const sim::FighterState& pf = prev.fighters[i];
        const sim::FighterState& cf = curr.fighters[i];
        const auto acc4 = player_accent_color(color_slots[i]);
        const std::array<float, 3> acc = {acc4[0], acc4[1], acc4[2]};
        const std::array<float, 3> bright_acc = {
            std::min(1.0f, acc[0] + 0.35f),
            std::min(1.0f, acc[1] + 0.35f),
            std::min(1.0f, acc[2] + 0.35f),
        };

        // 1. KO Blast-Zone Flare (handles Final-Stock Inactive, KoDelay entry & Respawn fallback)
        const bool ko_triggered =
            (pf.active != 0u && cf.active == 0u) ||
            (pf.active != 0u && cf.stocks < pf.stocks) ||
            (cf.action_state == sim::ActionState::KoDelay && pf.action_state != sim::ActionState::KoDelay) ||
            (cf.action_state == sim::ActionState::Respawn &&
             pf.action_state != sim::ActionState::Respawn &&
             pf.action_state != sim::ActionState::KoDelay);
        if (ko_triggered) {
            clear_trail(i);
            const sim::Vec2 ko_ref =
                (cf.active == 0u)
                    ? cf.pos
                    : sim::Vec2{
                          pf.pos.x + pf.vel.x + pf.knockback_vel.x,
                          pf.pos.y + pf.vel.y + pf.knockback_vel.y};
            const float rx = to_f(ko_ref.x);
            const float ry = to_f(ko_ref.y);

            const float d_left = rx - bx0;
            const float d_right = bx1 - rx;
            const float d_bot = ry - by0;
            const float d_top = by1 - ry;

            Vec3f origin{};
            Vec3f dir{};
            if (d_left <= d_right && d_left <= d_bot && d_left <= d_top) {
                origin = Vec3f{bx0, std::clamp(ry, by0 + 1.0f, by1 - 1.0f), 0.0f};
                dir = Vec3f{1.0f, 0.0f, 0.0f};
            } else if (d_right <= d_bot && d_right <= d_top) {
                origin = Vec3f{bx1, std::clamp(ry, by0 + 1.0f, by1 - 1.0f), 0.0f};
                dir = Vec3f{-1.0f, 0.0f, 0.0f};
            } else if (d_bot <= d_top) {
                origin = Vec3f{std::clamp(rx, bx0 + 1.0f, bx1 - 1.0f), by0, 0.0f};
                dir = Vec3f{0.0f, 1.0f, 0.0f};
            } else {
                origin = Vec3f{std::clamp(rx, bx0 + 1.0f, bx1 - 1.0f), by1, 0.0f};
                dir = Vec3f{0.0f, -1.0f, 0.0f};
            }

            spawn_ko_flare(VfxKoFlare{origin, dir, acc, 18.5f, 3.1f, 0.0f, 0.56f, true});
            spawn_ring(VfxRing{origin, Vec3f{0.0f, 0.0f, 1.0f}, bright_acc, 0.7f, 6.2f, 0.0f, 0.48f, true, true});
            spawn_ring(VfxRing{origin, Vec3f{0.0f, 0.0f, 1.0f}, {1.0f, 0.96f, 0.84f}, 0.3f, 3.6f, 0.0f, 0.30f, true, true});
            for (int s = 0; s < 20; ++s) {
                const float spread = next_signed() * 0.72f;
                const float spd = 13.0f + next_unit() * 16.0f;
                const Vec3f tan_v{-dir.y, dir.x, 0.0f};
                const Vec3f vel{
                    (dir.x + tan_v.x * spread) * spd,
                    (dir.y + tan_v.y * spread) * spd,
                    next_signed() * 3.8f,
                };
                const std::array<float, 3> ember_col =
                    (s % 3 == 0) ? std::array<float, 3>{1.0f, 0.96f, 0.86f}
                                 : ((s % 3 == 1) ? bright_acc : std::array<float, 3>{1.0f, 0.72f, 0.24f});
                spawn_particle(VfxParticle{
                    origin, vel, ember_col,
                    0.16f + next_unit() * 0.13f, 0.0f, 0.36f + next_unit() * 0.16f, 0.0f, true, true, true});
            }
        }

        if (cf.active == 0u ||
            cf.action_state == sim::ActionState::Inactive ||
            cf.action_state == sim::ActionState::KoDelay) {
            clear_trail(i);
            continue;
        }

        const Vec3f p_foot{to_f(pf.pos.x), to_f(pf.pos.y), 0.0f};
        const Vec3f c_foot{to_f(cf.pos.x), to_f(cf.pos.y), 0.0f};
        const Vec3f c_chest{c_foot.x, c_foot.y + 0.95f, 0.0f};
        const float dx = c_foot.x - p_foot.x;
        const float dy = c_foot.y - p_foot.y;
        const bool teleported =
            (pf.active == 0u) ||
            (pf.character_id != cf.character_id) ||
            (cf.action_state == sim::ActionState::Respawn) ||
            (dx * dx + dy * dy > 2.5f * 2.5f);
        if (teleported) {
            clear_trail(i);
        }
        if (pf.active == 0u) {
            continue;
        }

        // 2. Footwork dust (understated neutral/stage tint) & midair / dodge rings
        if (pf.grounded != 0u && cf.grounded == 0u && cf.action_state == sim::ActionState::Jump) {
            for (int k = 0; k < 4; ++k) {
                const float side = (k % 2 == 0) ? -1.0f : 1.0f;
                const Vec3f vel{side * (1.2f + next_unit() * 1.6f), 0.55f + next_unit() * 0.9f, next_signed() * 0.6f};
                spawn_particle(VfxParticle{
                    Vec3f{c_foot.x + side * 0.15f, c_foot.y + 0.06f, next_signed() * 0.12f},
                    vel, dust_col, 0.085f + next_unit() * 0.04f, 0.0f, 0.24f, -2.0f, false, false, true});
            }
        } else if (pf.grounded == 0u && cf.grounded == 0u && cf.jumps_remaining < pf.jumps_remaining) {
            // Midair double-jump horizontal expanding holo-ring
            spawn_ring(VfxRing{
                Vec3f{c_foot.x, c_foot.y + 0.05f, 0.0f},
                Vec3f{0.0f, 1.0f, 0.0f},
                bright_acc, 0.22f, 1.10f, 0.0f, 0.24f, true, true});
            for (int k = 0; k < 3; ++k) {
                const float a = (static_cast<float>(k) / 3.0f) * kTwoPi + next_unit() * 0.6f;
                spawn_particle(VfxParticle{
                    c_foot, Vec3f{std::cos(a) * 2.4f, -0.6f, std::sin(a) * 2.0f},
                    bright_acc, 0.07f, 0.0f, 0.18f, 0.0f, true, true, true});
            }
        }

        if (pf.grounded == 0u && cf.grounded != 0u) {
            // Landing lateral dust puffs
            for (int k = 0; k < 5; ++k) {
                const float side = (k < 2) ? -1.0f : ((k < 4) ? 1.0f : next_signed());
                const Vec3f vel{side * (1.8f + next_unit() * 2.0f), 0.35f + next_unit() * 0.85f, next_signed() * 0.7f};
                spawn_particle(VfxParticle{
                    Vec3f{c_foot.x + side * 0.18f, c_foot.y + 0.05f, next_signed() * 0.15f},
                    vel, dust_col, 0.09f + next_unit() * 0.045f, 0.0f, 0.26f, -2.2f, false, false, true});
            }
            // Wavedash, L-cancel, or neutral floor tech landing flourish
            const bool l_canceled = (cf.tech_window & 0x80u) != 0u;
            const bool wavedashed = (pf.action_state == sim::ActionState::AirDodge);
            const bool neutral_tech =
                (pf.action_state == sim::ActionState::Hitstun) &&
                (cf.action_state == sim::ActionState::Landing) &&
                ((cf.tech_window & 0x40u) != 0u);
            if (neutral_tech) {
                spawn_ring(VfxRing{
                    Vec3f{c_foot.x, c_foot.y + 0.12f, 0.0f},
                    Vec3f{0.0f, 0.0f, 1.0f},
                    bright_acc, 0.26f, 1.30f, 0.0f, 0.22f, true, true});
            }
            if (l_canceled || wavedashed || neutral_tech) {
                for (int k = 0; k < 4; ++k) {
                    const float side = (k % 2 == 0) ? -1.0f : 1.0f;
                    spawn_particle(VfxParticle{
                        Vec3f{c_foot.x, c_foot.y + 0.08f, 0.0f},
                        Vec3f{side * (3.2f + next_unit() * 2.4f), 0.8f + next_unit() * 1.4f, next_signed() * 1.0f},
                        bright_acc, 0.075f, 0.0f, 0.20f, 0.0f, true, true, true});
                }
            }
        }

        if (cf.grounded != 0u && cf.action_state == sim::ActionState::Run && pf.action_state != sim::ActionState::Run) {
            const float back = -static_cast<float>(cf.facing);
            for (int k = 0; k < 3; ++k) {
                spawn_particle(VfxParticle{
                    Vec3f{c_foot.x + back * 0.20f, c_foot.y + 0.06f, next_signed() * 0.12f},
                    Vec3f{back * (1.8f + next_unit() * 1.4f), 0.45f + next_unit() * 0.75f, next_signed() * 0.4f},
                    dust_col, 0.08f + next_unit() * 0.03f, 0.0f, 0.22f, -1.8f, false, false, true});
            }
        }

        const bool entered_dodge =
            (cf.action_state == sim::ActionState::AirDodge && pf.action_state != sim::ActionState::AirDodge) ||
            (cf.action_state == sim::ActionState::SpotDodge && pf.action_state != sim::ActionState::SpotDodge) ||
            (cf.action_state == sim::ActionState::Roll && pf.action_state != sim::ActionState::Roll);
        if (entered_dodge) {
            spawn_ring(VfxRing{c_chest, Vec3f{0.0f, 0.0f, 1.0f}, bright_acc, 0.28f, 1.15f, 0.0f, 0.20f, true, true});
            for (int k = 0; k < 4; ++k) {
                const float a = (static_cast<float>(k) / 4.0f) * kTwoPi + next_unit() * 0.4f;
                spawn_particle(VfxParticle{
                    c_chest, Vec3f{std::cos(a) * 4.2f, std::sin(a) * 4.2f, next_signed() * 1.2f},
                    bright_acc, 0.075f, 0.0f, 0.18f, 0.0f, true, true, true});
            }
        }

        // 3. Shield block ripple (filtered against passive per-frame drain!) & ShieldBreak shatter
        if (cf.action_state == sim::ActionState::ShieldBreak && pf.action_state != sim::ActionState::ShieldBreak) {
            spawn_ring(VfxRing{c_chest, Vec3f{0.0f, 0.0f, 1.0f}, {1.0f, 0.72f, 0.18f}, 0.35f, 2.05f, 0.0f, 0.34f, true, true});
            spawn_ring(VfxRing{c_chest, Vec3f{0.0f, 0.0f, 1.0f}, {1.0f, 0.96f, 0.85f}, 0.18f, 1.30f, 0.0f, 0.26f, true, true});
            for (int k = 0; k < 14; ++k) {
                const float a = (static_cast<float>(k) / 14.0f) * kTwoPi + next_signed() * 0.2f;
                const float spd = 4.8f + next_unit() * 5.5f;
                const std::array<float, 3> shard_col =
                    (k % 2 == 0) ? std::array<float, 3>{1.0f, 0.78f, 0.22f}
                                 : std::array<float, 3>{1.0f, 0.96f, 0.90f};
                spawn_particle(VfxParticle{
                    c_chest, Vec3f{std::cos(a) * spd, std::sin(a) * spd, next_signed() * 2.5f},
                    shard_col, 0.11f + next_unit() * 0.06f, 0.0f, 0.30f + next_unit() * 0.12f, 0.0f, true, true, true});
            }
        } else if (cf.action_state == sim::ActionState::Shield) {
            const sim::Fixed32 hp_drop = pf.shield_hp - cf.shield_hp;
            const sim::Fixed32 block_threshold = rules.physics.shield_drain_per_frame + sim::Fixed32::from_ratio(5, 100);
            const bool blocked =
                (pf.action_state != sim::ActionState::Shield && cf.shieldstun_frames > 0u) ||
                (pf.action_state == sim::ActionState::Shield &&
                 ((cf.shieldstun_frames > pf.shieldstun_frames) || (hp_drop > block_threshold)));
            if (blocked) {
                const std::array<float, 3> sh_ripple = {
                    std::min(1.0f, acc[0] * 0.6f + 0.45f),
                    std::min(1.0f, acc[1] * 0.6f + 0.45f),
                    std::min(1.0f, acc[2] * 0.6f + 0.45f),
                };
                spawn_ring(VfxRing{c_chest, Vec3f{0.0f, 0.0f, 1.0f}, sh_ripple, 0.38f, 1.38f, 0.0f, 0.22f, true, true});
                for (int k = 0; k < 6; ++k) {
                    const float a = (static_cast<float>(k) / 6.0f) * kTwoPi + next_signed() * 0.25f;
                    const float spd = 4.2f + next_unit() * 3.8f;
                    spawn_particle(VfxParticle{
                        c_chest, Vec3f{std::cos(a) * spd, std::sin(a) * spd, next_signed() * 1.8f},
                        {0.82f, 0.96f, 1.0f}, 0.085f + next_unit() * 0.03f, 0.0f, 0.20f, 0.0f, true, true, true});
                }
            }
        }

        // 4. Hit impact sparks, heavy kinetic starbursts & damage/knockback-scaled shockwave rings
        if (cf.damage > pf.damage) {
            const float dmg_delta = to_f(cf.damage - pf.damage);
            const float kbx = to_f(cf.knockback_vel.x);
            const float kby = to_f(cf.knockback_vel.y);
            const float kb_mag = std::hypot(kbx, kby);
            const bool heavy = (dmg_delta >= 11.0f) || (kb_mag >= 0.80f);
            const int spark_count = std::clamp(static_cast<int>(6.0f + dmg_delta * 0.45f), 6, 12);

            const float base_ang = (kb_mag > 0.05f) ? std::atan2(kby, kbx) : 0.0f;
            const std::array<float, 3> spark_hot = heavy
                ? std::array<float, 3>{1.0f, 0.52f, 0.14f}
                : std::array<float, 3>{1.0f, 0.82f, 0.28f};

            for (int s = 0; s < spark_count; ++s) {
                const float ang = (kb_mag > 0.05f)
                    ? (base_ang + next_signed() * 1.35f)
                    : ((static_cast<float>(s) / static_cast<float>(spark_count)) * kTwoPi + next_signed() * 0.25f);
                const float spd = (heavy ? 7.2f : 4.6f) + next_unit() * (heavy ? 7.0f : 4.2f);
                const std::array<float, 3> col =
                    (s % 3 == 0) ? std::array<float, 3>{1.0f, 0.98f, 0.92f} : spark_hot;
                spawn_particle(VfxParticle{
                    c_chest,
                    Vec3f{std::cos(ang) * spd, std::sin(ang) * spd, next_signed() * 2.4f},
                    col,
                    (heavy ? 0.115f : 0.085f) + next_unit() * 0.04f,
                    0.0f,
                    (heavy ? 0.26f : 0.18f) + next_unit() * 0.08f,
                    0.0f, true, true, true});
            }

            spawn_ring(VfxRing{
                c_chest, Vec3f{0.0f, 0.0f, 1.0f}, spark_hot,
                0.24f, heavy ? 1.95f : 1.15f, 0.0f, heavy ? 0.26f : 0.18f, true, true});
            bool strong_charged_hit = false;
            if (cf.last_hit_by >= 0 && static_cast<std::size_t>(cf.last_hit_by) < sim::kMaxPlayers) {
                const sim::FighterState& atk = curr.fighters[static_cast<std::size_t>(cf.last_hit_by)];
                if (atk.active != 0u && atk.action_state == sim::ActionState::Attack && atk.strong_charge > 0u) {
                    strong_charged_hit = true;
                }
            }
            if (strong_charged_hit) {
                spawn_ring(VfxRing{
                    c_chest, Vec3f{0.0f, 0.0f, 1.0f}, {1.0f, 0.90f, 0.28f},
                    0.22f, 2.45f, 0.0f, 0.30f, true, true});
                for (int sc = 0; sc < 8; ++sc) {
                    const float sa = (static_cast<float>(sc) / 8.0f) * kTwoPi;
                    spawn_particle(VfxParticle{
                        c_chest,
                        Vec3f{std::cos(sa) * 9.5f, std::sin(sa) * 9.5f, next_signed() * 1.8f},
                        {1.0f, 0.96f, 0.56f}, 0.125f, 0.0f, 0.24f, 0.0f, true, true, true});
                }
            }
            if (heavy) {
                spawn_ring(VfxRing{
                    c_chest, Vec3f{0.0f, 0.0f, 1.0f}, {1.0f, 0.97f, 0.90f},
                    0.12f, 1.25f, 0.0f, 0.22f, true, true});
                for (int b = 0; b < 6; ++b) {
                    const float ang = (static_cast<float>(b) / 6.0f) * kTwoPi + base_ang * 0.25f;
                    const float spd = 11.0f + next_unit() * 4.0f;
                    const std::array<float, 3> star_col =
                        (b % 2 == 0) ? std::array<float, 3>{1.0f, 0.98f, 0.90f}
                                     : std::array<float, 3>{1.0f, 0.62f, 0.18f};
                    spawn_particle(VfxParticle{
                        c_chest,
                        Vec3f{std::cos(ang) * spd, std::sin(ang) * spd, next_signed() * 1.2f},
                        star_col,
                        0.13f,
                        0.0f,
                        0.20f,
                        0.0f,
                        true,
                        true,
                        true,
                    });
                }
            }
        }

        // 5. Active-hitbox-only melee limb trails (uses unified resolve_active_move_hitboxes)
        const bool attacking =
            (cf.action_state == sim::ActionState::Attack) ||
            (cf.action_state == sim::ActionState::LedgeAttack);
        if (attacking) {
            const sim::MoveId mid = static_cast<sim::MoveId>(cf.active_move_id);
            std::array<sim::HitboxDef, sim::kMaxHitboxesPerMove> active_hbs{};
            const uint8_t active_hb_count =
                sim::resolve_active_move_hitboxes(cf, mid, rules, active_hbs);
            for (uint8_t h = 0u; h < active_hb_count; ++h) {
                const sim::HitboxDef& hb = active_hbs[h];
                if (hb.is_grab != 0u) {
                    continue;
                }
                const uint16_t phase_off = static_cast<uint16_t>(i * sim::kIdleSlotPhaseStep);
                const sim::SkeletonWorldPose pose = sim::sample_fighter_pose(cf, rules, phase_off);
                const Vec3f tip = to_v3(sim::bone_world_point(pose, hb.bone, hb.local_offset));
                if (pf.action_state != cf.action_state) {
                    clear_trail(i);
                }
                push_trail_point(i, tip, acc, cf.active_move_id, cf.facing);
                break;
            }
        }

        // 5b. Signature Special VFX: ChargePunch sparks/ready ring/high-charge impact, ArmorHit clang,
        //     Reflector deflection burst, InhaleCopy suction wind streaks & copy burst ring.
        if (cf.action_state == sim::ActionState::SpecialCharge && (curr.frame % 3u == 0u)) {
            const float a = next_unit() * kTwoPi;
            const float r = 0.65f + next_unit() * 0.45f;
            const Vec3f sp_pos{c_chest.x + std::cos(a) * r, c_chest.y + std::sin(a) * r, next_signed() * 0.25f};
            spawn_particle(VfxParticle{
                sp_pos,
                Vec3f{-std::cos(a) * 3.8f, -std::sin(a) * 3.8f, 0.0f},
                {1.0f, 0.72f, 0.22f},
                0.075f, 0.0f, 0.16f, 0.0f, true, true, true});
        }
        if (pf.special_charge < 100u && cf.special_charge >= 100u) {
            spawn_ring(VfxRing{c_chest, Vec3f{0.0f, 0.0f, 1.0f}, {1.0f, 0.88f, 0.24f}, 0.25f, 1.65f, 0.0f, 0.26f, true, true});
            for (int k = 0; k < 6; ++k) {
                const float a = (static_cast<float>(k) / 6.0f) * kTwoPi;
                spawn_particle(VfxParticle{
                    c_chest,
                    Vec3f{std::cos(a) * 5.2f, std::sin(a) * 5.2f, next_signed() * 1.4f},
                    {1.0f, 0.94f, 0.48f}, 0.095f, 0.0f, 0.22f, 0.0f, true, true, true});
            }
        }
        if (cf.action_state == sim::ActionState::Attack &&
            cf.release_charge >= 80u &&
            cf.hitlag_frames > pf.hitlag_frames &&
            (cf.special_flags & sim::kSpecialFlagArmorHit) == 0u) {
            spawn_ring(VfxRing{c_chest, Vec3f{0.0f, 0.0f, 1.0f}, {1.0f, 0.62f, 0.14f}, 0.30f, 2.30f, 0.0f, 0.28f, true, true});
            spawn_ring(VfxRing{c_chest, Vec3f{0.0f, 0.0f, 1.0f}, {1.0f, 0.98f, 0.86f}, 0.16f, 1.50f, 0.0f, 0.22f, true, true});
        }
        if ((cf.special_flags & sim::kSpecialFlagArmorHit) != 0u) {
            spawn_ring(VfxRing{c_chest, Vec3f{0.0f, 0.0f, 1.0f}, {1.0f, 0.84f, 0.34f}, 0.22f, 1.15f, 0.0f, 0.18f, true, true});
            for (int k = 0; k < 5; ++k) {
                const float a = (static_cast<float>(k) / 5.0f) * kTwoPi + next_signed() * 0.25f;
                spawn_particle(VfxParticle{
                    c_chest,
                    Vec3f{std::cos(a) * 5.5f, std::sin(a) * 5.5f, next_signed() * 1.2f},
                    {1.0f, 0.95f, 0.72f}, 0.085f, 0.0f, 0.16f, 0.0f, true, true, true});
            }
        }
        if ((cf.special_flags & sim::kSpecialFlagReflectBurst) != 0u) {
            const bool is_civic_pocket =
                (cf.action_state == sim::ActionState::Attack &&
                 rules.move(sim::effective_move_character(cf, static_cast<sim::MoveId>(cf.active_move_id), rules),
                            static_cast<sim::MoveId>(cf.active_move_id)).special_behavior ==
                     sim::SpecialBehavior::PocketVault);
            const std::array<float, 3> rb_col = is_civic_pocket
                                                    ? std::array<float, 3>{0.706f, 0.973f, 0.165f}
                                                    : std::array<float, 3>{0.35f, 0.96f, 1.0f};
            const std::array<float, 3> rb_alt = is_civic_pocket
                                                    ? std::array<float, 3>{0.961f, 0.620f, 0.043f}
                                                    : std::array<float, 3>{1.0f, 0.96f, 0.56f};
            spawn_ring(VfxRing{c_chest, Vec3f{0.0f, 0.0f, 1.0f}, rb_col, 0.32f, 1.85f, 0.0f, 0.24f, true, true});
            for (int k = 0; k < 8; ++k) {
                const float a = (static_cast<float>(k) / 8.0f) * kTwoPi;
                spawn_particle(VfxParticle{
                    c_chest,
                    Vec3f{std::cos(a) * 6.8f, std::sin(a) * 6.8f, next_signed() * 1.6f},
                    (k % 2 == 0) ? rb_col : rb_alt,
                    0.095f, 0.0f, 0.20f, 0.0f, true, true, true});
            }
        }
        if ((cf.special_flags & sim::kSpecialFlagCopyBurst) != 0u) {
            const bool is_civic_pocket_item =
                (cf.action_state == sim::ActionState::Attack &&
                 rules.move(sim::effective_move_character(cf, static_cast<sim::MoveId>(cf.active_move_id), rules),
                            static_cast<sim::MoveId>(cf.active_move_id)).special_behavior ==
                     sim::SpecialBehavior::PocketVault);
            const std::array<float, 3> cb_col = is_civic_pocket_item
                                                    ? std::array<float, 3>{0.706f, 0.973f, 0.165f}
                                                    : std::array<float, 3>{1.0f, 0.92f, 0.36f};
            const std::array<float, 3> cb_alt = is_civic_pocket_item
                                                    ? std::array<float, 3>{0.961f, 0.620f, 0.043f}
                                                    : std::array<float, 3>{1.0f, 0.96f, 0.72f};
            spawn_ring(VfxRing{c_chest, Vec3f{0.0f, 0.0f, 1.0f}, cb_col, 0.22f, 1.55f, 0.0f, 0.26f, true, true});
            for (int k = 0; k < 6; ++k) {
                const float a = (static_cast<float>(k) / 6.0f) * kTwoPi + 0.2f;
                spawn_particle(VfxParticle{
                    c_chest,
                    Vec3f{std::cos(a) * 5.0f, std::sin(a) * 5.0f, next_signed() * 1.5f},
                    (k % 2 == 0) ? cb_col : cb_alt, 0.10f, 0.0f, 0.24f, 0.0f, true, true, true});
            }
        }
        const Vec3f c_feet{to_f(cf.pos.x), to_f(cf.pos.y) + 0.05f, 0.0f};
        if ((cf.special_flags & sim::kSpecialFlagSpecialBurst) != 0u) {
            const sim::MoveId sp_mid = static_cast<sim::MoveId>(cf.active_move_id);
            sim::SpecialBehavior sp_b =
                (cf.action_state == sim::ActionState::Attack)
                    ? sim::effective_move_def(cf, sp_mid, rules).special_behavior
                    : sim::SpecialBehavior::Standard;
            // Final BalloonLift pop (1 -> 0) transitions Civic to Fall/None, and VineTether ledge snap
            // transitions Bio to LedgeHang on the same tick kSpecialFlagSpecialBurst fires.
            if (cf.action_state != sim::ActionState::Attack &&
                pf.action_state == sim::ActionState::Attack) {
                const sim::MoveId prev_mid = static_cast<sim::MoveId>(pf.active_move_id);
                const sim::SpecialBehavior prev_behavior =
                    sim::effective_move_def(pf, prev_mid, rules).special_behavior;
                if (pf.special_aux > 0u &&
                    cf.action_state == sim::ActionState::Fall &&
                    prev_behavior == sim::SpecialBehavior::BalloonLift) {
                    sp_b = sim::SpecialBehavior::BalloonLift;
                } else if (cf.action_state == sim::ActionState::LedgeHang &&
                           prev_behavior == sim::SpecialBehavior::VineTether) {
                    sp_b = sim::SpecialBehavior::VineTether;
                }
            }
            std::array<float, 3> b_col = acc;
            float r_end = 1.85f;
            int spark_n = 8;
            Vec3f b_center = c_chest;
            Vec3f b_norm{0.0f, 0.0f, 1.0f};
            bool emit_burst = true;
            switch (sp_b) {
                case sim::SpecialBehavior::CounterRiposte:
                    b_col = {1.0f, 0.90f, 0.42f};
                    r_end = 2.15f;
                    spark_n = 10;
                    break;
                case sim::SpecialBehavior::CommandGrabRise:
                    b_col = {1.0f, 0.24f, 0.36f};
                    r_end = 2.25f;
                    spark_n = 10;
                    break;
                case sim::SpecialBehavior::AimableDashRise:
                    b_col = {0.26f, 0.96f, 1.0f};
                    r_end = 1.95f;
                    spark_n = 9;
                    break;
                case sim::SpecialBehavior::SplitDiveKick:
                case sim::SpecialBehavior::ArcPlungeWave:
                case sim::SpecialBehavior::MonolithDrop:
                case sim::SpecialBehavior::DrumSlam:
                    b_center = c_feet;
                    b_norm = {0.0f, 1.0f, 0.0f};
                    r_end = (sp_b == sim::SpecialBehavior::MonolithDrop) ? 2.35f : 1.90f;
                    b_col = (sp_b == sim::SpecialBehavior::DrumSlam)
                                ? std::array<float, 3>{1.0f, 0.78f, 0.22f}
                                : ((sp_b == sim::SpecialBehavior::SplitDiveKick)
                                       ? std::array<float, 3>{1.0f, 0.34f, 0.42f}
                                       : std::array<float, 3>{0.98f, 0.36f, 0.88f});
                    spark_n = 8;
                    break;
                case sim::SpecialBehavior::ArmoredRise:
                    b_center = c_feet;
                    b_norm = {0.0f, 1.0f, 0.0f};
                    b_col = {0.74f, 0.44f, 1.0f};
                    r_end = 1.95f;
                    spark_n = 8;
                    break;
                case sim::SpecialBehavior::CitadelAnchor:
                    b_center = c_feet;
                    b_norm = {0.0f, 1.0f, 0.0f};
                    b_col = {0.78f, 0.38f, 1.0f};
                    r_end = 2.55f;
                    spark_n = 10;
                    spawn_ring(VfxRing{c_chest, Vec3f{0.0f, 0.0f, 1.0f}, {0.92f, 0.68f, 1.0f}, 0.28f, 2.25f, 0.0f, 0.26f, true, true});
                    break;
                case sim::SpecialBehavior::BalloonLift:
                    // Distinguish frame-8 inflation (0 -> 2) from actual balloon pops (2 -> 1 or 1 -> 0).
                    if (cf.special_aux >= pf.special_aux) {
                        emit_burst = false;
                        break;
                    }
                    // Popped hover-balloon burst above Civic's pack!
                    b_center = Vec3f{c_foot.x, c_foot.y + 2.25f, 0.0f};
                    b_col = (cf.special_aux == 1u) ? std::array<float, 3>{0.961f, 0.620f, 0.043f}
                                                   : std::array<float, 3>{0.706f, 0.973f, 0.165f};
                    r_end = 1.65f;
                    spark_n = 10;
                    break;
                case sim::SpecialBehavior::PocketVault:
                    b_col = {0.706f, 0.973f, 0.165f};
                    r_end = 1.75f;
                    spark_n = 8;
                    break;
                case sim::SpecialBehavior::HoloTree:
                    b_center = Vec3f{c_foot.x + static_cast<float>(cf.facing) * 1.15f, c_foot.y + 0.85f, 0.0f};
                    b_col = {0.961f, 0.620f, 0.043f};
                    r_end = 1.85f;
                    spark_n = 9;
                    break;
                case sim::SpecialBehavior::PhaseShift: {
                    // Hexagonal prism-shatter morph strictly on frame 8 morph (never on cooldown fizzle!)
                    if (cf.special_phase != 1u) {
                        emit_burst = false;
                        break;
                    }
                    const uint8_t fm = sim::fluxo_form(cf);
                    b_col = (fm == sim::kFluxoFormHydro) ? std::array<float, 3>{0.0f, 0.831f, 1.0f}
                          : ((fm == sim::kFluxoFormBio) ? std::array<float, 3>{0.063f, 0.725f, 0.506f}
                                                        : std::array<float, 3>{1.0f, 0.302f, 0.102f});
                    r_end = 2.45f;
                    spark_n = 12;
                    spawn_ring(VfxRing{c_chest, Vec3f{0.0f, 0.0f, 1.0f}, {0.231f, 0.510f, 0.965f}, 0.30f, 2.95f, 0.0f, 0.30f, true, true});
                    break;
                }
                case sim::SpecialBehavior::HydroStream:
                case sim::SpecialBehavior::SolarBurst:
                case sim::SpecialBehavior::BioDisc:
                case sim::SpecialBehavior::PyroFlame:
                    emit_burst = false;
                    break;
                case sim::SpecialBehavior::VineTether:
                    b_col = {0.063f, 0.725f, 0.506f};
                    r_end = 1.70f;
                    spark_n = 8;
                    break;
                default:
                    if (cf.action_state == sim::ActionState::Ultimate &&
                        cf.character_id == sim::CharacterId::Fluxo) {
                        // Tri-Core Convergence tri-color overload pulse rings
                        spawn_ring(VfxRing{c_chest, Vec3f{0.0f, 0.0f, 1.0f}, {0.0f, 0.831f, 1.0f}, 0.30f, 3.20f, 0.0f, 0.28f, true, true});
                        spawn_ring(VfxRing{c_chest, Vec3f{0.0f, 0.0f, 1.0f}, {0.063f, 0.725f, 0.506f}, 0.24f, 2.55f, 0.0f, 0.24f, true, true});
                        b_col = {1.0f, 0.302f, 0.102f};
                        r_end = 2.10f;
                        spark_n = 10;
                    } else {
                        b_col = {1.0f, 0.92f, 0.56f};
                        r_end = 1.60f;
                        spark_n = 6;
                    }
                    break;
            }
            if (emit_burst) {
                spawn_ring(VfxRing{b_center, b_norm, b_col, 0.24f, r_end, 0.0f, 0.24f, true, true});
                for (int k = 0; k < spark_n; ++k) {
                    const float a = (static_cast<float>(k) / static_cast<float>(spark_n)) * kTwoPi;
                    const float spd = 5.4f + next_unit() * 2.4f;
                    spawn_particle(VfxParticle{
                        b_center,
                        Vec3f{std::cos(a) * spd, std::sin(a) * spd * 0.7f + 1.8f, next_signed() * 1.6f},
                        (k % 2 == 0) ? b_col : std::array<float, 3>{1.0f, 0.96f, 0.84f},
                        0.095f, 0.0f, 0.22f, -3.5f, true, true, true});
                }
            }
        }

        // Continuous Pass 6.2 special movement trails
        if (cf.action_state == sim::ActionState::Attack && (curr.frame % 2u == 0u)) {
            const sim::MoveId sp_mid = static_cast<sim::MoveId>(cf.active_move_id);
            const sim::SpecialBehavior sp_b =
                sim::effective_move_def(cf, sp_mid, rules).special_behavior;
            if (sp_b == sim::SpecialBehavior::MultiHitRise && cf.state_frame >= 4u && cf.state_frame <= 18u) {
                const float a = static_cast<float>(cf.state_frame) * 0.95f;
                spawn_particle(VfxParticle{
                    Vec3f{c_chest.x + std::cos(a) * 0.45f, c_chest.y + 0.20f, std::sin(a) * 0.35f},
                    Vec3f{-std::sin(a) * 2.2f, -1.5f, 0.0f},
                    {1.0f, 0.64f, 0.18f}, 0.085f, 0.0f, 0.16f, 0.0f, true, true, true});
            } else if (sp_b == sim::SpecialBehavior::SplitDiveKick && cf.special_phase <= 1u &&
                       cf.state_frame >= 5u && cf.state_frame <= 22u) {
                spawn_particle(VfxParticle{
                    c_feet,
                    Vec3f{-static_cast<float>(cf.facing) * 3.8f, 1.4f + next_signed() * 0.8f, next_signed() * 0.4f},
                    {1.0f, 0.26f, 0.40f}, 0.09f, 0.0f, 0.15f, 0.0f, true, true, true});
            } else if (sp_b == sim::SpecialBehavior::AimableDashRise && cf.special_phase == 1u &&
                       cf.state_frame <= 34u) {
                const float rad = (static_cast<float>(cf.special_angle) / 65536.0f) * kTwoPi;
                spawn_particle(VfxParticle{
                    c_chest,
                    Vec3f{-std::cos(rad) * 5.2f + next_signed() * 0.9f,
                          -std::sin(rad) * 5.2f + next_signed() * 0.9f, next_signed() * 0.5f},
                    {0.28f, 0.96f, 1.0f}, 0.095f, 0.0f, 0.16f, 0.0f, true, true, true});
            } else if (sp_b == sim::SpecialBehavior::HelicopterSpin && cf.state_frame >= 5u && cf.state_frame <= 28u) {
                const float a = static_cast<float>(cf.state_frame) * 1.1f;
                spawn_particle(VfxParticle{
                    Vec3f{c_chest.x + std::cos(a) * 0.95f, c_chest.y, std::sin(a) * 0.65f},
                    Vec3f{-std::sin(a) * 3.2f, 0.8f, std::cos(a) * 2.0f},
                    {1.0f, 0.82f, 0.24f}, 0.09f, 0.0f, 0.15f, 0.0f, true, true, true});
            } else if (sp_b == sim::SpecialBehavior::HoloTree && cf.special_phase == 1u &&
                       cf.state_frame >= 7u && cf.state_frame <= 20u) {
                // Emerald-cyan water-spray droplet stream
                const float fdir = static_cast<float>(cf.facing);
                spawn_particle(VfxParticle{
                    Vec3f{c_chest.x + fdir * 0.48f, c_chest.y - 0.05f, next_signed() * 0.16f},
                    Vec3f{fdir * (6.2f + next_unit() * 2.8f), next_signed() * 1.2f, next_signed() * 0.7f},
                    ((curr.frame & 2u) == 0u) ? std::array<float, 3>{0.16f, 0.92f, 0.76f}
                                              : std::array<float, 3>{0.706f, 0.973f, 0.165f},
                    0.075f, 0.0f, 0.22f, -3.2f, true, true, true});
            } else if (sp_b == sim::SpecialBehavior::HydroSlide &&
                       cf.state_frame >= 6u && cf.state_frame <= 20u) {
                const float fdir = static_cast<float>(cf.facing);
                spawn_particle(VfxParticle{
                    Vec3f{c_feet.x - fdir * 0.35f, c_feet.y + 0.12f, next_signed() * 0.22f},
                    Vec3f{-fdir * (4.2f + next_unit() * 2.2f), 1.6f + next_unit() * 1.4f, next_signed() * 0.6f},
                    {0.0f, 0.831f, 1.0f}, 0.088f, 0.0f, 0.20f, -4.5f, true, true, true});
            } else if (sp_b == sim::SpecialBehavior::HydroSpiral &&
                       cf.state_frame >= 5u && cf.state_frame <= 26u) {
                const float a = static_cast<float>(cf.state_frame) * 1.2f;
                spawn_particle(VfxParticle{
                    Vec3f{c_chest.x + std::cos(a) * 0.72f, c_chest.y, std::sin(a) * 0.55f},
                    Vec3f{-std::sin(a) * 2.8f, -1.8f, std::cos(a) * 1.6f},
                    {0.0f, 0.831f, 1.0f}, 0.090f, 0.0f, 0.18f, 0.0f, true, true, true});
            } else if (sp_b == sim::SpecialBehavior::FlareBlitz && cf.special_phase == 1u &&
                       cf.state_frame >= 12u && cf.state_frame <= 34u) {
                const float fdir = static_cast<float>(cf.facing);
                spawn_particle(VfxParticle{
                    Vec3f{c_chest.x - fdir * 0.45f, c_chest.y + next_signed() * 0.45f, next_signed() * 0.30f},
                    Vec3f{-fdir * (6.8f + next_unit() * 2.8f), next_signed() * 1.8f, next_signed() * 0.9f},
                    ((curr.frame & 2u) == 0u) ? std::array<float, 3>{1.0f, 0.302f, 0.102f}
                                              : std::array<float, 3>{1.0f, 0.74f, 0.20f},
                    0.115f, 0.0f, 0.20f, 0.0f, true, true, true});
            } else if (sp_b == sim::SpecialBehavior::PyroAscent &&
                       cf.state_frame >= 6u && cf.state_frame <= 26u) {
                spawn_particle(VfxParticle{
                    Vec3f{c_feet.x + next_signed() * 0.32f, c_feet.y + 0.15f, next_signed() * 0.24f},
                    Vec3f{next_signed() * 1.4f, -3.6f - next_unit() * 1.6f, next_signed() * 0.6f},
                    ((curr.frame & 2u) == 0u) ? std::array<float, 3>{1.0f, 0.302f, 0.102f}
                                              : std::array<float, 3>{1.0f, 0.72f, 0.20f},
                    0.105f, 0.0f, 0.20f, 0.0f, true, true, true});
            }
        }
        // Civic Laser Hatchet chop spark burst
        if (cf.action_state == sim::ActionState::Attack &&
            cf.special_phase == 2u &&
            cf.state_frame >= 7u && cf.state_frame <= 11u &&
            sim::effective_move_def(cf, static_cast<sim::MoveId>(cf.active_move_id), rules).special_behavior ==
                sim::SpecialBehavior::HoloTree) {
            const float fdir = static_cast<float>(cf.facing);
            const Vec3f hp{c_chest.x + fdir * 0.95f, c_chest.y - 0.10f, 0.0f};
            spawn_particle(VfxParticle{
                hp, Vec3f{fdir * (3.2f + next_unit() * 3.0f), 1.8f + next_unit() * 3.0f, next_signed() * 1.2f},
                ((curr.frame & 1u) == 0u) ? std::array<float, 3>{0.706f, 0.973f, 0.165f}
                                          : std::array<float, 3>{0.961f, 0.620f, 0.043f},
                0.085f, 0.0f, 0.18f, -4.5f, true, true, true});
        }
        // Civic Tower Blitz overload detonation flash at frame 41 (only when a victim was trapped)
        if (cf.character_id == sim::CharacterId::Civic &&
            cf.action_state == sim::ActionState::Ultimate &&
            cf.special_phase == 1u &&
            cf.state_frame == 41u && pf.state_frame != 41u &&
            cf.special_aux >= 1u && cf.special_aux <= sim::kMaxPlayers) {
            Vec3f tc{c_foot.x + static_cast<float>(cf.facing) * 1.15f, c_foot.y + 1.40f, 0.0f};
            const sim::FighterState& vf = curr.fighters[static_cast<std::size_t>(cf.special_aux - 1u)];
            if (vf.active != 0u) {
                tc = Vec3f{to_f(vf.pos.x), to_f(vf.pos.y) + 1.40f, 0.0f};
            }
            spawn_ring(VfxRing{tc, Vec3f{0.0f, 0.0f, 1.0f}, {0.706f, 0.973f, 0.165f}, 0.35f, 3.80f, 0.0f, 0.34f, true, true});
            spawn_ring(VfxRing{tc, Vec3f{0.0f, 0.0f, 1.0f}, {0.961f, 0.620f, 0.043f}, 0.22f, 2.65f, 0.0f, 0.26f, true, true});
            for (int k = 0; k < 14; ++k) {
                const float a = (static_cast<float>(k) / 14.0f) * kTwoPi;
                const float sp = 8.0f + next_unit() * 6.0f;
                spawn_particle(VfxParticle{
                    tc, Vec3f{std::cos(a) * sp, std::sin(a) * sp, next_signed() * 2.4f},
                    (k % 2 == 0) ? std::array<float, 3>{0.706f, 0.973f, 0.165f}
                                 : std::array<float, 3>{0.961f, 0.620f, 0.043f},
                    0.12f, 0.0f, 0.28f, 0.0f, true, true, true});
            }
        }

        if (cf.action_state == sim::ActionState::Attack &&
            cf.active_move_id == static_cast<uint16_t>(sim::MoveId::NeutralSpecial) &&
            (cf.special_flags & sim::kSpecialFlagUsingCopy) == 0u &&
            cf.special_phase == 0u &&
            cf.state_frame >= 6u && cf.state_frame <= 28u &&
            (curr.frame % 2u == 0u) &&
            rules.move(cf.character_id, sim::MoveId::NeutralSpecial).special_behavior ==
                sim::SpecialBehavior::InhaleCopy) {
            const float fdir = static_cast<float>(cf.facing);
            const float dist = 1.6f + next_unit() * 1.6f;
            const float y_off = next_signed() * 0.75f;
            spawn_particle(VfxParticle{
                Vec3f{to_f(cf.pos.x) + fdir * dist, to_f(cf.pos.y) + 0.70f + y_off, next_signed() * 0.25f},
                Vec3f{-fdir * 7.2f, -y_off * 2.2f, 0.0f},
                {0.82f, 0.98f, 1.0f}, 0.07f, 0.0f, 0.14f, 0.0f, true, true, true});
        }

        // Pass 6.7 InhaleCarry capture/spit/breakout & SpitStar spinning star trail VFX
        if (cf.action_state == sim::ActionState::InhaleCarry &&
            pf.action_state != sim::ActionState::InhaleCarry) {
            spawn_ring(VfxRing{c_chest, Vec3f{0.0f, 0.0f, 1.0f}, {0.82f, 0.96f, 1.0f}, 0.85f, 0.22f, 0.0f, 0.18f, true, true});
            for (int k = 0; k < 6; ++k) {
                const float a = (static_cast<float>(k) / 6.0f) * kTwoPi;
                spawn_particle(VfxParticle{
                    Vec3f{c_chest.x + std::cos(a) * 0.75f, c_chest.y + std::sin(a) * 0.75f, 0.0f},
                    Vec3f{-std::cos(a) * 4.5f, -std::sin(a) * 4.5f, next_signed() * 0.8f},
                    {1.0f, 0.62f, 0.94f}, 0.085f, 0.0f, 0.16f, 0.0f, true, true, true});
            }
        }
        if (cf.action_state == sim::ActionState::SpitStar &&
            pf.action_state != sim::ActionState::SpitStar) {
            spawn_ring(VfxRing{c_chest, Vec3f{0.0f, 0.0f, 1.0f}, {1.0f, 0.88f, 0.28f}, 0.28f, 1.85f, 0.0f, 0.24f, true, true});
            for (int k = 0; k < 8; ++k) {
                const float a = (static_cast<float>(k) / 8.0f) * kTwoPi;
                spawn_particle(VfxParticle{
                    c_chest,
                    Vec3f{std::cos(a) * 5.8f, std::sin(a) * 5.8f, next_signed() * 1.4f},
                    (k % 2 == 0) ? std::array<float, 3>{1.0f, 0.90f, 0.30f}
                                 : std::array<float, 3>{1.0f, 0.44f, 0.90f},
                    0.10f, 0.0f, 0.22f, 0.0f, true, true, true});
            }
        }
        if (cf.action_state == sim::ActionState::SpitStar) {
            const float fdir = static_cast<float>(cf.facing);
            spawn_particle(VfxParticle{
                Vec3f{c_chest.x - fdir * 0.35f, c_chest.y + next_signed() * 0.30f, next_signed() * 0.18f},
                Vec3f{-fdir * 3.2f, next_signed() * 2.2f, next_signed() * 0.8f},
                ((curr.frame & 1u) == 0u) ? std::array<float, 3>{1.0f, 0.88f, 0.30f}
                                          : std::array<float, 3>{1.0f, 0.44f, 0.90f},
                0.095f, 0.0f, 0.18f, 0.0f, true, true, true});
        }
        if (cf.action_state == sim::ActionState::InhaleCarry &&
            cf.special_phase == 3u && pf.special_phase != 3u) {
            spawn_ring(VfxRing{c_chest, Vec3f{0.0f, 0.0f, 1.0f}, {1.0f, 0.78f, 0.28f}, 0.22f, 1.65f, 0.0f, 0.22f, true, true});
        }

        // 5c. Pass 6.3 Fighter Item VFX: Pickup, MendCore heal, Overclock burst & trail, PrismBlade slash sparks
        if ((cf.item_flags & sim::kFighterItemFlagPickupPulse) != 0u) {
            spawn_ring(VfxRing{c_chest, Vec3f{0.0f, 0.0f, 1.0f}, {0.72f, 0.96f, 1.0f}, 0.16f, 0.95f, 0.0f, 0.18f, true, true});
        }
        if ((cf.item_flags & sim::kFighterItemFlagMendPulse) != 0u) {
            spawn_ring(VfxRing{c_chest, Vec3f{0.0f, 0.0f, 1.0f}, {0.10f, 1.0f, 0.54f}, 0.22f, 1.70f, 0.0f, 0.28f, true, true});
            for (int k = 0; k < 8; ++k) {
                const float a = (static_cast<float>(k) / 8.0f) * kTwoPi;
                spawn_particle(VfxParticle{
                    Vec3f{c_chest.x + std::cos(a) * 0.45f, c_chest.y - 0.35f + next_unit() * 0.4f, next_signed() * 0.35f},
                    Vec3f{std::cos(a) * 1.4f, 3.6f + next_unit() * 2.2f, next_signed() * 0.8f},
                    (k % 2 == 0) ? std::array<float, 3>{0.10f, 1.0f, 0.54f}
                                 : std::array<float, 3>{0.72f, 1.0f, 0.86f},
                    0.095f, 0.0f, 0.30f, 0.0f, true, true, true});
            }
        }
        if ((cf.item_flags & sim::kFighterItemFlagOverclockPulse) != 0u) {
            spawn_ring(VfxRing{c_chest, Vec3f{0.0f, 0.0f, 1.0f}, {1.0f, 0.85f, 0.12f}, 0.20f, 1.95f, 0.0f, 0.26f, true, true});
            spawn_ring(VfxRing{c_chest, Vec3f{0.0f, 0.0f, 1.0f}, {1.0f, 0.98f, 0.72f}, 0.12f, 1.25f, 0.0f, 0.20f, true, true});
            for (int k = 0; k < 10; ++k) {
                const float a = (static_cast<float>(k) / 10.0f) * kTwoPi;
                spawn_particle(VfxParticle{
                    c_chest,
                    Vec3f{std::cos(a) * 6.5f, std::sin(a) * 6.5f, next_signed() * 1.5f},
                    (k % 2 == 0) ? std::array<float, 3>{1.0f, 0.85f, 0.12f}
                                 : std::array<float, 3>{1.0f, 0.98f, 0.78f},
                    0.095f, 0.0f, 0.22f, 0.0f, true, true, true});
            }
        }
        if (cf.overclock_frames > 0u && (curr.frame % 3u == 0u)) {
            spawn_particle(VfxParticle{
                Vec3f{c_chest.x + next_signed() * 0.35f, c_chest.y + next_signed() * 0.45f, next_signed() * 0.25f},
                Vec3f{-to_f(cf.vel.x) * 4.0f + next_signed() * 1.2f, 1.8f + next_unit() * 1.4f, next_signed() * 0.6f},
                {1.0f, 0.86f, 0.16f}, 0.075f, 0.0f, 0.18f, 0.0f, true, true, true});
        }
        if (attacking &&
            (cf.item_flags & sim::kFighterItemFlagHoldingBlade) != 0u &&
            sim::is_prism_blade_boosted_move(static_cast<sim::MoveId>(cf.active_move_id)) &&
            (curr.frame % 2u == 0u)) {
            const float fdir = static_cast<float>(cf.facing);
            spawn_particle(VfxParticle{
                Vec3f{c_chest.x + fdir * (0.65f + next_unit() * 0.55f), c_chest.y + next_signed() * 0.45f, next_signed() * 0.2f},
                Vec3f{fdir * 3.8f, next_signed() * 2.2f, next_signed() * 0.8f},
                {0.14f, 0.94f, 1.0f}, 0.088f, 0.0f, 0.16f, 0.0f, true, true, true});
        }

        // 5d. v0.7.0 VFX: Chargeable Strongs, Overdrive Ready Aura, Global Super-Flash & Ultimate Activation
        if (cf.action_state == sim::ActionState::StrongCharge && (curr.frame % 3u == 0u)) {
            const float sc_t = std::clamp(static_cast<float>(cf.strong_charge) / 60.0f, 0.0f, 1.0f);
            const float a = next_unit() * kTwoPi;
            const float r = 0.58f + 0.48f * sc_t;
            spawn_particle(VfxParticle{
                Vec3f{c_chest.x + std::cos(a) * r, c_chest.y + std::sin(a) * r, next_signed() * 0.22f},
                Vec3f{-std::cos(a) * (3.2f + 2.4f * sc_t), -std::sin(a) * (3.2f + 2.4f * sc_t), 0.0f},
                (sc_t > 0.7f) ? std::array<float, 3>{1.0f, 0.96f, 0.58f}
                              : std::array<float, 3>{1.0f, 0.78f, 0.24f},
                0.070f + 0.032f * sc_t, 0.0f, 0.16f, 0.0f, true, true, true});
        }
        if (cf.overdrive_meter >= 1000u && curr.stage.ultimates_enabled != 0u && (curr.frame % 5u == 0u)) {
            const std::array<float, 3> aura_col =
                (cf.character_id == sim::CharacterId::Esper)
                    ? std::array<float, 3>{0.133f, 0.898f, 0.545f}
                    : ((cf.character_id == sim::CharacterId::Civic)
                           ? std::array<float, 3>{0.706f, 0.973f, 0.165f}
                           : ((cf.character_id == sim::CharacterId::Fluxo)
                                  ? ((sim::fluxo_form(cf) == sim::kFluxoFormHydro)
                                         ? std::array<float, 3>{0.0f, 0.831f, 1.0f}
                                         : ((sim::fluxo_form(cf) == sim::kFluxoFormBio)
                                                ? std::array<float, 3>{0.063f, 0.725f, 0.506f}
                                                : std::array<float, 3>{1.0f, 0.302f, 0.102f}))
                                  : std::array<float, 3>{1.0f, 0.90f, 0.48f}));
            spawn_particle(VfxParticle{
                Vec3f{c_foot.x + next_signed() * 0.42f, c_foot.y + 0.12f, next_signed() * 0.25f},
                Vec3f{next_signed() * 0.5f, 3.2f + next_unit() * 1.8f, next_signed() * 0.4f},
                aura_col, 0.072f, 0.0f, 0.28f, 0.0f, true, true, true});
        }
        const bool entered_ultimate =
            (cf.action_state == sim::ActionState::Ultimate && pf.action_state != sim::ActionState::Ultimate);
        const bool super_flash_start =
            (curr.stage.super_flash_frames > 0u && prev.stage.super_flash_frames == 0u &&
             cf.action_state == sim::ActionState::Ultimate);
        if (entered_ultimate || super_flash_start) {
            const auto sig = character_signature_accent(cf.character_id);
            const std::array<float, 3> u_col{sig[0], sig[1], sig[2]};
            spawn_ring(VfxRing{c_chest, Vec3f{0.0f, 0.0f, 1.0f}, u_col, 0.25f, 3.40f, 0.0f, 0.34f, true, true});
            spawn_ring(VfxRing{c_chest, Vec3f{0.0f, 0.0f, 1.0f}, {1.0f, 0.98f, 0.90f}, 0.16f, 2.15f, 0.0f, 0.26f, true, true});
            for (int k = 0; k < 12; ++k) {
                const float a = (static_cast<float>(k) / 12.0f) * kTwoPi;
                const float spd = 9.0f + next_unit() * 6.5f;
                spawn_particle(VfxParticle{
                    c_chest,
                    Vec3f{std::cos(a) * spd, std::sin(a) * spd, next_signed() * 2.0f},
                    (k % 2 == 0) ? u_col : std::array<float, 3>{1.0f, 0.98f, 0.88f},
                    0.12f, 0.0f, 0.28f, 0.0f, true, true, true});
            }
        }
        // Esper PsiMagnet absorb pop
        if ((cf.special_flags & sim::kSpecialFlagReflectBurst) != 0u &&
            cf.character_id == sim::CharacterId::Esper) {
            spawn_ring(VfxRing{c_chest, Vec3f{0.0f, 0.0f, 1.0f}, {0.133f, 0.898f, 0.545f}, 0.28f, 2.10f, 0.0f, 0.26f, true, true});
        }
    }

    // 6. Active projectile muzzle flash rings & player-colored flight energy trails
    for (std::size_t p = 0u; p < sim::kMaxProjectiles; ++p) {
        const sim::ProjectileState& pp = prev.projectiles[p];
        const sim::ProjectileState& cp = curr.projectiles[p];
        if (cp.active == 0u) {
            continue;
        }
        const bool is_arc_bolt = sim::proj_is_arc_bolt(cp);
        const bool is_charged = sim::proj_is_charged_blast(cp);
        const bool is_psi =
            (cp.move_id == sim::kProjMoveIdPsiFlash ||
             cp.move_id == sim::kProjMoveIdPsiFire ||
             cp.move_id == sim::kProjMoveIdPsiFirePillar ||
             cp.move_id == sim::kProjMoveIdPsiThunder);
        const bool is_civic_prop = sim::is_civic_proj_sentinel(cp.move_id);
        const bool is_fluxo_prop = sim::is_fluxo_proj_sentinel(cp.move_id);
        const bool is_ult_proj = (cp.move_id == sim::kProjMoveIdUltimate);
        const sim::CharacterId src_cid = sim::proj_source_char(cp);
        const auto sig4 = character_signature_accent(src_cid);
        const std::size_t col_slot = resolve_projectile_color_slot(cp.owner, color_slots);
        const auto acc4 = player_accent_color(col_slot);
        const std::array<float, 3> p_acc = is_arc_bolt
            ? std::array<float, 3>{1.0f, 0.18f, 0.65f}
            : (is_psi
                   ? std::array<float, 3>{0.133f, 0.898f, 0.545f}
                   : (is_civic_prop
                          ? std::array<float, 3>{0.706f, 0.973f, 0.165f}
                          : (is_fluxo_prop
                                 ? ((cp.move_id == sim::kProjMoveIdHydroStream)
                                        ? std::array<float, 3>{0.0f, 0.831f, 1.0f}
                                        : ((cp.move_id == sim::kProjMoveIdBioDisc)
                                               ? std::array<float, 3>{0.063f, 0.725f, 0.506f}
                                               : ((cp.move_id == sim::kProjMoveIdSolarBurst)
                                                      ? std::array<float, 3>{0.62f, 0.96f, 0.34f}
                                                      : std::array<float, 3>{1.0f, 0.302f, 0.102f})))
                                 : (is_ult_proj
                                        ? std::array<float, 3>{sig4[0], sig4[1], sig4[2]}
                                        : std::array<float, 3>{acc4[0], acc4[1], acc4[2]}))));
        const std::array<float, 3> p_bright = is_arc_bolt
            ? std::array<float, 3>{1.0f, 0.76f, 0.94f}
            : (is_psi
                   ? std::array<float, 3>{0.62f, 1.0f, 0.84f}
                   : std::array<float, 3>{
                         std::min(1.0f, p_acc[0] * 0.55f + 0.45f),
                         std::min(1.0f, p_acc[1] * 0.55f + 0.45f),
                         std::min(1.0f, p_acc[2] * 0.55f + 0.45f),
                     });
        const Vec3f pos{to_f(cp.pos.x), to_f(cp.pos.y), 0.0f};
        const float vx = to_f(cp.vel.x);
        const float vy = to_f(cp.vel.y);
        const float spd = std::hypot(vx, vy);
        const float dir_x = (spd > 1e-4f) ? (vx / spd) : static_cast<float>(cp.facing >= 0 ? 1 : -1);
        const float dir_y = (spd > 1e-4f) ? (vy / spd) : 0.0f;
        const float perp_x = -dir_y;
        const float perp_y = dir_x;

        if (pp.active == 0u) {
            spawn_ring(VfxRing{pos, Vec3f{0.0f, 0.0f, 1.0f}, p_bright, 0.14f, is_ult_proj ? 1.65f : 0.65f, 0.0f, 0.18f, true, true});
        }
        // PsiFlash detonation shockwave burst (when lifetime snaps to 7 or owner enters Phase 1)
        if (cp.move_id == sim::kProjMoveIdPsiFlash) {
            const bool owner_detonating =
                cp.owner >= 0 && static_cast<std::size_t>(cp.owner) < sim::kMaxPlayers &&
                curr.fighters[static_cast<std::size_t>(cp.owner)].special_phase == 1u &&
                prev.fighters[static_cast<std::size_t>(cp.owner)].special_phase == 0u;
            const bool lt_detonating = (cp.lifetime_frames == 7u && pp.lifetime_frames > 7u);
            if (owner_detonating || lt_detonating) {
                spawn_ring(VfxRing{pos, Vec3f{0.0f, 0.0f, 1.0f}, {0.133f, 0.898f, 0.545f}, 0.30f, 2.85f, 0.0f, 0.32f, true, true});
                spawn_ring(VfxRing{pos, Vec3f{0.0f, 0.0f, 1.0f}, {0.72f, 1.0f, 0.88f}, 0.18f, 1.85f, 0.0f, 0.24f, true, true});
                for (int k = 0; k < 14; ++k) {
                    const float a = (static_cast<float>(k) / 14.0f) * kTwoPi;
                    const float sp = 7.2f + next_unit() * 5.8f;
                    spawn_particle(VfxParticle{
                        pos,
                        Vec3f{std::cos(a) * sp, std::sin(a) * sp, next_signed() * 2.4f},
                        (k % 2 == 0) ? std::array<float, 3>{0.133f, 0.898f, 0.545f}
                                     : std::array<float, 3>{0.76f, 1.0f, 0.90f},
                        0.12f, 0.0f, 0.28f, 0.0f, true, true, true});
                }
            }
        }
        // PsiFirePillar rising emerald embers centered around pos.y + 0.70u
        if (cp.move_id == sim::kProjMoveIdPsiFirePillar && (curr.frame % 2u == 0u)) {
            spawn_particle(VfxParticle{
                Vec3f{pos.x + next_signed() * 0.45f, pos.y + 0.15f + next_unit() * 1.10f, next_signed() * 0.22f},
                Vec3f{next_signed() * 0.8f, 3.8f + next_unit() * 2.5f, next_signed() * 0.6f},
                ((curr.frame & 2u) == 0u) ? std::array<float, 3>{0.133f, 0.898f, 0.545f}
                                          : std::array<float, 3>{0.68f, 1.0f, 0.86f},
                0.095f, 0.0f, 0.26f, 0.0f, true, true, true});
        }
        if (is_charged && (curr.frame % 2u == 0u)) {
            const bool full = (cp.move_id == sim::kProjMoveIdChargedBlast);
            spawn_particle(VfxParticle{
                Vec3f{pos.x - dir_x * 0.24f, pos.y + next_signed() * 0.24f, next_signed() * 0.15f},
                Vec3f{-dir_x * 2.6f, next_signed() * 1.4f, next_signed() * 0.5f},
                full ? std::array<float, 3>{1.0f, 0.96f, 0.70f} : p_bright,
                full ? 0.125f : 0.095f, 0.0f, 0.18f, 0.0f, true, true, true});
        }
        if (sim::proj_is_crescent(cp) && (curr.frame % 2u == 0u)) {
            spawn_particle(VfxParticle{
                Vec3f{pos.x - dir_x * 0.18f, pos.y + next_signed() * 0.18f, next_signed() * 0.12f},
                Vec3f{-dir_x * 2.4f, 1.6f + next_unit() * 1.4f, next_signed() * 0.6f},
                {1.0f, 0.42f, 0.92f}, 0.085f, 0.0f, 0.16f, -3.5f, true, true, true});
        }
        if (sim::proj_is_seismic(cp) && (curr.frame % 2u == 0u)) {
            // Ground-skimming stone/ember kickup beneath SeismicWave
            spawn_particle(VfxParticle{
                Vec3f{pos.x - dir_x * 0.20f, pos.y - 0.28f, next_signed() * 0.16f},
                Vec3f{-dir_x * 1.4f + next_signed() * 0.6f, 2.2f + next_unit() * 1.8f, next_signed() * 0.8f},
                {0.96f, 0.68f, 0.28f},
                0.085f + next_unit() * 0.03f,
                0.0f,
                0.22f,
                -8.5f,
                true,
                false,
                true,
            });
        }
        if (cp.move_id == sim::kProjMoveIdHoloTree && pp.move_id == sim::kProjMoveIdHoloTreeSeed) {
            spawn_ring(VfxRing{pos, Vec3f{0.0f, 1.0f, 0.0f}, {0.706f, 0.973f, 0.165f}, 0.25f, 2.20f, 0.0f, 0.28f, true, true});
            for (int k = 0; k < 10; ++k) {
                const float a = (static_cast<float>(k) / 10.0f) * kTwoPi;
                spawn_particle(VfxParticle{
                    Vec3f{pos.x + std::cos(a) * 0.45f, pos.y + 0.2f, std::sin(a) * 0.35f},
                    Vec3f{std::cos(a) * 2.2f, 4.5f + next_unit() * 2.6f, std::sin(a) * 1.4f},
                    (k % 2 == 0) ? std::array<float, 3>{0.706f, 0.973f, 0.165f}
                                 : std::array<float, 3>{0.961f, 0.620f, 0.043f},
                    0.095f, 0.0f, 0.30f, -4.0f, true, true, true});
            }
        }
        if (cp.move_id == sim::kProjMoveIdHoloTree &&
            pp.move_id == sim::kProjMoveIdHoloTree &&
            sim::proj_tree_is_chipped(cp) && !sim::proj_tree_is_chipped(pp)) {
            for (int k = 0; k < 8; ++k) {
                const float a = next_signed() * 1.4f;
                spawn_particle(VfxParticle{
                    Vec3f{pos.x, pos.y + 0.85f, 0.0f},
                    Vec3f{std::cos(a) * 5.2f, 2.0f + next_unit() * 3.2f, next_signed() * 1.8f},
                    {0.961f, 0.620f, 0.043f}, 0.09f, 0.0f, 0.24f, -7.5f, true, true, true});
            }
        }
        if (cp.move_id == sim::kProjMoveIdHoloTreeFall && pp.move_id != sim::kProjMoveIdHoloTreeFall) {
            // TIMBER! ground shockwave ring & burst
            const Vec3f fall_pt{pos.x + static_cast<float>(cp.facing) * 1.85f, pos.y + 0.12f, 0.0f};
            spawn_ring(VfxRing{fall_pt, Vec3f{0.0f, 1.0f, 0.0f}, {0.706f, 0.973f, 0.165f}, 0.35f, 3.10f, 0.0f, 0.34f, true, true});
            spawn_ring(VfxRing{Vec3f{pos.x, pos.y + 0.5f, 0.0f}, Vec3f{0.0f, 0.0f, 1.0f}, {0.961f, 0.620f, 0.043f}, 0.24f, 1.95f, 0.0f, 0.24f, true, true});
        }
        if (cp.move_id == sim::kProjMoveIdDroneRocket && (curr.frame % 2u == 0u)) {
            spawn_particle(VfxParticle{
                Vec3f{pos.x - dir_x * 0.58f, pos.y + next_signed() * 0.08f, next_signed() * 0.10f},
                Vec3f{-dir_x * 4.5f, next_signed() * 0.9f, next_signed() * 0.5f},
                ((curr.frame & 2u) == 0u) ? std::array<float, 3>{0.706f, 0.973f, 0.165f}
                                          : std::array<float, 3>{0.961f, 0.620f, 0.043f},
                0.105f, 0.0f, 0.18f, 0.0f, true, true, true});
        }
        if (cp.move_id == sim::kProjMoveIdBowlingCore && (curr.frame % 2u == 0u)) {
            spawn_particle(VfxParticle{
                Vec3f{pos.x, pos.y - 0.32f, next_signed() * 0.14f},
                Vec3f{-dir_x * 2.2f, 1.4f + next_unit() * 1.4f, next_signed() * 0.6f},
                {0.706f, 0.973f, 0.165f}, 0.075f, 0.0f, 0.18f, -6.0f, true, true, true});
        }
        if (cp.move_id == sim::kProjMoveIdHydroStream && (curr.frame % 2u == 0u)) {
            const bool charged = sim::proj_hydro_is_charged(cp);
            spawn_particle(VfxParticle{
                Vec3f{pos.x - dir_x * 0.25f, pos.y + next_signed() * 0.18f, next_signed() * 0.14f},
                Vec3f{-dir_x * 3.0f, next_signed() * 1.4f, next_signed() * 0.5f},
                charged ? std::array<float, 3>{0.58f, 0.96f, 1.0f} : std::array<float, 3>{0.0f, 0.831f, 1.0f},
                charged ? 0.12f : 0.082f, 0.0f, 0.18f, -3.5f, true, true, true});
        }
        if (cp.move_id == sim::kProjMoveIdPyroFlame && (curr.frame % 2u == 0u)) {
            spawn_particle(VfxParticle{
                Vec3f{pos.x + next_signed() * 0.18f, pos.y + next_signed() * 0.18f, next_signed() * 0.14f},
                Vec3f{-dir_x * 1.6f + next_signed() * 0.8f, 2.2f + next_unit() * 1.8f, next_signed() * 0.5f},
                ((curr.frame & 2u) == 0u) ? std::array<float, 3>{1.0f, 0.302f, 0.102f}
                                          : std::array<float, 3>{1.0f, 0.78f, 0.20f},
                0.095f, 0.0f, 0.20f, 0.0f, true, true, true});
        }
        if (cp.move_id == sim::kProjMoveIdHoloTreeSeed ||
            cp.move_id == sim::kProjMoveIdHoloTree ||
            cp.move_id == sim::kProjMoveIdHoloTreeFall) {
            continue;
        }
        const float trail_spd = std::max(1.8f, spd * 6.0f);
        const float jitter = next_signed() * 0.35f;
        spawn_particle(VfxParticle{
            Vec3f{pos.x - dir_x * 0.16f + perp_x * jitter * 0.12f,
                  pos.y - dir_y * 0.16f + perp_y * jitter * 0.12f,
                  next_signed() * 0.06f},
            Vec3f{-dir_x * trail_spd * 0.18f + perp_x * jitter,
                  -dir_y * trail_spd * 0.18f + perp_y * jitter,
                  next_signed() * 0.35f},
            p_acc,
            0.075f + next_unit() * 0.03f,
            0.0f,
            0.14f,
            0.0f,
            true,
            true,
            true,
        });
    }

    // 7. Pass 6.3 World Arena Item Explosions, Crate Shatter, Fuse Sparks & Singularity Inflow Ribbons
    for (std::size_t s = 0u; s < sim::kMaxItems; ++s) {
        const sim::ItemState& ci = curr.items[s];
        const sim::ItemState& pi = prev.items[s];
        if (ci.kind == sim::ItemKind::None || ci.phase == sim::ItemPhase::Inactive) {
            continue;
        }
        const Vec3f ip{to_f(ci.pos.x), to_f(ci.pos.y) + 0.38f, 0.0f};

        if (ci.phase == sim::ItemPhase::Exploding && pi.phase != sim::ItemPhase::Exploding) {
            if (ci.kind == sim::ItemKind::DataCrate) {
                const bool vol = (ci.flags & sim::kItemFlagVolatileCrate) != 0u;
                spawn_ring(VfxRing{ip, Vec3f{0.0f, 0.0f, 1.0f},
                                   vol ? std::array<float, 3>{1.0f, 0.44f, 0.12f}
                                       : std::array<float, 3>{1.0f, 0.68f, 0.14f},
                                   0.26f, vol ? 2.50f : 1.55f, 0.0f, 0.26f, true, true});
                if (vol) {
                    spawn_ring(VfxRing{ip, Vec3f{0.0f, 0.0f, 1.0f}, {1.0f, 0.94f, 0.72f},
                                       0.14f, 1.65f, 0.0f, 0.22f, true, true});
                }
                const int n = vol ? 14 : 10;
                for (int k = 0; k < n; ++k) {
                    const float a = (static_cast<float>(k) / static_cast<float>(n)) * kTwoPi + next_signed() * 0.2f;
                    const float spd = (vol ? 7.8f : 5.2f) + next_unit() * 4.0f;
                    spawn_particle(VfxParticle{
                        ip,
                        Vec3f{std::cos(a) * spd, std::sin(a) * spd + 2.2f, next_signed() * 2.4f},
                        (k % 2 == 0) ? std::array<float, 3>{1.0f, 0.68f, 0.14f}
                                     : std::array<float, 3>{0.26f, 0.30f, 0.36f},
                        0.105f, 0.0f, 0.30f, -9.5f, true, (k % 2 == 0), true});
                }
            } else if (ci.kind == sim::ItemKind::VoidBomb) {
                spawn_ring(VfxRing{ip, Vec3f{0.0f, 0.0f, 1.0f}, {1.0f, 0.44f, 0.08f}, 0.35f, 3.60f, 0.0f, 0.34f, true, true});
                spawn_ring(VfxRing{ip, Vec3f{0.0f, 0.0f, 1.0f}, {1.0f, 0.96f, 0.78f}, 0.20f, 2.35f, 0.0f, 0.26f, true, true});
                spawn_ring(VfxRing{ip, Vec3f{0.0f, 1.0f, 0.0f}, {1.0f, 0.56f, 0.14f}, 0.30f, 3.30f, 0.0f, 0.30f, true, true});
                for (int k = 0; k < 16; ++k) {
                    const float a = (static_cast<float>(k) / 16.0f) * kTwoPi + next_signed() * 0.18f;
                    const float spd = 8.5f + next_unit() * 6.5f;
                    spawn_particle(VfxParticle{
                        ip,
                        Vec3f{std::cos(a) * spd, std::sin(a) * spd, next_signed() * 3.0f},
                        (k % 3 == 0) ? std::array<float, 3>{1.0f, 0.98f, 0.88f}
                                     : std::array<float, 3>{1.0f, 0.44f, 0.08f},
                        0.125f, 0.0f, 0.32f, -3.5f, true, true, true});
                }
            } else if (ci.kind == sim::ItemKind::PulseMine) {
                spawn_ring(VfxRing{ip, Vec3f{0.0f, 0.0f, 1.0f}, {1.0f, 0.16f, 0.22f}, 0.28f, 2.40f, 0.0f, 0.28f, true, true});
                spawn_ring(VfxRing{ip, Vec3f{0.0f, 1.0f, 0.0f}, {1.0f, 0.78f, 0.82f}, 0.18f, 2.20f, 0.0f, 0.24f, true, true});
                for (int k = 0; k < 12; ++k) {
                    const float a = (static_cast<float>(k) / 12.0f) * kTwoPi;
                    const float spd = 6.8f + next_unit() * 4.5f;
                    spawn_particle(VfxParticle{
                        ip,
                        Vec3f{std::cos(a) * spd, std::fabs(std::sin(a)) * spd + 1.8f, next_signed() * 2.2f},
                        (k % 2 == 0) ? std::array<float, 3>{1.0f, 0.16f, 0.22f}
                                     : std::array<float, 3>{1.0f, 0.88f, 0.88f},
                        0.110f, 0.0f, 0.26f, -4.0f, true, true, true});
                }
            } else if (ci.kind == sim::ItemKind::SingularityCore) {
                spawn_ring(VfxRing{ip, Vec3f{0.0f, 0.0f, 1.0f}, {0.68f, 0.22f, 1.0f}, 0.30f, 3.20f, 0.0f, 0.32f, true, true});
                spawn_ring(VfxRing{ip, Vec3f{0.0f, 0.0f, 1.0f}, {0.42f, 0.94f, 1.0f}, 0.18f, 2.20f, 0.0f, 0.24f, true, true});
                for (int k = 0; k < 14; ++k) {
                    const float a = (static_cast<float>(k) / 14.0f) * kTwoPi;
                    const float spd = 7.8f + next_unit() * 5.2f;
                    spawn_particle(VfxParticle{
                        ip,
                        Vec3f{std::cos(a) * spd, std::sin(a) * spd, next_signed() * 2.6f},
                        (k % 2 == 0) ? std::array<float, 3>{0.68f, 0.22f, 1.0f}
                                     : std::array<float, 3>{0.42f, 0.94f, 1.0f},
                        0.115f, 0.0f, 0.28f, 0.0f, true, true, true});
                }
            }
        } else if (ci.phase == sim::ItemPhase::Armed) {
            if (ci.kind == sim::ItemKind::SingularityCore && (curr.frame % 2u == 0u)) {
                for (int k = 0; k < 2; ++k) {
                    const float a = next_unit() * kTwoPi;
                    const float r = 2.4f + next_unit() * 2.0f;
                    const Vec3f sp{ip.x + std::cos(a) * r, ip.y + std::sin(a) * r, next_signed() * 0.4f};
                    spawn_particle(VfxParticle{
                        sp,
                        Vec3f{-std::cos(a) * 8.2f, -std::sin(a) * 8.2f, 0.0f},
                        (k == 0) ? std::array<float, 3>{0.68f, 0.22f, 1.0f}
                                 : std::array<float, 3>{0.42f, 0.92f, 1.0f},
                        0.085f, 0.0f, 0.22f, 0.0f, true, true, true});
                }
            } else if (ci.kind == sim::ItemKind::VoidBomb && (curr.frame % 4u == 0u)) {
                spawn_particle(VfxParticle{
                    Vec3f{ip.x + 0.14f, ip.y + 0.45f, 0.0f},
                    Vec3f{next_signed() * 2.4f, 2.8f + next_unit() * 2.0f, next_signed() * 1.0f},
                    {1.0f, 0.62f, 0.14f}, 0.070f, 0.0f, 0.18f, -6.0f, true, true, true});
            }
        }
    }
}

void VfxSystem::tick(float dt_sec) noexcept {
    if (!std::isfinite(dt_sec) || dt_sec <= 0.0f) {
        return;
    }
    const float dt = std::min(dt_sec, 0.05f);

    for (VfxParticle& p : particles_) {
        if (!p.active) {
            continue;
        }
        p.age += dt;
        if (p.age >= p.lifetime) {
            p.active = false;
            continue;
        }
        p.vel.y += p.gravity * dt;
        const float drag = std::max(0.0f, 1.0f - (p.streak ? 4.2f : 5.5f) * dt);
        p.vel.x *= drag;
        p.vel.y *= drag;
        p.vel.z *= drag;
        p.pos.x += p.vel.x * dt;
        p.pos.y += p.vel.y * dt;
        p.pos.z += p.vel.z * dt;
    }

    for (VfxRing& r : rings_) {
        if (!r.active) {
            continue;
        }
        r.age += dt;
        if (r.age >= r.lifetime) {
            r.active = false;
        }
    }

    for (VfxKoFlare& kf : ko_flares_) {
        if (!kf.active) {
            continue;
        }
        kf.age += dt;
        if (kf.age >= kf.lifetime) {
            kf.active = false;
        }
    }

    for (VfxFighterTrail& tr : trails_) {
        std::size_t write = 0u;
        for (std::size_t read = 0u; read < tr.count && read < kMaxTrailPoints; ++read) {
            VfxTrailPoint pt = tr.points[read];
            pt.age += dt;
            if (pt.active && pt.age < tr.max_age) {
                tr.points[write++] = pt;
            }
        }
        for (std::size_t k = write; k < kMaxTrailPoints; ++k) {
            tr.points[k].active = false;
            tr.points[k].age = 0.0f;
        }
        tr.count = write;
    }
}

std::size_t VfxSystem::active_particle_count() const noexcept {
    std::size_t n = 0u;
    for (const VfxParticle& p : particles_) {
        if (p.active) {
            ++n;
        }
    }
    return n;
}

std::size_t VfxSystem::active_ring_count() const noexcept {
    std::size_t n = 0u;
    for (const VfxRing& r : rings_) {
        if (r.active) {
            ++n;
        }
    }
    return n;
}

std::size_t VfxSystem::active_ko_flare_count() const noexcept {
    std::size_t n = 0u;
    for (const VfxKoFlare& kf : ko_flares_) {
        if (kf.active) {
            ++n;
        }
    }
    return n;
}

std::size_t VfxSystem::active_trail_point_count(std::size_t slot) const noexcept {
    if (slot >= sim::kMaxPlayers) {
        return 0u;
    }
    return trails_[slot].count;
}

}  // namespace edgecase::app

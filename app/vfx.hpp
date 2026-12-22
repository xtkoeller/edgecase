#pragma once

#include "app/camera.hpp"
#include "sim/rules.hpp"
#include "sim/state.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace edgecase::app {

inline constexpr bool kDefaultVfxEnabled = true;

[[nodiscard]] constexpr bool should_clear_vfx_on_transition(
    bool in_preview,
    bool prev_in_preview,
    bool req_step_back,
    bool stage_changed,
    bool mode_changed,
    bool frame_rewound) noexcept {
    return (in_preview && !prev_in_preview) ||
           req_step_back ||
           stage_changed ||
           mode_changed ||
           frame_rewound;
}

struct VfxParticle {
    Vec3f pos{};
    Vec3f vel{};
    std::array<float, 3> color{1.0f, 1.0f, 1.0f};
    float size{0.08f};
    float age{0.0f};
    float lifetime{0.25f};
    float gravity{0.0f};
    bool additive{false};
    bool streak{false};
    bool active{false};
};

struct VfxRing {
    Vec3f pos{};
    Vec3f normal{0.0f, 1.0f, 0.0f};
    std::array<float, 3> color{1.0f, 1.0f, 1.0f};
    float start_radius{0.20f};
    float end_radius{1.00f};
    float age{0.0f};
    float lifetime{0.22f};
    bool additive{true};
    bool active{false};
};

struct VfxKoFlare {
    Vec3f origin{};
    Vec3f dir{0.0f, 1.0f, 0.0f};
    std::array<float, 3> color{1.0f, 1.0f, 1.0f};
    float length{14.0f};
    float width{2.2f};
    float age{0.0f};
    float lifetime{0.45f};
    bool active{false};
};

struct VfxTrailPoint {
    Vec3f pos{};
    float age{0.0f};
    bool active{false};
};

struct VfxFighterTrail {
    static constexpr std::size_t kCapacity = 6;
    std::array<VfxTrailPoint, kCapacity> points{};
    std::size_t count{0};
    std::array<float, 3> color{0.133f, 0.827f, 0.933f};
    float max_age{0.10f};
    uint16_t last_move_id{0};
    int8_t last_facing{0};
};

class VfxSystem {
public:
    static constexpr std::size_t kMaxParticles = 192;
    static constexpr std::size_t kMaxRings = 32;
    static constexpr std::size_t kMaxKoFlares = 6;
    static constexpr std::size_t kMaxTrailPoints = VfxFighterTrail::kCapacity;

    VfxSystem() noexcept = default;

    void clear() noexcept;

    void on_state_step(
        const sim::GameState& prev,
        const sim::GameState& curr,
        const sim::SimRules& rules,
        const std::array<uint8_t, sim::kMaxPlayers>& color_slots) noexcept;

    void tick(float dt_sec) noexcept;

    [[nodiscard]] const std::array<VfxParticle, kMaxParticles>& particles() const noexcept { return particles_; }
    [[nodiscard]] const std::array<VfxRing, kMaxRings>& rings() const noexcept { return rings_; }
    [[nodiscard]] const std::array<VfxKoFlare, kMaxKoFlares>& ko_flares() const noexcept { return ko_flares_; }
    [[nodiscard]] const std::array<VfxFighterTrail, sim::kMaxPlayers>& trails() const noexcept { return trails_; }

    [[nodiscard]] std::size_t active_particle_count() const noexcept;
    [[nodiscard]] std::size_t active_ring_count() const noexcept;
    [[nodiscard]] std::size_t active_ko_flare_count() const noexcept;
    [[nodiscard]] std::size_t active_trail_point_count(std::size_t slot) const noexcept;

private:
    [[nodiscard]] float next_unit() noexcept;
    [[nodiscard]] float next_signed() noexcept;

    [[nodiscard]] VfxParticle& alloc_particle() noexcept;
    [[nodiscard]] VfxRing& alloc_ring() noexcept;
    [[nodiscard]] VfxKoFlare& alloc_ko_flare() noexcept;

    void spawn_particle(const VfxParticle& p) noexcept;
    void spawn_ring(const VfxRing& r) noexcept;
    void spawn_ko_flare(const VfxKoFlare& f) noexcept;
    void clear_trail(std::size_t slot) noexcept;
    void push_trail_point(
        std::size_t slot,
        Vec3f pos,
        std::array<float, 3> color,
        uint16_t move_id,
        int8_t facing) noexcept;

    std::array<VfxParticle, kMaxParticles> particles_{};
    std::array<VfxRing, kMaxRings> rings_{};
    std::array<VfxKoFlare, kMaxKoFlares> ko_flares_{};
    std::array<VfxFighterTrail, sim::kMaxPlayers> trails_{};
    uint32_t rng_state_{0x6C8E9CF5u};
    std::size_t particle_cursor_{0};
    std::size_t ring_cursor_{0};
    std::size_t flare_cursor_{0};
};

}  // namespace edgecase::app

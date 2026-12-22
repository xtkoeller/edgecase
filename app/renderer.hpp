#pragma once

#include "app/camera.hpp"
#include "sim/rules.hpp"
#include "sim/skeleton.hpp"
#include "sim/state.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace edgecase::app {

struct RenderOverlays {
    bool show_hitboxes{false};
    bool show_hurtboxes{false};
    bool show_bones{false};
    bool show_ecb_and_ledge{false};
    bool show_velocity_vectors{false};
    bool show_blast_zones{false};
};

struct EditorVisualHighlights {
    int selected_platform{-1};
    int selected_hurtbox{-1};
    int selected_hitbox{-1};
    bool show_launch_arrows{true};

    // Animation Studio highlights: 3D pivot gizmo & keyframe onion skinning.
    int selected_bone{-1};
    sim::Angle16 selected_bone_ry{0};
    sim::Angle16 selected_bone_rz{0};
    int hovered_gizmo_axis{0};
    int active_gizmo_axis{0};
    bool show_bone_gizmo{false};
    bool show_onion_skin{false};
    bool has_onion_prev{false};
    sim::SkeletonWorldPose onion_prev_pose{};
    bool has_onion_next{false};
    sim::SkeletonWorldPose onion_next_pose{};

    // Non-wrapping preview pose override used while paused/scrubbing looping clips in Animation Studio.
    bool override_p0_pose{false};
    sim::SkeletonWorldPose p0_override_pose{};

    // Milestone 3.1: Selectable player color swatches (defaults 0..5 match legacy P1..P6 palette).
    std::array<uint8_t, sim::kMaxPlayers> player_color_slots{0u, 1u, 2u, 3u, 4u, 5u};
};

struct RenderBoneTransform {
    Vec3f pos{};
    // Row-major orthonormal 3x3 rotation matrix.
    std::array<float, 9> rot{
        1.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 1.0f,
    };
};

struct RenderSkeletonPose {
    Vec3f root_pos{};
    std::array<RenderBoneTransform, sim::kBoneCount> bones{};
    bool snapped{false};
};

[[nodiscard]] RenderSkeletonPose interpolate_fighter_pose(
    const sim::FighterState& prev,
    const sim::FighterState& curr,
    const sim::SimRules& rules,
    float alpha) noexcept;

[[nodiscard]] Vec3f interpolate_projectile_pos(
    const sim::ProjectileState& prev,
    const sim::ProjectileState& curr,
    float alpha) noexcept;

struct MeshVertex {
    float px{0.0f};
    float py{0.0f};
    float pz{0.0f};
    float nx{0.0f};
    float ny{0.0f};
    float nz{0.0f};
};

[[nodiscard]] std::vector<MeshVertex> build_unit_box_mesh();
[[nodiscard]] std::vector<MeshVertex> build_unit_prism_mesh();
[[nodiscard]] std::vector<MeshVertex> build_unit_sphere_mesh();
[[nodiscard]] std::vector<MeshVertex> build_unit_octa_mesh();

[[nodiscard]] std::array<float, 4> player_accent_color(std::size_t slot) noexcept;

class TelemetryRenderer {
public:
    TelemetryRenderer() noexcept = default;
    ~TelemetryRenderer();

    TelemetryRenderer(const TelemetryRenderer&) = delete;
    TelemetryRenderer& operator=(const TelemetryRenderer&) = delete;

    [[nodiscard]] bool init();
    void shutdown();

    void render(
        const sim::GameState& state,
        const sim::SimRules& rules,
        const SmashCamera& camera,
        int viewport_w,
        int viewport_h,
        const RenderOverlays& overlays,
        uint32_t render_tick,
        const EditorVisualHighlights& highlights = {});

    void render(
        const sim::GameState& prev_state,
        const sim::GameState& curr_state,
        float interp_alpha,
        const sim::SimRules& rules,
        const SmashCamera& camera,
        int viewport_w,
        int viewport_h,
        const RenderOverlays& overlays,
        uint32_t render_tick,
        const EditorVisualHighlights& highlights = {});

private:
    struct Mesh {
        uint32_t vao{0};
        uint32_t vbo{0};
        int vertex_count{0};
    };

    struct LineVertex {
        float x{0.0f};
        float y{0.0f};
        float z{0.0f};
        float r{1.0f};
        float g{1.0f};
        float b{1.0f};
        float a{1.0f};
    };

    struct SolidDraw {
        const Mesh* mesh{nullptr};
        Mat4 model{};
        std::array<float, 3> base_color{0.15f, 0.22f, 0.30f};
        std::array<float, 3> rim_color{0.2f, 0.8f, 0.95f};
        float alpha{1.0f};
    };

    void push_line(
        std::vector<LineVertex>& target,
        Vec3f a, Vec3f b,
        float r, float g, float bl, float al = 1.0f);
    void push_rect_xy(
        std::vector<LineVertex>& target,
        float x0, float y0, float x1, float y1, float z,
        float r, float g, float b, float a = 1.0f);
    void push_circle_xy(
        std::vector<LineVertex>& target,
        float cx, float cy, float z, float radius, int segments,
        float r, float g, float b, float a = 1.0f);
    void push_circle_xz(
        std::vector<LineVertex>& target,
        float cx, float cy, float cz, float radius, int segments,
        float r, float g, float b, float a = 1.0f);
    void push_arrow_xy(
        std::vector<LineVertex>& target,
        Vec3f start, float dx, float dy,
        float r, float g, float b, float a = 1.0f);
    void push_ring_3d(
        std::vector<LineVertex>& target,
        Vec3f center, Vec3f axis_u, Vec3f axis_v, float radius, int segments,
        float r, float g, float b, float a = 1.0f);
    void push_ghost_pose(
        const sim::SkeletonWorldPose& sp,
        float bulk,
        std::array<float, 3> tint,
        float alpha);

    void draw_solid_list(
        const std::vector<SolidDraw>& list,
        const Mat4& vp,
        Vec3f cam_pos);
    void flush_lines(
        const std::vector<LineVertex>& lines,
        const Mat4& vp);

    uint32_t solid_prog_{0};
    uint32_t line_prog_{0};
    int u_solid_vp_{-1};
    int u_solid_model_{-1};
    int u_solid_cam_{-1};
    int u_solid_base_{-1};
    int u_solid_rim_{-1};
    int u_solid_alpha_{-1};
    int u_line_vp_{-1};

    Mesh unit_box_{};
    Mesh unit_prism_{};
    Mesh unit_sphere_{};
    Mesh unit_octa_{};

    uint32_t line_vao_{0};
    uint32_t line_vbo_{0};
    std::size_t line_vbo_capacity_{0};

    std::vector<SolidDraw> opaque_solids_{};
    std::vector<SolidDraw> alpha_solids_{};
    std::vector<LineVertex> opaque_lines_{};
    std::vector<LineVertex> overlay_lines_{};
};

}  // namespace edgecase::app

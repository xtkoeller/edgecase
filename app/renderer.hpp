#pragma once

#include "app/camera.hpp"
#include "app/display_config.hpp"
#include "sim/rules.hpp"
#include "sim/skeleton.hpp"
#include "sim/state.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace edgecase::app {

class VfxSystem;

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

[[nodiscard]] bool is_two_foot_planted_state(sim::ActionState st) noexcept;

[[nodiscard]] RenderSkeletonPose interpolate_fighter_pose(
    const sim::FighterState& prev,
    const sim::FighterState& curr,
    const sim::SimRules& rules,
    float alpha,
    uint16_t idle_phase_offset = 0u,
    sim::StageId stage_id = sim::StageId::Arena) noexcept;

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
[[nodiscard]] std::vector<MeshVertex> build_unit_taper_mesh();
[[nodiscard]] std::vector<MeshVertex> build_chamfer_box_mesh(float bevel = 0.14f);
[[nodiscard]] std::vector<MeshVertex> build_bevel_slab_mesh();
[[nodiscard]] std::vector<MeshVertex> build_faceted_armor_mesh();
[[nodiscard]] std::vector<MeshVertex> build_hex_shield_mesh();
[[nodiscard]] std::vector<MeshVertex> build_unit_wedge_mesh();

// Computes vertical center and height for the dormant cooled basalt crust rendered when LavaZone hazards are OFF.
void compute_dormant_lava_crust_box(float lava_y_min, float& out_center_y, float& out_height) noexcept;

enum class StageBackdropStyle : uint8_t {
    ForgeStruts = 0,
    FloatingIsle = 1,
    SynthFins = 2,
    CitadelPillars = 3,
    BlueprintGrid = 4,
    StarshipFleet = 5,
    NeonHighway = 6,
    CalderaVolcano = 7,
    CascadeCanyon = 8,
};

enum class StageGridStyle : uint8_t {
    None = 0,
    TechSquare = 1,
    HexSynth = 2,
    Blueprint = 3,
};

struct StageVisualTheme {
    std::array<float, 3> clear_color{0.027f, 0.043f, 0.067f};
    std::array<float, 3> sky_zenith{0.020f, 0.032f, 0.054f};
    std::array<float, 3> sky_horizon{0.052f, 0.080f, 0.118f};
    std::array<float, 3> sky_abyss{0.016f, 0.026f, 0.044f};
    std::array<float, 3> sky_glow{0.10f, 0.22f, 0.34f};
    float sky_glow_strength{0.12f};
    std::array<float, 3> grid_color{0.11f, 0.16f, 0.22f};
    std::array<float, 3> deck_base{0.070f, 0.100f, 0.140f};
    std::array<float, 3> under_base{0.052f, 0.062f, 0.078f};   // Secondary architectural understructure hue
    std::array<float, 3> deck_rim{0.18f, 0.52f, 0.72f};
    std::array<float, 3> deck_trim{0.58f, 0.76f, 0.88f};
    std::array<float, 3> accent_micro{0.86f, 0.52f, 0.14f};    // Sparing decorative micro-highlight hue
    std::array<float, 3> plat_base{0.085f, 0.145f, 0.205f};
    std::array<float, 3> plat_rim{0.22f, 0.62f, 0.82f};
    std::array<float, 3> plat_rail{0.34f, 0.72f, 0.88f};
    std::array<float, 3> ledge_default{0.18f, 0.72f, 0.84f};
    std::array<float, 3> key_light_dir{0.378f, 0.738f, 0.558f};  // Normalized per-stage directional key light
    std::array<float, 3> key_light_color{1.00f, 0.98f, 0.96f};
    std::array<float, 3> bounce_color{0.16f, 0.22f, 0.30f};
    StageBackdropStyle backdrop_style{StageBackdropStyle::BlueprintGrid};
    StageGridStyle bg_grid_style{StageGridStyle::Blueprint};
};

[[nodiscard]] StageVisualTheme stage_visual_theme_for(sim::StageId id) noexcept;
[[nodiscard]] bool stage_matches_canonical_layout(sim::StageId id, const sim::StageDef& stage) noexcept;
[[nodiscard]] bool mat4_has_positive_det3(const Mat4& m) noexcept;
void resolve_stage_submesh_material(
    uint8_t role_raw,
    const StageVisualTheme& theme,
    const std::array<float, 3>& custom_base,
    const std::array<float, 3>& custom_rim,
    const std::array<float, 3>* override_trim,
    std::array<float, 3>& out_base,
    std::array<float, 3>& out_rim) noexcept;
[[nodiscard]] constexpr float waterfall_streak_render_z() noexcept { return -0.38f; }
[[nodiscard]] constexpr bool should_draw_legacy_solid_box_wireframe(bool use_canonical_arch) noexcept {
    return !use_canonical_arch;
}

struct FighterDropShadow {
    bool valid{false};
    float world_x{0.0f};
    float world_y{0.0f};
    float slope_angle_rad{0.0f};
    float radius_x{0.0f};
    float radius_z{0.0f};
    float alpha{0.0f};
};

[[nodiscard]] FighterDropShadow compute_fighter_drop_shadow(
    const sim::StageDef& stage,
    float fighter_x,
    float fighter_y,
    float base_radius_x,
    float base_radius_z) noexcept;

struct BloomFboDims {
    bool valid{false};
    int full_w{0};
    int full_h{0};
    int half_w{0};
    int half_h{0};
};

[[nodiscard]] BloomFboDims compute_bloom_fbo_dims(int viewport_w, int viewport_h) noexcept;
[[nodiscard]] bool should_attempt_bloom_fbo_alloc(
    int viewport_w,
    int viewport_h,
    int last_failed_w,
    int last_failed_h) noexcept;

enum class ProjectileVisualStyle : uint8_t {
    CyberCrystal = 0,  // Vanguard (Base) — faceted glowing crystal + dual orthogonal rings
    PlasmaDart = 1,    // Striker (Rushdown) — elongated forward-aimed plasma bolt + tail ring
    LaserLance = 2,    // Blitz (Spacie) — razor-thin twin-fin high-speed energy lance
    SeismicCore = 3,   // Titan (Heavy) — dense spinning armored core + orbiting gyro ring
    VortexStar = 4,      // Zephyr (Floaty) — twin crossed spinning star blades + outer halo
    PsiOrb = 5,          // Esper (Psychic) — geodesic emerald psychic orb + orbiting halo ring
    ArchitectPellet = 6, // Civic (Architect) — faceted electric chartreuse energy slingshot pellet
    FluxPrism = 7,       // Fluxo (Modular Prism Exo-Shifter) — tri-stance faceted prism projectiles
};

[[nodiscard]] ProjectileVisualStyle projectile_visual_style_for(
    sim::CharacterId cid,
    sim::AnimStyle anim_style) noexcept;

enum class BackdropShape : uint8_t {
    ChamferBox = 0,
    FacetedArmor = 1,
    Taper = 2,
    Octa = 3,
    Ring = 4,
    Monolith = 5,
    Spire = 6,
    Cruiser = 7,
};

struct BackdropElement {
    BackdropShape shape{BackdropShape::ChamferBox};
    Vec3f pos{};
    Vec3f scale{1.0f, 1.0f, 1.0f};
    float rot_x{0.0f};
    float rot_y{0.0f};
    float rot_z{0.0f};
    std::array<float, 3> base_color{0.10f, 0.14f, 0.20f};
    std::array<float, 3> rim_color{0.22f, 0.62f, 0.86f};
    float alpha{1.0f};
    float emissive{0.10f};
    float fog_weight{0.72f};
    uint8_t ring_segments{40u};
};

[[nodiscard]] std::vector<BackdropElement> compute_stage_backdrop_elements(
    sim::StageId id,
    float anim_time_sec);

enum class HeadAccessory : uint8_t {
    Crest = 0,
    SweptFin = 1,
    TwinEars = 2,
    RoundBody = 3,
    HeavyHorns = 4,
    SiegeCrown = 5,
    CyberCap = 6,
    HardHat = 7,
    HydroFins = 8,
    BioPetals = 9,
    PyroHorns = 10,
};

struct FighterSilhouetteSpec {
    float torso_rx{0.28f};
    float torso_rz{0.33f};
    float chest_rx{0.36f};
    float chest_rz{0.46f};
    float upper_arm_r{0.13f};
    float forearm_r{0.12f};
    float hand_scale{0.22f};  // Full world diameter/extent at mod = 1.0
    bool hand_boxy{false};
    float thigh_r{0.15f};
    float shin_r{0.13f};
    float foot_len{0.30f};    // Full world length/height/width at mod = 1.0
    float foot_h{0.13f};
    float foot_w{0.16f};
    bool foot_round{false};
    float head_sx{0.33f};
    float head_sy{0.33f};
    float head_sz{0.31f};
    float visor_w{0.26f};
    float visor_h{0.09f};
    float shoulder_pad_scale{0.17f};
    bool knee_guard{false};
    bool has_tail{false};
    bool round_core{false};
    HeadAccessory accessory{HeadAccessory::Crest};
};

struct RoundCoreLayout {
    float core_offset_y{0.0f};
    float radius_x{0.0f};
    float radius_y{0.0f};
    float radius_z{0.0f};
    float visor_center_x{0.0f};
    float visor_rel_y{0.0f};
    float visor_depth_x{0.0f};
};

[[nodiscard]] FighterSilhouetteSpec fighter_silhouette_for(sim::AnimStyle style) noexcept;
[[nodiscard]] RoundCoreLayout compute_round_core_layout(const FighterSilhouetteSpec& sil, float mod) noexcept;
[[nodiscard]] Vec3f clamp_round_core_floating_hand(
    Vec3f chest_pos,
    Vec3f raw_hand_pos,
    Vec3f side_axis,
    float side_sign,
    float orb_radius,
    float clearance_pad = 0.16f) noexcept;
[[nodiscard]] std::array<float, 3> fighter_hand_draw_scale(const FighterSilhouetteSpec& sil, float mod) noexcept;
[[nodiscard]] std::array<float, 3> fighter_foot_draw_scale(const FighterSilhouetteSpec& sil, float mod) noexcept;

// Computes the unscaled orthonormal built-in blaster frame (applying holstered pitch before part scaling)
// and transforms blaster-local points (e.g. muzzle tip) into world space.
[[nodiscard]] RenderBoneTransform compute_builtin_blaster_transform(
    const RenderBoneTransform& anchor_bt,
    Vec3f jitter,
    float mod,
    bool holstered) noexcept;
[[nodiscard]] Vec3f transform_bone_local_point(
    const RenderBoneTransform& bt,
    Vec3f local_pt) noexcept;

[[nodiscard]] std::array<float, 4> player_accent_color(std::size_t slot) noexcept;
[[nodiscard]] std::array<float, 4> character_signature_accent(sim::CharacterId cid) noexcept;

class TelemetryRenderer {
public:
    static constexpr std::size_t kPortraitCount = sim::kBuiltInCharacterCount;
    static constexpr std::size_t kFighterMeshKitCount = static_cast<std::size_t>(sim::AnimStyle::FluxPyro) + 1u;
    static constexpr std::size_t kBuiltInArchetypeCount = kFighterMeshKitCount;
    static constexpr std::size_t kStageThumbCount = 8u;

    TelemetryRenderer() noexcept = default;
    ~TelemetryRenderer();

    TelemetryRenderer(const TelemetryRenderer&) = delete;
    TelemetryRenderer& operator=(const TelemetryRenderer&) = delete;

    [[nodiscard]] bool init();
    void shutdown();

    // Offscreen GPU thumbnail textures rendered once during init() using standard
    // OpenGL bottom-left UV orientation: ImGui callers pass uv0=(0,1), uv1=(1,0).
    [[nodiscard]] uint32_t fighter_portrait_gl_tex(sim::CharacterId cid) const noexcept;
    [[nodiscard]] uint32_t stage_thumb_gl_tex(sim::StageId sid) const noexcept;
    [[nodiscard]] bool thumbnails_ready() const noexcept { return thumbnails_ready_; }

    void render(
        const sim::GameState& state,
        const sim::SimRules& rules,
        const ArenaCamera& camera,
        int viewport_w,
        int viewport_h,
        const RenderOverlays& overlays,
        uint32_t render_tick,
        const EditorVisualHighlights& highlights = {},
        const VfxSystem* vfx = nullptr,
        float anim_time_sec = 0.0f);

    void render(
        const sim::GameState& prev_state,
        const sim::GameState& curr_state,
        float interp_alpha,
        const sim::SimRules& rules,
        const ArenaCamera& camera,
        int viewport_w,
        int viewport_h,
        const RenderOverlays& overlays,
        uint32_t render_tick,
        const EditorVisualHighlights& highlights = {},
        const VfxSystem* vfx = nullptr,
        float anim_time_sec = 0.0f);

    void render(
        const sim::GameState& prev_state,
        const sim::GameState& curr_state,
        float interp_alpha,
        const sim::SimRules& rules,
        const ArenaCamera& camera,
        const PresentationViewport& pv,
        const RenderOverlays& overlays,
        uint32_t render_tick,
        const EditorVisualHighlights& highlights = {},
        const VfxSystem* vfx = nullptr,
        float anim_time_sec = 0.0f);

private:
    struct Mesh {
        uint32_t vao{0};
        uint32_t vbo{0};
        int vertex_count{0};
    };

    struct GpuSculptedSubMesh {
        Mesh mesh{};
        uint8_t role{0u};  // Matches ArmorMaterialRole: 0=Obsidian, 1=Accent, 2=Emissive
        float spec_strength{0.82f};
        float emissive{0.0f};
    };

    struct GpuArchetypeKit {
        std::vector<GpuSculptedSubMesh> head{};
        std::vector<GpuSculptedSubMesh> head_accessory{};
        std::vector<GpuSculptedSubMesh> chest{};
        std::vector<GpuSculptedSubMesh> back_gear{};
        std::vector<GpuSculptedSubMesh> pelvis{};
        std::vector<GpuSculptedSubMesh> tail{};
        std::vector<GpuSculptedSubMesh> pauldron_l{};
        std::vector<GpuSculptedSubMesh> pauldron_r{};
        std::vector<GpuSculptedSubMesh> upper_arm{};
        std::vector<GpuSculptedSubMesh> forearm{};
        std::vector<GpuSculptedSubMesh> hand{};
        std::vector<GpuSculptedSubMesh> thigh{};
        std::vector<GpuSculptedSubMesh> knee_guard{};
        std::vector<GpuSculptedSubMesh> shin{};
        std::vector<GpuSculptedSubMesh> foot{};
    };

    struct GpuItemKit {
        std::vector<GpuSculptedSubMesh> parts{};
        std::array<float, 3> accent_rgb{0.34f, 0.38f, 0.44f};
        std::array<float, 3> emissive_rgb{1.0f, 1.0f, 1.0f};
    };

    struct GpuStageSubMesh {
        Mesh mesh{};
        uint8_t role{0u};
        std::array<float, 3> custom_base{0.15f, 0.15f, 0.18f};
        std::array<float, 3> custom_rim{0.80f, 0.85f, 0.95f};
        float spec_strength{0.68f};
        float emissive{0.0f};
        float facet_contrast{0.48f};
        float bloom_boost{0.0f};
        float alpha{1.0f};
        bool additive{false};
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
        float spec_strength{0.55f};
        float emissive{0.0f};
        float fog_weight{0.0f};
        float facet_contrast{0.0f};
        float bloom_boost{1.0f};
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
        Vec3f cam_pos,
        const StageVisualTheme& theme);
    void flush_lines(
        const std::vector<LineVertex>& lines,
        const Mat4& vp);
    void flush_colored_tris(
        const std::vector<LineVertex>& tris,
        const Mat4& vp);
    void destroy_bloom_targets() noexcept;
    [[nodiscard]] bool ensure_bloom_targets(int viewport_w, int viewport_h);
    void destroy_thumbnails() noexcept;
    void generate_thumbnails();
    void render_scene(
        const sim::GameState& prev_state,
        const sim::GameState& curr_state,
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
        sim::CharacterId portrait_cid);

    uint32_t solid_prog_{0};
    uint32_t line_prog_{0};
    uint32_t sky_prog_{0};
    uint32_t blur_prog_{0};
    uint32_t composite_prog_{0};
    int u_solid_vp_{-1};
    int u_solid_model_{-1};
    int u_solid_cam_{-1};
    int u_solid_base_{-1};
    int u_solid_rim_{-1};
    int u_solid_alpha_{-1};
    int u_solid_spec_{-1};
    int u_solid_emissive_{-1};
    int u_solid_fog_weight_{-1};
    int u_solid_sky_zenith_{-1};
    int u_solid_sky_horizon_{-1};
    int u_solid_sky_abyss_{-1};
    int u_solid_key_dir_{-1};
    int u_solid_key_col_{-1};
    int u_solid_bounce_col_{-1};
    int u_solid_facet_contrast_{-1};
    int u_solid_bloom_boost_{-1};
    int u_line_vp_{-1};
    int u_sky_zenith_{-1};
    int u_sky_horizon_{-1};
    int u_sky_abyss_{-1};
    int u_sky_glow_{-1};
    int u_sky_glow_strength_{-1};
    int u_blur_tex_{-1};
    int u_blur_texel_{-1};
    int u_comp_scene_{-1};
    int u_comp_bloom_{-1};
    int u_comp_strength_{-1};

    bool bloom_ready_{false};
    bool bloom_use_msaa_{false};
    bool bloom_logged_fallback_{false};
    int fbo_w_{0};
    int fbo_h_{0};
    int half_w_{0};
    int half_h_{0};
    int bloom_failed_w_{0};
    int bloom_failed_h_{0};
    uint32_t empty_vao_{0};
    uint32_t msaa_fbo_{0};
    uint32_t msaa_color_rbo_{0};
    uint32_t msaa_bright_rbo_{0};
    uint32_t msaa_depth_rbo_{0};
    uint32_t resolve_fbo_{0};
    uint32_t scene_color_tex_{0};
    uint32_t scene_bright_tex_{0};
    uint32_t resolve_depth_rbo_{0};
    std::array<uint32_t, 2> bloom_fbo_{0u, 0u};
    std::array<uint32_t, 2> bloom_tex_{0u, 0u};

    Mesh unit_box_{};
    Mesh unit_prism_{};
    Mesh unit_sphere_{};
    Mesh unit_octa_{};
    Mesh unit_taper_{};
    Mesh chamfer_box_{};
    Mesh bevel_slab_{};
    Mesh faceted_armor_{};
    Mesh hex_shield_{};
    Mesh unit_wedge_{};
    Mesh backdrop_monolith_{};
    Mesh backdrop_spire_{};
    Mesh backdrop_cruiser_{};

    std::array<GpuArchetypeKit, kBuiltInArchetypeCount> fighter_kits_{};
    std::array<std::vector<GpuSculptedSubMesh>, kBuiltInArchetypeCount> copied_gear_round_{};
    std::array<std::vector<GpuSculptedSubMesh>, kBuiltInArchetypeCount> copied_gear_std_{};
    std::array<uint32_t, kPortraitCount> fighter_portrait_tex_{};
    std::array<uint32_t, kStageThumbCount> stage_thumb_tex_{};
    bool thumbnails_ready_{false};
    std::array<GpuItemKit, sim::kItemKindCount> item_kits_{};
    std::array<std::vector<GpuStageSubMesh>, 9> stage_arch_kits_{};
    std::vector<GpuStageSubMesh> platform_endcap_kit_{};
    std::vector<GpuStageSubMesh> platform_arch_truss_kit_{};
    std::vector<GpuStageSubMesh> ledge_cap_kit_{};
    std::array<std::vector<GpuStageSubMesh>, 6> hazard_kits_{};

    uint32_t line_vao_{0};
    uint32_t line_vbo_{0};
    std::size_t line_vbo_capacity_{0};

    std::vector<SolidDraw> opaque_solids_{};
    std::vector<SolidDraw> alpha_solids_{};
    std::vector<SolidDraw> additive_solids_{};
    std::vector<LineVertex> opaque_lines_{};
    std::vector<LineVertex> additive_lines_{};
    std::vector<LineVertex> additive_tris_{};
    std::vector<LineVertex> overlay_lines_{};
};

}  // namespace edgecase::app

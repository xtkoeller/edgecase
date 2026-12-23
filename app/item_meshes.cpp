#include "app/item_meshes.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace edgecase::app {

namespace {

constexpr float kPi = 3.14159265358979323846f;

struct V3 {
    float x{0.0f};
    float y{0.0f};
    float z{0.0f};
};

[[nodiscard]] V3 v_add(V3 a, V3 b) noexcept { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
[[nodiscard]] V3 v_sub(V3 a, V3 b) noexcept { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
[[nodiscard]] V3 v_scale(V3 v, float s) noexcept { return {v.x * s, v.y * s, v.z * s}; }
[[nodiscard]] float v_dot(V3 a, V3 b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }
[[nodiscard]] V3 v_cross(V3 a, V3 b) noexcept {
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x,
    };
}
[[nodiscard]] V3 v_norm(V3 v) noexcept {
    const float len = std::sqrt(v_dot(v, v));
    if (len < 1e-6f) {
        return {0.0f, 1.0f, 0.0f};
    }
    return {v.x / len, v.y / len, v.z / len};
}

[[nodiscard]] V3 rot_xyz(V3 p, float rx, float ry, float rz) noexcept {
    // Rotate X -> Y -> Z
    if (rx != 0.0f) {
        const float c = std::cos(rx), s = std::sin(rx);
        p = {p.x, p.y * c - p.z * s, p.y * s + p.z * c};
    }
    if (ry != 0.0f) {
        const float c = std::cos(ry), s = std::sin(ry);
        p = {p.x * c + p.z * s, p.y, -p.x * s + p.z * c};
    }
    if (rz != 0.0f) {
        const float c = std::cos(rz), s = std::sin(rz);
        p = {p.x * c - p.y * s, p.x * s + p.y * c, p.z};
    }
    return p;
}

void push_tri(std::vector<MeshVertex>& out, V3 a, V3 b, V3 c, V3 outward_ref) {
    V3 n = v_cross(v_sub(b, a), v_sub(c, a));
    const float area2 = v_dot(n, n);
    if (area2 < 1e-10f) {
        return;
    }
    if (v_dot(n, outward_ref) < 0.0f) {
        std::swap(b, c);
        n = v_scale(n, -1.0f);
    }
    n = v_norm(n);
    out.push_back(MeshVertex{a.x, a.y, a.z, n.x, n.y, n.z});
    out.push_back(MeshVertex{b.x, b.y, b.z, n.x, n.y, n.z});
    out.push_back(MeshVertex{c.x, c.y, c.z, n.x, n.y, n.z});
}

void push_quad(std::vector<MeshVertex>& out, V3 a, V3 b, V3 c, V3 d, V3 outward_ref) {
    push_tri(out, a, b, c, outward_ref);
    push_tri(out, a, c, d, outward_ref);
}

// Appends a transformed flat-shaded box centered at `center` with half-extents `he` and Euler rotation `rot`.
void add_box(std::vector<MeshVertex>& out, V3 center, V3 he, V3 rot = {}) {
    auto xf = [&](float sx, float sy, float sz) {
        return v_add(center, rot_xyz({sx * he.x, sy * he.y, sz * he.z}, rot.x, rot.y, rot.z));
    };
    const V3 v000 = xf(-1, -1, -1), v100 = xf(1, -1, -1), v110 = xf(1, 1, -1), v010 = xf(-1, 1, -1);
    const V3 v001 = xf(-1, -1, 1), v101 = xf(1, -1, 1), v111 = xf(1, 1, 1), v011 = xf(-1, 1, 1);
    auto rn = [&](V3 n) { return rot_xyz(n, rot.x, rot.y, rot.z); };
    push_quad(out, v100, v101, v111, v110, rn({1, 0, 0}));
    push_quad(out, v001, v000, v010, v011, rn({-1, 0, 0}));
    push_quad(out, v010, v110, v111, v011, rn({0, 1, 0}));
    push_quad(out, v001, v101, v100, v000, rn({0, -1, 0}));
    push_quad(out, v001, v101, v111, v011, rn({0, 0, 1}));
    push_quad(out, v100, v000, v010, v110, rn({0, 0, -1}));
}

// Appends a closed faceted N-gon prism / frustum along local Y from y0 (radius r0) to y1 (radius r1),
// optionally tapering cleanly to a sharp apex when r1 == 0 (or r0 == 0).
void add_prism(
    std::vector<MeshVertex>& out,
    V3 center,
    int sides,
    float y0,
    float r0_x,
    float r0_z,
    float y1,
    float r1_x,
    float r1_z,
    float yaw_off = 0.0f,
    V3 rot = {}) {
    auto xf = [&](V3 p) { return v_add(center, rot_xyz(p, rot.x, rot.y, rot.z)); };
    const V3 c_mid = xf({0.0f, 0.5f * (y0 + y1), 0.0f});
    const V3 cap_bot = xf({0.0f, y0, 0.0f});
    const V3 cap_top = xf({0.0f, y1, 0.0f});
    const V3 n_bot = rot_xyz({0.0f, -1.0f, 0.0f}, rot.x, rot.y, rot.z);
    const V3 n_top = rot_xyz({0.0f, 1.0f, 0.0f}, rot.x, rot.y, rot.z);

    for (int i = 0; i < sides; ++i) {
        const float a0 = yaw_off + (2.0f * kPi * static_cast<float>(i)) / static_cast<float>(sides);
        const float a1 = yaw_off + (2.0f * kPi * static_cast<float>(i + 1)) / static_cast<float>(sides);
        const V3 b0 = xf({std::cos(a0) * r0_x, y0, std::sin(a0) * r0_z});
        const V3 b1 = xf({std::cos(a1) * r0_x, y0, std::sin(a1) * r0_z});
        const V3 t0 = xf({std::cos(a0) * r1_x, y1, std::sin(a0) * r1_z});
        const V3 t1 = xf({std::cos(a1) * r1_x, y1, std::sin(a1) * r1_z});
        const V3 face_mid = v_scale(v_add(v_add(b0, b1), v_add(t0, t1)), 0.25f);
        const V3 out_ref = v_sub(face_mid, c_mid);

        if (r0_x > 1e-4f && r1_x > 1e-4f) {
            push_quad(out, b0, b1, t1, t0, out_ref);
        } else if (r0_x > 1e-4f) {
            push_tri(out, b0, b1, cap_top, out_ref);
        } else if (r1_x > 1e-4f) {
            push_tri(out, cap_bot, t1, t0, out_ref);
        }

        if (r0_x > 1e-4f) {
            push_tri(out, cap_bot, b1, b0, n_bot);
        }
        if (r1_x > 1e-4f) {
            push_tri(out, cap_top, t0, t1, n_top);
        }
    }
}

// Appends a hollow faceted N-sided ring (inner radius r_in, outer radius r_out, half-thickness hy).
void add_faceted_ring(
    std::vector<MeshVertex>& out,
    V3 center,
    int sides,
    float r_in,
    float r_out,
    float hy,
    V3 rot = {},
    float yaw_off = 0.0f) {
    auto xf = [&](V3 p) { return v_add(center, rot_xyz(p, rot.x, rot.y, rot.z)); };
    const V3 n_up = rot_xyz({0.0f, 1.0f, 0.0f}, rot.x, rot.y, rot.z);
    const V3 n_dn = rot_xyz({0.0f, -1.0f, 0.0f}, rot.x, rot.y, rot.z);

    for (int i = 0; i < sides; ++i) {
        const float a0 = yaw_off + (2.0f * kPi * static_cast<float>(i)) / static_cast<float>(sides);
        const float a1 = yaw_off + (2.0f * kPi * static_cast<float>(i + 1)) / static_cast<float>(sides);
        const float am = 0.5f * (a0 + a1);
        const V3 rad_out = rot_xyz({std::cos(am), 0.0f, std::sin(am)}, rot.x, rot.y, rot.z);
        const V3 rad_in = v_scale(rad_out, -1.0f);

        const V3 ob0 = xf({std::cos(a0) * r_out, -hy, std::sin(a0) * r_out});
        const V3 ob1 = xf({std::cos(a1) * r_out, -hy, std::sin(a1) * r_out});
        const V3 ot0 = xf({std::cos(a0) * r_out, hy, std::sin(a0) * r_out});
        const V3 ot1 = xf({std::cos(a1) * r_out, hy, std::sin(a1) * r_out});

        const V3 ib0 = xf({std::cos(a0) * r_in, -hy, std::sin(a0) * r_in});
        const V3 ib1 = xf({std::cos(a1) * r_in, -hy, std::sin(a1) * r_in});
        const V3 it0 = xf({std::cos(a0) * r_in, hy, std::sin(a0) * r_in});
        const V3 it1 = xf({std::cos(a1) * r_in, hy, std::sin(a1) * r_in});

        push_quad(out, ob0, ob1, ot1, ot0, rad_out);
        push_quad(out, ib1, ib0, it0, it1, rad_in);
        push_quad(out, it0, ot0, ot1, it1, n_up);
        push_quad(out, ob0, ib0, ib1, ob1, n_dn);
    }
}

// Appends a flat-shaded geodesic icosphere scaled by `radius` at `center`.
void add_geodesic_sphere(std::vector<MeshVertex>& out, V3 center, float radius, int subdivisions = 1) {
    const std::vector<MeshVertex> unit = build_geodesic_icosphere_mesh(subdivisions);
    for (const MeshVertex& v : unit) {
        out.push_back(MeshVertex{
            center.x + v.px * radius,
            center.y + v.py * radius,
            center.z + v.pz * radius,
            v.nx, v.ny, v.nz});
    }
}

// Appends a faceted double-pyramid diamond / octahedron stretched along Y with optional rotation.
void add_diamond(
    std::vector<MeshVertex>& out,
    V3 center,
    int sides,
    float rx,
    float rz,
    float y_bot,
    float y_mid,
    float y_top,
    V3 rot = {},
    float yaw_off = 0.0f) {
    add_prism(out, center, sides, y_mid, rx, rz, y_top, 0.0f, 0.0f, yaw_off, rot);
    add_prism(out, center, sides, y_bot, 0.0f, 0.0f, y_mid, rx, rz, yaw_off, rot);
}

// 1. DATA CRATE — Beveled octagonal obsidian cargo chest, amber equatorial & vertical energy bands, diamond clasp
ItemMeshKitData build_data_crate_kit() {
    ItemMeshKitData kit{};
    kit.accent_rgb = {0.30f, 0.34f, 0.40f};
    kit.emissive_rgb = {1.0f, 0.68f, 0.14f};  // Electric Amber #FFAA20

    SculptedSubMesh obs{};
    obs.role = ArmorMaterialRole::Obsidian;
    obs.spec_strength = 0.78f;

    SculptedSubMesh acc{};
    acc.role = ArmorMaterialRole::Accent;
    acc.spec_strength = 0.88f;

    SculptedSubMesh emi{};
    emi.role = ArmorMaterialRole::Emissive;
    emi.spec_strength = 1.0f;
    emi.emissive = 1.0f;

    // Chamfered 3-tier cargo body (base y=0.0 -> 0.80, arched bevel roof matching Sheet A)
    add_box(obs.vertices, {0.0f, 0.12f, 0.0f}, {0.38f, 0.12f, 0.30f});
    add_box(obs.vertices, {0.0f, 0.40f, 0.0f}, {0.42f, 0.24f, 0.33f});
    add_box(obs.vertices, {0.0f, 0.68f, 0.0f}, {0.37f, 0.12f, 0.29f});
    add_box(obs.vertices, {0.0f, 0.78f, 0.0f}, {0.30f, 0.04f, 0.23f});

    // Heavy armored corner bumpers & side structural ribs (4 vertical reinforced ribs)
    for (float sx : {-1.0f, 1.0f}) {
        for (float sz : {-1.0f, 1.0f}) {
            add_box(acc.vertices, {sx * 0.36f, 0.40f, sz * 0.29f}, {0.085f, 0.34f, 0.075f});
            add_box(acc.vertices, {sx * 0.32f, 0.71f, sz * 0.25f}, {0.075f, 0.08f, 0.070f}, {0.0f, 0.0f, -sx * 0.45f});
        }
        // Left & right side horizontal tie-bars
        add_box(acc.vertices, {sx * 0.42f, 0.56f, 0.0f}, {0.035f, 0.055f, 0.24f});
        add_box(acc.vertices, {sx * 0.42f, 0.24f, 0.0f}, {0.035f, 0.055f, 0.24f});
    }

    // Glowing electric-AMBER equatorial seam band & vertical center energy strap
    add_box(emi.vertices, {0.0f, 0.42f, 0.0f}, {0.438f, 0.036f, 0.348f});
    add_box(emi.vertices, {0.0f, 0.42f, 0.0f}, {0.042f, 0.405f, 0.352f});

    // Front (+Z) and Back (-Z) diamond clasp housing + blazing amber diamond lock core
    for (float sz : {-1.0f, 1.0f}) {
        add_box(acc.vertices, {0.0f, 0.42f, sz * 0.34f}, {0.115f, 0.115f, 0.035f}, {0.0f, 0.0f, kPi * 0.25f});
        add_box(emi.vertices, {0.0f, 0.42f, sz * 0.365f}, {0.072f, 0.072f, 0.028f}, {0.0f, 0.0f, kPi * 0.25f});
    }

    kit.parts.push_back(std::move(obs));
    kit.parts.push_back(std::move(acc));
    kit.parts.push_back(std::move(emi));
    return kit;
}

// 2. PRISM BLADE — Razor cyber-katana: angled pommel, winged diamond crossguard, fuller prongs, blazing cyan beveled edge
ItemMeshKitData build_prism_blade_kit() {
    ItemMeshKitData kit{};
    kit.accent_rgb = {0.26f, 0.36f, 0.46f};
    kit.emissive_rgb = {0.14f, 0.94f, 1.0f};  // Neon Cyan #20F0FF

    SculptedSubMesh obs{};
    obs.role = ArmorMaterialRole::Obsidian;
    obs.spec_strength = 0.85f;

    SculptedSubMesh acc{};
    acc.role = ArmorMaterialRole::Accent;
    acc.spec_strength = 0.92f;

    SculptedSubMesh emi{};
    emi.role = ArmorMaterialRole::Emissive;
    emi.spec_strength = 1.0f;
    emi.emissive = 1.0f;

    // Angled pommel & octagonal obsidian grip (centered at hand y = -0.06)
    add_diamond(acc.vertices, {0.0f, -0.25f, 0.0f}, 4, 0.055f, 0.042f, -0.06f, 0.0f, 0.05f);
    add_prism(obs.vertices, {0.0f, 0.0f, 0.0f}, 6, -0.22f, 0.030f, 0.026f, 0.04f, 0.034f, 0.028f);

    // Winged notched diamond crossguard + blazing cyan diamond centerpiece
    add_box(acc.vertices, {0.0f, 0.06f, 0.0f}, {0.072f, 0.072f, 0.044f}, {0.0f, 0.0f, kPi * 0.25f});
    add_box(obs.vertices, {0.11f, 0.05f, 0.0f}, {0.065f, 0.022f, 0.030f}, {0.0f, 0.0f, 0.42f});
    add_box(obs.vertices, {-0.10f, 0.05f, 0.0f}, {0.055f, 0.022f, 0.030f}, {0.0f, 0.0f, -0.38f});
    add_box(emi.vertices, {0.0f, 0.06f, 0.0f}, {0.042f, 0.042f, 0.052f}, {0.0f, 0.0f, kPi * 0.25f});

    // Stepped fuller collar + cyber prongs
    add_box(obs.vertices, {-0.015f, 0.22f, 0.0f}, {0.044f, 0.14f, 0.034f});
    add_box(emi.vertices, {0.018f, 0.20f, 0.0f}, {0.026f, 0.11f, 0.040f});
    add_box(emi.vertices, {0.065f, 0.16f, 0.0f}, {0.045f, 0.022f, 0.022f}, {0.0f, 0.0f, 0.55f});

    // Dark faceted spine core (y = 0.12 .. 1.02)
    const std::array<V3, 4> spine_b = {{{-0.055f, 0.12f, -0.022f}, {0.022f, 0.12f, -0.026f}, {0.022f, 0.12f, 0.026f}, {-0.055f, 0.12f, 0.022f}}};
    const std::array<V3, 4> spine_t = {{{-0.042f, 0.96f, -0.015f}, {0.022f, 1.04f, -0.018f}, {0.022f, 1.04f, 0.018f}, {-0.042f, 0.96f, 0.015f}}};
    const V3 spine_c{-0.015f, 0.56f, 0.0f};
    for (int f = 0; f < 4; ++f) {
        const int fn = (f + 1) % 4;
        const V3 mid = v_scale(v_add(v_add(spine_b[f], spine_b[fn]), v_add(spine_t[f], spine_t[fn])), 0.25f);
        push_quad(obs.vertices, spine_b[f], spine_b[fn], spine_t[fn], spine_t[f], v_sub(mid, spine_c));
    }
    push_quad(obs.vertices, spine_b[0], spine_b[3], spine_b[2], spine_b[1], {0, -1, 0});
    push_quad(obs.vertices, spine_t[0], spine_t[1], spine_t[2], spine_t[3], {0, 1, 0});

    // Blazing neon-CYAN beveled razor cutting edge + tanto point (y = 0.12 .. 1.18)
    const V3 e_b_l{0.020f, 0.12f, -0.024f}, e_b_r{0.020f, 0.12f, 0.024f}, e_b_tip{0.095f, 0.16f, 0.0f};
    const V3 e_m_l{0.020f, 0.96f, -0.016f}, e_m_r{0.020f, 0.96f, 0.016f}, e_m_tip{0.088f, 0.98f, 0.0f};
    const V3 blade_apex{-0.036f, 1.18f, 0.0f};  // Swept katana tip!
    const V3 blade_c{0.055f, 0.56f, 0.0f};
    push_quad(emi.vertices, e_b_l, e_b_tip, e_m_tip, e_m_l, {0.3f, 0.0f, -1.0f});
    push_quad(emi.vertices, e_b_tip, e_b_r, e_m_r, e_m_tip, {0.3f, 0.0f, 1.0f});
    push_quad(emi.vertices, e_b_r, e_b_l, e_m_l, e_m_r, {-1.0f, 0.0f, 0.0f});
    push_tri(emi.vertices, e_b_l, e_b_r, e_b_tip, {0.0f, -1.0f, 0.0f});
    // Swept point tip facets
    push_tri(emi.vertices, e_m_l, e_m_tip, blade_apex, {0.2f, 0.3f, -1.0f});
    push_tri(emi.vertices, e_m_tip, e_m_r, blade_apex, {0.2f, 0.3f, 1.0f});
    push_tri(emi.vertices, e_m_r, e_m_l, blade_apex, {-1.0f, 0.3f, 0.0f});
    // Center fuller glow strip
    add_box(emi.vertices, {-0.008f, 0.58f, 0.0f}, {0.014f, 0.34f, 0.024f});
    (void)blade_c;

    kit.parts.push_back(std::move(obs));
    kit.parts.push_back(std::move(acc));
    kit.parts.push_back(std::move(emi));
    return kit;
}

// 3. ARC BLASTER — Split dual-rail plasma hand-cannon, magenta core channel, twin swept capacitor fins
ItemMeshKitData build_arc_blaster_kit() {
    ItemMeshKitData kit{};
    kit.accent_rgb = {0.32f, 0.34f, 0.42f};
    kit.emissive_rgb = {1.0f, 0.18f, 0.65f};  // Neon Magenta #FF2AA0

    SculptedSubMesh obs{};
    obs.role = ArmorMaterialRole::Obsidian;
    obs.spec_strength = 0.84f;

    SculptedSubMesh acc{};
    acc.role = ArmorMaterialRole::Accent;
    acc.spec_strength = 0.90f;

    SculptedSubMesh emi{};
    emi.role = ArmorMaterialRole::Emissive;
    emi.spec_strength = 1.0f;
    emi.emissive = 1.0f;

    // Angled pistol grip & trigger guard
    add_box(obs.vertices, {-0.08f, -0.10f, 0.0f}, {0.068f, 0.145f, 0.056f}, {0.0f, 0.0f, 0.28f});
    add_box(acc.vertices, {-0.11f, -0.22f, 0.0f}, {0.075f, 0.028f, 0.062f}, {0.0f, 0.0f, 0.12f});
    add_box(obs.vertices, {0.04f, -0.06f, 0.0f}, {0.075f, 0.018f, 0.036f});
    add_box(obs.vertices, {0.10f, -0.01f, 0.0f}, {0.018f, 0.055f, 0.036f});

    // Main faceted obsidian receiver body
    add_box(obs.vertices, {-0.04f, 0.12f, 0.0f}, {0.22f, 0.105f, 0.082f});
    add_box(acc.vertices, {-0.02f, 0.21f, 0.0f}, {0.19f, 0.032f, 0.066f});
    add_box(obs.vertices, {-0.23f, 0.11f, 0.0f}, {0.055f, 0.082f, 0.068f}, {0.0f, 0.0f, -0.22f});

    // Split dual-rail forward barrel forks (+X muzzle)
    add_box(obs.vertices, {0.33f, 0.195f, 0.0f}, {0.22f, 0.044f, 0.070f});
    add_box(acc.vertices, {0.35f, 0.235f, 0.0f}, {0.19f, 0.018f, 0.052f});
    add_box(obs.vertices, {0.31f, 0.048f, 0.0f}, {0.20f, 0.038f, 0.064f});

    // Exposed glowing MAGENTA plasma accelerator channel + side core slits + glowing muzzle core
    add_box(emi.vertices, {0.29f, 0.122f, 0.0f}, {0.19f, 0.032f, 0.044f});
    add_box(emi.vertices, {0.50f, 0.122f, 0.0f}, {0.036f, 0.042f, 0.048f});
    add_box(emi.vertices, {-0.02f, 0.125f, 0.0f}, {0.095f, 0.026f, 0.088f});

    // Twin swept-back magenta holographic capacitor fins on top slide (matching Sheet A!)
    for (float sz : {-1.0f, 1.0f}) {
        add_box(emi.vertices, {-0.10f, 0.285f, sz * 0.046f}, {0.082f, 0.055f, 0.016f}, {0.0f, 0.0f, -0.58f});
    }

    kit.parts.push_back(std::move(obs));
    kit.parts.push_back(std::move(acc));
    kit.parts.push_back(std::move(emi));
    return kit;
}

// 4. PULSE MINE — 6-petal chamfered hexagonal obsidian skirt, double crimson glow ring, central pyramid spike
ItemMeshKitData build_pulse_mine_kit() {
    ItemMeshKitData kit{};
    kit.accent_rgb = {0.28f, 0.30f, 0.36f};
    kit.emissive_rgb = {1.0f, 0.16f, 0.22f};  // Crimson Red #FF2838

    SculptedSubMesh obs{};
    obs.role = ArmorMaterialRole::Obsidian;
    obs.spec_strength = 0.80f;

    SculptedSubMesh acc{};
    acc.role = ArmorMaterialRole::Accent;
    acc.spec_strength = 0.88f;

    SculptedSubMesh emi{};
    emi.role = ArmorMaterialRole::Emissive;
    emi.spec_strength = 1.0f;
    emi.emissive = 1.0f;

    // Central hexagonal base core (y = 0.0 .. 0.13)
    add_prism(obs.vertices, {0.0f, 0.0f, 0.0f}, 6, 0.0f, 0.36f, 0.36f, 0.13f, 0.30f, 0.30f);
    add_prism(acc.vertices, {0.0f, 0.0f, 0.0f}, 6, 0.12f, 0.29f, 0.29f, 0.16f, 0.25f, 0.25f);

    // 6 distinct beveled radial armor skirt petals around the perimeter (exact Sheet A silhouette!)
    for (int i = 0; i < 6; ++i) {
        const float ang = (2.0f * kPi * static_cast<float>(i)) / 6.0f;
        const float r = 0.34f;
        const V3 pos{std::cos(ang) * r, 0.058f, std::sin(ang) * r};
        add_box(obs.vertices, pos, {0.115f, 0.052f, 0.110f}, {0.0f, -ang, -0.34f});
        add_box(acc.vertices, {std::cos(ang) * 0.28f, 0.115f, std::sin(ang) * 0.28f},
                {0.055f, 0.025f, 0.068f}, {0.0f, -ang, -0.25f});
    }

    // Double concentric glowing CRIMSON hexagonal emitter rings + glowing base collar
    add_faceted_ring(emi.vertices, {0.0f, 0.165f, 0.0f}, 6, 0.185f, 0.235f, 0.018f);
    add_faceted_ring(emi.vertices, {0.0f, 0.175f, 0.0f}, 6, 0.095f, 0.135f, 0.018f);

    // Sharp 4-sided obsidian pyramid central sensor spike rising to y = 0.33
    add_prism(obs.vertices, {0.0f, 0.0f, 0.0f}, 4, 0.16f, 0.088f, 0.088f, 0.33f, 0.0f, 0.0f, kPi * 0.25f);

    kit.parts.push_back(std::move(obs));
    kit.parts.push_back(std::move(acc));
    kit.parts.push_back(std::move(emi));
    return kit;
}

// 5. VOID BOMB — Faceted geodesic core with orange-gold thermal fissures, 2 tilted hex rings, glowing fuse prism
ItemMeshKitData build_void_bomb_kit() {
    ItemMeshKitData kit{};
    kit.accent_rgb = {0.26f, 0.26f, 0.32f};
    kit.emissive_rgb = {1.0f, 0.44f, 0.08f};  // Orange-Gold #FF6A14

    SculptedSubMesh obs{};
    obs.role = ArmorMaterialRole::Obsidian;
    obs.spec_strength = 0.80f;

    SculptedSubMesh acc{};
    acc.role = ArmorMaterialRole::Accent;
    acc.spec_strength = 0.86f;

    SculptedSubMesh emi{};
    emi.role = ArmorMaterialRole::Emissive;
    emi.spec_strength = 1.0f;
    emi.emissive = 1.0f;

    const V3 c{0.0f, 0.40f, 0.0f};
    // Blazing orange-gold inner thermal core
    add_geodesic_sphere(emi.vertices, c, 0.335f, 1);

    // Faceted dark obsidian geodesic armor shell plates with intentional narrow fissure seams exposing the orange core!
    const std::vector<MeshVertex> unit = build_geodesic_icosphere_mesh(1);
    for (std::size_t i = 0u; i < unit.size(); i += 3u) {
        const V3 a{unit[i].px, unit[i].py, unit[i].pz};
        const V3 b{unit[i + 1u].px, unit[i + 1u].py, unit[i + 1u].pz};
        const V3 d{unit[i + 2u].px, unit[i + 2u].py, unit[i + 2u].pz};
        const V3 mid = v_scale(v_add(v_add(a, b), d), 1.0f / 3.0f);
        const V3 n_ref = v_norm(mid);
        // Shrink each armor facet slightly toward its centroid so glowing orange fissures read crisp on every angle!
        constexpr float kShrink = 0.86f;
        constexpr float kShellR = 0.365f;
        auto plate_pt = [&](V3 p) {
            const V3 s = v_add(mid, v_scale(v_sub(p, mid), kShrink));
            return v_add(c, v_scale(v_norm(s), kShellR));
        };
        push_tri(obs.vertices, plate_pt(a), plate_pt(b), plate_pt(d), n_ref);
    }

    // Two tilted angular hexagonal obsidian stabilizer rings (exact Sheet B silhouette!)
    add_faceted_ring(acc.vertices, c, 6, 0.40f, 0.455f, 0.028f, {0.48f, 0.20f, 0.36f});
    add_faceted_ring(acc.vertices, c, 6, 0.40f, 0.455f, 0.028f, {-0.46f, 0.65f, -0.34f});

    // Angled top detonator collar + glowing hot white-orange hexagonal fuse prism
    const V3 fuse_rot{0.0f, 0.0f, -0.36f};
    add_prism(obs.vertices, c, 6, 0.32f, 0.115f, 0.115f, 0.41f, 0.105f, 0.105f, 0.0f, fuse_rot);
    add_prism(emi.vertices, c, 6, 0.40f, 0.075f, 0.075f, 0.54f, 0.068f, 0.068f, 0.0f, fuse_rot);

    kit.parts.push_back(std::move(obs));
    kit.parts.push_back(std::move(acc));
    kit.parts.push_back(std::move(emi));
    return kit;
}

// 6. MEND CORE — Hexagonal obsidian pronged cradle + asymmetrical trio of tall emerald crystal spires + halo ticks
ItemMeshKitData build_mend_core_kit() {
    ItemMeshKitData kit{};
    kit.accent_rgb = {0.20f, 0.34f, 0.28f};
    kit.emissive_rgb = {0.05f, 0.96f, 0.32f};  // Rich Emerald Green #0DF552

    SculptedSubMesh obs{};
    obs.role = ArmorMaterialRole::Obsidian;
    obs.spec_strength = 0.82f;

    SculptedSubMesh acc{};
    acc.role = ArmorMaterialRole::Accent;
    acc.spec_strength = 0.88f;

    SculptedSubMesh emi{};
    emi.role = ArmorMaterialRole::Emissive;
    emi.spec_strength = 1.0f;
    emi.emissive = 0.92f;

    // Hexagonal obsidian cradle base + 6 raised clasping prongs
    add_prism(obs.vertices, {0.0f, 0.0f, 0.0f}, 6, 0.0f, 0.30f, 0.30f, 0.11f, 0.34f, 0.34f);
    add_prism(acc.vertices, {0.0f, 0.0f, 0.0f}, 6, 0.08f, 0.24f, 0.24f, 0.14f, 0.26f, 0.26f);
    for (int i = 0; i < 6; ++i) {
        const float ang = (2.0f * kPi * static_cast<float>(i)) / 6.0f;
        add_box(obs.vertices, {std::cos(ang) * 0.30f, 0.13f, std::sin(ang) * 0.30f},
                {0.045f, 0.090f, 0.052f}, {0.0f, -ang, 0.20f});
    }

    // Asymmetrical trio of tall beveled 6-sided emerald crystal spires fanned cleanly (exact Sheet B silhouette!)
    // Center tallest spire (y = 0.10 .. 0.88)
    add_prism(emi.vertices, {0.0f, 0.10f, 0.0f}, 6, 0.0f, 0.095f, 0.095f, 0.56f, 0.115f, 0.115f);
    add_prism(emi.vertices, {0.0f, 0.10f, 0.0f}, 6, 0.56f, 0.115f, 0.115f, 0.78f, 0.0f, 0.0f);
    // Medium left tilted spire fanned out along -X/+Z
    const V3 l_rot{0.14f, 0.25f, 0.52f};
    add_prism(emi.vertices, {-0.13f, 0.12f, 0.04f}, 6, 0.0f, 0.072f, 0.072f, 0.38f, 0.088f, 0.088f, 0.0f, l_rot);
    add_prism(emi.vertices, {-0.13f, 0.12f, 0.04f}, 6, 0.38f, 0.088f, 0.088f, 0.55f, 0.0f, 0.0f, 0.0f, l_rot);
    // Shorter right tilted spire fanned out along +X/-Z
    const V3 r_rot{-0.16f, -0.20f, -0.56f};
    add_prism(emi.vertices, {0.14f, 0.12f, -0.04f}, 6, 0.0f, 0.066f, 0.066f, 0.30f, 0.080f, 0.080f, 0.0f, r_rot);
    add_prism(emi.vertices, {0.14f, 0.12f, -0.04f}, 6, 0.30f, 0.080f, 0.080f, 0.45f, 0.0f, 0.0f, 0.0f, r_rot);

    // 3 tiny floating emerald prism halo ticks orbiting cleanly outside the crystal spires
    for (int k = 0; k < 3; ++k) {
        const float a = 0.5f + (2.0f * kPi * static_cast<float>(k)) / 3.0f;
        const float h = 0.56f + 0.10f * static_cast<float>(k % 2);
        add_diamond(emi.vertices, {std::cos(a) * 0.33f, h, std::sin(a) * 0.33f}, 4, 0.026f, 0.026f, -0.055f, 0.0f, 0.055f);
    }

    kit.parts.push_back(std::move(obs));
    kit.parts.push_back(std::move(acc));
    kit.parts.push_back(std::move(emi));
    return kit;
}

// 7. OVERCLOCK SHARD — Elongated electric-gold diamond octahedron core caged by 4 swept obsidian chevron fins
ItemMeshKitData build_overclock_shard_kit() {
    ItemMeshKitData kit{};
    kit.accent_rgb = {0.36f, 0.32f, 0.24f};
    kit.emissive_rgb = {1.0f, 0.85f, 0.12f};  // Electric Gold #FFD820

    SculptedSubMesh obs{};
    obs.role = ArmorMaterialRole::Obsidian;
    obs.spec_strength = 0.84f;

    SculptedSubMesh acc{};
    acc.role = ArmorMaterialRole::Accent;
    acc.spec_strength = 0.90f;

    SculptedSubMesh emi{};
    emi.role = ArmorMaterialRole::Emissive;
    emi.spec_strength = 1.0f;
    emi.emissive = 1.0f;

    const V3 c{0.0f, 0.46f, 0.0f};
    // Elongated electric-gold diamond octahedron core (y = 0.04 .. 0.88)
    add_diamond(emi.vertices, c, 4, 0.165f, 0.165f, -0.42f, 0.02f, 0.42f, {}, kPi * 0.25f);

    // 4 sleek floating angular obsidian chevron brackets/fins orbiting at 45° corners (exact Sheet B!)
    for (int i = 0; i < 4; ++i) {
        const float ang = kPi * 0.25f + (2.0f * kPi * static_cast<float>(i)) / 4.0f;
        const float r = 0.24f;
        const V3 dir{std::cos(ang), 0.0f, std::sin(ang)};
        // Lower outward-flaring half of chevron
        add_box(obs.vertices,
                v_add(c, {dir.x * r, -0.11f, dir.z * r}),
                {0.036f, 0.145f, 0.064f},
                {0.0f, -ang, 0.32f});
        // Upper inward-tapered lightning-wing half of chevron
        add_box(obs.vertices,
                v_add(c, {dir.x * (r - 0.02f), 0.13f, dir.z * (r - 0.02f)}),
                {0.032f, 0.155f, 0.056f},
                {0.0f, -ang, -0.30f});
        // Outer metallic accent spine
        add_box(acc.vertices,
                v_add(c, {dir.x * (r + 0.035f), 0.01f, dir.z * (r + 0.035f)}),
                {0.020f, 0.085f, 0.042f},
                {0.0f, -ang, 0.0f});
    }

    kit.parts.push_back(std::move(obs));
    kit.parts.push_back(std::move(acc));
    kit.parts.push_back(std::move(emi));
    return kit;
}

// 8. SINGULARITY CORE — Pitch-dark faceted geodesic sphere + tilted neon-violet hex ring + 3 orbiting jagged shards
ItemMeshKitData build_singularity_core_kit() {
    ItemMeshKitData kit{};
    kit.accent_rgb = {0.26f, 0.18f, 0.38f};
    kit.emissive_rgb = {0.68f, 0.22f, 1.0f};  // Neon Violet #A838FF

    SculptedSubMesh obs{};
    obs.role = ArmorMaterialRole::Obsidian;
    obs.spec_strength = 0.90f;

    SculptedSubMesh acc{};
    acc.role = ArmorMaterialRole::Accent;
    acc.spec_strength = 0.92f;

    SculptedSubMesh emi{};
    emi.role = ArmorMaterialRole::Emissive;
    emi.spec_strength = 1.0f;
    emi.emissive = 1.0f;

    const V3 c{0.0f, 0.46f, 0.0f};
    // Pitch-dark faceted geodesic obsidian sphere
    add_geodesic_sphere(obs.vertices, c, 0.275f, 1);

    // Tilted faceted hexagonal neon-VIOLET energy ring + dark backing rim (exact Sheet B!)
    const V3 ring_rot{0.42f, 0.12f, -0.28f};
    add_faceted_ring(emi.vertices, c, 6, 0.355f, 0.435f, 0.022f, ring_rot);
    add_faceted_ring(acc.vertices, c, 6, 0.425f, 0.465f, 0.016f, ring_rot);

    // 3 asymmetrical orbiting jagged obsidian-and-violet shards hovering around the sphere
    struct ShardSpec {
        V3 off;
        V3 rot;
        float len;
    };
    const std::array<ShardSpec, 3> shards = {{
        {{-0.38f, 0.28f, 0.12f}, {0.30f, 0.45f, 0.72f}, 0.14f},
        {{0.30f, 0.34f, -0.14f}, {-0.25f, 0.80f, -0.65f}, 0.11f},
        {{0.32f, -0.28f, 0.16f}, {0.35f, -0.50f, -0.55f}, 0.13f},
    }};
    for (const ShardSpec& sh : shards) {
        const V3 sp = v_add(c, sh.off);
        add_diamond(obs.vertices, sp, 4, 0.052f, 0.044f, -sh.len, 0.0f, sh.len, sh.rot);
        add_diamond(emi.vertices, sp, 4, 0.036f, 0.052f, -sh.len * 0.78f, 0.0f, sh.len * 0.78f, sh.rot);
    }

    kit.parts.push_back(std::move(obs));
    kit.parts.push_back(std::move(acc));
    kit.parts.push_back(std::move(emi));
    return kit;
}

}  // namespace

ItemMeshKitData build_item_mesh_kit(sim::ItemKind kind) {
    switch (kind) {
        case sim::ItemKind::DataCrate: return build_data_crate_kit();
        case sim::ItemKind::PrismBlade: return build_prism_blade_kit();
        case sim::ItemKind::ArcBlaster: return build_arc_blaster_kit();
        case sim::ItemKind::PulseMine: return build_pulse_mine_kit();
        case sim::ItemKind::VoidBomb: return build_void_bomb_kit();
        case sim::ItemKind::MendCore: return build_mend_core_kit();
        case sim::ItemKind::OverclockShard: return build_overclock_shard_kit();
        case sim::ItemKind::SingularityCore: return build_singularity_core_kit();
        case sim::ItemKind::None:
        default:
            return ItemMeshKitData{};
    }
}

}  // namespace edgecase::app

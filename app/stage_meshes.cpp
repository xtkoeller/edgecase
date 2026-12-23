#include "app/stage_meshes.hpp"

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

// Appends a tapered frustum box whose bottom half-extents are (bx, bz) at y0 and top are (tx, tz) at y1.
void add_taper_box(
    std::vector<MeshVertex>& out,
    V3 center,
    float y0,
    float bx,
    float bz,
    float y1,
    float tx,
    float tz,
    V3 rot = {}) {
    auto xf = [&](V3 p) { return v_add(center, rot_xyz(p, rot.x, rot.y, rot.z)); };
    const V3 b0 = xf({-bx, y0, -bz}), b1 = xf({bx, y0, -bz}), b2 = xf({bx, y0, bz}), b3 = xf({-bx, y0, bz});
    const V3 t0 = xf({-tx, y1, -tz}), t1 = xf({tx, y1, -tz}), t2 = xf({tx, y1, tz}), t3 = xf({-tx, y1, tz});
    const V3 mid = xf({0.0f, 0.5f * (y0 + y1), 0.0f});
    auto side = [&](V3 p0, V3 p1, V3 p2, V3 p3) {
        const V3 c = v_scale(v_add(v_add(p0, p1), v_add(p2, p3)), 0.25f);
        push_quad(out, p0, p1, p2, p3, v_sub(c, mid));
    };
    side(b0, b1, t1, t0);
    side(b1, b2, t2, t1);
    side(b2, b3, t3, t2);
    side(b3, b0, t0, t3);
    if (tx > 1e-5f && tz > 1e-5f) {
        push_quad(out, t0, t1, t2, t3, rot_xyz({0.0f, 1.0f, 0.0f}, rot.x, rot.y, rot.z));
    }
    if (bx > 1e-5f && bz > 1e-5f) {
        push_quad(out, b3, b2, b1, b0, rot_xyz({0.0f, -1.0f, 0.0f}, rot.x, rot.y, rot.z));
    }
}

// Appends a closed N-sided faceted prism/cone along local Y from y0 to y1.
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

        if (r1_x < 1e-5f && r1_z < 1e-5f) {
            const V3 fc = v_scale(v_add(v_add(b0, b1), cap_top), 1.0f / 3.0f);
            push_tri(out, b0, b1, cap_top, v_sub(fc, c_mid));
        } else if (r0_x < 1e-5f && r0_z < 1e-5f) {
            const V3 fc = v_scale(v_add(v_add(t0, t1), cap_bot), 1.0f / 3.0f);
            push_tri(out, cap_bot, t1, t0, v_sub(fc, c_mid));
        } else {
            const V3 fc = v_scale(v_add(v_add(b0, b1), v_add(t0, t1)), 0.25f);
            push_quad(out, b0, b1, t1, t0, v_sub(fc, c_mid));
        }

        if (r0_x > 1e-5f && r0_z > 1e-5f) {
            push_tri(out, cap_bot, b1, b0, n_bot);
        }
        if (r1_x > 1e-5f && r1_z > 1e-5f) {
            push_tri(out, cap_top, t0, t1, n_top);
        }
    }
}

// Appends a rectangular beam connecting world points a -> b with cross-section thickness (thick_xy, thick_z).
void add_strut(std::vector<MeshVertex>& out, V3 a, V3 b, float thick_xy, float thick_z) {
    const V3 d = v_sub(b, a);
    const float len = std::sqrt(v_dot(d, d));
    if (len < 1e-5f) {
        return;
    }
    const V3 u = v_scale(d, 1.0f / len);
    V3 side = v_cross(u, {0.0f, 0.0f, 1.0f});
    if (v_dot(side, side) < 1e-6f) {
        side = v_cross(u, {1.0f, 0.0f, 0.0f});
    }
    side = v_norm(side);
    const V3 depth = v_norm(v_cross(side, u));

    const V3 hs = v_scale(side, thick_xy * 0.5f);
    const V3 hd = v_scale(depth, thick_z * 0.5f);
    const V3 mid = v_scale(v_add(a, b), 0.5f);

    const V3 a0 = v_add(v_sub(a, hs), v_scale(hd, -1.0f));
    const V3 a1 = v_add(v_add(a, hs), v_scale(hd, -1.0f));
    const V3 a2 = v_add(v_add(a, hs), hd);
    const V3 a3 = v_add(v_sub(a, hs), hd);

    const V3 b0 = v_add(v_sub(b, hs), v_scale(hd, -1.0f));
    const V3 b1 = v_add(v_add(b, hs), v_scale(hd, -1.0f));
    const V3 b2 = v_add(v_add(b, hs), hd);
    const V3 b3 = v_add(v_sub(b, hs), hd);

    auto q = [&](V3 p0, V3 p1, V3 p2, V3 p3) {
        const V3 c = v_scale(v_add(v_add(p0, p1), v_add(p2, p3)), 0.25f);
        push_quad(out, p0, p1, p2, p3, v_sub(c, mid));
    };
    q(a0, a1, b1, b0);
    q(a1, a2, b2, b1);
    q(a2, a3, b3, b2);
    q(a3, a0, b0, b3);
    q(a3, a2, a1, a0);
    q(b0, b1, b2, b3);
}

// Appends an extruded 2D convex polygon in XY across z in [z0, z1] (pts must be in CCW or CW order around centroid).
void add_extruded_xy(std::vector<MeshVertex>& out, const std::vector<std::array<float, 2>>& pts, float z0, float z1) {
    if (pts.size() < 3u || z1 <= z0) {
        return;
    }
    float cx = 0.0f, cy = 0.0f;
    for (const auto& p : pts) {
        cx += p[0];
        cy += p[1];
    }
    cx /= static_cast<float>(pts.size());
    cy /= static_cast<float>(pts.size());
    const float cz = 0.5f * (z0 + z1);
    const V3 cen{cx, cy, cz};
    const V3 front_c{cx, cy, z1};
    const V3 back_c{cx, cy, z0};

    for (std::size_t i = 0u; i < pts.size(); ++i) {
        const auto& p0 = pts[i];
        const auto& p1 = pts[(i + 1u) % pts.size()];
        const V3 f0{p0[0], p0[1], z1}, f1{p1[0], p1[1], z1};
        const V3 b0{p0[0], p0[1], z0}, b1{p1[0], p1[1], z0};
        push_tri(out, front_c, f0, f1, {0.0f, 0.0f, 1.0f});
        push_tri(out, back_c, b1, b0, {0.0f, 0.0f, -1.0f});
        const V3 side_c = v_scale(v_add(v_add(f0, f1), v_add(b0, b1)), 0.25f);
        push_quad(out, b0, b1, f1, f0, v_sub(side_c, cen));
    }
}

StageSubMesh make_role_part(
    StageMaterialRole role,
    float spec = 0.68f,
    float emissive = 0.0f,
    float facet = 0.48f,
    float bloom = 0.0f,
    float alpha = 1.0f,
    bool additive = false) {
    StageSubMesh sm{};
    sm.role = role;
    sm.spec_strength = spec;
    sm.emissive = emissive;
    sm.facet_contrast = facet;
    sm.bloom_boost = bloom;
    sm.alpha = alpha;
    sm.additive = additive;
    return sm;
}

StageSubMesh make_hazard_part(
    StageMaterialRole role,
    std::array<float, 3> base,
    std::array<float, 3> rim,
    float spec = 0.78f,
    float emissive = 0.0f,
    float facet = 0.48f,
    float bloom = 0.0f,
    float alpha = 1.0f,
    bool additive = false) {
    StageSubMesh sm = make_role_part(role, spec, emissive, facet, bloom, alpha, additive);
    sm.custom_base = base;
    sm.custom_rim = rim;
    return sm;
}

void push_if_nonempty(StageArchKitData& kit, StageSubMesh&& sm) {
    if (!sm.vertices.empty()) {
        kit.parts.push_back(std::move(sm));
    }
}

}  // namespace

StageArchKitData build_stage_arch_kit(StageBackdropStyle style) {
    (void)style;
    return StageArchKitData{};
}

StageArchKitData build_platform_endcap_kit() {
    // Local coordinates for the RIGHT end of a platform (px1, py, 0); left end mirrors via rot_y = pi (det = +1).
    StageArchKitData kit{};
    auto armor = make_role_part(StageMaterialRole::DeckArmor, 0.72f, 0.02f, 0.52f, 0.0f);
    auto under = make_role_part(StageMaterialRole::UnderStruct, 0.62f, 0.0f, 0.54f, 0.0f);
    auto trim = make_role_part(StageMaterialRole::RimTrim, 0.88f, 0.62f, 0.22f, 0.62f);

    // Beveled angular outer end-cap shoulder hugging platform slab
    add_extruded_xy(
        armor.vertices,
        {{-0.62f, -0.02f}, {0.14f, -0.02f}, {0.26f, -0.10f}, {0.12f, -0.22f}, {-0.62f, -0.22f}},
        -1.20f, 1.20f);
    // Secondary chamfered rear/front clamp cheek
    for (float sz : {-1.16f, 1.16f}) {
        add_box(armor.vertices, {-0.18f, -0.13f, sz}, {0.34f, 0.09f, 0.08f});
    }

    // Tapered underside mounting bracket
    add_extruded_xy(
        under.vertices,
        {{-0.54f, -0.20f}, {0.06f, -0.20f}, {-0.16f, -0.34f}, {-0.68f, -0.34f}},
        -0.96f, 0.96f);

    // Glowing angular corner edge-rail & front/back bevel strips
    add_extruded_xy(
        trim.vertices,
        {{-0.52f, 0.02f}, {0.16f, 0.02f}, {0.28f, -0.08f}, {0.18f, -0.11f}, {-0.52f, -0.04f}},
        1.14f, 1.25f);
    add_extruded_xy(
        trim.vertices,
        {{-0.52f, 0.02f}, {0.16f, 0.02f}, {0.28f, -0.08f}, {0.18f, -0.11f}, {-0.52f, -0.04f}},
        -1.25f, -1.14f);
    // Subtle underside emitter node
    add_box(trim.vertices, {-0.30f, -0.28f, 0.0f}, {0.18f, 0.04f, 0.72f});

    push_if_nonempty(kit, std::move(armor));
    push_if_nonempty(kit, std::move(under));
    push_if_nonempty(kit, std::move(trim));
    return kit;
}

StageArchKitData build_platform_arch_truss_kit() {
    // Unit-normalized arch truss spanning x in [-0.5, +0.5], y in [-1.0, 0.0] (scaled beneath platforms[0]).
    StageArchKitData kit{};
    auto under = make_role_part(StageMaterialRole::UnderStruct, 0.56f, 0.0f, 0.56f, 0.0f);
    auto trim = make_role_part(StageMaterialRole::RimTrim, 0.80f, 0.48f, 0.24f, 0.36f);

    // Shallow parabolic arch curve from (-0.43, -0.90) up to (0.0, -0.22) down to (+0.43, -0.90)
    constexpr int kSegs = 8;
    auto arch_y = [](float x) noexcept {
        const float u = x / 0.43f;
        return -0.22f - 0.68f * (u * u);
    };

    for (float sz : {-0.94f, 0.94f}) {
        // Upper chord directly hugging platform underside
        add_box(under.vertices, {0.0f, -0.06f, sz}, {0.47f, 0.055f, 0.11f});

        for (int i = 0; i < kSegs; ++i) {
            const float x0 = -0.43f + 0.86f * (static_cast<float>(i) / static_cast<float>(kSegs));
            const float x1 = -0.43f + 0.86f * (static_cast<float>(i + 1) / static_cast<float>(kSegs));
            const float y0 = arch_y(x0);
            const float y1 = arch_y(x1);
            add_strut(under.vertices, {x0, y0, sz}, {x1, y1, sz}, 0.09f, 0.18f);

            // Diagonal web bracing struts connecting lower arch up to upper chord
            const float xm = 0.5f * (x0 + x1);
            if (i > 0 && i < kSegs - 1) {
                add_strut(under.vertices, {x0, y0, sz}, {xm, -0.06f, sz}, 0.055f, 0.10f);
                add_strut(under.vertices, {x1, y1, sz}, {xm, -0.06f, sz}, 0.055f, 0.10f);
            }
        }
        // End abutment foot pads clamping tightly inside [-0.5, +0.5] and [-1.0, 0.0]
        for (float side : {-1.0f, 1.0f}) {
            add_box(under.vertices, {side * 0.455f, -0.50f, sz}, {0.038f, 0.48f, 0.14f});
        }
    }

    // Subtle front glowing accent rail following the arch curve
    for (int i = 0; i < kSegs; ++i) {
        const float x0 = -0.42f + 0.84f * (static_cast<float>(i) / static_cast<float>(kSegs));
        const float x1 = -0.42f + 0.84f * (static_cast<float>(i + 1) / static_cast<float>(kSegs));
        add_strut(trim.vertices, {x0, arch_y(x0) + 0.05f, 1.03f}, {x1, arch_y(x1) + 0.05f, 1.03f}, 0.036f, 0.045f);
    }

    push_if_nonempty(kit, std::move(under));
    push_if_nonempty(kit, std::move(trim));
    return kit;
}

StageArchKitData build_ledge_cap_kit() {
    // Local coordinates for a LEFT ledge (facing = +1: deck extends +X, drop-off is -X); right ledge uses rot_y = pi.
    StageArchKitData kit{};
    auto armor = make_role_part(StageMaterialRole::DeckArmor, 0.78f, 0.02f, 0.52f, 0.0f);
    auto trim = make_role_part(StageMaterialRole::RimTrim, 0.90f, 0.68f, 0.20f, 0.72f);

    // Armored dark Brutalist corner collar hugging the deck edge
    add_extruded_xy(
        armor.vertices,
        {{-0.08f, -0.02f}, {0.68f, -0.02f}, {0.58f, -0.34f}, {0.04f, -0.42f}, {-0.08f, -0.22f}},
        -1.56f, 1.56f);

    // Luminous angular grab-fang & top beacon bar (replaced with player accent color when grabbed!)
    add_extruded_xy(
        trim.vertices,
        {{-0.12f, 0.03f}, {0.56f, 0.03f}, {0.48f, -0.10f}, {0.02f, -0.12f}, {-0.06f, -0.34f}, {-0.14f, -0.16f}},
        -1.60f, 1.60f);

    push_if_nonempty(kit, std::move(armor));
    push_if_nonempty(kit, std::move(trim));
    return kit;
}

StageArchKitData build_hazard_mesh_kit(StageHazardVisualKind kind) {
    StageArchKitData kit{};
    switch (kind) {
        case StageHazardVisualKind::HoverSpeeder: {
            // Unit-normalized cyber hover-speeder facing +X (mirrors cleanly via rot_y = pi when dir_x < 0)
            auto hull = make_hazard_part(
                StageMaterialRole::HazardPrimary,
                {0.15f, 0.07f, 0.22f}, {0.96f, 0.26f, 0.68f}, 0.82f, 0.14f, 0.52f, 0.0f);
            auto canopy = make_hazard_part(
                StageMaterialRole::HazardAccent,
                {0.08f, 0.74f, 0.96f}, {0.88f, 0.98f, 1.0f}, 0.94f, 0.60f, 0.28f, 0.68f);
            auto glow = make_hazard_part(
                StageMaterialRole::HazardEmissive,
                {1.0f, 0.88f, 0.36f}, {1.0f, 1.0f, 1.0f}, 0.95f, 0.94f, 0.18f, 1.08f);
            auto wake = make_hazard_part(
                StageMaterialRole::HazardAccent,
                {0.96f, 0.22f, 0.72f}, {1.0f, 0.74f, 0.95f}, 0.90f, 0.88f, 0.18f, 0.95f, 0.56f, true);

            // Sleek chamfered interceptor main fuselage
            add_extruded_xy(
                hull.vertices,
                {{-0.44f, -0.26f}, {0.36f, -0.24f}, {0.49f, -0.04f}, {0.36f, 0.14f}, {-0.38f, 0.22f}, {-0.48f, 0.02f}},
                -0.40f, 0.40f);
            // Underside hover bumper skirts + twin side intake pods
            add_box(hull.vertices, {-0.02f, -0.34f, 0.0f}, {0.38f, 0.09f, 0.34f});
            for (float sz : {-0.43f, 0.43f}) {
                add_extruded_xy(
                    hull.vertices,
                    {{-0.42f, -0.16f}, {0.22f, -0.14f}, {0.30f, 0.04f}, {-0.38f, 0.10f}},
                    sz - 0.07f, sz + 0.07f);
            }
            // Rear spoiler crest
            add_box(hull.vertices, {-0.40f, 0.27f, 0.0f}, {0.08f, 0.07f, 0.42f});

            // Swept forward cyan cockpit canopy + glowing magenta side trim rails
            add_extruded_xy(
                canopy.vertices,
                {{-0.24f, 0.14f}, {0.28f, 0.10f}, {0.16f, 0.40f}, {-0.26f, 0.36f}},
                -0.31f, 0.31f);
            for (float sz : {-0.46f, 0.46f}) {
                add_box(canopy.vertices, {-0.04f, -0.05f, sz}, {0.36f, 0.045f, 0.03f});
            }

            // Blazing amber nose headlight bar & side strobe tips
            add_box(glow.vertices, {0.46f, -0.05f, 0.0f}, {0.05f, 0.12f, 0.34f});
            // Twin rear magenta-violet plasma thruster exhaust cones
            for (float sz : {-0.20f, 0.20f}) {
                add_prism(wake.vertices, {-0.50f, -0.02f, sz}, 6, 0.0f, 0.15f, 0.15f, 0.26f, 0.01f, 0.01f, 0.0f, {0.0f, 0.0f, 0.5f * kPi});
            }

            push_if_nonempty(kit, std::move(hull));
            push_if_nonempty(kit, std::move(canopy));
            push_if_nonempty(kit, std::move(glow));
            push_if_nonempty(kit, std::move(wake));
            break;
        }
        case StageHazardVisualKind::ThrusterNacelle: {
            // Heavy armored starship aft thruster pod (exhaust aperture pointing -X)
            auto pod = make_hazard_part(
                StageMaterialRole::HazardPrimary,
                {0.09f, 0.11f, 0.16f}, {0.26f, 0.72f, 0.98f}, 0.76f, 0.04f, 0.54f, 0.0f);
            auto trim = make_hazard_part(
                StageMaterialRole::HazardAccent,
                {0.18f, 0.64f, 0.96f}, {0.78f, 0.94f, 1.0f}, 0.88f, 0.48f, 0.26f, 0.45f);
            auto core = make_hazard_part(
                StageMaterialRole::HazardEmissive,
                {0.58f, 0.92f, 1.0f}, {1.0f, 1.0f, 1.0f}, 0.92f, 0.84f, 0.18f, 0.88f);

            // Armored octagonal main nacelle barrel along X
            add_prism(pod.vertices, {0.02f, 0.0f, 0.0f}, 8, -0.44f, 0.38f, 0.38f, 0.44f, 0.46f, 0.46f, kPi / 8.0f, {0.0f, 0.0f, -0.5f * kPi});
            // Swept top & bottom dorsal/ventral stabilizer fins
            add_extruded_xy(pod.vertices, {{-0.36f, 0.32f}, {0.34f, 0.36f}, {0.10f, 0.50f}, {-0.44f, 0.48f}}, -0.10f, 0.10f);
            add_extruded_xy(pod.vertices, {{-0.36f, -0.32f}, {0.34f, -0.36f}, {0.10f, -0.50f}, {-0.44f, -0.48f}}, -0.10f, 0.10f);
            // Armored side cowling cheeks
            for (float sz : {-0.42f, 0.42f}) {
                add_box(pod.vertices, {0.04f, 0.0f, sz}, {0.36f, 0.20f, 0.08f});
                add_box(trim.vertices, {0.06f, 0.0f, sz * 1.14f}, {0.28f, 0.06f, 0.03f});
            }
            // Inner glowing plasma ignition throat at -X nozzle face
            add_prism(core.vertices, {-0.43f, 0.0f, 0.0f}, 8, -0.06f, 0.28f, 0.28f, 0.06f, 0.32f, 0.32f, kPi / 8.0f, {0.0f, 0.0f, -0.5f * kPi});

            push_if_nonempty(kit, std::move(pod));
            push_if_nonempty(kit, std::move(trim));
            push_if_nonempty(kit, std::move(core));
            break;
        }
        case StageHazardVisualKind::ThrusterPlume: {
            // Layered faceted cyan-white plasma exhaust blasting from +0.5 leftward to -0.5
            auto core = make_hazard_part(
                StageMaterialRole::HazardEmissive,
                {0.68f, 0.96f, 1.0f}, {1.0f, 1.0f, 1.0f}, 0.96f, 0.96f, 0.14f, 1.15f);
            auto sheath = make_hazard_part(
                StageMaterialRole::HazardAccent,
                {0.18f, 0.72f, 1.0f}, {0.82f, 0.96f, 1.0f}, 0.90f, 0.92f, 0.16f, 1.05f, 0.44f, true);

            // Inner blazing plasma lance
            add_prism(core.vertices, {0.04f, 0.0f, 0.0f}, 8, -0.48f, 0.02f, 0.02f, 0.46f, 0.28f, 0.28f, 0.0f, {0.0f, 0.0f, -0.5f * kPi});
            // Outer shock-diamond additive plasma cone
            add_prism(sheath.vertices, {0.0f, 0.0f, 0.0f}, 8, -0.50f, 0.06f, 0.06f, 0.50f, 0.46f, 0.46f, kPi / 8.0f, {0.0f, 0.0f, -0.5f * kPi});
            // Mid-plume Mach shock diamond ring
            add_prism(sheath.vertices, {0.14f, 0.0f, 0.0f}, 6, -0.14f, 0.18f, 0.18f, 0.14f, 0.40f, 0.40f, 0.0f, {0.0f, 0.0f, -0.5f * kPi});

            push_if_nonempty(kit, std::move(core));
            push_if_nonempty(kit, std::move(sheath));
            break;
        }
        case StageHazardVisualKind::MagmaGeyserPlume: {
            // Vertical erupting volcanic magma pillar (y in [-0.5, +0.5])
            auto fins = make_hazard_part(
                StageMaterialRole::HazardPrimary,
                {0.96f, 0.28f, 0.06f}, {1.0f, 0.86f, 0.26f}, 0.80f, 0.76f, 0.42f, 0.82f);
            auto core = make_hazard_part(
                StageMaterialRole::HazardEmissive,
                {1.0f, 0.80f, 0.20f}, {1.0f, 0.98f, 0.76f}, 0.92f, 0.96f, 0.18f, 1.12f);
            auto shroud = make_hazard_part(
                StageMaterialRole::HazardAccent,
                {1.0f, 0.46f, 0.08f}, {1.0f, 0.88f, 0.34f}, 0.86f, 0.88f, 0.20f, 0.95f, 0.42f, true);

            // Molten golden central spire
            add_prism(core.vertices, {0.0f, 0.0f, 0.0f}, 7, -0.50f, 0.26f, 0.26f, 0.50f, 0.10f, 0.10f);
            // Jagged erupting volcanic fin blades splaying upward around the shaft
            for (int i = 0; i < 4; ++i) {
                const float ang = (0.5f * kPi) * static_cast<float>(i) + 0.35f;
                const float cx = std::cos(ang) * 0.20f;
                const float cz = std::sin(ang) * 0.20f;
                add_prism(fins.vertices, {cx, -0.06f, cz}, 5, -0.44f, 0.20f, 0.20f, 0.44f, 0.03f, 0.03f, ang,
                          {std::sin(ang) * 0.14f, 0.0f, -std::cos(ang) * 0.14f});
            }
            // Erupting base magma vent crown
            add_prism(fins.vertices, {0.0f, -0.40f, 0.0f}, 8, -0.10f, 0.48f, 0.48f, 0.14f, 0.30f, 0.30f);
            // Outer fiery additive plasma shroud
            add_prism(shroud.vertices, {0.0f, 0.0f, 0.0f}, 8, -0.48f, 0.44f, 0.44f, 0.48f, 0.24f, 0.24f, kPi / 8.0f);

            push_if_nonempty(kit, std::move(fins));
            push_if_nonempty(kit, std::move(core));
            push_if_nonempty(kit, std::move(shroud));
            break;
        }
        case StageHazardVisualKind::LavaCrustChunk: {
            // Floating fractured volcanic basalt crust slabs + glowing molten lava ridges (y in [-0.5, +0.5])
            auto crust = make_hazard_part(
                StageMaterialRole::HazardPrimary,
                {0.12f, 0.06f, 0.05f}, {0.98f, 0.34f, 0.08f}, 0.48f, 0.08f, 0.58f, 0.0f);
            auto magma = make_hazard_part(
                StageMaterialRole::HazardEmissive,
                {0.96f, 0.36f, 0.06f}, {1.0f, 0.86f, 0.24f}, 0.78f, 0.86f, 0.22f, 0.90f);

            // Base molten magma bed slab
            add_box(magma.vertices, {0.0f, -0.06f, 0.0f}, {0.49f, 0.40f, 0.48f});
            // Glowing central volcanic fissure swells
            for (float sx : {-0.26f, 0.0f, 0.26f}) {
                add_taper_box(magma.vertices, {sx, 0.32f, 0.0f}, 0.0f, 0.14f, 0.38f, 0.15f, 0.06f, 0.24f);
            }
            // Fractured dark obsidian basalt crust plates floating on top of the magma
            add_taper_box(crust.vertices, {-0.30f, 0.26f, 0.14f}, 0.0f, 0.16f, 0.24f, 0.18f, 0.12f, 0.18f, {0.0f, 0.22f, 0.04f});
            add_taper_box(crust.vertices, {0.02f, 0.28f, -0.10f}, 0.0f, 0.17f, 0.26f, 0.18f, 0.13f, 0.19f, {0.0f, -0.18f, -0.03f});
            add_taper_box(crust.vertices, {0.32f, 0.26f, 0.10f}, 0.0f, 0.15f, 0.22f, 0.18f, 0.11f, 0.16f, {0.0f, 0.30f, -0.04f});

            push_if_nonempty(kit, std::move(crust));
            push_if_nonempty(kit, std::move(magma));
            break;
        }
        case StageHazardVisualKind::WaterfallCurtain: {
            // Layered faceted translucent aqua hydro-waterfall curtain + foaming mist crest at base (y in [-0.5, +0.5])
            auto curtain = make_hazard_part(
                StageMaterialRole::HazardAccent,
                {0.14f, 0.78f, 0.88f}, {0.78f, 0.98f, 1.0f}, 0.72f, 0.34f, 0.34f, 0.30f, 0.34f, false);
            auto foam = make_hazard_part(
                StageMaterialRole::HazardEmissive,
                {0.62f, 0.96f, 0.98f}, {0.96f, 1.0f, 1.0f}, 0.84f, 0.62f, 0.22f, 0.56f, 0.54f, false);

            // 5 sculpted vertical faceted water ribbons forming a dynamic stepped waterfall veil
            for (int i = 0; i < 5; ++i) {
                const float u = -0.38f + 0.19f * static_cast<float>(i);
                const float z_off = (i % 2 == 0) ? 0.06f : -0.10f;
                const float w = (i == 2) ? 0.11f : 0.085f;
                add_taper_box(curtain.vertices, {u, 0.0f, z_off}, -0.49f, w * 1.18f, 0.20f, 0.49f, w * 0.90f, 0.14f);
            }
            // Foaming spillway crest at top & churning faceted mist prisms at base
            add_box(foam.vertices, {0.0f, 0.46f, 0.08f}, {0.48f, 0.035f, 0.20f});
            for (int m = 0; m < 5; ++m) {
                const float mx = -0.36f + 0.18f * static_cast<float>(m);
                const float mz = (m % 2 == 0) ? 0.16f : -0.08f;
                const float mh = (m % 2 == 0) ? 0.14f : 0.10f;
                add_prism(foam.vertices, {mx, -0.42f, mz}, 6, -0.07f, 0.14f, 0.20f, mh, 0.04f, 0.08f, static_cast<float>(m) * 0.5f);
            }

            push_if_nonempty(kit, std::move(curtain));
            push_if_nonempty(kit, std::move(foam));
            break;
        }
        case StageHazardVisualKind::Count:
        default:
            break;
    }
    return kit;
}

std::vector<MeshVertex> build_backdrop_monolith_mesh() {
    // Stepped chamfered Brutalist foundry / megacity tower strictly inside [-0.5, +0.5] per axis.
    std::vector<MeshVertex> v;
    // Anchored tapered base plinth
    add_taper_box(v, {0.0f, 0.0f, 0.0f}, -0.50f, 0.48f, 0.48f, -0.18f, 0.42f, 0.42f);
    // Main chamfered mid-shaft
    add_taper_box(v, {0.0f, 0.0f, 0.0f}, -0.18f, 0.40f, 0.40f, 0.32f, 0.34f, 0.34f);
    // Sloped brutalist crown cap
    add_taper_box(v, {0.0f, 0.0f, 0.0f}, 0.32f, 0.34f, 0.34f, 0.49f, 0.18f, 0.22f);
    // Side structural buttress fins
    for (float sx : {-0.40f, 0.40f}) {
        add_box(v, {sx, -0.08f, 0.0f}, {0.08f, 0.36f, 0.24f});
    }
    return v;
}

std::vector<MeshVertex> build_backdrop_spire_mesh() {
    // Asymmetric jagged faceted crystal / volcanic / canyon spire strictly inside [-0.5, +0.5] per axis.
    std::vector<MeshVertex> v;
    // Primary 6-sided asymmetric rock/crystal peak
    add_prism(v, {0.0f, 0.0f, 0.0f}, 6, -0.49f, 0.46f, 0.44f, 0.08f, 0.28f, 0.28f, 0.25f);
    add_prism(v, {0.0f, 0.0f, 0.0f}, 6, 0.08f, 0.28f, 0.28f, 0.49f, 0.02f, 0.02f, 0.25f);
    // Flanking stepped shoulder buttresses for unmistakable low-poly crag silhouette
    add_prism(v, {-0.22f, -0.10f, 0.04f}, 5, -0.38f, 0.24f, 0.26f, 0.32f, 0.04f, 0.06f, 0.10f);
    add_prism(v, {0.22f, -0.16f, -0.04f}, 5, -0.32f, 0.24f, 0.24f, 0.26f, 0.04f, 0.06f, 0.65f);
    return v;
}

std::vector<MeshVertex> build_backdrop_cruiser_mesh() {
    // Sleek angular low-poly escort cruiser facing +X, strictly inside [-0.5, +0.5] per axis.
    std::vector<MeshVertex> v;
    // Tapered forward dagger hull
    add_extruded_xy(
        v,
        {{-0.44f, -0.16f}, {0.24f, -0.14f}, {0.49f, 0.0f}, {0.22f, 0.14f}, {-0.40f, 0.18f}, {-0.48f, 0.02f}},
        -0.18f, 0.18f);
    // Stepped dorsal command bridge & aft fin
    add_extruded_xy(
        v,
        {{-0.24f, 0.16f}, {0.04f, 0.14f}, {-0.04f, 0.42f}, {-0.26f, 0.36f}},
        -0.09f, 0.09f);
    // Swept angular lateral wing-fins in +-Z (strictly inside [-0.5, +0.5])
    for (float sz : {-1.0f, 1.0f}) {
        add_box(v, {-0.14f, -0.04f, sz * 0.28f}, {0.18f, 0.055f, 0.14f}, {0.0f, sz * 0.20f, 0.0f});
    }
    // Dual aft engine pods
    for (float sz : {-0.14f, 0.14f}) {
        add_box(v, {-0.38f, -0.02f, sz}, {0.10f, 0.11f, 0.08f});
    }
    return v;
}

}  // namespace edgecase::app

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

StageArchKitData build_forge_struts_kit() {
    // Forge Tri-Deck (Arena): floor x in [-14, 14], y in [-6, 0], z in [-1.5, 1.5]
    StageArchKitData kit{};
    auto armor = make_role_part(StageMaterialRole::DeckArmor, 0.72f, 0.02f, 0.52f, 0.0f);
    auto under = make_role_part(StageMaterialRole::UnderStruct, 0.62f, 0.0f, 0.54f, 0.0f);
    auto trim = make_role_part(StageMaterialRole::RimTrim, 0.86f, 0.66f, 0.24f, 0.66f);
    auto micro = make_role_part(StageMaterialRole::MicroAccent, 0.90f, 0.74f, 0.20f, 0.74f);

    // 1. Bold faceted central keystone prow on front fascia (z in [1.46, 1.98], y <= -0.06)
    add_extruded_xy(
        armor.vertices,
        {{-3.6f, -0.08f}, {3.6f, -0.08f}, {2.4f, -5.85f}, {0.0f, -6.55f}, {-2.4f, -5.85f}},
        1.46f, 1.94f);
    add_extruded_xy(
        armor.vertices,
        {{-2.4f, -0.35f}, {2.4f, -0.35f}, {1.35f, -5.45f}, {0.0f, -6.10f}, {-1.35f, -5.45f}},
        1.90f, 2.08f);

    // Left & right chamfered front armor flank aprons
    for (float side : {-1.0f, 1.0f}) {
        add_extruded_xy(
            armor.vertices,
            {{side * 3.8f, -0.10f}, {side * 13.4f, -0.10f}, {side * 12.6f, -5.25f}, {side * 3.0f, -5.55f}},
            1.46f, 1.76f);
        // Outer angled chamfer shoulder gussets
        add_extruded_xy(
            armor.vertices,
            {{side * 11.4f, -0.35f}, {side * 13.8f, -0.35f}, {side * 12.2f, -5.65f}, {side * 10.6f, -5.65f}},
            1.52f, 1.84f);

        // Diagonal burnt-amber energy slash framing the central prow
        add_strut(trim.vertices, {side * 3.55f, -0.32f, 1.92f}, {side * 2.15f, -5.65f, 1.92f}, 0.24f, 0.16f);
        // Horizontal upper fascia amber conduit rail
        add_box(trim.vertices, {side * 8.4f, -0.42f, 1.80f}, {4.4f, 0.10f, 0.08f});

        // Sleek recessed cyan tech conduit inlay framed by dark beveled pocket + flank micro-nodes
        add_box(under.vertices, {side * 7.8f, -2.55f, 1.77f}, {2.45f, 0.30f, 0.07f});
        add_box(micro.vertices, {side * 7.8f, -2.55f, 1.85f}, {1.95f, 0.085f, 0.05f});
        add_box(micro.vertices, {side * 11.4f, -2.55f, 1.84f}, {0.32f, 0.12f, 0.06f});
    }

    // 2. Heavy steel-blue faceted underside truss keel & diagonal V-lattice girders (y in [-10.4, -6.0])
    add_extruded_xy(
        under.vertices,
        {{-2.8f, -5.95f}, {2.8f, -5.95f}, {1.6f, -9.85f}, {0.0f, -10.55f}, {-1.6f, -9.85f}},
        -1.35f, 1.35f);
    add_box(under.vertices, {0.0f, -6.55f, 0.0f}, {11.6f, 0.55f, 1.25f});

    for (float sz : {-1.05f, 1.05f}) {
        // Lower horizontal steel truss chord
        add_strut(under.vertices, {-10.6f, -8.55f, sz}, {10.6f, -8.55f, sz}, 0.44f, 0.42f);
        // Outer angled knee braces tying down from deck ends to lower truss chord
        add_strut(under.vertices, {-13.0f, -5.85f, sz}, {-10.4f, -8.55f, sz}, 0.52f, 0.46f);
        add_strut(under.vertices, {13.0f, -5.85f, sz}, {10.4f, -8.55f, sz}, 0.52f, 0.46f);

        // Symmetric diagonal V-truss lattice web
        for (float side : {-1.0f, 1.0f}) {
            add_strut(under.vertices, {side * 10.4f, -8.55f, sz}, {side * 8.4f, -6.05f, sz}, 0.34f, 0.32f);
            add_strut(under.vertices, {side * 8.4f, -6.05f, sz}, {side * 6.0f, -8.55f, sz}, 0.34f, 0.32f);
            add_strut(under.vertices, {side * 6.0f, -8.55f, sz}, {side * 3.8f, -6.05f, sz}, 0.34f, 0.32f);
            add_strut(under.vertices, {side * 3.8f, -6.05f, sz}, {side * 1.9f, -8.55f, sz}, 0.34f, 0.32f);
        }
    }
    // Central keel amber core accent bar
    add_box(trim.vertices, {0.0f, -7.85f, 1.40f}, {1.25f, 0.24f, 0.12f});

    push_if_nonempty(kit, std::move(armor));
    push_if_nonempty(kit, std::move(under));
    push_if_nonempty(kit, std::move(trim));
    push_if_nonempty(kit, std::move(micro));
    return kit;
}

StageArchKitData build_floating_isle_kit() {
    // Skyward Sanctuary (Dreamscape): floor x in [-16, 16], y in [-7, 0], z in [-1.5, 1.5]
    StageArchKitData kit{};
    auto armor = make_role_part(StageMaterialRole::DeckArmor, 0.66f, 0.02f, 0.56f, 0.0f);
    auto under = make_role_part(StageMaterialRole::UnderStruct, 0.62f, 0.0f, 0.58f, 0.0f);
    auto trim = make_role_part(StageMaterialRole::RimTrim, 0.86f, 0.64f, 0.22f, 0.60f);
    auto micro = make_role_part(StageMaterialRole::MicroAccent, 0.88f, 0.62f, 0.28f, 0.62f);

    // 1. Stepped sea-slate central sanctuary keystone & faceted flank stone aprons (z in [1.46, 1.98], y <= -0.06)
    add_extruded_xy(
        armor.vertices,
        {{-3.8f, -0.08f}, {3.8f, -0.08f}, {2.9f, -6.85f}, {0.0f, -7.65f}, {-2.9f, -6.85f}},
        1.46f, 1.96f);
    for (float side : {-1.0f, 1.0f}) {
        add_extruded_xy(
            armor.vertices,
            {{side * 4.0f, -0.10f}, {side * 15.2f, -0.10f}, {side * 14.0f, -6.40f}, {side * 3.4f, -6.70f}},
            1.46f, 1.78f);
        // Jade-teal glowing recessed deck-fascia circuit lines & stepped central chevron
        add_box(trim.vertices, {side * 9.4f, -0.45f, 1.82f}, {5.1f, 0.11f, 0.08f});
        add_strut(trim.vertices, {side * 3.6f, -0.45f, 1.98f}, {side * 2.5f, -6.40f, 1.98f}, 0.20f, 0.12f);
    }
    add_box(trim.vertices, {0.0f, -0.45f, 2.00f}, {3.5f, 0.11f, 0.08f});

    // 2. Dramatic multi-tiered faceted plum-indigo crystal-rock inverted pyramid underside (y in [-14.8, -6.9])
    add_prism(under.vertices, {0.0f, -7.0f, 0.0f}, 6, -7.6f, 0.05f, 0.05f, 0.1f, 5.8f, 2.35f, kPi / 6.0f);
    for (float side : {-1.0f, 1.0f}) {
        // Tier-1 flanking crystal massifs
        add_prism(under.vertices, {side * 5.6f, -7.0f, 0.15f}, 6, -5.6f, 0.12f, 0.12f, 0.1f, 4.2f, 2.05f, 0.35f * side);
        // Tier-2 mid-span inverted shards
        add_prism(under.vertices, {side * 10.2f, -7.0f, -0.10f}, 5, -4.1f, 0.08f, 0.08f, 0.1f, 3.4f, 1.80f, 0.20f * side);
        // Tier-3 outer island cliff taper
        add_prism(under.vertices, {side * 13.6f, -6.9f, 0.0f}, 5, -2.6f, 0.06f, 0.06f, 0.1f, 2.3f, 1.50f, 0.45f * side);
    }

    // 3. Six orbiting rose-gold double-ended crystal prism shards flanking the inverted keel
    const std::array<V3, 3> shard_pos = {
        V3{4.9f, -12.1f, 1.05f},
        V3{9.6f, -10.8f, -1.05f},
        V3{13.8f, -9.2f, 0.95f},
    };
    const std::array<float, 3> shard_h = {1.35f, 1.15f, 0.95f};
    for (float side : {-1.0f, 1.0f}) {
        for (std::size_t i = 0u; i < shard_pos.size(); ++i) {
            const V3 p{side * shard_pos[i].x, shard_pos[i].y, shard_pos[i].z};
            const float sh = shard_h[i];
            const V3 tilt{0.16f, 0.35f * static_cast<float>(i), side * -0.24f};
            add_prism(micro.vertices, p, 5, 0.0f, sh * 0.48f, sh * 0.42f, sh, 0.01f, 0.01f, 0.0f, tilt);
            add_prism(micro.vertices, p, 5, -sh * 0.85f, 0.01f, 0.01f, 0.0f, sh * 0.48f, sh * 0.42f, 0.0f, tilt);
        }
    }

    push_if_nonempty(kit, std::move(armor));
    push_if_nonempty(kit, std::move(under));
    push_if_nonempty(kit, std::move(trim));
    push_if_nonempty(kit, std::move(micro));
    return kit;
}

StageArchKitData build_synth_fins_kit() {
    // Hexgrid Core (FinalGrid): floor x in [-15.5, 15.5], y in [-5, 0], z in [-1.5, 1.5]
    StageArchKitData kit{};
    auto armor = make_role_part(StageMaterialRole::DeckArmor, 0.78f, 0.02f, 0.54f, 0.0f);
    auto under = make_role_part(StageMaterialRole::UnderStruct, 0.70f, 0.02f, 0.56f, 0.0f);
    auto trim = make_role_part(StageMaterialRole::RimTrim, 0.90f, 0.72f, 0.22f, 0.72f);
    auto micro = make_role_part(StageMaterialRole::MicroAccent, 0.92f, 0.78f, 0.20f, 0.78f);

    // 1. Razor-faceted central synth prow & angled front fascia plates (z in [1.46, 2.04], y <= -0.06)
    add_extruded_xy(
        armor.vertices,
        {{-4.4f, -0.08f}, {4.4f, -0.08f}, {2.8f, -4.95f}, {0.0f, -5.65f}, {-2.8f, -4.95f}},
        1.46f, 2.02f);
    for (float side : {-1.0f, 1.0f}) {
        add_extruded_xy(
            armor.vertices,
            {{side * 4.5f, -0.10f}, {side * 14.9f, -0.10f}, {side * 13.6f, -4.75f}, {side * 3.2f, -4.95f}},
            1.46f, 1.78f);

        // Glowing electric-violet front prow accent rails
        add_box(trim.vertices, {side * 9.4f, -0.40f, 1.82f}, {4.9f, 0.11f, 0.08f});
        add_strut(trim.vertices, {side * 4.3f, -0.28f, 2.04f}, {side * 2.65f, -4.85f, 2.04f}, 0.20f, 0.12f);

        // Signature symmetric angled ice-cyan synth chevron light seams
        add_strut(micro.vertices, {side * 4.8f, -4.25f, 1.84f}, {side * 6.8f, -1.65f, 1.84f}, 0.22f, 0.10f);
        add_strut(micro.vertices, {side * 6.8f, -1.65f, 1.84f}, {side * 12.6f, -1.65f, 1.84f}, 0.18f, 0.10f);
        add_strut(micro.vertices, {side * 8.6f, -3.55f, 1.84f}, {side * 12.2f, -3.55f, 1.84f}, 0.14f, 0.08f);
    }

    // 2. Sleek tapered midnight petrol-teal ventral keel (y in [-8.9, -4.95])
    add_extruded_xy(
        under.vertices,
        {{-12.2f, -4.95f}, {12.2f, -4.95f}, {6.4f, -7.85f}, {0.0f, -8.85f}, {-6.4f, -7.85f}},
        -1.35f, 1.35f);
    add_prism(under.vertices, {0.0f, -5.0f, 0.0f}, 4, -4.0f, 0.10f, 0.10f, 0.0f, 4.6f, 1.65f, kPi * 0.25f);
    add_box(micro.vertices, {0.0f, -7.15f, 1.42f}, {3.2f, 0.16f, 0.10f});

    // 3. Twin swept lateral Brutalist wing-fins jutting symmetrically outside |x| > 15.5 (strictly y <= -0.80!)
    for (float side : {-1.0f, 1.0f}) {
        // Upper swept cyber wing blade
        add_extruded_xy(
            under.vertices,
            {{side * 15.1f, -1.10f}, {side * 19.2f, -0.85f}, {side * 17.6f, -1.85f}, {side * 15.0f, -2.05f}},
            -1.05f, 1.05f);
        add_strut(trim.vertices, {side * 15.2f, -1.06f, 1.08f}, {side * 19.1f, -0.88f, 1.08f}, 0.14f, 0.10f);

        // Lower downward-swept stabilizer blade
        add_extruded_xy(
            under.vertices,
            {{side * 13.6f, -3.10f}, {side * 17.8f, -4.55f}, {side * 16.5f, -5.20f}, {side * 12.8f, -4.35f}},
            -0.85f, 0.85f);
        add_strut(trim.vertices, {side * 13.8f, -3.22f, 0.88f}, {side * 17.7f, -4.60f, 0.88f}, 0.12f, 0.09f);

        // Rear angled dorsal fin recessed cleanly behind z <= -1.60
        add_extruded_xy(
            under.vertices,
            {{side * 13.4f, -0.95f}, {side * 16.6f, -0.82f}, {side * 15.8f, -2.20f}, {side * 12.6f, -2.40f}},
            -2.45f, -1.62f);
    }

    push_if_nonempty(kit, std::move(armor));
    push_if_nonempty(kit, std::move(under));
    push_if_nonempty(kit, std::move(trim));
    push_if_nonempty(kit, std::move(micro));
    return kit;
}

StageArchKitData build_citadel_pillars_kit() {
    // Obsidian Citadel (Spire):
    // Upper battlements: x=[-15.0,-5] top 1.0->0, x=[-5,5] top 0, x=[5,15.0] top 0->1.0, bot=-1.8
    // Lower cavern + outer terraces: x=[-17.5,0] top -5.6->-6.6, x=[0,17.5] top -6.6->-5.6, bot=-9.2
    StageArchKitData kit{};
    auto armor = make_role_part(StageMaterialRole::DeckArmor, 0.56f, 0.01f, 0.56f, 0.0f);
    auto under = make_role_part(StageMaterialRole::UnderStruct, 0.50f, 0.0f, 0.58f, 0.0f);
    auto trim = make_role_part(StageMaterialRole::RimTrim, 0.84f, 0.56f, 0.24f, 0.52f);
    auto micro = make_role_part(StageMaterialRole::MicroAccent, 0.90f, 0.86f, 0.18f, 0.88f);

    auto upper_top_at = [](float x) noexcept {
        const float ax = std::fabs(x);
        if (ax <= 5.0f) return 0.0f;
        const float u = std::clamp((ax - 5.0f) / 10.0f, 0.0f, 1.0f);
        return 1.0f * u;
    };
    auto lower_top_at = [](float x) noexcept {
        const float u = std::clamp(std::fabs(x) / 17.5f, 0.0f, 1.0f);
        return -6.6f + 1.0f * u;
    };

    // 1. Rear castle parapet crenellations & corner bastion turrets strictly behind z in [-2.45, -1.52]
    for (int i = -5; i <= 5; ++i) {
        const float mx = static_cast<float>(i) * 2.65f;
        const float base_y = upper_top_at(mx);
        const bool corner = (std::abs(i) == 5);
        const float mh = corner ? 1.85f : 1.05f;
        const float mw = corner ? 0.95f : 0.72f;
        add_taper_box(armor.vertices, {mx, base_y - 0.15f, -1.96f}, 0.0f, mw, 0.40f, mh, mw * 0.82f, 0.34f);
        if (corner) {
            add_box(trim.vertices, {mx, base_y + mh * 0.55f, -1.58f}, {mw * 0.78f, 0.10f, 0.06f});
        }
    }
    // Rear parapet curtain wall linking merlons behind z = -1.55
    for (float side : {-1.0f, 1.0f}) {
        add_extruded_xy(
            armor.vertices,
            {{side * 5.0f, -1.75f}, {side * 14.8f, -1.75f}, {side * 14.8f, 1.45f}, {side * 5.0f, 0.45f}},
            -2.22f, -1.56f);
    }
    add_box(armor.vertices, {0.0f, -0.65f, -1.89f}, {5.0f, 1.10f, 0.33f});

    // 2. Front fascia burnished-gold moldings & masonry ribs (z in [1.46, 1.72], strictly below top_y)
    for (float side : {-1.0f, 1.0f}) {
        add_strut(trim.vertices, {side * 5.0f, -0.45f, 1.62f}, {side * 14.6f, 0.55f, 1.62f}, 0.16f, 0.12f);
        add_strut(trim.vertices, {0.0f, -7.05f, 1.60f}, {side * 17.0f, -6.05f, 1.60f}, 0.16f, 0.12f);
        // Sculpted fortress arch corbel piers flanking the cavern entrances on front face
        add_box(armor.vertices, {side * 16.4f, -7.55f, 1.62f}, {0.95f, 1.40f, 0.20f});
    }
    add_box(trim.vertices, {0.0f, -0.45f, 1.62f}, {5.0f, 0.09f, 0.08f});

    // 3. Vaulted Gothic Cavern Back-Wall Arches, Pilasters & Crimson Braziers (strictly behind z in [-2.65, -1.48]!)
    // Back masonry cavern wall backing
    add_box(under.vertices, {0.0f, -4.25f, -2.52f}, {13.6f, 2.45f, 0.18f});
    // 4 heavy faceted stone cavern pilasters
    for (float px : {-13.0f, -5.1f, 5.1f, 13.0f}) {
        const float fy = lower_top_at(px);
        add_taper_box(under.vertices, {px, fy, -1.96f}, -0.10f, 0.88f, 0.46f, (-1.82f - fy), 0.72f, 0.42f);
        add_box(trim.vertices, {px, -2.35f, -1.52f}, {0.80f, 0.12f, 0.06f});
    }
    // 3 pointed gothic rib arches spanning between the pilasters along the cavern ceiling back-wall
    auto add_gothic_arch = [&](float x0, float x1, float spring_y, float crown_y) {
        const float xm = 0.5f * (x0 + x1);
        const float half_w = 0.5f * (x1 - x0);
        constexpr int kHalfSegs = 4;
        for (float s : {-1.0f, 1.0f}) {
            for (int k = 0; k < kHalfSegs; ++k) {
                const float t0 = static_cast<float>(k) / static_cast<float>(kHalfSegs);
                const float t1 = static_cast<float>(k + 1) / static_cast<float>(kHalfSegs);
                const float ax0 = xm + s * half_w * (1.0f - t0);
                const float ax1 = xm + s * half_w * (1.0f - t1);
                const float ay0 = spring_y + (crown_y - spring_y) * std::sin(t0 * 0.5f * kPi);
                const float ay1 = spring_y + (crown_y - spring_y) * std::sin(t1 * 0.5f * kPi);
                add_strut(armor.vertices, {ax0, ay0, -1.92f}, {ax1, ay1, -1.92f}, 0.44f, 0.48f);
                add_strut(trim.vertices, {ax0, ay0 - 0.16f, -1.66f}, {ax1, ay1 - 0.16f, -1.66f}, 0.10f, 0.08f);
            }
        }
    };
    add_gothic_arch(-12.8f, -5.2f, -4.1f, -1.95f);
    add_gothic_arch(-5.0f, 5.0f, -3.8f, -1.92f);
    add_gothic_arch(5.2f, 12.8f, -4.1f, -1.95f);

    // Twin stone brazier bowls on pedestals + rich volcanic crimson-orange flames (z = -1.95)
    auto flame_outer = make_hazard_part(
        StageMaterialRole::HazardEmissive,
        {0.96f, 0.18f, 0.04f}, {1.0f, 0.56f, 0.12f}, 0.88f, 0.80f, 0.22f, 0.72f);
    auto flame_inner = make_hazard_part(
        StageMaterialRole::HazardAccent,
        {1.0f, 0.58f, 0.10f}, {1.0f, 0.90f, 0.42f}, 0.92f, 0.88f, 0.18f, 0.65f);
    for (float bx : {-9.0f, 9.0f}) {
        const float by = lower_top_at(bx);
        add_prism(under.vertices, {bx, by, -1.95f}, 6, 0.0f, 0.72f, 0.42f, 0.85f, 0.92f, 0.46f);
        add_prism(flame_outer.vertices, {bx, by + 0.82f, -1.95f}, 5, 0.0f, 0.50f, 0.28f, 1.20f, 0.04f, 0.04f);
        add_prism(flame_outer.vertices, {bx - 0.22f, by + 0.78f, -1.92f}, 4, 0.0f, 0.24f, 0.18f, 0.84f, 0.02f, 0.02f, 0.3f);
        add_prism(flame_outer.vertices, {bx + 0.22f, by + 0.78f, -1.92f}, 4, 0.0f, 0.24f, 0.18f, 0.84f, 0.02f, 0.02f, -0.3f);
        add_prism(flame_inner.vertices, {bx, by + 0.84f, -1.90f}, 4, 0.0f, 0.22f, 0.15f, 0.70f, 0.02f, 0.02f, 0.15f);
    }

    // 4. Monumental weathered gunmetal-slate fortress foundation & columns below y = -9.2
    add_taper_box(under.vertices, {0.0f, -9.2f, 0.0f}, -1.9f, 14.5f, 1.35f, 0.0f, 16.8f, 1.50f);
    for (float cx : {-12.0f, 0.0f, 12.0f}) {
        add_taper_box(under.vertices, {cx, -10.9f, -0.25f}, -7.8f, 1.35f, 1.20f, 0.0f, 1.75f, 1.45f);
        add_box(micro.vertices, {cx, -12.1f, 1.24f}, {0.42f, 0.26f, 0.14f});
        add_box(trim.vertices, {cx, -11.3f, 1.32f}, {1.50f, 0.12f, 0.10f});
    }

    push_if_nonempty(kit, std::move(armor));
    push_if_nonempty(kit, std::move(under));
    push_if_nonempty(kit, std::move(trim));
    push_if_nonempty(kit, std::move(micro));
    push_if_nonempty(kit, std::move(flame_outer));
    push_if_nonempty(kit, std::move(flame_inner));
    return kit;
}

StageArchKitData build_starship_fleet_kit() {
    // Starship Cruiser (Orbital Interceptor):
    // solids[0] aft [-16.5,-4.5] top -1.2->0.0 bot -4.8; solids[1] fin [-4.5,1.2] top 0.0->4.6 bot -4.8
    // solids[2] bow [1.2,17.5] top -0.2->-1.8 bot -4.6; solids[3] bridge [-14,-4.5] top 5.4->6.2 bot 4.2
    // solids[4] fwd wing [7.5,14.5] top 4.2->3.4 bot 2.8
    StageArchKitData kit{};
    auto armor = make_role_part(StageMaterialRole::DeckArmor, 0.78f, 0.02f, 0.54f, 0.0f);
    auto under = make_role_part(StageMaterialRole::UnderStruct, 0.72f, 0.0f, 0.56f, 0.0f);
    auto trim = make_role_part(StageMaterialRole::RimTrim, 0.90f, 0.68f, 0.22f, 0.66f);
    auto micro = make_role_part(StageMaterialRole::MicroAccent, 0.92f, 0.78f, 0.18f, 0.78f);

    // 1. Chamfered warship hull armor plating on front face (z in [1.46, 1.94], strictly below top_y)
    // Aft hull bevel plate
    add_extruded_xy(
        armor.vertices,
        {{-16.1f, -4.65f}, {-4.6f, -4.65f}, {-4.6f, -0.12f}, {-16.1f, -1.32f}},
        1.46f, 1.82f);
    // Tall midship dorsal fin shark-fin armor wedge rising cleanly to cliff crest (+4.48 < +4.60)
    add_extruded_xy(
        armor.vertices,
        {{-4.4f, -4.65f}, {1.15f, -4.65f}, {1.15f, 4.48f}, {-4.4f, -0.08f}},
        1.46f, 1.94f);
    // Layered dark structural bulkhead rib inset on tall dorsal fin flank for crisp warship depth
    add_extruded_xy(
        under.vertices,
        {{-3.3f, -1.60f}, {0.72f, -1.60f}, {0.72f, 2.25f}, {-3.3f, -0.95f}},
        1.90f, 2.02f);
    // Long pointed bow hull front plate sweeping to exact bow ledge x = 17.45 (<= 17.50!)
    add_extruded_xy(
        armor.vertices,
        {{1.25f, -4.45f}, {11.8f, -4.35f}, {17.42f, -1.88f}, {1.25f, -0.32f}},
        1.46f, 1.88f);
    // Upper aft bridge deck & forward wing spoiler front armor skirts
    add_extruded_xy(
        armor.vertices,
        {{-13.8f, 4.25f}, {-4.6f, 4.25f}, {-4.6f, 6.08f}, {-13.8f, 5.28f}},
        1.46f, 1.78f);
    add_extruded_xy(
        armor.vertices,
        {{7.6f, 2.85f}, {14.4f, 2.85f}, {14.4f, 3.28f}, {7.6f, 4.08f}},
        1.46f, 1.76f);

    // 2. Electric sky-blue hull trim seams & sparing orange navigation strobes
    add_strut(trim.vertices, {-15.8f, -1.65f, 1.86f}, {-4.6f, -0.48f, 1.86f}, 0.16f, 0.10f);
    // Swept dorsal fin spine neon rail + crisp vertical cliff-drop edge highlight
    add_strut(trim.vertices, {-4.25f, -0.40f, 1.98f}, {1.00f, 4.02f, 1.98f}, 0.18f, 0.10f);
    add_strut(trim.vertices, {1.00f, 3.95f, 1.98f}, {1.00f, -0.15f, 1.98f}, 0.10f, 0.08f);
    add_strut(trim.vertices, {1.4f, -0.68f, 1.92f}, {16.8f, -2.02f, 1.92f}, 0.16f, 0.10f);
    add_strut(trim.vertices, {-13.6f, 4.85f, 1.82f}, {-4.8f, 5.60f, 1.82f}, 0.14f, 0.08f);
    add_strut(trim.vertices, {7.8f, 3.72f, 1.80f}, {14.2f, 3.05f, 1.80f}, 0.13f, 0.08f);

    for (const V3& sp : {V3{-12.6f, -3.1f, 1.88f}, V3{-1.1f, -2.6f, 1.98f}, V3{-0.4f, 0.9f, 2.04f}, V3{6.4f, -2.6f, 1.92f}, V3{13.8f, -2.6f, 1.90f}}) {
        add_box(micro.vertices, sp, {0.42f, 0.14f, 0.08f});
    }

    // 3. Heavy titanium ventral warship keel (split into 2 strictly convex polygons -> zero folded cap tris!), stern bulkheads & swept winglet
    add_extruded_xy(
        under.vertices,
        {{-14.8f, -4.75f}, {11.6f, -4.55f}, {8.8f, -6.55f}, {-9.8f, -7.05f}, {-15.6f, -6.10f}},
        -1.35f, 1.35f);
    add_extruded_xy(
        under.vertices,
        {{11.6f, -4.55f}, {17.44f, -1.88f}, {8.8f, -6.55f}},
        -1.35f, 1.35f);
    // Ventral centerline armored keel spine
    add_extruded_xy(
        under.vertices,
        {{-9.5f, -6.85f}, {8.5f, -6.45f}, {4.5f, -7.85f}, {-6.5f, -7.95f}},
        -0.78f, 0.78f);
    // Aft heavy engine bulkhead housing connecting stern hull to thruster mount
    add_box(under.vertices, {-15.8f, -2.85f, 0.0f}, {0.95f, 1.65f, 1.42f});
    // Swept forward ventral winglet blade (cleanly below bow hull belly)
    add_extruded_xy(
        under.vertices,
        {{5.2f, -4.60f}, {11.2f, -4.50f}, {7.8f, -6.95f}, {3.6f, -6.95f}},
        1.15f, 2.25f);
    add_strut(trim.vertices, {11.0f, -4.55f, 2.28f}, {7.7f, -6.90f, 2.28f}, 0.14f, 0.08f);

    // 4. Recessed Dorsal Command Bridge Tower & Swept Comm Fin strictly behind combat lane (z in [-3.0, -1.55]!)
    add_extruded_xy(
        under.vertices,
        {{-13.5f, -0.2f}, {-2.6f, 0.2f}, {-4.2f, 5.6f}, {-13.8f, 5.2f}},
        -2.75f, -1.58f);
    // Bridge command viewport crown & glowing cyan window slit
    add_extruded_xy(
        armor.vertices,
        {{-12.8f, 5.4f}, {-4.4f, 5.8f}, {-5.4f, 7.2f}, {-12.0f, 7.0f}},
        -2.68f, -1.62f);
    add_box(trim.vertices, {-8.6f, 6.45f, -1.58f}, {3.1f, 0.22f, 0.08f});
    // Swept angular warship dorsal stabilizer mast rising cleanly behind z = -2.1
    add_extruded_xy(
        armor.vertices,
        {{-10.8f, 6.8f}, {-8.2f, 6.9f}, {-9.8f, 10.6f}, {-11.8f, 10.3f}},
        -2.38f, -1.84f);
    add_box(micro.vertices, {-11.0f, 10.1f, -1.80f}, {0.32f, 0.14f, 0.08f});

    push_if_nonempty(kit, std::move(armor));
    push_if_nonempty(kit, std::move(under));
    push_if_nonempty(kit, std::move(trim));
    push_if_nonempty(kit, std::move(micro));
    return kit;
}

StageArchKitData build_neon_highway_kit() {
    // Neon Overpass:
    // solids[0] [-16.5,-10] top -1.4->0 bot -5.2; solids[1] [-10,10] top 0 bot -5.2; solids[2] [10,16.5] top 0->-1.4 bot -5.2
    StageArchKitData kit{};
    auto armor = make_role_part(StageMaterialRole::DeckArmor, 0.72f, 0.02f, 0.52f, 0.0f);
    auto under = make_role_part(StageMaterialRole::UnderStruct, 0.60f, 0.0f, 0.54f, 0.0f);
    auto trim = make_role_part(StageMaterialRole::RimTrim, 0.90f, 0.72f, 0.22f, 0.70f);
    auto micro = make_role_part(StageMaterialRole::MicroAccent, 0.90f, 0.76f, 0.20f, 0.72f);

    // 1. Sloped highway deck front armor fascia & glowing hot neon-pink guardrail bars (z in [1.46, 1.88], y <= -0.05)
    add_box(armor.vertices, {0.0f, -2.65f, 1.66f}, {9.8f, 2.48f, 0.20f});
    add_box(trim.vertices, {0.0f, -0.34f, 1.88f}, {9.9f, 0.12f, 0.08f});
    add_box(trim.vertices, {0.0f, -4.85f, 1.88f}, {9.9f, 0.11f, 0.08f});

    for (float side : {-1.0f, 1.0f}) {
        // Outer sloped ramp armor aprons
        add_extruded_xy(
            armor.vertices,
            {{side * 10.0f, -5.12f}, {side * 16.3f, -5.12f}, {side * 16.3f, -1.52f}, {side * 10.0f, -0.12f}},
            1.46f, 1.84f);
        // Sloped neon-pink ramp edge rails
        add_strut(trim.vertices, {side * 10.0f, -0.34f, 1.88f}, {side * 16.2f, -1.72f, 1.88f}, 0.20f, 0.12f);
        add_box(trim.vertices, {side * 13.1f, -4.85f, 1.88f}, {3.0f, 0.11f, 0.08f});

        // Highway knee bumper pilasters + acid-lime joint signal chevrons & sleek neon fascia ribbing
        add_box(armor.vertices, {side * 10.0f, -2.75f, 1.78f}, {0.55f, 2.38f, 0.22f});
        add_box(micro.vertices, {side * 10.0f, -1.65f, 2.02f}, {0.34f, 0.16f, 0.06f});
        add_box(under.vertices, {side * 5.0f, -2.60f, 1.84f}, {2.60f, 0.42f, 0.06f});
        add_box(trim.vertices, {side * 5.0f, -2.60f, 1.91f}, {2.20f, 0.07f, 0.04f});
    }

    // 2. Heavy deep-teal steel overpass box-girder beam & diagonal K-truss bracing (y in [-7.6, -5.15])
    add_box(under.vertices, {0.0f, -5.75f, 0.0f}, {15.8f, 0.60f, 1.32f});
    for (float sz : {-1.05f, 1.05f}) {
        add_strut(under.vertices, {-14.5f, -7.45f, sz}, {14.5f, -7.45f, sz}, 0.36f, 0.36f);
        for (float side : {-1.0f, 1.0f}) {
            add_strut(under.vertices, {side * 15.6f, -5.45f, sz}, {side * 14.2f, -7.45f, sz}, 0.38f, 0.36f);
            add_strut(under.vertices, {side * 10.5f, -7.45f, sz}, {side * 7.8f, -5.45f, sz}, 0.32f, 0.30f);
            add_strut(under.vertices, {side * 7.8f, -5.45f, sz}, {side * 5.2f, -7.45f, sz}, 0.32f, 0.30f);
            add_strut(under.vertices, {side * 5.2f, -7.45f, sz}, {side * 2.6f, -5.45f, sz}, 0.32f, 0.30f);
            add_strut(under.vertices, {side * 2.6f, -5.45f, sz}, {0.0f, -7.45f, sz}, 0.32f, 0.30f);
        }
    }

    // 3. Three monumental chamfered overpass support piers with flared capitals descending to y = -16.5
    for (float px : {-10.5f, 0.0f, 10.5f}) {
        add_taper_box(under.vertices, {px, -6.3f, -0.10f}, -1.5f, 1.30f, 1.15f, 0.0f, 2.05f, 1.35f);
        add_taper_box(under.vertices, {px, -7.8f, -0.10f}, -8.8f, 1.05f, 1.00f, 0.0f, 1.28f, 1.15f);
        // Diagonal pier haunch struts bracing into main girder
        for (float s : {-1.0f, 1.0f}) {
            add_strut(under.vertices, {px + s * 1.15f, -8.8f, 0.0f}, {px + s * 3.1f, -6.1f, 0.0f}, 0.42f, 0.85f);
        }
        // Subtle neon clearance stripe on pier front
        add_box(trim.vertices, {px, -8.3f, 1.08f}, {0.95f, 0.14f, 0.08f});
        add_box(micro.vertices, {px, -9.2f, 1.06f}, {0.36f, 0.12f, 0.08f});
    }

    push_if_nonempty(kit, std::move(armor));
    push_if_nonempty(kit, std::move(under));
    push_if_nonempty(kit, std::move(trim));
    push_if_nonempty(kit, std::move(micro));
    return kit;
}

StageArchKitData build_caldera_volcano_kit() {
    // Caldera Forge:
    // solids[0] [-17,-3.2] top 1.4->-0.4 bot -6.5; solids[1] [-3.2,3.2] top -3.6 bot -6.5; solids[2] [3.2,17] top -0.4->1.4 bot -6.5
    StageArchKitData kit{};
    auto armor = make_role_part(StageMaterialRole::DeckArmor, 0.48f, 0.02f, 0.62f, 0.0f);
    auto under = make_role_part(StageMaterialRole::UnderStruct, 0.44f, 0.0f, 0.62f, 0.0f);
    auto trim = make_role_part(StageMaterialRole::RimTrim, 0.82f, 0.64f, 0.26f, 0.62f);
    auto micro = make_role_part(StageMaterialRole::MicroAccent, 0.88f, 0.78f, 0.22f, 0.76f);

    auto island_top = [](float abs_x) noexcept {
        const float u = std::clamp((abs_x - 3.2f) / 13.8f, 0.0f, 1.0f);
        return -0.4f + 1.8f * u;
    };

    // 1. Jagged fractured volcanic basalt rock facades wrapping front & outer faces of twin islands (|x| >= 3.3, y < top - 0.06)
    const std::array<float, 4> cx_abs = {5.1f, 8.6f, 12.2f, 15.2f};
    const std::array<float, 4> cr_w = {1.75f, 2.05f, 2.10f, 1.65f};
    for (float side : {-1.0f, 1.0f}) {
        for (std::size_t i = 0u; i < cx_abs.size(); ++i) {
            const float x = side * cx_abs[i];
            const float top_y = island_top(cx_abs[i] - cr_w[i] * 0.6f) - 0.14f;
            const float bot_y = -6.55f - static_cast<float>(i % 2) * 0.65f;
            const float cy = 0.5f * (top_y + bot_y);
            const float half_h = 0.5f * (top_y - bot_y);
            add_prism(
                armor.vertices, {x, cy, 1.64f}, 5,
                -half_h, cr_w[i] * 0.86f, 0.56f,
                half_h, cr_w[i] * 1.02f, 0.44f,
                0.28f * static_cast<float>(i) * side);
        }
        // Jagged multi-segment recessed volcanic lava fissures zigzagging organically through dark basalt seams
        add_strut(trim.vertices, {side * 4.4f, -1.20f, 2.02f}, {side * 5.6f, -2.65f, 2.04f}, 0.11f, 0.08f);
        add_strut(trim.vertices, {side * 5.6f, -2.65f, 2.04f}, {side * 5.1f, -3.95f, 2.02f}, 0.10f, 0.08f);
        add_strut(trim.vertices, {side * 5.1f, -3.95f, 2.02f}, {side * 6.8f, -5.30f, 2.00f}, 0.09f, 0.08f);

        add_strut(trim.vertices, {side * 10.2f, -0.75f, 2.02f}, {side * 11.4f, -2.25f, 2.04f}, 0.10f, 0.08f);
        add_strut(trim.vertices, {side * 11.4f, -2.25f, 2.04f}, {side * 10.8f, -3.65f, 2.02f}, 0.09f, 0.08f);
        add_strut(trim.vertices, {side * 10.8f, -3.65f, 2.02f}, {side * 12.6f, -4.95f, 2.00f}, 0.08f, 0.08f);
        // Subtle glowing sulfur-gold ember nodes tucked inside fissure bends
        add_prism(micro.vertices, {side * 5.6f, -2.65f, 2.04f}, 4, -0.14f, 0.16f, 0.08f, 0.14f, 0.16f, 0.08f, kPi * 0.25f);
        add_prism(micro.vertices, {side * 11.4f, -2.25f, 2.04f}, 4, -0.12f, 0.14f, 0.08f, 0.12f, 0.14f, 0.08f, kPi * 0.25f);

        // Dramatic jagged obsidian basalt root spires descending beneath each island (y in [-15.0, -6.4])
        add_prism(under.vertices, {side * 6.2f, -6.45f, 0.05f}, 6, -6.8f, 0.10f, 0.10f, 0.05f, 3.2f, 1.85f, 0.22f * side);
        add_prism(under.vertices, {side * 10.6f, -6.45f, -0.10f}, 6, -8.2f, 0.08f, 0.08f, 0.05f, 4.1f, 2.10f, 0.50f * side);
        add_prism(under.vertices, {side * 14.6f, -6.45f, 0.10f}, 5, -5.2f, 0.08f, 0.08f, 0.05f, 2.5f, 1.65f, 0.15f * side);

        // Recessed rear volcanic crag spires rising behind z <= -1.65 (strictly out of fighter corridor!)
        add_prism(under.vertices, {side * 14.8f, 1.0f, -2.35f}, 5, -2.5f, 2.2f, 0.65f, 2.6f, 0.12f, 0.12f, 0.35f * side);
        add_prism(under.vertices, {side * 11.4f, 0.4f, -2.45f}, 5, -2.2f, 1.8f, 0.58f, 1.9f, 0.10f, 0.10f, 0.15f * side);
    }

    // Volcanic under-trench obsidian rock arch keel below y = -6.5
    add_taper_box(under.vertices, {0.0f, -6.45f, 0.0f}, -3.6f, 3.8f, 1.45f, 0.0f, 5.2f, 1.55f);
    add_box(trim.vertices, {0.0f, -7.25f, 1.58f}, {2.4f, 0.16f, 0.10f});

    push_if_nonempty(kit, std::move(armor));
    push_if_nonempty(kit, std::move(under));
    push_if_nonempty(kit, std::move(trim));
    push_if_nonempty(kit, std::move(micro));
    return kit;
}

StageArchKitData build_cascade_gorge_kit() {
    // Cascade Gorge:
    // solids[0] [-17,-3.5] top 2.2->-0.2 bot -6.5; solids[1] [3.5,17] top -0.8->1.2 bot -6.5
    // solids[2] [-2.2,2.2] top -2.2->-2.0 bot -6.5; inner ledges at (-3.5,-0.2) and (3.5,-0.8)
    StageArchKitData kit{};
    auto armor = make_role_part(StageMaterialRole::DeckArmor, 0.46f, 0.01f, 0.60f, 0.0f);
    auto under = make_role_part(StageMaterialRole::UnderStruct, 0.46f, 0.0f, 0.60f, 0.0f);
    auto trim = make_role_part(StageMaterialRole::RimTrim, 0.84f, 0.58f, 0.24f, 0.54f);
    auto micro = make_role_part(StageMaterialRole::MicroAccent, 0.88f, 0.80f, 0.20f, 0.78f);

    auto left_top = [](float x) noexcept {
        const float u = std::clamp((x + 17.0f) / 13.5f, 0.0f, 1.0f);
        return 2.2f - 2.4f * u;
    };
    auto right_top = [](float x) noexcept {
        const float u = std::clamp((x - 3.5f) / 13.5f, 0.0f, 1.0f);
        return -0.8f + 2.0f * u;
    };

    // 1. Terraced mossy-olive Brutalist canyon cliff facades on left & right walls (keeping |x| <= 3.65 inner ledges clear!)
    const std::array<float, 4> lx_centers = {-5.4f, -8.8f, -12.3f, -15.3f};
    const std::array<float, 4> rx_centers = {5.4f, 8.8f, 12.3f, 15.3f};
    const std::array<float, 4> r_widths = {1.55f, 1.95f, 2.05f, 1.55f};
    for (std::size_t i = 0u; i < lx_centers.size(); ++i) {
        // Left stepped cliff buttresses
        const float lx = lx_centers[i];
        const float l_top = left_top(lx + r_widths[i] * 0.6f) - 0.14f;
        const float l_bot = -6.55f - static_cast<float>((i + 1u) % 2u) * 0.55f;
        add_prism(
            armor.vertices, {lx, 0.5f * (l_top + l_bot), 1.62f}, 6,
            -0.5f * (l_top - l_bot), r_widths[i] * 0.90f, 0.54f,
            0.5f * (l_top - l_bot), r_widths[i] * 1.02f, 0.42f,
            0.22f * static_cast<float>(i));

        // Right stepped cliff buttresses
        const float rx = rx_centers[i];
        const float r_top = right_top(rx - r_widths[i] * 0.6f) - 0.14f;
        const float r_bot = -6.55f - static_cast<float>(i % 2u) * 0.55f;
        add_prism(
            armor.vertices, {rx, 0.5f * (r_top + r_bot), 1.62f}, 6,
            -0.5f * (r_top - r_bot), r_widths[i] * 0.90f, 0.54f,
            0.5f * (r_top - r_bot), r_widths[i] * 1.02f, 0.42f,
            -0.22f * static_cast<float>(i));
    }

    // Terraced mossy rock overhang strata & subtle recessed aqua canyon mineral seams along cliff fronts
    for (std::size_t i = 0u; i < lx_centers.size(); ++i) {
        const float lx = lx_centers[i];
        const float l_top = left_top(lx) - 0.55f;
        add_taper_box(under.vertices, {lx, l_top - 1.8f, 1.98f}, -0.35f, r_widths[i] * 0.82f, 0.24f, 0.35f, r_widths[i] * 0.94f, 0.30f);
        const float rx = rx_centers[i];
        const float r_top = right_top(rx) - 0.55f;
        add_taper_box(under.vertices, {rx, r_top - 1.8f, 1.98f}, -0.35f, r_widths[i] * 0.82f, 0.24f, 0.35f, r_widths[i] * 0.94f, 0.30f);
    }
    add_box(trim.vertices, {-8.8f, -2.05f, 2.18f}, {1.15f, 0.08f, 0.06f});
    add_box(trim.vertices, {8.8f, -2.45f, 2.18f}, {1.15f, 0.08f, 0.06f});

    // 2. Sculpted faceted mossy boulder wrapping front & lower flanks of central gorge rock (solids[2]: x=[-2.2,2.2], top -2.2..-2.0)
    add_prism(armor.vertices, {0.0f, -4.45f, 1.56f}, 6, -2.15f, 2.25f, 0.62f, 2.10f, 1.90f, 0.46f, 0.25f);
    add_prism(under.vertices, {0.0f, -6.50f, 0.0f}, 6, -5.2f, 0.35f, 0.35f, 0.05f, 2.45f, 1.55f, 0.40f);
    add_box(trim.vertices, {0.0f, -3.25f, 2.04f}, {1.25f, 0.12f, 0.08f});

    // 3. Wet slate-indigo angular canyon cliff roots descending into gorge mist (y in [-15.2, -6.4])
    for (float side : {-1.0f, 1.0f}) {
        add_prism(under.vertices, {side * 6.4f, -6.45f, 0.05f}, 6, -6.8f, 0.25f, 0.25f, 0.05f, 3.1f, 1.80f, 0.20f * side);
        add_prism(under.vertices, {side * 10.8f, -6.45f, -0.10f}, 6, -8.5f, 0.20f, 0.20f, 0.05f, 4.0f, 2.05f, 0.48f * side);
        add_prism(under.vertices, {side * 14.8f, -6.45f, 0.10f}, 5, -5.5f, 0.20f, 0.20f, 0.05f, 2.5f, 1.60f, 0.15f * side);

        // Recessed rear terraced canyon rock walls & glowing warm-amber lantern sconces (strictly behind z <= -1.65!)
        add_prism(under.vertices, {side * 14.5f, 2.2f, -2.45f}, 6, -4.2f, 2.6f, 0.72f, 4.0f, 0.65f, 0.45f, 0.30f * side);
        add_prism(under.vertices, {side * 7.8f, 0.6f, -2.50f}, 6, -3.8f, 2.4f, 0.68f, 3.2f, 0.70f, 0.42f, 0.15f * side);
        // Warm amber hanging canyon lantern prisms on rear rock ledges
        add_prism(micro.vertices, {side * 7.4f, 4.4f, -2.05f}, 4, -0.45f, 0.34f, 0.34f, 0.45f, 0.24f, 0.24f, kPi * 0.25f);
        add_prism(micro.vertices, {side * 14.2f, 6.8f, -2.05f}, 4, -0.42f, 0.32f, 0.32f, 0.42f, 0.22f, 0.22f, kPi * 0.25f);
    }

    push_if_nonempty(kit, std::move(armor));
    push_if_nonempty(kit, std::move(under));
    push_if_nonempty(kit, std::move(trim));
    push_if_nonempty(kit, std::move(micro));
    return kit;
}

StageArchKitData build_stage_arch_kit(StageBackdropStyle style) {
    switch (style) {
        case StageBackdropStyle::ForgeStruts:
            return build_forge_struts_kit();
        case StageBackdropStyle::FloatingIsle:
            return build_floating_isle_kit();
        case StageBackdropStyle::SynthFins:
            return build_synth_fins_kit();
        case StageBackdropStyle::CitadelPillars:
            return build_citadel_pillars_kit();
        case StageBackdropStyle::StarshipFleet:
            return build_starship_fleet_kit();
        case StageBackdropStyle::NeonHighway:
            return build_neon_highway_kit();
        case StageBackdropStyle::CalderaVolcano:
            return build_caldera_volcano_kit();
        case StageBackdropStyle::CascadeCanyon:
            return build_cascade_gorge_kit();
        default:
            return StageArchKitData{};
    }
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

    // Luminous angular grab-fang & top beacon bar (split into 2 strictly convex quads -> zero folded caps!)
    add_extruded_xy(
        trim.vertices,
        {{-0.12f, 0.03f}, {0.56f, 0.03f}, {0.48f, -0.10f}, {-0.12f, -0.10f}},
        -1.60f, 1.60f);
    add_extruded_xy(
        trim.vertices,
        {{-0.12f, -0.10f}, {0.02f, -0.10f}, {-0.05f, -0.34f}, {-0.14f, -0.18f}},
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

            // Swept forward cyan cockpit canopy + sleek glowing side trim rails proud outside intake pods (|z| > 0.50)
            add_extruded_xy(
                canopy.vertices,
                {{-0.24f, 0.14f}, {0.28f, 0.10f}, {0.16f, 0.40f}, {-0.26f, 0.36f}},
                -0.31f, 0.31f);
            for (float sz : {-0.514f, 0.514f}) {
                add_box(canopy.vertices, {-0.06f, -0.04f, sz}, {0.32f, 0.040f, 0.022f});
            }

            // Sleek chamfered amber nose headlight blade seated proud on the prow tip (max_x = 0.512 > 0.49 hull!)
            add_extruded_xy(
                glow.vertices,
                {{0.39f, -0.13f}, {0.512f, -0.04f}, {0.42f, 0.06f}, {0.35f, -0.03f}},
                -0.34f, 0.34f);
            // Twin rear magenta-violet plasma thruster exhaust cones
            for (float sz : {-0.20f, 0.20f}) {
                add_prism(wake.vertices, {-0.48f, -0.02f, sz}, 6, 0.0f, 0.13f, 0.13f, 0.24f, 0.01f, 0.01f, 0.0f, {0.0f, 0.0f, 0.5f * kPi});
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
            // Vertical erupting volcanic magma pillar (y in [-0.5, +0.5]) — rich crimson-orange fire without yellow blowout
            auto fins = make_hazard_part(
                StageMaterialRole::HazardPrimary,
                {0.86f, 0.18f, 0.03f}, {1.0f, 0.58f, 0.14f}, 0.72f, 0.64f, 0.48f, 0.56f);
            auto core = make_hazard_part(
                StageMaterialRole::HazardEmissive,
                {1.0f, 0.52f, 0.08f}, {1.0f, 0.86f, 0.36f}, 0.86f, 0.78f, 0.22f, 0.68f);
            auto shroud = make_hazard_part(
                StageMaterialRole::HazardAccent,
                {0.96f, 0.28f, 0.04f}, {1.0f, 0.66f, 0.18f}, 0.80f, 0.65f, 0.22f, 0.55f, 0.30f, true);

            // Molten orange-gold central spire
            add_prism(core.vertices, {0.0f, 0.0f, 0.0f}, 7, -0.50f, 0.22f, 0.22f, 0.50f, 0.08f, 0.08f);
            // Jagged erupting crimson-magma fin blades splaying upward around the shaft
            for (int i = 0; i < 4; ++i) {
                const float ang = (0.5f * kPi) * static_cast<float>(i) + 0.35f;
                const float cx = std::cos(ang) * 0.22f;
                const float cz = std::sin(ang) * 0.22f;
                add_prism(fins.vertices, {cx, -0.06f, cz}, 5, -0.44f, 0.20f, 0.20f, 0.44f, 0.03f, 0.03f, ang,
                          {std::sin(ang) * 0.16f, 0.0f, -std::cos(ang) * 0.16f});
            }
            // Erupting base magma vent crown
            add_prism(fins.vertices, {0.0f, -0.40f, 0.0f}, 8, -0.10f, 0.48f, 0.48f, 0.14f, 0.28f, 0.28f);
            // Outer fiery additive plasma shroud
            add_prism(shroud.vertices, {0.0f, 0.0f, 0.0f}, 8, -0.48f, 0.42f, 0.42f, 0.48f, 0.22f, 0.22f, kPi / 8.0f);

            push_if_nonempty(kit, std::move(fins));
            push_if_nonempty(kit, std::move(core));
            push_if_nonempty(kit, std::move(shroud));
            break;
        }
        case StageHazardVisualKind::LavaCrustChunk: {
            // Floating fractured dark volcanic basalt crust slabs + rich glowing molten magma bed (y in [-0.5, +0.5])
            auto crust = make_hazard_part(
                StageMaterialRole::HazardPrimary,
                {0.10f, 0.045f, 0.040f}, {0.92f, 0.26f, 0.05f}, 0.44f, 0.03f, 0.62f, 0.0f);
            auto magma = make_hazard_part(
                StageMaterialRole::HazardEmissive,
                {0.86f, 0.18f, 0.02f}, {1.0f, 0.60f, 0.12f}, 0.72f, 0.62f, 0.26f, 0.52f);

            // Base molten crimson-orange magma bed slab
            add_box(magma.vertices, {0.0f, -0.08f, 0.0f}, {0.49f, 0.38f, 0.48f});
            // Glowing volcanic fissure swells
            for (float sx : {-0.26f, 0.0f, 0.26f}) {
                add_taper_box(magma.vertices, {sx, 0.28f, 0.0f}, 0.0f, 0.14f, 0.38f, 0.16f, 0.06f, 0.24f);
            }
            // Proud fractured dark obsidian basalt crust islands contrasting against glowing magma
            add_taper_box(crust.vertices, {-0.30f, 0.26f, 0.14f}, 0.0f, 0.17f, 0.25f, 0.24f, 0.13f, 0.19f, {0.0f, 0.22f, 0.04f});
            add_taper_box(crust.vertices, {0.02f, 0.28f, -0.10f}, 0.0f, 0.18f, 0.26f, 0.22f, 0.14f, 0.20f, {0.0f, -0.18f, -0.03f});
            add_taper_box(crust.vertices, {0.32f, 0.26f, 0.10f}, 0.0f, 0.16f, 0.23f, 0.24f, 0.12f, 0.17f, {0.0f, 0.30f, -0.04f});

            push_if_nonempty(kit, std::move(crust));
            push_if_nonempty(kit, std::move(magma));
            break;
        }
        case StageHazardVisualKind::WaterfallCurtain: {
            // Layered translucent aqua hydro-waterfall curtain (low alpha so fighters pop cleanly!) + flat soft mist cushion
            auto curtain = make_hazard_part(
                StageMaterialRole::HazardAccent,
                {0.12f, 0.72f, 0.84f}, {0.72f, 0.96f, 1.0f}, 0.66f, 0.22f, 0.30f, 0.16f, 0.18f, false);
            auto foam = make_hazard_part(
                StageMaterialRole::HazardEmissive,
                {0.42f, 0.88f, 0.96f}, {0.86f, 0.98f, 1.0f}, 0.74f, 0.34f, 0.18f, 0.24f, 0.22f, false);

            // 5 sculpted vertical faceted water ribbons forming a layered waterfall veil
            for (int i = 0; i < 5; ++i) {
                const float u = -0.38f + 0.19f * static_cast<float>(i);
                const float z_off = (i % 2 == 0) ? 0.06f : -0.10f;
                const float w = (i == 2) ? 0.105f : 0.082f;
                add_taper_box(curtain.vertices, {u, 0.0f, z_off}, -0.49f, w * 1.15f, 0.18f, 0.49f, w * 0.88f, 0.12f);
            }
            // Low-profile soft mist bands (normalized height <= 0.018 so 40u chasm scaling stays <= 0.72u — zero sawtooth!)
            add_taper_box(foam.vertices, {0.0f, -0.486f, 0.04f}, -0.009f, 0.48f, 0.28f, 0.009f, 0.40f, 0.18f);
            add_taper_box(foam.vertices, {0.0f, -0.102f, 0.08f}, -0.008f, 0.44f, 0.24f, 0.008f, 0.32f, 0.14f);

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

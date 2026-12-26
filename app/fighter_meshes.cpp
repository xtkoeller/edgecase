#include "app/fighter_meshes.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace edgecase::app {

namespace {

struct P2 {
    float x{0.0f};
    float y{0.0f};
};

struct P3 {
    float x{0.0f};
    float y{0.0f};
    float z{0.0f};
};

[[nodiscard]] P3 p3_add(P3 a, P3 b) noexcept { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
[[nodiscard]] P3 p3_sub(P3 a, P3 b) noexcept { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
[[nodiscard]] P3 p3_scale(P3 v, float s) noexcept { return {v.x * s, v.y * s, v.z * s}; }
[[nodiscard]] float p3_dot(P3 a, P3 b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }
[[nodiscard]] P3 p3_cross(P3 a, P3 b) noexcept {
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x,
    };
}
[[nodiscard]] P3 p3_norm(P3 v) noexcept {
    const float len = std::sqrt(p3_dot(v, v));
    if (len < 1e-6f) {
        return {0.0f, 1.0f, 0.0f};
    }
    return {v.x / len, v.y / len, v.z / len};
}

void push_flat_tri(std::vector<MeshVertex>& out, P3 a, P3 b, P3 c) {
    const P3 n = p3_norm(p3_cross(p3_sub(b, a), p3_sub(c, a)));
    out.push_back(MeshVertex{a.x, a.y, a.z, n.x, n.y, n.z});
    out.push_back(MeshVertex{b.x, b.y, b.z, n.x, n.y, n.z});
    out.push_back(MeshVertex{c.x, c.y, c.z, n.x, n.y, n.z});
}

void push_flat_tri_outward(std::vector<MeshVertex>& out, P3 a, P3 b, P3 c, P3 outward_ref) {
    const P3 raw = p3_cross(p3_sub(b, a), p3_sub(c, a));
    if (p3_dot(raw, outward_ref) < 0.0f) {
        push_flat_tri(out, a, c, b);
    } else {
        push_flat_tri(out, a, b, c);
    }
}

void push_flat_quad_outward(std::vector<MeshVertex>& out, P3 a, P3 b, P3 c, P3 d, P3 outward_ref) {
    push_flat_tri_outward(out, a, b, c, outward_ref);
    push_flat_tri_outward(out, a, c, d, outward_ref);
}

struct LoftRing {
    float y{0.0f};
    float cx{0.0f};
    float cz{0.0f};
    std::vector<P2> xz{};  // Local (x, z) offsets around (cx, cz)
};

// Makes a regular chamfered-rectangle / octagon ring in XZ with independent +X/-X/+Z/-Z extents.
[[nodiscard]] LoftRing make_oct_ring(
    float y,
    float cx,
    float cz,
    float rx_pos,
    float rx_neg,
    float rz_pos,
    float rz_neg,
    float chamfer = 0.28f) {
    LoftRing r{};
    r.y = y;
    r.cx = cx;
    r.cz = cz;
    const float c = std::clamp(chamfer, 0.05f, 0.45f);
    const float ix_p = rx_pos * (1.0f - c);
    const float ix_n = rx_neg * (1.0f - c);
    const float iz_p = rz_pos * (1.0f - c);
    const float iz_n = rz_neg * (1.0f - c);
    // Ordered around perimeter (8 vertices)
    r.xz = {
        {rx_pos, iz_p},
        {ix_p, rz_pos},
        {-ix_n, rz_pos},
        {-rx_neg, iz_p},
        {-rx_neg, -iz_n},
        {-ix_n, -rz_neg},
        {ix_p, -rz_neg},
        {rx_pos, -iz_n},
    };
    return r;
}

[[nodiscard]] LoftRing make_sym_oct_ring(
    float y,
    float cx,
    float cz,
    float rx,
    float rz,
    float chamfer = 0.28f) {
    return make_oct_ring(y, cx, cz, rx, rx, rz, rz, chamfer);
}

// Sculpted front-tapered breastplate / ergonomic helmet cross-section:
// narrows cleanly toward the front (+X) sternum/chin so there are zero boxy square front corners!
[[nodiscard]] LoftRing make_tapered_front_ring(
    float y,
    float cx,
    float rx_pos,
    float rx_neg,
    float rz,
    float front_width_frac = 0.44f,
    float back_width_frac = 0.62f) {
    LoftRing r{};
    r.y = y;
    r.cx = cx;
    r.cz = 0.0f;
    const float fw = rz * std::clamp(front_width_frac, 0.18f, 0.85f);
    const float bw = rz * std::clamp(back_width_frac, 0.25f, 0.90f);
    const float fx_shoulder = rx_pos * 0.42f;
    const float bx_shoulder = -rx_neg * 0.56f;
    r.xz = {
        {rx_pos, fw},
        {fx_shoulder, rz},
        {bx_shoulder, rz * 0.94f},
        {-rx_neg, bw},
        {-rx_neg, -bw},
        {bx_shoulder, -rz * 0.94f},
        {fx_shoulder, -rz},
        {rx_pos, -fw},
    };
    return r;
}

[[nodiscard]] LoftRing make_hex_ring(float y, float cx, float cz, float rx, float rz) {
    LoftRing r{};
    r.y = y;
    r.cx = cx;
    r.cz = cz;
    r.xz = {
        {rx, 0.0f},
        {rx * 0.52f, rz},
        {-rx * 0.52f, rz},
        {-rx, 0.0f},
        {-rx * 0.52f, -rz},
        {rx * 0.52f, -rz},
    };
    return r;
}

void append_lofted_prism(
    std::vector<MeshVertex>& out,
    const std::vector<LoftRing>& rings,
    bool cap_bottom = true,
    bool cap_top = true) {
    if (rings.size() < 2u || rings[0].xz.size() < 3u) {
        return;
    }
    const std::size_t n = rings[0].xz.size();
    for (const auto& r : rings) {
        if (r.xz.size() != n) {
            return;
        }
    }

    auto ring_pt = [](const LoftRing& r, std::size_t idx) -> P3 {
        return {r.cx + r.xz[idx].x, r.y, r.cz + r.xz[idx].y};
    };

    for (std::size_t ri = 0u; ri + 1u < rings.size(); ++ri) {
        const LoftRing& r0 = rings[ri];
        const LoftRing& r1 = rings[ri + 1u];
        const P3 mid_center{0.5f * (r0.cx + r1.cx), 0.5f * (r0.y + r1.y), 0.5f * (r0.cz + r1.cz)};
        for (std::size_t i = 0u; i < n; ++i) {
            const std::size_t j = (i + 1u) % n;
            const P3 a = ring_pt(r0, i);
            const P3 b = ring_pt(r0, j);
            const P3 c = ring_pt(r1, j);
            const P3 d = ring_pt(r1, i);
            const P3 face_mid = p3_scale(p3_add(p3_add(a, b), p3_add(c, d)), 0.25f);
            P3 outward = p3_sub(face_mid, mid_center);
            if (p3_dot(outward, outward) < 1e-8f) {
                outward = {1.0f, 0.0f, 0.0f};
            }
            push_flat_quad_outward(out, a, b, c, d, outward);
        }
    }

    if (cap_bottom) {
        const LoftRing& rb = rings.front();
        const P3 center{rb.cx, rb.y, rb.cz};
        const P3 down_dir = (rings.back().y >= rb.y) ? P3{0.0f, -1.0f, 0.0f} : P3{0.0f, 1.0f, 0.0f};
        for (std::size_t i = 0u; i < n; ++i) {
            const std::size_t j = (i + 1u) % n;
            push_flat_tri_outward(out, center, ring_pt(rb, j), ring_pt(rb, i), down_dir);
        }
    }
    if (cap_top) {
        const LoftRing& rt = rings.back();
        const P3 center{rt.cx, rt.y, rt.cz};
        const P3 up_dir = (rt.y >= rings.front().y) ? P3{0.0f, 1.0f, 0.0f} : P3{0.0f, -1.0f, 0.0f};
        for (std::size_t i = 0u; i < n; ++i) {
            const std::size_t j = (i + 1u) % n;
            push_flat_tri_outward(out, center, ring_pt(rt, i), ring_pt(rt, j), up_dir);
        }
    }
}

void append_beveled_block(
    std::vector<MeshVertex>& out,
    float cx,
    float cy,
    float cz,
    float sx,
    float sy,
    float sz,
    float bevel = 0.16f) {
    const float hx = sx * 0.5f;
    const float hy = sy * 0.5f;
    const float hz = sz * 0.5f;
    const float bv = std::clamp(bevel, 0.04f, 0.35f);
    const float b_y = hy * bv;
    const float r_in = 1.0f - bv * 0.72f;
    const std::vector<LoftRing> rings = {
        make_sym_oct_ring(cy - hy, cx, cz, hx * r_in, hz * r_in, 0.24f),
        make_sym_oct_ring(cy - hy + b_y, cx, cz, hx, hz, 0.22f),
        make_sym_oct_ring(cy + hy - b_y, cx, cz, hx, hz, 0.22f),
        make_sym_oct_ring(cy + hy, cx, cz, hx * r_in, hz * r_in, 0.24f),
    };
    append_lofted_prism(out, rings, true, true);
}

[[nodiscard]] float signed_area_2d(const std::vector<P2>& poly) noexcept {
    float area = 0.0f;
    const std::size_t n = poly.size();
    for (std::size_t i = 0u; i < n; ++i) {
        const P2& a = poly[i];
        const P2& b = poly[(i + 1u) % n];
        area += (a.x * b.y - b.x * a.y);
    }
    return 0.5f * area;
}

[[nodiscard]] float cross_2d(P2 a, P2 b, P2 c) noexcept {
    return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

[[nodiscard]] bool point_in_tri_2d(P2 p, P2 a, P2 b, P2 c) noexcept {
    const float c1 = cross_2d(a, b, p);
    const float c2 = cross_2d(b, c, p);
    const float c3 = cross_2d(c, a, p);
    return (c1 >= -1e-6f && c2 >= -1e-6f && c3 >= -1e-6f);
}

// Triangulates a simple CCW 2D polygon via ear clipping into index triplets.
[[nodiscard]] std::vector<std::array<std::size_t, 3>> ear_clip_ccw(const std::vector<P2>& poly) {
    std::vector<std::array<std::size_t, 3>> tris;
    const std::size_t n = poly.size();
    if (n < 3u) {
        return tris;
    }
    std::vector<std::size_t> rem(n);
    for (std::size_t i = 0u; i < n; ++i) {
        rem[i] = i;
    }
    int guard = static_cast<int>(n * n + 8u);
    while (rem.size() > 3u && guard-- > 0) {
        bool clipped = false;
        const std::size_t m = rem.size();
        for (std::size_t i = 0u; i < m; ++i) {
            const std::size_t i_prev = rem[(i + m - 1u) % m];
            const std::size_t i_curr = rem[i];
            const std::size_t i_next = rem[(i + 1u) % m];
            const P2 a = poly[i_prev];
            const P2 b = poly[i_curr];
            const P2 c = poly[i_next];
            if (cross_2d(a, b, c) <= 1e-6f) {
                continue;
            }
            bool contains_other = false;
            for (std::size_t k = 0u; k < m; ++k) {
                const std::size_t idx = rem[k];
                if (idx == i_prev || idx == i_curr || idx == i_next) {
                    continue;
                }
                if (point_in_tri_2d(poly[idx], a, b, c)) {
                    contains_other = true;
                    break;
                }
            }
            if (!contains_other) {
                tris.push_back({i_prev, i_curr, i_next});
                rem.erase(rem.begin() + static_cast<std::ptrdiff_t>(i));
                clipped = true;
                break;
            }
        }
        if (!clipped) {
            // Fallback fan for nearly-collinear edge
            tris.push_back({rem[0], rem[1], rem[2]});
            rem.erase(rem.begin() + 1);
        }
    }
    if (rem.size() == 3u) {
        tris.push_back({rem[0], rem[1], rem[2]});
    }
    return tris;
}

// Extrudes a simple 2D polygon in XY (+X forward, +Y up) symmetrically along Z around z_center.
void append_extruded_xy_profile(
    std::vector<MeshVertex>& out,
    const std::vector<P2>& raw_poly,
    float half_z,
    float z_center = 0.0f,
    float tip_taper = 1.0f) {
    if (raw_poly.size() < 3u || half_z <= 1e-5f) {
        return;
    }
    std::vector<P2> poly = raw_poly;
    if (signed_area_2d(poly) < 0.0f) {
        std::reverse(poly.begin(), poly.end());
    }
    const auto tris = ear_clip_ccw(poly);
    const float z_pos = z_center + half_z;
    const float z_neg = z_center - half_z;

    // Centroid for optional slight bevel taper on +Z/-Z cap faces
    P2 cen{0.0f, 0.0f};
    for (const P2& p : poly) {
        cen.x += p.x;
        cen.y += p.y;
    }
    cen.x /= static_cast<float>(poly.size());
    cen.y /= static_cast<float>(poly.size());

    auto cap_pt = [&](const P2& p, float z) -> P3 {
        return {
            cen.x + (p.x - cen.x) * tip_taper,
            cen.y + (p.y - cen.y) * tip_taper,
            z,
        };
    };

    // +Z and -Z faces
    for (const auto& t : tris) {
        const P3 a_p = cap_pt(poly[t[0]], z_pos);
        const P3 b_p = cap_pt(poly[t[1]], z_pos);
        const P3 c_p = cap_pt(poly[t[2]], z_pos);
        push_flat_tri_outward(out, a_p, b_p, c_p, P3{0.0f, 0.0f, 1.0f});

        const P3 a_n = cap_pt(poly[t[0]], z_neg);
        const P3 b_n = cap_pt(poly[t[1]], z_neg);
        const P3 c_n = cap_pt(poly[t[2]], z_neg);
        push_flat_tri_outward(out, a_n, c_n, b_n, P3{0.0f, 0.0f, -1.0f});
    }

    // Side perimeter quads (for CCW poly in XY, outward 2D normal for edge (a->b) is (dy, -dx))
    const std::size_t n = poly.size();
    for (std::size_t i = 0u; i < n; ++i) {
        const P2 p0 = poly[i];
        const P2 p1 = poly[(i + 1u) % n];
        const P3 outward{p1.y - p0.y, -(p1.x - p0.x), 0.0f};
        const P3 a_p = cap_pt(p0, z_pos);
        const P3 b_p = cap_pt(p1, z_pos);
        const P3 b_n = cap_pt(p1, z_neg);
        const P3 a_n = cap_pt(p0, z_neg);
        push_flat_quad_outward(out, a_p, a_n, b_n, b_p, outward);
    }
}

// Extrudes a 2D polygon in ZY (character front view: +Z right, +Y up) along X around x_center.
void append_extruded_zy_profile(
    std::vector<MeshVertex>& out,
    const std::vector<P2>& raw_poly_zy,
    float half_x,
    float x_center = 0.0f) {
    if (raw_poly_zy.size() < 3u || half_x <= 1e-5f) {
        return;
    }
    std::vector<P2> poly = raw_poly_zy;
    if (signed_area_2d(poly) < 0.0f) {
        std::reverse(poly.begin(), poly.end());
    }
    const auto tris = ear_clip_ccw(poly);
    const float x_pos = x_center + half_x;
    const float x_neg = x_center - half_x;

    for (const auto& t : tris) {
        const P3 a_p{x_pos, poly[t[0]].y, poly[t[0]].x};
        const P3 b_p{x_pos, poly[t[1]].y, poly[t[1]].x};
        const P3 c_p{x_pos, poly[t[2]].y, poly[t[2]].x};
        push_flat_tri_outward(out, a_p, b_p, c_p, P3{1.0f, 0.0f, 0.0f});

        const P3 a_n{x_neg, poly[t[0]].y, poly[t[0]].x};
        const P3 b_n{x_neg, poly[t[1]].y, poly[t[1]].x};
        const P3 c_n{x_neg, poly[t[2]].y, poly[t[2]].x};
        push_flat_tri_outward(out, a_n, c_n, b_n, P3{-1.0f, 0.0f, 0.0f});
    }

    const std::size_t n = poly.size();
    for (std::size_t i = 0u; i < n; ++i) {
        const P2 p0 = poly[i];
        const P2 p1 = poly[(i + 1u) % n];
        // In ZY plane (z=p.x, y=p.y), outward normal for CCW edge (p0->p1) is (0, -(p1.x-p0.x), p1.y-p0.y)
        const P3 outward{0.0f, -(p1.x - p0.x), p1.y - p0.y};
        const P3 a_p{x_pos, p0.y, p0.x};
        const P3 b_p{x_pos, p1.y, p1.x};
        const P3 b_n{x_neg, p1.y, p1.x};
        const P3 a_n{x_neg, p0.y, p0.x};
        push_flat_quad_outward(out, a_p, b_p, b_n, a_n, outward);
    }
}

// Projects a convex 4-corner quad in (z, y) conformally onto the +X front hemisphere of an ellipsoid
// centered at (0, cy, 0) with radii (rx, ry, rz). Uses a 2x2 subdivided curved shell with back embedded
// at inner_scale (< 1.0) and front hugging closely at outer_scale (~1.03) so zero corners float!
void append_conformal_ellipsoid_quad(
    std::vector<MeshVertex>& out,
    const std::array<P2, 4>& quad_zy,
    float cy,
    float rx,
    float ry,
    float rz,
    float inner_scale,
    float outer_scale) {
    auto eval_uv = [&](float u, float v) noexcept -> P2 {
        // Bilinear interpolation across quad_zy[0..3] (0=BL, 1=BR, 2=TR, 3=TL in (z,y))
        const float w0 = (1.0f - u) * (1.0f - v);
        const float w1 = u * (1.0f - v);
        const float w2 = u * v;
        const float w3 = (1.0f - u) * v;
        return P2{
            w0 * quad_zy[0].x + w1 * quad_zy[1].x + w2 * quad_zy[2].x + w3 * quad_zy[3].x,
            w0 * quad_zy[0].y + w1 * quad_zy[1].y + w2 * quad_zy[2].y + w3 * quad_zy[3].y,
        };
    };

    auto project_pt = [&](P2 zy, float scale) noexcept -> P3 {
        const float nz = zy.x / rz;
        const float ny = (zy.y - cy) / ry;
        const float rem = std::max(0.04f, 1.0f - nz * nz - ny * ny);
        const float nx = std::sqrt(rem);
        return P3{
            nx * rx * scale,
            cy + ny * ry * scale,
            nz * rz * scale,
        };
    };

    constexpr int kSub = 2;
    P3 front[kSub + 1][kSub + 1];
    P3 back[kSub + 1][kSub + 1];
    for (int iu = 0; iu <= kSub; ++iu) {
        const float u = static_cast<float>(iu) / static_cast<float>(kSub);
        for (int iv = 0; iv <= kSub; ++iv) {
            const float v = static_cast<float>(iv) / static_cast<float>(kSub);
            const P2 zy = eval_uv(u, v);
            front[iu][iv] = project_pt(zy, outer_scale);
            back[iu][iv] = project_pt(zy, inner_scale);
        }
    }

    const P3 center{0.0f, cy, 0.0f};
    for (int iu = 0; iu < kSub; ++iu) {
        for (int iv = 0; iv < kSub; ++iv) {
            const P3 f00 = front[iu][iv];
            const P3 f10 = front[iu + 1][iv];
            const P3 f11 = front[iu + 1][iv + 1];
            const P3 f01 = front[iu][iv + 1];
            const P3 out_ref{
                0.25f * (f00.x + f10.x + f11.x + f01.x) - center.x,
                0.25f * (f00.y + f10.y + f11.y + f01.y) - center.y,
                0.25f * (f00.z + f10.z + f11.z + f01.z) - center.z,
            };
            push_flat_quad_outward(out, f00, f10, f11, f01, out_ref);

            const P3 b00 = back[iu][iv];
            const P3 b10 = back[iu + 1][iv];
            const P3 b11 = back[iu + 1][iv + 1];
            const P3 b01 = back[iu][iv + 1];
            const P3 in_ref{-out_ref.x, -out_ref.y, -out_ref.z};
            push_flat_quad_outward(out, b00, b01, b11, b10, in_ref);
        }
    }

    // Perimeter rim connecting front and back curved shells cleanly
    std::vector<std::pair<P3, P3>> rim;
    rim.reserve(static_cast<std::size_t>(kSub * 4));
    for (int iu = 0; iu < kSub; ++iu) rim.emplace_back(front[iu][0], back[iu][0]);
    for (int iv = 0; iv < kSub; ++iv) rim.emplace_back(front[kSub][iv], back[kSub][iv]);
    for (int iu = kSub; iu > 0; --iu) rim.emplace_back(front[iu][kSub], back[iu][kSub]);
    for (int iv = kSub; iv > 0; --iv) rim.emplace_back(front[0][iv], back[0][iv]);

    const P3 mid_pt = front[1][1];
    for (std::size_t i = 0u; i < rim.size(); ++i) {
        const auto& a = rim[i];
        const auto& b = rim[(i + 1u) % rim.size()];
        const P3 edge_mid{
            0.5f * (a.first.x + b.first.x) - mid_pt.x,
            0.5f * (a.first.y + b.first.y) - mid_pt.y,
            0.5f * (a.first.z + b.first.z) - mid_pt.z,
        };
        push_flat_quad_outward(out, a.first, b.first, b.second, a.second, edge_mid);
    }
}

void transform_vertices(
    std::vector<MeshVertex>& verts,
    P3 translate,
    P3 scale,
    float rot_x_rad = 0.0f,
    float rot_z_rad = 0.0f) noexcept {
    const float cx = std::cos(rot_x_rad), sx = std::sin(rot_x_rad);
    const float cz = std::cos(rot_z_rad), sz = std::sin(rot_z_rad);
    for (MeshVertex& v : verts) {
        float px = v.px * scale.x;
        float py = v.py * scale.y;
        float pz = v.pz * scale.z;
        // Rotate around X then Z
        float py1 = py * cx - pz * sx;
        float pz1 = py * sx + pz * cx;
        float px2 = px * cz - py1 * sz;
        float py2 = px * sz + py1 * cz;
        v.px = px2 + translate.x;
        v.py = py2 + translate.y;
        v.pz = pz1 + translate.z;

        float nx = v.nx / (std::fabs(scale.x) > 1e-5f ? scale.x : 1.0f);
        float ny = v.ny / (std::fabs(scale.y) > 1e-5f ? scale.y : 1.0f);
        float nz = v.nz / (std::fabs(scale.z) > 1e-5f ? scale.z : 1.0f);
        float ny1 = ny * cx - nz * sx;
        float nz1 = ny * sx + nz * cx;
        float nx2 = nx * cz - ny1 * sz;
        float ny2 = nx * sz + ny1 * cz;
        const P3 nn = p3_norm({nx2, ny2, nz1});
        v.nx = nn.x;
        v.ny = nn.y;
        v.nz = nn.z;
    }
}

void mirror_submeshes_z(
    const std::vector<SculptedSubMesh>& src,
    std::vector<SculptedSubMesh>& dst) {
    dst.clear();
    dst.reserve(src.size());
    for (const SculptedSubMesh& sm : src) {
        SculptedSubMesh m = sm;
        for (std::size_t i = 0u; i + 2u < m.vertices.size(); i += 3u) {
            for (std::size_t k = 0u; k < 3u; ++k) {
                m.vertices[i + k].pz = -m.vertices[i + k].pz;
                m.vertices[i + k].nz = -m.vertices[i + k].nz;
            }
            // Flip winding to preserve outward normal after negative-Z reflection
            std::swap(m.vertices[i + 1u], m.vertices[i + 2u]);
        }
        dst.push_back(std::move(m));
    }
}

void append_submesh(
    std::vector<SculptedSubMesh>& dst,
    std::vector<MeshVertex>&& verts,
    ArmorMaterialRole role,
    float spec = 0.82f,
    float emissive = 0.0f) {
    if (!verts.empty()) {
        dst.push_back(SculptedSubMesh{std::move(verts), role, spec, emissive});
    }
}

// Reusable sculpted Brutalist Prism limb templates (y in [-0.5, +0.5], +X forward)
// Shrink-wrapped close to bone axes with athletic joint pinches & crisp faceted armor tapers!
void add_standard_upper_arm(std::vector<SculptedSubMesh>& dst, float r, float cuff_accent_frac = 0.0f) {
    std::vector<MeshVertex> obs;
    append_lofted_prism(obs, {
        make_hex_ring(-0.48f, 0.0f, 0.0f, r * 0.98f, r * 0.94f),
        make_hex_ring(-0.14f, 0.01f * r, 0.0f, r * 0.94f, r * 0.86f),
        make_hex_ring(0.24f, 0.0f, 0.0f, r * 0.72f, r * 0.68f),
        make_hex_ring(0.48f, 0.0f, 0.0f, r * 0.64f, r * 0.62f),
    });
    append_submesh(dst, std::move(obs), ArmorMaterialRole::Obsidian, 0.74f, 0.0f);

    if (cuff_accent_frac > 0.01f) {
        std::vector<MeshVertex> acc;
        append_beveled_block(acc, r * 0.56f, 0.0f, 0.0f, r * 0.52f, 0.30f * cuff_accent_frac, r * 0.78f, 0.18f);
        append_submesh(dst, std::move(acc), ArmorMaterialRole::Accent, 0.85f, 0.18f);
    }
}

void add_flared_gauntlet_forearm(
    std::vector<SculptedSubMesh>& dst,
    float r,
    float flare,
    bool accent_main_shell,
    bool add_elbow_spur) {
    // Sleek pinched elbow -> sculpted angular mid-gauntlet -> crisp flared cuff -> fitted wrist
    std::vector<MeshVertex> main_shell;
    append_lofted_prism(main_shell, {
        make_sym_oct_ring(-0.46f, 0.0f, 0.0f, r * 0.68f, r * 0.66f, 0.26f),
        make_oct_ring(-0.14f, 0.02f * r, 0.0f, r * 1.00f, r * 0.92f, r * 0.90f, r * 0.90f, 0.24f),
        make_oct_ring(0.22f, 0.03f * r, 0.0f, r * (1.02f * flare), r * (0.94f * flare), r * (0.96f * flare), r * (0.96f * flare), 0.22f),
        make_sym_oct_ring(0.44f, 0.01f * r, 0.0f, r * (0.82f * flare), r * (0.80f * flare), 0.26f),
    });
    append_submesh(
        dst, std::move(main_shell),
        accent_main_shell ? ArmorMaterialRole::Accent : ArmorMaterialRole::Obsidian,
        0.86f, accent_main_shell ? 0.08f : 0.0f);

    // Crisp slim accent wrist cuff band + outer glowing seam
    std::vector<MeshVertex> cuff;
    append_lofted_prism(cuff, {
        make_sym_oct_ring(0.20f, 0.02f * r, 0.0f, r * (1.08f * flare), r * (1.04f * flare), 0.22f),
        make_sym_oct_ring(0.36f, 0.02f * r, 0.0f, r * (1.04f * flare), r * (1.00f * flare), 0.22f),
    });
    append_submesh(dst, std::move(cuff), ArmorMaterialRole::Accent, 0.90f, 0.16f);

    std::vector<MeshVertex> seam;
    append_beveled_block(seam, r * (0.98f * flare), 0.04f, 0.0f, r * 0.24f, 0.42f, r * 0.24f, 0.18f);
    append_submesh(dst, std::move(seam), ArmorMaterialRole::Emissive, 0.92f, 0.62f);

    if (add_elbow_spur) {
        // Striker razor backward-raked forearm blade fin along -X near elbow
        std::vector<MeshVertex> spur;
        append_extruded_xy_profile(spur, {
            {-r * 0.62f, -0.26f},
            {-r * 2.05f, -0.56f},
            {-r * 1.32f, 0.14f},
            {-r * 0.56f, 0.22f},
        }, r * 0.30f);
        append_submesh(dst, std::move(spur), ArmorMaterialRole::Accent, 0.90f, 0.20f);
    }
}

void add_tapered_thigh(std::vector<SculptedSubMesh>& dst, float r) {
    // Athletic shrink-wrapped quad: sculpted upper thigh tapering sharply into a lean knee joint
    std::vector<MeshVertex> obs;
    append_lofted_prism(obs, {
        make_oct_ring(-0.48f, 0.0f, 0.0f, r * 1.04f, r * 0.94f, r * 0.94f, r * 0.94f, 0.28f),
        make_oct_ring(-0.18f, 0.03f * r, 0.0f, r * 1.12f, r * 0.88f, r * 0.92f, r * 0.92f, 0.26f),
        make_oct_ring(0.20f, 0.01f * r, 0.0f, r * 0.80f, r * 0.72f, r * 0.74f, r * 0.74f, 0.28f),
        make_sym_oct_ring(0.48f, 0.0f, 0.0f, r * 0.66f, r * 0.64f, 0.28f),
    });
    append_submesh(dst, std::move(obs), ArmorMaterialRole::Obsidian, 0.78f, 0.0f);
}

void add_flared_shin_greave(
    std::vector<SculptedSubMesh>& dst,
    float r,
    float flare_bottom,
    float front_ridge,
    bool accent_ankle_band) {
    // Pinched knee -> crisp angular calf peak -> continuous slim ankle taper reaching y=+0.46
    // so shins seat seamlessly into the low-cut boot opening at every knee bend angle!
    std::vector<MeshVertex> obs;
    append_lofted_prism(obs, {
        make_oct_ring(-0.48f, 0.01f * r, 0.0f, r * 0.68f, r * 0.62f, r * 0.66f, r * 0.66f, 0.28f),
        make_oct_ring(-0.14f, 0.05f * r, 0.0f, r * (1.02f + front_ridge), r * 0.90f, r * 0.84f, r * 0.84f, 0.24f),
        make_oct_ring(0.16f, 0.01f * r, 0.0f, r * (0.64f * flare_bottom), r * (0.58f * flare_bottom), r * (0.60f * flare_bottom), r * (0.60f * flare_bottom), 0.26f),
        make_oct_ring(0.34f, 0.00f, 0.0f, r * (0.52f * flare_bottom), r * (0.50f * flare_bottom), r * (0.52f * flare_bottom), r * (0.52f * flare_bottom), 0.28f),
        make_oct_ring(0.46f, 0.00f, 0.0f, r * (0.46f * flare_bottom), r * (0.45f * flare_bottom), r * (0.46f * flare_bottom), r * (0.46f * flare_bottom), 0.28f),
    });
    append_submesh(dst, std::move(obs), ArmorMaterialRole::Obsidian, 0.82f, 0.0f);

    if (accent_ankle_band) {
        // Sleek fitted ankle band hugging the tapered lower shin just above the boot rim (y = 0.22..0.32)
        std::vector<MeshVertex> band;
        append_lofted_prism(band, {
            make_oct_ring(0.22f, 0.01f * r, 0.0f, r * (0.66f * flare_bottom), r * (0.60f * flare_bottom), r * (0.64f * flare_bottom), r * (0.64f * flare_bottom), 0.24f),
            make_oct_ring(0.32f, 0.01f * r, 0.0f, r * (0.62f * flare_bottom), r * (0.58f * flare_bottom), r * (0.60f * flare_bottom), r * (0.60f * flare_bottom), 0.24f),
        });
        append_submesh(dst, std::move(band), ArmorMaterialRole::Accent, 0.88f, 0.16f);
    }
}

void add_armored_fist(std::vector<SculptedSubMesh>& dst, float s, bool accent_knuckle_shell) {
    std::vector<MeshVertex> main_fist;
    append_lofted_prism(main_fist, {
        make_oct_ring(-s * 0.42f, 0.0f, 0.0f, s * 0.42f, s * 0.36f, s * 0.38f, s * 0.38f, 0.26f),
        make_oct_ring(-s * 0.05f, s * 0.03f, 0.0f, s * 0.50f, s * 0.42f, s * 0.44f, s * 0.44f, 0.22f),
        make_oct_ring(s * 0.30f, s * 0.02f, 0.0f, s * 0.46f, s * 0.40f, s * 0.42f, s * 0.42f, 0.24f),
        make_oct_ring(s * 0.46f, 0.0f, 0.0f, s * 0.34f, s * 0.30f, s * 0.32f, s * 0.32f, 0.26f),
    });
    append_submesh(
        dst, std::move(main_fist),
        accent_knuckle_shell ? ArmorMaterialRole::Accent : ArmorMaterialRole::Obsidian,
        0.86f, accent_knuckle_shell ? 0.10f : 0.0f);

    // Armored knuckle guard plate on +X face
    std::vector<MeshVertex> knuck;
    append_beveled_block(knuck, s * 0.36f, 0.0f, 0.0f, s * 0.22f, s * 0.50f, s * 0.68f, 0.18f);
    append_submesh(dst, std::move(knuck), ArmorMaterialRole::Accent, 0.90f, 0.20f);
}

// Sculpted low-cut cyber combat boot with bold forward toe-box, sleek instep, distinct heel,
// and flat sole at y = 0.0 — avoids tall detached high-top cuffs so the shin flows seamlessly into the ankle!
void add_armored_boot(
    std::vector<SculptedSubMesh>& dst,
    float len,
    float h,
    float w,
    bool glowing_sole_trim,
    bool skate_hover_pad = false) {
    const float sole_h = h * 0.26f;
    // Bold elongated sole extending cleanly forward (+X) & rearward (-X) for grounded combat-boot stance
    std::vector<MeshVertex> sole;
    append_lofted_prism(sole, {
        make_tapered_front_ring(0.0f, len * 0.16f, len * 0.60f, len * 0.34f, w * 0.50f, 0.56f, 0.68f),
        make_tapered_front_ring(sole_h, len * 0.15f, len * 0.58f, len * 0.33f, w * 0.48f, 0.54f, 0.66f),
    });
    append_submesh(
        dst, std::move(sole),
        glowing_sole_trim ? ArmorMaterialRole::Accent : ArmorMaterialRole::Obsidian,
        0.88f, glowing_sole_trim ? 0.18f : 0.0f);

    // Sculpted low-cut upper sloping smoothly from bold toe-cap into a flush ankle opening at h * 0.78
    std::vector<MeshVertex> upper;
    append_lofted_prism(upper, {
        make_tapered_front_ring(sole_h, len * 0.14f, len * 0.55f, len * 0.31f, w * 0.45f, 0.52f, 0.64f),
        make_tapered_front_ring(h * 0.52f, len * 0.08f, len * 0.42f, len * 0.26f, w * 0.39f, 0.48f, 0.62f),
        make_tapered_front_ring(h * 0.78f, 0.0f, len * 0.20f, len * 0.20f, w * 0.32f, 0.54f, 0.66f),
    });
    append_submesh(dst, std::move(upper), ArmorMaterialRole::Obsidian, 0.82f, 0.0f);

    // Flush low-profile instep vamp accent strip seated neatly on the forward boot upper
    std::vector<MeshVertex> strap;
    append_beveled_block(strap, len * 0.18f, h * 0.48f, 0.0f, len * 0.24f, h * 0.14f, w * 0.56f, 0.20f);
    append_submesh(dst, std::move(strap), ArmorMaterialRole::Accent, 0.88f, 0.16f);

    if (skate_hover_pad) {
        std::vector<MeshVertex> pad;
        append_beveled_block(pad, len * 0.15f, sole_h * 0.42f, 0.0f, len * 0.90f, sole_h * 0.55f, w * 0.94f, 0.18f);
        append_submesh(dst, std::move(pad), ArmorMaterialRole::Emissive, 0.94f, 0.72f);
    }
}

void add_knee_shield(std::vector<SculptedSubMesh>& dst, float sx, float sy, float sz, bool emissive_core) {
    std::vector<MeshVertex> shield;
    append_lofted_prism(shield, {
        make_hex_ring(-sy * 0.50f, sx * 0.42f, 0.0f, sx * 0.36f, sz * 0.36f),
        make_hex_ring(0.0f, sx * 0.62f, 0.0f, sx * 0.48f, sz * 0.48f),
        make_hex_ring(sy * 0.50f, sx * 0.36f, 0.0f, sx * 0.30f, sz * 0.32f),
    });
    append_submesh(
        dst, std::move(shield),
        emissive_core ? ArmorMaterialRole::Emissive : ArmorMaterialRole::Accent,
        0.90f, emissive_core ? 0.74f : 0.22f);
}

void add_pelvis_belt(std::vector<SculptedSubMesh>& dst, float rx, float rz, float h) {
    std::vector<MeshVertex> obs;
    append_lofted_prism(obs, {
        make_oct_ring(-h * 0.52f, 0.0f, 0.0f, rx * 0.82f, rx * 0.80f, rz * 0.78f, rz * 0.78f, 0.28f),
        make_oct_ring(0.0f, 0.01f, 0.0f, rx * 0.98f, rx * 0.92f, rz * 1.00f, rz * 1.00f, 0.26f),
        make_oct_ring(h * 0.52f, 0.0f, 0.0f, rx * 0.88f, rx * 0.86f, rz * 0.88f, rz * 0.88f, 0.28f),
    });
    append_submesh(dst, std::move(obs), ArmorMaterialRole::Obsidian, 0.78f, 0.0f);

    std::vector<MeshVertex> trim;
    append_beveled_block(trim, rx * 0.90f, h * 0.08f, 0.0f, 0.05f, h * 0.36f, rz * 1.15f, 0.18f);
    append_submesh(dst, std::move(trim), ArmorMaterialRole::Accent, 0.90f, 0.28f);
}

// =========================================================================
// Headgear Builders (reused by both native fighter & Zephyr InhaleCopy!)
// =========================================================================

void build_vanguard_head_accessory(std::vector<SculptedSubMesh>& dst, float y_offset) {
    // Full-crown Spartan cyber-mohawk crest hugging from top brow (+X) back around the skull dome (-X)!
    std::vector<MeshVertex> crest;
    append_extruded_xy_profile(crest, {
        {-0.18f, y_offset - 0.12f},
        {-0.23f, y_offset - 0.02f},
        {-0.19f, y_offset + 0.12f},
        {-0.05f, y_offset + 0.22f},
        {0.13f,  y_offset + 0.19f},
        {0.10f,  y_offset + 0.03f},
        {-0.04f, y_offset + 0.05f},
        {-0.13f, y_offset - 0.04f},
    }, 0.034f, 0.0f, 0.92f);
    append_submesh(dst, std::move(crest), ArmorMaterialRole::Accent, 0.90f, 0.18f);

    // Crisp beveled glowing upper crest spine following the mohawk arc
    std::vector<MeshVertex> spine;
    append_extruded_xy_profile(spine, {
        {-0.225f, y_offset - 0.01f},
        {-0.185f, y_offset + 0.13f},
        {-0.045f, y_offset + 0.235f},
        {0.138f,  y_offset + 0.205f},
        {0.120f,  y_offset + 0.165f},
        {-0.045f, y_offset + 0.190f},
        {-0.155f, y_offset + 0.095f},
        {-0.190f, y_offset - 0.025f},
    }, 0.018f, 0.0f, 0.96f);
    append_submesh(dst, std::move(spine), ArmorMaterialRole::Emissive, 0.95f, 0.64f);
}

void build_striker_head_accessory(std::vector<SculptedSubMesh>& dst, float y_offset) {
    // Sweeping 3-blade jagged crimson shark-fin mohawk hugging from front brow all the way down rear skull!
    std::vector<MeshVertex> fin;
    append_extruded_xy_profile(fin, {
        {-0.15f, y_offset - 0.12f},  // rear skull base
        {-0.26f, y_offset - 0.03f},  // 3rd (lower rear) blade tip
        {-0.18f, y_offset + 0.03f},  // notch 2
        {-0.29f, y_offset + 0.14f},  // 2nd (mid swept) blade tip
        {-0.15f, y_offset + 0.15f},  // notch 1
        {-0.14f, y_offset + 0.28f},  // 1st (tallest forward-swept) crest tip!
        {0.05f,  y_offset + 0.18f},  // sleek aero leading edge
        {0.13f,  y_offset + 0.02f},  // forehead root
        {0.02f,  y_offset + 0.05f},  // dome inner arc
        {-0.09f, y_offset - 0.01f},
    }, 0.028f, 0.0f, 0.90f);
    append_submesh(dst, std::move(fin), ArmorMaterialRole::Accent, 0.90f, 0.20f);

    std::vector<MeshVertex> glow_tip;
    append_extruded_xy_profile(glow_tip, {
        {-0.14f, y_offset + 0.285f},
        {0.05f,  y_offset + 0.185f},
        {0.02f,  y_offset + 0.145f},
        {-0.10f, y_offset + 0.215f},
    }, 0.015f, 0.0f, 0.95f);
    append_submesh(dst, std::move(glow_tip), ArmorMaterialRole::Emissive, 0.94f, 0.62f);
}

void build_blitz_head_accessory(std::vector<SculptedSubMesh>& dst, float y_offset, bool include_hubs) {
    // Taller, razor-sharp backward-swept glowing twin needle ear-antennas + circular ear hubs
    for (float side : {-1.0f, 1.0f}) {
        std::vector<MeshVertex> ear;
        append_extruded_xy_profile(ear, {
            {-0.05f, y_offset - 0.02f},
            {-0.24f, y_offset + 0.30f},
            {0.00f,  y_offset + 0.15f},
            {0.05f,  y_offset - 0.01f},
        }, 0.024f, side * 0.135f, 0.82f);
        transform_vertices(ear, {0.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}, side * 0.16f, 0.0f);
        append_submesh(dst, std::move(ear), ArmorMaterialRole::Emissive, 0.95f, 0.78f);

        if (include_hubs) {
            std::vector<MeshVertex> hub;
            append_beveled_block(hub, -0.01f, y_offset - 0.11f, side * 0.152f, 0.115f, 0.115f, 0.048f, 0.30f);
            append_submesh(dst, std::move(hub), ArmorMaterialRole::Obsidian, 0.84f, 0.0f);
            std::vector<MeshVertex> hub_ring;
            append_beveled_block(hub_ring, -0.01f, y_offset - 0.11f, side * 0.178f, 0.075f, 0.075f, 0.020f, 0.30f);
            append_submesh(dst, std::move(hub_ring), ArmorMaterialRole::Emissive, 0.92f, 0.70f);
        }
    }
}

void build_titan_head_accessory(std::vector<SculptedSubMesh>& dst, float y_offset, bool include_brow) {
    if (include_brow) {
        // Raised central armored forehead spine + fierce overhanging brow plate
        std::vector<MeshVertex> brow;
        append_beveled_block(brow, 0.04f, y_offset + 0.04f, 0.0f, 0.24f, 0.065f, 0.32f, 0.24f);
        append_beveled_block(brow, 0.01f, y_offset + 0.09f, 0.0f, 0.26f, 0.065f, 0.095f, 0.22f);
        append_submesh(dst, std::move(brow), ArmorMaterialRole::Obsidian, 0.84f, 0.0f);
    }
    // Sculpted curved faceted asymmetric golden horns sweeping outward (+-Z) and upward (+Y) in ZY plane!
    // LEFT horn (-Z): shorter, thicker curved battle horn
    {
        std::vector<MeshVertex> horn_l;
        append_extruded_zy_profile(horn_l, {
            {-0.11f, y_offset + 0.00f},
            {-0.22f, y_offset + 0.08f},
            {-0.24f, y_offset + 0.22f},
            {-0.18f, y_offset + 0.14f},
            {-0.13f, y_offset + 0.06f},
        }, 0.034f, 0.03f);
        append_submesh(dst, std::move(horn_l), ArmorMaterialRole::Accent, 0.90f, 0.24f);
    }
    // RIGHT horn (+Z): taller, sharper sweeping juggernaut spire!
    {
        std::vector<MeshVertex> horn_r;
        append_extruded_zy_profile(horn_r, {
            {0.11f, y_offset + 0.00f},
            {0.23f, y_offset + 0.10f},
            {0.27f, y_offset + 0.33f},
            {0.19f, y_offset + 0.18f},
            {0.13f, y_offset + 0.07f},
        }, 0.036f, 0.03f);
        append_submesh(dst, std::move(horn_r), ArmorMaterialRole::Accent, 0.90f, 0.28f);
    }
}

void build_quake_head_accessory(std::vector<SculptedSubMesh>& dst, float y_offset, bool include_cheeks) {
    // Tight-fitting 3-prong beveled siege crown hugging the brow + central monolith crest + armored cheeks
    std::vector<MeshVertex> crown_band;
    append_lofted_prism(crown_band, {
        make_tapered_front_ring(y_offset + 0.00f, 0.02f, 0.185f, 0.155f, 0.195f, 0.56f, 0.68f),
        make_tapered_front_ring(y_offset + 0.075f, 0.025f, 0.195f, 0.160f, 0.205f, 0.58f, 0.68f),
    });
    append_submesh(dst, std::move(crown_band), ArmorMaterialRole::Obsidian, 0.84f, 0.0f);

    // Raised central monolith spire prong
    std::vector<MeshVertex> crest;
    append_beveled_block(crest, 0.02f, y_offset + 0.115f, 0.0f, 0.26f, 0.085f, 0.095f, 0.20f);
    append_submesh(dst, std::move(crest), ArmorMaterialRole::Accent, 0.90f, 0.22f);

    // Outer brow turret prongs flanking the crown
    for (float side : {-1.0f, 1.0f}) {
        std::vector<MeshVertex> turret;
        append_beveled_block(turret, 0.045f, y_offset + 0.105f, side * 0.165f, 0.125f, 0.068f, 0.060f, 0.18f);
        append_submesh(dst, std::move(turret), ArmorMaterialRole::Accent, 0.88f, 0.20f);

        if (include_cheeks) {
            std::vector<MeshVertex> cheek;
            append_beveled_block(cheek, 0.06f, y_offset - 0.115f, side * 0.155f, 0.16f, 0.15f, 0.055f, 0.20f);
            append_submesh(dst, std::move(cheek), ArmorMaterialRole::Obsidian, 0.82f, 0.0f);
        }
    }
}

void build_esper_head_accessory(std::vector<SculptedSubMesh>& dst, float y_offset) {
    // Concept A Cyber Baseball Cap: faceted segmented crown dome + angled forward brim + emerald trim
    std::vector<MeshVertex> crown;
    append_lofted_prism(crown, {
        make_tapered_front_ring(y_offset - 0.012f, 0.000f, 0.162f, 0.156f, 0.156f, 0.50f, 0.64f),
        make_tapered_front_ring(y_offset + 0.048f, -0.005f, 0.154f, 0.150f, 0.150f, 0.52f, 0.66f),
        make_tapered_front_ring(y_offset + 0.105f, -0.012f, 0.118f, 0.120f, 0.118f, 0.54f, 0.68f),
        make_tapered_front_ring(y_offset + 0.138f, -0.016f, 0.060f, 0.065f, 0.062f, 0.56f, 0.68f),
    });
    append_submesh(dst, std::move(crown), ArmorMaterialRole::Obsidian, 0.84f, 0.0f);

    // Subtle Accent crown band & apex button seam
    std::vector<MeshVertex> trim;
    append_lofted_prism(trim, {
        make_tapered_front_ring(y_offset - 0.004f, 0.002f, 0.168f, 0.160f, 0.160f, 0.50f, 0.64f),
        make_tapered_front_ring(y_offset + 0.020f, 0.002f, 0.165f, 0.158f, 0.158f, 0.50f, 0.64f),
    });
    append_beveled_block(trim, -0.016f, y_offset + 0.144f, 0.0f, 0.042f, 0.018f, 0.042f, 0.24f);
    append_submesh(dst, std::move(trim), ArmorMaterialRole::Accent, 0.90f, 0.28f);

    // Forward angled faceted baseball cap brim (+X, pitched downward ~11 deg)
    std::vector<MeshVertex> brim;
    append_extruded_xy_profile(brim, {
        {0.095f, y_offset + 0.018f},
        {0.292f, y_offset - 0.022f},
        {0.286f, y_offset - 0.042f},
        {0.090f, y_offset - 0.012f},
    }, 0.128f, 0.0f, 0.86f);
    append_submesh(dst, std::move(brim), ArmorMaterialRole::Obsidian, 0.86f, 0.0f);

    // Crisp luminous emerald leading-edge brim lip
    std::vector<MeshVertex> brim_edge;
    append_extruded_xy_profile(brim_edge, {
        {0.252f, y_offset - 0.013f},
        {0.298f, y_offset - 0.022f},
        {0.294f, y_offset - 0.036f},
        {0.248f, y_offset - 0.027f},
    }, 0.112f, 0.0f, 0.88f);
    append_submesh(dst, std::move(brim_edge), ArmorMaterialRole::Emissive, 0.94f, 0.72f);
}

void build_fluxo_hydro_head_accessory(std::vector<SculptedSubMesh>& dst, float y_offset, bool include_ear_mounts) {
    // Concept B Hydro Stance: swept twin aqua-cyan dorsal/ear fins + sleek brow ridge fin
    std::vector<MeshVertex> fin_emi;
    std::vector<MeshVertex> mount_obs;
    std::vector<MeshVertex> fin_acc;

    // Central sleek swept brow fin crest
    append_extruded_xy_profile(fin_acc, {
        {0.055f,  y_offset + 0.045f},
        {0.145f,  y_offset + 0.095f},
        {0.025f,  y_offset + 0.165f},
        {-0.165f, y_offset + 0.195f},
        {-0.125f, y_offset + 0.085f},
    }, 0.024f, 0.0f, 0.90f);

    // Swept twin aerodynamic aqua-cyan ear-fins angled upward & sharply tapered backward
    for (float side : {-1.0f, 1.0f}) {
        if (include_ear_mounts) {
            append_beveled_block(mount_obs, -0.015f, y_offset - 0.045f, side * 0.132f, 0.092f, 0.072f, 0.036f, 0.28f);
        }
        std::vector<MeshVertex> ear_fin;
        append_extruded_xy_profile(ear_fin, {
            {-0.015f, 0.00f},
            {0.055f,  0.025f},
            {-0.185f, 0.215f},
            {-0.080f, 0.015f},
        }, 0.013f, 0.0f, 0.80f);
        transform_vertices(ear_fin, {0.0f, y_offset + 0.010f, side * 0.136f}, {1.0f, 1.0f, 1.0f}, side * -0.32f, 0.0f);
        fin_emi.insert(fin_emi.end(), ear_fin.begin(), ear_fin.end());

        std::vector<MeshVertex> brow_trim;
        append_extruded_xy_profile(brow_trim, {
            {0.075f,  y_offset + 0.068f},
            {-0.075f, y_offset + 0.135f},
            {-0.165f, y_offset + 0.145f},
            {-0.035f, y_offset + 0.082f},
        }, 0.009f, side * 0.028f, 0.86f);
        fin_emi.insert(fin_emi.end(), brow_trim.begin(), brow_trim.end());
    }
    append_submesh(dst, std::move(mount_obs), ArmorMaterialRole::Obsidian, 0.86f, 0.0f);
    append_submesh(dst, std::move(fin_acc), ArmorMaterialRole::Accent, 0.90f, 0.28f);
    append_submesh(dst, std::move(fin_emi), ArmorMaterialRole::Emissive, 0.96f, 0.90f);
}

void build_fluxo_bio_head_accessory(std::vector<SculptedSubMesh>& dst, float y_offset, bool include_ear_mounts) {
    // Concept B Bio Stance: swept emerald blade ear-crests + central faceted jade crystal prism
    std::vector<MeshVertex> jade_emi;
    std::vector<MeshVertex> blade_acc;
    std::vector<MeshVertex> base_obs;

    std::vector<MeshVertex> prism;
    append_lofted_prism(prism, {
        make_hex_ring(0.00f, 0.0f, 0.0f, 0.058f, 0.044f),
        make_hex_ring(0.11f, -0.01f, 0.0f, 0.040f, 0.030f),
        make_hex_ring(0.17f, -0.02f, 0.0f, 0.010f, 0.010f),
    });
    transform_vertices(prism, {0.075f, y_offset + 0.04f, 0.0f}, {1.0f, 1.0f, 1.0f}, 0.0f, 0.28f);
    jade_emi.insert(jade_emi.end(), prism.begin(), prism.end());

    for (float side : {-1.0f, 1.0f}) {
        if (include_ear_mounts) {
            append_beveled_block(base_obs, -0.010f, y_offset - 0.030f, side * 0.138f, 0.088f, 0.068f, 0.036f, 0.28f);
        }
        std::vector<MeshVertex> blade;
        append_extruded_xy_profile(blade, {
            {-0.045f, -0.02f},
            {0.055f,   0.04f},
            {-0.045f,  0.29f},
            {-0.115f,  0.14f},
        }, 0.017f, 0.0f, 0.85f);
        transform_vertices(blade, {0.0f, y_offset + 0.01f, side * 0.145f}, {1.0f, 1.0f, 1.0f}, side * -0.20f, 0.0f);
        blade_acc.insert(blade_acc.end(), blade.begin(), blade.end());

        std::vector<MeshVertex> edge;
        append_extruded_xy_profile(edge, {
            {0.038f,  0.045f},
            {-0.042f, 0.295f},
            {-0.068f, 0.220f},
            {0.008f,  0.040f},
        }, 0.011f, 0.0f, 0.90f);
        transform_vertices(edge, {0.006f, y_offset + 0.01f, side * 0.147f}, {1.0f, 1.0f, 1.0f}, side * -0.20f, 0.0f);
        jade_emi.insert(jade_emi.end(), edge.begin(), edge.end());
    }
    append_submesh(dst, std::move(base_obs), ArmorMaterialRole::Obsidian, 0.84f, 0.0f);
    append_submesh(dst, std::move(blade_acc), ArmorMaterialRole::Accent, 0.90f, 0.34f);
    append_submesh(dst, std::move(jade_emi), ArmorMaterialRole::Emissive, 0.96f, 0.92f);
}

void build_fluxo_pyro_head_accessory(std::vector<SculptedSubMesh>& dst, float y_offset, bool include_brow_socket) {
    // Concept B Pyro Stance: twin swept molten crown horns curving upward + glowing ember brow peak
    std::vector<MeshVertex> horn_acc;
    std::vector<MeshVertex> horn_emi;
    std::vector<MeshVertex> mount_obs;

    if (include_brow_socket) {
        append_beveled_block(mount_obs, 0.05f, y_offset + 0.025f, 0.0f, 0.14f, 0.052f, 0.22f, 0.24f);
    }

    std::vector<MeshVertex> peak;
    append_extruded_xy_profile(peak, {
        {0.075f,  y_offset + 0.025f},
        {0.165f,  y_offset + 0.055f},
        {0.105f,  y_offset + 0.165f},
        {0.015f,  y_offset + 0.095f},
    }, 0.024f, 0.0f, 0.88f);
    horn_emi.insert(horn_emi.end(), peak.begin(), peak.end());

    for (float side : {-1.0f, 1.0f}) {
        std::vector<MeshVertex> lower;
        append_lofted_prism(lower, {
            make_hex_ring(0.00f,  0.00f,  0.0f, 0.048f, 0.042f),
            make_hex_ring(0.14f,  0.02f,  0.0f, 0.036f, 0.032f),
            make_hex_ring(0.28f, -0.02f,  0.0f, 0.024f, 0.022f),
            make_hex_ring(0.39f, -0.04f,  0.0f, 0.009f, 0.009f),
        });
        transform_vertices(lower, {0.030f, y_offset + 0.015f, side * 0.142f}, {1.0f, 1.0f, 1.0f}, side * 0.34f, -0.10f);
        horn_acc.insert(horn_acc.end(), lower.begin(), lower.end());

        std::vector<MeshVertex> core;
        append_lofted_prism(core, {
            make_hex_ring(0.06f,  0.015f, 0.0f, 0.028f, 0.024f),
            make_hex_ring(0.26f, -0.010f, 0.0f, 0.022f, 0.018f),
            make_hex_ring(0.41f, -0.038f, 0.0f, 0.008f, 0.008f),
        });
        transform_vertices(core, {0.048f, y_offset + 0.025f, side * 0.142f}, {1.0f, 1.0f, 1.0f}, side * 0.34f, -0.10f);
        horn_emi.insert(horn_emi.end(), core.begin(), core.end());
    }
    append_submesh(dst, std::move(mount_obs), ArmorMaterialRole::Obsidian, 0.86f, 0.0f);
    append_submesh(dst, std::move(horn_acc), ArmorMaterialRole::Accent, 0.90f, 0.42f);
    append_submesh(dst, std::move(horn_emi), ArmorMaterialRole::Emissive, 0.96f, 0.95f);
}

void rotate_verts_y(std::vector<MeshVertex>& verts, float yaw_rad) noexcept {
    const float cy = std::cos(yaw_rad), sy = std::sin(yaw_rad);
    for (MeshVertex& v : verts) {
        const float px = v.px * cy + v.pz * sy;
        const float pz = -v.px * sy + v.pz * cy;
        v.px = px;
        v.pz = pz;
        const float nx = v.nx * cy + v.nz * sy;
        const float nz = -v.nx * sy + v.nz * cy;
        v.nx = nx;
        v.nz = nz;
    }
}

void append_hex_flux_core(
    std::vector<MeshVertex>& bezel_obs,
    std::vector<MeshVertex>& core_emi,
    float x_front,
    float y_center,
    float radius,
    float depth) {
    // Vertical regular hexagon in YZ facing +X (Concept B signature chest Flux Core)
    std::vector<P2> outer_zy;
    std::vector<P2> inner_zy;
    constexpr float kStep = 6.28318530717958647692f / 6.0f;
    for (int i = 0; i < 6; ++i) {
        const float a = static_cast<float>(i) * kStep + 0.5235988f;
        outer_zy.push_back(P2{std::cos(a) * radius * 1.24f, y_center + std::sin(a) * radius * 1.24f});
        inner_zy.push_back(P2{std::cos(a) * radius * 0.86f, y_center + std::sin(a) * radius * 0.86f});
    }
    append_extruded_zy_profile(bezel_obs, outer_zy, depth, x_front);
    append_extruded_zy_profile(core_emi, inner_zy, depth * 1.16f, x_front + 0.008f);
}

void build_civic_head_accessory(std::vector<SculptedSubMesh>& dst, float y_offset, bool include_ear_hubs) {
    // Concept B Urban Architect Hard-Hat: faceted warm titanium-cream dome with central & flanking ridges,
    // dark collar band, round ear-hub discs with glowing chartreuse centers, and translucent glowing visor brim!
    std::vector<MeshVertex> dome;
    append_lofted_prism(dome, {
        make_tapered_front_ring(y_offset - 0.015f, -0.004f, 0.198f, 0.196f, 0.192f, 0.56f, 0.66f),
        make_tapered_front_ring(y_offset + 0.048f, -0.006f, 0.192f, 0.190f, 0.186f, 0.56f, 0.66f),
        make_tapered_front_ring(y_offset + 0.118f, -0.010f, 0.162f, 0.164f, 0.158f, 0.58f, 0.68f),
        make_tapered_front_ring(y_offset + 0.172f, -0.012f, 0.106f, 0.110f, 0.102f, 0.60f, 0.68f),
        make_tapered_front_ring(y_offset + 0.196f, -0.012f, 0.052f, 0.056f, 0.048f, 0.60f, 0.70f),
    });
    // Raised central structural crown ridge running front-to-back along the top
    append_extruded_xy_profile(dome, {
        {-0.170f, y_offset + 0.075f},
        {-0.135f, y_offset + 0.175f},
        {-0.030f, y_offset + 0.228f},
        {0.095f,  y_offset + 0.218f},
        {0.158f,  y_offset + 0.125f},
        {0.138f,  y_offset + 0.075f},
    }, 0.040f, 0.0f, 0.90f);
    // Flanking side structural ribs on hard-hat dome
    for (float side : {-1.0f, 1.0f}) {
        std::vector<MeshVertex> rib;
        append_extruded_xy_profile(rib, {
            {-0.145f, y_offset + 0.050f},
            {-0.090f, y_offset + 0.155f},
            {0.065f,  y_offset + 0.168f},
            {0.130f,  y_offset + 0.065f},
            {0.110f,  y_offset + 0.045f},
        }, 0.022f, side * 0.095f, 0.88f);
        dome.insert(dome.end(), rib.begin(), rib.end());
    }
    // Wrapped lower hard-hat brim rim lip around sides & rear
    append_lofted_prism(dome, {
        make_tapered_front_ring(y_offset - 0.028f, -0.008f, 0.212f, 0.212f, 0.208f, 0.58f, 0.68f),
        make_tapered_front_ring(y_offset + 0.002f, -0.006f, 0.204f, 0.204f, 0.200f, 0.58f, 0.68f),
    });
    append_submesh(dst, std::move(dome), ArmorMaterialRole::Shell, 0.62f, 0.0f);

    // Subtle dark obsidian collar seam between dome rim and glowing visor brim
    std::vector<MeshVertex> seam_band;
    append_lofted_prism(seam_band, {
        make_tapered_front_ring(y_offset - 0.032f, -0.004f, 0.206f, 0.202f, 0.198f, 0.56f, 0.66f),
        make_tapered_front_ring(y_offset - 0.016f, -0.004f, 0.208f, 0.204f, 0.200f, 0.56f, 0.66f),
    });
    append_submesh(dst, std::move(seam_band), ArmorMaterialRole::Obsidian, 0.82f, 0.0f);

    // Translucent/glowing chartreuse-lime forward visor brim (+X, pitched gently over brow without hiding eyes)
    std::vector<MeshVertex> visor_brim;
    append_extruded_xy_profile(visor_brim, {
        {0.105f, y_offset - 0.012f},
        {0.315f, y_offset - 0.040f},
        {0.326f, y_offset - 0.054f},
        {0.296f, y_offset - 0.058f},
        {0.100f, y_offset - 0.034f},
    }, 0.154f, 0.0f, 0.88f);
    append_submesh(dst, std::move(visor_brim), ArmorMaterialRole::Emissive, 0.92f, 0.62f);

    if (include_ear_hubs) {
        std::vector<MeshVertex> hub_shell;
        std::vector<MeshVertex> hub_obs;
        std::vector<MeshVertex> hub_glow;
        for (float side : {-1.0f, 1.0f}) {
            append_beveled_block(hub_shell, -0.012f, y_offset - 0.138f, side * 0.168f, 0.118f, 0.118f, 0.040f, 0.32f);
            append_beveled_block(hub_obs,   -0.012f, y_offset - 0.138f, side * 0.186f, 0.094f, 0.094f, 0.016f, 0.30f);
            append_beveled_block(hub_glow,  -0.012f, y_offset - 0.138f, side * 0.194f, 0.068f, 0.068f, 0.014f, 0.32f);
        }
        append_submesh(dst, std::move(hub_shell), ArmorMaterialRole::Shell, 0.68f, 0.0f);
        append_submesh(dst, std::move(hub_obs), ArmorMaterialRole::Obsidian, 0.84f, 0.0f);
        append_submesh(dst, std::move(hub_glow), ArmorMaterialRole::Emissive, 0.95f, 0.86f);
    }
}

// Helper for hovering octagonal/ringed cyber halo or wrist ring centered at `center`.
// If in_yz_plane is true, ring lies in YZ (frames shoulders behind back); else lies in XZ (around wrist).
void append_segmented_halo_ring(
    std::vector<MeshVertex>& obs_out,
    std::vector<MeshVertex>& emi_out,
    std::vector<MeshVertex>& acc_out,
    P3 center,
    float radius,
    int node_count,
    float link_thick,
    float node_size,
    bool in_yz_plane,
    float tilt_z_rad,
    float tilt_x_rad) {
    constexpr float kTwoPiLocal = 6.28318530717958647692f;
    auto place_local = [&](std::vector<MeshVertex>& target, std::vector<MeshVertex>& tmp) {
        transform_vertices(tmp, center, {1.0f, 1.0f, 1.0f}, tilt_x_rad, tilt_z_rad);
        target.insert(target.end(), tmp.begin(), tmp.end());
    };

    for (int i = 0; i < node_count; ++i) {
        const float a0 = (static_cast<float>(i) / static_cast<float>(node_count)) * kTwoPiLocal;
        const float a_mid = ((static_cast<float>(i) + 0.5f) / static_cast<float>(node_count)) * kTwoPiLocal;
        const float chord = 2.0f * radius * std::sin(kTwoPiLocal / (2.0f * static_cast<float>(node_count)));

        if (in_yz_plane) {
            // Obsidian structural arc link at a_mid (stretched along Z so it lies tangent to the YZ circle!)
            {
                std::vector<MeshVertex> link;
                append_beveled_block(link, 0.0f, 0.0f, 0.0f, link_thick, link_thick * 0.92f, chord * 0.72f, 0.24f);
                // Rotate link tangent along circle in YZ plane (angle a_mid around X)
                transform_vertices(link, {0.0f, radius * std::cos(a_mid), radius * std::sin(a_mid)}, {1.0f, 1.0f, 1.0f}, a_mid, 0.0f);
                place_local(obs_out, link);
            }
            // Luminous emerald node beacon + Accent collar bezel at a0
            {
                std::vector<MeshVertex> node;
                append_beveled_block(node, 0.0f, 0.0f, 0.0f, node_size * 1.08f, node_size * 1.08f, node_size * 1.08f, 0.26f);
                transform_vertices(node, {0.0f, radius * std::cos(a0), radius * std::sin(a0)}, {1.0f, 1.0f, 1.0f}, a0, 0.0f);
                place_local(emi_out, node);

                std::vector<MeshVertex> collar;
                append_beveled_block(collar, 0.0f, 0.0f, 0.0f, node_size * 1.24f, node_size * 0.56f, node_size * 1.24f, 0.22f);
                transform_vertices(collar, {0.0f, radius * std::cos(a0), radius * std::sin(a0)}, {1.0f, 1.0f, 1.0f}, a0, 0.0f);
                place_local(acc_out, collar);
            }
        } else {
            // XZ plane hovering wrist ring (pure continuous luminous segments around wrist)
            std::vector<MeshVertex> seg;
            append_beveled_block(seg, 0.0f, 0.0f, 0.0f, link_thick, link_thick * 0.85f, chord * 1.04f, 0.24f);
            const float cy_r = std::cos(a_mid), sy_r = std::sin(a_mid);
            for (MeshVertex& v : seg) {
                const float vx = v.px * cy_r + v.pz * sy_r;
                const float vz = -v.px * sy_r + v.pz * cy_r;
                const float nx = v.nx * cy_r + v.nz * sy_r;
                const float nz = -v.nx * sy_r + v.nz * cy_r;
                v.px = vx + radius * cy_r;
                v.pz = vz - radius * sy_r;
                v.nx = nx;
                v.nz = nz;
            }
            place_local(emi_out, seg);
        }
    }
}

void build_esper_cyber_sneaker(std::vector<SculptedSubMesh>& dst, float len, float h, float w) {
    // Low-cut cyber sneaker matching Concept A: bright glowing emerald flat sole at y=0.0,
    // dark obsidian sleek upper integrating seamlessly with tapered shin at ankle, subtle accent trim!
    const float sole_h = h * 0.26f;
    std::vector<MeshVertex> sole;
    append_lofted_prism(sole, {
        make_tapered_front_ring(0.0f, len * 0.15f, len * 0.58f, len * 0.34f, w * 0.50f, 0.54f, 0.66f),
        make_tapered_front_ring(sole_h, len * 0.14f, len * 0.56f, len * 0.33f, w * 0.48f, 0.52f, 0.64f),
    });
    append_submesh(dst, std::move(sole), ArmorMaterialRole::Emissive, 0.94f, 0.80f);

    std::vector<MeshVertex> upper;
    append_lofted_prism(upper, {
        make_tapered_front_ring(sole_h, len * 0.13f, len * 0.53f, len * 0.31f, w * 0.44f, 0.50f, 0.62f),
        make_tapered_front_ring(h * 0.56f, len * 0.06f, len * 0.39f, len * 0.26f, w * 0.38f, 0.48f, 0.62f),
        make_tapered_front_ring(h * 0.80f, 0.0f, len * 0.19f, len * 0.19f, w * 0.31f, 0.54f, 0.66f),
    });
    append_submesh(dst, std::move(upper), ArmorMaterialRole::Obsidian, 0.84f, 0.0f);

    std::vector<MeshVertex> trim;
    append_beveled_block(trim, len * 0.17f, h * 0.50f, 0.0f, len * 0.24f, h * 0.14f, w * 0.54f, 0.20f);
    append_beveled_block(trim, -len * 0.19f, h * 0.40f, 0.0f, len * 0.08f, h * 0.18f, w * 0.52f, 0.20f);
    append_submesh(dst, std::move(trim), ArmorMaterialRole::Accent, 0.90f, 0.24f);
}

// =========================================================================
// Per-Archetype Full Brutalist Prism Builders
// =========================================================================

ArchetypeMeshKitData build_vanguard_kit() {
    ArchetypeMeshKitData kit{};

    // Head: sculpted pointed-jaw cyber-helm + overhanging brow + circular ear-discs + recessed V-visor!
    {
        std::vector<MeshVertex> helm;
        append_lofted_prism(helm, {
            make_tapered_front_ring(-0.165f, 0.02f, 0.115f, 0.090f, 0.095f, 0.34f, 0.56f),  // tapered pointed chin
            make_tapered_front_ring(-0.065f, 0.02f, 0.155f, 0.140f, 0.142f, 0.44f, 0.62f),  // cheekbones
            make_tapered_front_ring(0.065f,  0.01f, 0.165f, 0.155f, 0.148f, 0.48f, 0.64f),  // brow ridge
            make_tapered_front_ring(0.155f, -0.01f, 0.110f, 0.125f, 0.105f, 0.52f, 0.66f),  // crown dome
        });
        append_submesh(kit.head, std::move(helm), ArmorMaterialRole::Obsidian, 0.84f, 0.0f);

        // Overhanging dark brow hood + central nose bridge framing the glowing V-visor
        std::vector<MeshVertex> brow;
        append_beveled_block(brow, 0.115f, 0.072f, 0.0f, 0.12f, 0.040f, 0.21f, 0.22f);
        append_submesh(kit.head, std::move(brow), ArmorMaterialRole::Obsidian, 0.86f, 0.0f);

        // Circular side ear-discs + angular orange chin-plate
        std::vector<MeshVertex> accents;
        append_beveled_block(accents, 0.118f, -0.115f, 0.0f, 0.065f, 0.060f, 0.088f, 0.24f);
        for (float side : {-1.0f, 1.0f}) {
            append_beveled_block(accents, -0.01f, -0.015f, side * 0.152f, 0.095f, 0.095f, 0.036f, 0.32f);
        }
        append_submesh(kit.head, std::move(accents), ArmorMaterialRole::Accent, 0.88f, 0.20f);

        // Curved angular V-visor seated crisply under brow
        std::vector<MeshVertex> visor;
        append_extruded_zy_profile(visor, {
            {-0.115f, 0.048f},
            {-0.022f, 0.018f},
            {0.022f,  0.018f},
            {0.115f,  0.048f},
            {0.095f, -0.028f},
            {0.020f, -0.045f},
            {-0.020f,-0.045f},
            {-0.095f,-0.028f},
        }, 0.024f, 0.155f);
        append_submesh(kit.head, std::move(visor), ArmorMaterialRole::Emissive, 0.96f, 0.90f);
    }
    build_vanguard_head_accessory(kit.head_accessory, 0.10f);

    // Chest: multi-tier tapered heroic breastplate + recessed lean lower abs + asymmetric pectoral core!
    {
        std::vector<MeshVertex> torso;
        append_lofted_prism(torso, {
            make_tapered_front_ring(-0.27f, 0.0f,   0.092f, 0.088f, 0.118f, 0.50f, 0.64f),  // lean waist
            make_tapered_front_ring(-0.15f, 0.005f, 0.112f, 0.105f, 0.145f, 0.48f, 0.64f),  // recessed lower abs
            make_tapered_front_ring(-0.06f, 0.020f, 0.155f, 0.132f, 0.205f, 0.46f, 0.66f),  // lower pec step-out
            make_tapered_front_ring(0.05f,  0.022f, 0.168f, 0.140f, 0.232f, 0.46f, 0.66f),  // upper breastplate
            make_tapered_front_ring(0.13f,  0.006f, 0.118f, 0.112f, 0.185f, 0.50f, 0.68f),  // collarbone taper
        });
        append_submesh(kit.chest, std::move(torso), ArmorMaterialRole::Obsidian, 0.84f, 0.0f);

        // Asymmetric glowing chest core badge on upper right pectoral
        std::vector<MeshVertex> core;
        append_beveled_block(core, 0.192f, 0.02f, 0.058f, 0.036f, 0.040f, 0.092f, 0.20f);
        append_submesh(kit.chest, std::move(core), ArmorMaterialRole::Emissive, 0.95f, 0.88f);

        // Collarbone & lower-rib orange accent trim bars
        for (float side : {-1.0f, 1.0f}) {
            std::vector<MeshVertex> trim;
            append_beveled_block(trim, 0.08f, 0.095f, side * 0.132f, 0.13f, 0.036f, 0.095f, 0.18f);
            append_beveled_block(trim, 0.11f, -0.095f, side * 0.125f, 0.085f, 0.032f, 0.085f, 0.18f);
            append_submesh(kit.chest, std::move(trim), ArmorMaterialRole::Accent, 0.88f, 0.20f);
        }
    }
    // Back thruster pack with glowing lower vent
    {
        std::vector<MeshVertex> pack;
        append_extruded_xy_profile(pack, {
            {-0.13f, -0.13f},
            {-0.24f, -0.04f},
            {-0.22f, 0.09f},
            {-0.13f, 0.11f},
        }, 0.125f, 0.0f, 0.86f);
        append_submesh(kit.back_gear, std::move(pack), ArmorMaterialRole::Obsidian, 0.82f, 0.0f);

        std::vector<MeshVertex> vent;
        append_beveled_block(vent, -0.220f, -0.070f, 0.0f, 0.038f, 0.058f, 0.14f, 0.18f);
        append_submesh(kit.back_gear, std::move(vent), ArmorMaterialRole::Emissive, 0.94f, 0.82f);
    }

    add_pelvis_belt(kit.pelvis, 0.135f, 0.160f, 0.14f);

    // Beveled hexagonal pauldrons (right built, mirrored to left)
    {
        std::vector<MeshVertex> pad;
        append_lofted_prism(pad, {
            make_oct_ring(-0.06f, 0.0f, 0.025f, 0.105f, 0.105f, 0.115f, 0.085f, 0.24f),
            make_oct_ring(0.03f,  0.0f, 0.035f, 0.125f, 0.125f, 0.135f, 0.095f, 0.22f),
            make_oct_ring(0.10f,  0.0f, 0.020f, 0.090f, 0.090f, 0.100f, 0.075f, 0.24f),
        });
        append_submesh(kit.pauldron_r, std::move(pad), ArmorMaterialRole::Obsidian, 0.84f, 0.0f);

        std::vector<MeshVertex> cap;
        append_beveled_block(cap, 0.0f, 0.095f, 0.025f, 0.16f, 0.040f, 0.16f, 0.20f);
        append_submesh(kit.pauldron_r, std::move(cap), ArmorMaterialRole::Accent, 0.90f, 0.24f);
    }
    mirror_submeshes_z(kit.pauldron_r, kit.pauldron_l);

    add_standard_upper_arm(kit.upper_arm, 0.074f);
    add_flared_gauntlet_forearm(kit.forearm, 0.082f, 1.18f, false, false);
    add_armored_fist(kit.hand, 0.185f, false);
    add_tapered_thigh(kit.thigh, 0.096f);
    add_knee_shield(kit.knee_guard, 0.086f, 0.135f, 0.092f, false);
    add_flared_shin_greave(kit.shin, 0.090f, 1.16f, 0.16f, true);
    add_armored_boot(kit.foot, 0.36f, 0.130f, 0.168f, true, false);
    return kit;
}

ArchetypeMeshKitData build_striker_kit() {
    ArchetypeMeshKitData kit{};

    // Head: razor-pointed aero V-helm + circular crimson ear hubs + fierce dual-wing visor split by brow/nose!
    {
        std::vector<MeshVertex> helm;
        append_lofted_prism(helm, {
            make_tapered_front_ring(-0.175f, 0.03f, 0.115f, 0.075f, 0.078f, 0.26f, 0.54f),  // sharp pointed aero chin
            make_tapered_front_ring(-0.055f, 0.02f, 0.158f, 0.135f, 0.128f, 0.36f, 0.60f),  // sleek cheekbones
            make_tapered_front_ring(0.065f,  0.00f, 0.155f, 0.152f, 0.132f, 0.42f, 0.62f),  // angled brow
            make_tapered_front_ring(0.155f, -0.02f, 0.095f, 0.115f, 0.092f, 0.48f, 0.64f),  // aero dome
        });
        append_submesh(kit.head, std::move(helm), ArmorMaterialRole::Obsidian, 0.86f, 0.0f);

        // Dark overhanging brow & narrow vertical nose ridge splitting the dual-wing visor
        std::vector<MeshVertex> brow;
        append_beveled_block(brow, 0.118f, 0.068f, 0.0f, 0.115f, 0.036f, 0.185f, 0.22f);
        append_beveled_block(brow, 0.158f, 0.000f, 0.0f, 0.036f, 0.088f, 0.028f, 0.20f);
        append_submesh(kit.head, std::move(brow), ArmorMaterialRole::Obsidian, 0.88f, 0.0f);

        // Crimson circular ear-hubs + pointed chin accent tip
        std::vector<MeshVertex> accents;
        append_beveled_block(accents, 0.126f, -0.128f, 0.0f, 0.050f, 0.048f, 0.052f, 0.26f);
        for (float side : {-1.0f, 1.0f}) {
            append_beveled_block(accents, -0.015f, -0.015f, side * 0.136f, 0.088f, 0.088f, 0.034f, 0.32f);
        }
        append_submesh(kit.head, std::move(accents), ArmorMaterialRole::Accent, 0.90f, 0.20f);

        // Fierce slanted dual-wing crimson visor eyes
        std::vector<MeshVertex> visor;
        for (float side : {-1.0f, 1.0f}) {
            append_extruded_zy_profile(visor, {
                {side * 0.016f,  0.008f},
                {side * 0.112f,  0.055f},
                {side * 0.098f, -0.022f},
                {side * 0.024f, -0.044f},
            }, 0.022f, 0.152f);
        }
        append_submesh(kit.head, std::move(visor), ArmorMaterialRole::Emissive, 0.96f, 0.90f);
    }
    build_striker_head_accessory(kit.head_accessory, 0.10f);

    // Chest: tall lean tapered V-torso + POPPED HIGH ANGULAR COLLAR + ASYMMETRIC DIAGONAL JACKET LAPEL!
    {
        std::vector<MeshVertex> torso;
        append_lofted_prism(torso, {
            make_tapered_front_ring(-0.30f, 0.0f,   0.082f, 0.078f, 0.098f, 0.46f, 0.62f),
            make_tapered_front_ring(-0.15f, 0.008f, 0.108f, 0.098f, 0.138f, 0.44f, 0.62f),
            make_tapered_front_ring(0.04f,  0.018f, 0.150f, 0.122f, 0.205f, 0.42f, 0.64f),
            make_tapered_front_ring(0.13f,  0.00f,  0.110f, 0.102f, 0.172f, 0.46f, 0.66f),
        });
        append_submesh(kit.chest, std::move(torso), ArmorMaterialRole::Obsidian, 0.84f, 0.0f);

        // Popped angular collar (left, right, and rear angled collar blades)
        std::vector<MeshVertex> collar;
        for (float side : {-1.0f, 1.0f}) {
            std::vector<MeshVertex> wing;
            append_extruded_xy_profile(wing, {
                {-0.11f, 0.09f},
                {0.09f,  0.09f},
                {0.13f,  0.22f},
                {-0.15f, 0.24f},
            }, 0.018f, side * 0.120f);
            transform_vertices(wing, {0.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}, side * 0.24f, 0.0f);
            collar.insert(collar.end(), wing.begin(), wing.end());
        }
        append_beveled_block(collar, -0.115f, 0.165f, 0.0f, 0.042f, 0.135f, 0.24f, 0.18f);
        append_submesh(kit.chest, std::move(collar), ArmorMaterialRole::Accent, 0.88f, 0.22f);

        // Asymmetric diagonal jacket-lapel slash seated cleanly on tapered chest front
        std::vector<MeshVertex> lapel;
        append_extruded_zy_profile(lapel, {
            {-0.145f, 0.06f},
            {0.160f,  0.09f},
            {0.145f, -0.02f},
            {-0.080f,-0.22f},
            {-0.145f,-0.18f},
        }, 0.022f, 0.154f);
        append_submesh(kit.chest, std::move(lapel), ArmorMaterialRole::Obsidian, 0.88f, 0.0f);

        std::vector<MeshVertex> lapel_edge;
        append_extruded_zy_profile(lapel_edge, {
            {-0.155f, 0.065f},
            {0.168f,  0.095f},
            {0.168f,  0.065f},
            {-0.115f, 0.035f},
            {-0.065f,-0.23f},
            {-0.095f,-0.23f},
        }, 0.016f, 0.168f);
        append_submesh(kit.chest, std::move(lapel_edge), ArmorMaterialRole::Emissive, 0.94f, 0.74f);
    }

    // Back spine ridge
    {
        std::vector<MeshVertex> spine;
        append_extruded_xy_profile(spine, {
            {-0.12f, -0.18f},
            {-0.19f, 0.02f},
            {-0.17f, 0.14f},
            {-0.11f, 0.10f},
        }, 0.055f);
        append_submesh(kit.back_gear, std::move(spine), ArmorMaterialRole::Accent, 0.86f, 0.22f);
    }

    add_pelvis_belt(kit.pelvis, 0.112f, 0.135f, 0.135f);

    // Outward-raked razor triangular shoulder wings
    {
        std::vector<MeshVertex> wing;
        append_extruded_zy_profile(wing, {
            {-0.04f, 0.00f},
            {0.19f,  0.10f},
            {0.12f, -0.06f},
            {-0.05f, -0.05f},
        }, 0.095f, 0.0f);
        append_submesh(kit.pauldron_r, std::move(wing), ArmorMaterialRole::Obsidian, 0.86f, 0.0f);

        std::vector<MeshVertex> rim;
        append_extruded_zy_profile(rim, {
            {-0.03f, 0.01f},
            {0.205f, 0.112f},
            {0.19f,  0.076f},
            {-0.03f, -0.020f},
        }, 0.104f, 0.0f);
        append_submesh(kit.pauldron_r, std::move(rim), ArmorMaterialRole::Accent, 0.92f, 0.28f);
    }
    mirror_submeshes_z(kit.pauldron_r, kit.pauldron_l);

    add_standard_upper_arm(kit.upper_arm, 0.062f);
    add_flared_gauntlet_forearm(kit.forearm, 0.072f, 1.22f, false, true);  // Razor elbow blade spur!
    add_armored_fist(kit.hand, 0.170f, false);
    add_tapered_thigh(kit.thigh, 0.086f);
    add_knee_shield(kit.knee_guard, 0.092f, 0.165f, 0.086f, false);
    add_flared_shin_greave(kit.shin, 0.084f, 1.32f, 0.24f, true);  // Sleek flared street-kick greaves!
    add_armored_boot(kit.foot, 0.38f, 0.122f, 0.155f, true, false);
    return kit;
}

ArchetypeMeshKitData build_blitz_kit() {
    ArchetypeMeshKitData kit{};

    // Head: sculpted pointed-jaw cyber-helm + expressive slanted dual-eye visor + curved cyan grin!
    {
        std::vector<MeshVertex> helm;
        append_lofted_prism(helm, {
            make_tapered_front_ring(-0.155f, 0.02f, 0.112f, 0.095f, 0.095f, 0.34f, 0.58f),
            make_tapered_front_ring(-0.045f, 0.02f, 0.155f, 0.145f, 0.148f, 0.44f, 0.62f),
            make_tapered_front_ring(0.080f,  0.00f, 0.148f, 0.148f, 0.148f, 0.48f, 0.64f),
            make_tapered_front_ring(0.155f, -0.01f, 0.095f, 0.102f, 0.098f, 0.52f, 0.66f),
        });
        append_submesh(kit.head, std::move(helm), ArmorMaterialRole::Obsidian, 0.86f, 0.0f);

        // Dual angled glowing eyes + mischievous curved grin slit
        std::vector<MeshVertex> face_glow;
        for (float side : {-1.0f, 1.0f}) {
            append_extruded_zy_profile(face_glow, {
                {side * 0.024f, -0.005f},
                {side * 0.118f,  0.052f},
                {side * 0.105f, -0.015f},
                {side * 0.040f, -0.032f},
            }, 0.022f, 0.152f);
        }
        append_extruded_zy_profile(face_glow, {
            {-0.080f, -0.055f},
            {0.00f,   -0.082f},
            {0.080f,  -0.055f},
            {0.062f,  -0.094f},
            {0.00f,   -0.110f},
            {-0.062f, -0.094f},
        }, 0.020f, 0.148f);
        append_submesh(kit.head, std::move(face_glow), ArmorMaterialRole::Emissive, 0.96f, 0.92f);
    }
    build_blitz_head_accessory(kit.head_accessory, 0.10f, true);

    // Chest: cropped sleek tapered combat vest + collar + glowing chest diamond
    {
        std::vector<MeshVertex> core_torso;
        append_lofted_prism(core_torso, {
            make_tapered_front_ring(-0.24f, 0.0f,   0.086f, 0.082f, 0.106f, 0.48f, 0.64f),
            make_tapered_front_ring(-0.08f, 0.012f, 0.120f, 0.108f, 0.148f, 0.46f, 0.64f),
            make_tapered_front_ring(0.08f,  0.014f, 0.132f, 0.118f, 0.172f, 0.46f, 0.66f),
        });
        append_submesh(kit.chest, std::move(core_torso), ArmorMaterialRole::Obsidian, 0.82f, 0.0f);

        // Open-front cropped vest panels + cyan neon trim
        std::vector<MeshVertex> vest_trim;
        for (float side : {-1.0f, 1.0f}) {
            append_beveled_block(vest_trim, 0.088f, -0.01f, side * 0.112f, 0.105f, 0.185f, 0.072f, 0.20f);
            append_beveled_block(vest_trim, 0.010f, 0.098f, side * 0.105f, 0.19f, 0.050f, 0.062f, 0.20f);
        }
        append_submesh(kit.chest, std::move(vest_trim), ArmorMaterialRole::Accent, 0.90f, 0.24f);

        // Glowing cyan chest core diamond
        std::vector<MeshVertex> core;
        append_beveled_block(core, 0.142f, 0.015f, 0.0f, 0.038f, 0.068f, 0.074f, 0.22f);
        append_submesh(kit.chest, std::move(core), ArmorMaterialRole::Emissive, 0.96f, 0.90f);
    }

    // Back vest collar vent
    {
        std::vector<MeshVertex> back;
        append_beveled_block(back, -0.135f, 0.02f, 0.0f, 0.052f, 0.16f, 0.21f, 0.20f);
        append_submesh(kit.back_gear, std::move(back), ArmorMaterialRole::Accent, 0.88f, 0.24f);
    }

    add_pelvis_belt(kit.pelvis, 0.115f, 0.132f, 0.125f);

    // Jagged glowing electric lightning-bolt tail anchored on Pelvis extending rearward (-X)
    {
        std::vector<MeshVertex> tail_base;
        append_beveled_block(tail_base, -0.12f, -0.02f, 0.0f, 0.09f, 0.07f, 0.07f, 0.24f);
        append_submesh(kit.tail, std::move(tail_base), ArmorMaterialRole::Obsidian, 0.82f, 0.0f);

        std::vector<MeshVertex> bolt;
        append_extruded_xy_profile(bolt, {
            {-0.12f,  0.00f},
            {-0.33f, -0.14f},
            {-0.36f, -0.01f},
            {-0.68f, -0.22f},
            {-0.46f,  0.08f},
            {-0.43f, -0.04f},
            {-0.14f,  0.07f},
        }, 0.024f, 0.0f, 0.85f);
        append_submesh(kit.tail, std::move(bolt), ArmorMaterialRole::Emissive, 0.96f, 0.86f);
    }

    // Compact cropped vest shoulder caps
    {
        std::vector<MeshVertex> pad;
        append_beveled_block(pad, 0.0f, 0.03f, 0.02f, 0.115f, 0.082f, 0.118f, 0.22f);
        append_submesh(kit.pauldron_r, std::move(pad), ArmorMaterialRole::Accent, 0.88f, 0.24f);
    }
    mirror_submeshes_z(kit.pauldron_r, kit.pauldron_l);

    add_standard_upper_arm(kit.upper_arm, 0.062f);
    add_flared_gauntlet_forearm(kit.forearm, 0.070f, 1.18f, false, false);
    add_armored_fist(kit.hand, 0.160f, false);
    add_tapered_thigh(kit.thigh, 0.084f);
    add_knee_shield(kit.knee_guard, 0.080f, 0.120f, 0.088f, true);  // Glowing cyan hexagonal knee pads!
    add_flared_shin_greave(kit.shin, 0.076f, 1.18f, 0.14f, true);
    add_armored_boot(kit.foot, 0.34f, 0.122f, 0.160f, true, false);  // Sleek street-cyber sneakers!
    return kit;
}

ArchetypeMeshKitData build_zephyr_kit() {
    ArchetypeMeshKitData kit{};

    // Core chassis: true 80-triangle flat-faceted geodesic icosphere (240 verts) + conformal flush slanted eyes
    {
        std::vector<MeshVertex> ico = build_geodesic_icosphere_mesh(1);
        // Clean geodesic crystal orb (side shoulder cubes removed for detached floating gauntlets!)
        transform_vertices(ico, {0.0f, -0.01f, 0.0f}, {0.445f, 0.435f, 0.430f});
        append_submesh(kit.chest, std::move(ico), ArmorMaterialRole::Obsidian, 0.88f, 0.0f);

        // Fierce slanted dual glowing pink eyes projected conformally onto the curved ellipsoid surface
        std::vector<MeshVertex> eyes;
        for (float side : {-1.0f, 1.0f}) {
            // Ordered BL, BR, TR, TL in (z, y) for clean 2x2 curved subdivision hugging the sphere
            const std::array<P2, 4> eye_quad = {{
                {side * 0.068f, -0.012f},
                {side * 0.188f,  0.016f},
                {side * 0.206f,  0.138f},
                {side * 0.048f,  0.048f},
            }};
            append_conformal_ellipsoid_quad(
                eyes, eye_quad, -0.01f, 0.445f, 0.435f, 0.430f, 0.92f, 1.028f);
        }
        append_submesh(kit.chest, std::move(eyes), ArmorMaterialRole::Emissive, 0.96f, 0.88f);
    }

    // Rear angled hover-vent thruster panel on -X back face of orb
    {
        std::vector<MeshVertex> housing;
        append_lofted_prism(housing, {
            make_sym_oct_ring(-0.13f, -0.41f, 0.0f, 0.085f, 0.125f, 0.26f),
            make_sym_oct_ring(-0.01f, -0.44f, 0.0f, 0.105f, 0.145f, 0.24f),
            make_sym_oct_ring(0.11f,  -0.41f, 0.0f, 0.085f, 0.125f, 0.26f),
        });
        append_submesh(kit.back_gear, std::move(housing), ArmorMaterialRole::Obsidian, 0.84f, 0.0f);

        std::vector<MeshVertex> vent_glow;
        append_beveled_block(vent_glow, -0.485f, -0.01f, 0.0f, 0.038f, 0.13f, 0.17f, 0.20f);
        append_submesh(kit.back_gear, std::move(vent_glow), ArmorMaterialRole::Emissive, 0.94f, 0.78f);
    }

    // Detached floating gauntlets with glowing wrist emitter cuffs (zero arm tubes on round_core!)
    add_standard_upper_arm(kit.upper_arm, 0.048f);
    add_flared_gauntlet_forearm(kit.forearm, 0.088f, 1.26f, true, false);
    add_armored_fist(kit.hand, 0.22f, true);
    {
        // Sculpted dark obsidian cuff bezel + glowing floating wrist emitter ring at wrist base (-Y)
        std::vector<MeshVertex> cuff_rim;
        append_lofted_prism(cuff_rim, {
            make_sym_oct_ring(-0.118f, 0.0f, 0.0f, 0.072f, 0.076f, 0.26f),
            make_sym_oct_ring(-0.088f, 0.0f, 0.0f, 0.096f, 0.098f, 0.24f),
        });
        append_submesh(kit.hand, std::move(cuff_rim), ArmorMaterialRole::Obsidian, 0.86f, 0.0f);

        std::vector<MeshVertex> cuff_glow;
        append_lofted_prism(cuff_glow, {
            make_sym_oct_ring(-0.132f, 0.0f, 0.0f, 0.056f, 0.060f, 0.28f),
            make_sym_oct_ring(-0.112f, 0.0f, 0.0f, 0.080f, 0.084f, 0.26f),
        });
        append_submesh(kit.hand, std::move(cuff_glow), ArmorMaterialRole::Emissive, 0.96f, 0.90f);
    }
    add_tapered_thigh(kit.thigh, 0.052f);
    add_knee_shield(kit.knee_guard, 0.058f, 0.080f, 0.068f, false);
    add_flared_shin_greave(kit.shin, 0.054f, 1.10f, 0.06f, false);
    // Bold low-cut hover-skate boots with glowing under-sole pads (seamless ankle transition!)
    add_armored_boot(kit.foot, 0.43f, 0.165f, 0.245f, true, true);
    return kit;
}

ArchetypeMeshKitData build_titan_kit() {
    ArchetypeMeshKitData kit{};

    // Head: sculpted tapered-jaw juggernaut helm + ear hubs + recessed fierce golden visor + chin bar!
    {
        std::vector<MeshVertex> helm;
        append_lofted_prism(helm, {
            make_tapered_front_ring(-0.175f, 0.02f, 0.130f, 0.110f, 0.115f, 0.36f, 0.58f),
            make_tapered_front_ring(-0.045f, 0.025f, 0.175f, 0.155f, 0.165f, 0.46f, 0.62f),
            make_tapered_front_ring(0.085f,  0.015f, 0.175f, 0.160f, 0.168f, 0.50f, 0.64f),
            make_tapered_front_ring(0.165f, -0.005f, 0.125f, 0.130f, 0.125f, 0.54f, 0.66f),
        });
        append_submesh(kit.head, std::move(helm), ArmorMaterialRole::Obsidian, 0.84f, 0.0f);

        // Ear hubs + vertical golden chin vent accent
        std::vector<MeshVertex> details;
        append_beveled_block(details, 0.145f, -0.115f, 0.0f, 0.048f, 0.068f, 0.052f, 0.20f);
        for (float side : {-1.0f, 1.0f}) {
            append_beveled_block(details, -0.01f, -0.01f, side * 0.168f, 0.095f, 0.095f, 0.040f, 0.30f);
        }
        append_submesh(kit.head, std::move(details), ArmorMaterialRole::Accent, 0.88f, 0.20f);

        std::vector<MeshVertex> visor;
        append_extruded_zy_profile(visor, {
            {-0.130f, 0.050f},
            {-0.020f, 0.020f},
            {0.020f,  0.020f},
            {0.130f,  0.050f},
            {0.110f, -0.022f},
            {0.020f, -0.040f},
            {-0.020f,-0.040f},
            {-0.110f,-0.022f},
        }, 0.026f, 0.178f);
        append_submesh(kit.head, std::move(visor), ArmorMaterialRole::Emissive, 0.96f, 0.92f);
    }
    build_titan_head_accessory(kit.head_accessory, 0.09f, true);

    // Chest: multi-tier tapered heroic pectoral armor + recessed lean dark abs (zero front-corner boxiness!)
    {
        std::vector<MeshVertex> torso;
        append_lofted_prism(torso, {
            make_tapered_front_ring(-0.34f, 0.0f,   0.118f, 0.115f, 0.155f, 0.50f, 0.64f),  // lean waist
            make_tapered_front_ring(-0.18f, 0.006f, 0.138f, 0.132f, 0.195f, 0.48f, 0.64f),  // recessed ribbed abs
            make_tapered_front_ring(-0.07f, 0.022f, 0.192f, 0.162f, 0.275f, 0.46f, 0.66f),  // lower breastplate step
            make_tapered_front_ring(0.07f,  0.028f, 0.212f, 0.175f, 0.315f, 0.46f, 0.66f),  // upper heroic pec plate
            make_tapered_front_ring(0.17f,  0.008f, 0.158f, 0.150f, 0.245f, 0.50f, 0.68f),  // collar taper
        });
        append_submesh(kit.chest, std::move(torso), ArmorMaterialRole::Obsidian, 0.84f, 0.0f);

        std::vector<MeshVertex> bar;
        append_beveled_block(bar, 0.236f, 0.045f, 0.0f, 0.044f, 0.060f, 0.20f, 0.18f);
        append_submesh(kit.chest, std::move(bar), ArmorMaterialRole::Emissive, 0.96f, 0.90f);

        std::vector<MeshVertex> trim;
        append_beveled_block(trim, 0.175f, -0.105f, 0.0f, 0.075f, 0.048f, 0.28f, 0.18f);
        append_submesh(kit.chest, std::move(trim), ArmorMaterialRole::Accent, 0.88f, 0.22f);
    }

    // Twin tall swept dorsal shoulder pylons rising behind Titan's shoulders!
    {
        for (float side : {-1.0f, 1.0f}) {
            std::vector<MeshVertex> pylon;
            append_extruded_xy_profile(pylon, {
                {-0.12f, -0.08f},
                {-0.28f, 0.04f},
                {-0.42f, 0.44f},
                {-0.29f, 0.48f},
                {-0.07f, 0.18f},
            }, 0.050f, side * 0.22f, 0.84f);
            append_submesh(kit.back_gear, std::move(pylon), ArmorMaterialRole::Obsidian, 0.84f, 0.0f);

            std::vector<MeshVertex> edge;
            append_extruded_xy_profile(edge, {
                {-0.27f, 0.04f},
                {-0.43f, 0.445f},
                {-0.38f, 0.455f},
                {-0.24f, 0.06f},
            }, 0.032f, side * 0.22f);
            append_submesh(kit.back_gear, std::move(edge), ArmorMaterialRole::Accent, 0.90f, 0.30f);
        }
    }

    add_pelvis_belt(kit.pelvis, 0.175f, 0.205f, 0.175f);

    // Cantilevered sloped shoulder cap pauldrons with crisp golden upper rim (sits cleanly above shoulder!)
    {
        std::vector<MeshVertex> pad;
        append_lofted_prism(pad, {
            make_oct_ring(-0.03f, 0.0f, 0.035f, 0.135f, 0.125f, 0.165f, 0.100f, 0.20f),
            make_oct_ring(0.08f,  0.0f, 0.055f, 0.155f, 0.145f, 0.190f, 0.110f, 0.18f),
            make_oct_ring(0.15f,  0.0f, 0.025f, 0.115f, 0.110f, 0.135f, 0.090f, 0.20f),
        });
        append_submesh(kit.pauldron_r, std::move(pad), ArmorMaterialRole::Obsidian, 0.84f, 0.0f);

        std::vector<MeshVertex> trim;
        append_beveled_block(trim, 0.0f, 0.148f, 0.035f, 0.25f, 0.048f, 0.24f, 0.18f);
        append_submesh(kit.pauldron_r, std::move(trim), ArmorMaterialRole::Accent, 0.90f, 0.22f);
    }
    mirror_submeshes_z(kit.pauldron_r, kit.pauldron_l);

    add_standard_upper_arm(kit.upper_arm, 0.088f);
    // Bold golden hammer-gauntlets & power fists contrasting cleanly against lean tapered upper arms!
    add_flared_gauntlet_forearm(kit.forearm, 0.110f, 1.18f, true, false);
    add_armored_fist(kit.hand, 0.245f, true);
    add_tapered_thigh(kit.thigh, 0.112f);
    add_knee_shield(kit.knee_guard, 0.105f, 0.155f, 0.112f, false);
    add_flared_shin_greave(kit.shin, 0.100f, 1.14f, 0.14f, true);
    add_armored_boot(kit.foot, 0.39f, 0.150f, 0.205f, true, false);
    return kit;
}

ArchetypeMeshKitData build_quake_kit() {
    ArchetypeMeshKitData kit{};

    // Head: fortified tapered knight-sentinel faceplate + violet chin block + fierce recessed visor!
    {
        std::vector<MeshVertex> helm;
        append_lofted_prism(helm, {
            make_tapered_front_ring(-0.165f, 0.02f, 0.135f, 0.125f, 0.125f, 0.42f, 0.62f),
            make_tapered_front_ring(-0.025f, 0.02f, 0.175f, 0.160f, 0.172f, 0.50f, 0.66f),
            make_tapered_front_ring(0.095f,  0.01f, 0.170f, 0.158f, 0.175f, 0.54f, 0.68f),
        });
        append_submesh(kit.head, std::move(helm), ArmorMaterialRole::Obsidian, 0.84f, 0.0f);

        // Central violet armored chin block
        std::vector<MeshVertex> chin;
        append_beveled_block(chin, 0.150f, -0.110f, 0.0f, 0.052f, 0.072f, 0.078f, 0.20f);
        append_submesh(kit.head, std::move(chin), ArmorMaterialRole::Accent, 0.88f, 0.20f);

        // Fierce wide recessed horizontal-V glowing violet visor
        std::vector<MeshVertex> visor;
        append_extruded_zy_profile(visor, {
            {-0.135f, 0.048f},
            {-0.025f, 0.024f},
            {0.025f,  0.024f},
            {0.135f,  0.048f},
            {0.120f, -0.024f},
            {0.025f, -0.036f},
            {-0.025f,-0.036f},
            {-0.120f,-0.024f},
        }, 0.026f, 0.175f);
        append_submesh(kit.head, std::move(visor), ArmorMaterialRole::Emissive, 0.96f, 0.90f);
    }
    build_quake_head_accessory(kit.head_accessory, 0.085f, true);

    // Chest: multi-tier tapered fortress breastplate + recessed lean dark abs (zero front-corner boxiness!)
    {
        std::vector<MeshVertex> torso;
        append_lofted_prism(torso, {
            make_tapered_front_ring(-0.30f, 0.0f,   0.118f, 0.115f, 0.165f, 0.52f, 0.66f),  // lean waist
            make_tapered_front_ring(-0.16f, 0.005f, 0.140f, 0.135f, 0.205f, 0.50f, 0.66f),  // recessed segmented abs
            make_tapered_front_ring(-0.05f, 0.020f, 0.185f, 0.165f, 0.285f, 0.48f, 0.68f),  // lower chest plate step
            make_tapered_front_ring(0.08f,  0.024f, 0.200f, 0.175f, 0.320f, 0.48f, 0.68f),  // broad fortress pec slab
            make_tapered_front_ring(0.16f,  0.008f, 0.158f, 0.152f, 0.255f, 0.52f, 0.70f),  // shoulder taper
        });
        append_submesh(kit.chest, std::move(torso), ArmorMaterialRole::Obsidian, 0.84f, 0.0f);

        std::vector<MeshVertex> bar;
        append_beveled_block(bar, 0.222f, 0.05f, 0.0f, 0.044f, 0.062f, 0.21f, 0.18f);
        append_submesh(kit.chest, std::move(bar), ArmorMaterialRole::Emissive, 0.96f, 0.90f);
    }

    // Compact fortified back-carapace thruster vents (broad & stocky, tucked cleanly to upper back)
    {
        std::vector<MeshVertex> pack;
        append_lofted_prism(pack, {
            make_oct_ring(-0.12f, -0.18f, 0.0f, 0.08f, 0.09f, 0.18f, 0.18f, 0.18f),
            make_oct_ring(0.02f,  -0.21f, 0.0f, 0.09f, 0.10f, 0.21f, 0.21f, 0.18f),
            make_oct_ring(0.13f,  -0.17f, 0.0f, 0.07f, 0.08f, 0.16f, 0.16f, 0.20f),
        });
        append_submesh(kit.back_gear, std::move(pack), ArmorMaterialRole::Obsidian, 0.84f, 0.0f);

        std::vector<MeshVertex> vents;
        for (float side : {-1.0f, 1.0f}) {
            append_beveled_block(vents, -0.295f, -0.02f, side * 0.095f, 0.032f, 0.11f, 0.060f, 0.18f);
        }
        append_submesh(kit.back_gear, std::move(vents), ArmorMaterialRole::Emissive, 0.94f, 0.72f);
    }

    add_pelvis_belt(kit.pelvis, 0.175f, 0.210f, 0.165f);

    // Extra-wide outward-canted FORTRESS-SLAB pauldrons seated proudly on top of shoulders!
    {
        std::vector<MeshVertex> slab;
        append_lofted_prism(slab, {
            make_oct_ring(-0.03f, 0.0f, 0.045f, 0.145f, 0.140f, 0.195f, 0.100f, 0.16f),
            make_oct_ring(0.08f,  0.0f, 0.070f, 0.165f, 0.155f, 0.220f, 0.110f, 0.16f),
            make_oct_ring(0.16f,  0.0f, 0.040f, 0.130f, 0.125f, 0.175f, 0.095f, 0.18f),
        });
        append_submesh(kit.pauldron_r, std::move(slab), ArmorMaterialRole::Obsidian, 0.84f, 0.0f);

        std::vector<MeshVertex> trim;
        append_beveled_block(trim, 0.0f, 0.158f, 0.060f, 0.27f, 0.048f, 0.30f, 0.16f);
        append_beveled_block(trim, 0.0f, 0.055f, 0.275f, 0.24f, 0.135f, 0.048f, 0.16f);
        append_submesh(kit.pauldron_r, std::move(trim), ArmorMaterialRole::Accent, 0.92f, 0.24f);
    }
    mirror_submeshes_z(kit.pauldron_r, kit.pauldron_l);

    add_standard_upper_arm(kit.upper_arm, 0.092f);
    add_flared_gauntlet_forearm(kit.forearm, 0.115f, 1.18f, false, false);  // Sleek heavy pile-driver gauntlets
    add_armored_fist(kit.hand, 0.255f, false);
    add_tapered_thigh(kit.thigh, 0.116f);
    add_knee_shield(kit.knee_guard, 0.110f, 0.160f, 0.120f, false);
    add_flared_shin_greave(kit.shin, 0.105f, 1.16f, 0.16f, true);
    add_armored_boot(kit.foot, 0.40f, 0.155f, 0.215f, true, false);
    return kit;
}

ArchetypeMeshKitData build_esper_kit() {
    // Concept A: Brutalist Prism agile psychic prodigy — cyber baseball cap, glowing chevron visor,
    // 8-node hovering Psi-Halo ring, hovering emerald wrist rings, low-cut glowing-sole cyber sneakers.
    ArchetypeMeshKitData kit{};

    // Head: faceted angled cyber helmet + chunky ear pods + wide glowing emerald chevron visor
    {
        std::vector<MeshVertex> helm;
        append_lofted_prism(helm, {
            make_tapered_front_ring(-0.162f, 0.020f, 0.106f, 0.088f, 0.088f, 0.32f, 0.56f),
            make_tapered_front_ring(-0.052f, 0.020f, 0.148f, 0.136f, 0.136f, 0.42f, 0.62f),
            make_tapered_front_ring(0.065f,  0.008f, 0.150f, 0.144f, 0.142f, 0.46f, 0.64f),
            make_tapered_front_ring(0.132f, -0.008f, 0.108f, 0.116f, 0.108f, 0.50f, 0.66f),
        });
        append_submesh(kit.head, std::move(helm), ArmorMaterialRole::Obsidian, 0.86f, 0.0f);

        // Overhanging dark brow ridge framing visor + hexagonal side ear pods
        std::vector<MeshVertex> pods;
        append_beveled_block(pods, 0.106f, 0.062f, 0.0f, 0.105f, 0.032f, 0.195f, 0.22f);
        for (float side : {-1.0f, 1.0f}) {
            append_beveled_block(pods, -0.015f, -0.008f, side * 0.144f, 0.098f, 0.098f, 0.044f, 0.32f);
        }
        append_submesh(kit.head, std::move(pods), ArmorMaterialRole::Obsidian, 0.86f, 0.0f);

        // Subtle Accent ear-pod rims & angular chin plate
        std::vector<MeshVertex> acc;
        append_beveled_block(acc, 0.108f, -0.118f, 0.0f, 0.048f, 0.044f, 0.056f, 0.24f);
        for (float side : {-1.0f, 1.0f}) {
            append_beveled_block(acc, -0.015f, -0.008f, side * 0.168f, 0.062f, 0.062f, 0.016f, 0.30f);
        }
        append_submesh(kit.head, std::move(acc), ArmorMaterialRole::Accent, 0.90f, 0.22f);

        // Wide chevron-shaped glowing emerald visor slit matching Concept A
        std::vector<MeshVertex> visor;
        append_extruded_zy_profile(visor, {
            {-0.116f, 0.044f},
            {-0.028f, 0.026f},
            {0.028f,  0.026f},
            {0.116f,  0.044f},
            {0.092f, -0.018f},
            {0.020f, -0.046f},
            {-0.020f,-0.046f},
            {-0.092f,-0.018f},
        }, 0.024f, 0.145f);
        append_submesh(kit.head, std::move(visor), ArmorMaterialRole::Emissive, 0.96f, 0.92f);
    }
    build_esper_head_accessory(kit.head_accessory, 0.092f);

    // Chest: compact athletic tapered torso + angular emerald energy chevrons & flank vents
    {
        std::vector<MeshVertex> torso;
        append_lofted_prism(torso, {
            make_tapered_front_ring(-0.26f, 0.0f,   0.084f, 0.080f, 0.105f, 0.48f, 0.64f),
            make_tapered_front_ring(-0.14f, 0.006f, 0.104f, 0.096f, 0.132f, 0.46f, 0.64f),
            make_tapered_front_ring(0.02f,  0.018f, 0.142f, 0.120f, 0.186f, 0.44f, 0.66f),
            make_tapered_front_ring(0.115f, 0.006f, 0.108f, 0.100f, 0.160f, 0.48f, 0.66f),
        });
        append_submesh(kit.chest, std::move(torso), ArmorMaterialRole::Obsidian, 0.84f, 0.0f);

        // Glowing emerald sternum core + diagonal pec chevron slashes + side rib ticks
        std::vector<MeshVertex> glow;
        append_beveled_block(glow, 0.148f, -0.010f, 0.0f, 0.030f, 0.118f, 0.030f, 0.20f);
        for (float side : {-1.0f, 1.0f}) {
            std::vector<MeshVertex> slash;
            append_extruded_zy_profile(slash, {
                {side * 0.034f, -0.012f},
                {side * 0.126f,  0.072f},
                {side * 0.136f,  0.044f},
                {side * 0.046f, -0.036f},
            }, 0.018f, 0.138f);
            glow.insert(glow.end(), slash.begin(), slash.end());
            append_beveled_block(glow, 0.025f, -0.095f, side * 0.156f, 0.068f, 0.022f, 0.024f, 0.20f);
        }
        append_submesh(kit.chest, std::move(glow), ArmorMaterialRole::Emissive, 0.96f, 0.88f);

        std::vector<MeshVertex> collar;
        for (float side : {-1.0f, 1.0f}) {
            append_beveled_block(collar, 0.055f, 0.092f, side * 0.112f, 0.110f, 0.034f, 0.075f, 0.20f);
        }
        append_submesh(kit.chest, std::move(collar), ArmorMaterialRole::Accent, 0.88f, 0.24f);
    }

    // Back gear: sleek obsidian core pack + hovering 8-node Psi-Halo ring behind shoulders
    {
        std::vector<MeshVertex> pack;
        append_extruded_xy_profile(pack, {
            {-0.11f, -0.14f},
            {-0.22f, -0.06f},
            {-0.21f, 0.10f},
            {-0.11f, 0.11f},
        }, 0.105f, 0.0f, 0.86f);
        append_submesh(kit.back_gear, std::move(pack), ArmorMaterialRole::Obsidian, 0.84f, 0.0f);

        std::vector<MeshVertex> vent;
        append_beveled_block(vent, -0.212f, -0.015f, 0.0f, 0.030f, 0.110f, 0.050f, 0.20f);

        std::vector<MeshVertex> halo_obs;
        std::vector<MeshVertex> halo_emi;
        std::vector<MeshVertex> halo_acc;
        append_segmented_halo_ring(
            halo_obs, halo_emi, halo_acc,
            P3{-0.33f, 0.13f, 0.0f}, 0.32f, 8, 0.038f, 0.058f,
            true, 0.16f, 0.0f);
        append_submesh(kit.back_gear, std::move(halo_obs), ArmorMaterialRole::Obsidian, 0.86f, 0.0f);
        append_submesh(kit.back_gear, std::move(halo_acc), ArmorMaterialRole::Accent, 0.90f, 0.30f);
        vent.insert(vent.end(), halo_emi.begin(), halo_emi.end());
        append_submesh(kit.back_gear, std::move(vent), ArmorMaterialRole::Emissive, 0.96f, 0.92f);
    }

    add_pelvis_belt(kit.pelvis, 0.116f, 0.136f, 0.128f);
    {
        std::vector<MeshVertex> hip_glow;
        for (float side : {-1.0f, 1.0f}) {
            append_beveled_block(hip_glow, 0.015f, 0.01f, side * 0.138f, 0.055f, 0.022f, 0.018f, 0.20f);
        }
        append_submesh(kit.pelvis, std::move(hip_glow), ArmorMaterialRole::Emissive, 0.94f, 0.72f);
    }

    // Compact agile shoulder caps
    {
        std::vector<MeshVertex> pad;
        append_beveled_block(pad, 0.0f, 0.038f, 0.022f, 0.112f, 0.078f, 0.108f, 0.24f);
        append_submesh(kit.pauldron_r, std::move(pad), ArmorMaterialRole::Obsidian, 0.84f, 0.0f);
        std::vector<MeshVertex> rim;
        append_beveled_block(rim, 0.0f, 0.074f, 0.022f, 0.102f, 0.024f, 0.098f, 0.22f);
        append_submesh(kit.pauldron_r, std::move(rim), ArmorMaterialRole::Accent, 0.90f, 0.26f);
    }
    mirror_submeshes_z(kit.pauldron_r, kit.pauldron_l);

    // Slim upper arm + glowing emerald elbow disc
    add_standard_upper_arm(kit.upper_arm, 0.062f, 0.55f);
    {
        std::vector<MeshVertex> elbow_glow;
        append_beveled_block(elbow_glow, 0.0f, 0.44f, 0.0f, 0.044f, 0.044f, 0.095f, 0.30f);
        append_submesh(kit.upper_arm, std::move(elbow_glow), ArmorMaterialRole::Emissive, 0.94f, 0.78f);
    }

    // Slim tapered forearm
    add_flared_gauntlet_forearm(kit.forearm, 0.068f, 1.12f, false, false);

    // Sculpted armored hand + emerald backhand triangle emitter + hovering glowing emerald wrist ring!
    add_armored_fist(kit.hand, 0.162f, false);
    {
        std::vector<MeshVertex> ring_obs;
        std::vector<MeshVertex> ring_emi;
        std::vector<MeshVertex> ring_acc;
        append_segmented_halo_ring(
            ring_obs, ring_emi, ring_acc,
            P3{0.0f, 0.105f, 0.0f}, 0.114f, 8, 0.024f, 0.024f,
            false, 0.12f, 0.14f);
        // Backhand glowing emitter gem on +X
        append_beveled_block(ring_emi, 0.090f, 0.005f, 0.0f, 0.024f, 0.052f, 0.052f, 0.28f);
        append_submesh(kit.hand, std::move(ring_emi), ArmorMaterialRole::Emissive, 0.96f, 0.94f);
    }

    // Slim tapered thigh + glowing emerald knee joint dot
    add_tapered_thigh(kit.thigh, 0.082f);
    {
        std::vector<MeshVertex> thigh_glow;
        append_beveled_block(thigh_glow, 0.020f, 0.0f, 0.078f, 0.026f, 0.28f, 0.018f, 0.22f);
        append_beveled_block(thigh_glow, 0.020f, 0.0f, -0.078f, 0.026f, 0.28f, 0.018f, 0.22f);
        append_beveled_block(thigh_glow, 0.0f, 0.44f, 0.0f, 0.052f, 0.052f, 0.118f, 0.30f);
        append_submesh(kit.thigh, std::move(thigh_glow), ArmorMaterialRole::Emissive, 0.94f, 0.78f);
    }

    add_knee_shield(kit.knee_guard, 0.078f, 0.118f, 0.082f, true);
    add_flared_shin_greave(kit.shin, 0.076f, 1.15f, 0.12f, true);
    build_esper_cyber_sneaker(kit.foot, 0.35f, 0.126f, 0.162f);
    return kit;
}

ArchetypeMeshKitData build_civic_kit() {
    // Concept B: Urban Architect — matte warm titanium-cream hard-hat & collared utility builder vest,
    // diagonal alternating safety-amber & obsidian hazard-chevron sash, mischievous tilted chartreuse visor eyes,
    // twin-nozzle thruster backpack, cream forearm gauntlets, neon knee pads, and glowing lime-soled boots.
    ArchetypeMeshKitData kit{};

    // Head: slightly stylized compact rounded-faceted obsidian helm + recessed dark visor screen + mischievous eyes
    {
        std::vector<MeshVertex> helm;
        append_lofted_prism(helm, {
            make_tapered_front_ring(-0.158f, 0.014f, 0.116f, 0.098f, 0.106f, 0.38f, 0.60f),
            make_tapered_front_ring(-0.072f, 0.016f, 0.156f, 0.148f, 0.156f, 0.48f, 0.64f),
            make_tapered_front_ring(0.056f,  0.008f, 0.166f, 0.160f, 0.164f, 0.52f, 0.66f),
            make_tapered_front_ring(0.130f, -0.006f, 0.136f, 0.140f, 0.138f, 0.54f, 0.68f),
        });
        append_submesh(kit.head, std::move(helm), ArmorMaterialRole::Obsidian, 0.84f, 0.0f);

        // Cream jaw/chin frame border wrapping the dark recessed faceplate (matches Concept B!)
        std::vector<MeshVertex> frame;
        append_extruded_zy_profile(frame, {
            {-0.132f, -0.048f},
            {-0.090f, -0.146f},
            {0.090f,  -0.146f},
            {0.132f,  -0.048f},
            {0.110f,  -0.056f},
            {0.076f,  -0.126f},
            {-0.076f, -0.126f},
            {-0.110f, -0.056f},
        }, 0.024f, 0.142f);
        append_submesh(kit.head, std::move(frame), ArmorMaterialRole::Shell, 0.68f, 0.0f);

        // Two mischievously tilted bright chartreuse-lime visor eyes seated clearly beneath the glowing brim!
        std::vector<MeshVertex> eyes;
        for (float side : {-1.0f, 1.0f}) {
            append_extruded_zy_profile(eyes, {
                {side * 0.022f, -0.056f},
                {side * 0.116f,  0.006f},
                {side * 0.120f, -0.034f},
                {side * 0.052f, -0.072f},
            }, 0.020f, 0.162f);
        }
        append_submesh(kit.head, std::move(eyes), ArmorMaterialRole::Emissive, 0.96f, 0.90f);
    }
    build_civic_head_accessory(kit.head_accessory, 0.092f, true);

    // Chest: solid dark obsidian inner neck/abdomen (zero skinny waist gap!), warm titanium-cream collared builder vest,
    // and bold diagonal alternating safety-amber & obsidian hazard-chevron sash!
    // Max vest width rz <= 0.176 so shoulders (z = +-0.21) swing completely clear with zero arm clipping!
    {
        std::vector<MeshVertex> under;
        append_lofted_prism(under, {
            make_tapered_front_ring(-0.34f, 0.004f, 0.112f, 0.106f, 0.132f, 0.50f, 0.64f),
            make_tapered_front_ring(-0.22f, 0.006f, 0.118f, 0.110f, 0.140f, 0.50f, 0.64f),
            make_tapered_front_ring(-0.14f, 0.004f, 0.114f, 0.106f, 0.136f, 0.48f, 0.64f),
            make_tapered_front_ring(0.115f, 0.002f, 0.106f, 0.102f, 0.142f, 0.50f, 0.66f),
            make_tapered_front_ring(0.155f, 0.000f, 0.082f, 0.082f, 0.096f, 0.52f, 0.66f),
        });
        append_submesh(kit.chest, std::move(under), ArmorMaterialRole::Obsidian, 0.80f, 0.0f);

        // Warm titanium-cream utility builder vest
        std::vector<MeshVertex> vest;
        append_lofted_prism(vest, {
            make_tapered_front_ring(-0.175f, 0.006f, 0.116f, 0.108f, 0.146f, 0.48f, 0.64f),
            make_tapered_front_ring(-0.045f, 0.014f, 0.138f, 0.120f, 0.168f, 0.48f, 0.66f),
            make_tapered_front_ring(0.080f,  0.012f, 0.136f, 0.122f, 0.174f, 0.48f, 0.66f),
            make_tapered_front_ring(0.128f,  0.004f, 0.112f, 0.108f, 0.154f, 0.52f, 0.68f),
        });
        // Crisp angled V-neck lapel collar flaps on front chest (+X)
        for (float side : {-1.0f, 1.0f}) {
            std::vector<MeshVertex> lapel;
            append_extruded_zy_profile(lapel, {
                {side * 0.022f, -0.018f},
                {side * 0.064f,  0.128f},
                {side * 0.136f,  0.118f},
                {side * 0.120f,  0.052f},
                {side * 0.052f,  0.010f},
            }, 0.022f, 0.128f);
            vest.insert(vest.end(), lapel.begin(), lapel.end());
        }
        // Subtle front placket seam ridge
        append_beveled_block(vest, 0.138f, -0.095f, 0.0f, 0.018f, 0.150f, 0.030f, 0.22f);
        append_submesh(kit.chest, std::move(vest), ArmorMaterialRole::Shell, 0.60f, 0.0f);

        // Diagonal alternating safety-amber (#F59E0B) & obsidian hazard-chevron sash across front chest!
        // Runs from Civic's left shoulder (-Z, y=+0.085) down across chest to right hip (+Z, y=-0.165)
        // matching Concept B front view (viewer's top-right -> bottom-left).
        std::vector<MeshVertex> sash_obs;
        std::vector<MeshVertex> sash_amb;
        // Backing strap hugging curved front & side ribs
        constexpr int kStripeCount = 9;
        for (int k = 0; k < kStripeCount; ++k) {
            const float u = static_cast<float>(k) / static_cast<float>(kStripeCount - 1);
            const float sz = -0.152f + u * 0.304f;
            const float sy = 0.078f - u * 0.226f;
            // Curve X smoothly across tapered front breastplate so stripes hug flush without floating
            const float z_norm = std::fabs(sz) / 0.165f;
            const float sx = 0.162f - 0.062f * (z_norm * z_norm);
            const float yaw_local = (sz >= 0.0f ? -0.36f : 0.36f) * z_norm;
            std::vector<MeshVertex> bar;
            append_beveled_block(bar, 0.0f, 0.0f, 0.0f, 0.036f, 0.056f, 0.052f, 0.18f);
            transform_vertices(bar, {sx, sy, sz}, {1.0f, 1.0f, 1.0f}, 0.62f, yaw_local * 0.25f);
            if ((k % 2) == 0) {
                sash_amb.insert(sash_amb.end(), bar.begin(), bar.end());
            } else {
                sash_obs.insert(sash_obs.end(), bar.begin(), bar.end());
            }
        }
        // Subtle green buckle pin at upper chest strap clasp + waist hem trim
        std::vector<MeshVertex> vest_glow;
        append_beveled_block(vest_glow, 0.128f, 0.066f, -0.122f, 0.028f, 0.032f, 0.030f, 0.20f);
        append_submesh(kit.chest, std::move(sash_obs), ArmorMaterialRole::Obsidian, 0.84f, 0.0f);
        append_submesh(kit.chest, std::move(sash_amb), ArmorMaterialRole::HazardAmber, 0.78f, 0.34f);
        append_submesh(kit.chest, std::move(vest_glow), ArmorMaterialRole::Emissive, 0.94f, 0.80f);
    }

    // Back gear: warm titanium-cream twin-nozzle thruster backpack with chartreuse glow panel & thruster rings!
    {
        std::vector<MeshVertex> pack_shell;
        append_extruded_xy_profile(pack_shell, {
            {-0.118f, -0.125f},
            {-0.265f, -0.092f},
            {-0.242f,  0.118f},
            {-0.118f,  0.132f},
        }, 0.136f, 0.0f, 0.86f);
        std::vector<MeshVertex> pack_obs;
        append_beveled_block(pack_obs, -0.185f, 0.015f, 0.0f, 0.088f, 0.220f, 0.155f, 0.20f);
        std::vector<MeshVertex> pack_glow;
        // Glowing horizontal louver bars on rear pack face
        for (int b = 0; b < 3; ++b) {
            append_beveled_block(pack_glow, -0.258f, -0.025f + static_cast<float>(b) * 0.044f, 0.0f,
                                 0.024f, 0.022f, 0.140f, 0.18f);
        }
        // Twin angled booster thruster pods
        for (float side : {-1.0f, 1.0f}) {
            std::vector<MeshVertex> pod;
            append_lofted_prism(pod, {
                make_sym_oct_ring(-0.088f, 0.0f, 0.0f, 0.068f, 0.068f, 0.26f),
                make_sym_oct_ring(0.060f,  0.0f, 0.0f, 0.052f, 0.052f, 0.26f),
            });
            transform_vertices(pod, {-0.235f, -0.090f, side * 0.092f}, {1.0f, 1.0f, 1.0f}, side * 0.16f, 0.34f);
            pack_shell.insert(pack_shell.end(), pod.begin(), pod.end());

            std::vector<MeshVertex> nozzle;
            append_lofted_prism(nozzle, {
                make_sym_oct_ring(-0.118f, 0.0f, 0.0f, 0.058f, 0.058f, 0.28f),
                make_sym_oct_ring(-0.084f, 0.0f, 0.0f, 0.064f, 0.064f, 0.26f),
            });
            transform_vertices(nozzle, {-0.235f, -0.090f, side * 0.092f}, {1.0f, 1.0f, 1.0f}, side * 0.16f, 0.34f);
            pack_obs.insert(pack_obs.end(), nozzle.begin(), nozzle.end());

            std::vector<MeshVertex> ring;
            append_lofted_prism(ring, {
                make_sym_oct_ring(-0.132f, 0.0f, 0.0f, 0.048f, 0.048f, 0.30f),
                make_sym_oct_ring(-0.110f, 0.0f, 0.0f, 0.054f, 0.054f, 0.28f),
            });
            transform_vertices(ring, {-0.235f, -0.090f, side * 0.092f}, {1.0f, 1.0f, 1.0f}, side * 0.16f, 0.34f);
            pack_glow.insert(pack_glow.end(), ring.begin(), ring.end());
        }
        append_submesh(kit.back_gear, std::move(pack_shell), ArmorMaterialRole::Shell, 0.64f, 0.0f);
        append_submesh(kit.back_gear, std::move(pack_obs), ArmorMaterialRole::Obsidian, 0.84f, 0.0f);
        append_submesh(kit.back_gear, std::move(pack_glow), ArmorMaterialRole::Emissive, 0.96f, 0.90f);
    }

    // Pelvis: segmented dark obsidian belt + buckle + warm titanium-cream hip armor plates
    {
        std::vector<MeshVertex> hip_shell;
        append_lofted_prism(hip_shell, {
            make_oct_ring(-0.072f, 0.0f, 0.0f, 0.112f, 0.106f, 0.130f, 0.130f, 0.26f),
            make_oct_ring(0.018f,  0.004f, 0.0f, 0.128f, 0.118f, 0.150f, 0.150f, 0.24f),
        });
        append_submesh(kit.pelvis, std::move(hip_shell), ArmorMaterialRole::Shell, 0.62f, 0.0f);

        std::vector<MeshVertex> belt;
        append_lofted_prism(belt, {
            make_oct_ring(0.016f, 0.0f, 0.0f, 0.132f, 0.124f, 0.154f, 0.154f, 0.26f),
            make_oct_ring(0.072f, 0.0f, 0.0f, 0.124f, 0.118f, 0.146f, 0.146f, 0.26f),
        });
        append_beveled_block(belt, 0.132f, 0.044f, 0.0f, 0.036f, 0.056f, 0.072f, 0.20f);
        append_submesh(kit.pelvis, std::move(belt), ArmorMaterialRole::Obsidian, 0.84f, 0.0f);
    }

    // Small dark obsidian shoulder caps with crisp chartreuse vertical glow accent
    {
        std::vector<MeshVertex> pad;
        append_beveled_block(pad, 0.0f, 0.036f, 0.018f, 0.104f, 0.078f, 0.102f, 0.26f);
        append_submesh(kit.pauldron_r, std::move(pad), ArmorMaterialRole::Obsidian, 0.82f, 0.0f);
        std::vector<MeshVertex> glow;
        append_beveled_block(glow, 0.032f, 0.046f, 0.058f, 0.034f, 0.052f, 0.024f, 0.24f);
        append_submesh(kit.pauldron_r, std::move(glow), ArmorMaterialRole::Emissive, 0.94f, 0.82f);
    }
    mirror_submeshes_z(kit.pauldron_r, kit.pauldron_l);

    // Slim faceted obsidian upper arm + glowing chartreuse elbow strip
    add_standard_upper_arm(kit.upper_arm, 0.060f);
    {
        std::vector<MeshVertex> arm_glow;
        append_beveled_block(arm_glow, 0.032f, -0.02f, 0.044f, 0.022f, 0.22f, 0.022f, 0.24f);
        append_beveled_block(arm_glow, 0.0f, 0.44f, 0.0f, 0.044f, 0.044f, 0.092f, 0.30f);
        append_submesh(kit.upper_arm, std::move(arm_glow), ArmorMaterialRole::Emissive, 0.94f, 0.80f);
    }

    // Concept B warm titanium-cream faceted forearm gauntlets with glowing chartreuse vertical plate & cuff trim
    {
        const float r = 0.072f;
        std::vector<MeshVertex> gauntlet;
        append_lofted_prism(gauntlet, {
            make_sym_oct_ring(-0.46f, 0.0f, 0.0f, r * 0.68f, r * 0.66f, 0.26f),
            make_oct_ring(-0.14f, 0.01f * r, 0.0f, r * 1.04f, r * 0.96f, r * 0.98f, r * 0.98f, 0.22f),
            make_oct_ring(0.24f,  0.02f * r, 0.0f, r * 1.18f, r * 1.08f, r * 1.12f, r * 1.12f, 0.20f),
            make_sym_oct_ring(0.44f, 0.0f, 0.0f, r * 0.96f, r * 0.94f, 0.24f),
        });
        append_submesh(kit.forearm, std::move(gauntlet), ArmorMaterialRole::Shell, 0.64f, 0.0f);

        std::vector<MeshVertex> obs_trim;
        append_lofted_prism(obs_trim, {
            make_sym_oct_ring(0.20f, 0.0f, 0.0f, r * 1.24f, r * 1.18f, 0.22f),
            make_sym_oct_ring(0.34f, 0.0f, 0.0f, r * 1.20f, r * 1.14f, 0.22f),
        });
        append_submesh(kit.forearm, std::move(obs_trim), ArmorMaterialRole::Obsidian, 0.84f, 0.0f);

        std::vector<MeshVertex> seam;
        append_beveled_block(seam, r * 1.08f, 0.00f, 0.0f, r * 0.28f, 0.44f, r * 0.26f, 0.18f);
        append_beveled_block(seam, 0.0f, 0.36f, 0.0f, r * 2.02f, 0.06f, r * 1.98f, 0.20f);
        append_submesh(kit.forearm, std::move(seam), ArmorMaterialRole::Emissive, 0.94f, 0.82f);
    }

    // Dark obsidian faceted gloves with warm titanium-cream knuckle/backhand plate
    {
        const float s = 0.168f;
        std::vector<MeshVertex> glove;
        append_lofted_prism(glove, {
            make_oct_ring(-s * 0.42f, 0.0f, 0.0f, s * 0.42f, s * 0.36f, s * 0.38f, s * 0.38f, 0.26f),
            make_oct_ring(-s * 0.04f, s * 0.03f, 0.0f, s * 0.50f, s * 0.42f, s * 0.44f, s * 0.44f, 0.22f),
            make_oct_ring(s * 0.30f,  s * 0.02f, 0.0f, s * 0.46f, s * 0.40f, s * 0.42f, s * 0.42f, 0.24f),
            make_oct_ring(s * 0.46f,  0.0f, 0.0f, s * 0.34f, s * 0.30f, s * 0.32f, s * 0.32f, 0.26f),
        });
        append_submesh(kit.hand, std::move(glove), ArmorMaterialRole::Obsidian, 0.82f, 0.0f);

        std::vector<MeshVertex> knuckle;
        append_beveled_block(knuckle, s * 0.34f, 0.0f, 0.0f, s * 0.24f, s * 0.50f, s * 0.68f, 0.18f);
        append_submesh(kit.hand, std::move(knuckle), ArmorMaterialRole::Shell, 0.66f, 0.0f);
    }

    // Slim faceted obsidian thighs with chartreuse vertical outer glow strips
    add_tapered_thigh(kit.thigh, 0.084f);
    {
        std::vector<MeshVertex> thigh_glow;
        append_beveled_block(thigh_glow, 0.024f, -0.02f, 0.078f, 0.028f, 0.28f, 0.018f, 0.22f);
        append_beveled_block(thigh_glow, 0.024f, -0.02f, -0.078f, 0.028f, 0.28f, 0.018f, 0.22f);
        append_submesh(kit.thigh, std::move(thigh_glow), ArmorMaterialRole::Emissive, 0.94f, 0.80f);
    }

    // Bright chartreuse-lime faceted hexagonal knee pads (Concept B signature detail!)
    add_knee_shield(kit.knee_guard, 0.086f, 0.132f, 0.092f, true);

    // Obsidian shins extending to y=+0.46 for seamless boot seating + chartreuse ankle trim
    add_flared_shin_greave(kit.shin, 0.078f, 1.16f, 0.14f, false);
    {
        std::vector<MeshVertex> ankle_glow;
        append_lofted_prism(ankle_glow, {
            make_oct_ring(0.24f, 0.008f, 0.0f, 0.064f, 0.060f, 0.062f, 0.062f, 0.24f),
            make_oct_ring(0.32f, 0.008f, 0.0f, 0.060f, 0.056f, 0.058f, 0.058f, 0.24f),
        });
        append_submesh(kit.shin, std::move(ankle_glow), ArmorMaterialRole::Emissive, 0.94f, 0.78f);
    }

    // Chunky dark architect boots with bright glowing chartreuse-lime soles grounded flush at y = 0.00!
    {
        const float len = 0.36f;
        const float h = 0.138f;
        const float w = 0.174f;
        const float sole_h = h * 0.28f;
        std::vector<MeshVertex> sole;
        append_lofted_prism(sole, {
            make_tapered_front_ring(0.0f,   len * 0.15f, len * 0.59f, len * 0.35f, w * 0.51f, 0.56f, 0.68f),
            make_tapered_front_ring(sole_h, len * 0.14f, len * 0.57f, len * 0.34f, w * 0.49f, 0.54f, 0.66f),
        });
        append_submesh(kit.foot, std::move(sole), ArmorMaterialRole::Emissive, 0.94f, 0.86f);

        std::vector<MeshVertex> upper;
        append_lofted_prism(upper, {
            make_tapered_front_ring(sole_h,   len * 0.13f, len * 0.54f, len * 0.32f, w * 0.46f, 0.52f, 0.64f),
            make_tapered_front_ring(h * 0.56f, len * 0.06f, len * 0.40f, len * 0.27f, w * 0.40f, 0.50f, 0.62f),
            make_tapered_front_ring(h * 0.82f, 0.0f,        len * 0.20f, len * 0.20f, w * 0.32f, 0.56f, 0.68f),
        });
        append_submesh(kit.foot, std::move(upper), ArmorMaterialRole::Obsidian, 0.84f, 0.0f);

        std::vector<MeshVertex> toe_cap;
        append_beveled_block(toe_cap, len * 0.19f, h * 0.48f, 0.0f, len * 0.22f, h * 0.16f, w * 0.56f, 0.20f);
        append_submesh(kit.foot, std::move(toe_cap), ArmorMaterialRole::Shell, 0.64f, 0.0f);
    }
    return kit;
}

ArchetypeMeshKitData build_fluxo_hydro_kit() {
    // Concept B Hydro Stance (~1.55u compact crouched speedster):
    // Matte pale white-silver Shell + dark Obsidian inner frame + electric aqua-cyan (#00D4FF) Emissive trim.
    ArchetypeMeshKitData kit{};

    {
        std::vector<MeshVertex> helm_shell;
        append_lofted_prism(helm_shell, {
            make_tapered_front_ring(-0.135f, 0.015f, 0.105f, 0.088f, 0.090f, 0.34f, 0.58f),
            make_tapered_front_ring(-0.045f, 0.018f, 0.145f, 0.132f, 0.128f, 0.42f, 0.62f),
            make_tapered_front_ring(0.055f,  0.008f, 0.146f, 0.138f, 0.130f, 0.44f, 0.62f),
            make_tapered_front_ring(0.118f, -0.006f, 0.105f, 0.110f, 0.096f, 0.48f, 0.64f),
        });
        append_submesh(kit.head, std::move(helm_shell), ArmorMaterialRole::Shell, 0.72f, 0.0f);

        std::vector<MeshVertex> face_obs;
        append_extruded_zy_profile(face_obs, {
            {-0.105f, 0.042f},
            {0.105f,  0.042f},
            {0.088f, -0.080f},
            {0.000f, -0.125f},
            {-0.088f,-0.080f},
        }, 0.022f, 0.136f);
        append_submesh(kit.head, std::move(face_obs), ArmorMaterialRole::Obsidian, 0.88f, 0.0f);

        std::vector<MeshVertex> visor_emi;
        for (float side : {-1.0f, 1.0f}) {
            append_extruded_zy_profile(visor_emi, {
                {side * 0.012f, -0.028f},
                {side * 0.096f,  0.026f},
                {side * 0.092f, -0.014f},
                {side * 0.020f, -0.052f},
            }, 0.016f, 0.152f);
        }
        append_submesh(kit.head, std::move(visor_emi), ArmorMaterialRole::Emissive, 0.96f, 0.94f);
    }
    build_fluxo_hydro_head_accessory(kit.head_accessory, 0.082f, true);

    {
        std::vector<MeshVertex> inner_obs;
        append_lofted_prism(inner_obs, {
            make_tapered_front_ring(-0.36f, 0.0f, 0.090f, 0.084f, 0.104f, 0.48f, 0.62f),
            make_tapered_front_ring(-0.24f, 0.002f, 0.092f, 0.086f, 0.106f, 0.46f, 0.62f),
            make_tapered_front_ring(-0.14f, 0.005f, 0.102f, 0.092f, 0.118f, 0.46f, 0.62f),
            make_tapered_front_ring(0.11f,  0.002f, 0.096f, 0.090f, 0.125f, 0.48f, 0.64f),
            make_tapered_front_ring(0.145f, 0.0f, 0.070f, 0.070f, 0.082f, 0.50f, 0.64f),
        });

        std::vector<MeshVertex> shell;
        append_lofted_prism(shell, {
            make_tapered_front_ring(-0.12f, 0.010f, 0.112f, 0.098f, 0.130f, 0.44f, 0.64f),
            make_tapered_front_ring(0.02f,  0.020f, 0.142f, 0.116f, 0.162f, 0.42f, 0.64f),
            make_tapered_front_ring(0.105f, 0.008f, 0.114f, 0.102f, 0.148f, 0.46f, 0.64f),
        });

        std::vector<MeshVertex> core_emi;
        append_hex_flux_core(inner_obs, core_emi, 0.144f, 0.010f, 0.056f, 0.020f);
        for (float side : {-1.0f, 1.0f}) {
            append_beveled_block(core_emi, 0.068f, 0.086f, side * 0.102f, 0.082f, 0.020f, 0.044f, 0.22f);
            append_beveled_block(core_emi, 0.032f, -0.095f, side * 0.126f, 0.056f, 0.016f, 0.020f, 0.22f);
        }
        append_submesh(kit.chest, std::move(inner_obs), ArmorMaterialRole::Obsidian, 0.84f, 0.0f);
        append_submesh(kit.chest, std::move(shell), ArmorMaterialRole::Shell, 0.72f, 0.0f);
        append_submesh(kit.chest, std::move(core_emi), ArmorMaterialRole::Emissive, 0.96f, 0.94f);
    }

    {
        std::vector<MeshVertex> pack_shell;
        append_extruded_xy_profile(pack_shell, {
            {-0.10f, -0.13f},
            {-0.22f, -0.07f},
            {-0.21f,  0.10f},
            {-0.10f,  0.11f},
        }, 0.095f, 0.0f, 0.84f);
        std::vector<MeshVertex> pack_obs;
        std::vector<MeshVertex> pack_emi;
        for (float side : {-1.0f, 1.0f}) {
            append_beveled_block(pack_obs, -0.205f, -0.03f, side * 0.068f, 0.058f, 0.13f, 0.056f, 0.24f);
            std::vector<MeshVertex> wfin;
            append_extruded_xy_profile(wfin, {
                {-0.17f,  0.03f},
                {-0.39f,  0.29f},
                {-0.43f,  0.23f},
                {-0.22f, -0.03f},
            }, 0.014f, 0.0f, 0.86f);
            transform_vertices(wfin, {0.0f, 0.0f, side * 0.092f}, {1.0f, 1.0f, 1.0f}, side * -0.42f, 0.0f);
            pack_emi.insert(pack_emi.end(), wfin.begin(), wfin.end());

            std::vector<MeshVertex> jet;
            append_lofted_prism(jet, {
                make_hex_ring(-0.18f, 0.0f, 0.0f, 0.012f, 0.012f),
                make_hex_ring(-0.07f, 0.0f, 0.0f, 0.042f, 0.042f),
            });
            transform_vertices(jet, {-0.22f, -0.06f, side * 0.068f}, {1.0f, 1.0f, 1.0f}, 0.0f, 0.22f);
            pack_emi.insert(pack_emi.end(), jet.begin(), jet.end());
        }
        append_submesh(kit.back_gear, std::move(pack_shell), ArmorMaterialRole::Shell, 0.72f, 0.0f);
        append_submesh(kit.back_gear, std::move(pack_obs), ArmorMaterialRole::Obsidian, 0.86f, 0.0f);
        append_submesh(kit.back_gear, std::move(pack_emi), ArmorMaterialRole::Emissive, 0.96f, 0.94f);
    }

    {
        std::vector<MeshVertex> pelv_obs;
        append_lofted_prism(pelv_obs, {
            make_oct_ring(-0.065f, 0.0f, 0.0f, 0.092f, 0.088f, 0.098f, 0.098f, 0.26f),
            make_oct_ring(0.055f,  0.0f, 0.0f, 0.106f, 0.098f, 0.118f, 0.118f, 0.26f),
        });
        std::vector<MeshVertex> pelv_shell;
        append_beveled_block(pelv_shell, 0.092f, 0.012f, 0.0f, 0.040f, 0.068f, 0.092f, 0.20f);
        std::vector<MeshVertex> pelv_emi;
        for (float side : {-1.0f, 1.0f}) {
            append_beveled_block(pelv_emi, 0.010f, 0.015f, side * 0.118f, 0.052f, 0.020f, 0.018f, 0.22f);
        }
        append_submesh(kit.pelvis, std::move(pelv_obs), ArmorMaterialRole::Obsidian, 0.82f, 0.0f);
        append_submesh(kit.pelvis, std::move(pelv_shell), ArmorMaterialRole::Shell, 0.72f, 0.0f);
        append_submesh(kit.pelvis, std::move(pelv_emi), ArmorMaterialRole::Emissive, 0.94f, 0.84f);
    }

    {
        std::vector<MeshVertex> cap;
        append_beveled_block(cap, 0.0f, 0.032f, 0.020f, 0.108f, 0.068f, 0.102f, 0.26f);
        append_submesh(kit.pauldron_r, std::move(cap), ArmorMaterialRole::Shell, 0.74f, 0.0f);
        std::vector<MeshVertex> strip;
        append_beveled_block(strip, 0.0f, 0.064f, 0.028f, 0.096f, 0.020f, 0.088f, 0.22f);
        append_submesh(kit.pauldron_r, std::move(strip), ArmorMaterialRole::Emissive, 0.96f, 0.88f);
    }
    mirror_submeshes_z(kit.pauldron_r, kit.pauldron_l);

    {
        const float r = 0.056f;
        std::vector<MeshVertex> obs;
        append_lofted_prism(obs, {
            make_hex_ring(-0.48f, 0.0f, 0.0f, r * 0.92f, r * 0.88f),
            make_hex_ring(0.48f,  0.0f, 0.0f, r * 0.64f, r * 0.62f),
        });
        std::vector<MeshVertex> shell;
        append_lofted_prism(shell, {
            make_hex_ring(-0.32f, 0.004f, 0.0f, r * 1.06f, r * 1.00f),
            make_hex_ring(0.18f,  0.002f, 0.0f, r * 0.84f, r * 0.82f),
        });
        std::vector<MeshVertex> glow;
        append_beveled_block(glow, 0.0f, 0.44f, 0.0f, 0.042f, 0.042f, 0.084f, 0.30f);
        append_submesh(kit.upper_arm, std::move(obs), ArmorMaterialRole::Obsidian, 0.82f, 0.0f);
        append_submesh(kit.upper_arm, std::move(shell), ArmorMaterialRole::Shell, 0.72f, 0.0f);
        append_submesh(kit.upper_arm, std::move(glow), ArmorMaterialRole::Emissive, 0.96f, 0.84f);
    }

    {
        const float r = 0.062f;
        std::vector<MeshVertex> shell;
        append_lofted_prism(shell, {
            make_sym_oct_ring(-0.46f, 0.0f, 0.0f, r * 0.68f, r * 0.66f, 0.26f),
            make_oct_ring(-0.08f, 0.01f * r, 0.0f, r * 0.98f, r * 0.92f, r * 0.90f, r * 0.90f, 0.24f),
            make_sym_oct_ring(0.32f, 0.0f, 0.0f, r * 1.02f, r * 0.96f, 0.24f),
            make_sym_oct_ring(0.46f, 0.0f, 0.0f, r * 0.78f, r * 0.76f, 0.26f),
        });
        std::vector<MeshVertex> mount_obs;
        append_beveled_block(mount_obs, -r * 0.96f, 0.02f, 0.0f, 0.044f, 0.56f, 0.048f, 0.24f);
        std::vector<MeshVertex> blade_emi;
        append_extruded_xy_profile(blade_emi, {
            {-r * 1.05f,  0.54f},
            {-r * 2.15f,  0.08f},
            {-r * 2.85f, -0.78f},
            {-r * 1.38f, -0.44f},
            {-r * 0.98f,  0.22f},
        }, 0.014f, 0.0f, 0.86f);
        append_beveled_block(blade_emi, r * 0.96f, 0.06f, 0.0f, 0.018f, 0.34f, 0.018f, 0.20f);
        append_submesh(kit.forearm, std::move(shell), ArmorMaterialRole::Shell, 0.74f, 0.0f);
        append_submesh(kit.forearm, std::move(mount_obs), ArmorMaterialRole::Obsidian, 0.86f, 0.0f);
        append_submesh(kit.forearm, std::move(blade_emi), ArmorMaterialRole::Emissive, 0.96f, 0.95f);
    }

    {
        const float s = 0.148f;
        std::vector<MeshVertex> fist;
        append_lofted_prism(fist, {
            make_oct_ring(-s * 0.40f, 0.0f, 0.0f, s * 0.40f, s * 0.35f, s * 0.36f, s * 0.36f, 0.26f),
            make_oct_ring(s * 0.08f, s * 0.02f, 0.0f, s * 0.46f, s * 0.40f, s * 0.42f, s * 0.42f, 0.24f),
            make_oct_ring(s * 0.42f, 0.0f, 0.0f, s * 0.32f, s * 0.28f, s * 0.30f, s * 0.30f, 0.26f),
        });
        std::vector<MeshVertex> plate;
        append_beveled_block(plate, s * 0.32f, 0.0f, 0.0f, s * 0.20f, s * 0.48f, s * 0.64f, 0.20f);
        append_submesh(kit.hand, std::move(fist), ArmorMaterialRole::Obsidian, 0.84f, 0.0f);
        append_submesh(kit.hand, std::move(plate), ArmorMaterialRole::Shell, 0.74f, 0.0f);
    }

    {
        const float r = 0.076f;
        std::vector<MeshVertex> obs;
        append_lofted_prism(obs, {
            make_oct_ring(-0.48f, 0.0f, 0.0f, r * 0.96f, r * 0.88f, r * 0.90f, r * 0.90f, 0.28f),
            make_sym_oct_ring(0.48f, 0.0f, 0.0f, r * 0.64f, r * 0.62f, 0.28f),
        });
        std::vector<MeshVertex> shell;
        append_lofted_prism(shell, {
            make_oct_ring(-0.34f, 0.01f, 0.0f, r * 1.12f, r * 0.92f, r * 0.98f, r * 0.98f, 0.24f),
            make_oct_ring(0.24f,  0.005f, 0.0f, r * 0.82f, r * 0.74f, r * 0.76f, r * 0.76f, 0.26f),
        });
        std::vector<MeshVertex> glow;
        append_beveled_block(glow, 0.020f, 0.0f, 0.074f, 0.020f, 0.28f, 0.016f, 0.22f);
        append_beveled_block(glow, 0.020f, 0.0f, -0.074f, 0.020f, 0.28f, 0.016f, 0.22f);
        append_submesh(kit.thigh, std::move(obs), ArmorMaterialRole::Obsidian, 0.82f, 0.0f);
        append_submesh(kit.thigh, std::move(shell), ArmorMaterialRole::Shell, 0.72f, 0.0f);
        append_submesh(kit.thigh, std::move(glow), ArmorMaterialRole::Emissive, 0.96f, 0.86f);
    }

    add_knee_shield(kit.knee_guard, 0.074f, 0.112f, 0.078f, true);

    {
        const float r = 0.070f;
        std::vector<MeshVertex> shell;
        append_lofted_prism(shell, {
            make_oct_ring(-0.48f, 0.01f * r, 0.0f, r * 0.68f, r * 0.62f, r * 0.66f, r * 0.66f, 0.28f),
            make_oct_ring(-0.14f, 0.05f * r, 0.0f, r * 1.14f, r * 0.90f, r * 0.86f, r * 0.86f, 0.24f),
            make_oct_ring(0.24f,  0.01f * r, 0.0f, r * 0.68f, r * 0.62f, r * 0.62f, r * 0.62f, 0.26f),
            make_oct_ring(0.46f,  0.0f, 0.0f, r * 0.52f, r * 0.50f, r * 0.52f, r * 0.52f, 0.28f),
        });
        std::vector<MeshVertex> band;
        append_beveled_block(band, 0.0f, 0.28f, 0.0f, r * 1.48f, 0.042f, r * 1.38f, 0.22f);
        append_submesh(kit.shin, std::move(shell), ArmorMaterialRole::Shell, 0.74f, 0.0f);
        append_submesh(kit.shin, std::move(band), ArmorMaterialRole::Emissive, 0.96f, 0.88f);
    }

    {
        const float len = 0.34f, h = 0.120f, w = 0.146f;
        const float sole_h = h * 0.26f;
        std::vector<MeshVertex> sole;
        append_lofted_prism(sole, {
            make_tapered_front_ring(0.0f,   len * 0.15f, len * 0.60f, len * 0.34f, w * 0.48f, 0.54f, 0.66f),
            make_tapered_front_ring(sole_h, len * 0.14f, len * 0.58f, len * 0.33f, w * 0.46f, 0.52f, 0.64f),
        });
        std::vector<MeshVertex> upper;
        append_lofted_prism(upper, {
            make_tapered_front_ring(sole_h,   len * 0.13f, len * 0.54f, len * 0.31f, w * 0.44f, 0.50f, 0.62f),
            make_tapered_front_ring(h * 0.58f, len * 0.06f, len * 0.38f, len * 0.26f, w * 0.38f, 0.48f, 0.60f),
            make_tapered_front_ring(h * 0.82f, 0.0f,        len * 0.18f, len * 0.18f, w * 0.30f, 0.54f, 0.66f),
        });
        std::vector<MeshVertex> obs_trim;
        append_beveled_block(obs_trim, len * 0.16f, h * 0.48f, 0.0f, len * 0.20f, h * 0.15f, w * 0.56f, 0.20f);
        std::vector<MeshVertex> heel_fin;
        append_extruded_xy_profile(heel_fin, {
            {-len * 0.18f, sole_h},
            {-len * 0.34f, h * 0.72f},
            {-len * 0.56f, h * 1.48f},
            {-len * 0.30f, h * 0.44f},
            {-len * 0.06f, sole_h + 0.01f},
        }, 0.015f, 0.0f, 0.86f);
        sole.insert(sole.end(), heel_fin.begin(), heel_fin.end());
        append_submesh(kit.foot, std::move(sole), ArmorMaterialRole::Emissive, 0.96f, 0.92f);
        append_submesh(kit.foot, std::move(upper), ArmorMaterialRole::Shell, 0.74f, 0.0f);
        append_submesh(kit.foot, std::move(obs_trim), ArmorMaterialRole::Obsidian, 0.86f, 0.0f);
    }
    return kit;
}

ArchetypeMeshKitData build_fluxo_bio_kit() {
    // Concept B Bio Stance (~1.76u poised midrange whip-zoner):
    // Matte slate-teal Shell + dark Obsidian inner frame + vivid neon-jade (#10B981) Emissive crystal trim.
    ArchetypeMeshKitData kit{};

    {
        std::vector<MeshVertex> helm_shell;
        append_lofted_prism(helm_shell, {
            make_tapered_front_ring(-0.150f, 0.016f, 0.112f, 0.094f, 0.096f, 0.34f, 0.58f),
            make_tapered_front_ring(-0.050f, 0.018f, 0.150f, 0.138f, 0.134f, 0.40f, 0.62f),
            make_tapered_front_ring(0.062f,  0.008f, 0.152f, 0.144f, 0.138f, 0.44f, 0.64f),
            make_tapered_front_ring(0.128f, -0.006f, 0.110f, 0.116f, 0.102f, 0.48f, 0.64f),
        });
        append_submesh(kit.head, std::move(helm_shell), ArmorMaterialRole::Shell, 0.76f, 0.0f);

        std::vector<MeshVertex> face_obs;
        append_extruded_zy_profile(face_obs, {
            {-0.112f, 0.046f},
            {0.112f,  0.046f},
            {0.092f, -0.088f},
            {0.000f, -0.138f},
            {-0.092f,-0.088f},
        }, 0.022f, 0.142f);
        append_submesh(kit.head, std::move(face_obs), ArmorMaterialRole::Obsidian, 0.86f, 0.0f);

        std::vector<MeshVertex> visor_emi;
        for (float side : {-1.0f, 1.0f}) {
            append_extruded_zy_profile(visor_emi, {
                {side * 0.012f, -0.032f},
                {side * 0.100f,  0.026f},
                {side * 0.096f, -0.014f},
                {side * 0.022f, -0.056f},
            }, 0.016f, 0.158f);
        }
        append_submesh(kit.head, std::move(visor_emi), ArmorMaterialRole::Emissive, 0.96f, 0.94f);
    }
    build_fluxo_bio_head_accessory(kit.head_accessory, 0.086f, true);

    {
        std::vector<MeshVertex> inner_obs;
        append_lofted_prism(inner_obs, {
            make_tapered_front_ring(-0.40f, 0.0f, 0.100f, 0.094f, 0.114f, 0.48f, 0.62f),
            make_tapered_front_ring(-0.26f, 0.002f, 0.100f, 0.094f, 0.116f, 0.46f, 0.62f),
            make_tapered_front_ring(-0.15f, 0.006f, 0.110f, 0.098f, 0.128f, 0.46f, 0.62f),
            make_tapered_front_ring(0.115f, 0.002f, 0.104f, 0.098f, 0.142f, 0.48f, 0.64f),
            make_tapered_front_ring(0.155f, 0.0f, 0.078f, 0.078f, 0.090f, 0.50f, 0.64f),
        });

        std::vector<MeshVertex> shell;
        append_lofted_prism(shell, {
            make_tapered_front_ring(-0.14f, 0.010f, 0.122f, 0.106f, 0.142f, 0.44f, 0.64f),
            make_tapered_front_ring(0.025f, 0.022f, 0.154f, 0.126f, 0.182f, 0.42f, 0.64f),
            make_tapered_front_ring(0.118f, 0.008f, 0.124f, 0.110f, 0.166f, 0.46f, 0.64f),
        });
        append_beveled_block(shell, 0.118f, -0.14f, 0.0f, 0.056f, 0.088f, 0.118f, 0.24f);

        std::vector<MeshVertex> core_emi;
        append_hex_flux_core(inner_obs, core_emi, 0.156f, 0.012f, 0.062f, 0.022f);
        for (float side : {-1.0f, 1.0f}) {
            append_beveled_block(core_emi, 0.082f, -0.11f, side * 0.106f, 0.052f, 0.020f, 0.024f, 0.22f);
        }
        append_submesh(kit.chest, std::move(inner_obs), ArmorMaterialRole::Obsidian, 0.84f, 0.0f);
        append_submesh(kit.chest, std::move(shell), ArmorMaterialRole::Shell, 0.74f, 0.0f);
        append_submesh(kit.chest, std::move(core_emi), ArmorMaterialRole::Emissive, 0.96f, 0.94f);
    }

    {
        std::vector<MeshVertex> pack_obs;
        append_beveled_block(pack_obs, -0.175f, 0.00f, 0.0f, 0.105f, 0.24f, 0.165f, 0.24f);
        std::vector<MeshVertex> crystal_emi;
        for (int k = -1; k <= 1; ++k) {
            std::vector<MeshVertex> shard;
            append_lofted_prism(shard, {
                make_hex_ring(0.00f, 0.0f, 0.0f, 0.036f, 0.030f),
                make_hex_ring(0.16f, -0.02f, 0.0f, 0.050f, 0.034f),
                make_hex_ring(0.29f, -0.04f, 0.0f, 0.010f, 0.010f),
            });
            transform_vertices(shard, {-0.21f, 0.02f, static_cast<float>(k) * 0.082f}, {1.0f, 1.0f, 1.0f},
                               static_cast<float>(k) * 0.42f, 0.36f);
            crystal_emi.insert(crystal_emi.end(), shard.begin(), shard.end());
        }
        append_submesh(kit.back_gear, std::move(pack_obs), ArmorMaterialRole::Obsidian, 0.86f, 0.0f);
        append_submesh(kit.back_gear, std::move(crystal_emi), ArmorMaterialRole::Emissive, 0.96f, 0.90f);
    }

    {
        std::vector<MeshVertex> pelv_obs;
        append_lofted_prism(pelv_obs, {
            make_oct_ring(-0.072f, 0.0f, 0.0f, 0.102f, 0.096f, 0.114f, 0.114f, 0.26f),
            make_oct_ring(0.064f,  0.0f, 0.0f, 0.120f, 0.112f, 0.136f, 0.136f, 0.26f),
        });
        std::vector<MeshVertex> pelv_shell;
        append_beveled_block(pelv_shell, 0.110f, 0.010f, 0.0f, 0.044f, 0.076f, 0.104f, 0.22f);
        std::vector<MeshVertex> pelv_emi;
        for (float side : {-1.0f, 1.0f}) {
            append_beveled_block(pelv_emi, 0.016f, 0.016f, side * 0.136f, 0.056f, 0.022f, 0.020f, 0.22f);
        }
        append_submesh(kit.pelvis, std::move(pelv_obs), ArmorMaterialRole::Obsidian, 0.82f, 0.0f);
        append_submesh(kit.pelvis, std::move(pelv_shell), ArmorMaterialRole::Shell, 0.74f, 0.0f);
        append_submesh(kit.pelvis, std::move(pelv_emi), ArmorMaterialRole::Emissive, 0.94f, 0.84f);
    }

    {
        std::vector<MeshVertex> anchor_obs;
        std::vector<MeshVertex> petal_acc;
        std::vector<MeshVertex> petal_emi;

        append_beveled_block(anchor_obs, 0.0f, 0.020f, 0.024f, 0.118f, 0.072f, 0.110f, 0.26f);
        std::vector<MeshVertex> p_main;
        append_extruded_zy_profile(p_main, {
            {-0.03f, 0.03f},
            {0.19f,  0.07f},
            {0.28f,  0.22f},
            {0.08f,  0.18f},
            {-0.05f, 0.10f},
        }, 0.095f, 0.0f);
        petal_acc.insert(petal_acc.end(), p_main.begin(), p_main.end());

        std::vector<MeshVertex> p_edge;
        append_extruded_zy_profile(p_edge, {
            {0.04f, 0.13f},
            {0.26f, 0.20f},
            {0.31f, 0.25f},
            {0.11f, 0.22f},
            {-0.01f, 0.16f},
        }, 0.068f, 0.010f);
        petal_emi.insert(petal_emi.end(), p_edge.begin(), p_edge.end());

        std::vector<MeshVertex> p_rear;
        append_extruded_zy_profile(p_rear, {
            {-0.02f, 0.04f},
            {0.15f,  0.02f},
            {0.21f,  0.15f},
            {0.03f,  0.12f},
        }, 0.052f, -0.095f);
        petal_emi.insert(petal_emi.end(), p_rear.begin(), p_rear.end());

        append_submesh(kit.pauldron_r, std::move(anchor_obs), ArmorMaterialRole::Obsidian, 0.84f, 0.0f);
        append_submesh(kit.pauldron_r, std::move(petal_acc), ArmorMaterialRole::Accent, 0.90f, 0.42f);
        append_submesh(kit.pauldron_r, std::move(petal_emi), ArmorMaterialRole::Emissive, 0.96f, 0.94f);
    }
    mirror_submeshes_z(kit.pauldron_r, kit.pauldron_l);

    {
        const float r = 0.062f;
        std::vector<MeshVertex> obs;
        append_lofted_prism(obs, {
            make_hex_ring(-0.48f, 0.0f, 0.0f, r * 0.94f, r * 0.90f),
            make_hex_ring(0.48f,  0.0f, 0.0f, r * 0.64f, r * 0.62f),
        });
        std::vector<MeshVertex> shell;
        append_lofted_prism(shell, {
            make_hex_ring(-0.30f, 0.004f, 0.0f, r * 1.08f, r * 1.02f),
            make_hex_ring(0.18f,  0.002f, 0.0f, r * 0.86f, r * 0.82f),
        });
        std::vector<MeshVertex> glow;
        append_beveled_block(glow, 0.0f, 0.44f, 0.0f, 0.044f, 0.044f, 0.090f, 0.30f);
        append_submesh(kit.upper_arm, std::move(obs), ArmorMaterialRole::Obsidian, 0.82f, 0.0f);
        append_submesh(kit.upper_arm, std::move(shell), ArmorMaterialRole::Shell, 0.74f, 0.0f);
        append_submesh(kit.upper_arm, std::move(glow), ArmorMaterialRole::Emissive, 0.96f, 0.88f);
    }

    {
        const float r = 0.068f;
        std::vector<MeshVertex> shell;
        append_lofted_prism(shell, {
            make_sym_oct_ring(-0.46f, 0.0f, 0.0f, r * 0.68f, r * 0.66f, 0.26f),
            make_oct_ring(-0.08f, 0.01f * r, 0.0f, r * 1.02f, r * 0.94f, r * 0.92f, r * 0.92f, 0.24f),
            make_sym_oct_ring(0.32f, 0.0f, 0.0f, r * 1.06f, r * 1.00f, 0.24f),
            make_sym_oct_ring(0.46f, 0.0f, 0.0f, r * 0.80f, r * 0.78f, 0.26f),
        });
        std::vector<MeshVertex> fin_emi;
        append_extruded_xy_profile(fin_emi, {
            {-r * 0.86f,  0.26f},
            {-r * 1.58f, -0.02f},
            {-r * 1.92f, -0.46f},
            {-r * 0.92f, -0.24f},
        }, 0.016f, 0.0f, 0.86f);
        append_submesh(kit.forearm, std::move(shell), ArmorMaterialRole::Shell, 0.76f, 0.0f);
        append_submesh(kit.forearm, std::move(fin_emi), ArmorMaterialRole::Emissive, 0.96f, 0.92f);
    }

    add_armored_fist(kit.hand, 0.165f, false);
    {
        std::vector<MeshVertex> ring_obs;
        std::vector<MeshVertex> ring_emi;
        std::vector<MeshVertex> ring_acc;
        append_segmented_halo_ring(
            ring_obs, ring_emi, ring_acc,
            P3{0.0f, 0.105f, 0.0f}, 0.128f, 10, 0.028f, 0.028f,
            false, 0.10f, 0.12f);
        append_beveled_block(ring_emi, 0.092f, 0.004f, 0.0f, 0.024f, 0.056f, 0.056f, 0.28f);
        append_submesh(kit.hand, std::move(ring_emi), ArmorMaterialRole::Emissive, 0.96f, 0.96f);
    }

    {
        const float r = 0.084f;
        std::vector<MeshVertex> obs;
        append_lofted_prism(obs, {
            make_oct_ring(-0.48f, 0.0f, 0.0f, r * 0.96f, r * 0.88f, r * 0.90f, r * 0.90f, 0.28f),
            make_sym_oct_ring(0.48f, 0.0f, 0.0f, r * 0.64f, r * 0.62f, 0.28f),
        });
        std::vector<MeshVertex> shell;
        append_lofted_prism(shell, {
            make_oct_ring(-0.34f, 0.01f, 0.0f, r * 1.14f, r * 0.94f, r * 1.00f, r * 1.00f, 0.24f),
            make_oct_ring(0.24f,  0.005f, 0.0f, r * 0.84f, r * 0.76f, r * 0.78f, r * 0.78f, 0.26f),
        });
        std::vector<MeshVertex> glow;
        append_beveled_block(glow, 0.022f, 0.0f, 0.080f, 0.022f, 0.30f, 0.018f, 0.22f);
        append_beveled_block(glow, 0.022f, 0.0f, -0.080f, 0.022f, 0.30f, 0.018f, 0.22f);
        append_submesh(kit.thigh, std::move(obs), ArmorMaterialRole::Obsidian, 0.82f, 0.0f);
        append_submesh(kit.thigh, std::move(shell), ArmorMaterialRole::Shell, 0.74f, 0.0f);
        append_submesh(kit.thigh, std::move(glow), ArmorMaterialRole::Emissive, 0.96f, 0.86f);
    }

    add_knee_shield(kit.knee_guard, 0.084f, 0.128f, 0.088f, true);

    {
        const float r = 0.076f;
        std::vector<MeshVertex> shell;
        append_lofted_prism(shell, {
            make_oct_ring(-0.48f, 0.01f * r, 0.0f, r * 0.68f, r * 0.62f, r * 0.66f, r * 0.66f, 0.28f),
            make_oct_ring(-0.14f, 0.05f * r, 0.0f, r * 1.16f, r * 0.92f, r * 0.88f, r * 0.88f, 0.24f),
            make_oct_ring(0.24f,  0.01f * r, 0.0f, r * 0.70f, r * 0.64f, r * 0.64f, r * 0.64f, 0.26f),
            make_oct_ring(0.46f,  0.0f, 0.0f, r * 0.54f, r * 0.52f, r * 0.54f, r * 0.54f, 0.28f),
        });
        std::vector<MeshVertex> band;
        append_beveled_block(band, 0.0f, 0.28f, 0.0f, r * 1.50f, 0.044f, r * 1.40f, 0.22f);
        append_submesh(kit.shin, std::move(shell), ArmorMaterialRole::Shell, 0.74f, 0.0f);
        append_submesh(kit.shin, std::move(band), ArmorMaterialRole::Emissive, 0.96f, 0.88f);
    }

    {
        const float len = 0.36f, h = 0.132f, w = 0.162f;
        const float sole_h = h * 0.26f;
        std::vector<MeshVertex> sole;
        append_lofted_prism(sole, {
            make_tapered_front_ring(0.0f,   len * 0.15f, len * 0.60f, len * 0.34f, w * 0.50f, 0.54f, 0.66f),
            make_tapered_front_ring(sole_h, len * 0.14f, len * 0.58f, len * 0.33f, w * 0.48f, 0.52f, 0.64f),
        });
        std::vector<MeshVertex> upper;
        append_lofted_prism(upper, {
            make_tapered_front_ring(sole_h,   len * 0.13f, len * 0.54f, len * 0.31f, w * 0.45f, 0.50f, 0.62f),
            make_tapered_front_ring(h * 0.56f, len * 0.06f, len * 0.40f, len * 0.26f, w * 0.40f, 0.48f, 0.60f),
            make_tapered_front_ring(h * 0.82f, 0.0f,        len * 0.20f, len * 0.20f, w * 0.32f, 0.54f, 0.66f),
        });
        std::vector<MeshVertex> obs_trim;
        append_beveled_block(obs_trim, len * 0.18f, h * 0.48f, 0.0f, len * 0.22f, h * 0.16f, w * 0.56f, 0.20f);
        append_submesh(kit.foot, std::move(sole), ArmorMaterialRole::Emissive, 0.96f, 0.90f);
        append_submesh(kit.foot, std::move(upper), ArmorMaterialRole::Shell, 0.76f, 0.0f);
        append_submesh(kit.foot, std::move(obs_trim), ArmorMaterialRole::Obsidian, 0.86f, 0.0f);
    }
    return kit;
}

ArchetypeMeshKitData build_fluxo_pyro_kit() {
    // Concept B Pyro Stance (~2.08u towering broad-shouldered winged heavy):
    // Matte volcanic-charcoal Shell + dark Obsidian frame + blazing molten orange-crimson (#FF4D1A) Emissive trim
    // + giant sweeping faceted angular hard-light photon wings!
    ArchetypeMeshKitData kit{};

    {
        std::vector<MeshVertex> helm_shell;
        append_lofted_prism(helm_shell, {
            make_tapered_front_ring(-0.175f, 0.018f, 0.132f, 0.114f, 0.118f, 0.38f, 0.62f),
            make_tapered_front_ring(-0.055f, 0.020f, 0.176f, 0.162f, 0.158f, 0.42f, 0.64f),
            make_tapered_front_ring(0.072f,  0.008f, 0.178f, 0.168f, 0.162f, 0.46f, 0.66f),
            make_tapered_front_ring(0.145f, -0.008f, 0.132f, 0.138f, 0.122f, 0.50f, 0.66f),
        });
        append_submesh(kit.head, std::move(helm_shell), ArmorMaterialRole::Shell, 0.78f, 0.0f);

        std::vector<MeshVertex> face_obs;
        append_extruded_zy_profile(face_obs, {
            {-0.130f, 0.052f},
            {0.130f,  0.052f},
            {0.112f, -0.095f},
            {0.000f, -0.156f},
            {-0.112f,-0.095f},
        }, 0.026f, 0.165f);
        append_submesh(kit.head, std::move(face_obs), ArmorMaterialRole::Obsidian, 0.88f, 0.0f);

        std::vector<MeshVertex> visor_emi;
        for (float side : {-1.0f, 1.0f}) {
            append_extruded_zy_profile(visor_emi, {
                {side * 0.014f, -0.036f},
                {side * 0.118f,  0.028f},
                {side * 0.110f, -0.018f},
                {side * 0.022f, -0.062f},
            }, 0.018f, 0.184f);
            append_beveled_block(visor_emi, 0.168f, -0.110f, side * 0.044f, 0.024f, 0.030f, 0.018f, 0.20f);
        }
        append_submesh(kit.head, std::move(visor_emi), ArmorMaterialRole::Emissive, 0.96f, 0.96f);
    }
    build_fluxo_pyro_head_accessory(kit.head_accessory, 0.098f, true);

    {
        std::vector<MeshVertex> inner_obs;
        append_lofted_prism(inner_obs, {
            make_tapered_front_ring(-0.46f, 0.0f, 0.132f, 0.126f, 0.156f, 0.48f, 0.64f),
            make_tapered_front_ring(-0.32f, 0.004f, 0.134f, 0.126f, 0.156f, 0.48f, 0.64f),
            make_tapered_front_ring(-0.18f, 0.008f, 0.146f, 0.132f, 0.172f, 0.46f, 0.64f),
            make_tapered_front_ring(0.145f, 0.004f, 0.138f, 0.130f, 0.188f, 0.48f, 0.66f),
            make_tapered_front_ring(0.190f, 0.0f, 0.100f, 0.100f, 0.116f, 0.50f, 0.66f),
        });

        std::vector<MeshVertex> shell;
        append_lofted_prism(shell, {
            make_tapered_front_ring(-0.16f, 0.014f, 0.166f, 0.142f, 0.188f, 0.46f, 0.66f),
            make_tapered_front_ring(0.035f, 0.028f, 0.208f, 0.168f, 0.240f, 0.44f, 0.66f),
            make_tapered_front_ring(0.152f, 0.012f, 0.168f, 0.146f, 0.218f, 0.48f, 0.66f),
        });
        for (float side : {-1.0f, 1.0f}) {
            append_beveled_block(shell, 0.055f, 0.168f, side * 0.145f, 0.168f, 0.064f, 0.102f, 0.22f);
        }

        std::vector<MeshVertex> core_emi;
        append_hex_flux_core(inner_obs, core_emi, 0.206f, 0.022f, 0.080f, 0.026f);
        for (float side : {-1.0f, 1.0f}) {
            append_beveled_block(core_emi, 0.150f, 0.088f, side * 0.142f, 0.072f, 0.026f, 0.096f, 0.22f);
            append_beveled_block(core_emi, 0.132f, -0.095f, side * 0.122f, 0.060f, 0.022f, 0.082f, 0.22f);
        }
        append_beveled_block(core_emi, 0.152f, -0.178f, 0.0f, 0.048f, 0.024f, 0.122f, 0.20f);
        append_beveled_block(core_emi, 0.138f, -0.245f, 0.0f, 0.042f, 0.022f, 0.098f, 0.20f);

        append_submesh(kit.chest, std::move(inner_obs), ArmorMaterialRole::Obsidian, 0.86f, 0.0f);
        append_submesh(kit.chest, std::move(shell), ArmorMaterialRole::Shell, 0.76f, 0.0f);
        append_submesh(kit.chest, std::move(core_emi), ArmorMaterialRole::Emissive, 0.96f, 0.96f);
    }

    {
        std::vector<MeshVertex> mount_shell;
        append_beveled_block(mount_shell, -0.20f, 0.04f, 0.0f, 0.14f, 0.30f, 0.24f, 0.24f);
        std::vector<MeshVertex> mount_obs;
        append_beveled_block(mount_obs, -0.24f, 0.06f, 0.0f, 0.10f, 0.22f, 0.28f, 0.22f);

        std::vector<MeshVertex> wing_acc;
        std::vector<MeshVertex> wing_emi;
        auto push_wing_blade_r = [&](const std::vector<P2>& poly_zy, float thick_x, float yaw_y,
                                     float x_off, std::vector<MeshVertex>& dst_mesh) {
            std::vector<MeshVertex> w;
            append_extruded_zy_profile(w, poly_zy, thick_x, 0.0f);
            rotate_verts_y(w, yaw_y);
            for (MeshVertex& v : w) {
                v.px += x_off;
                v.pz += 0.12f;
            }
            dst_mesh.insert(dst_mesh.end(), w.begin(), w.end());
        };
        push_wing_blade_r({{0.00f, 0.08f}, {0.86f, 0.88f}, {0.98f, 0.64f}, {0.22f, 0.06f}}, 0.022f, -0.34f, -0.24f, wing_emi);
        push_wing_blade_r({{0.02f, 0.04f}, {0.94f, 0.50f}, {0.86f, 0.28f}, {0.16f, -0.02f}}, 0.020f, -0.28f, -0.26f, wing_acc);
        push_wing_blade_r({{0.02f, -0.04f}, {0.78f, 0.18f}, {0.62f, -0.02f}, {0.10f, -0.10f}}, 0.018f, -0.24f, -0.27f, wing_emi);
        push_wing_blade_r({{0.00f, -0.06f}, {0.58f, -0.28f}, {0.42f, -0.44f}, {0.04f, -0.16f}}, 0.018f, -0.26f, -0.25f, wing_acc);
        push_wing_blade_r({{-0.02f, -0.10f}, {0.36f, -0.58f}, {0.18f, -0.48f}, {0.00f, -0.18f}}, 0.016f, -0.22f, -0.24f, wing_emi);
        push_wing_blade_r({{0.00f, 0.08f}, {0.46f, 0.44f}, {0.38f, 0.28f}, {0.04f, -0.02f}}, 0.030f, -0.34f, -0.22f, wing_emi);

        std::vector<SculptedSubMesh> wing_r_acc;
        std::vector<SculptedSubMesh> wing_r_emi;
        append_submesh(wing_r_acc, std::move(wing_acc), ArmorMaterialRole::Accent, 0.92f, 0.52f);
        append_submesh(wing_r_emi, std::move(wing_emi), ArmorMaterialRole::Emissive, 0.98f, 0.95f);

        std::vector<SculptedSubMesh> wing_l_acc;
        std::vector<SculptedSubMesh> wing_l_emi;
        mirror_submeshes_z(wing_r_acc, wing_l_acc);
        mirror_submeshes_z(wing_r_emi, wing_l_emi);

        append_submesh(kit.back_gear, std::move(mount_shell), ArmorMaterialRole::Shell, 0.76f, 0.0f);
        append_submesh(kit.back_gear, std::move(mount_obs), ArmorMaterialRole::Obsidian, 0.86f, 0.0f);
        kit.back_gear.insert(kit.back_gear.end(), wing_r_acc.begin(), wing_r_acc.end());
        kit.back_gear.insert(kit.back_gear.end(), wing_l_acc.begin(), wing_l_acc.end());
        kit.back_gear.insert(kit.back_gear.end(), wing_r_emi.begin(), wing_r_emi.end());
        kit.back_gear.insert(kit.back_gear.end(), wing_l_emi.begin(), wing_l_emi.end());
    }

    {
        std::vector<MeshVertex> pelv_obs;
        append_lofted_prism(pelv_obs, {
            make_oct_ring(-0.090f, 0.0f, 0.0f, 0.132f, 0.124f, 0.156f, 0.156f, 0.26f),
            make_oct_ring(0.082f,  0.0f, 0.0f, 0.154f, 0.144f, 0.184f, 0.184f, 0.26f),
        });
        std::vector<MeshVertex> pelv_shell;
        append_beveled_block(pelv_shell, 0.144f, 0.008f, 0.0f, 0.056f, 0.112f, 0.148f, 0.22f);
        for (float side : {-1.0f, 1.0f}) {
            append_beveled_block(pelv_shell, 0.015f, -0.025f, side * 0.174f, 0.165f, 0.128f, 0.048f, 0.22f);
        }
        std::vector<MeshVertex> pelv_emi;
        append_beveled_block(pelv_emi, 0.176f, 0.016f, 0.0f, 0.024f, 0.042f, 0.072f, 0.22f);
        for (float side : {-1.0f, 1.0f}) {
            append_beveled_block(pelv_emi, 0.020f, -0.020f, side * 0.200f, 0.078f, 0.026f, 0.018f, 0.22f);
        }
        append_submesh(kit.pelvis, std::move(pelv_obs), ArmorMaterialRole::Obsidian, 0.86f, 0.0f);
        append_submesh(kit.pelvis, std::move(pelv_shell), ArmorMaterialRole::Shell, 0.76f, 0.0f);
        append_submesh(kit.pelvis, std::move(pelv_emi), ArmorMaterialRole::Emissive, 0.96f, 0.92f);
    }

    {
        std::vector<MeshVertex> pauld_shell;
        append_lofted_prism(pauld_shell, {
            make_oct_ring(-0.02f, 0.0f, 0.06f, 0.162f, 0.162f, 0.155f, 0.120f, 0.22f),
            make_oct_ring(0.11f,  0.0f, 0.12f, 0.195f, 0.195f, 0.190f, 0.110f, 0.20f),
            make_oct_ring(0.17f,  0.0f, 0.16f, 0.152f, 0.152f, 0.145f, 0.095f, 0.22f),
        });
        std::vector<MeshVertex> pauld_emi;
        append_beveled_block(pauld_emi, 0.0f, 0.125f, 0.195f, 0.205f, 0.032f, 0.036f, 0.20f);
        append_beveled_block(pauld_emi, 0.168f, 0.088f, 0.088f, 0.036f, 0.090f, 0.120f, 0.22f);
        append_submesh(kit.pauldron_r, std::move(pauld_shell), ArmorMaterialRole::Shell, 0.78f, 0.0f);
        append_submesh(kit.pauldron_r, std::move(pauld_emi), ArmorMaterialRole::Emissive, 0.96f, 0.94f);
    }
    mirror_submeshes_z(kit.pauldron_r, kit.pauldron_l);

    {
        const float r = 0.098f;
        std::vector<MeshVertex> obs;
        append_lofted_prism(obs, {
            make_hex_ring(-0.48f, 0.0f, 0.0f, r * 0.96f, r * 0.92f),
            make_hex_ring(0.48f,  0.0f, 0.0f, r * 0.70f, r * 0.68f),
        });
        std::vector<MeshVertex> shell;
        append_lofted_prism(shell, {
            make_hex_ring(-0.30f, 0.006f, 0.0f, r * 1.12f, r * 1.06f),
            make_hex_ring(0.20f,  0.004f, 0.0f, r * 0.92f, r * 0.88f),
        });
        std::vector<MeshVertex> glow;
        append_beveled_block(glow, r * 0.96f, -0.02f, 0.0f, 0.026f, 0.24f, 0.032f, 0.22f);
        append_submesh(kit.upper_arm, std::move(obs), ArmorMaterialRole::Obsidian, 0.84f, 0.0f);
        append_submesh(kit.upper_arm, std::move(shell), ArmorMaterialRole::Shell, 0.76f, 0.0f);
        append_submesh(kit.upper_arm, std::move(glow), ArmorMaterialRole::Emissive, 0.96f, 0.90f);
    }

    {
        const float r = 0.118f;
        std::vector<MeshVertex> shell;
        append_lofted_prism(shell, {
            make_sym_oct_ring(-0.46f, 0.0f, 0.0f, r * 0.74f, r * 0.72f, 0.24f),
            make_oct_ring(-0.08f, 0.02f * r, 0.0f, r * 1.14f, r * 1.02f, r * 1.04f, r * 1.04f, 0.20f),
            make_sym_oct_ring(0.26f, 0.02f * r, 0.0f, r * 1.24f, r * 1.16f, 0.20f),
            make_sym_oct_ring(0.46f, 0.0f, 0.0f, r * 0.92f, r * 0.90f, 0.24f),
        });
        std::vector<MeshVertex> glow;
        append_beveled_block(glow, r * 1.12f, 0.04f, 0.0f, 0.036f, 0.42f, 0.044f, 0.18f);
        append_beveled_block(glow, 0.0f, 0.30f, 0.0f, r * 2.42f, 0.056f, r * 2.30f, 0.20f);
        append_submesh(kit.forearm, std::move(shell), ArmorMaterialRole::Shell, 0.78f, 0.0f);
        append_submesh(kit.forearm, std::move(glow), ArmorMaterialRole::Emissive, 0.96f, 0.94f);
    }

    {
        const float s = 0.268f;
        std::vector<MeshVertex> fist;
        append_lofted_prism(fist, {
            make_oct_ring(-s * 0.42f, 0.0f, 0.0f, s * 0.44f, s * 0.38f, s * 0.40f, s * 0.40f, 0.24f),
            make_oct_ring(s * 0.04f, s * 0.03f, 0.0f, s * 0.52f, s * 0.44f, s * 0.46f, s * 0.46f, 0.20f),
            make_oct_ring(s * 0.44f, 0.0f, 0.0f, s * 0.38f, s * 0.34f, s * 0.36f, s * 0.36f, 0.24f),
        });
        std::vector<MeshVertex> knuck;
        append_beveled_block(knuck, s * 0.40f, 0.0f, 0.0f, s * 0.24f, s * 0.52f, s * 0.70f, 0.18f);
        append_submesh(kit.hand, std::move(fist), ArmorMaterialRole::Shell, 0.78f, 0.0f);
        append_submesh(kit.hand, std::move(knuck), ArmorMaterialRole::Emissive, 0.96f, 0.92f);
    }

    {
        const float r = 0.122f;
        std::vector<MeshVertex> obs;
        append_lofted_prism(obs, {
            make_oct_ring(-0.48f, 0.0f, 0.0f, r * 0.98f, r * 0.90f, r * 0.92f, r * 0.92f, 0.26f),
            make_sym_oct_ring(0.48f, 0.0f, 0.0f, r * 0.68f, r * 0.66f, 0.26f),
        });
        std::vector<MeshVertex> shell;
        append_lofted_prism(shell, {
            make_oct_ring(-0.34f, 0.012f, 0.0f, r * 1.16f, r * 0.96f, r * 1.04f, r * 1.04f, 0.22f),
            make_oct_ring(0.24f,  0.006f, 0.0f, r * 0.88f, r * 0.80f, r * 0.82f, r * 0.82f, 0.24f),
        });
        std::vector<MeshVertex> glow;
        append_beveled_block(glow, r * 0.96f, -0.02f, 0.0f, 0.032f, 0.30f, 0.038f, 0.20f);
        append_submesh(kit.thigh, std::move(obs), ArmorMaterialRole::Obsidian, 0.86f, 0.0f);
        append_submesh(kit.thigh, std::move(shell), ArmorMaterialRole::Shell, 0.76f, 0.0f);
        append_submesh(kit.thigh, std::move(glow), ArmorMaterialRole::Emissive, 0.96f, 0.92f);
    }

    add_knee_shield(kit.knee_guard, 0.118f, 0.172f, 0.128f, true);

    {
        const float r = 0.112f;
        std::vector<MeshVertex> shell;
        append_lofted_prism(shell, {
            make_oct_ring(-0.48f, 0.01f * r, 0.0f, r * 0.72f, r * 0.66f, r * 0.70f, r * 0.70f, 0.26f),
            make_oct_ring(-0.14f, 0.05f * r, 0.0f, r * 1.22f, r * 0.96f, r * 0.94f, r * 0.94f, 0.22f),
            make_oct_ring(0.24f,  0.01f * r, 0.0f, r * 0.78f, r * 0.70f, r * 0.70f, r * 0.70f, 0.24f),
            make_oct_ring(0.46f,  0.0f, 0.0f, r * 0.60f, r * 0.58f, r * 0.60f, r * 0.60f, 0.26f),
        });
        std::vector<MeshVertex> glow;
        append_beveled_block(glow, r * 0.84f, 0.02f, 0.0f, 0.032f, 0.36f, 0.036f, 0.20f);
        append_beveled_block(glow, 0.0f, 0.30f, 0.0f, r * 1.62f, 0.052f, r * 1.52f, 0.22f);
        append_submesh(kit.shin, std::move(shell), ArmorMaterialRole::Shell, 0.78f, 0.0f);
        append_submesh(kit.shin, std::move(glow), ArmorMaterialRole::Emissive, 0.96f, 0.92f);
    }

    {
        const float len = 0.42f, h = 0.165f, w = 0.225f;
        const float sole_h = h * 0.28f;
        std::vector<MeshVertex> sole;
        append_lofted_prism(sole, {
            make_tapered_front_ring(0.0f,   len * 0.16f, len * 0.60f, len * 0.34f, w * 0.50f, 0.56f, 0.68f),
            make_tapered_front_ring(sole_h, len * 0.15f, len * 0.58f, len * 0.33f, w * 0.48f, 0.54f, 0.66f),
        });
        std::vector<MeshVertex> upper;
        append_lofted_prism(upper, {
            make_tapered_front_ring(sole_h,   len * 0.14f, len * 0.55f, len * 0.31f, w * 0.46f, 0.52f, 0.64f),
            make_tapered_front_ring(h * 0.56f, len * 0.08f, len * 0.42f, len * 0.26f, w * 0.40f, 0.50f, 0.62f),
            make_tapered_front_ring(h * 0.82f, 0.0f,        len * 0.22f, len * 0.20f, w * 0.34f, 0.56f, 0.68f),
        });
        std::vector<MeshVertex> trim;
        append_beveled_block(trim, len * 0.22f, h * 0.48f, 0.0f, len * 0.26f, h * 0.16f, w * 0.58f, 0.20f);
        sole.insert(sole.end(), trim.begin(), trim.end());
        append_submesh(kit.foot, std::move(sole), ArmorMaterialRole::Emissive, 0.96f, 0.92f);
        append_submesh(kit.foot, std::move(upper), ArmorMaterialRole::Shell, 0.78f, 0.0f);
    }
    return kit;
}

}  // namespace

std::vector<MeshVertex> build_geodesic_icosphere_mesh(int subdivisions) {
    const float t = (1.0f + std::sqrt(5.0f)) * 0.5f;
    std::vector<P3> base_verts = {
        p3_norm({-1.0f,  t, 0.0f}), p3_norm({ 1.0f,  t, 0.0f}),
        p3_norm({-1.0f, -t, 0.0f}), p3_norm({ 1.0f, -t, 0.0f}),
        p3_norm({ 0.0f, -1.0f,  t}), p3_norm({ 0.0f,  1.0f,  t}),
        p3_norm({ 0.0f, -1.0f, -t}), p3_norm({ 0.0f,  1.0f, -t}),
        p3_norm({  t, 0.0f, -1.0f}), p3_norm({  t, 0.0f,  1.0f}),
        p3_norm({ -t, 0.0f, -1.0f}), p3_norm({ -t, 0.0f,  1.0f}),
    };

    struct TriP3 {
        P3 a;
        P3 b;
        P3 c;
    };

    const std::array<std::array<int, 3>, 20> base_idx = {{
        {0, 11, 5}, {0, 5, 1}, {0, 1, 7}, {0, 7, 10}, {0, 10, 11},
        {1, 5, 9},  {5, 11, 4}, {11, 10, 2}, {10, 7, 6}, {7, 1, 8},
        {3, 9, 4},  {3, 4, 2}, {3, 2, 6}, {3, 6, 8}, {3, 8, 9},
        {4, 9, 5},  {2, 4, 11}, {6, 2, 10}, {8, 6, 7}, {9, 8, 1},
    }};

    std::vector<TriP3> tris;
    tris.reserve(20u);
    for (const auto& f : base_idx) {
        tris.push_back(TriP3{
            base_verts[static_cast<std::size_t>(f[0])],
            base_verts[static_cast<std::size_t>(f[1])],
            base_verts[static_cast<std::size_t>(f[2])],
        });
    }

    const int clamped_sub = std::clamp(subdivisions, 0, 2);
    for (int s = 0; s < clamped_sub; ++s) {
        std::vector<TriP3> next;
        next.reserve(tris.size() * 4u);
        for (const TriP3& tri : tris) {
            const P3 ab = p3_norm(p3_add(tri.a, tri.b));
            const P3 bc = p3_norm(p3_add(tri.b, tri.c));
            const P3 ca = p3_norm(p3_add(tri.c, tri.a));
            next.push_back(TriP3{tri.a, ab, ca});
            next.push_back(TriP3{tri.b, bc, ab});
            next.push_back(TriP3{tri.c, ca, bc});
            next.push_back(TriP3{ab, bc, ca});
        }
        tris = std::move(next);
    }

    std::vector<MeshVertex> out;
    out.reserve(tris.size() * 3u);
    for (const TriP3& tri : tris) {
        const P3 mid = p3_scale(p3_add(p3_add(tri.a, tri.b), tri.c), 1.0f / 3.0f);
        push_flat_tri_outward(out, tri.a, tri.b, tri.c, mid);
    }
    return out;
}

ArchetypeMeshKitData build_archetype_mesh_kit(sim::AnimStyle style) {
    switch (style) {
        case sim::AnimStyle::Rushdown: return build_striker_kit();
        case sim::AnimStyle::Spacie:   return build_blitz_kit();
        case sim::AnimStyle::Floaty:   return build_zephyr_kit();
        case sim::AnimStyle::Heavy:    return build_titan_kit();
        case sim::AnimStyle::Siege:    return build_quake_kit();
        case sim::AnimStyle::Psychic:  return build_esper_kit();
        case sim::AnimStyle::Architect: return build_civic_kit();
        case sim::AnimStyle::FluxHydro: return build_fluxo_hydro_kit();
        case sim::AnimStyle::FluxBio:   return build_fluxo_bio_kit();
        case sim::AnimStyle::FluxPyro:  return build_fluxo_pyro_kit();
        case sim::AnimStyle::Balanced:
        default:                       return build_vanguard_kit();
    }
}

std::vector<SculptedSubMesh> build_copied_headgear_meshes(
    sim::AnimStyle copied_style,
    bool for_round_core) {
    std::vector<SculptedSubMesh> out{};
    const float y_off = for_round_core ? 0.02f : 0.14f;
    switch (copied_style) {
        case sim::AnimStyle::Balanced:
            build_vanguard_head_accessory(out, y_off);
            break;
        case sim::AnimStyle::Rushdown:
            build_striker_head_accessory(out, y_off);
            break;
        case sim::AnimStyle::Spacie:
            build_blitz_head_accessory(out, y_off, !for_round_core);
            break;
        case sim::AnimStyle::Heavy:
            build_titan_head_accessory(out, y_off, !for_round_core);
            break;
        case sim::AnimStyle::Siege:
            build_quake_head_accessory(out, y_off, !for_round_core);
            break;
        case sim::AnimStyle::Psychic:
            build_esper_head_accessory(out, y_off);
            break;
        case sim::AnimStyle::Architect:
            build_civic_head_accessory(out, y_off, !for_round_core);
            break;
        case sim::AnimStyle::FluxHydro:
            build_fluxo_hydro_head_accessory(out, y_off, !for_round_core);
            break;
        case sim::AnimStyle::FluxBio:
            build_fluxo_bio_head_accessory(out, y_off, !for_round_core);
            break;
        case sim::AnimStyle::FluxPyro:
            build_fluxo_pyro_head_accessory(out, y_off, !for_round_core);
            break;
        case sim::AnimStyle::Floaty:
        default:
            break;
    }
    // For round_core (Zephyr crown), guarantee every vertex sits cleanly above y >= 0.0
    if (for_round_core) {
        float min_y = 0.0f;
        for (const SculptedSubMesh& sm : out) {
            for (const MeshVertex& v : sm.vertices) {
                min_y = std::min(min_y, v.py);
            }
        }
        if (min_y < 0.0f) {
            const float lift = -min_y + 0.005f;
            for (SculptedSubMesh& sm : out) {
                for (MeshVertex& v : sm.vertices) {
                    v.py += lift;
                }
            }
        }
    }
    return out;
}

}  // namespace edgecase::app

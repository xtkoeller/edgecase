#include "app/app_icon.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace edgecase::app {

namespace {

struct P2 {
    float x;
    float y;
};

struct RgbaF {
    float r;
    float g;
    float b;
    float a;
};

[[nodiscard]] float sd_rounded_box(float px, float py, float cx, float cy, float hx, float hy, float r) noexcept {
    const float qx = std::fabs(px - cx) - (hx - r);
    const float qy = std::fabs(py - cy) - (hy - r);
    const float ox = std::max(qx, 0.0f);
    const float oy = std::max(qy, 0.0f);
    return std::hypot(ox, oy) + std::min(std::max(qx, qy), 0.0f) - r;
}

template <std::size_t N>
[[nodiscard]] bool point_in_poly(float px, float py, const std::array<P2, N>& poly) noexcept {
    bool inside = false;
    for (std::size_t i = 0u, j = N - 1u; i < N; j = i++) {
        const P2 a = poly[i];
        const P2 b = poly[j];
        const bool cond = ((a.y > py) != (b.y > py)) &&
                          (px < (b.x - a.x) * (py - a.y) / (b.y - a.y + 1e-12f) + a.x);
        if (cond) {
            inside = !inside;
        }
    }
    return inside;
}

template <std::size_t N>
[[nodiscard]] float dist_to_poly_edges(float px, float py, const std::array<P2, N>& poly) noexcept {
    float best_sq = 1e30f;
    for (std::size_t i = 0u; i < N; ++i) {
        const P2 a = poly[i];
        const P2 b = poly[(i + 1u) % N];
        const float abx = b.x - a.x;
        const float aby = b.y - a.y;
        const float apx = px - a.x;
        const float apy = py - a.y;
        const float denom = abx * abx + aby * aby;
        const float t = (denom > 1e-12f) ? std::clamp((apx * abx + apy * aby) / denom, 0.0f, 1.0f) : 0.0f;
        const float dx = apx - abx * t;
        const float dy = apy - aby * t;
        best_sq = std::min(best_sq, dx * dx + dy * dy);
    }
    return std::sqrt(best_sq);
}

[[nodiscard]] RgbaF sample_emblem_256(float x, float y) noexcept {
    // Exact geometry & palette of packaging/linux/edgecase.svg (256x256 viewBox)
    static constexpr RgbaF kClear{0.0f, 0.0f, 0.0f, 0.0f};
    static constexpr RgbaF kObsidian{13.0f / 255.0f, 15.0f / 255.0f, 18.0f / 255.0f, 1.0f};   // #0D0F12
    static constexpr RgbaF kPlateEdge{45.0f / 255.0f, 51.0f / 255.0f, 62.0f / 255.0f, 1.0f};  // #2D333E
    static constexpr RgbaF kHexFill{23.0f / 255.0f, 27.0f / 255.0f, 34.0f / 255.0f, 1.0f};    // #171B22
    static constexpr RgbaF kOrange{249.0f / 255.0f, 115.0f / 255.0f, 22.0f / 255.0f, 1.0f};   // #F97316
    static constexpr RgbaF kAmber{245.0f / 255.0f, 158.0f / 255.0f, 11.0f / 255.0f, 1.0f};    // #F59E0B

    static constexpr std::array<P2, 6> kHexShield = {{
        {128.0f, 34.0f}, {212.0f, 78.0f}, {194.0f, 186.0f},
        {128.0f, 224.0f}, {62.0f, 186.0f}, {44.0f, 78.0f},
    }};
    static constexpr std::array<P2, 4> kTopPrism = {{
        {128.0f, 58.0f}, {184.0f, 88.0f}, {128.0f, 128.0f}, {72.0f, 88.0f},
    }};
    static constexpr std::array<P2, 6> kBotChevron = {{
        {72.0f, 110.0f}, {128.0f, 150.0f}, {184.0f, 110.0f},
        {172.0f, 172.0f}, {128.0f, 198.0f}, {84.0f, 172.0f},
    }};
    static constexpr std::array<P2, 4> kInnerCore = {{
        {128.0f, 136.0f}, {160.0f, 156.0f}, {128.0f, 176.0f}, {96.0f, 156.0f},
    }};

    // 1. Rounded obsidian backing plate (x=8, y=8, w=240, h=240, rx=44, stroke-width=8)
    const float sd_plate = sd_rounded_box(x, y, 128.0f, 128.0f, 120.0f, 120.0f, 44.0f);
    if (sd_plate > 4.0f) {
        return kClear;
    }
    RgbaF col = (sd_plate >= -4.0f) ? kPlateEdge : kObsidian;

    // 2. Hexagonal Brutalist shield + Signal Orange stroke (stroke-width=8)
    if (point_in_poly(x, y, kHexShield)) {
        col = kHexFill;
    }
    if (dist_to_poly_edges(x, y, kHexShield) <= 4.0f) {
        col = kOrange;
    }

    // 3. Upper Signal Orange prism chevron
    if (point_in_poly(x, y, kTopPrism)) {
        col = kOrange;
    }

    // 4. Lower Warm Amber prism chevron
    if (point_in_poly(x, y, kBotChevron)) {
        col = kAmber;
    }

    // 5. Inner obsidian diamond core cutout
    if (point_in_poly(x, y, kInnerCore)) {
        col = kObsidian;
    }

    return col;
}

}  // namespace

AppIconRgba generate_brutalist_prism_icon_rgba(int size) noexcept {
    AppIconRgba out{};
    if (size <= 0 || size > 512) {
        return out;
    }
    out.width = size;
    out.height = size;
    out.pixels.resize(static_cast<std::size_t>(size) * static_cast<std::size_t>(size) * 4u, 0u);

    constexpr int kSub = 4;
    constexpr float kInvSamples = 1.0f / static_cast<float>(kSub * kSub);
    const float scale = 256.0f / static_cast<float>(size);

    for (int py = 0; py < size; ++py) {
        for (int px = 0; px < size; ++px) {
            float ar = 0.0f;
            float ag = 0.0f;
            float ab = 0.0f;
            float aa = 0.0f;
            for (int sy = 0; sy < kSub; ++sy) {
                const float y256 = (static_cast<float>(py) + (static_cast<float>(sy) + 0.5f) / static_cast<float>(kSub)) * scale;
                for (int sx = 0; sx < kSub; ++sx) {
                    const float x256 = (static_cast<float>(px) + (static_cast<float>(sx) + 0.5f) / static_cast<float>(kSub)) * scale;
                    const RgbaF s = sample_emblem_256(x256, y256);
                    ar += s.r * s.a;
                    ag += s.g * s.a;
                    ab += s.b * s.a;
                    aa += s.a;
                }
            }
            const float alpha = std::clamp(aa * kInvSamples, 0.0f, 1.0f);
            float r = 0.0f;
            float g = 0.0f;
            float b = 0.0f;
            if (aa > 1e-4f) {
                r = std::clamp(ar / aa, 0.0f, 1.0f);
                g = std::clamp(ag / aa, 0.0f, 1.0f);
                b = std::clamp(ab / aa, 0.0f, 1.0f);
            }
            const std::size_t idx = static_cast<std::size_t>((py * size + px) * 4);
            out.pixels[idx + 0u] = static_cast<uint8_t>(std::lround(r * 255.0f));
            out.pixels[idx + 1u] = static_cast<uint8_t>(std::lround(g * 255.0f));
            out.pixels[idx + 2u] = static_cast<uint8_t>(std::lround(b * 255.0f));
            out.pixels[idx + 3u] = static_cast<uint8_t>(std::lround(alpha * 255.0f));
        }
    }
    return out;
}

}  // namespace edgecase::app

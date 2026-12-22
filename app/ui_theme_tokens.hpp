#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace edgecase::app::ui {

struct UiColor {
    float r{0.0f};
    float g{0.0f};
    float b{0.0f};
    float a{1.0f};

    [[nodiscard]] constexpr UiColor with_alpha(float new_a) const noexcept {
        return UiColor{r, g, b, new_a};
    }
};

[[nodiscard]] constexpr UiColor rgba_hex(uint32_t rgb, float alpha = 1.0f) noexcept {
    return UiColor{
        static_cast<float>((rgb >> 16u) & 0xFFu) / 255.0f,
        static_cast<float>((rgb >> 8u) & 0xFFu) / 255.0f,
        static_cast<float>(rgb & 0xFFu) / 255.0f,
        alpha,
    };
}

// ---- 4-Tier Neutral Obsidian / Graphite Surface Ramp ----
inline constexpr UiColor kBgVoid = rgba_hex(0x0B0C0Eu);       // #0B0C0E Arena clear & recessed canvas
inline constexpr UiColor kBgPanel = rgba_hex(0x121417u);      // #121417 Main drawer, timeline shell, HUD
inline constexpr UiColor kBgCard = rgba_hex(0x1A1D22u);       // #1A1D22 Elevated card surface, inactive tab
inline constexpr UiColor kBgCardHover = rgba_hex(0x22262Eu);  // #22262E Hovered secondary surface/button
inline constexpr UiColor kBgInput = rgba_hex(0x0F1115u);      // #0F1115 Recessed input / slider / combo track

inline constexpr UiColor kBorderSubtle = rgba_hex(0x272B33u); // #272B33 Card & frame hairlines
inline constexpr UiColor kBorderStrong = rgba_hex(0x3A404Cu); // #3A404C Hovered / focused / ruler ticks

// ---- Neutral Typography Hierarchy ----
inline constexpr UiColor kTextPrimary = rgba_hex(0xF3F4F6u);   // #F3F4F6 15.35:1 on Card
inline constexpr UiColor kTextSecondary = rgba_hex(0xB0B7C3u); // #B0B7C3 8.37:1 on Card
inline constexpr UiColor kTextMuted = rgba_hex(0x828B9Bu);     // #828B9B 4.92-5.70:1 AA across all surfaces

// ---- Signal Orange & Warm Amber Brand / Selection Accents ----
inline constexpr UiColor kAccentOrange = rgba_hex(0xFA7A1Eu);       // #FA7A1E 7.33:1 AAA w/ kBgVoid text
inline constexpr UiColor kAccentOrangeHover = rgba_hex(0xFB923Cu);  // #FB923C 8.65:1 AAA w/ kBgVoid text
inline constexpr UiColor kAccentOrangeActive = rgba_hex(0xEA580Cu); // #EA580C 5.50:1 AA w/ kBgVoid text
inline constexpr UiColor kAccentAmber = rgba_hex(0xFACC15u);        // #FACC15 12.78:1 AAA w/ kBgVoid text

// ---- Semantic Utility Tokens ----
inline constexpr UiColor kStatusSuccess = rgba_hex(0x22C55Eu);  // #22C55E 7.42:1 on Card
inline constexpr UiColor kStatusDanger = rgba_hex(0xF25050u);   // #F25050 4.86:1 on Card
inline constexpr UiColor kDangerBg = rgba_hex(0x34171Au);       // #34171A Muted crimson button surface
inline constexpr UiColor kDangerBgHover = rgba_hex(0x521E23u);  // #521E23 Hovered crimson button surface
inline constexpr UiColor kDangerBgActive = rgba_hex(0x6B232Au); // #6B232A Pressed crimson button surface
inline constexpr UiColor kDangerText = rgba_hex(0xFCA5A5u);     // #FCA5A5 8.68/7.28/5.95:1 on DangerBg/Hover/Active

// ---- 3D Gizmo Axis & Onion-Skin Parity Tokens ----
inline constexpr UiColor kAxisX = rgba_hex(0xF25050u);     // Red = RotX / OffsetX
inline constexpr UiColor kAxisY = rgba_hex(0x22C55Eu);     // Green = RotY / OffsetY
inline constexpr UiColor kAxisZ = rgba_hex(0x3B82F6u);     // Blue = RotZ / OffsetZ
inline constexpr UiColor kOnionPrev = rgba_hex(0x22D3EEu); // Cool Cyan prev keyframe
inline constexpr UiColor kOnionNext = rgba_hex(0xF472B6u); // Warm Magenta next keyframe

// ---- WCAG 2.1 Relative Luminance & Contrast Math ----
[[nodiscard]] inline float srgb_channel_to_linear(float c) noexcept {
    const float clamped = std::clamp(c, 0.0f, 1.0f);
    if (clamped <= 0.04045f) {
        return clamped / 12.92f;
    }
    return std::pow((clamped + 0.055f) / 1.055f, 2.4f);
}

[[nodiscard]] inline float relative_luminance(UiColor c) noexcept {
    return 0.2126f * srgb_channel_to_linear(c.r) +
           0.7152f * srgb_channel_to_linear(c.g) +
           0.0722f * srgb_channel_to_linear(c.b);
}

[[nodiscard]] inline float wcag_contrast_ratio(UiColor fg, UiColor bg) noexcept {
    const float l1 = relative_luminance(fg);
    const float l2 = relative_luminance(bg);
    const float hi = std::max(l1, l2);
    const float lo = std::min(l1, l2);
    return (hi + 0.05f) / (lo + 0.05f);
}

// ---- Responsive 1-6P Match HUD Fighter Card Geometry ----
struct HudCardLayout {
    float start_x{12.0f};
    float card_w{174.0f};
    float card_h{84.0f};
    float gap{10.0f};
    float y_pos{622.0f};
    bool compact{false};
};

[[nodiscard]] inline HudCardLayout compute_hud_card_layout(
    int player_count,
    float disp_w,
    float disp_h,
    bool drawer_open,
    float drawer_w = 376.0f) noexcept {
    const int count = std::clamp(player_count, 1, 6);
    constexpr float kLeftMargin = 12.0f;
    constexpr float kCardH = 84.0f;
    constexpr float kFullW = 174.0f;
    constexpr float kFullGap = 10.0f;
    constexpr float kCompactGap = 6.0f;

    const float right_edge = drawer_open
                                 ? std::max(kLeftMargin + 320.0f, disp_w - drawer_w - 14.0f)
                                 : std::max(kLeftMargin + 320.0f, disp_w - 12.0f);
    const float avail_w = std::max(120.0f, right_edge - kLeftMargin);

    float gap = kFullGap;
    float card_w = kFullW;
    bool compact = false;

    const float needed_full = static_cast<float>(count) * kFullW + static_cast<float>(count - 1) * kFullGap;
    if (needed_full > avail_w) {
        gap = kCompactGap;
        card_w = std::floor(std::max(
            110.0f,
            (avail_w - static_cast<float>(count - 1) * gap) / static_cast<float>(count)));
        compact = (card_w < 168.0f);
    }

    const float total_w = static_cast<float>(count) * card_w + static_cast<float>(count - 1) * gap;
    const float start_x = kLeftMargin + std::max(0.0f, 0.5f * (avail_w - total_w));
    const float y_pos = std::max(64.0f, disp_h - kCardH - 14.0f);

    return HudCardLayout{start_x, card_w, kCardH, gap, y_pos, compact};
}

}  // namespace edgecase::app::ui

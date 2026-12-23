#pragma once

#include <cstdint>
#include <string>

namespace edgecase::app {

enum class DisplayMode : uint8_t {
    BorderlessFullscreen = 0,
    Fullscreen = 1,
    Windowed = 2,
};

struct DisplayConfig {
    DisplayMode mode{DisplayMode::BorderlessFullscreen};
    DisplayMode last_fullscreen_mode{DisplayMode::BorderlessFullscreen};

    [[nodiscard]] static constexpr DisplayConfig defaults() noexcept {
        return DisplayConfig{};
    }
};

struct PresentationViewport {
    int x{0};
    int y{0};
    int w{0};
    int h{0};
    int full_w{0};
    int full_h{0};
    bool pillarboxed{false};
    bool letterboxed{false};
};

// Computes the largest centered 16:9 sub-rectangle inside (win_w, win_h).
// Standard 16:9 windows return full-bleed; ultrawide (21:9/32:9) pillarboxes;
// taller ratios (16:10/4:3) letterbox; degenerate/zero sizes stay safely bounded.
[[nodiscard]] PresentationViewport compute_presentation_viewport(int win_w, int win_h) noexcept;

// Anchors a right-side Studio/Lab drawer inside the centered 16:9 playfield.
void compute_right_drawer_origin(
    const PresentationViewport& pv,
    float drawer_w,
    float margin_x,
    float margin_y,
    float& out_x,
    float& out_y) noexcept;

// Translates logical ImGui mouse coordinates into pixel coordinates local to the centered 16:9 GL viewport.
void translate_mouse_to_viewport_pixels(
    float logical_mx,
    float logical_my,
    float fb_scale_x,
    float fb_scale_y,
    const PresentationViewport& pixel_pv,
    float& out_px,
    float& out_py) noexcept;

// Toggles between Windowed and the last fullscreen mode (default BorderlessFullscreen).
[[nodiscard]] DisplayMode toggle_display_mode_alt_enter(DisplayConfig& cfg) noexcept;

[[nodiscard]] const char* display_mode_label(DisplayMode mode) noexcept;

[[nodiscard]] std::string serialize_display_config_json(const DisplayConfig& cfg);
[[nodiscard]] bool deserialize_display_config_json(const std::string& json_text, DisplayConfig& out_cfg);

[[nodiscard]] bool save_display_config_file(const std::string& path, const DisplayConfig& cfg);
[[nodiscard]] bool load_display_config_file(const std::string& path, DisplayConfig& out_cfg);

}  // namespace edgecase::app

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

// Toggles between Windowed and the last fullscreen mode (default BorderlessFullscreen).
[[nodiscard]] DisplayMode toggle_display_mode_alt_enter(DisplayConfig& cfg) noexcept;

[[nodiscard]] const char* display_mode_label(DisplayMode mode) noexcept;

[[nodiscard]] std::string serialize_display_config_json(const DisplayConfig& cfg);
[[nodiscard]] bool deserialize_display_config_json(const std::string& json_text, DisplayConfig& out_cfg);

[[nodiscard]] bool save_display_config_file(const std::string& path, const DisplayConfig& cfg);
[[nodiscard]] bool load_display_config_file(const std::string& path, DisplayConfig& out_cfg);

}  // namespace edgecase::app

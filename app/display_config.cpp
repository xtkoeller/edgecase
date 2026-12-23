#include "app/display_config.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <system_error>

namespace edgecase::app {

namespace {

[[nodiscard]] const char* mode_to_token(DisplayMode mode) noexcept {
    switch (mode) {
        case DisplayMode::BorderlessFullscreen: return "borderless";
        case DisplayMode::Fullscreen: return "fullscreen";
        case DisplayMode::Windowed: return "windowed";
    }
    return "borderless";
}

[[nodiscard]] DisplayMode token_to_mode(const std::string& tok, DisplayMode fallback) noexcept {
    if (tok == "borderless") {
        return DisplayMode::BorderlessFullscreen;
    }
    if (tok == "fullscreen") {
        return DisplayMode::Fullscreen;
    }
    if (tok == "windowed") {
        return DisplayMode::Windowed;
    }
    return fallback;
}

}  // namespace

PresentationViewport compute_presentation_viewport(int win_w, int win_h) noexcept {
    PresentationViewport pv{};
    pv.full_w = std::max(0, win_w);
    pv.full_h = std::max(0, win_h);
    if (pv.full_w <= 0 || pv.full_h <= 0) {
        return pv;
    }

    const int target_w = static_cast<int>(std::lround(static_cast<double>(pv.full_h) * (16.0 / 9.0)));
    const int target_h = static_cast<int>(std::lround(static_cast<double>(pv.full_w) * (9.0 / 16.0)));

    if (pv.full_w > target_w + 2) {
        pv.w = std::clamp(target_w, 1, pv.full_w);
        pv.h = pv.full_h;
        pv.x = (pv.full_w - pv.w) / 2;
        pv.y = 0;
        pv.pillarboxed = true;
    } else if (pv.full_h > target_h + 2) {
        pv.w = pv.full_w;
        pv.h = std::clamp(target_h, 1, pv.full_h);
        pv.x = 0;
        pv.y = (pv.full_h - pv.h) / 2;
        pv.letterboxed = true;
    } else {
        pv.x = 0;
        pv.y = 0;
        pv.w = pv.full_w;
        pv.h = pv.full_h;
    }
    return pv;
}

void compute_right_drawer_origin(
    const PresentationViewport& pv,
    float drawer_w,
    float margin_x,
    float margin_y,
    float& out_x,
    float& out_y) noexcept {
    const float ox = (pv.w > 0) ? static_cast<float>(pv.x) : 0.0f;
    const float oy = (pv.h > 0) ? static_cast<float>(pv.y) : 0.0f;
    const float pw = (pv.w > 0) ? static_cast<float>(pv.w) : static_cast<float>(pv.full_w);
    out_x = ox + std::max(12.0f, pw - drawer_w - margin_x);
    out_y = oy + margin_y;
}

void translate_mouse_to_viewport_pixels(
    float logical_mx,
    float logical_my,
    float fb_scale_x,
    float fb_scale_y,
    const PresentationViewport& pixel_pv,
    float& out_px,
    float& out_py) noexcept {
    const float sx = (fb_scale_x > 0.0f) ? fb_scale_x : 1.0f;
    const float sy = (fb_scale_y > 0.0f) ? fb_scale_y : 1.0f;
    out_px = logical_mx * sx - static_cast<float>(pixel_pv.x);
    out_py = logical_my * sy - static_cast<float>(pixel_pv.y);
}

DisplayMode toggle_display_mode_alt_enter(DisplayConfig& cfg) noexcept {
    if (cfg.mode == DisplayMode::Windowed) {
        const DisplayMode target = (cfg.last_fullscreen_mode == DisplayMode::Fullscreen)
                                       ? DisplayMode::Fullscreen
                                       : DisplayMode::BorderlessFullscreen;
        cfg.mode = target;
        cfg.last_fullscreen_mode = target;
    } else {
        cfg.last_fullscreen_mode = (cfg.mode == DisplayMode::Fullscreen)
                                       ? DisplayMode::Fullscreen
                                       : DisplayMode::BorderlessFullscreen;
        cfg.mode = DisplayMode::Windowed;
    }
    return cfg.mode;
}

const char* display_mode_label(DisplayMode mode) noexcept {
    switch (mode) {
        case DisplayMode::BorderlessFullscreen: return "Borderless";
        case DisplayMode::Fullscreen: return "Fullscreen";
        case DisplayMode::Windowed: return "Windowed";
    }
    return "Borderless";
}

std::string serialize_display_config_json(const DisplayConfig& cfg) {
    nlohmann::json root{};
    root["version"] = 1;
    root["mode"] = mode_to_token(cfg.mode);
    const DisplayMode last_fs = (cfg.last_fullscreen_mode == DisplayMode::Fullscreen)
                                    ? DisplayMode::Fullscreen
                                    : DisplayMode::BorderlessFullscreen;
    root["last_fullscreen_mode"] = mode_to_token(last_fs);
    return root.dump(2) + "\n";
}

bool deserialize_display_config_json(const std::string& json_text, DisplayConfig& out_cfg) {
    out_cfg = DisplayConfig::defaults();
    nlohmann::json root = nlohmann::json::parse(json_text, nullptr, false);
    if (root.is_discarded() || !root.is_object()) {
        return false;
    }

    if (root.contains("mode") && root["mode"].is_string()) {
        out_cfg.mode = token_to_mode(root["mode"].get<std::string>(), DisplayMode::BorderlessFullscreen);
    }
    if (root.contains("last_fullscreen_mode") && root["last_fullscreen_mode"].is_string()) {
        const DisplayMode parsed =
            token_to_mode(root["last_fullscreen_mode"].get<std::string>(), DisplayMode::BorderlessFullscreen);
        out_cfg.last_fullscreen_mode = (parsed == DisplayMode::Fullscreen)
                                           ? DisplayMode::Fullscreen
                                           : DisplayMode::BorderlessFullscreen;
    }
    if (out_cfg.mode != DisplayMode::Windowed) {
        out_cfg.last_fullscreen_mode = out_cfg.mode;
    }
    return true;
}

bool save_display_config_file(const std::string& path, const DisplayConfig& cfg) {
    if (path.empty()) {
        return false;
    }
    try {
        const std::filesystem::path target(path);
        if (target.has_parent_path()) {
            std::error_code ec{};
            std::filesystem::create_directories(target.parent_path(), ec);
        }
        const std::filesystem::path tmp = std::filesystem::path(path + ".tmp");
        {
            std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
            if (!ofs.is_open()) {
                return false;
            }
            const std::string payload = serialize_display_config_json(cfg);
            ofs.write(payload.data(), static_cast<std::streamsize>(payload.size()));
            ofs.flush();
            if (!ofs.good()) {
                return false;
            }
        }
        std::error_code ec{};
        std::filesystem::rename(tmp, target, ec);
        if (ec) {
            std::error_code rm_ec{};
            std::filesystem::remove(target, rm_ec);
            ec.clear();
            std::filesystem::rename(tmp, target, ec);
            if (ec) {
                std::filesystem::remove(tmp, rm_ec);
                return false;
            }
        }
        return true;
    } catch (...) {
        return false;
    }
}

bool load_display_config_file(const std::string& path, DisplayConfig& out_cfg) {
    out_cfg = DisplayConfig::defaults();
    if (path.empty()) {
        return false;
    }
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) {
        return false;
    }
    std::ostringstream oss{};
    oss << ifs.rdbuf();
    return deserialize_display_config_json(oss.str(), out_cfg);
}

}  // namespace edgecase::app

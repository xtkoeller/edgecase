#pragma once

#include <cstdint>
#include <vector>

namespace edgecase::app {

struct AppIconRgba {
    int width{0};
    int height{0};
    std::vector<uint8_t> pixels{};  // Tightly packed RGBA8888 (width * height * 4)
};

// Procedurally rasterizes the Brutalist Prism emblem (matching packaging/linux/edgecase.svg)
// with 4x4 supersampling into an RGBA8888 buffer for SDL_SetWindowIcon.
[[nodiscard]] AppIconRgba generate_brutalist_prism_icon_rgba(int size) noexcept;

}  // namespace edgecase::app

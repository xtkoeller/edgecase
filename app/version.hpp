#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <string_view>

namespace edgecase::app {

#ifndef EDGECASE_APP_VERSION
#define EDGECASE_APP_VERSION "0.4.0"
#endif

#ifndef EDGECASE_UPDATE_MANIFEST_URL
#define EDGECASE_UPDATE_MANIFEST_URL "https://github.com/xtkoeller/edgecase/releases/latest/download/manifest.json"
#endif

struct SemVer {
    uint32_t major{0u};
    uint32_t minor{0u};
    uint32_t patch{0u};
};

[[nodiscard]] inline bool parse_semver(std::string_view text, SemVer& out) noexcept {
    out = SemVer{};
    if (text.empty()) {
        return false;
    }
    if (text[0] == 'v' || text[0] == 'V') {
        text.remove_prefix(1u);
    }
    if (text.empty()) {
        return false;
    }

    uint32_t parts[3]{0u, 0u, 0u};
    int part_idx = 0;
    std::size_t pos = 0u;
    while (pos <= text.size()) {
        if (part_idx >= 3) {
            return false;
        }
        const std::size_t dot = text.find('.', pos);
        const std::string_view seg =
            (dot == std::string_view::npos) ? text.substr(pos) : text.substr(pos, dot - pos);
        if (seg.empty() || seg.size() > 10u) {
            return false;
        }
        uint64_t val = 0u;
        for (char c : seg) {
            if (c < '0' || c > '9') {
                return false;
            }
            val = val * 10u + static_cast<uint64_t>(c - '0');
            if (val > static_cast<uint64_t>(std::numeric_limits<uint32_t>::max())) {
                return false;
            }
        }
        parts[part_idx++] = static_cast<uint32_t>(val);
        if (dot == std::string_view::npos) {
            break;
        }
        pos = dot + 1u;
    }

    if (part_idx != 3) {
        return false;
    }
    out = SemVer{parts[0], parts[1], parts[2]};
    return true;
}

[[nodiscard]] inline int compare_semver(const SemVer& a, const SemVer& b) noexcept {
    if (a.major != b.major) return (a.major < b.major) ? -1 : 1;
    if (a.minor != b.minor) return (a.minor < b.minor) ? -1 : 1;
    if (a.patch != b.patch) return (a.patch < b.patch) ? -1 : 1;
    return 0;
}

[[nodiscard]] inline std::string_view current_app_version() noexcept {
    return EDGECASE_APP_VERSION;
}

[[nodiscard]] inline std::string_view default_update_manifest_url() noexcept {
    return EDGECASE_UPDATE_MANIFEST_URL;
}

[[nodiscard]] inline std::string_view current_platform_key() noexcept {
#if defined(_WIN32)
    return "windows-x64";
#elif defined(__linux__)
    return "linux-x64";
#else
    return "unknown";
#endif
}

}  // namespace edgecase::app

#include "app/user_paths.hpp"

#include <SDL3/SDL.h>

#include <filesystem>
#include <system_error>

namespace edgecase::app {

UserConfigPaths build_user_config_paths(std::string_view base_dir) {
    std::filesystem::path base = base_dir.empty() ? std::filesystem::path(".") : std::filesystem::path(base_dir);
    base = base.lexically_normal();

    UserConfigPaths out{};
    out.config_dir = base.string();
    out.controls_json = (base / "edgecase_controls.json").string();
    out.online_json = (base / "edgecase_online.json").string();
    out.audio_json = (base / "edgecase_audio.json").string();
    out.display_json = (base / "edgecase_display.json").string();
    out.crash_log_path = (base / "edgecase_crash.log").string();
    out.imgui_ini = (base / "imgui.ini").string();
    out.updates_dir = (base / "updates").string();
    return out;
}

UserConfigPaths resolve_runtime_user_config_paths() {
    char* pref = SDL_GetPrefPath("Edgecase", "Edgecase");
    if (pref != nullptr && pref[0] != '\0') {
        const std::string dir(pref);
        SDL_free(pref);
        return build_user_config_paths(dir);
    }
    if (pref != nullptr) {
        SDL_free(pref);
    }
    std::error_code ec{};
    const std::filesystem::path cwd = std::filesystem::current_path(ec);
    return build_user_config_paths(ec ? std::string_view(".") : std::string_view(cwd.string()));
}

bool migrate_legacy_file_if_missing(
    const std::string& legacy_path,
    const std::string& target_path) {
    if (legacy_path.empty() || target_path.empty()) {
        return false;
    }

    std::error_code ec{};
    const std::filesystem::path src(legacy_path);
    const std::filesystem::path dst(target_path);

    if (!std::filesystem::exists(src, ec) || ec || !std::filesystem::is_regular_file(src, ec) || ec) {
        return false;
    }
    if (std::filesystem::exists(dst, ec) || ec) {
        return false;
    }

    const std::filesystem::path norm_src = std::filesystem::weakly_canonical(src, ec);
    std::error_code ec2{};
    const std::filesystem::path norm_dst = std::filesystem::weakly_canonical(dst, ec2);
    if (!ec && !ec2 && norm_src == norm_dst) {
        return false;
    }

    if (dst.has_parent_path()) {
        std::error_code dir_ec{};
        std::filesystem::create_directories(dst.parent_path(), dir_ec);
        if (dir_ec) {
            return false;
        }
    }

    std::error_code cp_ec{};
    const bool copied = std::filesystem::copy_file(
        src, dst, std::filesystem::copy_options::none, cp_ec);
    return copied && !cp_ec;
}

void cleanup_stale_backup_binary(std::string_view current_exe_path) {
    if (current_exe_path.empty()) {
        return;
    }
    std::string old_path(current_exe_path);
    old_path += ".old";
    std::error_code ec{};
    if (std::filesystem::exists(old_path, ec) && !ec) {
        std::filesystem::remove(old_path, ec);
    }
}

}  // namespace edgecase::app

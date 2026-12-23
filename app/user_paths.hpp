#pragma once

#include <string>
#include <string_view>

namespace edgecase::app {

struct UserConfigPaths {
    std::string config_dir{};
    std::string controls_json{};
    std::string online_json{};
    std::string audio_json{};
    std::string display_json{};
    std::string crash_log_path{};
    std::string imgui_ini{};
    std::string updates_dir{};
};

[[nodiscard]] UserConfigPaths build_user_config_paths(std::string_view base_dir);
[[nodiscard]] UserConfigPaths resolve_runtime_user_config_paths();

// Copies legacy_path -> target_path once if target does not exist yet (preserving legacy_path).
[[nodiscard]] bool migrate_legacy_file_if_missing(
    const std::string& legacy_path,
    const std::string& target_path);

// Removes leftover "<current_exe_path>.old" backup file from a prior Windows self-update.
void cleanup_stale_backup_binary(std::string_view current_exe_path);

}  // namespace edgecase::app

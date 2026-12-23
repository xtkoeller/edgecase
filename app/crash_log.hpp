#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace edgecase::app {

struct CrashContext {
    const char* app_version{""};
    const char* platform{""};
    const char* screen{""};
    const char* mode{""};
    uint8_t stage_id{0u};
    uint32_t sim_frame{0u};
};

[[nodiscard]] std::string format_crash_report(
    const char* reason,
    uint32_t code,
    const CrashContext& ctx);

[[nodiscard]] std::string build_github_feedback_url(
    std::string_view app_version,
    std::string_view platform_key,
    std::string_view screen_name);

[[nodiscard]] std::string build_file_folder_url(std::string_view dir_path);

[[nodiscard]] bool write_crash_log_file(
    const std::string& path,
    const std::string& report) noexcept;

void install_crash_handlers(const std::string& crash_log_path) noexcept;
void update_crash_context(const CrashContext& ctx) noexcept;

}  // namespace edgecase::app

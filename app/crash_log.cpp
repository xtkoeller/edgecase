#include "app/crash_log.hpp"

#include <atomic>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <exception>
#include <filesystem>
#include <fstream>
#include <system_error>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace edgecase::app {

namespace {

// Static lock-free storage so fault handlers never heap-allocate during a crash.
char g_crash_log_path[512]{};
char g_ctx_version[32]{};
char g_ctx_platform[32]{};
char g_ctx_screen[32]{};
char g_ctx_mode[32]{};
std::atomic<uint8_t> g_ctx_stage{0u};
std::atomic<uint32_t> g_ctx_frame{0u};
std::atomic<bool> g_crash_written{false};

void copy_fixed_str(char* dst, std::size_t dst_cap, const char* src) noexcept {
    if (dst == nullptr || dst_cap == 0u) {
        return;
    }
    if (src == nullptr) {
        dst[0] = '\0';
        return;
    }
    std::size_t i = 0u;
    for (; i + 1u < dst_cap && src[i] != '\0'; ++i) {
        dst[i] = src[i];
    }
    dst[i] = '\0';
}

void append_url_encoded(std::string& out, std::string_view s) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    for (unsigned char c : s) {
        const bool safe =
            (c >= 'A' && c <= 'Z') ||
            (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~';
        if (safe) {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(kHex[(c >> 4u) & 0x0Fu]);
            out.push_back(kHex[c & 0x0Fu]);
        }
    }
}

void write_emergency_crash_file(const char* reason, uint32_t code) noexcept {
    if (g_crash_written.exchange(true)) {
        return;
    }
    if (g_crash_log_path[0] == '\0') {
        return;
    }

    char buf[1024]{};
    const int n = std::snprintf(
        buf, sizeof(buf),
        "=== EDGECASE CRASH REPORT ===\n"
        "Reason: %s\n"
        "Code: 0x%08X\n"
        "Version: %s\n"
        "Platform: %s\n"
        "Screen: %s\n"
        "Mode: %s\n"
        "StageId: %u\n"
        "SimFrame: %u\n",
        (reason != nullptr && reason[0] != '\0') ? reason : "UNKNOWN",
        static_cast<unsigned>(code),
        g_ctx_version[0] != '\0' ? g_ctx_version : "unknown",
        g_ctx_platform[0] != '\0' ? g_ctx_platform : "unknown",
        g_ctx_screen[0] != '\0' ? g_ctx_screen : "unknown",
        g_ctx_mode[0] != '\0' ? g_ctx_mode : "unknown",
        static_cast<unsigned>(g_ctx_stage.load(std::memory_order_relaxed)),
        static_cast<unsigned>(g_ctx_frame.load(std::memory_order_relaxed)));
    if (n <= 0) {
        return;
    }
    const std::size_t len = (static_cast<std::size_t>(n) < sizeof(buf))
                                ? static_cast<std::size_t>(n)
                                : (sizeof(buf) - 1u);
#if defined(_WIN32)
    HANDLE h = CreateFileA(
        g_crash_log_path,
        GENERIC_WRITE,
        FILE_SHARE_READ,
        nullptr,
        CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD written = 0u;
        (void)WriteFile(h, buf, static_cast<DWORD>(len), &written, nullptr);
        CloseHandle(h);
    }
#else
    FILE* f = std::fopen(g_crash_log_path, "wb");
    if (f != nullptr) {
        (void)std::fwrite(buf, 1u, len, f);
        std::fflush(f);
        std::fclose(f);
    }
#endif
}

void handle_signal_crash(int sig) noexcept {
    const char* name = "SIGNAL";
    switch (sig) {
        case SIGSEGV: name = "SIGSEGV"; break;
        case SIGABRT: name = "SIGABRT"; break;
        case SIGFPE: name = "SIGFPE"; break;
        case SIGILL: name = "SIGILL"; break;
        default: break;
    }
    write_emergency_crash_file(name, static_cast<uint32_t>(sig));
    std::signal(sig, SIG_DFL);
    std::raise(sig);
}

void handle_terminate_crash() noexcept {
    write_emergency_crash_file("STD_TERMINATE", 0u);
    std::abort();
}

#if defined(_WIN32)
LONG WINAPI handle_win32_seh_crash(EXCEPTION_POINTERS* info) noexcept {
    const uint32_t code =
        (info != nullptr && info->ExceptionRecord != nullptr)
            ? static_cast<uint32_t>(info->ExceptionRecord->ExceptionCode)
            : 0u;
    write_emergency_crash_file("UNHANDLED_EXCEPTION", code);
    return EXCEPTION_CONTINUE_SEARCH;
}
#endif

}  // namespace

std::string format_crash_report(
    const char* reason,
    uint32_t code,
    const CrashContext& ctx) {
    char ts_buf[64]{};
    const std::time_t now = std::time(nullptr);
    std::tm utc_tm{};
#if defined(_WIN32)
    (void)gmtime_s(&utc_tm, &now);
#else
    (void)gmtime_r(&now, &utc_tm);
#endif
    (void)std::strftime(ts_buf, sizeof(ts_buf), "%Y-%m-%dT%H:%M:%SZ", &utc_tm);

    char out[1024]{};
    std::snprintf(
        out, sizeof(out),
        "=== EDGECASE CRASH REPORT ===\n"
        "TimestampUTC: %s\n"
        "Reason: %s\n"
        "Code: 0x%08X\n"
        "Version: %s\n"
        "Platform: %s\n"
        "Screen: %s\n"
        "Mode: %s\n"
        "StageId: %u\n"
        "SimFrame: %u\n",
        ts_buf,
        (reason != nullptr && reason[0] != '\0') ? reason : "UNKNOWN",
        static_cast<unsigned>(code),
        (ctx.app_version != nullptr && ctx.app_version[0] != '\0') ? ctx.app_version : "unknown",
        (ctx.platform != nullptr && ctx.platform[0] != '\0') ? ctx.platform : "unknown",
        (ctx.screen != nullptr && ctx.screen[0] != '\0') ? ctx.screen : "unknown",
        (ctx.mode != nullptr && ctx.mode[0] != '\0') ? ctx.mode : "unknown",
        static_cast<unsigned>(ctx.stage_id),
        static_cast<unsigned>(ctx.sim_frame));
    return std::string(out);
}

std::string build_github_feedback_url(
    std::string_view app_version,
    std::string_view platform_key,
    std::string_view screen_name) {
    std::string title = "[Playtest Feedback v";
    title += app_version.empty() ? "dev" : app_version;
    title += "] ";

    std::string body =
        "**Version:** v" + std::string(app_version.empty() ? "dev" : app_version) + "\n"
        "**Platform:** " + std::string(platform_key.empty() ? "unknown" : platform_key) + "\n"
        "**Screen:** " + std::string(screen_name.empty() ? "Unknown" : screen_name) + "\n\n"
        "### What happened / Feedback\n"
        "(Describe the bug, gameplay feel note, or suggestion here. If you experienced a crash, please attach `edgecase_crash.log` from Settings -> Open Logs Folder.)\n";

    std::string url = "https://github.com/xtkoeller/edgecase/issues/new?title=";
    append_url_encoded(url, title);
    url += "&body=";
    append_url_encoded(url, body);
    return url;
}

std::string build_file_folder_url(std::string_view dir_path) {
    if (dir_path.empty()) {
        return {};
    }
    std::string norm(dir_path);
    for (char& c : norm) {
        if (c == '\\') {
            c = '/';
        }
    }
    std::string url = "file:///";
    if (!norm.empty() && norm[0] == '/') {
        url = "file://";
    }
    for (unsigned char c : norm) {
        if (c == ' ') {
            url += "%20";
        } else {
            url.push_back(static_cast<char>(c));
        }
    }
    return url;
}

bool write_crash_log_file(const std::string& path, const std::string& report) noexcept {
    if (path.empty()) {
        return false;
    }
    try {
        const std::filesystem::path target(path);
        if (target.has_parent_path()) {
            std::error_code ec{};
            std::filesystem::create_directories(target.parent_path(), ec);
        }
        std::ofstream ofs(target, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            return false;
        }
        ofs.write(report.data(), static_cast<std::streamsize>(report.size()));
        ofs.flush();
        return ofs.good();
    } catch (...) {
        return false;
    }
}

void install_crash_handlers(const std::string& crash_log_path) noexcept {
    g_crash_written.store(false, std::memory_order_relaxed);
    copy_fixed_str(g_crash_log_path, sizeof(g_crash_log_path), crash_log_path.c_str());

    if (!crash_log_path.empty()) {
        try {
            const std::filesystem::path p(crash_log_path);
            if (p.has_parent_path()) {
                std::error_code ec{};
                std::filesystem::create_directories(p.parent_path(), ec);
            }
        } catch (...) {
        }
    }

    std::set_terminate(handle_terminate_crash);
    std::signal(SIGSEGV, handle_signal_crash);
    std::signal(SIGABRT, handle_signal_crash);
    std::signal(SIGFPE, handle_signal_crash);
    std::signal(SIGILL, handle_signal_crash);
#if defined(_WIN32)
    SetUnhandledExceptionFilter(handle_win32_seh_crash);
#endif
}

void update_crash_context(const CrashContext& ctx) noexcept {
    copy_fixed_str(g_ctx_version, sizeof(g_ctx_version), ctx.app_version);
    copy_fixed_str(g_ctx_platform, sizeof(g_ctx_platform), ctx.platform);
    copy_fixed_str(g_ctx_screen, sizeof(g_ctx_screen), ctx.screen);
    copy_fixed_str(g_ctx_mode, sizeof(g_ctx_mode), ctx.mode);
    g_ctx_stage.store(ctx.stage_id, std::memory_order_relaxed);
    g_ctx_frame.store(ctx.sim_frame, std::memory_order_relaxed);
}

}  // namespace edgecase::app

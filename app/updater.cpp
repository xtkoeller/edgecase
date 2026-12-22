#include "app/updater.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <system_error>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>
#elif defined(__linux__)
#include <cerrno>
#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace edgecase::app {

namespace {

[[nodiscard]] std::string sanitize_notes(std::string_view raw, std::size_t max_len) {
    std::string out;
    out.reserve(std::min(raw.size(), max_len));
    bool prev_space = false;
    for (char c : raw) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (u == '\n' || u == '\r' || u == '\t') {
            if (!out.empty() && !prev_space) {
                out.push_back(' ');
                prev_space = true;
            }
        } else if (u >= 0x20u && u <= 0x7Eu) {
            out.push_back(c);
            prev_space = (c == ' ');
        }
        if (out.size() >= max_len) {
            break;
        }
    }
    while (!out.empty() && out.back() == ' ') {
        out.pop_back();
    }
    return out;
}

#if defined(_WIN32)

[[nodiscard]] std::wstring utf8_to_wide(std::string_view s) {
    if (s.empty()) {
        return {};
    }
    const int needed = MultiByteToWideChar(
        CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (needed <= 0) {
        return {};
    }
    std::wstring out(static_cast<std::size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), needed);
    return out;
}

[[nodiscard]] std::string wide_to_utf8(std::wstring_view ws) {
    if (ws.empty()) {
        return {};
    }
    const int needed = WideCharToMultiByte(
        CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) {
        return {};
    }
    std::string out(static_cast<std::size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), out.data(), needed, nullptr, nullptr);
    return out;
}

[[nodiscard]] std::wstring quote_win_arg(std::wstring_view arg) {
    std::wstring out;
    out.push_back(L'"');
    std::size_t backslashes = 0u;
    for (wchar_t c : arg) {
        if (c == L'\\') {
            ++backslashes;
        } else if (c == L'"') {
            out.append(backslashes * 2u + 1u, L'\\');
            out.push_back(L'"');
            backslashes = 0u;
        } else {
            out.append(backslashes, L'\\');
            backslashes = 0u;
            out.push_back(c);
        }
    }
    out.append(backslashes * 2u, L'\\');
    out.push_back(L'"');
    return out;
}

[[nodiscard]] std::wstring get_system32_tool(const wchar_t* rel_path) {
    wchar_t sysdir[MAX_PATH]{};
    const UINT n = GetSystemDirectoryW(sysdir, MAX_PATH);
    if (n == 0u || n >= MAX_PATH) {
        return std::wstring(rel_path);
    }
    std::wstring full(sysdir, n);
    if (!full.empty() && full.back() != L'\\') {
        full.push_back(L'\\');
    }
    full += rel_path;
    return full;
}

constexpr DWORD kWinHttpRedirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;

struct WinHttpAbortSlots {
    std::mutex* mutex{nullptr};
    void** session_slot{nullptr};
    void** request_slot{nullptr};
};

// Ensures WinHttpCloseHandle is invoked at most once even when cancel_and_join() aborts concurrently.
struct ScopedAbortableWinHttpHandle {
    std::mutex* mutex{nullptr};
    void** slot{nullptr};
    HINTERNET h{nullptr};

    ScopedAbortableWinHttpHandle() = default;
    ScopedAbortableWinHttpHandle(std::mutex* m, void** s, HINTERNET handle) noexcept
        : mutex(m), slot(s), h(handle) {
        if (mutex != nullptr && slot != nullptr && h != nullptr) {
            std::lock_guard<std::mutex> lk(*mutex);
            *slot = h;
        }
    }
    ~ScopedAbortableWinHttpHandle() {
        close_once();
    }
    void close_once() noexcept {
        if (h == nullptr) {
            return;
        }
        HINTERNET to_close = nullptr;
        if (mutex != nullptr && slot != nullptr) {
            std::lock_guard<std::mutex> lk(*mutex);
            if (*slot == h) {
                *slot = nullptr;
                to_close = h;
            }
        } else {
            to_close = h;
        }
        h = nullptr;
        if (to_close != nullptr) {
            WinHttpCloseHandle(to_close);
        }
    }
    ScopedAbortableWinHttpHandle(const ScopedAbortableWinHttpHandle&) = delete;
    ScopedAbortableWinHttpHandle& operator=(const ScopedAbortableWinHttpHandle&) = delete;
};

struct WinHttpHandle {
    HINTERNET h{nullptr};
    WinHttpHandle() = default;
    explicit WinHttpHandle(HINTERNET handle) noexcept : h(handle) {}
    ~WinHttpHandle() {
        if (h != nullptr) {
            WinHttpCloseHandle(h);
        }
    }
    WinHttpHandle(const WinHttpHandle&) = delete;
    WinHttpHandle& operator=(const WinHttpHandle&) = delete;
};

[[nodiscard]] bool winhttp_fetch(
    const std::string& url,
    uint64_t max_bytes,
    const std::atomic<bool>& cancel,
    WinHttpAbortSlots abort_slots,
    const std::function<bool(const uint8_t*, std::size_t, uint64_t)>& sink,
    std::string& out_error) {
    if (cancel.load(std::memory_order_acquire)) {
        out_error = "Update cancelled.";
        return false;
    }
    const std::wstring wurl = utf8_to_wide(url);
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host_buf[512]{};
    wchar_t path_buf[2048]{};
    wchar_t extra_buf[512]{};
    uc.lpszHostName = host_buf;
    uc.dwHostNameLength = static_cast<DWORD>(std::size(host_buf));
    uc.lpszUrlPath = path_buf;
    uc.dwUrlPathLength = static_cast<DWORD>(std::size(path_buf));
    uc.lpszExtraInfo = extra_buf;
    uc.dwExtraInfoLength = static_cast<DWORD>(std::size(extra_buf));

    if (!WinHttpCrackUrl(wurl.c_str(), static_cast<DWORD>(wurl.size()), 0u, &uc)) {
        out_error = "Invalid update URL.";
        return false;
    }
    if (uc.nScheme != INTERNET_SCHEME_HTTPS && uc.nScheme != INTERNET_SCHEME_HTTP) {
        out_error = "Unsupported URL scheme.";
        return false;
    }

    const std::wstring ua = L"Edgecase-Updater/" + utf8_to_wide(current_app_version());
    ScopedAbortableWinHttpHandle session(
        abort_slots.mutex,
        abort_slots.session_slot,
        WinHttpOpen(
            ua.c_str(),
            WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
            WINHTTP_NO_PROXY_NAME,
            WINHTTP_NO_PROXY_BYPASS,
            0u));
    if (session.h == nullptr) {
        out_error = "Failed to initialize WinHTTP.";
        return false;
    }
    WinHttpSetTimeouts(session.h, 10000, 10000, 15000, 30000);

    const std::wstring host(uc.lpszHostName, uc.dwHostNameLength);
    WinHttpHandle connect(WinHttpConnect(session.h, host.c_str(), uc.nPort, 0u));
    if (connect.h == nullptr) {
        out_error = cancel.load(std::memory_order_acquire)
                        ? "Update cancelled."
                        : "Failed to connect to update server.";
        return false;
    }

    std::wstring target(uc.lpszUrlPath, uc.dwUrlPathLength);
    if (uc.dwExtraInfoLength > 0u) {
        target.append(uc.lpszExtraInfo, uc.dwExtraInfoLength);
    }
    if (target.empty()) {
        target = L"/";
    }

    const DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0u;
    ScopedAbortableWinHttpHandle request(
        abort_slots.mutex,
        abort_slots.request_slot,
        WinHttpOpenRequest(
            connect.h, L"GET", target.c_str(), nullptr,
            WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags));
    if (request.h == nullptr) {
        out_error = cancel.load(std::memory_order_acquire)
                        ? "Update cancelled."
                        : "Failed to create HTTP request.";
        return false;
    }

    // Disallow HTTPS -> HTTP redirect downgrades while still allowing HTTPS -> HTTPS CDN redirects.
    DWORD redir = kWinHttpRedirectPolicy;
    WinHttpSetOption(request.h, WINHTTP_OPTION_REDIRECT_POLICY, &redir, sizeof(redir));

    if (cancel.load(std::memory_order_acquire)) {
        out_error = "Update cancelled.";
        return false;
    }
    if (!WinHttpSendRequest(request.h, WINHTTP_NO_ADDITIONAL_HEADERS, 0u, WINHTTP_NO_REQUEST_DATA, 0u, 0u, 0u) ||
        !WinHttpReceiveResponse(request.h, nullptr)) {
        out_error = cancel.load(std::memory_order_acquire)
                        ? "Update cancelled."
                        : "Unable to reach update server.";
        return false;
    }

    DWORD status_code = 0u;
    DWORD status_sz = sizeof(status_code);
    if (!WinHttpQueryHeaders(
            request.h,
            WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX,
            &status_code,
            &status_sz,
            WINHTTP_NO_HEADER_INDEX) ||
        status_code != 200u) {
        out_error = "Update server returned HTTP " + std::to_string(status_code) + ".";
        return false;
    }

    std::array<uint8_t, 65536> buf{};
    uint64_t total = 0u;
    for (;;) {
        if (cancel.load(std::memory_order_relaxed)) {
            out_error = "Update cancelled.";
            return false;
        }
        DWORD avail = 0u;
        if (!WinHttpQueryDataAvailable(request.h, &avail)) {
            out_error = "Network read failed.";
            return false;
        }
        if (avail == 0u) {
            break;
        }
        while (avail > 0u) {
            if (cancel.load(std::memory_order_relaxed)) {
                out_error = "Update cancelled.";
                return false;
            }
            const DWORD to_read = static_cast<DWORD>(std::min<DWORD>(avail, static_cast<DWORD>(buf.size())));
            DWORD got = 0u;
            if (!WinHttpReadData(request.h, buf.data(), to_read, &got)) {
                out_error = "Network stream interrupted.";
                return false;
            }
            if (got == 0u) {
                break;
            }
            total += static_cast<uint64_t>(got);
            if (total > max_bytes) {
                out_error = "Update download exceeded maximum size limit.";
                return false;
            }
            if (!sink(buf.data(), static_cast<std::size_t>(got), total)) {
                out_error = "Failed writing downloaded update data.";
                return false;
            }
            avail -= got;
        }
    }
    return true;
}

[[nodiscard]] bool win_extract_zip_with_tar(
    const std::string& zip_path,
    const std::string& stage_dir,
    const std::atomic<bool>& cancel,
    std::string& out_error) {
    const std::wstring tar_exe = get_system32_tool(L"tar.exe");
    std::wstring cmd = quote_win_arg(tar_exe);
    cmd += L" -xf ";
    cmd += quote_win_arg(utf8_to_wide(zip_path));
    cmd += L" -C ";
    cmd += quote_win_arg(utf8_to_wide(stage_dir));

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::vector<wchar_t> cmd_mut(cmd.begin(), cmd.end());
    cmd_mut.push_back(L'\0');

    if (!CreateProcessW(
            tar_exe.c_str(),
            cmd_mut.data(),
            nullptr,
            nullptr,
            FALSE,
            CREATE_NO_WINDOW,
            nullptr,
            nullptr,
            &si,
            &pi)) {
        out_error = "Failed to launch tar.exe to extract update archive.";
        return false;
    }

    bool ok = false;
    for (int i = 0; i < 600; ++i) {
        if (cancel.load(std::memory_order_relaxed)) {
            TerminateProcess(pi.hProcess, 1u);
            WaitForSingleObject(pi.hProcess, 2000u);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            out_error = "Update extraction cancelled.";
            return false;
        }
        const DWORD w = WaitForSingleObject(pi.hProcess, 100u);
        if (w == WAIT_OBJECT_0) {
            DWORD ec = 1u;
            GetExitCodeProcess(pi.hProcess, &ec);
            ok = (ec == 0u);
            break;
        }
    }
    if (!ok) {
        TerminateProcess(pi.hProcess, 1u);
        out_error = "Failed to extract Windows update archive.";
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return ok;
}

[[nodiscard]] std::string find_staged_windows_exe(const std::string& stage_dir) {
    std::error_code ec{};
    const std::filesystem::path root(stage_dir);
    if (!std::filesystem::exists(root, ec) || ec) {
        return {};
    }
    for (auto it = std::filesystem::recursive_directory_iterator(
             root, std::filesystem::directory_options::skip_permission_denied, ec);
         !ec && it != std::filesystem::recursive_directory_iterator();
         it.increment(ec)) {
        if (it.depth() > 2) {
            it.disable_recursion_pending();
            continue;
        }
        if (it->is_symlink(ec)) {
            continue;
        }
        if (it->is_regular_file(ec)) {
            const std::string fname = net::lowercase_ascii(it->path().filename().string());
            if (fname == "edgecase_app.exe") {
                return it->path().string();
            }
        }
    }
    return {};
}

[[nodiscard]] bool write_windows_apply_script(const std::string& script_path) {
    static constexpr const char* kScript =
        "param(\n"
        "  [int]$ParentPid,\n"
        "  [string]$SourceExe,\n"
        "  [string]$TargetExe\n"
        ")\n"
        "$ErrorActionPreference = 'Stop'\n"
        "for ($i = 0; $i -lt 150; $i++) {\n"
        "  if (-not (Get-Process -Id $ParentPid -ErrorAction SilentlyContinue)) { break }\n"
        "  Start-Sleep -Milliseconds 100\n"
        "}\n"
        "$workDir = Split-Path -Parent $TargetExe\n"
        "$backup = \"$TargetExe.old\"\n"
        "if (Test-Path -LiteralPath $backup) {\n"
        "  Remove-Item -LiteralPath $backup -Force -ErrorAction SilentlyContinue\n"
        "}\n"
        "$moved = $false\n"
        "try {\n"
        "  Move-Item -LiteralPath $TargetExe -Destination $backup -Force\n"
        "  $moved = $true\n"
        "  Copy-Item -LiteralPath $SourceExe -Destination $TargetExe -Force\n"
        "} catch {\n"
        "  if ($moved -and (Test-Path -LiteralPath $backup) -and -not (Test-Path -LiteralPath $TargetExe)) {\n"
        "    Move-Item -LiteralPath $backup -Destination $TargetExe -Force -ErrorAction SilentlyContinue\n"
        "  }\n"
        "  if (Test-Path -LiteralPath $TargetExe) {\n"
        "    Start-Process -FilePath $TargetExe -WorkingDirectory $workDir\n"
        "  }\n"
        "  exit 1\n"
        "}\n"
        "Start-Process -FilePath $TargetExe -WorkingDirectory $workDir\n";

    std::ofstream ofs(script_path, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) {
        return false;
    }
    ofs << kScript;
    ofs.flush();
    return static_cast<bool>(ofs);
}

#elif defined(__linux__)

[[nodiscard]] bool is_linux_curl_available() noexcept {
    const char* path_env = std::getenv("PATH");
    if (path_env == nullptr || path_env[0] == '\0') {
        return ::access("/usr/bin/curl", X_OK) == 0;
    }
    std::string_view pv(path_env);
    std::size_t start = 0u;
    while (start <= pv.size()) {
        const std::size_t sep = pv.find(':', start);
        const std::string_view dir =
            (sep == std::string_view::npos) ? pv.substr(start) : pv.substr(start, sep - start);
        if (!dir.empty()) {
            std::string cand(dir);
            if (cand.back() != '/') {
                cand.push_back('/');
            }
            cand += "curl";
            if (::access(cand.c_str(), X_OK) == 0) {
                return true;
            }
        }
        if (sep == std::string_view::npos) {
            break;
        }
        start = sep + 1u;
    }
    return false;
}

void kill_and_reap_linux_child(pid_t pid) noexcept {
    if (pid <= 0) {
        return;
    }
    ::kill(pid, SIGTERM);
    int status = 0;
    for (int i = 0; i < 20; ++i) {
        const pid_t r = ::waitpid(pid, &status, WNOHANG);
        if (r == pid) {
            return;
        }
        if (r < 0 && errno != EINTR) {
            return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    ::kill(pid, SIGKILL);
    for (;;) {
        const pid_t r = ::waitpid(pid, &status, 0);
        if (r == pid || (r < 0 && errno != EINTR)) {
            break;
        }
    }
}

[[nodiscard]] bool linux_curl_download(
    const std::string& url,
    const std::string& out_path,
    uint64_t max_bytes,
    int max_time_sec,
    const std::atomic<bool>& cancel,
    const std::function<void(uint64_t)>& progress_cb,
    std::string& out_error) {
    const std::string max_time_str = std::to_string(max_time_sec);
    const std::string max_size_str = std::to_string(max_bytes);
    const std::string proto_arg = (url.rfind("https://", 0u) == 0u) ? "=https" : "=http,https";

    const pid_t pid = ::fork();
    if (pid < 0) {
        out_error = "Failed to spawn curl process.";
        return false;
    }
    if (pid == 0) {
        const int devnull = ::open("/dev/null", O_WRONLY);
        if (devnull >= 0) {
            ::dup2(devnull, STDOUT_FILENO);
            ::dup2(devnull, STDERR_FILENO);
            ::close(devnull);
        }
        std::vector<char*> argv;
        std::vector<std::string> args = {
            "curl",
            "-fsSL",
            "--proto",
            proto_arg,
            "--proto-redir",
            proto_arg,
            "--max-redirs",
            "5",
            "--connect-timeout",
            "10",
            "--max-time",
            max_time_str,
            "--max-filesize",
            max_size_str,
            "-o",
            out_path,
            url,
        };
        argv.reserve(args.size() + 1u);
        for (std::string& a : args) {
            argv.push_back(a.data());
        }
        argv.push_back(nullptr);
        ::execvp("curl", argv.data());
        ::_exit(127);
    }

    int status = 0;
    for (;;) {
        if (cancel.load(std::memory_order_relaxed)) {
            kill_and_reap_linux_child(pid);
            out_error = "Update cancelled.";
            return false;
        }
        const pid_t r = ::waitpid(pid, &status, WNOHANG);
        if (r == pid) {
            break;
        }
        if (r < 0) {
            if (errno == EINTR) {
                continue;
            }
            kill_and_reap_linux_child(pid);
            out_error = "Lost connection to curl helper.";
            return false;
        }
        std::error_code sz_ec{};
        const uint64_t sz = std::filesystem::file_size(out_path, sz_ec);
        if (!sz_ec) {
            if (sz > max_bytes) {
                kill_and_reap_linux_child(pid);
                out_error = "Update download exceeded maximum size limit.";
                return false;
            }
            if (progress_cb) {
                progress_cb(sz);
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        out_error = "Unable to download update via curl.";
        return false;
    }
    std::error_code sz_ec{};
    const uint64_t final_sz = std::filesystem::file_size(out_path, sz_ec);
    if (sz_ec || final_sz > max_bytes) {
        out_error = "Downloaded update file failed size check.";
        return false;
    }
    if (progress_cb) {
        progress_cb(final_sz);
    }
    return true;
}

#endif

}  // namespace

bool is_safe_update_url(std::string_view url, bool allow_local_http) noexcept {
    if (url.empty() || url.size() > 1024u) {
        return false;
    }
    for (char c : url) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (u < 0x21u || u >= 0x7Fu) {
            return false;
        }
        switch (c) {
            case '"':
            case '\'':
            case '`':
            case ';':
            case '|':
            case '&':
            case '$':
            case '<':
            case '>':
            case '\\':
                return false;
            default:
                break;
        }
    }

    constexpr std::string_view kHttps = "https://";
    if (url.size() > kHttps.size() && url.substr(0u, kHttps.size()) == kHttps) {
        const std::string_view rest = url.substr(kHttps.size());
        return !rest.empty() && rest[0] != '/';
    }

    if (allow_local_http) {
        constexpr std::string_view kLocalIp = "http://127.0.0.1:";
        constexpr std::string_view kLocalHost = "http://localhost:";
        if ((url.size() > kLocalIp.size() && url.substr(0u, kLocalIp.size()) == kLocalIp) ||
            (url.size() > kLocalHost.size() && url.substr(0u, kLocalHost.size()) == kLocalHost)) {
            return true;
        }
    }
    return false;
}

bool is_safe_artifact_filename(std::string_view filename) noexcept {
    if (filename.empty() || filename.size() > 128u) {
        return false;
    }
    if (filename == "." || filename == ".." || filename.find("..") != std::string_view::npos) {
        return false;
    }
    for (char c : filename) {
        const bool ok =
            (c >= 'a' && c <= 'z') ||
            (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') ||
            c == '.' || c == '_' || c == '-';
        if (!ok) {
            return false;
        }
    }
    return true;
}

bool parse_update_manifest(
    std::string_view json_text,
    std::string_view platform_key,
    UpdateManifestInfo& out,
    std::string& out_error,
    bool allow_local_http) {
    out = UpdateManifestInfo{};
    out_error.clear();

    const nlohmann::json root = nlohmann::json::parse(json_text.begin(), json_text.end(), nullptr, false);
    if (root.is_discarded() || !root.is_object()) {
        out_error = "Invalid manifest JSON.";
        return false;
    }

    const auto it_schema = root.find("schema_version");
    if (it_schema == root.end() || !it_schema->is_number_integer() || it_schema->get<int64_t>() != 1) {
        out_error = "Unsupported manifest schema_version.";
        return false;
    }

    const auto it_ver = root.find("version");
    if (it_ver == root.end() || !it_ver->is_string()) {
        out_error = "Manifest missing version string.";
        return false;
    }
    const std::string ver_str = it_ver->get<std::string>();
    SemVer parsed_ver{};
    if (!parse_semver(ver_str, parsed_ver)) {
        out_error = "Manifest version is not valid SemVer.";
        return false;
    }
    out.version_str =
        std::to_string(parsed_ver.major) + "." +
        std::to_string(parsed_ver.minor) + "." +
        std::to_string(parsed_ver.patch);
    out.version = parsed_ver;

    if (const auto it_proto = root.find("protocol_version"); it_proto != root.end()) {
        if (!it_proto->is_number_integer()) {
            out_error = "Manifest protocol_version must be an integer.";
            return false;
        }
        const int64_t pv = it_proto->get<int64_t>();
        if (pv < 0 || pv > 255) {
            out_error = "Manifest protocol_version out of range.";
            return false;
        }
        out.protocol_version = static_cast<uint8_t>(pv);
    }

    const auto it_rel = root.find("release_url");
    if (it_rel == root.end() || !it_rel->is_string()) {
        out_error = "Manifest missing release_url.";
        return false;
    }
    out.release_url = it_rel->get<std::string>();
    if (!is_safe_update_url(out.release_url, allow_local_http)) {
        out_error = "Manifest release_url failed HTTPS safety check.";
        return false;
    }

    if (const auto it_notes = root.find("notes"); it_notes != root.end() && it_notes->is_string()) {
        out.notes = sanitize_notes(it_notes->get<std::string>(), 280u);
    }

    if (const auto it_arts = root.find("artifacts"); it_arts != root.end()) {
        if (!it_arts->is_object()) {
            out_error = "Manifest artifacts must be an object.";
            return false;
        }
        const std::string pkey(platform_key);
        const auto it_plat = it_arts->find(pkey);
        if (it_plat != it_arts->end()) {
            if (!it_plat->is_object()) {
                out_error = "Platform artifact entry must be an object.";
                return false;
            }
            const auto it_fn = it_plat->find("filename");
            const auto it_url = it_plat->find("url");
            const auto it_sha = it_plat->find("sha256");
            const auto it_sz = it_plat->find("size_bytes");
            if (it_fn == it_plat->end() || !it_fn->is_string() ||
                it_url == it_plat->end() || !it_url->is_string() ||
                it_sha == it_plat->end() || !it_sha->is_string() ||
                it_sz == it_plat->end() || !it_sz->is_number_integer()) {
                out_error = "Platform artifact missing required fields.";
                return false;
            }

            UpdateArtifactInfo art{};
            art.filename = it_fn->get<std::string>();
            art.url = it_url->get<std::string>();
            const std::string raw_sha = it_sha->get<std::string>();
            const int64_t raw_sz = it_sz->get<int64_t>();

            if (!is_safe_artifact_filename(art.filename)) {
                out_error = "Artifact filename failed safety check.";
                return false;
            }
            if (!is_safe_update_url(art.url, allow_local_http)) {
                out_error = "Artifact URL failed HTTPS safety check.";
                return false;
            }
            if (raw_sz <= 0 || static_cast<uint64_t>(raw_sz) > kMaxUpdateArtifactBytes) {
                out_error = "Artifact size_bytes out of allowed range.";
                return false;
            }
            net::Bytes32 sha_bytes{};
            if (raw_sha.size() != 64u || !net::from_hex(raw_sha, sha_bytes.data(), sha_bytes.size())) {
                out_error = "Artifact sha256 is not a valid 64-character hex digest.";
                return false;
            }
            art.sha256_hex = net::lowercase_ascii(raw_sha);
            art.size_bytes = static_cast<uint64_t>(raw_sz);

            out.has_platform_artifact = true;
            out.artifact = std::move(art);
        }
    }

    return true;
}

bool is_update_available(
    std::string_view current_ver,
    const UpdateManifestInfo& manifest) noexcept {
    SemVer cur{};
    if (!parse_semver(current_ver, cur)) {
        return false;
    }
    return compare_semver(manifest.version, cur) > 0;
}

bool sha256_file(const std::string& path, net::Bytes32& out_digest) {
    out_digest.fill(0u);
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) {
        return false;
    }
    net::Sha256Hasher hasher{};
    std::array<uint8_t, 65536> buf{};
    while (ifs.good()) {
        ifs.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
        const std::streamsize got = ifs.gcount();
        if (got > 0) {
            hasher.update(buf.data(), static_cast<std::size_t>(got));
        }
    }
    if (ifs.bad()) {
        return false;
    }
    out_digest = hasher.finalize();
    return true;
}

bool verify_file_sha256(const std::string& path, std::string_view expected_hex) {
    net::Bytes32 expected{};
    if (expected_hex.size() != 64u || !net::from_hex(expected_hex, expected.data(), expected.size())) {
        return false;
    }
    net::Bytes32 actual{};
    if (!sha256_file(path, actual)) {
        return false;
    }
    return net::ct_equal_32(expected, actual);
}

bool verify_executable_magic(const std::string& path, std::string_view platform_key) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) {
        return false;
    }
    uint8_t hdr[4]{0u, 0u, 0u, 0u};
    ifs.read(reinterpret_cast<char*>(hdr), sizeof(hdr));
    const std::streamsize got = ifs.gcount();
    if (platform_key == "windows-x64") {
        return got >= 2 && hdr[0] == static_cast<uint8_t>('M') && hdr[1] == static_cast<uint8_t>('Z');
    }
    if (platform_key == "linux-x64") {
        return got >= 4 &&
               hdr[0] == 0x7Fu &&
               hdr[1] == static_cast<uint8_t>('E') &&
               hdr[2] == static_cast<uint8_t>('L') &&
               hdr[3] == static_cast<uint8_t>('F');
    }
    return false;
}

bool is_directory_writable(std::string_view dir_path) {
    if (dir_path.empty()) {
        return false;
    }
    std::error_code ec{};
    const std::filesystem::path dir(dir_path);
    if (!std::filesystem::exists(dir, ec) || ec || !std::filesystem::is_directory(dir, ec) || ec) {
        return false;
    }
#if defined(_WIN32)
    const unsigned long pid = static_cast<unsigned long>(GetCurrentProcessId());
#elif defined(__linux__)
    const unsigned long pid = static_cast<unsigned long>(::getpid());
#else
    const unsigned long pid = 0ul;
#endif
    const std::filesystem::path probe = dir / (".edgecase_write_probe_" + std::to_string(pid) + ".tmp");
    {
        std::ofstream ofs(probe, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            return false;
        }
        ofs.put('1');
        ofs.flush();
        if (!ofs) {
            ofs.close();
            std::filesystem::remove(probe, ec);
            return false;
        }
    }
    std::filesystem::remove(probe, ec);
    return true;
}

bool updater_blocks_https_downgrade_redirects() noexcept {
#if defined(_WIN32)
    return kWinHttpRedirectPolicy == WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
#else
    return true;
#endif
}

bool should_apply_update_restart(
    bool request_update_restart,
    bool user_requested_quit,
    bool in_online_match) noexcept {
    return request_update_restart && !user_requested_quit && !in_online_match;
}

UpdateApplyMode detect_update_apply_mode(
    bool studio_enabled,
    std::string_view platform_key,
    std::string_view current_exe_path,
    std::string_view appimage_env,
    bool linux_curl_available,
    std::string* out_reason,
    bool install_dir_writable) {
    auto set_reason = [&](std::string_view r) {
        if (out_reason != nullptr) {
            *out_reason = std::string(r);
        }
    };

    if (studio_enabled) {
        set_reason("Studio build: open release page or rebuild from git.");
        return UpdateApplyMode::ManualDownloadOnly;
    }

    if (platform_key == "windows-x64") {
        if (current_exe_path.empty()) {
            set_reason("Executable path unavailable for automatic replace.");
            return UpdateApplyMode::ManualDownloadOnly;
        }
        if (!install_dir_writable) {
            set_reason("Install folder is read-only — download manually or move Edgecase to a writable folder.");
            return UpdateApplyMode::ManualDownloadOnly;
        }
        set_reason("");
        return UpdateApplyMode::SelfReplace;
    }

    if (platform_key == "linux-x64") {
        if (appimage_env.empty()) {
            set_reason("Run the packaged Linux AppImage for one-click updates.");
            return UpdateApplyMode::ManualDownloadOnly;
        }
        if (!linux_curl_available) {
            set_reason("Install curl for one-click AppImage updates, or download manually.");
            return UpdateApplyMode::ManualDownloadOnly;
        }
        if (!install_dir_writable) {
            set_reason("AppImage folder is read-only — download manually or move Edgecase to a writable folder.");
            return UpdateApplyMode::ManualDownloadOnly;
        }
        set_reason("");
        return UpdateApplyMode::SelfReplace;
    }

    set_reason("Automatic updates are not configured for this platform.");
    return UpdateApplyMode::ManualDownloadOnly;
}

std::string current_executable_path() {
#if defined(_WIN32)
    std::wstring buf(512u, L'\0');
    for (;;) {
        const DWORD n = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
        if (n == 0u) {
            return {};
        }
        if (n < buf.size() - 1u) {
            buf.resize(static_cast<std::size_t>(n));
            return wide_to_utf8(buf);
        }
        if (buf.size() >= 32768u) {
            return {};
        }
        buf.resize(buf.size() * 2u);
    }
#elif defined(__linux__)
    std::array<char, 4096> buf{};
    const ssize_t n = ::readlink("/proc/self/exe", buf.data(), buf.size() - 1u);
    if (n <= 0) {
        return {};
    }
    return std::string(buf.data(), static_cast<std::size_t>(n));
#else
    return {};
#endif
}

AutoUpdater::~AutoUpdater() {
    cancel_and_join();
}

void AutoUpdater::join_worker_if_finished_locked() {
    if (worker_.joinable() && !worker_running_.load(std::memory_order_acquire)) {
        worker_.join();
    }
}

void AutoUpdater::configure(
    std::string manifest_url,
    std::string updates_dir,
    bool studio_enabled,
    std::string current_exe_path) {
    cancel_and_join();
    std::lock_guard<std::mutex> lock(mutex_);
    manifest_url_ = std::move(manifest_url);
    updates_dir_ = std::move(updates_dir);
    studio_enabled_ = studio_enabled;
    current_exe_path_ = std::move(current_exe_path);
    appimage_path_.clear();
    bool has_curl = false;
    bool install_writable = false;
#if defined(_WIN32)
    if (!current_exe_path_.empty()) {
        install_writable = is_directory_writable(std::filesystem::path(current_exe_path_).parent_path().string());
    }
#elif defined(__linux__)
    if (const char* ai = std::getenv("APPIMAGE"); ai != nullptr && ai[0] != '\0') {
        appimage_path_ = ai;
        install_writable = is_directory_writable(std::filesystem::path(appimage_path_).parent_path().string());
    }
    has_curl = is_linux_curl_available();
#endif
    status_ = UpdateStatusSnapshot{};
    status_.apply_mode = detect_update_apply_mode(
        studio_enabled_,
        current_platform_key(),
        current_exe_path_,
        appimage_path_,
        has_curl,
        &status_.apply_mode_reason,
        install_writable);
    configured_ = true;
}

void AutoUpdater::start_check(bool manual_request) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!configured_ || manifest_url_.empty()) {
        return;
    }
    join_worker_if_finished_locked();
    if (worker_running_.load(std::memory_order_acquire) ||
        status_.phase == UpdaterPhase::ReadyToRestart) {
        return;
    }
    if (!is_safe_update_url(manifest_url_, false)) {
        if (manual_request) {
            status_.phase = UpdaterPhase::Error;
            status_.manual_check = true;
            status_.error_message = "Configured update manifest URL must use HTTPS.";
        }
        return;
    }

    cancel_.store(false, std::memory_order_release);
    worker_running_.store(true, std::memory_order_release);
    status_.phase = UpdaterPhase::Checking;
    status_.manual_check = manual_request;
    status_.error_message.clear();
    const std::string url_copy = manifest_url_;
    worker_ = std::thread(&AutoUpdater::run_check_worker, this, url_copy, manual_request);
}

void AutoUpdater::start_download_and_stage() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!configured_) {
        return;
    }
    join_worker_if_finished_locked();
    if (worker_running_.load(std::memory_order_acquire)) {
        return;
    }
    if (status_.phase != UpdaterPhase::UpdateAvailable ||
        status_.apply_mode != UpdateApplyMode::SelfReplace ||
        !status_.manifest.has_platform_artifact) {
        return;
    }

    cancel_.store(false, std::memory_order_release);
    worker_running_.store(true, std::memory_order_release);
    status_.phase = UpdaterPhase::Downloading;
    status_.manual_check = true;
    status_.bytes_downloaded = 0u;
    status_.bytes_total = status_.manifest.artifact.size_bytes;
    status_.error_message.clear();
    const UpdateManifestInfo target = status_.manifest;
    worker_ = std::thread(&AutoUpdater::run_download_worker, this, target);
}

void AutoUpdater::run_check_worker(std::string url, bool manual_request) {
    std::string body;
    std::string err;
    bool fetched = false;

#if defined(_WIN32)
    body.reserve(4096u);
    fetched = winhttp_fetch(
        url,
        kMaxUpdateManifestBytes,
        cancel_,
        WinHttpAbortSlots{&abort_mutex_, &active_http_session_, &active_http_request_},
        [&](const uint8_t* data, std::size_t len, uint64_t) -> bool {
            body.append(reinterpret_cast<const char*>(data), len);
            return true;
        },
        err);
#elif defined(__linux__)
    std::string updates_dir_local;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        updates_dir_local = updates_dir_;
    }
    if (!is_linux_curl_available()) {
        err = "curl is not installed (cannot fetch update manifest automatically).";
        fetched = false;
    } else {
        std::error_code dir_ec{};
        std::filesystem::create_directories(updates_dir_local, dir_ec);
        const std::string tmp_manifest = (std::filesystem::path(updates_dir_local) / "manifest.json.part").string();
        if (linux_curl_download(url, tmp_manifest, kMaxUpdateManifestBytes, 20, cancel_, nullptr, err)) {
            std::ifstream ifs(tmp_manifest, std::ios::binary);
            if (ifs.is_open()) {
                body.assign((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
                fetched = true;
            } else {
                err = "Failed to read downloaded manifest.";
            }
        }
        std::error_code rm_ec{};
        std::filesystem::remove(tmp_manifest, rm_ec);
    }
#else
    (void)url;
    err = "Update checks are not supported on this platform.";
#endif

    std::lock_guard<std::mutex> lock(mutex_);
    if (cancel_.load(std::memory_order_acquire)) {
        status_.phase = UpdaterPhase::Idle;
    } else if (!fetched) {
        if (manual_request) {
            status_.phase = UpdaterPhase::Error;
            status_.error_message = err.empty() ? "Failed to check for updates." : err;
        } else {
            // Silent background failure on startup (e.g., offline LAN play)
            status_.phase = UpdaterPhase::Idle;
        }
    } else {
        UpdateManifestInfo parsed{};
        std::string parse_err{};
        if (!parse_update_manifest(body, current_platform_key(), parsed, parse_err, false)) {
            if (manual_request) {
                status_.phase = UpdaterPhase::Error;
                status_.error_message = parse_err;
            } else {
                status_.phase = UpdaterPhase::Idle;
            }
        } else {
            status_.manifest = std::move(parsed);
            status_.checked_once = true;
            if (is_update_available(current_app_version(), status_.manifest)) {
                status_.phase = UpdaterPhase::UpdateAvailable;
            } else {
                status_.phase = UpdaterPhase::UpToDate;
            }
        }
    }
    worker_running_.store(false, std::memory_order_release);
}

void AutoUpdater::run_download_worker(UpdateManifestInfo target_manifest) {
    auto fail = [&](std::string msg) {
        std::lock_guard<std::mutex> lock(mutex_);
        status_.phase = cancel_.load(std::memory_order_acquire) ? UpdaterPhase::UpdateAvailable : UpdaterPhase::Error;
        status_.error_message = std::move(msg);
        worker_running_.store(false, std::memory_order_release);
    };

    const UpdateArtifactInfo& art = target_manifest.artifact;
    std::string updates_dir_local;
    std::string appimage_local;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        updates_dir_local = updates_dir_;
        appimage_local = appimage_path_;
    }

    std::error_code dir_ec{};
    std::filesystem::create_directories(updates_dir_local, dir_ec);
    if (dir_ec) {
        fail("Failed to create updates folder.");
        return;
    }

#if defined(_WIN32)
    const std::filesystem::path part_path = std::filesystem::path(updates_dir_local) / (art.filename + ".part");
    std::error_code rm_ec{};
    std::filesystem::remove(part_path, rm_ec);

    std::string dl_err{};
    {
        std::ofstream ofs(part_path, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            fail("Failed to open temporary update file.");
            return;
        }
        const bool ok = winhttp_fetch(
            art.url,
            kMaxUpdateArtifactBytes,
            cancel_,
            WinHttpAbortSlots{&abort_mutex_, &active_http_session_, &active_http_request_},
            [&](const uint8_t* data, std::size_t len, uint64_t total) -> bool {
                ofs.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(len));
                if (!ofs) {
                    return false;
                }
                std::lock_guard<std::mutex> lock(mutex_);
                status_.bytes_downloaded = total;
                return true;
            },
            dl_err);
        ofs.flush();
        ofs.close();
        if (!ok) {
            std::filesystem::remove(part_path, rm_ec);
            fail(dl_err.empty() ? "Download failed." : dl_err);
            return;
        }
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        status_.phase = UpdaterPhase::Verifying;
    }

    std::error_code sz_ec{};
    const uint64_t actual_sz = std::filesystem::file_size(part_path, sz_ec);
    if (sz_ec || actual_sz != art.size_bytes) {
        std::filesystem::remove(part_path, rm_ec);
        fail("Downloaded file size does not match release manifest.");
        return;
    }
    if (!verify_file_sha256(part_path.string(), art.sha256_hex)) {
        std::filesystem::remove(part_path, rm_ec);
        fail("SHA-256 verification failed — aborted update for safety.");
        return;
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        status_.phase = UpdaterPhase::Staging;
    }

    const std::filesystem::path stage_dir =
        std::filesystem::path(updates_dir_local) / ("stage-" + target_manifest.version_str);
    std::filesystem::remove_all(stage_dir, rm_ec);
    std::filesystem::create_directories(stage_dir, dir_ec);
    if (dir_ec) {
        std::filesystem::remove(part_path, rm_ec);
        fail("Failed to create staging directory.");
        return;
    }

    std::string tar_err{};
    if (!win_extract_zip_with_tar(part_path.string(), stage_dir.string(), cancel_, tar_err)) {
        std::filesystem::remove(part_path, rm_ec);
        std::filesystem::remove_all(stage_dir, rm_ec);
        fail(tar_err);
        return;
    }
    std::filesystem::remove(part_path, rm_ec);

    const std::string staged_exe = find_staged_windows_exe(stage_dir.string());
    if (staged_exe.empty() || !verify_executable_magic(staged_exe, "windows-x64")) {
        std::filesystem::remove_all(stage_dir, rm_ec);
        fail("Extracted archive did not contain a valid edgecase_app.exe.");
        return;
    }

    const std::filesystem::path script_path = std::filesystem::path(updates_dir_local) / "apply_update.ps1";
    if (!write_windows_apply_script(script_path.string())) {
        fail("Failed to write update helper script.");
        return;
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        staged_source_exe_ = staged_exe;
        staged_script_path_ = script_path.string();
        status_.phase = UpdaterPhase::ReadyToRestart;
        worker_running_.store(false, std::memory_order_release);
    }

#elif defined(__linux__)
    if (appimage_local.empty()) {
        fail("AppImage path not detected.");
        return;
    }
    const std::filesystem::path target_ai(appimage_local);
    const std::filesystem::path new_path = target_ai.string() + ".new";
    std::error_code rm_ec{};
    std::filesystem::remove(new_path, rm_ec);

    std::string dl_err{};
    const bool ok = linux_curl_download(
        art.url,
        new_path.string(),
        kMaxUpdateArtifactBytes,
        180,
        cancel_,
        [&](uint64_t bytes) {
            std::lock_guard<std::mutex> lock(mutex_);
            status_.bytes_downloaded = bytes;
        },
        dl_err);
    if (!ok) {
        std::filesystem::remove(new_path, rm_ec);
        fail(dl_err.empty() ? "Download failed." : dl_err);
        return;
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        status_.phase = UpdaterPhase::Verifying;
    }

    std::error_code sz_ec{};
    const uint64_t actual_sz = std::filesystem::file_size(new_path, sz_ec);
    if (sz_ec || actual_sz != art.size_bytes) {
        std::filesystem::remove(new_path, rm_ec);
        fail("Downloaded AppImage size does not match release manifest.");
        return;
    }
    if (!verify_file_sha256(new_path.string(), art.sha256_hex)) {
        std::filesystem::remove(new_path, rm_ec);
        fail("SHA-256 verification failed — aborted AppImage update for safety.");
        return;
    }
    if (!verify_executable_magic(new_path.string(), "linux-x64")) {
        std::filesystem::remove(new_path, rm_ec);
        fail("Downloaded AppImage failed ELF executable header check.");
        return;
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        status_.phase = UpdaterPhase::Staging;
    }

    if (::chmod(new_path.c_str(), 0755) != 0) {
        std::filesystem::remove(new_path, rm_ec);
        fail("Failed to mark downloaded AppImage executable.");
        return;
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        staged_linux_new_path_ = new_path.string();
        status_.phase = UpdaterPhase::ReadyToRestart;
        worker_running_.store(false, std::memory_order_release);
    }
#else
    (void)art;
    fail("Self-update is not supported on this platform.");
#endif
}

bool AutoUpdater::launch_staged_update_and_prepare_restart(std::string& out_error) {
    out_error.clear();
    std::lock_guard<std::mutex> lock(mutex_);
    if (status_.phase != UpdaterPhase::ReadyToRestart) {
        out_error = "No staged update ready to apply.";
        return false;
    }

#if defined(_WIN32)
    if (staged_source_exe_.empty() || staged_script_path_.empty() || current_exe_path_.empty()) {
        out_error = "Incomplete Windows staged update paths.";
        return false;
    }
    const std::wstring ps_exe = get_system32_tool(L"WindowsPowerShell\\v1.0\\powershell.exe");
    const DWORD pid = GetCurrentProcessId();
    std::wstring cmd = quote_win_arg(ps_exe);
    cmd += L" -NoProfile -NonInteractive -ExecutionPolicy Bypass -WindowStyle Hidden -File ";
    cmd += quote_win_arg(utf8_to_wide(staged_script_path_));
    cmd += L" -ParentPid ";
    cmd += std::to_wstring(pid);
    cmd += L" -SourceExe ";
    cmd += quote_win_arg(utf8_to_wide(staged_source_exe_));
    cmd += L" -TargetExe ";
    cmd += quote_win_arg(utf8_to_wide(current_exe_path_));

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::vector<wchar_t> cmd_mut(cmd.begin(), cmd.end());
    cmd_mut.push_back(L'\0');

    if (!CreateProcessW(
            ps_exe.c_str(),
            cmd_mut.data(),
            nullptr,
            nullptr,
            FALSE,
            CREATE_NO_WINDOW,
            nullptr,
            nullptr,
            &si,
            &pi)) {
        out_error = "Failed to spawn Windows update apply helper.";
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
#elif defined(__linux__)
    if (staged_linux_new_path_.empty() || appimage_path_.empty()) {
        out_error = "Incomplete Linux staged AppImage paths.";
        return false;
    }
    if (::rename(staged_linux_new_path_.c_str(), appimage_path_.c_str()) != 0) {
        out_error = "Failed to atomically replace AppImage file (check write permissions).";
        return false;
    }
    pending_linux_exec_path_ = appimage_path_;
    return true;
#else
    out_error = "Self-update is not supported on this platform.";
    return false;
#endif
}

std::string AutoUpdater::pending_linux_exec_path() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return pending_linux_exec_path_;
}

UpdateStatusSnapshot AutoUpdater::snapshot() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return status_;
}

void AutoUpdater::cancel_and_join() {
    cancel_.store(true, std::memory_order_release);
#if defined(_WIN32)
    {
        HINTERNET req_to_close = nullptr;
        HINTERNET ses_to_close = nullptr;
        {
            std::lock_guard<std::mutex> lk(abort_mutex_);
            req_to_close = static_cast<HINTERNET>(active_http_request_);
            active_http_request_ = nullptr;
            ses_to_close = static_cast<HINTERNET>(active_http_session_);
            active_http_session_ = nullptr;
        }
        if (req_to_close != nullptr) {
            WinHttpCloseHandle(req_to_close);
        }
        if (ses_to_close != nullptr) {
            WinHttpCloseHandle(ses_to_close);
        }
    }
#endif
    if (worker_.joinable()) {
        worker_.join();
    }
    worker_running_.store(false, std::memory_order_release);
}

}  // namespace edgecase::app

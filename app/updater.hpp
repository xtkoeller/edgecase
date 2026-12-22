#pragma once

#include "app/version.hpp"
#include "net/crypto.hpp"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>

namespace edgecase::app {

inline constexpr uint64_t kMaxUpdateManifestBytes = 256ull * 1024ull;
inline constexpr uint64_t kMaxUpdateArtifactBytes = 256ull * 1024ull * 1024ull;

struct UpdateArtifactInfo {
    std::string filename{};
    std::string url{};
    std::string sha256_hex{};
    uint64_t size_bytes{0u};
};

struct UpdateManifestInfo {
    std::string version_str{};
    SemVer version{};
    uint8_t protocol_version{0u};
    std::string release_url{};
    std::string notes{};
    bool has_platform_artifact{false};
    UpdateArtifactInfo artifact{};
};

enum class UpdateApplyMode : uint8_t {
    SelfReplace = 0,
    ManualDownloadOnly = 1,
};

enum class UpdaterPhase : uint8_t {
    Idle = 0,
    Checking = 1,
    UpToDate = 2,
    UpdateAvailable = 3,
    Downloading = 4,
    Verifying = 5,
    Staging = 6,
    ReadyToRestart = 7,
    Error = 8,
};

struct UpdateStatusSnapshot {
    UpdaterPhase phase{UpdaterPhase::Idle};
    UpdateApplyMode apply_mode{UpdateApplyMode::ManualDownloadOnly};
    std::string apply_mode_reason{};
    UpdateManifestInfo manifest{};
    uint64_t bytes_downloaded{0u};
    uint64_t bytes_total{0u};
    std::string error_message{};
    bool checked_once{false};
    bool manual_check{false};
};

[[nodiscard]] bool is_safe_update_url(
    std::string_view url,
    bool allow_local_http = false) noexcept;

[[nodiscard]] bool is_safe_artifact_filename(std::string_view filename) noexcept;

[[nodiscard]] bool parse_update_manifest(
    std::string_view json_text,
    std::string_view platform_key,
    UpdateManifestInfo& out,
    std::string& out_error,
    bool allow_local_http = false);

[[nodiscard]] bool is_update_available(
    std::string_view current_ver,
    const UpdateManifestInfo& manifest) noexcept;

[[nodiscard]] bool sha256_file(const std::string& path, net::Bytes32& out_digest);

[[nodiscard]] bool verify_file_sha256(
    const std::string& path,
    std::string_view expected_hex);

[[nodiscard]] bool verify_executable_magic(
    const std::string& path,
    std::string_view platform_key);

[[nodiscard]] bool is_directory_writable(std::string_view dir_path);

[[nodiscard]] bool updater_blocks_https_downgrade_redirects() noexcept;

[[nodiscard]] bool should_apply_update_restart(
    bool request_update_restart,
    bool user_requested_quit,
    bool in_online_match) noexcept;

[[nodiscard]] UpdateApplyMode detect_update_apply_mode(
    bool studio_enabled,
    std::string_view platform_key,
    std::string_view current_exe_path,
    std::string_view appimage_env,
    bool linux_curl_available,
    std::string* out_reason = nullptr,
    bool install_dir_writable = true);

[[nodiscard]] std::string current_executable_path();

class AutoUpdater {
public:
    AutoUpdater() = default;
    ~AutoUpdater();

    AutoUpdater(const AutoUpdater&) = delete;
    AutoUpdater& operator=(const AutoUpdater&) = delete;
    AutoUpdater(AutoUpdater&&) = delete;
    AutoUpdater& operator=(AutoUpdater&&) = delete;

    void configure(
        std::string manifest_url,
        std::string updates_dir,
        bool studio_enabled,
        std::string current_exe_path);

    void start_check(bool manual_request = false);
    void start_download_and_stage();

    [[nodiscard]] bool launch_staged_update_and_prepare_restart(std::string& out_error);
    [[nodiscard]] std::string pending_linux_exec_path() const;

    [[nodiscard]] UpdateStatusSnapshot snapshot() const;
    void cancel_and_join();

private:
    void join_worker_if_finished_locked();
    void run_check_worker(std::string url, bool manual_request);
    void run_download_worker(UpdateManifestInfo target_manifest);

    mutable std::mutex mutex_{};
#if defined(_WIN32)
    mutable std::mutex abort_mutex_{};
    void* active_http_session_{nullptr};
    void* active_http_request_{nullptr};
#endif
    std::thread worker_{};
    std::atomic<bool> cancel_{false};
    std::atomic<bool> worker_running_{false};

    std::string manifest_url_{};
    std::string updates_dir_{};
    std::string current_exe_path_{};
    std::string appimage_path_{};
    bool studio_enabled_{true};
    bool configured_{false};

    // Staged update metadata populated once phase reaches ReadyToRestart
    std::string staged_source_exe_{};
    std::string staged_script_path_{};
    std::string staged_linux_new_path_{};
    std::string pending_linux_exec_path_{};

    UpdateStatusSnapshot status_{};
};

}  // namespace edgecase::app

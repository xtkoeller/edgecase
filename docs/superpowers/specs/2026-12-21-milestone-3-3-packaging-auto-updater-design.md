# Edgecase Milestone 3.3 — Windows & Native Linux Packaging, GitHub Actions CI & In-Client Auto-Updater Design

**Date:** 2026-12-21  
**Phase / Milestone:** Phase 3 — Milestone 3.3 (Shipping & Auto-Updating)  
**Base Branch:** `main` (`0616db0`)  
**Approach Selected:** Approach 1 — Public GitHub Releases CI (`xtkoeller/edgecase`) + Native Windows `.zip` & Linux `AppImage` + Verified In-Client Self-Updater  

---

## 1. Intent & Why

Make shipping and updating Edgecase effortless for the developer, their brother (primarily on Linux), and their friends (on Windows):
1. **Zero-Friction Installs on Both OSes:**
   - **Windows friends** unzip one self-contained `Edgecase-<ver>-windows-x64.zip` (Player Client only — `EDGECASE_BUILD_STUDIO=OFF`, statically linked MSVC runtime so zero redistributable DLLs are required) and double-click `edgecase_app.exe`.
   - **Linux brother** downloads one native `Edgecase-<ver>-linux-x64.AppImage` (compiled on `ubuntu-22.04` / `glibc 2.35` so it runs natively across Ubuntu 22.04+, 24.04+, Mint, Pop!_OS, Fedora, Arch, Debian 12+, and SteamOS with zero Wine/Proton and zero manual library installs), marks it executable once, and runs it.
2. **One-Click Verified Updates:**
   - Whenever the developer pushes a git tag (e.g., `v0.3.1`), GitHub Actions automatically builds Windows `.zip`, Linux `.AppImage`, headless Linux `edgecase_server`, `SHA256SUMS.txt`, and `manifest.json` and publishes a GitHub Release.
   - Players' clients check `manifest.json` asynchronously in the background on startup, show a clean Obsidian/Amber **"Update Available"** banner in the Battle.net overlay with release notes, download the platform package over HTTPS, cryptographically verify its `SHA-256` hash using Edgecase's built-in `net::Sha256Hasher`, safely swap the binary/AppImage, and relaunch — **without ever wiping controls, server address, or saved login tokens**.
3. **Zero New External C++ Dependencies & Zero `sim/` Edits:**
   - `sim/` stays 100% untouched (`HYGIENE_CLEAN`).
   - All updater HTTP, crypto, staging, and config-path logic uses pure C++20 + native OS primitives (`WinHTTP` on Windows, `fork`/`execvp` `curl` on Linux, `SDL_GetPrefPath` / `SDL_OpenURL`, and existing `nlohmann/json` + `net/crypto`).

---

## 2. Goals, Non-Goals & Anti-Goals

### Goals
- **Single-Source Versioning & Release Config (`CMakeLists.txt`, `app/version.hpp`):**
  - `project(edgecase VERSION 0.3.0 LANGUAGES CXX)` with CMake cache overrides `EDGECASE_APP_VERSION`, `EDGECASE_UPDATE_MANIFEST_URL` (default `https://github.com/xtkoeller/edgecase/releases/latest/download/manifest.json`), `EDGECASE_DEFAULT_SERVER`, and `EDGECASE_STATIC_MSVC_RUNTIME` (`OFF` for fast local dev, `ON` for Windows release zips).
  - CLI flags: `--version` (prints version/platform and exits `0` without opening a window), `--update-manifest-url <url>` (overrides manifest URL at runtime), and `--no-update-check` (disables automatic startup check).
- **Persistent Per-User Config Paths (`app/user_paths.hpp/.cpp`):**
  - Store `edgecase_controls.json`, `edgecase_online.json`, and `imgui.ini` in the OS per-user app data folder (`SDL_GetPrefPath("Edgecase", "Edgecase")`, falling back to CWD only if `SDL_GetPrefPath` returns `nullptr`).
  - Automatic non-destructive one-time migration from legacy CWD config files so existing local dev/player settings carry over seamlessly and future binary/AppImage updates never lose controls or login tokens.
  - Add `edgecase_online.json` to `.gitignore`.
- **Streaming SHA-256 (`net/crypto.hpp/.cpp`):**
  - Add `net::Sha256Hasher` (`update(const uint8_t*, size_t)` + `finalize()`) backing both existing `net::sha256(...)` and chunked file verification (`verify_file_sha256`) so multi-megabyte archives verify using 64 KB constant RAM.
- **Strict Manifest Validation & Safe Self-Updater (`app/updater.hpp/.cpp`):**
  - Pure-C++ testable SemVer comparison, JSON manifest parser/validator, HTTPS-only URL sanitizer, filename traversal guard, SHA-256 verifier, and Windows/Linux staging logic.
  - Non-blocking background worker thread (`AutoUpdater`) with clean cancellation on app exit.
  - **Windows Player Client:** WinHTTP download → SHA-256 verify → extract via `System32\tar.exe` (`CreateProcessW`, no shell) → verify `edgecase_app.exe` PE magic (`MZ`) → launch detached PowerShell helper script (`-NoProfile -ExecutionPolicy Bypass -File ...`) to wait for PID exit, back up `.exe` to `.exe.old`, swap in staged `edgecase_app.exe` (with automatic rollback on copy failure), and relaunch. Stale `.old` file is cleaned up on next startup.
  - **Linux AppImage Player Client:** `fork`/`execvp` `curl` (strict argv, `--proto =https`, no shell) directly into `<appimage_dir>/<appimage_name>.new` → SHA-256 verify → ELF magic (`\x7FELF`) verify + `chmod(0755)` → atomic `rename(2)` over `$APPIMAGE` → clean shutdown → `execv` relaunch.
  - **Safe Fallbacks:** Studio builds (`EDGECASE_ENABLE_STUDIO=1`), non-AppImage loose Linux binaries (`$APPIMAGE` unset), missing Linux `curl`, or read-only install folders still check for updates and show **"Download Release"** (`SDL_OpenURL`) instead of attempting destructive in-place replacement.
- **Protocol Mismatch Detection & Update Callout (`net/protocol`, `net/online_server`, `app/online_ui`):**
  - `OnlineServer::handle_packet` inspects the 8-byte header magic/version via `peek_header_any_version`; when a `MsgType::Hello` arrives with `protocol_version != kProtocolVersion`, it replies with `ErrorResp{req_id=0, code=ErrorCode::ProtocolMismatch, message="Client update required (server protocol vN)"}` stamped with the client's reported `protocol_version` byte so older clients decode the error cleanly instead of timing out silently.
  - The Battle.net overlay triggers a **"Client update required for online play"** callout whenever either `OnlineClient::last_error_code() == ErrorCode::ProtocolMismatch` OR a fetched `manifest.json` reports `manifest.protocol_version > net::kProtocolVersion`.
- **Smart Default Server Upgrade (`app/online_config`):**
  - `OnlineConfig` adds `bool custom_server_address{false}` (persisted in `edgecase_online.json`, defaulting to `false` for pre-3.3 configs). Editing the `Server` field in the UI sets `custom_server_address = true`; `--server` CLI override applies for that session without flipping `custom_server_address`.
  - On load, if `!custom_server_address` and the saved `server_address` is `"127.0.0.1:7777"` (or empty) while the new build compiles a non-loopback `EDGECASE_DEFAULT_SERVER`, `load_online_config_file` upgrades `server_address` automatically to `EDGECASE_DEFAULT_SERVER` — while preserving any user-customized server verbatim (including deliberate local-server testing).
- **In-Client Update UI (`app/online_ui.cpp`, `app/debug_ui.cpp`):**
  - Version badge (`v0.3.0`) + `"Check Updates"` button in the Battle.net overlay header (and Player Client ESC menu).
  - Obsidian/Amber update banner showing `v0.3.0 -> v0.3.1`, release notes, download progress bar, error feedback, and `"Update & Restart"` (or `"Download Release"`).
  - Applying an update is disabled during active `SessionMode::OnlineMatch`.
- **Automated Cross-Platform CI & Release Pipeline (`.github/workflows/`, `packaging/`, `docs/releasing-and-packaging.md`):**
  - `ci.yml`: Continuous build & CTest verification on both `windows-latest` and `ubuntu-22.04` (including `STUDIO=ON`, `STUDIO=OFF`, `APP=OFF`, and `sim/` hygiene).
  - `release.yml`: Triggered on `v*.*.*` tag pushes (and `workflow_dispatch`), builds Windows `.zip`, Linux `.AppImage` (using pinned `appimagetool` with SHA-256 check and `--appimage-extract-and-run`), Linux `edgecase_server` `.tar.gz`, `SHA256SUMS.txt`, and `manifest.json`, and publishes a GitHub Release.
  - `packaging/windows/package_win64.ps1`, `packaging/linux/build_appimage.sh`, `packaging/generate_manifest.py`, desktop entry + crisp geometric SVG/PNG icon, and `docs/releasing-and-packaging.md` covering first-time GitHub push for `xtkoeller`, release tagging, and Linux AppImage setup.

### Non-Goals
- Authenticode / EV Windows code-signing certificates (paid certificates; docs note the one-time Windows SmartScreen *"More info -> Run anyway"* step for unsigned indie zips).
- macOS `.dmg` notarization or Flatpak/Snap store submission (Windows + native Linux AppImage cover the group cleanly; macOS can be added to the same matrix later).
- Delta binary patching (`bsdiff`/zsync) — full compressed client archives are ~4–7 MB and download in ~1 second.
- Automatic server self-updating on Fly.io / Oracle (server continues deploying via `deploy/Dockerfile` or the released `edgecase_server` tarball).

### Anti-Goals
- Running any network check, touching `%APPDATA%`/`~/.local/share`, or writing `imgui.ini` when `--smoke-test-frames > 0` (must remain 100% deterministic, offline, and bit-exact `chk=0x982B3902D5DF46CE`).
- Allowing a Studio developer build (`EDGECASE_ENABLE_STUDIO=1`) to overwrite itself with a Player Client release binary.
- Passing untrusted manifest strings (URLs, filenames, versions, notes) through `cmd.exe`, `/bin/sh`, or `system()`.
- Replacing an executable before `SHA-256` and executable-header (`MZ` / `\x7FELF`) verification succeed.
- Modifying anything under `sim/`.

---

## 3. Architectural Approaches Considered

1. **Approach 1 — Public GitHub Releases CI + Native Windows `.zip` & Linux `AppImage` + In-Client Verified Self-Updater *(Selected)*:**
   - Free unlimited GitHub Actions builds for Windows and Linux on `xtkoeller/edgecase` (repo is only ~2.1 MB tracked / ~1.3 MB `.git`), single-file native Linux AppImage (`glibc 2.35`), static-CRT Windows `.zip`, pure OS HTTPS (`WinHTTP` / `execvp curl`) + built-in `net::Sha256Hasher` + safe atomic swap & relaunch.
   - *Trade-off:* Unsigned Windows builds trigger one-time SmartScreen click-through; private-source usage would require pointing `EDGECASE_UPDATE_MANIFEST_URL` at a separate public releases-only repo or static host (supported out of the box).
2. **Approach 2 — GitHub Releases CI + Notify-Only ("Download Update" Browser Link):**
   - *Rejected:* Simpler, but forces every friend to manually download, unzip, or replace their binary every time balance or features ship.
3. **Approach 3 — Standalone Patcher / Launcher Executable:**
   - *Rejected:* Doubles binaries to build, ship, and update across Windows and Linux for a small friend group.

---

## 4. Technical Architecture

### 4.1 Versioning & SemVer (`app/version.hpp`, `CMakeLists.txt`)
- `CMakeLists.txt`:
  - `project(edgecase VERSION 0.3.0 LANGUAGES CXX)`
  - `set(EDGECASE_APP_VERSION "${PROJECT_VERSION}" CACHE STRING "Semantic version string (major.minor.patch)")`
  - `set(EDGECASE_UPDATE_MANIFEST_URL "https://github.com/xtkoeller/edgecase/releases/latest/download/manifest.json" CACHE STRING "Default HTTPS release manifest URL")`
  - `option(EDGECASE_STATIC_MSVC_RUNTIME "Statically link MSVC runtime (/MT) for portable Windows release zips" OFF)` — when `MSVC` and `EDGECASE_STATIC_MSVC_RUNTIME` is `ON`, sets `CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"` BEFORE `FetchContent_MakeAvailable` so SDL3, ImGui, and Edgecase all link consistently against `/MT`.
  - Compile definitions on `edgecase_app_core`:
    - `EDGECASE_APP_VERSION="${EDGECASE_APP_VERSION}"`
    - `EDGECASE_UPDATE_MANIFEST_URL="${EDGECASE_UPDATE_MANIFEST_URL}"`
- `app/version.hpp`:
  - `struct SemVer { uint32_t major{0u}; uint32_t minor{0u}; uint32_t patch{0u}; };`
  - `[[nodiscard]] bool parse_semver(std::string_view text, SemVer& out) noexcept;` — accepts optional leading `'v'`/`'V'`, requires exactly 3 base-10 non-negative components (`major.minor.patch`), rejects trailing junk, empty components, or uint32 overflow.
  - `[[nodiscard]] int compare_semver(const SemVer& a, const SemVer& b) noexcept;` — returns `-1`, `0`, or `+1`.
  - `[[nodiscard]] std::string_view current_app_version() noexcept;`
  - `[[nodiscard]] std::string_view current_platform_key() noexcept;` — `"windows-x64"` on `_WIN32`, `"linux-x64"` on `__linux__`, `"unknown"` otherwise.

### 4.2 Persistent Per-User Config Paths & Migration (`app/user_paths.hpp`, `app/user_paths.cpp`)
Lives in `edgecase_app_core`:
- `struct UserConfigPaths`:
  - `std::string config_dir;`
  - `std::string controls_json;`
  - `std::string online_json;`
  - `std::string imgui_ini;`
  - `std::string updates_dir;`
- `[[nodiscard]] UserConfigPaths build_user_config_paths(std::string_view base_dir);` — pure-C++ path builder using `std::filesystem::path` (joins `edgecase_controls.json`, `edgecase_online.json`, `imgui.ini`, `updates`).
- `[[nodiscard]] UserConfigPaths resolve_runtime_user_config_paths();` — calls `SDL_GetPrefPath("Edgecase", "Edgecase")` (freeing via `SDL_free`), falling back to `std::filesystem::current_path()` only if `SDL_GetPrefPath` fails.
- `[[nodiscard]] bool migrate_legacy_file_if_missing(const std::string& legacy_path, const std::string& target_path);` — if `target_path` does not exist and `legacy_path` exists and differs from `target_path`, ensures parent directories exist and copies `legacy_path` → `target_path` (returns `true` if migrated; never overwrites existing target; never deletes legacy source).
- `app/main.cpp` integration:
  - When `smoke_test_frames > 0`: `ImGui::GetIO().IniFilename = nullptr;` and skip all user config loading/saving, legacy migration, stale `.old` cleanup, and auto-updater startup.
  - When `smoke_test_frames == 0`: resolve `UserConfigPaths`, migrate legacy `edgecase_controls.json`, `edgecase_online.json`, and `imgui.ini` from CWD if missing in `pref_dir`, bind `ImGui::GetIO().IniFilename` to a persistent `std::string` holding `paths.imgui_ini`, and load/save controls & online config exclusively via `paths.controls_json` and `paths.online_json`.
  - Also clean up any leftover `<exe>.old` next to the running executable on Windows startup (`cleanup_stale_backup_binary()`).

### 4.3 Incremental SHA-256 & Protocol-Mismatch Handshake (`net/crypto`, `net/protocol`, `net/online_server`)
- **Streaming SHA-256 (`net/crypto.hpp/.cpp`):**
  - Add `class Sha256Hasher` inside `namespace edgecase::net`:
    - `void update(const uint8_t* data, std::size_t len) noexcept;`
    - `[[nodiscard]] Bytes32 finalize() noexcept;`
  - Refactor `net::sha256(const uint8_t* data, std::size_t len)` to use `Sha256Hasher` directly so existing crypto tests (`test_online.cpp`) verify bit-exact compatibility with zero duplication.
  - Add `[[nodiscard]] bool sha256_file(const std::string& path, net::Bytes32& out_digest);` in `app/updater.{hpp,cpp}` reading 64 KB chunks via `std::ifstream(..., std::ios::binary)`.
- **Active `ProtocolMismatch` Handshake (`net/protocol.hpp/.cpp`, `net/online_server.cpp`):**
  - Add `[[nodiscard]] bool peek_header_any_version(const uint8_t* data, std::size_t len, uint8_t& out_version, MsgType& out_type) noexcept;` (validates `len >= kHeaderBytes` and `magic == "EDGC"` without requiring `version == kProtocolVersion`).
  - Add optional `uint8_t header_version = kProtocolVersion` parameter to `encode_error_resp(...)` (defaulting to `kProtocolVersion` so all existing callers stay unchanged).
  - In `OnlineServer::handle_packet(...)`: when `peek_header(...)` fails, call `peek_header_any_version(...)`; if `ver != kProtocolVersion` AND `type == MsgType::Hello` (scoped strictly to `Hello` to avoid amplifying unsolicited packets), reply with `encode_error_resp(ErrorResp{0u, ErrorCode::ProtocolMismatch, "Client update required (server protocol vN)"}, ver)` so an older client decodes `ErrorCode::ProtocolMismatch` immediately instead of timing out silently.

### 4.3b Smart `EDGECASE_DEFAULT_SERVER` Upgrade (`app/online_config.hpp/.cpp`)
- Add `bool custom_server_address{false};` to `OnlineConfig` (serialized as `"custom_server_address"` in `edgecase_online.json`; missing field in older configs reads as `false`).
- Only explicit UI edits to the `Server` field in `app/online_ui.cpp` set `custom_server_address = true` (session-only `--server` CLI overrides do not overwrite it).
- Add a pure-C++ testable helper `apply_default_server_migration(OnlineConfig& cfg, std::string_view build_default_server)` invoked by `load_online_config_file`: if `!cfg.custom_server_address` and `(cfg.server_address.empty() || cfg.server_address == "127.0.0.1:7777")` and `!build_default_server.empty()` and `build_default_server != "127.0.0.1:7777"`, update `cfg.server_address = build_default_server`. Also add a compact `"Default"` reset button next to the Server input when `custom_server_address` is `true` and `build_default_server` differs.

### 4.4 Manifest Schema, Validation & Self-Updater (`app/updater.hpp`, `app/updater.cpp`)
Lives in `edgecase_app_core` (links `winhttp` on `WIN32`; zero extra libs on Linux):

#### Manifest Schema (`manifest.json`, v1)
```json
{
  "schema_version": 1,
  "version": "0.3.1",
  "protocol_version": 2,
  "release_url": "https://github.com/xtkoeller/edgecase/releases/tag/v0.3.1",
  "notes": "Fighter silhouette pass + smooth online rollback polish.",
  "artifacts": {
    "windows-x64": {
      "filename": "Edgecase-0.3.1-windows-x64.zip",
      "url": "https://github.com/xtkoeller/edgecase/releases/download/v0.3.1/Edgecase-0.3.1-windows-x64.zip",
      "sha256": "0123...cdef",
      "size_bytes": 4200000
    },
    "linux-x64": {
      "filename": "Edgecase-0.3.1-linux-x64.AppImage",
      "url": "https://github.com/xtkoeller/edgecase/releases/download/v0.3.1/Edgecase-0.3.1-linux-x64.AppImage",
      "sha256": "fedc...3210",
      "size_bytes": 4800000
    }
  }
}
```

#### Pure-C++ Data Types & Validators (Unit-Tested Offline)
- `inline constexpr uint64_t kMaxUpdateArtifactBytes = 256ull * 1024ull * 1024ull;`
- `struct UpdateArtifactInfo`: `std::string filename; std::string url; std::string sha256_hex; uint64_t size_bytes{0u};`
- `struct UpdateManifestInfo`: `std::string version_str; SemVer version{}; uint8_t protocol_version{0u}; std::string release_url; std::string notes; bool has_platform_artifact{false}; UpdateArtifactInfo artifact{};`
- `[[nodiscard]] bool is_safe_update_url(std::string_view url, bool allow_local_http = false) noexcept;`
  - Rejects empty, `> 1024` chars, whitespace, quotes, control chars (`< 0x21` or `0x7F`).
  - Requires `https://` scheme with non-empty host (when `allow_local_http == true` in tests, also accepts `http://127.0.0.1:` / `http://localhost:`).
- `[[nodiscard]] bool is_safe_artifact_filename(std::string_view filename) noexcept;`
  - Rejects empty, `> 128` chars, `/`, `\`, `..`, `:`, quotes, whitespace, or any character outside `[A-Za-z0-9._-]`.
- `[[nodiscard]] bool parse_update_manifest(std::string_view json_text, std::string_view platform_key, UpdateManifestInfo& out, std::string& out_error, bool allow_local_http = false);`
  - Parses JSON safely with `nlohmann::json::parse(..., nullptr, false)` (no uncaught exceptions).
  - Requires `schema_version == 1`, valid SemVer `version`, valid `release_url` (`is_safe_update_url`), `notes` sanitized to printable ASCII/UTF-8 (capped to 280 chars).
  - If `artifacts[platform_key]` exists, validates `is_safe_artifact_filename(filename)`, `is_safe_update_url(url)`, 64-hex `sha256` (normalized lowercase), and `0 < size_bytes <= kMaxUpdateArtifactBytes`.
- `[[nodiscard]] bool is_update_available(std::string_view current_ver, const UpdateManifestInfo& manifest) noexcept;`
  - Parses `current_ver` and returns `compare_semver(manifest.version, cur) > 0`.
- `[[nodiscard]] bool verify_file_sha256(const std::string& path, std::string_view expected_hex);`
- `[[nodiscard]] bool verify_executable_magic(const std::string& path, std::string_view platform_key);`
  - Checks `MZ` (`0x4D 0x5A`) for `"windows-x64"` and `\x7FELF` (`0x7F 0x45 0x4C 0x46`) for `"linux-x64"`.

#### Runtime Capability Detection & Self-Replacement Policy
- `enum class UpdateApplyMode : uint8_t { SelfReplace = 0, ManualDownloadOnly = 1 };`
- `[[nodiscard]] UpdateApplyMode detect_update_apply_mode(bool studio_enabled, std::string_view platform_key, std::string_view current_exe_path, std::string_view appimage_env, bool linux_curl_available, std::string* out_reason = nullptr);`
  - Pure-C++ policy function (unit-tested!):
    - If `studio_enabled` → `ManualDownloadOnly` (`"Studio build — download Player Client or rebuild from git"`).
    - If `"windows-x64"` and `!current_exe_path.empty()` → `SelfReplace`.
    - If `"linux-x64"`: requires BOTH `!appimage_env.empty()` AND `linux_curl_available` → `SelfReplace`; otherwise `ManualDownloadOnly` (`"Run the AppImage with curl installed for one-click updates"`).
    - Otherwise → `ManualDownloadOnly`.

#### Background Worker (`class AutoUpdater`)
- `enum class UpdaterPhase : uint8_t { Idle, Checking, UpToDate, UpdateAvailable, Downloading, Verifying, Staging, ReadyToRestart, Error };`
- `struct UpdateStatusSnapshot`:
  - `UpdaterPhase phase{UpdaterPhase::Idle};`
  - `UpdateApplyMode apply_mode{UpdateApplyMode::ManualDownloadOnly};`
  - `std::string apply_mode_reason{};`
  - `UpdateManifestInfo manifest{};`
  - `uint64_t bytes_downloaded{0u};`
  - `uint64_t bytes_total{0u};`
  - `std::string error_message{};`
  - `bool checked_once{false};`
- Methods:
  - `void configure(std::string manifest_url, std::string updates_dir, bool studio_enabled, std::string current_exe_path);`
  - `void start_check();` — non-blocking, ignores if already busy (`Checking`/`Downloading`/`Verifying`/`Staging`/`ReadyToRestart`).
  - `void start_download_and_stage();` — requires `UpdateAvailable` + `SelfReplace` + `manifest.has_platform_artifact`; downloads to `.part`, verifies exact size & SHA-256, prepares staged artifact:
    - **Windows:** extracts zip into `<updates_dir>/stage-<version>/` via `CreateProcessW` running `<System32>\tar.exe -xf <zip> -C <stage_dir>`, locates `edgecase_app.exe` (supporting both root-level zip and single top-level folder zip), verifies `MZ` header, writes PowerShell swap script `<updates_dir>/apply_update.ps1`, transitions to `ReadyToRestart`.
    - **Linux:** downloads directly into `<appimage_parent>/<appimage_filename>.new` (guaranteed same mount for atomic `rename`), verifies exact size, SHA-256, and `\x7FELF` magic, `chmod(0755)`, transitions to `ReadyToRestart`.
  - `[[nodiscard]] bool launch_staged_update_and_prepare_restart(std::string& out_error);` — called by `app/main.cpp` right as the app begins clean shutdown:
    - **Windows:** spawns detached `powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -WindowStyle Hidden -File <apply_update.ps1> -ParentPid <pid> -SourceExe <staged_exe> -TargetExe <current_exe>` via `CreateProcessW` (zero shell string concatenation; script waits up to 15s for `ParentPid`, moves `TargetExe` → `TargetExe.old`, copies `SourceExe` → `TargetExe`, rolls back `.old` on error, and starts `TargetExe`).
    - **Linux:** calls `::rename(staged_new_path, appimage_path)` atomically and records `pending_exec_path_ = appimage_path` so after `SDL_Quit()` completes, `app/main.cpp` invokes `execv(pending_exec_path_.c_str(), ...)`!
  - `[[nodiscard]] UpdateStatusSnapshot snapshot() const;`
  - `void cancel_and_join();` (called in destructor and shutdown).

#### Platform HTTPS Implementation Details
- **Windows (`_WIN32`):**
  - Links `winhttp` alongside `ws2_32` and `bcrypt`.
  - Uses `WinHttpOpen` (`WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY`), `WinHttpCrackUrl`, `WINHTTP_FLAG_SECURE` + `WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP`, 10s connect / 30s receive timeouts, abortable active handle on shutdown, and 64 KB read chunks updating `bytes_downloaded_` while checking `cancel_` on every chunk.
  - Enforces hard cap (`256 KB` for `manifest.json`, `kMaxUpdateArtifactBytes` for release artifacts) and HTTP `200` status code before trusting bytes.
- **Linux (`__linux__`):**
  - Checks `curl` availability once via `PATH` search (`access(..., X_OK)` — no shell).
  - Spawns `curl` via `fork()` + `execvp("curl", argv)` with fixed argv:
    - Manifest fetch: `curl -fsSL --proto =https --max-redirs 5 --connect-timeout 10 --max-time 20 --max-filesize 262144 -o <tmp_manifest> <url>`
    - Artifact download: `curl -fsSL --proto =https --max-redirs 5 --connect-timeout 10 --max-time 180 --max-filesize 268435456 -o <part_path> <url>`
  - Parent polls `waitpid(..., WNOHANG)` every 50 ms, reading `.part` file size via `std::filesystem::file_size` to drive smooth download progress bar and killing child with `SIGTERM` immediately if `cancel_` is set!

### 4.5 In-Client Update UI (`app/online_ui.cpp`, `app/debug_ui.cpp`, `app/main.cpp`)
- `LabUiState` adds:
  - `AutoUpdater updater{};`
  - `bool request_update_restart{false};`
- **Battle.net Overlay Header (`app/online_ui.cpp`):**
  - Right-aligned alongside the existing header controls: compact version pill (`v0.3.0`) + `"Check Updates"` ghost button (disabled while checking/downloading/in-match).
  - Directly beneath the header bar, whenever `snapshot.phase` is `UpdateAvailable`, `Downloading`, `Verifying`, `Staging`, `Error` (after an explicit check or download), `OnlineClient::last_error_code() == ErrorCode::ProtocolMismatch`, OR `(snapshot.checked_once && snapshot.manifest.protocol_version > net::kProtocolVersion)`:
    - Styled Amber/Orange notice card matching `app/ui_theme.hpp`:
      - Shows `Update Available: v0.3.0 -> v0.3.1` (or `Client Update Required (Protocol vN)` when protocol mismatch is detected) + sanitized `notes`.
      - If `apply_mode == SelfReplace` and `manifest.has_platform_artifact`: primary button **`Update & Restart`** (disabled during `OnlineMatch`) → triggers `start_download_and_stage()`; once `ReadyToRestart` is reached, sets `ui.request_update_restart = true` so `main.cpp` cleanly flushes configs, shuts down SDL/OpenGL, and applies/relaunches!
      - Otherwise (Studio build or manual-only Linux): primary button **`Download Release`** calling `SDL_OpenURL(manifest.release_url.c_str())` + subtle muted tooltip explaining why auto-replace is disabled.
      - During `Downloading` / `Verifying` / `Staging`: displays ImGui progress bar (`MB / MB`) + status label.
- **Player Client Menu (`app/debug_ui.cpp` under `#if !EDGECASE_ENABLE_STUDIO`):**
  - Small `"Version v0.3.0"` status line + `"Check for Updates"` button inside the ESC menu card so players see version & update status even before opening the Battle.net overlay.

### 4.6 Packaging Scripts, Assets & GitHub Actions CI
- **`packaging/generate_manifest.py`** (Python 3 stdlib only — runs in CI and locally):
  - CLI: `--version 0.3.1 --protocol-version 2 --repo xtkoeller/edgecase --notes "..." --win-zip <path> --linux-appimage <path> --out-manifest manifest.json --out-sums SHA256SUMS.txt`
  - Computes real SHA-256 and byte sizes for every provided artifact, writes deterministic `manifest.json` (schema v1) and `SHA256SUMS.txt`.
- **`packaging/windows/package_win64.ps1`**:
  - Configures & builds Release Player Client (`-DEDGECASE_BUILD_STUDIO=OFF -DEDGECASE_STATIC_MSVC_RUNTIME=ON`) and packs `dist/Edgecase-<ver>-windows-x64.zip` with `edgecase_app.exe` and `README.txt`.
- **`packaging/linux/edgecase.desktop`** & **`packaging/linux/edgecase.svg`** (crisp minimalist Obsidian + Signal Orange geometric shield/edge icon):
  - Used by `packaging/linux/build_appimage.sh` to assemble `AppDir/` (`AppRun`, `usr/bin/edgecase_app`, `edgecase.desktop`, `edgecase.svg`, `.DirIcon`), download & SHA-256-verify pinned `appimagetool-x86_64.AppImage`, and output `dist/Edgecase-<ver>-linux-x64.AppImage` using `ARCH=x86_64 ./appimagetool --appimage-extract-and-run` (FUSE-free for CI!).
  - Note: Does NOT bundle `libc`, `libm`, `libGL`, `libX11`, `libwayland-client`, or `libasound` (per AppImage standard excludelist — SDL3 dynamically loads host display/audio drivers while linking `libstdc++`/`libgcc` statically via `-static-libstdc++ -static-libgcc` on Linux release builds so the AppImage runs cleanly across distros!).
- **`.github/workflows/ci.yml`**:
  - Triggers on `push` to `main` and `pull_request`.
  - **Windows (`windows-latest`):** Builds Release Studio + `8/8` CTest, Release Player Client (`STUDIO=OFF`, `STATIC_MSVC_RUNTIME=ON`), Release Server-Only (`APP=OFF`) + `online_tests`, and checks `sim/` hygiene.
  - **Linux (`ubuntu-22.04`):** Installs SDL3/OpenGL dev headers, builds Release Studio + `8/8` CTest, Release Player Client (`STUDIO=OFF`), Release Server-Only (`APP=OFF`) + `online_tests`.
- **`.github/workflows/release.yml`**:
  - Triggers on tag push `v*.*.*` and `workflow_dispatch` (with optional `version` / `notes` inputs).
  - Builds Windows `.zip`, Linux `.AppImage`, and Linux `edgecase_server-<ver>-linux-x64.tar.gz`, generates `manifest.json` + `SHA256SUMS.txt` via `packaging/generate_manifest.py`, and creates a GitHub Release with `GITHUB_TOKEN` (`contents: write`).
  - Reads optional repository variable `vars.EDGECASE_DEFAULT_SERVER` (falling back to `127.0.0.1:7777` if unset) so shipped builds automatically point to the live cloud server!
- **`docs/releasing-and-packaging.md`**:
  - Step-by-step first-time setup to create `https://github.com/xtkoeller/edgecase` and push `main`.
  - How to optionally set the `EDGECASE_DEFAULT_SERVER` GitHub repo variable once your Fly.io / Oracle server is up.
  - How to ship an update (`git tag v0.3.1 && git push origin v0.3.1` → wait ~3 min → friends get the in-game update banner).
  - 2-step Linux AppImage quickstart for the user's brother (`chmod +x Edgecase-*.AppImage && ./Edgecase-*.AppImage`).

---

## 5. Verification Plan (What Must Pass Before Merge)

1. **Unit Tests (`tests/test_online.cpp` & `tests/test_app_helpers.cpp`):**
   - `net::Sha256Hasher` multi-chunk streaming equivalence against single-shot `net::sha256` + NIST test vectors.
   - `peek_header_any_version` + `OnlineServer` returning `ErrorCode::ProtocolMismatch` stamped with the client's header version on a version-mismatched `Hello` (and ignoring non-`Hello` version-mismatched packets).
   - `parse_semver` / `compare_semver` (valid, `v`-prefix, leading zeros, invalid/overflow edge cases).
   - `build_user_config_paths`, `migrate_legacy_file_if_missing`, and `apply_default_server_migration` (migrates unedited `127.0.0.1:7777` to a new cloud default, preserves user-customized servers including deliberate local testing, idempotent).
   - `parse_update_manifest`, `is_safe_update_url`, `is_safe_artifact_filename`, `is_update_available`, `verify_file_sha256`, `verify_executable_magic`, and `detect_update_apply_mode` (Studio vs Player Client, Windows vs Linux AppImage vs loose Linux binary vs missing curl).
   - `packaging/generate_manifest.py` executed in a local test verifying valid `manifest.json` output that parses cleanly through `parse_update_manifest` and matches `SHA256SUMS.txt`!
2. **Local Windows Release Packaging Dry-Run:**
   - Run `packaging/windows/package_win64.ps1` locally to confirm `-DEDGECASE_STATIC_MSVC_RUNTIME=ON -DEDGECASE_BUILD_STUDIO=OFF` compiles cleanly with 0 warnings, produces `Edgecase-0.3.0-windows-x64.zip`, and the extracted `edgecase_app.exe` passes `--version` AND `--smoke-test-frames 60` (`chk=0x982B3902D5DF46CE`).
3. **Full 4-Config Verification Gate + `sim/` Hygiene:**
   - Debug Studio (`STUDIO=ON`): 0 warnings, `8/8` CTest PASS, GPU smoke `chk=0x982B3902D5DF46CE rollbacks=2 desyncs=0 gl_err=0`.
   - Release Studio (`STUDIO=ON`): 0 warnings, `8/8` CTest PASS, GPU smoke bit-exact.
   - Release Player Client (`STUDIO=OFF`): 0 warnings, GPU smoke bit-exact.
   - Release Server-Only (`APP=OFF`): 0 warnings, `1/1 online_tests` PASS.
   - `sim/` hygiene: `git diff --name-only main -- sim/` empty (`HYGIENE_CLEAN`).

---

## 6. Decisions Made by Designer (For User Review)

- **Default Repo & Manifest URL:** Configured for `https://github.com/xtkoeller/edgecase` (`manifest.json` at `releases/latest/download/manifest.json`), easily overridable at build time (`-DEDGECASE_UPDATE_MANIFEST_URL=...`) or runtime (`--update-manifest-url ...`) if the repo name differs.
- **Ubuntu 22.04 CI Runner + Static `libstdc++`/`libgcc` for Linux AppImage:** Maximizes out-of-the-box compatibility across Linux distros (`glibc 2.35` baseline).
- **Static MSVC Runtime (`/MT`) for Windows Release Zips:** Prevents missing `VCRUNTIME140.dll` errors on friends' fresh Windows installs.
- **Studio Builds Notify-Only:** Studio (`EDGECASE_ENABLE_STUDIO=1`) still checks for updates and shows release notes, but opens the release page instead of overwriting the Studio executable with a Player Client binary.
- **Per-User Config Directory (`SDL_GetPrefPath`) with Non-Destructive Legacy Migration:** Guarantees updates never overwrite controls, saved server address, or session tokens.
- **Smart Default Server Upgrade (`custom_server_address` flag):** Early `127.0.0.1:7777` installs automatically migrate to the cloud `EDGECASE_DEFAULT_SERVER` once you configure it in GitHub repo variables, while any server address a player explicitly types in the UI is preserved across updates.
- **Active `ProtocolMismatch` Handshake + Manifest Protocol Check:** `OnlineServer` actively answers version-mismatched `Hello` packets with `ErrorCode::ProtocolMismatch` (encoded at the client's header version so older clients decode it cleanly), and `manifest.protocol_version > net::kProtocolVersion` also flags the update as required for online play.

---

## 7. Left to the Builder

- Exact internal helper function names, PowerShell swap script details (retry loops/logging inside `apply_update.ps1`), SVG path coordinates for `edgecase.svg`, and exact ImGui widget spacing/sizing inside the Obsidian/Amber update banner (following `docs/design-guide.md`).

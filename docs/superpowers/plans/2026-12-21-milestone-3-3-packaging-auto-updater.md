# Edgecase Milestone 3.3 — Windows & Native Linux Packaging, GitHub Actions CI & In-Client Auto-Updater Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Ship automated cross-platform Windows `.zip` and native Linux `AppImage` releases via GitHub Actions (`xtkoeller/edgecase`), persistent per-user config storage with legacy migration, active `ProtocolMismatch` detection, and a zero-dependency SHA-256-verified in-client auto-updater.

**Architecture:** Extend `edgecase_net` with streaming `Sha256Hasher` and active `ProtocolMismatch` `Hello` responses; add pure-C++ `app/version.hpp`, `app/user_paths.{hpp,cpp}`, `app/online_config.{hpp,cpp}` default-server migration, and `app/updater.{hpp,cpp}` (WinHTTP on Windows, shell-free `execvp curl` on Linux, safe staged swap & relaunch) to `edgecase_app_core`; wire the update banner and CLI flags into `app/online_ui.cpp`, `app/debug_ui.cpp`, and `app/main.cpp`; and add local + GitHub Actions CI/Release packaging pipelines under `packaging/` and `.github/workflows/`.

**Tech Stack:** C++20, CMake 3.20+, SDL3 `release-3.2.30`, OpenGL 3.3 Core, Dear ImGui `v1.91.9b`, `nlohmann/json` `v3.12.0`, Windows `WinHTTP`/`bcrypt`/`ws2_32`, Linux POSIX + `curl` + `appimagetool`, Python 3 (stdlib only for manifest generation), GitHub Actions (`windows-latest`, `ubuntu-22.04`).

**Spec:** [2026-12-21-milestone-3-3-packaging-auto-updater-design.md](file:///d:/EDGECASE/docs/superpowers/specs/2026-12-21-milestone-3-3-packaging-auto-updater-design.md)

## Global Constraints

- `sim/` MUST remain completely untouched (`git diff --name-only main -- sim/` empty, `HYGIENE_CLEAN`).
- Zero new third-party C++ dependencies (`WinHTTP` on Windows; POSIX + system `curl` via `execvp` on Linux; existing `nlohmann/json`, `SDL3`, and `net/crypto`).
- Never pass untrusted manifest fields (URLs, filenames, versions, notes) through `cmd.exe`, `/bin/sh`, or `system()`.
- All 4 CMake configurations (`Debug Studio`, `Release Studio`, `Release STUDIO=OFF`, `Release APP=OFF`) plus Windows release static-CRT build (`EDGECASE_STATIC_MSVC_RUNTIME=ON`) MUST compile with **0 warnings** under MSVC `/W4 /permissive- /utf-8` and remain GCC/Clang `-Wall -Wextra -Wpedantic` clean.
- `--smoke-test-frames 60` MUST exit `0` with bit-exact `chk=0x982B3902D5DF46CE`, `rollbacks=2`, `desyncs=0`, `gl_err=0` across Debug Studio, Release Studio, and Release Player Client without writing `imgui.ini`, touching user config folders, or initiating network requests.

## Review Focus

1. **Version-mismatched `Hello` vs non-`Hello` packets:** An older client connecting to a newer server MUST receive an immediately decodable `ErrorCode::ProtocolMismatch` stamped at the client's header version, while version-mismatched non-`Hello` UDP packets MUST be silently ignored with zero amplification (pinned in Task 1).
2. **Pre-3.3 `127.0.0.1:7777` upgrade vs intentional custom server & non-destructive config migration:** Upgrading to a build with a cloud `EDGECASE_DEFAULT_SERVER` MUST auto-migrate unedited `127.0.0.1:7777` configs while preserving manually customized servers (including deliberate local `127.0.0.1:7777`), and CWD-to-pref-dir migration MUST never overwrite existing target files (pinned in Task 2).
3. **Malicious/corrupted manifests, tampered downloads & shell-injection safety:** `parse_update_manifest` MUST reject non-HTTPS URLs, path-traversal or metacharacter filenames, malformed SemVer, oversize artifacts (`>256 MiB`), and bad SHA-256 hex; `verify_file_sha256` and `verify_executable_magic` MUST reject tampered or non-executable payloads before any swap (pinned in Task 3).
4. **Studio / loose-Linux self-overwrite protection & offline smoke-test purity:** `detect_update_apply_mode` MUST force `ManualDownloadOnly` for Studio builds (`EDGECASE_ENABLE_STUDIO=1`), non-AppImage Linux runs, and missing Linux `curl`; `--smoke-test-frames 60` MUST never touch user config dirs, `imgui.ini`, or update checks (pinned in Task 3 & Task 4).
5. **End-to-end static-CRT Windows packaging & manifest schema parity:** `packaging/windows/package_win64.ps1` (`STUDIO=OFF`, `STATIC_MSVC_RUNTIME=ON`) + `packaging/generate_manifest.py` MUST produce a zero-warning standalone zip whose extracted `edgecase_app.exe` passes `--version` & `--smoke-test-frames 60` and whose generated `manifest.json` passes `parse_update_manifest` & `SHA256SUMS.txt` verification, alongside all 4 CMake configs and `sim/` `HYGIENE_CLEAN` (pinned in Task 4).

---

### Task 1: Streaming `net::Sha256Hasher` & Active `ProtocolMismatch` Handshake (`net/`)

**Files:**
- Modify: `net/crypto.hpp`, `net/crypto.cpp`, `net/protocol.hpp`, `net/protocol.cpp`, `net/online_server.cpp`
- Test: `tests/test_online.cpp`

**Interfaces:**
- Consumes: existing `net::Bytes32`, `net::kProtocolVersion`, `net::ErrorCode::ProtocolMismatch`, `net::ErrorRespMsg`, `net::OnlineServer::handle_packet`
- Produces (`namespace edgecase::net`):
  - `class Sha256Hasher` with `Sha256Hasher() noexcept`, `void update(const uint8_t* data, std::size_t len) noexcept`, `[[nodiscard]] Bytes32 finalize() noexcept`
  - `[[nodiscard]] bool peek_header_any_version(const uint8_t* data, std::size_t len, uint8_t& out_version, MsgType& out_type) noexcept`
  - `[[nodiscard]] std::vector<uint8_t> encode_error_resp(const ErrorRespMsg& m, uint8_t header_version = kProtocolVersion)`

- [ ] **Step 1: Write failing tests in `tests/test_online.cpp`**

Add two tests (`test_sha256_hasher_streaming_equivalence` and `test_protocol_mismatch_hello_handshake`) asserting *(Review Focus #1)*:
1. `Sha256Hasher` fed empty input, 1-byte chunks, irregular prime-sized chunks (7, 63, 64, 65, 131 bytes), and a 200 KB buffer produces bit-exact identical digests to `net::sha256(...)` and the NIST empty-string SHA-256 vector (`e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855`).
2. `peek_header_any_version` accepts valid `"EDGC"` headers with version `1` or `99` and rejects wrong magic, short buffers (`< 8`), or invalid `MsgType`.
3. Sending a raw `MsgType::Hello` datagram with `data[4] = 1` (older protocol version) to `OnlineServer` produces a single reply datagram whose header version byte is `1` (matching the client's header version!), whose `MsgType` is `ErrorResp`, and whose payload decodes (after normalizing header byte for v2 decoder or reading directly) to `ErrorCode::ProtocolMismatch`.
4. Sending a non-`Hello` packet (e.g., `MsgType::Heartbeat` or `MsgType::ListRoomsReq`) with `data[4] = 1` to `OnlineServer` produces **zero** reply packets (no amplification).

- [ ] **Step 2: Build `edgecase_online_tests` to verify RED**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_online_tests -- /m`
Expected: FAIL (`Sha256Hasher` and `peek_header_any_version` not declared).

- [ ] **Step 3: Implement `Sha256Hasher`, `peek_header_any_version`, versioned `encode_error_resp`, and `OnlineServer` mismatch reply**

- `net/crypto.hpp/.cpp`: Expose `class Sha256Hasher` encapsulating the SHA-256 state (`state_[8]`, `buf_[64]`, `buf_len_`, `total_bits_`, `compress_block`), implement `update` & `finalize`, and route `net::sha256(data, len)` directly through `Sha256Hasher`.
- `net/protocol.hpp/.cpp`: Implement `peek_header_any_version` (same bounds/magic/MsgType checks as `peek_header`, returning `data[4]` in `out_version`), route `peek_header` through it, and add `uint8_t header_version = kProtocolVersion` to `encode_error_resp` (stamping `bytes[4] = header_version`).
- `net/online_server.cpp`: In `OnlineServer::handle_packet`, when `!peek_header(data, len, mt)`, call `peek_header_any_version(data, len, ver, mt)`: if `ver != kProtocolVersion && mt == MsgType::Hello`, reply with `encode_error_resp(ErrorRespMsg{0u, ErrorCode::ProtocolMismatch, "Client update required (server protocol v" + std::to_string(kProtocolVersion) + ")"}, ver)`.

- [ ] **Step 4: Build & run `online_tests` to verify GREEN**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_online_tests -- /m; if ($LASTEXITCODE -eq 0) { ctest --test-dir d:\EDGECASE\build -C Debug -R online_tests --output-on-failure }`
Expected: PASS, 0 warnings.

- [ ] **Step 5: Commit**

```powershell
git add net/crypto.hpp net/crypto.cpp net/protocol.hpp net/protocol.cpp net/online_server.cpp tests/test_online.cpp
git commit -m "feat(net): add streaming Sha256Hasher and active ProtocolMismatch Hello reply"
```

---

### Task 2: SemVer Versioning, Per-User Config Paths, Default-Server Migration & CMake Release Options

**Files:**
- Create: `app/version.hpp`, `app/user_paths.hpp`, `app/user_paths.cpp`
- Modify: `CMakeLists.txt`, `.gitignore`, `app/online_config.hpp`, `app/online_config.cpp`
- Test: `tests/test_app_helpers.cpp`

**Interfaces:**
- Consumes: `SDL_GetPrefPath` / `SDL_free` (inside `resolve_runtime_user_config_paths()`), `EDGECASE_DEFAULT_SERVER`
- Produces (`namespace edgecase::app`):
  - `struct SemVer { uint32_t major{0u}; uint32_t minor{0u}; uint32_t patch{0u}; };`
  - `[[nodiscard]] bool parse_semver(std::string_view text, SemVer& out) noexcept;`
  - `[[nodiscard]] int compare_semver(const SemVer& a, const SemVer& b) noexcept;`
  - `[[nodiscard]] std::string_view current_app_version() noexcept;`
  - `[[nodiscard]] std::string_view current_platform_key() noexcept;`
  - `struct UserConfigPaths { std::string config_dir; std::string controls_json; std::string online_json; std::string imgui_ini; std::string updates_dir; };`
  - `[[nodiscard]] UserConfigPaths build_user_config_paths(std::string_view base_dir);`
  - `[[nodiscard]] UserConfigPaths resolve_runtime_user_config_paths();`
  - `[[nodiscard]] bool migrate_legacy_file_if_missing(const std::string& legacy_path, const std::string& target_path);`
  - `void cleanup_stale_backup_binary(std::string_view current_exe_path);`
  - `OnlineConfig::custom_server_address{false}` + `void apply_default_server_migration(OnlineConfig& cfg, std::string_view build_default_server);`

- [ ] **Step 1: Write failing tests in `tests/test_app_helpers.cpp`**

Add `test_semver_user_paths_and_server_migration` verifying *(Review Focus #2)*:
1. `parse_semver` parses `"0.3.0"`, `"v1.2.15"`, `"V10.0.1"`, and rejects `""`, `"0.3"`, `"0.3.0.1"`, `"v-1.0.0"`, `"1.2.abc"`, `"99999999999.0.0"`; `compare_semver` orders major/minor/patch accurately.
2. `current_app_version()` parses cleanly via `parse_semver`, and `current_platform_key()` returns `"windows-x64"` on `_WIN32` / `"linux-x64"` on `__linux__`.
3. `build_user_config_paths` builds valid subpaths under a temp directory; `migrate_legacy_file_if_missing` copies legacy file once when target is absent (preserving legacy file), does NOT overwrite when target already exists, and returns `false` cleanly when legacy file is absent or identical to target.
4. `apply_default_server_migration`:
   - Upgrades `server_address == "127.0.0.1:7777"` with `custom_server_address == false` to `"edgecase.fly.dev:7777"`.
   - Preserves `server_address == "127.0.0.1:7777"` when `custom_server_address == true` (intentional local-server testing!).
   - Preserves `server_address == "lan.box:7777"` regardless of flag.
   - Round-trips `custom_server_address` through `save_online_config_file` / `load_online_config_file` and treats legacy pre-3.3 JSON files (without the field) as `custom_server_address == false`.

- [ ] **Step 2: Build `edgecase_app_helpers_tests` to verify RED**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_app_helpers_tests -- /m`
Expected: FAIL (missing `app/version.hpp`, `app/user_paths.hpp`, `custom_server_address`).

- [ ] **Step 3: Implement CMake options, `app/version.hpp`, `app/user_paths.{hpp,cpp}`, `app/online_config.{hpp,cpp}`, and `.gitignore`**

- `CMakeLists.txt`:
  - `project(edgecase VERSION 0.3.0 LANGUAGES CXX)`
  - Add `EDGECASE_APP_VERSION`, `EDGECASE_UPDATE_MANIFEST_URL` (default `https://github.com/xtkoeller/edgecase/releases/latest/download/manifest.json`), and `EDGECASE_STATIC_MSVC_RUNTIME` (`OFF` default; sets `CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"` when `MSVC` and `ON`, before `FetchContent_MakeAvailable`, plus `option(EDGECASE_STATIC_LINUX_STDLIB ... OFF)` adding `-static-libstdc++ -static-libgcc` on Linux when `ON`).
  - Add `app/user_paths.cpp` to `edgecase_app_core` and expose `EDGECASE_APP_VERSION` & `EDGECASE_UPDATE_MANIFEST_URL` compile definitions.
- `.gitignore`: Add `edgecase_online.json` and `dist/`.
- `app/version.hpp`: Header-only `SemVer`, `parse_semver`, `compare_semver`, `current_app_version`, `current_platform_key`.
- `app/user_paths.{hpp,cpp}`: Implement `build_user_config_paths`, `resolve_runtime_user_config_paths` (`SDL_GetPrefPath("Edgecase", "Edgecase")`), `migrate_legacy_file_if_missing`, and `cleanup_stale_backup_binary` (removes `<exe>.old` if present, ignoring errors).
- `app/online_config.{hpp,cpp}`: Add `bool custom_server_address{false}`, persist `"custom_server_address"` in JSON (schema version `3`, backward-compatible reading v1/v2), implement `apply_default_server_migration` and call it in `load_online_config_file` against `EDGECASE_DEFAULT_SERVER`.

- [ ] **Step 4: Build & run `app_helpers_tests` to verify GREEN**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_app_helpers_tests -- /m; if ($LASTEXITCODE -eq 0) { ctest --test-dir d:\EDGECASE\build -C Debug -R app_helpers_tests --output-on-failure }`
Expected: PASS, 0 warnings.

- [ ] **Step 5: Commit**

```powershell
git add CMakeLists.txt .gitignore app/version.hpp app/user_paths.hpp app/user_paths.cpp app/online_config.hpp app/online_config.cpp tests/test_app_helpers.cpp
git commit -m "feat(app): add SemVer versioning, per-user config migration, and smart default-server upgrade"
```

---

### Task 3: Verified Cross-Platform Auto-Updater (`app/updater`), Update UI (`app/online_ui`, `app/debug_ui`) & App Wiring (`app/main.cpp`)

**Files:**
- Create: `app/updater.hpp`, `app/updater.cpp`
- Modify: `CMakeLists.txt`, `app/debug_ui.hpp`, `app/debug_ui.cpp`, `app/online_ui.cpp`, `app/main.cpp`
- Test: `tests/test_app_helpers.cpp`

**Interfaces:**
- Consumes: `net::Sha256Hasher` (Task 1), `app/version.hpp` & `app/user_paths.hpp` & `OnlineConfig::custom_server_address` (Task 2)
- Produces (`namespace edgecase::app`):
  - `inline constexpr uint64_t kMaxUpdateArtifactBytes = 256ull * 1024ull * 1024ull;`
  - `struct UpdateArtifactInfo`, `struct UpdateManifestInfo`, `enum class UpdateApplyMode`, `enum class UpdaterPhase`, `struct UpdateStatusSnapshot`
  - `[[nodiscard]] bool is_safe_update_url(std::string_view url, bool allow_local_http = false) noexcept;`
  - `[[nodiscard]] bool is_safe_artifact_filename(std::string_view filename) noexcept;`
  - `[[nodiscard]] bool parse_update_manifest(std::string_view json_text, std::string_view platform_key, UpdateManifestInfo& out, std::string& out_error, bool allow_local_http = false);`
  - `[[nodiscard]] bool is_update_available(std::string_view current_ver, const UpdateManifestInfo& manifest) noexcept;`
  - `[[nodiscard]] bool sha256_file(const std::string& path, net::Bytes32& out_digest);`
  - `[[nodiscard]] bool verify_file_sha256(const std::string& path, std::string_view expected_hex);`
  - `[[nodiscard]] bool verify_executable_magic(const std::string& path, std::string_view platform_key);`
  - `[[nodiscard]] UpdateApplyMode detect_update_apply_mode(bool studio_enabled, std::string_view platform_key, std::string_view current_exe_path, std::string_view appimage_env, bool linux_curl_available, std::string* out_reason = nullptr);`
  - `class AutoUpdater` (`configure`, `start_check`, `start_download_and_stage`, `launch_staged_update_and_prepare_restart`, `pending_linux_exec_path`, `snapshot`, `cancel_and_join`)

- [ ] **Step 1: Write failing tests in `tests/test_app_helpers.cpp`**

Add `test_updater_manifest_validation_crypto_and_policy` verifying *(Review Focus #3 & #4)*:
1. `is_safe_update_url`: accepts `https://github.com/xtkoeller/edgecase/releases/latest/download/manifest.json`; rejects `http://example.com/a`, `file:///etc/passwd`, `https://evil.com/a;rm -rf`, quotes/spaces/newlines, empty; allows `http://127.0.0.1:8080/m.json` ONLY when `allow_local_http == true`.
2. `is_safe_artifact_filename`: accepts `"Edgecase-0.3.1-windows-x64.zip"` and `"Edgecase-0.3.1-linux-x64.AppImage"`; rejects `"../evil.exe"`, `"dir/file.zip"`, `"a\\b.zip"`, `"file name.zip"`, `"a;b"`.
3. `parse_update_manifest`: parses valid v1 manifest for both `"windows-x64"` and `"linux-x64"`, normalizes uppercase SHA-256 hex to lowercase, sanitizes `notes` to printable chars; rejects `schema_version != 1`, invalid SemVer, non-HTTPS artifact URL, traversal filename, `size_bytes == 0`, `size_bytes > kMaxUpdateArtifactBytes`, and invalid 63-char/non-hex SHA-256.
4. `is_update_available`: `"0.3.0"` vs `"0.3.1"` -> `true`; `"0.3.1"` vs `"0.3.1"` -> `false`; `"0.4.0"` vs `"0.3.9"` -> `false`.
5. `verify_file_sha256` & `verify_executable_magic`: writes temp files (`MZ...` PE stub, `\x7FELF...` ELF stub, random garbage), verifies exact SHA-256 passes, 1-byte tamper fails, PE magic passes for `"windows-x64"` & fails for `"linux-x64"`, ELF magic passes for `"linux-x64"` & fails for `"windows-x64"`.
6. `detect_update_apply_mode`:
   - `studio_enabled == true` -> ALWAYS `ManualDownloadOnly` (Windows & Linux).
   - `studio_enabled == false`, `"windows-x64"`, non-empty exe path -> `SelfReplace`.
   - `studio_enabled == false`, `"linux-x64"`, AppImage set + curl true -> `SelfReplace`.
   - `studio_enabled == false`, `"linux-x64"`, AppImage empty OR curl false -> `ManualDownloadOnly`.

- [ ] **Step 2: Build `edgecase_app_helpers_tests` to verify RED**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_app_helpers_tests -- /m`
Expected: FAIL (missing `app/updater.hpp`).

- [ ] **Step 3: Implement `app/updater.{hpp,cpp}`, link `winhttp` on `WIN32`, and integrate UI + `app/main.cpp`**

- `CMakeLists.txt`: Add `app/updater.cpp` to `edgecase_app_core`; on `WIN32`, link `winhttp` to `edgecase_app_core`.
- `app/updater.{hpp,cpp}`:
  - Implement all pure-C++ validators, file SHA-256 (`Sha256Hasher` 64 KB streaming), magic checks, and `detect_update_apply_mode`.
  - Implement `AutoUpdater` with single worker `std::thread`, mutex-protected state, `std::atomic<bool> cancel_`:
    - Windows HTTPS fetch/download via **WinHTTP** (`WinHttpOpen`, `WinHttpCrackUrl`, `WINHTTP_FLAG_SECURE`, `WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS`, HTTP `200` check, chunked read updating progress + checking `cancel_`).
    - Windows staging: verify exact size & SHA-256 -> extract zip via `CreateProcessW` running `<System32>\tar.exe -xf <zip> -C <stage_dir>` (no shell) -> locate `edgecase_app.exe` -> verify `MZ` magic -> write PowerShell swap script `apply_update.ps1` (waits up to 15s for parent PID, backs up target to `.old`, copies staged exe with rollback on failure, relaunches) -> set `ReadyToRestart`.
    - Linux HTTPS fetch/download via `fork`/`execvp("curl", ...)` (fixed argv, `--proto =https`, no shell), parent polls `waitpid(WNOHANG)` every 50 ms updating downloaded bytes and sending `SIGTERM` on cancel.
    - Linux staging: download directly into `<appimage_parent>/<appimage_filename>.new` -> verify exact size, SHA-256, and `\x7FELF` magic -> `chmod(0755)` -> `ReadyToRestart`; `launch_staged_update_and_prepare_restart` performs atomic `::rename(new_path, appimage_path)` and stores `pending_linux_exec_path_`.
- `app/debug_ui.hpp`: Add `AutoUpdater updater{}` and `bool request_update_restart{false}` to `LabUiState`.
- `app/online_ui.cpp`:
  - Mark `ui.online.config.custom_server_address = true` ONLY when the `Server` `InputText` returns `true` (and show a small `"Default"` ghost button when `custom_server_address` is `true` and `server_address != EDGECASE_DEFAULT_SERVER` to reset back to default).
  - Add version badge (`v0.3.0`) + `"Check Updates"` button to the Battle.net overlay header.
  - Render Obsidian/Amber update notice banner whenever `UpdateAvailable`, `Downloading`, `Verifying`, `Staging`, explicit `Error`, `OnlineClient::last_error_code() == ErrorCode::ProtocolMismatch`, or `(checked_once && manifest.protocol_version > net::kProtocolVersion)`.
  - Offer **`Update & Restart`** (disabled during `OnlineMatch`) when `SelfReplace` + `has_platform_artifact`, or **`Download Release`** (`SDL_OpenURL`) otherwise; when `ReadyToRestart`, set `ui.request_update_restart = true`.
- `app/debug_ui.cpp`: Under `#if !EDGECASE_ENABLE_STUDIO`, show current version + `"Check for Updates"` status/button inside the Player Client ESC menu card.
- `app/main.cpp`:
  - Handle `--version` (prints `edgecase <ver> (<platform>)` and returns `0` before `SDL_Init`), `--update-manifest-url <url>`, and `--no-update-check`.
  - Resolve `UserConfigPaths` (`smoke_test_frames == 0` only), migrate legacy CWD files (`edgecase_controls.json`, `edgecase_online.json`, `imgui.ini`), bind `ImGui::GetIO().IniFilename` (`nullptr` when `smoke_test_frames > 0`), call `cleanup_stale_backup_binary`, configure `ui.updater` (with real current executable path from `GetModuleFileNameW` / `/proc/self/exe`), and trigger `ui.updater.start_check()` once on normal startup unless `--no-update-check` or manifest URL is empty.
  - On `ui.request_update_restart`: stop main loop cleanly, flush configs & disconnect, shut down SDL/OpenGL, invoke `launch_staged_update_and_prepare_restart(...)` (and on Linux `execv` the replaced AppImage path!).

- [ ] **Step 4: Build & run `app_helpers_tests` + `online_tests` to verify GREEN**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_app_helpers_tests edgecase_app -- /m; if ($LASTEXITCODE -eq 0) { ctest --test-dir d:\EDGECASE\build -C Debug -R "app_helpers_tests|online_tests" --output-on-failure }`
Expected: PASS, 0 warnings.

- [ ] **Step 5: Commit**

```powershell
git add CMakeLists.txt app/updater.hpp app/updater.cpp app/debug_ui.hpp app/debug_ui.cpp app/online_ui.cpp app/main.cpp tests/test_app_helpers.cpp
git commit -m "feat(updater): add verified cross-platform auto-updater, update banner UI, and CLI flags"
```

---

### Task 4: Windows & Linux Packaging Scripts, GitHub Actions CI & Release Workflows, Release Docs & Full Verification Gate

**Files:**
- Create: `packaging/generate_manifest.py`, `packaging/windows/package_win64.ps1`, `packaging/linux/build_appimage.sh`, `packaging/linux/edgecase.desktop`, `packaging/linux/edgecase.svg`, `.github/workflows/ci.yml`, `.github/workflows/release.yml`, `docs/releasing-and-packaging.md`

**Interfaces:**
- Consumes: Task 2 CMake options (`EDGECASE_APP_VERSION`, `EDGECASE_STATIC_MSVC_RUNTIME`, `EDGECASE_STATIC_LINUX_STDLIB`, `EDGECASE_UPDATE_MANIFEST_URL`, `EDGECASE_DEFAULT_SERVER`), Task 3 `manifest.json` schema v1 & `--version` / `--smoke-test-frames` CLI
- Produces: Repeatable Windows `.zip` & native Linux `AppImage` packaging pipelines, GitHub Actions CI/Release workflows, and release operator guide

- [ ] **Step 1: Create `packaging/generate_manifest.py` and verify manifest + `SHA256SUMS.txt` generation**

Write zero-dependency Python 3 `packaging/generate_manifest.py` that computes SHA-256 and `size_bytes` for `--win-zip`, `--linux-appimage`, and optional `--linux-server`, writes schema-v1 `manifest.json` and `SHA256SUMS.txt`, and exits non-zero if inputs are missing or version is invalid SemVer.

- [ ] **Step 2: Create Windows & Linux packaging scripts and Linux desktop/icon assets**

- `packaging/windows/package_win64.ps1`: Builds Release Player Client (`-DEDGECASE_BUILD_STUDIO=OFF -DEDGECASE_STATIC_MSVC_RUNTIME=ON`), stages `edgecase_app.exe` + `README.txt`, writes `dist/Edgecase-<ver>-windows-x64.zip`, and supports `-ReuseDepsDir` for fast local runs.
- `packaging/linux/edgecase.desktop` & `packaging/linux/edgecase.svg`: Clean Obsidian + Signal Orange geometric vector icon and XDG desktop entry (`Categories=Game;ActionGame;`).
- `packaging/linux/build_appimage.sh`: Builds Release Player Client (`-DEDGECASE_BUILD_STUDIO=OFF -DEDGECASE_STATIC_LINUX_STDLIB=ON`), assembles `AppDir/`, downloads an immutable tagged `appimagetool-x86_64.AppImage` release (pinned version + SHA-256 verification, fetched/verified cleanly), and packs `dist/Edgecase-<ver>-linux-x64.AppImage` via `--appimage-extract-and-run` (FUSE-free).

- [ ] **Step 3: Create `.github/workflows/ci.yml`, `.github/workflows/release.yml`, and `docs/releasing-and-packaging.md`**

- `.github/workflows/ci.yml`: Runs on `push` (`main`) and `pull_request` across `windows-latest` and `ubuntu-22.04` (Release Studio + `8/8` CTest, Release Player Client `STUDIO=OFF`, Release Server-Only `APP=OFF` + `online_tests`, and `sim/` hygiene check).
- `.github/workflows/release.yml`: Triggers on `v*.*.*` tag push and `workflow_dispatch`; injects version from tag, optional `vars.EDGECASE_DEFAULT_SERVER`, and `https://github.com/${{ github.repository }}/releases/latest/download/manifest.json`; builds Windows `.zip`, Linux `.AppImage` (`ubuntu-22.04`), and Linux `edgecase_server` `.tar.gz`; runs `packaging/generate_manifest.py`; publishes GitHub Release with `SHA256SUMS.txt` and `manifest.json`.
- `docs/releasing-and-packaging.md`: Clear copy-paste instructions for `xtkoeller` to create `https://github.com/xtkoeller/edgecase`, push `main`, configure `EDGECASE_DEFAULT_SERVER`, cut a tagged release, and run the native Linux AppImage on their brother's machine.

- [ ] **Step 4: Local End-to-End Packaging Dry-Run + Full 4-Config Verification Gate *(Review Focus #4 & #5)***

1. Run `packaging/windows/package_win64.ps1` locally (reusing cached `build/_deps`), verify 0 project warnings, extract the generated zip to a temp folder, run `edgecase_app.exe --version` (verify `0.3.0` + `windows-x64`) and `edgecase_app.exe --smoke-test-frames 60` (verify `chk=0x982B3902D5DF46CE rollbacks=2 desyncs=0 gl_err=0`).
2. Run `python packaging/generate_manifest.py` against the generated zip, verify `manifest.json` & `SHA256SUMS.txt` match the zip's real SHA-256 and schema v1, then clean up temporary `dist/` and temp staging dirs.
3. Run the full 4-config gate:
   - Debug Studio (`STUDIO=ON`): 0 warnings, `8/8` CTest PASS, GPU smoke `chk=0x982B3902D5DF46CE`, and confirm smoke test did NOT create or modify `imgui.ini`.
   - Release Studio (`STUDIO=ON`): 0 warnings, `8/8` CTest PASS, GPU smoke bit-exact.
   - Release Player Client (`STUDIO=OFF`): 0 warnings, GPU smoke bit-exact.
   - Release Server-Only (`APP=OFF`): 0 warnings, `1/1 online_tests` PASS.
   - `sim/` hygiene: `git diff --name-only main -- sim/` empty (`HYGIENE_CLEAN`).

- [ ] **Step 5: Commit**

```powershell
git add packaging/ .github/ docs/releasing-and-packaging.md
git commit -m "feat(packaging): add Windows zip, Linux AppImage, GitHub Actions CI/Release workflows, and release guide"
```

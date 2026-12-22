# Edgecase Milestone 3.2 (Persistent Accounts, Match History & Multiplayer ELO Leaderboard) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add zero-dependency persistent player accounts (challenge-response SHA-256/PBKDF2 auth + server-scoped auto-login tokens + Guest unranked play), multi-peer Ranked match consensus, pairwise 2–6P ELO ratings, atomic disk persistence (`--data-dir`), and Battle.net Login / Leaderboard / Profile & History / Results-ELO UI.

**Architecture:** Implement pure C++20 SHA-256/HMAC/PBKDF2 + OS CSPRNG in `net/crypto`, and a zero-dependency atomic flat-file `AccountStore` + pairwise 2–6P ELO engine in `net/account_store` inside `edgecase_net`. Bump `net/protocol` to `kProtocolVersion = 2` with Auth, Ranked room flags, full placement reporting, `MatchRated`, `Leaderboard`, and `Profile` messages; integrate auth, Ranked gating, single-session eviction, and 3-second multi-peer consensus into `OnlineServer` & `OnlineClient` (`server/main.cpp` `--data-dir` + updated `deploy/` persistence). Upgrade `app/online_config` with server-scoped bearer tokens and extend `app/online_ui` with Sign In / Register / Guest / Quick Sign In, Open Games / Leaderboard / Profile tabs, Lobby ELO pills, and live Match Results ELO deltas.

**Tech Stack:** C++20, CMake 3.20+, Winsock2 (`ws2_32`) + Windows CNG (`bcrypt`) / POSIX sockets + `/dev/urandom`, SDL3 (`release-3.2.30`), OpenGL 3.3 Core, Dear ImGui (`v1.91.9b`), `nlohmann/json` (`v3.12.0`), CTest.

**Spec:** [2026-12-21-milestone-3-2-accounts-elo-leaderboard-design.md](file:///d:/EDGECASE/docs/superpowers/specs/2026-12-21-milestone-3-2-accounts-elo-leaderboard-design.md)

## Global Constraints

- `sim/` MUST remain completely untouched (`sim/` stays `HYGIENE_CLEAN`).
- Zero new third-party libraries (pure C++20 + built-in OS libs `ws2_32`/`bcrypt` on Windows, POSIX + `/dev/urandom` on Linux/macOS).
- All 4 build configurations MUST compile with **0 warnings** under MSVC `/W4 /permissive- /utf-8` (and remain portable for Linux GCC/Clang `-Wall -Wextra -Wpedantic` with explicit STL headers):
  - Debug Studio (`-DEDGECASE_BUILD_STUDIO=ON`)
  - Release Studio (`-DEDGECASE_BUILD_STUDIO=ON`)
  - Release Player Client (`-DEDGECASE_BUILD_STUDIO=OFF`)
  - Release Server-Only (`-DEDGECASE_BUILD_APP=OFF`)
- `--smoke-test-frames 60` MUST exit `0` with identical bit-exact checksum `chk=0x982B3902D5DF46CE`, `rollbacks=2`, `desyncs=0`, `gl_err=0` across Debug Studio, Release Studio, and Release Player Client.
- Plaintext passwords MUST NEVER be written to client or server disk or transmitted during challenge-response login; `accounts.tsv` stores only `(salt, verifier, sha256(token))`; `edgecase_online.json` scopes `auth_token_hex` to `auth_token_server`.

## Review Focus

1. **RFC crypto accuracy & zero plaintext password/token leaks:** SHA-256 / HMAC-SHA256 / PBKDF2-HMAC-SHA256 must match official test vectors, challenge-response nonces must be one-time-use with 30 s expiry & bounded table size (`<= 256`), `accounts.tsv` must store only `(salt, verifier, token_hash)`, and `edgecase_online.json` must scope `auth_token_hex` to `auth_token_server` (pinned in Task 1 & Task 3).
2. **Pairwise 2–6P ELO math & 3–6P simultaneous-KO ties:** 1v1 and 6P FFA pairwise ELO must clamp to `[100, 9999]`, `elo`/`wins`/`losses`/`draws` must update strictly on Ranked matches (leaving Casual matches in `Recent Matches` without padding Leaderboard wins), and 3–6P tied 1st-place KOs (`[1, 1, 3, 4]`) must score tied-1st as `draws` and 3rd/4th as `losses` (pinned in Task 1).
3. **Multi-peer consensus integrity, deadline exit & `MatchRated` self-healing:** Single or conflicting `MatchEndReq` reports must never award Ranked ELO; `>= 2` agreeing participants must commit once (`consensus_ok = 1`); conflicting all-`N` submissions or 3 s deadline must emit `MatchRated(consensus_ok = 0)` so Match Results exits `"Verifying..."`; and retried `MatchEndReq` after commit must re-send `last_match_rated` (pinned in Task 2).
4. **Ranked gating, single-session eviction & restart durability:** Guests and custom non-default `rules_checksum` rooms must be rejected from Ranked (`ErrorCode::AccountRequired` / `RulesMismatch`); double-login on an account must evict the stale session cleanly; and restarting `OnlineServer` against the same `--data-dir` must restore accounts, token hashes, ELO, leaderboard ranks, and match history atomically (pinned in Task 2).
5. **Cross-platform portability, zero `sim/` edits & 4-config build parity:** All 4 CMake builds must compile with 0 warnings, `8/8` CTest + `APP=OFF` `online_tests` + all 3 GPU smoke tests (`chk=0x982B3902D5DF46CE`, `gl_err=0`, `desyncs=0`) must pass, and `sim/` must stay `HYGIENE_CLEAN` (pinned in Task 3).

---

### Task 1: Pure C++20 Crypto (`net/crypto`) & Persistent Pairwise-ELO `AccountStore` (`net/account_store`)

**Files:**
- Create: `net/crypto.hpp`, `net/crypto.cpp`, `net/account_store.hpp`, `net/account_store.cpp`
- Modify: `CMakeLists.txt:26-48`, `tests/test_online.cpp`

**Interfaces:**
- Consumes: `sim/character.hpp`, `sim/input.hpp`, `net/protocol.hpp` (`kDrawWinnerSlot`)
- Produces (`namespace edgecase::net`):
  - `net/crypto.hpp`:
    - `using Bytes16 = std::array<uint8_t, 16>;`
    - `using Bytes32 = std::array<uint8_t, 32>;`
    - `inline constexpr uint32_t kPbkdf2Iterations = 10000u;`
    - `[[nodiscard]] Bytes32 sha256(const uint8_t* data, std::size_t len) noexcept;`
    - `[[nodiscard]] Bytes32 hmac_sha256(const uint8_t* key, std::size_t key_len, const uint8_t* msg, std::size_t msg_len) noexcept;`
    - `[[nodiscard]] Bytes32 pbkdf2_hmac_sha256(std::string_view password, const Bytes16& salt, uint32_t iterations = kPbkdf2Iterations) noexcept;`
    - `[[nodiscard]] bool ct_equal_32(const Bytes32& a, const Bytes32& b) noexcept;`
    - `[[nodiscard]] bool random_bytes(uint8_t* dst, std::size_t len) noexcept;`
    - `[[nodiscard]] std::string to_hex(const uint8_t* data, std::size_t len);`
    - `[[nodiscard]] bool from_hex(std::string_view hex, uint8_t* dst, std::size_t len) noexcept;`
    - `[[nodiscard]] bool is_valid_username(std::string_view name) noexcept;` (`3..20` `[A-Za-z0-9_-]`)
    - `[[nodiscard]] std::string lowercase_ascii(std::string_view s);`
    - `void secure_wipe(std::string& s) noexcept;`
  - `net/account_store.hpp`:
    - Constants: `kDefaultElo = 1000`, `kMinElo = 100`, `kMaxElo = 9999`, `kMaxStoredMatches = 500u`.
    - `struct AccountRecord` (`account_id`, `username`, `salt`, `verifier`, `token_hash`, `elo`, `wins`, `losses`, `draws`, `matches_played`, `char_picks`, `favorite_character()`).
    - `struct MatchHistorySlot`, `struct MatchHistoryRecord`, `struct MatchRecordSlotInput`, `struct MatchRecordInput`, `struct MatchRatedSlotData`, `struct MatchRatedBroadcastData`, `struct StoreLeaderboardEntry`, `struct StoreProfileSummary`, `struct StoreRecentMatch`.
    - `[[nodiscard]] std::array<int16_t, sim::kMaxPlayers> compute_pairwise_elo_deltas(uint8_t player_count, const std::array<int32_t, sim::kMaxPlayers>& ratings, const std::array<uint8_t, sim::kMaxPlayers>& placements) noexcept;`
    - `class AccountStore`: `init(data_dir)`, `register_account(...)`, `find_by_username(...)`, `find_by_id(...)`, `issue_new_token(...)`, `verify_token(...)`, `record_completed_match(...)`, `top_leaderboard(max_entries = 16)`, `get_profile(username, out_profile, out_recent, max_recent = 10)`, `account_count()`, `match_count()`.

- [ ] **Step 1: Write failing tests in `tests/test_online.cpp`**

Add:
1. `test_crypto_rfc_vectors_and_rng` *(Review Focus #1)*: assert exact SHA-256 of `""` and `"abc"`, RFC 4231 Test Case 1 & 2 for HMAC-SHA256, RFC 6070 PBKDF2-HMAC-SHA256 (`"password"`, `"salt"`, `c=1` and `c=2`), `ct_equal_32`, `to_hex`/`from_hex`, non-identical OS `random_bytes`, and `is_valid_username` boundary checks.
2. `test_pairwise_elo_and_account_store_persistence` *(Review Focus #1 & #2)*: assert 1v1 equal (`+16/-16`), 1v1 draw (`0/0`), 1v1 upset (`900` beats `1200` → `+27/-27`), 6P FFA all-`1000` (`+16, +10, +3, -3, -10, -16`), 4P simultaneous 1st-place KO tie `[1, 1, 3, 4]` (tied-1st get `draws++`, 3rd/4th get `losses++`), floor clamp `>= 100`; register accounts in temp `--data-dir`, reject case-insensitive duplicate, verify challenge-response + token login, verify Casual match leaves `elo`/`wins`/`losses`/`draws` unchanged while appearing in `Recent Matches`, verify file contains no plaintext password or raw token, reload a fresh `AccountStore` from the same dir and verify exact persistence.

- [ ] **Step 2: Build `edgecase_online_tests` to verify RED**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_online_tests -- /m`
Expected: FAIL (missing `net/crypto.hpp` and `net/account_store.hpp`).

- [ ] **Step 3: Implement `net/crypto.hpp/.cpp` and `net/account_store.hpp/.cpp` and link `bcrypt` on `WIN32` in `CMakeLists.txt`**

- Implement standard FIPS 180-4 SHA-256, RFC 2104 HMAC-SHA256, RFC 2898 PBKDF2-HMAC-SHA256, `BCryptGenRandom` (Windows) / `/dev/urandom` (POSIX).
- Implement `AccountStore` with atomic `.tmp` + `rename` persistence (`accounts.tsv` + `matches.tsv` capped at 500 matches), Ranked-only competitive stats, 3–6P tie W-L-D rules, and deterministic leaderboard sorting (`elo DESC, wins DESC, account_id ASC`).

- [ ] **Step 4: Build & run `online_tests` to verify GREEN**

Run: `cmake -S d:\EDGECASE -B d:\EDGECASE\build; if ($LASTEXITCODE -eq 0) { cmake --build d:\EDGECASE\build --config Debug --target edgecase_online_tests -- /m }; if ($LASTEXITCODE -eq 0) { ctest --test-dir d:\EDGECASE\build -C Debug -R online_tests --output-on-failure }`
Expected: PASS, 0 warnings.

- [ ] **Step 5: Commit**

```powershell
git add CMakeLists.txt net/crypto.hpp net/crypto.cpp net/account_store.hpp net/account_store.cpp tests/test_online.cpp
git commit -m "feat(net): add zero-dependency SHA-256/PBKDF2 crypto, pairwise 2-6P ELO, and persistent AccountStore"
```

---

### Task 2: Protocol v2, `OnlineServer` Auth/Ranked/Consensus, `OnlineClient` Auth/Leaderboard/Profile & Deploy Persistence

**Files:**
- Modify: `net/protocol.hpp`, `net/protocol.cpp`, `net/online_server.hpp`, `net/online_server.cpp`, `net/online_client.hpp`, `net/online_client.cpp`, `server/main.cpp`, `deploy/Dockerfile`, `deploy/fly.toml`, `docs/hosting-server.md`, `tests/test_online.cpp`

**Interfaces:**
- Consumes: Task 1's `net/crypto.hpp` & `net/account_store.hpp`
- Produces (`namespace edgecase::net`):
  - `kProtocolVersion = 2u`, new `ErrorCode::{AccountRequired, AuthFailed, UsernameTaken, InvalidUsername}`, new `MsgType` entries (`AuthRegisterReq`, `AuthChallengeReq`, `AuthChallengeResp`, `AuthLoginReq`, `AuthTokenLoginReq`, `AuthResultResp`, `MatchRated`, `LeaderboardReq`, `LeaderboardResp`, `ProfileReq`, `ProfileResp`), `ranked` flag on room/match structs, `account_id`/`elo`/`is_guest` on `LobbyMemberInfo`, `player_count`/`placements`/`remaining_stocks` on `MatchEndReqMsg`.
  - `OnlineServerConfig::data_dir` (empty = in-memory; `server/main.cpp` CLI `--data-dir <path>`, default `"server_data"`).
  - `OnlineClient`:
    - `connect_guest(...)` (aliased by `connect(...)` for clean backwards ergonomics), `connect_register(server_addr, username, password, rules_checksum, now_ms)`, `connect_login(server_addr, username, password, rules_checksum, now_ms)`, `connect_with_token(server_addr, username, token, rules_checksum, now_ms)`.
    - `create_room(..., bool ranked, uint64_t now_ms)` (default `ranked = false` for guests), `update_room_settings(..., bool ranked, uint64_t now_ms)`.
    - `report_match_end(winner_slot, final_frame, final_checksum, player_count, placements, remaining_stocks, now_ms)`.
    - `request_leaderboard(now_ms)`, `request_profile(target_username, now_ms)`.
    - Getters: `is_guest()`, `account_id()`, `elo()`, `wins()`, `losses()`, `draws()`, `consume_issued_session_token(out_username, out_token)`, `leaderboard()`, `total_accounts()`, `profile()`, `recent_matches()`, `match_rated_for(room_id, match_id)`.

- [ ] **Step 1: Write failing live-UDP tests in `tests/test_online.cpp`**

Add `test_live_udp_auth_ranked_consensus_leaderboard_and_restart` *(Review Focus #3 & #4)*:
1. Start `OnlineServer` with temp `--data-dir`; register `Alice` and `Bob` over real `127.0.0.1` UDP; capture issued session tokens.
2. Disconnect `Alice`; verify wrong password fails with `ErrorCode::AuthFailed`; verify valid challenge-response password login succeeds; disconnect and verify `connect_with_token` succeeds; verify a 2nd login as `Alice` cleanly evicts the stale `Alice` session (`client_count` stays bounded, no duplicate).
3. Connect `GuestGuy` via `connect_guest`; verify Guest cannot create or join a `ranked = true` room (`ErrorCode::AccountRequired`), and verify a signed-in account with custom non-default `rules_checksum` cannot create a `ranked = true` room (`ErrorCode::RulesMismatch`).
4. `Alice` & `Bob` create & launch a Ranked 2P match (`SimRules::defaults()`):
   - `Alice` sends `MatchEndReq` alone → assert `match_rated_for(...) == nullptr` (single client cannot commit ELO!).
   - `Bob` sends a **mismatched** checksum `MatchEndReq` → assert immediate `MatchRated(consensus_ok = 0)` and both accounts stay at `1000 ELO`!
   - Both return to lobby, ready up, start Ranked Match #2, and both submit **agreeing** `MatchEndReq` (`Alice` wins `#1`, `Bob` `#2`) → assert both receive `MatchRated(consensus_ok = 1)` with `Alice +16` (`1016`) and `Bob -16` (`984`)!
   - Verify `request_leaderboard` returns `Alice (#1, 1016, 1-0-0)` above `Bob (#2, 984, 0-1-0)`, and `request_profile("Alice")` returns `rank == 1` and 1 recent Ranked match!
5. Stop `OnlineServer`, start a fresh `OnlineServer` on the same temp `--data-dir`, login `Alice` via her saved session token, and assert `elo == 1016`, `wins == 1`, and `LeaderboardReq` still returns persisted rankings!
6. Also verify 3 s consensus deadline emits `MatchRated(consensus_ok = 0)` if only 1 client ever submits.

- [ ] **Step 2: Build `edgecase_online_tests` to verify RED**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_online_tests -- /m`
Expected: FAIL (missing v2 auth/leaderboard/profile APIs).

- [ ] **Step 3: Implement Protocol v2, `OnlineServer` auth/ranked/consensus, `OnlineClient` auth/leaderboard/profile, `server/main.cpp` `--data-dir`, and `deploy/` updates**

- Bump `kProtocolVersion = 2u` and implement all new `encode_*`/`decode_*` routines in `net/protocol.cpp`.
- Implement challenge map (`30 s` expiry, `<= 256` entries), single-session eviction, Ranked gating (`account_id != 0` + `default_rules_checksum`), multi-peer consensus (`>= 2` agreeing, immediate fail if all-`N` conflict, 3 s deadline in `tick_timeouts_and_retries`, re-send `last_match_rated` on retried `MatchEndReq`) in `net/online_server.cpp`.
- Implement 2-step challenge-response login (wiping temp password via `secure_wipe`), token login, reliable `MatchEndReq` retries until `MatchRated` (for ranked) + `RoomSnapshot(in_match == 0)`, and Leaderboard/Profile queries in `net/online_client.cpp`.
- Update `server/main.cpp` (`--data-dir`), `deploy/Dockerfile` (`VOLUME ["/data"]`), `deploy/fly.toml` (`[mounts]` + `--data-dir /data`), and `docs/hosting-server.md`.

- [ ] **Step 4: Build & run `online_tests` + `edgecase_server` to verify GREEN**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_online_tests edgecase_server -- /m; if ($LASTEXITCODE -eq 0) { ctest --test-dir d:\EDGECASE\build -C Debug -R online_tests --output-on-failure }`
Expected: PASS, 0 warnings.

- [ ] **Step 5: Commit**

```powershell
git add net/protocol.hpp net/protocol.cpp net/online_server.hpp net/online_server.cpp net/online_client.hpp net/online_client.cpp server/main.cpp deploy/Dockerfile deploy/fly.toml docs/hosting-server.md tests/test_online.cpp
git commit -m "feat(net): add protocol v2 auth, ranked gating, multi-peer ELO consensus, leaderboard/profile RPCs, and server disk persistence"
```

---

### Task 3: Server-Scoped Token Config (`app/online_config`), Battle.net Auth/Leaderboard/Profile/Results-ELO UI (`app/online_ui`) & 4-Config Verification Gate

**Files:**
- Modify: `app/online_config.hpp`, `app/online_config.cpp`, `app/online_ui.hpp`, `app/online_ui.cpp`, `tests/test_app_helpers.cpp`

**Interfaces:**
- Consumes: Task 2's `net::OnlineClient` auth, ranked room, leaderboard, profile, and `MatchRated` APIs; Milestone 2.2c's `app/ui_theme.hpp`
- Produces:
  - `OnlineConfig`: adds `auth_username`, `auth_token_hex`, `auth_token_server`, `prefer_guest`, plus `[[nodiscard]] bool has_saved_token_for_server(const OnlineConfig& cfg, net::Bytes32& out_token) noexcept` and `void clear_saved_auth_token(OnlineConfig& cfg) noexcept`.
  - Complete Battle.net UI: Sign In / Register / Guest / Quick Sign In bar, Open Games / Leaderboard / Profile & History tabs, Ranked toggle & badges, Lobby member ELO badges, and live Match Results ELO delta column (`1000 → 1016 (+16)` / `"Verifying..."` / `"Unverified"` / `"Unranked"`).

- [ ] **Step 1: Extend `test_online_config_roundtrip_and_sanitization` in `tests/test_app_helpers.cpp` (RED)**

Add assertions *(Review Focus #1)* verifying:
1. Saving & loading `auth_username`, `auth_token_hex` (64 hex chars), `auth_token_server`, and `prefer_guest`.
2. `has_saved_token_for_server(cfg, tok)` returns `true` when `cfg.server_address` matches `cfg.auth_token_server` (case-insensitive) and **`false`** when `cfg.server_address` points to a different server!
3. Corrupt/non-64-hex `auth_token_hex` is wiped cleanly by `sanitize_online_config`.

- [ ] **Step 2: Build `edgecase_app_helpers_tests` to verify RED**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_app_helpers_tests -- /m`
Expected: FAIL (missing `auth_token_hex` / `auth_token_server` / `has_saved_token_for_server`).

- [ ] **Step 3: Implement `app/online_config.hpp/.cpp` and Battle.net UI upgrades in `app/online_ui.hpp/.cpp`**

- Update `OnlineConfig` serialization/deserialization + `has_saved_token_for_server` + `clear_saved_auth_token` in `app/online_config.hpp/.cpp`.
- Update `sync_online_client_and_session` in `app/online_ui.cpp`:
  - Call `oc.consume_issued_session_token(u, tok)` to save `auth_username`, `auth_token_hex`, and `auth_token_server = config.server_address` atomically into `edgecase_online.json`.
  - Pass full `mr.player_count`, `mr.placement`, `mr.remaining_stocks` to `oc.report_match_end(...)`.
- Update `draw_online_overlay_and_results` in `app/online_ui.cpp`:
  - Disconnected header: `Sign In` / `Register` / `Guest` mode pills, Username + masked Password inputs, one-click **`Quick Sign In (<user>)`** when `has_saved_token_for_server` is true; clear password buffer right after submit.
  - Connected header: Username + **`<ELO> ELO`** warm amber pill (or **`GUEST`**), live RTT pill, **`Sign Out`** (clears saved token + disconnects) and **`Disconnect`**.
  - `InBrowser` tab bar: **`Open Games`** (Ranked mode column + Ranked checkbox on Host New Game, disabled with tooltip for Guests or non-default rules), **`Leaderboard`** (auto-fetches once on tab switch + Refresh, Obsidian standings highlighting self), **`Profile & History`** (auto-fetches on tab switch + Refresh, Rank, oversized `Display 28px` ELO, W-L-D, Win %, Main fighter, 10 recent matches with Emerald/Crimson deltas).
  - Pre-Match Lobby: `RANKED (ELO)` / `CASUAL` badge + host toggle (guarded against guests & custom rules), per-member `ELO` / `GUEST` badges.
  - Match Results Overlay: `ELO` column showing `1000 → 1016 (+16)` / `1000 → 984 (-16)` / `"Verifying..."` / `"Unverified"` / `"Unranked"`.

- [ ] **Step 4: Full 4-Configuration Verification Gate (`Debug Studio`, `Release Studio`, `Release STUDIO=OFF`, `Release APP=OFF`) + `sim/` Hygiene**

Run:
```powershell
# 1. Debug & Release Studio (ON)
cmake -S d:\EDGECASE -B d:\EDGECASE\build -DEDGECASE_BUILD_STUDIO=ON -DEDGECASE_BUILD_APP=ON
cmake --build d:\EDGECASE\build --config Debug -- /m
ctest --test-dir d:\EDGECASE\build -C Debug --output-on-failure
d:\EDGECASE\build\Debug\edgecase_app.exe --smoke-test-frames 60
cmake --build d:\EDGECASE\build --config Release -- /m
ctest --test-dir d:\EDGECASE\build -C Release --output-on-failure
d:\EDGECASE\build\Release\edgecase_app.exe --smoke-test-frames 60

# 2. Release Player Client (STUDIO=OFF)
cmake -S d:\EDGECASE -B d:\EDGECASE\build_player -DEDGECASE_BUILD_STUDIO=OFF -DFETCHCONTENT_SOURCE_DIR_SDL3=d:\EDGECASE\build\_deps\sdl3-src -DFETCHCONTENT_SOURCE_DIR_IMGUI=d:\EDGECASE\build\_deps\imgui-src -DFETCHCONTENT_SOURCE_DIR_NLOHMANN_JSON=d:\EDGECASE\build\_deps\nlohmann_json-src
cmake --build d:\EDGECASE\build_player --config Release --target edgecase_app -- /m
d:\EDGECASE\build_player\Release\edgecase_app.exe --smoke-test-frames 60
Remove-Item -Recurse -Force d:\EDGECASE\build_player

# 3. Headless Server-Only Build (APP=OFF — zero SDL3/OpenGL/ImGui)
cmake -S d:\EDGECASE -B d:\EDGECASE\build_server -DEDGECASE_BUILD_APP=OFF
cmake --build d:\EDGECASE\build_server --config Release --target edgecase_server edgecase_online_tests -- /m
ctest --test-dir d:\EDGECASE\build_server -C Release -R online_tests --output-on-failure
Remove-Item -Recurse -Force d:\EDGECASE\build_server

# 4. sim/ Hygiene Scan
Select-String -Path d:\EDGECASE\sim\* -Pattern '\b(float|double|cmath|math\.h|windows\.h|SDL|imgui|GL|json|iostream|random|vector|unordered_map|chrono)\b'
```
Expected: 0 compiler warnings in ALL 4 configurations; `8/8` CTest PASS in Debug & Release; `online_tests` PASS in headless `APP=OFF` build; all 3 GPU smoke tests exit `0` with identical `chk=0x982B3902D5DF46CE`, `rollbacks=2`, `desyncs=0`, `gl_err=0`; `HYGIENE_CLEAN`.

- [ ] **Step 5: Commit**

```powershell
git add app/online_config.hpp app/online_config.cpp app/online_ui.hpp app/online_ui.cpp tests/test_app_helpers.cpp
git commit -m "feat(app): add Battle.net Sign In/Register/Quick Sign In, Leaderboard, Profile & History, and Match Results ELO UI"
```

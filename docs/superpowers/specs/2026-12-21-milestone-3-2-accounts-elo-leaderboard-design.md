# Edgecase Milestone 3.2 — Persistent Accounts, Match History & Multiplayer ELO Leaderboard Design

**Date:** 2026-12-21  
**Phase / Milestone:** Phase 3 — Milestone 3.2 (Accounts, ELO & Leaderboards)  
**Base Branch:** `main` (`22f0e04`)  
**Approach Selected:** Approach 1 — Built-In Zero-Dependency Account & ELO Store Inside `edgecase_server` (Challenge-Response SHA-256 Auth + Pairwise 2–6P ELO + Atomic Disk Persistence)

---

## 1. Intent & Why

Turn Edgecase's Battle.net multiplayer from ephemeral sessions into a persistent competitive hub for the user, their brother (Linux), and friends:
1. Players register a permanent **Username + Password** account once (and stay auto-signed-in via a saved session token on their PC), or join casually as an unranked **Guest**.
2. Lobby rooms support **Ranked (ELO)** (default ON for signed-in 2–6P stock matches) and **Unranked** modes.
3. Finished ranked matches verify agreement across peers (**multi-peer consensus** on `final_frame`, `final_checksum`, and placements), compute fair **Pairwise 1v1 & 3–6P FFA ELO** starting at `1000`, persist accounts and recent match history atomically to disk on `edgecase_server`, and stream live **ELO deltas (`+18` / `-14`)** straight to the Match Results overlay.
4. Players can inspect the global **Leaderboard** and their **Profile & Recent Matches** history right inside the Obsidian/Orange Battle.net overlay.

---

## 2. Goals, Non-Goals & Anti-Goals

### Goals
- **Zero New External Dependencies:** Pure C++20 SHA-256 / HMAC-SHA256 / PBKDF2-HMAC-SHA256 + OS CSPRNG (`BCryptGenRandom` via built-in `bcrypt` on Windows; `/dev/urandom` on Linux/macOS) + zero-dependency atomic flat-file persistence (`accounts.tsv`, `matches.tsv`). `edgecase_server` continues compiling headless in ~2 seconds with `-DEDGECASE_BUILD_APP=OFF`.
- **Safe Credential Handling:** Plaintext passwords are never stored on disk (only 16-byte random salt + 32-byte PBKDF2-HMAC-SHA256 verifier) and never sent over UDP during login (challenge-response `HMAC-SHA256(verifier, server_nonce)`). Auto-login persists a 256-bit random session token in `edgecase_online.json`, while the server stores only `SHA256(token)` on disk.
- **Fair 2–6P Pairwise ELO & Tamper-Resistant Consensus:** Standard Elo (`K = 32`, `400` scale, starting `1000`, floor `100`) generalized via pairwise comparison normalized by `1 / (N - 1)`. Ranked ELO only commits once `>= 2` distinct participants in the match report bit-exact matching `(winner_slot, final_frame, final_checksum, placements[0..N-1])`.
- **Restart-Resilient Persistence:** Stopping and restarting `edgecase_server` reloads every account, token hash, ELO rating, W-L-D record, favorite character stats, and up to `500` recent matches cleanly from `--data-dir`.
- **Clean Studio / Player Client & Determinism Parity:** Zero edits to `sim/` (`HYGIENE_CLEAN` preserved). All 4 build configurations (`Debug Studio`, `Release Studio`, `Release STUDIO=OFF`, `Release APP=OFF`) compile with 0 warnings, and `--smoke-test-frames 60` stays bit-exact (`chk=0x982B3902D5DF46CE`, `gl_err=0`, `desyncs=0`).

### Non-Goals (Deferred to Milestone 3.3 & Beyond)
- Email verification, password-reset emails, or OAuth/Steam login.
- Encrypted TLS transport layer over UDP (DTLS) — registration sends the salted PBKDF2 verifier once; all subsequent logins use one-time challenge-response proofs and random tokens.
- Separate web dashboard or SQL database server (flat atomic store handles thousands of accounts; trivially exportable later).
- Seasonal rating resets, decay, or matchmaking queues (Battle.net server browser remains the primary room-finding UX).
- Windows/Linux release packaging & auto-updater (**Milestone 3.3**).

### Anti-Goals
- Storing plaintext passwords anywhere on client or server disk.
- Allowing a single modified/desynced client to unilaterally award itself ranked ELO without another peer's matching report.
- Allowing Guests into Ranked rooms or allowing an account to double-login simultaneously into two seats of the same match to farm ELO.
- Breaking existing local Training Lab, Local Versus, Animation Studio, or `--smoke-test-frames 60`.

---

## 3. Architectural Approaches Considered

1. **Approach 1 — Built-In Zero-Dependency Account & ELO Store in `edgecase_server` *(Selected)*:**
   - Pure C++20 crypto (`net/crypto.hpp/.cpp`) + atomic flat-file store (`net/account_store.hpp/.cpp`) inside `edgecase_net`, zero third-party deps, sub-millisecond reads/writes, persists to `--data-dir` (Oracle Free disk or Fly.io volume).
   - *Trade-off:* Flat atomic files instead of SQL (ideal for hundreds–thousands of players; trivial to migrate later if ever needed).
2. **Approach 2 — Embedded SQLite Inside `edgecase_server`:**
   - *Rejected:* Adds a ~250k-line third-party C dependency to CMake & Docker builds with no practical benefit for a friend-group leaderboard.
3. **Approach 3 — External Managed DB / HTTP API (Postgres/Supabase):**
   - *Rejected:* Introduces a second hosted service, separate credentials/billing, and heavy C++ HTTP/TLS client libraries.

---

## 4. Technical Architecture

### 4.1 Pure C++20 Crypto Utilities (`net/crypto.hpp`, `net/crypto.cpp`)
Lives in `edgecase_net` (links `bcrypt` alongside `ws2_32` on `WIN32`; uses `/dev/urandom` on POSIX):
- `using Bytes16 = std::array<uint8_t, 16>;`
- `using Bytes32 = std::array<uint8_t, 32>;`
- `inline constexpr uint32_t kPbkdf2Iterations = 10000u;`
- `[[nodiscard]] Bytes32 sha256(const uint8_t* data, std::size_t len) noexcept;`
- `[[nodiscard]] Bytes32 hmac_sha256(const uint8_t* key, std::size_t key_len, const uint8_t* msg, std::size_t msg_len) noexcept;`
- `[[nodiscard]] Bytes32 pbkdf2_hmac_sha256(std::string_view password, const Bytes16& salt, uint32_t iterations = kPbkdf2Iterations) noexcept;`
- `[[nodiscard]] bool ct_equal_32(const Bytes32& a, const Bytes32& b) noexcept;` (constant-time comparison).
- `[[nodiscard]] bool random_bytes(uint8_t* dst, std::size_t len) noexcept;`
- `[[nodiscard]] std::string to_hex(const uint8_t* data, std::size_t len);` and `[[nodiscard]] bool from_hex(std::string_view hex, uint8_t* dst, std::size_t len) noexcept;`
- `[[nodiscard]] bool is_valid_username(std::string_view name) noexcept;` (`3..20` chars, `[A-Za-z0-9_-]`) and `[[nodiscard]] std::string lowercase_ascii(std::string_view s);`.

### 4.2 Account, Match History & Pairwise ELO Store (`net/account_store.hpp`, `net/account_store.cpp`)
Lives in `edgecase_net` (zero external dependencies):
- Constants: `kDefaultElo = 1000`, `kMinElo = 100`, `kMaxElo = 9999`, `kEloKFactor = 32.0`, `kMaxStoredMatches = 500u`.
- `struct AccountRecord`:
  - `uint32_t account_id{0u};`
  - `std::string username;` (display case)
  - `Bytes16 salt{};`
  - `Bytes32 verifier{};` (`PBKDF2-HMAC-SHA256(password, salt, 10000)`)
  - `Bytes32 token_hash{};` (`SHA256(session_token)`, all-zero if none)
  - `int32_t elo{kDefaultElo};`
  - `uint32_t wins{0u}, losses{0u}, draws{0u}, matches_played{0u};`
  - `std::array<uint32_t, sim::kCharacterCount> char_picks{};`
  - Helper `[[nodiscard]] uint8_t favorite_character() const noexcept` (highest `char_picks` index, ties go to lowest index).
- `struct MatchHistorySlot`: `uint32_t account_id{0u}`, `std::string username{}`, `uint8_t character_id{0u}`, `uint8_t placement{1u}`, `int32_t elo_before{1000}`, `int16_t elo_delta{0}`, `uint8_t remaining_stocks{0u}`.
- `struct MatchHistoryRecord`: `uint64_t match_seq{0u}`, `uint64_t timestamp_unix_s{0u}`, `uint8_t stage_id{0u}`, `uint8_t stocks{4u}`, `uint8_t ranked{1u}`, `uint8_t player_count{0u}`, `uint8_t winner_slot{kDrawWinnerSlot}`, `uint32_t final_frame{0u}`, `std::array<MatchHistorySlot, sim::kMaxPlayers> slots{}`.
- **Pairwise 2–6P ELO Calculator:**
  - `[[nodiscard]] std::array<int16_t, sim::kMaxPlayers> compute_pairwise_elo_deltas(uint8_t player_count, const std::array<int32_t, sim::kMaxPlayers>& ratings, const std::array<uint8_t, sim::kMaxPlayers>& placements) noexcept;`
  - For each `i in 0..N-1`:
    - `sum = 0.0`; for each `j != i`: `E = 1.0 / (1.0 + std::pow(10.0, (ratings[j] - ratings[i]) / 400.0))`; `S = (placements[i] < placements[j]) ? 1.0 : (placements[i] == placements[j] ? 0.5 : 0.0)`; `sum += (S - E)`.
    - `delta[i] = static_cast<int16_t>(std::lround((32.0 / static_cast<double>(N - 1)) * sum))`.
- `class AccountStore`:
  - `bool init(std::string_view data_dir)` (empty = pure in-memory mode; non-empty = `create_directories`, loads `accounts.tsv` & `matches.tsv` if present, tolerating missing files on first run).
  - `bool register_account(std::string_view username, const Bytes16& salt, const Bytes32& verifier, AccountRecord& out_acc, Bytes32& out_session_token, std::string& out_error)` (checks username validity + case-insensitive uniqueness, generates random `session_token`, stores `sha256(token)`, saves atomically).
  - `const AccountRecord* find_by_username(std::string_view username) const noexcept;`
  - `const AccountRecord* find_by_id(uint32_t account_id) const noexcept;`
  - `bool issue_new_token(uint32_t account_id, Bytes32& out_session_token);` (for password challenge-response login; saves atomically).
  - `const AccountRecord* verify_token(std::string_view username, const Bytes32& token) const noexcept;`
  - `bool record_completed_match(const MatchRecordInput& input, MatchRatedBroadcastData& out_rated);`:
    - Always appends a bounded `MatchHistoryRecord` (ring of `500`) and updates `char_picks[char_id]++` for signed-in participants, flushing `accounts.tsv` & `matches.tsv` atomically via `.tmp` + `rename` with Windows replace fallback.
    - **Competitive stats (`elo`, `wins`, `losses`, `draws`, `matches_played`) update strictly on `ranked == 1` matches** so casual/guest rooms can never pad Leaderboard W-L-D or Win % (casual matches still appear in `Recent Matches` tagged `CASUAL` with `elo_delta = 0`).
    - **W-L-D tie semantics (including 3–6P simultaneous final KOs such as `[1, 1, 3, 4]`):** Count slots with `placement == 1`: if exactly `1` slot has `placement == 1`, that winner gets `wins++` and all others get `losses++`; if `>= 2` slots tie for `placement == 1`, those tied 1st-place slots get `draws++` and strictly lower-placed slots (`placement > 1`) get `losses++`. Pairwise ELO computes exact `0.5` on ties and `1.0`/`0.0` on strict rank order, clamping `elo` to `[100, 9999]`.
  - `std::vector<LeaderboardEntry> top_leaderboard(std::size_t max_entries = 16u) const;` (sorted by `elo DESC`, then `wins DESC`, then `account_id ASC`).
  - `bool get_profile(std::string_view username, ProfileSummary& out_profile, std::vector<RecentMatchSummary>& out_recent, std::size_t max_recent = 10u) const;` (computes global rank `1..M`, stats, favorite character, and up to `10` most recent matches involving that account).

### 4.3 Protocol Version 2 (`net/protocol.hpp`, `net/protocol.cpp`)
Bump `kProtocolVersion = 2u` (explicitly rejecting v1 clients cleanly). All datagrams remain `<= kMaxDatagramBytes = 1200`, little-endian, bounds-checked:
- **New `ErrorCode` values:** `AccountRequired = 11`, `AuthFailed = 12`, `UsernameTaken = 13`, `InvalidUsername = 14`.
- **New `MsgType` values (26..35):**
  - `AuthRegisterReq` (`req_id`, `username`, `salt[16]`, `verifier[32]`, `rules_checksum`)
  - `AuthChallengeReq` (`req_id`, `username`) → `AuthChallengeResp` (`req_id`, `found_u8`, `salt[16]`, `nonce[16]`, `error_msg`)
  - `AuthLoginReq` (`req_id`, `username`, `proof[32]`, `rules_checksum`)
  - `AuthTokenLoginReq` (`req_id`, `username`, `token[32]`, `rules_checksum`)
  - `AuthResultResp` (`req_id`, `ok_u8`, `error_code`, `client_id`, `account_id`, `elo_i32`, `wins_u32`, `losses_u32`, `draws_u32`, `is_guest_u8`, `username`, `has_token_u8`, `session_token[32]`, `motd`, `error_msg`)
  - `MatchRated` (`room_id`, `match_id`, `ranked_u8`, `consensus_ok_u8`, `slot_count_u8`, `MatchRatedSlot[6]`: `slot_index`, `account_id`, `elo_before_i32`, `elo_after_i32`, `elo_delta_i16`)
  - `LeaderboardReq` (`client_id`, `req_id`) → `LeaderboardResp` (`req_id`, `total_accounts_u32`, `LeaderboardEntry[0..16]`: `rank_u16`, `username`, `elo_i32`, `wins_u32`, `losses_u32`, `draws_u32`, `favorite_char_u8`)
  - `ProfileReq` (`client_id`, `req_id`, `target_username`) → `ProfileResp` (`req_id`, `found_u8`, `username`, `elo_i32`, `rank_u32`, `wins_u32`, `losses_u32`, `draws_u32`, `favorite_char_u8`, `RecentMatchSummary[0..10]`: `match_seq_u32`, `stage_id_u8`, `player_count_u8`, `ranked_u8`, `placement_u8`, `character_id_u8`, `elo_delta_i16`, `winner_name`)
- **Minimal Extensions to Existing Messages:**
  - `RoomSummary`, `CreateRoomReqMsg`, `RoomSettingsReqMsg`, `RoomSnapshotMsg`, `MatchStartMsg`: add `uint8_t ranked{0u}` (`0` = Casual/Unranked, `1` = Ranked ELO).
  - `LobbyMemberInfo`: add `uint32_t account_id{0u}`, `int32_t elo{1000}`, `uint8_t is_guest{1u}`.
  - `MatchEndReqMsg`: add `uint8_t player_count{0u}`, `std::array<uint8_t, 6> placements{}`, `std::array<uint8_t, 6> remaining_stocks{}`.

### 4.4 `OnlineServer` Auth, Ranked Gating & Consensus (`net/online_server.hpp/.cpp`)
- `OnlineServerConfig` adds `std::string data_dir{}` (empty = in-memory; `server/main.cpp` defaults `--data-dir server_data`).
- Owns `AccountStore store_` + pending auth challenge map keyed by `(src_addr, username_lower)` (expires after `30 s`, capped at `256` entries to prevent DoS!).
- **Single Active Session Per Account:** When an account authenticates (`AuthRegisterReq`, `AuthLoginReq`, or `AuthTokenLoginReq`), if another `ClientRecord` is already connected with the same `account_id` (e.g., stale crashed client), cleanly remove that stale client from any room and erase it before binding the new `client_id`.
- **Ranked Room Enforcement:**
  - `CreateRoomReq(ranked = 1)` requires `c->account_id != 0` (else `ErrorCode::AccountRequired`) AND `req.rules_checksum == sim::checksum_rules(sim::SimRules::defaults())` (else `ErrorCode::RulesMismatch` — Ranked rooms enforce official default rules so local Studio tweaks can't skew the global leaderboard; Casual/Unranked rooms allow any matching custom `data/` ruleset).
  - `JoinRoomReq` into a `room.ranked == 1` room requires `c->account_id != 0` (else `ErrorCode::AccountRequired`) and matching `rules_checksum`.
  - `RoomSettingsReq(ranked = 1)` requires every current room member to have `account_id != 0` AND `room.rules_checksum == sim::checksum_rules(sim::SimRules::defaults())` (else rejects with `ErrorResp`).
- **Multi-Peer Match End Consensus & Deadline State Machine:**
  - Each `RoomRecord` tracks `std::vector<MatchEndSubmission>` for the active `match_id`, `uint64_t consensus_deadline_ms{0u}`, `bool match_rated_committed{false}`, and `MatchRatedMsg last_match_rated{}`.
  - First valid `MatchEndReq` from a participant in `active_match.slots` transitions `room.in_match = 0`, sets `in_results = 1`, opens `post_match_relay_grace_until_ms = now_ms + cfg_.post_match_relay_grace_ms`, starts `consensus_deadline_ms = now_ms + 3000u` (3 s), broadcasts `RoomSnapshot`, and records that client's submission.
  - Note on grace-tail departures: clicking **Return to Lobby** (`ReturnToLobbyReq`) does **not** clear `post_match_relay_grace_until_ms` or interrupt consensus; only explicitly leaving the room or timing out (`remove_client_from_room`) preserves 3.1's deadlock guard (clearing grace + broadcasting `PeerDisconnected` to any still-`InMatch` peers).
  - Each subsequent participant's `MatchEndReq` for `room.match_id` while `!match_rated_committed` is deduplicated per `client_id`.
    - As soon as `>= 2` distinct participants in `active_match.slots` agree on identical `(winner_slot, final_frame, final_checksum, placements[0..N-1])`:
      - Marks `match_rated_committed = true`, `consensus_deadline_ms = 0`.
      - Calls `store_.record_completed_match(...)` (`consensus_ok = 1`; updates ELO & W-L-D if `room.ranked == 1` and all match slots have valid distinct `account_id != 0`; records casual history with `elo_delta = 0` otherwise).
      - Updates each connected member's `ClientRecord::elo` from `store_`, bumps `room.revision++`, stores `room.last_match_rated`, and broadcasts `MatchRated` + fresh `RoomSnapshot`.
    - If all `N` participants have submitted and NO tuple reached `>= 2` (e.g., 2P desync mismatch), OR `tick_timeouts_and_retries(now_ms)` passes `consensus_deadline_ms`:
      - Marks `match_rated_committed = true`, `consensus_deadline_ms = 0`, records NO ELO change, stores `MatchRated(consensus_ok = 0)`, and broadcasts `MatchRated(consensus_ok = 0)` to all room members so the UI exits `"Verifying..."` cleanly (`"Match Unverified"`).
    - If a client retries `MatchEndReq` after `match_rated_committed == true` for that `match_id`, server immediately re-sends `room.last_match_rated` so dropped `MatchRated` datagrams self-heal automatically!
  - If the match aborts via `PeerDisconnected` mid-match before consensus, no ELO is awarded.
- **Server CLI (`server/main.cpp`):** Add `--data-dir <path>` (default `"server_data"`).

### 4.5 `OnlineClient` Auth State Machine, Leaderboard & Profile (`net/online_client.hpp/.cpp`)
- Auth connect entry points (all go through the existing reliable 250 ms retry slot):
  - `connect_guest(server_addr, player_name, rules_checksum, now_ms)` (existing `Hello` flow)
  - `connect_register(server_addr, username, password, rules_checksum, now_ms)` (generates random `salt[16]`, computes `PBKDF2`, sends `AuthRegisterReq`)
  - `connect_login(server_addr, username, password, rules_checksum, now_ms)` (caches password only in RAM during the 2-step handshake, sends `AuthChallengeReq` → on `AuthChallengeResp`, computes `PBKDF2(pw, salt)` + `HMAC(verifier, nonce)`, wipes temp password string, sends `AuthLoginReq`!)
  - `connect_with_token(server_addr, username, token, rules_checksum, now_ms)` (sends `AuthTokenLoginReq`)
- Exposes authenticated identity getters: `is_guest()`, `account_id()`, `elo()`, `wins()`, `losses()`, `draws()`, `consume_issued_session_token(std::string& out_username, Bytes32& out_token)`.
- Adds `request_leaderboard(now_ms)`, `request_profile(std::string_view target_username, now_ms)`, `leaderboard()`, `total_accounts()`, `profile()`, `recent_matches()`, and `match_rated_for(uint32_t room_id, uint32_t match_id)`.
- `report_match_end(...)` accepts the full `placements[6]` & `remaining_stocks[6]` arrays from `SessionController::match_result()` and retries reliably until `RoomSnapshot` confirms `in_match == 0` AND (for `ranked == 1` rooms) either `MatchRated` arrives or retries expire!

### 4.6 Battle.net UI & Config Updates (`app/online_config.*`, `app/online_ui.*`)
- **`OnlineConfig` (`edgecase_online.json`):** Adds `auth_username`, `auth_token_hex` (64-char hex; empty if signed out/guest), `auth_token_server` (the exact server address that issued the token — Quick Sign In / `AuthTokenLoginReq` only fires when `server_address == auth_token_server` so a bearer token is never leaked to a different server!), and `prefer_guest` (`false` by default). Plaintext password is NEVER persisted to JSON.
- **Battle.net Top Header Card (`app/online_ui.cpp`):**
  - When `Disconnected`: compact inline mode pills (`Sign In` | `Register` | `Guest`), Server input, Username input, Password input (hidden in `Guest` mode), and Signal Orange CTA (`Sign In` / `Create Account` / `Connect as Guest`). If a saved `auth_token_hex` exists for `auth_username`, shows a one-click **`Quick Sign In (<user>)`** Signal Orange button!
  - When connected: displays Username + **`1042 ELO`** warm amber badge (or muted **`GUEST`** badge) + live RTT pill + **`Sign Out`** (clears saved token on explicit Sign Out) / **`Disconnect`** button.
- **Battle.net Browser Tab Bar (`InBrowser`):**
  - Tab 1: **`Open Games`** (table adds `Mode` pill `RANKED`/`CASUAL`; Host New Game adds **`Ranked (ELO)`** checkbox, default ON for accounts, disabled with tooltip for Guests).
  - Tab 2: **`Leaderboard`** (`Refresh` button + Obsidian table: `#`, `Player`, `ELO`, `W-L-D`, `Win %`, `Main` fighter; highlights local player row in Warm Amber).
  - Tab 3: **`Profile & History`** (top summary card: Username, Global Rank `#N`, oversized `Display 28px` ELO, W-L-D, Win %, Main fighter; bottom `RECENT MATCHES` table: `#`, `Mode`, `Result / Place`, `Stage`, `Fighter`, `Winner`, `ELO Delta` in Emerald/Crimson).
- **Pre-Match Lobby & Match Results Overlay:**
  - Lobby header displays `RANKED (ELO)` orange pill or `CASUAL` muted pill (host can toggle if no guests present); each member row displays their `ELO` badge (`1024 ELO` or `GUEST`) beside their ping & ready pills.
  - Match Results table adds an `ELO` column showing `1000 → 1016 (+16)` / `1000 → 984 (-16)` once `MatchRated(consensus_ok = 1)` arrives, `"Unverified"` if `consensus_ok = 0`, `"Verifying..."` briefly during consensus, or `"Unranked"` for casual & local matches.

### 4.7 Cloud Deploy Updates (`deploy/Dockerfile`, `deploy/fly.toml`, `docs/hosting-server.md`)
- `deploy/Dockerfile`: create `/data`, declare `VOLUME ["/data"]`, default `CMD ["--port", "7777", "--data-dir", "/data"]`.
- `deploy/fly.toml`: pass `--data-dir /data` and document `[mounts] source = "edgecase_data" destination = "/data"` (`1 GB` volume stays ~\$0.15/mo inside the \$5/mo Fly.io allowance).
- `docs/hosting-server.md`: document persistent `--data-dir` on Localhost, Oracle Always Free (`/var/lib/edgecase`), and Fly.io Volumes.

---

## 5. Verification & Exit Gate

1. **Crypto & ELO Unit Tests (`edgecase_online_tests` in CTest):**
   - Official RFC 6234 (SHA-256), RFC 4231 (HMAC-SHA256), and RFC 6070 (PBKDF2-HMAC-SHA256) test vectors + constant-time equality + OS `random_bytes` entropy sanity.
   - Pairwise ELO tests: 1v1 equal/upset/draw, 6P FFA symmetry/ordering/simultaneous-KO ties, floor clamping (`>= 100`).
   - `AccountStore` persistence test: register accounts, reject duplicate case-insensitive usernames, verify password challenge & token login, record ranked & unranked matches, destroy and reload `AccountStore` from temp `--data-dir` and assert exact ELO, W-L-D, favorite character, leaderboard rank, and recent match history survival.
2. **End-to-End Live UDP Auth, Ranked Gating, Consensus & Leaderboard Tests (`edgecase_online_tests`):**
   - Register 2 accounts over real `127.0.0.1` UDP, sign out, re-login via challenge-response password (wrong password rejected with `AuthFailed`), re-login via saved `session_token`, verify stale double-login kicks prior session.
   - Verify Guest is blocked from creating/joining Ranked rooms (`ErrorCode::AccountRequired`) while allowed in Casual rooms.
   - Run a live UDP 2P Ranked match to completion: verify a **single** client's `MatchEndReq` does NOT commit ELO until the 2nd peer reports matching `(winner_slot, final_frame, final_checksum, placements)`, verify mismatched report does NOT award ELO, and once consensus succeeds, verify both clients receive `MatchRated` with exact `+16`/`-16`, `LeaderboardReq` returns updated ranks, and `ProfileReq` returns the recorded match!
   - Restart `OnlineServer` against the same temp `--data-dir` and verify accounts, tokens, ELO, and leaderboard persist across restart!
3. **4-Config Build & Regression Gate:**
   - Debug Studio (`STUDIO=ON`), Release Studio (`STUDIO=ON`), Release Player Client (`STUDIO=OFF`), and Release Headless Server-Only (`APP=OFF`) all compile with **0 warnings**.
   - All `8/8` CTest suites PASS (Debug & Release); `online_tests` PASS in `APP=OFF`.
   - `--smoke-test-frames 60` passes bit-exact (`chk=0x982B3902D5DF46CE`, `rollbacks=2`, `desyncs=0`, `gl_err=0`).
   - `sim/` untouched (`HYGIENE_CLEAN`).

---

## 6. Left to the Builder

- Exact TSV escaping format and header magic inside `accounts.tsv` / `matches.tsv`.
- Exact ImGui column widths and widget layout inside the new Leaderboard and Profile tabs (following `docs/design-guide.md`).
- Exact password wiping helper (`volatile` zeroing) and challenge table eviction policy on `OnlineServer`.

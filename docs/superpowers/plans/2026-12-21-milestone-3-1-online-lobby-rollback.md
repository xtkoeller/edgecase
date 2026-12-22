# Edgecase Milestone 3.1 (Battle.net Lobby Server, Server Browser & Live 2–6P UDP Rollback Netplay) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Build a zero-dependency C++20 single-socket UDP lobby/relay server (`edgecase_server`), an in-game Battle.net Server Browser & Pre-Match Lobby UI, live 2–6P UDP rollback netplay with symmetric GGPO clock pacing and confirmed Match Results/Rematch, and ready-to-deploy Docker/Fly.io/Oracle Free hosting artifacts.

**Architecture:** Extend `edgecase_net` with a cross-platform non-blocking `UdpSocket` (Winsock2 / POSIX), an explicit little-endian wire protocol (`net/protocol`), symmetric GGPO `local_frame_advantage` + per-frame `confirmed_state(frame)` on `RollbackSession`, and in-process testable `OnlineServer` and `OnlineClient` + `RelayTransport` (`ITransport`). Wire `SessionMode::OnlineMatch` + sequential confirmed-frame `MatchResult` tracking into `SessionController`, add selectable player colors & names to presentation, build the Obsidian/Orange Battle.net overlay (`app/online_ui`) + atomic `edgecase_online.json` persistence, and expose a headless `edgecase_server` CLI target (compilable with `-DEDGECASE_BUILD_APP=OFF`) alongside `deploy/Dockerfile`, `deploy/fly.toml`, and `docs/hosting-server.md`.

**Tech Stack:** C++20, CMake 3.20+, Winsock2 (`ws2_32`) / POSIX BSD Sockets, SDL3 (`release-3.2.30`), OpenGL 3.3 Core, Dear ImGui (`v1.91.9b`), `nlohmann/json` (`v3.12.0`), CTest.

**Spec:** [2026-12-21-milestone-3-1-online-lobby-rollback-design.md](file:///d:/EDGECASE/docs/superpowers/specs/2026-12-21-milestone-3-1-online-lobby-rollback-design.md)

## Global Constraints

- `sim/` MUST remain completely untouched (`sim/` stays `HYGIENE_CLEAN`).
- Zero new third-party C++ networking libraries (pure C++20 + OS sockets: `ws2_32` on Windows, POSIX sockets on Linux/macOS).
- All 4 build configurations MUST compile with **0 warnings** under MSVC `/W4 /permissive- /utf-8` (and stay portable for Linux GCC/Clang `-Wall -Wextra -Wpedantic`):
  - Debug Studio (`-DEDGECASE_BUILD_STUDIO=ON`)
  - Release Studio (`-DEDGECASE_BUILD_STUDIO=ON`)
  - Release Player Client (`-DEDGECASE_BUILD_STUDIO=OFF`)
  - Release Server-Only (`-DEDGECASE_BUILD_APP=OFF`)
- `--smoke-test-frames 60` MUST exit `0` with identical bit-exact checksum `chk=0x982B3902D5DF46CE`, `rollbacks=2`, `desyncs=0`, `gl_err=0` across Debug Studio, Release Studio, and Release Player Client.
- Wire packets MUST use explicit little-endian serialization (no raw struct `memcpy`), strict bounds checking, `kMaxDatagramBytes = 1200`, and `sizeof(net::InputPacket) == 56` with all 4 `static_assert`s preserved.

## Review Focus

1. **Symmetric GGPO clock pacing & zero false slowdown at 67–100 ms RTT:** Two synchronized peers at 100 ms RTT must compute `symmetric_frame_advantage() == 0` (full 60 Hz), while a peer 3+ frames ahead computes positive advantage and gently slows until centered (pinned in Task 1).
2. **Burst-safe confirmed match-over & simultaneous double-KO draw:** Burst packet delivery advancing `last_synced_state_frame()` across multiple frames must scan every confirmed frame sequentially so all 6 peers record identical `final_frame`, `final_checksum`, and KO placement order; simultaneous last-stock KOs yield `kDrawWinnerSlot` (`0xFF`) without phantom rollback victories (pinned in Task 1 & Task 3).
3. **Malformed UDP datagrams, spoofed relay packets & Windows `SIO_UDP_CONNRESET`:** Truncated, wrong-magic, wrong-version, oversized (`> 1200 B`), or spoofed-`sender_player` datagrams must be safely rejected/overwritten without crashing `OnlineServer` or corrupting any peer's `RollbackSession`, and Windows `UdpSocket` must disable `SIO_UDP_CONNRESET` (pinned in Task 1 & Task 2).
4. **Mid-match disconnect recovery & Post-Match Results rematch gating:** Dropping a peer mid-match must time out (`PeerDisconnected`) and drop surviving peers cleanly back to `InLobby` (never deadlocking in `WaitingForPeers`), while normal match completion must keep players in `PostMatch` Results until they click **Return to Lobby** and block `StartMatchReq` until every member has `in_results == 0` and all non-host members are `ready == 1` (pinned in Task 2 & Task 4).
5. **Online ruleset parity, Studio lockout & 4-config build parity:** Studio users with local physics/anim edits must never silently desync friends (`Use Default Online Rules`, `rules_checksum` mismatch rejection, and live pause/scrub/Studio lockout during `OnlineMatch`), and `EDGECASE_BUILD_STUDIO=OFF` + `EDGECASE_BUILD_APP=OFF` must compile cleanly with 0 warnings (pinned in Task 2, Task 3, & Task 4).

---

### Task 1: Cross-Platform `UdpSocket`, Little-Endian Wire Protocol & Symmetric GGPO `RollbackSession` Additions

**Files:**
- Create: `net/udp_socket.hpp`, `net/udp_socket.cpp`, `net/protocol.hpp`, `net/protocol.cpp`, `tests/test_online.cpp`
- Modify: `net/transport.hpp:18-35`, `net/rollback.hpp:54-109`, `net/rollback.cpp:52-83,159-231,322-371`, `CMakeLists.txt:26-78`

**Interfaces:**
- Consumes: `sim/input.hpp`, `sim/state.hpp`, `net/transport.hpp`, `net/rollback.hpp`
- Produces (`namespace edgecase::net`):
  - `net/udp_socket.hpp`:
    - `inline constexpr uint16_t kDefaultServerPort = 7777u;`
    - `struct NetAddress { uint32_t ipv4_host{0}; uint16_t port{0}; [[nodiscard]] bool is_valid() const noexcept; [[nodiscard]] std::string to_string() const; bool operator==(const NetAddress&) const noexcept = default; };`
    - `[[nodiscard]] bool parse_host_port(std::string_view text, std::string& out_host, uint16_t& out_port, uint16_t default_port = kDefaultServerPort);`
    - `[[nodiscard]] bool resolve_ipv4(std::string_view host, uint16_t port, NetAddress& out_addr);`
    - `[[nodiscard]] uint64_t steady_now_ms() noexcept;`
    - `class UdpSocket` (movable, non-copyable): `bool bind(uint16_t port, std::string_view bind_host = "")`, `void close() noexcept`, `[[nodiscard]] bool is_open() const noexcept`, `[[nodiscard]] uint16_t local_port() const noexcept`, `bool send_to(const NetAddress& dst, const uint8_t* data, std::size_t len)`, `bool recv_from(NetAddress& out_src, uint8_t* buf, std::size_t cap, std::size_t& out_len)`.
  - `net/protocol.hpp`:
    - Constants: `kProtocolVersion = 1u`, `kMaxDatagramBytes = 1200u`, `kMaxPlayerNameLen = 20u`, `kMaxRoomNameLen = 28u`, `kMaxChatTextLen = 96u`, `kMaxRoomsPerList = 16u`, `kDrawWinnerSlot = 0xFFu`.
    - `enum class MsgType : uint8_t` (all 17 message pairs from Spec §4.2: `Ping`, `Pong`, `Hello`, `Welcome`, `Heartbeat`, `HeartbeatAck`, `ListRoomsReq`, `RoomListResp`, `CreateRoomReq`, `JoinRoomReq`, `LeaveRoomReq`, `RoomLeftAck`, `LobbyMemberUpdateReq`, `RoomSettingsReq`, `LobbyChatReq`, `LobbyChatMsg`, `StartMatchReq`, `MatchStart`, `MatchStartAck`, `RelayInput`, `PeerDisconnected`, `MatchEndReq`, `ReturnToLobbyReq`, `RoomSnapshot`, `ErrorResp`).
    - `enum class ErrorCode : uint8_t { Ok, InvalidRequest, RoomNotFound, RoomFull, RoomInMatch, WrongPassword, RulesMismatch, NotHost, NotReady, ServerFull, ProtocolMismatch }`.
    - Wire payload structs (`RoomSummary`, `LobbyMemberInfo`, `RoomSnapshotMsg`, `MatchStartSlot`, `MatchStartMsg`, `RelayInputMsg`, etc.), `uint64_t hash_room_password(std::string_view pass) noexcept`, `std::string sanitize_wire_text(std::string_view text, std::size_t max_len)`, `bool peek_header(const uint8_t* data, std::size_t len, MsgType& out_type) noexcept`, and explicit `encode_*` / `decode_*` functions for every message type.
  - `net/transport.hpp`: `InputPacket` replaces `std::array<uint8_t, 2> _pad{0, 0}` with `int8_t local_frame_advantage{0}; uint8_t _pad{0};` (`sizeof == 56` preserved).
  - `net/rollback.hpp`:
    - `[[nodiscard]] const sim::GameState* confirmed_state(uint32_t state_frame) const noexcept;`
    - `[[nodiscard]] int32_t symmetric_frame_advantage() const noexcept;`

- [ ] **Step 1: Write failing tests in `tests/test_online.cpp` and register `edgecase_online_tests` in `CMakeLists.txt`**

Add `tests/test_online.cpp` with:
1. `test_protocol_roundtrip_and_bounds` *(Review Focus #3)*: encode/decode every message type (`Hello`, `Welcome`, `RoomListResp`, `CreateRoomReq`, `JoinRoomReq`, `RoomSnapshotMsg` with `in_results`, `MatchStartMsg`, `RelayInputMsg` with `local_frame_advantage`, `MatchEndReq` with `0xFF`, `PeerDisconnected`, `ErrorResp`), assert exact field equality and `size <= kMaxDatagramBytes`, and verify truncated, wrong-magic, wrong-version, and oversized buffers return `false`.
2. `test_udp_socket_loopback_and_bind` *(Review Focus #3)*: test `parse_host_port` (`"127.0.0.1:7777"`, `"edgecase.fly.dev"`, `"localhost:8888"`, invalid port rejection), `resolve_ipv4("localhost", ...)`, bind two ephemeral `UdpSocket`s (`bind(0, "127.0.0.1")`), verify non-blocking empty `recv_from == false`, and round-trip datagrams both ways.
3. `test_symmetric_ggpo_pacing_and_confirmed_state_ring` *(Review Focus #1 & #2)*: run two `RollbackSession`s over `LoopbackNetwork` at 100 ms RTT (`one_way_latency_ms = 50`, `input_delay = 2`) in lockstep for 60 frames and assert `symmetric_frame_advantage() == 0` on both peers; then advance Peer 0 by 4 extra frames ahead of Peer 1 and assert Peer 0 reports `symmetric_frame_advantage() >= 2` while Peer 1 reports `<= 0`; also hold packets for 4 frames then release in a burst and verify `confirmed_state(f)` returns non-null exact states for every newly confirmed frame `f` in the burst.

- [ ] **Step 2: Build `edgecase_online_tests` to verify RED**

Run: `cmake -S d:\EDGECASE -B d:\EDGECASE\build; cmake --build d:\EDGECASE\build --config Debug --target edgecase_online_tests -- /m`
Expected: FAIL (missing `net/udp_socket.hpp` and `net/protocol.hpp`).

- [ ] **Step 3: Implement `net/udp_socket.hpp/.cpp`, `net/protocol.hpp/.cpp`, and `net/transport.hpp` + `net/rollback.hpp/.cpp` additions**

- Link `ws2_32` privately on `WIN32` in `edgecase_net` (`CMakeLists.txt`).
- Implement `UdpSocket` with refcounted `WinsockGuard`, `getaddrinfo` bind/resolve supporting empty (`INADDR_ANY`), `"127.0.0.1"`, and DNS names (`"fly-global-services"`), non-blocking I/O, 256 KB buffers, and Windows `SIO_UDP_CONNRESET` disabled via `WSAIoctl`.
- Implement `ByteWriter` / `ByteReader` and all explicit little-endian `encode_*` / `decode_*` routines in `net/protocol.cpp`.
- Add `local_frame_advantage` to `InputPacket`, and `confirmed_state(uint32_t)` + `symmetric_frame_advantage()` to `RollbackSession`.

- [ ] **Step 4: Build & run `online_tests` and `rollback_tests` to verify GREEN**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_online_tests edgecase_rollback_tests -- /m; if ($LASTEXITCODE -eq 0) { ctest --test-dir d:\EDGECASE\build -C Debug -R "online_tests|rollback_tests" --output-on-failure }`
Expected: PASS, 0 compiler warnings.

- [ ] **Step 5: Commit**

```powershell
git add CMakeLists.txt net/udp_socket.hpp net/udp_socket.cpp net/protocol.hpp net/protocol.cpp net/transport.hpp net/rollback.hpp net/rollback.cpp tests/test_online.cpp
git commit -m "feat(net): add cross-platform UdpSocket, little-endian wire protocol, and symmetric GGPO pacing"
```

---

### Task 2: `OnlineServer`, `OnlineClient` + `RelayTransport`, Headless `edgecase_server` Binary & Cloud Deploy Kit

**Files:**
- Create: `net/online_server.hpp`, `net/online_server.cpp`, `net/online_client.hpp`, `net/online_client.cpp`, `server/main.cpp`, `deploy/Dockerfile`, `deploy/fly.toml`, `docs/hosting-server.md`
- Modify: `CMakeLists.txt`, `tests/test_online.cpp`

**Interfaces:**
- Consumes: Task 1's `net/udp_socket.hpp`, `net/protocol.hpp`, `net/rollback.hpp`
- Produces (`namespace edgecase::net`):
  - `struct OnlineServerConfig { uint16_t port{kDefaultServerPort}; std::string bind_host{}; std::string motd{"Edgecase Online Server"}; uint32_t max_rooms{32u}; uint64_t client_timeout_ms{10000u}; uint64_t post_match_relay_grace_ms{2000u}; };`
  - `class OnlineServer`: `bool start(const OnlineServerConfig& cfg)`, `void stop() noexcept`, `void poll_once(uint64_t now_ms)`, `[[nodiscard]] uint16_t bound_port() const noexcept`, `[[nodiscard]] std::size_t client_count() const noexcept`, `[[nodiscard]] std::size_t room_count() const noexcept`.
  - `enum class OnlineClientState : uint8_t { Disconnected, Connecting, InBrowser, InLobby, InMatch, PostMatch };`
  - `struct LobbyChatEntry { uint32_t sender_client_id{0}; std::string sender_name{}; std::string text{}; };`
  - `class OnlineClient`:
    - `bool connect(std::string_view server_addr, std::string_view player_name, uint64_t rules_checksum, uint64_t now_ms)`
    - `void disconnect() noexcept`
    - `void set_rules_checksum(uint64_t rules_checksum) noexcept`
    - `void poll(uint64_t now_ms)` (pumps UDP socket, retransmits pending control request every 250 ms, sends heartbeats & pings, queues incoming `RelayInput` packets)
    - Browser/Lobby actions: `request_room_list(uint64_t now_ms)`, `create_room(...)`, `join_room(uint32_t room_id, std::string_view password, uint64_t now_ms)`, `leave_room(uint64_t now_ms)`, `update_member(uint8_t char_id, uint8_t color_slot, bool ready, uint64_t now_ms)`, `update_room_settings(uint8_t stage_id, uint8_t stocks, uint8_t max_players, uint8_t input_delay, uint64_t now_ms)`, `send_chat(std::string_view text, uint64_t now_ms)`, `request_start_match(uint64_t now_ms)`, `report_match_end(uint8_t winner_slot, uint32_t final_frame, uint64_t final_checksum, uint64_t now_ms)`, `return_to_lobby(uint64_t now_ms)`
    - State getters: `state()`, `client_id()`, `ping_ms()`, `motd()`, `last_error()`, `clear_last_error()`, `rooms()`, `current_room()`, `chat_log()`, `active_match()`, `consume_match_start_event(MatchStartMsg& out)`, `consume_peer_disconnected_event(std::string& out_reason)`, `relay_transport()` (returns `ITransport*`), `local_match_slot()`.
  - Headless CMake executable target `edgecase_server` (built unconditionally even when `-DEDGECASE_BUILD_APP=OFF`).

- [ ] **Step 1: Write failing live-UDP tests in `tests/test_online.cpp`**

Add 3 end-to-end integration tests over real `127.0.0.1` ephemeral UDP sockets:
1. `test_server_lobby_lifecycle_rules_mismatch_and_host_migration` *(Review Focus #3, #4, #5)*: start `OnlineServer` on port `0`, connect 3 `OnlineClient`s, create passworded room, verify `ListRoomsReq` lists it, reject wrong password (`ErrorCode::WrongPassword`), reject mismatched `rules_checksum` (`ErrorCode::RulesMismatch`), join valid clients, verify distinct auto-assigned color slots, update fighter/color/ready, verify host `RoomSettingsReq` resets guest `ready`, verify lobby chat broadcast, verify host leave promotes next member, and verify garbage/spoofed UDP packets don't disrupt the server.
2. `test_live_udp_6p_rollback_match_and_rematch` *(Review Focus #2, #4)*: start `OnlineServer` + 6 `OnlineClient`s on `127.0.0.1`, ready up, start a 6-player 1-stock match (`input_delay = 2`), drive 6 real `RollbackSession`s through `RelayTransport` until 600 frames elapse (or KO completes), assert **0 desyncs**, **bit-exact identical `GameState` checksum across all 6 peers** at the latest common confirmed frame; then send `MatchEndReq`, verify `StartMatchReq` is rejected (`ErrorCode::NotReady`) while a peer is still in `PostMatch` (`in_results == 1`), have all 6 call `return_to_lobby()` and ready up, and verify a second rematch starts cleanly with incremented `match_id`.
3. `test_mid_match_disconnect_recovery` *(Review Focus #4)*: start `OnlineServer` (`client_timeout_ms = 500`) + 3 clients in a live match; stop polling/heartbeating Client 2, advance `now_ms` past timeout, verify Clients 0 and 1 receive `PeerDisconnected` and transition cleanly back to `InLobby` with `in_match == 0`.

- [ ] **Step 2: Build `edgecase_online_tests` to verify RED**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_online_tests -- /m`
Expected: FAIL (missing `net/online_server.hpp` and `net/online_client.hpp`).

- [ ] **Step 3: Implement `OnlineServer`, `OnlineClient` + `RelayTransport`, `server/main.cpp`, `deploy/Dockerfile`, `deploy/fly.toml`, and `docs/hosting-server.md`**

- Implement `OnlineServer` with zero-allocation `RelayInput` hot path (verifies sender client/address & overwrites `pkt.sender_player = sender.slot_index`, keeps relay forwarding open for `post_match_relay_grace_ms = 2000` after `MatchEndReq`), per-member `in_results` rematch gating, monotonic `revision_u32` snapshots, `MatchStart` re-broadcast until acked, and timeout/host migration.
- Implement `OnlineClient` with single-pending-request retry queue (`250 ms`, `8` retries), `500 ms` browser/lobby heartbeat, `1000 ms` match heartbeat, smoothed RTT, and `RelayTransport`.
- Implement `server/main.cpp` CLI (`--port`, `--bind`, `--motd`, `--max-rooms`, `SIGINT`/`SIGTERM` clean exit) and add `edgecase_server` target in `CMakeLists.txt`.
- Write `deploy/Dockerfile`, `deploy/fly.toml`, and `docs/hosting-server.md` (Localhost, Oracle Cloud Always Free, and Fly.io Free with dedicated IPv4 cost transparency).

- [ ] **Step 4: Build & run `online_tests` + verify headless `-DEDGECASE_BUILD_APP=OFF` server build**

Run:
```powershell
cmake --build d:\EDGECASE\build --config Debug --target edgecase_online_tests edgecase_server -- /m
if ($LASTEXITCODE -eq 0) { ctest --test-dir d:\EDGECASE\build -C Debug -R online_tests --output-on-failure }
```
Expected: PASS, 0 warnings.

- [ ] **Step 5: Commit**

```powershell
git add CMakeLists.txt net/online_server.hpp net/online_server.cpp net/online_client.hpp net/online_client.cpp server/main.cpp deploy/Dockerfile deploy/fly.toml docs/hosting-server.md tests/test_online.cpp
git commit -m "feat(net): add OnlineServer, OnlineClient, RelayTransport, edgecase_server binary, and cloud deploy kit"
```

---

### Task 3: `SessionController` Online Match Mode, Sequential Confirmed Match Results, Presentation Colors/Names & `OnlineConfig`

**Files:**
- Create: `app/online_config.hpp`, `app/online_config.cpp`
- Modify: `app/session_controller.hpp`, `app/session_controller.cpp`, `app/renderer.hpp`, `app/renderer.cpp`, `CMakeLists.txt`, `tests/test_lab_logic.cpp`, `tests/test_app_helpers.cpp`

**Interfaces:**
- Consumes: Task 1's `RollbackSession::confirmed_state(uint32_t)` & `symmetric_frame_advantage()`, `net::ITransport`, `net::kDrawWinnerSlot`
- Produces (`namespace edgecase::app`):
  - `SessionMode::OnlineMatch`
  - `struct MatchResult { bool match_over{false}; uint8_t winner_slot{net::kDrawWinnerSlot}; uint32_t final_frame{0}; uint64_t final_checksum{0}; uint8_t player_count{0}; std::array<uint8_t, sim::kMaxPlayers> placement{}; std::array<uint32_t, sim::kMaxPlayers> elimination_frame{}; std::array<uint8_t, sim::kMaxPlayers> remaining_stocks{}; std::array<float, sim::kMaxPlayers> final_damage_pct{}; };`
  - `struct OnlineMatchParams { uint8_t player_count{2}; uint8_t local_slot{0}; uint8_t starting_stocks{4}; uint8_t input_delay{2}; sim::StageId stage{sim::StageId::Arena}; uint32_t seed{0xED6ECA5Eu}; std::array<sim::CharacterId, sim::kMaxPlayers> roster{}; bool use_default_rules{true}; };`
  - `SessionController`: `start_online_match(const OnlineMatchParams& params, net::ITransport* transport)`, `end_online_match()`, `poll_online_network()`, `[[nodiscard]] net::StepStatus advance_online_tick(const sim::PlayerInput& local_input)`, `[[nodiscard]] int32_t online_frame_advantage() const noexcept`, `[[nodiscard]] uint8_t local_online_slot() const noexcept`, `[[nodiscard]] const MatchResult& match_result() const noexcept`, `void dismiss_local_match_result() noexcept`.
  - `struct MatchPresentationMeta { std::array<uint8_t, sim::kMaxPlayers> color_slots{0, 1, 2, 3, 4, 5}; std::array<std::string, sim::kMaxPlayers> player_names{}; bool use_player_names{false}; };` (`EditorVisualHighlights::player_color_slots` defaults `{0, 1, 2, 3, 4, 5}` so `TelemetryRenderer` uses `player_accent_color(color_slots[i])` without breaking any existing call site).
  - `app/online_config.hpp`: `struct OnlineConfig { std::string player_name{"Player"}; std::string server_address{...}; int preferred_character{0}; int preferred_color{0}; bool use_default_online_rules{true}; };` + atomic `load_online_config_file` / `save_online_config_file` + `sanitize_online_config`.

- [ ] **Step 1: Write failing tests in `tests/test_lab_logic.cpp` and `tests/test_app_helpers.cpp`**

1. In `tests/test_lab_logic.cpp` — `test_session_online_match_confirmed_results_and_draw` *(Review Focus #2 & #5)*:
   - Verify `start_online_match` with `use_default_rules = true` runs `SimRules::defaults()` during the match and restores custom Studio rules cleanly on `end_online_match()`.
   - Verify `set_paused(true)`, `step_back_one_frame()`, and `scrub_to_offset()` are locked out (no-op / return `false`) while `mode() == SessionMode::OnlineMatch`.
   - Drive two `SessionController`s in `OnlineMatch` over `LoopbackNetwork` with `stocks = 1` until P2 is KO'd off the bottom blast zone, verifying both peers lock identical `match_result().final_frame`, `final_checksum`, `winner_slot == 0`, and `placement == {1, 2}` even when one peer's packets arrive in a burst; also verify simultaneous double-KO produces `winner_slot == net::kDrawWinnerSlot` (`0xFFu`).
2. In `tests/test_app_helpers.cpp` — `test_online_config_roundtrip_and_sanitization`:
   - Save/load `OnlineConfig` to a temp file, verify atomic round-trip, verify control-character/oversize player name sanitization and out-of-range character/color clamping.

- [ ] **Step 2: Build `edgecase_lab_tests` and `edgecase_app_helpers_tests` to verify RED**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_lab_tests edgecase_app_helpers_tests -- /m`
Expected: FAIL (missing `SessionMode::OnlineMatch`, `MatchResult`, `app/online_config.hpp`).

- [ ] **Step 3: Implement `app/online_config.hpp/.cpp`, `SessionController` online mode & `MatchResult`, and `player_color_slots` in `app/renderer.hpp/.cpp`**

- Add `app/online_config.cpp` to `edgecase_app_core` in `CMakeLists.txt` and add `EDGECASE_DEFAULT_SERVER` CMake cache string (default `"127.0.0.1:7777"`).
- In `SessionController`: implement sequential confirmed-frame scanning (`last_evaluated_confirmed_frame_ + 1 .. synced_f`) calling `online_peer_->confirmed_state(f)`, exact KO elimination ordering, `kDrawWinnerSlot` simultaneous KO handling, post-match keepalive support, Studio rule backup/restore, and online lockout of pause/scrub/preview.
- In `TelemetryRenderer`: read `highlights.player_color_slots[i]` when coloring fighter limbs, rim, shield, and ledge caps (default `{0, 1, 2, 3, 4, 5}` preserves identical smoke rendering).

- [ ] **Step 4: Build & run `lab_tests` and `app_helpers_tests` to verify GREEN**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_lab_tests edgecase_app_helpers_tests -- /m; if ($LASTEXITCODE -eq 0) { ctest --test-dir d:\EDGECASE\build -C Debug -R "lab_tests|app_helpers_tests" --output-on-failure }`
Expected: PASS, 0 warnings.

- [ ] **Step 5: Commit**

```powershell
git add CMakeLists.txt app/online_config.hpp app/online_config.cpp app/session_controller.hpp app/session_controller.cpp app/renderer.hpp app/renderer.cpp tests/test_lab_logic.cpp tests/test_app_helpers.cpp
git commit -m "feat(app): add OnlineMatch mode, sequential confirmed MatchResult, player color slots, and OnlineConfig"
```

---

### Task 4: Battle.net Server Browser, Pre-Match Lobby, Online Match HUD & Results Overlay (`app/online_ui`, `app/debug_ui`, `app/main`) + 4-Config Verification Gate

**Files:**
- Create: `app/online_ui.hpp`, `app/online_ui.cpp`
- Modify: `app/debug_ui.hpp`, `app/debug_ui.cpp`, `app/main.cpp`, `CMakeLists.txt`

**Interfaces:**
- Consumes: Task 2's `net::OnlineClient`, Task 3's `SessionController` online API + `OnlineConfig` + `MatchPresentationMeta`, Milestone 2.2c's `app/ui_theme.hpp` & `app/ui_theme_tokens.hpp`
- Produces: Complete Obsidian/Orange Battle.net Server Browser, Create Game panel, Pre-Match Lobby (character + 6 color swatches + lobby chat + Ready + host controls + `Viewing Results` indicators), Live Online Match HUD + locked-down `F1`/`Esc` Online Menu, Match Results & Rematch overlay (Online + Local Versus), symmetric GGPO pacing in `app/main.cpp`, and `--server` / `--name` CLI overrides.

- [ ] **Step 1: Create `app/online_ui.hpp/.cpp` and wire into `CMakeLists.txt`, `app/debug_ui.hpp/.cpp`, and `app/main.cpp`**

- Add `OnlineUiState` (holding `OnlineConfig`, `net::OnlineClient`, `MatchPresentationMeta`, modal open flag, create-room form fields, join-password popup state, chat input buffer, waiting-for-peers indicator, post-match keepalive timer, and disconnect/status banner).
- Build `draw_online_overlay_and_results(...)` strictly using `ui::begin_card`/`end_card`, `ui::primary_button`, `ui::danger_button`, `ui::ghost_button`, `ui::toggle_pill`, `ui::badge_pill`, `ui::status_banner`, and `ui::ScopedFont`:
  - **Server Browser:** Header with `EDGECASE ONLINE` badge, Player Name, Server Address, `Connect`/`Disconnect`, live RTT pill; Left `OPEN GAMES` table + `Refresh` + `Join` (with password popup); Right `CREATE GAME` card with `Use Default Online Rules` toggle & checksum pill.
  - **Pre-Match Lobby:** Room settings bar (editable for host, read-only pills for guests), 6-slot player roster with Fighter combo + 6 clickable color swatches on local player's row + `READY`/`WAITING`/`VIEWING RESULTS` badges, scrolling Lobby Chat with Enter-to-send, `Ready Up` pill, Host `Start Match` CTA (disabled unless `>= 2` players, all `in_results == 0`, all guests ready), and `Leave Room`.
  - **Match Results Overlay:** Displays Winner Name (or `"DRAW — DOUBLE KO!"`), 1st–6th placement table (stocks left, final damage %), online stats (`ping`, `rollbacks`, `0 desyncs`), and **`Return to Lobby`** (online) or **`Rematch` / `Close`** (local).
- In `app/debug_ui.cpp`:
  - Add prominent Signal Orange **`Play Online (Battle.net)`** CTA at the top of `Session & Inputs` (both `STUDIO=ON` and `STUDIO=OFF`).
  - Use `MatchPresentationMeta` (`color_slots` & `player_names`) on bottom HUD fighter cards and top strip (`ONLINE MATCH / <Stage>`, `ONLINE · Xms · RB · DSYNC` pill, `WAITING FOR PEERS...` amber pill).
  - When `session.mode() == SessionMode::OnlineMatch`, hide/lock all pause, step, rewind, physics tuning, Content Studio, Animation Studio, and Rollback Simulator controls, presenting a clean **Online Match Menu** (Controls/Audio/Camera/VSync + **`Leave Match`**).
- In `app/main.cpp`:
  - Parse optional `--server host:port` and `--name <PlayerName>` CLI args; load/save `edgecase_online.json` (skipped during `--smoke-test-frames`).
  - Every frame when online is active: call `online_client.poll(now_ms)`, handle `consume_match_start_event` (start `SessionController::start_online_match`, populate `MatchPresentationMeta` & `highlights.player_color_slots`, close Battle.net modal) and `consume_peer_disconnected_event` (call `session.end_online_match()`, reopen Lobby overlay with disconnect banner), pump `session.poll_online_network()` sub-frame, drive 60 Hz `advance_online_tick(live_inputs.players[0])` with symmetric GGPO pacing (`adv >= 4` holds 1 tick, `adv >= 2` scales tick interval by `1.08x`), and on confirmed `match_result().match_over` call `online_client.report_match_end(...)` while keeping keepalive pumping during `PostMatch`.
  - Disable `F2`/`F3`/`F4`/`F5` hotkeys while `mode == OnlineMatch` *(Review Focus #5)*.

- [ ] **Step 2: Full 4-Configuration Verification Gate (`Debug Studio`, `Release Studio`, `Release STUDIO=OFF`, `Release APP=OFF`) + `sim/` Hygiene**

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

- [ ] **Step 3: Commit**

```powershell
git add CMakeLists.txt app/online_ui.hpp app/online_ui.cpp app/debug_ui.hpp app/debug_ui.cpp app/main.cpp
git commit -m "feat(app): add Battle.net Server Browser, Pre-Match Lobby, Online Match HUD, and Match Results UI"
```

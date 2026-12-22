# Edgecase Milestone 3.1 — Battle.net Lobby Server, Server Browser & Live 2–6P UDP Rollback Netplay Design

**Date:** 2026-12-21  
**Phase / Milestone:** Phase 3 — Milestone 3.1 (Core Online Multiplayer)  
**Base Branch:** `main` (`3ae6314`)  
**Approach Selected:** Approach 1 — All-C++20 `edgecase_server` + Single-Socket UDP (Lobby Signaling & Built-in Relay)

---

## 1. Intent & Why

Enable the user, their brother (primarily on Linux), and up to 6 friends to launch Edgecase and play crisp 2–6 player rollback matches over the internet **without ever sharing IP addresses, configuring router port forwarding, or installing VPN software**.

Users experience a classic **Battle.net-style** flow built with Edgecase's Obsidian/Graphite + Signal Orange design system (`docs/design-guide.md`):
1. Enter a Player Name and connect to the shared server (local `127.0.0.1:7777` during dev/LAN, or a free cloud instance on Fly.io Free / Oracle Cloud Always Free).
2. Browse the live list of **Open Games** or **Create Game** (room name, optional password, stage, stocks, max players 2–6, input delay).
3. Join a **Pre-Match Lobby** to pick fighter, player color swatch, chat, verify everyone shares identical `SimRules`, and Ready up.
4. Launch straight into a **60 Hz 2–6P online rollback match** with real-time ping/rollback telemetry, followed by a deterministic **Match Results & Rematch / Return to Lobby** screen.

Milestone 3.1 focuses strictly on rock-solid live online play so friends can play right away, cleanly laying the protocol and server foundation for **Milestone 3.2** (persistent accounts, match history, multiplayer ELO & leaderboard) and **Milestone 3.3** (Windows & Linux release packaging + auto-updater).

---

## 2. Goals, Non-Goals & Anti-Goals

### Goals
- **Zero IP Sharing & 100% Router Connect Rate:** All lobby signaling and 60 Hz rollback `InputPacket` traffic flows over a single UDP port through `edgecase_server` (built-in UDP relay), working cleanly behind symmetric NAT, CGNAT, and apartment/college Wi-Fi on both Windows and Linux.
- **Zero New External C++ Dependencies:** Pure C++20 + native OS sockets (`Winsock2` / `ws2_32` on Windows; POSIX BSD sockets on Linux/macOS). No `libcurl`, no `OpenSSL`, no `Boost.Asio`, no second backend language.
- **Bit-Exact Determinism Preserved:** Zero edits to `sim/` (`HYGIENE_CLEAN` preserved). Online matches enforce matching `sim::checksum_rules(rules)` before starting and detect any frame desync via `net::RollbackSession`'s existing per-frame checksum verification.
- **Phantom-Free Match Completion:** Match-over / Victory detection for stock matches runs strictly on **confirmed synced frames** (`latest_confirmed_state()`) during online play so a predicted KO that gets rolled back can never trigger a false Victory screen.
- **Smooth Multi-PC Clock Pacing:** Lightweight GGPO-style frame-advantage pacing prevents one-sided rollback when peers run on slightly different system clocks or experience brief local frame hitches.
- **Headless Server Portability:** `edgecase_server` compiles standalone even with `-DEDGECASE_BUILD_APP=OFF` (no SDL3/OpenGL/ImGui required) and ships with a ready-to-deploy `deploy/Dockerfile`, `deploy/fly.toml`, and `docs/hosting-server.md`.
- **Clean Studio / Player Client Parity:** Both `EDGECASE_BUILD_STUDIO=ON` and `EDGECASE_BUILD_STUDIO=OFF` get full online Battle.net play. Live online matches lock out pause/scrub/frame-step/Studio edits so local tools can never desync an active match.

### Non-Goals (Deferred to Milestones 3.2, 3.3 & Beyond)
- Persistent user registration/passwords, match history DB, ELO calculation, and Leaderboard tab (**Milestone 3.2** — 3.1 uses lightweight self-chosen Player Names persisted locally in `edgecase_online.json`).
- Automated GitHub Releases CI, Windows `.zip` / Linux `AppImage` packaging, and in-client auto-updater (**Milestone 3.3**).
- Direct P2P STUN/ICE hole-punching (can be layered onto `net::ITransport` later if real-world relay ping ever demands it).
- Gameplay items inside `sim/` (deferred until after Phase 3 core online milestones).
- Mid-match join-in-progress or live spectating (players join rooms while `in_match == 0`; future enhancement).
- Automated transfer of custom JSON fighter/stage/anim mods over the network (3.1 verifies matching `rules_checksum` and offers a one-click **"Use Default Online Rules"** fallback for Studio users with local edits).

### Anti-Goals (What Would Make 3.1 a Failure)
- Breaking existing local Training Lab, Local Versus, Animation Studio, or `--smoke-test-frames 60` (`chk=0x982B3902D5DF46CE`, `gl_err=0`, `desyncs=0`).
- Leaving surviving peers permanently frozen in `WaitingForPeers` if one player crashes or closes their window mid-match.
- Allowing a Studio user's unsaved physics/animation tweak to silently desync an online match against a friend running default rules.
- Sending raw C++ structs via `memcpy` over the network (must use explicit little-endian wire encoding so x86_64 Windows, x86_64 Linux, and ARM64 Oracle/Fly servers interoperate cleanly).

---

## 3. Architectural Approaches Considered

1. **Approach 1 — All-C++20 `edgecase_server` + Single-Socket UDP (Lobby Signaling & Built-in Relay) *(Selected)*:**
   - Single C++20 repo and CMake build (`edgecase_net` shared by `edgecase_app` and `edgecase_server`), zero third-party networking libraries, one UDP port (`7777`), guaranteed NAT traversal for 6-player groups, zero friend IP exposure, ~20 KB/s per 6P match (~70 MB/hr), deploys to Fly.io Free or Oracle Always Free with one `Dockerfile`.
   - *Trade-off:* Adds one relay hop (~10–25 ms RTT depending on region) compared to direct P2P; easily absorbed by 2-frame input delay + 8-frame rollback.
2. **Approach 2 — Separate HTTP/WebSocket Backend (Node/Go) + Direct P2P UDP Hole-Punching (STUN):**
   - *Rejected:* Adds a second language/toolchain plus heavy C++ TLS/HTTP client deps, and direct 6-player full-mesh P2P (15 pairs) routinely fails behind strict/symmetric NATs, forcing a UDP relay anyway.
3. **Approach 3 — All-C++20 `edgecase_server` + Dual TCP/UDP + Direct P2P Hole-Punching + Relay Fallback in 3.1:**
   - *Rejected for 3.1:* Roughly doubles complexity and failure modes (two protocols, partial mesh failover) before real-world latency has been measured; can be added cleanly behind `net::ITransport` later if ever needed.

---

## 4. Technical Architecture

### 4.1 Cross-Platform Non-Blocking UDP Socket (`net/udp_socket.hpp`, `net/udp_socket.cpp`)
Lives in `edgecase_net` (links `ws2_32` on `WIN32`, standard libc sockets on POSIX):
- `struct NetAddress { uint32_t ipv4_host{0}; uint16_t port{0}; }`:
  - `operator==`, `is_valid()`, `to_string()`, and `resolve_ipv4(std::string_view host, uint16_t port, NetAddress& out)` using `getaddrinfo(..., AF_INET, SOCK_DGRAM)` (supports numeric IPv4, `localhost`, and cloud DNS names like `edgecase.fly.dev`).
  - `parse_host_port(std::string_view text, std::string& out_host, uint16_t& out_port, uint16_t default_port = 7777)` (cleanly parses `"127.0.0.1:7777"`, `"edgecase.fly.dev"`, `"edgecase.fly.dev:7777"`).
- `class UdpSocket`:
  - RAII `WinsockGuard` (`WSAStartup(MAKEWORD(2, 2))` / `WSACleanup` refcounted via `std::atomic<int>`).
  - `bind(uint16_t port, std::string_view bind_host = "")` (`port == 0` binds an ephemeral OS port; `local_port()` queries `getsockname`; empty `bind_host` binds `INADDR_ANY` (`0.0.0.0`), `"127.0.0.1"` binds loopback, and a hostname such as `"fly-global-services"` resolves via `getaddrinfo` so Fly.io UDP return routing works without dropping packets).
  - Sets `O_NONBLOCK` / `FIONBIO`, enlarges `SO_RCVBUF`/`SO_SNDBUF` to 256 KB, and on Windows calls `WSAIoctl(..., SIO_UDP_CONNRESET, FALSE, ...)` so an ICMP Port Unreachable from a dropped peer never causes `WSAECONNRESET` errors on subsequent `recvfrom` calls.
  - `send_to(const NetAddress& dst, const uint8_t* data, std::size_t len)` and `recv_from(NetAddress& out_src, uint8_t* buf, std::size_t cap, std::size_t& out_len)`.
- **Clock helper (`net/net_clock.hpp` or inside `udp_socket.hpp`):** `uint64_t steady_now_ms() noexcept` backed by `std::chrono::steady_clock` (strictly inside `net/`, never in `sim/`).

### 4.2 Endian-Safe Wire Protocol (`net/protocol.hpp`, `net/protocol.cpp`)
- Explicit little-endian `ByteWriter` / `ByteReader` with strict bounds checking (returns `false` on any truncation or overflow; never reads past buffer).
- **Common Header (8 bytes):**
  - `magic[4]` = `{'E', 'D', 'G', 'C'}`
  - `uint8_t protocol_version` = `1`
  - `uint8_t msg_type` (`enum class MsgType : uint8_t`)
  - `uint16_t reserved` = `0`
- **Hard Datagram Cap:** `kMaxDatagramBytes = 1200` (strictly under IPv4 MTU to avoid fragmentation).
- **Fixed String Bounds (UTF-8, null-padded or length-prefixed, sanitized to printable ASCII `0x20..0x7E`):**
  - `kMaxPlayerNameLen = 20` (stored in `std::string`, clamped/sanitized on encode & decode)
  - `kMaxRoomNameLen = 28`
  - `kMaxChatTextLen = 96`
  - `kMaxRoomsPerList = 16`
- **Password Hashing:** `uint64_t hash_room_password(std::string_view pass)` using salted FNV-1a (`0` if password is empty — room passwords in 3.1 are casual friend-room gates, not account credentials; Milestone 3.2 adds proper cryptographic auth).
- **Message Set (`MsgType`):**
  1. `Ping` (`nonce_u32`, `client_time_ms_u32`) ↔ `Pong` (`nonce_u32`, `client_time_ms_u32`, `server_protocol_u8`)
  2. `Hello` (`req_id_u32`, `session_nonce_u64`, `rules_checksum_u64`, `player_name`) → `Welcome` (`req_id_u32`, `client_id_u32`, `motd`)
  3. `Heartbeat` (`client_id_u32`, `room_id_u32`, `client_time_ms_u32`) → `HeartbeatAck` (`client_time_ms_u32`)
  4. `ListRoomsReq` (`client_id_u32`, `req_id_u32`) → `RoomListResp` (`req_id_u32`, `std::vector<RoomSummary>` up to 16)
  5. `CreateRoomReq` (`client_id_u32`, `req_id_u32`, `room_name`, `password_hash_u64`, `stage_id_u8`, `stocks_u8`, `max_players_u8`, `input_delay_u8`, `rules_checksum_u64`) → `RoomSnapshot` or `ErrorResp`
  6. `JoinRoomReq` (`client_id_u32`, `req_id_u32`, `room_id_u32`, `password_hash_u64`, `rules_checksum_u64`) → `RoomSnapshot` or `ErrorResp`
  7. `LeaveRoomReq` (`client_id_u32`, `req_id_u32`, `room_id_u32`) → `RoomLeftAck` (`req_id_u32`, `room_id_u32`)
  8. `LobbyMemberUpdateReq` (`client_id_u32`, `room_id_u32`, `character_id_u8`, `color_slot_u8`, `ready_u8`) → broadcasts `RoomSnapshot`
  9. `RoomSettingsReq` (`client_id_u32`, `room_id_u32`, `stage_id_u8`, `stocks_u8`, `max_players_u8`, `input_delay_u8`) → host-only; resets non-host `ready` to `0`, broadcasts `RoomSnapshot`
  10. `LobbyChatReq` (`client_id_u32`, `room_id_u32`, `text`) → broadcasts `LobbyChatMsg` (`room_id_u32`, `sender_client_id_u32`, `sender_name`, `text`)
  11. `StartMatchReq` (`client_id_u32`, `req_id_u32`, `room_id_u32`) → host-only; requires `>= 2` players, every member has `in_results == 0`, and all non-host members have `ready == 1`; assigns contiguous `slot_index` `0..N-1`, generates non-zero `match_seed_u32`, increments `match_id_u32`, sets `in_match = 1`, broadcasts `MatchStart` (re-sent every 150 ms until all members ack or begin sending `RelayInput` for `match_id`, up to 5 s)
  12. `MatchStart` (`room_id_u32`, `match_id_u32`, `match_seed_u32`, `stage_id_u8`, `stocks_u8`, `input_delay_u8`, `rules_checksum_u64`, `member_count_u8`, `MatchStartSlot[6]`: `client_id_u32`, `slot_index_u8`, `character_id_u8`, `color_slot_u8`, `name`) ↔ `MatchStartAck` (`client_id_u32`, `room_id_u32`, `match_id_u32`)
  13. `RelayInput` (`room_id_u32`, `match_id_u32`, `sender_client_id_u32`, `dest_slot_u8`, explicit little-endian fields of `net::InputPacket`: `sync_checksum`, `latest_frame`, `ack_frame`, `sync_frame`, `sender_player`, `count`, `local_frame_advantage_i8`, `inputs[count]` — note encoding only `count` inputs makes typical packets ~43–77 bytes!)
  14. `PeerDisconnected` (`room_id_u32`, `match_id_u32`, `slot_index_u8`, `player_name`) — broadcast when a member leaves or times out mid-match
  15. `MatchEndReq` (`client_id_u32`, `room_id_u32`, `match_id_u32`, `winner_slot_u8` (`0..5` or `0xFF` for simultaneous KO draw), `final_frame_u32`, `final_checksum_u64`) — client reports confirmed match completion; when received for the active `match_id`, server marks `room.in_match = 0`, sets every member's `ready = 0` and `in_results = 1` (keeping relay forwarding active for `match_id` for 2 s so lagging peers finish confirming the final frames!), and broadcasts updated `RoomSnapshot`. Each client remains in its own `PostMatch` Results overlay until the player clicks **Return to Lobby**, which sends `ReturnToLobbyReq` (`client_id_u32`, `room_id_u32`, `match_id_u32`), clearing that member's `in_results = 0` and moving them cleanly into `InLobby`. Because `StartMatchReq` requires all members to have `in_results == 0` and all non-host members `ready == 1`, nobody can be yanked off Match Results prematurely.
  16. `RoomSnapshot` (`revision_u32`, `room_id_u32`, `host_client_id_u32`, `room_name`, `stage_id_u8`, `stocks_u8`, `max_players_u8`, `input_delay_u8`, `in_match_u8`, `has_password_u8`, `match_id_u32`, `rules_checksum_u64`, `members[0..6]` including `in_results_u8` per member)
  17. `ErrorResp` (`req_id_u32`, `ErrorCode` enum, `message[96]`)

- **Lightweight Reliability for Control Messages:**
  - Client keeps a single pending control request (`req_id`, serialized bytes, `last_sent_ms`, `retries_left = 8`, resend every `250 ms`) for `Hello`, `ListRoomsReq`, `CreateRoomReq`, `JoinRoomReq`, `LeaveRoomReq`, `StartMatchReq` so a dropped UDP lobby packet self-heals transparently within 250 ms.
  - `RoomSnapshot` carries a monotonic `revision_u32`; clients ignore stale/older revisions (`rev <= last_rev` for the same `room_id`). Server also re-sends the latest `RoomSnapshot` on every `Heartbeat` if `client_seen_rev < room.revision` (or on periodic 1 s refresh), guaranteeing lobbies never get out of sync even under heavy packet loss.
  - `RelayInput` is purely unreliable 60 Hz UDP — `net::RollbackSession` already packs `kRedundantInputCount = 8` frames per packet and handles drops/reordering natively.

### 4.3 `OnlineServer` Library Class (`net/online_server.hpp/.cpp`) + `edgecase_server` Binary (`server/main.cpp`)
- Designing `OnlineServer` as a testable C++ class inside `edgecase_net` (with injectable `now_ms` / `client_timeout_ms` / `max_rooms` config) lets **CTest run real multi-client UDP server integration tests in-process** with zero sleep flakiness, while `server/main.cpp` is a thin ~80-line CLI wrapper calling `server.poll_once(now_ms)` in a `1 ms` sleep/select loop with clean `SIGINT`/`SIGTERM` shutdown!
- **Server Rules & Safety Guards:**
  - Validates `client_id` + matching `NetAddress` (with graceful NAT port rebind update if a valid `session_nonce` re-hellos, preventing spoofing of other clients).
  - On `JoinRoomReq`: rejects full room, in-match room, wrong password, or mismatched `rules_checksum_u64` with explicit `ErrorCode::RulesMismatch` + clear message.
  - Auto-assigns the first unused `color_slot` (`0..5`) when a player joins a room (players can freely switch colors afterwards in the lobby).
  - On `RelayInput`: validates `msg.match_id == room.match_id` and (`room.in_match == 1` OR within the 2 s post-match grace tail after `MatchEndReq`), sender's `client_id` matches a member of `room`, overwrites/verifies `pkt.sender_player == sender.slot_index`, and forwards immediately to `dest_slot`'s `NetAddress`. Zero heap allocations in the relay hot path!
  - **Timeouts & Host Migration:**
    - `client_timeout_ms` default `10000` (10 s; configurable down to `500` ms in unit tests).
    - When a client times out or leaves:
      - If in a lobby (`in_match == 0`): remove member, promote lowest-index remaining member if host left, broadcast `RoomSnapshot` (or delete room if empty).
      - If in an active match (`in_match == 1`): mark match aborted (`in_match = 0`, reset all `ready = 0`, `in_results = 0`), broadcast `PeerDisconnected` to surviving members followed by updated `RoomSnapshot` so everyone drops cleanly back to the lobby instead of deadlocking!
  - `server/main.cpp` CLI: `--port <1-65535>` (default `7777`), `--bind <host|ip>` (default empty = `0.0.0.0`; pass `--bind 127.0.0.1` for local-only dev or `--bind fly-global-services` on Fly.io), `--motd "<text>"`, `--max-rooms <1-128>` (default `32`).

### 4.4 `OnlineClient` & `RelayTransport` (`net/online_client.hpp/.cpp`)
- `class OnlineClient` manages the client's single `UdpSocket`, server `NetAddress`, connection state (`Disconnected`, `Connecting`, `InBrowser`, `InLobby`, `InMatch`, `PostMatch`), cached `RoomSummary` list, active `RoomSnapshot`, lobby chat ring buffer (last 64 messages), active `MatchStart` config, live RTT (`ping_ms`, EMA smoothed from `Ping`/`Pong` + `HeartbeatAck`), and disconnect/error notifications.
  - Note: receiving `RoomSnapshot(in_match = 0)` while in `InMatch` does **not** forcibly yank the player out while `MatchEndReq` / `PostMatch` is active; only `PeerDisconnected` aborts `InMatch` directly back to `InLobby` with a disconnect banner. Clicking **Return to Lobby** in `PostMatch` sends `ReturnToLobbyReq` and transitions `PostMatch → InLobby`.
- `class RelayTransport final : public ITransport`:
  - Thin adapter owned by `OnlineClient`:
    - `send_to_peer(uint8_t dest_player, const InputPacket& packet)` encodes and sends `RelayInput(room_id, match_id, client_id, dest_player, packet)` over `OnlineClient`'s `UdpSocket`.
    - `poll_packet(InputPacket& out_packet)` pops the next incoming `InputPacket` (filtered to current `room_id` & `match_id`) queued by `OnlineClient::poll(now_ms)`.
  - **Zero changes to `net/rollback.cpp`'s core simulation/resimulation loop!**

### 4.5 Minimal Additions to `net/transport.hpp` & `net/rollback.hpp/.cpp` (Symmetric GGPO Pacing & Exact Confirmed State Inspection)
Three small, backwards-compatible additions (preserving `sizeof(InputPacket) == 56`, all `static_assert`s, and existing 10,000-frame soak determinism):
1. **Symmetric GGPO Frame Advantage (`net::InputPacket` + `RollbackSession`):**
   - Repurpose 1 of the 2 unused padding bytes in `net::InputPacket` (`std::array<uint8_t, 2> _pad{0, 0}` → `int8_t local_frame_advantage{0}; uint8_t _pad{0};`, keeping `sizeof(InputPacket) == 56` and `has_unique_object_representations_v == true`).
   - In `RollbackSession`: track per-peer `has_remote_frame_[p]`, `highest_remote_frame_[p]`, and `remote_reported_adv_[p]`. When sending to `dest_player`, stamp `pkt.local_frame_advantage = clamp(local_frame_ + input_delay - highest_remote_frame_[dest_player], -127, 127)` (or `0` before first packet).
   - Expose `[[nodiscard]] int32_t symmetric_frame_advantage() const noexcept`: computes `max_p ((raw_local_adv_p - remote_reported_adv_[p]) / 2)` over all peers with `has_remote_frame_[p] == true` (returns `0` if none yet). Two synchronized peers at 100 ms RTT each see `(3 - 3) / 2 == 0` (full 60.0 FPS!), while a peer actually running 3 frames ahead sees `(+6 - 0) / 2 == +3` and gently slows `sim_accum` (`kFixedDt * 1.08` when `>= 2`, or holds 1 tick when `>= 4`) until both clocks re-center!
2. **Per-Frame Confirmed State Inspection (`RollbackSession`):**
   - Expose `[[nodiscard]] const sim::GameState* confirmed_state(uint32_t state_frame) const noexcept` (returns pointer to `snapshots_[state_frame % kSnapshotBufferSize].state` if `state_frame <= last_synced_state_frame()`, `valid`, and `state.frame == state_frame`; else `nullptr`).
   - Allows `SessionController` to inspect **every** newly confirmed frame sequentially even when a burst packet advances `last_synced_state_frame()` across multiple frames in one call!

### 4.6 `SessionController` Online Mode & Deterministic Match Results (`app/session_controller.hpp/.cpp`)
- Extend `SessionMode`:
  ```cpp
  enum class SessionMode : uint8_t {
      TrainingLab = 0,
      LocalVersus = 1,
      OnlineMatch = 2,
  };
  ```
- **Match Result Tracking (`struct MatchResult`):**
  - `inline constexpr uint8_t kDrawWinnerSlot = 0xFFu;`
  - Evaluated cleanly on any match with `starting_stocks_ > 0` (`LocalVersus` and `OnlineMatch`):
    - In `LocalVersus`, evaluates every stepped frame sequentially on `current_state_`.
    - In `OnlineMatch`, maintains `last_evaluated_confirmed_frame_` and iterates `for (uint32_t f = last_evaluated_confirmed_frame_ + 1u; f <= synced_f; ++f)` calling `online_peer_->confirmed_state(f)`! (If a frame was overwritten before evaluation—impossible under normal 16-slot ring with `max_rollback = 8`—falls back safely to the oldest available confirmed slot.)
    - On each confirmed frame `f`, any fighter transitioning `active: 1 → 0` records `elimination_frame[slot] = f`. The **very first confirmed frame** where `alive_count <= 1` locks `match_result_.match_over = true`, `final_frame = f`, and `final_checksum = sim::checksum(*st)` — guaranteeing 100% identical `final_frame`, `final_checksum`, and 1st–6th KO `placement` across all 6 peers regardless of UDP burst timing!
    - **Simultaneous last-stock KO (`alive_count == 0` on the deciding frame):** Sets `winner_slot = kDrawWinnerSlot` (`0xFFu`), displays `"DRAW — DOUBLE KO!"` on Match Results, and ties co-eliminated players cleanly (ready for Milestone 3.2 ELO).
    - Once `match_over` locks in `OnlineMatch`, subsequent ticks stop advancing match simulation while continuing `send_keepalive()` + `poll_and_resimulate()` for 1.5 s so lagging peers receive the final inputs and confirm the exact same `final_frame`.
- **Online Match Lifecycle on `SessionController`:**
  - `start_online_match(const OnlineMatchParams& params, net::ITransport* transport)`:
    - Stores `active_stage_`, `active_roster_`, `player_count_`, `starting_stocks_`, `match_seed_`, `local_player_slot_`, `online_rules_backup_` (if using default online rules, swaps cleanly without destroying the user's Studio rules and restores on exit!).
    - Initializes `current_state_ = sim::init_game_state(...)` and constructs a single `online_peer_ = std::make_unique<net::RollbackSession>(current_state_, rcfg, transport, &active_online_rules_)`.
    - Disables pause, rewind scrubbing, move preview, and live rule mutation while `mode_ == SessionMode::OnlineMatch`.
  - `advance_online_tick(const sim::PlayerInput& local_input)` → returns `net::StepStatus` (`Advanced` or `WaitingForPeers`); also polls `online_peer_->poll_and_resimulate()` every render frame (even between 60 Hz sim ticks!) so incoming UDP packets are processed with sub-frame latency!
  - `end_online_match()` cleanly tears down `online_peer_` and restores Studio rules if overridden.

### 4.7 Selectable Player Colors (`app/renderer.hpp/.cpp`, `app/debug_ui.cpp`)
- Add `std::array<uint8_t, sim::kMaxPlayers> player_color_slots{0, 1, 2, 3, 4, 5}` inside `EditorVisualHighlights` (or a small `MatchPresentationMeta` struct passed to `TelemetryRenderer::render(...)` and `draw_match_hud_and_lab_ui(...)`, defaulting to `{0, 1, 2, 3, 4, 5}` so all existing call sites & smoke tests behave identically!).
- Also pass optional `std::array<std::string, sim::kMaxPlayers> player_names` so Match HUD fighter cards and the Victory screen display real friend names (`"Alex"`, `"Mike"`) instead of generic `P1 Base` when playing online!

### 4.8 Battle.net Online UI & Config Persistence (`app/online_ui.hpp/.cpp`, `app/online_config.hpp/.cpp`)
Built strictly with our Milestone 2.2c Obsidian/Graphite + Signal Orange/Warm Amber UI kit (`app/ui_theme.hpp`, `docs/design-guide.md`):
- **Persisted Config (`edgecase_online.json`, atomic write matching `controls_config.cpp`):**
  - `player_name` (default `"Player"`)
  - `server_address` (default `EDGECASE_DEFAULT_SERVER` compile-time macro, defaulting to `"127.0.0.1:7777"`)
  - `preferred_character` (`0..7`), `preferred_color` (`0..5`)
  - `use_default_online_rules` (`true` by default so Studio users with local tweaks connect seamlessly to friends)
- **CLI Flag in `app/main.cpp`:** `--server host:port` and `--name <PlayerName>` (optional convenience for testing two local windows side-by-side or sharing a launch shortcut with friends!).
- **Battle.net Overlay Views (`draw_online_overlay` in `app/online_ui.cpp`):**
  1. **Server Browser (`InBrowser` / `Disconnected` / `Connecting`):**
     - Header card: `EDGECASE ONLINE` orange badge, Player Name input, Server Address input, `Connect` / `Disconnect` button, live RTT pill (`CONNECTED · 18ms`), `Back to Arena` ghost button.
     - Left pane (`OPEN GAMES`): Obsidian table of active rooms (Room Name, Host, Stage, Stocks, Players `2/6`, State `Open`/`In Match`, Lock icon, Rules badge) + `Refresh` + `Join Selected` (opens small password popup if locked) + inline `ui::status_banner` for errors/mismatches.
     - Right pane (`CREATE GAME`): Room Name, Optional Password, Stage combo, Stocks (`1–9`), Max Players (`2–6`), Input Delay (`1–4f`), `Use Default Online Rules` checkbox (with rules checksum pill in `Mono`), and Signal Orange **`Create Room`** button.
  2. **Pre-Match Lobby (`InLobby`):**
     - Room header + editable host settings bar (Stage, Stocks, Max Players, Input Delay; read-only pills for guests) + `Rules Synced` emerald badge.
     - **6-Slot Player Roster Card:** Displays joined players (`Name`, `HOST` pill, live `ms` ping, Fighter combo + 6 clickable Color Swatches for the local player's row, `READY` emerald / `WAITING` muted pill).
     - **Lobby Chat Card:** Auto-scrolling chat log + Enter-to-send input.
     - **Footer:** `Ready Up` toggle pill (orange when ready), Host-only **`Start Match`** primary button (disabled until `>= 2` players and all non-host players ready), and **`Leave Room`** danger/ghost button.
  3. **Live Online Match HUD & Menu:**
     - Battle.net overlay closes automatically on `MatchStart`.
     - Top telemetry strip shows `ONLINE MATCH / <Stage>`, `ONLINE · 24ms · RB:2 · 0 DSYNC` pill (or crimson `DESYNC` alert if ever non-zero), and if `WaitingForPeers`, a non-blocking amber `WAITING FOR PEERS...` pill.
     - Bottom HUD cards show each player's **Player Name**, **selected color strip & vector stock pips**, and oversized `Display 28px` damage `%`.
     - `F1`/`Esc` opens a focused **Online Match Menu** (Controls/Audio/Camera/VSync + **`Leave Match`** danger button); all pause/rewind/physics/Studio controls are hidden/disabled during online play.
  4. **Match Results & Rematch Overlay (Online + Local Versus):**
     - Centered Obsidian card with Signal Orange winner banner (`<Name> WINS!`), full placement standings (1st–6th, fighter, stocks left, final damage %), online connection summary (ping, rollbacks, desyncs), and **`Return to Lobby`** (online) or **`Rematch` / `Dismiss`** (local).
- **Entry Point (`app/debug_ui.cpp`):**
  - Prominent Signal Orange **`Play Online (Battle.net)`** button at the top of the `Session & Inputs` card in both Studio (`STUDIO=ON`) and Player Client (`STUDIO=OFF`) builds.
  - When `EDGECASE_ENABLE_STUDIO == 0` (Player Client), friends see `Play Online (Battle.net)` first, followed cleanly by Local Versus / Training Lab / Controls / Audio.

### 4.9 Cloud Hosting Artifacts (`deploy/`)
- **`deploy/Dockerfile`:** Multi-stage Debian slim build (`cmake -DEDGECASE_BUILD_APP=OFF -DCMAKE_BUILD_TYPE=Release`, builds only `edgecase_server`, copies binary to minimal runtime image, `EXPOSE 7777/udp`, `ENTRYPOINT ["/usr/local/bin/edgecase_server"]`, `CMD ["--port", "7777"]` so host-specific bind flags can be passed cleanly).
- **`deploy/fly.toml`:** Ready-to-deploy Fly.io config (`internal_port = 7777`, `protocol = "udp"`, `shared-cpu-1x`, `256mb`, `auto_stop_machines = "off"`, `[processes] app = "/usr/local/bin/edgecase_server --port 7777 --bind fly-global-services"` so Fly.io's UDP return-packet routing works out of the box).
- **`docs/hosting-server.md`:** Plain-English step-by-step instructions for running locally (`edgecase_server.exe`), deploying free on **Oracle Cloud Always Free** (truly \$0/mo with free public IPv4 + 10 TB/mo egress + UDP `7777`), or deploying on **Fly.io Free Plan** (notes the dedicated IPv4 ~\$2/mo + 256 MB compute ~\$2.19/mo = ~\$4.19/mo within the \$5/mo personal-org free allowance with card on file).

---

## 5. Verification & Exit Gate

1. **Headless Unit & Live UDP Integration Tests (`edgecase_online_tests` in CTest):**
   - Wire protocol round-trip & fuzz/truncation rejection across all `MsgType` packets (including `local_frame_advantage` and `in_results` fields).
   - Real OS `UdpSocket` non-blocking send/recv, `--bind` address parsing/binding, & `localhost` resolution.
   - Symmetric GGPO pacing test: two peers at 100 ms simulated RTT stay at `symmetric_frame_advantage() == 0` (zero false slowdown), while an artificially ahead peer reports positive advantage and converges back to `0`.
   - `OnlineServer` full room lifecycle: create, list, password reject, `rules_checksum` mismatch reject, join, character/color/ready update, host migration on leave, chat broadcast, match start, and `in_results` rematch gating.
   - **6-Player Live UDP Relay Rollback Match:** Real `OnlineServer` + 6 real `OnlineClient` + `RollbackSession` instances communicating over `127.0.0.1` UDP sockets for 600 frames + stock KO completion (plus simultaneous double-KO draw test verifying `winner_slot == 0xFFu`) → **0 desyncs**, **bit-exact identical `final_frame`, `final_checksum`, and KO placements across all 6 peers**, and clean `PostMatch` → `ReturnToLobbyReq` → Rematch.
   - **Mid-Match Disconnect Recovery:** Dropping 1 of 3 peers mid-match triggers server timeout (`PeerDisconnected`) and returns remaining peers cleanly to the lobby without stalling forever.
2. **All Build Configurations Zero Warnings:**
   - Debug Studio (`EDGECASE_BUILD_STUDIO=ON`), Release Studio (`EDGECASE_BUILD_STUDIO=ON`), Release Player Client (`EDGECASE_BUILD_STUDIO=OFF`), and Server-Only (`EDGECASE_BUILD_APP=OFF`) all compile with **0 warnings**.
3. **Full Regression & Hygiene Gate:**
   - All `8/8` CTest suites PASS (Debug & Release).
   - `--smoke-test-frames 60` passes with identical `chk=0x982B3902D5DF46CE`, `rollbacks=2`, `desyncs=0`, `gl_err=0` across Debug Studio, Release Studio, and Release Player Client.
   - `sim/` untouched (`HYGIENE_CLEAN`).

---

## 6. Left to the Builder

- Exact internal data structures (`std::unordered_map` vs flat vectors) inside `OnlineServer` and `OnlineClient` (since `net/` is outside `sim/`).
- Exact ImGui layout dimensions/column widths inside `app/online_ui.cpp` (following `docs/design-guide.md` cards, typography slots, and button hierarchy).
- Exact local-echo / chat timestamp formatting and MOTD banner styling.
- Exact `edgecase_online.json` field naming and error-tolerant parsing defaults.

# Edgecase Milestones 1.3 & 1.4 Rollback Netcode & 6-Player Soak Test Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Implement the zero-external-dependency GGPO-style rollback engine (`net/rollback.hpp/.cpp`), pluggable transport and deterministic loopback network simulator (`net/transport.hpp/.cpp`), and pass the Phase 1 Exit Gate (`tests/test_rollback.cpp`: 6 independent simulated clients completing 10,000 active-combat frames under 80 ms ping, 15 ms jitter, and forced 6-frame rollbacks with 0 checksum mismatches and `< 1.0 ms` average single-frame resimulation time).

**Architecture:** `edgecase_net` compiles `net/transport.cpp` and `net/rollback.cpp` into a static library linking `edgecase_sim` (`PUBLIC`) while keeping `sim/` 100% untouched. `InputPacket` is a 56-byte zero-padding POD carrying 8 redundant input frames plus per-peer `ack_frame` and live `sync_frame`/`sync_checksum`. `RollbackSession` owns a 16-frame POD `GameState` snapshot ring buffer, 64-frame per-player input history, 2-frame input delay baseline, 8-frame rollback cap with safe stalling (`WaitingForPeers`), receive-only `poll_and_resimulate()`, and explicit `send_keepalive()`.

**Tech Stack:** C++20, CMake 4.2.3, MSVC 14.50 (Visual Studio 18.3.2 on Windows), CTest, zero-dependency custom test harness, local Git.

**Spec:** [2026-12-21-milestone-1-3-1-4-rollback-design.md](file:///d:/EDGECASE/docs/superpowers/specs/2026-12-21-milestone-1-3-1-4-rollback-design.md)

## Global Constraints

- C++20 standard (`CMAKE_CXX_STANDARD 20`, `CMAKE_CXX_STANDARD_REQUIRED ON`, `CMAKE_CXX_EXTENSIONS OFF`), warning-clean under `/W4 /permissive-` (MSVC) and `-Wall -Wextra -Wpedantic` (GCC/Clang).
- Zero external libraries in `net/` (`edgecase_net` links only `edgecase_sim` and C++20 standard library); `sim/` stays strictly untouched and zero-dependency.
- `static_assert(sizeof(InputPacket) == 56 && std::is_trivially_copyable_v<InputPacket> && std::has_unique_object_representations_v<InputPacket>)`.
- `kSnapshotBufferSize = 16`, `kInputHistorySize = 64`, `kDefaultInputDelay = 2`, `kMaxRollbackFrames = 8`, `kRedundantInputCount = 8`, `kMaxPlayers = 6`.
- `LoopbackNetwork` must be 100% deterministic via `sim::Xorshift32` (no `<random>`, no wall-clock sleeps).
- Phase 1 Exit Gate: 6 clients × 10,000 confirmed frames, `80 ms` ping (`40 ms` one-way), `15 ms` jitter, forced 6-frame rollbacks (`max_rollback_depth >= 6`), **0 checksum mismatches** across all 6 clients and against a 7th zero-latency golden reference, average single-frame resimulation time `< 1.0 ms` (Release).

## Review Focus

1. **Multi-peer misprediction ordering & re-prediction bookkeeping during rollback:** When multiple remote peers deliver mispredictions in the same poll, `earliest_mispredicted_frame_` must take the minimum frame; while resimulating forward, any still-unconfirmed third peer must re-record `predicted_input` and `simulated_with_prediction = true` so a later correction for that third peer still rolls back. (Pinned in Tasks 2 & 4.)
2. **Burst packet drop `> 8` ticks (`12` consecutive dropped packets):** Per-peer `ack_frame` targeted retransmission must recover missing frames even when burst loss exceeds `kRedundantInputCount = 8`, preventing permanent stall deadlock. (Pinned in Task 3.)
3. **Out-of-order remote `sync_checksum` arrival:** If a remote peer sends a mismatched `sync_checksum` for `sync_frame` *before* the local peer has confirmed `sync_frame`, the session must cache it and flag `desync_detected() == true` as soon as the local peer confirms `sync_frame`. (Pinned in Task 3.)
4. **Ring-buffer slot aliasing on stale duplicate or far-future packets:** Packets with `f <= last_synced_input_frame_` or `f >= local_frame_ + 32` must be discarded before indexing `input_history_[p][f % 64]` so live slots are never corrupted. (Pinned in Task 2.)
5. **`input_delay == 0` & `kNoFrame` (`0xFFFFFFFFu`) unsigned boundary handling:** Frame-next computations must branch explicitly on `== kNoFrame ? 0u : val + 1u` and packet `count` must clamp to `min(kRedundantInputCount, end_frame + 1)` so `end_frame - k` never underflows. (Pinned in Task 2.)

---

## File Structure

| File | Responsibility |
| --- | --- |
| `net/rollback_stub.hpp` | Remove obsolete Milestone 1.1 placeholder |
| `net/transport.hpp` / `net/transport.cpp` | 56-byte `InputPacket`, `ITransport`, `NetworkSimConfig`, deterministic `LoopbackNetwork` & `LoopbackPeerTransport` |
| `net/rollback.hpp` / `net/rollback.cpp` | `RollbackConfig`, `StepStatus`, `RollbackStats`, `RollbackSession` (16-frame snapshot buffer, 64-frame input history, `ack_frame` targeted retransmission, `poll_and_resimulate`, `send_keepalive`, live desync detector) |
| `CMakeLists.txt` | Upgrade `edgecase_net` to `STATIC` (`net/transport.cpp`, `net/rollback.cpp`) linking `edgecase_sim` (`PUBLIC`) and `edgecase_warnings` (`PRIVATE`); register `rollback_tests` in CTest |
| `tests/test_rollback.cpp` | Rollback unit tests + 6-player 10,000-frame Phase 1 Exit Gate soak harness |

---

### Task 1: Wire Packet, `ITransport`, and Deterministic `LoopbackNetwork`

**Files:**
- Delete: `net/rollback_stub.hpp`
- Create: `net/transport.hpp`
- Create: `net/transport.cpp`
- Modify: `CMakeLists.txt`
- Create: `tests/test_rollback.cpp`

**Interfaces:**
- Consumes: `sim::PlayerInput`, `sim::kMaxPlayers` (`sim/input.hpp`), `sim::Xorshift32` (`sim/rng.hpp`)
- Produces (in `namespace edgecase::net`, `net/transport.hpp/.cpp`):
  - `inline constexpr std::size_t kRedundantInputCount = 8;`
  - `inline constexpr uint32_t kNoFrame = 0xFFFFFFFFu;`
  - `struct InputPacket` (56 B exact, `has_unique_object_representations_v`: `sync_checksum`, `latest_frame`, `ack_frame`, `sync_frame`, `inputs[8]`, `sender_player`, `count`, `_pad[2]`)
  - `class ITransport { virtual ~ITransport() = default; virtual void send_to_peer(uint8_t dest_player, const InputPacket& packet) = 0; virtual bool poll_packet(InputPacket& out_packet) = 0; };`
  - `struct NetworkSimConfig` (`seed`, `one_way_latency_ms`, `jitter_ms`, `packet_drop_percent`, `forced_spike_period_ticks`, `forced_spike_extra_frames`)
  - `class LoopbackNetwork`: `explicit LoopbackNetwork(uint8_t player_count, const NetworkSimConfig& config = {})`, `void send(uint8_t src_player, uint8_t dest_player, const InputPacket& pkt)`, `bool poll(uint8_t dest_player, InputPacket& out_pkt)`, `void advance_network_tick()`, `void set_drop_outbound(uint8_t src_player, bool drop)` (clean helper for deterministic burst-loss tests!), `uint32_t current_tick() const`, `uint64_t dropped_packets() const`
  - `class LoopbackPeerTransport : public ITransport` bound to `(LoopbackNetwork&, uint8_t peer_idx)`

- [ ] **Step 1: Upgrade `edgecase_net` in `CMakeLists.txt`, register `rollback_tests`, and write failing transport tests in `tests/test_rollback.cpp`**

```cpp
// Tests in tests/test_rollback.cpp:
// 1. test_input_packet_layout_and_loopback_delivery:
//    - static_assert(sizeof(InputPacket) == 56 && std::is_trivially_copyable_v<InputPacket> && std::has_unique_object_representations_v<InputPacket>)
//    - LoopbackNetwork with 40ms one-way latency, 0 jitter: packet sent at tick 0 is NOT ready at tick 1, arrives cleanly at tick 2 (round(40*60/1000) = 2)
//    - Deterministic jitter: two LoopbackNetworks with identical seed deliver packets on identical ticks
//    - Forced spike burst: when forced_spike_period_ticks = 10, forced_spike_extra_frames = 6, packets sent during spike window arrive >= 6 ticks later than baseline
//    - set_drop_outbound(0, true) drops peer 0's packets cleanly until re-enabled
```

- [ ] **Step 2: Build to confirm Task 1 fails (missing `net/transport.hpp` / `net/transport.cpp`)**

  Run: `cmake --build build --config Debug`
  Expected: FAIL with cannot open include file `net/transport.hpp`.

- [ ] **Step 3: Delete `net/rollback_stub.hpp` and implement `net/transport.hpp` & `net/transport.cpp`**

  - Compute `delay_ticks = (effective_ms * 60u + 500u) / 1000u` using pure integer math.
  - When `forced_spike_period_ticks > 0` and `(current_tick_ % forced_spike_period_ticks) < forced_spike_extra_frames` and `src_player == (current_tick_ / forced_spike_period_ticks) % player_count_`, hold packets until the end of the spike window (`spike_end_tick + base_delay_ticks`) so all packets sent during the spike arrive together in a genuine delayed burst!
  - Sort/deliver due packets deterministically by `(deliver_tick, seq)`.

- [ ] **Step 4: Build and run CTest to verify all 4 suites pass**

  Run: `cmake --build build --config Debug; ctest --test-dir build -C Debug --output-on-failure`
  Expected: Build succeeds with 0 warnings; `4/4` CTest targets pass.

- [ ] **Step 5: Commit Task 1**

  Run: `git add -A CMakeLists.txt net/ tests/test_rollback.cpp; git commit -m "feat(net): add 56-byte InputPacket, ITransport, and deterministic LoopbackNetwork"`

---

### Task 2: `RollbackSession` Core — 16-Frame Snapshot Ring Buffer, 2-Frame Delay, Prediction, Rollback & Stall Cap

**Files:**
- Create: `net/rollback.hpp`
- Create: `net/rollback.cpp`
- Modify: `CMakeLists.txt`
- Modify: `tests/test_rollback.cpp`

**Interfaces:**
- Consumes: `sim::GameState`, `sim::FrameInputs`, `sim::PlayerInput`, `sim::step_frame`, `sim::checksum`, `net::InputPacket`, `net::ITransport`, `net::kRedundantInputCount`, `net::kNoFrame`
- Produces (in `namespace edgecase::net`, `net/rollback.hpp/.cpp`):
  - `inline constexpr std::size_t kSnapshotBufferSize = 16;`
  - `inline constexpr std::size_t kInputHistorySize = 64;`
  - `inline constexpr uint32_t kDefaultInputDelay = 2;`
  - `inline constexpr uint32_t kMaxRollbackFrames = 8;`
  - `struct RollbackConfig { uint8_t player_count{2}; uint8_t local_player{0}; uint32_t input_delay{kDefaultInputDelay}; uint32_t max_rollback{kMaxRollbackFrames}; };`
  - `enum class StepStatus : uint8_t { Advanced = 0, WaitingForPeers = 1 };`
  - `struct RollbackStats` (`rollback_count`, `frames_resimulated`, `max_rollback_depth`, `stall_frames`, `packets_sent`, `packets_received`, `desync_count`, `first_desync_frame`)
  - `class RollbackSession`:
    - `RollbackSession(const sim::GameState& initial_state, const RollbackConfig& config, ITransport* transport)`
    - `StepStatus advance_frame(const sim::PlayerInput& local_input)`
    - `void poll_and_resimulate()` (strictly receive-only!)
    - `void send_keepalive()` (explicit targeted retransmission to lagging peers)
    - `const sim::GameState& state() const`, `uint32_t local_frame() const`, `uint32_t last_synced_state_frame() const`, `bool confirmed_checksum(uint32_t state_frame, uint64_t& out_hash) const`, `const RollbackStats& stats() const`, `bool desync_detected() const`

- [ ] **Step 1: Add `net/rollback.cpp` to `CMakeLists.txt` and write failing core rollback unit tests in `tests/test_rollback.cpp`**

```cpp
// Tests to add in tests/test_rollback.cpp:
// 1. test_rollback_ring_buffer_and_input_delay_startup:
//    - 2-player zero-latency sessions with input_delay = 2 run 120 frames (> 16 snapshot wrap-around & > 64 input history wrap-around)
//    - Frames 0..1 use pre-confirmed neutral inputs; local input on tick 0 takes effect on sim frame 2
//    - Also verify input_delay = 0 edge case (Review Focus #5) runs 30 frames cleanly matching reference!
// 2. test_rollback_misprediction_matches_ground_truth:
//    - 2-player match: P0 attacks while P1's packets are held for 5 frames during which P1 presses ForwardSmash (mispredicted as neutral)
//    - Release P1's packets -> P0 rolls back 5 frames (rollback_count >= 1, max_rollback_depth == 5), resimulates, and matches 3rd zero-latency reference checksum bit-for-bit!
//    - Also test 3-player multi-peer misprediction (Review Focus #1): P1 & P2 mispredict on different frames (F-2 and F) while P3 remains unconfirmed then corrects on next tick -> all 3 match reference!
// 3. test_rollback_cap_stall_and_stale_packet_guard:
//    - Hold P1's packets for 20 ticks (> max_rollback = 8): verify P0 returns StepStatus::WaitingForPeers, never exceeds max_rollback = 8, increments stall_frames
//    - Inject stale duplicate (f <= last_synced) and far-future (f = local_frame + 40) packets (Review Focus #4): verify zero corruption and zero spurious rollback
//    - Release P1's packets -> P0 recovers cleanly and matches ground-truth checksum!
```

- [ ] **Step 2: Build to confirm Task 2 fails (missing `net/rollback.hpp` / `net/rollback.cpp`)**

  Run: `cmake --build build --config Debug`
  Expected: FAIL with cannot open include file `net/rollback.hpp`.

- [ ] **Step 3: Implement `net/rollback.hpp` and `net/rollback.cpp`**

  - Implement exact Section 5.3 state machine:
    - Explicit `next_frame_after(uint32_t f)` helper (`f == kNoFrame ? 0u : f + 1u`) everywhere to eliminate `kNoFrame` unsigned wrap hazards (Review Focus #5).
    - Per-peer `remote_ack_frame_[p]` updated monotonically on every received packet; `send_packet_to_peer(dest)` targets `end_frame = min(latest_local_frame, next_needed + kRedundantInputCount - 1)` clamping `count = min(kRedundantInputCount, end_frame + 1)` and filling from `input_history_[local_player]` (only up to frames actually present in the 64-frame history).
    - Strict slot-window check on receive: reject `f <= last_synced_input_frame_` (when `last_synced_input_frame_ != kNoFrame`) and `f >= local_frame_ + (kInputHistorySize / 2)` (Review Focus #4).
    - Full re-prediction recording during `apply_pending_rollback()` so still-unconfirmed peers keep accurate `predicted_input` + `simulated_with_prediction = true` (Review Focus #1).
    - Pending per-peer remote sync checksum cache so out-of-order `sync_frame` checks compare as soon as local `advance_confirmed_sync()` reaches `sync_frame` (Review Focus #3).

- [ ] **Step 4: Build and run CTest to verify all 4 suites pass**

  Run: `cmake --build build --config Debug; ctest --test-dir build -C Debug --output-on-failure`
  Expected: Build succeeds with 0 warnings; `4/4` CTest targets pass.

- [ ] **Step 5: Commit Task 2**

  Run: `git add CMakeLists.txt net/rollback.hpp net/rollback.cpp tests/test_rollback.cpp; git commit -m "feat(net): implement 16-frame RollbackSession with acked retransmission and desync check"`

---

### Task 3: Burst Packet Loss / Reordering Recovery & Out-of-Order Desync Detection Tests

**Files:**
- Modify: `tests/test_rollback.cpp`

**Interfaces:**
- Consumes: `RollbackSession`, `LoopbackNetwork`, `LoopbackPeerTransport`, `ITransport`, `InputPacket`
- Produces: hardened packet-loss/reordering/burst-drop & live desync detection test coverage

- [ ] **Step 1: Add `test_packet_drop_reordering_and_burst_recovery` and `test_live_desync_detection` to `tests/test_rollback.cpp`**

```cpp
// Tests to add in tests/test_rollback.cpp:
// 1. test_packet_drop_reordering_and_burst_recovery:
//    - 4-player active combat over 500 frames with 40ms one-way latency, 15ms jitter, 15% packet drop
//    - PLUS a deliberate 12-tick total outbound drop burst on P1 (frames 200..211, > kRedundantInputCount = 8!) (Review Focus #2)
//    - Flush at end using poll_and_resimulate() + send_keepalive() until all 4 peers confirm frame 500
//    - Verify 0 checksum mismatches across all 4 peers AND against 5th zero-latency golden reference on all 500 frames!
// 2. test_live_desync_detection:
//    - Mock transport wraps normal 2-player exchange and corrupts sync_checksum by ^ 1ULL on one remote packet
//    - Test BOTH in-order (pkt.sync_frame <= local synced frame) AND out-of-order (pkt.sync_frame > local synced frame, Review Focus #3)
//    - Verify desync_detected() == true, desync_count >= 1, and first_desync_frame == corrupted sync_frame!
```

- [ ] **Step 2: Build and run CTest to verify Task 3 tests pass (fixing any edge case revealed by RED if triggered)**

  Run: `cmake --build build --config Debug; ctest --test-dir build -C Debug --output-on-failure -V`
  Expected: Build succeeds with 0 warnings; `4/4` CTest targets pass including both new resilience tests.

- [ ] **Step 3: Commit Task 3**

  Run: `git add tests/test_rollback.cpp; git commit -m "test(net): verify burst packet-loss recovery and live out-of-order desync detection"`

---

### Task 4: Phase 1 Exit Gate — 6-Player 10,000-Frame Soak Test & Full Verification

**Files:**
- Modify: `tests/test_rollback.cpp`

**Interfaces:**
- Consumes: full `edgecase_sim` + `edgecase_net` (`RollbackSession`, `LoopbackNetwork`, `LoopbackPeerTransport`)
- Produces: Phase 1 Exit Gate verification (`test_six_player_10000_frame_soak_exit_gate`)

- [ ] **Step 1: Implement `test_six_player_10000_frame_soak_exit_gate` in `tests/test_rollback.cpp`**

```cpp
// Phase 1 Exit Gate test in tests/test_rollback.cpp:
// - 6 independent RollbackSession clients (input_delay = 2, max_rollback = 8, starting_stocks = 0 infinite stocks for non-stop 6-player combat)
// - LoopbackNetwork: one_way_latency_ms = 40 (80ms ping RTT), jitter_ms = 15, forced_spike_period_ticks = 250, forced_spike_extra_frames = 6
// - 7th zero-latency golden reference GameState stepped linearly with the exact same per-frame 6-player inputs
// - Pre-generate / deterministically compute rich 6-player combat inputs (attacks, tilts, smashes, jumps, specials/projectiles, shields, rolls, grabs/throws, recovery)
// - Loop network ticks until all 6 peers reach local_frame == 10000, then flush with poll_and_resimulate() + send_keepalive() until all 6 confirm state frame 10000
// - As each peer advances its last_synced_state_frame(), compare EVERY single newly confirmed frame's FNV-1a checksum against the golden reference (and across all 6 peers) -> assert 0 mismatches across all 10,000 frames!
// - Assert desync_detected() == false on all 6 peers
// - Assert forced deep rollbacks exercised: max_rollback_depth >= 6 across clients and total_rollbacks > 100
// - Measure total wall-clock time spent across all 6 clients' advance_frame / poll_and_resimulate calls divided by total simulated + resimulated frames (or total resimulation time / frames_resimulated):
//   print exact telemetry (rollbacks, frames_resimulated, max_depth, stalls, avg us/frame) and assert avg_us_per_frame < 1000 on Release!
```

- [ ] **Step 2: Build Debug & Release, run ALL 4 CTest suites on both Debug and Release, and verify `sim/` hygiene**

  Run:
  ```powershell
  cmake --build build --config Debug; if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
  ctest --test-dir build -C Debug --output-on-failure -V; if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
  cmake --build build --config Release; if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
  ctest --test-dir build -C Release --output-on-failure -V; if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
  Select-String -Path sim\* -Pattern '\b(float|double|cmath|math\.h|windows\.h|SDL|imgui|iostream|random|vector|unordered_map|chrono)\b'
  ```
  Expected: Debug & Release build with 0 warnings; all 4 CTest targets (`foundation_tests`, `input_map_tests`, `combat_and_physics_tests`, `rollback_tests`) pass with 0 checksum mismatches across 10,000 frames and `< 1.0 ms` average frame/resimulation time; `sim/` hygiene scan returns 0 matches.

- [ ] **Step 3: Commit Task 4**

  Run: `git add tests/test_rollback.cpp; git commit -m "test(net): add Phase 1 Exit Gate 6-player 10,000-frame rollback soak test"`

---

## Self-Review Checklist (Completed)

1. **Spec coverage:** Every requirement in Sections 5.1–5.3 and Section 6 of the Milestone 1.3–1.4 design spec maps cleanly to Tasks 1–4 (`InputPacket` 56 B with `ack_frame`, `ITransport`, `LoopbackNetwork`, `RollbackSession` 16-frame snapshot buffer / 64-frame input history / 2-frame delay / 8-frame rollback cap / `poll_and_resimulate` / `send_keepalive` / live desync detection, unit tests, and 6-player 10,000-frame soak exit gate).
2. **Step scan:** Every task has explicit interfaces, concrete assertions, RED→GREEN verification, and clean commits.
3. **Type consistency:** `InputPacket`, `ITransport`, `NetworkSimConfig`, `LoopbackNetwork`, `LoopbackPeerTransport`, `RollbackConfig`, `StepStatus`, `RollbackStats`, `RollbackSession` match verbatim across Tasks 1–4.
4. **Review Focus:** All 5 high-risk rollback failure modes (multi-peer misprediction + re-prediction, >8-tick burst drops, out-of-order sync checksums, ring-buffer slot aliasing, `input_delay == 0` / `kNoFrame` unsigned boundaries) are pinned by explicit tests.
5. **Proportion:** Concise contracts and exact verification criteria without transcribing implementation bodies.

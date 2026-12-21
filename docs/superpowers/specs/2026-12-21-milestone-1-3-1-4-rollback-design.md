# Edgecase — Milestones 1.3 & 1.4 Rollback Netcode & 6-Player Soak Test Design

**Date:** 2026-12-21  
**Scope:** Phase 1, Milestones 1.3 & 1.4 (Phase 1 Exit Gate) — 16-Frame POD Snapshot Ring Buffer, Constant 2-Frame Input Delay, Up-to-8-Frame Resimulation Loop, Pluggable Transport & Deterministic Loopback Network Simulator (`net/`), and 6-Player 10,000-Frame Latency/Jitter/Forced-Rollback Soak Verification Harness (`tests/test_rollback.cpp`).

---

## 1. Intent & Why

Milestones 1.1 and 1.2 built a zero-dependency, deterministic C++20 Smash 64 combat core (`edgecase_sim`) with an 812-byte padding-free `GameState` running 6-player active combat in ~`12 µs/frame` (Release).

Milestones 1.3 & 1.4 prove Edgecase's North Star — **zero-lag, desync-free 6-player online play** — before any SDL3/OpenGL presentation begins in Phase 2:
1. Build a self-contained, zero-external-dependency GGPO-style rollback manager (`net/rollback.hpp/.cpp`) with a 16-frame POD snapshot ring buffer, constant 2-frame input delay, last-input-repeat prediction, automatic rollback/resimulation up to 8 frames, and live confirmed-frame `FNV-1a` desync detection.
2. Build a clean transport abstraction and deterministic loopback network simulator (`net/transport.hpp/.cpp`) with redundant 8-frame input packets (healing packet drops/reordering automatically), configurable ping/jitter/drop/forced-rollback bursts, and a clean boundary ready for UDP or Steam Networking Sockets in Phase 2.
3. Pass the **Phase 1 Exit Gate** (`tests/test_rollback.cpp`): 6 independent simulated clients complete **10,000 confirmed frames** under artificial latency (`80 ms` ping, `15 ms` jitter, forced 6-frame rollbacks) with **0 checksum mismatches** (both across all 6 clients and against a 7th zero-latency golden reference) and average single-frame resimulation time well under `1.0 ms`.

---

## 2. Goals, Non-Goals, and Anti-Goals

### Goals (Milestones 1.3 & 1.4)
- Upgrade `edgecase_net` in `CMakeLists.txt` from an `INTERFACE` stub to a `STATIC` library compiling `net/rollback.cpp` and `net/transport.cpp`, linking `edgecase_sim` (`PUBLIC`) and `edgecase_warnings` (`PRIVATE`). Keep `edgecase_sim` strictly untouched and zero-dependency.
- Implement `net/transport.hpp` & `net/transport.cpp`:
  - Compact POD `InputPacket` carrying redundant input history (`kRedundantInputCount = 8` frames) + piggybacked confirmed sync checksum (`sync_frame`, `sync_checksum`) for online desync detection.
  - Pure `ITransport` interface (`send_to_peer`, `poll_packet`).
  - Deterministic `LoopbackNetwork` & `LoopbackPeerTransport` supporting up to 6 simulated clients with per-link configurable RTT/one-way latency, jitter, packet drop rate, packet reordering, and forced rollback stall bursts (driven deterministically by `sim::Xorshift32`, zero OS timers or sleeps).
- Implement `net/rollback.hpp` & `net/rollback.cpp`:
  - `RollbackConfig` (`player_count`, `local_player`, `input_delay` default `2`, `max_rollback` default `8`).
  - `RollbackSession`:
    - 16-frame POD snapshot ring buffer (`std::array<SnapshotSlot, 16>`, ~13 KB).
    - Per-player 64-frame input history ring buffer tracking confirmed input, predicted input, and whether a frame was stepped with a prediction.
    - Startup delay framing (`0 .. input_delay - 1` pre-confirmed as neutral `PlayerInput{}`).
    - Automatic rollback & resimulation on remote misprediction (up to `max_rollback = 8` frames).
    - Safe stall (`StepStatus::WaitingForPeers`) when any remote peer lags more than `max_rollback` frames behind `local_frame` so unconfirmed snapshots can never be overwritten.
    - Confirmed-frame `FNV-1a` checksum history (`confirmed_checksum(frame)`) + remote sync checksum mismatch detection (`desync_detected()`).
    - Live telemetry (`RollbackStats`: `rollback_count`, `frames_resimulated`, `max_rollback_depth`, `stall_frames`, `packets_sent`, `packets_received`).
- Implement `tests/test_rollback.cpp` (registered in CTest as `rollback_tests`):
  - Unit tests covering snapshot ring buffer wrap-around, 2-frame input delay startup, single-frame & multi-frame misprediction rollback matching ground truth, 8-frame rollback cap stall & recovery, packet drop/reordering recovery via redundant 8-frame packets, and intentional 1-byte desync detection.
  - **Phase 1 Exit Gate Soak Test:** 6 independent `RollbackSession` clients + 6 independent `GameState` instances running active Smash 64 combat over `LoopbackNetwork` (`80 ms` RTT / `40 ms` one-way, `±15 ms` jitter, periodic forced 6-frame rollback spikes) for **10,000 confirmed frames** — verifying **0 checksum mismatches** against each other AND against a 7th zero-latency ground-truth reference, verifying `max_rollback_depth >= 6`, and verifying average single-frame resimulation time `< 1.0 ms` (in Release).

### Non-Goals (Deferred to Phase 2+)
- Real OS UDP sockets, NAT traversal, or Steam Networking Sockets implementation (**Phase 2+** — plugs into `ITransport`).
- Time-sync / frame-advantage pacing micro-adjustments (wall-clock 59.5/60.5 Hz host pacing lives in `app/` main loop in Phase 2).
- SDL3, OpenGL, Dear ImGui rollback/latency visualizer (**Phase 2**).

### Anti-Goals (Failure Conditions)
- Adding ANY dependency from `sim/` back onto `net/` or adding floats/OS headers/heap allocations to `sim/`.
- Overwriting an unconfirmed snapshot in the 16-frame ring buffer when a peer lags beyond `max_rollback` frames (silent unrecoverable desync).
- Using non-deterministic `<random>` or wall-clock `sleep` inside `LoopbackNetwork` (soak test must be 100% reproducible from seed and fast).
- Ignoring stale or out-of-order packets incorrectly so a late duplicate overwrites a newer input or triggers a spurious rollback.

---

## 3. Constraints

- C++20, CMake 4.2.3, MSVC 14.50 (`/W4 /permissive-` warning-clean) and portable standard C++20 (`-Wall -Wextra -Wpedantic` clean).
- Zero external libraries in `net/` (`edgecase_net` links only `edgecase_sim` and C++20 standard library).
- Remove obsolete `net/rollback_stub.hpp` once replaced by `net/rollback.hpp` and `net/transport.hpp`.
- `kSnapshotBufferSize = 16`, `kDefaultInputDelay = 2`, `kMaxRollbackFrames = 8`, `kRedundantInputCount = 8`, `kMaxPlayers = 6`.

---

## 4. Approaches Considered & Decision

1. **Approach A — Custom Zero-Dependency GGPO-Style Rollback + Pluggable `ITransport` (Selected):** Lightweight C++20 rollback ring buffer (~13 KB snapshots), redundant 8-frame input packets, and deterministic loopback network simulator ready to swap in UDP / Steam Sockets in Phase 2.
2. **Approach B — External `pond3r/ggpo` Library:** Legacy WinSock-coupled C++ library requiring transport surgery for both headless deterministic soak testing and Steam Networking Sockets.

**Decision:** User selected **Approach A**.

---

## 5. Architecture & Module Design

### 5.1 Repository & CMake Additions
```text
net/
├── transport.hpp      # InputPacket, ITransport, NetworkSimConfig, LoopbackNetwork
├── transport.cpp
├── rollback.hpp       # RollbackConfig, RollbackStats, StepStatus, RollbackSession
└── rollback.cpp
tests/
└── test_rollback.cpp  # Rollback unit tests + 6-player 10,000-frame Phase 1 Exit Gate
```
- `edgecase_net` becomes `STATIC` (`net/rollback.cpp`, `net/transport.cpp`), linking `edgecase_sim` (`PUBLIC`) and `edgecase_warnings` (`PRIVATE`).
- `edgecase_rollback_tests` executable links `edgecase_net` and `edgecase_warnings`, registered with CTest as `rollback_tests`.

---

### 5.2 Transport & Loopback Network Simulator (`net/transport.hpp`, `net/transport.cpp`)

- **Constants:**
  - `inline constexpr std::size_t kRedundantInputCount = 8;`
  - `inline constexpr uint32_t kNoFrame = 0xFFFFFFFFu;`
- **`struct InputPacket`** (trivially copyable, padding-free POD wire packet, ready for raw UDP / Steam Sockets send in Phase 2 — *builder call: includes `ack_frame` in the 8-byte alignment slot at 0 extra wire bytes for burst-loss recovery*):
  - `uint64_t sync_checksum{0}` — 64-bit `FNV-1a` checksum at `sync_frame`
  - `uint32_t latest_frame{0}` — frame index of `inputs[0]` (highest frame carried in this packet)
  - `uint32_t ack_frame{kNoFrame}` — sender's highest contiguous confirmed frame *from the destination peer* (`confirmed_frame_[dest_player]`), enabling per-peer targeted retransmission when burst drops exceed 8 frames
  - `uint32_t sync_frame{kNoFrame}` — latest confirmed `GameState::frame` for which `sync_checksum` was computed (or `kNoFrame` if none yet)
  - `std::array<sim::PlayerInput, kRedundantInputCount> inputs{}` — `inputs[k]` is input for `latest_frame - k` (for `0 <= k < count`)
  - `uint8_t sender_player{0}`
  - `uint8_t count{0}` (`1..kRedundantInputCount`)
  - `uint8_t _pad[2]{0, 0}`
  - `static_assert(sizeof(InputPacket) == 56 && std::is_trivially_copyable_v<InputPacket> && std::has_unique_object_representations_v<InputPacket>);`
  - Compact, zero-padding size: `8 + 4 + 4 + 4 + 32 + 4 = 56 bytes` per packet!
- **`class ITransport`:**
  - `virtual ~ITransport() = default;`
  - `virtual void send_to_peer(uint8_t dest_player, const InputPacket& packet) = 0;`
  - `virtual bool poll_packet(InputPacket& out_packet) = 0;`
- **Deterministic `LoopbackNetwork` (`net/transport.hpp/.cpp`):**
  - Models a discrete-tick simulated network shared by up to `kMaxPlayers` (6) peers.
  - `struct NetworkSimConfig`:
    - `uint32_t seed{0x5A5A5A5Au}` — drives `sim::Xorshift32` for deterministic jitter & drops
    - `uint32_t one_way_latency_ms{40}` — `40 ms` one-way = `80 ms` RTT ping
    - `uint32_t jitter_ms{15}` — uniform `[-jitter_ms, +jitter_ms]` per packet (clamped `>= 0 ms`), naturally causing packet reordering as well as variable delay
    - `uint32_t packet_drop_percent{0}` — `0..100` probability of dropping a packet (for loss-recovery tests; `0` or non-zero configurable)
    - `uint32_t forced_spike_period_ticks{0}` — if `> 0`, every `N` ticks triggers a deterministic forced-rollback delay burst on rotating peer `(tick / N) % player_count`
    - `uint32_t forced_spike_extra_frames{0}` — extra ticks to hold packets during a forced spike (e.g., `6` extra frames on top of base `2–3` frame latency, with `2`-frame input delay, forces genuine **6-frame rollbacks** without exceeding the 8-frame cap!)
  - Conversion from ms to discrete 60 Hz ticks: `delay_ticks = (effective_ms * 60 + 500) / 1000` (rounded nearest tick, pure integer math).
  - Each `send_to_peer(dest, packet)` enqueues `{deliver_tick = current_tick + delay_ticks, seq, dest, packet}` into a fixed-order in-flight queue (sorted/scanned deterministically by `deliver_tick`, then `seq`).
  - `advance_network_tick()` increments `current_tick` by 1 and moves all due in-flight packets (`deliver_tick <= current_tick`) into each destination peer's receive queue.
  - `LoopbackPeerTransport` implements `ITransport` for a given `peer_index` attached to a `LoopbackNetwork&`.

---

### 5.3 Rollback Session & 16-Frame Ring Buffer (`net/rollback.hpp`, `net/rollback.cpp`)

- **Constants:**
  - `inline constexpr std::size_t kSnapshotBufferSize = 16;`
  - `inline constexpr std::size_t kInputHistorySize = 64;`
  - `inline constexpr uint32_t kDefaultInputDelay = 2;`
  - `inline constexpr uint32_t kMaxRollbackFrames = 8;`
- **`struct RollbackConfig`:**
  - `uint8_t player_count{2}` (clamped `[1, kMaxPlayers]`)
  - `uint8_t local_player{0}` (must be `< player_count`)
  - `uint32_t input_delay{kDefaultInputDelay}` (clamped `[0, 4]`)
  - `uint32_t max_rollback{kMaxRollbackFrames}` (clamped `[1, kMaxRollbackFrames]`)
- **`enum class StepStatus : uint8_t { Advanced = 0, WaitingForPeers = 1 };`**
- **`struct RollbackStats`:**
  - `uint64_t rollback_count{0}`
  - `uint64_t frames_resimulated{0}`
  - `uint32_t max_rollback_depth{0}`
  - `uint64_t stall_frames{0}`
  - `uint64_t packets_sent{0}`
  - `uint64_t packets_received{0}`
  - `uint64_t desync_count{0}`
  - `uint32_t first_desync_frame{kNoFrame}`
- **`class RollbackSession`:**
  - **Owned State (no shared memory between peers):**
    - `sim::GameState current_state_`
    - `std::array<SnapshotSlot, kSnapshotBufferSize> snapshots_` (`SnapshotSlot { sim::GameState state; bool valid; }`) — `snapshots_[F % 16]` always stores the `GameState` with `state.frame == F`!
    - `std::array<std::array<InputSlot, kInputHistorySize>, sim::kMaxPlayers> input_history_` (`InputSlot { uint32_t frame; sim::PlayerInput confirmed_input; sim::PlayerInput predicted_input; bool has_confirmed; bool simulated_with_prediction; }`)
    - `std::array<uint32_t, sim::kMaxPlayers> confirmed_frame_` (highest contiguous confirmed input frame for player `p`, or `kNoFrame` before any confirmed frame)
    - `std::array<uint32_t, sim::kMaxPlayers> remote_ack_frame_` (highest frame peer `p` has acknowledged receiving from `local_player`, initialized to `input_delay - 1` or `kNoFrame` when `input_delay == 0`)
    - `std::array<ChecksumSlot, kInputHistorySize> confirmed_checksums_` (`ChecksumSlot { uint32_t state_frame; uint64_t hash; bool valid; }` storing the confirmed post-step `FNV-1a` checksum at `state.frame`)
    - `uint32_t local_frame_{0}` (matches `current_state_.frame`)
    - `uint32_t last_synced_input_frame_{kNoFrame}` (highest input frame `sf` whose post-step state `sf + 1` is confirmed across all active peers)
    - `uint32_t earliest_mispredicted_frame_{kNoFrame}`
    - `ITransport* transport_{nullptr}`
    - `RollbackConfig config_{}`
    - `RollbackStats stats_{}`
  - **Initialization (`RollbackSession(const sim::GameState& initial_state, const RollbackConfig& config, ITransport* transport)`):**
    - Copies `initial_state` into `current_state_` (`local_frame_ = initial_state.frame`, normally `0`), saves `snapshots_[0] = {current_state_, true}`.
    - Pre-confirms neutral `PlayerInput{}` for frames `0 .. config.input_delay - 1` across ALL active players (`0 .. player_count - 1`) so `confirmed_frame_[p] = config.input_delay - 1` (or `kNoFrame` if `input_delay == 0`).
  - **Network Receive (`void poll_remote_inputs()`):**
    - Drains all packets from `transport_->poll_packet(pkt)`.
    - Validates `pkt.sender_player < config_.player_count`, `pkt.sender_player != config_.local_player`, `pkt.count <= kRedundantInputCount`.
    - For each entry `k` in `0 .. pkt.count - 1` (`if (pkt.latest_frame < k) continue; f = pkt.latest_frame - k`):
      - Skip if `f` is already confirmed at `input_history_[p][f % 64]` (`slot.has_confirmed && slot.frame == f`), or if `last_synced_input_frame_ != kNoFrame && f <= last_synced_input_frame_`, or if `f >= local_frame_ + kInputHistorySize / 2` (out-of-window guard).
      - Store `slot.confirmed_input = pkt.inputs[k]`, `slot.has_confirmed = true`, `slot.frame = f`.
      - If `f < local_frame_` AND `slot.simulated_with_prediction` AND `slot.predicted_input != pkt.inputs[k]`:
        - `earliest_mispredicted_frame_ = min(earliest_mispredicted_frame_, f)`!
    - Advance `confirmed_frame_[p]` contiguously forward while the next frame slot has `has_confirmed && slot.frame == next_f`.
    - **Ack Tracking:** Update `remote_ack_frame_[p]` monotonically when `pkt.ack_frame != kNoFrame` (taking the larger frame so out-of-order packets never regress `remote_ack_frame_[p]`).
    - **Live Desync Check:** If `pkt.sync_frame != kNoFrame`: look up `confirmed_checksums_[pkt.sync_frame % 64]`; if valid with `state_frame == pkt.sync_frame` and `hash != pkt.sync_checksum`, increment `stats_.desync_count` and record `first_desync_frame`! (Also keep a tiny pending remote checksum slot per peer so if the remote peer is slightly ahead of our `last_synced_input_frame_`, we compare as soon as our local `confirmed_checksums_` catches up to `pkt.sync_frame`!)
  - **Prediction Rule (`predict_input(player p, frame f)`):**
    - If `confirmed_frame_[p] != kNoFrame`: return `input_history_[p][confirmed_frame_[p] % 64].confirmed_input` (classic GGPO last-confirmed-input repeat!).
    - Else: return neutral `PlayerInput{}`.
  - **Rollback & Resimulation (`bool apply_pending_rollback()`):**
    - If `earliest_mispredicted_frame_ == kNoFrame` or `earliest_mispredicted_frame_ >= local_frame_`, clear and return `false`.
    - Let `rollback_from = earliest_mispredicted_frame_`, `depth = local_frame_ - rollback_from`.
    - Restore `current_state_ = snapshots_[rollback_from % kSnapshotBufferSize].state` (guaranteed `current_state_.frame == rollback_from` because stall guard ensures `depth <= max_rollback <= 8 < 16`!).
    - Loop `f = rollback_from` to `local_frame_ - 1`:
      - Assemble `FrameInputs` for `f` (confirmed if available, else `predict_input(p, f)` updating `predicted_input` & `simulated_with_prediction`).
      - `sim::step_frame(current_state_, frame_inputs)`.
      - Save `snapshots_[(f + 1) % kSnapshotBufferSize] = {current_state_, true}`.
    - Update `stats_.rollback_count++`, `stats_.frames_resimulated += depth`, `stats_.max_rollback_depth = max(stats_.max_rollback_depth, depth)`.
    - Clear `earliest_mispredicted_frame_ = kNoFrame`; return `true`.
  - **Confirmed Sync Advancement (`void advance_confirmed_sync()`):**
    - Compute `min_conf = min_{p < player_count} confirmed_frame_[p]`. If any peer is `kNoFrame`, return.
    - While `(last_synced_input_frame_ == kNoFrame ? 0u : last_synced_input_frame_ + 1u) <= min_conf` AND `next_input_f < local_frame_`:
      - `post_frame = next_input_f + 1u`.
      - Compute `h = sim::checksum(snapshots_[post_frame % kSnapshotBufferSize].state)` and store in `confirmed_checksums_[post_frame % kInputHistorySize] = {post_frame, h, true}`.
      - Advance `last_synced_input_frame_ = next_input_f`.
      - Compare against any stored pending remote sync checksums for `post_frame`!
  - **Main Per-Tick Entry (`StepStatus advance_frame(const sim::PlayerInput& local_input)`):**
    1. `poll_remote_inputs()`.
    2. `apply_pending_rollback()`.
    3. `advance_confirmed_sync()`.
    4. **Rollback-cap stall guard:** Compute `unconfirmed_ahead`:
       - Let `next_unconfirmed = (min_conf == kNoFrame) ? 0u : (min_conf + 1u)`.
       - If `local_frame_ >= next_unconfirmed && (local_frame_ - next_unconfirmed) >= config_.max_rollback`:
         - Increment `stats_.stall_frames`.
         - Call `send_keepalive()` so stalled/lagging remote peers receive targeted retransmissions starting from their `remote_ack_frame_[p] + 1`!
         - Return `StepStatus::WaitingForPeers`.
    5. Schedule `local_input` at `target_frame = local_frame_ + config_.input_delay`:
       - Record confirmed input in `input_history_[local_player][target_frame % 64]` and advance `confirmed_frame_[local_player]`.
       - For each remote peer `dest != local_player`, build a targeted `InputPacket` carrying up to `kRedundantInputCount = 8` frames ending at `end_frame = min(target_frame, next_needed + kRedundantInputCount - 1)` where `next_needed = (remote_ack_frame_[dest] == kNoFrame) ? 0u : (remote_ack_frame_[dest] + 1u)` (guarantees missing frame `next_needed` is always inside the 8-frame window even after multi-frame burst drops!), stamping `ack_frame = confirmed_frame_[dest]` plus latest `sync_frame`/`sync_checksum`, and send via `transport_->send_to_peer(dest, pkt)`.
    6. Save pre-step snapshot `snapshots_[local_frame_ % kSnapshotBufferSize] = {current_state_, true}`.
    7. Assemble `FrameInputs` for `local_frame_` (using confirmed inputs or `predict_input`, recording `predicted_input` + `simulated_with_prediction`).
    8. Call `sim::step_frame(current_state_, frame_inputs)`.
    9. Increment `local_frame_` and save post-step snapshot `snapshots_[local_frame_ % kSnapshotBufferSize] = {current_state_, true}`.
    10. `advance_confirmed_sync()`.
    11. Return `StepStatus::Advanced`.
  - **Inspection & Receive/Keepalive API:** `state()`, `local_frame()`, `last_synced_state_frame()`, `confirmed_checksum(uint32_t state_frame, uint64_t& out_hash)`, `stats()`, `desync_detected()`.
  - **`void poll_and_resimulate()` (strictly receive-only — *builder call*):** Drains incoming packets, applies any pending rollback, and advances `last_synced_input_frame_` without advancing `local_frame_` or transmitting packets (safe to call multiple times per tick in Phase 2 socket-drain loops).
  - **`void send_keepalive()` (explicit retransmit — *builder call*):** Sends targeted per-peer `InputPacket`s to any remote peer whose `remote_ack_frame_[dest]` lags behind our `confirmed_frame_[local_player]` (used during stall ticks and end-of-match flush under packet loss so final frames always drain reliably!).

---

## 6. Verification & Exit Gate Plan (`tests/test_rollback.cpp`)

1. **`test_rollback_ring_buffer_and_input_delay_startup`:** Verify `input_delay = 2` schedules local inputs 2 frames ahead while frames `0..1` are pre-confirmed neutral, and verify 16-frame snapshot buffer wraps cleanly past 100+ frames.
2. **`test_rollback_misprediction_matches_ground_truth`:** Deliberately delay P1's attack input by 5 frames on a 2-player match so P0 mispredicts neutral for 5 frames, then deliver P1's packet -> verify P0 rolls back 5 frames, resimulates, and lands on the **bit-exact** same `FNV-1a` checksum as a zero-latency reference simulation!
3. **`test_rollback_cap_stall_and_recovery`:** Hold P1's packets for 20 ticks (`> max_rollback = 8`) -> verify P0 stalls with `StepStatus::WaitingForPeers` (never exceeding `max_rollback = 8` depth or corrupting snapshots), then release packets and verify P0 resumes and matches ground truth identically.
4. **`test_packet_drop_and_reordering_recovery`:** Run 2-player and 4-player active combat over `LoopbackNetwork` with `40 ms` one-way latency, `15 ms` jitter (reordering), and `15%` packet drop rate over 500 frames -> verify redundant 8-frame packets self-heal every drop with **0 checksum mismatches**!
5. **`test_live_desync_detection`:** Corrupt 1 byte inside P1's `GameState` mid-match (via test-only accessor or corrupting remote sync checksum in a mock packet) -> verify P0 immediately sets `desync_detected() == true` and reports exact `first_desync_frame`.
6. **`test_six_player_10000_frame_soak_exit_gate` (Phase 1 Exit Gate):**
   - 6 independent `RollbackSession` clients (`player_count = 6`, `input_delay = 2`, `max_rollback = 8`) connected via `LoopbackNetwork` configured with:
     - `one_way_latency_ms = 40` (`80 ms` ping RTT)
     - `jitter_ms = 15` (`±15 ms` jitter)
     - `forced_spike_period_ticks = 250`, `forced_spike_extra_frames = 6` (forces genuine **6-frame rollbacks** throughout the match!)
   - Plus a 7th **zero-latency ground-truth `GameState`** stepped linearly with the exact same 6-player inputs (offset by `input_delay = 2`, with infinite stocks `starting_stocks = 0` so all 6 fighters fight actively for all 10,000 frames — jumping, attacking, throwing projectiles, grabbing, shielding, recovering onto ledges, and scoring KOs/respawns!).
   - Advance all 6 peers until every peer reaches `local_frame == 10000`, then flush in-flight packets so every peer confirms all 10,000 frames (`last_synced_state_frame() == 10000`).
   - **Exit Gate Assertions:**
     - **0 checksum mismatches** across all 6 clients AND against the golden ground-truth reference on EVERY SINGLE ONE of the 10,000 confirmed frames (checked on every frame as each peer confirms it!).
     - `desync_detected() == false` on all 6 peers.
     - Forced deep rollbacks actually happened: `max_rollback_depth >= 6` and total `rollback_count > 100`.
     - Measure total wall-clock time spent resimulating (or total per-frame sim+resim average) and assert **average single-frame resimulation time `< 1.0 ms`** on Release (printing exact microseconds/frame!).

---

## 7. Left to the Builder

- Exact internal storage of `LoopbackNetwork`'s in-flight queue (e.g., `std::vector` in `net/transport.cpp` is fine since `net/` is outside `sim/`, or fixed-capacity ring buffer — keeping deterministic ordering by `(deliver_tick, sequence)`).
- Exact synthetic 6-player combat input generator inside `tests/test_rollback.cpp` (as long as inputs vary every few frames so mispredictions actually happen during forced 6-frame spikes and all 6 fighters actively fight across all 10,000 frames!).
- Exact test-hook mechanism for verifying live desync detection (e.g., injecting a `InputPacket` with a corrupted `sync_checksum` through a mock `ITransport` cleanly tests the production desync path without adding any test-only backdoor to `RollbackSession`!).

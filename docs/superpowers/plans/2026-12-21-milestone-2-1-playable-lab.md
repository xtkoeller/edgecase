# Edgecase Milestone 2.1 (Playable 3D Arena, Training Lab & Core Feel Tools) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Build the first playable PC desktop build (`edgecase_app`) rendering the deterministic 19-bone 3D fighter and Arena stage via SDL3 + OpenGL 3.3 Core (Option A — Faceted Telemetry Mannequin) with live controller/keyboard play, a Training Lab dummy, 600-frame Pause/Step/Rewind scrubber, live `SimRules` physics + SDI/DI tuning, procedural feel audio, and a live Rollback Latency Simulator.

**Architecture:** Extend `sim/` with a zero-dependency fixed-point `SimRules` bundle plus Hitlag SDI, tunable Trajectory DI, and Phase 1 deferred fixes while keeping all existing Phase 1 APIs source-compatible; extend `net/` with optional `const sim::SimRules*` on `RollbackSession` and live config/spike controls on `LoopbackNetwork`; build a cleanly layered `app/` executable (pure testable Lab/Session logic, procedural camera/audio, minimal GL 3.3 loader + modular Option A renderer, SDL3 input driver, Dear ImGui HUD & Lab drawer).

**Tech Stack:** C++20, CMake 3.20+ (Visual Studio 18 2026 / MSVC `/W4 /permissive- /utf-8`), SDL3 (`release-3.2.30` via `FetchContent`), Dear ImGui (`v1.91.9b` via `FetchContent`), OpenGL 3.3 Core (via `SDL_GL_GetProcAddress`), CTest.

**Spec:** [2026-12-21-milestone-2-1-playable-lab-design.md](file:///d:/EDGECASE/docs/superpowers/specs/2026-12-21-milestone-2-1-playable-lab-design.md)

## Global Constraints

- `sim/` MUST contain zero `float`, `double`, `<cmath>`, `<math.h>`, SDL3, OpenGL, ImGui, OS headers, `<iostream>`, `<random>`, `<vector>`, `<unordered_map>`, `<chrono>`, or heap allocations.
- `sim::GameState` remains `sizeof == 812`, `trivially_copyable`, `standard_layout`, `has_unique_object_representations`. `SimRules` lives strictly outside `GameState`.
- `edgecase_sim` links zero external libraries; `edgecase_net` links `edgecase_sim` PUBLIC only; `edgecase_app` is gated behind `option(EDGECASE_BUILD_APP "..." ON)` and links `edgecase_net`, SDL3 (static), Dear ImGui (static), and system OpenGL.
- All Edgecase targets compile cleanly at `/W4 /permissive- /utf-8` (0 warnings in Edgecase code; third-party targets isolated via `SYSTEM` includes).
- All 43 existing Phase 1 tests continue to pass unchanged without modifying Phase 1 call sites.
- Renderer MUST compute every limb, hurtbox, and hitbox directly from `sim::sample_fighter_pose(fighter, rules)` and `sim::bone_world_point()`.
- Pinned FetchContent tags: `SDL` `release-3.2.30` (`SDL_STATIC ON`, `SDL_SHARED OFF`, `SDL_TESTS OFF`, `SDL_TEST_LIBRARY OFF`); `imgui` `v1.91.9b`.

## Review Focus

1. **SDI solid-stage clipping:** Tapping SDI downward/inward while grounded or beside a solid stage wall must clamp above `stage.floor_y` (when grounded) and resolve solid-stage interior penetration so fighters never clip inside the stage (pinned in Task 1).
2. **Trajectory DI floor guard & left/right symmetry:** Applying Trajectory DI on a grounded hit cannot drive `knockback_vel.y < 0` into the floor, and mirrored left/right hits with mirrored DI sticks must produce exact negated X and equal Y launch velocities (pinned in Task 1).
3. **600-frame rewind wrap-around & rollback scrub-resume:** Advancing past 600 frames (`> kRewindCapacity`), scrubbing back, and resuming (both locally and with Rollback Stress Mode active) must truncate future history, rebuild peers cleanly from the scrubbed state, and maintain `desync_count == 0` (pinned in Task 3).
4. **Live `SimRules` / `input_delay` edits under Rollback Stress Mode:** Changing `SimRules` or `input_delay` mid-match must rebuild peers cleanly without stale-packet desyncs and preserve cumulative `RollbackStats`, while Ping/Jitter/Drop/Spike mutate `LoopbackNetwork` live without rebuilding peers (pinned in Task 3).
5. **Degenerate viewport & ImGui input arbitration:** Minimized/zero-sized viewports (`0x0`) must never produce NaN/Inf in camera projection, and `ImGui::GetIO().WantCaptureKeyboard` must suppress keyboard fighter inputs while leaving connected gamepads responsive (pinned in Tasks 4 & 6).

---

### Task 1: Runtime `SimRules`, Smash 64 SDI + Tunable Trajectory DI & Phase 1 Deferred Polish (`sim/`)

**Files:**
- Create: `sim/rules.hpp`
- Modify: `sim/anim.hpp`, `sim/physics.hpp`, `sim/physics.cpp`, `sim/combat.hpp`, `sim/combat.cpp`, `sim/sim.hpp`, `sim/sim.cpp`, `CMakeLists.txt`
- Test: `tests/test_rules_and_di.cpp`

**Interfaces:**
- Consumes: `sim/fixed.hpp`, `sim/character.hpp`, `sim/stage.hpp`, `sim/moves.hpp`, `sim/skeleton.hpp`, `sim/state.hpp`
- Produces:
  - `struct edgecase::sim::PhysicsTuning` (`kb_to_vel_scale`, `launch_decay_per_frame`, `tumble_kb_threshold`, `hitstun_bounce_restitution`, `hitstun_multiplier`, `crouch_cancel_ratio`, `hitlag_scale`, `sdi_distance`, `di_max_angle`, `shield_drain_per_frame`, `shield_regen_per_frame`, `stick_deadzone`, `smash_stick_threshold`, `smash_tap_window`)
  - `struct edgecase::sim::SimRules` (`physics`, `characters`, `stages`, `moves`, `static constexpr SimRules defaults() noexcept`, `character(CharacterId)`, `stage(StageId)`, `move(MoveId)`)
  - `const SimRules& edgecase::sim::default_rules() noexcept`
  - `uint64_t edgecase::sim::checksum_rules(const SimRules& rules) noexcept`
  - `SkeletonWorldPose sample_fighter_pose(const FighterState& fighter, const SimRules& rules) noexcept` (plus existing 1-arg overload)
  - `GameState init_game_state(uint32_t seed, uint8_t player_count, const std::array<CharacterId, kMaxPlayers>& roster, uint8_t starting_stocks, const SimRules& rules) noexcept` (plus 4-arg default)
  - `void step_frame(GameState& state, const FrameInputs& inputs, const SimRules& rules) noexcept` (plus 2-arg overload)

- [ ] **Step 1: Write the failing test `tests/test_rules_and_di.cpp` and register `edgecase_rules_and_di_tests` in `CMakeLists.txt`**

Write tests in `tests/test_rules_and_di.cpp`:
1. `test_default_rules_parity_and_checksum`: 2-arg `step_frame(a, in)` and 3-arg `step_frame(b, in, SimRules::defaults())` produce identical `checksum` on every frame across 180 frames of active 2P combat; `checksum_rules(r1) != checksum_rules(r2)` when any field changes.
2. `test_custom_rules_gravity_kb_and_hitlag_scale`: doubling `characters[0].gravity` lowers full-hop apex; doubling `physics.kb_to_vel_scale` doubles launch speed; `physics.hitlag_scale = Fixed32::from_int(2)` doubles hitlag frames; `hitlag_scale = Fixed32::zero()` gives `0` hitlag frames; custom runs are deterministically reproducible.
3. `test_hitlag_sdi_nudge_and_solid_stage_clamp` *(Review Focus #1)*: fresh stick tap during `Hitlag` shifts defender `pos` by `sdi_distance` (`0.35`), holding the same stick on the next frame does NOT re-trigger SDI, tapping down while grounded keeps `pos.y >= stage.floor_y`, and tapping inward beside the right stage wall (`x = 14.4, y = -1.5`) never clips inside `(left_wall, right_wall)`. Attacker melee hitlag does not move the attacker on stick tap.
4. `test_trajectory_di_angle_floor_guard_and_symmetry` *(Review Focus #2)*: holding perpendicular stick on Hitlag exit rotates `knockback_vel` by `±di_max_angle` (`18°`) while preserving speed; `di_max_angle = 0` produces `0°` rotation; downward DI on a grounded hit never produces `knockback_vel.y < 0`; mirrored left/right hits with mirrored DI sticks produce `kb_l.x == -kb_r.x && kb_l.y == kb_r.y`.
5. `test_deferred_polish_kb_overflow_priority_shieldstun_and_anim_clips`: `compute_smash64_knockback(999, 40, 1.0, 1.0, 20, 1.0)` does not saturate/overflow `Q16.16` (stays near `2948`); a custom move with hitbox priorities `{5, 2}` hits with priority `2` first; sliding off a platform while in `Shield` with `shieldstun_frames > 0` clears `shieldstun_frames` to `0`; `sample_fighter_pose` produces distinct non-Idle bone poses for `LedgeClimb`, `LedgeDrop`, `Respawn`, and `ShieldBreak`.

- [ ] **Step 2: Run build to verify `edgecase_rules_and_di_tests` fails to compile**

Run: `cmake -S d:\EDGECASE -B d:\EDGECASE\build; cmake --build d:\EDGECASE\build --config Debug --target edgecase_rules_and_di_tests`
Expected: FAIL (missing `sim/rules.hpp` and new overloads).

- [ ] **Step 3: Implement `sim/rules.hpp` and thread `const SimRules&` + SDI/DI + deferred fixes through `sim/`**

- Create `sim/rules.hpp`: define `PhysicsTuning`, `SimRules` (with `defaults()`, `character()`, `stage()`, `move()`), `default_rules()`, and `checksum_rules()` (explicit field-by-field FNV-1a over raw fixed/int values so padding never affects hash). Zero floats, zero external deps.
- Update `sim/anim.hpp`:
  - Add distinct clips in `clip_for_state`:
    - `LedgeClimb`: 3 keyframes (`0 -> 8 -> 16`) pulling `Pelvis.y` from `-1.35` to `0` while shoulders push from `160°` down to `20°`.
    - `LedgeDrop`: tucked falling pose (`HipL/R` tucked, arms raised `110°`).
    - `Respawn`: calm poised hover (`Pelvis` slight hover, arms folded/ready, legs slightly split).
    - `ShieldBreak`: looping swaying dizzy hunch (`Spine` & `Head` sway `±25°`, arms drooping `-25°`).
  - Add `sample_fighter_pose(const FighterState& fighter, const SimRules& rules) noexcept` using `rules.character(fighter.character_id).rest_offsets`; keep 1-arg `sample_fighter_pose(fighter)` forwarding to `default_rules()`.
- Update `sim/combat.hpp/.cpp`:
  - Fix `compute_smash64_knockback`: compute `(post_hit_percent * damage) / 20` using `int64_t` intermediate `((int64_t(post_hit_percent.raw) * int64_t(damage.raw)) >> kFracBits) / 20` converted cleanly via `Fixed32::from_raw(detail::clamp_to_i32(...))`.
  - Add `void step_combat(GameState& state, const SimRules& rules) noexcept` (1-arg forwards to `default_rules()`).
  - Read `rules.character(...)`, `rules.move(...)`, `rules.physics.kb_to_vel_scale`, `hitstun_multiplier`, `crouch_cancel_ratio`, `tumble_kb_threshold`, `hitstun_bounce_restitution`, `hitlag_scale` (scale raw `hl` by `hitlag_scale`: when `hitlag_scale == Fixed32::one()`, keep exact integer `hl`; otherwise `floor_int(Fixed32::from_int(hl_i) * hitlag_scale)` clamped `[0, 65535]`).
  - Generalize hitbox priority loop: iterate active hitboxes in ascending `priority` order by tracking `last_prio` / picking the smallest `priority` strictly greater than `last_prio` across `m.hitboxes[0..hitbox_count-1]` (handles any `uint8_t` priority value).
- Update `sim/physics.hpp/.cpp`:
  - Add `const SimRules& rules` overloads for `release_grab_pair`, `step_physics_pre_combat`, and `step_blast_zones` (existing signatures forward to `default_rules()`).
  - Route all character/stage/move/tuning lookups through `rules` (gravity, speeds, jumps, ledge snapbox, launch decay, bounce restitution, shield drain/regen, stick deadzone, smash threshold/window).
  - Clear `f.shieldstun_frames = 0u` when `!is_supported_on_stage(f, stage)` transitions out of `Shield`.
  - Implement **Hitlag SDI** when `f.hitlag_frames > 0u && f.action_state == ActionState::Hitlag`:
    - Check `rules.physics.sdi_distance > Fixed32::zero()`.
    - Trigger when `(abs(sx) >= 0.70 || abs(sy) >= 0.70)` AND either `(abs(prev_sx) < 0.70 && abs(prev_sy) < 0.70)` OR `(abs(sx - prev_sx) >= 0.50 || abs(sy - prev_sy) >= 0.50)`.
    - Compute unit direction `dir = Vec2{sx, sy} / len` in fixed-point (using `int64_t` scaling like `apply_linear_knockback_decay`), add `dir * sdi_distance` to `f.pos`, clamp `f.pos.y >= stage.floor_y` if `f.grounded != 0u`, and resolve solid-stage interior walls/underside so SDI never enters `[left_wall, right_wall] × [bottom_y, floor_y)`.
  - Implement **Trajectory DI** on the exact tick `f.action_state == ActionState::Hitlag` decrements `f.hitlag_frames` to `0u`:
    - If `rules.physics.di_max_angle > 0u && f.knockback_vel != Vec2::zero() && (abs(sx) >= stick_deadzone || abs(sy) >= stick_deadzone)`:
      - Mirror X into canonical `kb.x >= 0` space (`const bool neg_x = f.knockback_vel.x < Fixed32::zero();`, negate `kb.x` and `sx` when `neg_x`, negate `new_kb.x` back afterward) so left/right DI is 100% bit-exact symmetric!
      - Compute `kb_speed = canon_kb.length()`, `kb_angle = atan2_bam(canon_kb.y, canon_kb.x)`, `ux = cos_bam(kb_angle)`, `uy = sin_bam(kb_angle)`, `perp = clamp(ux * sy - uy * canon_sx, -1, 1)`.
      - `delta = static_cast<int32_t>((int64_t(rules.physics.di_max_angle) * int64_t(perp.raw)) >> kFracBits)`, `new_angle = static_cast<Angle16>(kb_angle + delta)`.
      - Reconstruct `canon_kb = Vec2{cos_bam(new_angle) * kb_speed, sin_bam(new_angle) * kb_speed}`, un-mirror X if `neg_x`.
      - Grounded floor guard: if `f.grounded != 0u && new_kb.y < Fixed32::zero()`, clamp `new_kb.y = Fixed32::zero()`.
- Update `sim/sim.hpp/.cpp`: add `SimRules` overloads for `init_game_state` and `step_frame`.

- [ ] **Step 4: Build and run all `sim/` CTest suites + determinism hygiene scan**

Run:
`cmake --build d:\EDGECASE\build --config Debug; ctest --test-dir d:\EDGECASE\build -C Debug --output-on-failure`
`Select-String -Path d:\EDGECASE\sim\* -Pattern '\b(float|double|cmath|math\.h|windows\.h|SDL|imgui|GL|iostream|random|vector|unordered_map|chrono)\b'`
Expected: All 5 suites PASS (`foundation_tests`, `input_map_tests`, `combat_and_physics_tests`, `rollback_tests`, `rules_and_di_tests`), 0 compiler warnings, 0 forbidden-token matches in `sim/`.

- [ ] **Step 5: Commit**

```powershell
git add sim/rules.hpp sim/anim.hpp sim/combat.hpp sim/combat.cpp sim/physics.hpp sim/physics.cpp sim/sim.hpp sim/sim.cpp tests/test_rules_and_di.cpp CMakeLists.txt
git commit -m "feat(sim): add runtime SimRules, Hitlag SDI, tunable Trajectory DI, and Phase 1 polish"
```

---

### Task 2: `net/` Custom `SimRules` Plumbing & Live `LoopbackNetwork` Controls

**Files:**
- Modify: `net/rollback.hpp`, `net/rollback.cpp`, `net/transport.hpp`, `net/transport.cpp`
- Test: `tests/test_rollback.cpp`

**Interfaces:**
- Consumes: `sim::SimRules`, `sim::default_rules()`, `sim::step_frame(state, inputs, rules)` (Task 1)
- Produces:
  - `RollbackSession(const sim::GameState& initial_state, const RollbackConfig& config, ITransport* transport, const sim::SimRules* rules = nullptr) noexcept`
  - `void LoopbackNetwork::set_one_way_latency_ms(uint32_t ms) noexcept`
  - `void LoopbackNetwork::set_jitter_ms(uint32_t ms) noexcept`
  - `void LoopbackNetwork::set_packet_drop_percent(uint32_t pct) noexcept`
  - `void LoopbackNetwork::trigger_spike(uint32_t hold_ticks) noexcept`

- [ ] **Step 1: Add failing tests to `tests/test_rollback.cpp`**

Add two tests to `tests/test_rollback.cpp`:
1. `test_rollback_custom_sim_rules_parity`: run 2 peers for 300 frames under `40 ms` one-way latency with modified `SimRules` (custom gravity, `kb_to_vel_scale`, `di_max_angle = 0`); assert `desync_count == 0`, checksums match a 3rd golden reference running `step_frame(..., custom_rules)` on every confirmed frame, and final state differs from `SimRules::defaults()`.
2. `test_loopback_live_setters_and_manual_spike`: start 2 peers at `0 ms` latency, advance 60 frames, call `set_one_way_latency_ms(50)`, `set_jitter_ms(10)`, `set_packet_drop_percent(5)`, and `trigger_spike(6)` mid-match without recreating peers; run 180 more frames with active inputs; assert `rollback_count > 0`, `max_rollback_depth >= 4`, `desync_count == 0`, and final confirmed states match golden reference.

- [ ] **Step 2: Run build to verify `edgecase_rollback_tests` fails to compile**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_rollback_tests`
Expected: FAIL (missing `rules` parameter and `LoopbackNetwork` methods).

- [ ] **Step 3: Implement `net/rollback.hpp/.cpp` and `net/transport.hpp/.cpp` updates**

- In `net/rollback.hpp/.cpp`: store `const sim::SimRules* rules_{nullptr};` (initialized from 4th optional constructor parameter, defaulting to `&sim::default_rules()` when `nullptr`), and pass `*rules_` into both `sim::step_frame(current_state_, fi, *rules_)` calls.
- In `net/transport.hpp/.cpp`:
  - Add `uint32_t manual_spike_end_tick_{0};` to `LoopbackNetwork`.
  - Add `set_one_way_latency_ms(uint32_t ms)`, `set_jitter_ms(uint32_t ms)`, `set_packet_drop_percent(uint32_t pct)` (clamped `<= 100u`), and `trigger_spike(uint32_t hold_ticks)` (sets `manual_spike_end_tick_ = std::max(manual_spike_end_tick_, current_tick_ + hold_ticks)`).
  - In `LoopbackNetwork::send`, if `current_tick_ < manual_spike_end_tick_`, raise `deliver_tick` to at least `manual_spike_end_tick_ + base_delay`.

- [ ] **Step 4: Build and run `rollback_tests`**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_rollback_tests; ctest --test-dir d:\EDGECASE\build -C Debug -R rollback_tests --output-on-failure`
Expected: PASS (9/9 rollback tests, 0 warnings).

- [ ] **Step 5: Commit**

```powershell
git add net/rollback.hpp net/rollback.cpp net/transport.hpp net/transport.cpp tests/test_rollback.cpp
git commit -m "feat(net): support custom SimRules in RollbackSession and live tuning/spikes in LoopbackNetwork"
```

---

### Task 3: Headless Training Lab Dummy & Session/Rewind/Rollback Controller (`app/dummy_driver`, `app/session_controller`)

**Files:**
- Create: `app/dummy_driver.hpp`, `app/dummy_driver.cpp`, `app/session_controller.hpp`, `app/session_controller.cpp`
- Modify: `CMakeLists.txt`
- Test: `tests/test_lab_logic.cpp`

**Interfaces:**
- Consumes: `sim::GameState`, `sim::FrameInputs`, `sim::SimRules`, `sim::init_game_state`, `sim::step_frame`, `net::RollbackSession`, `net::LoopbackNetwork`, `net::LoopbackPeerTransport` (Tasks 1–2)
- Produces:
  - `enum class edgecase::app::DummyBehavior : uint8_t { Stand, Crouch, FullHop, ShortHop, Shield, JabSpam, UpSpecialRecover }`
  - `enum class edgecase::app::DummyDIMode : uint8_t { Neutral, TowardCenter, AwayFromCenter, Up, Down }`
  - `enum class edgecase::app::DummyDamageMode : uint8_t { Normal, AutoReset, Locked }`
  - `struct edgecase::app::DummyConfig` (`behavior`, `di_mode`, `damage_mode`, `reset_damage_percent`)
  - `class edgecase::app::DummyDriver` (`sim::PlayerInput compute_input(const sim::GameState& state, std::size_t slot, const DummyConfig& cfg, const sim::SimRules& rules) noexcept`)
  - `enum class edgecase::app::SessionMode : uint8_t { TrainingLab, LocalVersus }`
  - `struct edgecase::app::RollbackSimConfig` (`enabled`, `ping_rtt_ms` default `80`, `jitter_ms` default `15`, `packet_drop_percent` default `0`, `input_delay` default `2`)
  - `class edgecase::app::SessionController`:
    - `static constexpr std::size_t kRewindCapacity = 600;`
    - `SessionController()`
    - `void reset_match(SessionMode mode, uint8_t player_count, uint8_t stocks, uint32_t seed = 0xED6ECA5Eu)`
    - `void reset_dummy(std::size_t dummy_slot = 1)`
    - `void set_rules(const sim::SimRules& rules)`
    - `void set_rollback_config(const RollbackSimConfig& cfg)`
    - `void trigger_rollback_spike(uint32_t hold_ticks = 6)`
    - `void clear_rollback_stats()`
    - `void set_paused(bool paused)` / `bool is_paused() const noexcept`
    - `bool step_one_frame(const sim::FrameInputs& live_inputs, const DummyConfig& dummy_cfg, std::size_t dummy_slot = 1)`
    - `bool step_back_one_frame()`
    - `bool scrub_to_offset(std::size_t offset_from_oldest)`
    - `void advance_live_tick(const sim::FrameInputs& live_inputs, const DummyConfig& dummy_cfg, std::size_t dummy_slot = 1)`
    - Accessors: `state()`, `rules()`, `mode()`, `rollback_config()`, `rollback_stats()`, `history_count()`, `history_cursor()`, `is_damage_override_suspended()`

- [ ] **Step 1: Write failing tests in `tests/test_lab_logic.cpp` and register `edgecase_lab_tests` in `CMakeLists.txt`**

Write tests in `tests/test_lab_logic.cpp` (links `edgecase_net` only — strictly zero SDL/GL):
1. `test_dummy_behaviors_and_hitlag_di_edge`: verify each `DummyBehavior` emits expected inputs (`Crouch` holds down, `FullHop` holds jump across jumpsquat, `ShortHop` releases jump on frame 1 of jumpsquat, `Shield` holds shield, `JabSpam` toggles attack on interval, `UpSpecialRecover` steers toward center and presses jump/up-special when offstage below floor); verify non-`Neutral` `DummyDIMode` emits neutral on Hitlag entry frame (`state_frame == 0` / first hitlag frame) and full DI direction on subsequent Hitlag frames so both SDI and Trajectory DI trigger in `sim::step_frame`.
2. `test_rewind_buffer_wrap_600_and_scrub_resume` *(Review Focus #3)*: advance `SessionController` for `720` frames (`> kRewindCapacity`), verify `history_count() == 600`; pause, step back 30 frames, confirm `state().frame == 690`, scrub to offset `0` (`frame == 121`), resume at offset `570`, advance 10 frames with new inputs and verify future tail was truncated cleanly (`history_count()` grows from `571` to `581`).
3. `test_dummy_damage_auto_reset_locked_and_rollback_suspension`: in local `TrainingLab`, `Locked` keeps dummy at `reset_damage_percent` right after a hit while still launching with KB from `reset_damage_percent + hb.damage`; `AutoReset` restores `reset_damage_percent` after 45 frames outside Hitstun/Hitlag; when Rollback Stress Mode is enabled, `is_damage_override_suspended() == true` and dummy damage is NOT externally mutated.
4. `test_rollback_stress_mode_live_tuning_rules_rebuild_and_scrub_resume` *(Review Focus #3 & #4)*: enable Rollback Stress Mode (`ping_rtt_ms = 80`, `jitter_ms = 15`, `input_delay = 2`) in 2P Lab, run 120 frames, trigger `trigger_rollback_spike(6)`, drag `ping_rtt_ms` to `120` live (verify no peer rebuild / stats accumulate), edit `SimRules` gravity mid-match (verify peer rebuild succeeds, `desync_count == 0`, cumulative `rollback_count` preserved), scrub back 15 frames and resume for 60 more frames (verify `desync_count == 0` and `rollback_count > 0`), and verify explicit `reset_dummy()` resets dummy cleanly with `desync_count == 0`.

- [ ] **Step 2: Run build to verify `edgecase_lab_tests` fails to compile**

Run: `cmake -S d:\EDGECASE -B d:\EDGECASE\build; cmake --build d:\EDGECASE\build --config Debug --target edgecase_lab_tests`
Expected: FAIL (missing `app/dummy_driver.hpp`, `app/session_controller.hpp`).

- [ ] **Step 3: Implement `app/dummy_driver.hpp/.cpp` and `app/session_controller.hpp/.cpp`**

- `DummyDriver`: pure deterministic state-driven generator (no `GameState` mutation). Track `last_hitlag_frame_` / `prev_was_hitlag` per instance so non-`Neutral` DI emits neutral on the very first Hitlag tick seen and snaps to the chosen DI direction on every subsequent Hitlag tick (triggering both SDI and Trajectory DI reliably!).
- `SessionController`:
  - Owns `sim::SimRules`, `sim::GameState` (for local mode), `std::array<sim::GameState, kRewindCapacity>` ring buffer with `history_start_`, `history_count_`, `history_cursor_`.
  - In Rollback Stress Mode: owns `std::unique_ptr<net::LoopbackNetwork>`, `std::array<std::unique_ptr<net::LoopbackPeerTransport>, sim::kMaxPlayers>`, `std::array<std::unique_ptr<net::RollbackSession>, sim::kMaxPlayers>`, plus `net::RollbackStats accumulated_stats_` merged with active Peer 0's `stats()`.
  - `set_rollback_config`: if `enabled`, `input_delay` unchanged and peers already exist, mutate `LoopbackNetwork` live (`set_one_way_latency_ms(ping_rtt_ms / 2)`, `set_jitter_ms`, `set_packet_drop_percent`) without rebuilding peers! Otherwise rebuild peers from `current_state_` after banking Peer 0's stats into `accumulated_stats_`.
  - `set_rules`: update `rules_`; if Rollback Stress Mode is active, bank stats and rebuild peers from `current_state_` so peers never mismatch rules.
  - Scrub-resume: truncates history after `history_cursor_`; if Rollback Stress Mode is active, banks stats and rebuilds peers from the scrubbed `GameState`.
  - `advance_live_tick` in Rollback Stress Mode: feeds each active player's input (substituting `DummyDriver` for `dummy_slot` in `TrainingLab`) into its peer's `RollbackSession::advance_frame`, pumps `LoopbackNetwork::advance_network_tick()`, polls all peers via `poll_and_resimulate()`, records Peer 0's `state()` in the rewind buffer, and leaves `AutoReset`/`Locked` suspended while Rollback Stress Mode is active.

- [ ] **Step 4: Build and run `edgecase_lab_tests`**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_lab_tests; ctest --test-dir d:\EDGECASE\build -C Debug -R lab_tests --output-on-failure`
Expected: PASS (4/4 lab logic tests, 0 warnings).

- [ ] **Step 5: Commit**

```powershell
git add app/dummy_driver.hpp app/dummy_driver.cpp app/session_controller.hpp app/session_controller.cpp tests/test_lab_logic.cpp CMakeLists.txt
git commit -m "feat(app): add headless Training Lab DummyDriver and SessionController with rewind and rollback stress"
```

---

### Task 4: CMake `FetchContent` (`SDL3` + `Dear ImGui`), Minimal GL 3.3 Loader, Dynamic 3D Camera & Procedural Feel Audio

**Files:**
- Modify: `CMakeLists.txt`
- Create: `app/gl_loader.hpp`, `app/gl_loader.cpp`, `app/camera.hpp`, `app/camera.cpp`, `app/audio.hpp`, `app/audio.cpp`
- Test: `tests/test_app_helpers.cpp`

**Interfaces:**
- Consumes: `sim::GameState`, `sim::StageDef`, `sim::SimRules`
- Produces:
  - `bool edgecase::app::load_gl_functions() noexcept` and GL 3.3 Core function pointers (`glGenVertexArrays`, `glBindVertexArray`, `glDeleteVertexArrays`, `glGenBuffers`, `glBindBuffer`, `glBufferData`, `glBufferSubData`, `glDeleteBuffers`, `glCreateShader`, `glShaderSource`, `glCompileShader`, `glGetShaderiv`, `glGetShaderInfoLog`, `glDeleteShader`, `glCreateProgram`, `glAttachShader`, `glLinkProgram`, `glGetProgramiv`, `glGetProgramInfoLog`, `glUseProgram`, `glDeleteProgram`, `glGetUniformLocation`, `glUniformMatrix4fv`, `glUniform4f`, `glUniform3f`, `glUniform1f`, `glEnableVertexAttribArray`, `glVertexAttribPointer`)
  - `struct edgecase::app::Mat4` (`std::array<float, 16> m`), `struct edgecase::app::Vec3f`, `struct edgecase::app::CameraConfig`, `class edgecase::app::SmashCamera` (`update(const sim::GameState&, const sim::StageDef&, float dt_sec)`, `view_matrix()`, `proj_matrix(int viewport_w, int viewport_h)`, `view_proj(int w, int h)`, `eye()`)
  - `enum class edgecase::app::SoundCue : uint8_t { Hit, ShieldBlock, ShieldBreak, Jump, LedgeGrab, Projectile, KO }`
  - `class edgecase::app::FeelAudio` (`bool init()`, `void shutdown()`, `void set_muted(bool)`, `void set_volume(float)`, `void on_state_step(const sim::GameState& prev, const sim::GameState& curr)`, `void trigger_cue(SoundCue cue, float intensity = 1.0f)`, `void mix_samples(float* out, std::size_t frame_count)` — exposed cleanly so headless tests verify DSP output without audio hardware!)

- [ ] **Step 1: Write failing tests in `tests/test_app_helpers.cpp` and update `CMakeLists.txt` with `EDGECASE_BUILD_APP`, `SDL3`, `Dear ImGui`, and `edgecase_app_helpers_tests`**

- In `CMakeLists.txt`:
  - Add `option(EDGECASE_BUILD_APP "Build SDL3 + OpenGL + Dear ImGui desktop app" ON)`.
  - Inside `if(EDGECASE_BUILD_APP)`: use `FetchContent` to pull:
    - `SDL3` (`https://github.com/libsdl-org/SDL.git`, `GIT_TAG release-3.2.30`, `GIT_SHALLOW TRUE`) with `SDL_STATIC ON`, `SDL_SHARED OFF`, `SDL_TESTS OFF`, `SDL_TEST_LIBRARY OFF`.
    - `imgui` (`https://github.com/ocornut/imgui.git`, `GIT_TAG v1.91.9b`, `GIT_SHALLOW TRUE`), creating static library `edgecase_imgui` compiling `imgui.cpp`, `imgui_draw.cpp`, `imgui_tables.cpp`, `imgui_widgets.cpp`, `backends/imgui_impl_sdl3.cpp`, `backends/imgui_impl_opengl3.cpp` with `SYSTEM` include dirs (`${imgui_SOURCE_DIR}`, `${imgui_SOURCE_DIR}/backends`) and linking `SDL3::SDL3-static`.
  - Add `edgecase_app_helpers_tests` (`tests/test_app_helpers.cpp`, `app/camera.cpp`, `app/audio.cpp`, linking `edgecase_sim`, `SDL3::SDL3-static`, `edgecase_warnings`).
- Write tests in `tests/test_app_helpers.cpp`:
  1. `test_smash_camera_framing_clamping_and_zero_viewport` *(Review Focus #5)*: two fighters close together zoom closer than two fighters far apart (`eye().z` increases); `eye().z` stays clamped within `[14.0f, 44.0f]`; `proj_matrix(0, 0)` and `view_proj(0, 0)` return finite matrices with zero NaN/Inf; manual lock mode holds exact manual target/zoom.
  2. `test_feel_audio_state_diff_triggers_and_dsp_bounds`: diffing states across Hitlag entry, Shield stun increase, ShieldBreak, Jump, LedgeHang, Projectile spawn, and Respawn KO each triggers the matching `SoundCue` (verify via `last_triggered_count()` / mixed PCM energy > 0); identical states trigger 0 cues; `mix_samples` produces finite values in `[-1.0f, 1.0f]` and exact `0.0f` when muted.

- [ ] **Step 2: Run CMake configure (fetches SDL3 & ImGui) and verify `edgecase_app_helpers_tests` fails to compile**

Run: `cmake -S d:\EDGECASE -B d:\EDGECASE\build; cmake --build d:\EDGECASE\build --config Debug --target edgecase_app_helpers_tests`
Expected: FetchContent succeeds cleanly; build fails on missing `app/camera.hpp` and `app/audio.hpp`.

- [ ] **Step 3: Implement `app/gl_loader.hpp/.cpp`, `app/camera.hpp/.cpp`, and `app/audio.hpp/.cpp`**

- `app/gl_loader.hpp/.cpp`: declare minimal GL 3.3 Core constants (`GL_ARRAY_BUFFER`, `GL_STATIC_DRAW`, `GL_DYNAMIC_DRAW`, `GL_VERTEX_SHADER`, `GL_FRAGMENT_SHADER`, `GL_COMPILE_STATUS`, `GL_LINK_STATUS`, `GL_INFO_LOG_LENGTH`, etc.) + function pointers loaded via `SDL_GL_GetProcAddress`, returning `false` if any required entry point is missing. Include `<SDL3/SDL_opengl.h>` cleanly on Windows without exposing `<windows.h>` macros (`NOMINMAX` / `WIN32_LEAN_AND_MEAN` contained inside `.cpp`).
- `app/camera.hpp/.cpp`: right-handed `Mat4` math (`perspective`, `look_at`, `mul`), fighter bounding-box framing clamped to `[stage.floor_x_min - 8, stage.floor_x_max + 8] × [stage.bottom_y - 2, stage.blast_y_max - 4]`, smooth exponential damping, safe `viewport_h <= 0` fallback to `16:9` aspect, and manual zoom/pan override.
- `app/audio.hpp/.cpp`: zero-asset 48 kHz mono float32 procedural synthesizer (`SDL_OpenAudioDeviceStream` with pull/push feeding from `mix_samples`), up to 16 voices (sine/triangle pitch-envelope + deterministic xorshift noise burst for KO/hit transient, soft clip to `[-0.95f, 0.95f]`), driven strictly by `on_state_step(prev, curr)` state-transition diffs. Safe no-op if no audio output device exists (e.g. headless CI).

- [ ] **Step 4: Build and run `app_helpers_tests`**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_app_helpers_tests; ctest --test-dir d:\EDGECASE\build -C Debug -R app_helpers_tests --output-on-failure`
Expected: PASS (2/2 tests, 0 warnings in Edgecase code).

- [ ] **Step 5: Commit**

```powershell
git add CMakeLists.txt app/gl_loader.hpp app/gl_loader.cpp app/camera.hpp app/camera.cpp app/audio.hpp app/audio.cpp tests/test_app_helpers.cpp
git commit -m "feat(app): add SDL3/ImGui CMake FetchContent, GL 3.3 loader, SmashCamera, and FeelAudio"
```

---

### Task 5: Option A 3D Faceted Telemetry Renderer (`app/renderer.hpp/.cpp`)

**Files:**
- Create: `app/renderer.hpp`, `app/renderer.cpp`
- Modify: `CMakeLists.txt` (compile `app/renderer.cpp` in a static `edgecase_app_lib` or directly in `edgecase_app`)

**Interfaces:**
- Consumes: `app/gl_loader.hpp`, `app/camera.hpp` (Task 4), `sim::GameState`, `sim::SimRules`, `sim::sample_fighter_pose(fighter, rules)`, `sim::bone_world_point` (Task 1)
- Produces:
  - `struct edgecase::app::RenderOverlays` (`show_hitboxes`, `show_hurtboxes`, `show_bones`, `show_ecb_and_ledge`, `show_velocity_vectors`, `show_blast_zones`)
  - `class edgecase::app::TelemetryRenderer` (`bool init()`, `void shutdown()`, `void render(const sim::GameState& state, const sim::SimRules& rules, const SmashCamera& camera, int viewport_w, int viewport_h, const RenderOverlays& overlays, uint32_t render_tick)`)
  - `std::array<float, 4> player_accent_color(std::size_t slot) noexcept` (shared with HUD cards in Task 6!)

- [ ] **Step 1: Define `app/renderer.hpp` and implement `app/renderer.cpp` for Option A — Faceted Telemetry Mannequin**

Implementation specifics from the approved spec:
- **Shaders (GLSL 330 core):**
  1. *Solid Faceted Shader:* `uViewProj`, `uModel`, `uBaseColor`, `uRimColor`, `uLightDir`, `uAlpha`. Flat/faceted directional lighting + subtle Fresnel/rim highlight using view-aligned normal so dark-slate 3D prisms pop cleanly against the `#080C12` background.
  2. *Line/Wireframe Shader:* `uViewProj`, `uColor` for crisp neon trim edges, telemetry grid, drop-lines, bone overlays, velocity arrows, and blast-zone boundaries.
- **Procedural Meshes (built once in `init()`):**
  - Unit 3D limb prism (beveled octagonal/hexagonal box `[-0.5, 0.5]^3` with crisp face normals + wireframe edge buffer) for limbs, torso, head, and stage slabs.
  - Low-poly icosphere (subdivided octahedron / UV sphere) for joints, shields, hitboxes, hurtboxes, and spinning diamond projectiles.
  - Dynamic line VBO flushed each frame for grid, drop-lines, vectors, and overlay wireframes.
- **Stage Rendering:**
  - Background telemetry grid plane at `z = -6.0f` (`#121E2E`), subtle blast-zone corner ticks always visible, full dashed red blast-zone frame when `overlays.show_blast_zones` is enabled.
  - Main solid stage deck `[floor_x_min, floor_x_max] × [bottom_y, floor_y] × [-1.6, 1.6]` with matte dark-slate fill, bright silver-cyan top deck edge, and glowing cyan ledge caps at both corners (highlight to occupant's accent color when `stage.ledge_occupant[l] >= 0`).
  - Pass-through platforms `[x_min, x_max]` at `plat.y` (`thickness = 0.16`, `z ∈ [-1.2, 1.2]`) as translucent glass-cyan slabs with crisp bright top rails.
- **19-Bone Fighter Mannequin (strictly zero visual/sim drift):**
  - Call `sim::sample_fighter_pose(fighter, rules)`.
  - Build oriented segment transforms directly between `parent -> child` bones (`Pelvis->Spine->Chest`, `ShoulderL/R->ElbowL/R->HandL/R`, `HipL/R->KneeL/R->FootL/R`), tapered appropriately for torso vs arms vs legs; render `Head` prism using `Head` bone world `Mat3x3` + bright forward visor strip along `+X` local axis so facing reads instantaneously!
  - Apply deterministic visual state cues:
    - `Hitlag`: micro-jitter offset `(±0.06)` alternating by `render_tick` + bright white rim flash.
    - `invuln_frames > 0`: pulsing translucent cyan flash.
    - `Shield`: translucent faceted sphere centered on `Chest`, radius `0.25 + 0.70 * (shield_hp / kShieldMaxHp)`, blending cyan → red as HP drops.
    - `ShieldBreak`: orbiting amber dizzy ring above `Head`.
    - `helpless != 0`: dimmed desaturated body tint.
    - Airborne (`grounded == 0`): vertical drop-line + subtle ground ring onto highest surface below `fighter.pos` (floor or pass-through platform).
  - Projectiles: glowing spinning octahedron core + ring in owner's player color at `proj.pos`.
- **Debug Overlays:**
  - `show_hitboxes`: red translucent spheres + wireframe rings at `bone_world_point(pose, hb.bone, hb.local_offset)` for active `Attack`/`LedgeAttack`/`Grab` frames (purple when `hb.is_grab != 0`) and active projectiles.
  - `show_hurtboxes`: green translucent spheres at `bone_world_point(pose, hurt.bone, hurt.local_offset)` (cyan when `invuln_frames > 0`).
  - `show_bones`: bright white bone segments + cyan joint pins across all 19 bones.
  - `show_ecb_and_ledge`: yellow ECB rectangle `[pos.x ± ecb_half_width] × [pos.y, pos.y + ecb_height]` + cyan ledge-grab box when airborne/falling.
  - `show_velocity_vectors`: green arrow for `vel * 8`, red arrow for `knockback_vel * 8` from `Pelvis`.

- [ ] **Step 2: Verify `app/renderer.cpp` compiles cleanly at `/W4` (checked alongside Task 6 link or via temporary object target)**

Compile-check via `cmake --build` (we will wire `app/renderer.cpp` directly into `edgecase_app` in Task 6 right after, or compile as part of `edgecase_app_render` static lib right now so Task 5 is independently build-verified!). Let's create a small `edgecase_app_core` static lib in `CMakeLists.txt` (containing `gl_loader.cpp`, `camera.cpp`, `audio.cpp`, `renderer.cpp`, `dummy_driver.cpp`, `session_controller.cpp`) and build it cleanly at `/W4`!

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_app_core`
Expected: PASS, 0 compiler warnings.

- [ ] **Step 3: Commit**

```powershell
git add app/renderer.hpp app/renderer.cpp CMakeLists.txt
git commit -m "feat(app): implement Option A 3D faceted telemetry renderer and debug overlays"
```

---

### Task 6: SDL3 Input Driver, Dear ImGui Match HUD & Lab Drawer, `app/main.cpp` & Full Smoke Verification

**Files:**
- Create: `app/input_driver.hpp`, `app/input_driver.cpp`, `app/debug_ui.hpp`, `app/debug_ui.cpp`, `app/main.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Consumes: `sim/input_map.hpp`, `app/dummy_driver.hpp`, `app/session_controller.hpp`, `app/camera.hpp`, `app/audio.hpp`, `app/renderer.hpp` (Tasks 1–5)
- Produces:
  - `enum class edgecase::app::InputSourceKind : uint8_t { None, KeyboardP1, KeyboardP2, Gamepad, Dummy }`
  - `struct edgecase::app::PlayerInputSlot` (`kind`, `gamepad_slot`, `tap_jump_enabled`)
  - `class edgecase::app::InputDriver` (`void init()`, `void shutdown()`, `void handle_event(const SDL_Event& ev)`, `sim::FrameInputs poll_frame_inputs(bool suppress_keyboard)`, `slots()`, `connected_gamepad_count()`, `gamepad_name(std::size_t idx)`)
  - `struct edgecase::app::LabUiState` (`show_lab_drawer`, `vsync_enabled`, `audio_muted`, `audio_volume`, `selected_telemetry_player`, `overlays`, `camera_cfg`, `dummy_cfg`, `rollback_cfg`, `local_player_count`, `local_stocks`)
  - `void edgecase::app::draw_match_hud_and_lab_ui(SessionController& session, InputDriver& input, FeelAudio& audio, LabUiState& ui, float current_fps)`
  - Executable: `edgecase_app` (`--smoke-test-frames N` CLI option for automated GPU/GL/ImGui smoke testing)

- [ ] **Step 1: Implement `app/input_driver.hpp/.cpp`**

- Map SDL3 scancodes (`SDL_SCANCODE_*`) to `sim::KeyCode` covering every key in `sim/input_map.hpp` (`WASD`, `Space/J/K/L/I/U`, `LeftShift`, `Arrows`, `Enter/N/M/,/./`, `RightShift`).
- Open/close `SDL_Gamepad` handles dynamically on `SDL_EVENT_GAMEPAD_ADDED` / `SDL_EVENT_GAMEPAD_REMOVED` (and enumerate already-plugged gamepads during `init()`).
- Read `SDL_GetGamepadAxis` (`LEFTX`, `LEFTY` — remember SDL3 gamepad `LEFTY` is **negative up, positive down**, so negate `LEFTY` before passing to `sim::GamepadState::left_stick_y` where `+32767` is UP! Pin this carefully with `int32_t` clamp so `INT16_MIN` doesn't overflow!) and `SDL_GetGamepadButton` (`SOUTH`, `EAST`, `WEST`, `NORTH`, `LEFT_SHOULDER`, `RIGHT_SHOULDER`, `DPAD_*`, `BACK` -> `Select`, `START` -> `Start`), plus analog trigger thresholds (`SDL_AXIS_LEFT_TRIGGER` / `RIGHT_TRIGGER` `> 8000` -> `LeftTrigger` / `RightTrigger`).
- Default assignment in `TrainingLab`: if a gamepad is connected, P1 uses Gamepad 0 (with Keyboard P1 also merged as convenient fallback if no gamepad input is active, OR explicit slot assignment with automatic switch to Gamepad 0 on connect + dropdown in UI); P2 = `Dummy`. Default `tap_jump_enabled = false` for keyboard slots and `true` for gamepad slots.
- When `suppress_keyboard` (`ImGui::GetIO().WantCaptureKeyboard`) is true, return neutral keyboard state while continuing to poll all gamepads normally *(Review Focus #5)*.

- [ ] **Step 2: Implement `app/debug_ui.hpp/.cpp`**

- **Always-On Minimal Match HUD:**
  - Top-left translucent telemetry strip: `FRAME`, `FPS`, `CHK 0x...`, mode tag, hotkey legend (`F1 HUD | F2 Pause | F3 +1f | F4 -1f | F5 Reset`).
  - Bottom-center fighter cards for all active slots: player accent border (`player_accent_color(slot)`), `P1 BASE` / `P2 DUMMY` / `P3..P6`, large crisp damage `%` (color ramps white → amber → red), stock pips (or `∞ LAB`), and thin shield HP bar when shielding/damaged.
- **Collapsible Lab Drawer (`F1` toggle, right side dockable/fixed overlay):**
  1. *Session & Inputs:* Mode radio (`Training Lab` / `Local Versus`), player count (`2..6`), stocks (`0 = ∞, 1..9`), per-slot source dropdown + per-player `Tap Jump` checkbox, connected gamepad list, `Reset Match (F5)`, `VSync`, `Audio Mute` + `Volume` slider.
  2. *Training Dummy:* Behavior dropdown, DI Mode dropdown, Damage Mode (`Normal` / `AutoReset` / `Locked`, showing yellow `Suspended in Rollback Stress Mode` banner when rollback sim is active), Reset `%` slider (`0..200%`), `Reset Dummy` button.
  3. *Timeline & Replay:* `Pause/Resume (F2)`, `Step -1f (F4)`, `Step +1f (F3)`, 600-frame timeline scrub slider showing frame number and buffer depth.
  4. *Overlays & Camera:* Individual checkboxes for Hitboxes, Hurtboxes, Skeleton Bones, ECB/Ledge Snapbox, Velocity Vectors, Blast Zones; Camera `Auto Smash Cam` vs `Manual Lock` + Pan/Zoom sliders.
  5. *Live Physics Tuning:* Collapsible sections for **Combat / KB / DI** (`kb_to_vel_scale`, `launch_decay_per_frame`, `hitstun_multiplier`, `hitlag_scale`, `sdi_distance`, `di_max_angle` in degrees `0°..35°` labeled `0° = Smash 64`, `crouch_cancel_ratio`, `tumble_kb_threshold`, `shield_drain`, `shield_regen`), **Base Character Movement & Jumps** (`weight_factor`, `gravity`, `max_fall_speed`, `fast_fall_speed`, `walk_speed`, `run_speed`, `ground_accel`, `ground_friction`, `air_speed`, `air_accel`, `air_friction`, `full_hop_vel`, `short_hop_vel`, `double_jump_vel`, `jumpsquat_frames`, `max_jumps`), and **Ledge Snapbox** (`offset_x/y`, `half_w/h`), plus `Reset to Smash 64 Defaults`. Any slider edit converts cleanly to `Fixed32` and calls `session.set_rules(edited_rules)`.
  6. *Fighter Telemetry:* Slot selector + live readout of `ActionState`, `MoveId`, `state_frame`, `pos`, `vel`, `knockback_vel`, `damage`, `hitstun`, `hitlag`, `invuln`, `shield_hp`, `jumps_remaining`, `grounded`.
  7. *Rollback Latency Simulator:* Enable checkbox, `Ping RTT (ms)` (`0..240`), `One-Way Jitter (ms)` (`0..30`), `Packet Loss (%)` (`0..15`), `Input Delay (0..4f)`, `Force 6-Frame Spike` button, `Clear Net Stats` button, live `RollbackStats` readout (`rollbacks`, `resim_frames`, `max_depth`, `stalls`, and green/red `desync_count`).

- [ ] **Step 3: Implement `app/main.cpp` and wire `edgecase_app` in `CMakeLists.txt`**

- Parse `--smoke-test-frames N` CLI flag.
- Init SDL3 (`SDL_INIT_VIDEO | SDL_INIT_GAMEPAD | SDL_INIT_AUDIO`), request OpenGL 3.3 Core (`SDL_GL_CONTEXT_PROFILE_CORE`, depth 24, double buffer, MSAA 4x fallback to 0x if needed), create resizable `1280x720` window (`Edgecase — Playable Lab`), load GL functions via `load_gl_functions()`, init Dear ImGui (`ImGui_ImplSDL3_InitForOpenGL`, `ImGui_ImplOpenGL3_Init("#version 330")`), init `TelemetryRenderer`, `InputDriver`, `FeelAudio`, `SessionController` (starting in `TrainingLab` with Lab drawer open).
- Fixed-timestep 60 Hz loop (`SDL_GetPerformanceCounter`, `dt` clamped `<= 0.1s`, max 4 sim steps per display frame; in `--smoke-test-frames N`, step exactly 1 tick per frame for `N` frames with deterministic test inputs and overlays + Rollback Stress Mode exercised, assert `glGetError() == GL_NO_ERROR` and `session.rollback_stats().desync_count == 0`, then exit `0`).
- Handle hotkeys `F1` (Lab drawer), `F2` (Pause/Resume), `F3` (`+1f` while paused), `F4` (`-1f` while paused), `F5` (Reset Match) — outside ImGui text-edit fields.
- On forward tick (not paused/scrubbing), feed `audio.on_state_step(prev_state, curr_state)` so feel audio triggers cleanly.

- [ ] **Step 4: Build Debug & Release, run ALL CTest suites, run real GPU smoke test, and verify `sim/` hygiene**

Run:
```powershell
cmake --build d:\EDGECASE\build --config Debug
ctest --test-dir d:\EDGECASE\build -C Debug --output-on-failure
d:\EDGECASE\build\Debug\edgecase_app.exe --smoke-test-frames 60
cmake --build d:\EDGECASE\build --config Release
ctest --test-dir d:\EDGECASE\build -C Release --output-on-failure
d:\EDGECASE\build\Release\edgecase_app.exe --smoke-test-frames 60
Select-String -Path d:\EDGECASE\sim\* -Pattern '\b(float|double|cmath|math\.h|windows\.h|SDL|imgui|GL|iostream|random|vector|unordered_map|chrono)\b'
```
Expected:
- 0 compiler warnings in all Edgecase targets (Debug & Release).
- 7/7 CTest suites PASS (`foundation_tests`, `input_map_tests`, `combat_and_physics_tests`, `rollback_tests`, `rules_and_di_tests`, `lab_tests`, `app_helpers_tests`).
- Both Debug and Release `edgecase_app.exe --smoke-test-frames 60` exit `0` with `GL_NO_ERROR` and `desync_count == 0`.
- `sim/` hygiene scan returns 0 matches.

- [ ] **Step 5: Commit**

```powershell
git add app/input_driver.hpp app/input_driver.cpp app/debug_ui.hpp app/debug_ui.cpp app/main.cpp CMakeLists.txt
git commit -m "feat(app): wire SDL3 input driver, Dear ImGui Lab HUD, and playable 60Hz desktop loop"
```

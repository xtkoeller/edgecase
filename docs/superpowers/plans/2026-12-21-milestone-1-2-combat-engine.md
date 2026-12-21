# Edgecase Milestone 1.2 Full Smash 64 Combat, Stage, 3D Bone Poses & Input Mapping Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Implement the complete deterministic Smash 64 gameplay core inside `sim/` (locomotion, jumps/tap-jump, 3-platform stage + ledges + blast zones, full 15-move + shield/roll/grab/throw combat kit, deterministic projectiles, sparse 3D bone keyframe animations driving bone-attached hurtboxes/hitboxes, and zero-dependency keyboard/controller input mapping) verified by CTest suites.

**Architecture:** Read-only data tables (`sim/stage.hpp`, `sim/moves.hpp`, `sim/anim.hpp`, `sim/character.hpp`) remain completely outside `GameState`. `FighterState` grows cleanly to 68 bytes (`GameState` = 812 bytes, still strictly padding-free `has_unique_object_representations_v`). Each 60 Hz `step_frame` executes deterministic fixed-order passes across `sim/physics.cpp` and `sim/combat.cpp`, evaluating transient 19-bone 3D world poses via `sample_fighter_pose` for limb-attached combat. `sim/input_map.hpp` converts platform-agnostic keyboard and controller state into `PlayerInput` using pure integer math.

**Tech Stack:** C++20, CMake 4.2.3, MSVC 14.50 (Visual Studio 18.3.2 on Windows), CTest, zero-dependency custom test harness, local Git.

**Spec:** [2026-12-21-milestone-1-2-combat-engine-design.md](file:///d:/EDGECASE/docs/superpowers/specs/2026-12-21-milestone-1-2-combat-engine-design.md)

## Global Constraints

- C++20 standard (`CMAKE_CXX_STANDARD 20`, `CMAKE_CXX_STANDARD_REQUIRED ON`, `CMAKE_CXX_EXTENSIONS OFF`), warning-clean under `/W4 /permissive-` (MSVC) and `-Wall -Wextra -Wpedantic` (GCC/Clang).
- Zero external libraries and zero OS headers in `sim/` (`edgecase_sim`); allow only deterministic C++20 standard headers (`<cstdint>`, `<cstddef>`, `<array>`, `<type_traits>`, `<cstring>`, `<limits>`, `<span>`, `<algorithm>`, `<compare>`).
- Zero `float`, `double`, `long double`, `<cmath>`, `<random>`, or `<iostream>` anywhere in `sim/`.
- Zero heap allocations (`new`, `std::vector`, `std::string`, `std::unordered_map`) and zero pointers inside `GameState` or the `sim/` tick path.
- `static_assert(std::is_trivially_copyable_v<T> && std::is_standard_layout_v<T> && std::has_unique_object_representations_v<T>)` on `FighterState` (68 B), `ProjectileState` (24 B), `StageState` (8 B), and `GameState` (812 B).
- Fixed 60 Hz tick, `kMaxPlayers = 6`, `kMaxProjectiles = 16`, `kMaxLedges = 2`, right-handed 2.5D coordinates (`+X` right, `+Y` up, `+Z` toward camera).
- Single-frame 6-player simulation time well under `1.0 ms`.

## Review Focus

1. **Stale `grab_partner` / `ledge_occupant` on third-party hit or KO:** In 6-player FFA, if P3 strikes P1 while P1 holds P2 in `GrabHold`, or if either fighter is KO'd while grabbed or hanging on a ledge, both `grab_partner` links and `stage.ledge_occupant` must clear cleanly so no fighter stays permanently trapped or locks a ledge. (Pinned in Task 5.)
2. **Simultaneous same-frame trades & multi-target `hit_targets_mask`:** When P1 and P2 overlap hitboxes on the same frame, both must take damage/hitlag/knockback symmetrically regardless of slot index; a multi-frame active hitbox must hit each defender at most once per swing while still hitting a third fighter on a later active frame. (Pinned in Task 5.)
3. **Projectile pool exhaustion (`> 16`) & owner self-hit guard:** Spawning a projectile when all 16 `GameState::projectiles` slots are active must fail gracefully without OOB writes, and a projectile must never damage its own `owner`. (Pinned in Tasks 4 & 5.)
4. **Gamepad `INT16_MIN` (`-32768`) axis negation under `invert_y = 1`:** Negating `-32768` in 16-bit signed math overflows; `map_gamepad_to_input` must widen and clamp `-32768` to `-32767` before applying `invert_y` and deadzone rescaling. (Pinned in Task 1.)
5. **Fast-fall pass-through platform sweep (anti-tunneling):** Platform landing must test continuous downward crossing (`prev_y >= plat.y && pos.y <= plat.y`) rather than thin point-in-slab overlap so fast-falling fighters never tunnel through platforms. (Pinned in Task 3.)

---

## File Structure

| File | Responsibility |
| --- | --- |
| `sim/input.hpp` | Add `InputButton::TapJumpEnabled = 1u << 10` |
| `sim/input_map.hpp` | Zero-dep `KeyCode`, `KeyboardState`, `KeyboardBinding`, `GamepadButton`, `GamepadState`, `GamepadBinding`, presets & pure-integer mappers |
| `sim/state.hpp` | Expanded `ActionState` (`0..23`), 68-byte `FighterState`, 812-byte `GameState` (zero implicit padding) |
| `sim/stage.hpp` | `StageId`, `PlatformDef`, `LedgeDef`, `StageDef`, `StageId::Arena` tri-plat layout, `get_stage_def` |
| `sim/character.hpp` | Add `HurtboxDef` (`kMaxHurtboxes = 7`) to `CharacterDef` |
| `sim/moves.hpp` | `MoveId` (20 moves/projectiles), `HitboxDef`, `MoveDef`, `get_move_def` |
| `sim/anim.hpp` | Sparse `BoneKey` keyframes, `AnimKeyframe`, `AnimClip`, shortest-path `lerp_angle`, `sample_local_pose`, `sample_fighter_pose` |
| `sim/physics.hpp` / `sim/physics.cpp` | Movement FSM, jumps/tap-jump/jump-cancel, attack/shield/grab/ledge state machines, linear launch decay, stage/platform/ledge/blast collisions, projectile movement |
| `sim/combat.hpp` / `sim/combat.cpp` | `compute_smash64_knockback`, overflow-safe circle-vs-circle bone hitbox/hurtbox resolution, symmetric trade pass, shield block/break, grab/throw launch |
| `sim/sim.cpp` | Initialize new `FighterState` fields & orchestrate full deterministic `step_frame` pipeline |
| `CMakeLists.txt` | Add `sim/physics.cpp`, `sim/combat.cpp` to `edgecase_sim`; add `input_map_tests` and `combat_and_physics_tests` to CTest |
| `tests/test_foundation.cpp` | Update `sizeof(FighterState) == 68`, `sizeof(GameState) == 812`, and neutral-input `state_frame` monotonicity |
| `tests/test_input_map.cpp` | Unit tests for keyboard/gamepad input mappers |
| `tests/test_combat_and_physics.cpp` | Unit & 6-player integration tests for stage, anims, physics, all 15+ moves, shield, grab/throw, ledges, blast zones, and determinism |

---

### Task 1: State Layout Expansion, `TapJumpEnabled`, and Keyboard/Controller Input Mapping

**Files:**
- Modify: `sim/input.hpp`
- Create: `sim/input_map.hpp`
- Modify: `sim/state.hpp`
- Modify: `sim/sim.cpp`
- Modify: `CMakeLists.txt`
- Modify: `tests/test_foundation.cpp`
- Create: `tests/test_input_map.cpp`

**Interfaces:**
- Consumes: `Fixed32`, `PlayerInput`, `FrameInputs`, `GameState`, `init_game_state` (Milestone 1.1)
- Produces:
  - `sim/input.hpp`: `InputButton::TapJumpEnabled = static_cast<uint16_t>(1u << 10)`
  - `sim/state.hpp`: `ActionState` values `0..23` (`Walk`, `Jumpsquat`, `Crouch`, `Landing`, `Shield`, `ShieldBreak`, `Roll`, `Grab`, `GrabHold`, `Grabbed`), `inline constexpr Fixed32 kShieldMaxHp = Fixed32::from_int(50);`, `FighterState` (68 B, `has_unique_object_representations_v`), `GameState` (812 B, `has_unique_object_representations_v`)
  - `sim/input_map.hpp` (`namespace edgecase::sim`):
    - `enum class KeyCode : uint16_t`, `kKeyCodeCount`, `struct KeyboardState { std::array<uint8_t, kKeyCodeCount> down{}; void set(KeyCode, bool); bool is_down(KeyCode) const; };`
    - `struct KeyboardBinding` (11 keys + `int8_t walk_stick_mag{70}` + `uint8_t tap_jump{0}`), `default_keyboard_p1_binding()`, `default_keyboard_p2_binding()`, `PlayerInput map_keyboard_to_input(const KeyboardState&, const KeyboardBinding&)`
    - `enum class GamepadButton : uint8_t`, `gamepad_bit(GamepadButton)`, `struct GamepadState { int16_t left_stick_x{0}; int16_t left_stick_y{0}; uint16_t buttons{0}; };`
    - `struct GamepadBinding` (6 masks + `int16_t deadzone{4915}` + `uint8_t invert_y{0}` + `uint8_t dpad_as_stick{1}` + `uint8_t tap_jump{1}`), `default_gamepad_binding()`, `PlayerInput map_gamepad_to_input(const GamepadState&, const GamepadBinding&)`

- [ ] **Step 1: Wire `edgecase_input_map_tests` in `CMakeLists.txt` and write failing tests in `tests/test_input_map.cpp`**

```cpp
// Tests in tests/test_input_map.cpp:
// 1. test_keyboard_defaults_socd_and_walk_modifier:
//    - default_keyboard_p1_binding().tap_jump == 0; pressing W gives stick_y == 127 and NO TapJumpEnabled bit
//    - Pressing A + D simultaneously gives stick_x == 0 (SOCD clean); W + S gives stick_y == 0
//    - Holding LeftShift + D gives stick_x == binding.walk_stick_mag (70); releasing LeftShift gives 127
//    - Pressing Space/J/K/L/I/U maps to Jump/Attack/Special/Shield/Grab/Taunt respectively
//    - default_keyboard_p2_binding() maps ArrowRight + Enter to stick_x == 127 and Jump
//    - Custom rebinding + tap_jump = 1 sets InputButton::TapJumpEnabled
//    - Out-of-range KeyCode (static_cast<KeyCode>(999)) safely returns false / no OOB write
// 2. test_gamepad_defaults_deadzone_invert_and_dpad:
//    - default_gamepad_binding().tap_jump == 1 -> TapJumpEnabled bit always set
//    - default_gamepad_binding().dpad_as_stick == 1; Select -> Taunt, DPadUp -> stick_y == 127 WITHOUT Taunt
//    - Stick inside deadzone (3000, -3000) maps to (0, 0); stick above deadzone (19000, 0) rescales smoothly in (0, 127)
//    - Full deflection (32767, -32768) with invert_y = 0 maps to (127, -127)
//    - Review Focus #4: (0, -32768) with invert_y = 1 maps cleanly to stick_y == 127 (zero INT16_MIN negation overflow!)
//    - North|West -> Jump, South -> Attack, East -> Special, RightShoulder -> Shield, LeftShoulder -> Grab
//    - D-pad fallback ignored when analog stick is outside deadzone, and disabled when dpad_as_stick == 0
```

- [ ] **Step 2: Build to confirm Task 1 fails (missing `sim/input_map.hpp` & `TapJumpEnabled`)**

  Run: `cmake --build build --config Debug`
  Expected: FAIL with cannot open include file `sim/input_map.hpp`.

- [ ] **Step 3: Implement `TapJumpEnabled` (`sim/input.hpp`), `sim/input_map.hpp`, updated `sim/state.hpp` (68 B `FighterState`, 812 B `GameState`), `sim/sim.cpp` init defaults, and `tests/test_foundation.cpp` size/neutral-monotonicity update**

  - In `sim/input_map.hpp`: widen `int16_t` stick axis to `int32_t`, clamp `-32768` to `-32767`, negate if `invert_y != 0`, zero if `abs(v) <= deadzone`, else rescale `sign * (1 + ((abs(v) - deadzone) * 126) / (32767 - deadzone))` clamped to `[-127, 127]` (guarding `deadzone >= 32767` safely -> `0`).
  - In `sim/state.hpp`: order fields largest-alignment-first so `sizeof(FighterState) == 68`, `sizeof(GameState) == 812`, both satisfying `has_unique_object_representations_v`.
  - In `sim/sim.cpp`: initialize `f.shield_hp = kShieldMaxHp`, `f.grab_partner = -1`, and all new counters to `0`.
  - In `tests/test_foundation.cpp`: update `test_init_and_step_frame_determinism` to verify neutral-input `state_frame` monotonicity in addition to active-input 1,000-frame checksum determinism.

- [ ] **Step 4: Build and run CTest to verify `foundation_tests` and `input_map_tests` pass**

  Run: `cmake --build build --config Debug; ctest --test-dir build -C Debug --output-on-failure`
  Expected: Build succeeds with 0 warnings; `2/2` CTest targets pass.

- [ ] **Step 5: Commit Task 1**

  Run: `git add CMakeLists.txt sim/input.hpp sim/input_map.hpp sim/state.hpp sim/sim.cpp tests/test_foundation.cpp tests/test_input_map.cpp; git commit -m "feat(sim): expand FighterState layout and add keyboard/gamepad input mapper"`

---

### Task 2: Data-Driven Stage, Hurtbox Bindings, Full Move Table, and 3D Bone Keyframe Animations

**Files:**
- Create: `sim/stage.hpp`
- Modify: `sim/character.hpp`
- Create: `sim/moves.hpp`
- Create: `sim/anim.hpp`
- Modify: `CMakeLists.txt`
- Create: `tests/test_combat_and_physics.cpp`

**Interfaces:**
- Consumes: `Fixed32`, `Angle16`, `Vec2`, `Vec3`, `BoneId`, `SkeletonLocalPose`, `SkeletonWorldPose`, `evaluate_skeleton`, `CharacterId`, `CharacterDef`, `ActionState`, `FighterState`
- Produces:
  - `sim/stage.hpp`: `enum class StageId : uint8_t { Arena = 0, Count = 1 };`, `kMaxPlatforms = 4`, `PlatformDef`, `LedgeDef`, `StageDef`, `const StageDef& get_stage_def(StageId id)`
  - `sim/character.hpp`: `kMaxHurtboxes = 7`, `struct HurtboxDef { BoneId bone; Vec3 local_offset; Fixed32 radius; };`, `std::array<HurtboxDef, kMaxHurtboxes> hurtboxes` on `CharacterDef`
  - `sim/moves.hpp`: `enum class MoveId : uint16_t` (`None` through `NeutralSpecialProjectile`, `Count`), `kMaxHitboxesPerMove = 2`, `HitboxDef`, `MoveDef`, `const MoveDef& get_move_def(MoveId id)`
  - `sim/anim.hpp`: `kMaxKeysPerKeyframe = 8`, `kMaxKeyframesPerClip = 4`, `BoneKey`, `AnimKeyframe`, `AnimClip`, `constexpr Angle16 lerp_angle(Angle16 a, Angle16 b, Fixed32 t)`, `SkeletonLocalPose sample_local_pose(CharacterId cid, ActionState state, MoveId move, uint16_t state_frame)`, `SkeletonWorldPose sample_fighter_pose(const FighterState& fighter)`

- [ ] **Step 1: Register `combat_and_physics_tests` in `CMakeLists.txt` and write failing data/animation tests in `tests/test_combat_and_physics.cpp`**

```cpp
// Tests in tests/test_combat_and_physics.cpp:
// 1. test_stage_def_arena_and_bounds:
//    - get_stage_def(StageId::Arena) has floor [-14, 14] at y=0, 3 pass-through platforms, 2 ledges facing +1 / -1
//    - Blast zones strictly enclose stage (blast_x_min < floor_x_min, blast_y_max > top platform)
//    - get_stage_def(static_cast<StageId>(99)) safely falls back to Arena
// 2. test_moves_table_and_hurtboxes:
//    - CharacterId::Base has 7 hurtboxes with positive radii bound to valid BoneIds
//    - All 19 combat/projectile MoveIds resolve via get_move_def with total_frames > 0 (or radius > 0 for projectile)
//    - Out-of-range MoveId (static_cast<MoveId>(999)) safely returns MoveId::None
//    - DownAir launch_angle in (240..300 deg) meteor cone; BackAir launch_angle in (110..170 deg) rear cone
//    - Grab hitbox has is_grab == 1; ForwardThrow/BackThrow have unblockable == 1
// 3. test_anim_angle_lerp_and_bone_poses:
//    - lerp_angle wraps shortest path across 0/360: lerp_angle(degrees_to_bam(350), degrees_to_bam(10), 0.5) near 0 deg
//    - Crouch pose lowers Head.pos.y significantly below Idle Head.pos.y (by >= 0.30 units)
//    - Jab / ForwardSmash active frame extends HandR forward (+X > 0.30 when facing +1)
//    - BackAir active frame extends FootL backward (-X < -0.25 when facing +1)
//    - DownAir active frame keeps FootR below Pelvis.y
```

- [ ] **Step 2: Build to confirm Task 2 fails (missing `sim/stage.hpp`, `sim/moves.hpp`, `sim/anim.hpp`)**

  Run: `cmake --build build --config Debug`
  Expected: FAIL with cannot open include file `sim/stage.hpp`.

- [ ] **Step 3: Implement `sim/stage.hpp`, `CharacterDef::hurtboxes` in `sim/character.hpp`, `sim/moves.hpp`, and `sim/anim.hpp`**

  - Author exact `StageId::Arena` geometry from Section 5.3 of the spec.
  - Author all 7 hurtboxes in `make_base_character_def()` (`Head`, `Chest`, `Pelvis`, `ElbowL`, `ElbowR`, `KneeL`, `KneeR`).
  - Author all 20 `MoveDef` entries in `sim/moves.hpp` matching Section 5.4 frame data & knockback values (using `Fixed32::from_ratio`, zero floats).
  - Author sparse keyframe `AnimClip` table in `sim/anim.hpp` with expressive 3D bone poses for every locomotion state and every attack move, using `lerp_angle` shortest-path BAM interpolation.

- [ ] **Step 4: Build and run CTest to verify all 3 test suites pass**

  Run: `cmake --build build --config Debug; ctest --test-dir build -C Debug --output-on-failure`
  Expected: Build succeeds with 0 warnings; `3/3` CTest targets pass.

- [ ] **Step 5: Commit Task 2**

  Run: `git add CMakeLists.txt sim/stage.hpp sim/character.hpp sim/moves.hpp sim/anim.hpp tests/test_combat_and_physics.cpp; git commit -m "feat(sim): add data-driven stage, hurtboxes, Smash 64 move table, and 3D bone anims"`

---

### Task 3: Locomotion, Jumps, Tap-Jump/Jump-Cancel, Stage/Platform Collision, Ledges & Blast Zones

**Files:**
- Create: `sim/physics.hpp`
- Create: `sim/physics.cpp`
- Modify: `sim/sim.cpp`
- Modify: `CMakeLists.txt`
- Modify: `tests/test_combat_and_physics.cpp`

**Interfaces:**
- Consumes: `Fixed32`, `Vec2`, `PlayerInput`, `FrameInputs`, `CharacterDef`, `StageDef`, `MoveDef`, `GameState`, `FighterState`
- Produces (in `namespace edgecase::sim`, `sim/physics.hpp/.cpp`):
  - Physics constants: `kKbToVelScale` (`6/1000`), `kLaunchDecayPerFrame` (`51/5000`), `kTumbleKbThreshold` (`55`), `kHitstunBounceRestitution` (`3/4`), `kHitstunMultiplier` (`533/1000`), `kCrouchCancelRatio` (`67/100`), `kShieldDrainPerFrame` (`12/100`), `kShieldRegenPerFrame` (`8/100`), `kStickDeadzone` (`20/100`), `kSmashStickThreshold` (`75/100`), `kSmashTapWindow = 5`
  - `void release_ledge(GameState& state, std::size_t player_idx) noexcept`
  - `void release_grab_pair(GameState& state, std::size_t player_idx) noexcept`
  - `void step_physics_pre_combat(GameState& state, const FrameInputs& inputs) noexcept`
  - `void step_blast_zones(GameState& state) noexcept`

- [ ] **Step 1: Add `sim/physics.cpp` to `edgecase_sim` in `CMakeLists.txt` (leave empty stub or fail on missing header) and write failing locomotion/stage/ledge/blast tests in `tests/test_combat_and_physics.cpp`**

```cpp
// Tests to add in tests/test_combat_and_physics.cpp:
// 1. test_locomotion_walk_run_and_jumps:
//    - Walk stick (stick_x = 64) moves slower than Run stick (stick_x = 127)
//    - Short-hop (press Jump 1 frame then release) reaches lower apex than Full-hop (hold Jump through Jumpsquat)
//    - Double-jump works once in air, cannot triple-jump, resets jumps_remaining on landing
//    - Fast-fall (tap Down while falling) reaches downward speed == fast_fall_speed (> max_fall_speed)
// 2. test_tap_jump_per_player_and_jumpsquat_cancel:
//    - With TapJumpEnabled = 0 (keyboard default): tapping stick_y = 127 keeps fighter grounded (never burns jump!)
//    - With TapJumpEnabled = 1 (controller default): tapping stick_y = 127 enters Jumpsquat -> Jump
//    - During Jumpsquat with TapJumpEnabled = 1: pressing Attack + Up cancels Jumpsquat into UpSmash!
//    - During Jumpsquat with TapJumpEnabled = 1: pressing Special + Up cancels Jumpsquat into UpSpecial!
// 3. test_stage_platforms_fastfall_sweep_and_dropthrough:
//    - Jumping straight up from y=0 underneath left platform (x=-7) passes through y=4 without hitting head, then lands cleanly at y=4
//    - Review Focus #5: Fast-falling from y=4.3 across platform y=4.0 lands at y=4.0 without tunneling through
//    - Pressing Down sharply on platform y=4.0 sets drop_through_timer and drops fighter cleanly back toward y=0
//    - Running off stage edge x > 14 transitions grounded fighter to Fall
// 4. test_single_occupant_ledges_and_four_options:
//    - Airborne P0 near left ledge (-14.3, -0.5) falling grabs left ledge: stage.ledge_occupant[0] == 0, facing == +1
//    - Airborne P1 at same left ledge CANNOT grab it while occupied (edgehogging!)
//    - Verify all 4 ledge options from LedgeHang (after 4f grace):
//      LedgeDrop (stick down -> falls & frees ledge), LedgeClimb (stick inward -> stands at stand_pos & frees ledge),
//      LedgeAttack (Attack -> enters LedgeAttack & frees ledge), LedgeRoll (Shield -> rolls inward & frees ledge)
// 5. test_blast_zones_stocks_and_respawn:
//    - Fighter past blast_x_max loses 1 stock and enters Respawn at stage.respawn_pos with invuln_frames > 0
//    - Fighter above blast_y_max in Jump/Fall SURVIVES (no star KO without Hitstun/Hitlag)
//    - Fighter above blast_y_max in Hitstun loses 1 stock and enters Respawn
//    - Last stock (1 -> 0) deactivates fighter (active == 0, ActionState::Inactive)
//    - Infinite-stock mode (starting_stocks == 0) respawns cleanly keeping active == 1, stocks == 0
```

- [ ] **Step 2: Build to confirm Task 3 fails (missing `sim/physics.hpp` / `sim/physics.cpp`)**

  Run: `cmake --build build --config Debug`
  Expected: FAIL compiling `tests/test_combat_and_physics.cpp` / `edgecase_sim`.

- [ ] **Step 3: Implement `sim/physics.hpp`, `sim/physics.cpp`, and wire into `sim/sim.cpp`**

  - Implement `smash_tap_x`/`smash_tap_y` tracking (reset to `0` when leaving deadzone `|axis| < 0.25`, increment while held outside deadzone up to `255`).
  - Implement ground/air movement, `Jumpsquat` (with `UpSmash`/`UpSpecial` jump-cancel), short-hop/full-hop, double-jump, fast-fall, `Hitlag` countdown, linear `knockback_vel` decay (`kLaunchDecayPerFrame`), AABB stage floor/wall/underside + continuous `prev_y >= plat.y && pos.y <= plat.y` pass-through platform sweep, `Hitstun` surface bounces (`0.75` restitution), single-occupant ledge grabs + all 4 ledge options (`LedgeClimb`, `LedgeAttack`, `LedgeRoll`, `LedgeDrop`), and blast-zone KO / `Respawn` / infinite-stock handling.
  - Wire `step_physics_pre_combat` and `step_blast_zones` inside `sim/sim.cpp::step_frame`.

- [ ] **Step 4: Build and run CTest to verify all 3 test suites pass**

  Run: `cmake --build build --config Debug; ctest --test-dir build -C Debug --output-on-failure`
  Expected: Build succeeds with 0 warnings; `3/3` CTest targets pass.

- [ ] **Step 5: Commit Task 3**

  Run: `git add CMakeLists.txt sim/physics.hpp sim/physics.cpp sim/sim.cpp tests/test_combat_and_physics.cpp; git commit -m "feat(sim): implement Smash 64 locomotion, jumps, stage/platforms, ledges, and blast zones"`

---

### Task 4: Full 15-Move Attack FSM, Projectiles, Shield/Roll/ShieldBreak & Grab/Throw State Machine

**Files:**
- Modify: `sim/physics.hpp`
- Modify: `sim/physics.cpp`
- Modify: `tests/test_combat_and_physics.cpp`

**Interfaces:**
- Consumes: `MoveId`, `MoveDef`, `get_move_def`, `ProjectileState`, `FighterState`
- Produces (in `sim/physics.cpp`):
  - Complete ground/air attack initiation (`Jab`, `ForwardTilt`, `UpTilt`, `DownTilt`, `ForwardSmash`, `UpSmash`, `DownSmash`, `NeutralAir`, `ForwardAir`, `BackAir`, `UpAir`, `DownAir`, `NeutralSpecial`, `UpSpecial`, `DownSpecial`), clearing `hit_targets_mask = 0` on move start
  - Aerial landing-lag cancel into `ActionState::Landing`
  - `NeutralSpecial` spawning into `GameState::projectiles` (guarded cleanly when all 16 slots are full) + projectile stepping & stage/blast deactivation
  - `UpSpecial` velocity boost on frame 4 + transition to `Fall` with `helpless = 1`
  - `Shield` drain/regen, `ShieldBreak` stun timer, `Roll` invulnerability & displacement
  - `Grab` initiation (`Grab` button or `Shield + Attack`), `GrabHold`/`Grabbed` countdown & throw trigger (`ForwardThrow`/`BackThrow`)

- [ ] **Step 1: Write failing tests for all 15 moves, projectiles, shield/roll, and grab/throw transitions in `tests/test_combat_and_physics.cpp`**

```cpp
// Tests to add in tests/test_combat_and_physics.cpp:
// 1. test_all_ground_tilts_smashes_and_jab:
//    - Neutral Attack -> Jab; held stick (8 frames) + Attack -> ForwardTilt / UpTilt / DownTilt
//    - Fresh tap (<= 5 frames) + Attack -> ForwardSmash / UpSmash / DownSmash
// 2. test_all_aerials_and_landing_lag:
//    - Airborne neutral/forward/back/up/down Attack selects NeutralAir/ForwardAir/BackAir/UpAir/DownAir
//    - Landing mid-aerial cancels into ActionState::Landing for move.landing_lag_frames then Idle
// 3. test_specials_projectiles_and_pool_exhaustion:
//    - NeutralSpecial spawns an active ProjectileState on frame 12 moving in facing direction; deactivates when exiting blast zone
//    - Review Focus #3: Filling all 16 projectile slots and firing NeutralSpecial does not crash or corrupt existing slots
//    - UpSpecial boosts fighter upward on frame 4 and ends in Fall with helpless == 1 until landing
//    - DownSpecial executes active hitbox move and returns to Idle/Fall
// 4. test_shield_drain_regen_roll_and_grab_input:
//    - Holding Shield enters Shield, drains shield_hp; releasing regenerates shield_hp up to kShieldMaxHp
//    - Shield + horizontal tap triggers Roll with invuln_frames > 0 and horizontal displacement
//    - Pressing Grab OR (Shield + Attack) enters Grab with active_move_id == MoveId::Grab
```

- [ ] **Step 2: Build and run CTest to confirm new Task 4 tests fail**

  Run: `cmake --build build --config Debug; ctest --test-dir build -C Debug --output-on-failure`
  Expected: FAIL in `combat_and_physics_tests` because attack selection, projectiles, shield, roll, and grab FSM transitions are not yet implemented.

- [ ] **Step 3: Implement full 15-move FSM, projectile spawner/stepper, shield/roll/shield-break, and grab/throw FSM in `sim/physics.cpp`**

  - Add helper `start_attack(FighterState&, MoveId)` resetting `action_state = Attack`, `active_move_id`, `state_frame = 0`, `hit_targets_mask = 0`.
  - Add helper `spawn_projectile(GameState&, std::size_t owner, MoveId)` finding the first slot with `active == 0` (no-op if all 16 active).
  - Step all active projectiles (`pos += vel`, decrement `lifetime_frames`, deactivate on solid stage AABB or blast zone).
  - Implement `Shield` (`shield_hp` drain/regen, `ShieldBreak` when `shield_hp <= 0`), `Roll` (24f, invuln 3..15), `Grab`, `GrabHold` (`grab_timer` countdown + `ForwardThrow`/`BackThrow` initiation), and `Grabbed` (locked `0.85 * holder.facing` in front of `grab_partner`).

- [ ] **Step 4: Build and run CTest to verify all 3 test suites pass**

  Run: `cmake --build build --config Debug; ctest --test-dir build -C Debug --output-on-failure`
  Expected: Build succeeds with 0 warnings; `3/3` CTest targets pass.

- [ ] **Step 5: Commit Task 4**

  Run: `git add sim/physics.hpp sim/physics.cpp tests/test_combat_and_physics.cpp; git commit -m "feat(sim): add full 15-move Smash 64 FSM, projectiles, shield/roll, and grab states"`

---

### Task 5: Bone-Bound Combat Resolution, Smash 64 Knockback, Crouch-Cancel, Shield Hits & Grab/Throw Launch

**Files:**
- Create: `sim/combat.hpp`
- Create: `sim/combat.cpp`
- Modify: `sim/sim.cpp`
- Modify: `CMakeLists.txt`
- Modify: `tests/test_combat_and_physics.cpp`

**Interfaces:**
- Consumes: `Fixed32`, `Angle16`, `sin_bam`, `cos_bam`, `SkeletonWorldPose`, `sample_fighter_pose`, `bone_world_point`, `CharacterDef`, `MoveDef`, `GameState`, `release_ledge`, `release_grab_pair`
- Produces (in `namespace edgecase::sim`, `sim/combat.hpp/.cpp`):
  - `Fixed32 compute_smash64_knockback(Fixed32 post_hit_percent, Fixed32 damage, Fixed32 weight_factor, Fixed32 kb_scaling, Fixed32 kb_base, Fixed32 ratio) noexcept`
  - `void step_combat(GameState& state) noexcept`

- [ ] **Step 1: Wire `sim/combat.cpp` in `CMakeLists.txt` and write failing combat tests in `tests/test_combat_and_physics.cpp`**

```cpp
// Tests to add in tests/test_combat_and_physics.cpp:
// 1. test_smash64_knockback_crouch_cancel_hitlag_and_linear_decay:
//    - Exact compute_smash64_knockback check vs formula; hitstun == floor_int(0.533 * kb)
//    - Jab hitting Idle vs Crouch defender: Crouch applies 0.67 ratio (lower KB & hitstun)
//    - Hit enters ActionState::Hitlag for floor(d/3)+3 frames before launching into Hitstun
//    - Knockback velocity decays linearly by kLaunchDecayPerFrame (51/5000) each Hitstun frame to exact zero
//    - ForwardSmash at 110% from stage center KOs defender past blast_x_max; UpSmash at 135% KOs past blast_y_max
// 2. test_bone_hitboxes_backair_meteor_and_projectile_hit:
//    - BackAir facing +1 launches defender behind attacker (-X knockback_vel)
//    - Grounded DownAir meteor bounces grounded defender upward (+Y knockback_vel, airborne Hitstun)
//    - NeutralSpecial projectile hits opponent and deactivates; never hits its own owner (Review Focus #3)
// 3. test_shield_block_shieldbreak_and_grab_beats_shield:
//    - ForwardSmash against shielding defender deals 0% damage, drains shield_hp, applies shieldstun & pushback
//    - Repeated heavy hits drain shield_hp to 0 -> ActionState::ShieldBreak
//    - Grab beats Shield -> enters GrabHold / Grabbed; ForwardThrow & BackThrow launch victim in opposite directions and clear grab_partner
//    - Review Focus #1: Third fighter P2 striking P0 while P0 holds P1 clears BOTH grab_partner links so P1 is released cleanly
// 4. test_hit_once_mask_and_simultaneous_trade_symmetry:
//    - Review Focus #2: Multi-frame active ForwardSmash hits defender P1 exactly once across all 5 active frames, while still able to hit P2 on a later active frame
//    - Review Focus #2: P0 and P1 landing Jab on each other on the exact same frame BOTH take equal damage, hitlag, and symmetric knockback
```

- [ ] **Step 2: Build to confirm Task 5 fails (missing `sim/combat.hpp` / `sim/combat.cpp`)**

  Run: `cmake --build build --config Debug`
  Expected: FAIL compiling `tests/test_combat_and_physics.cpp` / `edgecase_sim`.

- [ ] **Step 3: Implement `sim/combat.hpp`, `sim/combat.cpp`, and wire `step_combat(state)` into `sim/sim.cpp::step_frame`**

  - Evaluate start-of-combat `std::array<SkeletonWorldPose, kMaxPlayers>` once per tick before mutating any defender so simultaneous same-frame trades are 100% symmetric and slot-order-independent!
  - Collect pending hit events per defender (`std::array<PendingHit, kMaxPlayers>`) by checking:
    1. Active fighter attack hitboxes (sorted by `priority`, honoring `hit_targets_mask` and `is_grab`),
    2. Throw release frames (`ForwardThrow` frame 8 / `BackThrow` frame 9 hitting `grab_partner` directly as `unblockable`),
    3. Active projectiles (`proj.owner != defender`, deactivating projectile on hit).
  - Apply all pending hits cleanly: clear any `grab_partner` / `ledge_occupant` on affected fighters (`release_grab_pair`, `release_ledge`), resolve `Grab` vs `Shield` vs normal hurtbox, apply Smash 64 `KB`, `hitstun`, `hitlag`, crouch-cancel `0.67`, grounded `DownAir` upward bounce (`0.75` restitution), and low-KB grounded slide (`KB < 55` & `sin < 0.25`).
  - Wire `step_combat(state)` between `step_physics_pre_combat` and `step_blast_zones` in `sim/sim.cpp`.

- [ ] **Step 4: Build and run CTest to verify all 3 test suites pass**

  Run: `cmake --build build --config Debug; ctest --test-dir build -C Debug --output-on-failure`
  Expected: Build succeeds with 0 warnings; `3/3` CTest targets pass.

- [ ] **Step 5: Commit Task 5**

  Run: `git add CMakeLists.txt sim/combat.hpp sim/combat.cpp sim/sim.cpp tests/test_combat_and_physics.cpp; git commit -m "feat(sim): add bone-bound combat, Smash 64 knockback, shield/grab resolution, and trades"`

---

### Task 6: 6-Player Active-Combat Determinism Soak, Performance & Hygiene Verification

**Files:**
- Modify: `tests/test_combat_and_physics.cpp`

**Interfaces:**
- Consumes: full `edgecase_sim` (`init_game_state`, `step_frame`, `checksum`, `map_keyboard_to_input`, `map_gamepad_to_input`)
- Produces: end-to-end 6-player active-combat determinism + timing verification gate

- [ ] **Step 1: Add 6-player active-combat 600-frame determinism & timing test (including keyboard/gamepad mapper integration and training-dummy neutral slot) to `tests/test_combat_and_physics.cpp`**

```cpp
// Test to add in tests/test_combat_and_physics.cpp:
// test_six_player_combat_determinism_and_frame_budget:
// - Initialize two independent 6-player GameState instances with identical seed & 4 stocks
// - Drive P0 via map_keyboard_to_input, P1 via map_gamepad_to_input, P2..P4 via deterministic combat inputs
//   (attacks, jumps, specials, shields, grabs, ledge recovery), and P5 as a neutral training dummy
// - Step 600 frames: assert checksum(a) == checksum(b) on EVERY frame
// - Verify combat actually happened (total damage dealt > 0 and/or stocks lost > 0, no stale grab_partner or stuck ledge_occupant)
// - Measure wall-clock time via std::chrono::steady_clock (in test only, never in sim/): average frame time < 1.0 ms (fail if >= 1.0 ms on Release)
```

- [ ] **Step 2: Build Debug & Release, run all CTest suites, and run `sim/` zero-float/zero-dep hygiene scan**

  Run:
  ```powershell
  cmake --build build --config Debug; if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
  ctest --test-dir build -C Debug --output-on-failure -V; if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
  cmake --build build --config Release; if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
  ctest --test-dir build -C Release --output-on-failure -V; if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
  Select-String -Path sim\* -Pattern '\b(float|double|cmath|math\.h|windows\.h|SDL|imgui|iostream|random|vector|unordered_map|chrono)\b'
  ```
  Expected: Debug & Release build with 0 warnings; all 3 CTest targets (`foundation_tests`, `input_map_tests`, `combat_and_physics_tests`) pass; `Select-String` returns 0 matches in `sim/`.

- [ ] **Step 3: Commit Task 6**

  Run: `git add tests/test_combat_and_physics.cpp; git commit -m "test(sim): add 6-player active-combat determinism and frame-budget test"`

---

## Self-Review Checklist (Completed)

1. **Spec coverage:** Every requirement in Sections 5.1–5.7 and Section 6 of the Milestone 1.2 design spec maps to Tasks 1–6 (layout expansion + `TapJumpEnabled`, keyboard/gamepad mappers, `StageId::Arena`, 7 hurtboxes, all 20 `MoveId` entries, sparse 3D bone `AnimClip`s, full locomotion/jumps/platforms/ledges/blast zones, full 15-move + shield/roll/grab/throw combat, and 6-player determinism + timing).
2. **Step scan:** Every task has explicit interfaces, concrete test assertions, RED->GREEN verification, and clean commits.
3. **Type consistency:** `KeyCode`, `KeyboardState`, `KeyboardBinding`, `GamepadButton`, `GamepadState`, `GamepadBinding`, `StageId`, `StageDef`, `HurtboxDef`, `MoveId`, `HitboxDef`, `MoveDef`, `BoneKey`, `AnimKeyframe`, `AnimClip`, `ActionState`, `FighterState` (68 B), `GameState` (812 B) match verbatim across Tasks 1–6.
4. **Review Focus:** All 5 high-risk failure modes (stale grab/ledge links, simultaneous trades & hit-once mask, projectile pool exhaustion/self-hit, `INT16_MIN` `invert_y` overflow, fast-fall platform tunneling) are explicitly pinned in their owning tasks.
5. **Proportion:** Crisp interfaces and exact test contracts without transcribing implementation bodies.

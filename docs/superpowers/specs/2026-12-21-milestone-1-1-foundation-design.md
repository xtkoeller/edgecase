# Edgecase — Milestone 1.1 Foundation Design

**Date:** 2026-12-21  
**Scope:** Phase 1, Milestone 1.1 — Project Scaffolding, Deterministic Fixed-Point Math & 3D Skeleton Core, Compact 6-Player Input, Character Registry Foundation, and Flat POD `GameState` with `FNV-1a` Checksumming.

---

## 1. Intent & Why

**Edgecase** is a competitive, up-to-6-player PC platform fighter inspired by *Super Smash Bros. (64)*, aiming for zero-lag online play with friends and a crisp, high-contrast digital/telemetry minimalist look.

Milestone 1.1 lays down the headless C++20 deterministic simulation foundation (`sim/`), CMake workspace layout (`sim/`, `net/`, `tests/`), and unit test suite before any fighter physics (1.2), rollback ring buffer (1.3), soak testing (1.4), or SDL3/OpenGL presentation (Phase 2).

The foundation is intentionally shaped around three long-term requirements from day one:
1. **Bit-exact 6-player rollback determinism:** Zero floats, zero heap allocations, trivially copyable padding-free `GameState`, and fast per-frame `FNV-1a` checksumming.
2. **True Smash 64 3D skeletal architecture:** Fixed-point 3D math (`Vec3`, trig LUTs) and a canonical 19-bone humanoid skeleton evaluated deterministically in `sim/` so hurtboxes/hitboxes attach to real limbs in 1.2+ and Phase 2 OpenGL renders the exact same skeleton with zero visual/gameplay drift.
3. **Roster extensibility from one base character:** Start with one well-rounded base character while keeping `FighterState` data-driven via `CharacterId` -> read-only `CharacterDef` tables so expanding to a full multi-character roster later requires zero `GameState` schema rewrites.

---

## 2. Goals, Non-Goals, and Anti-Goals

### Goals (Milestone 1.1)
- Initialize local Git repository (`.gitignore`) and CMake C++20 multi-target build (`sim/`, `net/` scaffold, `tests/` via CTest).
- Implement `sim/fixed.hpp`: `Fixed32` (`Q16.16`), `Vec2`, `Vec3`, binary angle (`Angle16`), pure-integer trig LUTs (`sin`, `cos`, `atan2`), integer `sqrt`, and `Mat3x3`.
- Implement `sim/rng.hpp`: deterministic `Xorshift32` PRNG with unbiased integer range and fixed-point helpers.
- Implement `sim/input.hpp`: compact 6-player `PlayerInput` (quantized analog stick + button bitmask) and `FrameInputs`.
- Implement `sim/skeleton.hpp`: canonical 19-bone Smash-64-style humanoid hierarchy, compact local bone poses, and deterministic fixed-point forward kinematics (`evaluate_skeleton`) that lives completely outside `GameState`.
- Implement `sim/character.hpp`: read-only `CharacterDef` (Smash 64 `FTAttributes`-style physics/dimensions + skeleton rest offsets) with 1 base fighter (`CharacterId::Base`) in a static fixed-size registry array.
- Implement `sim/state.hpp`: flat, trivially copyable, padding-free POD `GameState` (`FighterState`, `ProjectileState`, `StageState`, `ActionState`), compile-time layout proofs, and 64-bit `FNV-1a` checksumming.
- Implement `sim/sim.hpp` & `sim/sim.cpp`: `init_game_state(...)`, deterministic Milestone 1.1 `step_frame(GameState&, const FrameInputs&)`, and `checksum(const GameState&)`.
- Build and run a zero-dependency C++20 unit test suite (`tests/test_foundation.cpp`) via CTest verifying arithmetic, overflow/edge cases, trig accuracy, PRNG repeatability, skeleton FK determinism, and `GameState` POD/padding/checksum invariants.

### Non-Goals (Deferred to Later Milestones)
- Fighter movement FSM, AABB stage/platform collision, blast zones, hitbox/hurtbox intersection, knockback/hitstun simulation (**Milestone 1.2**).
- Rollback snapshot ring buffer and resimulation loop (**Milestone 1.3**).
- 6-player 10,000-frame artificial-latency soak harness (**Milestone 1.4**).
- SDL3, OpenGL, Dear ImGui, audio, networking transport, and additional roster fighters beyond the base character (**Phase 2+**).

### Anti-Goals (Failure Conditions)
- Any `float`, `double`, `long double`, `<cmath>`, or platform-dependent floating-point call inside `sim/`.
- Any heap allocation (`new`, `std::vector`, `std::string`, `std::unordered_map`) or raw pointers inside `GameState` or the `sim/` tick path.
- Implicit compiler padding bytes inside `GameState` (which can hold indeterminate bytes and cause false `FNV-1a` desyncs).
- Any dependency from `sim/` on OS headers (`<windows.h>`), SDL3, OpenGL, or ImGui.
- Hardcoding character stats inside simulation logic instead of reading from `CharacterDef`.

---

## 3. Constraints

- **Language & Toolchain:** C++20, CMake 4.2.3, Visual Studio 18.3.2 (MSVC 14.50) on Windows; portable standard C++20 code clean under `/W4` (MSVC) and `-Wall -Wextra -Wpedantic` (Clang/GCC).
- **Zero-Dependency Simulation Core:** `edgecase_sim` static library may include only standard deterministic C++20 headers (`<cstdint>`, `<cstddef>`, `<array>`, `<type_traits>`, `<cstring>`, `<limits>`, `<span>`, `<algorithm>`). No `<cmath>`, `<random>`, `<iostream>`, or OS headers.
- **Fixed Tick Rate:** Exact 60 Hz simulation (`kTickRateHz = 60`).
- **Player Capacity:** Fixed `kMaxPlayers = 6`.
- **Resimulation Budget (Phase 1 Target):** Keep per-frame math and forward kinematics fast (microseconds for 6 fighters) to stay well under the `< 1.0 ms` single-frame resimulation exit gate in Milestone 1.4.

---

## 4. Approaches Considered & Decision

1. **Approach A — Fixed-Point 3D Skeleton in `sim/` (Selected):**  
   Put `Fixed32`, `Vec3`, trig LUTs, and deterministic 19-bone forward kinematics in `sim/`, while keeping `GameState` free of bone matrices (poses derive deterministically from `(character_id, action_state, state_frame, facing)` + static animation/character data).
   - *Tradeoffs:* Slightly more math in 1.1; negligible runtime cost; 100% authentic Smash 64 limb-attached hurtbox/hitbox feel and zero drift between simulation and Phase 2 3D rendering as the roster grows.
2. **Approach B — 2D Baked Boxes in `sim/`, 3D Skeleton Only in `app/`:**  
   Keep `sim/` 2D (`Vec2` + hand-authored rectangles) and bolt on 3D rigs only in Phase 2 visuals.
   - *Tradeoffs:* Slightly simpler 1.1, but every move on every new character requires manually keeping 2D hitboxes aligned with 3D limbs.
3. **Approach C — Offline-Baked Bone Tables:**  
   Pre-bake bone world positions offline into static fixed-point tables for every animation frame.
   - *Tradeoffs:* Zero runtime FK math, but adds an external baking pipeline that slows rapid iteration on moves and characters.

**Decision:** User selected **Approach A**.

---

## 5. Architecture & Module Design

### 5.1 Repository & CMake Layout
```text
d:\EDGECASE/
├── .gitignore
├── CMakeLists.txt
├── docs/superpowers/specs/
├── sim/
│   ├── fixed.hpp
│   ├── rng.hpp
│   ├── input.hpp
│   ├── skeleton.hpp
│   ├── character.hpp
│   ├── state.hpp
│   ├── sim.hpp
│   └── sim.cpp
├── net/
│   └── CMakeLists.txt (or stub header/source wired in root CMake for Milestone 1.3)
└── tests/
    └── test_foundation.cpp
```
- **Target `edgecase_sim` (`STATIC`):** Compiles `sim/sim.cpp` (and exposes `sim/` headers). Strict warning flags; no external libraries.
- **Target `edgecase_tests` (executable):** Links `edgecase_sim`, zero external dependencies (lightweight custom test macros/runner), registered with CTest (`enable_testing()` + `add_test`).
- **`net/`:** Directory and placeholder stub header/target scaffolded cleanly so Milestone 1.3 slots directly into the CMake graph without restructuring.

*(Builder call: zero-dependency CTest harness avoids network/FetchContent latency while keeping local rebuilds instant. Local `git init` + `.gitignore` initialized during build setup; remote repository deferred per user preference.)*

---

### 5.2 Fixed-Point Math & 3D Primitives (`sim/fixed.hpp`)

- **Type `Fixed32` (`Q16.16`):**
  - Single member `int32_t raw{0}` representing `raw / 65536`. Range: `[-32768.0, +32767.9999847]`.
  - `constexpr` factory functions (zero float overloads):
    - `Fixed32::zero()`, `Fixed32::one()`, `Fixed32::min_val()`, `Fixed32::max_val()`
    - `Fixed32::from_raw(int32_t)`
    - `Fixed32::from_int(int32_t)` (clamped on overflow)
    - `Fixed32::from_ratio(int64_t num, int64_t den)` (exact compile-time rational construction, e.g. `Fixed32::from_ratio(533, 1000)` for `0.533`, `Fixed32::from_ratio(51, 1000)` for `0.051`; `den == 0` saturates cleanly).
  - **Saturating Arithmetic (Zero Signed Overflow UB):**
    - `+`, `-`, unary `-` compute in `int64_t` and clamp to `[INT32_MIN, INT32_MAX]`.
    - `*` computes `(int64_t(a.raw) * int64_t(b.raw)) >> 16` and clamps to `[INT32_MIN, INT32_MAX]`.
    - `/` computes `(int64_t(a.raw) << 16) / int64_t(b.raw)` (truncation toward zero) and clamps; `b == 0` returns `max_val()` if `a > 0`, `min_val()` if `a < 0`, `zero()` if `a == 0`.
  - Helpers: `abs`, `min`, `max`, `clamp`, `floor_int`, `ceil_int`, `round_int`, `lerp(a, b, t)`.
  - **`sqrt_fixed(Fixed32 x)`:** Bit-exact integer square root over `uint64_t(x.raw) << 16` (returns `0` for `x <= 0`). Zero floats.
- **Angles (`Angle16` — Binary Angular Measurement):**
  - `using Angle16 = uint16_t;` where `0 = 0°`, `16384 = 90°`, `32768 = 180°`, `49152 = 270°`, wrapping naturally mod `65536`.
  - Helper `constexpr Angle16 degrees_to_bam(int32_t deg)` using integer math `(deg * 65536) / 360` with proper negative wrap.
  - **`sin_bam(Angle16)` & `cos_bam(Angle16)`:** Pure-integer quarter-wave lookup table (`257` entries covering `[0°, 90°]` in `Q16.16`, linearly interpolated across the low 6 bits of the 14-bit quadrant index). Exact values at all cardinal angles (`0`, `+1.0`, `-1.0`), `< 0.0001` max error, zero runtime floats, and compile-time integer table constants (no `std::sin` ever linked).
  - **`atan2_bam(Fixed32 y, Fixed32 x)`:** Deterministic integer/LUT octant `atan2` returning `Angle16` (`0` when `x == 0 && y == 0`), ready for stick angles and knockback trajectories in 1.2.
- **Vectors & Rotation Matrix:**
  - `Vec2 { Fixed32 x, y; }` and `Vec3 { Fixed32 x, y, z; }` with `+`, `-`, unary `-`, scalar `*`/`/`, `dot`, `length_sq` (returned as `int64_t` or `Fixed32` with overflow-safe scaling), `length`, `normalized` (returns zero vector if length is zero), and `cross` (`Vec3`).
  - `Mat3x3` (row-major `std::array<Fixed32, 9>`): identity, `from_euler_xyz(Angle16 rx, Angle16 ry, Angle16 rz)`, `mul(const Mat3x3&, const Mat3x3&)`, and `transform_vec(const Mat3x3&, Vec3)`.
  - **Coordinate Convention (2.5D Smash Standard, Right-Handed):** `+X` stage right, `+Y` stage up, `+Z` toward camera. Gameplay physics operates on `(X, Y)` while 3D bone posing uses `(X, Y, Z)`.

---

### 5.3 Deterministic PRNG (`sim/rng.hpp`)

- `struct Xorshift32 { uint32_t state; };`
  - `static constexpr uint32_t kDefaultSeed = 0x9E3779B9u;`
  - Factory `Xorshift32::from_seed(uint32_t seed)` coerces `seed == 0` to `kDefaultSeed` (since `0` is a fixed point of xorshift32).
  - `next_u32()` implements standard Marsaglia xorshift32 (`^= << 13`, `^= >> 17`, `^= << 5`), guarding against zero state.
  - `next_range(uint32_t bound)` uses rejection-sampled unbiased integer multiplication (or Lemire/threshold method) returning `0` if `bound <= 1`.
  - `next_fixed_01()` returns `Fixed32::from_raw(int32_t(next_u32() >> 16))` uniformly in `[0, 1)`.
  - `static_assert(std::has_unique_object_representations_v<Xorshift32>)`.

---

### 5.4 Compact 6-Player Input (`sim/input.hpp`)

*(Builder call: quantized `int8_t` analog stick X/Y + 16-bit button bitmask = 4 bytes/player, 24 bytes/frame for 6 players, enabling Smash 64 walk/dash, tilts vs. smashes, DI, and angled recovery on both gamepad and keyboard.)*

- `static constexpr std::size_t kMaxPlayers = 6;`
- `namespace InputButton` (`uint16_t` bitmask):
  - `Jump = 1u << 0`
  - `Attack = 1u << 1`
  - `Special = 1u << 2`
  - `Grab = 1u << 3`
  - `Shield = 1u << 4`
  - `Up = 1u << 5`, `Down = 1u << 6`, `Left = 1u << 7`, `Right = 1u << 8` (optional digital/D-pad inputs for keyboard or taunts)
  - `Taunt = 1u << 9`
- `struct PlayerInput`:
  - `uint16_t buttons{0};`
  - `int8_t stick_x{0};` (clamped/normalized to `[-127, 127]` via helper; `-128` treated as `-127` in `stick_x_fixed()`)
  - `int8_t stick_y{0};`
  - `static_assert(sizeof(PlayerInput) == 4)` and `static_assert(std::has_unique_object_representations_v<PlayerInput>)`.
- `struct FrameInputs`:
  - `std::array<PlayerInput, kMaxPlayers> players{};`
  - `static_assert(sizeof(FrameInputs) == 24)` and `static_assert(std::has_unique_object_representations_v<FrameInputs>)`.
- Pure helper methods: `has_button(uint16_t mask)`, `pressed(prev, mask)`, `released(prev, mask)`, `stick_x_fixed()`, `stick_y_fixed()`.

---

### 5.5 3D Humanoid Skeleton & Forward Kinematics (`sim/skeleton.hpp`)

Mirrors Smash 64's hierarchical joint tree (`DObj`/`FTParts` in `ssb-decomp-re`):

- **Canonical 19-Bone Enum (`BoneId : uint8_t`, `kBoneCount = 19`):**
  ```text
  0  Root       (parent -1)
  1  Pelvis     (parent  0 Root)
  2  Spine      (parent  1 Pelvis)
  3  Chest      (parent  2 Spine)
  4  Neck       (parent  3 Chest)
  5  Head       (parent  4 Neck)
  6  ShoulderL  (parent  3 Chest)
  7  ElbowL     (parent  6 ShoulderL)
  8  HandL      (parent  7 ElbowL)
  9  ShoulderR  (parent  3 Chest)
  10 ElbowR     (parent  9 ShoulderR)
  11 HandR      (parent 10 ElbowR)
  12 HipL       (parent  1 Pelvis)
  13 KneeL      (parent 12 HipL)
  14 FootL      (parent 13 KneeL)
  15 HipR       (parent  1 Pelvis)
  16 KneeR      (parent 15 HipR)
  17 FootR      (parent 16 KneeR)
  18 Extra      (parent  3 Chest)  // reserved for props/weapons/tails on future characters
  ```
  Parent indices strictly satisfy `parent < index`, enabling a single flat, non-recursive linear FK pass (`0..18`).

- **Types (transient evaluation structs — NEVER placed in `GameState`):**
  - `struct BoneLocalPose { Vec3 offset; Angle16 rx, ry, rz; };`
  - `struct SkeletonLocalPose { std::array<BoneLocalPose, kBoneCount> bones; };`
  - `struct BoneWorldTransform { Vec3 pos; Mat3x3 rot; };`
  - `struct SkeletonWorldPose { std::array<BoneWorldTransform, kBoneCount> bones; };`
- **Deterministic Evaluation API:**
  - `SkeletonWorldPose evaluate_skeleton(Vec3 root_world_pos, int8_t facing, const std::array<Vec3, kBoneCount>& rest_offsets, const SkeletonLocalPose& local_pose);`
  - **Facing Convention:** `facing >= 0` (`+1`, facing right) applies root yaw `0°`; `facing < 0` (`-1`, facing left) applies root yaw `180°` around `+Y`. This preserves right-handed rotation matrices (`det = +1`) for both physics offsets and future OpenGL rendering without inside-out mesh normals.
  - `Vec3 bone_world_point(const SkeletonWorldPose& pose, BoneId bone, Vec3 local_offset);` computes the exact world position of any bone-attached hurtbox or hitbox point.

---

### 5.6 Data-Driven Character Registry (`sim/character.hpp`)

- `enum class CharacterId : uint8_t { Base = 0, Count = 1 };`
- `struct CharacterDef` (static read-only data; never copied in rollback):
  - **Smash 64 Physics Attributes (`Fixed32` / `uint8_t`):**
    - `weight_factor` (Smash 64 weight multiplier $w$; heavier fighters have lower $w$; base fighter normalized around `1.00`)
    - `gravity`, `max_fall_speed`, `fast_fall_speed`
    - `walk_speed`, `run_speed`, `ground_accel`, `ground_friction`
    - `air_speed`, `air_accel`, `air_friction`
    - `full_hop_vel`, `short_hop_vel`, `double_jump_vel`
    - `ecb_half_width`, `ecb_height` (Environmental Collision Box for stage/platform collision in 1.2)
    - `ledge_grab_offset_x`, `ledge_grab_offset_y`, `ledge_grab_half_w`, `ledge_grab_half_h`
    - `max_jumps` (`2`), `jumpsquat_frames` (`4`)
  - **Skeleton Bind Geometry:**
    - `std::array<Vec3, kBoneCount> rest_offsets` defining a balanced ~1.8-unit-tall humanoid rig (pelvis height ~0.95, head ~1.75, arm/leg proportions) so our base fighter immediately has a valid 3D skeleton for FK testing in 1.1, bone-bound hurtboxes/hitboxes in 1.2, and 3D wireframe rendering in Phase 2.
- `const CharacterDef& get_character_def(CharacterId id);` (indexes into a `constexpr std::array<CharacterDef, static_cast<std::size_t>(CharacterId::Count)>`, safely falling back to `CharacterId::Base` for out-of-range IDs).

---

### 5.7 Flat POD `GameState` & `FNV-1a` Checksumming (`sim/state.hpp`)

- **Ironclad Zero-Padding Invariant:**
  Every struct stored inside `GameState` orders fields largest-alignment-first, explicitly names and zero-initializes any trailing alignment bytes (`uint8_t _pad[N]{}`), uses `uint8_t` instead of `bool` for flags, and is enforced at compile time with:
  ```cpp
  static_assert(std::is_trivially_copyable_v<GameState>);
  static_assert(std::is_standard_layout_v<GameState>);
  static_assert(std::has_unique_object_representations_v<GameState>);
  ```
  `std::has_unique_object_representations_v<GameState>` guarantees at compile time that **zero implicit padding bits exist anywhere inside `GameState`**, making raw-byte `FNV-1a` hashing 100% immune to uninitialized padding desyncs.

- **Core Enums & Constants:**
  - `kTickRateHz = 60`, `kMaxPlayers = 6`, `kMaxProjectiles = 16`, `kMaxLedges = 2`.
  - `enum class ActionState : uint8_t`:
    `Inactive = 0`, `Idle`, `Run`, `Jump`, `Fall`, `Attack`, `Hitlag`, `Hitstun`, `LedgeHang`, `Respawn`, `LedgeClimb`, `LedgeAttack`, `LedgeRoll`, `LedgeDrop`.
- **`FighterState` (all fields fixed-size, padding-free):**
  - `Vec2 pos{}` (2D gameplay plane position)
  - `Vec2 vel{}` (voluntary movement / gravity velocity)
  - `Vec2 knockback_vel{}` (separate Smash 64 launch velocity decaying linearly per frame)
  - `Fixed32 damage{}` (percentage `0.0..999.0`)
  - `PlayerInput prev_input{}` (4 bytes — enables deterministic edge-triggered input / tap-jump inside rollback)
  - `uint16_t state_frame{0}`
  - `uint16_t hitlag_frames{0}`
  - `uint16_t hitstun_frames{0}`
  - `uint16_t invuln_frames{0}`
  - `uint16_t ledge_cooldown{0}`
  - `uint16_t active_move_id{0}`
  - `CharacterId character_id{CharacterId::Base}`
  - `ActionState action_state{ActionState::Inactive}`
  - `int8_t facing{1}` (`+1` right, `-1` left)
  - `uint8_t stocks{0}`
  - `uint8_t jumps_remaining{0}`
  - `uint8_t grounded{0}` (`0` or `1`)
  - `uint8_t active{0}` (`0` or `1`)
  - `int8_t grabbed_ledge{-1}` (`-1` none, `0` left ledge, `1` right ledge)
  - *(plus any explicit zeroed `_pad` bytes needed to align cleanly to 4 bytes with `has_unique_object_representations_v`)*
- **`ProjectileState` (fixed slot array inside `GameState`, padding-free):**
  - `Vec2 pos{}`, `Vec2 vel{}`, `uint16_t lifetime_frames{0}`, `uint16_t move_id{0}`, `int8_t owner{-1}`, `int8_t facing{1}`, `uint8_t active{0}`, `uint8_t _pad{0}`.
- **`StageState` (padding-free):**
  - `uint32_t stage_timer{0}`, `uint8_t stage_id{0}`, `int8_t ledge_occupant[kMaxLedges]{-1, -1}` (single-occupant Smash 64 edgehogging slots), `uint8_t _pad{0}`.
- **`GameState` (padding-free):**
  - `uint32_t frame{0}`
  - `Xorshift32 rng{}`
  - `StageState stage{}`
  - `std::array<FighterState, kMaxPlayers> fighters{}`
  - `std::array<ProjectileState, kMaxProjectiles> projectiles{}`
  - `uint8_t active_player_count{0}`
  - `uint8_t _pad[3]{}`
- **Checksumming (`checksum_state`):**
  - 64-bit `FNV-1a` (`offset = 14695981039346656037ULL`, `prime = 1099511628211ULL`) over `reinterpret_cast<const uint8_t*>(&state)` for `sizeof(GameState)` bytes.

---

### 5.8 Simulation Entry Points (`sim/sim.hpp`, `sim/sim.cpp`)

- `GameState init_game_state(uint32_t seed, uint8_t player_count, const std::array<CharacterId, kMaxPlayers>& roster, uint8_t starting_stocks = 4);`
  - Zero-initializes the entire `GameState`, seeds `rng`, configures `player_count` (clamped to `[1, kMaxPlayers]`) active fighters with symmetric spawn positions, `ActionState::Idle`, `facing` toward stage center, and `starting_stocks`.
- `void step_frame(GameState& state, const FrameInputs& inputs);`
  - Milestone 1.1 deterministic baseline tick: increments `state.frame`, increments `state.stage.stage_timer`, advances `state_frame` and updates `prev_input` for each active fighter (Milestone 1.2 replaces the body with full FSM, stage collision, skeleton-driven hurtbox/hitbox combat, and knockback).
- `uint64_t checksum(const GameState& state);`
  - Delegates to `checksum_state(state)`.

---

## 6. Verification & Unit Test Plan (Milestone 1.1)

`tests/test_foundation.cpp` (executed via `ctest --output-on-failure`) verifies:
1. **`Fixed32` Arithmetic & Edge Cases:** exact `from_int` / `from_ratio`, `+`, `-`, `*`, `/`, saturation at `INT32_MIN`/`INT32_MAX` (no wrap/UB), divide-by-zero saturation, `floor_int`/`ceil_int`/`round_int`, `sqrt_fixed` accuracy on `0`, `1`, `2`, `4`, `100`, negative inputs, and Smash 64 knockback formula fixed-point spot-check (confirming no intermediate overflow at `999%` damage).
2. **Angles, Trig LUTs & 3D Math:** exact cardinal values for `sin_bam`/`cos_bam` (`0°`, `90°`, `180°`, `270°`), symmetry (`sin(a)^2 + cos(a)^2 ≈ 1.0` across all 65,536 BAM angles within tight tolerance), `atan2_bam` across all quadrants + `(0,0)`, `Vec3` dot/cross/length/normalize, and `Mat3x3` orthogonality & Euler rotation.
3. **`Xorshift32` Determinism:** identical sequences from identical seeds, `seed == 0` never locks to `0`, `next_range` bounds respected across 10,000 samples, `next_fixed_01` within `[0, 1)`.
4. **`InputFrame` Packing:** exact sizes (`4` and `24` bytes), button edge detection (`pressed`/`released`), symmetric stick normalization (`-128` -> `-127`).
5. **3D Skeleton FK & Character Registry:** topological parent order (`parent < i`), rest pose bone heights/symmetry, `facing = +1` vs `facing = -1` mirrors `X` while keeping `det(rot) ≈ +1`, `bone_world_point` tracks rotated limbs accurately, and `get_character_def` handles valid & out-of-range IDs safely.
6. **`GameState` POD & `FNV-1a` Invariants:** compile-time `is_trivially_copyable_v` + `has_unique_object_representations_v`, `std::memcpy` round-trip produces identical checksum, identical `init_game_state` + `step_frame` runs produce identical checksums across 1,000 ticks, and flipping any single byte (field) inside `GameState` changes the checksum.
7. **Zero-Float & Zero-Dep Hygiene:** Verify `sim/` compiles cleanly as a standalone static library with zero external libraries and zero floating-point types or `<cmath>` includes.

---

## 7. Left to the Builder

- Exact CMake target properties/options and MSVC/GCC/Clang warning flags (as long as `sim/` stays zero-dependency C++20 and builds cleanly under MSVC 14.50).
- Exact rest-pose bone coordinates for `CharacterId::Base` (as long as proportions are symmetric humanoid ~1.8 units tall and documented cleanly).
- Exact internal LUT table generation (compile-time precomputed `constexpr` 257-entry integer array in `sim/fixed.hpp`) and exact octant approximation for `atan2_bam` (as long as max error stays small and all unit tests verify accuracy across the full circle).
- Choice of exact inline helper ergonomics and namespace (`edgecase::sim`).

---

## 8. Captured Future Roadmap Notes (Phase 2+)

Noted during design sign-off so data boundaries stay friendly from Milestone 1.1 onward:
- **Authoring & Editing:** Stages/levels, characters (`CharacterDef`), and bone animations (`SkeletonLocalPose` clips) will need user-friendly editing workflows later (data-driven structs + live Dear ImGui / file-backed editors in Phase 2+).
- **Single-Player Feel-Test / Training Lab:** Support a lightweight single-player lab mode with a configurable dummy (idle or simple scripted actions like jump/crouch/DI) to tune movement and hitstun feel without needing full CPU AI — naturally supported because `step_frame` consumes plain `FrameInputs` per slot.


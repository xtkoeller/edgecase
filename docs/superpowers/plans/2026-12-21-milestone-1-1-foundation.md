# Edgecase Milestone 1.1 Foundation Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Initialize the local Git + CMake C++20 workspace (`sim/`, `net/`, `tests/`) and implement the zero-dependency, deterministic simulation foundation (`Fixed32` Q16.16 + 3D fixed-point math/trig LUTs, `Xorshift32`, 6-player `InputFrame`, 19-bone Smash 64 skeleton FK, data-driven `CharacterDef` registry with 1 base fighter, and padding-free POD `GameState` with 64-bit `FNV-1a` checksumming) verified by CTest unit tests.

**Architecture:** All simulation primitives live under `namespace edgecase::sim` in the zero-dependency static library `edgecase_sim`. Math uses saturating `Q16.16` fixed-point and 16-bit binary angles (`Angle16`) with pure-integer lookup tables; 3D skeleton poses evaluate transiently outside `GameState` so rollback snapshots stay compact and satisfy `std::has_unique_object_representations_v<GameState>` (compile-time proof of zero implicit padding for raw-byte `FNV-1a` hashing).

**Tech Stack:** C++20, CMake 4.2.3, MSVC 14.50 (Visual Studio 18.3.2 on Windows), CTest, zero-dependency custom test harness, local Git.

**Spec:** [2026-12-21-milestone-1-1-foundation-design.md](file:///d:/EDGECASE/docs/superpowers/specs/2026-12-21-milestone-1-1-foundation-design.md)

## Global Constraints

- C++20 standard (`CMAKE_CXX_STANDARD 20`, `CMAKE_CXX_STANDARD_REQUIRED ON`, `CMAKE_CXX_EXTENSIONS OFF`), warning-clean under `/W4` (MSVC) and `-Wall -Wextra -Wpedantic` (GCC/Clang).
- Zero external libraries and zero OS headers in `sim/` (`edgecase_sim`); allow only deterministic C++20 standard headers (`<cstdint>`, `<cstddef>`, `<array>`, `<type_traits>`, `<cstring>`, `<limits>`, `<span>`, `<algorithm>`).
- Zero `float`, `double`, `long double`, `<cmath>`, `<random>`, or `<iostream>` anywhere in `sim/`.
- Zero heap allocations (`new`, `std::vector`, `std::string`, `std::unordered_map`) and zero pointers inside `GameState` or the `sim/` tick path.
- Fixed tick rate `kTickRateHz = 60`, player capacity `kMaxPlayers = 6`, projectile capacity `kMaxProjectiles = 16`, ledge count `kMaxLedges = 2`.
- All types inside `GameState` must satisfy `std::is_trivially_copyable_v<T>`, `std::is_standard_layout_v<T>`, and `std::has_unique_object_representations_v<T>`.
- Right-handed 2.5D coordinates (`+X` right, `+Y` up, `+Z` toward camera); facing flips via `180°` Y-yaw (`det(rot) = +1`).

## Review Focus

1. **`-Fixed32::min_val()` signed negation overflow:** Negating `INT32_MIN` in 32-bit signed math is UB; unary `-` must saturate to `Fixed32::max_val()`. (Pinned in Task 1.)
2. **Large-vector `Vec2`/`Vec3::length()` & `normalized()` overflow:** Squaring components > ~181 in `Q16.16` overflows `int32_t`; `length` and `normalized` must accumulate `int64_t` raw squares and use 64-bit integer square root so stage/blast-zone distances never overflow. (Pinned in Task 2.)
3. **Asymmetric `int8_t` stick value `-128` (`INT8_MIN`):** Dividing `-128` by `127` yields `< -1.0`; `stick_x_fixed()` and `stick_y_fixed()` must clamp `-128` to `-127` so left/right inputs stay symmetric in `[-1.0, +1.0]`. (Pinned in Task 3.)
4. **Out-of-range enum values (`CharacterId`, `BoneId`):** Casting invalid `uint8_t` values must never read out of bounds; `get_character_def` falls back to `CharacterId::Base` and `bone_world_point` falls back to `BoneId::Root`. (Pinned in Task 4.)
5. **Out-of-range `player_count` (`0`, `> 6`) & poisoned stack memory before `GameState` init:** `init_game_state` clamps `player_count` to `[1, kMaxPlayers]`, and initializing `GameState` over `0xAA`-filled raw storage must produce the exact same `FNV-1a` checksum as zeroed memory (runtime verification of zero padding leaks). (Pinned in Task 5.)

---

## File Structure

| File | Responsibility |
| --- | --- |
| `.gitignore` | Ignore `build/`, Visual Studio/IDE outputs, compiled binaries |
| `CMakeLists.txt` | Root C++20 CMake project: `edgecase_sim` static lib, `edgecase_net` stub interface/lib, `edgecase_tests` CTest executable |
| `net/rollback_stub.hpp` | Placeholder header reserving `net/` target structure for Milestone 1.3 |
| `sim/fixed.hpp` | `Fixed32` Q16.16 saturating math, `sqrt_fixed`, `Angle16`, 257-entry integer trig LUTs (`sin_bam`/`cos_bam`), `atan2_bam`, `Vec2`, `Vec3`, `Mat3x3` |
| `sim/rng.hpp` | Deterministic `Xorshift32` PRNG with zero-seed guard, unbiased `next_range`, `next_fixed_01` |
| `sim/input.hpp` | `InputButton`, 4-byte `PlayerInput`, 24-byte `FrameInputs`, edge helpers & symmetric stick conversion |
| `sim/skeleton.hpp` | 19-bone Smash 64 `BoneId` hierarchy, `BoneLocalPose`/`SkeletonLocalPose`, `BoneWorldTransform`/`SkeletonWorldPose`, `evaluate_skeleton`, `bone_world_point` |
| `sim/character.hpp` | `CharacterId`, read-only `CharacterDef` (Smash 64 attributes + 19-bone bind offsets), `get_character_def` |
| `sim/state.hpp` | `ActionState`, `FighterState`, `ProjectileState`, `StageState`, `GameState` with zero-padding `static_assert`s and 64-bit `checksum_state` |
| `sim/sim.hpp` / `sim/sim.cpp` | `init_game_state`, Milestone 1.1 deterministic `step_frame`, `checksum` |
| `tests/test_harness.hpp` | Zero-dependency test macro & runner (`EDGECASE_TEST`, `EXPECT_TRUE`, `EXPECT_EQ`, `EXPECT_NEAR_RAW`) |
| `tests/test_foundation.cpp` | Unit test suites for all Milestone 1.1 modules and hygiene invariants |

---

### Task 1: Project Scaffolding, Local Git Init, and `Fixed32` Arithmetic Core

**Files:**
- Create: `.gitignore`
- Create: `CMakeLists.txt`
- Create: `net/rollback_stub.hpp`
- Create: `sim/fixed.hpp`
- Create: `sim/sim.cpp` (initial minimal translation unit so `edgecase_sim` builds as a static library)
- Create: `tests/test_harness.hpp`
- Create: `tests/test_foundation.cpp`

**Interfaces:**
- Consumes: none (first task)
- Produces (in `namespace edgecase::sim`, `sim/fixed.hpp`):
  - `struct Fixed32 { int32_t raw{0}; ... };`
  - `static constexpr int32_t kFracBits = 16; static constexpr int32_t kOneRaw = 1 << 16;`
  - `Fixed32::zero()`, `Fixed32::one()`, `Fixed32::min_val()`, `Fixed32::max_val()`
  - `Fixed32::from_raw(int32_t)`, `Fixed32::from_int(int32_t)`, `Fixed32::from_ratio(int64_t num, int64_t den)`
  - Saturating operators `+`, `-`, unary `-`, `*`, `/`, `+=`, `-=`, `*=`, `/=`, `<=>`, `==`
  - Free functions: `abs(Fixed32)`, `min(Fixed32, Fixed32)`, `max(Fixed32, Fixed32)`, `clamp(Fixed32, Fixed32, Fixed32)`, `floor_int(Fixed32)`, `ceil_int(Fixed32)`, `round_int(Fixed32)`, `lerp(Fixed32, Fixed32, Fixed32)`, `sqrt_fixed(Fixed32)`
  - `static_assert(std::has_unique_object_representations_v<Fixed32>)`

- [ ] **Step 1: Initialize local Git repository, `.gitignore`, CMake project, `net/` stub, and test harness**

  Initialize Git in `d:\EDGECASE` (`git init`), create `.gitignore` ignoring `build/`, `.vs/`, `out/`, `*.user`, `*.suo`, `CMakeUserPresets.json`.
  Create `CMakeLists.txt` defining:
  - `project(edgecase LANGUAGES CXX)` with C++20 required and extensions off.
  - Warning interface flags (`/W4 /permissive-` on MSVC; `-Wall -Wextra -Wpedantic` on GCC/Clang).
  - Static library `edgecase_sim` from `sim/sim.cpp` with public include directory `${CMAKE_CURRENT_SOURCE_DIR}`.
  - Interface target `edgecase_net` exposing `net/` and linking `edgecase_sim` (ready to become a compiled library in Milestone 1.3).
  - Executable `edgecase_tests` from `tests/test_foundation.cpp` linking `edgecase_sim`, registered with `enable_testing()` and `add_test(NAME foundation_tests COMMAND edgecase_tests)`.
  Create `net/rollback_stub.hpp` (empty namespace `edgecase::net` placeholder comment) and `tests/test_harness.hpp` providing `EXPECT_TRUE`, `EXPECT_EQ`, `EXPECT_NEAR_RAW` and a simple test registry/runner returning `0` on pass, `1` on failure.
  Create minimal `sim/sim.cpp` including `sim/fixed.hpp` (and an empty placeholder symbol `int sim_link_anchor()` until Task 5 fills in `sim.cpp`).

- [ ] **Step 2: Write failing `Fixed32` unit tests in `tests/test_foundation.cpp`**

```cpp
// Tests to add in tests/test_foundation.cpp:
// 1. test_fixed32_construction_and_traits:
//    - static_assert(sizeof(Fixed32) == 4 && std::has_unique_object_representations_v<Fixed32>)
//    - from_int(0) == zero(), from_int(1) == one(), from_raw(65536) == one()
//    - from_int(40000) == max_val(), from_int(-40000) == min_val()
//    - from_ratio(533, 1000).raw == 34930 (floor/trunc of 533*65536/1000 = 34930)
//    - from_ratio(1, 0) == max_val(), from_ratio(-1, 0) == min_val(), from_ratio(0, 0) == zero()
// 2. test_fixed32_saturating_arithmetic:
//    - from_int(3) + from_int(4) == from_int(7)
//    - from_int(20000) + from_int(20000) == max_val()
//    - from_int(-20000) - from_int(20000) == min_val()
//    - (-Fixed32::min_val()) == Fixed32::max_val()   // Review Focus #1
//    - abs(Fixed32::min_val()) == Fixed32::max_val()
//    - from_ratio(3, 2) * from_int(4) == from_int(6)
//    - from_int(300) * from_int(300) == max_val()
//    - from_int(-300) * from_int(300) == min_val()
//    - from_int(7) / from_int(2) == from_ratio(7, 2)
//    - from_int(5) / zero() == max_val(), from_int(-5) / zero() == min_val(), zero() / zero() == zero()
// 3. test_fixed32_rounding_and_sqrt:
//    - floor_int(from_ratio(7, 2)) == 3, floor_int(from_ratio(-1, 2)) == -1
//    - ceil_int(from_ratio(1, 2)) == 1, ceil_int(from_ratio(-3, 2)) == -1
//    - round_int(from_ratio(3, 2)) == 2, round_int(from_ratio(-3, 2)) == -2
//    - sqrt_fixed(zero()) == zero(), sqrt_fixed(from_int(-4)) == zero()
//    - sqrt_fixed(one()) == one(), sqrt_fixed(from_int(4)) == from_int(2)
//    - EXPECT_NEAR_RAW(sqrt_fixed(from_int(2)).raw, 92681, 1)  // sqrt(2) * 65536 = 92681.9
//    - sqrt_fixed(from_int(100)) == from_int(10)
// 4. test_fixed32_smash64_knockback_no_overflow:
//    - Evaluate Smash 64 KB formula at p=999, d=25, w=1.0, s=1.0, b=30, r=1.0 using Fixed32
//    - Verify result < max_val() and > from_int(1500) (expected ~1918.29), hitstun = floor_int(0.533 * kb) > 1000
```

- [ ] **Step 3: Configure CMake and run build to confirm tests fail (missing `sim/fixed.hpp`)**

  Run: `cmake -S . -B build; cmake --build build --config Debug`
  Expected: FAIL compiling `sim/sim.cpp` / `tests/test_foundation.cpp` because `sim/fixed.hpp` does not exist yet.

- [ ] **Step 4: Implement `Fixed32` and integer `sqrt_fixed` in `sim/fixed.hpp`**

  Implement `Fixed32` in `namespace edgecase::sim` with `int64_t` saturating intermediates, `from_ratio(int64_t num, int64_t den)` shifting `(num * kOneRaw) / den` cleanly with `int64_t` saturation, and exact 64-bit integer bitwise `isqrt64(uint64_t)` backing `sqrt_fixed(Fixed32)` (computing `isqrt64(uint64_t(x.raw) << 16)`). Include only `<cstdint>`, `<limits>`, `<type_traits>`, `<compare>`.

- [ ] **Step 5: Build and run CTest to confirm Task 1 tests pass**

  Run: `cmake --build build --config Debug; ctest --test-dir build -C Debug --output-on-failure`
  Expected: Build succeeds with 0 warnings; `1/1 Test #1: foundation_tests ... Passed`.

- [ ] **Step 6: Commit Task 1**

  Run: `git add .gitignore CMakeLists.txt net/rollback_stub.hpp sim/fixed.hpp sim/sim.cpp tests/test_harness.hpp tests/test_foundation.cpp edgecase_phase_1_kickoff_spec.md docs/superpowers/specs/2026-12-21-milestone-1-1-foundation-design.md docs/superpowers/plans/2026-12-21-milestone-1-1-foundation.md; git commit -m "feat(sim): scaffold CMake project and Fixed32 Q16.16 core"`

---

### Task 2: Binary Angles (`Angle16`), Pure-Integer Trig LUTs, `Vec2`/`Vec3`, and `Mat3x3`

**Files:**
- Modify: `sim/fixed.hpp`
- Modify: `tests/test_foundation.cpp`

**Interfaces:**
- Consumes: `Fixed32`, `sqrt_fixed` from Task 1 (`sim/fixed.hpp`)
- Produces (in `namespace edgecase::sim`, `sim/fixed.hpp`):
  - `using Angle16 = uint16_t;`
  - `constexpr Angle16 kAngle90 = 16384u, kAngle180 = 32768u, kAngle270 = 49152u;`
  - `constexpr Angle16 degrees_to_bam(int32_t deg)`
  - `constexpr Fixed32 sin_bam(Angle16 angle)` and `constexpr Fixed32 cos_bam(Angle16 angle)`
  - `constexpr Angle16 atan2_bam(Fixed32 y, Fixed32 x)`
  - `struct Vec2 { Fixed32 x{}; Fixed32 y{}; ... };` (`+`, `-`, unary `-`, `* Fixed32`, `/ Fixed32`, `==`, `dot`, `length`, `normalized`)
  - `struct Vec3 { Fixed32 x{}; Fixed32 y{}; Fixed32 z{}; ... };` (`+`, `-`, unary `-`, `* Fixed32`, `/ Fixed32`, `==`, `dot`, `cross`, `length`, `normalized`)
  - `struct Mat3x3 { std::array<Fixed32, 9> m{}; ... };` (`identity()`, `from_euler_xyz(Angle16 rx, Angle16 ry, Angle16 rz)`, `mul(const Mat3x3&, const Mat3x3&)`, `transform_vec(const Mat3x3&, Vec3)`, `determinant()`)
  - `static_assert(std::has_unique_object_representations_v<Vec2>)` and `static_assert(std::has_unique_object_representations_v<Vec3>)`

- [ ] **Step 1: Write failing tests for `Angle16`, trig LUTs, `Vec2`/`Vec3`, and `Mat3x3` in `tests/test_foundation.cpp`**

```cpp
// Tests to add in tests/test_foundation.cpp:
// 1. test_trig_cardinals_and_circle:
//    - degrees_to_bam(0) == 0, degrees_to_bam(90) == 16384, degrees_to_bam(180) == 32768, degrees_to_bam(-90) == 49152
//    - sin_bam(0) == 0, cos_bam(0) == 1
//    - sin_bam(16384) == 1, cos_bam(16384) == 0
//    - sin_bam(32768) == 0, cos_bam(32768) == -1
//    - sin_bam(49152) == -1, cos_bam(49152) == 0
//    - Loop all 65536 Angle16 values: |sin^2 + cos^2 - 1.0| <= raw 128 (~0.002) and sin(-a) == -sin(a)
// 2. test_atan2_all_octants:
//    - atan2_bam(0, 0) == 0
//    - atan2_bam(0, 1) == 0, atan2_bam(1, 0) == 16384, atan2_bam(0, -1) == 32768, atan2_bam(-1, 0) == 49152
//    - Sweep 360 angles in 5-degree steps: circular angular error between angle and atan2_bam(sin_bam(a), cos_bam(a)) <= 200 BAM (~1.1 deg)
// 3. test_vec2_vec3_and_large_length:
//    - Vec2{3, 4}.length() == from_int(5), Vec2{0, 0}.normalized() == Vec2{0, 0}
//    - Vec3{1, 0, 0}.cross({0, 1, 0}) == Vec3{0, 0, 1}
//    - Large blast-zone vector Vec2{300, 400}.length() == from_int(500)        // Review Focus #2
//    - Large Vec3{300, 400, 0}.normalized() near {0.6, 0.8, 0} within raw 4   // Review Focus #2
// 4. test_mat3x3_rotations:
//    - Mat3x3::from_euler_xyz(0, kAngle180, 0).transform_vec({1, 2, 3}) == Vec3{-1, 2, -3}
//    - Mat3x3::from_euler_xyz(0, 0, kAngle90).transform_vec({1, 0, 0}) == Vec3{0, 1, 0}
//    - determinant of Mat3x3::from_euler_xyz(degrees_to_bam(35), degrees_to_bam(120), degrees_to_bam(210)) within raw 512 of Fixed32::one()
```

- [ ] **Step 2: Build to confirm tests fail (new symbols undefined)**

  Run: `cmake --build build --config Debug`
  Expected: FAIL with undeclared identifiers `Angle16`, `sin_bam`, `Vec2`, `Vec3`, `Mat3x3`.

- [ ] **Step 3: Implement `Angle16`, 257-entry integer quarter-wave LUT (`sin_bam`/`cos_bam`), `atan2_bam`, `Vec2`, `Vec3`, and `Mat3x3` in `sim/fixed.hpp`**

  - Store a precomputed 257-entry `constexpr std::array<int32_t, 257>` quarter-wave sine table (`round(sin(i * pi / 512) * 65536)` for `i = 0..256`, with `table[0] = 0`, `table[256] = 65536`). Interpolate using the low 6 bits of the 14-bit quadrant index `(angle & 0x3FFFu)`.
  - Implement `atan2_bam(Fixed32 y, Fixed32 x)` via octant reduction into `[0, 1]` ratio `r = min(|x|, |y|) / max(|x|, |y|)` (using `int64_t` scaled ratio) + a 65-entry integer `atan` LUT covering `[0, 1]` -> `[0, 8192]` BAM with linear interpolation.
  - Implement `Vec2::length()` and `Vec3::length()` using `uint64_t sum = uint64_t(int64_t(x.raw)*x.raw) + ...`, calling `isqrt64(sum)` directly (since `sqrt((x*2^16)^2 + ...) = len * 2^16`, no overflow even up to `±32767`!). Implement `normalized()` using `int64_t` scaling `(int64_t(c.raw) << 16) / len.raw`.
  - Implement `Mat3x3::from_euler_xyz(rx, ry, rz)` as `Rz * Ry * Rx` (right-handed intrinsic XYZ / extrinsic ZYX convention, documented inline).

- [ ] **Step 4: Build and run CTest to confirm Task 2 tests pass**

  Run: `cmake --build build --config Debug; ctest --test-dir build -C Debug --output-on-failure`
  Expected: Build succeeds with 0 warnings; all Task 1 + Task 2 tests pass.

- [ ] **Step 5: Commit Task 2**

  Run: `git add sim/fixed.hpp tests/test_foundation.cpp; git commit -m "feat(sim): add Angle16 integer trig LUTs, Vec2/Vec3, and Mat3x3"`

---

### Task 3: Deterministic `Xorshift32` PRNG and Compact 6-Player `InputFrame`

**Files:**
- Create: `sim/rng.hpp`
- Create: `sim/input.hpp`
- Modify: `tests/test_foundation.cpp`

**Interfaces:**
- Consumes: `Fixed32` from Task 1 (`sim/fixed.hpp`)
- Produces:
  - In `sim/rng.hpp` (`namespace edgecase::sim`):
    - `struct Xorshift32 { uint32_t state{kDefaultSeed}; ... };`
    - `static constexpr uint32_t kDefaultSeed = 0x9E3779B9u;`
    - `static constexpr Xorshift32 from_seed(uint32_t seed)`
    - `constexpr uint32_t next_u32()`
    - `constexpr uint32_t next_range(uint32_t bound)`
    - `constexpr Fixed32 next_fixed_01()`
    - `static_assert(std::has_unique_object_representations_v<Xorshift32>)`
  - In `sim/input.hpp` (`namespace edgecase::sim`):
    - `inline constexpr std::size_t kMaxPlayers = 6;`
    - `namespace InputButton` (`uint16_t`: `Jump`, `Attack`, `Special`, `Grab`, `Shield`, `Up`, `Down`, `Left`, `Right`, `Taunt`)
    - `struct PlayerInput { uint16_t buttons{0}; int8_t stick_x{0}; int8_t stick_y{0}; ... };`
    - `PlayerInput::has_button(uint16_t)`, `pressed(PlayerInput prev, uint16_t)`, `released(PlayerInput prev, uint16_t)`, `stick_x_fixed()`, `stick_y_fixed()`
    - `struct FrameInputs { std::array<PlayerInput, kMaxPlayers> players{}; };`
    - `static_assert(sizeof(PlayerInput) == 4 && std::has_unique_object_representations_v<PlayerInput>)`
    - `static_assert(sizeof(FrameInputs) == 24 && std::has_unique_object_representations_v<FrameInputs>)`

- [ ] **Step 1: Write failing tests for `Xorshift32` and `PlayerInput`/`FrameInputs` in `tests/test_foundation.cpp`**

```cpp
// Tests to add in tests/test_foundation.cpp:
// 1. test_rng_determinism_and_zero_guard:
//    - Xorshift32::from_seed(0) produces non-zero state (kDefaultSeed) and non-zero outputs
//    - Two instances seeded with 0x12345678u produce identical 1000-element streams
//    - next_range(0) == 0, next_range(1) == 0
//    - 10000 calls to next_range(7) all in [0, 6] and hit every bucket 0..6
//    - 1000 calls to next_fixed_01() all satisfy 0 <= v < Fixed32::one()
// 2. test_input_packing_edges_and_stick_symmetry:
//    - static_assert(sizeof(PlayerInput) == 4 && sizeof(FrameInputs) == 24)
//    - pressed / released detect rising and falling edges on Jump and Attack
//    - PlayerInput{0, 127, 0}.stick_x_fixed() == Fixed32::one()
//    - PlayerInput{0, -127, 0}.stick_x_fixed() == -Fixed32::one()
//    - PlayerInput{0, -128, -128}.stick_x_fixed() == -Fixed32::one()          // Review Focus #3
//    - PlayerInput{0, -128, -128}.stick_y_fixed() == -Fixed32::one()          // Review Focus #3
```

- [ ] **Step 2: Build to confirm tests fail (missing headers `sim/rng.hpp`, `sim/input.hpp`)**

  Run: `cmake --build build --config Debug`
  Expected: FAIL with cannot open include file `sim/rng.hpp` / `sim/input.hpp`.

- [ ] **Step 3: Implement `sim/rng.hpp` and `sim/input.hpp`**

  - In `sim/rng.hpp`: implement Marsaglia xorshift32; if `state == 0` in `next_u32()`, reset to `kDefaultSeed`; implement unbiased `next_range(bound)` via rejection threshold `uint32_t threshold = (0u - bound) % bound; while (r < threshold) r = next_u32(); return r % bound;`.
  - In `sim/input.hpp`: implement `stick_axis_to_fixed(int8_t v)` clamping `v == -128 ? -127 : v` and returning `Fixed32::from_ratio(clamped, 127)`.

- [ ] **Step 4: Build and run CTest to confirm Task 3 tests pass**

  Run: `cmake --build build --config Debug; ctest --test-dir build -C Debug --output-on-failure`
  Expected: Build succeeds with 0 warnings; all Task 1–3 tests pass.

- [ ] **Step 5: Commit Task 3**

  Run: `git add sim/rng.hpp sim/input.hpp tests/test_foundation.cpp; git commit -m "feat(sim): add Xorshift32 PRNG and compact 6-player InputFrame"`

---

### Task 4: 19-Bone 3D Humanoid Skeleton FK and Character Registry

**Files:**
- Create: `sim/skeleton.hpp`
- Create: `sim/character.hpp`
- Modify: `tests/test_foundation.cpp`

**Interfaces:**
- Consumes: `Fixed32`, `Angle16`, `Vec3`, `Mat3x3` from Tasks 1–2 (`sim/fixed.hpp`)
- Produces:
  - In `sim/skeleton.hpp` (`namespace edgecase::sim`):
    - `enum class BoneId : uint8_t { Root = 0, Pelvis, Spine, Chest, Neck, Head, ShoulderL, ElbowL, HandL, ShoulderR, ElbowR, HandR, HipL, KneeL, FootL, HipR, KneeR, FootR, Extra, Count };`
    - `inline constexpr std::size_t kBoneCount = static_cast<std::size_t>(BoneId::Count);` (`19`)
    - `inline constexpr std::array<int8_t, kBoneCount> kBoneParents`
    - `struct BoneLocalPose { Vec3 offset{}; Angle16 rx{0}; Angle16 ry{0}; Angle16 rz{0}; };`
    - `struct SkeletonLocalPose { std::array<BoneLocalPose, kBoneCount> bones{}; };`
    - `struct BoneWorldTransform { Vec3 pos{}; Mat3x3 rot{Mat3x3::identity()}; };`
    - `struct SkeletonWorldPose { std::array<BoneWorldTransform, kBoneCount> bones{}; };`
    - `SkeletonWorldPose evaluate_skeleton(Vec3 root_world_pos, int8_t facing, const std::array<Vec3, kBoneCount>& rest_offsets, const SkeletonLocalPose& local_pose)`
    - `Vec3 bone_world_point(const SkeletonWorldPose& pose, BoneId bone, Vec3 local_offset)`
  - In `sim/character.hpp` (`namespace edgecase::sim`):
    - `enum class CharacterId : uint8_t { Base = 0, Count = 1 };`
    - `struct CharacterDef` (Smash 64 physics fields + ECB/ledge fields + `std::array<Vec3, kBoneCount> rest_offsets`)
    - `const CharacterDef& get_character_def(CharacterId id)`

- [ ] **Step 1: Write failing tests for 19-bone skeleton FK and `CharacterDef` registry in `tests/test_foundation.cpp`**

```cpp
// Tests to add in tests/test_foundation.cpp:
// 1. test_skeleton_topology_and_bind_pose:
//    - kBoneCount == 19, kBoneParents[0] == -1, and for all i in 1..18: 0 <= kBoneParents[i] < i
//    - Evaluate Base character rest pose at origin facing +1 with identity local pose:
//      Head.pos.y > Chest.pos.y > Pelvis.pos.y > FootL.pos.y, Head.pos.y near 1.75 (within 0.2)
//      FootL.pos.y near 0 (within 0.1), HandL.pos.z == -HandR.pos.z (left/right symmetric along Z or X)
// 2. test_skeleton_facing_and_limb_rotation:
//    - Rotate ShoulderR by +90 deg around Z; verify HandR moves upward relative to ShoulderR
//    - Compare facing +1 vs facing -1 for a forward-extended HandR (non-zero +X offset):
//      HandR.pos.x flips sign exactly, HandR.pos.y stays equal, det(HandR.rot) near +1.0 for both facings
//    - bone_world_point(pose, BoneId::HandR, {0.2, 0, 0}) transforms local offset into world space
//    - Invalid BoneId (static_cast<BoneId>(255)) falls back safely to Root without OOB // Review Focus #4
// 3. test_character_registry_and_bounds:
//    - get_character_def(CharacterId::Base) has positive weight_factor, gravity, jump velocities, max_jumps == 2
//    - get_character_def(static_cast<CharacterId>(99)) safely returns Base character def  // Review Focus #4
```

- [ ] **Step 2: Build to confirm tests fail (missing `sim/skeleton.hpp`, `sim/character.hpp`)**

  Run: `cmake --build build --config Debug`
  Expected: FAIL with cannot open include file `sim/skeleton.hpp` / `sim/character.hpp`.

- [ ] **Step 3: Implement `sim/skeleton.hpp` and `sim/character.hpp`**

  - In `sim/skeleton.hpp`: define the 19-bone hierarchy in exact topological order matching Section 5.5 of the spec. In `evaluate_skeleton`, set root rotation to `Mat3x3::from_euler_xyz(0, facing < 0 ? kAngle180 : 0, 0)` composed with `local_pose.bones[0]`, and loop `i = 1..18`: `world.pos = parent.pos + parent.rot.transform_vec(rest_offsets[i] + local.offset)` and `world.rot = parent.rot * Mat3x3::from_euler_xyz(local.rx, local.ry, local.rz)`. In `bone_world_point`, clamp/fallback invalid `BoneId` to `BoneId::Root`.
  - In `sim/character.hpp`: define `CharacterDef` with Smash-64-calibrated fixed-point values for `CharacterId::Base` (using `Fixed32::from_ratio`, zero float literals) and symmetric humanoid `rest_offsets` (~1.75–1.80 units tall; character stands facing `+X` with left/right limbs symmetrically offset along `±Z` so facing `180°` Y-yaw swaps forward direction cleanly).

- [ ] **Step 4: Build and run CTest to confirm Task 4 tests pass**

  Run: `cmake --build build --config Debug; ctest --test-dir build -C Debug --output-on-failure`
  Expected: Build succeeds with 0 warnings; all Task 1–4 tests pass.

- [ ] **Step 5: Commit Task 4**

  Run: `git add sim/skeleton.hpp sim/character.hpp tests/test_foundation.cpp; git commit -m "feat(sim): add 19-bone fixed-point 3D skeleton FK and CharacterDef registry"`

---

### Task 5: Flat POD `GameState`, `FNV-1a` Checksumming, and Simulation Entry Points

**Files:**
- Create: `sim/state.hpp`
- Create: `sim/sim.hpp`
- Modify: `sim/sim.cpp`
- Modify: `tests/test_foundation.cpp`

**Interfaces:**
- Consumes: `Fixed32`, `Vec2` (`sim/fixed.hpp`), `Xorshift32` (`sim/rng.hpp`), `PlayerInput`, `FrameInputs`, `kMaxPlayers` (`sim/input.hpp`), `CharacterId`, `get_character_def` (`sim/character.hpp`)
- Produces:
  - In `sim/state.hpp` (`namespace edgecase::sim`):
    - `inline constexpr uint32_t kTickRateHz = 60;`
    - `inline constexpr std::size_t kMaxProjectiles = 16;`
    - `inline constexpr std::size_t kMaxLedges = 2;`
    - `enum class ActionState : uint8_t { Inactive = 0, Idle, Run, Jump, Fall, Attack, Hitlag, Hitstun, LedgeHang, Respawn, LedgeClimb, LedgeAttack, LedgeRoll, LedgeDrop };`
    - `struct FighterState`, `struct ProjectileState`, `struct StageState`, `struct GameState` — each explicitly zero-padded with `static_assert(std::is_trivially_copyable_v<T> && std::is_standard_layout_v<T> && std::has_unique_object_representations_v<T>)`
    - `uint64_t checksum_state(const GameState& state)` (64-bit `FNV-1a`: offset `14695981039346656037ULL`, prime `1099511628211ULL`)
  - In `sim/sim.hpp` & `sim/sim.cpp` (`namespace edgecase::sim`):
    - `GameState init_game_state(uint32_t seed, uint8_t player_count, const std::array<CharacterId, kMaxPlayers>& roster, uint8_t starting_stocks = 4);`
    - `void step_frame(GameState& state, const FrameInputs& inputs);`
    - `uint64_t checksum(const GameState& state);`

- [ ] **Step 1: Write failing tests for `GameState` POD/padding proofs, `FNV-1a` sensitivity, `init_game_state`, and `step_frame` in `tests/test_foundation.cpp`**

```cpp
// Tests to add in tests/test_foundation.cpp:
// 1. test_gamestate_pod_and_poisoned_memory_checksum:
//    - static_assert(std::is_trivially_copyable_v<GameState>)
//    - static_assert(std::is_standard_layout_v<GameState>)
//    - static_assert(std::has_unique_object_representations_v<GameState>)
//    - Construct GameState via placement-new into alignas(GameState) uint8_t buf[sizeof(GameState)] filled with 0xAA,
//      assign init_game_state(...), and verify checksum matches a fresh zero-initialized GameState (Review Focus #5)
//    - std::memcpy round-trip into another GameState produces identical checksum
// 2. test_gamestate_checksum_single_byte_sensitivity:
//    - Flip every byte offset i in [0, sizeof(GameState)) by ^= 0x01 on a copy;
//      verify checksum(mutated) != checksum(base) for every single byte offset!
// 3. test_init_and_step_frame_determinism:
//    - init_game_state with player_count = 0 clamps to 1; player_count = 12 clamps to 6 (Review Focus #5)
//    - Run two independent 6-player GameState instances for 1000 frames with identical synthetic inputs:
//      checksum(a) == checksum(b) on every single frame, frame == 1000, active fighters track state_frame & prev_input
//    - Diverge 1 button bit on player 5 at frame 500 -> checksums immediately diverge on frame 500
```

- [ ] **Step 2: Build to confirm tests fail (missing `sim/state.hpp`, `sim/sim.hpp`)**

  Run: `cmake --build build --config Debug`
  Expected: FAIL with cannot open include file `sim/state.hpp` / `sim/sim.hpp`.

- [ ] **Step 3: Implement `sim/state.hpp`, `sim/sim.hpp`, and `sim/sim.cpp`**

  - Carefully align all structs in `sim/state.hpp` largest-alignment-first with explicit zero-initialized `_pad` bytes so `static_assert(std::has_unique_object_representations_v<...>)` passes on `FighterState`, `ProjectileState`, `StageState`, and `GameState`.
  - In `sim/sim.cpp`:
    - `init_game_state`: value-initialize `GameState state{}` (zeros every field and `_pad`), clamp `player_count` to `[1, kMaxPlayers]`, set `rng = Xorshift32::from_seed(seed)`, set `stage.ledge_occupant` to `{-1, -1}`, and configure active fighters with symmetric horizontal spawn positions centered around `0`, `ActionState::Idle`, `facing` toward center (`+1` for `pos.x <= 0`, `-1` for `pos.x > 0`), `stocks = starting_stocks`, `jumps_remaining = def.max_jumps`, `grounded = 1`, `active = 1`.
    - `step_frame`: increment `state.frame`, increment `state.stage.stage_timer`, and for each active fighter increment `state_frame` (saturating `uint16_t`) and latch `prev_input = inputs.players[i]`.
    - `checksum`: return `checksum_state(state)`.

- [ ] **Step 4: Build, run CTest, and verify zero-float / zero-`<cmath>` hygiene in `sim/`**

  Run:
  ```powershell
  cmake --build build --config Debug
  ctest --test-dir build -C Debug --output-on-failure
  Select-String -Path sim\* -Pattern '\b(float|double|cmath|math\.h|windows\.h|SDL|imgui|iostream|random|vector|unordered_map)\b'
  ```
  Expected: Build succeeds with 0 warnings; all tests pass via CTest; `Select-String` returns zero matches in `sim/` (except comments if any — avoid even accidental matches in code).

- [ ] **Step 5: Build Release configuration and run CTest on Release too**

  Run:
  ```powershell
  cmake --build build --config Release
  ctest --test-dir build -C Release --output-on-failure
  ```
  Expected: Release build succeeds with 0 warnings and all tests pass.

- [ ] **Step 6: Commit Task 5**

  Run: `git add sim/state.hpp sim/sim.hpp sim/sim.cpp tests/test_foundation.cpp; git commit -m "feat(sim): add padding-free POD GameState, FNV-1a checksum, and sim entry points"`

---

## Self-Review Checklist (Completed)

1. **Spec coverage:** Every requirement in Sections 5.1–5.8 and Section 6 of the design spec maps to Tasks 1–5 (CMake/Git, `Fixed32`, `Angle16`/LUTs/`Vec2`/`Vec3`/`Mat3x3`, `Xorshift32`, `PlayerInput`/`FrameInputs`, 19-bone `skeleton.hpp`, `character.hpp` with `CharacterId::Base`, padding-free `state.hpp` + `FNV-1a`, `sim.hpp`/`sim.cpp`, and zero-float/zero-dep verification).
2. **Step scan:** Every task has concrete test assertions, exact interfaces, build/CTest verification commands, and clean commits.
3. **Type consistency:** `Fixed32`, `Angle16`, `Vec2`, `Vec3`, `Mat3x3`, `Xorshift32`, `PlayerInput`, `FrameInputs`, `BoneId`, `SkeletonLocalPose`, `SkeletonWorldPose`, `CharacterId`, `CharacterDef`, `ActionState`, `FighterState`, `ProjectileState`, `StageState`, `GameState` match identically across all 5 tasks.
4. **Review Focus:** All 5 edge-case failure modes are listed and pinned by explicit assertions in their owning tasks.
5. **Proportion:** Concise signatures and exact test expectations without transcribing implementation bodies.

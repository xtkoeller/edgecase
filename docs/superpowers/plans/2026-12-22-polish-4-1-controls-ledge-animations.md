# Edgecase Polish Pass 4.1 — Controls, Ledge-Grab Fix & Expressive Full-Body Animations Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Update default gamepad controls (`L1`/`R1` Grab, `L2`/`R2` Shield), fix ledge-grab recovery dead-zones (rising Up-B, Side-B, helpless fall, generous front/rear sweetspots), and overhaul default & archetype animations with pelvis-driven pivots, non-linear Bezier easing curves, and per-slot offset idle breathing.

**Architecture:** All changes remain 100% deterministic fixed-point Q16.16 inside `sim/` (`sim/input_map.hpp`, `sim/character.hpp`, `sim/physics.cpp`, `sim/anim.hpp`, `sim/combat.cpp`), paired with matching `idle_phase_offset` propagation in `app/renderer.{hpp,cpp}` so hurtboxes, Animation Studio, and rendered poses stay bit-exact unified without changing `sizeof(FighterState) == 68`.

**Tech Stack:** C++20, Fixed-Point Q16.16 `sim/`, OpenGL 3.3 Core + SDL3 `app/`, CMake/CTest.

**Spec:** [2026-12-22-polish-4-1-controls-ledge-animations-design.md](file:///d:/EDGECASE/docs/superpowers/specs/2026-12-22-polish-4-1-controls-ledge-animations-design.md)

## Global Constraints

- `sim/` MUST remain 100% fixed-point deterministic (`HYGIENE_CLEAN`: zero `float`, `double`, `rand`, `chrono`, `SDL_`, `gl*`, `ImGui`, sockets).
- `sizeof(sim::FighterState) == 68` and all `static_assert` layout invariants in `sim/state.hpp` MUST remain untouched.
- Zero new third-party dependencies.
- All 4 CMake configurations (`Debug Studio`, `Release Studio`, `Release STUDIO=OFF`, `Release APP=OFF`) MUST compile with **0 warnings** under MSVC `/W4 /permissive- /utf-8` (and GCC/Clang `-Wall -Wextra -Wpedantic`).
- `8/8` CTest (including 10,000-frame 6P rollback soak with `desyncs=0`) MUST pass, and `--smoke-test-frames 60` MUST produce the exact same deterministic checksum (`rollbacks=2`, `desyncs=0`, `gl_err=0`) across Debug Studio, Release Studio, and Release Player Client.

## Review Focus

1. **Symmetric gamepad defaults without breaking existing keyboard/rebind contracts:** `L1` (`LeftShoulder`) and `R1` (`RightShoulder`) MUST both produce `InputButton::Grab`, `L2` (`LeftTrigger`) and `R2` (`RightTrigger`) MUST both produce `InputButton::Shield`, and `tests/test_combat_and_physics.cpp`'s deterministic 4P stress test MUST remain valid (pinned in Task 1).
2. **Offstage recovery vs on-stage anti-magnet ledge safety:** Rising `UpSpecial`, `SideSpecial`, helpless `Fall`, and rear-facing offstage recoveries MUST snap cleanly to the ledge and turn inward, while holding Down (`sy <= -0.50`), occupied ledges (edgehogging), and jumping *outward* from on-stage MUST NOT snap onto the ledge (pinned in Task 1).
3. **Pelvis-driven pivots, non-linear easing & split clips without NaN/extreme-angle bone inversion:** Every upgraded base move (`Jab`, `ForwardTilt`, `DownTilt`, `DashAttack`, `NeutralSpecial`, `Grab`, `LedgeAttack`, `ForwardThrow`, `BackThrow`, `UpThrow`, `DownThrow`, `Hitlag`, `Hitstun`, `Grabbed`, `LedgeHang`) MUST keep valid keyframe ordering (`frame` monotonic, `key_count <= kMaxKeysPerKeyframe`), non-linear `EaseCurve` handles in `[0, 1]`, and authentic pelvis/spine opening pivots (pinned in Task 2).
4. **Archetype animation variety & non-synced idle breathing:** All 5 `AnimStyle`s (`Balanced`, `Rushdown`, `Spacie`, `Floaty`, `Heavy`) MUST produce visibly distinct Idle stances and tailored key moves, and slots `0..5` in `ActionState::Idle` MUST sample distinct breathing phases at the same sim frame while keeping `sim/combat.cpp` hurtboxes and `app/renderer.cpp` poses identically offset (pinned in Task 3).
5. **Cross-config determinism & rollback soak parity:** After updating `sim/`, all 8 CTest suites (including 10,000-frame 6P rollback soak) and all 4 CMake configs + 3 GPU smoke runs MUST match bit-for-bit with 0 warnings and `HYGIENE_CLEAN` (pinned in Task 4).
6. **Zero third-party brand / IP leaks across UI, code, tests, scripts & user docs:** Zero hits for `blizzard`, `nintendo`, `smash`, `battle.net`, `battlenet`, `bnet`, `melee` (game reference), or third-party character/stage/move names across `sim/`, `net/`, `app/`, `server/`, `tests/`, `CMakeLists.txt`, `deploy/`, `packaging/`, `.github/`, and `docs/*.md` (excluding historical `docs/superpowers/` archive), while preserving exact behavior and JSON round-trips (pinned in Task 4).

---

### Task 1: Symmetric Gamepad Defaults (`L1`/`R1` Grab, `L2`/`R2` Shield) & Forgiving Ledge-Grab Recovery (`sim/`)

**Files:**
- Modify: `sim/input_map.hpp`, `sim/character.hpp`, `sim/physics.cpp`
- Test: `tests/test_input_map.cpp`, `tests/test_combat_and_physics.cpp`

**Interfaces:**
- Consumes: `sim::GamepadButton`, `sim::CharacterDef::ledge_grab_*`, `sim::ActionState`, `sim::MoveId`
- Produces:
  - Updated `sim::default_gamepad_binding()` (`grab_mask = LeftShoulder | RightShoulder`, `shield_mask = LeftTrigger | RightTrigger`)
  - Updated `make_base_character_def()` (`ledge_grab_half_w = 0.68`, `ledge_grab_half_h = 0.70`)
  - Upgraded `try_grab_ledge(...)` in `sim/physics.cpp` (rising `UpSpecial`/`Jump`, `SideSpecial`, helpless `Fall`, rear-side offstage sweetspot, on-stage anti-magnet guard, hold-Down suppression)

- [ ] **Step 1: Write failing tests in `tests/test_input_map.cpp` & `tests/test_combat_and_physics.cpp`**

- In `tests/test_input_map.cpp` *(Review Focus #1)*: assert `LeftShoulder` AND `RightShoulder` both set `InputButton::Grab` (and NOT `Shield`), while `LeftTrigger` AND `RightTrigger` both set `InputButton::Shield` (and NOT `Grab`).
- In `tests/test_combat_and_physics.cpp` *(Review Focus #2)*: add `test_forgiving_ledge_grab_sweetspots_and_anti_magnet` verifying:
  1. Rear-facing offstage fighter falling near left ledge (`pos.x = -14.8, pos.y = -1.2, facing = -1`) snaps to `LedgeHang` and turns inward (`facing == +1`).
  2. Rising `UpSpecial` (`state_frame >= 3`, `vel.y > 0`) near the ledge sweetspots cleanly to `LedgeHang`.
  3. Helpless `Fall` (`helpless = 1`) near the ledge grabs cleanly and clears `helpless`.
  4. `SideSpecial` (`state_frame >= 4`, `vel.y <= 0.15`) near the ledge grabs cleanly.
  5. Holding Down (`stick_y = -127`) near the ledge does NOT grab.
  6. On-stage fighter jumping outward near the edge (`pos.x = -13.2` inside deck `floor_x_min = -14.0`, `vel.y = +0.45`, facing `-1`) does NOT snap backward onto the ledge.

- [ ] **Step 2: Build & run `input_map_tests` and `combat_and_physics_tests` to verify RED**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_input_map_tests edgecase_combat_and_physics_tests -- /m; ctest --test-dir d:\EDGECASE\build -C Debug -R "input_map_tests|combat_and_physics_tests" --output-on-failure`
Expected: FAIL on the new gamepad & ledge-grab assertions.

- [ ] **Step 3: Implement gamepad defaults and ledge-grab upgrade in `sim/input_map.hpp`, `sim/character.hpp`, and `sim/physics.cpp`**

- `sim/input_map.hpp`: Set `grab_mask = LeftShoulder | RightShoulder` and `shield_mask = LeftTrigger | RightTrigger` in `default_gamepad_binding()`. (Also update `tests/test_combat_and_physics.cpp:1059` if its stress input expects Shield via `RightTrigger` instead of `RightShoulder` — or keep testing Grab on `RightShoulder` cleanly.)
- `sim/character.hpp`: Update `make_base_character_def()` to `ledge_grab_half_w = F::from_ratio(68, 100)` and `ledge_grab_half_h = F::from_ratio(70, 100)`.
- `sim/physics.cpp`: Update `try_grab_ledge(...)` with the exact state/velocity rules, forward box check, and offstage-only rear sweetspot check (`pos.x <= ledge.grab_pos.x + 0.35` for left ledge, `pos.x >= ledge.grab_pos.x - 0.35` for right ledge).

- [ ] **Step 4: Build & run `input_map_tests` + `combat_and_physics_tests` to verify GREEN**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_input_map_tests edgecase_combat_and_physics_tests -- /m; if ($LASTEXITCODE -eq 0) { ctest --test-dir d:\EDGECASE\build -C Debug -R "input_map_tests|combat_and_physics_tests" --output-on-failure }`
Expected: PASS, 0 warnings.

- [ ] **Step 5: Commit**

```powershell
git add sim/input_map.hpp sim/character.hpp sim/physics.cpp tests/test_input_map.cpp tests/test_combat_and_physics.cpp
git commit -m "feat(sim): map L1/R1 to Grab, L2/R2 to Shield, and make ledge-grabbing forgiving and responsive"
```

---

### Task 2: Expressive Full-Body Base Animations with Pelvis Pivots & Bezier Easing Curves (`sim/anim.hpp`)

**Files:**
- Modify: `sim/anim.hpp`
- Test: `tests/test_rules_and_di.cpp`

**Interfaces:**
- Consumes: `sim::AnimClip`, `sim::AnimKeyframe`, `sim::EaseCurve`, `sim::BoneId`, `sim::MoveId`, `sim::ActionState`
- Produces:
  - Named `constexpr EaseCurve` presets (`kEaseAnticipate`, `kEaseSnapOut`, `kEaseSmooth`, `kEaseBreath`) inside `sim/anim.hpp`
  - Overhauled base clips with pelvis `ry` pivots, counter-rotation, and non-linear easing for `Jab`, `ForwardTilt`, `DownTilt`, `DashAttack`, `NeutralSpecial`, separate `Grab` / `LedgeAttack` / `ForwardThrow`, upgraded `BackThrow` / `UpThrow` / `DownThrow`, expressive `Hitlag` / multi-frame `Hitstun` / squirming `Grabbed`, and subtly swaying `LedgeHang`

- [ ] **Step 1: Write failing animation quality tests in `tests/test_rules_and_di.cpp`**

Add `test_expressive_base_animations_pivots_easing_and_split_clips` asserting *(Review Focus #3)*:
1. Every built-in `MoveId` (`Jab..DownThrow`) and `ActionState` clip has monotonically non-decreasing keyframe `frame`s, `key_count <= kMaxKeysPerKeyframe`, and valid `EaseCurve` coordinates (`0 <= x1, x2 <= 1`).
2. `Jab`, `ForwardTilt`, `DownTilt`, and `ForwardThrow` each apply non-zero `Pelvis` Y-axis opening pivot (`ry != 0`) across their windup-to-strike keyframes AND use non-linear easing curves (`ease_out != EaseCurve::linear()`).
3. `Grab`, `LedgeAttack`, and `ForwardThrow` are three distinct clips (no longer identical copies).
4. `DashAttack` does not fold torso backward past `+20°` (replaces the goofy low head-dash with an athletic forward lunge).
5. `Hitstun` has `keyframe_count >= 3` (animated whiplash/reel instead of a 1-frame statue), and `LedgeHang` loops with `keyframe_count >= 3`.

- [ ] **Step 2: Build & run `rules_and_di_tests` to verify RED**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_rules_and_di_tests -- /m; ctest --test-dir d:\EDGECASE\build -C Debug -R rules_and_di_tests --output-on-failure`
Expected: FAIL (missing pelvis `ry`, linear easing, shared `Grab`/`ForwardThrow` clip, 1-frame `Hitstun`/`LedgeHang`).

- [ ] **Step 3: Overhaul base clips with Bezier easing curves and pelvis pivots in `sim/anim.hpp`**

Add `kEaseAnticipate`, `kEaseSnapOut`, `kEaseSmooth`, `kEaseBreath` and a concise `kf(frame, ease, {...})` builder in `sim/anim.hpp`, then upgrade `Jab`, `ForwardTilt`, `DownTilt`, `DashAttack`, `NeutralSpecial`, `Grab`, `LedgeAttack`, `ForwardThrow`, `BackThrow`, `UpThrow`, `DownThrow`, `Hitlag`, `Hitstun`, `Grabbed`, and `LedgeHang` with full-body pelvis pivots (`ry`), spine/chest counter-twist, head focus stabilization, and motion curves.

- [ ] **Step 4: Build & run `rules_and_di_tests` + `combat_and_physics_tests` to verify GREEN**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_rules_and_di_tests edgecase_combat_and_physics_tests -- /m; if ($LASTEXITCODE -eq 0) { ctest --test-dir d:\EDGECASE\build -C Debug -R "rules_and_di_tests|combat_and_physics_tests" --output-on-failure }`
Expected: PASS, 0 warnings.

- [ ] **Step 5: Commit**

```powershell
git add sim/anim.hpp tests/test_rules_and_di.cpp
git commit -m "feat(anim): overhaul base combat, throw, hitstun, and ledge clips with pelvis pivots and Bezier easing"
```

---

### Task 3: Per-Archetype Tailored Animations, Offset Idle Breathing & Full 4-Config Determinism Gate

**Files:**
- Modify: `sim/anim.hpp`, `sim/combat.cpp`, `app/renderer.hpp`, `app/renderer.cpp`
- Test: `tests/test_rules_and_di.cpp`, `tests/test_app_helpers.cpp`

**Interfaces:**
- Consumes: Task 2 Bezier presets & base clips in `sim/anim.hpp`
- Produces:
  - `inline constexpr uint16_t kIdleSlotPhaseStep = 17u;` in `sim/anim.hpp`
  - `sim::sample_fighter_pose(const FighterState& fighter, const SimRules& rules, uint16_t idle_phase_offset = 0u)`
  - `app::interpolate_fighter_pose(const sim::FighterState& prev, const sim::FighterState& curr, const sim::SimRules& rules, float alpha, uint16_t idle_phase_offset = 0u)`
  - Distinct per-`AnimStyle` Idle stances and tailored key move clips (`Jab`, `ForwardTilt`, `DownTilt`, `DashAttack`, `NeutralSpecial`, `ForwardThrow`) across all 5 archetypes (`Balanced`, `Rushdown`, `Spacie`, `Floaty`, `Heavy`)

- [ ] **Step 1: Write failing tests in `tests/test_rules_and_di.cpp` & `tests/test_app_helpers.cpp`**

- In `tests/test_rules_and_di.cpp` *(Review Focus #4)*: add `test_archetype_animation_styles_and_idle_phase_offset` verifying:
  1. All 5 `AnimStyle`s (`Balanced`, `Rushdown`, `Spacie`, `Floaty`, `Heavy`) produce pairwise-distinct `Idle` clips AND distinct tailored move poses across `Jab`, `ForwardTilt`, `DashAttack`, and `NeutralSpecial`.
  2. Two identical fighters in `ActionState::Idle` at `state_frame == 0` sampled with `idle_phase_offset = 0` vs `idle_phase_offset = kIdleSlotPhaseStep` (17) produce measurably different bone poses (confirming fighters are not breathing in lockstep!), while `idle_phase_offset` has zero effect during non-Idle attack states.
- In `tests/test_app_helpers.cpp`: extend pose-interpolation test to verify `interpolate_fighter_pose(..., idle_phase_offset)` matches `sample_fighter_pose(..., idle_phase_offset)` for slots `0` and `1` in `Idle`.

- [ ] **Step 2: Build & run tests to verify RED**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_rules_and_di_tests edgecase_app_helpers_tests -- /m`
Expected: FAIL (`kIdleSlotPhaseStep` / 3-arg `sample_fighter_pose` / 5-arg `interpolate_fighter_pose` not defined).

- [ ] **Step 3: Implement archetype-tailored Idle & move overrides and synchronized idle phase offset**

- `sim/anim.hpp`:
  - Add tailored `Idle` stances for all 5 `AnimStyle`s (with `kEaseBreath` smooth breathing).
  - Add archetype-flavored overrides for `Rushdown` (Striker high-energy whip kicks / flaming lunge), `Spacie` (Blitz low martial-arts quick-draw blaster & rapid kicks), `Floaty` (Zephyr bouncy puffball swings / sweeping star-kicks), and `Heavy` (Titan hunched gorilla slams, thunderous shoulder tackle & heavy double-fisted swings).
  - Add `kIdleSlotPhaseStep = 17u` and optional `uint16_t idle_phase_offset = 0u` to `sample_fighter_pose(...)`, offsetting `state_frame` only when `fighter.action_state == ActionState::Idle` and `clip.loop != 0u`.
- `sim/combat.cpp`: Pass `static_cast<uint16_t>(i * kIdleSlotPhaseStep)` into `sample_fighter_pose(f, rules, ...)` for fighter slot `i`.
- `app/renderer.hpp/.cpp`: Add optional `uint16_t idle_phase_offset = 0u` to `interpolate_fighter_pose(...)` and pass `static_cast<uint16_t>(i * sim::kIdleSlotPhaseStep)` in `TelemetryRenderer::render(...)` for slot `i`.

- [ ] **Step 4: Build & run `rules_and_di_tests`, `app_helpers_tests`, and `combat_and_physics_tests` to verify GREEN**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_rules_and_di_tests edgecase_app_helpers_tests edgecase_combat_and_physics_tests -- /m; if ($LASTEXITCODE -eq 0) { ctest --test-dir d:\EDGECASE\build -C Debug -R "rules_and_di_tests|app_helpers_tests|combat_and_physics_tests" --output-on-failure }`
Expected: PASS, 0 warnings.

- [ ] **Step 5: Commit**

```powershell
git add sim/anim.hpp sim/combat.cpp app/renderer.hpp app/renderer.cpp tests/test_rules_and_di.cpp tests/test_app_helpers.cpp
git commit -m "feat(anim): add per-archetype animation tailoring and per-slot offset idle breathing"
```

---

### Task 4: Original-IP / Zero-Brand Naming Sweep & Full 4-Config Verification Gate

**Files:**
- Modify: `sim/moves.hpp`, `sim/state.hpp`, `sim/rules.hpp`, `sim/character.hpp`, `sim/stage.hpp`, `sim/anim.hpp`, `sim/combat.hpp`, `sim/combat.cpp`, `sim/physics.cpp`, `sim/sim.cpp`, `app/camera.hpp`, `app/camera.cpp`, `app/anim_editor_ui.hpp`, `app/anim_editor_ui.cpp`, `app/content_io.cpp`, `app/debug_ui.hpp`, `app/debug_ui.cpp`, `app/dummy_driver.cpp`, `app/main.cpp`, `app/online_ui.cpp`, `app/renderer.hpp`, `app/renderer.cpp`, `app/session_controller.cpp`, `CMakeLists.txt`, `deploy/fly.toml`, `docs/hosting-server.md`, `docs/releasing-and-packaging.md`, `packaging/windows/package_win64.ps1`, `tests/test_app_helpers.cpp`, `tests/test_combat_and_physics.cpp`, `tests/test_foundation.cpp`, `tests/test_lab_logic.cpp`, `tests/test_online.cpp`, `tests/test_rules_and_di.cpp`

**Interfaces:**
- Consumes: Task 1–3 updates in `sim/` and `app/`
- Produces:
  - `app::ArenaCamera` (replacing `SmashCamera`)
  - `sim::MoveId::{ForwardStrong, UpStrong, DownStrong}` (replacing `ForwardSmash`, `UpSmash`, `DownSmash`; UI labels `"FStrong"`, `"UStrong"`, `"DStrong"`; JSON keys `"ForwardStrong"`, `"UpStrong"`, `"DownStrong"`)
  - `sim::compute_knockback(...)` (replacing `compute_smash64_knockback`)
  - `FighterState::{flick_tap_x, flick_tap_y}` (`sizeof(FighterState) == 68` preserved) and `PhysicsRules::{strong_stick_threshold, strong_tap_window}` (replacing `smash_*`)
  - Brand-clean UI labels (`"Play Online"`, `"Air Dodge Helpless"`, `"##EdgecaseOnlineModal"`), code comments, tests, CMake, packaging, deploy, and user docs

- [ ] **Step 1: Write failing test assertions in `tests/test_foundation.cpp` and `tests/test_app_helpers.cpp` for renamed original-IP APIs**

- In `tests/test_foundation.cpp` *(Review Focus #6)*: reference `sim::compute_knockback`, `sim::MoveId::ForwardStrong`, `sim::kStrongStickThreshold`, `sim::kStrongTapWindow`.
- In `tests/test_app_helpers.cpp`: reference `app::ArenaCamera` and `app::move_id_key_name(sim::MoveId::ForwardStrong) == "ForwardStrong"`, `UpStrong == "UpStrong"`, `DownStrong == "DownStrong"`.

- [ ] **Step 2: Verify RED build failure**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_foundation_tests edgecase_app_helpers_tests -- /m`
Expected: FAIL (renamed original-IP identifiers not yet defined).

- [ ] **Step 3: Perform complete original-IP rename & brand-term scrub across all UI, code, tests, scripts, and user docs**

Rename all identifiers, UI labels, JSON keys, comments, test strings, CMake strings, deploy/packaging strings, and user docs to clean Edgecase-original terminology; verify zero matches on the comprehensive brand/IP regex scan across all active repo files.

- [ ] **Step 4: Run brand-cleanliness scan + Full 4-Config Verification Gate + Determinism Soak + `sim/` Hygiene *(Review Focus #5 & #6)***

1. Regex brand scan across all code, UI, tests, CMake, deploy, packaging, `.github`, and user docs (`docs/*.md`): **0 matches**.
2. Debug Studio (`STUDIO=ON`): 0 warnings, `8/8` CTest PASS (including 10,000-frame 6P rollback soak), record deterministic `--smoke-test-frames 60` checksum (`rollbacks=2 desyncs=0 gl_err=0`).
3. Release Studio (`STUDIO=ON`): 0 warnings, `8/8` CTest PASS, identical GPU smoke checksum.
4. Release Player Client (`STUDIO=OFF`): 0 warnings, identical GPU smoke checksum.
5. Release Server-Only (`APP=OFF`): 0 warnings, `1/1 online_tests` PASS.
6. `sim/` hygiene scan: `HYGIENE_CLEAN` (zero `float`/`double`/OS/GL calls) and `sizeof(FighterState) == 68`.

- [ ] **Step 5: Commit**

```powershell
git add -A
git commit -m "refactor: scrub third-party brand names across UI, code, tests, scripts, and docs"
```

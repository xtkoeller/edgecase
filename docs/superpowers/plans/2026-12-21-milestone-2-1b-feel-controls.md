# Edgecase Milestone 2.1b (Movement Articulation, High-Refresh Interpolation & Rebindable Controls) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Upgrade 3D movement animations with articulated knees and elbows, add toggleable high-refresh-rate (120/144/240+ Hz) `app/`-side render interpolation with teleport snap guards, and add per-player interactive keyboard/gamepad control rebinding persisted via `nlohmann/json`.

**Architecture:** Expand `sim/anim.hpp` keyframe capacities and author articulated `Walk`/`Run`/`Idle`/`Jump`/`Fall` bone cycles inside deterministic fixed-point `sim/`; add pure CPU `prev -> curr` pose & projectile interpolation helpers in `app/renderer.hpp/.cpp` driven by `main.cpp`'s fixed-step remainder `alpha`; fetch header-only `nlohmann/json` (`v3.12.0`) inside `EDGECASE_BUILD_APP`, build `app/controls_config.hpp/.cpp` for per-slot JSON persistence, and wire live key/gamepad capture into `InputDriver` and `debug_ui.cpp`.

**Tech Stack:** C++20, CMake 3.20+, SDL3 (`release-3.2.30`), Dear ImGui (`v1.91.9b`), `nlohmann/json` (`v3.12.0`), OpenGL 3.3 Core, CTest.

**Spec:** [2026-12-21-milestone-2-1b-feel-controls-design.md](file:///d:/EDGECASE/docs/superpowers/specs/2026-12-21-milestone-2-1b-feel-controls-design.md)

## Global Constraints

- `sim/` MUST contain zero `float`, `double`, `<cmath>`, SDL, OpenGL, ImGui, JSON, OS headers, or heap allocations.
- `edgecase_sim` and `edgecase_net` MUST NOT link or include `nlohmann_json`.
- All Edgecase targets compile cleanly at `/W4 /permissive- /utf-8` (0 warnings in Edgecase sources).
- Existing Phase 1 + Milestone 2.1 CTest suites remain 100% green and Debug/Release smoke tests keep bit-exact matching checksums (`gl_err=0, desyncs=0`).
- `edgecase_controls.json` is listed in `.gitignore`.

## Review Focus

1. **Teleport & facing-flip interpolation artifacts:** Respawning (`Respawn`), snapping onto a ledge (`LedgeHang`), resetting match, or rolling back `> 2.5` units must snap cleanly instead of streaking fighters/projectiles across the screen; flipping `facing` (`+1 <-> -1`) must never produce a flattened zero-determinant rotation matrix mid-frame (pinned in Task 2).
2. **Paused / scrubbed ghosting:** When paused, stepping (`F3`/`F4`), scrubbing timeline, or resetting, `prev_render_state` must sync to `curr_state` (`alpha = 1.0f`) so paused fighters never display a stale interpolated pose (pinned in Task 2).
3. **Corrupt / partial `edgecase_controls.json` handling:** Malformed JSON, unknown keys, or out-of-range `deadzone` / `walk_stick_mag` / enum values must fall back safely to valid clamped defaults without throwing unhandled exceptions or crashing on startup (pinned in Task 3).
4. **Rebind capture input leakage & cancel safety:** While waiting for a key or gamepad button during rebinding, normal fighter inputs and `F1`–`F5` hotkeys must be suppressed cleanly, pressing `Escape` must cancel cleanly, and unplugging the controller being rebound must not hang capture mode (pinned in Task 3).
5. **Movement pose hurtbox & determinism preservation:** Adding knee/elbow bends and expanding `kMaxKeysPerKeyframe` to 19 must keep `sim/anim.hpp` 100% `constexpr` fixed-point and preserve all Phase 1 & M2.1 combat/rollback tests (pinned in Task 1).

---

### Task 1: Articulated Knees & Elbows in `sim/anim.hpp`

**Files:**
- Modify: `sim/anim.hpp`
- Test: `tests/test_rules_and_di.cpp`

**Interfaces:**
- Consumes: `sim/skeleton.hpp`, `sim/fixed.hpp`, `sim/state.hpp`
- Produces:
  - `inline constexpr std::size_t kMaxKeysPerKeyframe = 19;`
  - `inline constexpr std::size_t kMaxKeyframesPerClip = 6;`
  - Articulated `Walk`, `Run`, `Idle`, `Jump`, `Fall` clips posing `KneeL`, `KneeR`, `ElbowL`, `ElbowR`, `Pelvis`, `Spine`/`Chest`

- [ ] **Step 1: Add failing test `test_articulated_walk_run_knees_and_elbows` to `tests/test_rules_and_di.cpp`**

Assert on `sample_local_pose(CharacterId::Base, ActionState::Walk / Run, MoveId::None, frame)`:
- Across a `Walk` cycle (`frames 0..29`), `KneeL.rz` and `KneeR.rz` both reach bend magnitude `>= 25°` (`degrees_to_bam(25)`), and `ElbowL.rz`/`ElbowR.rz` both flex `>= 15°`.
- Across a `Run` cycle (`frames 0..19`), `KneeL.rz` and `KneeR.rz` both reach bend magnitude `>= 50°`, `ElbowL.rz`/`ElbowR.rz` both flex `>= 55°`, and `Pelvis.offset.y` oscillates (stride bounce).
- Opposite arm/leg phase: on the `Run` frame where `HipR.rz` is forward (`> 0`), `ShoulderL.rz` is forward (`> 0`) and `ShoulderR.rz` is back (`< 0`).

- [ ] **Step 2: Run build & `rules_and_di_tests` to verify RED**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_rules_and_di_tests; d:\EDGECASE\build\Debug\edgecase_rules_and_di_tests.exe`
Expected: FAIL (`KneeL/R` and `ElbowL/R` are currently `0`).

- [ ] **Step 3: Upgrade `sim/anim.hpp` capacities and movement clips**

- Set `kMaxKeysPerKeyframe = 19` and `kMaxKeyframesPerClip = 6`.
- Author 5-keyframe (4 distinct stride poses + loop closure) `Walk` cycle (`0, 8, 16, 24, 32`) with natural knee lift (`-42°`) & plant (`-10°`), relaxed bent elbows (`+28°..+45°`) swinging opposite the legs, and gentle `Pelvis.y` bounce (`0..-4 cm`).
- Author 5-keyframe `Run` cycle (`0, 5, 10, 15, 20`) with forward torso lean (`Spine rz = -20°`, slight `Chest ry = ±14°` twist), deep knee tuck (`-72°`) on swing leg + drive flex (`-22°`) on push leg, athletic bent elbows (`+70°..+92°`) pumping opposite legs, and lively `Pelvis.y` stride bounce (`-10..+4 cm`).
- Add subtle natural elbow (`+22°`) & knee (`-10°`) flex to `Idle`, tucked knees (`-75°`/`-35°`) & bent elbows (`+45°`) to `Jump`, and poised athletic bend to `Fall`.

- [ ] **Step 4: Build and run full Debug CTest suite + `sim/` hygiene scan**

Run:
`cmake --build d:\EDGECASE\build --config Debug -- /m; ctest --test-dir d:\EDGECASE\build -C Debug -E rollback_tests --output-on-failure`
`Select-String -Path d:\EDGECASE\sim\* -Pattern '\b(float|double|cmath|math\.h|windows\.h|SDL|imgui|GL|json|iostream|random|vector|unordered_map|chrono)\b'`
Expected: PASS, 0 compiler warnings, 0 forbidden tokens in `sim/`.

- [ ] **Step 5: Commit**

```powershell
git add sim/anim.hpp tests/test_rules_and_di.cpp
git commit -m "feat(sim): articulate knees and elbows across Walk, Run, Idle, Jump, and Fall clips"
```

---

### Task 2: High-Refresh Monitor Render Interpolation (`app/renderer`, `app/main`, `app/debug_ui`)

**Files:**
- Modify: `app/renderer.hpp`, `app/renderer.cpp`, `app/debug_ui.hpp`, `app/debug_ui.cpp`, `app/main.cpp`
- Test: `tests/test_app_helpers.cpp`

**Interfaces:**
- Consumes: `sim::GameState`, `sim::SimRules`, `sim::sample_fighter_pose` (Task 1)
- Produces:
  - `struct edgecase::app::RenderBoneTransform` (`Vec3f pos`, `std::array<float, 9> rot` row-major orthonormal float 3×3)
  - `struct edgecase::app::RenderSkeletonPose` (`Vec3f root_pos`, `std::array<RenderBoneTransform, sim::kBoneCount> bones`, `bool snapped`)
  - `RenderSkeletonPose interpolate_fighter_pose(const sim::FighterState& prev, const sim::FighterState& curr, const sim::SimRules& rules, float alpha) noexcept`
  - `Vec3f interpolate_projectile_pos(const sim::ProjectileState& prev, const sim::ProjectileState& curr, float alpha) noexcept`
  - `TelemetryRenderer::render(const sim::GameState& prev_state, const sim::GameState& curr_state, float interp_alpha, const sim::SimRules& rules, const SmashCamera& camera, int viewport_w, int viewport_h, const RenderOverlays& overlays, uint32_t render_tick)` (plus existing 7-arg forwarding overload)
  - `LabUiState::render_interpolation` (bool, default `true`)

- [ ] **Step 1: Add failing test `test_high_refresh_render_interpolation_and_snap_guards` to `tests/test_app_helpers.cpp`**

Assert:
1. Smooth fighter motion (`prev.pos.x = 0`, `curr.pos.x = 0.30`, same facing & active): at `alpha = 0.5f`, `snapped == false`, `root_pos.x` is within `0.001f` of `0.15f`, and every bone's `rot` matrix has orthonormal basis (`|det(rot) - 1.0f| < 0.01f`).
2. Endpoints: `alpha = 0.0f` matches `prev` pose; `alpha = 1.0f` matches `curr` pose.
3. Teleport snap guards *(Review Focus #1)*: Respawn transition, LedgeHang transition, or position jump `> 2.5` units sets `snapped == true` and returns exact `curr` pose (zero smearing across stage).
4. Facing flip (`prev.facing = 1`, `curr.facing = -1`): `root_pos` still interpolates cleanly, and `Head` `rot` matrix stays strictly orthonormal (`|det - 1.0f| < 0.01f`, never squashed to determinant `0`).
5. Projectile interpolation: smooth travel interpolates midpoint at `alpha = 0.5f`; newly spawned projectile (`prev.active == 0, curr.active == 1`) snaps to `curr.pos`.

- [ ] **Step 2: Run build to verify `edgecase_app_helpers_tests` fails RED**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_app_helpers_tests`
Expected: FAIL (missing `RenderSkeletonPose`, `interpolate_fighter_pose`, `interpolate_projectile_pos`).

- [ ] **Step 3: Implement render interpolation in `app/renderer.hpp/.cpp`, toggle in `app/debug_ui.hpp/.cpp`, and `prev_render_state` tracking in `app/main.cpp`**

- In `app/renderer.hpp/.cpp`:
  - Implement `interpolate_fighter_pose`: clamp `alpha` to `[0, 1]`; snap to `curr` (`snapped = true`) if `alpha >= 0.9999f || prev.active == 0u || curr.active == 0u || (curr.action_state == Respawn && prev.action_state != Respawn) || (curr.action_state == LedgeHang && prev.action_state != LedgeHang) || dist(prev.pos, curr.pos) > 2.5f`.
  - Otherwise evaluate `prev_pose` and `curr_pose` via `sim::sample_fighter_pose`, lerp `root_pos` and every `bone.pos` by `alpha`, and for `bone.rot`: if `prev.facing != curr.facing` snap `rot` to `curr_pose.rot` (avoiding 180° matrix collapse), else lerp basis vectors and Gram-Schmidt orthonormalize `(X, Y, Z = cross(X, Y))` so every `rot` stays exact `det = +1`!
  - Implement `interpolate_projectile_pos` (snap if `prev.active == 0u || prev.owner != curr.owner || prev.move_id != curr.move_id || dist > 2.5f`).
  - Update `TelemetryRenderer::render(prev_state, curr_state, interp_alpha, ...)` to draw fighters and projectiles using interpolated poses/positions (keeping hitlag micro-jitter visual only, and overlays anchored cleanly on `curr_state` when paused or `interp_alpha == 1.0f`!).
- In `app/debug_ui.hpp/.cpp`: add `bool render_interpolation{true};` to `LabUiState` and a `"Smooth Interp (120Hz+)"` checkbox next to `VSync`.
- In `app/main.cpp`: maintain `GameState prev_render_state = session.state();`. Before each `advance_live_tick`, set `prev_render_state = session.state();`. Whenever paused, scrubbed, stepped (`F3`/`F4`), or reset (`F5`/mode switch), sync `prev_render_state = session.state();` *(Review Focus #2)*. Compute `interp_alpha = (!session.is_paused() && ui.render_interpolation && smoke_test_frames == 0) ? clamp(sim_accum / kFixedDt, 0.0f, 1.0f) : 1.0f;` and pass `(prev_render_state, session.state(), interp_alpha, ...)` to `renderer.render(...)`.

- [ ] **Step 4: Build and run `app_helpers_tests` + Debug smoke test**

Run:
`cmake --build d:\EDGECASE\build --config Debug --target edgecase_app_helpers_tests edgecase_app -- /m`
`ctest --test-dir d:\EDGECASE\build -C Debug -R app_helpers_tests --output-on-failure`
`d:\EDGECASE\build\Debug\edgecase_app.exe --smoke-test-frames 60`
Expected: PASS, 0 compiler warnings, `gl_err=0, desyncs=0`.

- [ ] **Step 5: Commit**

```powershell
git add app/renderer.hpp app/renderer.cpp app/debug_ui.hpp app/debug_ui.cpp app/main.cpp tests/test_app_helpers.cpp
git commit -m "feat(app): add high-refresh render interpolation with teleport snap guards and toggle"
```

---

### Task 3: `nlohmann/json`, Per-Player Editable Control Profiles (`app/controls_config`), Interactive Rebind UI & Auto-Save

**Files:**
- Create: `app/controls_config.hpp`, `app/controls_config.cpp`
- Modify: `CMakeLists.txt`, `.gitignore`, `app/input_driver.hpp`, `app/input_driver.cpp`, `app/debug_ui.hpp`, `app/debug_ui.cpp`, `app/main.cpp`
- Test: `tests/test_app_helpers.cpp`

**Interfaces:**
- Consumes: `sim/input_map.hpp` (`KeyCode`, `KeyboardBinding`, `GamepadButton`, `GamepadBinding`, `gamepad_bit`)
- Produces:
  - `struct edgecase::app::PlayerControlProfile` (`sim::KeyboardBinding keyboard`, `sim::GamepadBinding gamepad`)
  - `struct edgecase::app::ControlsConfig` (`std::array<PlayerControlProfile, sim::kMaxPlayers> profiles`, `static ControlsConfig defaults() noexcept`)
  - `enum class edgecase::app::ControlAction : uint8_t { MoveLeft, MoveRight, MoveUp, MoveDown, WalkMod, Jump, Attack, Special, Shield, Grab, Taunt }`
  - `std::string serialize_controls_json(const ControlsConfig& cfg)`
  - `bool deserialize_controls_json(const std::string& json_text, ControlsConfig& out_cfg)`
  - `bool save_controls_file(const std::string& path, const ControlsConfig& cfg)`
  - `bool load_controls_file(const std::string& path, ControlsConfig& out_cfg)`
  - `const char* key_code_name(sim::KeyCode key) noexcept`
  - `const char* gamepad_button_name(sim::GamepadButton btn) noexcept`
  - `std::string gamepad_mask_label(uint16_t mask)`
  - `InputDriver` rebinding API: `controls()`, `set_controls(const ControlsConfig&)`, `begin_rebind_keyboard(std::size_t slot, ControlAction action)`, `begin_rebind_gamepad(std::size_t slot, ControlAction action, bool add_secondary)`, `cancel_rebind()`, `is_rebinding()`, `rebind_status_text()`, `consume_controls_dirty()`

- [ ] **Step 1: Add `nlohmann/json` (`v3.12.0`) to `CMakeLists.txt`, add `edgecase_controls.json` to `.gitignore`, and write failing tests in `tests/test_app_helpers.cpp`**

- In `CMakeLists.txt` inside `if(EDGECASE_BUILD_APP)`:
  - `set(JSON_BuildTests OFF CACHE BOOL "" FORCE)`
  - `FetchContent_Declare(nlohmann_json GIT_REPOSITORY https://github.com/nlohmann/json.git GIT_TAG v3.12.0 GIT_SHALLOW TRUE)`
  - `FetchContent_MakeAvailable(nlohmann_json)`
  - Add `app/controls_config.cpp` to `edgecase_app_core` and link `nlohmann_json::nlohmann_json` PUBLIC on `edgecase_app_core` (NEVER on `edgecase_sim` or `edgecase_net`!).
- Add `edgecase_controls.json` to `.gitignore`.
- Add failing tests to `tests/test_app_helpers.cpp`:
  1. `test_controls_config_json_roundtrip_and_corrupt_fallback` *(Review Focus #3)*: modify P1 keyboard (`jump = KeyCode::W`, `attack = KeyCode::Z`, `walk_stick_mag = 55`, `tap_jump = 1`) and P2 gamepad (`jump_mask = South`, `attack_mask = West`, `deadzone = 7000`, `invert_y = 1`, `dpad_as_stick = 0`, `tap_jump = 0`); round-trip via `serialize_controls_json` -> `deserialize_controls_json` and verify exact equality across all 6 slots; feed corrupt JSON `"{bad"` -> returns `false` and leaves valid defaults; feed partial/out-of-range JSON (`deadzone = 99999`, `walk_stick_mag = -5`, `jump = "NotAKey"`) -> returns `true` with safe clamped values and fallback valid keys.
  2. `test_controls_labels_and_gamepad_mask_formatting`: verify `key_code_name(KeyCode::Space)` / `gamepad_mask_label(gamepad_bit(North) | gamepad_bit(West))` return non-empty readable labels (`"Space"`, `"North + West"`, `"Unbound"` for `0`).

- [ ] **Step 2: Run CMake configure (fetches `nlohmann/json`) and verify RED**

Run: `cmake -S d:\EDGECASE -B d:\EDGECASE\build; cmake --build d:\EDGECASE\build --config Debug --target edgecase_app_helpers_tests`
Expected: `nlohmann_json` fetches cleanly; build fails on missing `app/controls_config.hpp/.cpp`.

- [ ] **Step 3: Implement `app/controls_config.hpp/.cpp`, wire `InputDriver` live capture & per-slot bindings, add **Controls & Rebinding** UI in `app/debug_ui.cpp`, and load/auto-save `edgecase_controls.json` in `app/main.cpp`**

- `app/controls_config.hpp/.cpp`: implement string tables for all `sim::KeyCode` and `sim::GamepadButton` values, clean JSON serialization/deserialization with safe clamping (`deadzone ∈ [0, 28000]`, `walk_stick_mag ∈ [10, 127]`, invalid names ignored gracefully), and file read/write (`std::ifstream`/`std::ofstream`).
- `app/input_driver.hpp/.cpp`:
  - Store `ControlsConfig controls_{ControlsConfig::defaults()}`. Use `controls_.profiles[i].keyboard` and `controls_.profiles[i].gamepad` inside `poll_frame_inputs()` (removing hardcoded `default_keyboard_*` / `default_gamepad_binding()` lookups; keeping `slot.tap_jump_enabled` synchronized with the active binding!).
  - Implement live rebind capture *(Review Focus #4)*:
    - Keyboard rebind: inside `handle_event(SDL_EVENT_KEY_DOWN)`, if `rebind_.active && !rebind_.is_gamepad`: `SDL_SCANCODE_ESCAPE` cancels; any mapped `SDL_Scancode -> sim::KeyCode` assigns that action, clears capture mode, sets `controls_dirty_ = true`!
    - Gamepad rebind: inside `poll_frame_inputs`, if `rebind_.active && rebind_.is_gamepad`: if target gamepad disconnects, cancel capture cleanly; `Escape` key cancels; wait for a fresh press (`!prev_rebind_mask & curr_mask`) on any face/shoulder/trigger/back button (excluding `Start` so Start stays menu/pause!) to replace (`!add_secondary`) or OR (`add_secondary`) into the target action mask, clear capture mode, and set `controls_dirty_ = true`!
    - While `is_rebinding()` is true, return neutral `FrameInputs{}` so binding keys/buttons never triggers attacks or menus.
- `app/debug_ui.cpp`:
  - Add collapsible **"Controls & Rebinding"** section: player slot selector (`P1..P6`), tabs/groups for **Keyboard** (each of 11 keys with `[Bind]` button showing current key name or `Press key... (Esc cancel)`, `Walk Stick Mag` slider, `KB Tap Jump` checkbox) and **Gamepad** (each of 6 actions with `[Set]` / `[+Alt]` / `[Clear]` buttons showing `gamepad_mask_label`, `Deadzone` slider, `Invert Y`, `D-Pad as Stick`, `GP Tap Jump` checkbox), plus `Reset Player to Defaults` and `Reset All Controls`.
  - Keep existing per-slot `TapJmp` quick checkbox synced with the selected profile.
- `app/main.cpp`:
  - Skip `F1`–`F5` hotkeys while `input.is_rebinding()` is true *(Review Focus #4)*.
  - On startup (when `smoke_test_frames == 0`), call `load_controls_file("edgecase_controls.json", loaded)` and apply to `input.set_controls(loaded)`.
  - Each frame (when `smoke_test_frames == 0`), if `input.consume_controls_dirty()`, call `save_controls_file("edgecase_controls.json", input.controls())`.

- [ ] **Step 4: Build Debug & Release, run ALL 7 CTest suites, GPU smoke tests, and `sim/` hygiene scan**

Run:
```powershell
cmake --build d:\EDGECASE\build --config Debug -- /m
ctest --test-dir d:\EDGECASE\build -C Debug --output-on-failure
d:\EDGECASE\build\Debug\edgecase_app.exe --smoke-test-frames 60
cmake --build d:\EDGECASE\build --config Release -- /m
ctest --test-dir d:\EDGECASE\build -C Release --output-on-failure
d:\EDGECASE\build\Release\edgecase_app.exe --smoke-test-frames 60
Select-String -Path d:\EDGECASE\sim\* -Pattern '\b(float|double|cmath|math\.h|windows\.h|SDL|imgui|GL|json|iostream|random|vector|unordered_map|chrono)\b'
```
Expected: 0 compiler warnings (Debug & Release), 7/7 suites PASS (Debug & Release), both smoke tests exit `0` with matching checksums and `gl_err=0, desyncs=0`, `HYGIENE_CLEAN`.

- [ ] **Step 5: Commit**

```powershell
git add CMakeLists.txt .gitignore app/controls_config.hpp app/controls_config.cpp app/input_driver.hpp app/input_driver.cpp app/debug_ui.hpp app/debug_ui.cpp app/main.cpp tests/test_app_helpers.cpp
git commit -m "feat(app): add nlohmann/json per-player rebindable controls with live capture and auto-save"
```

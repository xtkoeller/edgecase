# Pass 5.2 — Multi-Hue Stage Contrast, Impactful Combat/KO VFX, Camera Shake, Styled Projectiles, Off-Screen Indicators & Toggleable Controller Rumble Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Elevate in-arena figure-ground contrast, impact feel, off-screen clarity, projectile identity, and controller haptics with darker multi-hue stage palettes, damped camera shake, multi-beam KO explosions + starbursts + projectile trails, distinct 3D archetype projectiles, off-screen edge indicators, and tasteful per-player toggleable SDL3 controller rumble — strictly inside `app/`.

**Architecture:** All pure visual/math/event rules (`StageVisualTheme` luminance & multi-hue fields, `projectile_visual_style_for`, `ArenaCamera` trauma shake + `compute_combat_camera_shake`, `VfxSystem` KO/starburst/trail spawning, `compute_offscreen_indicator`, `ControlsConfig::rumble_enabled`, and `app/rumble.{hpp,cpp}`) live in `edgecase_app_core` and are pinned by headless TDD unit tests in `tests/test_app_helpers.cpp`. OpenGL 3.3 Core rendering, Dear ImGui foreground edge badges, and SDL3 `SDL_RumbleGamepad` dispatch live in `app/renderer.cpp`, `app/game_ui.cpp`, `app/input_driver.cpp`, `app/debug_ui.cpp`, and `app/main.cpp`.

**Tech Stack:** C++20, CMake, SDL3 (`release-3.2.30`), OpenGL 3.3 Core, Dear ImGui (`v1.91.9b`), `nlohmann/json` (`v3.12.0`).

**Spec:** `docs/superpowers/specs/2026-12-22-pass-5-2-stage-contrast-vfx-shake-projectiles-rumble-design.md`

## Global Constraints
- Strictly `app/`-only (plus `CMakeLists.txt`, `tests/test_app_helpers.cpp`, and `docs/superpowers/...`); `git diff main -- sim/ net/ server/` must remain completely empty (`SIM_NET_UNTOUCHED`).
- Zero new third-party dependencies.
- Zero project compiler warnings (`/W4 /permissive- /utf-8` on MSVC) across all 4 CMake configs: `Debug STUDIO=ON`, `Release STUDIO=ON`, `Release STUDIO=OFF`, `Release APP=OFF`.
- Automated GPU smoke test (`--smoke-test-frames 60`) must suppress camera shake, rumble, and off-screen indicators and remain bit-exact: `chk=0x982B3902D5DF46CE rollbacks=2 desyncs=0 gl_err=0`.
- Zero third-party brand terms anywhere in UI strings, code, comments, or tests (`APP_BRAND_CLEAN_ZERO_HITS`).
- Keep stack allocations small (< 32 KB per stack frame) and never leave a controller vibrating when Rumble is turned off, paused, in a menu, or shutting down.

## Review Focus
1. Non-finite (`NaN`/`Inf`), negative, or huge `dt` / trauma / direction vectors passed to `ArenaCamera::add_shake` and `ArenaCamera::update` must never corrupt `eye_`, `target_`, or `view_matrix()`, and `orbit_mode` / `manual_lock` must stay 100% immune to shake offset. -> Pinned in Task 2.
2. `compute_offscreen_indicator` given zero/tiny viewports (`disp_w <= 2 * margin` or `disp_h <= margin + bottom_safe_margin`), `NaN` projected coordinates, exact-center behind-camera projections (`proj_sx == cx && proj_sy == cy && !in_front`), or open right-side drawer (`right_safe_margin = 424.0f`) must stay finite, clamped, and have a valid unit direction vector. -> Pinned in Task 3.
3. Rollback frame rewinds (`curr.frame < prev.frame`), match resets (`curr.frame == 0`), stage switches, or `rumble_enabled == false` passed to `compute_combat_camera_shake` and `compute_rumble_pulses` must emit zero shake / zero rumble. -> Pinned in Tasks 2 & 4.
4. `compute_rumble_pulses` in `SessionMode::OnlineMatch` with out-of-range `local_online_slot >= sim::kMaxPlayers` or remote KOs/heavy hits must zero all remote slots safely without out-of-bounds access, and attacker confirmation must use actual `sim/combat.cpp` attacker state (`cf.hitlag_frames > pf.hitlag_frames && cf.action_state != ActionState::Hitlag`), never `ActionState::Hitlag` on attackers. -> Pinned in Task 4.
5. Legacy `edgecase_controls.json` files without `"rumble_enabled"` (or with wrong JSON type for `"rumble_enabled"`) must deserialize safely defaulting to `rumble_enabled == true` while preserving all bindings. -> Pinned in Task 4.

---

### Task 1: Multi-Hue Darker Atmospheric Stage Palettes & Distinct 3D Archetype Projectiles

**Files:**
- Modify: `app/renderer.hpp`
- Modify: `app/renderer.cpp`
- Test: `tests/test_app_helpers.cpp`

**Interfaces:**
- Consumes: `ui::relative_luminance` (`app/ui_theme_tokens.hpp`), `resolve_projectile_color_slot` (`app/game_ui_state.hpp`), `sim::StageId`, `sim::CharacterId`, `sim::AnimStyle`.
- Produces (`app/renderer.hpp`):
  - `StageVisualTheme` extended with `std::array<float, 3> under_base` and `std::array<float, 3> accent_micro`.
  - `enum class ProjectileVisualStyle : uint8_t { CyberCrystal = 0, PlasmaDart = 1, LaserLance = 2, SeismicCore = 3, VortexStar = 4 };`
  - `[[nodiscard]] ProjectileVisualStyle projectile_visual_style_for(sim::CharacterId cid, sim::AnimStyle anim_style) noexcept;`

- [ ] **Step 1: Write failing unit tests in `tests/test_app_helpers.cpp`**

Add 2 `EDGECASE_TEST` blocks:
1. `test_stage_themes_multi_hue_dark_value_contrast_against_players`:
   - For every `StageId` (`Arena`, `Dreamscape`, `FinalGrid`, `Spire`, `Custom1..4`):
     - `relative_luminance(deck_base) <= 0.055f` and `relative_luminance(plat_base) <= 0.085f`.
     - Every player color (`player_accent_color(0..5)`) has strictly higher relative luminance (`>= 0.16f`) than every stage's `deck_base` and `plat_base`.
     - Multi-hue separation: L1 color distance `under_base` vs `deck_base` `> 0.04f` and `accent_micro` vs `deck_rim` `> 0.35f`.
     - Backdrop elements for every built-in stage keep large-solid emissive `<= 0.35f` and `fog_weight >= 0.68f`.
2. `test_archetype_projectile_visual_styles`:
   - `Base -> CyberCrystal`, `Striker -> PlasmaDart`, `Blitz -> LaserLance`, `Titan -> SeismicCore`, `Zephyr -> VortexStar`.
   - `Custom1..4` and out-of-range `CharacterId(99)` dispatch cleanly from `AnimStyle` (`Balanced -> CyberCrystal`, `Rushdown -> PlasmaDart`, `Spacie -> LaserLance`, `Heavy -> SeismicCore`, `Floaty -> VortexStar`, out-of-range `AnimStyle(99) -> CyberCrystal`).

- [ ] **Step 2: Run build to verify RED**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_app_helpers_tests`
Expected: FAIL (`under_base` / `accent_micro` / `ProjectileVisualStyle` / `projectile_visual_style_for` not defined).

- [ ] **Step 3: Implement multi-hue darker stage themes, understructure/micro-accent rendering & 5 distinct 3D projectile silhouettes in `app/renderer.{hpp,cpp}`**

- Extend `StageVisualTheme` with `under_base` and `accent_micro` and rebalance `stage_visual_theme_for` for all 5 themes per Spec §4.1 (verify existing `test_fighter_silhouettes_and_stage_visual_themes` distance assertions still pass!).
- Update `compute_stage_backdrop_elements` and stage deck/platform rendering in `app/renderer.cpp` to use `theme.under_base` for underside structures/monoliths and sparing `theme.accent_micro` on distant motes/secondary rings/conduit nodes/corner deck markers, keeping backdrop emissives restrained (`<= 0.34f` on monoliths/rings).
- Implement `projectile_visual_style_for` and upgrade `app/renderer.cpp` Step 5 (Active Projectiles) to orient projectiles along velocity `atan2(vy, vx)` and render all 5 distinct 3D silhouettes (`CyberCrystal`, `PlasmaDart`, `LaserLance`, `SeismicCore`, `VortexStar`) using `player_accent_color(resolve_projectile_color_slot(...))` + bright white core!

- [ ] **Step 4: Build & run `app_helpers_tests` to verify GREEN**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_app_helpers_tests` then `ctest --test-dir d:\EDGECASE\build -C Debug -R app_helpers_tests --output-on-failure`
Expected: 0 warnings, all tests PASS (`44/44`).

- [ ] **Step 5: Commit Task 1**

`git add app/renderer.hpp app/renderer.cpp tests/test_app_helpers.cpp`
`git commit -m "feat(visuals): rebalance multi-hue dark stage contrast and add distinct 3D archetype projectiles"`

---

### Task 2: Damped Directional Camera Shake & Upgraded Multi-Beam KO / Starburst / Projectile Trail VFX

**Files:**
- Modify: `app/camera.hpp`
- Modify: `app/camera.cpp`
- Modify: `app/vfx.hpp`
- Modify: `app/vfx.cpp`
- Modify: `app/renderer.cpp`
- Test: `tests/test_app_helpers.cpp`

**Interfaces:**
- Consumes: `sim::GameState`, `sim::SimRules`, `resolve_projectile_color_slot` (`app/game_ui_state.hpp`).
- Produces:
  - `struct CameraShakeImpulse { float trauma{0.0f}; float dir_x{0.0f}; float dir_y{0.0f}; };` (`app/camera.hpp`)
  - `[[nodiscard]] CameraShakeImpulse compute_combat_camera_shake(const sim::GameState& prev, const sim::GameState& curr, const sim::SimRules& rules) noexcept;`
  - `ArenaCamera::add_shake(float trauma, float dir_x = 0.0f, float dir_y = 0.0f) noexcept`, `clear_shake() noexcept`, `shake_offset() const noexcept`.
  - `VfxSystem::kMaxParticles = 256` with multi-beam KO flare specs (`length=18.5f`, `width=3.1f`, `lifetime=0.56f`, twin KO rings, 20 ember streaks), 6-spike heavy-hit kinetic starbursts, and active projectile energy trails + muzzle ring.

- [ ] **Step 1: Write failing unit tests in `tests/test_app_helpers.cpp`**

Add 2 `EDGECASE_TEST` blocks:
1. `test_camera_shake_trauma_decay_suppression_and_combat_triggers`:
   - `ArenaCamera::add_shake(0.8f, 1.0f, 0.0f)` produces non-zero finite `shake_offset()` after `update(..., 0.016f)` and shifts `view_matrix()` relative to an unshaken camera.
   - `orbit_mode = true` or `manual_lock = true` keeps `view_matrix()` bit-identical to unshaken camera (immune to shake).
   - Non-finite / negative `trauma`, `dir`, or `dt` never produce NaNs; `clear_shake()` zeroes offset immediately; decaying over `0.6s` settles `shake_offset()` to `(0, 0, 0)`.
   - `compute_combat_camera_shake`: light hit (`dmg_delta = 5%`, `kb = 0.3`) returns `trauma == 0.0f`; heavy hit (`dmg_delta = 16%`, `kb = 1.1`) returns `trauma >= 0.55f` with direction aligned to `knockback_vel`; ShieldBreak returns `trauma >= 0.60f`; KO returns `trauma >= 0.85f`; frame rewind (`curr.frame < prev.frame`) or stage mismatch returns `trauma == 0.0f`.
2. `test_vfx_multi_beam_ko_heavy_starburst_and_projectile_trails`:
   - Active projectile spawn (`prev.active == 0 -> curr.active == 1`) spawns a muzzle flash ring + energy trail particle tinted with `player_accent_color(color_slots[owner])`; continuing flight emits trailing streak particles.
   - Heavy hit (`dmg_delta = 15%`) spawns `>= 14` particles (sparks + 6 starburst spikes) and `>= 2` shockwave rings.
   - KO spawns a KO flare with `length >= 18.0f`, `lifetime >= 0.50f`, `>= 2` staggered blast-zone rings, and `>= 20` directional particles.

- [ ] **Step 2: Run build to verify RED**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_app_helpers_tests`
Expected: FAIL (`add_shake` / `compute_combat_camera_shake` not found).

- [ ] **Step 3: Implement `ArenaCamera` shake, `VfxSystem` upgrades, and multi-beam KO explosion rendering in `app/renderer.cpp`**

- Implement `add_shake`, `clear_shake`, `shake_offset`, shake update/decay + `view_matrix()` lateral offset (skipped when `orbit_mode || manual_lock`), and `compute_combat_camera_shake` in `app/camera.{hpp,cpp}`.
- Raise `VfxSystem::kMaxParticles = 256` in `app/vfx.hpp` and upgrade `VfxSystem::on_state_step` in `app/vfx.cpp`:
  - KO: `VfxKoFlare{origin, dir, acc, 18.5f, 3.1f, 0.0f, 0.56f, true}`, twin staggered shockwave rings, 20 directional streak embers.
  - Heavy hit (`dmg_delta >= 11.0f || kb_mag >= 0.80f`): 6 evenly-spaced radial starburst needle streaks (`streak = true`, speed `11..15`, crisp white-gold / orange).
  - Active projectiles: muzzle flash ring on `prev.active == 0 -> curr.active == 1` + 1 trailing player-colored additive streak particle per tick (`resolve_projectile_color_slot`).
- Upgrade `app/renderer.cpp` Pass `6c` (KO Flare rendering) to emit primary beam + white-gold core + two flanking `±24°` angled cross-rays + radial 4-point diamond origin blast starburst!

- [ ] **Step 4: Build & run `app_helpers_tests` to verify GREEN**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_app_helpers_tests` then `ctest --test-dir d:\EDGECASE\build -C Debug -R app_helpers_tests --output-on-failure`
Expected: 0 warnings, all tests PASS (`46/46`).

- [ ] **Step 5: Commit Task 2**

`git add app/camera.hpp app/camera.cpp app/vfx.hpp app/vfx.cpp app/renderer.cpp tests/test_app_helpers.cpp`
`git commit -m "feat(vfx): add damped camera shake, multi-beam KO explosions, heavy starbursts, and projectile trails"`

---

### Task 3: Off-Screen Blast-Zone Edge Indicators

**Files:**
- Modify: `app/game_ui_state.hpp`
- Modify: `app/game_ui_state.cpp`
- Modify: `app/game_ui.hpp`
- Modify: `app/game_ui.cpp`
- Test: `tests/test_app_helpers.cpp`

**Interfaces:**
- Consumes: `ArenaCamera::world_to_screen` (`app/camera.hpp`), `player_accent_color` (`app/renderer.hpp`), `LabUiState` (`app/debug_ui.hpp`).
- Produces:
  - `struct OffscreenIndicator` & `compute_offscreen_indicator(uint8_t player_slot, uint8_t color_slot, float proj_sx, float proj_sy, bool in_front_of_camera, float damage_pct, float disp_w, float disp_h, float margin = 38.0f, float bottom_safe_margin = 140.0f, float right_safe_margin = 38.0f) noexcept` (`app/game_ui_state.{hpp,cpp}`).
  - `void draw_offscreen_indicators_overlay(const SessionController& session, const ArenaCamera& camera, const LabUiState& ui)` (`app/game_ui.{hpp,cpp}`).

- [ ] **Step 1: Write failing unit test in `tests/test_app_helpers.cpp`**

Add `EDGECASE_TEST(test_offscreen_indicator_clamping_hud_and_drawer_clearance)`:
- On-screen fighter `(640, 360)` on `1280x720` with `in_front == true` -> `visible == false`.
- Off-screen left `(-250, 360)` -> `visible == true`, `screen_x == 38.0f`, `dir_x < -0.95f`.
- Off-screen right `(1550, 360)` -> `screen_x == 1280.0f - 38.0f`; with `right_safe_margin = 424.0f` (open Lab drawer) -> `screen_x == 1280.0f - 424.0f` (`856.0f`)!
- Off-screen bottom `(640, 920)` -> `screen_y == 720.0f - 140.0f` (`580.0f`, cleanly above bottom Fighter HUD cards at `720 - 98 = 622px` + badge/chevron clearance!), `dir_y > 0.95f`.
- Off-screen top `(640, -180)` with `damage_pct = 118.0f` -> `screen_y == 38.0f`, `urgent == true`.
- Behind camera (`in_front == false`) flips vector outward; exact center behind camera, `NaN` coords, or tiny viewport `(40, 40)` stay finite with unit `hypot(dir_x, dir_y) ~ 1.0f` (or `visible == false` on zero viewport).

- [ ] **Step 2: Run build to verify RED**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_app_helpers_tests`
Expected: FAIL (`OffscreenIndicator` / `compute_offscreen_indicator` not defined).

- [ ] **Step 3: Implement `compute_offscreen_indicator` in `app/game_ui_state.{hpp,cpp}` and `draw_offscreen_indicators_overlay` in `app/game_ui.{hpp,cpp}`**

- Implement ray-vs-safe-rect intersection in `compute_offscreen_indicator` with finite guards, safe rect collapsing cleanly if `disp_w` / `disp_h` are small, and `urgent = (damage_pct >= 100.0f) || far_offscreen`.
- Implement `draw_offscreen_indicators_overlay(const SessionController&, const ArenaCamera&, const LabUiState&)` in `app/game_ui.cpp`:
  - Returns early unless `ui.frontend.screen == FrontEndScreen::InMatch && !ui.frontend.pause_menu_open && !session.is_move_preview_active() && !ui.online.modal_open` (also hidden if Studio bottom timeline is active or Match Results overlay is visible!).
  - Computes `right_safe_margin = ui.show_lab_drawer ? (376.0f + 48.0f) : 38.0f`, `bottom_safe_margin = 140.0f`.
  - Projects each active non-`Respawn` fighter's chest via `camera.world_to_screen(chest, static_cast<int>(disp_w), static_cast<int>(disp_h), sx, sy)`, calls `compute_offscreen_indicator`, and draws an obsidian circular badge (`r = 22px`), player-colored glowing rim (pulsing amber/crimson when `urgent`), outward directional filled chevron triangle, and centered `P<n>` + `<dmg>%` readout on `ImGui::GetForegroundDrawList()`.

- [ ] **Step 4: Build & run `app_helpers_tests` + `edgecase_app` to verify GREEN**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_app edgecase_app_helpers_tests` then `ctest --test-dir d:\EDGECASE\build -C Debug -R app_helpers_tests --output-on-failure`
Expected: 0 warnings, all tests PASS (`47/47`).

- [ ] **Step 5: Commit Task 3**

`git add app/game_ui_state.hpp app/game_ui_state.cpp app/game_ui.hpp app/game_ui.cpp tests/test_app_helpers.cpp`
`git commit -m "feat(hud): add viewport-clamped off-screen fighter edge indicators"`

---

### Task 4: Tasteful Per-Player Toggleable SDL3 Controller Rumble, Menu Toggle, Main Loop Wiring & Full 4-Config Gate

**Files:**
- Create: `app/rumble.hpp`
- Create: `app/rumble.cpp`
- Modify: `app/controls_config.hpp`
- Modify: `app/controls_config.cpp`
- Modify: `app/input_driver.hpp`
- Modify: `app/input_driver.cpp`
- Modify: `app/debug_ui.hpp`
- Modify: `app/debug_ui.cpp`
- Modify: `app/game_ui.cpp`
- Modify: `app/main.cpp`
- Modify: `CMakeLists.txt`
- Test: `tests/test_app_helpers.cpp`

**Interfaces:**
- Consumes: `sim::GameState`, `sim::SimRules`, `SessionMode` (`app/session_controller.hpp`), `ArenaCamera::add_shake`/`clear_shake`, `compute_combat_camera_shake` (`app/camera.hpp`), `draw_offscreen_indicators_overlay` (`app/game_ui.hpp`).
- Produces:
  - `ControlsConfig::rumble_enabled` (`bool`, default `true`, persisted as `"rumble_enabled"` in `edgecase_controls.json`).
  - `struct RumblePulse { uint16_t low_freq{0u}; uint16_t high_freq{0u}; uint32_t duration_ms{0u}; };` (`app/rumble.hpp`)
  - `struct RumbleFrameEvents { std::array<RumblePulse, sim::kMaxPlayers> pulses{}; };`
  - `[[nodiscard]] RumbleFrameEvents compute_rumble_pulses(const sim::GameState& prev, const sim::GameState& curr, const sim::SimRules& rules, SessionMode mode, uint8_t local_online_slot, bool rumble_enabled) noexcept;`
  - `InputDriver::apply_rumble_events(const RumbleFrameEvents& events, SessionMode mode, uint8_t local_online_slot) noexcept;`
  - `InputDriver::stop_all_rumble() noexcept;`

- [ ] **Step 1: Write failing unit tests in `tests/test_app_helpers.cpp`**

Add `#include "app/rumble.hpp"` and 2 `EDGECASE_TEST` blocks:
1. `test_rumble_pulses_thresholds_melee_confirm_online_isolation_and_disable`:
   - Light hit (`dmg_delta = 5%`, `kb = 0.30`): zero rumble for defender and attacker.
   - Heavy melee hit (`dmg_delta = 15%`, `kb = 1.0` on P1; P0 stays in `ActionState::Attack` with `hitlag_frames` jumping `0 -> 6`): P1 gets strong defender pulse (`low >= 20000`, `duration_ms` in `[65, 120]`), P0 gets subtle melee hit-confirm tap (`low` in `[7000, 18000]`, `high >= 14000`, `duration_ms` in `[55, 85]`).
   - Shield Break on P1 (+ melee attacker P0 `hitlag_frames` `0 -> 6`): P1 gets `low == 36000, high == 42000, duration_ms == 140`; P0 gets subtle confirm tap.
   - KO on P1: P1 gets `low == 54000, high == 24000, duration_ms == 175`.
   - `rumble_enabled == false` returns all-zero pulses; frame rewind (`curr.frame < prev.frame`) or stage switch returns all-zero pulses.
   - `SessionMode::OnlineMatch` with `local_online_slot == 0`: KO/hit on P1 yields zero on P1 and zero on P0; hit on P0 yields pulse ONLY on P0; out-of-range `local_online_slot == 99` zeroes all slots safely.
2. `test_controls_config_rumble_enabled_json_roundtrip_and_legacy_default`:
   - `ControlsConfig::defaults().rumble_enabled == true`.
   - Serializing `rumble_enabled = false` and deserializing restores `rumble_enabled == false`.
   - Legacy JSON missing `"rumble_enabled"` (or containing `"rumble_enabled": "invalid"`) defaults cleanly to `true` while preserving bindings.

- [ ] **Step 2: Run build to verify RED**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_app_helpers_tests`
Expected: FAIL (`app/rumble.hpp` not found / `rumble_enabled` missing).

- [ ] **Step 3: Implement `app/rumble.{hpp,cpp}`, `ControlsConfig::rumble_enabled`, `InputDriver` SDL3 rumble dispatch, menu checkboxes & `main.cpp` integration**

- Add `app/rumble.hpp` & `app/rumble.cpp` and add `app/rumble.cpp` to `edgecase_app_core` in `CMakeLists.txt`.
- Add `bool rumble_enabled{true};` to `ControlsConfig` (`app/controls_config.hpp`) and JSON read/write in `app/controls_config.cpp`.
- Implement `InputDriver::apply_rumble_events(...)` and `InputDriver::stop_all_rumble()` in `app/input_driver.{hpp,cpp}` (calling `SDL_RumbleGamepad`, routing `local_online_slot` -> slot `0` in `OnlineMatch`, calling `stop_all_rumble()` inside `shutdown()`).
- Update `draw_display_and_version_block(SessionController&, InputDriver&, FeelAudio&, LabUiState&, bool&)` in `app/debug_ui.{hpp,cpp}` (and its caller in `app/game_ui.cpp`) plus In-Match & Online Match Menu `DISPLAY & AUDIO` cards in `app/debug_ui.cpp` with `ImGui::Checkbox("Controller Rumble", &input.controls_mut().rumble_enabled)` (marking `input.mark_controls_dirty()` and immediately calling `input.stop_all_rumble()` when turned OFF!).
- Wire everything cleanly in `app/main.cpp`:
  - On live combat ticks (`smoke_test_frames == 0 && ui.frontend.screen == FrontEndScreen::InMatch && !in_preview`):
    - If `ui.vfx_enabled`: compute `compute_combat_camera_shake` -> `camera.add_shake(...)`.
    - Compute `compute_rumble_pulses(..., session.mode(), session.local_online_slot(), input.controls().rumble_enabled)` -> `input.apply_rumble_events(...)`.
  - When `vfx.clear()` runs or leaving `InMatch` / pausing / opening menus: call `camera.clear_shake()` and `input.stop_all_rumble()` (edge-triggered on entering blocked/paused state so we don't spam `SDL_RumbleGamepad(0,0,0)` every menu frame!).
  - Call `draw_offscreen_indicators_overlay(session, camera, ui)` right inside `main.cpp` after `camera.update(...)` and before `ImGui::Render()` (so indicators use the exact current-frame camera projection with zero 1-frame lag, and strictly skipped when `smoke_test_frames > 0`!).

- [ ] **Step 4: Run Full 4-Config Verification Gate, CTest, GPU Smoke, Brand Scan & `SIM_NET_UNTOUCHED` Check**

Run in PowerShell (putting player/server builds inside gitignored `d:\EDGECASE\build\player` and `d:\EDGECASE\build\server` so the repo stays clean!):
1. `Debug STUDIO=ON` build (0 warnings) + `ctest -C Debug --output-on-failure`
2. `Release STUDIO=ON` build (0 warnings) + `ctest -C Release --output-on-failure` + `edgecase_app.exe --smoke-test-frames 60` (`chk=0x982B3902D5DF46CE rollbacks=2 desyncs=0 gl_err=0`)
3. `Release STUDIO=OFF` build (`build/player`, 0 warnings) + `edgecase_app.exe --smoke-test-frames 60` (`chk=0x982B3902D5DF46CE gl_err=0`)
4. `Release APP=OFF` build (`build/server`, 0 warnings)
5. `SIM_NET_UNTOUCHED` (`git diff main -- sim/ net/ server/` empty)
6. `APP_BRAND_CLEAN_ZERO_HITS` scan across `app/` and `tests/`

- [ ] **Step 5: Commit Task 4**

`git add app/rumble.hpp app/rumble.cpp app/controls_config.hpp app/controls_config.cpp app/input_driver.hpp app/input_driver.cpp app/debug_ui.hpp app/debug_ui.cpp app/game_ui.cpp app/main.cpp CMakeLists.txt tests/test_app_helpers.cpp`
`git commit -m "feat(feel): add toggleable per-player SDL3 controller rumble and wire Pass 5.2 shake/indicators"`

---

## Self-Review Check
- **Spec coverage:** Every requirement in Spec §4.1–§4.6 (multi-hue dark stage palettes with luminance caps, understructure + micro-accents, damped camera shake + orbit/manual/smoke immunity, multi-beam KO explosions + cross-rays + origin starburst + heavy starbursts + projectile trails, 5 distinct 3D archetype projectile silhouettes, viewport-clamped off-screen indicators with `140px` HUD clearance & `424px` drawer clearance, per-player toggleable SDL3 rumble using actual `sim/combat.cpp` attacker `hitlag_frames` + `edgecase_controls.json` persistence + Online local-slot isolation) maps directly to Tasks 1–4.
- **Type consistency:** All function & struct signatures (`StageVisualTheme::under_base`/`accent_micro`, `ProjectileVisualStyle`, `projectile_visual_style_for`, `CameraShakeImpulse`, `compute_combat_camera_shake`, `OffscreenIndicator`, `compute_offscreen_indicator`, `draw_offscreen_indicators_overlay`, `RumblePulse`, `RumbleFrameEvents`, `compute_rumble_pulses`, `ControlsConfig::rumble_enabled`, `InputDriver::apply_rumble_events`/`stop_all_rumble`) match cleanly across all 4 tasks.
- **Review Focus:** All 5 edge-case failure modes are pinned by explicit TDD tests across Tasks 1–4.

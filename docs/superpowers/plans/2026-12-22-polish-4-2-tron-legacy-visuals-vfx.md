# Edgecase Polish Pass 4.2 — Stylized Cyber-Polygonal Visuals, Animated Shield, VFX & Subtle Moving Backdrops Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Elevate Edgecase's 3D visuals into a sleek, stylized cyber-polygonal look with 4 procedural beveled/faceted meshes, an upgraded OpenGL 3.3 Core specular/emissive/fog shader, subtle slow-moving stage backdrops, an animated geodesic energy shield, and a restrained zero-allocation client-only `VfxSystem` (dust, sparks, shockwaves, KO blast flares, and active-attack limb trails).

**Architecture:** Strictly `app/`-only (`app/vfx.{hpp,cpp}` in `edgecase_app_core` with zero GL/SDL deps; `app/renderer.{hpp,cpp}`, `app/debug_ui.{hpp,cpp}`, and `app/main.cpp`). Zero files in `sim/` or `net/` are modified, keeping 6-player rollback determinism and the `0x982B3902D5DF46CE` golden smoke checksum bit-exact.

**Tech Stack:** C++20, OpenGL 3.3 Core, SDL3, Dear ImGui, CMake/CTest.

**Spec:** [2026-12-22-polish-4-2-tron-legacy-visuals-vfx-design.md](file:///d:/EDGECASE/docs/superpowers/specs/2026-12-22-polish-4-2-tron-legacy-visuals-vfx-design.md)

## Global Constraints

- `sim/` and `net/` MUST remain completely untouched (`git diff main -- sim/ net/` empty).
- Zero new third-party dependencies and zero external model/texture assets.
- Zero third-party brand / IP leaks (`BRAND_SCAN_ZERO_HITS` across all active UI, code, tests, scripts, and user docs).
- Zero per-frame heap allocations inside `VfxSystem` (fixed-capacity pools only).
- All 4 CMake configurations (`Debug Studio`, `Release Studio`, `Release STUDIO=OFF`, `Release APP=OFF`) MUST compile with **0 warnings** under MSVC `/W4 /permissive- /utf-8` (and GCC/Clang `-Wall -Wextra -Wpedantic`).
- `8/8` CTest MUST pass in Debug and Release, `1/1 online_tests` MUST pass on `APP=OFF`, and `--smoke-test-frames 60` MUST produce the exact unchanged checksum `chk=0x982B3902D5DF46CE` with `rollbacks=2`, `desyncs=0`, `gl_err=0` across all 3 app builds.

## Review Focus

1. **Flat full-width walking deck & platform grounding:** `build_bevel_slab_mesh()` MUST keep its top face at `y = +0.5` spanning full `[-0.5, +0.5]` in X and Z (tapering only underneath), and main stage decks MUST NOT apply `build_chamfer_box_mesh(0.14f)` directly to wide deck geometry so fighters, ledge caps, and rails never hover above beveled slopes (pinned in Task 1).
2. **Closed outward-CCW mesh geometry & zero NaN normals:** All 4 new meshes (`build_chamfer_box_mesh`, `build_bevel_slab_mesh`, `build_faceted_armor_mesh`, `build_hex_shield_mesh`) MUST have non-zero triangle counts divisible by 3, strictly finite vertices, unit-length outward-pointing normals, and valid bounds even on extreme bevel inputs (pinned in Task 1).
3. **Passive shield-drain filtering & ShieldBreak shatter:** `VfxSystem::on_state_step` MUST ignore passive per-frame `shield_drain_per_frame` (0 spawns during idle shielding), MUST emit a block-ripple ring + sparks on true shield blocks (both `shieldstun` increases and HP drops exceeding passive drain), and MUST emit a shatter burst on `ShieldBreak` (pinned in Task 2).
4. **KO flare edge selection on both `Respawn` and final-stock `Inactive` KOs:** `VfxSystem` MUST compute KO edge origin from `curr.pos` when `curr.active == 0` (final-stock KO) and from extrapolated `prev.pos + prev.vel + prev.knockback_vel` when transitioning to `Respawn`, clamping cleanly onto the blast box perimeter (pinned in Task 2).
5. **Active-hitbox-only trails, pool overflow safety & pause/step lifecycle:** Limb trails MUST record ONLY during active non-grab melee hitbox windows (zero trail in Idle/Run/startup/recovery), fade and clear cleanly on teleport/reset, survive 1,000+ rapid burst events and `NaN`/negative/huge `dt` without overflow/UB, freeze when paused, single-step on `F3`, and clear on `F4`/reset/stage-switch/Studio-preview (pinned in Tasks 2 & 3).

---

### Task 1: Procedural Chamfered/Faceted Meshes & Upgraded OpenGL 3.3 Specular/Emissive/Fog Shader (`app/renderer.{hpp,cpp}`)

**Files:**
- Modify: `app/renderer.hpp`, `app/renderer.cpp`
- Test: `tests/test_app_helpers.cpp`

**Interfaces:**
- Consumes: existing `app::MeshVertex`, `app::FighterSilhouetteSpec`, `app::StageVisualTheme`, `app::RoundCoreLayout`
- Produces:
  - `[[nodiscard]] std::vector<MeshVertex> build_chamfer_box_mesh(float bevel = 0.14f);`
  - `[[nodiscard]] std::vector<MeshVertex> build_bevel_slab_mesh();`
  - `[[nodiscard]] std::vector<MeshVertex> build_faceted_armor_mesh();`
  - `[[nodiscard]] std::vector<MeshVertex> build_hex_shield_mesh();`
  - Extended `SolidDraw` material properties (`spec_strength`, `emissive`, `fog_weight`) & OpenGL 3.3 shader uniforms (`uSpecStrength`, `uEmissive`, `uFogWeight`, `uFogColor`) inside `app/renderer.cpp`
  - Chamfered/faceted fighter armor + cyber seam trim strips and flat-top beveled stage decks/platforms

- [ ] **Step 1: Write failing mesh geometry & grounding tests in `tests/test_app_helpers.cpp`**

Add `test_stylized_cyber_meshes_normals_bounds_and_flat_slab_top` *(Review Focus #1 & #2)* verifying:
1. `build_chamfer_box_mesh()` (and clamped edge cases `bevel = 0.0f`, `bevel = 0.49f`, `bevel = -1.0f`, `bevel = 9.0f`), `build_bevel_slab_mesh()`, `build_faceted_armor_mesh()`, and `build_hex_shield_mesh()` are non-empty, divisible by 3, have all finite coordinates, unit-length outward normals (`dot(centroid, normal) > 0` for every triangle on convex/star-shaped meshes), and lie within expected bounds (`[-0.501, +0.501]` for box/slab, radius `[0.98, 1.02]` for `hex_shield`, `y in [-0.501, +0.501]` for `faceted_armor`).
2. `build_bevel_slab_mesh()` top vertices (`py >= 0.499f`) span full width `max_x >= 0.499f`, `min_x <= -0.499f`, `max_z >= 0.499f`, `min_z <= -0.499f` while bottom vertices (`py <= -0.499f`) taper inward (`max_x <= 0.45f`, `max_z <= 0.44f`), guaranteeing flush fighter/ledge/rail alignment on stage decks and platforms.
3. `build_chamfer_box_mesh(0.14f)` has at least 44 triangles (26 distinct chamfered facets: 6 quads + 12 bevel quads + 8 corner tris = `18*2 + 8 = 44` tris) and `build_hex_shield_mesh()` has exactly `80` triangles (`240` vertices).

- [ ] **Step 2: Build `edgecase_app_helpers_tests` to verify RED**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_app_helpers_tests -- /m`
Expected: FAIL (4 new `build_*_mesh` declarations undefined).

- [ ] **Step 3: Implement the 4 procedural meshes, upgraded GLSL solid shader, and stylized stage/fighter geometry in `app/renderer.{hpp,cpp}`**

- Declare and implement `build_chamfer_box_mesh(float bevel)`, `build_bevel_slab_mesh()`, `build_faceted_armor_mesh()`, and `build_hex_shield_mesh()`.
- Upload all 4 meshes in `TelemetryRenderer::init()` and destroy them cleanly in `TelemetryRenderer::shutdown()`.
- Upgrade `kSolidFS` with Blinn-Phong specular (`uSpecStrength`), emissive boost (`uEmissive`), subtle obsidian hemisphere ambient fill, and background fog blend (`uFogWeight`, `uFogColor`); cache uniform locations in `TelemetryRenderer`.
- Upgrade main stage deck (thin flush top cap at `y = fy` spanning `[fx0, fx1]` + beveled `bevel_slab_` chassis underneath) and pass-through platforms (`bevel_slab_` with luminous top perimeter trim).
- Upgrade fighter geometry (`chamfer_box_` helmets, belts, Titan carapace/gauntlets/pauldrons, angular boots, visors; `faceted_armor_` torsos/shoulders/forearms/shins; subtle luminous cyber seam trim lines/strips along chest/forearms/shins while preserving all 5 silhouette specs, `compute_round_core_layout`, and hand/foot scale helpers).

- [ ] **Step 4: Build & run `app_helpers_tests` + Debug GPU smoke test to verify GREEN**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_app_helpers_tests edgecase_app -- /m; if ($LASTEXITCODE -eq 0) { ctest --test-dir d:\EDGECASE\build -C Debug -R app_helpers_tests --output-on-failure; & d:\EDGECASE\build\Debug\edgecase_app.exe --smoke-test-frames 60 }`
Expected: `app_helpers_tests` PASS, 0 warnings, smoke test `chk=0x982B3902D5DF46CE rollbacks=2 desyncs=0 gl_err=0`.

- [ ] **Step 5: Commit**

```powershell
git add app/renderer.hpp app/renderer.cpp tests/test_app_helpers.cpp
git commit -m "feat(renderer): add procedural chamfered cyber meshes, specular/emissive/fog shader, and stylized deck/fighter geometry"
```

---

### Task 2: Zero-Allocation Client `VfxSystem` (`app/vfx.{hpp,cpp}`, `CMakeLists.txt`)

**Files:**
- Create: `app/vfx.hpp`, `app/vfx.cpp`
- Modify: `CMakeLists.txt` (add `app/vfx.cpp` to `edgecase_app_core`)
- Test: `tests/test_app_helpers.cpp`

**Interfaces:**
- Consumes: `sim::GameState`, `sim::SimRules`, `sim::sample_fighter_pose`, `sim::kIdleSlotPhaseStep`, `app::Vec3f`, `app::player_accent_color`
- Produces:
  - `struct VfxParticle` (`pos`, `vel`, `color`, `size`, `age`, `lifetime`, `gravity`, `additive`, `streak`, `active`)
  - `struct VfxRing` (`pos`, `normal`, `color`, `start_radius`, `end_radius`, `age`, `lifetime`, `additive`, `active`)
  - `struct VfxKoFlare` (`origin`, `dir`, `color`, `length`, `width`, `age`, `lifetime`, `active`)
  - `struct VfxTrailPoint` (`pos`, `age`, `active`) and `struct VfxFighterTrail` (6-point ring per fighter + `color` + `max_age`)
  - `class VfxSystem`:
    - `static constexpr std::size_t kMaxParticles = 192;`
    - `static constexpr std::size_t kMaxRings = 32;`
    - `static constexpr std::size_t kMaxKoFlares = 6;`
    - `static constexpr std::size_t kMaxTrailPoints = 6;`
    - `void clear() noexcept;`
    - `void on_state_step(const sim::GameState& prev, const sim::GameState& curr, const sim::SimRules& rules, const std::array<uint8_t, sim::kMaxPlayers>& color_slots) noexcept;`
    - `void tick(float dt_sec) noexcept;`
    - Read-only accessors (`particles()`, `rings()`, `ko_flares()`, `trails()`, `active_particle_count()`, `active_ring_count()`, `active_ko_flare_count()`, `active_trail_point_count(std::size_t slot)`)

- [ ] **Step 1: Write failing `VfxSystem` unit tests in `tests/test_app_helpers.cpp`**

Add `test_vfx_system_triggers_shield_filter_ko_edges_trails_and_caps` *(Review Focus #3, #4, #5)* verifying:
1. **Footwork & midair rings:** Jump takeoff (`grounded 1->0` to `Jump`) spawns dust particles; landing (`0->1`) spawns dust; midair jump (`jumps_remaining` decrease while airborne) spawns an expanding horizontal ring; `AirDodge`/`SpotDodge` spawns a burst ring.
2. **Shield passive-drain filter & ShieldBreak shatter:** Idle shielding step with passive `shield_hp -= rules.physics.shield_drain_per_frame` spawns **0** rings and **0** sparks; true shield block (`shieldstun_frames` rise OR `shield_hp` drop exceeding `shield_drain_per_frame + 0.05`) spawns a ripple ring + defensive sparks; `ShieldBreak` transition spawns `>= 10` shatter sparks + `>= 2` rings.
3. **Hit spark scaling:** Light hit (`+4%` damage) spawns sparks + 1 ring; heavy hit (`+16%` damage) spawns strictly more sparks and 2 concentric rings.
4. **KO blast-zone flare edge selection:**
   - Final-stock KO (`curr.active == 0`, `curr.pos = (+33, 4)` past `blast_x_max = +32`) spawns a KO flare at `origin.x == 32` pointing inward (`dir.x < -0.5f`).
   - Non-final-stock KO (`curr.action_state == Respawn`, `curr.pos = (0, 10)` already teleported, `prev.pos = (-31.5, 2)`, `prev.knockback_vel = (-1.2, 0)`) spawns a KO flare at the **left** edge `origin.x == -32` pointing inward (`dir.x > +0.5f`), NOT at the top edge near `(0, 10)`!
5. **Active-hitbox-only limb trails:** Sampling `Idle`, `Run`, `Jab` startup (`frame 1`), and `Jab` recovery (`frame 10`) produces `0` trail points; stepping through `Jab` active frames (`3..5`) records `>= 2` trail points; advancing `tick(0.20f)` fades them back to `0`; teleport/respawn or `clear()` wipes trails cleanly.
6. **Pool caps & hostile `dt` safety:** Firing 500 rapid hit events keeps counts within fixed capacities (`<= 192` particles, `<= 32` rings, `<= 6` KO flares) with zero crash; `tick(NaN)`, `tick(-1.0f)`, `tick(99.0f)` leave every active element finite and clean.

- [ ] **Step 2: Build `edgecase_app_helpers_tests` to verify RED**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_app_helpers_tests -- /m`
Expected: FAIL (`app/vfx.hpp` not found).

- [ ] **Step 3: Implement `app/vfx.{hpp,cpp}` and wire into `CMakeLists.txt`**

- Create `app/vfx.hpp` and `app/vfx.cpp` using fixed `std::array` pools, overwrite-oldest ring allocation when full, deterministic `uint32_t` xorshift32 scatter PRNG, and clean state-delta detection matching every contract in the spec.
- Add `app/vfx.cpp` to `edgecase_app_core` in `CMakeLists.txt` (under `if (EDGECASE_BUILD_APP)`).

- [ ] **Step 4: Build & run `app_helpers_tests` to verify GREEN**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_app_helpers_tests -- /m; if ($LASTEXITCODE -eq 0) { ctest --test-dir d:\EDGECASE\build -C Debug -R app_helpers_tests --output-on-failure }`
Expected: PASS, 0 warnings.

- [ ] **Step 5: Commit**

```powershell
git add CMakeLists.txt app/vfx.hpp app/vfx.cpp tests/test_app_helpers.cpp
git commit -m "feat(vfx): add zero-alloc client VfxSystem with dust, hit sparks, shield ripples, KO flares, and active limb trails"
```

---

### Task 3: Subtle Moving Stage Backdrops, Animated Geodesic Shield, Additive VFX Pass, Settings Toggle & 4-Config Verification Gate

**Files:**
- Modify: `app/renderer.hpp`, `app/renderer.cpp`, `app/debug_ui.hpp`, `app/debug_ui.cpp`, `app/main.cpp`
- Test: `tests/test_app_helpers.cpp`

**Interfaces:**
- Consumes: Task 1 procedural meshes & upgraded solid shader in `app/renderer.cpp`; Task 2 `app::VfxSystem`
- Produces:
  - `TelemetryRenderer::render(..., const VfxSystem* vfx = nullptr, float anim_time_sec = 0.0f)` (both default-argument compatible with existing call sites)
  - `LabUiState::vfx_enabled{true}` checkbox in both Player Client ESC menu and Studio Display & Audio card
  - Pure helper `should_clear_vfx_on_transition(...)` / `step_vfx_lifecycle(...)` (optional tiny testable helper) or direct wiring in `app/main.cpp` implementing pause-freeze, `F3` single-step, `F4`/reset/stage-switch/preview clear, and smooth `anim_time_sec`

- [ ] **Step 1: Write failing test in `tests/test_app_helpers.cpp` for `LabUiState::vfx_enabled` default & animated backdrop depth separation helper**

Add `test_backdrop_depth_separation_and_vfx_ui_default` verifying:
1. `LabUiState ui{}; EXPECT_TRUE(ui.vfx_enabled);`
2. A pure helper `compute_stage_backdrop_elements(sim::StageId id, float anim_time_sec)` (used by `TelemetryRenderer` for all 5 `StageBackdropStyle`s) produces non-empty ambient backdrop transforms strictly behind `z <= -12.0f` (never intruding into the active `z in [-2, +2]` combat plane!), finite matrices/positions, and smoothly varying positions/angles across `t = 0.0f` vs `t = 1.5f` for every stage!

- [ ] **Step 2: Build `edgecase_app_helpers_tests` to verify RED**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_app_helpers_tests -- /m`
Expected: FAIL (`vfx_enabled` and `compute_stage_backdrop_elements` not defined).

- [ ] **Step 3: Implement animated backdrops, animated geodesic shield, additive VFX rendering, Settings checkbox, and `app/main.cpp` lifecycle wiring**

- `app/renderer.{hpp,cpp}`:
  - Add `BackdropElement` struct + `compute_stage_backdrop_elements(sim::StageId, float anim_time_sec)` producing slow, restrained ambient architectural shapes strictly at `z in [-26, -14]` for all 5 `StageBackdropStyle`s (`ForgeStruts`, `FloatingIsle`, `SynthFins`, `CitadelPillars`, `BlueprintGrid`).
  - Push background grid to `z = -8.5` with gentle major-line breathing pulse; render `BackdropElement`s with `fog_weight = 0.72f` so they remain low-contrast and visually distinct from foreground fighters/platforms.
  - Upgrade shield rendering to `hex_shield_` faceted core (breathing `±1.5%`, subtle high-frequency jitter when `hp_ratio < 0.25`) + two counter-rotating tilted 3D energy bands.
  - Add Pass 3b additive-blended luminous draw lists (`additive_solids_`, `additive_lines_`, plus a small dynamic `tri_vbo_`/`tri_vao_` or solid/line batches for tapered attack ribbon trails!) to render `VfxSystem` particles (elongated velocity-aligned spark prisms for streaks, soft bevel puffs for dust), expanding 3D shockwave rings, dramatic KO blast-zone flare pillars, and sleek fading active-attack limb trails.
- `app/debug_ui.{hpp,cpp}`:
  - Add `bool vfx_enabled{true};` to `LabUiState` and wire `"Visual FX (Particles & Trails)"` checkbox into BOTH the Player Client ESC menu (`##OnlineDispCard`) and the Studio Drawer Display & Audio card.
- `app/main.cpp`:
  - Instantiate `VfxSystem vfx{}` and `float anim_time_sec = 0.0f;`.
  - Feed `vfx.on_state_step(prev_render_state, session.state(), session.rules(), ui.highlights.player_color_slots)` alongside `audio.on_state_step(...)` on live ticks.
  - Tick `vfx.tick(dt)` ONLY when `!session.is_paused() && !in_preview`; on `req_step_fwd` (`F3`), capture `prev_step = session.state()`, advance 1 frame, then call `vfx.on_state_step(...)` + `vfx.tick(kFixedDt)`; call `vfx.clear()` on `req_step_back` (`F4`), stage change, match reset, mode switch, or preview entry.
  - Advance `anim_time_sec += (smoke_test_frames > 0 ? kFixedDt : frame_dt)` and pass `ui.vfx_enabled ? &vfx : nullptr` and `anim_time_sec` to `renderer.render(...)`.

- [ ] **Step 4: Run Full 4-Config Verification Gate + `sim/` Untouched Check + Brand Scan**

1. `git diff main -- sim/ net/` MUST be empty.
2. Brand scan across all active UI, code, tests, scripts, and user docs -> `BRAND_SCAN_ZERO_HITS`.
3. Debug Studio (`STUDIO=ON`): 0 warnings, `8/8` CTest PASS, `--smoke-test-frames 60` -> `chk=0x982B3902D5DF46CE rollbacks=2 desyncs=0 gl_err=0`.
4. Release Studio (`STUDIO=ON`): 0 warnings, `8/8` CTest PASS, identical GPU smoke `chk=0x982B3902D5DF46CE`, `gl_err=0`.
5. Release Player Client (`STUDIO=OFF`): 0 warnings, identical GPU smoke `chk=0x982B3902D5DF46CE`, `gl_err=0`.
6. Release Server-Only (`APP=OFF`): 0 warnings, `1/1 online_tests` PASS.

- [ ] **Step 5: Commit**

```powershell
git add app/renderer.hpp app/renderer.cpp app/debug_ui.hpp app/debug_ui.cpp app/main.cpp tests/test_app_helpers.cpp
git commit -m "feat(renderer): add subtle animated stage backdrops, geodesic energy shield, additive VFX rendering, and Settings toggle"
```

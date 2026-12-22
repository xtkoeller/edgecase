# Pass 5.3 — Diverse Sloped/Multi-Deck Landscapes, Terrain-Aware Foot-IK & Toggleable Stage Hazards Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Deliver 8 curated built-in multi-hue landscapes + 4 custom slots (`kStageCount = 12`: 4 pure non-hazard stages including `Obsidian Citadel` with an enclosed cavernous under-chamber, and 4 toggleable novelty hazard stages — `Starship Cruiser`, `Neon Overpass`, `Caldera Forge`, `Cascade Gorge`), deterministic sloped multi-solid & 4-ledge terrain physics, terrain-aware independent boot slope Foot-IK with pivoted hip tilt, and UDP Protocol v3 hazard sync across Local, Training Lab, and Online Lobbies.

**Architecture:** All terrain/hazard geometry, slope sampling, exposed-seam checking, spawn placement, and hazard timing live as pure Q16.16 deterministic helpers in `sim/stage.hpp`, consumed identically by `sim/physics.cpp`, `sim/combat.cpp`, `sim/sim.cpp`, and `app/renderer.cpp`. `StageState` grows cleanly by 4 bytes (`8 -> 12B`, `GameState` `812 -> 816B`) carrying `hazards_enabled` and 4 `ledge_occupant` slots while keeping `sizeof(FighterState) == 68B` and `sizeof(SimRules) <= 48 KB`. `net/` bumps `kProtocolVersion` to `3u` to propagate `hazards_enabled` through server rooms and `MatchStart`. `app/` renders sloped solids via static `unit_wedge_` + Y-sheared top caps, animated 3D hazard visuals & telegraphs, and pivoted terrain-aware Foot-IK.

**Tech Stack:** C++20, CMake, Fixed-Point Q16.16 (`sim/`), UDP Rollback/Lobby (`net/`), SDL3 (`release-3.2.30`), OpenGL 3.3 Core, Dear ImGui (`v1.91.9b`), `nlohmann/json` (`v3.12.0`).

**Spec:** `docs/superpowers/specs/2026-12-22-pass-5-3-sloped-landscapes-foot-ik-hazards-design.md`

## Global Constraints
- Zero new third-party dependencies.
- Zero project compiler warnings (`/W4 /permissive- /utf-8` on MSVC) across all 4 CMake configs: `Debug STUDIO=ON`, `Release STUDIO=ON`, `Release STUDIO=OFF` (`build/player`), `Release APP=OFF` (`build/server`).
- `StageState` and `GameState` remain trivially copyable, standard layout, and `std::has_unique_object_representations_v == true` (`sizeof(StageState) == 12`, `sizeof(GameState) == 816`, `sizeof(FighterState) == 68`, `sizeof(SimRules) <= 48 * 1024`).
- `StageId::Arena` stays bit-exact flat geometry (`solid_count == 0`, `ledge_count == 2`, `hazard_count == 0`); GPU smoke test passes with `rollbacks=2 desyncs=0 gl_err=0` on both `STUDIO=ON` and `STUDIO=OFF`.
- Zero third-party brand terms anywhere in UI strings, code, comments, or tests (`APP_BRAND_CLEAN_ZERO_HITS`).
- Keep stack allocations small (< 32 KB per stack frame).

## Review Focus
1. Adjacent `SolidBlockDef` shared vertical seams (`Obsidian Citadel` ramparts/bridge, `Starship Cruiser` hull/fin, `Neon Overpass` ramps) must never cause grounded blocking, airborne wall ping-pong, or false horizontal ledge-snaps when approaching cliff faces from outside. -> Pinned in Task 1.
2. `sanitize_stage_def` must preserve cavern platforms below `y = 0` on multi-solid stages, prevent `/ 0` and `% 0` on degenerate solids/hazards (`x_max <= x_min`, `period_frames == 0`), clamp `ledge_count <= kMaxLedges`, and guard `LedgeClimb` on `ledge_count == 0`. -> Pinned in Task 1.
3. Damaging hazards routed through `PendingHit{attacker = -1}` must grant `max(invuln_frames, hl + 16u)` post-hit escape invuln (accounting for `invuln_frames` decrementing during `Hitlag`), never grant it on shield block, never fire when `hazards_enabled == 0u`, and `WaterfallCurrent` must skip pinned/Hitlag states and respect fall speed caps. -> Pinned in Task 2.
4. Protocol v3 (`kProtocolVersion = 3u`) must sync `hazards_enabled` end-to-end across `CreateRoom -> RoomList -> RoomSettings -> RoomSnapshot -> MatchStart`, reject v2 packets cleanly with `ProtocolMismatch`, and preserve `hazards_enabled` in legacy `OnlineClient::update_room_settings`. -> Pinned in Task 3.
5. Terrain-aware Foot-IK must pivot child torso/arm bones cleanly around `Pelvis`/`Spine` when tilting on slopes, cap drop against character leg length (`Zephyr` safe), handle non-planted Walk/Run uphill boots, render `l < ledge_count` ledge caps (zero phantom caps on 2-ledge stages), use `det(uModel) > 0` Y-rotated wedges for downward slopes, and keep all 8 built-in stage themes within luminance/distance/depth invariants. -> Pinned in Task 4.

---

### Task 1: Multi-Solid Sloped Terrain, 4 Ledges, 12-Stage Lineup & Core Terrain Physics (`sim/`)

**Files:**
- Modify: `sim/state.hpp`
- Modify: `sim/stage.hpp`
- Modify: `sim/rules.hpp`
- Modify: `sim/sim.hpp`
- Modify: `sim/sim.cpp`
- Modify: `sim/physics.cpp`
- Test: `tests/test_foundation.cpp`, `tests/test_rules_and_di.cpp`, `tests/test_combat_and_physics.cpp`

**Interfaces:**
- Produces (`sim/state.hpp`, `sim/stage.hpp`, `sim/sim.hpp`):
  - `kMaxLedges = 4`, 12-byte `StageState` (`hazards_enabled`, 4 `ledge_occupant`), 816-byte `GameState`.
  - `StageId` (`kStageCount = 12`: `Arena..Spire`, `StarshipCruiser`, `NeonOverpass`, `CalderaForge`, `CascadeGorge`, `Custom1..4`).
  - `SolidBlockDef`, `StageHazardDef`, `HazardKind`, `HazardPhase`, `HazardRuntimeState`, `kMaxSolidBlocks = 6`, `kMaxPlatforms = 6`, `kMaxStageHazards = 4`.
  - Pure helpers: `effective_solid_count`, `effective_solid`, `sample_solid_top_y`, `sample_solid_slope`, `is_solid_wall_exposed`, `stage_has_hazards`, `evaluate_stage_hazard`, `sample_stage_spawn_pos`.
  - `init_game_state(..., StageId stage_id, const SimRules& rules, bool hazards_enabled = true)`.

- [ ] **Step 1: Write failing unit tests in `tests/test_rules_and_di.cpp` & `tests/test_combat_and_physics.cpp` (and update POD/count assertions)**

1. Update `tests/test_foundation.cpp` (`_pad[0] == 0u && _pad[1] == 0u`) and `tests/test_rules_and_di.cpp` (`kStageCount == 12`, `sizeof(GameState) == 816`).
2. Add `EDGECASE_TEST(test_sloped_multi_solid_terrain_seams_cavern_4ledges_and_sanitizer)` in `tests/test_combat_and_physics.cpp`:
   - `StageId::StarshipCruiser` sloped ramp: grounded fighter walks/runs smoothly uphill and downhill across the continuous seam between `solids[0]` and `solids[1]` without popping airborne; running into the vertical cliff back of `solids[1]` stops cleanly at the wall face; jumping upward while moving uphill never falsely snaps back to ground.
   - `StageId::Spire` (`Obsidian Citadel`): fighter launched upward inside the lower cavern bounces off the cavern ceiling (`solids[1].bottom_y`) and lands on the sloped cavern floor (`solids[3]`/`solids[4]`) without internal-seam ping-pong at `x = 0` or `x = ±5`; cavern platform below `y = 0` survives `sanitize_stage_def`.
   - 4-ledge grab & climb: fighter grabbing ledge index `2` and `3` on `Obsidian Citadel` / `Starship Cruiser` climbs cleanly to `stage.ledges[2].stand_pos` / `stage.ledges[3].stand_pos` (NOT `ledges[0..1]`), and `ledge_count == 0` never underflows.
   - Safe multi-island spawns: `init_game_state` on all 8 built-in stages for `player_count = 2..6` places every fighter planted on a valid solid block top outside any `LavaZone` pit.
   - Degenerate sanitizer stress: `x_max <= x_min`, `period_frames == 0` on periodic hazard, `ledge_count = 99` all sanitize safely with zero divide/mod-by-zero in `sample_solid_top_y`, `sample_solid_slope`, `evaluate_stage_hazard`.

- [ ] **Step 2: Run build to verify RED**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_tests edgecase_rules_and_di_tests edgecase_combat_and_physics_tests`
Expected: FAIL (`StarshipCruiser` / `SolidBlockDef` / `hazards_enabled` not defined).

- [ ] **Step 3: Implement `sim/state.hpp`, `sim/stage.hpp`, `sim/rules.hpp`, `sim/sim.{hpp,cpp}`, and multi-solid/4-ledge physics in `sim/physics.cpp`**

- Update `StageState`, `kMaxLedges = 4`, `StageDef`, all 8 built-in + 4 custom stage definitions, pure terrain & hazard helpers, `sanitize_stage_def`, `checksum_rules`, `init_game_state(..., bool hazards_enabled = true)` using `sample_stage_spawn_pos`.
- Upgrade `sim/physics.cpp` grounded slope tracking, exposed wall clamping, airborne strict sloped landing + Q16.16 slope-normal bounce, 2-pass exposed ceiling/wall relaxation, multi-solid SDI & projectile collision, and 4-ledge `LedgeClimb` (`active_move_id`).

- [ ] **Step 4: Build & run all `sim/` CTest suites to verify GREEN**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_tests edgecase_input_map_tests edgecase_combat_and_physics_tests edgecase_rules_and_di_tests edgecase_rollback_tests` then `ctest --test-dir d:\EDGECASE\build -C Debug -R "foundation|input_map|combat_and_physics|rules_and_di|rollback" --output-on-failure`
Expected: 0 warnings, 5/5 suites PASS.

- [ ] **Step 5: Commit Task 1**

`git add sim/state.hpp sim/stage.hpp sim/rules.hpp sim/sim.hpp sim/sim.cpp sim/physics.cpp tests/test_foundation.cpp tests/test_rules_and_di.cpp tests/test_combat_and_physics.cpp`
`git commit -m "feat(sim): add 12-stage multi-solid sloped terrain, 4 ledges, and cavern physics"`

---

### Task 2: Deterministic Toggleable Stage Hazards (`sim/physics.cpp`, `sim/combat.cpp`)

**Files:**
- Modify: `sim/physics.cpp`
- Modify: `sim/combat.cpp`
- Test: `tests/test_combat_and_physics.cpp`

**Interfaces:**
- Consumes: `StageState::hazards_enabled`, `StageHazardDef`, `evaluate_stage_hazard` (`sim/stage.hpp`).
- Produces: deterministic `WaterfallCurrent` flow/surge velocity push in `step_physics_pre_combat` and damaging hazard `PendingHit` resolution (`PassingVehicle`, `LavaZone`, `MagmaGeyser`, `ThrusterBlast`) with `hl + 16u` post-hit escape invuln in `step_combat`.

- [ ] **Step 1: Write failing unit test in `tests/test_combat_and_physics.cpp`**

Add `EDGECASE_TEST(test_stage_hazards_telegraph_damage_waterfall_invuln_and_toggle_off)`:
- `NeonOverpass` (`PassingVehicle`): Dormant -> Warning -> Active sweep hits fighter standing on highway (`damage > 0`, `knockback_vel` launched, `invuln_frames >= hitlag_frames + 16u` so consecutive active frames never double-hit).
- `CalderaForge` (`LavaZone` + `MagmaGeyser`): fighter in lava trench takes damage + upward pop + post-hitlag escape invuln; geyser erupts strictly during active phase.
- `StarshipCruiser` (`ThrusterBlast`): aft exhaust damages & blasts fighter outward during active window only.
- `CascadeGorge` (`WaterfallCurrent`): airborne fighter inside waterfall falls faster than outside, clamped to fall speed cap; surge window increases downward push; pinned `LedgeHang` / `Respawn` / `Hitlag` fighter is NOT displaced by waterfall.
- `hazards_enabled == false`: ALL 4 hazard stages deal 0 damage, 0 knockback, and 0 waterfall pull across a full 500-frame cycle!
- 4 non-hazard stages (`Arena`, `Dreamscape`, `FinalGrid`, `Spire`): `stage_has_hazards == false`.

- [ ] **Step 2: Run test to verify RED**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_combat_and_physics_tests` then `ctest --test-dir d:\EDGECASE\build -C Debug -R combat_and_physics --output-on-failure`
Expected: FAIL (hazards do not apply damage or waterfall current yet).

- [ ] **Step 3: Implement `WaterfallCurrent` push in `sim/physics.cpp` and damaging hazard `PendingHit` pass in `sim/combat.cpp`**

- In `sim/physics.cpp` (inside non-pinned, non-Hitlag integration block): when `state.stage.hazards_enabled != 0u`, evaluate `WaterfallCurrent` hazards on airborne fighters overlapping `[x_min, x_max] x [y_min, y_max]`, applying `push_x` and `push_y` (`2.1x` during `HazardPhase::Active` surge), clamped safely against `-fast_fall_speed` / `-max_fall_speed`.
- In `sim/combat.cpp`: when `state.stage.hazards_enabled != 0u`, check active damaging hazards (`PassingVehicle`, `LavaZone`, `MagmaGeyser`, `ThrusterBlast`) against vulnerable fighters without an existing fighter `PendingHit`, feeding a `PendingHit{true, -1, h.dir_x, -1, hazard_hb}` into Case B/C and granting `def_f.invuln_frames = max(def_f.invuln_frames, hl + 16u)` in Case C when `hit.attacker < 0`!

- [ ] **Step 4: Build & run `sim/` CTest suites to verify GREEN**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_combat_and_physics_tests edgecase_rollback_tests` then `ctest --test-dir d:\EDGECASE\build -C Debug -R "combat_and_physics|rollback" --output-on-failure`
Expected: 0 warnings, all tests PASS.

- [ ] **Step 5: Commit Task 2**

`git add sim/physics.cpp sim/combat.cpp tests/test_combat_and_physics.cpp`
`git commit -m "feat(sim): add deterministic toggleable stage hazards (vehicles, lava, geyser, waterfall, thruster)"`

---

### Task 3: Network Protocol v3, Online Server/Client & SessionController Hazard Support (`net/`, `app/`)

**Files:**
- Modify: `net/protocol.hpp`
- Modify: `net/protocol.cpp`
- Modify: `net/online_server.hpp`
- Modify: `net/online_server.cpp`
- Modify: `net/online_client.hpp`
- Modify: `net/online_client.cpp`
- Modify: `app/session_controller.hpp`
- Modify: `app/session_controller.cpp`
- Modify: `app/dummy_driver.cpp`
- Test: `tests/test_online.cpp`, `tests/test_lab_logic.cpp`

**Interfaces:**
- Produces:
  - `net::kProtocolVersion = 3u` + `hazards_enabled` field in `RoomSummary`, `CreateRoomReqMsg`, `RoomSettingsReqMsg`, `RoomSnapshotMsg`, `MatchStartMsg`.
  - `OnlineClient::create_room(..., bool hazards_enabled = true)` & `update_room_settings(..., bool hazards_enabled)` (legacy overload preserves `current_room_.hazards_enabled != 0u`).
  - `OnlineMatchParams::hazards_enabled` (`bool`, default `true`), `SessionController::set_hazards_enabled(bool)` / `hazards_enabled()`.

- [ ] **Step 1: Write failing tests in `tests/test_online.cpp` & `tests/test_lab_logic.cpp`**

1. In `tests/test_online.cpp`: add `EDGECASE_TEST(test_protocol_v3_hazards_enabled_roundtrip_lobby_sync_and_v2_rejection)`:
   - Wire round-trip for `CreateRoomReqMsg`, `RoomListRespMsg`, `RoomSettingsReqMsg`, `RoomSnapshotMsg`, `MatchStartMsg` with `hazards_enabled = 0u` and `1u`.
   - End-to-end `OnlineClient` + `OnlineServer`: host creates Casual room (`hazards_enabled = true`), updates settings to `StarshipCruiser` with `hazards_enabled = false`, peer sees `hazards_enabled == 0u` in `RoomList`, `RoomSnapshot`, and `MatchStart`.
   - Protocol v2 `Hello` packet rejected cleanly with `ErrorCode::ProtocolMismatch`.
2. In `tests/test_lab_logic.cpp`: add `EDGECASE_TEST(test_session_controller_hazards_toggle_and_multi_island_dummy_reset)`:
   - `SessionController::set_hazards_enabled(false)` persists across `reset_match` and sets `state().stage.hazards_enabled == 0u`.
   - `reset_dummy()` and `begin_move_preview()` on `StageId::CalderaForge` and `StageId::StarshipCruiser` place fighters safely on solid terrain (never inside lava pit; preview forces `hazards_enabled == 0u`).

- [ ] **Step 2: Run build to verify RED**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_online_tests edgecase_lab_tests`
Expected: FAIL (`hazards_enabled` missing on protocol messages / `SessionController`).

- [ ] **Step 3: Implement Protocol v3 `hazards_enabled`, `OnlineServer`/`OnlineClient`, `SessionController`, and `DummyDriver` cavern-safe recovery**

- Bump `kProtocolVersion = 3u` and wire `hazards_enabled` through `net/protocol.{hpp,cpp}`, `net/online_server.{hpp,cpp}`, `net/online_client.{hpp,cpp}`.
- Add `hazards_enabled_` to `SessionController` and `OnlineMatchParams`, switch `reset_dummy` & `rebuild_move_preview_state` to `sample_stage_spawn_pos` (preview forces `hazards_enabled = false`), and update `DummyDriver` `UpSpecialRecover` to check lowest supporting solid rather than flat `floor_y`.

- [ ] **Step 4: Build & run `online_tests` and `lab_tests` to verify GREEN**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_online_tests edgecase_lab_tests` then `ctest --test-dir d:\EDGECASE\build -C Debug -R "online_tests|lab_tests" --output-on-failure`
Expected: 0 warnings, both suites PASS.

- [ ] **Step 5: Commit Task 3**

`git add net/protocol.hpp net/protocol.cpp net/online_server.hpp net/online_server.cpp net/online_client.hpp net/online_client.cpp app/session_controller.hpp app/session_controller.cpp app/dummy_driver.cpp tests/test_online.cpp tests/test_lab_logic.cpp`
`git commit -m "feat(net): bump protocol v3 with hazards_enabled sync and multi-solid session spawns"`

---

### Task 4: Multi-Hue Stage Themes, Sloped Wedge & 3D Hazard Rendering, Terrain-Aware Slope Foot-IK & Stage JSON (`app/`)

**Files:**
- Modify: `app/renderer.hpp`
- Modify: `app/renderer.cpp`
- Modify: `app/music_synth.cpp`
- Modify: `app/content_io.cpp`
- Test: `tests/test_app_helpers.cpp`

**Interfaces:**
- Consumes: `effective_solid_count`, `effective_solid`, `sample_solid_top_y`, `sample_solid_slope`, `evaluate_stage_hazard` (`sim/stage.hpp`).
- Produces:
  - `build_unit_wedge_mesh()` (`app/renderer.hpp`).
  - `StageBackdropStyle::{StarshipFleet, NeonHighway, CalderaVolcano, CascadeCanyon}` + 4 curated dark-value multi-hue `StageVisualTheme` palettes.
  - `interpolate_fighter_pose(..., sim::StageId stage_id = sim::StageId::Arena)` with terrain-aware left/right boot slope IK + pivoted Pelvis/Spine hip tilt.
  - Updated `ContentMetadata::defaults()` (12 stage names) & backward-compatible Stage JSON (`solids`, `ledge_count`, `hazards`).

- [ ] **Step 1: Update existing 8-stage assertions & write failing unit tests in `tests/test_app_helpers.cpp`**

1. Update existing hardcoded stage lists/slots in `tests/test_app_helpers.cpp` (`UnslottedStage` slot `8` = `Custom1`; `Spire` JSON roundtrip preserving cavern platforms; `builtins` expanded to all 8 built-in stages for pairwise theme distinction, backdrop depth `front_z <= -9.5f`, dark luminance caps, and `music_track_for_stage`).
2. Add 2 new `EDGECASE_TEST` blocks:
   - `test_terrain_aware_slope_foot_ik_boot_angles_hip_tilt_and_zephyr_safety`:
     - On `StageId::StarshipCruiser` sloped ramp (`solids[1]` dorsal fin, `x = -1.2`, grounded `Idle`, `Walk`, `Run` for `Base`, `Titan`, and short-legged `Zephyr`): left & right boots land on distinct sloped elevations (`foot_r.y > foot_l.y + 0.08f`), both boot `+Y` normals align with the slope normal (`dot > 0.98f`), Pelvis tilts cleanly with child `Spine`/`Chest`/`Head` pivoted rigidly (exact `Pelvis -> Spine` & `Hip -> Knee -> Foot` bone lengths preserved!), `Zephyr`'s hips remain strictly above both feet, and flat `StageId::Arena` keeps `foot.rot[4] >= 0.999f`.
   - `test_unit_wedge_mesh_and_multi_solid_stage_json_roundtrip_plus_legacy`:
     - `build_unit_wedge_mesh()` has non-empty finite vertices with unit normals and positive outward winding.
     - `serialize_stage_json` / `deserialize_stage_json` round-trips `StarshipCruiser` (`solids`, `ledge_count = 4`, `hazards`) bit-exact; legacy 2-ledge JSON without `solids`/`ledge_count`/`hazards` loads cleanly with `solid_count == 0, ledge_count == 2, hazard_count == 0`.

- [ ] **Step 2: Run build to verify RED**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_app_helpers_tests`
Expected: FAIL (`build_unit_wedge_mesh` / new `StageBackdropStyle` / `stage_id` parameter missing).

- [ ] **Step 3: Implement `build_unit_wedge_mesh`, 4 multi-hue themes/backdrops, sloped solid + hazard rendering, terrain-aware Foot-IK, music mapping & Stage JSON**

- Implement `build_unit_wedge_mesh()` and upload `unit_wedge_` in `TelemetryRenderer::init()`.
- Add 4 dark multi-hue `StageVisualTheme` + `StageBackdropStyle` entries (`StarshipFleet`, `NeonHighway`, `CalderaVolcano`, `CascadeCanyon`), verifying all pairwise distances, luminance caps, and `front_z <= -9.5f`.
- Render multi-solid sloped decks (thin-block-safe Y-sheared top cap + flat base slab + Y-rotated `det > 0` wedge), `l < min(stage.ledge_count, kMaxLedges)` ledge caps, multi-solid airborne ground drop-line, and animated 3D hazard visuals & warning telegraphs (calm dormant props when `hazards_enabled == 0u`).
- Upgrade `apply_grounded_foot_ik` with per-foot slope sampling, short-leg-safe drop clamping, pivoted `Pelvis`/`Spine` hip tilt, slope-normal boot rotation, and per-foot non-planted Walk/Run ground clamping.
- Update `music_track_for_stage`, `ContentMetadata::defaults()` (12 stage names, `Spire` -> `"Obsidian Citadel"`), and backward-compatible Stage JSON in `app/content_io.cpp`.

- [ ] **Step 4: Build & run `app_helpers_tests` to verify GREEN**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_app_helpers_tests` then `ctest --test-dir d:\EDGECASE\build -C Debug -R app_helpers_tests --output-on-failure`
Expected: 0 warnings, all tests PASS (`52/52`).

- [ ] **Step 5: Commit Task 4**

`git add app/renderer.hpp app/renderer.cpp app/music_synth.cpp app/content_io.cpp tests/test_app_helpers.cpp`
`git commit -m "feat(visuals): render 8 multi-hue sloped landscapes, 3D hazards, and terrain-aware slope foot-IK"`

---

### Task 5: Local / Online / Lab / Studio UI Hazard Toggles, 12-Stage Picker & Full 4-Config Verification Gate

**Files:**
- Modify: `app/debug_ui.hpp`
- Modify: `app/debug_ui.cpp`
- Modify: `app/game_ui.cpp`
- Modify: `app/online_ui.hpp`
- Modify: `app/online_ui.cpp`
- Modify: `app/main.cpp`

**Interfaces:**
- Consumes: `SessionController::set_hazards_enabled`/`hazards_enabled`, `stage_has_hazards` (`sim/stage.hpp`), `OnlineClient::create_room`/`update_room_settings` with `hazards_enabled`.

- [ ] **Step 1: Wire UI hazard toggles, 12-stage pickers, Studio multi-solid safety & `LedgeClimb` telemetry**

- `app/debug_ui.hpp`: add `bool local_hazards_enabled{true};` to `LabUiState`.
- `app/game_ui.cpp` (`draw_local_setup_screen`): add compact `STAGE HAZARDS: ON / OFF` toggle pill (showing subtle `"NO HAZARDS ON THIS STAGE"` hint when a pure stage is selected), fit 12 stage pills cleanly (`4x3`) at 720p, and pass `session.set_hazards_enabled(ui.local_hazards_enabled)` on `FIGHT!` and live preview changes.
- `app/debug_ui.cpp`:
  - Session Drawer: add `Stage Hazards` checkbox syncing `ui.local_hazards_enabled` & `session.set_hazards_enabled(...)` + `reset_match`.
  - Studio Stage Tab: when `edit_st.solid_count > 0`, disable flat `Floor` sliders with a clear `"Multi-solid sloped stage (envelope read-only)"` label so `studio_auto_sync_ledges` never detaches ledges; fix `"Platforms (0-6)"`; loop manual ledges `l < min(edit_st.ledge_count, kMaxLedges)` with accurate directional labels (`Ledge #N (Left/Right)`).
  - Live Telemetry: gate `move_id_name(f.active_move_id)` on `Attack`/`LedgeAttack`/`Grab`/`Landing`, printing `"Ledge #N"` during `LedgeClimb`.
- `app/online_ui.{hpp,cpp}`:
  - Add `bool create_hazards_enabled{true}; bool create_hazards_manual{false};` to `OnlineUiState`.
  - In Create Room: compute `display_ranked = can_rank && ui.online.create_ranked`; if `!create_hazards_manual`, auto-sync `create_hazards_enabled = !display_ranked` (Ranked -> OFF by default, Casual/Guest -> ON by default!); clicking the `Stage Hazards` checkbox sets `create_hazards_manual = true` so host choice always sticks.
  - In Open Games Room Cards: display compact `HAZARDS` / `NO HAZARDS` pill badge.
  - In Ready Room: host can toggle `Stage Hazards` (sending `update_room_settings(..., hazards)`), non-host summary displays `Hazards: ON/OFF`, and `MatchStart` passes `ms.hazards_enabled != 0u` into `OnlineMatchParams::hazards_enabled`.

- [ ] **Step 2: Run Full 4-Config Verification Gate, CTest, GPU Smoke & Brand Hygiene Check**

Run in PowerShell:
1. `Debug STUDIO=ON`: `cmake --build d:\EDGECASE\build --config Debug --parallel` (0 warnings) + `ctest --test-dir d:\EDGECASE\build -C Debug --output-on-failure` (`8/8` PASS)
2. `Release STUDIO=ON`: `cmake --build d:\EDGECASE\build --config Release --parallel` (0 warnings) + `ctest --test-dir d:\EDGECASE\build -C Release --output-on-failure` (`8/8` PASS) + `d:\EDGECASE\build\Release\edgecase_app.exe --smoke-test-frames 60` (`rollbacks=2 desyncs=0 gl_err=0`)
3. `Release STUDIO=OFF`: `cmake --build d:\EDGECASE\build\player --config Release --target edgecase_app --parallel` (0 warnings) + `d:\EDGECASE\build\player\Release\edgecase_app.exe --smoke-test-frames 60` (`rollbacks=2 desyncs=0 gl_err=0`, matching checksum!)
4. `Release APP=OFF`: `cmake --build d:\EDGECASE\build\server --config Release --parallel` (0 warnings) + `ctest --test-dir d:\EDGECASE\build\server -C Release --output-on-failure` (`7/7` PASS)
5. `APP_BRAND_CLEAN_ZERO_HITS` scan across `sim/`, `net/`, `app/`, and `tests/`.

- [ ] **Step 3: Commit Task 5**

`git add app/debug_ui.hpp app/debug_ui.cpp app/game_ui.cpp app/online_ui.hpp app/online_ui.cpp app/main.cpp`
`git commit -m "feat(ui): wire 12-stage pickers and Stage Hazards toggles across Local, Lab, and Online lobbies"`

---

## Self-Review Check
- **Spec coverage:** Every item in Spec §3.1–§3.6 (12-stage roster with 4 pure non-hazard stages + 4 toggleable novelty hazard stages, exposed-seam sloped multi-solid physics, 4-ledge `LedgeClimb`, `WaterfallCurrent` + `PendingHit` damaging hazards with `hl + 16u` escape invuln, Protocol v3 `hazards_enabled` sync, `unit_wedge_` + Y-sheared caps, 4 dark multi-hue themes/backdrops, pivoted terrain-aware slope Foot-IK with Zephyr short-leg cap, backward-compatible Stage JSON, and Local/Lab/Online hazard UI toggles) is mapped directly to Tasks 1–5.
- **Builder-check resolutions:** All 5 blockers and all 5 important edge cases surfaced by the `pro` builder-check are explicitly built into the plan tasks and pinned by unit tests.

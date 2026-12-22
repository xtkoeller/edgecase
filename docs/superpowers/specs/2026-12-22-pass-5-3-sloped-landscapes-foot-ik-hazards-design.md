# Pass 5.3 — Diverse Sloped/Multi-Deck Landscapes, Terrain-Aware Foot-IK & Toggleable Stage Hazards Design Spec

*(Updated with Senior Architecture Builder-Check Resolutions)*

## 1. Goal & Motivation
Expand Edgecase's stage lineup from 4 flat single-slab decks to **8 distinct built-in multi-hue landscapes + 4 Custom slots (`kStageCount = 12`)**, split evenly between **4 pure non-hazard stages** (including an upgraded castle stage with an enclosed cavernous fighting chamber below) and **4 novelty hazard stages** (`Starship Cruiser`, `Neon Overpass`, `Caldera Forge`, `Cascade Gorge`) with a deterministic **`Stage Hazards: ON / OFF`** toggle across Local Setup, Training Lab, and Online Lobbies (default ON for Local & Casual Online, default OFF for Ranked Online, always freely toggleable). Upgrade deterministic terrain physics to support sloped multi-solid geometry, ceilings, walls, and up to 4 ledges (`kMaxLedges = 4`), and upgrade procedural grounded Foot-IK so boots independently conform to slope angles with subtle pivoted hip tilt.

## 2. Scope & Non-Goals
- **In Scope:**
  - `sim/`: `kStageCount = 12`, `kMaxSolidBlocks = 6`, `kMaxPlatforms = 6`, `kMaxLedges = 4`, `kMaxStageHazards = 4`, `SolidBlockDef`, `StageHazardDef`, deterministic `StageState::hazards_enabled`, exposed-seam multi-solid sloped ground/wall/ceiling physics, 4-ledge `LedgeClimb`, safe multi-island spawn sampling, deterministic stage hazards (`PassingVehicle`, `LavaZone`, `MagmaGeyser`, `WaterfallCurrent`, `ThrusterBlast`), updated `sanitize_stage_def` + `checksum_rules`.
  - `net/`: Protocol bump `kProtocolVersion = 2 -> 3` carrying `hazards_enabled` across `CreateRoomReqMsg`, `RoomSettingsReqMsg`, `RoomSummary`, `RoomSnapshotMsg`, `MatchStartMsg`, `OnlineServer`, and `OnlineClient`.
  - `app/`: Static `unit_wedge_` mesh + Y-sheared top-cap multi-solid sloped rendering, 4 new dark-value multi-hue `StageVisualTheme` + `StageBackdropStyle` entries, animated 3D hazard visuals + warning telegraphs, terrain-aware independent left/right boot slope Foot-IK + pivoted Pelvis/Spine hip tilt (`app/renderer.cpp`), hazard toggle in Local Setup / Training Lab / Online Create Room / Online Ready Room, updated `ContentMetadata::defaults()` & backward-compatible Stage JSON (`solids`, `ledge_count`, `hazards`), and stage music mapping.
- **Non-Goals (Deferred to Pass 5.4 / Later):**
  - Moving solid platforms/elevators (solid terrain remains static deterministic geometry; motion is expressed via hazards & backdrops).
  - Expanding `kCharacterCount` to 12, signature specials, reflector, or inhale/copy (Pass 5.4).
  - Arbitrary multi-solid vertex sculpting inside Studio Stage Tab (Studio Stage Tab preserves loaded/cloned multi-solid blocks and disables legacy flat `Floor` sliders when `solid_count > 0`).

## 3. Architecture & Data Model

### 3.1 `StageState` & `GameState` (`sim/state.hpp`)
- Raise `kMaxLedges` from `2` to `4`.
- Extend `StageState` (12-byte POD, `has_unique_object_representations_v == true`):
  ```cpp
  struct StageState {
      uint32_t stage_timer{0};
      uint8_t stage_id{0};
      uint8_t hazards_enabled{1};
      std::array<uint8_t, 2> _pad{0, 0};
      std::array<int8_t, kMaxLedges> ledge_occupant{-1, -1, -1, -1};
      [[nodiscard]] constexpr bool operator==(const StageState&) const noexcept = default;
  };
  static_assert(sizeof(StageState) == 12);
  static_assert(sizeof(GameState) == 816);
  ```
- `sizeof(FighterState)` remains **68 bytes** unchanged.
- `init_game_state` adds optional `bool hazards_enabled = true` on the `StageId` overload (keeping existing callers source-compatible).
- `StageId::Arena` keeps `solid_count = 0`, `ledge_count = 2`, `hazard_count = 0`, and identical coordinates; `GameState` checksum updates cleanly once for the 816-byte POD layout.

### 3.2 `StageDef`, Multi-Solid Slopes & Hazards (`sim/stage.hpp`, `sim/rules.hpp`)
- `StageId` (`kStageCount = 12`):
  - **4 Pure Non-Hazard Stages:**
    - `0: Arena` (`"Arena"` — Forge Tri-Deck, classic symmetric)
    - `1: Dreamscape` (`"Dreamscape"` — Skyward Sanctuary, wide airy sky isle)
    - `2: FinalGrid` (`"Final Grid"` — Hexgrid Core, flat competitive deck)
    - `3: Spire` (`"Obsidian Citadel"` — sloped castle battlements + **enclosed cavernous chamber below**, 4 platforms including mid-cavern platform, 4 ledges — **no hazards**)
  - **4 Novelty Hazard Stages (playable with or without hazards):**
    - `4: StarshipCruiser` (`"Starship Cruiser"` — two main solid decks + uneven deck + dorsal fin hook cliff, 4 ledges, **Aft Thruster Plasma Exhaust**)
    - `5: NeonOverpass` (`"Neon Overpass"` — sloped ramps + expressway + elevated safe catwalks, **dual-lane Hover-Train / Cyber-Car**)
    - `6: CalderaForge` (`"Caldera Forge"` — twin sloped volcanic islands + sunken magma pit, **Lava Trench + Magma Geyser**)
    - `7: CascadeGorge` (`"Cascade Gorge"` — asymmetric sloped canyon cliffs + mossy gorge boulder + 4 outer/inner cliff ledges, **Hydro-Waterfall Current & Surge**)
  - **4 Custom Slots:** `8..11: Custom1..Custom4`.
- `SolidBlockDef` (`kMaxSolidBlocks = 6`, 24 bytes, zero implicit padding):
  ```cpp
  struct SolidBlockDef {
      Fixed32 x_min{};
      Fixed32 x_max{};
      Fixed32 top_y_left{};
      Fixed32 top_y_right{};
      Fixed32 bottom_y{};
      uint8_t style_hint{0u};  // 0=Deck, 1=HullFin, 2=StoneArch, 3=Basalt, 4=Overpass, 5=Canyon
      std::array<uint8_t, 3> _pad{0, 0, 0};
  };
  ```
- `StageHazardDef` (`kMaxStageHazards = 4`, 52 bytes, zero implicit padding):
  ```cpp
  enum class HazardKind : uint8_t {
      None = 0,
      PassingVehicle = 1,
      LavaZone = 2,
      MagmaGeyser = 3,
      WaterfallCurrent = 4,
      ThrusterBlast = 5,
  };

  struct StageHazardDef {
      HazardKind kind{HazardKind::None};
      int8_t dir_x{1};
      uint8_t unblockable{1u};
      uint8_t _pad{0u};
      Fixed32 x_min{};
      Fixed32 x_max{};
      Fixed32 y_min{};
      Fixed32 y_max{};
      uint16_t period_frames{360u};
      uint16_t warning_frames{90u};
      uint16_t active_frames{60u};
      uint16_t phase_offset{0u};
      Fixed32 damage{};
      Fixed32 kb_base{};
      Fixed32 kb_scaling{};
      Angle16 launch_angle{degrees_to_bam(65)};
      uint16_t _pad_ang{0u};
      Fixed32 push_x{};
      Fixed32 push_y{};
  };
  ```
- `StageDef` adds `solids[6]`, `solid_count`, `ledge_count` (default `2`), `hazards[4]`, `hazard_count`, and raises `kMaxPlatforms` to `6`. All multi-solid stages still populate `floor_x_min/max/floor_y/bottom_y` with their outer structural envelope for camera/audio/bounds compatibility.
- **Shared Pure Helpers in `sim/stage.hpp`:**
  - `effective_solid_count(stage)` / `effective_solid(stage, idx)` (synthesizes 1 flat solid from `floor_*` when `solid_count == 0`).
  - `sample_solid_top_y(blk, x)` (exact int64 Q16.16 interpolation clamped to `[x_min, x_max]`, guarded against `x_max <= x_min`).
  - `sample_solid_slope(blk)` (`(top_y_right - top_y_left) / (x_max - x_min)`, returning `0` if `x_max <= x_min`).
  - `stage_has_hazards(stage)` (`hazard_count > 0` with at least one `kind != None`).
  - `is_solid_wall_exposed(stage, solid_idx, bool right_face)`: *(Builder-Check Resolution)* returns `false` if another effective solid block shares that exact X seam (within `0.05` units) and overlaps its `[bottom_y, top_y_at_seam]` vertical span — eliminating internal seam ping-pong and phantom walls on adjacent solid blocks (`Obsidian Citadel` bridge/ramparts, `Starship Cruiser` hull/fin, `Neon Overpass` ramps)!
  - `evaluate_stage_hazard(const StageHazardDef& h, uint32_t stage_timer)` -> `HazardRuntimeState` (`HazardPhase::Dormant / Warning / Active`, `cur_x_min/max`, `cur_y_min/max`, `progress` in `[0, 1]`; guarded cleanly against `period_frames == 0` or `active_frames == 0` so divide/mod-by-zero is impossible).
  - `sample_stage_spawn_pos(stage, slot_idx, player_count)`: computes evenly distributed `ideal_x`; probes solid blocks (skipping any block overlapping a `LavaZone` hazard) and falls back deterministically to the nearest safe solid top (even left/right island balance on `CalderaForge` and `CascadeGorge`).
- **`sanitize_stage_def` & `checksum_rules` (`sim/rules.hpp` — Builder-Check Resolution):**
  - Sanitize `solid_count <= kMaxSolidBlocks`; for each solid enforce `x_max >= x_min + 0.5`, `top_y_left/right` in `[-20, 20]`, `bottom_y <= min(top_y_left, top_y_right) - 0.5`, `style_hint <= 5`; zero unused slots.
  - Compute union solid envelope `(env_x_min, env_x_max, env_top_min, env_top_max, env_bot_min)` across `effective_solid` blocks.
  - Platform `pl.y` lower clamp uses `(solid_count > 0 ? env_top_min : floor_y) + 0.5` so cavern platforms below `y = 0` in `Obsidian Citadel` are preserved cleanly!
  - Sanitize `ledge_count <= kMaxLedges`, clamp `ld.stand_pos.x` to `[env_x_min, env_x_max]`, and zero unused `ledges[ledge_count..kMaxLedges-1]`.
  - Sanitize `hazard_count <= kMaxStageHazards`; enforce `x_max >= x_min`, `y_max >= y_min`, `dir_x in {-1, 1}`, `unblockable in {0, 1}`, and for periodic hazards (`period_frames > 0`): `active_frames >= 1`, `period_frames >= max(1, warning_frames + active_frames)`; zero unused hazard slots.
  - Clamp `respawn_pos.x` inside `[env_x_min + 1, env_x_max - 1]` and `respawn_pos.y` inside `[env_top_max + 2, blast_y_max - 2]`.
  - Mix `solid_count`, `solids`, `ledge_count`, `hazards`, `hazard_count` into `checksum_rules`.

### 3.3 Multi-Solid Sloped Terrain, 4-Ledge & Hazard Physics (`sim/physics.cpp`, `sim/combat.cpp`)
1. **Grounded Slope Tracking & Cliff Wall Blocking (`sim/physics.cpp`):**
   - Grounded fighters check blocking **exposed** vertical side-wall faces on any solid block whose `top_at_edge > f.pos.y + 0.60` and `bottom_y < f.pos.y + def.ecb_height`: clamp `f.pos.x` to the wall face and zero inward `vel.x`.
   - Support resolution checks pass-through platforms (within `±0.15` Y when `drop_through_timer == 0`) AND all `effective_solid` blocks containing `f.pos.x` whose `sample_solid_top_y(blk, f.pos.x)` lies within `[f.pos.y - 0.65, f.pos.y + 0.55]`. Closest valid block snaps `f.pos.y = surf_y` (preferring highest on ties).
   - Grounded pushbox resolves the continuous horizontal span of connected solids supporting `f` (updating `f.pos.y` onto the sloped surface after pushing).
2. **Airborne Sloped Landing, Exposed-Wall & Ceiling Bounces (`resolve_stage_collision` — Builder-Check Resolution):**
   - Pass-through platforms checked first (highest crossed wins).
   - Solid sloped tops checked across all `effective_solid` blocks with strict entry rules:
     - Fighter must have `f.pos.x` inside `[blk.x_min, blk.x_max]` (or interpolate crossing X inside `[blk.x_min, blk.x_max]` when `total_vy <= 0`).
     - Require EITHER `total_vy <= 0 && prev_pos.y >= top_y_prev - 0.05 && f.pos.y <= top_y_curr` OR (`total_vy <= 0.05 && prev_pos.x >= blk.x_min && prev_pos.x <= blk.x_max && prev_pos.y >= top_y_prev && f.pos.y <= top_y_curr`). This guarantees a fighter jumping upward on a steep ramp never snaps back down AND approaching a vertical cliff edge from outside never warps onto the top!
     - On `Hitstun` bounce: compute unit surface normal `n = (-slope, 1) / sqrt(1 + slope^2)` in Q16.16 (exact `(0, 1)` when `slope == 0`); if `dot(knockback_vel, n) < -bounce_min`, reflect `knockback_vel` off `n` scaled by `restitution` along normal and zero `vel.y`.
   - Solid underside ceilings & **exposed** side walls run 2 relaxation passes across all `effective_solid` blocks, skipping vertical side-wall faces where `!is_solid_wall_exposed(stage, s, right_face)` so internal seams never ping-pong!
   - `apply_hitlag_sdi` clamps against sloped tops, ceilings, AND exposed side walls of all `effective_solid` blocks; `step_projectiles` stops on all `effective_solid` blocks via `sample_solid_top_y`.
3. **4-Ledge Grab & Climb (`sim/physics.cpp`):**
   - `try_grab_ledge` iterates `l < min(stage.ledge_count, kMaxLedges)`.
   - `LedgeHang -> LedgeClimb` saves `ledge_idx` in `f.active_move_id` right after `set_state(f, ActionState::LedgeClimb)` (after `release_ledge`).
   - `LedgeClimb` guards `stage.ledge_count > 0u` (falling back to `Idle` if 0), indexes `min(f.active_move_id, stage.ledge_count - 1)`, and clears `active_move_id` automatically on transitioning to `Idle`.
4. **Deterministic Stage Hazards (`sim/physics.cpp` + `sim/combat.cpp` — Builder-Check Resolutions):**
   - `WaterfallCurrent` applies inside the non-pinned integration block in `step_physics_pre_combat` (strictly skipping `Inactive`, `Respawn`, `LedgeHang`, `LedgeClimb`, `Grabbed`, `Hitlag`, and grounded fighters) when `state.stage.hazards_enabled != 0u`, clamping `f.vel.y` to `-fast_fall_speed` (if `fast_falling != 0`) or `-max_fall_speed` so recovery remains fair.
   - Damaging hazards (`PassingVehicle`, `LavaZone`, `MagmaGeyser`, `ThrusterBlast`) run inside `step_combat` right before applying `pending[]`, routing into the **exact existing `PendingHit` pipeline** (`attacker = -1, projectile_slot = -1`, skipping fighters already hit by a fighter hitbox or with `invuln_frames > 0`, `Respawn`, `Inactive`).
   - For damaging hazard hits (`hit.attacker < 0` in Case C, never on shield block Case B), grant `def_f.invuln_frames = max(def_f.invuln_frames, hl + 16u)` so fighters have a full `16f` post-hitlag escape window out of lava/geysers/trains!

### 3.4 Terrain-Aware Slope Foot-IK & Pivoted Hip Tilt (`app/renderer.{hpp,cpp}`)
- Extend `interpolate_fighter_pose(...)` with optional `sim::StageId stage_id = sim::StageId::Arena` (source-compatible default; `TelemetryRenderer::render` passes `state.stage.stage_id`).
- Inside `apply_grounded_foot_ik(pose, curr, rules, stage)` *(Builder-Check Resolutions)*:
  - Sample `(foot_y_l, slope_l)` at `target_l.x` and `(foot_y_r, slope_r)` at `target_r.x` from the supporting solid block (only when grounded on a sloped solid; flat solids and platforms yield `slope == 0` -> 100% identical flat-ground parity!).
  - Cap per-foot height delta and `upper_y_drop` safely against character leg length (`max_leg = min(l1_l + l2_l, l1_r + l2_r)`, `foot_delta` clamped to `[-0.32f * max_leg, +0.32f * max_leg]`) so even short-legged fighters (`Zephyr`) never sink their hips below the uphill boot!
  - On sloped ground (`|avg_slope| > 1e-4f`):
    - Apply subtle hip roll tilt `tilt_rad = clamp(atan(avg_slope) * 0.38f, -0.24f, +0.24f)` by **pivoting `Spine..Extra` world `.pos` and `.rot` cleanly around `Pelvis.pos`** (and counter-tilting `Chest..HandR` by `-0.25f * tilt_rad` around `Spine.pos`) BEFORE running 2-bone leg IK — zero detached torso/joints!
    - Align each planted boot's local `+Y` to its sampled surface normal `norm(-slope, 1, 0)`.
    - In the non-planted branch (`Walk`, `Run`, grounded `Attack`s), test each foot against its own `(foot_y_l, foot_y_r)` and level resting soles to `(normal_l, normal_r)` so uphill boots never clip into slopes!

### 3.5 Multi-Hue Themes, Sloped Wedge Rendering & Hazard Visuals (`app/renderer.{hpp,cpp}`, `app/music_synth.cpp`)
- Add `build_unit_wedge_mesh()` (`x,y,z in [-0.5, 0.5]`, flat bottom `-0.5`, right-triangle slope rising from `(-0.5, -0.5)` to `(+0.5, +0.5)` with outward unit normals) uploaded once at `TelemetryRenderer::init()`.
- Render every `effective_solid` block with:
  - Flush Y-sheared top armored cap (`cap_h = min(0.34f, max(0.0f, min_top - bottom_y) * 0.5f)` — thin-block safe! `kSolidVS` already uses `transpose(inverse(uModel))` for exact normals!),
  - Flat underside slab `[bottom_y, min_top - cap_h]` (skipped when `<= 1e-4f`),
  - Exact sloped `unit_wedge_` filling `[min_top - cap_h, max_top - cap_h]` (rotated `180°` around Y when `top_y_left > top_y_right` so `det(uModel) > 0` and CCW winding is preserved!),
  - Luminous top rail & sloped perimeter edges,
  - Glowing ledge caps looped strictly over `l < min(stage.ledge_count, kMaxLedges)` (zero phantom ledge caps!),
  - Airborne vertical ground drop-line sampling all `effective_solid` sloped tops and platforms!
- Add 4 curated dark-value multi-hue `StageVisualTheme` + `StageBackdropStyle` entries (`StarshipFleet`, `NeonHighway`, `CalderaVolcano`, `CascadeCanyon`), verifying `deck_lum <= 0.055`, `plat_lum <= 0.085`, `L1(under_base, deck_base) > 0.04`, `L1(accent_micro, deck_rim) > 0.35`, all pairwise inter-stage distances, backdrop `emissive <= 0.34`, `fog_weight >= 0.72`, `front_z <= -9.5f`.
- Render animated 3D hazard visuals + warning telegraphs when `state.stage.hazards_enabled != 0u`, and calm dormant architectural props when `0u`.
- Map new stages cleanly in `music_track_for_stage` (`StarshipCruiser -> HexgridOverdrive`, `NeonOverpass -> NeonDrift`, `CalderaForge -> ForgePulse`, `CascadeGorge -> CitadelSurge`, `Custom1..4 -> CircuitBit`).

### 3.6 Network Protocol v3, Legacy Callers & UI Hazard Toggle (`net/`, `app/`)
- Bump `net::kProtocolVersion = 3u`, adding `uint8_t hazards_enabled{1u};` to `RoomSummary`, `CreateRoomReqMsg`, `RoomSettingsReqMsg`, `RoomSnapshotMsg`, `MatchStartMsg`, `OnlineServer::RoomRecord`, and `OnlineMatchParams` (preserving `hazards_enabled` in legacy `OnlineClient::update_room_settings` overload). Server accepts both `ranked=1, hazards=0` and `ranked=1, hazards=1` so hosts can always toggle freely; UI defaults Ranked Create Room to Hazards OFF and Casual Create Room to Hazards ON (derived from `display_ranked = can_rank && ui.online.create_ranked` so guests default to Hazards ON for Casual!).
- Update legacy `floor_*` callers: `SessionController::rebuild_move_preview_state` (spawns via `sample_stage_spawn_pos` with `hazards_enabled = false`), `SessionController::reset_dummy` (spawns via `sample_stage_spawn_pos`), `DummyDriver` (`UpSpecialRecover` checks lowest nearby solid instead of flat `floor_y`), `debug_ui.cpp` (Stage Tab hides/guards flat Floor sliders when `solid_count > 0`, updates `"Platforms (0-6)"`, loops `l < ledge_count` with accurate labels, and gates `active_move_id` telemetry print on `Attack`/`LedgeAttack`/`Grab`/`Landing` while printing `"Ledge #N"` in `LedgeClimb`).
- Stage JSON (`app/content_io.cpp`): optional `solids`, `ledge_count`, `hazards` arrays (legacy 2-ledge JSON without `solids`/`ledge_count`/`hazards` sets `solid_count = 0, ledge_count = parsed_ledge_count, hazard_count = 0` cleanly). Expand `ContentMetadata::defaults()` to all 12 names.
- Local Setup (`app/game_ui.cpp`): add `STAGE HAZARDS` toggle pill (`ON / OFF`) and clean 12-stage compact grid (`4x3`, fitting comfortably at 720p for 2–6P).

## 4. Verification Plan
1. Strict TDD across `tests/test_foundation.cpp`, `tests/test_rules_and_di.cpp`, `tests/test_combat_and_physics.cpp`, `tests/test_online.cpp`, `tests/test_lab_logic.cpp`, and `tests/test_app_helpers.cpp` (including updating all existing `kStageCount == 8`, `sizeof(GameState) == 812`, `StageState::_pad`, `StageId::Spire`, and `UnslottedStage` slot-4 assertions cleanly).
2. Full 4-config build/CTest/GPU smoke gate (`Debug STUDIO=ON`, `Release STUDIO=ON`, `Release STUDIO=OFF`, `Release APP=OFF`, 0 warnings, `8/8` CTest PASS, GPU smoke `rollbacks=2 desyncs=0 gl_err=0`, `APP_BRAND_CLEAN_ZERO_HITS`).
3. Fresh `pro` whole-branch review + ONE TDD fix pass before merge.

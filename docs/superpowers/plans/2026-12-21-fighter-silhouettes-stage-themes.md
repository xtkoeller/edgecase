# Edgecase Fighter Silhouettes & Stage Visual Identity Pass Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Replace uniform stick-figure fighter visuals and identical blue stage blocks with 5 distinct procedural 3D fighter archetype silhouettes, 4 distinct built-in stage visual themes (+ blueprint custom theme), and instant Studio `Stage Slot` live viewport preview.

**Architecture:** Expose deterministic, pure-C++ `FighterSilhouetteSpec`, `StageVisualTheme`, and outward-winding `build_unit_taper_mesh()` in `app/renderer.{hpp,cpp}` so they are unit-tested without an OpenGL context, then render archetype-specific torsos, armor, heads, limbs, hands, feet, and stage architectures inside `TelemetryRenderer::render(...)`. Update `app/debug_ui.cpp` so switching `Stage Slot` in Content Studio immediately previews that stage in the live viewport.

**Tech Stack:** C++20, OpenGL 3.3 Core, Dear ImGui `v1.91.9b`, SDL3 `release-3.2.30`, CMake/CTest.

**Spec:** [2026-12-21-fighter-silhouettes-stage-themes-design.md](file:///d:/EDGECASE/docs/superpowers/specs/2026-12-21-fighter-silhouettes-stage-themes-design.md)

## Global Constraints

- `sim/` MUST remain completely untouched (`HYGIENE_CLEAN`).
- Zero new third-party dependencies.
- All 4 CMake configurations (`Debug Studio`, `Release Studio`, `Release STUDIO=OFF`, `Release APP=OFF`) MUST compile with **0 warnings** under MSVC `/W4 /permissive- /utf-8` (portable to GCC/Clang `-Wall -Wextra -Wpedantic`).
- `--smoke-test-frames 60` MUST exit `0` with bit-exact `chk=0x982B3902D5DF46CE`, `rollbacks=2`, `desyncs=0`, `gl_err=0` across Debug Studio, Release Studio, and Release Player Client.

## Review Focus

1. **Outward CCW mesh winding & normals:** The new `build_unit_taper_mesh()` convex frustum MUST pass strict outward-winding & normal verification on every triangle so back-face culling and Fresnel rim lighting never invert (pinned in Task 1).
2. **Distinct archetype silhouette contrast & custom-slot inheritance:** All 5 `sim::AnimStyle` silhouettes MUST differ materially in chest bulk, limb thickness, hand/fist size, foot size, and head/accessory flags (Titan massive fists/chest, Zephyr oversized round shoes + spherical core, Striker tall lean greaves + fin, Blitz ears + tail, Vanguard balanced armor) with no NaN/zero scales (pinned in Task 1).
3. **Distinct stage visual themes across all 8 slots:** Built-in stages `Arena`, `Dreamscape`, `FinalGrid`, and `Spire` MUST have pairwise-distinct clear/deck/platform palettes and underside architecture styles, and `Custom1–4` MUST cleanly map to the blueprint theme without out-of-bounds indexing (pinned in Task 1).
4. **Live Studio `Stage Slot` switching & online/preview safety:** Changing `Stage Slot` in Content Studio MUST call `exit_move_preview`, `session.set_stage`, and `session.reset_match` only outside `OnlineMatch` without leaving stale stage references or leaking preview mode (pinned in Task 2).
5. **Zero `sim/` edits & 4-config build/smoke parity:** Debug Studio, Release Studio, Release `STUDIO=OFF`, and Release `APP=OFF` must compile with 0 warnings, `8/8` CTest + `online_tests` + all 3 GPU smoke tests (`chk=0x982B3902D5DF46CE`, `gl_err=0`, `desyncs=0`) must pass, and `sim/` must stay `HYGIENE_CLEAN` (pinned in Task 2).

---

### Task 1: Procedural Fighter Silhouettes, Taper Mesh & Stage Visual Themes (`app/renderer`)

**Files:**
- Modify: `app/renderer.hpp`, `app/renderer.cpp`, `tests/test_app_helpers.cpp`

**Interfaces:**
- Consumes: `sim::AnimStyle`, `sim::StageId`, `sim::CharacterDef`, `sim::StageDef`
- Produces (`namespace edgecase::app`):
  - `[[nodiscard]] std::vector<MeshVertex> build_unit_taper_mesh();` (8-sided convex tapered frustum, wider bottom `0.58`, narrower top `0.32`, outward CCW normals)
  - `enum class StageBackdropStyle : uint8_t { ForgeStruts, FloatingIsle, SynthFins, CitadelPillars, BlueprintGrid };`
  - `struct StageVisualTheme` (`clear_color`, `grid_color`, `deck_base`, `deck_rim`, `deck_trim`, `plat_base`, `plat_rim`, `plat_rail`, `ledge_default`, `backdrop_style`)
  - `[[nodiscard]] StageVisualTheme stage_visual_theme_for(sim::StageId id) noexcept;`
  - `enum class HeadAccessory : uint8_t { Crest, SweptFin, TwinEars, RoundBody, HeavyHorns };`
  - `struct FighterSilhouetteSpec` (`torso_rx`, `torso_rz`, `chest_rx`, `chest_rz`, `upper_arm_r`, `forearm_r`, `hand_scale`, `hand_boxy`, `thigh_r`, `shin_r`, `foot_len`, `foot_h`, `foot_w`, `foot_round`, `head_sx`, `head_sy`, `head_sz`, `visor_w`, `visor_h`, `shoulder_pad_scale`, `knee_guard`, `has_tail`, `round_core`, `accessory`)
  - `[[nodiscard]] FighterSilhouetteSpec fighter_silhouette_for(sim::AnimStyle style) noexcept;`

- [ ] **Step 1: Write failing tests in `tests/test_app_helpers.cpp`**

Extend `test_procedural_mesh_outward_winding_and_normals` with `build_unit_taper_mesh()` *(Review Focus #1)*, and add `test_fighter_silhouettes_and_stage_visual_themes` *(Review Focus #2 & #3)* verifying:
1. All 5 `AnimStyle` values return positive, finite proportions with distinct accessories:
   - `Heavy` (Titan) has largest `chest_rx`, `forearm_r`, `hand_scale`, `shoulder_pad_scale`, and `hand_boxy == true`.
   - `Floaty` (Zephyr) has `round_core == true`, `foot_round == true`, largest `foot_len` relative to `upper_arm_r`, and smallest `upper_arm_r`.
   - `Rushdown` (Striker) has `knee_guard == true` and `HeadAccessory::SweptFin`.
   - `Spacie` (Blitz) has `has_tail == true` and `HeadAccessory::TwinEars`.
   - `Balanced` (Vanguard) has `HeadAccessory::Crest` and balanced mid-range proportions.
2. `stage_visual_theme_for` returns pairwise-distinct `backdrop_style` and distinct `deck_base` / `plat_rim` colors for `Arena`, `Dreamscape`, `FinalGrid`, `Spire`, and `BlueprintGrid` for `Custom1..Custom4` (plus safe fallback for out-of-range enum casts).

- [ ] **Step 2: Build `edgecase_app_helpers_tests` to verify RED**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_app_helpers_tests -- /m`
Expected: FAIL (missing `build_unit_taper_mesh`, `fighter_silhouette_for`, `stage_visual_theme_for`).

- [ ] **Step 3: Implement `build_unit_taper_mesh`, `fighter_silhouette_for`, `stage_visual_theme_for`, and upgraded stage & fighter rendering in `app/renderer.hpp/.cpp`**

- Upload `unit_taper_` in `TelemetryRenderer::init()` and free it in `shutdown()`.
- Upgrade stage rendering in `TelemetryRenderer::render(...)`:
  - Apply `StageVisualTheme` clear color, grid lines, deck color & trim, platform tint & rails, and default ledge cap color.
  - Render per-stage architectural underside/accent geometry:
    - `ForgeStruts` (`Arena`): beveled under-chassis + angled industrial support struts + warm orange core rail.
    - `FloatingIsle` (`Dreamscape`): tapered crystalline inverted-frustum cliff body under the deck + glowing emerald underside shards.
    - `SynthFins` (`FinalGrid`): sleek low-profile flat deck + glowing neon wing fins on both flanks + central underside energy keel.
    - `CitadelPillars` (`Spire`): stepped sandstone under-deck + monumental vertical stone support columns + gold trim bands.
    - `BlueprintGrid` (`Custom1–4`): clean technical graphite deck with subtle cyan corner brackets.
- Upgrade fighter rendering in `TelemetryRenderer::render(...)`:
  - Look up `FighterSilhouetteSpec sil = fighter_silhouette_for(def.anim_style)` modulated gently by `bulk`.
  - Draw archetype-distinct body geometry (spherical/ovoid core for `Floaty` Zephyr; massive broad chest + layered shoulder pauldrons + heavy blocky fists & stompy boots for `Heavy` Titan; lean tapered armor + knee/shin greaves + swept helmet fin for `Rushdown` Striker; compact flight jacket + twin head ear/antenna fins + back tail for `Spacie` Blitz; athletic chest + boxy shoulder pads + crested visor helmet for `Balanced` Vanguard).
  - Preserve hitlag flash, invulnerability blink, helpless grey-out, shield bubble, dizzy ring, and Animation Studio onion-skin/gizmo readability.

- [ ] **Step 4: Build & run `app_helpers_tests` to verify GREEN**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_app_helpers_tests -- /m; if ($LASTEXITCODE -eq 0) { ctest --test-dir d:\EDGECASE\build -C Debug -R app_helpers_tests --output-on-failure }`
Expected: PASS, 0 warnings.

- [ ] **Step 5: Commit**

```powershell
git add app/renderer.hpp app/renderer.cpp tests/test_app_helpers.cpp
git commit -m "feat(renderer): add 5 procedural fighter archetype silhouettes and distinct stage visual themes"
```

---

### Task 2: Instant Content Studio `Stage Slot` Live Preview (`app/debug_ui.cpp`) & 4-Config Verification Gate

**Files:**
- Modify: `app/debug_ui.cpp`

**Interfaces:**
- Consumes: Task 1's `TelemetryRenderer` stage themes & fighter silhouettes; `SessionController::set_stage` / `reset_match`
- Produces: Instant live viewport switching when changing `Stage Slot` in Content Studio (outside `OnlineMatch`)

- [ ] **Step 1: Verify Studio `Stage Slot` currently ignores combo return value (`app/debug_ui.cpp:773`)**

Inspect `app/debug_ui.cpp:771-821` and verify `combo_stage_slot("Stage Slot", ui.studio_stage_slot, ui.content_meta)` discards its boolean return value instead of switching the live stage.

- [ ] **Step 2: Wire `Stage Slot` selection change to live stage preview in `app/debug_ui.cpp`**

When `combo_stage_slot("Stage Slot", ui.studio_stage_slot, ui.content_meta)` returns `true`:
- Update `cur_sidx` from the newly selected `ui.studio_stage_slot`.
- Call `exit_move_preview(session, ui);`, `session.set_stage(static_cast<sim::StageId>(cur_sidx));`, and `session.reset_match(session.mode(), session.player_count(), session.starting_stocks());`.
- Keep `Play This Stage` (or relabel `Reload Stage`) for quick resets after editing sliders.
- Also sync `ui.studio_stage_slot` when switching `Stage` from the top `Session & Inputs` dropdown (`debug_ui.cpp:642`) so both dropdowns stay naturally aligned!

- [ ] **Step 3: Full 4-Config Verification Gate (`Debug Studio`, `Release Studio`, `Release STUDIO=OFF`, `Release APP=OFF`) + `sim/` Hygiene**

Run all 4 CMake builds, `8/8` Debug & Release CTest suites, `APP=OFF` `online_tests`, all 3 `--smoke-test-frames 60` GPU runs (`chk=0x982B3902D5DF46CE`, `rollbacks=2`, `desyncs=0`, `gl_err=0`), and `sim/` hygiene scan.
Expected: 0 compiler warnings in all 4 configs; all tests & smoke runs PASS; `HYGIENE_CLEAN`.

- [ ] **Step 4: Commit**

```powershell
git add app/debug_ui.cpp
git commit -m "feat(studio): live-preview stage immediately when switching Stage Slot in Content Studio"
```

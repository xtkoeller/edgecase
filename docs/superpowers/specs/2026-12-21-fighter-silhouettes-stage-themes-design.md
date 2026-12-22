# Edgecase — Fighter Silhouettes & Stage Visual Identity Pass (Short Design)

**Date:** 2026-12-21  
**Base Branch:** `main` (`e0f355c`)  
**Size:** Small change (approved inline before Milestone 3.3)

## Intent & Why
Make every fighter archetype immediately readable at a glance (distinct bulk, torso geometry, shoulder armor, head accents, and hand/foot sizes instead of identical varying-height stick figures) and make switching stages visibly unmistakable in both gameplay and Content Studio.

## Goals, Non-Goals & Anti-Goals
- **Goals:** 5 distinct procedural 3D fighter silhouettes keyed by `sim::AnimStyle` (so custom character slots inherit/select their build), 4 distinct built-in stage visual themes (`Arena`, `Dreamscape`, `FinalGrid`, `Spire`) + blueprint custom theme (`Custom1–4`), and instant live viewport switching when changing `Stage Slot` in Content Studio.
- **Non-Goals:** External `.glb`/`.obj` model importers, PBR textures, or skeletal bone/hurtbox balance edits.
- **Anti-Goals:** Touching `sim/` (`HYGIENE_CLEAN` preserved), breaking `smoke-test-frames 60` (`chk=0x982B3902D5DF46CE`, `gl_err=0`), or breaking `EDGECASE_BUILD_STUDIO=OFF` / `EDGECASE_BUILD_APP=OFF` builds.

## Approaches Considered
1. **Pure procedural silhouettes & stage themes in `app/renderer.{hpp,cpp}` + Studio auto-preview in `app/debug_ui.cpp` *(Selected)*:** Zero external dependencies, zero `sim/` edits, instant compile & deterministic parity.
2. **External `.glb` asset loader:** Rejected — premature before art direction and pulls in third-party asset dependencies before Milestone 3.3.
3. **Editing `sim/` skeleton/hurtbox proportions:** Rejected — alters gameplay balance and determinism.

## Design Summary
- **Procedural Mesh Addition:** Add `build_unit_taper_mesh()` (convex 8-sided tapered frustum with outward CCW normals, verified by unit tests) alongside existing `unit_box_`, `unit_prism_`, `unit_sphere_`, `unit_octa_`.
- **`FighterSilhouetteSpec` (keyed by `sim::AnimStyle`):**
  - `Balanced` (**Vanguard**): Tapered athletic chest plate, boxy shoulder pads, medium gloves & boots, crested visor helmet.
  - `Rushdown` (**Striker**): Tall, lean V-torso, sleek limbs, swept helmet fin, sharp knee/shin greaves & pointed speed boots.
  - `Spacie` (**Blitz**): Compact angular flight jacket, twin head ear/antenna fins, angled visor, slim agile arms, sleek boots & crisp back tail.
  - `Floaty` (**Zephyr**): Plump spherical body core enveloping torso+head with wide glowing visor/eyes, stubby rounded arms & mitt hands, oversized round shoes.
  - `Heavy` (**Titan**): Massive barrel chest, oversized hunched shoulder pauldrons, thick gorilla forearms with giant blocky fists, heavy stompy boots, horned/heavy-browed head.
- **`StageVisualTheme` (keyed by `sim::StageId`):**
  - `Arena`: Obsidian/Signal-Orange forge deck, structural underside struts, warm amber trim & orange-tinted ledges.
  - `Dreamscape`: Emerald/Teal floating island, tapered crystalline underside rock, mint translucent platforms & cool twilight backdrop.
  - `FinalGrid`: Deep Indigo/Violet synth flat deck, glowing neon edge fins, dark-violet grid backdrop.
  - `Spire`: Warm Sandstone/Gold citadel deck, stepped support pillars, amber-gold staggered platforms.
  - `Custom1–4`: Neutral graphite/cyan blueprint deck so user-edited stages stand apart clearly.
- **Studio Stage Live-Preview (`app/debug_ui.cpp`):** Changing `Stage Slot` in Content Studio immediately switches the active stage (`session.set_stage` + `session.reset_match`) whenever not in an `OnlineMatch` (keeping `Play This Stage` as a quick reset button).

## Left to the Builder
- Exact RGB floats, bevel/strut dimensions, and helper decomposition inside `app/renderer.cpp`.

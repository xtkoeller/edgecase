# Edgecase Polish Pass 4.2 — Stylized Cyber-Polygonal Visuals, Animated Shield, VFX & Subtle Moving Backdrops Design

**Date:** 2026-12-22  
**Phase / Milestone:** Phase 4 Polish — Pass 4.2 (of 3: `4.1 Controls/Ledge/Animations` [merged `86d9b52`] -> **`4.2 Stylized Visuals/Shield/VFX/Backdrops`** -> `4.3 Stereo SFX, Robot Announcer & Adaptive Synth Music`)  
**Base Branch:** `main` (`86d9b52`)  
**Approach Selected:** Approach 1 — Procedural Chamfered Cyber-Meshes + Specular/Seam/Fog OpenGL 3.3 Core Shader + Client-Only `VfxSystem` (`app/` only; zero changes to `sim/`)

---

## 1. Intent & Why

Elevate Edgecase's cyber-polygonal look from boilerplate template low-poly boxes into an intentional, sleek, high-contrast *Tron Legacy*-inspired aesthetic — sharp beveled obsidian surfaces, luminous player/stage accent seams, slow atmospheric depth backdrops that never compete with active combat, a genuinely alive energy shield, and tasteful micro-VFX (dust, sparks, trails, KO flares) sprinkled to punctuate movement and impacts without cluttering 6-player matches.

Because all visual polish lives strictly inside `app/`, `sim/` remains 100% untouched: 6-player rollback determinism, `sizeof(FighterState) == 68`, and the `--smoke-test-frames 60` golden simulation checksum (`0x982B3902D5DF46CE`) stay bit-exact.

---

## 2. Goals, Non-Goals & Anti-Goals

### Goals
1. **Procedural Chamfered & Faceted Mesh Library (`app/renderer.{hpp,cpp}`):**
   - Preserve all 5 existing mesh builders (`build_unit_box_mesh`, `build_unit_prism_mesh`, `build_unit_sphere_mesh`, `build_unit_octa_mesh`, `build_unit_taper_mesh`) and add 4 new closed, outward-CCW, unit-normal procedural meshes:
     - `build_chamfer_box_mesh(float bevel = 0.14f)`: 26-face flat-shaded beveled polyhedron (6 inset faces, 12 45°-beveled edge strips, 8 corner triangles) within `[-0.5, +0.5]^3` used for unit-proportion fighter armor, helmets, belts, gauntlets, boots, and distant backdrop monoliths (never stretched wildly across wide stage decks where a 14% X bevel would slope the walking floor).
     - `build_bevel_slab_mesh()`: Sleek flat-top beveled slab within `[-0.5, +0.5]^3` whose **top face at `y = +0.5` spans full width `[-0.5, +0.5]` in X and Z** (so fighters standing anywhere on `[fx0, fx1]` or `[px0, px1]` and ledge caps/top rails sit 100% flush with zero floating gap!) while its lower skirt/underside tapers sharply inward (`x in [-0.43, +0.43], z in [-0.40, +0.40]` at `y = -0.5`). Used for pass-through platforms and the main stage deck's beveled chassis (paired with a thin full-width armored top deck cap flush at `y = fy`).
     - `build_faceted_armor_mesh()`: Sculpted 10-sided tapered torso/armor mesh with subtle raised front chest/crest facet ridge within `[-0.5, +0.5]` height and `~0.5` nominal radius.
     - `build_hex_shield_mesh()`: Crisp 80-triangle flat-shaded subdivided icosahedron (`subdiv = 1`, unit radius `1.0`) for the faceted energy barrier.
   - Apply chamfered/faceted meshes across main stage decks, pass-through platforms, fighter helmets, waist belts, torsos, shoulder pauldrons, gauntlets, visors, and boots, plus subtle glowing accent trim strips along fighter armor seams (preserving all 5 distinct archetype silhouettes, `compute_round_core_layout`, `fighter_hand_draw_scale`, and `fighter_foot_draw_scale` invariants).
2. **Upgraded OpenGL 3.3 Core Solid Shader (`app/renderer.cpp`):**
   - Extend `SolidDraw` with default-initialized material fields:
     - `float spec_strength{0.55f}` — Blinn-Phong directional specular sheen catching beveled edges cleanly.
     - `float emissive{0.0f}` — self-illuminated boost (`0.0..1.0`) for visors, cyber armor trim strips, ledge caps, projectiles, and VFX sparks without needing HDR bloom FBOs.
     - `float fog_weight{0.0f}` — smooth blend toward `uFogColor` (`theme.clear_color`) strictly for deep background geometry (`z <= -8`), keeping active gameplay at `z = 0` razor-sharp and visually separated.
   - Add subtle obsidian hemisphere ambient shading (cool upper zenith fill + subtle stage-tinted lower bounce) alongside dual directional lights and Fresnel rim lighting.
3. **Subtle Deep-Depth Animated Stage Backdrops (`app/renderer.cpp`):**
   - Keep active combat plane (`z in [-1.6, +1.6]`) completely crisp (`fog_weight = 0.0f`).
   - Push background grid to `z = -8.5` with a gentle breathing opacity pulse on major lines, and render slow, low-contrast, fog-blended (`fog_weight = 0.72`) animated geometric depth structures at `z = -14 .. -26` per `StageBackdropStyle`:
     - `ForgeStruts` (Arena): Slow counter-rotating distant chamfered reactor rings + sparse slow-rising ember motes.
     - `FloatingIsle` (Dreamscape): Distant tapered floating crystalline monoliths bobbing out-of-phase + drifting tilted orbital rings.
     - `SynthFins` (FinalGrid): Receding deep synth horizon rings + slowly pulsing violet perimeter light pylons.
     - `CitadelPillars` (Spire): Towering distant silhouette obelisks with slow upward-climbing energy conduit bands.
     - `BlueprintGrid` (Custom 1–4): Clean slowly rotating drafting rings + subtle sweeping scanline beam.
   - Drive animation smoothly from render elapsed time (`dt_sec` accumulated inside `TelemetryRenderer` or passed into `render(...)`, with deterministic `1/60s` step when `smoke_test_frames > 0`).
4. **Animated Faceted Geodesic Shield (`app/renderer.cpp` + `app/vfx.{hpp,cpp}`):**
   - Render shielding fighters with `hex_shield_` translucent faceted shell (`spec_strength = 0.90`, subtle breathing radius `±1.5%`, subtle high-frequency low-HP instability jitter when `hp_ratio < 0.25`), plus two counter-rotating tilted 3D wireframe energy bands orbiting the shield shell.
   - On shield block — detected when `curr.action_state == ActionState::Shield` AND (`curr.shieldstun_frames > prev.shieldstun_frames` OR `(prev.shield_hp - curr.shield_hp) > (rules.physics.shield_drain_per_frame + Fixed32::from_ratio(5, 100))`, cleanly ignoring passive per-frame shield drain!) — trigger a bright expanding block-ripple ring + `6` crisp defensive sparks on the shield surface (`0.22s`).
   - On shield break (`curr.action_state == ActionState::ShieldBreak && prev.action_state != ActionState::ShieldBreak`), spawn a dramatic radial shatter burst (`14` bright amber/white shard sparks + dual expanding shockwave rings).
5. **Tasteful, Zero-Alloc Client-Only `VfxSystem` (`app/vfx.{hpp,cpp}`):**
   - Pure C++ (zero GL/SDL headers; linked in `edgecase_app_core` for headless unit testing in `edgecase_app_helpers_tests`), fixed-capacity pools (`kMaxParticles = 192`, `kMaxRings = 32`, `kMaxKoFlares = 6`, `kMaxTrailPoints = 6` per player × 6 players) — zero per-frame heap allocations.
   - `on_state_step(const sim::GameState& prev, const sim::GameState& curr, const sim::SimRules& rules, const std::array<uint8_t, sim::kMaxPlayers>& color_slots)`:
     - **Footwork dust (muted neutral/stage tint, small & understated):** takeoff jump (`4` puffs), landing (`5` lateral puffs), run/dash burst start (`3` trailing puffs), wavedash / L-cancel landing (`4` crisp accent sparks).
     - **Midair double-jump & dodge rings:** horizontal expanding holo-ring beneath feet on midair jump (`jumps_remaining` decrease while airborne); fast directional burst ring on `AirDodge`, `SpotDodge`, or floor Tech.
     - **Hit impact sparks & shockwave ring:** on defender taking damage (`curr.damage > prev.damage`), spawn `6..12` tapered spark streaks + `1` shockwave ring (or `2` concentric rings on heavy hits `>= 12%` damage) at defender chest, scaled by hit damage/knockback.
     - **KO blast-zone flare:** triggered on `(prev.active != 0u && curr.active == 0u)` OR `(curr.stocks < prev.stocks)` OR `(curr.action_state == ActionState::Respawn && prev.action_state != ActionState::Respawn)`. Computes KO reference point `ko_ref = (curr.active == 0u) ? curr.pos : (prev.pos + prev.vel + prev.knockback_vel)` (handling both last-stock `Inactive` KOs where `curr.pos` remains past the boundary and non-final-stock `Respawn` KOs where `curr.pos` has already teleported to `stage.respawn_pos`). Picks the crossed (or nearest) blast edge in `{blast_x_min, blast_x_max, blast_y_min, blast_y_max}`, clamps the tangential coordinate inside the blast box, and fires an inward directional energy pillar + shockwave ring (`0.45s`) in the KO'd fighter's accent color.
     - **Active-attack limb trails:** ONLY during `ActionState::Attack` / `ActionState::LedgeAttack` on frames inside the move's active non-grab hitbox window (`start_frame <= state_frame <= end_frame`), sample the hitbox bone's world position into the fighter's 6-point trail ring and render as a sleek fading translucent ribbon + edge line in the fighter's accent color. Trails fade out over `0.10s` after the active window ends and clear immediately on teleport/respawn/reset.
   - `tick(float dt_sec)`: advances particle physics (drag + subtle gravity on dust, zero gravity on energy sparks), ring expansion, KO flare decay, and trail fade smoothly at 60–240+ Hz. Clamps non-finite / negative `dt_sec` safely to `[0, 0.05]`.
   - **Pause & Lab Frame-Step Behavior (`app/main.cpp`):**
     - `vfx.tick(dt)` runs only while `!session.is_paused()` so pausing in Training/Lab freezes hit sparks, shockwaves, shield ripples, and active attack trails cleanly on-screen for motion-design inspection!
     - Single-stepping forward (`F3` / `req_step_fwd`) invokes `vfx.on_state_step(prev_before_step, session.state(), ...)` + `vfx.tick(kFixedDt)` so sparks & trails step frame-by-frame. Stepping backward (`F4` / `req_step_back`), resetting, switching stages/modes, or entering Animation Studio preview calls `vfx.clear()`.
     - Ambient backdrop `anim_time_sec` advances smoothly with `frame_dt` (or deterministic `render_tick * (1.0f / 60.0f)` during `--smoke-test-frames`).
   - Add a clean **"Visual FX (Particles & Trails)"** toggle (`true` by default) in Settings / Display UI so players can toggle VFX anytime without affecting simulation.

### Non-Goals (Deferred to Pass 4.3 or Later)
- Full HDR post-processing bloom FBO / Gaussian blur pipeline (explicitly passed over for Approach 1).
- Stereo spatial SFX, synthy robot announcer voice, and adaptive procedural synth music (**Pass 4.3**).
- Any changes inside `sim/` or `net/` (zero simulation/protocol edits).
- Custom user-imported `.obj`/`.gltf` model loaders or external texture files.

### Anti-Goals
- Visual clutter: particles or trails obscuring hitboxes, fighter silhouettes, or projectiles during 6-player matches.
- Background elements competing with foreground platforms/fighters (backdrops MUST stay behind `z <= -8` with desaturated fog-blended values and gentle slow motion).
- Unbounded heap allocations, NaN/Inf transform matrices, or OpenGL errors (`gl_err` MUST stay `0` across `--smoke-test-frames 60`).
- Breaking Animation Studio bone gizmos, onion skinning, hit/hurtbox overlays, or Player Client (`EDGECASE_BUILD_STUDIO=OFF`) / Server-Only (`EDGECASE_BUILD_APP=OFF`) builds.

---

## 3. Architectural Approaches Considered

1. **Approach 1 — Procedural Chamfered Meshes + Specular/Seam/Fog Shader + Client `VfxSystem` *(Selected)*:**
   - Delivers genuine *Tron Legacy* faceted geometry, specular beveled sheen, glowing seams, animated deep backdrops, animated geodesic shield, and restrained VFX using pure C++ procedural geometry + a single upgraded OpenGL 3.3 Core shader pass + additive/alpha passes. Zero external assets, razor-sharp 60–240 Hz performance on Windows and Linux AppImage (including integrated GPUs).
2. **Approach 2 — Approach 1 + Full HDR Post-Processing Bloom FBO Pass:**
   - Rejected: higher GPU/MSAA/resize complexity and risk of washing out 6-player fighter readability on integrated hardware.
3. **Approach 3 — VFX & Backdrop Only (Keep Existing Box Meshes):**
   - Rejected: leaves decks and fighters as raw 90° template boxes, missing the core goal of intentional angled/chamfered styling.

---

## 4. Technical Architecture & Data Flow

- **New Files:**
  - `app/vfx.hpp`, `app/vfx.cpp` — compiled into `edgecase_app_core` (zero GL/SDL deps; headlessly unit-tested in `edgecase_app_helpers_tests`).
- **Modified Files:**
  - `CMakeLists.txt` — add `app/vfx.cpp` to `edgecase_app_core`.
  - `app/renderer.hpp`, `app/renderer.cpp` — 4 new procedural meshes (`chamfer_box_`, `bevel_slab_`, `faceted_armor_`, `hex_shield_`), upgraded `kSolidFS` uniforms (`uSpecStrength`, `uEmissive`, `uFogWeight`, `uFogColor`), subtle animated stage backdrops (`anim_time_sec`), chamfered stage & fighter armor + glowing cyber trim seams, animated geodesic shield with counter-rotating bands, and rendering of `VfxSystem` particles, shockwave rings, KO flares, and active-attack ribbon trails (with optional `const VfxSystem* vfx = nullptr` parameter and `float anim_time_sec = 0.0f` on `TelemetryRenderer::render(...)`).
  - `app/debug_ui.hpp`, `app/debug_ui.cpp` — `bool vfx_enabled{true}` in `UiState` + Settings/Display checkbox.
  - `app/main.cpp` — instantiate `VfxSystem vfx{}`, feed `vfx.on_state_step(...)` right beside `audio.on_state_step(...)` on live ticks, call `vfx.clear()` on match/stage/preview resets, advance `vfx.tick(dt)` & `anim_time_sec`, and pass `ui.vfx_enabled ? &vfx : nullptr` + `anim_time_sec` to `renderer.render(...)`.
  - `tests/test_app_helpers.cpp` — comprehensive headless unit tests covering all 4 new meshes (winding/normals/bounds/finiteness), `VfxSystem` state-delta triggers (jump/land/dash dust, double-jump ring, shield block ripple, hit sparks/rings scaling, KO flare direction, active-hitbox-only trails, pool caps, `dt` clamp/NaN guard, `clear()`), and backdrop/theme helpers.

### Builder Decisions Left Explicit
- Exact particle speed/drag/alpha constants and ribbon width falloff are left to the implementer within the restraint anti-goal (dust puffs small/muted; hit sparks punchy; active trails short and clean).
- Additive blending (`GL_SRC_ALPHA, GL_ONE`) may be used for a dedicated Pass 3b luminous VFX / energy ring / spark / trail draw list so sparks and energy seams gleam crisply without washing out solid armor.
- `app/vfx.cpp` uses an internal deterministic `uint32_t` xorshift PRNG (never `std::rand()`), keeping visual spark scatter crisp and reproducible in smoke tests.

---

## 5. Verification Plan

1. **Headless Unit Tests (`edgecase_app_helpers_tests`):**
   - Mesh geometry integrity tests for `build_chamfer_box_mesh`, `build_bevel_slab_mesh`, `build_faceted_armor_mesh`, `build_hex_shield_mesh` (non-empty, multiple of 3 vertices, unit-length outward normals, all vertices finite and within expected bounding volumes).
   - `VfxSystem` unit tests: jump/land/dash dust spawning, midair double-jump ring, shield-block ripple & sparks, light vs heavy hit spark/ring scaling, KO blast-zone flare spawning & edge clamping, active-attack-only limb trails (no trail during Idle/Run/startup/recovery; active trail during active melee hitbox frames; clears on teleport/reset), pool overflow cap safety (1000+ rapid spawns never crash or exceed fixed capacity), and `tick(NaN / negative / huge dt)` safety.
2. **Full 4-Config Verification Gate + Bit-Exact `sim/` Parity:**
   - Debug Studio (`STUDIO=ON`): 0 warnings, `8/8` CTest PASS, `--smoke-test-frames 60` -> exact unchanged checksum `chk=0x982B3902D5DF46CE rollbacks=2 desyncs=0 gl_err=0`.
   - Release Studio (`STUDIO=ON`): 0 warnings, `8/8` CTest PASS, identical GPU smoke checksum `0x982B3902D5DF46CE`, `gl_err=0`.
   - Release Player Client (`STUDIO=OFF`): 0 warnings, identical GPU smoke checksum `0x982B3902D5DF46CE`, `gl_err=0`.
   - Release Server-Only (`APP=OFF`): 0 warnings, `1/1 online_tests` PASS.
   - `sim/` untouched (`git diff main -- sim/` empty) and zero third-party brand terms (`BRAND_SCAN_ZERO_HITS`).

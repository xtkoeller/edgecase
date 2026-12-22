# Pass 5.2 — Multi-Hue Stage Contrast, Impactful Combat/KO VFX, Camera Shake, Styled Projectiles, Off-Screen Indicators & Toggleable Controller Rumble

**Date:** 2026-12-22
**Branch (planned):** `feat/pass-5-2-contrast-vfx-shake-projectiles-rumble`
**Scope:** `app/`-only (zero changes to `sim/`, `net/`, or `server/`)
**Approach:** Approach 1 — Pure-Logic Driven Visual Contrast, Additive VFX, Edge Indicators & Per-Player SDL3 Rumble

---

## 1. Intent & Why

Pass 5.1 gave Edgecase a stylized cyber-arcade front-end, Lobby UX, and kinetic Combat HUD. Before expanding terrain architecture (Pass 5.3) and character specials (Pass 5.4), the moment-to-moment **in-arena visual readability and impact feel** need to hit the same bar:
1. **Stage-to-Fighter Value & Hue Contrast:** Currently, built-in stages (`Spire`, `Dreamscape`, `Final Grid`) use single-hue palettes with bright deck/platform values that visually compete with player colors. Rebalancing every stage into **darker, lower-value 2–3 hue architectural palettes with sparing decorative micro-highlights** makes vivid fighters and chosen player colors pop immediately.
2. **Impact & KO Spectacle + Off-Screen Clarity:** Heavy hits, shield breaks, and blast-zone KOs need tactile punch — damped directional **camera shake**, multi-beam **blast-zone KO explosions** with cross-rays & origin starbursts, heavy-hit kinetic starbursts, and crisp **off-screen viewport edge indicators** (player-colored chevron + live `%`) whenever a fighter launches out of frame.
3. **Distinct Styled Projectiles:** Every projectile currently renders as the same spinning octahedron. Giving each fighter archetype its own distinct 3D projectile silhouette + glowing player-colored energy trail makes shots immediately readable and stylized.
4. **Restrained, Toggleable Controller Rumble:** Proportional short SDL3 gamepad rumble pulses on medium/heavy hits, shield breaks, and KOs — never buzzing nonstop on light jabs — with a saved **`Controller Rumble`** toggle in Settings and Display/Audio menus.

## 2. Goals, Non-Goals & Anti-Goals

### Goals
1. **Strictly `app/`-only** — zero changes to `sim/`, `net/`, or `server/`; automated GPU smoke checksum (`chk=0x982B3902D5DF46CE`) remains bit-exact.
2. **Zero new third-party dependencies** — uses existing OpenGL 3.3 Core solid/additive pipelines, Dear ImGui foreground draw list, and SDL3 `SDL_RumbleGamepad`.
3. **Quantified Stage Contrast** — every built-in and custom stage uses darker deck/platform luminance (relative luminance `deck_base <= 0.055`, `plat_base <= 0.085`) paired with 2–3 harmonizing hues (`deck_base`, `under_base`, `deck_rim`, sparing `accent_micro`), preserving distinct stage identities while keeping all 6 player colors clearly brighter.
4. **Headless Unit Testability** — stage luminance/multi-hue invariants, `ArenaCamera` trauma shake clamping/decay/suppression, `VfxSystem` multi-beam KO/heavy-hit/projectile-trail spawning, `projectile_visual_style_for`, `compute_offscreen_indicator` viewport clamping + HUD safe margin, and `compute_rumble_pulses` + `ControlsConfig::rumble_enabled` JSON round-trip are all pinned in `tests/test_app_helpers.cpp`.
5. **Zero third-party brand terms** anywhere in UI, code, comments, or tests.

### Non-Goals
- Offscreen OpenGL FBO post-process bloom shader (rejected in Approach 2 to avoid MSAA FBO driver quirks across Windows/Linux right before playtest night).
- Sloped terrain, multi-solid stages, or stage hazards (scoped to **Pass 5.3**).
- New fighter moves, 12-slot roster expansion, or projectile reflection mechanics (scoped to **Pass 5.4**).

### Anti-Goals
- Never trigger camera shake during `smoke_test_frames > 0`, `orbit_mode`, `manual_lock`, paused/preview frames, or front-end menus (keeps Animation Studio ray-picking and smoke output completely unaffected).
- Never buzz continuously on light jabs/tilts or vibrate remote players' controllers in `OnlineMatch`.
- Never leave a gamepad vibrating when toggling Rumble OFF, pausing, opening a menu, unplugging, or exiting.
- Never place bottom off-screen edge indicators on top of the bottom Fighter HUD cards.

## 3. Approaches Considered

1. **Approach 1 (Selected) — Pure-Logic Driven Visual Contrast, Additive VFX, Edge Indicators & Per-Player SDL3 Rumble (`app/`-only):**
   - Extends `StageVisualTheme`, `ArenaCamera`, `VfxSystem`, `TelemetryRenderer`, `ControlsConfig`, `InputDriver`, and `game_ui` with pure, unit-tested helpers and zero new dependencies.
2. **Approach 2 (Rejected) — Approach 1 + Offscreen MSAA FBO Post-Process Bloom Shader:**
   - Adds FBO resize/MSAA-resolve driver risk on Windows/Linux for marginal clarity gain over crisp additive geometry.
3. **Approach 3 (Rejected) — Stage Contrast, Shake & Projectile VFX Only (Defer Edge Indicators & Rumble):**
   - Drops off-screen awareness and controller rumble requested ahead of playtest night.

## 4. Detailed Architecture & Design

### 4.1 Multi-Hue Darker Atmospheric Stage Palettes (`app/renderer.{hpp,cpp}`)

Extend `StageVisualTheme` in `app/renderer.hpp`:
```cpp
struct StageVisualTheme {
    std::array<float, 3> clear_color{0.027f, 0.043f, 0.067f};
    std::array<float, 3> grid_color{0.11f, 0.16f, 0.22f};
    std::array<float, 3> deck_base{0.070f, 0.100f, 0.140f};
    std::array<float, 3> under_base{0.055f, 0.068f, 0.090f};   // Secondary architectural understructure hue
    std::array<float, 3> deck_rim{0.18f, 0.52f, 0.72f};
    std::array<float, 3> deck_trim{0.58f, 0.76f, 0.88f};
    std::array<float, 3> accent_micro{0.86f, 0.52f, 0.14f};    // Sparing decorative micro-highlight hue
    std::array<float, 3> plat_base{0.085f, 0.145f, 0.205f};
    std::array<float, 3> plat_rim{0.22f, 0.62f, 0.82f};
    std::array<float, 3> plat_rail{0.34f, 0.72f, 0.88f};
    std::array<float, 3> ledge_default{0.18f, 0.72f, 0.84f};
    StageBackdropStyle backdrop_style{StageBackdropStyle::BlueprintGrid};
};
```

Each stage receives a curated dark multi-hue palette (keeping relative luminance of `deck_base <= 0.055` and `plat_base <= 0.085`, while preserving all inter-stage color distances verified by `test_fighter_silhouettes_and_stage_visual_themes`):
- **`Arena` (Forge Tri-Deck):** Deep midnight-graphite sky, dark iron-slate deck (`deck_base`), cool steel-blue struts & understructure (`under_base`), burnt-amber rim (`deck_rim`), sparing cool cyan conduit nodes (`accent_micro`).
- **`Dreamscape` (Skyward Sanctuary):** Deep twilight-indigo sky, dark sea-slate stone deck (`deck_base`), muted plum-indigo floating sub-hull (`under_base`), restrained jade-teal rim (`deck_rim`), sparing warm rose-gold crystal highlights (`accent_micro`).
- **`Final Grid` (Hexgrid Core):** Deep nocturnal obsidian-violet sky, dark indigo deck (`deck_base`), midnight petrol-teal understructure (`under_base`), restrained electric-violet rim (`deck_rim`), sparing ice-cyan horizon micro-highlights (`accent_micro`).
- **`Spire` (Obsidian & Bronze Citadel):** Deep volcanic dusk sky, dark basalt-umber deck (`deck_base`), weathered gunmetal-slate masonry (`under_base`), tarnished burnished-gold rim (`deck_rim`), sparing crimson-ember brazier highlights (`accent_micro`).
- **`Custom 1..4` (Carbon Blueprint):** Deep carbon-navy sky, dark slate-blue deck (`deck_base`), graphite understructure (`under_base`), steel-cyan rim (`deck_rim`), sparing signal-amber technical callout highlights (`accent_micro`).

Visual usage in `app/renderer.cpp`:
- Deck sub-supports, underside chassis, and distant backdrop monolith bases use `theme.under_base` (breaking monochrome slabs into layered two-tone architecture).
- Small decorative backdrop motes, secondary orbital rings, conduit bands, and crisp subtle deck corner/center architectural accent ticks use `theme.accent_micro` sparingly.
- Backdrop emissive intensities are kept subtle (`<= 0.34f` on large background monoliths/rings, fog weight `>= 0.72f`) so distant depth never steals focus from fighters.

### 4.2 Damped Directional Camera Shake (`app/camera.{hpp,cpp}`, `app/main.cpp`)

Add trauma-based damped camera shake to `ArenaCamera`:
- Public API:
  - `void add_shake(float trauma, float dir_x = 0.0f, float dir_y = 0.0f) noexcept;` (clamps `trauma` to `[0, 1]`, combines via `std::clamp(shake_trauma_ + trauma * 0.75f, trauma, 1.0f)` so rapid multi-hits build slightly without spiraling out of control, normalizes directional bias safely).
  - `void clear_shake() noexcept;`
  - `[[nodiscard]] Vec3f shake_offset() const noexcept;`
- Inside `ArenaCamera::update(...)`:
  - Advances `shake_trauma_ = std::max(0.0f, shake_trauma_ - clamped_dt * 2.85f)` and `shake_phase_ += clamped_dt * 64.0f` (wrapped cleanly).
  - Computes quadratic offset `amp = shake_trauma_ * shake_trauma_ * 0.62f` (max ~0.62 world units — crisp punch, never disorienting):
    - `ox = dir_x * amp * 0.55f + std::sin(shake_phase_) * amp * 0.65f`
    - `oy = dir_y * amp * 0.55f + std::cos(shake_phase_ * 1.43f) * amp * 0.55f`
  - Inside `view_matrix()`: when `!cfg_.orbit_mode && !cfg_.manual_lock`, adds `shake_offset_` identically to both `eye_` and `target_` (pure lateral camera punch without distorting perspective depth!).
- Pure event detector `struct CameraShakeImpulse { float trauma{0.0f}; float dir_x{0.0f}; float dir_y{0.0f}; };` and:
  `[[nodiscard]] CameraShakeImpulse compute_combat_camera_shake(const sim::GameState& prev, const sim::GameState& curr, const sim::SimRules& rules) noexcept;`
  - Ignores stage change, frame rewind (`curr.frame < prev.frame`), or `curr.frame == 0`.
  - Medium/Heavy hit (`dmg_delta >= 9.0f || kb_mag >= 0.70f`): `trauma = std::clamp(0.26f + dmg_delta * 0.020f + kb_mag * 0.22f, 0.26f, 0.76f)`, directional kick along `knockback_vel`.
  - Shield Break (`ActionState::ShieldBreak` entry): `trauma = 0.66f`.
  - KO (stock drop, active `1->0`, or `Respawn` entry): `trauma = 0.92f`, directional kick inward from nearest blast edge.
  - Wired in `app/main.cpp` on live combat ticks ONLY when `smoke_test_frames == 0 && ui.frontend.screen == FrontEndScreen::InMatch && ui.vfx_enabled && !in_preview`. Cleared on `vfx.clear()` / leaving `InMatch`.

### 4.3 Multi-Beam KO Explosions, Heavy-Hit Starbursts & Projectile Trails (`app/vfx.{hpp,cpp}`, `app/renderer.cpp`)

1. **Increased particle cap:** Raise `VfxSystem::kMaxParticles` from `192` to `256` (still compact, ~15 KB, keeping `VfxSystem` tiny on stack/heap while leaving ample room for 6-player combat + projectile trails + KO ember bursts).
2. **Dramatic Multi-Beam Blast-Zone KO Explosions:**
   - In `VfxSystem::on_state_step` on KO:
     - Spawn `VfxKoFlare` with `length = 18.5f`, `width = 3.1f`, `lifetime = 0.56f`.
     - Spawn **two staggered blast-zone shockwave rings** (`bright_acc` outer `0.7 -> 6.2` over `0.48s` + blazing warm white-gold inner `0.3 -> 3.6` over `0.30s`).
     - Spawn **20 directional high-speed additive ember streaks** fanning inward from the blast zone.
   - In `app/renderer.cpp` Pass `6c` (KO Flare rendering):
     - Emit the **main wide colored beam + white-gold inner core spear**, PLUS
     - **Two flanking angled cross-rays** rotated `±24°` from `kf.dir` (`0.68x` length, `0.44x` width) in bright player-accent + warm gold inner streaks, PLUS
     - **Radial origin blast starburst** (an expanding 4-point glowing diamond corona centered on `kf.origin`)!
3. **Heavy-Hit Kinetic Starbursts:**
   - In `VfxSystem::on_state_step`, when `heavy` hit occurs (`dmg_delta >= 11.0f || kb_mag >= 0.80f`):
     - In addition to the hit sparks and twin shockwave rings, spawn **6 crisp radial starburst needle spikes** (`streak = true`, high speed `11..15`, blazing white-gold / orange-amber, evenly spaced around `360°` for an unmistakable star-flash silhouette!).
4. **Projectile Flight Energy Trails:**
   - In `VfxSystem::on_state_step`, for each active `curr.projectiles[p]` (`active != 0u`):
     - Resolve owner color via `resolve_projectile_color_slot(proj.owner, color_slots)` (so trails always match the player's chosen color swatch!).
     - Spawn 1 short-lived (`0.14s`) additive streak particle trailing slightly behind `(proj.pos.x, proj.pos.y)` with gentle reverse-velocity drift (`vel * -0.18 + tiny perpendicular jitter`), plus an initial muzzle flash ring (`0.14 -> 0.65`, `0.15s`) whenever a projectile transitions `prev.active == 0 -> curr.active == 1`!

### 4.4 Distinct 3D Styled Projectiles per Archetype (`app/renderer.{hpp,cpp}`)

Declare pure visual style selector in `app/renderer.hpp`:
```cpp
enum class ProjectileVisualStyle : uint8_t {
    CyberCrystal = 0,  // Vanguard (Base) — faceted glowing crystal + dual orthogonal rings
    PlasmaDart = 1,    // Striker (Rushdown) — elongated forward-aimed plasma bolt + tail ring
    LaserLance = 2,    // Blitz (Spacie) — razor-thin twin-fin high-speed energy lance
    SeismicCore = 3,   // Titan (Heavy) — dense spinning armored core + orbiting gyro ring
    VortexStar = 4,    // Zephyr (Floaty) — twin crossed spinning star blades + outer halo
};

[[nodiscard]] ProjectileVisualStyle projectile_visual_style_for(
    sim::CharacterId cid,
    sim::AnimStyle anim_style) noexcept;
```
Mapping:
- `Base` → `CyberCrystal`
- `Striker` → `PlasmaDart`
- `Blitz` → `LaserLance`
- `Titan` → `SeismicCore`
- `Zephyr` → `VortexStar`
- `Custom1..4` (or out-of-range) → mapped cleanly from `anim_style` (`Balanced -> CyberCrystal`, `Rushdown -> PlasmaDart`, `Spacie -> LaserLance`, `Heavy -> SeismicCore`, `Floaty -> VortexStar`).

In `app/renderer.cpp` Step 5 (Active Projectiles):
- Compute flight angle `yaw = std::atan2(vy, vx)` (falling back to `facing < 0 ? pi : 0` if stationary) and render each `ProjectileVisualStyle` using existing pre-uploaded meshes (`unit_taper_`, `chamfer_box_`, `faceted_armor_`, `unit_octa_`, `unit_sphere_`) + crisp additive rings/lines, all colored with `player_accent_color(resolve_projectile_color_slot(proj.owner, highlights.player_color_slots))` + bright white-tinted inner core!

### 4.5 Off-Screen Blast-Zone Edge Indicators (`app/game_ui_state.{hpp,cpp}`, `app/game_ui.hpp`, `app/game_ui.cpp`, `app/main.cpp`)

Pure projection & viewport edge clamping helper in `app/game_ui_state.{hpp,cpp}`:
```cpp
struct OffscreenIndicator {
    bool visible{false};
    uint8_t player_slot{0u};
    uint8_t color_slot{0u};
    float screen_x{0.0f};
    float screen_y{0.0f};
    float dir_x{0.0f};
    float dir_y{0.0f};
    float damage_pct{0.0f};
    bool urgent{false};
};

[[nodiscard]] OffscreenIndicator compute_offscreen_indicator(
    uint8_t player_slot,
    uint8_t color_slot,
    float proj_sx,
    float proj_sy,
    bool in_front_of_camera,
    float damage_pct,
    float disp_w,
    float disp_h,
    float margin = 38.0f,
    float bottom_safe_margin = 140.0f,
    float right_safe_margin = 38.0f) noexcept;
```
- When `in_front_of_camera` AND `proj_sx` inside `[12, disp_w - 12]` AND `proj_sy` inside `[12, disp_h - 12]`, returns `visible = false` (fighter is on-screen).
- Otherwise computes direction from the safe viewport center `(cx, cy)` to `(proj_sx, proj_sy)` (flipping direction if `!in_front_of_camera` — behind camera plane!), intersects that ray with the inner safe rectangle `[margin, disp_w - right_safe_margin] x [margin, disp_h - bottom_safe_margin]` (clamped safely if viewport is tiny), outputs `(screen_x, screen_y)` and unit `(dir_x, dir_y)`, and marks `urgent = (damage_pct >= 100.0f)` or far past screen bounds.
- *(Builder-Check Resolutions — Our Calls):*
  - `bottom_safe_margin = 140.0f` keeps the entire `r = 22px` badge + `12px` downward chevron tip (`34px` below center) cleanly above the `84px`-tall bottom Fighter HUD cards (`y = disp_h - 98px`, peaking at `disp_h - 104.6px` during KO shake).
  - `right_safe_margin` defaults to `38.0f` when no drawer is open and is set to `kDrawerW + 48.0f` (`424.0f`) whenever `ui.show_lab_drawer` is open, so right-edge indicators hug cleanly to the left of the Training Lab / Studio / Online drawer without overlapping interactive buttons.
- In `app/game_ui.cpp`: add `draw_offscreen_indicators_overlay(const SessionController& session, const ArenaCamera& camera, const LabUiState& ui, int vp_w, int vp_h)`:
  - Only runs when `ui.frontend.screen == FrontEndScreen::InMatch && !ui.frontend.pause_menu_open && !session.is_move_preview_active() && !ui.online.modal_open` (and skipped while `smoke_test_frames > 0` or Studio bottom timelines are open).
  - For each active, non-`Inactive`, non-`Respawn` fighter `i < player_count`: projects fighter chest `(pos.x, pos.y + 0.95f, 0.0f)` via `camera.world_to_screen(...)` (converting pixel coords -> ImGui display coords via `disp_w / vp_w` so HiDPI scales 1:1!), evaluates `compute_offscreen_indicator(...)`, and draws on `ImGui::GetForegroundDrawList()`:
    - Sleek obsidian circular/octagonal badge (`r = 22px`) with bold `2.4px` player-colored border (pulsing amber/crimson ring when `urgent`),
    - Sharp filled player-colored chevron arrow protruding `12px` outward along `(dir_x, dir_y)` pointing straight at the off-screen fighter,
    - Crisp `P<n>` label + live `<dmg>%` readout centered inside!
- Note on coordinate conversion: `camera.world_to_screen` accepts `(disp_w, disp_h)` directly because `proj_matrix` depends only on aspect ratio `w/h` — passing `static_cast<int>(io.DisplaySize.x), static_cast<int>(io.DisplaySize.y)` directly yields exact ImGui display coordinates with zero HiDPI mismatch!

### 4.6 Tasteful Per-Player Toggleable SDL3 Controller Rumble (`app/rumble.{hpp,cpp}`, `app/controls_config.{hpp,cpp}`, `app/input_driver.{hpp,cpp}`, `app/debug_ui.cpp`, `app/main.cpp`)

1. **Persistence (`ControlsConfig`):**
   - Add `bool rumble_enabled{true};` to `ControlsConfig` (`app/controls_config.hpp`).
   - Serialize `"rumble_enabled": cfg.rumble_enabled` at root of `edgecase_controls.json` in `serialize_controls_json`; parse optionally in `deserialize_controls_json` (missing field defaults to `true`, keeping old JSON files 100% compatible).
2. **Pure Event-to-Pulse Computation (`app/rumble.{hpp,cpp}`, compiled into `edgecase_app_core`):**
   - `struct RumblePulse { uint16_t low_freq{0u}; uint16_t high_freq{0u}; uint32_t duration_ms{0u}; };`
   - `struct RumbleFrameEvents { std::array<RumblePulse, sim::kMaxPlayers> pulses{}; };`
   - `RumbleFrameEvents compute_rumble_pulses(const sim::GameState& prev, const sim::GameState& curr, const sim::SimRules& rules, SessionMode mode, uint8_t local_online_slot, bool rumble_enabled) noexcept;`
   - Rules:
     - Returns all-zero if `!rumble_enabled`, stage changed, `curr.frame == 0`, or `curr.frame < prev.frame`.
     - Light hits (`dmg_delta < 9.0f && kb_mag < 0.65f`): **zero rumble** (keeps neutral pokes crisp, never buzzy!).
     - Medium/Heavy hit (`dmg_delta >= 9.0f || kb_mag >= 0.65f`):
       - Normalized strength `s = std::clamp((dmg_delta - 8.0f) / 18.0f + kb_mag * 0.35f, 0.25f, 1.0f)`.
       - Defender pulse: `low = 16000 + s * 28000` (`16000..44000`), `high = 10000 + s * 16000` (`10000..26000`), `duration_ms = 65 + s * 55` (`65..120 ms`).
     - Shield Break: `low = 36000`, `high = 42000`, `duration_ms = 140`.
     - **Melee Attacker Hit-Confirm Pulse** *(Builder-Check Resolution — Our Call)*: In `sim/combat.cpp`, melee hits and melee shield breaks increment `atk_f.hitlag_frames` while keeping the attacker in `Attack`/`LedgeAttack` (never `ActionState::Hitlag`), whereas projectile hits and throws do not. Therefore, whenever a medium/heavy hit or shield break occurs on the frame (using the frame's strongest hit/break strength `s`), any non-defender active fighter with `cf.hitlag_frames > pf.hitlag_frames && cf.action_state != sim::ActionState::Hitlag` receives a subtle crisp melee confirmation tap (`low = 7000 + s * 11000`, `high = 14000 + s * 14000`, `duration_ms = 55 + s * 30`, i.e. `55..85 ms`). Projectile hits rumble the hit defender cleanly without ambiguous projectile-owner attribution.
     - KO (stock drop / active `1->0` / `Respawn` entry): `low = 54000`, `high = 24000`, `duration_ms = 175`.
     - Per-slot merge keeps strongest pulse (`max(low)`, `max(high)`, `max(duration)`).
     - Online Match filter: if `mode == SessionMode::OnlineMatch`, zeroes every slot `!= local_online_slot` so remote KOs/hits never vibrate your local controller.
3. **Hardware Dispatch & Safety (`app/input_driver.{hpp,cpp}`):**
   - Add `void apply_rumble_events(const RumbleFrameEvents& events, SessionMode mode, uint8_t local_online_slot) noexcept;` and `void stop_all_rumble() noexcept;` on `InputDriver`:
     - In `OnlineMatch`, routes `events.pulses[local_online_slot]` to local player slot `0`'s gamepad handle (since `main.cpp` polls `live_inputs.players[0]` for local online input!).
     - In Local / Training modes, routes `events.pulses[p]` to `slots_[p]` ONLY when `slots_[p].kind == InputSourceKind::Gamepad` and handle is open!
     - Calls `SDL_RumbleGamepad(handle, pulse.low_freq, pulse.high_freq, pulse.duration_ms)`.
     - Calls `stop_all_rumble()` (`SDL_RumbleGamepad(h, 0, 0, 0)`) immediately when: user unchecks `Controller Rumble`, match pauses, user enters a front-end overlay (`Title`/`LocalSetup`/`Settings`/`Online`/Pause), or `InputDriver::shutdown()` runs!
4. **Menu UI Toggle (`app/debug_ui.cpp`):**
   - Add `ImGui::Checkbox("Controller Rumble", &input.controls_mut().rumble_enabled)` in:
     - `draw_display_and_version_block` (Settings -> Display & Audio),
     - In-Match `DISPLAY & AUDIO` card, and
     - Online Match Menu `DISPLAY & AUDIO` card.
   - When toggled: marks `input.mark_controls_dirty()` (auto-saves atomically to `edgecase_controls.json`), and if turned OFF, calls `input.stop_all_rumble()` immediately! (Pass `InputDriver& input` into `draw_display_and_version_block`.)

### 4.7 What Is Left to the Builder
- Exact beam alpha falloff exponents, starburst spike jitter ranges, and per-archetype 3D projectile sub-mesh proportions inside `app/renderer.cpp` and `app/vfx.cpp`.
- Exact visual styling of the off-screen chevron badge inside `app/game_ui.cpp` (matching Edgecase's Obsidian/Graphite + chosen player color language).
- Unit test organization in `tests/test_app_helpers.cpp`.

## 5. Verification Plan
1. Strict TDD (`tests/test_app_helpers.cpp`) covering:
   - Multi-hue stage theme luminance caps (`deck_base <= 0.055`, `plat_base <= 0.085`, `under_base != deck_base`, `accent_micro != deck_rim`) while preserving all existing inter-stage distinction checks.
   - `ArenaCamera` trauma shake impulse accumulation, clamping, exponential decay to zero, suppression in `orbit_mode`/`manual_lock`, and `compute_combat_camera_shake` thresholds (light hit silent, heavy hit/shield break/KO trigger, rewind silent).
   - `VfxSystem` multi-beam KO flare specs, heavy-hit starburst particle bursts, and active projectile flight trail + muzzle ring spawning in owner's chosen color slot.
   - `projectile_visual_style_for` across all built-in + custom archetypes + out-of-range fallback.
   - `compute_offscreen_indicator` on-screen hiding, left/right/top/bottom clamping, `bottom_safe_margin` HUD clearance, behind-camera flipping, and `urgent` flag.
   - `compute_rumble_pulses` light-hit silence, heavy-hit defender+attacker scaling, shield-break & KO pulses, `rumble_enabled = false` silence, `OnlineMatch` local-slot-only isolation, and `ControlsConfig` JSON `rumble_enabled` round-trip + backward-compatible missing-field default (`true`).
2. Full 4-config build/CTest/GPU smoke gate (`Debug STUDIO=ON`, `Release STUDIO=ON`, `Release STUDIO=OFF`, `Release APP=OFF`, bit-exact `chk=0x982B3902D5DF46CE gl_err=0`, `SIM_NET_UNTOUCHED`, `APP_BRAND_CLEAN_ZERO_HITS`).
3. Fresh `pro` whole-branch code review + ONE TDD fix pass before merge.

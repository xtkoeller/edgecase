# Edgecase — Milestone 2.1 Design Specification: Playable 3D Arena, Training Lab & Core Feel Tools

**Date:** 2026-12-21
**Status:** Draft (Pending Builder Review & User Approval)
**Phase:** Phase 2 — Renderer, Dev Tools & Feel (Milestone 2.1 of 2.3)

---

## 1. Intent & Why

Phase 1 proved Edgecase's headless C++20 deterministic core (`sim/`) and 6-player rollback netcode (`net/`) across 43 tests and a 10,000-frame zero-desync soak gate. You still cannot *play* it, see the 19-bone 3D fighter move, or feel how short-hops, hitlag, knockback decay, ledges, and rollback actually feel on a controller.

**Milestone 2.1** delivers the first playable PC build (`edgecase_app`) focused squarely on **gameplay & feel first** (ahead of Milestone 2.2's full stage/character/animation editors and Milestone 2.3's live online UDP transport):
- Put the deterministic 19-bone 3D fighter and Arena stage on screen at a rock-solid 60 Hz with controllers (primary) and keyboard.
- Provide a single-player **Training Lab** with a simple configurable feel-test dummy (standing or simple deterministic actions—not complex CPU AI), plus **2–6 player Local Versus**.
- Provide the essential **Dear ImGui Lab tools** to diagnose and tune feel immediately: hitbox/hurtbox/bone/ECB/ledge/blast-zone overlays, Pause + Frame-Step + 10-second Rewind scrubber, live physics tuning sliders backed by a clean runtime `SimRules` data layer, procedural feel audio, and a live Rollback Latency Simulator powered by `net::RollbackSession`.
- Keep the Option A visual renderer cleanly modular inside `app/` so a dedicated art-direction pass can replace/upgrade fighter and stage visuals later without touching `sim/` or Lab tools.

---

## 2. Goals, Non-Goals & Anti-Goals

### Goals
1. **Zero-Drift 3D Rendering:** Render fighters directly from `sim::sample_fighter_pose()` and stage geometry directly from `sim::StageDef` using **Option A — Faceted Telemetry Mannequin** (low-poly dark-slate 3D limb prisms with player-color rim trim, visor facing cue, glowing ledge caps, and airborne ground drop-lines).
2. **Playable Controller + Keyboard Controls:** Hot-plugged SDL3 gamepads (primary, tap-jump ON by default) and P1/P2 keyboard (tap-jump OFF by default), both feeding `sim/input_map.hpp` with per-player tap-jump toggles and clean ImGui input arbitration.
3. **Training Lab & Local 2–6P:** Single-player Lab (P1 + configurable deterministic Dummy) and 2–6P Local Versus, switchable live in-app.
4. **Live Physics Tuning via `SimRules`:** Add a lightweight, zero-dependency, fixed-point POD `SimRules` bundle in `sim/` so ImGui sliders tune gravity, jumps, run/air speeds, knockback scale, launch decay, hitstun, hitlag, shield, and ledge grab boxes live—while keeping the existing 2-arg `step_frame` and all 43 Phase 1 tests untouched and setting up Milestone 2.2's editors cleanly.
5. **Diagnostics & Rollback Feel Testing:** Hitbox/hurtbox/ECB/ledge/bone/velocity/blast-zone overlays, Pause/Step/600-frame Rewind scrubber, live fighter telemetry readout, procedural SDL3 synth feel audio (muteable), and live **Rollback Stress Mode** running real `net::RollbackSession` + `net::LoopbackNetwork` peers under latency/jitter/drop sliders.
6. **Phase 1 Deferred Polish Relevant to 3D Visuals & Live Tuning:** Add distinct 3D bone animation clips for `LedgeClimb`, `LedgeDrop`, `Respawn`, and `ShieldBreak`; clear `shieldstun_frames` on platform slide-off; guard `post_hit_percent * damage / 20` against `Q16.16` overflow via `int64_t`; generalize hitbox priority tie-breaking for arbitrary priority values.

### Non-Goals (Deferred to Later Milestones)
- **Full Stage / Character / Move / Animation Editors & JSON File Save/Load** → Milestone 2.2.
- **Real Internet Multiplayer (UDP / Steam Networking Sockets)** → Milestone 2.3.
- **Dedicated Art Direction Pass / Textured Meshes / Custom Character Roster** → Post-feel pass.
- **Competitive CPU AI** → Out of scope; Lab dummy only performs simple deterministic actions.
- **Audio Mixing Engine / Sound Files / Music** → 2.1 uses zero-asset procedural synth cues only.

### Anti-Goals (Failure Conditions)
- **Leaking floats, SDL3, OpenGL, ImGui, heap allocations, or OS headers into `sim/`** — `edgecase_sim` MUST remain 100% zero-dependency, deterministic, and clean under the forbidden-token scan.
- **Visual/Sim Drift** — Renderer MUST NOT invent separate hitbox/limb positions; every limb, hurtbox, and hitbox must come from `sim::sample_fighter_pose()` and `sim::bone_world_point()`.
- **Sluggish Input or Broken Rollback Parity** — Running the live Rollback Latency Simulator MUST maintain `desync_count == 0` under ping/jitter/drops and never silently compare checksums across mismatched `SimRules`.

---

## 3. Architectural Constraints

1. **Strict Library Boundary (`CMakeLists.txt`):**
   - `edgecase_sim` (`STATIC`): strictly zero external deps, zero floats, zero heap allocations.
   - `edgecase_net` (`STATIC`): links `edgecase_sim` PUBLIC only.
   - `edgecase_app` (`EXECUTABLE`, gated by `option(EDGECASE_BUILD_APP "..." ON)`): links `edgecase_net`, `SDL3::SDL3-static` (or `SDL3::SDL3`), `imgui` static target, and system OpenGL (`opengl32` on Windows / `OpenGL::GL`).
2. **Pinned FetchContent Dependencies (Zero Manual Installs):**
   - **SDL3:** `https://github.com/libsdl-org/SDL.git`, tag `release-3.2.30` (`SDL_STATIC ON`, `SDL_SHARED OFF`, `SDL_TEST_LIBRARY OFF`, `SDL_TESTS OFF`).
   - **Dear ImGui:** `https://github.com/ocornut/imgui.git`, tag `v1.91.9b` (compiled as a small static library with `imgui_impl_sdl3.cpp` and `imgui_impl_opengl3.cpp`).
   - **OpenGL 3.3 Core Loader:** Self-contained minimal `app/gl_loader.hpp/.cpp` loading only required GL 3.3 Core entry points via `SDL_GL_GetProcAddress` (ImGui uses its built-in `imgui_impl_opengl3_loader.h`). Zero extra GLAD/Python dependency.
3. **POD State & Determinism Preservation:**
   - `sim::GameState` remains `812` bytes, `trivially_copyable`, `standard_layout`, `has_unique_object_representations`.
   - `sim::SimRules` lives **outside** `GameState` (read-only during a tick, never copied into rollback snapshots).
   - Existing Phase 1 APIs (`sim::init_game_state`, `sim::step_frame(state, inputs)`, `sim::sample_fighter_pose(fighter)`, `net::RollbackSession` 3-arg ctor) remain source-compatible with defaults so all 43 existing tests pass unchanged.

---

## 4. Approaches Considered

| Approach | Summary | Trade-Offs |
|---|---|---|
| **1. Runtime `SimRules` Layer + Modular 3D Renderer + Procedural Feel Audio (Selected)** | Add zero-dep fixed-point `SimRules` in `sim/` (global physics + character/stage/move tables defaulted from `constexpr`), build Option A OpenGL 3.3 renderer + Lab dummy + timeline rewind + live physics sliders + Rollback Stress Mode + procedural SDL3 audio cues. | Slightly more up-front plumbing than a read-only viewer, but unlocks immediate live feel-tuning with a controller and lays the exact data layer Milestone 2.2's editors will persist. |
| **2. Barebones Playable Viewer First** | Keep `sim/` strictly `constexpr`/read-only and silent; ship only renderer, input, dummy, overlays, rewind, and rollback sim. | ~30% less code in 2.1, *but* every physics tweak requires C++ edits + recompiles, delaying core feel tuning until 2.2. |
| **3. Full Editable `SimDatabase` + Animation Tables + JSON Save/Load Now** | Pull mutable animation clips and JSON persistence into 2.1 alongside the renderer. | Everything editable immediately, *but* pulls half of Milestone 2.2 into 2.1 and delays getting the playable build in hand. |

**User Decision:** **Approach 1** (with **Option A — Faceted Telemetry Mannequin** visual direction, kept modular for a later art-direction pass).

---

## 5. Detailed Design

### 5.1 `sim/` Runtime Data Layer (`sim/rules.hpp`) & Polish

Create `sim/rules.hpp` (zero deps, fixed-point only, `constexpr`-constructible):

```cpp
struct PhysicsTuning {
    Fixed32 kb_to_vel_scale{kKbToVelScale};
    Fixed32 launch_decay_per_frame{kLaunchDecayPerFrame};
    Fixed32 tumble_kb_threshold{kTumbleKbThreshold};
    Fixed32 hitstun_bounce_restitution{kHitstunBounceRestitution};
    Fixed32 hitstun_multiplier{kHitstunMultiplier};
    Fixed32 crouch_cancel_ratio{kCrouchCancelRatio};
    Fixed32 hitlag_scale{Fixed32::one()};
    Fixed32 sdi_distance{Fixed32::from_ratio(35, 100)};
    Angle16 di_max_angle{degrees_to_bam(18)};  // 0° = pure Smash 64, 18° = Melee/Ultimate-style DI
    uint16_t _pad_angle{0};
    Fixed32 shield_drain_per_frame{kShieldDrainPerFrame};
    Fixed32 shield_regen_per_frame{kShieldRegenPerFrame};
    Fixed32 stick_deadzone{kStickDeadzone};
    Fixed32 smash_stick_threshold{kSmashStickThreshold};
    uint8_t smash_tap_window{kSmashTapWindow};
};

struct SimRules {
    PhysicsTuning physics{};
    std::array<CharacterDef, kCharacterCount> characters{};
    std::array<StageDef, kStageCount> stages{};
    std::array<MoveDef, kMoveCount> moves{};

    [[nodiscard]] static constexpr SimRules defaults() noexcept;
    [[nodiscard]] constexpr const CharacterDef& character(CharacterId id) const noexcept;
    [[nodiscard]] constexpr const StageDef& stage(StageId id) const noexcept;
    [[nodiscard]] constexpr const MoveDef& move(MoveId id) const noexcept;
};
```

- **Backward-Compatible Overloads:**
  - `sim::default_rules()` returns `const SimRules&` initialized via `SimRules::defaults()`.
  - `init_game_state(seed, player_count, roster, starting_stocks, const SimRules& rules = default_rules())` initializes `jumps_remaining` from `rules.character(cid).max_jumps`.
  - `step_frame(GameState& state, const FrameInputs& inputs, const SimRules& rules)` — existing 2-arg `step_frame(state, inputs)` delegates to `step_frame(state, inputs, default_rules())`.
  - `step_physics_pre_combat`, `step_combat`, `step_blast_zones`, `release_grab_pair`, and `sample_fighter_pose(const FighterState&, const SimRules&)` all accept `const SimRules&` (with default-arg or 1-arg forwarding wrappers preserving existing call sites).
- **Rules Checksum (`checksum_rules`):** Provide a simple deterministic helper (or field-by-field FNV-1a over raw fixed/int fields) so tests and Lab UI can confirm whether rules differ from defaults.
- **Hitlag Scaling:** In `sim/combat.cpp`, scale raw hitlag `(floor(damage / 3) + 3)` by `rules.physics.hitlag_scale` (clamped `>= 0`, and when `hitlag_scale == 1.0`, bit-exact identical to Phase 1!).
- **Smash 64 Hitlag SDI & Tunable Trajectory DI (User Choice A — in `sim/physics.cpp`):**
  - **Hitlag SDI:** While a defender is in `ActionState::Hitlag` (`hitlag_frames > 0u`) and `rules.physics.sdi_distance > 0`, a fresh stick tap into the SDI zone (`abs(sx) >= 0.70 || abs(sy) >= 0.70`, either crossing in from neutral `< 0.70` on both axes OR changing by `>= 0.50` on either axis from `f.prev_input`) displaces `f.pos` once by `normalize(sx, sy) * sdi_distance` in fixed-point. After applying the SDI offset, clamp against solid stage geometry (never below `stage.floor_y` when grounded, and resolve solid-stage interior penetration so SDI can never clip inside the stage). Attacker melee hitlag (`action_state != Hitlag`) does not trigger SDI.
  - **Trajectory DI:** On the exact tick `ActionState::Hitlag` decrements `hitlag_frames` from `1` to `0` (exiting into `Hitstun`), if `rules.physics.di_max_angle > 0u`, `f.knockback_vel != Vec2::zero()`, and `(abs(sx) >= stick_deadzone || abs(sy) >= stick_deadzone)`: compute `kb_speed = f.knockback_vel.length()`, `kb_angle = atan2_bam(f.knockback_vel.y, f.knockback_vel.x)`, unit launch vector `(ux, uy) = (cos_bam(kb_angle), sin_bam(kb_angle))`, and perpendicular stick projection `perp = clamp(ux * sy - uy * sx, -1, 1)`. Rotate `kb_angle` by `delta = (int64_t(di_max_angle) * int64_t(perp.raw)) >> kFracBits` and reconstruct `f.knockback_vel` via `cos_bam`/`sin_bam` * `kb_speed` (if `f.grounded != 0u` and `new_kby < 0`, clamp `new_kby = 0` so grounded DI cannot push into the floor; if `new_kby > 0` while grounded and above shallow threshold, lift `grounded = 0`). Setting `di_max_angle = 0°` restores pure Smash 64 (no trajectory DI, SDI only).
- **Phase 1 Deferred Fixes Rolled Into `sim/`:**
  1. `sim/anim.hpp`: Author distinct 3D bone clips for `ActionState::LedgeClimb` (pulling pelvis up from `-1.40` to `0` while hands push down), `ActionState::LedgeDrop` (letting go / tucked fall), `ActionState::Respawn` (calm floating platform stance), and `ActionState::ShieldBreak` (swaying dizzy hunch with arms drooping).
  2. `sim/physics.cpp`: Clear `f.shieldstun_frames = 0u` when sliding off a stage/platform edge out of `ActionState::Shield`.
  3. `sim/combat.cpp`: Compute `(post_hit_percent * damage) / 20` using `int64_t` intermediate `(int64_t(p.raw) * int64_t(d.raw)) >> kFracBits` before dividing by `20` so extreme tuned moves (`damage >= 33` at `999%`) never overflow `Fixed32::operator*`.
  4. `sim/combat.cpp`: Evaluate active hitboxes by scanning ascending minimum `priority` (handling arbitrary `uint8_t` priorities, not just `0..kMaxHitboxesPerMove-1`).
- **`net/` Integration (`net/rollback.hpp`, `net/transport.hpp`):**
  - Add optional `const sim::SimRules* rules = nullptr` parameter to `RollbackSession` constructor (default `nullptr` uses `sim::default_rules()`). Inside `apply_pending_rollback()` and `advance_frame()`, pass `*rules_` to `sim::step_frame`. Zero breaking changes to existing `net/` callers or tests.
  - Extend `net::LoopbackNetwork` with live-tunable setters (`set_one_way_latency_ms(uint32_t)`, `set_jitter_ms(uint32_t)`, `set_packet_drop_percent(uint8_t)`) so dragging Ping/Jitter/Drop sliders takes effect immediately on new packets without rebuilding peers or flushing in-flight packets, plus a one-shot `trigger_spike(uint32_t hold_ticks)` method that stalls outbound packets for `hold_ticks` frames and releases them cleanly to force a real multi-frame rollback on demand.

---

### 5.2 Application Architecture (`app/`)

Directory layout under `d:\EDGECASE\app\`:
- `app/main.cpp` — SDL3 window + OpenGL 3.3 Core context creation, Dear ImGui init, 60 Hz fixed-timestep loop (`SDL_GetPerformanceCounter` accumulator, max 4 ticks/frame catch-up, toggleable VSync), top-level session/input/audio/renderer/UI orchestration.
- `app/gl_loader.hpp/.cpp` — Minimal OpenGL 3.3 Core function pointer loader via `SDL_GL_GetProcAddress`.
- `app/input_driver.hpp/.cpp` — Polls SDL3 keyboard + hot-plugged `SDL_Gamepad` devices (`SDL_EVENT_GAMEPAD_ADDED`/`REMOVED`), maps into `sim::KeyboardState` / `sim::GamepadState` → `sim::PlayerInput` via `sim/input_map.hpp`. Tracks per-player device assignment (Gamepad 0..N, Keyboard P1, Keyboard P2, Dummy, None) and per-player `tap_jump` override (default OFF keyboard, ON gamepad). Respects `ImGui::GetIO().WantCaptureKeyboard` for fighter keys (without blocking gamepads).
- `app/dummy_driver.hpp/.cpp` — Pure, stateless/counter-based deterministic Training Lab dummy controller producing a `sim::PlayerInput` for a designated fighter slot from `GameState` + `DummyConfig`:
  - **Behavior:** `Stand`, `Crouch`, `FullHop`, `ShortHop`, `Shield`, `JabSpam`, `UpSpecialRecover` (when airborne off-stage below `floor_y`, steers horizontally toward center, uses double-jump first then Up-Special).
  - **DI Mode (applied during `Hitlag`/`Hitstun`):** `Neutral`, `TowardCenter`, `AwayFromCenter`, `Up`, `Down`. During `Hitlag`, for non-`Neutral` modes, `DummyDriver` outputs neutral on the entry frame and snaps to the chosen DI direction on subsequent `Hitlag` frames so both **SDI** (fresh tap edge) and **Trajectory DI** (held on hitlag exit) trigger reliably.
  - **Damage Override Mode (local Training Lab helper outside `sim/`):** `Normal`, `AutoReset` (resets dummy `damage` back to `reset_damage_percent` after `>= 45` consecutive frames outside `Hitstun`/`Hitlag`), or `Locked` (resets dummy `damage` back to `reset_damage_percent` immediately *after* each `step_frame`, so every hit computes knockback from `reset_damage_percent + hb.damage`).
    - *Interaction with Rollback Stress Mode:* Continuous `AutoReset`/`Locked` overrides are automatically paused while Rollback Stress Mode is active (shown clearly in UI as `Suspended in Rollback Stress Mode`) so external state mutations never desync peers or constantly flush packets. Explicit one-shot **Reset Dummy** / **Reset Match (`F5`)** buttons rebuild all `N` rollback peers cleanly from the reset `GameState`.
- `app/session_controller.hpp/.cpp` — Manages the active match session and timeline cleanly:
  - **Modes:** `TrainingLab` (2 active slots: P1 + P2 Dummy, infinite stocks `0`) and `LocalVersus` (2–6 active slots, configurable stocks `0..9`, default `4`).
  - **Rollback Stress Mode (toggleable in either mode):** Wraps the match in `N` real `net::RollbackSession` peers + `net::LoopbackNetwork` with live sliders:
    - `Ping RTT (ms)` (`0..240 ms`, default `80 ms`; passed to `LoopbackNetwork` as `one_way_latency_ms = ping_rtt_ms / 2`, matching Phase 1's `40 ms one-way = 80 ms RTT` convention)
    - `One-Way Jitter (ms)` (`0..30 ms`, default `15 ms`)
    - `Packet Loss (%)` (`0..15%`, default `0%`)
    - `Input Delay (frames)` (`0..4`, default `2`)
    - `Force 6-Frame Spike` button (calls `LoopbackNetwork::trigger_spike(6)` live without rebuilding peers)
    - Feeds each slot's live local/dummy input into its corresponding peer `RollbackSession`, pumps `LoopbackNetwork`, and presents Peer 0's `GameState` + cumulative `RollbackStats`.
    - *Rebuild & Stats Policy:* Live Ping/Jitter/Drop slider changes and `Force 6-Frame Spike` mutate `LoopbackNetwork` directly without rebuilding peers. Structural changes (`SimRules` edit, `input_delay` edit, player count change, timeline scrub-resume, or explicit Reset) rebuild all `N` `RollbackSession` peers cleanly from the current presented `GameState` (clearing in-flight packets so peers never compare checksums across mismatched rules/delays). Cumulative `RollbackStats` (especially `desync_count`) are preserved across `SimRules`/`input_delay` rebuilds during an active Rollback Stress session and only zeroed on explicit Match Reset, Mode Switch, or "Clear Net Stats".
  - **600-Frame (10 s) Rewind Ring Buffer:** Stores the last 600 presented `sim::GameState` frames (`~487 KB`). Supports Pause (`F2`), Step `+1f` (`F3`), Step `-1f` (`F4`), arbitrary timeline scrub slider, and seamless resume from the scrubbed frame (truncating future history). Reset Positions / Match (`F5`).
- `app/camera.hpp/.cpp` — Smooth Smash-style 3D perspective camera (`FOV 38°`, right-handed `+X` right, `+Y` up, `+Z` toward viewer). Tracks bounding box of active fighters clamped to stage + blast margin, solves target `(x, y, z)` (`z ∈ [14, 44]`), exponentially smooths at render frame rate, plus manual Lock/Zoom/Orbit override in Lab drawer for close-up inspection.
- `app/renderer.hpp/.cpp` — Modular OpenGL 3.3 Core **Option A — Faceted Telemetry Mannequin** renderer:
  - Builds simple procedural GPU meshes at startup (unit beveled box/limb prism, low-poly icosphere for joints/head/shield/hitboxes, dynamic line batch for telemetry grid/wireframes/overlays).
  - **Stage:** Matte dark-slate beveled solid deck (`[floor_x_min, floor_x_max] × [bottom_y, floor_y] × [-1.6, 1.6]`), bright top rail, glowing cyan ledge caps (highlight amber/player-color when occupied), translucent glass-cyan pass-through platforms, subtle background telemetry grid at `z = -6`.
  - **19-Bone Fighter Mannequin:** Evaluates `sim::sample_fighter_pose(fighter, rules)` directly. Renders flat-shaded dark-slate 3D limb prisms connecting parent→child bones (`Pelvis→Spine→Chest`, `Head` + glowing forward visor bar showing facing, `Shoulder→Elbow→Hand`, `Hip→Knee→Foot`) with crisp player-color edge/rim highlight (6 high-contrast competitive accents: Cyan, Amber, Magenta, Lime, Violet, Coral).
  - **State Visual Cues:** Hitlag micro-jitter + white flash; Invulnerability cyan pulse; Shield translucent faceted bubble scaled by `shield_hp / kShieldMaxHp` (tinting red at low HP); ShieldBreak orbiting dizzy ring; Helpless dimmed body tint; Airborne vertical drop-line + ground landing ring; Projectiles glowing spinning diamond core.
  - **Debug Overlays (individually toggleable):**
    - Hitboxes (red translucent spheres + wireframes; purple for grabs; active projectile hitboxes)
    - Hurtboxes (green translucent spheres on the 7 bones; cyan when invulnerable)
    - 19-Bone Skeleton (internal bone segments + joint pins)
    - ECB & Ledge Snapbox (yellow ECB AABB + cyan ledge grab box)
    - Velocity & Knockback Vectors (green `vel` arrow, red `knockback_vel` arrow)
    - Blast Zones (dashed red boundary rectangle)
- `app/audio.hpp/.cpp` — Zero-asset procedural SDL3 synth audio (`SDL_OpenAudioDeviceStream`, 48 kHz mono float32, up to 16 mixed voices, master volume + mute toggle). Diffs previous vs. current presented `GameState` on forward ticks (silent while paused/scrubbing):
  - Hit landed (`Hitlag` entry) → punchy impact thud + click scaled by `knockback_vel.length()`
  - Shield block (`shieldstun_frames` increase) → sharp metallic-glass clink
  - Shield break (`ShieldBreak` entry) → descending shatter sweep
  - Jump (`Jump` entry) → quick upward pitch chirp
  - Ledge grab (`LedgeHang` entry) → crisp latch click
  - Projectile spawn → short synth blip
  - KO (`Respawn`/`Inactive` transition) → low boom + filtered noise burst
- `app/debug_ui.hpp/.cpp` — Dear ImGui HUD & collapsible Lab drawer:
  - **Always-On Minimal Match HUD (bottom center):** High-contrast telemetry cards for all active fighters showing Player tag (`P1`..`P6` / `P2 DUMMY`), color-ramped Damage `%`, stock pips (or `∞`), and compact shield bar when active. Compact top-left status strip (`FRAME`, `FPS`, `CHK`, mode, hotkey hint).
  - **Collapsible Lab Drawer (`F1` toggle, open by default in Training Lab, closed or toggleable in Local Versus):**
    1. *Session & Inputs:* Mode (`Training Lab` / `Local Versus`), player count (`2..6`), stocks, per-slot device assignment (`Gamepad N` / `KB P1` / `KB P2` / `Dummy`), per-player `Tap Jump` checkbox, Reset Match (`F5`), VSync & Audio Mute/Volume.
    2. *Training Dummy:* Behavior dropdown, DI direction dropdown, Damage mode (`Normal` / `Auto-Reset` / `Locked`) + Reset `%` slider + instant Reset Dummy button.
    3. *Timeline & Replay:* Pause/Resume (`F2`), Step `-1f` (`F4`), Step `+1f` (`F3`), 600-frame Rewind scrubber slider.
    4. *Overlays & Camera:* Individual checkboxes for Hitboxes, Hurtboxes, Skeleton Bones, ECB/Ledge Snapbox, Velocity Vectors, Blast Zones; Camera Auto vs. Manual Zoom/Pan.
    5. *Live Physics Tuning:* Organized collapsible groups for **Combat/KB** (`kb_to_vel_scale`, `launch_decay_per_frame`, `hitstun_multiplier`, `hitlag_scale`, `sdi_distance`, `di_max_angle` in degrees `0°..35°` with `0° = Smash 64` note, `crouch_cancel_ratio`, `tumble_kb_threshold`, `shield_drain/regen`), **Base Character Movement & Jumps** (`weight_factor`, `gravity`, `max_fall_speed`, `fast_fall_speed`, `walk_speed`, `run_speed`, `ground_accel`, `ground_friction`, `air_speed`, `air_accel`, `air_friction`, `full_hop_vel`, `short_hop_vel`, `double_jump_vel`, `jumpsquat_frames`, `max_jumps`), and **Ledge Snapbox** (`offset_x/y`, `half_w/h`) — plus 1-click **Reset to Smash 64 Defaults**.
    6. *Live Fighter Telemetry:* Read-only inspector for selected player (`ActionState`, `MoveId`, `state_frame`, `pos`, `vel`, `kb_vel`, `damage`, `hitstun`, `hitlag`, `invuln`, `shield_hp`, `jumps_remaining`, `grounded`).
    7. *Rollback Latency Simulator:* Enable toggle, `Ping RTT (ms)` (`0..240`, half sent as one-way latency), `One-Way Jitter (ms)` (`0..30`), `Packet Loss (%)` (`0..15`), `Input Delay (0..4f)`, `Force 6f Spike` button, `Clear Net Stats` button, live readout of `rollbacks`, `resim_frames`, `max_depth`, `stalls`, and `desync_count` (green `0` / red alert if nonzero).

---

## 6. Key Design Calls Made (For User Review)

- **SDL3 `release-3.2.30` + Dear ImGui `v1.91.9b` via CMake `FetchContent`** (pinned tags, zero manual installs, static linking so `edgecase_app.exe` is self-contained).
- **Minimal self-contained OpenGL 3.3 Core loader** via `SDL_GL_GetProcAddress` (avoids adding GLAD/Python generation to CMake).
- **600-frame (10-second) rewind buffer** and hotkeys **`F1` (Lab HUD), `F2` (Pause), `F3` (+1f), `F4` (-1f), `F5` (Reset)** so `Select` stays free for Taunt and `Escape` doesn't accidentally kill a match (`Start` or `F2` pauses; window close / `Alt+F4` quits).
- **Audio triggered purely by `GameState` diff in `app/`**, keeping `sim/` 100% pure and replay/rewind safe.
- **Gamepad hot-plug auto-assignment:** On launch in Training Lab, if a gamepad is connected, P1 automatically uses Gamepad 0 (with Keyboard P1 also usable as fallback until reassigned); if no gamepad is connected, P1 defaults to Keyboard P1 (`WASD` + `Space/J/K/L/I/U`).
- **SDI + Trajectory DI defaults:** `sdi_distance = 0.35` world units per distinct stick tap during hitlag; `di_max_angle = 18°` default (tunable live down to `0°` for pure Smash 64 trajectory rules).
- **Lab damage lock/auto-reset under Rollback Stress Mode:** Continuous `AutoReset`/`Locked` damage helpers are suspended while Rollback Stress Mode is active so external mutations never desync peers; explicit `Reset Dummy` / `F5` rebuilds peers cleanly.
- **Live `LoopbackNetwork` tuning & Ping RTT convention:** Added live latency/jitter/drop setters and `trigger_spike(6)` to `net::LoopbackNetwork` so sliders don't drop in-flight packets; UI `Ping RTT (ms)` divides by 2 for `one_way_latency_ms`; `RollbackStats` accumulate across `SimRules`/`input_delay` peer rebuilds until explicitly cleared.

---

## 7. Verification Plan

1. **Automated Unit & Regression Tests (`ctest`, headless, zero GPU required):**
   - `sim/` rules, DI/SDI & polish tests: 2-arg `step_frame(state, inputs)` and 3-arg `step_frame(state, inputs, SimRules::defaults())` match bit-for-bit over a multi-hundred-frame combat sequence (and all 43 existing Phase 1 tests pass unchanged); modified `SimRules` (gravity, jump vel, KB scale, hitlag scale) deterministically changes simulation and remains bit-exact across runs; Hitlag SDI shifts defender position cleanly without clipping into solid stage; Trajectory DI tilts launch angle up to `±di_max_angle` (and `0°` produces zero tilt); `int64_t` KB calculation at `999%` with `40%` move does not overflow; priority `>= 2` hitbox ordering works; `shieldstun_frames` clears on edge slide-off; distinct `LedgeClimb`/`LedgeDrop`/`Respawn`/`ShieldBreak` bone poses evaluate cleanly.
   - `net/` rules & live transport tests: `RollbackSession` with custom `SimRules` stays bit-exact (`0` desyncs) across loopback rollbacks; `LoopbackNetwork` live setters and `trigger_spike(6)` induce rollbacks with `0` desyncs.
   - `app/` pure logic unit test (`edgecase_lab_tests`, headless without SDL/GL window): tests `DummyDriver` behaviors & DI inputs (including hitlag SDI + DI edge timing), `SessionController` rewind/scrub/resume invariants, `AutoReset`/`Locked` damage rules (including suspension in Rollback Stress Mode), and `SessionController` Rollback Stress Mode (`0` desyncs + clean `SimRules` rebuild & stats preservation).
2. **`sim/` Determinism Hygiene Scan:** Confirm 0 occurrences of `float`, `double`, `cmath`, `SDL`, `imgui`, `GL`, `iostream`, `vector`, `unordered_map`, `chrono`, `windows.h` in `sim/`.
3. **Full Build & Smoke Verification (Debug + Release):**
   - Build `edgecase_app` + all test targets with `/W4 /permissive- /utf-8` (0 warnings in Edgecase sources; third-party FetchContent warnings suppressed via `SYSTEM` includes / target scoping).
   - Run `ctest` (all suites passing).
   - Launch `edgecase_app.exe --smoke-test-frames 60` (a built-in CLI flag that creates the real SDL3/OpenGL 3.3 context, initializes ImGui, steps and renders 60 real frames of the Option A 3D scene + Lab UI, verifies zero GL errors and `desync == 0`, and exits cleanly with code `0`!) — plus interactive playtest by the user!

---

## 8. Left to the Builder

- Exact vertex layout, shader source structure, and flat/rim lighting coefficients for Option A faceted limb prisms and stage bevels.
- Exact waveform synthesis math (frequencies, envelopes, noise seed) for the procedural SDL3 audio cues.
- Exact ImGui layout spacing, slider step increments, and fixed-point ↔ float conversion helpers in `app/debug_ui.cpp` (converting `Fixed32::raw / 65536.0f` cleanly in `app/` only).
- Exact `CMakeLists.txt` warning suppression on FetchContent third-party targets (`SDL3`, `imgui`).

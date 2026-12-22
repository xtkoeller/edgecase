# Edgecase Polish Pass 4.1 — Controls, Ledge-Grab Fix & Expressive Full-Body Animations Design

**Date:** 2026-12-22  
**Phase / Milestone:** Phase 4 Polish — Pass 4.1 (of 3: `4.1 Controls/Ledge/Animations` -> `4.2 Tron-Legacy Visuals/Shield/VFX/BGs` -> `4.3 Stereo SFX & Adaptive Synth Music`)  
**Base Branch:** `main` (`367a066`)  
**Approach Selected:** Direct `sim/` Fixed-Point Polish + Renderer Idle-Phase Integration (Zero new deps, 100% deterministic Q16.16)

---

## 1. Intent & Why

Make core moment-to-moment gameplay feel immediately responsive, intuitive, and expressive before layering visual FX (4.2) and stereo synth audio (4.3):
1. **Natural Gamepad Defaults:** Replace the redundant 3-button Shield layout (`R1` + `L2` + `R2`) with symmetric **`L1` + `R1` = Grab** and **`L2` + `R2` = Shield**.
2. **Intuitive, Reliable Ledge Grabbing:** Fix the frustrating recovery dead-zones where players couldn't grab the edge (tiny one-sided grab box, rising Up-B / jump rejection, and Side-B recovery missing from ledge-grab states) while preserving single-occupant edgehogging and hold-Down ledge-skipping.
3. **Motion-Designer-Quality Expressive Animations:** Break the robotic linear feel across default moves (`Jab`, `ForwardTilt` side kick, `DownTilt` low kick, `DashAttack`, `NeutralSpecial` shoot, `Grab`/`LedgeAttack`/`Throw`, `Hitlag`/`Hitstun`/`Grabbed`, `LedgeHang`) using genuine **pelvis/hip opening pivots (`ry`)**, counter-rotation, non-linear **Bezier easing curves** (`EaseCurve`), **archetype-tailored move & idle styles** across all 5 `AnimStyle`s, and **per-slot offset idle breathing** so characters never breathe in robotic unison.

---

## 2. Goals, Non-Goals & Anti-Goals

### Goals
- **Symmetric Default Controller Layout (`sim/input_map.hpp`):**
  - `default_gamepad_binding()` maps `grab_mask = LeftShoulder | RightShoulder` (`L1`/`R1`) and `shield_mask = LeftTrigger | RightTrigger` (`L2`/`R2`). Face buttons remain `South` = Attack, `East` = Special, `North | West` = Jump, `Select` = Taunt.
- **Forgiving, Responsive Ledge Grabbing (`sim/character.hpp`, `sim/physics.cpp`):**
  - Enlarge base `ledge_grab_half_w` (`0.35 -> 0.68`) and `ledge_grab_half_h` (`0.40 -> 0.70`) so all 5 archetypes inherit a generous recovery window.
  - Allow grabbing in `Jump` (when `vel.y <= 0.25`), `Fall` (including helpless fall), `UpSpecial` (when `state_frame >= 3`, even while rising so Up-B sweetspots work cleanly!), and `SideSpecial` (when `state_frame >= 4` and `vel.y <= 0.15`).
  - Support **rear-facing sweetspot grab** when offstage outside the deck on that ledge's side (`f.pos.x <= ledge.grab_pos.x + 0.35` for left ledge; `f.pos.x >= ledge.grab_pos.x - 0.35` for right ledge), automatically turning the fighter inward (`f.facing = ledge.facing`) without ever pulling an on-stage outward jumper back onto the ledge.
  - Holding Down (`sy <= -0.50`) continues to cleanly suppress ledge grabs; single-occupant edgehogging remains intact.
- **Non-Linear Easing & Full-Body Expressive Move Overhaul (`sim/anim.hpp`):**
  - Leverage `AnimKeyframe::ease_out` (`EaseCurve`) with named motion-design presets (`kEaseAnticipate`, `kEaseSnapOut`, `kEaseSmooth`, `kEaseBreath`) instead of robotic linear default transitions.
  - Overhaul base moves with real **pelvis Y-axis opening pivots (`ry`)**, spine/chest counter-twist, stabilized head focus, grounded weight shifts, and crisp follow-through:
    - `Jab` (boxing cross with pelvis/shoulder opening pivot)
    - `ForwardTilt` (martial-arts side/roundhouse kick with wide `-64°` pelvis opening + counterweight torso lean)
    - `DownTilt` (low sweeping shin-sweep pivoting across the floor)
    - `DashAttack` (athletic running shoulder-charge / lunge strike replacing the goofy low head-dash)
    - `NeutralSpecial` (coiled side-stance draw -> snappy forward launch -> visible recoil kickback)
    - Separate distinct clips for `Grab` (snatch lunge), `LedgeAttack` (vault slash/kick), and `ForwardThrow` (two-handed hip-pivot heave), plus upgraded `BackThrow`, `UpThrow`, `DownThrow`
    - Multi-frame expressive `Hitstun` (whiplash recoil + airborne reel loop), sharp `Hitlag` impact crunch, squirming `Grabbed`, and subtly swaying `LedgeHang`
  - **Archetype Tailoring (`AnimStyle`):** Distinct `Idle` stances AND distinct archetype-flavored overrides across `Jab`, `ForwardTilt`, `DownTilt`, `DashAttack`, `NeutralSpecial`, and `ForwardThrow` for all 5 archetypes (`Balanced` Vanguard, `Rushdown` Striker, `Spacie` Blitz, `Floaty` Zephyr, `Heavy` Titan).
  - **Per-Player Offset Idle Breathing (`sim/anim.hpp`, `sim/combat.cpp`, `app/renderer.hpp/.cpp`):**
    - Add optional `uint16_t idle_phase_offset = 0u` parameter to `sim::sample_fighter_pose(...)` and `app::interpolate_fighter_pose(...)` (zero change to `sizeof(FighterState) == 68`!).
    - Pass deterministic `static_cast<uint16_t>(slot_idx * 17u)` (on the 60-frame idle loop: P1=0, P2=17, P3=34, P4=51, P5=8, P6=25) in both `sim/combat.cpp` and `app/renderer.cpp` so visuals and hurtboxes remain 100% synced while fighters never breathe in lockstep.
- **Original-IP Cleanliness Sweep (All UI, Code, Tests, Build/Deploy & User Docs):**
  - Remove every mention of Blizzard, Nintendo, Battle.net, Smash, Melee (game title), and third-party character/stage/move names across all UI strings, identifiers, comments, tests, CMake, packaging, deploy configs, and user-facing docs (`docs/hosting-server.md`, `docs/releasing-and-packaging.md`):
    - UI: `"Play Online (Battle.net)"` -> `"Play Online"`, `"Air Dodge Helpless (Melee)"` -> `"Air Dodge Helpless"`, `"FSmash"`/`"USmash"`/`"DSmash"` -> `"FStrong"`/`"UStrong"`/`"DStrong"`, `"##EdgecaseBattleNetModal"` -> `"##EdgecaseOnlineModal"`.
    - Code identifiers: `SmashCamera` -> `ArenaCamera`; `MoveId::ForwardSmash`/`UpSmash`/`DownSmash` -> `MoveId::ForwardStrong`/`UpStrong`/`DownStrong`; `compute_smash64_knockback` -> `compute_knockback`; `smash_tap_x`/`smash_tap_y`/`update_smash_taps`/`kSmashStickThreshold`/`kSmashTapWindow`/`smash_stick_threshold`/`smash_tap_window` -> `flick_tap_x`/`flick_tap_y`/`update_flick_taps`/`kStrongStickThreshold`/`kStrongTapWindow`/`strong_stick_threshold`/`strong_tap_window`.
    - Comments/docs/test fixtures: replace all Nintendo/Blizzard/third-party character, stage, move, and service references with Edgecase-original terminology (`Vanguard`, `Striker`, `Blitz`, `Zephyr`, `Titan`, `Online Lobby`, `Strong Attack`, etc.).

### Non-Goals (Deferred to Pass 4.2 & Pass 4.3)
- New beveled/faceted 3D cyber-armor meshes, animated hex shield, dust/sparks/motion trails, or animated stage backgrounds (**Pass 4.2**).
- True stereo spatial SFX, procedural synthy robot announcer voice (`"3, 2, 1, FIGHT!"`, `"KO!"`, `"GAME!"`), and adaptive procedural synth soundtrack (**Pass 4.3**).
- Changing `FighterState` struct layout (`sizeof == 68` preserved) or adding gameplay items.

### Anti-Goals
- Breaking `sim/` determinism hygiene (must stay 100% fixed-point Q16.16, zero `float`/`double`/RNG/OS calls — `HYGIENE_CLEAN`).
- Causing an on-stage player who runs/jumps off the edge to accidentally magnet-snap backward onto the ledge.
- Desyncing hurtboxes from rendered poses during offset idle breathing, or breaking Animation Studio's ability to inspect/edit/export any built-in clip.
- Leaving `edgecase_app --smoke-test-frames 60` non-deterministic or failing 6P 10,000-frame rollback soak (`desyncs == 0`).

---

## 3. Architectural Approaches Considered

1. **Approach 1 — Direct Fixed-Point `sim/` Upgrade + Shared Deterministic Idle Phase Offset *(Selected)*:**
   - Keeps all gameplay rules (`input_map`, `physics`, `character`) and all keyframe/Bezier clips (`sim/anim.hpp`) inside deterministic `sim/` so hurtboxes, hitboxes, rollback, and Animation Studio stay 100% unified with zero visual/gameplay divergence.
   - *Trade-off:* Because `sim/anim.hpp` and `sim/physics.cpp` change, the golden `--smoke-test-frames 60` simulation checksum updates once to a new bit-exact deterministic baseline verified across all 3 app builds and the 10,000-frame 6P rollback soak.
2. **Approach 2 — Renderer-Only Procedural Pose Layer (`app/renderer.cpp`):**
   - *Rejected:* Would visually twist limbs away from `sim/combat.cpp` bone-attached hitboxes/hurtboxes and wouldn't be editable in Animation Studio.

---

## 4. Technical Architecture Summary

- **`sim/input_map.hpp`:** Update `default_gamepad_binding()`:
  - `b.grab_mask = gamepad_bit(GamepadButton::LeftShoulder) | gamepad_bit(GamepadButton::RightShoulder);`
  - `b.shield_mask = gamepad_bit(GamepadButton::LeftTrigger) | gamepad_bit(GamepadButton::RightTrigger);`
- **`sim/character.hpp` & `sim/physics.cpp`:**
  - `make_base_character_def()`: `ledge_grab_half_w = 0.68`, `ledge_grab_half_h = 0.70`.
  - `try_grab_ledge(...)`:
    - Valid states: `Jump` (`vel.y <= 0.25`), `Fall` (includes `helpless == 1`), `UpSpecial` (`state_frame >= 3`, any `vel.y`), `SideSpecial` (`state_frame >= 4` and `vel.y <= 0.15`).
    - Check forward grab box `(pos.x + offset_x * facing, pos.y + offset_y)` against `(half_w, half_h)`.
    - If not grabbed and fighter is on the offstage side of `ledge` (`(ledge.facing > 0 && pos.x <= ledge.grab_pos.x + 0.35) || (ledge.facing < 0 && pos.x >= ledge.grab_pos.x - 0.35)`), also check rear sweetspot box `(pos.x - offset_x * 0.65 * facing, pos.y + offset_y)` against `(half_w, half_h)`.
    - Snap to `ledge.grab_pos`, `f.facing = ledge.facing`, refresh jumps & 30f invuln, `LedgeHang`.
- **`sim/anim.hpp`, `sim/combat.cpp`, `app/renderer.hpp/.cpp`:**
  - Add `constexpr EaseCurve` presets (`kEaseAnticipate`, `kEaseSnapOut`, `kEaseSmooth`, `kEaseBreath`) and `make_kf(...)` helper in `sim/anim.hpp`.
  - Add `inline constexpr uint16_t kIdleSlotPhaseStep = 17u;` and optional `uint16_t idle_phase_offset = 0u` to `sample_fighter_pose(...)` (only applied when `fighter.action_state == ActionState::Idle` and clip loops) and `interpolate_fighter_pose(...)`.
  - Overhaul base moves + `Hitlag`/`Hitstun`/`Grabbed`/`LedgeHang` + per-`AnimStyle` Idle stances and flagship move overrides (`Balanced`, `Rushdown`, `Spacie`, `Floaty`, `Heavy`).

---

## 5. Verification Plan

1. **Unit Tests:**
   - `test_input_map.cpp`: verify `L1` and `R1` both produce `InputButton::Grab`, `L2` and `R2` both produce `InputButton::Shield`.
   - `test_combat_and_physics.cpp`: verify single-occupant edgehogging, rear-facing offstage ledge grab + auto-turn, rising `UpSpecial` sweetspot grab, `SideSpecial` ledge grab, helpless `Fall` ledge grab, hold-Down suppression, and on-stage outward jump NOT snapping backward onto the ledge.
   - `test_foundation.cpp` / `test_rules_and_di.cpp` / `test_app_helpers.cpp`: verify non-linear `EaseCurve` on upgraded clips, pelvis `ry` pivot on `Jab`/`ForwardTilt`/`DownTilt`/`ForwardThrow`, distinct clips for `Grab` vs `LedgeAttack` vs `ForwardThrow`, multi-frame `Hitstun`, distinct `AnimStyle` Idle & move clips across all 5 styles, and offset Idle poses differing across player slots `0..5` at frame `0`.
2. **Full 4-Config Verification Gate + Determinism Soak:**
   - Debug Studio, Release Studio, Release Player Client (`STUDIO=OFF`), Release Server-Only (`APP=OFF`) — 0 warnings, `8/8` CTest PASS (including 10,000-frame 6P rollback soak with `desyncs=0`), identical bit-exact `--smoke-test-frames 60` checksum across all 3 app builds (`rollbacks=2 desyncs=0 gl_err=0`), and `sim/` `HYGIENE_CLEAN`.

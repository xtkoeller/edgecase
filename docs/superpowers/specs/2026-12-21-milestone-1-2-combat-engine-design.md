# Edgecase — Milestone 1.2 Full Smash 64 Combat, Stage, 3D Bone Poses & Input Mapping Design

**Date:** 2026-12-21  
**Scope:** Phase 1, Milestone 1.2 — Full Smash 64 Fighter FSM & 15-Move + Shield/Grab/Throw Combat Kit for `CharacterId::Base`, Data-Driven Stage/Platforms/Ledges/Blast Zones, Fixed-Point 3D Bone Keyframe Animations & Limb-Attached Hurtboxes/Hitboxes, Deterministic Projectiles, and Zero-Dependency Keyboard & Controller Input Mapping.

---

## 1. Intent & Why

Milestone 1.1 established the deterministic `Q16.16` math core, 19-bone humanoid skeleton FK, `Xorshift32` PRNG, compact 6-player `FrameInputs`, `CharacterDef` registry, and padding-free 716-byte `GameState`.

Milestone 1.2 brings the actual **Super Smash Bros. (64)** gameplay loop to life inside `sim/` so that:
1. Every core competitive mechanic (ground/air locomotion, short-hop/full-hop, platform drop-through, full Smash 64 move matrix with tilts/smashes/aerials/specials, projectiles, shield/roll/shield-break, grab/throw, crouch-cancel, hitlag, Smash 64 knockback + high hitstun, linear launch-velocity decay, single-occupant edgehogging with all 4 ledge options, and blast-zone ringouts + respawn) runs deterministically headlessly at 60 Hz for up to 6 fighters.
2. Hurtboxes and hitboxes literally ride the 19-bone 3D skeleton evaluated from data-driven keyframe animation clips (`AnimClip`), guaranteeing zero drift when Phase 2 renders the exact same skeleton in OpenGL.
3. Stages (`StageDef`), moves (`MoveDef`), and animations (`AnimClip`) are clean read-only data structs ready for future user editors, and all fighters consume plain `FrameInputs` so a single-player feel-test dummy plugs in with zero special-case engine code.
4. Both **keyboard** (including walk/tilt modifier and SOCD cleaning) and **gamepad/controller** inputs map cleanly and deterministically into `PlayerInput`, ready to wire directly to SDL3 events in Phase 2.

---

## 2. Goals, Non-Goals, and Anti-Goals

### Goals (Milestone 1.2)
- Expand `FighterState` / `ActionState` in `sim/state.hpp` cleanly while preserving `std::is_trivially_copyable_v`, `std::is_standard_layout_v`, and `std::has_unique_object_representations_v` (zero implicit padding).
- Implement data-driven **Stage geometry** (`sim/stage.hpp`): `StageId::Arena` (main solid AABB stage + 3 pass-through platforms + 2 single-occupant ledges + blast zones + respawn point).
- Implement data-driven **Move table** (`sim/moves.hpp`) covering the complete lean Smash 64 kit for `CharacterId::Base` (no air-dodge, no side-special, no smash charging):
  - **7 Ground Attacks:** `Jab`, `ForwardTilt`, `UpTilt`, `DownTilt`, `ForwardSmash`, `UpSmash`, `DownSmash`
  - **5 Aerial Attacks:** `NeutralAir`, `ForwardAir`, `BackAir`, `UpAir`, `DownAir` (meteor spike)
  - **3 Specials:** `NeutralSpecial` (spawns deterministic `ProjectileState`), `UpSpecial` (rising recovery + helpless fall), `DownSpecial` (defensive/burst attack)
  - **4 Ledge Options:** `LedgeClimb`, `LedgeAttack`, `LedgeRoll`, `LedgeDrop`
  - **Shield, Roll, ShieldBreak, Grab, ForwardThrow, BackThrow, Crouch (with `0.67` crouch-cancel)**
- Implement data-driven **3D Bone Keyframe Animations** (`sim/anim.hpp`) using sparse `BoneKey` frames + deterministic fixed-point shortest-path `Angle16` interpolation driving `evaluate_skeleton(...)`.
- Implement **Physics, Locomotion, Stage/Platform/Ledge Collision & Blast Zones** (`sim/physics.hpp`, `sim/physics.cpp`).
- Implement **Bone-Bound Hurtbox/Hitbox Combat, Hitlag, Smash 64 Knockback, Hitstun, Shield & Grab Resolution** (`sim/combat.hpp`, `sim/combat.cpp`).
- Wire the complete deterministic pipeline into `sim/sim.cpp` (`step_frame`).
- Implement **Zero-Dependency Keyboard & Controller Input Mapping** (`sim/input_map.hpp`) with rebindable bindings, SOCD cleaning, keyboard walk/tilt modifier, gamepad deadzone/quantization, and out-of-the-box P1/P2 keyboard + controller defaults.
- Add comprehensive CTest unit & integration tests (`tests/test_combat_and_physics.cpp` + `tests/test_input_map.cpp`, keeping all 16 Milestone 1.1 tests green).

### Non-Goals (Deferred to Later Milestones)
- Rollback snapshot ring buffer and resimulation loop (**Milestone 1.3**).
- 6-player 10,000-frame artificial-latency soak harness (**Milestone 1.4**).
- SDL3 windowing/event capture, OpenGL 3D skeleton renderer, Dear ImGui editors, audio, networking transport, and additional roster fighters beyond `CharacterId::Base` (**Phase 2+**).
- Smash 64 Z-canceling / SDI / tech rolls (can layer onto `Landing` / `Hitlag` / `Hitstun` cleanly in Phase 2 feel tuning without changing `GameState` architecture).

### Anti-Goals (Failure Conditions)
- Any `float`, `double`, `long double`, `<cmath>`, OS headers, SDL3/OpenGL/ImGui headers, or heap allocations inside `sim/`.
- Implicit struct padding bytes in `GameState` or its sub-structs (`has_unique_object_representations_v` must always hold).
- Storing bone matrices, `AnimClip` pointers, or `MoveDef` pointers inside `GameState`.
- Non-deterministic iteration order or unguarded out-of-range array accesses on player/move/stage/bone indices.

---

## 3. Constraints

- All Milestone 1.1 Global Constraints continue to hold (C++20, `/W4 /permissive-` warning-clean on MSVC 14.50 and `-Wall -Wextra -Wpedantic` clean on GCC/Clang, zero external deps in `edgecase_sim`, exact 60 Hz tick, `kMaxPlayers = 6`).
- Single-frame simulation performance must stay well under `1.0 ms` (targeting `< 0.1 ms` for 6 active fighters including skeleton FK + combat checks).

---

## 4. Approaches Considered & Decision

1. **Approach 1 — Playable Vertical Slice (6 Starter Moves):** Fast path covering 1–2 moves per category.
2. **Approach 2 — Bare-Minimum Spec Gate (2 Attacks, Flat Stage):** Fastest to 1.3/1.4, minimal combat coverage.
3. **Approach 3 — Full Smash 64 Combat Kit Now (~15 Moves + Shield + Grab/Throw + Keyboard/Controller Mapping — Selected):** Build the complete lean Smash 64 combat matrix and zero-dependency keyboard/controller button mapper in Milestone 1.2 so the combat engine is mechanically complete before rollback (1.3) and Phase 2 rendering.

**Decision:** User selected **Approach 3** plus keyboard and controller button mapping.

---

## 5. Architecture & Module Design

### 5.1 File Layout Additions
```text
sim/
├── fixed.hpp          # (existing) Add int64_t dist_sq_2d_raw helper if needed for circle/sphere checks
├── rng.hpp            # (existing)
├── input.hpp          # (existing)
├── input_map.hpp      # NEW: KeyboardState/Binding & GamepadState/Binding -> PlayerInput (zero-dep)
├── skeleton.hpp       # (existing)
├── character.hpp      # (existing) Add bone-attached HurtboxDef array (kMaxHurtboxes = 7)
├── stage.hpp          # NEW: StageId, StageDef, PlatformDef, LedgeDef, get_stage_def
├── moves.hpp          # NEW: MoveId, HitboxDef, MoveDef, get_move_def
├── anim.hpp           # NEW: Sparse BoneKey keyframes, AnimClip, sample_fighter_pose
├── state.hpp          # UPDATED: Expanded ActionState & FighterState (padding-free 68 B -> 812 B GameState)
├── physics.hpp/.cpp   # NEW: Movement FSM, jumpsquat/jumps, gravity, decay, stage/plat/ledge/blast zones
├── combat.hpp/.cpp    # NEW: Bone-bound hurtbox/hitbox checks, Smash 64 KB/hitlag/hitstun, shield, grab/throw
└── sim.hpp/.cpp       # UPDATED: Full deterministic step_frame pipeline
tests/
├── test_foundation.cpp         # (existing, stays 100% passing)
├── test_combat_and_physics.cpp # NEW: Physics, FSM, stage/ledge/blast, all move categories, shield, grab/throw
└── test_input_map.cpp          # NEW: Keyboard SOCD/walk-mod/rebinding & Gamepad deadzone/quantization
```

---

### 5.2 Updated `ActionState` & `FighterState` (`sim/state.hpp`)

- **`ActionState : uint8_t`** (preserves `0..13`, adds `14..23`):
  ```text
  0  Inactive      8  LedgeHang     16 Crouch
  1  Idle          9  Respawn       17 Landing
  2  Run          10  LedgeClimb    18 Shield
  3  Jump         11  LedgeAttack   19 ShieldBreak
  4  Fall         12  LedgeRoll     20 Roll
  5  Attack       13  LedgeDrop     21 Grab
  6  Hitlag       14  Walk          22 GrabHold
  7  Hitstun      15  Jumpsquat     23 Grabbed
  ```
- **`FighterState` (68 bytes exact, alignment 4, zero implicit padding):**
  - Existing fields: `Vec2 pos`, `Vec2 vel`, `Vec2 knockback_vel`, `Fixed32 damage`, `PlayerInput prev_input`
  - Added 4-byte field: `Fixed32 shield_hp` (max `50.0`)
  - 2-byte fields (8 total = 16 bytes): `state_frame`, `hitlag_frames`, `hitstun_frames`, `invuln_frames`, `ledge_cooldown`, `active_move_id`, `shieldstun_frames`, `grab_timer`
  - 1-byte fields (16 total = 16 bytes): `character_id`, `action_state`, `facing`, `stocks`, `jumps_remaining`, `grounded`, `active`, `grabbed_ledge`, `hit_targets_mask` (6-bit per-swing hit-once bitmask), `grab_partner` (`-1` none or `0..5`), `drop_through_timer`, `fast_falling`, `smash_tap_x`, `smash_tap_y`, `helpless`, `_pad` (`0`)
  - `static_assert(sizeof(FighterState) == 68 && std::has_unique_object_representations_v<FighterState>)`
- **`ProjectileState`:** Unchanged (24 bytes). Combat stats (damage, knockback, angle, radius) resolve from `get_move_def(static_cast<MoveId>(proj.move_id))`.
- **`GameState`:** `4 + 4 + 8 + (6 * 68) + (16 * 24) + 1 + 3 = 812 bytes`, preserving `static_assert(std::has_unique_object_representations_v<GameState>)`.

---

### 5.3 Data-Driven Stage (`sim/stage.hpp`)

- `enum class StageId : uint8_t { Arena = 0, Count = 1 };`
- `inline constexpr std::size_t kMaxPlatforms = 4;`
- `struct PlatformDef { Fixed32 x_min{}; Fixed32 x_max{}; Fixed32 y{}; };`
- `struct LedgeDef { Vec2 grab_pos{}; Vec2 stand_pos{}; int8_t facing{1}; };`
- `struct StageDef`:
  - Solid main body AABB: `floor_x_min`, `floor_x_max`, `floor_y`, `bottom_y`
  - Pass-through platforms: `std::array<PlatformDef, kMaxPlatforms> platforms`, `uint8_t platform_count`
  - Ledges: `std::array<LedgeDef, kMaxLedges> ledges` (index `0` left ledge, index `1` right ledge)
  - Blast zones: `blast_x_min`, `blast_x_max`, `blast_y_min`, `blast_y_max`
  - Respawn point: `Vec2 respawn_pos`
- **Default `StageId::Arena` (Battlefield / Dream Land classic layout):**
  - Solid stage: `x ∈ [-14, +14]`, `floor_y = 0`, `bottom_y = -6`
  - 3 pass-through platforms: Left `[-10, -4]` at `y = 4`, Right `[+4, +10]` at `y = 4`, Top `[-3.5, +3.5]` at `y = 8`
  - Left ledge: `grab_pos = (-14, 0)`, `stand_pos = (-13, 0)`, `facing = +1`
  - Right ledge: `grab_pos = (+14, 0)`, `stand_pos = (+13, 0)`, `facing = -1`
  - Blast zones: `x ∈ [-32, +32]`, `y ∈ [-18, +28]`
  - Respawn point: `(0, 10)`
- `const StageDef& get_stage_def(StageId id)` safely clamps out-of-range IDs to `StageId::Arena`.

---

### 5.4 Character Hurtboxes, Move Table & 3D Bone Keyframe Animations

- **Bone-Attached Hurtboxes (`sim/character.hpp`):**
  - `inline constexpr std::size_t kMaxHurtboxes = 7;`
  - `struct HurtboxDef { BoneId bone; Vec3 local_offset; Fixed32 radius; };`
  - Added to `CharacterDef` (static read-only data): 7 overlapping spheres covering `Head` (`r = 0.24`), `Chest` (`r = 0.28`), `Pelvis` (`r = 0.26`), `ElbowL` (`r = 0.16`), `ElbowR` (`r = 0.16`), `KneeL` (`r = 0.18`), `KneeR` (`r = 0.18`).
- **Full Smash 64 Move Table (`sim/moves.hpp`):**
  - `enum class MoveId : uint16_t`:
    `None = 0`, `Jab`, `ForwardTilt`, `UpTilt`, `DownTilt`, `ForwardSmash`, `UpSmash`, `DownSmash`, `NeutralAir`, `ForwardAir`, `BackAir`, `UpAir`, `DownAir`, `NeutralSpecial`, `UpSpecial`, `DownSpecial`, `LedgeAttack`, `Grab`, `ForwardThrow`, `BackThrow`, `NeutralSpecialProjectile`, `Count`.
  - `inline constexpr std::size_t kMaxHitboxesPerMove = 2;`
  - `struct HitboxDef`: `BoneId bone`, `Vec3 local_offset`, `Fixed32 radius`, `uint16_t start_frame`, `uint16_t end_frame`, `Fixed32 damage`, `Fixed32 kb_base`, `Fixed32 kb_scaling` (representing $s$ in the Smash 64 formula, i.e., `scaling_percent / 100`), `Angle16 launch_angle`, `uint8_t priority`, `uint8_t is_grab`, `uint8_t unblockable`.
  - `struct MoveDef`: `MoveId id`, `uint16_t total_frames`, `uint16_t landing_lag_frames`, `uint8_t is_aerial`, `uint8_t spawns_projectile`, `uint8_t projectile_spawn_frame`, `uint8_t grants_up_special_boost`, `Fixed32 boost_vel_x`, `Fixed32 boost_vel_y`, `Fixed32 proj_speed`, `uint16_t proj_lifetime`, `std::array<HitboxDef, kMaxHitboxesPerMove> hitboxes`, `uint8_t hitbox_count`.
  - **Representative Smash 64 Frame Data for `CharacterId::Base`:**
    - `Jab`: total 16f, active 3–5f, `HandR`, `d=4`, `b=12`, `s=0.35`, `angle=45°`
    - `ForwardTilt`: total 24f, active 6–9f, `FootR`, `d=9`, `b=20`, `s=0.75`, `angle=38°`
    - `UpTilt`: total 24f, active 5–10f, `HandR`, `d=8`, `b=25`, `s=0.80`, `angle=84°` (combo launcher)
    - `DownTilt`: total 22f, active 5–8f, `FootR`, `d=7`, `b=18`, `s=0.65`, `angle=72°`
    - `ForwardSmash`: total 38f, active 11–15f, `HandR`, `d=16`, `b=32`, `s=1.08`, `angle=36°` (primary horizontal KO)
    - `UpSmash`: total 38f, active 9–13f, `Head`, `d=15`, `b=30`, `s=1.10`, `angle=86°` (vertical KO)
    - `DownSmash`: total 36f, active 8–13f, `FootR` + `FootL`, `d=14`, `b=28`, `s=1.00`, `angle=32°` (front/back sweep)
    - `NeutralAir`: total 30f, lag 10f, active 4–16f, `FootR`, `d=9`, `b=18`, `s=0.72`, `angle=45°`
    - `ForwardAir`: total 32f, lag 12f, active 8–12f, `HandR`, `d=12`, `b=24`, `s=0.95`, `angle=38°`
    - `BackAir`: total 30f, lag 12f, active 6–11f, `FootL`, `d=13`, `b=26`, `s=0.98`, `angle=142°` (launches behind attacker!)
    - `UpAir`: total 28f, lag 10f, active 5–10f, `FootR`, `d=10`, `b=22`, `s=0.85`, `angle=82°`
    - `DownAir`: total 34f, lag 14f, active 9–14f, `FootR`, `d=12`, `b=22`, `s=0.92`, `angle=275°` (meteor spike downward!)
    - `NeutralSpecial`: total 32f, spawns `NeutralSpecialProjectile` on frame 12 (`speed=0.42/f`, `lifetime=90f`, `d=6`, `b=14`, `s=0.45`, `angle=45°`, `radius=0.28`)
    - `UpSpecial`: total 34f, active 5–18f, `HandR`, `d=10`, `b=26`, `s=0.82`, `angle=78°`, applies rising burst `vel_y = 0.72` (+ slight horizontal steering from stick X) on frame 4, transitions to `Fall` with `helpless = 1`
    - `DownSpecial`: total 28f, active 4–10f, `Chest` (`r=0.65`), `d=8`, `b=24`, `s=0.68`, `angle=65°` (fast radial burst)
    - `LedgeAttack`: total 26f, active 8–12f, `HandR`, `d=8`, `b=20`, `s=0.65`, `angle=40°` (brief invuln frames `0..9`)
    - `Grab`: total 24f, active 6–8f, `HandR`, `r=0.48`, `is_grab=1`
    - `ForwardThrow`: total 20f, release frame 8, `d=10`, `b=32`, `s=0.85`, `angle=42°`, `unblockable=1`
    - `BackThrow`: total 22f, release frame 9, `d=11`, `b=34`, `s=0.90`, `angle=138°`, `unblockable=1`
- **Data-Driven 3D Bone Keyframe Animations (`sim/anim.hpp`):**
  - Sparse keyframe representation: `struct BoneKey { BoneId bone; Vec3 offset; Angle16 rx, ry, rz; };`, `struct AnimKeyframe { uint16_t frame; std::array<BoneKey, 8> keys; uint8_t key_count; };`, `struct AnimClip { std::array<AnimKeyframe, 4> keyframes; uint8_t keyframe_count; uint8_t loop; };`.
  - Fixed-point shortest-path `lerp_angle(Angle16 a, Angle16 b, Fixed32 t)` computes `static_cast<Angle16>(a + ((int32_t(static_cast<int16_t>(b - a)) * t.raw) >> kFracBits))` — 100% deterministic integer math, wraps cleanly across `0°/360°`.
  - `SkeletonLocalPose sample_local_pose(CharacterId cid, ActionState state, MoveId move, uint16_t state_frame)` selects the clip for the current state/move, interpolates keyframes, and `SkeletonWorldPose sample_fighter_pose(const FighterState& f)` feeds it directly into `evaluate_skeleton(Vec3{f.pos.x, f.pos.y, 0}, f.facing, def.rest_offsets, local)`.
  - Distinct 3D poses authored for locomotion (`Idle`, `Walk`, `Run`, `Crouch`, `Jumpsquat`, `Jump`, `Fall`, `Landing`, `Shield`, `ShieldBreak`, `Roll`, `Hitlag`, `Hitstun`, `LedgeHang`, `LedgeClimb`, `LedgeRoll`, `Grab`, `GrabHold`, `Grabbed`, `Respawn`) and all attack moves (`Jab` right punch, `ForwardTilt`/`DownSmash`/`Aerials` leg/arm extensions, `UpSmash` headbutt/uppercut, `DownAir` downward stomp, `UpSpecial` rising uppercut, etc.).

---

### 5.5 Smash 64 Physics, FSM, Ledges & Blast Zones (`sim/physics.hpp`, `sim/physics.cpp`)

- **Constants (all `Fixed32`, tunable — builder call: world-scaled 1:5 from Smash 64 internal units so dimensionless decay/hitstun ratio matches Smash 64 exactly):**
  - `kKbToVelScale = Fixed32::from_ratio(6, 1000)` (`0.006` = Smash 64 `0.03 / 5`; converts KB units into Edgecase units/frame so `KB = 100 -> 0.60 u/f`, `KB = 200 -> 1.20 u/f`)
  - `kLaunchDecayPerFrame = Fixed32::from_ratio(51, 5000)` (`0.0102` = Smash 64 `0.051 / 5`; exact same 1:5 scale so launch velocity decays in `0.588 * KB` frames matching `hitstun = 0.533 * KB` frames and producing `ForwardSmash` / `UpSmash` KOs on `StageId::Arena` at ~95–135%)
  - `kTumbleKbThreshold = Fixed32::from_int(55)` (grounded hits below this threshold slide along the floor; hits at/above or with upward angle lift airborne)
  - `kHitstunBounceRestitution = Fixed32::from_ratio(3, 4)` (`0.75` restitution when `Hitstun` contacts floor/walls/ceiling, so grounded `DownAir` meteors bounce victims upward Smash 64 style)
  - `kHitstunMultiplier = Fixed32::from_ratio(533, 1000)` (`floor(0.533 * KB)`)
  - `kCrouchCancelRatio = Fixed32::from_ratio(67, 100)` (`0.67`)
  - `kShieldMaxHp = Fixed32::from_int(50)`
  - `kShieldDrainPerFrame = Fixed32::from_ratio(12, 100)`
  - `kShieldRegenPerFrame = Fixed32::from_ratio(8, 100)`
  - `kStickDeadzone = Fixed32::from_ratio(20, 100)` (`0.20`)
  - `kSmashStickThreshold = Fixed32::from_ratio(75, 100)` (`0.75`)
  - `kSmashTapWindow = 5` frames (if `smash_tap_x <= 5` when pressing `Attack` with `|stick_x| >= 0.75`, triggers Smash; else Tilt!)
- **Input-to-Action Rules:**
  - **Ground (`Idle`/`Walk`/`Run`/`Crouch`):**
    - `Attack` / `Special` / `Grab` / `Shield` priority vs. tap-jump: explicit `InputButton::Jump` pressed always enters `Jumpsquat` (`def.jumpsquat_frames = 4`). Tap-jump (`stick_y >= 0.75 && smash_tap_y <= 3`) ONLY triggers when the player's `PlayerInput` has `InputButton::TapJumpEnabled` (bit 10) set AND neither `Attack` nor `Special` is pressed on that same frame.
    - **`Jumpsquat` (`4` frames):** Supports Smash 64 **jump-cancel** into `UpSmash` (if `Attack` pressed while `stick_y >= 0.50`) or `UpSpecial` (if `Special` pressed while `stick_y >= 0.50`) so controller tap-jump flicks into Up-Smash/Up-Special never whiff. On exiting `Jumpsquat`: if `Jump` button (or tap-jump `stick_y >= 0.75` with `TapJumpEnabled`) is still held -> `full_hop_vel`, else -> `short_hop_vel`! Transitions to `Jump`.
    - `Grab` pressed OR (`Shield` held && `Attack` pressed) -> `Grab` (active `MoveId::Grab`).
    - `Shield` held -> `Shield` (if `|stick_x| >= 0.75` and `smash_tap_x <= 4` while shielding -> `Roll` in stick direction with invuln frames `3..15`, total `24` frames!).
    - `Special` pressed -> `UpSpecial` (`stick_y >= 0.50`), `DownSpecial` (`stick_y <= -0.50`), or `NeutralSpecial`.
    - `Attack` pressed -> if `|stick_x| >= |stick_y|` and `|stick_x| >= 0.25`: `ForwardSmash` (if `|stick_x| >= 0.75 && smash_tap_x <= 5`) else `ForwardTilt` (turns fighter toward stick X); else if `stick_y >= 0.25`: `UpSmash` or `UpTilt`; else if `stick_y <= -0.25`: `DownSmash` or `DownTilt`; else `Jab`.
    - Down on a pass-through platform (`stick_y <= -0.75 && smash_tap_y <= 4`) -> sets `drop_through_timer = 10` and enters `Fall` (`grounded = 0`)!
    - Holding Down (`stick_y <= -0.50`) on solid floor (or slow tilt on platform) -> `Crouch`.
    - Horizontal stick (`0.20 <= |stick_x| < 0.70`) -> `Walk`; (`|stick_x| >= 0.70`) -> `Run`.
  - **Air (`Jump`/`Fall`, non-helpless):**
    - `Special` pressed -> `UpSpecial`, `DownSpecial`, or `NeutralSpecial`.
    - `Attack` pressed -> `UpAir` (`stick_y >= 0.35 && |stick_y| >= |stick_x|`), `DownAir` (`stick_y <= -0.35 && |stick_y| >= |stick_x|`), `ForwardAir` (stick X matches `facing`), `BackAir` (stick X opposes `facing`), else `NeutralAir`.
    - `Jump` pressed — OR (`TapJumpEnabled` set && `stick_y >= 0.75 && smash_tap_y <= 3` && no `Attack`/`Special` pressed) — while `jumps_remaining > 0` -> double jump (`vel.y = def.double_jump_vel`, `jumps_remaining--`, `fast_falling = 0`).
    - Fast-fall: while `vel.y < 0` and `stick_y <= -0.75` and `smash_tap_y <= 4`, set `fast_falling = 1` (`vel.y = -def.fast_fall_speed`).
  - **LedgeHang (Single-Occupant Edgehogging):**
    - While airborne (`Jump`/`Fall`/`Attack` during `UpSpecial`), `vel.y <= 0`, `ledge_cooldown == 0`, not holding Down (`stick_y > -0.50`), check both stage ledges: if `stage.ledge_occupant[L] == -1` AND fighter's ledge grab box overlaps `ledge.grab_pos`, snap to `ledge.grab_pos`, set `stage.ledge_occupant[L] = player_index`, `grabbed_ledge = L`, `facing = ledge.facing`, `action_state = ActionState::LedgeHang`, `vel = knockback_vel = 0`, `helpless = 0`, `jumps_remaining = def.max_jumps`, `invuln_frames = 30`.
    - From `LedgeHang` (after 4-frame grace window so grab input doesn't misfire):
      - **Drop:** Stick away or Down -> release ledge, `ledge_cooldown = 20`, enter `LedgeDrop` -> `Fall`.
      - **Climb:** Stick toward stage or `Jump` -> `LedgeClimb` (16f, invuln 0..12, moves to `ledge.stand_pos`, ends in `Idle`, releases ledge).
      - **Attack:** `Attack` or `Special` -> `LedgeAttack` (26f, invuln 0..9, moves to `ledge.stand_pos` with `MoveId::LedgeAttack`, releases ledge).
      - **Roll:** `Shield` or `Grab` -> `LedgeRoll` (28f, invuln 0..16, moves inward `3.5` units onto stage from `ledge.stand_pos`, releases ledge).
  - **GrabHold & Grabbed:**
    - On `Grab` connect: attacker enters `GrabHold` (`grab_timer = 90`), victim enters `Grabbed` positioned `0.85 * facing` in front of attacker (`vel = knockback_vel = 0`, `grab_partner = attacker`).
    - During `GrabHold`: pressing Forward stick / `Attack` starts `ForwardThrow`; pressing Back stick starts `BackThrow`. On throw release frame (or if attacker gets hit / `grab_timer == 0`), release `grab_partner` cleanly; on throw release, apply throw damage, Smash 64 knockback, and hitstun to victim!
  - **Hitstun Surface Collision & Grounded Meteors (builder call):**
    - While in `ActionState::Hitstun`, contacting the solid stage floor, walls, underside, or a pass-through platform (when descending with `knockback_vel.y + vel.y < 0` and `drop_through_timer == 0`) **bounces** the fighter by reflecting the normal component of `knockback_vel` scaled by `kHitstunBounceRestitution` (`0.75`) while remaining in `Hitstun`.
    - Grounded hits with downward angle (e.g., `DownAir` meteor `275°`) reflect their downward `knockback_vel.y` upward by `0.75` and lift the victim airborne into `Hitstun` (classic Smash 64 grounded meteor bounce).
    - Grounded hits with `KB < kTumbleKbThreshold` (`55`) and shallow/horizontal launch angle (`sin(angle) < 0.25`) — including crouch-canceled low-KB pokes (`r = 0.67`) — stay grounded and slide horizontally along the floor while in `Hitstun`.
  - **Blast Zones & Respawn:**
    - Check `pos.x < blast_x_min || pos.x > blast_x_max || pos.y < blast_y_min || (pos.y > blast_y_max && (action_state == Hitstun || action_state == Hitlag))`.
    - Release any occupied ledge or grab partner cleanly.
    - If `stocks > 0`, decrement `stocks`. If `stocks > 0` (or if match started with `0` infinite stocks? Let's make `stocks == 0` on KO mean eliminated when `stocks` just transitioned `1 -> 0`; wait — let's keep it crystal clear: if `stocks > 1` -> `--stocks` and enter `Respawn`; if `stocks == 1` -> `stocks = 0`, enter `ActionState::Inactive` and `active = 0`! If `stocks == 0` already when KO'd (infinite-stock training mode!) -> keep `stocks = 0` and enter `Respawn`! That cleanly supports BOTH competitive stock matches AND infinite-stock training lab!).
    - `Respawn`: placed at `stage.respawn_pos`, `damage = 0`, `shield_hp = kShieldMaxHp`, `vel = knockback_vel = 0`, `invuln_frames = 120`, `jumps_remaining = def.max_jumps`, `helpless = 0`; exits to `Fall` after 45 frames (or immediately on stick/button input after 10 frames).

---

### 5.6 Combat Resolution & Knockback (`sim/combat.hpp`, `sim/combat.cpp`)

- **Circle-vs-Circle 2D Overlap (Overflow-Safe `int64_t`):**
  - Project bone-attached hitbox center `(hx, hy)` and hurtbox center `(dx, dy)` onto the 2D XY gameplay plane.
  - Overlap iff `dx_raw^2 + dy_raw^2 <= (r1_raw + r2_raw)^2` computed in `uint64_t` (using `abs_raw_u64` with scaling guard if needed — zero `Fixed32` overflow!).
- **Smash 64 Knockback Formula (`compute_smash64_knockback`):**
  $$KB = \left(\left(\left(\left(\frac{p}{10} + \frac{p \cdot d}{20}\right) \cdot w \cdot 1.4\right) + 18\right) \cdot s + b\right) \cdot r$$
  - `p` = post-hit percentage (`clamp(defender.damage + d, 0, 999)`).
  - `hitstun = floor_int(KB * 0.533)`.
  - `hitlag = max(3, floor_int(d / 3) + 3)` frames.
  - Launch angle mirrored when attacker faces `-1`: `Angle16 eff_angle = (facing < 0) ? static_cast<Angle16>(kAngle180 - launch_angle) : launch_angle`.
  - `launch_speed = KB * kKbToVelScale`; `knockback_vel = { cos_bam(eff_angle) * launch_speed, sin_bam(eff_angle) * launch_speed }`.
- **Hit Priority & Trade Rules:**
  - Iterate attackers `0..kMaxPlayers-1`, active hitboxes sorted by `priority` (lowest first), defenders `0..kMaxPlayers-1` (`defender != attacker`), hurtboxes `0..kMaxHurtboxes-1`.
  - Simultaneous trades are computed symmetrically against start-of-combat poses (so P1 and P2 hitting each other on the exact same frame trade cleanly rather than P1 always winning via slot-index bias!).
  - Same-swing repeat hits prevented via `attacker.hit_targets_mask |= (1u << defender_idx)` (cleared whenever a new move starts).

---

### 5.7 Zero-Dependency Keyboard & Controller Input Mapping (`sim/input_map.hpp`)

- **Logical Key & Gamepad Types (zero SDL3/OS headers; pure C++20):**
  - `enum class KeyCode : uint16_t` covering `None`, `A..Z`, `Digit0..Digit9`, `ArrowUp`, `ArrowDown`, `ArrowLeft`, `ArrowRight`, `Space`, `Enter`, `LeftShift`, `RightShift`, `LeftCtrl`, `RightCtrl`, `Tab`, `Comma`, `Period`, `Slash`, `Semicolon`, `Quote`, `BracketLeft`, `BracketRight`, `Escape`, `Count`.
  - `struct KeyboardState { std::array<uint8_t, kKeyCodeCount> down{}; };` with `set(KeyCode, bool)` and `is_down(KeyCode)` bounds-checked helpers.
  - `struct KeyboardBinding`: `move_left`, `move_right`, `move_up`, `move_down`, `walk_modifier`, `jump`, `attack`, `special`, `grab`, `shield`, `taunt`, `int8_t walk_stick_mag{70}` (~55% stick when holding walk modifier — allows walks and tilts on keyboard!), `uint8_t tap_jump{0}` (OFF by default on keyboard so `W` never burns jump; sets `InputButton::TapJumpEnabled` when `1`).
  - Presets: `default_keyboard_p1_binding()` (`A/D/W/S`, `LeftShift` walk, `Space` Jump, `J` Attack, `K` Special, `L` Shield, `I` Grab, `U` Taunt, `tap_jump = 0`) and `default_keyboard_p2_binding()` (`Arrow` keys, `RightShift` walk, `Enter` Jump, `N` Attack, `M` Special, `Comma` Shield, `Period` Grab, `Slash` Taunt, `tap_jump = 0`).
  - `PlayerInput map_keyboard_to_input(const KeyboardState&, const KeyboardBinding&)`:
    - Applies SOCD neutralization (`left && right -> 0`, `up && down -> 0`).
    - Outputs `±127` (or `±walk_stick_mag` when `walk_modifier` held), also sets `InputButton::Up/Down/Left/Right` flags matching directional keys alongside action buttons and `InputButton::TapJumpEnabled` if `binding.tap_jump != 0`.
  - `enum class GamepadButton : uint8_t`: `South`, `East`, `West`, `North`, `LeftShoulder`, `RightShoulder`, `LeftTrigger`, `RightTrigger`, `DPadUp`, `DPadDown`, `DPadLeft`, `DPadRight`, `Select`, `Start`, `Count`.
  - `struct GamepadState { int16_t left_stick_x{0}; int16_t left_stick_y{0}; uint16_t buttons{0}; };`
  - `struct GamepadBinding`: `uint16_t jump_mask`, `attack_mask`, `special_mask`, `grab_mask`, `shield_mask`, `taunt_mask`, `int16_t deadzone{4915}` (~15% of 32767), `uint8_t invert_y{0}` (`1` flips Y-down raw axes such as SDL gamepad Y into `+Y` up!), `uint8_t dpad_as_stick{1}` (`1` uses D-pad as digital stick fallback when the analog stick is inside `deadzone`), `uint8_t tap_jump{1}` (ON by default on controller — sets `InputButton::TapJumpEnabled` in `PlayerInput::buttons`, rebindable per player).
  - Preset `default_gamepad_binding()` *(builder call — avoids D-pad conflict)*: `North|West` Jump, `South` Attack, `East` Special, `RightShoulder|LeftTrigger|RightTrigger` Shield, `LeftShoulder` Grab, `Select` Taunt; all 4 D-pad directions cleanly serve as digital stick fallback when `dpad_as_stick == 1` and the analog stick is neutral.
  - `PlayerInput map_gamepad_to_input(const GamepadState&, const GamepadBinding&)`:
    - Pure integer rescaling: clamps `-32768` to `-32767`, zeros axes inside `deadzone`, rescales `[deadzone, 32767]` smoothly into `[1, 127]` via `int64_t` integer arithmetic (zero floats!), handles `invert_y`, and maps `GamepadButton` masks to `InputButton`.

---

## 6. Verification & Test Plan (Milestone 1.2)

1. **`tests/test_foundation.cpp`** (existing 16 tests): Updated for new `sizeof(FighterState) == 68` / `sizeof(GameState) == 812` and updating the stub-era `state_frame == 1000u` assertion in `test_init_and_step_frame_determinism` *(builder call: active synthetic inputs now trigger FSM transitions that reset `state_frame`, so assert `frame == 1000`, `stage_timer == 1000`, and frame-by-frame checksum equality on active inputs, plus `state_frame` monotonicity on neutral inputs)*; all 16 tests stay 100% green.
2. **`tests/test_combat_and_physics.cpp`:**
   - **Locomotion & Jumps:** Walk vs. Run speed, Jumpsquat -> Short-hop vs. Full-hop apex difference, double-jump exhaustion & reset on landing, fast-fall speed increase, per-player `TapJumpEnabled` (OFF ignores stick-Up jump; ON triggers ground/air jump + `Jumpsquat` → `UpSmash`/`UpSpecial` jump-cancel).
   - **Stage, Platforms & Blast Zones:** Solid stage landing & wall collision, landing on pass-through platforms from above, jumping up through platforms without hitting head, pressing Down to drop through platforms, side/bottom blast-zone KO decrementing stock & entering `Respawn`, top blast-zone only KOs during `Hitstun`/`Hitlag` (high jump survives), infinite-stock (`stocks == 0`) respawns cleanly, last stock eliminates (`active == 0`).
   - **Ledges (Single-Occupant Edgehogging):** Airborne fighter snaps to unoccupied ledge, second fighter CANNOT grab occupied ledge (edgehogging!), and all 4 ledge options (`LedgeClimb`, `LedgeAttack`, `LedgeRoll`, `LedgeDrop`) execute and release `stage.ledge_occupant`.
   - **Full Move Kit & Bone-Driven Combat:** Verify tilt vs. smash stick-tap detection, every attack category (`Jab`, `ForwardTilt`, `UpTilt`, `DownTilt`, `ForwardSmash`, `UpSmash`, `DownSmash`, `NeutralAir`, `ForwardAir`, `BackAir` launching behind, `UpAir`, `DownAir` meteor downward, `NeutralSpecial` spawning & hitting via `ProjectileState`, `UpSpecial` rising & entering `helpless`, `DownSpecial`), verify `hit_targets_mask` prevents multi-frame double-hit, verify simultaneous trade symmetry (P1 and P2 hitting on same frame both take damage/knockback!).
   - **Smash 64 Knockback, Crouch-Cancel, Hitlag & Decay:** Exact `KB` formula check, `hitstun == floor(0.533 * KB)`, `Crouch` reduces knockback by `0.67`, hitlag freezes attacker & defender before launch, `knockback_vel` decays linearly by `kLaunchDecayPerFrame` (`0.0102/frame` = Smash 64 `0.051` at 1:5 world scale) to exact zero, grounded `DownAir` bounces victim upward, and `ForwardSmash`/`UpSmash` KO cleanly around 95–135%.
   - **Shield, Roll, ShieldBreak & Grab/Throw:** Shield blocks attack (0% damage, drains `shield_hp`, applies shieldstun & pushback), breaking shield enters `ShieldBreak`, `Roll` grants invulnerability past an attack, `Grab` beats `Shield`, and `ForwardThrow`/`BackThrow` launch the grabbed opponent cleanly while resetting `grab_partner`.
   - **6-Player Multi-Frame Determinism & Speed:** Dual 6-player active combat simulations produce identical checksums over 600 frames with active fighting, projectiles, ledges, and KOs; verify zero forbidden tokens in `sim/`.
3. **`tests/test_input_map.cpp`:**
   - Keyboard default P1/P2 bindings, SOCD neutralization (`Left+Right -> 0`, `Up+Down -> 0`), `walk_modifier` reducing stick magnitude for walk/tilt parity, custom key rebinding, out-of-range `KeyCode` safety.
   - Gamepad default binding, `-32768` symmetry (`-> -127`), deadzone suppression & smooth rescale above deadzone, `invert_y` flag flipping raw Y-down to `+Y` up, D-pad fallback when stick is neutral.

---

## 7. Left to the Builder

- Exact keyframe angles for the 3D bone poses in `sim/anim.hpp` (as long as poses visibly move the attacking limbs so hitboxes sweep naturally in front/above/below/behind and crouch visibly lowers `Head`/`Chest`).
- Exact sub-tuning of frame durations and knockback scaling constants within the documented Smash 64 archetypes (as long as tests verify distinct short-hop/full-hop, tilt/smash, meteor downward angle, back-air reverse angle, and KO scaling).
- Exact CMake target organization for the new `.cpp` files (`sim/physics.cpp`, `sim/combat.cpp`, `tests/test_combat_and_physics.cpp`, `tests/test_input_map.cpp`).

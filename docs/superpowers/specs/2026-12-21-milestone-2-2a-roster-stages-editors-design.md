# Edgecase — Milestone 2.2a Design Specification: Smash 64-Inspired Multi-Slot Roster, Stages, Saucy Animations & Live Editors

**Date:** 2026-12-21
**Status:** Approved (Tier 1 Core Modern Pack + Tier 2 Classic/Melee Tech Pack included)
**Phase:** Phase 2 — Content & Creation Tools (Milestone 2.2a; followed by Milestone 2.2b 3D Bone Keyframe Animation Editor)

---

## 1. Intent & Why

Edgecase now has a deterministic 60 Hz fixed-point simulation core, GGPO-style rollback netcode, a 3D telemetry arena, Training Lab dummy, 120–240+ Hz smooth rendering, and rebindable per-player controls. However, playtesting is still limited to a single fighter (`Base`) and a single stage (`Arena`), default combat and jump animations are stiff placeholder poses, and stages/characters/moves can only be changed by editing C++ source.

Milestone 2.2a delivers:
1. **Multi-slot roster and stage architecture** (up to 8 characters and 8 stages in `SimRules`, each character owning its own full 24-move `MoveDef` table including `SideSpecial`, `DashAttack`, `UpThrow`, and `DownThrow`) without changing `GameState`'s 812-byte deterministic POD layout.
2. **Preloaded *Super Smash Bros. 64*-inspired cast & competitive stages** (5 distinct original fighter archetypes + 4 classic stage layouts) so playtesters can immediately explore real matchup variety (fastfallers, glass cannons, floaties, heavyweights) across multiple stage geometries.
3. **Modernized universal fighting mechanics (Tier 1 + Tier 2):** Directional Air Dodge + Wavedashing, Spot Dodge (`Shield + Down`), Jump Out of Shield (`Shield + Jump`), Side Special (`Left/Right + B`), 4-Way Throws (`UpThrow`/`DownThrow`), Dash Attack (`Run + A`), L-Canceling / Z-Canceling, and Ground Teching—all deterministic, zero-growth to `GameState`, and tunable in `PhysicsTuning`.
4. **High-impact ("saucy") combat, aerial, special, and jump animations** replacing stiff 1–2 bone placeholders with full-body anticipation, hip/chest twist, counterweight arm/leg posing, knee/elbow whip, and athletic recovery—plus character-archetype flair.
5. **Live in-arena editors with JSON Save/Load (`data/stages/` and `data/characters/`)** for Stages, Characters (attributes, 19-bone rest proportions, 7 defensive hurtboxes), and Moves/Hitboxes (frame data + frame-freeze hitbox/launch-angle preview), keeping the instant *"tweak → resume → test on dummy"* loop.

---

## 2. Approaches Considered

1. **Approach 1 — Two-Step In-App Studio: 2.2a then 2.2b *(Selected)***
   - **2.2a:** Multi-slot `SimRules` (8 characters × 20 per-character moves + 8 stages), 5 preloaded Smash 64-inspired characters, 4 classic stages, overhauled saucy combat/jump animations, Stage Picker + Per-Player Character Picker, live Stage / Character / Move+Hitbox Editors, and JSON save/load under `data/`.
   - **2.2b (next milestone):** Editable runtime 3D keyframe animation library + interactive 3D Bone Keyframe Animation Editor (keyframe timeline, gold bone highlight, rotation/offset sliders, L↔R mirror, animation JSON save/load).
   - *Why picked:* Keeps each branch focused and thoroughly reviewable while getting the new cast, stages, spicy animations, and core data editors playable immediately on top of the exact data model 2.2b extends.
2. **Approach 2 — All-in-One In-App Studio (Single Milestone 2.2)**
   - Ships all 4 editors including the 3D keyframe editor in one branch.
   - *Rejected:* Very large (~4,000+ LOC) diff with higher review surface and delayed playtesting of the new cast/stages/animations.
3. **Approach 3 — Standalone External Editor Executable (`edgecase_editor.exe`)**
   - Separate desktop tool that writes JSON files read by `edgecase_app.exe`.
   - *Rejected:* Breaks the instant live feel-test loop against the Training Lab dummy and duplicates renderer/camera/ImGui setup.

---

## 3. Goals, Non-Goals & Anti-Goals

### Goals
- Support **8 character slots** (`kMaxCharacters = 8`) and **8 stage slots** (`kMaxStages = 8`) inside `sim::SimRules` with per-character 24-move `MoveDef` tables (`MoveId::Count = 25`: existing 20 + `DashAttack`, `SideSpecial`, `UpThrow`, `DownThrow`) and deterministic `checksum_rules()`.
- Preload **5 Smash 64-inspired original archetypes** (Slots 0–4) + 3 custom slots (Slots 5–7), and **4 Smash 64-inspired stage layouts** (Slots 0–3) + 4 custom slots (Slots 4–7).
- Add **Tier 1 + Tier 2 modernized universal mechanics** in `sim/physics.cpp` & `sim/rules.hpp` while preserving `sizeof(FighterState) == 68` and `sizeof(GameState) == 812`:
  - **Directional Air Dodge + Wavedashing** (`ActionState::AirDodge`, `Shield` while airborne + stick direction; landing early slides with horizontal momentum; `PhysicsTuning::air_dodge_helpless` toggle for Melee vs. Ultimate style).
  - **Spot Dodge** (`ActionState::SpotDodge`, `Shield + Down`, invuln frames 3–14, total 22f).
  - **Jump Out of Shield** (`Shield + Jump` cancels directly into `Jumpsquat` when not in shieldstun).
  - **Side Special** (`Left/Right + Special` selects `MoveId::SideSpecial`).
  - **4-Way Throws** (`GrabHold + Up` → `MoveId::UpThrow`, `GrabHold + Down` → `MoveId::DownThrow`, plus existing Forward/Back throws).
  - **Dash Attack** (`Run + Attack` selects `MoveId::DashAttack` with forward slide momentum).
  - **L-Cancel / Z-Cancel** (tapping `Shield` within 7 frames before landing during an aerial halves `landing_lag_frames` when `PhysicsTuning::l_cancel_enabled != 0u`, reusing `FighterState`'s 1 existing padding byte as `shield_tap_window`!).
  - **Ground Teching** (tapping `Shield` within 10 frames before hitting a stage surface in `Hitstun` performs a neutral invulnerable tech-stand or directional tech-roll left/right instead of bouncing helplessly, with a brief 30f lockout cooldown encoded cleanly in the same state window!).
- Upgrade default punch, kick, smash, aerial, special, grab/throw, dash attack, air/spot dodge, jumpsquat, jump, fall, and landing animations in `sim/anim.hpp` with genuine fighting-game anticipation, torso/hip torque, bent knees/elbows, and follow-through, plus per-archetype pose flair (`AnimStyle`) while keeping all combat tests passing.
- Add **Stage Picker** and **Per-Player Character Picker** (`P1..P6`, including the Training Dummy!) in the Lab Drawer and preserve selected stage/roster across match resets (`F5`, mode switch, stock/player count change).
- Add three live in-app editors in a tabbed **Content Studio** drawer section:
  1. **Stage Editor** (main deck, up to 4 platforms, auto-synced or custom ledges, blast zones, respawn point, live visual selection highlights).
  2. **Character Editor** (movement/jump/weight/ECB/ledge physics, 19-bone `rest_offsets` proportions with symmetric L↔R helper, 7 hurtbox spheres).
  3. **Move & Hitbox Editor** (per-character 20 moves: frame counts, landing lag, aerial/projectile/Up-B boost params, up to 2 hitboxes with bone/offset/radius/active frames/damage/KB/angle/priority/grab/unblockable, plus a **Frame-Freeze Move Preview** scrubber showing live hitbox spheres & launch-angle vector arrows).
- Persist custom stages and characters as human-readable JSON files in `data/stages/*.json` and `data/characters/*.json` (atomic `.tmp` → rename writes, corrupt/partial JSON safe clamping & fallback; custom slots auto-load on startup while built-in slots always boot clean and any file in `data/` can be loaded into any slot via the Studio file browser).

### Non-Goals (explicitly deferred)
- Interactive 3D Bone Keyframe Animation Editor (timeline, adding/moving keyframes, posing individual bone angles per frame) — deferred to **Milestone 2.2b**.
- Custom visual themes, textures, imported `.glb`/`.fbx` meshes, or particle VFX — deferred to Art Direction pass.
- Network lobby / Battle.net-style browser, auto-syncing custom JSON packs over WAN, or Linux packaging — deferred to **Milestone 2.3**.
- Custom character-specific special state machines beyond data-driven `MoveDef` properties (projectile spawn, data-driven velocity boost/lunge, hitboxes, frame data).

### Anti-Goals (failures even if code compiles)
- Growing `sizeof(GameState)` beyond 812 bytes or breaking `std::has_unique_object_representations_v<GameState>`.
- Blowing the Windows 1 MB default thread stack by embedding huge inline clip pools directly inside stack-copied `SimRules` (target `sizeof(SimRules) <= 40 KB` in 2.2a).
- Breaking Phase 1 / M2.1 determinism, `sim/` zero-dependency hygiene, or cross-platform Windows/Linux portability.
- Allowing bad editor/JSON inputs (inverted `floor_x_min >= floor_x_max`, `total_frames == 0`, `start_frame > end_frame`, `radius <= 0`, zero weight/gravity, out-of-range bone/stage/character IDs) to cause divide-by-zero, stuck attack states, NaNs, or out-of-bounds spawns.

---

## 4. Detailed Architecture & Data Model

### 4.1 Deterministic `sim/` Data Upgrades

1. **`sim/character.hpp` — 8 Character Slots + Per-Character `MoveDef` Table + `AnimStyle`**
   - Expand `CharacterId` enum:
     - `Base = 0` (Display: `"Vanguard"` — Mario-inspired Balanced All-Rounder)
     - `Striker = 1` (Display: `"Striker"` — Captain Falcon-inspired Fastfaller Rushdown)
     - `Blitz = 2` (Display: `"Blitz"` — Fox-inspired Glass-Cannon Spacie)
     - `Zephyr = 3` (Display: `"Zephyr"` — Kirby-inspired 5-Jump Floaty)
     - `Titan = 4` (Display: `"Titan"` — DK-inspired Heavyweight Bruiser)
     - `Custom1 = 5`, `Custom2 = 6`, `Custom3 = 7` (Display: `"Custom 1..3"`, default cloned from `Base`)
     - `Count = 8` (`kCharacterCount = 8`).
   - Add `enum class AnimStyle : uint8_t { Balanced = 0, Rushdown = 1, Spacie = 2, Floaty = 3, Heavy = 4 };` on `CharacterDef`.
   - Embed `std::array<MoveDef, kMoveCount> moves{}` directly inside `CharacterDef` (or move `MoveDef` include cleanly before `CharacterDef` so there is zero circular dependency: `skeleton.hpp` → `moves.hpp` → `character.hpp` → `stage.hpp` → `rules.hpp` → `anim.hpp`!).
   - **Preloaded Smash 64-Inspired Character Stats & Kits (original names, authentic Smash 64 feel ratios):**
     - **`Base` ("Vanguard" — Mario-style All-Rounder):** Retains exact existing M1.1–M2.1 attributes, 1.75u rig, hurtboxes, and existing 20 `MoveDef`s, plus new `DashAttack` (sliding shoulder/kick), `SideSpecial` (Cape/Deflect Sweep), `UpThrow` (vertical launcher), and `DownThrow` (pop-up combo throw).
     - **`Striker` (Falcon-style Fastfaller Rushdown):** Tall `1.92u` frame (`Pelvis 0.98`, longer legs `-0.47/-0.47`, broader shoulders `±0.25`); `weight_factor 0.94`, `gravity 0.038`, `max_fall 0.56`, `fast_fall 0.88`, `walk 0.18`, `run 0.40`, `air_speed 0.25`, `full_hop 0.64`, `short_hop 0.42`, `double_jump 0.58`, `jumpsquat 4`; distinct moveset: rapid Jab, crisp high-kick FTilt, lunging DashAttack, explosive **Knee** FAir (`start 10, end 13, dmg 18, kb_base 34, kb_scaling 1.15, angle 32°`), lethal **Stomp** DAir meteor (`dmg 15, angle 270°, kb_scaling 1.05`), winding **Power Punch** FSmash & NSpecial (melee burst rather than projectile: `spawns_projectile = 0`, massive high-startup punch hitbox!), **Raptor Boost** SideSpecial (`boost_mode = LungeNoHelpless, boost_frame 6, boost_x 0.44, boost_y 0.0`, vertical launcher angle `80°`), high-arc Up-Special (`boost_mode = UpSpecialHelpless, boost_x 0.22, boost_y 0.78`), and a Falcon-Kick-style **Lunge Kick** Down-Special (`boost_mode = LungeNoHelpless, boost_frame 5, boost_x 0.52, boost_y -0.18`).
     - **`Blitz` (Fox-style Glass-Cannon Spacie):** Agile `1.58u` frame (`Pelvis 0.80`, legs `-0.38/-0.37`, shoulders `±0.20`); light `weight_factor 1.18`, fast `gravity 0.042`, `max_fall 0.58`, `fast_fall 0.92`, `run 0.37`, `air_speed 0.23`, `full_hop 0.66`, `short_hop 0.40`, `double_jump 0.60`, lightning **`jumpsquat 3`**; distinct moveset: ultra-fast 2f Jab, snappy Up-Tilt combo starter, quick DashAttack, lethal high-power Up-Smash (`dmg 17, kb_scaling 1.18, angle 86°`), crisp Back-Air (`start 4, dmg 14`), **Blaster Laser** NSpecial (`spawns_projectile = 1, spawn_frame 8, proj_speed 0.78, lifetime 55`, projectile `dmg 3, kb_base 4, kb_scaling 0.10`), **Phantasm Dash** SideSpecial (`boost_mode = LungeNoHelpless, boost_frame 6, boost_x 0.76, boost_y 0.0`), **Frame-2 Reflector Pulse** Down-Special (`total 16, start 2, end 5, radius 0.68, dmg 5, kb_base 26, kb_scaling 0.15, angle 18°`), long-distance Fire-style Up-Special (`boost_mode = UpSpecialHelpless, boost_x 0.24, boost_y 0.80`), and classic combo UpThrow.
     - **`Zephyr` (Kirby-style 5-Jump Floaty):** Compact `1.34u` frame (`Pelvis 0.66`, shorter limbs `-0.31/-0.30`, shoulders `±0.19`, compact ECB `0.36 × 1.36`); light `weight_factor 1.14`, floaty `gravity 0.018`, `max_fall 0.34`, `fast_fall 0.56`, `run 0.25`, `air_speed 0.27`, `air_accel 0.028`, `full_hop 0.48`, `short_hop 0.32`, `double_jump 0.44`, **`max_jumps = 5`**, `jumpsquat 4`; distinct moveset: wicked disjointed **Up-Tilt** (`start 4, end 9, radius 0.48, angle 88°`), lingering **Down-Air** meteor (`start 7, end 15, angle 272°`), quick Back-Air, high-priority sweeping FSmash, **Hammer Swing** SideSpecial (heavy horizontal KO strike `dmg 19, kb_base 36, kb_scaling 1.12`), arc-slash Up-Special (`boost_mode = UpSpecialHelpless, boost_x 0.14, boost_y 0.76`), and a **Stone-Drop** Down-Special (`boost_mode = LungeNoHelpless, boost_frame 6, boost_x 0.00, boost_y -0.62`, `dmg 14, kb_base 30, kb_scaling 0.95`).
     - **`Titan` (DK-style Heavyweight Bruiser):** Towering `2.08u` frame (`Pelvis 1.04`, broad shoulders `±0.34`, long heavy arms `-0.38/-0.36`, sturdy legs `-0.48/-0.48`, ECB `0.54 × 2.08`, larger hurtboxes); heavy **`weight_factor 0.76`**, `gravity 0.030`, `max_fall 0.49`, `fast_fall 0.78`, `run 0.28`, `air_speed 0.20`, `full_hop 0.59`, `short_hop 0.39`, `double_jump 0.52`, `jumpsquat 5`; distinct moveset: wide-reach tilts/aerials (`radius 0.50–0.62`), massive **Giant Haymaker** FSmash (`dmg 22, kb_base 38, kb_scaling 1.15`) & heavy shockwave NSpecial (`proj_speed 0.30, radius 0.42, dmg 11, kb_base 24`), heavy **Headbutt** SideSpecial (`dmg 14, kb_base 26, angle 65°`), wide horizontal **Spinning Lariat** Up-Special (`boost_mode = UpSpecialHelpless, boost_x 0.30, boost_y 0.56`, wide chest/hand hitboxes), ground-slam **Hand Slap** Down-Special (`radius 0.95`).
   - **Modernized Universal Mechanics (`sim/state.hpp`, `sim/physics.cpp`, `sim/rules.hpp`):**
     - Add `ActionState::AirDodge = 24`, `ActionState::SpotDodge = 25` (fits in existing `uint8_t`).
     - Repurpose `FighterState::_pad` (1 byte, keeping exact `sizeof(FighterState) == 68` and `sizeof(GameState) == 812`) as `uint8_t tech_window{0}`:
       - Pressing `Shield` while airborne during an aerial (`ActionState::Attack` with `is_aerial`) or during `ActionState::Hitstun` arms `tech_window = 10` (counting down each frame while active; `0` when expired).
       - **L-Cancel / Z-Cancel:** When landing out of an aerial attack with `phys.l_cancel_enabled != 0u` and `f.tech_window >= 4` (i.e. `Shield` pressed within the last 7 frames, `10..4`), halve the aerial's `landing_lag_frames` (minimum 2f) and trigger a brief visual/audio crisp cue (`invuln` untouched; `tech_window = 0`).
       - **Ground Teching:** When landing on floor or platform during `ActionState::Hitstun` with `phys.teching_enabled != 0u` and `f.tech_window > 0u` (pressed within last 10 frames before impact): cancel `knockback_vel` & `hitstun_frames`, grant `invuln_frames = 14`, and either **Tech-Stand** (stick neutral → `Landing` 10f) or **Tech-Roll** (stick left/right → `Roll` in stick direction!).
     - **Directional Air Dodge + Wavedashing (`ActionState::AirDodge`):** Triggered by `shield_pressed` in `Jump` or `Fall` when `f.helpless == 0u` and `phys.air_dodge_enabled != 0u`. Sets `vel` along normalized stick direction × `0.62` (or `0` if neutral stick), grants `invuln_frames = 16` (starting frame 3), decays `vel` by `0.90` each frame across `26` total frames. If the fighter touches ground during `AirDodge` (wavedash!), enters `ActionState::Landing` (10f lag, preserving horizontal `vel.x` so they slide cleanly across the deck with `ground_friction`!). If it finishes airborne, enters `Fall` with `f.helpless = phys.air_dodge_helpless`.
     - **Spot Dodge (`ActionState::SpotDodge`):** Triggered inside `ActionState::Shield` (when `shieldstun_frames == 0`) by tapping Down (`sy <= -phys.smash_stick_threshold && f.smash_tap_y >= 1u && f.smash_tap_y <= 4u`): 22 total frames, `invuln_frames = 12` starting frame 3.
     - **Jump Out of Shield:** Inside `ActionState::Shield` (when `shieldstun_frames == 0`), `jump_pressed` (or tap-jump) immediately transitions to `ActionState::Jumpsquat`!
     - **Side Special / Dash Attack / Up & Down Throw:**
       - `select_special`: `abs(sx) >= 0.50` and `abs(sx) > abs(sy)` → face `sx`, return `MoveId::SideSpecial`.
       - In `ActionState::Run`, `attack_pressed` with horizontal forward/neutral momentum (not smash-tapped Up/Down) → `MoveId::DashAttack` (retaining forward burst!). Note: smash-tapping `Up+A` in `Run` still lets players run-up `UpSmash`, and tapping `Down+A` still lets them `DownSmash`/`DownTilt`!
       - In `ActionState::GrabHold`: `sy >= 0.50` → `MoveId::UpThrow`, `sy <= -0.50` → `MoveId::DownThrow` (checked alongside Forward/Back throw!).
     - Add `PhysicsTuning` toggles (default ON, exposed in Live Physics Tuning & hashed in `checksum_rules()`): `uint8_t air_dodge_enabled{1}`, `uint8_t air_dodge_helpless{1}`, `uint8_t l_cancel_enabled{1}`, `uint8_t teching_enabled{1}` (fits cleanly using the existing `_pad_tail` / alignment bytes of `PhysicsTuning`!).
   - **Data-Driven Move Velocity Boost (`sim/moves.hpp` + `sim/physics.cpp`):**
     - Generalize `grants_up_special_boost` cleanly into `MoveBoostMode : uint8_t { None = 0, UpSpecialHelpless = 1, LungeNoHelpless = 2 }` plus `uint8_t boost_frame{4}` (keeping `boost_vel_x`, `boost_vel_y`; `Base`'s UpSpecial uses `UpSpecialHelpless` at `boost_frame = 4` so behavior is bit-identical to Phase 1!).
     - `UpSpecialHelpless` fires at `state_frame == boost_frame`, clears `grounded`, sets `vel = (facing * boost_vel_x, boost_vel_y)`, and marks `helpless = 1` upon move completion if airborne (exact existing Up-B behavior).
     - `LungeNoHelpless` fires at `state_frame == boost_frame`, sets `vel.x = facing * boost_vel_x` (and applies `vel.y = boost_vel_y` when airborne or when `boost_vel_y > 0`, clearing `grounded` only if `boost_vel_y > 0`), without inflicting `helpless` — powering Falcon-Kick lunges, Stone-Drop dives, and custom dash attacks purely through data!

2. **`sim/stage.hpp` — 8 Stage Slots (4 Classic Smash 64-Inspired Layouts + 4 Custom Slots)**
   - Expand `StageId` enum:
     - `Arena = 0` (Display: `"Arena"` — Classic Battlefield tri-platform; exact existing geometry)
     - `Dreamscape = 1` (Display: `"Dreamscape"` — Dream Land 64-inspired: deck `[-16, 16]`, platforms `[-11.5,-5]@4.2`, `[5,11.5]@4.2`, `[-4,4]@9.2`, blast `[-36, 36] × [-20, 32]`)
     - `FinalGrid = 2` (Display: `"Final Grid"` — Final Destination-style: flat deck `[-15.5, 15.5]`, `platform_count = 0`, blast `[-32, 32] × [-18, 27]`)
     - `Spire = 3` (Display: `"Spire"` — Hyrule Castle / Congo-inspired asymmetric 4-platform arena: deck `[-17.5, 17.5]`, 4 platforms: `[-14,-8]@3.5`, `[6,13]@5.2`, `[-6,1.5]@8.8`, `[10,16]@9.6`, blast `[-38, 38] × [-20, 34]`)
     - `Custom1 = 4`, `Custom2 = 5`, `Custom3 = 6`, `Custom4 = 7` (Display: `"Custom Stage 1..4"`, default cloned from `Arena`)
     - `Count = 8` (`kStageCount = 8`).

3. **`sim/rules.hpp`, `sim/physics.cpp`, `sim/combat.cpp`, `sim/sim.cpp`**
   - `SimRules` holds `physics`, `std::array<CharacterDef, kCharacterCount> characters`, and `std::array<StageDef, kStageCount> stages`. Total size stays **~30 KB** (stack-safe on Windows 1 MB stack).
   - Provide `rules.move(CharacterId cid, MoveId mid)` (looking up `character(cid).moves[mid]`), keeping `rules.move(MoveId mid)` as a convenience alias for `rules.move(CharacterId::Base, mid)`.
   - Update all fighter move lookups in `sim/physics.cpp`, `sim/combat.cpp`, and `app/renderer.cpp` to pass `f.character_id` (and projectile move lookups to pass the owner fighter's `character_id`, falling back to `CharacterId::Base` if `owner < 0`).
   - Update `checksum_rules(const SimRules&)` to hash all 8 characters (including `anim_style` and all 20 per-character `MoveDef`s) and all 8 stages.
   - Add `init_game_state(seed, player_count, roster, starting_stocks, stage_id, rules)` overload (keeping existing 5-arg overload defaulting to `StageId::Arena`). Place fighter spawns at `y = stage.floor_y` with `x` clamped safely inside `[stage.floor_x_min + 1.0, stage.floor_x_max - 1.0]` (and `reset_dummy` likewise spawns cleanly on `stage.floor_y` clamped inside the deck).
   - Add `sanitize_stage_def(StageDef&)` and `sanitize_character_def(CharacterDef&)` (pure `constexpr`/`noexcept` fixed-point validators in `sim/`!) that enforce safe invariants (`floor_x_max >= floor_x_min + 4.0`, `bottom_y <= floor_y - 1.0`, blast zones strictly outside stage deck, `platform_count <= kMaxPlatforms`, `platform.x_max > platform.x_min`, `weight_factor > 0`, `gravity > 0`, `max_jumps >= 1`, `jumpsquat_frames >= 1`, `move.total_frames >= 1` for active moves, `end_frame >= start_frame`, `radius >= 0.05`).

4. **`sim/anim.hpp` — Saucy Combat, Aerial, Special & Jump Animations**
   - Upgrade all key default combat & aerial animations (`Jab`, `ForwardTilt`, `UpTilt`, `DownTilt`, `ForwardSmash`, `UpSmash`, `DownSmash`, `NeutralAir`, `ForwardAir`, `BackAir`, `UpAir`, `DownAir`, `NeutralSpecial`, `UpSpecial`, `DownSpecial`, `Grab`, `ForwardThrow`, `BackThrow`, `Jumpsquat`, `Jump`, `Fall`, `Landing`) using 4–6 keyframes and 8–16 bones per keyframe:
     - **Punches (`Jab`, `UpTilt`, `ForwardSmash`, `NeutralSpecial`):** Cocked elbow & drawn-back shoulder windup, twisted `Pelvis`/`Spine`/`Chest` (`ry`/`rz`), planted bent lead knee & pushed trail leg, snapping elbow extension + opposite-arm counterweight pullback, brief impact hold, and clean recoil back to guard.
     - **Kicks (`ForwardTilt`, `DownTilt`, `DownSmash`, `NeutralAir`, `ForwardAir`, `BackAir`, `UpAir`, `DownAir`):** Chambered knee coil -> whip-snap leg extension with torso leanback counterweight, bent standing knee on grounded kicks, spinning/tucked off-leg on aerials, and recoil.
     - **Jump / Jumpsquat / Landing:** Deep coiled crouch with arms swept back (`Jumpsquat`), explosive rising extension transitioning into tucked-knee athletic apex (`Jump`), poised spread fall (`Fall`), and snappy knee-bend compression absorption (`Landing`).
   - Use `CharacterDef::anim_style` inside `sample_fighter_pose(fighter, rules)` to add unmistakable signature silhouette flair on flagship moves per archetype (e.g., `Rushdown` driving knee-first on `ForwardAir` and double-foot stomp on `DownAir`, `Spacie` low crouched reflector pulse on `DownSpecial`, `Floaty` wide tucked aerial spin on `NeutralAir`, `Heavy` double-arm overhead haymaker on `ForwardSmash` and spinning lariat on `UpSpecial`), while keeping every animation 100% deterministic `constexpr` fixed-point and verified against all Phase 1 / M2.1 combat tests.

---

### 4.2 Content Persistence (`app/content_io.hpp/.cpp`)

- **Directory Layout & Startup Auto-Load Rules (portable relative path, auto-created on save):**
  - `data/stages/<slug>.json` — `version: 1`, `name`, optional `preferred_slot` (`4..7`), plus full `sim::StageDef` (`floor`, `platforms`, `ledges`, `blast_zones`, `respawn_pos`).
  - `data/characters/<slug>.json` — `version: 1`, `name`, optional `preferred_slot` (`5..7`), `anim_style`, plus full `sim::CharacterDef` (`attributes`, `rest_offsets`, `hurtboxes`, `moves[20]`).
  - **Built-in slots (`Characters 0..4`, `Stages 0..3`)** ALWAYS initialize from compiled-in `SimRules::defaults()` on startup so built-in archetypes/stages can never be corrupted across restarts and `--smoke-test-frames` stays 100% isolated from disk files.
  - **Custom slots (`Characters 5..7`, `Stages 4..7`)** auto-load on normal interactive startup (`smoke_test_frames == 0`) from `data/characters/*.json` and `data/stages/*.json`: first placing any file whose `preferred_slot` falls in the custom range (`5..7` / `4..7`) into that slot if unoccupied, then filling any remaining custom slots in sorted filename order.
  - **Explicit Load/Save for ANY slot (`0..7`):** Any file in `data/stages/` or `data/characters/` (even if there are more files than custom slots) appears in the Studio's **Load File** dropdown and can be loaded into ANY selected slot (`0..7`) at runtime. Saving from a custom slot writes `preferred_slot = slot` so it automatically reappears in that slot on next launch; saving from a built-in slot omits `preferred_slot` so it saves as a reusable preset file without overwriting built-ins on restart.
  - `data/` is listed in `.gitignore` so personal creations never clutter Git while remaining easy to copy/share as standalone `.json` files.
- **JSON Safety & Round-Trip Exactness:**
  - Serialize fixed-point `Fixed32` cleanly as human-readable decimal numbers (rounded to 4 decimal places) OR exact rational/raw? Wait: decimal floats (e.g., `0.028`, `-14.0`) are readable and hand-editable, and `Fixed32::from_raw(llround(val * 65536.0))` round-trips cleanly within `1/65536`! Even better: serialize human-readable floats AND validate/sanitize every loaded `StageDef`/`CharacterDef` through `sim::sanitize_stage_def` / `sim::sanitize_character_def` so hand-edited or corrupt JSON can never crash or break simulation invariants!
  - Atomic `.tmp` → rename file writes (reusing the proven cross-platform pattern from `controls_config.cpp`).
  - Safe filename slugification (`[a-zA-Z0-9_-]`, max 32 chars, rejecting `..`, `/`, `\`, drive prefixes so no path traversal is possible).

---

### 4.3 Live In-Arena Studio UI & Rendering (`app/debug_ui`, `app/session_controller`, `app/renderer`)

1. **`SessionController` Multi-Slot Match Setup**
   - Store active `sim::StageId active_stage_{StageId::Arena}` and `std::array<sim::CharacterId, sim::kMaxPlayers> active_roster_` (default `P1 = Base`, `P2 = Base` so existing tests & smoke test keep default parity!).
   - Extend `reset_match(...)` (with backward-compatible defaults) to apply `active_stage_` and `active_roster_`.
   - Add `set_stage(StageId)` / `set_player_character(slot, CharacterId)` which update match configuration and reset cleanly (or hot-swap `f.character_id` when previewing!).
   - **Move Preview Snapshot-and-Restore (`SessionController`):**
     - Add `begin_move_preview(CharacterId, MoveId, uint16_t frame)`, `update_move_preview(...)`, `end_move_preview()`, and `is_move_preview_active()`.
     - Entering Preview snapshots the live session state (`paused_`, `current_state_`) and displays an isolated preview `GameState` (paused, P1 centered at `(0, stage.floor_y)` facing `+1`, P2 parked cleanly to the right at `(+2.2, stage.floor_y)` for visual reach reference) **without touching rewind history or Rollback Stress peers**.
     - Exiting Preview (unchecking Preview, pressing `F2` Resume, switching Studio tabs, or resetting match) restores the exact pre-preview match state and snaps `prev_render_state` cleanly!

2. **Studio Drawer Organization (`app/debug_ui.cpp`)**
   - Keep existing HUD cards showing each player's **character name** (e.g., `P1 STRIKER`, `P2 DUMMY [TITAN]`) instead of hardcoded `BASE`.
   - In **Session & Inputs**:
     - Add **Stage** dropdown (all 8 stage slots showing display names).
     - Add per-player **Character** dropdown next to each active player slot (`P1..P6`, including P2 Training Dummy so you can test combos on light `Blitz` vs heavy `Titan`!).
   - Add a collapsible **"Content Studio (Stage / Fighter / Moves)"** section with 3 clean tabs:
     - **Tab 1 — Stage Editor:**
       - Select target stage slot (`0..7`), edit Name, Clone From Preset, Reset to Default, Save JSON / Load JSON from `data/stages/`.
       - Main Deck sliders (`Floor X Min/Max`, `Floor Y`, `Bottom Y`), `Auto-Sync Ledges` toggle (with manual Ledge 0/1 controls when unchecked), Platform list (`0..4`, Add/Remove platform + `X Min/Max`, `Y` sliders), Blast Zones (`X Min/Max`, `Y Min/Max`), and Respawn `X/Y`.
       - Button: **"Load This Stage into Arena"** (immediately switches `active_stage_` and resets match on the edited stage; edits to the currently active stage apply live!).
     - **Tab 2 — Character Editor:**
       - Select target character slot (`0..7`), edit Name, `Anim Style` dropdown, Clone From Archetype, Reset to Default, Save JSON / Load JSON from `data/characters/`.
       - Sub-sections: **Attributes** (Weight, Gravity, Fall/FastFall, Walk/Run/Accel/Friction, Air Speed/Accel/Friction, Full/Short/Double Jump, Max Jumps, Jumpsquat, ECB, Ledge Snapbox), **19-Bone Proportions** (select bone or adjust quick sliders like Pelvis Height, Torso Height, Shoulder Width, Arm Length, Leg Length + `Mirror L↔R` toggle), **7 Hurtboxes** (bone dropdown, local offset XYZ, radius).
     - **Tab 3 — Move & Hitbox Editor:**
       - Select target character slot (`0..7`) + Move dropdown (all 20 moves).
       - Edit `Total Frames`, `Landing Lag`, `Is Aerial`, `Spawns Projectile` (`Spawn Frame`, `Proj Speed`, `Proj Lifetime`), and `Velocity Boost` (`Mode: None / Up-B Helpless / Lunge No-Helpless`, `Boost Frame`, `Boost Vel X/Y`).
       - Edit Hitboxes (`0..2`, Add/Remove hitbox): `Bone`, `Local Offset X/Y/Z`, `Radius`, `Start..End Frame`, `Damage`, `KB Base`, `KB Scaling`, `Launch Angle (deg)`, `Priority`, `Is Grab`, `Unblockable`.
       - **Live Move Preview bar:** Toggle `"Preview on P1"` (non-destructive snapshot-and-restore; auto-exits cleanly on Resume, tab switch, or reset) + `"Frame"` scrubber (`0..total_frames`) that freezes P1 in that exact move/frame, enables Hitbox/Hurtbox overlays, and renders a bright **launch-angle vector arrow** from each active hitbox center!

3. **3D Renderer Visual Enhancements (`app/renderer.hpp/.cpp`)**
   - Add optional `EditorVisualHighlights` struct passed to `TelemetryRenderer::render(...)`:
     - Highlight selected stage platform in bright gold wireframe when editing in Stage Editor.
     - Draw **launch-angle vector arrows** out of active hitboxes when `overlays.show_hitboxes` is enabled (super useful both in live Lab play AND in Move Editor preview!).
     - Highlight selected hurtbox in gold when editing in Character Editor.
   - Keep `TelemetryRenderer` 100% portable OpenGL 3.3 Core (Windows + Linux).

---

## 5. Decisions Made & Builder Boundaries

- **User-decided:**
  - Multi-slot roster & stage picker (Approach 1: 2.2a now, 2.2b 3D Keyframe Animation Editor immediately after).
  - Preloaded *Super Smash Bros. 64*-inspired archetypes and classic stage layouts (original names, authentic feel).
  - Upgraded "saucy" default punch, kick, aerial, special, and jump animations.
  - Both modernized universal mechanics packs folded into 2.2a: Tier 1 (Directional Air Dodge + Wavedashing, Spot Dodge, Jump Out of Shield, Side Special, Up/Down Throw, Dash Attack) and Tier 2 (L-Cancel / Z-Cancel and Ground Teching), toggleable in Live Physics Tuning.
- **Architectural calls (reviewable by user):**
  - **8 character slots & 8 stage slots** in `SimRules` (5 preloaded archetypes + 3 custom; 4 preloaded stages + 4 custom) so `sizeof(SimRules)` stays ~30 KB (stack-safe, zero-heap POD in `sim/`).
  - **General data-driven `MoveBoostMode` (`None` / `UpSpecialHelpless` / `LungeNoHelpless`) + `boost_frame`** on `MoveDef` so Striker's Falcon-Kick lunge, Zephyr's Stone-Drop dive, and your custom moves all have real velocity motion with zero hardcoded special state machines.
  - **Non-destructive Move Preview:** toggling `"Preview on P1"` in the Move Editor snapshots your active match and renders an isolated reach/hitbox preview without corrupting rewind history or Rollback Stress Mode, restoring cleanly when you exit or resume.
  - **Startup auto-load policy:** built-in slots (`Characters 0..4`, `Stages 0..3`) always start clean from defaults so you can never permanently break them; custom slots (`Characters 5..7`, `Stages 4..7`) auto-load saved JSONs from `data/` on startup, and ANY saved file in `data/` can be loaded into ANY slot via the Studio Load dropdown. `data/` is git-ignored.
  - Display names and file paths live in `app/content_io` (`ContentMetadata`), keeping `sim/` purely numeric and `checksum_rules()` immune to cosmetic renames.
  - `Base` (Slot 0) and `Arena` (Slot 0) preserve their exact M1.1–M2.1 numeric stats/geometry so existing balance/rollback tests stay green.
- **Left to the builder:**
  - Exact ImGui layout/widget widths, exact JSON field naming conventions (so long as versioned, human-readable, round-trippable, and sanitized on load), exact keyframe angles/timing of the saucy animations (so long as tests verify full-body articulation, reach, and passing combat tests), and exact unit test breakdown.

# Pass 5.4 Design Spec — Expanded 12-Slot Roster & Signature Specials

**Date:** 2026-12-22  
**Branch Target:** `feat/pass-5-4-roster-12-signature-specials` (branched from `main` at `a832937`)  
**Goal:** Expand Edgecase's roster architecture from 8 to 12 fighter slots (6 built-in fighters + 6 custom slots), introduce data-driven `SpecialBehavior` mechanics on `MoveDef` so built-in and custom fighters have truly distinct signature specials (Megaton Windup Punch, terrain-hugging Seismic Wave, Vortex Inhale & Copy Ability, True Projectile Reflector), and integrate full 3D visuals, VFX, synth SFX, HUD gauges/badges, Studio editing, JSON persistence, and online protocol compatibility.

---

## 1. Roster & Archetype Architecture (`sim/character.hpp`, `sim/moves.hpp`, `sim/rules.hpp`)

### 1.1 12-Slot `CharacterId` & 6th `AnimStyle`
- Expand `CharacterId` (`uint8_t`) from 8 to **12** slots (`kCharacterCount = 12`):
  - `0: Base` ("Vanguard") — `AnimStyle::Balanced` — NeutralB: Cyber Crystal projectile (`Standard`).
  - `1: Striker` ("Striker") — `AnimStyle::Rushdown` — NeutralB: Melee Power Punch (`Standard`, `spawns_projectile = 0`).
  - `2: Blitz` ("Blitz") — `AnimStyle::Spacie` — NeutralB: Laser Lance (`Standard`), DownB: **True Projectile Reflector** (`Reflector`).
  - `3: Zephyr` ("Zephyr") — `AnimStyle::Floaty` — NeutralB: **Vortex Inhale & Copy** (`InhaleCopy`, `spawns_projectile = 0`).
  - `4: Titan` ("Titan") — `AnimStyle::Heavy` — NeutralB: **Megaton Windup Punch** (`ChargePunch`, `spawns_projectile = 0`).
  - `5: Quake` ("Quake") — `AnimStyle::Siege` — NeutralB: **Seismic Wave** (`SeismicWave`, `spawns_projectile = 1`).
  - `6..11: Custom1..Custom6` ("Custom 1" .. "Custom 6") — default to `make_base_character_def()`, freely editable & cloneable in Studio.
- Add `AnimStyle::Siege = 5` to `AnimStyle` (`uint8_t`) so Quake's stockier armored silhouette (`HeadAccessory::SiegeCrown`), wide-plated stance, and two-handed ground-slam NeutralSpecial animation travel cleanly when cloned into any Custom slot or saved/loaded via Character JSON.

### 1.2 Data-Driven `SpecialBehavior` on `MoveDef`
Add `enum class SpecialBehavior : uint8_t` to `sim/moves.hpp`:
```cpp
enum class SpecialBehavior : uint8_t {
    Standard = 0,
    ChargePunch = 1,
    SeismicWave = 2,
    InhaleCopy = 3,
    Reflector = 4,
};
```
Place `SpecialBehavior special_behavior{SpecialBehavior::Standard};` immediately after `uint8_t boost_frame{4};` inside `MoveDef` (occupying an existing 1-byte alignment gap so `sizeof(MoveDef)` stays `120` bytes).
- `sanitize_character_def` (`sim/rules.hpp`):
  - Accept `AnimStyle` up to `AnimStyle::Siege` (clamp invalid values to `AnimStyle::Balanced`).
  - Clamp invalid `m.special_behavior > SpecialBehavior::Reflector` to `SpecialBehavior::Standard`.
- `checksum_rules` (`sim/rules.hpp`):
  - Mix `static_cast<uint8_t>(m.special_behavior)` into FNV-1a rules hash.
- `SimRules` size & stack hygiene:
  - Update `static_assert(sizeof(SimRules) <= 64u * 1024u);` (`sizeof(SimRules) == 48,216 B` with 12 characters + 12 stages).
  - Move all value-copied `SimRules` stack locals to heap (`std::make_unique<sim::SimRules>`) at: `app/debug_ui.cpp` (Stage, Fighter, Moves, and Live Physics Tuning tabs), `app/anim_editor_ui.cpp` (`clone_fighter_to_custom_slot`), and `app/main.cpp` (`startup_rules`).
  - Replace `sim::SimRules::defaults()` temporaries with `sim::default_rules()` references at `app/debug_ui.cpp` (reset buttons) and `app/session_controller.cpp`.

### 1.3 Quake (`CharacterId::Quake`) Tuning & Kit
- Heavy armored siege archetype (`weight_factor = 0.74`, `gravity = 0.031`, `max_fall_speed = 0.50`, `fast_fall_speed = 0.80`, `walk_speed = 0.14`, `run_speed = 0.26`, `full_hop_vel = 0.57`, `short_hop_vel = 0.38`, `double_jump_vel = 0.51`, `ecb_half_width = 0.52`, `ecb_height = 1.94`, `ledge_grab_offset_x = 0.66`, `ledge_grab_offset_y = 1.56`, `max_jumps = 2`, `jumpsquat_frames = 5`, `anim_style = AnimStyle::Siege`).
- Moves:
  - `NeutralSpecial`: `special_behavior = SpecialBehavior::SeismicWave`, `total_frames = 40`, `spawns_projectile = 1`, `projectile_spawn_frame = 15`, `proj_speed = 0.34`, `proj_lifetime = 85`; plus close-range floor-slam hitboxes (`HandR` & `Chest` low slam, frames `14..18`, `damage = 10`, `kb_base = 24`, `kb_scaling = 0.72`, `angle = 62°`).
  - `NeutralSpecialProjectile`: `total_frames = 85`, `hitbox[0]` `radius = 0.46`, `damage = 12`, `kb_base = 26`, `kb_scaling = 0.78`, `angle = 58°`.
  - `SideSpecial`: Armored Shoulder Ram (`LungeNoHelpless`, `boost_frame = 9`, `boost_vel_x = 0.48`, `total_frames = 38`, frames `10..18`, `damage = 15`, `kb_base = 30`, `kb_scaling = 0.88`, `angle = 40°`).
  - `UpSpecial`: Tectonic Rise (`UpSpecialHelpless`, `boost_frame = 4`, `boost_vel_x = 0.20`, `boost_vel_y = 0.64`, `total_frames = 38`, active rising uppercut frames `5..18`).
  - `DownSpecial`: Tremor Stomp (`total_frames = 36`, `hitbox[0]` `Pelvis` `(0, -0.55, 0)`, `radius = 1.05`, frames `9..17`, `damage = 13`, `kb_base = 30`, `kb_scaling = 0.84`, `angle = 86°`).
  - `ForwardStrong`: Twin-Fist Hammer (`total_frames = 44`, frames `15..19`, `damage = 21`, `kb_base = 36`, `kb_scaling = 1.12`).

---

## 2. Deterministic POD State Extensions (`sim/state.hpp`)

### 2.1 `ActionState`
Add `ActionState::SpecialCharge = 26` (for `ChargePunch` windup charging state).

### 2.2 `FighterState` (`68 B -> 72 B`, zero implicit padding)
Append 4 bytes immediately after `uint8_t tech_window{0}`:
```cpp
uint8_t special_charge{0};      // 0..100 banked windup charge
uint8_t release_charge{0};      // 0..100 charge committed to current Attack swing
int8_t copied_character{-1};    // -1 = none, 0..kCharacterCount-1 = copied NeutralSpecial owner
uint8_t special_flags{0};       // bitflags (see constants below)
```
Bitflag constants in `sim/state.hpp`:
- `kSpecialFlagReflector = 0x01u` — Projectile reflector barrier active this frame.
- `kSpecialFlagArmor = 0x02u` — Heavy armor active this frame (`ChargePunch` high-charge swing).
- `kSpecialFlagCopyBurst = 0x04u` — 1-tick edge flag set when Inhale swallows a fighter/projectile or a copy is discarded/lost (cleared at start of `step_physics_pre_combat`, BEFORE hitlag early-`continue`).
- `kSpecialFlagReflectBurst = 0x08u` — 1-tick edge flag set when Reflector deflects a projectile (cleared at start of `step_physics_pre_combat`, BEFORE hitlag early-`continue`).
- `kSpecialFlagUsingCopy = 0x10u` — Latch set ONLY when *initiating* a copied `NeutralSpecial` (preserved across `SpecialCharge -> Attack`, cleared on leaving `Attack`/`SpecialCharge`, hit/grab/shieldbreak interruption, and KO). Guarantees swallowing an opponent mid-Inhale never mutates `effective_move_character` during Inhale's own recovery frames!
- `kSpecialFlagArmorHit = 0x20u` — 1-tick edge flag set when heavy armor absorbs a hit without flinching (cleared at start of `step_physics_pre_combat`, BEFORE hitlag early-`continue`) so `FeelAudio` & `VfxSystem` trigger crisp armored-clang feedback even though defender stays in `Attack`!

Static asserts:
- `static_assert(kCharacterCount <= 16u);`
- `static_assert(sizeof(FighterState) == 72);`
- `static_assert(std::has_unique_object_representations_v<FighterState>);`

### 2.3 `ProjectileState` (`24 B`, unchanged size)
Rename `uint8_t _pad{0}` to `uint8_t flags{0}` with bitfield helpers:
- Bit 0 (`0x01u`): `kProjFlagReflected` — projectile was reflected (`1.25x` damage, `1.20x` base KB, hot inverted visual halo).
- Bit 1 (`0x02u`): `kProjFlagSeismicWave` — terrain-hugging ground shockwave.
- Bit 2 (`0x04u`): `kProjFlagSpitStar` — star projectile spat by `InhaleCopy` after swallowing an enemy projectile.
- Bit 3 (`0x08u`): reserved (`0`).
- Bits 4..7 (`0xF0u`): `source_char_nibble` (`0..11`, storing the `CharacterId` whose `NeutralSpecialProjectile` `MoveDef` & visual style govern this projectile — preserved across Zephyr copy casts AND Blitz reflections!).

Helper functions in `sim/state.hpp`:
- `make_proj_flags(CharacterId src_cid, uint8_t low_bits) noexcept -> uint8_t`: encodes `((static_cast<uint8_t>(src_cid) & 0x0Fu) << 4) | (low_bits & 0x0Fu)`.
- `proj_source_char(const ProjectileState& p) noexcept -> CharacterId`: decodes `raw = (p.flags >> 4) & 0x0Fu`; returns `raw < kCharacterCount ? static_cast<CharacterId>(raw) : CharacterId::Base`.
- `proj_is_reflected(const ProjectileState& p) noexcept -> bool`
- `proj_is_seismic(const ProjectileState& p) noexcept -> bool`
- `proj_is_spit_star(const ProjectileState& p) noexcept -> bool`

Static asserts:
- `static_assert(sizeof(ProjectileState) == 24);`
- `static_assert(sizeof(GameState) == 840);`
- `static_assert(std::has_unique_object_representations_v<GameState>);`

---

## 3. Signature Special Simulation Mechanics (`sim/rules.hpp`, `sim/physics.cpp`, `sim/combat.cpp`, `sim/anim.hpp`)

### 3.1 Shared Deterministic Helpers (`sim/rules.hpp`)
1. `effective_move_character(const FighterState& f, MoveId mid, const SimRules& rules) noexcept -> CharacterId`:
   - Returns `static_cast<CharacterId>(f.copied_character)` if and only if `mid == MoveId::NeutralSpecial`, `(f.special_flags & kSpecialFlagUsingCopy) != 0u`, `f.copied_character >= 0`, and `static_cast<std::size_t>(f.copied_character) < kCharacterCount`.
   - Otherwise returns `f.character_id`.
   - Used everywhere a fighter's active move is queried: `sim/physics.cpp` (`on_land_surface`, `ActionState::Landing`, `ActionState::Attack`, `ActionState::SpecialCharge`), `sim/combat.cpp`, `sim/anim.hpp`, `app/renderer.cpp` (debug hitboxes), and `app/vfx.cpp` (melee limb trails).
2. `resolve_projectile_hitbox(const ProjectileState& proj, const SimRules& rules, HitboxDef& out_hb) noexcept -> bool`:
   - If `proj.active == 0u`: returns `false`.
   - If `proj_is_spit_star(proj)`: populates deterministic Spit Star hitbox (`radius = 0.44`, `damage = 10`, `kb_base = 24`, `kb_scaling = 0.65`, `launch_angle = 36°`, `unblockable = 0`) and returns `true`.
   - Otherwise reads `rules.move(proj_source_char(proj), static_cast<MoveId>(proj.move_id))`; if `hitbox_count == 0u`, returns `false`; else assigns `out_hb = pm.hitboxes[0]` and returns `true`.
   - If `proj_is_reflected(proj)`: scales `out_hb.damage = clamp(out_hb.damage * 1.25, 0, 99)` and `out_hb.kb_base = clamp(out_hb.kb_base * 1.20, 0, 250)`.
   - Shared across `sim/combat.cpp` (Reflector + projectile hits) and `app/renderer.cpp` (projectile debug hitbox overlay).
3. `scale_charge_punch_hitbox(const HitboxDef& hb, uint8_t release_charge) noexcept -> HitboxDef`:
   - Shared across `sim/combat.cpp` and `app/renderer.cpp` (debug hitbox overlay).
   - If `release_charge == 0u`, returns `hb`.
   - Let `c = Fixed32::from_ratio(min(release_charge, 100u), 100)`:
     - `damage = clamp(hb.damage + (hb.damage * c), 0, 99)` (`12 -> 24` at 100%)
     - `kb_base = clamp(hb.kb_base + ((hb.kb_base * c * 3) / 4), 0, 250)` (`24 -> 42` at 100%)
     - `kb_scaling = clamp(hb.kb_scaling + ((hb.kb_scaling * c * 55) / 100), 0, 5)` (`0.82 -> 1.27` at 100%)
     - `radius = clamp(hb.radius + (Fixed32::from_ratio(16, 100) * c), 0.05, 2.50)` (`0.56 -> 0.72` at 100%)

### 3.2 `special_flags` & State Reset Invariants (`sim/physics.cpp`, `sim/combat.cpp`, `app/session_controller.cpp`)
- **Start of every `step_physics_pre_combat` loop (right after `if (f.active == 0u) continue;`, BEFORE hitlag early-`continue`):**
  - Clear 1-tick event edge flags: `f.special_flags &= static_cast<uint8_t>(~(kSpecialFlagCopyBurst | kSpecialFlagReflectBurst | kSpecialFlagArmorHit));`.
- **`set_state(FighterState& f, ActionState next)` (`sim/physics.cpp`):**
  - Keep `active_move_id` when `next` is `Attack`, `LedgeAttack`, `Grab`, `Landing`, or `SpecialCharge`.
  - When `next != ActionState::Attack`: clear `f.release_charge = 0u` and `f.special_flags &= ~(kSpecialFlagReflector | kSpecialFlagArmor)`.
  - When `next != ActionState::Attack && next != ActionState::SpecialCharge`: clear `f.special_flags &= ~kSpecialFlagUsingCopy`.
- **Direct `action_state` writes in `sim/combat.cpp` (`GrabHold`, `Grabbed`, `ShieldBreak`, `Hitlag`/`Hitstun`):**
  - Clear `release_charge = 0u` and `special_flags &= ~(kSpecialFlagReflector | kSpecialFlagArmor | kSpecialFlagUsingCopy)` (preserving `kSpecialFlagCopyBurst` if heavy-hit copy loss sets it in Case C!).
- **`step_blast_zones` (`sim/physics.cpp`):**
  - Clear `f.special_charge = 0u; f.release_charge = 0u; f.copied_character = -1; f.special_flags = 0u;` on BOTH final-stock KO (`f.stocks == 0u` early `continue`) AND normal respawn!
- **`SessionController::reset_dummy` (`app/session_controller.cpp`):**
  - Explicitly reset `special_charge = 0u`, `release_charge = 0u`, `copied_character = -1`, `special_flags = 0u`.

### 3.3 `SpecialBehavior::ChargePunch` (Titan Default NeutralB)
- **Titan NeutralSpecial MoveDef (`sim/character.hpp`):**
  - `special_behavior = SpecialBehavior::ChargePunch`, `spawns_projectile = 0`, `total_frames = 44`, `boost_mode = MoveBoostMode::LungeNoHelpless`, `boost_frame = 13`, `boost_vel_x = 0.34`, `boost_vel_y = 0`.
  - `hitbox_count = 2`: `HandR` (`(0.26,0,0)`, `r=0.56`, frames `14..19`, `dmg=12`, `kbb=24`, `kbs=0.82`, `angle=34°`, prio `0`) + `Chest` (`(0.14,0,0)`, `r=0.48`, frames `14..19`, `dmg=10`, `kbb=20`, `kbs=0.75`, `angle=34°`, prio `1`).
- **Initiating NeutralSpecial (`start_special_move` helper in `sim/physics.cpp`):**
  - Clear `kSpecialFlagUsingCopy`; if `sp == MoveId::NeutralSpecial` and native `NeutralSpecial.special_behavior == SpecialBehavior::InhaleCopy` and `f.copied_character >= 0`: set `f.special_flags |= kSpecialFlagUsingCopy`.
  - Resolve `const MoveDef& sm = rules.move(effective_move_character(f, sp, rules), sp);`.
  - If `sm.special_behavior == SpecialBehavior::ChargePunch`:
    - If `f.special_charge >= 100u`: `f.release_charge = 100u; f.special_charge = 0u; start_move(f, ActionState::Attack, sp);` (keeping `kSpecialFlagUsingCopy` latched!).
    - Else: `start_move(f, ActionState::SpecialCharge, sp);` (keeping `kSpecialFlagUsingCopy` latched!).
  - Else: `start_move(f, ActionState::Attack, sp);`.
- **Inside `case ActionState::SpecialCharge:` (`sim/physics.cpp`):**
  - `inc_state_frame(f)`.
  - Grounded: `apply_ground_friction(f, def)`. Airborne: `apply_air_drift_and_gravity(f, def, phys, sx, true)`.
  - Build charge: `if (f.special_charge < 100u) ++f.special_charge;`.
  - **Manual Release (`state_frame >= 6u`):** Checked BEFORE auto-bank so pressing `Special || Attack` on the exact frame charge hits 100 unleashes the punch instead of banking:
    - `f.release_charge = f.special_charge; f.special_charge = 0u; start_move(f, ActionState::Attack, static_cast<MoveId>(f.active_move_id));` (preserves `kSpecialFlagUsingCopy`).
  - **Bank & Cancel (`state_frame >= 4u`):**
    - Grounded `shield_pressed && abs(sx) >= phys.strong_stick_threshold`: face `sx`, `set_state(f, ActionState::Roll)` (deliberate charge-cancel roll, charge preserved!).
    - `shield_pressed`:
      - Grounded -> `set_state(f, ActionState::Shield)`.
      - Airborne -> if `phys.air_dodge_enabled != 0u`, compute directional AirDodge velocity (`ad_speed = 0.62`, or `Vec2::zero()` if neutral), clear `fast_falling = 0u`, `set_state(f, ActionState::AirDodge)`; else `set_state(f, ActionState::Fall)`.
    - `jump_pressed || tap_jump`:
      - Grounded -> `set_state(f, ActionState::Jumpsquat)`.
      - Airborne with `f.jumps_remaining > 0u` -> `--f.jumps_remaining; f.vel.y = def.double_jump_vel; if (abs(sx) >= phys.stick_deadzone) f.vel.x = sx * def.air_speed; f.fast_falling = 0u; set_state(f, ActionState::Jump);`.
  - **Auto-bank at 100% (`else if (f.special_charge >= 100u)`):**
    - `set_state(f, f.grounded != 0u ? ActionState::Idle : ActionState::Fall)` (keeps `special_charge == 100u`).
  - **Landing/Walk-off during `SpecialCharge`:** `on_land_surface` lets `SpecialCharge` land cleanly without cancelling; walking off a ledge sets `f.grounded = 0u` while remaining in `SpecialCharge` (airborne windup!).
- **Super Armor Window & Combat (`sim/physics.cpp` & `sim/combat.cpp`):**
  - Inside `case ActionState::Attack:`, for `ChargePunch` with `f.release_charge >= 80u` and `m.hitbox_count > 0`:
    - `uint16_t arm_start = (m.hitboxes[0].start_frame > 7u) ? static_cast<uint16_t>(m.hitboxes[0].start_frame - 6u) : 1u;`
    - If `f.state_frame >= arm_start && f.state_frame <= m.hitboxes[0].end_frame`: `f.special_flags |= kSpecialFlagArmor;` else clear `kSpecialFlagArmor`.
  - In `sim/combat.cpp` Case C (non-grab, `hb.unblockable == 0u`):
    - Compute `post_hit_dmg = clamp(def_f.damage + hb.damage, 0, 999)` and `kb = compute_knockback(post_hit_dmg, ...)` **before** mutating `def_f.damage`.
    - If `(def_f.special_flags & kSpecialFlagArmor) != 0u && kb < Fixed32::from_int(150)`:
      - Apply `50%` damage: `def_f.damage = clamp(def_f.damage + (hb.damage / 2), 0, 999)`.
      - Set `def_f.special_flags |= kSpecialFlagArmorHit`.
      - Add `3` frames of hitlag to defender (and melee attacker if `projectile_slot < 0`), keeping defender's `action_state`, `vel`, and `state_frame` intact!
    - Otherwise proceed with full damage (`post_hit_dmg`), hitstun, launch, and clear `release_charge` + active special flags.

### 3.4 `SpecialBehavior::SeismicWave` (Quake Default NeutralB)
- **Spawn (`sim/physics.cpp`):**
  - Pass `CharacterId src_cid = effective_move_character(f, move_id, rules)` into `spawn_projectile(state, i, src_cid, m)`.
  - If `m.special_behavior == SpecialBehavior::SeismicWave`:
    - `proj.flags = make_proj_flags(src_cid, kProjFlagSeismicWave)`.
    - Grounded: spawn at `(f.pos.x + 0.85 * f.facing, f.pos.y + 0.35)`, `vel = (m.proj_speed * f.facing, 0)`.
    - Airborne: spawn at `(f.pos.x + 0.75 * f.facing, f.pos.y + 0.55)`, `vel = (m.proj_speed * f.facing, -0.22)`.
  - Else: `proj.flags = make_proj_flags(src_cid, 0u)`.
- **Terrain-Hugging Step (`step_projectiles` in `sim/physics.cpp`):**
  - For `proj_is_seismic(proj)`:
    - Save `prev_y = proj.pos.y`; advance `proj.pos += proj.vel`.
    - `kWaveHover = 0.35`, `prev_foot = prev_y - kWaveHover`, `curr_foot = proj.pos.y - kWaveHover`.
    - Scan all `effective_solid_count(stage)` solids covering `proj.pos.x` and all pass-through platforms covering `proj.pos.x`:
      - Candidate `surf_y` is valid if `abs(prev_foot - surf_y) <= 0.90` OR `(proj.vel.y <= 0 && prev_foot >= surf_y && curr_foot <= surf_y)`.
      - Select candidate with **smallest `abs(prev_foot - surf_y)`** (tie-break higher `surf_y`) — matches `snap_grounded_to_stage` and prevents teleporting upward onto overhead pass-through platforms!
    - If snapped: `proj.pos.y = best_y + kWaveHover; proj.vel.y = 0;`.
    - Else: check tall interior solid wall (`proj.pos.y < top_y - 0.55 && proj.pos.y >= blk.bottom_y` -> `hit_stage = true`); if not hitting wall, apply gravity `proj.vel.y = max(proj.vel.y - 0.035, -0.55)`.

### 3.5 `SpecialBehavior::InhaleCopy` (Zephyr Default NeutralB)
- **Zephyr NeutralSpecial MoveDef (`sim/character.hpp`):**
  - `special_behavior = SpecialBehavior::InhaleCopy`, `spawns_projectile = 0`, `total_frames = 38`, `hitbox_count = 0`.
- **Symmetric Suction Pull (`sim/physics.cpp`):**
  - Active when `f.action_state == ActionState::Attack`, `active_move_id == MoveId::NeutralSpecial`, `(f.special_flags & kSpecialFlagUsingCopy) == 0u`, `rules.move(f.character_id, MoveId::NeutralSpecial).special_behavior == SpecialBehavior::InhaleCopy`, and `f.state_frame >= 6u && f.state_frame <= 28u`.
  - **Fighter Pull (after individual movement & pushbox):** Accumulate `pull_dx[d]`, `pull_dy[d]` symmetrically across all inhaling fighters `i` before mutating any defender `d`. Exclude `d` if `d.active == 0u`, `invuln_frames > 0`, `Shield`, `Grabbed`, `GrabHold`, `LedgeHang`, `LedgeClimb`, `Respawn`, or `(f.hit_targets_mask & (1 << d)) != 0u`.
    - Cone: `dx_fwd = (d.pos.x - f.pos.x) * f.facing` in `[0.20, 3.40]`, `dy = d.pos.y - f.pos.y` in `[-0.80, 1.85]`.
    - Mouth: `(f.pos.x + 0.70 * f.facing, f.pos.y + 0.70)`.
    - Accumulate pull `0.18` toward `mouth_x` (and airborne `0.08` toward `mouth_y - 0.50`).
    - When applying accumulated pull to grounded `d`: save `before_pull = d.pos`, apply `d.pos.x += pull_dx[d]`, run `clamp_grounded_against_cliff_walls`, then `if (!snap_grounded_to_stage(d, stage))` set `d.grounded = 0u` and transition grounded locomotion states to `ActionState::Fall`!
  - **Projectile Pull (AFTER `step_projectiles` so pulled projectiles do not prematurely collide with walls before `step_combat` checks swallow):** Accumulate `proj_pull_x[p]`, `proj_pull_y[p]` across inhaling fighters `i` (`proj.owner != i`, `dx_fwd` in `[0.0, 3.60]`, `abs(proj.pos.y - mouth_y) <= 1.40`) by `0.24` on X and `0.14` on Y, then apply symmetrically.
- **Exact `step_combat` Pass Order (`sim/combat.cpp`):**
  1. Evaluate start-of-combat 3D bone poses symmetrically.
  2. Throw release frames.
  3. **Reflector projectile deflection** (tracks `reflected_this_frame[p]` so a freshly reflected projectile cannot be swallowed or hit on the exact same tick).
  4. **InhaleCopy swallow/capture** (skips `consume_proj[p]`, `reflected_this_frame[p]`, and `spawned_this_frame[p]`):
     - Check enemy projectiles within `1.05u` of `(mouth_x, mouth_y)` first: on first match, overwrite slot `p` in place with Spit Star (`owner = i`, `facing = f.facing`, `move_id = MoveId::NeutralSpecialProjectile`, `flags = make_proj_flags(f.character_id, kProjFlagSpitStar)`, `pos = (mouth_x + 0.25*facing, mouth_y)`, `vel = (0.58 * facing, 0)`, `lifetime = 50`, `active = 1`), mark `spawned_this_frame[p] = true`, heal `f.damage = max(0, f.damage - 4)`, set `f.special_flags |= kSpecialFlagCopyBurst`, clamp recovery jump `f.state_frame = min(m.total_frames, max(uint16_t{29}, m.total_frames > 8u ? static_cast<uint16_t>(m.total_frames - 8u) : m.total_frames))`, and stop checking further swallows for `i` this frame!
     - Else check vulnerable non-shielding opponents (`(f.hit_targets_mask & (1 << d)) == 0 && !pending[d].valid`) within `0.95u` of `(mouth_x, mouth_y)` (against hurtbox center `(d.pos.x, d.pos.y + d_char.ecb_height / 2)`): on first match, set `f.hit_targets_mask |= (1 << d)`, if victim's native `NeutralSpecial.special_behavior != SpecialBehavior::InhaleCopy` set `f.copied_character = static_cast<int8_t>(d.character_id); f.special_charge = 0u;`, set `f.special_flags |= kSpecialFlagCopyBurst`, queue star-spit `PendingHit` on `d` (`damage = 8`, `kb_base = 34`, `kb_scaling = 0.55`, `angle = 32°`, `unblockable = 1`), clamp recovery jump identically (`min(total_frames, max(29u, total_frames - 8u))`), and `break`!
  5. Active melee & grab hitboxes (using `effective_move_character` + `scale_charge_punch_hitbox`).
  6. Active projectile hits (using `resolve_projectile_hitbox`, skipping `consume_proj[p]`, `reflected_this_frame[p]`, and `spawned_this_frame[p]`).
  7. Deactivate consumed projectiles.
  8. Active damaging stage hazards.
  9. Apply all collected `PendingHit`s symmetrically (with heavy-armor tanking, heavy-hit `kb >= 85` copy loss, and full active special flag cleanup).
- **Manual Copy Discard (`sim/physics.cpp` `ActionState::Shield`):**
  - Placed **immediately after** `if (f.shieldstun_frames > 0u)` (before `SpotDodge` and `!shield_held`) so flicking down + Special never gets shadowed by `SpotDodge`:
  - `if (f.copied_character >= 0 && special_pressed && sy <= -Fixed32::from_ratio(50, 100))` -> `f.copied_character = -1; f.special_charge = 0u; f.special_flags |= kSpecialFlagCopyBurst; set_state(f, ActionState::Idle); break;`.

### 3.6 `SpecialBehavior::Reflector` (Blitz Default DownB)
- **Blitz DownSpecial MoveDef (`sim/character.hpp`):**
  - `special_behavior = SpecialBehavior::Reflector`, `total_frames = 24`, `hitbox_count = 1`: `Pelvis`, `r=0.68`, frames `2..5`, `dmg=5`, `kbb=26`, `kbs=0.15`, `angle=18°`.
- **Active Reflector & Jump-Cancel (`sim/physics.cpp`):**
  - Inside `case ActionState::Attack:` when `m.special_behavior == SpecialBehavior::Reflector`:
    - Frames `1..18`: `f.special_flags |= kSpecialFlagReflector;` else clear `kSpecialFlagReflector`.
    - Frames `4..18`: if `jump_pressed || tap_jump`:
      - Grounded -> `set_state(f, ActionState::Jumpsquat); break;`.
      - Airborne with `f.jumps_remaining > 0u` -> `--f.jumps_remaining; f.vel.y = def.double_jump_vel; if (abs(sx) >= phys.stick_deadzone) f.vel.x = sx * def.air_speed; f.fast_falling = 0u; set_state(f, ActionState::Jump); break;`.
    - Brief aerial reflector-stall: **after** `apply_air_drift_and_gravity`, if `f.grounded == 0u && f.state_frame >= 1u && f.state_frame <= 6u`, clamp `if (f.vel.y < Fixed32::from_ratio(-5, 100)) f.vel.y = Fixed32::from_ratio(-5, 100);`.
- **Projectile Reflection (`sim/combat.cpp` Step 3):**
  - Check each active projectile `p` using `resolve_projectile_hitbox(proj, rules, hb)` against every active fighter `d` (`static_cast<int8_t>(d) != proj.owner && (d.special_flags & kSpecialFlagReflector) != 0u && d.hitlag_frames == 0u`).
  - Reflector sphere: `(d.pos.x, d.pos.y + d_char.ecb_height / 2)`, radius `0.95u`.
  - On overlap: flip `proj.owner = d`, flip `proj.facing`, scale `proj.vel.x = clamp(-(proj.vel.x * 1.35), -1.80, 1.80)` (fallback `0.45 * facing` if zero), refresh `proj.lifetime_frames = clamp(max(proj.lifetime_frames, 45), 45, 120)`, set `proj.flags |= kProjFlagReflected` (preserving `SeismicWave`, `SpitStar`, and `source_char_nibble`), set `d.special_flags |= kSpecialFlagReflectBurst`, set `d.hitlag_frames = max(d.hitlag_frames, 4u)`, mark `reflected_this_frame[p] = true`, and `break`.

### 3.7 Animation Pose Support (`sim/anim.hpp`)
- Add `ActionState::SpecialCharge` clip (looping rhythmic windup cock-back / fist-spin pose with feet planted `>= 0` so ground-clearance invariant holds!).
- Add `AnimStyle::Siege` clips (heavy stocky stance + two-handed ground-slam `NeutralSpecial` with feet `>= -0.12` on all frames).
- Update `sample_fighter_pose` to resolve `ActionState::Attack` & `ActionState::SpecialCharge` clips using `effective_move_character(fighter, move, rules)` and map behavior-specific styles cleanly when a Custom fighter equips `ChargePunch` (`Heavy`), `SeismicWave` (`Siege`), `InhaleCopy` (`Floaty`), or `Reflector` (`Spacie`) without an explicit custom override in `AnimBank`!

---

## 4. Network Protocol & Persistence (`net/`)
- **`net/protocol.hpp`:** Bump `kProtocolVersion = 4u`.
- **`net/account_store.cpp`:**
  - Keep `kAccountsHeader = "#EDGECASE_ACCOUNTS_V1"`.
  - Backward-compatible `load_accounts()`: relax column guard at line 625 from `10u + sim::kCharacterCount` to `18u` (legacy 8-character minimum), parse `std::min(sim::kCharacterCount, cols.size() - 10u)` pick columns, and leave newly added slots `8..11` zero-initialized.
  - `save_accounts()` writes all `sim::kCharacterCount` (`12`) pick columns.

---

## 5. Presentation, VFX, Audio, HUD & Studio (`app/`)

### 5.1 3D Renderer (`app/renderer.hpp`, `app/renderer.cpp`)
- Add `HeadAccessory::SiegeCrown` (angular armored siege brow + twin cheek plates) for `AnimStyle::Siege` (`Quake`), using chamfered heavy geometry & wide armored shoulders/boots.
- Add `ActionState::SpecialCharge` to `is_two_foot_planted_state` so charging on slopes conforms cleanly with Pass 5.3 terrain Foot-IK.
- **Zephyr Copied Headgear:** Draw copied `HeadAccessory` *outside* the `if (sil.round_core) ... else ...` split! When `f.copied_character >= 0`, look up the copied fighter's `AnimStyle` silhouette `HeadAccessory` (skipping `RoundBody`): if `sil.round_core`, anchor atop the round core (`chest_bt` + `rc.core_offset_y + rc.radius_y`); otherwise anchor to `head_bt`.
- **Special 3D Visuals:**
  - `ActionState::SpecialCharge`: glowing translucent amber/white energy sphere around `HandR` scaled by `special_charge / 100.0f`; banked `f.special_charge >= 100u` pulses an electric amber ring around `HandR` even while moving/jumping!
  - `kSpecialFlagReflector`: translucent cyan-gold geometric octahedron reflector shell + crisp wireframe rim around the fighter!
  - Active `InhaleCopy` suction (`state_frame` in `6..28`, `UsingCopy == 0`): 3 animated shrinking wind rings pulled toward mouth!
  - Projectiles: add `case CharacterId::Quake:` & `case AnimStyle::Siege:` -> `ProjectileVisualStyle::SeismicCore` in `projectile_visual_style_for`; dispatch visuals from `proj_source_char(proj)` + `proj_is_seismic` (low jagged earth/energy wave crest) + `proj_is_spit_star` (bright spinning octa-star) + `proj_is_reflected` (electric cyan-white outer flare halo).
  - Debug hitboxes (`renderer.cpp:3590, 3855`): use `effective_move_character`, `scale_charge_punch_hitbox`, and `resolve_projectile_hitbox`.

### 5.2 VFX (`app/vfx.cpp`) & Audio (`app/audio.hpp`, `app/audio.cpp`)
- **VFX (`VfxSystem::on_state_step`):**
  - Use `effective_move_character` for melee limb trails (`vfx.cpp:487`).
  - `ChargePunch`: periodic amber charge sparks into `HandR` during `SpecialCharge`; golden shock ring when `special_charge` crosses `100`; massive dual shockwave + spark burst when an attacker with `release_charge >= 80` lands a hit (detected via attacker hitlag jump + `release_charge >= 80`, or `kSpecialFlagArmorHit` spark clang!).
  - `Reflector`: bright cyan-white expanding shock ring + sparks on `kSpecialFlagReflectBurst`.
  - `InhaleCopy`: inward wind streaks during suction; star-burst ring on `kSpecialFlagCopyBurst`.
  - `SeismicWave`: periodic ground-kick dust/ember particles under active `kProjFlagSeismicWave` projectiles.
- **Audio (`SoundCue`):**
  - Add `SoundCue::ChargeReady` (when `special_charge` crosses `100`), `SoundCue::Reflect` (`kSpecialFlagReflectBurst`), `SoundCue::CopyAcquire` (`kSpecialFlagCopyBurst`), `SoundCue::SeismicSlam` (on newly spawned `kProjFlagSeismicWave`, replacing generic `Projectile` cue), plus metallic impact cue on `kSpecialFlagArmorHit`!

### 5.3 HUD, Local/Online Setup & Studio (`app/debug_ui.cpp`, `app/game_ui.cpp`, `app/anim_editor_ui.cpp`, `app/content_io.cpp`)
- **Content Metadata (`app/content_io.cpp`):**
  - 12 default names (`Vanguard`, `Striker`, `Blitz`, `Zephyr`, `Titan`, `Quake`, `Custom 1..Custom 6`).
  - Add `"Siege"` to `anim_style_name` and advance `parse_anim_style` loop to `AnimStyle::Siege`.
  - Serialize/deserialize `special_behavior` (`"Standard"`, `"ChargePunch"`, `"SeismicWave"`, `"InhaleCopy"`, `"Reflector"`) per move (backward-compatible default `Standard`).
  - Update stale `[0..7]`/`[5..7]` comments.
- **HUD Damage Cards (`app/debug_ui.cpp`):**
  - Add `case sim::ActionState::SpecialCharge: return "SpecialCharge";` in `action_state_name()`.
  - Stack the thin **Charge Gauge** bar (`AMBER -> GOLD READY`) cleanly **above** the bottom Shield Gauge (`y = card_h - 15 .. card_h - 11`) whenever `f.special_charge > 0` or the fighter/copy has `ChargePunch`, avoiding any overlap with Shield Gauge (`card_h - 9 .. card_h - 4`).
  - Render a compact **`COPY: <Name>`** badge chip on the card header whenever `f.copied_character >= 0`.
  - Show `SpecialCharge`, `special_charge`, and `copied_character` in Live Telemetry.
- **Local Match Setup (`app/game_ui.cpp`):**
  - Show a crisp 1-line data-driven signature special summary under each player's Fighter combo (`NeutralB: Megaton Windup`, `NeutralB: Seismic Wave`, `NeutralB: Vortex Inhale & Copy`, `DownB: Projectile Reflector`, etc.).
- **Studio (`app/debug_ui.cpp`, `app/anim_editor_ui.cpp`):**
  - Update `anim_editor_ui.cpp:225,242,797-810` AND `debug_ui.cpp:1526-1542` to use `static_cast<int>(sim::CharacterId::Custom1)` through `static_cast<int>(sim::kCharacterCount) - 1` (`C1..C6` copy buttons, 2 rows of 3 in narrow sidebars).
  - Add `"Siege"` to AnimStyle combo and `Special Behavior` combo (`Standard`, `ChargePunch`, `SeismicWave`, `InhaleCopy`, `Reflector`) in Moves Tab.
  - Heap-allocate all temporary `SimRules` copies (`std::make_unique<sim::SimRules>`).

---

## 6. Verification & Existing Test Updates
- **Update Existing Tests:**
  - `tests/test_rules_and_di.cpp`: `kCharacterCount == 12`, `sizeof(FighterState) == 72`, `sizeof(GameState) == 840`, `sizeof(SimRules) <= 64*1024`; update Titan projectile test (lines 462-497) to `Quake` vs `Blitz`; add `AnimStyle::Siege` & `CharacterId::Quake` to pose/ground-clearance tests (verifying all feet `>= -0.12`).
  - `tests/test_app_helpers.cpp`: update custom auto-load spillover slot expectations (`Custom1 = 6`, `Custom2 = 7`), add `Siege` / `Quake` / `Custom4..6` to silhouette & projectile visual tests.
  - `tests/test_online.cpp`: `kProtocolVersion == 4u`.
- **New TDD RED→GREEN Tests:**
  1. `sim/` 12-slot roster, `Quake`, `AnimStyle::Siege`, `SpecialBehavior` sanitize + `checksum_rules`, `FighterState`/`ProjectileState`/`GameState` sizes & unique representations.
  2. `ChargePunch`: charging `0..100`, manual release on frame 100 vs auto-bank, Shield/Roll/Jump/AirDodge cancel banking, scaled damage/KB/radius, `>= 80%` armor tanking (`50%` dmg + `kSpecialFlagArmorHit`, no flinch) and breaking on `>= 150 KB`, grab bypasses armor, KO resets charge.
  3. `SeismicWave`: ground-hugging across sloped decks without upward teleport onto low platforms, tall cliff wall expiry, ledge gravity drop, `source_char_nibble` MoveDef preservation.
  4. `InhaleCopy`: symmetric suction pull + offstage ungrounding, swallowing fighter copies NeutralSpecial + launches victim without mid-recovery move morph (`kSpecialFlagUsingCopy`), Zephyr firing copied Titan `ChargePunch` & copied Quake `SeismicWave`, inhaling another Zephyr does not loop, swallowing projectile heals `4%` and spawns `SpitStar` even at 16/16 projectile pool, Shield+Down+Special manual discard (not shadowed by `SpotDodge`), heavy-hit (`KB >= 85`) and KO copy loss.
  5. `Reflector`: deflects enemy projectile (`owner`/`facing` flip, `-1.35x` clamped `vel.x`, `kProjFlagReflected`, `source_char_nibble` preserved, `1.25x` dmg / `1.20x` KB), reflects `SpitStar`, double-reflector ping-pong bounded safely, jump-cancel frames `4..18`, brief aerial reflector-stall, 1-tick edge flag clears cleanly during hitlag.
  6. `net/`: `kProtocolVersion == 4u`, online lobby picking `Quake` (`5`) & `Custom6` (`11`), backward-compatible 8-column -> 12-column `AccountStore` load & save round-trip.
  7. `app/`: `ContentMetadata` 12 names, `SpecialBehavior` + `AnimStyle::Siege` JSON round-trip & backward compatibility, `VfxSystem` + `FeelAudio` triggers (`ChargeReady`, `Reflect`, `CopyAcquire`, `SeismicSlam`, `ArmorHit`), `fighter_silhouette_for(Siege)` & `HeadAccessory::SiegeCrown`, `SessionController::reset_dummy` clears special state.
- **Full 4-Config Release Verification:** 0 warnings across `Debug STUDIO=ON`, `Release STUDIO=ON`, `Release STUDIO=OFF`, `Release APP=OFF`; all CTest suites pass; bit-identical `STUDIO=ON` vs `STUDIO=OFF` GPU smoke checksum (`desyncs=0 gl_err=0`); `APP_BRAND_CLEAN_ZERO_HITS`.

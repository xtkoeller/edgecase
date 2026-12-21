# Edgecase Milestone 2.2a (Multi-Slot Roster, Stages, Modernized Mechanics, Saucy Animations & Live Studio Editors) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Expand Edgecase to 8 character slots (5 preloaded Smash 64-inspired original archetypes + 3 custom) with independent 24-move kits, 8 stage slots (4 classic competitive layouts + 4 custom), modernized universal fighting mechanics (Directional Air Dodge + Wavedashing, Spot Dodge, Jump OoS, Side Special, 4-Way Throws, Dash Attack, L-Cancel, Ground Teching), overhauled full-body "saucy" combat/jump animations, and live in-app Stage, Fighter, and Move/Hitbox Editors with atomic JSON save/load.

**Architecture:** Keep `GameState` at exact 812 bytes (`FighterState == 68` bytes, reusing its 1 spare padding byte for `tech_window`) and embed per-character `moves[25]` inside `CharacterDef` so `SimRules` stays compact (~38 KB, zero-heap POD in `sim/`). Wire all move/projectile lookups to `rules.move(character_id, move_id)` and generalize `MoveBoostMode` (`None`, `UpSpecialHelpless`, `LungeNoHelpless`) in `sim/physics.cpp`. Build `app/content_io.hpp/.cpp` on `nlohmann/json` for sanitized atomic JSON persistence under `data/stages/` and `data/characters/`, add non-destructive Move Preview to `SessionController` and launch-angle/selection highlights to `TelemetryRenderer`, and expose everything in a tabbed **Content Studio** inside `app/debug_ui.cpp`.

**Tech Stack:** C++20, CMake 3.20+, SDL3 (`release-3.2.30`), Dear ImGui (`v1.91.9b`), `nlohmann/json` (`v3.12.0`), OpenGL 3.3 Core, CTest.

**Spec:** [2026-12-21-milestone-2-2a-roster-stages-editors-design.md](file:///d:/EDGECASE/docs/superpowers/specs/2026-12-21-milestone-2-2a-roster-stages-editors-design.md)

## Global Constraints

- `sim/` MUST contain zero `float`, `double`, `<cmath>`, SDL, OpenGL, ImGui, JSON, OS headers, or heap allocations (`HYGIENE_CLEAN`).
- `edgecase_sim` and `edgecase_net` MUST NOT link or include `nlohmann_json`.
- `static_assert(sizeof(FighterState) == 68)`, `static_assert(sizeof(GameState) == 812)`, `std::has_unique_object_representations_v<GameState>`, and `static_assert(sizeof(SimRules) <= 48 * 1024)`.
- All Edgecase targets compile cleanly at `/W4 /permissive- /utf-8` (0 warnings in Edgecase sources, Debug & Release).
- Portable C++20 / SDL3 / OpenGL 3.3 Core across Windows and Linux (no Windows-only APIs).
- `data/` is listed in `.gitignore`; built-in defaults compile into `sim/` and `--smoke-test-frames` never reads user files from disk.

## Review Focus

1. **Sanitizer invariants & custom-stage spawn safety:** Extreme/malformed stage, character, or move values (`floor_x_min >= floor_x_max`, `total_frames == 0`, `start_frame > end_frame`, `radius <= 0`, zero weight/gravity, elevated or narrow custom deck) must sanitize safely without divide-by-zero, stuck moves, or fighters spawning floating/offstage (pinned in Task 1 & Task 5).
2. **Modernized mechanics state transitions & edge cases:** Directional Air Dodge into ground (wavedash) must slide cleanly without clipping stage geometry; L-Cancel must require a fresh Shield tap (continuous held Shield must not auto-L-cancel); Ground Tech must clear knockback cleanly without double-bouncing; `GameState` remains 812-byte POD (pinned in Task 2).
3. **JSON content persistence & path-traversal safety:** Corrupt/partial/out-of-range JSON in `data/stages/` or `data/characters/` must clamp/fallback cleanly without throwing; slugs with `../` or path separators must be sanitized; startup auto-load must populate only custom slots (`Characters 5–7`, `Stages 4–7`) without overwriting built-ins or touching smoke tests (pinned in Task 4).
4. **Move Preview isolation & rollback/rewind integrity:** Entering, scrubbing, and exiting `"Preview on P1"` (via toggle, `F2` Resume, tab switch, or `F5` Reset) must never corrupt rewind history, desync Rollback Stress peers, or leave stale `prev_render_state` ghosting (pinned in Task 5 & Task 6).
5. **Per-character move/projectile ownership & saucy animation combat reach:** Projectiles must look up their owner's `character_id` `MoveDef` (e.g., Blitz fast laser vs. Titan heavy shockwave), and upgraded full-body animations must keep all Phase 1/M2.1 combat tests and 6-player rollback soak 100% green (pinned in Task 1 & Task 3).

---

### Task 1: Multi-Slot `sim/` Roster (8 Characters × 24 Moves), 8 Stages, `MoveBoostMode` & Sanitizers

**Files:**
- Modify: `sim/moves.hpp`, `sim/character.hpp`, `sim/stage.hpp`, `sim/rules.hpp`, `sim/state.hpp`, `sim/sim.hpp`, `sim/sim.cpp`, `sim/physics.cpp`, `sim/combat.cpp`, `app/renderer.cpp`
- Test: `tests/test_rules_and_di.cpp`

**Interfaces:**
- Consumes: existing `sim/fixed.hpp`, `sim/skeleton.hpp`, `sim/input.hpp`
- Produces:
  - `sim/moves.hpp`: `MoveId::{DashAttack=21, SideSpecial=22, UpThrow=23, DownThrow=24, Count=25}`, `enum class MoveBoostMode : uint8_t { None = 0, UpSpecialHelpless = 1, LungeNoHelpless = 2 }`, `MoveDef::boost_mode`, `MoveDef::boost_frame`
  - `sim/character.hpp`: `CharacterId::{Base=0, Striker=1, Blitz=2, Zephyr=3, Titan=4, Custom1=5, Custom2=6, Custom3=7, Count=8}`, `enum class AnimStyle : uint8_t { Balanced=0, Rushdown=1, Spacie=2, Floaty=3, Heavy=4 }`, `CharacterDef::anim_style`, `CharacterDef::moves` (`std::array<MoveDef, kMoveCount>`)
  - `sim/stage.hpp`: `StageId::{Arena=0, Dreamscape=1, FinalGrid=2, Spire=3, Custom1=4, Custom2=5, Custom3=6, Custom4=7, Count=8}`
  - `sim/state.hpp`: `ActionState::{AirDodge=24, SpotDodge=25}`, `FighterState::tech_window` (replaces `_pad`, keeping `sizeof(FighterState)==68`, `sizeof(GameState)==812`)
  - `sim/rules.hpp`: `PhysicsTuning::{air_dodge_enabled, air_dodge_helpless, l_cancel_enabled, teching_enabled}`, `SimRules::move(CharacterId, MoveId)` (+ 1-arg `Base` alias), `sanitize_stage_def(StageDef&) noexcept`, `sanitize_character_def(CharacterDef&) noexcept`
  - `sim/sim.hpp`: 6-arg `init_game_state(seed, player_count, roster, starting_stocks, stage_id, rules)` (+ 5-arg overload defaulting to `StageId::Arena`)

- [ ] **Step 1: Write failing tests in `tests/test_rules_and_di.cpp`**

Add `test_multislot_roster_stages_per_character_moves_and_sanitizers`:
1. Verify `kCharacterCount == 8`, `kStageCount == 8`, `kMoveCount == 25`, `sizeof(SimRules) <= 48 * 1024`, `sizeof(GameState) == 812`.
2. Verify the 5 preloaded archetypes have distinct Smash 64-inspired physics & movesets: `Striker.run_speed > Base.run_speed`, `Blitz.jumpsquat_frames == 3`, `Blitz.moves[NeutralSpecial].proj_speed > Base.moves[NeutralSpecial].proj_speed`, `Zephyr.max_jumps == 5`, `Titan.weight_factor < Base.weight_factor`, `Striker.moves[DownSpecial].boost_mode == MoveBoostMode::LungeNoHelpless`.
3. Verify the 4 preloaded stages have distinct layouts (`Arena` 3 plats, `Dreamscape` wider floor & higher top plat, `FinalGrid` 0 plats, `Spire` 4 plats).
4. Verify per-character projectile & move lookup independence *(Review Focus #5)*: spawn P0 as `Blitz` and P1 as `Titan`, trigger Neutral Special on both, verify `Blitz`'s projectile travels faster and deals less base KB than `Titan`'s.
5. Verify `LungeNoHelpless` velocity boost fires at `boost_frame` without setting `helpless = 1`.
6. Verify `sanitize_stage_def` and `sanitize_character_def` repair degenerate inputs *(Review Focus #1)*: inverted `floor_x_min > floor_x_max`, `bottom_y > floor_y`, blast zones inside deck, `total_frames == 0`, `start_frame > end_frame`, `radius <= 0`, `weight_factor <= 0`, `gravity <= 0`, `max_jumps == 0`; verify `init_game_state` on an elevated narrow custom stage spawns fighters on `stage.floor_y` inside `[floor_x_min, floor_x_max]`.

- [ ] **Step 2: Run build to verify `edgecase_rules_and_di_tests` fails RED**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_rules_and_di_tests`
Expected: FAIL (missing `CharacterId::Striker`, `StageId::Dreamscape`, `MoveBoostMode`, `sanitize_stage_def`, etc.).

- [ ] **Step 3: Implement multi-slot `sim/` structs, 5 archetypes, 4 stages, `MoveBoostMode`, sanitizers, and per-character move lookups**

- Update `sim/moves.hpp`: add `MoveId::{DashAttack, SideSpecial, UpThrow, DownThrow}`, `MoveBoostMode`, `boost_mode` + `boost_frame`, default `Base` definitions for the 4 new moves.
- Update `sim/character.hpp` (include `sim/moves.hpp`): add `CharacterId` (8 slots), `AnimStyle`, `moves` array inside `CharacterDef`, and constexpr builders `make_base_character_def()`, `make_striker_character_def()`, `make_blitz_character_def()`, `make_zephyr_character_def()`, `make_titan_character_def()` matching the spec's exact archetype ratios, proportions, hurtboxes, and 24-move kits (`Custom1..3` default to `Base`).
- Update `sim/stage.hpp`: add `StageId` (8 slots) and constexpr builders for `Arena`, `Dreamscape`, `FinalGrid`, `Spire` (`Custom1..4` default to `Arena`).
- Update `sim/state.hpp`: add `ActionState::AirDodge`, `ActionState::SpotDodge`, rename `FighterState::_pad` to `tech_window`.
- Update `sim/rules.hpp`: add 4 `PhysicsTuning` toggles, replace flat `SimRules::moves` with `CharacterDef::moves` (`rules.move(cid, mid)` + `rules.move(mid)` Base alias), update `checksum_rules()`, add `static_assert(sizeof(SimRules) <= 48 * 1024)`, implement `sanitize_stage_def` & `sanitize_character_def`.
- Update `sim/sim.hpp`, `sim/sim.cpp`: add 6-arg `init_game_state(..., StageId, const SimRules&)` spawning at `stage.floor_y` with `x` clamped inside `[floor_x_min + 1, floor_x_max - 1]`.
- Update `sim/physics.cpp`, `sim/combat.cpp`, `app/renderer.cpp`: replace every `rules.move(mid)` with `rules.move(f.character_id, mid)` (or owner's `character_id` for projectiles), implement `MoveBoostMode::UpSpecialHelpless` and `MoveBoostMode::LungeNoHelpless` at `boost_frame`.
- Update `tests/test_rules_and_di.cpp` line 307 (`prio_rules.characters[0].moves[...]`).

- [ ] **Step 4: Build & run all Debug tests (excluding slow soak) + `sim/` hygiene scan**

Run:
`cmake --build d:\EDGECASE\build --config Debug -- /m; ctest --test-dir d:\EDGECASE\build -C Debug -E rollback_tests --output-on-failure`
`Select-String -Path d:\EDGECASE\sim\* -Pattern '\b(float|double|cmath|math\.h|windows\.h|SDL|imgui|GL|json|iostream|random|vector|unordered_map|chrono)\b'`
Expected: PASS, 0 compiler warnings, 0 forbidden tokens in `sim/`.

- [ ] **Step 5: Commit**

```powershell
git add sim/moves.hpp sim/character.hpp sim/stage.hpp sim/rules.hpp sim/state.hpp sim/sim.hpp sim/sim.cpp sim/physics.cpp sim/combat.cpp app/renderer.cpp tests/test_rules_and_di.cpp
git commit -m "feat(sim): add 8-slot Smash 64-inspired roster and stages with per-character moves and sanitizers"
```

---

### Task 2: Modernized Universal Mechanics (Air Dodge + Wavedash, Spot Dodge, Jump OoS, Side-B, 4-Way Throws, Dash Attack, L-Cancel & Ground Teching)

**Files:**
- Modify: `sim/physics.cpp`, `sim/combat.cpp`, `app/audio.hpp`, `app/audio.cpp`
- Test: `tests/test_combat_and_physics.cpp`

**Interfaces:**
- Consumes: Task 1's `ActionState::{AirDodge, SpotDodge}`, `FighterState::tech_window`, `MoveId::{DashAttack, SideSpecial, UpThrow, DownThrow}`, `PhysicsTuning::{air_dodge_enabled, air_dodge_helpless, l_cancel_enabled, teching_enabled}`
- Produces:
  - Full deterministic execution of all 8 modernized mechanics in `sim/physics.cpp` & `sim/combat.cpp`
  - `SoundCue::Dodge` and `SoundCue::Tech` in `app/audio.hpp/.cpp`

- [ ] **Step 1: Write failing tests in `tests/test_combat_and_physics.cpp`**

Add `test_modernized_smash_mechanics_air_dodge_spot_dodge_oos_throws_lcancel_tech`:
1. **Directional Air Dodge + Wavedash** *(Review Focus #2)*: Jump P0, press `Shield` + down-right diagonal (`stick_x=100, stick_y=-80`) on first airborne frame → enters `AirDodge`, gains `invuln_frames > 0`, touches floor into `Landing` with positive sliding horizontal momentum (`pos.x` advances smoothly across floor without clipping below `floor_y`); airborne completion sets `helpless == 1` when `air_dodge_helpless == 1` and `helpless == 0` when toggled to `0`.
2. **Spot Dodge:** In `Shield`, tap Down (`sy <= -0.75`) → enters `SpotDodge`, gains `invuln_frames > 0`, returns to `Idle` at frame 22.
3. **Jump Out of Shield:** In `Shield` (0 shieldstun), press `Jump` → transitions directly to `Jumpsquat`.
4. **Side Special & Dash Attack:** In `Idle`, press `Right + Special` → starts `MoveId::SideSpecial`; while `Run`, press `Attack` → starts `MoveId::DashAttack` with forward velocity carry.
5. **Up Throw & Down Throw:** Grab opponent into `GrabHold`, press Up → `UpThrow` launches strongly upward (`vel.y + kb.y > 0`); press Down → `DownThrow` launches upward/pop-up cleanly.
6. **L-Cancel / Z-Cancel** *(Review Focus #2)*: Perform `DownAir` (`landing_lag_frames = 14`), tap `Shield` 3 frames before touching floor → landing lag completes in `7` frames instead of `14`; verify holding `Shield` continuously for 20+ frames does NOT trigger L-Cancel, and setting `l_cancel_enabled = 0` disables it.
7. **Ground Teching** *(Review Focus #2)*: Launch fighter downward into stage floor in `Hitstun`; without Shield tap, fighter bounces (`knockback_vel.y > 0`); with fresh Shield tap within 10 frames before impact, fighter cancels knockback (`knockback_vel == 0`, `hitstun_frames == 0`), gains `invuln_frames == 14`, and enters `Landing` (neutral) or `Roll` (holding Left/Right).

- [ ] **Step 2: Run build & `combat_and_physics_tests` to verify RED**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_combat_and_physics_tests; d:\EDGECASE\build\Debug\edgecase_combat_and_physics_tests.exe`
Expected: FAIL on the new modernized mechanics test.

- [ ] **Step 3: Implement all 8 mechanics in `sim/physics.cpp`, throw handling in `sim/combat.cpp`, and dodge/tech SFX in `app/audio.hpp/.cpp`**

- `sim/physics.cpp`:
  - Split `f.tech_window` cleanly into bit 7 (`kLCancelledFlag = 0x80u`) and low 7 bits (`kTechTimerMask = 0x7Fu`, countdown `0..10`): tick down only the low 7-bit timer each frame when `> 0`; arm low 7 bits to `10u` on fresh `shield_pressed` during airborne `Attack` or `Hitstun` (rising edge only, never while held!). Clear `kLCancelledFlag` on leaving `ActionState::Landing`.
  - `Jump`/`Fall`: on `shield_pressed` with `f.helpless == 0u && phys.air_dodge_enabled != 0u`, enter `ActionState::AirDodge`, compute normalized `(sx, sy) * 0.62` burst (`0` if stick in deadzone).
  - `ActionState::AirDodge`: 26f duration, `invuln_frames = 16` at frame 3, `vel *= 0.90` per frame (no gravity during burst); landing on stage/platform enters `ActionState::Landing` (10f wavedash lag while preserving horizontal `vel.x` for smooth floor sliding!). Finishing airborne enters `Fall` with `f.helpless = phys.air_dodge_helpless`.
  - `ActionState::Shield`: when `shieldstun_frames == 0`: `jump_pressed` or tap-jump → `Jumpsquat`; Down smash-tap (`sy <= -smash_stick_threshold && smash_tap_y in 1..4`) → `SpotDodge` (22f, `invuln_frames = 12` at frame 3).
  - `select_special`: horizontal `abs(sx) >= 0.50 && abs(sx) > abs(sy)` → face `sx`, return `MoveId::SideSpecial`.
  - `ActionState::Run`: `attack_pressed` without Up/Down stick tilt (`abs(sy) < dir_thresh`) → `start_move(f, ActionState::Attack, MoveId::DashAttack)` preserving forward `vel.x` momentum.
  - `ActionState::GrabHold`: check `sy >= 0.50 → UpThrow`, `sy <= -0.50 → DownThrow` (alongside Forward/Back throw), and update `ActionState::Grabbed` + `sim/combat.cpp` throw-release check to include `UpThrow` & `DownThrow`.
  - Aerial landing L-Cancel: when landing from `Attack` with `is_aerial != 0u`, if `phys.l_cancel_enabled != 0u && (f.tech_window & kTechTimerMask) >= 4u`, set `f.tech_window = kLCancelledFlag`; inside `ActionState::Landing`, halve `lag` (`std::max<uint16_t>(2u, lag / 2u)`) whenever `(f.tech_window & kLCancelledFlag) != 0u`!
  - Hitstun ground collision: when impacting floor or solid platform in `Hitstun` with `phys.teching_enabled != 0u && (f.tech_window & kTechTimerMask) > 0u`: zero `knockback_vel` & `hitstun_frames`, set `f.invuln_frames = 14u`, clear `f.tech_window = 0u`, and enter `Roll` (facing stick dir) if `abs(sx) >= 0.50` else `Landing`!
- `app/audio.hpp/.cpp`: add `SoundCue::Dodge` (crisp filtered whoosh) and `SoundCue::Tech` (bright crystalline chime) triggered on `AirDodge`/`SpotDodge` entry and `Hitstun -> Landing/Roll (invuln > 0)` transition.

- [ ] **Step 4: Build & run `combat_and_physics_tests`, `rules_and_di_tests`, `app_helpers_tests` + `sim/` hygiene**

Run:
`cmake --build d:\EDGECASE\build --config Debug -- /m; ctest --test-dir d:\EDGECASE\build -C Debug -E rollback_tests --output-on-failure`
Expected: PASS, 0 warnings, `HYGIENE_CLEAN`.

- [ ] **Step 5: Commit**

```powershell
git add sim/physics.cpp sim/combat.cpp app/audio.hpp app/audio.cpp tests/test_combat_and_physics.cpp
git commit -m "feat(sim): add air dodge, wavedash, spot dodge, jump OoS, side-B, 4-way throws, dash attack, L-cancel, and ground tech"
```

---

### Task 3: Saucy Full-Body Combat, Aerial, Special, Dodge & Jump Animations (`sim/anim.hpp`)

**Files:**
- Modify: `sim/anim.hpp`
- Test: `tests/test_rules_and_di.cpp`

**Interfaces:**
- Consumes: Task 1's `AnimStyle`, `MoveId::{DashAttack, SideSpecial, UpThrow, DownThrow}`, `ActionState::{AirDodge, SpotDodge}`
- Produces:
  - `sample_local_pose(AnimStyle style, ActionState state, MoveId move, uint16_t state_frame) noexcept` (plus backward-compatible `sample_local_pose(CharacterId, ActionState, MoveId, state_frame)` calling `get_character_def(cid).anim_style`)
  - Overhauled full-body clips for all punches, kicks, smashes, aerials, specials, throws, dash attack, air/spot dodge, jumpsquat, jump, fall, landing, and per-`AnimStyle` flagship variations

- [ ] **Step 1: Write failing test `test_saucy_combat_and_jump_animations_articulation` in `tests/test_rules_and_di.cpp`**

Assert *(Review Focus #5)*:
1. `Jab` and `ForwardSmash` exhibit full-body punch articulation: elbow flex (`ElbowR.rz` changes by `>= 35°` between windup and snap), torso twist (`Chest.ry` or `Spine.ry` non-zero), and knee bend (`KneeL.rz != 0` or `KneeR.rz != 0`).
2. `ForwardTilt` and `ForwardAir` exhibit chambered-knee → snap-kick articulation (`KneeR.rz` bends `>= 35°` during chambering and extends on impact, with supporting/counterweight torso lean).
3. `Jumpsquat` compresses pelvis (`Pelvis.offset.y < 0`) with bent knees (`KneeL/R <= -35°`), and `Jump` transitions from explosive upward stretch into an athletic tucked apex (`KneeL/R` articulated).
4. `AirDodge`, `SpotDodge`, `DashAttack`, `SideSpecial`, `UpThrow`, and `DownThrow` produce distinct non-idle poses.
5. Per-`AnimStyle` signature flair: `sample_local_pose(AnimStyle::Rushdown, Attack, ForwardAir, 10)` differs from `AnimStyle::Balanced`, and `AnimStyle::Heavy` `ForwardSmash` differs from `AnimStyle::Balanced`.

- [ ] **Step 2: Build & run `rules_and_di_tests` to verify RED**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_rules_and_di_tests; d:\EDGECASE\build\Debug\edgecase_rules_and_di_tests.exe`
Expected: FAIL (existing punches/kicks have 0 knee/elbow articulation and no `AnimStyle` overload).

- [ ] **Step 3: Overhaul combat, aerial, special, dodge, and jump animations in `sim/anim.hpp`**

- Add `sample_local_pose(AnimStyle, ActionState, MoveId, uint16_t)` and update `sample_fighter_pose(fighter, rules)` to pass `rules.character(fighter.character_id).anim_style`.
- Author dynamic 4–6 keyframe, 8–16 bone poses across:
  - Punches (`Jab`, `UpTilt`, `ForwardSmash`, `NeutralSpecial`, `UpSpecial`): cocked elbow + hip/chest windup twist + planted bent knees + snapping extension + opposite-arm guard pullback + follow-through.
  - Kicks (`ForwardTilt`, `DownTilt`, `DownSmash`, `NeutralAir`, `ForwardAir`, `BackAir`, `UpAir`, `DownAir`): knee chamber + torso lean counterweight + explosive leg whip + bent standing/off-leg + recoil.
  - New moves/states (`DashAttack`, `SideSpecial`, `UpThrow`, `DownThrow`, `AirDodge`, `SpotDodge`) and upgraded `Jumpsquat`, `Jump`, `Fall`, `Landing`.
  - Flagship `AnimStyle` pose overrides (`Rushdown` knee-first Fair & stomp Dair & lunging Side/Down-B; `Spacie` crouched shine Down-B & flash Side-B; `Floaty` tucked spin Nair & heavy hammer Side-B; `Heavy` two-handed windup FSmash & spinning lariat Up-B).
- Verify active-frame hitbox bone reach stays crisp so every existing combat test continues to connect cleanly.

- [ ] **Step 4: Build & run ALL CTest suites (Release) + `sim/` hygiene scan**

Run:
`cmake --build d:\EDGECASE\build --config Release -- /m; ctest --test-dir d:\EDGECASE\build -C Release --output-on-failure`
`Select-String -Path d:\EDGECASE\sim\* -Pattern '\b(float|double|cmath|math\.h|windows\.h|SDL|imgui|GL|json|iostream|random|vector|unordered_map|chrono)\b'`
Expected: 7/7 Release suites PASS (including 10,000-frame 6P rollback soak!), 0 warnings, `HYGIENE_CLEAN`.

- [ ] **Step 5: Commit**

```powershell
git add sim/anim.hpp tests/test_rules_and_di.cpp
git commit -m "feat(sim): overhaul punch, kick, aerial, special, dodge, and jump animations with full-body sauce and archetype flair"
```

---

### Task 4: Content Metadata & Sanitized Atomic JSON Save/Load (`app/content_io`)

**Files:**
- Create: `app/content_io.hpp`, `app/content_io.cpp`
- Modify: `CMakeLists.txt`, `.gitignore`
- Test: `tests/test_app_helpers.cpp`

**Interfaces:**
- Consumes: Task 1's `sim::StageDef`, `sim::CharacterDef`, `sim::MoveDef`, `sim::SimRules`, `sim::sanitize_stage_def`, `sim::sanitize_character_def`, `nlohmann::json`
- Produces:
  - `struct edgecase::app::ContentMetadata` (`std::array<std::string, sim::kCharacterCount> character_names`, `std::array<std::string, sim::kStageCount> stage_names`, `static ContentMetadata defaults()`)
  - `std::string sanitize_content_slug(const std::string& name)`
  - `std::string serialize_stage_json(const std::string& name, const sim::StageDef& stage, int preferred_slot = -1)`
  - `bool deserialize_stage_json(const std::string& json_text, std::string& out_name, sim::StageDef& out_stage, int& out_preferred_slot)`
  - `std::string serialize_character_json(const std::string& name, const sim::CharacterDef& ch, int preferred_slot = -1)`
  - `bool deserialize_character_json(const std::string& json_text, std::string& out_name, sim::CharacterDef& out_ch, int& out_preferred_slot)`
  - `bool save_stage_file(const std::string& dir, const std::string& name, const sim::StageDef& stage, int preferred_slot = -1, std::string* out_path = nullptr)`
  - `bool load_stage_file(const std::string& path, std::string& out_name, sim::StageDef& out_stage, int& out_preferred_slot)`
  - `bool save_character_file(const std::string& dir, const std::string& name, const sim::CharacterDef& ch, int preferred_slot = -1, std::string* out_path = nullptr)`
  - `bool load_character_file(const std::string& path, std::string& out_name, sim::CharacterDef& out_ch, int& out_preferred_slot)`
  - `std::vector<std::string> list_json_files(const std::string& dir)`
  - `void autoload_custom_content(const std::string& data_root, sim::SimRules& rules, ContentMetadata& meta)`

- [ ] **Step 1: Update `CMakeLists.txt` & `.gitignore`, write failing tests in `tests/test_app_helpers.cpp`**

- Add `app/content_io.cpp` to `edgecase_app_core` in `CMakeLists.txt`; add `data/` to `.gitignore`.
- Add `test_content_io_stage_and_character_json_roundtrip_sanitization_and_autoload` *(Review Focus #3)*:
  1. Round-trip custom `StageDef` (4 platforms, custom ledges, blast zones, `preferred_slot = 5`) and custom `CharacterDef` (modified attributes, `rest_offsets`, `hurtboxes`, `AnimStyle::Heavy`, custom `SideSpecial` lunge + `NeutralSpecial` projectile, `preferred_slot = 6`) through serialize → deserialize; verify exact values within fixed-point tolerance (`<= 0.001`).
  2. Corrupt JSON (`"{bad"`) returns `false` and restores safe defaults; out-of-range/inverted JSON (`floor_x_min: 50, floor_x_max: -50, gravity: -9, total_frames: 0`) returns `true` with sanitized valid values via `sanitize_stage_def`/`sanitize_character_def`.
  3. `sanitize_content_slug("../evil/..\\My Stage!!")` produces safe `"evilmy_stage"` (zero `/`, `\`, or `..`).
  4. `autoload_custom_content` against a temporary test directory loads custom files into custom slots (`Stages 4..7`, `Characters 5..7`) respecting `preferred_slot`, leaves built-in slots (`0..3` / `0..4`) untouched even if a file specifies `preferred_slot = 0`, and cleans up the temp directory afterward.

- [ ] **Step 2: Run CMake configure/build to verify RED**

Run: `cmake -S d:\EDGECASE -B d:\EDGECASE\build; if ($LASTEXITCODE -eq 0) { cmake --build d:\EDGECASE\build --config Debug --target edgecase_app_helpers_tests }`
Expected: FAIL (missing `app/content_io.hpp/.cpp`).

- [ ] **Step 3: Implement `app/content_io.hpp` and `app/content_io.cpp`**

- Implement `ContentMetadata::defaults()` with exact display names (`Vanguard`, `Striker`, `Blitz`, `Zephyr`, `Titan`, `Custom 1..3`; `Arena`, `Dreamscape`, `Final Grid`, `Spire`, `Custom Stage 1..4`).
- Implement safe `Fixed32` decimal JSON helpers, `BoneId`/`AnimStyle`/`MoveBoostMode`/`MoveId` name tables, `sanitize_content_slug`, atomic `.tmp` → rename file writes (auto-creating parent directories with `std::filesystem::create_directories`), bounded file reads (1 MiB cap), and `autoload_custom_content` (ignoring `preferred_slot` outside custom range `[4..7]` for stages / `[5..7]` for characters).

- [ ] **Step 4: Build & run `app_helpers_tests`**

Run:
`cmake -S d:\EDGECASE -B d:\EDGECASE\build; cmake --build d:\EDGECASE\build --config Debug --target edgecase_app_helpers_tests -- /m; ctest --test-dir d:\EDGECASE\build -C Debug -R app_helpers_tests --output-on-failure`
Expected: PASS, 0 warnings.

- [ ] **Step 5: Commit**

```powershell
git add CMakeLists.txt .gitignore app/content_io.hpp app/content_io.cpp tests/test_app_helpers.cpp
git commit -m "feat(app): add sanitized atomic JSON save/load and custom-slot auto-load for stages and characters"
```

---

### Task 5: Multi-Slot `SessionController`, Non-Destructive Move Preview & 3D Studio Highlights (`app/session_controller`, `app/renderer`)

**Files:**
- Modify: `app/session_controller.hpp`, `app/session_controller.cpp`, `app/renderer.hpp`, `app/renderer.cpp`
- Test: `tests/test_lab_logic.cpp`, `tests/test_app_helpers.cpp`

**Interfaces:**
- Consumes: Task 1's `StageId`, `CharacterId`, 6-arg `init_game_state`
- Produces:
  - `SessionController`: `set_stage(sim::StageId)`, `active_stage() const`, `set_player_character(std::size_t slot, sim::CharacterId)`, `active_roster() const`, `begin_move_preview(sim::CharacterId, sim::MoveId, uint16_t frame)`, `update_move_preview(sim::CharacterId, sim::MoveId, uint16_t frame)`, `end_move_preview()`, `is_move_preview_active() const`, `preview_state() const`
  - `struct edgecase::app::EditorVisualHighlights { int selected_platform{-1}; int selected_hurtbox{-1}; int selected_hitbox{-1}; bool show_launch_arrows{true}; }`
  - `TelemetryRenderer::render(..., const EditorVisualHighlights& highlights = {})`

- [ ] **Step 1: Write failing tests in `tests/test_lab_logic.cpp`**

Add `test_multislot_stage_roster_persistence_and_move_preview_isolation` *(Review Focus #1 & #4)*:
1. Set stage to `StageId::FinalGrid` and roster P0=`Striker`, P1=`Titan`, call `reset_match` → verify `state().stage.stage_id == FinalGrid`, `fighters[0].character_id == Striker`, `fighters[1].character_id == Titan`.
2. Edit stage `floor_y = +3.0`, narrow deck `[-3, +3]`, call `reset_dummy(1)` → verify P1 spawns on `y == 3.0` and `x ∈ [-2.0, +2.0]`.
3. Advance 15 live frames with Rollback Stress enabled, record `pre_chk = checksum(session.state())`, `pre_hist = history_count()`, `pre_rebuilds = peer_rebuild_count()`. Enter `begin_move_preview(Blitz, UpSmash, 10)`, verify `is_move_preview_active()`, `preview_state().fighters[0].character_id == Blitz`, `preview_state().fighters[0].state_frame == 10`, and `session.state()` + `history_count()` + `peer_rebuild_count()` are untouched! Call `end_move_preview()`, verify `checksum(session.state()) == pre_chk` and resuming steps cleanly with `desync_count == 0`.

- [ ] **Step 2: Build & run `edgecase_lab_tests` to verify RED**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_lab_tests; d:\EDGECASE\build\Debug\edgecase_lab_tests.exe`
Expected: FAIL (missing `set_stage`, `set_player_character`, `begin_move_preview`, etc.).

- [ ] **Step 3: Implement multi-slot session state, non-destructive Move Preview, and 3D Studio Highlights**

- `app/session_controller.hpp/.cpp`:
  - Add `active_stage_` (default `Arena`) and `active_roster_` (default all `Base`); use them in `reset_match(...)`.
  - Update `reset_dummy(...)` to spawn on `stage.floor_y` with `x` clamped safely inside `[stage.floor_x_min + 1, stage.floor_x_max - 1]`.
  - Implement `begin_move_preview` / `update_move_preview` / `end_move_preview`: build an isolated `preview_state_` on the active stage (P1 centered at `(0, floor_y)` facing `+1` executing the selected move/frame with `character_id`, P2 standing at `(+2.2, floor_y)` facing `-1` for reach reference), pausing live stepping while preview is active without mutating `current_state_`, `history_`, or `peers_`, and restoring prior `paused_` flag cleanly on `end_move_preview()` (auto-exiting preview on `reset_match`).
- `app/renderer.hpp/.cpp`:
  - Add `EditorVisualHighlights` parameter (defaulted for full backward compatibility).
  - Highlight `selected_platform` in bright gold wireframe; highlight `selected_hurtbox` & `selected_hitbox` in gold.
  - When `overlays.show_hitboxes && highlights.show_launch_arrows`, draw a crisp directional launch-angle vector arrow out of each active hitbox center (`cos/sin(launch_angle)` flipped by `f.facing`, scaled cleanly by `0.7 + kb_scaling`).
  - Scale torso/shoulder limb prism thickness mildly from `rest_offsets[ShoulderR].z` so `Titan` looks visibly broader and `Zephyr` looks compact!

- [ ] **Step 4: Build & run `lab_tests` and `app_helpers_tests`**

Run:
`cmake --build d:\EDGECASE\build --config Debug --target edgecase_lab_tests edgecase_app_helpers_tests -- /m; ctest --test-dir d:\EDGECASE\build -C Debug -R "lab_tests|app_helpers_tests" --output-on-failure`
Expected: PASS, 0 warnings.

- [ ] **Step 5: Commit**

```powershell
git add app/session_controller.hpp app/session_controller.cpp app/renderer.hpp app/renderer.cpp tests/test_lab_logic.cpp
git commit -m "feat(app): add multi-slot stage/roster session setup, isolated move preview, and 3D studio highlights"
```

---

### Task 6: Match Pickers, Tabbed Content Studio Editors (Stage, Fighter, Moves) & Startup Auto-Load (`app/debug_ui`, `app/main`)

**Files:**
- Modify: `app/debug_ui.hpp`, `app/debug_ui.cpp`, `app/main.cpp`

**Interfaces:**
- Consumes: Task 4's `ContentMetadata`, `save_*`/`load_*`/`list_json_files`/`autoload_custom_content`; Task 5's `SessionController` stage/roster/move-preview API & `EditorVisualHighlights`
- Produces:
  - Updated `LabUiState` (`ContentMetadata content_meta`, Studio editor selection state, `EditorVisualHighlights highlights`)
  - Complete in-app **Stage Picker**, **Per-Player Character Picker**, **Modernized Mechanics Tuning Toggles**, and tabbed **Content Studio** (`Stage` / `Fighter` / `Moves` tabs) in `app/debug_ui.cpp`
  - Clean startup custom-slot auto-load & Move Preview render/exit wiring in `app/main.cpp`

- [ ] **Step 1: Update `app/debug_ui.hpp`, `app/debug_ui.cpp`, and `app/main.cpp`**

- `app/debug_ui.hpp`: add `ContentMetadata content_meta{ContentMetadata::defaults()}`, Studio state (`studio_stage_slot`, `studio_char_slot`, `studio_move_idx`, `studio_hitbox_idx`, `studio_hurtbox_idx`, `studio_platform_idx`, `studio_auto_sync_ledges{true}`, `studio_mirror_bones{true}`, `studio_move_preview{false}`, `studio_preview_frame{0}`, `studio_status_msg`), and `EditorVisualHighlights highlights{}`.
- `app/debug_ui.cpp`:
  - Update `action_state_name` (`AirDodge`, `SpotDodge`) and `move_id_name` (`DashAttack`, `SideSpecial`, `UpThrow`, `DownThrow`).
  - Show live character name on bottom HUD cards (`P1 STRIKER`, `P2 DUMMY [TITAN]`).
  - In **Session & Inputs**: add Stage dropdown (`0..7`) calling `session.set_stage(...)`, and per-player Character dropdown (`P1..P6`, including P2 Dummy) calling `session.set_player_character(...)`.
  - In **Live Physics Tuning**: add checkboxes for `Directional Air Dodge`, `Air Dodge Helpless`, `L-Cancel / Z-Cancel`, and `Ground Teching`, and show live fighter attributes for the currently selected character.
  - Add collapsible **"Content Studio (Stage / Fighter / Moves)"** with 3 tabs (`Stage`, `Fighter`, `Moves`):
    - **Stage Tab:** Slot selector `0..7`, editable name buffer, Clone From / Reset Default, Save to `data/stages/` (passing `preferred_slot = slot >= 4 ? slot : -1`) & Load dropdown from `list_json_files("data/stages")`, deck bounds + `Auto-Sync Ledges` + manual ledges + platforms (`0..4`, Add/Remove, highlights selected platform in gold) + blast zones + respawn pos + `"Play This Stage"` button. Always sanitize via `sim::sanitize_stage_def` before `session.set_rules(...)`.
    - **Fighter Tab:** Slot selector `0..7`, editable name buffer, `AnimStyle` dropdown, Clone From / Reset Default, Save to `data/characters/` (passing `preferred_slot = slot >= 5 ? slot : -1`) & Load dropdown from `list_json_files("data/characters")`, Movement/Jump/ECB/Ledge sliders, 19-Bone Proportions sliders (`Mirror L↔R` toggle), and 7 Hurtboxes (bone/offset/radius, highlights selected hurtbox in gold). Always sanitize via `sim::sanitize_character_def` before `session.set_rules(...)`.
    - **Moves Tab:** Character slot `0..7`, Move dropdown (all 24 moves), frame data (`Total Frames`, `Landing Lag`, `Is Aerial`), Projectile params, Velocity Boost (`None / Up-B Helpless / Lunge No-Helpless`, `Boost Frame`, `Boost Vel X/Y`), Hitboxes (`0..2`, Add/Remove, Bone, Offset, Radius, Start..End, Damage, KB Base/Scaling, Launch Angle deg, Priority, Grab, Unblockable, highlights selected hitbox in gold), and non-destructive **"Preview on P1"** toggle + Frame scrubber (`0..total_frames`, auto-enabling hitboxes/hurtboxes while previewing, auto-calling `end_move_preview()` when unchecked or when leaving the Moves tab!).
- `app/main.cpp`:
  - On normal startup (`smoke_test_frames == 0`), call `autoload_custom_content("data", rules_copy, ui.content_meta)` and `session.set_rules(rules_copy)`.
  - If user presses `F2` / Start (Resume) or `F5` (Reset) while `session.is_move_preview_active()`, call `session.end_move_preview()`, clear `ui.studio_move_preview = false`, and sync `prev_render_state = session.state()`.
  - Render `const GameState& render_curr = session.is_move_preview_active() ? session.preview_state() : session.state();` with `interp_alpha = session.is_move_preview_active() ? 1.0f : ...` and pass `ui.highlights` to `renderer.render(...)`!

- [ ] **Step 2: Full Debug & Release Verification Gate (Builds, All 7 CTest Suites, GPU Smoke Tests & `sim/` Hygiene)**

Run:
```powershell
cmake --build d:\EDGECASE\build --config Debug -- /m
ctest --test-dir d:\EDGECASE\build -C Debug --output-on-failure
d:\EDGECASE\build\Debug\edgecase_app.exe --smoke-test-frames 60
cmake --build d:\EDGECASE\build --config Release -- /m
ctest --test-dir d:\EDGECASE\build -C Release --output-on-failure
d:\EDGECASE\build\Release\edgecase_app.exe --smoke-test-frames 60
Select-String -Path d:\EDGECASE\sim\* -Pattern '\b(float|double|cmath|math\.h|windows\.h|SDL|imgui|GL|json|iostream|random|vector|unordered_map|chrono)\b'
```
Expected: 0 compiler warnings (Debug & Release), 7/7 CTest PASS (Debug & Release), both GPU smoke tests exit `0` with identical bit-exact checksums (`gl_err=0, desyncs=0`), `HYGIENE_CLEAN`.

- [ ] **Step 3: Commit**

```powershell
git add app/debug_ui.hpp app/debug_ui.cpp app/main.cpp
git commit -m "feat(app): add match stage/character pickers, tabbed Content Studio editors, and startup custom auto-load"
```

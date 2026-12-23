# Pass 5.4 — Expanded 12-Slot Roster & Signature Specials Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Expand Edgecase from 8 to 12 fighter slots (`Vanguard`, `Striker`, `Blitz`, `Zephyr`, `Titan`, `Quake`, `Custom 1..6`), add data-driven `SpecialBehavior` mechanics (`ChargePunch`, `SeismicWave`, `InhaleCopy`, `Reflector`), and integrate full 3D visuals, VFX, synth SFX, HUD gauges/badges, Studio editing, JSON persistence, and online protocol `v4`.

**Architecture:** `SpecialBehavior` lives in an existing 1-byte padding slot on `MoveDef` (keeping `sizeof(MoveDef) == 120`), while `FighterState` grows by 4 aligned bytes (`68 -> 72 B`, `GameState == 840 B`) for `special_charge`, `release_charge`, `copied_character`, and `special_flags`, and `ProjectileState` repurposes its 1-byte pad as `flags` (`source_char_nibble` + `Reflected`/`SeismicWave`/`SpitStar` bits, staying `24 B`). Shared helpers in `sim/rules.hpp` (`effective_move_character`, `resolve_projectile_hitbox`, `scale_charge_punch_hitbox`) keep simulation, debug hitboxes, VFX, and rendering bit-exact, while `net/` bumps to protocol `v4` with backward-compatible 8→12-slot `AccountStore` loading.

**Tech Stack:** C++20, Fixed-Point Q16.16 `sim/`, pure-OS UDP rollback & Online Lobby `net/`, SDL3 + OpenGL 3.3 Core + Dear ImGui + `nlohmann/json` `app/`, CMake + CTest.

**Spec:** [2026-12-22-pass-5-4-roster-12-signature-specials-design.md](file:///d:/EDGECASE/docs/superpowers/specs/2026-12-22-pass-5-4-roster-12-signature-specials-design.md)

## Global Constraints

- Zero third-party brand or community slang strings anywhere in UI, code, comments, tests, or build scripts (`APP_BRAND_CLEAN_ZERO_HITS`).
- Zero new third-party dependencies.
- Pure fixed-point Q16.16 in `sim/` (zero floating-point arithmetic, zero implicit struct padding, `std::has_unique_object_representations_v` verified).
- Stack frames strictly `< 32 KB` (all temporary `SimRules` copies heap-allocated via `std::make_unique<sim::SimRules>`).
- 0 compiler warnings across all 4 CMake configs (`Debug STUDIO=ON`, `Release STUDIO=ON`, `Release STUDIO=OFF`, `Release APP=OFF`) and bit-identical `STUDIO=ON` vs `STUDIO=OFF` GPU smoke checksum (`desyncs=0 gl_err=0`).

## Review Focus

1. **Swallowing a fighter mid-Inhale must never morph into their NeutralSpecial during Inhale's own recovery frames** (`kSpecialFlagUsingCopy` latch pinned in Task 2 test `InhaleSwallowDoesNotMorphMidRecovery`).
2. **1-tick burst flags (`kSpecialFlagReflectBurst`, `kSpecialFlagCopyBurst`, `kSpecialFlagArmorHit`) must clear on the next tick even while `hitlag_frames > 0`** (pinned in Task 2 test `SpecialBurstFlagsClearDuringHitlag`).
3. **Swallowing a projectile when all 16 projectile slots are occupied must still spawn a Spit Star via in-place slot reuse without being reflected or hitting on frame 0** (pinned in Task 2 test `InhaleSwallowsProjectileAtFullPoolAndSpitsStar`).
4. **SeismicWave riding a flat/sloped deck under a low pass-through platform (`<= 0.90u` above) must stay on the floor instead of teleporting upward** (pinned in Task 2 test `SeismicWaveDoesNotTeleportOntoLowPlatform`).
5. **Legacy 8-character `accounts.tsv` rows must load cleanly into the 12-slot `AccountStore` with slots `8..11` zero-padded, and `Animation Studio` copy-to-custom buttons must target `Custom1..Custom6` (`6..11`) without overwriting `Quake` (`5`)** (pinned in Task 3 test `AccountStoreLoadsLegacy8SlotRowsInto12Slots` and Task 5 test `CustomSlotCopyRangeNeverOverwritesQuake`).

---

### Task 1: 12-Slot Roster Data, POD State Extensions, Shared Helpers & Siege/Special Animations (`sim/`)

**Files:**
- Modify: `sim/character.hpp`
- Modify: `sim/moves.hpp`
- Modify: `sim/state.hpp`
- Modify: `sim/rules.hpp`
- Modify: `sim/anim.hpp`
- Test: `tests/test_rules_and_di.cpp`

**Interfaces:**
- Produces in `sim/character.hpp`:
  - `enum class CharacterId : uint8_t { Base=0, Striker=1, Blitz=2, Zephyr=3, Titan=4, Quake=5, Custom1=6, Custom2=7, Custom3=8, Custom4=9, Custom5=10, Custom6=11, Count=12 };`
  - `enum class AnimStyle : uint8_t { Balanced=0, Rushdown=1, Spacie=2, Floaty=3, Heavy=4, Siege=5 };`
  - `constexpr CharacterDef make_quake_character_def() noexcept`
- Produces in `sim/moves.hpp`:
  - `enum class SpecialBehavior : uint8_t { Standard=0, ChargePunch=1, SeismicWave=2, InhaleCopy=3, Reflector=4 };`
  - `MoveDef::special_behavior` (`sizeof(MoveDef) == 120`)
- Produces in `sim/state.hpp`:
  - `ActionState::SpecialCharge = 26`
  - `FighterState` (`72 B`): `special_charge`, `release_charge`, `copied_character`, `special_flags` + `kSpecialFlagReflector`, `kSpecialFlagArmor`, `kSpecialFlagCopyBurst`, `kSpecialFlagReflectBurst`, `kSpecialFlagUsingCopy`, `kSpecialFlagArmorHit`
  - `ProjectileState` (`24 B`): `flags` + `kProjFlagReflected`, `kProjFlagSeismicWave`, `kProjFlagSpitStar` + `make_proj_flags`, `proj_source_char`, `proj_is_reflected`, `proj_is_seismic`, `proj_is_spit_star`
  - `GameState` (`840 B`)
- Produces in `sim/rules.hpp`:
  - `constexpr CharacterId effective_move_character(const FighterState& f, MoveId mid, const SimRules& rules) noexcept`
  - `constexpr bool resolve_projectile_hitbox(const ProjectileState& proj, const SimRules& rules, HitboxDef& out_hb) noexcept`
  - `constexpr HitboxDef scale_charge_punch_hitbox(const HitboxDef& hb, uint8_t release_charge) noexcept`

- [ ] **Step 1: Write failing tests in `tests/test_rules_and_di.cpp`**

Update hardcoded size/roster assertions (`kCharacterCount == 12`, `sizeof(FighterState) == 72`, `sizeof(GameState) == 840`, `sizeof(SimRules) <= 64*1024`), update the Titan-vs-Blitz projectile test (`462-497`) to compare `Quake` vs `Blitz`, include `AnimStyle::Siege` and `CharacterId::Quake` in the pose & ground-clearance sweep (`>= -0.12` on all frames), and add tests verifying:
- `Quake` (`CharacterId::Quake == 5`, `AnimStyle::Siege`, `weight_factor == 0.74`, `NeutralSpecial.special_behavior == SpecialBehavior::SeismicWave`).
- `Titan` `NeutralSpecial` is `ChargePunch` (`spawns_projectile == 0`), `Zephyr` `NeutralSpecial` is `InhaleCopy` (`spawns_projectile == 0`), `Blitz` `DownSpecial` is `Reflector`.
- `sanitize_character_def` clamps out-of-range `AnimStyle` (`> Siege`) and `SpecialBehavior` (`> Reflector`), and `checksum_rules` changes when `special_behavior` changes.
- `make_proj_flags` / `proj_source_char` round-trips all 12 `CharacterId`s cleanly while masking `low_bits` and clamping `>= kCharacterCount` to `Base`.
- `effective_move_character` returns `copied_character` ONLY when `kSpecialFlagUsingCopy` is latched on `NeutralSpecial`; `scale_charge_punch_hitbox` scales damage `12 -> 24`, `kb_base` `24 -> 42`, `kb_scaling` `0.82 -> 1.27`, `radius` `0.56 -> 0.72` at `release_charge == 100` and clamps to sanitizer ceilings.
- `sample_fighter_pose` produces valid finite poses for `ActionState::SpecialCharge` and `AnimStyle::Siege` `NeutralSpecial` with grounded feet `>= -0.12`.

- [ ] **Step 2: Run targeted tests to verify RED failure**

Run: `cmake --build build --config Debug --target edgecase_rules_and_di_tests --parallel`
Expected: FAIL to compile (`CharacterId::Quake`, `AnimStyle::Siege`, `SpecialBehavior`, `ActionState::SpecialCharge` not defined yet).

- [ ] **Step 3: Implement `sim/moves.hpp`, `sim/character.hpp`, `sim/state.hpp`, `sim/rules.hpp`, and `sim/anim.hpp`**

Implement all spec §1, §2, §3.1, and §3.7 definitions cleanly:
- Keep `sizeof(MoveDef) == 120`, `sizeof(FighterState) == 72`, `sizeof(ProjectileState) == 24`, `sizeof(GameState) == 840`, `static_assert(kCharacterCount <= 16u)`, `static_assert(sizeof(SimRules) <= 64u * 1024u)`, and `has_unique_object_representations_v` on all POD state structs.
- Author `make_quake_character_def()` with full Siege attributes/rest_offsets/hurtboxes/moves, update `Titan` (`ChargePunch`), `Zephyr` (`InhaleCopy`), `Blitz` (`Reflector`), and expand `kCharacterDefs` to 12 entries (`Custom1..Custom6`).
- Add `AnimStyle::Siege` and `ActionState::SpecialCharge` clips in `sim/anim.hpp` (feet planted `>= 0` in `SpecialCharge` and `>= -0.12` in `Siege` `NeutralSpecial`), and update `sample_fighter_pose` to dispatch via `effective_move_character` and map behavior-specific styles when no `AnimBank` override exists.

- [ ] **Step 4: Build & run `sim` unit tests to verify GREEN**

Run: `cmake --build build --config Debug --target edgecase_foundation_tests edgecase_rules_and_di_tests --parallel; .\build\Debug\edgecase_foundation_tests.exe; .\build\Debug\edgecase_rules_and_di_tests.exe`
Expected: Both executables build with 0 warnings and report 100% PASS.

- [ ] **Step 5: Commit Task 1**

```powershell
git add sim/character.hpp sim/moves.hpp sim/state.hpp sim/rules.hpp sim/anim.hpp tests/test_rules_and_di.cpp
git commit -m "feat(sim): expand roster to 12 slots, add Quake/Siege, POD special state, and SpecialBehavior helpers"
```

---

### Task 2: Signature Special Physics & Combat State Machines (`sim/physics.cpp`, `sim/combat.cpp`)

**Files:**
- Modify: `sim/physics.cpp`
- Modify: `sim/combat.cpp`
- Test: `tests/test_combat_and_physics.cpp`

**Interfaces:**
- Consumes: Task 1 types, `special_flags` / `proj.flags` helpers, `effective_move_character`, `resolve_projectile_hitbox`, `scale_charge_punch_hitbox`.
- Produces: Complete deterministic simulation of `ChargePunch`, `SeismicWave`, `InhaleCopy`, and `Reflector` inside `step_physics_pre_combat`, `step_combat`, and `step_blast_zones`.

- [ ] **Step 1: Write failing tests in `tests/test_combat_and_physics.cpp`**

Add targeted unit tests covering every spec §3 behavior and Review Focus edge case:
1. `ChargePunchWindupBankCancelAndScaledRelease`: Titan charges `0..100`, banks via Shield / Roll / Jump / AirDodge cancels preserving `special_charge`, auto-banks at 100, manual release on frame 100 unleashes instead of banking, full-charge punch deals `2x` damage (`24%`) and higher KB than 0%-charge (`12%`).
2. `ChargePunchHeavyArmorAndBreak`: Titan at `release_charge == 100` tanks a light Jab during armor window (takes `50%` damage, sets `kSpecialFlagArmorHit`, stays in `Attack`), breaks armor on `>= 150 KB` hit, and is still grabbed by `Grab`. KO clears `special_charge`/`release_charge`/`special_flags`.
3. `SeismicWaveSlopesLowPlatformWallAndLedge`: Quake's `SeismicWave` climbs and descends sloped multi-solid decks on `StarshipCruiser`, does **not** teleport upward onto a pass-through platform `0.70u` above the floor (`SeismicWaveDoesNotTeleportOntoLowPlatform`), expires on a tall vertical cliff wall, and drops under gravity off a ledge.
4. `InhaleCopyPullSwallowAndCopiedSpecials`: Zephyr pulls a nearby fighter symmetrically (and ungrounds if pulled offstage), swallows opponent to copy `Titan` (`ChargePunch`) and `Quake` (`SeismicWave`) and executes both cleanly; inhaling another Zephyr does not loop `copied_character`.
5. `InhaleSwallowDoesNotMorphMidRecovery`: Zephyr swallowing `Striker` stays in Zephyr's 8-frame swallow recovery without triggering Striker's active Power Punch hitbox on frame `31` (`kSpecialFlagUsingCopy == 0` during inhale recovery).
6. `InhaleSwallowsProjectileAtFullPoolAndSpitsStar`: With all `16` projectile slots occupied, Zephyr inhales an incoming enemy projectile, heals `4%` damage, reuses slot `p` in place to spawn a `SpitStar` that does not self-hit or trigger frame-0 reflection, and launches forward.
7. `InhaleCopyDiscardAndHeavyHitLoss`: Shield + Down + Special discards copy without being shadowed by `SpotDodge`; taking `KB >= 85` knocks copy loose (`copied_character == -1`, `kSpecialFlagCopyBurst` set); final-stock KO and respawn both clear `copied_character`.
8. `ReflectorDeflectPingPongJumpCancelAndStall`: Blitz DownB reflects Quake's `SeismicWave` and Zephyr's `SpitStar` (`owner`/`facing` flip, `vel.x` scales `-1.35x` clamped `<= 1.80`, `kProjFlagReflected` set, `source_char_nibble` preserved, `1.25x` dmg / `1.20x` KB on hit); two Blitzes ping-pong safely without overflow; Jump cancels reflector on frames `4..18`; airborne reflector clamps `vel.y >= -0.05` on frames `1..6`.
9. `SpecialBurstFlagsClearDuringHitlag`: After Reflector triggers `kSpecialFlagReflectBurst` + 4f hitlag, advancing 1 tick clears `kSpecialFlagReflectBurst` while `hitlag_frames` is still `> 0`.

- [ ] **Step 2: Run targeted tests to verify RED failure**

Run: `cmake --build build --config Debug --target edgecase_combat_and_physics_tests --parallel; .\build\Debug\edgecase_combat_and_physics_tests.exe`
Expected: New tests FAIL.

- [ ] **Step 3: Implement special state machines in `sim/physics.cpp` and `sim/combat.cpp`**

Follow Spec §3.2–§3.6 verbatim:
- Clear 1-tick burst flags (`kSpecialFlagCopyBurst | kSpecialFlagReflectBurst | kSpecialFlagArmorHit`) at top of `step_physics_pre_combat` loop before the `hitlag_frames > 0` early-`continue`.
- Update `set_state`, `start_special_move`, `on_land_surface`, `ActionState::Landing`, `ActionState::Shield` (manual discard before `SpotDodge`), `ActionState::SpecialCharge`, `ActionState::Attack` (`effective_move_character`, `ChargePunch` armor window, `Reflector` active window + jump-cancel + post-gravity aerial reflector-stall), symmetric `InhaleCopy` fighter & post-`step_projectiles` projectile pull, `SeismicWave` closest-surface terrain hugging, and both `step_blast_zones` KO branches.
- Implement `step_combat` exact 9-step ordering (`Poses -> Throws -> Reflector -> InhaleCopy -> Melee/Grab -> Projectile hits -> Consume -> Hazards -> Apply PendingHit`), `scale_charge_punch_hitbox`, `resolve_projectile_hitbox`, heavy armor `50%` tanking / `>= 150 KB` break, heavy-hit `>= 85 KB` copy loss, and direct-write flag cleanup on `GrabHold`/`Grabbed`/`ShieldBreak`/`Hitlag`/`Hitstun`.

- [ ] **Step 4: Run `sim` tests to verify GREEN**

Run: `cmake --build build --config Debug --target edgecase_foundation_tests edgecase_rules_and_di_tests edgecase_combat_and_physics_tests --parallel; .\build\Debug\edgecase_foundation_tests.exe; .\build\Debug\edgecase_rules_and_di_tests.exe; .\build\Debug\edgecase_combat_and_physics_tests.exe`
Expected: 100% PASS with 0 warnings.

- [ ] **Step 5: Commit Task 2**

```powershell
git add sim/physics.cpp sim/combat.cpp tests/test_combat_and_physics.cpp
git commit -m "feat(sim): implement ChargePunch, SeismicWave, InhaleCopy, and Reflector mechanics"
```

---

### Task 3: Online Protocol v4 & Backward-Compatible 12-Slot AccountStore (`net/`)

**Files:**
- Modify: `net/protocol.hpp:14-20`
- Modify: `net/account_store.cpp:620-650`
- Test: `tests/test_online.cpp`
- Test: `tests/test_rollback.cpp`

**Interfaces:**
- Consumes: `sim::kCharacterCount == 12`, `sim::CharacterId::Quake`, `sim::CharacterId::Custom6`, `sizeof(GameState) == 840`.
- Produces: `net::kProtocolVersion == 4u` and backward-compatible 8→12-slot `AccountStore::load_accounts()`.

- [ ] **Step 1: Write failing tests in `tests/test_online.cpp`**

Update `EXPECT_EQ(kProtocolVersion, static_cast<uint8_t>(4u))` and add tests:
- `AccountStoreLoadsLegacy8SlotRowsInto12Slots`: write a valid `#EDGECASE_ACCOUNTS_V1` TSV file containing an 18-column (8-character) legacy account row, load via `AccountStore`, verify account loads with original `char_picks[0..7]` intact and `char_picks[8..11] == 0`, then record a match picking `Quake (5)` and `Custom6 (11)`, reload from disk, and verify all 12 pick counts persist.
- `OnlineLobbySupports12CharacterSlots`: select `CharacterId::Quake` (`5`) and `CharacterId::Custom6` (`11`) in an online room and verify room state preserves both slots cleanly without clamping to `7`.

- [ ] **Step 2: Run targeted `net` tests to verify RED failure**

Run: `cmake --build build --config Debug --target edgecase_online_tests edgecase_rollback_tests --parallel; .\build\Debug\edgecase_online_tests.exe`
Expected: FAIL (`kProtocolVersion` is still `3`, legacy 18-column row dropped by `cols.size() < 10u + sim::kCharacterCount`).

- [ ] **Step 3: Implement `net/protocol.hpp` and `net/account_store.cpp`**

- Bump `kProtocolVersion = 4u` in `net/protocol.hpp`.
- In `net/account_store.cpp:625`: relax `if (cols.size() < 18u) continue;`, parse `const std::size_t pick_cols = std::min<std::size_t>(sim::kCharacterCount, cols.size() - 10u);` and loop `c < pick_cols` (leaving `rec.char_picks[pick_cols..11]` zero-initialized).

- [ ] **Step 4: Run `net` tests to verify GREEN**

Run: `cmake --build build --config Debug --target edgecase_online_tests edgecase_rollback_tests --parallel; .\build\Debug\edgecase_online_tests.exe; .\build\Debug\edgecase_rollback_tests.exe`
Expected: 100% PASS with 0 warnings.

- [ ] **Step 5: Commit Task 3**

```powershell
git add net/protocol.hpp net/account_store.cpp tests/test_online.cpp
git commit -m "feat(net): bump protocol to v4 and support backward-compatible 12-slot AccountStore"
```

---

### Task 4: Content I/O, 3D Renderer, VFX, Synth SFX & SessionController Reset (`app/`)

**Files:**
- Modify: `app/content_io.cpp`
- Modify: `app/renderer.hpp`
- Modify: `app/renderer.cpp`
- Modify: `app/vfx.cpp`
- Modify: `app/audio.hpp`
- Modify: `app/audio.cpp`
- Modify: `app/session_controller.cpp`
- Test: `tests/test_app_helpers.cpp`
- Test: `tests/test_lab_logic.cpp`

**Interfaces:**
- Consumes: Task 1–2 `sim/` types, `SpecialBehavior`, `AnimStyle::Siege`, `ActionState::SpecialCharge`, `special_flags`, `proj_flags`, shared helpers.
- Produces:
  - `ContentMetadata::defaults()` with 12 names (`Vanguard..Quake`, `Custom 1..6`), `"Siege"` + `special_behavior` JSON serialization/deserialization.
  - `HeadAccessory::SiegeCrown`, `fighter_silhouette_for(AnimStyle::Siege)`, `projectile_visual_style_for(CharacterId::Quake, AnimStyle::Siege)`.
  - `SoundCue::ChargeReady`, `SoundCue::Reflect`, `SoundCue::CopyAcquire`, `SoundCue::SeismicSlam`.
  - Clean `SessionController::reset_dummy` clearing all 4 special fields.

- [ ] **Step 1: Write failing tests in `tests/test_app_helpers.cpp` and `tests/test_lab_logic.cpp`**

Update custom auto-load slot expectations (`tests/test_app_helpers.cpp:768-770`: `Custom1 = 6`, `Custom2 = 7`), expand silhouette & projectile visual tests for `Siege`/`Quake`/`Custom4..6`, and add tests:
- `ContentIo12CharacterNamesAndSpecialBehaviorJsonRoundTrip`: verifies 12 default names, round-trips `AnimStyle::Siege` and all 5 `SpecialBehavior` enum values on moves, and confirms older character JSON missing `"special_behavior"` defaults safely to `SpecialBehavior::Standard`.
- `RendererSiegeSilhouetteAndCopiedHeadgearHelper`: verifies `fighter_silhouette_for(AnimStyle::Siege).accessory == HeadAccessory::SiegeCrown`, `projectile_visual_style_for(CharacterId::Quake, AnimStyle::Balanced) == ProjectileVisualStyle::SeismicCore`, and `is_two_foot_planted_state(ActionState::SpecialCharge) == true`.
- `VfxAndAudioRespondToSignatureSpecialEvents`: feeds `prev -> curr` transitions for `ChargeReady` (`99 -> 100`), `kSpecialFlagReflectBurst`, `kSpecialFlagCopyBurst`, `kSpecialFlagArmorHit`, and newly spawned `kProjFlagSeismicWave`, asserting both `VfxSystem` particles/rings and `FeelAudio::last_triggered_count()` increase cleanly and produce non-zero stereo audio samples.
- `ResetDummyClearsSpecialState` (in `tests/test_lab_logic.cpp`): verifies `SessionController::reset_dummy` zeroes `special_charge`, `release_charge`, `special_flags`, and resets `copied_character = -1`.

- [ ] **Step 2: Run targeted `app` helper tests to verify RED failure**

Run: `cmake --build build --config Debug --target edgecase_app_helpers_tests edgecase_lab_logic_tests --parallel`
Expected: FAIL (`HeadAccessory::SiegeCrown`, new `SoundCue`s, 12-name array initializer mismatch).

- [ ] **Step 3: Implement `content_io.cpp`, `renderer.hpp/.cpp`, `vfx.cpp`, `audio.hpp/.cpp`, and `session_controller.cpp`**

Follow Spec §5.1–§5.3 cleanly:
- `app/content_io.cpp`: 12 default character names, `"Siege"` in `anim_style_name` and `parse_anim_style` (loop through `AnimStyle::Siege`), `special_behavior_name` / `parse_special_behavior` serialized/deserialized per move (default `Standard`), update stale `[0..7]`/`[5..7]` comments.
- `app/renderer.hpp/.cpp`: add `HeadAccessory::SiegeCrown`, `AnimStyle::Siege` silhouette & `Quake`/`Siege` `projectile_visual_style_for`, add `ActionState::SpecialCharge` to `is_two_foot_planted_state`, draw Zephyr's copied headgear *outside* `if (sil.round_core) ... else ...` (anchored to `chest_bt` top on `round_core`, `head_bt` otherwise), draw ChargePunch hand aura/full-charge ring, Reflector octahedron shell, Inhale wind rings, `SeismicWave`/`SpitStar`/`Reflected` projectile visuals via `proj_source_char`, and update debug hitboxes (`effective_move_character`, `scale_charge_punch_hitbox`, `resolve_projectile_hitbox`).
- `app/vfx.cpp`: use `effective_move_character` for limb trails; add ChargePunch sparks/full-charge ring/high-charge attacker hit burst/armor clang sparks, Reflector burst ring, Inhale wind streaks & copy star ring, and SeismicWave floor dust.
- `app/audio.hpp/.cpp`: add `SoundCue::ChargeReady`, `Reflect`, `CopyAcquire`, `SeismicSlam` with distinct procedural synth voices; trigger them (plus metallic hit cue on `kSpecialFlagArmorHit` and `SeismicSlam` instead of generic `Projectile` for `proj_is_seismic`) in `FeelAudio::on_state_step`.
- `app/session_controller.cpp`: reset all 4 special fields in `reset_dummy` and replace `SimRules::defaults()` temporary at line 603 with `sim::default_rules()`.

- [ ] **Step 4: Run `app` helper & lab tests to verify GREEN**

Run: `cmake --build build --config Debug --target edgecase_app_helpers_tests edgecase_lab_logic_tests --parallel; .\build\Debug\edgecase_app_helpers_tests.exe; .\build\Debug\edgecase_lab_logic_tests.exe`
Expected: 100% PASS with 0 warnings.

- [ ] **Step 5: Commit Task 4**

```powershell
git add app/content_io.cpp app/renderer.hpp app/renderer.cpp app/vfx.cpp app/audio.hpp app/audio.cpp app/session_controller.cpp tests/test_app_helpers.cpp tests/test_lab_logic.cpp
git commit -m "feat(app): add Quake/Siege visuals, copied headgear, special VFX/SFX, and 12-slot JSON I/O"
```

---

### Task 5: HUD Gauges/Badges, Local Setup Special Hints, Studio 12-Slot Editor & Stack Hygiene (`app/`)

**Files:**
- Modify: `app/debug_ui.hpp` / `app/debug_ui.cpp`
- Modify: `app/anim_editor_ui.cpp`
- Modify: `app/game_ui.cpp`
- Modify: `app/main.cpp`
- Test: `tests/test_app_helpers.cpp`

**Interfaces:**
- Consumes: Task 1–4 `sim/` & `app/` APIs.
- Produces:
  - Pure testable UI helper(s) for signature-special hint formatting (`fighter_special_summary(const sim::CharacterDef&)`) and valid custom-slot copy range (`kFirstCustomCharacterSlot .. kCharacterCount - 1`).
  - HUD Charge Gauge (stacked above Shield Gauge) + `COPY: <Name>` badge + `action_state_name(SpecialCharge)` + Live Telemetry fields.
  - Studio `C1..C6` copy buttons (`debug_ui.cpp` & `anim_editor_ui.cpp`), `Siege` AnimStyle combo, `Special Behavior` combo in Moves Tab, and heap-allocated `std::make_unique<sim::SimRules>` across all 6 stack sites (`debug_ui.cpp` x4, `anim_editor_ui.cpp`, `main.cpp`).

- [ ] **Step 1: Write failing tests in `tests/test_app_helpers.cpp`**

Add tests:
- `CustomSlotCopyRangeNeverOverwritesQuake`: verifies `static_cast<int>(CharacterId::Custom1) == 6`, `Quake == 5 < Custom1`, and all 6 custom slots `6..11` are valid copy targets while built-in slots `0..5` are never targeted by copy-to-custom actions.
- `FighterSpecialSummaryDescribesAllSignatureSpecials`: verifies `fighter_special_summary(rules.character(cid))` returns accurate non-empty data-driven callouts for `Titan` (ChargePunch), `Quake` (SeismicWave), `Zephyr` (InhaleCopy), `Blitz` (Reflector), `Striker` (Melee Power Punch), and `Vanguard` (Standard projectile), and dynamically updates when a Custom fighter equips `SeismicWave` or `ChargePunch`.

- [ ] **Step 2: Run targeted test to verify RED failure**

Run: `cmake --build build --config Debug --target edgecase_app_helpers_tests --parallel`
Expected: FAIL (`fighter_special_summary` not defined).

- [ ] **Step 3: Implement `debug_ui.hpp/.cpp`, `anim_editor_ui.cpp`, `game_ui.cpp`, and `main.cpp`**

- Add `action_state_name(ActionState::SpecialCharge)` -> `"SpecialCharge"`, HUD Charge Gauge stacked above Shield Gauge (`card_h - 15 .. card_h - 11`), `COPY: <Name>` header pill badge, and Live Telemetry `SpecialCharge` / `special_charge` / `copied_character` display in `app/debug_ui.cpp`.
- Replace hardcoded `5..7` copy buttons in `app/debug_ui.cpp:1526-1542` and `app/anim_editor_ui.cpp:225,242,797-810` with `Custom1..Custom6` (`6..11`, 2 rows of 3 `C1..C6`).
- Add `"Siege"` to AnimStyle combo and `Special Behavior` combo (`Standard`, `ChargePunch`, `SeismicWave`, `InhaleCopy`, `Reflector`) in Studio Moves Tab.
- Add `fighter_special_summary()` and display it cleanly under each player's Fighter combo in `app/game_ui.cpp` Local Match Setup.
- Convert all 6 stack `SimRules` copies (`app/debug_ui.cpp` lines 1266, 1479, 1707, 2089; `app/anim_editor_ui.cpp:228`; `app/main.cpp:226`) to `std::make_unique<sim::SimRules>` and replace `SimRules::defaults()` reset temporaries (`debug_ui.cpp:1300,1516,2185`) with `sim::default_rules()`.

- [ ] **Step 4: Build & run full test suite + 4-config Release gate + GPU smoke + brand check**

Run:
1. Debug build + CTest (`ctest --test-dir build -C Debug --output-on-failure`).
2. Whole-branch review (fresh `pro` subagent) + ONE TDD fix pass for any Critical/Important findings.
3. Full 4-config Release gate (`Release STUDIO=ON` CTest + GPU smoke, `Release STUDIO=OFF` bit-identical GPU smoke, `Release APP=OFF` CTest, 0 compiler warnings, `APP_BRAND_CLEAN_ZERO_HITS`).

- [ ] **Step 5: Commit Task 5**

```powershell
git add app/debug_ui.hpp app/debug_ui.cpp app/anim_editor_ui.cpp app/game_ui.cpp app/main.cpp tests/test_app_helpers.cpp
git commit -m "feat(app): add HUD charge/copy indicators, Local Setup hints, 12-slot Studio editor, and SimRules heap safety"
```

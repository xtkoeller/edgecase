# Edgecase Milestone 2.2b (3D Bone Keyframe & Motion Curve Animation Editor + Studio/Client Separation) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Build a deterministic fixed-point Cubic Bezier motion-curve animation bank (`sim::AnimBank`), single-file JSON animation persistence with explicit built-in slot overrides and full custom-slot cloning, direct 3D viewport bone ray-picking and pivot rotation/pelvis gizmos with onion skinning, an After Effects-style bottom timeline and Bezier curve editor, and a clean CMake `EDGECASE_BUILD_STUDIO` separation between dev studio builds and player-shipping builds.

**Architecture:** Extract animation data types (`EaseCurve`, `BoneKey`, `AnimKeyframe`, `AnimClip`, `EditableAnimState`, `AnimBank`, `sanitize_anim_clip`, and 12-step fixed-point bisection `eval_ease_curve`) into an acyclic `sim/anim_bank.hpp` header included by both `sim/rules.hpp` and `sim/anim.hpp`. Link `const AnimBank* anim_bank{nullptr}` onto `SimRules` (owned via `std::unique_ptr<sim::AnimBank>` in `SessionController`, keeping `SimRules <= 48 KB` and `GameState == 812` bytes), embed custom `"animations"` inside `data/characters/<slug>.json`, place pure 3D ray/gizmo/undo math in `app/anim_gizmo.hpp/.cpp` (`edgecase_app_core`) for full CTest coverage, and gate all Studio/Lab editor UI (including `app/anim_editor_ui.hpp/.cpp`) cleanly behind `EDGECASE_BUILD_STUDIO`.

**Tech Stack:** C++20, CMake 3.20+, SDL3 (`release-3.2.30`), Dear ImGui (`v1.91.9b`), `nlohmann/json` (`v3.12.0`), OpenGL 3.3 Core, CTest.

**Spec:** [2026-12-21-milestone-2-2b-anim-editor-design.md](file:///d:/EDGECASE/docs/superpowers/specs/2026-12-21-milestone-2-2b-anim-editor-design.md)

## Global Constraints

- `sim/` MUST contain zero `float`, `double`, `<cmath>`, SDL, OpenGL, ImGui, JSON, OS headers, or heap allocations (`HYGIENE_CLEAN`).
- `edgecase_sim` and `edgecase_net` MUST NOT link or include `nlohmann_json`.
- `static_assert(sizeof(FighterState) == 68)`, `static_assert(sizeof(GameState) == 812)`, `std::has_unique_object_representations_v<GameState>`, and `static_assert(sizeof(SimRules) <= 48 * 1024)`.
- Both `-DEDGECASE_BUILD_STUDIO=ON` and `-DEDGECASE_BUILD_STUDIO=OFF` MUST compile with 0 warnings at `/W4 /permissive- /utf-8` (MSVC) and `-Wall -Wextra -Wpedantic` (GCC/Clang), using portable C++20 / SDL3 / OpenGL 3.3 Core across Windows and Linux.
- `--smoke-test-frames` MUST NOT read user files from `data/` and MUST remain bit-exact across Debug, Release, and Studio ON/OFF builds.

## Review Focus

1. **Deterministic Bezier solver edge cases & canonical `AnimBank` checksums:** `eval_ease_curve` must hit exact `0` at `t=0` and `1` at `t=1`, stay finite and deterministic for Anticipation (`p1y < 0`) and Overshoot (`p2y > 1000`), and `checksum_rules()` must hash identically for `anim_bank == nullptr` vs. an empty `AnimBank` while canonicalizing unsorted/duplicate keys via `sanitize_anim_clip` (pinned in Task 1).
2. **Real combat hitbox/hurtbox synchronization:** Editing a character's move clip in `AnimBank` (e.g., pulling `ShoulderR` backward vs. extending forward) must directly change whether `sim::step_combat` lands a hit, and 6-player rollback simulation must stay 0-desync with active animation overrides (pinned in Task 1).
3. **JSON backward compatibility, built-in overrides & hostile animation input:** Milestone 2.2a character JSON files without `"animations"` must still load cleanly; saved files with explicit `preferred_slot` (`0..7`) must override built-ins on startup while unslotted (`-1`) files spill only into custom slots (`5..7` / `4..7`); hostile animation JSON (unsorted frames, extreme ease handles, invalid bones, >8 keyframes) must sanitize safely and valid clips must round-trip bit-exact (`checksum_rules` equal) (pinned in Task 2).
4. **3D raycast picking, grazing-angle gizmo drag stability & undo/redo integrity:** `SmashCamera` screen-to-ray round-trip must pass through world targets; `compute_gizmo_rotation_delta_deg` must never spike or emit NaN when viewing a rotation ring edge-on (`dot(ray, axis) == 0`); `mirror_pose_lr` must preserve XY-plane pitch (`rz`) while flipping roll/yaw (`rx`/`ry`) and `offset.z`; `AnimUndoStack` must stay bounded at 32 entries (pinned in Task 3 & Task 4).
5. **Isolated preview safety, full clone parity & clean `EDGECASE_BUILD_STUDIO=OFF` build:** Entering/playing/scrubbing/exiting Animation Studio must never mutate live `state()`, `history_count()`, or rollback `peers_`; cloning a fighter to `Custom 1–3` must copy both `CharacterDef` and `CharacterAnimOverrides`; configuring and building with `-DEDGECASE_BUILD_STUDIO=OFF` must succeed with 0 warnings, passing tests, and working startup `data/` playback (pinned in Task 3 & Task 6).

---

### Task 1: Deterministic Fixed-Point Bezier Easing, 8-Keyframe `AnimClip`, `AnimBank` & `SimRules` Integration (`sim/anim_bank`, `sim/anim`, `sim/rules`)

**Files:**
- Create: `sim/anim_bank.hpp`
- Modify: `sim/rules.hpp`, `sim/anim.hpp`
- Test: `tests/test_rules_and_di.cpp`

**Interfaces:**
- Consumes: `sim/fixed.hpp`, `sim/skeleton.hpp`, `sim/state.hpp`, `sim/moves.hpp`, `sim/character.hpp`
- Produces:
  - `sim/anim_bank.hpp`:
    - `inline constexpr std::size_t kMaxKeysPerKeyframe = 19;`
    - `inline constexpr std::size_t kMaxKeyframesPerClip = 8;`
    - `struct EaseCurve { int16_t p1x{333}; int16_t p1y{333}; int16_t p2x{667}; int16_t p2y{667}; }` + `constexpr` presets `linear()`, `ease_out()`, `ease_in()`, `ease_in_out()`, `anticipate()`, `overshoot()`
    - `constexpr Fixed32 eval_ease_curve(Fixed32 t, EaseCurve c) noexcept`
    - `struct BoneKey`, `struct AnimKeyframe` (with `EaseCurve ease_out{}`), `struct AnimClip`
    - `enum class EditableAnimState : uint8_t` (14 core states: `Idle, Walk, Run, Jumpsquat, Jump, Fall, Landing, Crouch, Shield, Roll, SpotDodge, AirDodge, Hitstun, LedgeHang, Count = 14`), `action_state_to_editable(ActionState) noexcept -> int`, `editable_to_action_state(EditableAnimState) noexcept -> ActionState`
    - `struct AnimClipSlot { uint8_t has_override{0}; AnimClip clip{}; }`
    - `struct CharacterAnimOverrides { std::array<AnimClipSlot, kMoveCount> moves{}; std::array<AnimClipSlot, kEditableAnimStateCount> states{}; }`
    - `struct AnimBank { std::array<CharacterAnimOverrides, kCharacterCount> characters{}; }`
    - `constexpr void sanitize_anim_clip(AnimClip& clip) noexcept`
  - `sim/rules.hpp`: `SimRules::anim_bank` (`const AnimBank* anim_bank{nullptr}`), updated `checksum_rules(const SimRules&)` hashing active `AnimBank` overrides with exact `nullptr == empty AnimBank` parity.
  - `sim/anim.hpp`: `constexpr AnimClip get_builtin_clip(AnimStyle, ActionState, MoveId) noexcept`, `constexpr AnimClip resolve_fighter_clip(CharacterId, ActionState, MoveId, const SimRules&) noexcept`, `eval_clip` applying `k0.ease_out`, updated `sample_fighter_pose(const FighterState&, const SimRules&)`.

- [ ] **Step 1: Write failing tests in `tests/test_rules_and_di.cpp`**

Add `test_anim_bank_bezier_easing_sanitization_and_hitbox_sync` *(Review Focus #1 & #2)*:
1. Verify `eval_ease_curve` endpoints (`t=0 -> 0`, `t=1 -> 1`), `Linear(0.5) == 0.5`, `EaseOut(0.3) > 0.55`, `EaseIn(0.3) < 0.15`, `Anticipate(0.25) < 0`, and `Overshoot(0.75) > 1`.
2. Verify `sizeof(SimRules) <= 48u * 1024u`, `sizeof(GameState) == 812`, `sizeof(FighterState) == 68`.
3. Heap-allocate `std::unique_ptr<AnimBank> empty_bank = std::make_unique<AnimBank>()` and verify `checksum_rules(r_null) == checksum_rules(r_empty)`.
4. Verify `sanitize_anim_clip` sorts out-of-order keyframes, deduplicates duplicate bones, clamps extreme `frame`/`offset`/`ease_out`, and zeroes unused trailing entries so dirty-vs-clean clips produce equal `checksum_rules()`.
5. Real combat hitbox sync *(Review Focus #2)*: place P0 at `x = 0` facing `+1` and P1 at `x = +0.85`; override P0's `Jab` in `AnimBank` with `ShoulderR rz = +160°` (arm pulled backward away from P1) → step 10 frames → verify P1 takes `0` damage; override P0's `Jab` with `ShoulderR rz = +90°` (arm extended forward into P1) → step 10 frames → verify P1 takes damage!
6. Verify deterministic twin-simulation parity (identical final checksums) with active `AnimBank` overrides on both Move and `Run` state clips.

- [ ] **Step 2: Build `edgecase_rules_and_di_tests` to verify RED**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_rules_and_di_tests`
Expected: FAIL (missing `sim/anim_bank.hpp`, `EaseCurve`, `AnimBank`, etc.).

- [ ] **Step 3: Create `sim/anim_bank.hpp` and update `sim/rules.hpp` & `sim/anim.hpp`**

- Implement `sim/anim_bank.hpp` with 12-iteration `int64_t` integer bisection in `eval_ease_curve`, 8-keyframe `AnimClip`, `EditableAnimState`, `AnimBank`, and canonical `sanitize_anim_clip`.
- Include `sim/anim_bank.hpp` in `sim/rules.hpp`; add `const AnimBank* anim_bank{nullptr};` to `SimRules`; hash active `has_override != 0` clips in `checksum_rules`.
- Update `sim/anim.hpp` to include `sim/anim_bank.hpp` (removing duplicate `BoneKey`/`AnimKeyframe`/`AnimClip` definitions), apply `eval_ease_curve(t, k0.ease_out)` in `eval_clip`, expose `get_builtin_clip` & `resolve_fighter_clip`, and resolve overrides inside `sample_fighter_pose`.

- [ ] **Step 4: Build & run Debug non-soak tests + `sim/` hygiene scan**

Run:
`cmake --build d:\EDGECASE\build --config Debug -- /m; if ($LASTEXITCODE -eq 0) { ctest --test-dir d:\EDGECASE\build -C Debug -E rollback_tests --output-on-failure }`
`Select-String -Path d:\EDGECASE\sim\* -Pattern '\b(float|double|cmath|math\.h|windows\.h|SDL|imgui|GL|json|iostream|random|vector|unordered_map|chrono)\b'`
Expected: PASS, 0 warnings, `HYGIENE_CLEAN`.

- [ ] **Step 5: Commit**

```powershell
git add sim/anim_bank.hpp sim/rules.hpp sim/anim.hpp tests/test_rules_and_di.cpp
git commit -m "feat(sim): add deterministic AnimBank, 8-keyframe clips, and fixed-point Cubic Bezier motion curves"
```

---

### Task 2: Character JSON Animation Persistence, Built-In Slot Overrides & C++ Export (`app/content_io`)

**Files:**
- Modify: `app/content_io.hpp`, `app/content_io.cpp`
- Test: `tests/test_app_helpers.cpp`

**Interfaces:**
- Consumes: Task 1's `sim/anim_bank.hpp` (`EaseCurve`, `AnimClip`, `EditableAnimState`, `CharacterAnimOverrides`, `AnimBank`, `sanitize_anim_clip`), `sim::checksum_rules`
- Produces:
  - `const char* editable_anim_state_name(sim::EditableAnimState state) noexcept`
  - Extended backward-compatible signatures:
    - `serialize_character_json(name, ch, preferred_slot = -1, const sim::CharacterAnimOverrides* anims = nullptr)`
    - `deserialize_character_json(json_text, out_name, out_ch, out_preferred_slot, sim::CharacterAnimOverrides* out_anims = nullptr)`
    - `save_character_file(dir, name, ch, preferred_slot = -1, out_path = nullptr, const sim::CharacterAnimOverrides* anims = nullptr)`
    - `load_character_file(path, out_name, out_ch, out_preferred_slot, sim::CharacterAnimOverrides* out_anims = nullptr)`
    - `autoload_custom_content(data_root, rules, meta, sim::AnimBank* anim_bank = nullptr)` (Pass 1 honors explicit `preferred_slot` in `[0..count-1]`; Pass 2 spills unslotted `-1` / colliding files into custom slots `5..7` / `4..7` only)
  - `std::string format_anim_clip_cpp(const std::string& label, const sim::AnimClip& clip)`

- [ ] **Step 1: Update autoload test & add failing animation JSON tests in `tests/test_app_helpers.cpp`**

1. Update `test_content_io_stage_and_character_json_roundtrip_sanitization_and_autoload` so explicit `preferred_slot = 0` overrides slot `0` (per creator decision), while `preferred_slot = -1` spills into custom slot `4` / `5` leaving unrequested built-ins untouched.
2. Add `test_content_io_character_animations_bezier_roundtrip_and_cpp_export` *(Review Focus #3)*:
   - Build a `CharacterAnimOverrides` with a 5-keyframe `ForwardSmash` (using `EaseCurve::anticipate()` and `EaseCurve::overshoot()`) and a looping `Run` clip.
   - Serialize → Deserialize into a fresh `CharacterDef` + `CharacterAnimOverrides`; verify **exact `checksum_rules()` equality** against the original!
   - Deserialize a Milestone 2.2a character JSON without `"animations"` → returns `true` with all `has_override == 0`.
   - Deserialize hostile `"animations"` JSON (unsorted frames, `ease: [9999, -9999, -5, 5000]`, unknown bone names, 15 keyframes) → returns `true` with sanitized monotonic keyframes and valid clamped curves.
   - Verify `autoload_custom_content` populates `AnimBank` overrides for both explicit built-in slot `0` and custom slot `5`.
   - Verify `format_anim_clip_cpp("ForwardSmash", clip)` contains `"AnimKeyframe"`, `"bk("`, and `"EaseCurve"`.

- [ ] **Step 2: Build `edgecase_app_helpers_tests` to verify RED**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_app_helpers_tests`
Expected: FAIL (missing `editable_anim_state_name`, `format_anim_clip_cpp`, and optional `anims` parameters).

- [ ] **Step 3: Implement animation JSON serialization, updated autoload & C++ export in `app/content_io.hpp/.cpp`**

- Add `editable_anim_state_name` + parser.
- Serialize `"animations": { "moves": {...}, "states": {...} }` when `anims != nullptr` and any slot has `has_override != 0u`, writing 6-decimal `offset`, 4-decimal `rot`, and `[p1x, p1y, p2x, p2y]` `ease`.
- Parse `"animations"` when `out_anims != nullptr`, zero-initializing `*out_anims` first and sanitizing every parsed clip with `sim::sanitize_anim_clip`.
- Update `autoload_custom_content` Pass 1 to accept explicit `preferred_slot` in `[0..count-1]` (copying `CharacterAnimOverrides` into `anim_bank->characters[slot]` when `anim_bank != nullptr`) and Pass 2 to fill free custom slots `[kFirstCustom..count-1]`.
- Implement `format_anim_clip_cpp`.

- [ ] **Step 4: Build & run `app_helpers_tests`**

Run:
`cmake --build d:\EDGECASE\build --config Debug --target edgecase_app_helpers_tests -- /m; if ($LASTEXITCODE -eq 0) { ctest --test-dir d:\EDGECASE\build -C Debug -R app_helpers_tests --output-on-failure }`
Expected: PASS, 0 warnings.

- [ ] **Step 5: Commit**

```powershell
git add app/content_io.hpp app/content_io.cpp tests/test_app_helpers.cpp
git commit -m "feat(app): persist character animations and Bezier curves in JSON with built-in slot overrides and C++ export"
```

---

### Task 3: `SessionController` `AnimBank` Ownership, Full Cloning, Move/State Preview & `SmashCamera` Orbit/Ray Math (`app/session_controller`, `app/camera`)

**Files:**
- Modify: `app/session_controller.hpp`, `app/session_controller.cpp`, `app/camera.hpp`, `app/camera.cpp`
- Test: `tests/test_lab_logic.cpp`, `tests/test_app_helpers.cpp`

**Interfaces:**
- Consumes: Task 1's `sim::AnimBank`, `sim::EditableAnimState`, `sim::sanitize_anim_clip`
- Produces:
  - `SessionController`:
    - Owns `std::unique_ptr<sim::AnimBank> anim_bank_` and keeps `rules_.anim_bank == anim_bank_.get()` invariant across `SessionController()`, `set_rules(...)`, and `set_anim_bank(...)`.
    - `const sim::AnimBank& anim_bank() const noexcept`
    - `void set_anim_bank(const sim::AnimBank& bank)`
    - `void set_character_move_anim(sim::CharacterId cid, sim::MoveId mid, const sim::AnimClip& clip)`
    - `void clear_character_move_anim(sim::CharacterId cid, sim::MoveId mid)`
    - `void set_character_state_anim(sim::CharacterId cid, sim::EditableAnimState st, const sim::AnimClip& clip)`
    - `void clear_character_state_anim(sim::CharacterId cid, sim::EditableAnimState st)`
    - `void clone_character_anims(sim::CharacterId src, sim::CharacterId dst)`
    - `void begin_anim_preview(sim::CharacterId ch, sim::ActionState st, sim::MoveId move, uint16_t frame, bool show_dummy = true) noexcept`
    - `void update_anim_preview(sim::CharacterId ch, sim::ActionState st, sim::MoveId move, uint16_t frame, bool show_dummy = true) noexcept`
  - `CameraConfig`: `bool orbit_mode{false}`, `Vec3f orbit_target{0.0f, 1.0f, 0.0f}`, `float orbit_yaw_rad{0.32f}`, `float orbit_pitch_rad{0.18f}`, `float orbit_distance{5.6f}`.
  - `SmashCamera`:
    - `void screen_point_to_ray(float mouse_x, float mouse_y, int vp_w, int vp_h, Vec3f& out_origin, Vec3f& out_dir) const noexcept`
    - `bool world_to_screen(Vec3f world_p, int vp_w, int vp_h, float& out_sx, float& out_sy) const noexcept`

- [ ] **Step 1: Write failing tests in `tests/test_lab_logic.cpp` and `tests/test_app_helpers.cpp`**

1. In `tests/test_lab_logic.cpp`, add `test_anim_bank_preview_isolation_cloning_and_rollback_sync` *(Review Focus #5)*:
   - Verify `ctrl.rules().anim_bank == &ctrl.anim_bank()` initially AND after calling `ctrl.set_rules(SimRules::defaults())`.
   - Set a custom `ForwardSmash` override on `Base`, call `clone_character_anims(Base, Custom1)` → verify `Custom1` has identical override (`has_override == 1` and equal keyframe count/frame).
   - Enable Rollback Stress, advance 10 frames, record `pre_chk`, `pre_hist`, `pre_rebuilds`. Call `begin_anim_preview(Custom1, ActionState::Run, MoveId::None, 8u, false)` → verify `preview_state().fighters[0].action_state == ActionState::Run`, `fighters[1].active == 0u`, and live `state()`/`history_count()`/`peer_rebuild_count()` are untouched!
   - Call `end_move_preview()`, apply `set_character_move_anim` during Rollback Stress, step 20 frames → verify `desync_count == 0u`.
2. In `tests/test_app_helpers.cpp`, add `test_smash_camera_orbit_and_ray_projection_roundtrip` *(Review Focus #4)*:
   - Configure `CameraConfig` with `orbit_mode = true`, `orbit_target = {0, 1, 0}`, `orbit_yaw_rad = 0.4f`, `orbit_pitch_rad = 0.25f`, `orbit_distance = 6.0f`; verify `eye()` distance from `orbit_target` equals `6.0f`.
   - Project 3D world point `{0.35f, 1.40f, 0.22f}` with `world_to_screen(1280, 720)` → feed into `screen_point_to_ray` → verify ray distance to `{0.35f, 1.40f, 0.22f}` is `< 0.005f`!
   - Verify `screen_point_to_ray` and `world_to_screen` handle `0x0` viewport cleanly with finite outputs.

- [ ] **Step 2: Build `edgecase_lab_tests` and `edgecase_app_helpers_tests` to verify RED**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_lab_tests edgecase_app_helpers_tests`
Expected: FAIL (missing `anim_bank()`, `begin_anim_preview`, `clone_character_anims`, `orbit_mode`, `screen_point_to_ray`).

- [ ] **Step 3: Implement `SessionController` `AnimBank` API and `SmashCamera` orbit/ray math**

- Update `app/session_controller.hpp/.cpp`: allocate `anim_bank_`, re-pin `rules_.anim_bank = anim_bank_.get()` in `set_rules`, implement override/clear/clone methods (sanitizing clips and rebuilding preview / rollback peers cleanly), and implement `begin_anim_preview` / `update_anim_preview` supporting both Moves and Core States + `show_dummy`.
- Update `app/camera.hpp/.cpp`: implement spherical `orbit_mode` in `SmashCamera::update` (pitch clamped `[-1.25f, 1.25f]`, distance clamped `[2.2f, 20.0f]`), `world_to_screen`, and analytical inverse view-projection `screen_point_to_ray` (using exact camera basis `right/up/forward` + `tan(fov_y/2)` for zero matrix-inversion drift!).

- [ ] **Step 4: Build & run `lab_tests` and `app_helpers_tests`**

Run:
`cmake --build d:\EDGECASE\build --config Debug --target edgecase_lab_tests edgecase_app_helpers_tests -- /m; if ($LASTEXITCODE -eq 0) { ctest --test-dir d:\EDGECASE\build -C Debug -R "lab_tests|app_helpers_tests" --output-on-failure }`
Expected: PASS, 0 warnings.

- [ ] **Step 5: Commit**

```powershell
git add app/session_controller.hpp app/session_controller.cpp app/camera.hpp app/camera.cpp tests/test_lab_logic.cpp tests/test_app_helpers.cpp
git commit -m "feat(app): add SessionController AnimBank ownership, clone/preview API, and SmashCamera orbit/ray math"
```

---

### Task 4: 3D Bone Ray-Picking, Pivot Gizmo Math, Keyframe Ops & 32-Step Undo/Redo (`app/anim_gizmo`)

**Files:**
- Create: `app/anim_gizmo.hpp`, `app/anim_gizmo.cpp`
- Modify: `CMakeLists.txt`
- Test: `tests/test_app_helpers.cpp`

**Interfaces:**
- Consumes: Task 1's `sim/anim_bank.hpp` & `sim/anim.hpp`; Task 3's `app/camera.hpp` (`Vec3f`)
- Produces:
  - `enum class GizmoAxis : uint8_t { None = 0, RotX = 1, RotY = 2, RotZ = 3, MoveX = 4, MoveY = 5 }`
  - `int pick_bone_from_ray(Vec3f ray_origin, Vec3f ray_dir, const sim::SkeletonWorldPose& pose) noexcept`
  - `GizmoAxis pick_gizmo_axis(Vec3f ray_origin, Vec3f ray_dir, const sim::SkeletonWorldPose& pose, sim::BoneId selected_bone, float ring_radius = 0.42f) noexcept`
  - `float compute_gizmo_rotation_delta_deg(GizmoAxis axis, Vec3f pivot, const sim::Mat3x3& parent_rot, Vec3f start_ray_o, Vec3f start_ray_d, Vec3f curr_ray_o, Vec3f curr_ray_d, float mouse_dx, float mouse_dy) noexcept`
  - `sim::Vec3 compute_gizmo_move_delta(GizmoAxis axis, Vec3f pivot, Vec3f start_ray_o, Vec3f start_ray_d, Vec3f curr_ray_o, Vec3f curr_ray_d) noexcept`
  - `int find_or_insert_keyframe_at(sim::AnimClip& clip, uint16_t frame) noexcept`
  - `void set_bone_in_keyframe(sim::AnimKeyframe& kf, sim::BoneId bone, sim::Vec3 offset, sim::Angle16 rx, sim::Angle16 ry, sim::Angle16 rz, bool mirror_lr) noexcept`
  - `sim::BoneKey get_bone_in_keyframe(const sim::AnimKeyframe& kf, sim::BoneId bone) noexcept`
  - `void mirror_pose_lr(sim::AnimKeyframe& kf) noexcept`
  - `int delete_keyframe(sim::AnimClip& clip, int kf_idx) noexcept`
  - `int retime_keyframe(sim::AnimClip& clip, int kf_idx, uint16_t new_frame) noexcept`
  - `void compute_onion_skin_poses(const sim::AnimClip& clip, uint16_t frame, const sim::FighterState& fighter, const sim::CharacterDef& def, bool& out_has_prev, sim::SkeletonWorldPose& out_prev, bool& out_has_next, sim::SkeletonWorldPose& out_next) noexcept`
  - `class AnimUndoStack` (`kMaxDepth = 32`, `push`, `can_undo`, `can_redo`, `undo`, `redo`, `clear`)

- [ ] **Step 1: Update `CMakeLists.txt` & write failing tests in `tests/test_app_helpers.cpp`**

- Add `app/anim_gizmo.cpp` to `edgecase_app_core` in `CMakeLists.txt`.
- Add `test_anim_gizmo_picking_drag_stability_mirror_and_undo_redo` *(Review Focus #4)*:
  1. Ray passing through `Head` bone world pos picks `BoneId::Head`; ray passing through `HandR` picks `BoneId::HandR`; ray far offstage returns `-1`.
  2. Ray hitting `RotZ` ring around `ElbowR` picks `GizmoAxis::RotZ`; ray hitting `MoveY` arrow picks `GizmoAxis::MoveY` when `Pelvis` is selected, and does NOT pick `MoveY` when `ElbowR` is selected.
  3. `compute_gizmo_rotation_delta_deg` returns ~`+90°` for a 90° ray sweep around `RotZ`, and stays finite & bounded (`|deg| <= 180°`) when the view ray is exactly edge-on (`dot(ray, axis) == 0`).
  4. `find_or_insert_keyframe_at` inserts a mid-span keyframe seeded with the interpolated pose; `mirror_pose_lr` swaps `ShoulderL <-> ShoulderR` flipping `rx`/`ry` and preserving `rz`; `retime_keyframe` re-sorts and returns the moved key's new index; `AnimUndoStack` undoes/redoes cleanly and caps depth at 32.

- [ ] **Step 2: Reconfigure CMake to verify RED**

Run: `cmake -S d:\EDGECASE -B d:\EDGECASE\build`
Expected: FAIL (missing `app/anim_gizmo.cpp`).

- [ ] **Step 3: Implement `app/anim_gizmo.hpp` and `app/anim_gizmo.cpp`**

- Implement ray-sphere / ray-capsule picking, 3D ring/arrow gizmo hit-testing in parent bone frame, plane-ray angular drag with edge-on (`|dot| < 0.22f`) screen-space fallback, keyframe ops (`find_or_insert_keyframe_at`, `set_bone_in_keyframe`, `mirror_pose_lr`, `delete_keyframe`, `retime_keyframe`), `compute_onion_skin_poses`, and `AnimUndoStack`.

- [ ] **Step 4: Build & run `app_helpers_tests`**

Run:
`cmake -S d:\EDGECASE -B d:\EDGECASE\build; if ($LASTEXITCODE -eq 0) { cmake --build d:\EDGECASE\build --config Debug --target edgecase_app_helpers_tests -- /m }; if ($LASTEXITCODE -eq 0) { ctest --test-dir d:\EDGECASE\build -C Debug -R app_helpers_tests --output-on-failure }`
Expected: PASS, 0 warnings.

- [ ] **Step 5: Commit**

```powershell
git add CMakeLists.txt app/anim_gizmo.hpp app/anim_gizmo.cpp tests/test_app_helpers.cpp
git commit -m "feat(app): add 3D bone ray-picking, pivot gizmo math, keyframe ops, and 32-step undo stack"
```

---

### Task 5: 3D Onion Skinning & Pivot Rotation/Translation Gizmo Rendering (`app/renderer`)

**Files:**
- Modify: `app/renderer.hpp`, `app/renderer.cpp`

**Interfaces:**
- Consumes: Task 4's `GizmoAxis` integer values (`0..5`), `sim::SkeletonWorldPose`
- Produces:
  - Extended `EditorVisualHighlights`:
    - `int selected_bone{-1};`
    - `int hovered_gizmo_axis{0};`
    - `int active_gizmo_axis{0};`
    - `bool show_bone_gizmo{false};`
    - `bool show_onion_skin{false};`
    - `bool has_onion_prev{false};`
    - `sim::SkeletonWorldPose onion_prev_pose{};`
    - `bool has_onion_next{false};`
    - `sim::SkeletonWorldPose onion_next_pose{};`
  - `TelemetryRenderer` draws translucent prev (cyan) / next (magenta) onion-skin silhouettes and 3D XYZ pivot rotation rings (+ XY pelvis translation arrows + gold pivot marker) in `overlay_lines_`.

- [ ] **Step 1: Extend `EditorVisualHighlights` in `app/renderer.hpp` and implement onion skinning + 3D gizmo drawing in `app/renderer.cpp`**

- Add `push_ring_3d(target, center, axis_u, axis_v, radius, segments, r, g, b, a)` helper for crisp 3D oriented gizmo rings.
- Extract a tiny ghost-silhouette helper for onion skinning (`alpha_solids_` prisms + lines in cool cyan for prev keyframe and warm magenta for next keyframe when `highlights.show_onion_skin` is enabled on P0).
- When `highlights.show_bone_gizmo && highlights.selected_bone >= 0 && highlights.selected_bone < kBoneCount`:
  - Draw gold pivot octahedron/marker at `pose.bones[sel].pos`.
  - Compute parent bone world rotation axes (`x_axis`, `y_axis`, `z_axis`) and draw the 3 RGB rotation rings (`RotX` Red, `RotY` Green, `RotZ` Blue, radius `0.42f`), highlighting `hovered_gizmo_axis` or `active_gizmo_axis` in bright gold with a double ring.
  - When `selected_bone` is `Pelvis` or `Root`, draw `MoveX` (Red) and `MoveY` (Green) translation arrows (`length = 0.55f`).

- [ ] **Step 2: Build Debug & Release `edgecase_app` and run `app_helpers_tests` + GPU smoke test**

Run:
`cmake --build d:\EDGECASE\build --config Debug --target edgecase_app edgecase_app_helpers_tests -- /m; if ($LASTEXITCODE -eq 0) { ctest --test-dir d:\EDGECASE\build -C Debug -R app_helpers_tests --output-on-failure }; if ($LASTEXITCODE -eq 0) { d:\EDGECASE\build\Debug\edgecase_app.exe --smoke-test-frames 60 }`
Expected: PASS, 0 warnings, `gl_err=0, desyncs=0`.

- [ ] **Step 3: Commit**

```powershell
git add app/renderer.hpp app/renderer.cpp
git commit -m "feat(app): render 3D bone pivot gizmos and prev/next keyframe onion skinning"
```

---

### Task 6: After Effects-Style Animation Studio UI, Viewport Mouse Controls & `EDGECASE_BUILD_STUDIO` Separation (`app/anim_editor_ui`, `app/debug_ui`, `app/main`, `CMakeLists.txt`)

**Files:**
- Create: `app/anim_editor_ui.hpp`, `app/anim_editor_ui.cpp`
- Modify: `CMakeLists.txt`, `app/debug_ui.hpp`, `app/debug_ui.cpp`, `app/main.cpp`

**Interfaces:**
- Consumes: Task 1–5 APIs (`AnimBank`, `EaseCurve`, `eval_ease_curve`, `content_io` animations & `format_anim_clip_cpp`, `SessionController` anim/clone/preview API, `SmashCamera` orbit & raycast, `anim_gizmo` picking/drag/undo/mirror, `EditorVisualHighlights` gizmo/onion fields)
- Produces:
  - `CMakeLists.txt`: `option(EDGECASE_BUILD_STUDIO "Include Content Studio & Animation Editor in edgecase_app" ON)` and `EDGECASE_ENABLE_STUDIO=$<BOOL:${EDGECASE_BUILD_STUDIO}>` compile definition on `edgecase_app`.
  - `app/anim_editor_ui.hpp/.cpp` (compiled only when `EDGECASE_BUILD_STUDIO=ON`):
    - `struct AnimEditorState`
    - `void enter_anim_studio(SessionController&, LabUiState&)` / `void exit_anim_studio(SessionController&, LabUiState&)`
    - `void draw_anim_editor_inspector_tab(SessionController&, LabUiState&)` (Character/Clip selector, `Clone to Custom 1/2/3`, `Reset Clip to Built-In`, `Save Fighter JSON`, `Copy C++ Clip`, camera preset buttons, `Onion Skin` / `Hitboxes` / `Show Reach Dummy` toggles, clickable 2D Humanoid Rig Silhouette, `Mirror L↔R` + precision `Rot X/Y/Z` & `Offset X/Y/Z`)
    - `void draw_anim_editor_bottom_timeline(SessionController&, LabUiState&, float disp_w, float disp_h, float drawer_w)` (AE-style timeline with draggable keyframe diamonds, playback transport `0.25x/0.5x/1x`, hitbox active bar, pose copy/paste/mirror/undo/redo, and interactive 2-handle Cubic Bezier Motion Curve Graph + 6 presets)
    - `void tick_anim_studio_playback(SessionController&, LabUiState&, float dt_sec)`
    - `void handle_anim_viewport_input(SessionController&, LabUiState&, const SmashCamera&, int vp_w, int vp_h)` (LMB gizmo drag & bone pick, RMB orbit, MMB pan, wheel zoom, `Space` play/pause, `Ctrl+Z`/`Ctrl+Y`, `Delete`)
  - `app/debug_ui.hpp/.cpp` & `app/main.cpp`:
    - Guard Content Studio (`Stage`, `Fighter`, `Moves`, `Animation`), Live Physics Tuning, Rollback Latency Simulator, and Animation Studio viewport input behind `#if EDGECASE_ENABLE_STUDIO`.
    - Emit `preferred_slot = slot` (`0..7`) on Stage & Fighter save, wire `session.clone_character_anims(src, dst)` on Clone + 1-click **Clone to Custom 1/2/3** in Fighter & Animation tabs, and pass `&anim_bank` into startup `autoload_custom_content` in both `STUDIO=ON` and `STUDIO=OFF` builds.

- [ ] **Step 1: Implement `app/anim_editor_ui.hpp/.cpp` and wire `CMakeLists.txt`, `app/debug_ui.hpp/.cpp`, and `app/main.cpp`**

- Create `app/anim_editor_ui.hpp/.cpp` implementing the complete AE-style bottom timeline, interactive 2-handle Cubic Bezier curve graph, clickable 2D humanoid rig picker, bone precision inspector, playback ticker, and 3D viewport mouse/keyboard gizmo + orbit controls.
- Update `CMakeLists.txt` with `EDGECASE_BUILD_STUDIO` option and conditional compilation of `app/anim_editor_ui.cpp`.
- Update `app/debug_ui.hpp/.cpp` and `app/main.cpp` with `#if EDGECASE_ENABLE_STUDIO` guards, startup `AnimBank` autoload, built-in `preferred_slot` saving, full `clone_character_anims` wiring, and clean Animation Studio entry/exit (`F2`/Start/`F5`/tab switch).

- [ ] **Step 2: Full Verification Gate — BOTH `EDGECASE_BUILD_STUDIO=ON` (Debug & Release) AND `EDGECASE_BUILD_STUDIO=OFF` (Release Player Client) + `sim/` Hygiene**

Run:
```powershell
cmake -S d:\EDGECASE -B d:\EDGECASE\build -DEDGECASE_BUILD_STUDIO=ON
cmake --build d:\EDGECASE\build --config Debug -- /m
ctest --test-dir d:\EDGECASE\build -C Debug --output-on-failure
d:\EDGECASE\build\Debug\edgecase_app.exe --smoke-test-frames 60
cmake --build d:\EDGECASE\build --config Release -- /m
ctest --test-dir d:\EDGECASE\build -C Release --output-on-failure
d:\EDGECASE\build\Release\edgecase_app.exe --smoke-test-frames 60

# Verify clean zero-Studio player shipping build (Review Focus #5)
cmake -S d:\EDGECASE -B d:\EDGECASE\build_player -DEDGECASE_BUILD_STUDIO=OFF
cmake --build d:\EDGECASE\build_player --config Release --target edgecase_app -- /m
d:\EDGECASE\build_player\Release\edgecase_app.exe --smoke-test-frames 60
Remove-Item -Recurse -Force d:\EDGECASE\build_player

Select-String -Path d:\EDGECASE\sim\* -Pattern '\b(float|double|cmath|math\.h|windows\.h|SDL|imgui|GL|json|iostream|random|vector|unordered_map|chrono)\b'
```
Expected: 0 compiler warnings in Debug Studio, Release Studio, and Release Player Client builds; 7/7 CTest PASS (Debug & Release); all 3 GPU smoke tests exit `0` with identical bit-exact checksums (`gl_err=0, desyncs=0`); `HYGIENE_CLEAN`.

- [ ] **Step 3: Commit**

```powershell
git add CMakeLists.txt app/anim_editor_ui.hpp app/anim_editor_ui.cpp app/debug_ui.hpp app/debug_ui.cpp app/main.cpp
git commit -m "feat(app): add AE-style 3D Animation Studio UI, Bezier curve graph, viewport gizmos, and EDGECASE_BUILD_STUDIO separation"
```

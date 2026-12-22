# Edgecase Milestone 2.2b — 3D Bone Keyframe & Motion Curve Animation Editor + Studio/Client Separation

**Date:** 2026-12-21  
**Status:** Ready for User Approval (Builder Check Complete)  
**Project:** Edgecase (`d:\EDGECASE`) — Deterministic 3D Platform Fighter Micro-Engine

---

## 1. Intent & Why

Milestone 2.2a delivered an 8-slot roster with 24 independent moves per character, 8 stage slots, modernized universal mechanics, upgraded full-body animations, and live Stage/Fighter/Move editors. However, all animations are still hardcoded in `sim/anim.hpp` with linear interpolation only, and tweaking character feel through numeric sliders alone is unintuitive for visual pose and timing work.

The creator is a motion designer (After Effects mental model: visual timelines, draggable keyframes, motion/easing curves, joint pivot manipulation). They want to:
1. Open any fighter's existing move (punches, kicks, aerials, specials, throws) or core locomotion/pose state (`Idle`, `Walk`, `Run`, `Jump`, `Fall`, `Landing`, `Dodge`, etc.) and visually refine poses directly in the 3D viewport by clicking joints and rotating around their pivots.
2. Retime keyframes directly on an After Effects-style timeline aligned against the move's active hitbox window, and shape the feel between keyframes using **interactive Cubic Bezier motion curves** (including Anticipation and Overshoot).
3. Keep all authoring/Studio tools cleanly separated from player-shipping builds so friends and family receive a clean game client without editor UI or risk of drifting synced match settings, while still playing the exact same baked/synced custom fighters, stages, animations, and curves.

---

## 2. Goals, Non-Goals & Anti-Goals

### Goals
- **Deterministic Runtime Animations & Motion Curves (`sim/`):** Support per-character custom animation clip overrides (up to 8 keyframes per clip, 19 bones per keyframe, and per-segment fixed-point Cubic Bezier easing curves) evaluated in pure deterministic fixed-point integer math inside `sim/` so edited animations drive real bone-attached hitboxes and hurtboxes with zero rollback desyncs.
- **Direct 3D Bone Posing & Orbit Viewport:** Ray-cast click any of the 19 bones on the 3D fighter (backed by a compact clickable 2D humanoid rig picker for overlapping joints), drag 3D XYZ pivot rotation rings (plus XY pelvis translation handle), view optional translucent previous/next keyframe **onion skins**, and freely orbit/zoom/pan the studio camera around the fighter.
- **After Effects-Style Timeline & Bezier Graph Editor:** Bottom-docked visual timeline with draggable keyframe diamonds, playback transport (`Play/Pause`, `Loop`, `0.25x / 0.5x / 1x`, `-1f / +1f`, prev/next key), aligned read-only hitbox active bar, pose utilities (`+Key`, `-Key`, `Duplicate`, `Copy`, `Paste`, `Paste Mirrored L↔R`, 32-step `Undo/Redo`), and an interactive 2-handle Cubic Bezier motion curve graph with 1-click presets (`Linear`, `Ease Out`, `Ease In`, `Ease In-Out`, `Anticipate`, `Overshoot`).
- **Single-File Character Persistence, Built-In Slot Overrides & Custom Slot Cloning:** Embed custom animation overrides cleanly under an optional `"animations"` section inside `data/characters/<slug>.json` (full backward compatibility with Milestone 2.2a character JSON files). Saved files persist edits across launches for **all 8 slots (`0–7`)** when saved with an explicit `preferred_slot` (so tweaking `Vanguard`–`Titan` works seamlessly in dev and player-shipping builds, while unslotted files spill into custom slots `5–7` / `4–7` only). Cloning any fighter into a custom slot (`5–7`) copies **all** attributes, proportions, hurtboxes, 24 moves, **and** custom animation overrides so creators never start from scratch. Also provide 1-click `"Copy C++ Clip"` clipboard export for baking tuned clips into engine defaults.
- **Clean Studio vs. Player Client Separation (`EDGECASE_BUILD_STUDIO`):** Introduce a CMake compile option `EDGECASE_BUILD_STUDIO` (`ON` by default for dev builds, `OFF` for player-shipping builds). When `OFF`, all Studio/Lab editor UI (`Stage`, `Fighter`, `Moves`, `Animation`, `Live Physics Tuning`) compiles cleanly out of `edgecase_app`, while deterministic playback (`sim::AnimBank`) and JSON loading (`app/content_io`) remain active so shipping clients run identical synced content.

### Non-Goals
- No inverse kinematics (IK) solver, skeletal skinning, mesh deformation, or external FBX/glTF import in 2.2b (forward kinematics on the 19-bone rig matches Edgecase's deterministic core; visual art/skinning comes in a later art-direction milestone).
- No per-bone independent timeline tracks (all 19 bones share a unified pose keyframe timeline with per-keyframe easing, matching `sim/anim.hpp`'s `AnimClip` model and keeping authoring fast and approachable).
- No online lobby/matchmaking or binary auto-updater yet (Milestone 2.3).
- No separate `edgecase_studio.exe` executable (instant in-engine `F2` live playtesting is preserved via `EDGECASE_BUILD_STUDIO=ON`).

### Anti-Goals (Failure Conditions Even If Technically Working)
- Introducing floating-point math, `<cmath>`, heap allocations, or STL dynamic containers into `sim/` (must remain 100% `HYGIENE_CLEAN`).
- Breaking `sizeof(FighterState) == 68`, `sizeof(GameState) == 812`, `std::has_unique_object_representations_v<GameState>`, or `sizeof(SimRules) <= 48 * 1024` (Windows 1 MB stack safety!).
- Breaking bit-exact determinism, existing built-in animations (when no overrides exist), or the 10,000-frame 6-player rollback soak.
- Corrupting live match state, rewind history, or Rollback Stress peers when entering, scrubbing, playing, or exiting Animation Studio.
- Failing to compile or failing tests when configured with `-DEDGECASE_BUILD_STUDIO=OFF`.

---

## 3. Global Constraints

- `sim/` MUST contain zero `float`, `double`, `<cmath>`, SDL, OpenGL, ImGui, JSON, OS headers, or heap allocations (`HYGIENE_CLEAN`).
- `edgecase_sim` and `edgecase_net` MUST NOT link or include `nlohmann_json`.
- `static_assert(sizeof(FighterState) == 68)`, `static_assert(sizeof(GameState) == 812)`, `std::has_unique_object_representations_v<GameState>`, and `static_assert(sizeof(SimRules) <= 48 * 1024)`.
- Both `-DEDGECASE_BUILD_STUDIO=ON` and `-DEDGECASE_BUILD_STUDIO=OFF` builds MUST compile with 0 warnings at `/W4 /permissive- /utf-8` (MSVC) and `-Wall -Wextra -Wpedantic` (GCC/Clang), using portable C++20 / SDL3 / OpenGL 3.3 Core across Windows and Linux.
- `--smoke-test-frames` MUST NOT read user files from `data/` and MUST remain bit-exact across Debug and Release.

---

## 4. Approaches Considered

1. **Approach 1 (Selected): Full 3D Viewport Pivot Gizmo + AE-Style Bottom Timeline & Fixed-Point Bezier Curve Editor + `EDGECASE_BUILD_STUDIO` Separation**
   - Combines direct 3D bone ray-picking & pivot rotation rings (plus a compact 2D humanoid rig picker for overlapping joints), onion skinning, orbit camera, an After Effects-style bottom timeline with draggable keyframe diamonds and aligned hitbox bar, interactive fixed-point Cubic Bezier motion curves, and a clean CMake `EDGECASE_BUILD_STUDIO` compile boundary.
   - *Why picked:* Matches the creator's After Effects motion-designer workflow directly, preserves instant in-engine live playtesting (`F2` to throw the punch you just edited), and establishes clean dev-vs-player client separation ahead of Milestone 2.3 online play.
2. **Approach 2: AE Timeline + Bezier Curves + 2D Rig Picker Only (No 3D Viewport Gizmo)**
   - Same deterministic `AnimBank`, timeline, and Bezier editor, but posing only via 2D rig selection and dials/sliders.
   - *Rejected:* Faster to build, but misses direct visual manipulation of limbs in the 3D viewport.
3. **Approach 3: Standalone `edgecase_studio.exe` Executable**
   - Completely separate editor binary sharing `edgecase_sim` and `edgecase_app_core`.
   - *Rejected:* Adds save-switch-reload friction when iterating on combat feel; `EDGECASE_BUILD_STUDIO=OFF` already produces a zero-editor player client for distribution without hurting day-to-day tuning speed.

---

## 5. Architecture & Technical Design

### 5.1 Deterministic Motion Curves & `sim::AnimBank` (`sim/anim.hpp`, `sim/rules.hpp`)

#### Fixed-Point Cubic Bezier Easing (`EaseCurve`)
- Define `struct EaseCurve` in `sim/anim.hpp` (8 bytes POD):
  ```cpp
  struct EaseCurve {
      int16_t p1x{333};  // [0..1000] -> [0.000 .. 1.000]
      int16_t p1y{333};  // [-750..1750] -> [-0.750 .. 1.750] (supports Anticipation & Overshoot)
      int16_t p2x{667};  // [0..1000]
      int16_t p2y{667};  // [-750..1750]
  };
  ```
- Provide `constexpr` preset constructors:
  - `Linear`: `(333, 333, 667, 667)` — fast-path returns `t` directly when `p1x == p1y && p2x == p2y`.
  - `EaseOut` (Snappy Strike): `(160, 1000, 300, 1000)`
  - `EaseIn` (Heavy Windup): `(700, 0, 840, 0)`
  - `EaseInOut` (Easy Ease): `(420, 0, 580, 1000)`
  - `Anticipate`: `(360, -350, 660, 1000)`
  - `Overshoot`: `(220, 1000, 360, 1320)`
- Evaluate `eval_ease_curve(Fixed32 t, EaseCurve c) noexcept`:
  - Clamp `t` to `[0, 1]`. If `t == 0` return `0`; if `t == 1` return `1`; if `c.p1x == c.p1y && c.p2x == c.p2y` return `t`.
  - Solve `B_x(u) = t` for `u ∈ [0, 1]` using **12 iterations of deterministic integer bisection** in `int64_t` (guaranteed unique root because `x1, x2 ∈ [0, 1]` makes `B_x(u)` strictly monotonic; zero division, zero Newton overshoot/divergence, bit-identical across all CPUs/compilers).
  - Evaluate `B_y(u)` in `int64_t` and clamp to `[-1.0, 2.0]` (`Fixed32`).
  - Existing `lerp_angle` and `lerp` already extrapolate cleanly for `t < 0` and `t > 1`, enabling natural Anticipation and Overshoot on both joint rotations and bone offsets.

#### Expanded `AnimClip` & Sanitizer (`sim/anim.hpp`)
- Increase `kMaxKeyframesPerClip` from `6` to `8`.
- Add `EaseCurve ease_out{}` to `AnimKeyframe` (segment easing from `keyframes[i]` to `keyframes[i+1]`; defaults to `Linear`, preserving 100% bit-exact parity with all Milestone 2.2a built-in animations).
- Expose `constexpr AnimClip get_builtin_clip(AnimStyle style, ActionState state, MoveId move) noexcept` (wrapping existing `detail::clip_for_state` so the Animation Editor can seed any editable clip from the fighter's real built-in animation).
- Implement `constexpr void sanitize_anim_clip(AnimClip& clip) noexcept`:
  - Clamps `loop` to `0` or `1`.
  - Clamps `keyframe_count` to `[1..kMaxKeyframesPerClip]` (if `0`, initializes a single neutral keyframe at frame `0`).
  - Clamps each keyframe's `frame` to `[0..240]`, clamps `ease_out.p1x/p2x` to `[0..1000]` and `ease_out.p1y/p2y` to `[-750..1750]`.
  - Clamps `key_count <= kMaxKeysPerKeyframe`, removes invalid `bone >= BoneId::Count`, deduplicates duplicate bones within the same keyframe (keeping last entry), sorts keys by ascending `BoneId` for canonical order, clamps `offset.{x,y,z}` to `[-2.0, +2.0]`, and zeroes unused trailing `keys[k >= key_count]`.
  - Sorts keyframes by ascending `frame` (constexpr insertion sort) and zeroes unused trailing `keyframes[i >= keyframe_count]`.

#### Heap-Owned POD `sim::AnimBank` Linked into `SimRules`
- Define editable state list `enum class EditableAnimState : uint8_t` covering the 14 core pose/locomotion states:
  `Idle = 0, Walk = 1, Run = 2, Jumpsquat = 3, Jump = 4, Fall = 5, Landing = 6, Crouch = 7, Shield = 8, Roll = 9, SpotDodge = 10, AirDodge = 11, Hitstun = 12, LedgeHang = 13, Count = 14`.
  - Helper `action_state_to_editable(ActionState st) noexcept -> int` returns `0..13` or `-1` for non-overridable meta states (`Attack`/`Grab`/`LedgeAttack` use the move table; `Inactive`/`Respawn`/`Hitlag`/etc. fall back to built-ins).
  - Helper `editable_to_action_state(EditableAnimState es) noexcept -> ActionState`.
- Define `struct AnimClipSlot { uint8_t has_override{0}; AnimClip clip{}; };`
- Define `struct CharacterAnimOverrides`:
  - `std::array<AnimClipSlot, kMoveCount> moves{};`
  - `std::array<AnimClipSlot, kEditableAnimStateCount> states{};`
- Define `struct AnimBank`:
  - `std::array<CharacterAnimOverrides, kCharacterCount> characters{};`
  - Total size: `8 × (25 + 14) × ~3.8 KB ≈ 1.18 MB` — pure fixed-size POD with **zero heap allocation inside `sim/`**, allocated on the heap via `std::unique_ptr<sim::AnimBank>` in `SessionController` (and tests) so `SimRules` never blows the Windows 1 MB stack!
- Add `const AnimBank* anim_bank{nullptr};` to `SimRules` (`sizeof(SimRules)` grows by only 8 bytes, staying well under `48 KB`).
- Update `sample_fighter_pose(const FighterState& fighter, const SimRules& rules)` and add `resolve_fighter_clip(CharacterId cid, ActionState state, MoveId move, const SimRules& rules) -> AnimClip`:
  - If `rules.anim_bank != nullptr`:
    - When `state` is `Attack`, `Grab`, or `LedgeAttack`, check `anim_bank->characters[cid].moves[move]`; if `has_override != 0u`, evaluate that `clip`.
    - Otherwise check `action_state_to_editable(state)`; if `>= 0` and `anim_bank->characters[cid].states[es].has_override != 0u`, evaluate that `clip`.
  - Otherwise fall back to `get_builtin_clip(def.anim_style, state, move)`.
- Update `checksum_rules(const SimRules& rules)`:
  - When `rules.anim_bank != nullptr`, hash ONLY slots where `has_override != 0u` (mixing character index, move/state tag, `loop`, `keyframe_count`, and for each active keyframe: `frame`, `ease_out`, `key_count`, and active `BoneKey` fields).
  - **Canonical invariant:** A `SimRules` with `anim_bank == nullptr` and a `SimRules` with an empty (all `has_override == 0`) `AnimBank` produce the **exact same `checksum_rules()` hash**!

### 5.2 JSON Persistence & C++ Export (`app/content_io.hpp/.cpp`)
- Extend `serialize_character_json` and `deserialize_character_json` (with backward-compatible overloads keeping existing Milestone 2.2a signatures working untouched!):
  - Optional `const sim::CharacterAnimOverrides* anims = nullptr` on `serialize_character_json` and `save_character_file`.
  - Optional `sim::CharacterAnimOverrides* out_anims = nullptr` on `deserialize_character_json` and `load_character_file`.
  - Optional `sim::AnimBank* anim_bank = nullptr` on `autoload_custom_content`.
- JSON format inside character file (written only when at least one move or state override has `has_override != 0`):
  ```json
  "animations": {
    "moves": {
      "ForwardSmash": {
        "loop": false,
        "keyframes": [
          {
            "frame": 0,
            "ease": [160, 1000, 300, 1000],
            "bones": {
              "ShoulderR": { "offset": [0, 0, 0], "rot": [0, -15, -45] }
            }
          }
        ]
      }
    },
    "states": {
      "Run": { ... }
    }
  }
  ```
- Every loaded clip passes through `sim::sanitize_anim_clip(...)` before setting `has_override = 1u`.
- Bit-exact round-trip: `Fixed32` offsets use 6 decimals and `Angle16` rotations use 4 decimals (matching Milestone 2.2a's bit-exact `checksum_rules()` parity guarantee!).
- **Startup Auto-Load & Slot Override Policy (Updated per Creator Decision):**
  - Saving a stage (`0..7`) or fighter (`0..7`) in Content Studio / Animation Studio always writes `preferred_slot = slot` into the JSON file.
  - On normal startup (`smoke_test_frames == 0`), `autoload_custom_content(data_root, rules, anim_bank, meta)` uses a two-pass strategy:
    - **Pass 1 (Explicit `preferred_slot` in `[0..7]`):** Loads any valid file with `preferred_slot >= 0 && preferred_slot < count` directly into that slot (if unoccupied), allowing saved edits to built-in slots `0..4` (fighters) and `0..3` (stages) — including their custom `"animations"` overrides — to persist automatically in both dev and `EDGECASE_BUILD_STUDIO=OFF` player builds!
    - **Pass 2 (Unslotted / Spillover):** Any valid file with `preferred_slot == -1` (or whose preferred slot was already claimed) fills the first unoccupied **custom slot** (`5..7` for characters, `4..7` for stages), never accidentally overwriting an unrequested built-in slot.
  - Update `test_content_io_stage_and_character_json_roundtrip_sanitization_and_autoload` in `tests/test_app_helpers.cpp` to verify explicit built-in slot override (`preferred_slot: 0`), unslotted spillover into custom slots (`preferred_slot: -1` → `5..7` / `4..7` without touching `0..4` / `0..3`), and `"animations"` round-trip loading.
- **Full Clone to Custom Slots (`5..7`):**
  - `SessionController` exposes `clone_character_anims(sim::CharacterId src, sim::CharacterId dst)` so cloning any built-in or edited fighter into another slot (e.g., `Custom 1–3`) copies **both** its `CharacterDef` (attributes, 19-bone rest offsets, hurtboxes, 24 moves) **and** all its `CharacterAnimOverrides` in `AnimBank`.
  - Both the **Fighter** tab and the **Animation** tab provide a 1-click **"Clone to Custom..."** workflow (`Custom 1`, `Custom 2`, `Custom 3`) so creators can branch off any built-in fighter without starting from scratch, alongside **"Reset Slot to Built-In"** / **"Reset Clip to Built-In"** to revert any slot back to C++ defaults.
- Add `std::string format_anim_clip_cpp(const std::string& label, const sim::AnimClip& clip)` to generate clean, paste-ready `sim/anim.hpp` C++ keyframe code for the `"Copy C++ Clip"` button.

### 5.3 Isolated Animation Preview, Orbit Camera & 3D Bone Gizmo (`app/session_controller`, `app/camera`, `app/anim_gizmo`, `app/renderer`)

#### `SessionController` Animation Ownership & Preview
- `SessionController` owns `std::unique_ptr<sim::AnimBank> anim_bank_` (initialized empty in constructor) and ensures `rules_.anim_bank = anim_bank_.get()` on construction and inside `set_rules(...)`!
- Add `const sim::AnimBank& anim_bank() const noexcept` and `void set_character_anim_override(...)` / `void clear_character_anim_override(...)` / `void set_anim_bank(const sim::AnimBank& bank)` — each updates `*anim_bank_`, rebuilds `preview_state_` if preview is active, and (when Rollback Stress is enabled) banks stats & rebuilds peers cleanly so rollback peers always see updated animations!
- Extend `SessionController`'s isolated preview API to preview **both** combat moves AND editable core states (`begin_anim_preview(CharacterId, ActionState, MoveId, uint16_t frame)` / `update_anim_preview(...)` / existing `begin_move_preview` delegates cleanly to it!), maintaining 100% isolation from `current_state_`, `history_`, and `peers_`.

#### Orbit Camera Mode (`app/camera.hpp/.cpp`)
- Add `struct OrbitCameraConfig` inside `CameraConfig`:
  - `bool orbit_mode{false};`
  - `Vec3f orbit_target{0.0f, 1.0f, 0.0f};`
  - `float orbit_yaw_rad{0.32f};` (~18° three-quarter view)
  - `float orbit_pitch_rad{0.18f};` (~10° slight elevation)
  - `float orbit_distance{5.6f};` (clamped `[2.2f, 20.0f]`)
- When `orbit_mode` is true, `SmashCamera::update` positions `eye_` on the sphere around `orbit_target` (`pitch` clamped `[-1.25f, 1.25f]` to prevent gimbal flip).
- Add `screen_point_to_ray(float mouse_x, float mouse_y, int vp_w, int vp_h, Vec3f& out_origin, Vec3f& out_dir) const noexcept` and `world_to_screen(Vec3f world_p, int vp_w, int vp_h, float& out_sx, float& out_sy) const noexcept` directly on `SmashCamera` (pure float math, unit-tested in `edgecase_app_helpers_tests`!).

#### 3D Bone Picking, Pivot Rotation Gizmo & Clip Undo/Redo (`app/anim_gizmo.hpp/.cpp`)
- Pure non-GL/non-ImGui module compiled into `edgecase_app_core` so all picking, gizmo dragging, and keyframe manipulation math is deterministically unit-tested!
- **Ray-Picking (`pick_bone_from_ray`):**
  - Tests ray distance against all 19 bone joints (pick sphere radius `0.11u`) and parent→child limb capsules (`0.08u`), returning the closest `BoneId` (or `-1` if miss).
- **3D Pivot Gizmo (`pick_gizmo_axis` & `compute_gizmo_drag`):**
  - Centered at the selected bone's world pivot `pose.bones[sel].pos`, oriented in the **parent bone's world frame** (`parent_rot` so local `Rx/Ry/Rz` rings match the bone's actual Euler axes cleanly!).
  - 3 rotation rings (`GizmoAxis::RotX` Red, `RotY` Green, `RotZ` Blue, radius `0.42u`, pick tube tolerance `0.075u`).
  - When `selected_bone` is `BoneId::Pelvis` or `BoneId::Root`, also exposes 2 translation arrows (`GizmoAxis::MoveX` Red, `MoveY` Green, length `0.55u`) for shifting body height/lean directly!
  - **Drag Stability:** Intersects mouse ray with the ring's world plane through the pivot; if the view ray is nearly edge-on to the plane (`|dot(ray_dir, axis)| < 0.22f`), falls back smoothly to screen-space mouse drag perpendicular to the projected axis so grazing angles never cause wild angle jumps!
- **Keyframe & Clip Editing Helpers (`AnimClipEditorOps`):**
  - `find_or_insert_keyframe_at(AnimClip& clip, uint16_t frame)` — finds existing keyframe at `frame`, or inserts a new keyframe seeded with the **exact interpolated pose** (`eval_clip(clip, frame)`) if `keyframe_count < kMaxKeyframesPerClip`.
  - `set_bone_in_keyframe(AnimKeyframe& kf, BoneId bone, Vec3 offset, Angle16 rx, Angle16 ry, Angle16 rz, bool mirror_lr)` — updates/adds the bone key cleanly, optionally mirroring onto its L↔R partner (`rx = -rx`, `ry = -ry`, `rz = rz` or exact mirror convention verified by test!).
    - *Mirror convention check:* In right-handed `+X forward, +Y up, +Z right`, mirroring across the XY symmetry plane (`Z -> -Z`) maps:
      - `offset`: `(x, y, -z)`
      - Euler rotations: `rx -> -rx` (roll around X flips), `ry -> -ry` (yaw around Y flips), `rz -> +rz` (pitch/swing in XY plane stays identical! e.g. both knees bend `-45°` in `rz`, both arms swing `+45°` in `rz`).
  - `mirror_pose_lr(AnimKeyframe& kf)` — swaps `L <-> R` limb bone keys (`Shoulder/Elbow/Hand`, `Hip/Knee/Foot`) with the exact Z-plane mirror signs and flips center-bone `rx/ry` and `offset.z` (for `Paste Mirrored L↔R`!).
  - `delete_keyframe(AnimClip& clip, int kf_idx)` (guards `keyframe_count > 1`).
  - `retime_keyframe(AnimClip& clip, int kf_idx, uint16_t new_frame)` (clamps `[0..240]`, re-sorts, returns new index of the dragged keyframe!).
  - `AnimUndoStack`: 32-entry ring/vector stack storing `{AnimClip clip, int selected_kf}` snapshots with `push`, `undo`, `redo`, `clear`.

#### 3D Renderer Extensions (`app/renderer.hpp/.cpp`)
- Extend `EditorVisualHighlights` (all new fields default cleanly so existing callers don't break):
  - `int selected_bone{-1};`
  - `int hovered_gizmo_axis{0};` (`0=None, 1=RotX, 2=RotY, 3=RotZ, 4=MoveX, 5=MoveY`)
  - `int active_gizmo_axis{0};`
  - `bool show_bone_gizmo{false};`
  - `bool show_onion_skin{false};`
  - `bool has_onion_prev{false};` + `sim::SkeletonWorldPose onion_prev_pose{};`
  - `bool has_onion_next{false};` + `sim::SkeletonWorldPose onion_next_pose{};`
- When `highlights.show_onion_skin` is enabled (and previewing P1):
  - Draw translucent solid wireframe/prism silhouette for `onion_prev_pose` (cool cyan `alpha=0.22`) and `onion_next_pose` (warm magenta-amber `alpha=0.22`)!
- When `highlights.show_bone_gizmo && highlights.selected_bone >= 0`:
  - Draw a bright gold pivot diamond/sphere at the selected bone's world pivot, plus crisp 3D RGB rotation circles (`RotX` Red, `RotY` Green, `RotZ` Blue; active/hovered ring drawn brighter gold/white with double halo!) and XY translation arrows for `Pelvis`/`Root` in `overlay_lines_`!

### 5.4 After Effects-Style Bottom Timeline, Motion Curve Graph & Bone Inspector (`app/anim_editor_ui.hpp/.cpp`)
- Compiled ONLY when `EDGECASE_ENABLE_STUDIO == 1`!
- Accessible via a 4th **`Animation`** tab inside **Content Studio** (and a one-click `"Open Anim Studio"` toggle).
- When active:
  1. Auto-enters isolated Animation Preview on P1 (switching `SmashCamera` to Orbit Mode, hiding P2 or keeping P2 at `+2.2u` as a toggleable `"Show Spacing Dummy"` reach reference!).
  2. Opens the **Bottom Timeline + Motion Curve Dock** (`~225px` tall along the bottom of the screen, left of the right-side drawer):
     - **Left/Center (~72% width): AE-Style Timeline**
       - Transport bar: `|<<`, `< Key`, `-1f`, `Play/Pause`, `+1f`, `Key >`, `Loop`, Speed (`0.25x`, `0.5x`, `1.0x`), current `Frame F / Max`, `+ Key`, `- Key`, `Dup`, `Copy`, `Paste`, `Paste Mirror`, `Undo`, `Redo`.
       - Interactive `ImDrawList` ruler + draggable cyan playhead needle.
       - Keyframe track: clickable/draggable keyframe diamonds (`◆`), gold = selected, cyan = unselected; dragging left/right retimes the keyframe live!
       - Segment curve bars between diamonds: click to edit that span's easing curve in the right-hand graph!
       - Hitbox active bar track (for Moves): red/purple spans showing `[hb.start_frame .. hb.end_frame]` aligned to exact frame ticks.
     - **Right (~28% width): Interactive Cubic Bezier Motion Curve Graph**
       - `ImDrawList` graph showing the `0..1` time/value box with `[-0.5..1.5]` headroom, live fixed-point curve polyline (`eval_ease_curve`), tangent arms, and 2 draggable circular handles (`P1`, `P2`).
       - 6 preset pills: `Linear`, `Ease Out`, `Ease In`, `Ease I/O`, `Anticipate`, `Overshoot`.
  3. Inside the right-side **`Animation` Tab** (compact Bone Inspector):
     - Character selector (`0..7`), Clip Mode (`Move` / `Core State`), Clip dropdown, `Reset Clip to Built-In`, `Clone to Custom 1/2/3`, `Save Fighter JSON`, `Copy C++ Clip`.
     - View toggles: `Orbit Cam` + quick view buttons (`3/4`, `Side 2D`, `Front`), `Onion Skin`, `Hitboxes`, `Show Reach Dummy`.
     - **Clickable 2D Humanoid Rig Picker** (19 joint nodes on a clean silhouette; gold = selected, cyan = keyed on current frame).
     - Precision Bone Controls: `Mirror L↔R Edit` checkbox, `Rot X / Y / Z (deg)` `DragFloat`, `Offset X / Y / Z (m)` `DragFloat`, `Reset Bone`, `Reset Keyframe`.
  4. **Viewport Mouse Input Routing (`app/main.cpp`):**
     - Only active when `EDGECASE_ENABLE_STUDIO == 1` and Animation Studio is open and `!ImGui::GetIO().WantCaptureMouse`:
       - **Left mouse press/drag:** hit-test active gizmo rings/arrows first -> drag to pose bone (pushing 1 undo entry on press, live auto-keying); else hit-test 19 bones to select!
       - **Right mouse drag:** orbit camera yaw/pitch!
       - **Middle mouse drag:** pan orbit target vertically/horizontally!
       - **Mouse wheel:** zoom orbit distance!
     - Keyboard shortcuts in Animation Studio (when `!WantTextInput`): `Space` = Play/Pause animation preview, `Ctrl+Z` = Undo, `Ctrl+Y` / `Ctrl+Shift+Z` = Redo, `Delete` = Delete selected keyframe, `F2` / `F5` = Exit Animation Studio back to live match cleanly!

### 5.5 Clean Studio vs. Player Client Separation (`EDGECASE_BUILD_STUDIO`)
- `CMakeLists.txt`:
  - `option(EDGECASE_BUILD_STUDIO "Include Content Studio & Animation Editor in edgecase_app" ON)`
  - `target_compile_definitions(edgecase_app PRIVATE EDGECASE_ENABLE_STUDIO=$<BOOL:${EDGECASE_BUILD_STUDIO}>)`
  - Add `app/anim_gizmo.cpp` to `edgecase_app_core` (always built & tested).
  - Conditionally add `app/anim_editor_ui.cpp` to `edgecase_app` ONLY when `EDGECASE_BUILD_STUDIO` is `ON`.
- `app/debug_ui.cpp` & `app/main.cpp`:
  - Guard Content Studio (`Stage`, `Fighter`, `Moves`, `Animation`), Live Physics Tuning, Rollback Latency Simulator, and viewport gizmo input cleanly with `#if EDGECASE_ENABLE_STUDIO`!
  - When `EDGECASE_ENABLE_STUDIO == 0` (Player Client build):
    - Window title: `"Edgecase"`.
    - Clean Match Drawer (`F1` / `Esc` menu): Mode (`Training Lab` / `Local 2-6P`), Stage Picker, Per-Player Fighter Pickers, Input Assignments, Controls & Rebinding, Display/Audio (`VSync`, `Smooth Interp`, `Audio`), and Training Dummy controls in Lab mode. Zero Studio tabs, zero rule-mutating physics sliders, zero gizmo code!
    - Still runs `autoload_custom_content("data", rules, &anim_bank, meta)` on normal startup so friends play the exact custom roster, stages, animations, and motion curves!

---

## 6. Verification & Review Focus

1. **Deterministic Fixed-Point Bezier & `AnimBank` Parity:** Verify `eval_ease_curve` endpoints (`t=0 -> 0`, `t=1 -> 1`), monotonicity, Anticipation `< 0` and Overshoot `> 1` behavior, `checksum_rules` parity between `anim_bank == nullptr` and empty `AnimBank`, canonical sanitization (`sanitize_anim_clip`), and 0-desync 6-player rollback soak with custom animated fighters.
2. **Real Bone-Attached Hitbox Sync:** Verify editing a fighter's punch animation in `AnimBank` (e.g., pulling `ShoulderR` backward vs. extending forward) deterministically changes whether `step_combat` lands a hit!
3. **JSON Character + Animation Round-Trip & Backward Compatibility:** Verify Milestone 2.2a JSON files (without `"animations"`) still load cleanly, custom animation clips + Bezier curves round-trip bit-exact (`checksum_rules` equal!), and hostile/out-of-range keyframe/ease JSON sanitizes safely.
4. **3D Ray-Picking, Pivot Gizmo & Undo/Redo Math:** Unit-test `SmashCamera::screen_point_to_ray` / `world_to_screen`, `pick_bone_from_ray`, `pick_gizmo_axis`, grazing-angle drag stability (finite, bounded rotation delta), `mirror_pose_lr` symmetry, `retime_keyframe`, and `AnimUndoStack` undo/redo in `edgecase_app_helpers_tests`.
5. **Preview Isolation & Dual-Mode Build (`EDGECASE_BUILD_STUDIO=ON` and `OFF`):** Verify Animation Preview never mutates live `state()`, `history_count()`, or rollback `peers_`; verify BOTH `EDGECASE_BUILD_STUDIO=ON` and `EDGECASE_BUILD_STUDIO=OFF` compile with 0 warnings, pass 7/7 CTest, and pass `--smoke-test-frames 60` with identical checksums and `gl_err=0, desyncs=0`.

---

## 7. Left to the Builder

- Exact ImDrawList styling, colors, tick density, and visual polish of the AE timeline, Bezier graph widget, 2D humanoid rig silhouette, and 3D gizmo ring segment counts.
- Exact default playback speed options (`0.25x`, `0.5x`, `1.0x`) and subtle viewport HUD status text while dragging a gizmo axis (e.g. `"ElbowR RotZ: +42°"`).
- **Studio Build Calls I Made (FYI while reviewing):**
  - Stored custom animations directly inside each fighter's single JSON file (`data/characters/<slug>.json`) so sharing or loading a character always keeps its poses, curves, and hitboxes bundled together.
  - Used a fixed-size POD `sim::AnimBank` owned on the heap by `SessionController` (referenced via pointer on `SimRules`) so `SimRules` stays under 48 KB stack-safe while `sim/` remains 100% zero-heap and deterministic.
  - Enabled 12-iteration integer bisection for Cubic Bezier curves with `y` range `[-0.75, 1.75]` so After Effects-style Anticipation and Overshoot work deterministically across Windows and Linux CPUs.
  - Included a 32-step `Ctrl+Z` / `Ctrl+Y` undo stack and a clickable 2D humanoid rig silhouette alongside 3D viewport bone picking so overlapping joints (`Pelvis`, `Spine`, `HipL/R`) are always easy to select.

# Pass 5.1 — Stylized Cyber-Arcade Game UI, Title Screen, Account/Lobby UX & Color Pickers Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Deliver a stylized cyber-arcade player-facing UI layer (Title Screen, live-preview Local Versus Setup, Settings Modal, Pause Menu, step-by-step Online Auth Gate / Room Cards / Ready Room, kinetic Fighter HUD with hit-pop/shake + announcer callout splashes, and universal player color pickers + projectile color fix) strictly inside `app/` without altering `sim/`, `net/`, or `server/`.

**Architecture:** Pure front-end state transitions, chamfer polygon geometry, HUD hit-pop/shake physics, announcer callout splash timelines, and projectile/local color resolution live in `app/game_ui_state.{hpp,cpp}` (`edgecase_app_core`) and are pinned by headless unit tests in `tests/test_app_helpers.cpp`. Custom `ImDrawList` chamfered containers, `dt`-animated `cyber_button`s, extended embedded display typography (`title` 34px, `hero` 52px), geometric wordmark, and shared color swatches live in `app/ui_theme.{hpp,cpp}`, consumed by `app/game_ui.{hpp,cpp}`, `app/online_ui.cpp`, and `app/debug_ui.cpp`.

**Tech Stack:** C++20, CMake, SDL3 (`release-3.2.30`), OpenGL 3.3 Core, Dear ImGui (`v1.91.9b`), `nlohmann/json` (`v3.12.0`), embedded `Roboto-Medium.ttf` & `Cousine-Regular.ttf`.

**Spec:** `docs/superpowers/specs/2026-12-22-pass-5-1-cyber-arcade-ui-ux-design.md`

## Global Constraints
- Strictly `app/`-only (plus `CMakeLists.txt`, `tests/test_app_helpers.cpp`, and `docs/superpowers/...`); `git diff main -- sim/ net/ server/` must remain completely empty.
- Zero new third-party dependencies; reuse existing bundled `Roboto-Medium` and `Cousine-Regular` compressed fonts.
- Zero project compiler warnings (`/W4 /permissive- /utf-8` on MSVC) across all 4 CMake configs: `Debug STUDIO=ON`, `Release STUDIO=ON`, `Release STUDIO=OFF`, `Release APP=OFF`.
- Automated GPU smoke test (`--smoke-test-frames 60`) must bypass Title Screen, enable `show_lab_drawer = true` & `show_perf_telemetry = true`, and remain bit-exact: `chk=0x982B3902D5DF46CE rollbacks=2 desyncs=0 gl_err=0`.
- Zero third-party brand terms anywhere in UI strings, code, comments, or tests (`APP_BRAND_CLEAN_ZERO_HITS`).
- Never allow Pause or Studio/Lab drawers during an active `SessionMode::OnlineMatch`; securely wipe `auth_password` immediately after submit, back, or screen exit.
- Keep stack allocations small (< 32 KB per stack frame) and avoid duplicating Controls or Audio UI code.

## Review Focus
1. Degenerate, zero-size, inverted, negative-cut, or non-finite rect inputs to `compute_chamfer_polygon` must never emit NaN or self-intersecting vertices (always clamped to `[0, 0.45 * min(w, h)]` with valid `count` in `[4, 8]`). -> Pinned in Task 1.
2. Match resets (`frame == 0`), rollback rewinds (`frame < last_frame`), and non-finite / negative / huge `dt` steps passed to `HudImpactTracker` and `CalloutSplashState` must never produce NaN scale/shake offsets or false hit/KO flashes. -> Pinned in Task 1.
3. Opening `Settings` from `Title`, `LocalSetup`, or `InMatch` (and double-calling `open_settings`) must preserve the true `settings_return_screen` without clearing `pause_menu_open`. -> Pinned in Task 1.
4. Pressing `Esc` inside `Online` across `Disconnected`, `Connecting`, `InBrowser`, and `InLobby` must strictly enforce the spec's connection policy (`InLobby` is a no-op, `Connecting` disconnects and exits, `InBrowser` keeps socket alive while returning to `Title`). -> Pinned in Task 1.
5. Negative or out-of-range projectile `owner` or corrupted `color_slots[owner] >= sim::kMaxPlayers` passed to `resolve_projectile_color_slot` must safely map into `[0, sim::kMaxPlayers - 1]` without UB. -> Pinned in Task 1.

---

### Task 1: Pure Front-End State, Kinetic HUD Physics, Callout Splash Timeline & Projectile Color Fix

**Files:**
- Create: `app/game_ui_state.hpp`
- Create: `app/game_ui_state.cpp`
- Modify: `app/renderer.cpp:2837-2846`
- Modify: `CMakeLists.txt:163-182`
- Test: `tests/test_app_helpers.cpp`

**Interfaces:**
- Consumes: `sim::GameState`, `sim::kMaxPlayers` (`sim/state.hpp`), `AnnouncerCue`, `announcer_cue_label` (`app/voice_synth.hpp`), `ui::UiColor` (`app/ui_theme_tokens.hpp`), `net::OnlineClientState` (`net/online_client.hpp`).
- Produces (`namespace edgecase::app`):
  - `enum class FrontEndScreen : uint8_t { Title = 0, LocalSetup = 1, Online = 2, Settings = 3, InMatch = 4 };`
  - `enum class OnlineEscapeAction : uint8_t { None = 0, CloseToTitleKeepConnection = 1, DisconnectAndCloseToTitle = 2, CloseToTitleWipePassword = 3 };`
  - `struct FrontEndState` (`screen`, `settings_return_screen`, `pause_menu_open`, `show_perf_telemetry`, `show_server_editor`, `request_quit`, `local_color_slots`)
  - `bool is_frontend_blocking_gameplay(const FrontEndState& fe, bool online_modal_open) noexcept`
  - `void open_settings(FrontEndState& fe) noexcept`
  - `void close_settings(FrontEndState& fe) noexcept`
  - `void enter_online_screen(FrontEndState& fe, bool& online_modal_open) noexcept`
  - `void leave_online_screen(FrontEndState& fe, bool& online_modal_open) noexcept`
  - `OnlineEscapeAction evaluate_online_escape(net::OnlineClientState state) noexcept`
  - `std::size_t resolve_projectile_color_slot(int8_t owner, const std::array<uint8_t, sim::kMaxPlayers>& color_slots) noexcept`
  - `void sanitize_local_color_slots(std::array<uint8_t, sim::kMaxPlayers>& slots) noexcept`
  - `struct ChamferVec2 { float x{0.0f}; float y{0.0f}; };`
  - `struct ChamferPoly { std::array<ChamferVec2, 8> pts{}; int count{0}; };`
  - `ChamferPoly compute_chamfer_polygon(float x0, float y0, float x1, float y1, float cut_tl, float cut_tr, float cut_br, float cut_bl) noexcept`
  - `struct HudFighterVisual { float hit_flash{0.0f}; float ko_flash{0.0f}; float pop_amount{0.0f}; float shake_x{0.0f}; float shake_y{0.0f}; };`
  - `class HudImpactTracker` (`reset()`, `observe(const sim::GameState&, uint8_t player_count)`, `tick(float dt)`, `visual(std::size_t slot) const`)
  - `struct CalloutSplashSample { bool active{false}; const char* text{""}; ui::UiColor accent{}; float alpha{0.0f}; float text_scale{1.0f}; float ribbon_expand{0.0f}; float slide_x{0.0f}; };`
  - `class CalloutSplashState` (`trigger(AnnouncerCue cue)`, `clear()`, `tick(float dt)`, `is_active() const`, `sample() const`)

- [ ] **Step 1: Write the failing unit tests in `tests/test_app_helpers.cpp`**

Add `#include "app/game_ui_state.hpp"` and 5 `EDGECASE_TEST` blocks covering every interface and all 5 Review Focus cases:
1. `test_frontend_state_transitions_and_online_escape_policy`:
   - Default `FrontEndState` starts on `Title`, `is_frontend_blocking_gameplay == true`, `show_perf_telemetry == false`.
   - `open_settings` from `Title` and double-calling `open_settings` keeps `settings_return_screen == Title`; `close_settings` restores `Title`.
   - `open_settings` from `InMatch` with `pause_menu_open == true` keeps `pause_menu_open == true` and returns to `InMatch` on `close_settings`.
   - `InMatch` with `pause_menu_open == false` and `online_modal_open == false` yields `is_frontend_blocking_gameplay == false`; flipping either `pause_menu_open` or `online_modal_open` yields `true`.
   - `enter_online_screen` sets `screen == Online`, `pause_menu_open == false`, `online_modal_open == true`; `leave_online_screen` restores `Title` and `online_modal_open == false`.
   - `evaluate_online_escape`: `Disconnected -> CloseToTitleWipePassword`, `Connecting -> DisconnectAndCloseToTitle`, `InBrowser -> CloseToTitleKeepConnection`, `InLobby -> None`.
2. `test_chamfer_polygon_clamping_and_edge_cases`:
   - Normal 200x60 rect with `(12, 0, 12, 0)` cuts produces `count == 6`, all finite points strictly within `[x0, x1] x [y0, y1]`, positive signed area (clockwise in screen-Y-down coordinates).
   - Zero cuts `(0, 0, 0, 0)` produces `count == 4`.
   - Oversized cuts `(999, 999, 999, 999)` on a 20x10 rect clamp to `<= 4.5f` with `count == 8` and positive area.
   - Inverted / NaN / negative cut inputs remain finite with `count == 4` (no NaNs or crash).
3. `test_hud_impact_tracker_pop_shake_ko_and_rewind_safety`:
   - Initial `observe` on frame 10 with 25% damage triggers zero flash/pop/shake.
   - Damage jump `25% -> 42%` on frame 11 boosts `hit_flash > 0.5f`, `pop_amount > 0.5f`, and non-zero `shake_x` after `tick(0.016f)`.
   - Stock loss `4 -> 3` sets `ko_flash == 1.0f` and strong shake.
   - `tick(1.0f)` decays `hit_flash`, `ko_flash`, `pop_amount`, `shake_x`, `shake_y` cleanly to `< 0.01f`; `tick(-1.0f)` and `tick(NaN)` preserve finiteness.
   - Frame rewind (`frame == 5` after `frame == 12`) or reset (`frame == 0`) resets baselines without spurious hit/KO flash.
4. `test_callout_splash_timeline_labels_and_motion`:
   - All 5 `AnnouncerCue` values map to exact `announcer_cue_label` strings (`"FIGHT!"`, `"K.O.!"`, `"FINAL TWO!"`, `"LAST LIFE!"`, `"GAME!"`).
   - Right after `trigger(AnnouncerCue::Fight)`: `is_active() == true`, `sample().text_scale > 1.2f` (slam-in overshoot).
   - Mid-hold (`tick(0.45f)`): `alpha == 1.0f`, `text_scale` near `1.0f..1.08f`, `ribbon_expand == 1.0f`.
   - Near expiry (`tick(0.55f)` -> elapsed 1.00s): `alpha < 0.5f`; past duration (`tick(0.20f)`): `is_active() == false`.
   - Negative / NaN `dt` never corrupts `elapsed` or `sample()`; `clear()` immediately deactivates.
5. `test_projectile_color_slot_resolution_and_sanitization`:
   - Custom slots `{3, 5, 1, 0, 2, 4}` map `owner = 0 -> 3`, `owner = 1 -> 5`.
   - Negative `owner = -1` and out-of-range `owner = 99` safely resolve to `color_slots[0] % kMaxPlayers`.
   - Corrupted slot value `255` resolves safely via `% sim::kMaxPlayers`; `sanitize_local_color_slots` clamps/wraps all 6 slots into `[0, kMaxPlayers - 1]`.

- [ ] **Step 2: Run build/test to verify RED**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_app_helpers_tests`
Expected: FAIL to compile (`app/game_ui_state.hpp` not found).

- [ ] **Step 3: Implement `app/game_ui_state.hpp`, `app/game_ui_state.cpp`, wire into `CMakeLists.txt`, and fix `app/renderer.cpp:2843-2844`**

- Create `app/game_ui_state.hpp` and `app/game_ui_state.cpp` implementing all declared types and functions cleanly (`noexcept`, finite guards on all float math, zero dynamic allocations).
  - Callout durations: `Fight = 1.05f`, `KO = 1.15f`, `FinalTwo = 1.45f`, `LastStock = 1.45f`, `Game = 1.65f`.
  - Callout accents: `Fight`/`Game` -> `ui::kAccentOrange`, `KO` -> `ui::kStatusDanger`, `FinalTwo`/`LastStock` -> `ui::kAccentAmber`.
  - `HudImpactTracker::tick`: sanitize `dt` (ignore non-finite or `<= 0`, clamp to `0.1f`), decay `hit_flash` at `exp(-dt * 9.5f)`, `ko_flash` at `exp(-dt * 5.0f)`, `pop_amount` at `exp(-dt * 8.5f)`, `shake_amp` at `exp(-dt * 11.0f)`, snap values `< 0.002f` to `0.0f`, advance `shake_phase += dt * 56.0f`.
- Add `app/game_ui_state.cpp` to `edgecase_app_core` in `CMakeLists.txt`.
- In `app/renderer.cpp:2843-2844`, include `app/game_ui_state.hpp` and replace:
  `const auto acc = player_accent_color(owner);`
  with:
  `const auto acc = player_accent_color(resolve_projectile_color_slot(proj.owner, highlights.player_color_slots));`

- [ ] **Step 4: Build and run `edgecase_app_helpers_tests` to verify GREEN**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_app_helpers_tests` then `ctest --test-dir d:\EDGECASE\build -C Debug -R app_helpers_tests --output-on-failure`
Expected: 0 warnings, all tests PASS (`39/39`).

- [ ] **Step 5: Commit Task 1**

`git add app/game_ui_state.hpp app/game_ui_state.cpp app/renderer.cpp CMakeLists.txt tests/test_app_helpers.cpp`
`git commit -m "feat(ui): add pure front-end state, kinetic HUD math, callout splash timeline, and projectile color fix"`

---

### Task 2: Cyber-Arcade Widget Kit, Extended Display Typography & Shared Controls/Audio/Swatch Helpers

**Files:**
- Modify: `app/ui_theme.hpp`
- Modify: `app/ui_theme.cpp`
- Modify: `app/debug_ui.hpp`
- Modify: `app/debug_ui.cpp`

**Interfaces:**
- Consumes: `compute_chamfer_polygon`, `ChamferPoly`, `FrontEndState`, `HudImpactTracker`, `CalloutSplashState` (`app/game_ui_state.hpp`), `player_accent_color` (`app/renderer.hpp`).
- Produces:
  - `UiThemeFonts` extended with `ImFont* title{nullptr};` (34px) and `ImFont* hero{nullptr};` (52px).
  - `enum class CyberButtonStyle : uint8_t { Primary = 0, Secondary = 1, Danger = 2, Success = 3 };`
  - `void draw_chamfer_panel(ImDrawList* dl, ImVec2 p_min, ImVec2 p_max, UiColor fill, UiColor border, float cut_tl, float cut_tr, float cut_br, float cut_bl, UiColor left_accent = UiColor{0,0,0,0}, float left_accent_w = 0.0f, UiColor top_accent = UiColor{0,0,0,0}, float top_accent_h = 0.0f) noexcept`
  - `bool begin_cyber_panel(const char* id, const char* title, ImVec2 size, const UiThemeFonts* fonts = nullptr, float cut = 12.0f, UiColor accent = kAccentOrange)` + `void end_cyber_panel()`
  - `bool cyber_button(const char* id_and_label, ImVec2 size, CyberButtonStyle style = CyberButtonStyle::Secondary, const UiThemeFonts* fonts = nullptr, const char* subtitle = nullptr)`
  - `void draw_edgecase_wordmark(ImDrawList* dl, ImVec2 pos, const UiThemeFonts& fonts, float anim_time) noexcept`
  - `void draw_color_swatch_row(const char* id_prefix, uint8_t current_color, bool editable, uint8_t& out_color, bool& out_changed)`
  - `void draw_callout_ribbon(ImDrawList* dl, ImVec2 center, const CalloutSplashSample& sample, const UiThemeFonts& fonts) noexcept`
  - `LabUiState` extended with `FrontEndState frontend{}`, `HudImpactTracker hud_impact{}`, `CalloutSplashState callout_splash{}`, `float ui_anim_time{0.0f}`, `bool studio_expand_content_header{false}` (under `EDGECASE_ENABLE_STUDIO`).
  - Shared helpers declared in `app/debug_ui.hpp`:
    - `void draw_audio_controls_block(FeelAudio& audio, LabUiState& ui);`
    - `void draw_controls_editor_block(InputDriver& input, LabUiState& ui);`
    - `void draw_display_and_version_block(SessionController& session, FeelAudio& audio, LabUiState& ui, bool& vsync_changed);`
    - `void sync_local_presentation_colors(SessionController& session, LabUiState& ui) noexcept;`

- [ ] **Step 1: Extend `app/ui_theme.hpp` and `app/ui_theme.cpp`**

- Load `out_fonts.title = load_roboto(34.0f)` and `out_fonts.hero = load_roboto(52.0f)` with null fallbacks to `display` / `title`.
- Implement `draw_chamfer_panel` using `compute_chamfer_polygon`, `AddConvexPolyFilled`, and `AddPolyline(..., ImDrawFlags_Closed, 1.25f)`, plus crisp left/top glow accent strips clipped neatly inside the chamfer inset.
- Implement `begin_cyber_panel` / `end_cyber_panel` using transparent `ChildBg` and pre-drawn chamfer backing on the parent/child draw list.
- Implement `cyber_button` with `ImGui::InvisibleButton`, `ImGuiID`-keyed smooth `dt`-driven hover (`0..1`) & press animation table (bounded to 128 entries), chamfered plate (`cut_tr = 10, cut_bl = 10`), expanding left accent stripe (`3px -> 7px`), subtle `+4px` hover text shift, crisp subtitle support, and AAA/AA text contrast for all 4 styles (`Primary`, `Secondary`, `Danger`, `Success`).
- Implement `draw_edgecase_wordmark` (chamfered double-chevron geometric emblem in Signal Orange `#FA7A1E` + Warm Amber `#FACC15` + bold `EDGECASE` in `fonts.hero` + subtle animated energy rail).
- Implement shared `draw_color_swatch_row` (interactive 6-color swatches with hover ring and white selection halo, calling `player_accent_color`).
- Implement `draw_callout_ribbon` (slanted obsidian parallelogram with dual neon accent slash rails, drop-shadowed `fonts.hero` text scaled by `sample.text_scale`, faded by `sample.alpha`, shifted by `sample.slide_x`).

- [ ] **Step 2: Extract shared blocks and add local color swatches + telemetry toggle in `app/debug_ui.hpp` & `app/debug_ui.cpp`**

- Add `FrontEndState frontend{}`, `HudImpactTracker hud_impact{}`, `CalloutSplashState callout_splash{}`, `float ui_anim_time{0.0f}`, and `#if EDGECASE_ENABLE_STUDIO bool studio_expand_content_header{false}; #endif` to `LabUiState`.
- Promote `draw_audio_controls_block` and extract `draw_controls_editor_block` & `draw_display_and_version_block` out of anonymous namespace into `edgecase::app` so both the drawer and `FrontEndScreen::Settings` call the exact same code.
- Add `ImGui::Checkbox("Show Perf Telemetry", &ui.frontend.show_perf_telemetry)` inside Display & Audio settings.
- In the Session Drawer's per-player Fighter picker loop (`app/debug_ui.cpp`), render `ui::draw_color_swatch_row` right beneath/beside each player's Fighter combo so Local Versus and Training Lab colors can also be tweaked mid-session, syncing via `sync_local_presentation_colors(session, ui)`.
- Add a clean `"Main Menu"` ghost/danger button in the Session Drawer header/top card (non-online) that exits preview, unpauses, and sets `ui.frontend.screen = FrontEndScreen::Title; ui.show_lab_drawer = false;`.
- Honor one-shot `ui.studio_expand_content_header` using `ImGui::SetNextItemOpen(true, ImGuiCond_Always)` right before `"Content Studio (Stage / Fighter / Moves / Anim / Music)"` and immediately clear the flag.

- [ ] **Step 3: Build `edgecase_app` in Debug to verify 0 warnings and clean linking**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_app edgecase_app_helpers_tests`
Expected: 0 warnings, clean build.

- [ ] **Step 4: Commit Task 2**

`git add app/ui_theme.hpp app/ui_theme.cpp app/debug_ui.hpp app/debug_ui.cpp`
`git commit -m "feat(ui): add cyber-chamfer widget kit, hero/title typography, and shared controls/color helpers"`

---

### Task 3: Front-End Screens, Kinetic Combat HUD, Pause Menu & Main Loop Wiring

**Files:**
- Create: `app/game_ui.hpp`
- Create: `app/game_ui.cpp`
- Modify: `app/debug_ui.cpp:320-585`
- Modify: `app/main.cpp`
- Modify: `CMakeLists.txt:231-246`

**Interfaces:**
- Consumes: `FrontEndState`, `HudImpactTracker`, `CalloutSplashState` (`app/game_ui_state.hpp`), `cyber_button`, `begin_cyber_panel`, `draw_chamfer_panel`, `draw_edgecase_wordmark`, `draw_color_swatch_row`, `draw_callout_ribbon` (`app/ui_theme.hpp`), `draw_audio_controls_block`, `draw_controls_editor_block`, `draw_display_and_version_block`, `sync_local_presentation_colors` (`app/debug_ui.hpp`), `draw_online_overlay_and_results` (`app/online_ui.hpp`).
- Produces (`app/game_ui.hpp`):
  - `bool draw_frontend_and_pause_overlays(SessionController& session, InputDriver& input, FeelAudio& audio, LabUiState& ui, uint64_t now_ms)` (returns `true` if VSync changed)
  - `void draw_callout_splash_overlay(const LabUiState& ui)`

- [ ] **Step 1: Implement `app/game_ui.hpp` and `app/game_ui.cpp`, and add `app/game_ui.cpp` to `CMakeLists.txt`**

Implement all 4 front-end/pause views + foreground callout splash renderer:
1. **`Title` Screen:**
   - Full-viewport left-to-right gradient scrim (`AddRectFilledMultiColor`) keeping the live 3D arena clearly visible on the right.
   - Left command column (~396px wide, vertically centered): `draw_edgecase_wordmark`, `"PLATFORM ARENA COMBAT"` subtitle, version pill + clickable update notice chip (if `UpdateAvailable`), and animated `cyber_button` stack:
     - `PLAY ONLINE` (`Primary`; dynamic subtitle `"CONNECTED AS <name> — OPEN BROWSER"` if `oc.state() == InBrowser`, else `"BROWSE GAMES, LOBBIES & RANKED ELO"`) -> `enter_online_screen(ui.frontend, ui.online.modal_open)`.
     - `LOCAL VERSUS` (`Secondary`) -> ensures `ui.local_player_count >= 2`, refreshes live backdrop arena with `session.reset_match(SessionMode::LocalVersus, ui.local_player_count, ui.local_stocks)`, syncs local colors, enters `FrontEndScreen::LocalSetup`.
     - `TRAINING LAB` (`Secondary`) -> `exit_move_preview`, `session.reset_match(SessionMode::TrainingLab, 2u, 0u)`, `input.configure_defaults_for_lab(false)`, syncs local colors, sets `screen = InMatch`, `show_lab_drawer = true`, `pause_menu_open = false`.
     - *(Studio only)* `STUDIO LAB` (`Secondary`) -> same as Training Lab + sets `ui.studio_expand_content_header = true`.
     - `CONTROLS & AUDIO` (`Secondary`) -> `open_settings(ui.frontend)`.
     - `QUIT` (`Danger`) -> `ui.frontend.request_quit = true`.
2. **`LocalSetup` Screen:**
   - Centered chamfered setup board (`max 1060x650`) over semi-dimmed live arena.
   - Header: `LOCAL VERSUS` (`title` font) + `BACK` button.
   - Match rules card: Interactive Stage selector pills for all `sim::kStageCount` stages (immediately switches live 3D backdrop via `session.set_stage(...)` + `session.reset_match(...)`), Players (`2..6`) pills, Stocks (`Inf`, `1..9`) controls.
   - 2- or 3-column Fighter Loadout cards (`ui.local_player_count` cards) with left/top player-color accent, Fighter dropdown (updates `session.set_player_character` + refreshes preview immediately), `draw_color_swatch_row` (updates `ui.frontend.local_color_slots[p]` + `sync_local_presentation_colors`), Input Source dropdown + `Tap Jump` toggle.
   - Prominent Signal Orange **`FIGHT!`** `cyber_button` -> applies local colors, calls `input.configure_defaults_for_local(ui.local_player_count)` (preserving manually edited slots), `session.reset_match(SessionMode::LocalVersus, ...)`, `session.set_paused(false)`, sets `screen = InMatch`, `show_lab_drawer = false`, `pause_menu_open = false`.
3. **`Settings` Screen:**
   - Centered chamfered modal (`max 920x620`) with 2 styled tabs (`DISPLAY & AUDIO` and `CONTROLS & INPUTS`) delegating to `draw_display_and_version_block`, `draw_audio_controls_block`, and `draw_controls_editor_block`, plus `BACK` button (`close_settings(ui.frontend)`).
4. **In-Match `Pause` Overlay:**
   - Shown only when `screen == InMatch && pause_menu_open && session.mode() != SessionMode::OnlineMatch`.
   - Compact 380px chamfered card: `PAUSED`, `RESUME`, `REMATCH`, `MATCH SETUP` (LocalVersus), `CONTROLS & AUDIO` (`open_settings`), `TRAINING / LAB TOOLS` (Player Client) or `STUDIO / LAB DRAWER` (Studio) (closes Pause, unpauses, opens `show_lab_drawer = true`), `MAIN MENU` (exits preview, unpauses, returns to `Title`).
5. **`draw_callout_splash_overlay`:**
   - Samples `ui.callout_splash.sample()`; when active, draws on `ImGui::GetForegroundDrawList()` centered at `(disp_w * 0.5f, disp_h * 0.34f)` via `draw_callout_ribbon`.

- [ ] **Step 2: Upgrade In-Match Top Header & Kinetic Bottom Fighter HUD Cards in `app/debug_ui.cpp`**

- Gate the In-Match HUD & right-side drawer in `draw_match_hud_and_lab_ui`:
  - When `ui.frontend.screen != FrontEndScreen::InMatch`: hide the top match pill, bottom Fighter HUD cards, and right-side drawer; call `draw_frontend_and_pause_overlays` and (when `screen == Online`) `draw_online_overlay_and_results`.
  - When `ui.frontend.screen == FrontEndScreen::InMatch`:
    - **Top-Left Match Pill:** Drawn with chamfered chrome. Default (`!ui.frontend.show_perf_telemetry`) shows `EDGECASE` emblem, Mode / Stage, status/ping badges, and clickable **`MENU [ESC]`** + **`LAB [F1]`** / **`STUDIO [F1]`** buttons — hiding raw `F<frame> | <fps> FPS | 0x<chk>` hex telemetry! When `ui.frontend.show_perf_telemetry == true`, appends full frame/FPS/checksum/rollback readout.
    - **Bottom Fighter HUD Cards:** Draw chamfered obsidian plates offset by `(vis.shake_x, vis.shake_y)` from `ui.hud_impact.visual(i)`, with glowing player-color top bar, subtle top tint wash, animated white/crimson impact flash (`vis.hit_flash`, `vis.ko_flash`), pop-scaled oversized damage % (`base_size * (1.0f + 0.32f * vis.pop_amount)`) with crisp shadow, glowing player-colored stock pips, and flush shield bar. Always resolve card accent color from `ui.highlights.player_color_slots[i]` (which mirrors `local_color_slots` locally and lobby colors online!).
    - Draw Pause Menu overlay (`draw_frontend_and_pause_overlays`) and foreground Callout Splash (`draw_callout_splash_overlay`) after drawer/HUD.

- [ ] **Step 3: Wire Front-End Startup, Calm Live Backdrop, Hotkeys, HUD Impact & Announcer Splash Sync in `app/main.cpp`**

- Startup (`smoke_test_frames == 0`):
  - Keep `ui.frontend.screen = FrontEndScreen::Title`, `ui.show_lab_drawer = false`, `ui.frontend.show_perf_telemetry = false`, `ui.frontend.show_server_editor = !cli_server_override.empty()`.
  - Sync `sync_local_presentation_colors(session, ui)`.
- Startup (`smoke_test_frames > 0`):
  - Force `ui.frontend.screen = FrontEndScreen::InMatch`, `ui.show_lab_drawer = true`, `ui.frontend.show_perf_telemetry = true` so smoke output stays identical.
- Event / Hotkey loop:
  - Implement exact `Esc`, `F1`, `F2`, `F3`, `F4`, `F5`, and Gamepad `Start` policy from Spec §4.1 (using `evaluate_online_escape` for `Online`, wiping `auth_password` safely when exiting Auth Gate).
  - Honor `ui.frontend.request_quit` (`user_requested_quit = true; running = false;`).
- Input & Live Backdrop Tick:
  - Compute `const bool frontend_blocked = is_frontend_blocking_gameplay(ui.frontend, ui.online.modal_open);`
  - When `frontend_blocked`: suppress combat keyboard & gamepad inputs (`FrameInputs{}` neutral), and when `session.mode() != SessionMode::OnlineMatch && ui.frontend.screen != FrontEndScreen::InMatch`, advance live arena with neutral `FrameInputs{}` and a temporary calm `DummyConfig` (`DummyBehavior::Stand`) so the 3D arena & fighters breathe smoothly behind menus without triggering combat SFX!
  - Feed `AudioDirectorContext::modal_open = frontend_blocked;` so menus automatically play Mellow adaptive synth music and suppress announcer cues.
  - Right after `audio_director.update(...)`: if `audio_director.fired_announcer_this_update() && ui.frontend.screen == FrontEndScreen::InMatch && smoke_test_frames == 0`, call `ui.callout_splash.trigger(audio_director.last_announcer_fired())`.
  - Advance `ui.ui_anim_time += dt`, `ui.hud_impact.observe(session.state(), session.player_count())`, `ui.hud_impact.tick(dt)`, and `ui.callout_splash.tick(dt)` (resetting `hud_impact` & clearing `callout_splash` on stage/mode change or leaving `InMatch`).

- [ ] **Step 4: Build & Run CTest + Release GPU Smoke Check**

Run Debug + Release build (`edgecase_app`, `edgecase_app_helpers_tests`), run CTest, and verify GPU smoke:
`d:\EDGECASE\build\Release\edgecase_app.exe --smoke-test-frames 60`
Expected: `[smoke] rendered=60 sim_frame=60 chk=0x982B3902D5DF46CE rollbacks=2 desyncs=0 gl_err=0`.

- [ ] **Step 5: Commit Task 3**

`git add app/game_ui.hpp app/game_ui.cpp app/debug_ui.cpp app/main.cpp CMakeLists.txt`
`git commit -m "feat(ui): add live-arena Title Screen, Local Setup, Settings, Pause Menu, and kinetic Combat HUD"`

---

### Task 4: Overhauled Step-by-Step Online Auth Gate, Room Cards, Pre-Match Ready Room & Full 4-Config Gate

**Files:**
- Modify: `app/online_ui.hpp`
- Modify: `app/online_ui.cpp`
- Modify: `tests/test_app_helpers.cpp` (only if adding any pure room/online formatting helper tests)

**Interfaces:**
- Consumes: `FrontEndState`, `enter_online_screen`, `leave_online_screen` (`app/game_ui_state.hpp`), `begin_cyber_panel`, `end_cyber_panel`, `draw_chamfer_panel`, `cyber_button`, `draw_color_swatch_row`, `draw_edgecase_wordmark` (`app/ui_theme.hpp`), `sync_local_presentation_colors` (`app/debug_ui.hpp`).
- Produces:
  - `void wipe_online_password_buffer(OnlineUiState& online) noexcept;` (callable from `main.cpp` on `Esc` too!)
  - Synchronized Online transitions (`MatchStart` -> `InMatch`, peer disconnect -> `Online`, `Return to Lobby` -> `Online`, `Main Menu` -> `end_online_match` + `leave_room` + `Title` + local colors restored).

- [ ] **Step 1: Expose `wipe_online_password_buffer` and wire `FrontEndState` sync in `app/online_ui.hpp` & `app/online_ui.cpp`**

- Export `wipe_online_password_buffer(OnlineUiState&)` in `app/online_ui.hpp` (and invoke it in `main.cpp` on `Esc` from Auth Gate so zero password bytes ever linger in RAM).
- Update `reset_presentation_to_defaults(LabUiState& ui)` to restore `ui.highlights.player_color_slots = ui.frontend.local_color_slots` and `ui.online.presentation.color_slots = ui.frontend.local_color_slots` (instead of clobbering user's chosen local colors back to `{0..5}`!).
- Sync `ui.frontend.screen` on `MatchStart` (`InMatch`), mid-match peer disconnect (only open `Online` when `session.mode() == SessionMode::OnlineMatch`), `Return to Lobby` (`Online`), `Leave Room` (`Online`), and `Main Menu` (`Title`).

- [ ] **Step 2: Overhaul `draw_online_overlay_and_results` into the 3 Stylized Cyber-Arcade Views + Upgraded Match Results**

1. **View 0 — Focused Auth Gate (`Disconnected` / `Connecting`):**
   - Centered 520px chamfered container (no empty browser table behind it!).
   - Header: `EDGECASE ONLINE` badge + version chip + `Check Updates` + `Back` button (wipes password, disconnects if `Connecting`, leaves to `Title`).
   - Update / Protocol-Mismatch banner & Error banner.
   - `Connecting`: Clean connecting status card + `Cancel` (`Danger`) button (`oc.disconnect()`).
   - `Disconnected`:
     - If `has_saved_token_for_server(ui.online.config, saved_tok)`: prominent glowing **`QUICK SIGN IN  —  <username>`** `Primary` `cyber_button` + clean divider.
     - 3-way pill bar (`Sign In` | `Create Account` | `Play as Guest`), generously padded inputs, full-width `cyber_button` CTA.
     - Footer muted `Server: <addr>` + `[Change]` toggle (`ui.frontend.show_server_editor`), expanding inline Server IP input + `Default` button only when clicked.
2. **View 1 — Online Hub (`InBrowser`):**
   - Top angled Identity Bar (Username, ELO/GUEST pill, `ONLINE <ms>`, `Sign Out`, `Disconnect`, `Check Updates`, `Back to Title` keeping browser connection alive).
   - Styled tab strip: `OPEN GAMES` | `LEADERBOARD` | `PROFILE & HISTORY`.
   - `OPEN GAMES` Left Pane: Scrollable **chamfered Room Cards** (~74px tall each) with colored left edge bar, `[LOCK]` badge, Room Name, `RANKED`/`CASUAL` pill, Stage & Host, visual player pips (`● ● ○ ○  2/4`), `RULES SYNCED`/`DIFF` badge, and direct `JOIN` button (plus clean inline password prompt when joining a locked room).
   - `OPEN GAMES` Right Pane: Chamfered **Host New Game** card (hides raw `Rules CHK: 0x...` unless `ui.frontend.show_perf_telemetry` or `!use_default_online_rules`), full-width Signal Orange **`CREATE GAME`** `cyber_button`.
   - `LEADERBOARD` & `PROFILE & HISTORY`: Chamfer-framed panels with podium rank accents.
3. **View 2 — Pre-Match Ready Room (`InLobby`):**
   - Chamfered Room Header Card (`title` font room name, badges, inline Host Rules controls).
   - Left 62%: Stacked angled **Fighter Loadout Cards** (`room.max_players` slots) with `4px` left player-color bar, bold `P<n> <Name>`, `HOST`/`ELO`/`PING` badges, right-aligned `READY`/`WAITING`/`VIEWING RESULTS` pill, inline Fighter dropdown + shared `ui::draw_color_swatch_row` for local player, muted `OPEN SLOT` cards for empty slots.
   - Right 38%: Chamfered Lobby Chat panel.
   - Footer: Oversized glowing `cyber_button` for **`READY UP` / `READY!`** (`Success` when ready, `Primary` when not) or Host **`START MATCH`** (`Primary`, disabled with clear hint until ready) + **`LEAVE ROOM`** (`Danger`).
4. **Upgraded Match Results Overlay (`draw_match_results_overlay`):**
   - Chamfered obsidian frame with top winner-color glow strip, `title` winner headline, standings table using `ui.highlights.player_color_slots`, and **`MAIN MENU`** button alongside `Rematch` / `Return to Lobby` / `Leave Room`.

- [ ] **Step 3: Run Full 4-Config Verification Gate, Smoke Test, Brand Scan & `SIM_NET_UNTOUCHED` Check**

Run in PowerShell:
1. `Debug STUDIO=ON` build (0 warnings) + `ctest -C Debug --output-on-failure`
2. `Release STUDIO=ON` build (0 warnings) + `ctest -C Release --output-on-failure` + `edgecase_app.exe --smoke-test-frames 60` (verify `chk=0x982B3902D5DF46CE rollbacks=2 desyncs=0 gl_err=0`)
3. `Release STUDIO=OFF` build into `build_player` (0 warnings)
4. `Release APP=OFF` build into `build_server` (0 warnings)
5. `git diff main -- sim/ net/ server/` (must be empty -> `SIM_NET_UNTOUCHED`)
6. Case-insensitive brand scan across `app/` & `tests/` (`APP_BRAND_CLEAN_ZERO_HITS`)

- [ ] **Step 4: Commit Task 4**

`git add app/online_ui.hpp app/online_ui.cpp app/main.cpp tests/test_app_helpers.cpp`
`git commit -m "feat(ui): overhaul Online Auth Gate, Room Cards, Pre-Match Ready Room, and Match Results"`

---

## Self-Review Check
- **Spec coverage:** Every requirement in Spec §4.1–§4.6 (Startup & FrontEndScreen state machine, builder-check Online Esc policy & Training/Studio drawer defaults, extended `title`/`hero` fonts, chamfer polygons & animated `cyber_button`, `EDGECASE` wordmark, Title Screen, Local Setup with live backdrop + color swatches, shared Settings modal, Pause Menu, 3-view Online UX + tucked Server IP + Room Cards + Ready Room + Match Results `Main Menu`, minimal top bar + `show_perf_telemetry`, `HudImpactTracker` hit-pop/shake/KO flash, `CalloutSplashState` synced to `MatchAudioDirector`, projectile color bug fix in `renderer.cpp`) maps directly to Tasks 1–4.
- **Type consistency:** All function & struct names (`FrontEndScreen`, `FrontEndState`, `OnlineEscapeAction`, `evaluate_online_escape`, `compute_chamfer_polygon`, `HudImpactTracker`, `CalloutSplashState`, `resolve_projectile_color_slot`, `CyberButtonStyle`, `cyber_button`, `draw_color_swatch_row`, `draw_callout_ribbon`, `wipe_online_password_buffer`) match identically across all 4 tasks.
- **Review Focus:** All 5 edge-case failure modes are pinned by explicit TDD tests in Task 1.

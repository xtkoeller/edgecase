# Pass 5.1 — Stylized Cyber-Arcade Game UI, Title Screen, Account/Lobby UX & Color Pickers

**Date:** 2026-12-22
**Branch (planned):** `feat/pass-5-1-cyber-arcade-ui-ux`
**Scope:** `app/`-only (zero changes to `sim/`, `net/`, or `server/`)
**Approach:** Approach 1 — Cyber-Arcade Front-End Layer over Custom `ImDrawList` Chamfer Widgets

---

## 1. Intent & Why

Edgecase's core gameplay, 3D cyber-polygonal visuals, stereo SFX, vocoder announcer, and adaptive synth soundtrack are now fun and cohesive, but launching the app still lands players directly in a Training Lab with an open side drawer and raw dev telemetry (`F123 | 60 FPS | 0x982B3902...`), and the Online modal squeezes auth fields and a Server IP input into a single strip above an empty rooms table.

Before playtest night and server deployment, Edgecase needs to **feel like an actual cyber-arcade fighting game from the first second it opens**:
- A live-arena **Title Screen** with angled cut-corner styling, smooth hover/press animations, and clear mode entry points (`PLAY ONLINE`, `LOCAL VERSUS`, `TRAINING LAB`, `CONTROLS & AUDIO`, `QUIT`, plus `STUDIO LAB` in Studio builds).
- A clean, guided **Account & Online Lobby** flow: a focused centered Sign In / Create Account / Play as Guest gate (with `Quick Sign In` for returning accounts and custom Server IP tucked behind an optional toggle), stylized **Open Games** room cards, and a bold **Pre-Match Ready Room** with fighter loadout cards, color swatches, and glowing `READY` / `START MATCH` actions.
- **Player Color Swatches** available everywhere (Local Versus Setup, Training Lab drawer, and Online Lobby) — plus fixing the projectile color lookup in `app/renderer.cpp` so projectiles always match the player's chosen color slot.
- **Kinetic Combat HUD:** Clean minimal match header (hiding raw dev hex checksums by default), hit-scaled damage card pop/shake + flash, and center-screen animated neon callout splashes (`FIGHT!`, `K.O.!`, `FINAL TWO!`, `LAST LIFE!`, `GAME!`) locked directly to `MatchAudioDirector`.

## 2. Goals, Non-Goals & Anti-Goals

### Goals
1. **Zero new third-party dependencies** — built on SDL3 + OpenGL 3.3 Core + Dear ImGui `v1.91.9b` + our already-embedded `Roboto-Medium` & `Cousine-Regular` TTFs.
2. **Zero changes to `sim/`, `net/`, or `server/`** — simulation determinism, protocol version, and GPU smoke checksum (`chk=0x982B3902D5DF46CE`) stay bit-exact.
3. **Distinct game-client look vs. precision Studio look** — all player-facing screens (Title, Local Setup, Online Gate/Browser/Ready Room, Settings, Pause, Combat HUD, Match Results) use angled cyber-chamfer geometry, motion, and bold typography, while Studio's editor drawers/timelines retain their crisp utilitarian obsidian ergonomics.
4. **Live-arena front-end backdrop** — the real 3D stage, drifting backdrop, and idle-breathing fighters stay alive behind Title, Local Setup, Settings, and Online overlays, updating immediately when the player changes Stage, Fighter, or Color in Local Setup.
5. **Headless unit testability** — all pure front-end navigation rules, HUD hit-pop/shake physics, announcer callout splash timelines, chamfer polygon vertex clamping, and projectile/local color resolution live in `edgecase_app_core` (`app/game_ui_state.{hpp,cpp}`) and are pinned by unit tests in `tests/test_app_helpers.cpp`.
6. **Zero third-party brand terms** anywhere in UI labels, code, comments, or tests.

### Non-Goals
- Stage palette darkening, camera shake, blast-zone KO beams, styled 3D projectiles, and controller rumble (all scoped to **Pass 5.2**).
- Sloped multi-deck stages, slope foot-IK, and stage hazards (scoped to **Pass 5.3**).
- Character slot expansion to 12, signature specials, reflector, and inhale/copy (scoped to **Pass 5.4**).
- Gamepad-only UI focus navigation across ImGui widgets (mouse + keyboard Enter/Esc + standard ImGui nav remain supported; full gamepad menu cursor can be refined later if needed).

### Anti-Goals
- Never break `--smoke-test-frames` (must bypass Title Screen, keep overlays/drawer/telemetry deterministic, and keep `chk=0x982B3902D5DF46CE gl_err=0`).
- Never leak gameplay inputs while a menu, Title Screen, Local Setup, Settings, Online modal, or Pause Menu is open.
- Never leak RAM password buffers (`auth_password` must still be securely wiped immediately on submit, back, or screen exit).
- Never duplicate Controls or Audio UI logic — extract shared blocks used by both Settings and the Lab/Online drawers.
- Never allow Pause or Studio/Lab drawers during an active `SessionMode::OnlineMatch`.

## 3. Approaches Considered

1. **Approach 1 (Selected) — Cyber-Arcade Front-End Layer over Custom `ImDrawList` Chamfer Widgets:**
   - Extend `app/ui_theme.{hpp,cpp}` with two larger embedded `Roboto-Medium` slots (`title` 34px, `hero` 54px), custom `ImDrawList` chamfered containers, `dt`-animated angled `cyber_button` widgets, a geometric `EDGECASE` vector emblem, and shared color swatches.
   - Add pure state/motion logic in `app/game_ui_state.{hpp,cpp}` (`edgecase_app_core`) and front-end screens in `app/game_ui.{hpp,cpp}` (`edgecase_app`), while upgrading `app/online_ui.cpp` and `app/debug_ui.cpp` onto the same cyber-chamfer visual kit.
   - *Why chosen:* Retains Dear ImGui's proven text inputs (login, passwords, chat), HiDPI scaling, and layout while giving every player-facing screen stylized game geometry and smooth motion with zero extra dependencies.
2. **Approach 2 (Rejected) — Standalone Custom OpenGL 2D UI Pipeline for Menus & HUD:**
   - Duplicates text input, clipboard, focus, scrolling, and font atlas layout; huge surface area and playtest risk for marginal visual gain.
3. **Approach 3 (Rejected) — Minimal Reskin Inside Existing Drawer & Online Modal Only:**
   - Leaves friends launching into a dev-style Training Lab drawer rather than a real game front-end.

## 4. Detailed Architecture & Design

### 4.1 Startup & Front-End Screen State Machine (`app/game_ui_state.{hpp,cpp}`)

Define a clean front-end state machine in `edgecase::app`:

```cpp
enum class FrontEndScreen : uint8_t {
    Title = 0,
    LocalSetup = 1,
    Online = 2,
    Settings = 3,
    InMatch = 4,
};

struct FrontEndState {
    FrontEndScreen screen{FrontEndScreen::Title};
    FrontEndScreen settings_return_screen{FrontEndScreen::Title};
    bool pause_menu_open{false};
    bool show_perf_telemetry{false};
    bool show_server_editor{false};  // Online Auth Gate collapsible Server IP toggle
    bool request_quit{false};
    std::array<uint8_t, sim::kMaxPlayers> local_color_slots{0u, 1u, 2u, 3u, 4u, 5u};
};
```

#### Startup Defaults
- **Interactive launch (`smoke_test_frames == 0`):** Both Player Client (`EDGECASE_ENABLE_STUDIO=0`) and Studio (`EDGECASE_ENABLE_STUDIO=1`) boot onto `FrontEndScreen::Title` with `show_lab_drawer = false`, `pause_menu_open = false`, `show_perf_telemetry = false`.
  - If `--server` or `--name` CLI overrides are passed, they still pre-populate `ui.online.config` as before, and `show_server_editor` starts `true` if `--server` was explicitly provided so the user can see their override.
- **Automated GPU smoke test (`smoke_test_frames > 0`):** Immediately sets `ui.frontend.screen = FrontEndScreen::InMatch`, `ui.show_lab_drawer = true`, `ui.frontend.show_perf_telemetry = true` so the existing smoke test runs identically and produces bit-exact `chk=0x982B3902D5DF46CE`.

#### State Transitions (Pure Helper Functions in `app/game_ui_state.cpp`)
- `is_frontend_blocking_gameplay(const FrontEndState& fe, bool online_modal_open) noexcept`: returns `true` whenever `fe.screen != FrontEndScreen::InMatch || fe.pause_menu_open || online_modal_open`.
  - When `true`:
    1. `main.cpp` suppresses keyboard AND gamepad combat inputs (`FrameInputs{}` neutral fed to sim; `live_inputs` ignored for combat) and suppresses `Start` pause toggle.
    2. `main.cpp` feeds neutral `FrameInputs{}` with `DummyBehavior::Stand` (overriding `ui.dummy_cfg` only while on non-`InMatch` screens!) so the live 3D arena fighters behind Title/LocalSetup/Online/Settings stand and breathe calmly with animated backdrop motion instead of attacking or jumping off the stage!
    3. `AudioDirectorContext::modal_open = is_frontend_blocking_gameplay(...)` automatically shifts the adaptive synth soundtrack to `MusicIntensity::Mellow` and suppresses match announcer callouts.
- `open_settings(FrontEndState& fe) noexcept`: stores `settings_return_screen = (fe.screen == FrontEndScreen::Settings) ? fe.settings_return_screen : fe.screen`, sets `fe.screen = FrontEndScreen::Settings`.
- `close_settings(FrontEndState& fe) noexcept`: restores `fe.screen = fe.settings_return_screen`.
- `enter_online_screen(FrontEndState& fe, bool& online_modal_open) noexcept`: sets `fe.screen = FrontEndScreen::Online`, `fe.pause_menu_open = false`, `online_modal_open = true`.
- `leave_online_screen(FrontEndState& fe, bool& online_modal_open) noexcept`: sets `online_modal_open = false`, `fe.screen = FrontEndScreen::Title`.
- **Online Connection Lifecycle on Leaving `Online` (Builder-Check Resolution — Our Call):**
  - `Disconnected`: `Back to Title` / `Esc` wipes `auth_password` and returns to `Title`.
  - `Connecting`: `Cancel` calls `oc.disconnect()` and returns to the Auth Gate; `Back to Title` / `Esc` calls `oc.disconnect()`, wipes `auth_password`, and returns to `Title`.
  - `InBrowser`: `Back to Title` / `Esc` returns to `Title` **while keeping the lightweight browser connection alive** so clicking `PLAY ONLINE` again jumps straight back into `Open Games` without re-authenticating (`PLAY ONLINE` subtitle updates dynamically to `"CONNECTED AS <name> — OPEN BROWSER"`). Because the client is not in a room, no `MatchStart` can arrive in the background; if the server drops while idle outside `Online`, `OnlineClient` transitions cleanly to `Disconnected` without forcing the Online screen open.
  - `InLobby`: `Esc` is intentionally a **no-op** (never silently drops you from a friends' room on an accidental `Esc` press, and prevents launching a local match while seated in a live lobby). Exiting a lobby always uses the explicit **`LEAVE ROOM`** button (which returns to `InBrowser`, one click from `Back to Title` or `Disconnect`).
- **Synchronization rule with `OnlineClient`:**
  - On `MatchStart` (in `sync_online_client_and_session`), transition `ui.frontend.screen = FrontEndScreen::InMatch`, `ui.frontend.pause_menu_open = false`, `ui.online.modal_open = false`, `ui.show_lab_drawer = false`.
  - On mid-match peer disconnect (only when `session.mode() == SessionMode::OnlineMatch`), end the online match, restore local colors, and transition `ui.frontend.screen = FrontEndScreen::Online`, `ui.online.modal_open = true`, `ui.show_lab_drawer = false`.
  - On `"Return to Lobby"` / `"Leave Online Match"`, transition `ui.frontend.screen = FrontEndScreen::Online`, `ui.online.modal_open = true`, `ui.show_lab_drawer = false`.
  - On `"Main Menu"` from Online Match Results, call `end_online_match()` + `leave_room(now_ms)` (returning cleanly to `InBrowser`, never stranded in a lobby), restore local colors, dismiss results, and transition to `FrontEndScreen::Title`. On `"Main Menu"` from Local Match Results, dismiss results, unpause, and transition to `FrontEndScreen::Title`.
- **Hotkeys in `main.cpp`:**
  - `Esc`:
    - If `Settings` -> `close_settings(ui.frontend)` (unless currently capturing a keybind via `input.is_rebinding()`, which `input` cancels first).
    - Else if `LocalSetup` -> return to `Title`.
    - Else if `Online`:
      - If `Disconnected` -> wipe `auth_password` and `leave_online_screen`.
      - Else if `Connecting` -> `oc.disconnect()`, wipe `auth_password`, and `leave_online_screen`.
      - Else if `InBrowser` -> `leave_online_screen` (keeping browser connection alive).
      - Else (`InLobby`) -> no-op (use explicit `LEAVE ROOM` button).
    - Else if `InMatch`:
      - If `SessionMode::OnlineMatch`: toggles `ui.show_lab_drawer` (locked-down Online Match Menu, never pauses!).
      - Else if `session.is_move_preview_active()`: exits move preview (`exit_move_preview`).
      - Else if `ui.show_lab_drawer`: closes `ui.show_lab_drawer` first.
      - Else: toggles `ui.frontend.pause_menu_open` (opening Pause Menu pauses `session`; closing Pause Menu resumes `session`).
  - `F1`: Only active in `InMatch` (`ui.frontend.screen == FrontEndScreen::InMatch && !ui.frontend.pause_menu_open`). Toggles `ui.show_lab_drawer` (Studio/Lab drawer or Online Match Menu).
  - `F2` / Gamepad `Start`: Only active in `InMatch` (non-online). In Player Client / Studio without preview, toggles `pause_menu_open` + `session.set_paused(...)` cleanly; wait — in Studio when `show_lab_drawer` is open (stepping frames `F2`/`F3`/`F4`), `F2` still pauses/resumes without forcing a full-screen Pause Menu popup over the Studio editor! So:
    - `F2` keeps pure pause/resume (respecting Studio frame-stepping workflow!).
    - Gamepad `Start` or `Esc` in `InMatch` (non-online, drawer closed) toggles the stylized Pause Menu (and syncs `session.set_paused(ui.frontend.pause_menu_open)`).
  - `F3` / `F4` / `F5`: Only active in `InMatch` (non-online, `!pause_menu_open`).

### 4.2 Custom Cyber-Chamfer Widget & Typography System (`app/ui_theme_tokens.hpp`, `app/ui_theme.{hpp,cpp}`)

#### Extended Typography Slots (`UiThemeFonts`)
Add two display sizes built from the already-embedded `RobotoMedium_compressed_data` (HiDPI oversampled identically to existing slots):
- `body` (15px RobotoMedium)
- `heading` (17px RobotoMedium)
- `mono` (14px CousineRegular)
- `display` (28px RobotoMedium — fighter damage %, ELO readouts)
- `title` (34px RobotoMedium — screen headers, winner banners, room titles)
- `hero` (52px RobotoMedium — Title wordmark, center-screen kinetic callout splashes)

#### Pure Chamfer Geometry Helper (`app/game_ui_state.{hpp,cpp}`)
```cpp
struct Vec2f { float x{0.0f}; float y{0.0f}; };

struct ChamferPoly {
    std::array<Vec2f, 8> pts{};
    int count{0};
};

[[nodiscard]] ChamferPoly compute_chamfer_polygon(
    float x0, float y0, float x1, float y1,
    float cut_tl, float cut_tr, float cut_br, float cut_bl) noexcept;
```
- Safely clamps each corner cut to `[0.0f, 0.45f * std::min(w, h)]`, emits a convex clockwise polygon (deduplicating zero-cut corners so `count` is `4..8`) ready for `ImDrawList::AddConvexPolyFilled` and `ImDrawList::AddPolyline(..., ImDrawFlags_Closed, thickness)`.

#### Cyber-Arcade `ImDrawList` Primitives (`app/ui_theme.{hpp,cpp}`)
1. **`draw_chamfer_panel(...)`**: Draws an obsidian chamfered plate (`cut_tl = 12px, cut_br = 12px` signature diagonal asymmetry, or configurable), subtle inner top-highlight hairline, crisp outer border, and optional glowing left or top accent rail.
2. **`begin_cyber_panel(id, title, size, fonts, cut)` / `end_cyber_panel()`**: Transparent `BeginChild` backed by `draw_chamfer_panel` on the window draw list so inner Dear ImGui widgets (inputs, combos, scrollables, chat) sit seamlessly inside angled cyber-arcade containers without rectangle bleed.
3. **`cyber_button(label, size, style, fonts, subtitle = nullptr)`**:
   - `enum class CyberButtonStyle : uint8_t { Primary, Secondary, Danger, Success };`
   - Uses `ImGui::InvisibleButton` for rock-solid hit-testing, hover/active state, and keyboard focus.
   - Tracks smooth `dt`-driven hover factor (`hover_t` in `0..1`, ~140 ms rise / 180 ms fall) and press factor (`press_t`) keyed by `ImGuiID` (pruned periodically so map size stays bounded <= 128 entries).
   - Renders chamfered plate (`cut_tr = 10px, cut_bl = 10px`), smooth color & border-glow blend, expanding left neon accent wedge (`3px -> 7px`), subtle `+4px` horizontal label slide on hover, and optional crisp muted subtitle below the main label (e.g. `"PLAY ONLINE"` / `"LOBBIES, RANKED ELO & RELAY"`).
4. **`draw_edgecase_wordmark(dl, pos, fonts, anim_time)`**:
   - Renders a custom geometric vector emblem (angled chamfered diamond-blade chevron in Signal Orange `#FA7A1E` + Warm Amber `#FACC15` core split) beside bold wide-tracked `EDGECASE` lettering in `fonts.hero` with subtle dark drop-shadow and a clean animated amber/orange energy rail beneath.
5. **`draw_color_swatch_row(id_prefix, current_color, editable, out_color, out_changed)`**:
   - Shared 6-color hexagonal/circular swatch picker promoted from `online_ui.cpp` into `ui_theme.{hpp,cpp}` with hover highlight ring and crisp white selection halo, reused across Local Versus Setup, Session Drawer, and Online Ready Room.
6. **`begin_cyber_callout_ribbon(...)`**: Angled parallelogram ribbon renderer used by the center-screen announcer callout splashes.

### 4.3 Player-Facing Screens (`app/game_ui.{hpp,cpp}`)

1. **Title Screen (`FrontEndScreen::Title`):**
   - Full-viewport subtle left-to-right gradient scrim over the live 3D arena (`alpha 0.78` on the left command rail fading to `0.10` on the right so the glowing cyber arena and breathing fighters remain clearly visible on the right!).
   - Left command column (`width ~390px`, vertically centered):
     - `draw_edgecase_wordmark` + `"PLATFORM ARENA COMBAT"` subtitle + compact version badge (`v0.3.0`) + clickable update notice chip if `AutoUpdater` reports an available update.
     - Vertical stack of bold animated `cyber_button` CTAs:
       - **`PLAY ONLINE`** (`Primary`, subtitle `"BROWSE GAMES, LOBBIES & RANKED ELO"`, or dynamically `"CONNECTED AS <name> — OPEN BROWSER"` when already connected in `InBrowser`)
       - **`LOCAL VERSUS`** (`Secondary`, subtitle `"2-6 PLAYERS COUCH OR KEYBOARD"`)
       - **`TRAINING LAB`** (`Secondary`, subtitle `"PRACTICE MOVES & COMBOS VS DUMMY"` — enters `SessionMode::TrainingLab` with `show_lab_drawer = true` so Dummy, DI, Hitbox, Rewind & Color tools are immediately visible; collapsible anytime via `F1` or top-bar `LAB [F1]` button) *(Builder-Check Resolution — Our Call)*
       - *(Studio builds only)* **`STUDIO LAB`** (`Secondary`, subtitle `"STAGE, FIGHTER, ANIM & MUSIC EDITORS"` — enters `SessionMode::TrainingLab` with `show_lab_drawer = true` and sets a one-shot flag `ui.studio_expand_content_header = true` to auto-open `"Content Studio"`) *(Builder-Check Resolution — Our Call)*
       - **`CONTROLS & AUDIO`** (`Secondary`, subtitle `"KEYBINDS, GAMEPADS, VOLUME & DISPLAY"`)
       - **`QUIT`** (`Danger`, compact height)
   - Bottom-right subtle hint pill: `"LIVE ARENA  |  SELECT A MODE TO BEGIN"`.

2. **Local Versus Setup Screen (`FrontEndScreen::LocalSetup`):**
   - Centered cyber-chamfer layout (`max 1040×640`) over the live 3D arena (dim scrim `alpha 0.56` so the live stage preview stays readable behind it!).
   - **Header bar:** `LOCAL VERSUS` (`title` font) + `BACK` ghost/chamfer button.
   - **Match Rules Strip:**
     - **Stage Selector:** Horizontal wrap of chamfered stage pills for all `sim::kStageCount` stages — clicking a stage immediately calls `session.set_stage(...)` + refreshes the idle backdrop arena so players preview the stage live behind the menu!
     - **Players (`2`..`6`)** segmented toggle pills + **Stocks (`Inf`, `2`, `3`, `4`, `5`, `6`, `8`)** quick pills/stepper.
   - **Player Loadout Grid** (`ui.local_player_count` cards, 2 or 3 columns):
     - Each card has a thick top/left glow bar in `player_accent_color(ui.local_color_slots[p])`.
     - Displays **`PLAYER <p+1>`**, Fighter dropdown (all `sim::kCharacterCount` slots; changing updates `session.set_player_character(p, ...)` immediately!), **6-Color Swatch Row** (updates `ui.local_color_slots[p]` + `ui.highlights.player_color_slots[p]` + `ui.online.presentation.color_slots[p]` immediately!), Input Source dropdown (`Keyboard`, `Gamepad 0..5`, `None`) + `Tap Jump` checkbox.
     - Bottom status note if fewer than 2 players have an input device assigned (gentle amber reminder, never blocks launch so keyboard-testing still works).
   - **Footer CTA:** Giant centered Signal Orange **`FIGHT!`** cyber-chamfer button -> applies `local_color_slots`, configures local inputs (respecting manually edited slots!), resets `SessionMode::LocalVersus`, sets `FrontEndScreen::InMatch`, `show_lab_drawer = false`, unpauses!

3. **Controls & Audio Settings Modal (`FrontEndScreen::Settings`):**
   - Centered cyber-chamfer modal (`max 920×620`) with a sleek 2-tab bar:
     - **`DISPLAY & AUDIO`:** VSync, Smooth Interp (120Hz+), Visual FX, **`Show Perf Telemetry`** (`ui.frontend.show_perf_telemetry`), shared `draw_audio_controls_block(audio, ui)`, and Version / `Check for Updates` status block.
     - **`CONTROLS & INPUTS`:** Shared `draw_controls_editor_block(input, ui)` (Per-player Keyboard & Gamepad live rebind, presets, deadzone, invert Y, D-Pad, Tap Jump, Reset).
   - Footer **`BACK`** chamfer button restores `ui.frontend.settings_return_screen`.

4. **In-Match Pause Overlay (`ui.frontend.pause_menu_open` in `InMatch`, non-online only):**
   - Centered compact cyber-chamfer panel (`380px` wide) over dimmed arena:
     - **`PAUSED`** (`title` font) + current Mode & Stage badge.
     - **`RESUME`** (`Primary`)
     - **`REMATCH`** (`Secondary` — resets current match)
     - **`MATCH SETUP`** (`Secondary`, shown in LocalVersus — jumps to `LocalSetup`)
     - **`CONTROLS & AUDIO`** (`Secondary` — opens `Settings`, returning cleanly to `InMatch` with pause preserved!)
     - **`TRAINING / LAB TOOLS`** *(Player Client, in TrainingLab or LocalVersus)* / **`STUDIO / LAB DRAWER`** *(Studio builds)* (`Secondary` — closes Pause Menu, unpauses, and opens `ui.show_lab_drawer = true`, guaranteeing full discoverability of Dummy/Rewind/Overlays/Colors in both builds!) *(Builder-Check Resolution — Our Call)*
     - **`MAIN MENU`** (`Danger` — exits preview, unpauses, returns to `FrontEndScreen::Title`)

### 4.4 Overhauled Step-by-Step Online Account & Lobby UX (`app/online_ui.cpp`)

Replace the cramped all-in-one Online modal with **3 distinct, clean cyber-chamfer views** driven by `OnlineClientState`:

1. **View 0 — Focused Auth Gate (`Disconnected` or `Connecting`):**
   - Centered chamfered card (`width ~520px`) instead of a 1040px empty browser table!
   - Header: `EDGECASE ONLINE` emblem badge + version chip + `Check Updates` + `BACK` button.
   - Update / Protocol-Mismatch banner & Error status banner appear right below the header when active.
   - If `Connecting`: centered connecting indicator (`Connecting to <server>...`) + `Cancel` danger button.
   - If `Disconnected`:
     - **Returning player fast-path:** When `has_saved_token_for_server(ui.online.config, saved_tok)` is true, display a prominent glowing **`QUICK SIGN IN  —  <username>`** `Primary` cyber-button at the top, followed by a subtle `"OR SIGN IN / SWITCH ACCOUNT"` divider.
     - Clean 3-pill mode switcher: **`Sign In`** | **`Create Account`** | **`Play as Guest`**.
     - Generously spaced vertical form inputs (Username + Password with Enter-to-submit, or Guest Name with Enter-to-submit) + full-width `cyber_button` (`SIGN IN` / `CREATE ACCOUNT` / `CONNECT AS GUEST`).
     - **Tucked Server Row:** Compact muted row at bottom: `Server: <address>` + small `[Change]` button. Clicking toggles `ui.frontend.show_server_editor`, revealing the `Server` text input + `Default` reset button.
2. **View 1 — Online Hub (`InBrowser`):**
   - Top angled **Identity & Navigation Bar**: Player Name (`heading`), ELO / GUEST pill, `ONLINE <ms>` pill, `Sign Out`, `Disconnect`, `Check Updates`, `BACK TO TITLE`.
   - Stylized tab pills: **`OPEN GAMES`** | **`LEADERBOARD`** | **`PROFILE & HISTORY`**.
   - **`OPEN GAMES` Left Pane — Stylized Room Cards:**
     - Replaces the cramped 7-column `ImGui::BeginTable` with scrollable chamfered room cards (`height ~74px` each):
       - Left vertical accent strip: Signal Orange (`Ranked`), Amber (`In Match`), Graphite (`Casual`).
       - Row 1: `[LOCK]` badge (if passworded) + bold Room Name (`heading`) + `RANKED` / `CASUAL` pill + right-aligned visual **Player Pips** (`● ● ○ ○  2/4`) + `OPEN` / `IN MATCH` pill.
       - Row 2: `Host: <name>  |  Stage: <stage>` + `RULES SYNCED` / `RULES DIFF` badge + right-aligned direct **`JOIN`** button (clicking a passworded room opens a clean inline password prompt strip right on that card or footer!).
     - Clean empty-state callout when no rooms exist (`"No open games yet — host one on the right!"`).
   - **`OPEN GAMES` Right Pane — Host New Game Card:**
     - Angled chamfer container with Room Name, optional Password, Stage, Stocks, Max Players, Input Delay, Ranked toggle, Default Online Rules toggle.
     - Raw `Rules CHK: 0x...` hex line is hidden unless `ui.frontend.show_perf_telemetry` is enabled or custom rules are active (`!use_default_online_rules`).
     - Full-width Signal Orange **`CREATE GAME`** `cyber_button`.
   - **`LEADERBOARD` & `PROFILE & HISTORY`:** Kept functionally intact, wrapped in cyber-chamfer panels with crisp header styling and podium rank highlights (`#1` Amber, `#2/#3` Orange).
3. **View 2 — Pre-Match Ready Room (`InLobby`):**
   - Top chamfered **Room Header Card**: Room Name (`title` font), `HOST` / `MEMBER`, `RANKED (ELO)` / `CASUAL`, `RULES SYNCED` / `MISMATCH`, plus clean inline Host Rules controls (or read-only summary bar for members).
   - Left 62% **Angled Fighter Loadout Cards** (`room.max_players` stacked cards):
     - Each occupied slot renders as a chamfered card with a `4px` glowing left accent bar in `player_accent_color(m.color_slot)`.
     - Row 1: `P<n>  <Name>` (`heading` in accent color) + `HOST` / `ELO` / `PING` badges + right-aligned prominent **`READY`** (Emerald) / **`WAITING`** (Muted) / **`VIEWING RESULTS`** (Amber) pill.
     - Row 2: If `is_me`, inline Fighter combo + shared `draw_color_swatch_row` (updates & persists preferred character/color immediately); otherwise `"Fighter: <name>"`.
     - Unoccupied slots render as muted recessed chamfer cards (`P<n>  —  OPEN SLOT`).
   - Right 38% **Lobby Chat Card**: Obsidian chat log + styled input + `Send`.
   - Bottom **Action Bar**: Oversized glowing **`READY UP` / `READY!`** (`Success` when ready, `Primary` when not ready) or Host **`START MATCH`** (`Primary`, disabled with clear reason hint until ready) + **`LEAVE ROOM`** (`Danger`).
4. **Match Results Overlay (`draw_match_results_overlay`):**
   - Upgraded with chamfered frame, bold `title` winner headline, and an added **`MAIN MENU`** button (both Local & Online) alongside `Rematch` / `Return to Lobby` / `Leave Room`.
   - Uses `ui.highlights.player_color_slots` / `ui.online.presentation.color_slots` consistently for both Local and Online standings!

### 4.5 Kinetic In-Game Combat HUD & Projectile Color Fix (`app/game_ui_state.{hpp,cpp}`, `app/debug_ui.cpp`, `app/renderer.cpp`)

1. **Minimal Match Header (Top-Left):**
   - Default (`!ui.frontend.show_perf_telemetry`): Sleek chamfered pill showing `EDGECASE` emblem, Mode & Stage (`LOCAL VERSUS  /  ARENA`), Online Ping pill (when online), `PAUSED` / `WAITING FOR PEERS` / `PREVIEW` badge when active, and compact clickable action pills: **`MENU [ESC]`** (always; toggles Online Match Menu when online or Pause Menu locally) plus **`LAB [F1]`** (in Training Lab on Player Client) or **`STUDIO [F1]`** (in Studio builds) to toggle the right-side drawer in one click! Hides raw `F1234 | 60 FPS | 0x...` hex telemetry!
   - Telemetry mode (`ui.frontend.show_perf_telemetry == true`, always true in `--smoke-test-frames`): Appends the monospace `F<frame> | <fps> FPS | 0x<chk>` and rollback stats readout identically to prior builds.

2. **Kinetic Fighter HUD Cards (`HudImpactTracker` in `app/game_ui_state.{hpp,cpp}`):**
   - Pure state struct tracking per-player (`kMaxPlayers`) HUD feedback:
     ```cpp
     struct HudFighterImpact {
         float prev_damage{0.0f};
         uint8_t prev_stocks{0u};
         uint8_t prev_active{0u};
         bool initialized{false};
         float hit_flash{0.0f};     // 0..1 white/red flash
         float ko_flash{0.0f};      // 0..1 crimson KO pulse
         float pop_amount{0.0f};    // 0..1 damage text scale bump (up to +32%)
         float shake_amp{0.0f};     // pixels (decays smoothly to 0)
         float shake_phase{0.0f};   // radians
     };
     ```
   - `HudImpactTracker::observe(const sim::GameState& state, uint8_t player_count)`:
     - On frame rewind / match reset (`state.frame == 0u` or `state.frame < last_frame_`), resets baselines cleanly with zero false flash.
     - When `dmg > prev_damage + 0.05f`: computes `intensity = std::clamp(0.30f + (dmg - prev_damage) * 0.045f, 0.30f, 1.0f)`, boosts `hit_flash`, `pop_amount`, and `shake_amp` (`3.0f + intensity * 8.5f`).
     - When stock decreases or active drops `1 -> 0`: sets `ko_flash = 1.0f`, `shake_amp = std::max(shake_amp, 12.0f)`.
   - `HudImpactTracker::tick(float dt)`: exponentially decays `hit_flash` (~0.24s), `ko_flash` (~0.45s), `pop_amount` (~0.26s), `shake_amp` (~0.25s), and advances `shake_phase` (`56 rad/s`), computing deterministic `(offset_x, offset_y)` jitter.
   - **Visual upgrade:** Each HUD card draws as a chamfered obsidian plate offset by `(offset_x, offset_y)` with a `3.5px` top player-color strip, subtle accent top gradient wash, animated white/crimson impact flash tint, pop-scaled damage % (`28px * (1 + 0.32 * pop_amount)`) with dark shadow, crisp diamond/circle stock pips in player color, and flush shield bar.

3. **Center-Screen Kinetic Announcer Callout Splashes (`CalloutSplashState` in `app/game_ui_state.{hpp,cpp}`):**
   - Pure state + timeline evaluator in `edgecase_app_core`:
     - `trigger(AnnouncerCue cue)` sets `active = true`, `cue`, `elapsed = 0.0f`, `duration` (`1.05s` Fight, `1.15s` KO, `1.45s` FinalTwo/LastStock, `1.65s` Game).
     - `tick(float dt)` advances `elapsed` and deactivates when `elapsed >= duration`.
     - `clear()` stops immediately on screen change or match reset.
     - `sample()` returns `CalloutSplashSample{active, text, accent_color, alpha, text_scale, ribbon_expand, slide_x}`:
       - `text` uses `announcer_cue_label(cue)` (`"FIGHT!"`, `"K.O.!"`, `"FINAL TWO!"`, `"LAST LIFE!"`, `"GAME!"`) — single source of truth!
       - Slam-in ease-out overshoot (`0..12%`), gentle drift hold (`12..78%`), crisp fade/slide exit (`78..100%`).
   - Wired in `main.cpp` right after `audio_director.update(...)`:
     - If `audio_director.fired_announcer_this_update() && ui.frontend.screen == FrontEndScreen::InMatch && smoke_test_frames == 0`: calls `ui.callout_splash.trigger(audio_director.last_announcer_fired())`.
     - Rendered on `ImGui::GetForegroundDrawList()` inside `draw_callout_splash_overlay` (non-blocking, zero input interference).

4. **Local Color Sync & Projectile Color Fix:**
   - Pure helper `resolve_projectile_color_slot(int8_t owner, const std::array<uint8_t, sim::kMaxPlayers>& color_slots) noexcept` in `app/game_ui_state.hpp` (bounds-checked and modulo `kMaxPlayers`).
   - Update `app/renderer.cpp:2843–2844` to call `resolve_projectile_color_slot(proj.owner, highlights.player_color_slots)` so projectiles always render in the owner's chosen color swatch!
   - Whenever `session.mode() != SessionMode::OnlineMatch`, keep `ui.highlights.player_color_slots = ui.frontend.local_color_slots` and `ui.online.presentation.color_slots = ui.frontend.local_color_slots` (and add compact 6-color swatches right beside each player's Fighter combo inside the Session Drawer in `app/debug_ui.cpp`!).

### 4.6 What Is Left to the Builder
- Exact pixel paddings, drop-shadow offsets, and hover color lerp rates inside `ui_theme.cpp` and `game_ui.cpp` (staying faithful to Edgecase's Obsidian/Graphite + Signal Orange/Warm Amber palette and WCAG AA contrast ratios).
- Exact breakdown of helper functions inside `app/game_ui.cpp` and `app/online_ui.cpp` to keep functions clean and maintainable.
- Unit test case structure in `tests/test_app_helpers.cpp` covering every pure helper in `app/game_ui_state.{hpp,cpp}`.

## 5. Verification Plan
1. Strict TDD (`tests/test_app_helpers.cpp`) covering:
   - `FrontEndState` transitions (`Title <-> LocalSetup`, `Title <-> Online`, `Settings` return-screen preservation, `is_frontend_blocking_gameplay` across all screens + Pause).
   - `compute_chamfer_polygon` corner clamping, deduplication, and non-self-intersection on tiny/zero-cut/normal rects.
   - `HudImpactTracker` damage-delta scaling, KO flash & shake trigger, smooth exponential decay to zero, and rewind/reset suppression (no false flash on frame 0 or rollback rewind).
   - `CalloutSplashState` exact text labels (`"FIGHT!"`, `"K.O.!"`, `"FINAL TWO!"`, `"LAST LIFE!"`, `"GAME!"`), slam-in overshoot, hold, and clean expiry.
   - `resolve_projectile_color_slot` bounds safety and custom color slot mapping.
2. Full 4-config zero-warning build & test gate:
   - `Debug STUDIO=ON` + CTest
   - `Release STUDIO=ON` + CTest + GPU smoke (`--smoke-test-frames 60`, verifying `chk=0x982B3902D5DF46CE gl_err=0`)
   - `Release STUDIO=OFF` (Player Client)
   - `Release APP=OFF` (Server-only)
3. Clean `SIM_NET_UNTOUCHED` check (`git diff main -- sim/ net/ server/` empty) and `APP_BRAND_CLEAN_ZERO_HITS` scan.
4. Fresh `pro` whole-branch code review + ONE TDD fix pass before merge.

# Edgecase Milestone 2.2c — UI Design System, Typography & Studio/HUD Visual Overhaul

**Date:** 2026-12-21
**Status:** Ready for Approval (Builder-Checked)
**Scope:** Neutral black/gray + orange/amber visual design system (`docs/design-guide.md`), build-time embedded TTF typography (`Roboto-Medium` & `Cousine-Regular`), reusable ImGui UI component layer (`app/ui_theme`), visual hierarchy overhaul of the Animation Studio, Content Studio, Player Menus, and Match HUD, plus neutral Obsidian viewport backdrop harmony.

---

## 1. Intent & Why

Edgecase's gameplay core, 19-bone Animation Studio, and Studio/Player separation are solid, but the entire UI currently reads as flat, monochrome slate-blue Dear ImGui boilerplate:
- Everything renders in ImGui's single 13px bitmap font (`ProggyClean`), giving zero typographic hierarchy between section headers, body labels, monospace frame readouts, and Match HUD damage percentages.
- Every surface shares one washed-out blue-gray tone, unthemed tabs fall back to default ImGui tint, and every action (`Play`, `Save`, `Clone`, `Reset`, `Delete`, `Exit`) is an identical flat button.
- Controls stack directly onto raw drawers with 1px lines instead of elevated spatial cards, bone XYZ fields lack RGB axis color linkage to the 3D gizmo rings, and the Match HUD uses pipe-delimited plain text and ASCII `*` stocks.

Establishing a crisp, reusable **Obsidian & Graphite + Signal Orange / Warm Amber** design guide and component layer now immediately elevates the Animation Studio and Match HUD while giving **Phase 3 (Online Lobby, Server Browser, Accounts & Leaderboard)** a clean, consistent UI kit from day one—without over-engineering a custom widget framework.

---

## 2. Goals, Non-Goals & Anti-Goals

### Goals
1. **Living Design Guide (`docs/design-guide.md`):** Document the exact color tokens, 4-tier neutral surface elevation ramp, semantic accent roles, typography scale, spacing/rounding rules, button hierarchy, card grouping rules, and Phase 3 reuse guidelines.
2. **Centralized Theme & Component Kit (`app/ui_theme.hpp/.cpp`):** Define all color tokens, font slots (`Body`, `Heading`, `Mono`, `Display`), global Dear ImGui `v1.91.9b` styling (including native `ImGuiCol_TabSelectedOverline`), and lightweight reusable UI primitives (`begin_card`/`end_card`, `section_label`, `primary_button`, `danger_button`, `ghost_button`, `toggle_pill`, `badge_pill`, `status_banner`, `axis_drag_float`, scoped font helpers).
3. **Zero-Dependency Embedded TTF Typography:** Compress and embed `Roboto-Medium.ttf` and `Cousine-Regular.ttf` directly from the existing FetchContent `${imgui_SOURCE_DIR}/misc/fonts/` at build time via Dear ImGui's `binary_to_compressed_c.cpp`, so crisp multi-size fonts work from any working directory on both Windows and Linux with zero external runtime assets.
4. **3-Layer Visual Overhaul:**
   - **Animation Studio:** Card-grouped right inspector, RGB-tagged `X`/`Y`/`Z` bone rotation & offset rows matching the 3D gizmo, two-row color-coded bottom timeline with Signal Orange playhead, Warm Amber selected keyframe diamond, Obsidian track/graph canvases, and proper `ImDrawList` clip rects on the Bezier curve graph & hitbox track.
   - **Content Studio & Player Menus:** Styled orange-overlined tabs, elevated cards per section, semantic button hierarchy (`Primary` Orange Save, `Secondary` Graphite Clone/Load, `Danger` Crimson Reset/Remove), and a clean, lean Player Client menu when compiled with `-DEDGECASE_BUILD_STUDIO=OFF`.
   - **Match HUD & Arena Backdrop Harmony:** Compact Obsidian pill top bar with Signal Orange brand badge and colored status pills; redesigned bottom fighter cards with top accent bar, `Display 28px` bold damage `%`, vector circle stock pips (replacing `*`), and sleek rounded shield bar; neutral Obsidian `#0B0C0E` OpenGL clear color & graphite background grid matching the UI.

### Non-Goals
- **No `sim/` or `net/` changes:** Zero simulation, physics, animation math, or rollback changes.
- **No custom retained-mode UI framework:** Stay on Dear ImGui `v1.91.9b` standard controls enhanced with clean style scoping and `ImDrawList` accents (e.g., stock pips, timeline track, Bezier graph, 2D rig picker).
- **No new external dependencies or icon font packs:** Rely exclusively on `Roboto-Medium.ttf` and `Cousine-Regular.ttf` already present in `imgui-src/misc/fonts` plus simple geometric vector shapes (`ImDrawList`) where icons help (e.g., stock pips, keyframe diamonds, playhead triangle).
- **No fighter/stage 3D art direction pass yet:** Keep the Option A Faceted Telemetry Mannequin, player accent palette, and hitbox/hurtbox readability intact (only harmonize the arena background clear color & grid from cool navy to neutral obsidian/graphite).

### Anti-Goals
- Do NOT break `-DEDGECASE_BUILD_STUDIO=OFF` (0 warnings, no Studio symbols leaked into the player client).
- Do NOT alter `--smoke-test-frames 60` simulation determinism (must remain bit-exact `chk=0x982B3902D5DF46CE`, `gl_err=0`, `desyncs=0`).
- Do NOT introduce working-directory-dependent font file paths that break if `edgecase_app` is launched from outside the repo root.
- Do NOT create visual clutter or rainbow overload: neutral blacks/grays carry ~85% of pixels; Orange/Amber own hierarchy and selection; semantic accents appear only where they encode meaning.

---

## 3. Global Constraints

- `sim/` and `net/` remain completely untouched (`sim/` stays `HYGIENE_CLEAN`).
- Both `-DEDGECASE_BUILD_STUDIO=ON` and `-DEDGECASE_BUILD_STUDIO=OFF` compile with **0 warnings** under MSVC `/W4 /permissive- /utf-8` and remain portable C++20 / SDL3 / OpenGL 3.3 Core for Linux GCC/Clang `-Wall -Wextra -Wpedantic`.
- `app/ui_theme.hpp/.cpp` lives in the `edgecase_app` target (or a shared pure-ImGui helper compiled into `edgecase_app`) while pure color/contrast math helpers (no ImGui/GL required) stay testable via `edgecase_app_helpers_tests` in `edgecase_app_core`.
- **HiDPI-safe font crispness (builder-settled call):** Add `SDL_WINDOW_HIGH_PIXEL_DENSITY` to `win_flags` in `app/main.cpp` and drive font oversampling from `SDL_GetWindowPixelDensity(window)` (clamped to `[1.0f, 2.5f]`, fallback `1.0f` during headless `--smoke-test-frames`). Rasterize fonts at `base_px * pixel_density` and set `io.FontGlobalScale = 1.0f / pixel_density`. On Windows Per-Monitor-V2 (`pixel_density == 1.0f`), glyphs rasterize 1:1 on physical pixels with zero downsampling blur; on Wayland/macOS Retina (`pixel_density == 2.0f`), glyphs oversample cleanly to the physical backbuffer while preserving `1280×720` logical panel sizing.

---

## 4. Approaches Considered

1. **Approach 1 (Selected): Lightweight Design System + Build-Time Embedded TTF Typography + Reusable ImGui Primitives (`app/ui_theme` + `docs/design-guide.md`)**
   - Centralizes tokens, 4-size typography, and lightweight card/button/axis helpers in one module and applies them across Animation Studio, Content Studio, Player Menus, and Match HUD.
   - *Why chosen:* Delivers immediate contrast, spacing, and visual hierarchy improvements without over-engineering, and gives Phase 3's multiplayer screens a ready-to-use UI kit.
2. **Approach 2 (Rejected): Palette & Single-Font Reskin Only**
   - Only recolors `apply_telemetry_imgui_style()` and swaps the single default font.
   - *Why rejected:* Leaves flat ungrouped layouts, identical button roles, untagged XYZ controls, and ASCII `*` HUD untouched—still feels like default boilerplate.
3. **Approach 3 (Rejected): Custom Owner-Drawn Widget Framework**
   - Replaces ImGui sliders/combos/buttons with custom retained/drawn widgets and icon sheets.
   - *Why rejected:* Unnecessary complexity that delays Phase 3 multiplayer.

---

## 5. Architecture & Detailed Design

### 5.1 Design Tokens (`docs/design-guide.md` & `app/ui_theme.hpp`)

All UI colors derive from one canonical neutral + orange/amber palette (expressed as normalized sRGB RGBA `UiColor` / `ImVec4` and `IM_COL32` helpers):

| Role | Token | Hex | Usage |
|---|---|---|---|
| Void Backdrop | `kBgVoid` | `#0B0C0E` | Arena clear color, recessed timeline/graph canvas |
| Panel Surface | `kBgPanel` | `#121417` | Main drawer, bottom timeline shell, HUD cards (92–95% alpha) |
| Elevated Card | `kBgCard` | `#1A1D22` | Grouped inspector/menu cards (`ChildBg`), inactive tabs |
| Recessed Input | `kBgInput` | `#0F1115` | `DragFloat`, sliders, combos, text inputs |
| Subtle Border | `kBorderSubtle` | `#272B33` | Card outlines, dividers, subtle input frames |
| Strong Border | `kBorderStrong` | `#3A404C` | Hovered borders, active focus frames, ruler ticks |
| Primary Text | `kTextPrimary` | `#F3F4F6` | Labels, values, active tab text (≥ 14:1 on Panel/Card) |
| Secondary Text | `kTextSecondary` | `#B0B7C3` | Section headers, secondary metadata (≥ 7:1 on Panel/Card) |
| Muted Text | `kTextMuted` | `#828B9B` | Keyboard hints, disabled states, minor grid ticks (4.92–5.70:1 AA on Void/Panel/Card) |
| Primary Accent | `kAccentOrange` | `#FA7A1E` | Primary CTA (`Save`, active `Play`), active tab overline, playhead needle |
| Accent Hover | `kAccentOrangeHover` | `#FB923C` | Hovered primary button / slider grab |
| Accent Active | `kAccentOrangeActive` | `#EA580C` | Pressed primary button |
| Selection Highlight | `kAccentAmber` | `#FACC15` | Selected keyframe diamond, selected 2D/3D bone, warning/paused badge |
| Success | `kStatusSuccess` | `#22C55E` | Save confirmation banner, 0-desync net badge |
| Danger | `kStatusDanger` | `#F25050` | `Delete` / `-Key` / `Reset` buttons, high-damage `>= 100%`, desync alert (4.86:1 on Card) |
| Axis X / Y / Z | `kAxisX / Y / Z` | `#F25050` / `#22C55E` / `#3B82F6` | Color chips on `Rot X/Y/Z` & `Offset X/Y/Z` matching 3D gizmo rings |
| Onion Prev / Next | `kOnionPrev / Next` | `#22D3EE` / `#F472B6` | Unchanged from 3D onion skins for 1:1 visual parity |

*Verified WCAG contrast guarantees (builder-settled token calibration):* Primary (`#F3F4F6`, 15.35:1), Secondary (`#B0B7C3`, 8.37:1), and Muted (`#828B9B`, 4.92–5.70:1) text all exceed WCAG AA (`>= 4.5:1`) on `kBgVoid`, `kBgPanel`, `kBgCard`, and `kBgInput`. Dark text (`#0B0C0E`) on `kAccentOrange` (`#FA7A1E`, 7.33:1), `kAccentOrangeHover` (`#FB923C`, 8.65:1), and `kAccentAmber` (`#FACC15`, 12.78:1) exceeds `>= 7.0:1` AAA (`kAccentOrangeActive` `#EA580C` is `5.50:1` AA). `kStatusSuccess` (`7.42:1`) and `kStatusDanger` (`4.86:1`) exceed `>= 4.5:1` on `kBgCard`.

### 5.2 Typography Scale & Build-Time Font Embedding

- **Build-time generator (`CMakeLists.txt`):**
  - Inside `if(EDGECASE_BUILD_APP)`, compile a lightweight host utility executable `edgecase_bin2c` from `${imgui_SOURCE_DIR}/misc/fonts/binary_to_compressed_c.cpp` (without `edgecase_warnings`, as it is third-party ImGui code).
  - Add two `add_custom_command` rules generating into `${CMAKE_CURRENT_BINARY_DIR}/generated/`:
    - `roboto_medium_font.inl` (`-u8` symbol `RobotoMedium` from `${imgui_SOURCE_DIR}/misc/fonts/Roboto-Medium.ttf`)
    - `cousine_regular_font.inl` (`-u8` symbol `CousineRegular` from `${imgui_SOURCE_DIR}/misc/fonts/Cousine-Regular.ttf`)
  - Include `${CMAKE_CURRENT_BINARY_DIR}/generated` on `edgecase_app` and add the two generated `.inl` paths to `edgecase_app`'s source list so MSBuild/Ninja/Make track build order automatically.
  - *Builder note:* Works identically for both `EDGECASE_BUILD_STUDIO=ON` and `EDGECASE_BUILD_STUDIO=OFF` (no extra deps, no git bloat, zero runtime file-lookup failure!).
- **4-Slot Font Hierarchy (`UiThemeFonts`):**
  - `body`: `Roboto-Medium` at `15.0f` px (default active font for all labels, buttons, menus)
  - `heading`: `Roboto-Medium` at `17.0f` px (card titles, drawer section headers, fighter names)
  - `mono`: `Cousine-Regular` at `13.5f` px (frame counters, checksums, degree/offset numeric readouts, ruler labels, Bezier `P1/P2` readout)
  - `display`: `Roboto-Medium` at `28.0f` px (Match HUD damage `%` readout)
  - Fallback safety: If any `AddFontFromMemoryCompressedTTF` call returns `nullptr`, fall back to `io.Fonts->AddFontDefault()` so `UiThemeFonts` pointers are always safe (and scoped font helpers no-op cleanly if `font == nullptr`).

### 5.3 Spacing, Radii & Reusable ImGui Primitives (`app/ui_theme.hpp/.cpp`)

- **Geometry & Rhythm:**
  - `WindowRounding = 6.0f`, `ChildRounding = 6.0f`, `FrameRounding = 4.0f`, `GrabRounding = 4.0f`, `TabRounding = 4.0f`, `PopupRounding = 5.0f`.
  - `WindowPadding = (12, 10)`, `FramePadding = (8, 5)`, `ItemSpacing = (8, 6)`, `ItemInnerSpacing = (6, 4)`, `ScrollbarSize = 11.0f`.
  - `TabBarOverlineSize = 2.5f`, `SeparatorTextBorderSize = 1.0f`.
  - `ImGuiCol_TabSelectedOverline = kAccentOrange`, `ImGuiCol_TabSelected = kBgCard`, `ImGuiCol_Tab = kBgPanel`, `ImGuiCol_TabHovered = #262A33`.
- **Reusable Component Helpers (`namespace edgecase::app::ui`):**
  - `struct UiThemeFonts { ImFont* body{nullptr}; ImFont* heading{nullptr}; ImFont* mono{nullptr}; ImFont* display{nullptr}; };`
  - `void apply_edgecase_theme(UiThemeFonts& out_fonts, float dpi_scale = 1.0f);`
  - `struct ScopedFont` (RAII `PushFont`/`PopFont` that safely skips null fonts).
  - `bool begin_card(const char* id, const char* title = nullptr);` / `void end_card();`:
    - Uses `ImGui::BeginChild(id, ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY)` with elevated `kBgCard`, subtle `kBorderSubtle`, comfortable inner padding, and an optional uppercase/muted or amber-accented title header bar!
  - `void section_label(const char* text);` — muted uppercase-style secondary label with tidy top/bottom breathing room (replaces raw `ImGui::Separator()` walls).
  - `bool primary_button(const char* label, ImVec2 size = ImVec2(0, 0), bool small = false);` — Signal Orange fill with high-contrast dark obsidian text (`#0B0C0E`) for primary actions (`Save Fighter JSON`, `Save Stage JSON`, `Enter Animation Studio`).
  - `bool danger_button(const char* label, ImVec2 size = ImVec2(0, 0), bool small = false);` — Muted dark-crimson surface (`#3B181C`) with crimson border & bright red/warm text, turning vibrant Crimson on hover (`Reset`, `-Key`, `- Remove`, `Reset All`).
  - `bool ghost_button(const char* label, ImVec2 size = ImVec2(0, 0), bool small = false);` — Transparent/subtle framed utility button (`Refresh`, `Copy C++`, `Exit (F2)`).
  - `bool toggle_pill(const char* label, bool active, bool small = true);` — Pill button with Signal Orange fill + dark text when active, recessed graphite when inactive (`0.25x / 0.5x / 1x`, `Play / Pause`, camera presets `3/4 / Side 2D / Front`, `Onion Skin`, `Mirror`).
  - `void badge_pill(const char* text, ImVec4 bg, ImVec4 fg);` — Inline rounded status tag drawn cleanly on `ImDrawList` (`EDGECASE`, `STUDIO`, `PAUSED`, `ANIM STUDIO`, `NET 80ms`).
  - `void status_banner(const std::string& msg);` — Left-accented card strip (Emerald for normal save/ok messages, Crimson if message contains `"Failed"`).
  - `bool axis_drag_float(const char* id, const char* axis_tag, ImVec4 axis_color, float* v, float speed, float vmin, float vmax, const char* fmt);` — Renders a crisp 18px colored `X` / `Y` / `Z` chip (Red/Green/Blue) flush beside a recessed monospace `DragFloat`!

### 5.4 Rollout Across All 3 UI Layers

1. **Animation Studio (`app/anim_editor_ui.cpp`):**
   - **Right Inspector:** Organized into 4 clean elevated cards (`begin_card`/`end_card`):
     1. *Clip & Target* (Fighter combo, `Moves` / `Core States` pill switcher, Clip dropdown, `Save Fighter JSON` primary orange button + `Reset Clip` danger button + `Copy C++` ghost button).
     2. *Clone to Custom* (1-click `-> C1`, `-> C2`, `-> C3` compact row).
     3. *Viewport & Rig* (Camera presets `3/4`, `Side 2D`, `Front` as compact pills, `Onion` / `Hitboxes` / `Dummy` toggle pills, clickable 2D humanoid rig silhouette upgraded to Obsidian canvas + Warm Amber selected bone + Signal Orange keyed bones + crisp L/R headers).
     4. *Bone Transform* (Selected bone heading in Warm Amber + mirror indicator + `Mirror L↔R` toggle + `Zero Bone` ghost button, followed by Red/Green/Blue `axis_drag_float` rows for `Rot X/Y/Z` and `Offset X/Y/Z` in `Mono` font).
   - **Bottom Timeline (`~256px` height):**
     - Obsidian `#121417` shell with 1px `#272B33` top border.
     - **Row 1:** Transport group (`|<<`, `< Key`, `-1f`, Signal Orange active `Play/Pause`, `+1f`, `Key >`), Speed pills (`0.25x`, `0.5x`, `1x`), `Loop` / `ClipLoop` checkboxes, `Mono` frame counter pill `F 00 / 30`, right-aligned `Exit (F2)` ghost button.
     - **Row 2:** Keyframe tools (`+Key` accent-tinted, `-Key` danger, `Dup`), Pose clipboard (`Copy`, `Paste`, `Paste Mir`), `Undo` / `Redo` — with proper `BeginDisabled()` when inapplicable (also cleaning up deferred Minor #4).
     - **Timeline Track Canvas (`#0B0C0E`):** Crisp neutral ruler ticks (adaptive major step so 240-frame clips stay readable), elevated `#15181E` track lanes, Signal Orange active curve span bar, Warm Amber selected diamond (`◆`) / muted silver-orange unselected diamonds, clipped hitbox active bars (Red/Purple), and a sharp Signal Orange playhead needle + top handle.
     - **Cubic Bezier Motion Curve Pane:** Obsidian `#0B0C0E` graph canvas with `PushClipRect` (preventing extreme anticipation/overshoot handles from bleeding outside the graph!), neutral `[0..1]` unit box, bright Signal Orange sampled curve polyline, Warm Amber playhead dot, cyan/magenta tangent handles (`P1`/`P2`), 6 tidy preset buttons (`Lin`, `Out`, `In`, `I/O`, `Antic`, `Over`), and `Mono` `P1/P2` readout.

2. **Content Studio & Player Menus (`app/debug_ui.cpp`):**
   - Right drawer widens subtly from `360px` to `376px` for comfortable card padding and uncramped labels.
   - Styled `EDGECASE STUDIO` / `EDGECASE MENU` title bar, orange-overlined tabs (`Stage`, `Fighter`, `Moves`, `Animation`), elevated cards grouping controls cleanly inside `Session & Inputs`, `Stage`, `Fighter`, `Moves`, `Controls & Rebinding`, `Training Dummy`, `Timeline & Rewind`, `Overlays & Camera`, `Live Physics Tuning`, `Live Fighter Telemetry`, and `Rollback Latency Simulator`.
   - Consistent button semantics everywhere: `Save Stage JSON` / `Save Fighter JSON` = `primary_button` (Orange); `Reset` / `- Remove` / `Reset All` = `danger_button` (Crimson); `Refresh` / `Clear` = `ghost_button`; `status_banner` for save/load/clone feedback.
   - Zero-Studio Player Client (`EDGECASE_BUILD_STUDIO=OFF`): Inherits the exact same Obsidian/Graphite/Orange theme, bundled typography, redesigned HUD, and card-grouped menu (`EDGECASE MENU`) with zero Studio controls compiled in.

3. **Match HUD & Arena Backdrop (`app/debug_ui.cpp` + `app/renderer.cpp`):**
   - **Top-Left Telemetry Pill:** Dark translucent Obsidian `#121417` pill with crisp Signal Orange `"EDGECASE"` badge, bold mode/stage label, `Mono` frame/FPS/checksum telemetry, colored status badges (`ANIM STUDIO`, `MOVE PREVIEW`, `PAUSED`, `NET`), and subtle muted hotkey legend.
   - **Bottom-Center Fighter Cards (builder-settled responsive width):** Sleek Obsidian cards (`84px` tall, `174px` wide for 1–4 players or when drawer is closed; responsively compresses down to `~142px` with `6px` gap for 5–6 players while the `376px` drawer is open so P5/P6 never clip behind the drawer at `1280×720`!). Features a 3px solid player-accent top strip (`P1` Cyan, `P2` Amber, `P3` Magenta, etc.), `Heading` player/character title, oversized **`Display 28px` bold damage `%`** (crisp white `< 50%` → Warm Amber `50–99%` → Signal Crimson `>= 100%`), **crisp vector circle stock pips** drawn via `ImDrawList` (replacing ASCII `*`!), compact `Mono` state label, and rounded shield gauge.
   - **3D Arena Backdrop (`app/renderer.cpp`):** Update `glClearColor` from cool blue `#080C12` to neutral Obsidian `#0B0C0E` (`0.043f, 0.047f, 0.055f`) and shift background telemetry grid lines from blue to subtle neutral graphite (`0.22f, 0.25f, 0.30f`) so the viewport and UI feel like one unified instrument.

### 5.5 Testable Pure Color & Theme Invariants (`app/ui_theme_tokens.hpp`)
- Place pure color token definitions (`UiColor` struct + all hex palette constants + WCAG relative luminance & contrast ratio math `wcag_contrast_ratio(UiColor fg, UiColor bg)`) in a zero-ImGui header `app/ui_theme_tokens.hpp` so `edgecase_app_helpers_tests` (which links `edgecase_app_core` without ImGui!) can directly unit-test every token pair's contrast ratio (`>= 4.5:1` for primary/secondary text, `>= 7.0:1` for dark text on Signal Orange/Amber buttons, `>= 3.0:1` for accents on dark surfaces) in CTest!

---

## 6. What's Left to the Builder

- Exact pixel padding/spacing tweaks within the `4 / 8 / 12` px rhythm to eliminate any wrap or truncation at `1280×720`.
- Exact hover/active lightness delta (`±8–12%`) on secondary graphite buttons and card borders.
- Exact visual layout of `docs/design-guide.md` tables and quick-reference code snippets for Phase 3 screens.
- Optional minor polish inside `anim_editor_ui.cpp` (e.g., adaptive timeline major tick spacing at 240 frames, `BeginDisabled()` on inapplicable toolbar buttons) when touching those sections.

---

## 7. Verification Plan

1. **Unit tests (`tests/test_app_helpers.cpp`):** Verify `wcag_contrast_ratio` math and assert all design-system foreground/background pairs meet target contrast ratios (`>= 4.5:1` for primary/secondary/muted text and `kStatusSuccess`/`kStatusDanger` on surfaces; `>= 7.0:1` for dark text on `kAccentOrange`, `kAccentOrangeHover`, and `kAccentAmber`; `>= 4.5:1` for `kAccentOrangeActive`; `>= 3.0:1` for accents on dark surfaces).
2. **Dual Build Verification (0 warnings):**
   - `EDGECASE_BUILD_STUDIO=ON`: Debug & Release builds (0 warnings), 7/7 CTest PASS (Debug & Release), `--smoke-test-frames 60` (`chk=0x982B3902D5DF46CE`, `gl_err=0`, `desyncs=0`).
   - `EDGECASE_BUILD_STUDIO=OFF`: Clean Release Player Client build (0 warnings, `anim_editor_ui.cpp` excluded, fonts embedded cleanly), `--smoke-test-frames 60` (`chk=0x982B3902D5DF46CE`, `gl_err=0`, `desyncs=0`).
3. **`sim/` Hygiene Scan:** `HYGIENE_CLEAN` (zero matches).

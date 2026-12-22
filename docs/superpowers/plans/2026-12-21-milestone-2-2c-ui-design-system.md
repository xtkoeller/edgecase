# Edgecase Milestone 2.2c (UI Design System, Typography & Studio/HUD Visual Overhaul) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Establish a documented Obsidian/Graphite + Signal Orange/Warm Amber UI design system (`docs/design-guide.md`), build-time embedded TTF typography (`Roboto-Medium` & `Cousine-Regular`), a reusable Dear ImGui component layer (`app/ui_theme`), and apply it consistently across the Animation Studio, Content Studio, zero-Studio Player Client menus, Match HUD, and 3D arena backdrop.

**Architecture:** Place zero-ImGui color tokens, WCAG contrast math, and responsive 1–6P HUD layout math in `app/ui_theme_tokens.hpp` so `edgecase_app_helpers_tests` pins visual contrast and 6-player non-overlap invariants in CTest. Compile Dear ImGui's bundled `binary_to_compressed_c.cpp` as a tiny CMake build-time host tool (`edgecase_bin2c`) to embed compressed `Roboto-Medium.ttf` and `Cousine-Regular.ttf` into generated `.inl` headers loaded via `AddFontFromMemoryCompressedTTF` inside `app/ui_theme.cpp`. Build lightweight card, semantic button, badge, toggle pill, status banner, and RGB axis `DragFloat` helpers in `app/ui_theme.hpp/.cpp`, then upgrade `app/anim_editor_ui.cpp`, `app/debug_ui.cpp`, `app/main.cpp`, and `app/renderer.cpp` cleanly under both `EDGECASE_BUILD_STUDIO=ON` and `EDGECASE_BUILD_STUDIO=OFF`.

**Tech Stack:** C++20, CMake 3.20+, SDL3 (`release-3.2.30`), Dear ImGui (`v1.91.9b`), OpenGL 3.3 Core, CTest.

**Spec:** [2026-12-21-milestone-2-2c-ui-design-system-design.md](file:///d:/EDGECASE/docs/superpowers/specs/2026-12-21-milestone-2-2c-ui-design-system-design.md)

## Global Constraints

- `sim/` and `net/` MUST remain completely untouched (`sim/` stays `HYGIENE_CLEAN`).
- Both `-DEDGECASE_BUILD_STUDIO=ON` and `-DEDGECASE_BUILD_STUDIO=OFF` MUST compile with **0 warnings** under MSVC `/W4 /permissive- /utf-8` and remain portable C++20 / SDL3 / OpenGL 3.3 Core for Linux GCC/Clang `-Wall -Wextra -Wpedantic`.
- `--smoke-test-frames 60` MUST exit `0` with identical bit-exact checksum `chk=0x982B3902D5DF46CE`, `gl_err=0`, `desyncs=0` across Debug Studio, Release Studio, and Release Player Client (`STUDIO=OFF`).
- Zero external runtime font files: embedded compressed TTF data loads from memory with safe `AddFontDefault()` fallback so launching `edgecase_app` from any working directory never fails.
- HiDPI crispness: pass `SDL_WINDOW_HIGH_PIXEL_DENSITY` on window creation and scale font rasterization solely by `SDL_GetWindowPixelDensity(window)` (clamped `[1.0f, 2.5f]`, fallback `1.0f` during headless smoke test) with `io.FontGlobalScale = 1.0f / pixel_density`.

## Review Focus

1. **Token WCAG contrast & dark-on-orange readability:** Every canonical foreground/background pair (`kTextPrimary`, `kTextSecondary`, `kTextMuted`, `kStatusSuccess`, `kStatusDanger` on `kBgVoid`/`kBgPanel`/`kBgCard`/`kBgInput`, plus `kBgVoid` dark text on `kAccentOrange`/`kAccentOrangeHover`/`kAccentAmber`) must meet verified contrast floors without silently drifting out of sync between `docs/design-guide.md` and `app/ui_theme_tokens.hpp` (pinned in Task 1).
2. **6-player HUD card non-overlap at `1280×720` with open `376px` drawer:** With 5–6 players and the right drawer open (`x = 894`), bottom HUD cards must compress cleanly within `[12, 882]` without colliding behind the drawer, and expand back to full `174px` cards when `F1` hides the drawer (pinned in Task 1 & Task 4).
3. **Embedded font atlas lifecycle & headless smoke-test safety:** `edgecase_bin2c` custom commands must build cleanly in multi-config MSVC (Debug & Release) and fresh `build_player` (`STUDIO=OFF`) trees without missing generated headers or MSVC/GCC warnings, and `apply_edgecase_theme` must upload a valid OpenGL font atlas with `gl_err=0` (pinned in Task 2 & Task 4).
4. **Scoped ImGui style/font stack hygiene & Animation Studio clip rects:** Every `begin_card`, `primary_button`, `danger_button`, `ghost_button`, `toggle_pill`, `axis_drag_float`, and `ScopedFont` must pair `Push`/`Pop` cleanly across early returns (never leaking style colors or crashing on null `ImFont*`), and Bezier handles / hitbox bars must stay clipped inside their canvas bounds (pinned in Task 2 & Task 3).
5. **Clean `EDGECASE_BUILD_STUDIO=OFF` compilation & Player Client polish:** Player Client builds must exclude `app/anim_editor_ui.cpp` and all Studio editing/physics/rollback controls with 0 unused-helper warnings while inheriting the full Obsidian/Graphite/Orange theme, bundled typography, redesigned HUD, and `F1`/`Esc` menu (pinned in Task 4).

---

### Task 1: Living Design Guide (`docs/design-guide.md`) + Pure Theme Tokens, WCAG Contrast Math & Responsive HUD Layout (`app/ui_theme_tokens.hpp`)

**Files:**
- Create: `docs/design-guide.md`
- Create: `app/ui_theme_tokens.hpp`
- Test: `tests/test_app_helpers.cpp`

**Interfaces:**
- Consumes: `<algorithm>`, `<cmath>`, `<cstdint>` (zero ImGui/SDL/OpenGL dependency so `edgecase_app_helpers_tests` can test directly)
- Produces (`namespace edgecase::app::ui`):
  - `struct UiColor { float r{0.0f}; float g{0.0f}; float b{0.0f}; float a{1.0f}; }` + `constexpr UiColor rgba_hex(uint32_t rgb, float alpha = 1.0f) noexcept`
  - Canonical tokens: `kBgVoid` (`#0B0C0E`), `kBgPanel` (`#121417`), `kBgCard` (`#1A1D22`), `kBgCardHover` (`#22262E`), `kBgInput` (`#0F1115`), `kBorderSubtle` (`#272B33`), `kBorderStrong` (`#3A404C`), `kTextPrimary` (`#F3F4F6`), `kTextSecondary` (`#B0B7C3`), `kTextMuted` (`#828B9B`), `kAccentOrange` (`#FA7A1E`), `kAccentOrangeHover` (`#FB923C`), `kAccentOrangeActive` (`#EA580C`), `kAccentAmber` (`#FACC15`), `kStatusSuccess` (`#22C55E`), `kStatusDanger` (`#F25050`), `kDangerBg` (`#34171A`), `kDangerBgHover` (`#521E23`), `kAxisX` (`#F25050`), `kAxisY` (`#22C55E`), `kAxisZ` (`#3B82F6`), `kOnionPrev` (`#22D3EE`), `kOnionNext` (`#F472B6`)
  - `[[nodiscard]] float relative_luminance(UiColor c) noexcept`
  - `[[nodiscard]] float wcag_contrast_ratio(UiColor fg, UiColor bg) noexcept`
  - `struct HudCardLayout { float start_x{12.0f}; float card_w{174.0f}; float card_h{84.0f}; float gap{10.0f}; float y_pos{622.0f}; bool compact{false}; }`
  - `[[nodiscard]] HudCardLayout compute_hud_card_layout(int player_count, float disp_w, float disp_h, bool drawer_open, float drawer_w = 376.0f) noexcept`

- [ ] **Step 1: Write failing tests in `tests/test_app_helpers.cpp`**

Add `test_ui_theme_tokens_wcag_contrast_and_hud_card_layout` *(Review Focus #1 & #2)*:
1. Verify `wcag_contrast_ratio(white, black)` is `~21.0f` and symmetric (`ratio(a, b) == ratio(b, a)`).
2. Assert `kTextPrimary`, `kTextSecondary`, and `kTextMuted` achieve `>= 4.5f` on `kBgVoid`, `kBgPanel`, `kBgCard`, and `kBgInput`.
3. Assert `kBgVoid` achieves `>= 7.0f` on `kAccentOrange`, `kAccentOrangeHover`, and `kAccentAmber`, and `>= 4.5f` on `kAccentOrangeActive`.
4. Assert `kStatusSuccess` and `kStatusDanger` achieve `>= 4.5f` on `kBgCard`, and `kAccentOrange`/`kAccentAmber` achieve `>= 6.0f` on `kBgCard`.
5. Verify `compute_hud_card_layout`:
   - 2P & 4P at `1280×720` with open `376px` drawer -> `card_w == 174.0f`, rightmost edge `< 1280 - 376 - 10`.
   - 6P at `1280×720` with open `376px` drawer -> `compact == true`, `card_w >= 132.0f`, `start_x >= 10.0f`, and `start_x + 6 * card_w + 5 * gap <= 1280 - 376 - 12` (zero overlap behind drawer!).
   - 6P at `1280×720` with drawer closed -> `card_w == 174.0f`, `compact == false`, centered cleanly.

- [ ] **Step 2: Build `edgecase_app_helpers_tests` to verify RED**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_app_helpers_tests -- /m`
Expected: FAIL (missing `app/ui_theme_tokens.hpp`).

- [ ] **Step 3: Create `app/ui_theme_tokens.hpp` and `docs/design-guide.md`**

- Implement `app/ui_theme_tokens.hpp` with exact calibrated hex tokens, sRGB linearization + WCAG 2.1 contrast math, and responsive `compute_hud_card_layout`.
- Write `docs/design-guide.md` as Edgecase's living UI design reference covering the 4-tier Obsidian/Graphite surface ramp, Orange/Amber & semantic color tokens (exact hexes matching `ui_theme_tokens.hpp`), 4-slot typography scale (`Body 15`, `Heading 17`, `Mono 13.5`, `Display 28`), spacing/radius rules, button hierarchy (`Primary`, `Secondary`, `Ghost`, `Danger`, `Toggle Pill`), card/section conventions, and reuse patterns for Phase 3 multiplayer screens.

- [ ] **Step 4: Build & run `app_helpers_tests`**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_app_helpers_tests -- /m; if ($LASTEXITCODE -eq 0) { ctest --test-dir d:\EDGECASE\build -C Debug -R app_helpers_tests --output-on-failure }`
Expected: PASS, 0 warnings.

- [ ] **Step 5: Commit**

```powershell
git add docs/design-guide.md app/ui_theme_tokens.hpp tests/test_app_helpers.cpp
git commit -m "feat(app): add Edgecase UI design guide, calibrated Obsidian/Orange tokens, WCAG contrast math, and responsive HUD layout"
```

---

### Task 2: Build-Time Embedded TTF Fonts, Global Theme & Reusable ImGui Primitives (`app/ui_theme`, `CMakeLists.txt`, `app/main`)

**Files:**
- Create: `app/ui_theme.hpp`, `app/ui_theme.cpp`
- Modify: `CMakeLists.txt`
- Modify: `app/debug_ui.hpp`, `app/debug_ui.cpp` (wire `UiThemeFonts` on `LabUiState`, delegate `apply_telemetry_imgui_style` or call `apply_edgecase_theme`)
- Modify: `app/main.cpp` (add `SDL_WINDOW_HIGH_PIXEL_DENSITY`, query `SDL_GetWindowPixelDensity(window)`, call `apply_edgecase_theme(ui.fonts, pixel_density)`)

**Interfaces:**
- Consumes: Task 1's `app/ui_theme_tokens.hpp`; build-time generated `roboto_medium_font.inl` & `cousine_regular_font.inl` from `${imgui_SOURCE_DIR}/misc/fonts/`
- Produces (`namespace edgecase::app::ui`):
  - `struct UiThemeFonts { ImFont* body{nullptr}; ImFont* heading{nullptr}; ImFont* mono{nullptr}; ImFont* display{nullptr}; }`
  - `[[nodiscard]] ImVec4 to_imvec4(UiColor c) noexcept` and `[[nodiscard]] ImU32 to_col32(UiColor c) noexcept`
  - `void apply_edgecase_theme(UiThemeFonts& out_fonts, float pixel_density = 1.0f) noexcept`
  - `class ScopedFont` (RAII `PushFont`/`PopFont` safely ignoring `nullptr`)
  - `bool begin_card(const char* id, const char* title = nullptr, const UiThemeFonts* fonts = nullptr)` / `void end_card()`
  - `void section_label(const char* text, const UiThemeFonts* fonts = nullptr)`
  - `bool primary_button(const char* label, ImVec2 size = ImVec2(0.0f, 0.0f), bool small = false)`
  - `bool danger_button(const char* label, ImVec2 size = ImVec2(0.0f, 0.0f), bool small = false)`
  - `bool ghost_button(const char* label, ImVec2 size = ImVec2(0.0f, 0.0f), bool small = false)`
  - `bool toggle_pill(const char* label, bool active, bool small = true)`
  - `void badge_pill(const char* text, UiColor bg, UiColor fg, const UiThemeFonts* fonts = nullptr, bool mono = false)`
  - `void status_banner(const std::string& msg)`
  - `bool axis_drag_float(const char* id, const char* axis_tag, UiColor axis_color, float* v, float speed, float vmin, float vmax, const char* fmt, const UiThemeFonts* fonts = nullptr, float drag_width = 0.0f)`

- [ ] **Step 1: Add `edgecase_bin2c` font embedding in `CMakeLists.txt` and implement `app/ui_theme.hpp` & `app/ui_theme.cpp`**

- In `CMakeLists.txt` (inside `if(EDGECASE_BUILD_APP)`):
  - Build `add_executable(edgecase_bin2c ${imgui_SOURCE_DIR}/misc/fonts/binary_to_compressed_c.cpp)` (no `edgecase_warnings`).
  - Add `file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/generated")` and two `add_custom_command` rules generating `roboto_medium_font.inl` (`-u8 RobotoMedium`) and `cousine_regular_font.inl` (`-u8 CousineRegular`) into `${CMAKE_CURRENT_BINARY_DIR}/generated/`.
  - Add `app/ui_theme.cpp` and the two generated `.inl` outputs to `EDGECASE_APP_SOURCES` (always built for both `STUDIO=ON` and `STUDIO=OFF`), and add `${CMAKE_CURRENT_BINARY_DIR}/generated` to `edgecase_app`'s `target_include_directories(PRIVATE ...)`.
- Implement `app/ui_theme.hpp` & `app/ui_theme.cpp` including the generated `.inl` files, loading the 4 font sizes (`15.0f`, `17.0f`, `13.5f`, `28.0f` rasterized at `base * clamped_density` with `io.FontGlobalScale = 1.0f / clamped_density` and `AddFontDefault()` fallback), configuring every `ImGuiCol_*` token (including `TabSelectedOverline = kAccentOrange`, `TabBarOverlineSize = 2.5f`, `ChildBg = kBgCard`, `ChildRounding = 6.0f`, `FrameBg = kBgInput`, `SliderGrab = kAccentOrange`, `CheckMark = kAccentOrange`), and implementing every `ui::*` primitive with paired `Push`/`Pop` hygiene *(Review Focus #3 & #4)*.

- [ ] **Step 2: Wire `UiThemeFonts` and HiDPI pixel density in `app/debug_ui.hpp`, `app/debug_ui.cpp`, and `app/main.cpp`**

- Add `ui::UiThemeFonts fonts{};` to `LabUiState` in `app/debug_ui.hpp` (outside `#if EDGECASE_ENABLE_STUDIO` so both builds share it).
- Update `app/main.cpp`: add `SDL_WINDOW_HIGH_PIXEL_DENSITY` to `win_flags`, compute `const float pixel_density = (smoke_test_frames > 0) ? 1.0f : std::clamp(SDL_GetWindowPixelDensity(window), 1.0f, 2.5f);`, and call `ui::apply_edgecase_theme(ui.fonts, pixel_density)` right after `ImGui::CreateContext()` (before `ImGui_ImplOpenGL3_Init` so the font atlas builds once cleanly!). Remove the now-redundant `apply_telemetry_imgui_style` declaration/body if unused, or keep as a thin forwarder to avoid breakage.

- [ ] **Step 3: Configure, build Debug `edgecase_app`, and run GPU smoke test**

Run:
`cmake -S d:\EDGECASE -B d:\EDGECASE\build -DEDGECASE_BUILD_STUDIO=ON; if ($LASTEXITCODE -eq 0) { cmake --build d:\EDGECASE\build --config Debug --target edgecase_app edgecase_app_helpers_tests -- /m }; if ($LASTEXITCODE -eq 0) { d:\EDGECASE\build\Debug\edgecase_app.exe --smoke-test-frames 60 }`
Expected: PASS, 0 warnings, `[smoke] rendered=60 sim_frame=60 chk=0x982B3902D5DF46CE rollbacks=2 desyncs=0 gl_err=0`.

- [ ] **Step 4: Commit**

```powershell
git add CMakeLists.txt app/ui_theme.hpp app/ui_theme.cpp app/debug_ui.hpp app/debug_ui.cpp app/main.cpp
git commit -m "feat(app): embed Roboto/Cousine TTF fonts and add Obsidian/Orange ImGui theme and UI primitives"
```

---

### Task 3: Animation Studio Visual Overhaul (`app/anim_editor_ui.cpp`)

**Files:**
- Modify: `app/anim_editor_ui.cpp`

**Interfaces:**
- Consumes: Task 2's `app/ui_theme.hpp` (`ui::begin_card`/`end_card`, `ui::section_label`, `ui::primary_button`, `ui::danger_button`, `ui::ghost_button`, `ui::toggle_pill`, `ui::badge_pill`, `ui::axis_drag_float`, `ui::ScopedFont`, `ui::to_col32`, `ui::k*` tokens)
- Produces: Card-grouped Animation Studio inspector, RGB-tagged `X`/`Y`/`Z` bone transform controls, semantic two-row bottom timeline, Obsidian/Orange/Amber timeline track & clip-rected Bezier curve editor.

- [ ] **Step 1: Upgrade Inspector Cards, 2D Rig Picker & RGB Axis Transform Controls in `app/anim_editor_ui.cpp`**

- When `!ae.active`: show a clean elevated card with a prominent `ui::primary_button("Enter Animation Studio")`.
- Structure the active inspector into 4 elevated cards (`ui::begin_card` / `ui::end_card`):
  1. `##AnimTargetCard` ("CLIP & FIGHTER"): Fighter dropdown, `Moves (24)` / `Core States (14)` toggle pills, Clip selector, `ui::primary_button("Save Fighter JSON##Anim", ..., true)` + `ui::danger_button("Reset Clip##Anim", ..., true)` + `ui::ghost_button("Copy C++", ..., true)`.
  2. `##AnimCloneCard` ("CLONE TO CUSTOM"): compact row with `-> C1`, `-> C2`, `-> C3` secondary buttons.
  3. `##AnimViewCard` ("VIEWPORT & RIG"): Camera preset pills (`3/4`, `Side 2D`, `Front`), overlay toggle pills (`Onion`, `Hitboxes`, `Dummy`), Obsidian 2D humanoid rig silhouette (`kBgVoid` canvas, `#2A2F3A` frame, `#5A6272` bone links, `kAccentAmber` selected joint, `kAccentOrange` keyed joints), plus selected bone summary (`Heading` bone name in `kAccentAmber`, mirror partner, `Mirror L<->R` checkbox, `Zero Bone` ghost button, `Mono` KF counter).
  4. `##AnimXformCard` ("BONE TRANSFORM"): 3 Red/Green/Blue `ui::axis_drag_float` rows for `Rot X/Y/Z` (deg) and 3 for `Offset X/Y/Z` (expanded directly for `Pelvis`/`Root`, collapsed `TreeNode` for other bones), preserving the `IsItemActivated()` single-undo snapshot behavior!

- [ ] **Step 2: Upgrade Bottom Timeline Bar, Track Canvas & Clipped Bezier Curve Graph in `app/anim_editor_ui.cpp`**

- Raise bottom timeline bar height slightly (`258.0f`) with Obsidian shell styling (`kBgPanel`) and subtle top accent border.
- **Row 1:** Transport buttons (`|<<`, `< Key`, `-1f`, `ui::toggle_pill(ae.playing ? "Pause" : "Play", ae.playing, true)`, `+1f`, `Key >`), `0.25x`/`0.5x`/`1x` `ui::toggle_pill` buttons, `Loop`/`ClipLoop`, `Mono` frame counter pill `F X / Y`, and right-aligned `ui::ghost_button("Exit (F2)", ..., true)`.
- **Row 2:** `+Key` (accent-tinted when `< 8`, disabled when full), `-Key` (`ui::danger_button`, disabled when `<= 1`), `Dup` (disabled when `>= 8`), `Copy`, `Paste` / `Paste Mir` (disabled when `!ae.has_copied_pose`), `Undo` / `Redo` (disabled when empty).
- **Timeline Track Canvas (`kBgVoid`):** Adaptive major tick stride (`max_frame > 140 ? 20 : max_frame > 90 ? 10 : max_frame > 40 ? 5 : 2`) with `Mono` tick labels, neutral `#16191F` lanes, `kAccentOrange` active curve span, `kAccentAmber` selected diamond / `#D97706` unselected diamonds, clipped hitbox active bars (`dl->PushClipRect(...)` so bars never overflow), and a sharp `kAccentOrange` playhead needle + top handle.
- **Bezier Curve Pane:** Obsidian `kBgVoid` canvas with `dl->PushClipRect(origin, ImVec2(origin.x + size.x, origin.y + size.y), true)` *(Review Focus #4)*, neutral unit grid, `kAccentOrange` deterministic curve polyline, `kAccentAmber` live playhead dot, cyan/magenta tangent handles, 6 compact preset buttons, and `Mono` `P1/P2` readout.

- [ ] **Step 3: Build Debug `edgecase_app` and run GPU smoke test**

Run: `cmake --build d:\EDGECASE\build --config Debug --target edgecase_app -- /m; if ($LASTEXITCODE -eq 0) { d:\EDGECASE\build\Debug\edgecase_app.exe --smoke-test-frames 60 }`
Expected: PASS, 0 warnings, `chk=0x982B3902D5DF46CE`, `gl_err=0`, `desyncs=0`.

- [ ] **Step 4: Commit**

```powershell
git add app/anim_editor_ui.cpp
git commit -m "feat(app): overhaul Animation Studio with Obsidian/Orange cards, RGB axis controls, and clipped Bezier timeline"
```

---

### Task 4: Content Studio, Player Menus, Redesigned Match HUD & Obsidian Backdrop (`app/debug_ui.cpp`, `app/renderer.cpp`) + Dual `STUDIO=ON` / `STUDIO=OFF` Verification

**Files:**
- Modify: `app/debug_ui.cpp`
- Modify: `app/renderer.cpp` (lines 753–795: neutral Obsidian clear color `#0B0C0E` & subtle graphite background grid)

**Interfaces:**
- Consumes: Task 1's `compute_hud_card_layout` & color tokens; Task 2's `app/ui_theme.hpp` primitives & `ui.fonts`
- Produces: Cohesive Obsidian/Orange UI across Match HUD, Content Studio (`Stage`, `Fighter`, `Moves`, `Animation`), Player Client menu (`STUDIO=OFF`), and harmonized 3D viewport backdrop.

- [ ] **Step 1: Redesign Match HUD (Top Telemetry Strip & Responsive Vector-Pip Fighter Cards) in `app/debug_ui.cpp`**

- **Top-Left Telemetry Pill:** Dark Obsidian `#121417` shell with `ui::badge_pill("EDGECASE", kAccentOrange, kBgVoid)`, bold mode & stage text, `Mono` frame/FPS/checksum readout, colored status badges (`ANIM STUDIO` / `MOVE PREVIEW` in `kAccentAmber` + dark text, `PAUSED` in amber, `NET` in `kStatusSuccess`/`kStatusDanger`), and muted hotkey line.
- **Bottom-Center Fighter Cards:** Compute exact layout with `ui::compute_hud_card_layout(count, disp_w, disp_h, ui.show_lab_drawer, drawer_w)` *(Review Focus #2)*. Draw each card with a crisp 3px player-accent top strip on `ImDrawList`, `Heading` player/fighter title (truncated cleanly in compact 6P mode), oversized **`Display 28px` bold damage `%`** (`kTextPrimary` `< 50%` → `kAccentAmber` `50–99%` → `kStatusDanger` `>= 100%`), **crisp `ImDrawList` vector circle stock pips** (filled player-accent circles with subtle highlight ring instead of `*` asterisks!), compact `Mono` state readout, and rounded shield bar.

- [ ] **Step 2: Restructure Right Drawer (`376px`) Cards & Semantic Buttons in `app/debug_ui.cpp` (Studio ON & OFF) + Harmonize Backdrop in `app/renderer.cpp`**

- Widen `drawer_w` to `376.0f` and apply `ui::begin_card` / `ui::end_card`, `ui::section_label`, `ui::status_banner`, `ui::primary_button` (`Save Stage JSON`, `Save Fighter JSON`), `ui::danger_button` (`Reset`, `- Remove Platform`, `- Remove##HB`, `Reset All Rules to Defaults`, `Reset All Controls`), and `ui::ghost_button` (`Refresh`, `Clear`) across `Session & Inputs`, `Content Studio` (`Stage`, `Fighter`, `Moves`, `Animation`), `Controls & Rebinding`, `Training Dummy`, `Timeline & Rewind`, `Overlays & Camera`, `Live Physics Tuning`, `Live Fighter Telemetry`, and `Rollback Latency Simulator`.
- Ensure zero unused helpers/warnings when `EDGECASE_ENABLE_STUDIO == 0` *(Review Focus #5)*.
- In `app/renderer.cpp`: update `glClearColor` to `0.043f, 0.047f, 0.055f, 1.0f` (`#0B0C0E`) and neutral graphite background grid lines (`0.20f, 0.22f, 0.26f`, `al = major ? 0.26f : 0.11f`).

- [ ] **Step 3: Full Verification Gate — `STUDIO=ON` (Debug & Release) + `STUDIO=OFF` (Release Player Client) + `sim/` Hygiene**

Run:
```powershell
cmake -S d:\EDGECASE -B d:\EDGECASE\build -DEDGECASE_BUILD_STUDIO=ON
cmake --build d:\EDGECASE\build --config Debug -- /m
ctest --test-dir d:\EDGECASE\build -C Debug --output-on-failure
d:\EDGECASE\build\Debug\edgecase_app.exe --smoke-test-frames 60
cmake --build d:\EDGECASE\build --config Release -- /m
ctest --test-dir d:\EDGECASE\build -C Release --output-on-failure
d:\EDGECASE\build\Release\edgecase_app.exe --smoke-test-frames 60

cmake -S d:\EDGECASE -B d:\EDGECASE\build_player -DEDGECASE_BUILD_STUDIO=OFF -DFETCHCONTENT_SOURCE_DIR_SDL3=d:\EDGECASE\build\_deps\sdl3-src -DFETCHCONTENT_SOURCE_DIR_IMGUI=d:\EDGECASE\build\_deps\imgui-src -DFETCHCONTENT_SOURCE_DIR_NLOHMANN_JSON=d:\EDGECASE\build\_deps\nlohmann_json-src
cmake --build d:\EDGECASE\build_player --config Release --target edgecase_app -- /m
d:\EDGECASE\build_player\Release\edgecase_app.exe --smoke-test-frames 60
Remove-Item -Recurse -Force d:\EDGECASE\build_player

Select-String -Path d:\EDGECASE\sim\* -Pattern '\b(float|double|cmath|math\.h|windows\.h|SDL|imgui|GL|json|iostream|random|vector|unordered_map|chrono)\b'
```
Expected: 0 compiler warnings in Debug Studio, Release Studio, and Release Player Client builds; 7/7 CTest PASS (Debug & Release); all 3 GPU smoke tests exit `0` with identical `chk=0x982B3902D5DF46CE`, `gl_err=0`, `desyncs=0`; `HYGIENE_CLEAN`.

- [ ] **Step 4: Commit**

```powershell
git add app/debug_ui.cpp app/renderer.cpp
git commit -m "feat(app): apply Obsidian/Orange design system to Match HUD, Content Studio, Player Client menus, and arena backdrop"
```

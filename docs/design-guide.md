# Edgecase UI Design Guide

Canonical visual language for Edgecase across the **Animation Studio**, **Content Studio**, **Player Client (`EDGECASE_BUILD_STUDIO=OFF`)**, **Match HUD**, and upcoming **Phase 3 Online Lobbies / Server Browser / Leaderboard**.

All hex tokens live in one source of truth ([ui_theme_tokens.hpp](../app/ui_theme_tokens.hpp)) and are enforced by WCAG contrast tests in [test_app_helpers.cpp](../tests/test_app_helpers.cpp).

---

## 1. Visual Principles

1. **Neutral Dark Canvas First (~85% of pixels):** True neutral obsidian and graphite surfaces keep the 3D arena, colored hitboxes, onion skins, and fighter silhouettes legible without slate-blue wash.
2. **Orange Drives Action, Amber Marks Selection:** Signal Orange (`#FA7A1E`) owns primary CTAs, active tabs, and the timeline playhead. Warm Amber (`#FACC15`) owns selected keyframes, selected bones, and pause/preview alerts.
3. **Clear Surface Elevation:** Never stack unrelated controls straight onto a single flat sheet. Group related controls inside elevated `#1A1D22` cards (`ui::begin_card`) with `#272B33` hairline borders and `#0F1115` recessed inputs.
4. **Semantic Color Only Where It Means Something:** Emerald (`#22C55E`) means saved/healthy; Crimson (`#F25050`) means destructive/high-damage; Red/Green/Blue axis chips map 1:1 to 3D gizmo X/Y/Z rings.

---

## 2. Color Tokens

### Neutral Surface Elevation Ramp
| Token | Hex | Contrast / Role |
|---|---|---|
| `kBgVoid` | `#0B0C0E` | 3D arena clear color, recessed timeline & Bezier canvases, dark text on Orange/Amber buttons |
| `kBgPanel` | `#121417` | Main Studio/Menu drawer, bottom timeline shell, Match HUD pills & cards |
| `kBgCard` | `#1A1D22` | Elevated grouped inspector/menu cards (`ChildBg`), inactive tab surface |
| `kBgCardHover` | `#22262E` | Secondary button hover, hovered selectable rows |
| `kBgInput` | `#0F1115` | Recessed `DragFloat`, slider tracks, combo boxes, text inputs |
| `kBorderSubtle` | `#272B33` | 1px card borders, section dividers, idle input outlines |
| `kBorderStrong` | `#3A404C` | Hovered frames, focused inputs, timeline major grid ticks |

### Typography Hierarchy
| Token | Hex | Verified WCAG on `kBgCard` | Usage |
|---|---|---|---|
| `kTextPrimary` | `#F3F4F6` | **15.35:1** (AAA) | Labels, input values, active tab titles, `< 50%` HUD damage |
| `kTextSecondary` | `#B0B7C3` | **8.37:1** (AAA) | Card titles, section sub-headers, metadata |
| `kTextMuted` | `#828B9B` | **4.92:1** (AA) | Hotkey legends, disabled hints, secondary axis notes |

### Brand, Selection & Semantic Accents
| Token | Hex | Contrast | Usage |
|---|---|---|---|
| `kAccentOrange` | `#FA7A1E` | **7.33:1** w/ `kBgVoid` text | Primary CTAs (`Save`), active tab overline, playhead needle, active curve span |
| `kAccentOrangeHover` | `#FB923C` | **8.65:1** w/ `kBgVoid` text | Hovered primary buttons, active slider grab |
| `kAccentOrangeActive` | `#EA580C` | **5.50:1** w/ `kBgVoid` text | Pressed primary buttons |
| `kAccentAmber` | `#FACC15` | **12.78:1** w/ `kBgVoid` text | Selected keyframe diamond, selected 2D/3D bone, `50–99%` damage, preview/pause badge |
| `kStatusSuccess` | `#22C55E` | **7.42:1** on Card | Save confirmation banner, `0` desyncs net pill |
| `kStatusDanger` | `#F25050` | **4.86:1** on Card | Destructive borders, `>= 100%` HUD damage, error banner accent |
| `kDangerText` | `#FCA5A5` | **8.68 / 7.28 / 5.95:1** | Legible rose-red text on `kDangerBg` / `Hover` / `Active` (all >= AA) |
| `kDangerBg` / `Hover` / `Active` | `#34171A` / `#521E23` / `#6B232A` | Deep crimson ramp | Idle, hovered, and pressed fills for `ui::danger_button` |
| `kAxisX` / `Y` / `Z` | `#F25050` / `#22C55E` / `#3B82F6` | 3D gizmo parity | Inline `X` / `Y` / `Z` chips on bone rotation & offset rows |
| `kOnionPrev` / `Next` | `#22D3EE` / `#F472B6` | 3D ghost parity | Previous/next keyframe onion skin & Bezier tangent handles |

---

## 3. Typography Scale

Fonts are compressed and embedded at build time from `imgui-src/misc/fonts/` (zero external runtime files; works from any working directory on Windows & Linux). HiDPI rasterization scales solely via `SDL_GetWindowPixelDensity(window)` with `io.FontGlobalScale = 1.0f / pixel_density`.

| Slot (`UiThemeFonts`) | Typeface | Base Size | Usage |
|---|---|---|---|
| `body` (default) | `Roboto-Medium` | `15.0 px` | Buttons, combos, sliders, checkboxes, inspector controls, uppercase `begin_card` headers |
| `heading` | `Roboto-Medium` | `17.0 px` | Drawer section titles, non-compact fighter card names |
| `mono` | `Cousine-Regular` | `14.0 px` | Frame counters (`F 12 / 30`), checksums, degrees/offsets, ruler ticks, Bezier `P1/P2` |
| `display` | `Roboto-Medium` | `28.0 px` | Match HUD fighter damage `%` readout |

---

## 4. Spacing, Radii & Layout Rhythm

- **Grid unit:** `4 px` (`4 / 8 / 12 / 16` spacing progression).
- **Corner radii:** `WindowRounding = 6px`, `ChildRounding = 6px` (cards), `FrameRounding = 4px`, `GrabRounding = 4px`, `TabRounding = 4px`, `PopupRounding = 5px`.
- **Padding:** `WindowPadding = (12, 10)`, `FramePadding = (8, 5)`, `ItemSpacing = (8, 6)`, `ItemInnerSpacing = (6, 4)`.
- **Tab bars:** Native Dear ImGui `TabBarOverlineSize = 2.5px` in `kAccentOrange`.
- **Drawer & HUD:** Right drawer is `376 px` wide. Match HUD fighter cards use `compute_hud_card_layout` (`174×84 px` for 1–4P or drawer-closed 6P; smoothly compresses down to `~141×84 px` for 5–6P with open drawer so P5/P6 never clip at `1280×720`).

---

## 5. Component Hierarchy (`app/ui_theme.hpp`)

Always use these primitives when building new screens (including Phase 3 Server Browser, Lobbies, Account/Profile cards, and Leaderboards):

- **`ui::begin_card(id, title, &ui.fonts)` / `ui::end_card()`:** Auto-resizing `#1A1D22` card with subtle border and optional uppercase `kTextSecondary` (`#B0B7C3`) header accented by a 3px Signal Orange bar.
- **`ui::primary_button(...)`:** Solid Signal Orange (`#FA7A1E`) with dark `#0B0C0E` text — reserve for the 1–2 primary commitments per card (`Save`, `Create Lobby`, `Join Match`, `Enter Animation Studio`).
- **Standard `ImGui::Button` / `SmallButton`:** Neutral graphite (`#21252E` → `#2D3340` hover → `#383F4F` active) — default secondary action (`Clone`, `Load`, `Play This Stage`, `Copy`, `Paste`).
- **`ui::ghost_button(...)`:** Subtle transparent framed button — low-priority utility (`Refresh`, `Copy C++`, `Clear`, `Exit (F2)`).
- **`ui::danger_button(...)`:** Deep crimson surface (`#34171A` → `#521E23` hover → `#6B232A` active) + legible rose-red `#FCA5A5` text — destructive or irreversible actions (`Reset`, `-Key`, `- Remove`, `Leave Match`).
- **`ui::toggle_pill(label, active)`:** Binary/segmented selector (`Moves` / `Core States`, `0.25x / 0.5x / 1x`, `3/4 / Side 2D / Front`, `Play / Pause`, `Onion / Hitboxes / Dummy`).
- **`ui::badge_pill(text, bg, fg)`:** Inline status tag (`EDGECASE`, `ANIM STUDIO`, `PAUSED`, `NET 80ms`, `HOST`).
- **`ui::axis_drag_float(...)`:** Color-coded `X`/`Y`/`Z` chip paired with a recessed `Mono` `DragFloat`.
- **`ui::status_banner(msg)`:** Left-bordered feedback bar (Emerald for success, Crimson if message contains `"Failed"` or `"Error"`).

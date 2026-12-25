#pragma once

#include "app/game_ui_state.hpp"
#include "app/ui_theme_tokens.hpp"

#include <imgui.h>

#include <cstdint>
#include <string>

struct ImGuiContext;

namespace edgecase::app::ui {

struct UiThemeFonts {
    ImFont* body{nullptr};
    ImFont* heading{nullptr};
    ImFont* mono{nullptr};
    ImFont* display{nullptr};
    ImFont* title{nullptr};
    ImFont* hero{nullptr};
};

enum class CyberButtonStyle : uint8_t {
    Primary = 0,
    Secondary = 1,
    Danger = 2,
    Success = 3,
};

[[nodiscard]] inline ImVec4 to_imvec4(UiColor c) noexcept {
    return ImVec4(c.r, c.g, c.b, c.a);
}

[[nodiscard]] inline ImU32 to_col32(UiColor c) noexcept {
    return ImGui::ColorConvertFloat4ToU32(to_imvec4(c));
}

// Applies Edgecase's Obsidian/Graphite + Signal Orange/Warm Amber ImGui theme and builds
// the 6-slot embedded Roboto-Medium / Cousine-Regular font hierarchy.
// Must be called after ImGui::CreateContext() and before ImGui_ImplOpenGL3_Init().
void apply_edgecase_theme(UiThemeFonts& out_fonts, float pixel_density = 1.0f) noexcept;

// RAII scoped font helper that safely no-ops when font is nullptr.
class ScopedFont {
public:
    explicit ScopedFont(ImFont* font) noexcept : active_(font != nullptr) {
        if (active_) {
            ImGui::PushFont(font);
        }
    }
    ~ScopedFont() noexcept {
        if (active_) {
            ImGui::PopFont();
        }
    }
    ScopedFont(const ScopedFont&) = delete;
    ScopedFont& operator=(const ScopedFont&) = delete;

private:
    bool active_{false};
};

// Elevated auto-resizing card container (#1A1D22 surface + hairline border + optional accented title).
// Always pair every begin_card() with end_card() regardless of return value (matches ImGui::BeginChild).
bool begin_card(const char* id, const char* title = nullptr, const UiThemeFonts* fonts = nullptr);
void end_card();

// Muted uppercase-style sub-section heading inside a card or panel.
void section_label(const char* text, const UiThemeFonts* fonts = nullptr);

// Solid Signal Orange primary action button with dark #0B0C0E text (AAA 7.33:1 contrast).
bool primary_button(const char* label, ImVec2 size = ImVec2(0.0f, 0.0f), bool small = false);

// Muted crimson destructive action button turning vivid crimson on hover.
bool danger_button(const char* label, ImVec2 size = ImVec2(0.0f, 0.0f), bool small = false);

// Subtle framed transparent utility button.
bool ghost_button(const char* label, ImVec2 size = ImVec2(0.0f, 0.0f), bool small = false);

// Segmented toggle pill: Signal Orange fill + dark text when active, recessed graphite when inactive.
bool toggle_pill(const char* label, bool active, bool small = true);

// Inline rounded status badge pill drawn directly via ImDrawList.
// When align_to_frame is true, vertically centers the pill inside ImGui::GetFrameHeight().
void badge_pill(
    const char* text,
    UiColor bg,
    UiColor fg,
    const UiThemeFonts* fonts = nullptr,
    bool mono = false,
    bool align_to_frame = false);

// Computes exact horizontal pixel width of badge_pill() for layout alignment.
[[nodiscard]] float calc_badge_pill_width(
    const char* text,
    const UiThemeFonts* fonts = nullptr,
    bool mono = false);

// Left-accented feedback banner (Emerald for ok/saved messages, Crimson when containing "Failed").
void status_banner(const std::string& msg);

// Colored X/Y/Z axis chip flush beside a recessed monospace DragFloat.
// Leaves ImGui::DragFloat as the last emitted item so ImGui::IsItemActivated() works directly.
bool axis_drag_float(
    const char* id,
    const char* axis_tag,
    UiColor axis_color,
    float* v,
    float speed,
    float vmin,
    float vmax,
    const char* fmt,
    const UiThemeFonts* fonts = nullptr,
    float drag_width = 0.0f);

// ---- Pass 5.1 Cyber-Arcade Primitives ----

// Draws an angled cut-corner obsidian plate with optional left/top glow accent strips.
void draw_chamfer_panel(
    ImDrawList* dl,
    ImVec2 p_min,
    ImVec2 p_max,
    UiColor fill,
    UiColor border,
    float cut_tl,
    float cut_tr,
    float cut_br,
    float cut_bl,
    UiColor left_accent = UiColor{0.0f, 0.0f, 0.0f, 0.0f},
    float left_accent_w = 0.0f,
    UiColor top_accent = UiColor{0.0f, 0.0f, 0.0f, 0.0f},
    float top_accent_h = 0.0f) noexcept;

// Angled cut-corner child container backed by draw_chamfer_panel.
// Always pair every begin_cyber_panel() with end_cyber_panel().
bool begin_cyber_panel(
    const char* id,
    const char* title = nullptr,
    ImVec2 size = ImVec2(0.0f, 0.0f),
    const UiThemeFonts* fonts = nullptr,
    float cut = 12.0f,
    UiColor accent = kAccentOrange);
void end_cyber_panel();

// Animated cyber-chamfer action button with smooth dt-driven hover/press glow & accent slide.
bool cyber_button(
    const char* id_and_label,
    ImVec2 size,
    CyberButtonStyle style = CyberButtonStyle::Secondary,
    const UiThemeFonts* fonts = nullptr,
    const char* subtitle = nullptr);

// Geometric double-chevron emblem + wide-tracked EDGECASE hero wordmark + animated energy rail.
void draw_edgecase_wordmark(
    ImDrawList* dl,
    ImVec2 pos,
    const UiThemeFonts& fonts,
    float anim_time) noexcept;

// Interactive 6-color player swatch row shared across Local Setup, Session Drawer & Online Lobby.
void draw_color_swatch_row(
    const char* id_prefix,
    uint8_t current_color,
    bool editable,
    uint8_t& out_color,
    bool& out_changed);

// Center-screen slanted neon parallelogram callout ribbon synced to CalloutSplashSample.
void draw_callout_ribbon(
    ImDrawList* dl,
    ImVec2 center,
    const CalloutSplashSample& sample,
    const UiThemeFonts& fonts) noexcept;

// Permanently disables Dear ImGui Ctrl+Tab / Ctrl+Shift+Tab windowing chords.
void disable_imgui_nav_windowing_shortcuts(ImGuiContext* ctx) noexcept;

// Strips GamepadFaceLeft (X / West) key events before ImGui::NewFrame() so Dear ImGui's
// NavUpdateWindowing() cannot open the dimmed 'Untitled' windowing dialog.
void strip_imgui_nav_windowing_events(ImGuiContext* ctx) noexcept;

}  // namespace edgecase::app::ui

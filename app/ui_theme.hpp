#pragma once

#include "app/ui_theme_tokens.hpp"

#include <imgui.h>

#include <string>

namespace edgecase::app::ui {

struct UiThemeFonts {
    ImFont* body{nullptr};
    ImFont* heading{nullptr};
    ImFont* mono{nullptr};
    ImFont* display{nullptr};
};

[[nodiscard]] inline ImVec4 to_imvec4(UiColor c) noexcept {
    return ImVec4(c.r, c.g, c.b, c.a);
}

[[nodiscard]] inline ImU32 to_col32(UiColor c) noexcept {
    return ImGui::ColorConvertFloat4ToU32(to_imvec4(c));
}

// Applies Edgecase's Obsidian/Graphite + Signal Orange/Warm Amber ImGui theme and builds
// the 4-slot embedded Roboto-Medium / Cousine-Regular font hierarchy.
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
void badge_pill(
    const char* text,
    UiColor bg,
    UiColor fg,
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

}  // namespace edgecase::app::ui

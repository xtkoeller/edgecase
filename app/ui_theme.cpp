#include "app/ui_theme.hpp"

#include "cousine_regular_font.inl"
#include "roboto_medium_font.inl"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace edgecase::app::ui {

void apply_edgecase_theme(UiThemeFonts& out_fonts, float pixel_density) noexcept {
    ImGui::StyleColorsDark();
    ImGuiStyle& s = ImGui::GetStyle();

    // ---- Geometry & Spatial Rhythm (4px base grid) ----
    s.WindowRounding = 6.0f;
    s.ChildRounding = 6.0f;
    s.FrameRounding = 4.0f;
    s.PopupRounding = 5.0f;
    s.ScrollbarRounding = 6.0f;
    s.GrabRounding = 4.0f;
    s.TabRounding = 4.0f;

    s.WindowBorderSize = 1.0f;
    s.ChildBorderSize = 1.0f;
    s.PopupBorderSize = 1.0f;
    s.FrameBorderSize = 1.0f;
    s.TabBorderSize = 0.0f;
    s.TabBarBorderSize = 1.0f;
    s.TabBarOverlineSize = 2.5f;
    s.SeparatorTextBorderSize = 1.0f;

    s.WindowPadding = ImVec2(12.0f, 10.0f);
    s.FramePadding = ImVec2(8.0f, 5.0f);
    s.ItemSpacing = ImVec2(8.0f, 6.0f);
    s.ItemInnerSpacing = ImVec2(6.0f, 4.0f);
    s.IndentSpacing = 16.0f;
    s.ScrollbarSize = 11.0f;
    s.GrabMinSize = 10.0f;
    s.WindowTitleAlign = ImVec2(0.0f, 0.5f);

    // ---- Neutral Obsidian / Graphite + Signal Orange / Warm Amber Palette ----
    ImVec4* c = s.Colors;
    c[ImGuiCol_Text] = to_imvec4(kTextPrimary);
    c[ImGuiCol_TextDisabled] = to_imvec4(kTextMuted);
    c[ImGuiCol_WindowBg] = to_imvec4(kBgPanel.with_alpha(0.95f));
    c[ImGuiCol_ChildBg] = to_imvec4(kBgCard);
    c[ImGuiCol_PopupBg] = to_imvec4(rgba_hex(0x16191Fu, 0.97f));
    c[ImGuiCol_Border] = to_imvec4(kBorderSubtle);
    c[ImGuiCol_BorderShadow] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);

    c[ImGuiCol_FrameBg] = to_imvec4(kBgInput);
    c[ImGuiCol_FrameBgHovered] = to_imvec4(rgba_hex(0x1A1E26u));
    c[ImGuiCol_FrameBgActive] = to_imvec4(rgba_hex(0x232833u));

    c[ImGuiCol_TitleBg] = to_imvec4(kBgVoid);
    c[ImGuiCol_TitleBgActive] = to_imvec4(rgba_hex(0x14171Cu));
    c[ImGuiCol_TitleBgCollapsed] = to_imvec4(kBgVoid.with_alpha(0.88f));
    c[ImGuiCol_MenuBarBg] = to_imvec4(kBgPanel);

    c[ImGuiCol_ScrollbarBg] = to_imvec4(kBgVoid.with_alpha(0.55f));
    c[ImGuiCol_ScrollbarGrab] = to_imvec4(rgba_hex(0x2E333Eu));
    c[ImGuiCol_ScrollbarGrabHovered] = to_imvec4(rgba_hex(0x434A59u));
    c[ImGuiCol_ScrollbarGrabActive] = to_imvec4(kAccentOrange);

    c[ImGuiCol_CheckMark] = to_imvec4(kAccentOrange);
    c[ImGuiCol_SliderGrab] = to_imvec4(kAccentOrange);
    c[ImGuiCol_SliderGrabActive] = to_imvec4(kAccentOrangeHover);

    // Default ImGui buttons = clean neutral secondary graphite
    c[ImGuiCol_Button] = to_imvec4(rgba_hex(0x21252Eu));
    c[ImGuiCol_ButtonHovered] = to_imvec4(rgba_hex(0x2D3340u));
    c[ImGuiCol_ButtonActive] = to_imvec4(rgba_hex(0x383F4Fu));

    // Collapsing headers / selectables
    c[ImGuiCol_Header] = to_imvec4(rgba_hex(0x1F232Bu));
    c[ImGuiCol_HeaderHovered] = to_imvec4(rgba_hex(0x2A303Bu));
    c[ImGuiCol_HeaderActive] = to_imvec4(rgba_hex(0x333A47u));

    c[ImGuiCol_Separator] = to_imvec4(kBorderSubtle);
    c[ImGuiCol_SeparatorHovered] = to_imvec4(kAccentOrange);
    c[ImGuiCol_SeparatorActive] = to_imvec4(kAccentOrangeHover);

    c[ImGuiCol_ResizeGrip] = to_imvec4(kBorderStrong.with_alpha(0.40f));
    c[ImGuiCol_ResizeGripHovered] = to_imvec4(kAccentOrange.with_alpha(0.80f));
    c[ImGuiCol_ResizeGripActive] = to_imvec4(kAccentOrange);

    // Tabs with native Signal Orange overline
    c[ImGuiCol_Tab] = to_imvec4(kBgPanel);
    c[ImGuiCol_TabHovered] = to_imvec4(rgba_hex(0x252A34u));
    c[ImGuiCol_TabSelected] = to_imvec4(kBgCard);
    c[ImGuiCol_TabSelectedOverline] = to_imvec4(kAccentOrange);
    c[ImGuiCol_TabDimmed] = to_imvec4(kBgPanel);
    c[ImGuiCol_TabDimmedSelected] = to_imvec4(kBgCard);
    c[ImGuiCol_TabDimmedSelectedOverline] = to_imvec4(kAccentOrange.with_alpha(0.65f));

    c[ImGuiCol_PlotLines] = to_imvec4(kAccentOrange);
    c[ImGuiCol_PlotLinesHovered] = to_imvec4(kAccentAmber);
    c[ImGuiCol_PlotHistogram] = to_imvec4(kAccentOrange);
    c[ImGuiCol_PlotHistogramHovered] = to_imvec4(kAccentAmber);

    c[ImGuiCol_TableHeaderBg] = to_imvec4(kBgCard);
    c[ImGuiCol_TableBorderStrong] = to_imvec4(kBorderStrong);
    c[ImGuiCol_TableBorderLight] = to_imvec4(kBorderSubtle);
    c[ImGuiCol_TableRowBg] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
    c[ImGuiCol_TableRowBgAlt] = to_imvec4(rgba_hex(0xFFFFFFu, 0.03f));

    c[ImGuiCol_TextSelectedBg] = to_imvec4(kAccentOrange.with_alpha(0.32f));
    c[ImGuiCol_NavHighlight] = to_imvec4(kAccentAmber);

    // ---- 4-Slot Embedded TTF Typography (HiDPI Pixel-Density Oversampling) ----
    const float density = (std::isfinite(pixel_density) && pixel_density > 0.0f)
                              ? std::clamp(pixel_density, 1.0f, 2.5f)
                              : 1.0f;

    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();

    ImFontConfig cfg{};
    cfg.OversampleH = 2;
    cfg.OversampleV = 1;
    cfg.PixelSnapH = true;

    auto load_roboto = [&](float base_px) -> ImFont* {
        return io.Fonts->AddFontFromMemoryCompressedTTF(
            RobotoMedium_compressed_data,
            static_cast<int>(RobotoMedium_compressed_size),
            std::round(base_px * density),
            &cfg);
    };
    auto load_cousine = [&](float base_px) -> ImFont* {
        return io.Fonts->AddFontFromMemoryCompressedTTF(
            CousineRegular_compressed_data,
            static_cast<int>(CousineRegular_compressed_size),
            std::round(base_px * density),
            &cfg);
    };

    out_fonts.body = load_roboto(15.0f);
    out_fonts.heading = load_roboto(17.0f);
    out_fonts.mono = load_cousine(14.0f);
    out_fonts.display = load_roboto(28.0f);

    if (out_fonts.body == nullptr) {
        out_fonts.body = io.Fonts->AddFontDefault();
    }
    if (out_fonts.heading == nullptr) {
        out_fonts.heading = out_fonts.body;
    }
    if (out_fonts.mono == nullptr) {
        out_fonts.mono = out_fonts.body;
    }
    if (out_fonts.display == nullptr) {
        out_fonts.display = out_fonts.heading;
    }

    io.FontDefault = out_fonts.body;
    io.FontGlobalScale = 1.0f / density;
}

bool begin_card(const char* id, const char* title, const UiThemeFonts* fonts) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, to_imvec4(kBgCard));
    ImGui::PushStyleColor(ImGuiCol_Border, to_imvec4(kBorderSubtle));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 6.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 8.0f));

    const bool open = ImGui::BeginChild(
        id, ImVec2(0.0f, 0.0f),
        ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);

    if (open && title != nullptr && title[0] != '\0') {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        {
            ScopedFont f(fonts != nullptr ? fonts->body : nullptr);
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const float line_h = ImGui::GetTextLineHeight();
            dl->AddRectFilled(
                ImVec2(p.x, p.y + 1.0f),
                ImVec2(p.x + 3.0f, p.y + line_h - 1.0f),
                to_col32(kAccentOrange), 1.5f);
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 9.0f);
            ImGui::TextColored(to_imvec4(kTextSecondary), "%s", title);
        }
        const ImVec2 sep_p = ImGui::GetCursorScreenPos();
        const float sep_w = std::max(1.0f, ImGui::GetContentRegionAvail().x);
        dl->AddLine(
            ImVec2(sep_p.x, sep_p.y),
            ImVec2(sep_p.x + sep_w, sep_p.y),
            to_col32(kBorderSubtle), 1.0f);
        ImGui::Dummy(ImVec2(0.0f, 3.0f));
    }

    return open;
}

void end_card() {
    ImGui::EndChild();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
    ImGui::Dummy(ImVec2(0.0f, 2.0f));
}

void section_label(const char* text, const UiThemeFonts* fonts) {
    ImGui::Spacing();
    ScopedFont f(fonts != nullptr ? fonts->body : nullptr);
    ImGui::TextColored(to_imvec4(kTextMuted), "%s", text);
}

bool primary_button(const char* label, ImVec2 size, bool small) {
    ImGui::PushStyleColor(ImGuiCol_Button, to_imvec4(kAccentOrange));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, to_imvec4(kAccentOrangeHover));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, to_imvec4(kAccentOrangeActive));
    ImGui::PushStyleColor(ImGuiCol_Text, to_imvec4(kBgVoid));
    ImGui::PushStyleColor(ImGuiCol_Border, to_imvec4(kAccentOrangeHover.with_alpha(0.55f)));
    const bool pressed = small ? ImGui::SmallButton(label) : ImGui::Button(label, size);
    ImGui::PopStyleColor(5);
    return pressed;
}

bool danger_button(const char* label, ImVec2 size, bool small) {
    ImGui::PushStyleColor(ImGuiCol_Button, to_imvec4(kDangerBg));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, to_imvec4(kDangerBgHover));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, to_imvec4(kDangerBgActive));
    ImGui::PushStyleColor(ImGuiCol_Text, to_imvec4(kDangerText));
    ImGui::PushStyleColor(ImGuiCol_Border, to_imvec4(kStatusDanger.with_alpha(0.55f)));
    const bool pressed = small ? ImGui::SmallButton(label) : ImGui::Button(label, size);
    ImGui::PopStyleColor(5);
    return pressed;
}

bool ghost_button(const char* label, ImVec2 size, bool small) {
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, to_imvec4(kBgCardHover));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, to_imvec4(rgba_hex(0x2E3440u)));
    ImGui::PushStyleColor(ImGuiCol_Text, to_imvec4(kTextSecondary));
    ImGui::PushStyleColor(ImGuiCol_Border, to_imvec4(kBorderSubtle));
    const bool pressed = small ? ImGui::SmallButton(label) : ImGui::Button(label, size);
    ImGui::PopStyleColor(5);
    return pressed;
}

bool toggle_pill(const char* label, bool active, bool small) {
    if (active) {
        return primary_button(label, ImVec2(0.0f, 0.0f), small);
    }
    ImGui::PushStyleColor(ImGuiCol_Button, to_imvec4(kBgInput));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, to_imvec4(kBgCardHover));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, to_imvec4(rgba_hex(0x2E3440u)));
    ImGui::PushStyleColor(ImGuiCol_Text, to_imvec4(kTextSecondary));
    ImGui::PushStyleColor(ImGuiCol_Border, to_imvec4(kBorderSubtle));
    const bool pressed = small ? ImGui::SmallButton(label) : ImGui::Button(label);
    ImGui::PopStyleColor(5);
    return pressed;
}

void badge_pill(
    const char* text,
    UiColor bg,
    UiColor fg,
    const UiThemeFonts* fonts,
    bool mono) {
    ScopedFont f(fonts != nullptr ? (mono ? fonts->mono : fonts->body) : nullptr);
    const ImVec2 txt_sz = ImGui::CalcTextSize(text);
    const float pad_x = 7.0f;
    const float pad_y = 2.0f;
    const ImVec2 pill_sz(txt_sz.x + pad_x * 2.0f, txt_sz.y + pad_y * 2.0f);
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::Dummy(pill_sz);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(pos, ImVec2(pos.x + pill_sz.x, pos.y + pill_sz.y), to_col32(bg), 4.0f);
    dl->AddText(ImVec2(pos.x + pad_x, pos.y + pad_y), to_col32(fg), text);
}

void status_banner(const std::string& msg) {
    if (msg.empty()) {
        return;
    }
    const bool is_err = (msg.find("Failed") != std::string::npos) || (msg.find("Error") != std::string::npos);
    const UiColor accent = is_err ? kStatusDanger : kStatusSuccess;
    const UiColor bg = is_err ? rgba_hex(0x2A1417u) : rgba_hex(0x13261Bu);

    const float avail_w = std::max(80.0f, ImGui::GetContentRegionAvail().x);
    const ImVec2 txt_sz = ImGui::CalcTextSize(msg.c_str(), nullptr, false, avail_w - 18.0f);
    const float h = txt_sz.y + 10.0f;
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(avail_w, h));

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(pos, ImVec2(pos.x + avail_w, pos.y + h), to_col32(bg), 4.0f);
    dl->AddRectFilled(pos, ImVec2(pos.x + 3.0f, pos.y + h), to_col32(accent), 2.0f);
    dl->AddRect(pos, ImVec2(pos.x + avail_w, pos.y + h), to_col32(accent.with_alpha(0.35f)), 4.0f);
    dl->AddText(
        ImGui::GetFont(), ImGui::GetFontSize(),
        ImVec2(pos.x + 10.0f, pos.y + 5.0f),
        to_col32(is_err ? kStatusDanger : kTextPrimary),
        msg.c_str(), nullptr, avail_w - 16.0f);
}

bool axis_drag_float(
    const char* id,
    const char* axis_tag,
    UiColor axis_color,
    float* v,
    float speed,
    float vmin,
    float vmax,
    const char* fmt,
    const UiThemeFonts* fonts,
    float drag_width) {
    const float frame_h = ImGui::GetFrameHeight();
    const float chip_w = 22.0f;
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(chip_w, frame_h));

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(pos, ImVec2(pos.x + chip_w, pos.y + frame_h), to_col32(axis_color), 4.0f);
    const ImVec2 tsz = ImGui::CalcTextSize(axis_tag);
    dl->AddText(
        ImVec2(pos.x + 0.5f * (chip_w - tsz.x), pos.y + 0.5f * (frame_h - tsz.y)),
        to_col32(kBgVoid),
        axis_tag);

    ImGui::SameLine(0.0f, 4.0f);
    const float w = (drag_width > 0.0f) ? drag_width : std::max(80.0f, ImGui::GetContentRegionAvail().x);
    ImGui::SetNextItemWidth(w);
    ScopedFont f(fonts != nullptr ? fonts->mono : nullptr);
    return ImGui::DragFloat(id, v, speed, vmin, vmax, fmt);
}

}  // namespace edgecase::app::ui

#include "app/ui_theme.hpp"

#include "app/renderer.hpp"
#include "cousine_regular_font.inl"
#include "roboto_medium_font.inl"

#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace edgecase::app::ui {

namespace {

[[nodiscard]] UiColor lerp_color(UiColor a, UiColor b, float t) noexcept {
    const float u = std::clamp(t, 0.0f, 1.0f);
    return UiColor{
        a.r + (b.r - a.r) * u,
        a.g + (b.g - a.g) * u,
        a.b + (b.b - a.b) * u,
        a.a + (b.a - a.a) * u,
    };
}

[[nodiscard]] UiColor scale_alpha(UiColor c, float alpha_mul) noexcept {
    return UiColor{c.r, c.g, c.b, std::clamp(c.a * alpha_mul, 0.0f, 1.0f)};
}

struct CyberBtnAnimEntry {
    ImGuiID id{0u};
    float hover_t{0.0f};
    float press_t{0.0f};
    uint32_t last_frame{0u};
};

CyberBtnAnimEntry& fetch_btn_anim(ImGuiID id, uint32_t frame) noexcept {
    static std::array<CyberBtnAnimEntry, 128> table{};
    std::size_t oldest_idx = 0u;
    uint32_t oldest_frame = 0xFFFFFFFFu;
    for (std::size_t i = 0u; i < table.size(); ++i) {
        if (table[i].id == id) {
            table[i].last_frame = frame;
            return table[i];
        }
        if (table[i].id == 0u) {
            table[i] = CyberBtnAnimEntry{id, 0.0f, 0.0f, frame};
            return table[i];
        }
        if (table[i].last_frame < oldest_frame) {
            oldest_frame = table[i].last_frame;
            oldest_idx = i;
        }
    }
    table[oldest_idx] = CyberBtnAnimEntry{id, 0.0f, 0.0f, frame};
    return table[oldest_idx];
}

void split_imgui_label(const char* raw, const char*& out_end) noexcept {
    if (raw == nullptr) {
        out_end = nullptr;
        return;
    }
    const char* hashes = std::strstr(raw, "##");
    out_end = (hashes != nullptr) ? hashes : (raw + std::strlen(raw));
}

}  // namespace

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
    c[ImGuiCol_NavWindowingHighlight] = to_imvec4(kAccentOrange);

    // ---- 6-Slot Embedded TTF Typography (HiDPI Pixel-Density Oversampling) ----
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
    out_fonts.title = load_roboto(34.0f);
    out_fonts.hero = load_roboto(52.0f);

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
    if (out_fonts.title == nullptr) {
        out_fonts.title = out_fonts.display;
    }
    if (out_fonts.hero == nullptr) {
        out_fonts.hero = out_fonts.title;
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

float calc_badge_pill_width(
    const char* text,
    const UiThemeFonts* fonts,
    bool mono) {
    ScopedFont f(fonts != nullptr ? (mono ? fonts->mono : fonts->body) : nullptr);
    const ImVec2 txt_sz = ImGui::CalcTextSize(text != nullptr ? text : "");
    return txt_sz.x + 14.0f;
}

void badge_pill(
    const char* text,
    UiColor bg,
    UiColor fg,
    const UiThemeFonts* fonts,
    bool mono,
    bool align_to_frame) {
    ScopedFont f(fonts != nullptr ? (mono ? fonts->mono : fonts->body) : nullptr);
    const ImVec2 txt_sz = ImGui::CalcTextSize(text != nullptr ? text : "");
    const float pad_x = 7.0f;
    const float pad_y = 2.0f;
    const ImVec2 pill_sz(txt_sz.x + pad_x * 2.0f, txt_sz.y + pad_y * 2.0f);
    const float frame_h = align_to_frame ? ImGui::GetFrameHeight() : pill_sz.y;
    const float row_h = std::max(frame_h, pill_sz.y);
    const float y_off = align_to_frame ? std::floor((row_h - pill_sz.y) * 0.5f) : 0.0f;
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(pill_sz.x, row_h));

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p0(pos.x, pos.y + y_off);
    dl->AddRectFilled(p0, ImVec2(p0.x + pill_sz.x, p0.y + pill_sz.y), to_col32(bg), 4.0f);
    dl->AddText(ImVec2(p0.x + pad_x, p0.y + pad_y), to_col32(fg), text != nullptr ? text : "");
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

// ---- Pass 5.1 Cyber-Arcade Primitives ----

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
    UiColor left_accent,
    float left_accent_w,
    UiColor top_accent,
    float top_accent_h) noexcept {
    if (dl == nullptr || p_max.x <= p_min.x || p_max.y <= p_min.y) {
        return;
    }

    const ChamferPoly poly = compute_chamfer_polygon(
        p_min.x, p_min.y, p_max.x, p_max.y, cut_tl, cut_tr, cut_br, cut_bl);
    ImVec2 pts[8]{};
    for (int i = 0; i < poly.count; ++i) {
        pts[i] = ImVec2(poly.pts[static_cast<std::size_t>(i)].x, poly.pts[static_cast<std::size_t>(i)].y);
    }

    if (fill.a > 0.001f) {
        dl->AddConvexPolyFilled(pts, poly.count, to_col32(fill));
    }

    // Subtle crisp top inner sheen for machined metallic depth
    const float w = p_max.x - p_min.x;
    const float h = p_max.y - p_min.y;
    const float max_cut = 0.45f * std::min(w, h);
    const float tl = std::clamp(cut_tl, 0.0f, max_cut);
    const float tr = std::clamp(cut_tr, 0.0f, max_cut);
    const float bl = std::clamp(cut_bl, 0.0f, max_cut);

    if (top_accent_h > 0.0f && top_accent.a > 0.001f) {
        const float tx0 = p_min.x + tl;
        const float tx1 = p_max.x - tr;
        if (tx1 > tx0) {
            dl->AddRectFilled(
                ImVec2(tx0, p_min.y),
                ImVec2(tx1, std::min(p_max.y, p_min.y + top_accent_h)),
                to_col32(top_accent));
        }
    } else if (fill.a > 0.25f) {
        dl->AddLine(
            ImVec2(p_min.x + tl + 1.0f, p_min.y + 1.0f),
            ImVec2(p_max.x - tr - 1.0f, p_min.y + 1.0f),
            to_col32(rgba_hex(0xFFFFFFu, 0.06f * fill.a)),
            1.0f);
    }

    if (left_accent_w > 0.0f && left_accent.a > 0.001f) {
        const float ly0 = p_min.y + tl;
        const float ly1 = p_max.y - bl;
        if (ly1 > ly0) {
            dl->AddRectFilled(
                ImVec2(p_min.x, ly0),
                ImVec2(std::min(p_max.x, p_min.x + left_accent_w), ly1),
                to_col32(left_accent));
        }
    }

    if (border.a > 0.001f) {
        dl->AddPolyline(pts, poly.count, to_col32(border), ImDrawFlags_Closed, 1.25f);
    }
}

bool begin_cyber_panel(
    const char* id,
    const char* title,
    ImVec2 size,
    const UiThemeFonts* fonts,
    float cut,
    UiColor accent) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f, 12.0f));

    ImGuiChildFlags cflags = ImGuiChildFlags_AlwaysUseWindowPadding;
    if (size.y == 0.0f) {
        cflags |= ImGuiChildFlags_AutoResizeY;
    }

    const bool open = ImGui::BeginChild(id, size, cflags);
    if (open) {
        const ImVec2 wpos = ImGui::GetWindowPos();
        const ImVec2 wsz = ImGui::GetWindowSize();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float alpha = ImGui::GetStyle().Alpha;
        draw_chamfer_panel(
            dl,
            wpos,
            ImVec2(wpos.x + wsz.x, wpos.y + wsz.y),
            scale_alpha(kBgCard.with_alpha(0.95f), alpha),
            scale_alpha(kBorderStrong.with_alpha(0.72f), alpha),
            cut, 0.0f, cut, 0.0f,
            scale_alpha(accent, alpha), 3.0f,
            UiColor{0.0f, 0.0f, 0.0f, 0.0f}, 0.0f);

        if (title != nullptr && title[0] != '\0') {
            ScopedFont f(fonts != nullptr ? fonts->heading : nullptr);
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const float line_h = ImGui::GetTextLineHeight();
            dl->AddRectFilled(
                ImVec2(p.x, p.y + 2.0f),
                ImVec2(p.x + 4.0f, p.y + line_h - 2.0f),
                to_col32(scale_alpha(accent, alpha)));
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 10.0f);
            ImGui::TextColored(to_imvec4(kTextPrimary), "%s", title);

            const ImVec2 sep_p = ImGui::GetCursorScreenPos();
            const float sep_w = std::max(1.0f, ImGui::GetContentRegionAvail().x);
            dl->AddLine(
                ImVec2(sep_p.x, sep_p.y + 1.0f),
                ImVec2(sep_p.x + sep_w, sep_p.y + 1.0f),
                to_col32(scale_alpha(accent.with_alpha(0.32f), alpha)),
                1.0f);
            ImGui::Dummy(ImVec2(0.0f, 5.0f));
        }
    }
    return open;
}

void end_cyber_panel() {
    ImGui::EndChild();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
}

bool cyber_button(
    const char* id_and_label,
    ImVec2 size,
    CyberButtonStyle style,
    const UiThemeFonts* fonts,
    const char* subtitle) {
    const char* label_end = nullptr;
    split_imgui_label(id_and_label, label_end);
    const bool has_sub = (subtitle != nullptr && subtitle[0] != '\0');

    const float avail_w = std::max(60.0f, ImGui::GetContentRegionAvail().x);
    const float w = (size.x < 0.0f) ? avail_w : ((size.x > 0.0f) ? size.x : avail_w);
    const float h = (size.y > 0.0f) ? size.y : (has_sub ? 54.0f : 38.0f);

    const ImVec2 p_min = ImGui::GetCursorScreenPos();
    const ImVec2 p_max(p_min.x + w, p_min.y + h);

    const bool clicked = ImGui::InvisibleButton(id_and_label, ImVec2(w, h), ImGuiButtonFlags_EnableNav);
    const bool focused = ImGui::IsItemFocused();
    const bool hovered = ImGui::IsItemHovered() || focused;
    const bool held = ImGui::IsItemActive();
    const ImGuiID btn_id = ImGui::GetItemID();

    const ImGuiIO& io = ImGui::GetIO();
    const float dt = std::clamp(io.DeltaTime, 0.001f, 0.1f);
    CyberBtnAnimEntry& anim = fetch_btn_anim(btn_id, static_cast<uint32_t>(ImGui::GetFrameCount()));
    const float hover_rate = hovered ? 16.0f : 11.0f;
    anim.hover_t += ((hovered ? 1.0f : 0.0f) - anim.hover_t) * (1.0f - std::exp(-dt * hover_rate));
    anim.press_t += ((held ? 1.0f : 0.0f) - anim.press_t) * (1.0f - std::exp(-dt * 26.0f));
    if (anim.hover_t < 0.002f) anim.hover_t = 0.0f;
    if (anim.press_t < 0.002f) anim.press_t = 0.0f;

    UiColor bg_idle = rgba_hex(0x181B22u, 0.94f);
    UiColor bg_hov = rgba_hex(0x232833u, 0.98f);
    UiColor bg_act = rgba_hex(0x2C3240u, 1.0f);
    UiColor border_idle = kBorderStrong.with_alpha(0.75f);
    UiColor border_hov = kAccentOrange;
    UiColor accent = kAccentOrange;
    UiColor text_col = kTextPrimary;
    UiColor sub_col = kTextMuted;

    switch (style) {
        case CyberButtonStyle::Primary:
            bg_idle = kAccentOrange;
            bg_hov = kAccentOrangeHover;
            bg_act = kAccentOrangeActive;
            border_idle = kAccentAmber.with_alpha(0.60f);
            border_hov = kAccentAmber;
            accent = kAccentAmber;
            text_col = kBgVoid;
            sub_col = rgba_hex(0x1A120Bu, 0.85f);
            break;
        case CyberButtonStyle::Secondary:
            break;
        case CyberButtonStyle::Danger:
            bg_idle = kDangerBg.with_alpha(0.94f);
            bg_hov = kDangerBgHover;
            bg_act = kDangerBgActive;
            border_idle = kStatusDanger.with_alpha(0.55f);
            border_hov = kStatusDanger;
            accent = kStatusDanger;
            text_col = kDangerText;
            sub_col = kDangerText.with_alpha(0.75f);
            break;
        case CyberButtonStyle::Success:
            bg_idle = rgba_hex(0x143322u, 0.96f);
            bg_hov = rgba_hex(0x1B4A30u, 0.99f);
            bg_act = rgba_hex(0x22603Eu, 1.0f);
            border_idle = kStatusSuccess.with_alpha(0.70f);
            border_hov = kStatusSuccess;
            accent = kStatusSuccess;
            text_col = kTextPrimary;
            sub_col = kStatusSuccess;
            break;
    }

    const float alpha = ImGui::GetStyle().Alpha;
    UiColor fill = lerp_color(bg_idle, bg_hov, anim.hover_t);
    fill = lerp_color(fill, bg_act, anim.press_t);
    UiColor border = lerp_color(border_idle, border_hov, anim.hover_t);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float cut = std::min(11.0f, h * 0.28f);
    const float left_bar_w = (style == CyberButtonStyle::Primary)
                                 ? (4.0f + 3.0f * anim.hover_t)
                                 : (3.0f + 4.5f * anim.hover_t);

    // Subtle outer neon glow halo on hover, plus unmistakable TV-readable focus ring on nav focus
    if (anim.hover_t > 0.02f && !focused) {
        draw_chamfer_panel(
            dl,
            ImVec2(p_min.x - 2.0f, p_min.y - 2.0f),
            ImVec2(p_max.x + 2.0f, p_max.y + 2.0f),
            UiColor{0.0f, 0.0f, 0.0f, 0.0f},
            scale_alpha(accent.with_alpha(0.32f * anim.hover_t), alpha),
            0.0f, cut + 1.5f, 0.0f, cut + 1.5f);
    }

    draw_chamfer_panel(
        dl,
        p_min, p_max,
        scale_alpha(fill, alpha),
        scale_alpha(border, alpha),
        0.0f, cut, 0.0f, cut,
        scale_alpha(accent, alpha), left_bar_w);

    if (focused) {
        const ChamferPoly outer_ring = compute_chamfer_polygon(
            p_min.x - 2.0f, p_min.y - 2.0f, p_max.x + 2.0f, p_max.y + 2.0f,
            0.0f, cut + 1.5f, 0.0f, cut + 1.5f);
        ImVec2 opts[8]{};
        for (int i = 0; i < outer_ring.count; ++i) {
            opts[i] = ImVec2(outer_ring.pts[static_cast<std::size_t>(i)].x, outer_ring.pts[static_cast<std::size_t>(i)].y);
        }
        dl->AddPolyline(opts, outer_ring.count, to_col32(scale_alpha(kAccentAmber, alpha)), ImDrawFlags_Closed, 2.5f);

        const ChamferPoly inner_ring = compute_chamfer_polygon(
            p_min.x, p_min.y, p_max.x, p_max.y,
            0.0f, cut, 0.0f, cut);
        ImVec2 ipts[8]{};
        for (int i = 0; i < inner_ring.count; ++i) {
            ipts[i] = ImVec2(inner_ring.pts[static_cast<std::size_t>(i)].x, inner_ring.pts[static_cast<std::size_t>(i)].y);
        }
        dl->AddPolyline(ipts, inner_ring.count, to_col32(scale_alpha(kTextPrimary.with_alpha(0.92f), alpha)), ImDrawFlags_Closed, 1.1f);
    }

    // Text alignment: left-aligned with smooth +4px slide when subtitle present, centered otherwise
    ImFont* main_font = (fonts != nullptr && fonts->heading != nullptr) ? fonts->heading : ImGui::GetFont();
    ImFont* sub_font = (fonts != nullptr && fonts->mono != nullptr) ? fonts->mono : ImGui::GetFont();
    const float main_sz_px = main_font->FontSize * ImGui::GetIO().FontGlobalScale;
    const float sub_sz_px = sub_font->FontSize * ImGui::GetIO().FontGlobalScale * 0.88f;
    const ImVec2 main_sz = main_font->CalcTextSizeA(main_sz_px, FLT_MAX, 0.0f, id_and_label, label_end);
    const float slide_x = 4.0f * anim.hover_t;

    if (has_sub) {
        const ImVec2 sub_sz = sub_font->CalcTextSizeA(sub_sz_px, FLT_MAX, 0.0f, subtitle, nullptr);
        const float block_h = main_sz.y + 2.0f + sub_sz.y;
        const float tx = p_min.x + 16.0f + slide_x;
        const float ty = p_min.y + 0.5f * (h - block_h);
        dl->AddText(main_font, main_sz_px, ImVec2(tx, ty), to_col32(scale_alpha(text_col, alpha)), id_and_label, label_end);
        dl->AddText(sub_font, sub_sz_px, ImVec2(tx, ty + main_sz.y + 2.0f), to_col32(scale_alpha(sub_col, alpha)), subtitle);
    } else {
        const float tx = p_min.x + 0.5f * (w - main_sz.x) + slide_x * 0.45f;
        const float ty = p_min.y + 0.5f * (h - main_sz.y);
        dl->AddText(main_font, main_sz_px, ImVec2(tx, ty), to_col32(scale_alpha(text_col, alpha)), id_and_label, label_end);
    }

    return clicked;
}

void draw_edgecase_wordmark(
    ImDrawList* dl,
    ImVec2 pos,
    const UiThemeFonts& fonts,
    float anim_time) noexcept {
    if (dl == nullptr) {
        return;
    }
    const float pulse = 0.5f + 0.5f * std::sin(anim_time * 2.6f);

    // Geometric double-chevron cyber blade emblem (46x46)
    const float ex = pos.x;
    const float ey = pos.y + 4.0f;
    const ImVec2 outer_wing[4] = {
        ImVec2(ex + 12.0f, ey),
        ImVec2(ex + 32.0f, ey),
        ImVec2(ex + 18.0f, ey + 42.0f),
        ImVec2(ex, ey + 42.0f),
    };
    const ImVec2 inner_blade[4] = {
        ImVec2(ex + 29.0f, ey + 8.0f),
        ImVec2(ex + 42.0f, ey + 8.0f),
        ImVec2(ex + 31.0f, ey + 42.0f),
        ImVec2(ex + 20.0f, ey + 42.0f),
    };
    dl->AddConvexPolyFilled(outer_wing, 4, to_col32(kAccentOrange));
    dl->AddConvexPolyFilled(inner_blade, 4, to_col32(lerp_color(kAccentAmber, kTextPrimary, 0.18f * pulse)));
    dl->AddPolyline(outer_wing, 4, to_col32(kAccentAmber.with_alpha(0.65f)), ImDrawFlags_Closed, 1.2f);

    // Wide-tracked bold EDGECASE hero lettering with dark drop-shadow
    ImFont* hf = (fonts.hero != nullptr) ? fonts.hero : ImGui::GetFont();
    const float scale_px = hf->FontSize * ImGui::GetIO().FontGlobalScale;
    const char* title = "EDGECASE";
    float cur_x = pos.x + 54.0f;
    const float ty = pos.y - 2.0f;
    const float tracking = 2.6f;

    for (const char* p = title; *p != '\0'; ++p) {
        const char ch_str[2] = {*p, '\0'};
        dl->AddText(hf, scale_px, ImVec2(cur_x + 2.0f, ty + 3.0f), to_col32(kBgVoid.with_alpha(0.85f)), ch_str);
        const UiColor glyph_col = (p - title >= 4) ? kAccentOrange : kTextPrimary;
        dl->AddText(hf, scale_px, ImVec2(cur_x, ty), to_col32(glyph_col), ch_str);
        cur_x += hf->CalcTextSizeA(scale_px, FLT_MAX, 0.0f, ch_str).x + tracking;
    }

    // Animated accent energy rail beneath wordmark
    const float rail_x0 = pos.x;
    const float rail_x1 = std::max(pos.x + 280.0f, cur_x - tracking);
    const float rail_y = pos.y + 54.0f;
    dl->AddRectFilled(
        ImVec2(rail_x0, rail_y),
        ImVec2(rail_x1, rail_y + 2.0f),
        to_col32(kBorderStrong.with_alpha(0.7f)));
    const float glow_len = 84.0f;
    const float sweep = std::fmod(std::max(0.0f, anim_time) * 0.35f, 1.0f);
    const float gx0 = rail_x0 + sweep * std::max(1.0f, (rail_x1 - rail_x0) - glow_len);
    dl->AddRectFilledMultiColor(
        ImVec2(rail_x0, rail_y),
        ImVec2(rail_x0 + (rail_x1 - rail_x0) * 0.42f, rail_y + 2.5f),
        to_col32(kAccentOrange),
        to_col32(kAccentAmber.with_alpha(0.8f)),
        to_col32(kAccentAmber.with_alpha(0.8f)),
        to_col32(kAccentOrange));
    dl->AddRectFilled(
        ImVec2(gx0, rail_y - 0.5f),
        ImVec2(gx0 + glow_len, rail_y + 2.5f),
        to_col32(kAccentAmber.with_alpha(0.55f + 0.30f * pulse)));
}

void draw_color_swatch_row(
    const char* id_prefix,
    uint8_t current_color,
    bool editable,
    uint8_t& out_color,
    bool& out_changed) {
    out_color = static_cast<uint8_t>(current_color % sim::kMaxPlayers);
    out_changed = false;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const char* prefix = (id_prefix != nullptr && id_prefix[0] != '\0') ? id_prefix : "ColSw";
    for (uint8_t c = 0u; c < static_cast<uint8_t>(sim::kMaxPlayers); ++c) {
        if (c > 0u) {
            ImGui::SameLine(0.0f, 5.0f);
        }
        const auto rgba = player_accent_color(c);
        const UiColor col{rgba[0], rgba[1], rgba[2], 1.0f};
        const ImVec2 p = ImGui::GetCursorScreenPos();
        constexpr float kSz = 18.0f;
        char id_buf[48]{};
        std::snprintf(id_buf, sizeof(id_buf), "##%s_%u", prefix, static_cast<unsigned>(c));
        bool hovered = false;
        bool focused = false;
        if (editable) {
            if (ImGui::InvisibleButton(id_buf, ImVec2(kSz, kSz), ImGuiButtonFlags_EnableNav)) {
                out_color = c;
                out_changed = true;
            }
            hovered = ImGui::IsItemHovered();
            focused = ImGui::IsItemFocused();
        } else {
            ImGui::Dummy(ImVec2(kSz, kSz));
        }
        const bool sel = (c == out_color);
        const ImVec2 ctr(p.x + kSz * 0.5f, p.y + kSz * 0.5f);
        dl->AddCircleFilled(ctr, sel ? 7.4f : ((hovered || focused) ? 6.6f : 5.8f), to_col32(col), 16);
        if (sel) {
            dl->AddCircle(ctr, 8.6f, to_col32(kTextPrimary), 16, 2.0f);
        } else if (hovered) {
            dl->AddCircle(ctr, 8.0f, to_col32(kTextSecondary.with_alpha(0.8f)), 16, 1.3f);
        }
        if (focused) {
            if (!sel) {
                dl->AddCircle(ctr, 8.0f, to_col32(kTextPrimary.with_alpha(0.92f)), 16, 1.1f);
            }
            dl->AddCircle(ctr, 9.4f, to_col32(kAccentAmber), 16, 2.2f);
        }
    }
}

void draw_callout_ribbon(
    ImDrawList* dl,
    ImVec2 center,
    const CalloutSplashSample& sample,
    const UiThemeFonts& fonts) noexcept {
    if (dl == nullptr || !sample.active || sample.alpha <= 0.005f || sample.text == nullptr) {
        return;
    }

    ImFont* hf = (fonts.hero != nullptr) ? fonts.hero : ImGui::GetFont();
    const float base_px = hf->FontSize * ImGui::GetIO().FontGlobalScale;
    const float scaled_px = std::clamp(base_px * sample.text_scale, 16.0f, 140.0f);
    const ImVec2 txt_sz = hf->CalcTextSizeA(scaled_px, FLT_MAX, 0.0f, sample.text, nullptr);

    const float half_w = std::max(180.0f, txt_sz.x * 0.62f + 78.0f) * std::clamp(sample.ribbon_expand, 0.15f, 1.25f);
    const float half_h = std::max(34.0f, txt_sz.y * 0.56f + 12.0f);
    const float skew = 26.0f;
    const float cx = center.x + sample.slide_x;
    const float cy = center.y;

    const ImVec2 ribbon[4] = {
        ImVec2(cx - half_w + skew, cy - half_h),
        ImVec2(cx + half_w + skew, cy - half_h),
        ImVec2(cx + half_w - skew, cy + half_h),
        ImVec2(cx - half_w - skew, cy + half_h),
    };
    dl->AddConvexPolyFilled(ribbon, 4, to_col32(kBgVoid.with_alpha(0.86f * sample.alpha)));

    // Dual neon slash rails along top and bottom edges of the parallelogram
    const UiColor rail_col = sample.accent.with_alpha(0.95f * sample.alpha);
    dl->AddLine(ribbon[0], ribbon[1], to_col32(rail_col), 3.0f);
    dl->AddLine(ribbon[3], ribbon[2], to_col32(rail_col), 3.0f);

    // Subtle accent side chevrons
    const ImVec2 left_cap[4] = {
        ribbon[0],
        ImVec2(ribbon[0].x + 10.0f, ribbon[0].y),
        ImVec2(ribbon[3].x + 10.0f, ribbon[3].y),
        ribbon[3],
    };
    dl->AddConvexPolyFilled(left_cap, 4, to_col32(rail_col));

    const ImVec2 tpos(cx - txt_sz.x * 0.5f, cy - txt_sz.y * 0.5f);
    dl->AddText(
        hf, scaled_px,
        ImVec2(tpos.x + 3.0f, tpos.y + 4.0f),
        to_col32(kBgVoid.with_alpha(0.92f * sample.alpha)),
        sample.text);
    dl->AddText(
        hf, scaled_px,
        tpos,
        to_col32(lerp_color(sample.accent, kTextPrimary, 0.35f).with_alpha(sample.alpha)),
        sample.text);
}

void disable_imgui_nav_windowing_shortcuts(ImGuiContext* ctx) noexcept {
    if (ctx == nullptr) {
        return;
    }
    ctx->ConfigNavWindowingKeyNext = 0;
    ctx->ConfigNavWindowingKeyPrev = 0;
}

void strip_imgui_nav_windowing_events(ImGuiContext* ctx) noexcept {
    if (ctx == nullptr) {
        return;
    }
    int write_idx = 0;
    for (int read_idx = 0; read_idx < ctx->InputEventsQueue.Size; ++read_idx) {
        const ImGuiInputEvent& ie = ctx->InputEventsQueue[read_idx];
        if (ie.Type == ImGuiInputEventType_Key &&
            should_drop_imgui_nav_windowing_key(
                static_cast<int>(ie.Key.Key),
                static_cast<int>(ImGuiKey_GamepadFaceLeft))) {
            continue;
        }
        if (write_idx != read_idx) {
            ctx->InputEventsQueue[write_idx] = ie;
        }
        ++write_idx;
    }
    ctx->InputEventsQueue.resize(write_idx);
    ctx->NavWindowingTarget = nullptr;
    ctx->NavWindowingTargetAnim = nullptr;
}

}  // namespace edgecase::app::ui

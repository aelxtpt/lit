#include "gui/UiKit.hpp"

#include "implot.h"

#include <cstdarg>

namespace lt::ui
{
namespace
{

constexpr ImVec4 rgba(int r, int g, int b, float a = 1.0F)
{
    return ImVec4(static_cast<float>(r) / 255.0F, static_cast<float>(g) / 255.0F, static_cast<float>(b) / 255.0F, a);
}

Palette make_palette()
{
    return Palette{
            rgba(18, 21, 22),    // bg
            rgba(30, 34, 35),    // bg_alt
            rgba(39, 44, 45),    // panel
            rgba(54, 61, 62),    // panel_hover
            rgba(70, 78, 78),    // panel_active
            rgba(74, 82, 82),    // border
            rgba(112, 122, 121), // border_strong
            rgba(224, 226, 224), // text
            rgba(154, 164, 162), // text_muted
            rgba(109, 190, 224), // accent
            rgba(137, 211, 242), // accent_hover
            rgba(105, 116, 115), // selection
            rgba(78, 215, 130),  // success
            rgba(230, 174, 78),  // warning
            rgba(232, 91, 87),   // danger
            rgba(226, 156, 80),  // orange
    };
}

ImVec4 with_alpha(ImVec4 color, float alpha)
{
    color.w = alpha;
    return color;
}

ImVec4 blend(ImVec4 lhs, ImVec4 rhs, float amount)
{
    float const keep = 1.0F - amount;
    return ImVec4(lhs.x * keep + rhs.x * amount,
                  lhs.y * keep + rhs.y * amount,
                  lhs.z * keep + rhs.z * amount,
                  lhs.w * keep + rhs.w * amount);
}

} // namespace

Palette const& palette()
{
    static Palette const value = make_palette();
    return value;
}

void apply_binary_ninja_theme(float scale)
{
    ImGuiStyle& style = ImGui::GetStyle();
    auto const& p = palette();

    style.WindowPadding = ImVec2(10.0F, 8.0F);
    style.FramePadding = ImVec2(8.0F, 5.0F);
    style.CellPadding = ImVec2(7.0F, 4.0F);
    style.ItemSpacing = ImVec2(8.0F, 6.0F);
    style.ItemInnerSpacing = ImVec2(6.0F, 4.0F);
    style.TouchExtraPadding = ImVec2(0.0F, 0.0F);
    style.IndentSpacing = 16.0F;
    style.ScrollbarSize = 13.0F;
    style.GrabMinSize = 10.0F;

    style.WindowRounding = 8.0F;
    style.ChildRounding = 8.0F;
    style.FrameRounding = 5.0F;
    style.PopupRounding = 8.0F;
    style.ScrollbarRounding = 8.0F;
    style.GrabRounding = 5.0F;
    style.TabRounding = 5.0F;
    style.WindowBorderSize = 1.0F;
    style.ChildBorderSize = 1.0F;
    style.PopupBorderSize = 1.0F;
    style.FrameBorderSize = 1.0F;
    style.TabBorderSize = 0.0F;
    style.SeparatorTextBorderSize = 1.0F;
    style.SeparatorTextAlign = ImVec2(0.0F, 0.5F);
    style.SeparatorTextPadding = ImVec2(10.0F, 4.0F);
    style.ScaleAllSizes(scale);
    style.FontScaleDpi = scale;

    ImVec4* colors = style.Colors;
    colors[ImGuiCol_Text] = p.text;
    colors[ImGuiCol_TextDisabled] = p.text_muted;
    colors[ImGuiCol_WindowBg] = p.bg_alt;
    colors[ImGuiCol_ChildBg] = p.bg;
    colors[ImGuiCol_PopupBg] = p.panel;
    colors[ImGuiCol_Border] = p.border;
    colors[ImGuiCol_BorderShadow] = with_alpha(p.bg, 0.0F);
    colors[ImGuiCol_FrameBg] = rgba(20, 24, 25);
    colors[ImGuiCol_FrameBgHovered] = blend(p.panel_hover, p.accent, 0.10F);
    colors[ImGuiCol_FrameBgActive] = blend(p.panel_active, p.accent, 0.16F);
    colors[ImGuiCol_TitleBg] = rgba(45, 49, 50);
    colors[ImGuiCol_TitleBgActive] = rgba(51, 56, 57);
    colors[ImGuiCol_TitleBgCollapsed] = rgba(37, 41, 42);
    colors[ImGuiCol_MenuBarBg] = p.panel;
    colors[ImGuiCol_ScrollbarBg] = rgba(22, 25, 26);
    colors[ImGuiCol_ScrollbarGrab] = rgba(83, 91, 91);
    colors[ImGuiCol_ScrollbarGrabHovered] = rgba(105, 116, 115);
    colors[ImGuiCol_ScrollbarGrabActive] = p.accent;
    colors[ImGuiCol_CheckMark] = p.accent_hover;
    colors[ImGuiCol_SliderGrab] = p.accent;
    colors[ImGuiCol_SliderGrabActive] = p.accent_hover;
    colors[ImGuiCol_Button] = rgba(74, 80, 80);
    colors[ImGuiCol_ButtonHovered] = rgba(91, 100, 100);
    colors[ImGuiCol_ButtonActive] = rgba(111, 123, 122);
    colors[ImGuiCol_Header] = with_alpha(p.selection, 0.82F);
    colors[ImGuiCol_HeaderHovered] = blend(p.selection, p.accent, 0.18F);
    colors[ImGuiCol_HeaderActive] = blend(p.selection, p.accent, 0.28F);
    colors[ImGuiCol_Separator] = p.border;
    colors[ImGuiCol_SeparatorHovered] = p.accent;
    colors[ImGuiCol_SeparatorActive] = p.accent_hover;
    colors[ImGuiCol_ResizeGrip] = with_alpha(p.accent, 0.28F);
    colors[ImGuiCol_ResizeGripHovered] = with_alpha(p.accent, 0.65F);
    colors[ImGuiCol_ResizeGripActive] = p.accent_hover;
    colors[ImGuiCol_Tab] = rgba(55, 60, 61);
    colors[ImGuiCol_TabHovered] = blend(p.panel_hover, p.orange, 0.22F);
    colors[ImGuiCol_TabSelected] = blend(p.panel_active, p.orange, 0.48F);
    colors[ImGuiCol_TabSelectedOverline] = p.orange;
    colors[ImGuiCol_TabDimmed] = rgba(42, 47, 48);
    colors[ImGuiCol_TabDimmedSelected] = blend(rgba(58, 65, 65), p.orange, 0.28F);
    colors[ImGuiCol_TabDimmedSelectedOverline] = with_alpha(p.orange, 0.72F);
    colors[ImGuiCol_DockingPreview] = with_alpha(p.accent, 0.45F);
    colors[ImGuiCol_DockingEmptyBg] = p.bg;
    colors[ImGuiCol_PlotLines] = p.accent;
    colors[ImGuiCol_PlotLinesHovered] = p.accent_hover;
    colors[ImGuiCol_PlotHistogram] = p.orange;
    colors[ImGuiCol_PlotHistogramHovered] = p.warning;
    colors[ImGuiCol_TableHeaderBg] = rgba(52, 57, 58);
    colors[ImGuiCol_TableBorderStrong] = p.border_strong;
    colors[ImGuiCol_TableBorderLight] = rgba(58, 64, 64);
    colors[ImGuiCol_TableRowBg] = rgba(18, 21, 22);
    colors[ImGuiCol_TableRowBgAlt] = rgba(27, 31, 32);
    colors[ImGuiCol_TextLink] = p.accent_hover;
    colors[ImGuiCol_TextSelectedBg] = with_alpha(p.accent, 0.30F);
    colors[ImGuiCol_DragDropTarget] = p.accent_hover;
    colors[ImGuiCol_NavHighlight] = p.accent;
    colors[ImGuiCol_ModalWindowDimBg] = rgba(0, 0, 0, 0.50F);

    ImPlotStyle& plot_style = ImPlot::GetStyle();
    plot_style.PlotPadding = ImVec2(10.0F, 8.0F);
    plot_style.LabelPadding = ImVec2(5.0F, 5.0F);
    plot_style.LegendPadding = ImVec2(8.0F, 6.0F);
    plot_style.LegendInnerPadding = ImVec2(6.0F, 4.0F);
    plot_style.PlotBorderSize = 1.0F;
    plot_style.MinorAlpha = 0.28F;
    plot_style.MajorTickLen = ImVec2(6.0F, 6.0F);
    plot_style.MinorTickLen = ImVec2(3.0F, 3.0F);
    plot_style.Colors[ImPlotCol_FrameBg] = rgba(16, 19, 20);
    plot_style.Colors[ImPlotCol_PlotBg] = rgba(14, 17, 18);
    plot_style.Colors[ImPlotCol_PlotBorder] = p.border;
    plot_style.Colors[ImPlotCol_LegendBg] = with_alpha(p.panel, 0.90F);
    plot_style.Colors[ImPlotCol_LegendBorder] = p.border;
    plot_style.Colors[ImPlotCol_LegendText] = p.text;
    plot_style.Colors[ImPlotCol_TitleText] = p.text;
    plot_style.Colors[ImPlotCol_InlayText] = p.text_muted;
    plot_style.Colors[ImPlotCol_AxisText] = p.text_muted;
    plot_style.Colors[ImPlotCol_AxisGrid] = rgba(80, 88, 88, 0.55F);
    plot_style.Colors[ImPlotCol_AxisTick] = p.border_strong;
    plot_style.Colors[ImPlotCol_AxisBg] = with_alpha(p.bg, 0.0F);
    plot_style.Colors[ImPlotCol_AxisBgHovered] = with_alpha(p.selection, 0.45F);
    plot_style.Colors[ImPlotCol_AxisBgActive] = with_alpha(p.selection, 0.65F);
    plot_style.Colors[ImPlotCol_Selection] = with_alpha(p.accent, 0.28F);
    plot_style.Colors[ImPlotCol_Crosshairs] = p.accent_hover;
}

ImVec4 tone_color(Tone tone)
{
    auto const& p = palette();
    switch (tone)
    {
        case Tone::accent:
            return p.accent;
        case Tone::success:
            return p.success;
        case Tone::warning:
            return p.warning;
        case Tone::danger:
            return p.danger;
        case Tone::neutral:
            return p.panel_hover;
    }
    return p.panel_hover;
}

ImVec4 status_color(bool ok)
{
    return ok ? palette().success : palette().danger;
}

ImVec4 severity_color(double score)
{
    if (score >= 0.70)
    {
        return palette().danger;
    }
    if (score >= 0.35)
    {
        return palette().warning;
    }
    return palette().success;
}

bool button(char const* label, Tone tone, ImVec2 size)
{
    auto const base = tone_color(tone);
    ImGui::PushStyleColor(ImGuiCol_Button, with_alpha(base, tone == Tone::neutral ? 0.45F : 0.60F));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, with_alpha(base, 0.82F));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, base);
    bool const pressed = ImGui::Button(label, size);
    ImGui::PopStyleColor(3);
    return pressed;
}

bool begin_panel(char const* id, ImVec2 size)
{
    auto const& p = palette();
    ImGui::PushStyleColor(ImGuiCol_ChildBg, p.panel);
    ImGui::PushStyleColor(ImGuiCol_Border, p.border);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0F);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0F);
    return ImGui::BeginChild(id, size, ImGuiChildFlags_Borders);
}

void end_panel()
{
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
}

void section(char const* label)
{
    ImGui::PushStyleColor(ImGuiCol_Text, palette().accent);
    ImGui::SeparatorText(label);
    ImGui::PopStyleColor();
}

void muted_text(char const* fmt, ...)
{
    ImGui::PushStyleColor(ImGuiCol_Text, palette().text_muted);
    va_list args;
    va_start(args, fmt);
    ImGui::TextV(fmt, args);
    va_end(args);
    ImGui::PopStyleColor();
}

void accent_text(char const* fmt, ...)
{
    ImGui::PushStyleColor(ImGuiCol_Text, palette().accent);
    va_list args;
    va_start(args, fmt);
    ImGui::TextV(fmt, args);
    va_end(args);
    ImGui::PopStyleColor();
}

} // namespace lt::ui

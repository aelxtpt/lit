#pragma once

#include "imgui.h"

namespace lt::ui
{

struct Palette
{
    ImVec4 bg;
    ImVec4 bg_alt;
    ImVec4 panel;
    ImVec4 panel_hover;
    ImVec4 panel_active;
    ImVec4 border;
    ImVec4 border_strong;
    ImVec4 text;
    ImVec4 text_muted;
    ImVec4 accent;
    ImVec4 accent_hover;
    ImVec4 selection;
    ImVec4 success;
    ImVec4 warning;
    ImVec4 danger;
    ImVec4 orange;
};

enum class Tone
{
    neutral,
    accent,
    success,
    warning,
    danger,
};

[[nodiscard]] Palette const& palette();
void apply_binary_ninja_theme(float scale);
[[nodiscard]] ImVec4 tone_color(Tone tone);
[[nodiscard]] ImVec4 status_color(bool ok);
[[nodiscard]] ImVec4 severity_color(double score);

bool button(char const* label, Tone tone = Tone::neutral, ImVec2 size = ImVec2(0.0F, 0.0F));
bool begin_panel(char const* id, ImVec2 size = ImVec2(0.0F, 0.0F));
void end_panel();
void section(char const* label);
void muted_text(char const* fmt, ...);
void accent_text(char const* fmt, ...);

} // namespace lt::ui

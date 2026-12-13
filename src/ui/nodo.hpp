// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "imgui.h"
#include <filesystem>
#include <string>

namespace lab::nodo {
// NodoUI: one type scale, spacing rhythm and semantic palette for every surface.
namespace color {
inline constexpr ImVec4 canvas{0.075f, 0.086f, 0.091f, 1};
inline constexpr ImVec4 panel{0.105f, 0.118f, 0.123f, 1};
inline constexpr ImVec4 raised{0.135f, 0.151f, 0.156f, 1};
inline constexpr ImVec4 line{0.20f, 0.231f, 0.235f, 1};
inline constexpr ImVec4 text{0.88f, 0.91f, 0.90f, 1};
inline constexpr ImVec4 muted{0.61f, 0.67f, 0.65f, 1};
inline constexpr ImVec4 accent{0.64f, 0.79f, 0.71f, 1};
inline constexpr ImVec4 selected{0.19f, 0.28f, 0.24f, 1};
inline constexpr ImVec4 warning{0.88f, 0.72f, 0.47f, 1};
}
struct Fonts { ImFont* body = nullptr; ImFont* medium = nullptr; ImFont* code = nullptr; ImFont* micro = nullptr; };
Fonts loadFonts();
void apply(bool compact);
void mark(ImVec2 pos, float size);
void heading(const Fonts& fonts, const char* text, float size = 24);
void eyebrow(const Fonts& fonts, const char* text);
void muted(const char* text);
void mono(const Fonts& fonts, const char* text);
void badge(const char* text, ImVec4 foreground = color::accent);
void rule();
bool button(const char* glyph, const char* text, const char* tooltip = nullptr, bool primary = false, ImVec2 size = {});
// Icon-only tool toggle for compact tool rows; always carries a tooltip.
bool tool(const char* glyph, bool active, const char* tooltip);
float empty(const Fonts& fonts, const char* glyph, const char* title, const char* description, float maxWidth = 280);
}

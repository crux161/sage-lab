// SPDX-License-Identifier: MPL-2.0
#include "nodo.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <stdexcept>

namespace lab::nodo {
namespace {
std::filesystem::path assets() {
    const char* path = SDL_GetBasePath();
    if (!path) throw std::runtime_error(SDL_GetError());
    const std::filesystem::path base(path);
    for (const auto& candidate : {base / "nodo", base / "resources/nodo", base / "../Resources/nodo", base / "../share/sage-lab/nodo"})
        if (std::filesystem::is_regular_file(candidate / "fonts/MPLUS2-Regular.ttf")) return candidate;
    throw std::runtime_error("NodoUI fonts are missing from the application resources. Rebuild the app bundle.");
}
}
Fonts loadFonts() {
    auto root = assets(); auto& io = ImGui::GetIO();
    auto add = [&](const char* file, float size) {
        auto font = io.Fonts->AddFontFromFileTTF((root / file).string().c_str(), size);
        if (!font) throw std::runtime_error(std::string("Cannot load NodoUI font: ") + file);
        return font;
    };
    auto icons = [&] {
        static const ImWchar ranges[] = {0xe000, 0xf8ff, 0};
        ImFontConfig config{}; config.MergeMode = true; config.GlyphOffset = {0, 2}; config.GlyphMinAdvanceX = 20;
        if (!io.Fonts->AddFontFromFileTTF((root / "icons/Phosphor.ttf").string().c_str(), 19, &config, ranges))
            throw std::runtime_error("Cannot load Phosphor icons");
    };
    Fonts fonts;
    fonts.body = add("fonts/MPLUS2-Regular.ttf", 18); icons();
    fonts.medium = add("fonts/MPLUS2-Medium.ttf", 18); icons();
    fonts.code = add("fonts/MPLUS1Code.ttf", 16);
    ImFontConfig micro{}; micro.PixelSnapH = true; micro.OversampleH = 1; micro.OversampleV = 1;
    fonts.micro = io.Fonts->AddFontFromFileTTF((root / "fonts/GeistPixel.ttf").string().c_str(), 13, &micro);
    if (!fonts.micro) throw std::runtime_error("Cannot load Geist Pixel microtype");
    io.FontDefault = fonts.body;
    return fonts;
}
void apply(bool compact) {
    ImGuiStyle& s = ImGui::GetStyle();
    s = ImGuiStyle();
    s.FontSizeBase = 18;
    s.WindowPadding = compact ? ImVec2(12, 10) : ImVec2(16, 14);
    s.FramePadding = compact ? ImVec2(9, 5) : ImVec2(11, 7);
    s.ItemSpacing = compact ? ImVec2(8, 7) : ImVec2(10, 10);
    s.ItemInnerSpacing = {7, 5}; s.CellPadding = {10, 7};
    s.WindowRounding = 7; s.ChildRounding = 6; s.FrameRounding = 4;
    s.PopupRounding = 7; s.ScrollbarRounding = 4; s.GrabRounding = 3; s.TabRounding = 3;
    s.WindowBorderSize = 1; s.ChildBorderSize = 1; s.PopupBorderSize = 1; s.FrameBorderSize = 0;
    s.ScrollbarSize = 11; s.GrabMinSize = 10; s.DockingSeparatorSize = 3;
    s.TabBarBorderSize = 1; s.TabBorderSize = 0; s.WindowMenuButtonPosition = ImGuiDir_None;
    s.ColorButtonPosition = ImGuiDir_Right; s.DisabledAlpha = 0.5f;
    auto* c = s.Colors;
    c[ImGuiCol_Text] = color::text; c[ImGuiCol_TextDisabled] = color::muted;
    c[ImGuiCol_WindowBg] = color::panel; c[ImGuiCol_ChildBg] = color::canvas;
    c[ImGuiCol_PopupBg] = color::raised; c[ImGuiCol_Border] = color::line; c[ImGuiCol_BorderShadow] = {0,0,0,0};
    c[ImGuiCol_FrameBg] = color::canvas; c[ImGuiCol_FrameBgHovered] = color::raised; c[ImGuiCol_FrameBgActive] = {0.17f,0.21f,0.20f,1};
    c[ImGuiCol_TitleBg] = color::panel; c[ImGuiCol_TitleBgActive] = color::panel; c[ImGuiCol_TitleBgCollapsed] = color::panel;
    c[ImGuiCol_MenuBarBg] = color::canvas;
    c[ImGuiCol_ScrollbarBg] = color::panel; c[ImGuiCol_ScrollbarGrab] = color::line;
    c[ImGuiCol_ScrollbarGrabHovered] = {0.32f,0.37f,0.35f,1}; c[ImGuiCol_ScrollbarGrabActive] = color::muted;
    c[ImGuiCol_CheckMark] = color::accent; c[ImGuiCol_SliderGrab] = color::accent; c[ImGuiCol_SliderGrabActive] = color::text;
    c[ImGuiCol_Button] = color::raised; c[ImGuiCol_ButtonHovered] = {0.20f,0.26f,0.23f,1}; c[ImGuiCol_ButtonActive] = color::selected;
    c[ImGuiCol_Header] = color::selected; c[ImGuiCol_HeaderHovered] = {0.20f,0.28f,0.24f,1}; c[ImGuiCol_HeaderActive] = {0.25f,0.36f,0.30f,1};
    c[ImGuiCol_Separator] = color::line; c[ImGuiCol_SeparatorHovered] = color::muted; c[ImGuiCol_SeparatorActive] = color::accent;
    c[ImGuiCol_ResizeGrip] = {0,0,0,0}; c[ImGuiCol_ResizeGripHovered] = color::selected; c[ImGuiCol_ResizeGripActive] = color::accent;
    c[ImGuiCol_Tab] = color::panel; c[ImGuiCol_TabHovered] = color::raised; c[ImGuiCol_TabSelected] = color::raised;
    c[ImGuiCol_TabSelectedOverline] = color::accent; c[ImGuiCol_TabDimmed] = color::panel;
    c[ImGuiCol_TabDimmedSelected] = color::raised; c[ImGuiCol_TabDimmedSelectedOverline] = color::line;
    c[ImGuiCol_DockingPreview] = {0.64f,0.79f,0.71f,0.35f}; c[ImGuiCol_DockingEmptyBg] = color::canvas;
    c[ImGuiCol_TableHeaderBg] = color::raised; c[ImGuiCol_TableBorderStrong] = color::line;
    c[ImGuiCol_TableBorderLight] = {0.16f,0.18f,0.18f,1}; c[ImGuiCol_TableRowBg] = {0,0,0,0}; c[ImGuiCol_TableRowBgAlt] = {1,1,1,0.018f};
    c[ImGuiCol_TextSelectedBg] = {0.35f,0.52f,0.43f,0.5f}; c[ImGuiCol_NavCursor] = color::accent;
    c[ImGuiCol_ModalWindowDimBg] = {0.025f,0.035f,0.03f,0.65f};
}
void mark(ImVec2 p, float size) {
    auto* d = ImGui::GetWindowDrawList(); const ImU32 c = ImGui::ColorConvertFloat4ToU32(color::accent);
    auto point = [&](float x, float y) { return ImVec2(p.x + x * size, p.y + y * size); };
    d->AddBezierCubic(point(.23f,.27f), point(.56f,-.10f), point(1.10f,.48f), point(.65f,.67f), c, 1.6f);
    d->AddBezierCubic(point(.65f,.67f), point(.18f,1.20f), point(-.10f,.40f), point(.39f,.36f), c, 1.6f);
    d->AddBezierCubic(point(.39f,.36f), point(.95f,.22f), point(.68f,1.00f), point(.23f,.72f), c, 1.6f);
}
void heading(const Fonts& fonts, const char* text, float size) { ImGui::PushFont(fonts.medium, size); ImGui::TextUnformatted(text); ImGui::PopFont(); }
void eyebrow(const Fonts& fonts, const char* text) { ImGui::PushFont(fonts.micro, 13); ImGui::TextColored(color::muted, "%s", text); ImGui::PopFont(); }
void muted(const char* text) { ImGui::PushStyleColor(ImGuiCol_Text, color::muted); ImGui::TextWrapped("%s", text); ImGui::PopStyleColor(); }
void mono(const Fonts& fonts, const char* text) { ImGui::PushFont(fonts.code, 16); ImGui::TextWrapped("%s", text); ImGui::PopFont(); }
void badge(const char* text, ImVec4 foreground) {
    const auto textSize = ImGui::CalcTextSize(text); const auto p = ImGui::GetCursorScreenPos();
    auto background = foreground; background.w = 0.10f;
    ImGui::GetWindowDrawList()->AddRectFilled(p, {p.x + textSize.x + 16, p.y + textSize.y + 8}, ImGui::ColorConvertFloat4ToU32(background), 4);
    ImGui::SetCursorScreenPos({p.x + 8, p.y + 4}); ImGui::TextColored(foreground, "%s", text);
    ImGui::SetCursorScreenPos(p); ImGui::Dummy({textSize.x + 16, textSize.y + 8});
}
void rule() { ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing(); }
bool button(const char* glyph, const char* text, const char* tooltip, bool primary, ImVec2 size) {
    const std::string label = std::string(glyph) + "  " + text;
    if (primary) {
        ImGui::PushStyleColor(ImGuiCol_Button, color::accent); ImGui::PushStyleColor(ImGuiCol_ButtonHovered, {0.75f,0.87f,0.80f,1});
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, {0.53f,0.70f,0.61f,1}); ImGui::PushStyleColor(ImGuiCol_Text, {0.065f,0.11f,0.085f,1});
    }
    const bool pressed = ImGui::Button(label.c_str(), size);
    if (primary) ImGui::PopStyleColor(4);
    if (tooltip && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s", tooltip);
    return pressed;
}
bool tool(const char* glyph, bool active, const char* tooltip) {
    if (active) {
        ImGui::PushStyleColor(ImGuiCol_Button, color::selected);
        ImGui::PushStyleColor(ImGuiCol_Text, color::accent);
    }
    ImGui::PushID(tooltip);
    const float side = ImGui::GetFrameHeight() + 6;
    const bool pressed = ImGui::Button(glyph, {side, side});
    ImGui::PopID();
    if (active) ImGui::PopStyleColor(2);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s", tooltip);
    return pressed;
}
float empty(const Fonts& fonts, const char* glyph, const char* title, const char* description, float maxWidth) {
    auto available = ImGui::GetContentRegionAvail(); auto cursor = ImGui::GetCursorPos();
    float width = std::max(100.0f, std::min(maxWidth, available.x - 24));
    const float left = cursor.x + std::max(0.0f, (available.x - width) * 0.5f);
    ImGui::SetCursorPos({left, cursor.y + std::max(16.0f, (available.y - 170) * 0.36f)});
    ImGui::BeginGroup(); ImGui::PushFont(fonts.body, 32); ImGui::TextColored(color::muted, "%s", glyph); ImGui::PopFont();
    ImGui::Spacing(); heading(fonts, title, 21);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width); muted(description); ImGui::PopTextWrapPos();
    ImGui::EndGroup();
    return left;
}
}

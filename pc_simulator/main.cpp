#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d11.h>
#include <dwmapi.h>

#include "imgui.h"
#include "backends/imgui_impl_dx11.h"
#include "backends/imgui_impl_win32.h"

#include "d991_sim_core.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

struct KeyLabel {
    const char *primary;
    const char *shift;
    const char *alpha;
};

enum class KeyStyle : uint8_t {
    Function,
    Number,
    Operator,
    Action,
    On,
    NavLeft,
    NavUp,
    NavDown,
    NavRight
};

struct KeyRect {
    ImVec2 position;
    ImVec2 size;
};

static const KeyLabel kLabels[9][6] = {
    {{"SHIFT", "", ""}, {"ALPHA", "", ""}, {"", "", ""}, {"", "", ""},
     {"MENU", "SETUP", ""}, {"ON", "", ""}},
    {{"OPTN", "", ""}, {"CALC", "SOLVE", "="}, {"", "", ""}, {"", "", ""},
     {u8"∫", "d/dx", ":"}, {"x", u8"Σ", ""}},
    {{"a b/c", "MIX", "R"}, {u8"√", u8"∛", ""}, {u8"x²", u8"x³", "DEC"},
     {u8"x^", "root", "HEX"}, {"log", u8"10ˣ", "BIN"}, {"ln", u8"eˣ", "OCT"}},
    {{"(-)", "log", "A"}, {u8"°′″", "FACT", "B"}, {u8"x⁻¹", "x!", "C"},
     {"sin", u8"sin⁻¹", "D"}, {"cos", u8"cos⁻¹", "E"}, {"tan", u8"tan⁻¹", "F"}},
    {{"STO", "RCL", ""}, {"ENG", u8"←", "i"}, {"(", "Abs", ","},
     {")", ",", "X"}, {u8"S↔D", "a/b", "y"}, {"M+", "M-", "M"}},
    {{"7", "CONST", ""}, {"8", "CONV", ""}, {"9", "RESET", ""},
     {"DEL", "INS", "UNDO"}, {"AC", "OFF", ""}, {"", "", ""}},
    {{"4", "", ""}, {"5", "", ""}, {"6", "", ""},
     {u8"×", "nPr", ""}, {u8"÷", "nCr", ""}, {"", "", ""}},
    {{"1", "", ""}, {"2", "", ""}, {"3", "", ""},
     {"+", "Pol", ""}, {u8"−", "Rec", ""}, {"", "", ""}},
    {{"0", "Rnd", ""}, {".", "Ran#", "RanInt"}, {u8"×10ˣ", u8"π", "e"},
     {"Ans", "%", ""}, {"=", u8"≈", ""}, {"", "", ""}}
};

static ID3D11Device *gDevice = nullptr;
static ID3D11DeviceContext *gDeviceContext = nullptr;
static IDXGISwapChain *gSwapChain = nullptr;
static ID3D11RenderTargetView *gRenderTargetView = nullptr;
static ImFont *gFontSmall = nullptr;
static ImFont *gFontMain = nullptr;
static ImFont *gFontBrand = nullptr;
static ImFont *gFontLcdIcons = nullptr;
static ImVector<ImWchar> gGlyphRanges;
static bool gImGuiReady = false;
static bool gShowInternal = false;
static bool gStateWritten = false;
static bool gInSizeMove = false;

static void create_render_target()
{
    ID3D11Texture2D *back_buffer = nullptr;
    if (SUCCEEDED(gSwapChain->GetBuffer(0, IID_PPV_ARGS(&back_buffer)))) {
        gDevice->CreateRenderTargetView(back_buffer, nullptr, &gRenderTargetView);
        back_buffer->Release();
    }
}

static void cleanup_render_target()
{
    if (gRenderTargetView != nullptr) {
        gRenderTargetView->Release();
        gRenderTargetView = nullptr;
    }
}

static bool create_device(HWND window)
{
    DXGI_SWAP_CHAIN_DESC swap_desc = {};
    swap_desc.BufferCount = 2;
    swap_desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    swap_desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    swap_desc.OutputWindow = window;
    swap_desc.SampleDesc.Count = 1;
    swap_desc.Windowed = TRUE;
    swap_desc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    const D3D_FEATURE_LEVEL requested[] = {
        D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_0
    };
    D3D_FEATURE_LEVEL selected;
    HRESULT result = D3D11CreateDeviceAndSwapChain(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, requested,
        static_cast<UINT>(sizeof(requested) / sizeof(requested[0])),
        D3D11_SDK_VERSION, &swap_desc, &gSwapChain, &gDevice,
        &selected, &gDeviceContext);
    if (FAILED(result)) return false;
    create_render_target();
    return gRenderTargetView != nullptr;
}

static void cleanup_device()
{
    cleanup_render_target();
    if (gSwapChain != nullptr) { gSwapChain->Release(); gSwapChain = nullptr; }
    if (gDeviceContext != nullptr) { gDeviceContext->Release(); gDeviceContext = nullptr; }
    if (gDevice != nullptr) { gDevice->Release(); gDevice = nullptr; }
}

static ImU32 mix_color(ImU32 color, int delta)
{
    int r = static_cast<int>((color >> IM_COL32_R_SHIFT) & 0xffu) + delta;
    int g = static_cast<int>((color >> IM_COL32_G_SHIFT) & 0xffu) + delta;
    int b = static_cast<int>((color >> IM_COL32_B_SHIFT) & 0xffu) + delta;
    return IM_COL32(std::clamp(r, 0, 255), std::clamp(g, 0, 255),
                    std::clamp(b, 0, 255), 255);
}

static void centered_text(ImDrawList *draw, ImFont *font, const char *text,
                          ImVec2 center, ImU32 color)
{
    if (text == nullptr || text[0] == '\0') return;
    const ImVec2 size = font->CalcTextSizeA(font->LegacySize, FLT_MAX, 0.0f, text);
    draw->AddText(font, font->LegacySize,
                  ImVec2(std::floor(center.x - size.x * 0.5f),
                         std::floor(center.y - size.y * 0.5f)), color, text);
}

static KeyStyle key_style(uint8_t row, uint8_t column)
{
    if (row == 0u && column == 2u) return KeyStyle::NavLeft;
    if (row == 0u && column == 3u) return KeyStyle::NavUp;
    if (row == 1u && column == 2u) return KeyStyle::NavDown;
    if (row == 1u && column == 3u) return KeyStyle::NavRight;
    if (row == 0u && column == 5u) return KeyStyle::On;
    if (row >= 5u && column <= 2u) return KeyStyle::Number;
    if (row >= 6u && column >= 3u && column <= 4u) return KeyStyle::Operator;
    if (row == 5u && (column == 3u || column == 4u)) return KeyStyle::Action;
    if (row == 8u && column == 4u) return KeyStyle::Action;
    return KeyStyle::Function;
}

static KeyRect key_rect(uint8_t row, uint8_t column, ImVec2 origin, float scale)
{
    const float keyboard_x = 28.0f;
    const float keyboard_width = 504.0f;
    float y = 0.0f;
    float height = 42.0f;
    uint8_t columns = 6u;
    float gap = 8.0f;
    if (row == 0u) y = 250.0f;
    else if (row == 1u) y = 302.0f;
    else if (row == 2u) y = 362.0f;
    else if (row == 3u) y = 414.0f;
    else if (row == 4u) y = 466.0f;
    else {
        y = 530.0f + static_cast<float>(row - 5u) * 58.0f;
        height = 48.0f;
        columns = 5u;
        gap = 9.0f;
    }
    const float width = (keyboard_width - gap * static_cast<float>(columns - 1u)) /
                        static_cast<float>(columns);
    return {
        ImVec2(origin.x + (keyboard_x + static_cast<float>(column) * (width + gap)) * scale,
               origin.y + y * scale),
        ImVec2(width * scale, height * scale)
    };
}

static void draw_nav_icon(ImDrawList *draw, KeyStyle style, ImVec2 center,
                          float scale, ImU32 color)
{
    const float radius = 8.0f * scale;
    if (style == KeyStyle::NavLeft) {
        draw->AddTriangleFilled(ImVec2(center.x - radius, center.y),
                                ImVec2(center.x + radius, center.y - radius),
                                ImVec2(center.x + radius, center.y + radius), color);
    } else if (style == KeyStyle::NavRight) {
        draw->AddTriangleFilled(ImVec2(center.x + radius, center.y),
                                ImVec2(center.x - radius, center.y - radius),
                                ImVec2(center.x - radius, center.y + radius), color);
    } else if (style == KeyStyle::NavUp) {
        draw->AddTriangleFilled(ImVec2(center.x, center.y - radius),
                                ImVec2(center.x - radius, center.y + radius),
                                ImVec2(center.x + radius, center.y + radius), color);
    } else {
        draw->AddTriangleFilled(ImVec2(center.x, center.y + radius),
                                ImVec2(center.x - radius, center.y - radius),
                                ImVec2(center.x + radius, center.y - radius), color);
    }
}

static void draw_key(ImDrawList *draw, const d991_sim_snapshot_t &snapshot,
                     uint8_t row, uint8_t column, ImVec2 origin, float scale)
{
    const KeyLabel &label = kLabels[row][column];
    const KeyStyle style = key_style(row, column);
    const bool nav = style == KeyStyle::NavLeft || style == KeyStyle::NavUp ||
                     style == KeyStyle::NavDown || style == KeyStyle::NavRight;
    if (!nav && label.primary[0] == '\0') return;
    const KeyRect geometry = key_rect(row, column, origin, scale);
    ImGui::PushID(static_cast<int>(row) * 6 + column);
    ImGui::SetCursorScreenPos(geometry.position);
    ImGui::InvisibleButton("##key", geometry.size);
    const bool hovered = ImGui::IsItemHovered();
    const bool held = ImGui::IsItemActive();
    const bool clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);
    if (clicked) {
        if (style == KeyStyle::On) d991_sim_reset();
        else if (nav) d991_sim_hold_direction(row, column, true);
        else d991_sim_press(row, column);
    }
    if (nav && ImGui::IsItemDeactivated()) d991_sim_hold_direction(row, column, false);

    ImU32 face = IM_COL32(224, 228, 223, 255);
    ImU32 text = IM_COL32(25, 29, 28, 255);
    if (style == KeyStyle::Number) {
        face = IM_COL32(54, 60, 58, 255);
        text = IM_COL32(245, 247, 244, 255);
    } else if (style == KeyStyle::Operator) {
        face = IM_COL32(193, 201, 197, 255);
    } else if (style == KeyStyle::Action) {
        face = IM_COL32(91, 115, 126, 255);
        text = IM_COL32(250, 252, 251, 255);
    } else if (style == KeyStyle::On) {
        face = IM_COL32(139, 77, 72, 255);
        text = IM_COL32(255, 246, 244, 255);
    } else if (nav) {
        face = IM_COL32(70, 81, 78, 255);
        text = IM_COL32(241, 244, 241, 255);
    }
    if ((row == 0u && column == 0u && snapshot.shift) ||
        (row == 0u && column == 1u && snapshot.alpha)) {
        face = row == 0u && column == 0u ? IM_COL32(177, 124, 48, 255)
                                         : IM_COL32(151, 67, 72, 255);
        text = IM_COL32(255, 252, 244, 255);
    }
    if (hovered) face = mix_color(face, 10);
    const float press_offset = held ? 2.0f * scale : 0.0f;
    const ImVec2 p0(geometry.position.x, geometry.position.y + press_offset);
    const ImVec2 p1(p0.x + geometry.size.x, p0.y + geometry.size.y - press_offset);
    const float rounding = std::min(7.0f * scale, geometry.size.y * 0.18f);
    draw->AddRectFilled(ImVec2(geometry.position.x, geometry.position.y + 3.0f * scale),
                        ImVec2(geometry.position.x + geometry.size.x,
                               geometry.position.y + geometry.size.y + 3.0f * scale),
                        IM_COL32(16, 19, 18, 180), rounding);
    draw->AddRectFilled(p0, p1, face, rounding);
    draw->AddRect(p0, p1, mix_color(face, -28), rounding, 0, 1.0f);

    const ImVec2 center((p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f);
    if (nav) {
        draw_nav_icon(draw, style, center, scale, text);
    } else {
        ImFont *primary_font = gFontMain;
        const ImVec2 measured = primary_font->CalcTextSizeA(primary_font->LegacySize,
                                                             FLT_MAX, 0.0f,
                                                             label.primary);
        if (measured.x > geometry.size.x - 10.0f * scale) primary_font = gFontSmall;
        const bool secondary = label.shift[0] != '\0' || label.alpha[0] != '\0';
        centered_text(draw, primary_font, label.primary,
                      ImVec2(center.x, center.y + (secondary ? 4.5f * scale : 0.0f)), text);
        if (label.shift[0] != '\0') {
            centered_text(draw, gFontSmall, label.shift,
                          ImVec2(center.x - (label.alpha[0] != '\0' ? 9.0f * scale : 0.0f),
                                 p0.y + 8.0f * scale),
                          IM_COL32(173, 111, 30, 255));
        }
        if (label.alpha[0] != '\0') {
            const ImVec2 size = gFontSmall->CalcTextSizeA(gFontSmall->LegacySize,
                                                          FLT_MAX, 0.0f,
                                                          label.alpha);
            draw->AddText(gFontSmall, gFontSmall->LegacySize,
                          ImVec2(p1.x - size.x - 5.0f * scale,
                                 p0.y + 2.0f * scale),
                          IM_COL32(157, 58, 66, 255), label.alpha);
        }
    }
    ImGui::PopID();
}

static bool snapshot_pixel(const d991_sim_snapshot_t &snapshot, uint16_t x, uint8_t y)
{
    if (!snapshot.display_enabled || snapshot.powered_off) return false;
    const size_t index = static_cast<size_t>(y >> 3u) * D991_LCD_WIDTH + x;
    return ((snapshot.framebuffer[index] >> (y & 7u)) & 1u) != 0u;
}

static void draw_lcd_icons(ImDrawList *draw, const d991_sim_snapshot_t &snapshot,
                           ImVec2 top, float width, float height, ImU32 ink, ImU32 glass)
{
    static constexpr uint8_t columns[D991_LCD_ICON_COUNT] = D991_LCD_ICON_COLUMNS_INIT;
    // The electrical column addresses select the segments. These are their
    // visual centers across the glass, read from left to right.
    static constexpr float centers[] = {
        6, 14, 24, 35, 49, 63, 71, 79, 91, 104,
        115, 122, 129, 138, 147, 154, 161, 168, 177, 186
    };
    static_assert(IM_ARRAYSIZE(centers) == D991_LCD_ICON_COUNT);
    const float unit = height / 12.0f;
    for (unsigned icon = 0; icon < D991_LCD_ICON_COUNT; ++icon) {
        if (!snapshot_pixel(snapshot, columns[icon], 0u)) continue;
        const ImVec2 center(top.x + width * centers[icon] / 192.0f, top.y + height * 0.53f);
        const auto p = [&](float x, float y) {
            return ImVec2(center.x + x * unit, center.y + y * unit);
        };
        const auto label = [&](const char *text, bool reverse = false) {
            const float size = 11.0f * unit;
            const ImVec2 bounds = gFontLcdIcons->CalcTextSizeA(size, FLT_MAX, 0.0f, text);
            if (reverse) {
                draw->AddRectFilled(p(-3.6f, -4.4f), p(3.6f, 4.4f), ink, unit);
            }
            draw->AddText(gFontLcdIcons, size,
                          ImVec2(center.x - bounds.x * 0.5f, center.y - bounds.y * 0.51f),
                          reverse ? glass : ink, text);
        };
        const auto line = [&](ImVec2 a, ImVec2 b) {
            draw->AddLine(a, b, ink, 1.05f * unit);
        };
        switch (icon) {
        case D991_LCD_ICON_SHIFT: label("S", true); break;
        case D991_LCD_ICON_ALPHA: label("A", true); break;
        case D991_LCD_ICON_MEMORY: label("M"); break;
        case D991_LCD_ICON_X_INPUT:
            draw->AddRect(p(-1.1f, -3.7f), p(5.1f, 3.7f), ink, 0.7f * unit, 0, unit);
            line(p(-2.0f, 0.0f), p(-5.6f, 0.0f));
            draw->AddTriangleFilled(p(-1.0f, 0.0f), p(-3.5f, 2.3f), p(-3.5f, -2.3f), ink);
            line(p(0.8f, -1.6f), p(3.3f, 1.6f));
            line(p(3.3f, -1.6f), p(0.8f, 1.6f));
            break;
        case D991_LCD_ICON_ROOT:
            line(p(-5.9f, 0.0f), p(-3.7f, 3.6f));
            line(p(-3.7f, 3.6f), p(-1.4f, -3.6f));
            line(p(-1.4f, -3.6f), p(5.4f, -3.6f));
            draw->AddRect(p(0.0f, -1.7f), p(3.5f, 2.2f), ink, 0.3f * unit, 0, 0.85f * unit);
            line(p(2.5f, 0.3f), p(3.5f, 1.3f));
            line(p(3.5f, 1.3f), p(5.9f, -1.0f));
            break;
        case D991_LCD_ICON_DEGREE: label("D", true); break;
        case D991_LCD_ICON_RADIAN: label("R", true); break;
        case D991_LCD_ICON_GRADIAN: label("G", true); break;
        case D991_LCD_ICON_FIX: label("FIX"); break;
        case D991_LCD_ICON_SCI: label("SCI"); break;
        case D991_LCD_ICON_EXPONENT: label("E"); break;
        case D991_LCD_ICON_I_PROMPT:
            draw->AddCircleFilled(p(0.8f, -3.2f), 0.75f * unit, ink);
            line(p(0.4f, -1.2f), p(-0.9f, 2.9f));
            line(p(-0.9f, 2.9f), p(0.5f, 2.9f));
            break;
        case D991_LCD_ICON_IMAGINARY:
            line(p(2.8f, -3.2f), p(-3.0f, 3.4f));
            line(p(-3.0f, 3.4f), p(3.1f, 3.4f));
            break;
        case D991_LCD_ICON_HOLLOW_DOWN:
            draw->PathLineTo(p(-1.3f, -3.7f));
            draw->PathLineTo(p(1.3f, -3.7f));
            draw->PathLineTo(p(1.3f, 0.1f));
            draw->PathLineTo(p(3.0f, 0.1f));
            draw->PathLineTo(p(0.0f, 3.6f));
            draw->PathLineTo(p(-3.0f, 0.1f));
            draw->PathLineTo(p(-1.3f, 0.1f));
            draw->PathStroke(ink, ImDrawFlags_Closed, unit);
            break;
        case D991_LCD_ICON_LEFT:
            draw->AddTriangleFilled(p(-3.0f, 0), p(2.3f, -3.1f), p(2.3f, 3.1f), ink);
            break;
        case D991_LCD_ICON_DOWN:
            draw->AddTriangleFilled(p(-2.9f, -2.5f), p(2.9f, -2.5f), p(0, 3.1f), ink);
            break;
        case D991_LCD_ICON_UP:
            draw->AddTriangleFilled(p(0, -3.1f), p(2.9f, 2.5f), p(-2.9f, 2.5f), ink);
            break;
        case D991_LCD_ICON_RIGHT:
            draw->AddTriangleFilled(p(-2.3f, -3.1f), p(3.0f, 0), p(-2.3f, 3.1f), ink);
            break;
        case D991_LCD_ICON_PAUSE:
            draw->AddRectFilled(p(-3.7f, -3.6f), p(3.7f, 3.6f), ink, unit);
            draw->AddRectFilled(p(-1.9f, -2.3f), p(-0.6f, 2.3f), glass);
            draw->AddRectFilled(p(0.6f, -2.3f), p(1.9f, 2.3f), glass);
            break;
        case D991_LCD_ICON_SOLAR:
            draw->AddCircleFilled(center, 1.95f * unit, ink);
            for (const ImVec2 &direction : {ImVec2(1, 0), ImVec2(0, 1),
                                            ImVec2(0.7071f, 0.7071f),
                                            ImVec2(0.7071f, -0.7071f)}) {
                line(p(direction.x * 2.8f, direction.y * 2.8f),
                     p(direction.x * 3.85f, direction.y * 3.85f));
                line(p(-direction.x * 2.8f, -direction.y * 2.8f),
                     p(-direction.x * 3.85f, -direction.y * 3.85f));
            }
            break;
        }
    }
}

static void draw_lcd(ImDrawList *draw, const d991_sim_snapshot_t &snapshot,
                     ImVec2 origin, float scale)
{
    const ImVec2 bezel0(origin.x + 28.0f * scale, origin.y + 52.0f * scale);
    const ImVec2 bezel1(origin.x + 532.0f * scale, origin.y + 240.0f * scale);
    const ImVec2 lcd0(origin.x + 40.0f * scale, origin.y + 60.0f * scale);
    const ImVec2 lcd1(origin.x + 520.0f * scale, origin.y + 232.0f * scale);
    const ImU32 glass = IM_COL32(199, 216, 183, 255);
    const ImU32 ink = IM_COL32(25, 34, 26, 255);
    draw->AddRectFilled(ImVec2(bezel0.x + 2.0f * scale, bezel0.y + 4.0f * scale),
                        ImVec2(bezel1.x + 2.0f * scale, bezel1.y + 4.0f * scale),
                        IM_COL32(11, 14, 13, 180), 6.0f * scale);
    draw->AddRectFilled(bezel0, bezel1, IM_COL32(21, 25, 23, 255), 6.0f * scale);
    draw->AddRectFilled(lcd0, lcd1,
                        snapshot.powered_off ? IM_COL32(150, 160, 142, 255)
                                             : glass,
                        2.0f * scale);
    draw->AddRect(lcd0, lcd1, IM_COL32(101, 114, 96, 255), 2.0f * scale,
                  0, std::max(1.0f, scale));
    if (!snapshot.connected) {
        const char *message = u8"QEMU \u5df2\u65ad\u5f00";
        const ImVec2 size = ImGui::CalcTextSize(message);
        draw->AddText(ImVec2((lcd0.x + lcd1.x - size.x) * 0.5f,
                             (lcd0.y + lcd1.y - size.y) * 0.5f),
                      IM_COL32(45, 55, 44, 255), message);
        return;
    }
    if (!snapshot.display_enabled || snapshot.powered_off) return;

    const float width = lcd1.x - lcd0.x;
    const float icon_height = 14.5f * scale;
    const float dots_top = lcd0.y + icon_height;
    const float pixel_w = width / static_cast<float>(D991_LCD_WIDTH);
    const float pixel_h = (lcd1.y - dots_top) / static_cast<float>(D991_LCD_GRAPHICS_HEIGHT);
    draw->PushClipRect(lcd0, lcd1, true);
    draw_lcd_icons(draw, snapshot, lcd0, width, icon_height, ink, glass);
    for (uint8_t y = 1u; y < D991_LCD_RAM_HEIGHT; ++y) {
        uint16_t x = 0u;
        while (x < D991_LCD_WIDTH) {
            while (x < D991_LCD_WIDTH && !snapshot_pixel(snapshot, x, y)) ++x;
            const uint16_t start = x;
            while (x < D991_LCD_WIDTH && snapshot_pixel(snapshot, x, y)) ++x;
            if (start < x) {
                const ImVec2 p0(lcd0.x + static_cast<float>(start) * pixel_w,
                             dots_top + static_cast<float>(y - 1u) * pixel_h);
                const ImVec2 p1(lcd0.x + static_cast<float>(x) * pixel_w + 0.15f,
                             dots_top + static_cast<float>(y) * pixel_h + 0.15f);
            draw->AddRectFilled(p0, p1, ink);
            }
        }
    }
    draw->PopClipRect();
}

static void send_keyboard_input()
{
    struct Mapping { ImGuiKey key; uint8_t row; uint8_t column; };
    static const Mapping mappings[] = {
        {ImGuiKey_0, 8u, 0u}, {ImGuiKey_1, 7u, 0u}, {ImGuiKey_2, 7u, 1u},
        {ImGuiKey_3, 7u, 2u}, {ImGuiKey_4, 6u, 0u}, {ImGuiKey_5, 6u, 1u},
        {ImGuiKey_6, 6u, 2u}, {ImGuiKey_7, 5u, 0u}, {ImGuiKey_8, 5u, 1u},
        {ImGuiKey_9, 5u, 2u}, {ImGuiKey_Period, 8u, 1u},
        {ImGuiKey_Keypad0, 8u, 0u}, {ImGuiKey_Keypad1, 7u, 0u},
        {ImGuiKey_Keypad2, 7u, 1u}, {ImGuiKey_Keypad3, 7u, 2u},
        {ImGuiKey_Keypad4, 6u, 0u}, {ImGuiKey_Keypad5, 6u, 1u},
        {ImGuiKey_Keypad6, 6u, 2u}, {ImGuiKey_Keypad7, 5u, 0u},
        {ImGuiKey_Keypad8, 5u, 1u}, {ImGuiKey_Keypad9, 5u, 2u},
        {ImGuiKey_KeypadDecimal, 8u, 1u},
        {ImGuiKey_Enter, 8u, 4u}, {ImGuiKey_KeypadEnter, 8u, 4u},
        {ImGuiKey_Backspace, 5u, 3u}, {ImGuiKey_Escape, 5u, 4u},
        {ImGuiKey_Delete, 5u, 3u}, {ImGuiKey_Minus, 7u, 4u},
        {ImGuiKey_Slash, 6u, 4u}, {ImGuiKey_E, 8u, 2u},
        {ImGuiKey_F1, 0u, 0u}, {ImGuiKey_F2, 0u, 1u}, {ImGuiKey_F3, 0u, 4u},
        {ImGuiKey_F4, 1u, 0u}, {ImGuiKey_F5, 1u, 1u},
        {ImGuiKey_X, 1u, 5u}
    };
    static const Mapping directions[] = {
        {ImGuiKey_LeftArrow, 0u, 2u}, {ImGuiKey_UpArrow, 0u, 3u},
        {ImGuiKey_DownArrow, 1u, 2u}, {ImGuiKey_RightArrow, 1u, 3u}
    };
    const bool shift = ImGui::GetIO().KeyShift;
    for (const Mapping &mapping : mappings) {
        if (ImGui::IsKeyPressed(mapping.key, false)) {
            if (shift && mapping.key == ImGuiKey_8) d991_sim_press(6u, 3u);
            else if (shift && mapping.key == ImGuiKey_9) d991_sim_press(4u, 2u);
            else if (shift && mapping.key == ImGuiKey_0) d991_sim_press(4u, 3u);
            else d991_sim_press(mapping.row, mapping.column);
        }
    }
    for (const Mapping &direction : directions) {
        if (ImGui::IsKeyPressed(direction.key, false))
            d991_sim_hold_direction(direction.row, direction.column, true);
        if (ImGui::IsKeyReleased(direction.key))
            d991_sim_hold_direction(direction.row, direction.column, false);
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Equal, false)) {
        if (shift) d991_sim_press(7u, 3u);
        else d991_sim_press(8u, 4u);
    }
    if (ImGui::IsKeyPressed(ImGuiKey_KeypadAdd, false)) d991_sim_press(7u, 3u);
    if (ImGui::IsKeyPressed(ImGuiKey_KeypadSubtract, false)) d991_sim_press(7u, 4u);
    if (ImGui::IsKeyPressed(ImGuiKey_KeypadMultiply, false)) d991_sim_press(6u, 3u);
    if (ImGui::IsKeyPressed(ImGuiKey_KeypadDivide, false)) d991_sim_press(6u, 4u);
    if (ImGui::IsKeyPressed(ImGuiKey_F12, false)) d991_sim_reset();
    if (ImGui::IsKeyPressed(ImGuiKey_Home, false)) d991_sim_reset();
}

static void draw_calculator(const d991_sim_snapshot_t &snapshot)
{
    ImGuiIO &io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
    ImGui::SetNextWindowSize(io.DisplaySize);
    ImGui::Begin("D991", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                 ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar |
                 ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBackground);
    ImDrawList *draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(ImVec2(0.0f, 0.0f), io.DisplaySize,
                        IM_COL32(28, 31, 30, 255));
    ImGui::SetCursorPos(ImVec2(10.0f, 3.0f));
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    const bool inspector_clicked = ImGui::SmallButton(u8"内部数据 (Ctrl+I)");
    ImGui::PopItemFlag();
    if (inspector_clicked || (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_I, false)))
        gShowInternal = !gShowInternal;

    constexpr float design_width = 560.0f;
    constexpr float design_height = 780.0f;
    const float scale = std::max(0.68f, std::min((io.DisplaySize.x - 20.0f) / design_width,
                                                (io.DisplaySize.y - 20.0f) / design_height));
    const ImVec2 body_size(design_width * scale, design_height * scale);
    const ImVec2 origin(std::floor((io.DisplaySize.x - body_size.x) * 0.5f),
                        std::floor((io.DisplaySize.y - body_size.y) * 0.5f));
    draw->AddRectFilled(ImVec2(origin.x + 4.0f * scale, origin.y + 6.0f * scale),
                        ImVec2(origin.x + body_size.x + 4.0f * scale,
                               origin.y + body_size.y + 6.0f * scale),
                        IM_COL32(7, 9, 9, 180), 8.0f * scale);
    draw->AddRectFilled(origin, ImVec2(origin.x + body_size.x, origin.y + body_size.y),
                        IM_COL32(47, 52, 50, 255), 8.0f * scale);
    draw->AddRect(origin, ImVec2(origin.x + body_size.x, origin.y + body_size.y),
                  IM_COL32(82, 90, 86, 255), 8.0f * scale, 0, 1.0f);
    draw->AddText(gFontBrand, gFontBrand->LegacySize,
                  ImVec2(origin.x + 30.0f * scale, origin.y + 18.0f * scale),
                  IM_COL32(235, 239, 235, 255), "D991");
    const char *series = "ENGINEERING CALCULATOR";
    const ImVec2 series_size = gFontSmall->CalcTextSizeA(gFontSmall->LegacySize,
                                                         FLT_MAX, 0.0f, series);
    draw->AddText(gFontSmall, gFontSmall->LegacySize,
                  ImVec2(origin.x + body_size.x - series_size.x - 30.0f * scale,
                         origin.y + 22.0f * scale),
                  IM_COL32(151, 160, 155, 255), series);

    draw_lcd(draw, snapshot, origin, scale);
    for (uint8_t row = 0u; row < 9u; ++row) {
        const uint8_t columns = row >= 5u ? 5u : 6u;
        for (uint8_t column = 0u; column < columns; ++column) {
            draw_key(draw, snapshot, row, column, origin, scale);
        }
    }
    send_keyboard_input();
    ImGui::End();
}

static void draw_internal_data()
{
    d991_sim_observation_t sample = {};
    const bool ready = d991_sim_read_observation(&sample);
    const auto &s = sample.screen;
    ImGui::SetNextWindowSize(ImVec2(380.0f, 410.0f), ImGuiCond_FirstUseEver);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 10.0f));
    if (ImGui::Begin(u8"内部数据", &gShowInternal)) {
        const char *status = sample.fault[0] ? u8"固件异常" :
            !s.connected ? u8"已断开" : !ready ? u8"等待读回" :
            sample.age_ms > 3000u ? u8"读回超时" : u8"正在读回";
        ImGui::Text("%s  #%u", status, s.frame_sequence);
        ImGui::Text(u8"最近输入：%s", sample.last_input);
        const uint32_t press = sample.fault_last_matrix_press != 0u ?
            sample.fault_last_matrix_press : s.matrix_last_press;
        const unsigned row = (press >> 8u) & 0xffu;
        const unsigned col = press & 0xffu;
        if (press != 0u && row < 9u && col < 6u) {
            const char *label = kLabels[row][col].primary;
            switch (key_style(static_cast<uint8_t>(row), static_cast<uint8_t>(col))) {
            case KeyStyle::NavLeft: label = "LEFT"; break;
            case KeyStyle::NavRight: label = "RIGHT"; break;
            case KeyStyle::NavUp: label = "UP"; break;
            case KeyStyle::NavDown: label = "DOWN"; break;
            default: break;
            }
            ImGui::Text(u8"固件收到的按键：%s (%u,%u)", label, row, col);
        }
        ImGui::Text(u8"队列：输入 %u，VM %u，丢弃 %u", s.input_queue_depth,
                    s.extension_queue_depth, s.input_queue_dropped);
        if (sample.fault[0]) ImGui::TextWrapped("%s", sample.fault);
        if (sample.control_active) {
            const auto &c = sample.control;
            ImGui::SeparatorText(u8"控制工程");
            ImGui::Text(u8"页面 %d   类别 %d   题目 %d", c.mode, c.class_index + 1, c.type_index + 1);
            for (size_t i = 0u; i < c.field_count; ++i)
                ImGui::Text("%s = %s", c.fields[i].label, c.fields[i].value);
        }
        ImGui::SeparatorText("JSON");
        if (ImGui::Button(u8"复制文件路径")) ImGui::SetClipboardText(d991_sim_live_state_path());
        if (!gStateWritten) ImGui::TextUnformatted(u8"等待写入或文件暂不可写");
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

static void render_frame()
{
    if (!gImGuiReady || gRenderTargetView == nullptr) return;
    d991_sim_snapshot_t snapshot = {};
    (void)d991_sim_snapshot(&snapshot);
    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    static ULONGLONG last_request = 0u, last_write = 0u;
    const ULONGLONG now = GetTickCount64();
    if (snapshot.connected && snapshot.last_error[0] == '\0' && now - last_request >= 1000u) {
        (void)d991_sim_send_command("OBSERVE");
        last_request = now;
    }
    if (now - last_write >= 250u) {
        gStateWritten = d991_sim_write_live_state();
        last_write = now;
    }
    draw_calculator(snapshot);
    if (gShowInternal) draw_internal_data();
    ImGui::Render();
    const float clear_color[4] = {0.11f, 0.12f, 0.12f, 1.0f};
    gDeviceContext->OMSetRenderTargets(1, &gRenderTargetView, nullptr);
    gDeviceContext->ClearRenderTargetView(gRenderTargetView, clear_color);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    gSwapChain->Present(1, 0);
}

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND window, UINT message,
                                                             WPARAM wparam, LPARAM lparam);

static LRESULT WINAPI window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    if (ImGui_ImplWin32_WndProcHandler(window, message, wparam, lparam)) return TRUE;
    switch (message) {
    case WM_SIZE:
        if (gDevice != nullptr && wparam != SIZE_MINIMIZED) {
            cleanup_render_target();
            gSwapChain->ResizeBuffers(0, static_cast<UINT>(LOWORD(lparam)),
                                      static_cast<UINT>(HIWORD(lparam)),
                                      DXGI_FORMAT_UNKNOWN, 0);
            create_render_target();
            render_frame();
        }
        return 0;
    case WM_ENTERSIZEMOVE:
        gInSizeMove = true;
        SetTimer(window, 1u, 16u, nullptr);
        return 0;
    case WM_EXITSIZEMOVE:
        gInSizeMove = false;
        KillTimer(window, 1u);
        render_frame();
        return 0;
    case WM_TIMER:
        if (wparam == 1u && gInSizeMove) {
            render_frame();
            return 0;
        }
        break;
    case WM_GETMINMAXINFO: {
        MINMAXINFO *info = reinterpret_cast<MINMAXINFO *>(lparam);
        info->ptMinTrackSize.x = 430;
        info->ptMinTrackSize.y = 640;
        return 0;
    }
    case WM_SYSCOMMAND:
        if ((wparam & 0xfff0u) == SC_KEYMENU) return 0;
        break;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default:
        break;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

static bool build_asset_path(char path[MAX_PATH])
{
    if (GetModuleFileNameA(nullptr, path, MAX_PATH) == 0u) return false;
    char *separator = std::strrchr(path, '\\');
    if (separator == nullptr ||
        static_cast<size_t>(separator - path) + sizeof("\\assets\\zpix.bdf") > MAX_PATH) {
        return false;
    }
    std::strcpy(separator, "\\assets\\zpix.bdf");
    return true;
}

int WINAPI WinMain(HINSTANCE instance, HINSTANCE, LPSTR, int show)
{
    ImGui_ImplWin32_EnableDpiAwareness();
    const wchar_t *class_name = L"D991ImGuiSimulator";
    WNDCLASSEXW window_class = {sizeof(window_class), CS_CLASSDC, window_proc, 0L, 0L,
                                instance, nullptr, nullptr, nullptr, nullptr,
                                class_name, nullptr};
    if (RegisterClassExW(&window_class) == 0) return 1;
    RECT rect = {0, 0, 610, 850};
    AdjustWindowRect(&rect, WS_OVERLAPPEDWINDOW, FALSE);
    HWND window = CreateWindowW(class_name, L"D991 PC 模拟器", WS_OVERLAPPEDWINDOW,
                                CW_USEDEFAULT, CW_USEDEFAULT,
                                rect.right - rect.left, rect.bottom - rect.top,
                                nullptr, nullptr, instance, nullptr);
    if (window == nullptr) return 2;
    BOOL dark_title = TRUE;
    DwmSetWindowAttribute(window, 20, &dark_title, sizeof(dark_title));
    if (!create_device(window)) {
        DestroyWindow(window);
        UnregisterClassW(class_name, instance);
        return 3;
    }

    char font_path[MAX_PATH];
    if (!build_asset_path(font_path) || !d991_sim_init(font_path)) {
        MessageBoxW(window,
                    L"\u65e0\u6cd5\u542f\u52a8 QEMU \u4eff\u771f\u5185\u6838\uff0c\u8bf7\u68c0\u67e5 logs \u76ee\u5f55\u3002",
                    L"D991", MB_ICONERROR);
        cleanup_device();
        DestroyWindow(window);
        UnregisterClassW(class_name, instance);
        return 4;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    ImGuiStyle &style = ImGui::GetStyle();
    style.WindowPadding = ImVec2(0.0f, 0.0f);
    style.WindowBorderSize = 0.0f;
    style.WindowRounding = 0.0f;
    style.AntiAliasedFill = true;
    style.AntiAliasedLines = true;

    const char *font_file = "C:\\Windows\\Fonts\\msyh.ttc";
    ImFontGlyphRangesBuilder glyph_builder;
    glyph_builder.AddRanges(io.Fonts->GetGlyphRangesDefault());
    glyph_builder.AddText(u8"QEMU \u5df2\u65ad\u5f00");
    glyph_builder.AddText(u8"内部数据固件异常已断开等待读回超时正在读回最近输入固件收到的按键队列丢弃控制工程页面类别题目复制文件路径等待写入或文件暂不可写：，");
    glyph_builder.AddRanges(io.Fonts->GetGlyphRangesChineseSimplifiedCommon());
    glyph_builder.AddText(u8"D991 ENGINEERING CALCULATOR SHIFT ALPHA MENU SETUP ON OPTN CALC SOLVE "
                          u8"∫ d/dx Σ √ ∛ x² x³ x^ root log 10ˣ ln eˣ DEC HEX BIN OCT "
                          u8"°′″ FACT x⁻¹ x! sin sin⁻¹ cos cos⁻¹ tan tan⁻¹ STO RCL ENG ← "
                          u8"Abs S↔D CONST CONV RESET INS UNDO OFF nPr nCr × ÷ Pol Rec − "
                          u8"Rnd Ran# RanInt π Ans ≈ 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz().,+-=%:");
    glyph_builder.BuildRanges(&gGlyphRanges);
    const char *symbol_font_file = "C:\\Windows\\Fonts\\seguisym.ttf";
    ImFontConfig merge_config;
    merge_config.MergeMode = true;
    gFontSmall = io.Fonts->AddFontFromFileTTF(font_file, 12.5f, nullptr,
                                              gGlyphRanges.Data);
    (void)io.Fonts->AddFontFromFileTTF(symbol_font_file, 12.5f, &merge_config,
                                       gGlyphRanges.Data);
    gFontMain = io.Fonts->AddFontFromFileTTF(font_file, 17.5f, nullptr,
                                             gGlyphRanges.Data);
    (void)io.Fonts->AddFontFromFileTTF(symbol_font_file, 17.5f, &merge_config,
                                       gGlyphRanges.Data);
    gFontBrand = io.Fonts->AddFontFromFileTTF(font_file, 21.0f, nullptr,
                                              gGlyphRanges.Data);
    (void)io.Fonts->AddFontFromFileTTF(symbol_font_file, 21.0f, &merge_config,
                                       gGlyphRanges.Data);
    if (gFontSmall == nullptr || gFontMain == nullptr || gFontBrand == nullptr) {
        gFontSmall = gFontMain = gFontBrand = io.Fonts->AddFontDefault();
    }
    gFontLcdIcons = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeuib.ttf", 40.0f);
    if (gFontLcdIcons == nullptr) gFontLcdIcons = gFontBrand;
    ImGui_ImplWin32_Init(window);
    ImGui_ImplDX11_Init(gDevice, gDeviceContext);
    gImGuiReady = true;

    ShowWindow(window, show);
    UpdateWindow(window);
    bool done = false;
    while (!done) {
        MSG message;
        while (PeekMessageW(&message, nullptr, 0u, 0u, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
            if (message.message == WM_QUIT) done = true;
        }
        if (done) break;
        render_frame();
    }

    gImGuiReady = false;
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    cleanup_device();
    DestroyWindow(window);
    UnregisterClassW(class_name, instance);
    d991_sim_shutdown();
    (void)d991_sim_write_live_state();
    return 0;
}

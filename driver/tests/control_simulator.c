/* D991 control-engineering desktop simulator.
 *
 * This is not a screenshot viewer: it runs the same native control UI
 * (control_native.c + the Rust d991-control library) that the F407 firmware
 * runs, behind a Win32 calculator shell.  Mouse clicks on the drawn keypad
 * and PC keyboard presses are converted to the same 9x6 matrix events the
 * firmware keypad scanner produces.
 *
 * The LCD is the real 192x64 page-major framebuffer.  Normal text pages use
 * canvas_text, exactly like the firmware; the Nyquist page writes straight
 * into the same framebuffer through d991_native_canvas_t.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>

#include "control_native_internal.h"
#include "calculator_ui_text_engine.h"
#include "calculator_ui_zh_font.h"
#include "d991_lcd.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define SIM_CLIENT_W 640
#define SIM_CLIENT_H 708
#define LCD_SCALE 3
#define LCD_W ((int)D991_LCD_WIDTH)
#define LCD_H ((int)D991_LCD_RAM_HEIGHT)
#define LCD_X 32
#define LCD_Y 48
#define LCD_PIXEL_W (LCD_W * LCD_SCALE)
#define LCD_PIXEL_H (LCD_H * LCD_SCALE)

#define KEY_W 90
#define KEY_H 38
#define KEY_GAP 6
#define KEY_TOP 264
#define KEY_ROW_PITCH (KEY_H + KEY_GAP)

#define WINDOW_CLASS L"D991ControlSimulator"

extern const d991_native_descriptor_t *d991_native_descriptor(void);

static cn_context_t g_ctx;
static d991_lcd_t g_lcd;
static const d991_native_descriptor_t *g_app;
static HWND g_hwnd;

static HFONT g_title_font;
static HFONT g_sub_font;
static HFONT g_key_font;
static HFONT g_num_font;

static uint32_t g_lcd_dib[LCD_W * LCD_H];

static const wchar_t *const UPPER_LABELS[5][6] = {
    {L"SHIFT", L"ALPHA", L"←", L"↑", L"菜单", L"ON"},
    {L"OPTN", L"CALC", L"↓", L"→", L"∫", L"x"},
    {L"a/b", L"√", L"x^2", L"x^", L"log", L"ln"},
    {L"(-)", L"°'\"", L"x^-1", L"sin", L"cos", L"tan"},
    {L"STO", L"ENG", L"(", L")", L"S/D", L"M+"}
};

static const wchar_t *const LOWER_LABELS[4][5] = {
    {L"7", L"8", L"9", L"DEL", L"AC"},
    {L"4", L"5", L"6", L"×", L"÷"},
    {L"1", L"2", L"3", L"+", L"-"},
    {L"0", L".", L"x10^x", L"Ans", L"="}
};

static bool cb_clear(void *unused, bool black)
{
    (void)unused;
    d991_lcd_clear_buffer(&g_lcd, black);
    return true;
}

static bool cb_present(void *unused, uint16_t x, uint16_t y,
                       uint16_t width, uint16_t height)
{
    (void)unused;
    (void)x;
    (void)y;
    (void)width;
    (void)height;
    return true;
}

static bool cb_text(void *unused, int16_t x, int16_t y, const char *text,
                    size_t length, bool black)
{
    char buf[256];
    (void)unused;
    if (length >= sizeof(buf)) length = sizeof(buf) - 1u;
    memcpy(buf, text, length);
    buf[length] = '\0';
    calculator_ui_text_draw(&g_lcd, x, y, buf,
        calculator_ui_builtin_zh_font(), CALCULATOR_UI_TEXT_FONT_AUTO,
        true, black, false);
    return true;
}

static const d991_native_api_t g_api = {
    .version = D991_NATIVE_API_VERSION,
    .size = sizeof(d991_native_api_t),
    .canvas_clear = cb_clear,
    .canvas_present = cb_present,
    .canvas_text = cb_text
};

static int key_columns(int row)
{
    return row < 5 ? 6 : 5;
}

static RECT key_rect(int row, int column)
{
    int columns = key_columns(row);
    int total = columns * KEY_W + (columns - 1) * KEY_GAP;
    int left = (SIM_CLIENT_W - total) / 2 + column * (KEY_W + KEY_GAP);
    int top = KEY_TOP + row * KEY_ROW_PITCH;
    RECT rc;
    rc.left = left;
    rc.top = top;
    rc.right = left + KEY_W;
    rc.bottom = top + KEY_H;
    return rc;
}

static d991_native_canvas_t make_canvas(void)
{
    d991_native_canvas_t canvas;
    memset(&canvas, 0, sizeof(canvas));
    canvas.pixels = g_lcd.framebuffer;
    canvas.width = D991_LCD_WIDTH;
    canvas.height = D991_LCD_RAM_HEIGHT;
    canvas.stride = D991_LCD_WIDTH;
    return canvas;
}

/* Render exactly one native frame.  Plot pages intentionally produce only
 * one 32-sample slice per call; the timer keeps calling until plot_index has
 * passed the end, which is the same continuation rule as the firmware. */
static void pump_render(void)
{
    if (g_app == NULL || !g_ctx.dirty) return;
    {
        d991_native_canvas_t canvas = make_canvas();
        g_app->render((d991_native_context_t *)&g_ctx, &canvas);
    }
}

static void refresh_window(void)
{
    if (g_hwnd != NULL) InvalidateRect(g_hwnd, NULL, FALSE);
}

static void press_matrix(int row, int column)
{
    d991_native_input_event_t event;
    if (g_app == NULL) return;
    event.code = ((uint32_t)row << 16) | ((uint32_t)column << 8) | 1u;
    event.timestamp_ms = 0u;
    g_app->on_event((d991_native_context_t *)&g_ctx, &event);
    g_app->step((d991_native_context_t *)&g_ctx);
    pump_render();
    refresh_window();
}

static void reset_app(void)
{
    if (g_app == NULL) return;
    g_app->shutdown((d991_native_context_t *)&g_ctx);
    (void)g_app->init((d991_native_context_t *)&g_ctx, &g_api);
    pump_render();
    refresh_window();
}

static void fill_round(HDC dc, RECT rc, COLORREF fill, COLORREF border, int radius)
{
    HBRUSH brush = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, border);
    HGDIOBJ old_brush = SelectObject(dc, brush);
    HGDIOBJ old_pen = SelectObject(dc, pen);
    RoundRect(dc, rc.left, rc.top, rc.right, rc.bottom, radius, radius);
    SelectObject(dc, old_brush);
    SelectObject(dc, old_pen);
    DeleteObject(brush);
    DeleteObject(pen);
}

static COLORREF key_fill(int row, int column)
{
    if (row == 0 && column == 5) return RGB(136, 48, 48);   /* ON */
    if (row == 0 && column == 0) return RGB(202, 170, 58);  /* SHIFT */
    if (row == 5 && column == 4) return RGB(176, 62, 54);   /* AC */
    if (row == 5 && column == 3) return RGB(186, 116, 46);  /* DEL */
    if (row == 8 && column == 4) return RGB(52, 106, 178);  /* = */
    if (row >= 5) return RGB(222, 226, 230);
    return RGB(82, 88, 98);
}

static COLORREF key_text(int row, int column)
{
    if (row >= 5 && row != 5) return RGB(24, 26, 30);
    if (row == 5 && column < 3) return RGB(24, 26, 30);
    if (row == 0 && column == 0) return RGB(30, 28, 16);
    return RGB(244, 246, 248);
}

static void draw_key(HDC dc, int row, int column)
{
    RECT rc = key_rect(row, column);
    RECT shadow = rc;
    const wchar_t *label;
    COLORREF fill = key_fill(row, column);
    COLORREF text = key_text(row, column);
    HFONT font;

    shadow.left += 2;
    shadow.top += 3;
    shadow.right += 2;
    shadow.bottom += 3;
    fill_round(dc, shadow, RGB(22, 24, 28), RGB(22, 24, 28), 8);
    fill_round(dc, rc, fill, RGB(24, 26, 30), 8);

    label = row < 5 ? UPPER_LABELS[row][column] : LOWER_LABELS[row - 5][column];
    font = (row >= 5 && column < 3) ? g_num_font : g_key_font;
    SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, text);
    DrawTextW(dc, label, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

static void draw_lcd(HDC dc)
{
    BITMAPINFO bmi;
    int x, y;

    for (y = 0; y < LCD_H; ++y) {
        for (x = 0; x < LCD_W; ++x) {
            bool ink = (g_lcd.framebuffer[(size_t)(y >> 3) * LCD_W + x] &
                        (uint8_t)(1u << (y & 7))) != 0u;
            g_lcd_dib[(size_t)y * LCD_W + x] = ink
                ? RGB(28, 32, 26)
                : RGB(188, 202, 166);
        }
    }

    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = LCD_W;
    bmi.bmiHeader.biHeight = -LCD_H;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    SetStretchBltMode(dc, COLORONCOLOR);
    StretchDIBits(dc, LCD_X, LCD_Y, LCD_PIXEL_W, LCD_PIXEL_H, 0, 0,
                  LCD_W, LCD_H, g_lcd_dib, &bmi, DIB_RGB_COLORS, SRCCOPY);
}

static void draw_shell(HDC dc)
{
    RECT body;
    RECT bezel;
    RECT lcd;
    int row, column;

    SetBkMode(dc, TRANSPARENT);

    body.left = 8;
    body.top = 8;
    body.right = SIM_CLIENT_W - 8;
    body.bottom = SIM_CLIENT_H - 8;
    fill_round(dc, body, RGB(48, 52, 60), RGB(90, 96, 108), 14);

    SelectObject(dc, g_title_font);
    SetTextColor(dc, RGB(236, 240, 244));
    TextOutW(dc, 24, 15, L"D991 控制工程模拟器",
             lstrlenW(L"D991 控制工程模拟器"));

    SelectObject(dc, g_sub_font);
    SetTextColor(dc, RGB(150, 158, 170));
    TextOutW(dc, 404, 21, L"STM32F407 · 192×64",
             lstrlenW(L"STM32F407 · 192×64"));

    bezel.left = 24;
    bezel.top = 40;
    bezel.right = SIM_CLIENT_W - 24;
    bezel.bottom = 248;
    fill_round(dc, bezel, RGB(20, 22, 26), RGB(96, 102, 112), 10);

    lcd.left = LCD_X;
    lcd.top = LCD_Y;
    lcd.right = LCD_X + LCD_PIXEL_W;
    lcd.bottom = LCD_Y + LCD_PIXEL_H;
    HBRUSH lcd_brush = CreateSolidBrush(RGB(188, 202, 166));
    FillRect(dc, &lcd, lcd_brush);
    DeleteObject(lcd_brush);
    draw_lcd(dc);

    for (row = 0; row < 9; ++row) {
        int columns = key_columns(row);
        for (column = 0; column < columns; ++column) {
            draw_key(dc, row, column);
        }
    }

    SelectObject(dc, g_sub_font);
    SetTextColor(dc, RGB(190, 198, 208));
    TextOutW(dc, 24, 666,
        L"鼠标按键盘 · 方向键选择 · Enter 等号 · Esc AC · Backspace DEL · Tab SHIFT",
        lstrlenW(L"鼠标按键盘 · 方向键选择 · Enter 等号 · Esc AC · Backspace DEL · Tab SHIFT"));
    SetTextColor(dc, RGB(132, 140, 152));
    TextOutW(dc, 24, 682,
        L"ON 复位模拟器；通用分析输入分子/分母系数，等号看曲线，0 切换读数",
        lstrlenW(L"ON 复位模拟器；通用分析输入分子/分母系数，等号看曲线，0 切换读数"));
}

static void paint_window(HWND hwnd)
{
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd, &ps);
    HDC mem_dc;
    HBITMAP bitmap;
    HGDIOBJ old_bitmap;
    RECT client;

    GetClientRect(hwnd, &client);
    mem_dc = CreateCompatibleDC(dc);
    bitmap = CreateCompatibleBitmap(dc, client.right, client.bottom);
    old_bitmap = SelectObject(mem_dc, bitmap);

    {
        HBRUSH background = CreateSolidBrush(RGB(28, 30, 34));
        FillRect(mem_dc, &client, background);
        DeleteObject(background);
    }

    pump_render();
    draw_shell(mem_dc);
    BitBlt(dc, 0, 0, client.right, client.bottom, mem_dc, 0, 0, SRCCOPY);

    SelectObject(mem_dc, old_bitmap);
    DeleteObject(bitmap);
    DeleteDC(mem_dc);
    EndPaint(hwnd, &ps);
}

static bool hit_key(int x, int y, int *row_out, int *column_out)
{
    int row, column;
    for (row = 0; row < 9; ++row) {
        int columns = key_columns(row);
        for (column = 0; column < columns; ++column) {
            RECT rc = key_rect(row, column);
            if (x >= rc.left && x < rc.right && y >= rc.top && y < rc.bottom) {
                *row_out = row;
                *column_out = column;
                return true;
            }
        }
    }
    return false;
}

static void keyboard_key(WPARAM vk, LPARAM lparam)
{
    bool repeat = (lparam & 0x40000000L) != 0;
    int digit;

    switch (vk) {
    case VK_UP:    press_matrix(0, 3); return;
    case VK_DOWN:  press_matrix(1, 2); return;
    case VK_LEFT:  press_matrix(0, 2); return;
    case VK_RIGHT: press_matrix(1, 3); return;
    case VK_RETURN: press_matrix(8, 4); return;
    case VK_ESCAPE: press_matrix(5, 4); return;
    case VK_BACK:
    case VK_DELETE: press_matrix(5, 3); return;
    case VK_TAB:
    case VK_F1:
        if (!repeat) press_matrix(0, 0);
        return;
    case VK_F2: press_matrix(0, 4); return;
    case VK_F3: press_matrix(1, 0); return;
    case VK_F4: press_matrix(1, 1); return;
    case VK_OEM_PERIOD:
    case VK_DECIMAL: press_matrix(8, 1); return;
    case VK_OEM_PLUS: press_matrix(7, 3); return;
    case VK_OEM_MINUS: press_matrix(7, 4); return;
    case VK_OEM_2: press_matrix(6, 3); return;
    case VK_OEM_1: press_matrix(6, 4); return;
    default: break;
    }

    if (vk >= '0' && vk <= '9') {
        digit = (int)(vk - '0');
        if (digit == 0) {
            press_matrix(8, 0);
        } else {
            press_matrix(7 - (digit - 1) / 3, (digit - 1) % 3);
        }
        return;
    }
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) {
        digit = (int)(vk - VK_NUMPAD0);
        if (digit == 0) {
            press_matrix(8, 0);
        } else {
            press_matrix(7 - (digit - 1) / 3, (digit - 1) % 3);
        }
        return;
    }
    if (vk == 'E') press_matrix(8, 2);
}

static LRESULT CALLBACK window_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
    switch (message) {
    case WM_CREATE:
        g_hwnd = hwnd;
        g_app = d991_native_descriptor();
        if (g_app == NULL || !g_app->init((d991_native_context_t *)&g_ctx, &g_api)) {
            MessageBoxW(hwnd, L"控制工程原生 UI 初始化失败。", L"D991 模拟器",
                        MB_ICONERROR | MB_OK);
            return -1;
        }
        SetTimer(hwnd, 1, 33, NULL);
        pump_render();
        return 0;

    case WM_TIMER:
        if (wparam == 1 && g_ctx.mode == CN_MODE_PLOT && g_ctx.dirty) {
            pump_render();
            refresh_window();
        }
        return 0;

    case WM_PAINT:
        paint_window(hwnd);
        return 0;

    case WM_ERASEBKGND:
        return 1;

    case WM_LBUTTONDOWN:
    {
        int row, column;
        SetFocus(hwnd);
        if (hit_key(GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam), &row, &column)) {
            if (row == 0 && column == 5) reset_app();
            else press_matrix(row, column);
        }
        return 0;
    }

    case WM_KEYDOWN:
        keyboard_key(wparam, lparam);
        return 0;

    case WM_DESTROY:
        KillTimer(hwnd, 1);
        if (g_app != NULL) g_app->shutdown((d991_native_context_t *)&g_ctx);
        g_app = NULL;
        DeleteObject(g_title_font);
        DeleteObject(g_sub_font);
        DeleteObject(g_key_font);
        DeleteObject(g_num_font);
        PostQuitMessage(0);
        return 0;

    default:
        return DefWindowProcW(hwnd, message, wparam, lparam);
    }
}

static void create_fonts(void)
{
    g_title_font = CreateFontW(-22, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei");
    g_sub_font = CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei");
    g_key_font = CreateFontW(-17, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei");
    g_num_font = CreateFontW(-22, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei");
}

int WINAPI WinMain(HINSTANCE instance, HINSTANCE previous, LPSTR command_line, int show)
{
    WNDCLASSW wc;
    MSG message;
    RECT rect;
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;

    (void)previous;
    (void)command_line;

    SetProcessDPIAware();
    create_fonts();

    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = window_proc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(NULL, MAKEINTRESOURCEW(32512));
    wc.hbrBackground = CreateSolidBrush(RGB(28, 30, 34));
    wc.lpszClassName = WINDOW_CLASS;
    if (RegisterClassW(&wc) == 0) return 1;

    rect.left = 0;
    rect.top = 0;
    rect.right = SIM_CLIENT_W;
    rect.bottom = SIM_CLIENT_H;
    AdjustWindowRect(&rect, style, FALSE);

    g_hwnd = CreateWindowExW(0, WINDOW_CLASS, L"D991 控制工程模拟器",
        style, CW_USEDEFAULT, CW_USEDEFAULT,
        rect.right - rect.left, rect.bottom - rect.top,
        NULL, NULL, instance, NULL);
    if (g_hwnd == NULL) return 1;

    ShowWindow(g_hwnd, show);
    UpdateWindow(g_hwnd);

    while (GetMessageW(&message, NULL, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return (int)message.wParam;
}

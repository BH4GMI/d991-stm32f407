#include "d991_sim_core.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

#define OBSERVE_TIMEOUT_MS 8000u

typedef enum { KEY, RESET, SHIFT_RESET, WAIT, VALUE } step_kind_t;
typedef struct {
    char name[CALCULATOR_UI_EXPRESSION_CAPACITY + 6u];
    step_kind_t kind;
    unsigned row, column;
    DWORD milliseconds;
} step_t;

static bool parse_step(const wchar_t *input, step_t *step)
{
    static const char *const keys[9][6] = {
        {"SHIFT", "ALPHA", "LEFT", "UP", "MENU", NULL},
        {"OPTN", "CALC", "DOWN", "RIGHT", "INT", "X"},
        {"FRAC", "SQRT", "SQUARE", "^", "LOG", "LN"},
        {"NEG", "DMS", "INV", "SIN", "COS", "TAN"},
        {"STO", "ENG", "(", ")", "FORMAT", "M+"},
        {"7", "8", "9", "DEL", "AC", NULL},
        {"4", "5", "6", "*", "/", NULL},
        {"1", "2", "3", "+", "-", NULL},
        {"0", ".", "EXP", "ANS", "EXE", NULL}
    };
    *step = (step_t){0};
    if (!WideCharToMultiByte(CP_UTF8, 0, input, -1, step->name, sizeof(step->name),
                             NULL, NULL)) return false;
    const char *name = step->name;
    if (_strnicmp(name, "VALUE:", 6u) == 0) {
        const char *value = name + 6u;
        if (*value == '\0' || value[strspn(value, "0123456789+-.eE/:")] != '\0')
            return false;
        for (;;) {
            char *end;
            (void)strtod(value, &end);
            if (end == value) return false;
            if (*end == '\0') break;
            if (*end != '/' && *end != ':') return false;
            value = end + 1;
        }
        step->kind = VALUE;
        return true;
    }
    if (_stricmp(name, "RESET") == 0 || _stricmp(name, "ON") == 0) {
        step->kind = RESET;
        return true;
    }
    if (_stricmp(name, "SHIFT-RESET") == 0) {
        step->kind = SHIFT_RESET;
        return true;
    }
    if (_strnicmp(name, "WAIT:", 5u) == 0) {
        const char *value = name + 5u;
        char *end;
        unsigned long ms = strtoul(value, &end, 10);
        if (*value < '0' || *value > '9' || *end != '\0' || ms > 30000u) return false;
        step->kind = WAIT;
        step->milliseconds = ms;
        return true;
    }
    if (strcmp(name, "=") == 0 || _stricmp(name, "ENTER") == 0) name = "EXE";
    if (_stricmp(name, "HOME") == 0) name = "MENU";
    /* `BACK` was removed with the ALPHA-as-BACK mapping; the alias now means
       the AC key so old CLI scripts still say what the user meant. */
    if (_stricmp(name, "BACK") == 0) name = "AC";
    if (_stricmp(name, "MUL") == 0) name = "*";
    if (_stricmp(name, "DIV") == 0) name = "/";
    for (unsigned row = 0u; row < 9u; ++row) {
        for (unsigned column = 0u; column < 6u; ++column) {
            if (keys[row][column] == NULL) continue;
            char position[] = {(char)('0' + row), ',', (char)('0' + column), '\0'};
            if (_stricmp(name, keys[row][column]) == 0 || strcmp(name, position) == 0) {
                step->row = row;
                step->column = column;
                return true;
            }
        }
    }
    return false;
}

static void print_observation(const d991_sim_observation_t *out, const char *key,
                              unsigned step, const char *bmp)
{
    d991_sim_write_json(stdout, out, key, step, bmp);
    fflush(stdout);
}

static bool save_bmp(const wchar_t *path, const d991_sim_snapshot_t *screen)
{
    FILE *file = _wfopen(path, L"wb");
    if (file == NULL) return false;
    uint8_t row[D991_LCD_WIDTH * 3u];
    BITMAPFILEHEADER header = {0};
    BITMAPINFOHEADER info = {0};
    header.bfType = 0x4d42;
    header.bfOffBits = sizeof(header) + sizeof(info);
    header.bfSize = header.bfOffBits + sizeof(row) * D991_LCD_RAM_HEIGHT;
    info.biSize = sizeof(info);
    info.biWidth = D991_LCD_WIDTH;
    info.biHeight = -(LONG)D991_LCD_RAM_HEIGHT;
    info.biPlanes = 1;
    info.biBitCount = 24;
    bool ok = fwrite(&header, sizeof(header), 1u, file) == 1u &&
              fwrite(&info, sizeof(info), 1u, file) == 1u;
    for (unsigned y = 0u; y < D991_LCD_RAM_HEIGHT && ok; ++y) {
        for (unsigned x = 0u; x < D991_LCD_WIDTH; ++x) {
            bool ink = screen->display_enabled &&
                (screen->framebuffer[(y / 8u) * D991_LCD_WIDTH + x] & (1u << (y % 8u))) != 0u;
            memset(row + 3u * x, ink ? 0 : 255, 3u);
        }
        ok = fwrite(row, sizeof(row), 1u, file) == 1u;
    }
    return fclose(file) == 0 && ok;
}

static bool run_key(const step_t *step, d991_sim_observation_t *out)
{
    char command[24];
    if (out->screen.powered_off) return false;
    (void)snprintf(command, sizeof(command), "STEP|%u|%u", step->row, step->column);
    return d991_sim_observe(command, out, OBSERVE_TIMEOUT_MS);
}

static bool run_step(const step_t *step, d991_sim_observation_t *out)
{
    if (step->kind == RESET || step->kind == SHIFT_RESET) {
        uint32_t boot = out->screen.boot_sequence;
        /* core 的 d991_sim_reset 现为 void（不再区分 shift 复位）；此处同步签名。 */
        d991_sim_reset();
        if (!d991_sim_wait_for_boot(boot, OBSERVE_TIMEOUT_MS)) return false;
    } else if (step->kind == WAIT) {
        Sleep(step->milliseconds);
        if (out->screen.powered_off) return true;
    } else if (step->kind == VALUE) {
        const bool control = out->extension_active;
        const char *value = step->name + 6u;
        if (!control && strchr(value, ':') != NULL) {
            fputs("冒号用于控制工程的复数输入。\n", stderr);
            return false;
        }
        for (; *value != '\0'; ++value) {
            wchar_t key[] = {(wchar_t)*value, L'\0'};
            const wchar_t *name = key;
            if (*value == 'e' || *value == 'E') name = L"EXP";
            else if (*value == '/' && control) name = L"MUL";
            else if (*value == ':') name = L"DIV";
            step_t tap;
            if (!parse_step(name, &tap) || !run_key(&tap, out)) return false;
        }
        return true;
    } else {
        return run_key(step, out);
    }
    return d991_sim_observe("OBSERVE", out, OBSERVE_TIMEOUT_MS);
}

static bool make_session_directory(char directory[MAX_PATH])
{
    char temp[MAX_PATH];
    DWORD length = GetTempPathA(MAX_PATH, temp);
    if (length == 0u || length >= MAX_PATH) return false;
    int written = snprintf(directory, MAX_PATH, "%sd991-%lu-%llu", temp,
        (unsigned long)GetCurrentProcessId(), (unsigned long long)GetTickCount64());
    return written > 0 && written < MAX_PATH && CreateDirectoryA(directory, NULL);
}

static void remove_session_directory(const char *directory)
{
    const char *const files[] = {"calculator-flash.bin", "logs\\qemu_process.log",
        "logs\\qemu_protocol.log", "logs\\qemu_frames.log", "logs\\qemu_guest.log"};
    char path[MAX_PATH + 64u];
    for (size_t i = 0u; i < sizeof(files) / sizeof(files[0]); ++i) {
        (void)snprintf(path, sizeof(path), "%s\\%s", directory, files[i]);
        DeleteFileA(path);
    }
    (void)snprintf(path, sizeof(path), "%s\\logs", directory);
    RemoveDirectoryA(path);
    RemoveDirectoryA(directory);
}

static int print_desktop_state(void)
{
    wchar_t path[MAX_PATH];
    const wchar_t suffix[] = L"\\logs\\current_state.json";
    DWORD length = GetModuleFileNameW(NULL, path, MAX_PATH);
    if (length == 0u || length >= MAX_PATH) return 1;
    wchar_t *separator = wcsrchr(path, L'\\');
    if (separator == NULL || (size_t)(separator - path) + sizeof(suffix) / sizeof(*suffix) > MAX_PATH)
        return 1;
    wcscpy(separator, suffix);
    /* Allow the GUI to replace the file while this handle reads one snapshot. */
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
                              NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) {
        fputs("读不到桌面快照。请启动与 CLI 同目录的新版 D991 PC 模拟器。\n", stderr);
        return 1;
    }
    char buffer[4096];
    DWORD received;
    bool ok;
    while ((ok = ReadFile(file, buffer, sizeof(buffer), &received, NULL) != 0) && received != 0u) {
        if (fwrite(buffer, 1u, received, stdout) != received) {
            ok = false;
            break;
        }
    }
    CloseHandle(file);
    return ok && fflush(stdout) == 0 ? 0 : 1;
}

int wmain(int argc, wchar_t **argv)
{
    SetConsoleOutputCP(CP_UTF8);
    if (argc == 2 && wcscmp(argv[1], L"--live") == 0) return print_desktop_state();
    bool each = false;
    const wchar_t *bmp = NULL;
    char bmp_label[4u * MAX_PATH];
    step_t *steps = calloc((size_t)argc, sizeof(*steps));
    if (steps == NULL) return 1;
    unsigned count = 0u;
    for (int i = 1; i < argc; ++i) {
        if (wcscmp(argv[i], L"--each") == 0) each = true;
        else if (wcscmp(argv[i], L"--bmp") == 0 && i + 1 < argc) bmp = argv[++i];
        else if (wcscmp(argv[i], L"--help") == 0) {
            puts("d991_sim_cli [--each] [--bmp FILE] [KEY ...]\n"
                 "d991_sim_cli --live 读取同目录桌面模拟器最近一次快照。\n"
                 "KEY 示例: 1 + 2 = / SHIFT ALPHA = OPTN / 8,4\n"
                 "VALUE:1.25 或 VALUE:1/2/1 输入整项，= 单独确认。\n"
                 "支持 ON、RESET、SHIFT-RESET 和 WAIT:毫秒。默认返回最后一步的 JSON。");
            free(steps);
            return 0;
        } else if (!parse_step(argv[i], &steps[count])) {
            fprintf(stderr, "第 %d 个参数无效（使用 --help 查看用法）\n", i);
            free(steps);
            return 2;
        } else ++count;
    }
    if (bmp != NULL && !WideCharToMultiByte(CP_UTF8, 0, bmp, -1, bmp_label,
                                           sizeof(bmp_label), NULL, NULL)) {
        fputs("BMP 路径过长。\n", stderr);
        free(steps);
        return 2;
    }

    char directory[MAX_PATH];
    if (!make_session_directory(directory)) {
        fputs("无法创建临时仿真目录。\n", stderr);
        free(steps);
        return 1;
    }
    static d991_sim_observation_t out;
    bool ok = d991_sim_init_in_directory(directory) &&
              d991_sim_observe("OBSERVE", &out, OBSERVE_TIMEOUT_MS);
    unsigned completed = 0u;
    while (ok && completed < count) {
        ok = run_step(&steps[completed], &out);
        if (ok) {
            ++completed;
            if (each && completed < count)
                print_observation(&out, steps[completed - 1u].name, completed, NULL);
        }
    }
    if (ok && bmp != NULL && !save_bmp(bmp, &out.screen)) {
        fprintf(stderr, "无法写入 BMP 文件 %s\n", bmp_label);
        ok = false;
    }
    if (ok) print_observation(&out, count == 0u ? "BOOT" : steps[count - 1u].name,
                              count, bmp == NULL ? NULL : bmp_label);
    else if (completed < count || count == 0u) {
        d991_sim_snapshot_t error = {0};
        (void)d991_sim_snapshot(&error);
        fprintf(stderr, "第 %u 步（%s）未返回快照，已完成 %u/%u 步。%s\n",
                completed + 1u, completed < count ? steps[completed].name : "BOOT",
                completed, count, error.last_error);
        (void)d991_sim_write_live_state();
    }
    d991_sim_shutdown();
    if (ok) remove_session_directory(directory);
    else fprintf(stderr, "仿真日志目录 %s\n", directory);
    free(steps);
    return ok ? 0 : 1;
}

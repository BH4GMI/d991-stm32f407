#include "calculator_ui_render.h"

#include "calculator_extension_menu_backgrounds_generated.h"
#include "calculator_extension_menu_icons_generated.h"
#include "calculator_formula.h"
#include "calculator_ui_zh_font.h"

#include <stdio.h>
#include <string.h>

#define MENU_TILE_HEIGHT   23u

static bool render_formula_expression(d991_lcd_t *lcd, const calculator_ui_t *ui,
                                      const calculator_ui_font_provider_t *font);
static bool render_formula_result(d991_lcd_t *lcd, const char *result,
                                  const calculator_ui_font_provider_t *font);
static calculator_formula_t formula_workspace;
/* A formula is one visual run.  Keep its font decision across parser nodes. */
static bool formula_mixed_text;

static void pixel(d991_lcd_t *lcd, int16_t x, int16_t y, bool black)
{
    if (x >= 0 && x < (int16_t)D991_LCD_WIDTH &&
        y >= 0 && y < (int16_t)D991_LCD_GRAPHICS_HEIGHT) {
        (void)d991_lcd_set_graphics_pixel(lcd, (uint16_t)x, (uint8_t)y, black);
    }
}

static void frame(d991_lcd_t *lcd, int16_t x, int16_t y,
                  uint16_t width, uint16_t height, bool black)
{
    d991_lcd_draw_line(lcd, x, y, (int16_t)(x + width - 1u), y, black);
    d991_lcd_draw_line(lcd, x, (int16_t)(y + height - 1u),
                      (int16_t)(x + width - 1u), (int16_t)(y + height - 1u), black);
    d991_lcd_draw_line(lcd, x, y, x, (int16_t)(y + height - 1u), black);
    d991_lcd_draw_line(lcd, (int16_t)(x + width - 1u), y,
                      (int16_t)(x + width - 1u), (int16_t)(y + height - 1u), black);
}

static void draw_utf8(d991_lcd_t *lcd, int16_t x, int16_t lower_left_y,
                      const char *text,
                      const calculator_ui_font_provider_t *font,
                      bool foreground_black, bool opaque)
{
    const calculator_ui_font_provider_t *selected_font = font;
    calculator_ui_text_font_t text_font = formula_mixed_text ?
        CALCULATOR_UI_TEXT_FONT_MIXED : CALCULATOR_UI_TEXT_FONT_AUTO;

    /* The on-board UI subset is compiled into flash.  Keep it independent of
     * the optional TF VWF file: a card read or malformed optional glyph must
     * never turn the calculator's own labels into an empty frame.  ASCII is
     * selected internally by the text engine, so the built-in Chinese
     * provider also remains valid for mixed strings. */
    if (calculator_ui_text_contains_non_ascii(text)) {
        selected_font = calculator_ui_builtin_zh_font();
    }
    calculator_ui_text_draw(lcd, x, lower_left_y, text, selected_font, text_font, false,
                            foreground_black, opaque);
}

void calculator_ui_draw_text(d991_lcd_t *lcd, int16_t x, int16_t y,
                             const char *text,
                             const calculator_ui_font_provider_t *font,
                             bool black, bool opaque)
{
    if (lcd == NULL || text == NULL) return;
    calculator_ui_text_draw(lcd, x, y, text, font,
                            CALCULATOR_UI_TEXT_FONT_AUTO, false,
                            black, opaque);
}

void calculator_ui_draw_extension_text(
    d991_lcd_t *lcd, int16_t x, int16_t y, const char *text,
    const calculator_ui_font_provider_t *font, bool black, bool opaque)
{
    calculator_ui_draw_extension_text_mode(
        lcd, x, y, text, font, CALCULATOR_UI_TEXT_FONT_AUTO, black, opaque);
}

void calculator_ui_draw_extension_text_mode(
    d991_lcd_t *lcd, int16_t x, int16_t y, const char *text,
    const calculator_ui_font_provider_t *font,
    calculator_ui_text_font_t text_font, bool black, bool opaque)
{
    if (lcd == NULL || text == NULL) return;
    calculator_ui_text_draw(lcd, x, y, text, font, text_font, true,
                            black, opaque);
}

static uint16_t font_text_width(const char *text,
                                const calculator_ui_font_provider_t *font)
{
    calculator_ui_text_metrics_t metrics;
    calculator_ui_text_font_t mode = formula_mixed_text ?
        CALCULATOR_UI_TEXT_FONT_MIXED : CALCULATOR_UI_TEXT_FONT_AUTO;
    return calculator_ui_text_measure(text, font, mode, false, &metrics) ?
           metrics.width : 0u;
}

static void set_status_icons(d991_lcd_t *lcd, const calculator_ui_t *ui)
{
    unsigned icon;
    for (icon = 0u; icon < D991_LCD_ICON_COUNT; ++icon) {
        (void)d991_lcd_set_icon(lcd, (d991_lcd_icon_t)icon, false);
    }
    (void)d991_lcd_set_icon(lcd, D991_LCD_ICON_SHIFT, ui->shift);
    (void)d991_lcd_set_icon(lcd, D991_LCD_ICON_ALPHA, ui->alpha);
    (void)d991_lcd_set_icon(lcd, D991_LCD_ICON_DEGREE,
                            ui->angle == CALCULATOR_UI_ANGLE_DEG);
    (void)d991_lcd_set_icon(lcd, D991_LCD_ICON_RADIAN,
                            ui->angle == CALCULATOR_UI_ANGLE_RAD);
    (void)d991_lcd_set_icon(lcd, D991_LCD_ICON_GRADIAN,
                            ui->angle == CALCULATOR_UI_ANGLE_GRA);
    (void)d991_lcd_set_icon(lcd, D991_LCD_ICON_SOLAR, true);
}

static void render_calculate(d991_lcd_t *lcd, const calculator_ui_t *ui,
                             const calculator_ui_font_provider_t *font)
{
    const char *message;
    if (!render_formula_expression(lcd, ui, font)) {
        draw_utf8(lcd, 3, 21, "公式过长", font, true, false);
    }

    if (ui->error) {
        message = ui->message[0] == '\0' ? "错误" : ui->message;
        draw_utf8(lcd, 3, 53, message, font, true, false);
    } else if (ui->result_valid) {
        if (!render_formula_result(lcd, ui->result, font)) {
            draw_utf8(lcd, 3, 55, "结果无法排版", font, true, false);
        }
    }
    if (ui->memory_mode != 0u) {
        draw_utf8(lcd, 168, 55, ui->memory_mode == 1u ? "STO" : "RCL",
                  font, true, false);
    }
    if (ui->app == CALCULATOR_UI_APP_BASE_N) {
        const char *base_name = ui->base == 2u ? "BIN" : ui->base == 8u ? "OCT" :
                                ui->base == 16u ? "HEX" : "DEC";
        char base_label[6] = {'[', base_name[0], base_name[1], base_name[2], ']', '\0'};
        /* The base indicator uses the large mixed-mode ASCII set like the
           input line; the hand-drawn large brackets keep [ ] symmetric. */
        calculator_ui_text_draw(lcd, 1, 10, base_label, font,
                                CALCULATOR_UI_TEXT_FONT_MIXED, false,
                                true, false);
        if (ui->base_options) {
            static const char *const options[6] = {"and", "or", "xor", "xnor", "Not", "Neg"};
            uint8_t index;
            d991_lcd_fill_rect(lcd, 0, 25, 192u, 39u, false);
            frame(lcd, 0, 25, 192u, 39u, true);
            for (index = 0u; index < 6u; ++index) {
                draw_utf8(lcd, (int16_t)(7 + (index % 3u) * 63u),
                          (int16_t)(38 + (index / 3u) * 16u),
                          options[index], font, true, false);
            }
        }
    }
    if (ui->app == CALCULATOR_UI_APP_MATRIX && ui->matrix_options) {
        const char *title;
        const char *line_one;
        const char *line_two;
        d991_lcd_fill_rect(lcd, 0, 25, 192u, 39u, false);
        if (ui->matrix_options_stage == 0u) {
            title = "矩阵菜单  按数字选择";
            line_one = "1定义  2变量  3Det";
            line_two = "4逆矩  5转置  6更多";
        } else if (ui->matrix_options_stage == 1u) {
            title = "矩阵变量  按数字插入";
            line_one = "1 MatA  2 MatB  3 MatC";
            line_two = "4 MatD  5 MatAns  6返回";
        } else {
            title = "更多运算  按数字插入";
            line_one = "1 A×2  2 2×A  3单位";
            line_two = "4 A+B  5 A-B  6返回";
        }
        draw_utf8(lcd, 2, 37, title, font, true, false);
        draw_utf8(lcd, 2, 50, line_one, font, true, false);
        draw_utf8(lcd, 2, 62, line_two, font, true, false);
    }
}

static void draw_matrix_brackets(d991_lcd_t *lcd, int16_t x, int16_t y,
                                 uint16_t width, uint16_t height)
{
    d991_lcd_draw_line(lcd, x + 1, y, x, y, true);
    d991_lcd_draw_line(lcd, x, y, x, (int16_t)(y + height), true);
    d991_lcd_draw_line(lcd, x, (int16_t)(y + height), x + 1,
                       (int16_t)(y + height), true);
    d991_lcd_draw_line(lcd, (int16_t)(x + width - 1u), y,
                       (int16_t)(x + width), y, true);
    d991_lcd_draw_line(lcd, (int16_t)(x + width), y,
                       (int16_t)(x + width), (int16_t)(y + height), true);
    d991_lcd_draw_line(lcd, (int16_t)(x + width), (int16_t)(y + height),
                       (int16_t)(x + width - 1u), (int16_t)(y + height), true);
}

static void render_matrix_target(d991_lcd_t *lcd, const calculator_ui_t *ui,
                                 const calculator_ui_font_provider_t *font)
{
    static const char *const labels[4] = {"MatA", "MatB", "MatC", "MatD"};
    uint8_t index;
    draw_utf8(lcd, 2, 12, "定义矩阵", font, true, false);
    for (index = 0u; index < 4u; ++index) {
        int16_t x = (int16_t)(8u + (index % 2u) * 92u);
        int16_t y = (int16_t)(17u + (index / 2u) * 19u);
        bool selected = index == ui->matrix_target;
        d991_lcd_fill_rect(lcd, x - 3, y - 2, 78u, 16u, selected);
        draw_utf8(lcd, x, (int16_t)(y + 9), labels[index], font, !selected, false);
    }
}

static void render_matrix_dimensions(d991_lcd_t *lcd, const calculator_ui_t *ui,
                                     const calculator_ui_font_provider_t *font)
{
    char text[32];
    draw_utf8(lcd, 2, 12, "矩阵尺寸", font, true, false);
    (void)snprintf(text, sizeof(text), "Mat%c", (char)('A' + ui->matrix_target));
    draw_utf8(lcd, 2, 25, text, font, true, false);
    (void)snprintf(text, sizeof(text), "行  %u", (unsigned)ui->matrix_rows);
    d991_lcd_fill_rect(lcd, 0, 29, 92u, 15u, ui->matrix_dimension_field == 0u);
    draw_utf8(lcd, 4, 42, text, font, ui->matrix_dimension_field != 0u, false);
    (void)snprintf(text, sizeof(text), "列  %u", (unsigned)ui->matrix_columns);
    d991_lcd_fill_rect(lcd, 96, 29, 92u, 15u, ui->matrix_dimension_field == 1u);
    draw_utf8(lcd, 100, 42, text, font, ui->matrix_dimension_field != 1u, false);
}

static void render_matrix_grid(d991_lcd_t *lcd, const calculator_ui_t *ui,
                               const calculator_ui_font_provider_t *font,
                               bool editable)
{
    uint8_t row;
    uint8_t column;
    uint8_t rows = ui->matrix_snapshot_rows != 0u ? ui->matrix_snapshot_rows : ui->matrix_rows;
    uint8_t columns = ui->matrix_snapshot_columns != 0u ? ui->matrix_snapshot_columns : ui->matrix_columns;
    uint8_t visible_rows = rows > 3u ? 3u : rows;
    uint8_t visible_columns = columns > 8u ? 10u :
                              columns > 5u ? 6u : columns;
    uint8_t row_start = ui->matrix_view_row_start;
    uint8_t column_start = ui->matrix_view_column_start;
    uint16_t cell_width = columns > 8u ? 18u : columns > 4u ? 28u : 42u;
    uint16_t width = (uint16_t)(visible_columns * cell_width + 2u);
    uint16_t height = (uint16_t)(visible_rows * 12u);
    int16_t x = (int16_t)(96 - width / 2u);
    int16_t y = (int16_t)(14u + (36u > height ? (36u - height) / 2u : 0u));
    if (row_start + visible_rows > rows) row_start = (uint8_t)(rows - visible_rows);
    if (column_start + visible_columns > columns) {
        column_start = (uint8_t)(columns - visible_columns);
    }
    if (x < 2) x = 2;
    draw_matrix_brackets(lcd, (int16_t)(x - 2), y, width, height);
    for (row = 0u; row < visible_rows; ++row) {
        for (column = 0u; column < visible_columns; ++column) {
            uint8_t source_row = (uint8_t)(row_start + row);
            uint8_t source_column = (uint8_t)(column_start + column);
            uint16_t index = (uint16_t)source_row * columns + source_column;
            bool selected = source_row == ui->matrix_row &&
                            source_column == ui->matrix_column;
            const char *value = editable && selected ? ui->matrix_cell_input :
                                index < CALCULATOR_UI_MATRIX_CELL_COUNT &&
                                ui->matrix_snapshot[index][0] != '\0' ?
                                ui->matrix_snapshot[index] : "0";
            int16_t cell_x = (int16_t)(x + column * cell_width);
            int16_t cell_y = (int16_t)(y + row * 12u);
            if (selected) d991_lcd_fill_rect(lcd, cell_x, cell_y, cell_width, 11u, true);
            draw_utf8(lcd, cell_x + 1, cell_y + 10, value, font, !selected, false);
        }
    }
}

static void render_matrix_editor(d991_lcd_t *lcd, const calculator_ui_t *ui,
                                 const calculator_ui_font_provider_t *font)
{
    char title[24];
    (void)snprintf(title, sizeof(title), "编辑 Mat%c  %u/%u",
                   (char)('A' + ui->matrix_target),
                   (unsigned)(ui->matrix_row + 1u), (unsigned)(ui->matrix_column + 1u));
    draw_utf8(lcd, 2, 12, title, font, true, false);
    render_matrix_grid(lcd, ui, font, true);
    d991_lcd_fill_rect(lcd, 0, 49, 192u, 14u, true);
    draw_utf8(lcd, 3, 59, ui->matrix_cell_input, font, false, false);
}

static void render_matrix_viewer(d991_lcd_t *lcd, const calculator_ui_t *ui,
                                const calculator_ui_font_provider_t *font)
{
    char title[32];
    if (ui->matrix_view_target < CALCULATOR_UI_MATRIX_ANSWER_TARGET) {
        (void)snprintf(title, sizeof(title), "Mat%c  %u,%u",
                       (char)('A' + ui->matrix_view_target),
                       (unsigned)(ui->matrix_row + 1u),
                       (unsigned)(ui->matrix_column + 1u));
    } else {
        (void)snprintf(title, sizeof(title), "MatAns  %u,%u",
                       (unsigned)(ui->matrix_row + 1u),
                       (unsigned)(ui->matrix_column + 1u));
    }
    draw_utf8(lcd, 2, 12, title, font, true, false);
    render_matrix_grid(lcd, ui, font, false);
}

static bool advanced_render_has_operation(const calculator_ui_t *ui)
{
    return ui->app == CALCULATOR_UI_APP_VECTOR ||
           ui->app == CALCULATOR_UI_APP_STATISTICS ||
           ui->app == CALCULATOR_UI_APP_INEQUALITY ||
           ui->app == CALCULATOR_UI_APP_RATIO;
}

static const char *advanced_operation_label(const calculator_ui_t *ui)
{
    static const char *const vector[] = {
        "A+B", "A-B", "A.B", "A x B", "|A|", "unit(A)", "angle"
    };
    static const char *const statistics[] = {"summary", "linear", "quadratic"};
    static const char *const inequality[] = {"<", "<=", ">", ">="};
    static const char *const ratio[] = {"A:B=X:D", "A:B=C:X"};
    const char *const *labels = NULL;
    uint8_t count = 0u;
    if (ui->app == CALCULATOR_UI_APP_VECTOR) {
        labels = vector;
        count = (uint8_t)(sizeof(vector) / sizeof(vector[0]));
    } else if (ui->app == CALCULATOR_UI_APP_STATISTICS) {
        labels = statistics;
        count = (uint8_t)(sizeof(statistics) / sizeof(statistics[0]));
    } else if (ui->app == CALCULATOR_UI_APP_INEQUALITY) {
        labels = inequality;
        count = (uint8_t)(sizeof(inequality) / sizeof(inequality[0]));
    } else if (ui->app == CALCULATOR_UI_APP_RATIO) {
        labels = ratio;
        count = (uint8_t)(sizeof(ratio) / sizeof(ratio[0]));
    }
    return labels != NULL && ui->advanced_operation < count ?
           labels[ui->advanced_operation] : "";
}

static const char *advanced_field_label(const calculator_ui_t *ui, uint8_t field)
{
    if (ui->app == CALCULATOR_UI_APP_VECTOR) return field == 0u ? "A" : field == 1u ? "B" : "op";
    if (ui->app == CALCULATOR_UI_APP_STATISTICS) return field == 0u ? "data" : "fit";
    if (ui->app == CALCULATOR_UI_APP_SPREADSHEET || ui->app == CALCULATOR_UI_APP_TABLE) {
        return field == 0u ? "f(x)" : field == 1u ? "g(x)" : field == 2u ? "start" : field == 3u ? "end" : "step";
    }
    if (ui->app == CALCULATOR_UI_APP_EQUATION) {
        return field == 0u ? "未知数" :
               field == 1u ? "式1" : field == 2u ? "式2" :
               field == 3u ? "式3" : "式4";
    }
    if (ui->app == CALCULATOR_UI_APP_INEQUALITY) return field == 0u ? "coeff" : "rel";
    if (ui->app == CALCULATOR_UI_APP_RATIO) return field == 0u ? "A" : field == 1u ? "B" : field == 2u ? "C" : field == 3u ? "D" : "mode";
    return "input";
}

static void render_advanced(d991_lcd_t *lcd, const calculator_ui_t *ui,
                            const calculator_ui_font_provider_t *font)
{
    uint8_t row;
    char line[80];
    const char *title = calculator_ui_app_name((calculator_ui_t *)ui, ui->app);
    formula_mixed_text = true;
    draw_utf8(lcd, 2, 11, title, font, true, false);
    (void)snprintf(line, sizeof(line), "%u/%u", (unsigned)(ui->advanced_field + 1u),
                   (unsigned)ui->advanced_field_count);
    /* Compact font, right-anchored: the large mixed digits ran to the edge. */
    formula_mixed_text = false;
    draw_utf8(lcd, (int16_t)(189 - font_text_width(line, font)), 11, line,
              font, true, false);
    formula_mixed_text = true;
    for (row = 0u; row < 4u; ++row) {
        uint8_t field = (uint8_t)(ui->advanced_scroll + row);
        int16_t y = (int16_t)(13u + row * 11u);
        bool selected;
        if (field >= ui->advanced_field_count) break;
        selected = field == ui->advanced_field;
        d991_lcd_fill_rect(lcd, 0, y, 190u, 11u, selected);
        if (advanced_render_has_operation(ui) &&
            field + 1u == ui->advanced_field_count) {
            (void)snprintf(line, sizeof(line), "%s  %s", advanced_field_label(ui, field),
                           advanced_operation_label(ui));
        } else {
            (void)snprintf(line, sizeof(line), "%s  %s", advanced_field_label(ui, field),
                           ui->advanced_fields[field]);
        }
        draw_utf8(lcd, 3, (int16_t)(y + 9), line, font, !selected, false);
    }
    if (ui->error) {
        draw_utf8(lcd, 2, 57, ui->message[0] == '\0' ? "error" : ui->message,
                  font, true, false);
    } else if (ui->advanced_result_valid) {
        const char *separator = strchr(ui->advanced_result, '\n');
        if (separator != NULL) {
            char first[80];
            size_t length = (size_t)(separator - ui->advanced_result);
            if (length >= sizeof(first)) length = sizeof(first) - 1u;
            memcpy(first, ui->advanced_result, length);
            first[length] = '\0';
            draw_utf8(lcd, 2, 52, first, font, true, false);
            draw_utf8(lcd, 2, 63, separator + 1, font, true, false);
        } else {
            draw_utf8(lcd, 2, 57, ui->advanced_result, font, true, false);
        }
    } else {
        draw_utf8(lcd, 2, 63, "up/down field  = run", font, true, false);
    }
    formula_mixed_text = false;
}

/*
 * The menu artwork on the original ClassWiz is a small, fixed LCD bitmap.
 * Keeping the artwork as rows of pixels (rather than composing text glyphs
 * and anti-aliased-looking lines) keeps the PC preview and GD32 firmware
 * identical.  A '#' is a foreground LCD dot; spaces are left untouched so
 * the selected-cell inversion remains visible behind the icon.
 */
static void draw_icon_bitmap(d991_lcd_t *lcd, int16_t x, int16_t y,
                             const char *const *rows, uint8_t height,
                             bool black)
{
    uint8_t row;
    for (row = 0u; row < height; ++row) {
        const char *p = rows[row];
        uint8_t column = 0u;
        while (*p != '\0') {
            if (*p == '#' && column < 24u) {
                pixel(lcd, (int16_t)(x + column), (int16_t)(y + row), black);
            }
            ++column;
            ++p;
        }
    }
}

static void draw_packed_icon(d991_lcd_t *lcd, int16_t x, int16_t y,
                             const uint8_t *pixels, uint8_t width,
                             uint8_t height, uint8_t stride, bool black)
{
    uint8_t row;
    uint8_t column;
    if (pixels == NULL || width == 0u || height == 0u || stride == 0u) return;
    for (row = 0u; row < height; ++row) {
        for (column = 0u; column < width; ++column) {
            bool source_black =
                (pixels[(size_t)row * stride + (column >> 3u)] &
                 (uint8_t)(0x80u >> (column & 7u))) != 0u;
            /* Extension icon bitmaps are masks: zero pixels are transparent
               so the tile background remains visible below the icon. */
            if (source_black) {
                pixel(lcd, (int16_t)(x + column), (int16_t)(y + row), black);
            }
        }
    }
}

/* Position the visible mask, rather than its file rectangle.  The supplied
   artwork has intentionally different crops; centering the set-pixel mass
   keeps sparse/asymmetric glyphs optically aligned in the common tile. */
static void draw_centered_packed_icon(d991_lcd_t *lcd, int16_t tile_x,
                                      int16_t tile_y, const uint8_t *pixels,
                                      uint8_t width, uint8_t height,
                                      uint8_t stride, bool black)
{
    uint8_t row;
    uint8_t column;
    uint8_t min_x = width;
    uint8_t min_y = height;
    uint8_t max_x = 0u;
    uint8_t max_y = 0u;
    uint32_t count = 0u;
    uint32_t sum_x = 0u;
    uint32_t sum_y = 0u;
    int16_t draw_x;
    int16_t draw_y;
    if (pixels == NULL || width == 0u || height == 0u || stride == 0u ||
        stride > 6u || (size_t)stride * height > 192u) return;
    for (row = 0u; row < height; ++row) {
        for (column = 0u; column < width; ++column) {
            if ((pixels[(size_t)row * stride + (column >> 3u)] &
                 (uint8_t)(0x80u >> (column & 7u))) == 0u) continue;
            if (column < min_x) min_x = column;
            if (column > max_x) max_x = column;
            if (row < min_y) min_y = row;
            if (row > max_y) max_y = row;
            sum_x += column;
            sum_y += row;
            ++count;
        }
    }
    if (count == 0u) return;
    /* A one-pixel downward optical bias leaves room for the lower-right
       sequence while matching the visual center of the reference tiles. */
    draw_x = (int16_t)(tile_x + 23 - (int16_t)(sum_x / count) - 1);
    draw_y = (int16_t)(tile_y + 10 - (int16_t)(sum_y / count));
    if (draw_x + (int16_t)max_x - (int16_t)min_x >= tile_x + 46) {
        draw_x = (int16_t)(tile_x + 45 - max_x);
    }
    if (draw_x + (int16_t)min_x < tile_x) draw_x = (int16_t)(tile_x - min_x);
    if (draw_y + (int16_t)max_y - (int16_t)min_y >= tile_y + 22) {
        draw_y = (int16_t)(tile_y + 21 - max_y);
    }
    if (draw_y + (int16_t)min_y < tile_y) draw_y = (int16_t)(tile_y - min_y);
    draw_packed_icon(lcd, draw_x, draw_y, pixels, width, height, stride,
                     black);
}

static void draw_extension_menu_background(d991_lcd_t *lcd,
                                           int16_t x, int16_t y,
                                           bool selected)
{
    const calculator_extension_menu_background_t *background =
        &calculator_extension_menu_backgrounds[selected ? 0u : 1u];
    draw_packed_icon(lcd, x, y, background->pixels, background->width,
                     background->height, background->stride, true);
}

static void draw_app_icon(d991_lcd_t *lcd, uint32_t app, int16_t x, int16_t y,
                          const calculator_ui_font_provider_t *font, bool black)
{
    static const char *const extension[] = {
        "......................", ".#####..................", "#.....#.................",
        "#.....#..+.............", "#.....#.................", ".#####..................",
        "......................", "......................", "......................",
        "......................", "......................", "......................",
        "......................", "......................", "......................",
        "......................", "......................"
    };
    static const char *const inequality[] = {
        "......................", "..#####...............", ".#....................",
        "..####................", "......#...............", "..#####...............",
        "......................", "......................", "......................",
        "......................", "......................", "......................",
        "......................", "......................", "......................",
        "......................", "......................"
    };
    static const char *const ratio[] = {
        "......................", "..###.....###.........", ".#...#...#...#........",
        ".#...#...#...#........", "..###.....###.........", "......:...............",
        "......................", "......................", "......................",
        "......................", "......................", "......................",
        "......................", "......................", "......................",
        "......................", "......................"
    };
    const char *const *bitmap = app == CALCULATOR_UI_APP_INEQUALITY ? inequality :
                                app == CALCULATOR_UI_APP_RATIO ? ratio : extension;
    (void)font;
    draw_icon_bitmap(lcd, x, y, bitmap, 17u, black);
}

static void draw_extension_app_icon(d991_lcd_t *lcd,
                                    const calculator_ui_t *ui,
                                    uint32_t extension_index,
                                    int16_t x, int16_t y,
                                    const calculator_ui_font_provider_t *font,
                                    bool black)
{
    uint8_t pixels[192u];
    uint8_t width = 0u;
    uint8_t height = 0u;
    uint8_t stride = 0u;
    (void)font;
    if (ui != NULL && ui->extension_icon != NULL &&
        ui->extension_icon(ui->extension_icon_context, extension_index,
                           pixels, sizeof(pixels), &width, &height, &stride)) {
        if (width == 0u || height == 0u) return;
        if (width <= 48u && height <= 23u && stride <= 6u &&
            (size_t)stride * height <= sizeof(pixels)) {
            draw_centered_packed_icon(lcd, x, y, pixels, width, height, stride,
                                      black);
            return;
        }
    }
    draw_app_icon(lcd, extension_index, x, y, font, black);
}

static uint8_t format_menu_number(uint32_t item, char number[12])
{
    static const char digits[] = "0123456789ABCDEF";
    char reverse[8];
    uint32_t value = item + 1u;
    uint8_t count = 0u;
    uint8_t index;
    do { reverse[count++] = digits[value & 0x0fu]; value >>= 4u; }
    while (value != 0u && count < sizeof(reverse));
    for (index = 0u; index < count; ++index) number[index] = reverse[count - index - 1u];
    number[count] = '\0';
    return count;
}

static void render_menu(d991_lcd_t *lcd, const calculator_ui_t *ui,
                        const calculator_ui_font_provider_t *font)
{
    /* The launcher uses an overlapping two-row window. Moving down advances
       one row (four entries), preserving the previous row as context. */
    /* The launcher window is tracked in ui->menu_page and only moves once
       the cursor leaves the displayed two-row window (menu_keep_visible);
       re-apply the tail clamp here in case app_count changed since. */
    uint32_t page = ui->menu_page;
    uint32_t first = page * 4u;
    if (ui->app_count > 8u && first + 8u > ui->app_count) {
        /* Keep row alignment so the final window starts on a new row. */
        first = ((ui->app_count - 1u) / 4u - 1u) * 4u;
        page = first / 4u;
    }
    uint8_t slot;
    for (slot = 0u; slot < 8u; ++slot) {
        uint32_t item = first + slot;
        int16_t cell_x = (int16_t)((slot % 4u) * 48u);
        int16_t cell_y = (int16_t)((slot / 4u) * MENU_TILE_HEIGHT);
        bool selected = item == ui->menu_index;
        char number[12];
        int16_t number_x;
        if (item >= ui->app_count) {
            continue;
        }
        (void)format_menu_number(item, number);
        /* Every tile uses the supplied background first.  Built-in and
           extension icons are then composited from white-pixel masks. */
        draw_extension_menu_background(lcd, cell_x, cell_y, selected);
        if (item < CALCULATOR_EXTENSION_MENU_ICON_COUNT - 1u) {
            const calculator_extension_menu_icon_t *icon =
                &calculator_extension_menu_icons[item];
            draw_centered_packed_icon(lcd, (int16_t)(cell_x - 2), cell_y,
                                      icon->pixels,
                                      icon->width, icon->height, icon->stride,
                                      !selected);
        } else if (item < CALCULATOR_UI_BUILTIN_APP_COUNT) {
            draw_app_icon(lcd, item, (int16_t)(cell_x - 2), cell_y, font,
                          !selected);
        } else {
            draw_extension_app_icon(lcd, ui,
                                    item - CALCULATOR_UI_BUILTIN_APP_COUNT,
                                    (int16_t)(cell_x - 2), cell_y, font,
                                    !selected);
        }
        /* Keep the serial one physical LCD pixel inside the supplied notch;
           the glyph itself remains an integer-pixel bitmap. */
        number_x = (int16_t)(cell_x + 45 - font_text_width(number, font));
        if (number_x < cell_x + 2) number_x = (int16_t)(cell_x + 2);
        /* The supplied background reserves its lower-right notch for the
           sequence: selected artwork has a light notch, unselected artwork
           has a dark notch, so the number follows the selected polarity. */
        draw_utf8(lcd, number_x, cell_y + 22, number, font, selected, false);
    }
    {
        char number[13];
        uint8_t number_length = format_menu_number(ui->menu_index, number);
        int16_t name_x;
        number[number_length] = ':';
        number[number_length + 1u] = '\0';
        formula_mixed_text = true;
        draw_utf8(lcd, 3, 58, number, font, true, false);
        name_x = (int16_t)(3 + font_text_width(number, font) + 2u);
        draw_utf8(lcd, name_x, 58,
                  calculator_ui_app_name((calculator_ui_t *)ui, ui->menu_index),
                  font, true, false);
        formula_mixed_text = false;
    }
    if (page == 0u) {
        d991_lcd_draw_line(lcd, 94, 47, 97, 50, true);
        d991_lcd_draw_line(lcd, 97, 50, 100, 47, true);
    } else {
        d991_lcd_draw_line(lcd, 94, 61, 97, 58, true);
        d991_lcd_draw_line(lcd, 97, 58, 100, 61, true);
    }
}

static void render_setup(d991_lcd_t *lcd, const calculator_ui_t *ui,
                         const calculator_ui_font_provider_t *font)
{
    static const char *const labels[CALCULATOR_UI_SETUP_COUNT] = {
        "输入/输出", "角度单位", "显示格式", "工程符号",
        "分数结果", "数字分隔", "对比度", "自动关机",
        "存储管理", "频率", "视频"
    };
    uint8_t items = calculator_ui_setup_item_count(ui);
    uint8_t first_item = ui->setup_scroll;
    uint8_t row;
    uint8_t thumb_y = items <= 4u ? 5u :
                      (uint8_t)(5u + (uint16_t)first_item * 34u /
                                      (items - 4u));
    formula_mixed_text = true;
    for (row = 0u; row < 4u; ++row) {
        uint8_t item = (uint8_t)(first_item + row);
        int16_t y = (int16_t)(1u + row * 15u);
        char number[5];
        bool selected;
        if (item >= items) {
            break;
        }
        selected = item == ui->setup_index;
        (void)snprintf(number, sizeof(number), "%u:", (unsigned)(item + 1u));
        d991_lcd_fill_rect(lcd, 0, y, 186u, 15u, selected);
        draw_utf8(lcd, 2, (int16_t)(y + 11), number, font, !selected, false);
        /* Large mixed-mode digits make "N:" wider than the old fixed 14 px;
           place the label just past the measured prefix instead. */
        draw_utf8(lcd, (int16_t)(2 + font_text_width(number, font) + 2),
                  (int16_t)(y + 11), labels[item], font, !selected, false);
    }
    d991_lcd_draw_line(lcd, 190, 4, 190, 58, true);
    d991_lcd_fill_rect(lcd, 188, thumb_y, 4u, 19u, true);
    formula_mixed_text = false;
}

static void render_setup_detail(d991_lcd_t *lcd, const calculator_ui_t *ui,
                                const calculator_ui_font_provider_t *font)
{
    static const char *const labels[CALCULATOR_UI_SETUP_COUNT] = {
        "输入/输出", "角度单位", "显示格式", "工程符号",
        "分数结果", "数字分隔", "对比度", "自动关机",
        "存储管理", "频率", "视频"
    };
    const char *value = "---";
    char text[32];
    if (ui->setup_index >= calculator_ui_setup_item_count(ui)) {
        return;
    }
    draw_utf8(lcd, 2, 12, labels[ui->setup_index], font, true, false);
    d991_lcd_draw_line(lcd, 0, 18, 191, 18, true);
    if (ui->setup_index == CALCULATOR_UI_SETUP_FREQUENCY_INDEX) {
        d991_lcd_fill_rect(lcd, 0, 21, 191u, 13u,
                           ui->frequency_field == 0u);
        d991_lcd_fill_rect(lcd, 0, 35, 191u, 13u,
                           ui->frequency_field == 1u);
        (void)snprintf(text, sizeof(text), "空闲:%uMHz", (unsigned)ui->idle_frequency_mhz);
        draw_utf8(lcd, 2, 32, text, font, ui->frequency_field != 0u, false);
        (void)snprintf(text, sizeof(text), "计算:%uMHz", (unsigned)ui->compute_frequency_mhz);
        draw_utf8(lcd, 2, 46, text, font, ui->frequency_field != 1u, false);
        if (ui->frequency_editing) {
            (void)snprintf(text, sizeof(text), "%s_", ui->frequency_input);
            draw_utf8(lcd, 95, ui->frequency_field == 0u ? 32 : 46, text,
                      font, false, false);
        }
        draw_utf8(lcd, 2, 62, "AC返回 =确定", font, true, false);
        return;
    }
    switch (ui->setup_index) {
    case 0u:
        value = ui->output == CALCULATOR_UI_OUTPUT_MATH ? "数学" : "线性";
        break;
    case 1u:
        value = ui->angle == CALCULATOR_UI_ANGLE_DEG ? "DEG" :
                ui->angle == CALCULATOR_UI_ANGLE_RAD ? "RAD" : "GRA";
        break;
    case 2u:
        calculator_ui_number_format_label(ui, text, sizeof(text));
        value = text;
        break;
    case 3u:
        value = ui->fraction_format ? "开" : "关";
        break;
    case CALCULATOR_UI_SETUP_CONTRAST_INDEX:
        (void)snprintf(text, sizeof(text), "%u", (unsigned)ui->contrast);
        value = text;
        break;
    default:
        break;
    }
    draw_utf8(lcd, 2, 35, value, font, true, false);
    draw_utf8(lcd, 2, 55, "AC返回 =确定", font, true, false);
}

static void render_video_files(d991_lcd_t *lcd, const calculator_ui_t *ui,
                               const calculator_ui_font_provider_t *font)
{
    char number[16];
    char name[CALCULATOR_UI_EXTENSION_NAME_CAPACITY];
    d991_lcd_fill_rect(lcd, 0, 0, 192, 63, false);
    draw_utf8(lcd, 4, 12, "视频文件", font, true, false);
    (void)snprintf(number, sizeof(number), "%u/%u", (unsigned)(ui->video_index + 1u), (unsigned)ui->video_count);
    formula_mixed_text = false;
    draw_utf8(lcd, (int16_t)(188 - font_text_width(number, font)), 12, number,
              font, true, false);
    name[0] = '\0';
    if (ui->video_name != NULL) {
        (void)ui->video_name(ui->video_name_context, ui->video_index,
                             name, sizeof(name));
    }
    if (name[0] == '\0') strcpy(name, "VIDEO");
    draw_utf8(lcd, 4, 30, name, font, true, false);
    draw_utf8(lcd, 4, 46, "上下选择", font, true, false);
    draw_utf8(lcd, 4, 61, "=播放  菜单/AC返回", font, true, false);
}

static void render_storage(d991_lcd_t *lcd, const calculator_ui_t *ui,
                           const calculator_ui_font_provider_t *font)
{
    static const char *const actions[5] = {
        "计算数据 清除", "程序数据 管理", "扩展数据 清除", "全部数据 清除", "返回"
    };
    static const char *const calc_state[2] = {"计算数据:无", "计算数据:有"};
    static const char *const ext_state[2] = {"扩展数据:无", "扩展数据:有"};
    const char *status = ui->storage_message[0] != '\0' ? ui->storage_message :
                         (ui->storage_present ? "EEPROM:正常" : "EEPROM:未安装");
    uint8_t index;
    draw_utf8(lcd, 2, 12, status, font, true, false);
    draw_utf8(lcd, 2, 27, calc_state[ui->storage_calculator_data ? 1u : 0u],
              font, true, false);
    draw_utf8(lcd, 2, 42, ext_state[ui->storage_extension_data ? 1u : 0u],
              font, true, false);
    index = ui->storage_index < 5u ? ui->storage_index : 4u;
    d991_lcd_fill_rect(lcd, 0, 44, 192u, 16u, index == 4u ? false : true);
    draw_utf8(lcd, 2, 57, ui->storage_confirm ? "再次按=确认" : actions[index],
              font, index == 4u, false);
}

static size_t append_text(char *line, size_t capacity, size_t offset, const char *text)
{
    while (text != NULL && *text != '\0' && offset + 1u < capacity) {
        line[offset++] = *text++;
    }
    line[offset] = '\0';
    return offset;
}

static size_t append_hex32(char *line, size_t capacity, size_t offset, uint32_t value)
{
    static const char digits[] = "0123456789ABCDEF";
    int8_t shift;
    for (shift = 28; shift >= 0 && offset + 1u < capacity; shift -= 4) {
        line[offset++] = digits[(value >> (uint8_t)shift) & 0x0fu];
    }
    line[offset] = '\0';
    return offset;
}

static size_t append_u16(char *line, size_t capacity, size_t offset, uint16_t value)
{
    char reversed[5];
    uint8_t count = 0u;
    do {
        reversed[count++] = (char)('0' + value % 10u);
        value = (uint16_t)(value / 10u);
    } while (value != 0u && count < sizeof(reversed));
    while (count != 0u && offset + 1u < capacity) line[offset++] = reversed[--count];
    line[offset] = '\0';
    return offset;
}

static void render_storage_programs(d991_lcd_t *lcd, const calculator_ui_t *ui,
                                    const calculator_ui_font_provider_t *font)
{
    uint8_t item_count = (uint8_t)(ui->storage_program_count + 1u);
    uint8_t first = ui->storage_program_index > 2u ?
                    (uint8_t)(ui->storage_program_index - 2u) : 0u;
    uint8_t row;
    draw_utf8(lcd, 2, 12, "扩展程序数据", font, true, false);
    for (row = 0u; row < 3u; ++row) {
        uint8_t item = (uint8_t)(first + row);
        char line[48];
        size_t offset = 0u;
        bool selected;
        if (item >= item_count) break;
        line[0] = '\0';
        if (item == ui->storage_program_count) {
            offset = append_text(line, sizeof(line), offset, "返回");
        } else {
            offset = append_text(line, sizeof(line), offset,
                ui->storage_program_names[item][0] != '\0' ?
                ui->storage_program_names[item] : "程序");
            if (ui->storage_program_names[item][0] == '\0') {
                offset = append_text(line, sizeof(line), offset, " ");
                offset = append_hex32(line, sizeof(line), offset,
                                      ui->storage_program_ids[item]);
            }
            offset = append_text(line, sizeof(line), offset, " ");
            offset = append_u16(line, sizeof(line), offset,
                                ui->storage_program_bytes[item]);
            offset = append_text(line, sizeof(line), offset, "B");
        }
        (void)offset;
        selected = item == ui->storage_program_index;
        d991_lcd_fill_rect(lcd, 0, (uint8_t)(15u + row * 15u), 192u, 15u, selected);
        draw_utf8(lcd, 2, (int16_t)(27u + row * 15u), line, font, !selected, false);
    }
    if (ui->storage_program_confirm) {
        d991_lcd_fill_rect(lcd, 0, 45, 192u, 15u, true);
        draw_utf8(lcd, 2, 57, "再次按=确认", font, false, false);
    }
}

typedef calculator_ui_document_metrics_t layout_size_t;

static uint16_t maximum_width(uint16_t first, uint16_t second)
{
    return first > second ? first : second;
}

/* Mirror of the text engine's script-exponent test: digit-only exponents
   render as small superscripts. */
static bool script_exponent_layout(const calculator_ui_layout_node_t *node)
{
    const char *text;
    if (node == NULL || node->type != CALCULATOR_UI_LAYOUT_TEXT) return false;
    text = node->text;
    if (text == NULL || text[0] == '\0') return false;
    for (; *text != '\0'; ++text) {
        if ((*text < '0' || *text > '9') && *text != '-') return false;
    }
    return true;
}

static layout_size_t measure_layout(const calculator_ui_layout_node_t *node,
                                    const calculator_ui_font_provider_t *font)
{
    layout_size_t size = {0u, 0u};
    calculator_ui_text_font_t text_font = formula_mixed_text ?
        CALCULATOR_UI_TEXT_FONT_MIXED : CALCULATOR_UI_TEXT_FONT_AUTO;
    (void)calculator_ui_document_measure(node, font, text_font, &size);
    return size;
}

static bool layout_contains_non_ascii(const calculator_ui_layout_node_t *node)
{
    return calculator_ui_document_contains_non_ascii(node);
}

static void draw_layout(d991_lcd_t *lcd, const calculator_ui_layout_node_t *node,
                        int16_t x, int16_t lower_left_y,
                        const calculator_ui_font_provider_t *font)
{
    calculator_ui_text_font_t text_font = formula_mixed_text ?
        CALCULATOR_UI_TEXT_FONT_MIXED : CALCULATOR_UI_TEXT_FONT_AUTO;
    calculator_ui_document_draw(lcd, x, lower_left_y, node, font, text_font,
                                true);
}

typedef struct {
    int16_t x;
    int16_t y;
    uint8_t height;
    /* The caret sits inside an empty slot box; draw the box inverted
       (FX-style) instead of overlapping a bar with it. */
    bool placeholder_box;
} formula_cursor_t;

static uint16_t text_prefix_width(const char *text, uint16_t byte_count,
                                  const calculator_ui_font_provider_t *font)
{
    return calculator_ui_text_prefix_advance(
        text, byte_count, font,
        formula_mixed_text ? CALCULATOR_UI_TEXT_FONT_MIXED :
                             CALCULATOR_UI_TEXT_FONT_AUTO,
        false);
}

static bool locate_formula_cursor(const calculator_ui_layout_node_t *node,
                                  uint16_t cursor, int16_t x, int16_t y,
                                  const calculator_ui_font_provider_t *font,
                                  formula_cursor_t *position)
{
    const calculator_formula_node_t *meta;
    const calculator_formula_node_t *first_meta;
    const calculator_formula_node_t *second_meta;
    const calculator_formula_node_t *third_meta;
    layout_size_t size;
    layout_size_t first;
    layout_size_t second;
    int16_t child_x;
    if (node == NULL || position == NULL) return false;
    meta = calculator_formula_node(node);
    if (cursor < meta->source_start || cursor > meta->source_end) return false;
    size = measure_layout(node, font);
    switch (node->type) {
    case CALCULATOR_UI_LAYOUT_TEXT: {
        uint16_t source_length = (uint16_t)(meta->source_end - meta->source_start);
        uint16_t text_length = (uint16_t)strlen(node->text);
        uint16_t offset = cursor <= meta->source_start ? 0u :
                          cursor >= meta->source_end ? text_length :
                          (source_length == text_length ?
                           (uint16_t)(cursor - meta->source_start) : 0u);
        position->x = (int16_t)(x + text_prefix_width(node->text, offset, font));
        position->y = y;
        position->height = size.height;
        return true;
    }
    case CALCULATOR_UI_LAYOUT_ROW:
        first = measure_layout(node->first, font);
        second = measure_layout(node->second, font);
        first_meta = calculator_formula_node(node->first);
        second_meta = calculator_formula_node(node->second);
        if (cursor <= first_meta->source_end &&
            locate_formula_cursor(node->first, cursor, x,
                (int16_t)(y + (size.height - first.height) / 2u), font, position)) return true;
        if (cursor >= second_meta->source_start &&
            locate_formula_cursor(node->second, cursor,
                (int16_t)(x + first.width + 1u),
                (int16_t)(y + (size.height - second.height) / 2u), font, position)) return true;
        /* draw_layout inserts one pixel between row children.  Keep the
           insertion cursor on the same physical column as the next child,
           with a character-height caret instead of the full row height. */
        position->x = (int16_t)(x + first.width + 1u);
        position->height = size.height > 12u ? 12u : size.height;
        position->y = (int16_t)(y + (size.height - position->height) / 2u);
        return true;
    case CALCULATOR_UI_LAYOUT_FRACTION:
        first = measure_layout(node->first, font);
        second = measure_layout(node->second, font);
        first_meta = calculator_formula_node(node->first);
        second_meta = calculator_formula_node(node->second);
        if (cursor == meta->source_start) {
            position->x = x;
            position->y = y;
            position->height = size.height;
            return true;
        }
        if (cursor == meta->source_end) {
            position->x = (int16_t)(x + size.width);
            position->y = y;
            position->height = size.height;
            return true;
        }
        child_x = (int16_t)(x + (size.width - first.width) / 2u);
        if (cursor <= first_meta->source_end &&
            locate_formula_cursor(node->first, cursor, child_x, y, font, position)) return true;
        child_x = (int16_t)(x + (size.width - second.width) / 2u);
        if (cursor >= second_meta->source_start &&
            locate_formula_cursor(node->second, cursor, child_x,
                (int16_t)(y + first.height + 3u), font, position)) return true;
        position->x = child_x;
        position->y = (int16_t)(y + first.height + 3u);
        position->height = second.height;
        return true;
    case CALCULATOR_UI_LAYOUT_POWER: {
        uint8_t base_offset;
        first = measure_layout(node->first, font);
        second = measure_layout(node->second, font);
        first_meta = calculator_formula_node(node->first);
        second_meta = calculator_formula_node(node->second);
        base_offset = (uint8_t)(script_exponent_layout(node->second) ?
                                3u : (second.height + 1u) / 2u);
        if (calculator_ui_layout_is_empty_slot(node->second) &&
            cursor >= second_meta->source_start &&
            cursor <= second_meta->source_end) {
            /* Empty exponent slot: caret inside the small raised box. */
            position->x = (int16_t)(x + first.width + 1u);
            position->y = y;
            position->height = 7u;
            position->placeholder_box = true;
            return true;
        }
        if (cursor <= first_meta->source_end &&
            locate_formula_cursor(node->first, cursor, x, (int16_t)(y + base_offset),
                                  font, position)) return true;
        if (cursor >= second_meta->source_start &&
            locate_formula_cursor(node->second, cursor,
                (int16_t)(x + first.width + 1u), y, font, position)) return true;
        /* Past the exponent the caret sits after the whole power, so typing
           continues the enclosing expression instead of the exponent. */
        position->x = (int16_t)(x + size.width);
        position->height = size.height < 11u ? size.height : 11u;
        position->y = (int16_t)(y + (size.height > position->height ?
                                     (size.height - position->height) / 2u : 0u));
        return true;
    }
    case CALCULATOR_UI_LAYOUT_INTEGRAL:
        first = measure_layout(node->first, font);
        second = measure_layout(node->second, font);
        {
            layout_size_t third = measure_layout(node->third, font);
            uint16_t limit_width = maximum_width(second.width, third.width);
            first_meta = calculator_formula_node(node->first);
            second_meta = calculator_formula_node(node->second);
            third_meta = calculator_formula_node(node->third);
            if (cursor == meta->source_start) {
                position->x = x;
                position->y = (int16_t)(y + (size.height - 12u) / 2u);
                position->height = 12u;
                return true;
            }
            if (cursor == meta->source_end) {
                position->x = (int16_t)(x + size.width);
                position->y = (int16_t)(y + (size.height - 12u) / 2u);
                position->height = 12u;
                return true;
            }
            if (cursor < first_meta->source_start) {
                /* Cursors over the "int(" name and opening parenthesis stay
                   on the integral sign instead of drifting into the graphic
                   symbol's letters or the integrand slot. */
                position->x = x;
                position->y = (int16_t)(y + (size.height - 12u) / 2u);
                position->height = 12u;
                return true;
            }
            child_x = (int16_t)(x + 7u + limit_width - third.width);
            if (node->third != NULL && cursor >= third_meta->source_start &&
                cursor <= third_meta->source_end &&
                locate_formula_cursor(node->third, cursor, child_x, y, font, position)) {
                return true;
            }
            child_x = (int16_t)(x + 7u + limit_width - second.width);
            if (node->second != NULL && cursor >= second_meta->source_start &&
                cursor <= second_meta->source_end &&
                locate_formula_cursor(node->second, cursor, child_x, y + 19, font, position)) {
                return true;
            }
            child_x = (int16_t)(x + limit_width + 13u);
            if (node->first != NULL && cursor >= first_meta->source_start &&
                cursor <= first_meta->source_end &&
                locate_formula_cursor(node->first, cursor, child_x,
                    (int16_t)(y + (size.height - first.height) / 2u), font, position)) {
                return true;
            }
            position->x = child_x;
            position->y = (int16_t)(y + (size.height - 12u) / 2u);
            position->height = 12u;
            return true;
        }
    case CALCULATOR_UI_LAYOUT_ROOT:
        first = measure_layout(node->first, font);
        first_meta = calculator_formula_node(node->first);
        child_x = node->second == NULL ? x : (int16_t)(x + 4);
        if (node->second != NULL) {
            second_meta = calculator_formula_node(node->second);
            if (cursor >= second_meta->source_start && cursor <= second_meta->source_end &&
                locate_formula_cursor(node->second, cursor, x, y, font, position)) return true;
        }
        if (cursor >= first_meta->source_start && cursor <= first_meta->source_end &&
            locate_formula_cursor(node->first, cursor, child_x + 6,
                                  (int16_t)(y + 3), font, position)) return true;
        if (cursor == meta->source_end) {
            /* Past the closing ')': the caret sits after the whole radical,
               and typing continues outside it.  Its height spans the root. */
            position->x = (int16_t)(x + size.width);
            position->y = y;
            position->height = size.height < 11u ? 11u : size.height;
            return true;
        }
        /* On the closing ')': still inside the radical, right after its
           content, with the caret as tall as that content. */
        position->x = (int16_t)(child_x + 6 + first.width);
        position->y = (int16_t)(y + 3);
        position->height = first.height < 11u ? 11u : first.height;
        return true;
    case CALCULATOR_UI_LAYOUT_PARENTHESES:
        first = measure_layout(node->first, font);
        first_meta = calculator_formula_node(node->first);
        if (cursor >= first_meta->source_start && cursor <= first_meta->source_end &&
            locate_formula_cursor(node->first, cursor, x + 4, y + 1,
                                  font, position)) return true;
        if (cursor <= meta->source_start + 1u) {
            position->x = (int16_t)(x + 4);
        } else if (cursor >= meta->source_end) {
            /* A closed pair owns the trailing ')' byte.  At source_end the
               insertion point is after that glyph, not on top of it. */
            position->x = (int16_t)(x + first.width + 8u);
        } else {
            position->x = (int16_t)(x + first.width + 4u);
        }
        position->y = (int16_t)(y + 1);
        position->height = first.height;
        return true;
    case CALCULATOR_UI_LAYOUT_OPEN_PARENTHESIS:
        first = measure_layout(node->first, font);
        first_meta = calculator_formula_node(node->first);
        if (cursor >= first_meta->source_start && cursor <= first_meta->source_end &&
            locate_formula_cursor(node->first, cursor, x + 4, y + 1,
                                  font, position)) return true;
        position->x = (int16_t)(x + first.width + 4u);
        position->y = (int16_t)(y + 1);
        position->height = first.height;
        return true;
    case CALCULATOR_UI_LAYOUT_GROUP:
        first = measure_layout(node->first, font);
        first_meta = calculator_formula_node(node->first);
        if (cursor >= first_meta->source_start && cursor <= first_meta->source_end &&
            locate_formula_cursor(node->first, cursor, x, y, font, position)) return true;
        position->x = cursor <= meta->source_start ? x : (int16_t)(x + first.width);
        position->y = y;
        position->height = first.height;
        return true;
    case CALCULATOR_UI_LAYOUT_PLACEHOLDER:
        position->x = x;
        position->y = y;
        position->height = 11u;
        position->placeholder_box = true;
        return true;
    default:
        position->x = (int16_t)(x + size.width);
        position->y = y;
        position->height = size.height;
        return true;
    }
}

static bool render_formula_expression(d991_lcd_t *lcd, const calculator_ui_t *ui,
                                      const calculator_ui_font_provider_t *font)
{
    const calculator_ui_layout_node_t *root;
    layout_size_t size;
    formula_cursor_t cursor = {0, 0, 0, false};
    int16_t x = 4;
    int16_t y = 1;

    /* In the base-n app the [DEC]-style indicator owns the top line, so the
       input line (and its caret) runs below it starting at the left edge. */
    if (ui->app == CALCULATOR_UI_APP_BASE_N) {
        x = 0;
        y = 15;
    }

    /* Keep an empty editor visibly anchored at the first input column. */
    if (ui->expression[0] == '\0') {
        formula_mixed_text = false;
        if (ui->cursor_visible) {
            /* Graphics rows 1..12 display 2..13, the same band as the large
               glyph cells (and the base-n [DEC] indicator). */
            d991_lcd_draw_line(lcd, x, (int16_t)(y + 1), x,
                               (int16_t)(y + 12), true);
        }
        return true;
    }

    /* Calculate-screen numbers use the large ASCII font; only superscript
       exponents and slot boxes use the small graphics. */
    formula_mixed_text = true;
    if (!calculator_formula_parse(&formula_workspace, ui->expression)) {
        formula_mixed_text = false;
        return false;
    }
    root = calculator_formula_root(&formula_workspace);
    size = measure_layout(root, font);
    if (locate_formula_cursor(root, ui->cursor, 0, y, font, &cursor) && cursor.x > 184) {
        x = (int16_t)(184 - cursor.x);
    }
    draw_layout(lcd, root, x, (int16_t)(y + size.height - 1u), font);
    if (ui->cursor_visible &&
        locate_formula_cursor(root, ui->cursor, x, y, font, &cursor)) {
        if (cursor.placeholder_box) {
            /* Empty slot: the 1px frame stays; the blinking caret is a 2px
               bar exactly as tall as the box, inside it. */
            uint8_t box_height = cursor.height == 0u ? 11u : cursor.height;
            d991_lcd_fill_rect(lcd, (int16_t)(cursor.x + 1), cursor.y,
                               2u, box_height, true);
        } else {
            /* The text caret keeps the slot-box height so every caret on the
               line blinks with the same y extent. */
            uint8_t caret_height = cursor.height < 11u ? 11u : cursor.height;
            int16_t bottom = (int16_t)(cursor.y + caret_height - 1u);
            if (bottom >= (int16_t)D991_LCD_GRAPHICS_HEIGHT) {
                bottom = (int16_t)D991_LCD_GRAPHICS_HEIGHT - 1;
            }
            if (cursor.x >= 0 && cursor.x + 1 < (int16_t)D991_LCD_WIDTH &&
                cursor.y >= 0 && cursor.y <= bottom) {
                /* Two-pixel thick caret. */
                d991_lcd_draw_line(lcd, cursor.x, cursor.y, cursor.x, bottom, true);
                d991_lcd_draw_line(lcd, (int16_t)(cursor.x + 1), cursor.y,
                                   (int16_t)(cursor.x + 1), bottom, true);
            }
        }
    }
    formula_mixed_text = false;
    return true;
}

/* S<=>D fraction results arrive as plain "p/q"; wrap them in formula groups
   so the renderer stacks them, while typed division stays a division sign. */
static bool line_is_plain_fraction(const char *line)
{
    size_t index = 0u;
    size_t slash;
    bool digits_before = false;
    bool digits_after = false;
    if (line == NULL || line[0] == '\0') return false;
    if (line[index] == '-') ++index;
    while (line[index] >= '0' && line[index] <= '9') { ++index; digits_before = true; }
    if (line[index] != '/') return false;
    slash = index++;
    while (line[index] >= '0' && line[index] <= '9') { ++index; digits_after = true; }
    (void)slash;
    return digits_before && digits_after && line[index] == '\0';
}

static bool render_formula_result_line(d991_lcd_t *lcd, const char *line,
                                       int16_t top, uint8_t region_height,
                                       const calculator_ui_font_provider_t *font)
{
    const calculator_ui_layout_node_t *root;
    layout_size_t size;
    int16_t x;
    int16_t y;
    char wrapped[CALCULATOR_UI_RESULT_CAPACITY];
    size_t index;
    bool overflow = false;
    if (line_is_plain_fraction(line)) {
        size_t used = 0u;
        wrapped[used++] = CALCULATOR_FORMULA_GROUP_OPEN;
        for (index = 0u; line[index] != '\0' && !overflow; ++index) {
            if (line[index] == '/') {
                wrapped[used++] = CALCULATOR_FORMULA_GROUP_CLOSE;
                wrapped[used++] = '/';
                wrapped[used++] = CALCULATOR_FORMULA_GROUP_OPEN;
            } else if (used + 1u < sizeof(wrapped)) {
                wrapped[used++] = line[index];
            } else {
                overflow = true;
            }
        }
        if (!overflow && used + 2u < sizeof(wrapped)) {
            wrapped[used++] = CALCULATOR_FORMULA_GROUP_CLOSE;
            wrapped[used] = '\0';
            line = wrapped;
        }
    }
    formula_mixed_text = true;
    if (!calculator_formula_parse(&formula_workspace, line)) {
        formula_mixed_text = false;
        return false;
    }
    root = calculator_formula_root(&formula_workspace);
    size = measure_layout(root, font);
    x = size.width >= 190u ? 1 : (int16_t)(190u - size.width);
    y = size.height >= region_height ? top :
        (int16_t)(top + (region_height - size.height) / 2u);
    draw_layout(lcd, root, x, (int16_t)(y + size.height - 1u), font);
    formula_mixed_text = false;
    return true;
}

static bool render_formula_result(d991_lcd_t *lcd, const char *result,
                                  const calculator_ui_font_provider_t *font)
{
    const char *separator = strchr(result, '\n');
    char first[CALCULATOR_UI_RESULT_CAPACITY];
    if (separator == NULL) {
        return render_formula_result_line(lcd, result, 34, 29u, font);
    }
    if ((size_t)(separator - result) >= sizeof(first)) return false;
    memcpy(first, result, (size_t)(separator - result));
    first[separator - result] = '\0';
    return render_formula_result_line(lcd, first, 34, 14u, font) &&
           render_formula_result_line(lcd, separator + 1, 49, 14u, font);
}

typedef struct {
    const char *title;
    const char *line_one;
    const char *line_two;
    const char *formula;
} tutorial_topic_t;

static const char *const tutorial_categories[5] = {
    "基础输入", "分数与公式", "矩阵操作", "方程与扩展", "快捷键"
};

static const tutorial_topic_t tutorial_topics[5][3] = {
    {
        {"基本输入", "数字输入，运算符组成算式", "按=计算，AC清除", ""},
        {"光标编辑", "←/→移动光标", "DEL删除光标左侧字符", ""},
        {"Ans接续", "结果后按运算符继续计算", "按数字或函数开始新算式", "Ans+1"}
    },
    {
        {"分数模板", "按分数键建立上下输入框", "↑↓切换，右键退出分数", "8/3"},
        {"幂与根式", "SHIFT键插入幂或根式", "上下键进入对应输入框", "x^2"},
        {"括号", "括号只显示实际输入的一侧", "右键可移出当前结构", "(a+b)c"}
    },
    {
        {"定义矩阵", "OPTN→1，选择MatA-D", "输入行列后逐格按=确认", ""},
        {"调用变量", "OPTN→2，数字键选择矩阵", "再输入运算符组成表达式", "MatA+MatB"},
        {"结果查看", "=查看结果，方向键移动", "MatAns只读，避免误写源矩阵", "Det(MatA)"}
    },
    {
        {"方程", "MENU→方程，输入参数", "按=求解并查看结果", "a*x+b=0"},
        {"扩展程序", "MENU中选择B/C等扩展", "ALPHA+字母可直接进入", ""},
        {"长按输入", "扩展收到按下和释放事件", "用事件时间戳判断长按", ""}
    },
    {
        {"菜单", "MENU打开，数字键直接选择", "ALPHA+MENU打开本教程", ""},
        {"设置", "SHIFT+MENU打开设置", "方向键浏览，=切换选项", ""},
        {"系统控制", "SHIFT+AC关机，SHIFT+9复位", "扩展运行时仍由系统优先处理", ""}
    }
};

static void render_tutorial(d991_lcd_t *lcd, const calculator_ui_t *ui,
                            const calculator_ui_font_provider_t *font)
{
    char label[32];
    formula_mixed_text = true;
    if (ui->tutorial_level == 0u) {
        uint8_t index;
        draw_utf8(lcd, 2, 12, "使用教程  选择分类", font, true, false);
        for (index = 0u; index < 5u; ++index) {
            int16_t y = (int16_t)(13u + index * 9u);
            bool selected = index == ui->tutorial_category;
            if (selected) d991_lcd_fill_rect(lcd, 0, y - 1, 190u, 9u, true);
            (void)snprintf(label, sizeof(label), "%u: %s", (unsigned)(index + 1u),
                           tutorial_categories[index]);
            /* The 9 px row pitch only fits the compact glyphs; the large
               mixed digits would overlap the next row. */
            formula_mixed_text = false;
            draw_utf8(lcd, 3, (int16_t)(y + 11), label, font, !selected, false);
            formula_mixed_text = true;
        }
        draw_utf8(lcd, 2, 62, "1-5进入  方向浏览  AC退出", font, true, false);
        formula_mixed_text = false;
        return;
    }
    if (ui->tutorial_level == 1u) {
        uint8_t index;
        draw_utf8(lcd, 2, 12, tutorial_categories[ui->tutorial_category],
                  font, true, false);
        draw_utf8(lcd, 116, 12, "选条目", font, true, false);
        for (index = 0u; index < 3u; ++index) {
            int16_t y = (int16_t)(14u + index * 11u);
            bool selected = index == ui->tutorial_topic;
            if (selected) d991_lcd_fill_rect(lcd, 0, y - 1, 190u, 11u, true);
            (void)snprintf(label, sizeof(label), "%u: %s", (unsigned)(index + 1u),
                           tutorial_topics[ui->tutorial_category][index].title);
            draw_utf8(lcd, 3, (int16_t)(y + 11), label, font, !selected, false);
        }
        draw_utf8(lcd, 2, 62, "数字查看  ←返回  AC退出", font, true, false);
        formula_mixed_text = false;
        return;
    }
    {
        const tutorial_topic_t *topic =
            &tutorial_topics[ui->tutorial_category][ui->tutorial_topic];
        draw_utf8(lcd, 2, 12, topic->title, font, true, false);
        (void)snprintf(label, sizeof(label), "%u/%u", (unsigned)(ui->tutorial_page + 1u), 2u);
        formula_mixed_text = false;
        draw_utf8(lcd, (int16_t)(189 - font_text_width(label, font)), 12, label,
                  font, true, false);
        formula_mixed_text = true;
        if (ui->tutorial_page == 0u) {
            draw_utf8(lcd, 3, 26, topic->line_one, font, true, false);
            draw_utf8(lcd, 3, 39, topic->line_two, font, true, false);
            if (topic->formula[0] != '\0' &&
                !render_formula_result_line(lcd, topic->formula, 40, 16u, font)) {
                draw_utf8(lcd, 3, 52, topic->formula, font, true, false);
            }
        } else {
            draw_utf8(lcd, 3, 26, "操作提示", font, true, false);
            draw_utf8(lcd, 3, 39, "←返回条目  →/=/↓下一页", font, true, false);
            draw_utf8(lcd, 3, 52, "按AC退出教程", font, true, false);
        }
        draw_utf8(lcd, 2, 62, "←返回  →或=翻页  AC退出", font, true, false);
    }
    formula_mixed_text = false;
}

void calculator_ui_render_with_font(d991_lcd_t *lcd, const calculator_ui_t *ui,
                                    const calculator_ui_font_provider_t *font)
{
    if (lcd == NULL || ui == NULL) {
        return;
    }
    d991_lcd_clear_buffer(lcd, false);
    if (!ui->display_enabled) {
        return;
    }
    set_status_icons(lcd, ui);
    if (ui->screen == CALCULATOR_UI_SCREEN_MENU) {
        render_menu(lcd, ui, font);
    } else if (ui->screen == CALCULATOR_UI_SCREEN_SETUP) {
        render_setup(lcd, ui, font);
    } else if (ui->screen == CALCULATOR_UI_SCREEN_SETUP_DETAIL) {
        render_setup_detail(lcd, ui, font);
    } else if (ui->screen == CALCULATOR_UI_SCREEN_STORAGE) {
        render_storage(lcd, ui, font);
    } else if (ui->screen == CALCULATOR_UI_SCREEN_STORAGE_PROGRAMS) {
        render_storage_programs(lcd, ui, font);
    } else if (ui->screen == CALCULATOR_UI_SCREEN_MATRIX_TARGET) {
        render_matrix_target(lcd, ui, font);
    } else if (ui->screen == CALCULATOR_UI_SCREEN_MATRIX_DIMENSIONS) {
        render_matrix_dimensions(lcd, ui, font);
    } else if (ui->screen == CALCULATOR_UI_SCREEN_MATRIX_EDITOR) {
        render_matrix_editor(lcd, ui, font);
    } else if (ui->screen == CALCULATOR_UI_SCREEN_MATRIX_VIEWER) {
        render_matrix_viewer(lcd, ui, font);
    } else if (ui->screen == CALCULATOR_UI_SCREEN_ADVANCED) {
        render_advanced(lcd, ui, font);
    } else if (ui->screen == CALCULATOR_UI_SCREEN_TUTORIAL) {
        render_tutorial(lcd, ui, font);
    } else if (ui->screen == CALCULATOR_UI_SCREEN_VIDEO_FILES) {
        render_video_files(lcd, ui, font);
    } else {
        render_calculate(lcd, ui, font);
    }
}

void calculator_ui_render(d991_lcd_t *lcd, const calculator_ui_t *ui)
{
    calculator_ui_render_with_font(lcd, ui, calculator_ui_builtin_zh_font());
}

void calculator_ui_render_natural(d991_lcd_t *lcd, const calculator_ui_t *ui,
                                  const calculator_ui_layout_node_t *expression,
                                  const calculator_ui_layout_node_t *result,
                                  const calculator_ui_layout_node_t *decimal_result)
{
    calculator_ui_render_natural_with_font(lcd, ui, expression, result,
                                           decimal_result,
                                           calculator_ui_builtin_zh_font());
}

void calculator_ui_render_natural_with_font(
    d991_lcd_t *lcd, const calculator_ui_t *ui,
    const calculator_ui_layout_node_t *expression,
    const calculator_ui_layout_node_t *result,
    const calculator_ui_layout_node_t *decimal_result,
    const calculator_ui_font_provider_t *font)
{
    layout_size_t expression_size;
    layout_size_t result_size;
    layout_size_t decimal_size;
    int16_t expression_y;
    if (lcd == NULL || ui == NULL) {
        return;
    }
    d991_lcd_clear_buffer(lcd, false);
    if (!ui->display_enabled) {
        return;
    }
    set_status_icons(lcd, ui);
    formula_mixed_text = layout_contains_non_ascii(expression);
    expression_size = measure_layout(expression, font);
    formula_mixed_text = layout_contains_non_ascii(result);
    result_size = measure_layout(result, font);
    formula_mixed_text = layout_contains_non_ascii(decimal_result);
    decimal_size = measure_layout(decimal_result, font);
    formula_mixed_text = layout_contains_non_ascii(expression);
    expression_y = expression_size.height >= 38u ? 9 :
                   (int16_t)(9u + (38u - expression_size.height) / 2u);
    draw_layout(lcd, expression, 4,
                (int16_t)(expression_y + expression_size.height - 1u), font);
    formula_mixed_text = layout_contains_non_ascii(result);
    if (result_size.width < 188u) {
        draw_layout(lcd, result, (int16_t)(188u - result_size.width),
                    (int16_t)(12u + (31u - result_size.height) / 2u +
                              result_size.height - 1u),
                    font);
    }
    formula_mixed_text = layout_contains_non_ascii(decimal_result);
    if (decimal_size.width < 188u) {
        draw_layout(lcd, decimal_result, (int16_t)(188u - decimal_size.width),
                    (int16_t)(49u + decimal_size.height - 1u),
                    font);
    }
    formula_mixed_text = false;
}

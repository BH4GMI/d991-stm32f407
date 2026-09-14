#include "calculator_ui.h"

#include "calculator_formula.h"

static void open_menu(calculator_ui_t *ui);
static void menu_keep_visible(calculator_ui_t *ui);

#include <stdio.h>
#include <string.h>

static const char *const app_names[CALCULATOR_UI_BUILTIN_APP_COUNT] = {
    "计算", "复数", "基数", "矩阵",
    "向量", "统计", "表格", "方程/函数",
    "不等式", "比例"
};

static void copy_expression(char *destination, const char *source);

static size_t bounded_length(const char *text, size_t capacity)
{
    size_t length = 0u;
    if (text == NULL) {
        return 0u;
    }
    while (length < capacity && text[length] != '\0') {
        ++length;
    }
    return length;
}

static void copy_text(char *destination, size_t capacity, const char *source)
{
    size_t length;
    if (destination == NULL || capacity == 0u) {
        return;
    }
    length = bounded_length(source, capacity - 1u);
    if (length != 0u) {
        memcpy(destination, source, length);
    }
    destination[length] = '\0';
}

static void set_action(calculator_ui_t *ui, calculator_ui_action_t action)
{
    ui->pending_action = action;
}

static void clear_result(calculator_ui_t *ui)
{
    ui->result[0] = '\0';
    ui->message[0] = '\0';
    ui->result_valid = false;
    ui->error = false;
    ui->error_cursor_valid = false;
}

static void leave_history_navigation(calculator_ui_t *ui)
{
    ui->history_position = 0u;
    ui->history_draft_valid = false;
}

static bool continues_previous_result(const char *text)
{
    if (text == NULL) return false;
    return strcmp(text, "+") == 0 || strcmp(text, "-") == 0 ||
           strcmp(text, "*") == 0 || strcmp(text, "/") == 0 ||
           text[0] == '^' || strcmp(text, "!") == 0 ||
           strcmp(text, "%") == 0 || strcmp(text, "nPr") == 0 ||
           strcmp(text, "nCr") == 0;
}

static void prepare_text_entry(calculator_ui_t *ui, const char *text)
{
    if (ui->result_valid) {
        if (continues_previous_result(text)) {
            copy_expression(ui->expression, "Ans");
            ui->cursor = 3u;
        } else {
            ui->expression[0] = '\0';
            ui->cursor = 0u;
        }
    }
    leave_history_navigation(ui);
}

static void matrix_copy_current_input(calculator_ui_t *ui)
{
    size_t index;
    if (ui == NULL || ui->matrix_row >= ui->matrix_snapshot_rows ||
        ui->matrix_column >= ui->matrix_snapshot_columns) {
        if (ui != NULL) copy_text(ui->matrix_cell_input,
                                  sizeof(ui->matrix_cell_input), "0");
        return;
    }
    index = (size_t)ui->matrix_row * ui->matrix_snapshot_columns +
            ui->matrix_column;
    copy_text(ui->matrix_cell_input, sizeof(ui->matrix_cell_input),
              ui->matrix_snapshot[index]);
    if (ui->matrix_cell_input[0] == '\0') {
        copy_text(ui->matrix_cell_input, sizeof(ui->matrix_cell_input), "0");
    }
}

static bool advanced_app(uint32_t app)
{
    return app == CALCULATOR_UI_APP_VECTOR ||
           app == CALCULATOR_UI_APP_STATISTICS ||
           app == CALCULATOR_UI_APP_SPREADSHEET ||
           app == CALCULATOR_UI_APP_TABLE ||
           app == CALCULATOR_UI_APP_EQUATION ||
           app == CALCULATOR_UI_APP_INEQUALITY ||
           app == CALCULATOR_UI_APP_RATIO;
}

static bool advanced_has_operation(uint32_t app)
{
    return app == CALCULATOR_UI_APP_VECTOR ||
           app == CALCULATOR_UI_APP_STATISTICS ||
           app == CALCULATOR_UI_APP_INEQUALITY ||
           app == CALCULATOR_UI_APP_RATIO;
}

static void advanced_copy_field(calculator_ui_t *ui, uint8_t index,
                                const char *text)
{
    if (index < CALCULATOR_UI_ADVANCED_FIELD_COUNT) {
        copy_text(ui->advanced_fields[index],
                  sizeof(ui->advanced_fields[index]), text);
    }
}

static void advanced_reset(calculator_ui_t *ui)
{
    uint8_t index;
    ui->screen = CALCULATOR_UI_SCREEN_ADVANCED;
    ui->advanced_field = 0u;
    ui->advanced_operation = 0u;
    ui->advanced_scroll = 0u;
    ui->advanced_result[0] = '\0';
    ui->advanced_result_valid = false;
    for (index = 0u; index < CALCULATOR_UI_ADVANCED_FIELD_COUNT; ++index) {
        ui->advanced_fields[index][0] = '\0';
    }
    if (ui->app == CALCULATOR_UI_APP_VECTOR) {
        ui->advanced_field_count = 3u;
        advanced_copy_field(ui, 0u, "1,0");
        advanced_copy_field(ui, 1u, "0,1");
    } else if (ui->app == CALCULATOR_UI_APP_STATISTICS) {
        ui->advanced_field_count = 2u;
        advanced_copy_field(ui, 0u, "1,2,3");
    } else if (ui->app == CALCULATOR_UI_APP_SPREADSHEET ||
               ui->app == CALCULATOR_UI_APP_TABLE) {
        ui->advanced_field_count = 5u;
        advanced_copy_field(ui, 0u, "x^2");
        advanced_copy_field(ui, 2u, "-2");
        advanced_copy_field(ui, 3u, "2");
        advanced_copy_field(ui, 4u, "1");
    } else if (ui->app == CALCULATOR_UI_APP_EQUATION) {
        /* an+bn linear system: field 0 is the unknown count, fields 1-4 are
           the per-equation coefficient rows a,b,c (a*x + b*y = c). */
        ui->advanced_field_count = 5u;
        advanced_copy_field(ui, 0u, "2");
        advanced_copy_field(ui, 1u, "2,1,5");
        advanced_copy_field(ui, 2u, "1,-1,1");
    } else if (ui->app == CALCULATOR_UI_APP_INEQUALITY) {
        ui->advanced_field_count = 2u;
        advanced_copy_field(ui, 0u, "1,-3,2");
    } else if (ui->app == CALCULATOR_UI_APP_RATIO) {
        ui->advanced_field_count = 5u;
        advanced_copy_field(ui, 0u, "1");
        advanced_copy_field(ui, 1u, "2");
        advanced_copy_field(ui, 2u, "3");
        advanced_copy_field(ui, 3u, "4");
    } else {
        ui->advanced_field_count = 0u;
    }
}

static void matrix_update_viewport(calculator_ui_t *ui)
{
    uint8_t visible_rows = ui->matrix_rows > 3u ? 3u : ui->matrix_rows;
    uint8_t visible_columns = ui->matrix_columns > 8u ? 10u :
                              ui->matrix_columns > 5u ? 6u : 4u;
    if (ui->matrix_row < ui->matrix_view_row_start) {
        ui->matrix_view_row_start = ui->matrix_row;
    } else if (visible_rows != 0u &&
               ui->matrix_row >= ui->matrix_view_row_start + visible_rows) {
        ui->matrix_view_row_start = (uint8_t)(ui->matrix_row - visible_rows + 1u);
    }
    if (ui->matrix_column < ui->matrix_view_column_start) {
        ui->matrix_view_column_start = ui->matrix_column;
    } else if (visible_columns != 0u &&
               ui->matrix_column >= ui->matrix_view_column_start + visible_columns) {
        ui->matrix_view_column_start =
            (uint8_t)(ui->matrix_column - visible_columns + 1u);
    }
}

static bool matrix_append_input(calculator_ui_t *ui, char value)
{
    size_t length;
    if (ui == NULL) return false;
    length = strlen(ui->matrix_cell_input);
    if (length + 1u >= sizeof(ui->matrix_cell_input)) return false;
    if ((value >= '0' && value <= '9') &&
        strcmp(ui->matrix_cell_input, "0") == 0) {
        ui->matrix_cell_input[0] = value;
        ui->matrix_cell_input[1] = '\0';
        return true;
    }
    ui->matrix_cell_input[length] = value;
    ui->matrix_cell_input[length + 1u] = '\0';
    return true;
}

static void matrix_delete_input(calculator_ui_t *ui)
{
    size_t length;
    if (ui == NULL) return;
    length = strlen(ui->matrix_cell_input);
    if (length > 1u) ui->matrix_cell_input[length - 1u] = '\0';
    else copy_text(ui->matrix_cell_input, sizeof(ui->matrix_cell_input), "0");
}

static bool matrix_key_character(uint8_t row, uint8_t column, char *value)
{
    static const char digits[4][3] = {
        {'7', '8', '9'}, {'4', '5', '6'}, {'1', '2', '3'}, {'0', 0, 0}
    };
    if (value == NULL) return false;
    if (row == 8u && column == 1u) {
        *value = '.';
        return true;
    }
    if (row == 8u && column == 2u) {
        *value = 'E';
        return true;
    }
    if (row >= 5u && row <= 8u && column <= 2u) {
        *value = digits[row - 5u][column];
        return *value != 0;
    }
    if (row == 3u && column == 0u) {
        *value = '-';
        return true;
    }
    return false;
}

static void copy_expression(char *destination, const char *source)
{
    size_t length = bounded_length(source, CALCULATOR_UI_EXPRESSION_CAPACITY - 1u);
    if (length != 0u) memcpy(destination, source, length);
    destination[length] = '\0';
}

typedef struct {
    uint16_t open;
    uint16_t numerator_start;
    uint16_t numerator_end;
    uint16_t denominator_start;
    uint16_t denominator_end;
    uint16_t end;
} formula_fraction_span_t;

typedef struct {
    uint16_t first_start;
    uint16_t first_end;
    uint16_t second_start;
    uint16_t second_end;
    uint16_t third_start;
    uint16_t third_end;
    uint16_t end;
} formula_integral_span_t;

static bool matching_group_close(const char *expression, uint16_t length,
                                 uint16_t open, uint16_t *close)
{
    uint16_t position;
    uint16_t depth = 0u;
    if (expression == NULL || close == NULL || open >= length ||
        expression[open] != CALCULATOR_FORMULA_GROUP_OPEN) return false;
    for (position = open; position < length; ++position) {
        if (expression[position] == CALCULATOR_FORMULA_GROUP_OPEN) {
            ++depth;
        } else if (expression[position] == CALCULATOR_FORMULA_GROUP_CLOSE) {
            if (--depth == 0u) {
                *close = position;
                return true;
            }
        }
    }
    return false;
}

static bool fraction_span(const char *expression, uint16_t length,
                          uint16_t open, formula_fraction_span_t *span)
{
    uint16_t numerator_close;
    uint16_t denominator_open;
    uint16_t denominator_close;
    if (span == NULL ||
        !matching_group_close(expression, length, open, &numerator_close) ||
        numerator_close + 2u >= length ||
        expression[numerator_close + 1u] != '/' ||
        expression[numerator_close + 2u] != CALCULATOR_FORMULA_GROUP_OPEN) {
        return false;
    }
    denominator_open = (uint16_t)(numerator_close + 2u);
    if (!matching_group_close(expression, length, denominator_open,
                              &denominator_close)) return false;
    span->open = open;
    span->numerator_start = (uint16_t)(open + 1u);
    span->numerator_end = numerator_close;
    span->denominator_start = (uint16_t)(denominator_open + 1u);
    span->denominator_end = denominator_close;
    span->end = (uint16_t)(denominator_close + 1u);
    return true;
}

static bool integral_span(const char *expression, uint16_t length,
                          uint16_t start, formula_integral_span_t *span)
{
    uint16_t first_open;
    uint16_t first_close;
    uint16_t second_open;
    uint16_t second_close;
    uint16_t third_open;
    uint16_t third_close;
    if (expression == NULL || span == NULL || start + 4u >= length ||
        strncmp(expression + start, "int(", 4u) != 0 ||
        expression[start + 4u] != CALCULATOR_FORMULA_GROUP_OPEN) return false;
    first_open = (uint16_t)(start + 4u);
    if (!matching_group_close(expression, length, first_open, &first_close) ||
        first_close + 2u >= length || expression[first_close + 1u] != ',' ||
        expression[first_close + 2u] != CALCULATOR_FORMULA_GROUP_OPEN) return false;
    second_open = (uint16_t)(first_close + 2u);
    if (!matching_group_close(expression, length, second_open, &second_close) ||
        second_close + 2u >= length || expression[second_close + 1u] != ',' ||
        expression[second_close + 2u] != CALCULATOR_FORMULA_GROUP_OPEN) return false;
    third_open = (uint16_t)(second_close + 2u);
    if (!matching_group_close(expression, length, third_open, &third_close) ||
        third_close + 1u >= length || expression[third_close + 1u] != ')') return false;
    span->first_start = (uint16_t)(first_open + 1u);
    span->first_end = first_close;
    span->second_start = (uint16_t)(second_open + 1u);
    span->second_end = second_close;
    span->third_start = (uint16_t)(third_open + 1u);
    span->third_end = third_close;
    span->end = (uint16_t)(third_close + 2u);
    return true;
}

static bool select_fraction_transition(const calculator_ui_t *ui, bool right,
                                       uint16_t *target)
{
    formula_fraction_span_t span;
    uint16_t length = (uint16_t)strlen(ui->expression);
    uint16_t best_width = UINT16_MAX;
    uint16_t open;
    bool found = false;
    for (open = 0u; open < length; ++open) {
        uint16_t candidate;
        uint16_t width;
        if (!fraction_span(ui->expression, length, open, &span)) continue;
        if (right && ui->cursor == span.numerator_end) {
            candidate = span.denominator_start;
        } else if (right && ui->cursor == span.denominator_end) {
            candidate = span.end;
        } else if (!right && ui->cursor == span.end) {
            candidate = span.denominator_end;
        } else if (!right && ui->cursor == span.denominator_start) {
            candidate = span.numerator_end;
        } else {
            continue;
        }
        width = (uint16_t)(span.end - span.open);
        if (!found || width < best_width) {
            *target = candidate;
            best_width = width;
            found = true;
        }
    }
    return found;
}

static bool select_integral_transition(const calculator_ui_t *ui, bool right,
                                       uint16_t *target)
{
    formula_integral_span_t span;
    uint16_t length = (uint16_t)strlen(ui->expression);
    uint16_t start;
    for (start = 0u; start < length; ++start) {
        if (!integral_span(ui->expression, length, start, &span)) continue;
        if (right && ui->cursor == span.first_end) {
            *target = span.second_start;
            return true;
        }
        if (right && ui->cursor == span.second_end) {
            *target = span.third_start;
            return true;
        }
        if (right && ui->cursor == span.third_end) {
            *target = span.end;
            return true;
        }
        if (!right && ui->cursor == span.end) {
            *target = span.third_end;
            return true;
        }
        if (!right && ui->cursor == span.third_start) {
            *target = span.second_end;
            return true;
        }
        if (!right && ui->cursor == span.second_start) {
            *target = span.first_end;
            return true;
        }
    }
    return false;
}

static bool select_fraction_vertical(const calculator_ui_t *ui, bool down,
                                     uint16_t *target)
{
    formula_fraction_span_t span;
    uint16_t length = (uint16_t)strlen(ui->expression);
    uint16_t best_width = UINT16_MAX;
    uint16_t open;
    bool found = false;
    for (open = 0u; open < length; ++open) {
        uint16_t source_start;
        uint16_t source_end;
        uint16_t destination_start;
        uint16_t destination_end;
        uint16_t offset;
        uint16_t width;
        bool in_source;
        if (!fraction_span(ui->expression, length, open, &span)) continue;
        source_start = down ? span.numerator_start : span.denominator_start;
        source_end = down ? span.numerator_end : span.denominator_end;
        destination_start = down ? span.denominator_start : span.numerator_start;
        destination_end = down ? span.denominator_end : span.numerator_end;
        /* Anything inside the fraction (including the fraction-level
           positions before the opening marker and after the closing one)
           belongs to this switch, so up/down never falls through to the
           history navigation while a fraction is on screen. */
        if (down) {
            in_source = ui->cursor >= span.open &&
                        ui->cursor <= span.numerator_end;
        } else {
            in_source = ui->cursor > span.numerator_end &&
                        ui->cursor <= span.end;
        }
        if (!in_source) {
            /* Wrong band for this direction: keep the caret in the band it
               is in (clamped) instead of moving or loading history. */
            if (down && ui->cursor > span.numerator_end &&
                ui->cursor <= span.end) {
                source_start = span.denominator_start;
                source_end = span.denominator_end;
                destination_start = source_start;
                destination_end = source_end;
            } else if (!down && ui->cursor >= span.open &&
                       ui->cursor <= span.numerator_end) {
                source_start = span.open;
                source_end = span.numerator_end;
                destination_start = span.numerator_start;
                destination_end = span.numerator_end;
            } else {
                continue;
            }
        }
        offset = ui->cursor > source_start ?
                 (uint16_t)(ui->cursor - source_start) : 0u;
        if (offset > destination_end - destination_start) {
            offset = (uint16_t)(destination_end - destination_start);
        }
        width = (uint16_t)(span.end - span.open);
        if (!found || width < best_width) {
            *target = (uint16_t)(destination_start + offset);
            best_width = width;
            found = true;
        }
    }
    return found;
}

static bool select_group_transition(const calculator_ui_t *ui, bool right,
                                    uint16_t *target)
{
    uint16_t length = (uint16_t)strlen(ui->expression);
    uint16_t best_width = UINT16_MAX;
    uint16_t open;
    bool found = false;
    for (open = 0u; open < length; ++open) {
        uint16_t close;
        uint16_t width;
        if (!matching_group_close(ui->expression, length, open, &close)) continue;
        if ((right && ui->cursor != close) ||
            (!right && ui->cursor != close + 1u)) continue;
        width = (uint16_t)(close - open);
        if (!found || width < best_width) {
            *target = right ? (uint16_t)(close + 1u) : close;
            best_width = width;
            found = true;
        }
    }
    return found;
}

static void move_cursor_horizontal(calculator_ui_t *ui, bool right)
{
    uint16_t target;
    uint16_t length = (uint16_t)strlen(ui->expression);
    if (ui->result_valid) clear_result(ui);
    leave_history_navigation(ui);
    if (select_fraction_transition(ui, right, &target) ||
        select_integral_transition(ui, right, &target) ||
        select_group_transition(ui, right, &target)) {
        ui->cursor = target;
    } else if (right && ui->cursor < length) {
        ++ui->cursor;
    } else if (!right && ui->cursor > 0u) {
        --ui->cursor;
    }
}

static void move_cursor_vertical(calculator_ui_t *ui, bool down)
{
    uint16_t target;
    if (select_fraction_vertical(ui, down, &target)) {
        ui->cursor = target;
    } else if (!down && ui->history_count != 0u) {
        if (ui->history_position == 0u) {
            copy_expression(ui->history_draft, ui->expression);
            ui->history_draft_valid = true;
        }
        if (ui->history_position < ui->history_count) {
            ++ui->history_position;
        }
        copy_expression(ui->expression, ui->history[ui->history_position - 1u]);
        ui->cursor = (uint16_t)strlen(ui->expression);
        clear_result(ui);
    } else if (down && ui->history_position != 0u) {
        --ui->history_position;
        if (ui->history_position == 0u) {
            if (ui->history_draft_valid) {
                copy_expression(ui->expression, ui->history_draft);
            } else {
                ui->expression[0] = '\0';
            }
        } else {
            copy_expression(ui->expression, ui->history[ui->history_position - 1u]);
        }
        ui->cursor = (uint16_t)strlen(ui->expression);
        clear_result(ui);
    }
}

static bool insert_text(calculator_ui_t *ui, const char *text)
{
    size_t length;
    size_t insert_length = bounded_length(text, CALCULATOR_UI_EXPRESSION_CAPACITY);
    prepare_text_entry(ui, text);
    length = strlen(ui->expression);
    if (ui->cursor > length) ui->cursor = (uint16_t)length;
    /* Empty structural groups are drawn as placeholder boxes. If a restored
       cursor sits on the opening marker, enter the box before inserting. */
    if (ui->cursor < length &&
        ui->expression[ui->cursor] == CALCULATOR_FORMULA_GROUP_OPEN &&
        ui->cursor + 1u < length &&
        ui->expression[ui->cursor + 1u] == CALCULATOR_FORMULA_GROUP_CLOSE) {
        ++ui->cursor;
    }
    /* An operator typed at the tail of a power exponent slot continues the
       enclosing expression: step past the slot's closing marker first, so
       9 ^ 9 - 9 can be typed without moving the caret by hand. */
    if (insert_length == 1u &&
        (text[0] == '+' || text[0] == '-' || text[0] == '*' ||
         text[0] == '/' || text[0] == ')') &&
        ui->cursor < length &&
        ui->expression[ui->cursor] == CALCULATOR_FORMULA_GROUP_CLOSE) {
        uint16_t scan = ui->cursor;
        int depth = 1;
        while (scan > 0u && depth > 0) {
            char value = ui->expression[--scan];
            if (value == CALCULATOR_FORMULA_GROUP_CLOSE) ++depth;
            else if (value == CALCULATOR_FORMULA_GROUP_OPEN) --depth;
        }
        if (depth == 0u && scan > 0u && ui->expression[scan - 1u] == '^') {
            ++ui->cursor;
        }
    }
    if (insert_length == 0u || length + insert_length >= CALCULATOR_UI_EXPRESSION_CAPACITY) {
        copy_text(ui->message, sizeof(ui->message), "输入已满");
        ui->error = true;
        return false;
    }
    memmove(&ui->expression[ui->cursor + insert_length],
            &ui->expression[ui->cursor], length - ui->cursor + 1u);
    memcpy(&ui->expression[ui->cursor], text, insert_length);
    ui->cursor = (uint16_t)(ui->cursor + insert_length);
    clear_result(ui);
    return true;
}

static bool insert_template(calculator_ui_t *ui, const char *text,
                            uint16_t cursor_offset)
{
    uint16_t start;
    prepare_text_entry(ui, text);
    if (ui->result_valid) clear_result(ui);
    start = ui->cursor;
    if (!insert_text(ui, text)) return false;
    ui->cursor = (uint16_t)(start + cursor_offset);
    return true;
}

static bool matching_open_backward(const char *expression, uint16_t end,
                                   char open_character, char close_character,
                                   uint16_t *open)
{
    uint16_t depth = 0u;
    uint16_t position = end;
    if (expression == NULL || open == NULL || end == 0u ||
        expression[end - 1u] != close_character) return false;
    while (position > 0u) {
        char current = expression[--position];
        if (current == close_character) {
            ++depth;
        } else if (current == open_character) {
            if (--depth == 0u) {
                *open = position;
                return true;
            }
        }
    }
    return false;
}

static bool operand_start_before(const char *expression, uint16_t end,
                                 uint16_t *start)
{
    uint16_t position;
    char previous;
    if (expression == NULL || start == NULL || end == 0u) return false;
    position = end;
    previous = expression[position - 1u];
    if (previous == CALCULATOR_FORMULA_GROUP_CLOSE) {
        uint16_t open;
        if (!matching_open_backward(expression, position,
                                    CALCULATOR_FORMULA_GROUP_OPEN,
                                    CALCULATOR_FORMULA_GROUP_CLOSE, &open)) {
            return false;
        }
        position = open;
        if (position > 1u && expression[position - 1u] == '/' &&
            expression[position - 2u] == CALCULATOR_FORMULA_GROUP_CLOSE) {
            uint16_t numerator_open;
            if (matching_open_backward(expression, (uint16_t)(position - 1u),
                                       CALCULATOR_FORMULA_GROUP_OPEN,
                                       CALCULATOR_FORMULA_GROUP_CLOSE,
                                       &numerator_open)) {
                position = numerator_open;
            }
        } else if (position > 0u && expression[position - 1u] == '^') {
            uint16_t base_start;
            if (operand_start_before(expression, (uint16_t)(position - 1u),
                                     &base_start)) position = base_start;
        }
    } else if (previous == ')') {
        uint16_t open;
        if (!matching_open_backward(expression, position, '(', ')', &open)) return false;
        position = open;
        while (position > 0u &&
               ((expression[position - 1u] >= 'A' && expression[position - 1u] <= 'Z') ||
                (expression[position - 1u] >= 'a' && expression[position - 1u] <= 'z') ||
                expression[position - 1u] == '_')) {
            --position;
        }
    } else if (previous == '!' || previous == '%') {
        if (!operand_start_before(expression, (uint16_t)(position - 1u),
                                  &position)) return false;
    } else {
        while (position > 0u) {
            char current = expression[position - 1u];
            if ((current >= '0' && current <= '9') ||
                (current >= 'A' && current <= 'Z') ||
                (current >= 'a' && current <= 'z') || current == '.' ||
                current == '_') {
                --position;
            } else {
                break;
            }
        }
        if (position == end) return false;
        if (position > 0u && expression[position - 1u] == '^') {
            uint16_t base_start;
            if (operand_start_before(expression, (uint16_t)(position - 1u),
                                     &base_start)) position = base_start;
        }
    }
    if (position > 0u && expression[position - 1u] == '-' &&
        (position == 1u || strchr("+-*/^(,=", expression[position - 2u]) != NULL ||
         expression[position - 2u] == CALCULATOR_FORMULA_GROUP_OPEN)) {
        --position;
    }
    *start = position;
    return true;
}

static bool insert_fraction(calculator_ui_t *ui)
{
    uint16_t operand_start;
    uint16_t operand_length;
    size_t length;
    char updated[CALCULATOR_UI_EXPRESSION_CAPACITY];
    size_t output = 0u;
    formula_fraction_span_t span;
    uint16_t expression_length;
    uint16_t open;

    prepare_text_entry(ui, CALCULATOR_FORMULA_FRACTION_TEMPLATE);
    if (ui->result_valid) clear_result(ui);

    /* A fraction key pressed at the end of an existing numerator is the
       calculator's separator/advance action.  Do not wrap that numerator in
       a second fraction; this is what makes `8;` inside `框/框` become
       `8/框` while still allowing nested fractions in the denominator. */
    expression_length = (uint16_t)strlen(ui->expression);
    for (open = 0u; open < expression_length; ++open) {
        if (!fraction_span(ui->expression, expression_length, open, &span) ||
            ui->cursor != span.numerator_end ||
            span.numerator_start == span.numerator_end ||
            span.denominator_start != span.denominator_end) {
            continue;
        }
        ui->cursor = span.denominator_start;
        clear_result(ui);
        return true;
    }
    if (!operand_start_before(ui->expression, ui->cursor, &operand_start)) {
        return insert_template(ui, CALCULATOR_FORMULA_FRACTION_TEMPLATE, 1u);
    }
    length = strlen(ui->expression);
    if (length + 4u >= sizeof(ui->expression)) {
        copy_text(ui->message, sizeof(ui->message), "输入已满");
        ui->error = true;
        return false;
    }
    operand_length = (uint16_t)(ui->cursor - operand_start);
    memcpy(updated + output, ui->expression, operand_start);
    output += operand_start;
    updated[output++] = CALCULATOR_FORMULA_GROUP_OPEN;
    memcpy(updated + output, ui->expression + operand_start, operand_length);
    output += operand_length;
    updated[output++] = CALCULATOR_FORMULA_GROUP_CLOSE;
    updated[output++] = '/';
    updated[output++] = CALCULATOR_FORMULA_GROUP_OPEN;
    updated[output++] = CALCULATOR_FORMULA_GROUP_CLOSE;
    memcpy(updated + output, ui->expression + ui->cursor,
           length - ui->cursor + 1u);
    memcpy(ui->expression, updated, length + 5u);
    ui->cursor = (uint16_t)(operand_start + operand_length + 4u);
    clear_result(ui);
    return true;
}

static bool remove_empty_fraction(calculator_ui_t *ui)
{
    formula_fraction_span_t span;
    formula_fraction_span_t selected;
    uint16_t length = (uint16_t)strlen(ui->expression);
    uint16_t best_width = UINT16_MAX;
    uint16_t open;
    bool found = false;
    for (open = 0u; open < length; ++open) {
        uint16_t width;
        if (!fraction_span(ui->expression, length, open, &span) ||
            span.numerator_start != span.numerator_end ||
            span.denominator_start != span.denominator_end ||
            (ui->cursor != span.numerator_start &&
             ui->cursor != span.denominator_start && ui->cursor != span.end)) {
            continue;
        }
        width = (uint16_t)(span.end - span.open);
        if (!found || width < best_width) {
            selected = span;
            best_width = width;
            found = true;
        }
    }
    if (!found) return false;
    memmove(&ui->expression[selected.open], &ui->expression[selected.end],
            (size_t)(length - selected.end) + 1u);
    ui->cursor = selected.open;
    clear_result(ui);
    return true;
}

static bool remove_empty_integral(calculator_ui_t *ui)
{
    /* DEL on any position of a completely empty integral template removes
       the whole structure, like the FX-991. */
    static const char empty_template[] = "int(\x1e\x1f,\x1e\x1f,\x1e\x1f)";
    size_t length = strlen(ui->expression);
    size_t span = sizeof(empty_template) - 1u;
    size_t position;
    for (position = 0u; position + span <= length; ++position) {
        if (memcmp(&ui->expression[position], empty_template, span) == 0 &&
            ui->cursor >= position && ui->cursor <= position + span) {
            memmove(&ui->expression[position], &ui->expression[position + span],
                    length - position - span + 1u);
            ui->cursor = (uint16_t)position;
            clear_result(ui);
            return true;
        }
    }
    return false;
}

static bool remove_empty_root(calculator_ui_t *ui)
{
    /* The root keys insert a closed "sqrt()" / "cbrt()" so the right arrow
       can leave the radical; DEL on the still-empty structure removes it
       whole. */
    static const char *const empty_roots[] = {"sqrt()", "cbrt()"};
    size_t length = strlen(ui->expression);
    size_t root_index;
    for (root_index = 0u;
         root_index < sizeof(empty_roots) / sizeof(empty_roots[0]);
         ++root_index) {
        size_t span = strlen(empty_roots[root_index]);
        size_t position;
        for (position = 0u; position + span <= length; ++position) {
            if (memcmp(&ui->expression[position], empty_roots[root_index], span) == 0 &&
                ui->cursor > position && ui->cursor <= position + span) {
                memmove(&ui->expression[position],
                        &ui->expression[position + span],
                        length - position - span + 1u);
                ui->cursor = (uint16_t)position;
                clear_result(ui);
                return true;
            }
        }
    }
    return false;
}

static bool remove_empty_power(calculator_ui_t *ui)
{
    /* DEL on a still-empty power template removes it whole: the full
       "base^exponent" pair of boxes, or just the empty exponent box when a
       base operand is already present. */
    static const char full_template[] = "\x1e\x1f^\x1e\x1f";
    static const char exponent_template[] = "^\x1e\x1f";
    size_t length = strlen(ui->expression);
    size_t full_span = sizeof(full_template) - 1u;
    size_t exponent_span = sizeof(exponent_template) - 1u;
    size_t position;
    for (position = 0u; position + full_span <= length; ++position) {
        if (memcmp(&ui->expression[position], full_template, full_span) == 0 &&
            ui->cursor >= position && ui->cursor <= position + full_span) {
            memmove(&ui->expression[position],
                    &ui->expression[position + full_span],
                    length - position - full_span + 1u);
            ui->cursor = (uint16_t)position;
            clear_result(ui);
            return true;
        }
    }
    for (position = 0u; position + exponent_span <= length; ++position) {
        if (memcmp(&ui->expression[position], exponent_template, exponent_span) == 0 &&
            ui->cursor > position && ui->cursor <= position + exponent_span) {
            memmove(&ui->expression[position],
                    &ui->expression[position + exponent_span],
                    length - position - exponent_span + 1u);
            ui->cursor = (uint16_t)position;
            clear_result(ui);
            return true;
        }
    }
    return false;
}

static bool insert_power(calculator_ui_t *ui)
{
    uint16_t operand_start;
    /* Like the FX-991 power key: with a preceding operand it raises that
       operand (9^small-box); on an empty position it opens the full
       base/exponent template with the caret in the base box. */
    if (operand_start_before(ui->expression, ui->cursor, &operand_start)) {
        return insert_template(ui, CALCULATOR_FORMULA_POWER_TEMPLATE, 2u);
    }
    return insert_template(ui,
                           "\x1e\x1f" CALCULATOR_FORMULA_POWER_TEMPLATE, 1u);
}

static void delete_left(calculator_ui_t *ui)
{
    size_t length = strlen(ui->expression);
    size_t delete_count = 1u;
    static const char *const tokens[] = {
        "RanInt(", "d/dx(", "asin(", "acos(", "atan(", "sqrt(", "cbrt(",
        "root(", "Abs(", "Pol(", "Rec(", "Rnd(", "int(", "sum(", "sin(",
        "cos(", "tan(", "log(", "ln(", "10^(", "exp(", "^(-1)", "nPr", "nCr",
        "xnor", "and", "xor", "Not(", "Neg(", "Ans", "Ran#", "pi", "^2", "^3",
        "GCD(", "LCM(", "Intg(", "Int(", "Frac(", "mix(", "dms(", "fact("
    };
    size_t token_index;
    uint16_t target;
    if (ui->result_valid) clear_result(ui);
    leave_history_navigation(ui);
    if (remove_empty_fraction(ui)) return;
    if (remove_empty_integral(ui)) return;
    if (remove_empty_root(ui)) return;
    if (remove_empty_power(ui)) return;
    if (select_fraction_transition(ui, false, &target) ||
        select_group_transition(ui, false, &target)) ui->cursor = target;
    if (ui->cursor == 0u ||
        ui->expression[ui->cursor - 1u] == CALCULATOR_FORMULA_GROUP_OPEN ||
        ui->expression[ui->cursor - 1u] == CALCULATOR_FORMULA_GROUP_CLOSE) return;
    for (token_index = 0u; token_index < sizeof(tokens) / sizeof(tokens[0]); ++token_index) {
        size_t token_length = strlen(tokens[token_index]);
        if (ui->cursor >= token_length &&
            memcmp(&ui->expression[ui->cursor - token_length], tokens[token_index],
                   token_length) == 0) {
            delete_count = token_length;
            break;
        }
    }
    memmove(&ui->expression[ui->cursor - delete_count], &ui->expression[ui->cursor],
            length - ui->cursor + 1u);
    ui->cursor = (uint16_t)(ui->cursor - delete_count);
    clear_result(ui);
}

static void consume_modifiers(calculator_ui_t *ui)
{
    ui->shift = false;
    ui->alpha = false;
}

static const char *alpha_for_key(uint8_t row, uint8_t column)
{
    static const char *const alpha_rows[9][6] = {
        {NULL, NULL, NULL, NULL, NULL, NULL},
        {NULL, "=", NULL, NULL, ":", NULL},
        {"R", NULL, "DEC", "HEX", "BIN", "OCT"},
        {"A", "B", "C", "D", "E", "F"},
        {NULL, "i", ",", "X", "y", "M"},
        {NULL, NULL, NULL, "UNDO", NULL, NULL},
        {NULL, NULL, NULL, NULL, NULL, NULL},
        {NULL, NULL, NULL, NULL, NULL, NULL},
        {NULL, "RanInt(", "e", NULL, NULL, NULL}
    };
    if (row >= 9u || column >= 6u) {
        return NULL;
    }
    return alpha_rows[row][column];
}

static const char *primary_for_key(uint8_t row, uint8_t column)
{
    static const char *const primary[9][6] = {
        {NULL, NULL, NULL, NULL, NULL, NULL},
        {NULL, NULL, NULL, NULL, "int(", "x"},
        {"a/b", "sqrt(", "^2", "^", "log(", "ln("},
        {"-", "dms(", "^(-1)", "sin(", "cos(", "tan("},
        {"STO", "ENG", "(", ")", "S-D", "M+"},
        {"7", "8", "9", NULL, NULL, NULL},
        {"4", "5", "6", "*", "/", NULL},
        {"1", "2", "3", "+", "-", NULL},
        {"0", ".", "E", "Ans", NULL, NULL}
    };
    if (row >= 9u || column >= 6u) {
        return NULL;
    }
    return primary[row][column];
}

static const char *shift_for_key(uint8_t row, uint8_t column)
{
    static const char *const shifted[9][6] = {
        {NULL, NULL, NULL, NULL, NULL, NULL},
        {NULL, NULL, NULL, NULL, "d/dx(", "sum("},
        {"mix(", "cbrt(", "^3", "root(", "10^(", "exp("},
        {"log(", "fact(", "!", "asin(", "acos(", "atan("},
        {"RCL", "<-", "Abs(", ",", "a-b", "M-"},
        {"CONST", "CONV", "RESET", "INS", NULL, NULL},
        {NULL, NULL, NULL, "nPr", "nCr", NULL},
        {NULL, NULL, NULL, "Pol(", "Rec(", NULL},
        {"Rnd(", "Ran#", "pi", "%", NULL, NULL}
    };
    if (row >= 9u || column >= 6u) {
        return NULL;
    }
    return shifted[row][column];
}

static void select_app(calculator_ui_t *ui)
{
    ui->app = ui->menu_index;
    ui->screen = CALCULATOR_UI_SCREEN_CALCULATE;
    if (advanced_app(ui->app)) advanced_reset(ui);
    clear_result(ui);
    set_action(ui, CALCULATOR_UI_ACTION_APP_CHANGED);
}

static bool advanced_key_character(const calculator_ui_t *ui, uint8_t row,
                                   uint8_t column, char *value)
{
    const char *mapped;
    if (value == NULL) return false;
    if (matrix_key_character(row, column, value)) return true;
    if (ui->alpha && row == 4u && column == 2u) {
        *value = ',';
        return true;
    }
    if (ui->shift && row == 4u && column == 3u) {
        *value = ',';
        return true;
    }
    if (!ui->alpha && !ui->shift) {
        if (row == 6u && column == 3u) *value = '*';
        else if (row == 6u && column == 4u) *value = '/';
        else if (row == 7u && column == 3u) *value = '+';
        else if (row == 7u && column == 4u) *value = '-';
        else if (row == 4u && column == 2u) *value = '(';
        else if (row == 4u && column == 3u) *value = ')';
        else return false;
        return true;
    }
    mapped = ui->alpha ? alpha_for_key(row, column) :
             (ui->shift ? shift_for_key(row, column) : NULL);
    if (mapped != NULL && mapped[1] == '\0' &&
        (mapped[0] == ',' || mapped[0] == ':' || mapped[0] == ';')) {
        *value = mapped[0];
        return true;
    }
    return false;
}

static void advanced_delete(calculator_ui_t *ui)
{
    char *field = ui->advanced_fields[ui->advanced_field];
    size_t length = strlen(field);
    if (length != 0u) field[length - 1u] = '\0';
}

static void advanced_append(calculator_ui_t *ui, char value)
{
    char *field = ui->advanced_fields[ui->advanced_field];
    size_t length;
    if (advanced_has_operation(ui->app) &&
        ui->advanced_field + 1u == ui->advanced_field_count) return;
    length = strlen(field);
    if (length + 1u >= CALCULATOR_UI_ADVANCED_FIELD_CAPACITY) return;
    if (value >= '0' && value <= '9' && strcmp(field, "0") == 0) {
        field[0] = value;
        field[1] = '\0';
        return;
    }
    field[length] = value;
    field[length + 1u] = '\0';
}

static void advanced_move_field(calculator_ui_t *ui, int8_t direction)
{
    int16_t target = (int16_t)ui->advanced_field + direction;
    if (target < 0 || target >= ui->advanced_field_count) return;
    ui->advanced_field = (uint8_t)target;
    if (ui->advanced_field < ui->advanced_scroll) {
        ui->advanced_scroll = ui->advanced_field;
    } else if (ui->advanced_field >= ui->advanced_scroll + 4u) {
        ui->advanced_scroll = (uint8_t)(ui->advanced_field - 3u);
    }
}

static uint8_t advanced_operation_count(uint32_t app)
{
    if (app == CALCULATOR_UI_APP_VECTOR) return 7u;
    if (app == CALCULATOR_UI_APP_STATISTICS) return 3u;
    if (app == CALCULATOR_UI_APP_INEQUALITY) return 4u;
    if (app == CALCULATOR_UI_APP_RATIO) return 2u;
    return 1u;
}

static void advanced_change_operation(calculator_ui_t *ui, int8_t direction)
{
    uint8_t count = advanced_operation_count(ui->app);
    uint8_t operation = ui->advanced_operation;
    if (count == 0u) return;
    if (direction > 0) operation = (uint8_t)((operation + 1u) % count);
    else operation = (uint8_t)((operation + count - 1u) % count);
    ui->advanced_operation = operation;
}

static void handle_advanced_key(calculator_ui_t *ui, uint8_t row,
                                uint8_t column)
{
    char value;
    bool operation_field = advanced_has_operation(ui->app) &&
                           ui->advanced_field + 1u == ui->advanced_field_count;
    if (row == 0u && column == 0u) {
        ui->shift = !ui->shift;
        ui->alpha = false;
        return;
    }
    if (row == 0u && column == 1u) {
        ui->alpha = !ui->alpha;
        ui->shift = false;
        return;
    }
    if (row == 0u && column == 4u) {
        if (ui->shift) {
            ui->screen = CALCULATOR_UI_SCREEN_SETUP;
        } else {
            open_menu(ui);
        }
        ui->shift = false;
        return;
    }
    if (row == 5u && column == 4u) {
        if (ui->shift) {
            ui->display_enabled = false;
            set_action(ui, CALCULATOR_UI_ACTION_POWER_OFF);
        } else {
            ui->advanced_fields[ui->advanced_field][0] = '\0';
            ui->advanced_result[0] = '\0';
            ui->advanced_result_valid = false;
        }
        ui->shift = false;
        ui->alpha = false;
        return;
    }
    if (row == 5u && column == 3u) {
        if (!operation_field) advanced_delete(ui);
        return;
    }
    if (row == 0u && column == 3u) {
        if (operation_field) advanced_change_operation(ui, 1);
        else advanced_move_field(ui, -1);
        return;
    }
    if (row == 0u && column == 2u) {
        if (operation_field) advanced_change_operation(ui, -1);
        else advanced_move_field(ui, -1);
        return;
    }
    if (row == 1u && column == 2u) {
        advanced_move_field(ui, 1);
        return;
    }
    if (row == 1u && column == 3u) {
        if (operation_field) advanced_change_operation(ui, 1);
        else advanced_move_field(ui, 1);
        return;
    }
    if (row == 8u && column == 4u) {
        set_action(ui, CALCULATOR_UI_ACTION_ADVANCED_EVALUATE);
        return;
    }
    if (!operation_field && advanced_key_character(ui, row, column, &value)) {
        advanced_append(ui, value);
    }
    ui->shift = false;
    ui->alpha = false;
}

static void move_menu_vertical(calculator_ui_t *ui, bool down)
{
    uint32_t row_start = (ui->menu_index / 4u) * 4u;
    uint32_t column = ui->menu_index % 4u;
    uint32_t target_row;
    uint32_t target_count;

    if (down) {
        target_row = row_start + 4u;
        if (target_row >= ui->app_count) return;
    } else {
        if (row_start == 0u) return;
        target_row = row_start - 4u;
    }
    target_count = ui->app_count - target_row;
    if (target_count > 4u) target_count = 4u;
    if (column >= target_count) column = target_count - 1u;
    ui->menu_index = target_row + column;
    menu_keep_visible(ui);
}

static void open_menu(calculator_ui_t *ui)
{
    /* MENU pressed outside the menu remembers where to return; inside the
       menu the return target stays untouched. */
    if (ui->screen != CALCULATOR_UI_SCREEN_MENU) {
        ui->menu_return_screen = ui->screen;
    }
    menu_keep_visible(ui);
    ui->screen = CALCULATOR_UI_SCREEN_MENU;
}

/* Keep the launcher window (rows 0-1 at page 0, then sliding one row) until
   the cursor steps outside the displayed entries; only then move the page. */
static void menu_keep_visible(calculator_ui_t *ui)
{
    uint32_t first = ui->menu_page * 4u;
    if (ui->app_count > 8u && first + 8u > ui->app_count) {
        first = ((ui->app_count - 1u) / 4u - 1u) * 4u;
    }
    if (ui->menu_index < first) {
        first = (ui->menu_index / 4u) * 4u;
    } else if (ui->menu_index >= first + 8u) {
        first = (ui->menu_index / 4u) * 4u - 4u;
    } else {
        return;
    }
    ui->menu_page = first / 4u;
}

static void handle_menu_key(calculator_ui_t *ui, uint8_t row, uint8_t column)
{
    /* MENU has its own modifier handling because it is dispatched before the
       calculate-screen key path.  A is the tenth built-in item; B, C, ...
       select extension entries in registration order. */
    if (row == 0u && column == 1u) {
        ui->alpha = !ui->alpha;
        ui->shift = false;
        return;
    }
    if (row == 0u && column == 4u) {
        /* Pressing MENU inside the menu closes it back to the calculate
           screen; SHIFT+MENU still opens setup from there. */
        ui->screen = ui->shift ? CALCULATOR_UI_SCREEN_SETUP :
                                 ui->menu_return_screen;
        ui->shift = false;
        ui->alpha = false;
        return;
    }
    if (ui->alpha && row == 3u && column <= 5u) {
        uint32_t item;
        if (column == 0u) {
            item = CALCULATOR_UI_BUILTIN_APP_COUNT - 1u;
        } else {
            item = CALCULATOR_UI_BUILTIN_APP_COUNT +
                   (uint32_t)(column - 1u);
        }
        if (item < ui->app_count) {
            ui->menu_index = item;
            ui->alpha = false;
            select_app(ui);
        }
        return;
    }
    if (row == 0u && column == 2u && ui->menu_index > 0u) {
        --ui->menu_index;
        menu_keep_visible(ui);
    } else if (row == 1u && column == 3u &&
               ui->menu_index + 1u < ui->app_count) {
        ++ui->menu_index;
        menu_keep_visible(ui);
    } else if (row == 0u && column == 3u) {
        move_menu_vertical(ui, false);
    } else if (row == 1u && column == 2u) {
        move_menu_vertical(ui, true);
    } else if ((row == 8u && column == 4u) || (row == 1u && column == 1u)) {
        select_app(ui);
    } else if (row == 7u && column <= 2u) {
        ui->menu_index = column;
        select_app(ui);
    } else if (row == 6u && column <= 2u) {
        ui->menu_index = column + 3u;
        select_app(ui);
    } else if (row == 5u && column <= 2u) {
        ui->menu_index = column + 6u;
        select_app(ui);
    } else if (row == 8u && column == 0u) {
        ui->menu_index = 9u;
        select_app(ui);
    } else if (row == 5u && column == 4u) {
        ui->screen = CALCULATOR_UI_SCREEN_CALCULATE;
    }
}

static bool parse_frequency(const char *text, uint8_t *mhz)
{
    uint32_t value = 0u;
    size_t index;
    if (text == NULL || mhz == NULL || text[0] == '\0') return false;
    for (index = 0u; text[index] != '\0'; ++index) {
        if (text[index] < '0' || text[index] > '9') return false;
        value = value * 10u + (uint32_t)(text[index] - '0');
        if (value > 168u) return false;
    }
    if (value < 16u || (value != 16u && value < 48u)) return false;
    *mhz = (uint8_t)value;
    return true;
}

static void format_small_uint(uint8_t value, char *text, size_t capacity)
{
    char reverse[4];
    size_t count = 0u;
    size_t index = 0u;
    if (text == NULL || capacity == 0u) return;
    do {
        reverse[count++] = (char)('0' + value % 10u);
        value = (uint8_t)(value / 10u);
    } while (value != 0u);
    while (count != 0u && index + 1u < capacity) {
        text[index++] = reverse[--count];
    }
    text[index] = '\0';
}

static uint8_t *frequency_value(calculator_ui_t *ui)
{
    if (ui == NULL) return NULL;
    return ui->frequency_field == 0u ? &ui->idle_frequency_mhz :
                                       &ui->compute_frequency_mhz;
}

static uint8_t frequency_current_value(const calculator_ui_t *ui)
{
    if (ui == NULL) return 0u;
    return ui->frequency_field == 0u ? ui->idle_frequency_mhz :
                                       ui->compute_frequency_mhz;
}

static void frequency_sync_legacy_alias(calculator_ui_t *ui)
{
    if (ui != NULL) ui->frequency_mhz = ui->idle_frequency_mhz;
}

static void handle_setup_frequency_key(calculator_ui_t *ui, uint8_t row,
                                       uint8_t column)
{
    char value;
    if (row == 8u && column == 4u) {
        uint8_t mhz;
        if (parse_frequency(ui->frequency_input, &mhz)) {
            uint8_t *value = frequency_value(ui);
            if (value == NULL) return;
            *value = mhz;
            frequency_sync_legacy_alias(ui);
            ui->frequency_editing = false;
            set_action(ui, CALCULATOR_UI_ACTION_FREQUENCY_CHANGED);
        }
        return;
    }
    if (row == 5u && column == 4u) {
        /* AC exits editing without applying. */
        ui->frequency_editing = false;
        return;
    }
    if (row == 5u && column == 3u) {
        size_t length = strlen(ui->frequency_input);
        if (length > 0u) ui->frequency_input[length - 1u] = '\0';
        return;
    }
    if (matrix_key_character(row, column, &value) &&
        value >= '0' && value <= '9') {
        size_t length = strlen(ui->frequency_input);
        if (length + 1u < sizeof(ui->frequency_input)) {
            ui->frequency_input[length] = value;
            ui->frequency_input[length + 1u] = '\0';
        }
    }
}

static void change_setup_value(calculator_ui_t *ui, int8_t direction)
{
    switch (ui->setup_index) {
    case 0u:
        ui->output = ui->output == CALCULATOR_UI_OUTPUT_MATH ?
                     CALCULATOR_UI_OUTPUT_LINEAR : CALCULATOR_UI_OUTPUT_MATH;
        break;
    case 1u:
        ui->angle = (calculator_ui_angle_t)((ui->angle + (direction > 0 ? 1u : 2u)) % 3u);
        break;
    case 2u:
        /* 0 = Norm, 1-9 = Fix 1-9, 10-18 = Sci 1-9. */
        ui->number_format = (uint8_t)((ui->number_format + (direction > 0 ? 1u : 19u)) % 19u);
        break;
    case 3u:
        ui->fraction_format ^= 1u;
        break;
    case CALCULATOR_UI_SETUP_CONTRAST_INDEX:
        if (direction > 0) {
            if (ui->contrast < 63u) ++ui->contrast;
        } else {
            if (ui->contrast > 0u) --ui->contrast;
        }
        break;
    case CALCULATOR_UI_SETUP_STORAGE_INDEX:
        ui->screen = CALCULATOR_UI_SCREEN_STORAGE;
        ui->storage_index = 0u;
        ui->storage_confirm = false;
        set_action(ui, CALCULATOR_UI_ACTION_STORAGE_REFRESH);
        return;
    case CALCULATOR_UI_SETUP_FREQUENCY_INDEX:
        /* Custom entry via = only; left/right do not change the clock. */
        return;
    case CALCULATOR_UI_SETUP_VIDEO_INDEX:
        set_action(ui, CALCULATOR_UI_ACTION_VIDEO_OPEN);
        return;
    default:
        break;
    }
    set_action(ui, CALCULATOR_UI_ACTION_SETUP_CHANGED);
}

static void enter_setup_item(calculator_ui_t *ui)
{
    if (ui->setup_index == CALCULATOR_UI_SETUP_STORAGE_INDEX) {
        ui->screen = CALCULATOR_UI_SCREEN_STORAGE;
        ui->storage_index = 0u;
        ui->storage_confirm = false;
        set_action(ui, CALCULATOR_UI_ACTION_STORAGE_REFRESH);
        return;
    }
    if (ui->setup_index == CALCULATOR_UI_SETUP_FREQUENCY_INDEX) {
        ui->frequency_field = 0u;
        format_small_uint(ui->idle_frequency_mhz, ui->frequency_input,
                          sizeof(ui->frequency_input));
        ui->frequency_editing = false;
    }
    if (ui->setup_index == CALCULATOR_UI_SETUP_VIDEO_INDEX) {
        set_action(ui, CALCULATOR_UI_ACTION_VIDEO_OPEN);
        return;
    }
    ui->screen = CALCULATOR_UI_SCREEN_SETUP_DETAIL;
}

static void frequency_step(calculator_ui_t *ui, int8_t direction)
{
    uint8_t *value = frequency_value(ui);
    uint8_t mhz;
    if (value == NULL) return;
    mhz = *value;
    if (direction > 0) {
        if (mhz < 48u) {
            mhz = 48u;
        } else if (mhz < 168u) {
            ++mhz;
        } else {
            return;
        }
    } else {
        if (mhz <= 48u) {
            mhz = 16u;
        } else {
            --mhz;
        }
    }
    if (mhz != *value) {
        *value = mhz;
        frequency_sync_legacy_alias(ui);
        set_action(ui, CALCULATOR_UI_ACTION_FREQUENCY_CHANGED);
    }
}

static void handle_setup_detail_key(calculator_ui_t *ui, uint8_t row,
                                    uint8_t column)
{
    char digit;
    if (row == 0u && column == 4u) {
        open_menu(ui);
        ui->frequency_editing = false;
        return;
    }
    if (ui->setup_index == CALCULATOR_UI_SETUP_VIDEO_INDEX &&
        row == 8u && column == 4u) {
        change_setup_value(ui, 0);
        return;
    }
    if (row == 5u && column == 4u) {
        if (ui->setup_index == CALCULATOR_UI_SETUP_FREQUENCY_INDEX &&
            ui->frequency_editing) {
            ui->frequency_editing = false;
            format_small_uint(frequency_current_value(ui), ui->frequency_input,
                              sizeof(ui->frequency_input));
            return;
        }
        ui->screen = CALCULATOR_UI_SCREEN_SETUP;
        ui->frequency_editing = false;
        return;
    }
    if (ui->setup_index == CALCULATOR_UI_SETUP_FREQUENCY_INDEX) {
        if (ui->frequency_editing) {
            handle_setup_frequency_key(ui, row, column);
            return;
        }
        /* Up/down select the scene; left/right step its value. */
        if (row == 0u && column == 3u) {
            ui->frequency_field = 0u;
            format_small_uint(frequency_current_value(ui), ui->frequency_input,
                              sizeof(ui->frequency_input));
            return;
        }
        if (row == 1u && column == 2u) {
            ui->frequency_field = 1u;
            format_small_uint(frequency_current_value(ui), ui->frequency_input,
                              sizeof(ui->frequency_input));
            return;
        }
        if (row == 0u && column == 2u) {
            frequency_step(ui, -1);
            return;
        }
        if (row == 1u && column == 3u) {
            frequency_step(ui, 1);
            return;
        }
        if (row == 8u && column == 4u) {
            format_small_uint(frequency_current_value(ui), ui->frequency_input,
                              sizeof(ui->frequency_input));
            ui->frequency_editing = true;
            return;
        }
        if (matrix_key_character(row, column, &digit) &&
            digit >= '0' && digit <= '9') {
            ui->frequency_input[0] = '\0';
            ui->frequency_editing = true;
            handle_setup_frequency_key(ui, row, column);
        }
        return;
    }
    if (row == 1u && column == 3u) {
        change_setup_value(ui, 1);
    } else if (row == 0u && column == 2u) {
        change_setup_value(ui, -1);
    } else if (row == 8u && column == 4u) {
        ui->screen = CALCULATOR_UI_SCREEN_SETUP;
    }
}

static void handle_video_files_key(calculator_ui_t *ui, uint8_t row, uint8_t column)
{
    if ((row == 0u || row == 5u) && column == 4u) { ui->screen = CALCULATOR_UI_SCREEN_SETUP; return; }
    if (row == 0u && column == 3u && ui->video_index > 0u) --ui->video_index;
    else if (row == 1u && column == 2u && ui->video_index + 1u < ui->video_count) ++ui->video_index;
    else if (row == 8u && column == 4u) set_action(ui, CALCULATOR_UI_ACTION_VIDEO_OPEN);
}

static void handle_storage_key(calculator_ui_t *ui, uint8_t row, uint8_t column)
{
    if (row == 0u && column == 3u) {
        if (ui->storage_index > 0u) --ui->storage_index;
        ui->storage_confirm = false;
    } else if (row == 1u && column == 2u) {
        if (ui->storage_index < 4u) ++ui->storage_index;
        ui->storage_confirm = false;
    } else if (row == 5u && column == 4u) {
        if (ui->storage_confirm) {
            ui->storage_confirm = false;
        } else {
            ui->screen = CALCULATOR_UI_SCREEN_SETUP;
        }
    } else if (row == 0u && column == 4u) {
        ui->screen = CALCULATOR_UI_SCREEN_SETUP;
        ui->storage_confirm = false;
    } else if (row == 8u && column == 4u) {
        if (ui->storage_index == 4u) {
            ui->screen = CALCULATOR_UI_SCREEN_SETUP;
        } else if (ui->storage_index == 1u) {
            ui->screen = CALCULATOR_UI_SCREEN_STORAGE_PROGRAMS;
            ui->storage_program_index = 0u;
            ui->storage_program_confirm = false;
            set_action(ui, CALCULATOR_UI_ACTION_STORAGE_PROGRAMS);
        } else if (!ui->storage_present) {
            copy_text(ui->storage_message, sizeof(ui->storage_message), "EEPROM未安装");
        } else if (!ui->storage_confirm) {
            ui->storage_confirm = true;
            copy_text(ui->storage_message, sizeof(ui->storage_message), "再次按=确认");
        } else {
            ui->storage_confirm = false;
            ui->storage_message[0] = '\0';
            calculator_ui_action_t action = ui->storage_index == 0u ?
                CALCULATOR_UI_ACTION_STORAGE_CLEAR_CALCULATOR :
                ui->storage_index == 2u ? CALCULATOR_UI_ACTION_STORAGE_CLEAR_EXTENSIONS :
                CALCULATOR_UI_ACTION_STORAGE_CLEAR_ALL;
            set_action(ui, action);
        }
    }
}

static void handle_storage_programs_key(calculator_ui_t *ui, uint8_t row, uint8_t column)
{
    uint8_t item_count = (uint8_t)(ui->storage_program_count + 1u);
    if (row == 0u && column == 3u) {
        if (ui->storage_program_index > 0u) --ui->storage_program_index;
        ui->storage_program_confirm = false;
    } else if (row == 1u && column == 2u) {
        if (ui->storage_program_index + 1u < item_count) ++ui->storage_program_index;
        ui->storage_program_confirm = false;
    } else if ((row == 0u || row == 5u) && column == 4u) {
        ui->screen = CALCULATOR_UI_SCREEN_STORAGE;
        ui->storage_program_confirm = false;
    } else if (row == 8u && column == 4u) {
        if (ui->storage_program_index >= ui->storage_program_count) {
            ui->screen = CALCULATOR_UI_SCREEN_STORAGE;
        } else if (!ui->storage_present) {
            copy_text(ui->storage_message, sizeof(ui->storage_message), "EEPROM未安装");
        } else if (!ui->storage_program_confirm) {
            ui->storage_program_confirm = true;
            copy_text(ui->storage_message, sizeof(ui->storage_message), "再次按=确认");
        } else {
            ui->storage_program_confirm = false;
            ui->storage_message[0] = '\0';
            set_action(ui, CALCULATOR_UI_ACTION_STORAGE_CLEAR_PROGRAM);
        }
    }
}

static void handle_setup_key(calculator_ui_t *ui, uint8_t row, uint8_t column)
{
    uint8_t items = calculator_ui_setup_item_count(ui);
    if (ui->setup_index >= items) {
        ui->setup_index = (uint8_t)(items - 1u);
    }
    if (row == 0u && column == 3u && ui->setup_index > 0u) {
        --ui->setup_index;
    } else if (row == 1u && column == 2u && ui->setup_index + 1u < items) {
        ++ui->setup_index;
    } else if (row == 8u && column == 4u) {
        enter_setup_item(ui);
    } else if (row == 5u && column == 4u) {
        ui->screen = CALCULATOR_UI_SCREEN_CALCULATE;
    } else if (row == 0u && column == 4u) {
        open_menu(ui);
    } else {
        char digit;
        if (matrix_key_character(row, column, &digit) &&
            digit >= '0' && digit <= '9') {
            uint8_t index = digit == '0' ?
                            CALCULATOR_UI_SETUP_FREQUENCY_INDEX :
                            (uint8_t)(digit - '1');
            if (index < items) {
                ui->setup_index = index;
                enter_setup_item(ui);
            }
        }
    }
    if (ui->setup_index < ui->setup_scroll) {
        ui->setup_scroll = ui->setup_index;
    } else if (ui->setup_index >= ui->setup_scroll + 4u) {
        ui->setup_scroll = (uint8_t)(ui->setup_index - 3u);
    }
}

static void handle_matrix_target_key(calculator_ui_t *ui, uint8_t row,
                                     uint8_t column)
{
    uint8_t target = 0xffu;
    if (row == 0u && column == 2u && ui->matrix_target > 0u) {
        --ui->matrix_target;
        return;
    }
    if (row == 1u && column == 3u && ui->matrix_target < 3u) {
        ++ui->matrix_target;
        return;
    }
    if (row == 0u && column == 3u && ui->matrix_target >= 2u) {
        ui->matrix_target = (uint8_t)(ui->matrix_target - 2u);
        return;
    }
    if (row == 1u && column == 2u && ui->matrix_target < 2u) {
        ui->matrix_target = (uint8_t)(ui->matrix_target + 2u);
        return;
    }
    if (row == 5u && column <= 2u) target = column;
    else if (row == 6u && column == 0u) target = 3u;
    else if (row == 8u && column == 4u) target = ui->matrix_target;
    if (target < 4u) {
        ui->matrix_target = target;
        ui->matrix_rows = 2u;
        ui->matrix_columns = 2u;
        ui->matrix_dimension_field = 0u;
        ui->screen = CALCULATOR_UI_SCREEN_MATRIX_DIMENSIONS;
        clear_result(ui);
        set_action(ui, CALCULATOR_UI_ACTION_MATRIX_TARGET_SELECTED);
    } else if ((row == 0u && column == 4u) ||
               (row == 5u && column == 4u)) {
        ui->screen = CALCULATOR_UI_SCREEN_CALCULATE;
    }
}

static void handle_matrix_dimensions_key(calculator_ui_t *ui, uint8_t row,
                                         uint8_t column)
{
    uint8_t *value = ui->matrix_dimension_field == 0u ?
                     &ui->matrix_rows : &ui->matrix_columns;
    char key_value;
    if (row == 0u && column == 2u) {
        ui->matrix_dimension_field = 0u;
    } else if (row == 1u && column == 3u) {
        ui->matrix_dimension_field = 1u;
    } else if (row == 0u && column == 3u && *value < CALCULATOR_UI_MATRIX_MAX_SIZE) {
        ++*value;
    } else if (row == 1u && column == 2u && *value > 1u) {
        --*value;
    } else if (row == 5u && column == 3u) {
        *value = 2u;
    } else if (matrix_key_character(row, column, &key_value) &&
               key_value >= '0' && key_value <= '9') {
        *value = key_value == '0' ? 10u : (uint8_t)(key_value - '0');
    } else if (row == 8u && column == 4u) {
        ui->matrix_row = 0u;
        ui->matrix_column = 0u;
        ui->matrix_view_row_start = 0u;
        ui->matrix_view_column_start = 0u;
        ui->screen = CALCULATOR_UI_SCREEN_MATRIX_EDITOR;
        copy_text(ui->matrix_cell_input, sizeof(ui->matrix_cell_input), "0");
        set_action(ui, CALCULATOR_UI_ACTION_MATRIX_DIMENSIONS_COMMIT);
    } else if (row == 5u && column == 4u) {
        ui->screen = CALCULATOR_UI_SCREEN_MATRIX_TARGET;
    } else if (row == 0u && column == 4u) {
        open_menu(ui);
    }
}

static void matrix_move_cell(calculator_ui_t *ui, int8_t row_delta,
                             int8_t column_delta)
{
    int16_t row = (int16_t)ui->matrix_row + row_delta;
    int16_t column = (int16_t)ui->matrix_column + column_delta;
    if (row < 0 || column < 0 || row >= ui->matrix_rows ||
        column >= ui->matrix_columns) return;
    ui->matrix_cell_commit_pending = true;
    ui->matrix_pending_row_delta = row_delta;
    ui->matrix_pending_column_delta = column_delta;
    set_action(ui, CALCULATOR_UI_ACTION_MATRIX_CELL_COMMIT);
}

static void matrix_view_move_cell(calculator_ui_t *ui, int8_t row_delta,
                                  int8_t column_delta)
{
    int16_t row = (int16_t)ui->matrix_row + row_delta;
    int16_t column = (int16_t)ui->matrix_column + column_delta;
    if (row < 0 || column < 0 || row >= ui->matrix_rows ||
        column >= ui->matrix_columns) return;
    ui->matrix_row = (uint8_t)row;
    ui->matrix_column = (uint8_t)column;
    matrix_update_viewport(ui);
    matrix_copy_current_input(ui);
}

static void handle_matrix_editor_key(calculator_ui_t *ui, uint8_t row,
                                     uint8_t column)
{
    char value;
    if (row == 0u && column == 2u) {
        matrix_move_cell(ui, 0, -1);
    } else if (row == 1u && column == 3u) {
        matrix_move_cell(ui, 0, 1);
    } else if (row == 0u && column == 3u) {
        matrix_move_cell(ui, -1, 0);
    } else if (row == 1u && column == 2u) {
        matrix_move_cell(ui, 1, 0);
    } else if (row == 5u && column == 3u) {
        matrix_delete_input(ui);
    } else if (row == 5u && column == 4u) {
        ui->screen = CALCULATOR_UI_SCREEN_MATRIX_TARGET;
    } else if (row == 0u && column == 4u) {
        open_menu(ui);
    } else if (row == 8u && column == 4u) {
        ui->matrix_cell_commit_pending = false;
        set_action(ui, CALCULATOR_UI_ACTION_MATRIX_CELL_COMMIT);
    } else if (matrix_key_character(row, column, &value)) {
        size_t length = strlen(ui->matrix_cell_input);
        if (value == '-' && ui->matrix_cell_input[0] == '-') {
            memmove(ui->matrix_cell_input, ui->matrix_cell_input + 1u, length);
        } else if (value == '-' && length + 1u < sizeof(ui->matrix_cell_input)) {
            memmove(ui->matrix_cell_input + 1u, ui->matrix_cell_input, length + 1u);
            ui->matrix_cell_input[0] = '-';
        } else if (value == '.' && strchr(ui->matrix_cell_input, '.') == NULL &&
                   strchr(ui->matrix_cell_input, 'E') == NULL) {
            (void)matrix_append_input(ui, value);
        } else if (value == 'E' && strchr(ui->matrix_cell_input, 'E') == NULL) {
            (void)matrix_append_input(ui, value);
        } else if (value >= '0' && value <= '9') {
            (void)matrix_append_input(ui, value);
        }
    }
}

static void handle_matrix_viewer_key(calculator_ui_t *ui, uint8_t row,
                                     uint8_t column)
{
    if (row == 0u && column == 2u) matrix_view_move_cell(ui, 0, -1);
    else if (row == 1u && column == 3u) matrix_view_move_cell(ui, 0, 1);
    else if (row == 0u && column == 3u) matrix_view_move_cell(ui, -1, 0);
    else if (row == 1u && column == 2u) matrix_view_move_cell(ui, 1, 0);
    else if (row == 8u && column == 4u) {
        if (ui->matrix_view_target < CALCULATOR_UI_MATRIX_ANSWER_TARGET) {
            ui->matrix_target = ui->matrix_view_target;
            ui->screen = CALCULATOR_UI_SCREEN_MATRIX_EDITOR;
            matrix_copy_current_input(ui);
        } else {
            ui->screen = CALCULATOR_UI_SCREEN_CALCULATE;
        }
    } else if (row == 5u && column == 4u) {
        ui->screen = ui->matrix_view_target < CALCULATOR_UI_MATRIX_ANSWER_TARGET ?
                     CALCULATOR_UI_SCREEN_MATRIX_TARGET :
                     CALCULATOR_UI_SCREEN_CALCULATE;
    } else if (row == 0u && column == 4u) {
        open_menu(ui);
    }
}

static uint8_t tutorial_key_number(uint8_t row, uint8_t column)
{
    if (row == 5u && column <= 2u) return (uint8_t)(column + 1u);
    if (row == 6u && column <= 2u) return (uint8_t)(column + 4u);
    if (row == 7u && column <= 2u) return (uint8_t)(column + 7u);
    return 0u;
}

static uint8_t tutorial_topic_count(uint8_t category)
{
    static const uint8_t counts[5] = {3u, 3u, 3u, 3u, 3u};
    return category < 5u ? counts[category] : 0u;
}

static void handle_tutorial_key(calculator_ui_t *ui, uint8_t row,
                                uint8_t column)
{
    uint8_t number = tutorial_key_number(row, column);
    if (row == 5u && column == 4u) {
        ui->screen = CALCULATOR_UI_SCREEN_CALCULATE;
        ui->tutorial_level = 0u;
        ui->alpha = false;
        return;
    }
    if (row == 0u && column == 4u) {
        open_menu(ui);
        ui->tutorial_level = 0u;
        return;
    }
    if (row == 0u && column == 2u) {
        if (ui->tutorial_level == 0u) {
            open_menu(ui);
        } else if (ui->tutorial_level == 2u) {
            ui->tutorial_level = 1u;
        } else {
            ui->tutorial_level = 0u;
        }
        return;
    }
    if (ui->tutorial_level == 0u) {
        if (row == 0u && column == 3u && ui->tutorial_category > 0u) {
            --ui->tutorial_category;
            return;
        }
        if (row == 1u && column == 2u && ui->tutorial_category < 4u) {
            ++ui->tutorial_category;
            return;
        }
        if (row == 8u && column == 4u) {
            ui->tutorial_topic = 0u;
            ui->tutorial_page = 0u;
            ui->tutorial_level = 1u;
            return;
        }
        if (number >= 1u && number <= 5u) {
            ui->tutorial_category = (uint8_t)(number - 1u);
            ui->tutorial_topic = 0u;
            ui->tutorial_page = 0u;
            ui->tutorial_level = 1u;
        }
        return;
    }
    if (ui->tutorial_level == 1u) {
        if (row == 0u && column == 3u && ui->tutorial_topic > 0u) {
            --ui->tutorial_topic;
            return;
        }
        if (row == 1u && column == 2u && ui->tutorial_topic < 2u) {
            ++ui->tutorial_topic;
            return;
        }
        if (row == 8u && column == 4u) {
            ui->tutorial_page = 0u;
            ui->tutorial_level = 2u;
            return;
        }
        if (number >= 1u && number <= tutorial_topic_count(ui->tutorial_category)) {
            ui->tutorial_topic = (uint8_t)(number - 1u);
            ui->tutorial_page = 0u;
            ui->tutorial_level = 2u;
        }
        return;
    }
    if ((row == 1u && column == 3u) || (row == 1u && column == 2u)) {
        if (ui->tutorial_page < 1u) ++ui->tutorial_page;
    } else if (row == 0u && column == 3u) {
        if (ui->tutorial_page > 0u) --ui->tutorial_page;
    } else if (row == 8u && column == 4u) {
        if (ui->tutorial_page < 1u) ++ui->tutorial_page;
        else ui->tutorial_level = 1u;
    }
}

void calculator_ui_init(calculator_ui_t *ui)
{
    if (ui == NULL) {
        return;
    }
    memset(ui, 0, sizeof(*ui));
    ui->screen = CALCULATOR_UI_SCREEN_CALCULATE;
    ui->menu_return_screen = CALCULATOR_UI_SCREEN_CALCULATE;
    ui->app = CALCULATOR_UI_APP_CALCULATE;
    ui->app_count = CALCULATOR_UI_BUILTIN_APP_COUNT;
    ui->angle = CALCULATOR_UI_ANGLE_DEG;
    ui->output = CALCULATOR_UI_OUTPUT_MATH;
    ui->frequency_mhz = 100u;
    ui->idle_frequency_mhz = 100u;
    ui->compute_frequency_mhz = 160u;
    ui->frequency_field = 0u;
    /* Match the contrast level validated by the standalone LCD test image. */
    ui->contrast = 0x25u;
    ui->base = 10u;
    ui->matrix_rows = 2u;
    ui->matrix_columns = 2u;
    copy_text(ui->matrix_cell_input, sizeof(ui->matrix_cell_input), "0");
    ui->cursor_visible = true;
    ui->display_enabled = true;
}

bool calculator_ui_handle_matrix_key(calculator_ui_t *ui, uint8_t row, uint8_t column)
{
    const char *text;
    if (ui == NULL || row >= 9u || column >= 6u ||
        (row == 0u && column == 5u) || (row >= 5u && column == 5u)) {
        return false;
    }
    if (!ui->display_enabled) {
        return true;
    }
    if (ui->screen == CALCULATOR_UI_SCREEN_MENU) {
        handle_menu_key(ui, row, column);
        return true;
    }
    if (ui->screen == CALCULATOR_UI_SCREEN_SETUP) {
        handle_setup_key(ui, row, column);
        return true;
    }
    if (ui->screen == CALCULATOR_UI_SCREEN_SETUP_DETAIL) {
        handle_setup_detail_key(ui, row, column);
        return true;
    }
    if (ui->screen == CALCULATOR_UI_SCREEN_STORAGE) {
        handle_storage_key(ui, row, column);
        return true;
    }
    if (ui->screen == CALCULATOR_UI_SCREEN_STORAGE_PROGRAMS) {
        handle_storage_programs_key(ui, row, column);
        return true;
    }
    if (ui->screen == CALCULATOR_UI_SCREEN_MATRIX_TARGET) {
        handle_matrix_target_key(ui, row, column);
        return true;
    }
    if (ui->screen == CALCULATOR_UI_SCREEN_MATRIX_DIMENSIONS) {
        handle_matrix_dimensions_key(ui, row, column);
        return true;
    }
    if (ui->screen == CALCULATOR_UI_SCREEN_MATRIX_EDITOR) {
        handle_matrix_editor_key(ui, row, column);
        return true;
    }
    if (ui->screen == CALCULATOR_UI_SCREEN_MATRIX_VIEWER) {
        handle_matrix_viewer_key(ui, row, column);
        return true;
    }
    if (ui->screen == CALCULATOR_UI_SCREEN_ADVANCED) {
        handle_advanced_key(ui, row, column);
        return true;
    }
    if (ui->screen == CALCULATOR_UI_SCREEN_TUTORIAL) {
        handle_tutorial_key(ui, row, column);
        return true;
    }
    if (ui->screen == CALCULATOR_UI_SCREEN_VIDEO_FILES) {
        handle_video_files_key(ui, row, column);
        return true;
    }
    if (ui->app == CALCULATOR_UI_APP_BASE_N && ui->base_options) {
        static const char *const operations[6] = {"and", "or", "xor", "xnor", "Not(", "Neg("};
        if (row == 5u && column == 4u) {
            ui->base_options = false;
        } else if (row >= 5u && row <= 6u && column <= 2u) {
            (void)insert_text(ui, operations[(row - 5u) * 3u + column]);
            ui->base_options = false;
        }
        consume_modifiers(ui);
        return true;
    }
    if (ui->app == CALCULATOR_UI_APP_MATRIX && ui->matrix_options) {
        static const char *const variables[5] = {
            "MatA", "MatB", "MatC", "MatD", "MatAns"
        };
        static const char *const operations[5] = {
            "MatA*2", "2*MatA", "Id(2)", "MatA+MatB", "MatA-MatB"
        };
        uint8_t number = 0u;
        if (row == 5u && column <= 2u) number = (uint8_t)(column + 1u);
        else if (row == 6u && column <= 2u) number = (uint8_t)(column + 4u);
        else if (row == 7u && column <= 2u) number = (uint8_t)(column + 7u);
        if (row == 0u && column == 2u) {
            if (ui->matrix_options_stage == 0u) ui->matrix_options = false;
            else ui->matrix_options_stage = 0u;
        } else if (row == 5u && column == 4u) {
            ui->matrix_options = false;
        } else if (ui->matrix_options_stage == 0u && number == 1u) {
            ui->matrix_options = false;
            ui->screen = CALCULATOR_UI_SCREEN_MATRIX_TARGET;
            ui->matrix_target = 0u;
        } else if (ui->matrix_options_stage == 0u && number == 2u) {
            ui->matrix_options_stage = 1u;
        } else if (ui->matrix_options_stage == 0u && number == 3u) {
            (void)insert_text(ui, "Det(MatA)");
            ui->matrix_options = false;
        } else if (ui->matrix_options_stage == 0u && number == 4u) {
            (void)insert_text(ui, "Inv(MatA)");
            ui->matrix_options = false;
        } else if (ui->matrix_options_stage == 0u && number == 5u) {
            (void)insert_text(ui, "Trn(MatA)");
            ui->matrix_options = false;
        } else if (ui->matrix_options_stage == 0u && number == 6u) {
            ui->matrix_options_stage = 2u;
        } else if (ui->matrix_options_stage == 1u && number >= 1u && number <= 5u) {
            (void)insert_text(ui, variables[number - 1u]);
            ui->matrix_options = false;
        } else if (ui->matrix_options_stage == 1u && number == 6u) {
            ui->matrix_options_stage = 0u;
        } else if (ui->matrix_options_stage == 2u && number >= 1u && number <= 5u) {
            (void)insert_text(ui, operations[number - 1u]);
            ui->matrix_options = false;
        } else if (ui->matrix_options_stage == 2u && number == 6u) {
            ui->matrix_options_stage = 0u;
        }
        consume_modifiers(ui);
        return true;
    }
    if (ui->error && ui->error_cursor_valid &&
        ((row == 0u && column == 2u) || (row == 1u && column == 3u))) {
        ui->cursor = ui->error_cursor;
        calculator_ui_clear_message(ui);
        ui->cursor_visible = true;
        return true;
    }
    if (row == 0u && column == 0u) {
        ui->shift = !ui->shift;
        ui->alpha = false;
        return true;
    }
    if (row == 0u && column == 1u) {
        ui->alpha = !ui->alpha;
        ui->shift = false;
        return true;
    }
    if (row == 0u && column == 4u) {
        if (ui->alpha) {
            ui->screen = CALCULATOR_UI_SCREEN_TUTORIAL;
            ui->tutorial_level = 0u;
            ui->tutorial_category = 0u;
            ui->tutorial_topic = 0u;
            ui->tutorial_page = 0u;
        } else {
            if (ui->shift) {
                ui->screen = CALCULATOR_UI_SCREEN_SETUP;
            } else {
                open_menu(ui);
            }
        }
        consume_modifiers(ui);
        return true;
    }
    if (row == 0u && column == 2u) {
        move_cursor_horizontal(ui, false);
        return true;
    }
    if (row == 0u && column == 3u) {
        move_cursor_vertical(ui, false);
        return true;
    }
    if (row == 1u && column == 2u) {
        move_cursor_vertical(ui, true);
        return true;
    }
    if (row == 1u && column == 3u) {
        move_cursor_horizontal(ui, true);
        return true;
    }
    if (row == 5u && column == 3u) {
        delete_left(ui);
        consume_modifiers(ui);
        return true;
    }
    if (row == 5u && column == 4u) {
        if (ui->shift) {
            ui->display_enabled = false;
            set_action(ui, CALCULATOR_UI_ACTION_POWER_OFF);
        } else {
            ui->expression[0] = '\0';
            ui->cursor = 0u;
            ui->memory_mode = 0u;
            clear_result(ui);
            leave_history_navigation(ui);
        }
        consume_modifiers(ui);
        return true;
    }
    if (ui->shift && row == 5u && column == 2u) {
        set_action(ui, CALCULATOR_UI_ACTION_RESET);
        consume_modifiers(ui);
        return true;
    }
    if (row == 8u && column == 4u) {
        ui->memory_mode = 0u;
        set_action(ui, CALCULATOR_UI_ACTION_EVALUATE);
        consume_modifiers(ui);
        return true;
    }
    if (row == 1u && column == 0u) {
        if (ui->app == CALCULATOR_UI_APP_MATRIX && ui->shift) {
            ui->screen = CALCULATOR_UI_SCREEN_MATRIX_TARGET;
            ui->matrix_target = 0u;
            ui->shift = false;
        } else if (ui->app == CALCULATOR_UI_APP_BASE_N) ui->base_options = true;
        else if (ui->app == CALCULATOR_UI_APP_MATRIX) {
            ui->matrix_options = true;
            ui->matrix_options_page = 0u;
            ui->matrix_options_stage = 0u;
        }
        else set_action(ui, CALCULATOR_UI_ACTION_OPEN_OPTIONS);
        consume_modifiers(ui);
        return true;
    }
    if (ui->app == CALCULATOR_UI_APP_BASE_N && ui->alpha && row == 2u &&
        column >= 2u && column <= 5u) {
        static const uint8_t bases[4] = {10u, 16u, 2u, 8u};
        ui->base = bases[column - 2u];
        set_action(ui, CALCULATOR_UI_ACTION_BASE_CHANGED);
        consume_modifiers(ui);
        return true;
    }
    if (ui->app == CALCULATOR_UI_APP_BASE_N) {
        bool accepted = false;
        if (!ui->alpha && !ui->shift && row == 8u &&
            (column == 1u || column == 2u)) {
            /* Fractional and scientific notation use the decimal floating parser. */
            if (ui->base != 10u) {
                ui->base = 10u;
                set_action(ui, CALCULATOR_UI_ACTION_BASE_CHANGED);
            }
            accepted = true;
        }
        if (row >= 5u && row <= 8u && column <= 2u) {
            static const uint8_t numeric[4][3] = {{7u,8u,9u},{4u,5u,6u},{1u,2u,3u},{0u,0xffu,0xffu}};
            uint8_t digit = numeric[row - 5u][column];
            if (!accepted) accepted = digit != 0xffu && digit < ui->base;
        } else if ((row == 6u || row == 7u) && (column == 3u || column == 4u)) {
            accepted = true;
        } else if (row == 4u && (column == 2u || column == 3u)) {
            accepted = true;
        } else if (ui->alpha && row == 3u && column <= 5u && ui->base == 16u) {
            accepted = true;
        } else if (!ui->alpha && !ui->shift && row == 3u && column == 0u &&
                   ui->base == 10u) {
            accepted = true;
        }
        if (!accepted && !ui->alpha &&
            (primary_for_key(row, column) != NULL ||
             (ui->shift && shift_for_key(row, column) != NULL)) &&
            !((row >= 5u && row <= 8u) && column <= 2u)) {
            ui->base = 10u;
            set_action(ui, CALCULATOR_UI_ACTION_BASE_CHANGED);
            accepted = true;
        }
        if (!accepted) {
            consume_modifiers(ui);
            return true;
        }
    }
    if (row == 1u && column == 1u) {
        if (ui->alpha) {
            (void)insert_text(ui, "=");
        } else {
            set_action(ui, ui->shift ? CALCULATOR_UI_ACTION_SOLVE :
                                      CALCULATOR_UI_ACTION_OPEN_CALC);
        }
        consume_modifiers(ui);
        return true;
    }
    if (!ui->shift && !ui->alpha && row == 1u && column == 4u) {
        (void)insert_template(ui, CALCULATOR_FORMULA_INTEGRAL_TEMPLATE, 5u);
        consume_modifiers(ui);
        return true;
    }
    if (!ui->shift && !ui->alpha && row == 4u && column == 4u) {
        set_action(ui, CALCULATOR_UI_ACTION_TOGGLE_RESULT_FORMAT);
        return true;
    }
    if (!ui->alpha && !ui->shift && row == 2u && column == 0u) {
        (void)insert_fraction(ui);
        consume_modifiers(ui);
        return true;
    }
    if (!ui->alpha && !ui->shift && row == 2u && column == 3u) {
        (void)insert_power(ui);
        consume_modifiers(ui);
        return true;
    }
    if (!ui->alpha && row == 4u && column == 0u) {
        /* STO / RCL latch and wait for the next ALPHA variable letter. */
        ui->memory_mode = ui->shift ? 2u : 1u;
        consume_modifiers(ui);
        return true;
    }
    if (!ui->alpha && row == 4u && column == 5u) {
        set_action(ui, ui->shift ? CALCULATOR_UI_ACTION_MEMORY_MINUS :
                                   CALCULATOR_UI_ACTION_MEMORY_PLUS);
        consume_modifiers(ui);
        return true;
    }
    if (ui->app == CALCULATOR_UI_APP_COMPLEX && !ui->alpha &&
        row == 4u && column == 1u) {
        /* ENG doubles as the imaginary unit in the complex app. */
        (void)insert_text(ui, "i");
        consume_modifiers(ui);
        return true;
    }
    if (!ui->alpha && row == 4u && column == 1u) {
        set_action(ui, CALCULATOR_UI_ACTION_ENGINEERING);
        consume_modifiers(ui);
        return true;
    }
    text = ui->alpha ? alpha_for_key(row, column) :
           (ui->shift ? shift_for_key(row, column) : primary_for_key(row, column));
    if (text != NULL) {
        if (ui->memory_mode != 0u) {
            char letter = text[0];
            if (text[1] == '\0' && letter == 'y') letter = 'Y';
            if (text[1] == '\0' &&
                ((letter >= 'A' && letter <= 'F') ||
                 letter == 'X' || letter == 'M')) {
                ui->memory_letter = letter;
                set_action(ui, ui->memory_mode == 1u ?
                               CALCULATOR_UI_ACTION_MEMORY_STORE :
                               CALCULATOR_UI_ACTION_MEMORY_RECALL);
                ui->memory_mode = 0u;
                consume_modifiers(ui);
                return true;
            }
            /* Any other input cancels the pending STO/RCL. */
            ui->memory_mode = 0u;
        }
        if (strcmp(text, "sqrt(") == 0 || strcmp(text, "cbrt(") == 0) {
            /* Insert the radical closed with the cursor inside, so typing
               fills the radicand and the right arrow steps out of it. */
            char closed[8];
            strcpy(closed, text);
            strcat(closed, ")");
            (void)insert_template(ui, closed,
                                  (uint16_t)strlen(text));
        } else {
            (void)insert_text(ui, text);
        }
        consume_modifiers(ui);
        return true;
    }
    ui->memory_mode = 0u;
    consume_modifiers(ui);
    return true;
}

calculator_ui_action_t calculator_ui_take_action(calculator_ui_t *ui)
{
    calculator_ui_action_t action;
    if (ui == NULL) {
        return CALCULATOR_UI_ACTION_NONE;
    }
    action = ui->pending_action;
    ui->pending_action = CALCULATOR_UI_ACTION_NONE;
    return action;
}

void calculator_ui_set_result(calculator_ui_t *ui, const char *result)
{
    if (ui == NULL) {
        return;
    }
    copy_text(ui->result, sizeof(ui->result), result);
    ui->message[0] = '\0';
    ui->result_valid = true;
    ui->error = false;
    ui->error_cursor_valid = false;
}

void calculator_ui_store_replay(calculator_ui_t *ui)
{
    uint8_t move_count;
    if (ui == NULL || ui->expression[0] == '\0') return;
    copy_expression(ui->replay_expression, ui->expression);
    ui->replay_valid = true;
    if (ui->history_count != 0u &&
        strcmp(ui->history[0], ui->expression) == 0) {
        leave_history_navigation(ui);
        return;
    }
    move_count = ui->history_count;
    if (move_count >= CALCULATOR_UI_HISTORY_CAPACITY) {
        move_count = CALCULATOR_UI_HISTORY_CAPACITY - 1u;
    }
    if (move_count != 0u) {
        memmove(&ui->history[1], &ui->history[0],
                (size_t)move_count * CALCULATOR_UI_EXPRESSION_CAPACITY);
    }
    copy_expression(ui->history[0], ui->expression);
    if (ui->history_count < CALCULATOR_UI_HISTORY_CAPACITY) {
        ++ui->history_count;
    }
    leave_history_navigation(ui);
}

uint8_t calculator_ui_setup_item_count(const calculator_ui_t *ui)
{
    /* The VIDEO entry only exists when a scan actually registered videos, so
     * a normal boot (which never mounts TF) keeps the stock ten-item list. */
    if (ui == NULL || ui->video_count == 0u) {
        return (uint8_t)(CALCULATOR_UI_SETUP_COUNT - 1u);
    }
    return CALCULATOR_UI_SETUP_COUNT;
}

bool calculator_ui_insert_text(calculator_ui_t *ui, const char *text)
{
    if (ui == NULL || text == NULL) return false;
    return insert_text(ui, text);
}

void calculator_ui_number_format_label(const calculator_ui_t *ui, char *text,
                                       size_t capacity)
{
    unsigned value;
    if (text == NULL || capacity == 0u) return;
    value = ui == NULL ? 0u : ui->number_format;
    if (value == 0u) {
        copy_text(text, capacity, "Norm");
    } else if (value <= 9u) {
        (void)snprintf(text, capacity, "Fix %u", value);
    } else {
        (void)snprintf(text, capacity, "Sci %u", (unsigned)(value - 9u));
    }
}

void calculator_ui_set_error(calculator_ui_t *ui, const char *message)
{
    if (ui == NULL) {
        return;
    }
    copy_text(ui->message, sizeof(ui->message), message);
    ui->result[0] = '\0';
    ui->result_valid = false;
    ui->error = true;
    ui->error_cursor_valid = false;
}

void calculator_ui_set_error_at(calculator_ui_t *ui, const char *message,
                                uint16_t cursor)
{
    size_t length;
    if (ui == NULL) return;
    calculator_ui_set_error(ui, message);
    length = strlen(ui->expression);
    ui->error_cursor = cursor > length ? (uint16_t)length : cursor;
    ui->error_cursor_valid = true;
}

void calculator_ui_clear_message(calculator_ui_t *ui)
{
    if (ui != NULL) {
        ui->message[0] = '\0';
        ui->error = false;
        ui->error_cursor_valid = false;
    }
}

void calculator_ui_set_cursor_visible(calculator_ui_t *ui, bool visible)
{
    if (ui != NULL) ui->cursor_visible = visible;
}

void calculator_ui_set_matrix_snapshot(calculator_ui_t *ui, uint8_t rows,
                                       uint8_t columns,
                                       const char *const *values)
{
    uint16_t index;
    if (ui == NULL || rows == 0u || rows > CALCULATOR_UI_MATRIX_MAX_SIZE ||
        columns == 0u || columns > CALCULATOR_UI_MATRIX_MAX_SIZE ||
        values == NULL) {
        return;
    }
    ui->matrix_snapshot_rows = rows;
    ui->matrix_snapshot_columns = columns;
    for (index = 0u; index < CALCULATOR_UI_MATRIX_CELL_COUNT; ++index) {
        ui->matrix_snapshot[index][0] = '\0';
    }
    for (index = 0u; index < (uint16_t)rows * columns; ++index) {
        copy_text(ui->matrix_snapshot[index],
                  sizeof(ui->matrix_snapshot[index]), values[index]);
    }
    if (ui->matrix_row >= rows) ui->matrix_row = (uint8_t)(rows - 1u);
    if (ui->matrix_column >= columns) ui->matrix_column = (uint8_t)(columns - 1u);
    matrix_update_viewport(ui);
    matrix_copy_current_input(ui);
}

void calculator_ui_matrix_cell_committed(calculator_ui_t *ui)
{
    uint16_t index;
    if (ui == NULL || ui->matrix_row >= ui->matrix_rows ||
        ui->matrix_column >= ui->matrix_columns) {
        return;
    }
    index = (uint16_t)ui->matrix_row * ui->matrix_columns + ui->matrix_column;
    copy_text(ui->matrix_snapshot[index],
              sizeof(ui->matrix_snapshot[index]), ui->matrix_cell_input);
    if (ui->matrix_cell_commit_pending) {
        calculator_ui_matrix_cell_move_committed(
            ui, ui->matrix_pending_row_delta, ui->matrix_pending_column_delta);
    } else if ((uint16_t)ui->matrix_column + 1u < ui->matrix_columns) {
        ++ui->matrix_column;
    } else if ((uint16_t)ui->matrix_row + 1u < ui->matrix_rows) {
        ui->matrix_column = 0u;
        ++ui->matrix_row;
    } else {
        ui->screen = CALCULATOR_UI_SCREEN_MATRIX_VIEWER;
        ui->matrix_row = 0u;
        ui->matrix_column = 0u;
        ui->matrix_view_row_start = 0u;
        ui->matrix_view_column_start = 0u;
    }
    matrix_update_viewport(ui);
    matrix_copy_current_input(ui);
}

void calculator_ui_matrix_cell_move_committed(calculator_ui_t *ui,
                                              int8_t row_delta,
                                              int8_t column_delta)
{
    int16_t row;
    int16_t column;
    if (ui == NULL) return;
    row = (int16_t)ui->matrix_row + row_delta;
    column = (int16_t)ui->matrix_column + column_delta;
    ui->matrix_cell_commit_pending = false;
    if (row >= 0 && column >= 0 && row < ui->matrix_rows &&
        column < ui->matrix_columns) {
        ui->matrix_row = (uint8_t)row;
        ui->matrix_column = (uint8_t)column;
    }
    matrix_update_viewport(ui);
    matrix_copy_current_input(ui);
}

void calculator_ui_matrix_refresh_input(calculator_ui_t *ui)
{
    if (ui != NULL) matrix_copy_current_input(ui);
}

void calculator_ui_set_storage_status(calculator_ui_t *ui, bool present,
                                       bool calculator_data, bool extension_data,
                                       const char *message)
{
    if (ui == NULL) return;
    ui->storage_present = present;
    ui->storage_calculator_data = calculator_data;
    ui->storage_extension_data = extension_data;
    copy_text(ui->storage_message, sizeof(ui->storage_message), message);
}

bool calculator_ui_set_storage_programs(calculator_ui_t *ui,
                                         const uint32_t *program_ids,
                                         const uint16_t *data_bytes,
                                         const char *const *names,
                                         uint8_t count)
{
    uint8_t index;
    if (ui == NULL || count > CALCULATOR_UI_STORAGE_PROGRAM_CAPACITY ||
        (count != 0u && (program_ids == NULL || data_bytes == NULL))) return false;
    for (index = 0u; index < count; ++index) {
        ui->storage_program_ids[index] = program_ids[index];
        ui->storage_program_bytes[index] = data_bytes[index];
        copy_text(ui->storage_program_names[index],
                  sizeof(ui->storage_program_names[index]),
                  names != NULL && names[index] != NULL ? names[index] : "");
    }
    for (; index < CALCULATOR_UI_STORAGE_PROGRAM_CAPACITY; ++index) {
        ui->storage_program_ids[index] = 0u;
        ui->storage_program_bytes[index] = 0u;
        ui->storage_program_names[index][0] = '\0';
    }
    ui->storage_program_count = count;
    if (ui->storage_program_index > count) ui->storage_program_index = count;
    return true;
}

uint32_t calculator_ui_selected_storage_program(const calculator_ui_t *ui)
{
    if (ui == NULL || ui->storage_program_index >= ui->storage_program_count) return 0u;
    return ui->storage_program_ids[ui->storage_program_index];
}

bool calculator_ui_set_extension_provider(
    calculator_ui_t *ui, uint32_t count,
    calculator_ui_extension_name_fn name_provider, void *context)
{
    if (ui == NULL || (count != 0u && name_provider == NULL) ||
        count > UINT32_MAX - CALCULATOR_UI_BUILTIN_APP_COUNT) {
        return false;
    }
    ui->extension_name = name_provider;
    ui->extension_name_context = context;
    ui->app_count = CALCULATOR_UI_BUILTIN_APP_COUNT + count;
    if (ui->menu_index >= ui->app_count) ui->menu_index = 0u;
    if (ui->app >= ui->app_count) ui->app = CALCULATOR_UI_APP_CALCULATE;
    return true;
}

bool calculator_ui_set_extension_icon_provider(
    calculator_ui_t *ui, calculator_ui_extension_icon_fn icon_provider,
    void *context)
{
    if (ui == NULL) return false;
    ui->extension_icon = icon_provider;
    ui->extension_icon_context = context;
    return true;
}

bool calculator_ui_set_video_name_provider(
    calculator_ui_t *ui, calculator_ui_video_name_fn name_provider,
    void *context)
{
    if (ui == NULL) return false;
    ui->video_name = name_provider;
    ui->video_name_context = context;
    return true;
}

const char *calculator_ui_app_name(calculator_ui_t *ui, uint32_t app)
{
    if (app < CALCULATOR_UI_BUILTIN_APP_COUNT) return app_names[app];
    if (ui != NULL && app < ui->app_count && ui->extension_name != NULL &&
        ui->extension_name(ui->extension_name_context,
                           app - CALCULATOR_UI_BUILTIN_APP_COUNT,
                           ui->extension_name_buffer,
                           sizeof(ui->extension_name_buffer))) {
        return ui->extension_name_buffer;
    }
    return "Unknown";
}

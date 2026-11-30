#include "calculator_ui.h"

#include "calculator_engine.h"
#include "calculator_formula.h"
#include "calculator_catalog.h"

static void open_menu(calculator_ui_t *ui);
static void menu_keep_visible(calculator_ui_t *ui);
static uint32_t cw_menu_item_count(const calculator_ui_t *ui);
static void format_small_uint(uint8_t value, char *text, size_t capacity);
static void set_action(calculator_ui_t *ui, calculator_ui_action_t action);
static uint8_t base_prefix_before_cursor(const calculator_ui_t *ui);
static bool numeric_text_append(char *text, size_t capacity, char key);
extern uint8_t d991_ui_nav_alpha_letter(uint8_t row, uint8_t column);

#include <stdlib.h>
#include <stdio.h>
#include <math.h>
#include <string.h>

static const char *const app_names[CALCULATOR_UI_BUILTIN_APP_COUNT] = {
    "计算", "复数", "基数", "矩阵",
    "向量", "统计", "表格", "方程/函数",
    "不等式", "比例"
};

static const char *const engineering_symbol_labels[] = {
    "毫 (m)", "微 (μ)", "纳 (n)", "皮 (p)", "飞 (f)",
    "千 (k)", "兆 (M)", "吉 (G)", "太 (T)", "拍 (P)", "艾 (E)"
};
static const char *const engineering_symbol_tokens[] = {
    "m", "μ", "n", "p", "f", "k", "M", "G", "T", "P", "E\x1d"
};

static void copy_expression(char *destination, const char *source);

static bool history_supported_app(const calculator_ui_t *ui)
{
    return ui != NULL &&
           (ui->app == CALCULATOR_UI_APP_CALCULATE ||
            ui->app == CALCULATOR_UI_APP_COMPLEX ||
            ui->app == CALCULATOR_UI_APP_BASE_N);
}

static bool verification_supported_app(uint32_t app)
{
    return app == CALCULATOR_UI_APP_CALCULATE ||
           app == CALCULATOR_UI_APP_COMPLEX ||
           app == CALCULATOR_UI_APP_TABLE ||
           app == CALCULATOR_UI_APP_EQUATION;
}

static void set_verification_enabled(calculator_ui_t *ui, bool enabled)
{
    bool changed;
    if (ui == NULL || !verification_supported_app(ui->app)) return;
    changed = ui->verify_enabled != enabled;
    ui->verify_enabled = enabled;
    calculator_ui_set_verification_state(ui, ui->app, enabled);
    if (changed && ui->app == CALCULATOR_UI_APP_TABLE) {
        set_action(ui, CALCULATOR_UI_ACTION_TABLE_VERIFY_CHANGED);
        return;
    }
    if (!changed || (ui->app != CALCULATOR_UI_APP_CALCULATE &&
                     ui->app != CALCULATOR_UI_APP_COMPLEX)) return;
    ui->history_count = 0u;
    ui->history_position = 0u;
    ui->history_draft_valid = false;
    ui->history_draft_is_latest = false;
    ui->replay_valid = false;
}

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

static bool verification_right_operand(const char *expression, char *output,
                                      size_t capacity)
{
    const char *right = NULL;
    const char *position;
    unsigned depth = 0u;
    size_t length;
    if (expression == NULL || output == NULL || capacity == 0u) return false;
    for (position = expression; *position != '\0'; ++position) {
        if (*position == '(') ++depth;
        else if (*position == ')' && depth != 0u) --depth;
        else if (depth == 0u && (*position == '=' || *position == '<' ||
                 *position == '>' || (*position == '!' && position[1] == '='))) {
            if (*position == '!') {
                right = position + 2;
                ++position;
            } else if ((*position == '<' || *position == '>') &&
                       position[1] == '=') {
                right = position + 2;
                ++position;
            } else {
                right = position + 1;
            }
        }
    }
    if (right == NULL) return false;
    while (*right == ' ' || *right == '\t') ++right;
    length = strlen(right);
    while (length != 0u &&
           (right[length - 1u] == ' ' || right[length - 1u] == '\t')) --length;
    if (length == 0u || length >= capacity) return false;
    memcpy(output, right, length);
    output[length] = '\0';
    return true;
}

static void set_action(calculator_ui_t *ui, calculator_ui_action_t action)
{
    ui->pending_action = action;
}

static void clear_result(calculator_ui_t *ui)
{
    ui->result[0] = '\0';
    ui->message[0] = '\0';
    ui->message_id = CALCULATOR_UI_MESSAGE_NONE;
    ui->result_valid = false;
    ui->result_format_mask = 0u;
    ui->result_format_mask_valid = false;
    ui->error = false;
    ui->error_cursor_valid = false;
    ui->equation_roots_valid = false;
    ui->equation_roots_from_advanced = false;
    ui->equation_root_count = 0u;
    ui->equation_root_index = 0u;
}

static void leave_history_navigation(calculator_ui_t *ui)
{
    ui->history_position = 0u;
    ui->history_draft_valid = false;
    ui->history_draft_is_latest = false;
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
    ui->statement_running = false;
    ui->statement_offset = 0u;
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
        if (ui != NULL) {
            copy_text(ui->matrix_cell_input,
                      sizeof(ui->matrix_cell_input), "0");
            ui->matrix_cell_input_dirty = false;
        }
        return;
    }
    index = (size_t)ui->matrix_row * ui->matrix_snapshot_columns +
            ui->matrix_column;
    copy_text(ui->matrix_cell_input, sizeof(ui->matrix_cell_input),
              ui->matrix_snapshot[index]);
    if (ui->matrix_cell_input[0] == '\0') {
        copy_text(ui->matrix_cell_input, sizeof(ui->matrix_cell_input), "0");
    }
    ui->matrix_cell_replace_pending = true;
    ui->matrix_cell_input_dirty = false;
}

static void matrix_store_scalar_from_text(calculator_ui_t *ui, const char *text)
{
    if (ui == NULL || text == NULL || text[0] == '\0') {
        calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_NO_STORABLE_VALUE);
        return;
    }
    ui->matrix_store_pending = true;
    ui->matrix_store_return_screen = (uint8_t)ui->screen;
    ui->matrix_store_row = ui->matrix_row;
    ui->matrix_store_column = ui->matrix_column;
    copy_text(ui->matrix_store_cell_text, sizeof(ui->matrix_store_cell_text), text);
    calculator_ui_open_catalog(ui, 5u);
}

static bool advanced_app(uint32_t app)
{
    return app == CALCULATOR_UI_APP_STATISTICS ||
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
    ui->equation_roots_valid = false;
    ui->equation_roots_from_advanced = false;
    ui->equation_root_count = 0u;
    ui->equation_root_index = 0u;
    ui->result_format_mask = 0u;
    ui->result_format_mask_valid = false;
    ui->advanced_field = 0u;
    ui->advanced_operation = 0u;
    ui->advanced_scroll = 0u;
    ui->advanced_result[0] = '\0';
    ui->advanced_result_valid = false;
    ui->table_tools_page = 0u;
    for (index = 0u; index < CALCULATOR_UI_ADVANCED_FIELD_COUNT; ++index) {
        ui->advanced_fields[index][0] = '\0';
    }
    if (ui->app == CALCULATOR_UI_APP_VECTOR) {
        ui->advanced_field_count = 3u;
        advanced_copy_field(ui, 0u, "1,0");
        advanced_copy_field(ui, 1u, "0,1");
    } else if (ui->app == CALCULATOR_UI_APP_STATISTICS) {
        ui->advanced_field_count = 5u;
        advanced_copy_field(ui, 0u, "1,2,3");
    } else if (ui->app == CALCULATOR_UI_APP_SPREADSHEET ||
               ui->app == CALCULATOR_UI_APP_TABLE) {
        ui->advanced_field_count = 5u;
        if (ui->table_range_settings_valid) {
            uint8_t field;
            ui->table_type = ui->table_saved_type <= 2u ? ui->table_saved_type : 1u;
            for (field = 0u; field < 3u; ++field) {
                (void)snprintf(ui->advanced_fields[field + 2u],
                               sizeof(ui->advanced_fields[field + 2u]),
                               "%.17g", ui->table_saved_range[field]);
            }
        } else {
            ui->table_type = 1u;
            advanced_copy_field(ui, 2u, "1");
            advanced_copy_field(ui, 3u, "5");
            advanced_copy_field(ui, 4u, "1");
        }
        ui->advanced_field = ui->table_type == 2u ? 1u : 0u;
        ui->cursor = 0u;
        ui->table_range_value_editing = false;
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

static void matrix_input_key(calculator_ui_t *ui, char value)
{
    char original[CALCULATOR_UI_MATRIX_CELL_CAPACITY];
    size_t length;
    copy_text(original, sizeof(original), ui->matrix_cell_input);
    if (ui->matrix_cell_replace_pending) {
        ui->matrix_cell_replace_pending = false;
        if (value >= '0' && value <= '9') {
            ui->matrix_cell_input[0] = value;
            ui->matrix_cell_input[1] = '\0';
        } else if (value == '-') {
            copy_text(ui->matrix_cell_input, sizeof(ui->matrix_cell_input), "-");
        } else if (value == '.') {
            copy_text(ui->matrix_cell_input, sizeof(ui->matrix_cell_input), "0.");
        } else if (value == 'E') {
            copy_text(ui->matrix_cell_input, sizeof(ui->matrix_cell_input), "0E");
        }
        if (strcmp(original, ui->matrix_cell_input) != 0)
            ui->matrix_cell_input_dirty = true;
        return;
    }
    length = strlen(ui->matrix_cell_input);
    if (value == '-' && length != 0u &&
        ui->matrix_cell_input[length - 1u] == 'E') {
        (void)matrix_append_input(ui, value);
    } else if (value == '-' && ui->matrix_cell_input[0] == '-') {
        memmove(ui->matrix_cell_input, ui->matrix_cell_input + 1u, length);
    } else if (value == '-' && length + 1u < sizeof(ui->matrix_cell_input)) {
        memmove(ui->matrix_cell_input + 1u, ui->matrix_cell_input, length + 1u);
        ui->matrix_cell_input[0] = '-';
    } else if (value == '.' && strchr(ui->matrix_cell_input, '.') == NULL &&
               strchr(ui->matrix_cell_input, 'E') == NULL) {
        (void)matrix_append_input(ui, value);
    } else if (value == 'E' && strchr(ui->matrix_cell_input, 'E') == NULL) {
        for (size_t index = 0u; index < length; ++index) {
            if (ui->matrix_cell_input[index] >= '0' &&
                ui->matrix_cell_input[index] <= '9') {
                (void)matrix_append_input(ui, value);
                break;
            }
        }
    } else if (value == '+' && length != 0u &&
               ui->matrix_cell_input[length - 1u] == 'E') {
        (void)matrix_append_input(ui, value);
    } else if (value >= '0' && value <= '9') {
        (void)matrix_append_input(ui, value);
    }
    if (strcmp(original, ui->matrix_cell_input) != 0)
        ui->matrix_cell_input_dirty = true;
}

static void matrix_delete_input(calculator_ui_t *ui)
{
    size_t length;
    if (ui == NULL) return;
    ui->matrix_cell_replace_pending = false;
    length = strlen(ui->matrix_cell_input);
    if (length > 1u) ui->matrix_cell_input[length - 1u] = '\0';
    else copy_text(ui->matrix_cell_input, sizeof(ui->matrix_cell_input), "0");
    ui->matrix_cell_input_dirty = true;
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

static bool dms_span(const char *expression, uint16_t length,
                     uint16_t start, formula_integral_span_t *span)
{
    uint16_t first_comma;
    uint16_t first_close;
    uint16_t second_open;
    uint16_t second_close;
    uint16_t third_open;
    uint16_t third_close;
    uint16_t scan;
    uint16_t nested = 0u;
    if (expression == NULL || span == NULL || start + 4u >= length ||
        strncmp(expression + start, "dms(", 4u) != 0 ||
        (start != 0u && ((expression[start - 1u] >= 'a' && expression[start - 1u] <= 'z') ||
         (expression[start - 1u] >= 'A' && expression[start - 1u] <= 'Z') ||
         (expression[start - 1u] >= '0' && expression[start - 1u] <= '9') ||
         expression[start - 1u] == '_'))) return false;
    if (expression[start + 4u] == CALCULATOR_FORMULA_GROUP_OPEN) {
        uint16_t first_open = (uint16_t)(start + 4u);
        if (!matching_group_close(expression, length, first_open, &first_close) ||
            first_close + 2u >= length || expression[first_close + 1u] != ',' ||
            expression[first_close + 2u] != CALCULATOR_FORMULA_GROUP_OPEN) return false;
        span->first_start = (uint16_t)(first_open + 1u);
        span->first_end = first_close;
        second_open = (uint16_t)(first_close + 2u);
    } else {
        first_comma = UINT16_MAX;
        for (scan = (uint16_t)(start + 4u); scan < length; ++scan) {
            char value = expression[scan];
            if (value == '(') ++nested;
            else if (value == ')') {
                if (nested == 0u) return false;
                --nested;
            } else if (value == ',' && nested == 0u) {
                first_comma = scan;
                break;
            }
        }
        if (first_comma == UINT16_MAX || first_comma + 1u >= length ||
            expression[first_comma + 1u] != CALCULATOR_FORMULA_GROUP_OPEN) return false;
        span->first_start = (uint16_t)(start + 4u);
        span->first_end = first_comma;
        second_open = (uint16_t)(first_comma + 1u);
    }
    if (!matching_group_close(expression, length, second_open, &second_close) ||
        second_close + 2u >= length || expression[second_close + 1u] != ',' ||
        expression[second_close + 2u] != CALCULATOR_FORMULA_GROUP_OPEN) return false;
    third_open = (uint16_t)(second_close + 2u);
    if (!matching_group_close(expression, length, third_open, &third_close) ||
        third_close + 1u >= length || expression[third_close + 1u] != ')') return false;
    span->second_start = (uint16_t)(second_open + 1u);
    span->second_end = second_close;
    span->third_start = (uint16_t)(third_open + 1u);
    span->third_end = third_close;
    span->end = (uint16_t)(third_close + 2u);
    return true;
}

/* DMS alone treats its minute/second boxes as optional zero fields. */
static int complete_dms_optional_slots(calculator_ui_t *ui,
                                       bool operator_at_tail,
                                       uint16_t extra_capacity)
{
    uint16_t length = (uint16_t)strlen(ui->expression);
    uint16_t start;
    uint16_t insertions[CALCULATOR_UI_EXPRESSION_CAPACITY];
    uint16_t insertion_count = 0u;
    uint16_t total_insertions = 0u;
    uint16_t target_end = UINT16_MAX;
    uint16_t original_cursor = ui->cursor;
    uint16_t cursor_shift = 0u;
    bool matched = false;
    for (start = 0u; start < length; ++start) {
        formula_integral_span_t span;
        if (!dms_span(ui->expression, length, start, &span)) continue;
        if (operator_at_tail) {
            if (span.end != length) continue;
            if (ui->cursor != span.first_end && ui->cursor != span.second_end &&
                ui->cursor != span.third_end) continue;
        }
        if (span.first_start == span.first_end) continue;
        if (operator_at_tail) {
            matched = true;
            target_end = span.end;
        }
        if (span.second_start == span.second_end && insertion_count < CALCULATOR_UI_EXPRESSION_CAPACITY)
            insertions[insertion_count++] = span.second_start;
        if (span.third_start == span.third_end && insertion_count < CALCULATOR_UI_EXPRESSION_CAPACITY)
            insertions[insertion_count++] = span.third_start;
        if (operator_at_tail) break;
    }
    if (!matched && operator_at_tail) return 0;
    if (insertion_count == 0u) {
        if (operator_at_tail && target_end != UINT16_MAX) ui->cursor = target_end;
        return operator_at_tail ? (matched ? 1 : 0) : 0;
    }
    if ((size_t)length + insertion_count + extra_capacity >= sizeof(ui->expression))
        return -1;
    /* Nested calls can be encountered before an outer call's later slots;
       sort offsets, then insert from right to left so original indices hold. */
    for (start = 1u; start < insertion_count; ++start) {
        uint16_t value = insertions[start];
        uint16_t position = start;
        while (position > 0u && insertions[position - 1u] > value) {
            insertions[position] = insertions[position - 1u];
            --position;
        }
        insertions[position] = value;
    }
    total_insertions = insertion_count;
    for (start = 0u; start < insertion_count; ++start)
        if (insertions[start] <= original_cursor) ++cursor_shift;
    if (!operator_at_tail) {
        copy_expression(ui->history_draft, ui->expression);
        ui->undo_cursor = original_cursor;
        ui->undo_valid = true;
    }
    while (insertion_count != 0u) {
        uint16_t position = insertions[--insertion_count];
        memmove(&ui->expression[position + 1u], &ui->expression[position],
                strlen(ui->expression) - position + 1u);
        ui->expression[position] = '0';
    }
    if (operator_at_tail && target_end != UINT16_MAX)
        ui->cursor = (uint16_t)(target_end + total_insertions);
    else if (cursor_shift != 0u)
        ui->cursor = (uint16_t)(original_cursor + cursor_shift);
    return 1;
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
    uint16_t length = (uint16_t)bounded_length(
        ui->expression, sizeof(ui->expression));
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
            if (right) {
                /* 多参函数（Pol/Rec/logbase/GCD/nPr/nCr…）：槽闭标记后若是逗号，
                   右键直接跳到下一参的槽内（CASIO 用逗号/右键顺次填参），而不是
                   停在逗号上导致后续数字并入前一参。单槽模板 close+1 为 ')' 不受影响。 */
                uint16_t next = (uint16_t)(close + 1u);
                if (next < length && ui->expression[next] == ',') {
                    uint16_t next_open = (uint16_t)(next + 1u);
                    uint16_t next_close;
                    if (next_open < length &&
                        ui->expression[next_open] == CALCULATOR_FORMULA_GROUP_OPEN &&
                        matching_group_close(ui->expression, length, next_open, &next_close))
                        next = next_close;
                }
                *target = next;
            } else {
                *target = close;
            }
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
        if (ui->expression[ui->cursor] == 'E' &&
            ui->cursor + 1u < length &&
            (uint8_t)ui->expression[ui->cursor + 1u] == 0x1du) {
            ui->cursor = (uint16_t)(ui->cursor + 2u);
        } else if (ui->cursor > 0u && ui->cursor < length &&
                   ui->expression[ui->cursor - 1u] == 'E' &&
                   (uint8_t)ui->expression[ui->cursor] == 0x1du) {
            ++ui->cursor;
        } else {
            ++ui->cursor;
        }
    } else if (!right && ui->cursor > 0u) {
        if (ui->cursor >= 2u && ui->expression[ui->cursor - 2u] == 'E' &&
            (uint8_t)ui->expression[ui->cursor - 1u] == 0x1du) {
            ui->cursor = (uint16_t)(ui->cursor - 2u);
        } else if (ui->cursor < length && ui->cursor > 1u &&
                   ui->expression[ui->cursor - 1u] == 'E' &&
                   (uint8_t)ui->expression[ui->cursor] == 0x1du) {
            --ui->cursor;
        } else {
            --ui->cursor;
        }
    }
}

static void move_history_vertical(calculator_ui_t *ui, bool down)
{
    if (!history_supported_app(ui)) return;
    if (!down && ui->history_count != 0u) {
        if (ui->history_position == 0u) {
            copy_expression(ui->history_draft, ui->expression);
            ui->history_draft_valid = true;
            ui->history_draft_is_latest = ui->result_valid &&
                strcmp(ui->history[0], ui->expression) == 0;
            ui->undo_valid = false;
            if (ui->history_draft_is_latest && ui->history_count > 1u) {
                ui->history_position = 2u;
            } else if (!ui->history_draft_is_latest) {
                ui->history_position = 1u;
            }
        } else if (ui->history_position < ui->history_count) {
            ++ui->history_position;
        }
        if (ui->history_position != 0u) {
            uint8_t index = (uint8_t)(ui->history_position - 1u);
            copy_expression(ui->expression, ui->history[index]);
            ui->cursor = (uint16_t)strlen(ui->expression);
            clear_result(ui);
            if (ui->history_result_valid[index]) {
                copy_text(ui->result, sizeof(ui->result),
                          ui->history_result[index]);
                ui->result_valid = true;
                ui->error = false;
                ui->message[0] = '\0';
                ui->message_id = CALCULATOR_UI_MESSAGE_NONE;
            } else {
                clear_result(ui);
            }
        }
    } else if (down && ui->history_position != 0u) {
        if (ui->history_position == 1u ||
            (ui->history_draft_is_latest && ui->history_position == 2u)) {
            ui->history_position = 0u;
            if (ui->history_draft_valid) {
                copy_expression(ui->expression, ui->history_draft);
            } else {
                ui->expression[0] = '\0';
            }
            clear_result(ui);
            if (ui->history_draft_is_latest &&
                ui->history_count != 0u && ui->history_result_valid[0]) {
                copy_text(ui->result, sizeof(ui->result), ui->history_result[0]);
                ui->result_valid = true;
            } else {
                clear_result(ui);
            }
            ui->history_draft_valid = false;
            ui->history_draft_is_latest = false;
        } else {
            --ui->history_position;
            uint8_t index = (uint8_t)(ui->history_position - 1u);
            copy_expression(ui->expression, ui->history[index]);
            clear_result(ui);
            if (ui->history_result_valid[index]) {
                copy_text(ui->result, sizeof(ui->result),
                          ui->history_result[index]);
                ui->result_valid = true;
            } else {
                clear_result(ui);
            }
        }
        ui->cursor = (uint16_t)strlen(ui->expression);
    }
}

static bool history_scroll_has_priority(const calculator_ui_t *ui, bool down)
{
    if (!history_supported_app(ui)) return false;
    if (down) return ui->history_position != 0u;
    if (!ui->result_valid || ui->history_count == 0u) return false;
    if (ui->history_position != 0u)
        return ui->history_position < ui->history_count;
    if (strcmp(ui->history[0], ui->expression) == 0)
        return ui->history_count > 1u;
    return true;
}

static void move_cursor_vertical(calculator_ui_t *ui, bool down)
{
    uint16_t target;
    if (history_scroll_has_priority(ui, down)) {
        move_history_vertical(ui, down);
    } else if (select_fraction_vertical(ui, down, &target)) {
        ui->cursor = target;
    } else {
        move_history_vertical(ui, down);
    }
}

static bool insert_text(calculator_ui_t *ui, const char *text)
{
    size_t length;
    size_t insert_length = bounded_length(text, CALCULATOR_UI_EXPRESSION_CAPACITY);
    if (ui->calc_variable_mask == 0u) {
        copy_expression(ui->history_draft, ui->expression);
        ui->undo_cursor = ui->cursor;
        ui->undo_valid = true;
    }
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
        calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_INPUT_FULL);
        return false;
    }
    if (insert_length == 1u && (text[0] == '+' || text[0] == '-')) {
        int dms_status = complete_dms_optional_slots(ui, true, (uint16_t)insert_length);
        if (dms_status < 0) {
            calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_INPUT_FULL);
            return false;
        }
        if (dms_status > 0) length = strlen(ui->expression);
    }
    if (ui->overwrite_mode && (ui->output == CALCULATOR_UI_OUTPUT_LINEAR || ui->output == CALCULATOR_UI_OUTPUT_LINEAR_DECIMAL) &&
        insert_length == 1u && ui->cursor < length) {
        ui->expression[ui->cursor++] = text[0];
        clear_result(ui);
        return true;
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
    if (!insert_text(ui, text)) return false;
    ui->cursor = (uint16_t)(ui->cursor - strlen(text) + cursor_offset);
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

    if (ui->calc_variable_mask == 0u) {
        copy_expression(ui->history_draft,ui->expression);
        ui->undo_cursor=ui->cursor;
        ui->undo_valid=true;
    }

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
        calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_INPUT_FULL);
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

static bool remove_empty_call(calculator_ui_t *ui)
{
    uint16_t position = ui->cursor;
    uint16_t open;
    uint16_t end;
    uint16_t start;
    size_t length = strlen(ui->expression);
    if (position > 0u && ui->expression[position-1u] == CALCULATOR_FORMULA_GROUP_OPEN) --position;
    if (position == 0u || ui->expression[position-1u] != '(') return false;
    open = (uint16_t)(position-1u);
    start = open;
    while (start > 0u && ((ui->expression[start-1u] >= 'a' && ui->expression[start-1u] <= 'z') ||
           (ui->expression[start-1u] >= 'A' && ui->expression[start-1u] <= 'Z') || ui->expression[start-1u] == '/')) --start;
    if (start == open) return false;
    end = (uint16_t)(open+1u);
    while (end < length && (ui->expression[end] == CALCULATOR_FORMULA_GROUP_OPEN ||
            ui->expression[end] == CALCULATOR_FORMULA_GROUP_CLOSE || ui->expression[end] == ',')) ++end;
    if (end >= length || ui->expression[end] != ')') return false;
    memmove(ui->expression+start,ui->expression+end+1u,length-end);
    ui->cursor = start;
    clear_result(ui);
    return true;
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
    if (remove_empty_call(ui)) return;
    if (remove_empty_fraction(ui)) return;
    if (remove_empty_integral(ui)) return;
    if (remove_empty_root(ui)) return;
    if (remove_empty_power(ui)) return;
    if (select_fraction_transition(ui, false, &target) ||
        select_group_transition(ui, false, &target)) ui->cursor = target;
    if (ui->cursor == 0u ||
        ui->expression[ui->cursor - 1u] == CALCULATOR_FORMULA_GROUP_OPEN ||
        ui->expression[ui->cursor - 1u] == CALCULATOR_FORMULA_GROUP_CLOSE) return;
    if (ui->cursor < length && ui->cursor > 0u &&
        ui->expression[ui->cursor - 1u] == 'E' &&
        (uint8_t)ui->expression[ui->cursor] == 0x1du) {
        ++ui->cursor;
    }
    if (ui->cursor >= 2u && ui->expression[ui->cursor - 2u] == 'E' &&
        (uint8_t)ui->expression[ui->cursor - 1u] == 0x1du) {
        delete_count = 2u;
    }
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

static const uint8_t function_analysis_items[] = {
    35u, 34u, 36u, 25u, 48u, 15u, 16u, 17u
};
static const uint8_t function_probability_items[] = {
    26u, 27u, 28u, 29u, 30u, 31u, 49u
};
static const uint8_t function_arithmetic_items[] = {
    19u, 31u
};
static const uint8_t function_angle_items[] = {
    32u, 33u, 42u, 43u, 44u, 46u
};
static const uint8_t function_trigonometry_items[] = {
    0u, 1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 9u, 10u, 11u
};
static const uint8_t function_other_items[] = {
    12u, 13u, 14u, 18u, 20u, 21u, 22u, 23u, 24u, 37u, 38u,
    39u, 40u, 41u, 45u, 47u
};
static const uint8_t constant_general_items[] = {0u, 1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u};
static const uint8_t constant_electromagnetic_items[] = {9u, 10u, 11u, 12u, 13u, 14u, 15u};
static const uint8_t constant_atomic_items[] = {
    16u, 17u, 18u, 19u, 20u, 21u, 22u, 23u, 24u, 25u, 26u, 27u,
    28u, 29u, 30u, 31u, 32u
};
static const uint8_t constant_physical_items[] = {
    33u, 34u, 35u, 36u, 37u, 38u, 39u, 40u, 41u
};
static const uint8_t constant_adopted_items[] = {42u, 43u, 44u, 45u};
static const uint8_t constant_other_items[] = {46u};
static const uint8_t conversion_length_items[] = {
    0u, 1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 9u, 10u, 11u
};
static const uint8_t conversion_area_items[] = {12u, 13u};
static const uint8_t conversion_volume_items[] = {14u, 15u, 16u, 17u};
static const uint8_t conversion_mass_items[] = {18u, 19u, 20u, 21u};
static const uint8_t conversion_speed_items[] = {22u, 23u};
static const uint8_t conversion_pressure_items[] = {
    24u, 25u, 26u, 27u, 28u, 29u, 30u, 31u
};
static const uint8_t conversion_energy_items[] = {32u, 33u, 34u, 35u};
static const uint8_t conversion_power_items[] = {36u, 37u};
static const uint8_t conversion_temperature_items[] = {38u, 39u};

static const uint8_t *function_catalog_group(uint8_t kind, uint8_t *count)
{
    const uint8_t *items = NULL;
    uint8_t length = 0u;
    switch (kind) {
    case 15u: items = function_analysis_items; length = sizeof(function_analysis_items); break;
    case 16u: items = function_probability_items; length = sizeof(function_probability_items); break;
    case 17u: items = function_arithmetic_items; length = sizeof(function_arithmetic_items); break;
    case 18u: items = function_angle_items; length = sizeof(function_angle_items); break;
    case 19u: items = function_trigonometry_items; length = sizeof(function_trigonometry_items); break;
    case 20u: items = function_other_items; length = sizeof(function_other_items); break;
    default: break;
    }
    if (count != NULL) *count = length;
    return items;
}

static const uint8_t *value_catalog_group(uint8_t kind, uint8_t *count)
{
    const uint8_t *items = NULL;
    uint8_t length = 0u;
    switch (kind) {
    case 21u: items = constant_general_items; length = sizeof(constant_general_items); break;
    case 22u: items = constant_electromagnetic_items; length = sizeof(constant_electromagnetic_items); break;
    case 23u: items = constant_atomic_items; length = sizeof(constant_atomic_items); break;
    case 24u: items = constant_physical_items; length = sizeof(constant_physical_items); break;
    case 25u: items = constant_adopted_items; length = sizeof(constant_adopted_items); break;
    case 26u: items = constant_other_items; length = sizeof(constant_other_items); break;
    case 27u: items = conversion_length_items; length = sizeof(conversion_length_items); break;
    case 28u: items = conversion_area_items; length = sizeof(conversion_area_items); break;
    case 29u: items = conversion_volume_items; length = sizeof(conversion_volume_items); break;
    case 30u: items = conversion_mass_items; length = sizeof(conversion_mass_items); break;
    case 31u: items = conversion_speed_items; length = sizeof(conversion_speed_items); break;
    case 32u: items = conversion_pressure_items; length = sizeof(conversion_pressure_items); break;
    case 33u: items = conversion_energy_items; length = sizeof(conversion_energy_items); break;
    case 34u: items = conversion_power_items; length = sizeof(conversion_power_items); break;
    case 35u: items = conversion_temperature_items; length = sizeof(conversion_temperature_items); break;
    default: break;
    }
    if (count != NULL) *count = length;
    return items;
}

static const uint8_t catalog_root_kinds[] = {
    1u, 2u, 3u, 4u, 5u, 6u, 8u, 9u, 14u
};

static bool catalog_root_category_visible(const calculator_ui_t *ui,
                                          uint8_t root_index)
{
    if (root_index == 3u &&
        (!ui->result_valid ||
         (ui->result_format_mask_valid && ui->result_format_mask == 0u)))
        return false;
    if (root_index == 5u &&
        (ui->app == CALCULATOR_UI_APP_EQUATION ||
         ui->app == CALCULATOR_UI_APP_INEQUALITY ||
         ui->app == CALCULATOR_UI_APP_RATIO ||
         ui->app == CALCULATOR_UI_APP_BASE_N))
        return false;
    if (root_index == 7u && !verification_supported_app(ui->app)) return false;
    return true;
}

static uint8_t catalog_root_visible_count(const calculator_ui_t *ui)
{
    uint8_t count = 0u;
    for (uint8_t index = 0u;
         index < sizeof(catalog_root_kinds) / sizeof(catalog_root_kinds[0]);
         ++index) {
        if (catalog_root_category_visible(ui, index)) ++count;
    }
    return count;
}

static uint8_t catalog_root_visible_item(const calculator_ui_t *ui,
                                         uint8_t position)
{
    uint8_t visible = 0u;
    for (uint8_t index = 0u;
         index < sizeof(catalog_root_kinds) / sizeof(catalog_root_kinds[0]);
         ++index) {
        if (!catalog_root_category_visible(ui, index)) continue;
        if (visible++ == position) return index;
    }
    return 0u;
}

uint8_t calculator_ui_catalog_count(uint8_t kind)
{
    static const char *const statistics_tokens[] = {
        "xbar", "sumx", "sumx2", "sumx3", "sumx4", "sigmax", "sigma2x",
        "sx", "s2x", "n", "minx", "q1", "med", "q3", "maxx", "P(",
        "Q(", "R(", "t(", "ybar", "sumy", "sumy2", "sumxy", "sumx2y",
        "sigmay", "sigma2y", "sy", "s2y", "miny", "maxy", "a", "b", "c",
        "r", "yhat(", "xhat(", "xhat1(", "xhat2("
    };
    switch (kind) {
    case 0u: return 9u;
    case 1u: return 6u;
    case 2u: return 6u;
    case 3u: return 9u;
    case 4u: return (uint8_t)(sizeof(calculator_format_labels) / sizeof(calculator_format_labels[0]));
    case 5u: return 9u;
    case 6u: return 4u;
    case 7u: return 4u;
    case 8u: return 10u;
    case 9u: return 8u;
    case 10u: return (uint8_t)(sizeof(statistics_tokens) / sizeof(statistics_tokens[0]));
    case 11u: return 10u;
    case 12u: return 3u;
    case 13u: return 12u;
    case 14u: return (uint8_t)(sizeof(engineering_symbol_labels) /
                               sizeof(engineering_symbol_labels[0]));
    case CALCULATOR_UI_CATALOG_COMPLEX: return CALCULATOR_UI_COMPLEX_CATALOG_ROWS;
    case 15u: case 16u: case 17u: case 18u: case 19u: case 20u: {
        uint8_t count;
        (void)function_catalog_group(kind, &count);
        return count;
    }
    case 21u: case 22u: case 23u: case 24u: case 25u: case 26u:
    case 27u: case 28u: case 29u: case 30u: case 31u: case 32u:
    case 33u: case 34u: case 35u: {
        uint8_t count;
        (void)value_catalog_group(kind, &count);
        return count;
    }
    default: return 0u;
    }
}

const char *calculator_ui_catalog_label(uint8_t kind, uint8_t index)
{
    static const char *const root[] = {"函数", "科学常数", "单位换算", "结果格式", "变量", "f(x) / g(x)", "多语句/赋值", "运算验证", "工程符号"};
    static const char *const function_categories[] = {
        "函数与分析", "概率", "算术运算", "角度/坐标转换/六十进制",
        "双曲线/三角函数", "其他"
    };
    static const char *const constant_categories[] = {
        "通用常数", "电磁常数", "原子与核常数", "物理与化学常数",
        "采用值", "其他"
    };
    static const char *const conversion_categories[] = {
        "长度", "面积", "体积", "质量", "速度", "压强", "能量", "功率", "温度"
    };
    static const char *const statements[] = {":", "->A", "->B", "->C", "->D", "->E", "->F", "->X", "->Y", "->Z"};
    static const char *const verification[] = {"运算验证开启", "运算验证关闭", "=", "!=", "<", "<=", ">", ">="};
    static const char *const functions[] = {"Define f(x): current input", "Define g(x): current input", "f(", "g("};
    static const char *const variables[] = {"A", "B", "C", "D", "E", "F", "x", "y", "z"};
    static const char *const variable_actions[] = {"调用", "赋值", "编辑", "清空"};
    static const char *const statistics_labels[] = {
        "x平均值", "Σx", "Σx^2", "Σx^3", "Σx^4", "σx", "σ2x", "sx", "s2x",
        "n", "min(x)", "Q1", "Med", "Q3", "max(x)", "P(t)", "Q(t)", "R(t)",
        "t(x)", "y平均值", "Σy", "Σy^2", "Σxy", "Σx^2y", "σy", "σ2y", "sy",
        "s2y", "min(y)", "max(y)", "a", "b", "c", "r", "y估值(", "x估值(",
        "x1估值(", "x2估值("
    };
    static const char *const vector_labels[] = {
        "VctA", "VctB", "VctC", "VctD", "VctAns",
        "数量积(", "向量积(", "向量夹角(", "单位向量(", "向量模长("
    };
    static const char *const complex_labels[] = {"辐角", "共轭", "实部提取", "虚部提取"};
    static const char *const tool_labels[] = {
        "撤消", "运算验证开/关", "化简 自动/手动"
    };
    static const char *const base_labels[] = {
        "BIN", "OCT", "DEC", "HEX", "位运算", "进制前缀",
        "A", "B", "C", "D", "E", "F"
    };
    if (kind >= 15u && kind <= 20u) {
        if (index >= sizeof(calculator_function_catalog) /
                     sizeof(calculator_function_catalog[0])) return "";
    } else if (kind >= 21u && kind <= 26u) {
        if (index >= sizeof(calculator_constant_labels) /
                     sizeof(calculator_constant_labels[0])) return "";
    } else if (kind >= 27u && kind <= 35u) {
        if (index >= sizeof(calculator_conversion_labels) /
                     sizeof(calculator_conversion_labels[0])) return "";
    } else if (index >= calculator_ui_catalog_count(kind)) return "";
    switch (kind) {
    case 0u: return root[index];
    case 1u: return function_categories[index];
    case 2u: return constant_categories[index];
    case 3u: return conversion_categories[index];
    case 4u: return calculator_format_labels[index];
    case 5u: return variables[index];
    case 6u: return functions[index];
    case 7u: return variable_actions[index];
    case 8u: return statements[index];
    case 9u: return verification[index];
    case 10u: return statistics_labels[index];
    case 11u: return vector_labels[index];
    case 12u: return tool_labels[index];
    case 13u: return base_labels[index];
    case 14u: return engineering_symbol_labels[index];
    case CALCULATOR_UI_CATALOG_COMPLEX: return complex_labels[index];
    case 15u: case 16u: case 17u: case 18u: case 19u: case 20u: {
        return index < sizeof(calculator_function_catalog) /
                        sizeof(calculator_function_catalog[0]) ?
               calculator_function_catalog[index].label : "";
    }
    case 21u: case 22u: case 23u: case 24u: case 25u: case 26u:
        return index < sizeof(calculator_constant_labels) /
                        sizeof(calculator_constant_labels[0]) ?
               calculator_constant_labels[index] : "";
    case 27u: case 28u: case 29u: case 30u: case 31u: case 32u:
    case 33u: case 34u: case 35u:
        return index < sizeof(calculator_conversion_labels) /
                        sizeof(calculator_conversion_labels[0]) ?
               calculator_conversion_labels[index] : "";
    default: return "";
    }
}

const char *calculator_ui_catalog_label_language(uint8_t kind, uint8_t index,
                                                  bool english)
{
    static const char *const function_categories_en[] = {
        "Functions & Analysis", "Probability", "Arithmetic",
        "Angle / Coordinates / DMS", "Hyperbolic / Trig", "Other"
    };
    static const char *const constant_categories_en[] = {
        "General Constants", "Electromagnetic", "Atomic & Nuclear",
        "Physical & Chemical", "Adopted Values", "Other"
    };
    static const char *const conversion_categories_en[] = {
        "Length", "Area", "Volume", "Mass", "Speed", "Pressure",
        "Energy", "Power", "Temperature"
    };
    static const char *const function_labels_cn[] = {
        "sin", "cos", "tan", "asin", "acos", "atan", "sinh", "cosh", "tanh",
        "asinh", "acosh", "atanh", "sqrt", "cbrt", "n次根", "带底对数", "log10",
        "ln", "exp", "绝对值", "GCD", "LCM", "整数部分", "向下取整", "小数部分",
        "求余数", "nPr", "nCr", "阶乘", "随机数", "随机整数", "Rnd", "Pol(x,y)",
        "Rec(r,theta)", "积分", "微分", "求和", "求积", "共轭", "辐角", "实部", "虚部",
        "度", "弧度", "百分度", "带分数", "度分秒", "取余", "分数化简", "百分号"
    };
    static const char *const constant_labels_cn[] = {
        "h", "hbar", "c", "epsilon0", "mu0", "Z0", "G", "lP", "tP",
        "muN", "muB", "e", "Phi0", "G0", "KJ", "RK", "mp", "mn", "me",
        "m_mu", "a0", "alpha", "re", "lambdaC", "gamma_p", "lambdaCp", "lambdaCn",
        "Rinf", "mu_p", "mu_e", "mu_n", "mu_mu", "m_tau", "mu", "F", "NA", "k",
        "Vm", "R", "c1", "c2", "sigma", "gn", "atm", "RK-90", "KJ-90", "t"
    };
    static const char *const function_register_cn[] = {
        "用当前输入定义 f(x)", "用当前输入定义 g(x)", "f(", "g("
    };
    if (english) {
        if (kind == 1u && index < sizeof(function_categories_en) /
                                   sizeof(function_categories_en[0]))
            return function_categories_en[index];
        if (kind == 2u && index < sizeof(constant_categories_en) /
                                   sizeof(constant_categories_en[0]))
            return constant_categories_en[index];
        if (kind == 3u && index < sizeof(conversion_categories_en) /
                                   sizeof(conversion_categories_en[0]))
            return conversion_categories_en[index];
        return calculator_ui_catalog_label(kind, index);
    }
    if (kind >= 15u && kind <= 20u) {
        if (index < sizeof(function_labels_cn) / sizeof(function_labels_cn[0]))
            return function_labels_cn[index];
    }
    if (kind >= 21u && kind <= 26u &&
        index < sizeof(constant_labels_cn) / sizeof(constant_labels_cn[0]))
        return constant_labels_cn[index];
    if (kind == 6u && index < sizeof(function_register_cn) / sizeof(function_register_cn[0]))
        return function_register_cn[index];
    if (kind >= 27u && kind <= 35u) {
        if (index == 38u) return "°F -> °C";
        if (index == 39u) return "°C -> °F";
    }
    return calculator_ui_catalog_label(kind, index);
}

uint8_t calculator_ui_catalog_visible_count(const calculator_ui_t *ui)
{
    if (ui->app == CALCULATOR_UI_APP_BASE_N &&
        (ui->catalog_kind == 0u || ui->catalog_kind == 1u ||
         ui->catalog_kind == 2u || ui->catalog_kind == 3u ||
         (ui->catalog_kind >= 15u && ui->catalog_kind <= 35u)))
        return 0u;
    if (ui->catalog_kind == 0u)
        return catalog_root_visible_count(ui);
    if (ui->catalog_kind == 9u && !verification_supported_app(ui->app))
        return 0u;
    if (ui->catalog_kind == 6u &&
        (ui->app == CALCULATOR_UI_APP_EQUATION ||
         ui->app == CALCULATOR_UI_APP_INEQUALITY ||
         ui->app == CALCULATOR_UI_APP_RATIO ||
         ui->app == CALCULATOR_UI_APP_BASE_N))
        return 0u;
    if (ui->catalog_kind == 4u) {
        uint16_t mask;
        uint8_t count = 0u;
        if (!ui->result_valid) return 0u;
        mask = ui->result_format_mask_valid ? ui->result_format_mask : 0u;
        for (uint8_t selection = 0u; selection <= 8u; ++selection)
            if ((mask & (uint16_t)(1u << selection)) != 0u) ++count;
        return count;
    }
    if (ui->catalog_kind == 10u) return 38u;
    if (ui->catalog_kind == 11u) return 10u;
    if (ui->catalog_kind == 12u) {
        uint8_t count = ui->undo_valid ? 1u : 0u;
        if (verification_supported_app(ui->app)) ++count;
        if (ui->app == CALCULATOR_UI_APP_CALCULATE) ++count;
        return count;
    }
    if (ui->catalog_kind == 13u)
        return ui->base == 16u || base_prefix_before_cursor(ui) == 16u ?
            12u : 6u;
    if (ui->catalog_kind == 14u) return 11u;
    if (ui->catalog_kind >= 15u && ui->catalog_kind <= 20u) {
        uint8_t count = calculator_ui_catalog_count(ui->catalog_kind);
        if (ui->catalog_kind == 15u && !ui->fraction_simplification_manual &&
            count != 0u) --count;
        return count;
    }
    return calculator_ui_catalog_count(ui->catalog_kind);
}

uint8_t calculator_ui_catalog_item(const calculator_ui_t *ui, uint8_t position)
{
    if (ui->catalog_kind == 12u) {
        uint8_t visible = 0u;
        if (ui->undo_valid && visible++ == position) return 0u;
        if (verification_supported_app(ui->app) && visible++ == position) return 1u;
        if (ui->app == CALCULATOR_UI_APP_CALCULATE && visible++ == position) return 2u;
        return 0u;
    }
    if (ui->catalog_kind >= 15u && ui->catalog_kind <= 20u) {
        uint8_t count;
        const uint8_t *items = function_catalog_group(ui->catalog_kind, &count);
        if (ui->catalog_kind == 15u && !ui->fraction_simplification_manual) {
            uint8_t visible = 0u;
            for (uint8_t index = 0u; index < count; ++index) {
                if (items[index] == 48u) continue;
                if (visible++ == position) return items[index];
            }
            return 0u;
        }
        return position < count ? items[position] : 0u;
    }
    if (ui->catalog_kind >= 21u && ui->catalog_kind <= 35u) {
        uint8_t count;
        const uint8_t *items = value_catalog_group(ui->catalog_kind, &count);
        return position < count ? items[position] : 0u;
    }
    if (ui->catalog_kind == 0u) {
        return catalog_root_visible_item(ui, position);
    }
    if (ui->catalog_kind == 12u &&
        !verification_supported_app(ui->app) && position >= 1u)
        return (uint8_t)(position + 1u);
    if (ui->catalog_kind == 4u) {
        static const uint8_t order[] = {0u,1u,5u,2u,3u,8u,4u,6u,7u};
        uint16_t mask = ui->result_format_mask_valid ?
                        ui->result_format_mask : 0u;
        uint8_t visible = 0u;
        for (uint8_t index = 0u; index < sizeof(order); ++index) {
            if ((mask & (uint16_t)(1u << order[index])) == 0u) continue;
            if (visible == position) return order[index];
            ++visible;
        }
        return 0u;
    }
    return position;
}

void calculator_ui_open_catalog(calculator_ui_t *ui, uint8_t kind)
{
    uint8_t previous_kind = ui->catalog_kind;
    uint8_t previous_index = ui->catalog_index;
    ui->memory_key_mode = 0u;
    /* A catalog page always holds at least one row.  Nothing is shown when a
       category is empty for the current app/result, so opening it would land on
       a blank body with a 1/0 counter; the key is handled as a no-op instead.
       The invariant lives here, not at the call sites that pick a category. */
    ui->catalog_kind = kind;
    ui->catalog_index = 0u;
    if (calculator_ui_catalog_visible_count(ui) == 0u) {
        ui->catalog_kind = previous_kind;
        ui->catalog_index = previous_index;
        consume_modifiers(ui);
        return;
    }
    if (ui->screen != CALCULATOR_UI_SCREEN_CATALOG)
        ui->catalog_return_screen = ui->screen;
    ui->screen = CALCULATOR_UI_SCREEN_CATALOG;
    consume_modifiers(ui);
    if (kind == 5u) set_action(ui, CALCULATOR_UI_ACTION_OPEN_OPTIONS);
}

static void catalog_insert_function(calculator_ui_t *ui, const char *text)
{
    char value[64];
    size_t length = strlen(text);
    unsigned arguments = 1u;
    unsigned index;
    size_t used;
    if (length == 0u || text[length - 1u] != '(') {
        (void)insert_text(ui, text);
        return;
    }
    if (strcmp(text, "int(") == 0 || strcmp(text, "sum(") == 0 ||
        strcmp(text, "prod(") == 0 || strcmp(text, "mix(") == 0 ||
        strcmp(text, "dms(") == 0) arguments = 3u;
    else if (strcmp(text, "root(") == 0 || strcmp(text, "logbase(") == 0 ||
             strcmp(text, "GCD(") == 0 || strcmp(text, "LCM(") == 0 ||
             strcmp(text, "mod(") == 0 || strcmp(text, "Pol(") == 0 ||
             strcmp(text, "Rec(") == 0 || strcmp(text, "RanInt(") == 0 ||
             strcmp(text, "d/dx(") == 0 || strcmp(text, "DotP(") == 0 ||
             strcmp(text, "CrossP(") == 0 || strcmp(text, "AngleV(") == 0)
        arguments = 2u;
    else if (strcmp(text, "yhat(") == 0 || strcmp(text, "xhat(") == 0 ||
             strcmp(text, "xhat1(") == 0 || strcmp(text, "xhat2(") == 0 ||
             strcmp(text, "P(") == 0 || strcmp(text, "Q(") == 0 ||
             strcmp(text, "R(") == 0 || strcmp(text, "t(") == 0) arguments = 1u;
    strcpy(value, text);
    used = length;
    for (index = 0u; index < arguments; ++index) {
        if (index != 0u) value[used++] = ',';
        value[used++] = CALCULATOR_FORMULA_GROUP_OPEN;
        value[used++] = CALCULATOR_FORMULA_GROUP_CLOSE;
    }
    value[used++] = ')';
    value[used] = '\0';
    (void)insert_template(ui, value, (uint16_t)(length + 1u));
}

static void insert_dms(calculator_ui_t *ui)
{
    uint16_t start;
    size_t length=strlen(ui->expression);
    char updated[CALCULATOR_UI_EXPRESSION_CAPACITY];
    uint16_t position=ui->cursor;
    if (position < length && ui->expression[position] == CALCULATOR_FORMULA_GROUP_CLOSE) {
        if (position+2u < length && ui->expression[position+1u] == ',' && ui->expression[position+2u] == CALCULATOR_FORMULA_GROUP_OPEN) {
            ui->cursor=(uint16_t)(position+3u); return;
        }
        if (position+1u < length && ui->expression[position+1u] == ')') { ui->cursor=(uint16_t)(position+2u); return; }
    }
    if (!operand_start_before(ui->expression,ui->cursor,&start)) { catalog_insert_function(ui,"dms("); return; }
    if (length+11u >= sizeof(updated)) { calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_INPUT_FULL); return; }
    copy_expression(ui->history_draft,ui->expression); ui->undo_cursor=ui->cursor; ui->undo_valid=true;
    memcpy(updated,ui->expression,start);
    memcpy(updated+start,"dms(",4u);
    memcpy(updated+start+4u,ui->expression+start,ui->cursor-start);
    memcpy(updated+ui->cursor+4u,",\x1e\x1f,\x1e\x1f)",7u);
    memcpy(updated+ui->cursor+11u,ui->expression+ui->cursor,length-ui->cursor+1u);
    copy_expression(ui->expression,updated);
    ui->cursor=(uint16_t)(position+6u);
    clear_result(ui);
}

static void handle_catalog_key(calculator_ui_t *ui, uint8_t row, uint8_t column)
{
    uint8_t count = calculator_ui_catalog_visible_count(ui);
    uint8_t page_rows = ui->catalog_kind == CALCULATOR_UI_CATALOG_COMPLEX ?
        CALCULATOR_UI_COMPLEX_CATALOG_ROWS : CALCULATOR_UI_CATALOG_PAGE_ROWS;
    uint8_t page = (uint8_t)(ui->catalog_index / page_rows * page_rows);
    uint8_t digit = 0u;
    if (ui->catalog_kind == 5u && ui->memory_key_mode != 0u) {
        uint8_t letter = d991_ui_nav_alpha_letter(row, column);
        if (letter == 'y') letter = 'Y';
        if (letter != 0u && strchr("ABCDEFXYZM", letter) != NULL) {
            calculator_ui_action_t action = ui->memory_key_mode == 1u ?
                CALCULATOR_UI_ACTION_MEMORY_STORE : CALCULATOR_UI_ACTION_MEMORY_RECALL;
            ui->memory_letter = (char)letter;
            ui->memory_key_mode = 0u;
            ui->screen = ui->catalog_return_screen;
            set_action(ui, action);
            consume_modifiers(ui);
            return;
        }
    }
    if (row == 0u && column == 4u) {
        if (ui->matrix_store_pending) ui->screen = ui->matrix_store_return_screen;
        ui->matrix_store_pending = false;
        open_menu(ui);
        return;
    }
    if (row == 5u && column == 4u) {
        calculator_ui_screen_t return_screen = ui->matrix_store_return_screen;
        bool restore_matrix_screen = ui->matrix_store_pending;
        ui->matrix_store_pending = false;
        if (ui->catalog_kind == 13u) {
            ui->base_options = false;
            ui->screen = CALCULATOR_UI_SCREEN_CALCULATE;
            return;
        }
        ui->screen = restore_matrix_screen ? return_screen :
                     ui->catalog_return_screen;
        return;
    }
    if (count == 0u) { ui->screen = CALCULATOR_UI_SCREEN_CALCULATE; return; }
    if (row == 0u && column == 2u) {
        if (ui->catalog_kind == 13u) {
            ui->base_options = false;
            ui->screen = CALCULATOR_UI_SCREEN_CALCULATE;
        } else if (ui->catalog_kind == 4u ||
                   ui->catalog_kind == CALCULATOR_UI_CATALOG_COMPLEX) {
            ui->screen = ui->catalog_return_screen;
        } else if (ui->catalog_kind >= 15u && ui->catalog_kind <= 20u) {
            calculator_ui_open_catalog(ui, 1u);
        } else if (ui->catalog_kind >= 21u && ui->catalog_kind <= 26u) {
            calculator_ui_open_catalog(ui, 2u);
        } else if (ui->catalog_kind >= 27u && ui->catalog_kind <= 35u) {
            calculator_ui_open_catalog(ui, 3u);
        } else if (ui->catalog_kind != 0u) calculator_ui_open_catalog(ui, 0u);
        else ui->screen = CALCULATOR_UI_SCREEN_CALCULATE;
        return;
    }
    if (row == 0u && column == 3u) {
        if (ui->catalog_index > 0u) --ui->catalog_index;
        return;
    }
    if (row == 1u && column == 2u) {
        if (ui->catalog_index + 1u < count) ++ui->catalog_index;
        return;
    }
    if (row == 1u && column == 3u) {
        ui->catalog_index = (uint8_t)(ui->catalog_index +
            CALCULATOR_UI_CATALOG_PAGE_ROWS < count ?
            ui->catalog_index + CALCULATOR_UI_CATALOG_PAGE_ROWS : count - 1u);
        return;
    }
    if (row == 7u && column <= 2u) digit = (uint8_t)(column + 1u);
    if (row == 6u && column == 0u) digit = 4u;
    if (digit != 0u) {
        if (page + digit > count) return;
        ui->catalog_index = (uint8_t)(page + digit - 1u);
    } else if (row != 8u || column != 4u) return;
    if (ui->catalog_kind == 0u) {
        uint8_t root_item = calculator_ui_catalog_item(ui, ui->catalog_index);
        if (root_item <
                sizeof(catalog_root_kinds) / sizeof(catalog_root_kinds[0]))
            calculator_ui_open_catalog(ui,
                catalog_root_kinds[root_item]);
        return;
    }
    if (ui->catalog_kind == 1u) {
        calculator_ui_open_catalog(ui, (uint8_t)(15u + ui->catalog_index));
        return;
    }
    if (ui->catalog_kind == 2u) {
        calculator_ui_open_catalog(ui, (uint8_t)(21u + ui->catalog_index));
        return;
    }
    if (ui->catalog_kind == 3u) {
        calculator_ui_open_catalog(ui, (uint8_t)(27u + ui->catalog_index));
        return;
    }
    if (ui->catalog_kind == 13u) {
        static const uint8_t bases[4] = {2u, 8u, 10u, 16u};
        if (ui->catalog_index < 4u) {
            ui->base = bases[ui->catalog_index];
            set_action(ui, CALCULATOR_UI_ACTION_BASE_CHANGED);
        } else if (ui->catalog_index < 6u) {
            ui->base_options_page = (uint8_t)(ui->catalog_index - 4u);
            ui->base_options = true;
        } else if (ui->base == 16u || base_prefix_before_cursor(ui) == 16u) {
            char digit[2] = {(char)('A' + ui->catalog_index - 6u), '\0'};
            (void)insert_text(ui, digit);
        }
        ui->screen = CALCULATOR_UI_SCREEN_CALCULATE;
        consume_modifiers(ui);
        return;
    }
    if (ui->catalog_kind == 12u) {
        uint8_t tool_item = calculator_ui_catalog_item(ui, ui->catalog_index);
        if (tool_item == 0u) {
            if (ui->undo_valid) {
                copy_expression(ui->expression, ui->history_draft);
                ui->cursor = ui->undo_cursor;
                ui->undo_valid = false;
                clear_result(ui);
            }
        } else if (tool_item == 1u) {
            set_verification_enabled(ui, !ui->verify_enabled);
        } else if (tool_item == 2u) {
            ui->fraction_simplification_manual =
                !ui->fraction_simplification_manual;
            set_action(ui, CALCULATOR_UI_ACTION_SETUP_CHANGED);
        }
        ui->screen = ui->catalog_return_screen;
        consume_modifiers(ui);
        return;
    }
    if (ui->catalog_kind == 9u && ui->catalog_index < 2u) {
        set_verification_enabled(ui, ui->catalog_index == 0u);
        ui->screen = ui->catalog_return_screen;
        consume_modifiers(ui);
        return;
    }
    ui->screen = ui->catalog_return_screen;
    if (ui->catalog_kind >= 15u && ui->catalog_kind <= 20u) {
        uint8_t function_item = calculator_ui_catalog_item(ui, ui->catalog_index);
        const char *text = calculator_function_catalog[function_item].text;
        if (strcmp(text, "Simp") == 0 && ui->result_valid && ui->replay_valid) {
            copy_expression(ui->expression, ui->replay_expression);
            ui->cursor = (uint16_t)strlen(ui->expression);
            ui->result_valid = false;
        }
        /* 与 SHIFT 快捷键同路：以 '(' 结尾的函数建参数槽模板（多参函数带逗号槽），
           其余（nPr/!/Simp 等）原样插入。此前 insert_text 插裸 "Pol(" 无槽，
           导致目录调用的多参函数无法填参（差异#4b）。 */
        catalog_insert_function(ui, text);
    } else if (ui->catalog_kind >= 21u && ui->catalog_kind <= 26u) {
        uint8_t constant_item = calculator_ui_catalog_item(ui, ui->catalog_index);
        char text[16];
        (void)snprintf(text, sizeof(text), "const(%u)", (unsigned)constant_item + 1u);
        (void)insert_text(ui, text);
    } else if (ui->catalog_kind >= 27u && ui->catalog_kind <= 35u) {
        uint8_t conversion_item = calculator_ui_catalog_item(ui, ui->catalog_index);
        char text[CALCULATOR_UI_EXPRESSION_CAPACITY];
        char converted[CALCULATOR_UI_EXPRESSION_CAPACITY];
        int written;
        if (ui->expression[0] != '\0' && !ui->result_valid &&
            calculator_formula_export_expression(ui->expression, converted, sizeof(converted))) {
            written = snprintf(text, sizeof(text), "conv(%s,%u)", converted, (unsigned)conversion_item + 1u);
            if (written > 0 && (size_t)written < sizeof(text)) {
                copy_expression(ui->expression, text);
                ui->cursor = (uint16_t)strlen(text);
                clear_result(ui);
            } else calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_FORMULA_TOO_LONG);
        } else if (ui->result_valid) {
            (void)snprintf(text, sizeof(text), "conv(Ans,%u)", (unsigned)conversion_item + 1u);
            (void)insert_text(ui, text);
        } else {
            (void)snprintf(text, sizeof(text), "conv(\x1e\x1f,%u)", (unsigned)conversion_item + 1u);
            (void)insert_template(ui, text, 6u);
        }
    } else if (ui->catalog_kind == 4u) {
        ui->format_selection = calculator_ui_catalog_item(ui,ui->catalog_index);
        set_action(ui, CALCULATOR_UI_ACTION_FORMAT_RESULT);
    } else if (ui->catalog_kind == 5u) {
        static const char names[] = "ABCDEFXYZ";
        ui->memory_letter = names[ui->catalog_index];
        calculator_ui_open_catalog(ui,7u);
    } else if (ui->catalog_kind == 6u) {
        if (ui->catalog_index < 2u) set_action(ui, CALCULATOR_UI_ACTION_FUNCTION_DEFINE);
        else catalog_insert_function(ui, ui->catalog_index == 2u ? "f(" : "g(");
    } else if (ui->catalog_kind == 7u) {
        if (ui->catalog_index == 0u) {
            char text[2] = {ui->memory_letter,'\0'};
            ui->matrix_store_pending = false;
            (void)insert_text(ui,text);
        } else {
            if (ui->catalog_index != 1u) ui->matrix_store_pending = false;
            set_action(ui,ui->catalog_index == 1u ? CALCULATOR_UI_ACTION_MEMORY_STORE :
                       ui->catalog_index == 2u ? CALCULATOR_UI_ACTION_MEMORY_EDIT :
                                                 CALCULATOR_UI_ACTION_MEMORY_CLEAR);
        }
    } else if (ui->catalog_kind == 8u) {
        (void)insert_text(ui,calculator_ui_catalog_label(8u,ui->catalog_index));
    } else if (ui->catalog_kind == 9u) {
        if (ui->catalog_index >= 2u) {
            const char *relation = calculator_ui_catalog_label(9u,
                                                               ui->catalog_index);
            char right_operand[CALCULATOR_UI_EXPRESSION_CAPACITY];
            if (ui->verify_enabled && ui->result_valid &&
                verification_right_operand(ui->expression, right_operand,
                                           sizeof(right_operand))) {
                copy_expression(ui->expression, right_operand);
                ui->cursor = (uint16_t)strlen(ui->expression);
                clear_result(ui);
            }
            (void)insert_text(ui, relation);
        }
    } else if (ui->catalog_kind == 10u) {
        static const char *const tokens[] = {
            "xbar", "sumx", "sumx2", "sumx3", "sumx4", "sigmax", "sigma2x",
            "sx", "s2x", "n", "minx", "q1", "med", "q3", "maxx", "P(",
            "Q(", "R(", "t(", "ybar", "sumy", "sumy2", "sumxy", "sumx2y",
            "sigmay", "sigma2y", "sy", "s2y", "miny", "maxy", "a", "b", "c",
            "r", "yhat(", "xhat(", "xhat1(", "xhat2("
        };
        const char *token = tokens[ui->catalog_index];
        if (token[strlen(token) - 1u] == '(') catalog_insert_function(ui, token);
        else (void)insert_text(ui, token);
    } else if (ui->catalog_kind == 11u) {
        static const char *const tokens[] = {
            "VctA", "VctB", "VctC", "VctD", "VctAns",
            "DotP(", "CrossP(", "AngleV(", "UnitV(", "Abs("
        };
        const char *token = tokens[ui->catalog_index];
        if (token[strlen(token) - 1u] == '(') catalog_insert_function(ui, token);
        else (void)insert_text(ui, token);
    } else if (ui->catalog_kind == 14u) {
        (void)insert_text(ui, engineering_symbol_tokens[ui->catalog_index]);
    } else if (ui->catalog_kind == CALCULATOR_UI_CATALOG_COMPLEX) {
        static const char *const tokens[] = {"arg(", "conj(", "Re(", "Im("};
        catalog_insert_function(ui, tokens[ui->catalog_index]);
    }
}

static const char *primary_for_key(uint8_t row, uint8_t column)
{
    static const char *const primary[9][6] = {
        {NULL, NULL, NULL, NULL, NULL, NULL},
        {NULL, NULL, NULL, NULL, "int(", "x"},
        {"a/b", "sqrt(", "^2", "^", "logbase(", "ln("},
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

static uint8_t base_prefix_before_cursor(const calculator_ui_t *ui)
{
    size_t start;
    size_t cursor;
    if (ui == NULL) return 0u;
    cursor = ui->cursor;
    if (cursor > CALCULATOR_UI_EXPRESSION_CAPACITY - 1u) return 0u;
    start = cursor;
    while (start != 0u) {
        char value = ui->expression[start - 1u];
        if (!((value >= '0' && value <= '9') ||
              (value >= 'A' && value <= 'Z') ||
              (value >= 'a' && value <= 'z'))) break;
        --start;
    }
    if (start >= cursor) return 0u;
    switch (ui->expression[start]) {
    case 'd': return 10u;
    case 'h': return 16u;
    case 'b': return 2u;
    case 'o': return 8u;
    default: return 0u;
    }
}

static void select_app(calculator_ui_t *ui)
{
    uint32_t next_app = ui->menu_index;
    if (ui->screen == CALCULATOR_UI_SCREEN_MENU) {
        menu_keep_visible(ui);
        ui->expression[0] = '\0';
        ui->cursor = 0u;
        ui->statement_offset = 0u;
        ui->direct_solve = false;
        ui->calc_substitution = false;
        ui->calc_variable_mask = 0u;
        ui->matrix_options = false;
    }
    ui->statement_running = false;
    ui->undo_valid = false;
    ui->app = next_app;
    ui->verify_enabled = verification_supported_app(next_app) &&
        calculator_ui_verification_state(ui, next_app);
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
    if (ui->shift && row == 4u && column == 3u) { *value = ','; return true; }
    if (matrix_key_character(row, column, value)) return true;
    if (!ui->shift && row == 1u && column == 5u) { *value = 'x'; return true; }
    if (!ui->shift && row == 2u && column == 3u) { *value = '^'; return true; }
    if (!ui->shift) {
        if (row == 6u && column == 3u) *value = '*';
        else if (row == 6u && column == 4u) *value = '/';
        else if (row == 7u && column == 3u) *value = '+';
        else if (row == 7u && column == 4u) *value = '-';
        else if (row == 4u && column == 2u) *value = '(';
        else if (row == 4u && column == 3u) *value = ')';
        else return false;
        return true;
    }
    mapped = ui->shift ? shift_for_key(row, column) : NULL;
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

static void advanced_append(calculator_ui_t *ui, const char *value,
                            size_t value_length)
{
    char *field = ui->advanced_fields[ui->advanced_field];
    size_t length;
    if (advanced_has_operation(ui->app) &&
        ui->advanced_field + 1u == ui->advanced_field_count) return;
    length = strlen(field);
    if (length + value_length >= CALCULATOR_UI_ADVANCED_FIELD_CAPACITY) return;
    if (value_length == 1u && value[0] >= '0' && value[0] <= '9' &&
        length == 1u && field[0] == '0') length = 0u;
    memcpy(field + length, value, value_length);
    field[length + value_length] = '\0';
}

/* Make `field` the focused field and keep it inside the rendered window.  The
   renderer draws CALCULATOR_UI_ADVANCED_ROWS bands, so any code that jumps to a
   field goes through here instead of assigning advanced_scroll directly. */
static void advanced_focus(calculator_ui_t *ui, uint8_t field)
{
    ui->advanced_field = field;
    if (field < ui->advanced_scroll) {
        ui->advanced_scroll = field;
    } else if (field >= ui->advanced_scroll + CALCULATOR_UI_ADVANCED_ROWS) {
        ui->advanced_scroll =
            (uint8_t)(field - (CALCULATOR_UI_ADVANCED_ROWS - 1u));
    }
}

/* Number of lines in a result block; the result pages draw at most
   CALCULATOR_UI_RESULT_ROWS of them, so scrolling may stop once the last page
   is full instead of leaving the body blank. */
static uint8_t result_line_count(const char *text)
{
    uint8_t lines = 1u;
    if (text == NULL) return 0u;
    for (; *text != '\0'; ++text) {
        if (*text == '\n' && lines < 255u) ++lines;
    }
    return lines;
}

static void advanced_move_field(calculator_ui_t *ui, int8_t direction)
{
    int16_t target = (int16_t)ui->advanced_field + direction;
    if (target < 0 || target >= ui->advanced_field_count) return;
    advanced_focus(ui, (uint8_t)target);
}

static uint8_t advanced_operation_count(uint32_t app)
{
    if (app == CALCULATOR_UI_APP_VECTOR) return 7u;
    if (app == CALCULATOR_UI_APP_STATISTICS) return 9u;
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

/* `54 AC` is the only "cancel / one level up" key after option C removed
   BACK; the page handlers call this instead of re-implementing the parent
   table. */
static void handle_back_key(calculator_ui_t *ui);

static void table_confirm_range_value(char *value)
{
    size_t sign = value[0] == '-' ? 1u : 0u;
    if (value[sign] == '.' && value[sign + 1u] != '\0') {
        size_t length = strlen(value);
        if (length + 1u < CALCULATOR_UI_ADVANCED_FIELD_CAPACITY) {
            memmove(value + sign + 1u, value + sign, length - sign + 1u);
            value[sign] = '0';
        }
    }
}

static size_t table_formula_boundary(const char *field, size_t length, size_t cursor, bool right)
{
    if (right) {
        if (cursor < length) ++cursor;
        while (cursor < length && ((unsigned char)field[cursor] & 0xc0u) == 0x80u) ++cursor;
    } else if (cursor != 0u) {
        --cursor;
        while (cursor != 0u && ((unsigned char)field[cursor] & 0xc0u) == 0x80u) --cursor;
    }
    return cursor;
}

static void table_insert_formula(calculator_ui_t *ui, char *field, const char *text, size_t count)
{
    size_t length = strlen(field);
    size_t cursor = ui->cursor > length ? length : ui->cursor;
    if (length + count >= CALCULATOR_UI_ADVANCED_FIELD_CAPACITY) return;
    memmove(field + cursor + count, field + cursor, length - cursor + 1u);
    memcpy(field + cursor, text, count);
    ui->cursor = (uint16_t)(cursor + count);
}

static void handle_table_entry_key(calculator_ui_t *ui, uint8_t row, uint8_t column)
{
    uint8_t first_function = ui->table_type == 2u ? 1u : 0u;
    bool range = ui->advanced_field >= 2u;
    char *field = ui->advanced_fields[ui->advanced_field];
    char value;
    if (row == 5u && column == 4u) {
        if (range && ui->table_range_editing) {
            ui->table_range_editing = false;
            ui->table_range_value_editing = false;
            ui->screen = CALCULATOR_UI_SCREEN_ADVANCED_RESULT;
        } else if (ui->advanced_field > first_function) {
            ui->advanced_field = first_function;
            ui->cursor = 0u;
            ui->table_range_value_editing = false;
            calculator_ui_clear_message(ui);
        } else if (*field != '\0') {
            *field = '\0';
            ui->cursor = 0u;
            calculator_ui_clear_message(ui);
        } else {
            open_menu(ui);
        }
    } else if (row == 8u && column == 4u) {
        if (range && ui->table_range_value_editing) table_confirm_range_value(field);
        if (!range && *field == '\0' && ui->advanced_field == first_function) {
            calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_INCOMPLETE_FORMULA);
        } else if (ui->advanced_field == 4u) {
            if (ui->table_range_value_editing) {
                ui->table_range_value_editing = false;
                calculator_ui_clear_message(ui);
            } else {
                set_action(ui, CALCULATOR_UI_ACTION_ADVANCED_EVALUATE);
            }
        } else {
            ui->advanced_field += (!range && ui->table_type == 0u) ? 2u : 1u;
            ui->cursor = 0u;
            ui->table_range_value_editing = false;
            calculator_ui_clear_message(ui);
        }
    } else if (range) {
        if (row == 0u && column == 3u && ui->advanced_field > 2u) {
            if (ui->table_range_value_editing) table_confirm_range_value(field);
            --ui->advanced_field;
            ui->table_range_value_editing = false;
        } else if (row == 1u && column == 2u && ui->advanced_field < 4u) {
            if (ui->table_range_value_editing) table_confirm_range_value(field);
            ++ui->advanced_field;
            ui->table_range_value_editing = false;
        } else if (row == 5u && column == 3u) {
            advanced_delete(ui);
            ui->table_range_value_editing = true;
        } else {
            if (row == 7u && column >= 3u) value = column == 3u ? '+' : '-';
            else if (!matrix_key_character(row, column, &value)) return;
            if (!ui->table_range_value_editing) {
                char replacement[CALCULATOR_UI_ADVANCED_FIELD_CAPACITY] = "";
                if (numeric_text_append(replacement, sizeof(replacement), value)) {
                    advanced_copy_field(ui, ui->advanced_field, replacement);
                    ui->table_range_value_editing = true;
                }
            } else {
                (void)numeric_text_append(field, CALCULATOR_UI_ADVANCED_FIELD_CAPACITY, value);
            }
            calculator_ui_clear_message(ui);
        }
    } else if ((row == 0u && column == 2u) || (row == 1u && column == 3u)) {
        size_t length = strlen(field);
        size_t cursor = ui->cursor > length ? length : ui->cursor;
        ui->cursor = (uint16_t)table_formula_boundary(field, length, cursor, row == 1u);
    } else if (row == 5u && column == 3u) {
        size_t length = strlen(field);
        size_t cursor = ui->cursor > length ? length : ui->cursor;
        size_t start = table_formula_boundary(field, length, cursor, false);
        memmove(field + start, field + cursor, length - cursor + 1u);
        ui->cursor = (uint16_t)start;
        calculator_ui_clear_message(ui);
    } else {
        const char *text = NULL;
        if (!ui->shift && row == 2u && column == 0u) text = "/";
        else if (row == 2u && column >= 1u)
            text = ui->shift ? shift_for_key(row, column) : primary_for_key(row, column);
        else if (row == 3u && column >= 3u)
            text = ui->shift ? shift_for_key(row, column) : primary_for_key(row, column);
        if (text != NULL) table_insert_formula(ui, field, text, strlen(text));
        else if (advanced_key_character(ui, row, column, &value))
            table_insert_formula(ui, field, &value, 1u);
        calculator_ui_clear_message(ui);
    }
    consume_modifiers(ui);
}

static void handle_advanced_key(calculator_ui_t *ui, uint8_t row,
                                uint8_t column)
{
    char value;
    bool operation_field = advanced_has_operation(ui->app) &&
                           ui->advanced_field + 1u == ui->advanced_field_count;
    if (ui->app == CALCULATOR_UI_APP_EQUATION &&
        ui->advanced_operation == 2u) {
        if (row == 0u && column == 4u) {
            open_menu(ui);
        } else if (row == 0u && column == 3u) {
            ui->advanced_field = 0u;
        } else if (row == 1u && column == 2u) {
            ui->advanced_field = 1u;
        } else if (row == 5u && column == 4u) {
            if (ui->advanced_field != 0u) {
                /* Execute is the selected field: AC leaves the page. */
                handle_back_key(ui);
            } else if (ui->advanced_fields[0][0] != '\0') {
                ui->advanced_fields[0][0] = '\0';
            } else {
                handle_back_key(ui);
            }
        } else if (row == 5u && column == 3u) {
            if (ui->advanced_field == 0u) advanced_delete(ui);
        } else if (row == 8u && column == 4u &&
                   ui->advanced_field == 1u) {
            set_action(ui, CALCULATOR_UI_ACTION_EQUATION_SOLVE_EXECUTE);
        } else if (matrix_key_character(row, column, &value) &&
                   ui->advanced_field == 0u &&
                   ((value >= '0' && value <= '9') ||
                    (value == '.' && strchr(ui->advanced_fields[0], '.') == NULL &&
                     strchr(ui->advanced_fields[0], 'E') == NULL) ||
                    (value == 'E' && ui->advanced_fields[0][0] != '\0' &&
                     strchr(ui->advanced_fields[0], 'E') == NULL) ||
                    (value == '-' &&
                     (ui->advanced_fields[0][0] == '\0' ||
                      ui->advanced_fields[0][strlen(ui->advanced_fields[0]) - 1u] == 'E')))) {
            advanced_append(ui, &value, 1u);
        }
        ui->shift = false;
        return;
    }
    if (row == 5u && column == 4u) {
        if (ui->advanced_fields[ui->advanced_field][0] != '\0') {
            ui->advanced_fields[ui->advanced_field][0] = '\0';
            ui->advanced_result[0] = '\0';
            ui->advanced_result_valid = false;
        } else {
            /* Nothing left to clear: AC leaves the page (option C). */
            handle_back_key(ui);
        }
        ui->shift = false;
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
        advanced_append(ui, &value, 1u);
    }
    ui->shift = false;
}

static void move_menu_vertical(calculator_ui_t *ui, bool down)
{
    uint32_t row_start = (ui->menu_index / 4u) * 4u;
    uint32_t column = ui->menu_index % 4u;
    uint32_t target_row;
    uint32_t target_count;

    if (down) {
        target_row = row_start + 4u;
        if (target_row >= cw_menu_item_count(ui)) return;
    } else {
        if (row_start == 0u) return;
        target_row = row_start - 4u;
    }
    target_count = cw_menu_item_count(ui) - target_row;
    if (target_count > 4u) target_count = 4u;
    if (column >= target_count) column = target_count - 1u;
    ui->menu_index = target_row + column;
    menu_keep_visible(ui);
}

static void open_menu(calculator_ui_t *ui)
{
    /* HOME clears the calculation history on the supported CW applications. */
    if (history_supported_app(ui)) {
        ui->history_count = 0u;
        ui->history_position = 0u;
        ui->history_draft_valid = false;
        ui->history_draft_is_latest = false;
        ui->replay_valid = false;
    }
    /* MENU pressed outside the menu remembers where to return; inside the
       menu the return target stays untouched. */
    if (ui->screen != CALCULATOR_UI_SCREEN_MENU) {
        ui->menu_return_screen = ui->screen;
    }
    if (ui->menu_index >= cw_menu_item_count(ui))
        ui->menu_index = 0u;
    menu_keep_visible(ui);
    ui->screen = CALCULATOR_UI_SCREEN_MENU;
}

/* Mapping lives in the Rust crate d991-ui-nav (one table, host-testable);
   this is only the C name for it.  The enum values are mirrored there. */
extern uint8_t d991_ui_nav_semantic_key(uint8_t row, uint8_t column,
                                        uint8_t shift, uint8_t alpha);
extern uint8_t d991_ui_nav_overlay_to_close(uint8_t mask);
extern uint32_t d991_ui_nav_static_parent(uint32_t screen);

calculator_ui_semantic_key_t calculator_ui_semantic_key(
    uint8_t row, uint8_t column, bool shift, bool alpha)
{
    return (calculator_ui_semantic_key_t)d991_ui_nav_semantic_key(
        row, column, shift ? 1u : 0u, alpha ? 1u : 0u);
}

static uint32_t cw_menu_item_count(const calculator_ui_t *ui)
{
    if (ui == NULL || ui->app_count < CALCULATOR_UI_BUILTIN_APP_COUNT)
        return CALCULATOR_UI_BUILTIN_APP_COUNT;
    return CALCULATOR_UI_BUILTIN_APP_COUNT;
}

/* Keep the launcher window (rows 0-1 at page 0, then sliding one row) until
   the cursor steps outside the displayed entries; only then move the page. */
static void menu_keep_visible(calculator_ui_t *ui)
{
    uint32_t first = ui->menu_page * 4u;
    uint32_t item_count = cw_menu_item_count(ui);
    if (item_count > 8u && first + 8u > item_count) {
        first = ((item_count - 1u) / 4u - 1u) * 4u;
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
    if (row == 0u && column == 2u && ui->menu_index > 0u) {
        --ui->menu_index;
        menu_keep_visible(ui);
    } else if (row == 1u && column == 3u &&
               ui->menu_index + 1u < cw_menu_item_count(ui)) {
        ++ui->menu_index;
        menu_keep_visible(ui);
    } else if (row == 0u && column == 3u) {
        move_menu_vertical(ui, false);
    } else if (row == 1u && column == 2u) {
        move_menu_vertical(ui, true);
    } else if (row == 8u && column == 4u) {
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
    } else if ((row == 8u && column == 0u) || (row == 3u && column == 0u)) {
        ui->menu_index = CALCULATOR_UI_APP_RATIO;
        select_app(ui);
    } else if (row == 5u && column == 4u) {
        /* AC returns to wherever HOME was pressed from. */
        handle_back_key(ui);
    }
}

static uint8_t d991_tools_item_count(const calculator_ui_t *ui)
{
    (void)ui;
    return 3u;
}

static void handle_d991_tools_key(calculator_ui_t *ui, uint8_t row,
                                  uint8_t column)
{
    uint8_t count = d991_tools_item_count(ui);
    if (ui->benchmark_state != 0u) {
        if ((row == 0u || row == 5u) && column == 4u)
            ui->benchmark_state = 0u;
        else if (row == 8u && column == 4u)
            set_action(ui, CALCULATOR_UI_ACTION_BENCHMARK);
        return;
    }
    if (calculator_ui_d991_tool_index(ui) >= count)
        calculator_ui_set_d991_tool_index(ui, (uint8_t)(count - 1u));
    if ((row == 0u && column == 3u) && calculator_ui_d991_tool_index(ui) > 0u) {
        calculator_ui_set_d991_tool_index(ui,
            (uint8_t)(calculator_ui_d991_tool_index(ui) - 1u));
        return;
    }
    if (row == 1u && column == 2u &&
        calculator_ui_d991_tool_index(ui) + 1u < count) {
        calculator_ui_set_d991_tool_index(ui,
            (uint8_t)(calculator_ui_d991_tool_index(ui) + 1u));
        return;
    }
    if ((row == 0u || row == 5u) && column == 4u) {
        /* AC leaves through the generic back policy; the Rust page table
         * gives D991_TOOLS its static parent (SETUP). */
        handle_back_key(ui);
        return;
    }
    if (row != 8u || column != 4u) return;
    if (calculator_ui_d991_tool_index(ui) == 0u) {
        ui->storage_return_screen = CALCULATOR_UI_SCREEN_D991_TOOLS;
        ui->screen = CALCULATOR_UI_SCREEN_STORAGE;
        ui->storage_index = 0u;
        ui->storage_confirm = false;
        set_action(ui, CALCULATOR_UI_ACTION_STORAGE_REFRESH);
    } else if (calculator_ui_d991_tool_index(ui) == 1u) {
        ui->setup_group = CALCULATOR_UI_SETUP_GROUP_LEGACY;
        ui->setup_index = CALCULATOR_UI_SETUP_FREQUENCY_INDEX;
        ui->setup_return_screen = CALCULATOR_UI_SCREEN_D991_TOOLS;
        ui->frequency_field = 0u;
        format_small_uint(ui->idle_frequency_mhz, ui->frequency_input,
                          sizeof(ui->frequency_input));
        ui->frequency_editing = false;
        ui->screen = CALCULATOR_UI_SCREEN_SETUP_DETAIL;
    } else {
        ui->benchmark_state = 1u;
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
    if (value < 16u && value != 4u) return false;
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
    if (ui->frequency_field == 2u) return &ui->quiet_frequency_mhz;
    return ui->frequency_field == 0u ? &ui->idle_frequency_mhz :
                                       &ui->compute_frequency_mhz;
}

static uint8_t frequency_current_value(const calculator_ui_t *ui)
{
    if (ui == NULL) return 0u;
    if (ui->frequency_field == 2u) return ui->quiet_frequency_mhz;
    return ui->frequency_field == 0u ? ui->idle_frequency_mhz :
                                       ui->compute_frequency_mhz;
}

uint8_t calculator_ui_setup_setting_index(const calculator_ui_t *ui,
                                          uint8_t item)
{
    static const uint8_t calculation_items[] = {
        0u, 1u, 2u, 3u, 4u, CALCULATOR_UI_SETUP_COMPLEX_RESULT_INDEX,
        CALCULATOR_UI_SETUP_DECIMAL_POINT_INDEX, 5u
    };
    static const uint8_t system_items[] = {
        CALCULATOR_UI_SETUP_CONTRAST_INDEX,
        CALCULATOR_UI_SETUP_LANGUAGE_INDEX,
        CALCULATOR_UI_SETUP_MULTILINE_FONT_INDEX,
        CALCULATOR_UI_SETUP_FORMULA_FONT_INDEX,
        CALCULATOR_UI_SETUP_TOOLS_INDEX
    };
    if (ui == NULL) return item;
    if (ui->setup_group == CALCULATOR_UI_SETUP_GROUP_CALC &&
        item < sizeof(calculation_items)) return calculation_items[item];
    if (ui->setup_group == CALCULATOR_UI_SETUP_GROUP_SYSTEM) {
        if (item < sizeof(system_items)) return system_items[item];
    }
    return item;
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
    uint8_t setting = calculator_ui_setup_setting_index(ui, ui->setup_index);
    switch (setting) {
    case 0u:
        ui->output = (calculator_ui_output_t)((ui->output + (direction > 0 ? 1u : 3u)) % 4u);
        /* The CW clears history when the Input/Output setting changes. */
        ui->history_count = 0u;
        ui->history_position = 0u;
        ui->history_draft_valid = false;
        ui->history_draft_is_latest = false;
        ui->replay_valid = false;
        break;
    case 1u:
        ui->angle = (calculator_ui_angle_t)((ui->angle + (direction > 0 ? 1u : 2u)) % 3u);
        break;
    case 2u:
        /* Preserve persisted 0..18; append Fix 0, Sci 0 (=10 sig figs), Norm 2. */
        ui->number_format = (uint8_t)((ui->number_format + (direction > 0 ? 1u : 21u)) % 22u);
        break;
    case 3u:
        ui->engineering_symbols = !ui->engineering_symbols;
        break;
    case 4u:
        ui->fraction_format ^= 1u;
        break;
    case 5u:
        ui->digit_separator = !ui->digit_separator;
        break;
    case CALCULATOR_UI_SETUP_DECIMAL_POINT_INDEX:
        ui->decimal_comma = !ui->decimal_comma;
        break;
    case CALCULATOR_UI_SETUP_CONTRAST_INDEX:
        if (direction > 0) {
            if (ui->contrast < 63u) ++ui->contrast;
        } else {
            if (ui->contrast > 0u) --ui->contrast;
        }
        break;
    case CALCULATOR_UI_SETUP_STORAGE_INDEX:
        ui->storage_return_screen = ui->screen;
        ui->screen = CALCULATOR_UI_SCREEN_STORAGE;
        ui->storage_index = 0u;
        ui->storage_confirm = false;
        set_action(ui, CALCULATOR_UI_ACTION_STORAGE_REFRESH);
        return;
    case CALCULATOR_UI_SETUP_FREQUENCY_INDEX:
        /* Custom entry via = only; left/right do not change the clock. */
        return;
    case CALCULATOR_UI_SETUP_RESET_INDEX:
        ui->screen = CALCULATOR_UI_SCREEN_RESET;
        ui->storage_index = 0u;
        ui->storage_confirm = false;
        ui->storage_message[0] = '\0';
        return;
    case CALCULATOR_UI_SETUP_MULTILINE_FONT_INDEX:
        ui->small_multiline_font = !ui->small_multiline_font;
        break;
    case CALCULATOR_UI_SETUP_FORMULA_FONT_INDEX:
        ui->large_formula_font = !ui->large_formula_font;
        break;
    default:
        break;
    }
    set_action(ui, CALCULATOR_UI_ACTION_SETUP_CHANGED);
}

static void enter_setup_item(calculator_ui_t *ui)
{
    uint8_t setting = calculator_ui_setup_setting_index(ui, ui->setup_index);
    if (setting == CALCULATOR_UI_SETUP_LANGUAGE_INDEX) {
        ui->storage_index = calculator_ui_is_english(ui) ? 0u : 1u;
    }
    if (setting == CALCULATOR_UI_SETUP_COMPLEX_RESULT_INDEX) {
        ui->storage_index = calculator_ui_complex_polar(ui) ? 1u : 0u;
    }
    if (setting == CALCULATOR_UI_SETUP_STORAGE_INDEX) {
        ui->storage_return_screen = ui->screen;
        ui->screen = CALCULATOR_UI_SCREEN_STORAGE;
        ui->storage_index = 0u;
        ui->storage_confirm = false;
        set_action(ui, CALCULATOR_UI_ACTION_STORAGE_REFRESH);
        return;
    }
    if (setting == CALCULATOR_UI_SETUP_FREQUENCY_INDEX) {
        ui->frequency_field = 0u;
        format_small_uint(ui->idle_frequency_mhz, ui->frequency_input,
                          sizeof(ui->frequency_input));
        ui->frequency_editing = false;
    }
    if (setting == CALCULATOR_UI_SETUP_RESET_INDEX) {
        ui->screen = CALCULATOR_UI_SCREEN_RESET;
        ui->storage_index = 0u;
        ui->storage_confirm = false;
        ui->storage_message[0] = '\0';
        return;
    }
    if (setting == CALCULATOR_UI_SETUP_TOOLS_INDEX) {
        calculator_ui_set_d991_tool_index(ui, 0u);
        ui->screen = CALCULATOR_UI_SCREEN_D991_TOOLS;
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
    if (direction > 0 && mhz == 4u) {
        mhz = 16u;
    } else if (direction < 0 && mhz == 16u) {
        mhz = 4u;
    } else if (direction > 0) {
        if (mhz < 168u) {
            ++mhz;
        } else {
            return;
        }
    } else {
        if (mhz > 16u) {
            --mhz;
        } else {
            return;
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
    uint8_t setting = calculator_ui_setup_setting_index(ui, ui->setup_index);
    if (ui->setup_group == CALCULATOR_UI_SETUP_GROUP_CALC && setting <= 3u) {
        if (row == 5u && column == 4u) {
            if (setting == 2u && ui->storage_index != 0u) ui->storage_index = 0u;
            else ui->screen = CALCULATOR_UI_SCREEN_SETUP;
            return;
        }
        if (!matrix_key_character(row, column, &digit) || digit < '0' || digit > '9') return;
        uint8_t choice = (uint8_t)(digit - '0');
        if (setting == 0u && choice >= 1u && choice <= 4u) {
            static const calculator_ui_output_t outputs[] = {
                CALCULATOR_UI_OUTPUT_MATH, CALCULATOR_UI_OUTPUT_MATH_DECIMAL,
                CALCULATOR_UI_OUTPUT_LINEAR, CALCULATOR_UI_OUTPUT_LINEAR_DECIMAL
            };
            ui->output = outputs[choice - 1u];
            ui->history_count = ui->history_position = 0u;
            ui->history_draft_valid = ui->history_draft_is_latest = ui->replay_valid = false;
        } else if (setting == 1u && choice >= 1u && choice <= 3u) {
            ui->angle = (calculator_ui_angle_t)(choice - 1u);
        } else if (setting == 2u) {
            if (ui->storage_index == 0u) {
                if (choice >= 1u && choice <= 3u) ui->storage_index = choice;
                return;
            }
            if (ui->storage_index == 1u) ui->number_format = choice == 0u ? 19u : choice;
            else if (ui->storage_index == 2u) ui->number_format = choice == 0u ? 20u : (uint8_t)(choice + 9u);
            else if (choice == 1u || choice == 2u) ui->number_format = choice == 1u ? 0u : 21u;
            else return;
        } else if (setting == 3u && (choice == 1u || choice == 2u)) {
            ui->engineering_symbols = choice == 1u;
        } else return;
        ui->screen = CALCULATOR_UI_SCREEN_SETUP;
        set_action(ui, CALCULATOR_UI_ACTION_SETUP_CHANGED);
        return;
    }
    if (setting == CALCULATOR_UI_SETUP_LANGUAGE_INDEX) {
        if (row == 0u && column == 3u) {
            ui->storage_index = 0u;
        } else if (row == 1u && column == 2u) {
            ui->storage_index = 1u;
        } else if (row == 8u && column == 4u) {
            calculator_ui_set_english(ui, ui->storage_index == 0u);
            ui->screen = CALCULATOR_UI_SCREEN_SETUP;
            set_action(ui, CALCULATOR_UI_ACTION_SETUP_CHANGED);
        } else if ((row == 5u && column == 4u) ||
                   (row == 0u && column == 4u)) {
            ui->screen = CALCULATOR_UI_SCREEN_SETUP;
        }
        return;
    }
    if (setting == CALCULATOR_UI_SETUP_COMPLEX_RESULT_INDEX) {
        if (row == 0u && column == 3u) {
            ui->storage_index = 0u;
        } else if (row == 1u && column == 2u) {
            ui->storage_index = 1u;
        } else if (row == 8u && column == 4u) {
            calculator_ui_set_complex_polar(ui, ui->storage_index == 1u);
            ui->screen = CALCULATOR_UI_SCREEN_SETUP;
            set_action(ui, CALCULATOR_UI_ACTION_SETUP_CHANGED);
        } else if ((row == 5u && column == 4u) ||
                   (row == 0u && column == 4u)) {
            ui->screen = CALCULATOR_UI_SCREEN_SETUP;
        }
        return;
    }
    if (setting == CALCULATOR_UI_SETUP_FORMULA_FONT_INDEX &&
        matrix_key_character(row, column, &digit) && (digit == '1' || digit == '2')) {
        ui->large_formula_font = digit == '2';
        ui->screen = CALCULATOR_UI_SCREEN_SETUP;
        set_action(ui, CALCULATOR_UI_ACTION_SETUP_CHANGED);
        return;
    }
    if (row == 0u && column == 4u) {
        open_menu(ui);
        ui->frequency_editing = false;
        return;
    }
    if (row == 5u && column == 4u) {
        if (setting == CALCULATOR_UI_SETUP_FREQUENCY_INDEX &&
            ui->frequency_editing) {
            ui->frequency_editing = false;
            format_small_uint(frequency_current_value(ui), ui->frequency_input,
                              sizeof(ui->frequency_input));
            return;
        }
        ui->screen = ui->setup_group == CALCULATOR_UI_SETUP_GROUP_LEGACY &&
                     ui->setup_return_screen == CALCULATOR_UI_SCREEN_D991_TOOLS ?
                     CALCULATOR_UI_SCREEN_D991_TOOLS :
                     CALCULATOR_UI_SCREEN_SETUP;
        ui->frequency_editing = false;
        return;
    }
    if (setting == CALCULATOR_UI_SETUP_FREQUENCY_INDEX) {
        if (ui->frequency_editing) {
            handle_setup_frequency_key(ui, row, column);
            return;
        }
        /* Up/down select the scene; left/right step its value. */
        if (row == 0u && column == 3u) {
            if (ui->frequency_field > 0u) --ui->frequency_field;
            format_small_uint(frequency_current_value(ui), ui->frequency_input,
                              sizeof(ui->frequency_input));
            return;
        }
        if (row == 1u && column == 2u) {
            if (ui->frequency_field < 2u) ++ui->frequency_field;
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

static void handle_storage_key(calculator_ui_t *ui, uint8_t row, uint8_t column)
{
    if (row == 0u && column == 3u) {
        if (ui->storage_index > 0u) --ui->storage_index;
        ui->storage_confirm = false;
    } else if (row == 1u && column == 2u) {
        if (ui->storage_index < 2u) ++ui->storage_index;
        ui->storage_confirm = false;
    } else if (row == 5u && column == 4u) {
        if (ui->storage_confirm) {
            ui->storage_confirm = false;
        } else {
            ui->screen = ui->storage_return_screen;
        }
    } else if (row == 0u && column == 4u) {
        ui->screen = ui->storage_return_screen;
        ui->storage_confirm = false;
    } else if (row == 8u && column == 4u) {
        if (ui->storage_index == 2u) {
            ui->screen = ui->storage_return_screen;
        } else if (!ui->storage_present) {
            copy_text(ui->storage_message, sizeof(ui->storage_message), "存储不可用");
        } else if (!ui->storage_confirm) {
            ui->storage_confirm = true;
            copy_text(ui->storage_message, sizeof(ui->storage_message), "再次按=确认");
        } else {
            ui->storage_confirm = false;
            ui->storage_message[0] = '\0';
            calculator_ui_action_t action = ui->storage_index == 0u ?
                CALCULATOR_UI_ACTION_STORAGE_CLEAR_CALCULATOR :
                CALCULATOR_UI_ACTION_STORAGE_CLEAR_ALL;
            set_action(ui, action);
        }
    }
}

static void handle_reset_key(calculator_ui_t *ui, uint8_t row, uint8_t column)
{
    calculator_ui_screen_t return_screen =
        ui->setup_group == CALCULATOR_UI_SETUP_GROUP_RESET ?
        CALCULATOR_UI_SCREEN_SETUP_ROOT : CALCULATOR_UI_SCREEN_SETUP;
    if (row == 0u && column == 3u) {
        if (ui->storage_index > 0u) --ui->storage_index;
        ui->storage_confirm = false;
    } else if (row == 1u && column == 2u) {
        if (ui->storage_index < 2u) ++ui->storage_index;
        ui->storage_confirm = false;
    } else if (row == 5u && column == 4u) {
        if (ui->storage_confirm) {
            ui->storage_confirm = false;
            ui->storage_message[0] = '\0';
        } else {
            ui->screen = return_screen;
        }
    } else if (row == 0u && column == 4u) {
        ui->screen = return_screen;
        ui->storage_confirm = false;
        ui->storage_message[0] = '\0';
    } else if (row == 8u && column == 4u) {
        if (!ui->storage_confirm) {
            ui->storage_confirm = true;
            copy_text(ui->storage_message, sizeof(ui->storage_message), "再次按=确认");
            return;
        }
        ui->storage_confirm = false;
        ui->storage_message[0] = '\0';
        ui->screen = CALCULATOR_UI_SCREEN_MENU;
        ui->menu_index = 0u;
        set_action(ui, ui->storage_index == 0u ?
            CALCULATOR_UI_ACTION_RESET_SETTINGS_DATA :
            ui->storage_index == 1u ? CALCULATOR_UI_ACTION_RESET_VARIABLE_MEMORY :
                                      CALCULATOR_UI_ACTION_RESET_ALL);
    }
}

void calculator_ui_open_setup(calculator_ui_t *ui)
{
    ui->setup_return_screen = ui->screen;
    ui->setup_root_index = 0u;
    /* SETTINGS opens the three-way root directly: 1 calculation settings,
       2 system settings, 3 reset. */
    ui->setup_group = CALCULATOR_UI_SETUP_GROUP_LEGACY;
    ui->setup_index = 0u;
    ui->setup_scroll = 0u;
    ui->screen = CALCULATOR_UI_SCREEN_SETUP_ROOT;
    consume_modifiers(ui);
}

static void enter_setup_root_item(calculator_ui_t *ui)
{
    if (ui->setup_root_index == 0u) {
        ui->setup_group = CALCULATOR_UI_SETUP_GROUP_CALC;
        ui->setup_index = 0u;
        ui->setup_scroll = 0u;
        ui->screen = CALCULATOR_UI_SCREEN_SETUP;
    } else if (ui->setup_root_index == 1u) {
        ui->setup_group = CALCULATOR_UI_SETUP_GROUP_SYSTEM;
        ui->setup_index = 0u;
        ui->setup_scroll = 0u;
        ui->screen = CALCULATOR_UI_SCREEN_SETUP;
    } else {
        ui->setup_group = CALCULATOR_UI_SETUP_GROUP_RESET;
        ui->storage_index = 0u;
        ui->storage_confirm = false;
        ui->storage_message[0] = '\0';
        ui->screen = CALCULATOR_UI_SCREEN_RESET;
    }
}

static void handle_setup_root_key(calculator_ui_t *ui, uint8_t row,
                                  uint8_t column)
{
    if (row == 0u && column == 3u && ui->setup_root_index > 0u) {
        --ui->setup_root_index;
    } else if (row == 1u && column == 2u && ui->setup_root_index < 2u) {
        ++ui->setup_root_index;
    } else if (row == 8u && column == 4u) {
        enter_setup_root_item(ui);
    } else if ((row == 5u && column == 4u) ||
               (row == 0u && column == 4u)) {
        ui->screen = ui->setup_return_screen;
    } else {
        char digit;
        if (matrix_key_character(row, column, &digit) &&
            digit >= '1' && digit <= '3') {
            ui->setup_root_index = (uint8_t)(digit - '1');
            enter_setup_root_item(ui);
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
        ui->screen = ui->setup_group == CALCULATOR_UI_SETUP_GROUP_LEGACY ?
                     CALCULATOR_UI_SCREEN_CALCULATE :
                     CALCULATOR_UI_SCREEN_SETUP_ROOT;
    } else if (row == 0u && column == 4u) {
        open_menu(ui);
    } else {
        char digit;
        if (matrix_key_character(row, column, &digit) &&
            digit >= '0' && digit <= '9') {
            uint8_t index = ui->setup_group == CALCULATOR_UI_SETUP_GROUP_LEGACY &&
                            digit == '0' ? CALCULATOR_UI_SETUP_FREQUENCY_INDEX :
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
    if ((row == 5u || row == 7u) && column <= 2u) target = column;
    else if (row == 6u && column == 0u) target = 3u;
    else if (row == 8u && column == 4u) target = ui->matrix_target;
    if (target < 4u) {
        ui->matrix_target = target;
        if (ui->matrix_copy_mode) {
            set_action(ui, CALCULATOR_UI_ACTION_MATRIX_COPY_TO_TARGET);
        } else if (ui->array_target_action == CALCULATOR_UI_ARRAY_EDIT) {
            uint8_t size = ui->matrix_target_dimensions[target];
            if (size == 0u) {
                calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_NO_STORABLE_VALUE);
                return;
            }
            ui->matrix_new_mode = false;
            ui->matrix_rows = (uint8_t)(size >> 4u);
            ui->matrix_columns = (uint8_t)(size & 0xfu);
            ui->matrix_row = ui->matrix_column = 0u;
            ui->matrix_view_row_start = ui->matrix_view_column_start = 0u;
            ui->screen = CALCULATOR_UI_SCREEN_MATRIX_EDITOR;
            set_action(ui, CALCULATOR_UI_ACTION_MATRIX_DIMENSIONS_COMMIT);
        } else if (ui->array_target_action == CALCULATOR_UI_ARRAY_MANAGE &&
                   ui->matrix_target_dimensions[target] != 0u) {
            ui->matrix_target_option = 0u;
            ui->screen = CALCULATOR_UI_SCREEN_MATRIX_TARGET_OPTIONS;
        } else {
            ui->matrix_new_mode = true;
            ui->matrix_rows = 2u;
            ui->matrix_columns = 2u;
            ui->matrix_dimension_field = 0u;
            ui->screen = CALCULATOR_UI_SCREEN_MATRIX_DIMENSIONS;
            clear_result(ui);
            set_action(ui, CALCULATOR_UI_ACTION_MATRIX_TARGET_SELECTED);
        }
    } else if ((row == 0u && column == 4u) ||
               (row == 5u && column == 4u)) {
        ui->screen = CALCULATOR_UI_SCREEN_CALCULATE;
        ui->matrix_copy_mode = false;
        ui->matrix_new_mode = false;
    }
}

static void handle_matrix_target_options_key(calculator_ui_t *ui, uint8_t row,
                                             uint8_t column)
{
    uint8_t selection = row == 7u && column <= 2u ? (uint8_t)(column + 1u) :
                        row == 6u && column == 0u ? 4u : 0u;
    if (row == 0u && column == 2u && (ui->matrix_target_option & 1u) != 0u) {
        --ui->matrix_target_option;
    } else if (row == 1u && column == 3u &&
               (ui->matrix_target_option & 1u) == 0u) {
        ++ui->matrix_target_option;
    } else if (row == 0u && column == 3u && ui->matrix_target_option >= 2u) {
        ui->matrix_target_option = (uint8_t)(ui->matrix_target_option - 2u);
    } else if (row == 1u && column == 2u && ui->matrix_target_option < 2u) {
        ui->matrix_target_option = (uint8_t)(ui->matrix_target_option + 2u);
    } else if (selection != 0u) {
        ui->matrix_target_option = (uint8_t)(selection - 1u);
    }
    if ((row == 8u && column == 4u) || selection != 0u) {
        if (ui->matrix_target_option == 0u) {
            ui->matrix_new_mode = true;
            ui->matrix_rows = 2u;
            ui->matrix_columns = 2u;
            ui->matrix_dimension_field = 0u;
            ui->screen = CALCULATOR_UI_SCREEN_MATRIX_DIMENSIONS;
        } else if (ui->matrix_target_option == 1u) {
            ui->matrix_new_mode = false;
            ui->matrix_rows = (uint8_t)(ui->matrix_target_dimensions[ui->matrix_target] >> 4);
            ui->matrix_columns = (uint8_t)(ui->matrix_target_dimensions[ui->matrix_target] & 0x0fu);
            ui->matrix_dimension_field = 0u;
            ui->screen = CALCULATOR_UI_SCREEN_MATRIX_DIMENSIONS;
        } else if (ui->matrix_target_option == 2u) {
            ui->matrix_new_mode = false;
            ui->screen = CALCULATOR_UI_SCREEN_MATRIX_TARGET;
            set_action(ui, CALCULATOR_UI_ACTION_MATRIX_DELETE);
        } else {
            ui->matrix_copy_mode = true;
            ui->matrix_copy_source = ui->matrix_target;
            ui->matrix_target = 0u;
            ui->screen = CALCULATOR_UI_SCREEN_MATRIX_TARGET;
        }
    } else if ((row == 5u && column == 4u) || (row == 0u && column == 4u)) {
        ui->screen = CALCULATOR_UI_SCREEN_MATRIX_TARGET;
    }
}

static void handle_vector_target_key(calculator_ui_t *ui, uint8_t row,
                                     uint8_t column)
{
    uint8_t target = 0xffu;
    if (row == 0u && column == 2u && ui->matrix_target > 0u) --ui->matrix_target;
    else if (row == 1u && column == 3u && ui->matrix_target < 3u) ++ui->matrix_target;
    else if (row == 0u && column == 3u && ui->matrix_target >= 2u)
        ui->matrix_target = (uint8_t)(ui->matrix_target - 2u);
    else if (row == 1u && column == 2u && ui->matrix_target < 2u)
        ui->matrix_target = (uint8_t)(ui->matrix_target + 2u);
    else if ((row == 5u || row == 7u) && column <= 2u) target = column;
    else if (row == 6u && column == 0u) target = 3u;
    else if (row == 8u && column == 4u) target = ui->matrix_target;
    else if (row == 0u && column == 4u) {
        ui->vector_copy_mode = false;
        ui->vector_new_mode = false;
        open_menu(ui);
        return;
    }
    else if (row == 5u && column == 4u) {
        ui->screen = CALCULATOR_UI_SCREEN_CALCULATE;
        ui->vector_copy_mode = false;
        return;
    }
    if (target < 4u) {
        ui->matrix_target = target;
        if (ui->vector_copy_mode) {
            set_action(ui, CALCULATOR_UI_ACTION_VECTOR_COPY_TO_TARGET);
        } else if (ui->array_target_action == CALCULATOR_UI_ARRAY_EDIT) {
            uint8_t size = ui->vector_dimensions[target];
            if (size < 2u || size > 3u) {
                calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_NO_STORABLE_VALUE);
                return;
            }
            ui->vector_new_mode = false;
            ui->matrix_rows = ui->matrix_columns = size;
            ui->matrix_row = ui->matrix_column = 0u;
            ui->screen = CALCULATOR_UI_SCREEN_VECTOR_EDITOR;
            set_action(ui, CALCULATOR_UI_ACTION_VECTOR_DIMENSIONS_COMMIT);
        } else if (ui->array_target_action == CALCULATOR_UI_ARRAY_MANAGE &&
                   ui->vector_dimensions[target] >= 2u &&
                   ui->vector_dimensions[target] <= 3u) {
            ui->vector_target_option = 0u;
            ui->screen = CALCULATOR_UI_SCREEN_VECTOR_TARGET_OPTIONS;
        } else {
            ui->vector_new_mode = true;
            ui->matrix_rows = 2u;
            ui->matrix_columns = 2u;
            ui->screen = CALCULATOR_UI_SCREEN_VECTOR_DIMENSIONS;
            set_action(ui, CALCULATOR_UI_ACTION_VECTOR_TARGET_SELECTED);
        }
    }
}

static void handle_vector_target_options_key(calculator_ui_t *ui, uint8_t row,
                                             uint8_t column)
{
    uint8_t selection = row == 7u && column <= 2u ? (uint8_t)(column + 1u) :
                        row == 6u && column == 0u ? 4u : 0u;
    if (row == 0u && column == 2u && (ui->vector_target_option & 1u) != 0u) {
        --ui->vector_target_option;
    } else if (row == 1u && column == 3u &&
               (ui->vector_target_option & 1u) == 0u) {
        ++ui->vector_target_option;
    } else if (row == 0u && column == 3u && ui->vector_target_option >= 2u) {
        ui->vector_target_option = (uint8_t)(ui->vector_target_option - 2u);
    } else if (row == 1u && column == 2u && ui->vector_target_option < 2u) {
        ui->vector_target_option = (uint8_t)(ui->vector_target_option + 2u);
    } else if (selection != 0u) {
        ui->vector_target_option = (uint8_t)(selection - 1u);
    }
    if ((row == 8u && column == 4u) || selection != 0u) {
        if (ui->vector_target_option == 0u) {
            ui->vector_new_mode = true;
            ui->matrix_rows = 2u;
            ui->matrix_columns = 2u;
            ui->screen = CALCULATOR_UI_SCREEN_VECTOR_DIMENSIONS;
        } else if (ui->vector_target_option == 1u) {
            ui->vector_new_mode = false;
            ui->matrix_rows = ui->vector_dimensions[ui->matrix_target];
            ui->matrix_columns = ui->matrix_rows;
            ui->screen = CALCULATOR_UI_SCREEN_VECTOR_DIMENSIONS;
        } else if (ui->vector_target_option == 2u) {
            ui->vector_new_mode = false;
            ui->screen = CALCULATOR_UI_SCREEN_VECTOR_TARGET;
            set_action(ui, CALCULATOR_UI_ACTION_VECTOR_DELETE);
        } else {
            ui->vector_copy_mode = true;
            ui->vector_copy_source = ui->matrix_target;
            ui->matrix_target = 0u;
            ui->screen = CALCULATOR_UI_SCREEN_VECTOR_TARGET;
        }
    } else if ((row == 5u && column == 4u) || (row == 0u && column == 4u)) {
        ui->screen = CALCULATOR_UI_SCREEN_VECTOR_TARGET;
    }
}

static void handle_vector_dimensions_key(calculator_ui_t *ui, uint8_t row,
                                         uint8_t column)
{
    char value;
    if ((row == 0u && column == 3u) || (row == 1u && column == 2u)) {
        ui->matrix_rows = ui->matrix_rows == 2u ? 3u : 2u;
        ui->matrix_columns = ui->matrix_rows;
    } else if ((row == 8u && column == 4u) ||
               (matrix_key_character(row, column, &value) &&
                (value == '2' || value == '3'))) {
        if (row != 8u) ui->matrix_rows = ui->matrix_columns = (uint8_t)(value - '0');
        ui->matrix_row = 0u;
        ui->matrix_column = 0u;
        ui->screen = CALCULATOR_UI_SCREEN_VECTOR_EDITOR;
        copy_text(ui->matrix_cell_input, sizeof(ui->matrix_cell_input), "0");
        ui->matrix_cell_input_dirty = false;
        set_action(ui, CALCULATOR_UI_ACTION_VECTOR_DIMENSIONS_COMMIT);
    } else if ((row == 5u && column == 4u) || (row == 0u && column == 4u)) {
        ui->screen = CALCULATOR_UI_SCREEN_VECTOR_TARGET;
        ui->vector_new_mode = false;
    }
}

static void vector_move_cell(calculator_ui_t *ui, int8_t column_delta)
{
    int16_t column = (int16_t)ui->matrix_column + column_delta;
    if (column < 0 || column >= ui->matrix_columns) return;
    ui->matrix_cell_commit_pending = true;
    ui->matrix_pending_row_delta = 0;
    ui->matrix_pending_column_delta = column_delta;
    set_action(ui, CALCULATOR_UI_ACTION_VECTOR_CELL_COMMIT);
}

static void resume_answer_calculation(calculator_ui_t *ui, const char *answer,
                                      const char *operation)
{
    copy_expression(ui->expression, answer);
    ui->cursor = (uint16_t)strlen(ui->expression);
    ui->screen = CALCULATOR_UI_SCREEN_CALCULATE;
    clear_result(ui);
    if (operation != NULL) (void)insert_text(ui, operation);
}

static void leave_array_editor(calculator_ui_t *ui)
{
    ui->matrix_cell_commit_pending = false;
    if (ui->matrix_cell_input_dirty) {
        matrix_copy_current_input(ui);
    } else {
        resume_answer_calculation(ui, "", NULL);
    }
}

static void handle_vector_editor_key(calculator_ui_t *ui, uint8_t row,
                                     uint8_t column)
{
    char value;
    if (row == 0u && (column == 2u || column == 3u)) vector_move_cell(ui, -1);
    else if (row == 1u && (column == 2u || column == 3u)) vector_move_cell(ui, 1);
    else if (row == 5u && column == 3u) matrix_delete_input(ui);
    else if (row == 5u && column == 4u) {
        leave_array_editor(ui);
    } else if (row == 4u && column == 0u) {
        if (ui->shift) {
            ui->vector_copy_mode = true;
            ui->vector_copy_source = ui->matrix_target;
            ui->screen = CALCULATOR_UI_SCREEN_VECTOR_TARGET;
            ui->matrix_target = 0u;
            consume_modifiers(ui);
        } else {
            matrix_store_scalar_from_text(ui, ui->matrix_cell_input);
        }
    } else if (row == 0u && column == 4u) open_menu(ui);
    else if (row == 8u && column == 4u)
        set_action(ui, CALCULATOR_UI_ACTION_VECTOR_CELL_COMMIT);
    else if (row == 7u && column == 3u)
        matrix_input_key(ui, '+');
    else if (matrix_key_character(row, column, &value)) {
        matrix_input_key(ui, value);
    }
}

static const char *answer_operator(uint8_t row, uint8_t column)
{
    if (row == 6u && column == 3u) return "*";
    if (row == 6u && column == 4u) return "/";
    if (row == 7u && column == 3u) return "+";
    if (row == 7u && column == 4u) return "-";
    if (row == 2u && column == 3u) return "^";
    return NULL;
}

static void handle_vector_viewer_key(calculator_ui_t *ui, uint8_t row,
                                     uint8_t column)
{
    if (row == 0u && (column == 2u || column == 3u) &&
             ui->matrix_column > 0u) --ui->matrix_column;
    else if (row == 1u && (column == 2u || column == 3u) &&
             ui->matrix_column + 1u < ui->matrix_columns) ++ui->matrix_column;
    else if (row == 8u && column == 4u) {
        if (ui->matrix_view_target == CALCULATOR_UI_MATRIX_ANSWER_TARGET)
            resume_answer_calculation(ui, "VctAns", NULL);
        else ui->screen = CALCULATOR_UI_SCREEN_CALCULATE;
    } else if (ui->matrix_view_target == CALCULATOR_UI_MATRIX_ANSWER_TARGET &&
               answer_operator(row, column) != NULL) {
        resume_answer_calculation(ui, "VctAns", answer_operator(row, column));
    } else if (row == 5u && column == 4u) {
        if (ui->array_target_action != CALCULATOR_UI_ARRAY_MANAGE ||
            ui->matrix_view_target == CALCULATOR_UI_MATRIX_ANSWER_TARGET)
            resume_answer_calculation(ui, "", NULL);
        else ui->screen = CALCULATOR_UI_SCREEN_VECTOR_TARGET;
        ui->array_target_action = CALCULATOR_UI_ARRAY_MANAGE;
    } else if (row == 4u && column == 0u) {
        if (ui->shift) {
            ui->vector_copy_mode = true;
            ui->vector_copy_source = ui->matrix_view_target;
            ui->screen = CALCULATOR_UI_SCREEN_VECTOR_TARGET;
            ui->matrix_target = 0u;
            consume_modifiers(ui);
        } else if (ui->matrix_column < ui->matrix_snapshot_columns) {
            size_t index = (size_t)ui->matrix_row * ui->matrix_snapshot_columns +
                           ui->matrix_column;
            matrix_store_scalar_from_text(ui, ui->matrix_snapshot[index]);
        }
    } else if (row == 0u && column == 4u) open_menu(ui);
}

static void handle_matrix_dimensions_key(calculator_ui_t *ui, uint8_t row,
                                         uint8_t column)
{
    uint8_t *value = ui->matrix_dimension_field == 0u ?
                     &ui->matrix_rows : &ui->matrix_columns;
    char key_value;
    bool confirm = false;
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
    } else if (row == 8u && column == 4u) {
        confirm = ui->matrix_dimension_field != 0u;
        ui->matrix_dimension_field = 1u;
    } else if (matrix_key_character(row, column, &key_value) &&
               key_value >= '0' && key_value <= '9') {
        uint8_t dimension = key_value == '0' ? 10u :
                            (uint8_t)(key_value - '0');
        if (dimension <= CALCULATOR_UI_MATRIX_MAX_SIZE) {
            *value = dimension;
            confirm = ui->matrix_dimension_field != 0u;
            ui->matrix_dimension_field = 1u;
        }
    } else if (row == 5u && column == 4u) {
        ui->screen = CALCULATOR_UI_SCREEN_MATRIX_TARGET;
        ui->matrix_new_mode = false;
    } else if (row == 0u && column == 4u) {
        open_menu(ui);
    }
    if (confirm) {
        ui->matrix_row = 0u;
        ui->matrix_column = 0u;
        ui->matrix_view_row_start = 0u;
        ui->matrix_view_column_start = 0u;
        ui->screen = CALCULATOR_UI_SCREEN_MATRIX_EDITOR;
        copy_text(ui->matrix_cell_input, sizeof(ui->matrix_cell_input), "0");
        ui->matrix_cell_input_dirty = false;
        set_action(ui, CALCULATOR_UI_ACTION_MATRIX_DIMENSIONS_COMMIT);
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
        leave_array_editor(ui);
    } else if (row == 1u && column == 0u) {
        ui->matrix_copy_mode = true;
        ui->matrix_copy_source = ui->matrix_target;
        ui->matrix_target = 0u;
        ui->screen = CALCULATOR_UI_SCREEN_MATRIX_TARGET;
    } else if (row == 4u && column == 0u) {
        matrix_store_scalar_from_text(ui, ui->matrix_cell_input);
    } else if (row == 0u && column == 4u) {
        open_menu(ui);
    } else if (row == 8u && column == 4u) {
        ui->matrix_cell_commit_pending = false;
        set_action(ui, CALCULATOR_UI_ACTION_MATRIX_CELL_COMMIT);
    } else if (row == 7u && column == 3u) {
        matrix_input_key(ui, '+');
    } else if (matrix_key_character(row, column, &value)) {
        matrix_input_key(ui, value);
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
            resume_answer_calculation(ui, "MatAns", NULL);
        }
    } else if (row == 5u && column == 4u) {
        if (ui->array_target_action != CALCULATOR_UI_ARRAY_MANAGE ||
            ui->matrix_view_target == CALCULATOR_UI_MATRIX_ANSWER_TARGET)
            resume_answer_calculation(ui, "", NULL);
        else ui->screen = CALCULATOR_UI_SCREEN_MATRIX_TARGET;
        ui->array_target_action = CALCULATOR_UI_ARRAY_MANAGE;
    } else if (row == 1u && column == 0u) {
        ui->matrix_copy_mode = true;
        ui->matrix_copy_source = ui->matrix_view_target;
        ui->matrix_target = 0u;
        ui->screen = CALCULATOR_UI_SCREEN_MATRIX_TARGET;
    } else if (row == 4u && column == 0u) {
        uint16_t index = (uint16_t)ui->matrix_row * ui->matrix_snapshot_columns +
                         ui->matrix_column;
        if (index < CALCULATOR_UI_MATRIX_CELL_COUNT)
            matrix_store_scalar_from_text(ui, ui->matrix_snapshot[index]);
    } else if (ui->matrix_view_target == CALCULATOR_UI_MATRIX_ANSWER_TARGET &&
               answer_operator(row, column) != NULL) {
        resume_answer_calculation(ui, "MatAns", answer_operator(row, column));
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
    ui->storage_return_screen = CALCULATOR_UI_SCREEN_SETUP;
    ui->app = CALCULATOR_UI_APP_CALCULATE;
    ui->app_count = CALCULATOR_UI_BUILTIN_APP_COUNT;
    ui->angle = CALCULATOR_UI_ANGLE_DEG;
    ui->output = CALCULATOR_UI_OUTPUT_MATH;
    ui->large_formula_font = true;
    ui->frequency_mhz = CALC_DEFAULT_IDLE_MHZ;
    ui->idle_frequency_mhz = CALC_DEFAULT_IDLE_MHZ;
    ui->compute_frequency_mhz = CALC_DEFAULT_COMPUTE_MHZ;
    ui->quiet_frequency_mhz = CALC_DEFAULT_QUIET_MHZ;
    ui->frequency_field = 0u;
    /* Match the contrast level validated by the standalone LCD test image. */
    ui->contrast = 0x25u;
    ui->base = 10u;
    ui->matrix_rows = 2u;
    ui->matrix_columns = 2u;
    ui->statistics_columns = 1u;
    ui->statistics_visible_rows = 3u;
    ui->table_type = 1u;
    copy_text(ui->matrix_cell_input, sizeof(ui->matrix_cell_input), "0");
    ui->cursor_visible = true;
    ui->display_enabled = true;
}

static uint8_t statistics_row_limit(const calculator_ui_t *ui)
{
    return ui->statistics_columns == 1u ? CALCULATOR_UI_CW_STAT_SINGLE_ROWS :
           ui->statistics_columns == 2u ? CALCULATOR_UI_CW_STAT_TWO_COLUMN_ROWS :
                                          CALCULATOR_UI_CW_STAT_THREE_COLUMN_ROWS;
}

static bool numeric_text_append(char *text, size_t capacity, char key)
{
    if (text == NULL || capacity == 0u) return false;
    size_t length = strlen(text);
    bool exponent_seen = strchr(text, 'E') != NULL;
    if (length + 1u >= capacity) return false;
    if (key >= '0' && key <= '9') {
        /* Digits are valid in either mantissa or exponent. */
    } else if (key == 'E') {
        bool mantissa_digit = false;
        if (exponent_seen) return false;
        for (size_t i = 0u; i < length; ++i) {
            if (text[i] >= '0' && text[i] <= '9') {
                mantissa_digit = true;
                break;
            }
        }
        if (!mantissa_digit) return false;
    } else if (key == '.') {
        if (exponent_seen || strchr(text, '.') != NULL)
            return false;
    } else if (key == '-' || key == '+') {
        if (key == '+' && length == 0u) return false;
        if (length != 0u && text[length - 1u] != 'E')
            return false;
    } else {
        return false;
    }
    text[length] = key;
    text[length + 1u] = '\0';
    return true;
}

static void handle_statistics_key(calculator_ui_t *ui, uint8_t row, uint8_t column)
{
    char key;
    if (ui->statistics_action_menu) {
        uint8_t selection = row == 7u && column <= 2u ? (uint8_t)(column + 1u) : 0u;
        if (row == 5u && column == 4u) {
            ui->statistics_action_menu = false;
        } else if (selection == 1u) {
            ui->statistics_action_menu = false;
            set_action(ui, CALCULATOR_UI_ACTION_STATISTICS_SUMMARY);
        } else if (selection == 2u && ui->statistics_paired) {
            ui->statistics_action_menu = false;
            ui->statistics_options = true;
            ui->statistics_options_page = 1u;
        } else if ((selection == 2u && !ui->statistics_paired) ||
                   (selection == 3u && ui->statistics_paired)) {
            ui->statistics_action_menu = false;
            if (ui->statistics_paired) {
                ui->statistics_options = true;
                ui->statistics_options_page = 3u; /* choose model for calculation */
            } else {
                ui->statistics_calculation = true;
                ui->screen = CALCULATOR_UI_SCREEN_CALCULATE;
                ui->expression[0] = '\0';
                ui->cursor = 0u;
                clear_result(ui);
            }
        }
        consume_modifiers(ui);
        return;
    }
    if (ui->statistics_edit_menu) {
        uint8_t selection = row == 7u && column <= 2u ? (uint8_t)(column + 1u) :
                            row == 6u && column == 0u ? 4u : 0u;
        bool cnx = ui->statistics_options_page == CALCULATOR_UI_STATISTICS_OPTIONS_CNX;
        if (cnx && selection == 3u) return;
        if (selection == 1u || selection == 2u || selection == 3u) {
            ui->statistics_edit_menu = false;
            set_action(ui, selection == 1u ? CALCULATOR_UI_ACTION_STATISTICS_INSERT_ROW :
                          selection == 2u && !cnx ? CALCULATOR_UI_ACTION_STATISTICS_DELETE_ROW :
                                            CALCULATOR_UI_ACTION_STATISTICS_RESET_DATA);
        } else if (selection == 4u || (row == 5u && column == 4u)) {
            ui->statistics_edit_menu = false;
        }
        return;
    }
    if (ui->statistics_sort_menu) {
        uint8_t selection = row == 7u && column <= 2u ? (uint8_t)(column + 1u) :
                            row == 6u && column <= 2u ? (uint8_t)(column + 4u) : 0u;
        if (row == 5u && column == 4u) {
            ui->statistics_sort_menu = false;
        } else if (selection >= 1u && selection <= 6u) {
            bool paired_sort = selection == 3u || selection == 4u;
            bool frequency_sort = selection == 5u || selection == 6u;
            if ((paired_sort && !ui->statistics_paired) ||
                (frequency_sort && !ui->statistics_frequency_enabled)) return;
            ui->statistics_sort_kind = (uint8_t)(selection - 1u);
            ui->statistics_sort_menu = false;
            set_action(ui, CALCULATOR_UI_ACTION_STATISTICS_SORT);
        }
        return;
    }
    if (ui->statistics_options) {
        bool selecting_calculation = ui->statistics_options_page >= 3u;
        if (row == 1u && column == 3u) {
            if (ui->statistics_options_page < (selecting_calculation ? 4u : 2u))
                ++ui->statistics_options_page;
            return;
        }
        if (row == 0u && column == 2u) {
            if (ui->statistics_options_page > (selecting_calculation ? 3u : 0u))
                --ui->statistics_options_page;
            return;
        }
        if (ui->statistics_options_page != 0u) {
            uint8_t model = 0u;
            if (ui->statistics_options_page == 1u || ui->statistics_options_page == 3u) {
                model = row == 5u && column <= 2u ? (uint8_t)(column + 1u) :
                        row == 6u && column == 0u ? 4u : 0u;
            } else {
                model = row == 6u && column == 1u ? 5u :
                        row == 6u && column == 2u ? 6u :
                        row == 7u && column == 0u ? 7u : 0u;
            }
            if (row == 5u && column == 4u) {
                ui->statistics_options = false;
                ui->statistics_options_page = 0u;
                if (ui->statistics_calculation)
                    ui->screen = CALCULATOR_UI_SCREEN_CALCULATE;
            } else if (model >= 1u && model <= 7u) {
                ui->advanced_operation = model;
                ui->statistics_regression_type = model;
                ui->statistics_options = false;
                ui->statistics_options_page = 0u;
                if (selecting_calculation) {
                    ui->statistics_calculation = true;
                    ui->screen = CALCULATOR_UI_SCREEN_CALCULATE;
                    ui->expression[0] = '\0';
                    ui->cursor = 0u;
                    clear_result(ui);
                } else {
                    set_action(ui, CALCULATOR_UI_ACTION_STATISTICS_REGRESSION);
                }
            }
            return;
        }
        uint8_t selection = row == 5u && column <= 2u ? (uint8_t)(column + 1u) :
                            row == 6u && column <= 2u ? (uint8_t)(column + 4u) : 0u;
        if (row == 5u && column == 4u) {
            ui->statistics_options = false;
        } else if (selection == 1u || selection == 2u) {
            bool paired = selection == 2u;
            bool changed = paired != ui->statistics_paired;
            ui->statistics_paired = paired;
            ui->statistics_columns = (uint8_t)((paired ? 2u : 1u) +
                                                (ui->statistics_frequency_enabled ? 1u : 0u));
            if (ui->statistics_row >= statistics_row_limit(ui))
                ui->statistics_row = (uint8_t)(statistics_row_limit(ui) - 1u);
            ui->statistics_options = false;
            if (changed) set_action(ui, CALCULATOR_UI_ACTION_STATISTICS_RESET_DATA);
        } else if (selection == 3u) {
            ui->statistics_frequency_enabled = !ui->statistics_frequency_enabled;
            ui->statistics_columns = (uint8_t)((ui->statistics_paired ? 2u : 1u) +
                                                (ui->statistics_frequency_enabled ? 1u : 0u));
            if (ui->statistics_row >= statistics_row_limit(ui))
                ui->statistics_row = (uint8_t)(statistics_row_limit(ui) - 1u);
            ui->statistics_options = false;
            set_action(ui, CALCULATOR_UI_ACTION_STATISTICS_RESET_DATA);
        } else if (selection == 4u) {
            ui->statistics_options = false;
            ui->statistics_edit_menu = true;
        } else if (selection == 5u) {
            ui->statistics_options = false;
            ui->statistics_sort_menu = true;
        } else if (selection == 6u) {
            ui->statistics_options = false;
            set_action(ui, CALCULATOR_UI_ACTION_STATISTICS_RESET_DATA);
        } else if (row == 7u && column == 2u) {
            ui->statistics_options_page = 1u;
        }
        return;
    }
    if (row == 0u && column == 4u) {
        open_menu(ui);
        return;
    }
    if (row == 1u && column == 0u) {
        ui->statistics_calculation = true;
        calculator_ui_open_catalog(ui, 10u);
        return;
    }
    if (row == 1u && column == 1u) {
        ui->statistics_options = true;
        ui->statistics_options_page = 0u;
        return;
    }
    if (row == 0u && column == 2u) {
        if (ui->statistics_column > 0u) {
            if (ui->statistics_cell_input[0] != '\0') {
                ui->statistics_navigation_pending = true;
                ui->statistics_pending_column_delta = -1;
                set_action(ui, CALCULATOR_UI_ACTION_STATISTICS_CELL_COMMIT);
            } else --ui->statistics_column;
        }
        return;
    }
    if (row == 1u && column == 3u) {
        if (ui->statistics_column + 1u < ui->statistics_columns) {
            if (ui->statistics_cell_input[0] != '\0') {
                ui->statistics_navigation_pending = true;
                ui->statistics_pending_column_delta = 1;
                set_action(ui, CALCULATOR_UI_ACTION_STATISTICS_CELL_COMMIT);
            } else ++ui->statistics_column;
        }
        return;
    }
    if (row == 0u && column == 3u) {
        if (ui->statistics_row > 0u) {
            if (ui->statistics_cell_input[0] != '\0') {
                ui->statistics_navigation_pending = true;
                ui->statistics_pending_row_delta = -1;
                set_action(ui, CALCULATOR_UI_ACTION_STATISTICS_CELL_COMMIT);
            } else --ui->statistics_row;
        }
        return;
    }
    if (row == 1u && column == 2u) {
        if (ui->statistics_row + 1u < statistics_row_limit(ui)) {
            if (ui->statistics_cell_input[0] != '\0') {
                ui->statistics_navigation_pending = true;
                ui->statistics_pending_row_delta = 1;
                set_action(ui, CALCULATOR_UI_ACTION_STATISTICS_CELL_COMMIT);
            } else ++ui->statistics_row;
        }
        return;
    }
    if (row == 5u && column == 3u) {
        size_t length = strlen(ui->statistics_cell_input);
        if (length != 0u) ui->statistics_cell_input[length - 1u] = '\0';
        else set_action(ui, CALCULATOR_UI_ACTION_STATISTICS_DELETE_ROW);
        return;
    }
    if (row == 5u && column == 4u) {
        if (ui->statistics_cell_input[0] != '\0') {
            ui->statistics_cell_input[0] = '\0';
            return;
        }
        ui->statistics_calculation = true;
        ui->statistics_action_menu = false;
        ui->statistics_options = false;
        ui->expression[0] = '\0';
        ui->cursor = 0u;
        ui->screen = CALCULATOR_UI_SCREEN_CALCULATE;
        clear_result(ui);
        return;
    }
    if (row == 8u && column == 4u) {
        if (ui->statistics_cell_input[0] != '\0')
            set_action(ui, CALCULATOR_UI_ACTION_STATISTICS_CELL_COMMIT);
        else if (ui->statistics_model != NULL &&
                 ((const calc_statistics_t *)ui->statistics_model)->count != 0u)
            ui->statistics_action_menu = true;
        else calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_NO_STAT_DATA);
        return;
    }
    if (matrix_key_character(row, column, &key))
        (void)numeric_text_append(ui->statistics_cell_input,
                                  sizeof(ui->statistics_cell_input), key);
    else if (row == 7u && column == 3u)
        (void)numeric_text_append(ui->statistics_cell_input,
                                  sizeof(ui->statistics_cell_input), '+');
}

static void handle_statistics_type_key(calculator_ui_t *ui, uint8_t row,
                                       uint8_t column)
{
    char key;
    bool select = row == 8u && column == 4u;
    if (row == 5u && column == 4u) {
        if (ui->statistics_type_in_app) {
            ui->statistics_type_in_app = false;
            ui->screen = ui->statistics_calculation ? CALCULATOR_UI_SCREEN_CALCULATE :
                CALCULATOR_UI_SCREEN_STATISTICS_EDITOR;
        } else open_menu(ui);
    } else if (row == 0u && column == 3u) {
        if (ui->statistics_type_focus > 0u) --ui->statistics_type_focus;
    } else if (row == 1u && column == 2u) {
        if (ui->statistics_type_focus < 7u) ++ui->statistics_type_focus;
    } else if (row == 0u && column == 2u) {
        ui->statistics_type_focus %= 4u;
    } else if (row == 1u && column == 3u) {
        ui->statistics_type_focus |= 4u;
    } else if (matrix_key_character(row, column, &key) && key >= '1' && key <= '4') {
        ui->statistics_type_focus = (uint8_t)((ui->statistics_type_focus & 4u) + key - '1');
        select = true;
    }
    if (select) {
        ui->statistics_regression_type = ui->statistics_type_focus;
        ui->statistics_paired = ui->statistics_type_focus != 0u;
        ui->statistics_type_in_app = false;
        set_action(ui, CALCULATOR_UI_ACTION_STATISTICS_TYPE_SELECTED);
    }
}

static void handle_statistics_cnx_option(calculator_ui_t *ui, uint8_t row, uint8_t column)
{
    char key;
    bool editor = ui->screen == CALCULATOR_UI_SCREEN_STATISTICS_EDITOR;
    if (row == 5u && column == 4u) {
        ui->statistics_options = false;
        return;
    }
    if (!matrix_key_character(row, column, &key)) return;
    if (key == '1') {
        ui->statistics_type_focus = ui->statistics_paired ?
            (ui->statistics_regression_type == 0u ? 1u : ui->statistics_regression_type) : 0u;
        ui->statistics_type_in_app = true;
        ui->screen = CALCULATOR_UI_SCREEN_STATISTICS_TYPE;
    } else if (editor && key == '2') {
        ui->statistics_edit_menu = true;
    } else if (key == (editor ? '3' : '2')) {
        set_action(ui, CALCULATOR_UI_ACTION_STATISTICS_SUMMARY);
    } else if (key == (editor ? '4' : '3') && ui->statistics_paired) {
        ui->advanced_operation = ui->statistics_regression_type;
        set_action(ui, CALCULATOR_UI_ACTION_STATISTICS_REGRESSION);
    } else if (!editor && key == (ui->statistics_paired ? '4' : '3')) {
        ui->screen = CALCULATOR_UI_SCREEN_STATISTICS_EDITOR;
        ui->statistics_calculation = false;
        ui->expression[0] = '\0';
        ui->cursor = 0u;
        clear_result(ui);
    } else return;
    ui->statistics_options = false;
}

static void handle_equation_type_key(calculator_ui_t *ui, uint8_t row,
                                     uint8_t column)
{
    uint8_t last_type = ui->verify_enabled ? 1u : 2u;
    char key;
    if ((row == 0u && column == 4u) ||
        (row == 5u && column == 4u)) {
        open_menu(ui);
    } else if (row == 0u && column == 3u) {
        if (ui->advanced_operation > 0u) --ui->advanced_operation;
    } else if (row == 1u && column == 2u) {
        if (ui->advanced_operation < last_type) ++ui->advanced_operation;
    } else if (row == 8u && column == 4u) {
        set_action(ui, CALCULATOR_UI_ACTION_EQUATION_TYPE_SELECTED);
    } else if (matrix_key_character(row, column, &key) && key >= '1' &&
               key <= '1' + last_type) {
        ui->advanced_operation = (uint8_t)(key - '1');
        set_action(ui, CALCULATOR_UI_ACTION_EQUATION_TYPE_SELECTED);
    }
}

static uint8_t equation_coefficient_rows(const calculator_ui_t *ui)
{
    if (ui->app == CALCULATOR_UI_APP_INEQUALITY ||
        ui->app == CALCULATOR_UI_APP_RATIO ||
        (ui->app == CALCULATOR_UI_APP_EQUATION &&
         ui->advanced_operation == 1u)) return 1u;
    return ui->equation_size;
}

static uint8_t equation_coefficient_columns(const calculator_ui_t *ui)
{
    if (ui->app == CALCULATOR_UI_APP_RATIO) return 4u;
    return (uint8_t)(ui->equation_size + 1u);
}

static uint8_t equation_coefficient_field(const calculator_ui_t *ui,
                                           uint8_t row, uint8_t column)
{
    if (ui->app == CALCULATOR_UI_APP_INEQUALITY) return 0u;
    if (ui->app == CALCULATOR_UI_APP_RATIO) return column;
    return ui->advanced_operation == 1u ? 1u : (uint8_t)(row + 1u);
}

static uint8_t ratio_unknown_column(const calculator_ui_t *ui)
{
    return ui->advanced_operation == 0u ? 2u : 3u;
}

static bool equation_csv_value(const char *source, uint8_t column,
                               char *text, size_t capacity)
{
    const char *start = source;
    const char *end;
    uint8_t current = 0u;
    size_t length;
    if (source == NULL || text == NULL || capacity == 0u) return false;
    while (current < column) {
        start = strchr(start, ',');
        if (start == NULL) return false;
        ++start;
        ++current;
    }
    end = strchr(start, ',');
    length = end == NULL ? strlen(start) : (size_t)(end - start);
    if (length == 0u || length >= capacity) return false;
    memcpy(text, start, length);
    text[length] = '\0';
    return true;
}

bool calculator_ui_equation_coefficient_committed_value(const calculator_ui_t *ui,
    uint8_t row, uint8_t column, char *text, size_t capacity)
{
    uint8_t field;
    if (ui == NULL || row >= equation_coefficient_rows(ui) ||
        column >= equation_coefficient_columns(ui)) return false;
    if (ui->app == CALCULATOR_UI_APP_RATIO) {
        if (column == ratio_unknown_column(ui)) {
            if (text == NULL || capacity == 0u) return false;
            text[0] = '\0';
            return true;
        }
        if (text == NULL || capacity == 0u) return false;
        (void)snprintf(text, capacity, "%s", ui->advanced_fields[column]);
        return true;
    }
    field = equation_coefficient_field(ui, row, column);
    return equation_csv_value(ui->advanced_fields[field], column, text,
                              capacity);
}

bool calculator_ui_equation_coefficient_value(const calculator_ui_t *ui,
    uint8_t row, uint8_t column, char *text, size_t capacity)
{
    if (ui != NULL && ui->equation_coefficient_editing &&
        row == ui->equation_coefficient_row && column == ui->equation_coefficient_column &&
        row < equation_coefficient_rows(ui) && column < equation_coefficient_columns(ui)) {
        if (text == NULL || capacity == 0u) return false;
        (void)snprintf(text, capacity, "%s", ui->equation_coefficient_input);
        return true;
    }
    return calculator_ui_equation_coefficient_committed_value(ui, row, column, text, capacity);
}

static bool equation_csv_set_value(calculator_ui_t *ui, uint8_t row,
                                   uint8_t column, const char *replacement)
{
    char updated[CALCULATOR_UI_ADVANCED_FIELD_CAPACITY];
    char *field;
    const char *source;
    size_t used = 0u;
    uint8_t total = equation_coefficient_columns(ui);
    uint8_t index;
    if (ui == NULL || replacement == NULL ||
        row >= equation_coefficient_rows(ui) || column >= total) return false;
    field = ui->advanced_fields[equation_coefficient_field(ui, row, column)];
    if (ui->app == CALCULATOR_UI_APP_RATIO) {
        if (column == ratio_unknown_column(ui)) return true;
        if (strlen(replacement) >= sizeof(ui->advanced_fields[column]))
            return false;
        (void)snprintf(ui->advanced_fields[column],
            sizeof(ui->advanced_fields[column]), "%s", replacement);
        return true;
    }
    source = field;
    for (index = 0u; index < total; ++index) {
        const char *start = source;
        const char *end;
        size_t length;
        end = strchr(start, ',');
        if (index + 1u < total && end == NULL) return false;
        length = end == NULL ? strlen(start) : (size_t)(end - start);
        if (index == column) {
            length = strlen(replacement);
            start = replacement;
        }
        if (length == 0u || used + length + (index + 1u < total ? 1u : 0u) >=
                            sizeof(updated)) return false;
        memcpy(updated + used, start, length);
        used += length;
        if (index + 1u < total) updated[used++] = ',';
        if (end != NULL) source = end + 1;
    }
    updated[used] = '\0';
    (void)snprintf(field, sizeof(ui->advanced_fields[0]), "%s", updated);
    return true;
}

static bool equation_coefficients_commit(calculator_ui_t *ui)
{
    const char *value = ui->equation_coefficient_input[0] == '\0' ? "0" :
                        ui->equation_coefficient_input;
    if (!equation_csv_set_value(ui, ui->equation_coefficient_row,
            ui->equation_coefficient_column, value)) {
        calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_COEFFICIENT_TOO_LONG);
        return false;
    }
    ui->equation_coefficient_editing = false;
    ui->equation_coefficient_input[0] = '\0';
    return true;
}

static void equation_coefficients_clear(calculator_ui_t *ui)
{
    uint8_t row;
    uint8_t rows = equation_coefficient_rows(ui);
    uint8_t columns = equation_coefficient_columns(ui);
    if (ui->app == CALCULATOR_UI_APP_RATIO) {
        for (row = 0u; row < 4u; ++row)
            (void)snprintf(ui->advanced_fields[row],
                sizeof(ui->advanced_fields[row]), "%s",
                row == ratio_unknown_column(ui) ? "" : "0");
        ui->equation_coefficient_editing = false;
        ui->equation_coefficient_input[0] = '\0';
        return;
    }
    for (row = 0u; row < rows; ++row) {
        uint8_t field = equation_coefficient_field(ui, row, 0u);
        uint8_t column;
        size_t used = 0u;
        for (column = 0u; column < columns; ++column) {
            if (column != 0u && used + 1u < sizeof(ui->advanced_fields[field]))
                ui->advanced_fields[field][used++] = ',';
            if (used + 1u < sizeof(ui->advanced_fields[field]))
                ui->advanced_fields[field][used++] = '0';
        }
        ui->advanced_fields[field][used] = '\0';
    }
    ui->equation_coefficient_editing = false;
    ui->equation_coefficient_input[0] = '\0';
}

/* True when at least one coefficient cell holds something AC could clear:
   a committed value other than the default zero/empty, or an unfinished cell. */
static bool equation_coefficients_dirty(const calculator_ui_t *ui)
{
    uint8_t row;
    uint8_t rows = equation_coefficient_rows(ui);
    uint8_t columns = equation_coefficient_columns(ui);
    if (ui->equation_coefficient_editing &&
        ui->equation_coefficient_input[0] != '\0') return true;
    for (row = 0u; row < rows; ++row) {
        uint8_t column;
        for (column = 0u; column < columns; ++column) {
            char value[24];
            if (!calculator_ui_equation_coefficient_value(ui, row, column,
                                                          value, sizeof(value)))
                return true;
            if (value[0] != '\0' && strcmp(value, "0") != 0) return true;
        }
    }
    return false;
}

static void equation_coefficients_move(calculator_ui_t *ui, int8_t row_step,
                                       int8_t column_step)
{
    int16_t row = (int16_t)ui->equation_coefficient_row + row_step;
    int16_t column = (int16_t)ui->equation_coefficient_column + column_step;
    if (ui->equation_coefficient_editing &&
        !equation_coefficients_commit(ui)) return;
    if (ui->app == CALCULATOR_UI_APP_RATIO && column_step != 0 &&
        column == ratio_unknown_column(ui)) column += column_step;
    if (column < 0) {
        if (row > 0) {
            --row;
            column = (int16_t)equation_coefficient_columns(ui) - 1;
        } else return;
    } else if (column >= equation_coefficient_columns(ui)) {
        if (row + 1 < equation_coefficient_rows(ui)) {
            ++row;
            column = 0;
        } else return;
    }
    if (row < 0 || row >= equation_coefficient_rows(ui)) return;
    ui->equation_coefficient_row = (uint8_t)row;
    ui->equation_coefficient_column = (uint8_t)column;
}

static bool equation_coefficients_at_end(const calculator_ui_t *ui)
{
    if (ui->app == CALCULATOR_UI_APP_RATIO)
        return ui->equation_coefficient_column >=
            (ratio_unknown_column(ui) == 3u ? 2u : 3u);
    return ui->equation_coefficient_row + 1u >=
            equation_coefficient_rows(ui) &&
           ui->equation_coefficient_column + 1u >=
            equation_coefficient_columns(ui);
}

static void handle_equation_size_key(calculator_ui_t *ui, uint8_t row,
                                     uint8_t column)
{
    char key;
    if (row == 0u && column == 4u) {
        open_menu(ui);
    } else if (row == 5u && column == 4u) {
        handle_back_key(ui);
    } else if ((row == 0u && column == 3u) ||
               (row == 0u && column == 2u)) {
        if (ui->equation_size > 2u) --ui->equation_size;
    } else if ((row == 1u && column == 2u) ||
               (row == 1u && column == 3u)) {
        if (ui->equation_size < 4u) ++ui->equation_size;
    } else if (row == 8u && column == 4u) {
        set_action(ui, CALCULATOR_UI_ACTION_EQUATION_SIZE_SELECTED);
    } else if (matrix_key_character(row, column, &key) &&
               key >= '2' && key <= '4') {
        ui->equation_size = (uint8_t)(key - '0');
        set_action(ui, CALCULATOR_UI_ACTION_EQUATION_SIZE_SELECTED);
    }
}

uint8_t calculator_ui_inequality_relation_option(uint8_t item)
{
    static const uint8_t order[] = {CALC_RELATION_GREATER, CALC_RELATION_LESS,
        CALC_RELATION_GREATER_EQUAL, CALC_RELATION_LESS_EQUAL};
    return order[item < 4u ? item : 0u];
}

static void handle_inequality_relation_key(calculator_ui_t *ui,
                                           uint8_t row, uint8_t column)
{
    char key;
    if (row == 0u && column == 4u) {
        open_menu(ui);
    } else if (row == 5u && column == 4u) {
        handle_back_key(ui);
    } else if ((row == 0u && column == 3u) ||
               (row == 0u && column == 2u) ||
               (row == 1u && (column == 2u || column == 3u))) {
        uint8_t item = 0u;
        while (item < 3u && calculator_ui_inequality_relation_option(item) !=
               ui->advanced_operation) ++item;
        if (row == 0u && item > 0u) --item;
        else if (row == 1u && item < 3u) ++item;
        ui->advanced_operation = calculator_ui_inequality_relation_option(item);
    } else if (row == 8u && column == 4u) {
        set_action(ui, CALCULATOR_UI_ACTION_INEQUALITY_RELATION_SELECTED);
    } else if (matrix_key_character(row, column, &key) &&
               key >= '1' && key <= '4') {
        ui->advanced_operation = calculator_ui_inequality_relation_option((uint8_t)(key - '1'));
        set_action(ui, CALCULATOR_UI_ACTION_INEQUALITY_RELATION_SELECTED);
    }
}

static void handle_ratio_type_key(calculator_ui_t *ui, uint8_t row,
                                  uint8_t column)
{
    char key;
    if (row == 0u && column == 4u) {
        open_menu(ui);
    } else if (row == 5u && column == 4u) {
        handle_back_key(ui);
    } else if ((row == 0u && column == 3u) ||
               (row == 0u && column == 2u)) {
        ui->advanced_operation = 0u;
    } else if ((row == 1u && column == 2u) ||
               (row == 1u && column == 3u)) {
        ui->advanced_operation = 1u;
    } else if (row == 8u && column == 4u) {
        set_action(ui, CALCULATOR_UI_ACTION_RATIO_TYPE_SELECTED);
    } else if (matrix_key_character(row, column, &key) &&
               key >= '1' && key <= '2') {
        ui->advanced_operation = (uint8_t)(key - '1');
        set_action(ui, CALCULATOR_UI_ACTION_RATIO_TYPE_SELECTED);
    }
}

static bool equation_coefficient_input_character(char value,
                                                  const char *current)
{
    size_t length = strlen(current);
    if (value >= '0' && value <= '9') return true;
    if (value == '.' && strchr(current, '.') == NULL &&
        strchr(current, 'E') == NULL) return true;
    if (value == 'E' && strchr(current, 'E') == NULL) {
        for (size_t index = 0u; current[index] != '\0'; ++index) {
            if (current[index] >= '0' && current[index] <= '9') return true;
        }
        return false;
    }
    if (value == '-') return length == 0u || current[length - 1u] == 'E';
    return value == '+' && length != 0u && current[length - 1u] == 'E';
}

static void handle_equation_coefficients_key(calculator_ui_t *ui,
                                             uint8_t row, uint8_t column)
{
    char key;
    if (ui->error) calculator_ui_clear_message(ui);
    if (row == 0u && column == 4u) {
        open_menu(ui);
    } else if (row == 5u && column == 4u) {
        /* Option C: AC clears the coefficients first; with nothing left to
           clear it leaves the page, so a BACK key is not needed. */
        if (equation_coefficients_dirty(ui))
            equation_coefficients_clear(ui);
        else
            handle_back_key(ui);
    } else if (row == 5u && column == 3u) {
        if (ui->app == CALCULATOR_UI_APP_RATIO &&
            ui->equation_coefficient_column == ratio_unknown_column(ui)) {
            return;
        } else if (ui->equation_coefficient_editing) {
            size_t length = strlen(ui->equation_coefficient_input);
            if (length != 0u)
                ui->equation_coefficient_input[length - 1u] = '\0';
        } else {
            (void)equation_csv_set_value(ui, ui->equation_coefficient_row,
                ui->equation_coefficient_column, "0");
        }
    } else if (row == 0u && column == 3u) {
        equation_coefficients_move(ui,
            ui->advanced_operation == 1u ? 0 : -1, 0);
    } else if (row == 1u && column == 2u) {
        equation_coefficients_move(ui,
            ui->advanced_operation == 1u ? 0 : 1, 0);
    } else if (row == 0u && column == 2u) {
        equation_coefficients_move(ui, 0, -1);
    } else if (row == 1u && column == 3u) {
        equation_coefficients_move(ui, 0, 1);
    } else if (row == 8u && column == 4u) {
        bool committed = ui->equation_coefficient_editing;
        if (committed && !equation_coefficients_commit(ui)) return;
        if (!equation_coefficients_at_end(ui))
            equation_coefficients_move(ui, 0, 1);
        else if (!committed)
            set_action(ui, CALCULATOR_UI_ACTION_ADVANCED_EVALUATE);
    } else {
        bool numeric_key = matrix_key_character(row, column, &key);
        if (row == 7u && column == 3u) {
            key = '+';
            numeric_key = true;
        }
        if (numeric_key &&
            !(ui->app == CALCULATOR_UI_APP_RATIO &&
              ui->equation_coefficient_column == ratio_unknown_column(ui))) {
            const char *current = ui->equation_coefficient_editing ?
                ui->equation_coefficient_input : "";
            size_t length = strlen(current);
            if (equation_coefficient_input_character(key, current) &&
                length + 1u < sizeof(ui->equation_coefficient_input)) {
                if (!ui->equation_coefficient_editing) {
                    ui->equation_coefficient_editing = true;
                    ui->equation_coefficient_input[0] = '\0';
                    length = 0u;
                }
                ui->equation_coefficient_input[length] = key;
                ui->equation_coefficient_input[length + 1u] = '\0';
            }
        }
    }
}

static void handle_equation_solve_target_key(calculator_ui_t *ui, uint8_t row,
                                             uint8_t column)
{
    size_t count = strlen(ui->equation_solve_variables);
    if (row == 0u && column == 4u) {
        open_menu(ui);
    } else if (row == 5u && column == 4u) {
        ui->screen = CALCULATOR_UI_SCREEN_CALCULATE;
        ui->equation_solve_variables[0] = '\0';
    } else if (row == 0u && column == 3u) {
        if (ui->equation_solve_variable_index >= 3u)
            ui->equation_solve_variable_index -= 3u;
    } else if (row == 1u && column == 2u) {
        if (ui->equation_solve_variable_index + 3u < count)
            ui->equation_solve_variable_index += 3u;
    } else if (row == 0u && column == 2u &&
               ui->equation_solve_variable_index > 0u) {
        --ui->equation_solve_variable_index;
    } else if (row == 1u && column == 3u &&
               ui->equation_solve_variable_index + 1u < count) {
        ++ui->equation_solve_variable_index;
    } else if (row == 8u && column == 4u && count != 0u) {
        ui->equation_solve_variable = ui->equation_solve_variables[
            ui->equation_solve_variable_index];
        set_action(ui, CALCULATOR_UI_ACTION_EQUATION_SOLVE_TARGET_SELECTED);
    }
}

void calculator_ui_statistics_cell_committed(calculator_ui_t *ui,
                                              const char *formatted_value)
{
    if (ui == NULL || formatted_value == NULL) return;
    ui->statistics_cell_input[0] = '\0';
    if (ui->statistics_navigation_pending) {
        int16_t next_row = (int16_t)ui->statistics_row + ui->statistics_pending_row_delta;
        int16_t next_column = (int16_t)ui->statistics_column + ui->statistics_pending_column_delta;
        if (next_row >= 0 && next_row < statistics_row_limit(ui))
            ui->statistics_row = (uint8_t)next_row;
        if (next_column >= 0 && next_column < ui->statistics_columns)
            ui->statistics_column = (uint8_t)next_column;
        ui->statistics_navigation_pending = false;
        ui->statistics_pending_row_delta = 0;
        ui->statistics_pending_column_delta = 0;
        return;
    }
    if (ui->statistics_row + 1u < statistics_row_limit(ui)) ++ui->statistics_row;
}

static void handle_back_key(calculator_ui_t *ui)
{
    if (ui == NULL) return;
    ui->shift = false;
    /* AC is the cancel key: an error/status message is the first thing it
     * clears, before any page navigation. Without this an error that has no
     * owning page (e.g. "Extension failed" left by a torn-down native app)
     * would stay on screen forever, because no later key clears it. */
    if (ui->error) {
        calculator_ui_clear_message(ui);
        return;
    }
    {
        /* Pages with a fixed parent come from the Rust table; u32::MAX means
           the parent depends on runtime state and C keeps the decision. */
        uint32_t parent = d991_ui_nav_static_parent((uint32_t)ui->screen);
        if (parent != 0xffffffffu) {
            ui->screen = (calculator_ui_screen_t)parent;
            return;
        }
    }
    /* Overlay precedence is a Rust table (d991-ui-nav); C only supplies the
       open flags and applies the answer. */
    {
        uint8_t mask = 0u;
        if (ui->base_options) mask |= 1u << 0;
        if (ui->matrix_options) mask |= 1u << 1;
        if (ui->statistics_action_menu) mask |= 1u << 2;
        if (ui->statistics_options) mask |= 1u << 3;
        if (ui->table_tools) mask |= 1u << 4;
        switch (d991_ui_nav_overlay_to_close(mask)) {
        case 1u:
            ui->base_options = false;
            return;
        case 2u:
            ui->matrix_options = false;
            ui->matrix_options_stage = 0u;
            return;
        case 3u:
            ui->statistics_action_menu = false;
            return;
        case 4u:
            ui->statistics_options = false;
            return;
        case 5u:
            ui->table_tools = false;
            ui->table_tools_page = 0u;
            return;
        default:
            break;
        }
    }
    switch (ui->screen) {
    case CALCULATOR_UI_SCREEN_MENU:
        ui->screen = ui->menu_return_screen;
        break;
    case CALCULATOR_UI_SCREEN_SETUP_ROOT:
        ui->screen = ui->setup_return_screen;
        break;
    case CALCULATOR_UI_SCREEN_SETUP:
    case CALCULATOR_UI_SCREEN_SETUP_DETAIL:
        ui->screen = CALCULATOR_UI_SCREEN_SETUP_ROOT;
        break;
    case CALCULATOR_UI_SCREEN_RESET:
        ui->screen = CALCULATOR_UI_SCREEN_SETUP_ROOT;
        break;
    case CALCULATOR_UI_SCREEN_STORAGE:
        ui->screen = ui->storage_return_screen;
        break;
    case CALCULATOR_UI_SCREEN_TUTORIAL:
        ui->screen = CALCULATOR_UI_SCREEN_MENU;
        break;
    case CALCULATOR_UI_SCREEN_CATALOG:
        if (ui->matrix_store_pending) {
            handle_catalog_key(ui, 5u, 4u);
        } else if (ui->catalog_kind == 1u ||
                   (ui->catalog_kind >= 15u && ui->catalog_kind <= 20u)) {
            calculator_ui_open_catalog(ui,
                ui->catalog_kind >= 15u ? 1u : 0u);
        } else if (ui->catalog_kind == 2u ||
                   (ui->catalog_kind >= 21u && ui->catalog_kind <= 26u)) {
            calculator_ui_open_catalog(ui,
                ui->catalog_kind >= 21u ? 2u : 0u);
        } else if (ui->catalog_kind == 3u ||
                   (ui->catalog_kind >= 27u && ui->catalog_kind <= 35u)) {
            calculator_ui_open_catalog(ui,
                ui->catalog_kind >= 27u ? 3u : 0u);
        } else if (ui->catalog_kind == 7u) {
            calculator_ui_open_catalog(ui, 5u);
        } else if (ui->catalog_kind != 0u) {
            calculator_ui_open_catalog(ui, 0u);
        } else {
            ui->screen = ui->catalog_return_screen;
        }
        break;
    case CALCULATOR_UI_SCREEN_CALC_VALUES:
        copy_expression(ui->expression, ui->history_draft);
        ui->cursor = (uint16_t)strlen(ui->expression);
        ui->screen = CALCULATOR_UI_SCREEN_CALCULATE;
        ui->calc_variable_mask = 0u;
        ui->direct_solve = false;
        ui->calc_substitution = false;
        clear_result(ui);
        break;
    case CALCULATOR_UI_SCREEN_MATRIX_TARGET_OPTIONS:
        ui->screen = CALCULATOR_UI_SCREEN_MATRIX_TARGET;
        break;
    case CALCULATOR_UI_SCREEN_MATRIX_DIMENSIONS:
        ui->matrix_cell_commit_pending = false;
        ui->screen = CALCULATOR_UI_SCREEN_MATRIX_TARGET;
        break;
    case CALCULATOR_UI_SCREEN_MATRIX_EDITOR:
    case CALCULATOR_UI_SCREEN_VECTOR_EDITOR:
        leave_array_editor(ui);
        break;
    case CALCULATOR_UI_SCREEN_MATRIX_VIEWER:
        ui->screen = ui->matrix_view_target == CALCULATOR_UI_MATRIX_ANSWER_TARGET ?
            CALCULATOR_UI_SCREEN_CALCULATE : CALCULATOR_UI_SCREEN_MATRIX_TARGET;
        break;
    case CALCULATOR_UI_SCREEN_MATRIX_TARGET:
        ui->screen = CALCULATOR_UI_SCREEN_CALCULATE;
        break;
    case CALCULATOR_UI_SCREEN_VECTOR_TARGET_OPTIONS:
        ui->screen = CALCULATOR_UI_SCREEN_VECTOR_TARGET;
        break;
    case CALCULATOR_UI_SCREEN_VECTOR_DIMENSIONS:
        ui->matrix_cell_commit_pending = false;
        ui->screen = CALCULATOR_UI_SCREEN_VECTOR_TARGET;
        break;
    case CALCULATOR_UI_SCREEN_VECTOR_VIEWER:
        ui->screen = ui->matrix_view_target == CALCULATOR_UI_MATRIX_ANSWER_TARGET ?
            CALCULATOR_UI_SCREEN_CALCULATE : CALCULATOR_UI_SCREEN_VECTOR_TARGET;
        break;
    case CALCULATOR_UI_SCREEN_VECTOR_TARGET:
        ui->screen = CALCULATOR_UI_SCREEN_CALCULATE;
        break;
    case CALCULATOR_UI_SCREEN_STATISTICS_TYPE:
    case CALCULATOR_UI_SCREEN_EQUATION_TYPE:
    case CALCULATOR_UI_SCREEN_RATIO_TYPE:
        ui->screen = CALCULATOR_UI_SCREEN_MENU;
        break;
    case CALCULATOR_UI_SCREEN_EQUATION_SIZE:
        ui->screen = ui->app == CALCULATOR_UI_APP_INEQUALITY ?
            CALCULATOR_UI_SCREEN_MENU : CALCULATOR_UI_SCREEN_EQUATION_TYPE;
        break;
    case CALCULATOR_UI_SCREEN_INEQUALITY_RELATION:
        ui->screen = CALCULATOR_UI_SCREEN_EQUATION_SIZE;
        break;
    case CALCULATOR_UI_SCREEN_EQUATION_COEFFICIENTS:
        if (ui->equation_coefficient_editing)
            (void)equation_coefficients_commit(ui);
        ui->equation_coefficients_active = false;
        ui->equation_coefficient_row = 0u;
        ui->equation_coefficient_column = 0u;
        ui->screen = ui->app == CALCULATOR_UI_APP_INEQUALITY ?
            CALCULATOR_UI_SCREEN_INEQUALITY_RELATION :
            ui->app == CALCULATOR_UI_APP_RATIO ?
            CALCULATOR_UI_SCREEN_RATIO_TYPE :
            CALCULATOR_UI_SCREEN_EQUATION_SIZE;
        break;
    case CALCULATOR_UI_SCREEN_EQUATION_SOLVE_TARGET:
        ui->screen = CALCULATOR_UI_SCREEN_ADVANCED;
        break;
    case CALCULATOR_UI_SCREEN_STATISTICS_EDITOR:
        if (ui->statistics_options) {
            ui->statistics_options = false;
        } else {
            ui->screen = CALCULATOR_UI_SCREEN_STATISTICS_TYPE;
        }
        break;
    case CALCULATOR_UI_SCREEN_ADVANCED:
        if (ui->app == CALCULATOR_UI_APP_EQUATION &&
            ui->advanced_operation == 2u)
            ui->screen = CALCULATOR_UI_SCREEN_EQUATION_SOLVE_TARGET;
        else if (ui->app == CALCULATOR_UI_APP_EQUATION)
            ui->screen = CALCULATOR_UI_SCREEN_EQUATION_TYPE;
        else if (ui->app == CALCULATOR_UI_APP_INEQUALITY)
            ui->screen = CALCULATOR_UI_SCREEN_INEQUALITY_RELATION;
        else if (ui->app == CALCULATOR_UI_APP_RATIO)
            ui->screen = CALCULATOR_UI_SCREEN_RATIO_TYPE;
        else if (ui->app == CALCULATOR_UI_APP_TABLE &&
                 ui->table_range_editing) {
            /* A result page always opens on its first line. */
            ui->result_scroll = 0u;
            ui->screen = CALCULATOR_UI_SCREEN_ADVANCED_RESULT;
        }
        else if (ui->app == CALCULATOR_UI_APP_TABLE)
            /* The function editor is the table application's first page. */
            ui->screen = CALCULATOR_UI_SCREEN_MENU;
        else
            ui->screen = CALCULATOR_UI_SCREEN_CALCULATE;
        break;
    case CALCULATOR_UI_SCREEN_ADVANCED_RESULT:
        ui->advanced_result_valid = false;
        if (ui->app == CALCULATOR_UI_APP_EQUATION &&
            ui->advanced_operation == 2u)
            ui->screen = CALCULATOR_UI_SCREEN_EQUATION_SOLVE_TARGET;
        else if (ui->equation_coefficients_active)
            ui->screen = CALCULATOR_UI_SCREEN_EQUATION_COEFFICIENTS;
        else if (ui->app == CALCULATOR_UI_APP_TABLE) {
            ui->result_scroll = 0u;
            ui->screen = CALCULATOR_UI_SCREEN_ADVANCED_RESULT;
        }
        else
            ui->screen = CALCULATOR_UI_SCREEN_CALCULATE;
        break;
    default:
        open_menu(ui);
        break;
    }
}

static bool handle_matrix_command(calculator_ui_t *ui, uint8_t row, uint8_t column,
                                   calculator_ui_semantic_key_t semantic)
{
    const char *text;
    if (ui->shift && row == 5u && column == 4u) {
        ui->display_enabled = false;
        set_action(ui, CALCULATOR_UI_ACTION_POWER_OFF);
        return true;
    }
    if (ui->shift && row == 5u && column == 2u) {
        set_action(ui, CALCULATOR_UI_ACTION_RESET);
        return true;
    }
    if (row == 5u && column == 4u) ui->alpha = false;
    if (ui->equation_solve_running || ui->calculus_job_running) {
        if (row == 0u && column == 4u) {
            open_menu(ui);
            ui->pending_action = CALCULATOR_UI_ACTION_NUMERIC_JOB_CANCEL;
        } else if (row == 5u && column == 4u) {
            ui->pending_action = CALCULATOR_UI_ACTION_NUMERIC_JOB_CANCEL;
        }
        consume_modifiers(ui);
        return true;
    }
    if (semantic == CALCULATOR_UI_SEMANTIC_D991_EXTENSIONS) {
        /* The product has exactly one ROM-resident extension, so the chord
         * starts it directly; there is no chooser page. */
        if (ui->app_count > CALCULATOR_UI_BUILTIN_APP_COUNT) {
            ui->menu_index = CALCULATOR_UI_BUILTIN_APP_COUNT;
            select_app(ui);
        }
        return true;
    }
    /* Option C: `01` switches the ALPHA letter layer back on.  While it is
       latched the next key with a letter legend inserts that letter into the
       expression and drops the layer, exactly like the fx-991 key caps
       (`[ALPHA 功能]` in KEYPAD_LAYOUT.md).  The legend is a Rust table. */
    if (ui->alpha) {
        uint8_t letter = d991_ui_nav_alpha_letter(row, column);
        ui->alpha = false;
        if (ui->screen == CALCULATOR_UI_SCREEN_CALCULATE &&
            row == 1u && column == 1u &&
            (ui->app == CALCULATOR_UI_APP_CALCULATE ||
             ui->app == CALCULATOR_UI_APP_EQUATION ||
             ui->app == CALCULATOR_UI_APP_COMPLEX)) {
            (void)insert_text(ui, "=");
            consume_modifiers(ui);
            return true;
        }
        if (letter == 'A' && ui->screen == CALCULATOR_UI_SCREEN_MENU) {
            ui->menu_index = CALCULATOR_UI_APP_RATIO;
            select_app(ui);
            consume_modifiers(ui);
            return true;
        }
        if (letter != 0u &&
            ui->screen == CALCULATOR_UI_SCREEN_ADVANCED &&
            ui->app == CALCULATOR_UI_APP_TABLE && ui->advanced_field < 2u) {
            char value = letter == 'X' ? 'x' : (char)letter;
            advanced_append(ui, &value, 1u);
            consume_modifiers(ui);
            return true;
        }
        if (letter != 0u &&
            (ui->screen == CALCULATOR_UI_SCREEN_CALCULATE ||
             ui->screen == CALCULATOR_UI_SCREEN_ADVANCED ||
             ui->screen == CALCULATOR_UI_SCREEN_CALC_VALUES)) {
            char text[2] = {(char)letter, '\0'};
            (void)insert_text(ui, text);
            consume_modifiers(ui);
            return true;
        }
        /* Any other key closes the layer and keeps its own meaning. */
    }
    if (semantic == CALCULATOR_UI_SEMANTIC_SETTINGS) {
        calculator_ui_open_setup(ui);
        return true;
    }
    if (ui->screen == CALCULATOR_UI_SCREEN_CALC_VALUES) {
        if ((row == 5u && column == 4u) || (row == 0u && column == 4u)) {
            handle_back_key(ui);
            if (row == 0u) open_menu(ui);
            consume_modifiers(ui);
        } else if (row == 8u && column == 4u) {
            set_action(ui, CALCULATOR_UI_ACTION_CALC_VALUE);
            consume_modifiers(ui);
        } else if ((row == 0u && column == 3u) || (row == 1u && column == 2u)) {
            if (ui->direct_solve) {
                ui->solve_variable_direction = row == 0u ? -1 : 1;
                set_action(ui, CALCULATOR_UI_ACTION_SOLVE_MOVE_VARIABLE);
            }
        } else if (semantic == CALCULATOR_UI_SEMANTIC_OTHER) {
            ui->screen = CALCULATOR_UI_SCREEN_CALCULATE;
            (void)calculator_ui_handle_matrix_key(ui, row, column);
            ui->screen = CALCULATOR_UI_SCREEN_CALC_VALUES;
            ui->pending_action = CALCULATOR_UI_ACTION_NONE;
        }
        return true;
    }
    if (semantic == CALCULATOR_UI_SEMANTIC_HOME) {
        ui->memory_key_mode = 0u;
        if (ui->screen == CALCULATOR_UI_SCREEN_D991_TOOLS) {
            if (ui->benchmark_state != 0u) ui->benchmark_state = 0u;
            else ui->screen = CALCULATOR_UI_SCREEN_SETUP;
        }
        else if (ui->screen == CALCULATOR_UI_SCREEN_MENU)
            ui->screen = ui->menu_return_screen;
        else
            open_menu(ui);
        consume_modifiers(ui);
        return true;
    }
    if (semantic == CALCULATOR_UI_SEMANTIC_CATALOG &&
        ui->screen != CALCULATOR_UI_SCREEN_D991_TOOLS) {
        if (!ui->shift && ui->app == CALCULATOR_UI_APP_STATISTICS &&
            (ui->screen == CALCULATOR_UI_SCREEN_STATISTICS_EDITOR ||
             (ui->screen == CALCULATOR_UI_SCREEN_CALCULATE && ui->statistics_calculation))) {
            ui->statistics_options = true;
            ui->statistics_action_menu = false;
            ui->statistics_options_page = CALCULATOR_UI_STATISTICS_OPTIONS_CNX;
        } else if (!ui->shift && ui->screen == CALCULATOR_UI_SCREEN_EQUATION_COEFFICIENTS) {
            if (ui->app == CALCULATOR_UI_APP_EQUATION)
                ui->screen = CALCULATOR_UI_SCREEN_EQUATION_TYPE;
            else if (ui->app == CALCULATOR_UI_APP_INEQUALITY)
                ui->screen = CALCULATOR_UI_SCREEN_EQUATION_SIZE;
            else if (ui->app == CALCULATOR_UI_APP_RATIO)
                ui->screen = CALCULATOR_UI_SCREEN_RATIO_TYPE;
        } else if (!ui->shift &&
            (ui->app == CALCULATOR_UI_APP_MATRIX || ui->app == CALCULATOR_UI_APP_VECTOR) &&
            (ui->screen == CALCULATOR_UI_SCREEN_CALCULATE ||
             ui->screen == CALCULATOR_UI_SCREEN_MATRIX_EDITOR ||
             ui->screen == CALCULATOR_UI_SCREEN_MATRIX_VIEWER ||
             ui->screen == CALCULATOR_UI_SCREEN_VECTOR_EDITOR ||
             ui->screen == CALCULATOR_UI_SCREEN_VECTOR_VIEWER)) {
            ui->screen = CALCULATOR_UI_SCREEN_CALCULATE;
            ui->matrix_options = true;
            ui->matrix_options_page = 0u;
            ui->matrix_options_stage = CALCULATOR_UI_ARRAY_OPTIONS_CNX;
        } else if (ui->app == CALCULATOR_UI_APP_CALCULATE && ui->shift &&
            ui->screen == CALCULATOR_UI_SCREEN_CALCULATE) {
            calculator_ui_open_catalog(ui, 12u);
        } else if (ui->app == CALCULATOR_UI_APP_MATRIX) {
            ui->array_target_action = CALCULATOR_UI_ARRAY_MANAGE;
            if (ui->screen == CALCULATOR_UI_SCREEN_MATRIX_VIEWER &&
                ui->matrix_view_target == CALCULATOR_UI_MATRIX_ANSWER_TARGET) {
                ui->matrix_copy_mode = true;
                ui->matrix_copy_source = ui->matrix_view_target;
                ui->screen = CALCULATOR_UI_SCREEN_MATRIX_TARGET;
                ui->matrix_target = 0u;
            } else if (ui->shift) {
                ui->screen = CALCULATOR_UI_SCREEN_MATRIX_TARGET;
                ui->matrix_target = 0u;
            } else {
                ui->matrix_options = true;
                ui->matrix_options_page = 0u;
                ui->matrix_options_stage = 0u;
            }
        } else if (ui->app == CALCULATOR_UI_APP_VECTOR) {
            ui->array_target_action = CALCULATOR_UI_ARRAY_MANAGE;
            if (ui->shift) {
                ui->matrix_target = 0u;
                ui->screen = CALCULATOR_UI_SCREEN_VECTOR_TARGET;
            } else {
                calculator_ui_open_catalog(ui, 11u);
            }
        } else if (ui->app == CALCULATOR_UI_APP_BASE_N) {
            calculator_ui_open_catalog(ui, 13u);
        } else if (ui->app == CALCULATOR_UI_APP_COMPLEX && !ui->shift &&
                   ui->screen == CALCULATOR_UI_SCREEN_CALCULATE) {
            calculator_ui_open_catalog(ui, CALCULATOR_UI_CATALOG_COMPLEX);
        } else {
            calculator_ui_open_catalog(ui,
                ui->app == CALCULATOR_UI_APP_STATISTICS &&
                ui->statistics_calculation ? 10u : 0u);
        }
        consume_modifiers(ui);
        return true;
    }
    if (ui->screen != CALCULATOR_UI_SCREEN_D991_TOOLS &&
        semantic == CALCULATOR_UI_SEMANTIC_TOOLS) {
        if (ui->screen == CALCULATOR_UI_SCREEN_CALCULATE &&
            (ui->app == CALCULATOR_UI_APP_CALCULATE ||
             ui->app == CALCULATOR_UI_APP_COMPLEX)) {
            if (!ui->shift) set_action(ui, CALCULATOR_UI_ACTION_OPEN_CALC);
            else if (ui->app == CALCULATOR_UI_APP_CALCULATE)
                set_action(ui, CALCULATOR_UI_ACTION_SOLVE);
            consume_modifiers(ui);
        } else if (ui->app == CALCULATOR_UI_APP_STATISTICS &&
            ui->screen == CALCULATOR_UI_SCREEN_CALCULATE &&
            ui->statistics_calculation && ui->expression[0] == '\0') {
            ui->statistics_action_menu = true;
        } else if (ui->app == CALCULATOR_UI_APP_STATISTICS &&
                   ui->screen == CALCULATOR_UI_SCREEN_STATISTICS_EDITOR) {
            ui->statistics_options = true;
            ui->statistics_options_page = 0u;
        } else if (ui->app == CALCULATOR_UI_APP_TABLE &&
                   ui->screen == CALCULATOR_UI_SCREEN_ADVANCED_RESULT) {
            ui->table_tools = true;
            ui->table_tools_page = 0u;
        } else if (ui->app == CALCULATOR_UI_APP_MATRIX &&
                   ui->screen == CALCULATOR_UI_SCREEN_CALCULATE) {
            ui->array_target_action = CALCULATOR_UI_ARRAY_MANAGE;
            ui->matrix_options = true;
            ui->matrix_options_page = 0u;
            ui->matrix_options_stage = 0u;
        } else if (ui->app == CALCULATOR_UI_APP_VECTOR &&
                   ui->screen == CALCULATOR_UI_SCREEN_CALCULATE) {
            calculator_ui_open_catalog(ui, 11u);
        } else {
            calculator_ui_open_catalog(ui, 12u);
        }
        return true;
    }
    if (ui->screen != CALCULATOR_UI_SCREEN_D991_TOOLS &&
        semantic == CALCULATOR_UI_SEMANTIC_VARIABLE &&
        ui->screen != CALCULATOR_UI_SCREEN_MATRIX_EDITOR &&
        ui->screen != CALCULATOR_UI_SCREEN_MATRIX_VIEWER &&
        ui->screen != CALCULATOR_UI_SCREEN_MATRIX_DIMENSIONS &&
        ui->screen != CALCULATOR_UI_SCREEN_VECTOR_EDITOR &&
        ui->screen != CALCULATOR_UI_SCREEN_VECTOR_VIEWER &&
        ui->screen != CALCULATOR_UI_SCREEN_VECTOR_DIMENSIONS) {
        bool recall = ui->shift;
        calculator_ui_open_catalog(ui, 5u);
        ui->memory_key_mode = recall ? 2u : 1u;
        consume_modifiers(ui);
        return true;
    }
    if (ui->screen != CALCULATOR_UI_SCREEN_D991_TOOLS &&
        semantic == CALCULATOR_UI_SEMANTIC_FUNCTION) {
        calculator_ui_open_catalog(ui, 6u);
        return true;
    }
    if (ui->screen != CALCULATOR_UI_SCREEN_D991_TOOLS &&
        semantic == CALCULATOR_UI_SEMANTIC_FORMAT) {
        if (ui->result_valid && ui->result_format_mask_valid &&
            ui->result_format_mask != 0u) {
            /* fx-991CN CW II 默认「转换键=标准↔小数」：S⇔D 直接在标准形与
               小数间切换；SHIFT+S⇔D 才打开转换菜单。仅当标准与小数两种形式
               都可用（mask bit0+bit1）时切换，其余情形仍走菜单。 */
            if (!ui->shift && (ui->result_format_mask & 0x3u) == 0x3u)
                set_action(ui, CALCULATOR_UI_ACTION_FORMAT_TOGGLE);
            else
                calculator_ui_open_catalog(ui, 4u);
        }
        consume_modifiers(ui);
        return true;
    }
    if (ui->screen == CALCULATOR_UI_SCREEN_D991_TOOLS) {
        handle_d991_tools_key(ui, row, column);
        return true;
    }
    if (ui->app == CALCULATOR_UI_APP_STATISTICS && ui->statistics_options &&
        ui->statistics_options_page == CALCULATOR_UI_STATISTICS_OPTIONS_CNX) {
        handle_statistics_cnx_option(ui, row, column);
        return true;
    }
    if (ui->screen == CALCULATOR_UI_SCREEN_STATISTICS_EDITOR) {
        handle_statistics_key(ui, row, column);
        return true;
    }
    /* The statistics calculation screen has its own route back to results,
       regression selection, or the data editor. */
    if (ui->app == CALCULATOR_UI_APP_STATISTICS &&
        ui->screen == CALCULATOR_UI_SCREEN_CALCULATE &&
        ui->statistics_calculation && ui->statistics_action_menu) {
        uint8_t selection = row == 7u && column <= 2u ? (uint8_t)(column + 1u) : 0u;
        if (row == 5u && column == 4u) {
            ui->statistics_action_menu = false;
        } else if (selection == 1u) {
            ui->statistics_action_menu = false;
            set_action(ui, CALCULATOR_UI_ACTION_STATISTICS_SUMMARY);
        } else if (selection == 2u && ui->statistics_paired) {
            ui->statistics_action_menu = false;
            ui->screen = CALCULATOR_UI_SCREEN_STATISTICS_EDITOR;
            ui->statistics_options = true;
            ui->statistics_options_page = 1u;
        } else if ((selection == 2u && !ui->statistics_paired) ||
                   (selection == 3u && ui->statistics_paired)) {
            ui->statistics_action_menu = false;
            ui->statistics_calculation = false;
            ui->screen = CALCULATOR_UI_SCREEN_STATISTICS_EDITOR;
            ui->expression[0] = '\0';
            ui->cursor = 0u;
            clear_result(ui);
        }
        consume_modifiers(ui);
        return true;
    }
    if (ui->app == CALCULATOR_UI_APP_STATISTICS &&
        ui->screen == CALCULATOR_UI_SCREEN_CALCULATE &&
        ui->statistics_calculation && row == 1u && column == 1u &&
        ui->expression[0] == '\0') {
        ui->statistics_action_menu = true;
        return true;
    }
    if (ui->screen == CALCULATOR_UI_SCREEN_STATISTICS_TYPE) {
        handle_statistics_type_key(ui, row, column);
        return true;
    }
    if (ui->screen == CALCULATOR_UI_SCREEN_EQUATION_TYPE) {
        handle_equation_type_key(ui, row, column);
        return true;
    }
    if (ui->screen == CALCULATOR_UI_SCREEN_EQUATION_SIZE) {
        handle_equation_size_key(ui, row, column);
        return true;
    }
    if (ui->screen == CALCULATOR_UI_SCREEN_EQUATION_COEFFICIENTS) {
        handle_equation_coefficients_key(ui, row, column);
        return true;
    }
    if (ui->screen == CALCULATOR_UI_SCREEN_INEQUALITY_RELATION) {
        handle_inequality_relation_key(ui, row, column);
        return true;
    }
    if (ui->screen == CALCULATOR_UI_SCREEN_RATIO_TYPE) {
        handle_ratio_type_key(ui, row, column);
        return true;
    }
    if (ui->screen == CALCULATOR_UI_SCREEN_EQUATION_SOLVE_TARGET) {
        handle_equation_solve_target_key(ui, row, column);
        return true;
    }
    if (ui->screen == CALCULATOR_UI_SCREEN_CATALOG) {
        handle_catalog_key(ui, row, column);
        return true;
    }
    if (ui->screen == CALCULATOR_UI_SCREEN_ADVANCED_RESULT) {
        if (ui->direct_solve || (ui->app == CALCULATOR_UI_APP_EQUATION &&
            ui->advanced_operation == 2u && !ui->verify_enabled)) {
            if (ui->equation_solve_continue_prompt) {
                if ((row == 0u && column == 2u) ||
                    (row == 1u && column == 3u)) {
                    ui->format_selection = row == 0u ? 0u : 1u;
                } else if (row == 8u && column == 4u) {
                    ui->equation_solve_continue_prompt = false;
                    ui->advanced_result_valid = false;
                    if (ui->format_selection == 0u) {
                        ui->advanced_field = 1u;
                        ui->screen = CALCULATOR_UI_SCREEN_ADVANCED;
                        set_action(ui,
                            CALCULATOR_UI_ACTION_EQUATION_SOLVE_EXECUTE);
                    } else {
                        ui->advanced_field = 0u;
                        ui->screen = ui->direct_solve ? CALCULATOR_UI_SCREEN_CALCULATE :
                            CALCULATOR_UI_SCREEN_ADVANCED;
                        ui->direct_solve = false;
                    }
                } else if (row == 5u && column == 4u) {
                    ui->equation_solve_continue_prompt = false;
                    ui->advanced_result_valid = false;
                    ui->advanced_field = 0u;
                    ui->screen = ui->direct_solve ? CALCULATOR_UI_SCREEN_CALCULATE :
                        CALCULATOR_UI_SCREEN_ADVANCED;
                    ui->direct_solve = false;
                } else if (row == 0u && column == 4u) {
                    open_menu(ui);
                }
                return true;
            }
            if (row == 0u && column == 4u) {
                open_menu(ui);
            } else if (row == 5u && column == 4u) {
                ui->screen = ui->direct_solve ? CALCULATOR_UI_SCREEN_CALCULATE :
                    CALCULATOR_UI_SCREEN_ADVANCED;
                ui->direct_solve = false;
                ui->advanced_field = 0u;
                ui->advanced_result_valid = false;
                clear_result(ui);
            } else if (row == 8u && column == 4u && ui->shift && !ui->direct_solve) {
                ui->screen = CALCULATOR_UI_SCREEN_EQUATION_SOLVE_TARGET;
                ui->advanced_result_valid = false;
                ui->shift = false;
            } else if (row == 8u && column == 4u) {
                ui->screen = CALCULATOR_UI_SCREEN_CALCULATE;
                ui->advanced_result_valid = false;
                ui->direct_solve = false;
            }
            return true;
        }
        if (ui->app == CALCULATOR_UI_APP_EQUATION &&
            ui->equation_coefficients_active && !ui->verify_enabled) {
            if (row == 0u && column == 4u) {
                open_menu(ui);
                return true;
            }
            if (row == 8u && column == 4u) {
                if (ui->equation_roots_valid &&
                    ui->equation_root_index + 1u < ui->equation_root_count) {
                    ++ui->equation_root_index;
                    set_action(ui, CALCULATOR_UI_ACTION_EQUATION_ROOT_SELECTED);
                    return true;
                }
                if (ui->advanced_operation == 0u && ui->advanced_result_valid &&
                    ui->result_scroll + 1u < ui->equation_size) {
                    ++ui->result_scroll;
                    return true;
                }
            }
            if ((row == 5u && column == 4u) || (row == 8u && column == 4u)) {
                ui->screen = CALCULATOR_UI_SCREEN_EQUATION_COEFFICIENTS;
                ui->equation_roots_valid = false;
                ui->advanced_result_valid = false;
                ui->result_valid = false;
                ui->result_format_mask_valid = false;
                ui->equation_coefficient_editing = false;
                return true;
            }
        }
        if (ui->app == CALCULATOR_UI_APP_INEQUALITY &&
            ui->equation_coefficients_active) {
            if (row == 0u && column == 4u) {
                open_menu(ui);
                return true;
            }
            if ((row == 5u && column == 4u) ||
                (row == 8u && column == 4u)) {
                ui->screen = CALCULATOR_UI_SCREEN_EQUATION_COEFFICIENTS;
                ui->advanced_result_valid = false;
                ui->result_valid = false;
                ui->result_format_mask_valid = false;
                ui->equation_coefficient_editing = false;
                return true;
            }
        }
        if (ui->app == CALCULATOR_UI_APP_RATIO &&
            ui->equation_coefficients_active) {
            if (row == 0u && column == 4u) {
                open_menu(ui);
                return true;
            }
            if ((row == 5u && column == 4u) ||
                (row == 8u && column == 4u)) {
                ui->screen = CALCULATOR_UI_SCREEN_EQUATION_COEFFICIENTS;
                ui->advanced_result_valid = false;
                ui->result_valid = false;
                ui->result_format_mask_valid = false;
                ui->equation_coefficient_editing = false;
                return true;
            }
        }
        if (ui->app == CALCULATOR_UI_APP_TABLE &&
            !ui->table_range_editing &&
            row == 5u && column == 4u) {
            ui->screen = CALCULATOR_UI_SCREEN_ADVANCED;
            ui->table_range_editing = false;
            ui->table_cell_editing = false;
            set_action(ui, CALCULATOR_UI_ACTION_TABLE_EDIT_FUNCTIONS);
            return true;
        }
        if (row == 0u && column == 4u) { open_menu(ui); return true; }
        if (ui->app == CALCULATOR_UI_APP_EQUATION &&
            ui->equation_roots_valid && ui->shift &&
            row == 4u && column == 4u) {
            if (ui->result_format_mask_valid &&
                ui->result_format_mask != 0u)
                calculator_ui_open_catalog(ui, 4u);
            else {
                ui->shift = false;
            }
            return true;
        }
        if (ui->app == CALCULATOR_UI_APP_EQUATION && ui->verify_enabled) {
            uint8_t stage = ui->table_tools_page;
            bool menu_stage = stage == CALCULATOR_UI_EQ_VERIFY_SYSTEM_MENU ||
                stage == CALCULATOR_UI_EQ_VERIFY_POLY_MENU ||
                stage == CALCULATOR_UI_EQ_VERIFY_POLY_ROOT_COUNT;
            if (menu_stage) {
                if ((row == 0u && column == 3u) ||
                    (row == 1u && column == 2u)) {
                    if (row == 0u) {
                        if (ui->format_selection > 0u)
                            --ui->format_selection;
                    } else if (ui->format_selection < 2u) {
                        ++ui->format_selection;
                    }
                } else if (row == 5u && column == 4u) {
                    ui->table_tools_page = CALCULATOR_UI_EQ_VERIFY_NONE;
                    ui->screen = CALCULATOR_UI_SCREEN_ADVANCED;
                } else if (row == 8u && column == 4u) {
                    if (stage == CALCULATOR_UI_EQ_VERIFY_SYSTEM_MENU) {
                        if (ui->format_selection == 0u) {
                            ui->advanced_fields[3][0] = '\0';
                            ui->advanced_fields[4][0] = '\0';
                            ui->advanced_field_count = 5u;
                            advanced_focus(ui, 3u);
                            ui->table_tools_page =
                                CALCULATOR_UI_EQ_VERIFY_SYSTEM_INPUT;
                            ui->advanced_result[0] = '\0';
                            ui->advanced_result_valid = false;
                            ui->result_valid = false;
                            ui->screen = CALCULATOR_UI_SCREEN_ADVANCED;
                        } else {
                            ui->equation_verify_return_stage = stage;
                            ui->table_tools_page =
                                CALCULATOR_UI_EQ_VERIFY_FEEDBACK;
                            set_action(ui,
                                CALCULATOR_UI_ACTION_ADVANCED_EVALUATE);
                        }
                    } else if (stage ==
                               CALCULATOR_UI_EQ_VERIFY_POLY_MENU) {
                        if (ui->format_selection == 0u) {
                            ui->table_tools_page =
                                CALCULATOR_UI_EQ_VERIFY_POLY_ROOT_COUNT;
                            ui->format_selection = 0u;
                            copy_text(ui->advanced_result,
                                sizeof(ui->advanced_result),
                                "0 个解\n1 个解\n2 个解");
                            ui->advanced_result_valid = true;
                        } else {
                            ui->advanced_fields[2][0] = '\0';
                            ui->advanced_fields[3][0] = '\0';
                            ui->advanced_field_count = 4u;
                            advanced_focus(ui, 2u);
                            ui->table_tools_page =
                                CALCULATOR_UI_EQ_VERIFY_POLY_EXTREMA;
                            ui->advanced_result[0] = '\0';
                            ui->advanced_result_valid = false;
                            ui->result_valid = false;
                            ui->screen = CALCULATOR_UI_SCREEN_ADVANCED;
                        }
                    } else if (ui->format_selection == 0u) {
                        ui->equation_verify_return_stage = stage;
                        ui->table_tools_page =
                            CALCULATOR_UI_EQ_VERIFY_FEEDBACK;
                        set_action(ui,
                            CALCULATOR_UI_ACTION_ADVANCED_EVALUATE);
                    } else {
                        ui->advanced_fields[2][0] = '\0';
                        ui->advanced_fields[3][0] = '\0';
                        ui->advanced_field_count = 4u;
                        advanced_focus(ui, 2u);
                        ui->table_tools_page =
                            CALCULATOR_UI_EQ_VERIFY_POLY_ROOTS;
                        ui->advanced_result[0] = '\0';
                        ui->advanced_result_valid = false;
                        ui->result_valid = false;
                        ui->screen = CALCULATOR_UI_SCREEN_ADVANCED;
                    }
                }
                return true;
            }
            if (stage == CALCULATOR_UI_EQ_VERIFY_ANSWER) {
                if (row == 8u && column == 4u) {
                    ui->table_tools_page = CALCULATOR_UI_EQ_VERIFY_NONE;
                    set_action(ui,
                        CALCULATOR_UI_ACTION_EQUATION_VERIFY_ACCEPT);
                } else if (row == 5u && column == 4u) {
                    ui->table_tools_page = CALCULATOR_UI_EQ_VERIFY_NONE;
                    ui->advanced_result[0] = '\0';
                    ui->advanced_result_valid = false;
                    ui->screen = CALCULATOR_UI_SCREEN_ADVANCED;
                }
                return true;
            }
            if (stage == CALCULATOR_UI_EQ_VERIFY_FEEDBACK) {
                if ((row != 8u || column != 4u) &&
                    (row != 5u || column != 4u)) return true;
                if (row == 8u && ui->result_valid &&
                    strcmp(ui->result, "True") == 0) {
                    ui->table_tools_page = CALCULATOR_UI_EQ_VERIFY_ANSWER;
                    ui->result_valid = false;
                } else {
                    stage = ui->equation_verify_return_stage;
                    ui->table_tools_page = stage;
                    if (stage == CALCULATOR_UI_EQ_VERIFY_SYSTEM_INPUT) {
                        ui->advanced_field_count = 5u;
                        advanced_focus(ui, 3u);
                        ui->advanced_result[0] = '\0';
                        ui->advanced_result_valid = false;
                        ui->screen = CALCULATOR_UI_SCREEN_ADVANCED;
                    } else if (stage == CALCULATOR_UI_EQ_VERIFY_POLY_ROOTS ||
                               stage == CALCULATOR_UI_EQ_VERIFY_POLY_EXTREMA) {
                        ui->advanced_field_count = 4u;
                        advanced_focus(ui, 2u);
                        ui->advanced_result[0] = '\0';
                        ui->advanced_result_valid = false;
                        ui->screen = CALCULATOR_UI_SCREEN_ADVANCED;
                    } else {
                        ui->screen = CALCULATOR_UI_SCREEN_ADVANCED_RESULT;
                    }
                    ui->result_valid = false;
                }
                ui->pending_action = CALCULATOR_UI_ACTION_NONE;
                return true;
            }
        }
        if (ui->app == CALCULATOR_UI_APP_TABLE && ui->verify_enabled &&
            ui->table_tools_page == 2u) {
            bool accepted = ui->result_valid &&
                            strcmp(ui->result, "True") == 0;
            if (row == 0u && column == 4u) {
                open_menu(ui);
                return true;
            }
            if (row == 8u && column == 4u) {
                if (accepted) {
                    if (ui->table_type == 1u &&
                        ui->format_selection == 1u) {
                        ui->format_selection = 2u;
                    } else {
                        if (ui->table_row + 1u < ui->table_count)
                            ++ui->table_row;
                        ui->format_selection = 1u;
                    }
                }
                ui->table_tools_page = 0u;
                ui->result_valid = false;
                set_action(ui, CALCULATOR_UI_ACTION_TABLE_PAGE);
            } else if (row == 5u && column == 4u) {
                ui->table_tools_page = 0u;
                ui->result_valid = false;
                set_action(ui, CALCULATOR_UI_ACTION_TABLE_PAGE);
            }
            return true;
        }
        if (ui->app == CALCULATOR_UI_APP_TABLE && ui->table_cell_editing) {
            char value;
            if (row == 8u && column == 4u) {
                set_action(ui, CALCULATOR_UI_ACTION_TABLE_CELL_COMMIT);
            } else if (row == 5u && column == 4u) {
                ui->table_cell_editing = false;
                ui->table_cell_input[0] = '\0';
            } else if (row == 5u && column == 3u) {
                size_t length = strlen(ui->table_cell_input);
                if (length != 0u) ui->table_cell_input[length - 1u] = '\0';
            } else if (row == 7u && column == 3u) {
                (void)numeric_text_append(ui->table_cell_input,
                                          sizeof(ui->table_cell_input), '+');
            } else if (matrix_key_character(row, column, &value)) {
                (void)numeric_text_append(ui->table_cell_input,
                                          sizeof(ui->table_cell_input), value);
            }
            return true;
        }
        if (ui->app == CALCULATOR_UI_APP_TABLE && !ui->table_tools &&
            !ui->table_type_menu && !ui->table_range_editing) {
            if (ui->verify_enabled &&
                ((row == 0u && column == 2u) ||
                 (row == 1u && column == 3u))) {
                uint8_t columns = ui->table_type == 1u ? 3u : 2u;
                if (row == 0u) {
                    if (ui->format_selection > 0u) --ui->format_selection;
                } else if (ui->format_selection + 1u < columns) {
                    ++ui->format_selection;
                }
                return true;
            }
            char value;
            if (matrix_key_character(row, column, &value)) {
                ui->table_cell_input[0] = '\0';
                if (numeric_text_append(ui->table_cell_input,
                                        sizeof(ui->table_cell_input), value)) {
                    ui->table_cell_editing = true;
                    return true;
                }
            }
        }
        if (ui->app == CALCULATOR_UI_APP_TABLE && ui->table_type_menu) {
            uint8_t selection = row == 7u && column <= 2u ? (uint8_t)(column + 1u) : 0u;
            if (row == 5u && column == 4u) ui->table_type_menu = false;
            else if (selection >= 1u && selection <= 3u) {
                ui->table_type = (uint8_t)(selection - 1u);
                ui->table_type_menu = false;
                ui->table_row = 0u;
                set_action(ui, CALCULATOR_UI_ACTION_TABLE_TYPE_CHANGED);
            }
            return true;
        }
        if (ui->app == CALCULATOR_UI_APP_TABLE && ui->table_tools) {
            if (row == 1u && column == 3u && ui->table_tools_page == 0u) {
                ui->table_tools_page = 1u;
                return true;
            }
            if (row == 0u && column == 2u && ui->table_tools_page != 0u) {
                ui->table_tools_page = 0u;
                return true;
            }
            uint8_t selection = row == 7u && column <= 2u ? (uint8_t)(column + 1u) :
                                row == 6u && column <= 2u ? (uint8_t)(column + 4u) : 0u;
            if (row == 5u && column == 4u) {
                ui->table_tools = false;
                ui->table_tools_page = 0u;
            } else if (ui->table_tools_page == 1u && selection == 1u) {
                ui->table_tools = false;
                set_action(ui, ui->verify_enabled ?
                    CALCULATOR_UI_ACTION_TABLE_VERIFY_CLEAR_FG :
                    CALCULATOR_UI_ACTION_TABLE_DELETE_ALL);
            } else if (ui->table_tools_page == 1u && selection == 2u) {
                ui->table_tools_page = 0u;
            } else if (ui->table_tools_page == 1u && selection == 3u) {
                ui->table_tools = false;
                ui->table_tools_page = 0u;
                set_verification_enabled(ui, !ui->verify_enabled);
            } else if (ui->table_tools_page == 0u && selection == 1u) {
                ui->table_tools = false;
                ui->table_tools_page = 0u;
                ui->screen = CALCULATOR_UI_SCREEN_ADVANCED;
                advanced_focus(ui, 2u);
                ui->table_range_editing = true;
                ui->table_range_value_editing = false;
            } else if (ui->table_tools_page == 0u && selection == 2u) {
                ui->table_tools = false;
                ui->table_type_menu = true;
            } else if (ui->table_tools_page == 0u && selection == 3u) {
                ui->table_tools = false;
                set_action(ui, CALCULATOR_UI_ACTION_TABLE_PAGE);
            } else if (ui->table_tools_page == 0u && selection == 4u) {
                ui->table_tools = false;
                ui->table_cell_editing = true;
                ui->table_cell_input[0] = '\0';
            } else if (ui->table_tools_page == 0u && selection == 5u) {
                ui->table_tools = false;
                set_action(ui, CALCULATOR_UI_ACTION_TABLE_INSERT_ROW);
            } else if (ui->table_tools_page == 0u && selection == 6u) {
                ui->table_tools = false;
                set_action(ui, CALCULATOR_UI_ACTION_TABLE_DELETE_ROW);
            }
            return true;
        }
        if (ui->app == CALCULATOR_UI_APP_TABLE && row == 1u && column == 1u) {
            ui->table_tools = true;
            ui->table_tools_page = 0u;
            return true;
        }
        if (ui->app == CALCULATOR_UI_APP_TABLE && !ui->table_cell_editing &&
            ui->table_row > 0u && row == 7u && column == 3u) {
            set_action(ui, CALCULATOR_UI_ACTION_TABLE_STEP_NEXT);
            return true;
        }
        if (ui->app == CALCULATOR_UI_APP_TABLE && !ui->table_cell_editing &&
            ui->table_row > 0u && row == 7u && column == 4u) {
            set_action(ui, CALCULATOR_UI_ACTION_TABLE_STEP_PREVIOUS);
            return true;
        }
        if ((row == 5u && column == 4u) || (row == 8u && column == 4u)) {
            if (ui->app == CALCULATOR_UI_APP_TABLE && ui->table_range_editing) {
                ui->screen = CALCULATOR_UI_SCREEN_ADVANCED_RESULT;
                ui->table_range_editing = false;
            } else if (ui->app == CALCULATOR_UI_APP_STATISTICS &&
                       ui->statistics_calculation) {
                ui->screen = CALCULATOR_UI_SCREEN_CALCULATE;
            } else {
                ui->screen = ui->app == CALCULATOR_UI_APP_STATISTICS ?
                    CALCULATOR_UI_SCREEN_STATISTICS_EDITOR :
                    advanced_app(ui->app) ? CALCULATOR_UI_SCREEN_ADVANCED :
                                            CALCULATOR_UI_SCREEN_CALCULATE;
            }
            if (ui->app == CALCULATOR_UI_APP_STATISTICS) {
                ui->statistics_action_menu = false;
                ui->statistics_options = false;
                ui->statistics_result_page = 0u;
            }
        } else if ((row == 0u && column == 3u) || (row == 1u && column == 2u)) {
            bool down = row == 1u;
            if (ui->app == CALCULATOR_UI_APP_TABLE) {
                if (down && ui->table_row + 1u < ui->table_count) ++ui->table_row;
                else if (!down && ui->table_row > 0u) --ui->table_row;
                set_action(ui, CALCULATOR_UI_ACTION_TABLE_PAGE);
            } else if (ui->app == CALCULATOR_UI_APP_STATISTICS &&
                       ui->statistics_summary_result) {
                uint8_t last_page = ui->statistics_paired ? 5u : 3u;
                if (down && ui->statistics_result_page < last_page) {
                    ++ui->statistics_result_page;
                    set_action(ui, CALCULATOR_UI_ACTION_STATISTICS_SUMMARY_PAGE);
                } else if (!down && ui->statistics_result_page > 0u) {
                    --ui->statistics_result_page;
                    set_action(ui, CALCULATOR_UI_ACTION_STATISTICS_SUMMARY_PAGE);
                }
            } else if (ui->app == CALCULATOR_UI_APP_EQUATION &&
                       ui->equation_roots_valid) {
                if (down && ui->equation_root_index + 1u <
                            ui->equation_root_count) {
                    ++ui->equation_root_index;
                    set_action(ui, CALCULATOR_UI_ACTION_EQUATION_ROOT_SELECTED);
                } else if (!down && ui->equation_root_index > 0u) {
                    --ui->equation_root_index;
                    set_action(ui, CALCULATOR_UI_ACTION_EQUATION_ROOT_SELECTED);
                }
            } else if (down) {
                uint8_t lines = result_line_count(ui->result);
                uint8_t max_scroll = lines > CALCULATOR_UI_RESULT_ROWS ?
                    (uint8_t)(lines - CALCULATOR_UI_RESULT_ROWS) : 0u;
                if (ui->result_scroll < max_scroll) ++ui->result_scroll;
            } else if (ui->result_scroll > 0u) --ui->result_scroll;
        }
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
    if (ui->screen == CALCULATOR_UI_SCREEN_SETUP_ROOT) {
        handle_setup_root_key(ui, row, column);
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
    if (ui->screen == CALCULATOR_UI_SCREEN_RESET) {
        handle_reset_key(ui, row, column);
        return true;
    }
    if (ui->screen == CALCULATOR_UI_SCREEN_MATRIX_TARGET) {
        handle_matrix_target_key(ui, row, column);
        return true;
    }
    if (ui->screen == CALCULATOR_UI_SCREEN_MATRIX_TARGET_OPTIONS) {
        handle_matrix_target_options_key(ui, row, column);
        return true;
    }
    if (ui->screen == CALCULATOR_UI_SCREEN_VECTOR_TARGET) {
        handle_vector_target_key(ui, row, column);
        return true;
    }
    if (ui->screen == CALCULATOR_UI_SCREEN_VECTOR_TARGET_OPTIONS) {
        handle_vector_target_options_key(ui, row, column);
        return true;
    }
    if (ui->screen == CALCULATOR_UI_SCREEN_MATRIX_DIMENSIONS) {
        handle_matrix_dimensions_key(ui, row, column);
        return true;
    }
    if (ui->screen == CALCULATOR_UI_SCREEN_VECTOR_DIMENSIONS) {
        handle_vector_dimensions_key(ui, row, column);
        return true;
    }
    if (ui->screen == CALCULATOR_UI_SCREEN_MATRIX_EDITOR) {
        handle_matrix_editor_key(ui, row, column);
        return true;
    }
    if (ui->screen == CALCULATOR_UI_SCREEN_VECTOR_EDITOR) {
        handle_vector_editor_key(ui, row, column);
        return true;
    }
    if (ui->screen == CALCULATOR_UI_SCREEN_MATRIX_VIEWER) {
        handle_matrix_viewer_key(ui, row, column);
        return true;
    }
    if (ui->screen == CALCULATOR_UI_SCREEN_VECTOR_VIEWER) {
        handle_vector_viewer_key(ui, row, column);
        return true;
    }
    if (ui->screen == CALCULATOR_UI_SCREEN_ADVANCED) {
        if (ui->app == CALCULATOR_UI_APP_TABLE) handle_table_entry_key(ui, row, column);
        else handle_advanced_key(ui, row, column);
        return true;
    }
    if (ui->screen == CALCULATOR_UI_SCREEN_TUTORIAL) {
        handle_tutorial_key(ui, row, column);
        return true;
    }
    if (ui->app == CALCULATOR_UI_APP_BASE_N && ui->base_options) {
        static const char *const operations[6] = {"and", "or", "xor", "xnor", "Not(", "Neg("};
        static const char *const prefixes[4] = {"d", "h", "b", "o"};
        if (row == 5u && column == 4u) {
            ui->base_options = false;
        } else if (row == 0u && column == 2u) {
            ui->base_options_page = 0u;
        } else if (row == 1u && column == 3u) {
            ui->base_options_page = 1u;
        } else if (ui->base_options_page == 0u && row >= 6u && row <= 7u &&
                   column <= 2u) {
            uint8_t item = (uint8_t)((7u - row) * 3u + column);
            (void)insert_text(ui, operations[item]);
            ui->base_options = false;
        } else if (ui->base_options_page == 1u &&
                   ((row == 7u && column <= 2u) ||
                    (row == 6u && column == 0u))) {
            uint8_t item = row == 7u ? column : 3u;
            if (item < 4u) {
                (void)insert_text(ui, prefixes[item]);
                ui->base_options = false;
            }
        }
        consume_modifiers(ui);
        return true;
    }
    if (ui->matrix_options && ui->matrix_options_stage == CALCULATOR_UI_ARRAY_OPTIONS_CNX) {
        bool vector = ui->app == CALCULATOR_UI_APP_VECTOR;
        char key;
        if ((row == 1u && (column == 2u || column == 3u)) ||
            (row == 0u && (column == 2u || column == 3u))) {
            ui->matrix_options_page = row;
        } else if (row == 5u && column == 4u) {
            ui->matrix_options = false;
        } else if (matrix_key_character(row, column, &key) && key >= '1' && key <= '6') {
            unsigned index = (unsigned)(key - '1');
            if (ui->matrix_options_page == 0u && index < 2u) {
                ui->array_target_action = index == 0u ?
                    CALCULATOR_UI_ARRAY_DEFINE : CALCULATOR_UI_ARRAY_EDIT;
                ui->matrix_target = 0u;
                ui->screen = vector ? CALCULATOR_UI_SCREEN_VECTOR_TARGET :
                                      CALCULATOR_UI_SCREEN_MATRIX_TARGET;
                ui->matrix_options = false;
            } else if (ui->matrix_options_page == 0u) {
                char name[5] = {'M', 'a', 't', (char)('A' + index - 2u), '\0'};
                if (vector) memcpy(name, "Vct", 3u);
                (void)insert_text(ui, name);
                ui->matrix_options = false;
            } else {
                static const char *const matrix_ops[] = {"MatAns", "Det(", "Trn(", "Id("};
                static const char *const vector_ops[] = {"VctAns", "·", "AngleV(", "UnitV(", "CrossP("};
                if (index < (vector ? 5u : 4u)) {
                    (void)insert_text(ui, vector ? vector_ops[index] : matrix_ops[index]);
                    ui->matrix_options = false;
                }
            }
        }
        consume_modifiers(ui);
        return true;
    }
    if (ui->app == CALCULATOR_UI_APP_MATRIX && ui->matrix_options) {
        static const char *const variables[5] = {
            "MatA", "MatB", "MatC", "MatD", "MatAns"
        };
        static const char *const operations[5] = {
            "MatA^2", "MatA^3", "Id(2)", "MatA+MatB", "MatA-MatB"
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
        } else if (ui->matrix_options_stage == 0u && number >= 3u && number <= 5u) {
            ui->matrix_options_stage = (uint8_t)(number + 1u);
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
            ui->matrix_options_stage = 7u;
        } else if (ui->matrix_options_stage >= 4u &&
                   ui->matrix_options_stage <= 6u && number >= 1u && number <= 5u) {
            static const char *const names[5] = {
                "MatA", "MatB", "MatC", "MatD", "MatAns"
            };
            const char *function = ui->matrix_options_stage == 4u ? "Det" :
                                   ui->matrix_options_stage == 5u ? "Inv" : "Trn";
            char expression[20];
            (void)snprintf(expression, sizeof(expression), "%s(%s)",
                           function, names[number - 1u]);
            (void)insert_text(ui, expression);
            ui->matrix_options = false;
        } else if (ui->matrix_options_stage == 7u && number >= 1u && number <= 5u) {
            static const char *const names[5] = {
                "MatA", "MatB", "MatC", "MatD", "MatAns"
            };
            char expression[20];
            (void)snprintf(expression, sizeof(expression), "Abs(%s)",
                           names[number - 1u]);
            (void)insert_text(ui, expression);
            ui->matrix_options = false;
        } else if (ui->matrix_options_stage >= 4u &&
                   ui->matrix_options_stage <= 6u && number == 6u) {
            ui->matrix_options_stage = 0u;
        } else if (ui->matrix_options_stage == 7u && number == 6u) {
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
        if (ui->shift && (ui->output == CALCULATOR_UI_OUTPUT_LINEAR || ui->output == CALCULATOR_UI_OUTPUT_LINEAR_DECIMAL)) {
            ui->overwrite_mode = !ui->overwrite_mode;
            consume_modifiers(ui);
            return true;
        }
        if (ui->calc_variable_mask == 0u) {
            copy_expression(ui->history_draft, ui->expression);
            ui->undo_cursor = ui->cursor;
            ui->undo_valid = true;
        }
        delete_left(ui);
        ui->statement_running = false;
        consume_modifiers(ui);
        return true;
    }
    if (row == 5u && column == 4u) {
        if (ui->statistics_calculation && ui->expression[0] == '\0') {
            ui->statistics_calculation = false;
            ui->screen = CALCULATOR_UI_SCREEN_STATISTICS_EDITOR;
            clear_result(ui);
            return true;
        }
        if (ui->expression[0] == '\0' && !ui->result_valid) {
            handle_back_key(ui);
            return true;
        }
        copy_expression(ui->history_draft, ui->expression);
        ui->undo_cursor = ui->cursor;
        ui->undo_valid = true;
        ui->expression[0] = '\0';
        ui->statement_running = false;
        ui->cursor = 0u;
        clear_result(ui);
        leave_history_navigation(ui);
        return true;
    }
    if (ui->shift && row == 5u && column <= 1u) {
        calculator_ui_open_catalog(ui, column == 0u ? 2u : 3u);
        return true;
    }
    if (row == 8u && column == 4u) {
        if (complete_dms_optional_slots(ui, false, 0u) < 0) {
            calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_INPUT_FULL);
            consume_modifiers(ui);
            return true;
        }
        ui->approximate_result = ui->shift;
        set_action(ui, ui->app == CALCULATOR_UI_APP_EQUATION &&
                       ui->advanced_operation == 2u ?
                       CALCULATOR_UI_ACTION_EQUATION_SOLVE_REGISTER :
                       CALCULATOR_UI_ACTION_EVALUATE);
        consume_modifiers(ui);
        return true;
    }
    if (row == 1u && column == 0u) {
        if (ui->app == CALCULATOR_UI_APP_VECTOR) {
            if (ui->shift) {
                ui->matrix_target = 0u;
                ui->screen = CALCULATOR_UI_SCREEN_VECTOR_TARGET;
            } else {
                calculator_ui_open_catalog(ui, 11u);
            }
            consume_modifiers(ui);
            return true;
        } else if (ui->app == CALCULATOR_UI_APP_MATRIX && ui->shift) {
            ui->screen = CALCULATOR_UI_SCREEN_MATRIX_TARGET;
            ui->matrix_target = 0u;
            ui->shift = false;
        } else if (ui->app == CALCULATOR_UI_APP_BASE_N) {
            calculator_ui_open_catalog(ui, 13u);
        }
        else if (ui->app == CALCULATOR_UI_APP_MATRIX) {
            ui->matrix_options = true;
            ui->matrix_options_page = 0u;
            ui->matrix_options_stage = 0u;
        }
        else calculator_ui_open_catalog(ui,
            ui->app == CALCULATOR_UI_APP_STATISTICS && ui->statistics_calculation ? 10u : 0u);
        consume_modifiers(ui);
        return true;
    }
    if (ui->app == CALCULATOR_UI_APP_BASE_N) {
        bool accepted = false;
        uint8_t literal_base = base_prefix_before_cursor(ui);
        uint8_t active_base = literal_base != 0u ? literal_base : ui->base;
        uint8_t base = 0u;
        if (!ui->shift && row == 2u) {
            if (column == 2u) base = 10u;       /* x² / DEC */
            else if (column == 3u) base = 16u;  /* x^y / HEX */
            else if (column == 4u) base = 2u;   /* log / BIN */
            else if (column == 5u) base = 8u;   /* ln / OCT */
        }
        if (base != 0u) {
            ui->base = base;
            set_action(ui, CALCULATOR_UI_ACTION_BASE_CHANGED);
            consume_modifiers(ui);
            return true;
        }
        if (!ui->shift && row == 3u && active_base == 16u) {
            char hex[2] = {(char)('A' + column), '\0'};
            (void)insert_text(ui, hex);
            consume_modifiers(ui);
            return true;
        }
        if (row >= 5u && row <= 8u && column <= 2u) {
            static const uint8_t numeric[4][3] = {{7u,8u,9u},{4u,5u,6u},{1u,2u,3u},{0u,0xffu,0xffu}};
            uint8_t digit = numeric[row - 5u][column];
            if (!accepted) accepted = digit != 0xffu && digit < active_base;
        } else if (!ui->shift &&
                   (row == 6u || row == 7u) &&
                   (column == 3u || column == 4u)) {
            accepted = true;
        } else if (!ui->shift && row == 4u &&
                   (column == 2u || column == 3u)) {
            accepted = true;
        } else if (!ui->shift && row == 3u && column == 0u &&
                   active_base == 10u) {
            accepted = true;
        }
        if (!accepted) {
            consume_modifiers(ui);
            return true;
        }
    }
    if (!ui->shift && row == 1u && column == 4u) {
        (void)insert_template(ui, CALCULATOR_FORMULA_INTEGRAL_TEMPLATE, 5u);
        consume_modifiers(ui);
        return true;
    }
    if (!ui->shift && row == 2u && column == 0u) {
        (void)insert_fraction(ui);
        consume_modifiers(ui);
        return true;
    }
    if (!ui->shift && row == 3u && column == 1u) {
        if (ui->result_valid) { ui->format_selection=4u; set_action(ui,CALCULATOR_UI_ACTION_FORMAT_RESULT); }
        else insert_dms(ui);
        return true;
    }
    if (!ui->shift && row == 2u && column == 3u) {
        (void)insert_power(ui);
        consume_modifiers(ui);
        return true;
    }
    if (ui->app == CALCULATOR_UI_APP_COMPLEX &&
        row == 4u && column == 1u) {
        (void)insert_text(ui, ui->shift ? "∠" : "i");
        consume_modifiers(ui);
        return true;
    }
    if (row == 4u && column == 1u) {
        ui->engineering_reverse = ui->shift;
        set_action(ui, CALCULATOR_UI_ACTION_ENGINEERING);
        consume_modifiers(ui);
        return true;
    }
    text = ui->shift ? shift_for_key(row, column) : primary_for_key(row, column);
    if (text != NULL) {
        if (strcmp(text, "root(") == 0 || strcmp(text, "logbase(") == 0 || strcmp(text, "mix(") == 0 ||
            strcmp(text, "d/dx(") == 0 || strcmp(text, "sum(") == 0 ||
            strcmp(text, "Pol(") == 0 || strcmp(text, "Rec(") == 0) {
            catalog_insert_function(ui, text);
        } else if (strcmp(text, "sqrt(") == 0 || strcmp(text, "cbrt(") == 0) {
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
    consume_modifiers(ui);
    return true;
}

bool calculator_ui_handle_matrix_key(calculator_ui_t *ui, uint8_t row, uint8_t column)
{
    if (ui == NULL || row >= 9u || column >= 6u ||
        (row == 0u && column == 5u) || (row >= 5u && column == 5u)) {
        return false;
    }
    if (!ui->display_enabled) return true;
    calculator_ui_semantic_key_t semantic =
        calculator_ui_semantic_key(row, column, ui->shift, ui->alpha);
    if (semantic == CALCULATOR_UI_SEMANTIC_SHIFT) {
        ui->shift = !ui->shift;
        return true;
    }
    if (semantic == CALCULATOR_UI_SEMANTIC_ALPHA) {
        ui->alpha = !ui->alpha;
        return true;
    }
    bool handled = handle_matrix_command(ui, row, column, semantic);
    consume_modifiers(ui);
    return handled;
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
    ui->message_id = CALCULATOR_UI_MESSAGE_NONE;
    ui->result_valid = true;
    ui->result_format_mask = 0u;
    ui->result_format_mask_valid = false;
    ui->error = false;
    ui->error_cursor_valid = false;
    if (history_supported_app(ui) && ui->history_count != 0u &&
        strcmp(ui->history[0], ui->expression) == 0) {
        copy_text(ui->history_result[0], sizeof(ui->history_result[0]),
                  result);
        ui->history_result_valid[0] = true;
    }
}

void calculator_ui_store_replay(calculator_ui_t *ui)
{
    uint8_t move_count;
    if (!history_supported_app(ui) || ui->expression[0] == '\0') return;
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
        memmove(&ui->history_result[1], &ui->history_result[0],
                (size_t)move_count * CALCULATOR_UI_HISTORY_RESULT_CAPACITY);
        memmove(&ui->history_result_valid[1], &ui->history_result_valid[0],
                (size_t)move_count * sizeof(ui->history_result_valid[0]));
    }
    copy_expression(ui->history[0], ui->expression);
    ui->history_result[0][0] = '\0';
    ui->history_result_valid[0] = false;
    if (ui->history_count < CALCULATOR_UI_HISTORY_CAPACITY) {
        ++ui->history_count;
    }
    leave_history_navigation(ui);
}

uint8_t calculator_ui_setup_item_count(const calculator_ui_t *ui)
{
    if (ui != NULL && ui->setup_group == CALCULATOR_UI_SETUP_GROUP_CALC)
        return 8u;
    if (ui != NULL && ui->setup_group == CALCULATOR_UI_SETUP_GROUP_SYSTEM)
        return 5u;
    return CALCULATOR_UI_SETUP_COUNT;
}

uint8_t calculator_ui_stats_row_limit(const calculator_ui_t *ui)
{
    if (ui == NULL || ui->statistics_columns <= 1u)
        return CALCULATOR_UI_CW_STAT_SINGLE_ROWS;
    if (ui->statistics_columns == 2u)
        return CALCULATOR_UI_CW_STAT_TWO_COLUMN_ROWS;
    return CALCULATOR_UI_CW_STAT_THREE_COLUMN_ROWS;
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
        copy_text(text, capacity, "Norm 1");
    } else if (value == 19u) {
        copy_text(text, capacity, "Fix 0");
    } else if (value == 20u) {
        copy_text(text, capacity, "Sci 10");
    } else if (value == 21u) {
        copy_text(text, capacity, "Norm 2");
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
    ui->result_format_mask = 0u;
    ui->result_format_mask_valid = false;
    ui->error = true;
    ui->error_cursor_valid = false;
    ui->message_id = CALCULATOR_UI_MESSAGE_NONE;
}

const char *calculator_ui_message_id_text(calculator_ui_message_id_t message_id,
                                          bool english)
{
    static const char *const chinese[] = {
        "", "参数错误", "语法错误", "数学错误", "除数为零", "数值溢出",
        "矩阵奇异", "无解", "未收敛", "容量不足", "维数错误", "已取消",
        "没有可存储的数值", "没有统计数据", "统计结果无效", "结果溢出",
        "回归类型无效", "表达式过长", "公式过长", "积分范围无效",
        "积分容差无效", "微分位置无效", "微分容差无效", "仅手动化简可用",
        "无此变量", "输入已满", "矩阵编号错误", "矩阵尺寸错误",
        "矩阵元素无效", "复制源无效", "复制源未定义", "矩阵元素溢出",
        "向量编号错误", "向量元素溢出", "向量维数错误", "向量元素无效",
        "行数超出范围", "单元格数值无效", "频数需为非负整数", "统计列无效",
        "验证模式不支持 SOLVE", "不等式设置无效", "比例形式无效",
        "没有可求解变量", "数据行已满", "没有可删除的数据行", "输入值无效",
        "x值无效", "步长不可用", "数表行已满", "没有可删除的数表行",
        "运算验证不可用", "系数超长", "表达式为空", "公式未完成",
        "请拆分数值分析运算", "不支持此运算"
    };
    static const char *const english_text[] = {
        "", "Argument Error", "Syntax Error", "Math Error", "Divide by Zero",
        "Overflow", "Singular Matrix", "No Solution", "Not Converged",
        "Insufficient Capacity", "Dimension Error", "Cancelled",
        "No Storable Value", "No Statistics Data", "Invalid Statistics Result",
        "Result Overflow", "Invalid Regression Type", "Expression Too Long",
        "Formula Too Long", "Invalid Integral Range", "Invalid Integral Tolerance",
        "Invalid Derivative Position", "Invalid Derivative Tolerance",
        "Manual Simplification Only", "Variable Not Found", "Input Full",
        "Invalid Matrix Index", "Invalid Matrix Size", "Invalid Matrix Element",
        "Invalid Copy Source", "Undefined Copy Source", "Matrix Element Overflow",
        "Invalid Vector Index", "Vector Element Overflow", "Invalid Vector Dimension",
        "Invalid Vector Element", "Row Limit Exceeded", "Invalid Cell Value",
        "Freq: integer >= 0", "Invalid Statistics Column",
        "SOLVE Unavailable in Verify Mode", "Invalid Inequality Setup",
        "Invalid Ratio Form", "No Solvable Variable", "Statistics Data Full",
        "No Statistics Row to Delete", "Invalid Input Value", "Invalid x Value",
        "Step Size Unavailable", "Table Rows Full", "No Table Row to Delete",
        "Verification Unavailable", "Coefficient Too Long", "Expression Is Empty",
        "Incomplete Formula", "No Nested Calculus", "Unsupported Operation"
    };
    size_t count = sizeof(chinese) / sizeof(chinese[0]);
    if ((size_t)message_id >= count) return english ? "Error" : "错误";
    return english ? english_text[message_id] : chinese[message_id];
}

void calculator_ui_set_error_id(calculator_ui_t *ui,
                                calculator_ui_message_id_t message_id)
{
    if (ui == NULL || message_id <= CALCULATOR_UI_MESSAGE_NONE ||
        message_id > CALCULATOR_UI_MESSAGE_UNSUPPORTED_OPERATION) return;
    calculator_ui_set_error(ui, calculator_ui_message_id_text(message_id, false));
    ui->message_id = (uint8_t)message_id;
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

void calculator_ui_set_error_at_id(calculator_ui_t *ui,
                                   calculator_ui_message_id_t message_id,
                                   uint16_t cursor)
{
    if (ui == NULL || message_id <= CALCULATOR_UI_MESSAGE_NONE ||
        message_id > CALCULATOR_UI_MESSAGE_UNSUPPORTED_OPERATION) return;
    calculator_ui_set_error_at(ui,
        calculator_ui_message_id_text(message_id, false), cursor);
    ui->message_id = (uint8_t)message_id;
}

void calculator_ui_clear_message(calculator_ui_t *ui)
{
    if (ui != NULL) {
        ui->message[0] = '\0';
        ui->message_id = CALCULATOR_UI_MESSAGE_NONE;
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
                                       bool calculator_data,
                                       const char *message)
{
    if (ui == NULL) return;
    ui->storage_present = present;
    ui->storage_calculator_data = calculator_data;
    copy_text(ui->storage_message, sizeof(ui->storage_message), message);
}

bool calculator_ui_set_extension_provider(
    calculator_ui_t *ui, uint32_t count,
    calculator_ui_extension_name_fn name_provider, void *context)
{
    /* There is no extension chooser anymore: the firmware links at most one
     * ROM-resident native app, so any larger count is a product-level bug. */
    if (ui == NULL || (count != 0u && name_provider == NULL) || count > 1u) {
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

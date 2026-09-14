#include "calculator_controller.h"

#include "calculator_formula.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void set_status_error(calculator_controller_t *controller, calc_status_t status)
{
    calculator_ui_set_error(controller->ui, calculator_engine_status_text(status));
}

static void set_status_error_at(calculator_controller_t *controller,
                                const calc_error_info_t *error)
{
    if (error == NULL) return;
    calculator_ui_set_error_at(controller->ui,
                               calculator_engine_status_text(error->status),
                               (uint16_t)error->position);
}

static bool parse_csv_values(const char *text, double *values, size_t capacity,
                             size_t *count)
{
    const char *cursor = text;
    size_t used = 0u;
    if (text == NULL || values == NULL || count == NULL || capacity == 0u) {
        return false;
    }
    while (*cursor != '\0') {
        char *end;
        double value;
        while (*cursor == ' ' || *cursor == '\t') ++cursor;
        if (*cursor == '\0' || used >= capacity) return false;
        value = strtod(cursor, &end);
        if (end == cursor || !isfinite(value)) return false;
        values[used++] = value;
        cursor = end;
        while (*cursor == ' ' || *cursor == '\t') ++cursor;
        if (*cursor == '\0') break;
        if (*cursor != ',') return false;
        ++cursor;
    }
    *count = used;
    return used != 0u;
}

static bool format_number(double value, char *text, size_t capacity)
{
    return calculator_engine_format_real(value, text, capacity) == CALC_OK;
}

static bool parse_vector_field(const char *text, calc_vector_t *vector)
{
    double values[3];
    size_t count;
    if (!parse_csv_values(text, values, 3u, &count) ||
        (count != 2u && count != 3u)) return false;
    return calculator_vector_set(vector, (uint8_t)count, values) == CALC_OK;
}

static void advanced_error(calculator_controller_t *controller,
                           const char *message)
{
    calculator_ui_t *ui = controller->ui;
    ui->advanced_result[0] = '\0';
    ui->advanced_result_valid = false;
    calculator_ui_set_error(ui, message);
}

static bool advanced_result(calculator_controller_t *controller,
                            const char *text)
{
    calculator_ui_t *ui = controller->ui;
    size_t length;
    if (text == NULL) return false;
    length = strlen(text);
    if (length >= sizeof(ui->advanced_result)) return false;
    memcpy(ui->advanced_result, text, length + 1u);
    ui->advanced_result_valid = true;
    ui->message[0] = '\0';
    ui->error = false;
    ui->result[0] = '\0';
    ui->result_valid = false;
    return true;
}

static bool append_advanced_text(char *destination, size_t capacity,
                                 size_t *used, const char *text)
{
    size_t length;
    if (destination == NULL || used == NULL || text == NULL) return false;
    length = strlen(text);
    if (*used >= capacity || length >= capacity - *used) return false;
    memcpy(destination + *used, text, length);
    *used += length;
    destination[*used] = '\0';
    return true;
}

static calc_status_t evaluate_advanced(calculator_controller_t *controller)
{
    calculator_ui_t *ui = controller->ui;
    char output[CALCULATOR_UI_RESULT_CAPACITY];
    output[0] = '\0';
    if (ui->app == CALCULATOR_UI_APP_VECTOR) {
        calc_vector_t left;
        calc_vector_t right;
        calc_vector_t vector;
        double scalar;
        if (!parse_vector_field(ui->advanced_fields[0], &left) ||
            !parse_vector_field(ui->advanced_fields[1], &right)) {
            return CALC_ERROR_ARGUMENT;
        }
        switch (ui->advanced_operation) {
        case 0u: if (calculator_vector_add(&left, &right, &vector) != CALC_OK) return CALC_ERROR_DIMENSION; break;
        case 1u: if (calculator_vector_subtract(&left, &right, &vector) != CALC_OK) return CALC_ERROR_DIMENSION; break;
        case 2u: if (calculator_vector_dot(&left, &right, &scalar) != CALC_OK) return CALC_ERROR_DIMENSION; break;
        case 3u: if (calculator_vector_cross(&left, &right, &vector) != CALC_OK) return CALC_ERROR_DIMENSION; break;
        case 4u: if (calculator_vector_magnitude(&left, &scalar) != CALC_OK) return CALC_ERROR_DOMAIN; break;
        case 5u: if (calculator_vector_normalize(&left, &vector) != CALC_OK) return CALC_ERROR_DOMAIN; break;
        default: if (calculator_vector_angle(&left, &right, controller->engine.angle, &scalar) != CALC_OK) return CALC_ERROR_DOMAIN; break;
        }
        if (ui->advanced_operation == 2u || ui->advanced_operation >= 4u) {
            if (!format_number(scalar, output, sizeof(output))) return CALC_ERROR_OVERFLOW;
        } else {
            int written = vector.dimension == 2u ?
                snprintf(output, sizeof(output), "(%g,%g)", vector.value[0], vector.value[1]) :
                snprintf(output, sizeof(output), "(%g,%g,%g)", vector.value[0], vector.value[1], vector.value[2]);
            if (written < 0 || (size_t)written >= sizeof(output)) return CALC_ERROR_OVERFLOW;
        }
    } else if (ui->app == CALCULATOR_UI_APP_STATISTICS) {
        double values[CALC_ENGINE_STAT_CAPACITY];
        size_t count;
        calc_statistics_summary_t summary;
        calc_regression_t regression;
        calc_regression_type_t type;
        calc_statistics_t statistics;
        size_t index;
        if (!parse_csv_values(ui->advanced_fields[0], values,
                              CALC_ENGINE_STAT_CAPACITY, &count)) {
            return CALC_ERROR_ARGUMENT;
        }
        calculator_statistics_clear(&statistics, ui->advanced_operation != 0u);
        if (ui->advanced_operation == 0u) {
            for (index = 0u; index < count; ++index) {
                if (calculator_statistics_add(&statistics, values[index], 0.0) != CALC_OK) return CALC_ERROR_CAPACITY;
            }
            if (calculator_statistics_summarize(&statistics, &summary) != CALC_OK) return CALC_ERROR_ARGUMENT;
            if (!format_number(summary.mean_x, output, sizeof(output))) return CALC_ERROR_OVERFLOW;
            {
                char suffix[64];
                size_t used = strlen(output);
                int written = snprintf(suffix, sizeof(suffix), "  n=%u sd=%g", (unsigned)summary.n, summary.sample_stddev_x);
                if (written < 0 || (size_t)written >= sizeof(suffix) ||
                    !append_advanced_text(output, sizeof(output), &used, suffix)) return CALC_ERROR_OVERFLOW;
            }
        } else {
            if ((count & 1u) != 0u || count < 4u) return CALC_ERROR_ARGUMENT;
            for (index = 0u; index < count; index += 2u) {
                if (calculator_statistics_add(&statistics, values[index], values[index + 1u]) != CALC_OK) return CALC_ERROR_CAPACITY;
            }
            type = ui->advanced_operation == 1u ? CALC_REGRESSION_LINEAR : CALC_REGRESSION_QUADRATIC;
            if (calculator_statistics_regression(&statistics, type, &regression) != CALC_OK) return CALC_ERROR_DOMAIN;
            if (type == CALC_REGRESSION_LINEAR) {
                if (snprintf(output, sizeof(output), "y=%g*x%+g r=%g", regression.a, regression.b, regression.correlation) < 0) return CALC_ERROR_OVERFLOW;
            } else if (snprintf(output, sizeof(output), "y=%g*x^2%+g*x%+g", regression.a, regression.b, regression.c) < 0) return CALC_ERROR_OVERFLOW;
        }
    } else if (ui->app == CALCULATOR_UI_APP_TABLE ||
               ui->app == CALCULATOR_UI_APP_SPREADSHEET) {
        double start;
        double end;
        double step;
        calc_table_row_t rows[16];
        size_t count;
        size_t index;
        size_t used = 0u;
        if (ui->advanced_fields[0][0] == '\0' ||
            !ui->advanced_fields[2][0] || !ui->advanced_fields[3][0] ||
            !ui->advanced_fields[4][0] ||
            !parse_csv_values(ui->advanced_fields[2], &start, 1u, &count) ||
            !parse_csv_values(ui->advanced_fields[3], &end, 1u, &count) ||
            !parse_csv_values(ui->advanced_fields[4], &step, 1u, &count) ||
            step == 0.0) return CALC_ERROR_ARGUMENT;
        if (calculator_table_generate(&controller->engine, ui->advanced_fields[0],
                                       ui->advanced_fields[1], start, end, step,
                                       rows, sizeof(rows) / sizeof(rows[0]),
                                       &count) != CALC_OK) return CALC_ERROR_CAPACITY;
        for (index = 0u; index < count && index < 4u; ++index) {
            char line[48];
            int written = snprintf(line, sizeof(line), "%g:%g", rows[index].x, rows[index].f);
            if (written < 0 || (size_t)written >= sizeof(line)) return CALC_ERROR_OVERFLOW;
            if (index != 0u && !append_advanced_text(output, sizeof(output), &used, "\n")) return CALC_ERROR_OVERFLOW;
            if (!append_advanced_text(output, sizeof(output), &used, line)) return CALC_ERROR_OVERFLOW;
        }
    } else if (ui->app == CALCULATOR_UI_APP_EQUATION) {
        /* an+bn linear system: "2" plus rows a,b,c meaning a*x+b*y=c. */
        double rows_parsed[5];
        size_t parsed = 0u;
        double dimension_value;
        unsigned dimension;
        const char *variables = "xyzw";
        double coefficients[4][4] = {{0.0}};
        double constants[4] = {0.0};
        double solution[4] = {0.0};
        size_t index;
        size_t used = 0u;
        if (!parse_csv_values(ui->advanced_fields[0], &dimension_value, 1u,
                              &parsed) ||
            dimension_value < 2.0 || dimension_value > 4.0) {
            return CALC_ERROR_ARGUMENT;
        }
        dimension = (unsigned)dimension_value;
        for (index = 0u; index < dimension; ++index) {
            unsigned column;
            if (!parse_csv_values(ui->advanced_fields[1 + index], rows_parsed,
                                  dimension + 1u, &parsed) ||
                parsed != (size_t)dimension + 1u) {
                return CALC_ERROR_ARGUMENT;
            }
            for (column = 0u; column < dimension; ++column) {
                coefficients[index][column] = rows_parsed[column];
            }
            constants[index] = rows_parsed[dimension];
        }
        if (calculator_solve_linear((uint8_t)dimension,
                                    (const double (*)[4])coefficients,
                                    (const double *)constants,
                                    solution) != CALC_OK) {
            return CALC_ERROR_NO_SOLUTION;
        }
        for (index = 0u; index < dimension; ++index) {
            char line[64];
            int written = snprintf(line, sizeof(line), "%c=%g", variables[index],
                                   solution[index]);
            if (written < 0 || (size_t)written >= sizeof(line) ||
                (index != 0u && !append_advanced_text(output, sizeof(output),
                                                      &used, "\n")) ||
                !append_advanced_text(output, sizeof(output), &used, line)) {
                return CALC_ERROR_OVERFLOW;
            }
        }
    } else if (ui->app == CALCULATOR_UI_APP_INEQUALITY) {
        double coefficients[5] = {0.0};
        size_t count;
        calc_inequality_solution_t solution;
        size_t index;
        size_t used = 0u;
        if (!parse_csv_values(ui->advanced_fields[0], coefficients, 5u, &count) ||
            count < 2u || count > 5u) return CALC_ERROR_ARGUMENT;
        if (calculator_solve_inequality((uint8_t)(count - 1u), coefficients,
                                         (calc_relation_t)ui->advanced_operation,
                                         &solution) != CALC_OK) return CALC_ERROR_DOMAIN;
        if (solution.all_real) {
            if (!advanced_result(controller, "all real")) return CALC_ERROR_OVERFLOW;
            return CALC_OK;
        }
        if (solution.empty) {
            if (!advanced_result(controller, "empty")) return CALC_OK;
            return CALC_OK;
        }
        for (index = 0u; index < solution.count; ++index) {
            char line[64];
            int written = snprintf(line, sizeof(line), "%s%g,%g%s",
                solution.interval[index].lower_infinite ? "(-inf," : "[",
                solution.interval[index].lower,
                solution.interval[index].upper,
                solution.interval[index].upper_infinite ? ",inf)" : "]");
            if (written < 0 || (size_t)written >= sizeof(line) ||
                (index != 0u && !append_advanced_text(output, sizeof(output),
                                                       &used, "\n")) ||
                !append_advanced_text(output, sizeof(output), &used, line)) {
                return CALC_ERROR_OVERFLOW;
            }
        }
    } else if (ui->app == CALCULATOR_UI_APP_RATIO) {
        double values[4];
        size_t count;
        double result;
        if (!parse_csv_values(ui->advanced_fields[0], &values[0], 1u, &count) ||
            !parse_csv_values(ui->advanced_fields[1], &values[1], 1u, &count) ||
            !parse_csv_values(ui->advanced_fields[2], &values[2], 1u, &count) ||
            !parse_csv_values(ui->advanced_fields[3], &values[3], 1u, &count)) return CALC_ERROR_ARGUMENT;
        if ((ui->advanced_operation == 0u ? calculator_ratio_solve_x_over_d(values[0], values[1], values[3], &result) : calculator_ratio_solve_c_over_x(values[0], values[1], values[2], &result)) != CALC_OK) return CALC_ERROR_DIVIDE_BY_ZERO;
        if (!format_number(result, output, sizeof(output))) return CALC_ERROR_OVERFLOW;
    } else {
        return CALC_ERROR_ARGUMENT;
    }
    return advanced_result(controller, output) ? CALC_OK : CALC_ERROR_OVERFLOW;
}

static uint16_t incomplete_formula_cursor(const calculator_ui_t *ui)
{
    uint16_t index;
    uint16_t length;
    if (ui == NULL) return 0u;
    length = (uint16_t)strlen(ui->expression);
    for (index = 0u; index + 1u < length; ++index) {
        if (ui->expression[index] == CALCULATOR_FORMULA_GROUP_OPEN &&
            ui->expression[index + 1u] == CALCULATOR_FORMULA_GROUP_CLOSE) {
            return (uint16_t)(index + 1u);
        }
    }
    return ui->cursor <= length ? ui->cursor : length;
}

static bool matrix_name(const char *text, calc_matrix_t **matrix,
                        calculator_engine_t *engine)
{
    unsigned index;
    if (text == NULL || matrix == NULL || engine == NULL ||
        strncmp(text, "Mat", 3u) != 0) return false;
    if (strlen(text) == 4u && text[3] >= 'A' && text[3] <= 'D') {
        index = (unsigned)(text[3] - 'A');
    } else if (strcmp(text, "MatAns") == 0) {
        *matrix = &engine->matrix_ans;
        return true;
    } else return false;
    *matrix = &engine->matrix[index];
    return true;
}

static calc_status_t matrix_format_snapshot(const calc_matrix_t *matrix,
                                             char values[CALCULATOR_UI_MATRIX_CELL_COUNT]
                                                       [CALCULATOR_UI_MATRIX_CELL_CAPACITY])
{
    uint8_t row;
    uint8_t column;
    if (matrix == NULL || matrix->rows == 0u || matrix->columns == 0u) {
        return CALC_ERROR_ARGUMENT;
    }
    for (row = 0u; row < matrix->rows; ++row) {
        for (column = 0u; column < matrix->columns; ++column) {
            calc_status_t status = calculator_engine_format_real(
                matrix->value[row][column],
                values[(size_t)row * matrix->columns + column],
                CALCULATOR_UI_MATRIX_CELL_CAPACITY);
            if (status != CALC_OK) return status;
        }
    }
    return CALC_OK;
}

static void show_matrix(calculator_controller_t *controller,
                        const calc_matrix_t *matrix, uint8_t view_target)
{
    char values[CALCULATOR_UI_MATRIX_CELL_COUNT]
               [CALCULATOR_UI_MATRIX_CELL_CAPACITY];
    const char *pointers[CALCULATOR_UI_MATRIX_CELL_COUNT];
    uint16_t index;
    if (matrix_format_snapshot(matrix, values) != CALC_OK) {
        set_status_error(controller, CALC_ERROR_OVERFLOW);
        return;
    }
    for (index = 0u; index < (uint16_t)matrix->rows * matrix->columns; ++index) {
        pointers[index] = values[index];
    }
    calculator_ui_set_matrix_snapshot(controller->ui, matrix->rows,
                                      matrix->columns, pointers);
    controller->ui->matrix_view_target = view_target;
    controller->ui->screen = CALCULATOR_UI_SCREEN_MATRIX_VIEWER;
    calculator_ui_clear_message(controller->ui);
    controller->ui->result[0] = '\0';
    controller->ui->result_valid = false;
}

static calc_status_t evaluate_matrix_expression(calculator_controller_t *controller,
                                                 const char *expression,
                                                 bool *handled)
{
    calculator_engine_t *engine = &controller->engine;
    calc_matrix_t *left;
    calc_matrix_t *right;
    calc_matrix_t result;
    const char *operator_position;
    char left_name[8];
    char right_name[8];
    size_t left_length;
    double determinant;
    char determinant_text[CALCULATOR_UI_RESULT_CAPACITY];
    if (handled != NULL) *handled = false;
    if (expression == NULL || controller->ui->app != CALCULATOR_UI_APP_MATRIX) {
        return CALC_OK;
    }
    if (matrix_name(expression, &left, engine)) {
        engine->matrix_ans = *left;
        show_matrix(controller, &engine->matrix_ans,
                    strlen(expression) == 4u && expression[3] >= 'A' &&
                    expression[3] <= 'D' ?
                    (uint8_t)(expression[3] - 'A') : CALC_ENGINE_MATRIX_SLOTS);
        if (handled != NULL) *handled = true;
        return CALC_OK;
    }
    if (strlen(expression) >= 5u && strncmp(expression, "Det(", 4u) == 0 &&
        expression[strlen(expression) - 1u] == ')') {
        char name[8];
        size_t length = strlen(expression) - 5u;
        if (length >= sizeof(name)) return CALC_ERROR_SYNTAX;
        memcpy(name, expression + 4u, length);
        name[length] = '\0';
        if (!matrix_name(name, &left, engine)) return CALC_ERROR_SYNTAX;
        if (calculator_matrix_determinant(left, &determinant) != CALC_OK) {
            return CALC_ERROR_DIMENSION;
        }
        engine->ans = determinant;
        if (calculator_engine_format_real(determinant, determinant_text,
                                          sizeof(determinant_text)) != CALC_OK) {
            return CALC_ERROR_OVERFLOW;
        }
        calculator_ui_set_result(controller->ui, determinant_text);
        controller->scalar_result_value = determinant;
        controller->scalar_result_valid = true;
        controller->scalar_result_fraction = false;
        if (handled != NULL) *handled = true;
        return CALC_OK;
    }
    if (strlen(expression) >= 5u &&
        (strncmp(expression, "Inv(", 4u) == 0 ||
         strncmp(expression, "Trn(", 4u) == 0) &&
        expression[strlen(expression) - 1u] == ')') {
        char name[8];
        size_t length = strlen(expression) - 5u;
        calc_status_t status;
        if (length >= sizeof(name)) return CALC_ERROR_SYNTAX;
        memcpy(name, expression + 4u, length);
        name[length] = '\0';
        if (!matrix_name(name, &left, engine)) return CALC_ERROR_SYNTAX;
        status = expression[0] == 'I' ? calculator_matrix_inverse(left, &result) :
                 calculator_matrix_transpose(left, &result);
        if (status != CALC_OK) return status;
        engine->matrix_ans = result;
        show_matrix(controller, &engine->matrix_ans, CALC_ENGINE_MATRIX_SLOTS);
        if (handled != NULL) *handled = true;
        return CALC_OK;
    }
    if (strlen(expression) >= 6u && strncmp(expression, "Id(", 3u) == 0 &&
        expression[strlen(expression) - 1u] == ')') {
        char size_text[8];
        double size_value;
        size_t size_length = strlen(expression) - 4u;
        if (size_length == 0u || size_length >= sizeof(size_text)) return CALC_ERROR_SYNTAX;
        memcpy(size_text, expression + 3u, size_length);
        size_text[size_length] = '\0';
        if (calculator_engine_eval_real(&controller->engine, size_text, false, 0.0,
                                        &size_value) != CALC_OK ||
            size_value < 1.0 || size_value > CALC_ENGINE_MAX_MATRIX_SIZE ||
            floor(size_value) != size_value) return CALC_ERROR_DIMENSION;
        if (calculator_matrix_identity((uint8_t)size_value, &result) != CALC_OK) {
            return CALC_ERROR_DIMENSION;
        }
        engine->matrix_ans = result;
        show_matrix(controller, &engine->matrix_ans, CALC_ENGINE_MATRIX_SLOTS);
        if (handled != NULL) *handled = true;
        return CALC_OK;
    }
    operator_position = strpbrk(expression, "+-*");
    if (operator_position == NULL) return CALC_OK;
    left_length = (size_t)(operator_position - expression);
    if (left_length == 0u || left_length >= sizeof(left_name) ||
        strlen(operator_position + 1u) >= sizeof(right_name)) return CALC_ERROR_SYNTAX;
    memcpy(left_name, expression, left_length);
    left_name[left_length] = '\0';
    strcpy(right_name, operator_position + 1u);
    {
        bool left_matrix = matrix_name(left_name, &left, engine);
        bool right_matrix = matrix_name(right_name, &right, engine);
        if (!left_matrix || !right_matrix) {
            double scalar;
            if (*operator_position != '*') return CALC_ERROR_SYNTAX;
            if (left_matrix && !right_matrix) {
                if (calculator_engine_eval_real(engine, right_name, false, 0.0,
                                                &scalar) != CALC_OK ||
                    calculator_matrix_scale(left, scalar, &result) != CALC_OK) {
                    return CALC_ERROR_SYNTAX;
                }
            } else if (!left_matrix && right_matrix) {
                if (calculator_engine_eval_real(engine, left_name, false, 0.0,
                                                &scalar) != CALC_OK ||
                    calculator_matrix_scale(right, scalar, &result) != CALC_OK) {
                    return CALC_ERROR_SYNTAX;
                }
            } else {
                return CALC_ERROR_SYNTAX;
            }
            engine->matrix_ans = result;
            show_matrix(controller, &engine->matrix_ans, CALC_ENGINE_MATRIX_SLOTS);
            if (handled != NULL) *handled = true;
            return CALC_OK;
        }
    }
    if (*operator_position == '+') {
        if (calculator_matrix_add(left, right, &result) != CALC_OK) return CALC_ERROR_DIMENSION;
    } else if (*operator_position == '-') {
        if (calculator_matrix_subtract(left, right, &result) != CALC_OK) return CALC_ERROR_DIMENSION;
    } else if (calculator_matrix_multiply(left, right, &result) != CALC_OK) {
        return CALC_ERROR_DIMENSION;
    }
    engine->matrix_ans = result;
    show_matrix(controller, &engine->matrix_ans, CALC_ENGINE_MATRIX_SLOTS);
    if (handled != NULL) *handled = true;
    return CALC_OK;
}

static calc_status_t format_base_float(double value, unsigned base,
                                       char *text, size_t capacity)
{
    static const char digits[] = "0123456789ABCDEF";
    char integer_text[48];
    size_t length;
    double magnitude;
    uint32_t integer;
    double fraction;
    uint8_t precision = base == 2u ? 16u : base == 8u ? 11u : base == 16u ? 8u : 10u;
    uint8_t index;
    calc_status_t status;
    if (base == 10u) return calculator_engine_format_real(value, text, capacity);
    if (value < -4294967295.0 || value > 4294967295.0) return CALC_ERROR_OVERFLOW;
    magnitude = value < 0.0 ? -value : value;
    integer = (uint32_t)floor(magnitude);
    status = calculator_base_format((int32_t)integer, base, integer_text, sizeof(integer_text));
    if (status != CALC_OK) return status;
    length = strlen(integer_text);
    if (length + precision + 3u > capacity) return CALC_ERROR_CAPACITY;
    if (value < 0.0) {
        memmove(integer_text + 1u, integer_text, length + 1u);
        integer_text[0] = '-';
        ++length;
    }
    memcpy(text, integer_text, length);
    fraction = magnitude - floor(magnitude);
    if (fraction < 1.0e-12) { text[length] = '\0'; return CALC_OK; }
    text[length++] = '.';
    for (index = 0u; index < precision; ++index) {
        unsigned digit;
        fraction *= (double)base;
        digit = (unsigned)floor(fraction + 1.0e-12);
        if (digit >= base) digit = base - 1u;
        text[length++] = digits[digit];
        fraction -= digit;
    }
    while (length > 0u && text[length - 1u] == '0') --length;
    if (length > 0u && text[length - 1u] == '.') --length;
    text[length] = '\0';
    return CALC_OK;
}

static bool split_integral_call(const char *expression,
                                char *integrand, size_t integrand_capacity,
                                char *lower, size_t lower_capacity,
                                char *upper, size_t upper_capacity)
{
    size_t length;
    size_t argument_start;
    size_t comma[2];
    size_t comma_count = 0u;
    size_t index;
    unsigned depth = 0u;
    char *destinations[3] = {integrand, lower, upper};
    size_t capacities[3] = {integrand_capacity, lower_capacity, upper_capacity};
    if (expression == NULL || integrand == NULL || lower == NULL || upper == NULL ||
        strncmp(expression, "int(", 4u) != 0) return false;
    length = strlen(expression);
    if (length < 7u || expression[length - 1u] != ')') return false;
    for (index = 4u; index + 1u < length; ++index) {
        if (expression[index] == '(') ++depth;
        else if (expression[index] == ')') {
            if (depth == 0u) return false;
            --depth;
        } else if (expression[index] == ',' && depth == 0u) {
            if (comma_count >= 2u) return false;
            comma[comma_count++] = index;
        }
    }
    if (depth != 0u || comma_count != 2u) return false;
    argument_start = 4u;
    for (index = 0u; index < 3u; ++index) {
        size_t argument_end = index == 0u ? comma[0] :
                              index == 1u ? comma[1] : length - 1u;
        size_t argument_length = argument_end - argument_start;
        if (argument_length == 0u || argument_length + 1u > capacities[index]) return false;
        memcpy(destinations[index], expression + argument_start, argument_length);
        destinations[index][argument_length] = '\0';
        argument_start = argument_end + 1u;
    }
    return true;
}

static bool split_call(const char *expression, const char *name,
                       char args[][CALCULATOR_UI_EXPRESSION_CAPACITY],
                       size_t max_args, size_t *arg_count)
{
    size_t name_length = strlen(name);
    size_t length;
    size_t argument_start;
    size_t index;
    unsigned depth = 0u;
    size_t count = 0u;
    bool complete = false;
    if (expression == NULL || name == NULL || args == NULL || arg_count == NULL ||
        strncmp(expression, name, name_length) != 0) return false;
    length = strlen(expression);
    if (length < name_length + 3u || expression[name_length] != '(' ||
        expression[length - 1u] != ')') return false;
    argument_start = name_length + 1u;
    for (index = argument_start; index + 1u < length; ++index) {
        if (expression[index] == '(') ++depth;
        else if (expression[index] == ')') --depth;
        else if (expression[index] == ',' && depth == 0u) {
            size_t argument_length = index - argument_start;
            if (count >= max_args || argument_length == 0u ||
                argument_length + 1u > CALCULATOR_UI_EXPRESSION_CAPACITY) return false;
            memcpy(args[count], expression + argument_start, argument_length);
            args[count][argument_length] = '\0';
            ++count;
            argument_start = index + 1u;
        }
    }
    if (depth != 0u) return false;
    {
        size_t argument_length = length - 1u - argument_start;
        if (count >= max_args || argument_length == 0u ||
            argument_length + 1u > CALCULATOR_UI_EXPRESSION_CAPACITY) return false;
        memcpy(args[count], expression + argument_start, argument_length);
        args[count][argument_length] = '\0';
        ++count;
    }
    *arg_count = count;
    complete = count > 0u;
    return complete;
}

/* FX-991 display format: Norm keeps the automatic formatter, Fix rounds to
   n decimals and Sci prints n decimal places with an explicit exponent. */
static calc_status_t format_display_result(const calculator_controller_t *controller,
                                           double value, char *result,
                                           size_t capacity)
{
    unsigned format = controller->ui->number_format;
    if (format == 0u) {
        return calculator_engine_format_real(value, result, capacity);
    }
    if (format <= 9u) {
        /* Fix shows trailing zeros, so the fixed formatter is used directly. */
        return calculator_engine_format_real_fixed(value, format, result, capacity);
    }
    return calculator_engine_format_real_sci(value, format - 9u, result, capacity);
}

/* ENG shows the last result with the exponent locked to multiples of three;
   each press steps one engineering decade (FX-991 ENG key). */
static calc_status_t format_engineering(const calculator_controller_t *controller,
                                        char *result, size_t capacity)
{
    double value = controller->scalar_result_value;
    int steps = controller->engineering_steps;
    double exponent;
    double mantissa;
    char mantissa_text[40];
    char exponent_text[16];
    calc_status_t status;
    int written;
    if (value == 0.0 || !isfinite(value)) {
        return calculator_engine_format_real(value, result, capacity);
    }
    exponent = floor(log10(fabs(value)) / 3.0) * 3.0 + 3.0 * (double)steps;
    mantissa = value / pow(10.0, exponent);
    while (fabs(mantissa) >= 1000.0) { mantissa /= 1000.0; exponent += 3.0; }
    while (fabs(mantissa) < 1.0) { mantissa *= 1000.0; exponent -= 3.0; }
    status = calculator_engine_format_real(mantissa, mantissa_text,
                                           sizeof(mantissa_text));
    if (status != CALC_OK) return status;
    written = snprintf(exponent_text, sizeof(exponent_text), "e%+d", (int)exponent);
    if (written < 0 || (size_t)written >= sizeof(exponent_text)) {
        return CALC_ERROR_CAPACITY;
    }
    if (strlen(mantissa_text) + strlen(exponent_text) + 1u > capacity) {
        return CALC_ERROR_CAPACITY;
    }
    strcpy(result, mantissa_text);
    strcat(result, exponent_text);
    return CALC_OK;
}

/* Export the editor expression and auto-close unclosed parentheses before
   evaluating, like the FX-991: pressing = on "sqrt(7/4" computes sqrt(7/4). */
static bool export_complete_expression(const calculator_ui_t *ui, char *destination,
                                       size_t capacity)
{
    size_t length;
    size_t index;
    unsigned depth = 0u;
    if (!calculator_formula_export_expression(ui->expression, destination,
                                              capacity)) {
        return false;
    }
    length = strlen(destination);
    for (index = 0u; index < length; ++index) {
        if (destination[index] == '(') ++depth;
        else if (destination[index] == ')' && depth != 0u) --depth;
    }
    while (depth != 0u) {
        if (length + 2u > capacity) return false;
        destination[length++] = ')';
        --depth;
    }
    destination[length] = '\0';
    return true;
}

static void evaluate(calculator_controller_t *controller)
{
    calculator_ui_t *ui = controller->ui;
    calc_status_t status;
    char expression[CALCULATOR_UI_EXPRESSION_CAPACITY];
    char result[CALCULATOR_UI_RESULT_CAPACITY];
    char integrand[CALCULATOR_UI_EXPRESSION_CAPACITY];
    char lower[CALCULATOR_UI_EXPRESSION_CAPACITY];
    char upper[CALCULATOR_UI_EXPRESSION_CAPACITY];
    calc_error_info_t error_info = {CALC_OK, 0u};
    bool has_error_position = false;

    if (ui->expression[0] == '\0') {
        calculator_ui_set_error_at(ui, "表达式为空", 0u);
        return;
    }
    if (!export_complete_expression(ui, expression, sizeof(expression))) {
        calculator_ui_set_error_at(ui, "公式未完成",
                                   incomplete_formula_cursor(ui));
        return;
    }
    {
        bool matrix_handled = false;
        status = evaluate_matrix_expression(controller, expression, &matrix_handled);
        if (status != CALC_OK) {
            set_status_error(controller, status);
            return;
        }
        if (matrix_handled) {
            calculator_ui_store_replay(ui);
            return;
        }
    }
    if (strncmp(expression, "d/dx(", 5u) == 0) {
        char args[2][CALCULATOR_UI_EXPRESSION_CAPACITY];
        size_t arg_count = 0u;
        double point;
        double value;
        status = CALC_OK;
        if (!split_call(expression, "d/dx(", args, 2u, &arg_count) || arg_count != 2u) {
            status = CALC_ERROR_SYNTAX;
        } else if ((status = calculator_engine_eval_real(
                        &controller->engine, args[1], false, 0.0, &point)) == CALC_OK) {
            status = calculator_engine_derivative(&controller->engine, args[0], point,
                                                  &value);
        }
        if (status == CALC_OK) {
            status = format_display_result(controller, value, result, sizeof(result));
            if (status == CALC_OK) {
                controller->scalar_result_value = value;
                controller->scalar_result_valid = true;
                controller->scalar_result_fraction = false;
            }
        }
    } else if (strncmp(expression, "sum(", 4u) == 0) {
        char args[3][CALCULATOR_UI_EXPRESSION_CAPACITY];
        size_t arg_count = 0u;
        double lower_bound = 0.0;
        double upper_bound = 0.0;
        double total = 0.0;
        double x = 0.0;
        status = CALC_OK;
        if (!split_call(expression, "sum(", args, 3u, &arg_count) || arg_count != 3u) {
            status = CALC_ERROR_SYNTAX;
        }
        if (status == CALC_OK) {
            status = calculator_engine_eval_real(&controller->engine, args[1], false,
                                                 0.0, &lower_bound);
        }
        if (status == CALC_OK) {
            status = calculator_engine_eval_real(&controller->engine, args[2], false,
                                                 0.0, &upper_bound);
        }
        if (status == CALC_OK && (upper_bound < lower_bound ||
                                  upper_bound - lower_bound > 10000.0)) {
            status = CALC_ERROR_ARGUMENT;
        }
        for (x = ceil(lower_bound); status == CALC_OK && x <= upper_bound; x += 1.0) {
            double term;
            status = calculator_engine_eval_real(&controller->engine, args[0], true, x,
                                                 &term);
            if (status == CALC_OK) total += term;
        }
        if (status == CALC_OK) {
            status = format_display_result(controller, total, result, sizeof(result));
            if (status == CALC_OK) {
                controller->scalar_result_value = total;
                controller->scalar_result_valid = true;
                controller->scalar_result_fraction = false;
            }
        }
    } else if (split_integral_call(expression, integrand, sizeof(integrand),
                             lower, sizeof(lower), upper, sizeof(upper))) {
        double lower_value;
        double upper_value;
        double value;
        status = calculator_engine_eval_real(&controller->engine, lower, false, 0.0,
                                             &lower_value);
        if (status == CALC_OK) {
            status = calculator_engine_eval_real(&controller->engine, upper, false, 0.0,
                                                 &upper_value);
        }
        if (status == CALC_OK) {
            status = calculator_engine_integrate(&controller->engine, integrand,
                                                 lower_value, upper_value, &value);
        }
        if (status == CALC_OK) {
            status = format_display_result(controller, value, result, sizeof(result));
            if (status == CALC_OK) {
                controller->scalar_result_value = value;
                controller->scalar_result_valid = true;
                controller->scalar_result_fraction = false;
            }
        }
    } else if (strchr(expression, '=') != NULL &&
        (ui->app == CALCULATOR_UI_APP_CALCULATE ||
         ui->app == CALCULATOR_UI_APP_EQUATION)) {
        calc_equation_solution_t solution;
        status = calculator_engine_solve_equation(&controller->engine,
                                                  expression,
                                                  controller->solve_initial,
                                                  &solution);
        if (status == CALC_OK) {
            status = calculator_engine_format_equation_solution(
                &solution, controller->engine.angle, result, sizeof(result));
        }
        if (status == CALC_OK && solution.type == CALC_EQUATION_ROOTS &&
            solution.root_count != 0u) {
            controller->solve_initial = solution.roots[0].real;
        }
    } else if (ui->app == CALCULATOR_UI_APP_COMPLEX) {
        calc_complex_t value;
        status = calculator_engine_eval_complex_detailed(&controller->engine,
                                                         expression, &value,
                                                         &error_info);
        has_error_position = status != CALC_OK;
        if (status == CALC_OK) {
            status = calculator_engine_format_complex(value, controller->engine.angle,
                                                      controller->complex_polar_output,
                                                      result, sizeof(result));
        }
    } else if (ui->app == CALCULATOR_UI_APP_BASE_N) {
        int32_t value;
        status = calculator_base_evaluate(expression, controller->base, &value);
        if (status == CALC_OK) {
            status = calculator_base_format(value, controller->base,
                                            result, sizeof(result));
            if (status == CALC_OK) {
                controller->base_value = value;
                controller->base_value_valid = true;
                controller->base_float_valid = false;
            }
        } else {
            double floating;
            status = calculator_engine_eval_real_detailed(
                &controller->engine, expression, false, 0.0, &floating,
                &error_info);
            has_error_position = status != CALC_OK;
            if (status == CALC_OK) {
                status = format_base_float(floating, controller->base,
                                           result, sizeof(result));
                if (status == CALC_OK) {
                    controller->base_float_value = floating;
                    controller->base_float_valid = true;
                    controller->base_value_valid = false;
                }
            }
        }
    } else if (ui->app < CALCULATOR_UI_BUILTIN_APP_COUNT) {
        double value;
        status = calculator_engine_eval_real_detailed(
            &controller->engine, expression, false, 0.0, &value, &error_info);
        has_error_position = status != CALC_OK;
        if (status == CALC_OK) {
            status = format_display_result(controller, value, result, sizeof(result));
            if (status == CALC_OK) {
                controller->scalar_result_value = value;
                controller->scalar_result_valid = true;
                controller->scalar_result_fraction = false;
            }
        }
    } else {
        /* Extension program execution is dispatched by the platform VM task. */
        return;
    }
    if (status == CALC_OK) {
        controller->engineering_steps = 0;
        calculator_ui_store_replay(ui);
        calculator_ui_set_result(ui, result);
    }
    else if (has_error_position) set_status_error_at(controller, &error_info);
    else set_status_error(controller, status);
}

void calculator_controller_init(calculator_controller_t *controller, calculator_ui_t *ui)
{
    if (controller == NULL) return;
    memset(controller, 0, sizeof(*controller));
    controller->ui = ui;
    controller->solve_initial = 0.0;
    controller->base = 10u;
    calculator_engine_init(&controller->engine);
}

void calculator_controller_set_solve_initial(calculator_controller_t *controller, double value)
{
    if (controller != NULL) controller->solve_initial = value;
}

void calculator_controller_set_base(calculator_controller_t *controller, unsigned base)
{
    if (controller != NULL && (base == 2u || base == 8u || base == 10u || base == 16u)) {
        controller->base = base;
        if (controller->ui != NULL) controller->ui->base = (uint8_t)base;
    }
}

void calculator_controller_set_complex_polar(calculator_controller_t *controller, bool enabled)
{
    if (controller != NULL) controller->complex_polar_output = enabled;
}

static void reset_session(calculator_controller_t *controller)
{
    uint8_t index;
    controller->solve_initial = 0.0;
    controller->base = 10u;
    controller->base_value = 0;
    controller->base_value_valid = false;
    controller->base_float_value = 0.0;
    controller->base_float_valid = false;
    controller->complex_polar_output = false;
    controller->scalar_result_value = 0.0;
    controller->scalar_result_valid = false;
    controller->scalar_result_fraction = false;
    controller->engineering_steps = 0;
    for (index = 0u; index < 6u; ++index) controller->engine.variable[index] = 0.0;
    for (index = 0u; index < 3u; ++index) controller->engine.extra_variable[index] = 0.0;
}

/* STO/RCL wait for the letter chosen in the UI (ui->memory_letter).  The
   stored value is the displayed result, or the freshly evaluated expression
   when nothing has been computed yet, matching the FX-991 flow. */
static calc_status_t memory_source_value(calculator_controller_t *controller,
                                         double *value)
{
    char expression[CALCULATOR_UI_EXPRESSION_CAPACITY];
    /* The freshly entered expression wins, like the FX-991; the displayed
       result is only the fallback when the input line is empty. */
    if (controller->ui->expression[0] != '\0' &&
        export_complete_expression(controller->ui, expression,
                                   sizeof(expression))) {
        return calculator_engine_eval_real(&controller->engine, expression, false, 0.0,
                                           value);
    }
    if (controller->scalar_result_valid) {
        *value = controller->scalar_result_value;
        return CALC_OK;
    }
    return CALC_ERROR_ARGUMENT;
}

static void handle_memory_action(calculator_controller_t *controller,
                                 calculator_ui_action_t action)
{
    calculator_ui_t *ui = controller->ui;
    char name = ui->memory_letter;
    double value;
    calc_status_t status;
    char result[CALCULATOR_UI_RESULT_CAPACITY];
    if (action == CALCULATOR_UI_ACTION_MEMORY_PLUS ||
        action == CALCULATOR_UI_ACTION_MEMORY_MINUS) {
        status = memory_source_value(controller, &value);
        if (status == CALC_OK) {
            controller->engine.extra_variable[2] +=
                action == CALCULATOR_UI_ACTION_MEMORY_PLUS ? value : -value;
            status = format_display_result(controller, value, result, sizeof(result));
        }
        if (status == CALC_OK) calculator_ui_set_result(ui, result);
        else set_status_error(controller, status);
        return;
    }
    if (name < 'A' || (name > 'F' && name != 'X' && name != 'Y' && name != 'M')) {
        calculator_ui_set_error(ui, "无此变量");
        return;
    }
    if (action == CALCULATOR_UI_ACTION_MEMORY_STORE) {
        status = memory_source_value(controller, &value);
        if (status == CALC_OK) {
            status = calculator_engine_set_variable(&controller->engine, name, value);
        }
        if (status == CALC_OK) {
            status = format_display_result(controller, value, result, sizeof(result));
        }
        if (status == CALC_OK) calculator_ui_set_result(ui, result);
        else set_status_error(controller, status);
        return;
    }
    /* RCL inserts the stored value as text at the cursor. */
    status = calculator_engine_get_variable(&controller->engine, name, &value);
    if (status == CALC_OK) {
        status = format_display_result(controller, value, result, sizeof(result));
    }
    if (status == CALC_OK) {
        if (!calculator_ui_insert_text(ui, result)) {
            calculator_ui_set_error(ui, "输入已满");
        }
    } else {
        set_status_error(controller, status);
    }
}

calculator_ui_action_t calculator_controller_process(calculator_controller_t *controller)
{
    calculator_ui_action_t action;
    if (controller == NULL || controller->ui == NULL) return CALCULATOR_UI_ACTION_NONE;
    controller->engine.angle = (calc_angle_t)controller->ui->angle;
    action = calculator_ui_take_action(controller->ui);
    if (action == CALCULATOR_UI_ACTION_MATRIX_TARGET_SELECTED) {
        calc_matrix_t *matrix;
        char snapshot[CALCULATOR_UI_MATRIX_CELL_COUNT]
                    [CALCULATOR_UI_MATRIX_CELL_CAPACITY];
        const char *pointers[CALCULATOR_UI_MATRIX_CELL_COUNT];
        uint16_t index;
        if (controller->ui->matrix_target >= CALC_ENGINE_MATRIX_SLOTS) {
            calculator_ui_set_error(controller->ui, "矩阵编号错误");
        } else {
            matrix = &controller->engine.matrix[controller->ui->matrix_target];
            if (matrix->rows != 0u && matrix->columns != 0u) {
                controller->ui->matrix_rows = matrix->rows;
                controller->ui->matrix_columns = matrix->columns;
                if (matrix_format_snapshot(matrix, snapshot) == CALC_OK) {
                    for (index = 0u; index < (uint16_t)matrix->rows * matrix->columns;
                         ++index) pointers[index] = snapshot[index];
                    calculator_ui_set_matrix_snapshot(
                        controller->ui, matrix->rows, matrix->columns, pointers);
                }
            }
        }
    } else if (action == CALCULATOR_UI_ACTION_MATRIX_DIMENSIONS_COMMIT) {
        double values[CALCULATOR_UI_MATRIX_CELL_COUNT] = {0.0};
        calc_matrix_t *matrix;
        if (controller->ui->matrix_target >= CALC_ENGINE_MATRIX_SLOTS) {
            calculator_ui_set_error(controller->ui, "矩阵编号错误");
        } else {
            matrix = &controller->engine.matrix[controller->ui->matrix_target];
            if (matrix->rows == controller->ui->matrix_rows &&
                matrix->columns == controller->ui->matrix_columns) {
                uint8_t row;
                uint8_t column;
                for (row = 0u; row < matrix->rows; ++row) {
                    for (column = 0u; column < matrix->columns; ++column) {
                        values[(size_t)row * matrix->columns + column] =
                            matrix->value[row][column];
                    }
                }
            }
            if (calculator_matrix_set(matrix, controller->ui->matrix_rows,
                                      controller->ui->matrix_columns, values) != CALC_OK) {
                calculator_ui_set_error(controller->ui, "矩阵尺寸错误");
            } else {
                char snapshot[CALCULATOR_UI_MATRIX_CELL_COUNT]
                            [CALCULATOR_UI_MATRIX_CELL_CAPACITY];
                const char *pointers[CALCULATOR_UI_MATRIX_CELL_COUNT];
                uint16_t index;
                (void)matrix_format_snapshot(matrix, snapshot);
                for (index = 0u; index < (uint16_t)matrix->rows * matrix->columns; ++index) {
                    pointers[index] = snapshot[index];
                }
                calculator_ui_set_matrix_snapshot(controller->ui, matrix->rows,
                                                  matrix->columns, pointers);
                controller->ui->matrix_view_target = controller->ui->matrix_target;
            }
        }
    } else if (action == CALCULATOR_UI_ACTION_MATRIX_CELL_COMMIT) {
        calc_matrix_t *matrix;
        double value;
        char expression[CALCULATOR_UI_MATRIX_CELL_CAPACITY];
        if (controller->ui->matrix_target >= CALC_ENGINE_MATRIX_SLOTS) {
            calculator_ui_set_error(controller->ui, "矩阵编号错误");
        } else {
            matrix = &controller->engine.matrix[controller->ui->matrix_target];
            if (calculator_formula_export_expression(controller->ui->matrix_cell_input,
                                                     expression, sizeof(expression)) &&
                calculator_engine_eval_real(&controller->engine, expression, false, 0.0,
                                            &value) == CALC_OK) {
                matrix->value[controller->ui->matrix_row][controller->ui->matrix_column] = value;
                calculator_ui_matrix_cell_committed(controller->ui);
                if (controller->ui->screen == CALCULATOR_UI_SCREEN_MATRIX_VIEWER) {
                    show_matrix(controller, matrix, controller->ui->matrix_target);
                }
            } else {
                calculator_ui_set_error(controller->ui, "矩阵元素无效");
            }
        }
    } else if (action == CALCULATOR_UI_ACTION_APP_CHANGED) {
        if (controller->ui->app == CALCULATOR_UI_APP_MATRIX) {
            controller->ui->matrix_target = 0u;
            controller->ui->matrix_rows = 2u;
            controller->ui->matrix_columns = 2u;
            controller->ui->matrix_dimension_field = 0u;
            controller->ui->screen = CALCULATOR_UI_SCREEN_MATRIX_TARGET;
        }
    } else if (action == CALCULATOR_UI_ACTION_ADVANCED_EVALUATE) {
        calc_status_t status = evaluate_advanced(controller);
        if (status != CALC_OK) {
            advanced_error(controller, calculator_engine_status_text(status));
        }
    } else if (action == CALCULATOR_UI_ACTION_RESET) {
        reset_session(controller);
    } else if (action == CALCULATOR_UI_ACTION_TOGGLE_RESULT_FORMAT) {
        char result[CALCULATOR_UI_RESULT_CAPACITY];
        calc_status_t status;
        if (controller->scalar_result_valid && controller->ui->result_valid &&
            (controller->ui->app == CALCULATOR_UI_APP_CALCULATE ||
             controller->ui->app == CALCULATOR_UI_APP_MATRIX)) {
            if (controller->scalar_result_fraction) {
                status = format_display_result(controller, controller->scalar_result_value,
                                               result, sizeof(result));
            } else {
                status = calculator_engine_format_fraction(controller->scalar_result_value,
                                                           result, sizeof(result));
                /* Irrational or otherwise unsuitable values stay decimal. */
                if (status == CALC_ERROR_DOMAIN) return action;
            }
            if (status == CALC_OK) {
                controller->scalar_result_fraction =
                    !controller->scalar_result_fraction;
                calculator_ui_set_result(controller->ui, result);
            } else {
                set_status_error(controller, status);
            }
        }
    } else if (action == CALCULATOR_UI_ACTION_EVALUATE) {
        evaluate(controller);
    } else if (action == CALCULATOR_UI_ACTION_ENGINEERING) {
        char result[CALCULATOR_UI_RESULT_CAPACITY];
        calc_status_t status;
        if (!controller->scalar_result_valid || !controller->ui->result_valid) {
            return action;
        }
        ++controller->engineering_steps;
        status = format_engineering(controller, result, sizeof(result));
        if (status == CALC_OK) calculator_ui_set_result(controller->ui, result);
        else --controller->engineering_steps;
    } else if (action == CALCULATOR_UI_ACTION_MEMORY_PLUS ||
               action == CALCULATOR_UI_ACTION_MEMORY_MINUS ||
               action == CALCULATOR_UI_ACTION_MEMORY_STORE ||
               action == CALCULATOR_UI_ACTION_MEMORY_RECALL) {
        handle_memory_action(controller, action);
    } else if (action == CALCULATOR_UI_ACTION_SOLVE) {
        calc_equation_solution_t solution;
        char expression[CALCULATOR_UI_EXPRESSION_CAPACITY];
        char result[CALCULATOR_UI_RESULT_CAPACITY];
        calc_status_t status;
        if (!export_complete_expression(controller->ui, expression,
                                        sizeof(expression))) {
            calculator_ui_set_error(controller->ui, "公式未完成");
            return action;
        }
        status = calculator_engine_solve_equation(
            &controller->engine, expression, controller->solve_initial, &solution);
        if (status == CALC_OK) {
            status = calculator_engine_format_equation_solution(
                &solution, controller->engine.angle, result, sizeof(result));
        }
        if (status == CALC_OK) {
            if (solution.type == CALC_EQUATION_ROOTS &&
                solution.root_count != 0u) {
                controller->solve_initial = solution.roots[0].real;
            }
            calculator_ui_store_replay(controller->ui);
            calculator_ui_set_result(controller->ui, result);
        } else {
            set_status_error(controller, status);
        }
    } else if (action == CALCULATOR_UI_ACTION_OPEN_CALC) {
        calculator_ui_set_error(controller->ui, "请输入变量值");
    } else if (action == CALCULATOR_UI_ACTION_OPEN_OPTIONS) {
        calculator_ui_set_error(controller->ui, "此处无选项");
    } else if (action == CALCULATOR_UI_ACTION_BASE_CHANGED) {
        char result[CALCULATOR_UI_RESULT_CAPACITY];
        calc_status_t status;
        controller->base = controller->ui->base;
        if (controller->base_float_valid) {
            status = format_base_float(controller->base_float_value, controller->base,
                                       result, sizeof(result));
            if (status == CALC_OK) calculator_ui_set_result(controller->ui, result);
            else set_status_error(controller, status);
        } else if (controller->base_value_valid) {
            status = calculator_base_format(controller->base_value, controller->base,
                                            result, sizeof(result));
            if (status == CALC_OK) calculator_ui_set_result(controller->ui, result);
            else set_status_error(controller, status);
        }
    }
    return action;
}

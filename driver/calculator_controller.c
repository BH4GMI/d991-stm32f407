#include "calculator_controller.h"

#include "calculator_formula.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool acquire_numeric_job_context(calculator_controller_t *controller,
                                        size_t size, size_t alignment);
static void release_numeric_job_context(calculator_controller_t *controller);

#if !defined(__arm__) && !defined(__thumb__)
static void *host_workspace_allocate(void *context, size_t size,
                                     size_t alignment)
{
    void *memory;
    (void)context;
    if (size == 0u || alignment == 0u) return NULL;
    memory = malloc(size);
    if (memory != NULL && ((uintptr_t)memory % alignment) != 0u) {
        free(memory);
        return NULL;
    }
    return memory;
}

static void host_workspace_release(void *context, void *memory, size_t size)
{
    (void)context;
    (void)size;
    free(memory);
}
#endif

typedef struct {
    calculator_controller_workspace_release_fn release;
    void *owner;
    uint8_t data[];
} matrix_bank_allocation_t;

static void *matrix_bank_data(const calculator_controller_t *controller)
{
    matrix_bank_allocation_t *allocation = controller->matrix_bank_memory;
    return allocation != NULL ? allocation->data : NULL;
}

static size_t matrix_bank_size(const calculator_controller_t *controller)
{
    return controller->matrix_bank_memory != NULL ?
        calculator_matrix_bank_context_size_v1() : 0u;
}

static calc_status_t ensure_matrix_bank(calculator_controller_t *controller)
{
    matrix_bank_allocation_t *allocation;
    calc_status_t status;
    size_t size = sizeof(*allocation) + calculator_matrix_bank_context_size_v1();
    if (controller->matrix_bank_memory != NULL) return CALC_OK;
    if (controller->workspace_allocate == NULL || controller->workspace_release == NULL)
        return CALC_ERROR_CAPACITY;
    allocation = controller->workspace_allocate(controller->workspace_context,
        size, _Alignof(matrix_bank_allocation_t));
    if (allocation == NULL) return CALC_ERROR_CAPACITY;
    status = calculator_matrix_bank_init_v1(allocation->data,
        calculator_matrix_bank_context_size_v1(), 1u);
    if (status != CALC_OK) {
        controller->workspace_release(controller->workspace_context, allocation, size);
        return status;
    }
    allocation->release = controller->workspace_release;
    allocation->owner = controller->workspace_context;
    controller->matrix_bank_memory = allocation;
    return CALC_OK;
}

static void release_matrix_bank(calculator_controller_t *controller)
{
    matrix_bank_allocation_t *allocation = controller->matrix_bank_memory;
    if (allocation == NULL) return;
    controller->matrix_bank_memory = NULL;
    allocation->release(allocation->owner, allocation,
        sizeof(*allocation) + calculator_matrix_bank_context_size_v1());
}

static calc_status_t matrix_component_decimal(const calculator_controller_t *controller,
    uint8_t slot, uint8_t row, uint8_t column, calc_decimal_t *value)
{
    return calculator_matrix_bank_get_component_v1(matrix_bank_data(controller),
        matrix_bank_size(controller), &controller->engine, slot, row, column, value);
}

static void clear_scalar_decimal_memories(calculator_controller_t *controller)
{
    memset(&controller->engine.decimal_ans, 0, sizeof(controller->engine.decimal_ans));
    memset(controller->engine.decimal_variable, 0, sizeof(controller->engine.decimal_variable));
    memset(controller->engine.decimal_extra_variable, 0,
           sizeof(controller->engine.decimal_extra_variable));
    controller->engine.decimal_valid_mask = 0x03ffu;
    controller->engine.decimal_reserved = 0u;
}

static calc_status_t format_display_result(const calculator_controller_t *controller,
    double value, char *result, size_t capacity);
static calc_status_t format_display_decimal_result(
    const calculator_controller_t *controller, const calc_decimal_t *decimal,
    double value, char *result, size_t capacity);
static void scalar_result_clear_decimal(calculator_controller_t *controller);
static void scalar_result_capture_engine_decimal(calculator_controller_t *controller,
                                                 double value);
static void update_result_format_mask(calculator_controller_t *controller);
static void capture_equation_roots(calculator_ui_t *ui,
    const calc_equation_solution_t *solution, bool from_advanced);
static calc_status_t render_equation_roots(calculator_controller_t *controller,
    const calc_equation_solution_t *solution, char *output,
    size_t output_capacity, char *selected, size_t selected_capacity);
static calc_status_t refresh_equation_roots(calculator_controller_t *controller,
                                            bool advanced_result_page);
static calc_status_t format_engineering(const calculator_controller_t *controller,
                                        char *result, size_t capacity);
static bool export_complete_expression(const calculator_ui_t *ui,
    char *destination, size_t capacity);
static void restore_calculus_ans(calculator_controller_t *controller);

static calc_status_t format_base_result(int32_t value, unsigned base,
                                         char *text, size_t capacity)
{
    calc_status_t status = calculator_base_format(value, base, text, capacity);
    size_t width = base == 2u ? 32u : base == 8u ? 11u : base == 16u ? 8u : 0u;
    if (status != CALC_OK || width == 0u) return status;
    size_t length = strlen(text);
    if (width >= capacity) return CALC_ERROR_CAPACITY;
    if (width > length) {
        memmove(text + width - length, text, length + 1u);
        memset(text, '0', width - length);
    }
    return CALC_OK;
}

static void scalar_result_clear_decimal(calculator_controller_t *controller)
{
    if (controller != NULL) controller->scalar_result_decimal_valid = false;
}

static void scalar_result_capture_engine_decimal(calculator_controller_t *controller,
                                                 double value)
{
    if (controller == NULL) return;
    controller->scalar_result_decimal_valid = false;
    if ((controller->engine.decimal_valid_mask & 1u) != 0u &&
        controller->engine.ans == value) {
        controller->scalar_result_decimal = controller->engine.decimal_ans;
        controller->scalar_result_decimal_valid = true;
    }
}

static calc_status_t store_scalar_result_variable(
    calculator_controller_t *controller, char name, double value)
{
    if (controller->scalar_result_decimal_valid &&
        controller->scalar_result_valid &&
        controller->scalar_result_value == value) {
        return calculator_engine_set_variable_decimal_v1(&controller->engine, name,
            &controller->scalar_result_decimal);
    }
    return calculator_engine_set_variable(&controller->engine, name, value);
}

static calculator_ui_message_id_t status_message_id(calc_status_t status)
{
    switch (status) {
    case CALC_ERROR_ARGUMENT: return CALCULATOR_UI_MESSAGE_ARGUMENT;
    case CALC_ERROR_SYNTAX: return CALCULATOR_UI_MESSAGE_SYNTAX;
    case CALC_ERROR_DOMAIN: return CALCULATOR_UI_MESSAGE_DOMAIN;
    case CALC_ERROR_DIVIDE_BY_ZERO: return CALCULATOR_UI_MESSAGE_DIVIDE_BY_ZERO;
    case CALC_ERROR_OVERFLOW: return CALCULATOR_UI_MESSAGE_OVERFLOW;
    case CALC_ERROR_SINGULAR: return CALCULATOR_UI_MESSAGE_SINGULAR;
    case CALC_ERROR_NO_SOLUTION: return CALCULATOR_UI_MESSAGE_NO_SOLUTION;
    case CALC_ERROR_NOT_CONVERGED: return CALCULATOR_UI_MESSAGE_NOT_CONVERGED;
    case CALC_ERROR_CAPACITY: return CALCULATOR_UI_MESSAGE_CAPACITY;
    case CALC_ERROR_DIMENSION: return CALCULATOR_UI_MESSAGE_DIMENSION;
    case CALC_ERROR_CANCELLED: return CALCULATOR_UI_MESSAGE_CANCELLED;
    case CALC_ERROR_UNSUPPORTED: return CALCULATOR_UI_MESSAGE_UNSUPPORTED_OPERATION;
    case CALC_OK:
    default: return CALCULATOR_UI_MESSAGE_ARGUMENT;
    }
}

static void set_status_error(calculator_controller_t *controller,
                             calc_status_t status)
{
    calculator_ui_set_error_id(controller->ui, status_message_id(status));
}

static void set_status_error_at(calculator_controller_t *controller,
                                const calc_error_info_t *error)
{
    if (error == NULL) return;
    calculator_ui_set_error_at_id(controller->ui,
        status_message_id(error->status), (uint16_t)error->position);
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

static calc_status_t evaluate_ui_real(calculator_controller_t *controller,
                                      const char *expression, bool has_x,
                                      double x, double *value,
                                      calc_error_info_t *error)
{
    if (controller->ui != NULL &&
        controller->ui->app < CALCULATOR_UI_BUILTIN_APP_COUNT) {
        return calculator_engine_eval_real_cw_detailed(&controller->engine,
            expression, has_x, x, value, error);
    }
    return calculator_engine_eval_real_detailed(&controller->engine,
        expression, has_x, x, value, error);
}

/* Parameter evaluation must not replace Ans while evaluating its parent. */
static calc_status_t evaluate_parameter(calculator_controller_t *controller,
                                         const char *expression, double *value)
{
    double ans = controller->engine.ans;
    calc_complex_t complex_ans = controller->engine.complex_ans;
    calc_decimal_t decimal_ans = controller->engine.decimal_ans;
    uint16_t decimal_valid_mask = controller->engine.decimal_valid_mask;
    calc_status_t status = evaluate_ui_real(controller, expression, false,
        0.0, value, NULL);
    controller->engine.ans = ans;
    controller->engine.complex_ans = complex_ans;
    controller->engine.decimal_ans = decimal_ans;
    controller->engine.decimal_valid_mask = decimal_valid_mask;
    return status;
}

static calc_status_t evaluate_parameter_decimal(
    calculator_controller_t *controller, const char *expression,
    calc_decimal_t *value)
{
    double ans = controller->engine.ans;
    calc_complex_t complex_ans = controller->engine.complex_ans;
    calc_decimal_t decimal_ans = controller->engine.decimal_ans;
    uint16_t decimal_valid_mask = controller->engine.decimal_valid_mask;
    calc_status_t status = calculator_engine_eval_simple_cw_decimal(
        &controller->engine, expression, value);
    controller->engine.ans = ans;
    controller->engine.complex_ans = complex_ans;
    controller->engine.decimal_ans = decimal_ans;
    controller->engine.decimal_valid_mask = decimal_valid_mask;
    return status;
}

static bool parse_vector_field(const char *text, calc_vector_t *vector)
{
    double values[3];
    size_t count;
    if (!parse_csv_values(text, values, 3u, &count) ||
        (count != 2u && count != 3u)) return false;
    return calculator_vector_set(vector, (uint8_t)count, values) == CALC_OK;
}

static void advanced_error_id(calculator_controller_t *controller,
                              calculator_ui_message_id_t message_id)
{
    calculator_ui_t *ui = controller->ui;
    ui->advanced_result[0] = '\0';
    ui->advanced_result_valid = false;
    ui->equation_roots_valid = false;
    ui->equation_roots_from_advanced = false;
    ui->equation_root_count = 0u;
    ui->equation_root_index = 0u;
    ui->result_format_mask = 0u;
    ui->result_format_mask_valid = false;
    ui->equation_solve_continue_prompt = false;
    calculator_ui_set_error_id(ui, message_id);
}

static void advanced_error_status(calculator_controller_t *controller,
                                  calc_status_t status)
{
    advanced_error_id(controller, status_message_id(status));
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
    ui->message_id = CALCULATOR_UI_MESSAGE_NONE;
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

static calc_status_t solve_advanced_polynomial(const calculator_ui_t *ui,
    calc_equation_solution_t *solution)
{
    double coefficients[5];
    size_t count = 0u;
    if (!parse_csv_values(ui->advanced_fields[1], coefficients, 5u, &count) ||
        count < 3u || count > 5u) return CALC_ERROR_ARGUMENT;
    memset(solution, 0, sizeof(*solution));
    solution->degree = (uint8_t)(count - 1u);
    solution->root_count = solution->degree;
    solution->type = CALC_EQUATION_ROOTS;
    solution->polynomial = true;
    calc_status_t status = calculator_polynomial_roots(solution->degree, coefficients,
                                                        solution->roots);
    if (status != CALC_OK) return status;
    /* In the quadratic form, x1 is the plus-square-root branch. Keep the
       engine's stable numerical roots and only order them for this form. */
    if (solution->degree == 2u) {
        double branch_difference = solution->roots[0].imag != solution->roots[1].imag ?
            solution->roots[0].imag - solution->roots[1].imag :
            solution->roots[0].real - solution->roots[1].real;
        if ((coefficients[0] > 0.0 && branch_difference < 0.0) ||
            (coefficients[0] < 0.0 && branch_difference > 0.0)) {
            calc_complex_t first = solution->roots[0];
            solution->roots[0] = solution->roots[1];
            solution->roots[1] = first;
        }
    }
    return status;
}

static calc_status_t solve_equation_root_source(
    calculator_controller_t *controller, calc_equation_solution_t *solution)
{
    calculator_ui_t *ui = controller->ui;
    if (ui->app == CALCULATOR_UI_APP_EQUATION &&
        ui->equation_roots_from_advanced && ui->advanced_operation == 1u) {
        return solve_advanced_polynomial(ui, solution);
    }
    {
        char expression[CALCULATOR_UI_EXPRESSION_CAPACITY];
        if (!export_complete_expression(ui, expression, sizeof(expression)))
            return CALC_ERROR_ARGUMENT;
        return calculator_engine_solve_equation(&controller->engine,
            expression, controller->solve_initial, solution);
    }
}

static calc_status_t format_ui_equation(calculator_controller_t *controller,
    const calc_equation_solution_t *solution, char *output, size_t capacity)
{
    size_t used=0u;
    unsigned index;
    if (solution->type != CALC_EQUATION_ROOTS) return calculator_engine_format_equation_solution(solution,controller->engine.angle,output,capacity);
    output[0]='\0';
    for (index=0u;index<solution->root_count && index<4u;++index) {
        char number[64];
        char label[8];
        calc_status_t status = fabs(solution->roots[index].imag) < 1e-10 ?
            format_display_result(controller,solution->roots[index].real,number,sizeof(number)) :
            calculator_engine_format_complex(solution->roots[index],controller->engine.angle,false,number,sizeof(number));
        if (status != CALC_OK) return status;
        (void)snprintf(label,sizeof(label),"%sx%u=",index == 0u ? "" : "\n",index+1u);
        if (!append_advanced_text(output,capacity,&used,label) || !append_advanced_text(output,capacity,&used,number)) return CALC_ERROR_CAPACITY;
    }
    return CALC_OK;
}

static void capture_equation_roots(calculator_ui_t *ui,
    const calc_equation_solution_t *solution, bool from_advanced)
{
    uint8_t index;
    if (ui == NULL || solution == NULL ||
        solution->type != CALC_EQUATION_ROOTS || solution->root_count == 0u) {
        if (ui != NULL) {
            ui->equation_roots_valid = false;
            ui->equation_roots_from_advanced = false;
            ui->equation_root_count = 0u;
            ui->equation_root_index = 0u;
        }
        return;
    }
    ui->equation_root_count = solution->root_count >
        CALCULATOR_UI_EQUATION_ROOT_CAPACITY ?
        CALCULATOR_UI_EQUATION_ROOT_CAPACITY : solution->root_count;
    ui->equation_root_index = 0u;
    ui->equation_roots_valid = true;
    ui->equation_roots_from_advanced = from_advanced;
    for (index = 0u; index < CALCULATOR_UI_EQUATION_ROOT_CAPACITY; ++index) {
        ui->equation_root_format[index] = 0xffu;
    }
    ui->result_format_mask = 0u;
    ui->result_format_mask_valid = false;
}

static size_t table_verify_slot(const calculator_ui_t *ui, size_t row,
                                uint8_t table_column)
{
    return ui->table_type == 1u ? row * 2u +
        (table_column == 2u ? 1u : 0u) : row;
}

static void table_verify_clear_row(calculator_ui_t *ui, size_t row)
{
    size_t first_slot = ui->table_type == 1u ? row * 2u : row;
    if (first_slot < 60u)
        ui->table_verify_valid_mask &= ~(UINT64_C(1) << first_slot);
    if (ui->table_type == 1u && first_slot + 1u < 60u)
        ui->table_verify_valid_mask &= ~(UINT64_C(1) << (first_slot + 1u));
}

static bool table_verify_value_valid(const calculator_ui_t *ui, size_t slot)
{
    return slot < 60u && (ui->table_verify_valid_mask &
        (UINT64_C(1) << slot)) != 0u;
}

static void clear_table_data(calculator_controller_t *controller)
{
    calculator_ui_t *ui = controller->ui;
    ui->table_count = 0u;
    ui->table_row = 0u;
    ui->table_verify_valid_mask = 0u;
    ui->table_cell_editing = false;
    ui->table_cell_input[0] = '\0';
    ui->table_tools = false;
    ui->table_tools_page = 0u;
    ui->advanced_result[0] = '\0';
    ui->advanced_result_valid = false;
    controller->table_grid_initialized = false;
    controller->table_range_valid = false;
    memset(controller->table_x_values, 0,
           sizeof(controller->table_x_values));
}

static void clear_table_range_keep_type(calculator_controller_t *controller)
{
    calculator_ui_t *ui = controller->ui;
    ui->table_range_settings_valid = true;
    ui->table_saved_type = ui->table_type;
    ui->table_saved_range[0] = 1.0;
    ui->table_saved_range[1] = 5.0;
    ui->table_saved_range[2] = 1.0;
    controller->table_last_start = 0.0;
    controller->table_last_end = 0.0;
    controller->table_last_step = 0.0;
}

static calc_status_t evaluate_advanced(calculator_controller_t *controller)
{
    calculator_ui_t *ui = controller->ui;
    char output[CALCULATOR_UI_RESULT_CAPACITY];
    char selected_root[64];
    output[0] = '\0';
    ui->equation_roots_valid = false;
    ui->equation_roots_from_advanced = false;
    ui->equation_root_count = 0u;
    ui->equation_root_index = 0u;
    ui->result_format_mask_valid = false;
    if (ui->app == CALCULATOR_UI_APP_VECTOR) {
        calc_vector_t left;
        calc_vector_t right;
        calc_vector_t vector;
        double scalar;
        if (!parse_vector_field(ui->advanced_fields[0], &left) ||
            ((ui->advanced_operation < 4u || ui->advanced_operation == 6u) &&
             !parse_vector_field(ui->advanced_fields[1], &right))) {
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
        if (ui->advanced_operation == 2u || ui->advanced_operation == 4u ||
            ui->advanced_operation == 6u) {
            if (format_display_result(controller, scalar, output,
                                      sizeof(output)) != CALC_OK)
                return CALC_ERROR_OVERFLOW;
        } else {
            int written = vector.dimension == 2u ?
                snprintf(output, sizeof(output), "(%g,%g)", vector.value[0], vector.value[1]) :
                snprintf(output, sizeof(output), "(%g,%g,%g)", vector.value[0], vector.value[1], vector.value[2]);
            if (written < 0 || (size_t)written >= sizeof(output)) return CALC_ERROR_OVERFLOW;
        }
    } else if (ui->app == CALCULATOR_UI_APP_STATISTICS) {
        double values[CALC_ENGINE_STAT_CAPACITY];
        double frequencies[CALC_ENGINE_STAT_CAPACITY];
        size_t count;
        size_t frequency_count = 0u;
        calc_statistics_summary_t summary;
        calc_regression_t regression;
        calc_regression_type_t type;
        calc_statistics_t *statistics = &controller->engine.statistics;
        size_t index;
        bool paired = ui->advanced_operation != 0u;
        size_t observations;
        static const calc_regression_type_t types[] = {
            CALC_REGRESSION_LINEAR, CALC_REGRESSION_LINEAR, CALC_REGRESSION_QUADRATIC,
            CALC_REGRESSION_LOGARITHMIC, CALC_REGRESSION_EXPONENTIAL,
            CALC_REGRESSION_EXPONENTIAL_BASE, CALC_REGRESSION_POWER, CALC_REGRESSION_INVERSE
        };
        if (!parse_csv_values(ui->advanced_fields[0], values,
                              CALC_ENGINE_STAT_CAPACITY, &count)) {
            return CALC_ERROR_ARGUMENT;
        }
        if (paired && ((count & 1u) != 0u || count < 4u)) return CALC_ERROR_ARGUMENT;
        observations = paired ? count / 2u : count;
        if (ui->advanced_fields[1][0] != '\0' &&
            (!parse_csv_values(ui->advanced_fields[1], frequencies, CALC_ENGINE_STAT_CAPACITY, &frequency_count) || frequency_count != observations)) return CALC_ERROR_ARGUMENT;
        {
            size_t columns = (paired ? 2u : 1u) + (frequency_count != 0u ? 1u : 0u);
            size_t row_capacity = columns == 1u ? CALCULATOR_UI_CW_STAT_SINGLE_ROWS :
                                  columns == 2u ? CALCULATOR_UI_CW_STAT_TWO_COLUMN_ROWS :
                                                  CALCULATOR_UI_CW_STAT_THREE_COLUMN_ROWS;
            if (observations > row_capacity) return CALC_ERROR_CAPACITY;
        }
        calculator_statistics_clear(statistics, paired);
        for (index = 0u; index < observations; ++index) {
            uint16_t frequency = 1u;
            if (frequency_count != 0u) {
                if (frequencies[index] < 0.0 || frequencies[index] > UINT16_MAX || floor(frequencies[index]) != frequencies[index]) return CALC_ERROR_ARGUMENT;
                frequency = (uint16_t)frequencies[index];
            }
            if (calculator_statistics_add(statistics,
                    values[paired ? index * 2u : index],
                    paired ? values[index * 2u + 1u] : 0.0) != CALC_OK)
                return CALC_ERROR_CAPACITY;
            statistics->frequency[index] = frequency;
        }
        if (ui->advanced_operation == 0u || ui->advanced_operation == 8u) {
            double q[5];
            int written;
            if (calculator_statistics_summarize(statistics, &summary) != CALC_OK) return CALC_ERROR_ARGUMENT;
            for (index = 0u; index < 5u; ++index) {
                if (calculator_statistics_quantile(statistics, (double)index / 4.0, false, &q[index]) != CALC_OK) return CALC_ERROR_ARGUMENT;
            }
            written = snprintf(output, sizeof(output), "n=%u  sum=%.8g\nsum2=%.8g\nxbar=%.8g\nsigma=%.8g  sx=%.8g\nmin=%.8g  Q1=%.8g\nMed=%.8g  Q3=%.8g\nmax=%.8g",
                (unsigned)summary.n, summary.sum_x, summary.sum_x2, summary.mean_x, summary.population_stddev_x, summary.sample_stddev_x, q[0], q[1], q[2], q[3], q[4]);
            if (written < 0 || (size_t)written >= sizeof(output)) return CALC_ERROR_OVERFLOW;
            if (paired) {
                size_t used = strlen(output);
                char line[64];
                (void)snprintf(line, sizeof(line), "\nybar=%.8g sy=%.8g", summary.mean_y, summary.sample_stddev_y);
                if (!append_advanced_text(output, sizeof(output), &used, line)) return CALC_ERROR_OVERFLOW;
            }
        } else {
            double prediction;
            size_t parsed;
            size_t used;
            char line[48];
            if (ui->advanced_operation >= sizeof(types)/sizeof(types[0])) return CALC_ERROR_ARGUMENT;
            type = types[ui->advanced_operation];
            if (calculator_statistics_regression(statistics, type, &regression) != CALC_OK) return CALC_ERROR_DOMAIN;
            if (snprintf(output, sizeof(output), "a=%.12g\nb=%.12g\nc=%.12g\nr=%.12g",
                type == CALC_REGRESSION_LINEAR ? regression.b : type == CALC_REGRESSION_QUADRATIC ? regression.c : regression.a,
                type == CALC_REGRESSION_LINEAR ? regression.a : regression.b,
                type == CALC_REGRESSION_QUADRATIC ? regression.a : regression.c, regression.correlation) < 0) return CALC_ERROR_OVERFLOW;
            used = strlen(output);
            if (ui->advanced_fields[2][0] != '\0') {
                if (!parse_csv_values(ui->advanced_fields[2], &prediction, 1u, &parsed) ||
                    calculator_statistics_predict_y(&regression, type, prediction, &prediction) != CALC_OK) return CALC_ERROR_DOMAIN;
                (void)snprintf(line, sizeof(line), "\nyhat=%.12g", prediction);
                if (!append_advanced_text(output, sizeof(output), &used, line)) return CALC_ERROR_OVERFLOW;
            }
            if (ui->advanced_fields[3][0] != '\0') {
                double roots[2];
                size_t roots_count;
                if (!parse_csv_values(ui->advanced_fields[3], &prediction, 1u, &parsed) ||
                    calculator_statistics_predict_x(&regression, type, prediction, roots, &roots_count) != CALC_OK) return CALC_ERROR_DOMAIN;
                (void)snprintf(line, sizeof(line), "\nxhat=%.12g", roots[0]);
                if (!append_advanced_text(output, sizeof(output), &used, line)) return CALC_ERROR_OVERFLOW;
                if (roots_count == 2u) {
                    (void)snprintf(line, sizeof(line), "\nxhat2=%.12g", roots[1]);
                    if (!append_advanced_text(output, sizeof(output), &used, line)) return CALC_ERROR_OVERFLOW;
                }
            }
        }
    } else if (ui->app == CALCULATOR_UI_APP_TABLE ||
               ui->app == CALCULATOR_UI_APP_SPREADSHEET) {
        double start;
        double end;
        double step;
        char f_expression[CALCULATOR_UI_EXPRESSION_CAPACITY];
        char g_expression[CALCULATOR_UI_EXPRESSION_CAPACITY];
        bool table_has_f = ui->table_type != 2u;
        bool table_has_g = ui->table_type != 0u;
        const char *f_source = ui->table_type == 2u ? ui->advanced_fields[1] :
                               ui->advanced_fields[0];
        const char *g_source = ui->advanced_fields[1];
        size_t count;
        size_t index;
        size_t used = 0u;
        double intervals;
        bool range_changed;
        if ((table_has_f && f_source[0] == '\0') ||
            (table_has_g && ui->table_type == 2u && g_source[0] == '\0') ||
            !ui->advanced_fields[2][0] || !ui->advanced_fields[3][0] ||
            !ui->advanced_fields[4][0] ||
            !parse_csv_values(ui->advanced_fields[2], &start, 1u, &count) ||
            !parse_csv_values(ui->advanced_fields[3], &end, 1u, &count) ||
            !parse_csv_values(ui->advanced_fields[4], &step, 1u, &count) ||
            step == 0.0) return CALC_ERROR_ARGUMENT;
        intervals = (end - start) / step;
        if (!isfinite(intervals) || intervals < 0.0 || intervals >= CALC_ENGINE_TABLE_CAPACITY) return CALC_ERROR_CAPACITY;
        {
            size_t generated_count = (size_t)floor(intervals + 1.0e-10) + 1u;
            size_t cw_capacity = ui->table_type == 1u ?
                CALCULATOR_UI_CW_TABLE_TWO_FUNCTION_ROWS :
                CALCULATOR_UI_CW_TABLE_SINGLE_FUNCTION_ROWS;
            if (generated_count > cw_capacity) return CALC_ERROR_CAPACITY;
            if (generated_count > 1u && start + step == start) return CALC_ERROR_ARGUMENT;
            range_changed = !controller->table_grid_initialized ||
                !controller->table_range_valid ||
                start != controller->table_last_start ||
                end != controller->table_last_end ||
                step != controller->table_last_step;
            if (range_changed) {
                if (ui->verify_enabled) ui->table_verify_valid_mask = 0u;
                count = generated_count;
                for (index = 0u; index < count; ++index)
                    controller->table_x_values[index] = start + (double)index * step;
                controller->table_last_start = start;
                controller->table_last_end = end;
                controller->table_last_step = step;
                controller->table_range_valid = true;
                controller->table_grid_initialized = true;
                ui->table_count = (uint8_t)count;
            } else {
                count = ui->table_count;
                if (count > cw_capacity) return CALC_ERROR_CAPACITY;
            }
        }
        f_expression[0] = '\0';
        g_expression[0] = '\0';
        if (table_has_f && calculator_engine_expand_functions(f_source,
                controller->functions[0], controller->functions[1],
                f_expression, sizeof(f_expression)) != CALC_OK)
            return CALC_ERROR_ARGUMENT;
        if (table_has_g && g_source[0] != '\0' &&
            calculator_engine_expand_functions(g_source, controller->functions[0],
                controller->functions[1], g_expression,
                sizeof(g_expression)) != CALC_OK) return CALC_ERROR_ARGUMENT;
        ui->table_count = (uint8_t)count;
        if (ui->table_row >= count) ui->table_row = 0u;
        uint8_t visible = ui->verify_enabled ? CALCULATOR_UI_RESULT_ROWS :
                                             CALCULATOR_UI_TABLE_VISIBLE_ROWS;
        for (index = ui->table_row; index < count && index < (size_t)ui->table_row + visible; ++index) {
            char line[96];
            char x_text[24];
            char f_text[24] = "";
            char g_text[24] = "";
            double x = controller->table_x_values[index];
            double f = 0.0;
            double g = 0.0;
            int written;
            calc_status_t status = CALC_OK;
            if (ui->verify_enabled) {
                if (table_has_f) {
                    size_t slot = table_verify_slot(ui, index, 1u);
                    if (table_verify_value_valid(ui, slot)) {
                        f = ui->table_verify_value[slot];
                        if (format_display_result(controller, f, f_text,
                                                  sizeof(f_text)) != CALC_OK)
                            return CALC_ERROR_OVERFLOW;
                    }
                }
                if (table_has_g) {
                    uint8_t column = table_has_f ? 2u : 1u;
                    size_t slot = table_verify_slot(ui, index, column);
                    if (table_verify_value_valid(ui, slot)) {
                        g = ui->table_verify_value[slot];
                        if (format_display_result(controller, g, g_text,
                                                  sizeof(g_text)) != CALC_OK)
                            return CALC_ERROR_OVERFLOW;
                    }
                }
            } else if (table_has_f) {
                status = evaluate_ui_real(controller, f_expression, true, x, &f, NULL);
                if (status != CALC_OK) return status;
                if (format_display_result(controller, f, f_text,
                                          sizeof(f_text)) != CALC_OK)
                    return CALC_ERROR_OVERFLOW;
            }
            if (!ui->verify_enabled && table_has_g && g_expression[0] != '\0') {
                status = evaluate_ui_real(controller, g_expression, true, x, &g, NULL);
                if (status != CALC_OK) return status;
                if (format_display_result(controller, g, g_text,
                                          sizeof(g_text)) != CALC_OK)
                    return CALC_ERROR_OVERFLOW;
            }
            if (format_display_result(controller, x, x_text,
                                      sizeof(x_text)) != CALC_OK)
                return CALC_ERROR_OVERFLOW;
            if (table_has_g) {
                if (table_has_f)
                    written = snprintf(line, sizeof(line), "%s:%s,%s", x_text,
                                       f_text, g_text);
                else written = snprintf(line, sizeof(line), "%s:%s", x_text,
                                        g_text);
            } else {
                written = snprintf(line, sizeof(line), "%s:%s", x_text, f_text);
            }
            if (written < 0 || (size_t)written >= sizeof(line)) return CALC_ERROR_OVERFLOW;
            if (index != ui->table_row && sizeof(output) - used <= (size_t)written + 1u) break;
            if (index != ui->table_row && !append_advanced_text(output, sizeof(output), &used, "\n")) return CALC_ERROR_OVERFLOW;
            if (!append_advanced_text(output, sizeof(output), &used, line)) return CALC_ERROR_OVERFLOW;
        }
    } else if (ui->app == CALCULATOR_UI_APP_EQUATION) {
        if (ui->advanced_operation == 1u) {
            calc_equation_solution_t solution;
            calc_status_t status = solve_advanced_polynomial(ui, &solution);
            if (status != CALC_OK) return status;
            capture_equation_roots(ui, &solution, true);
            status=render_equation_roots(controller, &solution, output, sizeof(output),
                                         selected_root, sizeof(selected_root));
            if (status != CALC_OK) return status;
            if (!advanced_result(controller, output)) return CALC_ERROR_CAPACITY;
            calculator_ui_set_result(ui, output);
            update_result_format_mask(controller);
            return CALC_OK;
        }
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
        if (floor(dimension_value) != dimension_value) return CALC_ERROR_ARGUMENT;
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
        char assignments[160];
        size_t assignment_used = 0u;
        uint8_t boundary_index = 0u;
        static const char inequality_symbols[][4] = {"<", "≤"};
        assignments[0] = '\0';
        if (!parse_csv_values(ui->advanced_fields[0], coefficients, 5u, &count) ||
            count < 2u || count > 5u) return CALC_ERROR_ARGUMENT;
        if (calculator_solve_inequality((uint8_t)(count - 1u), coefficients,
                                         (calc_relation_t)ui->advanced_operation,
                                         &solution) != CALC_OK) return CALC_ERROR_DOMAIN;
        if (solution.all_real) {
            if (!advanced_result(controller, "所有实数")) return CALC_ERROR_OVERFLOW;
            return CALC_OK;
        }
        if (solution.empty) {
            if (!advanced_result(controller, "无解")) return CALC_OK;
            return CALC_OK;
        }
        for (index = 0u; index < solution.count; ++index) {
            char line[96];
            char lower[32];
            char upper[32];
            size_t line_used = 0u;
            char lower_label = '\0';
            char upper_label = '\0';
            bool math_output = ui->output == CALCULATOR_UI_OUTPUT_MATH;
            if (solution.interval[index].lower_infinite) strcpy(lower, "-inf");
            else if (format_display_result(controller,
                    solution.interval[index].lower, lower, sizeof(lower)) != CALC_OK)
                return CALC_ERROR_OVERFLOW;
            if (solution.interval[index].upper_infinite) strcpy(upper, "inf");
            else if (format_display_result(controller,
                    solution.interval[index].upper, upper, sizeof(upper)) != CALC_OK)
                return CALC_ERROR_OVERFLOW;

            if (index != 0u && !append_advanced_text(output, sizeof(output),
                    &used, math_output && solution.count > 2u ? "\n" : ", "))
                return CALC_ERROR_OVERFLOW;
            if (math_output) {
                const char *lower_op = inequality_symbols[
                    solution.interval[index].lower_closed ? 1u : 0u];
                const char *upper_op = inequality_symbols[
                    solution.interval[index].upper_closed ? 1u : 0u];
                if (solution.interval[index].lower_infinite) {
                    if (!append_advanced_text(line, sizeof(line), &line_used, "x") ||
                        !append_advanced_text(line, sizeof(line), &line_used, upper_op) ||
                        !append_advanced_text(line, sizeof(line), &line_used, upper))
                        return CALC_ERROR_OVERFLOW;
                } else if (solution.interval[index].upper_infinite) {
                    if (!append_advanced_text(line, sizeof(line), &line_used, lower) ||
                        !append_advanced_text(line, sizeof(line), &line_used, lower_op) ||
                        !append_advanced_text(line, sizeof(line), &line_used, "x"))
                        return CALC_ERROR_OVERFLOW;
                } else {
                    if (!append_advanced_text(line, sizeof(line), &line_used, lower) ||
                        !append_advanced_text(line, sizeof(line), &line_used, lower_op) ||
                        !append_advanced_text(line, sizeof(line), &line_used, "x") ||
                        !append_advanced_text(line, sizeof(line), &line_used, upper_op) ||
                        !append_advanced_text(line, sizeof(line), &line_used, upper))
                        return CALC_ERROR_OVERFLOW;
                }
            } else {
                if (!solution.interval[index].lower_infinite)
                    lower_label = (char)('a' + boundary_index++);
                if (!solution.interval[index].upper_infinite)
                    upper_label = (char)('a' + boundary_index++);
                if (solution.interval[index].lower_infinite) {
                    if (!append_advanced_text(line, sizeof(line), &line_used, "x") ||
                        !append_advanced_text(line, sizeof(line), &line_used,
                            solution.interval[index].upper_closed ? "≤" : "<") ||
                        !append_advanced_text(line, sizeof(line), &line_used,
                            (char[2]){upper_label, '\0'}))
                        return CALC_ERROR_OVERFLOW;
                } else if (solution.interval[index].upper_infinite) {
                    if (!append_advanced_text(line, sizeof(line), &line_used,
                            (char[2]){lower_label, '\0'}) ||
                        !append_advanced_text(line, sizeof(line), &line_used,
                            solution.interval[index].lower_closed ? "≤" : "<") ||
                        !append_advanced_text(line, sizeof(line), &line_used, "x"))
                        return CALC_ERROR_OVERFLOW;
                } else {
                    if (!append_advanced_text(line, sizeof(line), &line_used,
                            (char[2]){lower_label, '\0'}) ||
                        !append_advanced_text(line, sizeof(line), &line_used,
                            solution.interval[index].lower_closed ? "≤" : "<") ||
                        !append_advanced_text(line, sizeof(line), &line_used, "x") ||
                        !append_advanced_text(line, sizeof(line), &line_used,
                            solution.interval[index].upper_closed ? "≤" : "<") ||
                        !append_advanced_text(line, sizeof(line), &line_used,
                            (char[2]){upper_label, '\0'}))
                        return CALC_ERROR_OVERFLOW;
                }
                if (!append_advanced_text(output, sizeof(output), &used, line))
                    return CALC_ERROR_OVERFLOW;
                if (lower_label != '\0') {
                    char assignment[40];
                    int written = snprintf(assignment, sizeof(assignment),
                        "%c=%s", lower_label, lower);
                    if (written < 0 || (size_t)written >= sizeof(assignment) ||
                        !append_advanced_text(assignments, sizeof(assignments),
                            &assignment_used, assignment) ||
                        !append_advanced_text(assignments, sizeof(assignments),
                            &assignment_used, "\n"))
                        return CALC_ERROR_OVERFLOW;
                }
                if (upper_label != '\0') {
                    char assignment[40];
                    int written = snprintf(assignment, sizeof(assignment),
                        "%c=%s", upper_label, upper);
                    if (written < 0 || (size_t)written >= sizeof(assignment) ||
                        !append_advanced_text(assignments, sizeof(assignments),
                            &assignment_used, assignment) ||
                        !append_advanced_text(assignments, sizeof(assignments),
                            &assignment_used, "\n"))
                        return CALC_ERROR_OVERFLOW;
                }
            }
            if (math_output && !append_advanced_text(output, sizeof(output),
                    &used, line)) return CALC_ERROR_OVERFLOW;
        }
        if (ui->output != CALCULATOR_UI_OUTPUT_MATH && assignment_used != 0u) {
            if (used != 0u && output[used - 1u] == '\n') --used;
            if (used >= sizeof(output)) return CALC_ERROR_OVERFLOW;
            output[used] = '\0';
            if (!append_advanced_text(output, sizeof(output), &used, "\n") ||
                !append_advanced_text(output, sizeof(output), &used, assignments))
                return CALC_ERROR_OVERFLOW;
            if (used != 0u && output[used - 1u] == '\n') output[used - 1u] = '\0';
        }
        if (used == 0u) {
            return CALC_ERROR_OVERFLOW;
        }
    } else if (ui->app == CALCULATOR_UI_APP_RATIO) {
        calc_decimal_t values[3];
        calc_decimal_t decimal_result;
        double result;
        char value_text[CALCULATOR_UI_RESULT_CAPACITY];
        int written;
        calc_status_t ratio_status;
        if (ui->advanced_operation > 1u) return CALC_ERROR_ARGUMENT;
        for (uint8_t index = 0u; index < 3u; ++index) {
            uint8_t field = index < 2u ? index : ui->advanced_operation == 0u ? 3u : 2u;
            ratio_status = evaluate_parameter_decimal(controller,
                ui->advanced_fields[field], &values[index]);
            if (ratio_status != CALC_OK) return ratio_status;
        }
        ratio_status = calculator_ratio_solve_decimal_cw_v1(ui->advanced_operation,
            &values[0], &values[1], &values[2], &decimal_result);
        if (ratio_status != CALC_OK) return ratio_status;
        if (calculator_engine_decimal_to_f64(&decimal_result, &result) != CALC_OK ||
            format_display_decimal_result(controller, &decimal_result, result, value_text,
                                          sizeof(value_text)) != CALC_OK)
            return CALC_ERROR_OVERFLOW;
        written = snprintf(output, sizeof(output), "X=%s", value_text);
        if (written < 0 || (size_t)written >= sizeof(output))
            return CALC_ERROR_OVERFLOW;
        controller->scalar_result_value = result;
        controller->scalar_result_valid = true;
        controller->scalar_result_decimal = decimal_result;
        controller->scalar_result_decimal_valid = true;
        controller->scalar_result_fraction = false;
    } else {
        return CALC_ERROR_ARGUMENT;
    }
    return advanced_result(controller, output) ? CALC_OK : CALC_ERROR_OVERFLOW;
}

static bool verification_close(double left, double right)
{
    return fabs(left - right) <=
        1.0e-10 * fmax(1.0, fmax(fabs(left), fabs(right)));
}

static bool equation_verify_set_menu(calculator_controller_t *controller,
                                     uint8_t stage, const char *items)
{
    calculator_ui_t *ui = controller->ui;
    ui->table_tools_page = stage;
    ui->format_selection = 0u;
    ui->advanced_scroll = 0u;
    ui->equation_verify_return_stage = CALCULATOR_UI_EQ_VERIFY_NONE;
    if (!advanced_result(controller, items)) return false;
    ui->screen = CALCULATOR_UI_SCREEN_ADVANCED_RESULT;
    return true;
}

static void equation_verify_finish(calculator_controller_t *controller,
                                   bool correct, uint8_t return_stage)
{
    calculator_ui_t *ui = controller->ui;
    char answer[CALCULATOR_UI_RESULT_CAPACITY];
    const char *answer_text = correct ? "True" : "False";
    if (correct) {
        if (ui->advanced_operation == 0u &&
            return_stage == CALCULATOR_UI_EQ_VERIFY_SYSTEM_INPUT) {
            (void)snprintf(answer, sizeof(answer), "x=%s\ny=%s",
                ui->advanced_fields[3], ui->advanced_fields[4]);
            answer_text = answer;
        } else if (ui->advanced_operation == 0u &&
                   return_stage == CALCULATOR_UI_EQ_VERIFY_SYSTEM_MENU) {
            answer_text = ui->format_selection == 1u ? "无解" : "无数解";
        } else if (ui->advanced_operation == 1u &&
                   return_stage == CALCULATOR_UI_EQ_VERIFY_POLY_ROOTS) {
            if (ui->format_selection == 2u)
                (void)snprintf(answer, sizeof(answer), "x1=%s\nx2=%s",
                    ui->advanced_fields[2], ui->advanced_fields[3]);
            else
                (void)snprintf(answer, sizeof(answer), "x1=%s",
                               ui->advanced_fields[2]);
            answer_text = answer;
        } else if (ui->advanced_operation == 1u &&
                   return_stage == CALCULATOR_UI_EQ_VERIFY_POLY_EXTREMA) {
            (void)snprintf(answer, sizeof(answer), "x=%s\ny=%s",
                ui->advanced_fields[2], ui->advanced_fields[3]);
            answer_text = answer;
        } else if (return_stage ==
                   CALCULATOR_UI_EQ_VERIFY_POLY_ROOT_COUNT &&
                   ui->format_selection == 0u) {
            answer_text = "无实数解";
        }
    }
    ui->equation_verify_return_stage = return_stage;
    ui->table_tools_page = CALCULATOR_UI_EQ_VERIFY_FEEDBACK;
    (void)advanced_result(controller, answer_text);
    calculator_ui_set_result(ui, correct ? "True" : "False");
    ui->screen = CALCULATOR_UI_SCREEN_ADVANCED_RESULT;
}

static bool equation_verify_start(calculator_controller_t *controller)
{
    calculator_ui_t *ui = controller->ui;
    if (ui->advanced_operation == 0u) {
        double dimension;
        size_t parsed;
        if (!parse_csv_values(ui->advanced_fields[0], &dimension, 1u,
                              &parsed) || parsed != 1u || dimension != 2.0) {
            advanced_error_id(controller, CALCULATOR_UI_MESSAGE_VERIFICATION_UNAVAILABLE);
            return false;
        }
        return equation_verify_set_menu(controller,
            CALCULATOR_UI_EQ_VERIFY_SYSTEM_MENU, "输入解\n无解\n无数解");
    }
    if (ui->advanced_operation == 1u) {
        double coefficients[5];
        size_t count;
        if (!parse_csv_values(ui->advanced_fields[1], coefficients, 5u,
                              &count) || count != 3u ||
            coefficients[0] == 0.0) {
            advanced_error_id(controller, CALCULATOR_UI_MESSAGE_VERIFICATION_UNAVAILABLE);
            return false;
        }
        return equation_verify_set_menu(controller,
            CALCULATOR_UI_EQ_VERIFY_POLY_MENU, "解\n最大值\n最小值");
    }
    advanced_error_id(controller, CALCULATOR_UI_MESSAGE_VERIFICATION_UNAVAILABLE);
    return false;
}

static calc_status_t equation_verify_evaluate(calculator_controller_t *controller)
{
    calculator_ui_t *ui = controller->ui;
    bool correct = false;
    uint8_t stage = ui->table_tools_page;
    if (ui->advanced_operation == 0u) {
        double rows[2][3];
        double determinant;
        size_t count;
        uint8_t row;
        for (row = 0u; row < 2u; ++row) {
            if (!parse_csv_values(ui->advanced_fields[row + 1u], rows[row],
                                  3u, &count) || count != 3u)
                return CALC_ERROR_ARGUMENT;
        }
        determinant = rows[0][0] * rows[1][1] -
                      rows[0][1] * rows[1][0];
        if (stage == CALCULATOR_UI_EQ_VERIFY_SYSTEM_INPUT) {
            double x;
            double y;
            double actual_x;
            double actual_y;
            double scale = fmax(1.0, fmax(fabs(rows[0][0]),
                fmax(fabs(rows[0][1]), fmax(fabs(rows[1][0]),
                fabs(rows[1][1])))));
            if (fabs(determinant) <= 1.0e-12 * scale * scale)
                return CALC_ERROR_DOMAIN;
            if (evaluate_parameter(controller, ui->advanced_fields[3], &x) !=
                    CALC_OK ||
                evaluate_parameter(controller, ui->advanced_fields[4], &y) !=
                    CALC_OK) return CALC_ERROR_ARGUMENT;
            actual_x = rows[0][0] * x + rows[0][1] * y;
            actual_y = rows[1][0] * x + rows[1][1] * y;
            correct = verification_close(actual_x, rows[0][2]) &&
                      verification_close(actual_y, rows[1][2]);
            equation_verify_finish(controller, correct, stage);
            return CALC_OK;
        }
        if (stage == CALCULATOR_UI_EQ_VERIFY_FEEDBACK &&
            ui->equation_verify_return_stage ==
                CALCULATOR_UI_EQ_VERIFY_SYSTEM_MENU) {
            double aug_minor_one = rows[0][0] * rows[1][2] -
                                   rows[1][0] * rows[0][2];
            double aug_minor_two = rows[0][1] * rows[1][2] -
                                   rows[1][1] * rows[0][2];
            double scale = fmax(1.0, fmax(fabs(rows[0][0]),
                fmax(fabs(rows[0][1]), fmax(fabs(rows[0][2]),
                fmax(fabs(rows[1][0]), fmax(fabs(rows[1][1]),
                fabs(rows[1][2])))))));
            bool unique = fabs(determinant) > 1.0e-12 * scale * scale;
            bool inconsistent = !unique &&
                (fabs(aug_minor_one) > 1.0e-12 * scale * scale ||
                 fabs(aug_minor_two) > 1.0e-12 * scale * scale ||
                 (((fabs(rows[0][0]) + fabs(rows[0][1]) +
                    fabs(rows[1][0]) + fabs(rows[1][1])) <=
                       1.0e-12 * scale) &&
                  (fabs(rows[0][2]) + fabs(rows[1][2]) >
                       1.0e-12 * scale)));
            correct = ui->format_selection == 1u ? inconsistent :
                      ui->format_selection == 2u ? (!unique && !inconsistent) :
                      false;
            equation_verify_finish(controller, correct,
                CALCULATOR_UI_EQ_VERIFY_SYSTEM_MENU);
            return CALC_OK;
        }
        return CALC_ERROR_ARGUMENT;
    }
    if (ui->advanced_operation == 1u) {
        double coefficients[5] = {0.0};
        size_t count;
        double a;
        double b;
        double c;
        double discriminant;
        double x1 = 0.0;
        double x2 = 0.0;
        unsigned actual_count;
        if (!parse_csv_values(ui->advanced_fields[1], coefficients, 5u,
                              &count) || count != 3u) return CALC_ERROR_ARGUMENT;
        a = coefficients[0];
        b = coefficients[1];
        c = coefficients[2];
        if (a == 0.0) return CALC_ERROR_DOMAIN;
        discriminant = b * b - 4.0 * a * c;
        actual_count = discriminant > 1.0e-12 ? 2u :
                       discriminant >= -1.0e-12 ? 1u : 0u;
        if (actual_count == 1u) x1 = -b / (2.0 * a);
        else if (actual_count == 2u) {
            x1 = (-b + sqrt(discriminant)) / (2.0 * a);
            x2 = (-b - sqrt(discriminant)) / (2.0 * a);
        }
        if (stage == CALCULATOR_UI_EQ_VERIFY_POLY_ROOTS) {
            double entered_one;
            double entered_two = 0.0;
            if (ui->format_selection == 1u) {
                if (evaluate_parameter(controller, ui->advanced_fields[2],
                                       &entered_one) != CALC_OK)
                    return CALC_ERROR_ARGUMENT;
                correct = actual_count == 1u &&
                          verification_close(entered_one, x1);
            } else if (ui->format_selection == 2u) {
                if (evaluate_parameter(controller, ui->advanced_fields[2],
                                       &entered_one) != CALC_OK ||
                    evaluate_parameter(controller, ui->advanced_fields[3],
                                       &entered_two) != CALC_OK)
                    return CALC_ERROR_ARGUMENT;
                correct = actual_count == 2u &&
                    ((verification_close(entered_one, x1) &&
                      verification_close(entered_two, x2)) ||
                     (verification_close(entered_one, x2) &&
                      verification_close(entered_two, x1)));
            }
            equation_verify_finish(controller, correct, stage);
            return CALC_OK;
        }
        if (stage == CALCULATOR_UI_EQ_VERIFY_POLY_EXTREMA) {
            double x;
            double y;
            double expected_x = -b / (2.0 * a);
            double expected_y = a * expected_x * expected_x +
                                b * expected_x + c;
            bool is_maximum = a < 0.0;
            bool selected_type = ui->format_selection == 1u;
            if (evaluate_parameter(controller, ui->advanced_fields[2], &x) !=
                    CALC_OK ||
                evaluate_parameter(controller, ui->advanced_fields[3], &y) !=
                    CALC_OK) return CALC_ERROR_ARGUMENT;
            correct = (selected_type == is_maximum) &&
                      verification_close(x, expected_x) &&
                      verification_close(y, expected_y);
            equation_verify_finish(controller, correct, stage);
            return CALC_OK;
        }
        if (stage == CALCULATOR_UI_EQ_VERIFY_FEEDBACK &&
            ui->equation_verify_return_stage ==
                CALCULATOR_UI_EQ_VERIFY_POLY_ROOT_COUNT) {
            correct = ui->format_selection == actual_count;
            equation_verify_finish(controller, correct,
                CALCULATOR_UI_EQ_VERIFY_POLY_ROOT_COUNT);
            return CALC_OK;
        }
        return CALC_ERROR_ARGUMENT;
    }
    return CALC_ERROR_DOMAIN;
}

static bool append_statistics_value(calculator_controller_t *controller,
                                    char *destination, size_t capacity,
                                    size_t *used, const char *name, double value)
{
    char formatted[CALCULATOR_UI_RESULT_CAPACITY];
    char line[64];
    int written;
    if (format_display_result(controller, value, formatted, sizeof(formatted)) != CALC_OK)
        return false;
    written = snprintf(line, sizeof(line), "%s%s=%s",
                       *used != 0u ? "\n" : "", name, formatted);
    return written >= 0 && (size_t)written < sizeof(line) &&
           append_advanced_text(destination, capacity, used, line);
}

static void evaluate_statistics_editor_summary(calculator_controller_t *controller,
                                               bool reset_page)
{
    calculator_ui_t *ui = controller->ui;
    const calc_statistics_t *statistics = &controller->engine.statistics;
    calc_statistics_summary_t summary;
    double x_min = 0.0;
    double x_q1 = 0.0;
    double x_median = 0.0;
    double x_q3 = 0.0;
    double x_max = 0.0;
    double y_min = 0.0;
    double y_max = 0.0;
    calc_regression_t correlation;
    calc_status_t correlation_status = CALC_ERROR_ARGUMENT;
    uint8_t page_count = ui->statistics_paired ? 6u : 4u;
    uint8_t page;
    size_t used = 0u;
    calc_status_t status = calculator_statistics_summarize(statistics, &summary);
    if (status != CALC_OK) {
        calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_NO_STAT_DATA);
        return;
    }
    if (reset_page) ui->statistics_result_page = 0u;
    if (ui->statistics_result_page >= page_count) ui->statistics_result_page = 0u;
    page = ui->statistics_result_page;
    if (calculator_statistics_quantile(statistics, 0.0, false, &x_min) != CALC_OK ||
        calculator_statistics_quantile(statistics, 0.25, false, &x_q1) != CALC_OK ||
        calculator_statistics_quantile(statistics, 0.5, false, &x_median) != CALC_OK ||
        calculator_statistics_quantile(statistics, 0.75, false, &x_q3) != CALC_OK ||
        calculator_statistics_quantile(statistics, 1.0, false, &x_max) != CALC_OK) {
        calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_INVALID_STAT_RESULT);
        return;
    }
    ui->advanced_result[0] = '\0';
    if (ui->statistics_paired) {
        correlation_status = calculator_statistics_regression(statistics,
            CALC_REGRESSION_LINEAR, &correlation);
        if (calculator_statistics_quantile(statistics, 0.0, true, &y_min) != CALC_OK ||
            calculator_statistics_quantile(statistics, 1.0, true, &y_max) != CALC_OK) {
            calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_INVALID_STAT_RESULT);
            return;
        }
    }
#define APPEND_STAT(name_, value_) do { \
        if (!append_statistics_value(controller, ui->advanced_result, \
                                     sizeof(ui->advanced_result), &used, \
                                     (name_), (double)(value_))) { \
            calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_RESULT_OVERFLOW); \
            return; \
        } \
    } while (0)
    if (page == 0u) {
        APPEND_STAT("xbar", summary.mean_x);
        APPEND_STAT("sumx", summary.sum_x);
        APPEND_STAT("sumx2", summary.sum_x2);
        APPEND_STAT("n", summary.n);
    } else if (page == 1u) {
        APPEND_STAT("sigma2x", summary.population_variance_x);
        APPEND_STAT("sigmax", summary.population_stddev_x);
        APPEND_STAT("s2x", summary.sample_variance_x);
        APPEND_STAT("sx", summary.sample_stddev_x);
    } else if (page == 2u) {
        APPEND_STAT("minx", x_min);
        APPEND_STAT("Q1", x_q1);
        APPEND_STAT("Med", x_median);
        APPEND_STAT("Q3", x_q3);
    } else if (page == 3u && !ui->statistics_paired) {
        APPEND_STAT("maxx", x_max);
    } else if (page == 3u) {
        APPEND_STAT("ybar", summary.mean_y);
        APPEND_STAT("sumy", summary.sum_y);
        APPEND_STAT("sumy2", summary.sum_y2);
        APPEND_STAT("sumxy", summary.sum_xy);
    } else if (page == 4u) {
        APPEND_STAT("sigma2y", summary.population_variance_y);
        APPEND_STAT("sigmay", summary.population_stddev_y);
        APPEND_STAT("s2y", summary.sample_variance_y);
        APPEND_STAT("sy", summary.sample_stddev_y);
    } else {
        APPEND_STAT("minx", x_min);
        APPEND_STAT("maxx", x_max);
        APPEND_STAT("miny", y_min);
        APPEND_STAT("maxy", y_max);
    }
#undef APPEND_STAT
    if (ui->statistics_paired) {
        char formatted[CALCULATOR_UI_RESULT_CAPACITY];
        if (correlation_status != CALC_OK) {
            strcpy(ui->result, "rxy=---");
        } else if (format_display_result(controller, correlation.correlation,
                                        formatted, sizeof(formatted)) != CALC_OK) {
            calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_RESULT_OVERFLOW);
            return;
        } else {
            size_t prefix_length;
            size_t formatted_length = strlen(formatted);
            strcpy(ui->result, "rxy=");
            prefix_length = strlen(ui->result);
            if (formatted_length >= sizeof(ui->result) - prefix_length) {
                calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_RESULT_OVERFLOW);
                return;
            }
            memcpy(ui->result + prefix_length, formatted, formatted_length + 1u);
        }
    } else {
        ui->result[0] = '\0';
    }
    ui->advanced_result_valid = true;
    ui->error = false;
    ui->result_scroll = 0u;
    ui->statistics_summary_result = true;
    ui->screen = CALCULATOR_UI_SCREEN_ADVANCED_RESULT;
}

static void evaluate_statistics_editor_regression(calculator_controller_t *controller)
{
    static const calc_regression_type_t type[7] = {
        CALC_REGRESSION_LINEAR, CALC_REGRESSION_QUADRATIC,
        CALC_REGRESSION_LOGARITHMIC, CALC_REGRESSION_EXPONENTIAL,
        CALC_REGRESSION_EXPONENTIAL_BASE, CALC_REGRESSION_POWER,
        CALC_REGRESSION_INVERSE
    };
    calculator_ui_t *ui = controller->ui;
    calc_regression_t regression;
    size_t used = 0u;
    uint8_t selection = ui->advanced_operation;
    calc_status_t status;
    double a;
    double b;
    double c = 0.0;
    if (selection == 0u || selection > 7u) {
        calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_INVALID_REGRESSION_TYPE);
        return;
    }
    status = calculator_statistics_regression(&controller->engine.statistics,
                                               type[selection - 1u], &regression);
    if (status != CALC_OK) {
        set_status_error(controller, status);
        return;
    }
    a = regression.a;
    b = regression.b;
    if (selection == 1u) { a = regression.b; b = regression.a; }
    if (selection == 2u) { a = regression.c; b = regression.b; c = regression.a; }
    if (selection == 5u) b = regression.b;
    ui->advanced_result[0] = '\0';
    if (!append_statistics_value(controller, ui->advanced_result,
            sizeof(ui->advanced_result), &used, "a", a) ||
        !append_statistics_value(controller, ui->advanced_result,
            sizeof(ui->advanced_result), &used, "b", b) ||
        (selection == 2u && !append_statistics_value(controller,
            ui->advanced_result, sizeof(ui->advanced_result), &used, "c", c)) ||
        !append_statistics_value(controller, ui->advanced_result,
            sizeof(ui->advanced_result), &used, "r", regression.correlation)) {
        calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_RESULT_OVERFLOW);
        return;
    }
    ui->statistics_summary_result = false;
    ui->statistics_result_page = 0u;
    ui->advanced_result_valid = true;
    ui->error = false;
    ui->result_scroll = 0u;
    ui->screen = CALCULATOR_UI_SCREEN_ADVANCED_RESULT;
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

static calc_status_t matrix_format_snapshot(
                                             const calculator_controller_t *controller,
                                             const calc_matrix_t *matrix,
                                             char values[CALCULATOR_UI_MATRIX_CELL_COUNT]
                                                       [CALCULATOR_UI_MATRIX_CELL_CAPACITY])
{
    uint8_t row;
    uint8_t column;
    if (matrix == NULL || matrix->rows == 0u || matrix->columns == 0u) {
        return CALC_ERROR_ARGUMENT;
    }
    if (matrix->rows > CALCULATOR_UI_MATRIX_MAX_SIZE ||
        matrix->columns > CALCULATOR_UI_MATRIX_MAX_SIZE)
        return CALC_ERROR_DIMENSION;
    for (row = 0u; row < matrix->rows; ++row) {
        for (column = 0u; column < matrix->columns; ++column) {
            calc_decimal_t decimal;
            uint8_t slot;
            calc_status_t status = CALC_ERROR_ARGUMENT;
            for (slot = 0u; slot <= CALC_ENGINE_MATRIX_SLOTS; ++slot) {
                const calc_matrix_t *candidate = slot == CALC_ENGINE_MATRIX_SLOTS ?
                    &controller->engine.matrix_ans : &controller->engine.matrix[slot];
                if (candidate == matrix) {
                    status = matrix_component_decimal(controller, slot, row, column, &decimal);
                    break;
                }
            }
            if (slot <= CALC_ENGINE_MATRIX_SLOTS && status != CALC_OK) return status;
            status = slot <= CALC_ENGINE_MATRIX_SLOTS ?
                format_display_decimal_result(controller, &decimal, matrix->value[row][column],
                    values[(size_t)row * matrix->columns + column], CALCULATOR_UI_MATRIX_CELL_CAPACITY) :
                format_display_result(controller, matrix->value[row][column],
                    values[(size_t)row * matrix->columns + column], CALCULATOR_UI_MATRIX_CELL_CAPACITY);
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
    if (matrix_format_snapshot(controller, matrix, values) != CALC_OK) {
        set_status_error(controller, CALC_ERROR_OVERFLOW);
        return;
    }
    for (index = 0u; index < (uint16_t)matrix->rows * matrix->columns; ++index) {
        pointers[index] = values[index];
    }
    controller->ui->matrix_rows = matrix->rows;
    controller->ui->matrix_columns = matrix->columns;
    calculator_ui_set_matrix_snapshot(controller->ui, matrix->rows,
                                      matrix->columns, pointers);
    controller->ui->matrix_view_target = view_target;
    controller->ui->screen = CALCULATOR_UI_SCREEN_MATRIX_VIEWER;
    calculator_ui_clear_message(controller->ui);
    controller->ui->result[0] = '\0';
    controller->ui->result_valid = false;
}

/* Matrix evaluation owns every temporary until the final result is validated.
   Scalar subexpressions read the environment without changing Ans or variables. */
static calc_status_t evaluate_matrix_expression(calculator_controller_t *controller,
                                                 const char *expression,
                                                 bool scalar_required,
                                                 bool *handled)
{
    const calc_decimal_matrix_v1_t *matrix = NULL;
    calc_decimal_t scalar;
    calc_error_info_t error;
    calc_status_t status;
    uint8_t kind = 0u;
    void *context;
    size_t size;
    double binary = 0.0;
    char text[CALCULATOR_UI_RESULT_CAPACITY];
    if (handled != NULL) *handled = false;
    if (expression == NULL || controller->ui->app != CALCULATOR_UI_APP_MATRIX)
        return CALC_OK;
    if (strstr(expression, "Mat") == NULL && strstr(expression, "Id(") == NULL)
        return CALC_OK;
    if (controller->workspace_allocate == NULL ||
        controller->workspace_release == NULL) return CALC_ERROR_CAPACITY;
    size = calculator_matrix_expression_context_size_v1();
    context = controller->workspace_allocate(controller->workspace_context, size,
        calculator_matrix_expression_context_alignment_v1());
    if (context == NULL) return CALC_ERROR_CAPACITY;
    status = calculator_matrix_expression_eval_cw_v2(&controller->engine,
        expression, matrix_bank_data(controller), matrix_bank_size(controller),
        context, size, 2u, &error);
    if (status == CALC_OK)
        status = calculator_matrix_expression_result_v1(context, size,
            &matrix, &scalar, &kind);
    if (status == CALC_OK && scalar_required && kind != 0u)
        status = CALC_ERROR_DIMENSION;
    if (status == CALC_OK && kind == 1u) {
        status = ensure_matrix_bank(controller);
        if (status == CALC_OK)
            status = calculator_matrix_bank_commit_v1(matrix_bank_data(controller),
                matrix_bank_size(controller), &controller->engine,
                CALC_ENGINE_MATRIX_SLOTS, matrix);
    }
    if (status == CALC_OK && kind == 0u) {
        status = calculator_engine_decimal_to_f64(&scalar, &binary);
        if (status == CALC_OK)
            status = format_display_decimal_result(controller, &scalar, binary,
                                                    text, sizeof(text));
        if (status == CALC_OK)
            status = calculator_engine_sync_decimal_ans_v1(&controller->engine, &scalar);
    }
    controller->workspace_release(controller->workspace_context, context, size);
    if (status != CALC_OK) {
        if (error.status != CALC_OK && strcmp(expression, controller->ui->expression) == 0 &&
            error.position <= strlen(controller->ui->expression))
            controller->ui->cursor = (uint16_t)error.position;
        return status;
    }
    if (kind == 1u) {
        controller->ui->matrix_row = 0u;
        controller->ui->matrix_column = 0u;
        controller->ui->matrix_view_row_start = 0u;
        controller->ui->matrix_view_column_start = 0u;
        show_matrix(controller, &controller->engine.matrix_ans, CALC_ENGINE_MATRIX_SLOTS);
    } else {
        calculator_ui_set_result(controller->ui, text);
        controller->scalar_result_value = binary;
        controller->scalar_result_valid = true;
        controller->scalar_result_decimal = scalar;
        controller->scalar_result_decimal_valid = true;
        controller->scalar_result_fraction = false;
        update_result_format_mask(controller);
    }
    if (handled != NULL) *handled = true;
    return CALC_OK;
}

static bool vector_name(const char *text, calculator_engine_t *engine,
                       calc_vector_t **vector, uint8_t *slot)
{
    if (text == NULL || engine == NULL || vector == NULL) return false;
    if (strcmp(text, "VctAns") == 0) {
        *vector = &engine->vector_ans;
        if (slot != NULL) *slot = CALC_ENGINE_VECTOR_SLOTS;
        return true;
    }
    if (strlen(text) == 4u && strncmp(text, "Vct", 3u) == 0 &&
        text[3] >= 'A' && (unsigned char)text[3] <
        (unsigned char)('A' + CALC_ENGINE_VECTOR_SLOTS)) {
        uint8_t index = (uint8_t)(text[3] - 'A');
        *vector = &engine->vector[index];
        if (slot != NULL) *slot = index;
        return true;
    }
    return false;
}

static calc_status_t vector_decimal_operand(
    calculator_engine_t *engine, uint8_t slot, const calc_vector_t *vector,
    calc_decimal_t scratch[3], const calc_decimal_t **decimal_values)
{
    uint8_t index;
    if (engine == NULL || vector == NULL || scratch == NULL ||
        decimal_values == NULL) return CALC_ERROR_ARGUMENT;
    *decimal_values = NULL;
    if (slot == CALC_ENGINE_VECTOR_SLOTS) {
        if (engine->decimal_vector_ans_valid)
            *decimal_values = engine->decimal_vector_ans;
        return CALC_OK;
    }
    if (slot >= CALC_ENGINE_VECTOR_SLOTS ||
        (engine->decimal_vector_valid_mask & (1u << slot)) == 0u)
        return CALC_OK;
    for (index = 0u; index < vector->dimension; ++index) {
        calc_status_t status = calculator_engine_get_vector_component_decimal_cw_v1(
            engine, slot, index, &scratch[index]);
        if (status != CALC_OK) return status;
    }
    *decimal_values = scratch;
    return CALC_OK;
}

static calc_status_t format_vector_component(
    calculator_controller_t *controller, uint8_t slot,
    const calc_vector_t *vector, uint8_t component,
    char *text, size_t capacity)
{
    calc_decimal_t decimal;
    bool has_decimal = slot == CALC_ENGINE_VECTOR_SLOTS ?
        controller->engine.decimal_vector_ans_valid :
        slot < CALC_ENGINE_VECTOR_SLOTS &&
        (controller->engine.decimal_vector_valid_mask & (1u << slot)) != 0u;
    if (has_decimal) {
        calc_status_t status = slot == CALC_ENGINE_VECTOR_SLOTS ?
            (decimal = controller->engine.decimal_vector_ans[component], CALC_OK) :
            calculator_engine_get_vector_component_decimal_cw_v1(
                &controller->engine, slot, component, &decimal);
        if (status != CALC_OK) return status;
        return format_display_decimal_result(controller, &decimal,
            vector->value[component], text, capacity);
    }
    return format_display_result(controller, vector->value[component],
                                 text, capacity);
}

static calc_status_t show_vector(calculator_controller_t *controller,
                                 const calc_vector_t *vector, uint8_t view_target)
{
    char values[4][CALCULATOR_UI_MATRIX_CELL_CAPACITY];
    const char *pointers[4];
    uint8_t index;
    if (vector == NULL || vector->dimension < 2u || vector->dimension > 3u)
        return CALC_ERROR_ARGUMENT;
    for (index = 0u; index < vector->dimension; ++index) {
        calc_status_t status = format_vector_component(controller,
            view_target, vector, index, values[index], sizeof(values[index]));
        if (status != CALC_OK) return status;
        pointers[index] = values[index];
    }
    controller->ui->matrix_rows = 1u;
    controller->ui->matrix_columns = vector->dimension;
    controller->ui->matrix_row = 0u;
    controller->ui->matrix_column = 0u;
    controller->ui->matrix_view_target = view_target;
    controller->ui->matrix_view_row_start = 0u;
    controller->ui->matrix_view_column_start = 0u;
    calculator_ui_set_matrix_snapshot(controller->ui, 1u,
                                      vector->dimension, pointers);
    controller->ui->screen = CALCULATOR_UI_SCREEN_VECTOR_VIEWER;
    calculator_ui_clear_message(controller->ui);
    controller->ui->result[0] = '\0';
    controller->ui->result_valid = false;
    return CALC_OK;
}

static bool vector_function_arguments(const char *expression, const char *name,
                                     char *first, size_t first_capacity,
                                     char *second, size_t second_capacity,
                                     bool two_arguments)
{
    size_t name_length = strlen(name);
    const char *start;
    const char *comma;
    const char *end;
    size_t first_length;
    size_t second_length;
    if (strncmp(expression, name, name_length) != 0 || expression[name_length] != '(')
        return false;
    end = expression + strlen(expression);
    if (end <= expression + name_length + 1u || end[-1] != ')') return false;
    start = expression + name_length + 1u;
    --end;
    comma = memchr(start, ',', (size_t)(end - start));
    if (two_arguments != (comma != NULL)) return false;
    first_length = (size_t)((comma != NULL ? comma : end) - start);
    if (first_length == 0u || first_length >= first_capacity) return false;
    memcpy(first, start, first_length);
    first[first_length] = '\0';
    if (two_arguments) {
        second_length = (size_t)(end - comma - 1u);
        if (second_length == 0u || second_length >= second_capacity) return false;
        memcpy(second, comma + 1u, second_length);
        second[second_length] = '\0';
    }
    return true;
}

static const char *vector_binary_operator(const char *expression)
{
    unsigned depth = 0u;
    const char *position;
    if (expression == NULL) return NULL;
    for (position = expression; *position != '\0'; ++position) {
        if (*position == '(') { ++depth; continue; }
        if (*position == ')') { if (depth != 0u) --depth; continue; }
        if (depth != 0u || strchr("+-*", *position) == NULL) continue;
        if (position == expression || strchr("+-*", position[-1]) != NULL ||
            position[-1] == '(') continue;
        if ((*position == '+' || *position == '-') &&
            (position[-1] == 'E' || position[-1] == 'e') &&
            position - expression >= 2 &&
            ((position[-2] >= '0' && position[-2] <= '9') ||
             (position[-2] == '.' && position - expression >= 3 &&
              position[-3] >= '0' && position[-3] <= '9'))) continue;
        return position;
    }
    return NULL;
}

static calc_status_t show_vector_scalar_decimal(
    calculator_controller_t *controller, const calc_decimal_t *decimal)
{
    char result[CALCULATOR_UI_RESULT_CAPACITY];
    double value;
    calc_status_t status = calculator_engine_decimal_to_f64(decimal, &value);
    if (status != CALC_OK) return status;
    status = format_display_decimal_result(controller, decimal, value,
                                            result, sizeof(result));
    if (status != CALC_OK) return status;
    status = calculator_engine_sync_decimal_ans_v1(&controller->engine,
                                                    decimal);
    if (status != CALC_OK) return status;
    calculator_ui_set_result(controller->ui, result);
    controller->scalar_result_value = value;
    controller->scalar_result_valid = true;
    controller->scalar_result_decimal = *decimal;
    controller->scalar_result_decimal_valid = true;
    controller->scalar_result_fraction = false;
    update_result_format_mask(controller);
    return CALC_OK;
}

static calc_status_t evaluate_vector_expression(calculator_controller_t *controller,
                                                const char *expression,
                                                bool *handled)
{
    calculator_engine_t *engine = &controller->engine;
    calculator_ui_t *ui = controller->ui;
    calc_vector_t *left;
    calc_vector_t *right;
    const char *operator_position;
    char left_name[24];
    char right_name[24];
    uint8_t left_slot = 0xffu;
    uint8_t right_slot = 0xffu;
    size_t left_length;
    calc_status_t status;
    if (handled != NULL) *handled = false;
    if (expression == NULL || ui->app != CALCULATOR_UI_APP_VECTOR) return CALC_OK;

    if (vector_name(expression, engine, &left, &left_slot)) {
        if (left->dimension < 2u || left->dimension > 3u) return CALC_ERROR_ARGUMENT;
        if (left != &engine->vector_ans) {
            calc_decimal_t scratch[3];
            const calc_decimal_t *exact;
            status = vector_decimal_operand(engine, left_slot, left, scratch, &exact);
            if (status != CALC_OK) return status;
            if (exact != NULL) {
                status = calculator_engine_sync_vector_ans_decimal_v1(engine, left->dimension, exact);
                if (status != CALC_OK) return status;
            } else {
                engine->vector_ans = *left;
                engine->decimal_vector_ans_valid = false;
            }
        }
        if (handled != NULL) *handled = true;
        return show_vector(controller, &engine->vector_ans, CALC_ENGINE_VECTOR_SLOTS);
    }
    {
        const char *function = NULL;
        const char *dot = strstr(expression, "·");
        bool two_arguments = false;
        enum { VECTOR_DOT, VECTOR_CROSS, VECTOR_ANGLE, VECTOR_UNIT, VECTOR_ABS } op;
        char first[24];
        char second[24];
        if (strncmp(expression, "DotP(", 5u) == 0 || strncmp(expression, "dot(", 4u) == 0) {
            function = expression[0] == 'D' ? "DotP" : "dot";
            two_arguments = true;
            op = VECTOR_DOT;
        } else if (strncmp(expression, "CrossP(", 7u) == 0 ||
                   strncmp(expression, "cross(", 6u) == 0) {
            function = expression[0] == 'C' ? "CrossP" : "cross";
            two_arguments = true;
            op = VECTOR_CROSS;
        } else if (strncmp(expression, "AngleV(", 7u) == 0 ||
                   strncmp(expression, "angle(", 6u) == 0) {
            function = expression[0] == 'A' ? "AngleV" : "angle";
            two_arguments = true;
            op = VECTOR_ANGLE;
        } else if (strncmp(expression, "UnitV(", 6u) == 0 ||
                   strncmp(expression, "unit(", 5u) == 0) {
            function = expression[0] == 'U' ? "UnitV" : "unit";
            op = VECTOR_UNIT;
        } else if (strncmp(expression, "Abs(", 4u) == 0 ||
                   strncmp(expression, "norm(", 5u) == 0) {
            function = expression[0] == 'A' ? "Abs" : "norm";
            op = VECTOR_ABS;
        }
        if (function != NULL || dot != NULL) {
            const calc_decimal_t *left_decimal = NULL;
            const calc_decimal_t *right_decimal = NULL;
            calc_decimal_t left_decimal_scratch[3];
            calc_decimal_t right_decimal_scratch[3];
            if (function != NULL) {
                if (!vector_function_arguments(expression, function, first, sizeof(first),
                        second, sizeof(second), two_arguments)) return CALC_ERROR_SYNTAX;
            } else {
                size_t length = (size_t)(dot - expression);
                const char *right_side = dot + sizeof("·") - 1u;
                if (length == 0u || length >= sizeof(first) ||
                    strlen(right_side) >= sizeof(second)) return CALC_ERROR_SYNTAX;
                memcpy(first, expression, length);
                first[length] = '\0';
                strcpy(second, right_side);
                two_arguments = true;
                op = VECTOR_DOT;
            }
            if (!vector_name(first, engine, &left, &left_slot) ||
                left->dimension < 2u || left->dimension > 3u) return CALC_ERROR_ARGUMENT;
            status = vector_decimal_operand(engine, left_slot, left,
                left_decimal_scratch, &left_decimal);
            if (status != CALC_OK) return status;
            if (two_arguments) {
                if (!vector_name(second, engine, &right, &right_slot) ||
                    right->dimension < 2u || right->dimension > 3u) return CALC_ERROR_ARGUMENT;
                status = vector_decimal_operand(engine, right_slot, right,
                    right_decimal_scratch, &right_decimal);
                if (status != CALC_OK) return status;
            }
            if (handled != NULL) *handled = true;
            switch (op) {
            case VECTOR_DOT: {
                const size_t workspace_count = 6u;
                calc_decimal_t *workspace;
                calc_decimal_t scalar;
                if (controller->workspace_allocate == NULL ||
                    controller->workspace_release == NULL)
                    return CALC_ERROR_CAPACITY;
                workspace = controller->workspace_allocate(
                    controller->workspace_context,
                    workspace_count * sizeof(*workspace), sizeof(uint32_t));
                if (workspace == NULL) return CALC_ERROR_CAPACITY;
                status = calculator_vector_dot_decimal_cw_v1(
                    left, right, left_decimal, right_decimal,
                    workspace, workspace_count, &scalar);
                controller->workspace_release(controller->workspace_context,
                    workspace, workspace_count * sizeof(*workspace));
                return status == CALC_OK ?
                    show_vector_scalar_decimal(controller, &scalar) : status;
            }
            case VECTOR_CROSS: {
                const size_t workspace_count = 6u;
                calc_decimal_t *workspace;
                calc_decimal_t cross_result[3];
                if (controller->workspace_allocate == NULL ||
                    controller->workspace_release == NULL)
                    return CALC_ERROR_CAPACITY;
                workspace = controller->workspace_allocate(
                    controller->workspace_context,
                    workspace_count * sizeof(*workspace), sizeof(uint32_t));
                if (workspace == NULL) return CALC_ERROR_CAPACITY;
                status = calculator_vector_cross_decimal_cw_v1(
                    left, right, left_decimal, right_decimal,
                    workspace, workspace_count, cross_result);
                controller->workspace_release(controller->workspace_context,
                    workspace, workspace_count * sizeof(*workspace));
                if (status != CALC_OK) return status;
                status = calculator_engine_sync_vector_ans_decimal_v1(
                    engine, 3u, cross_result);
                return status == CALC_OK ?
                    show_vector(controller, &engine->vector_ans,
                                CALC_ENGINE_VECTOR_SLOTS) : status;
            }
            case VECTOR_ANGLE: {
                const size_t workspace_count = 6u;
                calc_decimal_t *workspace;
                calc_decimal_t scalar;
                if (controller->workspace_allocate == NULL ||
                    controller->workspace_release == NULL)
                    return CALC_ERROR_CAPACITY;
                workspace = controller->workspace_allocate(
                    controller->workspace_context,
                    workspace_count * sizeof(*workspace), sizeof(uint32_t));
                if (workspace == NULL) return CALC_ERROR_CAPACITY;
                status = calculator_vector_angle_decimal_cw_v1(
                    left, right, left_decimal, right_decimal, engine->angle,
                    workspace, workspace_count, &scalar);
                controller->workspace_release(controller->workspace_context,
                    workspace, workspace_count * sizeof(*workspace));
                return status == CALC_OK ?
                    show_vector_scalar_decimal(controller, &scalar) : status;
            }
            case VECTOR_UNIT: {
                const size_t workspace_count = 6u;
                calc_decimal_t *workspace;
                calc_decimal_t unit_result[3];
                if (controller->workspace_allocate == NULL ||
                    controller->workspace_release == NULL)
                    return CALC_ERROR_CAPACITY;
                workspace = controller->workspace_allocate(
                    controller->workspace_context,
                    workspace_count * sizeof(*workspace), sizeof(uint32_t));
                if (workspace == NULL) return CALC_ERROR_CAPACITY;
                status = calculator_vector_normalize_decimal_cw_v1(
                    left, left_decimal, workspace, workspace_count,
                    unit_result);
                controller->workspace_release(controller->workspace_context,
                    workspace, workspace_count * sizeof(*workspace));
                if (status != CALC_OK) return status;
                status = calculator_engine_sync_vector_ans_decimal_v1(
                    engine, left->dimension, unit_result);
                return status == CALC_OK ?
                    show_vector(controller, &engine->vector_ans,
                                CALC_ENGINE_VECTOR_SLOTS) : status;
            }
            case VECTOR_ABS: {
                const size_t workspace_count = 6u;
                calc_decimal_t *workspace;
                calc_decimal_t magnitude;
                if (controller->workspace_allocate == NULL ||
                    controller->workspace_release == NULL)
                    return CALC_ERROR_CAPACITY;
                workspace = controller->workspace_allocate(
                    controller->workspace_context,
                    workspace_count * sizeof(*workspace), sizeof(uint32_t));
                if (workspace == NULL) return CALC_ERROR_CAPACITY;
                status = calculator_vector_magnitude_decimal_cw_v1(
                    left, left_decimal, workspace, workspace_count, &magnitude);
                controller->workspace_release(controller->workspace_context,
                    workspace, workspace_count * sizeof(*workspace));
                return status == CALC_OK ?
                    show_vector_scalar_decimal(controller, &magnitude) : status;
            }
            default:
                return CALC_ERROR_UNSUPPORTED;
            }
        }
    }

    operator_position = vector_binary_operator(expression);
    if (operator_position == NULL) {
        if (strstr(expression, "Vct") != NULL) return CALC_ERROR_SYNTAX;
        return CALC_OK;
    }
    left_length = (size_t)(operator_position - expression);
    if (left_length == 0u || left_length >= sizeof(left_name) ||
        strlen(operator_position + 1u) >= sizeof(right_name)) return CALC_ERROR_SYNTAX;
    memcpy(left_name, expression, left_length);
    left_name[left_length] = '\0';
    strcpy(right_name, operator_position + 1u);
    {
        bool left_vector = vector_name(left_name, engine, &left, &left_slot);
        bool right_vector = vector_name(right_name, engine, &right, &right_slot);
        const calc_decimal_t *left_decimal = NULL;
        const calc_decimal_t *right_decimal = NULL;
        calc_decimal_t left_decimal_scratch[3];
        calc_decimal_t right_decimal_scratch[3];
        const size_t workspace_count = 6u;
        calc_decimal_t values[3];
        calc_decimal_t *workspace;
        uint8_t dimension;
        bool cross_product = false;
        if (!left_vector && !right_vector) {
            if (strstr(expression, "Vct") != NULL) return CALC_ERROR_SYNTAX;
            return CALC_OK;
        }
        if ((left_vector && (left->dimension < 2u || left->dimension > 3u)) ||
            (right_vector && (right->dimension < 2u || right->dimension > 3u)))
            return CALC_ERROR_ARGUMENT;
        if (left_vector) {
            status = vector_decimal_operand(engine, left_slot, left,
                left_decimal_scratch, &left_decimal);
            if (status != CALC_OK) return status;
        }
        if (right_vector) {
            status = vector_decimal_operand(engine, right_slot, right,
                right_decimal_scratch, &right_decimal);
            if (status != CALC_OK) return status;
        }
        if (*operator_position == '*' && left_vector && right_vector) {
            cross_product = true;
            dimension = 3u;
        } else if (*operator_position == '*' && left_vector != right_vector) {
            calc_decimal_t scalar;
            const char *scalar_expression = left_vector ? right_name : left_name;
            const calc_vector_t *vector = left_vector ? left : right;
            const calc_decimal_t *vector_decimal = left_vector ?
                left_decimal : right_decimal;
            status = evaluate_parameter_decimal(controller, scalar_expression,
                                                &scalar);
            if (status != CALC_OK) return status;
            if (controller->workspace_allocate == NULL ||
                controller->workspace_release == NULL)
                return CALC_ERROR_CAPACITY;
            workspace = controller->workspace_allocate(
                controller->workspace_context,
                workspace_count * sizeof(*workspace), sizeof(uint32_t));
            if (workspace == NULL) return CALC_ERROR_CAPACITY;
            status = calculator_vector_scale_decimal_cw_v1(
                vector, vector_decimal, &scalar, workspace, workspace_count,
                values);
            controller->workspace_release(controller->workspace_context,
                workspace, workspace_count * sizeof(*workspace));
            dimension = vector->dimension;
        } else if (*operator_position == '+' && left_vector && right_vector) {
            if (controller->workspace_allocate == NULL ||
                controller->workspace_release == NULL)
                return CALC_ERROR_CAPACITY;
            workspace = controller->workspace_allocate(
                controller->workspace_context,
                workspace_count * sizeof(*workspace), sizeof(uint32_t));
            if (workspace == NULL) return CALC_ERROR_CAPACITY;
            status = calculator_vector_add_subtract_decimal_cw_v1(
                left, right, left_decimal, right_decimal, 0u,
                workspace, workspace_count, values);
            controller->workspace_release(controller->workspace_context,
                workspace, workspace_count * sizeof(*workspace));
            dimension = left->dimension;
        } else if (*operator_position == '-' && left_vector && right_vector) {
            if (controller->workspace_allocate == NULL ||
                controller->workspace_release == NULL)
                return CALC_ERROR_CAPACITY;
            workspace = controller->workspace_allocate(
                controller->workspace_context,
                workspace_count * sizeof(*workspace), sizeof(uint32_t));
            if (workspace == NULL) return CALC_ERROR_CAPACITY;
            status = calculator_vector_add_subtract_decimal_cw_v1(
                left, right, left_decimal, right_decimal, 1u,
                workspace, workspace_count, values);
            controller->workspace_release(controller->workspace_context,
                workspace, workspace_count * sizeof(*workspace));
            dimension = left->dimension;
        } else return CALC_ERROR_SYNTAX;
        if (cross_product) {
            if (controller->workspace_allocate == NULL ||
                controller->workspace_release == NULL)
                return CALC_ERROR_CAPACITY;
            workspace = controller->workspace_allocate(
                controller->workspace_context,
                workspace_count * sizeof(*workspace), sizeof(uint32_t));
            if (workspace == NULL) return CALC_ERROR_CAPACITY;
            status = calculator_vector_cross_decimal_cw_v1(
                left, right, left_decimal, right_decimal, workspace,
                workspace_count, values);
            controller->workspace_release(controller->workspace_context,
                workspace, workspace_count * sizeof(*workspace));
        }
        if (status != CALC_OK) return status;
        status = calculator_engine_sync_vector_ans_decimal_v1(
            engine, dimension, values);
        if (status != CALC_OK) return status;
        if (handled != NULL) *handled = true;
        return show_vector(controller, &engine->vector_ans,
                           CALC_ENGINE_VECTOR_SLOTS);
    }
}

static bool whole_function_call(const char *expression)
{
    const char *position = strchr(expression, '(');
    unsigned depth = 0u;
    if (position == NULL) return false;
    for (; *position != '\0'; ++position) {
        if (*position == '(') ++depth;
        else if (*position == ')' && depth != 0u && --depth == 0u) return position[1] == '\0';
    }
    return false;
}

/* FX-991 display format: Norm keeps the automatic formatter, Fix rounds to
   n decimals and Sci prints n decimal places with an explicit exponent. */
static calc_status_t format_display_result(const calculator_controller_t *controller,
                                           double value, char *result,
                                           size_t capacity)
{
    unsigned format = controller->ui->number_format;
    if (controller->ui->engineering_symbols && (format == 0u || format == 21u)) {
        calc_status_t status=calculator_engine_format_engineering_symbol(value,result,capacity);
        if (status != CALC_ERROR_DOMAIN) return status;
    }
    if (format == 19u) return calculator_engine_format_real_fixed(value, 0u, result, capacity);
    if (format == 20u) return calculator_engine_format_real_sci(value, 9u, result, capacity);
    if (format == 21u) {
        return calculator_engine_format_norm(value, true, result, capacity);
    }
    if (format == 0u) {
        return calculator_engine_format_norm(value, false, result, capacity);
    }
    if (format <= 9u) {
        /* Fix shows trailing zeros, so the fixed formatter is used directly. */
        return calculator_engine_format_real_fixed(value, format, result, capacity);
    }
    return calculator_engine_format_real_sci(value, format - 10u, result, capacity);
}

static calc_status_t format_display_decimal_result(
    const calculator_controller_t *controller, const calc_decimal_t *decimal,
    double value, char *result, size_t capacity)
{
    unsigned format = controller->ui->number_format;
    if (controller->ui->engineering_symbols && (format == 0u || format == 21u))
        return format_display_result(controller, value, result, capacity);
    return calculator_engine_format_decimal_real(decimal, (uint8_t)format,
                                                  result, capacity);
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
    exponent = floor(log10(fabs(value)) / 3.0) * 3.0 - 3.0 * (double)steps;
    if (exponent < -300.0 || exponent > 300.0) return CALC_ERROR_DOMAIN;
    mantissa = value / pow(10.0, exponent);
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

static calc_status_t format_equation_root(calculator_controller_t *controller,
    calc_complex_t root, char format, char *text, size_t capacity)
{
    bool complex_root;
    complex_root = fabs(root.imag) >= 1.0e-10;
    if (format == (char)0xff) {
        if (complex_root)
            return calculator_engine_format_complex(root,
                controller->engine.angle, false, text, capacity);
        return format_display_result(controller, root.real, text, capacity);
    }
    if (complex_root) {
        if (format == 6u || format == 7u)
            return calculator_engine_format_complex(root,
                controller->engine.angle, format == 7u, text, capacity);
        return CALC_ERROR_DOMAIN;
    }
    switch ((uint8_t)format) {
    case 0u:
        return format_display_result(controller, root.real, text, capacity);
    case 1u:
        return calculator_engine_format_real(root.real, text, capacity);
    case 2u:
        return calculator_engine_format_fraction(root.real, text, capacity);
    case 3u:
    case 4u:
    case 5u:
        return calculator_engine_format_special(root.real, (uint8_t)format,
                                                text, capacity);
    case 8u: {
        double saved_value = controller->scalar_result_value;
        int saved_steps = controller->engineering_steps;
        calc_status_t status;
        controller->scalar_result_value = root.real;
        controller->engineering_steps = 0;
        status = format_engineering(controller, text, capacity);
        controller->scalar_result_value = saved_value;
        controller->engineering_steps = saved_steps;
        return status;
    }
    default:
        return CALC_ERROR_DOMAIN;
    }
}

static calc_status_t render_equation_roots(calculator_controller_t *controller,
    const calc_equation_solution_t *solution,
    char *output, size_t output_capacity, char *selected, size_t selected_capacity)
{
    calculator_ui_t *ui = controller->ui;
    size_t used = 0u;
    uint8_t index;
    if (solution == NULL || !ui->equation_roots_valid || ui->equation_root_count == 0u ||
        ui->equation_root_count > CALCULATOR_UI_EQUATION_ROOT_CAPACITY ||
        output == NULL || output_capacity == 0u || selected == NULL ||
        selected_capacity == 0u) return CALC_ERROR_ARGUMENT;
    output[0] = '\0';
    selected[0] = '\0';
    for (index = 0u; index < ui->equation_root_count; ++index) {
        char number[64];
        char label[8];
        char line[80];
        int written;
        calc_complex_t root = solution->roots[index];
        bool complex_root = fabs(root.imag) >= 1.0e-10;
        calc_status_t status;
        if (ui->equation_root_format[index] == 0xffu) {
            status = complex_root ? calculator_engine_format_complex(root,
                controller->engine.angle, false, number, sizeof(number)) :
                format_display_result(controller, root.real, number,
                                      sizeof(number));
        } else {
            status = format_equation_root(controller, root,
                (char)ui->equation_root_format[index], number, sizeof(number));
        }
        if (status != CALC_OK) return status;
        written = snprintf(label, sizeof(label), "%sx%u=",
                           index == 0u ? "" : "\n", (unsigned)index + 1u);
        if (written < 0 || (size_t)written >= sizeof(label))
            return CALC_ERROR_CAPACITY;
        written = snprintf(line, sizeof(line), "%s%s", label, number);
        if (written < 0 || (size_t)written >= sizeof(line))
            return CALC_ERROR_CAPACITY;
        if (!append_advanced_text(output, output_capacity, &used, line))
            return CALC_ERROR_CAPACITY;
        if (index == ui->equation_root_index) {
            size_t length = strlen(number);
            if (length >= selected_capacity) return CALC_ERROR_CAPACITY;
            memcpy(selected, number, length + 1u);
        }
    }
    return selected[0] == '\0' ? CALC_ERROR_ARGUMENT : CALC_OK;
}

static calc_status_t refresh_equation_roots(calculator_controller_t *controller,
                                            bool advanced_result_page)
{
    char output[CALCULATOR_UI_RESULT_CAPACITY];
    char selected[64];
    calc_equation_solution_t solution;
    calc_status_t status = solve_equation_root_source(controller, &solution);
    if (status != CALC_OK) return status;
    status = render_equation_roots(controller, &solution, output,
        sizeof(output), selected, sizeof(selected));
    if (status != CALC_OK) return status;
    if (advanced_result_page) {
        if (!advanced_result(controller, output)) return CALC_ERROR_CAPACITY;
    }
    calculator_ui_set_result(controller->ui, output);
    update_result_format_mask(controller);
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

static bool export_answer_expression(const calculator_ui_t *ui, char *destination, size_t capacity)
{
    size_t start,end;
    unsigned depth=0u;
    if (!export_complete_expression(ui,destination,capacity)) return false;
    start=ui->statement_start;
    if (start >= strlen(destination)) start=0u;
    end=start;
    while (destination[end] != '\0') {
        if (destination[end] == '(') ++depth;
        if (destination[end] == ')' && depth > 0u) --depth;
        if (destination[end] == ':' && depth == 0u) break;
        ++end;
    }
    memmove(destination,destination+start,end-start); destination[end-start]='\0';
    end=strlen(destination);
    if (end >= 3u && destination[end-3u] == '-' && destination[end-2u] == '>') destination[end-3u]='\0';
    return true;
}

static calc_status_t evaluate_verification(calculator_controller_t *controller,
                                            const char *expression, bool *truth)
{
    if (controller->ui->app == CALCULATOR_UI_APP_COMPLEX) {
        const char *start = expression;
        const char *position = expression;
        char operand[CALCULATOR_UI_EXPRESSION_CAPACITY];
        calc_complex_t previous = {0.0, 0.0};
        bool first = true;
        bool result = true;
        char operation = 0;
        bool equal = false;
        unsigned depth = 0u;
        for (;;) {
            if (*position == '(') ++depth;
            if (*position == ')' && depth > 0u) --depth;
            if (*position == '\0' ||
                (depth == 0u && (strchr("=<>!", *position) != NULL))) {
                size_t length = (size_t)(position - start);
                calc_complex_t current;
                calc_error_info_t error_info;
                calc_status_t status;
                if (length == 0u || length >= sizeof(operand))
                    return CALC_ERROR_SYNTAX;
                memcpy(operand, start, length);
                operand[length] = '\0';
                status = calculator_engine_eval_complex_detailed(
                    &controller->engine, operand, &current, &error_info);
                if (status != CALC_OK) return status;
                if (!first) {
                    double scale = fmax(1.0, fmax(hypot(previous.real,
                        previous.imag), hypot(current.real, current.imag)));
                    bool same = hypot(previous.real - current.real,
                                      previous.imag - current.imag) <=
                                1.0e-12 * scale;
                    if (operation == '=') result = result && same;
                    else if (operation == '!') result = result && !same;
                    else return CALC_ERROR_DOMAIN;
                }
                previous = current;
                first = false;
                if (*position == '\0') break;
                operation = *position++;
                equal = *position == '=';
                if (equal) ++position;
                if ((operation == '!' && !equal) ||
                    (operation == '=' && equal) ||
                    (operation != '!' && operation != '='))
                    return CALC_ERROR_DOMAIN;
                start = position;
            } else {
                ++position;
            }
        }
        *truth = result;
        return CALC_OK;
    }
    const char *start = expression;
    const char *position = expression;
    char operand[CALCULATOR_UI_EXPRESSION_CAPACITY];
    double previous = 0.0;
    bool first = true;
    bool result = true;
    char operation = 0;
    bool equal = false;
    unsigned depth = 0u;
    for (;;) {
        if (*position == '(') ++depth;
        if (*position == ')' && depth > 0u) --depth;
        if (*position == '\0' || (depth == 0u && (strchr("=<>",*position) != NULL || (*position == '!' && position[1] == '=')))) {
            size_t length = (size_t)(position-start);
            double current;
            calc_status_t status;
            if (length == 0u || length >= sizeof(operand)) return CALC_ERROR_SYNTAX;
            memcpy(operand,start,length); operand[length]='\0';
            status = evaluate_parameter(controller,operand,&current);
            if (status != CALC_OK) return status;
            if (!first) {
                double tolerance = 1.0e-12*fmax(1.0,fmax(fabs(previous),fabs(current)));
                bool same = fabs(previous-current) <= tolerance;
                if (operation == '=') result = result && same;
                else if (operation == '!') result = result && !same;
                else if (operation == '<') result = result && (previous < current || (equal && same));
                else if (operation == '>') result = result && (previous > current || (equal && same));
            }
            previous=current; first=false;
            if (*position == '\0') break;
            operation=*position++;
            equal = *position == '=';
            if (equal) ++position;
            if (operation == '!' && !equal) return CALC_ERROR_SYNTAX;
            start=position;
        } else ++position;
    }
    *truth=result;
    return CALC_OK;
}

static bool statistics_token_equal(const char *text, size_t length, const char *token)
{
    size_t index;
    if (strlen(token) != length) return false;
    for (index = 0u; index < length; ++index) {
        char left = text[index];
        char right = token[index];
        if (left >= 'A' && left <= 'Z') left = (char)(left - 'A' + 'a');
        if (right >= 'A' && right <= 'Z') right = (char)(right - 'A' + 'a');
        if (left != right) return false;
    }
    return true;
}

static bool is_statistics_scalar_token(const char *text, size_t length)
{
    static const char *const tokens[] = {
        "xbar", "sumx", "sumx2", "sumx3", "sumx4", "sumx2y", "sigmax",
        "sigma2x", "sx", "s2x", "n", "minx", "q1", "med", "q3", "maxx",
        "ybar", "sumy", "sumy2", "sumxy", "sumx2y", "sigmay", "sigma2y",
        "sy", "s2y", "miny", "maxy", "a", "b", "c", "r"
    };
    size_t index;
    for (index = 0u; index < sizeof(tokens) / sizeof(tokens[0]); ++index)
        if (statistics_token_equal(text, length, tokens[index])) return true;
    return false;
}

static calc_regression_type_t statistics_regression_kind(uint8_t selection)
{
    static const calc_regression_type_t kinds[7] = {
        CALC_REGRESSION_LINEAR, CALC_REGRESSION_QUADRATIC,
        CALC_REGRESSION_LOGARITHMIC, CALC_REGRESSION_EXPONENTIAL,
        CALC_REGRESSION_EXPONENTIAL_BASE, CALC_REGRESSION_POWER,
        CALC_REGRESSION_INVERSE
    };
    return kinds[selection >= 1u && selection <= 7u ? selection - 1u : 0u];
}

static calc_status_t statistics_calculation_environment(
    calculator_controller_t *controller, calc_statistics_summary_t *summary,
    double quartiles[5], calc_regression_t *regression,
    calc_status_t *regression_status)
{
    const calc_statistics_t *statistics = &controller->engine.statistics;
    size_t index;
    calc_status_t status = calculator_statistics_summarize(statistics, summary);
    if (status != CALC_OK) return status;
    for (index = 0u; index < 5u; ++index) {
        status = calculator_statistics_quantile(statistics, (double)index / 4.0,
                                                false, &quartiles[index]);
        if (status != CALC_OK) return status;
    }
    if (controller->ui->statistics_paired) {
        *regression_status = calculator_statistics_regression(statistics,
            statistics_regression_kind(controller->ui->statistics_regression_type),
            regression);
    } else *regression_status = CALC_ERROR_ARGUMENT;
    return CALC_OK;
}

static calc_status_t statistics_scalar_value(
    calculator_controller_t *controller, const char *token, size_t length,
    const calc_statistics_summary_t *summary, const double quartiles[5],
    const calc_regression_t *regression, calc_status_t regression_status,
    double *value)
{
    const calc_statistics_t *statistics = &controller->engine.statistics;
    if (statistics_token_equal(token,length,"xbar")) *value = summary->mean_x;
    else if (statistics_token_equal(token,length,"sumx")) *value = summary->sum_x;
    else if (statistics_token_equal(token,length,"sumx2")) *value = summary->sum_x2;
    else if (statistics_token_equal(token,length,"sumx3") ||
             statistics_token_equal(token,length,"sumx4")) {
        unsigned power = statistics_token_equal(token,length,"sumx3") ? 3u : 4u;
        size_t row;
        *value = 0.0;
        for (row = 0u; row < statistics->count && row < CALC_ENGINE_STAT_CAPACITY; ++row)
            *value += (double)statistics->frequency[row] * pow(statistics->x[row], (double)power);
    } else if (statistics_token_equal(token,length,"sumx2y")) {
        size_t row;
        if (!controller->ui->statistics_paired) return CALC_ERROR_ARGUMENT;
        *value = 0.0;
        for (row = 0u; row < statistics->count && row < CALC_ENGINE_STAT_CAPACITY; ++row)
            *value += (double)statistics->frequency[row] * statistics->x[row] * statistics->x[row] * statistics->y[row];
    }
    else if (statistics_token_equal(token,length,"sigmax")) *value = summary->population_stddev_x;
    else if (statistics_token_equal(token,length,"sigma2x")) *value = summary->population_variance_x;
    else if (statistics_token_equal(token,length,"sx")) *value = summary->sample_stddev_x;
    else if (statistics_token_equal(token,length,"s2x")) *value = summary->sample_variance_x;
    else if (statistics_token_equal(token,length,"n")) *value = (double)summary->n;
    else if (statistics_token_equal(token,length,"minx")) *value = quartiles[0];
    else if (statistics_token_equal(token,length,"q1")) *value = quartiles[1];
    else if (statistics_token_equal(token,length,"med")) *value = quartiles[2];
    else if (statistics_token_equal(token,length,"q3")) *value = quartiles[3];
    else if (statistics_token_equal(token,length,"maxx")) *value = quartiles[4];
    else if (statistics_token_equal(token,length,"miny") ||
             statistics_token_equal(token,length,"maxy")) {
        size_t row;
        bool found = false;
        if (!controller->ui->statistics_paired) return CALC_ERROR_ARGUMENT;
        *value = statistics_token_equal(token,length,"miny") ? INFINITY : -INFINITY;
        for (row = 0u; row < statistics->count && row < CALC_ENGINE_STAT_CAPACITY; ++row) {
            if (statistics->frequency[row] == 0u) continue;
            found = true;
            if (statistics_token_equal(token,length,"miny"))
                *value = fmin(*value, statistics->y[row]);
            else *value = fmax(*value, statistics->y[row]);
        }
        if (!found) return CALC_ERROR_ARGUMENT;
    }
    else if (statistics_token_equal(token,length,"ybar")) {
        if (!controller->ui->statistics_paired) return CALC_ERROR_ARGUMENT;
        *value = summary->mean_y;
    } else if (statistics_token_equal(token,length,"sumy")) {
        if (!controller->ui->statistics_paired) return CALC_ERROR_ARGUMENT;
        *value = summary->sum_y;
    } else if (statistics_token_equal(token,length,"sumy2")) {
        if (!controller->ui->statistics_paired) return CALC_ERROR_ARGUMENT;
        *value = summary->sum_y2;
    } else if (statistics_token_equal(token,length,"sigmay")) {
        if (!controller->ui->statistics_paired) return CALC_ERROR_ARGUMENT;
        *value = summary->population_stddev_y;
    } else if (statistics_token_equal(token,length,"sigma2y")) {
        if (!controller->ui->statistics_paired) return CALC_ERROR_ARGUMENT;
        *value = summary->population_variance_y;
    } else if (statistics_token_equal(token,length,"sy")) {
        if (!controller->ui->statistics_paired) return CALC_ERROR_ARGUMENT;
        *value = summary->sample_stddev_y;
    } else if (statistics_token_equal(token,length,"s2y")) {
        if (!controller->ui->statistics_paired) return CALC_ERROR_ARGUMENT;
        *value = summary->sample_variance_y;
    } else if (statistics_token_equal(token,length,"sumxy")) {
        if (!controller->ui->statistics_paired) return CALC_ERROR_ARGUMENT;
        *value = summary->sum_xy;
    } else if (statistics_token_equal(token,length,"a") ||
               statistics_token_equal(token,length,"b") ||
               statistics_token_equal(token,length,"c") ||
               statistics_token_equal(token,length,"r")) {
        if (regression_status != CALC_OK) return regression_status;
        calc_regression_type_t kind = statistics_regression_kind(
            controller->ui->statistics_regression_type);
        if (statistics_token_equal(token,length,"a")) {
            *value = kind == CALC_REGRESSION_LINEAR ? regression->b :
                     kind == CALC_REGRESSION_QUADRATIC ? regression->c : regression->a;
        } else if (statistics_token_equal(token,length,"b")) {
            *value = kind == CALC_REGRESSION_LINEAR ? regression->a : regression->b;
        } else if (statistics_token_equal(token,length,"c")) {
            if (kind != CALC_REGRESSION_QUADRATIC) return CALC_ERROR_ARGUMENT;
            *value = regression->a;
        } else {
            if (kind == CALC_REGRESSION_QUADRATIC) return CALC_ERROR_ARGUMENT;
            *value = regression->correlation;
        }
    } else {
        return CALC_ERROR_ARGUMENT;
    }
    return isfinite(*value) ? CALC_OK : CALC_ERROR_OVERFLOW;
}

static calc_status_t expand_statistics_expression_internal(
    calculator_controller_t *controller, const char *source, char *destination,
    size_t capacity, unsigned recursion,
    const calc_statistics_summary_t *summary, const double quartiles[5],
    const calc_regression_t *regression, calc_status_t regression_status)
{
    size_t source_index = 0u;
    size_t used = 0u;
    calc_status_t status;
    if (recursion > 4u || capacity == 0u) return CALC_ERROR_CAPACITY;
    while (source[source_index] != '\0') {
        if ((source[source_index] >= 'A' && source[source_index] <= 'Z') ||
            (source[source_index] >= 'a' && source[source_index] <= 'z')) {
            size_t start = source_index;
            size_t length;
            while ((source[source_index] >= 'A' && source[source_index] <= 'Z') ||
                   (source[source_index] >= 'a' && source[source_index] <= 'z') ||
                   (source[source_index] >= '0' && source[source_index] <= '9') ||
                   source[source_index] == '_') ++source_index;
            length = source_index - start;
            if ((statistics_token_equal(source + start, length, "P") ||
                 statistics_token_equal(source + start, length, "Q") ||
                 statistics_token_equal(source + start, length, "R") ||
                 statistics_token_equal(source + start, length, "t") ||
                 statistics_token_equal(source + start, length, "yhat") ||
                 statistics_token_equal(source + start, length, "xhat") ||
                 statistics_token_equal(source + start, length, "xhat1") ||
                 statistics_token_equal(source + start, length, "xhat2")) &&
                source[source_index] == '(') {
                size_t argument_start = source_index + 1u;
                size_t end = argument_start;
                unsigned depth = 1u;
                char argument[CALCULATOR_UI_EXPRESSION_CAPACITY];
                char expanded[CALCULATOR_UI_EXPRESSION_CAPACITY];
                double input;
                double prediction[2] = {0.0, 0.0};
                size_t roots = 1u;
                char number[32];
                while (source[end] != '\0' && depth != 0u) {
                    if (source[end] == '(') ++depth;
                    else if (source[end] == ')') --depth;
                    if (depth != 0u) ++end;
                }
                if (depth != 0u || end - argument_start >= sizeof(argument))
                    return CALC_ERROR_SYNTAX;
                memcpy(argument, source + argument_start, end - argument_start);
                argument[end - argument_start] = '\0';
                status = expand_statistics_expression_internal(controller, argument,
                    expanded, sizeof(expanded), recursion + 1u, summary,
                    quartiles, regression, regression_status);
                if (status == CALC_OK) status = evaluate_parameter(controller,
                    expanded, &input);
                if (status != CALC_OK) return status;
                if (statistics_token_equal(source + start,length,"P") ||
                    statistics_token_equal(source + start,length,"Q") ||
                    statistics_token_equal(source + start,length,"R") ||
                    statistics_token_equal(source + start,length,"t")) {
                    if (controller->ui->statistics_paired) return CALC_ERROR_ARGUMENT;
                    if (statistics_token_equal(source + start,length,"t")) {
                        if (summary->population_stddev_x == 0.0) return CALC_ERROR_SINGULAR;
                        prediction[0] = (input - summary->mean_x) /
                                        summary->population_stddev_x;
                    } else if (statistics_token_equal(source + start,length,"P")) {
                        prediction[0] = 0.5 * erfc(-input / sqrt(2.0));
                    } else if (statistics_token_equal(source + start,length,"Q")) {
                        prediction[0] = 0.5 * erf(input / sqrt(2.0));
                    } else {
                        prediction[0] = 0.5 * erfc(input / sqrt(2.0));
                    }
                    status = isfinite(prediction[0]) ? CALC_OK : CALC_ERROR_OVERFLOW;
                } else if (statistics_token_equal(source + start,length,"yhat")) {
                    status = regression_status == CALC_OK ?
                        calculator_statistics_predict_y(regression,
                        statistics_regression_kind(controller->ui->statistics_regression_type),
                        input, &prediction[0]) : CALC_ERROR_ARGUMENT;
                } else {
                    status = regression_status == CALC_OK ?
                        calculator_statistics_predict_x(regression,
                        statistics_regression_kind(controller->ui->statistics_regression_type),
                        input, prediction, &roots) : CALC_ERROR_ARGUMENT;
                    if (status == CALC_OK && statistics_token_equal(source+start,length,"xhat2")) {
                        if (roots < 2u) status = CALC_ERROR_ARGUMENT;
                        else prediction[0] = prediction[1];
                    }
                }
                if (status != CALC_OK) return status;
                (void)snprintf(number, sizeof(number), "%.17g", prediction[0]);
                length = strlen(number);
                if (used + length >= capacity) return CALC_ERROR_CAPACITY;
                memcpy(destination + used, number, length);
                used += length;
                source_index = end + 1u;
                continue;
            }
            {
                double value;
                char number[32];
                status = statistics_scalar_value(controller, source + start,
                    length, summary, quartiles, regression, regression_status,
                    &value);
                if (status == CALC_OK) {
                    int written = snprintf(number, sizeof(number), "%.17g", value);
                    if (written < 0 || (size_t)written >= sizeof(number) ||
                        used + (size_t)written >= capacity) return CALC_ERROR_CAPACITY;
                    memcpy(destination + used, number, (size_t)written);
                    used += (size_t)written;
                    continue;
                }
                if (is_statistics_scalar_token(source + start, length)) return status;
                if (used + length >= capacity) return CALC_ERROR_CAPACITY;
                memcpy(destination + used, source + start, length);
                used += length;
            }
        } else {
            if (used + 1u >= capacity) return CALC_ERROR_CAPACITY;
            destination[used++] = source[source_index++];
        }
    }
    destination[used] = '\0';
    return CALC_OK;
}

static calc_status_t expand_statistics_expression(
    calculator_controller_t *controller, const char *source, char *destination,
    size_t capacity)
{
    calc_statistics_summary_t summary;
    calc_regression_t regression;
    double quartiles[5];
    calc_status_t regression_status;
    calc_status_t status = statistics_calculation_environment(controller,
        &summary, quartiles, &regression, &regression_status);
    if (status != CALC_OK) return status;
    return expand_statistics_expression_internal(controller, source, destination,
        capacity, 0u, &summary, quartiles, &regression, regression_status);
}

static bool extract_simp_command(char *expression, int64_t *divisor)
{
    char *command = NULL;
    char *search = expression;
    char *argument;
    int64_t parsed = 0;
    while ((search = strstr(search, "Simp")) != NULL) {
        command = search;
        search += 4;
    }
    if (command == NULL) return false;
    argument = command + 4;
    if (*argument == '(') {
        ++argument;
        if (*argument < '0' || *argument > '9') return false;
        while (*argument >= '0' && *argument <= '9') {
            if (parsed > (INT64_MAX - (*argument - '0')) / 10) return false;
            parsed = parsed * 10 + (*argument++ - '0');
        }
        if (*argument++ != ')' || *argument != '\0') return false;
    } else if (*argument != '\0') {
        if (*argument < '0' || *argument > '9') return false;
        while (*argument >= '0' && *argument <= '9') {
            if (parsed > (INT64_MAX - (*argument - '0')) / 10) return false;
            parsed = parsed * 10 + (*argument++ - '0');
        }
        if (*argument != '\0') return false;
    }
    *command = '\0';
    while (command > expression &&
           (command[-1] == ' ' || command[-1] == '\t')) --command;
    *command = '\0';
    *divisor = parsed;
    return expression[0] != '\0';
}

typedef struct {
    uint16_t start;
    uint16_t end;
    uint16_t argument_start[4];
    uint16_t argument_end[4];
    uint8_t kind;
    uint8_t argument_count;
} calculus_call_t;

static bool expression_range_contains(const char *expression, size_t start,
                                      size_t end, const char *token,
                                      size_t token_length)
{
    if (end < start || token_length == 0u || end - start < token_length)
        return false;
    for (size_t index = start; index + token_length <= end; ++index) {
        if (memcmp(expression + index, token, token_length) == 0) return true;
    }
    return false;
}

static bool expression_contains_calculus_template(const char *expression)
{
    static const char *const templates[] = {"int(", "d/dx(", "sum(", "prod("};
    size_t length;
    if (expression == NULL) return false;
    length = strlen(expression);
    for (size_t token = 0u; token < sizeof(templates) / sizeof(templates[0]);
         ++token) {
        size_t token_length = strlen(templates[token]);
        if (expression_range_contains(expression, 0u, length, templates[token],
                                      token_length)) return true;
    }
    return false;
}

static bool parse_calculus_calls(const char *expression, calculus_call_t *calls,
                                 uint8_t capacity, uint8_t *count_out)
{
    size_t length;
    size_t index;
    if (expression == NULL || calls == NULL || count_out == NULL ||
        capacity == 0u) return false;
    length = strlen(expression);
    if (length == 0u || length > UINT16_MAX)
        return false;
    *count_out = 0u;
    for (index = 0u; index < length; ++index) {
        calculus_call_t *call;
        size_t name_length = 0u;
        uint8_t kind = 0u;
        size_t open;
        uint8_t depth = 1u;
        uint8_t argument_count = 0u;
        size_t argument_start;
        size_t cursor;
        if (index != 0u &&
            ((expression[index - 1u] >= 'A' && expression[index - 1u] <= 'Z') ||
             (expression[index - 1u] >= 'a' && expression[index - 1u] <= 'z') ||
             (expression[index - 1u] >= '0' && expression[index - 1u] <= '9') ||
             expression[index - 1u] == '_')) continue;
        if (strncmp(expression + index, "int(", 4u) == 0) {
            name_length = 3u;
            kind = 1u;
        } else if (strncmp(expression + index, "d/dx(", 5u) == 0) {
            name_length = 4u;
            kind = 2u;
        } else if (strncmp(expression + index, "sum(", 4u) == 0) {
            name_length = 3u;
            kind = 3u;
        } else if (strncmp(expression + index, "prod(", 5u) == 0) {
            name_length = 4u;
            kind = 4u;
        } else continue;
        if (*count_out >= capacity) return false;
        call = &calls[*count_out];
        memset(call, 0, sizeof(*call));
        call->start = (uint16_t)index;
        call->kind = kind;
        open = index + name_length;
        argument_start = open + 1u;
        cursor = argument_start;
        while (cursor < length) {
            char current = expression[cursor];
            if (current == '(') {
                if (depth == UINT8_MAX) return false;
                ++depth;
            } else if (current == ')') {
                if (--depth == 0u) {
                    if (argument_count >= 4u) return false;
                    call->argument_start[argument_count] = (uint16_t)argument_start;
                    call->argument_end[argument_count] = (uint16_t)cursor;
                    ++argument_count;
                    call->argument_count = argument_count;
                    call->end = (uint16_t)(cursor + 1u);
                    break;
                }
            } else if (current == ',' && depth == 1u) {
                if (argument_count >= 3u) return false;
                call->argument_start[argument_count] = (uint16_t)argument_start;
                call->argument_end[argument_count] = (uint16_t)cursor;
                ++argument_count;
                argument_start = cursor + 1u;
            }
            ++cursor;
        }
        if (cursor >= length || depth != 0u) return false;
        if ((kind == 1u && argument_count != 3u && argument_count != 4u) ||
            (kind == 2u && argument_count != 2u && argument_count != 3u) ||
            ((kind == 3u || kind == 4u) && argument_count != 3u))
            return false;
        for (uint8_t argument = 0u; argument < call->argument_count; ++argument) {
            if (call->argument_start[argument] == call->argument_end[argument])
                return false;
        }
        ++*count_out;
        index = call->end - 1u;
    }
    return *count_out != 0u;
}

static bool evaluate_calculus_argument(calculator_controller_t *controller,
                                       const char *expression, uint16_t start,
                                       uint16_t end, double *value)
{
    char argument[CALCULATOR_UI_EXPRESSION_CAPACITY];
    size_t length = (size_t)end - start;
    if (length == 0u || length >= sizeof(argument)) return false;
    memcpy(argument, expression + start, length);
    argument[length] = '\0';
    {
        calc_status_t status = evaluate_parameter(controller, argument, value);
        restore_calculus_ans(controller);
        return status == CALC_OK;
    }
}

static bool evaluate_calculus_argument_decimal(
    calculator_controller_t *controller, const char *expression,
    uint16_t start, uint16_t end, calc_decimal_t *value)
{
    char argument[CALCULATOR_UI_EXPRESSION_CAPACITY];
    size_t length = (size_t)end - start;
    calc_status_t status;
    if (length == 0u || length >= sizeof(argument) || value == NULL)
        return false;
    memcpy(argument, expression + start, length);
    argument[length] = '\0';
    status = calculator_engine_eval_simple_cw_decimal(
        &controller->engine, argument, value);
    restore_calculus_ans(controller);
    /* CW interval endpoints, derivative positions and tolerances must not be
       silently reconstructed from a binary64 compatibility evaluation. */
    return status == CALC_OK;
}

static bool start_calculus_job_operation(calculator_controller_t *controller)
{
    calculator_ui_t *ui = controller->ui;
    uint8_t index = controller->calculus_operation_index;
    calculus_call_t call;
    double lower = 0.0;
    double upper = 0.0;
    calc_decimal_t lower_decimal;
    calc_decimal_t upper_decimal;
    calc_decimal_t tolerance_decimal;
    calc_status_t status;
    if (index >= controller->calculus_operation_count) return false;
    memset(&call, 0, sizeof(call));
    call.start = controller->calculus_operation_start[index];
    call.end = controller->calculus_operation_end[index];
    call.kind = controller->calculus_operation_kind[index];
    call.argument_count = controller->calculus_operation_argument_count[index];
    memcpy(call.argument_start, controller->calculus_argument_start[index],
           sizeof(call.argument_start));
    memcpy(call.argument_end, controller->calculus_argument_end[index],
           sizeof(call.argument_end));
    {
        size_t body_start = call.argument_start[0];
        size_t body_length = (size_t)call.argument_end[0] - body_start;
        if (body_length >= sizeof(controller->calculus_body)) {
            calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_FORMULA_TOO_LONG);
            return false;
        }
        memcpy(controller->calculus_body,
               controller->numeric_job_expression + body_start, body_length);
        controller->calculus_body[body_length] = '\0';
    }
    if (call.kind == 1u || call.kind == 3u || call.kind == 4u) {
        bool arguments_valid;
        if (call.kind == 1u) {
            arguments_valid = evaluate_calculus_argument_decimal(controller,
                controller->numeric_job_expression, call.argument_start[1],
                call.argument_end[1], &lower_decimal) &&
                evaluate_calculus_argument_decimal(controller,
                controller->numeric_job_expression, call.argument_start[2],
                call.argument_end[2], &upper_decimal);
        } else {
            arguments_valid = evaluate_calculus_argument(controller,
                controller->numeric_job_expression, call.argument_start[1],
                call.argument_end[1], &lower) &&
                evaluate_calculus_argument(controller,
                controller->numeric_job_expression, call.argument_start[2],
                call.argument_end[2], &upper);
        }
        if (!arguments_valid) {
            calculator_ui_set_error_id(ui, call.kind == 1u ?
                CALCULATOR_UI_MESSAGE_INTEGRAL_RANGE_INVALID :
                CALCULATOR_UI_MESSAGE_ARGUMENT);
            return false;
        }
        if (call.kind == 1u) {
            if (call.argument_count == 4u) {
                if (!evaluate_calculus_argument_decimal(controller,
                        controller->numeric_job_expression,
                        call.argument_start[3], call.argument_end[3],
                        &tolerance_decimal)) {
                    calculator_ui_set_error_id(ui,
                        CALCULATOR_UI_MESSAGE_INTEGRAL_TOLERANCE_INVALID);
                    return false;
                }
            } else if (calculator_engine_eval_simple_cw_decimal(
                    &controller->engine, "1E-10", &tolerance_decimal) != CALC_OK) {
                calculator_ui_set_error_id(ui,
                    CALCULATOR_UI_MESSAGE_INTEGRAL_TOLERANCE_INVALID);
                return false;
            }
        }
    } else {
        bool position_valid;
        if (call.kind == 2u) {
            position_valid = evaluate_calculus_argument_decimal(controller,
                controller->numeric_job_expression, call.argument_start[1],
                call.argument_end[1], &lower_decimal);
        } else {
            position_valid = evaluate_calculus_argument(controller,
                controller->numeric_job_expression, call.argument_start[1],
                call.argument_end[1], &lower);
        }
        if (!position_valid) {
            calculator_ui_set_error_id(ui,
                CALCULATOR_UI_MESSAGE_DERIVATIVE_POSITION_INVALID);
            return false;
        }
        if (call.argument_count == 3u) {
            if (!evaluate_calculus_argument_decimal(controller,
                    controller->numeric_job_expression, call.argument_start[2],
                    call.argument_end[2], &tolerance_decimal)) {
                calculator_ui_set_error_id(ui,
                    CALCULATOR_UI_MESSAGE_DERIVATIVE_TOLERANCE_INVALID);
                return false;
            }
        } else if (calculator_engine_eval_simple_cw_decimal(
                &controller->engine, "1E-16", &tolerance_decimal) != CALC_OK) {
            calculator_ui_set_error_id(ui,
                CALCULATOR_UI_MESSAGE_DERIVATIVE_TOLERANCE_INVALID);
            return false;
        }
    }
    if (call.kind == 1u) {
        status = calculator_engine_integrate_job_init_cw_decimal_v1(
            controller->numeric_job_context,
            controller->numeric_job_context_size,
            CALC_INTEGRATE_DECIMAL_JOB_ABI_VERSION, &controller->engine,
            controller->calculus_body, &lower_decimal, &upper_decimal,
            &tolerance_decimal);
    } else if (call.kind == 2u) {
        status = calculator_engine_derivative_job_init_cw_decimal_v1(
            controller->numeric_job_context,
            controller->numeric_job_context_size,
            CALC_DERIVATIVE_DECIMAL_JOB_ABI_VERSION, &controller->engine,
            controller->calculus_body, &lower_decimal, &tolerance_decimal);
    } else {
        status = calculator_engine_sum_product_job_init_cw(
            controller->numeric_job_context,
            controller->numeric_job_context_size,
            CALC_NUMERIC_JOB_ABI_VERSION, &controller->engine,
            controller->calculus_body, lower, upper, call.kind == 4u);
    }
    if (status != CALC_OK) {
        set_status_error(controller, status);
        return false;
    }
    controller->calculus_job_kind = call.kind;
    controller->calculus_job_active = true;
    controller->scalar_result_valid = false;
    scalar_result_clear_decimal(controller);
    ui->calculus_job_kind = call.kind;
    ui->calculus_job_running = true;
    ui->screen = CALCULATOR_UI_SCREEN_ADVANCED_RESULT;
    ui->error = false;
    ui->advanced_result_valid = true;
    strcpy(ui->advanced_result, "正在计算...");
    return true;
}

static bool start_calculus_job(calculator_controller_t *controller,
                               const char *expression,
                               uint16_t next_statement,
                               char store_variable)
{
    calculator_ui_t *ui = controller->ui;
    calculus_call_t calls[CALCULATOR_CONTROLLER_MAX_CALCULUS_OPERATIONS];
    uint8_t count = 0u;
    size_t expression_length;
    if (ui->app != CALCULATOR_UI_APP_CALCULATE || ui->verify_enabled)
        return false;
    if (!parse_calculus_calls(expression, calls,
            CALCULATOR_CONTROLLER_MAX_CALCULUS_OPERATIONS, &count))
        return false;
    for (uint8_t operation = 0u; operation < count; ++operation) {
        const calculus_call_t *call = &calls[operation];
        for (uint8_t argument = 0u; argument < call->argument_count; ++argument) {
            size_t length = (size_t)call->argument_end[argument] -
                            call->argument_start[argument];
            const char *part = expression + call->argument_start[argument];
            if (expression_range_contains(part, 0u, length, "int(", 4u) ||
                expression_range_contains(part, 0u, length, "d/dx(", 5u) ||
                expression_range_contains(part, 0u, length, "sum(", 4u) ||
                expression_range_contains(part, 0u, length, "prod(", 5u)) {
                calculator_ui_set_error_id(ui,
                    CALCULATOR_UI_MESSAGE_CALCULUS_COMBINATION_UNAVAILABLE);
                return true;
            }
        }
    }
    if (strstr(expression, "->") != NULL) {
        calculator_ui_set_error_id(ui,
            CALCULATOR_UI_MESSAGE_CALCULUS_COMBINATION_UNAVAILABLE);
        return true;
    }
    expression_length = strlen(expression);
    if (expression_length >= sizeof(controller->numeric_job_expression)) {
        calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_EXPRESSION_TOO_LONG);
        return true;
    }
    memcpy(controller->numeric_job_expression, expression, expression_length + 1u);
    controller->calculus_operation_count = count;
    controller->calculus_operation_index = 0u;
    controller->calculus_statement_next_offset = next_statement;
    controller->calculus_statement_source_offset = ui->statement_start;
    controller->calculus_store_variable = store_variable;
    for (uint8_t operation = 0u; operation < count; ++operation) {
        controller->calculus_operation_start[operation] = calls[operation].start;
        controller->calculus_operation_end[operation] = calls[operation].end;
        controller->calculus_operation_kind[operation] = calls[operation].kind;
        controller->calculus_operation_argument_count[operation] =
            calls[operation].argument_count;
        memcpy(controller->calculus_argument_start[operation],
               calls[operation].argument_start,
               sizeof(calls[operation].argument_start));
        memcpy(controller->calculus_argument_end[operation],
               calls[operation].argument_end,
               sizeof(calls[operation].argument_end));
    }
    controller->calculus_saved_ans = controller->engine.ans;
    controller->calculus_saved_complex_ans = controller->engine.complex_ans;
    controller->calculus_saved_decimal_ans = controller->engine.decimal_ans;
    controller->calculus_saved_decimal_valid_mask =
        controller->engine.decimal_valid_mask;
    if (!acquire_numeric_job_context(controller,
            calculator_engine_numeric_job_size(),
            calculator_engine_numeric_job_alignment())) {
        calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_CAPACITY);
        controller->numeric_job_expression[0] = '\0';
        controller->calculus_operation_count = 0u;
        controller->calculus_store_variable = '\0';
        return true;
    }
    if (!start_calculus_job_operation(controller)) {
        restore_calculus_ans(controller);
        release_numeric_job_context(controller);
        controller->numeric_job_expression[0] = '\0';
        controller->calculus_body[0] = '\0';
        controller->calculus_operation_count = 0u;
        controller->calculus_store_variable = '\0';
        return true;
    }
    return true;
}

static char calc_assignment_target(const char *expression)
{
    if (expression[0] == '\0' || expression[1] != '=' || expression[2] == '\0' ||
        strchr(expression + 2, '=') != NULL) return '\0';
    char target = expression[0];
    if (target >= 'x' && target <= 'z') target = (char)(target - 'x' + 'X');
    return strchr("ABCDEFXYZM", target) != NULL ? target : '\0';
}

static void evaluate_expression(calculator_controller_t *controller, bool calc_assignment)
{
    calculator_ui_t *ui = controller->ui;
    calc_status_t status;
    char expression[CALCULATOR_UI_EXPRESSION_CAPACITY];
    char result[CALCULATOR_UI_RESULT_CAPACITY];
    char integrand[CALCULATOR_UI_EXPRESSION_CAPACITY];
    char lower[CALCULATOR_UI_EXPRESSION_CAPACITY];
    calc_error_info_t error_info = {CALC_OK, 0u};
    bool has_error_position = false;
    uint8_t next_statement = 0u;
    char store_variable = '\0';
    const char *remainder_operator = NULL;

    ui->equation_roots_valid = false;
    ui->equation_roots_from_advanced = false;
    ui->equation_root_count = 0u;
    ui->equation_root_index = 0u;
    ui->result_format_mask_valid = false;

    if (ui->expression[0] == '\0') {
        calculator_ui_set_error_at_id(ui, CALCULATOR_UI_MESSAGE_EXPRESSION_EMPTY, 0u);
        return;
    }
    if (!export_complete_expression(ui, expression, sizeof(expression))) {
        calculator_ui_set_error_at_id(ui, CALCULATOR_UI_MESSAGE_INCOMPLETE_FORMULA,
                                   incomplete_formula_cursor(ui));
        return;
    }
    {
        size_t start = ui->statement_running ? ui->statement_offset : 0u;
        size_t end = start;
        unsigned depth = 0u;
        if (start >= strlen(expression)) start=end=0u;
        while (expression[end] != '\0') {
            if (expression[end] == '(') ++depth;
            if (expression[end] == ')' && depth > 0u) --depth;
            if (expression[end] == ':' && depth == 0u) { next_statement=(uint8_t)(end+1u); break; }
            ++end;
        }
        ui->statement_start=(uint8_t)start;
        memmove(expression,expression+start,end-start);
        expression[end-start]='\0';
        end=strlen(expression);
        if (end >= 3u && expression[end-3u] == '-' && expression[end-2u] == '>') {
            store_variable=expression[end-1u];
            if (strchr("ABCDEFXYZM",store_variable) == NULL) { set_status_error(controller,CALC_ERROR_ARGUMENT); return; }
            expression[end-3u]='\0';
        } else if (calc_assignment && (store_variable = calc_assignment_target(expression)) != '\0') {
            memmove(expression, expression + 2u, end - 1u);
            ui->statement_start += 2u;
        }
    }
    status = calculator_engine_expand_functions(expression, controller->functions[0],
        controller->functions[1], expression, sizeof(expression));
    if (status != CALC_OK) { set_status_error(controller, status); return; }
    {
        int64_t divisor;
        if (extract_simp_command(expression, &divisor)) {
            double value;
            int64_t factor;
            if (!ui->fraction_simplification_manual ||
                ui->app != CALCULATOR_UI_APP_CALCULATE) {
                calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_MANUAL_SIMPLIFY_ONLY);
                return;
            }
            status = calculator_engine_simplify_fraction(expression,
                controller->engine.angle, divisor, result, sizeof(result),
                &value, &factor);
            if (status != CALC_OK) {
                set_status_error(controller, status);
                return;
            }
            controller->scalar_result_value = value;
            controller->scalar_result_valid = true;
            scalar_result_clear_decimal(controller);
            controller->scalar_result_fraction = true;
            controller->engine.ans = value;
            controller->engine.complex_ans.real = value;
            controller->engine.complex_ans.imag = 0.0;
            memcpy(ui->expression, expression, strlen(expression) + 1u);
            ui->cursor = (uint16_t)strlen(expression);
            ui->approximate_result = false;
            calculator_ui_store_replay(ui);
            calculator_ui_set_result(ui, result);
            update_result_format_mask(controller);
            return;
        }
    }
    status=calculator_engine_apply_rounding(expression,ui->number_format,expression,sizeof(expression));
    if (status != CALC_OK) { set_status_error(controller,status); return; }
    if (ui->app == CALCULATOR_UI_APP_STATISTICS && ui->statistics_calculation) {
        status = expand_statistics_expression(controller, expression, lower,
                                              sizeof(lower));
        if (status != CALC_OK) { set_status_error(controller, status); return; }
        (void)snprintf(expression, sizeof(expression), "%s", lower);
    }
    controller->scalar_result_valid = false;
    scalar_result_clear_decimal(controller);
    {
        unsigned depth=0u;
        bool compound_expression=false;
        const char *position;
        for (position=expression;*position != '\0';++position) {
            if (*position == '(') ++depth;
            if (*position == ')' && depth > 0u) --depth;
            if (depth == 0u && position > expression && strchr("+-*/",*position) != NULL && position[-1] != 'R') compound_expression=true;
            if (depth == 0u && position > expression && *position == 'R' &&
                !(position[1] >= 'a' && position[1] <= 'z') && !(position[1] >= 'A' && position[1] <= 'Z')) {
                if (remainder_operator != NULL) compound_expression=true;
                remainder_operator=position;
            }
        }
        if (compound_expression) remainder_operator=NULL;
    }
    if (ui->verify_enabled) {
        bool truth;
        status = strpbrk(expression, "=<>!") == NULL ? CALC_ERROR_SYNTAX :
            evaluate_verification(controller, expression, &truth);
        if (status != CALC_OK) {
            set_status_error(controller, status);
            return;
        }
        strcpy(result, truth ? "True" : "False");
        controller->scalar_result_value = truth ? 1.0 : 0.0;
        controller->scalar_result_valid = true;
        scalar_result_clear_decimal(controller);
        controller->scalar_result_fraction = false;
        goto evaluation_complete;
    }
    {
        bool matrix_handled = false;
        status = evaluate_matrix_expression(controller, expression,
            store_variable != '\0', &matrix_handled);
        if (status != CALC_OK) {
            set_status_error(controller, status);
            return;
        }
        if (matrix_handled) {
            if (store_variable != '\0') {
                status = store_scalar_result_variable(controller, store_variable,
                    controller->scalar_result_value);
                if (status != CALC_OK) {
                    set_status_error(controller, status);
                    return;
                }
            }
            ui->statement_offset = next_statement;
            ui->statement_running = next_statement != 0u;
            calculator_ui_store_replay(ui);
            return;
        }
    }
    {
        bool vector_handled = false;
        status = evaluate_vector_expression(controller, expression, &vector_handled);
        if (status != CALC_OK) {
            set_status_error(controller, status);
            return;
        }
        if (vector_handled) {
            calculator_ui_store_replay(ui);
            return;
        }
    }
    if (ui->app == CALCULATOR_UI_APP_CALCULATE &&
        start_calculus_job(controller, expression, next_statement,
                           store_variable)) {
        return;
    }
    /* Never fall through to the synchronous parser for a long numerical
       operation that the cooperative scheduler did not accept (for example,
       nested operations or verification mode).
       This keeps key handling and cancellation responsive and avoids hidden
       unbounded work in the Legacy task. */
    if (ui->app == CALCULATOR_UI_APP_CALCULATE &&
        expression_contains_calculus_template(expression)) {
        calculator_ui_set_error_id(ui, ui->verify_enabled ?
            CALCULATOR_UI_MESSAGE_VERIFICATION_UNAVAILABLE :
            CALCULATOR_UI_MESSAGE_CALCULUS_COMBINATION_UNAVAILABLE);
        return;
    }
    if (remainder_operator != NULL) {
        double a,b,q,r;
        bool valid;
        size_t length=(size_t)(remainder_operator-expression);
        memcpy(integrand,expression,length); integrand[length]='\0';
        status=evaluate_parameter(controller,integrand,&a);
        if (status == CALC_OK) status=evaluate_parameter(controller,remainder_operator+1,&b);
        if (status == CALC_OK) status=calculator_engine_divide_remainder(a,b,&q,&r,&valid);
        if (status == CALC_OK) {
            status=format_display_result(controller,q,result,sizeof(result));
            controller->scalar_result_value=q;
            controller->scalar_result_valid=true;
            controller->scalar_result_fraction=false;
            if (valid && status == CALC_OK) {
                size_t used=strlen(result);
                status=format_display_result(controller,r,lower,sizeof(lower));
                if (status == CALC_OK && (!append_advanced_text(result,sizeof(result),&used," R ") ||
                    !append_advanced_text(result,sizeof(result),&used,lower))) status=CALC_ERROR_CAPACITY;
            }
        }
    } else if (strchr(expression, '=') != NULL &&
        (ui->app == CALCULATOR_UI_APP_CALCULATE ||
         ui->app == CALCULATOR_UI_APP_EQUATION)) {
        calc_equation_solution_t solution;
        char selected_root[64];
        status = calculator_engine_solve_equation(&controller->engine,
                                                  expression,
                                                  controller->solve_initial,
                                                  &solution);
        if (status == CALC_OK) {
            status = format_ui_equation(controller,&solution,result,sizeof(result));
        }
        if (status == CALC_OK && ui->app == CALCULATOR_UI_APP_EQUATION &&
            solution.type == CALC_EQUATION_ROOTS) {
            capture_equation_roots(ui, &solution, false);
            status = render_equation_roots(controller, &solution, result, sizeof(result),
                                           selected_root, sizeof(selected_root));
        }
        if (status == CALC_OK && solution.type == CALC_EQUATION_ROOTS &&
            solution.root_count != 0u) {
            controller->solve_initial = solution.roots[0].real;
        }
    } else if (ui->app == CALCULATOR_UI_APP_COMPLEX) {
        calc_complex_t value;
        status = calculator_engine_eval_complex_cw_detailed(&controller->engine,
            expression, &value, &error_info, controller->complex_polar_output);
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
            status = format_base_result(value, controller->base,
                                            result, sizeof(result));
            if (status == CALC_OK) {
                controller->base_value = value;
                controller->base_value_valid = true;
            }
        }
    } else if (ui->app < CALCULATOR_UI_BUILTIN_APP_COUNT) {
        double value;
        status = evaluate_ui_real(controller, expression, false, 0.0,
                                  &value, &error_info);
        has_error_position = status != CALC_OK;
        if (status == CALC_OK) {
            status = format_display_result(controller, value, result, sizeof(result));
            if (status == CALC_OK) {
                controller->scalar_result_value = value;
                controller->scalar_result_valid = true;
                scalar_result_capture_engine_decimal(controller, value);
                controller->scalar_result_fraction = false;
            }
        }
    } else {
        /* Extension program execution is dispatched by the platform VM task. */
        return;
    }
evaluation_complete:
    if (status == CALC_OK) {
        if (controller->scalar_result_valid) {
            controller->engine.ans = controller->scalar_result_value;
            controller->engine.complex_ans.real = controller->scalar_result_value;
            controller->engine.complex_ans.imag = 0.0;
            if (!ui->approximate_result && !ui->engineering_symbols &&
                (ui->output == CALCULATOR_UI_OUTPUT_MATH ||
                 ui->output == CALCULATOR_UI_OUTPUT_LINEAR) &&
                (ui->number_format == 0u || ui->number_format == 21u) &&
                calculator_engine_format_standard_mode(expression, controller->engine.angle,
                    !ui->fraction_simplification_manual, result, sizeof(result)) == CALC_OK) {
                controller->scalar_result_fraction = true;
                if (ui->fraction_format != 0u &&
                    !ui->fraction_simplification_manual &&
                    strstr(result,"sqrt") == NULL && strstr(result,"pi") == NULL) {
                    (void)calculator_engine_format_special(controller->scalar_result_value, 3u, result, sizeof(result));
                }
            }
            if (!ui->approximate_result && !ui->engineering_symbols &&
                (ui->output == CALCULATOR_UI_OUTPUT_MATH ||
                 ui->output == CALCULATOR_UI_OUTPUT_LINEAR) &&
                (ui->number_format == 0u || ui->number_format == 21u) &&
                calculator_engine_is_dms_angle_sum(expression) &&
                calculator_engine_format_special(controller->scalar_result_value,
                    4u, result, sizeof(result)) == CALC_OK) {
                controller->scalar_result_fraction = true;
            }
        }
        controller->engineering_steps = 0;
        if (store_variable != '\0') {
            if (!controller->scalar_result_valid) { set_status_error(controller,CALC_ERROR_DOMAIN); return; }
            status = store_scalar_result_variable(controller, store_variable,
                                                   controller->scalar_result_value);
            if (status != CALC_OK) { set_status_error(controller, status); return; }
        }
        ui->statement_offset=next_statement;
        ui->statement_running=next_statement != 0u;
        if ((strncmp(expression, "Pol(", 4u) == 0 || strncmp(expression, "Rec(", 4u) == 0) &&
            whole_function_call(expression)) {
            /* fx-991CN CW II：坐标转换结果单行逗号分隔、10 位有效数字，
               如 "r=5, θ=53.13010235"。θ 使用共享数学符号字形。 */
            (void)snprintf(result, sizeof(result), "%s=%.10g, %s=%.10g",
                expression[0] == 'P' ? "r" : "x", controller->engine.extra_variable[0],
                expression[0] == 'P' ? "θ" : "y", controller->engine.extra_variable[1]);
            controller->scalar_result_valid = false;
            scalar_result_clear_decimal(controller);
        }
        calculator_ui_store_replay(ui);
        calculator_ui_set_result(ui, result);
        update_result_format_mask(controller);
        {
            const char *first=strchr(result,'\n');
            if (first != NULL && strchr(first+1,'\n') != NULL) {
                strcpy(ui->advanced_result,result);
                ui->advanced_result_valid=true;
                ui->result_scroll=0u;
                ui->screen=CALCULATOR_UI_SCREEN_ADVANCED_RESULT;
            }
        }
    }
    else if (has_error_position) set_status_error_at(controller, &error_info);
    else set_status_error(controller, status);
}

static void evaluate(calculator_controller_t *controller)
{
    evaluate_expression(controller, false);
}

static bool calculator_controller_variable_value(void *context, uint8_t index,
                                                 char *text, size_t capacity)
{
    static const char names[] = "ABCDEFXYZ";
    calculator_controller_t *controller = context;
    calc_decimal_t decimal;
    double value;
    if (controller == NULL || controller->ui == NULL || index >= 9u ||
        text == NULL || capacity == 0u ||
        calculator_engine_get_variable(&controller->engine, names[index],
                                       &value) != CALC_OK) return false;
    if (calculator_engine_get_variable_decimal_v1(&controller->engine, names[index],
                                               &decimal) == CALC_OK) {
        return calculator_engine_format_decimal_real(&decimal,
            controller->ui->number_format, text, capacity) == CALC_OK;
    }
    return format_display_result(controller, value, text, capacity) == CALC_OK;
}

void calculator_controller_init(calculator_controller_t *controller, calculator_ui_t *ui)
{
    if (controller == NULL) return;
    memset(controller, 0, sizeof(*controller));
    controller->ui = ui;
#if !defined(__arm__) && !defined(__thumb__)
    /* Host previews and replay tests have no board memory pool. Keep their
       calculation lifecycle identical while using ordinary host storage. */
    controller->workspace_allocate = host_workspace_allocate;
    controller->workspace_release = host_workspace_release;
#endif
    if (ui != NULL) {
        ui->statistics_model = &controller->engine.statistics;
        ui->variable_value_context = controller;
        ui->variable_value = calculator_controller_variable_value;
    }
    controller->solve_initial = 0.0;
    controller->base = 10u;
    calculator_engine_init(&controller->engine);
    if (ui != NULL) {
        controller->last_app = ui->app;
        controller->last_app_valid = true;
    }
    calculator_controller_restore_display_settings(controller);
    for (size_t index = 0u; index < CALC_ENGINE_STAT_CAPACITY; ++index)
        controller->engine.statistics.frequency[index] = 1u;
}

void calculator_controller_deinit(calculator_controller_t *controller)
{
    if (controller == NULL) return;
    release_numeric_job_context(controller);
    release_matrix_bank(controller);
    controller->solve_job_active = false;
    controller->calculus_job_active = false;
    if (controller->ui != NULL && controller->ui->variable_value_context == controller) {
        controller->ui->variable_value = NULL;
        controller->ui->variable_value_context = NULL;
        controller->ui->statistics_model = NULL;
    }
}

void calculator_controller_set_workspace_allocator(
    calculator_controller_t *controller,
    calculator_controller_workspace_allocate_fn allocate,
    calculator_controller_workspace_release_fn release,
    void *context)
{
    if (controller == NULL || controller->numeric_job_context != NULL) return;
    controller->workspace_allocate = allocate;
    controller->workspace_release = release;
    controller->workspace_context = context;
}

void calculator_controller_set_solve_initial(calculator_controller_t *controller, double value)
{
    if (controller != NULL && calculator_engine_set_variable(&controller->engine,
            'X', value) == CALC_OK) {
        controller->solve_initial = value;
    }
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
    if (controller != NULL) {
        controller->complex_polar_output = enabled;
        calculator_ui_set_complex_polar(controller->ui, enabled);
    }
}

void calculator_controller_clear_power_cycle_memories(
    calculator_controller_t *controller)
{
    if (controller == NULL) return;
    release_matrix_bank(controller);
    controller->scalar_result_value = 0.0;
    controller->scalar_result_valid = false;
    scalar_result_clear_decimal(controller);
    controller->scalar_result_fraction = false;
    memset(controller->engine.variable, 0,
           sizeof(controller->engine.variable));
    memset(controller->engine.extra_variable, 0,
           sizeof(controller->engine.extra_variable));
    controller->engine.ans = 0.0;
    clear_scalar_decimal_memories(controller);
    memset(&controller->engine.complex_ans, 0,
           sizeof(controller->engine.complex_ans));
    memset(controller->engine.matrix, 0, sizeof(controller->engine.matrix));
    memset(&controller->engine.matrix_ans, 0,
           sizeof(controller->engine.matrix_ans));
    memset(controller->engine.vector, 0, sizeof(controller->engine.vector));
    memset(&controller->engine.vector_ans, 0,
           sizeof(controller->engine.vector_ans));
    memset(controller->engine.decimal_vector, 0,
           sizeof(controller->engine.decimal_vector));
    controller->engine.decimal_vector_valid_mask = 0u;
    memset(controller->engine.decimal_vector_ans, 0,
           sizeof(controller->engine.decimal_vector_ans));
    controller->engine.decimal_vector_ans_valid = false;
}

void calculator_controller_restore_display_settings(calculator_controller_t *controller)
{
    calculator_ui_t *ui;
    const calc_display_settings_t *settings;
    if (controller == NULL || controller->ui == NULL) return;
    ui = controller->ui;
    settings = &controller->engine.display_settings;
    ui->angle = (calculator_ui_angle_t)controller->engine.angle;
    ui->number_format = settings->number_format <= 21u ? settings->number_format : 0u;
    ui->output = (settings->output & CALC_DISPLAY_OUTPUT_MODE_MASK) <=
                 CALCULATOR_UI_OUTPUT_LINEAR_DECIMAL ?
                 (calculator_ui_output_t)(settings->output & CALC_DISPLAY_OUTPUT_MODE_MASK) :
                 CALCULATOR_UI_OUTPUT_MATH;
    calculator_ui_set_complex_polar(ui,
        (settings->output & CALC_DISPLAY_OUTPUT_COMPLEX_POLAR) != 0u);
    controller->complex_polar_output = calculator_ui_complex_polar(ui);
    ui->fraction_format = (settings->flags & CALC_DISPLAY_FLAG_FRACTION_FORMAT) != 0u;
    ui->fraction_simplification_manual =
        (settings->flags & CALC_DISPLAY_FLAG_MANUAL_SIMPLIFY) != 0u;
    ui->small_multiline_font =
        (settings->flags & CALC_DISPLAY_FLAG_SMALL_MULTILINE_FONT) != 0u;
    ui->large_formula_font = (settings->output & CALC_DISPLAY_OUTPUT_LARGE_FONT) != 0u;
    ui->engineering_symbols = (settings->flags & CALC_DISPLAY_FLAG_ENGINEERING) != 0u;
    ui->digit_separator = (settings->flags & CALC_DISPLAY_FLAG_DIGIT_SEPARATOR) != 0u;
    ui->decimal_comma = (settings->flags & CALC_DISPLAY_FLAG_DECIMAL_COMMA) != 0u;
    calculator_ui_set_english(ui,
        (settings->flags & CALC_DISPLAY_FLAG_ENGLISH) != 0u);
    ui->contrast = settings->contrast <= 63u ? settings->contrast : 0x25u;
    ui->idle_frequency_mhz = settings->idle_frequency_mhz;
    ui->frequency_mhz = ui->idle_frequency_mhz;
    ui->compute_frequency_mhz = settings->compute_frequency_mhz;
    ui->quiet_frequency_mhz = settings->quiet_frequency_mhz;
}

static bool solve_identifier_byte(char value)
{
    return (value >= 'A' && value <= 'Z') ||
           (value >= 'a' && value <= 'z') || value == '_';
}

static bool solve_variable_is_present(const char *expression, char variable)
{
    size_t length;
    size_t index;
    if (expression == NULL) return false;
    length = strlen(expression);
    for (index = 0u; index < length; ++index) {
        bool previous_identifier;
        bool next_identifier;
        if (expression[index] != variable) continue;
        if (variable == 'E' && index != 0u &&
            expression[index - 1u] >= '0' && expression[index - 1u] <= '9') {
            size_t exponent = index + 1u;
            if (exponent < length &&
                (expression[exponent] == '+' || expression[exponent] == '-'))
                ++exponent;
            if (exponent < length && expression[exponent] >= '0' &&
                expression[exponent] <= '9')
                continue;
        }
        previous_identifier = index != 0u &&
            solve_identifier_byte(expression[index - 1u]);
        next_identifier = index + 1u < length &&
            solve_identifier_byte(expression[index + 1u]);
        if (!previous_identifier && !next_identifier) return true;
    }
    return false;
}

static bool build_solve_variable_list(const char *expression,
                                      char *variables, size_t capacity,
                                      uint8_t *selected)
{
    static const char candidates[] = "ABCDEFxyz";
    size_t used = 0u;
    size_t index;
    if (variables == NULL || capacity == 0u || selected == NULL) return false;
    for (index = 0u; candidates[index] != '\0'; ++index) {
        if (solve_variable_is_present(expression, candidates[index])) {
            if (used + 1u >= capacity) return false;
            variables[used++] = candidates[index];
        }
    }
    variables[used] = '\0';
    if (used == 0u) return false;
    *selected = 0u;
    for (index = 0u; index < used; ++index) {
        if (variables[index] == 'x') {
            *selected = (uint8_t)index;
            break;
        }
    }
    return true;
}

static void store_display_settings(calculator_controller_t *controller)
{
    const calculator_ui_t *ui = controller->ui;
    calc_display_settings_t *settings = &controller->engine.display_settings;
    settings->number_format = ui->number_format <= 21u ? ui->number_format : 0u;
    settings->output = ((uint8_t)ui->output & CALC_DISPLAY_OUTPUT_MODE_MASK) |
        (calculator_ui_complex_polar(ui) ? CALC_DISPLAY_OUTPUT_COMPLEX_POLAR : 0u) |
        (ui->large_formula_font ? CALC_DISPLAY_OUTPUT_LARGE_FONT : 0u);
    settings->flags =
        (ui->fraction_format ? CALC_DISPLAY_FLAG_FRACTION_FORMAT : 0u) |
        (ui->fraction_simplification_manual ? CALC_DISPLAY_FLAG_MANUAL_SIMPLIFY : 0u) |
        (ui->small_multiline_font ? CALC_DISPLAY_FLAG_SMALL_MULTILINE_FONT : 0u) |
        (ui->engineering_symbols ? CALC_DISPLAY_FLAG_ENGINEERING : 0u) |
        (ui->digit_separator ? CALC_DISPLAY_FLAG_DIGIT_SEPARATOR : 0u) |
        (ui->decimal_comma ? CALC_DISPLAY_FLAG_DECIMAL_COMMA : 0u) |
        (calculator_ui_is_english(ui) ? CALC_DISPLAY_FLAG_ENGLISH : 0u);
    settings->contrast = ui->contrast;
    settings->idle_frequency_mhz = ui->idle_frequency_mhz;
    settings->compute_frequency_mhz = ui->compute_frequency_mhz;
    settings->quiet_frequency_mhz = ui->quiet_frequency_mhz;
}

static void reset_session(calculator_controller_t *controller)
{
    uint8_t index;
    controller->solve_initial = 0.0;
    controller->base = 10u;
    controller->base_value = 0;
    controller->base_value_valid = false;
    controller->complex_polar_output = false;
    calculator_ui_set_complex_polar(controller->ui, false);
    calculator_ui_clear_verification_states(controller->ui);
    controller->scalar_result_value = 0.0;
    controller->scalar_result_valid = false;
    scalar_result_clear_decimal(controller);
    controller->scalar_result_fraction = false;
    controller->engineering_steps = 0;
    controller->functions[0][0] = '\0';
    controller->functions[1][0] = '\0';
    controller->engine.vector_ans.dimension = 0u;
    controller->engine.decimal_vector_ans_valid = false;
    if (controller->ui->app == CALCULATOR_UI_APP_TABLE) {
        clear_table_data(controller);
        clear_table_range_keep_type(controller);
    }
    for (index = 0u; index < 6u; ++index)
        (void)calculator_engine_set_variable(&controller->engine, (char)('A' + index), 0.0);
    for (index = 0u; index < 3u; ++index)
        (void)calculator_engine_set_variable(&controller->engine,
            index == 0u ? 'X' : index == 1u ? 'Y' : 'Z', 0.0);
}

static void reset_to_home(calculator_controller_t *controller, bool reset_settings)
{
    calculator_ui_t *ui = controller->ui;
    if (reset_settings) {
        ui->angle = CALCULATOR_UI_ANGLE_DEG;
        ui->output = CALCULATOR_UI_OUTPUT_MATH;
        ui->number_format = 0u;
        ui->fraction_format = false;
        ui->engineering_symbols = false;
        ui->small_multiline_font = false;
        ui->digit_separator = false;
        ui->decimal_comma = false;
        ui->verify_enabled = false;
        calculator_ui_clear_verification_states(ui);
        calculator_controller_restore_display_settings(controller);
    }
    ui->screen = CALCULATOR_UI_SCREEN_MENU;
    ui->app = CALCULATOR_UI_APP_CALCULATE;
    ui->menu_index = 0u;
    ui->menu_page = 0u;
    ui->expression[0] = '\0';
    ui->history_draft[0] = '\0';
    ui->replay_expression[0] = '\0';
    ui->history_count = 0u;
    ui->history_position = 0u;
    ui->history_draft_valid = false;
    ui->history_draft_is_latest = false;
    ui->replay_valid = false;
    ui->cursor = 0u;
    ui->undo_valid = false;
    ui->result[0] = '\0';
    ui->message[0] = '\0';
    ui->message_id = CALCULATOR_UI_MESSAGE_NONE;
    ui->result_valid = false;
    ui->error = false;
    ui->error_cursor_valid = false;
    ui->statement_running = false;
    ui->shift = false;
    ui->alpha = false;
    ui->matrix_snapshot_rows = 0u;
    ui->matrix_snapshot_columns = 0u;
    ui->storage_confirm = false;
    ui->storage_message[0] = '\0';
}

static void apply_cw_reset(calculator_controller_t *controller,
                           calculator_ui_action_t action)
{
    double variable[6];
    double extra_variable[3];
    double ans = controller->engine.ans;
    calc_complex_t complex_ans = controller->engine.complex_ans;
    calc_decimal_t decimal_ans;
    calc_decimal_t decimal_variable[6];
    calc_decimal_t decimal_extra_variable[3];
    uint16_t decimal_mask = controller->engine.decimal_valid_mask;
    bool preserve_memory = action == CALCULATOR_UI_ACTION_RESET_SETTINGS_DATA;
    uint8_t contrast = controller->ui->contrast;
    bool preserve_english = calculator_ui_is_english(controller->ui);
    size_t index;
    if (preserve_memory) {
        decimal_ans = controller->engine.decimal_ans;
        memcpy(decimal_variable, controller->engine.decimal_variable, sizeof(decimal_variable));
        memcpy(decimal_extra_variable, controller->engine.decimal_extra_variable,
               sizeof(decimal_extra_variable));
        memcpy(variable, controller->engine.variable, sizeof(variable));
        memcpy(extra_variable, controller->engine.extra_variable,
               sizeof(extra_variable));
    }
    if (action == CALCULATOR_UI_ACTION_RESET_VARIABLE_MEMORY) {
        memset(controller->engine.variable, 0,
               sizeof(controller->engine.variable));
        memset(controller->engine.extra_variable, 0,
               sizeof(controller->engine.extra_variable));
        controller->engine.ans = 0.0;
        clear_scalar_decimal_memories(controller);
        controller->engine.complex_ans.real = 0.0;
        controller->engine.complex_ans.imag = 0.0;
        controller->scalar_result_value = 0.0;
        controller->scalar_result_valid = false;
        scalar_result_clear_decimal(controller);
        controller->scalar_result_fraction = false;
        reset_to_home(controller, false);
        return;
    }
    release_matrix_bank(controller);
    calculator_engine_init(&controller->engine);
    if (preserve_english)
        controller->engine.display_settings.flags |= CALC_DISPLAY_FLAG_ENGLISH;
    for (index = 0u; index < CALC_ENGINE_STAT_CAPACITY; ++index)
        controller->engine.statistics.frequency[index] = 1u;
    memset(controller->functions, 0, sizeof(controller->functions));
    controller->solve_initial = 0.0;
    controller->base = 10u;
    controller->base_value = 0;
    controller->base_value_valid = false;
    controller->complex_polar_output = false;
    calculator_ui_set_complex_polar(controller->ui, false);
    controller->scalar_result_value = 0.0;
    controller->scalar_result_valid = false;
    scalar_result_clear_decimal(controller);
    controller->scalar_result_fraction = false;
    controller->engineering_steps = 0;
    controller->statistics_initialized = false;
    controller->table_grid_initialized = false;
    controller->table_range_valid = false;
    memset(controller->table_x_values, 0, sizeof(controller->table_x_values));
    controller->table_last_start = 0.0;
    controller->table_last_end = 0.0;
    controller->table_last_step = 0.0;
    if (preserve_memory) {
        memcpy(controller->engine.variable, variable, sizeof(variable));
        memcpy(controller->engine.extra_variable, extra_variable,
               sizeof(extra_variable));
        controller->engine.ans = ans;
        controller->engine.complex_ans = complex_ans;
        controller->engine.decimal_ans = decimal_ans;
        memcpy(controller->engine.decimal_variable, decimal_variable, sizeof(decimal_variable));
        memcpy(controller->engine.decimal_extra_variable, decimal_extra_variable,
               sizeof(decimal_extra_variable));
        controller->engine.decimal_valid_mask = decimal_mask;
    }
    controller->ui->contrast = contrast;
    memset(controller->ui->matrix_target_dimensions, 0,
           sizeof(controller->ui->matrix_target_dimensions));
    controller->ui->matrix_target = 0u;
    controller->ui->matrix_view_target = 0u;
    controller->ui->matrix_rows = 0u;
    controller->ui->matrix_columns = 0u;
    controller->ui->matrix_row = 0u;
    controller->ui->matrix_column = 0u;
    controller->ui->advanced_fields[0][0] = '\0';
    controller->ui->advanced_fields[1][0] = '\0';
    controller->ui->advanced_fields[2][0] = '\0';
    controller->ui->advanced_fields[3][0] = '\0';
    controller->ui->advanced_fields[4][0] = '\0';
    controller->ui->statistics_row = 0u;
    controller->ui->statistics_column = 0u;
    controller->ui->statistics_columns = 1u;
    controller->ui->statistics_paired = false;
    controller->ui->statistics_frequency_enabled = false;
    controller->ui->statistics_result_page = 0u;
    controller->ui->statistics_options = false;
    controller->ui->statistics_summary_result = false;
    controller->ui->statistics_calculation = false;
    controller->ui->table_count = 0u;
    controller->ui->table_row = 0u;
    controller->ui->table_type = 0u;
    controller->ui->table_range_settings_valid = false;
    controller->ui->table_saved_type = 0u;
    memset(controller->ui->table_saved_range, 0,
           sizeof(controller->ui->table_saved_range));
    controller->ui->table_tools = false;
    controller->ui->table_type_menu = false;
    controller->ui->table_cell_editing = false;
    controller->ui->table_range_editing = false;
    reset_to_home(controller, true);
}

/* STO/RCL wait for the letter chosen in the UI (ui->memory_letter).  The
   stored value is the displayed result, or the freshly evaluated expression
   when nothing has been computed yet, matching the FX-991 flow. */
static calc_status_t memory_source_value(calculator_controller_t *controller,
                                         double *value,
                                         calc_decimal_t *decimal_value,
                                         bool *decimal_valid)
{
    char expression[CALCULATOR_UI_EXPRESSION_CAPACITY];
    if (decimal_valid != NULL) *decimal_valid = false;
    if (controller->ui->screen == CALCULATOR_UI_SCREEN_MATRIX_VIEWER) {
        const calculator_ui_t *ui = controller->ui;
        const calc_matrix_t *matrix = ui->matrix_view_target ==
            CALCULATOR_UI_MATRIX_ANSWER_TARGET ? &controller->engine.matrix_ans :
            ui->matrix_view_target < CALC_ENGINE_MATRIX_SLOTS ?
            &controller->engine.matrix[ui->matrix_view_target] : NULL;
        if (matrix == NULL || matrix->rows > CALCULATOR_UI_MATRIX_MAX_SIZE ||
            matrix->columns > CALCULATOR_UI_MATRIX_MAX_SIZE ||
            ui->matrix_row >= matrix->rows ||
            ui->matrix_column >= matrix->columns) return CALC_ERROR_ARGUMENT;
        *value = matrix->value[ui->matrix_row][ui->matrix_column];
        if (decimal_value != NULL && decimal_valid != NULL) {
            calc_status_t status = matrix_component_decimal(controller,
                ui->matrix_view_target, ui->matrix_row, ui->matrix_column, decimal_value);
            if (status != CALC_OK) return status;
            *decimal_valid = true;
        }
        return CALC_OK;
    }
    if (controller->ui->screen == CALCULATOR_UI_SCREEN_VECTOR_VIEWER) {
        const calculator_ui_t *ui = controller->ui;
        const calc_vector_t *vector = ui->matrix_view_target ==
            CALC_ENGINE_VECTOR_SLOTS ? &controller->engine.vector_ans :
            ui->matrix_view_target < CALC_ENGINE_VECTOR_SLOTS ?
            &controller->engine.vector[ui->matrix_view_target] : NULL;
        if (vector == NULL || ui->matrix_column >= vector->dimension)
            return CALC_ERROR_ARGUMENT;
        *value = vector->value[ui->matrix_column];
        if (decimal_value != NULL && decimal_valid != NULL) {
            if (ui->matrix_view_target == CALC_ENGINE_VECTOR_SLOTS &&
                controller->engine.decimal_vector_ans_valid) {
                *decimal_value = controller->engine.decimal_vector_ans[
                    ui->matrix_column];
                *decimal_valid = true;
            } else if (ui->matrix_view_target < CALC_ENGINE_VECTOR_SLOTS &&
                       (controller->engine.decimal_vector_valid_mask &
                        (1u << ui->matrix_view_target)) != 0u &&
                       calculator_engine_get_vector_component_decimal_cw_v1(
                           &controller->engine, ui->matrix_view_target,
                           ui->matrix_column, decimal_value) == CALC_OK) {
                *decimal_valid = true;
            }
        }
        return CALC_OK;
    }
    if (controller->ui->result_valid && controller->scalar_result_valid) {
        *value = controller->scalar_result_value;
        if (decimal_value != NULL && decimal_valid != NULL &&
            controller->scalar_result_decimal_valid) {
            *decimal_value = controller->scalar_result_decimal;
            *decimal_valid = true;
        }
        return CALC_OK;
    }
    if (controller->ui->screen == CALCULATOR_UI_SCREEN_ADVANCED_RESULT &&
        controller->ui->app == CALCULATOR_UI_APP_RATIO &&
        controller->ui->advanced_result_valid &&
        controller->scalar_result_valid) {
        *value = controller->scalar_result_value;
        if (decimal_value != NULL && decimal_valid != NULL &&
            controller->scalar_result_decimal_valid) {
            *decimal_value = controller->scalar_result_decimal;
            *decimal_valid = true;
        }
        return CALC_OK;
    }
    /* The freshly entered expression wins, like the FX-991; the displayed
       result is only the fallback when the input line is empty. */
    if (controller->ui->expression[0] != '\0' &&
        export_complete_expression(controller->ui, expression,
                                   sizeof(expression))) {
        calc_status_t status = evaluate_ui_real(controller, expression, false,
                                                0.0, value, NULL);
        if (status == CALC_OK && decimal_value != NULL && decimal_valid != NULL &&
            controller->engine.ans == *value &&
            (controller->engine.decimal_valid_mask & 1u) != 0u) {
            *decimal_value = controller->engine.decimal_ans;
            *decimal_valid = true;
        }
        return status;
    }
    if (controller->scalar_result_valid) {
        *value = controller->scalar_result_value;
        if (decimal_value != NULL && decimal_valid != NULL &&
            controller->scalar_result_decimal_valid) {
            *decimal_value = controller->scalar_result_decimal;
            *decimal_valid = true;
        }
        return CALC_OK;
    }
    return CALC_ERROR_ARGUMENT;
}

static void restore_matrix_store_screen(calculator_controller_t *controller)
{
    calculator_ui_t *ui = controller->ui;
    if (ui->matrix_store_return_screen == CALCULATOR_UI_SCREEN_MATRIX_VIEWER) {
        const calc_matrix_t *matrix = ui->matrix_view_target ==
            CALCULATOR_UI_MATRIX_ANSWER_TARGET ? &controller->engine.matrix_ans :
            ui->matrix_view_target < CALC_ENGINE_MATRIX_SLOTS ?
            &controller->engine.matrix[ui->matrix_view_target] : NULL;
        if (matrix != NULL) {
            ui->matrix_row = ui->matrix_store_row;
            ui->matrix_column = ui->matrix_store_column;
            show_matrix(controller, matrix, ui->matrix_view_target);
        }
    } else if (ui->matrix_store_return_screen == CALCULATOR_UI_SCREEN_VECTOR_VIEWER) {
        uint8_t target = ui->matrix_view_target;
        const calc_vector_t *vector = target == CALC_ENGINE_VECTOR_SLOTS ?
            &controller->engine.vector_ans : target < CALC_ENGINE_VECTOR_SLOTS ?
            &controller->engine.vector[target] : NULL;
        if (vector != NULL && show_vector(controller, vector, target) == CALC_OK)
            ui->matrix_column = ui->matrix_store_column;
    } else if (ui->matrix_store_return_screen == CALCULATOR_UI_SCREEN_MATRIX_EDITOR &&
               ui->matrix_target < CALC_ENGINE_MATRIX_SLOTS) {
        const calc_matrix_t *matrix = &controller->engine.matrix[ui->matrix_target];
        char values[CALCULATOR_UI_MATRIX_CELL_COUNT]
                   [CALCULATOR_UI_MATRIX_CELL_CAPACITY];
        const char *pointers[CALCULATOR_UI_MATRIX_CELL_COUNT];
        uint16_t index;
        if (matrix_format_snapshot(controller, matrix, values) == CALC_OK) {
            for (index = 0u; index < (uint16_t)matrix->rows * matrix->columns; ++index)
                pointers[index] = values[index];
            ui->matrix_rows = matrix->rows;
            ui->matrix_columns = matrix->columns;
            ui->matrix_row = ui->matrix_store_row;
            ui->matrix_column = ui->matrix_store_column;
            calculator_ui_set_matrix_snapshot(ui, matrix->rows, matrix->columns,
                                              pointers);
            {
                size_t length = strlen(ui->matrix_store_cell_text);
                if (length >= sizeof(ui->matrix_cell_input))
                    length = sizeof(ui->matrix_cell_input) - 1u;
                memcpy(ui->matrix_cell_input, ui->matrix_store_cell_text, length);
                ui->matrix_cell_input[length] = '\0';
            }
            ui->matrix_cell_replace_pending = false;
            ui->screen = CALCULATOR_UI_SCREEN_MATRIX_EDITOR;
        }
    } else if (ui->matrix_store_return_screen == CALCULATOR_UI_SCREEN_VECTOR_EDITOR &&
               ui->matrix_target < CALC_ENGINE_VECTOR_SLOTS) {
        const calc_vector_t *vector = &controller->engine.vector[ui->matrix_target];
        if (show_vector(controller, vector, ui->matrix_target) == CALC_OK) {
            ui->matrix_column = ui->matrix_store_column;
            ui->screen = CALCULATOR_UI_SCREEN_VECTOR_EDITOR;
            {
                size_t length = strlen(ui->matrix_store_cell_text);
                if (length >= sizeof(ui->matrix_cell_input))
                    length = sizeof(ui->matrix_cell_input) - 1u;
                memcpy(ui->matrix_cell_input, ui->matrix_store_cell_text, length);
                ui->matrix_cell_input[length] = '\0';
            }
        }
    } else {
        ui->screen = ui->matrix_store_return_screen;
    }
}

static void handle_memory_action(calculator_controller_t *controller,
                                 calculator_ui_action_t action)
{
    calculator_ui_t *ui = controller->ui;
    char name = ui->memory_letter;
    double value;
    calc_status_t status;
    char result[CALCULATOR_UI_RESULT_CAPACITY];
    bool restore_matrix_screen = false;
    calc_decimal_t decimal_value;
    bool decimal_value_valid = false;
    const calc_decimal_t *decimal_source = NULL;
    if (name < 'A' || (name > 'F' && name != 'X' && name != 'Y' && name != 'Z' && name != 'M')) {
        calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_NO_SUCH_VARIABLE);
        return;
    }
    if (action == CALCULATOR_UI_ACTION_MEMORY_STORE) {
        if (ui->matrix_store_pending) {
            if (ui->matrix_store_return_screen ==
                CALCULATOR_UI_SCREEN_VECTOR_VIEWER) {
                uint8_t target = ui->matrix_view_target;
                const calc_vector_t *vector = target == CALC_ENGINE_VECTOR_SLOTS ?
                    &controller->engine.vector_ans :
                    target < CALC_ENGINE_VECTOR_SLOTS ?
                    &controller->engine.vector[target] : NULL;
                if (vector == NULL || ui->matrix_store_column >= vector->dimension)
                    status = CALC_ERROR_ARGUMENT;
                else {
                    value = vector->value[ui->matrix_store_column];
                    status = CALC_OK;
                    if (target == CALC_ENGINE_VECTOR_SLOTS &&
                        controller->engine.decimal_vector_ans_valid) {
                        decimal_value = controller->engine.decimal_vector_ans[
                            ui->matrix_store_column];
                        decimal_source = &decimal_value;
                    } else if (target < CALC_ENGINE_VECTOR_SLOTS &&
                        (controller->engine.decimal_vector_valid_mask &
                         (1u << target)) != 0u) {
                        status = calculator_engine_get_vector_component_decimal_cw_v1(
                            &controller->engine, target, ui->matrix_store_column,
                            &decimal_value);
                        if (status == CALC_OK) decimal_source = &decimal_value;
                    } else {
                        status = CALC_OK;
                    }
                }
            } else if (ui->matrix_store_return_screen ==
                       CALCULATOR_UI_SCREEN_MATRIX_VIEWER) {
                uint8_t target = ui->matrix_view_target;
                const calc_matrix_t *matrix = target ==
                    CALCULATOR_UI_MATRIX_ANSWER_TARGET ?
                    &controller->engine.matrix_ans :
                    target < CALC_ENGINE_MATRIX_SLOTS ?
                    &controller->engine.matrix[target] : NULL;
                if (matrix == NULL || ui->matrix_store_row >= matrix->rows ||
                    ui->matrix_store_column >= matrix->columns)
                    status = CALC_ERROR_ARGUMENT;
                else {
                    value = matrix->value[ui->matrix_store_row]
                                          [ui->matrix_store_column];
                    status = matrix_component_decimal(controller, target,
                        ui->matrix_store_row, ui->matrix_store_column, &decimal_value);
                    if (status == CALC_OK) decimal_source = &decimal_value;
                }
            } else if (ui->matrix_store_return_screen ==
                       CALCULATOR_UI_SCREEN_MATRIX_EDITOR &&
                       !ui->matrix_cell_input_dirty) {
                uint8_t target = ui->matrix_target;
                const calc_matrix_t *matrix = target < CALC_ENGINE_MATRIX_SLOTS ?
                    &controller->engine.matrix[target] : NULL;
                if (matrix == NULL || ui->matrix_store_row >= matrix->rows ||
                    ui->matrix_store_column >= matrix->columns)
                    status = CALC_ERROR_ARGUMENT;
                else {
                    value = matrix->value[ui->matrix_store_row]
                                          [ui->matrix_store_column];
                    status = CALC_OK;
                }
            } else if (ui->matrix_store_return_screen ==
                       CALCULATOR_UI_SCREEN_VECTOR_EDITOR &&
                       !ui->matrix_cell_input_dirty) {
                uint8_t target = ui->matrix_target;
                const calc_vector_t *vector = target < CALC_ENGINE_VECTOR_SLOTS ?
                    &controller->engine.vector[target] : NULL;
                if (vector == NULL || ui->matrix_store_column >= vector->dimension)
                    status = CALC_ERROR_ARGUMENT;
                else {
                    value = vector->value[ui->matrix_store_column];
                    status = calculator_engine_get_vector_component_decimal_cw_v1(
                        &controller->engine, target, ui->matrix_store_column,
                        &decimal_value);
                    if (status == CALC_OK) decimal_source = &decimal_value;
                }
            } else if (ui->matrix_store_return_screen ==
                       CALCULATOR_UI_SCREEN_VECTOR_EDITOR &&
                       ui->matrix_cell_input_dirty) {
                status = evaluate_parameter_decimal(controller,
                    ui->matrix_store_cell_text, &decimal_value);
                if (status == CALC_OK)
                    status = calculator_engine_decimal_to_f64(&decimal_value, &value);
                if (status == CALC_OK) decimal_source = &decimal_value;
            } else if (ui->matrix_store_return_screen == CALCULATOR_UI_SCREEN_MATRIX_EDITOR &&
                       ui->matrix_cell_input_dirty) {
                status = evaluate_parameter_decimal(controller,
                    ui->matrix_store_cell_text, &decimal_value);
                if (status == CALC_OK)
                    status = calculator_engine_decimal_to_f64(&decimal_value, &value);
                if (status == CALC_OK) decimal_source = &decimal_value;
            } else {
                status = evaluate_ui_real(controller,
                    ui->matrix_store_cell_text, false, 0.0, &value, NULL);
                if (status == CALC_OK && controller->engine.ans == value &&
                    (controller->engine.decimal_valid_mask & 1u) != 0u)
                    decimal_source = &controller->engine.decimal_ans;
            }
            restore_matrix_screen = true;
            ui->matrix_store_pending = false;
        } else {
            status = memory_source_value(controller, &value, &decimal_value,
                                         &decimal_value_valid);
            if (status == CALC_OK && decimal_value_valid)
                decimal_source = &decimal_value;
        }
        if (status == CALC_OK) {
            if (decimal_source != NULL) {
                status = calculator_engine_set_variable_decimal_v1(&controller->engine,
                    name, decimal_source);
            } else {
                status = calculator_engine_set_variable(&controller->engine,
                                                        name, value);
            }
        }
        if (status == CALC_OK) {
            status = format_display_result(controller, value, result, sizeof(result));
        }
        if (status == CALC_OK) {
            controller->scalar_result_value = value;
            controller->scalar_result_valid = true;
            scalar_result_clear_decimal(controller);
            controller->scalar_result_fraction = false;
            calculator_ui_set_result(ui, result);
            update_result_format_mask(controller);
        }
        else set_status_error(controller, status);
        if (restore_matrix_screen) restore_matrix_store_screen(controller);
        return;
    }
    /* RCL inserts the stored value as text at the cursor. */
    if (calculator_engine_get_variable_decimal_v1(&controller->engine, name,
            &decimal_value) == CALC_OK) {
        status = calculator_engine_decimal_to_roundtrip_text_v1(&decimal_value,
            result, sizeof(result));
    } else {
        status = calculator_engine_get_variable(&controller->engine, name, &value);
        if (status == CALC_OK)
            status = calculator_engine_format_real(value, result, sizeof(result));
    }
    if (status == CALC_OK) {
        if (!calculator_ui_insert_text(ui, result)) {
            calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_INPUT_FULL);
        }
    } else {
        set_status_error(controller, status);
    }
}

static const char calc_variable_names[] = "ABCDEFXYZ";

static void calc_show_variable(calculator_controller_t *controller, uint8_t index)
{
    calculator_ui_t *ui = controller->ui;
    double value = 0.0;
    calc_decimal_t decimal;
    char name = calc_variable_names[index];
    ui->calc_variable_index = index;
    ui->result[0] = '\0';
    if (calculator_engine_get_variable_decimal_v1(&controller->engine,
            name, &decimal) == CALC_OK)
        (void)calculator_engine_format_decimal_real(&decimal,
            ui->number_format, ui->result, sizeof(ui->result));
    else if (calculator_engine_get_variable(&controller->engine, name, &value) == CALC_OK)
        (void)format_display_result(controller, value, ui->result, sizeof(ui->result));
    ui->expression[0] = '\0';
    ui->cursor = 0u;
    ui->screen = CALCULATOR_UI_SCREEN_CALC_VALUES;
    calculator_ui_clear_message(ui);
    ui->result_valid = false;
}

static void calc_next_variable(calculator_controller_t *controller)
{
    calculator_ui_t *ui = controller->ui;
    uint8_t index;
    double value;
    for (index = 0u; index < 9u; ++index) {
        if ((ui->calc_variable_mask & (1u << index)) == 0u) continue;
        calc_show_variable(controller, index);
        return;
    }
    strcpy(ui->expression, ui->history_draft);
    ui->cursor = (uint16_t)strlen(ui->expression);
    ui->screen = CALCULATOR_UI_SCREEN_CALCULATE;
    bool calc_substitution = ui->calc_substitution;
    ui->calc_substitution = false;
    if (ui->expression[0] != '\0') evaluate_expression(controller, calc_substitution);
    else {
        (void)calculator_engine_get_variable(&controller->engine,ui->memory_letter,&value);
        controller->scalar_result_value = value;
        controller->scalar_result_valid = true;
        if (calculator_engine_get_variable_decimal_v1(&controller->engine,
                ui->memory_letter, &controller->scalar_result_decimal) == CALC_OK) {
            controller->scalar_result_decimal_valid = true;
            (void)calculator_engine_format_decimal_real(
                &controller->scalar_result_decimal, ui->number_format,
                ui->result, sizeof(ui->result));
        } else {
            scalar_result_clear_decimal(controller);
            (void)format_display_result(controller, value, ui->result,
                                        sizeof(ui->result));
        }
        ui->result_valid = true;
        update_result_format_mask(controller);
    }
}

static uint16_t calc_expression_variables(const char *position)
{
    uint16_t mask = 0u;
    while (*position != '\0') {
        if ((*position >= '0' && *position <= '9') || *position == '.') {
            char *end;
            (void)strtod(position, &end);
            position = end == position ? position + 1 : end;
        } else if ((*position >= 'a' && *position <= 'z') ||
                   (*position >= 'A' && *position <= 'Z')) {
            const char *start = position;
            char letter;
            const char *name;
            while ((*position >= 'a' && *position <= 'z') || (*position >= 'A' && *position <= 'Z') ||
                   (*position >= '0' && *position <= '9') || *position == '#') ++position;
            letter = *start;
            if (position - start > 1) {
                /* The expression parser splits leading A–F in products such
                   as Ax. Function names and Ans are single tokens. */
                if (letter < 'A' || letter > 'F' ||
                    (position - start == 3 &&
                     (memcmp(start, "Ans", 3u) == 0 || memcmp(start, "Abs", 3u) == 0)) ||
                    (position - start == 4 && memcmp(start, "Frac", 4u) == 0))
                    continue;
                position = start + 1;
            }
            if (letter == 'x') letter = 'X';
            if (letter == 'y') letter = 'Y';
            if (letter == 'z' || letter == 'M') letter = 'Z';
            name = strchr(calc_variable_names, letter);
            if (name != NULL) mask |= (uint16_t)(1u << (name - calc_variable_names));
        } else ++position;
    }
    return mask;
}

static void start_calc(calculator_controller_t *controller, bool solve)
{
    calculator_ui_t *ui = controller->ui;
    char expression[CALCULATOR_UI_EXPRESSION_CAPACITY];
    if (ui->expression[0] == '\0') return;
    if (!export_complete_expression(ui, expression, sizeof(expression))) {
        calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_INCOMPLETE_FORMULA);
        return;
    }
    const char *source = !solve && calc_assignment_target(expression) != '\0' ?
        expression + 2u : expression;
    ui->calc_variable_mask = calc_expression_variables(source);
    if (ui->calc_variable_mask == 0u) {
        if (solve) calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_NO_SOLVABLE_VARIABLE);
        else evaluate_expression(controller, true);
        return;
    }
    strcpy(ui->history_draft, ui->expression);
    ui->history_draft_valid = false;
    ui->direct_solve = solve;
    ui->calc_substitution = !solve;
    if (solve && (ui->calc_variable_mask & (1u << 6)) != 0u)
        calc_show_variable(controller, 6u); /* X is the usual solve target. */
    else calc_next_variable(controller);
}

/* SOLVE visits X, Y, Z first so its default target and the remaining
   parameters follow the order of the prompt. */
static void move_solve_variable(calculator_controller_t *controller, int direction)
{
    calculator_ui_t *ui = controller->ui;
    int position = (ui->calc_variable_index + 3u) % 9u;
    int next;
    for (next = position + direction; next >= 0 && next < 9; next += direction) {
        uint8_t index = (uint8_t)((next + 6) % 9);
        if ((ui->calc_variable_mask & (1u << index)) != 0u) {
            calc_show_variable(controller, index);
            return;
        }
    }
    calc_show_variable(controller, ui->calc_variable_index);
}

static void update_result_format_mask(calculator_controller_t *controller)
{
    calculator_ui_t *ui = controller->ui;
    uint16_t mask = 0u;
    char formatted[CALCULATOR_UI_RESULT_CAPACITY];
    double value = controller->scalar_result_value;
    bool real_result = false;
    if (ui->verify_enabled) {
        ui->result_format_mask = 0u;
        ui->result_format_mask_valid = true;
        return;
    }
    if (ui->equation_roots_valid && ui->equation_root_index <
            ui->equation_root_count) {
        calc_equation_solution_t solution;
        if (solve_equation_root_source(controller, &solution) == CALC_OK &&
            ui->equation_root_index < solution.root_count) {
            calc_complex_t root = solution.roots[ui->equation_root_index];
            value = root.real;
            if (fabs(root.imag) >= 1.0e-10)
                mask = (uint16_t)((1u << 6u) | (1u << 7u));
            else real_result = true;
        }
    } else if (ui->app == CALCULATOR_UI_APP_COMPLEX) {
        mask = (uint16_t)((1u << 6u) | (1u << 7u));
    } else if (controller->scalar_result_valid &&
               ui->app != CALCULATOR_UI_APP_BASE_N) {
        real_result = true;
    }
    if (real_result) {
        double saved_value = controller->scalar_result_value;
        int saved_steps = controller->engineering_steps;
        controller->scalar_result_value = value;
        controller->engineering_steps = 0;
        mask = (uint16_t)((1u << 0u) | (1u << 1u));
        if (calculator_engine_format_fraction(value, formatted,
                sizeof(formatted)) == CALC_OK)
            mask |= (uint16_t)(1u << 2u);
        if (calculator_engine_format_special(value, 3u, formatted,
                sizeof(formatted)) == CALC_OK)
            mask |= (uint16_t)(1u << 3u);
        if (calculator_engine_format_special(value, 4u, formatted,
                sizeof(formatted)) == CALC_OK)
            mask |= (uint16_t)(1u << 4u);
        if (calculator_engine_format_special(value, 5u, formatted,
                sizeof(formatted)) == CALC_OK)
            mask |= (uint16_t)(1u << 5u);
        if (format_engineering(controller, formatted,
                sizeof(formatted)) == CALC_OK)
            mask |= (uint16_t)(1u << 8u);
        controller->scalar_result_value = saved_value;
        controller->engineering_steps = saved_steps;
    }
    ui->result_format_mask = mask;
    ui->result_format_mask_valid = true;
}

static bool current_scalar_decimal_result(
    const calculator_controller_t *controller)
{
    const calculator_ui_t *ui = controller->ui;
    return controller->scalar_result_valid &&
        controller->scalar_result_decimal_valid &&
        !(ui->engineering_symbols &&
          (ui->number_format == 0u || ui->number_format == 21u));
}

static void format_result_selection(calculator_controller_t *controller)
{
    calculator_ui_t *ui = controller->ui;
    char result[CALCULATOR_UI_RESULT_CAPACITY];
    char expression[CALCULATOR_UI_EXPRESSION_CAPACITY];
    calc_status_t status = CALC_ERROR_DOMAIN;
    uint8_t selection = ui->format_selection;
    if (!ui->result_valid) return;
    if (ui->app == CALCULATOR_UI_APP_EQUATION &&
        ui->equation_roots_valid &&
        ui->equation_root_index < ui->equation_root_count) {
        uint8_t index = ui->equation_root_index;
        calculator_ui_screen_t return_screen = ui->catalog_return_screen;
        calc_status_t root_status;
        if (selection > 8u || !ui->result_format_mask_valid ||
            (ui->result_format_mask & (uint16_t)(1u << selection)) == 0u)
            return;
        ui->equation_root_format[index] = selection;
        root_status = refresh_equation_roots(controller,
            return_screen == CALCULATOR_UI_SCREEN_ADVANCED_RESULT);
        if (root_status != CALC_OK) {
            ui->equation_root_format[index] = 0xffu;
            (void)refresh_equation_roots(controller,
                return_screen == CALCULATOR_UI_SCREEN_ADVANCED_RESULT);
        }
        ui->screen = return_screen;
        return;
    }
    if (selection == 8u && controller->scalar_result_valid) {
        controller->engineering_steps = 0;
        status = format_engineering(controller, result, sizeof(result));
    } else if ((selection == 6u || selection == 7u) && ui->app == CALCULATOR_UI_APP_COMPLEX) {
        bool polar_result = selection == 7u;
        status = calculator_engine_format_complex(controller->engine.complex_ans,
            controller->engine.angle, polar_result, result, sizeof(result));
    } else if (controller->scalar_result_valid) {
        if (selection == 0u && ui->app == CALCULATOR_UI_APP_EQUATION &&
            ui->advanced_operation == 2u &&
            !ui->equation_solve_continue_prompt &&
            current_scalar_decimal_result(controller)) {
            status = calculator_engine_format_decimal_real(
                &controller->scalar_result_decimal, ui->number_format,
                result, sizeof(result));
        } else if (selection == 0u && export_answer_expression(ui, expression, sizeof(expression))) {
            status = calculator_engine_expand_functions(expression,controller->functions[0],controller->functions[1],expression,sizeof(expression));
            if (status != CALC_OK) return;
            if (calculator_engine_is_dms_angle_sum(expression)) {
                status = calculator_engine_format_special(
                    controller->scalar_result_value, 4u, result, sizeof(result));
            } else {
                status = calculator_engine_format_standard(expression, controller->engine.angle, result, sizeof(result));
                if (status == CALC_ERROR_DOMAIN) {
                    status = current_scalar_decimal_result(controller) ?
                        calculator_engine_format_decimal_real(
                        &controller->scalar_result_decimal, ui->number_format,
                        result, sizeof(result)) :
                        format_display_result(controller, controller->scalar_result_value,
                                              result, sizeof(result));
                }
            }
        } else if (selection == 1u) {
            status = current_scalar_decimal_result(controller) ?
                calculator_engine_format_decimal_real(
                &controller->scalar_result_decimal, ui->number_format,
                result, sizeof(result)) :
                format_display_result(controller, controller->scalar_result_value,
                                      result, sizeof(result));
        } else if (selection == 2u) {
            status = calculator_engine_format_fraction(controller->scalar_result_value, result, sizeof(result));
        } else if (selection <= 5u) {
            status = calculator_engine_format_special(controller->scalar_result_value, selection, result, sizeof(result));
        }
    }
    if (status == CALC_OK) {
        calculator_ui_set_result(ui, result);
        update_result_format_mask(controller);
        controller->scalar_result_fraction = selection != 1u;
        ui->screen = ui->catalog_return_screen;
    } else {
        /* Unsupported FORMAT leaves the answer available for another choice. */
        ui->screen = CALCULATOR_UI_SCREEN_CATALOG;
        ui->catalog_kind = 4u;
    }
}

/* Keep matrix snapshots off the normal calculation call chain. */
static __attribute__((noinline)) void handle_matrix_action(
    calculator_controller_t *controller, calculator_ui_action_t action)
{
    if (action == CALCULATOR_UI_ACTION_MATRIX_TARGET_SELECTED) {
        calc_matrix_t *matrix;
        char snapshot[CALCULATOR_UI_MATRIX_CELL_COUNT]
                    [CALCULATOR_UI_MATRIX_CELL_CAPACITY];
        const char *pointers[CALCULATOR_UI_MATRIX_CELL_COUNT];
        uint16_t index;
        if (controller->ui->matrix_target >= CALC_ENGINE_MATRIX_SLOTS) {
            calculator_ui_set_error_id(controller->ui, CALCULATOR_UI_MESSAGE_MATRIX_INDEX_INVALID);
        } else {
            matrix = &controller->engine.matrix[controller->ui->matrix_target];
            if (matrix->rows > CALCULATOR_UI_MATRIX_MAX_SIZE ||
                matrix->columns > CALCULATOR_UI_MATRIX_MAX_SIZE) {
                calculator_ui_set_error_id(controller->ui, CALCULATOR_UI_MESSAGE_MATRIX_SIZE_INVALID);
                return;
            }
            if (matrix->rows != 0u && matrix->columns != 0u) {
                controller->ui->matrix_rows = matrix->rows;
                controller->ui->matrix_columns = matrix->columns;
                if (matrix_format_snapshot(controller, matrix, snapshot) == CALC_OK) {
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
        if (controller->ui->matrix_rows < 1u ||
            controller->ui->matrix_rows > CALCULATOR_UI_MATRIX_MAX_SIZE ||
            controller->ui->matrix_columns < 1u ||
            controller->ui->matrix_columns > CALCULATOR_UI_MATRIX_MAX_SIZE) {
            calculator_ui_set_error_id(controller->ui, CALCULATOR_UI_MESSAGE_MATRIX_SIZE_INVALID);
            return;
        }
        if (controller->ui->matrix_target >= CALC_ENGINE_MATRIX_SLOTS) {
            calculator_ui_set_error_id(controller->ui, CALCULATOR_UI_MESSAGE_MATRIX_INDEX_INVALID);
        } else {
            matrix = &controller->engine.matrix[controller->ui->matrix_target];
            bool reset_decimal = controller->ui->matrix_new_mode ||
                matrix->rows != controller->ui->matrix_rows ||
                matrix->columns != controller->ui->matrix_columns;
            if (!controller->ui->matrix_new_mode &&
                matrix->rows == controller->ui->matrix_rows &&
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
                calculator_ui_set_error_id(controller->ui, CALCULATOR_UI_MESSAGE_MATRIX_SIZE_INVALID);
            } else {
                if (reset_decimal)
                    (void)calculator_matrix_bank_clear_v1(matrix_bank_data(controller),
                        matrix_bank_size(controller), controller->ui->matrix_target);
                controller->ui->matrix_target_dimensions[controller->ui->matrix_target] =
                    (uint8_t)((matrix->rows << 4) | matrix->columns);
                controller->ui->matrix_new_mode = false;
                char snapshot[CALCULATOR_UI_MATRIX_CELL_COUNT]
                            [CALCULATOR_UI_MATRIX_CELL_CAPACITY];
                const char *pointers[CALCULATOR_UI_MATRIX_CELL_COUNT];
                uint16_t index;
                (void)matrix_format_snapshot(controller, matrix, snapshot);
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
        calc_decimal_t value;
        char expression[CALCULATOR_UI_MATRIX_CELL_CAPACITY];
        if (controller->ui->matrix_target >= CALC_ENGINE_MATRIX_SLOTS) {
            calculator_ui_set_error_id(controller->ui, CALCULATOR_UI_MESSAGE_MATRIX_INDEX_INVALID);
        } else {
            matrix = &controller->engine.matrix[controller->ui->matrix_target];
            if (matrix->rows > CALCULATOR_UI_MATRIX_MAX_SIZE ||
                matrix->columns > CALCULATOR_UI_MATRIX_MAX_SIZE ||
                controller->ui->matrix_row >= matrix->rows ||
                controller->ui->matrix_column >= matrix->columns) {
                calculator_ui_set_error_id(controller->ui, CALCULATOR_UI_MESSAGE_MATRIX_ELEMENT_INVALID);
                return;
            }
            if (!controller->ui->matrix_cell_input_dirty ||
                (calculator_formula_export_expression(controller->ui->matrix_cell_input,
                                                      expression, sizeof(expression)) &&
                 evaluate_parameter_decimal(controller, expression, &value) == CALC_OK)) {
                if (controller->ui->matrix_cell_input_dirty) {
                    char formatted[CALCULATOR_UI_MATRIX_CELL_CAPACITY];
                    double binary;
                    calc_status_t status = calculator_engine_decimal_to_f64(&value, &binary);
                    if (status == CALC_OK)
                        status = format_display_decimal_result(controller, &value, binary,
                                                               formatted, sizeof(formatted));
                    if (status == CALC_OK) status = ensure_matrix_bank(controller);
                    if (status == CALC_OK)
                        status = calculator_matrix_bank_set_component_v1(
                            matrix_bank_data(controller), matrix_bank_size(controller),
                            &controller->engine, controller->ui->matrix_target,
                            controller->ui->matrix_row, controller->ui->matrix_column, &value);
                    if (status != CALC_OK) {
                        set_status_error(controller, status);
                        return;
                    }
                    (void)snprintf(controller->ui->matrix_cell_input,
                                   sizeof(controller->ui->matrix_cell_input), "%s", formatted);
                }
                calculator_ui_matrix_cell_committed(controller->ui);
            } else {
                calculator_ui_set_error_id(controller->ui, CALCULATOR_UI_MESSAGE_MATRIX_ELEMENT_INVALID);
            }
        }
    } else if (action == CALCULATOR_UI_ACTION_MATRIX_DELETE) {
        uint8_t target = controller->ui->matrix_target;
        if (target >= CALC_ENGINE_MATRIX_SLOTS) {
            calculator_ui_set_error_id(controller->ui, CALCULATOR_UI_MESSAGE_MATRIX_INDEX_INVALID);
        } else {
            memset(&controller->engine.matrix[target], 0,
                   sizeof(controller->engine.matrix[target]));
            (void)calculator_matrix_bank_clear_v1(matrix_bank_data(controller),
                matrix_bank_size(controller), target);
            controller->ui->matrix_target_dimensions[target] = 0u;
            controller->ui->matrix_new_mode = false;
            controller->ui->matrix_copy_mode = false;
        }
    } else if (action == CALCULATOR_UI_ACTION_MATRIX_COPY_TO_TARGET) {
        uint8_t target = controller->ui->matrix_target;
        uint8_t source_target = controller->ui->matrix_copy_source;
        const calc_matrix_t *source;
        char snapshot[CALCULATOR_UI_MATRIX_CELL_COUNT][CALCULATOR_UI_MATRIX_CELL_CAPACITY];
        const char *pointers[CALCULATOR_UI_MATRIX_CELL_COUNT];
        calc_status_t status;
        uint16_t index;
        if (target >= CALC_ENGINE_MATRIX_SLOTS ||
            source_target > CALC_ENGINE_MATRIX_SLOTS) {
            calculator_ui_set_error_id(controller->ui, CALCULATOR_UI_MESSAGE_MATRIX_INDEX_INVALID);
            return;
        }
        source = source_target == CALC_ENGINE_MATRIX_SLOTS ?
            &controller->engine.matrix_ans : &controller->engine.matrix[source_target];
        if (source->rows == 0u || source->columns == 0u) {
            calculator_ui_set_error_id(controller->ui, CALCULATOR_UI_MESSAGE_COPY_SOURCE_UNDEFINED);
            return;
        }
        status = matrix_format_snapshot(controller, source, snapshot);
        if (status == CALC_OK) status = ensure_matrix_bank(controller);
        if (status == CALC_OK)
            status = calculator_matrix_bank_copy_v1(matrix_bank_data(controller),
                matrix_bank_size(controller), &controller->engine, source_target, target);
        if (status != CALC_OK) {
            set_status_error(controller, status);
            return;
        }
        controller->ui->matrix_target_dimensions[target] =
            (uint8_t)((source->rows << 4) | source->columns);
        controller->ui->matrix_rows = source->rows;
        controller->ui->matrix_columns = source->columns;
        controller->ui->matrix_row = 0u;
        controller->ui->matrix_column = 0u;
        controller->ui->matrix_view_target = target;
        controller->ui->matrix_copy_mode = false;
        controller->ui->matrix_new_mode = false;
        for (index = 0u; index < (uint16_t)source->rows * source->columns; ++index)
            pointers[index] = snapshot[index];
        calculator_ui_set_matrix_snapshot(controller->ui, source->rows, source->columns, pointers);
        controller->ui->screen = CALCULATOR_UI_SCREEN_MATRIX_EDITOR;
    }
}

static __attribute__((noinline)) void handle_vector_action(
    calculator_controller_t *controller, calculator_ui_action_t action)
{
    calculator_ui_t *ui = controller->ui;
    calc_vector_t *vector;
    char values[4][CALCULATOR_UI_MATRIX_CELL_CAPACITY];
    const char *pointers[4];
    uint8_t index;
    if (ui->matrix_target >= CALC_ENGINE_VECTOR_SLOTS) {
        calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_VECTOR_INDEX_INVALID);
        return;
    }
    vector = &controller->engine.vector[ui->matrix_target];
    if (action == CALCULATOR_UI_ACTION_VECTOR_TARGET_SELECTED) {
        uint8_t dimension = vector->dimension;
        if (dimension < 2u || dimension > 3u) dimension = 2u;
        ui->matrix_rows = dimension;
        ui->matrix_columns = dimension;
        ui->matrix_dimension_field = 0u;
        ui->vector_dimensions[ui->matrix_target] = vector->dimension;
        if (vector->dimension >= 2u && vector->dimension <= 3u) {
            for (index = 0u; index < vector->dimension; ++index) {
                if (format_vector_component(controller, ui->matrix_target,
                        vector, index, values[index], sizeof(values[index])) != CALC_OK) {
                    calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_VECTOR_ELEMENT_OVERFLOW);
                    return;
                }
                pointers[index] = values[index];
            }
            calculator_ui_set_matrix_snapshot(ui, 1u, vector->dimension, pointers);
        } else {
            ui->matrix_snapshot_rows = 0u;
            ui->matrix_snapshot_columns = 0u;
        }
        ui->screen = CALCULATOR_UI_SCREEN_VECTOR_DIMENSIONS;
    } else if (action == CALCULATOR_UI_ACTION_VECTOR_DIMENSIONS_COMMIT) {
        double zero_values[3] = {0.0, 0.0, 0.0};
        calc_decimal_t zero_decimals[3] = {0};
        uint8_t dimension = ui->matrix_rows;
        bool reset_vector = ui->vector_new_mode || vector->dimension != dimension;
        if (dimension < 2u || dimension > 3u) {
            calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_VECTOR_DIMENSION_INVALID);
            return;
        }
        if (reset_vector &&
            calculator_vector_set(vector, dimension, zero_values) != CALC_OK) {
            calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_VECTOR_DIMENSION_INVALID);
            return;
        }
        if (reset_vector) {
            calc_status_t status = calculator_engine_sync_vector_decimal_cw_v1(
                &controller->engine, ui->matrix_target, dimension, zero_decimals);
            if (status != CALC_OK) {
                calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_VECTOR_DIMENSION_INVALID);
                return;
            }
        }
        ui->vector_new_mode = false;
        ui->vector_dimensions[ui->matrix_target] = dimension;
        ui->matrix_rows = 1u;
        ui->matrix_columns = dimension;
        ui->matrix_row = 0u;
        ui->matrix_column = 0u;
        ui->matrix_view_row_start = 0u;
        ui->matrix_view_column_start = 0u;
        for (index = 0u; index < dimension; ++index) {
            if (format_vector_component(controller, ui->matrix_target,
                    vector, index, values[index], sizeof(values[index])) != CALC_OK) {
                calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_VECTOR_ELEMENT_OVERFLOW);
                return;
            }
            pointers[index] = values[index];
        }
        ui->screen = CALCULATOR_UI_SCREEN_VECTOR_EDITOR;
        ui->matrix_column = 0u;
        calculator_ui_set_matrix_snapshot(ui, 1u, dimension, pointers);
    } else if (action == CALCULATOR_UI_ACTION_VECTOR_CELL_COMMIT) {
        char expression[CALCULATOR_UI_MATRIX_CELL_CAPACITY];
        calc_decimal_t decimal_value;
        if (ui->matrix_column >= vector->dimension ||
            (ui->matrix_cell_input_dirty &&
             (!calculator_formula_export_expression(ui->matrix_cell_input,
                                                     expression, sizeof(expression)) ||
              evaluate_parameter_decimal(controller, expression,
                                          &decimal_value) != CALC_OK))) {
            calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_VECTOR_ELEMENT_INVALID);
            return;
        }
        if (ui->matrix_cell_input_dirty) {
            calc_status_t status = calculator_engine_set_vector_component_decimal_cw_v1(
                &controller->engine, ui->matrix_target, ui->matrix_column,
                &decimal_value);
            if (status != CALC_OK) {
                calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_VECTOR_ELEMENT_INVALID);
                return;
            }
        }
        if (ui->matrix_cell_commit_pending) {
            calculator_ui_matrix_cell_move_committed(
                ui, ui->matrix_pending_row_delta, ui->matrix_pending_column_delta);
        } else if ((uint16_t)ui->matrix_column + 1u < vector->dimension) {
            ++ui->matrix_column;
        }
        for (index = 0u; index < vector->dimension; ++index) {
            if (format_vector_component(controller, ui->matrix_target,
                    vector, index, values[index], sizeof(values[index])) != CALC_OK) {
                calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_VECTOR_ELEMENT_OVERFLOW);
                return;
            }
            pointers[index] = values[index];
        }
        calculator_ui_set_matrix_snapshot(ui, 1u, vector->dimension, pointers);
        if (ui->screen == CALCULATOR_UI_SCREEN_VECTOR_EDITOR) {
            (void)snprintf(ui->matrix_cell_input, sizeof(ui->matrix_cell_input), "%s",
                           values[ui->matrix_column]);
            ui->matrix_cell_input_dirty = false;
            ui->matrix_cell_replace_pending = true;
        }
    } else if (action == CALCULATOR_UI_ACTION_VECTOR_DELETE) {
        if (calculator_engine_clear_vector_decimal_cw_v1(
                &controller->engine, ui->matrix_target) != CALC_OK) {
            calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_VECTOR_INDEX_INVALID);
            return;
        }
        ui->vector_dimensions[ui->matrix_target] = 0u;
        ui->vector_new_mode = false;
        ui->vector_copy_mode = false;
    } else if (action == CALCULATOR_UI_ACTION_VECTOR_COPY_TO_TARGET) {
        calc_vector_t source;
        if (ui->vector_copy_source == CALC_ENGINE_VECTOR_SLOTS) {
            source = controller->engine.vector_ans;
        } else if (ui->vector_copy_source < CALC_ENGINE_VECTOR_SLOTS) {
            source = controller->engine.vector[ui->vector_copy_source];
        } else {
            calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_COPY_SOURCE_INVALID);
            return;
        }
        if (source.dimension < 2u || source.dimension > 3u) {
            calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_COPY_SOURCE_UNDEFINED);
            return;
        }
        if (calculator_engine_copy_vector_decimal_cw_v1(
                &controller->engine, ui->matrix_target,
                ui->vector_copy_source) != CALC_OK) {
            calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_COPY_SOURCE_INVALID);
            return;
        }
        ui->vector_dimensions[ui->matrix_target] = source.dimension;
        ui->matrix_rows = 1u;
        ui->matrix_columns = source.dimension;
        ui->matrix_row = 0u;
        ui->matrix_column = 0u;
        ui->matrix_view_target = ui->matrix_target;
        ui->vector_copy_mode = false;
        ui->vector_new_mode = false;
        for (index = 0u; index < source.dimension; ++index) {
            if (format_vector_component(controller, ui->matrix_target,
                    vector, index, values[index], sizeof(values[index])) != CALC_OK) {
                calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_VECTOR_ELEMENT_OVERFLOW);
                return;
            }
            pointers[index] = values[index];
        }
        calculator_ui_set_matrix_snapshot(ui, 1u, source.dimension, pointers);
        ui->screen = CALCULATOR_UI_SCREEN_VECTOR_EDITOR;
    }
}

static calc_status_t format_solve_decimal_result(
    const calculator_controller_t *controller, const calc_decimal_t *decimal,
    double value, char *text, size_t capacity)
{
    if (decimal != NULL && !(controller->ui->engineering_symbols &&
        (controller->ui->number_format == 0u ||
         controller->ui->number_format == 21u))) {
        return calculator_engine_format_decimal_real(decimal,
            controller->ui->number_format, text, capacity);
    }
    return format_display_result(controller, value, text, capacity);
}

static void start_equation_solve_job(calculator_controller_t *controller)
{
    calculator_ui_t *ui = controller->ui;
    char expression[CALCULATOR_UI_EXPRESSION_CAPACITY];
    double initial;
    calc_decimal_t initial_decimal;
    calc_status_t status;
    ui->equation_solve_continue_prompt = false;
    if (!export_complete_expression(ui, expression, sizeof(expression))) {
        calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_INCOMPLETE_FORMULA);
        return;
    }
    status = calculator_engine_expand_functions(expression,
        controller->functions[0], controller->functions[1],
        controller->numeric_job_expression,
        sizeof(controller->numeric_job_expression));
    if (status == CALC_OK && ui->advanced_fields[0][0] != '\0')
        status = evaluate_parameter_decimal(controller,
            ui->advanced_fields[0], &initial_decimal);
    else if (status == CALC_OK)
        status = CALC_ERROR_ARGUMENT;
    if (status == CALC_OK)
        status = calculator_engine_decimal_to_f64(&initial_decimal,
                                                   &initial);
    if (status == CALC_OK && !acquire_numeric_job_context(controller,
            calculator_engine_numeric_job_size(),
            calculator_engine_numeric_job_alignment())) {
        status = CALC_ERROR_CAPACITY;
    }
    if (status == CALC_OK) {
        status = calculator_engine_solve_job_init_cw_decimal_v1(
            controller->numeric_job_context,
            controller->numeric_job_context_size,
            CALC_SOLVE_DECIMAL_JOB_ABI_VERSION, &controller->engine,
            controller->numeric_job_expression,
            ui->equation_solve_variable, &initial_decimal);
    }
    if (status == CALC_OK) {
        controller->solve_initial = initial;
        controller->solve_job_active = true;
        ui->equation_solve_running = true;
        ui->screen = CALCULATOR_UI_SCREEN_ADVANCED_RESULT;
        ui->equation_solve_continue_prompt = false;
        controller->scalar_result_valid = false;
        scalar_result_clear_decimal(controller);
        (void)advanced_result(controller, "正在求解...");
    } else {
        release_numeric_job_context(controller);
        controller->numeric_job_expression[0] = '\0';
        advanced_error_status(controller, status);
    }
}

static void finish_equation_solve(calculator_controller_t *controller,
                                  calc_status_t status, double root,
                                  double residual,
                                  const calc_decimal_t *root_decimal,
                                  const calc_decimal_t *residual_decimal)
{
    calculator_ui_t *ui = controller->ui;
    char root_text[48];
    char residual_text[48];
    char result[CALCULATOR_UI_RESULT_CAPACITY];
    ui->equation_solve_running = false;
    if (status == CALC_ERROR_NOT_CONVERGED && isfinite(root)) {
        int written;
        controller->solve_initial = root;
        if (root_decimal != NULL) {
            status = format_solve_decimal_result(controller, root_decimal,
                root, root_text, sizeof(root_text));
            if (status == CALC_OK)
                status = calculator_engine_decimal_to_roundtrip_text_v1(
                    root_decimal, ui->advanced_fields[0],
                    sizeof(ui->advanced_fields[0]));
        } else {
            status = format_display_result(controller, root, root_text,
                sizeof(root_text));
            if (status == CALC_OK)
                (void)snprintf(ui->advanced_fields[0],
                    sizeof(ui->advanced_fields[0]), "%s", root_text);
        }
        if (status == CALC_OK) {
            written = snprintf(result, sizeof(result),
                "无法收敛\n当前近似值 %s", root_text);
            if (written >= 0 && (size_t)written < sizeof(result) &&
                advanced_result(controller, result)) {
                ui->equation_solve_continue_prompt = true;
                ui->format_selection = 0u;
                ui->screen = CALCULATOR_UI_SCREEN_ADVANCED_RESULT;
                ui->error = false;
                ui->result_valid = false;
                return;
            }
        }
    }
    if (status == CALC_OK)
        status = format_solve_decimal_result(controller, root_decimal, root,
            root_text, sizeof(root_text));
    if (status == CALC_OK)
        status = format_solve_decimal_result(controller, residual_decimal,
            residual, residual_text, sizeof(residual_text));
    if (status == CALC_OK) {
        int written = snprintf(result, sizeof(result), "%c = %s\nL-R = %s",
            ui->equation_solve_variable, root_text, residual_text);
        if (written < 0 || (size_t)written >= sizeof(result))
            status = CALC_ERROR_CAPACITY;
    }
    if (status == CALC_OK) {
        controller->scalar_result_value = root;
        controller->scalar_result_valid = true;
        if (root_decimal != NULL) {
            controller->scalar_result_decimal = *root_decimal;
            controller->scalar_result_decimal_valid = true;
        } else {
            scalar_result_clear_decimal(controller);
        }
        if (!advanced_result(controller, result)) {
            status = CALC_ERROR_CAPACITY;
        } else {
            calculator_ui_set_result(ui, root_text);
            ui->result_format_mask = 0u;
            ui->result_format_mask_valid = true;
            ui->screen = CALCULATOR_UI_SCREEN_ADVANCED_RESULT;
        }
    }
    if (status != CALC_OK)
        advanced_error_status(controller, status);
}

static void restore_calculus_ans(calculator_controller_t *controller)
{
    controller->engine.ans = controller->calculus_saved_ans;
    controller->engine.complex_ans = controller->calculus_saved_complex_ans;
    controller->engine.decimal_ans = controller->calculus_saved_decimal_ans;
    controller->engine.decimal_valid_mask =
        controller->calculus_saved_decimal_valid_mask;
}

static bool acquire_numeric_job_context(calculator_controller_t *controller,
                                        size_t size, size_t alignment)
{
    void *memory;
    if (controller == NULL || controller->workspace_allocate == NULL ||
        controller->workspace_release == NULL || size == 0u ||
        alignment == 0u || (alignment & (alignment - 1u)) != 0u ||
        controller->numeric_job_context != NULL ||
        controller->numeric_job_context_size != 0u) return false;
    memory = controller->workspace_allocate(controller->workspace_context,
                                             size, alignment);
    if (memory == NULL || (uintptr_t)memory % alignment != 0u) {
        if (memory != NULL)
            controller->workspace_release(controller->workspace_context,
                                           memory, size);
        return false;
    }
    controller->numeric_job_context = memory;
    controller->numeric_job_context_size = size;
    return true;
}

static void release_numeric_job_context(calculator_controller_t *controller)
{
    if (controller != NULL && controller->numeric_job_context != NULL) {
        controller->workspace_release(controller->workspace_context,
            controller->numeric_job_context, controller->numeric_job_context_size);
        controller->numeric_job_context = NULL;
        controller->numeric_job_context_size = 0u;
    }
}

static calc_decimal_t *calculus_result_node_storage(
    calculator_controller_t *controller)
{
    size_t offset;
    size_t required;
    if (controller == NULL || controller->numeric_job_context == NULL)
        return NULL;
    offset = calculator_engine_numeric_job_result_storage_offset();
    required = offset + CALC_NUMERIC_JOB_RESULT_NODE_CAPACITY *
        sizeof(calc_decimal_t);
    if (controller->numeric_job_context_size < required) return NULL;
    return (calc_decimal_t *)((uint8_t *)controller->numeric_job_context + offset);
}

static calc_status_t finish_calculus_expression(
    calculator_controller_t *controller, calc_error_info_t *error_info)
{
    calculator_ui_t *ui = controller->ui;
    char result[CALCULATOR_UI_RESULT_CAPACITY];
    size_t expression_length = strlen(controller->numeric_job_expression);
    uint16_t node_starts[CALCULATOR_CONTROLLER_MAX_CALCULUS_OPERATIONS];
    uint16_t node_ends[CALCULATOR_CONTROLLER_MAX_CALCULUS_OPERATIONS];
    calc_decimal_t *node_values = calculus_result_node_storage(controller);
    uint8_t node_count = controller->calculus_operation_count;
    double value;
    calc_status_t status;

    if (node_count == 0u || node_values == NULL ||
        node_count > CALCULATOR_CONTROLLER_MAX_CALCULUS_OPERATIONS)
        return CALC_ERROR_ARGUMENT;
    for (uint8_t index = 0u; index < node_count; ++index) {
        node_starts[index] = controller->calculus_operation_start[index];
        node_ends[index] = controller->calculus_operation_end[index];
        if (node_starts[index] >= node_ends[index] ||
            node_ends[index] > expression_length ||
            (index != 0u && node_starts[index] < node_ends[index - 1u]))
            return CALC_ERROR_ARGUMENT;
    }

    restore_calculus_ans(controller);
    status = calculator_engine_eval_real_cw_decimal_result_nodes(
        CALC_RESULT_NODE_ABI_VERSION, &controller->engine,
        controller->numeric_job_expression, node_starts, node_ends,
        node_values, node_count, &value, error_info);
    if (status != CALC_OK) return status;
    status = format_display_result(controller, value, result, sizeof(result));
    if (status != CALC_OK) return status;
    controller->scalar_result_value = value;
    controller->scalar_result_valid = true;
    scalar_result_capture_engine_decimal(controller, value);
    controller->scalar_result_fraction = false;
    controller->engineering_steps = 0;
    calculator_ui_store_replay(ui);
    calculator_ui_set_result(ui, result);
    ui->screen = CALCULATOR_UI_SCREEN_CALCULATE;
    ui->advanced_result_valid = false;
    update_result_format_mask(controller);
    return CALC_OK;
}

bool calculator_controller_poll(calculator_controller_t *controller)
{
    uint8_t state = CALC_NUMERIC_JOB_IDLE;
    uint16_t iterations = 0u;
    calc_status_t status = CALC_ERROR_ARGUMENT;
    double root = 0.0;
    double residual = 0.0;
    calc_decimal_t solve_root_decimal;
    calc_decimal_t solve_residual_decimal;
    const calc_decimal_t *solve_root_decimal_ptr = NULL;
    const calc_decimal_t *solve_residual_decimal_ptr = NULL;
    if (controller == NULL || controller->ui == NULL) return false;
    if (controller->calculus_job_active) {
        double calculus_value = 0.0;
        uint16_t panels = 0u;
        uint64_t terms = 0u;
        uint8_t refinements = 0u;
        if (controller->calculus_job_kind == 1u) {
            status = calculator_engine_integrate_job_step_cw_decimal_v1(
                controller->numeric_job_context, 1u, &state);
            if (state == CALC_NUMERIC_JOB_RUNNING) return false;
            if (calculator_engine_integrate_job_result_cw_decimal_v1(
                    controller->numeric_job_context, &state, &panels,
                    &status, &calculus_value) != CALC_OK)
                status = CALC_ERROR_ARGUMENT;
        } else if (controller->calculus_job_kind == 2u) {
            status = calculator_engine_derivative_job_step_decimal_v1(
                controller->numeric_job_context, 1u, &state);
            if (state == CALC_NUMERIC_JOB_RUNNING) return false;
            if (calculator_engine_derivative_job_result_decimal_v1(
                    controller->numeric_job_context, &state, &refinements,
                    &status, &calculus_value) != CALC_OK)
                status = CALC_ERROR_ARGUMENT;
        } else {
            status = calculator_engine_sum_product_job_step(
                controller->numeric_job_context, 1u, &state);
            if (state == CALC_NUMERIC_JOB_RUNNING) return false;
            if (calculator_engine_sum_product_job_result(
                    controller->numeric_job_context, &state, &terms,
                    &status, &calculus_value) != CALC_OK)
                status = CALC_ERROR_ARGUMENT;
        }
        if (status == CALC_OK) {
            calc_decimal_t *node_values = calculus_result_node_storage(controller);
            if (node_values == NULL) {
                status = CALC_ERROR_CAPACITY;
            } else if (controller->calculus_job_kind == 1u) {
                status = calculator_engine_integrate_job_decimal_result_cw_v1(
                    controller->numeric_job_context,
                    &node_values[controller->calculus_operation_index]);
            } else if (controller->calculus_job_kind == 3u ||
                       controller->calculus_job_kind == 4u) {
                status = calculator_engine_sum_product_job_decimal_result(
                    controller->numeric_job_context,
                    &node_values[controller->calculus_operation_index]);
            } else if (controller->calculus_job_kind == 2u) {
                status = calculator_engine_derivative_job_decimal_result_v1(
                    controller->numeric_job_context,
                    &node_values[controller->calculus_operation_index]);
            } else {
                status = calculator_engine_decimal_from_f64(calculus_value,
                    &node_values[controller->calculus_operation_index]);
            }
        }
        if (status == CALC_OK) {
            restore_calculus_ans(controller);
            if ((uint8_t)(controller->calculus_operation_index + 1u) <
                controller->calculus_operation_count) {
                ++controller->calculus_operation_index;
                if (start_calculus_job_operation(controller)) return true;
                controller->calculus_job_active = false;
                controller->calculus_body[0] = '\0';
                controller->ui->calculus_job_running = false;
                release_numeric_job_context(controller);
                restore_calculus_ans(controller);
                controller->numeric_job_expression[0] = '\0';
                controller->calculus_operation_count = 0u;
                controller->calculus_operation_index = 0u;
                controller->calculus_store_variable = '\0';
                return true;
            }
        }
        (void)panels;
        (void)terms;
        (void)refinements;
        controller->calculus_job_active = false;
        controller->calculus_body[0] = '\0';
        controller->ui->calculus_job_running = false;
        if (status == CALC_OK) {
            calc_error_info_t error_info = {CALC_OK, 0u};
            status = finish_calculus_expression(controller, &error_info);
            release_numeric_job_context(controller);
            if (status == CALC_OK && controller->calculus_store_variable != '\0')
                status = calculator_engine_set_variable(&controller->engine,
                    controller->calculus_store_variable,
                    controller->scalar_result_value);
            if (status == CALC_OK) {
                controller->ui->statement_offset =
                    (uint8_t)controller->calculus_statement_next_offset;
                controller->ui->statement_running =
                    controller->calculus_statement_next_offset != 0u;
            }
            if (status != CALC_OK) {
                restore_calculus_ans(controller);
                if (error_info.status != CALC_OK) {
                    size_t source_length = strlen(controller->ui->expression);
                    error_info.position +=
                        controller->calculus_statement_source_offset;
                    if (error_info.position > source_length)
                        error_info.position = source_length;
                    set_status_error_at(controller, &error_info);
                } else set_status_error(controller, status);
            }
        } else {
            release_numeric_job_context(controller);
            restore_calculus_ans(controller);
            if (status != CALC_ERROR_CANCELLED)
                set_status_error(controller, status);
        }
        controller->numeric_job_expression[0] = '\0';
        controller->calculus_operation_count = 0u;
        controller->calculus_operation_index = 0u;
        controller->calculus_store_variable = '\0';
        return true;
    }
    if (!controller->solve_job_active) return false;
    status = calculator_engine_solve_job_step(controller->numeric_job_context,
        1u, &state);
    if (state == CALC_NUMERIC_JOB_RUNNING) return false;
    if (calculator_engine_solve_job_result(controller->numeric_job_context,
        &state, &iterations, &status, &root, &residual) != CALC_OK) {
        status = CALC_ERROR_ARGUMENT;
    }
    if (status == CALC_OK && state == CALC_NUMERIC_JOB_COMPLETE) {
        status = calculator_engine_solve_job_decimal_result(
            controller->numeric_job_context, &solve_root_decimal,
            &solve_residual_decimal);
        if (status == CALC_OK) {
            solve_root_decimal_ptr = &solve_root_decimal;
            solve_residual_decimal_ptr = &solve_residual_decimal;
        }
    } else if (status == CALC_ERROR_NOT_CONVERGED) {
        if (calculator_engine_solve_job_decimal_snapshot(
                controller->numeric_job_context, &solve_root_decimal,
                &solve_residual_decimal) == CALC_OK) {
            solve_root_decimal_ptr = &solve_root_decimal;
            solve_residual_decimal_ptr = &solve_residual_decimal;
        }
    }
    (void)iterations;
    controller->solve_job_active = false;
    release_numeric_job_context(controller);
    controller->numeric_job_expression[0] = '\0';
    controller->ui->equation_solve_running = false;
    if (status != CALC_ERROR_CANCELLED)
        finish_equation_solve(controller, status, root, residual,
            solve_root_decimal_ptr, solve_residual_decimal_ptr);
    return true;
}

calculator_ui_action_t calculator_controller_process(calculator_controller_t *controller)
{
    calculator_ui_action_t action;
    uint8_t previous_output;
    if (controller == NULL || controller->ui == NULL) return CALCULATOR_UI_ACTION_NONE;
    previous_output = controller->engine.display_settings.output &
                      CALC_DISPLAY_OUTPUT_MODE_MASK;
    controller->engine.angle = (calc_angle_t)controller->ui->angle;
    controller->complex_polar_output =
        calculator_ui_complex_polar(controller->ui);
    store_display_settings(controller);
    action = calculator_ui_take_action(controller->ui);
    if ((controller->solve_job_active || controller->calculus_job_active) &&
        action != CALCULATOR_UI_ACTION_NUMERIC_JOB_CANCEL &&
        action != CALCULATOR_UI_ACTION_POWER_OFF &&
        action != CALCULATOR_UI_ACTION_RESET) {
        return CALCULATOR_UI_ACTION_NONE;
    }
    if (action == CALCULATOR_UI_ACTION_SETUP_CHANGED &&
        controller->ui->app == CALCULATOR_UI_APP_TABLE &&
        previous_output != (uint8_t)controller->ui->output) {
        clear_table_data(controller);
        if ((previous_output & 1u) != ((uint8_t)controller->ui->output & 1u)) {
            controller->functions[0][0] = '\0';
            controller->functions[1][0] = '\0';
            controller->ui->advanced_fields[0][0] = '\0';
            controller->ui->advanced_fields[1][0] = '\0';
        }
    }
    if (action == CALCULATOR_UI_ACTION_VECTOR_TARGET_SELECTED ||
        action == CALCULATOR_UI_ACTION_VECTOR_DIMENSIONS_COMMIT ||
        action == CALCULATOR_UI_ACTION_VECTOR_CELL_COMMIT ||
        action == CALCULATOR_UI_ACTION_VECTOR_DELETE ||
        action == CALCULATOR_UI_ACTION_VECTOR_COPY_TO_TARGET) {
        handle_vector_action(controller, action);
    } else if (action == CALCULATOR_UI_ACTION_MATRIX_TARGET_SELECTED ||
        action == CALCULATOR_UI_ACTION_MATRIX_DIMENSIONS_COMMIT ||
        action == CALCULATOR_UI_ACTION_MATRIX_CELL_COMMIT ||
        action == CALCULATOR_UI_ACTION_MATRIX_DELETE ||
        action == CALCULATOR_UI_ACTION_MATRIX_COPY_TO_TARGET) {
        handle_matrix_action(controller, action);
    } else if (action == CALCULATOR_UI_ACTION_STATISTICS_CELL_COMMIT) {
        calculator_ui_t *ui = controller->ui;
        calc_statistics_t *statistics = &controller->engine.statistics;
        size_t row = ui->statistics_row;
        size_t column = ui->statistics_column;
        size_t frequency_column = ui->statistics_paired ? 2u : 1u;
        double value = 0.0;
        char formatted[24] = "0";
        if (row >= calculator_ui_stats_row_limit(ui)) {
            calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_ROW_LIMIT_EXCEEDED);
        } else if (ui->statistics_cell_input[0] != '\0' &&
                   evaluate_ui_real(controller, ui->statistics_cell_input,
                       false, 0.0, &value, NULL) != CALC_OK) {
            calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_CELL_VALUE_INVALID);
        } else if (ui->statistics_navigation_pending && ui->statistics_cell_input[0] == '\0') {
            calculator_ui_statistics_cell_committed(ui, "");
        } else if (ui->statistics_frequency_enabled && column == frequency_column) {
            if (value < 0.0 || value > UINT16_MAX || floor(value) != value) {
                calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_FREQUENCY_INVALID);
            } else {
                statistics->frequency[row] = (uint16_t)value;
                if (ui->statistics_cell_input[0] != '\0')
                    (void)snprintf(formatted, sizeof(formatted), "%.6g", value);
                calculator_ui_statistics_cell_committed(ui, formatted);
            }
        } else if (ui->statistics_cell_input[0] != '\0') {
            while (statistics->count <= row) {
                statistics->x[statistics->count] = 0.0;
                statistics->y[statistics->count] = 0.0;
                ++statistics->count;
            }
            statistics->paired = ui->statistics_paired;
            if (column == 0u) statistics->x[row] = value;
            else if (ui->statistics_paired && column == 1u) statistics->y[row] = value;
            else {
                calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_STATISTICS_COLUMN_INVALID);
                return action;
            }
            if (ui->statistics_cell_input[0] != '\0')
                (void)snprintf(formatted, sizeof(formatted), "%.6g", value);
            if (statistics->frequency[row] == 0u)
                statistics->frequency[row] = 1u;
            calculator_ui_statistics_cell_committed(ui, formatted);
        } else {
            calculator_ui_statistics_cell_committed(ui, "");
        }
    } else if (action == CALCULATOR_UI_ACTION_STATISTICS_RESET_DATA) {
        calculator_statistics_clear(&controller->engine.statistics,
                                    controller->ui->statistics_paired);
        controller->ui->statistics_row = 0u;
        controller->ui->statistics_column = 0u;
        controller->ui->statistics_cell_input[0] = '\0';
        for (size_t row = 0u; row < CALC_ENGINE_STAT_CAPACITY; ++row)
            controller->engine.statistics.frequency[row] = 1u;
    } else if (action == CALCULATOR_UI_ACTION_STATISTICS_TYPE_SELECTED) {
        calculator_ui_t *ui = controller->ui;
        calc_statistics_t *statistics = &controller->engine.statistics;
        if (statistics->paired != ui->statistics_paired ||
            (statistics->count == 0u && !controller->statistics_initialized)) {
            calculator_statistics_clear(statistics, ui->statistics_paired);
            for (size_t row = 0u; row < CALC_ENGINE_STAT_CAPACITY; ++row)
                statistics->frequency[row] = 1u;
        }
        statistics->paired = ui->statistics_paired;
        controller->statistics_initialized = true;
        ui->statistics_columns = (uint8_t)((ui->statistics_paired ? 2u : 1u) +
            (ui->statistics_frequency_enabled ? 1u : 0u));
        ui->statistics_row = 0u;
        ui->statistics_column = 0u;
        ui->statistics_cell_input[0] = '\0';
        ui->statistics_calculation = false;
        ui->statistics_options = false;
        ui->statistics_action_menu = false;
        ui->statistics_edit_menu = false;
        ui->statistics_sort_menu = false;
        ui->screen = CALCULATOR_UI_SCREEN_STATISTICS_EDITOR;
    } else if (action == CALCULATOR_UI_ACTION_EQUATION_TYPE_SELECTED) {
        calculator_ui_t *ui = controller->ui;
        ui->equation_coefficients_active = false;
        ui->equation_roots_valid = false;
        ui->equation_roots_from_advanced = false;
        ui->equation_root_count = 0u;
        ui->equation_root_index = 0u;
        ui->advanced_result[0] = '\0';
        ui->advanced_result_valid = false;
        ui->result_format_mask = 0u;
        ui->result_format_mask_valid = false;
        ui->advanced_field = 0u;
        ui->advanced_scroll = 0u;
        if (ui->advanced_operation == 2u) {
            if (ui->verify_enabled) {
                calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_SOLVE_VERIFY_UNAVAILABLE);
                return action;
            }
            ui->expression[0] = '\0';
            ui->history_draft[0] = '\0';
            ui->cursor = 0u;
            ui->screen = CALCULATOR_UI_SCREEN_CALCULATE;
            ui->result_valid = false;
            ui->error = false;
        } else {
            ui->equation_size = 2u;
            ui->equation_coefficients_active = false;
            ui->screen = CALCULATOR_UI_SCREEN_EQUATION_SIZE;
            ui->error = false;
        }
    } else if (action == CALCULATOR_UI_ACTION_EQUATION_SIZE_SELECTED) {
        calculator_ui_t *ui = controller->ui;
        uint8_t size = ui->equation_size;
        uint8_t row;
        if (size < 2u || size > 4u ||
            (ui->verify_enabled && size != 2u)) {
            calculator_ui_set_error_id(ui, ui->verify_enabled ?
                CALCULATOR_UI_MESSAGE_VERIFICATION_UNAVAILABLE :
                CALCULATOR_UI_MESSAGE_DIMENSION);
            ui->screen = CALCULATOR_UI_SCREEN_EQUATION_SIZE;
            return action;
        }
        if (ui->app == CALCULATOR_UI_APP_INEQUALITY) {
            ui->equation_coefficients_active = false;
            ui->screen = CALCULATOR_UI_SCREEN_INEQUALITY_RELATION;
            ui->error = false;
            return action;
        }
        memset(ui->advanced_fields, 0, sizeof(ui->advanced_fields));
        (void)snprintf(ui->advanced_fields[0],
            sizeof(ui->advanced_fields[0]), "%u", (unsigned)size);
        if (ui->advanced_operation == 0u) {
            char zeros[16] = "";
            size_t used = 0u;
            for (row = 0u; row <= size; ++row) {
                if (row != 0u) zeros[used++] = ',';
                zeros[used++] = '0';
            }
            zeros[used] = '\0';
            ui->advanced_field_count = (uint8_t)(size + 1u);
            for (row = 0u; row < size; ++row)
                (void)snprintf(ui->advanced_fields[row + 1u],
                    sizeof(ui->advanced_fields[row + 1u]), "%s", zeros);
        } else {
            char zeros[16] = "";
            size_t used = 0u;
            for (row = 0u; row <= size; ++row) {
                if (row != 0u) zeros[used++] = ',';
                zeros[used++] = '0';
            }
            zeros[used] = '\0';
            ui->advanced_field_count = 2u;
            (void)snprintf(ui->advanced_fields[1],
                sizeof(ui->advanced_fields[1]), "%s", zeros);
        }
        ui->equation_coefficient_row = 0u;
        ui->equation_coefficient_column = 0u;
        ui->equation_coefficient_editing = false;
        ui->equation_coefficient_input[0] = '\0';
        ui->equation_coefficients_active = true;
        ui->advanced_field = 0u;
        ui->advanced_scroll = 0u;
        ui->advanced_result[0] = '\0';
        ui->advanced_result_valid = false;
        ui->result_valid = false;
        ui->error = false;
        ui->screen = CALCULATOR_UI_SCREEN_EQUATION_COEFFICIENTS;
    } else if (action == CALCULATOR_UI_ACTION_INEQUALITY_RELATION_SELECTED) {
        calculator_ui_t *ui = controller->ui;
        size_t used = 0u;
        uint8_t column;
        if (ui->equation_size < 2u || ui->equation_size > 4u ||
            ui->advanced_operation > 3u) {
            calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_INEQUALITY_SETUP_INVALID);
            ui->screen = CALCULATOR_UI_SCREEN_INEQUALITY_RELATION;
            return action;
        }
        memset(ui->advanced_fields, 0, sizeof(ui->advanced_fields));
        for (column = 0u; column <= ui->equation_size; ++column) {
            if (column != 0u) ui->advanced_fields[0][used++] = ',';
            ui->advanced_fields[0][used++] = '0';
        }
        ui->advanced_fields[0][used] = '\0';
        ui->advanced_field_count = 1u;
        ui->equation_coefficient_row = 0u;
        ui->equation_coefficient_column = 0u;
        ui->equation_coefficient_editing = false;
        ui->equation_coefficient_input[0] = '\0';
        ui->equation_coefficients_active = true;
        ui->advanced_result[0] = '\0';
        ui->advanced_result_valid = false;
        ui->result_valid = false;
        ui->error = false;
        ui->screen = CALCULATOR_UI_SCREEN_EQUATION_COEFFICIENTS;
    } else if (action == CALCULATOR_UI_ACTION_RATIO_TYPE_SELECTED) {
        calculator_ui_t *ui = controller->ui;
        if (ui->advanced_operation > 1u) {
            calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_RATIO_FORM_INVALID);
            ui->screen = CALCULATOR_UI_SCREEN_RATIO_TYPE;
            return action;
        }
        memset(ui->advanced_fields, 0, sizeof(ui->advanced_fields));
        (void)snprintf(ui->advanced_fields[0],
            sizeof(ui->advanced_fields[0]), "0");
        (void)snprintf(ui->advanced_fields[1],
            sizeof(ui->advanced_fields[1]), "0");
        if (ui->advanced_operation == 0u)
            (void)snprintf(ui->advanced_fields[3],
                sizeof(ui->advanced_fields[3]), "0");
        else
            (void)snprintf(ui->advanced_fields[2],
                sizeof(ui->advanced_fields[2]), "0");
        ui->advanced_field_count = 4u;
        ui->equation_coefficient_row = 0u;
        ui->equation_coefficient_column = 0u;
        ui->equation_coefficient_editing = false;
        ui->equation_coefficient_input[0] = '\0';
        ui->equation_coefficients_active = true;
        ui->advanced_result[0] = '\0';
        ui->advanced_result_valid = false;
        ui->result_valid = false;
        ui->error = false;
        ui->screen = CALCULATOR_UI_SCREEN_EQUATION_COEFFICIENTS;
    } else if (action == CALCULATOR_UI_ACTION_EQUATION_SOLVE_REGISTER) {
        calculator_ui_t *ui = controller->ui;
        char expression[CALCULATOR_UI_EXPRESSION_CAPACITY];
        char expanded[CALCULATOR_UI_EXPRESSION_CAPACITY];
        calc_status_t status;
        if (!export_complete_expression(ui, expression, sizeof(expression))) {
            calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_INCOMPLETE_FORMULA);
            return action;
        }
        status = calculator_engine_expand_functions(expression,
            controller->functions[0], controller->functions[1], expanded,
            sizeof(expanded));
        if (status != CALC_OK ||
            !build_solve_variable_list(expanded, ui->equation_solve_variables,
                sizeof(ui->equation_solve_variables),
                &ui->equation_solve_variable_index)) {
            if (status != CALC_OK) set_status_error(controller, status);
            else calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_NO_SOLVABLE_VARIABLE);
            return action;
        }
        ui->result_valid = false;
        ui->error = false;
        ui->screen = CALCULATOR_UI_SCREEN_EQUATION_SOLVE_TARGET;
    } else if (action == CALCULATOR_UI_ACTION_EQUATION_SOLVE_TARGET_SELECTED) {
        calculator_ui_t *ui = controller->ui;
        ui->advanced_field_count = 2u;
        ui->advanced_field = 1u;
        ui->advanced_scroll = 0u;
        (void)snprintf(ui->advanced_fields[0],
            sizeof(ui->advanced_fields[0]), "%.10g", controller->solve_initial);
        (void)snprintf(ui->advanced_fields[1],
            sizeof(ui->advanced_fields[1]), "执行");
        ui->advanced_result_valid = false;
        ui->error = false;
        ui->screen = CALCULATOR_UI_SCREEN_ADVANCED;
    } else if (action == CALCULATOR_UI_ACTION_NUMERIC_JOB_CANCEL) {
        bool cancelled_calculus = controller->calculus_job_active;
        if (controller->solve_job_active) {
            (void)calculator_engine_solve_job_cancel(
                controller->numeric_job_context);
            controller->solve_job_active = false;
        }
        if (controller->calculus_job_active) {
            if (controller->calculus_job_kind == 1u)
                (void)calculator_engine_integrate_job_cancel_cw_decimal_v1(
                    controller->numeric_job_context);
            else if (controller->calculus_job_kind == 2u)
                (void)calculator_engine_derivative_job_cancel_decimal_v1(
                    controller->numeric_job_context);
            else
                (void)calculator_engine_sum_product_job_cancel(
                    controller->numeric_job_context);
            restore_calculus_ans(controller);
            controller->calculus_job_active = false;
            controller->calculus_body[0] = '\0';
            controller->ui->calculus_job_running = false;
        }
        release_numeric_job_context(controller);
        controller->numeric_job_expression[0] = '\0';
        controller->calculus_operation_count = 0u;
        controller->calculus_operation_index = 0u;
        controller->calculus_store_variable = '\0';
        controller->ui->equation_solve_running = false;
        controller->ui->equation_solve_continue_prompt = false;
        controller->ui->advanced_result_valid = false;
        controller->ui->result_valid = false;
        controller->ui->error = false;
        if (controller->ui->screen != CALCULATOR_UI_SCREEN_MENU) {
            controller->ui->screen = (cancelled_calculus || controller->ui->direct_solve) ?
                CALCULATOR_UI_SCREEN_CALCULATE :
                CALCULATOR_UI_SCREEN_ADVANCED;
            if (!cancelled_calculus)
                controller->ui->advanced_field = 0u;
        }
        controller->ui->direct_solve = false;
    } else if (action == CALCULATOR_UI_ACTION_EQUATION_SOLVE_EXECUTE) {
        start_equation_solve_job(controller);
    } else if (action == CALCULATOR_UI_ACTION_STATISTICS_INSERT_ROW) {
        calculator_ui_t *ui = controller->ui;
        calc_statistics_t *statistics = &controller->engine.statistics;
        size_t row = ui->statistics_row;
        size_t count = statistics->count;
        size_t limit = calculator_ui_stats_row_limit(ui);
        if (count >= limit || count >= CALC_ENGINE_STAT_CAPACITY) {
            calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_STATISTICS_DATA_FULL);
        } else {
            if (row > count) row = count;
            memmove(&statistics->x[row + 1u], &statistics->x[row],
                    (count - row) * sizeof(statistics->x[0]));
            memmove(&statistics->y[row + 1u], &statistics->y[row],
                    (count - row) * sizeof(statistics->y[0]));
            memmove(&statistics->frequency[row + 1u], &statistics->frequency[row],
                    (count - row) * sizeof(statistics->frequency[0]));
            statistics->x[row] = 0.0;
            statistics->y[row] = 0.0;
            statistics->frequency[row] = 1u;
            statistics->count = count + 1u;
            ui->statistics_row = (uint8_t)row;
            ui->statistics_column = 0u;
            ui->statistics_cell_input[0] = '\0';
        }
    } else if (action == CALCULATOR_UI_ACTION_STATISTICS_DELETE_ROW) {
        calculator_ui_t *ui = controller->ui;
        calc_statistics_t *statistics = &controller->engine.statistics;
        size_t row = ui->statistics_row;
        size_t count = statistics->count;
        if (row >= count) {
            calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_NO_STATISTICS_ROW);
        } else {
            size_t remaining = count - row - 1u;
            if (remaining != 0u) {
                memmove(&statistics->x[row], &statistics->x[row + 1u],
                        remaining * sizeof(statistics->x[0]));
                memmove(&statistics->y[row], &statistics->y[row + 1u],
                        remaining * sizeof(statistics->y[0]));
                memmove(&statistics->frequency[row], &statistics->frequency[row + 1u],
                        remaining * sizeof(statistics->frequency[0]));
            }
            statistics->count = count - 1u;
            statistics->x[count - 1u] = 0.0;
            statistics->y[count - 1u] = 0.0;
            statistics->frequency[count - 1u] = 1u;
            if (statistics->count == 0u) ui->statistics_row = 0u;
            else if (ui->statistics_row >= statistics->count)
                ui->statistics_row = (uint8_t)(statistics->count - 1u);
            ui->statistics_column = 0u;
            ui->statistics_cell_input[0] = '\0';
        }
    } else if (action == CALCULATOR_UI_ACTION_STATISTICS_SORT) {
        calc_statistics_t *statistics = &controller->engine.statistics;
        bool descending = (controller->ui->statistics_sort_kind & 1u) != 0u;
        for (size_t index = 1u; index < statistics->count; ++index) {
            size_t current = index;
            while (current > 0u) {
                size_t previous = current - 1u;
                int comparison;
                switch (controller->ui->statistics_sort_kind / 2u) {
                case 0u:
                    comparison = statistics->x[previous] < statistics->x[current] ? -1 :
                                 statistics->x[previous] > statistics->x[current] ? 1 : 0;
                    break;
                case 1u:
                    comparison = statistics->y[previous] < statistics->y[current] ? -1 :
                                 statistics->y[previous] > statistics->y[current] ? 1 : 0;
                    break;
                default:
                    comparison = statistics->frequency[previous] < statistics->frequency[current] ? -1 :
                                 statistics->frequency[previous] > statistics->frequency[current] ? 1 : 0;
                    break;
                }
                if ((descending ? comparison >= 0 : comparison <= 0)) break;
                {
                    double temporary = statistics->x[previous];
                    statistics->x[previous] = statistics->x[current];
                    statistics->x[current] = temporary;
                    temporary = statistics->y[previous];
                    statistics->y[previous] = statistics->y[current];
                    statistics->y[current] = temporary;
                    uint16_t frequency = statistics->frequency[previous];
                    statistics->frequency[previous] = statistics->frequency[current];
                    statistics->frequency[current] = frequency;
                }
                --current;
            }
        }
    } else if (action == CALCULATOR_UI_ACTION_TABLE_TYPE_CHANGED) {
        calculator_ui_t *ui = controller->ui;
        ui->table_verify_valid_mask = 0u;
        if (ui->table_type != 2u && ui->advanced_fields[0][0] == '\0' &&
            controller->functions[0][0] != '\0')
            strcpy(ui->advanced_fields[0], controller->functions[0]);
        if (ui->table_type != 0u && ui->advanced_fields[1][0] == '\0' &&
            controller->functions[1][0] != '\0')
            strcpy(ui->advanced_fields[1], controller->functions[1]);
        controller->table_grid_initialized = false;
        ui->table_row = 0u;
        calc_status_t status = evaluate_advanced(controller);
        if (status != CALC_OK) advanced_error_status(controller, status);
        else ui->screen = CALCULATOR_UI_SCREEN_ADVANCED_RESULT;
    } else if (action == CALCULATOR_UI_ACTION_TABLE_VERIFY_CHANGED ||
               action == CALCULATOR_UI_ACTION_TABLE_VERIFY_CLEAR_FG) {
        calculator_ui_t *ui = controller->ui;
        ui->table_verify_valid_mask = 0u;
        ui->table_tools_page = 0u;
        if (action == CALCULATOR_UI_ACTION_TABLE_VERIFY_CHANGED)
            ui->format_selection = 1u;
        calc_status_t status = evaluate_advanced(controller);
        if (status != CALC_OK)
            advanced_error_status(controller, status);
        else ui->screen = CALCULATOR_UI_SCREEN_ADVANCED_RESULT;
    } else if (action == CALCULATOR_UI_ACTION_TABLE_CELL_COMMIT) {
        calculator_ui_t *ui = controller->ui;
        double value;
        if (ui->table_row >= ui->table_count || ui->table_cell_input[0] == '\0' ||
            evaluate_ui_real(controller, ui->table_cell_input,
                             false, 0.0, &value, NULL) != CALC_OK) {
            if (ui->verify_enabled) {
                advanced_error_id(controller, CALCULATOR_UI_MESSAGE_INPUT_VALUE_INVALID);
                ui->table_tools_page = 2u;
            } else advanced_error_id(controller, CALCULATOR_UI_MESSAGE_X_VALUE_INVALID);
        } else if (ui->verify_enabled && ui->format_selection == 0u) {
            controller->table_x_values[ui->table_row] = value;
            table_verify_clear_row(ui, ui->table_row);
            ui->table_cell_editing = false;
            ui->table_cell_input[0] = '\0';
            ui->table_tools_page = 0u;
            calc_status_t status = evaluate_advanced(controller);
            if (status != CALC_OK) advanced_error_status(controller, status);
        } else if (ui->verify_enabled) {
            uint8_t target = ui->format_selection;
            const char *source;
            char expression[CALCULATOR_UI_EXPRESSION_CAPACITY];
            double expected;
            size_t slot;
            bool correct;
            calc_status_t status;
            if (ui->table_type == 2u || target == 2u)
                source = ui->advanced_fields[1];
            else source = ui->advanced_fields[0];
            status = calculator_engine_expand_functions(source,
                controller->functions[0], controller->functions[1],
                expression, sizeof(expression));
            if (status == CALC_OK)
                status = evaluate_ui_real(controller, expression, true,
                    controller->table_x_values[ui->table_row], &expected, NULL);
            if (status != CALC_OK) {
                advanced_error_status(controller, status);
                ui->table_cell_editing = false;
                ui->table_tools_page = 2u;
                return action;
            }
            correct = fabs(expected - value) <=
                1.0e-10 * fmax(1.0, fmax(fabs(expected), fabs(value)));
            if (ui->table_type == 1u) {
                slot = table_verify_slot(ui, ui->table_row, target);
            } else {
                slot = table_verify_slot(ui, ui->table_row, target);
            }
            if (correct && slot < 60u) {
                ui->table_verify_value[slot] = value;
                ui->table_verify_valid_mask |= UINT64_C(1) << slot;
            }
            ui->table_cell_editing = false;
            ui->table_cell_input[0] = '\0';
            ui->table_tools_page = 2u;
            calculator_ui_set_result(ui, correct ? "True" : "False");
        } else {
            controller->table_x_values[ui->table_row] = value;
            ui->table_cell_editing = false;
            ui->table_cell_input[0] = '\0';
            calc_status_t status = evaluate_advanced(controller);
            if (status != CALC_OK) advanced_error_status(controller, status);
        }
    } else if (action == CALCULATOR_UI_ACTION_TABLE_STEP_PREVIOUS ||
               action == CALCULATOR_UI_ACTION_TABLE_STEP_NEXT) {
        calculator_ui_t *ui = controller->ui;
        double step;
        size_t count;
        size_t row = ui->table_row;
        if (row == 0u || row >= ui->table_count ||
            !parse_csv_values(ui->advanced_fields[4], &step, 1u, &count) ||
            count != 1u || step == 0.0) {
            advanced_error_id(controller, CALCULATOR_UI_MESSAGE_STEP_SIZE_UNAVAILABLE);
        } else {
            double previous = controller->table_x_values[row - 1u];
            double value = previous +
                (action == CALCULATOR_UI_ACTION_TABLE_STEP_NEXT ? step : -step);
            if (!isfinite(value) || value == previous) {
                advanced_error_id(controller, CALCULATOR_UI_MESSAGE_X_VALUE_INVALID);
            } else {
                controller->table_x_values[row] = value;
                if (ui->verify_enabled) table_verify_clear_row(ui, row);
                calc_status_t status = evaluate_advanced(controller);
                if (status != CALC_OK) advanced_error_status(controller, status);
            }
        }
    } else if (action == CALCULATOR_UI_ACTION_TABLE_INSERT_ROW) {
        calculator_ui_t *ui = controller->ui;
        size_t count = ui->table_count;
        size_t row = ui->table_row;
        size_t capacity = ui->table_type == 1u ?
            CALCULATOR_UI_CW_TABLE_TWO_FUNCTION_ROWS :
            CALCULATOR_UI_CW_TABLE_SINGLE_FUNCTION_ROWS;
        if (count >= capacity) {
            advanced_error_id(controller, CALCULATOR_UI_MESSAGE_TABLE_ROWS_FULL);
        } else {
            ui->table_verify_valid_mask = 0u;
            if (row > count) row = count;
            memmove(&controller->table_x_values[row + 1u],
                    &controller->table_x_values[row],
                    (count - row) * sizeof(controller->table_x_values[0]));
            controller->table_x_values[row] = 0.0;
            ui->table_count = (uint8_t)(count + 1u);
            ui->table_row = (uint8_t)row;
            calc_status_t status = evaluate_advanced(controller);
            if (status != CALC_OK) advanced_error_status(controller, status);
        }
    } else if (action == CALCULATOR_UI_ACTION_TABLE_DELETE_ROW) {
        calculator_ui_t *ui = controller->ui;
        size_t row = ui->table_row;
        size_t count = ui->table_count;
        if (row >= count) {
            advanced_error_id(controller, CALCULATOR_UI_MESSAGE_NO_TABLE_ROW);
        } else {
            ui->table_verify_valid_mask = 0u;
            size_t remaining = count - row - 1u;
            if (remaining != 0u)
                memmove(&controller->table_x_values[row],
                        &controller->table_x_values[row + 1u],
                        remaining * sizeof(controller->table_x_values[0]));
            ui->table_count = (uint8_t)(count - 1u);
            if (ui->table_count != 0u && ui->table_row >= ui->table_count)
                ui->table_row = (uint8_t)(ui->table_count - 1u);
            calc_status_t status = evaluate_advanced(controller);
            if (status != CALC_OK) advanced_error_status(controller, status);
        }
    } else if (action == CALCULATOR_UI_ACTION_TABLE_DELETE_ALL) {
        controller->ui->table_count = 0u;
        controller->ui->table_row = 0u;
        controller->ui->table_verify_valid_mask = 0u;
        controller->ui->advanced_result[0] = '\0';
        controller->ui->advanced_result_valid = true;
        controller->table_grid_initialized = false;
    } else if (action == CALCULATOR_UI_ACTION_TABLE_EDIT_FUNCTIONS) {
        calculator_ui_t *ui = controller->ui;
        clear_table_data(controller);
        ui->advanced_field = ui->table_type == 2u ? 1u : 0u;
        ui->cursor = 0u;
        ui->table_range_value_editing = false;
        ui->screen = CALCULATOR_UI_SCREEN_ADVANCED;
    } else if (action == CALCULATOR_UI_ACTION_STATISTICS_SUMMARY) {
        evaluate_statistics_editor_summary(controller, true);
    } else if (action == CALCULATOR_UI_ACTION_STATISTICS_SUMMARY_PAGE) {
        evaluate_statistics_editor_summary(controller, false);
    } else if (action == CALCULATOR_UI_ACTION_STATISTICS_REGRESSION) {
        evaluate_statistics_editor_regression(controller);
    } else if (action == CALCULATOR_UI_ACTION_APP_CHANGED) {
        if (controller->last_app_valid &&
            controller->last_app == CALCULATOR_UI_APP_TABLE &&
            controller->ui->app != CALCULATOR_UI_APP_TABLE) {
            clear_table_data(controller);
            clear_table_range_keep_type(controller);
        }
        if (controller->last_app_valid &&
            controller->last_app == CALCULATOR_UI_APP_MATRIX &&
            controller->ui->app != CALCULATOR_UI_APP_MATRIX) {
            memset(&controller->engine.matrix_ans, 0,
                   sizeof(controller->engine.matrix_ans));
            (void)calculator_matrix_bank_clear_v1(matrix_bank_data(controller),
                matrix_bank_size(controller), CALC_ENGINE_MATRIX_SLOTS);
        }
        controller->last_app = controller->ui->app;
        controller->last_app_valid = true;
        controller->ui->statistics_calculation = false;
        if (controller->ui->app != CALCULATOR_UI_APP_VECTOR) {
            controller->engine.vector_ans.dimension = 0u;
            controller->engine.decimal_vector_ans_valid = false;
        }
        if (controller->ui->app == CALCULATOR_UI_APP_TABLE) {
            if (controller->functions[0][0] != '\0') strcpy(controller->ui->advanced_fields[0], controller->functions[0]);
            if (controller->functions[1][0] != '\0') strcpy(controller->ui->advanced_fields[1], controller->functions[1]);
            clear_table_data(controller);
            controller->ui->table_tools = false;
            controller->ui->table_type_menu = false;
            controller->ui->table_cell_editing = false;
            controller->ui->table_range_editing = false;
            controller->ui->table_tools_page = 0u;
        }
        if (controller->ui->app == CALCULATOR_UI_APP_MATRIX) {
            controller->ui->screen = CALCULATOR_UI_SCREEN_MATRIX_TARGET;
            controller->ui->array_target_action = CALCULATOR_UI_ARRAY_DEFINE;
            controller->ui->matrix_target = 0u;
            controller->ui->matrix_rows = 2u;
            controller->ui->matrix_columns = 2u;
            controller->ui->matrix_dimension_field = 0u;
            controller->ui->matrix_new_mode = false;
            controller->ui->matrix_copy_mode = false;
            for (size_t index = 0u; index < CALC_ENGINE_MATRIX_SLOTS; ++index) {
                controller->ui->matrix_target_dimensions[index] =
                    controller->engine.matrix[index].rows != 0u &&
                    controller->engine.matrix[index].columns != 0u ?
                    (uint8_t)((controller->engine.matrix[index].rows << 4) |
                              controller->engine.matrix[index].columns) : 0u;
            }
        } else if (controller->ui->app == CALCULATOR_UI_APP_VECTOR) {
            controller->ui->screen = CALCULATOR_UI_SCREEN_VECTOR_TARGET;
            controller->ui->array_target_action = CALCULATOR_UI_ARRAY_DEFINE;
            controller->ui->matrix_target = 0u;
            controller->ui->vector_copy_mode = false;
            controller->ui->vector_new_mode = false;
            for (size_t index = 0u; index < CALC_ENGINE_VECTOR_SLOTS; ++index)
                controller->ui->vector_dimensions[index] =
                    controller->engine.vector[index].dimension;
        } else if (controller->ui->app == CALCULATOR_UI_APP_BASE_N) {
            controller->ui->base = 10u;
            controller->base = 10u;
            controller->base_value_valid = false;
        } else if (controller->ui->app == CALCULATOR_UI_APP_STATISTICS) {
            if (!controller->statistics_initialized) {
                if (controller->engine.statistics.count == 0u) {
                    calculator_statistics_clear(&controller->engine.statistics, false);
                    for (size_t row = 0u; row < CALC_ENGINE_STAT_CAPACITY; ++row)
                        controller->engine.statistics.frequency[row] = 1u;
                    controller->ui->statistics_paired = false;
                    controller->ui->statistics_frequency_enabled = false;
                } else {
                    controller->ui->statistics_paired =
                        controller->engine.statistics.paired;
                    controller->ui->statistics_frequency_enabled = false;
                    for (size_t row = 0u; row < controller->engine.statistics.count &&
                         row < CALC_ENGINE_STAT_CAPACITY; ++row) {
                        if (controller->engine.statistics.frequency[row] != 1u) {
                            controller->ui->statistics_frequency_enabled = true;
                            break;
                        }
                    }
                }
                controller->statistics_initialized = true;
            }
            controller->ui->statistics_row = 0u;
            controller->ui->statistics_column = 0u;
            controller->ui->statistics_columns = (uint8_t)(
                (controller->ui->statistics_paired ? 2u : 1u) +
                (controller->ui->statistics_frequency_enabled ? 1u : 0u));
            controller->ui->statistics_cell_input[0] = '\0';
            controller->ui->statistics_options = false;
            controller->ui->statistics_action_menu = false;
            controller->ui->statistics_edit_menu = false;
            controller->ui->statistics_sort_menu = false;
            controller->ui->statistics_calculation = false;
            controller->ui->statistics_type_in_app = false;
            controller->ui->statistics_type_focus = controller->ui->statistics_paired ?
                (controller->ui->statistics_regression_type == 0u ? 1u :
                 controller->ui->statistics_regression_type) : 0u;
            controller->ui->screen = CALCULATOR_UI_SCREEN_STATISTICS_TYPE;
        } else if (controller->ui->app == CALCULATOR_UI_APP_EQUATION) {
            controller->ui->advanced_operation = 0u;
            controller->ui->advanced_field_count = 5u;
            controller->ui->equation_coefficients_active = false;
            controller->ui->screen = CALCULATOR_UI_SCREEN_EQUATION_TYPE;
        } else if (controller->ui->app == CALCULATOR_UI_APP_INEQUALITY) {
            controller->ui->equation_size = 2u;
            controller->ui->advanced_operation = CALC_RELATION_GREATER;
            controller->ui->equation_coefficients_active = false;
            controller->ui->screen = CALCULATOR_UI_SCREEN_EQUATION_SIZE;
        } else if (controller->ui->app == CALCULATOR_UI_APP_RATIO) {
            controller->ui->advanced_operation = 0u;
            controller->ui->equation_coefficients_active = false;
            controller->ui->screen = CALCULATOR_UI_SCREEN_RATIO_TYPE;
        }
    } else if (action == CALCULATOR_UI_ACTION_ADVANCED_EVALUATE) {
        if (controller->ui->app == CALCULATOR_UI_APP_EQUATION &&
            controller->ui->verify_enabled) {
            if (controller->ui->table_tools_page ==
                    CALCULATOR_UI_EQ_VERIFY_NONE) {
                (void)equation_verify_start(controller);
            } else {
                calc_status_t status = equation_verify_evaluate(controller);
                if (status != CALC_OK)
                    advanced_error_status(controller, status);
            }
        } else {
            controller->ui->table_row = 0u;
            calc_status_t status = evaluate_advanced(controller);
            if (status != CALC_OK) {
                advanced_error_status(controller, status);
            } else {
                controller->ui->screen = CALCULATOR_UI_SCREEN_ADVANCED_RESULT;
                controller->ui->result_scroll = 0u;
                if (controller->ui->app == CALCULATOR_UI_APP_TABLE)
                    controller->ui->table_range_editing = false;
            }
        }
    } else if (action == CALCULATOR_UI_ACTION_EQUATION_VERIFY_ACCEPT) {
        calc_status_t status = evaluate_advanced(controller);
        if (status != CALC_OK) {
            advanced_error_status(controller, status);
        } else {
            controller->ui->table_tools_page =
                CALCULATOR_UI_EQ_VERIFY_NONE;
            controller->ui->screen = CALCULATOR_UI_SCREEN_ADVANCED_RESULT;
            controller->ui->result_scroll = 0u;
        }
    } else if (action == CALCULATOR_UI_ACTION_EQUATION_ROOT_SELECTED) {
        calc_status_t status = refresh_equation_roots(controller, true);
        if (status != CALC_OK)
            advanced_error_status(controller, status);
    } else if (action == CALCULATOR_UI_ACTION_TABLE_PAGE) {
        calc_status_t status = evaluate_advanced(controller);
        if (status != CALC_OK) advanced_error_status(controller, status);
    } else if (action == CALCULATOR_UI_ACTION_RESET_SETTINGS_DATA ||
               action == CALCULATOR_UI_ACTION_RESET_VARIABLE_MEMORY ||
               action == CALCULATOR_UI_ACTION_RESET_ALL) {
        apply_cw_reset(controller, action);
    } else if (action == CALCULATOR_UI_ACTION_RESET) {
        reset_session(controller);
    } else if (action == CALCULATOR_UI_ACTION_FUNCTION_DEFINE) {
        char expression[CALCULATOR_UI_EXPRESSION_CAPACITY];
        if (controller->ui->catalog_index < 2u &&
            export_complete_expression(controller->ui, expression, sizeof(expression)) &&
            strlen(expression) < sizeof(controller->functions[0])) {
            strcpy(controller->functions[controller->ui->catalog_index], expression);
            if (controller->ui->app == CALCULATOR_UI_APP_TABLE)
                strcpy(controller->ui->advanced_fields[controller->ui->catalog_index], expression);
            calculator_ui_set_result(controller->ui, controller->ui->catalog_index == 0u ? "f(x) OK" : "g(x) OK");
            controller->scalar_result_valid = false;
            scalar_result_clear_decimal(controller);
            controller->ui->result_format_mask = 0u;
            controller->ui->result_format_mask_valid = true;
        } else calculator_ui_set_error_id(controller->ui,
            CALCULATOR_UI_MESSAGE_FORMULA_TOO_LONG);
    } else if (action == CALCULATOR_UI_ACTION_FORMAT_RESULT) {
        format_result_selection(controller);
    } else if (action == CALCULATOR_UI_ACTION_FORMAT_TOGGLE) {
        /* S⇔D 默认行为：标准形↔小数 直接切换（不经过转换菜单）。 */
        calculator_ui_t *ui = controller->ui;
        if (ui->result_valid && controller->scalar_result_valid &&
            ui->result_format_mask_valid &&
            (ui->result_format_mask & 0x3u) == 0x3u) {
            calculator_ui_screen_t stay = ui->screen;
            ui->catalog_return_screen = stay;
            ui->format_selection = controller->scalar_result_fraction ? 1u : 0u;
            format_result_selection(controller);
            ui->screen = stay;
        }
    } else if (action == CALCULATOR_UI_ACTION_CALC_VALUE) {
        calculator_ui_t *ui = controller->ui;
        char name = calc_variable_names[ui->calc_variable_index];
        double value;
        calc_decimal_t decimal;
        calc_status_t status = CALC_OK;
        if (ui->calc_substitution && ui->expression[0] == '\0') {
            /* EXE on a displayed value evaluates with all stored values. */
            ui->calc_variable_mask = 0u;
            calc_next_variable(controller);
            return action;
        }
        if (ui->direct_solve && ui->expression[0] == '\0') {
            if (calculator_engine_get_variable_decimal_v1(&controller->engine,
                    name, &decimal) == CALC_OK) {
                status = calculator_engine_decimal_to_roundtrip_text_v1(&decimal,
                    ui->advanced_fields[0], sizeof(ui->advanced_fields[0]));
            } else {
                status = calculator_engine_get_variable(&controller->engine, name, &value);
                if (status == CALC_OK)
                    (void)snprintf(ui->advanced_fields[0], sizeof(ui->advanced_fields[0]),
                                   "%.17g", value);
            }
            if (status == CALC_OK) {
                strcpy(ui->expression, ui->history_draft);
                ui->cursor = (uint16_t)strlen(ui->expression);
                ui->calc_variable_mask = 0u;
                ui->screen = CALCULATOR_UI_SCREEN_CALCULATE;
                ui->equation_solve_variable = ui->calc_variable_index >= 6u ?
                    (char)(name - 'X' + 'x') : name;
                start_equation_solve_job(controller);
                if (!ui->equation_solve_running) ui->direct_solve = false;
            } else set_status_error(controller, status);
            return action;
        }
        if (ui->expression[0] != '\0') {
            char expression[CALCULATOR_UI_EXPRESSION_CAPACITY];
            if (!export_complete_expression(ui, expression, sizeof(expression))) {
                calculator_ui_set_error_id(ui, CALCULATOR_UI_MESSAGE_INCOMPLETE_FORMULA);
                return action;
            }
            status = evaluate_parameter_decimal(controller, expression, &decimal);
            if (status == CALC_OK)
                status = calculator_engine_set_variable_decimal_v1(&controller->engine,
                    name, &decimal);
            else if (status == CALC_ERROR_UNSUPPORTED) {
                status = evaluate_parameter(controller, expression, &value);
                if (status == CALC_OK)
                    status = calculator_engine_set_variable(&controller->engine, name, value);
            }
        }
        if (status == CALC_OK) {
            if (ui->direct_solve) move_solve_variable(controller, 1);
            else {
                ui->calc_variable_mask &= (uint16_t)~(1u << ui->calc_variable_index);
                if (ui->calc_substitution && ui->calc_variable_mask == 0u)
                    calc_show_variable(controller, ui->calc_variable_index);
                else
                    calc_next_variable(controller);
            }
        } else set_status_error(controller, status);
    } else if (action == CALCULATOR_UI_ACTION_SOLVE_MOVE_VARIABLE) {
        move_solve_variable(controller, controller->ui->solve_variable_direction);
    } else if (action == CALCULATOR_UI_ACTION_EVALUATE) {
        evaluate(controller);
    } else if (action == CALCULATOR_UI_ACTION_ENGINEERING) {
        char result[CALCULATOR_UI_RESULT_CAPACITY];
        calc_status_t status;
        if (!controller->scalar_result_valid || !controller->ui->result_valid) {
            return action;
        }
        controller->engineering_steps += controller->ui->engineering_reverse ? -1 : 1;
        status = format_engineering(controller, result, sizeof(result));
        if (status == CALC_OK) {
            calculator_ui_set_result(controller->ui, result);
            update_result_format_mask(controller);
        }
        else controller->engineering_steps += controller->ui->engineering_reverse ? 1 : -1;
    } else if (action == CALCULATOR_UI_ACTION_MEMORY_CLEAR) {
        (void)calculator_engine_set_variable(&controller->engine, controller->ui->memory_letter,0.0);
        calculator_ui_open_catalog(controller->ui,5u);
        /* Populate immediately; this action is consumed on the next key otherwise. */
        controller->ui->pending_action = CALCULATOR_UI_ACTION_OPEN_OPTIONS;
        (void)calculator_controller_process(controller);
    } else if (action == CALCULATOR_UI_ACTION_MEMORY_EDIT) {
        static const char names[] = "ABCDEFXYZ";
        const char *found = strchr(names,controller->ui->memory_letter);
        if (found != NULL) {
            controller->ui->direct_solve = false;
            controller->ui->calc_substitution = false;
            strcpy(controller->ui->history_draft,controller->ui->expression);
            controller->ui->calc_variable_mask = (uint16_t)(1u << (found-names));
            calc_next_variable(controller);
        }
    } else if (action == CALCULATOR_UI_ACTION_MEMORY_STORE ||
               action == CALCULATOR_UI_ACTION_MEMORY_RECALL) {
        handle_memory_action(controller, action);
    } else if (action == CALCULATOR_UI_ACTION_OPEN_CALC ||
               action == CALCULATOR_UI_ACTION_SOLVE) {
        start_calc(controller, action == CALCULATOR_UI_ACTION_SOLVE);
    } else if (action == CALCULATOR_UI_ACTION_BASE_CHANGED) {
        char result[CALCULATOR_UI_RESULT_CAPACITY];
        calc_status_t status;
        controller->base = controller->ui->base;
        if (controller->base_value_valid && controller->ui->result_valid) {
            status = format_base_result(controller->base_value, controller->base,
                                            result, sizeof(result));
            if (status == CALC_OK) {
                calculator_ui_set_result(controller->ui, result);
                controller->ui->result_format_mask = 0u;
                controller->ui->result_format_mask_valid = true;
            }
            else set_status_error(controller, status);
        }
    }
    return action;
}

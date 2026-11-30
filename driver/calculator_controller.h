#ifndef CALCULATOR_CONTROLLER_H
#define CALCULATOR_CONTROLLER_H

#include "calculator_engine.h"
#include "calculator_ui.h"

#define CALCULATOR_CONTROLLER_MAX_CALCULUS_OPERATIONS \
    CALC_NUMERIC_JOB_RESULT_NODE_CAPACITY

#ifdef __cplusplus
extern "C" {
#endif

typedef void *(*calculator_controller_workspace_allocate_fn)(
    void *context, size_t size, size_t alignment);
typedef void (*calculator_controller_workspace_release_fn)(
    void *context, void *memory, size_t size);

typedef struct {
    calculator_engine_t engine;
    calculator_ui_t *ui;
    double solve_initial;
    unsigned base;
    int32_t base_value;
    bool base_value_valid;
    bool complex_polar_output;
    double scalar_result_value;
    bool scalar_result_valid;
    calc_decimal_t scalar_result_decimal;
    bool scalar_result_decimal_valid;
    bool scalar_result_fraction;
    /* ENG steps the displayed exponent in multiples of three. */
    int engineering_steps;
    char functions[2][CALCULATOR_UI_ADVANCED_FIELD_CAPACITY];
    bool statistics_initialized;
    double table_x_values[CALCULATOR_UI_CW_TABLE_SINGLE_FUNCTION_ROWS];
    double table_last_start;
    double table_last_end;
    double table_last_step;
    bool table_grid_initialized;
    bool table_range_valid;
    calculator_ui_app_t last_app;
    bool last_app_valid;
    bool solve_job_active;
    bool calculus_job_active;
    uint8_t calculus_job_kind;
    char numeric_job_expression[CALCULATOR_UI_EXPRESSION_CAPACITY];
    char calculus_body[CALCULATOR_UI_EXPRESSION_CAPACITY];
    void *numeric_job_context;
    size_t numeric_job_context_size;
    calculator_controller_workspace_allocate_fn workspace_allocate;
    calculator_controller_workspace_release_fn workspace_release;
    void *workspace_context;
    void *matrix_bank_memory;
    uint8_t calculus_operation_count;
    uint8_t calculus_operation_index;
    uint16_t calculus_statement_next_offset;
    uint16_t calculus_statement_source_offset;
    char calculus_store_variable;
    uint8_t calculus_operation_kind[CALCULATOR_CONTROLLER_MAX_CALCULUS_OPERATIONS];
    uint8_t calculus_operation_argument_count[CALCULATOR_CONTROLLER_MAX_CALCULUS_OPERATIONS];
    uint16_t calculus_operation_start[CALCULATOR_CONTROLLER_MAX_CALCULUS_OPERATIONS];
    uint16_t calculus_operation_end[CALCULATOR_CONTROLLER_MAX_CALCULUS_OPERATIONS];
    uint16_t calculus_argument_start[CALCULATOR_CONTROLLER_MAX_CALCULUS_OPERATIONS][4];
    uint16_t calculus_argument_end[CALCULATOR_CONTROLLER_MAX_CALCULUS_OPERATIONS][4];
    double calculus_saved_ans;
    calc_complex_t calculus_saved_complex_ans;
    calc_decimal_t calculus_saved_decimal_ans;
    uint16_t calculus_saved_decimal_valid_mask;
} calculator_controller_t;

/* Initialize fresh storage. Deinitialize a live controller before reusing it;
   deinit releases owned calculation/state memory and detaches UI callbacks. */
void calculator_controller_init(calculator_controller_t *controller, calculator_ui_t *ui);
void calculator_controller_deinit(calculator_controller_t *controller);
void calculator_controller_set_workspace_allocator(
    calculator_controller_t *controller,
    calculator_controller_workspace_allocate_fn allocate,
    calculator_controller_workspace_release_fn release,
    void *context);
void calculator_controller_set_solve_initial(calculator_controller_t *controller, double value);
void calculator_controller_set_base(calculator_controller_t *controller, unsigned base);
void calculator_controller_set_complex_polar(calculator_controller_t *controller, bool enabled);
void calculator_controller_restore_display_settings(calculator_controller_t *controller);
void calculator_controller_clear_power_cycle_memories(
    calculator_controller_t *controller);
calculator_ui_action_t calculator_controller_process(calculator_controller_t *controller);
/* Advance one bounded Newton iteration; true means the job has stopped and
   the UI/result state should be drawn again. */
bool calculator_controller_poll(calculator_controller_t *controller);

#ifdef __cplusplus
}
#endif

#endif

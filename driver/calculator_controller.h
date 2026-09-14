#ifndef CALCULATOR_CONTROLLER_H
#define CALCULATOR_CONTROLLER_H

#include "calculator_engine.h"
#include "calculator_ui.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    calculator_engine_t engine;
    calculator_ui_t *ui;
    double solve_initial;
    unsigned base;
    int32_t base_value;
    bool base_value_valid;
    double base_float_value;
    bool base_float_valid;
    bool complex_polar_output;
    double scalar_result_value;
    bool scalar_result_valid;
    bool scalar_result_fraction;
    /* ENG steps the displayed exponent in multiples of three. */
    int engineering_steps;
} calculator_controller_t;

void calculator_controller_init(calculator_controller_t *controller, calculator_ui_t *ui);
void calculator_controller_set_solve_initial(calculator_controller_t *controller, double value);
void calculator_controller_set_base(calculator_controller_t *controller, unsigned base);
void calculator_controller_set_complex_polar(calculator_controller_t *controller, bool enabled);
calculator_ui_action_t calculator_controller_process(calculator_controller_t *controller);

#ifdef __cplusplus
}
#endif

#endif

#include "calculator_controller.h"
#include "calculator_formula.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void evaluate(calculator_controller_t *controller, calculator_ui_t *ui,
                     uint32_t app)
{
    ui->app = app;
    ui->screen = CALCULATOR_UI_SCREEN_ADVANCED;
    ui->pending_action = CALCULATOR_UI_ACTION_ADVANCED_EVALUATE;
    assert(calculator_controller_process(controller) ==
           CALCULATOR_UI_ACTION_ADVANCED_EVALUATE);
    assert(ui->advanced_result_valid && !ui->error);
}

static void press(calculator_ui_t *ui, calculator_controller_t *controller,
                  uint8_t row, uint8_t column)
{
    assert(calculator_ui_handle_matrix_key(ui, row, column));
    (void)calculator_controller_process(controller);
}

static void test_memory_keys(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    double value;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    ui.app = CALCULATOR_UI_APP_CALCULATE;

    /* 3+4 = */
    press(&ui, &controller, 7u, 2u);
    press(&ui, &controller, 7u, 3u);
    press(&ui, &controller, 6u, 0u);
    press(&ui, &controller, 8u, 4u);
    assert(ui.result_valid);

    /* STO, ALPHA A */
    press(&ui, &controller, 4u, 0u);
    press(&ui, &controller, 0u, 1u);
    press(&ui, &controller, 3u, 0u);
    assert(calculator_engine_get_variable(&controller.engine, 'A', &value) == CALC_OK);
    assert(value == 7.0);

    /* 2, M+ accumulates into M */
    press(&ui, &controller, 5u, 4u); /* AC */
    press(&ui, &controller, 7u, 1u); /* 2 */
    press(&ui, &controller, 4u, 5u);
    assert(calculator_engine_get_variable(&controller.engine, 'M', &value) == CALC_OK);
    assert(value == 2.0);

    /* SHIFT RCL, ALPHA M inserts the memory as text */
    press(&ui, &controller, 5u, 4u); /* AC */
    press(&ui, &controller, 0u, 0u); /* SHIFT */
    press(&ui, &controller, 4u, 0u); /* RCL */
    press(&ui, &controller, 0u, 1u); /* ALPHA */
    press(&ui, &controller, 4u, 5u); /* M */
    assert(strcmp(ui.expression, "2") == 0);

    puts("memory key tests passed");
}

int main(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    calculator_formula_t formula;

    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    assert(calculator_formula_parse(&formula, "(1+2)^2"));
    assert(calculator_formula_root(&formula) != NULL);
    ui.app = CALCULATOR_UI_APP_VECTOR;
    strcpy(ui.advanced_fields[0], "1,2");
    strcpy(ui.advanced_fields[1], "3,4");
    ui.advanced_operation = 2u;
    evaluate(&controller, &ui, CALCULATOR_UI_APP_VECTOR);
    assert(strcmp(ui.advanced_result, "11") == 0);

    strcpy(ui.advanced_fields[0], "1,2,3");
    ui.advanced_operation = 0u;
    evaluate(&controller, &ui, CALCULATOR_UI_APP_STATISTICS);
    assert(strstr(ui.advanced_result, "2") != NULL);

    strcpy(ui.advanced_fields[0], "x^2");
    ui.advanced_fields[1][0] = '\0';
    strcpy(ui.advanced_fields[2], "-1");
    strcpy(ui.advanced_fields[3], "1");
    strcpy(ui.advanced_fields[4], "1");
    evaluate(&controller, &ui, CALCULATOR_UI_APP_TABLE);
    assert(strstr(ui.advanced_result, "0:0") != NULL);

    strcpy(ui.advanced_fields[0], "1,0,-1");
    ui.advanced_operation = CALC_RELATION_LESS;
    evaluate(&controller, &ui, CALCULATOR_UI_APP_INEQUALITY);
    assert(strstr(ui.advanced_result, "-1") != NULL);

    strcpy(ui.advanced_fields[0], "1");
    strcpy(ui.advanced_fields[1], "2");
    strcpy(ui.advanced_fields[2], "3");
    strcpy(ui.advanced_fields[3], "4");
    ui.advanced_operation = 0u;
    evaluate(&controller, &ui, CALCULATOR_UI_APP_RATIO);
    assert(strcmp(ui.advanced_result, "2") == 0);
    ui.advanced_operation = 1u;
    evaluate(&controller, &ui, CALCULATOR_UI_APP_RATIO);
    assert(strcmp(ui.advanced_result, "6") == 0);

    /* an+bn linear system: 2x+y=5, x-y=1 -> x=2, y=1. */
    strcpy(ui.advanced_fields[0], "2");
    strcpy(ui.advanced_fields[1], "2,1,5");
    strcpy(ui.advanced_fields[2], "1,-1,1");
    evaluate(&controller, &ui, CALCULATOR_UI_APP_EQUATION);
    assert(strstr(ui.advanced_result, "x=2") != NULL);
    assert(strstr(ui.advanced_result, "y=1") != NULL);

    puts("advanced app tests passed");
    test_memory_keys();
    return 0;
}

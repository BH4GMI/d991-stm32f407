#include "calculator_controller.h"
#include "calculator_formula.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static union { max_align_t alignment; uint8_t bytes[12288]; } numeric_workspace;
static size_t numeric_workspace_size;
static union { max_align_t alignment; uint8_t bytes[2048]; } matrix_bank_workspace;
static size_t matrix_bank_workspace_size;

static void *reject_numeric_workspace(void *context, size_t size,
                                      size_t alignment)
{
    (void)context;
    assert(size == calculator_engine_numeric_job_size());
    assert(alignment == calculator_engine_numeric_job_alignment());
    return NULL;
}

static void *reject_any_workspace(void *context, size_t size,
                                  size_t alignment)
{
    (void)context;
    (void)size;
    (void)alignment;
    return NULL;
}

static void test_workspace_noop_release(void *context, void *memory,
                                        size_t size)
{
    (void)context;
    (void)memory;
    (void)size;
    assert(false);
}

static void *test_workspace_allocate(void *context, size_t size,
                                     size_t alignment)
{
    (void)context;
    assert(size <= sizeof(numeric_workspace.bytes) && alignment != 0u &&
           (alignment & (alignment - 1u)) == 0u);
    if (size == calculator_matrix_bank_context_size_v1() +
                sizeof(calculator_controller_workspace_release_fn) + sizeof(void *)) {
        assert(size <= sizeof(matrix_bank_workspace.bytes) && matrix_bank_workspace_size == 0u);
        matrix_bank_workspace_size = size;
        memset(matrix_bank_workspace.bytes, 0, sizeof(matrix_bank_workspace.bytes));
        return matrix_bank_workspace.bytes;
    }
    assert(numeric_workspace_size == 0u);
    assert((uintptr_t)numeric_workspace.bytes % alignment == 0u);
    numeric_workspace_size = size;
    memset(numeric_workspace.bytes, 0, sizeof(numeric_workspace.bytes));
    return numeric_workspace.bytes;
}

static void test_workspace_release(void *context, void *memory, size_t size)
{
    (void)context;
    if (memory == matrix_bank_workspace.bytes) {
        assert(size == matrix_bank_workspace_size);
        matrix_bank_workspace_size = 0u;
        return;
    }
    assert(memory == numeric_workspace.bytes && size == numeric_workspace_size);
    numeric_workspace_size = 0u;
}

static void *reject_matrix_bank_workspace(void *context, size_t size, size_t alignment)
{
    if (size == calculator_matrix_bank_context_size_v1() +
                sizeof(calculator_controller_workspace_release_fn) + sizeof(void *))
        return NULL;
    return test_workspace_allocate(context, size, alignment);
}

static void enable_test_numeric_workspace(calculator_controller_t *controller)
{
    calculator_controller_set_workspace_allocator(controller,
        test_workspace_allocate, test_workspace_release, NULL);
}

static void evaluate(calculator_controller_t *controller, calculator_ui_t *ui,
                     uint32_t app)
{
    ui->app = app;
    ui->screen = CALCULATOR_UI_SCREEN_ADVANCED;
    ui->pending_action = CALCULATOR_UI_ACTION_ADVANCED_EVALUATE;
    assert(calculator_controller_process(controller) ==
           CALCULATOR_UI_ACTION_ADVANCED_EVALUATE);
    for (unsigned step = 0u; controller->calculus_job_active && step < 8192u;
         ++step) {
        (void)calculator_controller_poll(controller);
    }
    assert(!controller->calculus_job_active);
    assert(controller->numeric_job_context == NULL &&
           controller->numeric_job_context_size == 0u &&
           numeric_workspace_size == 0u);
    if (!ui->advanced_result_valid || ui->error) {
        fprintf(stderr, "advanced app failed: app=%u fields=[%s][%s][%s][%s][%s] error=%s\n",
                (unsigned)app, ui->advanced_fields[0], ui->advanced_fields[1],
                ui->advanced_fields[2], ui->advanced_fields[3],
                ui->advanced_fields[4], ui->message);
    }
    assert(ui->advanced_result_valid && !ui->error);
}

static void press(calculator_ui_t *ui, calculator_controller_t *controller,
                  uint8_t row, uint8_t column)
{
    assert(calculator_ui_handle_matrix_key(ui, row, column));
    (void)calculator_controller_process(controller);
}

static void finish_equation_solve(calculator_controller_t *controller)
{
    unsigned steps = 0u;
    while (controller->solve_job_active && steps < 1024u) {
        (void)calculator_controller_poll(controller);
        ++steps;
    }
    assert(!controller->solve_job_active);
    assert(controller->numeric_job_context == NULL &&
           controller->numeric_job_context_size == 0u &&
           numeric_workspace_size == 0u);
}

static void test_cw_main_calculator_rejects_real_exponent_overflow(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    ui.app = CALCULATOR_UI_APP_CALCULATE;
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    controller.engine.ans = 23.0;
    strcpy(ui.expression, "1E100");
    ui.cursor = (uint16_t)strlen(ui.expression);
    ui.pending_action = CALCULATOR_UI_ACTION_EVALUATE;
    assert(calculator_controller_process(&controller) ==
           CALCULATOR_UI_ACTION_EVALUATE);
    assert(ui.error && controller.engine.ans == 23.0);

    ui.error = false;
    ui.pending_action = CALCULATOR_UI_ACTION_EVALUATE;
    strcpy(ui.expression, "1E99");
    assert(calculator_controller_process(&controller) ==
           CALCULATOR_UI_ACTION_EVALUATE);
    assert(!ui.error && ui.result_valid && controller.engine.ans == 1.0e99);

    ui.pending_action = CALCULATOR_UI_ACTION_EVALUATE;
    strcpy(ui.expression, "9.999999999E99*1.0000000001/1.0000000001");
    ui.cursor = (uint16_t)strlen(ui.expression);
    assert(calculator_controller_process(&controller) ==
           CALCULATOR_UI_ACTION_EVALUATE);
    assert(ui.error && controller.engine.ans == 1.0e99);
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

    /* STO opens the CW variable manager; choose A, then assign Ans. */
    press(&ui, &controller, 4u, 0u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_CATALOG &&
           ui.catalog_kind == 5u);
    press(&ui, &controller, 8u, 4u); /* choose A */
    assert(ui.screen == CALCULATOR_UI_SCREEN_CATALOG &&
           ui.catalog_kind == 7u);
    press(&ui, &controller, 1u, 2u); /* assign */
    press(&ui, &controller, 8u, 4u);
    assert(calculator_engine_get_variable(&controller.engine, 'A', &value) == CALC_OK);
    assert(value == 7.0);

    /* M+ opens the function manager. M remains available in the variable list. */
    press(&ui, &controller, 5u, 4u); /* AC */
    press(&ui, &controller, 7u, 1u); /* 2 */
    press(&ui, &controller, 4u, 5u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_CATALOG &&
           ui.catalog_kind == 6u);
    press(&ui, &controller, 5u, 4u); /* AC = back to catalog root */
    press(&ui, &controller, 5u, 4u); /* AC = back to calculation */
    assert(ui.screen == CALCULATOR_UI_SCREEN_CALCULATE);

    assert(calculator_engine_set_variable(&controller.engine, 'M', 2.0) == CALC_OK);
    /* The AC above already emptied the line, and AC with nothing to clear
       leaves the page, so the variable list is opened from here. */
    press(&ui, &controller, 4u, 0u); /* variable manager */
    for (unsigned index = 0u; index < 8u; ++index)
        press(&ui, &controller, 1u, 2u);
    press(&ui, &controller, 8u, 4u); /* select Z (the M alias) */
    assert(ui.catalog_kind == 7u);
    press(&ui, &controller, 8u, 4u); /* call variable */
    assert(ui.screen == CALCULATOR_UI_SCREEN_CALCULATE &&
           strcmp(ui.expression, "Z") == 0);
    press(&ui, &controller, 8u, 4u); /* evaluate recalled value */
    assert(ui.result_valid && strcmp(ui.result, "2") == 0);

    puts("memory key tests passed");
}

static void test_sto_preserves_displayed_decimal_result(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    calc_decimal_t displayed_decimal;
    double value;

    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    ui.app = CALCULATOR_UI_APP_CALCULATE;
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    strcpy(ui.expression, "1/3");
    ui.cursor = (uint16_t)strlen(ui.expression);
    ui.pending_action = CALCULATOR_UI_ACTION_EVALUATE;
    (void)calculator_controller_process(&controller);
    assert(ui.result_valid && !ui.error && controller.scalar_result_decimal_valid);
    displayed_decimal = controller.scalar_result_decimal;

    /* The displayed result remains the STO source even if Ans changes later. */
    assert(calculator_engine_sync_decimal_ans(&controller.engine, 7.0) == CALC_OK);
    press(&ui, &controller, 4u, 0u); /* STO -> variable manager */
    press(&ui, &controller, 8u, 4u); /* A */
    press(&ui, &controller, 1u, 2u); /* assign */
    press(&ui, &controller, 8u, 4u); /* EXE */

    assert(calculator_engine_get_variable(&controller.engine, 'A', &value) ==
           CALC_OK);
    assert(value == controller.scalar_result_value);
    assert((controller.engine.decimal_valid_mask & (1u << 1)) != 0u);
    assert(memcmp(&controller.engine.decimal_variable[0], &displayed_decimal,
                  sizeof(displayed_decimal)) == 0);

    {
        char variable_text[32];
        ui.number_format = 2u;
        assert(ui.variable_value(ui.variable_value_context, 0u, variable_text,
                                 sizeof(variable_text)));
        assert(strcmp(variable_text, "0.33") == 0);
        assert(memcmp(&controller.engine.decimal_variable[0], &displayed_decimal,
                      sizeof(displayed_decimal)) == 0);
        ui.number_format = 0u;
    }

    strcpy(ui.expression, "A*3");
    ui.cursor = (uint16_t)strlen(ui.expression);
    ui.pending_action = CALCULATOR_UI_ACTION_EVALUATE;
    (void)calculator_controller_process(&controller);
    assert(!ui.error && ui.result_valid && controller.engine.ans == 1.0);
    {
        calculator_engine_t reference;
        double reference_value;
        calculator_engine_init(&reference);
        assert(calculator_engine_eval_real_cw_detailed(&reference, "1/3*3",
            false, 0.0, &reference_value, NULL) == CALC_OK);
        assert((controller.engine.decimal_valid_mask & 1u) != 0u &&
               memcmp(&controller.engine.decimal_ans, &reference.decimal_ans,
                      sizeof(reference.decimal_ans)) == 0);
    }

    ui.expression[0] = '\0';
    ui.calc_variable_index = 0u;
    ui.pending_action = CALCULATOR_UI_ACTION_CALC_VALUE;
    (void)calculator_controller_process(&controller);
    assert((controller.engine.decimal_valid_mask & (1u << 1)) != 0u &&
           memcmp(&controller.engine.decimal_variable[0], &displayed_decimal,
                  sizeof(displayed_decimal)) == 0);

    strcpy(ui.expression, "1/3->B");
    ui.cursor = (uint16_t)strlen(ui.expression);
    ui.pending_action = CALCULATOR_UI_ACTION_EVALUATE;
    (void)calculator_controller_process(&controller);
    assert(!ui.error && ui.result_valid &&
           (controller.engine.decimal_valid_mask & (1u << 2)) != 0u &&
           memcmp(&controller.engine.decimal_variable[1], &displayed_decimal,
                  sizeof(displayed_decimal)) == 0);
}

static void test_cw_home_application_order(void)
{
    static const uint32_t expected[] = {
        CALCULATOR_UI_APP_CALCULATE,
        CALCULATOR_UI_APP_COMPLEX,
        CALCULATOR_UI_APP_BASE_N,
        CALCULATOR_UI_APP_MATRIX,
        CALCULATOR_UI_APP_VECTOR,
        CALCULATOR_UI_APP_STATISTICS,
        CALCULATOR_UI_APP_TABLE,
        CALCULATOR_UI_APP_EQUATION,
        CALCULATOR_UI_APP_INEQUALITY,
        CALCULATOR_UI_APP_RATIO,
    };
    static const char *const names[] = {
        "计算", "复数", "基数", "矩阵", "向量",
        "统计", "表格", "方程/函数", "不等式", "比例",
    };
    calculator_ui_t ui;
    calculator_controller_t controller;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    for (uint32_t item = 0u; item < sizeof(expected) / sizeof(expected[0]);
         ++item) {
        uint8_t key_row = item < 3u ? 7u : item < 6u ? 6u :
                          item < 9u ? 5u : 8u;
        uint8_t key_column = item < 3u ? (uint8_t)item :
                             item < 6u ? (uint8_t)(item - 3u) :
                             item < 9u ? (uint8_t)(item - 6u) : 0u;
        calculator_ui_init(&ui);
        calculator_controller_init(&controller, &ui);
        press(&ui, &controller, 0u, 4u); /* HOME */
        press(&ui, &controller, key_row, key_column);
        assert(ui.menu_index == item && ui.app == expected[item]);
        assert(strcmp(calculator_ui_app_name(&ui, ui.app), names[item]) == 0);
        calculator_controller_deinit(&controller);
    }

    /* The final launcher window must display the last two CW applications,
       including the A/Ratio tile, as the cursor reaches them. */
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    press(&ui, &controller, 0u, 4u); /* HOME */
    for (uint8_t item = 1u; item < 10u; ++item) {
        press(&ui, &controller, 1u, 3u); /* right */
        assert(ui.menu_index == item && ui.menu_page == (item >= 8u ? 1u : 0u));
    }
    press(&ui, &controller, 8u, 4u); /* select A with = */
    assert(ui.app == CALCULATOR_UI_APP_RATIO);

    press(&ui, &controller, 0u, 4u); /* HOME */
    press(&ui, &controller, 7u, 0u); /* 1 */
    press(&ui, &controller, 0u, 4u); /* HOME */
    press(&ui, &controller, 0u, 1u); /* ALPHA */
    press(&ui, &controller, 3u, 0u); /* A */
    assert(ui.app == CALCULATOR_UI_APP_RATIO && ui.menu_page == 1u && !ui.alpha);
    calculator_controller_deinit(&controller);
}

static void evaluate_base_expression(calculator_ui_t *ui,
                                     calculator_controller_t *controller,
                                     unsigned base, const char *expression)
{
    ui->app = CALCULATOR_UI_APP_BASE_N;
    ui->screen = CALCULATOR_UI_SCREEN_CALCULATE;
    ui->base = (uint8_t)base;
    controller->base = base;
    (void)snprintf(ui->expression, sizeof(ui->expression), "%s", expression);
    ui->cursor = (uint16_t)strlen(ui->expression);
    ui->error = false;
    ui->message[0] = '\0';
    ui->result_valid = false;
    ui->pending_action = CALCULATOR_UI_ACTION_EVALUATE;
    assert(calculator_controller_process(controller) ==
           CALCULATOR_UI_ACTION_EVALUATE);
}

static void test_cw_base_n_width_and_integer_rules(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);

    evaluate_base_expression(&ui, &controller, 10u, "1/2");
    assert(ui.result_valid && !ui.error && strcmp(ui.result, "0") == 0);
    evaluate_base_expression(&ui, &controller, 10u, "1.5");
    assert(ui.error && !ui.result_valid);
    evaluate_base_expression(&ui, &controller, 10u, "1E2");
    assert(ui.error && !ui.result_valid);

    evaluate_base_expression(&ui, &controller, 10u, "15*37");
    assert(ui.result_valid && strcmp(ui.result, "555") == 0);
    press(&ui, &controller, 1u, 0u); /* CATALOG: base selector */
    assert(ui.screen == CALCULATOR_UI_SCREEN_CATALOG && ui.catalog_kind == 13u);
    press(&ui, &controller, 1u, 2u);
    press(&ui, &controller, 1u, 2u);
    press(&ui, &controller, 1u, 2u); /* HEX */
    press(&ui, &controller, 8u, 4u);
    assert(ui.result_valid && ui.base == 16u && strcmp(ui.result, "0000022B") == 0);
    press(&ui, &controller, 1u, 0u); /* CATALOG, BIN is first */
    press(&ui, &controller, 8u, 4u);
    assert(ui.result_valid && ui.base == 2u &&
           strcmp(ui.result, "00000000000000000000001000101011") == 0);

    evaluate_base_expression(&ui, &controller, 2u,
        "11111111111111111111111111111111");
    assert(ui.result_valid && !ui.error &&
           strcmp(ui.result, "11111111111111111111111111111111") == 0);
    evaluate_base_expression(&ui, &controller, 8u, "37777777777");
    assert(ui.result_valid && !ui.error && strcmp(ui.result, "37777777777") == 0);
    evaluate_base_expression(&ui, &controller, 16u, "FFFFFFFF");
    assert(ui.result_valid && !ui.error && strcmp(ui.result, "FFFFFFFF") == 0);
    evaluate_base_expression(&ui, &controller, 2u,
        "100000000000000000000000000000000");
    assert(ui.error && !ui.result_valid);
}

static void evaluate_scalar_expression(calculator_ui_t *ui,
                                       calculator_controller_t *controller,
                                       uint32_t app, const char *expression)
{
    ui->app = app;
    ui->screen = CALCULATOR_UI_SCREEN_CALCULATE;
    (void)snprintf(ui->expression, sizeof(ui->expression), "%s", expression);
    ui->cursor = (uint16_t)strlen(ui->expression);
    ui->error = false;
    ui->result_valid = false;
    ui->result_format_mask_valid = false;
    ui->pending_action = CALCULATOR_UI_ACTION_EVALUATE;
    assert(calculator_controller_process(controller) ==
           CALCULATOR_UI_ACTION_EVALUATE);
}

static void test_status_errors_use_message_ids(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    calculator_ui_message_id_t id;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    evaluate_scalar_expression(&ui, &controller, CALCULATOR_UI_APP_CALCULATE,
                               "1/0");
    assert(ui.error && ui.message_id ==
           CALCULATOR_UI_MESSAGE_DIVIDE_BY_ZERO);
    assert(strcmp(ui.message, "除数为零") == 0);
    assert(strcmp(calculator_ui_message_id_text(
        CALCULATOR_UI_MESSAGE_DIVIDE_BY_ZERO, true), "Divide by Zero") == 0);
    calculator_ui_set_english(&ui, true);
    assert(strcmp(calculator_ui_message_id_text(
        (calculator_ui_message_id_t)ui.message_id,
        calculator_ui_is_english(&ui)), "Divide by Zero") == 0);
    for (id = CALCULATOR_UI_MESSAGE_ARGUMENT;
         id <= CALCULATOR_UI_MESSAGE_INCOMPLETE_FORMULA; ++id) {
        assert(calculator_ui_message_id_text(id, false)[0] != '\0');
        assert(calculator_ui_message_id_text(id, true)[0] != '\0');
    }
}

static void test_format_menu_filters_convertibility(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);

    evaluate_scalar_expression(&ui, &controller, CALCULATOR_UI_APP_CALCULATE,
                               "3/2");
    assert(ui.result_format_mask_valid && ui.result_format_mask != 0u);
    ui.catalog_kind = 4u;
    assert(calculator_ui_catalog_visible_count(&ui) == 6u);
    assert(calculator_ui_catalog_item(&ui, 0u) == 0u);
    assert(calculator_ui_catalog_item(&ui, 1u) == 1u);
    assert(calculator_ui_catalog_item(&ui, 2u) == 2u);
    assert(calculator_ui_catalog_item(&ui, 3u) == 3u);
    assert(calculator_ui_catalog_item(&ui, 4u) == 8u);
    assert(calculator_ui_catalog_item(&ui, 5u) == 4u);
    ui.catalog_kind = 0u;
    ui.shift = false;
    assert(calculator_ui_handle_matrix_key(&ui, 0u, 0u));
    assert(calculator_ui_handle_matrix_key(&ui, 4u, 4u));
    assert(ui.screen == CALCULATOR_UI_SCREEN_CATALOG &&
           ui.catalog_kind == 4u &&
           calculator_ui_catalog_visible_count(&ui) == 6u);
    assert(calculator_ui_handle_matrix_key(&ui, 6u, 0u)); /* item 4: mixed fraction */
    assert(calculator_controller_process(&controller) ==
           CALCULATOR_UI_ACTION_FORMAT_RESULT);
    assert(ui.result_valid && !ui.error && strstr(ui.result, "1") != NULL);

    evaluate_scalar_expression(&ui, &controller, CALCULATOR_UI_APP_CALCULATE,
                               "360");
    ui.catalog_kind = 4u;
    assert(calculator_ui_catalog_visible_count(&ui) == 7u);
    assert(calculator_ui_catalog_item(&ui, 2u) == 5u);

    calculator_ui_set_complex_polar(&ui, true);
    controller.complex_polar_output = true;
    evaluate_scalar_expression(&ui, &controller, CALCULATOR_UI_APP_COMPLEX,
                               "1+2i");
    assert(strchr(ui.result, '<') != NULL);
    ui.catalog_kind = 4u;
    assert(calculator_ui_catalog_visible_count(&ui) == 2u);
    assert(calculator_ui_catalog_item(&ui, 0u) == 6u);
    assert(calculator_ui_catalog_item(&ui, 1u) == 7u);
    ui.catalog_kind = 0u;
    ui.shift = false;
    assert(calculator_ui_handle_matrix_key(&ui, 0u, 0u));
    assert(calculator_ui_handle_matrix_key(&ui, 4u, 4u));
    assert(ui.catalog_kind == 4u &&
           calculator_ui_catalog_visible_count(&ui) == 2u);
    assert(calculator_ui_handle_matrix_key(&ui, 7u, 0u)); /* one-time a+bi */
    assert(calculator_controller_process(&controller) ==
           CALCULATOR_UI_ACTION_FORMAT_RESULT);
    assert(controller.complex_polar_output &&
           calculator_ui_complex_polar(&ui) && strchr(ui.result, '<') == NULL);
    ui.catalog_kind = 0u;
    assert(calculator_ui_handle_matrix_key(&ui, 0u, 0u));
    assert(calculator_ui_handle_matrix_key(&ui, 4u, 4u));
    assert(calculator_ui_handle_matrix_key(&ui, 7u, 1u));
    assert(calculator_controller_process(&controller) ==
           CALCULATOR_UI_ACTION_FORMAT_RESULT);
    assert(controller.complex_polar_output &&
           calculator_ui_complex_polar(&ui) && strchr(ui.result, '<') != NULL);

    ui.base = 16u;
    controller.base = 16u;
    evaluate_scalar_expression(&ui, &controller, CALCULATOR_UI_APP_BASE_N,
                               "FFFFFFFF");
    assert(ui.result_format_mask_valid && ui.result_format_mask == 0u);
    ui.shift = false;
    assert(calculator_ui_handle_matrix_key(&ui, 0u, 0u));
    assert(calculator_ui_handle_matrix_key(&ui, 4u, 4u));
    assert(ui.screen == CALCULATOR_UI_SCREEN_CALCULATE);

    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    ui.number_format = 2u;
    evaluate_scalar_expression(&ui, &controller, CALCULATOR_UI_APP_CALCULATE,
                               "1.005");
    assert(ui.result_valid && strcmp(ui.result, "1.00") == 0 &&
           controller.scalar_result_decimal_valid);
    ui.catalog_return_screen = CALCULATOR_UI_SCREEN_CALCULATE;
    ui.format_selection = 1u;
    ui.result_format_mask_valid = true;
    ui.result_format_mask = (uint16_t)(1u << 1);
    ui.pending_action = CALCULATOR_UI_ACTION_FORMAT_RESULT;
    assert(calculator_controller_process(&controller) ==
           CALCULATOR_UI_ACTION_FORMAT_RESULT);
    assert(ui.result_valid && strcmp(ui.result, "1.01") == 0 &&
           controller.engine.ans == 1.005);
}

static void test_multiarg_slot_right_navigation(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    /* SHIFT+Pol 插入双槽模板；右键应跳到第二参，而不是把数字并入第一参
       （回归：select_group_transition 曾停在逗号上导致 Pol(34 语法错误）。 */
    press(&ui, &controller, 0u, 0u); /* SHIFT */
    press(&ui, &controller, 7u, 3u); /* Pol( */
    press(&ui, &controller, 7u, 2u); /* 3 */
    press(&ui, &controller, 1u, 3u); /* RIGHT -> 第二参 */
    press(&ui, &controller, 6u, 0u); /* 4 */
    press(&ui, &controller, 8u, 4u); /* EXE */
    assert(ui.result_valid && !ui.error);
    assert(strstr(ui.result, "r=5") != NULL);
    assert(strstr(ui.result, "53.13") != NULL);
}

static void test_catalog_function_inserts_slots(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    /* 目录 OPTN→函数→角度/坐标转换→Pol 应建双槽模板（差异#4b：曾插裸 Pol( 无槽）。 */
    press(&ui, &controller, 1u, 0u); /* OPTN */
    press(&ui, &controller, 7u, 0u); /* 1 函数 */
    press(&ui, &controller, 1u, 2u); /* DOWN */
    press(&ui, &controller, 1u, 2u); /* DOWN */
    press(&ui, &controller, 1u, 2u); /* DOWN -> 角度/坐标转换 */
    press(&ui, &controller, 8u, 4u); /* EXE 进入 */
    press(&ui, &controller, 8u, 4u); /* EXE 选 Pol */
    assert(strchr(ui.expression, CALCULATOR_FORMULA_GROUP_OPEN) != NULL);
    press(&ui, &controller, 7u, 2u); /* 3 */
    press(&ui, &controller, 1u, 3u); /* RIGHT -> 第二参 */
    press(&ui, &controller, 6u, 0u); /* 4 */
    press(&ui, &controller, 8u, 4u); /* EXE */
    assert(ui.result_valid && !ui.error);
    assert(strstr(ui.result, "r=5") != NULL);
}

static void test_cw_reset_workflow(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    const double matrix_values[4] = {1.0, 2.0, 3.0, 4.0};
    calc_decimal_t vector_values[3];
    calc_decimal_t retained_vector_value;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    ui.contrast = 37u;
    calculator_ui_set_english(&ui, true);
    calculator_ui_set_complex_polar(&ui, true);
    controller.complex_polar_output = true;
    controller.engine.angle = CALC_ANGLE_RAD;
    controller.engine.display_settings.number_format = 3u;
    controller.engine.ans = 42.0;
    controller.engine.complex_ans.real = 4.0;
    controller.engine.complex_ans.imag = 2.0;
    controller.engine.variable[0] = 7.0;
    controller.engine.extra_variable[2] = 9.0;
    assert(calculator_engine_eval_simple_cw_decimal(&controller.engine,
        "1/3", &vector_values[0]) == CALC_OK);
    assert(calculator_engine_eval_simple_cw_decimal(&controller.engine,
        "2", &vector_values[1]) == CALC_OK);
    assert(calculator_engine_eval_simple_cw_decimal(&controller.engine,
        "0", &vector_values[2]) == CALC_OK);
    assert(calculator_engine_sync_vector_decimal_cw_v1(&controller.engine,
        0u, 2u, vector_values) == CALC_OK);
    controller.engine.vector_ans = controller.engine.vector[0];
    memcpy(controller.engine.decimal_vector_ans, vector_values,
           sizeof(vector_values));
    controller.engine.decimal_vector_ans_valid = true;
    assert(calculator_matrix_set(&controller.engine.matrix[0], 2u, 2u,
                                 matrix_values) == CALC_OK);
    controller.engine.statistics.count = 1u;
    controller.engine.statistics.x[0] = 5.0;
    controller.engine.statistics.frequency[0] = 1u;
    strcpy(controller.functions[0], "x^2");
    ui.history_count = 3u;
    ui.screen = CALCULATOR_UI_SCREEN_SETUP;
    ui.setup_index = CALCULATOR_UI_SETUP_RESET_INDEX;

    press(&ui, &controller, 8u, 4u); /* open reset options */
    assert(ui.screen == CALCULATOR_UI_SCREEN_RESET);
    press(&ui, &controller, 8u, 4u); /* first confirmation */
    assert(ui.storage_confirm && ui.pending_action == CALCULATOR_UI_ACTION_NONE);
    press(&ui, &controller, 8u, 4u); /* Settings & Data */
    assert(ui.screen == CALCULATOR_UI_SCREEN_MENU);
    assert(ui.pending_action == CALCULATOR_UI_ACTION_NONE);
    assert(controller.engine.variable[0] == 7.0);
    assert(controller.engine.extra_variable[2] == 9.0);
    assert(controller.engine.ans == 42.0);
    assert(controller.engine.complex_ans.real == 4.0 &&
           controller.engine.complex_ans.imag == 2.0);
    assert(controller.engine.angle == CALC_ANGLE_DEG);
    assert(controller.engine.display_settings.number_format == 0u);
    assert(controller.engine.matrix[0].rows == 0u);
    assert(controller.engine.vector[0].dimension == 0u &&
           controller.engine.vector_ans.dimension == 0u &&
           controller.engine.decimal_vector_valid_mask == 0u &&
           !controller.engine.decimal_vector_ans_valid);
    assert(controller.engine.statistics.count == 0u);
    assert(controller.functions[0][0] == '\0');
    assert(ui.history_count == 0u && ui.contrast == 37u &&
           calculator_ui_is_english(&ui) &&
           !calculator_ui_complex_polar(&ui) && !controller.complex_polar_output &&
           (controller.engine.display_settings.flags &
            CALC_DISPLAY_FLAG_ENGLISH) != 0u);

    assert(calculator_matrix_set(&controller.engine.matrix[1], 2u, 2u,
                                 matrix_values) == CALC_OK);
    assert(calculator_engine_eval_simple_cw_decimal(&controller.engine,
        "2/3", &vector_values[0]) == CALC_OK);
    assert(calculator_engine_sync_vector_decimal_cw_v1(&controller.engine,
        1u, 2u, vector_values) == CALC_OK);
    calculator_ui_set_complex_polar(&ui, true);
    controller.complex_polar_output = true;
    ui.screen = CALCULATOR_UI_SCREEN_RESET;
    ui.storage_index = 1u;
    press(&ui, &controller, 8u, 4u);
    press(&ui, &controller, 8u, 4u);
    assert(controller.engine.variable[0] == 0.0);
    assert(controller.engine.extra_variable[2] == 0.0);
    assert(controller.engine.ans == 0.0);
    assert(controller.engine.matrix[1].rows == 2u); /* memory reset leaves app data */
    assert(controller.engine.vector[1].dimension == 2u &&
           (controller.engine.decimal_vector_valid_mask & 2u) != 0u);
    assert(calculator_engine_get_vector_component_decimal_cw_v1(
        &controller.engine, 1u, 0u, &retained_vector_value) == CALC_OK);
    assert(memcmp(&retained_vector_value, &vector_values[0],
                  sizeof(retained_vector_value)) == 0);
    assert(ui.screen == CALCULATOR_UI_SCREEN_MENU &&
           calculator_ui_is_english(&ui) &&
           calculator_ui_complex_polar(&ui) && controller.complex_polar_output);

    controller.engine.variable[0] = 11.0;
    controller.engine.ans = 13.0;
    calculator_ui_set_complex_polar(&ui, true);
    controller.complex_polar_output = true;
    assert(calculator_matrix_set(&controller.engine.matrix[0], 2u, 2u,
                                 matrix_values) == CALC_OK);
    ui.screen = CALCULATOR_UI_SCREEN_RESET;
    ui.storage_index = 2u;
    press(&ui, &controller, 8u, 4u);
    press(&ui, &controller, 8u, 4u);
    assert(controller.engine.variable[0] == 0.0 && controller.engine.ans == 0.0);
    assert(controller.engine.matrix[0].rows == 0u);
    assert(controller.engine.vector[1].dimension == 0u &&
           controller.engine.decimal_vector_valid_mask == 0u);
    assert(controller.engine.angle == CALC_ANGLE_DEG);
    assert(ui.screen == CALCULATOR_UI_SCREEN_MENU && ui.contrast == 37u &&
           calculator_ui_is_english(&ui) && !calculator_ui_complex_polar(&ui) &&
           !controller.complex_polar_output);
}

static void test_cw_history_scope_and_clear_rules(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;

    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);

    ui.app = CALCULATOR_UI_APP_MATRIX;
    strcpy(ui.expression, "MatA+MatB");
    calculator_ui_store_replay(&ui);
    assert(ui.history_count == 0u && !ui.replay_valid);

    ui.app = CALCULATOR_UI_APP_CALCULATE;
    strcpy(ui.expression, "2+2");
    calculator_ui_store_replay(&ui);
    calculator_ui_set_result(&ui, "4");
    assert(ui.history_count == 1u && ui.replay_valid &&
           ui.history_result_valid[0] && strcmp(ui.history_result[0], "4") == 0);

    {
        char variable_value[CALCULATOR_UI_MATRIX_CELL_CAPACITY];
        assert(calculator_engine_set_variable(&controller.engine, 'A', 5.0) ==
               CALC_OK);
        ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
        calculator_ui_open_catalog(&ui, 5u);
        (void)calculator_controller_process(&controller);
        assert(ui.variable_value != NULL &&
               ui.variable_value(ui.variable_value_context, 0u, variable_value,
                                 sizeof(variable_value)) &&
               strcmp(variable_value, "5") == 0);
        assert(ui.history_count == 1u && ui.history_result_valid[0] &&
               strcmp(ui.history_result[0], "4") == 0);
    }

    strcpy(ui.expression, "3+3");
    calculator_ui_store_replay(&ui);
    calculator_ui_set_result(&ui, "6");
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    press(&ui, &controller, 0u, 3u); /* up: previous completed calculation */
    assert(ui.history_position == 2u && strcmp(ui.expression, "2+2") == 0 &&
           ui.result_valid && strcmp(ui.result, "4") == 0);
    press(&ui, &controller, 1u, 2u); /* down: restore current calculation */
    assert(ui.history_position == 0u && strcmp(ui.expression, "3+3") == 0 &&
           ui.result_valid && strcmp(ui.result, "6") == 0);

    /* When a result is shown, history navigation takes precedence over the
       fraction-slot cursor movement used while editing an expression. */
    strcpy(ui.expression, CALCULATOR_FORMULA_FRACTION_TEMPLATE);
    ui.cursor = 1u;
    calculator_ui_store_replay(&ui);
    calculator_ui_set_result(&ui, "1/2");
    press(&ui, &controller, 0u, 3u);
    assert(ui.history_position == 2u && strcmp(ui.expression, "3+3") == 0 &&
           ui.result_valid && strcmp(ui.result, "6") == 0);

    /* HOME clears history, even when it returns from a nested page. */
    press(&ui, &controller, 0u, 4u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_MENU &&
           ui.history_count == 0u && !ui.replay_valid &&
           !ui.history_draft_valid);

    /* Changing Input/Output also clears the saved calculations. */
    ui.screen = CALCULATOR_UI_SCREEN_SETUP_DETAIL;
    ui.setup_index = 0u;
    strcpy(ui.expression, "3+3");
    calculator_ui_store_replay(&ui);
    assert(ui.history_count == 1u);
    press(&ui, &controller, 0u, 2u); /* left: previous Input/Output choice */
    assert(ui.history_count == 0u && !ui.replay_valid);
    calculator_controller_deinit(&controller);
}

static void test_cw_verification_app_state_and_menu_filter(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);

    /* The manual permits f/g definitions in Table, but excludes Equation,
       Inequality, Base-N, and Ratio; direct category opens follow the same rule. */
    {
        static const uint8_t f_g_apps[] = {
            CALCULATOR_UI_APP_CALCULATE, CALCULATOR_UI_APP_STATISTICS,
            CALCULATOR_UI_APP_TABLE, CALCULATOR_UI_APP_COMPLEX,
            CALCULATOR_UI_APP_MATRIX, CALCULATOR_UI_APP_VECTOR
        };
        for (size_t app_index = 0u;
             app_index < sizeof(f_g_apps) / sizeof(f_g_apps[0]); ++app_index) {
            bool found_f_g = false;
            ui.app = f_g_apps[app_index];
            ui.catalog_kind = 0u;
            for (uint8_t position = 0u;
                 position < calculator_ui_catalog_visible_count(&ui); ++position)
                if (calculator_ui_catalog_item(&ui, position) == 5u)
                    found_f_g = true;
            assert(found_f_g);
        }
    }
    ui.app = CALCULATOR_UI_APP_TABLE;
    ui.catalog_kind = 0u;
    assert(calculator_ui_catalog_item(&ui, 4u) == 5u);
    assert(calculator_ui_catalog_visible_count(&ui) == 8u);
    ui.app = CALCULATOR_UI_APP_EQUATION;
    assert(calculator_ui_catalog_visible_count(&ui) == 7u);
    for (uint8_t position = 0u;
         position < calculator_ui_catalog_visible_count(&ui); ++position)
        assert(calculator_ui_catalog_item(&ui, position) != 5u);
    ui.catalog_kind = 6u;
    assert(calculator_ui_catalog_visible_count(&ui) == 0u);
    ui.app = CALCULATOR_UI_APP_INEQUALITY;
    ui.catalog_kind = 0u;
    assert(calculator_ui_catalog_visible_count(&ui) == 6u);
    ui.catalog_kind = 6u;
    assert(calculator_ui_catalog_visible_count(&ui) == 0u);
    ui.app = CALCULATOR_UI_APP_RATIO;
    ui.catalog_kind = 0u;
    assert(calculator_ui_catalog_visible_count(&ui) == 6u);
    ui.catalog_kind = 6u;
    assert(calculator_ui_catalog_visible_count(&ui) == 0u);
    ui.app = CALCULATOR_UI_APP_CALCULATE;

    ui.app = CALCULATOR_UI_APP_CALCULATE;
    ui.catalog_kind = 0u;
    assert(calculator_ui_catalog_visible_count(&ui) == 8u);
    assert(calculator_ui_catalog_item(&ui, 6u) == 7u &&
           calculator_ui_catalog_item(&ui, 7u) == 8u);
    ui.result_valid = true;
    assert(calculator_ui_catalog_visible_count(&ui) == 9u &&
           calculator_ui_catalog_item(&ui, 7u) == 7u);
    ui.result_format_mask_valid = true;
    ui.result_format_mask = 0u;
    assert(calculator_ui_catalog_visible_count(&ui) == 8u);
    ui.result_format_mask = 1u;
    assert(calculator_ui_catalog_visible_count(&ui) == 9u);
    ui.result_valid = false;
    ui.result_format_mask_valid = false;
    ui.catalog_kind = 12u;
    ui.undo_valid = true;
    assert(calculator_ui_catalog_visible_count(&ui) == 3u);

    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    calculator_ui_open_catalog(&ui, 12u);
    press(&ui, &controller, 1u, 2u); /* select verify toggle */
    press(&ui, &controller, 8u, 4u);
    assert(ui.verify_enabled &&
           calculator_ui_verification_state(&ui, CALCULATOR_UI_APP_CALCULATE));

    /* HOME and another app suspend the first app's mode; returning restores it. */
    press(&ui, &controller, 0u, 4u);
    press(&ui, &controller, 7u, 1u); /* 2: Complex */
    assert(ui.app == CALCULATOR_UI_APP_COMPLEX && !ui.verify_enabled);
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    calculator_ui_open_catalog(&ui, 12u);
    press(&ui, &controller, 1u, 2u);
    press(&ui, &controller, 8u, 4u);
    assert(ui.verify_enabled &&
           calculator_ui_verification_state(&ui, CALCULATOR_UI_APP_COMPLEX));

    press(&ui, &controller, 0u, 4u);
    ui.menu_index = 0u;
    press(&ui, &controller, 8u, 4u);
    assert(ui.app == CALCULATOR_UI_APP_CALCULATE && ui.verify_enabled);

    /* Base-N omits verification from both the catalog and tools list. */
    press(&ui, &controller, 0u, 4u);
    press(&ui, &controller, 7u, 2u); /* 3: Base-N */
    assert(ui.app == CALCULATOR_UI_APP_BASE_N && !ui.verify_enabled);
    ui.catalog_kind = 0u;
    assert(calculator_ui_catalog_visible_count(&ui) == 0u);
    ui.catalog_kind = 15u;
    assert(calculator_ui_catalog_visible_count(&ui) == 0u);
    ui.catalog_kind = 2u;
    assert(calculator_ui_catalog_visible_count(&ui) == 0u);
    ui.catalog_kind = 3u;
    assert(calculator_ui_catalog_visible_count(&ui) == 0u);
    ui.catalog_kind = 21u;
    assert(calculator_ui_catalog_visible_count(&ui) == 0u);
    ui.catalog_kind = 13u;
    assert(calculator_ui_catalog_visible_count(&ui) == 6u);
    ui.catalog_kind = 12u;
    assert(calculator_ui_catalog_visible_count(&ui) == 0u);
    ui.catalog_kind = 9u;
    assert(calculator_ui_catalog_visible_count(&ui) == 0u);
    calculator_controller_deinit(&controller);
}

static void evaluate_verification(calculator_ui_t *ui,
                                 calculator_controller_t *controller,
                                 uint32_t app, const char *expression)
{
    ui->app = app;
    ui->verify_enabled = true;
    ui->screen = CALCULATOR_UI_SCREEN_CALCULATE;
    (void)snprintf(ui->expression, sizeof(ui->expression), "%s", expression);
    ui->cursor = (uint16_t)strlen(ui->expression);
    ui->error = false;
    ui->result_valid = false;
    ui->result_format_mask_valid = false;
    ui->pending_action = CALCULATOR_UI_ACTION_EVALUATE;
    assert(calculator_controller_process(controller) ==
           CALCULATOR_UI_ACTION_EVALUATE);
}

static void test_cw_verification_calculation_semantics(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;

    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    evaluate_verification(&ui, &controller, CALCULATOR_UI_APP_CALCULATE,
                          "2+2=4");
    assert(ui.result_valid && !ui.error && strcmp(ui.result, "True") == 0 &&
           ui.result_format_mask_valid && ui.result_format_mask == 0u);
    assert(controller.engine.ans == 1.0);

    evaluate_verification(&ui, &controller, CALCULATOR_UI_APP_CALCULATE,
                          "2+2<4");
    assert(ui.result_valid && strcmp(ui.result, "False") == 0 &&
           controller.engine.ans == 0.0);

    evaluate_verification(&ui, &controller, CALCULATOR_UI_APP_CALCULATE, "2+2");
    assert(ui.error && !ui.result_valid);

    evaluate_verification(&ui, &controller, CALCULATOR_UI_APP_COMPLEX,
                          "i*i=-1");
    assert(ui.result_valid && !ui.error && strcmp(ui.result, "True") == 0 &&
           controller.engine.ans == 1.0);

    evaluate_verification(&ui, &controller, CALCULATOR_UI_APP_COMPLEX,
                          "i>0");
    assert(ui.error && !ui.result_valid);

    ui.app = CALCULATOR_UI_APP_CALCULATE;
    ui.verify_enabled = true;
    strcpy(ui.expression, "2+2=4");
    ui.cursor = (uint16_t)strlen(ui.expression);
    calculator_ui_set_result(&ui, "True");
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    calculator_ui_open_catalog(&ui, 9u);
    ui.catalog_index = 4u; /* < */
    assert(calculator_ui_handle_matrix_key(&ui, 8u, 4u));
    (void)calculator_controller_process(&controller);
    assert(!ui.result_valid && strcmp(ui.expression, "4<") == 0 &&
           ui.cursor == 2u);
}

static void test_cw_function_table_verification_cells(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    strcpy(ui.advanced_fields[0], "x^2");
    strcpy(ui.advanced_fields[2], "-1");
    strcpy(ui.advanced_fields[3], "1");
    strcpy(ui.advanced_fields[4], "1");
    ui.table_type = 0u;
    evaluate(&controller, &ui, CALCULATOR_UI_APP_TABLE);
    assert(ui.table_count == 3u && ui.advanced_result_valid);

    press(&ui, &controller, 1u, 1u); /* open table tools */
    press(&ui, &controller, 1u, 3u); /* page two */
    press(&ui, &controller, 7u, 2u); /* item three: verification */
    assert(ui.verify_enabled);
    assert(ui.advanced_result_valid && ui.table_verify_valid_mask == 0u);

    ui.table_row = 0u; /* x = -1 */
    ui.format_selection = 1u; /* f(x) cell */
    press(&ui, &controller, 7u, 0u); /* type 1 into f(x) */
    assert(ui.table_cell_editing && strcmp(ui.table_cell_input, "1") == 0);
    press(&ui, &controller, 8u, 4u); /* verify */
    assert(ui.table_tools_page == 2u && ui.result_valid &&
           strcmp(ui.result, "True") == 0 && ui.table_verify_valid_mask == 1u);
    press(&ui, &controller, 8u, 4u); /* continue to next table cell */
    assert(ui.table_tools_page == 0u);
    assert(ui.format_selection == 1u);
    assert(ui.table_row == 1u);

    press(&ui, &controller, 7u, 1u); /* wrong answer 2 for x = 0 */
    press(&ui, &controller, 8u, 4u);
    assert(ui.table_tools_page == 2u && ui.result_valid &&
           strcmp(ui.result, "False") == 0 && ui.table_verify_valid_mask == 1u);
    press(&ui, &controller, 8u, 4u); /* wrong answer stays on the same cell */
    assert(ui.table_tools_page == 0u);
    assert(ui.format_selection == 1u);
    assert(ui.table_row == 1u);

    press(&ui, &controller, 1u, 1u); /* table tools */
    press(&ui, &controller, 1u, 3u); /* page two */
    press(&ui, &controller, 7u, 0u); /* delete f/g answers only */
    assert(ui.verify_enabled && ui.table_count == 3u &&
           ui.table_verify_valid_mask == 0u);

    ui.verify_enabled = false;
    ui.pending_action = CALCULATOR_UI_ACTION_TABLE_VERIFY_CHANGED;
    assert(calculator_controller_process(&controller) ==
           CALCULATOR_UI_ACTION_TABLE_VERIFY_CHANGED);
    assert(!ui.verify_enabled && ui.table_verify_valid_mask == 0u &&
           ui.advanced_result_valid && !ui.error);
}

static void test_cw_equation_verification_workflows(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);

    ui.app = CALCULATOR_UI_APP_EQUATION;
    ui.verify_enabled = true;
    ui.screen = CALCULATOR_UI_SCREEN_ADVANCED;
    strcpy(ui.advanced_fields[0], "2");
    strcpy(ui.advanced_fields[1], "2,1,5");
    strcpy(ui.advanced_fields[2], "1,-1,1");
    ui.pending_action = CALCULATOR_UI_ACTION_ADVANCED_EVALUATE;
    assert(calculator_controller_process(&controller) ==
           CALCULATOR_UI_ACTION_ADVANCED_EVALUATE);
    assert(ui.screen == CALCULATOR_UI_SCREEN_ADVANCED_RESULT &&
           ui.table_tools_page == CALCULATOR_UI_EQ_VERIFY_SYSTEM_MENU);

    ui.format_selection = 0u; /* input x and y */
    press(&ui, &controller, 8u, 4u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_ADVANCED &&
           ui.table_tools_page == CALCULATOR_UI_EQ_VERIFY_SYSTEM_INPUT);
    strcpy(ui.advanced_fields[3], "2");
    strcpy(ui.advanced_fields[4], "1");
    ui.pending_action = CALCULATOR_UI_ACTION_ADVANCED_EVALUATE;
    assert(calculator_controller_process(&controller) ==
           CALCULATOR_UI_ACTION_ADVANCED_EVALUATE);
    assert(ui.screen == CALCULATOR_UI_SCREEN_ADVANCED_RESULT &&
           strcmp(ui.result, "True") == 0);
    press(&ui, &controller, 8u, 4u);
    assert(ui.table_tools_page == CALCULATOR_UI_EQ_VERIFY_ANSWER &&
           strstr(ui.advanced_result, "x=2") != NULL);
    press(&ui, &controller, 8u, 4u); /* confirm and show the solved system */
    assert(ui.screen == CALCULATOR_UI_SCREEN_ADVANCED_RESULT &&
           ui.table_tools_page == CALCULATOR_UI_EQ_VERIFY_NONE);

    /* A contradictory two-equation system verifies the [无解] answer. */
    strcpy(ui.advanced_fields[1], "1,1,1");
    strcpy(ui.advanced_fields[2], "2,2,3");
    ui.pending_action = CALCULATOR_UI_ACTION_ADVANCED_EVALUATE;
    assert(calculator_controller_process(&controller) ==
           CALCULATOR_UI_ACTION_ADVANCED_EVALUATE);
    ui.format_selection = 1u;
    press(&ui, &controller, 8u, 4u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_ADVANCED_RESULT &&
           strcmp(ui.result, "True") == 0);
    press(&ui, &controller, 8u, 4u);
    assert(ui.table_tools_page == CALCULATOR_UI_EQ_VERIFY_ANSWER &&
           strcmp(ui.advanced_result, "无解") == 0);
    press(&ui, &controller, 5u, 4u); /* return to the equation screen */

    strcpy(ui.advanced_fields[1], "1,1,1");
    strcpy(ui.advanced_fields[2], "2,2,2");
    ui.table_tools_page = CALCULATOR_UI_EQ_VERIFY_NONE;
    ui.pending_action = CALCULATOR_UI_ACTION_ADVANCED_EVALUATE;
    assert(calculator_controller_process(&controller) ==
           CALCULATOR_UI_ACTION_ADVANCED_EVALUATE);
    ui.format_selection = 2u; /* infinitely many solutions */
    press(&ui, &controller, 8u, 4u);
    assert(ui.result_valid && strcmp(ui.result, "True") == 0);
    press(&ui, &controller, 8u, 4u);
    assert(ui.table_tools_page == CALCULATOR_UI_EQ_VERIFY_ANSWER &&
           strcmp(ui.advanced_result, "无数解") == 0);
    press(&ui, &controller, 5u, 4u);

    /* Quadratic roots are checked against the submitted answer count/values. */
    ui.table_tools_page = CALCULATOR_UI_EQ_VERIFY_NONE;
    ui.advanced_operation = 1u;
    strcpy(ui.advanced_fields[1], "1,-3,2");
    ui.pending_action = CALCULATOR_UI_ACTION_ADVANCED_EVALUATE;
    assert(calculator_controller_process(&controller) ==
           CALCULATOR_UI_ACTION_ADVANCED_EVALUATE);
    assert(ui.table_tools_page == CALCULATOR_UI_EQ_VERIFY_POLY_MENU);
    ui.format_selection = 0u; /* roots */
    press(&ui, &controller, 8u, 4u);
    assert(ui.table_tools_page == CALCULATOR_UI_EQ_VERIFY_POLY_ROOT_COUNT);
    ui.format_selection = 2u;
    press(&ui, &controller, 8u, 4u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_ADVANCED &&
           ui.table_tools_page == CALCULATOR_UI_EQ_VERIFY_POLY_ROOTS);
    strcpy(ui.advanced_fields[2], "1");
    strcpy(ui.advanced_fields[3], "2");
    ui.pending_action = CALCULATOR_UI_ACTION_ADVANCED_EVALUATE;
    assert(calculator_controller_process(&controller) ==
           CALCULATOR_UI_ACTION_ADVANCED_EVALUATE);
    assert(ui.screen == CALCULATOR_UI_SCREEN_ADVANCED_RESULT &&
           strcmp(ui.result, "True") == 0);
    press(&ui, &controller, 8u, 4u);
    assert(ui.table_tools_page == CALCULATOR_UI_EQ_VERIFY_ANSWER &&
           strstr(ui.advanced_result, "x1=1") != NULL);
    press(&ui, &controller, 5u, 4u);

    /* The vertex answer must identify the minimum of an upward parabola. */
    ui.table_tools_page = CALCULATOR_UI_EQ_VERIFY_NONE;
    ui.pending_action = CALCULATOR_UI_ACTION_ADVANCED_EVALUATE;
    assert(calculator_controller_process(&controller) ==
           CALCULATOR_UI_ACTION_ADVANCED_EVALUATE);
    ui.format_selection = 2u; /* minimum */
    press(&ui, &controller, 8u, 4u);
    strcpy(ui.advanced_fields[2], "1.5");
    strcpy(ui.advanced_fields[3], "-0.25");
    ui.pending_action = CALCULATOR_UI_ACTION_ADVANCED_EVALUATE;
    assert(calculator_controller_process(&controller) ==
           CALCULATOR_UI_ACTION_ADVANCED_EVALUATE);
    assert(ui.result_valid && strcmp(ui.result, "True") == 0);
}

static void test_language_setting_and_persistence(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    ui.screen = CALCULATOR_UI_SCREEN_SETUP_ROOT;
    ui.setup_root_index = 1u;
    press(&ui, &controller, 8u, 4u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_SETUP &&
           calculator_ui_setup_item_count(&ui) == 5u &&
           calculator_ui_setup_setting_index(&ui, 1u) ==
               CALCULATOR_UI_SETUP_LANGUAGE_INDEX);
    press(&ui, &controller, 1u, 2u);
    press(&ui, &controller, 8u, 4u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_SETUP_DETAIL &&
           !calculator_ui_is_english(&ui));
    press(&ui, &controller, 0u, 3u); /* select English */
    press(&ui, &controller, 8u, 4u); /* apply selected language */
    assert(calculator_ui_is_english(&ui) &&
           (controller.engine.display_settings.flags &
            CALC_DISPLAY_FLAG_ENGLISH) != 0u);
    calculator_ui_set_english(&ui, false);
    calculator_controller_restore_display_settings(&controller);
    assert(calculator_ui_is_english(&ui));
}

static void test_complex_result_setting_persistence(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    ui.setup_group = CALCULATOR_UI_SETUP_GROUP_CALC;
    ui.screen = CALCULATOR_UI_SCREEN_SETUP;
    ui.setup_index = 5u; /* official calc settings order: Complex Result */
    assert(calculator_ui_setup_item_count(&ui) == 8u &&
           calculator_ui_setup_setting_index(&ui, ui.setup_index) ==
               CALCULATOR_UI_SETUP_COMPLEX_RESULT_INDEX);
    press(&ui, &controller, 8u, 4u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_SETUP_DETAIL &&
           !calculator_ui_complex_polar(&ui));
    press(&ui, &controller, 1u, 2u); /* select r angle theta */
    press(&ui, &controller, 8u, 4u); /* apply selected format */
    assert(calculator_ui_complex_polar(&ui) && controller.complex_polar_output &&
           (controller.engine.display_settings.output &
            CALC_DISPLAY_OUTPUT_COMPLEX_POLAR) != 0u);
    calculator_ui_set_complex_polar(&ui, false);
    controller.complex_polar_output = false;
    calculator_controller_restore_display_settings(&controller);
    assert(calculator_ui_complex_polar(&ui) && controller.complex_polar_output &&
           ui.output == CALCULATOR_UI_OUTPUT_MATH);
}

static void test_complex_app_real_decimal_answer_is_not_rewritten(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    calc_decimal_t expected;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    assert(calculator_engine_eval_simple_cw_decimal(&controller.engine,
        "1/3", &expected) == CALC_OK);
    ui.app = CALCULATOR_UI_APP_COMPLEX;
    ui.pending_action = CALCULATOR_UI_ACTION_APP_CHANGED;
    (void)calculator_controller_process(&controller);
    strcpy(ui.expression, "1/3");
    ui.cursor = (uint16_t)strlen(ui.expression);
    press(&ui, &controller, 8u, 4u);
    assert(ui.result_valid && controller.engine.complex_ans.imag == 0.0);
    assert(controller.engine.decimal_valid_mask & 1u);
    assert(memcmp(&controller.engine.decimal_ans, &expected,
                  sizeof(expected)) == 0);
}

static void test_multiline_font_setting(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    ui.screen = CALCULATOR_UI_SCREEN_SETUP;
    ui.setup_index = CALCULATOR_UI_SETUP_MULTILINE_FONT_INDEX;
    press(&ui, &controller, 8u, 4u); /* open multi-line font detail */
    assert(ui.screen == CALCULATOR_UI_SCREEN_SETUP_DETAIL);
    assert(!ui.small_multiline_font);
    press(&ui, &controller, 1u, 3u); /* select small font */
    assert(ui.small_multiline_font);
    assert((controller.engine.display_settings.flags &
            CALC_DISPLAY_FLAG_SMALL_MULTILINE_FONT) != 0u);
    ui.small_multiline_font = false;
    calculator_controller_restore_display_settings(&controller);
    assert(ui.small_multiline_font); /* retained through the settings record */

    ui.screen = CALCULATOR_UI_SCREEN_SETUP;
    ui.setup_group = CALCULATOR_UI_SETUP_GROUP_SYSTEM;
    press(&ui, &controller, 6u, 0u); /* 4: Math Font */
    assert(ui.screen == CALCULATOR_UI_SCREEN_SETUP_DETAIL && ui.large_formula_font);
    press(&ui, &controller, 7u, 0u); /* 1: Standard */
    assert(ui.screen == CALCULATOR_UI_SCREEN_SETUP && !ui.large_formula_font);
    assert((controller.engine.display_settings.output & CALC_DISPLAY_OUTPUT_LARGE_FONT) == 0u);
    ui.large_formula_font = true;
    calculator_controller_restore_display_settings(&controller);
    assert(!ui.large_formula_font && ui.small_multiline_font);
}

static void enter_expression(calculator_ui_t *ui, calculator_controller_t *controller,
                              const char *expression)
{
    ui->screen = CALCULATOR_UI_SCREEN_CALCULATE;
    ui->app = CALCULATOR_UI_APP_CALCULATE;
    strcpy(ui->expression, expression);
    ui->cursor = (uint16_t)strlen(expression);
    ui->result_valid = false;
    press(ui, controller, 8u, 4u);
    for (unsigned step = 0u; controller->calculus_job_active && step < 8192u;
         ++step) {
        (void)calculator_controller_poll(controller);
    }
    if (!ui->result_valid || ui->error)
        fprintf(stderr, "expression failed: %s; message=%s\n",
                expression, ui->message);
    assert(ui->result_valid && !ui->error);
}

static void press_digits(calculator_ui_t *ui, calculator_controller_t *controller,
                         const char *digits)
{
    static const uint8_t rows[10] = {8u, 7u, 7u, 7u, 6u, 6u, 6u, 5u, 5u, 5u};
    static const uint8_t columns[10] = {0u, 0u, 1u, 2u, 0u, 1u, 2u, 0u, 1u, 2u};
    for (; *digits != '\0'; ++digits) {
        assert(*digits >= '0' && *digits <= '9');
        press(ui, controller, rows[*digits - '0'], columns[*digits - '0']);
    }
}

static void test_dms_optional_slots_and_default_format(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    ui.app = CALCULATOR_UI_APP_CALCULATE;
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;

    press_digits(&ui, &controller, "85");
    press(&ui, &controller, 3u, 1u);
    press_digits(&ui, &controller, "12");
    press(&ui, &controller, 3u, 1u);
    char dms_before_operator[CALCULATOR_UI_EXPRESSION_CAPACITY];
    strcpy(dms_before_operator, ui.expression);
    uint16_t dms_cursor_before_operator = ui.cursor;
    press(&ui, &controller, 7u, 4u);
    assert(strstr(ui.expression, ",\x1e" "0\x1f)-") != NULL);
    calculator_ui_open_catalog(&ui, 12u);
    ui.catalog_index = 0u; /* UNDO */
    press(&ui, &controller, 8u, 4u);
    assert(strcmp(ui.expression, dms_before_operator) == 0 &&
           ui.cursor == dms_cursor_before_operator);

    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    ui.app = CALCULATOR_UI_APP_CALCULATE;
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    /* PDF case: the first angle omits seconds; '-' must leave its seconds slot. */
    press_digits(&ui, &controller, "85");
    press(&ui, &controller, 3u, 1u); /* DMS */
    press_digits(&ui, &controller, "12");
    press(&ui, &controller, 3u, 1u); /* seconds slot */
    press(&ui, &controller, 7u, 4u); /* minus closes DMS and defaults seconds */
    press_digits(&ui, &controller, "17");
    press(&ui, &controller, 3u, 1u);
    press_digits(&ui, &controller, "24");
    press(&ui, &controller, 3u, 1u);
    press_digits(&ui, &controller, "36");
    press(&ui, &controller, 3u, 1u); /* leave DMS */
    press(&ui, &controller, 7u, 3u); /* plus */
    press_digits(&ui, &controller, "0");
    press(&ui, &controller, 3u, 1u);
    press_digits(&ui, &controller, "0");
    press(&ui, &controller, 3u, 1u);
    press_digits(&ui, &controller, "43");
    press(&ui, &controller, 8u, 4u); /* EXE */
    assert(!ui.error && fabs(controller.scalar_result_value - 67.80194444444444) < 1e-10);
    assert(strcmp(ui.result, "67°48'7\"") == 0);
    press(&ui, &controller, 4u, 4u); /* S⇔D: decimal */
    assert(strcmp(ui.result, "67.80194444") == 0);
    press(&ui, &controller, 4u, 4u); /* S⇔D: DMS */
    assert(strcmp(ui.result, "67°48'7\"") == 0);

    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    ui.app = CALCULATOR_UI_APP_CALCULATE;
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    press_digits(&ui, &controller, "85");
    press(&ui, &controller, 3u, 1u);
    char degree_only_draft[CALCULATOR_UI_EXPRESSION_CAPACITY];
    strcpy(degree_only_draft, ui.expression);
    uint16_t degree_only_cursor = ui.cursor;
    press(&ui, &controller, 8u, 4u); /* degree only defaults minute/second */
    assert(!ui.error && strcmp(ui.result, "85°0'0\"") == 0);
    calculator_ui_open_catalog(&ui, 12u);
    ui.catalog_index = 0u; /* EXE completion is one undoable edit. */
    press(&ui, &controller, 8u, 4u);
    assert(!ui.result_valid && strcmp(ui.expression, degree_only_draft) == 0 &&
           ui.cursor == degree_only_cursor);
    press(&ui, &controller, 8u, 4u);
    assert(!ui.error && strcmp(ui.result, "85°0'0\"") == 0);

    enter_expression(&ui, &controller, "dms(1,0,0)-dms(0,0,30)");
    assert(strcmp(ui.result, "0°59'30\"") == 0); /* borrow across minute */
    enter_expression(&ui, &controller, "dms(-1,30,0)");
    assert(strcmp(ui.result, "-1°30'0\"") == 0);
    enter_expression(&ui, &controller, "sin(dms(30,0,0))");
    assert(strcmp(ui.result, "0.5") == 0);

    strcpy(ui.expression, "dms(85,60,0)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    ui.result_valid = false;
    press(&ui, &controller, 8u, 4u);
    assert(ui.error);

    /* Optional filling is DMS-specific; other empty argument boxes stay empty. */
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    strcpy(ui.expression, "logbase(\x1e\x1f,\x1e\x1f)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    press(&ui, &controller, 8u, 4u);
    assert(ui.error && strstr(ui.expression, "\x1e\x1f") != NULL);
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    strcpy(ui.expression, "Pol(\x1e\x1f,\x1e\x1f)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    press(&ui, &controller, 8u, 4u);
    assert(ui.error && strstr(ui.expression, "\x1e\x1f") != NULL);
}

static void test_cw_key_workflows(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    double value;
    unsigned index;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    press(&ui, &controller, 0u, 0u);
    press(&ui, &controller, 5u, 0u); /* SHIFT 7: constants */
    assert(ui.screen == CALCULATOR_UI_SCREEN_CATALOG && ui.catalog_kind == 2u);
    assert(calculator_ui_catalog_count(2u) == 6u);
    assert(calculator_ui_catalog_count(3u) == 9u);
    assert(calculator_ui_catalog_count(21u) == 9u);
    assert(calculator_ui_catalog_count(32u) == 8u);
    assert(calculator_ui_catalog_count(1u) == 6u);
    assert(calculator_ui_catalog_count(15u) == 8u);
    assert(calculator_ui_catalog_count(16u) == 7u);
    assert(calculator_ui_catalog_count(17u) == 2u);
    assert(calculator_ui_catalog_count(20u) == 16u);
    ui.catalog_kind = 15u;
    assert(calculator_ui_catalog_visible_count(&ui) == 7u &&
           calculator_ui_catalog_item(&ui, 4u) == 15u); /* Simp hidden in Auto. */
    ui.catalog_kind = 2u;
    assert(strcmp(calculator_ui_catalog_label_language(1u, 0u, false),
                  "函数与分析") == 0);
    assert(strcmp(calculator_ui_catalog_label_language(1u, 0u, true),
                  "Functions & Analysis") == 0);
    assert(strcmp(calculator_ui_catalog_label_language(15u, 14u, false), "n次根") == 0);
    assert(strcmp(calculator_ui_catalog_label_language(15u, 14u, true),
                  "root(n,x)") == 0);
    assert(strcmp(calculator_ui_catalog_label_language(15u, 48u, false),
                  "分数化简") == 0);
    assert(strcmp(calculator_ui_catalog_label_language(21u, 0u, false), "h") == 0);
    assert(strcmp(calculator_ui_catalog_label_language(26u, 46u, false), "t") == 0);
    assert(strcmp(calculator_ui_catalog_label_language(6u, 0u, false),
                  "用当前输入定义 f(x)") == 0);
    assert(strcmp(calculator_ui_catalog_label_language(35u, 38u, false),
                  "°F -> °C") == 0);
    assert(strcmp(calculator_ui_catalog_label_language(2u, 0u, false),
                  "通用常数") == 0);
    assert(strcmp(calculator_ui_catalog_label_language(3u, 8u, true),
                  "Temperature") == 0);
    {
        uint8_t expected = 0u;
        for (uint8_t kind = 21u; kind <= 26u; ++kind) {
            ui.catalog_kind = kind;
            for (uint8_t position = 0u;
                 position < calculator_ui_catalog_visible_count(&ui); ++position)
                assert(calculator_ui_catalog_item(&ui, position) == expected++);
        }
        assert(expected == 47u);
        expected = 0u;
        for (uint8_t kind = 27u; kind <= 35u; ++kind) {
            ui.catalog_kind = kind;
            for (uint8_t position = 0u;
                 position < calculator_ui_catalog_visible_count(&ui); ++position)
                assert(calculator_ui_catalog_item(&ui, position) == expected++);
        }
        assert(expected == 40u);
        ui.catalog_kind = 2u;
    }
    press(&ui, &controller, 8u, 4u);
    press(&ui, &controller, 8u, 4u);
    press(&ui, &controller, 8u, 4u);
    assert(ui.result_valid && fabs(controller.scalar_result_value / 6.62607015e-34 - 1.0) < 1e-12);
    calculator_ui_open_catalog(&ui, 3u);
    ui.catalog_index = 8u; /* temperature conversions */
    press(&ui, &controller, 8u, 4u);
    assert(ui.catalog_kind == 35u);
    ui.catalog_index = 0u;
    press(&ui, &controller, 8u, 4u);
    assert(strstr(ui.expression, "conv(Ans,39)") != NULL);

    enter_expression(&ui, &controller, "sqrt(2)+sqrt(8)");
    assert(strcmp(ui.result, "3sqrt(2)") == 0);
    /* fx-991CN CW II 默认「转换键=标准↔小数」：S⇔D 直接切换，不开菜单。 */
    press(&ui, &controller, 4u, 4u); /* FORMAT -> decimal */
    assert(ui.screen == CALCULATOR_UI_SCREEN_CALCULATE &&
           strstr(ui.result, "sqrt") == NULL);
    press(&ui, &controller, 4u, 4u); /* FORMAT -> standard */
    assert(strcmp(ui.result, "3sqrt(2)") == 0);
    /* SHIFT+S⇔D 才打开转换菜单。 */
    press(&ui, &controller, 0u, 0u); /* SHIFT */
    press(&ui, &controller, 4u, 4u); /* FORMAT */
    assert(ui.screen == CALCULATOR_UI_SCREEN_CATALOG && ui.catalog_kind == 4u);
    ui.catalog_index = 1u; /* decimal result */
    press(&ui, &controller, 8u, 4u);
    assert(strstr(ui.result, "sqrt") == NULL);
    press(&ui, &controller, 0u, 0u); /* SHIFT */
    press(&ui, &controller, 4u, 4u); /* FORMAT */
    ui.catalog_index = 0u; /* standard form */
    press(&ui, &controller, 8u, 4u);
    assert(strcmp(ui.result, "3sqrt(2)") == 0);
    enter_expression(&ui, &controller, "360");
    press(&ui, &controller, 0u, 0u);
    press(&ui, &controller, 4u, 4u); /* FORMAT */
    assert(ui.screen == CALCULATOR_UI_SCREEN_CATALOG && ui.catalog_kind == 4u);
    ui.catalog_index = 2u;
    press(&ui, &controller, 8u, 4u);
    assert(strcmp(ui.result, "2^3*3^2*5") == 0);

    enter_expression(&ui, &controller, "12345");
    press(&ui, &controller, 4u, 1u);
    assert(strstr(ui.result, "e+0") != NULL);
    press(&ui, &controller, 0u, 0u);
    press(&ui, &controller, 4u, 1u);
    assert(strstr(ui.result, "e+3") != NULL);
    enter_expression(&ui, &controller, "exp(2.5)");
    assert(fabs(controller.scalar_result_value - 12.182493960703473) < 1e-12);
    {
        calculator_formula_t formula;
        const calculator_ui_layout_node_t *root;
        assert(calculator_formula_parse(&formula, "exp(2.5)"));
        root = calculator_formula_root(&formula);
        assert(root != NULL && root->type == CALCULATOR_UI_LAYOUT_POWER &&
               root->first != NULL && strcmp(root->first->text, "e") == 0 &&
               root->second != NULL && strcmp(root->second->text, "2.5") == 0);
        assert(calculator_formula_parse(&formula, "exp()"));
        root = calculator_formula_root(&formula);
        assert(root != NULL && root->type == CALCULATOR_UI_LAYOUT_POWER &&
               root->second != NULL &&
               root->second->type == CALCULATOR_UI_LAYOUT_PLACEHOLDER);
        assert(calculator_formula_parse(&formula, "r=5, θ=53.13010235"));
        {
            bool theta_node_found = false;
            calculator_ui_ink_bounds_t digit_ink;
            calculator_ui_ink_bounds_t theta_ink;
            calculator_ui_glyph_t theta_glyph;
            for (uint16_t index = 0u; index < formula.node_count; ++index) {
                const calculator_formula_node_t *node = &formula.nodes[index];
                if (node->layout.type == CALCULATOR_UI_LAYOUT_TEXT &&
                    strcmp(node->layout.text, "θ") == 0)
                    theta_node_found = true;
            }
            assert(theta_node_found);
            assert(calculator_ui_text_read_glyph(0x03b8u, NULL,
                CALCULATOR_UI_TEXT_FONT_AUTO, &theta_glyph));
            assert(theta_glyph.height == 10u && theta_glyph.y_offset == 2);
            assert(calculator_ui_text_ink_bounds("5", NULL,
                CALCULATOR_UI_TEXT_FONT_AUTO, false, &digit_ink));
            assert(calculator_ui_text_ink_bounds("θ", NULL,
                CALCULATOR_UI_TEXT_FONT_AUTO, false, &theta_ink));
            assert(theta_ink.bottom == digit_ink.bottom);
        }
    }
    enter_expression(&ui, &controller, "d/dx(x^3,2)");
    assert(fabs(controller.scalar_result_value - 12.0) < 1e-6);
    enter_expression(&ui, &controller, "sum(x^2,1,3)+1");
    assert(fabs(controller.scalar_result_value - 15.0) < 1e-10);
    enter_expression(&ui, &controller, "prod(x,1,4)");
    assert(controller.scalar_result_value == 24.0);
    enter_expression(&ui, &controller, "2");
    enter_expression(&ui, &controller, "int(Ans*x,0,1)");
    assert(fabs(controller.scalar_result_value - 1.0) < 1e-8);
    enter_expression(&ui, &controller, "Pol(3,4)");
    assert(strstr(ui.result, "r=5") != NULL &&
           strstr(ui.result, "θ=53.13010235") != NULL);

    press(&ui, &controller, 5u, 4u);
    strcpy(ui.expression, "A+X"); ui.cursor = 3u;
    ui.undo_valid = false;
    press(&ui, &controller, 0u, 0u); /* SHIFT */
    press(&ui, &controller, 1u, 0u); /* D991 calculation tools */
    assert(ui.screen == CALCULATOR_UI_SCREEN_CATALOG && ui.catalog_kind == 12u);
    ui.catalog_index = 1u; /* manual fraction simplification; no undo item */
    press(&ui, &controller, 8u, 4u);
    assert(ui.fraction_simplification_manual);
    ui.catalog_kind = 15u;
    assert(calculator_ui_catalog_visible_count(&ui) == 8u &&
           calculator_ui_catalog_item(&ui, 4u) == 48u); /* Simp is now visible. */
    enter_expression(&ui, &controller, "234/678");
    assert(strstr(ui.result, "234") != NULL && strstr(ui.result, "678") != NULL);
    press(&ui, &controller, 1u, 0u); /* OPTN root */
    press(&ui, &controller, 8u, 4u); /* function catalog */
    assert(ui.catalog_kind == 1u && calculator_ui_catalog_count(1u) == 6u);
    ui.catalog_index = 0u;
    press(&ui, &controller, 8u, 4u);
    assert(ui.catalog_kind == 15u);
    press(&ui, &controller, 0u, 2u); /* category list */
    assert(ui.catalog_kind == 1u);
    press(&ui, &controller, 0u, 2u); /* catalog root */
    assert(ui.catalog_kind == 0u);
    press(&ui, &controller, 0u, 2u); /* calculation screen */
    assert(ui.screen == CALCULATOR_UI_SCREEN_CALCULATE);

    press(&ui, &controller, 1u, 0u); /* OPTN root */
    press(&ui, &controller, 8u, 4u); /* function catalog */
    ui.catalog_index = 0u; /* functions and analysis */
    press(&ui, &controller, 8u, 4u);
    assert(ui.catalog_kind == 15u);
    ui.catalog_index = 4u;
    press(&ui, &controller, 8u, 4u); /* Simp on the last result */
    assert(strcmp(ui.expression, "234/678Simp") == 0);
    press(&ui, &controller, 8u, 4u);
    assert(strstr(ui.result, "F=2") != NULL && strstr(ui.result, "117") != NULL &&
           strstr(ui.result, "339") != NULL);
    assert(fabs(controller.scalar_result_value - 117.0 / 339.0) < 1e-15);
    ui.output = CALCULATOR_UI_OUTPUT_LINEAR_DECIMAL;
    strcpy(ui.expression, "234/678Simp(3)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    ui.result_valid = false;
    press(&ui, &controller, 8u, 4u);
    assert(strstr(ui.result, "F=3") != NULL && strstr(ui.result, "78") != NULL &&
           strstr(ui.result, "226") != NULL);

    press(&ui, &controller, 5u, 4u);
    press(&ui, &controller, 7u, 0u);
    press(&ui, &controller, 7u, 1u);
    press(&ui, &controller, 0u, 0u); /* SHIFT */
    press(&ui, &controller, 1u, 0u); /* D991 calculation tools */
    press(&ui, &controller, 8u, 4u); /* undo */
    assert(strcmp(ui.expression,"1") == 0);

    strcpy(ui.expression, "x^2+1"); ui.cursor = 5u; ui.result_valid = false;
    calculator_ui_open_catalog(&ui, 6u);
    press(&ui, &controller, 8u, 4u); /* define f */
    strcpy(ui.expression,"2*x"); ui.cursor = 3u; ui.result_valid = false;
    calculator_ui_open_catalog(&ui, 6u); ui.catalog_index = 1u;
    press(&ui, &controller, 8u, 4u); /* define g */
    enter_expression(&ui, &controller, "f(3)+g(2)");
    assert(fabs(controller.scalar_result_value - 14.0) < 1e-10);

    ui.app = CALCULATOR_UI_APP_TABLE;
    strcpy(ui.advanced_fields[0], "f(x)");
    strcpy(ui.advanced_fields[1], "g(x)");
    strcpy(ui.advanced_fields[2], "0");
    strcpy(ui.advanced_fields[3], "29");
    strcpy(ui.advanced_fields[4], "1");
    evaluate(&controller, &ui, CALCULATOR_UI_APP_TABLE);
    assert(ui.table_count == 30u && strstr(ui.advanced_result,"0:1,0") != NULL);
    for (index = 0u; index < 29u; ++index) press(&ui, &controller, 1u, 2u);
    assert(ui.table_row == 29u && strstr(ui.advanced_result,"29:842,58") != NULL);

    ui.table_row = 0u;
    press(&ui, &controller, 1u, 1u); /* table tools */
    press(&ui, &controller, 6u, 0u); /* edit x cell */
    press(&ui, &controller, 7u, 0u); /* x=1 */
    press(&ui, &controller, 8u, 4u); /* commit edit */
    assert(strstr(ui.advanced_result, "1:2,2") != NULL);
    press(&ui, &controller, 1u, 1u); /* table tools */
    press(&ui, &controller, 7u, 1u); /* table type */
    press(&ui, &controller, 7u, 0u); /* f(x) only */
    press(&ui, &controller, 1u, 1u); /* table tools */
    press(&ui, &controller, 6u, 1u); /* insert row */
    assert(ui.table_count == 31u && controller.table_x_values[0] == 0.0);
    press(&ui, &controller, 1u, 1u); /* table tools */
    press(&ui, &controller, 6u, 2u); /* delete row */
    assert(ui.table_count == 30u && controller.table_x_values[0] == 0.0);
    press(&ui, &controller, 1u, 1u); /* table tools */
    press(&ui, &controller, 7u, 1u); /* table type */
    press(&ui, &controller, 7u, 2u); /* g(x) only */
    assert(ui.table_type == 2u && strstr(ui.advanced_result, "0:0") != NULL);
    press(&ui, &controller, 1u, 1u); /* table tools */
    press(&ui, &controller, 7u, 0u); /* range */
    strcpy(ui.advanced_fields[2], "-1");
    press(&ui, &controller, 8u, 4u); /* start */
    press(&ui, &controller, 8u, 4u); /* end */
    press(&ui, &controller, 8u, 4u); /* step: apply range */
    assert(ui.table_count == 31u && controller.table_x_values[0] == -1.0);
    press(&ui, &controller, 1u, 1u); /* table tools */
    press(&ui, &controller, 1u, 3u); /* second tools page */
    press(&ui, &controller, 7u, 0u); /* clear all table rows */
    assert(ui.table_count == 0u);
    press(&ui, &controller, 1u, 1u); /* table tools */
    press(&ui, &controller, 7u, 2u); /* recalculate from range */
    assert(ui.table_count == 31u);

    ui.advanced_operation = 5u;
    strcpy(ui.advanced_fields[0],"3,4"); ui.advanced_fields[1][0] = '\0';
    evaluate(&controller, &ui, CALCULATOR_UI_APP_VECTOR);
    assert(strcmp(ui.advanced_result,"(0.6,0.8)") == 0);

    strcpy(ui.advanced_fields[0], "1,2,2,4,3,6");
    ui.advanced_fields[1][0] = '\0';
    strcpy(ui.advanced_fields[2], "4");
    strcpy(ui.advanced_fields[3], "10");
    ui.advanced_operation = 1u;
    evaluate(&controller, &ui, CALCULATOR_UI_APP_STATISTICS);
    assert(strstr(ui.advanced_result, "a=2") && strstr(ui.advanced_result,"b=0"));
    assert(strstr(ui.advanced_result,"yhat=8") && strstr(ui.advanced_result,"xhat=5"));
    calculator_ui_init(&ui);
    calculator_controller_init(&controller,&ui);
    enter_expression(&ui,&controller,"5R2");
    assert(strcmp(ui.result,"2 R 1") == 0 && controller.engine.ans == 2.0);
    enter_expression(&ui,&controller,"5R2+1");
    assert(fabs(controller.scalar_result_value-3.0) < 1e-12);
    enter_expression(&ui,&controller,"2->A:A+3");
    assert(ui.statement_running && controller.scalar_result_value == 2.0);
    press(&ui,&controller,8u,4u);
    assert(!ui.statement_running && controller.scalar_result_value == 5.0);
    enter_expression(&ui,&controller,"2->B:1/0");
    assert(ui.statement_running && controller.engine.ans == 2.0);
    press(&ui,&controller,8u,4u);
    assert(ui.error);
    assert(ui.statement_running); /* keep the failing statement as retry cursor */
    assert(controller.engine.variable[1] == 2.0);
    assert(controller.engine.ans == 2.0);
    strcpy(ui.expression, "2->B:3");
    ui.cursor = (uint16_t)strlen(ui.expression);
    ui.error = false;
    press(&ui, &controller, 8u, 4u);
    assert(!ui.statement_running && controller.engine.ans == 3.0 &&
           controller.engine.variable[1] == 2.0);
    ui.verify_enabled=true;
    enter_expression(&ui,&controller,"1<2<3");
    assert(strcmp(ui.result,"True") == 0);
    enter_expression(&ui,&controller,"2+2=5");
    assert(strcmp(ui.result,"False") == 0);
    enter_expression(&ui,&controller,"5!=120");
    assert(strcmp(ui.result,"True") == 0);
    ui.verify_enabled=false;
    ui.number_format=3u;
    enter_expression(&ui,&controller,"Rnd(10/3)*3");
    assert(strcmp(ui.result,"9.999") == 0);
    ui.number_format=0u;
    {
        char label[16];
        ui.number_format = 20u;
        calculator_ui_number_format_label(&ui, label, sizeof(label));
        assert(strcmp(label, "Sci 10") == 0);
    }
    ui.number_format=0u;
    enter_expression(&ui,&controller,"sin(30)");
    assert(strstr(ui.result,"1") && strchr(ui.result,'/'));
    ui.angle=CALCULATOR_UI_ANGLE_RAD;
    enter_expression(&ui,&controller,"sin(pi/6)");
    assert(strstr(ui.result,"1") && strchr(ui.result,'/'));

    controller.engine.display_settings.number_format = 20u;
    controller.engine.display_settings.output = CALCULATOR_UI_OUTPUT_LINEAR_DECIMAL;
    controller.engine.display_settings.flags = CALC_DISPLAY_FLAG_DECIMAL_COMMA |
        CALC_DISPLAY_FLAG_DIGIT_SEPARATOR | CALC_DISPLAY_FLAG_ENGINEERING |
        CALC_DISPLAY_FLAG_FRACTION_FORMAT | CALC_DISPLAY_FLAG_MANUAL_SIMPLIFY |
        CALC_DISPLAY_FLAG_SMALL_MULTILINE_FONT;
    calculator_controller_restore_display_settings(&controller);
    assert(ui.number_format == 20u && ui.output == CALCULATOR_UI_OUTPUT_LINEAR_DECIMAL);
    assert(ui.decimal_comma && ui.digit_separator && ui.engineering_symbols &&
           ui.fraction_format && ui.fraction_simplification_manual &&
           ui.small_multiline_font);
    (void)calculator_controller_process(&controller);
    assert(controller.engine.display_settings.number_format == 20u &&
           controller.engine.display_settings.output == CALCULATOR_UI_OUTPUT_LINEAR_DECIMAL &&
           controller.engine.display_settings.flags == 0x3fu);
    ui.number_format = 0u;
    ui.output = CALCULATOR_UI_OUTPUT_MATH;
    ui.decimal_comma = false;
    ui.digit_separator = false;
    ui.engineering_symbols = false;
    ui.fraction_format = false;
    ui.fraction_simplification_manual = false;
    ui.small_multiline_font = false;

    {
        char variable_text[CALCULATOR_UI_MATRIX_CELL_CAPACITY];
        calculator_ui_open_catalog(&ui,5u);
        (void)calculator_controller_process(&controller);
        assert(ui.variable_value != NULL &&
               ui.variable_value(ui.variable_value_context, 0u, variable_text,
                                 sizeof(variable_text)) &&
               strcmp(variable_text, "2") == 0);
    }
    press(&ui,&controller,8u,4u); /* A */
    assert(ui.catalog_kind == 7u);
    ui.catalog_index=2u; /* edit A */
    press(&ui,&controller,8u,4u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_CALC_VALUES);
    press(&ui,&controller,5u,0u);
    press(&ui,&controller,8u,4u);
    assert(calculator_engine_get_variable(&controller.engine,'A',&value) == CALC_OK && value == 7.0);

    ui.app=CALCULATOR_UI_APP_EQUATION;
    ui.screen=CALCULATOR_UI_SCREEN_ADVANCED;
    ui.advanced_operation=1u; /* polynomial coefficient mode */
    strcpy(ui.advanced_fields[1],"1,0,-5,0,4");
    press(&ui,&controller,8u,4u);
    assert(!ui.error && ui.advanced_result_valid && strstr(ui.advanced_result,"x4=2") != NULL);
    ui.screen = CALCULATOR_UI_SCREEN_ADVANCED;
    ui.advanced_operation = 1u;
    strcpy(ui.advanced_fields[1], "1,0,1");
    ui.pending_action = CALCULATOR_UI_ACTION_ADVANCED_EVALUATE;
    assert(calculator_controller_process(&controller) ==
           CALCULATOR_UI_ACTION_ADVANCED_EVALUATE);
    assert(ui.equation_roots_valid && ui.equation_root_count == 2u &&
           ui.result_format_mask == ((1u << 6u) | (1u << 7u)));
    press(&ui, &controller, 0u, 0u); /* SHIFT */
    press(&ui, &controller, 4u, 4u); /* FORMAT */
    assert(ui.screen == CALCULATOR_UI_SCREEN_CATALOG &&
           calculator_ui_catalog_visible_count(&ui) == 2u);
    press(&ui, &controller, 7u, 1u); /* polar form for x1 */
    assert(ui.screen == CALCULATOR_UI_SCREEN_ADVANCED_RESULT &&
           ui.equation_root_format[0] == 7u &&
           strchr(ui.advanced_result, '<') != NULL);
    press(&ui, &controller, 1u, 2u); /* select x2 */
    assert(ui.equation_root_index == 1u && ui.result_format_mask ==
           ((1u << 6u) | (1u << 7u)));
    press(&ui, &controller, 0u, 0u); /* SHIFT */
    press(&ui, &controller, 4u, 4u); /* FORMAT */
    press(&ui, &controller, 7u, 0u); /* algebraic form for x2 */
    assert(ui.screen == CALCULATOR_UI_SCREEN_ADVANCED_RESULT &&
           ui.equation_root_format[1] == 6u &&
           strstr(ui.advanced_result, "i") != NULL);

    ui.screen = CALCULATOR_UI_SCREEN_ADVANCED;
    ui.advanced_operation = 1u;
    strcpy(ui.advanced_fields[1], "1,0,-4");
    ui.pending_action = CALCULATOR_UI_ACTION_ADVANCED_EVALUATE;
    assert(calculator_controller_process(&controller) ==
           CALCULATOR_UI_ACTION_ADVANCED_EVALUATE);
    assert(ui.equation_roots_valid && ui.equation_root_count == 2u);
    {
        bool first_has_factor = (ui.result_format_mask & (1u << 5u)) != 0u;
        bool first_is_positive = strstr(ui.advanced_result, "x1=2") != NULL;
        assert(first_has_factor == first_is_positive);
        press(&ui, &controller, 1u, 2u); /* move format focus to the other root */
        assert(ui.equation_root_index == 1u);
        assert(((ui.result_format_mask & (1u << 5u)) != 0u) != first_has_factor);
    }

    calculator_ui_init(&ui);
    calculator_controller_init(&controller,&ui);
    press(&ui,&controller,7u,0u); /* 1 */
    press(&ui,&controller,7u,1u); /* 2 */
    press(&ui,&controller,3u,1u); /* degree -> minute slot */
    press(&ui,&controller,7u,2u); /* 3 */
    press(&ui,&controller,8u,0u); /* 0 */
    press(&ui,&controller,3u,1u); /* seconds */
    press(&ui,&controller,8u,0u);
    press(&ui,&controller,3u,1u); /* leave DMS */
    press(&ui,&controller,8u,4u);
    assert(!ui.error && fabs(controller.scalar_result_value-12.5) < 1e-12);
    press(&ui,&controller,3u,1u); /* FORMAT DMS */
    assert(strstr(ui.result,"12°30'0\"") != NULL);

    ui.screen=CALCULATOR_UI_SCREEN_SETUP_DETAIL;
    ui.setup_index=3u;
    press(&ui,&controller,1u,3u);
    assert(ui.engineering_symbols && !ui.fraction_format);
    enter_expression(&ui,&controller,"1250.0");
    assert(strcmp(ui.result,"1.25k") == 0);
    ui.engineering_symbols=false;
    ui.output=CALCULATOR_UI_OUTPUT_LINEAR;
    ui.result_valid=false;
    strcpy(ui.expression,"12"); ui.cursor=0u;
    press(&ui,&controller,0u,0u);
    press(&ui,&controller,5u,3u);
    assert(ui.overwrite_mode);
    press(&ui,&controller,7u,2u);
    assert(strcmp(ui.expression,"32") == 0);
}

static void test_engineering_symbol_catalog(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    ui.app = CALCULATOR_UI_APP_CALCULATE;
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;

    assert(calculator_ui_catalog_count(0u) == 9u);
    assert(strcmp(calculator_ui_catalog_label(0u, 8u), "工程符号") == 0);
    calculator_ui_open_catalog(&ui, 0u);
    ui.catalog_index = 7u;
    press(&ui, &controller, 8u, 4u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_CATALOG &&
           ui.catalog_kind == 14u &&
           calculator_ui_catalog_visible_count(&ui) == 11u);

    strcpy(ui.expression, "500");
    ui.cursor = 3u;
    ui.catalog_index = 5u; /* kilo */
    press(&ui, &controller, 8u, 4u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_CALCULATE &&
           strcmp(ui.expression, "500k") == 0);
    press(&ui, &controller, 8u, 4u);
    assert(ui.result_valid && controller.scalar_result_valid &&
           controller.scalar_result_value == 500000.0);

    calculator_ui_open_catalog(&ui, 14u);
    strcpy(ui.expression, "1");
    ui.cursor = 1u;
    ui.result_valid = false;
    ui.catalog_index = 1u; /* micro */
    press(&ui, &controller, 8u, 4u);
    assert(strcmp(ui.expression, "1μ") == 0);
    assert(calculator_engine_eval_real(&controller.engine, ui.expression,
        false, 0.0, &controller.scalar_result_value) == CALC_OK);
    assert(controller.scalar_result_value == 1.0e-6);

    calculator_ui_open_catalog(&ui, 14u);
    strcpy(ui.expression, "1");
    ui.cursor = 1u;
    ui.result_valid = false;
    ui.catalog_index = 10u; /* exa; internal marker disambiguates E+ from sci */
    press(&ui, &controller, 8u, 4u);
    assert(strcmp(ui.expression, "1E\x1d") == 0);
    press(&ui, &controller, 0u, 2u); /* left moves across the whole E token */
    assert(ui.cursor == 1u);
    press(&ui, &controller, 1u, 3u); /* right moves across the whole E token */
    assert(ui.cursor == 3u);
    press(&ui, &controller, 7u, 3u); /* + */
    press(&ui, &controller, 8u, 0u); /* 1 */
    press(&ui, &controller, 8u, 4u); /* = */
    assert(ui.result_valid && controller.scalar_result_value == 1.0e18);
    strcpy(ui.expression, "1E\x1d");
    ui.cursor = 3u;
    press(&ui, &controller, 5u, 3u); /* DEL removes the complete prefix token */
    assert(strcmp(ui.expression, "1") == 0 && ui.cursor == 1u);

    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    ui.app = CALCULATOR_UI_APP_CALCULATE;
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    ui.output = CALCULATOR_UI_OUTPUT_LINEAR;
    strcpy(ui.expression, "2^3k");
    ui.cursor = (uint16_t)strlen(ui.expression);
    press(&ui, &controller, 8u, 4u);
    assert(!ui.error && (controller.engine.display_settings.output &
           CALC_DISPLAY_OUTPUT_MODE_MASK) == CALCULATOR_UI_OUTPUT_LINEAR &&
           fabs(controller.scalar_result_value - 8000.0) < 1e-9);
}

static void test_d991_tools_are_reached_from_system_settings(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);

    ui.screen = CALCULATOR_UI_SCREEN_SETUP_ROOT;
    ui.setup_root_index = 1u;
    press(&ui, &controller, 8u, 4u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_SETUP &&
           ui.setup_group == CALCULATOR_UI_SETUP_GROUP_SYSTEM &&
           calculator_ui_setup_item_count(&ui) == 5u);
    assert(calculator_ui_setup_setting_index(&ui, 0u) ==
               CALCULATOR_UI_SETUP_CONTRAST_INDEX &&
           calculator_ui_setup_setting_index(&ui, 1u) ==
               CALCULATOR_UI_SETUP_LANGUAGE_INDEX &&
           calculator_ui_setup_setting_index(&ui, 2u) ==
               CALCULATOR_UI_SETUP_MULTILINE_FONT_INDEX);
    assert(calculator_ui_setup_setting_index(&ui, 4u) ==
               CALCULATOR_UI_SETUP_TOOLS_INDEX);
    press(&ui, &controller, 5u, 4u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_SETUP_ROOT);

    calculator_ui_set_english(&ui, true);
    calculator_ui_set_complex_polar(&ui, true);
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    press(&ui, &controller, 0u, 0u); /* SHIFT */
    press(&ui, &controller, 0u, 1u); /* ALPHA */
    press(&ui, &controller, 8u, 4u); /* Chord with no ROM extension registered */
    assert(ui.screen == CALCULATOR_UI_SCREEN_CALCULATE);

    ui.screen = CALCULATOR_UI_SCREEN_SETUP_ROOT;
    ui.setup_root_index = 1u;
    press(&ui, &controller, 8u, 4u);
    ui.setup_index = 4u;
    press(&ui, &controller, 8u, 4u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_D991_TOOLS &&
           calculator_ui_is_english(&ui) &&
           calculator_ui_complex_polar(&ui));

    press(&ui, &controller, 8u, 4u); /* storage */
    assert(ui.screen == CALCULATOR_UI_SCREEN_STORAGE &&
           ui.storage_return_screen == CALCULATOR_UI_SCREEN_D991_TOOLS);
    press(&ui, &controller, 5u, 4u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_D991_TOOLS);
    assert(calculator_ui_is_english(&ui) &&
           calculator_ui_complex_polar(&ui));

    press(&ui, &controller, 1u, 2u); /* frequency */
    press(&ui, &controller, 8u, 4u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_SETUP_DETAIL &&
           ui.setup_return_screen == CALCULATOR_UI_SCREEN_D991_TOOLS &&
           calculator_ui_setup_setting_index(&ui, ui.setup_index) ==
               CALCULATOR_UI_SETUP_FREQUENCY_INDEX);
    press(&ui, &controller, 5u, 4u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_D991_TOOLS);

    /* AC leaves the tools page through the Rust page table: its parent is the
     * system-settings list, not a removed extension chooser. */
    press(&ui, &controller, 5u, 4u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_SETUP);
}

static void test_cw_table_limits(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    ui.app = CALCULATOR_UI_APP_TABLE;
    ui.table_type = 0u;
    ui.screen = CALCULATOR_UI_SCREEN_ADVANCED;
    strcpy(ui.advanced_fields[0], "x");
    strcpy(ui.advanced_fields[2], "0");
    strcpy(ui.advanced_fields[3], "45");
    strcpy(ui.advanced_fields[4], "1");
    ui.pending_action = CALCULATOR_UI_ACTION_ADVANCED_EVALUATE;
    (void)calculator_controller_process(&controller);
    assert(ui.error);

    ui.error = false;
    ui.advanced_fields[1][0] = '\0';
    strcpy(ui.advanced_fields[3], "44");
    ui.pending_action = CALCULATOR_UI_ACTION_ADVANCED_EVALUATE;
    (void)calculator_controller_process(&controller);
    assert(!ui.error && ui.table_count == 45u);

    ui.error = false;
    strcpy(ui.advanced_fields[1], "x");
    ui.table_type = 1u;
    strcpy(ui.advanced_fields[3], "30");
    ui.pending_action = CALCULATOR_UI_ACTION_ADVANCED_EVALUATE;
    (void)calculator_controller_process(&controller);
    assert(ui.error);

    ui.error = false;
    strcpy(ui.advanced_fields[3], "29");
    ui.pending_action = CALCULATOR_UI_ACTION_ADVANCED_EVALUATE;
    (void)calculator_controller_process(&controller);
    assert(!ui.error && ui.table_count == 30u);

    ui.table_type = 0u;
    ui.number_format = 2u;
    strcpy(ui.advanced_fields[0], "x/3");
    strcpy(ui.advanced_fields[2], "0");
    strcpy(ui.advanced_fields[3], "1");
    strcpy(ui.advanced_fields[4], "1");
    ui.pending_action = CALCULATOR_UI_ACTION_ADVANCED_EVALUATE;
    (void)calculator_controller_process(&controller);
    assert(!ui.error && strstr(ui.advanced_result, "0.00:0.00") != NULL &&
           strstr(ui.advanced_result, "1.00:0.33") != NULL);
    ui.number_format = 0u;

    /* On an x cell, +/- fills it from the preceding x value and range step. */
    ui.table_type = 0u;
    strcpy(ui.advanced_fields[0], "x^2");
    strcpy(ui.advanced_fields[2], "0");
    strcpy(ui.advanced_fields[3], "4");
    strcpy(ui.advanced_fields[4], "2");
    ui.pending_action = CALCULATOR_UI_ACTION_ADVANCED_EVALUATE;
    (void)calculator_controller_process(&controller);
    assert(!ui.error && ui.table_count == 3u);
    ui.table_row = 2u;
    press(&ui, &controller, 7u, 0u); /* direct x-cell entry replaces the cell */
    assert(ui.table_cell_editing && strcmp(ui.table_cell_input, "1") == 0);
    press(&ui, &controller, 8u, 4u); /* commit x=1 */
    assert(!ui.error && !ui.table_cell_editing && controller.table_x_values[2] == 1.0);
    press(&ui, &controller, 7u, 3u); /* x above plus step: 2 + 2 = 4 */
    assert(!ui.error && controller.table_x_values[2] == 4.0);
    press(&ui, &controller, 7u, 4u); /* x above minus step: 2 - 2 = 0 */
    assert(!ui.error && controller.table_x_values[2] == 0.0);

    /* Direct x editing accepts decimal scientific notation, including an
       exponent sign, while ignoring a duplicate exponent and post-E point. */
    press(&ui, &controller, 7u, 1u); /* start replacement with 2 */
    press(&ui, &controller, 8u, 1u); /* decimal point */
    press(&ui, &controller, 6u, 1u); /* 5 */
    press(&ui, &controller, 8u, 2u); /* E */
    press(&ui, &controller, 8u, 2u); /* duplicate E ignored */
    press(&ui, &controller, 8u, 1u); /* decimal point after E ignored */
    assert(strcmp(ui.table_cell_input, "2.5E") == 0);
    press(&ui, &controller, 3u, 0u); /* exponent sign */
    press(&ui, &controller, 7u, 2u); /* exponent digit 3 */
    press(&ui, &controller, 8u, 4u); /* commit x=2.5e-3 */
    assert(!ui.error && !ui.table_cell_editing &&
           fabs(controller.table_x_values[2] - 0.0025) < 1e-15);
    press(&ui, &controller, 7u, 1u); /* start replacement with 2 */
    press(&ui, &controller, 8u, 2u); /* E */
    press(&ui, &controller, 7u, 3u); /* exponent plus sign */
    press(&ui, &controller, 7u, 2u); /* exponent digit 3 */
    assert(strcmp(ui.table_cell_input, "2E+3") == 0);
    press(&ui, &controller, 8u, 4u); /* commit x=2000 */
    assert(!ui.error && fabs(controller.table_x_values[2] - 2000.0) < 1e-12);
}

static void test_cw_table_settings_retention(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);

    /* Enter the Table app through HOME, then customize its range and type. */
    press(&ui, &controller, 0u, 4u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_MENU);
    press(&ui, &controller, 5u, 0u); /* 7: Table */
    assert(ui.app == CALCULATOR_UI_APP_TABLE);
    assert(ui.advanced_fields[0][0] == '\0' && ui.advanced_fields[1][0] == '\0');
    strcpy(ui.advanced_fields[2], "-9");
    strcpy(ui.advanced_fields[3], "9");
    strcpy(ui.advanced_fields[4], "3");
    ui.table_type = 0u;
    ui.table_count = 3u;
    strcpy(controller.functions[0], "x+7");

    /* HOME app change keeps the type and f/g definitions, but resets range/data. */
    press(&ui, &controller, 0u, 4u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_MENU);
    ui.menu_index = 0u;
    press(&ui, &controller, 8u, 4u); /* select menu item 1: Calculate */
    assert(ui.app == CALCULATOR_UI_APP_CALCULATE);
    press(&ui, &controller, 0u, 4u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_MENU);
    press(&ui, &controller, 5u, 0u); /* return to Table */
    assert(ui.app == CALCULATOR_UI_APP_TABLE);
    assert(ui.table_type == 0u);
    assert(strcmp(controller.functions[0], "x+7") == 0);
    assert(strcmp(ui.advanced_fields[2], "1") == 0);
    assert(strcmp(ui.advanced_fields[3], "5") == 0);
    assert(strcmp(ui.advanced_fields[4], "1") == 0);
    assert(ui.table_count == 0u);

    strcpy(controller.functions[0], "x+7");
    strcpy(ui.advanced_fields[0], "x+7");
    strcpy(ui.advanced_fields[2], "-4");
    strcpy(ui.advanced_fields[3], "4");
    strcpy(ui.advanced_fields[4], "2");
    ui.table_count = 2u;
    ui.output = CALCULATOR_UI_OUTPUT_MATH_DECIMAL;
    ui.pending_action = CALCULATOR_UI_ACTION_SETUP_CHANGED;
    (void)calculator_controller_process(&controller);
    assert(ui.table_count == 0u && controller.functions[0][0] == 'x');
    assert(strcmp(ui.advanced_fields[2], "-4") == 0);
    assert(strcmp(ui.advanced_fields[3], "4") == 0);
    assert(strcmp(ui.advanced_fields[4], "2") == 0);

    ui.table_count = 2u;
    ui.output = CALCULATOR_UI_OUTPUT_LINEAR_DECIMAL;
    ui.pending_action = CALCULATOR_UI_ACTION_SETUP_CHANGED;
    (void)calculator_controller_process(&controller);
    assert(ui.table_count == 0u && controller.functions[0][0] == '\0');
    assert(strcmp(ui.advanced_fields[2], "-4") == 0);
    assert(strcmp(ui.advanced_fields[3], "4") == 0);
    assert(strcmp(ui.advanced_fields[4], "2") == 0);

    /* AC returns to function input with the formula, range and type intact. */
    strcpy(ui.advanced_fields[0], "x^2");
    strcpy(ui.advanced_fields[2], "-9");
    strcpy(ui.advanced_fields[3], "9");
    strcpy(ui.advanced_fields[4], "3");
    ui.verify_enabled = true;
    calculator_ui_set_verification_state(&ui, CALCULATOR_UI_APP_TABLE, true);
    ui.pending_action = CALCULATOR_UI_ACTION_ADVANCED_EVALUATE;
    (void)calculator_controller_process(&controller);
    assert(ui.screen == CALCULATOR_UI_SCREEN_ADVANCED_RESULT);
    press(&ui, &controller, 5u, 4u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_ADVANCED);
    assert(ui.table_count == 0u && !ui.table_range_editing);
    assert(ui.verify_enabled && calculator_ui_verification_state(
        &ui, CALCULATOR_UI_APP_TABLE));
    assert(ui.table_type == 0u);
    assert(controller.functions[0][0] == '\0');
    assert(strcmp(ui.advanced_fields[0], "x^2") == 0 && ui.advanced_fields[1][0] == '\0');
    assert(strcmp(ui.advanced_fields[2], "-9") == 0);
    assert(strcmp(ui.advanced_fields[3], "9") == 0);
    assert(strcmp(ui.advanced_fields[4], "3") == 0);

    ui.verify_enabled = false;
    assert(ui.cursor == 0u);
    press(&ui, &controller, 7u, 1u); /* insert 2 at the start */
    assert(strcmp(ui.advanced_fields[0], "2x^2") == 0 && ui.cursor == 1u);
    press(&ui, &controller, 5u, 3u); /* delete the inserted 2 */
    assert(strcmp(ui.advanced_fields[0], "x^2") == 0 && ui.cursor == 0u);
    press(&ui, &controller, 5u, 4u); /* clear f(x) */
    press(&ui, &controller, 1u, 5u); /* X */
    press(&ui, &controller, 2u, 2u); /* square */
    assert(strcmp(ui.advanced_fields[0], "x^2") == 0);
    for (uint8_t field = 0u; field < 4u; ++field) press(&ui, &controller, 8u, 4u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_ADVANCED_RESULT && ui.table_count == 7u);
    assert(strcmp(ui.advanced_result, "-9:81\n-6:36\n-3:9\n0:0") == 0);
}

static void test_matrix_integer_powers(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    const double values[4] = {1.0, 2.0, 3.0, 4.0};
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    ui.app = CALCULATOR_UI_APP_MATRIX;
    assert(calculator_matrix_set(&controller.engine.matrix[0], 2u, 2u,
                                 values) == CALC_OK);
    strcpy(ui.expression, "MatA^2");
    ui.cursor = (uint16_t)strlen(ui.expression);
    press(&ui, &controller, 8u, 4u);
    assert(!ui.error && ui.screen == CALCULATOR_UI_SCREEN_MATRIX_VIEWER);
    assert(controller.engine.matrix_ans.value[0][0] == 7.0);
    assert(controller.engine.matrix_ans.value[0][1] == 10.0);
    assert(controller.engine.matrix_ans.value[1][0] == 15.0);
    assert(controller.engine.matrix_ans.value[1][1] == 22.0);

    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    strcpy(ui.expression, "MatA^3");
    ui.cursor = (uint16_t)strlen(ui.expression);
    press(&ui, &controller, 8u, 4u);
    assert(!ui.error && controller.engine.matrix_ans.value[0][0] == 37.0);
    assert(controller.engine.matrix_ans.value[1][1] == 118.0);

    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    strcpy(ui.expression, "MatA^0");
    ui.cursor = (uint16_t)strlen(ui.expression);
    press(&ui, &controller, 8u, 4u);
    assert(!ui.error && controller.engine.matrix_ans.value[0][0] == 1.0);
    assert(controller.engine.matrix_ans.value[0][1] == 0.0);

    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    strcpy(ui.expression, "Id(5)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    press(&ui, &controller, 8u, 4u);
    assert(ui.error); /* CW identity matrix dimensions are limited to 1..4 */
    calculator_controller_deinit(&controller);
}

static void test_matrix_answer_memory_clears_on_app_change(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    double values[] = {1.0, 2.0, 3.0, 4.0};
    calc_decimal_t vector_decimals[3];
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    assert(calculator_matrix_set(&controller.engine.matrix[0], 2u, 2u,
                                 values) == CALC_OK);

    ui.app = CALCULATOR_UI_APP_MATRIX;
    ui.pending_action = CALCULATOR_UI_ACTION_APP_CHANGED;
    (void)calculator_controller_process(&controller);
    controller.engine.matrix_ans = controller.engine.matrix[0];
    assert(controller.engine.matrix_ans.rows == 2u);

    ui.app = CALCULATOR_UI_APP_CALCULATE;
    ui.pending_action = CALCULATOR_UI_ACTION_APP_CHANGED;
    (void)calculator_controller_process(&controller);
    assert(controller.engine.matrix_ans.rows == 0u);
    assert(controller.engine.matrix_ans.columns == 0u);
    assert(controller.engine.matrix[0].rows == 2u);
    assert(controller.engine.matrix[0].value[1][1] == 4.0);

    ui.app = CALCULATOR_UI_APP_MATRIX;
    ui.pending_action = CALCULATOR_UI_ACTION_APP_CHANGED;
    (void)calculator_controller_process(&controller);
    controller.engine.matrix_ans = controller.engine.matrix[0];
    ui.pending_action = CALCULATOR_UI_ACTION_APP_CHANGED;
    (void)calculator_controller_process(&controller);
    assert(controller.engine.matrix_ans.rows == 2u);

    ui.pending_action = CALCULATOR_UI_ACTION_RESET_SETTINGS_DATA;
    (void)calculator_controller_process(&controller);
    assert(controller.engine.matrix_ans.rows == 0u);
    assert(controller.engine.matrix[0].rows == 0u);

    assert(calculator_matrix_set(&controller.engine.matrix[1], 2u, 2u,
                                 values) == CALC_OK);
    controller.engine.matrix_ans = controller.engine.matrix[1];
    assert(calculator_engine_eval_simple_cw_decimal(&controller.engine,
        "1/3", &vector_decimals[0]) == CALC_OK);
    assert(calculator_engine_eval_simple_cw_decimal(&controller.engine,
        "2", &vector_decimals[1]) == CALC_OK);
    assert(calculator_engine_eval_simple_cw_decimal(&controller.engine,
        "0", &vector_decimals[2]) == CALC_OK);
    assert(calculator_engine_sync_vector_decimal_cw_v1(&controller.engine,
        0u, 2u, vector_decimals) == CALC_OK);
    controller.engine.vector_ans = controller.engine.vector[0];
    memcpy(controller.engine.decimal_vector_ans, vector_decimals,
           sizeof(vector_decimals));
    controller.engine.decimal_vector_ans_valid = true;
    controller.engine.variable[0] = 12.0;
    controller.engine.extra_variable[0] = 13.0;
    controller.engine.ans = 14.0;
    controller.engine.complex_ans.real = 15.0;
    controller.engine.complex_ans.imag = 16.0;
    calculator_controller_clear_power_cycle_memories(&controller);
    assert(controller.engine.matrix[0].rows == 0u);
    assert(controller.engine.matrix[1].rows == 0u);
    assert(controller.engine.matrix_ans.rows == 0u);
    assert(controller.engine.vector[0].dimension == 0u);
    assert(controller.engine.vector_ans.dimension == 0u);
    assert(controller.engine.decimal_vector_valid_mask == 0u &&
           !controller.engine.decimal_vector_ans_valid);
    assert(memcmp(controller.engine.decimal_vector,
                  (calc_decimal_compact_t[CALC_ENGINE_VECTOR_SLOTS][3]){0},
                  sizeof(controller.engine.decimal_vector)) == 0);
    assert(memcmp(controller.engine.decimal_vector_ans,
                  (calc_decimal_t[3]){0},
                  sizeof(controller.engine.decimal_vector_ans)) == 0);
    assert(controller.engine.variable[0] == 0.0);
    assert(controller.engine.extra_variable[0] == 0.0);
    assert(controller.engine.ans == 0.0);
    assert(controller.engine.complex_ans.real == 0.0 &&
           controller.engine.complex_ans.imag == 0.0);
    calculator_controller_deinit(&controller);
}

static void test_vector_result_uses_selected_number_format(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    calc_decimal_t vector_values[3];
    calc_decimal_t third;
    calc_decimal_t copied;
    calc_decimal_t product;
    double product_value = 0.0;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    assert(calculator_engine_eval_simple_cw_decimal(&controller.engine,
        "1/3", &third) == CALC_OK);
    assert(calculator_engine_eval_simple_cw_decimal(&controller.engine,
        "2", &vector_values[1]) == CALC_OK);
    assert(calculator_engine_eval_simple_cw_decimal(&controller.engine,
        "0", &vector_values[2]) == CALC_OK);
    vector_values[0] = third;
    assert(calculator_engine_sync_vector_decimal_cw_v1(&controller.engine,
        0u, 2u, vector_values) == CALC_OK);
    ui.app = CALCULATOR_UI_APP_VECTOR;
    ui.number_format = 2u;
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    strcpy(ui.expression, "VctA");
    ui.cursor = (uint16_t)strlen(ui.expression);
    press(&ui, &controller, 8u, 4u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_VECTOR_VIEWER &&
           strcmp(ui.matrix_snapshot[0], "0.33") == 0 &&
           strcmp(ui.matrix_snapshot[1], "2.00") == 0);
    ui.screen = CALCULATOR_UI_SCREEN_VECTOR_EDITOR;
    ui.matrix_target = 0u;
    ui.matrix_rows = 1u;
    ui.matrix_columns = 2u;
    ui.matrix_row = 0u;
    ui.matrix_column = 0u;
    calculator_ui_matrix_refresh_input(&ui);
    assert(!ui.matrix_cell_input_dirty);
    ui.number_format = 0u; /* Change output setting while the displayed cell is open. */
    press(&ui, &controller, 8u, 4u); /* confirm unchanged Fix2 cell */
    assert(fabs(controller.engine.vector[0].value[0] - 1.0 / 3.0) < 1e-15);
    assert(calculator_engine_get_vector_component_decimal_cw_v1(
        &controller.engine, 0u, 0u, &copied) == CALC_OK);
    assert(memcmp(&copied, &third, sizeof(copied)) == 0);

    /* STO from a clean Fix2 editor cell must copy its typed value, not 0.33. */
    ui.matrix_column = 0u;
    ui.number_format = 2u;
    ui.screen = CALCULATOR_UI_SCREEN_VECTOR_EDITOR;
    calculator_ui_matrix_refresh_input(&ui);
    assert(!ui.matrix_cell_input_dirty);
    press(&ui, &controller, 4u, 0u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_CATALOG && ui.catalog_kind == 5u);
    ui.catalog_index = 3u; /* D */
    press(&ui, &controller, 8u, 4u);
    assert(ui.catalog_kind == 7u);
    ui.catalog_index = 1u; /* assign */
    press(&ui, &controller, 8u, 4u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_VECTOR_EDITOR);
    assert(calculator_engine_get_variable_decimal_v1(&controller.engine, 'D',
        &copied) == CALC_OK);
    assert(memcmp(&copied, &third, sizeof(copied)) == 0);
    assert(calculator_engine_eval_simple_cw_decimal(&controller.engine,
        "D*3", &product) == CALC_OK);
    assert(calculator_engine_decimal_to_f64(&product, &product_value) == CALC_OK);
    assert(product_value == 1.0);

    ui.matrix_column = 0u;
    ui.screen = CALCULATOR_UI_SCREEN_VECTOR_EDITOR;
    strcpy(ui.matrix_cell_input, "0.33");
    ui.matrix_cell_input_dirty = true;
    press(&ui, &controller, 8u, 4u); /* explicit edited value is committed */
    assert(controller.engine.vector[0].value[0] == 0.33);
    assert(calculator_engine_get_vector_component_decimal_cw_v1(
        &controller.engine, 0u, 0u, &copied) == CALC_OK);
    assert(calculator_engine_decimal_to_f64(&copied, &product_value) == CALC_OK);
    assert(product_value == 0.33);
    ui.screen = CALCULATOR_UI_SCREEN_VECTOR_EDITOR;
    strcpy(ui.matrix_cell_input, "0.34");
    ui.matrix_cell_input_dirty = true;
    press(&ui, &controller, 5u, 4u); /* cancel the draft */
    assert(controller.engine.vector[0].value[0] == 0.33);
}

static void test_vector_angle_decimal_path(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    const double left[2] = {1.0, 0.0};
    const double right[2] = {1.0, 1.0e-13};
    calc_decimal_t preserved_decimal;
    double result;

    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    ui.app = CALCULATOR_UI_APP_VECTOR;
    ui.pending_action = CALCULATOR_UI_ACTION_APP_CHANGED;
    (void)calculator_controller_process(&controller);
    enable_test_numeric_workspace(&controller);
    assert(calculator_vector_set(&controller.engine.vector[0], 2u, left) == CALC_OK);
    assert(calculator_vector_set(&controller.engine.vector[1], 2u, right) == CALC_OK);
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    strcpy(ui.expression, "AngleV(VctA,VctB)");
    ui.cursor = (uint16_t)strlen(ui.expression);

    press(&ui, &controller, 8u, 4u);

    assert(ui.screen == CALCULATOR_UI_SCREEN_CALCULATE && ui.result_valid);
    assert(controller.scalar_result_decimal_valid);
    assert(calculator_engine_decimal_to_f64(&controller.scalar_result_decimal,
                                             &result) == CALC_OK);
    assert(result > 5.7e-12 && result < 5.8e-12);
    assert((controller.engine.decimal_valid_mask & 1u) != 0u);
    assert(numeric_workspace_size == 0u);

    assert(calculator_engine_decimal_from_f64(123.0, &preserved_decimal) == CALC_OK);
    assert(calculator_engine_sync_decimal_ans_v1(&controller.engine,
                                                  &preserved_decimal) == CALC_OK);
    calculator_controller_set_workspace_allocator(&controller,
        reject_any_workspace, test_workspace_noop_release, NULL);
    ui.error = false;
    ui.result_valid = false;
    press(&ui, &controller, 8u, 4u);
    assert(ui.error);
    assert(controller.engine.ans == 123.0 &&
           controller.engine.decimal_ans.sign == preserved_decimal.sign &&
           controller.engine.decimal_ans.exponent == preserved_decimal.exponent &&
           memcmp(controller.engine.decimal_ans.digits,
                  preserved_decimal.digits, sizeof(preserved_decimal.digits)) == 0);
}

static void test_vector_variable_workflow(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    double typed_dot;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    ui.app = CALCULATOR_UI_APP_VECTOR;
    ui.pending_action = CALCULATOR_UI_ACTION_APP_CHANGED;
    (void)calculator_controller_process(&controller);

    assert(ui.screen == CALCULATOR_UI_SCREEN_VECTOR_TARGET);
    press(&ui, &controller, 5u, 4u); /* leave initial definition list */
    press(&ui, &controller, 1u, 1u); /* D991 vector catalog */
    assert(ui.screen == CALCULATOR_UI_SCREEN_CATALOG && ui.catalog_kind == 11u);
    press(&ui, &controller, 8u, 4u); /* insert VctA */
    assert(strcmp(ui.expression, "VctA") == 0);
    press(&ui, &controller, 5u, 4u); /* clear expression */

    press(&ui, &controller, 0u, 0u); /* SHIFT */
    press(&ui, &controller, 1u, 0u); /* SHIFT+OPTN: VctA-D list */
    assert(ui.screen == CALCULATOR_UI_SCREEN_VECTOR_TARGET);
    press(&ui, &controller, 8u, 4u); /* choose VctA */
    assert(ui.screen == CALCULATOR_UI_SCREEN_VECTOR_DIMENSIONS);
    press(&ui, &controller, 7u, 2u); /* dimension 3 opens editor */
    assert(ui.screen == CALCULATOR_UI_SCREEN_VECTOR_EDITOR);
    assert(controller.engine.vector[0].dimension == 3u);

    press(&ui, &controller, 7u, 0u); /* VctA[1] = 1E+0 */
    press(&ui, &controller, 8u, 2u); /* exponent */
    press(&ui, &controller, 7u, 3u); /* positive exponent sign */
    press(&ui, &controller, 8u, 0u); /* exponent zero */
    press(&ui, &controller, 8u, 4u);
    press(&ui, &controller, 7u, 1u); /* VctA[2] = 2E-0 */
    press(&ui, &controller, 8u, 2u); /* exponent */
    press(&ui, &controller, 3u, 0u); /* negative exponent sign */
    press(&ui, &controller, 8u, 0u); /* exponent zero */
    press(&ui, &controller, 8u, 4u);
    press(&ui, &controller, 7u, 2u); /* VctA[3] = 3 */
    press(&ui, &controller, 8u, 4u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_VECTOR_EDITOR && ui.matrix_column == 2u);
    assert(controller.engine.vector[0].value[0] == 1.0);
    assert(controller.engine.vector[0].value[1] == 2.0);
    assert(controller.engine.vector[0].value[2] == 3.0);
    assert(ui.vector_dimensions[0] == 3u);

    press(&ui, &controller, 0u, 3u); /* up to the second component */
    assert(ui.matrix_column == 1u);
    press(&ui, &controller, 1u, 2u); /* down to the third component */
    assert(ui.matrix_column == 2u);
    press(&ui, &controller, 5u, 4u); /* AC returns to vector calculation */
    assert(ui.screen == CALCULATOR_UI_SCREEN_CALCULATE);
    press(&ui, &controller, 0u, 0u);
    press(&ui, &controller, 1u, 0u); /* SHIFT+OPTN opens vector management */
    press(&ui, &controller, 8u, 4u); /* reselect VctA */
    assert(ui.screen == CALCULATOR_UI_SCREEN_VECTOR_TARGET_OPTIONS);
    press(&ui, &controller, 7u, 1u); /* select Edit */
    assert(ui.screen == CALCULATOR_UI_SCREEN_VECTOR_DIMENSIONS);
    assert(ui.matrix_rows == 3u);
    press(&ui, &controller, 8u, 4u); /* edit existing vector */
    assert(ui.screen == CALCULATOR_UI_SCREEN_VECTOR_EDITOR);
    assert(strstr(ui.matrix_snapshot[0], "1") != NULL);
    assert(strstr(ui.matrix_snapshot[1], "2") != NULL);
    assert(strstr(ui.matrix_snapshot[2], "3") != NULL);
    press(&ui, &controller, 5u, 2u); /* first digit replaces selected value 1 */
    assert(strcmp(ui.matrix_cell_input, "9") == 0);
    press(&ui, &controller, 8u, 4u);
    assert(controller.engine.vector[0].value[0] == 9.0);
    assert(ui.screen == CALCULATOR_UI_SCREEN_VECTOR_EDITOR && ui.matrix_column == 1u);
    press(&ui, &controller, 4u, 0u); /* STO the highlighted editor value 2 */
    assert(ui.screen == CALCULATOR_UI_SCREEN_CATALOG && ui.catalog_kind == 5u);
    ui.catalog_index = 3u; /* scalar variable D */
    press(&ui, &controller, 8u, 4u);
    assert(ui.catalog_kind == 7u);
    ui.catalog_index = 1u; /* assign */
    press(&ui, &controller, 8u, 4u);
    {
        double stored;
        assert(calculator_engine_get_variable(&controller.engine, 'D', &stored) == CALC_OK);
        assert(stored == 2.0);
    }
    assert(ui.screen == CALCULATOR_UI_SCREEN_VECTOR_EDITOR && ui.matrix_column == 1u);
    assert(strcmp(ui.matrix_cell_input, "2") == 0);

    {
        const double second_values[3] = {1.0, 1.0, 1.0};
        assert(calculator_vector_set(&controller.engine.vector[1], 3u,
                                     second_values) == CALC_OK);
    }
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    strcpy(ui.expression, "VctA+VctB");
    ui.cursor = (uint16_t)strlen(ui.expression);
    press(&ui, &controller, 8u, 4u); /* vector addition -> VctAns */
    assert(ui.screen == CALCULATOR_UI_SCREEN_VECTOR_VIEWER);
    assert(controller.engine.vector_ans.dimension == 3u);
    assert(controller.engine.vector_ans.value[0] == 10.0);
    assert(controller.engine.vector_ans.value[1] == 3.0);
    assert(controller.engine.vector_ans.value[2] == 4.0);

    press(&ui, &controller, 8u, 4u); /* resume vector expression */
    press(&ui, &controller, 5u, 4u); /* clear expression */
    strcpy(ui.expression, "2*VctAns");
    ui.cursor = (uint16_t)strlen(ui.expression);
    press(&ui, &controller, 8u, 4u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_VECTOR_VIEWER);
    assert(controller.engine.vector_ans.value[0] == 20.0);
    assert(controller.engine.vector_ans.value[1] == 6.0);
    assert(controller.engine.vector_ans.value[2] == 8.0);
    assert(controller.engine.decimal_vector_ans_valid);

    press(&ui, &controller, 8u, 4u);
    press(&ui, &controller, 5u, 4u);
    strcpy(ui.expression, "1E-13*VctA");
    ui.cursor = (uint16_t)strlen(ui.expression);
    press(&ui, &controller, 8u, 4u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_VECTOR_VIEWER);
    assert(fabs(controller.engine.vector_ans.value[0] - 9.0e-13) < 1.0e-26);
    assert(fabs(controller.engine.vector_ans.value[1] - 2.0e-13) < 1.0e-26);
    assert(controller.engine.decimal_vector_ans_valid);

    press(&ui, &controller, 8u, 4u);
    press(&ui, &controller, 5u, 4u);
    strcpy(ui.expression, "DotP(VctAns,VctAns)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    press(&ui, &controller, 8u, 4u);
    assert(ui.result_valid && controller.scalar_result_decimal_valid);
    assert(calculator_engine_decimal_to_f64(&controller.scalar_result_decimal,
                                             &typed_dot) == CALC_OK);
    assert(typed_dot > 9.3e-25 && typed_dot < 9.5e-25);

    press(&ui, &controller, 8u, 4u);
    press(&ui, &controller, 5u, 4u);
    strcpy(ui.expression, "DotP(VctA,VctB)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    press(&ui, &controller, 8u, 4u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_CALCULATE);
    assert(ui.result_valid && fabs(strtod(ui.result, NULL) - 14.0) < 1e-12);

    press(&ui, &controller, 5u, 4u);
    strcpy(ui.expression, "CrossP(VctA,VctB)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    press(&ui, &controller, 8u, 4u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_VECTOR_VIEWER);
    assert(controller.engine.vector_ans.value[0] == -1.0);
    assert(controller.engine.vector_ans.value[1] == -6.0);
    assert(controller.engine.vector_ans.value[2] == 7.0);

    press(&ui, &controller, 7u, 3u); /* VctAns + continues directly */
    assert(ui.screen == CALCULATOR_UI_SCREEN_CALCULATE);
    assert(strcmp(ui.expression, "VctAns+") == 0);
    press(&ui, &controller, 5u, 4u);
    strcpy(ui.expression, "UnitV(VctB)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    press(&ui, &controller, 8u, 4u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_VECTOR_VIEWER);
    assert(fabs(controller.engine.vector_ans.value[0] - 1.0 / sqrt(3.0)) < 1e-12);

    press(&ui, &controller, 8u, 4u);
    press(&ui, &controller, 5u, 4u);
    strcpy(ui.expression, "AngleV(VctA,VctB)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    press(&ui, &controller, 8u, 4u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_CALCULATE);
    assert(ui.result_valid && strtod(ui.result, NULL) > 0.0);

    /* STO stores the highlighted VctAns scalar; SHIFT+STO copies the vector. */
    ui.expression[0] = '\0';
    ui.matrix_view_target = CALCULATOR_UI_MATRIX_ANSWER_TARGET;
    ui.screen = CALCULATOR_UI_SCREEN_VECTOR_VIEWER;
    press(&ui, &controller, 4u, 0u); /* STO highlighted scalar */
    assert(ui.screen == CALCULATOR_UI_SCREEN_CATALOG && ui.catalog_kind == 5u);
    ui.catalog_index = 2u; /* scalar variable C */
    press(&ui, &controller, 8u, 4u);
    assert(ui.catalog_kind == 7u);
    ui.catalog_index = 1u; /* assign */
    press(&ui, &controller, 8u, 4u);
    {
        double stored;
        assert(calculator_engine_get_variable(&controller.engine, 'C', &stored) == CALC_OK);
        assert(fabs(stored - 1.0 / sqrt(3.0)) < 1e-12);
    }
    assert(ui.screen == CALCULATOR_UI_SCREEN_VECTOR_VIEWER);
    press(&ui, &controller, 0u, 0u); /* SHIFT */
    press(&ui, &controller, 4u, 0u); /* SHIFT+STO: copy vector */
    assert(ui.screen == CALCULATOR_UI_SCREEN_VECTOR_TARGET && ui.vector_copy_mode);
    press(&ui, &controller, 6u, 0u); /* VctD */
    assert(ui.screen == CALCULATOR_UI_SCREEN_VECTOR_EDITOR);
    assert(controller.engine.vector[3].dimension == 3u);
    assert(fabs(controller.engine.vector[3].value[0] - 1.0 / sqrt(3.0)) < 1e-12);
    assert(fabs(controller.engine.vector[3].value[1] - 1.0 / sqrt(3.0)) < 1e-12);
    assert(fabs(controller.engine.vector[3].value[2] - 1.0 / sqrt(3.0)) < 1e-12);

    /* A defined vector exposes New/Edit/Delete/Copy options. */
    press(&ui, &controller, 0u, 0u);
    press(&ui, &controller, 1u, 0u); /* SHIFT+OPTN opens vector management */
    press(&ui, &controller, 6u, 0u); /* select VctD */
    assert(ui.screen == CALCULATOR_UI_SCREEN_VECTOR_TARGET_OPTIONS);
    press(&ui, &controller, 6u, 0u); /* select Copy option */
    assert(ui.screen == CALCULATOR_UI_SCREEN_VECTOR_TARGET && ui.vector_copy_mode);
    press(&ui, &controller, 5u, 0u); /* copy VctD to VctA */
    assert(fabs(controller.engine.vector[0].value[0] - 1.0 / sqrt(3.0)) < 1e-12);
    assert(fabs(controller.engine.vector[0].value[1] - 1.0 / sqrt(3.0)) < 1e-12);
    assert(fabs(controller.engine.vector[0].value[2] - 1.0 / sqrt(3.0)) < 1e-12);

    press(&ui, &controller, 0u, 0u);
    press(&ui, &controller, 1u, 0u); /* SHIFT+OPTN opens vector management */
    press(&ui, &controller, 6u, 0u); /* select VctD */
    assert(ui.screen == CALCULATOR_UI_SCREEN_VECTOR_TARGET_OPTIONS);
    press(&ui, &controller, 7u, 0u); /* New */
    assert(ui.screen == CALCULATOR_UI_SCREEN_VECTOR_DIMENSIONS);
    press(&ui, &controller, 7u, 1u); /* choose 2D */
    press(&ui, &controller, 8u, 4u);
    assert(controller.engine.vector[3].dimension == 2u);
    assert(controller.engine.vector[3].value[0] == 0.0 &&
           controller.engine.vector[3].value[1] == 0.0);

    press(&ui, &controller, 0u, 0u);
    press(&ui, &controller, 1u, 0u); /* SHIFT+OPTN opens vector management */
    press(&ui, &controller, 6u, 0u); /* select VctD */
    assert(ui.screen == CALCULATOR_UI_SCREEN_VECTOR_TARGET_OPTIONS);
    press(&ui, &controller, 7u, 2u); /* Delete */
    assert(controller.engine.vector[3].dimension == 0u);
    assert(ui.vector_dimensions[3] == 0u);

    {
        const double first_values[3] = {1.0, 1.0, 0.0};
        const double second_values[3] = {1.0, -1.0 + 1.0e-13, 0.0};
        calc_decimal_t first_decimal[3];
        calc_decimal_t second_decimal[3];
        for (uint8_t index = 0u; index < 3u; ++index) {
            assert(calculator_engine_decimal_from_f64(first_values[index],
                                                       &first_decimal[index]) == CALC_OK);
            assert(calculator_engine_decimal_from_f64(second_values[index],
                                                       &second_decimal[index]) == CALC_OK);
        }
        assert(calculator_engine_sync_vector_decimal_cw_v1(&controller.engine,
            0u, 2u, first_decimal) == CALC_OK);
        assert(calculator_engine_sync_vector_decimal_cw_v1(&controller.engine,
            1u, 2u, second_decimal) == CALC_OK);
    }
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    strcpy(ui.expression, "DotP(VctA,VctB)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    press(&ui, &controller, 8u, 4u);
    {
        double decimal_dot = 0.0;
        assert(ui.result_valid && controller.scalar_result_decimal_valid &&
               strcmp(ui.result, "0") != 0);
        assert(calculator_engine_decimal_to_f64(
            &controller.scalar_result_decimal, &decimal_dot) == CALC_OK);
        assert(decimal_dot > 9.9e-14 && decimal_dot < 1.01e-13);
    }
    strcpy(ui.expression, "Abs(VctA)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    press(&ui, &controller, 8u, 4u);
    {
        double decimal_magnitude = 0.0;
        assert(ui.result_valid && controller.scalar_result_decimal_valid);
        assert(calculator_engine_decimal_to_f64(
            &controller.scalar_result_decimal, &decimal_magnitude) == CALC_OK);
        assert(fabs(decimal_magnitude - sqrt(2.0)) < 1.0e-14);
    }
    {
        calc_decimal_t values[3];
        assert(calculator_engine_eval_simple_cw_decimal(&controller.engine,
            "3", &values[0]) == CALC_OK);
        assert(calculator_engine_eval_simple_cw_decimal(&controller.engine,
            "4", &values[1]) == CALC_OK);
        assert(calculator_engine_eval_simple_cw_decimal(&controller.engine,
            "0", &values[2]) == CALC_OK);
        assert(calculator_engine_sync_vector_decimal_cw_v1(
            &controller.engine, 0u, 3u, values) == CALC_OK);
    }
    strcpy(ui.expression, "UnitV(VctA)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    press(&ui, &controller, 8u, 4u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_VECTOR_VIEWER &&
           controller.engine.decimal_vector_ans_valid);
    press(&ui, &controller, 8u, 4u); /* continue from VctAns viewer */
    assert(ui.screen == CALCULATOR_UI_SCREEN_CALCULATE);
    strcpy(ui.expression, "DotP(VctAns,VctAns)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    press(&ui, &controller, 8u, 4u);
    {
        double unit_dot = 0.0;
        assert(ui.result_valid && controller.scalar_result_decimal_valid);
        assert(calculator_engine_decimal_to_f64(
            &controller.scalar_result_decimal, &unit_dot) == CALC_OK);
        assert(fabs(unit_dot - 1.0) < 1.0e-30);
    }
    ui.screen = CALCULATOR_UI_SCREEN_VECTOR_VIEWER;
    ui.matrix_view_target = CALC_ENGINE_VECTOR_SLOTS;
    ui.matrix_column = 0u;
    press(&ui, &controller, 4u, 0u); /* STO uses the Decimal VctAns component. */
    ui.catalog_index = 4u; /* E */
    press(&ui, &controller, 8u, 4u);
    ui.catalog_index = 1u; /* assign */
    press(&ui, &controller, 8u, 4u);
    {
        calc_decimal_t assigned;
        assert(calculator_engine_get_variable_decimal_v1(
            &controller.engine, 'E', &assigned) == CALC_OK);
        assert(memcmp(&assigned, &controller.engine.decimal_vector_ans[0],
                      sizeof(assigned)) == 0);
    }

    ui.app = CALCULATOR_UI_APP_CALCULATE;
    ui.pending_action = CALCULATOR_UI_ACTION_APP_CHANGED;
    (void)calculator_controller_process(&controller);
    assert(controller.engine.vector_ans.dimension == 0u &&
           !controller.engine.decimal_vector_ans_valid);
    {
        calc_decimal_t retained;
        assert((controller.engine.decimal_vector_valid_mask & 1u) != 0u &&
               (controller.engine.decimal_vector_valid_mask & 8u) == 0u);
        assert(calculator_engine_get_vector_component_decimal_cw_v1(
            &controller.engine, 0u, 0u, &retained) == CALC_OK);
        assert(retained.sign == 1u && retained.digits[0] == 3u);
    }
}

static void test_matrix_variable_workflow(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    double value;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    press(&ui, &controller, 0u, 4u); /* open HOME */
    press(&ui, &controller, 6u, 0u); /* 4: Matrix */
    assert(ui.app == CALCULATOR_UI_APP_MATRIX);
    assert(ui.screen == CALCULATOR_UI_SCREEN_MATRIX_TARGET);

    press(&ui, &controller, 7u, 0u); /* define MatA */
    assert(ui.screen == CALCULATOR_UI_SCREEN_MATRIX_DIMENSIONS);
    press(&ui, &controller, 7u, 1u); /* two rows */
    press(&ui, &controller, 7u, 1u); /* two columns */
    assert(ui.screen == CALCULATOR_UI_SCREEN_MATRIX_EDITOR);
    press(&ui, &controller, 3u, 0u); /* start a negative value */
    press(&ui, &controller, 8u, 2u); /* E without a mantissa is ignored */
    assert(strcmp(ui.matrix_cell_input, "-") == 0);
    press(&ui, &controller, 5u, 3u); /* clear the partial sign */
    press(&ui, &controller, 7u, 0u); /* 1 */
    press(&ui, &controller, 8u, 2u); /* exponent */
    press(&ui, &controller, 7u, 3u); /* explicit positive exponent sign */
    press(&ui, &controller, 8u, 0u); /* 0: 1E+0 */
    press(&ui, &controller, 8u, 4u);
    press(&ui, &controller, 7u, 1u); /* 2 */
    press(&ui, &controller, 8u, 2u); /* exponent */
    press(&ui, &controller, 3u, 0u); /* negative exponent sign */
    press(&ui, &controller, 8u, 0u); /* 0: 2E-0 */
    press(&ui, &controller, 8u, 4u);
    press(&ui, &controller, 7u, 2u); /* 3 */
    press(&ui, &controller, 8u, 4u);
    press(&ui, &controller, 6u, 0u); /* 4 */
    press(&ui, &controller, 8u, 4u); /* 4th cell commits and stays selected */
    assert(ui.screen == CALCULATOR_UI_SCREEN_MATRIX_EDITOR &&
           ui.matrix_row == 1u && ui.matrix_column == 1u);
    assert(controller.engine.matrix[0].value[0][0] == 1.0);
    assert(controller.engine.matrix[0].value[0][1] == 2.0);
    assert(controller.engine.matrix[0].value[1][0] == 3.0);
    assert(controller.engine.matrix[0].value[1][1] == 4.0);

    press(&ui, &controller, 0u, 3u); /* up */
    press(&ui, &controller, 0u, 2u); /* left */
    press(&ui, &controller, 4u, 0u); /* STO highlighted matrix value */
    assert(ui.screen == CALCULATOR_UI_SCREEN_CATALOG && ui.catalog_kind == 5u);
    press(&ui, &controller, 8u, 4u); /* select scalar variable A */
    assert(ui.catalog_kind == 7u);
    ui.catalog_index = 1u; /* assignment */
    press(&ui, &controller, 8u, 4u);
    assert(calculator_engine_get_variable(&controller.engine, 'A', &value) == CALC_OK);
    assert(value == 1.0 && ui.screen == CALCULATOR_UI_SCREEN_MATRIX_EDITOR);

    press(&ui, &controller, 5u, 4u); /* editor to matrix calculation */
    assert(ui.screen == CALCULATOR_UI_SCREEN_CALCULATE);
    strcpy(ui.expression, "MatA");
    ui.cursor = (uint16_t)strlen(ui.expression);
    press(&ui, &controller, 8u, 4u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_MATRIX_VIEWER &&
           ui.matrix_view_target == CALCULATOR_UI_MATRIX_ANSWER_TARGET);
    assert(ui.matrix_row == 0u && ui.matrix_column == 0u);
    press(&ui, &controller, 5u, 4u);
    strcpy(ui.expression, "MatA+MatA");
    ui.cursor = (uint16_t)strlen(ui.expression);
    press(&ui, &controller, 8u, 4u); /* calculate into MatAns */
    assert(ui.screen == CALCULATOR_UI_SCREEN_MATRIX_VIEWER);
    assert(ui.matrix_view_target == CALCULATOR_UI_MATRIX_ANSWER_TARGET);
    assert(controller.engine.matrix_ans.value[1][1] == 8.0);

    press(&ui, &controller, 0u, 0u);
    press(&ui, &controller, 1u, 0u); /* SHIFT+OPTN: copy MatAns */
    assert(ui.screen == CALCULATOR_UI_SCREEN_MATRIX_TARGET && ui.matrix_copy_mode);
    press(&ui, &controller, 5u, 2u); /* copy to MatC */
    assert(ui.screen == CALCULATOR_UI_SCREEN_MATRIX_EDITOR);
    assert(controller.engine.matrix[2].rows == 2u &&
           controller.engine.matrix[2].columns == 2u);
    assert(controller.engine.matrix[2].value[1][1] == 8.0);

    press(&ui, &controller, 0u, 0u);
    press(&ui, &controller, 1u, 0u); /* SHIFT+OPTN opens matrix management */
    press(&ui, &controller, 8u, 4u); /* select MatA */
    assert(ui.screen == CALCULATOR_UI_SCREEN_MATRIX_TARGET_OPTIONS);
    press(&ui, &controller, 6u, 0u); /* Copy */
    assert(ui.screen == CALCULATOR_UI_SCREEN_MATRIX_TARGET && ui.matrix_copy_mode);
    press(&ui, &controller, 5u, 1u); /* copy MatA to MatB */
    assert(controller.engine.matrix[1].value[1][1] == 4.0);
    press(&ui, &controller, 0u, 0u);
    press(&ui, &controller, 1u, 0u); /* SHIFT+OPTN opens matrix management */
    press(&ui, &controller, 7u, 1u); /* select MatB */
    assert(ui.screen == CALCULATOR_UI_SCREEN_MATRIX_TARGET_OPTIONS);
    press(&ui, &controller, 7u, 2u); /* Delete */
    assert(controller.engine.matrix[1].rows == 0u &&
           controller.engine.matrix[1].columns == 0u);

    controller.engine.matrix[0].value[0][0] = -1.0;
    press(&ui, &controller, 5u, 4u); /* matrix list to calculation */
    press(&ui, &controller, 5u, 4u); /* clear prior expression */
    press(&ui, &controller, 1u, 1u); /* D991 matrix tools */
    press(&ui, &controller, 6u, 2u); /* more operations */
    press(&ui, &controller, 6u, 2u); /* matrix absolute value */
    press(&ui, &controller, 5u, 0u); /* Abs(MatA) */
    assert(strcmp(ui.expression, "Abs(MatA)") == 0);
    press(&ui, &controller, 8u, 4u); /* result in MatAns */
    assert(ui.screen == CALCULATOR_UI_SCREEN_MATRIX_VIEWER);
    assert(ui.matrix_view_target == CALCULATOR_UI_MATRIX_ANSWER_TARGET);
    assert(controller.engine.matrix_ans.value[0][0] == 1.0);
    press(&ui, &controller, 4u, 0u); /* STO highlighted MatAns element */
    assert(ui.screen == CALCULATOR_UI_SCREEN_CATALOG && ui.catalog_kind == 5u);
    ui.catalog_index = 1u; /* variable B */
    press(&ui, &controller, 8u, 4u);
    assert(ui.catalog_kind == 7u);
    ui.catalog_index = 1u; /* assignment */
    press(&ui, &controller, 8u, 4u);
    assert(calculator_engine_get_variable(&controller.engine, 'B', &value) == CALC_OK);
    assert(value == 1.0 && ui.screen == CALCULATOR_UI_SCREEN_MATRIX_VIEWER);
    press(&ui, &controller, 7u, 3u); /* MatAns + continues directly */
    assert(ui.screen == CALCULATOR_UI_SCREEN_CALCULATE);
    assert(strcmp(ui.expression, "MatAns+") == 0);
    press(&ui, &controller, 5u, 4u); /* clear expression */

    press(&ui, &controller, 0u, 0u); /* SHIFT */
    press(&ui, &controller, 1u, 0u); /* SHIFT+OPTN opens Mat list */
    assert(ui.screen == CALCULATOR_UI_SCREEN_MATRIX_TARGET);
    press(&ui, &controller, 8u, 4u); /* select MatA */
    assert(ui.screen == CALCULATOR_UI_SCREEN_MATRIX_TARGET_OPTIONS);
    press(&ui, &controller, 7u, 0u); /* New */
    assert(ui.screen == CALCULATOR_UI_SCREEN_MATRIX_DIMENSIONS);
    press(&ui, &controller, 1u, 3u); /* select column dimension */
    press(&ui, &controller, 0u, 3u); /* 2 -> 3 columns */
    press(&ui, &controller, 8u, 4u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_MATRIX_EDITOR);
    assert(controller.engine.matrix[0].rows == 2u &&
           controller.engine.matrix[0].columns == 3u);
    for (unsigned row = 0u; row < 2u; ++row)
        for (unsigned column = 0u; column < 3u; ++column)
            assert(controller.engine.matrix[0].value[row][column] == 0.0);
    calculator_controller_deinit(&controller);
}

static void test_exponential_regression_models(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    ui.app = CALCULATOR_UI_APP_STATISTICS;
    strcpy(ui.advanced_fields[0], "0,3,1,6,2,12");
    strcpy(ui.advanced_fields[2], "3");
    strcpy(ui.advanced_fields[3], "24");

    ui.advanced_operation = 4u; /* y = a*e^(b*x) */
    evaluate(&controller, &ui, CALCULATOR_UI_APP_STATISTICS);
    assert(strstr(ui.advanced_result, "a=3") != NULL);
    assert(strstr(ui.advanced_result, "b=0.693147") != NULL);
    assert(strstr(ui.advanced_result, "xhat=3") != NULL);

    ui.advanced_operation = 5u; /* y = a*b^x */
    evaluate(&controller, &ui, CALCULATOR_UI_APP_STATISTICS);
    assert(strstr(ui.advanced_result, "a=3") != NULL);
    assert(strstr(ui.advanced_result, "b=2") != NULL);
    assert(strstr(ui.advanced_result, "yhat=24") != NULL);
    assert(strstr(ui.advanced_result, "xhat=3") != NULL);
}

static void test_matrix_result_uses_selected_number_format(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    const double values[1] = {1.0 / 3.0};
    double stored;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    assert(calculator_matrix_set(&controller.engine.matrix[0], 1u, 1u,
                                 values) == CALC_OK);
    ui.app = CALCULATOR_UI_APP_MATRIX;
    ui.number_format = 2u;
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    strcpy(ui.expression, "MatA");
    ui.cursor = (uint16_t)strlen(ui.expression);
    press(&ui, &controller, 8u, 4u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_MATRIX_VIEWER &&
           strcmp(ui.matrix_snapshot[0], "0.33") == 0);
    ui.screen = CALCULATOR_UI_SCREEN_MATRIX_EDITOR;
    ui.matrix_target = 0u;
    ui.matrix_rows = 1u;
    ui.matrix_columns = 1u;
    ui.matrix_row = 0u;
    ui.matrix_column = 0u;
    calculator_ui_matrix_refresh_input(&ui);
    assert(!ui.matrix_cell_input_dirty);
    ui.number_format = 0u; /* Change output setting while the displayed cell is open. */
    press(&ui, &controller, 8u, 4u); /* confirm unchanged Fix2 cell */
    assert(fabs(controller.engine.matrix[0].value[0][0] - 1.0 / 3.0) < 1e-15);
    press(&ui, &controller, 4u, 0u); /* STO reads the stored cell, not display text. */
    ui.catalog_index = 0u;
    press(&ui, &controller, 8u, 4u);
    ui.catalog_index = 1u;
    press(&ui, &controller, 8u, 4u);
    assert(calculator_engine_get_variable(&controller.engine, 'A', &stored) ==
           CALC_OK && fabs(stored - 1.0 / 3.0) < 1e-15);
    ui.screen = CALCULATOR_UI_SCREEN_MATRIX_EDITOR;
    strcpy(ui.matrix_cell_input, "0.33");
    ui.matrix_cell_input_dirty = true;
    press(&ui, &controller, 8u, 4u); /* explicit edited value is committed */
    assert(controller.engine.matrix[0].value[0][0] == 0.33);
    ui.screen = CALCULATOR_UI_SCREEN_MATRIX_EDITOR;
    strcpy(ui.matrix_cell_input, "0.34");
    ui.matrix_cell_input_dirty = true;
    press(&ui, &controller, 5u, 4u); /* cancel the draft */
    assert(controller.engine.matrix[0].value[0][0] == 0.33);
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    strcpy(ui.expression, "Det(MatA)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    press(&ui, &controller, 8u, 4u);
    assert(ui.result_valid && strcmp(ui.result, "0.33") == 0);

    controller.engine.matrix[0].rows = 2u;
    controller.engine.matrix[0].columns = 2u;
    controller.engine.matrix[0].value[0][0] = 1.0;
    controller.engine.matrix[0].value[0][1] = 1.0;
    controller.engine.matrix[0].value[1][0] = 1.0;
    controller.engine.matrix[0].value[1][1] = 1.0 + 1.0e-13;
    strcpy(ui.expression, "Det(MatA)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    press(&ui, &controller, 8u, 4u);
    {
        double decimal_determinant = 0.0;
        assert(ui.result_valid && controller.scalar_result_decimal_valid &&
               strcmp(ui.result, "0") != 0);
        assert(calculator_engine_decimal_to_f64(
            &controller.scalar_result_decimal, &decimal_determinant) == CALC_OK);
        assert(decimal_determinant > 9.9e-14 && decimal_determinant < 1.0e-13);
    }
    press(&ui, &controller, 4u, 0u); /* Store the typed determinant in A. */
    ui.catalog_index = 0u;
    press(&ui, &controller, 8u, 4u);
    ui.catalog_index = 1u;
    press(&ui, &controller, 8u, 4u);
    {
        calc_decimal_t stored_decimal;
        assert(calculator_engine_get_variable_decimal_v1(
            &controller.engine, 'A', &stored_decimal) == CALC_OK);
        assert(memcmp(&stored_decimal, &controller.scalar_result_decimal,
                      sizeof(stored_decimal)) == 0);
    }
    calculator_controller_deinit(&controller);
}

static void test_decimal_determinant_workspace_failure_is_atomic(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    double decimal_ans = 0.0;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    controller.engine.matrix[0].rows = 1u;
    controller.engine.matrix[0].columns = 1u;
    controller.engine.matrix[0].value[0][0] = 7.0;
    assert(calculator_engine_sync_decimal_ans(&controller.engine, 42.0) == CALC_OK);
    calculator_controller_set_workspace_allocator(&controller,
        reject_any_workspace, test_workspace_noop_release, NULL);
    ui.app = CALCULATOR_UI_APP_MATRIX;
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    strcpy(ui.expression, "Det(MatA)");
    ui.cursor = (uint16_t)strlen(ui.expression);

    press(&ui, &controller, 8u, 4u);

    assert(ui.error && controller.engine.ans == 42.0 &&
           (controller.engine.decimal_valid_mask & 1u) != 0u &&
           calculator_engine_decimal_to_f64(&controller.engine.decimal_ans,
                &decimal_ans) == CALC_OK && decimal_ans == 42.0);
    calculator_controller_deinit(&controller);
}

static void run_matrix_expression(calculator_ui_t *ui,
                                  calculator_controller_t *controller,
                                  const char *expression)
{
    ui->app = CALCULATOR_UI_APP_MATRIX;
    ui->screen = CALCULATOR_UI_SCREEN_CALCULATE;
    ui->error = false;
    ui->statement_running = false;
    ui->statement_offset = 0u;
    strcpy(ui->expression, expression);
    ui->cursor = (uint16_t)strlen(expression);
    press(ui, controller, 8u, 4u);
    assert(numeric_workspace_size == 0u);
}

static void test_matrix_decimal_arithmetic_and_workspace_transactions(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    calc_matrix_t saved;
    const double row[] = {1e16, 1.0, -1e16};
    const double column[] = {1.0, 1.0, 1.0};
    const double tiny[] = {1e-20, 0.0, 0.0, 2e-20};
    const double singular[] = {1.0, 2.0, 2.0, 4.0};
    const double huge[] = {1.0, 0.0, 0.0, 9e99};
    const double jordan[] = {1.0, 1.0, 0.0, 1.0};
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    enable_test_numeric_workspace(&controller);
    assert(calculator_engine_sync_decimal_ans(&controller.engine, 42.0) == CALC_OK);
    assert(calculator_matrix_set(&controller.engine.matrix[0], 1u, 3u, row) == CALC_OK);
    assert(calculator_matrix_set(&controller.engine.matrix[1], 3u, 1u, column) == CALC_OK);
    run_matrix_expression(&ui, &controller, "MatA*MatB");
    assert(!ui.error && controller.engine.matrix_ans.value[0][0] == 1.0);
    assert(controller.engine.ans == 42.0);
    run_matrix_expression(&ui, &controller, "MatA");
    press(&ui, &controller, 1u, 3u); /* right */
    press(&ui, &controller, 1u, 3u); /* right to the third column */
    assert(ui.screen == CALCULATOR_UI_SCREEN_MATRIX_VIEWER && ui.matrix_column == 2u);
    press(&ui, &controller, 1u, 2u); /* a one-row result cannot move down */
    assert(ui.matrix_row == 0u);

    assert(calculator_matrix_set(&controller.engine.matrix[0], 2u, 2u, tiny) == CALC_OK);
    run_matrix_expression(&ui, &controller, "Inv(MatA)");
    assert(!ui.error && fabs(controller.engine.matrix_ans.value[0][0] / 1e20 - 1.0) < 1e-15);
    assert(fabs(controller.engine.matrix_ans.value[1][1] / 5e19 - 1.0) < 1e-15);
    saved = controller.engine.matrix_ans;
    assert(calculator_matrix_set(&controller.engine.matrix[0], 2u, 2u, singular) == CALC_OK);
    run_matrix_expression(&ui, &controller, "Inv(MatA)");
    assert(ui.error && memcmp(&saved, &controller.engine.matrix_ans, sizeof(saved)) == 0);

    assert(calculator_matrix_set(&controller.engine.matrix[0], 2u, 2u, huge) == CALC_OK);
    run_matrix_expression(&ui, &controller, "MatA*2");
    assert(ui.error && controller.engine.ans == 42.0);
    assert(memcmp(&saved, &controller.engine.matrix_ans, sizeof(saved)) == 0);
    assert(calculator_matrix_set(&controller.engine.matrix[0], 2u, 2u, jordan) == CALC_OK);
    run_matrix_expression(&ui, &controller, "MatA^99");
    assert(!ui.error && controller.engine.matrix_ans.value[0][1] == 99.0);
    run_matrix_expression(&ui, &controller, "MatA*2");
    assert(!ui.error && controller.engine.ans == 42.0 &&
           controller.engine.matrix_ans.value[0][1] == 2.0);
    run_matrix_expression(&ui, &controller, "Trn(MatA)");
    assert(!ui.error && controller.engine.matrix_ans.value[1][0] == 1.0);
    run_matrix_expression(&ui, &controller, "MatA+MatA");
    assert(!ui.error && controller.engine.matrix_ans.value[0][1] == 2.0);
    run_matrix_expression(&ui, &controller, "MatA-MatA");
    assert(!ui.error && controller.engine.matrix_ans.value[0][1] == 0.0);
    run_matrix_expression(&ui, &controller, "(MatA+Id(2))*Inv(MatA)");
    assert(!ui.error && controller.engine.matrix_ans.value[0][0] == 2.0 &&
           controller.engine.matrix_ans.value[0][1] == -1.0);
    run_matrix_expression(&ui, &controller, "MatA*(1/3+2/3)");
    assert(!ui.error && controller.engine.matrix_ans.value[0][1] == 1.0);
    run_matrix_expression(&ui, &controller, "MatA^-1");
    assert(!ui.error && controller.engine.matrix_ans.value[0][1] == -1.0);
    run_matrix_expression(&ui, &controller, "Det(MatA)+Det(MatA)*2");
    assert(!ui.error && controller.scalar_result_decimal_valid &&
           controller.engine.ans == 3.0);
    run_matrix_expression(&ui, &controller, "Det(MatA)->A");
    assert(!ui.error && controller.engine.variable[0] == 1.0);
    run_matrix_expression(&ui, &controller, "Det(MatA):Det(MatA)+2");
    assert(!ui.error && ui.statement_running && ui.statement_offset != 0u);
    press(&ui, &controller, 8u, 4u);
    assert(!ui.error && !ui.statement_running && controller.engine.ans == 3.0 &&
           numeric_workspace_size == 0u);
    assert(calculator_engine_sync_decimal_ans(&controller.engine, 42.0) == CALC_OK);
    saved = controller.engine.matrix_ans;
    run_matrix_expression(&ui, &controller, "MatA->A");
    assert(ui.error && controller.engine.ans == 42.0 &&
           controller.engine.variable[0] == 1.0 &&
           memcmp(&saved, &controller.engine.matrix_ans, sizeof(saved)) == 0);
    calculator_controller_set_workspace_allocator(&controller,
        reject_any_workspace, test_workspace_noop_release, NULL);
    run_matrix_expression(&ui, &controller, "Inv(MatA)");
    assert(ui.error && controller.engine.ans == 42.0 &&
           memcmp(&saved, &controller.engine.matrix_ans, sizeof(saved)) == 0);
    calculator_controller_deinit(&controller);
    assert(matrix_bank_workspace_size == 0u);
}

static void test_matrix_cw_limits_reject_generic_state_before_writing(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    calc_matrix_t saved;
    const double original[] = {1.0, 2.0, 3.0, 4.0};
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    ui.app = CALCULATOR_UI_APP_MATRIX;
    assert(calculator_engine_sync_decimal_ans(&controller.engine, 42.0) == CALC_OK);
    assert(calculator_matrix_set(&controller.engine.matrix[0], 2u, 2u, original) == CALC_OK);
    saved = controller.engine.matrix[0];
    ui.matrix_target = 0u;
    ui.matrix_rows = 5u;
    ui.matrix_columns = 1u;
    ui.pending_action = CALCULATOR_UI_ACTION_MATRIX_DIMENSIONS_COMMIT;
    (void)calculator_controller_process(&controller);
    assert(ui.error && memcmp(&saved, &controller.engine.matrix[0], sizeof(saved)) == 0);

    ui.error = false;
    ui.matrix_row = 2u;
    ui.matrix_column = 0u;
    ui.matrix_cell_input_dirty = true;
    strcpy(ui.matrix_cell_input, "7");
    ui.pending_action = CALCULATOR_UI_ACTION_MATRIX_CELL_COMMIT;
    (void)calculator_controller_process(&controller);
    assert(ui.error && controller.engine.ans == 42.0);
    assert(memcmp(&saved, &controller.engine.matrix[0], sizeof(saved)) == 0);

    ui.error = false;
    ui.matrix_row = 0u;
    ui.matrix_column = 0u;
    strcpy(ui.matrix_cell_input, "7");
    ui.pending_action = CALCULATOR_UI_ACTION_MATRIX_CELL_COMMIT;
    (void)calculator_controller_process(&controller);
    assert(!ui.error && controller.engine.matrix[0].value[0][0] == 7.0);
    assert(controller.engine.ans == 42.0);
    saved = controller.engine.matrix[0];

    controller.engine.matrix[1].rows = 5u; /* legal generic, outside CW */
    controller.engine.matrix[1].columns = 1u;
    ui.error = false;
    ui.matrix_target = 1u;
    ui.pending_action = CALCULATOR_UI_ACTION_MATRIX_TARGET_SELECTED;
    (void)calculator_controller_process(&controller);
    assert(ui.error && controller.engine.matrix[1].rows == 5u);
    ui.error = false;
    ui.matrix_target = 0u;
    ui.matrix_copy_source = 1u;
    ui.pending_action = CALCULATOR_UI_ACTION_MATRIX_COPY_TO_TARGET;
    (void)calculator_controller_process(&controller);
    assert(ui.error && memcmp(&saved, &controller.engine.matrix[0], sizeof(saved)) == 0);
    calculator_controller_deinit(&controller);
}

static void test_matrix_decimal_cells_copy_and_cross_result_precision(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    calc_decimal_t expected;
    calc_decimal_t stored;
    const double zero[] = {0.0};
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    ui.app = CALCULATOR_UI_APP_MATRIX;
    ui.pending_action = CALCULATOR_UI_ACTION_APP_CHANGED;
    (void)calculator_controller_process(&controller);
    ui.number_format = 2u;
    ui.matrix_rows = ui.matrix_columns = 1u;
    ui.matrix_target = ui.matrix_row = ui.matrix_column = 0u;
    assert(calculator_matrix_set(&controller.engine.matrix[0], 1u, 1u, zero) == CALC_OK);
    assert(calculator_engine_eval_simple_cw_decimal(&controller.engine,
        "1/3", &expected) == CALC_OK);
    ui.screen = CALCULATOR_UI_SCREEN_MATRIX_EDITOR;
    strcpy(ui.matrix_cell_input, "1/3");
    ui.matrix_cell_input_dirty = true;
    ui.pending_action = CALCULATOR_UI_ACTION_MATRIX_CELL_COMMIT;
    (void)calculator_controller_process(&controller);
    assert(!ui.error && controller.matrix_bank_memory != NULL);
    ui.screen = CALCULATOR_UI_SCREEN_MATRIX_VIEWER;
    ui.matrix_view_target = 0u;
    press(&ui, &controller, 4u, 0u);
    ui.catalog_index = 0u;
    press(&ui, &controller, 8u, 4u);
    ui.catalog_index = 1u;
    press(&ui, &controller, 8u, 4u);
    assert(calculator_engine_get_variable_decimal_v1(&controller.engine,
        'A', &stored) == CALC_OK && memcmp(&stored, &expected, sizeof(stored)) == 0);

    ui.screen = CALCULATOR_UI_SCREEN_MATRIX_EDITOR;
    ui.number_format = 0u;
    strcpy(ui.matrix_cell_input, "1e20+1");
    ui.matrix_cell_input_dirty = true;
    ui.pending_action = CALCULATOR_UI_ACTION_MATRIX_CELL_COMMIT;
    (void)calculator_controller_process(&controller);
    assert(!ui.error && controller.engine.matrix[0].value[0][0] == 1e20);
    run_matrix_expression(&ui, &controller, "MatA-1e20*Id(1)");
    assert(!ui.error && controller.engine.matrix_ans.value[0][0] == 1.0);
    run_matrix_expression(&ui, &controller, "MatAns+MatA-1e20*Id(1)");
    assert(!ui.error && controller.engine.matrix_ans.value[0][0] == 2.0);
    ui.matrix_target = 1u;
    ui.matrix_copy_source = 0u;
    ui.pending_action = CALCULATOR_UI_ACTION_MATRIX_COPY_TO_TARGET;
    (void)calculator_controller_process(&controller);
    assert(!ui.error && controller.engine.matrix[1].value[0][0] == 1e20);
    run_matrix_expression(&ui, &controller, "MatB-1e20*Id(1)");
    assert(!ui.error && controller.engine.matrix_ans.value[0][0] == 1.0);
    ui.app = CALCULATOR_UI_APP_CALCULATE;
    ui.pending_action = CALCULATOR_UI_ACTION_APP_CHANGED;
    (void)calculator_controller_process(&controller);
    assert(controller.engine.matrix_ans.rows == 0u && controller.matrix_bank_memory != NULL);
    ui.app = CALCULATOR_UI_APP_MATRIX;
    ui.pending_action = CALCULATOR_UI_ACTION_APP_CHANGED;
    (void)calculator_controller_process(&controller);
    run_matrix_expression(&ui, &controller, "Det(MatA-1e20*Id(1))");
    assert(!ui.error && controller.engine.ans == 1.0);
    ui.pending_action = CALCULATOR_UI_ACTION_RESET_VARIABLE_MEMORY;
    (void)calculator_controller_process(&controller);
    assert(controller.matrix_bank_memory != NULL);
    run_matrix_expression(&ui, &controller, "Det(MatB-1e20*Id(1))");
    assert(!ui.error && controller.engine.ans == 1.0);
    calculator_controller_clear_power_cycle_memories(&controller);
    assert(controller.matrix_bank_memory == NULL && controller.engine.matrix[0].rows == 0u);
    calculator_controller_deinit(&controller);
}

static void test_cw_resets_keep_decimal_state_coherent(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    calc_decimal_t a;
    calc_decimal_t x;
    calc_decimal_t result;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    assert(calculator_engine_eval_simple_cw_decimal(&controller.engine,
        "1e20+1", &a) == CALC_OK);
    assert(calculator_engine_eval_simple_cw_decimal(&controller.engine,
        "1/3", &x) == CALC_OK);
    assert(calculator_engine_set_variable_decimal_v1(&controller.engine, 'A', &a) == CALC_OK);
    assert(calculator_engine_set_variable_decimal_v1(&controller.engine, 'X', &x) == CALC_OK);
    assert(calculator_engine_sync_decimal_ans_v1(&controller.engine, &x) == CALC_OK);
    ui.pending_action = CALCULATOR_UI_ACTION_RESET_SETTINGS_DATA;
    (void)calculator_controller_process(&controller);
    assert(calculator_engine_get_variable_decimal_v1(&controller.engine, 'A', &result) == CALC_OK &&
           memcmp(&result, &a, sizeof(a)) == 0);
    assert(calculator_engine_get_variable_decimal_v1(&controller.engine, 'X', &result) == CALC_OK &&
           memcmp(&result, &x, sizeof(x)) == 0);
    assert(memcmp(&controller.engine.decimal_ans, &x, sizeof(x)) == 0);
    ui.pending_action = CALCULATOR_UI_ACTION_RESET_VARIABLE_MEMORY;
    (void)calculator_controller_process(&controller);
    assert(calculator_engine_get_variable_decimal_v1(&controller.engine, 'A', &result) == CALC_OK &&
           result.sign == 0u && controller.engine.decimal_ans.sign == 0u);
    assert(calculator_engine_set_variable_decimal_v1(&controller.engine, 'X', &x) == CALC_OK);
    assert(calculator_engine_sync_decimal_ans_v1(&controller.engine, &a) == CALC_OK);
    calculator_controller_clear_power_cycle_memories(&controller);
    assert(calculator_engine_get_variable_decimal_v1(&controller.engine, 'X', &result) == CALC_OK &&
           result.sign == 0u && controller.engine.decimal_ans.sign == 0u);
    assert(!controller.scalar_result_valid && !controller.scalar_result_decimal_valid);
    calculator_controller_set_solve_initial(&controller, 7.0);
    calculator_controller_set_solve_initial(&controller, NAN);
    assert(controller.solve_initial == 7.0);
    assert(calculator_engine_get_variable_decimal_v1(&controller.engine, 'X', &result) == CALC_OK);
    {
        double mirror;
        assert(calculator_engine_decimal_to_f64(&result, &mirror) == CALC_OK && mirror == 7.0);
    }
    assert(calculator_engine_set_variable_decimal_v1(&controller.engine, 'A', &a) == CALC_OK);
    assert(calculator_engine_sync_decimal_ans_v1(&controller.engine, &x) == CALC_OK);
    ui.pending_action = CALCULATOR_UI_ACTION_RESET;
    (void)calculator_controller_process(&controller);
    assert(calculator_engine_get_variable_decimal_v1(&controller.engine, 'A', &result) == CALC_OK &&
           result.sign == 0u && memcmp(&controller.engine.decimal_ans, &x, sizeof(x)) == 0);
    calculator_controller_deinit(&controller);
}

static void test_matrix_bank_allocation_failure_preserves_values(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    const double input[] = {7.0};
    const double answer[] = {9.0};
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    calculator_controller_set_workspace_allocator(&controller,
        reject_matrix_bank_workspace, test_workspace_release, NULL);
    assert(calculator_matrix_set(&controller.engine.matrix[0], 1u, 1u, input) == CALC_OK);
    assert(calculator_matrix_set(&controller.engine.matrix_ans, 1u, 1u, answer) == CALC_OK);
    assert(calculator_engine_sync_decimal_ans(&controller.engine, 42.0) == CALC_OK);
    run_matrix_expression(&ui, &controller, "MatA+MatA");
    assert(ui.error && controller.engine.matrix_ans.value[0][0] == 9.0 &&
           controller.engine.ans == 42.0 && controller.matrix_bank_memory == NULL);
    ui.screen = CALCULATOR_UI_SCREEN_MATRIX_EDITOR;
    ui.error = false;
    ui.matrix_target = ui.matrix_row = ui.matrix_column = 0u;
    ui.matrix_rows = ui.matrix_columns = 1u;
    strcpy(ui.matrix_cell_input, "1/3");
    ui.matrix_cell_input_dirty = true;
    ui.pending_action = CALCULATOR_UI_ACTION_MATRIX_CELL_COMMIT;
    (void)calculator_controller_process(&controller);
    assert(ui.error && controller.engine.matrix[0].value[0][0] == 7.0 &&
           controller.engine.ans == 42.0 && controller.matrix_bank_memory == NULL);
    assert(numeric_workspace_size == 0u && matrix_bank_workspace_size == 0u);
    enable_test_numeric_workspace(&controller);
    run_matrix_expression(&ui, &controller, "MatA+MatA");
    assert(!ui.error && controller.matrix_bank_memory != NULL &&
           matrix_bank_workspace_size != 0u);
    ui.pending_action = CALCULATOR_UI_ACTION_RESET_SETTINGS_DATA;
    (void)calculator_controller_process(&controller);
    assert(controller.matrix_bank_memory == NULL && matrix_bank_workspace_size == 0u);
    calculator_controller_deinit(&controller);
}

static void test_cw_statistics_grid_and_frequency(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    ui.app = CALCULATOR_UI_APP_STATISTICS;
    ui.pending_action = CALCULATOR_UI_ACTION_APP_CHANGED;
    (void)calculator_controller_process(&controller);
    assert(ui.screen == CALCULATOR_UI_SCREEN_STATISTICS_TYPE);
    press(&ui, &controller, 8u, 4u); /* select the default single-variable mode */
    assert(ui.screen == CALCULATOR_UI_SCREEN_STATISTICS_EDITOR);
    ui.number_format = 2u; /* result pages must use the selected format */

    press(&ui, &controller, 7u, 2u); /* x=3 */
    press(&ui, &controller, 8u, 4u);
    assert(controller.engine.statistics.count == 1u);
    assert(controller.engine.statistics.x[0] == 3.0);

    press(&ui, &controller, 8u, 4u); /* finish data entry */
    assert(ui.statistics_action_menu);
    press(&ui, &controller, 7u, 0u); /* single-variable results */
    assert(ui.screen == CALCULATOR_UI_SCREEN_ADVANCED_RESULT);
    assert(strstr(ui.advanced_result, "n=1.00") != NULL);
    assert(strstr(ui.advanced_result, "sumx=3.00") != NULL);
    press(&ui, &controller, 1u, 2u); /* next statistics result page */
    assert(ui.statistics_result_page == 1u && strstr(ui.advanced_result, "sigmax=") != NULL);
    press(&ui, &controller, 0u, 3u); /* previous statistics result page */
    assert(ui.statistics_result_page == 0u && strstr(ui.advanced_result, "xbar=") != NULL);
    ui.number_format = 0u;

    press(&ui, &controller, 5u, 4u); /* return to editor */
    press(&ui, &controller, 8u, 4u); /* finish data entry */
    press(&ui, &controller, 7u, 1u); /* statistics calculation */
    assert(ui.statistics_calculation && ui.screen == CALCULATOR_UI_SCREEN_CALCULATE);
    press(&ui, &controller, 0u, 0u);
    press(&ui, &controller, 1u, 0u); /* SHIFT+OPTN: statistics catalog */
    assert(ui.catalog_kind == 10u && calculator_ui_catalog_visible_count(&ui) == 38u);
    press(&ui, &controller, 8u, 4u); /* insert xbar */
    assert(strcmp(ui.expression, "xbar") == 0);
    assert(calculator_ui_insert_text(&ui, "+sumx+n"));
    press(&ui, &controller, 8u, 4u); /* evaluate xbar + sumx + n */
    assert(ui.result_valid && strcmp(ui.result, "7") == 0);
    press(&ui, &controller, 5u, 4u); /* clear expression */
    press(&ui, &controller, 1u, 1u); /* open calculation-screen action menu */
    assert(ui.statistics_action_menu);
    press(&ui, &controller, 7u, 0u); /* show single-variable results */
    assert(ui.screen == CALCULATOR_UI_SCREEN_ADVANCED_RESULT);
    press(&ui, &controller, 5u, 4u); /* return from results */
    assert(ui.statistics_calculation && ui.screen == CALCULATOR_UI_SCREEN_CALCULATE);
    press(&ui, &controller, 5u, 4u); /* return to editor */
    /* Regression menu entered from the calculation screen must also return
       there on cancellation and after the result. */
    calculator_statistics_clear(&controller.engine.statistics, true);
    assert(calculator_statistics_add(&controller.engine.statistics, 1.0, 2.0) == CALC_OK);
    assert(calculator_statistics_add(&controller.engine.statistics, 2.0, 4.0) == CALC_OK);
    ui.statistics_paired = true;
    ui.statistics_columns = 2u;
    ui.statistics_calculation = true;
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    press(&ui, &controller, 1u, 1u);
    press(&ui, &controller, 7u, 1u);
    assert(ui.statistics_options && ui.statistics_options_page == 1u);
    press(&ui, &controller, 5u, 4u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_CALCULATE);
    press(&ui, &controller, 1u, 1u);
    press(&ui, &controller, 7u, 1u);
    press(&ui, &controller, 5u, 0u); /* linear regression */
    assert(ui.screen == CALCULATOR_UI_SCREEN_ADVANCED_RESULT);
    press(&ui, &controller, 5u, 4u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_CALCULATE);
    press(&ui, &controller, 1u, 1u); /* calculation tools */
    press(&ui, &controller, 7u, 1u); /* regression result list */
    assert(ui.statistics_options && ui.statistics_options_page == 1u);
    press(&ui, &controller, 5u, 0u); /* linear regression result */
    assert(ui.screen == CALCULATOR_UI_SCREEN_ADVANCED_RESULT);
    press(&ui, &controller, 5u, 4u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_CALCULATE && ui.statistics_calculation);
    press(&ui, &controller, 5u, 4u);
    ui.statistics_paired = false;
    ui.statistics_columns = 1u;
    calculator_statistics_clear(&controller.engine.statistics, false);
    assert(calculator_statistics_add(&controller.engine.statistics, 3.0, 0.0) == CALC_OK);
    assert(calculator_statistics_add(&controller.engine.statistics, 5.0, 0.0) == CALC_OK);
    ui.statistics_calculation = true;
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    strcpy(ui.expression, "P(0)+Q(0)+R(0)+t(5)+sumx3+sumx4");
    ui.cursor = (uint16_t)strlen(ui.expression);
    press(&ui, &controller, 8u, 4u);
    assert(ui.result_valid && fabs(strtod(ui.result, NULL) - 860.0) < 1e-9);
    press(&ui, &controller, 5u, 4u); /* clear expression */
    press(&ui, &controller, 5u, 4u); /* return to editor */

    press(&ui, &controller, 1u, 1u); /* tools */
    press(&ui, &controller, 5u, 2u); /* toggle Freq */
    assert(ui.statistics_frequency_enabled && ui.statistics_columns == 2u);
    assert(controller.engine.statistics.count == 0u);
    press(&ui, &controller, 7u, 2u); /* x=3 */
    press(&ui, &controller, 8u, 4u);
    press(&ui, &controller, 0u, 3u); /* first row */
    press(&ui, &controller, 1u, 3u); /* Freq column */
    press(&ui, &controller, 7u, 1u); /* Freq=2 */
    press(&ui, &controller, 8u, 4u);
    assert(controller.engine.statistics.frequency[0] == 2u);
    press(&ui, &controller, 8u, 4u); /* finish data entry */
    press(&ui, &controller, 7u, 0u); /* single-variable results */
    assert(strstr(ui.advanced_result, "n=2") != NULL);

    press(&ui, &controller, 5u, 4u); /* return to editor */
    ui.app = CALCULATOR_UI_APP_CALCULATE;
    ui.pending_action = CALCULATOR_UI_ACTION_APP_CHANGED;
    (void)calculator_controller_process(&controller);
    ui.app = CALCULATOR_UI_APP_STATISTICS;
    ui.pending_action = CALCULATOR_UI_ACTION_APP_CHANGED;
    (void)calculator_controller_process(&controller);
    assert(ui.screen == CALCULATOR_UI_SCREEN_STATISTICS_TYPE);
    press(&ui, &controller, 8u, 4u); /* keep the selected single-variable mode */
    assert(controller.engine.statistics.count == 1u);
    assert(controller.engine.statistics.x[0] == 3.0 &&
           controller.engine.statistics.frequency[0] == 2u);
    assert(ui.statistics_frequency_enabled && !ui.statistics_paired);

    /* Tools edit the data in place: insert before the selected row, then
       remove it without disturbing the next observation's frequency. */
    press(&ui, &controller, 1u, 1u); /* tools */
    press(&ui, &controller, 6u, 0u); /* edit menu */
    press(&ui, &controller, 7u, 0u); /* insert row */
    assert(controller.engine.statistics.count == 2u);
    assert(controller.engine.statistics.x[1] == 3.0 &&
           controller.engine.statistics.frequency[1] == 2u);
    press(&ui, &controller, 7u, 0u); /* x=1 in inserted row */
    press(&ui, &controller, 8u, 4u);
    press(&ui, &controller, 0u, 3u); /* return to inserted row after = moves down */
    press(&ui, &controller, 5u, 3u); /* DEL deletes the selected row */
    assert(controller.engine.statistics.count == 1u &&
           controller.engine.statistics.x[0] == 3.0 &&
           controller.engine.statistics.frequency[0] == 2u);

    /* Sorting carries x/y/frequency together and follows the selected column. */
    calculator_statistics_clear(&controller.engine.statistics, false);
    assert(calculator_statistics_add(&controller.engine.statistics, 3.0, 0.0) == CALC_OK);
    assert(calculator_statistics_add(&controller.engine.statistics, 1.0, 0.0) == CALC_OK);
    ui.statistics_frequency_enabled = false;
    ui.statistics_columns = 1u;
    ui.statistics_row = 0u;
    press(&ui, &controller, 1u, 1u); /* tools */
    press(&ui, &controller, 6u, 1u); /* sort menu */
    press(&ui, &controller, 7u, 0u); /* x ascending */
    assert(controller.engine.statistics.x[0] == 1.0 &&
           controller.engine.statistics.x[1] == 3.0);

    calculator_statistics_clear(&controller.engine.statistics, true);
    assert(calculator_statistics_add(&controller.engine.statistics, 0.0, 3.0) == CALC_OK);
    assert(calculator_statistics_add(&controller.engine.statistics, 1.0, 6.0) == CALC_OK);
    assert(calculator_statistics_add(&controller.engine.statistics, 2.0, 12.0) == CALC_OK);
    ui.statistics_paired = true;
    ui.statistics_frequency_enabled = false;
    ui.statistics_columns = 2u;
    ui.statistics_calculation = true;
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    strcpy(ui.expression, "yhat(2)+xhat(6)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    press(&ui, &controller, 8u, 4u);
    assert(ui.result_valid && fabs(strtod(ui.result, NULL) - 12.27777778) < 1e-8);
    ui.statistics_calculation = false;
    ui.expression[0] = '\0';
    ui.result_valid = false;
    ui.error = false;
    ui.screen = CALCULATOR_UI_SCREEN_STATISTICS_EDITOR;
    press(&ui, &controller, 8u, 4u); /* finish data entry */
    press(&ui, &controller, 7u, 0u); /* paired-variable results */
    for (unsigned page = 1u; page <= 5u; ++page) {
        press(&ui, &controller, 1u, 2u); /* next statistics result page */
        assert(ui.statistics_result_page == page && ui.result_scroll == 0u);
    }
    press(&ui, &controller, 1u, 2u); /* last paired-variable page */
    assert(ui.statistics_result_page == 5u);
    for (int expected_page = 4; expected_page >= 0; --expected_page) {
        press(&ui, &controller, 0u, 3u); /* previous statistics result page */
        assert(ui.statistics_result_page == (uint8_t)expected_page);
    }
    press(&ui, &controller, 5u, 4u); /* return to editor */
    press(&ui, &controller, 8u, 4u); /* finish data entry */
    ui.number_format = 2u; /* regression-result rows follow the selected Fix format */
    press(&ui, &controller, 7u, 1u); /* regression calculation results */
    press(&ui, &controller, 1u, 3u); /* second regression page */
    press(&ui, &controller, 6u, 1u); /* arbitrary-base exponential */
    assert(strstr(ui.advanced_result, "a=3.00") != NULL);
    assert(strstr(ui.advanced_result, "b=2.00") != NULL);
    ui.number_format = 0u;

    press(&ui, &controller, 5u, 4u); /* return to editor */
    press(&ui, &controller, 8u, 4u); /* finish data entry */
    press(&ui, &controller, 7u, 2u); /* statistics calculation */
    assert(ui.statistics_options && ui.statistics_options_page == 3u);
    press(&ui, &controller, 1u, 3u); /* second regression page */
    press(&ui, &controller, 6u, 1u); /* arbitrary-base exponential */
    assert(ui.screen == CALCULATOR_UI_SCREEN_CALCULATE && ui.statistics_regression_type == 5u);
    strcpy(ui.expression, "yhat(3)+xhat(24)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    press(&ui, &controller, 8u, 4u); /* yhat(3) + xhat(24) */
    assert(ui.result_valid && fabs(strtod(ui.result, NULL) - 27.0) < 1e-9);
    press(&ui, &controller, 5u, 4u); /* clear expression */
    press(&ui, &controller, 5u, 4u); /* return to editor */

    calculator_statistics_clear(&controller.engine.statistics, true);
    assert(calculator_statistics_add(&controller.engine.statistics, 4.0, 9.0) == CALC_OK);
    press(&ui, &controller, 8u, 4u); /* finish data entry */
    press(&ui, &controller, 7u, 0u); /* paired-variable results */
    assert(strstr(ui.advanced_result, "n=1") != NULL);
    assert(strstr(ui.result, "rxy=---") != NULL);

    /* The legacy calculation worksheet uses the same weighted kernel as the
       CW grid and must not expand frequency into the 160-row data array. */
    ui.advanced_fields[0][0] = '\0';
    strcpy(ui.advanced_fields[0], "1,3,3,7,5,11");
    strcpy(ui.advanced_fields[1], "65535,65535,65535");
    ui.advanced_fields[2][0] = '\0';
    ui.advanced_fields[3][0] = '\0';
    ui.advanced_operation = 1u;
    evaluate(&controller, &ui, CALCULATOR_UI_APP_STATISTICS);
    assert(controller.engine.statistics.count == 3u);
    assert(controller.engine.statistics.frequency[0] == UINT16_MAX);
    assert(strstr(ui.advanced_result, "a=2") != NULL);
}

static void test_statistics_type_selection_and_retention(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);

    ui.app = CALCULATOR_UI_APP_STATISTICS;
    ui.pending_action = CALCULATOR_UI_ACTION_APP_CHANGED;
    (void)calculator_controller_process(&controller);
    assert(ui.screen == CALCULATOR_UI_SCREEN_STATISTICS_TYPE);
    press(&ui, &controller, 1u, 2u); /* choose two variables */
    press(&ui, &controller, 8u, 4u); /* enter editor */
    assert(ui.screen == CALCULATOR_UI_SCREEN_STATISTICS_EDITOR &&
           ui.statistics_paired);
    assert(calculator_statistics_add(&controller.engine.statistics, 2.0, 4.0) ==
           CALC_OK);
    assert(controller.engine.statistics.count == 1u);

    ui.app = CALCULATOR_UI_APP_CALCULATE;
    ui.pending_action = CALCULATOR_UI_ACTION_APP_CHANGED;
    (void)calculator_controller_process(&controller);
    ui.app = CALCULATOR_UI_APP_STATISTICS;
    ui.pending_action = CALCULATOR_UI_ACTION_APP_CHANGED;
    (void)calculator_controller_process(&controller);
    assert(ui.screen == CALCULATOR_UI_SCREEN_STATISTICS_TYPE &&
           ui.statistics_paired);
    press(&ui, &controller, 8u, 4u); /* retain existing paired data */
    assert(controller.engine.statistics.count == 1u &&
           controller.engine.statistics.x[0] == 2.0 &&
           controller.engine.statistics.y[0] == 4.0);

    press(&ui, &controller, 1u, 1u); /* statistics tools */
    press(&ui, &controller, 5u, 0u); /* switch to single variable */
    assert(ui.screen == CALCULATOR_UI_SCREEN_STATISTICS_EDITOR &&
           !ui.statistics_paired && controller.engine.statistics.count == 0u);
}

static void test_statistics_scientific_cell_entry(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    ui.app = CALCULATOR_UI_APP_STATISTICS;
    ui.pending_action = CALCULATOR_UI_ACTION_APP_CHANGED;
    (void)calculator_controller_process(&controller);
    press(&ui, &controller, 8u, 4u); /* single-variable mode */

    press(&ui, &controller, 7u, 1u); /* 2 */
    press(&ui, &controller, 8u, 1u); /* decimal point */
    press(&ui, &controller, 6u, 1u); /* 5 */
    press(&ui, &controller, 8u, 2u); /* exponent */
    press(&ui, &controller, 8u, 2u); /* duplicate exponent is ignored */
    press(&ui, &controller, 8u, 1u); /* decimal point after exponent is ignored */
    assert(strcmp(ui.statistics_cell_input, "2.5E") == 0);
    press(&ui, &controller, 3u, 0u); /* signed exponent */
    press(&ui, &controller, 7u, 2u); /* 3 */
    press(&ui, &controller, 8u, 4u); /* commit */
    assert(controller.engine.statistics.count == 1u);
    assert(fabs(controller.engine.statistics.x[0] - 0.0025) < 1e-15);
    assert(strcmp(ui.statistics_cell_input, "") == 0);
    press(&ui, &controller, 7u, 1u); /* replace x with 2 */
    press(&ui, &controller, 8u, 2u); /* exponent */
    press(&ui, &controller, 7u, 3u); /* explicit positive exponent sign */
    press(&ui, &controller, 7u, 2u); /* exponent digit 3 */
    assert(strcmp(ui.statistics_cell_input, "2E+3") == 0);
    press(&ui, &controller, 8u, 4u); /* commit */
    assert(controller.engine.statistics.count == 2u &&
           fabs(controller.engine.statistics.x[1] - 2000.0) < 1e-12);

    for (size_t i = 0u; i < sizeof(ui.statistics_cell_input) + 2u; ++i)
        press(&ui, &controller, 7u, 0u); /* more digits than the cell can hold */
    assert(strcmp(ui.statistics_cell_input, "111111111111111") == 0);
    press(&ui, &controller, 5u, 3u); /* DEL */
    press(&ui, &controller, 7u, 1u); /* 2 fits after deletion */
    assert(strcmp(ui.statistics_cell_input, "111111111111112") == 0);
}

static void test_statistics_row_capacity_and_navigation(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    ui.app = CALCULATOR_UI_APP_STATISTICS;
    ui.pending_action = CALCULATOR_UI_ACTION_APP_CHANGED;
    (void)calculator_controller_process(&controller);
    press(&ui, &controller, 8u, 4u); /* single-variable mode */
    assert(calculator_ui_stats_row_limit(&ui) == CALCULATOR_UI_CW_STAT_SINGLE_ROWS);
    for (unsigned index = 0u; index < 200u; ++index)
        press(&ui, &controller, 1u, 2u); /* down clamps at the final row */
    assert(ui.statistics_row == CALCULATOR_UI_CW_STAT_SINGLE_ROWS - 1u);
    for (unsigned index = 0u; index < 200u; ++index)
        press(&ui, &controller, 0u, 3u); /* up clamps at the first row */
    assert(ui.statistics_row == 0u);

    ui.statistics_paired = true;
    ui.statistics_columns = 2u;
    assert(calculator_ui_stats_row_limit(&ui) == CALCULATOR_UI_CW_STAT_TWO_COLUMN_ROWS);
    ui.statistics_frequency_enabled = true;
    ui.statistics_columns = 3u;
    assert(calculator_ui_stats_row_limit(&ui) == CALCULATOR_UI_CW_STAT_THREE_COLUMN_ROWS);
}

static void test_equation_type_selector_and_solve_entry(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    enable_test_numeric_workspace(&controller);

    press(&ui, &controller, 0u, 4u); /* HOME */
    press(&ui, &controller, 5u, 1u); /* 8: Equation */
    assert(ui.app == CALCULATOR_UI_APP_EQUATION &&
           ui.screen == CALCULATOR_UI_SCREEN_EQUATION_TYPE);
    press(&ui, &controller, 8u, 4u); /* linear equation set */
    assert(ui.screen == CALCULATOR_UI_SCREEN_EQUATION_SIZE &&
           ui.equation_size == 2u && ui.advanced_operation == 0u);
    press(&ui, &controller, 8u, 4u); /* two unknowns */
    assert(ui.screen == CALCULATOR_UI_SCREEN_EQUATION_COEFFICIENTS &&
           strcmp(ui.advanced_fields[1], "0,0,0") == 0 &&
           strcmp(ui.advanced_fields[2], "0,0,0") == 0);
    press(&ui, &controller, 7u, 0u); /* 1 */
    press(&ui, &controller, 8u, 4u); /* commit, next cell */
    press(&ui, &controller, 7u, 0u); /* 1 */
    press(&ui, &controller, 8u, 4u);
    press(&ui, &controller, 7u, 2u); /* 3 */
    press(&ui, &controller, 8u, 4u); /* next equation */
    press(&ui, &controller, 7u, 0u); /* 1 */
    press(&ui, &controller, 8u, 4u);
    press(&ui, &controller, 3u, 0u); /* minus */
    press(&ui, &controller, 7u, 0u); /* 1 */
    press(&ui, &controller, 8u, 4u);
    press(&ui, &controller, 7u, 0u); /* 1 */
    press(&ui, &controller, 8u, 4u); /* confirm final coefficient */
    press(&ui, &controller, 8u, 4u); /* solve */
    assert(ui.screen == CALCULATOR_UI_SCREEN_ADVANCED_RESULT &&
           strstr(ui.advanced_result, "x=2") != NULL &&
           strstr(ui.advanced_result, "y=1") != NULL);
    press(&ui, &controller, 5u, 4u); /* return to coefficients */
    assert(ui.screen == CALCULATOR_UI_SCREEN_EQUATION_COEFFICIENTS &&
           strcmp(ui.advanced_fields[1], "1,1,3") == 0 &&
           strcmp(ui.advanced_fields[2], "1,-1,1") == 0);
    press(&ui, &controller, 5u, 4u); /* AC clears all coefficients */
    assert(strcmp(ui.advanced_fields[1], "0,0,0") == 0 &&
           strcmp(ui.advanced_fields[2], "0,0,0") == 0);
    press(&ui, &controller, 5u, 4u); /* AC back to dimension menu */
    press(&ui, &controller, 5u, 4u); /* AC back to equation menu */
    press(&ui, &controller, 1u, 2u); /* polynomial */
    press(&ui, &controller, 8u, 4u); /* degree menu */
    assert(ui.screen == CALCULATOR_UI_SCREEN_EQUATION_SIZE &&
           ui.advanced_operation == 1u);
    press(&ui, &controller, 8u, 4u); /* choose degree 2 */
    assert(ui.screen == CALCULATOR_UI_SCREEN_EQUATION_COEFFICIENTS &&
           strcmp(ui.advanced_fields[1], "0,0,0") == 0);
    press(&ui, &controller, 3u, 0u); /* a leading sign alone is not a mantissa */
    press(&ui, &controller, 8u, 2u); /* invalid E is ignored */
    assert(strcmp(ui.equation_coefficient_input, "-") == 0);
    press(&ui, &controller, 5u, 3u); /* remove sign and enter valid number */
    press(&ui, &controller, 7u, 1u); /* a = 2 */
    press(&ui, &controller, 8u, 2u); /* exponent */
    press(&ui, &controller, 7u, 3u); /* positive exponent sign */
    press(&ui, &controller, 8u, 0u); /* exponent zero: 2E+0 */
    press(&ui, &controller, 8u, 4u);
    press(&ui, &controller, 8u, 0u); /* b = 0 */
    press(&ui, &controller, 8u, 4u);
    press(&ui, &controller, 3u, 0u); /* c = -2 */
    press(&ui, &controller, 7u, 1u);
    press(&ui, &controller, 8u, 4u); /* confirm final coefficient */
    press(&ui, &controller, 8u, 4u); /* solve polynomial */
    assert(ui.screen == CALCULATOR_UI_SCREEN_ADVANCED_RESULT &&
           ui.equation_roots_valid &&
           strcmp(ui.advanced_result, "x1=1\nx2=-1") == 0);
    press(&ui, &controller, 8u, 4u); /* the next root remains on the result page */
    assert(ui.screen == CALCULATOR_UI_SCREEN_ADVANCED_RESULT &&
           ui.equation_root_index == 1u);
    press(&ui, &controller, 5u, 4u); /* return to coefficient editor */
    assert(ui.screen == CALCULATOR_UI_SCREEN_EQUATION_COEFFICIENTS &&
           strcmp(ui.advanced_fields[1], "2E+0,0,-2") == 0);
    press(&ui, &controller, 5u, 4u); /* AC clears the coefficients */
    press(&ui, &controller, 5u, 4u); /* AC back to degree menu */
    press(&ui, &controller, 7u, 2u); /* choose degree 3 */
    assert(ui.screen == CALCULATOR_UI_SCREEN_EQUATION_COEFFICIENTS &&
           ui.advanced_field_count == 2u &&
           strcmp(ui.advanced_fields[0], "3") == 0 &&
           strcmp(ui.advanced_fields[1], "0,0,0,0") == 0);

    press(&ui, &controller, 0u, 4u); /* return HOME and reopen Equation */
    press(&ui, &controller, 5u, 1u); /* 8: Equation */
    assert(ui.screen == CALCULATOR_UI_SCREEN_EQUATION_TYPE);
    press(&ui, &controller, 1u, 2u); /* linear -> polynomial */
    press(&ui, &controller, 1u, 2u); /* polynomial -> SOLVE */
    press(&ui, &controller, 8u, 4u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_CALCULATE &&
           ui.advanced_operation == 2u);
    assert(calculator_ui_insert_text(&ui, "A^2+x=27"));
    assert(calculator_engine_set_variable(&controller.engine, 'x', 5.0) ==
           CALC_OK);
    controller.solve_initial = 4.0;
    press(&ui, &controller, 8u, 4u); /* register equation */
    assert(ui.screen == CALCULATOR_UI_SCREEN_EQUATION_SOLVE_TARGET &&
           strcmp(ui.equation_solve_variables, "Ax") == 0 &&
           ui.equation_solve_variable_index == 1u);
    press(&ui, &controller, 0u, 2u); /* select A instead of x */
    press(&ui, &controller, 8u, 4u); /* choose A */
    assert(ui.screen == CALCULATOR_UI_SCREEN_ADVANCED &&
           strcmp(ui.advanced_fields[0], "4") == 0 &&
           ui.advanced_field_count == 2u && ui.advanced_field == 1u);
    press(&ui, &controller, 5u, 4u); /* AC clears the initial value */
    assert(ui.screen == CALCULATOR_UI_SCREEN_EQUATION_SOLVE_TARGET);
    press(&ui, &controller, 8u, 4u); /* retain A and return to initial value */
    press(&ui, &controller, 0u, 3u); /* select initial value */
    press(&ui, &controller, 5u, 4u); /* clear initial guess */
    press(&ui, &controller, 6u, 0u); /* 4 */
    press(&ui, &controller, 8u, 2u); /* E */
    press(&ui, &controller, 8u, 0u); /* 0 */
    assert(strcmp(ui.advanced_fields[0], "4E0") == 0);
    press(&ui, &controller, 1u, 2u); /* select Execute */
    assert(ui.advanced_field == 1u);
    press(&ui, &controller, 8u, 4u); /* execute Newton SOLVE */
    assert(controller.solve_job_active && ui.equation_solve_running &&
           ui.screen == CALCULATOR_UI_SCREEN_ADVANCED_RESULT);
    finish_equation_solve(&controller);
    assert(ui.screen == CALCULATOR_UI_SCREEN_ADVANCED_RESULT &&
           ui.advanced_result_valid && !ui.error &&
           strstr(ui.advanced_result, "A = ") != NULL &&
           strstr(ui.advanced_result, "L-R = ") != NULL);
    {
        double value;
        assert(calculator_engine_get_variable(&controller.engine, 'A', &value) ==
               CALC_OK);
        assert(fabs(value - sqrt(22.0)) < 1.0e-8);
        assert(calculator_engine_get_variable(&controller.engine, 'x', &value) ==
               CALC_OK && value == 5.0);
    }
    press(&ui, &controller, 0u, 0u); /* SHIFT */
    press(&ui, &controller, 8u, 4u); /* return to target selection */
    assert(ui.screen == CALCULATOR_UI_SCREEN_EQUATION_SOLVE_TARGET);
    press(&ui, &controller, 8u, 4u); /* reselect A */
    assert(ui.screen == CALCULATOR_UI_SCREEN_ADVANCED &&
           ui.advanced_field == 1u);

    strcpy(ui.expression, "2x=4");
    ui.cursor = (uint16_t)strlen(ui.expression);
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    ui.pending_action = CALCULATOR_UI_ACTION_EQUATION_SOLVE_REGISTER;
    (void)calculator_controller_process(&controller);
    assert(ui.screen == CALCULATOR_UI_SCREEN_EQUATION_SOLVE_TARGET &&
           strcmp(ui.equation_solve_variables, "x") == 0);

    strcpy(ui.expression, "2E3+A=3000");
    ui.cursor = (uint16_t)strlen(ui.expression);
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    ui.pending_action = CALCULATOR_UI_ACTION_EQUATION_SOLVE_REGISTER;
    (void)calculator_controller_process(&controller);
    assert(ui.screen == CALCULATOR_UI_SCREEN_EQUATION_SOLVE_TARGET &&
           strcmp(ui.equation_solve_variables, "A") == 0);
}

static void test_equation_solve_continue_prompt(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    calc_decimal_t expected_initial;
    calc_decimal_t snapshot_root;
    calc_decimal_t snapshot_residual;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    enable_test_numeric_workspace(&controller);
    ui.app = CALCULATOR_UI_APP_EQUATION;
    ui.advanced_operation = 2u;
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    assert(calculator_ui_insert_text(&ui, "x^2+1=0"));
    controller.solve_initial = 1.0;
    press(&ui, &controller, 8u, 4u); /* register equation */
    assert(ui.screen == CALCULATOR_UI_SCREEN_EQUATION_SOLVE_TARGET);
    press(&ui, &controller, 8u, 4u); /* choose x */
    assert(ui.screen == CALCULATOR_UI_SCREEN_ADVANCED &&
           ui.advanced_field == 1u);
    press(&ui, &controller, 8u, 4u); /* execute */
    assert(controller.solve_job_active && ui.equation_solve_running);
    finish_equation_solve(&controller);
    assert(ui.screen == CALCULATOR_UI_SCREEN_ADVANCED_RESULT &&
           ui.equation_solve_continue_prompt && !ui.error);
    assert(calculator_engine_eval_simple_cw_decimal(&controller.engine,
        ui.advanced_fields[0], &expected_initial) == CALC_OK);
    press(&ui, &controller, 8u, 4u); /* continue from current approximation */
    assert(controller.solve_job_active && ui.equation_solve_running);
    assert(calculator_engine_solve_job_decimal_snapshot(
        controller.numeric_job_context, &snapshot_root,
        &snapshot_residual) == CALC_OK &&
        memcmp(&snapshot_root, &expected_initial, sizeof(expected_initial)) == 0);
    finish_equation_solve(&controller);
    assert(ui.screen == CALCULATOR_UI_SCREEN_ADVANCED_RESULT &&
           ui.equation_solve_continue_prompt && !ui.error);
    press(&ui, &controller, 1u, 3u); /* choose Exit */
    press(&ui, &controller, 8u, 4u); /* confirm Exit */
    assert(ui.screen == CALCULATOR_UI_SCREEN_ADVANCED &&
           !ui.equation_solve_continue_prompt && ui.advanced_field == 0u);
}

static void test_equation_solve_formats_typed_decimal_result(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    enable_test_numeric_workspace(&controller);
    ui.app = CALCULATOR_UI_APP_EQUATION;
    ui.advanced_operation = 2u;
    ui.screen = CALCULATOR_UI_SCREEN_ADVANCED;
    ui.equation_solve_variable = 'A';
    strcpy(ui.expression, "3*A-1=0");
    ui.cursor = (uint16_t)strlen(ui.expression);
    strcpy(ui.advanced_fields[0], "0.2");
    ui.pending_action = CALCULATOR_UI_ACTION_EQUATION_SOLVE_EXECUTE;
    assert(calculator_controller_process(&controller) ==
           CALCULATOR_UI_ACTION_EQUATION_SOLVE_EXECUTE);
    assert(controller.solve_job_active);
    finish_equation_solve(&controller);
    assert(ui.screen == CALCULATOR_UI_SCREEN_ADVANCED_RESULT &&
           ui.advanced_result_valid && !ui.error);
    assert(strstr(ui.advanced_result, "A = 0.3333333333") != NULL);
    assert(strstr(ui.advanced_result, "L-R = ") != NULL &&
           strstr(ui.advanced_result, "e-") != NULL);
    ui.number_format = 2u;
    ui.catalog_return_screen = CALCULATOR_UI_SCREEN_ADVANCED_RESULT;
    ui.format_selection = 1u;
    ui.result_format_mask_valid = true;
    ui.result_format_mask = (uint16_t)(1u << 1);
    ui.pending_action = CALCULATOR_UI_ACTION_FORMAT_RESULT;
    assert(calculator_controller_process(&controller) ==
           CALCULATOR_UI_ACTION_FORMAT_RESULT);
    assert(ui.screen == CALCULATOR_UI_SCREEN_ADVANCED_RESULT &&
           strcmp(ui.result, "0.33") == 0);
    ui.format_selection = 0u;
    ui.result_format_mask = 1u;
    ui.pending_action = CALCULATOR_UI_ACTION_FORMAT_RESULT;
    assert(calculator_controller_process(&controller) ==
           CALCULATOR_UI_ACTION_FORMAT_RESULT);
    assert(ui.screen == CALCULATOR_UI_SCREEN_ADVANCED_RESULT &&
           strcmp(ui.result, "0.33") == 0);
}

static void test_equation_solve_keeps_decimal_initial_value(void)
{
    static const char initial_text[] = "0.10000000000000000000001";
    calculator_ui_t ui;
    calculator_controller_t controller;
    calc_decimal_t expected_initial;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    enable_test_numeric_workspace(&controller);
    assert(calculator_engine_eval_simple_cw_decimal(&controller.engine,
        initial_text, &expected_initial) == CALC_OK);
    ui.app = CALCULATOR_UI_APP_EQUATION;
    ui.advanced_operation = 2u;
    ui.screen = CALCULATOR_UI_SCREEN_ADVANCED;
    ui.equation_solve_variable = 'x';
    strcpy(ui.expression, "x-0.10000000000000000000001=0");
    ui.cursor = (uint16_t)strlen(ui.expression);
    strcpy(ui.advanced_fields[0], initial_text);
    ui.pending_action = CALCULATOR_UI_ACTION_EQUATION_SOLVE_EXECUTE;
    assert(calculator_controller_process(&controller) ==
           CALCULATOR_UI_ACTION_EQUATION_SOLVE_EXECUTE &&
           controller.solve_job_active);
    finish_equation_solve(&controller);
    assert(!ui.error && ui.screen == CALCULATOR_UI_SCREEN_ADVANCED_RESULT &&
           memcmp(&controller.engine.decimal_extra_variable[0],
                  &expected_initial, sizeof(expected_initial)) == 0 &&
           memcmp(&controller.engine.decimal_ans, &expected_initial,
                  sizeof(expected_initial)) == 0 && numeric_workspace_size == 0u);
}

static void test_equation_solve_async_cancel(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    calc_decimal_t original_decimal_ans;
    uint16_t original_decimal_valid_mask;
    double value = 0.0;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    enable_test_numeric_workspace(&controller);
    ui.app = CALCULATOR_UI_APP_EQUATION;
    ui.advanced_operation = 2u;
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    assert(calculator_ui_insert_text(&ui, "x^2+1=0"));
    ui.equation_solve_variable = 'x';
    ui.advanced_field_count = 2u;
    ui.advanced_field = 1u;
    strcpy(ui.advanced_fields[0], "1");
    assert(calculator_engine_set_variable(&controller.engine, 'x', 5.0) ==
           CALC_OK);
    controller.engine.ans = 19.0;
    original_decimal_ans = controller.engine.decimal_ans;
    original_decimal_valid_mask = controller.engine.decimal_valid_mask;
    ui.pending_action = CALCULATOR_UI_ACTION_EQUATION_SOLVE_EXECUTE;
    assert(calculator_controller_process(&controller) ==
           CALCULATOR_UI_ACTION_EQUATION_SOLVE_EXECUTE);
    assert(controller.solve_job_active && ui.equation_solve_running);
    assert(memcmp(&controller.engine.decimal_ans, &original_decimal_ans,
                  sizeof(original_decimal_ans)) == 0 &&
           controller.engine.decimal_valid_mask == original_decimal_valid_mask);
    assert(!calculator_controller_poll(&controller));
    assert(controller.solve_job_active && controller.engine.ans == 19.0);

    press(&ui, &controller, 5u, 4u); /* cancel while the job is live */
    assert(!controller.solve_job_active && !ui.equation_solve_running &&
           !ui.error && ui.screen == CALCULATOR_UI_SCREEN_ADVANCED);
    assert(controller.numeric_job_context == NULL &&
           numeric_workspace_size == 0u);
    assert(controller.engine.ans == 19.0);
    assert(calculator_engine_get_variable(&controller.engine, 'x', &value) ==
           CALC_OK && value == 5.0);

    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    ui.pending_action = CALCULATOR_UI_ACTION_EQUATION_SOLVE_EXECUTE;
    assert(calculator_controller_process(&controller) ==
           CALCULATOR_UI_ACTION_EQUATION_SOLVE_EXECUTE);
    assert(controller.solve_job_active);
    press(&ui, &controller, 0u, 4u); /* HOME cancels, then opens HOME */
    assert(!controller.solve_job_active && !ui.equation_solve_running &&
           ui.screen == CALCULATOR_UI_SCREEN_MENU);
}

static void test_calculus_jobs_are_incremental_and_cancelable(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    double value = 0.0;
    calc_decimal_t saved_decimal;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    enable_test_numeric_workspace(&controller);
    controller.engine.ans = 7.0;
    assert(calculator_engine_sync_decimal_ans(&controller.engine, 7.0) ==
           CALC_OK);
    enter_expression(&ui, &controller, "Ans+int(x,0,1)");
    assert(strcmp(ui.result, "7.5") == 0 && controller.engine.ans == 7.5);

    strcpy(ui.expression, "int(sin(1000*x),0,1)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    ui.result_valid = false;
    controller.engine.ans = 19.0;
    assert(calculator_engine_sync_decimal_ans(&controller.engine, 19.0) ==
           CALC_OK);
    press(&ui, &controller, 8u, 4u);
    assert(controller.calculus_job_active && ui.calculus_job_running);
    assert(!calculator_controller_poll(&controller));
    assert(controller.calculus_job_active && controller.engine.ans == 19.0);
    press(&ui, &controller, 5u, 4u); /* cancel after one integration panel */
    assert(!controller.calculus_job_active && !ui.calculus_job_running &&
           !ui.error && ui.screen == CALCULATOR_UI_SCREEN_CALCULATE &&
           controller.engine.ans == 19.0);
    assert(controller.numeric_job_context == NULL &&
           numeric_workspace_size == 0u);

    strcpy(ui.expression, "sum(x,1,100)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    ui.result_valid = false;
    controller.engine.ans = 29.0;
    assert(calculator_engine_sync_decimal_ans(&controller.engine, 29.0) ==
           CALC_OK);
    saved_decimal = controller.engine.decimal_ans;
    press(&ui, &controller, 8u, 4u);
    assert(controller.calculus_job_active && ui.calculus_job_kind == 3u);
    assert(!calculator_controller_poll(&controller));
    assert(controller.calculus_job_active && controller.engine.ans == 29.0);
    press(&ui, &controller, 5u, 4u); /* AC cancels sum without committing */
    assert(!controller.calculus_job_active && !ui.calculus_job_running &&
           !ui.error && controller.engine.ans == 29.0 &&
           memcmp(&controller.engine.decimal_ans, &saved_decimal,
                  sizeof(saved_decimal)) == 0 &&
           controller.numeric_job_context == NULL &&
           numeric_workspace_size == 0u);

    strcpy(ui.expression, "prod(x,1,20)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    ui.result_valid = false;
    press(&ui, &controller, 8u, 4u);
    assert(controller.calculus_job_active && ui.calculus_job_kind == 4u);
    for (unsigned step = 0u; controller.calculus_job_active && step < 256u;
         ++step) (void)calculator_controller_poll(&controller);
    assert(!controller.calculus_job_active && !ui.error &&
           ui.result_valid && controller.engine.ans == 2432902008176640000.0 &&
           controller.numeric_job_context == NULL &&
           numeric_workspace_size == 0u);

    strcpy(ui.expression, "sum(0.1,1,20)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    ui.result_valid = false;
    press(&ui, &controller, 8u, 4u);
    for (unsigned step = 0u; controller.calculus_job_active && step < 32u;
         ++step) (void)calculator_controller_poll(&controller);
    assert(!controller.calculus_job_active && !ui.error &&
           controller.engine.ans == 2.0 &&
           controller.engine.decimal_ans.exponent == 0 &&
           controller.engine.decimal_ans.digits[0] == 2u &&
           controller.numeric_job_context == NULL);

    strcpy(ui.expression, "sum(conv(1,1),1,2)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    ui.result_valid = false;
    press(&ui, &controller, 8u, 4u);
    for (unsigned step = 0u; controller.calculus_job_active && step < 16u;
         ++step) (void)calculator_controller_poll(&controller);
    assert(!controller.calculus_job_active && !ui.error &&
           ui.result_valid && fabs(controller.engine.ans - 5.08) < 1e-14 &&
           controller.engine.decimal_ans.exponent == 0 &&
           controller.engine.decimal_ans.digits[0] == 5u &&
           controller.engine.decimal_ans.digits[1] == 0u &&
           controller.engine.decimal_ans.digits[2] == 8u &&
           controller.numeric_job_context == NULL);

    strcpy(ui.expression, "sum(const(3),1,2)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    ui.result_valid = false;
    press(&ui, &controller, 8u, 4u);
    for (unsigned step = 0u; controller.calculus_job_active && step < 16u;
         ++step) (void)calculator_controller_poll(&controller);
    assert(!controller.calculus_job_active && !ui.error &&
           ui.result_valid && controller.engine.ans == 599584916.0 &&
           controller.engine.decimal_ans.exponent == 8 &&
           controller.engine.decimal_ans.digits[0] == 5u &&
           controller.engine.decimal_ans.digits[1] == 9u &&
           controller.engine.decimal_ans.digits[2] == 9u &&
           controller.numeric_job_context == NULL);

    strcpy(ui.expression, "sum(0.1,1,20)+sum(0.1,1,10)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    ui.result_valid = false;
    press(&ui, &controller, 8u, 4u);
    for (unsigned step = 0u; controller.calculus_job_active && step < 64u;
         ++step) (void)calculator_controller_poll(&controller);
    assert(!controller.calculus_job_active && !ui.error &&
           atof(ui.result) == 3.0 && controller.engine.ans == 3.0 &&
           controller.engine.decimal_ans.exponent == 0 &&
           controller.engine.decimal_ans.digits[0] == 3u &&
           controller.numeric_job_context == NULL);

    controller.engine.ans = 37.0;
    assert(calculator_engine_sync_decimal_ans(&controller.engine, 37.0) ==
           CALC_OK);
    strcpy(ui.expression, "sum(x,1,2)+sum(x,3,4)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    ui.result_valid = false;
    press(&ui, &controller, 8u, 4u);
    assert(controller.calculus_job_active &&
           controller.calculus_operation_count == 2u);
    for (unsigned step = 0u; controller.calculus_job_active && step < 16u;
         ++step) (void)calculator_controller_poll(&controller);
    assert(!controller.calculus_job_active && !ui.error && ui.result_valid &&
           atof(ui.result) == 10.0 && controller.engine.ans == 10.0 &&
           controller.numeric_job_context == NULL &&
           controller.calculus_operation_count == 0u);

    strcpy(ui.expression, "sum(x,1,3)+int(x,0,1)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    ui.result_valid = false;
    press(&ui, &controller, 8u, 4u);
    assert(controller.calculus_job_active &&
           controller.calculus_operation_count == 2u);
    for (unsigned step = 0u; controller.calculus_job_active && step < 256u;
         ++step) (void)calculator_controller_poll(&controller);
    assert(!controller.calculus_job_active && !ui.error && ui.result_valid &&
           atof(ui.result) == 6.5 && controller.engine.ans == 6.5 &&
           controller.numeric_job_context == NULL);

    controller.engine.ans = 37.0;
    assert(calculator_engine_sync_decimal_ans(&controller.engine, 37.0) ==
           CALC_OK);
    strcpy(ui.expression, "sum(x,1,2)->A:A+3");
    ui.cursor = (uint16_t)strlen(ui.expression);
    ui.result_valid = false;
    press(&ui, &controller, 8u, 4u);
    assert(controller.calculus_job_active &&
           controller.calculus_store_variable == 'A');
    for (unsigned step = 0u; controller.calculus_job_active && step < 16u;
         ++step) (void)calculator_controller_poll(&controller);
    assert(!controller.calculus_job_active && !ui.error &&
           ui.statement_running && controller.engine.ans == 3.0 &&
           calculator_engine_get_variable(&controller.engine, 'A', &value) ==
               CALC_OK && value == 3.0);
    press(&ui, &controller, 8u, 4u);
    assert(!ui.error && !ui.statement_running &&
           controller.engine.ans == 6.0 && atof(ui.result) == 6.0);

    strcpy(ui.expression, "1->D:sum(x,D,3)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    ui.result_valid = false;
    press(&ui, &controller, 8u, 4u);
    assert(!ui.error && ui.statement_running && controller.engine.ans == 1.0);
    press(&ui, &controller, 8u, 4u);
    assert(controller.calculus_job_active && ui.statement_running);
    for (unsigned step = 0u; controller.calculus_job_active && step < 16u;
         ++step) (void)calculator_controller_poll(&controller);
    assert(!controller.calculus_job_active && !ui.error &&
           !ui.statement_running && atof(ui.result) == 6.0 &&
           controller.engine.ans == 6.0 &&
           calculator_engine_get_variable(&controller.engine, 'D', &value) ==
               CALC_OK && value == 1.0);

    strcpy(ui.expression, "sum(x,1,2)->B:1/0");
    ui.cursor = (uint16_t)strlen(ui.expression);
    ui.result_valid = false;
    press(&ui, &controller, 8u, 4u);
    assert(controller.calculus_job_active);
    for (unsigned step = 0u; controller.calculus_job_active && step < 16u;
         ++step) (void)calculator_controller_poll(&controller);
    assert(!controller.calculus_job_active && !ui.error &&
           ui.statement_running && controller.engine.ans == 3.0 &&
           calculator_engine_get_variable(&controller.engine, 'B', &value) ==
               CALC_OK && value == 3.0);
    press(&ui, &controller, 8u, 4u);
    assert(ui.error && ui.message_id == CALCULATOR_UI_MESSAGE_DIVIDE_BY_ZERO &&
           ui.statement_running && controller.engine.ans == 3.0 &&
           calculator_engine_get_variable(&controller.engine, 'B', &value) ==
               CALC_OK && value == 3.0);
    ui.error = false;
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    ui.statement_running = false;
    ui.statement_offset = 0u;

    strcpy(ui.expression, "1->C:2+sum(x,1,2)/0");
    ui.cursor = (uint16_t)strlen(ui.expression);
    ui.result_valid = false;
    press(&ui, &controller, 8u, 4u);
    assert(!ui.error && ui.statement_running && controller.engine.ans == 1.0);
    press(&ui, &controller, 8u, 4u);
    assert(controller.calculus_job_active);
    for (unsigned step = 0u; controller.calculus_job_active && step < 16u;
         ++step) (void)calculator_controller_poll(&controller);
    assert(!controller.calculus_job_active && ui.error &&
           ui.message_id == CALCULATOR_UI_MESSAGE_DIVIDE_BY_ZERO &&
           ui.error_cursor == (uint16_t)(strstr(ui.expression, "/0") -
                                          ui.expression) &&
           ui.statement_running && controller.engine.ans == 1.0);
    ui.error = false;
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    ui.statement_running = false;
    ui.statement_offset = 0u;

    {
        char dense[CALCULATOR_UI_EXPRESSION_CAPACITY];
        size_t used = 0u;
        for (unsigned index = 0u; index < 19u; ++index) {
            static const char token[] = "sum(0,0,0)";
            memcpy(dense + used, token, sizeof(token) - 1u);
            used += sizeof(token) - 1u;
        }
        dense[used] = '\0';
        assert(used == 190u);
        strcpy(ui.expression, dense);
        ui.cursor = (uint16_t)used;
        ui.result_valid = false;
        press(&ui, &controller, 8u, 4u);
        assert(controller.calculus_job_active &&
               controller.calculus_operation_count == 19u);
        for (unsigned step = 0u; controller.calculus_job_active && step < 32u;
             ++step) (void)calculator_controller_poll(&controller);
        assert(!controller.calculus_job_active && !ui.error &&
               ui.result_valid && atof(ui.result) == 0.0 &&
               controller.engine.ans == 0.0 &&
               controller.numeric_job_context == NULL);
    }

    {
        char dense[CALCULATOR_UI_EXPRESSION_CAPACITY];
        size_t used = 0u;
        for (unsigned index = 0u; index < 21u; ++index) {
            static const char token[] = "d/dx(x,0)";
            memcpy(dense + used, token, sizeof(token) - 1u);
            used += sizeof(token) - 1u;
        }
        dense[used] = '\0';
        assert(used == 189u);
        strcpy(ui.expression, dense);
        ui.cursor = (uint16_t)used;
        ui.result_valid = false;
        press(&ui, &controller, 8u, 4u);
        assert(controller.calculus_job_active &&
               controller.calculus_operation_count == 21u);
        for (unsigned step = 0u; controller.calculus_job_active && step < 512u;
             ++step) (void)calculator_controller_poll(&controller);
        assert(!controller.calculus_job_active && !ui.error &&
               ui.result_valid && atof(ui.result) == 1.0 &&
               fabs(controller.engine.ans - 1.0) < 1.0e-12 &&
               controller.numeric_job_context == NULL);
    }

    controller.engine.ans = 37.0;
    assert(calculator_engine_sync_decimal_ans(&controller.engine, 37.0) ==
           CALC_OK);
    strcpy(ui.expression, "sum(x,1,2)+int(sin(1000*x),0,1)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    ui.result_valid = false;
    press(&ui, &controller, 8u, 4u);
    assert(controller.calculus_job_active &&
           controller.calculus_operation_count == 2u);
    assert(!calculator_controller_poll(&controller));
    assert(controller.calculus_job_active);
    assert(calculator_controller_poll(&controller));
    assert(controller.calculus_job_active && ui.calculus_job_kind == 1u &&
           controller.engine.ans == 37.0);
    press(&ui, &controller, 5u, 4u); /* AC cancels the second operation */
    assert(!controller.calculus_job_active && !ui.error &&
           controller.engine.ans == 37.0 &&
           controller.numeric_job_context == NULL &&
           controller.calculus_operation_count == 0u);

    ui.error = false;
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    controller.engine.ans = 37.0;
    assert(calculator_engine_sync_decimal_ans(&controller.engine, 37.0) ==
           CALC_OK);
    strcpy(ui.expression, "sum(x,1,2)+sum(1/(x-2),1,3)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    ui.result_valid = false;
    press(&ui, &controller, 8u, 4u);
    for (unsigned step = 0u; controller.calculus_job_active && step < 16u;
         ++step) (void)calculator_controller_poll(&controller);
    assert(!controller.calculus_job_active && ui.error &&
           ui.message_id == CALCULATOR_UI_MESSAGE_DIVIDE_BY_ZERO &&
           controller.engine.ans == 37.0 &&
           controller.numeric_job_context == NULL &&
           controller.calculus_operation_count == 0u);

    ui.error = false;
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    controller.engine.ans = 37.0;
    assert(calculator_engine_sync_decimal_ans(&controller.engine, 37.0) ==
           CALC_OK);
    strcpy(ui.expression, "sum(sum(x,1,2),1,2)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    ui.result_valid = false;
    press(&ui, &controller, 8u, 4u);
    assert(!controller.calculus_job_active && ui.error &&
           ui.message_id ==
               CALCULATOR_UI_MESSAGE_CALCULUS_COMBINATION_UNAVAILABLE &&
           controller.engine.ans == 37.0);

    ui.error = false;
    strcpy(ui.expression, "2+sum(x,1,3)/0");
    ui.cursor = (uint16_t)strlen(ui.expression);
    ui.result_valid = false;
    press(&ui, &controller, 8u, 4u);
    assert(controller.calculus_job_active);
    for (unsigned step = 0u; controller.calculus_job_active && step < 8u;
         ++step) (void)calculator_controller_poll(&controller);
    assert(!controller.calculus_job_active && ui.error &&
           ui.message_id == CALCULATOR_UI_MESSAGE_DIVIDE_BY_ZERO &&
           ui.error_cursor == (uint16_t)(strstr(ui.expression, "/0") -
                                          ui.expression) &&
           controller.engine.ans == 37.0 &&
           controller.numeric_job_context == NULL &&
           numeric_workspace_size == 0u);
    ui.error = false;
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;

    strcpy(ui.expression, "d/dx(sin(1000*x),0)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    ui.result_valid = false;
    controller.engine.ans = 23.0;
    assert(calculator_engine_sync_decimal_ans(&controller.engine, 23.0) ==
           CALC_OK);
    press(&ui, &controller, 8u, 4u);
    assert(controller.calculus_job_active && ui.calculus_job_running &&
           ui.calculus_job_kind == 2u);
    assert(!calculator_controller_poll(&controller));
    press(&ui, &controller, 5u, 4u); /* AC cancels derivative refinement */
    assert(!controller.calculus_job_active && !ui.calculus_job_running &&
           !ui.error && ui.screen == CALCULATOR_UI_SCREEN_CALCULATE &&
           controller.engine.ans == 23.0);
    assert(controller.numeric_job_context == NULL &&
           numeric_workspace_size == 0u);

    strcpy(ui.expression, "2+int(x,0,1)/0");
    ui.cursor = (uint16_t)strlen(ui.expression);
    ui.result_valid = false;
    ui.error = false;
    controller.engine.ans = 31.0;
    assert(calculator_engine_sync_decimal_ans(&controller.engine, 31.0) ==
           CALC_OK);
    press(&ui, &controller, 8u, 4u);
    assert(controller.calculus_job_active);
    for (unsigned step = 0u; controller.calculus_job_active && step < 8192u;
         ++step) (void)calculator_controller_poll(&controller);
    assert(!controller.calculus_job_active && ui.error &&
           ui.message_id == CALCULATOR_UI_MESSAGE_DIVIDE_BY_ZERO &&
           ui.error_cursor >= (uint16_t)(strstr(ui.expression, "/0") -
                                         ui.expression) &&
           controller.engine.ans == 31.0);
    assert(controller.numeric_job_context == NULL &&
           numeric_workspace_size == 0u);

    ui.error = false;
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    ui.message_id = CALCULATOR_UI_MESSAGE_NONE;
    controller.engine.ans = 23.0;
    assert(calculator_engine_sync_decimal_ans(&controller.engine, 23.0) ==
           CALC_OK);
    controller.engine.decimal_valid_mask &= (uint16_t)~1u;
    strcpy(ui.expression, "sum(Ans+x,1,2)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    ui.result_valid = false;
    press(&ui, &controller, 8u, 4u);
    assert(controller.calculus_job_active);
    assert(calculator_controller_poll(&controller));
    assert(!controller.calculus_job_active && ui.error &&
           ui.message_id == CALCULATOR_UI_MESSAGE_UNSUPPORTED_OPERATION &&
           strcmp(ui.message, "不支持此运算") == 0 &&
           controller.engine.ans == 23.0 &&
           controller.numeric_job_context == NULL && numeric_workspace_size == 0u);
}

static void test_numeric_workspace_failure_is_transactional(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    calc_decimal_t saved_decimal;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    calculator_controller_set_workspace_allocator(&controller,
        reject_numeric_workspace, test_workspace_noop_release, NULL);
    controller.engine.ans = 41.0;
    assert(calculator_engine_sync_decimal_ans(&controller.engine, 41.0) ==
           CALC_OK);
    saved_decimal = controller.engine.decimal_ans;
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    ui.app = CALCULATOR_UI_APP_CALCULATE;
    strcpy(ui.expression, "Ans+int(x,0,1)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    press(&ui, &controller, 8u, 4u);
    /* Allocation failure must prevent the asynchronous job from starting and
       preserve Ans and its decimal shadow exactly. */
    assert(ui.error && !controller.calculus_job_active &&
           !ui.calculus_job_running && controller.engine.ans == 41.0 &&
           memcmp(&controller.engine.decimal_ans, &saved_decimal,
                  sizeof(saved_decimal)) == 0);
}

static void test_integral_result_keeps_decimal_for_formatting(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    enable_test_numeric_workspace(&controller);
    ui.number_format = 2u;
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    ui.app = CALCULATOR_UI_APP_CALCULATE;
    strcpy(ui.expression, "int(x,0,1)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    press(&ui, &controller, 8u, 4u);
    for (unsigned step = 0u; controller.calculus_job_active && step < 64u;
         ++step) (void)calculator_controller_poll(&controller);
    assert(!controller.calculus_job_active && ui.result_valid && !ui.error &&
           controller.scalar_result_decimal_valid &&
           strcmp(ui.result, "0.50") == 0);
    ui.catalog_return_screen = CALCULATOR_UI_SCREEN_CALCULATE;
    ui.format_selection = 1u;
    ui.result_format_mask_valid = true;
    ui.result_format_mask = (uint16_t)(1u << 1);
    ui.pending_action = CALCULATOR_UI_ACTION_FORMAT_RESULT;
    assert(calculator_controller_process(&controller) ==
           CALCULATOR_UI_ACTION_FORMAT_RESULT);
    assert(strcmp(ui.result, "0.50") == 0 && controller.engine.ans == 0.5);

    strcpy(ui.expression, "int(x,0,0.10000000000000000000001)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    ui.result_valid = false;
    press(&ui, &controller, 8u, 4u);
    for (unsigned step = 0u; controller.calculus_job_active && step < 64u;
         ++step) (void)calculator_controller_poll(&controller);
    assert(!controller.calculus_job_active && ui.result_valid && !ui.error &&
           controller.scalar_result_decimal_valid &&
           controller.scalar_result_decimal.exponent == -3 &&
           controller.scalar_result_decimal.digits[0] == 5u &&
           controller.scalar_result_decimal.digits[21] == 1u);

    strcpy(ui.expression, "int(x,0.10000000000000000000001,0)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    ui.result_valid = false;
    press(&ui, &controller, 8u, 4u);
    for (unsigned step = 0u; controller.calculus_job_active && step < 64u;
         ++step) (void)calculator_controller_poll(&controller);
    assert(!controller.calculus_job_active && ui.result_valid && !ui.error &&
           controller.scalar_result_decimal_valid &&
           controller.scalar_result_decimal.sign == 2u &&
           controller.scalar_result_decimal.exponent == -3 &&
           controller.scalar_result_decimal.digits[21] == 1u);

    ui.angle = CALCULATOR_UI_ANGLE_RAD;
    strcpy(ui.expression, "int(sin(pi*x),0,1)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    ui.result_valid = false;
    press(&ui, &controller, 8u, 4u);
    for (unsigned step = 0u; controller.calculus_job_active && step < 4096u;
         ++step) (void)calculator_controller_poll(&controller);
    assert(!controller.calculus_job_active && ui.result_valid && !ui.error &&
           controller.scalar_result_decimal_valid &&
           fabs(controller.scalar_result_value - 2.0 / 3.14159265358979323846) <
               1e-9);

    controller.engine.ans = 23.0;
    assert(calculator_engine_sync_decimal_ans(&controller.engine, 23.0) ==
           CALC_OK);
    strcpy(ui.expression, "int(x,Pol(3,4),1)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    ui.result_valid = false;
    press(&ui, &controller, 8u, 4u);
    assert(ui.error && !controller.calculus_job_active &&
           !ui.calculus_job_running && controller.engine.ans == 23.0 &&
           numeric_workspace_size == 0u);
}

static void test_derivative_result_keeps_decimal_for_formatting(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    enable_test_numeric_workspace(&controller);
    ui.number_format = 2u;
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    ui.app = CALCULATOR_UI_APP_CALCULATE;
    strcpy(ui.expression, "d/dx(x^2,0.1,1e-16)");
    ui.cursor = (uint16_t)strlen(ui.expression);
    press(&ui, &controller, 8u, 4u);
    for (unsigned step = 0u; controller.calculus_job_active && step < 64u;
         ++step) (void)calculator_controller_poll(&controller);
    assert(!controller.calculus_job_active && ui.result_valid && !ui.error &&
           controller.scalar_result_decimal_valid &&
           strcmp(ui.result, "0.20") == 0 &&
           fabs(controller.scalar_result_value - 0.2) < 1.0e-14 &&
           memcmp(&controller.scalar_result_decimal, &controller.engine.decimal_ans,
                  sizeof(calc_decimal_t)) == 0);

    ui.catalog_return_screen = CALCULATOR_UI_SCREEN_CALCULATE;
    ui.format_selection = 1u;
    ui.result_format_mask_valid = true;
    ui.result_format_mask = (uint16_t)(1u << 1);
    ui.pending_action = CALCULATOR_UI_ACTION_FORMAT_RESULT;
    assert(calculator_controller_process(&controller) ==
           CALCULATOR_UI_ACTION_FORMAT_RESULT);
    assert(strcmp(ui.result, "0.20") == 0 &&
           memcmp(&controller.scalar_result_decimal, &controller.engine.decimal_ans,
                  sizeof(calc_decimal_t)) == 0 && numeric_workspace_size == 0u);

    controller.engine.ans = 19.0;
    assert(calculator_engine_sync_decimal_ans(&controller.engine, 19.0) ==
           CALC_OK);
    ui.screen = CALCULATOR_UI_SCREEN_CALCULATE;
    strcpy(ui.expression, "d/dx(x^2,0.1,Pol(3,4))");
    ui.cursor = (uint16_t)strlen(ui.expression);
    ui.result_valid = false;
    press(&ui, &controller, 8u, 4u);
    assert(ui.error && !controller.calculus_job_active &&
           !ui.calculus_job_running && controller.engine.ans == 19.0 &&
           numeric_workspace_size == 0u);
}

static void test_inequality_selector_and_coefficient_editor(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    press(&ui, &controller, 0u, 4u); /* HOME */
    press(&ui, &controller, 5u, 2u); /* 9: Inequality */
    assert(ui.app == CALCULATOR_UI_APP_INEQUALITY &&
           ui.screen == CALCULATOR_UI_SCREEN_EQUATION_SIZE &&
           ui.equation_size == 2u);
    press(&ui, &controller, 8u, 4u); /* choose degree 2 */
    assert(ui.screen == CALCULATOR_UI_SCREEN_INEQUALITY_RELATION);
    press(&ui, &controller, 1u, 2u); /* < */
    press(&ui, &controller, 1u, 2u); /* >= */
    assert(ui.advanced_operation == CALC_RELATION_GREATER_EQUAL);
    press(&ui, &controller, 8u, 4u);
    assert(ui.screen == CALCULATOR_UI_SCREEN_EQUATION_COEFFICIENTS &&
           strcmp(ui.advanced_fields[0], "0,0,0") == 0);
    press(&ui, &controller, 7u, 0u); /* a = 1 */
    press(&ui, &controller, 8u, 4u);
    press(&ui, &controller, 7u, 1u); /* b = 2 */
    press(&ui, &controller, 8u, 4u);
    press(&ui, &controller, 3u, 0u); /* c = -3 */
    press(&ui, &controller, 7u, 2u);
    press(&ui, &controller, 8u, 4u); /* confirm final coefficient */
    press(&ui, &controller, 8u, 4u); /* solve */
    assert(ui.screen == CALCULATOR_UI_SCREEN_ADVANCED_RESULT &&
           strcmp(ui.advanced_result, "x≤-3, 1≤x") == 0);
    press(&ui, &controller, 5u, 4u); /* return to coefficients */
    assert(ui.screen == CALCULATOR_UI_SCREEN_EQUATION_COEFFICIENTS &&
           strcmp(ui.advanced_fields[0], "1,2,-3") == 0);
    press(&ui, &controller, 5u, 4u); /* AC clears the coefficients */
    press(&ui, &controller, 5u, 4u); /* AC returns to relation */
    assert(ui.screen == CALCULATOR_UI_SCREEN_INEQUALITY_RELATION);
    press(&ui, &controller, 5u, 4u); /* AC returns to degree */
    assert(ui.screen == CALCULATOR_UI_SCREEN_EQUATION_SIZE);

    ui.app = CALCULATOR_UI_APP_INEQUALITY;
    ui.screen = CALCULATOR_UI_SCREEN_ADVANCED;
    ui.advanced_operation = CALC_RELATION_GREATER;
    ui.number_format = 2u;
    strcpy(ui.advanced_fields[0], "1,0,-2");
    ui.pending_action = CALCULATOR_UI_ACTION_ADVANCED_EVALUATE;
    assert(calculator_controller_process(&controller) ==
           CALCULATOR_UI_ACTION_ADVANCED_EVALUATE && !ui.error &&
           strstr(ui.advanced_result, "1.41") != NULL);

    ui.app = CALCULATOR_UI_APP_INEQUALITY;
    ui.screen = CALCULATOR_UI_SCREEN_ADVANCED;
    ui.output = CALCULATOR_UI_OUTPUT_LINEAR;
    ui.advanced_operation = CALC_RELATION_GREATER_EQUAL;
    ui.number_format = 0u;
    strcpy(ui.advanced_fields[0], "1,2,-3");
    ui.pending_action = CALCULATOR_UI_ACTION_ADVANCED_EVALUATE;
    assert(calculator_controller_process(&controller) ==
           CALCULATOR_UI_ACTION_ADVANCED_EVALUATE);
    assert(!ui.error && strcmp(ui.advanced_result,
           "x≤a, b≤x\na=-3\nb=1") == 0);
    {
        static const calculator_ui_output_t output_modes[] = {
            CALCULATOR_UI_OUTPUT_MATH_DECIMAL,
            CALCULATOR_UI_OUTPUT_LINEAR_DECIMAL
        };
        size_t mode;
        for (mode = 0u; mode < sizeof(output_modes) / sizeof(output_modes[0]);
             ++mode) {
            ui.output = output_modes[mode];
            ui.pending_action = CALCULATOR_UI_ACTION_ADVANCED_EVALUATE;
            assert(calculator_controller_process(&controller) ==
                   CALCULATOR_UI_ACTION_ADVANCED_EVALUATE && !ui.error &&
                   strcmp(ui.advanced_result,
                       "x≤a, b≤x\na=-3\nb=1") == 0);
        }
    }
}

static void enter_coefficient_text(calculator_ui_t *ui,
                                   calculator_controller_t *controller,
                                   const char *text)
{
    const char *cursor;
    for (cursor = text; *cursor != '\0'; ++cursor) {
        if (*cursor == '-') {
            press(ui, controller, 3u, 0u);
        } else if (*cursor >= '0' && *cursor <= '9') {
            uint8_t digit = (uint8_t)(*cursor - '0');
            if (digit == 0u) press(ui, controller, 8u, 0u);
            else press(ui, controller, (uint8_t)(7u - (digit - 1u) / 3u),
                       (uint8_t)((digit - 1u) % 3u));
        }
    }
}

static void test_inequality_cubic_and_quartic_keyflows(void)
{
    static const char *const cubic[] = {"1", "0", "-1", "0"};
    static const char *const quartic[] = {"1", "0", "-5", "0", "4"};
    calculator_ui_t ui;
    calculator_controller_t controller;
    uint8_t degree;
    for (degree = 3u; degree <= 4u; ++degree) {
        const char *const *coefficients = degree == 3u ? cubic : quartic;
        uint8_t index;
        calculator_ui_init(&ui);
        calculator_controller_init(&controller, &ui);
        press(&ui, &controller, 0u, 4u); /* HOME */
        press(&ui, &controller, 5u, 2u); /* 9: Inequality */
        for (index = 2u; index < degree; ++index)
            press(&ui, &controller, 1u, 2u);
        press(&ui, &controller, 8u, 4u); /* choose degree */
        assert(ui.equation_size == degree &&
               ui.screen == CALCULATOR_UI_SCREEN_INEQUALITY_RELATION);
        press(&ui, &controller, 7u, 0u); /* 1: > 0 */
        assert(ui.advanced_operation == CALC_RELATION_GREATER &&
               ui.screen == CALCULATOR_UI_SCREEN_EQUATION_COEFFICIENTS);
        for (index = 0u; index <= degree; ++index) {
            enter_coefficient_text(&ui, &controller, coefficients[index]);
            press(&ui, &controller, 8u, 4u);
        }
        press(&ui, &controller, 8u, 4u); /* solve */
        assert(ui.screen == CALCULATOR_UI_SCREEN_ADVANCED_RESULT &&
               ui.advanced_result_valid && !ui.error);
        if (degree == 3u) {
            assert(strstr(ui.advanced_result, "-1<x<") != NULL &&
                   strstr(ui.advanced_result, "1<x") != NULL);
        } else {
            assert(strcmp(ui.advanced_result, "x<-2\n-1<x<1\n2<x") == 0);
        }
    }
}

static void test_ratio_decimal_input_and_sto_preserve_source(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    calc_decimal_t expected;
    calc_decimal_t stored;
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    ui.app = CALCULATOR_UI_APP_RATIO;
    ui.advanced_operation = 0u;
    strcpy(ui.advanced_fields[0], "1e20+1");
    strcpy(ui.advanced_fields[1], "1");
    strcpy(ui.advanced_fields[3], "1");
    assert(calculator_engine_eval_simple_cw_decimal(&controller.engine,
        "1e20+1", &expected) == CALC_OK);
    assert(calculator_engine_sync_decimal_ans(&controller.engine, 42.0) == CALC_OK);
    ui.number_format = 2u;
    ui.pending_action = CALCULATOR_UI_ACTION_ADVANCED_EVALUATE;
    (void)calculator_controller_process(&controller);
    assert(!ui.error && controller.scalar_result_decimal_valid &&
           strcmp(ui.advanced_result, "X=100000000000000000001.00") == 0 &&
           memcmp(&expected, &controller.scalar_result_decimal, sizeof(expected)) == 0);
    assert(controller.engine.ans == 42.0);
    press(&ui, &controller, 4u, 0u);
    ui.catalog_index = 0u;
    press(&ui, &controller, 8u, 4u);
    ui.catalog_index = 1u;
    press(&ui, &controller, 8u, 4u);
    assert(calculator_engine_get_variable_decimal_v1(&controller.engine, 'A', &stored) == CALC_OK &&
           memcmp(&stored, &expected, sizeof(expected)) == 0);
    ui.advanced_operation = 1u;
    strcpy(ui.advanced_fields[0], "1");
    strcpy(ui.advanced_fields[1], "1e20+1");
    strcpy(ui.advanced_fields[2], "1");
    ui.pending_action = CALCULATOR_UI_ACTION_ADVANCED_EVALUATE;
    (void)calculator_controller_process(&controller);
    assert(!ui.error && memcmp(&expected, &controller.scalar_result_decimal, sizeof(expected)) == 0);
    strcpy(ui.advanced_fields[0], "0");
    ui.pending_action = CALCULATOR_UI_ACTION_ADVANCED_EVALUATE;
    (void)calculator_controller_process(&controller);
    assert(ui.error && controller.engine.ans == 42.0);
    assert(calculator_engine_get_variable_decimal_v1(&controller.engine, 'A', &stored) == CALC_OK &&
           memcmp(&stored, &expected, sizeof(expected)) == 0);
    calculator_controller_deinit(&controller);
}

static void test_ratio_type_and_coefficient_editor(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    char value[16];
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    press(&ui, &controller, 0u, 4u); /* HOME */
    ui.menu_index = 9u; /* Ratio */
    press(&ui, &controller, 8u, 4u);
    assert(ui.app == CALCULATOR_UI_APP_RATIO &&
           ui.screen == CALCULATOR_UI_SCREEN_RATIO_TYPE);

    press(&ui, &controller, 7u, 0u); /* 1: A:B=X:D */
    assert(ui.screen == CALCULATOR_UI_SCREEN_EQUATION_COEFFICIENTS &&
           strcmp(ui.advanced_fields[0], "0") == 0 &&
           strcmp(ui.advanced_fields[1], "0") == 0 &&
           strcmp(ui.advanced_fields[3], "0") == 0 &&
           calculator_ui_equation_coefficient_value(&ui, 0u, 2u,
               value, sizeof(value)) && value[0] == '\0');
    press(&ui, &controller, 7u, 1u); /* A=2 */
    press(&ui, &controller, 8u, 4u);
    press(&ui, &controller, 7u, 2u); /* B=3 */
    press(&ui, &controller, 8u, 4u);
    assert(ui.equation_coefficient_column == 3u); /* X is skipped automatically. */
    press(&ui, &controller, 7u, 0u); /* D=1 */
    press(&ui, &controller, 7u, 1u); /* D=12 */
    press(&ui, &controller, 8u, 4u); /* confirm D */
    press(&ui, &controller, 8u, 4u); /* solve */
    assert(ui.screen == CALCULATOR_UI_SCREEN_ADVANCED_RESULT &&
           strcmp(ui.advanced_result, "X=8") == 0);
    ui.number_format = 2u;
    ui.screen = CALCULATOR_UI_SCREEN_ADVANCED;
    ui.pending_action = CALCULATOR_UI_ACTION_ADVANCED_EVALUATE;
    assert(calculator_controller_process(&controller) ==
           CALCULATOR_UI_ACTION_ADVANCED_EVALUATE && !ui.error &&
           strcmp(ui.advanced_result, "X=8.00") == 0);
    ui.number_format = 0u;
    press(&ui, &controller, 4u, 0u); /* STO */
    assert(ui.screen == CALCULATOR_UI_SCREEN_CATALOG && ui.catalog_kind == 5u);
    press(&ui, &controller, 8u, 4u); /* select A */
    press(&ui, &controller, 1u, 2u); /* assign */
    press(&ui, &controller, 8u, 4u);
    {
        double stored;
        assert(calculator_engine_get_variable(&controller.engine, 'A',
            &stored) == CALC_OK && stored == 8.0);
    }
    press(&ui, &controller, 5u, 4u); /* AC back to ratio entries */
    assert(ui.screen == CALCULATOR_UI_SCREEN_EQUATION_COEFFICIENTS &&
           strcmp(ui.advanced_fields[0], "2") == 0 &&
           strcmp(ui.advanced_fields[1], "3") == 0 &&
           strcmp(ui.advanced_fields[3], "12") == 0);
    press(&ui, &controller, 5u, 4u); /* AC: clear known coefficients */
    assert(strcmp(ui.advanced_fields[0], "0") == 0 &&
           strcmp(ui.advanced_fields[1], "0") == 0 &&
           ui.advanced_fields[2][0] == '\0' &&
           strcmp(ui.advanced_fields[3], "0") == 0);
    assert(calculator_ui_equation_coefficient_value(&ui, 0u, 2u,
        value, sizeof(value)) && value[0] == '\0');
    press(&ui, &controller, 5u, 4u); /* AC returns to ratio form */
    assert(ui.screen == CALCULATOR_UI_SCREEN_RATIO_TYPE);

    press(&ui, &controller, 7u, 1u); /* 2: A:B=C:X */
    assert(ui.advanced_operation == 1u &&
           strcmp(ui.advanced_fields[0], "0") == 0 &&
           strcmp(ui.advanced_fields[1], "0") == 0 &&
           calculator_ui_equation_coefficient_value(&ui, 0u, 3u,
               value, sizeof(value)) && value[0] == '\0');
    press(&ui, &controller, 7u, 0u); /* A=1 */
    press(&ui, &controller, 8u, 4u);
    press(&ui, &controller, 7u, 1u); /* B=2 */
    press(&ui, &controller, 8u, 4u);
    press(&ui, &controller, 5u, 3u); /* DEL: C=0 */
    press(&ui, &controller, 5u, 1u); /* C=8 */
    press(&ui, &controller, 8u, 4u);
    press(&ui, &controller, 8u, 4u); /* solve */
    assert(ui.screen == CALCULATOR_UI_SCREEN_ADVANCED_RESULT &&
           strcmp(ui.advanced_result, "X=16") == 0);

    ui.advanced_operation = 0u;
    strcpy(ui.advanced_fields[0], "0");
    strcpy(ui.advanced_fields[1], "2");
    strcpy(ui.advanced_fields[3], "12");
    ui.screen = CALCULATOR_UI_SCREEN_ADVANCED;
    ui.pending_action = CALCULATOR_UI_ACTION_ADVANCED_EVALUATE;
    assert(calculator_controller_process(&controller) ==
           CALCULATOR_UI_ACTION_ADVANCED_EVALUATE && ui.error && !ui.advanced_result_valid);
    strcpy(ui.advanced_fields[1], "0");
    ui.screen = CALCULATOR_UI_SCREEN_ADVANCED;
    ui.error = false;
    ui.pending_action = CALCULATOR_UI_ACTION_ADVANCED_EVALUATE;
    assert(calculator_controller_process(&controller) ==
           CALCULATOR_UI_ACTION_ADVANCED_EVALUATE && ui.error && !ui.advanced_result_valid);
    ui.advanced_operation = 1u;
    strcpy(ui.advanced_fields[0], "1");
    strcpy(ui.advanced_fields[1], "0");
    strcpy(ui.advanced_fields[2], "3");
    ui.error = false;
    ui.message[0] = '\0';
    ui.screen = CALCULATOR_UI_SCREEN_ADVANCED;
    ui.pending_action = CALCULATOR_UI_ACTION_ADVANCED_EVALUATE;
    assert(calculator_controller_process(&controller) ==
           CALCULATOR_UI_ACTION_ADVANCED_EVALUATE && ui.error && !ui.advanced_result_valid);
    strcpy(ui.advanced_fields[0], "0");
    ui.error = false;
    ui.screen = CALCULATOR_UI_SCREEN_ADVANCED;
    ui.pending_action = CALCULATOR_UI_ACTION_ADVANCED_EVALUATE;
    assert(calculator_controller_process(&controller) ==
           CALCULATOR_UI_ACTION_ADVANCED_EVALUATE && ui.error && !ui.advanced_result_valid);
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
    assert(calculator_ui_semantic_key(0u, 4u, false, false) ==
           CALCULATOR_UI_SEMANTIC_HOME);
    assert(calculator_ui_semantic_key(0u, 4u, true, false) ==
           CALCULATOR_UI_SEMANTIC_SETTINGS);
    assert(calculator_ui_semantic_key(1u, 0u, false, false) ==
           CALCULATOR_UI_SEMANTIC_CATALOG);
    assert(calculator_ui_semantic_key(1u, 1u, false, false) ==
           CALCULATOR_UI_SEMANTIC_TOOLS);
    /* Option C: `01` is the ALPHA letter layer again, not a BACK key. */
    assert(calculator_ui_semantic_key(0u, 1u, false, false) ==
           CALCULATOR_UI_SEMANTIC_ALPHA);
    assert(calculator_ui_semantic_key(0u, 1u, true, false) ==
           CALCULATOR_UI_SEMANTIC_ALPHA);
    assert(calculator_ui_semantic_key(8u, 4u, true, true) ==
           CALCULATOR_UI_SEMANTIC_D991_EXTENSIONS);
    assert(calculator_ui_semantic_key(0u, 1u, false, false) !=
           CALCULATOR_UI_SEMANTIC_BACK);
    assert(calculator_ui_semantic_key(4u, 0u, false, false) ==
           CALCULATOR_UI_SEMANTIC_VARIABLE);
    assert(calculator_ui_semantic_key(4u, 5u, false, false) ==
           CALCULATOR_UI_SEMANTIC_FUNCTION);
    assert(calculator_ui_semantic_key(4u, 4u, false, false) ==
           CALCULATOR_UI_SEMANTIC_FORMAT);
    assert(calculator_ui_semantic_key(8u, 4u, false, false) ==
           CALCULATOR_UI_SEMANTIC_EXE);
    assert(calculator_ui_semantic_key(8u, 4u, true, false) ==
           CALCULATOR_UI_SEMANTIC_APPROXIMATE);
    assert(calculator_ui_semantic_key(8u, 5u, false, false) ==
           CALCULATOR_UI_SEMANTIC_OTHER);
    ui.app = CALCULATOR_UI_APP_VECTOR;
    strcpy(ui.advanced_fields[0], "1,2");
    strcpy(ui.advanced_fields[1], "3,4");
    ui.advanced_operation = 2u;
    evaluate(&controller, &ui, CALCULATOR_UI_APP_VECTOR);
    assert(strcmp(ui.advanced_result, "11") == 0);

    strcpy(ui.advanced_fields[0], "1,2,3");
    ui.advanced_fields[1][0] = '\0';
    ui.advanced_fields[2][0] = '\0';
    ui.advanced_fields[3][0] = '\0';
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
    assert(strcmp(ui.advanced_result, "X=2") == 0);
    ui.advanced_operation = 1u;
    evaluate(&controller, &ui, CALCULATOR_UI_APP_RATIO);
    assert(strcmp(ui.advanced_result, "X=6") == 0);

    /* an+bn linear system: 2x+y=5, x-y=1 -> x=2, y=1. */
    ui.advanced_operation = 0u;
    strcpy(ui.advanced_fields[0], "2");
    strcpy(ui.advanced_fields[1], "2,1,5");
    strcpy(ui.advanced_fields[2], "1,-1,1");
    evaluate(&controller, &ui, CALCULATOR_UI_APP_EQUATION);
    assert(strstr(ui.advanced_result, "x=2") != NULL);
    assert(strstr(ui.advanced_result, "y=1") != NULL);

    puts("advanced app tests passed");
    test_memory_keys();
    test_sto_preserves_displayed_decimal_result();
    test_status_errors_use_message_ids();
    test_cw_main_calculator_rejects_real_exponent_overflow();
    test_cw_home_application_order();
    test_cw_base_n_width_and_integer_rules();
    test_format_menu_filters_convertibility();
    test_multiarg_slot_right_navigation();
    test_catalog_function_inserts_slots();
    test_cw_reset_workflow();
    test_cw_history_scope_and_clear_rules();
    test_cw_verification_app_state_and_menu_filter();
    test_cw_verification_calculation_semantics();
    test_cw_function_table_verification_cells();
    test_cw_equation_verification_workflows();
    test_language_setting_and_persistence();
    test_complex_result_setting_persistence();
    test_complex_app_real_decimal_answer_is_not_rewritten();
    test_multiline_font_setting();
    test_cw_key_workflows();
    test_dms_optional_slots_and_default_format();
    test_cw_table_limits();
    test_cw_table_settings_retention();
    test_matrix_integer_powers();
    test_matrix_answer_memory_clears_on_app_change();
    test_matrix_variable_workflow();
    test_vector_angle_decimal_path();
    test_vector_variable_workflow();
    test_vector_result_uses_selected_number_format();
    test_matrix_result_uses_selected_number_format();
    test_decimal_determinant_workspace_failure_is_atomic();
    test_matrix_decimal_arithmetic_and_workspace_transactions();
    test_matrix_cw_limits_reject_generic_state_before_writing();
    test_matrix_decimal_cells_copy_and_cross_result_precision();
    test_cw_resets_keep_decimal_state_coherent();
    test_matrix_bank_allocation_failure_preserves_values();
    test_exponential_regression_models();
    test_cw_statistics_grid_and_frequency();
    test_statistics_type_selection_and_retention();
    test_statistics_scientific_cell_entry();
    test_statistics_row_capacity_and_navigation();
    test_equation_type_selector_and_solve_entry();
    test_equation_solve_continue_prompt();
    test_equation_solve_formats_typed_decimal_result();
    test_equation_solve_keeps_decimal_initial_value();
    test_equation_solve_async_cancel();
    test_calculus_jobs_are_incremental_and_cancelable();
    test_integral_result_keeps_decimal_for_formatting();
    test_derivative_result_keeps_decimal_for_formatting();
    test_numeric_workspace_failure_is_transactional();
    test_inequality_selector_and_coefficient_editor();
    test_inequality_cubic_and_quartic_keyflows();
    test_ratio_type_and_coefficient_editor();
    test_ratio_decimal_input_and_sto_preserve_source();
    test_engineering_symbol_catalog();
    test_d991_tools_are_reached_from_system_settings();
    return 0;
}

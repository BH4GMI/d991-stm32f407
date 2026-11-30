/* Acceptance walk over the ten HOME applications.
 *
 * The front end is a state machine: HOME selects an application, the
 * application opens on its first page, the arrow keys move the focus inside
 * that page, and AC/back returns to the parent page (HOME for an application's
 * own first page).  Each of those steps is a contract that has to survive
 * layout work, so this test drives the same entry points the firmware uses
 * (`calculator_ui_handle_matrix_key` plus `calculator_controller_process`)
 * and asserts the resulting screen, exactly page by page.
 */
#include "calculator_controller.h"
#include "calculator_ui.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static int failures;

static void press(calculator_ui_t *ui, calculator_controller_t *controller,
                  uint8_t row, uint8_t column)
{
    if (!calculator_ui_handle_matrix_key(ui, row, column)) return;
    (void)calculator_controller_process(controller);
}

static void expect_screen(const char *app, const char *step,
                          calculator_ui_t *ui, calculator_ui_screen_t want)
{
    if (ui->screen == want) return;
    ++failures;
    fprintf(stderr, "FAIL %-11s %-24s screen=%d want=%d\n",
            app, step, (int)ui->screen, (int)want);
}

static void expect_int(const char *app, const char *step, int got, int want)
{
    if (got == want) return;
    ++failures;
    fprintf(stderr, "FAIL %-11s %-24s value=%d want=%d\n", app, step, got, want);
}

static void expect_true(const char *app, const char *step, int condition)
{
    if (condition) return;
    ++failures;
    fprintf(stderr, "FAIL %-11s %-24s condition false\n", app, step);
}

/* HOME, AC, and the four arrows on the CW keypad.  Option C removed BACK:
   `54 AC` is the "cancel / one level up" key, `01` is the ALPHA layer. */
enum {
    KEY_HOME_ROW = 0u, KEY_HOME_COL = 4u,
    KEY_AC_ROW = 5u, KEY_AC_COL = 4u,
    KEY_ALPHA_ROW = 0u, KEY_ALPHA_COL = 1u,
    KEY_UP_ROW = 0u, KEY_UP_COL = 3u,
    KEY_DOWN_ROW = 1u, KEY_DOWN_COL = 2u,
    KEY_LEFT_ROW = 0u, KEY_LEFT_COL = 2u,
    KEY_RIGHT_ROW = 1u, KEY_RIGHT_COL = 3u,
    KEY_EXE_ROW = 8u, KEY_EXE_COL = 4u
};

typedef struct {
    const char *name;
    uint8_t row;
    uint8_t column;
    calculator_ui_app_t app;
    calculator_ui_screen_t first_page;
} app_entry_t;

/* Option C: AC clears the line before it leaves a page, so a page with a
   pending entry needs a second press.  The contract is that AC does reach the
   parent page, not that one press is always enough. */
static void press_ac_until_screen_changes(calculator_ui_t *ui,
                                          calculator_controller_t *controller,
                                          calculator_ui_screen_t from)
{
    int tries;
    for (tries = 0; tries < 3 && ui->screen == from; ++tries)
        press(ui, controller, KEY_AC_ROW, KEY_AC_COL);
}

/* The HOME grid in menu order: 1..3 on row 7, 4..6 on row 6, 7..9 on row 5,
 * and 0 (proportion) on row 8 column 0. */
static const app_entry_t entries[] = {
    {"calculate",   7u, 0u, CALCULATOR_UI_APP_CALCULATE,  CALCULATOR_UI_SCREEN_CALCULATE},
    {"complex",     7u, 1u, CALCULATOR_UI_APP_COMPLEX,    CALCULATOR_UI_SCREEN_CALCULATE},
    {"base-n",      7u, 2u, CALCULATOR_UI_APP_BASE_N,     CALCULATOR_UI_SCREEN_CALCULATE},
    {"matrix",      6u, 0u, CALCULATOR_UI_APP_MATRIX,     CALCULATOR_UI_SCREEN_MATRIX_TARGET},
    {"vector",      6u, 1u, CALCULATOR_UI_APP_VECTOR,     CALCULATOR_UI_SCREEN_VECTOR_TARGET},
    {"statistics",  6u, 2u, CALCULATOR_UI_APP_STATISTICS, CALCULATOR_UI_SCREEN_STATISTICS_TYPE},
    {"table",       5u, 0u, CALCULATOR_UI_APP_TABLE,      CALCULATOR_UI_SCREEN_ADVANCED},
    {"equation",    5u, 1u, CALCULATOR_UI_APP_EQUATION,   CALCULATOR_UI_SCREEN_EQUATION_TYPE},
    {"inequality",  5u, 2u, CALCULATOR_UI_APP_INEQUALITY, CALCULATOR_UI_SCREEN_EQUATION_SIZE},
    {"ratio",       8u, 0u, CALCULATOR_UI_APP_RATIO,      CALCULATOR_UI_SCREEN_RATIO_TYPE},
    {"ratio A",     3u, 0u, CALCULATOR_UI_APP_RATIO,      CALCULATOR_UI_SCREEN_RATIO_TYPE}
};

int main(void)
{
    calculator_ui_t ui;
    calculator_controller_t controller;
    size_t index;

    for (index = 0u; index < sizeof(entries) / sizeof(entries[0]); ++index) {
        const app_entry_t *entry = &entries[index];

        calculator_ui_init(&ui);
        calculator_controller_init(&controller, &ui);
        press(&ui, &controller, KEY_HOME_ROW, KEY_HOME_COL);
        expect_screen(entry->name, "HOME", &ui, CALCULATOR_UI_SCREEN_MENU);
        press(&ui, &controller, entry->row, entry->column);
        expect_screen(entry->name, "entry", &ui, entry->first_page);
        expect_int(entry->name, "entry app", (int)ui.app, (int)entry->app);

        /* The first page is the application's root: AC returns to HOME. */
        press_ac_until_screen_changes(&ui, &controller, entry->first_page);
        if (entry->app == CALCULATOR_UI_APP_MATRIX || entry->app == CALCULATOR_UI_APP_VECTOR)
            press_ac_until_screen_changes(&ui, &controller, CALCULATOR_UI_SCREEN_CALCULATE);
        expect_screen(entry->name, "back from first page", &ui,
                      CALCULATOR_UI_SCREEN_MENU);
        expect_true(entry->name, "selected tile visible",
                    ui.menu_index >= ui.menu_page * 4u &&
                    ui.menu_index < ui.menu_page * 4u + 8u);

        /* AC left us on HOME; entering again returns to the same page, and
           MENU opens the menu from there without losing that page. */
        press(&ui, &controller, entry->row, entry->column);
        expect_screen(entry->name, "re-enter", &ui, entry->first_page);
        press(&ui, &controller, KEY_HOME_ROW, KEY_HOME_COL);
        expect_screen(entry->name, "menu from app", &ui,
                      CALCULATOR_UI_SCREEN_MENU);
        press_ac_until_screen_changes(&ui, &controller, CALCULATOR_UI_SCREEN_MENU);
        expect_screen(entry->name, "menu return", &ui, entry->first_page);
    }

    /* Focus: each list/type page moves its own selection, never the screen. */
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    press(&ui, &controller, KEY_HOME_ROW, KEY_HOME_COL);

    press(&ui, &controller, 6u, 2u);            /* statistics */
    expect_int("statistics", "single-variable focus", (int)ui.statistics_type_focus, 0);
    press(&ui, &controller, KEY_DOWN_ROW, KEY_DOWN_COL);
    expect_int("statistics", "down picks linear regression",
               (int)ui.statistics_type_focus, 1);
    press(&ui, &controller, KEY_UP_ROW, KEY_UP_COL);
    expect_int("statistics", "up picks one variable",
               (int)ui.statistics_type_focus, 0);
    expect_screen("statistics", "focus keeps page", &ui,
                  CALCULATOR_UI_SCREEN_STATISTICS_TYPE);
    /* EXE commits the type and opens the editor. */
    press(&ui, &controller, KEY_EXE_ROW, KEY_EXE_COL);
    expect_screen("statistics", "EXE opens editor", &ui,
                  CALCULATOR_UI_SCREEN_STATISTICS_EDITOR);
    press(&ui, &controller, KEY_AC_ROW, KEY_AC_COL);
    expect_screen("statistics", "AC opens statistics calculation", &ui,
                  CALCULATOR_UI_SCREEN_CALCULATE);
    press(&ui, &controller, 1u, 0u); /* OPTN */
    press(&ui, &controller, 7u, 2u); /* 3: Data */
    expect_screen("statistics", "OPTN 3 opens data", &ui,
                  CALCULATOR_UI_SCREEN_STATISTICS_EDITOR);

    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    press(&ui, &controller, KEY_HOME_ROW, KEY_HOME_COL);
    press(&ui, &controller, 5u, 1u);            /* equation */
    expect_int("equation", "type start", (int)ui.advanced_operation, 0);
    press(&ui, &controller, KEY_DOWN_ROW, KEY_DOWN_COL);
    expect_int("equation", "down", (int)ui.advanced_operation, 1);
    press(&ui, &controller, KEY_UP_ROW, KEY_UP_COL);
    expect_int("equation", "up", (int)ui.advanced_operation, 0);
    expect_screen("equation", "focus keeps page", &ui,
                  CALCULATOR_UI_SCREEN_EQUATION_TYPE);
    press(&ui, &controller, KEY_EXE_ROW, KEY_EXE_COL);
    expect_screen("equation", "EXE opens size", &ui,
                  CALCULATOR_UI_SCREEN_EQUATION_SIZE);
    press(&ui, &controller, KEY_AC_ROW, KEY_AC_COL);
    expect_screen("equation", "size back", &ui,
                  CALCULATOR_UI_SCREEN_EQUATION_TYPE);

    /* Matrix enters the definition list and OPTN 1 opens it again. */
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    press(&ui, &controller, KEY_HOME_ROW, KEY_HOME_COL);
    press(&ui, &controller, 6u, 0u);            /* matrix */
    expect_screen("matrix", "first page", &ui, CALCULATOR_UI_SCREEN_MATRIX_TARGET);
    press(&ui, &controller, KEY_AC_ROW, KEY_AC_COL);
    press(&ui, &controller, 1u, 0u);            /* OPTN: matrix menu */
    expect_int("matrix", "options open", (int)ui.matrix_options, 1);
    press(&ui, &controller, 7u, 0u);            /* 1: define */
    expect_screen("matrix", "list page", &ui, CALCULATOR_UI_SCREEN_MATRIX_TARGET);
    press(&ui, &controller, KEY_AC_ROW, KEY_AC_COL);
    expect_screen("matrix", "list back", &ui, CALCULATOR_UI_SCREEN_CALCULATE);
    press(&ui, &controller, 1u, 0u);
    press(&ui, &controller, 7u, 0u);
    expect_int("matrix", "target start", (int)ui.matrix_target, 0);
    press(&ui, &controller, KEY_RIGHT_ROW, KEY_RIGHT_COL);
    expect_int("matrix", "right", (int)ui.matrix_target, 1);
    press(&ui, &controller, KEY_DOWN_ROW, KEY_DOWN_COL);
    expect_int("matrix", "down", (int)ui.matrix_target, 3);
    press(&ui, &controller, KEY_UP_ROW, KEY_UP_COL);
    expect_int("matrix", "up", (int)ui.matrix_target, 1);
    press(&ui, &controller, KEY_LEFT_ROW, KEY_LEFT_COL);
    expect_int("matrix", "left", (int)ui.matrix_target, 0);
    expect_screen("matrix", "focus keeps page", &ui,
                  CALCULATOR_UI_SCREEN_MATRIX_TARGET);

    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    press(&ui, &controller, KEY_HOME_ROW, KEY_HOME_COL);
    press(&ui, &controller, 6u, 1u);            /* vector */
    expect_screen("vector", "first page", &ui, CALCULATOR_UI_SCREEN_VECTOR_TARGET);
    press(&ui, &controller, KEY_AC_ROW, KEY_AC_COL);
    press(&ui, &controller, 1u, 0u);            /* OPTN */
    press(&ui, &controller, 7u, 0u);            /* 1: define */
    expect_screen("vector", "list page", &ui, CALCULATOR_UI_SCREEN_VECTOR_TARGET);
    expect_int("vector", "target start", (int)ui.matrix_target, 0);
    press(&ui, &controller, KEY_RIGHT_ROW, KEY_RIGHT_COL);
    expect_int("vector", "right", (int)ui.matrix_target, 1);
    press(&ui, &controller, KEY_DOWN_ROW, KEY_DOWN_COL);
    expect_int("vector", "down", (int)ui.matrix_target, 3);
    expect_screen("vector", "focus keeps page", &ui,
                  CALCULATOR_UI_SCREEN_VECTOR_TARGET);

    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    press(&ui, &controller, KEY_HOME_ROW, KEY_HOME_COL);
    press(&ui, &controller, 8u, 0u);            /* ratio */
    expect_int("ratio", "form A:B=X:D", (int)ui.advanced_operation, 0);
    press(&ui, &controller, KEY_DOWN_ROW, KEY_DOWN_COL);
    expect_int("ratio", "down form A:B=C:X", (int)ui.advanced_operation, 1);
    expect_screen("ratio", "focus keeps page", &ui,
                  CALCULATOR_UI_SCREEN_RATIO_TYPE);

    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    press(&ui, &controller, KEY_HOME_ROW, KEY_HOME_COL);
    press(&ui, &controller, 5u, 0u);            /* table */
    expect_int("table", "first field", (int)ui.advanced_field, 0);
    press(&ui, &controller, 1u, 5u);            /* X */
    press(&ui, &controller, KEY_EXE_ROW, KEY_EXE_COL);
    expect_int("table", "EXE opens g(x)", (int)ui.advanced_field, 1);
    expect_screen("table", "focus keeps page", &ui,
                  CALCULATOR_UI_SCREEN_ADVANCED);
    press(&ui, &controller, KEY_EXE_ROW, KEY_EXE_COL);
    expect_int("table", "EXE opens range", (int)ui.advanced_field, 2);
    press(&ui, &controller, KEY_AC_ROW, KEY_AC_COL);
    expect_int("table", "range back to f(x)", (int)ui.advanced_field, 0);
    press(&ui, &controller, KEY_AC_ROW, KEY_AC_COL);
    press(&ui, &controller, KEY_AC_ROW, KEY_AC_COL);
    expect_screen("table", "root back", &ui, CALCULATOR_UI_SCREEN_MENU);

    /* Range focus remains in the three numeric fields. */
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    press(&ui, &controller, KEY_HOME_ROW, KEY_HOME_COL);
    press(&ui, &controller, 5u, 0u);            /* table */
    expect_int("table", "five fields", (int)ui.advanced_field_count, 5);
    press(&ui, &controller, 1u, 5u);            /* X */
    press(&ui, &controller, KEY_EXE_ROW, KEY_EXE_COL);
    press(&ui, &controller, KEY_EXE_ROW, KEY_EXE_COL);
    {
        int step;
        for (step = 0; step < 8; ++step) {
            press(&ui, &controller, KEY_DOWN_ROW, KEY_DOWN_COL);
            expect_true("table", "focus inside window",
                        ui.advanced_field >= 2u && ui.advanced_field <= 4u);
        }
        expect_int("table", "last field", (int)ui.advanced_field, 4);
        for (step = 0; step < 8; ++step) {
            press(&ui, &controller, KEY_UP_ROW, KEY_UP_COL);
            expect_true("table", "focus inside window up",
                        ui.advanced_field >= 2u && ui.advanced_field <= 4u);
        }
        expect_int("table", "back to range start", (int)ui.advanced_field, 2);
    }

    /* Catalog pages: opening a category that has no rows for the current app
       must be a no-op (it used to show "1/0" over a blank body), and every
       opened page must have the focused row inside its visible count. */
    {
        uint8_t kind;
        for (kind = 0u; kind < 24u; ++kind) {
            calculator_ui_screen_t before;
            calculator_ui_init(&ui);
            calculator_controller_init(&controller, &ui);
            before = ui.screen;
            calculator_ui_open_catalog(&ui, kind);
            /* Flush the action the catalog entry queued (kind 5 opens the
               options page) before the back key, exactly like the key loop the
               firmware runs. */
            (void)calculator_controller_process(&controller);
            if (ui.screen == CALCULATOR_UI_SCREEN_CATALOG) {
                uint8_t visible = calculator_ui_catalog_visible_count(&ui);
                expect_true("catalog", "page has rows", visible > 0u);
                expect_true("catalog", "focus inside page",
                            ui.catalog_index < visible);
                press(&ui, &controller, KEY_DOWN_ROW, KEY_DOWN_COL);
                press(&ui, &controller, KEY_DOWN_ROW, KEY_DOWN_COL);
                press(&ui, &controller, KEY_DOWN_ROW, KEY_DOWN_COL);
                press(&ui, &controller, KEY_DOWN_ROW, KEY_DOWN_COL);
                expect_true("catalog", "focus held after scroll",
                            ui.catalog_index <
                                calculator_ui_catalog_visible_count(&ui));
                /* Return path: the catalog remembers the page it came from.
                   The key itself is driven through the app-level walk above;
                   here the stored return screen is the contract. */
                expect_true("catalog", "remembers caller",
                            ui.catalog_return_screen == before);
            } else {
                expect_screen("catalog", "empty kind is a no-op", &ui, before);
            }
        }
    }

    /* ALPHA letter layer (option C).  `01` latches the layer, the next key with
       a key-cap letter inserts that letter and drops the layer, AC cancels it,
       and a key without a letter keeps its normal meaning. */
    {
        calculator_ui_init(&ui);
        calculator_controller_init(&controller, &ui);
        press(&ui, &controller, KEY_ALPHA_ROW, KEY_ALPHA_COL);
        expect_int("alpha", "layer latched", (int)ui.alpha, 1);
        expect_screen("alpha", "layer keeps page", &ui,
                      CALCULATOR_UI_SCREEN_CALCULATE);
        press(&ui, &controller, 3u, 0u);            /* A */
        expect_int("alpha", "letter inserted", strcmp(ui.expression, "A"), 0);
        expect_int("alpha", "layer dropped", (int)ui.alpha, 0);

        press(&ui, &controller, KEY_ALPHA_ROW, KEY_ALPHA_COL);
        press(&ui, &controller, KEY_AC_ROW, KEY_AC_COL);
        expect_int("alpha", "AC cancels the layer", (int)ui.alpha, 0);
        expect_int("alpha", "AC cleared the line", (int)ui.expression[0], 0);

        press(&ui, &controller, KEY_ALPHA_ROW, KEY_ALPHA_COL);
        press(&ui, &controller, 4u, 4u);            /* S<=>D: letter y */
        expect_int("alpha", "variable letter", strcmp(ui.expression, "y"), 0);

        press(&ui, &controller, KEY_ALPHA_ROW, KEY_ALPHA_COL);
        press(&ui, &controller, 7u, 0u);            /* 1: no letter legend */
        expect_int("alpha", "digit keeps its meaning",
                   strcmp(ui.expression, "y1"), 0);
        expect_int("alpha", "digit closed the layer", (int)ui.alpha, 0);
    }

    if (failures != 0) {
        fprintf(stderr, "ui navigation: %d failure(s)\n", failures);
        return 1;
    }
    printf("ui navigation: ten applications, focus and back OK\n");
    return 0;
}

#ifndef CALCULATOR_UI_H
#define CALCULATOR_UI_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CALCULATOR_UI_EXPRESSION_CAPACITY 192u
#define CALCULATOR_UI_RESULT_CAPACITY     192u
#define CALCULATOR_UI_BUILTIN_APP_COUNT   10u
#define CALCULATOR_UI_EXTENSION_NAME_CAPACITY 32u
#define CALCULATOR_UI_SETUP_COUNT           15u
/* Visible rows of a banded list.  The renderer draws at most this many bands and
   the scroll windows below use the same count, so the selected field can never
   be scrolled out of view.  A band is 14 px (12 px ink + 1 px padding each
   side) plus 2 blank rows, i.e. a 16 px pitch. */
#define CALCULATOR_UI_ADVANCED_ROWS         3u
#define CALCULATOR_UI_RESULT_ROWS           3u
#define CALCULATOR_UI_TABLE_VISIBLE_ROWS    4u
#define CALCULATOR_UI_SETUP_CONTRAST_INDEX  6u
#define CALCULATOR_UI_SETUP_STORAGE_INDEX   8u
#define CALCULATOR_UI_SETUP_FREQUENCY_INDEX 9u
#define CALCULATOR_UI_SETUP_DECIMAL_POINT_INDEX 10u
#define CALCULATOR_UI_SETUP_RESET_INDEX     11u
#define CALCULATOR_UI_SETUP_MULTILINE_FONT_INDEX 12u
#define CALCULATOR_UI_SETUP_LANGUAGE_INDEX  13u
#define CALCULATOR_UI_SETUP_COMPLEX_RESULT_INDEX 14u
#define CALCULATOR_UI_SETUP_FORMULA_FONT_INDEX   15u
/* Pseudo setting: the device-tools submenu lives in the system list but opens a
   page instead of a value editor, so it has no settings-detail row. */
#define CALCULATOR_UI_SETUP_TOOLS_INDEX          16u
#define CALCULATOR_UI_SETUP_GROUP_LEGACY    0u
#define CALCULATOR_UI_SETUP_GROUP_CALC      1u
#define CALCULATOR_UI_SETUP_GROUP_SYSTEM   2u
#define CALCULATOR_UI_SETUP_GROUP_RESET    3u
#define CALCULATOR_UI_D991_TOOL_INDEX_MASK 0x03u
#define CALCULATOR_UI_LANGUAGE_ENGLISH_BIT 0x04u
#define CALCULATOR_UI_COMPLEX_POLAR_BIT    0x08u
#define CALCULATOR_UI_VERIFY_CALCULATE_BIT 0x10u
#define CALCULATOR_UI_VERIFY_COMPLEX_BIT   0x20u
#define CALCULATOR_UI_VERIFY_TABLE_BIT     0x40u
#define CALCULATOR_UI_VERIFY_EQUATION_BIT  0x80u
#define CALCULATOR_UI_MATRIX_MAX_SIZE     4u
#define CALCULATOR_UI_MATRIX_ANSWER_TARGET 4u
#define CALCULATOR_UI_MATRIX_CELL_CAPACITY 16u
#define CALCULATOR_UI_MATRIX_CELL_COUNT   \
    (CALCULATOR_UI_MATRIX_MAX_SIZE * CALCULATOR_UI_MATRIX_MAX_SIZE)
#define CALCULATOR_UI_HISTORY_CAPACITY     8u
#define CALCULATOR_UI_HISTORY_RESULT_CAPACITY 72u
#define CALCULATOR_UI_CW_STAT_SINGLE_ROWS 160u
#define CALCULATOR_UI_CW_STAT_TWO_COLUMN_ROWS 80u
#define CALCULATOR_UI_CW_STAT_THREE_COLUMN_ROWS 53u
#define CALCULATOR_UI_CW_TABLE_SINGLE_FUNCTION_ROWS 45u
#define CALCULATOR_UI_CW_TABLE_TWO_FUNCTION_ROWS    30u
#define CALCULATOR_UI_ADVANCED_FIELD_CAPACITY 48u
#define CALCULATOR_UI_ADVANCED_FIELD_COUNT     5u
#define CALCULATOR_UI_EQUATION_ROOT_CAPACITY    4u
#define CALCULATOR_UI_EQ_VERIFY_NONE            0u
#define CALCULATOR_UI_EQ_VERIFY_SYSTEM_MENU     1u
#define CALCULATOR_UI_EQ_VERIFY_SYSTEM_INPUT    2u
#define CALCULATOR_UI_EQ_VERIFY_POLY_MENU       3u
#define CALCULATOR_UI_EQ_VERIFY_POLY_ROOT_COUNT 4u
#define CALCULATOR_UI_EQ_VERIFY_POLY_ROOTS      5u
#define CALCULATOR_UI_EQ_VERIFY_POLY_EXTREMA    6u
#define CALCULATOR_UI_EQ_VERIFY_FEEDBACK        7u
#define CALCULATOR_UI_EQ_VERIFY_ANSWER          8u

typedef enum {
    CALCULATOR_UI_SCREEN_CALCULATE = 0,
    CALCULATOR_UI_SCREEN_MENU,
    CALCULATOR_UI_SCREEN_SETUP,
    CALCULATOR_UI_SCREEN_SETUP_DETAIL,
    CALCULATOR_UI_SCREEN_STORAGE,
    CALCULATOR_UI_SCREEN_MATRIX_TARGET,
    CALCULATOR_UI_SCREEN_MATRIX_DIMENSIONS,
    CALCULATOR_UI_SCREEN_MATRIX_EDITOR,
    CALCULATOR_UI_SCREEN_MATRIX_VIEWER,
    CALCULATOR_UI_SCREEN_TUTORIAL,
    CALCULATOR_UI_SCREEN_ADVANCED
    ,CALCULATOR_UI_SCREEN_CATALOG
    ,CALCULATOR_UI_SCREEN_CALC_VALUES
    ,CALCULATOR_UI_SCREEN_ADVANCED_RESULT
    ,CALCULATOR_UI_SCREEN_STATISTICS_EDITOR
    ,CALCULATOR_UI_SCREEN_VECTOR_TARGET
    ,CALCULATOR_UI_SCREEN_VECTOR_DIMENSIONS
    ,CALCULATOR_UI_SCREEN_VECTOR_EDITOR
    ,CALCULATOR_UI_SCREEN_VECTOR_VIEWER
    ,CALCULATOR_UI_SCREEN_VECTOR_TARGET_OPTIONS
    ,CALCULATOR_UI_SCREEN_MATRIX_TARGET_OPTIONS
    ,CALCULATOR_UI_SCREEN_RESET
    ,CALCULATOR_UI_SCREEN_SETUP_ROOT
    ,CALCULATOR_UI_SCREEN_D991_TOOLS
    ,CALCULATOR_UI_SCREEN_STATISTICS_TYPE
    ,CALCULATOR_UI_SCREEN_EQUATION_TYPE
    ,CALCULATOR_UI_SCREEN_EQUATION_SOLVE_TARGET
    ,CALCULATOR_UI_SCREEN_EQUATION_SIZE
    ,CALCULATOR_UI_SCREEN_EQUATION_COEFFICIENTS
    ,CALCULATOR_UI_SCREEN_INEQUALITY_RELATION
    ,CALCULATOR_UI_SCREEN_RATIO_TYPE
} calculator_ui_screen_t;

typedef enum {
    /* Built-in application IDs also index the HOME tiles (1–9, A). */
    CALCULATOR_UI_APP_CALCULATE = 0,
    CALCULATOR_UI_APP_COMPLEX,
    CALCULATOR_UI_APP_BASE_N,
    CALCULATOR_UI_APP_MATRIX,
    CALCULATOR_UI_APP_VECTOR,
    CALCULATOR_UI_APP_STATISTICS,
    CALCULATOR_UI_APP_TABLE,
    CALCULATOR_UI_APP_EQUATION,
    CALCULATOR_UI_APP_INEQUALITY,
    CALCULATOR_UI_APP_RATIO,
    /* Kept as source-compatible aliases for older controller paths. */
    CALCULATOR_UI_APP_DISTRIBUTION = CALCULATOR_UI_APP_TABLE,
    CALCULATOR_UI_APP_SPREADSHEET = CALCULATOR_UI_APP_TABLE
} calculator_ui_app_t;

/* UI-level control semantics are separate from the matrix coordinates so
   editor pages can share key meaning without reinterpreting hardware rows.
   The table that produces these lives in the Rust crate `d991-ui-nav`;
   `CALCULATOR_UI_SEMANTIC_BACK` is no longer produced by any key (option C
   moved cancel/back onto `54 AC`) and stays only for source compatibility. */
typedef enum {
    CALCULATOR_UI_SEMANTIC_OTHER = 0,
    CALCULATOR_UI_SEMANTIC_SHIFT,
    CALCULATOR_UI_SEMANTIC_ALPHA,
    CALCULATOR_UI_SEMANTIC_HOME,
    CALCULATOR_UI_SEMANTIC_SETTINGS,
    CALCULATOR_UI_SEMANTIC_CATALOG,
    CALCULATOR_UI_SEMANTIC_TOOLS,
    /* Unused: no key maps here any more. */
    CALCULATOR_UI_SEMANTIC_BACK,
    CALCULATOR_UI_SEMANTIC_VARIABLE,
    CALCULATOR_UI_SEMANTIC_FUNCTION,
    CALCULATOR_UI_SEMANTIC_FORMAT,
    CALCULATOR_UI_SEMANTIC_EXE,
    CALCULATOR_UI_SEMANTIC_APPROXIMATE,
    CALCULATOR_UI_SEMANTIC_D991_EXTENSIONS
} calculator_ui_semantic_key_t;

typedef enum {
    CALCULATOR_UI_MESSAGE_NONE = 0,
    CALCULATOR_UI_MESSAGE_ARGUMENT,
    CALCULATOR_UI_MESSAGE_SYNTAX,
    CALCULATOR_UI_MESSAGE_DOMAIN,
    CALCULATOR_UI_MESSAGE_DIVIDE_BY_ZERO,
    CALCULATOR_UI_MESSAGE_OVERFLOW,
    CALCULATOR_UI_MESSAGE_SINGULAR,
    CALCULATOR_UI_MESSAGE_NO_SOLUTION,
    CALCULATOR_UI_MESSAGE_NOT_CONVERGED,
    CALCULATOR_UI_MESSAGE_CAPACITY,
    CALCULATOR_UI_MESSAGE_DIMENSION,
    CALCULATOR_UI_MESSAGE_CANCELLED,
    CALCULATOR_UI_MESSAGE_NO_STORABLE_VALUE,
    CALCULATOR_UI_MESSAGE_NO_STAT_DATA,
    CALCULATOR_UI_MESSAGE_INVALID_STAT_RESULT,
    CALCULATOR_UI_MESSAGE_RESULT_OVERFLOW,
    CALCULATOR_UI_MESSAGE_INVALID_REGRESSION_TYPE,
    CALCULATOR_UI_MESSAGE_EXPRESSION_TOO_LONG,
    CALCULATOR_UI_MESSAGE_FORMULA_TOO_LONG,
    CALCULATOR_UI_MESSAGE_INTEGRAL_RANGE_INVALID,
    CALCULATOR_UI_MESSAGE_INTEGRAL_TOLERANCE_INVALID,
    CALCULATOR_UI_MESSAGE_DERIVATIVE_POSITION_INVALID,
    CALCULATOR_UI_MESSAGE_DERIVATIVE_TOLERANCE_INVALID,
    CALCULATOR_UI_MESSAGE_MANUAL_SIMPLIFY_ONLY,
    CALCULATOR_UI_MESSAGE_NO_SUCH_VARIABLE,
    CALCULATOR_UI_MESSAGE_INPUT_FULL,
    CALCULATOR_UI_MESSAGE_MATRIX_INDEX_INVALID,
    CALCULATOR_UI_MESSAGE_MATRIX_SIZE_INVALID,
    CALCULATOR_UI_MESSAGE_MATRIX_ELEMENT_INVALID,
    CALCULATOR_UI_MESSAGE_COPY_SOURCE_INVALID,
    CALCULATOR_UI_MESSAGE_COPY_SOURCE_UNDEFINED,
    CALCULATOR_UI_MESSAGE_MATRIX_ELEMENT_OVERFLOW,
    CALCULATOR_UI_MESSAGE_VECTOR_INDEX_INVALID,
    CALCULATOR_UI_MESSAGE_VECTOR_ELEMENT_OVERFLOW,
    CALCULATOR_UI_MESSAGE_VECTOR_DIMENSION_INVALID,
    CALCULATOR_UI_MESSAGE_VECTOR_ELEMENT_INVALID,
    CALCULATOR_UI_MESSAGE_ROW_LIMIT_EXCEEDED,
    CALCULATOR_UI_MESSAGE_CELL_VALUE_INVALID,
    CALCULATOR_UI_MESSAGE_FREQUENCY_INVALID,
    CALCULATOR_UI_MESSAGE_STATISTICS_COLUMN_INVALID,
    CALCULATOR_UI_MESSAGE_SOLVE_VERIFY_UNAVAILABLE,
    CALCULATOR_UI_MESSAGE_INEQUALITY_SETUP_INVALID,
    CALCULATOR_UI_MESSAGE_RATIO_FORM_INVALID,
    CALCULATOR_UI_MESSAGE_NO_SOLVABLE_VARIABLE,
    CALCULATOR_UI_MESSAGE_STATISTICS_DATA_FULL,
    CALCULATOR_UI_MESSAGE_NO_STATISTICS_ROW,
    CALCULATOR_UI_MESSAGE_INPUT_VALUE_INVALID,
    CALCULATOR_UI_MESSAGE_X_VALUE_INVALID,
    CALCULATOR_UI_MESSAGE_STEP_SIZE_UNAVAILABLE,
    CALCULATOR_UI_MESSAGE_TABLE_ROWS_FULL,
    CALCULATOR_UI_MESSAGE_NO_TABLE_ROW,
    CALCULATOR_UI_MESSAGE_VERIFICATION_UNAVAILABLE,
    CALCULATOR_UI_MESSAGE_COEFFICIENT_TOO_LONG,
    CALCULATOR_UI_MESSAGE_EXPRESSION_EMPTY,
    CALCULATOR_UI_MESSAGE_INCOMPLETE_FORMULA,
    CALCULATOR_UI_MESSAGE_CALCULUS_COMBINATION_UNAVAILABLE,
    CALCULATOR_UI_MESSAGE_UNSUPPORTED_OPERATION
} calculator_ui_message_id_t;

typedef enum {
    CALCULATOR_UI_ACTION_NONE = 0,
    CALCULATOR_UI_ACTION_EVALUATE,
    CALCULATOR_UI_ACTION_OPEN_OPTIONS,
    CALCULATOR_UI_ACTION_OPEN_CALC,
    CALCULATOR_UI_ACTION_SOLVE,
    CALCULATOR_UI_ACTION_RESET,
    CALCULATOR_UI_ACTION_POWER_OFF,
    CALCULATOR_UI_ACTION_APP_CHANGED,
    CALCULATOR_UI_ACTION_SETUP_CHANGED,
    CALCULATOR_UI_ACTION_FREQUENCY_CHANGED,
    CALCULATOR_UI_ACTION_BASE_CHANGED,
    CALCULATOR_UI_ACTION_STORAGE_REFRESH,
    CALCULATOR_UI_ACTION_STORAGE_CLEAR_CALCULATOR,
    CALCULATOR_UI_ACTION_STORAGE_CLEAR_ALL,
    CALCULATOR_UI_ACTION_MATRIX_DIMENSIONS_COMMIT,
    CALCULATOR_UI_ACTION_MATRIX_CELL_COMMIT,
    CALCULATOR_UI_ACTION_MATRIX_TARGET_SELECTED,
    CALCULATOR_UI_ACTION_ADVANCED_EVALUATE
    ,CALCULATOR_UI_ACTION_MEMORY_STORE
    ,CALCULATOR_UI_ACTION_MEMORY_RECALL
    ,CALCULATOR_UI_ACTION_ENGINEERING
    ,CALCULATOR_UI_ACTION_FORMAT_RESULT
    ,CALCULATOR_UI_ACTION_FORMAT_TOGGLE
    ,CALCULATOR_UI_ACTION_CALC_VALUE
    ,CALCULATOR_UI_ACTION_TABLE_PAGE
    ,CALCULATOR_UI_ACTION_FUNCTION_DEFINE
    ,CALCULATOR_UI_ACTION_MEMORY_CLEAR
    ,CALCULATOR_UI_ACTION_MEMORY_EDIT
    ,CALCULATOR_UI_ACTION_STATISTICS_CELL_COMMIT
    ,CALCULATOR_UI_ACTION_STATISTICS_SUMMARY
    ,CALCULATOR_UI_ACTION_STATISTICS_RESET_DATA
    ,CALCULATOR_UI_ACTION_STATISTICS_REGRESSION
    ,CALCULATOR_UI_ACTION_STATISTICS_INSERT_ROW
    ,CALCULATOR_UI_ACTION_STATISTICS_DELETE_ROW
    ,CALCULATOR_UI_ACTION_STATISTICS_SORT
    ,CALCULATOR_UI_ACTION_STATISTICS_SUMMARY_PAGE
    ,CALCULATOR_UI_ACTION_TABLE_TYPE_CHANGED
    ,CALCULATOR_UI_ACTION_TABLE_CELL_COMMIT
    ,CALCULATOR_UI_ACTION_TABLE_INSERT_ROW
    ,CALCULATOR_UI_ACTION_TABLE_DELETE_ROW
    ,CALCULATOR_UI_ACTION_TABLE_DELETE_ALL
    ,CALCULATOR_UI_ACTION_TABLE_STEP_PREVIOUS
    ,CALCULATOR_UI_ACTION_TABLE_STEP_NEXT
    ,CALCULATOR_UI_ACTION_VECTOR_TARGET_SELECTED
    ,CALCULATOR_UI_ACTION_VECTOR_DIMENSIONS_COMMIT
    ,CALCULATOR_UI_ACTION_VECTOR_CELL_COMMIT
    ,CALCULATOR_UI_ACTION_VECTOR_DELETE
    ,CALCULATOR_UI_ACTION_VECTOR_COPY_TO_TARGET
    ,CALCULATOR_UI_ACTION_MATRIX_DELETE
    ,CALCULATOR_UI_ACTION_MATRIX_COPY_TO_TARGET
    ,CALCULATOR_UI_ACTION_EQUATION_ROOT_SELECTED
    ,CALCULATOR_UI_ACTION_RESET_SETTINGS_DATA
    ,CALCULATOR_UI_ACTION_RESET_VARIABLE_MEMORY
    ,CALCULATOR_UI_ACTION_RESET_ALL
    ,CALCULATOR_UI_ACTION_TABLE_VERIFY_CHANGED
    ,CALCULATOR_UI_ACTION_TABLE_VERIFY_CLEAR_FG
    ,CALCULATOR_UI_ACTION_EQUATION_VERIFY_ACCEPT
    ,CALCULATOR_UI_ACTION_TABLE_EDIT_FUNCTIONS
    ,CALCULATOR_UI_ACTION_STATISTICS_TYPE_SELECTED
    ,CALCULATOR_UI_ACTION_EQUATION_TYPE_SELECTED
    ,CALCULATOR_UI_ACTION_EQUATION_SOLVE_REGISTER
    ,CALCULATOR_UI_ACTION_EQUATION_SOLVE_TARGET_SELECTED
    ,CALCULATOR_UI_ACTION_EQUATION_SOLVE_EXECUTE
    ,CALCULATOR_UI_ACTION_EQUATION_SIZE_SELECTED
    ,CALCULATOR_UI_ACTION_INEQUALITY_RELATION_SELECTED
    ,CALCULATOR_UI_ACTION_RATIO_TYPE_SELECTED
    ,CALCULATOR_UI_ACTION_NUMERIC_JOB_CANCEL
    ,CALCULATOR_UI_ACTION_BENCHMARK
    ,CALCULATOR_UI_ACTION_SOLVE_MOVE_VARIABLE
} calculator_ui_action_t;

typedef enum {
    CALCULATOR_UI_ANGLE_DEG = 0,
    CALCULATOR_UI_ANGLE_RAD,
    CALCULATOR_UI_ANGLE_GRA
} calculator_ui_angle_t;

enum {
    CALCULATOR_UI_ARRAY_MANAGE,
    CALCULATOR_UI_ARRAY_DEFINE,
    CALCULATOR_UI_ARRAY_EDIT
};
#define CALCULATOR_UI_ARRAY_OPTIONS_CNX 8u
#define CALCULATOR_UI_STATISTICS_OPTIONS_CNX 5u

typedef enum {
    CALCULATOR_UI_OUTPUT_MATH = 0,
    CALCULATOR_UI_OUTPUT_LINEAR,
    CALCULATOR_UI_OUTPUT_MATH_DECIMAL,
    CALCULATOR_UI_OUTPUT_LINEAR_DECIMAL
} calculator_ui_output_t;

typedef bool (*calculator_ui_extension_name_fn)(void *context, uint32_t index,
                                                 char *name, size_t capacity);
typedef bool (*calculator_ui_extension_icon_fn)(void *context, uint32_t index,
                                                 uint8_t *pixels, size_t capacity,
                                                 uint8_t *width, uint8_t *height,
                                                 uint8_t *stride);
typedef bool (*calculator_ui_video_name_fn)(void *context, uint32_t index,
                                            char *name, size_t capacity);
typedef bool (*calculator_ui_variable_value_fn)(void *context, uint8_t index,
                                                 char *value, size_t capacity);

typedef struct {
    calculator_ui_screen_t screen;
    /* The screen MENU goes back to when MENU is pressed inside the menu. */
    calculator_ui_screen_t menu_return_screen;
    uint32_t app;
    calculator_ui_action_t pending_action;
    calculator_ui_angle_t angle;
    calculator_ui_output_t output;
    char expression[CALCULATOR_UI_EXPRESSION_CAPACITY];
    char replay_expression[CALCULATOR_UI_EXPRESSION_CAPACITY];
    char history[CALCULATOR_UI_HISTORY_CAPACITY]
                [CALCULATOR_UI_EXPRESSION_CAPACITY];
    char history_draft[CALCULATOR_UI_EXPRESSION_CAPACITY];
    char result[CALCULATOR_UI_RESULT_CAPACITY];
    char message[CALCULATOR_UI_RESULT_CAPACITY];
    uint16_t cursor;
    uint16_t error_cursor;
    uint32_t menu_index;
    uint32_t app_count;
    void *extension_name_context;
    calculator_ui_extension_name_fn extension_name;
    void *extension_icon_context;
    calculator_ui_extension_icon_fn extension_icon;
    char extension_name_buffer[CALCULATOR_UI_EXTENSION_NAME_CAPACITY];
    uint8_t setup_index;
    uint8_t setup_scroll;
    uint8_t setup_group;
    uint8_t setup_root_index;
    calculator_ui_screen_t setup_return_screen;
    /* Launcher window row (4 entries per row); only moves when the cursor
       leaves the currently displayed two-row window. */
    uint8_t menu_page;
    uint8_t number_format;
    uint8_t fraction_format;
    bool fraction_simplification_manual;
    bool small_multiline_font;
    bool large_formula_font;
    /* frequency_mhz is kept as the legacy alias for idle_frequency_mhz. */
    uint8_t frequency_mhz;
    uint8_t idle_frequency_mhz;
    uint8_t compute_frequency_mhz;
    uint8_t frequency_field;
    uint8_t contrast;
    char frequency_input[4];
    bool frequency_editing;
    uint8_t base;
    bool shift;
    /* ALPHA letter layer latch; the physical ALPHA key toggles it and the
       panel's A indicator follows it (fx-991 semantics). */
    bool alpha;
    bool result_valid;
    bool replay_valid;
    bool error;
    bool error_cursor_valid;
    uint8_t history_count;
    uint8_t history_position;
    bool history_draft_valid;
    bool history_draft_is_latest;
    bool history_result_valid[CALCULATOR_UI_HISTORY_CAPACITY];
    bool base_options;
    uint8_t base_options_page;
    bool matrix_options;
    uint8_t matrix_options_page;
    uint8_t matrix_options_stage;
    uint8_t tutorial_level;
    uint8_t tutorial_category;
    uint8_t tutorial_topic;
    uint8_t tutorial_page;
    uint8_t matrix_target;
    uint8_t matrix_view_target;
    union {
        uint8_t matrix_target_dimensions[4];
        uint8_t vector_dimensions[4];
    };
    uint8_t matrix_target_option;
    bool matrix_new_mode;
    bool matrix_copy_mode;
    uint8_t matrix_copy_source;
    bool matrix_store_pending;
    uint8_t matrix_store_return_screen;
    uint8_t matrix_store_row;
    uint8_t matrix_store_column;
    uint8_t matrix_rows;
    uint8_t matrix_columns;
    uint8_t matrix_row;
    uint8_t matrix_column;
    uint8_t matrix_dimension_field;
    bool matrix_cell_commit_pending;
    int8_t matrix_pending_row_delta;
    int8_t matrix_pending_column_delta;
    uint8_t matrix_view_row_start;
    uint8_t matrix_view_column_start;
    char matrix_cell_input[CALCULATOR_UI_MATRIX_CELL_CAPACITY];
    bool matrix_cell_replace_pending;
    bool matrix_cell_input_dirty;
    uint8_t matrix_snapshot_rows;
    uint8_t matrix_snapshot_columns;
    /* These app-local lifetimes never overlap: calculation history is cleared
       by HOME, table verification rows are dropped on app switch, and matrix
       snapshots exist only in matrix/vector editors. Share their large scratch. */
    union {
        char matrix_snapshot[CALCULATOR_UI_MATRIX_CELL_COUNT]
                             [CALCULATOR_UI_MATRIX_CELL_CAPACITY];
        char history_result[CALCULATOR_UI_HISTORY_CAPACITY]
                           [CALCULATOR_UI_HISTORY_RESULT_CAPACITY];
        double table_verify_value[60];
    };
    uint8_t advanced_field;
    uint8_t advanced_field_count;
    uint8_t advanced_operation;
    uint8_t advanced_scroll;
    char advanced_fields[CALCULATOR_UI_ADVANCED_FIELD_COUNT]
                        [CALCULATOR_UI_ADVANCED_FIELD_CAPACITY];
    char advanced_result[CALCULATOR_UI_RESULT_CAPACITY];
    bool advanced_result_valid;
    bool cursor_visible;
    bool display_enabled;
    uint8_t storage_index;
    bool storage_confirm;
    bool storage_present;
    bool storage_calculator_data;
    char storage_message[32];
    /* STO/RCL wait for the next ALPHA letter; 0 = idle, 1 = STO, 2 = RCL. */
    char memory_letter;
    uint8_t catalog_kind;
    uint8_t catalog_index;
    uint8_t format_selection;
    bool engineering_reverse;
    bool approximate_result;
    uint8_t calc_variable_index;
    uint16_t calc_variable_mask;
    uint8_t result_scroll;
    uint8_t table_row;
    uint8_t table_count;
    bool undo_valid;
    uint16_t undo_cursor;
    bool overwrite_mode;
    bool statement_running;
    uint8_t statement_offset;
    uint8_t statement_start;
    bool verify_enabled;
    bool engineering_symbols;
    bool digit_separator;
    bool decimal_comma;
    /* Statistics editor viewport and active cell; rows live in engine RAM. */
    uint8_t statistics_row;
    uint8_t statistics_column;
    uint8_t statistics_columns;
    uint8_t statistics_visible_rows;
    bool statistics_paired;
    bool statistics_frequency_enabled;
    bool statistics_cell_commit_pending;
    char statistics_cell_input[16];
    bool statistics_options;
    uint8_t statistics_options_page;
    uint8_t statistics_result_page;
    bool statistics_summary_result;
    void *statistics_model;
    bool statistics_navigation_pending;
    int8_t statistics_pending_row_delta;
    int8_t statistics_pending_column_delta;
    bool statistics_calculation;
    uint8_t statistics_regression_type;
    bool statistics_action_menu;
    bool statistics_edit_menu;
    bool statistics_sort_menu;
    uint8_t statistics_sort_kind;
    bool table_tools;
    uint8_t table_tools_page;
    bool table_type_menu;
    uint8_t table_type;
    uint64_t table_verify_valid_mask;
    bool table_range_settings_valid;
    uint8_t table_saved_type;
    double table_saved_range[3];
    bool table_cell_editing;
    union {
        char table_cell_input[24];
        char matrix_store_cell_text[24];
    };
    bool table_range_editing;
    uint8_t vector_target_option;
    bool vector_new_mode;
    bool vector_copy_mode;
    uint8_t vector_copy_source;
    /* Appended: FORMAT choices depend on the current result type/value. */
    uint16_t result_format_mask;
    bool result_format_mask_valid;
    bool equation_roots_valid;
    bool equation_roots_from_advanced;
    uint8_t equation_root_count;
    uint8_t equation_root_index;
    uint8_t equation_root_format[CALCULATOR_UI_EQUATION_ROOT_CAPACITY];
    char equation_solve_variables[10];
    uint8_t equation_solve_variable_index;
    char equation_solve_variable;
    uint8_t equation_verify_return_stage;
    calculator_ui_screen_t catalog_return_screen;
    /* D991-only hardware tools stay outside the fx-991CN CW settings groups. */
    uint8_t d991_tools_index;
    calculator_ui_screen_t storage_return_screen;
    /* Variable values are queried directly so the catalog does not overwrite
       the app-exclusive matrix/history/table scratch union. */
    void *variable_value_context;
    calculator_ui_variable_value_fn variable_value;
    /* Appended for SWD dump offset compatibility. */
    bool equation_solve_continue_prompt;
    uint8_t equation_size;
    uint8_t equation_coefficient_row;
    uint8_t equation_coefficient_column;
    bool equation_coefficients_active;
    bool equation_coefficient_editing;
    char equation_coefficient_input[16];
    bool equation_solve_running;
    bool calculus_job_running;
    uint8_t calculus_job_kind;
    /* Appended so existing SWD-visible offsets stay unchanged. */
    uint8_t message_id;
    uint8_t quiet_frequency_mhz;
    uint8_t benchmark_state; /* 0 menu, 1 ready, 2 running, 3 done, 4 failed */
    uint8_t benchmark_mhz[3];
    uint32_t benchmark_ms[3];
    bool direct_solve;
    int8_t solve_variable_direction;
    bool table_range_value_editing;
    uint8_t array_target_action;
    uint8_t statistics_type_focus;
    bool statistics_type_in_app;
    uint8_t memory_key_mode;
    bool calc_substitution;
} calculator_ui_t;

bool calculator_ui_equation_coefficient_value(const calculator_ui_t *ui,
    uint8_t row, uint8_t column, char *text, size_t capacity);
bool calculator_ui_equation_coefficient_committed_value(const calculator_ui_t *ui,
    uint8_t row, uint8_t column, char *text, size_t capacity);
uint8_t calculator_ui_inequality_relation_option(uint8_t item);

/* The D991 launcher index occupies the low two bits. The high bits carry
 * calculator settings so adding CW options does not grow the large UI object. */
static inline uint8_t calculator_ui_d991_tool_index(const calculator_ui_t *ui)
{
    return ui == NULL ? 0u :
        (uint8_t)(ui->d991_tools_index & CALCULATOR_UI_D991_TOOL_INDEX_MASK);
}

static inline void calculator_ui_set_d991_tool_index(calculator_ui_t *ui,
                                                      uint8_t index)
{
    if (ui != NULL) {
        ui->d991_tools_index = (uint8_t)((ui->d991_tools_index &
            (uint8_t)~CALCULATOR_UI_D991_TOOL_INDEX_MASK) |
            (index & CALCULATOR_UI_D991_TOOL_INDEX_MASK));
    }
}

static inline bool calculator_ui_is_english(const calculator_ui_t *ui)
{
    return ui != NULL && (ui->d991_tools_index &
                          CALCULATOR_UI_LANGUAGE_ENGLISH_BIT) != 0u;
}

static inline void calculator_ui_set_english(calculator_ui_t *ui, bool english)
{
    if (ui == NULL) return;
    if (english) ui->d991_tools_index |= CALCULATOR_UI_LANGUAGE_ENGLISH_BIT;
    else ui->d991_tools_index &= (uint8_t)~CALCULATOR_UI_LANGUAGE_ENGLISH_BIT;
}

static inline bool calculator_ui_complex_polar(const calculator_ui_t *ui)
{
    return ui != NULL && (ui->d991_tools_index &
                          CALCULATOR_UI_COMPLEX_POLAR_BIT) != 0u;
}

static inline void calculator_ui_set_complex_polar(calculator_ui_t *ui,
                                                    bool enabled)
{
    if (ui == NULL) return;
    if (enabled) ui->d991_tools_index |= CALCULATOR_UI_COMPLEX_POLAR_BIT;
    else ui->d991_tools_index &= (uint8_t)~CALCULATOR_UI_COMPLEX_POLAR_BIT;
}

static inline uint8_t calculator_ui_verification_state_bit(uint32_t app)
{
    switch (app) {
    case CALCULATOR_UI_APP_CALCULATE:
        return CALCULATOR_UI_VERIFY_CALCULATE_BIT;
    case CALCULATOR_UI_APP_COMPLEX:
        return CALCULATOR_UI_VERIFY_COMPLEX_BIT;
    case CALCULATOR_UI_APP_TABLE:
        return CALCULATOR_UI_VERIFY_TABLE_BIT;
    case CALCULATOR_UI_APP_EQUATION:
        return CALCULATOR_UI_VERIFY_EQUATION_BIT;
    default:
        return 0u;
    }
}

static inline bool calculator_ui_verification_state(const calculator_ui_t *ui,
                                                     uint32_t app)
{
    uint8_t bit = calculator_ui_verification_state_bit(app);
    return ui != NULL && bit != 0u && (ui->d991_tools_index & bit) != 0u;
}

static inline void calculator_ui_set_verification_state(calculator_ui_t *ui,
                                                         uint32_t app,
                                                         bool enabled)
{
    uint8_t bit = calculator_ui_verification_state_bit(app);
    if (ui == NULL || bit == 0u) return;
    if (enabled) ui->d991_tools_index |= bit;
    else ui->d991_tools_index &= (uint8_t)~bit;
}

static inline void calculator_ui_clear_verification_states(calculator_ui_t *ui)
{
    if (ui != NULL) {
        ui->d991_tools_index &= (uint8_t)~(
            CALCULATOR_UI_VERIFY_CALCULATE_BIT |
            CALCULATOR_UI_VERIFY_COMPLEX_BIT |
            CALCULATOR_UI_VERIFY_TABLE_BIT |
            CALCULATOR_UI_VERIFY_EQUATION_BIT);
        ui->verify_enabled = false;
    }
}

void calculator_ui_init(calculator_ui_t *ui);
calculator_ui_semantic_key_t calculator_ui_semantic_key(
    uint8_t row, uint8_t column, bool shift, bool alpha);
bool calculator_ui_handle_matrix_key(calculator_ui_t *ui, uint8_t row, uint8_t column);
void calculator_ui_open_setup(calculator_ui_t *ui);
calculator_ui_action_t calculator_ui_take_action(calculator_ui_t *ui);
void calculator_ui_set_result(calculator_ui_t *ui, const char *result);
void calculator_ui_store_replay(calculator_ui_t *ui);
void calculator_ui_set_error(calculator_ui_t *ui, const char *message);
void calculator_ui_set_error_id(calculator_ui_t *ui,
                                calculator_ui_message_id_t message_id);
const char *calculator_ui_message_id_text(calculator_ui_message_id_t message_id,
                                          bool english);
uint8_t calculator_ui_setup_item_count(const calculator_ui_t *ui);
uint8_t calculator_ui_setup_setting_index(const calculator_ui_t *ui,
                                          uint8_t item);
uint8_t calculator_ui_stats_row_limit(const calculator_ui_t *ui);
void calculator_ui_set_error_at(calculator_ui_t *ui, const char *message,
                                uint16_t cursor);
void calculator_ui_set_error_at_id(calculator_ui_t *ui,
                                   calculator_ui_message_id_t message_id,
                                   uint16_t cursor);
void calculator_ui_clear_message(calculator_ui_t *ui);
void calculator_ui_set_cursor_visible(calculator_ui_t *ui, bool visible);
void calculator_ui_set_matrix_snapshot(calculator_ui_t *ui, uint8_t rows,
                                       uint8_t columns,
                                       const char *const *values);
void calculator_ui_matrix_cell_committed(calculator_ui_t *ui);
void calculator_ui_matrix_cell_move_committed(calculator_ui_t *ui,
                                              int8_t row_delta,
                                              int8_t column_delta);
void calculator_ui_matrix_refresh_input(calculator_ui_t *ui);
void calculator_ui_statistics_cell_committed(calculator_ui_t *ui,
                                              const char *formatted_value);
void calculator_ui_set_storage_status(calculator_ui_t *ui, bool present,
                                       bool calculator_data,
                                       const char *message);
/* One ROM-resident extension at most: the chord starts it directly and the UI
   has no extension chooser page. `count` must be 0 or 1. */
bool calculator_ui_set_extension_provider(
    calculator_ui_t *ui, uint32_t count,
    calculator_ui_extension_name_fn name_provider, void *context);
bool calculator_ui_set_extension_icon_provider(
    calculator_ui_t *ui, calculator_ui_extension_icon_fn icon_provider,
    void *context);
const char *calculator_ui_app_name(calculator_ui_t *ui, uint32_t app);
/* Insert literal text at the cursor (used by the controller for RCL). */
bool calculator_ui_insert_text(calculator_ui_t *ui, const char *text);
/* Human-readable label for the display-format setup item:
   "Norm" / "Fix n" / "Sci n". */
void calculator_ui_number_format_label(const calculator_ui_t *ui, char *text,
                                       size_t capacity);
uint8_t calculator_ui_catalog_count(uint8_t kind);
const char *calculator_ui_catalog_label(uint8_t kind, uint8_t index);
const char *calculator_ui_catalog_label_language(uint8_t kind, uint8_t index,
                                                 bool english);
uint8_t calculator_ui_catalog_visible_count(const calculator_ui_t *ui);
uint8_t calculator_ui_catalog_item(const calculator_ui_t *ui, uint8_t position);
void calculator_ui_open_catalog(calculator_ui_t *ui, uint8_t kind);

/* Catalogue pages show three entries: the 12 px Han glyphs need one blank
   scan line between rows, so four rows cannot fit above the 64 px bottom. */
#define CALCULATOR_UI_CATALOG_PAGE_ROWS 3u
#define CALCULATOR_UI_CATALOG_COMPLEX 36u
#define CALCULATOR_UI_COMPLEX_CATALOG_ROWS 4u

#ifdef __cplusplus
}
#endif

#endif

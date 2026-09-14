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
#define CALCULATOR_UI_STORAGE_PROGRAM_CAPACITY 8u
#define CALCULATOR_UI_STORAGE_NAME_CAPACITY 25u
#define CALCULATOR_UI_SETUP_COUNT           11u
#define CALCULATOR_UI_SETUP_CONTRAST_INDEX  6u
#define CALCULATOR_UI_SETUP_STORAGE_INDEX   8u
#define CALCULATOR_UI_SETUP_FREQUENCY_INDEX 9u
#define CALCULATOR_UI_SETUP_VIDEO_INDEX     10u
#define CALCULATOR_UI_MATRIX_MAX_SIZE     10u
#define CALCULATOR_UI_MATRIX_ANSWER_TARGET 4u
#define CALCULATOR_UI_MATRIX_CELL_CAPACITY 16u
#define CALCULATOR_UI_MATRIX_CELL_COUNT   \
    (CALCULATOR_UI_MATRIX_MAX_SIZE * CALCULATOR_UI_MATRIX_MAX_SIZE)
#define CALCULATOR_UI_HISTORY_CAPACITY     8u
#define CALCULATOR_UI_ADVANCED_FIELD_CAPACITY 48u
#define CALCULATOR_UI_ADVANCED_FIELD_COUNT     5u

typedef enum {
    CALCULATOR_UI_SCREEN_CALCULATE = 0,
    CALCULATOR_UI_SCREEN_MENU,
    CALCULATOR_UI_SCREEN_SETUP,
    CALCULATOR_UI_SCREEN_SETUP_DETAIL,
    CALCULATOR_UI_SCREEN_STORAGE,
    CALCULATOR_UI_SCREEN_STORAGE_PROGRAMS,
    CALCULATOR_UI_SCREEN_MATRIX_TARGET,
    CALCULATOR_UI_SCREEN_MATRIX_DIMENSIONS,
    CALCULATOR_UI_SCREEN_MATRIX_EDITOR,
    CALCULATOR_UI_SCREEN_MATRIX_VIEWER,
    CALCULATOR_UI_SCREEN_TUTORIAL,
    CALCULATOR_UI_SCREEN_ADVANCED
    ,CALCULATOR_UI_SCREEN_VIDEO_FILES
} calculator_ui_screen_t;

typedef enum {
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
    CALCULATOR_UI_ACTION_STORAGE_PROGRAMS,
    CALCULATOR_UI_ACTION_STORAGE_CLEAR_PROGRAM,
    CALCULATOR_UI_ACTION_STORAGE_CLEAR_CALCULATOR,
    CALCULATOR_UI_ACTION_STORAGE_CLEAR_EXTENSIONS,
    CALCULATOR_UI_ACTION_STORAGE_CLEAR_ALL,
    CALCULATOR_UI_ACTION_MATRIX_DIMENSIONS_COMMIT,
    CALCULATOR_UI_ACTION_MATRIX_CELL_COMMIT,
    CALCULATOR_UI_ACTION_MATRIX_TARGET_SELECTED,
    CALCULATOR_UI_ACTION_TOGGLE_RESULT_FORMAT,
    CALCULATOR_UI_ACTION_ADVANCED_EVALUATE
    ,CALCULATOR_UI_ACTION_VIDEO_OPEN
    ,CALCULATOR_UI_ACTION_MEMORY_PLUS
    ,CALCULATOR_UI_ACTION_MEMORY_MINUS
    ,CALCULATOR_UI_ACTION_MEMORY_STORE
    ,CALCULATOR_UI_ACTION_MEMORY_RECALL
    ,CALCULATOR_UI_ACTION_ENGINEERING
} calculator_ui_action_t;

typedef enum {
    CALCULATOR_UI_ANGLE_DEG = 0,
    CALCULATOR_UI_ANGLE_RAD,
    CALCULATOR_UI_ANGLE_GRA
} calculator_ui_angle_t;

typedef enum {
    CALCULATOR_UI_OUTPUT_MATH = 0,
    CALCULATOR_UI_OUTPUT_LINEAR
} calculator_ui_output_t;

typedef bool (*calculator_ui_extension_name_fn)(void *context, uint32_t index,
                                                 char *name, size_t capacity);
typedef bool (*calculator_ui_extension_icon_fn)(void *context, uint32_t index,
                                                 uint8_t *pixels, size_t capacity,
                                                 uint8_t *width, uint8_t *height,
                                                 uint8_t *stride);
typedef bool (*calculator_ui_video_name_fn)(void *context, uint32_t index,
                                            char *name, size_t capacity);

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
    /* Launcher window row (4 entries per row); only moves when the cursor
       leaves the currently displayed two-row window. */
    uint8_t menu_page;
    uint8_t number_format;
    uint8_t fraction_format;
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
    bool alpha;
    bool result_valid;
    bool replay_valid;
    bool error;
    bool error_cursor_valid;
    uint8_t history_count;
    uint8_t history_position;
    bool history_draft_valid;
    bool base_options;
    bool matrix_options;
    uint8_t matrix_options_page;
    uint8_t matrix_options_stage;
    uint8_t tutorial_level;
    uint8_t tutorial_category;
    uint8_t tutorial_topic;
    uint8_t tutorial_page;
    uint8_t matrix_target;
    uint8_t matrix_view_target;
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
    uint8_t matrix_snapshot_rows;
    uint8_t matrix_snapshot_columns;
    char matrix_snapshot[CALCULATOR_UI_MATRIX_CELL_COUNT]
                         [CALCULATOR_UI_MATRIX_CELL_CAPACITY];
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
    bool storage_extension_data;
    char storage_message[32];
    uint8_t storage_program_count;
    uint8_t storage_program_index;
    bool storage_program_confirm;
    uint32_t storage_program_ids[CALCULATOR_UI_STORAGE_PROGRAM_CAPACITY];
    uint16_t storage_program_bytes[CALCULATOR_UI_STORAGE_PROGRAM_CAPACITY];
    char storage_program_names[CALCULATOR_UI_STORAGE_PROGRAM_CAPACITY]
                              [CALCULATOR_UI_STORAGE_NAME_CAPACITY];
    /* Appended to preserve the layout of existing SWD diagnostics. */
    uint8_t video_index;
    uint8_t video_count;
    void *video_name_context;
    calculator_ui_video_name_fn video_name;
    /* STO/RCL wait for the next ALPHA letter; 0 = idle, 1 = STO, 2 = RCL. */
    uint8_t memory_mode;
    char memory_letter;
} calculator_ui_t;

void calculator_ui_init(calculator_ui_t *ui);
bool calculator_ui_handle_matrix_key(calculator_ui_t *ui, uint8_t row, uint8_t column);
calculator_ui_action_t calculator_ui_take_action(calculator_ui_t *ui);
void calculator_ui_set_result(calculator_ui_t *ui, const char *result);
void calculator_ui_store_replay(calculator_ui_t *ui);
void calculator_ui_set_error(calculator_ui_t *ui, const char *message);
uint8_t calculator_ui_setup_item_count(const calculator_ui_t *ui);
void calculator_ui_set_error_at(calculator_ui_t *ui, const char *message,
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
void calculator_ui_set_storage_status(calculator_ui_t *ui, bool present,
                                       bool calculator_data, bool extension_data,
                                       const char *message);
bool calculator_ui_set_storage_programs(calculator_ui_t *ui,
                                         const uint32_t *program_ids,
                                         const uint16_t *data_bytes,
                                         const char *const *names,
                                         uint8_t count);
uint32_t calculator_ui_selected_storage_program(const calculator_ui_t *ui);
bool calculator_ui_set_extension_provider(
    calculator_ui_t *ui, uint32_t count,
    calculator_ui_extension_name_fn name_provider, void *context);
bool calculator_ui_set_extension_icon_provider(
    calculator_ui_t *ui, calculator_ui_extension_icon_fn icon_provider,
    void *context);
bool calculator_ui_set_video_name_provider(
    calculator_ui_t *ui, calculator_ui_video_name_fn name_provider,
    void *context);
const char *calculator_ui_app_name(calculator_ui_t *ui, uint32_t app);
/* Insert literal text at the cursor (used by the controller for RCL). */
bool calculator_ui_insert_text(calculator_ui_t *ui, const char *text);
/* Human-readable label for the display-format setup item:
   "Norm" / "Fix n" / "Sci n". */
void calculator_ui_number_format_label(const calculator_ui_t *ui, char *text,
                                       size_t capacity);

#ifdef __cplusplus
}
#endif

#endif

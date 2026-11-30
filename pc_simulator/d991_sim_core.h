#ifndef D991_SIM_CORE_H
#define D991_SIM_CORE_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "calculator_ui.h"
#include "d991_lcd.h"
#include "qemu/qemu_trace.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint8_t framebuffer[D991_LCD_FRAMEBUFFER_SIZE];
    bool display_enabled;
    bool shift;
    bool alpha;
    bool powered_off;
    bool connected;
    uint32_t screen;
    uint32_t app;
    uint32_t base;
    bool result_valid;
    uint32_t boot_sequence;
    uint32_t frame_sequence;
    uint32_t pool_used;
    uint32_t pool_peak;
    uint32_t pool_capacity;
    uint32_t pool_largest_free;
    uint32_t pool_free_fragments;
    uint32_t pool_allocation_failures;
    uint32_t memory_sequence;
    uint32_t stack_min_free[4];
    /* 单上下文固件只有一条主栈(单位:字)。 */
    uint32_t stack_free_words;
    uint32_t stack_reserved_words;
    uint32_t stack_used_words;
    uint32_t input_queue_depth;
    uint32_t input_queue_dropped;
    uint32_t extension_queue_depth;
    uint32_t matrix_event_count;
    uint32_t matrix_last_event;
    uint32_t matrix_last_press;
    uint32_t pool_internal_used;
    uint32_t pool_internal_high_water;
    uint32_t pool_external_used;
    uint32_t pool_external_high_water;
    bool native_active;
    bool stack_overflow;
    char expression[CALCULATOR_UI_EXPRESSION_CAPACITY];
    char result[CALCULATOR_UI_RESULT_CAPACITY];
    char last_error[160];
} d991_sim_snapshot_t;

typedef struct {
    int x, baseline;
    bool black;
    char text[D991_SIM_TEXT_BYTES];
} d991_sim_text_row_t;

typedef struct {
    d991_sim_snapshot_t screen;
    d991_sim_text_row_t rows[D991_SIM_TEXT_ROWS];
    size_t row_count;
    uint32_t menu_index;
    bool extension_active;
    bool truncated;
    bool control_active;
    d991_sim_control_state_t control;
    uint64_t age_ms;
    uint32_t fault_last_matrix_press;
    char last_input[24];
    char fault[320];
} d991_sim_observation_t;

bool d991_sim_init(const char *zpix_bdf_path);
bool d991_sim_init_in_directory(const char *directory);
void d991_sim_press(uint8_t row, uint8_t column);
void d991_sim_hard_reset(void);
void d991_sim_reset(void);
void d991_sim_hold_direction(uint8_t row, uint8_t column, bool pressed);
void d991_sim_set_cursor_visible(bool visible);
bool d991_sim_snapshot(d991_sim_snapshot_t *snapshot);
bool d991_sim_read_observation(d991_sim_observation_t *observation);
bool d991_sim_write_live_state(void);
const char *d991_sim_live_state_path(void);
void d991_sim_write_json(FILE *stream, const d991_sim_observation_t *observation,
                        const char *key, unsigned step, const char *bmp);
bool d991_sim_send_command(const char *command);
bool d991_sim_wait_for_frame(uint32_t after_sequence, uint32_t timeout_ms);
bool d991_sim_observe(const char *command, d991_sim_observation_t *out,
                      uint32_t timeout_ms);
bool d991_sim_wait_for_boot(uint32_t after_boot, uint32_t timeout_ms);
const char *d991_sim_protocol_log_path(void);
void d991_sim_shutdown(void);

#ifdef __cplusplus
}
#endif

#endif

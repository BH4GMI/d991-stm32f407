#ifndef D991_SIM_CORE_H
#define D991_SIM_CORE_H

#include <stdbool.h>
#include <stdint.h>

#include "calculator_ui.h"
#include "d991_lcd.h"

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
    uint32_t frame_sequence;
    uint32_t pool_used;
    uint32_t pool_peak;
    uint32_t pool_capacity;
    uint32_t pool_largest_free;
    uint32_t pool_free_fragments;
    uint32_t pool_allocation_failures;
    uint32_t memory_sequence;
    uint32_t stack_min_free[4];
    char expression[CALCULATOR_UI_EXPRESSION_CAPACITY];
    char result[CALCULATOR_UI_RESULT_CAPACITY];
    char last_error[160];
} d991_sim_snapshot_t;

bool d991_sim_init(const char *zpix_bdf_path);
void d991_sim_press(uint8_t row, uint8_t column);
void d991_sim_hard_reset(void);
void d991_sim_set_cursor_visible(bool visible);
bool d991_sim_snapshot(d991_sim_snapshot_t *snapshot);
bool d991_sim_send_command(const char *command);
bool d991_sim_wait_for_frame(uint32_t after_sequence, uint32_t timeout_ms);
const char *d991_sim_protocol_log_path(void);
void d991_sim_shutdown(void);

#ifdef __cplusplus
}
#endif

#endif

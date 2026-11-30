#ifndef D991_QEMU_TRACE_H
#define D991_QEMU_TRACE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define D991_SIM_TEXT_ROWS 64u
#define D991_SIM_TEXT_BYTES 192u
#define D991_SIM_CONTROL_FIELDS 48u
#define D991_SIM_CONTROL_LABEL 20u
#define D991_SIM_CONTROL_VALUE 32u

typedef struct {
    char label[D991_SIM_CONTROL_LABEL];
    char value[D991_SIM_CONTROL_VALUE];
} d991_sim_control_field_t;

typedef struct {
    int mode, class_index, type_index, type_cursor, field_cursor, doc_top, doc_count;
    size_t field_count;
    d991_sim_control_field_t fields[D991_SIM_CONTROL_FIELDS];
} d991_sim_control_state_t;

/* Live state owned by the native app, copied by the display publisher. */
extern d991_sim_control_state_t d991_qemu_control_state;
extern bool d991_qemu_control_active;
void d991_qemu_log_last_input(void);

void d991_qemu_trace_clear(void);
void d991_qemu_trace_erase(int16_t x,int16_t y,uint16_t width,uint16_t height);
void d991_qemu_trace_text(int16_t x, int16_t baseline, const char *text,
                         size_t length, bool black);

#endif

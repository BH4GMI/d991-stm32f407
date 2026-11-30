#ifndef D991_QEMU_BOARD_H
#define D991_QEMU_BOARD_H

#include "calculator_ui.h"
#include "d991_flash_storage.h"

typedef struct {
    /* 单上下文固件只有一条主栈:free/used/reserved 单位为字(4 字节)。 */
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
} d991_qemu_diagnostics_t;

bool internal_flash_read(void *context, uint32_t address, uint8_t *data, size_t length);
bool internal_flash_erase_slot(void *context, uint8_t slot);
bool internal_flash_program(void *context, uint32_t address, const uint8_t *data,
                            size_t length);
void d991_qemu_publish(const calculator_ui_t *ui, bool powered_off,
                       bool extension_active, bool ready,
                       const d991_qemu_diagnostics_t *diagnostics);
bool d991_qemu_display_pending(void);

#endif

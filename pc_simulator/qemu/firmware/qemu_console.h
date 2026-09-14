#ifndef D991_QEMU_CONSOLE_H
#define D991_QEMU_CONSOLE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void qemu_console_init(void);
bool qemu_console_read_byte(uint8_t *value);
void qemu_console_write(const char *text);
void qemu_console_write_bytes(const uint8_t *data, size_t size);
void qemu_console_log(const char *level, const char *task,
                      const char *event, const char *details);
void qemu_console_set_log_level(uint8_t level);
uint32_t qemu_console_dropped_rx(void);

#endif

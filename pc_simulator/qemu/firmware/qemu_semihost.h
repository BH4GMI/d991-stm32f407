#ifndef D991_QEMU_SEMIHOST_H
#define D991_QEMU_SEMIHOST_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct { int handle; uint32_t size; } qemu_file_t;

bool qemu_file_open(qemu_file_t *file, const char *path, bool writable);
void qemu_file_close(qemu_file_t *file);
bool qemu_file_read(qemu_file_t *file, uint32_t offset, void *data, size_t size);
bool qemu_file_write(qemu_file_t *file, uint32_t offset, const void *data, size_t size);

#endif

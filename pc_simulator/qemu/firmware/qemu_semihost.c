#include "qemu_semihost.h"

#include <string.h>

enum {
    SEMIHOST_OPEN = 0x01,
    SEMIHOST_CLOSE = 0x02,
    SEMIHOST_WRITE = 0x05,
    SEMIHOST_READ = 0x06,
    SEMIHOST_SEEK = 0x0a,
    SEMIHOST_FLEN = 0x0c
};

static int semihost_call(int operation, void *argument)
{
    register int r0 __asm("r0") = operation;
    register void *r1 __asm("r1") = argument;
    __asm volatile("bkpt 0xab" : "+r"(r0) : "r"(r1) : "memory");
    return r0;
}

bool qemu_file_open(qemu_file_t *file, const char *path, bool writable)
{
    uintptr_t args[3];
    int handle;
    if (file == NULL || path == NULL) return false;
    file->handle = -1;
    file->size = 0u;
    args[0] = (uintptr_t)path;
    args[1] = writable ? 3u : 1u;
    args[2] = strlen(path);
    handle = semihost_call(SEMIHOST_OPEN, args);
    if (handle < 0) return false;
    file->handle = handle;
    file->size = (uint32_t)semihost_call(SEMIHOST_FLEN, &file->handle);
    return true;
}

void qemu_file_close(qemu_file_t *file)
{
    if (file != NULL && file->handle >= 0) {
        (void)semihost_call(SEMIHOST_CLOSE, &file->handle);
        file->handle = -1;
        file->size = 0u;
    }
}

bool qemu_file_read(qemu_file_t *file, uint32_t offset, void *data, size_t size)
{
    uintptr_t args[3];
    uintptr_t seek_args[2];
    if (file == NULL || file->handle < 0 || data == NULL ||
        offset > file->size || size > file->size - offset) return false;
    seek_args[0] = (uintptr_t)file->handle;
    seek_args[1] = offset;
    if (semihost_call(SEMIHOST_SEEK, seek_args) != 0) return false;
    args[0] = (uintptr_t)file->handle;
    args[1] = (uintptr_t)data;
    args[2] = size;
    return semihost_call(SEMIHOST_READ, args) == 0;
}

bool qemu_file_write(qemu_file_t *file, uint32_t offset, const void *data, size_t size)
{
    uintptr_t args[3];
    uintptr_t seek_args[2];
    if (file == NULL || file->handle < 0 || data == NULL ||
        offset > file->size || size > file->size - offset) return false;
    seek_args[0] = (uintptr_t)file->handle;
    seek_args[1] = offset;
    if (semihost_call(SEMIHOST_SEEK, seek_args) != 0) return false;
    args[0] = (uintptr_t)file->handle;
    args[1] = (uintptr_t)data;
    args[2] = size;
    return semihost_call(SEMIHOST_WRITE, args) == 0;
}

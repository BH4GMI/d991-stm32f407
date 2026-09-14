#include "d991_program_loader.h"
#include "ff.h"
#include <string.h>
#include <limits.h>

typedef struct { FIL file; } native_file_t;
static bool native_read(void *ctx, uint32_t off, uint8_t *data, size_t len)
{
    native_file_t *f = (native_file_t *)ctx; UINT got = 0u;
    if (f == NULL || data == NULL || len > UINT_MAX) return false;
    return f_lseek(&f->file, off) == FR_OK &&
           f_read(&f->file, data, (UINT)len, &got) == FR_OK && got == len;
}
static FIL native_stream_file;
static bool native_stream_open;
static uint32_t native_stream_size;
static bool native_stream_read(void *ctx, uint32_t off, uint8_t *data, size_t len)
{
    (void)ctx; UINT got = 0u;
    if (!native_stream_open || data == NULL || len > UINT_MAX || off > native_stream_size || len > native_stream_size - off) return false;
    return f_lseek(&native_stream_file, off) == FR_OK && f_read(&native_stream_file, data, (UINT)len, &got) == FR_OK && got == len;
}
static bool native_candidate(const FILINFO *info)
{
    size_t n;
    if (info == NULL || (info->fattrib & (AM_DIR | AM_HID | AM_SYS)) != 0u) return false;
    n = strlen(info->fname);
    return n >= 4u && info->fsize >= D991_NATIVE_PACKAGE_HEADER_SIZE &&
           info->fsize <= D991_NATIVE_PACKAGE_MAX_SIZE &&
           info->fname[n - 4u] == '.' &&
           (info->fname[n - 3u] == 'b' || info->fname[n - 3u] == 'B') &&
           (info->fname[n - 2u] == 'i' || info->fname[n - 2u] == 'I') &&
           (info->fname[n - 1u] == 'n' || info->fname[n - 1u] == 'N');
}
static bool native_open_ex(const FILINFO *info, d991_native_package_t *package,
                           bool metadata_only)
{
    char path[260]; native_file_t file; d991_native_package_reader_t reader;
    d991_native_package_status_t status;
    if (!native_candidate(info) || package == NULL || strlen(info->fname) + 18u >= sizeof(path)) return false;
    strcpy(path, "0:/D991/PROGRAMS/"); strcat(path, info->fname);
    if (f_open(&file.file, path, FA_READ) != FR_OK) return false;
    reader.context = &file; reader.size = (uint32_t)info->fsize; reader.read = native_read;
    /* Scan registers from the header alone; the payload CRC is enforced by
     * the startup load path (d991_native_loader_get -> full open). */
    status = metadata_only
        ? d991_native_package_open_metadata(package, &reader, D991_NATIVE_TARGET_STM32F407)
        : d991_native_package_open(package, &reader, D991_NATIVE_TARGET_STM32F407);
    if (status != D991_NATIVE_PACKAGE_OK) {
        (void)f_close(&file.file); return false;
    }
    strcpy(package->source_path, path); (void)f_close(&file.file); return true;
}
static bool native_open(const FILINFO *info, d991_native_package_t *package)
{
    return native_open_ex(info, package, false);
}
static bool native_open_metadata(const FILINFO *info, d991_native_package_t *package)
{
    return native_open_ex(info, package, true);
}
void d991_native_loader_scan(d991_native_loader_result_t *result)
{
    DIR dir; FILINFO info; if (result == NULL) return; memset(result, 0, sizeof(*result));
    if (f_opendir(&dir, "0:/D991/PROGRAMS") != FR_OK) return;
    result->mounted = true;
    while (f_readdir(&dir, &info) == FR_OK && info.fname[0] != '\0') {
        d991_native_package_t package;
        if (!native_candidate(&info)) continue;
        /* Metadata only: the native startup path re-validates with the full
         * CRC through d991_native_loader_get. */
        if (native_open_metadata(&info, &package)) ++result->count; else ++result->rejected;
    }
    (void)f_closedir(&dir);
}
bool d991_native_loader_get(uint32_t index, d991_native_package_t *package)
{
    DIR dir; FILINFO info; uint32_t found = 0u;
    if (package == NULL || f_opendir(&dir, "0:/D991/PROGRAMS") != FR_OK) return false;
    while (f_readdir(&dir, &info) == FR_OK && info.fname[0] != '\0') {
        d991_native_package_t current;
        if (!native_candidate(&info) || !native_open(&info, &current)) continue;
        if (found++ == index) { *package = current; (void)f_closedir(&dir); return true; }
    }
    (void)f_closedir(&dir); return false;
}
bool d991_native_loader_open_reader(const d991_native_package_t *package, d991_native_package_reader_t *reader)
{
    if (package == NULL || reader == NULL || package->source_path[0] == '\0') return false;
    d991_native_loader_close_reader();
    if (f_open(&native_stream_file, package->source_path, FA_READ) != FR_OK) return false;
    native_stream_size = (uint32_t)f_size(&native_stream_file); native_stream_open = true;
    reader->context = NULL; reader->size = native_stream_size; reader->read = native_stream_read; return true;
}
void d991_native_loader_close_reader(void)
{ if (native_stream_open) (void)f_close(&native_stream_file); native_stream_open = false; native_stream_size = 0u; }
bool d991_native_loader_prepare_runtime(const d991_native_package_t *package,
                                        d991_native_runtime_config_t *config)
{
    d991_native_package_reader_t reader;
    if (config == NULL || !d991_native_loader_open_reader(package, &reader)) return false;
    config->reader = reader;
    return true;
}


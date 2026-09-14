#ifndef D991_NATIVE_PACKAGE_H
#define D991_NATIVE_PACKAGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define D991_NATIVE_PACKAGE_MAGIC "D991NAT1"
#define D991_NATIVE_PACKAGE_HEADER_SIZE 128u
#define D991_NATIVE_PACKAGE_NAME_CAPACITY 32u
#define D991_NATIVE_PACKAGE_MAX_SIZE (5u * 1024u * 1024u)
#define D991_NATIVE_ABI_VERSION 1u
#define D991_NATIVE_RELOCATION_RECORD_SIZE 12u

enum {
    D991_NATIVE_TARGET_GD32F470 = 0x0001u,
    D991_NATIVE_TARGET_STM32F407 = 0x0002u
};

typedef enum {
    D991_NATIVE_RELOC_ABS32 = 1u,
    D991_NATIVE_RELOC_THM_CALL = 2u,
    D991_NATIVE_RELOC_THM_JUMP24 = 3u
} d991_native_relocation_type_t;

typedef bool (*d991_native_package_read_fn)(void *context, uint32_t offset,
                                            uint8_t *data, size_t length);

typedef struct {
    void *context;
    uint32_t size;
    d991_native_package_read_fn read;
} d991_native_package_reader_t;

typedef enum {
    D991_NATIVE_PACKAGE_OK = 0,
    D991_NATIVE_PACKAGE_ERROR_ARGUMENT,
    D991_NATIVE_PACKAGE_ERROR_IO,
    D991_NATIVE_PACKAGE_ERROR_MAGIC,
    D991_NATIVE_PACKAGE_ERROR_FORMAT,
    D991_NATIVE_PACKAGE_ERROR_CRC,
    D991_NATIVE_PACKAGE_ERROR_BOUNDS,
    D991_NATIVE_PACKAGE_ERROR_ABI,
    D991_NATIVE_PACKAGE_ERROR_TARGET,
    D991_NATIVE_PACKAGE_ERROR_IMPORTS,
    D991_NATIVE_PACKAGE_ERROR_RELOCATIONS,
    D991_NATIVE_PACKAGE_ERROR_UTF8
} d991_native_package_status_t;

typedef struct {
    uint32_t program_id;
    uint16_t target_mask;
    uint16_t abi;
    uint32_t text_offset;
    uint32_t text_length;
    uint32_t rodata_offset;
    uint32_t rodata_length;
    uint32_t data_offset;
    uint32_t data_length;
    uint32_t bss_size;
    uint32_t reloc_offset;
    uint32_t reloc_count;
    uint32_t import_offset;
    uint32_t import_count;
    uint32_t resource_offset;
    uint32_t resource_length;
    uint32_t entry_init;
    uint32_t entry_event;
    uint32_t entry_step;
    uint32_t entry_render;
    uint32_t entry_shutdown;
    uint32_t required_stack;
    char display_name[D991_NATIVE_PACKAGE_NAME_CAPACITY];
    char source_path[260];
} d991_native_package_t;

typedef struct {
    uint8_t *image;
    size_t image_size;
    uint32_t text_base;
    uint32_t rodata_base;
    uint32_t data_base;
    uint32_t bss_base;
    uint32_t total_size;
} d991_native_image_t;

typedef uintptr_t (*d991_native_import_resolver_fn)(void *context,
                                                     uint32_t import_id);

d991_native_package_status_t d991_native_package_open(
    d991_native_package_t *package,
    const d991_native_package_reader_t *reader,
    uint16_t target_mask);

/* Parse and validate header fields only (magic/abi/target/segment ranges/
 * entry points) without reading the payload. Payload CRC verification stays
 * the responsibility of the startup load path, which keeps calling
 * d991_native_package_open; boot scans use this variant to stay CRC-free. */
d991_native_package_status_t d991_native_package_open_metadata(
    d991_native_package_t *package,
    const d991_native_package_reader_t *reader,
    uint16_t target_mask);

const char *d991_native_package_status_text(
    d991_native_package_status_t status);

/* Copy loadable segments into a caller-owned executable SRAM image. Relocation
 * and import binding are deliberately separate so a board can provide its
 * symbol table without exposing hardware addresses to the package parser. */
d991_native_package_status_t d991_native_package_load_image(
    const d991_native_package_t *package,
    const d991_native_package_reader_t *reader,
    uint8_t *image, size_t image_size,
    d991_native_image_t *loaded);

d991_native_package_status_t d991_native_package_apply_relocations(
    const d991_native_package_t *package,
    const d991_native_package_reader_t *reader,
    const d991_native_image_t *loaded,
    d991_native_import_resolver_fn resolver,
    void *resolver_context);

#ifdef __cplusplus
}
#endif

#endif

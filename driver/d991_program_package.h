#ifndef D991_PROGRAM_PACKAGE_H
#define D991_PROGRAM_PACKAGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define D991_PROGRAM_PACKAGE_HEADER_SIZE 64u
#define D991_PROGRAM_PACKAGE_NAME_CAPACITY 32u
#define D991_PROGRAM_PACKAGE_MAX_SIZE (5u * 1024u * 1024u)
#define D991_PROGRAM_VM_ABI 1u
#define D991_PROGRAM_PERMISSION_MASK 0x07ffu
#define D991_PROGRAM_SOURCE_PATH_CAPACITY 260u
#define D991_PROGRAM_DEFAULT_RAM_SIZE 2048u
#define D991_PROGRAM_DEFAULT_STACK_WORDS 64u
#define D991_PROGRAM_DEFAULT_CALL_DEPTH 16u
#define D991_PROGRAM_MIN_RAM_SIZE 1u

enum {
    D991_PROGRAM_PERMISSION_CALC = 0x0001u,
    D991_PROGRAM_PERMISSION_DRAW = 0x0002u,
    D991_PROGRAM_PERMISSION_INPUT = 0x0004u,
    D991_PROGRAM_PERMISSION_RESOURCE_READ = 0x0008u,
    D991_PROGRAM_PERMISSION_KV = 0x0010u,
    D991_PROGRAM_PERMISSION_GPIO = 0x0020u,
    D991_PROGRAM_PERMISSION_CLOCK = 0x0040u,
    D991_PROGRAM_PERMISSION_MATH = 0x0080u,
    D991_PROGRAM_PERMISSION_COMM = 0x0100u,
    D991_PROGRAM_PERMISSION_FILES = 0x0200u,
    D991_PROGRAM_PERMISSION_MEMORY = 0x0400u
};

typedef bool (*d991_program_package_read_fn)(void *context, uint32_t offset,
                                             uint8_t *data, size_t length);

typedef struct {
    void *context;
    uint32_t size;
    d991_program_package_read_fn read;
} d991_program_package_reader_t;

typedef enum {
    D991_PROGRAM_PACKAGE_OK = 0,
    D991_PROGRAM_PACKAGE_ERROR_ARGUMENT,
    D991_PROGRAM_PACKAGE_ERROR_IO,
    D991_PROGRAM_PACKAGE_ERROR_MAGIC,
    D991_PROGRAM_PACKAGE_ERROR_FORMAT,
    D991_PROGRAM_PACKAGE_ERROR_CRC,
    D991_PROGRAM_PACKAGE_ERROR_BOUNDS,
    D991_PROGRAM_PACKAGE_ERROR_ABI,
    D991_PROGRAM_PACKAGE_ERROR_PERMISSION,
    D991_PROGRAM_PACKAGE_ERROR_UTF8
} d991_program_package_status_t;

typedef struct {
    uint32_t program_id;
    uint16_t permissions;
    uint32_t code_offset;
    uint32_t code_length;
    uint32_t resource_offset;
    uint32_t resource_length;
    uint32_t ram_size;
    uint16_t stack_words;
    uint16_t call_depth;
    uint16_t abi;
    char display_name[D991_PROGRAM_PACKAGE_NAME_CAPACITY];
    /* Runtime metadata, populated by the TF/host loader, never parsed from a BIN. */
    char source_path[D991_PROGRAM_SOURCE_PATH_CAPACITY];
} d991_program_package_t;

d991_program_package_status_t d991_program_package_open(
    d991_program_package_t *package, const d991_program_package_reader_t *reader);

/* Parse and bounds-check package metadata without walking the resource CRC.
 * Large read-only resources can use this during boot and validate their
 * individual records when selected, keeping the calculator responsive. */
d991_program_package_status_t d991_program_package_open_metadata(
    d991_program_package_t *package, const d991_program_package_reader_t *reader);
const char *d991_program_package_status_text(d991_program_package_status_t status);

#ifdef __cplusplus
}
#endif

#endif

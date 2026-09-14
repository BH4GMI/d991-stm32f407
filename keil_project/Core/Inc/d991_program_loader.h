#ifndef D991_PROGRAM_LOADER_H
#define D991_PROGRAM_LOADER_H

#include "d991_program_package.h"
#include "d991_native_package.h"
#include "d991_native_runtime.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    bool mounted;
    uint32_t count;
    uint32_t rejected;
} d991_program_loader_result_t;

typedef struct {
    bool mounted;
    uint32_t count;
    uint32_t rejected;
} d991_native_loader_result_t;

void d991_program_loader_scan(d991_program_loader_result_t *result);
/* Incremental scan: begin mounts the volume and opens the first source
 * directory, step processes at most `budget` directory entries per call
 * (returns false once every source directory drained), finish closes the
 * directory, sorts the registry and publishes result->count. Between begin
 * and finish the scan only reads directory entries plus each candidate's
 * header sector - packages register from metadata alone. */
bool d991_program_loader_scan_begin(d991_program_loader_result_t *result);
bool d991_program_loader_scan_step(uint32_t budget);
void d991_program_loader_scan_finish(void);
bool d991_program_loader_scan_active(void);
/* Full parse including the whole-payload CRC, for a package previously
 * registered from metadata only. Called at extension start so a damaged
 * file is refused there instead of executed. */
bool d991_program_loader_verify_package(const d991_program_package_t *package);
bool d991_program_loader_get(uint32_t index, d991_program_package_t *package);
bool d991_program_loader_load_code(const d991_program_package_t *package,
                                   uint8_t *code, size_t capacity);
bool d991_program_loader_open_code_stream(
    const d991_program_package_t *package,
    d991_program_package_reader_t *reader);
void d991_program_loader_close_code_stream(void);
bool d991_program_loader_read_resource(const d991_program_package_t *package,
                                       uint32_t offset, uint8_t *data,
                                       size_t length);
bool d991_program_loader_read_shared(const char *relative_path, uint32_t offset,
                                     uint8_t *data, size_t length);
void d991_program_loader_unmount(void);
void d991_native_loader_scan(d991_native_loader_result_t *result);
bool d991_native_loader_get(uint32_t index, d991_native_package_t *package);
bool d991_native_loader_open_reader(const d991_native_package_t *package,
                                    d991_native_package_reader_t *reader);
void d991_native_loader_close_reader(void);
bool d991_native_loader_prepare_runtime(
    const d991_native_package_t *package,
    d991_native_runtime_config_t *config);

#endif

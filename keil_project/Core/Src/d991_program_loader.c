#include "d991_program_loader.h"

#include "d991_program_registry.h"
#include "ff.h"

#include <limits.h>
#include <string.h>

#define D991_PROGRAM_DIR_COUNT 3u
#define D991_PROGRAM_MAX_COUNT 8u
#define D991_PROGRAM_CONTROL_ID 0x4354524cu /* CONTROL */
#define D991_PROGRAM_VIDEO_ID 0x56494430u /* VID0 */

typedef struct { FIL file; } program_file_t;

/* Incremental scan state. The scan and the code stream never coexist: scan
 * begin goes through unmount (which closes any open code stream), and a code
 * stream can only reopen once the scan finished and settled the registry, so
 * the state unions over the stream file instead of adding fresh .bss. */
typedef enum {
    SCAN_PHASE_IDLE = 0,
    SCAN_PHASE_ROOT_STATS,
    SCAN_PHASE_DIRECTORIES
} scan_phase_t;

typedef struct {
    d991_program_loader_result_t *result;
    DIR directory;
    uint32_t dir_index;
    scan_phase_t phase;
    bool directory_open;
} program_scan_state_t;

static FATFS filesystem;
static bool filesystem_mounted;
static d991_program_package_t program_registry_storage[D991_PROGRAM_MAX_COUNT];
static d991_program_registry_t program_registry;
static union {
    FIL code_stream;
    program_scan_state_t scan;
} program_stream_storage;

/* Debug counters for extension scan diagnosis. */
uint32_t d991_debug_loader_dir_opens;
uint32_t d991_debug_loader_file_count;
uint32_t d991_debug_loader_candidate_count;
uint32_t d991_debug_loader_accepted_count;
uint32_t d991_debug_loader_rejected_count;
uint32_t d991_debug_loader_mkdir_program;
uint32_t d991_debug_loader_opendir_result[D991_PROGRAM_DIR_COUNT];
uint32_t d991_debug_loader_opendir_root;
uint32_t d991_debug_loader_opendir_data;
uint32_t d991_debug_loader_root_file_count;
uint32_t d991_debug_loader_root_bin_count;
uint32_t d991_debug_loader_root_has_program_dir;
uint32_t d991_debug_loader_test_mkdir;
uint32_t d991_debug_loader_test_opendir;
uint32_t d991_debug_loader_open_known_file;
uint32_t d991_debug_loader_root_bin_size[3];
uint32_t d991_debug_loader_root_bin_attrib[3];
uint32_t d991_debug_loader_root_bin_name0[3];
uint32_t d991_debug_loader_scan_name0[6];
uint32_t d991_debug_loader_scan_size[6];
uint32_t d991_debug_loader_scan_attrib[6];
uint32_t d991_debug_loader_scan_candidate[6];
uint32_t d991_debug_loader_scan_count;
uint32_t d991_debug_loader_open_status;
uint32_t d991_debug_loader_rejected_name0;
uint32_t d991_debug_loader_rejected_duplicate;
uint32_t d991_debug_loader_active_name0;
uint32_t d991_debug_loader_open_file_status;
uint32_t d991_debug_loader_mount_status;
uint32_t d991_debug_loader_read_calls;
uint32_t d991_debug_loader_read_name0;
uint32_t d991_debug_loader_read_offset;
uint32_t d991_debug_loader_read_length;
uint32_t d991_debug_loader_read_count;
uint32_t d991_debug_loader_read_lseek_status;
uint32_t d991_debug_loader_read_fread_status;
uint32_t d991_debug_loader_read_fail_offset;
uint32_t d991_debug_loader_read_fail_length;
uint32_t d991_debug_loader_read_fail_count;

#define PROGRAM_CODE_CACHE_LINE_SIZE  (1u * 1024u)
#define PROGRAM_CODE_CACHE_LINE_COUNT 8u
#define PROGRAM_STREAM_CLMT_WORDS 32u
typedef struct {
    uint32_t base;
    uint32_t length;
    uint32_t stamp;
    bool valid;
} program_code_cache_line_t;
static DWORD code_stream_clmt[PROGRAM_STREAM_CLMT_WORDS];
static uint8_t code_stream_cache[PROGRAM_CODE_CACHE_LINE_COUNT]
                                [PROGRAM_CODE_CACHE_LINE_SIZE];
static program_code_cache_line_t code_stream_cache_line
    [PROGRAM_CODE_CACHE_LINE_COUNT];
static uint32_t code_stream_offset;
static uint32_t code_stream_length;
static uint32_t code_stream_cache_stamp;
static bool code_stream_open;
uint32_t d991_debug_code_cache_hits;
uint32_t d991_debug_code_cache_misses;
static FIL resource_stream_file;
static char resource_stream_path[D991_PROGRAM_SOURCE_PATH_CAPACITY];
static bool resource_stream_open;

static void enable_fast_seek(FIL *file, DWORD *table, DWORD words)
{
    if (file == NULL || table == NULL || words < 4u) return;
    table[0] = words;
    file->cltbl = table;
    if (f_lseek(file, CREATE_LINKMAP) != FR_OK) file->cltbl = NULL;
}

static bool open_resource_stream(const char *path)
{
    FRESULT status;
    if (path == NULL || path[0] == '\0') return false;
    status = f_open(&resource_stream_file, path, FA_READ);
    if (status != FR_OK) return false;
    strcpy(resource_stream_path, path);
    resource_stream_open = true;
    return true;
}

static bool package_visible(const d991_program_package_t *package)
{
    return package != NULL &&
           (package->program_id == D991_PROGRAM_CONTROL_ID ||
            package->program_id == D991_PROGRAM_VIDEO_ID);
}

static bool program_file_read(void *context, uint32_t offset, uint8_t *data,
                              size_t length)
{
    program_file_t *file = context;
    UINT read_count = 0u;
    FRESULT lseek_status;
    FRESULT fread_status;
    d991_debug_loader_read_name0 = d991_debug_loader_active_name0;
    d991_debug_loader_read_offset = offset;
    d991_debug_loader_read_length = (uint32_t)length;
    ++d991_debug_loader_read_calls;
    if (file == NULL || data == NULL || length > UINT_MAX) {
        d991_debug_loader_read_lseek_status = 0xffu;
        d991_debug_loader_read_fread_status = 0xffu;
        d991_debug_loader_read_count = 0u;
        d991_debug_loader_read_fail_offset = offset;
        d991_debug_loader_read_fail_length = (uint32_t)length;
        d991_debug_loader_read_fail_count = 0u;
        return false;
    }
    lseek_status = f_lseek(&file->file, offset);
    d991_debug_loader_read_lseek_status = (uint32_t)lseek_status;
    if (lseek_status != FR_OK) {
        d991_debug_loader_read_fread_status = 0xffu;
        d991_debug_loader_read_count = 0u;
        d991_debug_loader_read_fail_offset = offset;
        d991_debug_loader_read_fail_length = (uint32_t)length;
        d991_debug_loader_read_fail_count = 0u;
        return false;
    }
    fread_status = f_read(&file->file, data, (UINT)length, &read_count);
    d991_debug_loader_read_fread_status = (uint32_t)fread_status;
    d991_debug_loader_read_count = read_count;
    if (fread_status != FR_OK || read_count != length) {
        d991_debug_loader_read_fail_offset = offset;
        d991_debug_loader_read_fail_length = (uint32_t)length;
        d991_debug_loader_read_fail_count = read_count;
        return false;
    }
    return true;
}

static bool has_bin_extension(const char *name)
{
    size_t length = strlen(name);
    return length >= 5u && name[length - 4u] == '.' &&
           (name[length - 3u] == 'b' || name[length - 3u] == 'B') &&
           (name[length - 2u] == 'i' || name[length - 2u] == 'I') &&
           (name[length - 1u] == 'n' || name[length - 1u] == 'N');
}

static bool candidate_name(const FILINFO *info)
{
    return info != NULL && (info->fattrib & (AM_DIR | AM_HID | AM_SYS)) == 0u &&
           has_bin_extension(info->fname) &&
           info->fsize >= D991_PROGRAM_PACKAGE_HEADER_SIZE &&
           info->fsize <= D991_PROGRAM_PACKAGE_MAX_SIZE;
}

static const char *const program_dirs[D991_PROGRAM_DIR_COUNT] = {
    "0:/Program",
    "0:/D991/PROGRAMS",
    "0:/"
};

static const char *const resource_prefixes[D991_PROGRAM_DIR_COUNT] = {
    "0:/Program/RESOURCES/",
    "0:/D991/RESOURCES/",
    "0:/"
};

static bool make_path_in(const char *directory, const char *name,
                         char path[D991_PROGRAM_SOURCE_PATH_CAPACITY])
{
    size_t directory_length;
    if (directory == NULL || name == NULL || path == NULL) return false;
    directory_length = strlen(directory);
    if (directory_length + 1u + strlen(name) + 1u >
        D991_PROGRAM_SOURCE_PATH_CAPACITY) {
        return false;
    }
    memcpy(path, directory, directory_length);
    if (directory_length == 0u || path[directory_length - 1u] != '/') {
        path[directory_length++] = '/';
    }
    strcpy(path + directory_length, name);
    return true;
}

static bool open_package_in(const char *directory, const FILINFO *info,
                            d991_program_package_t *package)
{
    char path[D991_PROGRAM_SOURCE_PATH_CAPACITY];
    program_file_t file;
    d991_program_package_reader_t reader;
    bool ok;
    FRESULT open_status;
    if (!candidate_name(info) || package == NULL || directory == NULL ||
        !make_path_in(directory, info->fname, path)) return false;
    d991_debug_loader_active_name0 =
        (uint32_t)(unsigned char)info->fname[0];
    open_status = f_open(&file.file, path, FA_READ);
    d991_debug_loader_open_file_status = (uint32_t)open_status;
    if (open_status != FR_OK) return false;
    reader.context = &file;
    reader.size = (uint32_t)info->fsize;
    reader.read = program_file_read;
    /* Every package registers from its header alone: the scan reads only
     * directory entries plus the leading sector of each candidate and never
     * walks a payload, so boot stays responsive regardless of file size.
     * Executable packages get their full payload CRC at start through
     * d991_program_loader_verify_package. */
    d991_debug_loader_open_status =
        (uint32_t)d991_program_package_open_metadata(package, &reader);
    ok = d991_debug_loader_open_status == D991_PROGRAM_PACKAGE_OK;
    (void)f_close(&file.file);
    if (ok) strcpy(package->source_path, path);
    return ok;
}

bool d991_program_loader_verify_package(const d991_program_package_t *package)
{
    program_file_t file;
    d991_program_package_reader_t reader;
    d991_program_package_t verified;
    d991_program_package_status_t status;
    if (package == NULL || !filesystem_mounted ||
        package->source_path[0] == '\0') return false;
    if (f_open(&file.file, package->source_path, FA_READ) != FR_OK) return false;
    reader.context = &file;
    reader.size = (uint32_t)f_size(&file.file);
    reader.read = program_file_read;
    /* Full parse including the whole-payload CRC. Run at extension start:
     * the scan only validated metadata, so this is the point where a damaged
     * file is refused instead of executed. */
    status = d991_program_package_open(&verified, &reader);
    (void)f_close(&file.file);
    return status == D991_PROGRAM_PACKAGE_OK &&
           verified.program_id == package->program_id;
}

bool d991_program_loader_scan_begin(d991_program_loader_result_t *result)
{
    if (result == NULL) return false;
    if (program_stream_storage.scan.phase != SCAN_PHASE_IDLE) {
        /* Reentry: converge the in-flight incremental scan first so two
         * scans never interleave, then start fresh below. */
        while (d991_program_loader_scan_step(4u)) { }
        d991_program_loader_scan_finish();
    }
    memset(result, 0, sizeof(*result));
    d991_program_loader_unmount();
    program_stream_storage.scan.result = result;
    program_stream_storage.scan.dir_index = 0u;
    program_stream_storage.scan.directory_open = false;
    program_stream_storage.scan.phase = SCAN_PHASE_IDLE;
    d991_debug_loader_mount_status = (uint32_t)f_mount(&filesystem, "0:", 1u);
    if (d991_debug_loader_mount_status != FR_OK) {
        program_stream_storage.scan.result = NULL;
        return false;
    }
    filesystem_mounted = true;
    result->mounted = true;
    (void)d991_program_registry_init(&program_registry,
                                     program_registry_storage,
                                     D991_PROGRAM_MAX_COUNT);
    d991_debug_loader_dir_opens = 0u;
    d991_debug_loader_file_count = 0u;
    d991_debug_loader_candidate_count = 0u;
    d991_debug_loader_accepted_count = 0u;
    d991_debug_loader_rejected_count = 0u;
    d991_debug_loader_scan_count = 0u;
    d991_debug_loader_active_name0 = 0u;
    d991_debug_loader_open_file_status = 0u;
    d991_debug_loader_read_calls = 0u;
    d991_debug_loader_read_name0 = 0u;
    d991_debug_loader_read_offset = 0u;
    d991_debug_loader_read_length = 0u;
    d991_debug_loader_read_count = 0u;
    d991_debug_loader_read_lseek_status = 0u;
    d991_debug_loader_read_fread_status = 0u;
    d991_debug_loader_read_fail_offset = 0u;
    d991_debug_loader_read_fail_length = 0u;
    d991_debug_loader_read_fail_count = 0u;
    /* Keep the card Windows-manageable: two top-level folders. The root is
     * first read purely for diagnostic counters, one entry per step unit. */
    d991_debug_loader_opendir_root =
        (uint32_t)f_opendir(&program_stream_storage.scan.directory, "0:/");
    d991_debug_loader_root_file_count = 0u;
    d991_debug_loader_root_bin_count = 0u;
    d991_debug_loader_root_has_program_dir = 0u;
    d991_debug_loader_mkdir_program = 0u;
    d991_debug_loader_test_mkdir = 0u;
    d991_debug_loader_test_opendir = 0u;
    d991_debug_loader_opendir_data = 0u;
    d991_debug_loader_open_known_file = 0u;
    if (d991_debug_loader_opendir_root == FR_OK) {
        program_stream_storage.scan.directory_open = true;
        program_stream_storage.scan.phase = SCAN_PHASE_ROOT_STATS;
    } else {
        /* Root not listable: skip the statistics pass and go straight to
         * the program directories. */
        program_stream_storage.scan.dir_index = 0u;
        program_stream_storage.scan.phase = SCAN_PHASE_DIRECTORIES;
    }
    /* Intentionally no mkdir/write here. The scan must stay read-only so a
     * damaged or write-sensitive FAT32 card is not modified while listing. */
    return true;
}

bool d991_program_loader_scan_step(uint32_t budget)
{
    FILINFO info;
    if (program_stream_storage.scan.phase == SCAN_PHASE_IDLE) return false;
    if (budget == 0u) budget = 1u; /* a step consumes at least one entry */
    for (;;) {
        if (program_stream_storage.scan.phase == SCAN_PHASE_DIRECTORIES &&
            program_stream_storage.scan.dir_index >= D991_PROGRAM_DIR_COUNT &&
            !program_stream_storage.scan.directory_open) {
            return false; /* every source directory drained */
        }
        if (program_stream_storage.scan.phase == SCAN_PHASE_ROOT_STATS) {
            if (f_readdir(&program_stream_storage.scan.directory, &info) !=
                    FR_OK ||
                info.fname[0] == '\0') {
                (void)f_closedir(&program_stream_storage.scan.directory);
                program_stream_storage.scan.directory_open = false;
                program_stream_storage.scan.dir_index = 0u;
                program_stream_storage.scan.phase = SCAN_PHASE_DIRECTORIES;
                continue; /* directory switch costs no budget */
            }
            ++d991_debug_loader_root_file_count;
            if (has_bin_extension(info.fname)) {
                uint32_t bin_index = d991_debug_loader_root_bin_count;
                if (bin_index < 3u) {
                    d991_debug_loader_root_bin_size[bin_index] =
                        (uint32_t)info.fsize;
                    d991_debug_loader_root_bin_attrib[bin_index] =
                        info.fattrib;
                    d991_debug_loader_root_bin_name0[bin_index] =
                        (uint32_t)(unsigned char)info.fname[0];
                }
                ++d991_debug_loader_root_bin_count;
            }
            if ((info.fattrib & AM_DIR) != 0u &&
                strcmp(info.fname, "PROGRAM") == 0) {
                d991_debug_loader_root_has_program_dir = 1u;
            }
            if (--budget == 0u) return true;
            continue;
        }
        /* SCAN_PHASE_DIRECTORIES: open the current source directory if the
         * previous step left it closed, then drain entries under budget. */
        if (!program_stream_storage.scan.directory_open) {
            d991_debug_loader_opendir_result[program_stream_storage.scan.dir_index] =
                (uint32_t)f_opendir(&program_stream_storage.scan.directory,
                                    program_dirs[program_stream_storage
                                                     .scan.dir_index]);
            if (d991_debug_loader_opendir_result
                    [program_stream_storage.scan.dir_index] == FR_OK) {
                ++d991_debug_loader_dir_opens;
                program_stream_storage.scan.directory_open = true;
            } else {
                /* Missing directory: to the next one, still inside this
                 * step so a step never idles. */
                ++program_stream_storage.scan.dir_index;
            }
            continue;
        }
        if (f_readdir(&program_stream_storage.scan.directory, &info) != FR_OK ||
            info.fname[0] == '\0') {
            (void)f_closedir(&program_stream_storage.scan.directory);
            program_stream_storage.scan.directory_open = false;
            ++program_stream_storage.scan.dir_index;
            continue; /* directory switch costs no budget */
        }
        ++d991_debug_loader_file_count;
        if (d991_debug_loader_scan_count < 6u) {
            uint32_t scan_index = d991_debug_loader_scan_count++;
            d991_debug_loader_scan_name0[scan_index] =
                (uint32_t)(unsigned char)info.fname[0];
            d991_debug_loader_scan_size[scan_index] = (uint32_t)info.fsize;
            d991_debug_loader_scan_attrib[scan_index] = info.fattrib;
            d991_debug_loader_scan_candidate[scan_index] =
                candidate_name(&info) ? 1u : 0u;
        }
        if (!candidate_name(&info)) {
            /* Not a candidate; still counts as this step's unit. */
        } else {
            d991_program_package_t package;
            ++d991_debug_loader_candidate_count;
            if (!open_package_in(program_dirs[program_stream_storage.scan.dir_index],
                                 &info, &package)) {
                d991_debug_loader_rejected_name0 =
                    (uint32_t)(unsigned char)info.fname[0];
                d991_debug_loader_rejected_duplicate = 0u;
                if (program_stream_storage.scan.result != NULL) {
                    ++program_stream_storage.scan.result->rejected;
                }
                ++d991_debug_loader_rejected_count;
            } else if (!package_visible(&package)) {
                /* INPUTMON/LONGPRESS and other helper packages remain on the
                 * card but are deliberately omitted from the user menu. */
            } else if (d991_program_registry_add(&program_registry, &package)) {
                ++d991_debug_loader_accepted_count;
            } else {
                d991_debug_loader_rejected_name0 =
                    (uint32_t)(unsigned char)info.fname[0];
                d991_debug_loader_rejected_duplicate = 1u;
                if (program_stream_storage.scan.result != NULL) {
                    ++program_stream_storage.scan.result->rejected;
                }
                ++d991_debug_loader_rejected_count;
            }
        }
        if (--budget == 0u) return true;
    }
}

void d991_program_loader_scan_finish(void)
{
    d991_program_loader_result_t *result = program_stream_storage.scan.result;
    if (program_stream_storage.scan.phase == SCAN_PHASE_IDLE) return;
    if (program_stream_storage.scan.directory_open) {
        (void)f_closedir(&program_stream_storage.scan.directory);
        program_stream_storage.scan.directory_open = false;
    }
    program_stream_storage.scan.phase = SCAN_PHASE_IDLE;
    program_stream_storage.scan.result = NULL;
    d991_program_registry_sort(&program_registry);
    if (result != NULL) result->count = (uint32_t)program_registry.count;
}

bool d991_program_loader_scan_active(void)
{
    return program_stream_storage.scan.phase != SCAN_PHASE_IDLE;
}

void d991_program_loader_scan(d991_program_loader_result_t *result)
{
    /* Synchronous wrapper: begin + drain + finish. Callers that need the
     * registry settled immediately (SWD bridge, video file page) use this. */
    if (!d991_program_loader_scan_begin(result)) return;
    while (d991_program_loader_scan_step(4u)) { }
    d991_program_loader_scan_finish();
}

bool d991_program_loader_get(uint32_t index, d991_program_package_t *package)
{
    if (!filesystem_mounted || package == NULL ||
        index >= program_registry.count) return false;
    *package = program_registry.program[index];
    return true;
}

bool d991_program_loader_load_code(const d991_program_package_t *package,
                                   uint8_t *code, size_t capacity)
{
    FIL file;
    UINT read_count = 0u;
    bool ok;
    if (package == NULL || code == NULL || !filesystem_mounted ||
        package->source_path[0] == '\0' || package->code_length > capacity ||
        package->code_length > UINT_MAX ||
        f_open(&file, package->source_path, FA_READ) != FR_OK) return false;
    ok = f_lseek(&file, package->code_offset) == FR_OK &&
         f_read(&file, code, (UINT)package->code_length, &read_count) == FR_OK &&
         read_count == package->code_length;
    (void)f_close(&file);
    return ok;
}

static bool code_stream_read(void *context, uint32_t offset, uint8_t *data,
                             size_t length)
{
    uint32_t line_index;
    (void)context;
    if (!code_stream_open || data == NULL || offset > code_stream_length ||
        length > code_stream_length - offset) return false;
    while (length != 0u) {
        program_code_cache_line_t *line = NULL;
        uint32_t cache_end;
        size_t chunk;
        for (line_index = 0u; line_index < PROGRAM_CODE_CACHE_LINE_COUNT;
             ++line_index) {
            program_code_cache_line_t *candidate =
                &code_stream_cache_line[line_index];
            if (candidate->valid && offset >= candidate->base &&
                offset < candidate->base + candidate->length) {
                line = candidate;
                ++d991_debug_code_cache_hits;
                break;
            }
        }
        if (line == NULL) {
            UINT read_count = 0u;
            uint32_t remaining;
            uint32_t oldest_stamp = UINT_MAX;
            uint32_t selected = 0u;
            for (line_index = 0u; line_index < PROGRAM_CODE_CACHE_LINE_COUNT;
                 ++line_index) {
                if (!code_stream_cache_line[line_index].valid) {
                    selected = line_index;
                    break;
                }
                if (code_stream_cache_line[line_index].stamp < oldest_stamp) {
                    oldest_stamp = code_stream_cache_line[line_index].stamp;
                    selected = line_index;
                }
            }
            line = &code_stream_cache_line[selected];
            line->base = offset - offset % PROGRAM_CODE_CACHE_LINE_SIZE;
            remaining = code_stream_length - line->base;
            line->length = remaining < PROGRAM_CODE_CACHE_LINE_SIZE ?
                           remaining : PROGRAM_CODE_CACHE_LINE_SIZE;
            if (f_lseek(&program_stream_storage.code_stream,
                        code_stream_offset + line->base) != FR_OK ||
                f_read(&program_stream_storage.code_stream,
                       code_stream_cache[selected],
                       (UINT)line->length, &read_count) != FR_OK ||
                read_count != line->length) {
                line->valid = false;
                line->length = 0u;
                return false;
            }
            line->valid = true;
            ++d991_debug_code_cache_misses;
        }
        line->stamp = ++code_stream_cache_stamp;
        cache_end = line->base + line->length;
        chunk = cache_end - offset;
        if (chunk > length) chunk = length;
        memcpy(data, code_stream_cache[line - code_stream_cache_line] +
                     offset - line->base, chunk);
        data += chunk;
        offset += (uint32_t)chunk;
        length -= chunk;
    }
    return true;
}

bool d991_program_loader_open_code_stream(
    const d991_program_package_t *package,
    d991_program_package_reader_t *reader)
{
    if (package == NULL || reader == NULL || !filesystem_mounted ||
        program_stream_storage.scan.phase != SCAN_PHASE_IDLE ||
        package->source_path[0] == '\0' || package->code_length == 0u) {
        return false;
    }
    d991_program_loader_close_code_stream();
    if (f_open(&program_stream_storage.code_stream, package->source_path,
               FA_READ) != FR_OK) {
        return false;
    }
    enable_fast_seek(&program_stream_storage.code_stream, code_stream_clmt,
                     PROGRAM_STREAM_CLMT_WORDS);
    code_stream_offset = package->code_offset;
    code_stream_length = package->code_length;
    code_stream_cache_stamp = 0u;
    d991_debug_code_cache_hits = 0u;
    d991_debug_code_cache_misses = 0u;
    memset(code_stream_cache_line, 0, sizeof(code_stream_cache_line));
    code_stream_open = true;
    reader->context = NULL;
    reader->size = code_stream_length;
    reader->read = code_stream_read;
    return true;
}

void d991_program_loader_close_code_stream(void)
{
    if (code_stream_open) {
        (void)f_close(&program_stream_storage.code_stream);
    }
    code_stream_open = false;
    code_stream_offset = 0u;
    code_stream_length = 0u;
    code_stream_cache_stamp = 0u;
    memset(code_stream_cache_line, 0, sizeof(code_stream_cache_line));
    memset(code_stream_cache, 0, sizeof(code_stream_cache));
}

bool d991_program_loader_read_resource(const d991_program_package_t *package,
                                       uint32_t offset, uint8_t *data,
                                       size_t length)
{
    UINT read_count = 0u;
    FRESULT status;
    uint32_t attempt;
    if (package == NULL || data == NULL || !filesystem_mounted ||
        package->source_path[0] == '\0' || length > UINT_MAX ||
        offset > package->resource_length ||
        length > package->resource_length - offset) return false;
    for (attempt = 0u; attempt < 3u; ++attempt) {
        if (!resource_stream_open ||
            strcmp(resource_stream_path, package->source_path) != 0) {
            if (resource_stream_open) (void)f_close(&resource_stream_file);
            resource_stream_open = false;
            resource_stream_path[0] = '\0';
            if (!open_resource_stream(package->source_path)) return false;
        }
        read_count = 0u;
        status = f_lseek(&resource_stream_file,
                         package->resource_offset + offset);
        if (status == FR_OK) {
            status = f_read(&resource_stream_file, data, (UINT)length,
                            &read_count);
            if (status == FR_OK && read_count == length) return true;
        }
        /* Reopen after any failed seek/read. This clears FatFs' cluster
         * cursor and recovers from a stale stream after another file access. */
        (void)f_close(&resource_stream_file);
        resource_stream_open = false;
        resource_stream_path[0] = '\0';
    }
    return false;
}

bool d991_program_loader_read_shared(const char *relative_path, uint32_t offset,
                                     uint8_t *data, size_t length)
{
    uint32_t dir_index;
    const char *cursor;
    if (!filesystem_mounted || relative_path == NULL || relative_path[0] == '\0' ||
        data == NULL || length > UINT_MAX || strchr(relative_path, ':') != NULL ||
        strchr(relative_path, '\\') != NULL || relative_path[0] == '/' ||
        strstr(relative_path, "..") != NULL) {
        return false;
    }
    for (cursor = relative_path; *cursor != '\0'; ++cursor) {
        unsigned char value = (unsigned char)*cursor;
        if (!(value == '/' || value == '_' || value == '-' || value == '.' ||
              (value >= '0' && value <= '9') ||
              (value >= 'A' && value <= 'Z') ||
              (value >= 'a' && value <= 'z'))) return false;
    }
    for (dir_index = 0u; dir_index < D991_PROGRAM_DIR_COUNT; ++dir_index) {
        char path[D991_PROGRAM_SOURCE_PATH_CAPACITY];
        FIL file;
        UINT read_count = 0u;
        bool ok;
        if (strlen(relative_path) + strlen(resource_prefixes[dir_index]) + 1u >
            sizeof(path)) {
            continue;
        }
        strcpy(path, resource_prefixes[dir_index]);
        strcat(path, relative_path);
        if (f_open(&file, path, FA_READ) != FR_OK) continue;
        ok = f_lseek(&file, offset) == FR_OK &&
             f_read(&file, data, (UINT)length, &read_count) == FR_OK &&
             read_count == length;
        (void)f_close(&file);
        if (ok) return true;
    }
    return false;
}

void d991_program_loader_unmount(void)
{
    /* An interrupted incremental scan must release its directory handle
     * before the filesystem object goes away. */
    if (program_stream_storage.scan.phase != SCAN_PHASE_IDLE) {
        if (program_stream_storage.scan.directory_open) {
            (void)f_closedir(&program_stream_storage.scan.directory);
        }
        program_stream_storage.scan.directory_open = false;
        program_stream_storage.scan.dir_index = 0u;
        program_stream_storage.scan.result = NULL;
        program_stream_storage.scan.phase = SCAN_PHASE_IDLE;
    }
    d991_program_loader_close_code_stream();
    if (resource_stream_open) (void)f_close(&resource_stream_file);
    resource_stream_open = false;
    resource_stream_path[0] = '\0';
    if (filesystem_mounted) (void)f_mount(NULL, "0:", 0u);
    filesystem_mounted = false;
    d991_program_registry_clear(&program_registry);
    /* The SD card itself stays initialized here: unmounting it would force
     * the next scan through a full card init plus MBR/EBR/GPT walk. The card
     * state is reset explicitly on shutdown and before formatting; a stale
     * state is also self-healed by the disk_initialize fast-path check. */
}

#include "qemu_console.h"
#include "qemu_semihost.h"

#include "calculator_controller.h"
#include "calculator_storage.h"
#include "calculator_ui_render.h"
#include "calculator_ui_zh_font.h"
#include "d991_lcd.h"
#include "d991_program_package.h"
#include "d991_program_registry.h"
#include "d991_program_runtime.h"
#include "d991_program_vm.h"
#include "FreeRTOS.h"
#include "queue.h"
#include "semphr.h"
#include "task.h"
#include "stm32f4xx.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#define QEMU_EEPROM_SIZE 32768u
#define QEMU_VM_CODE_MAX (32u * 1024u)
#define APP_POOL_SIZE (40u * 1024u)
#define APP_POOL_UNIT 32u
#define APP_POOL_UNITS (APP_POOL_SIZE / APP_POOL_UNIT)
#define APP_POOL_BITMAP_BYTES ((APP_POOL_UNITS + 7u) / 8u)
#define APP_POOL_ALLOCATION_COUNT 8u
#define D991_PROGRAM_MAX_COUNT 8u
#define COMMAND_LINE_SIZE 96u

#define APP_POOL_ROUND_UP(value) \
    (((value) + APP_POOL_UNIT - 1u) / APP_POOL_UNIT * APP_POOL_UNIT)
_Static_assert(
    APP_POOL_ROUND_UP(QEMU_VM_CODE_MAX + sizeof(d991_program_vm_t) + sizeof(max_align_t)) +
    APP_POOL_ROUND_UP(sizeof(d991_program_registry_t) +
                      D991_PROGRAM_MAX_COUNT * sizeof(d991_program_package_t)) +
    APP_POOL_ROUND_UP(CALC_STORAGE_KV_SCRATCH_SIZE) <= APP_POOL_SIZE,
    "application pool cannot run an extension and its KV operation");

typedef enum {
    UI_EVENT_KEY,
    UI_EVENT_RESET,
    UI_EVENT_CURSOR,
    UI_EVENT_VM_TEXT,
    UI_EVENT_STORAGE_STATUS
} ui_event_kind_t;

typedef struct {
    ui_event_kind_t kind;
    union {
        struct { uint8_t row; uint8_t column; } key;
        struct { bool error; char text[CALCULATOR_UI_RESULT_CAPACITY]; } vm;
    } payload;
} ui_event_t;

typedef enum { VM_EVENT_LOAD, VM_EVENT_RELEASE, VM_EVENT_MEMORY_TEST } vm_event_kind_t;
typedef struct {
    vm_event_kind_t kind;
    uint8_t program_index;
    uint32_t generation;
} vm_event_t;

typedef enum {
    STORAGE_EVENT_DEFERRED_SAVE,
    STORAGE_EVENT_REFRESH,
    STORAGE_EVENT_CLEAR_CALCULATOR,
    STORAGE_EVENT_CLEAR_EXTENSIONS,
    STORAGE_EVENT_CLEAR_ALL,
    STORAGE_EVENT_CLEAR_PROGRAM
} storage_event_kind_t;
typedef struct { storage_event_kind_t kind; uint32_t program_id; } storage_event_t;

typedef struct {
    bool present;
    bool calculator_data;
    bool extension_data;
    uint8_t count;
    char message[32];
    uint32_t program_ids[CALCULATOR_UI_STORAGE_PROGRAM_CAPACITY];
    uint16_t program_bytes[CALCULATOR_UI_STORAGE_PROGRAM_CAPACITY];
    char names[CALCULATOR_UI_STORAGE_PROGRAM_CAPACITY][CALCULATOR_UI_STORAGE_NAME_CAPACITY];
} storage_snapshot_t;

typedef union { max_align_t alignment; uint8_t bytes[APP_POOL_SIZE]; } app_pool_storage_t;
typedef struct {
    void *memory;
    size_t requested_size;
    uint16_t first_unit;
    uint16_t unit_count;
} app_pool_allocation_t;

static d991_lcd_t lcd;
static calculator_ui_t ui;
static calculator_controller_t controller;
static d991_program_registry_t *programs;
static d991_program_runtime_t runtime;
static calculator_storage_t storage;
static calc_storage_backend_t storage_backend;
static qemu_file_t eeprom = {-1, 0u};
static bool eeprom_present;
static bool powered_off;
static volatile uint32_t extension_generation;

static app_pool_storage_t app_pool;
static uint8_t app_pool_bitmap[APP_POOL_BITMAP_BYTES];
static app_pool_allocation_t app_pool_allocations[APP_POOL_ALLOCATION_COUNT];
static size_t app_pool_used;
static size_t app_pool_peak;
static uint32_t app_pool_failures;
static volatile bool runtime_active;

static StaticQueue_t ui_queue_buffer, vm_queue_buffer, storage_queue_buffer;
static uint8_t ui_queue_storage[8u * sizeof(ui_event_t)];
static uint8_t vm_queue_storage[4u * sizeof(vm_event_t)];
static uint8_t storage_queue_storage[4u * sizeof(storage_event_t)];
static QueueHandle_t ui_queue, vm_queue, storage_queue;
static StaticSemaphore_t storage_mutex_buffer;
static SemaphoreHandle_t storage_mutex;
static storage_snapshot_t storage_snapshot;

static StaticTask_t control_tcb, ui_tcb, vm_tcb, storage_tcb, idle_tcb;
static StackType_t control_stack[320u], ui_stack[2048u], vm_stack[384u], storage_stack[192u];
static StackType_t idle_stack[configMINIMAL_STACK_SIZE];
static TaskHandle_t control_handle, ui_handle, vm_handle, storage_handle;
static volatile UBaseType_t stack_min_free[4];
static uint32_t frame_sequence;
static uint32_t command_sequence;

static void null_write(void *context, uint8_t value) { (void)context; (void)value; }
static uint8_t null_read(void *context) { (void)context; return 0u; }
static void null_bool(void *context, bool value) { (void)context; (void)value; }
static void null_delay(void *context, uint32_t value) { (void)context; (void)value; }
static void null_bus_delay(void *context) { (void)context; }

static bool pool_unit_used(size_t unit)
{
    return (app_pool_bitmap[unit >> 3u] & (uint8_t)(1u << (unit & 7u))) != 0u;
}

static void pool_set_unit(size_t unit, bool used)
{
    uint8_t mask = (uint8_t)(1u << (unit & 7u));
    if (used) app_pool_bitmap[unit >> 3u] |= mask;
    else app_pool_bitmap[unit >> 3u] &= (uint8_t)~mask;
}

static void *pool_allocate(void *context, size_t size)
{
    size_t required, index, unit, run = 0u;
    void *memory = NULL;
    (void)context;
    if (size == 0u || size > APP_POOL_SIZE) {
        taskENTER_CRITICAL();
        ++app_pool_failures;
        taskEXIT_CRITICAL();
        return NULL;
    }
    required = (size + APP_POOL_UNIT - 1u) / APP_POOL_UNIT;
    taskENTER_CRITICAL();
    for (index = 0u; index < APP_POOL_ALLOCATION_COUNT; ++index) {
        if (app_pool_allocations[index].memory == NULL) break;
    }
    if (index < APP_POOL_ALLOCATION_COUNT) {
        for (unit = 0u; unit < APP_POOL_UNITS; ++unit) {
            run = pool_unit_used(unit) ? 0u : run + 1u;
            if (run == required) {
                size_t first = unit + 1u - required;
                size_t mark;
                for (mark = first; mark <= unit; ++mark) pool_set_unit(mark, true);
                memory = app_pool.bytes + first * APP_POOL_UNIT;
                app_pool_allocations[index].memory = memory;
                app_pool_allocations[index].requested_size = size;
                app_pool_allocations[index].first_unit = (uint16_t)first;
                app_pool_allocations[index].unit_count = (uint16_t)required;
                app_pool_used += required * APP_POOL_UNIT;
                if (app_pool_used > app_pool_peak) app_pool_peak = app_pool_used;
                break;
            }
        }
    }
    if (memory == NULL) ++app_pool_failures;
    taskEXIT_CRITICAL();
    if (memory != NULL) memset(memory, 0, required * APP_POOL_UNIT);
    return memory;
}

static void pool_measure(size_t *largest_free, unsigned *free_fragments,
                         unsigned *allocations, uint32_t *failures)
{
    size_t unit;
    size_t run = 0u;
    size_t largest = 0u;
    unsigned fragments = 0u;
    unsigned active = 0u;
    taskENTER_CRITICAL();
    for (unit = 0u; unit < APP_POOL_UNITS; ++unit) {
        if (pool_unit_used(unit)) {
            if (run != 0u) ++fragments;
            if (run > largest) largest = run;
            run = 0u;
        } else {
            ++run;
        }
    }
    if (run != 0u) ++fragments;
    if (run > largest) largest = run;
    for (unit = 0u; unit < APP_POOL_ALLOCATION_COUNT; ++unit) {
        if (app_pool_allocations[unit].memory != NULL) ++active;
    }
    if (largest_free != NULL) *largest_free = largest * APP_POOL_UNIT;
    if (free_fragments != NULL) *free_fragments = fragments;
    if (allocations != NULL) *allocations = active;
    if (failures != NULL) *failures = app_pool_failures;
    taskEXIT_CRITICAL();
}

static void pool_release(void *context, void *memory, size_t size)
{
    size_t index, unit;
    uint16_t first = 0u, count = 0u;
    (void)context;
    if (memory == NULL || size == 0u) return;
    taskENTER_CRITICAL();
    for (index = 0u; index < APP_POOL_ALLOCATION_COUNT; ++index) {
        if (app_pool_allocations[index].memory == memory &&
            app_pool_allocations[index].requested_size == size) {
            first = app_pool_allocations[index].first_unit;
            count = app_pool_allocations[index].unit_count;
            break;
        }
    }
    taskEXIT_CRITICAL();
    if (count == 0u) {
        qemu_console_log("ERROR", "memory", "invalid_free", "pointer_or_size_mismatch");
        return;
    }
    memset(memory, 0, (size_t)count * APP_POOL_UNIT);
    taskENTER_CRITICAL();
    for (unit = first; unit < (size_t)first + count; ++unit) pool_set_unit(unit, false);
    app_pool_used -= (size_t)count * APP_POOL_UNIT;
    memset(&app_pool_allocations[index], 0, sizeof(app_pool_allocations[index]));
    taskEXIT_CRITICAL();
}

static bool file_reader(void *context, uint32_t offset, uint8_t *data, size_t length)
{
    return qemu_file_read((qemu_file_t *)context, offset, data, length);
}

static bool runtime_reader(void *context, uint32_t offset, uint8_t *data, size_t length)
{
    return d991_program_runtime_read(context, offset, data, length);
}

static bool eeprom_read(void *context, uint32_t address, uint8_t *data, size_t length)
{
    return qemu_file_read((qemu_file_t *)context, address, data, length);
}

static bool eeprom_write(void *context, uint32_t address, const uint8_t *data, size_t length)
{
    return qemu_file_write((qemu_file_t *)context, address, data, length);
}

static uint8_t hex_digit(uint8_t nibble)
{
    return nibble < 10u ? (uint8_t)((uint8_t)'0' + nibble)
                        : (uint8_t)((uint8_t)'A' + nibble - 10u);
}

static void send_memory_status(void)
{
    char line[160];
    size_t largest_free;
    unsigned free_fragments, allocations;
    uint32_t failures;
    pool_measure(&largest_free, &free_fragments, &allocations, &failures);
    (void)snprintf(line, sizeof(line),
        "D991|1|MEM|%lu|%lu|%lu|%u|%u|%lu|%u|%lu\n",
        (unsigned long)app_pool_used, (unsigned long)app_pool_peak,
        (unsigned long)APP_POOL_SIZE, allocations, eeprom_present ? 1u : 0u,
        (unsigned long)largest_free, free_fragments, (unsigned long)failures);
    qemu_console_write(line);
}

static void update_stack_watermarks(void)
{
    TaskHandle_t handles[4] = {control_handle, ui_handle, vm_handle, storage_handle};
    uint8_t index;
    char line[128];
    for (index = 0u; index < 4u; ++index) {
        UBaseType_t value = uxTaskGetStackHighWaterMark(handles[index]);
        if (value < stack_min_free[index]) stack_min_free[index] = value;
    }
    (void)snprintf(line, sizeof(line), "D991|1|STACK|%lu|%lu|%lu|%lu\n",
                   (unsigned long)stack_min_free[0], (unsigned long)stack_min_free[1],
                   (unsigned long)stack_min_free[2], (unsigned long)stack_min_free[3]);
    qemu_console_write(line);
}

static void send_snapshot(void)
{
    char header[96];
    uint8_t encoded[64];
    size_t index = 0u;
    ++frame_sequence;
    (void)snprintf(header, sizeof(header), "D991|1|FRAME|%lu|",
                   (unsigned long)frame_sequence);
    qemu_console_write(header);
    while (index < sizeof(lcd.framebuffer)) {
        size_t count = sizeof(lcd.framebuffer) - index;
        size_t byte;
        if (count > sizeof(encoded) / 2u) count = sizeof(encoded) / 2u;
        for (byte = 0u; byte < count; ++byte) {
            uint8_t value = lcd.framebuffer[index + byte];
            encoded[byte * 2u] = hex_digit((uint8_t)(value >> 4u));
            encoded[byte * 2u + 1u] = hex_digit((uint8_t)(value & 0x0fu));
        }
        qemu_console_write_bytes(encoded, count * 2u);
        index += count;
    }
    qemu_console_write("\n");
    (void)snprintf(header, sizeof(header), "D991|1|STATE|%lu|%u|%u|%u|%u\n",
                   (unsigned long)frame_sequence,
                   ui.display_enabled ? 1u : 0u, ui.shift ? 1u : 0u,
                   ui.alpha ? 1u : 0u, powered_off ? 1u : 0u);
    qemu_console_write(header);
    (void)snprintf(header, sizeof(header), "D991|1|UI|%lu|%u|%u|%u|%u|",
                   (unsigned long)frame_sequence, (unsigned)ui.screen,
                   (unsigned)ui.app, (unsigned)ui.base, ui.result_valid ? 1u : 0u);
    qemu_console_write(header);
    {
        const char *fields[2] = {ui.expression, ui.result};
        uint8_t field;
        for (field = 0u; field < 2u; ++field) {
            const uint8_t *text = (const uint8_t *)fields[field];
            size_t length = strlen(fields[field]);
            size_t byte;
            for (byte = 0u; byte < length; ++byte) {
                uint8_t pair[2] = {hex_digit((uint8_t)(text[byte] >> 4u)),
                                   hex_digit((uint8_t)(text[byte] & 0x0fu))};
                qemu_console_write_bytes(pair, sizeof(pair));
            }
            qemu_console_write(field == 0u ? "|" : "\n");
        }
    }
}

static void render(void)
{
    calculator_ui_render_with_font(&lcd, &ui, calculator_ui_builtin_zh_font());
    send_snapshot();
}

static bool qemu_extension_name(void *context, uint32_t index, char *name,
                                size_t capacity)
{
    d991_program_registry_t *registry = context;
    if (registry == NULL || name == NULL || capacity == 0u ||
        index >= registry->count || registry->program[index].display_name[0] == '\0') {
        return false;
    }
    strncpy(name, registry->program[index].display_name, capacity - 1u);
    name[capacity - 1u] = '\0';
    return true;
}

static void post_text(const char *text, bool error)
{
    ui_event_t event;
    memset(&event, 0, sizeof(event));
    event.kind = UI_EVENT_VM_TEXT;
    event.payload.vm.error = error;
    if (text != NULL) strncpy(event.payload.vm.text, text, sizeof(event.payload.vm.text) - 1u);
    (void)xQueueSend(ui_queue, &event, portMAX_DELAY);
}

static uint32_t next_generation(void)
{
    uint32_t value;
    taskENTER_CRITICAL();
    value = ++extension_generation;
    if (value == 0u) value = ++extension_generation;
    taskEXIT_CRITICAL();
    return value;
}

static void release_runtime(void)
{
    d991_program_runtime_release(&runtime);
    runtime_active = false;
}

static void wait_for_runtime_idle(void)
{
    while (runtime_active) vTaskDelay(pdMS_TO_TICKS(10u));
}

static bool vm_should_stop(void *context)
{
    return context == NULL || *(const uint32_t *)context != extension_generation;
}

static d991_program_vm_status_t vm_system(void *context, d991_program_vm_t *vm, uint8_t call)
{
    if (vm == NULL || vm_should_stop(context)) return D991_VM_CANCELLED;
    if (call == D991_VM_SYSTEM_CALC_EVAL && vm->stack_count != 0u) {
        char text[24];
        (void)snprintf(text, sizeof(text), "%ld", (long)vm->stack[vm->stack_count - 1u]);
        post_text(text, false);
        return D991_VM_OK;
    }
    if (call == D991_VM_SYSTEM_DRAW_TEXT && vm->stack_count >= 2u) {
        uint32_t length = (uint32_t)vm->stack[--vm->stack_count];
        uint32_t address = (uint32_t)vm->stack[--vm->stack_count];
        char text[CALCULATOR_UI_RESULT_CAPACITY];
        if (length == 0u || length >= sizeof(text) || address > D991_PROGRAM_VM_RAM_SIZE ||
            length > D991_PROGRAM_VM_RAM_SIZE - address) return D991_VM_ERROR_FORMAT;
        memcpy(text, vm->ram + address, length);
        text[length] = '\0';
        post_text(text, false);
        return D991_VM_OK;
    }
    if (call == D991_VM_SYSTEM_KV_GET || call == D991_VM_SYSTEM_KV_SET) {
        uint32_t length, address, key;
        calc_storage_status_t result = CALC_STORAGE_ERROR_IO;
        size_t loaded = 0u;
        int32_t return_value = -1;
        if (vm->stack_count < 3u) return D991_VM_ERROR_STACK;
        length = (uint32_t)vm->stack[--vm->stack_count];
        address = (uint32_t)vm->stack[--vm->stack_count];
        key = (uint32_t)vm->stack[--vm->stack_count];
        if (key >= CALC_STORAGE_KV_KEY_COUNT || length > CALC_STORAGE_KV_VALUE_CAPACITY ||
            address > D991_PROGRAM_VM_RAM_SIZE || length > D991_PROGRAM_VM_RAM_SIZE - address) {
            return D991_VM_ERROR_FORMAT;
        }
        (void)xSemaphoreTake(storage_mutex, portMAX_DELAY);
        if (eeprom_present) {
            if (call == D991_VM_SYSTEM_KV_GET) {
                result = calculator_storage_kv_get(&storage, vm->package.program_id,
                    (uint8_t)key, vm->ram + address, length, &loaded);
                if (result == CALC_STORAGE_OK) return_value = (int32_t)loaded;
            } else {
                result = calculator_storage_kv_set_named(&storage, vm->package.program_id,
                    vm->package.display_name, (uint8_t)key, vm->ram + address, length);
                if (result == CALC_STORAGE_OK) return_value = 1;
            }
            if (result == CALC_STORAGE_ERROR_IO) eeprom_present = false;
        }
        (void)xSemaphoreGive(storage_mutex);
        vm->stack[vm->stack_count++] = return_value;
        return D991_VM_OK;
    }
    return D991_VM_ERROR_PERMISSION;
}

static void scan_program_manifest(void)
{
    qemu_file_t manifest;
    char *contents;
    d991_program_package_t *program_storage;
    uint32_t offset = 0u;
    uint32_t manifest_size;
    if (!qemu_file_open(&manifest, "tf_card/qemu_manifest.txt", false)) {
        qemu_console_log("INFO", "tf", "scan", "card_or_manifest_absent");
        return;
    }
    if (manifest.size == 0u || manifest.size > 2048u) {
        qemu_file_close(&manifest);
        qemu_console_log("ERROR", "tf", "manifest", "invalid_size");
        return;
    }
    manifest_size = manifest.size;
    programs = pool_allocate(NULL, sizeof(*programs));
    if (programs == NULL) {
        qemu_file_close(&manifest);
        qemu_console_log("ERROR", "tf", "registry", "out_of_memory");
        return;
    }
    program_storage = pool_allocate(NULL,
                                    D991_PROGRAM_MAX_COUNT * sizeof(*program_storage));
    if (program_storage == NULL ||
        !d991_program_registry_init(programs, program_storage, D991_PROGRAM_MAX_COUNT)) {
        if (program_storage != NULL) {
            pool_release(NULL, program_storage,
                         D991_PROGRAM_MAX_COUNT * sizeof(*program_storage));
        }
        pool_release(NULL, programs, sizeof(*programs));
        programs = NULL;
        qemu_file_close(&manifest);
        qemu_console_log("ERROR", "tf", "registry", "out_of_memory");
        return;
    }
    contents = pool_allocate(NULL, manifest_size + 1u);
    if (contents == NULL || !qemu_file_read(&manifest, 0u, contents, manifest.size)) {
        if (contents != NULL) pool_release(NULL, contents, manifest_size + 1u);
        pool_release(NULL, program_storage,
                     D991_PROGRAM_MAX_COUNT * sizeof(*program_storage));
        pool_release(NULL, programs, sizeof(*programs));
        programs = NULL;
        qemu_file_close(&manifest);
        qemu_console_log("ERROR", "tf", "manifest", "read_failed");
        return;
    }
    contents[manifest_size] = '\0';
    qemu_file_close(&manifest);
    while (offset < manifest_size) {
        char *path = contents + offset;
        char *end = path;
        char *next;
        qemu_file_t file;
        d991_program_package_t package;
        d991_program_package_reader_t reader;
        while ((uint32_t)(end - contents) < manifest_size && *end != '\r' && *end != '\n') ++end;
        next = end;
        while ((uint32_t)(next - contents) < manifest_size && (*next == '\r' || *next == '\n')) ++next;
        *end = '\0';
        offset = (uint32_t)(next - contents);
        if (*path == '\0' || strlen(path) >= sizeof(package.source_path)) continue;
        if (!qemu_file_open(&file, path, false)) { ++programs->rejected; continue; }
        reader.context = &file;
        reader.size = file.size;
        reader.read = file_reader;
        if (d991_program_package_open(&package, &reader) == D991_PROGRAM_PACKAGE_OK) {
            strcpy(package.source_path, path);
            (void)d991_program_registry_add(programs, &package);
        } else {
            ++programs->rejected;
        }
        qemu_file_close(&file);
    }
    d991_program_registry_sort(programs);
    pool_release(NULL, contents, manifest_size + 1u);
    {
        char detail[64];
        uint8_t accepted = programs->count;
        uint8_t rejected = programs->rejected;
        (void)snprintf(detail, sizeof(detail), "accepted=%u,rejected=%u",
                       accepted, rejected);
        qemu_console_log("INFO", "tf", "scan_complete", detail);
        if (accepted == 0u) {
            pool_release(NULL, program_storage,
                         D991_PROGRAM_MAX_COUNT * sizeof(*program_storage));
            pool_release(NULL, programs, sizeof(*programs));
            programs = NULL;
        }
    }
}

static void open_eeprom(void)
{
    const calc_storage_allocator_t allocator = {NULL, pool_allocate, pool_release};
    calculator_storage_init(&storage, NULL, &allocator);
    if (!qemu_file_open(&eeprom, "tf_card/at24c256.bin", true) ||
        eeprom.size != QEMU_EEPROM_SIZE) {
        qemu_file_close(&eeprom);
        qemu_console_log("INFO", "storage", "probe", "eeprom_absent");
        return;
    }
    storage_backend.context = &eeprom;
    storage_backend.size = QEMU_EEPROM_SIZE;
    storage_backend.read = eeprom_read;
    storage_backend.write = eeprom_write;
    calculator_storage_init(&storage, &storage_backend, &allocator);
    eeprom_present = true;
    (void)calculator_storage_load(&storage, &controller.engine);
    qemu_console_log("INFO", "storage", "probe", "eeprom_present");
}

static void post_storage_status(const char *message)
{
    calc_storage_info_t info;
    calc_storage_program_info_t listed[CALCULATOR_UI_STORAGE_PROGRAM_CAPACITY];
    size_t count = 0u, index;
    ui_event_t event;
    storage_snapshot_t snapshot;
    memset(&event, 0, sizeof(event));
    memset(&snapshot, 0, sizeof(snapshot));
    snapshot.present = eeprom_present;
    if (eeprom_present && calculator_storage_inspect(&storage, &info) == CALC_STORAGE_OK) {
        snapshot.calculator_data = info.calculator_data;
        snapshot.extension_data = info.extension_data;
    }
    if (eeprom_present && calculator_storage_kv_list(&storage, listed,
            CALCULATOR_UI_STORAGE_PROGRAM_CAPACITY, &count) == CALC_STORAGE_OK) {
        snapshot.count = (uint8_t)count;
        for (index = 0u; index < count; ++index) {
            snapshot.program_ids[index] = listed[index].program_id;
            snapshot.program_bytes[index] = listed[index].data_bytes;
            strncpy(snapshot.names[index], listed[index].name,
                    sizeof(snapshot.names[index]) - 1u);
        }
    }
    if (message != NULL) strncpy(snapshot.message, message, sizeof(snapshot.message) - 1u);
    taskENTER_CRITICAL();
    storage_snapshot = snapshot;
    taskEXIT_CRITICAL();
    event.kind = UI_EVENT_STORAGE_STATUS;
    (void)xQueueSend(ui_queue, &event, portMAX_DELAY);
}

static void handle_ui_action(calculator_ui_action_t action)
{
    storage_event_t storage_event = {STORAGE_EVENT_DEFERRED_SAVE, 0u};
    if (action == CALCULATOR_UI_ACTION_POWER_OFF) {
        vm_event_t release = {VM_EVENT_RELEASE, 0u, next_generation()};
        powered_off = true;
        (void)d991_lcd_set_display_enabled(&lcd, false);
        (void)xQueueSend(vm_queue, &release, portMAX_DELAY);
    } else if (action == CALCULATOR_UI_ACTION_RESET) {
        vm_event_t release = {VM_EVENT_RELEASE, 0u, next_generation()};
        (void)xQueueSend(vm_queue, &release, portMAX_DELAY);
    } else if (action == CALCULATOR_UI_ACTION_APP_CHANGED) {
        vm_event_t change;
        change.generation = next_generation();
        change.program_index = (uint8_t)(ui.app - CALCULATOR_UI_BUILTIN_APP_COUNT);
        change.kind = ui.app >= CALCULATOR_UI_BUILTIN_APP_COUNT ? VM_EVENT_LOAD : VM_EVENT_RELEASE;
        (void)xQueueSend(vm_queue, &change, portMAX_DELAY);
        if (change.kind == VM_EVENT_LOAD) calculator_ui_set_result(&ui, "Loading extension");
    } else if (action == CALCULATOR_UI_ACTION_STORAGE_REFRESH) {
        storage_event.kind = STORAGE_EVENT_REFRESH;
        (void)xQueueSend(storage_queue, &storage_event, portMAX_DELAY);
    } else if (action == CALCULATOR_UI_ACTION_STORAGE_CLEAR_CALCULATOR) {
        calculator_engine_init(&controller.engine);
        storage_event.kind = STORAGE_EVENT_CLEAR_CALCULATOR;
        (void)xQueueSend(storage_queue, &storage_event, portMAX_DELAY);
    } else if (action == CALCULATOR_UI_ACTION_STORAGE_CLEAR_EXTENSIONS) {
        storage_event.kind = STORAGE_EVENT_CLEAR_EXTENSIONS;
        (void)xQueueSend(storage_queue, &storage_event, portMAX_DELAY);
    } else if (action == CALCULATOR_UI_ACTION_STORAGE_CLEAR_ALL) {
        calculator_engine_init(&controller.engine);
        storage_event.kind = STORAGE_EVENT_CLEAR_ALL;
        (void)xQueueSend(storage_queue, &storage_event, portMAX_DELAY);
    } else if (action == CALCULATOR_UI_ACTION_STORAGE_CLEAR_PROGRAM) {
        storage_event.kind = STORAGE_EVENT_CLEAR_PROGRAM;
        storage_event.program_id = calculator_ui_selected_storage_program(&ui);
        (void)xQueueSend(storage_queue, &storage_event, portMAX_DELAY);
    } else if (action != CALCULATOR_UI_ACTION_STORAGE_PROGRAMS) {
        (void)xQueueSend(storage_queue, &storage_event, 0u);
    }
}

static void ui_task(void *argument)
{
    TickType_t cursor_tick = xTaskGetTickCount() + pdMS_TO_TICKS(500u);
    TickType_t audit_tick = xTaskGetTickCount() + pdMS_TO_TICKS(1000u);
    bool cursor = true;
    static ui_event_t event;
    uint8_t index;
    (void)argument;
    (void)calculator_ui_set_extension_provider(
        &ui, programs == NULL ? 0u : (uint32_t)programs->count,
        qemu_extension_name, programs);
    render();
    for (;;) {
        if (xQueueReceive(ui_queue, &event, pdMS_TO_TICKS(25u)) == pdPASS) {
            if (event.kind == UI_EVENT_RESET) {
                qemu_console_log("INFO", "control", "reset", "nvic_system_reset");
                (void)xSemaphoreTake(storage_mutex, portMAX_DELAY);
                qemu_file_close(&eeprom);
                (void)xSemaphoreGive(storage_mutex);
                NVIC_SystemReset();
            } else if (!powered_off && event.kind == UI_EVENT_KEY) {
                if (calculator_ui_handle_matrix_key(&ui, event.payload.key.row,
                                                    event.payload.key.column)) {
                    calculator_ui_set_cursor_visible(&ui, true);
                    handle_ui_action(calculator_controller_process(&controller));
                }
            } else if (event.kind == UI_EVENT_CURSOR) {
                calculator_ui_set_cursor_visible(&ui, event.payload.key.row != 0u);
            } else if (event.kind == UI_EVENT_VM_TEXT) {
                if (event.payload.vm.error) calculator_ui_set_error(&ui, event.payload.vm.text);
                else calculator_ui_set_result(&ui, event.payload.vm.text);
            } else if (event.kind == UI_EVENT_STORAGE_STATUS) {
                const char *stored_names[CALCULATOR_UI_STORAGE_PROGRAM_CAPACITY];
                calculator_ui_set_storage_status(&ui, storage_snapshot.present,
                    storage_snapshot.calculator_data, storage_snapshot.extension_data,
                    storage_snapshot.message);
                for (index = 0u; index < storage_snapshot.count; ++index) {
                    stored_names[index] = storage_snapshot.names[index];
                }
                (void)calculator_ui_set_storage_programs(&ui, storage_snapshot.program_ids,
                    storage_snapshot.program_bytes, stored_names, storage_snapshot.count);
            }
            render();
        }
        if (!powered_off && (int32_t)(xTaskGetTickCount() - cursor_tick) >= 0) {
            cursor_tick += pdMS_TO_TICKS(500u);
            cursor = !cursor;
            calculator_ui_set_cursor_visible(&ui, cursor);
            render();
        }
        if ((int32_t)(xTaskGetTickCount() - audit_tick) >= 0) {
            audit_tick += pdMS_TO_TICKS(1000u);
            update_stack_watermarks();
            send_memory_status();
        }
    }
}

static void vm_task(void *argument)
{
    (void)argument;
    for (;;) {
        vm_event_t request;
        d991_program_package_t package;
        qemu_file_t source;
        d991_program_package_reader_t reader;
        d991_program_vm_status_t status;
        if (xQueueReceive(vm_queue, &request, portMAX_DELAY) != pdPASS) continue;
        if (request.generation != extension_generation) continue;
        release_runtime();
        if (request.kind == VM_EVENT_RELEASE) continue;
        if (request.kind == VM_EVENT_MEMORY_TEST) {
            if (d991_program_runtime_acquire(&runtime, QEMU_VM_CODE_MAX)) {
                runtime_active = true;
                release_runtime();
                post_text("Memory test OK", false);
            } else {
                post_text("Memory test failed", true);
            }
            continue;
        }
        taskENTER_CRITICAL();
        if (programs == NULL || request.program_index >= programs->count) {
            taskEXIT_CRITICAL();
            post_text("Extension unavailable", true);
            continue;
        }
        package = programs->program[request.program_index];
        taskEXIT_CRITICAL();
        if (package.code_length > QEMU_VM_CODE_MAX ||
            !d991_program_runtime_acquire(&runtime, package.code_length)) {
            post_text("Extension memory exhausted", true);
            continue;
        }
        runtime_active = true;
        if (!qemu_file_open(&source, package.source_path, false) ||
            !qemu_file_read(&source, package.code_offset, runtime.code, package.code_length)) {
            qemu_file_close(&source);
            release_runtime();
            post_text("Extension read failed", true);
            continue;
        }
        qemu_file_close(&source);
        package.code_offset = 0u;
        reader.context = &runtime;
        reader.size = package.code_length;
        reader.read = runtime_reader;
        status = d991_program_vm_start(runtime.vm, &package, &reader,
                                       vm_system, &request.generation);
        if (status == D991_VM_OK) {
            status = d991_program_vm_run_controlled(runtime.vm, 0u,
                                                    vm_should_stop, &request.generation);
        }
        release_runtime();
        if (!vm_should_stop(&request.generation) && status != D991_VM_HALTED &&
            status != D991_VM_CANCELLED) post_text(d991_program_vm_status_text(status), true);
    }
}

static void storage_task(void *argument)
{
    (void)argument;
    for (;;) {
        storage_event_t request;
        bool needs_full_save;
        if (xQueueReceive(storage_queue, &request, portMAX_DELAY) != pdPASS) continue;
        if (request.kind == STORAGE_EVENT_DEFERRED_SAVE) vTaskDelay(pdMS_TO_TICKS(2000u));
retry_request:
        needs_full_save = request.kind == STORAGE_EVENT_DEFERRED_SAVE ||
                          request.kind == STORAGE_EVENT_CLEAR_CALCULATOR ||
                          request.kind == STORAGE_EVENT_CLEAR_ALL;
        if (needs_full_save) wait_for_runtime_idle();
        (void)xSemaphoreTake(storage_mutex, portMAX_DELAY);
        if (request.kind == STORAGE_EVENT_REFRESH) {
            post_storage_status(NULL);
        } else if (request.kind == STORAGE_EVENT_CLEAR_PROGRAM) {
            bool ok = eeprom_present && calculator_storage_kv_erase_program(
                &storage, request.program_id) == CALC_STORAGE_OK;
            post_storage_status(ok ? "Operation complete" : "Storage error");
        } else if (request.kind == STORAGE_EVENT_CLEAR_CALCULATOR ||
                   request.kind == STORAGE_EVENT_CLEAR_EXTENSIONS ||
                   request.kind == STORAGE_EVENT_CLEAR_ALL) {
            calc_storage_erase_scope_t scope = request.kind == STORAGE_EVENT_CLEAR_CALCULATOR ?
                CALC_STORAGE_ERASE_CALCULATOR : request.kind == STORAGE_EVENT_CLEAR_EXTENSIONS ?
                CALC_STORAGE_ERASE_EXTENSIONS : CALC_STORAGE_ERASE_ALL;
            bool ok = eeprom_present && calculator_storage_erase(&storage, scope) == CALC_STORAGE_OK;
            if (ok && scope != CALC_STORAGE_ERASE_EXTENSIONS) {
                calc_storage_status_t save_status = calculator_storage_save(&storage, &controller.engine);
                ok = save_status == CALC_STORAGE_OK;
                if (save_status == CALC_STORAGE_ERROR_MEMORY) {
                    (void)xSemaphoreGive(storage_mutex);
                    vTaskDelay(pdMS_TO_TICKS(10u));
                    goto retry_request;
                }
            }
            post_storage_status(ok ? "Operation complete" : "Storage error");
        } else if (eeprom_present) {
            calc_storage_status_t save_status = calculator_storage_save(&storage, &controller.engine);
            if (save_status == CALC_STORAGE_ERROR_MEMORY) {
                (void)xSemaphoreGive(storage_mutex);
                vTaskDelay(pdMS_TO_TICKS(10u));
                goto retry_request;
            }
            if (save_status != CALC_STORAGE_OK) {
                eeprom_present = false;
                qemu_console_log("ERROR", "storage", "write", "backend_disabled");
            }
        }
        (void)xSemaphoreGive(storage_mutex);
    }
}

static bool parse_uint(const char **cursor, unsigned *value)
{
    unsigned parsed = 0u;
    bool any = false;
    while (**cursor >= '0' && **cursor <= '9') {
        any = true;
        parsed = parsed * 10u + (unsigned)(*(*cursor)++ - '0');
    }
    *value = parsed;
    return any;
}

static void send_ack(const char *command, bool ok, const char *detail)
{
    char line[160];
    (void)snprintf(line, sizeof(line), "D991|1|%s|%lu|%s|%s\n",
                   ok ? "ACK" : "ERROR", (unsigned long)++command_sequence,
                   command == NULL ? "UNKNOWN" : command,
                   detail == NULL ? "" : detail);
    qemu_console_write(line);
}

static void process_command(char *line)
{
    char *command = line;
    if (strncmp(command, "D991|1|CMD|", 11u) == 0) command += 11u;
    if (strncmp(command, "KEY|", 4u) == 0 || strncmp(command, "KEY ", 4u) == 0) {
        const char *cursor = command + 4u;
        unsigned row, column;
        ui_event_t event;
        if (!parse_uint(&cursor, &row) || (*cursor != '|' && *cursor != ' ') ||
            (++cursor, !parse_uint(&cursor, &column)) || row > 8u || column > 5u) {
            send_ack("KEY", false, "invalid_coordinate");
            return;
        }
        memset(&event, 0, sizeof(event));
        event.kind = UI_EVENT_KEY;
        event.payload.key.row = (uint8_t)row;
        event.payload.key.column = (uint8_t)column;
        if (xQueueSend(ui_queue, &event, 0u) != pdPASS) send_ack("KEY", false, "queue_full");
        else send_ack("KEY", true, "queued");
    } else if (strcmp(command, "RESET") == 0) {
        ui_event_t event = {0};
        event.kind = UI_EVENT_RESET;
        send_ack("RESET", true, "accepted");
        (void)xQueueSend(ui_queue, &event, portMAX_DELAY);
    } else if (strncmp(command, "CURSOR|", 7u) == 0 || strncmp(command, "CURSOR ", 7u) == 0) {
        ui_event_t event = {0};
        event.kind = UI_EVENT_CURSOR;
        event.payload.key.row = command[7] == '1' ? 1u : 0u;
        (void)xQueueSend(ui_queue, &event, 0u);
        send_ack("CURSOR", true, event.payload.key.row ? "visible" : "hidden");
    } else if (strcmp(command, "SNAP") == 0) {
        send_snapshot();
        send_ack("SNAP", true, "sent");
    } else if (strcmp(command, "STATUS") == 0) {
        update_stack_watermarks();
        send_memory_status();
        send_ack("STATUS", true, "sent");
    } else if (strncmp(command, "EXTENSION|", 10u) == 0 ||
               strncmp(command, "EXTENSION ", 10u) == 0) {
        const char *cursor = command + 10u;
        unsigned program_index;
        vm_event_t event;
        if (!parse_uint(&cursor, &program_index) || *cursor != '\0' ||
            programs == NULL || program_index >= programs->count) {
            send_ack("EXTENSION", false, "invalid_index");
        } else {
            memset(&event, 0, sizeof(event));
            event.kind = VM_EVENT_LOAD;
            event.program_index = (uint8_t)program_index;
            event.generation = next_generation();
            if (xQueueSend(vm_queue, &event, 0u) == pdPASS) {
                send_ack("EXTENSION", true, "queued");
            } else {
                send_ack("EXTENSION", false, "queue_full");
            }
        }
    } else if (strcmp(command, "MEMTEST|MAX_VM") == 0) {
        vm_event_t event;
        memset(&event, 0, sizeof(event));
        event.kind = VM_EVENT_MEMORY_TEST;
        event.generation = next_generation();
        if (xQueueSend(vm_queue, &event, 0u) == pdPASS) {
            send_ack("MEMTEST", true, "queued");
        } else {
            send_ack("MEMTEST", false, "queue_full");
        }
    } else if (strncmp(command, "LOG|", 4u) == 0 || strncmp(command, "LOG ", 4u) == 0) {
        if (command[4] >= '0' && command[4] <= '4') {
            qemu_console_set_log_level((uint8_t)(command[4] - '0'));
        }
        send_ack("LOG", true, "updated");
    } else if (strcmp(command, "FAULT|ASSERT") == 0) {
        send_ack("FAULT", true, "assert_injected");
        vApplicationAssertFailed("injected", 1);
    } else if (strcmp(command, "FAULT|USAGE") == 0) {
        send_ack("FAULT", true, "usage_fault_injected");
        __asm volatile("udf #0");
    } else if (strcmp(command, "FAULT|EEPROM_OFF") == 0) {
        eeprom_present = false;
        qemu_file_close(&eeprom);
        send_ack("FAULT", true, "eeprom_disabled");
    } else if (strcmp(command, "FAULT|OOM") == 0) {
        void *memory = pool_allocate(NULL, APP_POOL_SIZE + 1u);
        send_ack("FAULT", memory == NULL, memory == NULL ? "oom_observed" : "oom_failed");
    } else if (strcmp(command, "QUIT") == 0) {
        send_ack("QUIT", true, "shutdown");
        for (;;) __WFI();
    } else {
        send_ack(command, false, "unknown_command");
    }
}

static void control_task(void *argument)
{
    char line[COMMAND_LINE_SIZE];
    size_t length = 0u;
    (void)argument;
    qemu_console_write("D991|1|READY|qemu-cortex-m4|olimex-stm32-h405\n");
    for (;;) {
        uint8_t value;
        bool received = false;
        while (qemu_console_read_byte(&value)) {
            received = true;
            if (value == '\n' || value == '\r') {
                if (length != 0u) {
                    line[length] = '\0';
                    process_command(line);
                    length = 0u;
                }
            } else if (value >= 0x20u && value < 0x7fu) {
                if (length + 1u < sizeof(line)) line[length++] = (char)value;
                else {
                    length = 0u;
                    send_ack("PARSE", false, "line_too_long");
                }
            }
        }
        if (!received) vTaskDelay(pdMS_TO_TICKS(1u));
    }
}

int main(void)
{
    d991_lcd_bus_t bus = {NULL, null_write, null_read, null_bool, null_bool, null_bool,
                          null_bool, null_bool, null_bool, null_delay, null_bus_delay};
    const d991_runtime_allocator_t runtime_allocator = {NULL, pool_allocate, pool_release};
    SystemCoreClock = 168000000u;
    qemu_console_init();
    qemu_console_log("INFO", "boot", "start", "D991_QEMU_1");
    if (d991_lcd_create(&lcd, &bus) != D991_LCD_OK) vApplicationAssertFailed("lcd", 1);
    calculator_ui_init(&ui);
    calculator_controller_init(&controller, &ui);
    if (!d991_program_runtime_create(&runtime, &runtime_allocator)) {
        vApplicationAssertFailed("runtime", 1);
    }
    scan_program_manifest();
    open_eeprom();
    calculator_ui_set_storage_status(&ui, eeprom_present,
        eeprom_present && storage.next_generation != 0u, false, NULL);
    ui_queue = xQueueCreateStatic(8u, sizeof(ui_event_t), ui_queue_storage, &ui_queue_buffer);
    vm_queue = xQueueCreateStatic(4u, sizeof(vm_event_t), vm_queue_storage, &vm_queue_buffer);
    storage_queue = xQueueCreateStatic(4u, sizeof(storage_event_t),
                                       storage_queue_storage, &storage_queue_buffer);
    storage_mutex = xSemaphoreCreateMutexStatic(&storage_mutex_buffer);
    control_handle = xTaskCreateStatic(control_task, "control", 320u, NULL, 5u,
                                        control_stack, &control_tcb);
    ui_handle = xTaskCreateStatic(ui_task, "ui", 2048u, NULL, 4u, ui_stack, &ui_tcb);
    vm_handle = xTaskCreateStatic(vm_task, "vm", 384u, NULL, 3u, vm_stack, &vm_tcb);
    storage_handle = xTaskCreateStatic(storage_task, "storage", 192u, NULL, 1u,
                                       storage_stack, &storage_tcb);
    if (ui_queue == NULL || vm_queue == NULL || storage_queue == NULL ||
        storage_mutex == NULL || control_handle == NULL || ui_handle == NULL ||
        vm_handle == NULL || storage_handle == NULL) vApplicationAssertFailed("rtos", 1);
    stack_min_free[0] = 320u;
    stack_min_free[1] = 2048u;
    stack_min_free[2] = 384u;
    stack_min_free[3] = 192u;
    vTaskStartScheduler();
    vApplicationAssertFailed("scheduler", 1);
    return 1;
}

void vApplicationGetIdleTaskMemory(StaticTask_t **tcb, StackType_t **stack, uint32_t *size)
{
    *tcb = &idle_tcb;
    *stack = idle_stack;
    *size = configMINIMAL_STACK_SIZE;
}

void vApplicationStackOverflowHook(TaskHandle_t task, char *name)
{
    (void)task;
    qemu_console_log("FATAL", name, "stack_overflow", "freertos_hook");
    __disable_irq();
    for (;;) __WFI();
}

void vApplicationAssertFailed(const char *file, int line)
{
    char details[160];
    (void)snprintf(details, sizeof(details), "file=%s,line=%d", file == NULL ? "?" : file, line);
    qemu_console_log("FATAL", "kernel", "assert", details);
    __disable_irq();
    for (;;) __WFI();
}

#include "../calculator_engine.h"
#include "../calculator_storage.h"
#include "../calculator_storage_24cxx.h"
#include "../d991_program_package.h"
#include "../d991_program_registry.h"
#include "../d991_program_vm.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int near(double a, double b, double tolerance)
{
    return fabs(a - b) <= tolerance * (1.0 + fabs(b));
}

typedef struct {
    uint8_t bytes[32768u];
    bool fail_read;
    bool fail_write;
    uint32_t read_calls;
    uint32_t read_bytes;
} memory_storage_t;

typedef struct {
    size_t active_bytes;
    size_t peak_bytes;
    uint32_t allocations;
    uint32_t releases;
    bool released_zeroed;
    bool fail_allocate;
} scratch_tracker_t;

static void *scratch_allocate(void *context, size_t size)
{
    scratch_tracker_t *tracker = context;
    if (tracker->fail_allocate) return NULL;
    uint8_t *memory = malloc(size);
    if (memory == NULL) return NULL;
    memset(memory, 0xa5, size);
    tracker->active_bytes += size;
    if (tracker->active_bytes > tracker->peak_bytes) tracker->peak_bytes = tracker->active_bytes;
    ++tracker->allocations;
    return memory;
}

static void scratch_release(void *context, void *memory, size_t size)
{
    scratch_tracker_t *tracker = context;
    size_t index;
    for (index = 0u; index < size; ++index) {
        if (((const uint8_t *)memory)[index] != 0u) tracker->released_zeroed = false;
    }
    assert(tracker->active_bytes >= size);
    tracker->active_bytes -= size;
    ++tracker->releases;
    free(memory);
}

static bool memory_storage_read(void *context, uint32_t address, uint8_t *data, size_t length)
{
    memory_storage_t *memory = context;
    if (memory->fail_read) return false;
    if ((size_t)address + length > sizeof(memory->bytes)) return false;
    ++memory->read_calls;
    memory->read_bytes += (uint32_t)length;
    memcpy(data, memory->bytes + address, length);
    return true;
}

static bool memory_storage_write(void *context, uint32_t address, const uint8_t *data, size_t length)
{
    memory_storage_t *memory = context;
    if (memory->fail_write) return false;
    if ((size_t)address + length > sizeof(memory->bytes)) return false;
    memcpy(memory->bytes + address, data, length);
    return true;
}

typedef struct {
    uint32_t calls;
    uint32_t stop_after;
} vm_stop_context_t;

static bool stop_vm_after_calls(void *context)
{
    vm_stop_context_t *stop = context;
    return ++stop->calls >= stop->stop_after;
}

static void test_persistent_storage(void)
{
    memory_storage_t memory;
    calc_storage_backend_t backend;
    calc_storage_allocator_t allocator;
    calculator_storage_t storage;
    calculator_storage_t absent_storage;
    scratch_tracker_t tracker = {0u, 0u, 0u, 0u, true, false};
    calculator_engine_t source;
    calculator_engine_t loaded;
    calc_storage_info_t info;
    calc_storage_program_info_t programs[CALC_STORAGE_KV_PROGRAM_SLOTS];
    static const uint8_t kv_value[] = {1u, 2u, 3u, 4u};
    uint8_t kv_loaded[8];
    size_t kv_length;
    size_t program_count;
    const double values[] = {1.0, 2.0, 3.0, 4.0};
    memset(&memory, 0xff, sizeof(memory));
    memory.fail_read = false;
    memory.fail_write = false;
    backend.context = &memory; backend.size = sizeof(memory.bytes);
    backend.read = memory_storage_read; backend.write = memory_storage_write;
    allocator.context = &tracker;
    allocator.allocate = scratch_allocate;
    allocator.release = scratch_release;
    calculator_engine_init(&source);
    calculator_storage_init(&absent_storage, NULL, &allocator);
    assert(calculator_storage_save(&absent_storage, &source) == CALC_STORAGE_ERROR_ARGUMENT);
    assert(tracker.allocations == 0u && tracker.active_bytes == 0u);
    calculator_storage_init(&storage, &backend, &allocator);
    source.angle = CALC_ANGLE_RAD; source.variable[0] = 12.5;
    assert(calculator_matrix_set(&source.matrix[0], 2u, 2u, values) == CALC_OK);
    source.matrix_ans = source.matrix[0];
    assert(calculator_storage_save(&storage, &source) == CALC_STORAGE_OK);
    calculator_engine_init(&loaded);
    assert(calculator_storage_load(&storage, &loaded) == CALC_STORAGE_OK);
    assert(loaded.angle == CALC_ANGLE_RAD && near(loaded.variable[0], 12.5, 1e-12));
    assert(loaded.matrix[0].rows == 2u && near(loaded.matrix[0].value[1][1], 4.0, 1e-12));
    source.variable[0] = 99.0;
    assert(calculator_storage_save(&storage, &source) == CALC_STORAGE_OK);
    memory.bytes[CALC_STORAGE_HEADER_SIZE + 5u] ^= 0x5au;
    assert(calculator_storage_load(&storage, &loaded) == CALC_STORAGE_OK);
    assert(near(loaded.variable[0], 12.5, 1e-12));
    assert(calculator_storage_inspect(&storage, &info) == CALC_STORAGE_OK);
    assert(info.available && info.calculator_data && !info.extension_data);
    memory.bytes[CALC_STORAGE_EXTENSION_BASE + 17u] = 0x5au;
    assert(calculator_storage_inspect(&storage, &info) == CALC_STORAGE_OK);
    assert(info.extension_data);
    assert(calculator_storage_erase(&storage, CALC_STORAGE_ERASE_EXTENSIONS) == CALC_STORAGE_OK);
    assert(calculator_storage_inspect(&storage, &info) == CALC_STORAGE_OK);
    assert(info.calculator_data && !info.extension_data);
    assert(calculator_storage_kv_set_named(&storage, 0x12345678u, "测试程序", 2u,
                                           kv_value, sizeof(kv_value)) == CALC_STORAGE_OK);
    assert(calculator_storage_kv_get(&storage, 0x12345678u, 2u,
                                     kv_loaded, sizeof(kv_loaded), &kv_length) == CALC_STORAGE_OK);
    assert(kv_length == sizeof(kv_value) && memcmp(kv_loaded, kv_value, kv_length) == 0);
    assert(calculator_storage_kv_get(&storage, 0x87654321u, 2u,
                                     kv_loaded, sizeof(kv_loaded), &kv_length) ==
           CALC_STORAGE_ERROR_NOT_FOUND);
    assert(calculator_storage_inspect(&storage, &info) == CALC_STORAGE_OK && info.extension_data);
    assert(calculator_storage_kv_list(&storage, programs,
                                     CALC_STORAGE_KV_PROGRAM_SLOTS,
                                     &program_count) == CALC_STORAGE_OK);
    assert(program_count == 1u && programs[0].program_id == 0x12345678u);
    assert(programs[0].key_count == 1u && programs[0].data_bytes == sizeof(kv_value));
    assert(strcmp(programs[0].name, "测试程序") == 0);
    assert(calculator_storage_kv_erase_program(&storage, 0x87654321u) ==
           CALC_STORAGE_ERROR_NOT_FOUND);
    assert(calculator_storage_kv_erase_program(&storage, 0x12345678u) == CALC_STORAGE_OK);
    assert(calculator_storage_kv_list(&storage, programs,
                                     CALC_STORAGE_KV_PROGRAM_SLOTS,
                                     &program_count) == CALC_STORAGE_OK && program_count == 0u);
    assert(calculator_storage_kv_get(&storage, 0x12345678u, 2u,
                                     kv_loaded, sizeof(kv_loaded), &kv_length) ==
           CALC_STORAGE_ERROR_NOT_FOUND);
    assert(calculator_storage_kv_set_named(&storage, 0x12345678u, "测试程序", 2u,
                                           kv_value, sizeof(kv_value)) == CALC_STORAGE_OK);
    assert(calculator_storage_erase(&storage, CALC_STORAGE_ERASE_CALCULATOR) == CALC_STORAGE_OK);
    assert(calculator_storage_inspect(&storage, &info) == CALC_STORAGE_OK);
    assert(!info.calculator_data && info.extension_data);
    assert(calculator_storage_erase(&storage, CALC_STORAGE_ERASE_EXTENSIONS) == CALC_STORAGE_OK);
    assert(calculator_storage_kv_get(&storage, 0x12345678u, 2u,
                                     kv_loaded, sizeof(kv_loaded), &kv_length) ==
           CALC_STORAGE_ERROR_NOT_FOUND);
    memory.fail_write = true;
    assert(calculator_storage_save(&storage, &source) == CALC_STORAGE_ERROR_IO);
    memory.fail_write = false;
    memory.fail_read = true;
    assert(calculator_storage_kv_get(&storage, 0x12345678u, 2u,
                                     kv_loaded, sizeof(kv_loaded), &kv_length) ==
           CALC_STORAGE_ERROR_IO);
    memory.fail_read = false;
    tracker.fail_allocate = true;
    assert(calculator_storage_save(&storage, &source) == CALC_STORAGE_ERROR_MEMORY);
    tracker.fail_allocate = false;
    assert(tracker.active_bytes == 0u);
    assert(tracker.allocations == tracker.releases);
    assert(tracker.released_zeroed);
    assert(tracker.peak_bytes == CALC_STORAGE_SLOT_SIZE);
}

/* Every backend read maps to one TF file open on the device, so the number
 * of read calls (not bytes) dominates the SHIFT+RESET storage rescan. Pin
 * the batching of load/inspect/kv_list against a counting backend. */
static void test_storage_read_batching(void)
{
    memory_storage_t memory;
    calc_storage_backend_t backend;
    calc_storage_allocator_t allocator;
    calculator_storage_t storage;
    scratch_tracker_t tracker = {0u, 0u, 0u, 0u, true, false};
    calculator_engine_t engine;
    calc_storage_info_t info;
    calc_storage_program_info_t programs[CALC_STORAGE_KV_PROGRAM_SLOTS];
    static const uint8_t kv_value[] = {9u, 8u, 7u};
    size_t program_count;
    const uint32_t extension_bytes =
        (uint32_t)sizeof(memory.bytes) - CALC_STORAGE_EXTENSION_BASE;
    memset(&memory, 0xff, sizeof(memory));
    memory.fail_read = false;
    memory.fail_write = false;
    memory.read_calls = 0u;
    memory.read_bytes = 0u;
    backend.context = &memory; backend.size = sizeof(memory.bytes);
    backend.read = memory_storage_read; backend.write = memory_storage_write;
    allocator.context = &tracker;
    allocator.allocate = scratch_allocate;
    allocator.release = scratch_release;
    calculator_engine_init(&engine);
    calculator_storage_init(&storage, &backend, &allocator);

    /* load: one read per dual-slot record, never page-split. */
    assert(calculator_storage_load(&storage, &engine) == CALC_STORAGE_ERROR_FORMAT);
    assert(memory.read_calls == 2u);
    assert(memory.read_bytes == CALC_STORAGE_REQUIRED_BYTES);

    /* inspect over a blank extension region: 512-byte scan chunks. */
    memory.read_calls = 0u;
    memory.read_bytes = 0u;
    assert(calculator_storage_inspect(&storage, &info) == CALC_STORAGE_OK);
    assert(!info.extension_data);
    assert(memory.read_calls == (extension_bytes + 511u) / 512u);
    assert(memory.read_bytes == extension_bytes);

    /* kv_list: exactly two full record reads per program slot. */
    assert(calculator_storage_kv_set_named(&storage, 0x00c0ffeeu, "BATCH", 0u,
                                           kv_value, sizeof(kv_value)) ==
           CALC_STORAGE_OK);
    memory.read_calls = 0u;
    memory.read_bytes = 0u;
    assert(calculator_storage_kv_list(&storage, programs,
                                     CALC_STORAGE_KV_PROGRAM_SLOTS,
                                     &program_count) == CALC_STORAGE_OK);
    assert(program_count == 1u && programs[0].program_id == 0x00c0ffeeu);
    assert(memory.read_calls == CALC_STORAGE_KV_PROGRAM_SLOTS * 2u);
    assert(memory.read_bytes ==
           CALC_STORAGE_KV_PROGRAM_SLOTS * CALC_STORAGE_KV_SCRATCH_SIZE);
    assert(tracker.active_bytes == 0u && tracker.allocations == tracker.releases);
}

typedef struct {
    uint32_t read_calls;
    uint32_t read_bytes;
    uint32_t write_calls;
} eeprom_mock_t;

static bool eeprom_mock_read(void *context, uint16_t address, uint8_t *data,
                             uint16_t length)
{
    eeprom_mock_t *eeprom = context;
    (void)address;
    ++eeprom->read_calls;
    eeprom->read_bytes += length;
    memset(data, 0x5a, length);
    return true;
}

static bool eeprom_mock_write(void *context, uint16_t address,
                              const uint8_t *data, uint16_t length)
{
    eeprom_mock_t *eeprom = context;
    (void)address;
    (void)data;
    (void)length;
    ++eeprom->write_calls;
    return true;
}

/* The 24Cxx adapter must forward a read as one callback (real EEPROM
 * sequential reads have no page limit) while writes keep the page split. */
static void test_24cxx_backend_batching(void)
{
    static const uint8_t source[1024];
    eeprom_mock_t mock = {0u, 0u, 0u};
    calculator_24cxx_t eeprom;
    calc_storage_backend_t backend;
    uint8_t buffer[1024];
    memset(&eeprom, 0, sizeof(eeprom));
    eeprom.context = &mock;
    eeprom.capacity_bytes = 32768u;
    eeprom.page_size = 64u;
    eeprom.read = eeprom_mock_read;
    eeprom.write = eeprom_mock_write;
    calculator_24cxx_make_storage_backend(&backend, &eeprom);
    assert(backend.read != NULL && backend.write != NULL);
    assert(backend.size == 32768u);
    assert(backend.read(backend.context, 0u, buffer, sizeof(buffer)));
    assert(mock.read_calls == 1u && mock.read_bytes == sizeof(buffer));
    assert(buffer[0] == 0x5au && buffer[sizeof(buffer) - 1u] == 0x5au);
    assert(backend.read(backend.context, 32700u, buffer, 68u));
    assert(mock.read_calls == 2u && mock.read_bytes == sizeof(buffer) + 68u);
    /* Out-of-capacity requests are rejected before any callback. */
    assert(!backend.read(backend.context, 32700u, buffer, 69u));
    assert(mock.read_calls == 2u);
    assert(backend.write(backend.context, 0u, source, sizeof(source)));
    assert(mock.write_calls == sizeof(source) / 64u);
}

typedef struct { uint8_t bytes[512]; } program_memory_t;

static void put_u16(uint8_t *data, uint16_t value)
{ data[0] = (uint8_t)value; data[1] = (uint8_t)(value >> 8u); }

static void put_u32(uint8_t *data, uint32_t value)
{
    data[0] = (uint8_t)value; data[1] = (uint8_t)(value >> 8u);
    data[2] = (uint8_t)(value >> 16u); data[3] = (uint8_t)(value >> 24u);
}

static uint32_t program_crc32(const uint8_t *data, size_t length)
{
    uint32_t crc = 0xffffffffu;
    size_t index;
    uint8_t bit;
    for (index = 0u; index < length; ++index) {
        crc ^= data[index];
        for (bit = 0u; bit < 8u; ++bit) {
            crc = (crc >> 1u) ^ (0xedb88320u & (uint32_t)-(int32_t)(crc & 1u));
        }
    }
    return ~crc;
}

static bool program_memory_read(void *context, uint32_t address,
                                uint8_t *data, size_t length)
{
    program_memory_t *memory = context;
    if ((size_t)address + length > sizeof(memory->bytes)) return false;
    memcpy(data, memory->bytes + address, length);
    return true;
}

static void test_program_package(void)
{
    program_memory_t memory;
    d991_program_package_reader_t reader;
    d991_program_package_t package;
    d991_program_registry_t registry;
    d991_program_package_t registry_storage[2];
    uint8_t *header = memory.bytes;
    const uint32_t code_offset = 64u;
    const uint32_t name_offset = 68u;
    const uint32_t package_length = 74u;
    memset(&memory, 0, sizeof(memory));
    memcpy(header, "D991PRG1", 8u);
    put_u16(header + 8u, 1u);
    put_u16(header + 10u, D991_PROGRAM_PACKAGE_HEADER_SIZE);
    put_u32(header + 12u, package_length);
    put_u32(header + 16u, 0x1001u);
    put_u16(header + 20u, D991_PROGRAM_VM_ABI);
    put_u16(header + 22u, 3u);
    put_u32(header + 24u, code_offset);
    put_u32(header + 28u, 4u);
    put_u32(header + 32u, name_offset);
    put_u16(header + 36u, 6u);
    memory.bytes[code_offset] = 0x10u;
    memory.bytes[code_offset + 1u] = 0x20u;
    memory.bytes[code_offset + 2u] = 0x30u;
    memory.bytes[code_offset + 3u] = 0x40u;
    memcpy(memory.bytes + name_offset, "\xe5\xb7\xa5\xe5\x85\xb7", 6u);
    put_u32(header + 48u, program_crc32(memory.bytes + D991_PROGRAM_PACKAGE_HEADER_SIZE,
                                         package_length - D991_PROGRAM_PACKAGE_HEADER_SIZE));
    reader.context = &memory;
    reader.size = package_length;
    reader.read = program_memory_read;
    assert(d991_program_package_open(&package, &reader) == D991_PROGRAM_PACKAGE_OK);
    assert(package.program_id == 0x1001u && strcmp(package.display_name, "工具") == 0);
    memset(package.source_path, 'p', sizeof(package.source_path) - 1u);
    package.source_path[sizeof(package.source_path) - 1u] = '\0';
    assert(strlen(package.source_path) == D991_PROGRAM_SOURCE_PATH_CAPACITY - 1u);
    assert(d991_program_registry_init(&registry, registry_storage,
                                      sizeof(registry_storage) /
                                      sizeof(registry_storage[0])));
    assert(d991_program_registry_add(&registry, &package));
    assert(!d991_program_registry_add(&registry, &package));
    assert(registry.count == 1u && registry.rejected == 1u);
    {
        d991_program_package_t alpha = package;
        d991_program_package_t zeta = package;
        alpha.program_id = 0x1002u;
        strcpy(alpha.display_name, "Alpha");
        zeta.program_id = 0x1003u;
        strcpy(zeta.display_name, "Zeta");
        assert(d991_program_registry_add(&registry, &alpha));
        assert(!d991_program_registry_add(&registry, &zeta));
        assert(registry.count == 2u && registry.rejected == 2u);
        d991_program_registry_sort(&registry);
        assert(strcmp(registry.program[0].display_name, "Alpha") == 0);
        assert(strcmp(registry.program[1].display_name, "工具") == 0);
    }
    memory.bytes[code_offset] ^= 1u;
    assert(d991_program_package_open(&package, &reader) == D991_PROGRAM_PACKAGE_ERROR_CRC);
}

static void test_program_vm(void)
{
    program_memory_t memory;
    d991_program_package_reader_t reader;
    d991_program_package_t package;
    d991_program_vm_t vm;
    vm_stop_context_t stop;
    int32_t stack[D991_PROGRAM_VM_STACK_CAPACITY];
    uint32_t calls[D991_PROGRAM_VM_CALL_DEPTH];
    uint8_t ram[D991_PROGRAM_VM_RAM_SIZE];
    uint8_t *code = memory.bytes;
    memset(&memory, 0, sizeof(memory));
    memset(&package, 0, sizeof(package));
    assert(d991_program_vm_bind_memory(&vm, stack, D991_PROGRAM_VM_STACK_CAPACITY,
                                       calls, D991_PROGRAM_VM_CALL_DEPTH,
                                       ram, D991_PROGRAM_VM_RAM_SIZE));
    package.program_id = 1u;
    package.code_length = 12u;
    package.permissions = D991_PROGRAM_PERMISSION_CALC;
    code[0] = D991_VM_OP_PUSH_I32;
    put_u32(code + 1u, 7u);
    code[5] = D991_VM_OP_PUSH_I32;
    put_u32(code + 6u, 5u);
    code[10] = D991_VM_OP_ADD;
    code[11] = D991_VM_OP_HALT;
    reader.context = &memory;
    reader.size = package.code_length;
    reader.read = program_memory_read;
    assert(d991_program_vm_start(&vm, &package, &reader, NULL, NULL) == D991_VM_OK);
    assert(d991_program_vm_run(&vm, 0u) == D991_VM_HALTED);
    assert(vm.stack_count == 1u && vm.stack[0] == 12);

    package.code_length = 3u;
    code[0] = D991_VM_OP_JUMP;
    put_u16(code + 1u, 0u);
    assert(d991_program_vm_start(&vm, &package, &reader, NULL, NULL) == D991_VM_OK);
    assert(d991_program_vm_run(&vm, 8u) == D991_VM_ERROR_BUDGET);

    package.code_length = 3u;
    package.permissions = 0u;
    code[0] = D991_VM_OP_SYSTEM;
    code[1] = D991_VM_SYSTEM_CALC_EVAL;
    code[2] = D991_VM_OP_HALT;
    assert(d991_program_vm_start(&vm, &package, &reader, NULL, NULL) == D991_VM_OK);
    assert(d991_program_vm_run(&vm, 0u) == D991_VM_ERROR_PERMISSION);

    package.code_length = 3u;
    code[0] = D991_VM_OP_JUMP;
    put_u16(code + 1u, 0u);
    stop.calls = 0u;
    stop.stop_after = 4u;
    assert(d991_program_vm_start(&vm, &package, &reader, NULL, NULL) == D991_VM_OK);
    assert(d991_program_vm_run_controlled(&vm, 0u, stop_vm_after_calls, &stop) ==
           D991_VM_CANCELLED);
    assert(!vm.running && stop.calls == stop.stop_after);

    d991_program_vm_reset(&vm);
    assert(vm.stack == stack && vm.calls == calls && vm.ram == ram);
    assert(vm.stack_capacity == D991_PROGRAM_VM_STACK_CAPACITY &&
           vm.call_capacity == D991_PROGRAM_VM_CALL_DEPTH &&
           vm.ram_size == D991_PROGRAM_VM_RAM_SIZE);
    assert(vm.pc == 0u && vm.stack_count == 0u && vm.call_count == 0u &&
           !vm.running);
    for (size_t index = 0u; index < D991_PROGRAM_VM_STACK_CAPACITY; ++index) {
        assert(stack[index] == 0);
    }
    for (size_t index = 0u; index < D991_PROGRAM_VM_CALL_DEPTH; ++index) {
        assert(calls[index] == 0u);
    }
    for (size_t index = 0u; index < D991_PROGRAM_VM_RAM_SIZE; ++index) {
        assert(ram[index] == 0u);
    }
}

static void test_comp_and_complex(void)
{
    calculator_engine_t engine;
    calc_complex_t complex_value;
    double value;
    char text[40];
    int32_t random_integer;
    calculator_engine_init(&engine);
    assert(calculator_engine_eval_real(&engine, "2+3*4^2", false, 0.0, &value) == CALC_OK);
    assert(near(value, 50.0, 1e-12));
    assert(calculator_engine_eval_real(&engine, "-2^2+2^-2", false, 0.0, &value) == CALC_OK);
    assert(near(value, -3.75, 1e-12));
    assert(calculator_engine_eval_real(&engine, "sin(30)+log(100)+cbrt(27)", false, 0.0, &value) == CALC_OK);
    assert(near(value, 5.5, 1e-9));
    assert(calculator_engine_eval_real(&engine, "5 nPr 2+5 nCr 2", false, 0.0, &value) == CALC_OK);
    assert(near(value, 30.0, 1e-12));
    assert(calculator_engine_solve(&engine, "x^2=2", 1.0, &value) == CALC_OK);
    assert(near(value, sqrt(2.0), 1e-9));
    assert(calculator_engine_solve(&engine, "x=sin(", 1.0, &value) == CALC_ERROR_SYNTAX);
    assert(calculator_engine_integrate(&engine, "sin(x)", 0.0, 180.0, &value) == CALC_OK);
    assert(near(value, 360.0 / M_PI, 1e-8));
    assert(calculator_engine_derivative(&engine, "x^3", 2.0, &value) == CALC_OK);
    assert(near(value, 12.0, 1e-7));
    assert(calculator_engine_random_integer(&engine, -3, 3, &random_integer) == CALC_OK);
    assert(random_integer >= -3 && random_integer <= 3);

    /* FX-991 base functions restored in batch one. */
    assert(calculator_engine_eval_real(&engine, "GCD(24,36)", false, 0.0, &value) == CALC_OK);
    assert(value == 12.0);
    assert(calculator_engine_eval_real(&engine, "LCM(4,6)", false, 0.0, &value) == CALC_OK);
    assert(value == 12.0);
    assert(calculator_engine_eval_real(&engine, "Int(-2.5)", false, 0.0, &value) == CALC_OK);
    assert(value == -2.0);
    assert(calculator_engine_eval_real(&engine, "Intg(-2.5)", false, 0.0, &value) == CALC_OK);
    assert(value == -3.0);
    assert(calculator_engine_eval_real(&engine, "Frac(-2.5)", false, 0.0, &value) == CALC_OK);
    assert(near(value, -0.5, 1e-12));
    assert(calculator_engine_eval_real(&engine, "fact(5)", false, 0.0, &value) == CALC_OK);
    assert(value == 120.0);
    assert(calculator_engine_eval_real(&engine, "mix(2,1,3)", false, 0.0, &value) == CALC_OK);
    assert(near(value, 2.0 + 1.0 / 3.0, 1e-12));
    assert(calculator_engine_eval_real(&engine, "dms(1,30,0)", false, 0.0, &value) == CALC_OK);
    assert(near(value, 1.5, 1e-12));

    /* Extra memories X, Y, M evaluate like A-F. */
    assert(calculator_engine_set_variable(&engine, 'X', 4.0) == CALC_OK);
    assert(calculator_engine_set_variable(&engine, 'M', 9.0) == CALC_OK);
    assert(calculator_engine_eval_real(&engine, "X*M", false, 0.0, &value) == CALC_OK);
    assert(value == 36.0);
    assert(calculator_engine_eval_real(&engine, "M+", false, 0.0, &value) == CALC_ERROR_SYNTAX);

    /* SCI display format. */
    assert(calculator_engine_format_real_sci(12345.678, 4u, text, sizeof(text)) == CALC_OK);
    assert(strcmp(text, "1.2346e+4") == 0);
    assert(calculator_engine_format_real_sci(-0.00025, 2u, text, sizeof(text)) == CALC_OK);
    assert(strcmp(text, "-2.50e-4") == 0);

    assert(calculator_engine_eval_complex(&engine, "(1+2i)*(3-4i)", &complex_value) == CALC_OK);
    assert(near(complex_value.real, 11.0, 1e-10));
    assert(near(complex_value.imag, 2.0, 1e-10));
    assert(calculator_engine_eval_complex(&engine, "conj(3+4i)+arg(1+i)", &complex_value) == CALC_OK);
    assert(near(complex_value.real, 48.0, 1e-9));
    assert(near(complex_value.imag, -4.0, 1e-9));
    complex_value = calculator_engine_polar_to_rect(2.0, 60.0, CALC_ANGLE_DEG);
    assert(near(complex_value.real, 1.0, 1e-10));
    assert(near(complex_value.imag, sqrt(3.0), 1e-10));
}

static void test_statistics_and_base(void)
{
    calc_statistics_t statistics;
    calc_statistics_summary_t summary;
    calc_regression_t regression;
    int32_t value;
    char text[40];
    calculator_statistics_clear(&statistics, true);
    assert(calculator_statistics_add(&statistics, 1.0, 3.0) == CALC_OK);
    assert(calculator_statistics_add(&statistics, 2.0, 5.0) == CALC_OK);
    assert(calculator_statistics_add(&statistics, 3.0, 7.0) == CALC_OK);
    assert(calculator_statistics_summarize(&statistics, &summary) == CALC_OK);
    assert(summary.n == 3u && near(summary.mean_x, 2.0, 1e-12));
    assert(near(summary.population_variance_x, 2.0 / 3.0, 1e-12));
    assert(calculator_statistics_regression(&statistics, CALC_REGRESSION_LINEAR, &regression) == CALC_OK);
    assert(near(regression.a, 1.0, 1e-12) && near(regression.b, 2.0, 1e-12));
    assert(calculator_statistics_remove(&statistics, 1u) == CALC_OK && statistics.count == 2u);

    assert(calculator_base_parse("7FFFFFFF", 16u, &value) == CALC_OK && value == INT32_MAX);
    assert(calculator_base_calculate(0x0F, CALC_BASE_XNOR, 0x33, &value) == CALC_OK);
    assert(value == ~(0x0F ^ 0x33));
    assert(calculator_base_format(255, 2u, text, sizeof(text)) == CALC_OK);
    assert(strcmp(text, "11111111") == 0);
    assert(calculator_base_evaluate("1101 and 1011", 2u, &value) == CALC_OK);
    assert(value == 9);
    assert(calculator_base_evaluate("(A+5)*2 xor 3", 16u, &value) == CALC_OK);
    assert(value == 0x1D);
    assert(calculator_base_evaluate("Not(0)", 16u, &value) == CALC_OK && value == -1);
    assert(calculator_base_parse("1111111111", 2u, &value) == CALC_OK && value == -1);
    assert(calculator_base_parse("10000000000", 2u, &value) == CALC_ERROR_OVERFLOW);
    assert(calculator_base_parse("-1", 16u, &value) == CALC_ERROR_SYNTAX);
    assert(calculator_base_format(-1, 2u, text, sizeof(text)) == CALC_OK);
    assert(strcmp(text, "1111111111") == 0);
}

static void test_equations_matrix_table_vector(void)
{
    const double coefficients[4][4] = {{2, 1}, {1, -1}};
    const double constants[4] = {5, 1};
    double solution[4] = {0};
    const double polynomial[5] = {1, 0, -5, 0, 4};
    const double repeated[5] = {1, -4, 6, -4, 1};
    calc_complex_t roots[4];
    calc_matrix_t a, inverse, product;
    const double matrix_values[4] = {4, 7, 2, 6};
    calculator_engine_t engine;
    calc_table_row_t rows[8];
    size_t count;
    calc_vector_t u, v, cross, unit;
    const double uv[3] = {1, 0, 0};
    const double vv[3] = {0, 1, 0};
    double scalar;
    calc_equation_solution_t equation;
    char equation_text[192];
    const char *linear_equations[4] = {
        "2*x+y=5",
        "x-1=y"
    };
    const char linear_variables[4] = {'x', 'y', 'z', 'w'};

    calculator_engine_init(&engine);
    assert(calculator_engine_solve_equation(&engine, "2*x^2=5*x-2", 0.0,
                                            &equation) == CALC_OK);
    assert(equation.polynomial && equation.degree == 2u && equation.root_count == 2u);
    assert(near(equation.roots[0].real, 0.5, 1e-7));
    assert(near(equation.roots[1].real, 2.0, 1e-7));
    assert(calculator_engine_format_equation_solution(&equation, CALC_ANGLE_DEG,
                                                      equation_text,
                                                      sizeof(equation_text)) == CALC_OK);
    assert(strstr(equation_text, "x1=0.50000000") != NULL);
    assert(strstr(equation_text, "\nx2=") != NULL);
    assert(strstr(equation_text, "x2=2") != NULL);
    assert(calculator_engine_solve_equation(&engine, "x^2-5*x+6", 0.0,
                                            &equation) == CALC_OK);
    assert(equation.root_count == 2u);
    assert(near(equation.roots[0].real, 2.0, 1e-7));
    assert(near(equation.roots[1].real, 3.0, 1e-7));
    assert(calculator_engine_solve_equation(&engine,
        "(x-1)*(x+2)+x^3=2*x^2-x+7", 1.0, &equation) == CALC_OK);
    assert(equation.polynomial && equation.degree == 3u);
    assert(calculator_engine_solve_equation(&engine, "(x+1)^2=x^2+2*x+1",
                                            0.0, &equation) == CALC_OK);
    assert(equation.type == CALC_EQUATION_ALL_REAL);
    assert(calculator_engine_solve_equation(&engine, "x+1=x+2", 0.0,
                                            &equation) == CALC_OK);
    assert(equation.type == CALC_EQUATION_NO_SOLUTION);
    engine.angle = CALC_ANGLE_RAD;
    assert(calculator_engine_solve_equation(&engine, "cos(x)=x", 0.7,
                                            &equation) == CALC_OK);
    assert(!equation.polynomial && equation.root_count == 1u);
    assert(near(equation.roots[0].real, 0.7390851332, 1e-8));
    assert(calculator_engine_solve_linear_system(&engine, linear_equations,
                                                 linear_variables, 2u,
                                                 solution) == CALC_OK);
    assert(near(solution[0], 2.0, 1e-12));
    assert(near(solution[1], 1.0, 1e-12));
    assert(calculator_engine_set_variable(&engine, 'A', 2.0) == CALC_OK);
    assert(calculator_engine_set_variable(&engine, 'B', 5.0) == CALC_OK);
    assert(calculator_engine_set_variable(&engine, 'C', 2.0) == CALC_OK);
    assert(calculator_engine_solve_equation(&engine, "Ax^2=Bx-C", 0.0,
                                            &equation) == CALC_OK);
    assert(near(equation.roots[0].real, 0.5, 1e-7));
    assert(near(equation.roots[1].real, 2.0, 1e-7));

    assert(calculator_solve_linear(2u, coefficients, constants, solution) == CALC_OK);
    assert(near(solution[0], 2.0, 1e-12) && near(solution[1], 1.0, 1e-12));
    assert(calculator_polynomial_roots(4u, polynomial, roots) == CALC_OK);
    assert(near(roots[0].real, -2.0, 1e-7));
    assert(near(roots[1].real, -1.0, 1e-7));
    assert(near(roots[2].real, 1.0, 1e-7));
    assert(near(roots[3].real, 2.0, 1e-7));
    assert(calculator_polynomial_roots(4u, repeated, roots) == CALC_OK);
    assert(near(roots[0].real, 1.0, 1e-3));
    assert(near(roots[3].real, 1.0, 1e-3));

    assert(calculator_matrix_set(&a, 2u, 2u, matrix_values) == CALC_OK);
    assert(calculator_matrix_inverse(&a, &inverse) == CALC_OK);
    assert(calculator_matrix_multiply(&a, &inverse, &product) == CALC_OK);
    assert(near(product.value[0][0], 1.0, 1e-10));
    assert(near(product.value[1][1], 1.0, 1e-10));
    assert(calculator_matrix_determinant(&a, &scalar) == CALC_OK && near(scalar, 10.0, 1e-12));

    calculator_engine_init(&engine);
    assert(calculator_table_generate(&engine, "x^2", "x+1", -1, 1, 0.5,
                                     rows, 8u, &count) == CALC_OK);
    assert(count == 5u && near(rows[2].f, 0.0, 1e-12) && near(rows[4].g, 2.0, 1e-12));

    assert(calculator_vector_set(&u, 3u, uv) == CALC_OK);
    assert(calculator_vector_set(&v, 3u, vv) == CALC_OK);
    assert(calculator_vector_cross(&u, &v, &cross) == CALC_OK && near(cross.value[2], 1.0, 1e-12));
    assert(calculator_vector_dot(&u, &v, &scalar) == CALC_OK && near(scalar, 0.0, 1e-12));
    assert(calculator_vector_angle(&u, &v, CALC_ANGLE_DEG, &scalar) == CALC_OK && near(scalar, 90.0, 1e-12));
    assert(calculator_vector_normalize(&cross, &unit) == CALC_OK && near(unit.value[2], 1.0, 1e-12));
}

static void test_inequality_and_ratio(void)
{
    const double polynomial[5] = {1, 0, -1, 0, 0};
    calc_inequality_solution_t intervals;
    double x;
    assert(calculator_solve_inequality(2u, polynomial, CALC_RELATION_LESS_EQUAL,
                                       &intervals) == CALC_OK);
    assert(intervals.count == 1u);
    assert(near(intervals.interval[0].lower, -1.0, 1e-8));
    assert(near(intervals.interval[0].upper, 1.0, 1e-8));
    assert(intervals.interval[0].lower_closed && intervals.interval[0].upper_closed);
    assert(calculator_ratio_solve_x_over_d(2, 3, 12, &x) == CALC_OK && near(x, 8, 1e-12));
    assert(calculator_ratio_solve_c_over_x(2, 3, 8, &x) == CALC_OK && near(x, 12, 1e-12));
}

static void test_fixed_extension_format(void)
{
    char text[32];
    assert(calculator_engine_format_real_fixed(1.25, 6u, text,
                                               sizeof(text)) == CALC_OK);
    assert(strcmp(text, "1.250000") == 0);
    assert(calculator_engine_format_real_fixed(-0.125, 3u, text,
                                               sizeof(text)) == CALC_OK);
    assert(strcmp(text, "-0.125") == 0);
}

int main(void)
{
    test_comp_and_complex();
    test_statistics_and_base();
    test_equations_matrix_table_vector();
    test_inequality_and_ratio();
    test_fixed_extension_format();
    test_persistent_storage();
    test_storage_read_batching();
    test_24cxx_backend_batching();
    test_program_package();
    test_program_vm();
    puts("D991 calculator engine tests passed");
    return 0;
}

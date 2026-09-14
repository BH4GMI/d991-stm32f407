/* ABI 布局守卫:比对 C 头文件(calculator_engine.h / calculator_storage.h)
 * 的 sizeof/offsetof 与 Rust d991_ffi 导出的 d991_ffi_abi_probe() 常量。
 * 两侧任一枚举宽度、填充或字段顺序漂移都会在此失败。 */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "calculator_engine.h"
#include "calculator_storage.h"
#include "d991_basic_ime.h"
#include "d991_input_queue.h"
#include "d991_memory_pool.h"
#include "d991_native_package.h"
#include "d991_native_runtime.h"
#include "d991_system_keys.h"

typedef struct {
    uint32_t enum_status;
    uint32_t size_engine;
    uint32_t off_engine_angle;
    uint32_t off_engine_ans;
    uint32_t off_engine_complex_ans;
    uint32_t off_engine_variable;
    uint32_t off_engine_extra_variable;
    uint32_t off_engine_random_state;
    uint32_t off_engine_matrix;
    uint32_t off_engine_matrix_ans;
    uint32_t off_engine_vector;
    uint32_t off_engine_statistics;
    uint32_t size_matrix;
    uint32_t size_vector;
    uint32_t size_statistics;
    uint32_t size_error_info;
    uint32_t off_error_info_position;
    uint32_t size_equation_solution;
    uint32_t size_storage;
    uint32_t off_storage_backend;
    uint32_t off_storage_allocator;
    uint32_t off_storage_next_generation;
    uint32_t size_storage_backend;
    uint32_t size_storage_allocator;
    uint32_t size_storage_info;
    uint32_t size_storage_program_info;
    uint32_t size_basic_ime_state;
    uint32_t size_system_key_state;
    uint32_t off_system_key_suppressed_row;
    uint32_t size_input_queue;
    uint32_t off_input_queue_head;
    uint32_t off_input_queue_tail;
    uint32_t off_input_queue_dropped;
    uint32_t enum_status_memory;
    uint32_t size_memory_pool;
    uint32_t off_memory_pool_psram;
    uint32_t off_memory_pool_lock_enter;
    uint32_t off_memory_pool_objects;
    uint32_t size_memory_object;
    uint32_t off_memory_object_flags;
    uint32_t off_memory_object_used;
    uint32_t size_memory_stats;
    uint32_t enum_native_reloc_type;
    uint32_t enum_native_package_status;
    uint32_t size_native_package_reader;
    uint32_t size_native_package;
    uint32_t off_native_package_display_name;
    uint32_t off_native_package_source_path;
    uint32_t size_native_image;
    uint32_t size_native_input_event;
    uint32_t size_native_canvas;
    uint32_t size_native_api;
    uint32_t size_native_descriptor;
    uint32_t off_native_descriptor_init;
    uint32_t size_native_runtime_config;
    uint32_t size_native_runtime;
    uint32_t off_native_runtime_descriptor_storage;
} d991_abi_probe_t;

extern d991_abi_probe_t d991_ffi_abi_probe(void);

static int failures = 0;

#define CHECK(field, c_expr)                                             \
    do {                                                                 \
        uint32_t c_value = (uint32_t)(c_expr);                           \
        if (probe.field != c_value) {                                    \
            printf("ABI mismatch %s: rust=%u c=%u\n", #field,            \
                   (unsigned)probe.field, (unsigned)c_value);            \
            ++failures;                                                  \
        }                                                                \
    } while (0)

int main(void)
{
    d991_abi_probe_t probe = d991_ffi_abi_probe();

    CHECK(enum_status, sizeof(calc_status_t));
    CHECK(size_engine, sizeof(calculator_engine_t));
    CHECK(off_engine_angle, offsetof(calculator_engine_t, angle));
    CHECK(off_engine_ans, offsetof(calculator_engine_t, ans));
    CHECK(off_engine_complex_ans, offsetof(calculator_engine_t, complex_ans));
    CHECK(off_engine_variable, offsetof(calculator_engine_t, variable));
    CHECK(off_engine_extra_variable, offsetof(calculator_engine_t, extra_variable));
    CHECK(off_engine_random_state, offsetof(calculator_engine_t, random_state));
    CHECK(off_engine_matrix, offsetof(calculator_engine_t, matrix));
    CHECK(off_engine_matrix_ans, offsetof(calculator_engine_t, matrix_ans));
    CHECK(off_engine_vector, offsetof(calculator_engine_t, vector));
    CHECK(off_engine_statistics, offsetof(calculator_engine_t, statistics));
    CHECK(size_matrix, sizeof(calc_matrix_t));
    CHECK(size_vector, sizeof(calc_vector_t));
    CHECK(size_statistics, sizeof(calc_statistics_t));
    CHECK(size_error_info, sizeof(calc_error_info_t));
    CHECK(off_error_info_position, offsetof(calc_error_info_t, position));
    CHECK(size_equation_solution, sizeof(calc_equation_solution_t));
    CHECK(size_storage, sizeof(calculator_storage_t));
    CHECK(off_storage_backend, offsetof(calculator_storage_t, backend));
    CHECK(off_storage_allocator, offsetof(calculator_storage_t, allocator));
    CHECK(off_storage_next_generation, offsetof(calculator_storage_t, next_generation));
    CHECK(size_storage_backend, sizeof(calc_storage_backend_t));
    CHECK(size_storage_allocator, sizeof(calc_storage_allocator_t));
    CHECK(size_storage_info, sizeof(calc_storage_info_t));
    CHECK(size_storage_program_info, sizeof(calc_storage_program_info_t));

    /* 输入/UI 域(d991_ui crate)。 */
    CHECK(size_basic_ime_state, sizeof(d991_basic_ime_state_t));
    CHECK(size_system_key_state, sizeof(d991_system_key_state_t));
    CHECK(off_system_key_suppressed_row,
          offsetof(d991_system_key_state_t, suppressed_row));
    CHECK(size_input_queue, sizeof(d991_input_queue_t));
    CHECK(off_input_queue_head, offsetof(d991_input_queue_t, head));
    CHECK(off_input_queue_tail, offsetof(d991_input_queue_t, tail));
    CHECK(off_input_queue_dropped, offsetof(d991_input_queue_t, dropped));

    /* 内存池域(d991_vm::memory_pool,含指针/函数指针字段与状态枚举)。 */
    CHECK(enum_status_memory, sizeof(d991_memory_status_t));
    CHECK(size_memory_pool, sizeof(d991_memory_pool_t));
    CHECK(off_memory_pool_psram, offsetof(d991_memory_pool_t, psram));
    CHECK(off_memory_pool_lock_enter, offsetof(d991_memory_pool_t, lock_enter));
    CHECK(off_memory_pool_objects, offsetof(d991_memory_pool_t, objects));
    CHECK(size_memory_object, sizeof(d991_memory_object_t));
    CHECK(off_memory_object_flags, offsetof(d991_memory_object_t, flags));
    CHECK(off_memory_object_used, offsetof(d991_memory_object_t, used));
    CHECK(size_memory_stats, sizeof(d991_memory_stats_t));

    /* native 扩展域(d991_vm::native_package / native_runtime,含枚举、
     * 函数指针与嵌套 config 的结构)。 */
    CHECK(enum_native_reloc_type, sizeof(d991_native_relocation_type_t));
    CHECK(enum_native_package_status, sizeof(d991_native_package_status_t));
    CHECK(size_native_package_reader, sizeof(d991_native_package_reader_t));
    CHECK(size_native_package, sizeof(d991_native_package_t));
    CHECK(off_native_package_display_name,
          offsetof(d991_native_package_t, display_name));
    CHECK(off_native_package_source_path,
          offsetof(d991_native_package_t, source_path));
    CHECK(size_native_image, sizeof(d991_native_image_t));
    CHECK(size_native_input_event, sizeof(d991_native_input_event_t));
    CHECK(size_native_canvas, sizeof(d991_native_canvas_t));
    CHECK(size_native_api, sizeof(d991_native_api_t));
    CHECK(size_native_descriptor, sizeof(d991_native_descriptor_t));
    CHECK(off_native_descriptor_init, offsetof(d991_native_descriptor_t, init));
    CHECK(size_native_runtime_config, sizeof(d991_native_runtime_config_t));
    CHECK(size_native_runtime, sizeof(d991_native_runtime_t));
    CHECK(off_native_runtime_descriptor_storage,
          offsetof(d991_native_runtime_t, descriptor_storage));

    if (failures != 0) {
        printf("test_abi_layout: %d mismatch(es)\n", failures);
        return 1;
    }
    printf("test_abi_layout: OK (%u-byte engine, %u-byte storage, "
           "%u-byte input queue)\n",
           (unsigned)sizeof(calculator_engine_t),
           (unsigned)sizeof(calculator_storage_t),
           (unsigned)sizeof(d991_input_queue_t));
    return 0;
}

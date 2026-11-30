/* ABI 布局守卫:比对 C 头文件(calculator_engine.h / calculator_storage.h)
 * 的 sizeof/offsetof 与 Rust d991_ffi 导出的 d991_ffi_abi_probe() 常量。
 * 两侧任一枚举宽度、填充或字段顺序漂移都会在此失败。 */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "calculator_engine.h"
#include "calculator_storage.h"
#include "control_lib.h"
#include "d991_basic_ime.h"
#include "d991_input_queue.h"
#include "d991_keypad.h"
#include "d991_flash_storage.h"
#include "d991_memory_pool.h"
#include "d991_native_package.h"
#include "d991_native_runtime.h"
#include "d991_system_keys.h"
#include "d991_ui_cell.h"
#include "d991_lcd_diff.h"
#include "d991_lcd.h"
#include "d991_ink_layout.h"
#include "d991_ui_table.h"

_Static_assert(sizeof(d991_ui_table_input_t)==16,"table input ABI size");
_Static_assert(sizeof(d991_ui_table_cell_t)==8,"table cell ABI size");
_Static_assert(offsetof(d991_ui_table_input_t,column)==14,"table column ABI offset");
_Static_assert(offsetof(d991_ui_table_cell_t,height)==6,"table height ABI offset");

_Static_assert(sizeof(d991_ink_layout_input_t)==14,"ink input ABI size");
_Static_assert(sizeof(d991_ink_layout_t)==6,"ink output ABI size");

_Static_assert(sizeof(d991_lcd_diff_plan_t)==32,"LCD diff plan ABI size");
_Static_assert(offsetof(d991_lcd_diff_span_t,end)==2,"LCD diff span ABI offset");
_Static_assert(D991_LCD_WIDTH==192 && D991_LCD_PAGES==8 && D991_LCD_FRAMEBUFFER_SIZE==1536,
    "LCD diff frame contract");

_Static_assert(sizeof(d991_ui_cell_input_t)==16,"cell input ABI size");
_Static_assert(sizeof(d991_ui_cell_geometry_t)==14,"cell geometry ABI size");
_Static_assert(offsetof(d991_ui_cell_input_t,caret_top)==10,"cell input ABI offset");
_Static_assert(offsetof(d991_ui_cell_geometry_t,draw_caret)==12,"cell geometry ABI offset");

_Static_assert(CALC_ERROR_CANCELLED == 11,
    "calc_status_t existing values must remain stable");
_Static_assert(CALC_ERROR_UNSUPPORTED == 12,
    "new calc_status_t values are append-only");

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
    uint32_t off_engine_vector_ans;
    uint32_t off_engine_statistics;
    uint32_t off_engine_display_settings;
    uint32_t size_decimal;
    uint32_t off_engine_decimal_ans;
    uint32_t off_engine_decimal_variable;
    uint32_t off_engine_decimal_extra_variable;
    uint32_t off_engine_decimal_valid_mask;
    uint32_t off_engine_decimal_vector_ans;
    uint32_t off_engine_decimal_vector_ans_valid;
    uint32_t size_decimal_compact;
    uint32_t off_engine_decimal_vector;
    uint32_t off_engine_decimal_vector_valid_mask;
    uint32_t size_display_settings;
    uint32_t size_matrix;
    uint32_t size_vector;
    uint32_t size_statistics;
    uint32_t size_error_info;
    uint32_t off_error_info_position;
    uint32_t size_equation_solution;
    uint32_t size_engine_capabilities;
    uint32_t off_engine_capabilities_feature_flags;
    uint32_t off_engine_capabilities_reserved;
    uint32_t size_storage;
    uint32_t off_storage_backend;
    uint32_t off_storage_allocator;
    uint32_t off_storage_next_generation;
    uint32_t size_storage_backend;
    uint32_t size_storage_allocator;
    uint32_t size_storage_info;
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
    uint32_t off_memory_object_owner;
    uint32_t size_memory_stats;
    uint32_t size_memory_owner_stats;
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
    uint32_t size_clib_routh;
    uint32_t size_clib_mason_result;
    uint32_t size_clib_mason_path;
    uint32_t size_clib_root_workspace;
    uint32_t size_clib_step_response;
    uint32_t clib_capacity_nodes;
    uint32_t clib_capacity_edges;
    uint32_t clib_capacity_paths;
    uint32_t clib_capacity_loops;
    uint32_t clib_capacity_terms;
    uint32_t size_decimal_matrix_v1;
    uint32_t align_decimal_matrix_v1;
    uint32_t off_decimal_matrix_v1_value;
    uint32_t size_keypad;
    uint32_t size_keypad_bus;
    uint32_t size_keypad_repeat;
    uint32_t off_keypad_bus_probe_pressed;
    uint32_t off_keypad_stable_columns;
    uint32_t off_keypad_candidate_columns;
    uint32_t off_keypad_debounce;
    uint32_t off_keypad_repeat_next_repeat_ms;
    uint32_t off_keypad_repeat_interval_ms;
    uint32_t size_flash_storage;
    uint32_t size_flash_storage_ops;
    uint32_t off_flash_storage_extension_backend;
    uint32_t off_flash_storage_extension_available;
    uint32_t off_flash_storage_pending_generation;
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
    CHECK(off_engine_vector_ans, offsetof(calculator_engine_t, vector_ans));
    CHECK(off_engine_statistics, offsetof(calculator_engine_t, statistics));
    CHECK(off_engine_display_settings, offsetof(calculator_engine_t, display_settings));
    CHECK(size_decimal, sizeof(calc_decimal_t));
    CHECK(off_engine_decimal_ans, offsetof(calculator_engine_t, decimal_ans));
    CHECK(off_engine_decimal_variable, offsetof(calculator_engine_t, decimal_variable));
    CHECK(off_engine_decimal_extra_variable,
          offsetof(calculator_engine_t, decimal_extra_variable));
    CHECK(off_engine_decimal_valid_mask,
          offsetof(calculator_engine_t, decimal_valid_mask));
    CHECK(off_engine_decimal_vector_ans,
          offsetof(calculator_engine_t, decimal_vector_ans));
    CHECK(off_engine_decimal_vector_ans_valid,
          offsetof(calculator_engine_t, decimal_vector_ans_valid));
    CHECK(size_decimal_compact, sizeof(calc_decimal_compact_t));
    CHECK(off_engine_decimal_vector,
          offsetof(calculator_engine_t, decimal_vector));
    CHECK(off_engine_decimal_vector_valid_mask,
          offsetof(calculator_engine_t, decimal_vector_valid_mask));
    CHECK(size_display_settings, sizeof(calc_display_settings_t));
    CHECK(size_matrix, sizeof(calc_matrix_t));
    CHECK(size_vector, sizeof(calc_vector_t));
    CHECK(size_statistics, sizeof(calc_statistics_t));
    CHECK(size_error_info, sizeof(calc_error_info_t));
    CHECK(off_error_info_position, offsetof(calc_error_info_t, position));
    CHECK(size_equation_solution, sizeof(calc_equation_solution_t));
    CHECK(size_engine_capabilities, sizeof(calc_engine_capabilities_t));
    CHECK(off_engine_capabilities_feature_flags,
          offsetof(calc_engine_capabilities_t, feature_flags));
    CHECK(off_engine_capabilities_reserved,
          offsetof(calc_engine_capabilities_t, reserved));
    CHECK(size_storage, sizeof(calculator_storage_t));
    CHECK(off_storage_backend, offsetof(calculator_storage_t, backend));
    CHECK(off_storage_allocator, offsetof(calculator_storage_t, allocator));
    CHECK(off_storage_next_generation, offsetof(calculator_storage_t, next_generation));
    CHECK(size_storage_backend, sizeof(calc_storage_backend_t));
    CHECK(size_storage_allocator, sizeof(calc_storage_allocator_t));
    CHECK(size_storage_info, sizeof(calc_storage_info_t));

    /* 输入/UI 域(d991_ui crate)。 */
    CHECK(size_basic_ime_state, sizeof(d991_basic_ime_state_t));
    CHECK(size_system_key_state, sizeof(d991_system_key_state_t));
    CHECK(off_system_key_suppressed_row,
          offsetof(d991_system_key_state_t, suppressed_row));
    CHECK(size_input_queue, sizeof(d991_input_queue_t));
    CHECK(off_input_queue_head, offsetof(d991_input_queue_t, head));
    CHECK(off_input_queue_tail, offsetof(d991_input_queue_t, tail));
    CHECK(off_input_queue_dropped, offsetof(d991_input_queue_t, dropped));

    /* keypad 域(d991_ui::keypad;含总线函数指针与去抖矩阵)。 */
    CHECK(size_keypad, sizeof(d991_keypad_t));
    CHECK(size_keypad_bus, sizeof(d991_keypad_bus_t));
    CHECK(size_keypad_repeat, sizeof(d991_keypad_repeat_t));
    CHECK(off_keypad_bus_probe_pressed, offsetof(d991_keypad_bus_t, probe_pressed));
    CHECK(off_keypad_stable_columns, offsetof(d991_keypad_t, stable_columns));
    CHECK(off_keypad_candidate_columns, offsetof(d991_keypad_t, candidate_columns));
    CHECK(off_keypad_debounce, offsetof(d991_keypad_t, debounce));
    CHECK(off_keypad_repeat_next_repeat_ms, offsetof(d991_keypad_repeat_t, next_repeat_ms));
    CHECK(off_keypad_repeat_interval_ms, offsetof(d991_keypad_repeat_t, repeat_interval_ms));
    if (!d991_keypad_position_valid(1, 5) || d991_keypad_position_valid(0, 5) ||
        d991_keypad_position_valid(5, 5) || !d991_keypad_repeatable(0, 3) ||
        d991_keypad_repeatable(7, 0)) {
        puts("keypad position/repeatable C/Rust ABI mismatch"); ++failures;
    }

    /* flash 快照日志后端(d991_storage::flash_storage)。 */
    CHECK(size_flash_storage, sizeof(d991_flash_storage_t));
    CHECK(size_flash_storage_ops, sizeof(d991_flash_storage_ops_t));
    CHECK(off_flash_storage_extension_backend, offsetof(d991_flash_storage_t, extension_backend));
    CHECK(off_flash_storage_extension_available, offsetof(d991_flash_storage_t, extension_available));
    CHECK(off_flash_storage_pending_generation, offsetof(d991_flash_storage_t, pending_generation));
    if (D991_FLASH_STORAGE_SECTOR_SIZE != 16384u || D991_FLASH_STORAGE_SNAPSHOT_SIZE != 8192u ||
        D991_FLASH_STORAGE_MAIN_OFFSET != 1024u || D991_FLASH_STORAGE_SLOT0_BASE != 0x08004000u) {
        puts("flash storage geometry contract mismatch"); ++failures;
    }
    {
        d991_flash_storage_t fs;
        calc_storage_backend_t be;
        if (d991_flash_storage_init(&fs, NULL, NULL, &be) ||
            d991_flash_storage_init(NULL, NULL, NULL, &be)) {
            puts("flash storage init null-guard C/Rust ABI mismatch"); ++failures;
        }
    }

    /* 内存池域(d991_vm::memory_pool,含指针/函数指针字段与状态枚举)。 */
    CHECK(enum_status_memory, sizeof(d991_memory_status_t));
    CHECK(size_memory_pool, sizeof(d991_memory_pool_t));
    CHECK(off_memory_pool_psram, offsetof(d991_memory_pool_t, psram));
    CHECK(off_memory_pool_lock_enter, offsetof(d991_memory_pool_t, lock_enter));
    CHECK(off_memory_pool_objects, offsetof(d991_memory_pool_t, objects));
    CHECK(size_memory_object, sizeof(d991_memory_object_t));
    CHECK(off_memory_object_flags, offsetof(d991_memory_object_t, flags));
    CHECK(off_memory_object_used, offsetof(d991_memory_object_t, used));
    CHECK(off_memory_object_owner, offsetof(d991_memory_object_t, owner));
    CHECK(size_memory_stats, sizeof(d991_memory_stats_t));
    CHECK(size_memory_owner_stats, sizeof(d991_memory_owner_stats_t));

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
    /* control_lib:布局尺寸 + 五个 Mason 容量宏(主机测试用默认容量;
     * 固件构建的裁剪容量由 cargo feature control-trim 同步)。 */
    CHECK(size_clib_routh, sizeof(clib_routh_result_t));
    CHECK(size_clib_mason_result, sizeof(clib_mason_result_t));
    CHECK(size_clib_mason_path, sizeof(clib_mason_path_t));
    CHECK(size_clib_root_workspace, sizeof(clib_root_workspace_t));
    CHECK(size_clib_step_response, sizeof(clib_step_response_t));
    CHECK(clib_capacity_nodes, CLIB_MAX_NODES);
    CHECK(clib_capacity_edges, CLIB_MAX_EDGES);
    CHECK(clib_capacity_paths, CLIB_MAX_PATHS);
    CHECK(clib_capacity_loops, CLIB_MAX_LOOPS);
    CHECK(clib_capacity_terms, CLIB_MAX_TERMS);
    CHECK(size_decimal_matrix_v1, sizeof(calc_decimal_matrix_v1_t));
    CHECK(align_decimal_matrix_v1, _Alignof(calc_decimal_matrix_v1_t));
    CHECK(off_decimal_matrix_v1_value, offsetof(calc_decimal_matrix_v1_t, value));

    {
        const d991_ui_cell_input_t input={55,11,24,-7,0,-6,-2,1,1};
        d991_ui_cell_geometry_t cell={0};
        d991_ui_cell_geometry(&input,&cell);
        if(cell.text_x!=28 || cell.baseline!=8 || cell.text_width!=52 ||
           cell.caret_x!=53 || cell.caret_y!=2 || cell.caret_height!=5 || cell.draw_caret!=1) {
            puts("cell geometry C/Rust ABI mismatch");++failures;
        }
    }
    {
        uint8_t current[1536]={0},sent[1536]={0};
        d991_lcd_diff_plan_t plan={0};
        current[0]=1;current[1535]=0x80;
        d991_ui_lcd_diff(current,sent,&plan);
        if(plan.pages[0].first!=0 || plan.pages[0].end!=1 ||
           plan.pages[7].first!=191 || plan.pages[7].end!=192 || plan.pages[1].end!=0) {
            puts("LCD diff C/Rust ABI mismatch");++failures;
        }
    }
    {
        const d991_ink_layout_input_t in={38,13,1,-7,29,0,1,1};
        d991_ink_layout_t out={0};d991_ui_align_ink(&in,&out);
        if(out.fits!=1||out.x!=3||out.baseline!=9) {puts("ink alignment C/Rust ABI mismatch");++failures;}
    }
    {
        const d991_ui_table_input_t input={192,63,14,12,24,2,1,2};
        d991_ui_table_cell_t cell={0};d991_ui_table_cell(&input,&cell);
        if(cell.x!=109||cell.y!=27||cell.width!=83||cell.height!=11) {
            puts("table geometry C/Rust ABI mismatch");++failures;
        }
    }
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

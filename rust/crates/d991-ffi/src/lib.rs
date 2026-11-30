//! D991 Rust 固件库的 C 链接入口。
//!
//! 该 crate 唯一职责是把 d991-engine / d991-storage / d991-vm 打包成一个
//! `libd991_ffi.a` 静态库,供 keil_project(GCC Ninja 固件)与 driver/tests
//! (主机 CTest)链接。所有 C ABI 符号(`#[no_mangle]` 函数)在各成员 crate
//! 内定义,这里只做聚合、panic 处理与 ABI 布局探针。
//!
//! 主机端同样以 no_std 构建:unwind 平台上 no_std 静态库要求
//! `panic = "abort"`(见工作区 Cargo.toml 的 release profile);C 侧代码
//! 从不向 Rust 展开。
#![cfg_attr(not(test), no_std)]

pub use d991_control;
pub use d991_control_doc;
pub use d991_engine;
pub use d991_sched;
pub use d991_ui_nav;
pub use d991_storage;
pub use d991_typeset;
pub use d991_ui;
pub use d991_vm;

// 主 SRAM 与 CCM 均已占满,panic 处理器不占用任何 RAM:
// 停机后表现为屏幕冻结,SWD halt 时的 PC 可按 ELF 定位到本符号。
// 主机版 no_std 静态库同样需要它(release profile 已设 panic=abort)。
//
// ARM 固件版:停机前把诊断字写入 CCM 执行池尾部(SWD 可读)。
// 该 16 字节属于 extension_ram_storage 的末尾:无扩展运行时是归零的
// 池内存,写入无副作用;扩展运行中发生 panic 时设备本身已停机,
// 与静默冻结相比是纯收益。主机版绝不能写绝对地址,保持纯停机。
#[cfg(not(test))]
#[panic_handler]
fn panic(info: &core::panic::PanicInfo) -> ! {
    #[cfg(target_arch = "arm")]
    {
        const PANIC_DIAG_ADDRESS: *mut u32 = 0x1000_BFF0 as *mut u32;
        const PANIC_MAGIC: u32 = 0xD001_0001;
        let mut line = 0u32;
        let mut column = 0u32;
        if let Some(location) = info.location() {
            line = location.line() as u32;
            column = location.column() as u32;
        }
        unsafe {
            core::ptr::write_volatile(PANIC_DIAG_ADDRESS, PANIC_MAGIC);
            core::ptr::write_volatile(PANIC_DIAG_ADDRESS.add(1), line);
            core::ptr::write_volatile(PANIC_DIAG_ADDRESS.add(2), column);
            core::ptr::write_volatile(PANIC_DIAG_ADDRESS.add(3), 0);
        }
    }
    loop {}
}

/// 宿主端 unwind 表里的 `rust_eh_personality` 引用来自按 unwind 预编译的
/// core;panic=abort 且 C 侧从不展开,该例程不会被真正调用,提供空实现仅
/// 为满足最终 C 链接。固件目标(target_os = "none")没有此类引用。
#[cfg(all(not(test), not(target_os = "none")))]
#[no_mangle]
pub extern "C" fn rust_eh_personality() {}

/// 集成里程碑占位符号:验证 cargo→CMake→ELF 链路时用
/// `-Wl,--undefined=d991_rust_build_id` 强制保留。
#[no_mangle]
pub extern "C" fn d991_rust_build_id() -> u32 {
    0x00525354 /* "RST" */
}

// ---------------------------------------------------------------------------
// ABI 布局探针:driver/tests/test_abi_layout.c 用 C 侧 sizeof/offsetof
// 逐一比对,防止两侧结构体布局漂移(枚举宽度、填充、字段顺序)。
// ---------------------------------------------------------------------------

/// 与 test_abi_layout.c 中的 `d991_abi_probe_t` 保持字段一致。
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct D991AbiProbe {
    pub enum_status: u32,
    pub size_engine: u32,
    pub off_engine_angle: u32,
    pub off_engine_ans: u32,
    pub off_engine_complex_ans: u32,
    pub off_engine_variable: u32,
    pub off_engine_extra_variable: u32,
    pub off_engine_random_state: u32,
    pub off_engine_matrix: u32,
    pub off_engine_matrix_ans: u32,
    pub off_engine_vector: u32,
    pub off_engine_vector_ans: u32,
    pub off_engine_statistics: u32,
    pub off_engine_display_settings: u32,
    pub size_decimal: u32,
    pub off_engine_decimal_ans: u32,
    pub off_engine_decimal_variable: u32,
    pub off_engine_decimal_extra_variable: u32,
    pub off_engine_decimal_valid_mask: u32,
    pub off_engine_decimal_vector_ans: u32,
    pub off_engine_decimal_vector_ans_valid: u32,
    pub size_decimal_compact: u32,
    pub off_engine_decimal_vector: u32,
    pub off_engine_decimal_vector_valid_mask: u32,
    pub size_display_settings: u32,
    pub size_matrix: u32,
    pub size_vector: u32,
    pub size_statistics: u32,
    pub size_error_info: u32,
    pub off_error_info_position: u32,
    pub size_equation_solution: u32,
    pub size_engine_capabilities: u32,
    pub off_engine_capabilities_feature_flags: u32,
    pub off_engine_capabilities_reserved: u32,
    pub size_storage: u32,
    pub off_storage_backend: u32,
    pub off_storage_allocator: u32,
    pub off_storage_next_generation: u32,
    pub size_storage_backend: u32,
    pub size_storage_allocator: u32,
    pub size_storage_info: u32,
    pub size_basic_ime_state: u32,
    pub size_system_key_state: u32,
    pub off_system_key_suppressed_row: u32,
    pub size_input_queue: u32,
    pub off_input_queue_head: u32,
    pub off_input_queue_tail: u32,
    pub off_input_queue_dropped: u32,
    pub enum_status_memory: u32,
    pub size_memory_pool: u32,
    pub off_memory_pool_psram: u32,
    pub off_memory_pool_lock_enter: u32,
    pub off_memory_pool_objects: u32,
    pub size_memory_object: u32,
    pub off_memory_object_flags: u32,
    pub off_memory_object_used: u32,
    pub off_memory_object_owner: u32,
    pub size_memory_stats: u32,
    pub size_memory_owner_stats: u32,
    pub enum_native_reloc_type: u32,
    pub enum_native_package_status: u32,
    pub size_native_package_reader: u32,
    pub size_native_package: u32,
    pub off_native_package_display_name: u32,
    pub off_native_package_source_path: u32,
    pub size_native_image: u32,
    pub size_native_input_event: u32,
    pub size_native_canvas: u32,
    pub size_native_api: u32,
    pub size_native_descriptor: u32,
    pub off_native_descriptor_init: u32,
    pub size_native_runtime_config: u32,
    pub size_native_runtime: u32,
    pub off_native_runtime_descriptor_storage: u32,
    pub size_clib_routh: u32,
    pub size_clib_mason_result: u32,
    pub size_clib_mason_path: u32,
    pub size_clib_root_workspace: u32,
    pub size_clib_step_response: u32,
    pub clib_capacity_nodes: u32,
    pub clib_capacity_edges: u32,
    pub clib_capacity_paths: u32,
    pub clib_capacity_loops: u32,
    pub clib_capacity_terms: u32,
    pub size_decimal_matrix_v1: u32,
    pub align_decimal_matrix_v1: u32,
    pub off_decimal_matrix_v1_value: u32,
    pub size_keypad: u32,
    pub size_keypad_bus: u32,
    pub size_keypad_repeat: u32,
    pub off_keypad_bus_probe_pressed: u32,
    pub off_keypad_stable_columns: u32,
    pub off_keypad_candidate_columns: u32,
    pub off_keypad_debounce: u32,
    pub off_keypad_repeat_next_repeat_ms: u32,
    pub off_keypad_repeat_interval_ms: u32,
    pub size_flash_storage: u32,
    pub size_flash_storage_ops: u32,
    pub off_flash_storage_extension_backend: u32,
    pub off_flash_storage_extension_available: u32,
    pub off_flash_storage_pending_generation: u32,
}

/// 返回 Rust 侧的全部 ABI 布局常量。
#[no_mangle]
pub extern "C" fn d991_ffi_abi_probe() -> D991AbiProbe {
    use core::mem::{offset_of, size_of};
    use d991_control as control;
    use d991_engine as engine;
    use d991_storage as storage;
    use d991_ui as ui;
    use d991_vm as vm;

    D991AbiProbe {
        enum_status: size_of::<engine::CalcStatus>() as u32,
        size_engine: size_of::<engine::CalculatorEngine>() as u32,
        off_engine_angle: offset_of!(engine::CalculatorEngine, angle) as u32,
        off_engine_ans: offset_of!(engine::CalculatorEngine, ans) as u32,
        off_engine_complex_ans: offset_of!(engine::CalculatorEngine, complex_ans) as u32,
        off_engine_variable: offset_of!(engine::CalculatorEngine, variable) as u32,
        off_engine_extra_variable: offset_of!(engine::CalculatorEngine, extra_variable) as u32,
        off_engine_random_state: offset_of!(engine::CalculatorEngine, random_state) as u32,
        off_engine_matrix: offset_of!(engine::CalculatorEngine, matrix) as u32,
        off_engine_matrix_ans: offset_of!(engine::CalculatorEngine, matrix_ans) as u32,
        off_engine_vector: offset_of!(engine::CalculatorEngine, vector) as u32,
        off_engine_vector_ans: offset_of!(engine::CalculatorEngine, vector_ans) as u32,
        off_engine_statistics: offset_of!(engine::CalculatorEngine, statistics) as u32,
        off_engine_display_settings: offset_of!(engine::CalculatorEngine, display_settings) as u32,
        size_decimal: size_of::<engine::decimal::Decimal>() as u32,
        off_engine_decimal_ans: offset_of!(engine::CalculatorEngine, decimal_ans) as u32,
        off_engine_decimal_variable: offset_of!(engine::CalculatorEngine, decimal_variable) as u32,
        off_engine_decimal_extra_variable: offset_of!(
            engine::CalculatorEngine,
            decimal_extra_variable
        ) as u32,
        off_engine_decimal_valid_mask: offset_of!(engine::CalculatorEngine, decimal_valid_mask)
            as u32,
        off_engine_decimal_vector_ans: offset_of!(
            engine::CalculatorEngine, decimal_vector_ans) as u32,
        off_engine_decimal_vector_ans_valid: offset_of!(
            engine::CalculatorEngine, decimal_vector_ans_valid) as u32,
        size_decimal_compact: size_of::<engine::CalcDecimalCompact>() as u32,
        off_engine_decimal_vector: offset_of!(
            engine::CalculatorEngine, decimal_vector) as u32,
        off_engine_decimal_vector_valid_mask: offset_of!(
            engine::CalculatorEngine, decimal_vector_valid_mask) as u32,
        size_display_settings: size_of::<engine::CalcDisplaySettings>() as u32,
        size_matrix: size_of::<engine::CalcMatrix>() as u32,
        size_vector: size_of::<engine::CalcVector>() as u32,
        size_statistics: size_of::<engine::CalcStatistics>() as u32,
        size_error_info: size_of::<engine::CalcErrorInfo>() as u32,
        off_error_info_position: offset_of!(engine::CalcErrorInfo, position) as u32,
        size_equation_solution: size_of::<engine::CalcEquationSolution>() as u32,
        size_engine_capabilities: size_of::<engine::CalcEngineCapabilities>() as u32,
        off_engine_capabilities_feature_flags: offset_of!(
            engine::CalcEngineCapabilities,
            feature_flags
        ) as u32,
        off_engine_capabilities_reserved: offset_of!(engine::CalcEngineCapabilities, reserved)
            as u32,
        size_storage: size_of::<storage::CalculatorStorage>() as u32,
        off_storage_backend: offset_of!(storage::CalculatorStorage, backend) as u32,
        off_storage_allocator: offset_of!(storage::CalculatorStorage, allocator) as u32,
        off_storage_next_generation: offset_of!(storage::CalculatorStorage, next_generation) as u32,
        size_storage_backend: size_of::<storage::CalcStorageBackend>() as u32,
        size_storage_allocator: size_of::<storage::CalcStorageAllocator>() as u32,
        size_storage_info: size_of::<storage::CalcStorageInfo>() as u32,
        size_basic_ime_state: size_of::<ui::D991BasicImeState>() as u32,
        size_system_key_state: size_of::<ui::D991SystemKeyState>() as u32,
        off_system_key_suppressed_row: offset_of!(ui::D991SystemKeyState, suppressed_row) as u32,
        size_input_queue: size_of::<ui::D991InputQueue>() as u32,
        off_input_queue_head: offset_of!(ui::D991InputQueue, head) as u32,
        off_input_queue_tail: offset_of!(ui::D991InputQueue, tail) as u32,
        off_input_queue_dropped: offset_of!(ui::D991InputQueue, dropped) as u32,
        enum_status_memory: size_of::<vm::D991MemoryStatus>() as u32,
        size_memory_pool: size_of::<vm::D991MemoryPool>() as u32,
        off_memory_pool_psram: offset_of!(vm::D991MemoryPool, psram) as u32,
        off_memory_pool_lock_enter: offset_of!(vm::D991MemoryPool, lock_enter) as u32,
        off_memory_pool_objects: offset_of!(vm::D991MemoryPool, objects) as u32,
        size_memory_object: size_of::<vm::D991MemoryObject>() as u32,
        off_memory_object_flags: offset_of!(vm::D991MemoryObject, flags) as u32,
        off_memory_object_used: offset_of!(vm::D991MemoryObject, used) as u32,
        off_memory_object_owner: offset_of!(vm::D991MemoryObject, owner) as u32,
        size_memory_stats: size_of::<vm::D991MemoryStats>() as u32,
        size_memory_owner_stats: size_of::<vm::D991MemoryOwnerStats>() as u32,
        // native 扩展域(d991_vm::native_package / native_runtime)。
        enum_native_reloc_type: size_of::<vm::native_package::D991NativeRelocationType>() as u32,
        enum_native_package_status: size_of::<vm::native_package::D991NativePackageStatus>() as u32,
        size_native_package_reader: size_of::<vm::native_package::D991NativePackageReader>() as u32,
        size_native_package: size_of::<vm::native_package::D991NativePackage>() as u32,
        off_native_package_display_name: offset_of!(
            vm::native_package::D991NativePackage,
            display_name
        ) as u32,
        off_native_package_source_path: offset_of!(
            vm::native_package::D991NativePackage,
            source_path
        ) as u32,
        size_native_image: size_of::<vm::native_package::D991NativeImage>() as u32,
        size_native_input_event: size_of::<vm::native_runtime::D991NativeInputEvent>() as u32,
        size_native_canvas: size_of::<vm::native_runtime::D991NativeCanvas>() as u32,
        size_native_api: size_of::<vm::native_runtime::D991NativeApi>() as u32,
        size_native_descriptor: size_of::<vm::native_runtime::D991NativeDescriptor>() as u32,
        off_native_descriptor_init: offset_of!(vm::native_runtime::D991NativeDescriptor, init)
            as u32,
        size_native_runtime_config: size_of::<vm::native_runtime::D991NativeRuntimeConfig>() as u32,
        size_native_runtime: size_of::<vm::native_runtime::D991NativeRuntime>() as u32,
        off_native_runtime_descriptor_storage: offset_of!(
            vm::native_runtime::D991NativeRuntime,
            descriptor_storage
        ) as u32,
        // control_lib 域(d991_control;C 契约 driver/control_native/include/control_lib.h)。
        // 五个容量值同时校验:固件构建(control-trim)与主机构建(默认)各自
        // 与编译 C 侧时使用的 CLIB_MAX_* 宏一致。
        size_clib_routh: size_of::<control::ClbRouthResult>() as u32,
        size_clib_mason_result: size_of::<control::ClbMasonResult>() as u32,
        size_clib_mason_path: size_of::<control::ClbMasonPath>() as u32,
        size_clib_root_workspace: size_of::<control::analysis::ClbRootWorkspace>() as u32,
        size_clib_step_response: size_of::<control::analysis::ClbStepResponse>() as u32,
        clib_capacity_nodes: control::CLIB_MAX_NODES as u32,
        clib_capacity_edges: control::CLIB_MAX_EDGES as u32,
        clib_capacity_paths: control::CLIB_MAX_PATHS as u32,
        clib_capacity_loops: control::CLIB_MAX_LOOPS as u32,
        clib_capacity_terms: control::CLIB_MAX_TERMS as u32,
        size_decimal_matrix_v1: size_of::<engine::CalcDecimalMatrix>() as u32,
        align_decimal_matrix_v1: core::mem::align_of::<engine::CalcDecimalMatrix>() as u32,
        off_decimal_matrix_v1_value: offset_of!(engine::CalcDecimalMatrix, value) as u32,
        // keypad 域(d991_ui::keypad;C 契约 driver/d991_keypad.h)。
        size_keypad: size_of::<ui::D991Keypad>() as u32,
        size_keypad_bus: size_of::<ui::D991KeypadBus>() as u32,
        size_keypad_repeat: size_of::<ui::D991KeypadRepeat>() as u32,
        off_keypad_bus_probe_pressed: offset_of!(ui::D991KeypadBus, probe_pressed) as u32,
        off_keypad_stable_columns: offset_of!(ui::D991Keypad, stable_columns) as u32,
        off_keypad_candidate_columns: offset_of!(ui::D991Keypad, candidate_columns) as u32,
        off_keypad_debounce: offset_of!(ui::D991Keypad, debounce) as u32,
        off_keypad_repeat_next_repeat_ms: offset_of!(ui::D991KeypadRepeat, next_repeat_ms) as u32,
        off_keypad_repeat_interval_ms: offset_of!(ui::D991KeypadRepeat, repeat_interval_ms) as u32,
        // flash 快照日志后端(d991_storage::flash_storage;C 契约 d991_flash_storage.h)。
        size_flash_storage: size_of::<storage::flash_storage::D991FlashStorage>() as u32,
        size_flash_storage_ops: size_of::<storage::flash_storage::D991FlashStorageOps>() as u32,
        off_flash_storage_extension_backend: offset_of!(
            storage::flash_storage::D991FlashStorage,
            extension_backend
        ) as u32,
        off_flash_storage_extension_available: offset_of!(
            storage::flash_storage::D991FlashStorage,
            extension_available
        ) as u32,
        off_flash_storage_pending_generation: offset_of!(
            storage::flash_storage::D991FlashStorage,
            pending_generation
        ) as u32,
    }
}

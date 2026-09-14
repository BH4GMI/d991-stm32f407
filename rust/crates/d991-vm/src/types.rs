//! d991_program_package.h / d991_program_vm.h / d991_program_runtime.h 的
//! `#[repr(C)]` 镜像类型与常量。
#![allow(dead_code)]

use core::ffi::c_char;
use core::ffi::c_void;

// ---------------------------------------------------------------------------
// 包头常量与权限
// ---------------------------------------------------------------------------

pub const D991_PROGRAM_PACKAGE_HEADER_SIZE: usize = 64;
pub const D991_PROGRAM_PACKAGE_NAME_CAPACITY: usize = 32;
pub const D991_PROGRAM_PACKAGE_MAX_SIZE: u32 = 5 * 1024 * 1024;
pub const D991_PROGRAM_VM_ABI: u16 = 1;
pub const D991_PROGRAM_PERMISSION_MASK: u16 = 0x07ff;
pub const D991_PROGRAM_SOURCE_PATH_CAPACITY: usize = 260;
pub const D991_PROGRAM_DEFAULT_RAM_SIZE: u32 = 2048;
pub const D991_PROGRAM_DEFAULT_STACK_WORDS: u16 = 64;
pub const D991_PROGRAM_DEFAULT_CALL_DEPTH: u16 = 16;
pub const D991_PROGRAM_MIN_RAM_SIZE: u32 = 1;

pub const D991_PROGRAM_PERMISSION_CALC: u16 = 0x0001;
pub const D991_PROGRAM_PERMISSION_DRAW: u16 = 0x0002;
pub const D991_PROGRAM_PERMISSION_INPUT: u16 = 0x0004;
pub const D991_PROGRAM_PERMISSION_RESOURCE_READ: u16 = 0x0008;
pub const D991_PROGRAM_PERMISSION_KV: u16 = 0x0010;
pub const D991_PROGRAM_PERMISSION_GPIO: u16 = 0x0020;
pub const D991_PROGRAM_PERMISSION_CLOCK: u16 = 0x0040;
pub const D991_PROGRAM_PERMISSION_MATH: u16 = 0x0080;
pub const D991_PROGRAM_PERMISSION_COMM: u16 = 0x0100;
pub const D991_PROGRAM_PERMISSION_FILES: u16 = 0x0200;
pub const D991_PROGRAM_PERMISSION_MEMORY: u16 = 0x0400;

macro_rules! c_enum {
    ($(#[$meta:meta])* $name:ident { $($variant:ident $(= $value:expr)?),* $(,)? }) => {
        $(#[$meta])*
        #[cfg_attr(target_arch = "arm", repr(u8))]
        #[cfg_attr(not(target_arch = "arm"), repr(i32))]
        #[derive(Clone, Copy, PartialEq, Eq, Debug)]
        pub enum $name { $($variant $(= $value)?),* }
    };
}

c_enum! {
    /// `d991_program_package_status_t`
    D991ProgramPackageStatus {
        Ok = 0,
        ErrorArgument,
        ErrorIo,
        ErrorMagic,
        ErrorFormat,
        ErrorCrc,
        ErrorBounds,
        ErrorAbi,
        ErrorPermission,
        ErrorUtf8,
    }
}

pub type D991ProgramPackageReadFn =
    Option<unsafe extern "C" fn(context: *mut c_void, offset: u32, data: *mut u8, length: usize) -> bool>;

/// `d991_program_package_reader_t`
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct D991ProgramPackageReader {
    pub context: *mut c_void,
    pub size: u32,
    pub read: D991ProgramPackageReadFn,
}

/// `d991_program_package_t`(含 loader 填充的 source_path 元数据)
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct D991ProgramPackage {
    pub program_id: u32,
    pub permissions: u16,
    pub code_offset: u32,
    pub code_length: u32,
    pub resource_offset: u32,
    pub resource_length: u32,
    pub ram_size: u32,
    pub stack_words: u16,
    pub call_depth: u16,
    pub abi: u16,
    pub display_name: [c_char; D991_PROGRAM_PACKAGE_NAME_CAPACITY],
    pub source_path: [c_char; D991_PROGRAM_SOURCE_PATH_CAPACITY],
}

// ---------------------------------------------------------------------------
// VM
// ---------------------------------------------------------------------------

pub const D991_PROGRAM_VM_INSTRUCTION_BUDGET: u32 = 20000;
pub const D991_PROGRAM_VM_CODE_COPY_MAX: i32 = 256;

c_enum! {
    /// `d991_program_vm_status_t`(Cancelled/Yielded 在数组表之外)
    D991ProgramVmStatus {
        Ok = 0,
        Halted,
        ErrorArgument,
        ErrorIo,
        ErrorFormat,
        ErrorOpcode,
        ErrorStack,
        ErrorCallDepth,
        ErrorDivideByZero,
        ErrorPermission,
        ErrorBudget,
        Cancelled,
        Yielded,
    }
}

/// ABI 1 指令码。
pub const D991_VM_OP_HALT: u8 = 0x00;
pub const D991_VM_OP_PUSH_I32: u8 = 0x01;
pub const D991_VM_OP_ADD: u8 = 0x02;
pub const D991_VM_OP_SUB: u8 = 0x03;
pub const D991_VM_OP_MUL: u8 = 0x04;
pub const D991_VM_OP_DIV: u8 = 0x05;
pub const D991_VM_OP_MOD: u8 = 0x06;
pub const D991_VM_OP_NEG: u8 = 0x07;
pub const D991_VM_OP_DUP: u8 = 0x08;
pub const D991_VM_OP_DROP: u8 = 0x09;
pub const D991_VM_OP_LOAD8: u8 = 0x0a;
pub const D991_VM_OP_STORE8: u8 = 0x0b;
pub const D991_VM_OP_JUMP: u8 = 0x10;
pub const D991_VM_OP_JUMP_ZERO: u8 = 0x11;
pub const D991_VM_OP_CALL: u8 = 0x12;
pub const D991_VM_OP_RETURN: u8 = 0x13;
pub const D991_VM_OP_SYSTEM: u8 = 0x20;
pub const D991_VM_OP_LOAD8_32: u8 = 0x21;
pub const D991_VM_OP_STORE8_32: u8 = 0x22;
pub const D991_VM_OP_EQ: u8 = 0x23;
pub const D991_VM_OP_LT: u8 = 0x24;
pub const D991_VM_OP_AND: u8 = 0x25;
pub const D991_VM_OP_OR: u8 = 0x26;
pub const D991_VM_OP_XOR: u8 = 0x27;
pub const D991_VM_OP_NOT: u8 = 0x28;
pub const D991_VM_OP_SHL: u8 = 0x29;
pub const D991_VM_OP_SHR: u8 = 0x2a;
pub const D991_VM_OP_ADD_CHECKED: u8 = 0x2b;
pub const D991_VM_OP_SUB_CHECKED: u8 = 0x2c;
pub const D991_VM_OP_MUL_CHECKED: u8 = 0x2d;
pub const D991_VM_OP_DIV_CHECKED: u8 = 0x2e;
pub const D991_VM_OP_MOD_CHECKED: u8 = 0x2f;
pub const D991_VM_OP_PUSH_F64: u8 = 0x30;
pub const D991_VM_OP_F64_ADD: u8 = 0x31;
pub const D991_VM_OP_F64_SUB: u8 = 0x32;
pub const D991_VM_OP_F64_MUL: u8 = 0x33;
pub const D991_VM_OP_F64_DIV: u8 = 0x34;
pub const D991_VM_OP_F64_NEG: u8 = 0x35;
pub const D991_VM_OP_F64_CMP: u8 = 0x36;
pub const D991_VM_OP_I32_TO_F64: u8 = 0x37;
pub const D991_VM_OP_F64_TO_I32: u8 = 0x38;
pub const D991_VM_OP_YIELD: u8 = 0x39;
pub const D991_VM_OP_ERROR_GET: u8 = 0x3a;
pub const D991_VM_OP_ERROR_CLEAR: u8 = 0x3b;
pub const D991_VM_OP_SWAP: u8 = 0x3c;
pub const D991_VM_OP_OVER: u8 = 0x3d;
pub const D991_VM_OP_F64_DUP: u8 = 0x3e;
pub const D991_VM_OP_F64_DROP: u8 = 0x3f;
pub const D991_VM_OP_LOAD_I32: u8 = 0x40;
pub const D991_VM_OP_STORE_I32: u8 = 0x41;
pub const D991_VM_OP_LOAD_F64: u8 = 0x42;
pub const D991_VM_OP_STORE_F64: u8 = 0x43;
pub const D991_VM_OP_LOAD8_INDIRECT: u8 = 0x44;
pub const D991_VM_OP_STORE8_INDIRECT: u8 = 0x45;
pub const D991_VM_OP_LOAD_I32_INDIRECT: u8 = 0x46;
pub const D991_VM_OP_STORE_I32_INDIRECT: u8 = 0x47;
pub const D991_VM_OP_LOAD_F64_INDIRECT: u8 = 0x48;
pub const D991_VM_OP_STORE_F64_INDIRECT: u8 = 0x49;
pub const D991_VM_OP_JUMP32: u8 = 0x4a;
pub const D991_VM_OP_JUMP_ZERO32: u8 = 0x4b;
pub const D991_VM_OP_CALL32: u8 = 0x4c;
pub const D991_VM_OP_F64_ABS: u8 = 0x4d;
pub const D991_VM_OP_F64_SQRT: u8 = 0x4e;
pub const D991_VM_OP_F64_EXP: u8 = 0x4f;
pub const D991_VM_OP_F64_LOG: u8 = 0x50;
pub const D991_VM_OP_F64_SIN: u8 = 0x51;
pub const D991_VM_OP_F64_COS: u8 = 0x52;
pub const D991_VM_OP_F64_ATAN2: u8 = 0x53;
pub const D991_VM_OP_F64_POW: u8 = 0x54;
pub const D991_VM_OP_CODE_COPY: u8 = 0x55;
pub const D991_VM_OP_EXIT_HANDLER_SET: u8 = 0x56;
pub const D991_VM_OP_EXIT: u8 = 0x57;

/// SYSTEM 调用号。
pub const D991_VM_SYSTEM_CALC_EVAL: u8 = 0;
pub const D991_VM_SYSTEM_DRAW_TEXT: u8 = 1;
pub const D991_VM_SYSTEM_READ_KEY: u8 = 2;
pub const D991_VM_SYSTEM_READ_RESOURCE: u8 = 3;
pub const D991_VM_SYSTEM_KV_GET: u8 = 4;
pub const D991_VM_SYSTEM_KV_SET: u8 = 5;
pub const D991_VM_SYSTEM_GPIO_CONFIGURE: u8 = 6;
pub const D991_VM_SYSTEM_GPIO_WRITE: u8 = 7;
pub const D991_VM_SYSTEM_GPIO_READ: u8 = 8;
pub const D991_VM_SYSTEM_CLOCK_SET: u8 = 9;
pub const D991_VM_SYSTEM_CLOCK_GET: u8 = 10;
pub const D991_VM_SYSTEM_MATH_EXEC: u8 = 11;
pub const D991_VM_SYSTEM_STRING_FORMAT: u8 = 12;
pub const D991_VM_SYSTEM_BIGINT_EXEC: u8 = 13;
pub const D991_VM_SYSTEM_CANVAS_CLEAR: u8 = 14;
pub const D991_VM_SYSTEM_CANVAS_PIXEL: u8 = 15;
pub const D991_VM_SYSTEM_CANVAS_LINE: u8 = 16;
pub const D991_VM_SYSTEM_CANVAS_RECT: u8 = 17;
pub const D991_VM_SYSTEM_CANVAS_TEXT: u8 = 18;
pub const D991_VM_SYSTEM_CANVAS_BLIT: u8 = 19;
pub const D991_VM_SYSTEM_CANVAS_PRESENT: u8 = 20;
pub const D991_VM_SYSTEM_INPUT_POLL: u8 = 21;
pub const D991_VM_SYSTEM_UI_TITLE: u8 = 22;
pub const D991_VM_SYSTEM_UART_CONFIGURE: u8 = 23;
pub const D991_VM_SYSTEM_UART_WRITE: u8 = 24;
pub const D991_VM_SYSTEM_UART_READ: u8 = 25;
pub const D991_VM_SYSTEM_UART_CLOSE: u8 = 26;
pub const D991_VM_SYSTEM_FILE_READ: u8 = 27;
pub const D991_VM_SYSTEM_INPUT_STATE: u8 = 28;
pub const D991_VM_SYSTEM_TIME_MILLIS: u8 = 29;
pub const D991_VM_SYSTEM_INPUT_POLL_TIMED: u8 = 30;
pub const D991_VM_SYSTEM_MEMORY_ALLOC: u8 = 31;
pub const D991_VM_SYSTEM_MEMORY_FREE: u8 = 32;
pub const D991_VM_SYSTEM_MEMORY_READ: u8 = 33;
pub const D991_VM_SYSTEM_MEMORY_WRITE: u8 = 34;
pub const D991_VM_SYSTEM_MEMORY_SIZE: u8 = 35;
pub const D991_VM_SYSTEM_SPI_CONFIGURE: u8 = 36;
pub const D991_VM_SYSTEM_SPI_TRANSFER: u8 = 37;
pub const D991_VM_SYSTEM_SPI_CLOSE: u8 = 38;
pub const D991_VM_SYSTEM_EXTENSION_COUNT: u8 = 39;
pub const D991_VM_SYSTEM_EXTENSION_INFO: u8 = 40;
pub const D991_VM_SYSTEM_EXTENSION_OPEN: u8 = 41;
pub const D991_VM_SYSTEM_BASIC_IME: u8 = 42;
pub const D991_VM_SYSTEM_DOCUMENT_VIEW: u8 = 43;
pub const D991_VM_SYSTEM_CANVAS_POWER: u8 = 44;
pub const D991_VM_SYSTEM_CANVAS_LATEX: u8 = 45;

pub type D991ProgramVmSystemFn =
    Option<unsafe extern "C" fn(context: *mut c_void, vm: *mut D991ProgramVm, call: u8) -> D991ProgramVmStatus>;
pub type D991ProgramVmShouldStopFn = Option<unsafe extern "C" fn(context: *mut c_void) -> bool>;

/// `d991_program_vm_t`
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct D991ProgramVm {
    pub reader: D991ProgramPackageReader,
    pub package: D991ProgramPackage,
    pub system: D991ProgramVmSystemFn,
    pub system_context: *mut c_void,
    pub stack: *mut i32,
    pub calls: *mut u32,
    pub ram: *mut u8,
    pub stack_capacity: u32,
    pub call_capacity: u32,
    pub ram_size: u32,
    pub pc: u32,
    pub exit_handler: u32,
    pub last_error: i32,
    pub stack_count: u32,
    pub call_count: u32,
    pub running: bool,
}

/// `d991_program_registry_t`(capacity/count/rejected 为 size_t → usize)
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct D991ProgramRegistry {
    pub program: *mut D991ProgramPackage,
    pub capacity: usize,
    pub count: usize,
    pub rejected: usize,
}

// ---------------------------------------------------------------------------
// 运行时
// ---------------------------------------------------------------------------

pub type D991RuntimeAllocateFn =
    Option<unsafe extern "C" fn(context: *mut c_void, size: usize) -> *mut c_void>;
pub type D991RuntimeReleaseFn =
    Option<unsafe extern "C" fn(context: *mut c_void, memory: *mut c_void, size: usize)>;

/// `d991_runtime_allocator_t`
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct D991RuntimeAllocator {
    pub context: *mut c_void,
    pub allocate: D991RuntimeAllocateFn,
    pub release: D991RuntimeReleaseFn,
}

/// `d991_program_runtime_t`
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct D991ProgramRuntime {
    pub allocator: D991RuntimeAllocator,
    pub allocation: *mut c_void,
    pub allocation_size: usize,
    pub vm: *mut D991ProgramVm,
    pub code: *mut u8,
    pub code_length: u32,
    pub static_binding: bool,
    pub static_ram: *mut u8,
    pub static_ram_size: u32,
}

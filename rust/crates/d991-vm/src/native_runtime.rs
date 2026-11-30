//! d991_native_runtime.c 直译:native 镜像尺寸计算、入口解析与生命周期
//! (start/stop/event/step/render)。
//!
//! `d991_native_api.h` 只有类型定义(无对应 .c),其 `#[repr(C)]` 镜像
//! 一并放在本模块,布局由 test_abi_layout.c 锁定。镜像装载与重定位本体
//! 在 `native_package`(经 reader 回调流式读取);start 中的入口指针
//! 计算、描述符校验与错误路径逐行对应 C,失败路径统一 release 镜像。
#![allow(dead_code)]

use crate::native_package::{
    d991_native_package_apply_relocations, d991_native_package_load_image,
    d991_native_package_open, D991NativeImage, D991NativeImportResolverFn,
    D991NativePackage, D991NativePackageReader, D991NativePackageStatus,
};
use core::ffi::c_char;
use core::ffi::c_void;
use core::mem;
use core::ptr;

// ---------------------------------------------------------------------------
// d991_native_api.h 类型镜像(仅类型,无 C 实现)
// ---------------------------------------------------------------------------

/// `D991_NATIVE_API_VERSION`
pub const D991_NATIVE_API_VERSION: u32 = 1;
/// `D991_NATIVE_EVENT_CAPACITY`
pub const D991_NATIVE_EVENT_CAPACITY: usize = 32;

/// `d991_native_input_event_t`
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct D991NativeInputEvent {
    pub code: u32,
    pub timestamp_ms: u32,
}

/// `d991_native_canvas_t`
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct D991NativeCanvas {
    pub pixels: *mut u8,
    pub width: u16,
    pub height: u16,
    pub stride: u16,
    pub dirty_x: u16,
    pub dirty_y: u16,
    pub dirty_width: u16,
    pub dirty_height: u16,
}

/// `d991_native_context_t`(不透明前置声明)
#[repr(C)]
pub struct D991NativeContext {
    _opaque: [u8; 0],
}

/// `uint32_t (*)(void *context)`
pub type D991NativeMillisFn = Option<unsafe extern "C" fn(context: *mut c_void) -> u32>;
/// `bool (*)(void *context, d991_native_input_event_t *event)`
pub type D991NativeInputPollFn =
    Option<unsafe extern "C" fn(context: *mut c_void, event: *mut D991NativeInputEvent) -> bool>;
/// `uint64_t (*)(void *context)`
pub type D991NativeInputStateFn = Option<unsafe extern "C" fn(context: *mut c_void) -> u64>;
/// `bool (*)(void *context, bool black)`
pub type D991NativeCanvasClearFn =
    Option<unsafe extern "C" fn(context: *mut c_void, black: bool) -> bool>;
/// `bool (*)(void *context, x, y, width, height)`
pub type D991NativeCanvasPresentFn = Option<
    unsafe extern "C" fn(
        context: *mut c_void,
        x: u16,
        y: u16,
        width: u16,
        height: u16,
    ) -> bool,
>;
/// `bool (*)(void *context, x, y, text, length, black)`(canvas_text 与 canvas_latex 同形)
pub type D991NativeCanvasTextFn = Option<
    unsafe extern "C" fn(
        context: *mut c_void,
        x: i16,
        y: i16,
        text: *const c_char,
        length: usize,
        black: bool,
    ) -> bool,
>;
/// `bool (*)(void *context, offset, data, length)`
pub type D991NativeResourceReadFn = Option<
    unsafe extern "C" fn(
        context: *mut c_void,
        offset: u32,
        data: *mut c_void,
        length: usize,
    ) -> bool,
>;
/// `int32_t (*)(void *context, expression, length, result, capacity)`
pub type D991NativeCalcEvalFn = Option<
    unsafe extern "C" fn(
        context: *mut c_void,
        expression: *const c_char,
        length: usize,
        result: *mut c_char,
        capacity: usize,
    ) -> i32,
>;

/// `d991_native_api_t`
#[repr(C)]
pub struct D991NativeApi {
    pub version: u32,
    pub size: u32,
    pub millis: D991NativeMillisFn,
    pub input_poll: D991NativeInputPollFn,
    pub input_state: D991NativeInputStateFn,
    pub canvas_clear: D991NativeCanvasClearFn,
    pub canvas_present: D991NativeCanvasPresentFn,
    pub canvas_text: D991NativeCanvasTextFn,
    pub canvas_latex: D991NativeCanvasTextFn,
    pub resource_read: D991NativeResourceReadFn,
    pub calc_eval: D991NativeCalcEvalFn,
    pub context: *mut c_void,
}

/// `bool (*)(d991_native_context_t *, const d991_native_api_t *)`
pub type D991NativeInitFn =
    Option<unsafe extern "C" fn(context: *mut D991NativeContext, api: *const D991NativeApi) -> bool>;
/// `void (*)(d991_native_context_t *, const d991_native_input_event_t *)`
pub type D991NativeOnEventFn = Option<
    unsafe extern "C" fn(context: *mut D991NativeContext, event: *const D991NativeInputEvent),
>;
/// `void (*)(d991_native_context_t *)`
pub type D991NativeStepFn = Option<unsafe extern "C" fn(context: *mut D991NativeContext)>;
/// `void (*)(d991_native_context_t *, d991_native_canvas_t *)`
pub type D991NativeRenderFn =
    Option<unsafe extern "C" fn(context: *mut D991NativeContext, canvas: *mut D991NativeCanvas)>;
/// `void (*)(d991_native_context_t *)`
pub type D991NativeShutdownFn = Option<unsafe extern "C" fn(context: *mut D991NativeContext)>;

/// `d991_native_descriptor_t`
#[repr(C)]
#[derive(Clone, Copy)]
pub struct D991NativeDescriptor {
    pub api_version: u32,
    pub context_size: u32,
    pub flags: u32,
    pub init: D991NativeInitFn,
    pub on_event: D991NativeOnEventFn,
    pub step: D991NativeStepFn,
    pub render: D991NativeRenderFn,
    pub shutdown: D991NativeShutdownFn,
}

/// `d991_native_descriptor_fn`
pub type D991NativeDescriptorFn = unsafe extern "C" fn() -> *const D991NativeDescriptor;

// ---------------------------------------------------------------------------
// d991_native_runtime.h 类型镜像
// ---------------------------------------------------------------------------

/// `d991_native_alloc_fn`
pub type D991NativeAllocFn =
    Option<unsafe extern "C" fn(context: *mut c_void, size: usize) -> *mut c_void>;
/// `d991_native_free_fn`
pub type D991NativeFreeFn =
    Option<unsafe extern "C" fn(context: *mut c_void, memory: *mut c_void, size: usize)>;

/// `d991_native_runtime_config_t`
#[repr(C)]
#[derive(Clone, Copy)]
pub struct D991NativeRuntimeConfig {
    pub reader: D991NativePackageReader,
    pub resolve_import: D991NativeImportResolverFn,
    pub resolve_context: *mut c_void,
    pub api: *const D991NativeApi,
    pub allocate: D991NativeAllocFn,
    pub release: D991NativeFreeFn,
    pub memory_context: *mut c_void,
    pub target_mask: u16,
}

/// `d991_native_runtime_t`
#[repr(C)]
#[derive(Clone, Copy)]
pub struct D991NativeRuntime {
    pub package: D991NativePackage,
    pub image: D991NativeImage,
    pub context: *mut D991NativeContext,
    pub descriptor: *const D991NativeDescriptor,
    pub descriptor_storage: D991NativeDescriptor,
    pub config: D991NativeRuntimeConfig,
    pub initialized: bool,
}

// ---------------------------------------------------------------------------
// 内部助手(C static 函数直译)
// ---------------------------------------------------------------------------

/// `add_aligned`:4 字节对齐累加,任一步溢出返回 false。C 的 result==NULL
/// 检查由 `&mut` 非空保证。
fn add_aligned(value: u32, add: u32, result: &mut u32) -> bool {
    if value > u32::MAX - add {
        return false;
    }
    let sum = value + add;
    if sum > u32::MAX - 3 {
        return false;
    }
    *result = (sum + 3) & !3;
    true
}

/// `resolve_entry_pointer`:包内描述符把函数符号存成镜像相对的 Thumb
/// 偏移;同时接受已重定位的指针,兼容较新 SDK 生成的包。
unsafe fn resolve_entry_pointer(raw: usize, image: *mut u8, image_size: u32) -> usize {
    if raw == 0 {
        return 0;
    }
    let offset = raw & !1usize;
    if offset < image_size as usize {
        return (image.add(offset as u32 as usize) as usize) | (raw & 1usize) | 1usize;
    }
    raw | 1usize
}

/// 函数指针 → 裸地址(C 的指针/整数转换直译)。
unsafe fn fn_to_raw<T>(pointer: T) -> usize {
    debug_assert_eq!(mem::size_of::<T>(), mem::size_of::<usize>());
    mem::transmute_copy(&pointer)
}

/// 裸地址 → 函数指针(C 的整数/指针转换直译)。
unsafe fn raw_to_fn<T>(raw: usize) -> T {
    debug_assert_eq!(mem::size_of::<T>(), mem::size_of::<usize>());
    mem::transmute_copy(&raw)
}

/// start 失败路径的镜像释放。C 不经空检查直接调用 config->release,仅
/// stop 显式判空;此处统一按 stop 的判空约定跳过 None(release 为可选项
/// 是 C 自身的约定),行为差异仅存在于 release==NULL 的非法配置下。
unsafe fn release_image(config: &D991NativeRuntimeConfig, image: *mut u8, size: u32) {
    if let Some(release) = config.release {
        release(config.memory_context, image.cast(), size as usize);
    }
}

// ---------------------------------------------------------------------------
// 导出函数
// ---------------------------------------------------------------------------

/// `d991_native_runtime_start`
#[no_mangle]
pub unsafe extern "C" fn d991_native_runtime_start(
    runtime: *mut D991NativeRuntime,
    config: *const D991NativeRuntimeConfig,
) -> D991NativePackageStatus {
    if runtime.is_null()
        || config.is_null()
        || (*config).reader.read.is_none()
        || (*config).allocate.is_none()
        || (*config).resolve_import.is_none()
    {
        return D991NativePackageStatus::ErrorArgument;
    }
    ptr::write_bytes(runtime.cast::<u8>(), 0, mem::size_of::<D991NativeRuntime>());
    (*runtime).config = *config;
    let runtime = &mut *runtime;
    let config = &*config;
    // C 在 release 路径不经空检查直接调用 config->release;此处 unwrap
    // 与之对应(NULL 时 C 为未定义行为,Rust 为 abort,均属非法配置)。
    if d991_native_package_open(&mut runtime.package, &config.reader, config.target_mask)
        != D991NativePackageStatus::Ok
    {
        return D991NativePackageStatus::ErrorFormat;
    }
    let mut image_size: u32 = 0;
    if !add_aligned(image_size, runtime.package.text_length, &mut image_size)
        || !add_aligned(image_size, runtime.package.rodata_length, &mut image_size)
        || !add_aligned(image_size, runtime.package.data_length, &mut image_size)
        || !add_aligned(image_size, runtime.package.bss_size, &mut image_size)
    {
        return D991NativePackageStatus::ErrorBounds;
    }
    let allocate = match config.allocate {
        Some(allocate) => allocate,
        None => return D991NativePackageStatus::ErrorArgument,
    };
    let image = allocate(config.memory_context, image_size as usize) as *mut u8;
    if image.is_null() {
        return D991NativePackageStatus::ErrorBounds;
    }
    if d991_native_package_load_image(
        &runtime.package,
        &config.reader,
        image,
        image_size as usize,
        &mut runtime.image,
    ) != D991NativePackageStatus::Ok
    {
        release_image(config, image, image_size);
        return D991NativePackageStatus::ErrorBounds;
    }
    if d991_native_package_apply_relocations(
        &runtime.package,
        &config.reader,
        &runtime.image,
        config.resolve_import,
        config.resolve_context,
    ) != D991NativePackageStatus::Ok
    {
        release_image(config, image, runtime.image.total_size);
        return D991NativePackageStatus::ErrorRelocations;
    }
    // 包内 entry 偏移是节内符号值;SDK map 可能给出偶数偏移或带 Thumb 位
    // 的偏移,Cortex-M 函数指针必须始终带该位。
    let entry =
        (image.add((runtime.package.entry_init & !1u32) as usize) as usize) | 1usize;
    let descriptor_fn: D991NativeDescriptorFn = raw_to_fn(entry);
    runtime.descriptor = descriptor_fn();
    if runtime.descriptor.is_null() {
        release_image(config, image, runtime.image.total_size);
        return D991NativePackageStatus::ErrorFormat;
    }
    let target = &*runtime.descriptor;
    if target.api_version != D991_NATIVE_API_VERSION
        || target.context_size == 0
        || target.init.is_none()
        || target.step.is_none()
        || target.render.is_none()
        || target.shutdown.is_none()
        || target.context_size > runtime.package.bss_size
    {
        release_image(config, image, runtime.image.total_size);
        return D991NativePackageStatus::ErrorFormat;
    }
    runtime.descriptor_storage = *runtime.descriptor;
    runtime.descriptor = &runtime.descriptor_storage;
    runtime.descriptor_storage.init = raw_to_fn(resolve_entry_pointer(
        fn_to_raw(runtime.descriptor_storage.init),
        image,
        image_size,
    ));
    runtime.descriptor_storage.on_event = raw_to_fn(resolve_entry_pointer(
        fn_to_raw(runtime.descriptor_storage.on_event),
        image,
        image_size,
    ));
    runtime.descriptor_storage.step = raw_to_fn(resolve_entry_pointer(
        fn_to_raw(runtime.descriptor_storage.step),
        image,
        image_size,
    ));
    runtime.descriptor_storage.render = raw_to_fn(resolve_entry_pointer(
        fn_to_raw(runtime.descriptor_storage.render),
        image,
        image_size,
    ));
    runtime.descriptor_storage.shutdown = raw_to_fn(resolve_entry_pointer(
        fn_to_raw(runtime.descriptor_storage.shutdown),
        image,
        image_size,
    ));
    runtime.context = image.add(runtime.image.bss_base as usize) as *mut D991NativeContext;
    let init_ok = match runtime.descriptor_storage.init {
        Some(init) => init(runtime.context, config.api),
        // start 上面已校验 init 非空;该分支不可达(C 为空调用)。
        None => false,
    };
    if !init_ok {
        release_image(config, image, runtime.image.total_size);
        ptr::write_bytes(
            (runtime as *mut D991NativeRuntime).cast::<u8>(),
            0,
            mem::size_of::<D991NativeRuntime>(),
        );
        return D991NativePackageStatus::ErrorFormat;
    }
    runtime.initialized = true;
    D991NativePackageStatus::Ok
}

/// `d991_native_runtime_start_builtin`:内置(ROM 常驻)原生扩展启动。
/// 与包路径不同,这里没有 reader、没有镜像重定位也没有独立 .bss:调用方
/// 把扩展的 `d991_native_descriptor()` 直接链进固件,代码在 Flash 原地
/// 执行;context 在运行时经 `config->allocate` 分配(extension_allocate)、
/// stop 时经 `config->release` 释放,约 17 KiB 的 context 因此不占静态 RAM。
/// 分配块同时登记到 `image.image`/`image.total_size`,使既有的 stop 释放
/// 路径对两种启动方式统一生效。context 的清零由扩展自身的 init 负责。
#[no_mangle]
pub unsafe extern "C" fn d991_native_runtime_start_builtin(
    runtime: *mut D991NativeRuntime,
    config: *const D991NativeRuntimeConfig,
    descriptor: *const D991NativeDescriptor,
) -> D991NativePackageStatus {
    if runtime.is_null()
        || config.is_null()
        || descriptor.is_null()
        || (*config).allocate.is_none()
    {
        return D991NativePackageStatus::ErrorArgument;
    }
    ptr::write_bytes(runtime.cast::<u8>(), 0, mem::size_of::<D991NativeRuntime>());
    (*runtime).config = *config;
    let runtime = &mut *runtime;
    let config = &*config;
    let target = &*descriptor;
    if target.api_version != D991_NATIVE_API_VERSION
        || target.context_size == 0
        || target.init.is_none()
        || target.step.is_none()
        || target.render.is_none()
        || target.shutdown.is_none()
    {
        return D991NativePackageStatus::ErrorFormat;
    }
    let allocate = match config.allocate {
        Some(allocate) => allocate,
        None => return D991NativePackageStatus::ErrorArgument,
    };
    let context =
        allocate(config.memory_context, target.context_size as usize) as *mut D991NativeContext;
    if context.is_null() {
        return D991NativePackageStatus::ErrorBounds;
    }
    runtime.image.image = context.cast();
    runtime.image.total_size = target.context_size;
    runtime.descriptor_storage = *target;
    runtime.descriptor = &runtime.descriptor_storage;
    runtime.context = context;
    let init_ok = match runtime.descriptor_storage.init {
        Some(init) => init(runtime.context, config.api),
        // 上面已校验 init 非空;该分支不可达(C 为空调用)。
        None => false,
    };
    if !init_ok {
        release_image(config, context.cast(), target.context_size);
        ptr::write_bytes(
            (runtime as *mut D991NativeRuntime).cast::<u8>(),
            0,
            mem::size_of::<D991NativeRuntime>(),
        );
        return D991NativePackageStatus::ErrorFormat;
    }
    runtime.initialized = true;
    D991NativePackageStatus::Ok
}

/// `d991_native_runtime_stop`
#[no_mangle]
pub unsafe extern "C" fn d991_native_runtime_stop(runtime: *mut D991NativeRuntime) {
    if runtime.is_null() {
        return;
    }
    let runtime = &mut *runtime;
    if runtime.initialized && !runtime.descriptor.is_null() {
        if let Some(shutdown) = (*runtime.descriptor).shutdown {
            shutdown(runtime.context);
        }
    }
    if !runtime.image.image.is_null() && runtime.config.release.is_some() {
        if let Some(release) = runtime.config.release {
            release(
                runtime.config.memory_context,
                runtime.image.image.cast(),
                runtime.image.total_size as usize,
            );
        }
    }
    ptr::write_bytes(
        (runtime as *mut D991NativeRuntime).cast::<u8>(),
        0,
        mem::size_of::<D991NativeRuntime>(),
    );
}

/// `d991_native_runtime_event`
#[no_mangle]
pub unsafe extern "C" fn d991_native_runtime_event(
    runtime: *mut D991NativeRuntime,
    event: *const D991NativeInputEvent,
) -> bool {
    if runtime.is_null()
        || !(*runtime).initialized
        || (*(*runtime).descriptor).on_event.is_none()
        || event.is_null()
    {
        return false;
    }
    (match (*(*runtime).descriptor).on_event {
        Some(on_event) => on_event,
        None => return false,
    })((*runtime).context, event);
    true
}

/// `d991_native_runtime_step`
#[no_mangle]
pub unsafe extern "C" fn d991_native_runtime_step(runtime: *mut D991NativeRuntime) -> bool {
    if runtime.is_null() || !(*runtime).initialized {
        return false;
    }
    match (*(*runtime).descriptor).step {
        Some(step) => step((*runtime).context),
        None => return false,
    }
    true
}

/// `d991_native_runtime_render`
#[no_mangle]
pub unsafe extern "C" fn d991_native_runtime_render(
    runtime: *mut D991NativeRuntime,
    canvas: *mut D991NativeCanvas,
) -> bool {
    if runtime.is_null() || !(*runtime).initialized || canvas.is_null() {
        return false;
    }
    match (*(*runtime).descriptor).render {
        Some(render) => render((*runtime).context, canvas),
        None => return false,
    }
    true
}

// ---------------------------------------------------------------------------
// 单元测试:锁尺寸累加与入口解析的纯计算部分
// ---------------------------------------------------------------------------

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn add_aligned_matches_c() {
        let mut out: u32 = 0;
        assert!(add_aligned(0, 0x1000, &mut out));
        assert_eq!(out, 0x1000);
        // (1+3)&!3 = 4 对齐。
        assert!(add_aligned(0, 1, &mut out));
        assert_eq!(out, 4);
        assert!(add_aligned(2, 0, &mut out));
        assert_eq!(out, 4);
        // sum 恰为 u32::MAX-3:可接受,对齐后不变。
        assert!(add_aligned(0xFFFF_FFFC, 0, &mut out));
        assert_eq!(out, 0xFFFF_FFFC);
        // sum > u32::MAX-3:拒绝。
        assert!(!add_aligned(0xFFFF_FFFC, 1, &mut out));
        assert!(!add_aligned(0xFFFF_FFFD, 0, &mut out));
        // value > u32::MAX-add:拒绝。
        assert!(!add_aligned(0xFFFF_FFFF, 1, &mut out));
        assert!(!add_aligned(0x8000_0000, 0x8000_0000, &mut out));
        // 空间归零的连续四段累加(runtime_start 的调用形状)。
        let mut total: u32 = 0;
        assert!(add_aligned(total, 4, &mut total));
        assert!(add_aligned(total, 5, &mut total));
        assert!(add_aligned(total, 0, &mut total));
        assert_eq!(total, 12);
    }

    #[test]
    fn resolve_entry_pointer_matches_c() {
        let mut storage = [0u8; 16];
        let image = storage.as_mut_ptr();
        let base = image as usize;
        // 零指针保持为零。
        assert_eq!(unsafe { resolve_entry_pointer(0, image, 16) }, 0);
        // 镜像内偶数偏移:重定位到 image+offset 并补 Thumb 位。
        assert_eq!(unsafe { resolve_entry_pointer(4, image, 16) }, base + 4 | 1);
        // 镜像内带 Thumb 位的偏移:位保留。
        assert_eq!(unsafe { resolve_entry_pointer(5, image, 16) }, base + 4 | 1);
        // 偏移恰等于 image_size:越界,原样返回并补位。
        let outside = 0x4000_0000usize;
        assert_eq!(
            unsafe { resolve_entry_pointer(outside, image, 16) },
            outside | 1
        );
        assert_eq!(
            unsafe { resolve_entry_pointer(outside | 1, image, 16) },
            outside | 1
        );
    }

    #[test]
    fn runtime_guards_match_c() {
        // NULL / 未初始化的运行时:事件、步进、渲染、停止都必须直接拒绝。
        let mut runtime: D991NativeRuntime = unsafe { mem::zeroed() };
        let event = D991NativeInputEvent { code: 1, timestamp_ms: 2 };
        unsafe {
            assert!(!d991_native_runtime_event(ptr::null_mut(), &event));
            assert!(!d991_native_runtime_step(ptr::null_mut()));
            assert!(!d991_native_runtime_render(ptr::null_mut(), ptr::null_mut()));
            d991_native_runtime_stop(ptr::null_mut());
            assert!(!d991_native_runtime_event(&mut runtime, &event));
            assert!(!d991_native_runtime_step(&mut runtime));
            assert!(!d991_native_runtime_render(&mut runtime, ptr::null_mut()));
            assert!(!d991_native_runtime_render(&mut runtime, &mut D991NativeCanvas {
                pixels: ptr::null_mut(),
                width: 0,
                height: 0,
                stride: 0,
                dirty_x: 0,
                dirty_y: 0,
                dirty_width: 0,
                dirty_height: 0,
            }));
            d991_native_runtime_stop(&mut runtime);
        }
    }

    #[test]
    fn start_argument_guards() {
        unsafe extern "C" fn null_allocate(_context: *mut c_void, _size: usize) -> *mut c_void {
            ptr::null_mut()
        }
        unsafe extern "C" fn null_resolve(_context: *mut c_void, _import_id: u32) -> usize {
            0
        }
        let mut runtime: D991NativeRuntime = unsafe { mem::zeroed() };
        let mut config: D991NativeRuntimeConfig = unsafe { mem::zeroed() };
        unsafe {
            assert_eq!(
                d991_native_runtime_start(ptr::null_mut(), &config),
                D991NativePackageStatus::ErrorArgument
            );
            assert_eq!(
                d991_native_runtime_start(&mut runtime, ptr::null()),
                D991NativePackageStatus::ErrorArgument
            );
            // reader.read / allocate / resolve_import 为空:参数错误。
            assert_eq!(
                d991_native_runtime_start(&mut runtime, &config),
                D991NativePackageStatus::ErrorArgument
            );
            config.allocate = Some(null_allocate);
            assert_eq!(
                d991_native_runtime_start(&mut runtime, &config),
                D991NativePackageStatus::ErrorArgument
            );
            config.resolve_import = Some(null_resolve);
            // read 回调仍为空,继续参数错误(不触及其他路径)。
            assert_eq!(
                d991_native_runtime_start(&mut runtime, &config),
                D991NativePackageStatus::ErrorArgument
            );
        }
    }
}

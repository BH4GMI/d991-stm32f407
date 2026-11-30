//! C ABI and lifecycle for the ROM-resident control engineering app.
use core::ffi::c_char;
use core::ffi::c_void;
use core::mem;
use core::ptr;

// ---------------------------------------------------------------------------
// d991_native_api.h 类型镜像(仅类型,无 C 实现)
// ---------------------------------------------------------------------------

/// `D991_NATIVE_API_VERSION`
pub const D991_NATIVE_API_VERSION: u32 = 1;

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
    pub api: *const D991NativeApi,
    pub allocate: D991NativeAllocFn,
    pub release: D991NativeFreeFn,
    pub memory_context: *mut c_void,
}

/// `d991_native_runtime_t`
#[repr(C)]
#[derive(Clone, Copy)]
pub struct D991NativeRuntime {
    pub context: *mut D991NativeContext,
    pub descriptor: *const D991NativeDescriptor,
    pub config: D991NativeRuntimeConfig,
    pub initialized: bool,
}

#[no_mangle]
pub unsafe extern "C" fn d991_native_runtime_start_builtin(
    runtime: *mut D991NativeRuntime,
    config: *const D991NativeRuntimeConfig,
    descriptor: *const D991NativeDescriptor,
) -> bool {
    if runtime.is_null()
        || config.is_null()
        || descriptor.is_null()
    {
        return false;
    }
    ptr::write_bytes(runtime.cast::<u8>(), 0, mem::size_of::<D991NativeRuntime>());
    (*runtime).config = *config;
    let runtime = &mut *runtime;
    let config = &*config;
    let target = &*descriptor;
    let (Some(allocate), Some(release), Some(init)) =
        (config.allocate, config.release, target.init)
    else {
        return false;
    };
    if target.api_version != D991_NATIVE_API_VERSION
        || target.context_size == 0
        || target.step.is_none()
        || target.render.is_none()
        || target.shutdown.is_none()
    {
        return false;
    }
    let context =
        allocate(config.memory_context, target.context_size as usize) as *mut D991NativeContext;
    if context.is_null() {
        return false;
    }
    if !init(context, config.api) {
        release(config.memory_context, context.cast(), target.context_size as usize);
        ptr::write_bytes(
            (runtime as *mut D991NativeRuntime).cast::<u8>(),
            0,
            mem::size_of::<D991NativeRuntime>(),
        );
        return false;
    }
    runtime.context = context;
    runtime.descriptor = descriptor;
    runtime.initialized = true;
    true
}

/// `d991_native_runtime_stop`
#[no_mangle]
pub unsafe extern "C" fn d991_native_runtime_stop(runtime: *mut D991NativeRuntime) {
    if runtime.is_null() {
        return;
    }
    let runtime = &mut *runtime;
    if runtime.initialized {
        let descriptor = &*runtime.descriptor;
        if let Some(shutdown) = descriptor.shutdown {
            shutdown(runtime.context);
        }
        if let Some(release) = runtime.config.release {
            release(
                runtime.config.memory_context,
                runtime.context.cast(),
                descriptor.context_size as usize,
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
// Lifecycle guards
// ---------------------------------------------------------------------------

#[cfg(test)]
mod tests {
    use super::*;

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
}

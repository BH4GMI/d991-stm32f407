//! 固件主循环:退出 FreeRTOS 之后的唯一执行上下文。
//!
//! 2026-11 之前固件有五个 FreeRTOS 任务,但除键盘扫描外全部串行在同一把
//! `state_mutex` 上,真正并行的只有"1 ms 扫键盘"。任务栈因此在 CCM 里吃掉
//! 约 20 KiB,并制造了"某个任务的栈爆了就把整机停在中断关断状态"的故障类。
//!
//! 现在只剩:
//! - **SysTick 中断(1 kHz)**:`d991_sched_tick()`,只做键盘矩阵扫描与方向键
//!   连发,产出写进无锁输入环;
//! - **主循环**:`d991_sched_run()`,按时序依次跑 Legacy / Display / Storage /
//!   Native 四步,无事可做时 WFI。
//!
//! 这一层全部在 Rust 里,包括时序策略、主栈水位测量和诊断快照;C 侧只保留
//! 中断向量、`main()` 的硬件初始化与各步骤的具体实现(它们才是硬件相关代码)。
#![cfg_attr(not(test), no_std)]

/// Display(渲染)周期,毫秒。原 `display_task` 的 `vTaskDelay(2)`。
pub const DISPLAY_PERIOD_MS: u32 = 2;
/// Storage(延迟落盘)周期,毫秒。原 `storage_task` 的 `vTaskDelay(10)`。
pub const STORAGE_PERIOD_MS: u32 = 10;
/// Native(扩展 VM)周期,毫秒。原 `ulTaskNotifyTake(pdTRUE, 5)` 的超时。
pub const NATIVE_PERIOD_MS: u32 = 5;

/// 主栈大小,必须与链接脚本的 `_Min_Stack_Size` 一致
/// (`keil_project/STM32F407VGTx_FLASH.ld`);preflight 用同一个数字检查主 SRAM 余量。
pub const MAIN_STACK_BYTES: u32 = 0x3ee0;

/// 一次 `step()` 判定出的待执行步骤。
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Steps {
    pub display: u8,
    pub storage: u8,
    pub native: u8,
}

impl Steps {
    const NONE: Steps = Steps {
        display: 0,
        storage: 0,
        native: 0,
    };
}

/// 到期判定必须抗 32 位回绕:直接比较 `now >= due` 会在 `millis()` 回绕时
/// 停摆 49.7 天,这里用有符号差。
#[inline]
fn due(now: u32, at: u32) -> bool {
    now.wrapping_sub(at) as i32 >= 0
}

/// 主循环节拍状态机。
#[derive(Clone, Copy, Debug)]
pub struct Scheduler {
    display_at: u32,
    storage_at: u32,
    native_at: u32,
    native_requested: bool,
    native_active: bool,
    started: bool,
}

impl Scheduler {
    pub const fn new() -> Self {
        Self {
            display_at: 0,
            storage_at: 0,
            native_at: 0,
            native_requested: false,
            native_active: false,
            started: false,
        }
    }

    /// 立即安排显示/存储首轮。原生扩展等到提交请求才运行。
    pub fn reset(&mut self, now_ms: u32) {
        self.display_at = now_ms;
        self.storage_at = now_ms;
        self.native_at = now_ms;
        self.native_requested = false;
        self.native_active = false;
        self.started = true;
    }

    /// 原 `d991_rtos_wake_native()`:让 Native 步骤在下一轮立即执行。
    pub fn request_native(&mut self) {
        self.native_requested = true;
    }

    /// 扩展停止或失败后休眠，直到下一次显式请求。
    pub fn native_poll_finished(&mut self, active: bool) {
        self.native_active = active;
    }

    #[cfg(any(test, all(target_arch = "arm", target_os = "none")))]
    fn native_work_pending(&self) -> bool {
        self.native_requested || self.native_active
    }

    /// 推进到 `now_ms`,返回本轮应当执行(且已排好下次到期时间)的步骤。
    ///
    /// 同一周期内不会重复补跑:错过了 10 个 Display 周期也只跑一次,和原先
    /// 任务被更高优先级饿住后的行为一致,避免积压导致的主循环雪崩。
    pub fn step(&mut self, now_ms: u32) -> Steps {
        if !self.started {
            self.reset(now_ms);
        }
        let mut steps = Steps::NONE;
        if due(now_ms, self.display_at) {
            steps.display = 1;
            self.display_at = now_ms.wrapping_add(DISPLAY_PERIOD_MS);
        }
        if due(now_ms, self.storage_at) {
            steps.storage = 1;
            self.storage_at = now_ms.wrapping_add(STORAGE_PERIOD_MS);
        }
        if self.native_requested || (self.native_active && due(now_ms, self.native_at)) {
            steps.native = 1;
            self.native_requested = false;
            self.native_at = now_ms.wrapping_add(NATIVE_PERIOD_MS);
        }
        steps
    }
}

impl Default for Scheduler {
    fn default() -> Self {
        Self::new()
    }
}

#[cfg(all(not(test), target_arch = "arm", target_os = "none"))]
mod runtime {
    use super::*;
    use core::sync::atomic::{compiler_fence, AtomicBool, Ordering};

    /// 栈填充值:未使用的栈字保持这个图案,扫描即可得到高水位。
    const STACK_FILL: u32 = 0xA5A5_A5A5;
    /// 填充时给当前活动帧留的余量,避免踩到 `main()` 与初始化的调用链。
    const STACK_FILL_RESERVE: usize = 1024;

    pub type StepFn = unsafe extern "C" fn(context: *mut core::ffi::c_void);
    pub type InputFn = unsafe extern "C" fn(context: *mut core::ffi::c_void) -> bool;
    pub type IdleDelayFn = unsafe extern "C" fn(now_ms: u32) -> u32;

    extern "C" {
        /// 板级毫秒计数(`HAL_GetTick()`),1 kHz 节拍。
        fn stm32_board_millis() -> u32;
        /// 浅睡眠(WFI)。
        fn stm32_board_idle();
        /// 扩展 VM 步进;返回 false 表示本轮没有可跑的工作。
        #[allow(dead_code)]
        fn d991_native_task_poll() -> bool;
        /// 链接脚本符号:主栈栈顶 = RAM 末尾。
        static _estack: u32;
    }

    #[repr(C)]
    #[derive(Clone, Copy)]
    pub struct Diagnostics {
        pub tick_count: u32,
        pub stack_free_words: u32,
        pub stack_reserved_words: u32,
        pub stack_used_words: u32,
        pub loop_iterations: u32,
        pub reserved: u32,
        pub scheduler_started: bool,
    }

    #[no_mangle]
    pub static mut d991_sched_diagnostics_snapshot: Diagnostics = Diagnostics {
        tick_count: 0,
        stack_free_words: 0,
        stack_reserved_words: 0,
        stack_used_words: 0,
        loop_iterations: 0,
        reserved: 0,
        scheduler_started: false,
    };

    /// 实机主循环每轮刷新诊断快照里"不需要扫栈"的三个标量。
    ///
    /// `d991_sched_get_diagnostics` 会顺带写快照,但实机只有 QEMU 路径调用它;
    /// 主循环自己刷新,tick/loop 才能在 SWD 诊断里反映真实进度(存活检查依赖它)。
    unsafe fn publish_snapshot_progress(tick: u32, loops: u32, started: bool) {
        let snapshot = core::ptr::addr_of_mut!(d991_sched_diagnostics_snapshot);
        core::ptr::addr_of_mut!((*snapshot).tick_count).write_volatile(tick);
        core::ptr::addr_of_mut!((*snapshot).loop_iterations).write_volatile(loops);
        core::ptr::addr_of_mut!((*snapshot).scheduler_started).write_volatile(started);
    }

    /// 主栈用尽时置 1(等价于旧 RTOS 栈溢出标志),`_task` 恒为 "main"。
    #[no_mangle]
    pub static mut d991_debug_stack_overflow: u32 = 0;
    #[no_mangle]
    pub static mut d991_debug_stack_overflow_task: [u8; 12] = [0; 12];

    static mut LEGACY_STEP: Option<StepFn> = None;
    static mut LEGACY_CONTEXT: *mut core::ffi::c_void = core::ptr::null_mut();
    static mut INPUT_STEP: Option<InputFn> = None;
    static mut INPUT_CONTEXT: *mut core::ffi::c_void = core::ptr::null_mut();
    static INPUT_PENDING: AtomicBool = AtomicBool::new(false);
    static mut IDLE_DELAY: Option<IdleDelayFn> = None;
    static mut DISPLAY_STEP: Option<StepFn> = None;
    static mut DISPLAY_CONTEXT: *mut core::ffi::c_void = core::ptr::null_mut();
    static mut STORAGE_STEP: Option<StepFn> = None;
    static mut STORAGE_CONTEXT: *mut core::ffi::c_void = core::ptr::null_mut();
    static mut SCHEDULER: Scheduler = Scheduler::new();
    static mut STACK_BOTTOM: *mut u32 = core::ptr::null_mut();
    static mut STACK_TOP: *mut u32 = core::ptr::null_mut();
    static mut STACK_GUARD_READY: bool = false;
    static mut LOOP_ITERATIONS: u32 = 0;

    /// 当前 MSP。该模块只在裸机 ARM 上编译。
    #[inline]
    fn read_msp() -> usize {
        let sp: usize;
        unsafe { core::arch::asm!("mov {}, sp", out(reg) sp, options(nomem, nostack)) };
        sp
    }

    /// 从栈底向上找第一个仍保持填充值的字:它以下都被真实栈帧覆盖过,
    /// 因此"仍在填充"的字数就是尚未使用的主栈空间。
    unsafe fn scan_free_words(bottom: *const u32, top: *const u32) -> u32 {
        let mut word = bottom;
        while word < top && core::ptr::read_volatile(word) == STACK_FILL {
            word = word.add(1);
        }
        word.offset_from(bottom) as u32
    }

    #[no_mangle]
    pub extern "C" fn d991_sched_set_legacy(step: Option<StepFn>, context: *mut core::ffi::c_void) {
        unsafe { LEGACY_STEP = step; LEGACY_CONTEXT = context; }
    }

    #[no_mangle]
    pub extern "C" fn d991_sched_set_input(step: Option<InputFn>, context: *mut core::ffi::c_void) {
        unsafe { INPUT_STEP = step; INPUT_CONTEXT = context; }
    }

    #[no_mangle]
    pub extern "C" fn d991_sched_set_idle_delay(delay: Option<IdleDelayFn>) {
        unsafe { IDLE_DELAY = delay; }
    }

    #[no_mangle]
    pub extern "C" fn d991_sched_set_display(step: Option<StepFn>, context: *mut core::ffi::c_void) {
        unsafe { DISPLAY_STEP = step; DISPLAY_CONTEXT = context; }
    }

    #[no_mangle]
    pub extern "C" fn d991_sched_set_storage(step: Option<StepFn>, context: *mut core::ffi::c_void) {
        unsafe { STORAGE_STEP = step; STORAGE_CONTEXT = context; }
    }

    /// 关中断的短临界区:保护被 SysTick 共享的按键连发状态。
    #[no_mangle]
    pub extern "C" fn d991_sched_enter_critical() -> u32 {
        unsafe {
            let primask: u32;
            core::arch::asm!("mrs {}, PRIMASK", out(reg) primask, options(nomem, nostack));
            core::arch::asm!("cpsid i", options(nomem, nostack));
            compiler_fence(Ordering::SeqCst);
            primask
        }
    }

    #[no_mangle]
    pub extern "C" fn d991_sched_exit_critical(state: u32) {
        unsafe {
            compiler_fence(Ordering::SeqCst);
            core::arch::asm!("msr PRIMASK, {}", in(reg) state, options(nomem, nostack));
        }
    }

    /// 在 `main()` 最早期调用一次:把未使用的栈填成固定图案,之后按图案扫描
    /// 就能得到真实高水位,不必再为每个任务预留不同大小的栈。
    #[no_mangle]
    pub extern "C" fn d991_sched_stack_guard_init() {
        unsafe {
            let top = &_estack as *const u32 as *mut u32;
            let bottom = (top as *mut u8)
                .sub(MAIN_STACK_BYTES as usize) as *mut u32;
            let limit = (read_msp() as *mut u32).sub(STACK_FILL_RESERVE / 4);
            let limit = if limit > top { top } else { limit };
            STACK_TOP = top;
            STACK_BOTTOM = bottom;
            let mut word = bottom;
            while word < limit {
                core::ptr::write_volatile(word, STACK_FILL);
                word = word.add(1);
            }
            STACK_GUARD_READY = true;
        }
    }

    /// SysTick 中断体(1 kHz)。调用前 C 侧 `SysTick_Handler` 必须已执行
    /// `HAL_IncTick()`。中断里只做扫描:界面状态一律留给主循环消费。
    #[no_mangle]
    pub extern "C" fn d991_sched_tick() {
        unsafe {
            if let Some(step) = INPUT_STEP {
                if step(INPUT_CONTEXT) {
                    INPUT_PENDING.store(true, Ordering::Release);
                }
            }
        }
    }

    /// 让 Native 扩展 VM 在下一轮立即步进(等价于原 `xTaskNotifyGive`)。
    #[no_mangle]
    pub extern "C" fn d991_sched_wake_native() {
        unsafe { (*core::ptr::addr_of_mut!(SCHEDULER)).request_native() };
    }

    #[no_mangle]
    pub extern "C" fn d991_sched_get_diagnostics(
        diagnostics: *mut Diagnostics,
    ) -> bool {
        if diagnostics.is_null() {
            return false;
        }
        unsafe {
            let free_words = if STACK_GUARD_READY {
                scan_free_words(STACK_BOTTOM, STACK_TOP)
            } else {
                0
            };
            let reserved = MAIN_STACK_BYTES / 4;
            let value = Diagnostics {
                tick_count: stm32_board_millis(),
                stack_free_words: free_words,
                stack_reserved_words: reserved,
                stack_used_words: reserved - free_words,
                loop_iterations: LOOP_ITERATIONS,
                reserved: 0,
                scheduler_started: SCHEDULER.started,
            };
            core::ptr::write(diagnostics, value);
            d991_sched_diagnostics_snapshot = Diagnostics {
                tick_count: value.tick_count,
                stack_free_words: value.stack_free_words,
                stack_reserved_words: value.stack_reserved_words,
                stack_used_words: value.stack_used_words,
                loop_iterations: value.loop_iterations,
                reserved: value.reserved,
                scheduler_started: value.scheduler_started,
            };
            if free_words == 0 {
                /* 主栈被用到栈底即视为耗尽:任何更深的调用都会写到栈外,
                   停在这里比继续跑更安全,和旧 RTOS 栈溢出钩子同一语义。 */
                d991_debug_stack_overflow = 1;
                d991_debug_stack_overflow_task = *b"main\0\0\0\0\0\0\0\0";
                d991_sched_enter_critical();
                loop {
                    core::hint::spin_loop();
                }
            }
            true
        }
    }

    /// 主循环,永不返回。
    ///
    /// 主栈填充由 C 侧 `main()` 的第一条语句完成(`d991_sched_stack_guard_init`),
    /// 因此水位同时覆盖启动阶段与运行期,这里不再重填。
    #[no_mangle]
    pub extern "C" fn d991_sched_run() -> ! {
        unsafe {
            let scheduler = core::ptr::addr_of_mut!(SCHEDULER);
            (*scheduler).reset(stm32_board_millis());
            /* 单上下文运行:扩展 VM 不再需要互斥锁,显式清掉锁钩子。 */
            d991_native_task_set_lock_hooks(None, None, core::ptr::null_mut());
            loop {
                INPUT_PENDING.store(false, Ordering::Relaxed);
                LOOP_ITERATIONS = LOOP_ITERATIONS.wrapping_add(1);
                let steps = (*scheduler).step(stm32_board_millis());
                if steps.display != 0 {
                    if let Some(step) = DISPLAY_STEP {
                        step(DISPLAY_CONTEXT);
                    }
                }
                if steps.storage != 0 {
                    if let Some(step) = STORAGE_STEP {
                        step(STORAGE_CONTEXT);
                    }
                }
                if steps.native != 0 {
                    let active = d991_native_task_poll();
                    (*scheduler).native_poll_finished(active);
                }
                if let Some(step) = LEGACY_STEP {
                    step(LEGACY_CONTEXT);
                }
                /* SWD 诊断快照:实机没有别处调用
                 * `d991_sched_get_diagnostics`,若只在那里刷新,`screen` 读到的
                 * tick/loop 永远是 0,"连读两次 tick 看是否递增"的存活检查就失效。
                 * 这里每轮只写三个标量(不扫栈,那是 get_diagnostics 的活)。 */
                publish_snapshot_progress(stm32_board_millis(), LOOP_ITERATIONS,
                                          (*scheduler).started);
                if !(*scheduler).native_work_pending() {
                    if let Some(idle_delay) = IDLE_DELAY {
                        let now = stm32_board_millis();
                        let delay = idle_delay(now);
                        if delay != 0 {
                            let deadline = now.wrapping_add(delay);
                            while !INPUT_PENDING.load(Ordering::Acquire)
                                && !due(stm32_board_millis(), deadline)
                            {
                                stm32_board_idle();
                            }
                            continue;
                        }
                    }
                }
                stm32_board_idle();
            }
        }
    }

    extern "C" {
        fn d991_native_task_set_lock_hooks(
            lock: Option<unsafe extern "C" fn(*mut core::ffi::c_void) -> bool>,
            unlock: Option<unsafe extern "C" fn(*mut core::ffi::c_void)>,
            context: *mut core::ffi::c_void,
        );
    }
}

#[cfg(all(not(test), target_arch = "arm", target_os = "none"))]
pub use runtime::*;

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn first_step_runs_display_and_storage() {
        let mut scheduler = Scheduler::new();
        let steps = scheduler.step(1_000);
        assert_eq!(steps.display, 1);
        assert_eq!(steps.storage, 1);
        assert_eq!(steps.native, 0);
    }

    #[test]
    fn cadence_follows_the_retired_task_periods() {
        let mut scheduler = Scheduler::new();
        let mut display = 0;
        let mut storage = 0;
        let mut native = 0;
        scheduler.reset(1_000);
        scheduler.request_native();
        for now in 1_000..1_100 {
            let steps = scheduler.step(now);
            display += steps.display as u32;
            storage += steps.storage as u32;
            native += steps.native as u32;
            if steps.native != 0 {
                scheduler.native_poll_finished(true);
            }
        }
        assert!((49..=50).contains(&display), "display={display}");
        assert!((9..=10).contains(&storage), "storage={storage}");
        assert!((19..=20).contains(&native), "native={native}");
    }

    #[test]
    fn a_late_loop_does_not_accumulate_backlog() {
        let mut scheduler = Scheduler::new();
        let _ = scheduler.step(0);
        // 主循环被 400 ms 的落盘卡住后只补跑一次,不会连环触发。
        let steps = scheduler.step(400);
        assert_eq!(steps.display, 1);
        assert_eq!(steps.storage, 1);
        assert_eq!(steps.native, 0);
        let next = scheduler.step(401);
        assert_eq!(next.display, 0);
        assert_eq!(next.storage, 0);
        assert_eq!(next.native, 0);
    }

    #[test]
    fn no_work_between_periods() {
        let mut scheduler = Scheduler::new();
        let _ = scheduler.step(0);
        assert_eq!(scheduler.step(1), Steps::NONE);
        assert_eq!(scheduler.step(2).display, 1);
        assert_eq!(scheduler.step(3), Steps::NONE);
    }

    #[test]
    fn native_request_wakes_immediately_and_static_pages_stop_polling() {
        let mut scheduler = Scheduler::new();
        let _ = scheduler.step(0);
        let idle = scheduler.step(1);
        assert_eq!(idle.native, 0);
        scheduler.request_native();
        assert!(scheduler.native_work_pending());
        let woken = scheduler.step(1);
        assert_eq!(woken.native, 1);
        scheduler.native_poll_finished(true);
        assert_eq!(scheduler.step(2).native, 0);
        assert_eq!(scheduler.step(6).native, 1);
        scheduler.native_poll_finished(false);
        assert!(!scheduler.native_work_pending());
        for now in 7..1007 {
            assert_eq!(scheduler.step(now).native, 0);
        }
        scheduler.request_native();
        assert_eq!(scheduler.step(1007).native, 1);
    }

    #[test]
    fn deadlines_survive_the_32_bit_millisecond_wrap() {
        let mut scheduler = Scheduler::new();
        let start = u32::MAX - 3;
        let mut display = 0;
        for offset in 0..10u32 {
            display += scheduler.step(start.wrapping_add(offset)).display as u32;
        }
        assert!((4..=5).contains(&display), "display={display}");
    }

    #[test]
    fn reset_restarts_every_period() {
        let mut scheduler = Scheduler::new();
        let _ = scheduler.step(0);
        let _ = scheduler.step(1);
        scheduler.reset(1);
        let steps = scheduler.step(1);
        assert_eq!(steps.display, 1);
        assert_eq!(steps.storage, 1);
        assert_eq!(steps.native, 0);
    }

    /// 栈水位扫描的纯逻辑:填充区域越低越早被覆盖,第一个非填充字就是高水位。
    #[test]
    fn stack_scan_measures_the_deepest_touch() {
        const FILL: u32 = 0xA5A5_A5A5;
        let mut stack = [FILL; 16];
        stack[0] = 1;
        stack[1] = 2;
        stack[2] = FILL;
        let free = stack.iter().take_while(|w| **w == FILL).count();
        assert_eq!(free, 0); // 栈底被覆盖 = 用满
        let mut stack = [FILL; 16];
        stack[6] = 7;
        let free = stack.iter().take_while(|w| **w == FILL).count();
        assert_eq!(free, 6);
    }
}

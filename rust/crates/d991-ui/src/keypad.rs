//! d991_keypad.c 的 Rust 移植:矩阵扫描、按下/释放分开去抖、鬼键抑制与
//! 方向键长按连发。纯逻辑 + 调用方提供的总线回调,无堆、无静态缓存,可在
//! SysTick 中断上下文运行。C 契约仍是 driver/d991_keypad.h。
//!
//! 优化:采样后的按键计数用 `count_ones` 内禀替代 C 的逐位 while 循环。
//! 二者结果逐位相同,但内禀是常数时间,消除了"按键所在列越高、循环越久"的
//! 数据依赖延迟,稳定中断最坏执行时间(平均耗时相当,实时性更好)。
//!
//! 回调约定:scan/poll 的事件回调只写输入环(keypad_event),不得重入本模块
//! 读写 keypad;这与 C 版一致,也是 Rust 侧持有 &mut 期间调用回调的安全前提。
#![allow(dead_code)]

use core::ffi::c_void;
use core::ptr;

pub const D991_KEYPAD_ROWS: usize = 9;
pub const D991_KEYPAD_COLUMNS: usize = 6;
pub const D991_KEYPAD_PRESS_SCANS: u8 = 3;
pub const D991_KEYPAD_RELEASE_SCANS: u8 = 30;
pub const D991_KEYPAD_LONG_PRESS_MS: u32 = 600;
pub const D991_KEYPAD_REPEAT_INTERVAL_MS: u16 = 200;

pub type D991KeypadSelectRowFn = unsafe extern "C" fn(*mut c_void, u8);
pub type D991KeypadReleaseRowsFn = unsafe extern "C" fn(*mut c_void);
pub type D991KeypadReadColumnsFn = unsafe extern "C" fn(*mut c_void) -> u8;
pub type D991KeypadSettleFn = unsafe extern "C" fn(*mut c_void);
pub type D991KeypadProbePressedFn = unsafe extern "C" fn(*mut c_void) -> bool;
pub type D991KeypadEventFn = unsafe extern "C" fn(*mut c_void, u8, u8, bool);

/// `d991_keypad_bus_t`。函数指针用 `Option<fn>` 表示(与裸指针同宽,
/// null = None),create 会校验四个回调均非空。
#[repr(C)]
#[derive(Clone, Copy)]
pub struct D991KeypadBus {
    pub context: *mut c_void,
    pub select_row: Option<D991KeypadSelectRowFn>,
    pub release_rows: Option<D991KeypadReleaseRowsFn>,
    pub read_columns: Option<D991KeypadReadColumnsFn>,
    pub settle: Option<D991KeypadSettleFn>,
    pub probe_pressed: Option<D991KeypadProbePressedFn>,
}

/// `d991_keypad_repeat_t`
#[repr(C)]
#[derive(Clone, Copy)]
pub struct D991KeypadRepeat {
    pub active: bool,
    pub row: u8,
    pub column: u8,
    pub pressed_at_ms: u32,
    pub next_repeat_ms: u32,
    pub repeat_interval_ms: u16,
}

/// `d991_keypad_t`
#[repr(C)]
pub struct D991Keypad {
    pub bus: D991KeypadBus,
    pub stable_columns: [u8; D991_KEYPAD_ROWS],
    pub candidate_columns: [u8; D991_KEYPAD_ROWS],
    pub debounce: [[u8; D991_KEYPAD_COLUMNS]; D991_KEYPAD_ROWS],
}

/// `d991_keypad_position_valid`
#[no_mangle]
pub extern "C" fn d991_keypad_position_valid(row: u8, column: u8) -> bool {
    (row as usize) < D991_KEYPAD_ROWS
        && (column as usize) < D991_KEYPAD_COLUMNS
        && !(row == 0 && column == 5)
        && !(row >= 5 && column == 5)
}

/// `d991_keypad_repeatable`
#[no_mangle]
pub extern "C" fn d991_keypad_repeatable(row: u8, column: u8) -> bool {
    (row == 0 && (column == 2 || column == 3)) || (row == 1 && (column == 2 || column == 3))
}

/// `d991_keypad_repeat_init`
#[no_mangle]
pub unsafe extern "C" fn d991_keypad_repeat_init(repeat: *mut D991KeypadRepeat) {
    if !repeat.is_null() {
        ptr::write_bytes(repeat, 0, 1);
    }
}

/// `d991_keypad_repeat_update`
#[no_mangle]
pub unsafe extern "C" fn d991_keypad_repeat_update(
    repeat: *mut D991KeypadRepeat,
    row: u8,
    column: u8,
    pressed: bool,
    now_ms: u32,
) {
    if repeat.is_null() || !d991_keypad_repeatable(row, column) {
        return;
    }
    let r = &mut *repeat;
    if !pressed {
        if r.active && r.row == row && r.column == column {
            r.active = false;
            r.repeat_interval_ms = 0;
        }
        return;
    }
    r.active = true;
    r.row = row;
    r.column = column;
    r.pressed_at_ms = now_ms;
    r.next_repeat_ms = now_ms.wrapping_add(D991_KEYPAD_LONG_PRESS_MS);
    r.repeat_interval_ms = D991_KEYPAD_REPEAT_INTERVAL_MS;
}

/// C 的 `(int32_t)(now_ms - deadline_ms) >= 0`,处理 32 位毫秒回绕。
fn repeat_time_reached(now_ms: u32, deadline_ms: u32) -> bool {
    (now_ms.wrapping_sub(deadline_ms) as i32) >= 0
}

/// `d991_keypad_repeat_poll`
#[no_mangle]
pub unsafe extern "C" fn d991_keypad_repeat_poll(
    repeat: *mut D991KeypadRepeat,
    now_ms: u32,
    event: Option<D991KeypadEventFn>,
    event_context: *mut c_void,
) {
    if repeat.is_null() {
        return;
    }
    {
        let r = &*repeat;
        if !r.active || !repeat_time_reached(now_ms, r.next_repeat_ms) {
            return;
        }
    }
    if let Some(ev) = event {
        let r = &*repeat;
        ev(event_context, r.row, r.column, true);
    }
    // 回调可能经 repeat_update 释放了同一按键;重新读取 active 再排下一次。
    let r = &mut *repeat;
    if !r.active {
        return;
    }
    // 固定间隔:连发就是"反复单击",不做加速。加速会让长按在几十毫秒内
    // 冲过整个菜单,用户既看不到中间项,也停不住。
    r.repeat_interval_ms = D991_KEYPAD_REPEAT_INTERVAL_MS;
    r.next_repeat_ms = now_ms.wrapping_add(D991_KEYPAD_REPEAT_INTERVAL_MS as u32);
}

/// `d991_keypad_create`
#[no_mangle]
pub unsafe extern "C" fn d991_keypad_create(
    keypad: *mut D991Keypad,
    bus: *const D991KeypadBus,
) -> bool {
    if keypad.is_null() || bus.is_null() {
        return false;
    }
    let b = &*bus;
    if b.select_row.is_none()
        || b.release_rows.is_none()
        || b.read_columns.is_none()
        || b.settle.is_none()
    {
        return false;
    }
    ptr::write_bytes(keypad, 0, 1);
    let k = &mut *keypad;
    k.bus = *b;
    if let Some(release) = k.bus.release_rows {
        release(k.bus.context);
    }
    true
}

/// `d991_keypad_scan`
#[no_mangle]
pub unsafe extern "C" fn d991_keypad_scan(
    keypad: *mut D991Keypad,
    event: Option<D991KeypadEventFn>,
    event_context: *mut c_void,
) {
    if keypad.is_null() {
        return;
    }
    let k = &mut *keypad;
    // Keep sampling every millisecond. A quiet probe can skip row decoding only
    // when there is no press or release that still needs debouncing.
    if let Some(probe) = k.bus.probe_pressed {
        if k.stable_columns.iter().all(|&columns| columns == 0)
            && k.candidate_columns.iter().all(|&columns| columns == 0)
            && !probe(k.bus.context)
        {
            return;
        }
    }
    let mut sampled_rows = [0u8; D991_KEYPAD_ROWS];
    let mut pressed_count: u8 = 0;
    for row in 0..D991_KEYPAD_ROWS {
        if let Some(f) = k.bus.select_row {
            f(k.bus.context, row as u8);
        }
        if let Some(f) = k.bus.settle {
            f(k.bus.context);
        }
        let mut v = match k.bus.read_columns {
            Some(f) => f(k.bus.context) & 0x3f,
            None => 0,
        };
        if row == 0 {
            v &= !0x20u8;
        }
        if row >= 5 {
            v &= 0x1f;
        }
        sampled_rows[row] = v;
        pressed_count = pressed_count.wrapping_add(v.count_ones() as u8);
    }
    if let Some(f) = k.bus.release_rows {
        f(k.bus.context);
    }

    for row in 0..D991_KEYPAD_ROWS {
        let mut sampled = sampled_rows[row];
        // 无二极管矩阵:仅抑制 3 键及以上的歧义扫描,两键组合(SHIFT/ALPHA+命令)有效。
        if pressed_count > 2 {
            sampled &= k.stable_columns[row];
        }
        for column in 0..D991_KEYPAD_COLUMNS {
            let mask = 1u8 << column;
            if !d991_keypad_position_valid(row as u8, column as u8) {
                continue;
            }
            let sample_pressed = (sampled & mask) != 0;
            let candidate_pressed = (k.candidate_columns[row] & mask) != 0;
            let stable_pressed = (k.stable_columns[row] & mask) != 0;
            let threshold = if sample_pressed {
                D991_KEYPAD_PRESS_SCANS
            } else {
                D991_KEYPAD_RELEASE_SCANS
            };
            if sample_pressed != candidate_pressed {
                k.candidate_columns[row] ^= mask;
                k.debounce[row][column] = 1;
            } else if k.debounce[row][column] < threshold {
                k.debounce[row][column] += 1;
            }
            if k.debounce[row][column] >= threshold && sample_pressed != stable_pressed {
                k.stable_columns[row] ^= mask;
                if let Some(ev) = event {
                    ev(event_context, row as u8, column as u8, sample_pressed);
                }
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn position_valid_matches_c_rules() {
        assert!(d991_keypad_position_valid(0, 0));
        assert!(!d991_keypad_position_valid(0, 5)); // ON key, not a matrix event
        assert!(d991_keypad_position_valid(1, 5));
        assert!(d991_keypad_position_valid(4, 5));
        for row in 5..9u8 {
            assert!(!d991_keypad_position_valid(row, 5));
            assert!(d991_keypad_position_valid(row, 4));
        }
        assert!(!d991_keypad_position_valid(9, 0));
        assert!(!d991_keypad_position_valid(0, 6));
    }

    #[test]
    fn repeatable_only_direction_keys() {
        for (r, c) in [(0u8, 2u8), (0, 3), (1, 2), (1, 3)] {
            assert!(d991_keypad_repeatable(r, c));
        }
        assert!(!d991_keypad_repeatable(0, 0));
        assert!(!d991_keypad_repeatable(7, 0));
        assert!(!d991_keypad_repeatable(2, 2));
    }

    #[test]
    fn count_ones_matches_bit_loop_for_all_six_bit_values() {
        for v in 0u8..=0x3f {
            let mut bits = v;
            let mut loop_count = 0u8;
            while bits != 0 {
                loop_count += bits & 1;
                bits >>= 1;
            }
            assert_eq!(v.count_ones() as u8, loop_count, "v={v:#04x}");
        }
    }

    #[test]
    fn repeat_is_a_steady_click_after_the_hold_delay() {
        let mut rep = D991KeypadRepeat {
            active: false,
            row: 0,
            column: 0,
            pressed_at_ms: 0,
            next_repeat_ms: 0,
            repeat_interval_ms: 0,
        };
        unsafe {
            d991_keypad_repeat_update(&mut rep, 0, 2, true, 0);
        }
        assert!(rep.active);
        assert_eq!(rep.next_repeat_ms, D991_KEYPAD_LONG_PRESS_MS);
        assert_eq!(rep.repeat_interval_ms, D991_KEYPAD_REPEAT_INTERVAL_MS);

        // 1.5 s 长按:600 ms 首发,之后每 200 ms 一格,共 5 次连发
        // (600/800/1000/1200/1400)。加速会在这个窗口里跨掉整个菜单。
        let mut now = D991_KEYPAD_LONG_PRESS_MS;
        let mut repeats = 0u32;
        while now <= 1500 {
            unsafe {
                d991_keypad_repeat_poll(&mut rep, now, None, core::ptr::null_mut());
            }
            repeats += 1;
            assert_eq!(rep.repeat_interval_ms, D991_KEYPAD_REPEAT_INTERVAL_MS);
            assert_eq!(
                rep.next_repeat_ms,
                now + D991_KEYPAD_REPEAT_INTERVAL_MS as u32
            );
            now = rep.next_repeat_ms;
        }
        assert_eq!(repeats, 5, "1.5 s 应只连发 5 次,而不是冲过 8 格");

        unsafe {
            d991_keypad_repeat_update(&mut rep, 0, 2, false, now);
        }
        assert!(!rep.active);
        assert_eq!(rep.repeat_interval_ms, 0);
    }
}

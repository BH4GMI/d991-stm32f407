//! d991_system_keys.c 直译:系统键过滤器(SHIFT 锁存、菜单/关机/复位吞键、
//! 释放事件抑制)。状态块由调用方持有。
#![allow(dead_code)]

use core::ptr;
// c_enum! 经 lib.rs 的宏定义文本作用域对本 crate 可见。

c_enum! {
    /// `d991_system_key_action_t`
    D991SystemKeyAction {
        Forward = 0,
        Consumed,
        Menu,
        PowerOff,
        Reset,
    }
}

/// `d991_system_key_state_t`
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct D991SystemKeyState {
    pub shift_latched: bool,
    pub suppress_release: bool,
    pub suppressed_row: u8,
    pub suppressed_column: u8,
}

fn is_shift(row: u8, column: u8) -> bool {
    row == 0 && column == 0
}

fn is_menu(row: u8, column: u8) -> bool {
    row == 0 && column == 4
}

fn is_power_off(row: u8, column: u8) -> bool {
    row == 5 && column == 4
}

fn is_reset(row: u8, column: u8) -> bool {
    row == 5 && column == 2
}

fn consume_with_release(
    state: &mut D991SystemKeyState,
    row: u8,
    column: u8,
    action: D991SystemKeyAction,
) -> D991SystemKeyAction {
    state.shift_latched = false;
    state.suppress_release = true;
    state.suppressed_row = row;
    state.suppressed_column = column;
    action
}

/// `d991_system_keys_init`
#[no_mangle]
pub unsafe extern "C" fn d991_system_keys_init(state: *mut D991SystemKeyState) {
    if !state.is_null() {
        ptr::write_bytes(state, 0, 1);
    }
}

/// `d991_system_key_filter`
#[no_mangle]
pub unsafe extern "C" fn d991_system_key_filter(
    state: *mut D991SystemKeyState,
    row: u8,
    column: u8,
    pressed: bool,
) -> D991SystemKeyAction {
    if state.is_null() {
        return D991SystemKeyAction::Forward;
    }
    let state = &mut *state;
    if !pressed {
        if state.suppress_release
            && state.suppressed_row == row
            && state.suppressed_column == column
        {
            state.suppress_release = false;
            return D991SystemKeyAction::Consumed;
        }
        return D991SystemKeyAction::Forward;
    }
    if is_shift(row, column) {
        state.shift_latched = !state.shift_latched;
        return D991SystemKeyAction::Forward;
    }
    if is_menu(row, column) {
        return consume_with_release(state, row, column, D991SystemKeyAction::Menu);
    }
    if state.shift_latched && is_power_off(row, column) {
        return consume_with_release(state, row, column, D991SystemKeyAction::PowerOff);
    }
    if state.shift_latched && is_reset(row, column) {
        return consume_with_release(state, row, column, D991SystemKeyAction::Reset);
    }
    state.shift_latched = false;
    D991SystemKeyAction::Forward
}

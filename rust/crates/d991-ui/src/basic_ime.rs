//! d991_basic_ime.c 直译:多击(tap)字母输入法状态机。状态块由调用方持有,
//! 本模块只操作调用方传入的 `d991_basic_ime_state_t`,通过 `event_code` /
//! `event_timestamp_ms` 收事件、`actions` 位掩码发动作。
//!
//! 头文件中的 `d991_basic_ime_action_t` / `d991_basic_ime_flag_t` 是位掩码
//! 集合,只作用于 `uint32_t` 字段(`actions`/`flags`),枚举类型本身不进入
//! ABI,故此处以 u32 常量镜像其取值。
#![allow(dead_code)]

use core::ptr;

pub const D991_BASIC_IME_VERSION: u32 = 1;
pub const D991_BASIC_IME_TIMEOUT_MS: u32 = 800;

/// `d991_basic_ime_action_t`(位掩码)
pub const D991_BASIC_IME_ACTION_NONE: u32 = 0;
pub const D991_BASIC_IME_ACTION_COMMIT: u32 = 1 << 0;
pub const D991_BASIC_IME_ACTION_PREVIEW: u32 = 1 << 1;
pub const D991_BASIC_IME_ACTION_DELETE: u32 = 1 << 2;
pub const D991_BASIC_IME_ACTION_ACCEPT: u32 = 1 << 3;
pub const D991_BASIC_IME_ACTION_CANCEL: u32 = 1 << 4;
pub const D991_BASIC_IME_ACTION_CASE_CHANGED: u32 = 1 << 5;
pub const D991_BASIC_IME_ACTION_SPACE: u32 = 1 << 6;

/// `d991_basic_ime_flag_t`(位掩码)
pub const D991_BASIC_IME_FLAG_UPPERCASE: u32 = 1 << 0;

// 键码(d991_keypad 扩展码,与 d991_basic_ime.c 顶部的宏一致)。
const KEY_SHIFT: u32 = 0;
const KEY_LEFT: u32 = 2;
const KEY_UP: u32 = 3;
const KEY_DOWN: u32 = 258;
const KEY_RIGHT: u32 = 259;
const KEY_7: u32 = 1280;
const KEY_8: u32 = 1281;
const KEY_9: u32 = 1282;
const KEY_DELETE: u32 = 1283;
const KEY_AC: u32 = 1284;
const KEY_4: u32 = 1536;
const KEY_5: u32 = 1537;
const KEY_6: u32 = 1538;
const KEY_2: u32 = 1793;
const KEY_3: u32 = 1794;
const KEY_0: u32 = 2048;
const KEY_EQUALS: u32 = 2052;
const KEY_TIMEOUT: u32 = u32::MAX;

/// `d991_basic_ime_state_t`(ABI 状态块,每个字段都是小端 32 位字)
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct D991BasicImeState {
    pub version: u32,
    pub flags: u32,
    pub last_digit: u32,
    pub tap_index: u32,
    pub pending_char: u32,
    pub last_timestamp_ms: u32,
    pub event_code: u32,
    pub event_timestamp_ms: u32,
    pub actions: u32,
    pub committed_char: u32,
    pub preview_char: u32,
    pub reserved: u32,
}

fn group_for_key(key: u32) -> Option<(&'static [u8], u32)> {
    match key {
        KEY_2 => Some((&b"abc"[..], 2)),
        KEY_3 => Some((&b"def"[..], 3)),
        KEY_4 => Some((&b"ghi"[..], 4)),
        KEY_5 => Some((&b"jkl"[..], 5)),
        KEY_6 => Some((&b"mno"[..], 6)),
        KEY_7 => Some((&b"pqrs"[..], 7)),
        KEY_8 => Some((&b"tuv"[..], 8)),
        KEY_9 => Some((&b"wxyz"[..], 9)),
        _ => None,
    }
}

/// C 侧 `apply_case`:`value - 'a' + 'A'` 按平台 char 算术回绕(组内字母
/// 均为小写,正常路径不会回绕;用 wrapping_* 对齐 C release 语义)。
fn apply_case(state: &D991BasicImeState, value: u8) -> u32 {
    if (state.flags & D991_BASIC_IME_FLAG_UPPERCASE) != 0 {
        (value.wrapping_sub(b'a').wrapping_add(b'A')) as u32
    } else {
        value as u32
    }
}

fn refresh_pending(state: &mut D991BasicImeState, group: &[u8]) {
    state.pending_char = apply_case(state, group[state.tap_index as usize]);
    state.preview_char = state.pending_char;
    state.actions |= D991_BASIC_IME_ACTION_PREVIEW;
}

fn commit_pending(state: &mut D991BasicImeState) {
    if state.pending_char != 0 {
        state.committed_char = state.pending_char;
        state.actions |= D991_BASIC_IME_ACTION_COMMIT;
    }
    state.last_digit = 0;
    state.tap_index = 0;
    state.pending_char = 0;
    state.preview_char = 0;
}

/// `d991_basic_ime_reset`
#[no_mangle]
pub unsafe extern "C" fn d991_basic_ime_reset(state: *mut D991BasicImeState) {
    if state.is_null() {
        return;
    }
    ptr::write_bytes(state, 0, 1);
    (*state).version = D991_BASIC_IME_VERSION;
}

/// `d991_basic_ime_process`
#[no_mangle]
pub unsafe extern "C" fn d991_basic_ime_process(state: *mut D991BasicImeState) -> bool {
    if state.is_null() || (*state).version != D991_BASIC_IME_VERSION {
        return false;
    }
    let state = &mut *state;
    state.actions = D991_BASIC_IME_ACTION_NONE;
    state.committed_char = 0;
    state.preview_char = state.pending_char;

    if state.event_code == KEY_TIMEOUT {
        let elapsed = state
            .event_timestamp_ms
            .wrapping_sub(state.last_timestamp_ms);
        if state.pending_char != 0 && elapsed >= D991_BASIC_IME_TIMEOUT_MS {
            commit_pending(state);
        }
        return true;
    }
    if state.event_code == KEY_SHIFT {
        state.flags ^= D991_BASIC_IME_FLAG_UPPERCASE;
        state.actions |= D991_BASIC_IME_ACTION_CASE_CHANGED;
        if state.pending_char != 0 {
            // C 三目链:last_digit 2..8 映射回对应数字键,其余(含 0/9)
            // 一律按 KEY_9 取组;digit 为丢弃值。
            let key = match state.last_digit {
                2 => KEY_2,
                3 => KEY_3,
                4 => KEY_4,
                5 => KEY_5,
                6 => KEY_6,
                7 => KEY_7,
                8 => KEY_8,
                _ => KEY_9,
            };
            if let Some((group, _digit)) = group_for_key(key) {
                refresh_pending(state, group);
            }
        }
        return true;
    }

    if let Some((group, digit)) = group_for_key(state.event_code) {
        let elapsed = state
            .event_timestamp_ms
            .wrapping_sub(state.last_timestamp_ms);
        if state.pending_char != 0
            && state.last_digit == digit
            && elapsed < D991_BASIC_IME_TIMEOUT_MS
        {
            state.tap_index = (state.tap_index + 1) % group.len() as u32;
        } else {
            commit_pending(state);
            state.last_digit = digit;
            state.tap_index = 0;
        }
        state.last_timestamp_ms = state.event_timestamp_ms;
        refresh_pending(state, group);
        return true;
    }
    if state.event_code == KEY_0 {
        commit_pending(state);
        state.actions |= D991_BASIC_IME_ACTION_SPACE;
    } else if state.event_code == KEY_RIGHT
        || state.event_code == KEY_DOWN
        || state.event_code == KEY_EQUALS
    {
        commit_pending(state);
        if state.event_code != KEY_RIGHT {
            state.actions |= D991_BASIC_IME_ACTION_ACCEPT;
        }
    } else if state.event_code == KEY_DELETE || state.event_code == KEY_LEFT {
        if state.pending_char != 0 {
            state.last_digit = 0;
            state.tap_index = 0;
            state.pending_char = 0;
            state.preview_char = 0;
            state.actions |= D991_BASIC_IME_ACTION_PREVIEW;
        } else {
            state.actions |= D991_BASIC_IME_ACTION_DELETE;
        }
    } else if state.event_code == KEY_UP || state.event_code == KEY_AC {
        state.last_digit = 0;
        state.tap_index = 0;
        state.pending_char = 0;
        state.preview_char = 0;
        state.actions |= D991_BASIC_IME_ACTION_CANCEL;
    }
    true
}

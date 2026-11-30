//! calculator_storage.c 的 Rust 移植。
//!
//! 双槽 CRC 计算器数据区的纯逻辑实现;后端与 scratch 分配器经 C 函数指针
//! 结构注入。字节布局、代数回绕与 CRC32 与 C 实现逐位一致。无 TF 卡:
//! 扩展 KV 日志区已删除,原 KV 地址区间仅作为统计尾部记录的布局保留。
#![cfg_attr(not(test), no_std)]
#![allow(static_mut_refs)]

use core::ffi::{c_char, c_void};
use core::ptr;

use d991_engine::types::*;

pub mod flash_storage;

// ---------------------------------------------------------------------------
// C ABI 类型(calculator_storage.h)
// ---------------------------------------------------------------------------

const CALC_STORAGE_PAYLOAD_CAPACITY: usize = 6400;
const CALC_STORAGE_HEADER_SIZE: usize = 16;
const CALC_STORAGE_SLOT_SIZE: usize = CALC_STORAGE_HEADER_SIZE + CALC_STORAGE_PAYLOAD_CAPACITY;
const CALC_STORAGE_REQUIRED_BYTES: usize = 2 * CALC_STORAGE_SLOT_SIZE;
const CALC_STORAGE_FORMAT_VERSION: u16 = 9;
const CALC_STORAGE_CLOCK_SETTINGS_BYTES: usize = 3;
const CALC_STORAGE_CONTRAST_FORMAT_VERSION: u16 = 8;
const CALC_STORAGE_SETTINGS_FORMAT_VERSION: u16 = 5;
const CALC_STORAGE_DECIMAL_FORMAT_VERSION: u16 = 6;
const CALC_STORAGE_MATRIX_COMPACT_FORMAT_VERSION: u16 = 6;
const CALC_STORAGE_VECTOR_DECIMAL_FORMAT_VERSION: u16 = 7;
const CALC_STORAGE_DECIMAL_STATE_BYTES: usize =
    10 * core::mem::size_of::<d991_engine::decimal::Decimal>() + 4;
const CALC_STORAGE_VECTOR_DECIMAL_STATE_BYTES: usize =
    1 + CALC_ENGINE_VECTOR_SLOTS * 3 * core::mem::size_of::<CalcDecimalCompact>();
const CALC_STORAGE_DISPLAY_FORMAT_VERSION: u16 = 2;
const CALC_STORAGE_EXTRA_VARIABLE_FORMAT_VERSION: u16 = 3;
const CALC_STORAGE_FUNCTIONS_FORMAT_VERSION: u16 = 4;
const CALC_STORAGE_LEGACY_FORMAT_VERSION: u16 = 1;
const CALC_STORAGE_V2_STAT_EXTRA_FLAG: u8 = 0x10;
const CALC_STORAGE_NEW_STAT_EXTRA_FLAG: u8 = 0x80;
const CALC_STORAGE_FUNCTION_CAPACITY: usize = 48;
const CALC_STORAGE_FUNCTIONS_BYTES: usize = 2 * CALC_STORAGE_FUNCTION_CAPACITY;
const EMPTY_FUNCTIONS: [u8; CALC_STORAGE_FUNCTIONS_BYTES] = [0; CALC_STORAGE_FUNCTIONS_BYTES];
const CALC_STORAGE_EXTENSION_BASE: usize = CALC_STORAGE_REQUIRED_BYTES;
/* Historical KV program-slot count. The TF KV journal is gone; the address
 * range it occupied stays reserved so the statistics tail record keeps its
 * committed Flash offset (CALC_STORAGE_STAT_EXTRA_BASE). */
const CALC_STORAGE_KV_PROGRAM_SLOTS: usize = 8;
const CALC_STORAGE_STAT_EXTRA_BASE: usize =
    CALC_STORAGE_EXTENSION_BASE + CALC_STORAGE_KV_PROGRAM_SLOTS * 2 * 1024;
const CALC_STORAGE_STAT_EXTRA_HEADER_SIZE: usize = 16;
const CALC_STORAGE_STAT_EXTRA_PAYLOAD_SIZE: usize =
    2 * (CALC_ENGINE_STAT_CAPACITY - CALC_ENGINE_LEGACY_STAT_CAPACITY) * 8
        + CALC_ENGINE_STAT_CAPACITY * 2;
const CALC_STORAGE_STAT_EXTRA_RECORD_SIZE: usize =
    CALC_STORAGE_STAT_EXTRA_HEADER_SIZE + CALC_STORAGE_STAT_EXTRA_PAYLOAD_SIZE;
const CALC_STORAGE_STAT_EXTRA_MAGIC: u32 = 0x5354_3137; /* "ST17" */
/* One scratch block carries the main slot and, when the statistics tables
 * outgrew the legacy 128-sample record, the 848-byte tail record. The
 * Storage task stack is only 448 words, so neither record may live on the
 * stack: an 860-byte frame put SP below the stack base and
 * vApplicationStackOverflowHook latched at the next context switch. Load
 * follows the same rule so no record buffer is ever a stack array. */
const CALC_STORAGE_RECORD_SCRATCH_SIZE: usize =
    CALC_STORAGE_SLOT_SIZE + CALC_STORAGE_STAT_EXTRA_RECORD_SIZE;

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
    /// `calc_storage_status_t`
    CalcStorageStatus {
        Ok = 0,
        ErrorArgument,
        ErrorIo,
        ErrorFormat,
        ErrorCrc,
        ErrorCapacity,
        ErrorNotFound,
        ErrorMemory,
    }
}

c_enum! {
    /// `calc_storage_erase_scope_t`
    CalcStorageEraseScope {
        Calculator = 0,
        All,
    }
}

/// `calc_storage_info_t`
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct CalcStorageInfo {
    pub available: bool,
    pub calculator_data: bool,
    pub extension_data: bool,
    pub total_bytes: u32,
    pub calculator_bytes: u32,
    pub extension_bytes: u32,
}

pub type CalcStorageReadFn =
    Option<unsafe extern "C" fn(context: *mut c_void, address: u32, data: *mut u8, length: usize) -> bool>;
pub type CalcStorageWriteFn =
    Option<unsafe extern "C" fn(context: *mut c_void, address: u32, data: *const u8, length: usize) -> bool>;
pub type CalcStorageAllocateFn =
    Option<unsafe extern "C" fn(context: *mut c_void, size: usize) -> *mut c_void>;
pub type CalcStorageReleaseFn =
    Option<unsafe extern "C" fn(context: *mut c_void, memory: *mut c_void, size: usize)>;

/// `calc_storage_backend_t`
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct CalcStorageBackend {
    pub context: *mut c_void,
    pub size: u32,
    pub read: CalcStorageReadFn,
    pub write: CalcStorageWriteFn,
}

/// `calc_storage_allocator_t`
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct CalcStorageAllocator {
    pub context: *mut c_void,
    pub allocate: CalcStorageAllocateFn,
    pub release: CalcStorageReleaseFn,
}

/// `calculator_storage_t`
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct CalculatorStorage {
    pub backend: CalcStorageBackend,
    pub allocator: CalcStorageAllocator,
    pub next_generation: u32,
}

// ---------------------------------------------------------------------------
// 私有常量与工具
// ---------------------------------------------------------------------------

const RECORD_MAGIC: u32 = 0x4439_3931; /* "D991" */

fn put_u16(out: &mut [u8], value: u16) {
    out[0] = value as u8;
    out[1] = (value >> 8) as u8;
}

fn put_u32(out: &mut [u8], value: u32) {
    out[0] = value as u8;
    out[1] = (value >> 8) as u8;
    out[2] = (value >> 16) as u8;
    out[3] = (value >> 24) as u8;
}

/* Kept out of line on purpose: a fully unrolled `to_le_bytes` loop keeps one
 * 8-byte temporary per element (64 slots = 512 bytes of frame), which the
 * 192-word Storage task cannot afford. One reused temporary is enough. */
#[inline(never)]
fn write_f64_le(out: &mut [u8], value: f64) {
    out.copy_from_slice(&value.to_le_bytes());
}

fn get_u16(data: &[u8]) -> u16 {
    data[0] as u16 | ((data[1] as u16) << 8)
}

fn get_u32(data: &[u8]) -> u32 {
    data[0] as u32 | ((data[1] as u32) << 8) | ((data[2] as u32) << 16) | ((data[3] as u32) << 24)
}

/// 反射 CRC32（poly 0xEDB88320）查表,编译期生成。与逐位移位实现逐位一致,
/// 但每字节一次查表替代 8 次迭代,save/load 与 flash 校验热路径显著提速。
const CRC32_TABLE: [u32; 256] = {
    let mut table = [0u32; 256];
    let mut i = 0;
    while i < 256 {
        let mut crc = i as u32;
        let mut j = 0;
        while j < 8 {
            crc = if crc & 1 != 0 { (crc >> 1) ^ 0xedb8_8320 } else { crc >> 1 };
            j += 1;
        }
        table[i] = crc;
        i += 1;
    }
    table
};

/// 流式 CRC32 中间态（不含末尾取反）,供 flash 分块读取累加。
fn crc32_update(mut crc: u32, data: &[u8]) -> u32 {
    for &byte in data {
        crc = CRC32_TABLE[((crc ^ byte as u32) & 0xff) as usize] ^ (crc >> 8);
    }
    crc
}

fn crc32(data: &[u8]) -> u32 {
    !crc32_update(0xffff_ffff, data)
}

/// 逐位参考实现,仅用于测试证明查表结果逐位一致。
#[cfg(test)]
fn crc32_bitwise_reference(data: &[u8]) -> u32 {
    let mut crc: u32 = 0xffff_ffff;
    for &byte in data {
        crc ^= byte as u32;
        for _ in 0..8 {
            crc = (crc >> 1) ^ (0xedb8_8320 & (crc & 1).wrapping_neg());
        }
    }
    !crc
}

/// `generation_newer`:有符号差比较,处理 u32 回绕。
fn generation_newer(left: u32, right: u32) -> bool {
    left.wrapping_sub(right) as i32 > 0
}

fn supported_record_version(version: u16) -> bool {
    matches!(version,
        CALC_STORAGE_LEGACY_FORMAT_VERSION | CALC_STORAGE_DISPLAY_FORMAT_VERSION |
        CALC_STORAGE_EXTRA_VARIABLE_FORMAT_VERSION | CALC_STORAGE_FUNCTIONS_FORMAT_VERSION |
        CALC_STORAGE_SETTINGS_FORMAT_VERSION | CALC_STORAGE_DECIMAL_FORMAT_VERSION |
        CALC_STORAGE_VECTOR_DECIMAL_FORMAT_VERSION | CALC_STORAGE_CONTRAST_FORMAT_VERSION |
        CALC_STORAGE_FORMAT_VERSION)
}

// ---------------------------------------------------------------------------
// 引擎序列化
// ---------------------------------------------------------------------------

struct PayloadWriter<'a> {
    buf: &'a mut [u8],
    length: usize,
}

impl<'a> PayloadWriter<'a> {
    fn new(buf: &'a mut [u8]) -> Self {
        Self { buf, length: 0 }
    }

    fn append_bytes(&mut self, data: &[u8]) -> bool {
        if self.length + data.len() > CALC_STORAGE_PAYLOAD_CAPACITY {
            return false;
        }
        self.buf[self.length..self.length + data.len()].copy_from_slice(data);
        self.length += data.len();
        true
    }

    fn append_u8(&mut self, value: u8) -> bool {
        self.append_bytes(&[value])
    }

    fn append_u32(&mut self, value: u32) -> bool {
        let mut bytes = [0u8; 4];
        put_u32(&mut bytes, value);
        self.append_bytes(&bytes)
    }

    fn append_decimal(&mut self, value: &d991_engine::decimal::Decimal) -> bool {
        self.append_u8(value.sign) && self.append_u8(value.reserved) &&
            self.append_bytes(&value.exponent.to_le_bytes()) &&
            self.append_bytes(&value.digits)
    }

    fn append_double(&mut self, value: f64) -> bool {
        self.append_bytes(&value.to_le_bytes())
    }

    fn append_matrix_compact(&mut self, matrix: &CalcMatrix) -> bool {
        if matrix.rows as usize > CALC_ENGINE_MAX_MATRIX_SIZE ||
            matrix.columns as usize > CALC_ENGINE_MAX_MATRIX_SIZE ||
            !self.append_u8(matrix.rows) || !self.append_u8(matrix.columns) {
            return false;
        }
        for row in 0..matrix.rows as usize {
            for column in 0..matrix.columns as usize {
                if !self.append_double(matrix.value[row][column]) {
                    return false;
                }
            }
        }
        true
    }
}

fn decimal_shadow(
    binary: f64,
    stored: d991_engine::decimal::Decimal,
    stored_valid: bool,
) -> Option<(d991_engine::decimal::Decimal, bool)> {
    if stored_valid && (!stored.is_valid() || !stored.is_within_cw_range()) {
        return None;
    }
    if stored_valid && stored.to_f64() == binary {
        return Some((stored, true));
    }
    d991_engine::decimal::Decimal::from_f64(binary).map(|value| (value, true))
}

fn decimal_state_within_cw_range(
    valid_mask: u16,
    ans: d991_engine::decimal::Decimal,
    variables: &[d991_engine::decimal::Decimal; 6],
    extras: &[d991_engine::decimal::Decimal; 3],
) -> bool {
    (valid_mask & d991_engine::decimal::DECIMAL_ANS_VALID == 0 ||
        (ans.is_valid() && ans.is_within_cw_range())) &&
    variables.iter().enumerate().all(|(index, value)| {
        let mask = d991_engine::decimal::DECIMAL_VARIABLE_VALID_BASE << index;
        valid_mask & mask == 0 || (value.is_valid() && value.is_within_cw_range())
    }) &&
    extras.iter().enumerate().all(|(index, value)| {
        let mask = d991_engine::decimal::DECIMAL_EXTRA_VALID_BASE << index;
        valid_mask & mask == 0 || (value.is_valid() && value.is_within_cw_range())
    })
}

fn engine_binary_state_is_finite(engine: &CalculatorEngine) -> bool {
    if !engine.ans.is_finite() || !engine.complex_ans.real.is_finite() ||
        !engine.complex_ans.imag.is_finite() ||
        engine.variable.iter().any(|value| !value.is_finite()) ||
        engine.extra_variable.iter().any(|value| !value.is_finite()) {
        return false;
    }
    for matrix in engine.matrix.iter().chain(core::iter::once(&engine.matrix_ans)) {
        for row in 0..matrix.rows as usize {
            for column in 0..matrix.columns as usize {
                if !matrix.value[row][column].is_finite() { return false; }
            }
        }
    }
    for vector in &engine.vector {
        if vector.value.iter().any(|value| !value.is_finite()) { return false; }
    }
    if engine.statistics.count > CALC_ENGINE_STAT_CAPACITY {
        return false;
    }
    let stored_count = if engine.statistics.count > CALC_ENGINE_LEGACY_STAT_CAPACITY {
        CALC_ENGINE_STAT_CAPACITY
    } else {
        CALC_ENGINE_LEGACY_STAT_CAPACITY
    };
    engine.statistics.x[..stored_count].iter().all(|value| value.is_finite()) &&
        engine.statistics.y[..stored_count].iter().all(|value| value.is_finite())
}

fn matrix_dimensions_valid(rows: u8, columns: u8) -> bool {
    let in_range = rows as usize <= CALC_ENGINE_MAX_MATRIX_SIZE &&
        columns as usize <= CALC_ENGINE_MAX_MATRIX_SIZE;
    in_range && ((rows == 0 && columns == 0) || (rows != 0 && columns != 0))
}

fn engine_dimensions_valid(engine: &CalculatorEngine) -> bool {
    engine.matrix.iter().chain(core::iter::once(&engine.matrix_ans))
        .all(|matrix| matrix_dimensions_valid(matrix.rows, matrix.columns)) &&
        engine.vector.iter().all(|vector| matches!(vector.dimension, 0 | 2 | 3))
}

fn vector_decimal_state_valid(engine: &CalculatorEngine) -> bool {
    if engine.decimal_vector_valid_mask & !0x0f != 0 { return false; }
    for slot in 0..CALC_ENGINE_VECTOR_SLOTS {
        let valid = engine.decimal_vector_valid_mask & (1u8 << slot) != 0;
        if valid && !matches!(engine.vector[slot].dimension, 2 | 3) {
            return false;
        }
        for component in 0..3 {
            let compact = if valid {
                engine.decimal_vector[slot][component]
            } else {
                CalcDecimalCompact::ZERO
            };
            let Some(value) = d991_engine::decimal::Decimal::from_compact(compact) else {
                return false;
            };
            if valid && (!value.is_within_cw_range() ||
                value.to_f64() != engine.vector[slot].value[component]) {
                return false;
            }
            if !valid && compact != CalcDecimalCompact::ZERO {
                return false;
            }
        }
    }
    true
}

fn valid_frequency_mhz(mhz: u8) -> bool {
    mhz == 4 || (16..=168).contains(&mhz)
}

fn serialize_engine(
    engine: &CalculatorEngine,
    payload: &mut [u8],
    functions: &[u8],
) -> Option<usize> {
    if functions.len() != CALC_STORAGE_FUNCTIONS_BYTES ||
        functions.chunks(CALC_STORAGE_FUNCTION_CAPACITY)
            .any(|function| !function.contains(&0)) ||
        !engine_dimensions_valid(engine) ||
        !engine_binary_state_is_finite(engine) ||
        !vector_decimal_state_valid(engine) {
        return None;
    }
    let mut w = PayloadWriter::new(payload);
    let (decimal_ans, ans_valid) = decimal_shadow(
        engine.ans,
        engine.decimal_ans,
        engine.decimal_valid_mask & d991_engine::decimal::DECIMAL_ANS_VALID != 0,
    )?;
    let mut decimal_variables = engine.decimal_variable;
    let mut decimal_extras = engine.decimal_extra_variable;
    let mut decimal_valid_mask = if ans_valid {
        d991_engine::decimal::DECIMAL_ANS_VALID
    } else {
        0
    };
    for index in 0..6 {
        let mask = d991_engine::decimal::DECIMAL_VARIABLE_VALID_BASE << index;
        let (value, valid) = decimal_shadow(
            engine.variable[index],
            engine.decimal_variable[index],
            engine.decimal_valid_mask & mask != 0,
        )?;
        decimal_variables[index] = value;
        if valid { decimal_valid_mask |= mask; }
    }
    for index in 0..3 {
        let mask = d991_engine::decimal::DECIMAL_EXTRA_VALID_BASE << index;
        let (value, valid) = decimal_shadow(
            engine.extra_variable[index],
            engine.decimal_extra_variable[index],
            engine.decimal_valid_mask & mask != 0,
        )?;
        decimal_extras[index] = value;
        if valid { decimal_valid_mask |= mask; }
    }
    if !w.append_u8(engine.angle as u8)
        || !w.append_u8(engine.display_settings.number_format)
        || !w.append_u8(engine.display_settings.flags)
        || !w.append_u8(engine.display_settings.output)
        || !w.append_u8(engine.display_settings.contrast)
        || !w.append_double(engine.ans)
        || !w.append_bytes(&engine.complex_ans.real.to_le_bytes())
        || !w.append_bytes(&engine.complex_ans.imag.to_le_bytes())
    {
        return None;
    }
    for index in 0..6 {
        if !w.append_double(engine.variable[index]) {
            return None;
        }
    }
    if !w.append_u32(engine.random_state) {
        return None;
    }
    for index in 0..CALC_ENGINE_MATRIX_SLOTS {
        if !w.append_matrix_compact(&engine.matrix[index]) {
            return None;
        }
    }
    if !w.append_matrix_compact(&engine.matrix_ans) {
        return None;
    }
    for index in 0..CALC_ENGINE_VECTOR_SLOTS {
        if !w.append_u8(engine.vector[index].dimension) {
            return None;
        }
        for element in 0..3 {
            if !w.append_double(engine.vector[index].value[element]) {
                return None;
            }
        }
    }
    // Storage v1 reserves exactly 128 observations per axis. Keep the on-disk
    // slot and the statistics tail offset stable while the RAM engine grows to
    // the CW editor's 160 single-column rows.
    let stored_statistics_count = engine.statistics.count.min(CALC_ENGINE_LEGACY_STAT_CAPACITY);
    if !w.append_u32(stored_statistics_count as u32)
        || !w.append_u8(engine.statistics.paired as u8)
        || !w.append_u8(0)
        || !w.append_u8(0)
        || !w.append_u8(0)
    {
        return None;
    }
    for index in 0..CALC_ENGINE_LEGACY_STAT_CAPACITY {
        if !w.append_double(engine.statistics.x[index]) {
            return None;
        }
    }
    for index in 0..CALC_ENGINE_LEGACY_STAT_CAPACITY {
        if !w.append_double(engine.statistics.y[index]) {
            return None;
        }
    }
    for value in engine.extra_variable {
        if !w.append_double(value) {
            return None;
        }
    }
    for function in functions.chunks(CALC_STORAGE_FUNCTION_CAPACITY) {
        let terminator = function.iter().position(|byte| *byte == 0)?;
        if !w.append_bytes(&function[..=terminator]) ||
            !w.append_bytes(&EMPTY_FUNCTIONS[..CALC_STORAGE_FUNCTION_CAPACITY - terminator - 1]) {
            return None;
        }
    }
    /* v6+ promises the scalar decimal shadows are present. Never silently emit
       a record that reloads those values from lossy binary64 fields. */
    if !w.append_decimal(&decimal_ans) {
        return None;
    }
    for value in decimal_variables {
        if !w.append_decimal(&value) {
            return None;
        }
    }
    for value in decimal_extras {
        if !w.append_decimal(&value) {
            return None;
        }
    }
    if !w.append_bytes(&decimal_valid_mask.to_le_bytes()) ||
        !w.append_bytes(&engine.decimal_reserved.to_le_bytes()) {
        return None;
    }
    if !w.append_u8(engine.decimal_vector_valid_mask) {
        return None;
    }
    for slot in 0..CALC_ENGINE_VECTOR_SLOTS {
        let valid = engine.decimal_vector_valid_mask & (1u8 << slot) != 0;
        for component in 0..3 {
            let compact = if valid {
                engine.decimal_vector[slot][component]
            } else {
                CalcDecimalCompact::ZERO
            };
            if !w.append_u8(compact.sign) ||
                !w.append_u8(compact.exponent as u8) ||
                !w.append_bytes(&compact.digits_bcd) {
                return None;
            }
        }
    }
    let settings = &engine.display_settings;
    let frequencies = [
        settings.idle_frequency_mhz,
        settings.compute_frequency_mhz,
        settings.quiet_frequency_mhz,
    ];
    if !frequencies.into_iter().all(valid_frequency_mhz) || !w.append_bytes(&frequencies) {
        return None;
    }
    Some(w.length)
}

struct PayloadReader<'a> {
    buf: &'a [u8],
    offset: usize,
}

impl<'a> PayloadReader<'a> {
    fn new(buf: &'a [u8]) -> Self {
        Self { buf, offset: 0 }
    }

    fn take_bytes(&mut self, out: &mut [u8]) -> bool {
        if self.offset + out.len() > self.buf.len() {
            return false;
        }
        out.copy_from_slice(&self.buf[self.offset..self.offset + out.len()]);
        self.offset += out.len();
        true
    }

    fn take_u8(&mut self) -> Option<u8> {
        if self.offset + 1 > self.buf.len() {
            return None;
        }
        let value = self.buf[self.offset];
        self.offset += 1;
        Some(value)
    }

    fn take_u32(&mut self) -> Option<u32> {
        let mut bytes = [0u8; 4];
        if !self.take_bytes(&mut bytes) {
            return None;
        }
        Some(get_u32(&bytes))
    }

    fn take_u16(&mut self) -> Option<u16> {
        let mut bytes = [0u8; 2];
        if !self.take_bytes(&mut bytes) {
            return None;
        }
        Some(u16::from_le_bytes(bytes))
    }

    fn take_i16(&mut self) -> Option<i16> {
        let mut bytes = [0u8; 2];
        if !self.take_bytes(&mut bytes) {
            return None;
        }
        Some(i16::from_le_bytes(bytes))
    }

    fn take_decimal(&mut self) -> Option<d991_engine::decimal::Decimal> {
        let sign = self.take_u8()?;
        let reserved = self.take_u8()?;
        let exponent = self.take_i16()?;
        let mut digits = [0u8; d991_engine::decimal::DECIMAL_DIGITS];
        if !self.take_bytes(&mut digits) || sign > 2 || reserved != 0 ||
            digits.iter().any(|digit| *digit > 9) {
            return None;
        }
        let value = d991_engine::decimal::Decimal {
            sign,
            reserved,
            exponent,
            digits,
        };
        if !value.is_valid() {
            return None;
        }
        Some(value)
    }

    fn take_compact_decimal(&mut self) -> Option<CalcDecimalCompact> {
        let sign = self.take_u8()?;
        let exponent = self.take_u8()? as i8;
        let mut digits_bcd = [0u8; 18];
        if !self.take_bytes(&mut digits_bcd) { return None; }
        Some(CalcDecimalCompact { sign, exponent, digits_bcd })
    }

    fn take_f64(&mut self) -> Option<f64> {
        let mut bytes = [0u8; 8];
        if !self.take_bytes(&mut bytes) {
            return None;
        }
        Some(f64::from_le_bytes(bytes))
    }

    fn skip(&mut self, count: usize) -> bool {
        if self.offset + count > self.buf.len() {
            return false;
        }
        self.offset += count;
        true
    }

    fn skip_finite_f64(&mut self, count: usize) -> bool {
        for _ in 0..count {
            let Some(value) = self.take_f64() else { return false };
            if !value.is_finite() { return false; }
        }
        true
    }
}

fn validate_engine_payload(payload: &[u8], version: u16) -> bool {
    let mut r = PayloadReader::new(payload);
    let mut vector_component_offsets = [0usize; CALC_ENGINE_VECTOR_SLOTS];
    let mut vector_dimensions = [0u8; CALC_ENGINE_VECTOR_SLOTS];
    let Some(value) = r.take_u8() else { return false };
    if value > CalcAngle::Gra as u8 {
        return false;
    }
    if version == CALC_STORAGE_LEGACY_FORMAT_VERSION {
        if !r.skip(3) { return false; }
    } else {
        let Some(number_format) = r.take_u8() else { return false };
        let Some(display_flags) = r.take_u8() else { return false };
        let Some(output) = r.take_u8() else { return false };
        let allowed_flags = if version >= CALC_STORAGE_SETTINGS_FORMAT_VERSION {
            0xff
        } else if version >= CALC_STORAGE_EXTRA_VARIABLE_FORMAT_VERSION {
            0xbf
        } else if version == CALC_STORAGE_DISPLAY_FORMAT_VERSION {
            0x1f
        } else {
            0x0f
        };
        let output_valid = if version >= CALC_STORAGE_SETTINGS_FORMAT_VERSION {
            output & !0x0f == 0
        } else {
            output <= 3
        };
        if number_format > 21 || display_flags & !allowed_flags != 0 || !output_valid {
            return false;
        }
        if version >= CALC_STORAGE_CONTRAST_FORMAT_VERSION {
            let Some(contrast) = r.take_u8() else { return false };
            if contrast > 63 {
                return false;
            }
        }
    }
    if !r.skip_finite_f64(3 + 6) || !r.skip(4) {
        return false;
    }
    for _ in 0..(CALC_ENGINE_MATRIX_SLOTS + 1) {
        let Some(rows) = r.take_u8() else { return false };
        let Some(columns) = r.take_u8() else { return false };
        if !matrix_dimensions_valid(rows, columns) {
            return false;
        }
        let elements = if version >= CALC_STORAGE_MATRIX_COMPACT_FORMAT_VERSION {
            rows as usize * columns as usize
        } else {
            CALC_ENGINE_MAX_MATRIX_SIZE * CALC_ENGINE_MAX_MATRIX_SIZE
        };
        if !r.skip_finite_f64(elements) { return false; }
    }
    for vector_index in 0..CALC_ENGINE_VECTOR_SLOTS {
        let Some(dimension) = r.take_u8() else { return false };
        if !matches!(dimension, 0 | 2 | 3) {
            return false;
        }
        vector_dimensions[vector_index] = dimension;
        vector_component_offsets[vector_index] = r.offset;
        for _ in 0..3 {
            let Some(value) = r.take_f64() else { return false };
            if !value.is_finite() { return false; }
        }
    }
    let Some(count) = r.take_u32() else { return false };
    if count as usize > CALC_ENGINE_LEGACY_STAT_CAPACITY || !r.skip(4) ||
        !r.skip_finite_f64(2 * CALC_ENGINE_LEGACY_STAT_CAPACITY) {
        return false;
    }
    if version >= CALC_STORAGE_EXTRA_VARIABLE_FORMAT_VERSION && !r.skip_finite_f64(3) {
        return false;
    }
    if version >= CALC_STORAGE_FUNCTIONS_FORMAT_VERSION {
        let Some(functions) = payload.get(r.offset..r.offset + CALC_STORAGE_FUNCTIONS_BYTES)
        else { return false };
        if functions.chunks(CALC_STORAGE_FUNCTION_CAPACITY)
            .any(|function| !function.contains(&0)) ||
            !r.skip(CALC_STORAGE_FUNCTIONS_BYTES) {
            return false;
        }
    }
    if version >= CALC_STORAGE_DECIMAL_FORMAT_VERSION {
        let remaining = payload.len().saturating_sub(r.offset);
        if version >= CALC_STORAGE_VECTOR_DECIMAL_FORMAT_VERSION {
            let settings_bytes = if version >= CALC_STORAGE_FORMAT_VERSION {
                CALC_STORAGE_CLOCK_SETTINGS_BYTES
            } else {
                0
            };
            if remaining != CALC_STORAGE_DECIMAL_STATE_BYTES +
                CALC_STORAGE_VECTOR_DECIMAL_STATE_BYTES + settings_bytes {
                return false;
            }
        } else if remaining != 0 && remaining != CALC_STORAGE_DECIMAL_STATE_BYTES {
            return false;
        }
        if remaining >= CALC_STORAGE_DECIMAL_STATE_BYTES {
            let Some(ans) = r.take_decimal() else { return false };
            let mut variables = [d991_engine::decimal::Decimal::ZERO; 6];
            let mut extras = [d991_engine::decimal::Decimal::ZERO; 3];
            for value in &mut variables {
                let Some(decimal) = r.take_decimal() else { return false };
                *value = decimal;
            }
            for value in &mut extras {
                let Some(decimal) = r.take_decimal() else { return false };
                *value = decimal;
            }
            let Some(valid_mask) = r.take_u16() else { return false };
            let Some(reserved) = r.take_u16() else { return false };
            if valid_mask & !0x03ff != 0 || reserved != 0 ||
                !decimal_state_within_cw_range(valid_mask, ans, &variables, &extras) {
                return false;
            }
        }
    }
    if version >= CALC_STORAGE_VECTOR_DECIMAL_FORMAT_VERSION {
        let Some(valid_mask) = r.take_u8() else { return false };
        if valid_mask & !0x0f != 0 { return false; }
        for slot in 0..CALC_ENGINE_VECTOR_SLOTS {
            let valid = valid_mask & (1u8 << slot) != 0;
            if valid && !matches!(vector_dimensions[slot], 2 | 3) { return false; }
            for component in 0..3 {
                let Some(compact) = r.take_compact_decimal() else { return false };
                let Some(value) = d991_engine::decimal::Decimal::from_compact(compact)
                else { return false; };
                if valid {
                    let offset = vector_component_offsets[slot] + component * 8;
                    let Some(bytes) = payload.get(offset..offset + 8) else { return false; };
                    let binary = f64::from_le_bytes(bytes.try_into().unwrap());
                    if !value.is_within_cw_range() ||
                        value.to_f64() != binary {
                        return false;
                    }
                } else if compact != CalcDecimalCompact::ZERO {
                    return false;
                }
            }
        }
    }
    if version >= CALC_STORAGE_FORMAT_VERSION {
        for _ in 0..CALC_STORAGE_CLOCK_SETTINGS_BYTES {
            if !r.take_u8().is_some_and(valid_frequency_mhz) {
                return false;
            }
        }
    }
    r.offset == payload.len()
}

unsafe fn deserialize_engine(
    engine: &mut CalculatorEngine,
    payload: &[u8],
    version: u16,
    functions: *mut c_char,
) -> bool {
    if !validate_engine_payload(payload, version) {
        return false;
    }
    /* VctAns is app-local and has never been part of the persisted payload. */
    engine.vector_ans = unsafe { core::mem::zeroed() };
    engine.decimal_vector_ans = [d991_engine::decimal::Decimal::ZERO; 3];
    engine.decimal_vector_ans_valid = false;
    engine.decimal_vector = [[CalcDecimalCompact::ZERO; 3]; CALC_ENGINE_VECTOR_SLOTS];
    engine.decimal_vector_valid_mask = 0;
    engine.display_settings = CalcDisplaySettings::default();
    let mut r = PayloadReader::new(payload);
    let angle = r.take_u8().unwrap();
    engine.angle = match angle {
        1 => CalcAngle::Rad,
        2 => CalcAngle::Gra,
        _ => CalcAngle::Deg,
    };
    if version == CALC_STORAGE_LEGACY_FORMAT_VERSION {
        r.skip(3);
    } else {
        engine.display_settings.number_format = r.take_u8().unwrap();
        let stored_flags = r.take_u8().unwrap();
        engine.display_settings.flags = if version >= CALC_STORAGE_SETTINGS_FORMAT_VERSION {
            stored_flags & 0x7f
        } else if version >= CALC_STORAGE_EXTRA_VARIABLE_FORMAT_VERSION {
            stored_flags & 0x3f
        } else {
            /* v2 used bit 4 as its out-of-payload statistics marker. */
            stored_flags & 0x0f
        };
        engine.display_settings.output = r.take_u8().unwrap();
        if version < CALC_STORAGE_FORMAT_VERSION {
            engine.display_settings.output |= CalcDisplaySettings::default().output;
        }
        engine.display_settings.contrast = if version >= CALC_STORAGE_CONTRAST_FORMAT_VERSION {
            r.take_u8().unwrap()
        } else {
            0x25
        };
    }
    engine.ans = r.take_f64().unwrap();
    engine.complex_ans.real = r.take_f64().unwrap();
    engine.complex_ans.imag = r.take_f64().unwrap();
    for index in 0..6 {
        engine.variable[index] = r.take_f64().unwrap();
    }
    engine.random_state = r.take_u32().unwrap();
    for index in 0..CALC_ENGINE_MATRIX_SLOTS {
        let loaded = if version >= CALC_STORAGE_MATRIX_COMPACT_FORMAT_VERSION {
            take_matrix_compact(&mut r, &mut engine.matrix[index])
        } else {
            take_matrix(&mut r, &mut engine.matrix[index])
        };
        if !loaded {
            return false;
        }
    }
    let loaded = if version >= CALC_STORAGE_MATRIX_COMPACT_FORMAT_VERSION {
        take_matrix_compact(&mut r, &mut engine.matrix_ans)
    } else {
        take_matrix(&mut r, &mut engine.matrix_ans)
    };
    if !loaded {
        return false;
    }
    for index in 0..CALC_ENGINE_VECTOR_SLOTS {
        engine.vector[index].dimension = r.take_u8().unwrap();
        for element in 0..3 {
            engine.vector[index].value[element] = r.take_f64().unwrap();
        }
    }
    let count = r.take_u32().unwrap();
    let paired = r.take_u8().unwrap();
    r.skip(3);
    for index in 0..CALC_ENGINE_LEGACY_STAT_CAPACITY {
        engine.statistics.x[index] = r.take_f64().unwrap();
        engine.statistics.frequency[index] = 1;
    }
    for index in CALC_ENGINE_LEGACY_STAT_CAPACITY..CALC_ENGINE_STAT_CAPACITY {
        engine.statistics.x[index] = 0.0;
        engine.statistics.frequency[index] = 1;
    }
    for index in 0..CALC_ENGINE_LEGACY_STAT_CAPACITY {
        engine.statistics.y[index] = r.take_f64().unwrap();
    }
    for index in CALC_ENGINE_LEGACY_STAT_CAPACITY..CALC_ENGINE_STAT_CAPACITY {
        engine.statistics.y[index] = 0.0;
    }
    engine.statistics.paired = paired != 0;
    engine.statistics.count = count as usize;
    engine.extra_variable = [0.0; 3];
    if version >= CALC_STORAGE_EXTRA_VARIABLE_FORMAT_VERSION {
        for value in &mut engine.extra_variable {
            *value = r.take_f64().unwrap();
        }
    }
    if !functions.is_null() {
        ptr::write_bytes(functions as *mut u8, 0, CALC_STORAGE_FUNCTIONS_BYTES);
    }
    if version >= CALC_STORAGE_FUNCTIONS_FORMAT_VERSION {
        if !functions.is_null() {
            ptr::copy_nonoverlapping(
                payload.as_ptr().add(r.offset),
                functions as *mut u8,
                CALC_STORAGE_FUNCTIONS_BYTES,
            );
        }
        r.skip(CALC_STORAGE_FUNCTIONS_BYTES);
    }
    if version >= CALC_STORAGE_DECIMAL_FORMAT_VERSION && r.offset < payload.len() {
        engine.decimal_ans = r.take_decimal().unwrap();
        for value in &mut engine.decimal_variable {
            *value = r.take_decimal().unwrap();
        }
        for value in &mut engine.decimal_extra_variable {
            *value = r.take_decimal().unwrap();
        }
        engine.decimal_valid_mask = r.take_u16().unwrap();
        engine.decimal_reserved = r.take_u16().unwrap();
        if engine.decimal_valid_mask & !0x03ff != 0 || engine.decimal_reserved != 0 {
            return false;
        }
        if !decimal_state_within_cw_range(engine.decimal_valid_mask,
                engine.decimal_ans, &engine.decimal_variable,
                &engine.decimal_extra_variable) {
            return false;
        }
    } else {
        engine.decimal_valid_mask = 0;
        engine.decimal_reserved = 0;
        d991_engine::decimal::sync_engine_answer(engine, engine.ans);
        for index in 0..6 {
            d991_engine::decimal::sync_engine_variable(
                engine,
                b'A' + index as u8,
                engine.variable[index],
            );
        }
        for index in 0..3 {
            let name = [b'X', b'Y', b'Z'][index];
            d991_engine::decimal::sync_engine_variable(
                engine,
                name,
                engine.extra_variable[index],
            );
        }
    }
    if version >= CALC_STORAGE_VECTOR_DECIMAL_FORMAT_VERSION {
        engine.decimal_vector_valid_mask = r.take_u8().unwrap();
        for slot in 0..CALC_ENGINE_VECTOR_SLOTS {
            for component in 0..3 {
                engine.decimal_vector[slot][component] =
                    r.take_compact_decimal().unwrap();
            }
        }
    }
    if version >= CALC_STORAGE_FORMAT_VERSION {
        engine.display_settings.idle_frequency_mhz = r.take_u8().unwrap();
        engine.display_settings.compute_frequency_mhz = r.take_u8().unwrap();
        engine.display_settings.quiet_frequency_mhz = r.take_u8().unwrap();
    }
    true
}

fn take_matrix_compact(r: &mut PayloadReader, matrix: &mut CalcMatrix) -> bool {
    let Some(rows) = r.take_u8() else { return false };
    let Some(columns) = r.take_u8() else { return false };
    if !matrix_dimensions_valid(rows, columns) {
        return false;
    }
    matrix.rows = rows;
    matrix.columns = columns;
    for row in 0..CALC_ENGINE_MAX_MATRIX_SIZE {
        for column in 0..CALC_ENGINE_MAX_MATRIX_SIZE {
            matrix.value[row][column] = 0.0;
        }
    }
    for row in 0..rows as usize {
        for column in 0..columns as usize {
            let Some(value) = r.take_f64() else { return false };
            matrix.value[row][column] = value;
        }
    }
    true
}

fn take_matrix(r: &mut PayloadReader, matrix: &mut CalcMatrix) -> bool {
    let Some(rows) = r.take_u8() else { return false };
    let Some(columns) = r.take_u8() else { return false };
    if !matrix_dimensions_valid(rows, columns) {
        return false;
    }
    matrix.rows = rows;
    matrix.columns = columns;
    for row in 0..CALC_ENGINE_MAX_MATRIX_SIZE {
        for column in 0..CALC_ENGINE_MAX_MATRIX_SIZE {
            let Some(value) = r.take_f64() else { return false };
            matrix.value[row][column] = value;
        }
    }
    true
}

// ---------------------------------------------------------------------------
// scratch 分配器封装
// ---------------------------------------------------------------------------

unsafe fn scratch_allocate(storage: *const CalculatorStorage, size: usize) -> *mut u8 {
    let storage = &*storage;
    let (Some(allocate), Some(_release)) = (storage.allocator.allocate, storage.allocator.release)
    else {
        return ptr::null_mut();
    };
    if size == 0 {
        return ptr::null_mut();
    }
    allocate(storage.allocator.context, size) as *mut u8
}

unsafe fn scratch_release(storage: *const CalculatorStorage, memory: *mut u8, size: usize) {
    if memory.is_null() || size == 0 {
        return;
    }
    let storage = &*storage;
    let Some(release) = storage.allocator.release else { return };
    ptr::write_bytes(memory, 0, size);
    release(storage.allocator.context, memory as *mut c_void, size);
}

unsafe fn backend_read(storage: &CalculatorStorage, address: u32, data: &mut [u8]) -> bool {
    match storage.backend.read {
        Some(read) => read(
            storage.backend.context,
            address,
            data.as_mut_ptr(),
            data.len(),
        ),
        None => false,
    }
}

unsafe fn backend_write(storage: &CalculatorStorage, address: u32, data: &[u8]) -> bool {
    match storage.backend.write {
        Some(write) => write(
            storage.backend.context,
            address,
            data.as_ptr(),
            data.len(),
        ),
        None => false,
    }
}

// ---------------------------------------------------------------------------
// C ABI 导出
// ---------------------------------------------------------------------------

/// `calculator_storage_init`
#[no_mangle]
pub unsafe extern "C" fn calculator_storage_init(
    storage: *mut CalculatorStorage,
    backend: *const CalcStorageBackend,
    allocator: *const CalcStorageAllocator,
) {
    if storage.is_null() {
        return;
    }
    ptr::write_bytes(storage as *mut u8, 0, core::mem::size_of::<CalculatorStorage>());
    if !backend.is_null() {
        (*storage).backend = *backend;
    }
    if !allocator.is_null() {
        (*storage).allocator = *allocator;
    }
}

/// `calculator_storage_save`
#[no_mangle]
pub unsafe extern "C" fn calculator_storage_save(
    storage: *mut CalculatorStorage,
    engine: *const CalculatorEngine,
) -> CalcStorageStatus {
    calculator_storage_save_with_functions(storage, engine, EMPTY_FUNCTIONS.as_ptr() as *const c_char)
}

/// `calculator_storage_save_with_functions`: v5 settings flags; v4 added f(x)/g(x).
#[no_mangle]
pub unsafe extern "C" fn calculator_storage_save_with_functions(
    storage: *mut CalculatorStorage,
    engine: *const CalculatorEngine,
    functions: *const c_char,
) -> CalcStorageStatus {
    if storage.is_null()
        || engine.is_null()
        || (*storage).backend.read.is_none()
        || (*storage).backend.write.is_none()
        || ((*storage).backend.size as usize) < CALC_STORAGE_REQUIRED_BYTES
    {
        return CalcStorageStatus::ErrorArgument;
    }
    let storage = &mut *storage;
    let engine = &*engine;
    let functions = if functions.is_null() {
        &EMPTY_FUNCTIONS[..]
    } else {
        core::slice::from_raw_parts(functions as *const u8,
                                    CALC_STORAGE_FUNCTIONS_BYTES)
    };
    if functions.chunks(CALC_STORAGE_FUNCTION_CAPACITY)
        .any(|function| !function.contains(&0)) {
        return CalcStorageStatus::ErrorArgument;
    }
    if engine.statistics.count > CALC_ENGINE_STAT_CAPACITY {
        return CalcStorageStatus::ErrorArgument;
    }
    let scratch = scratch_allocate(storage, CALC_STORAGE_RECORD_SCRATCH_SIZE);
    if scratch.is_null() {
        return CalcStorageStatus::ErrorMemory;
    }
    let record = scratch;
    let mut status = CalcStorageStatus::Ok;
    let record_slice = core::slice::from_raw_parts_mut(record, CALC_STORAGE_SLOT_SIZE);
    record_slice.fill(0xff);
    let payload_length = match serialize_engine(engine,
        &mut record_slice[CALC_STORAGE_HEADER_SIZE..], functions) {
        Some(length) => length,
        None => {
            status = CalcStorageStatus::ErrorCapacity;
            0
        }
    };
    if status == CalcStorageStatus::Ok {
        let mut generation = storage.next_generation.wrapping_add(1);
        if generation == 0 {
            generation = 1;
        }
        let slot = generation & 1;
        put_u32(&mut record_slice[0..4], RECORD_MAGIC);
        put_u16(&mut record_slice[4..6], CALC_STORAGE_FORMAT_VERSION);
        put_u16(&mut record_slice[6..8], payload_length as u16);
        put_u32(&mut record_slice[8..12], generation);
        if engine.statistics.count > CALC_ENGINE_LEGACY_STAT_CAPACITY {
            let extended = core::slice::from_raw_parts_mut(
                record.add(CALC_STORAGE_SLOT_SIZE),
                CALC_STORAGE_STAT_EXTRA_RECORD_SIZE,
            );
            extended.fill(0xff);
            put_u32(&mut extended[0..4], CALC_STORAGE_STAT_EXTRA_MAGIC);
            put_u32(&mut extended[4..8], generation);
            put_u32(&mut extended[8..12], engine.statistics.count as u32);
            for index in 0..32 {
                let offset = CALC_STORAGE_STAT_EXTRA_HEADER_SIZE + index * 8;
                write_f64_le(&mut extended[offset..offset + 8],
                             engine.statistics.x[128 + index]);
                let offset = CALC_STORAGE_STAT_EXTRA_HEADER_SIZE + (32 + index) * 8;
                write_f64_le(&mut extended[offset..offset + 8],
                             engine.statistics.y[128 + index]);
            }
            let frequency_offset = CALC_STORAGE_STAT_EXTRA_HEADER_SIZE + 64 * 8;
            for index in 0..CALC_ENGINE_STAT_CAPACITY {
                let offset = frequency_offset + index * 2;
                extended[offset..offset + 2]
                .copy_from_slice(&engine.statistics.frequency[index].to_le_bytes());
            }
            let checksum = crc32(&extended[CALC_STORAGE_STAT_EXTRA_HEADER_SIZE..]);
            put_u32(&mut extended[12..16], checksum);
            let extra_slot = generation as usize & 1;
            if !backend_write(storage,
                (CALC_STORAGE_STAT_EXTRA_BASE + extra_slot * CALC_STORAGE_STAT_EXTRA_RECORD_SIZE) as u32,
                extended) {
                status = CalcStorageStatus::ErrorIo;
            } else {
                record_slice[CALC_STORAGE_HEADER_SIZE + 2] |= CALC_STORAGE_NEW_STAT_EXTRA_FLAG;
            }
        }
        let payload_crc = crc32(&record_slice[CALC_STORAGE_HEADER_SIZE..CALC_STORAGE_HEADER_SIZE + payload_length]);
        put_u32(&mut record_slice[12..16], payload_crc);
        if status != CalcStorageStatus::Ok {
            // Keep the previous main record authoritative if the statistics
            // tail could not be committed.
        } else if !backend_write(
            storage,
            (slot as usize * CALC_STORAGE_SLOT_SIZE) as u32,
            record_slice,
        ) {
            status = CalcStorageStatus::ErrorIo;
        } else {
            storage.next_generation = generation;
        }
    }
    scratch_release(storage, scratch, CALC_STORAGE_RECORD_SCRATCH_SIZE);
    status
}

/// `calculator_storage_load`
#[no_mangle]
pub unsafe extern "C" fn calculator_storage_load(
    storage: *mut CalculatorStorage,
    engine: *mut CalculatorEngine,
) -> CalcStorageStatus {
    calculator_storage_load_with_functions(storage, engine, ptr::null_mut())
}

/// `calculator_storage_load_with_functions`: restore f(x)/g(x) definitions.
#[no_mangle]
pub unsafe extern "C" fn calculator_storage_load_with_functions(
    storage: *mut CalculatorStorage,
    engine: *mut CalculatorEngine,
    functions: *mut c_char,
) -> CalcStorageStatus {
    if storage.is_null()
        || engine.is_null()
        || (*storage).backend.read.is_none()
        || ((*storage).backend.size as usize) < CALC_STORAGE_REQUIRED_BYTES
    {
        return CalcStorageStatus::ErrorArgument;
    }
    let storage = &mut *storage;
    let engine = &mut *engine;
    if !functions.is_null() {
        ptr::write_bytes(functions as *mut u8, 0, CALC_STORAGE_FUNCTIONS_BYTES);
    }
    let scratch = scratch_allocate(storage, CALC_STORAGE_RECORD_SCRATCH_SIZE);
    if scratch.is_null() {
        return CalcStorageStatus::ErrorMemory;
    }
    let record = scratch;
    let record_slice = core::slice::from_raw_parts_mut(record, CALC_STORAGE_SLOT_SIZE);
    let mut selected_generation: u32 = 0;
    let mut found = false;
    let mut selected_has_stats_extra = false;
    for slot in 0..2u32 {
        if !backend_read(
            storage,
            (slot as usize * CALC_STORAGE_SLOT_SIZE) as u32,
            record_slice,
        ) {
            continue;
        }
        let version = get_u16(&record_slice[4..6]);
        let payload_length = get_u16(&record_slice[6..8]) as usize;
        let generation = get_u32(&record_slice[8..12]);
        if get_u32(&record_slice[0..4]) != RECORD_MAGIC
            || !supported_record_version(version)
            || payload_length > CALC_STORAGE_PAYLOAD_CAPACITY
            || crc32(&record_slice[CALC_STORAGE_HEADER_SIZE..CALC_STORAGE_HEADER_SIZE + payload_length])
                != get_u32(&record_slice[12..16])
            || (found && !generation_newer(generation, selected_generation))
        {
            continue;
        }
        if !deserialize_engine(
            engine,
            &record_slice[CALC_STORAGE_HEADER_SIZE..CALC_STORAGE_HEADER_SIZE + payload_length],
            version,
            functions,
        ) {
            continue;
        }
        selected_generation = generation;
        selected_has_stats_extra = if version == CALC_STORAGE_LEGACY_FORMAT_VERSION {
            record_slice[CALC_STORAGE_HEADER_SIZE + 1] != 0
        } else if version == CALC_STORAGE_DISPLAY_FORMAT_VERSION {
            record_slice[CALC_STORAGE_HEADER_SIZE + 2] &
                CALC_STORAGE_V2_STAT_EXTRA_FLAG != 0
        } else {
            record_slice[CALC_STORAGE_HEADER_SIZE + 2] &
                CALC_STORAGE_NEW_STAT_EXTRA_FLAG != 0
        };
        found = true;
    }
    let mut status = CalcStorageStatus::Ok;
    if !found {
        status = CalcStorageStatus::ErrorFormat;
    } else {
        storage.next_generation = selected_generation;
        if selected_has_stats_extra {
            let extended = core::slice::from_raw_parts_mut(
                record.add(CALC_STORAGE_SLOT_SIZE),
                CALC_STORAGE_STAT_EXTRA_RECORD_SIZE,
            );
            let extra_slot = selected_generation as usize & 1;
            if !backend_read(storage,
                (CALC_STORAGE_STAT_EXTRA_BASE + extra_slot * CALC_STORAGE_STAT_EXTRA_RECORD_SIZE) as u32,
                extended) ||
                get_u32(&extended[0..4]) != CALC_STORAGE_STAT_EXTRA_MAGIC ||
                get_u32(&extended[4..8]) != selected_generation ||
                get_u32(&extended[8..12]) <= CALC_ENGINE_LEGACY_STAT_CAPACITY as u32 ||
                get_u32(&extended[8..12]) > CALC_ENGINE_STAT_CAPACITY as u32 ||
                crc32(&extended[CALC_STORAGE_STAT_EXTRA_HEADER_SIZE..]) != get_u32(&extended[12..16]) {
                status = CalcStorageStatus::ErrorFormat;
            } else {
                for index in 0..32 {
                    let x_offset = CALC_STORAGE_STAT_EXTRA_HEADER_SIZE + index * 8;
                    let y_offset = CALC_STORAGE_STAT_EXTRA_HEADER_SIZE + (32 + index) * 8;
                    engine.statistics.x[128 + index] =
                        f64::from_le_bytes(extended[x_offset..x_offset + 8].try_into().unwrap());
                    engine.statistics.y[128 + index] =
                        f64::from_le_bytes(extended[y_offset..y_offset + 8].try_into().unwrap());
                }
                let frequency_offset = CALC_STORAGE_STAT_EXTRA_HEADER_SIZE + 64 * 8;
                for index in 0..CALC_ENGINE_STAT_CAPACITY {
                    let offset = frequency_offset + index * 2;
                    engine.statistics.frequency[index] =
                        u16::from_le_bytes(extended[offset..offset + 2].try_into().unwrap());
                }
                engine.statistics.count = get_u32(&extended[8..12]) as usize;
            }
        }
    }
    scratch_release(storage, scratch, CALC_STORAGE_RECORD_SCRATCH_SIZE);
    status
}

/// `calculator_storage_inspect`
#[no_mangle]
pub unsafe extern "C" fn calculator_storage_inspect(
    storage: *const CalculatorStorage,
    info: *mut CalcStorageInfo,
) -> CalcStorageStatus {
    if storage.is_null()
        || info.is_null()
        || (*storage).backend.read.is_none()
        || ((*storage).backend.size as usize) < CALC_STORAGE_REQUIRED_BYTES
    {
        return CalcStorageStatus::ErrorArgument;
    }
    let storage = &*storage;
    let info = &mut *info;
    ptr::write_bytes(
        info as *mut CalcStorageInfo as *mut u8,
        0,
        core::mem::size_of::<CalcStorageInfo>(),
    );
    info.available = true;
    info.total_bytes = storage.backend.size;
    info.calculator_bytes = CALC_STORAGE_REQUIRED_BYTES as u32;
    /* No TF extension storage exists: the reserved extension range never
     * holds data, so the extension fields stay zero/false. */
    info.calculator_data = storage.next_generation != 0;
    CalcStorageStatus::Ok
}

/// `calculator_storage_erase`
#[no_mangle]
pub unsafe extern "C" fn calculator_storage_erase(
    storage: *mut CalculatorStorage,
    scope: CalcStorageEraseScope,
) -> CalcStorageStatus {
    if storage.is_null()
        || (*storage).backend.write.is_none()
        || ((*storage).backend.size as usize) < CALC_STORAGE_REQUIRED_BYTES
        || scope as u32 > CalcStorageEraseScope::All as u32
    {
        return CalcStorageStatus::ErrorArgument;
    }
    let storage = &mut *storage;
    let erased = [0xffu8; 64];
    let mut start = 0u32;
    let end = if scope == CalcStorageEraseScope::Calculator {
        CALC_STORAGE_EXTENSION_BASE as u32
    } else {
        storage.backend.size
    };
    while start < end {
        let length = (end - start).min(erased.len() as u32) as usize;
        if !backend_write(storage, start, &erased[..length]) {
            return CalcStorageStatus::ErrorIo;
        }
        start += length as u32;
    }
    storage.next_generation = 0;
    CalcStorageStatus::Ok
}

/// `calculator_storage_status_text`
#[no_mangle]
pub unsafe extern "C" fn calculator_storage_status_text(status: CalcStorageStatus) -> *const c_char {
    if status == CalcStorageStatus::ErrorMemory {
        return b"RAM insufficient\0".as_ptr() as *const c_char;
    }
    const TEXT: [&[u8]; 7] = [
        b"OK\0",
        "\u{53c2}\u{6570}\u{9519}\u{8bef}\u{0}".as_bytes(),
        "\u{5b58}\u{50a8}\u{8bfb}\u{5199}\u{9519}\u{8bef}\u{0}".as_bytes(),
        "\u{5b58}\u{50a8}\u{683c}\u{5f0f}\u{9519}\u{8bef}\u{0}".as_bytes(),
        "\u{6821}\u{9a8c}\u{5931}\u{8d25}\u{0}".as_bytes(),
        "\u{5b58}\u{50a8}\u{5bb9}\u{91cf}\u{4e0d}\u{8db3}\u{0}".as_bytes(),
        "\u{6570}\u{636e}\u{4e0d}\u{5b58}\u{5728}\u{0}".as_bytes(),
    ];
    let index = status as u32 as usize;
    if index < TEXT.len() {
        TEXT[index].as_ptr() as *const c_char
    } else {
        "\u{672a}\u{77e5}\u{5b58}\u{50a8}\u{9519}\u{8bef}\u{0}".as_ptr() as *const c_char
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use d991_engine::decimal::Decimal;

    fn out_of_range_decimal() -> Decimal {
        Decimal::parse(b"9.9999999991e99").unwrap()
    }

    #[test]
    fn valid_decimal_shadows_must_remain_inside_cw_range() {
        let zero = Decimal::ZERO;
        let normal = Decimal::parse(b"12.5").unwrap();
        let invalid = out_of_range_decimal();
        let invalid_zero = Decimal { sign: 0, reserved: 0, exponent: 1, digits: [0; 36] };
        let variables = [normal; 6];
        let extras = [normal; 3];
        assert!(normal.is_valid());
        assert!(normal.is_within_cw_range());
        assert!(invalid.is_valid());
        assert!(!invalid.is_within_cw_range());
        assert!(!decimal_state_within_cw_range(
            d991_engine::decimal::DECIMAL_ANS_VALID, invalid,
            &variables, &extras));
        assert!(!decimal_state_within_cw_range(
            d991_engine::decimal::DECIMAL_ANS_VALID, invalid_zero,
            &variables, &extras));
        for index in 0..6 {
            let mut values = [normal; 6];
            values[index] = invalid;
            let mask = d991_engine::decimal::DECIMAL_VARIABLE_VALID_BASE << index;
            assert!(!decimal_state_within_cw_range(mask, zero,
                &values, &extras), "variable shadow index {index}");
        }
        for index in 0..3 {
            let mut values = [normal; 3];
            values[index] = invalid;
            let mask = d991_engine::decimal::DECIMAL_EXTRA_VALID_BASE << index;
            assert!(!decimal_state_within_cw_range(mask, zero,
                &variables, &values), "extra shadow index {index}");
        }
        assert!(decimal_state_within_cw_range(0, invalid,
            &[invalid; 6], &[invalid; 3]));
        assert!(decimal_state_within_cw_range(
            d991_engine::decimal::DECIMAL_ANS_VALID, normal,
            &variables, &extras));
    }

    #[test]
    fn v7_payload_range_validation_precedes_deserialization() {
        let mut engine: CalculatorEngine = unsafe { core::mem::zeroed() };
        unsafe { d991_engine::api::calculator_engine_init(&mut engine) };
        d991_engine::decimal::sync_engine_answer(&mut engine, 1.0);
        let ordinary = Decimal::parse(b"12.5").unwrap();
        assert!(d991_engine::decimal::sync_engine_variable_decimal(
            &mut engine, b'A', ordinary));
        assert!(d991_engine::decimal::sync_engine_variable_decimal(
            &mut engine, b'X', ordinary));
        let vector_values = [Decimal::from_i64(1).divide(Decimal::from_i64(3)).unwrap(),
            Decimal::from_i64(2), Decimal::ZERO];
        assert_eq!(unsafe {
            d991_engine::api::calculator_engine_sync_vector_decimal_cw_v1(
                &mut engine, 0, 2, vector_values.as_ptr())
        }, d991_engine::types::CalcStatus::Ok);
        let functions = [0u8; CALC_STORAGE_FUNCTIONS_BYTES];
        let mut payload = [0u8; CALC_STORAGE_PAYLOAD_CAPACITY];
        let length = serialize_engine(&engine, &mut payload, &functions).unwrap();
        assert!(validate_engine_payload(&payload[..length],
                                        CALC_STORAGE_FORMAT_VERSION));
        let matrix_start = 5 + (3 + 6) * 8 + 4;
        payload[matrix_start] = 0;
        payload[matrix_start + 1] = 1;
        assert!(!validate_engine_payload(&payload[..length],
                                         CALC_STORAGE_FORMAT_VERSION));
        payload[matrix_start + 1] = 0;
        payload[matrix_start] = 1;
        assert!(!validate_engine_payload(&payload[..length],
                                         CALC_STORAGE_FORMAT_VERSION));
        payload[matrix_start] = 0;
        let vector_start = matrix_start + 2 * (CALC_ENGINE_MATRIX_SLOTS + 1);
        payload[vector_start] = 1;
        assert!(!validate_engine_payload(&payload[..length],
                                         CALC_STORAGE_FORMAT_VERSION));
        payload[vector_start] = 2;
        assert!(validate_engine_payload(&payload[..length],
                                        CALC_STORAGE_FORMAT_VERSION));
        let mut original_ans_f64 = [0u8; 8];
        /* ans follows the 5-byte display header (angle, number_format, flags,
         * output, contrast). */
        original_ans_f64.copy_from_slice(&payload[5..13]);
        payload[5..13].copy_from_slice(&f64::NAN.to_le_bytes());
        assert!(!validate_engine_payload(&payload[..length],
                                         CALC_STORAGE_FORMAT_VERSION));
        payload[5..13].copy_from_slice(&original_ans_f64);
        let decimal_start = length - CALC_STORAGE_VECTOR_DECIMAL_STATE_BYTES -
            CALC_STORAGE_DECIMAL_STATE_BYTES;
        let mut original_ans = [0u8; 40];
        original_ans.copy_from_slice(&payload[decimal_start..decimal_start + 40]);
        let invalid_bytes = {
            let mut bytes = [9u8; 40];
            bytes[0] = 1;
            bytes[1] = 0;
            bytes[2] = 99;
            bytes[3] = 0;
            bytes
        };
        payload[decimal_start..decimal_start + 40].copy_from_slice(&invalid_bytes);
        assert!(!validate_engine_payload(&payload[..length],
                                         CALC_STORAGE_FORMAT_VERSION));
        payload[decimal_start..decimal_start + 40].copy_from_slice(&original_ans);
        /* Decimal zero has a canonical all-zero exponent and mantissa. */
        payload[decimal_start..decimal_start + 40].fill(0);
        payload[decimal_start + 2] = 1;
        assert!(!validate_engine_payload(&payload[..length],
                                         CALC_STORAGE_FORMAT_VERSION));
        payload[decimal_start..decimal_start + 40].copy_from_slice(&original_ans);
        for decimal_index in [1usize, 7usize] { /* A and X shadows */
            let start = decimal_start + decimal_index * 40;
            let mut original = [0u8; 40];
            original.copy_from_slice(&payload[start..start + 40]);
            payload[start..start + 40].copy_from_slice(&invalid_bytes);
            assert!(!validate_engine_payload(&payload[..length],
                                             CALC_STORAGE_FORMAT_VERSION));
            payload[start..start + 40].copy_from_slice(&original);
        }
    }

    #[test]
    fn v7_vector_decimal_state_round_trips_and_v6_migrates_as_binary64() {
        let mut engine: CalculatorEngine = unsafe { core::mem::zeroed() };
        unsafe { d991_engine::api::calculator_engine_init(&mut engine) };
        let vector_values = [Decimal::from_i64(1).divide(Decimal::from_i64(3)).unwrap(),
                             Decimal::from_i64(-2), Decimal::ZERO];
        assert_eq!(unsafe {
            d991_engine::api::calculator_engine_sync_vector_decimal_cw_v1(
                &mut engine, 2, 2, vector_values.as_ptr())
        }, d991_engine::types::CalcStatus::Ok);
        let functions = [0u8; CALC_STORAGE_FUNCTIONS_BYTES];
        let mut payload = [0u8; CALC_STORAGE_PAYLOAD_CAPACITY];
        let length = serialize_engine(&engine, &mut payload, &functions).unwrap();
        assert!(validate_engine_payload(&payload[..length],
                                        CALC_STORAGE_FORMAT_VERSION));

        let mut loaded: CalculatorEngine = unsafe { core::mem::zeroed() };
        unsafe { d991_engine::api::calculator_engine_init(&mut loaded) };
        assert!(unsafe { deserialize_engine(&mut loaded, &payload[..length],
            CALC_STORAGE_FORMAT_VERSION, core::ptr::null_mut()) });
        assert_eq!(loaded.decimal_vector_valid_mask, 1u8 << 2);
        assert_eq!(loaded.decimal_vector[2][0], vector_values[0].to_compact().unwrap());
        let mut loaded_value = Decimal::ZERO;
        assert_eq!(unsafe {
            d991_engine::api::calculator_engine_get_vector_component_decimal_cw_v1(
                &loaded, 2, 0, &mut loaded_value)
        }, d991_engine::types::CalcStatus::Ok);
        assert_eq!(loaded_value, vector_values[0]);

        let vector_tail_start = length - CALC_STORAGE_CLOCK_SETTINGS_BYTES -
            CALC_STORAGE_VECTOR_DECIMAL_STATE_BYTES;
        let v6_length = vector_tail_start;
        /* A genuine pre-v8 record carries no contrast byte (payload offset 4).
         * Strip it as well as the vector-decimal tail so the result really is a
         * v6-layout record, then check it validates and migrates. */
        let mut v6_payload = [0u8; CALC_STORAGE_PAYLOAD_CAPACITY];
        v6_payload[..4].copy_from_slice(&payload[..4]);
        v6_payload[4..v6_length - 1].copy_from_slice(&payload[5..v6_length]);
        let v6_length = v6_length - 1;
        assert!(validate_engine_payload(&v6_payload[..v6_length],
                                        CALC_STORAGE_DECIMAL_FORMAT_VERSION));
        loaded.decimal_vector_valid_mask = 0x0f;
        assert!(unsafe { deserialize_engine(&mut loaded, &v6_payload[..v6_length],
            CALC_STORAGE_DECIMAL_FORMAT_VERSION, core::ptr::null_mut()) });
        assert_eq!(loaded.vector[2].dimension, 2);
        assert_eq!(loaded.decimal_vector_valid_mask, 0);
        assert!(loaded.decimal_vector.iter().flatten().all(|value|
            *value == CalcDecimalCompact::ZERO));

        let first_valid_shadow_start = vector_tail_start + 1 + 2 * 3 *
            core::mem::size_of::<CalcDecimalCompact>();
        let original = payload[first_valid_shadow_start + 2];
        payload[first_valid_shadow_start + 2] = (original & 0xf0) | 0x0a;
        assert!(!validate_engine_payload(&payload[..length],
                                         CALC_STORAGE_FORMAT_VERSION));
        payload[first_valid_shadow_start + 2] = original;
        payload[vector_tail_start] |= 0x80;
        assert!(!validate_engine_payload(&payload[..length],
                                         CALC_STORAGE_FORMAT_VERSION));
    }

    #[test]
    fn display_and_clock_settings_roundtrip_and_migrate_old_records() {
        let mut engine: CalculatorEngine = unsafe { core::mem::zeroed() };
        unsafe { d991_engine::api::calculator_engine_init(&mut engine) };
        /* A fresh engine defaults to the historical contrast level. */
        assert_eq!(engine.display_settings.contrast, 0x25);
        engine.display_settings.contrast = 40;
        engine.display_settings.output = 0;
        engine.display_settings.idle_frequency_mhz = 88;
        engine.display_settings.compute_frequency_mhz = 168;
        engine.display_settings.quiet_frequency_mhz = 16;
        let functions = [0u8; CALC_STORAGE_FUNCTIONS_BYTES];
        let mut payload = [0u8; CALC_STORAGE_PAYLOAD_CAPACITY];
        let length = serialize_engine(&engine, &mut payload, &functions).unwrap();
        assert!(validate_engine_payload(&payload[..length],
                                        CALC_STORAGE_FORMAT_VERSION));

        let mut loaded: CalculatorEngine = unsafe { core::mem::zeroed() };
        unsafe { d991_engine::api::calculator_engine_init(&mut loaded) };
        assert!(unsafe { deserialize_engine(&mut loaded, &payload[..length],
            CALC_STORAGE_FORMAT_VERSION, core::ptr::null_mut()) });
        assert_eq!(loaded.display_settings.contrast, 40);
        assert_eq!(loaded.display_settings.output, 0);
        assert_eq!(loaded.display_settings.idle_frequency_mhz, 88);
        assert_eq!(loaded.display_settings.compute_frequency_mhz, 168);
        assert_eq!(loaded.display_settings.quiet_frequency_mhz, 16);

        let v8_length = length - CALC_STORAGE_CLOCK_SETTINGS_BYTES;
        assert!(unsafe { deserialize_engine(&mut loaded, &payload[..v8_length],
            CALC_STORAGE_CONTRAST_FORMAT_VERSION, core::ptr::null_mut()) });
        assert_eq!(loaded.display_settings.contrast, 40);
        assert_eq!(loaded.display_settings.output, CalcDisplaySettings::default().output);
        assert_eq!(loaded.display_settings.idle_frequency_mhz, 100);
        assert_eq!(loaded.display_settings.compute_frequency_mhz, 160);
        assert_eq!(loaded.display_settings.quiet_frequency_mhz, 4);

        /* A v7 record has no contrast byte (offset 4); stripping it yields a
         * genuine pre-v8 layout that must load the 0x25 default. */
        let mut old_payload = [0u8; CALC_STORAGE_PAYLOAD_CAPACITY];
        old_payload[..4].copy_from_slice(&payload[..4]);
        old_payload[4..v8_length - 1].copy_from_slice(&payload[5..v8_length]);
        let old_length = v8_length - 1;
        assert!(validate_engine_payload(&old_payload[..old_length],
                                        CALC_STORAGE_VECTOR_DECIMAL_FORMAT_VERSION));
        assert!(unsafe { deserialize_engine(&mut loaded, &old_payload[..old_length],
            CALC_STORAGE_VECTOR_DECIMAL_FORMAT_VERSION, core::ptr::null_mut()) });
        assert_eq!(loaded.display_settings.contrast, 0x25);

        /* Out-of-range contrast is rejected by payload validation. */
        payload[4] = 64;
        assert!(!validate_engine_payload(&payload[..length],
                                         CALC_STORAGE_FORMAT_VERSION));
        payload[4] = 63;
        assert!(validate_engine_payload(&payload[..length],
                                        CALC_STORAGE_FORMAT_VERSION));
        payload[length - 1] = 5;
        assert!(!validate_engine_payload(&payload[..length], CALC_STORAGE_FORMAT_VERSION));
    }

    #[test]
    fn serializer_rejects_non_finite_binary_state() {
        let mut engine: CalculatorEngine = unsafe { core::mem::zeroed() };
        unsafe { d991_engine::api::calculator_engine_init(&mut engine) };
        assert!(engine_binary_state_is_finite(&engine));
        assert!(engine_dimensions_valid(&engine));
        let functions = [0u8; CALC_STORAGE_FUNCTIONS_BYTES];
        let mut payload = [0u8; CALC_STORAGE_PAYLOAD_CAPACITY];
        assert!(serialize_engine(&engine, &mut payload, &functions).is_some());
        engine.matrix[0].rows = 1;
        engine.matrix[0].columns = 1;
        engine.matrix[0].value[0][0] = 2.0;
        engine.matrix[0].value[9][9] = f64::NAN; /* not serialized */
        engine.statistics.x[CALC_ENGINE_LEGACY_STAT_CAPACITY] = f64::NAN;
        assert!(engine_binary_state_is_finite(&engine));
        assert!(serialize_engine(&engine, &mut payload, &functions).is_some());
        engine.matrix[0].value[0][0] = f64::NAN; /* serialized cell */
        assert!(!engine_binary_state_is_finite(&engine));
        assert!(serialize_engine(&engine, &mut payload, &functions).is_none());
        engine.matrix[0].rows = 0;
        engine.matrix[0].columns = 0;
        engine.matrix[0].value[0][0] = 0.0;
        engine.matrix[0].value[9][9] = 0.0;
        engine.statistics.x[CALC_ENGINE_LEGACY_STAT_CAPACITY] = 0.0;
        for matrix_index in 0..=CALC_ENGINE_MATRIX_SLOTS {
            if matrix_index == CALC_ENGINE_MATRIX_SLOTS {
                engine.matrix_ans.rows = 0;
                engine.matrix_ans.columns = 1;
            } else {
                engine.matrix[matrix_index].rows = 0;
                engine.matrix[matrix_index].columns = 1;
            }
            assert!(!engine_dimensions_valid(&engine));
            assert!(serialize_engine(&engine, &mut payload, &functions).is_none());
            if matrix_index == CALC_ENGINE_MATRIX_SLOTS {
                engine.matrix_ans.columns = 0;
            } else {
                engine.matrix[matrix_index].columns = 0;
            }
        }
        for vector_index in 0..CALC_ENGINE_VECTOR_SLOTS {
            engine.vector[vector_index].dimension = 1;
            assert!(!engine_dimensions_valid(&engine));
            assert!(serialize_engine(&engine, &mut payload, &functions).is_none());
            engine.vector[vector_index].dimension = 0;
        }
        engine.ans = f64::NAN;
        assert!(!engine_binary_state_is_finite(&engine));
        assert!(serialize_engine(&engine, &mut payload, &functions).is_none());
        engine.ans = 0.0;
        engine.matrix[2].rows = 2;
        engine.matrix[2].columns = 2;
        engine.matrix[2].value[1][1] = f64::INFINITY;
        assert!(!engine_binary_state_is_finite(&engine));
        assert!(serialize_engine(&engine, &mut payload, &functions).is_none());
        engine.matrix[2].value[1][1] = 0.0;
        engine.matrix[2].rows = 0;
        engine.matrix[2].columns = 0;
        engine.complex_ans.imag = f64::NAN;
        assert!(!engine_binary_state_is_finite(&engine));
        assert!(serialize_engine(&engine, &mut payload, &functions).is_none());
        engine.complex_ans.imag = 0.0;
        engine.extra_variable[1] = f64::INFINITY;
        assert!(!engine_binary_state_is_finite(&engine));
        assert!(serialize_engine(&engine, &mut payload, &functions).is_none());
        engine.extra_variable[1] = 0.0;
        engine.vector[0].value[2] = f64::NEG_INFINITY;
        assert!(!engine_binary_state_is_finite(&engine));
        assert!(serialize_engine(&engine, &mut payload, &functions).is_none());
        engine.vector[0].value[2] = 0.0;
        engine.statistics.x[9] = f64::NAN;
        assert!(!engine_binary_state_is_finite(&engine));
        assert!(serialize_engine(&engine, &mut payload, &functions).is_none());
        engine.statistics.x[9] = 0.0;
        engine.statistics.y[17] = f64::NEG_INFINITY;
        assert!(!engine_binary_state_is_finite(&engine));
        assert!(serialize_engine(&engine, &mut payload, &functions).is_none());
    }

    #[test]
    fn loading_matrix_vector_state_clears_app_local_vctans_decimal_shadow() {
        let mut engine: CalculatorEngine = unsafe { core::mem::zeroed() };
        unsafe { d991_engine::api::calculator_engine_init(&mut engine) };
        engine.vector_ans.dimension = 2;
        engine.vector_ans.value[0] = 3.0;
        engine.vector_ans.value[1] = 4.0;
        engine.decimal_vector_ans = [d991_engine::decimal::Decimal::from_i64(3),
                                     d991_engine::decimal::Decimal::from_i64(4),
                                     d991_engine::decimal::Decimal::ZERO];
        engine.decimal_vector_ans_valid = true;

        let functions = [0u8; CALC_STORAGE_FUNCTIONS_BYTES];
        let mut payload = [0u8; CALC_STORAGE_PAYLOAD_CAPACITY];
        let length = serialize_engine(&engine, &mut payload, &functions).unwrap();
        assert!(unsafe { deserialize_engine(&mut engine, &payload[..length],
                                            CALC_STORAGE_FORMAT_VERSION,
                                            core::ptr::null_mut()) });
        assert_eq!(engine.vector_ans.dimension, 0);
        assert!(!engine.decimal_vector_ans_valid);
        assert!(engine.decimal_vector_ans.iter().all(|value| value.is_zero()));
    }
}

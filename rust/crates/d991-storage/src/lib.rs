//! calculator_storage.c 的 Rust 移植。
//!
//! 双槽 CRC 计算器数据区 + KV 日志区的纯逻辑实现;后端与 scratch 分配器
//! 经 C 函数指针结构注入。字节布局、代数回绕与 CRC32 与 C 实现逐位一致。
#![cfg_attr(not(test), no_std)]
#![allow(static_mut_refs)]

use core::ffi::{c_char, c_void};
use core::ptr;

use d991_engine::types::*;

// ---------------------------------------------------------------------------
// C ABI 类型(calculator_storage.h)
// ---------------------------------------------------------------------------

const CALC_STORAGE_PAYLOAD_CAPACITY: usize = 6400;
const CALC_STORAGE_HEADER_SIZE: usize = 16;
const CALC_STORAGE_SLOT_SIZE: usize = CALC_STORAGE_HEADER_SIZE + CALC_STORAGE_PAYLOAD_CAPACITY;
const CALC_STORAGE_REQUIRED_BYTES: usize = 2 * CALC_STORAGE_SLOT_SIZE;
const CALC_STORAGE_FORMAT_VERSION: u16 = 1;
const CALC_STORAGE_EXTENSION_BASE: usize = CALC_STORAGE_REQUIRED_BYTES;
const CALC_STORAGE_KV_PROGRAM_SLOTS: usize = 8;
const CALC_STORAGE_KV_KEY_COUNT: usize = 15;
const CALC_STORAGE_KV_VALUE_CAPACITY: usize = 64;
const CALC_STORAGE_KV_NAME_CAPACITY: usize = 25;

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
        Extensions,
        All,
    }
}

/// `calc_storage_program_info_t`
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct CalcStorageProgramInfo {
    pub program_id: u32,
    pub data_bytes: u16,
    pub key_count: u8,
    pub name: [c_char; CALC_STORAGE_KV_NAME_CAPACITY],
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
const KV_RECORD_MAGIC: u32 = 0x4b56_3931; /* "KV91" */
const KV_FORMAT_VERSION: u16 = 1;
const KV_RECORD_SIZE: usize = 1024;
const KV_SLOT_SIZE: usize = 2 * KV_RECORD_SIZE;
const KV_HEADER_SIZE: usize = 20;
const KV_ENTRY_SIZE: usize = 1 + CALC_STORAGE_KV_VALUE_CAPACITY;
const KV_PAYLOAD_SIZE: usize = CALC_STORAGE_KV_KEY_COUNT * KV_ENTRY_SIZE;
const KV_REGION_SIZE: usize = CALC_STORAGE_KV_PROGRAM_SLOTS * KV_SLOT_SIZE;
const KV_NAME_LENGTH_OFFSET: usize = KV_HEADER_SIZE + KV_PAYLOAD_SIZE;
const KV_NAME_OFFSET: usize = KV_NAME_LENGTH_OFFSET + 1;
const KV_NAME_BYTES: usize = CALC_STORAGE_KV_NAME_CAPACITY - 1;
const KV_NAME_CRC_OFFSET: usize = KV_NAME_OFFSET + KV_NAME_BYTES;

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

fn get_u16(data: &[u8]) -> u16 {
    data[0] as u16 | ((data[1] as u16) << 8)
}

fn get_u32(data: &[u8]) -> u32 {
    data[0] as u32 | ((data[1] as u32) << 8) | ((data[2] as u32) << 16) | ((data[3] as u32) << 24)
}

fn crc32(data: &[u8]) -> u32 {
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

    fn append_double(&mut self, value: f64) -> bool {
        self.append_bytes(&value.to_ne_bytes())
    }

    fn append_matrix(&mut self, matrix: &CalcMatrix) -> bool {
        if !self.append_u8(matrix.rows) || !self.append_u8(matrix.columns) {
            return false;
        }
        for row in 0..CALC_ENGINE_MAX_MATRIX_SIZE {
            for column in 0..CALC_ENGINE_MAX_MATRIX_SIZE {
                if !self.append_double(matrix.value[row][column]) {
                    return false;
                }
            }
        }
        true
    }
}

fn serialize_engine(engine: &CalculatorEngine, payload: &mut [u8]) -> Option<usize> {
    let mut w = PayloadWriter::new(payload);
    if !w.append_u8(engine.angle as u8)
        || !w.append_u8(0)
        || !w.append_u8(0)
        || !w.append_u8(0)
        || !w.append_double(engine.ans)
        || !w.append_bytes(&engine.complex_ans.real.to_ne_bytes())
        || !w.append_bytes(&engine.complex_ans.imag.to_ne_bytes())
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
        if !w.append_matrix(&engine.matrix[index]) {
            return None;
        }
    }
    if !w.append_matrix(&engine.matrix_ans) {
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
    if !w.append_u32(engine.statistics.count as u32)
        || !w.append_u8(engine.statistics.paired as u8)
        || !w.append_u8(0)
        || !w.append_u8(0)
        || !w.append_u8(0)
    {
        return None;
    }
    for index in 0..CALC_ENGINE_STAT_CAPACITY {
        if !w.append_double(engine.statistics.x[index]) {
            return None;
        }
    }
    for index in 0..CALC_ENGINE_STAT_CAPACITY {
        if !w.append_double(engine.statistics.y[index]) {
            return None;
        }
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

    fn take_f64(&mut self) -> Option<f64> {
        let mut bytes = [0u8; 8];
        if !self.take_bytes(&mut bytes) {
            return None;
        }
        Some(f64::from_ne_bytes(bytes))
    }

    fn skip(&mut self, count: usize) -> bool {
        if self.offset + count > self.buf.len() {
            return false;
        }
        self.offset += count;
        true
    }
}

fn validate_engine_payload(payload: &[u8]) -> bool {
    let mut r = PayloadReader::new(payload);
    let Some(value) = r.take_u8() else { return false };
    if value > CalcAngle::Gra as u8 {
        return false;
    }
    if !r.skip(3 + 8 + 16 + 6 * 8 + 4) {
        return false;
    }
    for _ in 0..(CALC_ENGINE_MATRIX_SLOTS + 1) {
        let Some(rows) = r.take_u8() else { return false };
        let Some(columns) = r.take_u8() else { return false };
        if rows as usize > CALC_ENGINE_MAX_MATRIX_SIZE
            || columns as usize > CALC_ENGINE_MAX_MATRIX_SIZE
            || !r.skip(CALC_ENGINE_MAX_MATRIX_SIZE * CALC_ENGINE_MAX_MATRIX_SIZE * 8)
        {
            return false;
        }
    }
    for _ in 0..CALC_ENGINE_VECTOR_SLOTS {
        let Some(value) = r.take_u8() else { return false };
        if value > 3 || !r.skip(3 * 8) {
            return false;
        }
    }
    let Some(count) = r.take_u32() else { return false };
    if count as usize > CALC_ENGINE_STAT_CAPACITY || !r.skip(4 + 2 * CALC_ENGINE_STAT_CAPACITY * 8) {
        return false;
    }
    r.offset == payload.len()
}

fn deserialize_engine(engine: &mut CalculatorEngine, payload: &[u8]) -> bool {
    if !validate_engine_payload(payload) {
        return false;
    }
    let mut r = PayloadReader::new(payload);
    let angle = r.take_u8().unwrap();
    engine.angle = match angle {
        1 => CalcAngle::Rad,
        2 => CalcAngle::Gra,
        _ => CalcAngle::Deg,
    };
    r.skip(3);
    engine.ans = r.take_f64().unwrap();
    engine.complex_ans.real = r.take_f64().unwrap();
    engine.complex_ans.imag = r.take_f64().unwrap();
    for index in 0..6 {
        engine.variable[index] = r.take_f64().unwrap();
    }
    engine.random_state = r.take_u32().unwrap();
    for index in 0..CALC_ENGINE_MATRIX_SLOTS {
        if !take_matrix(&mut r, &mut engine.matrix[index]) {
            return false;
        }
    }
    if !take_matrix(&mut r, &mut engine.matrix_ans) {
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
    for index in 0..CALC_ENGINE_STAT_CAPACITY {
        engine.statistics.x[index] = r.take_f64().unwrap();
    }
    for index in 0..CALC_ENGINE_STAT_CAPACITY {
        engine.statistics.y[index] = r.take_f64().unwrap();
    }
    engine.statistics.paired = paired != 0;
    engine.statistics.count = count as usize;
    true
}

fn take_matrix(r: &mut PayloadReader, matrix: &mut CalcMatrix) -> bool {
    let Some(rows) = r.take_u8() else { return false };
    let Some(columns) = r.take_u8() else { return false };
    if rows as usize > CALC_ENGINE_MAX_MATRIX_SIZE || columns as usize > CALC_ENGINE_MAX_MATRIX_SIZE {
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
    let record = scratch_allocate(storage, CALC_STORAGE_SLOT_SIZE);
    if record.is_null() {
        return CalcStorageStatus::ErrorMemory;
    }
    let mut status = CalcStorageStatus::Ok;
    let record_slice = core::slice::from_raw_parts_mut(record, CALC_STORAGE_SLOT_SIZE);
    record_slice.fill(0xff);
    let payload_length = match serialize_engine(engine, &mut record_slice[CALC_STORAGE_HEADER_SIZE..]) {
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
        let payload_crc = crc32(&record_slice[CALC_STORAGE_HEADER_SIZE..CALC_STORAGE_HEADER_SIZE + payload_length]);
        put_u32(&mut record_slice[12..16], payload_crc);
        if !backend_write(
            storage,
            (slot as usize * CALC_STORAGE_SLOT_SIZE) as u32,
            record_slice,
        ) {
            status = CalcStorageStatus::ErrorIo;
        } else {
            storage.next_generation = generation;
        }
    }
    scratch_release(storage, record, CALC_STORAGE_SLOT_SIZE);
    status
}

/// `calculator_storage_load`
#[no_mangle]
pub unsafe extern "C" fn calculator_storage_load(
    storage: *mut CalculatorStorage,
    engine: *mut CalculatorEngine,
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
    let record = scratch_allocate(storage, CALC_STORAGE_SLOT_SIZE);
    if record.is_null() {
        return CalcStorageStatus::ErrorMemory;
    }
    let record_slice = core::slice::from_raw_parts_mut(record, CALC_STORAGE_SLOT_SIZE);
    let mut selected_generation: u32 = 0;
    let mut found = false;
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
            || version != CALC_STORAGE_FORMAT_VERSION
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
        ) {
            continue;
        }
        selected_generation = generation;
        found = true;
    }
    scratch_release(storage, record, CALC_STORAGE_SLOT_SIZE);
    if !found {
        return CalcStorageStatus::ErrorFormat;
    }
    storage.next_generation = selected_generation;
    CalcStorageStatus::Ok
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
    info.extension_bytes = storage.backend.size - CALC_STORAGE_REQUIRED_BYTES as u32;
    let mut extension_data = false;
    // 512 B 扫描块:结果与块大小无关(只看是否出现非 0xff 字节),
    // 但把全空区扫描的后端调用次数降到 1/8。调用方栈足够容纳。
    let mut chunk = [0u8; 512];
    let mut address = CALC_STORAGE_EXTENSION_BASE as u32;
    while (address as usize) < storage.backend.size as usize {
        let remaining = storage.backend.size - address;
        let length = remaining.min(chunk.len() as u32) as usize;
        if !backend_read(storage, address, &mut chunk[..length]) {
            return CalcStorageStatus::ErrorIo;
        }
        for &byte in &chunk[..length] {
            if byte != 0xff {
                extension_data = true;
                break;
            }
        }
        if extension_data {
            break;
        }
        address += length as u32;
    }
    info.calculator_data = storage.next_generation != 0;
    info.extension_data = extension_data;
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
    let mut start = if scope == CalcStorageEraseScope::Extensions {
        CALC_STORAGE_EXTENSION_BASE as u32
    } else {
        0
    };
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
    if scope != CalcStorageEraseScope::Extensions {
        storage.next_generation = 0;
    }
    CalcStorageStatus::Ok
}

// ---------------------------------------------------------------------------
// KV 日志区
// ---------------------------------------------------------------------------

fn kv_record_format_valid(record: &[u8]) -> bool {
    if get_u32(&record[0..4]) != KV_RECORD_MAGIC
        || get_u16(&record[4..6]) != KV_FORMAT_VERSION
        || get_u16(&record[6..8]) != CALC_STORAGE_KV_KEY_COUNT as u16
        || crc32(&record[KV_HEADER_SIZE..KV_HEADER_SIZE + KV_PAYLOAD_SIZE]) != get_u32(&record[16..20])
    {
        return false;
    }
    for key in 0..CALC_STORAGE_KV_KEY_COUNT {
        if record[KV_HEADER_SIZE + key * KV_ENTRY_SIZE] > CALC_STORAGE_KV_VALUE_CAPACITY as u8 {
            return false;
        }
    }
    true
}

fn kv_record_valid(record: &[u8], program_id: u32) -> bool {
    kv_record_format_valid(record) && get_u32(&record[8..12]) == program_id
}

/// 前缀内完整的 UTF-8 序列长度(不完整序列在边界截断)。
fn utf8_prefix_length(name: *const c_char, capacity: usize) -> usize {
    let mut length = 0usize;
    if name.is_null() {
        return 0;
    }
    unsafe {
        while *name.add(length) != 0 && length < capacity {
            let lead = *name.add(length) as u8;
            let codepoint = if lead < 0x80 {
                1
            } else if lead & 0xe0 == 0xc0 {
                2
            } else if lead & 0xf0 == 0xe0 {
                3
            } else if lead & 0xf8 == 0xf0 {
                4
            } else {
                0
            };
            if codepoint == 0 || length + codepoint > capacity {
                break;
            }
            for index in 1..codepoint {
                if (*name.add(length + index) as u8) & 0xc0 != 0x80 {
                    return length;
                }
            }
            length += codepoint;
        }
    }
    length
}

fn kv_record_set_name(record: &mut [u8], name: *const c_char) {
    let length = utf8_prefix_length(name, KV_NAME_BYTES);
    record[KV_NAME_LENGTH_OFFSET] = length as u8;
    for byte in &mut record[KV_NAME_OFFSET..KV_NAME_OFFSET + KV_NAME_BYTES] {
        *byte = 0;
    }
    if length != 0 {
        unsafe {
            ptr::copy_nonoverlapping(
                name as *const u8,
                record.as_mut_ptr().add(KV_NAME_OFFSET),
                length,
            );
        }
    }
    let name_crc = crc32(&record[KV_NAME_LENGTH_OFFSET..KV_NAME_LENGTH_OFFSET + 1 + KV_NAME_BYTES]);
    put_u32(&mut record[KV_NAME_CRC_OFFSET..KV_NAME_CRC_OFFSET + 4], name_crc);
}

fn kv_record_get_name(record: &[u8], name: &mut [c_char; CALC_STORAGE_KV_NAME_CAPACITY]) {
    let length = record[KV_NAME_LENGTH_OFFSET] as usize;
    name[0] = 0;
    if length > KV_NAME_BYTES
        || crc32(&record[KV_NAME_LENGTH_OFFSET..KV_NAME_LENGTH_OFFSET + 1 + KV_NAME_BYTES])
            != get_u32(&record[KV_NAME_CRC_OFFSET..KV_NAME_CRC_OFFSET + 4])
    {
        return;
    }
    for index in 0..length {
        name[index] = record[KV_NAME_OFFSET + index] as c_char;
    }
    name[length] = 0;
}

struct KvSlotSelection {
    slot: u8,
    copy: u8,
    found: bool,
}

unsafe fn kv_load(
    storage: &CalculatorStorage,
    program_id: u32,
    copies: &mut [u8],
    selection: &mut KvSlotSelection,
) -> CalcStorageStatus {
    let mut first_free: i32 = -1;
    if storage.backend.read.is_none()
        || (storage.backend.size as usize) < CALC_STORAGE_EXTENSION_BASE + KV_REGION_SIZE
    {
        return CalcStorageStatus::ErrorArgument;
    }
    selection.found = false;
    for slot in 0..CALC_STORAGE_KV_PROGRAM_SLOTS as u8 {
        let mut valid = [false; 2];
        let mut occupied = false;
        for copy in 0..2u8 {
            let address = CALC_STORAGE_EXTENSION_BASE
                + slot as usize * KV_SLOT_SIZE
                + copy as usize * KV_RECORD_SIZE;
            let record =
                &mut copies[copy as usize * KV_RECORD_SIZE..(copy as usize + 1) * KV_RECORD_SIZE];
            if !backend_read(storage, address as u32, record) {
                return CalcStorageStatus::ErrorIo;
            }
            valid[copy as usize] = kv_record_format_valid(record);
            if valid[copy as usize] {
                occupied = true;
            }
        }
        let record0 = &copies[0..KV_RECORD_SIZE];
        let record1 = &copies[KV_RECORD_SIZE..2 * KV_RECORD_SIZE];
        if kv_record_valid(record0, program_id) || kv_record_valid(record1, program_id) {
            let selected = if kv_record_valid(record0, program_id)
                && kv_record_valid(record1, program_id)
            {
                if generation_newer(get_u32(&record1[12..16]), get_u32(&record0[12..16])) {
                    1
                } else {
                    0
                }
            } else if kv_record_valid(record1, program_id) {
                1
            } else {
                0
            };
            selection.slot = slot;
            selection.copy = selected;
            selection.found = true;
            return CalcStorageStatus::Ok;
        }
        if !occupied && first_free < 0 {
            first_free = slot as i32;
        }
    }
    if first_free < 0 {
        return CalcStorageStatus::ErrorCapacity;
    }
    copies[0..KV_RECORD_SIZE].fill(0);
    selection.slot = first_free as u8;
    selection.copy = 0;
    CalcStorageStatus::Ok
}

fn scratch_kv_size() -> usize {
    2 * KV_RECORD_SIZE
}

/// `calculator_storage_kv_get`
#[no_mangle]
pub unsafe extern "C" fn calculator_storage_kv_get(
    storage: *mut CalculatorStorage,
    program_id: u32,
    key: u8,
    data: *mut u8,
    capacity: usize,
    length: *mut usize,
) -> CalcStorageStatus {
    if program_id == 0 || data.is_null() || length.is_null() || key as usize >= CALC_STORAGE_KV_KEY_COUNT
    {
        return CalcStorageStatus::ErrorArgument;
    }
    if storage.is_null() {
        return CalcStorageStatus::ErrorArgument;
    }
    let storage = &mut *storage;
    let copies = scratch_allocate(storage, scratch_kv_size());
    if copies.is_null() {
        return CalcStorageStatus::ErrorMemory;
    }
    let mut status;
    let mut selection = KvSlotSelection { slot: 0, copy: 0, found: false };
    let copies_slice = core::slice::from_raw_parts_mut(copies, scratch_kv_size());
    status = kv_load(storage, program_id, copies_slice, &mut selection);
    if status == CalcStorageStatus::Ok {
        if !selection.found {
            status = CalcStorageStatus::ErrorNotFound;
        } else {
            let record = &copies_slice[selection.copy as usize * KV_RECORD_SIZE
                ..(selection.copy as usize + 1) * KV_RECORD_SIZE];
            let value_length = record[KV_HEADER_SIZE + key as usize * KV_ENTRY_SIZE] as usize;
            if value_length == 0 {
                status = CalcStorageStatus::ErrorNotFound;
            } else if value_length > capacity {
                status = CalcStorageStatus::ErrorCapacity;
            } else {
                ptr::copy_nonoverlapping(
                    record.as_ptr().add(KV_HEADER_SIZE + key as usize * KV_ENTRY_SIZE + 1),
                    data,
                    value_length,
                );
                *length = value_length;
            }
        }
    }
    scratch_release(storage, copies, scratch_kv_size());
    status
}

/// `calculator_storage_kv_set`
#[no_mangle]
pub unsafe extern "C" fn calculator_storage_kv_set(
    storage: *mut CalculatorStorage,
    program_id: u32,
    key: u8,
    data: *const u8,
    length: usize,
) -> CalcStorageStatus {
    calculator_storage_kv_set_named(storage, program_id, ptr::null(), key, data, length)
}

/// `calculator_storage_kv_set_named`
#[no_mangle]
pub unsafe extern "C" fn calculator_storage_kv_set_named(
    storage: *mut CalculatorStorage,
    program_id: u32,
    program_name: *const c_char,
    key: u8,
    data: *const u8,
    length: usize,
) -> CalcStorageStatus {
    if program_id == 0
        || (data.is_null() && length != 0)
        || key as usize >= CALC_STORAGE_KV_KEY_COUNT
        || length > CALC_STORAGE_KV_VALUE_CAPACITY
        || storage.is_null()
        || (*storage).backend.write.is_none()
    {
        return CalcStorageStatus::ErrorArgument;
    }
    let storage = &mut *storage;
    let copies = scratch_allocate(storage, scratch_kv_size());
    if copies.is_null() {
        return CalcStorageStatus::ErrorMemory;
    }
    let copies_slice = core::slice::from_raw_parts_mut(copies, scratch_kv_size());
    let mut selection = KvSlotSelection { slot: 0, copy: 0, found: false };
    let mut status = kv_load(storage, program_id, copies_slice, &mut selection);
    if status == CalcStorageStatus::Ok {
        let found = selection.found;
        let selected_copy = selection.copy;
        let slot = selection.slot;
        let record = &mut copies_slice[selected_copy as usize * KV_RECORD_SIZE
            ..(selected_copy as usize + 1) * KV_RECORD_SIZE];
        let mut generation = if found {
            get_u32(&record[12..16]).wrapping_add(1)
        } else {
            1
        };
        if generation == 0 {
            generation = 1;
        }
        if !found {
            record.fill(0);
        }
        put_u32(&mut record[0..4], KV_RECORD_MAGIC);
        put_u16(&mut record[4..6], KV_FORMAT_VERSION);
        put_u16(&mut record[6..8], CALC_STORAGE_KV_KEY_COUNT as u16);
        put_u32(&mut record[8..12], program_id);
        put_u32(&mut record[12..16], generation);
        let name_nonempty = !program_name.is_null() && *program_name != 0;
        if !found || name_nonempty {
            kv_record_set_name(record, program_name);
        }
        let entry = KV_HEADER_SIZE + key as usize * KV_ENTRY_SIZE;
        record[entry] = length as u8;
        for byte in &mut record[entry + 1..entry + 1 + CALC_STORAGE_KV_VALUE_CAPACITY] {
            *byte = 0;
        }
        if length != 0 {
            ptr::copy_nonoverlapping(data, record.as_mut_ptr().add(entry + 1), length);
        }
        let payload_crc = crc32(&record[KV_HEADER_SIZE..KV_HEADER_SIZE + KV_PAYLOAD_SIZE]);
        put_u32(&mut record[16..20], payload_crc);
        let target_copy = if found { selected_copy ^ 1 } else { 0 };
        let address = CALC_STORAGE_EXTENSION_BASE
            + slot as usize * KV_SLOT_SIZE
            + target_copy as usize * KV_RECORD_SIZE;
        status = if backend_write(storage, address as u32, record) {
            CalcStorageStatus::Ok
        } else {
            CalcStorageStatus::ErrorIo
        };
    }
    scratch_release(storage, copies, scratch_kv_size());
    status
}

/// `calculator_storage_kv_list`
#[no_mangle]
pub unsafe extern "C" fn calculator_storage_kv_list(
    storage: *const CalculatorStorage,
    programs: *mut CalcStorageProgramInfo,
    capacity: usize,
    count: *mut usize,
) -> CalcStorageStatus {
    if storage.is_null()
        || count.is_null()
        || (programs.is_null() && capacity != 0)
        || (*storage).backend.read.is_none()
        || ((*storage).backend.size as usize) < CALC_STORAGE_EXTENSION_BASE + KV_REGION_SIZE
    {
        return CalcStorageStatus::ErrorArgument;
    }
    let storage = &*storage;
    let copies = scratch_allocate(storage, scratch_kv_size());
    if copies.is_null() {
        return CalcStorageStatus::ErrorMemory;
    }
    let copies_slice = core::slice::from_raw_parts_mut(copies, scratch_kv_size());
    let mut found = 0usize;
    let mut status = CalcStorageStatus::Ok;
    'slots: for slot in 0..CALC_STORAGE_KV_PROGRAM_SLOTS {
        let mut valid = [false; 2];
        for copy in 0..2u8 {
            let address = CALC_STORAGE_EXTENSION_BASE
                + slot * KV_SLOT_SIZE
                + copy as usize * KV_RECORD_SIZE;
            let record =
                &mut copies_slice[copy as usize * KV_RECORD_SIZE..(copy as usize + 1) * KV_RECORD_SIZE];
            if !backend_read(storage, address as u32, record) {
                status = CalcStorageStatus::ErrorIo;
                break 'slots;
            }
            valid[copy as usize] = kv_record_format_valid(record);
        }
        if !valid[0] && !valid[1] {
            continue;
        }
        let selected = if valid[0] && valid[1] {
            let record0 = &copies_slice[0..KV_RECORD_SIZE];
            let record1 = &copies_slice[KV_RECORD_SIZE..2 * KV_RECORD_SIZE];
            if generation_newer(get_u32(&record1[12..16]), get_u32(&record0[12..16])) {
                1
            } else {
                0
            }
        } else if valid[1] {
            1
        } else {
            0
        };
        if found < capacity {
            let record = &copies_slice[selected as usize * KV_RECORD_SIZE
                ..(selected as usize + 1) * KV_RECORD_SIZE];
            let info = &mut *programs.add(found);
            ptr::write_bytes(
                info as *mut CalcStorageProgramInfo as *mut u8,
                0,
                core::mem::size_of::<CalcStorageProgramInfo>(),
            );
            info.program_id = get_u32(&record[8..12]);
            for key in 0..CALC_STORAGE_KV_KEY_COUNT {
                let length = record[KV_HEADER_SIZE + key * KV_ENTRY_SIZE];
                if length != 0 {
                    info.key_count += 1;
                    info.data_bytes = info.data_bytes.wrapping_add(length as u16);
                }
            }
            kv_record_get_name(record, &mut info.name);
        }
        found += 1;
    }
    *count = found;
    if status == CalcStorageStatus::Ok && found > capacity {
        status = CalcStorageStatus::ErrorCapacity;
    }
    scratch_release(storage, copies, scratch_kv_size());
    status
}

/// `calculator_storage_kv_erase_program`
#[no_mangle]
pub unsafe extern "C" fn calculator_storage_kv_erase_program(
    storage: *mut CalculatorStorage,
    program_id: u32,
) -> CalcStorageStatus {
    if program_id == 0
        || storage.is_null()
        || (*storage).backend.read.is_none()
        || (*storage).backend.write.is_none()
        || ((*storage).backend.size as usize) < CALC_STORAGE_EXTENSION_BASE + KV_REGION_SIZE
    {
        return CalcStorageStatus::ErrorArgument;
    }
    let storage = &mut *storage;
    let copies = scratch_allocate(storage, scratch_kv_size());
    if copies.is_null() {
        return CalcStorageStatus::ErrorMemory;
    }
    let copies_slice = core::slice::from_raw_parts_mut(copies, scratch_kv_size());
    let erased = [0xffu8; 64];
    let mut status = CalcStorageStatus::ErrorNotFound;
    'slots: for slot in 0..CALC_STORAGE_KV_PROGRAM_SLOTS {
        let mut matched = false;
        for copy in 0..2u8 {
            let address = CALC_STORAGE_EXTENSION_BASE
                + slot * KV_SLOT_SIZE
                + copy as usize * KV_RECORD_SIZE;
            let record =
                &mut copies_slice[copy as usize * KV_RECORD_SIZE..(copy as usize + 1) * KV_RECORD_SIZE];
            if !backend_read(storage, address as u32, record) {
                status = CalcStorageStatus::ErrorIo;
                break 'slots;
            }
            if kv_record_valid(record, program_id) {
                matched = true;
            }
        }
        if matched {
            let mut address = CALC_STORAGE_EXTENSION_BASE + slot * KV_SLOT_SIZE;
            let end = address + 2 * KV_RECORD_SIZE;
            status = CalcStorageStatus::Ok;
            while address < end {
                if !backend_write(storage, address as u32, &erased) {
                    status = CalcStorageStatus::ErrorIo;
                    break;
                }
                address += erased.len();
            }
            break 'slots;
        }
    }
    scratch_release(storage, copies, scratch_kv_size());
    status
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

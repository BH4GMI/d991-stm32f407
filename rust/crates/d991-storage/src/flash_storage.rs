//! d991_flash_storage.c 的 Rust 移植:内部 Flash 双扇区快照日志后端。
//!
//! 两个保留扇区各容纳 2 个 8 KiB 快照;计算器主记录位于快照内偏移 1024,
//! 统计尾记录位于快照起始。按 generation 奇偶分槽、取最新有效快照,撕裂写
//! （先写 body 后写 commit magic） never 成为有效记录。CRC32 复用 crate 的
//! 查表实现（与 C 逐位一致）。C 契约仍是 driver/d991_flash_storage.h。
//!
//! 优化:CRC 校验由逐位 8 次迭代/字节改为查表 1 次/字节（见 crate::crc32_update）,
//! 快照扫描/校验热路径提速,结果逐位不变。
#![allow(dead_code)]

use core::ffi::c_void;
use core::ptr;

use crate::{
    crc32_update, generation_newer, get_u16, get_u32, supported_record_version,
    CalcStorageBackend, CALC_STORAGE_DISPLAY_FORMAT_VERSION, CALC_STORAGE_EXTENSION_BASE,
    CALC_STORAGE_HEADER_SIZE, CALC_STORAGE_LEGACY_FORMAT_VERSION,
    CALC_STORAGE_NEW_STAT_EXTRA_FLAG, CALC_STORAGE_PAYLOAD_CAPACITY,
    CALC_STORAGE_REQUIRED_BYTES,
    CALC_STORAGE_SLOT_SIZE, CALC_STORAGE_STAT_EXTRA_BASE, CALC_STORAGE_STAT_EXTRA_MAGIC,
    CALC_STORAGE_STAT_EXTRA_RECORD_SIZE, CALC_STORAGE_V2_STAT_EXTRA_FLAG,
    RECORD_MAGIC,
};

pub const D991_FLASH_STORAGE_SECTOR_SIZE: u32 = 16 * 1024;
pub const D991_FLASH_STORAGE_SECTOR_COUNT: u8 = 2;
pub const D991_FLASH_STORAGE_SNAPSHOT_SIZE: u32 = 8192;
pub const D991_FLASH_STORAGE_SNAPSHOTS_PER_SECTOR: u8 = 2;
pub const D991_FLASH_STORAGE_SLOT0_BASE: u32 = 0x0800_4000;
pub const D991_FLASH_STORAGE_MAIN_OFFSET: u32 = 1024;

pub type D991FlashStorageReadFn =
    Option<unsafe extern "C" fn(context: *mut c_void, address: u32, data: *mut u8, length: usize) -> bool>;
pub type D991FlashStorageEraseFn =
    Option<unsafe extern "C" fn(context: *mut c_void, slot: u8) -> bool>;
pub type D991FlashStorageProgramFn =
    Option<unsafe extern "C" fn(context: *mut c_void, address: u32, data: *const u8, length: usize) -> bool>;

/// `d991_flash_storage_ops_t`
#[repr(C)]
#[derive(Clone, Copy)]
pub struct D991FlashStorageOps {
    pub context: *mut c_void,
    pub read: D991FlashStorageReadFn,
    pub erase_slot: D991FlashStorageEraseFn,
    pub program: D991FlashStorageProgramFn,
}

/// `d991_flash_storage_t`
#[repr(C)]
#[derive(Clone, Copy)]
pub struct D991FlashStorage {
    pub flash: D991FlashStorageOps,
    pub extension_backend: CalcStorageBackend,
    pub extension_available: bool,
    pub pending_sector: i8,
    pub pending_snapshot: i8,
    pub pending_generation: u32,
}

#[derive(Clone, Copy)]
struct FlashSnapshotInfo {
    has_statistics_extra: bool,
    generation: u32,
    physical_base: u32,
}

// --- flash 总线回调封装 ----------------------------------------------------

fn flash_read(s: &D991FlashStorage, address: u32, buf: &mut [u8]) -> Result<(), ()> {
    let read = s.flash.read.ok_or(())?;
    unsafe { read(s.flash.context, address, buf.as_mut_ptr(), buf.len()) }
        .then_some(()).ok_or(())
}

fn flash_erase(s: &D991FlashStorage, slot: u8) -> bool {
    match s.flash.erase_slot {
        Some(f) => unsafe { f(s.flash.context, slot) },
        None => false,
    }
}

fn flash_program(s: &D991FlashStorage, address: u32, data: &[u8]) -> bool {
    match s.flash.program {
        Some(f) => unsafe { f(s.flash.context, address, data.as_ptr(), data.len()) },
        None => false,
    }
}

fn flash_snapshot_base(sector: u8, snapshot: u8) -> u32 {
    D991_FLASH_STORAGE_SLOT0_BASE
        + sector as u32 * D991_FLASH_STORAGE_SECTOR_SIZE
        + snapshot as u32 * D991_FLASH_STORAGE_SNAPSHOT_SIZE
}

fn flash_crc_matches(s: &D991FlashStorage, mut address: u32, mut length: usize, expected: u32) -> Result<bool, ()> {
    let mut chunk = [0u8; 128];
    let mut crc = 0xffff_ffffu32;
    while length != 0 {
        let count = length.min(chunk.len());
        flash_read(s, address, &mut chunk[..count])?;
        crc = crc32_update(crc, &chunk[..count]);
        address += count as u32;
        length -= count;
    }
    Ok(!crc == expected)
}

fn statistics_extra_valid(s: &D991FlashStorage, base: u32, generation: u32) -> Result<bool, ()> {
    let mut header = [0u8; CALC_STORAGE_HEADER_SIZE];
    flash_read(s, base, &mut header)?;
    if get_u32(&header[0..4]) != CALC_STORAGE_STAT_EXTRA_MAGIC
        || get_u32(&header[4..8]) != generation
        || get_u32(&header[8..12]) <= 128
        || get_u32(&header[8..12]) > 160
    {
        return Ok(false);
    }
    flash_crc_matches(
        s,
        base + CALC_STORAGE_HEADER_SIZE as u32,
        CALC_STORAGE_STAT_EXTRA_RECORD_SIZE - CALC_STORAGE_HEADER_SIZE,
        get_u32(&header[12..16]),
    )
}

fn inspect_snapshot(s: &D991FlashStorage, sector: u8, snapshot: u8) -> Result<Option<FlashSnapshotInfo>, ()> {
    let base = flash_snapshot_base(sector, snapshot);
    let record_base = base + D991_FLASH_STORAGE_MAIN_OFFSET;
    let mut header = [0u8; CALC_STORAGE_HEADER_SIZE];
    flash_read(s, record_base, &mut header)?;
    if get_u32(&header[0..4]) != RECORD_MAGIC {
        return Ok(None);
    }
    let version = get_u16(&header[4..6]);
    let payload_length = get_u16(&header[6..8]) as usize;
    let generation = get_u32(&header[8..12]);
    let mut payload_prefix = [0u8; 4];
    if !supported_record_version(version)
        || !(payload_prefix.len()..=CALC_STORAGE_PAYLOAD_CAPACITY).contains(&payload_length)
        || generation == 0
        || !flash_crc_matches(
            s,
            record_base + CALC_STORAGE_HEADER_SIZE as u32,
            payload_length,
            get_u32(&header[12..16]),
        )?
    {
        return Ok(None);
    }
    flash_read(s, record_base + CALC_STORAGE_HEADER_SIZE as u32, &mut payload_prefix)?;
    let has_statistics_extra = if version == CALC_STORAGE_LEGACY_FORMAT_VERSION {
        payload_prefix[1] != 0
    } else if version == CALC_STORAGE_DISPLAY_FORMAT_VERSION {
        payload_prefix[2] & CALC_STORAGE_V2_STAT_EXTRA_FLAG != 0
    } else {
        payload_prefix[2] & CALC_STORAGE_NEW_STAT_EXTRA_FLAG != 0
    };
    if has_statistics_extra && !statistics_extra_valid(s, base, generation)? {
        return Ok(None);
    }
    Ok(Some(FlashSnapshotInfo { has_statistics_extra, generation, physical_base: base }))
}

fn newest_snapshot_for_parity(s: &D991FlashStorage, parity: u8) -> Option<FlashSnapshotInfo> {
    let mut selected: Option<FlashSnapshotInfo> = None;
    for sector in 0..D991_FLASH_STORAGE_SECTOR_COUNT {
        for slot in 0..D991_FLASH_STORAGE_SNAPSHOTS_PER_SECTOR {
            let Ok(Some(info)) = inspect_snapshot(s, sector, slot) else {
                continue;
            };
            if (info.generation & 1) as u8 != parity {
                continue;
            }
            if selected.map_or(true, |cur| generation_newer(info.generation, cur.generation)) {
                selected = Some(info);
            }
        }
    }
    selected
}

fn bytes_erased(data: &[u8]) -> bool {
    data.iter().all(|&b| b == 0xff)
}

fn locate_main_record(address: u32, length: usize) -> Option<u8> {
    if length != CALC_STORAGE_SLOT_SIZE {
        return None;
    }
    if address == 0 {
        Some(0)
    } else if address == CALC_STORAGE_SLOT_SIZE as u32 {
        Some(1)
    } else {
        None
    }
}

fn locate_statistics_record(address: u32, length: usize) -> Option<u8> {
    if address < CALC_STORAGE_STAT_EXTRA_BASE as u32
        || length != CALC_STORAGE_STAT_EXTRA_RECORD_SIZE
    {
        return None;
    }
    let offset = address - CALC_STORAGE_STAT_EXTRA_BASE as u32;
    if offset % CALC_STORAGE_STAT_EXTRA_RECORD_SIZE as u32 != 0 {
        return None;
    }
    let selected = offset / CALC_STORAGE_STAT_EXTRA_RECORD_SIZE as u32;
    if selected >= 2 {
        return None;
    }
    Some(selected as u8)
}

fn extension_range(address: u32, length: usize) -> bool {
    address >= CALC_STORAGE_EXTENSION_BASE as u32
        && address <= CALC_STORAGE_STAT_EXTRA_BASE as u32
        && length <= (CALC_STORAGE_STAT_EXTRA_BASE as u32 - address) as usize
}

fn snapshot_is_blank(s: &D991FlashStorage, base: u32) -> Result<bool, ()> {
    let mut bytes = [0u8; 128];
    let mut offset = 0u32;
    while offset < D991_FLASH_STORAGE_SNAPSHOT_SIZE {
        flash_read(s, base + offset, &mut bytes)?;
        if !bytes_erased(&bytes) {
            return Ok(false);
        }
        offset += bytes.len() as u32;
    }
    Ok(true)
}

fn clear_pending(s: &mut D991FlashStorage) {
    s.pending_generation = 0;
    s.pending_sector = -1;
    s.pending_snapshot = -1;
}

fn erase_calculator_records(s: &mut D991FlashStorage) -> bool {
    if !flash_erase(s, 0) {
        return false;
    }
    if !flash_erase(s, 1) {
        return false;
    }
    clear_pending(s);
    true
}

/// 选择下一个写入快照。返回 (sector, snapshot, base)。
fn begin_snapshot_write(s: &mut D991FlashStorage, generation: u32) -> Option<(u8, u8, u32)> {
    if generation == 0 {
        return None;
    }
    if s.pending_generation == generation && s.pending_sector >= 0 && s.pending_snapshot >= 0 {
        let sector = s.pending_sector as u8;
        let snapshot = s.pending_snapshot as u8;
        return Some((sector, snapshot, flash_snapshot_base(sector, snapshot)));
    }

    // A read failure can hide the newest snapshot. Abort before choosing an
    // erase target, even when other snapshots are readable.
    let mut latest: Option<(u8, u32)> = None;
    for sector in 0..D991_FLASH_STORAGE_SECTOR_COUNT {
        for snapshot in 0..D991_FLASH_STORAGE_SNAPSHOTS_PER_SECTOR {
            let Some(info) = inspect_snapshot(s, sector, snapshot).ok()? else {
                continue;
            };
            if latest.map_or(true, |(_, g)| generation_newer(info.generation, g)) {
                latest = Some((sector, info.generation));
            }
        }
    }

    let chosen: (u8, u8, u32);
    if let Some((latest_sector, latest_generation)) = latest {
        if !generation_newer(generation, latest_generation) {
            return None;
        }
        // 先续写当前扇区的快照对,再追加到另一扇区。
        let mut found: Option<(u8, u8, u32)> = None;
        for pass in 0..2u8 {
            let candidate_sector = if pass == 0 { latest_sector } else { 1 - latest_sector };
            for candidate_snapshot in 0..D991_FLASH_STORAGE_SNAPSHOTS_PER_SECTOR {
                let candidate_base = flash_snapshot_base(candidate_sector, candidate_snapshot);
                if snapshot_is_blank(s, candidate_base).ok()? {
                    found = Some((candidate_sector, candidate_snapshot, candidate_base));
                    break;
                }
            }
            if found.is_some() {
                break;
            }
        }
        match found {
            Some(target) => chosen = target,
            None => {
                let sector = 1 - latest_sector;
                if !flash_erase(s, sector) {
                    return None;
                }
                chosen = (sector, 0, flash_snapshot_base(sector, 0));
            }
        }
    } else {
        let mut found: Option<(u8, u8, u32)> = None;
        'outer: for sector in 0..D991_FLASH_STORAGE_SECTOR_COUNT {
            for snapshot in 0..D991_FLASH_STORAGE_SNAPSHOTS_PER_SECTOR {
                let candidate_base = flash_snapshot_base(sector, snapshot);
                if snapshot_is_blank(s, candidate_base).ok()? {
                    found = Some((sector, snapshot, candidate_base));
                    break 'outer;
                }
            }
        }
        match found {
            Some(target) => chosen = target,
            None => {
                if !flash_erase(s, 0) {
                    return None;
                }
                chosen = (0, 0, flash_snapshot_base(0, 0));
            }
        }
    }

    let (sector, snapshot, _base) = chosen;
    s.pending_generation = generation;
    s.pending_sector = sector as i8;
    s.pending_snapshot = snapshot as i8;
    Some(chosen)
}

fn write_flash_record(
    s: &mut D991FlashStorage,
    slot: u8,
    offset: u32,
    data: &[u8],
    main_record: bool,
) -> bool {
    let generation = if main_record { get_u32(&data[8..12]) } else { get_u32(&data[4..8]) };
    if (generation & 1) as u8 != slot {
        return false;
    }
    let base = match begin_snapshot_write(s, generation) {
        Some((_, _, base)) => base,
        None => {
            clear_pending(s);
            return false;
        }
    };
    let physical = base + offset;
    // 先写 body,最后写承载 commit 的 magic;撕裂的 body 永远不构成记录。
    let ok = flash_program(s, physical + 4, &data[4..]) && flash_program(s, physical, &data[..4]);
    if main_record || !ok {
        clear_pending(s);
    }
    ok
}

fn read_impl(s: &D991FlashStorage, address: u32, data: &mut [u8]) -> bool {
    let length = data.len();
    if let Some(slot) = locate_main_record(address, length) {
        return match newest_snapshot_for_parity(s, slot) {
            None => {
                data.fill(0xff);
                true
            }
            Some(selected) => flash_read(
                s,
                selected.physical_base + D991_FLASH_STORAGE_MAIN_OFFSET,
                data,
            ).is_ok(),
        };
    }
    if let Some(slot) = locate_statistics_record(address, length) {
        return match newest_snapshot_for_parity(s, slot) {
            Some(selected) if selected.has_statistics_extra => {
                flash_read(s, selected.physical_base, data).is_ok()
            }
            _ => {
                data.fill(0xff);
                true
            }
        };
    }
    if extension_range(address, length) {
        if !s.extension_available {
            data.fill(0xff);
            return true;
        }
        return match s.extension_backend.read {
            Some(f) => unsafe { f(s.extension_backend.context, address, data.as_mut_ptr(), length) },
            None => {
                data.fill(0xff);
                true
            }
        };
    }
    if address >= CALC_STORAGE_STAT_EXTRA_BASE as u32
        && address <= 32768
        && length <= (32768 - address) as usize
    {
        data.fill(0xff);
        return true;
    }
    false
}

fn write_impl(s: &mut D991FlashStorage, address: u32, data: &[u8]) -> bool {
    let length = data.len();
    if length == 0 {
        return false;
    }
    if extension_range(address, length) {
        if !s.extension_available {
            return bytes_erased(data);
        }
        return match s.extension_backend.write {
            Some(f) => unsafe { f(s.extension_backend.context, address, data.as_ptr(), length) },
            None => bytes_erased(data),
        };
    }
    if address == 0 && length == 64 && bytes_erased(data) {
        return erase_calculator_records(s);
    }
    if let Some(slot) = locate_statistics_record(address, length) {
        return write_flash_record(s, slot, 0, data, false);
    }
    if let Some(slot) = locate_main_record(address, length) {
        return write_flash_record(s, slot, D991_FLASH_STORAGE_MAIN_OFFSET, data, true);
    }
    if address >= CALC_STORAGE_STAT_EXTRA_BASE as u32
        && address <= 32768
        && length <= (32768 - address) as usize
        && bytes_erased(data)
    {
        return true;
    }
    // 其余是首次擦除之后的计算器擦除分块。
    if address < CALC_STORAGE_REQUIRED_BYTES as u32 && bytes_erased(data) {
        return true;
    }
    false
}

unsafe extern "C" fn storage_read(
    context: *mut c_void,
    address: u32,
    data: *mut u8,
    length: usize,
) -> bool {
    if context.is_null() || data.is_null() {
        return false;
    }
    let s = &*(context as *const D991FlashStorage);
    let slice = core::slice::from_raw_parts_mut(data, length);
    read_impl(s, address, slice)
}

unsafe extern "C" fn storage_write(
    context: *mut c_void,
    address: u32,
    data: *const u8,
    length: usize,
) -> bool {
    if context.is_null() || data.is_null() {
        return false;
    }
    let s = &mut *(context as *mut D991FlashStorage);
    let slice = core::slice::from_raw_parts(data, length);
    write_impl(s, address, slice)
}

/// `d991_flash_storage_init`
#[no_mangle]
pub unsafe extern "C" fn d991_flash_storage_init(
    storage: *mut D991FlashStorage,
    flash: *const D991FlashStorageOps,
    extensions: *const CalcStorageBackend,
    backend: *mut CalcStorageBackend,
) -> bool {
    if storage.is_null() || flash.is_null() || backend.is_null() {
        return false;
    }
    let flash_ops = &*flash;
    if flash_ops.read.is_none() || flash_ops.erase_slot.is_none() || flash_ops.program.is_none() {
        return false;
    }
    ptr::write_bytes(storage, 0, 1);
    let s = &mut *storage;
    s.flash = *flash_ops;
    s.pending_sector = -1;
    s.pending_snapshot = -1;
    if !extensions.is_null() {
        let ext = &*extensions;
        if ext.size as usize >= CALC_STORAGE_STAT_EXTRA_BASE
            && ext.read.is_some()
            && ext.write.is_some()
        {
            s.extension_backend = *ext;
            s.extension_available = true;
        }
    }
    let backend = &mut *backend;
    backend.context = storage as *mut c_void;
    backend.size = 32768;
    backend.read = Some(storage_read);
    backend.write = Some(storage_write);
    true
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn crc32_table_matches_bitwise_reference() {
        // 覆盖空、单字节、全 0/全 ff、递增、伪随机与真实记录长度。
        let mut cases: std::vec::Vec<std::vec::Vec<u8>> = std::vec![
            std::vec![],
            std::vec![0x00],
            std::vec![0xff],
            std::vec![0x00; 848],
            std::vec![0xff; 6416],
            (0..=255u8).collect(),
        ];
        let mut state = 0x1234_5678u32;
        for len in [1usize, 2, 3, 15, 16, 17, 127, 128, 129, 848, 6400, 6416] {
            let mut v = std::vec::Vec::with_capacity(len);
            for _ in 0..len {
                state = state.wrapping_mul(1_664_525).wrapping_add(1_013_904_223);
                v.push((state >> 16) as u8);
            }
            cases.push(v);
        }
        for case in &cases {
            assert_eq!(
                crate::crc32(case),
                crate::crc32_bitwise_reference(case),
                "len={}",
                case.len()
            );
        }
        // 流式分块累加与一次性计算一致。
        let data = &cases[cases.len() - 1];
        let mut crc = 0xffff_ffffu32;
        for chunk in data.chunks(128) {
            crc = crc32_update(crc, chunk);
        }
        assert_eq!(!crc, crate::crc32(data));
    }

    #[test]
    fn record_locators_match_c_rules() {
        assert_eq!(locate_main_record(0, CALC_STORAGE_SLOT_SIZE), Some(0));
        assert_eq!(locate_main_record(CALC_STORAGE_SLOT_SIZE as u32, CALC_STORAGE_SLOT_SIZE), Some(1));
        assert_eq!(locate_main_record(0, CALC_STORAGE_SLOT_SIZE - 1), None);
        assert_eq!(locate_main_record(123, CALC_STORAGE_SLOT_SIZE), None);
        let base = CALC_STORAGE_STAT_EXTRA_BASE as u32;
        assert_eq!(locate_statistics_record(base, CALC_STORAGE_STAT_EXTRA_RECORD_SIZE), Some(0));
        assert_eq!(
            locate_statistics_record(base + CALC_STORAGE_STAT_EXTRA_RECORD_SIZE as u32, CALC_STORAGE_STAT_EXTRA_RECORD_SIZE),
            Some(1)
        );
        assert_eq!(
            locate_statistics_record(base + 2 * CALC_STORAGE_STAT_EXTRA_RECORD_SIZE as u32, CALC_STORAGE_STAT_EXTRA_RECORD_SIZE),
            None
        );
        assert_eq!(locate_statistics_record(base + 1, CALC_STORAGE_STAT_EXTRA_RECORD_SIZE), None);
        assert!(extension_range(CALC_STORAGE_EXTENSION_BASE as u32, 16));
        assert!(!extension_range(CALC_STORAGE_STAT_EXTRA_BASE as u32 + 1, 16));
    }

    /// 主机基准（显式运行）:
    /// cargo test -p d991-storage --release crc32_table_vs_bitwise_benchmark -- --ignored --nocapture
    #[test]
    #[ignore]
    fn crc32_table_vs_bitwise_benchmark() {
        use std::hint::black_box;
        let data: std::vec::Vec<u8> = (0..6416u32).map(|i| (i * 31 + 7) as u8).collect();
        let n = 20000u32;
        let start = std::time::Instant::now();
        let mut acc = 0u32;
        for _ in 0..n {
            acc ^= crate::crc32(black_box(&data));
        }
        let table = start.elapsed();
        let start = std::time::Instant::now();
        let mut acc2 = 0u32;
        for _ in 0..n {
            acc2 ^= crate::crc32_bitwise_reference(black_box(&data));
        }
        let bitwise = start.elapsed();
        black_box(acc);
        black_box(acc2);
        println!(
            "crc32 6416B x{n}: table={:?} bitwise={:?} speedup={:.2}x",
            table,
            bitwise,
            bitwise.as_secs_f64() / table.as_secs_f64()
        );
    }
}

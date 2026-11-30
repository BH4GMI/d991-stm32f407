//! d991_memory_pool.c 直译:内部池 + PSRAM 两级页分配器。
//!
//! 句柄表、页位图、BACKABLE 外部回退、池锁钩子与 PSRAM IO 全部按 C 语义
//! 逐行对应:`d991_psram_*` 仍由 C 实现(driver/d991_psram.c,固件与主机
//! 测试均保留编译),Rust 侧经 `extern "C"` 声明链接;`d991_psram_t` 在此
//! 只作不透明指针传递。无 IRQ/RTOS 直接调用,锁同样经注入的函数指针。
//!
//! 与 C 的差异仅限语言层:位图/对象表经裸指针访问,memcpy/memset 用
//! `ptr::copy_nonoverlapping`/`ptr::write_bytes`,无符号回退处显式
//! `wrapping_*` 以对齐 C 环绕语义。
#![allow(dead_code)]

use core::ffi::c_void;
use core::mem;
use core::ptr;

// ---------------------------------------------------------------------------
// 头文件常量
// ---------------------------------------------------------------------------

pub const D991_MEMORY_INTERNAL_PAGE_SIZE: u32 = 256;
/// 匹配 STM32 构建的 32 KiB 内部池(32 KiB / 256 B = 128 页),
/// 与 D991_INTERNAL_POOL_SIZE 一同调整。
pub const D991_MEMORY_MAX_INTERNAL_PAGES: usize = 128;
pub const D991_MEMORY_MAX_EXTERNAL_PAGES: usize = 8192;
/// 96 x 16B 对象表;实测并发对象 <10,让出空间给并发防护的新增状态。
pub const D991_MEMORY_MAX_OBJECTS: usize = 96;
pub const D991_MEMORY_HANDLE_INVALID: u32 = 0;
pub const D991_MEMORY_TRANSFER_MAX: u32 = 256;
pub const D991_MEMORY_OWNER_UNSPECIFIED: u8 = 0;
pub const D991_MEMORY_OWNER_NUMERIC_JOB: u8 = 1;
pub const D991_MEMORY_OWNER_STORAGE: u8 = 2;
pub const D991_MEMORY_OWNER_EXTENSION_RUNTIME: u8 = 3;
pub const D991_MEMORY_OWNER_EXTENSION_VIEW: u8 = 4;
pub const D991_MEMORY_OWNER_PROGRAM_API: u8 = 5;
pub const D991_MEMORY_OWNER_COUNT: u8 = 6;

/// `d991_psram.h` 的页大小(本模块唯一用到的 PSRAM 常量)。
pub const D991_PSRAM_PAGE_SIZE: u32 = 1024;

/// `D991_MEMORY_BACKABLE`
pub const D991_MEMORY_BACKABLE: u32 = 0x01;
/// `D991_MEMORY_ZERO`
pub const D991_MEMORY_ZERO: u32 = 0x02;

/// `D991_MEMORY_GENERATION_MAX`(d991_memory_pool.c 内部常量)
const D991_MEMORY_GENERATION_MAX: u32 = 0x7fffff;

pub type D991MemoryHandle = u32;

c_enum! {
    /// `d991_memory_status_t`
    D991MemoryStatus {
        Ok = 0,
        ErrorArgument,
        ErrorNoInternalMemory,
        ErrorNoBackingMemory,
        ErrorHandle,
        ErrorBounds,
        ErrorIo,
    }
}

/// `d991_memory_object_t`
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct D991MemoryObject {
    pub size: u32,
    pub generation: u32,
    pub page_count: u16,
    pub first_page: u16,
    pub flags: u8,
    pub used: bool,
    pub external: bool,
    pub owner: u8,
}

/// Owner-tagged current allocation summary. Total pool high-water remains in
/// `D991MemoryStats`; this query attributes live pages to their caller class.
#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct D991MemoryOwnerStats {
    pub owner: u8,
    pub reserved: [u8; 3],
    pub internal_bytes_used: u32,
    pub external_bytes_used: u32,
    pub allocation_count: u16,
    pub reserved_count: u16,
}

/// `d991_memory_lock_fn`
pub type D991MemoryLockFn = Option<unsafe extern "C" fn(context: *mut c_void)>;

/// `d991_psram_t` 不透明镜像:内存池只经指针持有,本体仍由 d991_psram.c 实现。
#[repr(C)]
pub struct D991Psram {
    _opaque: [u8; 0],
}

// d991_psram.h 中被内存池调用的三个函数,本体在 C 侧(driver/d991_psram.c),
// 固件与主机 CTest 在最终链接时提供实现。
#[cfg(not(test))]
extern "C" {
    fn d991_psram_read(
        psram: *mut D991Psram,
        address: u32,
        data: *mut u8,
        length: usize,
    ) -> bool;
    fn d991_psram_write(
        psram: *mut D991Psram,
        address: u32,
        data: *const u8,
        length: usize,
    ) -> bool;
    fn d991_psram_ready(psram: *const D991Psram) -> bool;
}

// cargo test 不链接 C 侧 d991_psram.c,提供仅测试构建的桩定义让
// `cargo test -p d991-vm` 可独立链接(全部返回失败:无 PSRAM 可用,
// 与固件 psram=NULL 时 BACKABLE 回退被拒绝的行为一致)。
#[cfg(test)]
#[no_mangle]
extern "C" fn d991_psram_read(
    _psram: *mut D991Psram,
    _address: u32,
    _data: *mut u8,
    _length: usize,
) -> bool {
    false
}

#[cfg(test)]
#[no_mangle]
extern "C" fn d991_psram_write(
    _psram: *mut D991Psram,
    _address: u32,
    _data: *const u8,
    _length: usize,
) -> bool {
    false
}

#[cfg(test)]
#[no_mangle]
extern "C" fn d991_psram_ready(_psram: *const D991Psram) -> bool {
    false
}

/// `d991_memory_pool_t`
#[repr(C)]
#[derive(Clone, Copy)]
pub struct D991MemoryPool {
    pub internal_memory: *mut u8,
    pub internal_page_count: u16,
    pub internal_used: [u8; D991_MEMORY_MAX_INTERNAL_PAGES / 8],
    pub external_used: [u8; D991_MEMORY_MAX_EXTERNAL_PAGES / 8],
    pub external_initialized: [u8; D991_MEMORY_MAX_EXTERNAL_PAGES / 8],
    pub objects: [D991MemoryObject; D991_MEMORY_MAX_OBJECTS],
    pub psram: *mut D991Psram,
    pub internal_bytes_used: u32,
    pub external_bytes_used: u32,
    pub internal_high_water: u32,
    pub external_high_water: u32,
    pub generation_seed: u32,
    pub lock_enter: D991MemoryLockFn,
    pub lock_exit: D991MemoryLockFn,
    pub lock_context: *mut c_void,
}

/// `d991_memory_stats_t`
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct D991MemoryStats {
    pub internal_bytes_used: u32,
    pub external_bytes_used: u32,
    pub internal_high_water: u32,
    pub external_high_water: u32,
}

// ---------------------------------------------------------------------------
// 内部助手(C static 函数直译)
// ---------------------------------------------------------------------------

/// `pool_lock`
unsafe fn pool_lock(pool: *const D991MemoryPool) {
    if !pool.is_null() {
        if let Some(enter) = (*pool).lock_enter {
            enter((*pool).lock_context);
        }
    }
}

/// `pool_unlock`
unsafe fn pool_unlock(pool: *const D991MemoryPool) {
    if !pool.is_null() {
        if let Some(exit) = (*pool).lock_exit {
            exit((*pool).lock_context);
        }
    }
}

/// `page_used`
unsafe fn page_used(bitmap: *const u8, page: u16) -> bool {
    (*bitmap.add((page / 8) as usize) & (1u8 << (page % 8))) != 0
}

/// `set_page`
unsafe fn set_page(bitmap: *mut u8, page: u16, used: bool) {
    let mask = 1u8 << (page % 8);
    let slot = bitmap.add((page / 8) as usize);
    if used {
        *slot |= mask;
    } else {
        *slot &= !mask;
    }
}

/// `find_pages`
unsafe fn find_pages(bitmap: *const u8, capacity: u16, count: u16, first: *mut u16) -> bool {
    let mut run = 0u16;
    if count == 0 || count > capacity || first.is_null() {
        return false;
    }
    let mut start = 0u16;
    while start < capacity {
        if !page_used(bitmap, start) {
            run += 1;
            if run == count {
                *first = start + 1 - count;
                return true;
            }
        } else {
            run = 0;
        }
        start += 1;
    }
    false
}

/// `mark_pages`
unsafe fn mark_pages(bitmap: *mut u8, first: u16, count: u16, used: bool) {
    let mut page = 0u16;
    while page < count {
        set_page(bitmap, first + page, used);
        page += 1;
    }
}

/// `make_handle`
fn make_handle(index: u16, generation: u32) -> u32 {
    (generation << 8) | (index as u32 + 1)
}

/// `object_for`(C 侧 const 版本只是同一实现的去 const 别名)
unsafe fn object_for(pool: *mut D991MemoryPool, handle: u32) -> *mut D991MemoryObject {
    let raw_index = (handle & 0xff) as u16;
    let generation = handle >> 8;
    if pool.is_null() || raw_index == 0 || raw_index as usize > D991_MEMORY_MAX_OBJECTS {
        return ptr::null_mut();
    }
    let object = (*pool).objects.as_mut_ptr().add((raw_index - 1) as usize);
    if !(*object).used || (*object).generation != generation {
        return ptr::null_mut();
    }
    object
}

/// `zero_external`
unsafe fn zero_external(
    pool: *mut D991MemoryPool,
    mut address: u32,
    mut length: usize,
) -> D991MemoryStatus {
    static ZEROS: [u8; 64] = [0; 64];
    while length != 0 {
        let chunk = if length < ZEROS.len() { length } else { ZEROS.len() };
        if !d991_psram_write((*pool).psram, address, ZEROS.as_ptr(), chunk) {
            return D991MemoryStatus::ErrorIo;
        }
        address = address.wrapping_add(chunk as u32);
        length -= chunk;
    }
    D991MemoryStatus::Ok
}

// ---------------------------------------------------------------------------
// 分配/释放
// ---------------------------------------------------------------------------

/// `d991_memory_alloc_unlocked`
unsafe fn d991_memory_alloc_unlocked(
    pool: *mut D991MemoryPool,
    size: usize,
    flags: u32,
    owner: u8,
    handle: *mut u32,
) -> D991MemoryStatus {
    if pool.is_null() || handle.is_null() || size == 0 || size > u32::MAX as usize ||
        owner >= D991_MEMORY_OWNER_COUNT {
        return D991MemoryStatus::ErrorArgument;
    }
    if (flags & !(D991_MEMORY_BACKABLE | D991_MEMORY_ZERO)) != 0 {
        return D991MemoryStatus::ErrorArgument;
    }
    *handle = D991_MEMORY_HANDLE_INVALID;
    let mut object_index = 0usize;
    while object_index < D991_MEMORY_MAX_OBJECTS {
        if !(*pool).objects[object_index].used {
            break;
        }
        object_index += 1;
    }
    if object_index == D991_MEMORY_MAX_OBJECTS {
        return D991MemoryStatus::ErrorNoInternalMemory;
    }
    let internal_pages = size / D991_MEMORY_INTERNAL_PAGE_SIZE as usize
        + (if size % D991_MEMORY_INTERNAL_PAGE_SIZE as usize != 0 {
            1
        } else {
            0
        });
    let mut pages: u16 = if internal_pages <= u16::MAX as usize {
        internal_pages as u16
    } else {
        0
    };
    let mut first_page: u16 = 0;
    let mut external = false;
    if pages == 0
        || !find_pages(
            (*pool).internal_used.as_ptr(),
            (*pool).internal_page_count,
            pages,
            &mut first_page,
        )
    {
        let external_pages = (size / D991_PSRAM_PAGE_SIZE as usize
            + (if size % D991_PSRAM_PAGE_SIZE as usize != 0 {
                1
            } else {
                0
            })) as u32;
        if (flags & D991_MEMORY_BACKABLE) == 0 {
            return D991MemoryStatus::ErrorNoInternalMemory;
        }
        if !d991_psram_ready((*pool).psram)
            || external_pages > u16::MAX as u32
            || !find_pages(
                (*pool).external_used.as_ptr(),
                D991_MEMORY_MAX_EXTERNAL_PAGES as u16,
                external_pages as u16,
                &mut first_page,
            )
        {
            return D991MemoryStatus::ErrorNoBackingMemory;
        }
        pages = external_pages as u16;
        external = true;
    }
    let object = (*pool).objects.as_mut_ptr().add(object_index);
    if (*pool).generation_seed >= D991_MEMORY_GENERATION_MAX {
        (*pool).generation_seed = 0;
    }
    (*pool).generation_seed += 1;
    (*object).generation = (*pool).generation_seed;
    (*object).size = size as u32;
    (*object).page_count = pages;
    (*object).first_page = first_page;
    (*object).flags = flags as u8;
    (*object).external = external;
    (*object).used = true;
    (*object).owner = owner;
    if external {
        mark_pages((*pool).external_used.as_mut_ptr(), first_page, pages, true);
        mark_pages(
            (*pool).external_initialized.as_mut_ptr(),
            first_page,
            pages,
            false,
        );
        (*pool).external_bytes_used = (*pool)
            .external_bytes_used
            .wrapping_add((pages as u32) * D991_PSRAM_PAGE_SIZE);
        if (*pool).external_bytes_used > (*pool).external_high_water {
            (*pool).external_high_water = (*pool).external_bytes_used;
        }
    } else {
        let bytes = (pages as u32) * D991_MEMORY_INTERNAL_PAGE_SIZE;
        mark_pages((*pool).internal_used.as_mut_ptr(), first_page, pages, true);
        (*pool).internal_bytes_used = (*pool).internal_bytes_used.wrapping_add(bytes);
        if (flags & D991_MEMORY_ZERO) != 0 {
            ptr::write_bytes(
                (*pool)
                    .internal_memory
                    .add((first_page as u32 * D991_MEMORY_INTERNAL_PAGE_SIZE) as usize),
                0,
                size,
            );
        }
        if (*pool).internal_bytes_used > (*pool).internal_high_water {
            (*pool).internal_high_water = (*pool).internal_bytes_used;
        }
    }
    *handle = make_handle(object_index as u16, (*object).generation);
    D991MemoryStatus::Ok
}

/// `d991_memory_alloc`
#[no_mangle]
pub unsafe extern "C" fn d991_memory_alloc(
    pool: *mut D991MemoryPool,
    size: usize,
    flags: u32,
    handle: *mut u32,
) -> D991MemoryStatus {
    d991_memory_alloc_owned(pool, size, flags, D991_MEMORY_OWNER_UNSPECIFIED, handle)
}

#[no_mangle]
pub unsafe extern "C" fn d991_memory_alloc_owned(
    pool: *mut D991MemoryPool,
    size: usize,
    flags: u32,
    owner: u8,
    handle: *mut u32,
) -> D991MemoryStatus {
    if pool.is_null() {
        return D991MemoryStatus::ErrorArgument;
    }
    pool_lock(pool);
    let status = d991_memory_alloc_unlocked(pool, size, flags, owner, handle);
    pool_unlock(pool);
    status
}

/// `d991_memory_free_unlocked`
unsafe fn d991_memory_free_unlocked(
    pool: *mut D991MemoryPool,
    handle: u32,
) -> D991MemoryStatus {
    let object = object_for(pool, handle);
    if object.is_null() {
        return D991MemoryStatus::ErrorHandle;
    }
    if (*object).external {
        mark_pages(
            (*pool).external_initialized.as_mut_ptr(),
            (*object).first_page,
            (*object).page_count,
            false,
        );
        mark_pages(
            (*pool).external_used.as_mut_ptr(),
            (*object).first_page,
            (*object).page_count,
            false,
        );
        (*pool).external_bytes_used = (*pool)
            .external_bytes_used
            .wrapping_sub(((*object).page_count as u32) * D991_PSRAM_PAGE_SIZE);
    } else {
        ptr::write_bytes(
            (*pool)
                .internal_memory
                .add(((*object).first_page as u32 * D991_MEMORY_INTERNAL_PAGE_SIZE) as usize),
            0,
            (*object).size as usize,
        );
        mark_pages(
            (*pool).internal_used.as_mut_ptr(),
            (*object).first_page,
            (*object).page_count,
            false,
        );
        (*pool).internal_bytes_used = (*pool)
            .internal_bytes_used
            .wrapping_sub(((*object).page_count as u32) * D991_MEMORY_INTERNAL_PAGE_SIZE);
    }
    (*object).used = false;
    (*object).size = 0;
    (*object).page_count = 0;
    (*object).first_page = 0;
    (*object).owner = D991_MEMORY_OWNER_UNSPECIFIED;
    D991MemoryStatus::Ok
}

/// `d991_memory_free`
#[no_mangle]
pub unsafe extern "C" fn d991_memory_free(
    pool: *mut D991MemoryPool,
    handle: u32,
) -> D991MemoryStatus {
    if pool.is_null() {
        return D991MemoryStatus::ErrorHandle;
    }
    pool_lock(pool);
    let status = d991_memory_free_unlocked(pool, handle);
    pool_unlock(pool);
    status
}

/// `check_access`
unsafe fn check_access(
    pool: *mut D991MemoryPool,
    handle: u32,
    offset: usize,
    length: usize,
    object: &mut *mut D991MemoryObject,
) -> D991MemoryStatus {
    *object = object_for(pool, handle);
    if (*object).is_null() {
        return D991MemoryStatus::ErrorHandle;
    }
    if offset > (**object).size as usize || length > (**object).size as usize - offset {
        return D991MemoryStatus::ErrorBounds;
    }
    D991MemoryStatus::Ok
}

// ---------------------------------------------------------------------------
// 读写
// ---------------------------------------------------------------------------

/// `d991_memory_read`
#[no_mangle]
pub unsafe extern "C" fn d991_memory_read(
    pool: *mut D991MemoryPool,
    handle: u32,
    offset: usize,
    data: *mut u8,
    length: usize,
) -> D991MemoryStatus {
    let mut object: *mut D991MemoryObject = ptr::null_mut();
    if data.is_null() && length != 0 {
        return D991MemoryStatus::ErrorArgument;
    }
    let status = check_access(pool, handle, offset, length, &mut object);
    if status != D991MemoryStatus::Ok || length == 0 {
        return status;
    }
    if (*object).external {
        let mut output = data;
        let mut offset = offset;
        let mut length = length;
        while length != 0 {
            let object_offset = offset as u32;
            let page = ((*object).first_page as u32)
                .wrapping_add(object_offset / D991_PSRAM_PAGE_SIZE) as u16;
            let page_offset = object_offset % D991_PSRAM_PAGE_SIZE;
            let mut chunk = (D991_PSRAM_PAGE_SIZE - page_offset) as usize;
            if chunk > length {
                chunk = length;
            }
            if !page_used((*pool).external_initialized.as_ptr(), page) {
                ptr::write_bytes(output, 0, chunk);
            } else if !d991_psram_read(
                (*pool).psram,
                page as u32 * D991_PSRAM_PAGE_SIZE + page_offset,
                output,
                chunk,
            ) {
                return D991MemoryStatus::ErrorIo;
            }
            output = output.add(chunk);
            offset += chunk;
            length -= chunk;
        }
        return D991MemoryStatus::Ok;
    }
    ptr::copy_nonoverlapping(
        (*pool)
            .internal_memory
            .add(((*object).first_page as u32 * D991_MEMORY_INTERNAL_PAGE_SIZE) as usize
                + offset),
        data,
        length,
    );
    D991MemoryStatus::Ok
}

/// `d991_memory_write`
#[no_mangle]
pub unsafe extern "C" fn d991_memory_write(
    pool: *mut D991MemoryPool,
    handle: u32,
    offset: usize,
    data: *const u8,
    length: usize,
) -> D991MemoryStatus {
    let mut object: *mut D991MemoryObject = ptr::null_mut();
    if data.is_null() && length != 0 {
        return D991MemoryStatus::ErrorArgument;
    }
    let status = check_access(pool, handle, offset, length, &mut object);
    if status != D991MemoryStatus::Ok || length == 0 {
        return status;
    }
    if (*object).external {
        let mut input = data;
        let mut offset = offset;
        let mut length = length;
        while length != 0 {
            let object_offset = offset as u32;
            let page = ((*object).first_page as u32)
                .wrapping_add(object_offset / D991_PSRAM_PAGE_SIZE) as u16;
            let page_offset = object_offset % D991_PSRAM_PAGE_SIZE;
            let address = page as u32 * D991_PSRAM_PAGE_SIZE;
            let mut chunk = (D991_PSRAM_PAGE_SIZE - page_offset) as usize;
            if chunk > length {
                chunk = length;
            }
            // 首次触碰未初始化页的非整页写入前,先把整页清零(C 的 && 短路
            // 语义:前两个条件不成立时不会触发整页清零 IO)。
            if !page_used((*pool).external_initialized.as_ptr(), page)
                && (page_offset != 0 || chunk != D991_PSRAM_PAGE_SIZE as usize)
                && zero_external(pool, address, D991_PSRAM_PAGE_SIZE as usize)
                    != D991MemoryStatus::Ok
            {
                return D991MemoryStatus::ErrorIo;
            }
            if !d991_psram_write((*pool).psram, address + page_offset, input, chunk) {
                return D991MemoryStatus::ErrorIo;
            }
            set_page((*pool).external_initialized.as_mut_ptr(), page, true);
            input = input.add(chunk);
            offset += chunk;
            length -= chunk;
        }
        return D991MemoryStatus::Ok;
    }
    ptr::copy_nonoverlapping(
        data,
        (*pool)
            .internal_memory
            .add(((*object).first_page as u32 * D991_MEMORY_INTERNAL_PAGE_SIZE) as usize
                + offset),
        length,
    );
    D991MemoryStatus::Ok
}

// ---------------------------------------------------------------------------
// 查询/统计/复位
// ---------------------------------------------------------------------------

/// `d991_memory_size`
#[no_mangle]
pub unsafe extern "C" fn d991_memory_size(
    pool: *const D991MemoryPool,
    handle: u32,
    size: *mut usize,
) -> D991MemoryStatus {
    if size.is_null() {
        return D991MemoryStatus::ErrorArgument;
    }
    let object = object_for(pool as *mut D991MemoryPool, handle);
    if object.is_null() {
        return D991MemoryStatus::ErrorHandle;
    }
    *size = (*object).size as usize;
    D991MemoryStatus::Ok
}

/// `d991_memory_internal_pointer`
#[no_mangle]
pub unsafe extern "C" fn d991_memory_internal_pointer(
    pool: *mut D991MemoryPool,
    handle: u32,
) -> *mut c_void {
    let object = object_for(pool, handle);
    if object.is_null() || (*object).external {
        return ptr::null_mut();
    }
    (*pool)
        .internal_memory
        .add(((*object).first_page as u32 * D991_MEMORY_INTERNAL_PAGE_SIZE) as usize)
        as *mut c_void
}

/// `d991_memory_pool_stats`
#[no_mangle]
pub unsafe extern "C" fn d991_memory_pool_stats(
    pool: *const D991MemoryPool,
    stats: *mut D991MemoryStats,
) -> bool {
    if pool.is_null() || stats.is_null() {
        return false;
    }
    (*stats).internal_bytes_used = (*pool).internal_bytes_used;
    (*stats).external_bytes_used = (*pool).external_bytes_used;
    (*stats).internal_high_water = (*pool).internal_high_water;
    (*stats).external_high_water = (*pool).external_high_water;
    true
}

#[no_mangle]
pub unsafe extern "C" fn d991_memory_pool_owner_stats(
    pool: *const D991MemoryPool,
    owner: u8,
    stats: *mut D991MemoryOwnerStats,
) -> bool {
    if pool.is_null() || stats.is_null() || owner >= D991_MEMORY_OWNER_COUNT {
        return false;
    }
    let mut result = D991MemoryOwnerStats {
        owner,
        ..D991MemoryOwnerStats::default()
    };
    for object in &(*pool).objects {
        if !object.used || object.owner != owner {
            continue;
        }
        result.allocation_count = result.allocation_count.saturating_add(1);
        if object.external {
            result.external_bytes_used = result.external_bytes_used.saturating_add(
                object.page_count as u32 * D991_PSRAM_PAGE_SIZE);
        } else {
            result.internal_bytes_used = result.internal_bytes_used.saturating_add(
                object.page_count as u32 * D991_MEMORY_INTERNAL_PAGE_SIZE);
        }
    }
    *stats = result;
    true
}

/// `d991_memory_pool_set_lock`
#[no_mangle]
pub unsafe extern "C" fn d991_memory_pool_set_lock(
    pool: *mut D991MemoryPool,
    lock_enter: D991MemoryLockFn,
    lock_exit: D991MemoryLockFn,
    lock_context: *mut c_void,
) {
    if pool.is_null() {
        return;
    }
    (*pool).lock_enter = lock_enter;
    (*pool).lock_exit = lock_exit;
    (*pool).lock_context = lock_context;
}

/// `d991_memory_pool_reset_unlocked`
unsafe fn d991_memory_pool_reset_unlocked(pool: *mut D991MemoryPool) {
    if pool.is_null() {
        return;
    }
    let mut object_index = 0usize;
    while object_index < D991_MEMORY_MAX_OBJECTS {
        let object = (*pool).objects.as_ptr().add(object_index);
        if (*object).used && !(*object).external {
            ptr::write_bytes(
                (*pool)
                    .internal_memory
                    .add(((*object).first_page as u32 * D991_MEMORY_INTERNAL_PAGE_SIZE)
                        as usize),
                0,
                (*object).size as usize,
            );
        }
        object_index += 1;
    }
    let memory = (*pool).internal_memory;
    let page_count = (*pool).internal_page_count;
    let psram = (*pool).psram;
    let generation_seed = (*pool).generation_seed;
    let internal_high_water = (*pool).internal_high_water;
    let external_high_water = (*pool).external_high_water;
    // 注入的锁指针必须穿越整池清零,否则 unlock 变成空操作。
    let lock_enter = (*pool).lock_enter;
    let lock_exit = (*pool).lock_exit;
    let lock_context = (*pool).lock_context;
    ptr::write_bytes(pool as *mut u8, 0, mem::size_of::<D991MemoryPool>());
    (*pool).lock_enter = lock_enter;
    (*pool).lock_exit = lock_exit;
    (*pool).lock_context = lock_context;
    (*pool).internal_memory = memory;
    (*pool).internal_page_count = page_count;
    (*pool).psram = psram;
    (*pool).generation_seed = generation_seed;
    (*pool).internal_high_water = internal_high_water;
    (*pool).external_high_water = external_high_water;
}

/// `d991_memory_pool_reset`
#[no_mangle]
pub unsafe extern "C" fn d991_memory_pool_reset(pool: *mut D991MemoryPool) {
    if pool.is_null() {
        return;
    }
    pool_lock(pool);
    d991_memory_pool_reset_unlocked(pool);
    pool_unlock(pool);
}

/// `d991_memory_pool_init`
#[no_mangle]
pub unsafe extern "C" fn d991_memory_pool_init(
    pool: *mut D991MemoryPool,
    internal_memory: *mut u8,
    internal_size: usize,
    psram: *mut D991Psram,
) -> bool {
    if pool.is_null()
        || internal_memory.is_null()
        || internal_size < D991_MEMORY_INTERNAL_PAGE_SIZE as usize
    {
        return false;
    }
    let internal_size = internal_size - internal_size % D991_MEMORY_INTERNAL_PAGE_SIZE as usize;
    if internal_size / D991_MEMORY_INTERNAL_PAGE_SIZE as usize
        > D991_MEMORY_MAX_INTERNAL_PAGES
    {
        return false;
    }
    ptr::write_bytes(pool as *mut u8, 0, mem::size_of::<D991MemoryPool>());
    (*pool).internal_memory = internal_memory;
    (*pool).internal_page_count =
        (internal_size / D991_MEMORY_INTERNAL_PAGE_SIZE as usize) as u16;
    (*pool).psram = psram;
    true
}

//! d991_native_package.c 直译:native 扩展包(D991NAT1 魔数)头部/重定位表
//! 解析、镜像装载与重定位应用。
//!
//! 注意:本模块与 `package`(D991PRG1 VM 字节码包)是两套互不兼容的协议,
//! 类型与常量各自独立,不得混用。重定位编码(ABS32/THM_CALL/THM_JUMP24)
//! 的符号扩展、半字对齐与 ±16 MiB 范围判定逐位对齐 C 基线;整型运算在
//! C 依赖无符号回绕处显式 `wrapping_*`。所有包内容读取一律经调用方注入
//! 的 reader 回调流式完成。
#![allow(dead_code)]

use core::ffi::c_char;
use core::ffi::c_void;
use core::mem;
use core::ptr;

// ---------------------------------------------------------------------------
// d991_native_package.h 常量与类型
// ---------------------------------------------------------------------------

/// `D991_NATIVE_PACKAGE_MAGIC`
pub const D991_NATIVE_PACKAGE_MAGIC: [u8; 8] = *b"D991NAT1";
/// `D991_NATIVE_PACKAGE_HEADER_SIZE`
pub const D991_NATIVE_PACKAGE_HEADER_SIZE: u32 = 128;
/// `D991_NATIVE_PACKAGE_NAME_CAPACITY`
pub const D991_NATIVE_PACKAGE_NAME_CAPACITY: usize = 32;
/// 头文件 `source_path[260]` 的字面容量
pub const D991_NATIVE_PACKAGE_SOURCE_PATH_CAPACITY: usize = 260;
/// `D991_NATIVE_PACKAGE_MAX_SIZE`
pub const D991_NATIVE_PACKAGE_MAX_SIZE: u32 = 5 * 1024 * 1024;
/// `D991_NATIVE_ABI_VERSION`
pub const D991_NATIVE_ABI_VERSION: u16 = 1;
/// `D991_NATIVE_RELOCATION_RECORD_SIZE`
pub const D991_NATIVE_RELOCATION_RECORD_SIZE: u32 = 12;

/// 匿名 enum:`D991_NATIVE_TARGET_GD32F470`
pub const D991_NATIVE_TARGET_GD32F470: u16 = 0x0001;
/// 匿名 enum:`D991_NATIVE_TARGET_STM32F407`
pub const D991_NATIVE_TARGET_STM32F407: u16 = 0x0002;

c_enum! {
    /// `d991_native_relocation_type_t`
    D991NativeRelocationType {
        Abs32 = 1,
        ThmCall = 2,
        ThmJump24 = 3,
    }
}

c_enum! {
    /// `d991_native_package_status_t`
    D991NativePackageStatus {
        Ok = 0,
        ErrorArgument,
        ErrorIo,
        ErrorMagic,
        ErrorFormat,
        ErrorCrc,
        ErrorBounds,
        ErrorAbi,
        ErrorTarget,
        ErrorImports,
        ErrorRelocations,
        ErrorUtf8,
    }
}

/// `d991_native_package_read_fn`
pub type D991NativePackageReadFn = Option<
    unsafe extern "C" fn(context: *mut c_void, offset: u32, data: *mut u8, length: usize) -> bool,
>;

/// `d991_native_package_reader_t`
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct D991NativePackageReader {
    pub context: *mut c_void,
    pub size: u32,
    pub read: D991NativePackageReadFn,
}

/// `d991_native_package_t`
#[repr(C)]
#[derive(Clone, Copy)]
pub struct D991NativePackage {
    pub program_id: u32,
    pub target_mask: u16,
    pub abi: u16,
    pub text_offset: u32,
    pub text_length: u32,
    pub rodata_offset: u32,
    pub rodata_length: u32,
    pub data_offset: u32,
    pub data_length: u32,
    pub bss_size: u32,
    pub reloc_offset: u32,
    pub reloc_count: u32,
    pub import_offset: u32,
    pub import_count: u32,
    pub resource_offset: u32,
    pub resource_length: u32,
    pub entry_init: u32,
    pub entry_event: u32,
    pub entry_step: u32,
    pub entry_render: u32,
    pub entry_shutdown: u32,
    pub required_stack: u32,
    pub display_name: [c_char; D991_NATIVE_PACKAGE_NAME_CAPACITY],
    pub source_path: [c_char; D991_NATIVE_PACKAGE_SOURCE_PATH_CAPACITY],
}

/// `d991_native_image_t`
#[repr(C)]
#[derive(Clone, Copy)]
pub struct D991NativeImage {
    pub image: *mut u8,
    pub image_size: usize,
    pub text_base: u32,
    pub rodata_base: u32,
    pub data_base: u32,
    pub bss_base: u32,
    pub total_size: u32,
}

/// `d991_native_import_resolver_fn`
pub type D991NativeImportResolverFn =
    Option<unsafe extern "C" fn(context: *mut c_void, import_id: u32) -> usize>;

// ---------------------------------------------------------------------------
// 内部助手(C static 函数直译)
// ---------------------------------------------------------------------------

/// `read_u16` / `load_u16`(C 内两份相同实现,直译合一)
fn read_u16(data: &[u8]) -> u16 {
    data[0] as u16 | ((data[1] as u16) << 8)
}

/// `read_u32` / `load_u32`(C 内两份相同实现,直译合一)
fn read_u32(data: &[u8]) -> u32 {
    data[0] as u32 | ((data[1] as u32) << 8) | ((data[2] as u32) << 16) | ((data[3] as u32) << 24)
}

/// `store_u16`
unsafe fn store_u16(data: *mut u8, value: u16) {
    *data = value as u8;
    *data.add(1) = (value >> 8) as u8;
}

/// `store_u32`
unsafe fn store_u32(data: *mut u8, value: u32) {
    *data = value as u8;
    *data.add(1) = (value >> 8) as u8;
    *data.add(2) = (value >> 16) as u8;
    *data.add(3) = (value >> 24) as u8;
}

/// `range_valid`
fn range_valid(size: u32, offset: u32, length: u32) -> bool {
    offset <= size && length <= size - offset
}

/// `crc32_update`:反射 CRC32 步进(无终值取反)
fn crc32_update(mut crc: u32, data: &[u8]) -> u32 {
    for &byte in data {
        crc ^= byte as u32;
        for _ in 0..8 {
            crc = (crc >> 1) ^ (0xedb8_8320 & (crc & 1).wrapping_neg());
        }
    }
    crc
}

/// `valid_utf8`:display_name 必须在容量内 NUL 结尾且为合法 UTF-8 序列。
/// `(uint8_t)text[i]` 直译为 `text[i] as u8`(c_char 位宽截断一致)。
fn valid_utf8(text: &[c_char; D991_NATIVE_PACKAGE_NAME_CAPACITY]) -> bool {
    let capacity = D991_NATIVE_PACKAGE_NAME_CAPACITY;
    let mut i = 0usize;
    while i < capacity && text[i] as u8 != 0 {
        let c = text[i] as u8;
        i += 1;
        let extra: u8 = if c < 0x80 {
            continue;
        } else if (0xc2..=0xdf).contains(&c) {
            1
        } else if (0xe0..=0xef).contains(&c) {
            2
        } else if (0xf0..=0xf4).contains(&c) {
            3
        } else {
            return false;
        };
        // `while (extra-- != 0u)` 直译:先减后判,共执行 extra 次。
        let mut extra = extra;
        while extra != 0 {
            extra -= 1;
            if i >= capacity || text[i] as u8 == 0 {
                return false;
            }
            let byte = text[i] as u8;
            i += 1;
            if byte & 0xc0 != 0x80 {
                return false;
            }
        }
    }
    i < capacity && text[i] as u8 == 0
}

/// `patch_thumb_branch`:编码 Thumb-2 32 位分支(B.W / BL),半字对齐与
/// ±16 MiB(±0x01000000)范围检查后写入两段半字。
unsafe fn patch_thumb_branch(
    patch: *mut u8,
    place: usize,
    target: usize,
    addend: i32,
    jump: bool,
) -> bool {
    // C: (int64_t)target + addend - (int64_t)place;uintptr_t 经整型提升,
    // 回绕语义与宽度差异由 wrapping_* 对齐。
    let displacement = (target as i64)
        .wrapping_add(addend as i64)
        .wrapping_sub(place as i64);
    if (displacement & 1) != 0 || displacement < -16_777_216 || displacement > 16_777_214 {
        return false;
    }
    let encoded = (displacement >> 1) as i32;
    let imm25 = (encoded as u32) & 0x00ff_ffff;
    let sign = (imm25 >> 23) & 1;
    let i1 = (imm25 >> 22) & 1;
    let i2 = (imm25 >> 21) & 1;
    let j1 = (!(i1 ^ sign)) & 1;
    let j2 = (!(i2 ^ sign)) & 1;
    let first = (0xf000u32 | (sign << 10) | ((imm25 >> 11) & 0x03ff)) as u16;
    let second = ((if jump { 0x9000u32 } else { 0xd000u32 })
        | (j1 << 13)
        | (j2 << 11)
        | (imm25 & 0x07ff)) as u16;
    store_u16(patch, first);
    store_u16(patch.add(2), second);
    true
}

// ---------------------------------------------------------------------------
// 导出函数
// ---------------------------------------------------------------------------

/// 头部解析与全部字段校验(magic/abi/target/段范围/入口点,即 CRC 之前的
/// 所有检查)的公共前半。返回读回调与头中声明的 CRC 供全量 open 续算。
/// `d991_native_package_open` = 本函数 + 六段载荷 CRC;
/// `d991_native_package_open_metadata` 只做本函数。
unsafe fn validate_header(
    package: *mut D991NativePackage,
    reader: *const D991NativePackageReader,
    target_mask: u16,
) -> Result<(*const D991NativePackageReader, u32), D991NativePackageStatus> {
    let mut header = [0u8; D991_NATIVE_PACKAGE_HEADER_SIZE as usize];
    if package.is_null()
        || reader.is_null()
        || (*reader).read.is_none()
        || (*reader).size < D991_NATIVE_PACKAGE_HEADER_SIZE
        || (*reader).size > D991_NATIVE_PACKAGE_MAX_SIZE
    {
        return Err(D991NativePackageStatus::ErrorArgument);
    }
    let reader = &*reader;
    let read = match reader.read {
        Some(read) => read,
        None => return Err(D991NativePackageStatus::ErrorArgument),
    };
    if !read(reader.context, 0, header.as_mut_ptr(), header.len()) {
        return Err(D991NativePackageStatus::ErrorIo);
    }
    if header[0..8] != D991_NATIVE_PACKAGE_MAGIC {
        return Err(D991NativePackageStatus::ErrorMagic);
    }
    if read_u16(&header[8..]) != D991_NATIVE_ABI_VERSION {
        return Err(D991NativePackageStatus::ErrorAbi);
    }
    if (read_u16(&header[10..]) & target_mask) == 0 {
        return Err(D991NativePackageStatus::ErrorTarget);
    }

    ptr::write_bytes(package.cast::<u8>(), 0, mem::size_of::<D991NativePackage>());
    let package = &mut *package;
    package.abi = read_u16(&header[8..]);
    package.target_mask = read_u16(&header[10..]);
    package.program_id = read_u32(&header[12..]);
    package.text_offset = read_u32(&header[16..]);
    package.text_length = read_u32(&header[20..]);
    package.rodata_offset = read_u32(&header[24..]);
    package.rodata_length = read_u32(&header[28..]);
    package.data_offset = read_u32(&header[32..]);
    package.data_length = read_u32(&header[36..]);
    package.bss_size = read_u32(&header[40..]);
    package.reloc_offset = read_u32(&header[44..]);
    package.reloc_count = read_u32(&header[48..]);
    package.import_offset = read_u32(&header[52..]);
    package.import_count = read_u32(&header[56..]);
    package.resource_offset = read_u32(&header[60..]);
    package.resource_length = read_u32(&header[64..]);
    package.entry_init = read_u32(&header[68..]);
    package.entry_event = read_u32(&header[72..]);
    package.entry_step = read_u32(&header[76..]);
    package.entry_render = read_u32(&header[80..]);
    package.entry_shutdown = read_u32(&header[84..]);
    package.required_stack = read_u32(&header[88..]);
    for i in 0..D991_NATIVE_PACKAGE_NAME_CAPACITY {
        package.display_name[i] = header[92 + i] as c_char;
    }
    let declared_crc = read_u32(&header[124..]);

    if package.program_id == 0
        || package.text_length == 0
        || package.required_stack == 0
        || !valid_utf8(&package.display_name)
    {
        return Err(D991NativePackageStatus::ErrorFormat);
    }
    if !range_valid(reader.size, package.text_offset, package.text_length)
        || !range_valid(reader.size, package.rodata_offset, package.rodata_length)
        || !range_valid(reader.size, package.data_offset, package.data_length)
        || !range_valid(reader.size, package.resource_offset, package.resource_length)
    {
        return Err(D991NativePackageStatus::ErrorBounds);
    }
    // C 的 || 短路保证先拒绝超限的条目数,后乘不会回绕;此处仍用
    // wrapping_mul 与 C 的无符号乘法语义逐位一致。
    if package.reloc_count > u32::MAX / D991_NATIVE_RELOCATION_RECORD_SIZE
        || package.import_count > u32::MAX / 4
        || !range_valid(
            reader.size,
            package.reloc_offset,
            package.reloc_count.wrapping_mul(D991_NATIVE_RELOCATION_RECORD_SIZE),
        )
        || !range_valid(
            reader.size,
            package.import_offset,
            package.import_count.wrapping_mul(4),
        )
    {
        return Err(D991NativePackageStatus::ErrorBounds);
    }
    if package.entry_init >= package.text_length
        || package.entry_step >= package.text_length
        || package.entry_render >= package.text_length
        || package.entry_shutdown >= package.text_length
        || (package.entry_event != u32::MAX && package.entry_event >= package.text_length)
    {
        return Err(D991NativePackageStatus::ErrorFormat);
    }
    Ok((reader, declared_crc))
}

/// `d991_native_package_open`
#[no_mangle]
pub unsafe extern "C" fn d991_native_package_open(
    package: *mut D991NativePackage,
    reader: *const D991NativePackageReader,
    target_mask: u16,
) -> D991NativePackageStatus {
    let (reader, declared_crc) = match validate_header(package, reader, target_mask) {
        Ok(ok) => ok,
        Err(status) => return status,
    };
    let reader = &*reader;
    let package = &*package;
    // validate_header 已保证 read 回调存在。
    let read = match reader.read {
        Some(read) => read,
        None => return D991NativePackageStatus::ErrorArgument,
    };

    // 六段载荷 CRC:text/rodata/data/reloc/import/resource。512 字节分块
    // (调用方为扫描/启动装载路径,栈容得下;每块一次后端读,块越大
    // f_open 周期越少,CRC 结果与块大小无关)。
    let mut crc: u32 = 0xffff_ffff;
    for segment in 0..6u32 {
        let (mut offset, mut length) = match segment {
            0 => (package.text_offset, package.text_length),
            1 => (package.rodata_offset, package.rodata_length),
            2 => (package.data_offset, package.data_length),
            3 => (
                package.reloc_offset,
                package
                    .reloc_count
                    .wrapping_mul(D991_NATIVE_RELOCATION_RECORD_SIZE),
            ),
            4 => (package.import_offset, package.import_count.wrapping_mul(4)),
            _ => (package.resource_offset, package.resource_length),
        };
        let mut block = [0u8; 512];
        while length != 0 {
            let chunk = if length > block.len() as u32 {
                block.len() as u32
            } else {
                length
            } as usize;
            if !read(reader.context, offset, block.as_mut_ptr(), chunk) {
                return D991NativePackageStatus::ErrorIo;
            }
            crc = crc32_update(crc, &block[..chunk]);
            offset = offset.wrapping_add(chunk as u32);
            length -= chunk as u32;
        }
    }
    crc = !crc;
    if crc != declared_crc {
        return D991NativePackageStatus::ErrorCrc;
    }
    D991NativePackageStatus::Ok
}

/// `d991_native_package_open_metadata`:解析并校验头部字段(magic/abi/
/// target/段范围/入口点),不读载荷。载荷 CRC 的验证由启动装载路径负责
/// (该路径仍走 `d991_native_package_open`),开机扫描因此零 CRC、零整段读。
#[no_mangle]
pub unsafe extern "C" fn d991_native_package_open_metadata(
    package: *mut D991NativePackage,
    reader: *const D991NativePackageReader,
    target_mask: u16,
) -> D991NativePackageStatus {
    match validate_header(package, reader, target_mask) {
        Ok(_) => D991NativePackageStatus::Ok,
        Err(status) => status,
    }
}

/// `d991_native_package_status_text`
#[no_mangle]
pub unsafe extern "C" fn d991_native_package_status_text(
    status: D991NativePackageStatus,
) -> *const c_char {
    const UNKNOWN: &[u8] = b"Unknown native package error\0";
    const TEXT: [&[u8]; 12] = [
        b"OK\0",
        b"Argument error\0",
        b"I/O error\0",
        b"Magic mismatch\0",
        b"Format error\0",
        b"CRC mismatch\0",
        b"Bounds error\0",
        b"ABI mismatch\0",
        b"Target mismatch\0",
        b"Import table error\0",
        b"Relocation error\0",
        b"UTF-8 error\0",
    ];
    let index = status as u32 as usize;
    let text = TEXT.get(index).copied().unwrap_or(UNKNOWN);
    text.as_ptr() as *const c_char
}

/// `copy_range`:128 字节分块把包内区间拷入镜像
unsafe fn copy_range(
    reader: &D991NativePackageReader,
    mut offset: u32,
    mut destination: *mut u8,
    mut length: u32,
) -> bool {
    let read = match reader.read {
        Some(read) => read,
        None => return false,
    };
    let mut block = [0u8; 128];
    while length != 0 {
        let chunk = if length > block.len() as u32 {
            block.len() as u32
        } else {
            length
        } as usize;
        if !read(reader.context, offset, block.as_mut_ptr(), chunk) {
            return false;
        }
        ptr::copy_nonoverlapping(block.as_ptr(), destination, chunk);
        offset = offset.wrapping_add(chunk as u32);
        destination = destination.add(chunk);
        length -= chunk as u32;
    }
    true
}

/// `d991_native_package_load_image`
#[no_mangle]
pub unsafe extern "C" fn d991_native_package_load_image(
    package: *const D991NativePackage,
    reader: *const D991NativePackageReader,
    image: *mut u8,
    image_size: usize,
    loaded: *mut D991NativeImage,
) -> D991NativePackageStatus {
    if package.is_null()
        || reader.is_null()
        || (*reader).read.is_none()
        || image.is_null()
        || loaded.is_null()
    {
        return D991NativePackageStatus::ErrorArgument;
    }
    let package = &*package;
    let reader = &*reader;
    if package.text_length > u32::MAX - 3 {
        return D991NativePackageStatus::ErrorBounds;
    }
    let text_base: u32 = 0;
    let rodata_base: u32 = (package.text_length + 3) & !3;
    if package.rodata_length > u32::MAX - rodata_base {
        return D991NativePackageStatus::ErrorBounds;
    }
    // C 先检查长度上限,再允许 base + length + 3 的无符号回绕;
    // wrapping_add 与该语义逐位一致。
    let data_base: u32 = rodata_base
        .wrapping_add(package.rodata_length)
        .wrapping_add(3)
        & !3;
    if package.data_length > u32::MAX - data_base {
        return D991NativePackageStatus::ErrorBounds;
    }
    let bss_base: u32 = data_base
        .wrapping_add(package.data_length)
        .wrapping_add(3)
        & !3;
    if package.bss_size > u32::MAX - bss_base {
        return D991NativePackageStatus::ErrorBounds;
    }
    let total: u32 = bss_base.wrapping_add(package.bss_size);
    if total as usize > image_size {
        return D991NativePackageStatus::ErrorBounds;
    }
    ptr::write_bytes(image, 0, total as usize);
    if !copy_range(
        reader,
        package.text_offset,
        image.add(text_base as usize),
        package.text_length,
    ) || !copy_range(
        reader,
        package.rodata_offset,
        image.add(rodata_base as usize),
        package.rodata_length,
    ) || !copy_range(
        reader,
        package.data_offset,
        image.add(data_base as usize),
        package.data_length,
    ) {
        ptr::write_bytes(image, 0, total as usize);
        return D991NativePackageStatus::ErrorIo;
    }
    let loaded = &mut *loaded;
    loaded.image = image;
    loaded.image_size = image_size;
    loaded.text_base = text_base;
    loaded.rodata_base = rodata_base;
    loaded.data_base = data_base;
    loaded.bss_base = bss_base;
    loaded.total_size = total;
    D991NativePackageStatus::Ok
}

/// `d991_native_package_apply_relocations`
#[no_mangle]
pub unsafe extern "C" fn d991_native_package_apply_relocations(
    package: *const D991NativePackage,
    reader: *const D991NativePackageReader,
    loaded: *const D991NativeImage,
    resolver: D991NativeImportResolverFn,
    resolver_context: *mut c_void,
) -> D991NativePackageStatus {
    if package.is_null()
        || reader.is_null()
        || (*reader).read.is_none()
        || loaded.is_null()
        || (*loaded).image.is_null()
        || resolver.is_none()
    {
        return D991NativePackageStatus::ErrorArgument;
    }
    let package = &*package;
    let reader = &*reader;
    let loaded = &*loaded;
    let read = match reader.read {
        Some(read) => read,
        None => return D991NativePackageStatus::ErrorArgument,
    };
    let resolve = match resolver {
        Some(resolve) => resolve,
        None => return D991NativePackageStatus::ErrorArgument,
    };
    let mut record = [0u8; D991_NATIVE_RELOCATION_RECORD_SIZE as usize];
    for index in 0..package.reloc_count {
        if !read(
            reader.context,
            package
                .reloc_offset
                .wrapping_add(index.wrapping_mul(D991_NATIVE_RELOCATION_RECORD_SIZE)),
            record.as_mut_ptr(),
            record.len(),
        ) {
            return D991NativePackageStatus::ErrorIo;
        }
        let patch_offset = read_u32(&record[0..]);
        let ty = read_u16(&record[4..]);
        let import_index = read_u16(&record[6..]);
        let addend = read_u32(&record[8..]) as i32;
        // C 的 || 短路保证 patch_offset > total_size 先拒绝,后续
        // total_size - patch_offset 不会回绕。
        if patch_offset > loaded.total_size
            || (ty == D991NativeRelocationType::Abs32 as u16
                && loaded.total_size - patch_offset < 4)
            || ((ty == D991NativeRelocationType::ThmCall as u16
                || ty == D991NativeRelocationType::ThmJump24 as u16)
                && loaded.total_size - patch_offset < 4)
        {
            return D991NativePackageStatus::ErrorRelocations;
        }
        // C 在范围检查之前就算 import_offset,但短路 || 保证 import_index
        // 越界时不会真正发起读取。
        let import_offset = package
            .import_offset
            .wrapping_add((import_index as u32).wrapping_mul(4));
        if import_index as u32 >= package.import_count
            || !read(reader.context, import_offset, record.as_mut_ptr(), 4)
        {
            return D991NativePackageStatus::ErrorImports;
        }
        let import_id = read_u32(&record[0..]);
        let target = resolve(resolver_context, import_id);
        if target == 0 {
            return D991NativePackageStatus::ErrorImports;
        }
        let patch = loaded.image.add(patch_offset as usize);
        if ty == D991NativeRelocationType::Abs32 as u16 {
            // C: (uint32_t)((uintptr_t)target + addend),addend 按目标
            // 指针宽度符号扩展后回绕相加,再截断为 32 位。
            store_u32(patch, target.wrapping_add(addend as usize) as u32);
        } else if ty == D991NativeRelocationType::ThmCall as u16 {
            if !patch_thumb_branch(patch, patch as usize, target, addend, false) {
                return D991NativePackageStatus::ErrorRelocations;
            }
        } else if ty == D991NativeRelocationType::ThmJump24 as u16 {
            if !patch_thumb_branch(patch, patch as usize, target, addend, true) {
                return D991NativePackageStatus::ErrorRelocations;
            }
        } else {
            return D991NativePackageStatus::ErrorRelocations;
        }
    }
    D991NativePackageStatus::Ok
}

// ---------------------------------------------------------------------------
// 单元测试:锁定重定位编码与 CRC/UTF-8 的位级行为
// ---------------------------------------------------------------------------

#[cfg(test)]
mod tests {
    use super::*;

    /// `patch_thumb_branch` 的便利封装:place 固定,delta 为相对位移。
    fn encode(place: usize, delta: i64, jump: bool) -> Option<[u8; 4]> {
        let mut buffer = [0u8; 4];
        let target = (place as i64).wrapping_add(delta) as usize;
        let ok = unsafe { patch_thumb_branch(buffer.as_mut_ptr(), place, target, 0, jump) };
        if ok {
            Some(buffer)
        } else {
            None
        }
    }

    /// 复刻 C 主机测试 test_native_package.c 的最小合法包(160 字节)。
    fn sample_package() -> [u8; 160] {
        let mut bytes = [0u8; 160];
        bytes[0..8].copy_from_slice(&D991_NATIVE_PACKAGE_MAGIC);
        bytes[8..10].copy_from_slice(&D991_NATIVE_ABI_VERSION.to_le_bytes());
        bytes[10..12]
            .copy_from_slice(&(D991_NATIVE_TARGET_GD32F470 | D991_NATIVE_TARGET_STM32F407)
                .to_le_bytes());
        bytes[12..16].copy_from_slice(&0x4354_524cu32.to_le_bytes()); // program_id
        bytes[16..20].copy_from_slice(&128u32.to_le_bytes()); // text_offset
        bytes[20..24].copy_from_slice(&4u32.to_le_bytes()); // text_length
        bytes[44..48].copy_from_slice(&132u32.to_le_bytes()); // reloc_offset
        bytes[48..52].copy_from_slice(&1u32.to_le_bytes()); // reloc_count
        bytes[52..56].copy_from_slice(&144u32.to_le_bytes()); // import_offset
        bytes[56..60].copy_from_slice(&1u32.to_le_bytes()); // import_count
        bytes[68..72].copy_from_slice(&0u32.to_le_bytes()); // entry_init
        bytes[76..80].copy_from_slice(&0u32.to_le_bytes()); // entry_step
        bytes[80..84].copy_from_slice(&0u32.to_le_bytes()); // entry_render
        bytes[84..88].copy_from_slice(&0u32.to_le_bytes()); // entry_shutdown
        bytes[88..92].copy_from_slice(&1024u32.to_le_bytes()); // required_stack
        bytes[92..97].copy_from_slice(b"Test\0");
        bytes[128] = 0x00; // bx lr 的低半字
        bytes[129] = 0xbf;
        bytes[130] = 0x00;
        bytes[131] = 0xbf;
        bytes[132..136].copy_from_slice(&0u32.to_le_bytes()); // reloc record: offset
        bytes[136..138].copy_from_slice(&(D991NativeRelocationType::Abs32 as u16).to_le_bytes());
        bytes[138..140].copy_from_slice(&0u16.to_le_bytes()); // import_index
        bytes[140..144].copy_from_slice(&0u32.to_le_bytes()); // addend
        bytes[144..148].copy_from_slice(&7u32.to_le_bytes()); // import id
        let payload_crc = !crc32_update(0xffff_ffff, &bytes[128..148]);
        bytes[124..128].copy_from_slice(&payload_crc.to_le_bytes());
        bytes
    }

    /// reader 回调:从测试镜像按偏移读取。
    unsafe extern "C" fn read_image(
        context: *mut c_void,
        offset: u32,
        data: *mut u8,
        length: usize,
    ) -> bool {
        let image = &*(context as *const [u8; 160]);
        let offset = offset as usize;
        if offset > image.len() || length > image.len() - offset {
            return false;
        }
        ptr::copy_nonoverlapping(image.as_ptr().add(offset), data, length);
        true
    }

    fn make_reader(image: &[u8; 160]) -> D991NativePackageReader {
        D991NativePackageReader {
            context: image as *const [u8; 160] as *mut c_void,
            size: image.len() as u32,
            read: Some(read_image),
        }
    }

    fn blank_package() -> D991NativePackage {
        D991NativePackage {
            program_id: 0,
            target_mask: 0,
            abi: 0,
            text_offset: 0,
            text_length: 0,
            rodata_offset: 0,
            rodata_length: 0,
            data_offset: 0,
            data_length: 0,
            bss_size: 0,
            reloc_offset: 0,
            reloc_count: 0,
            import_offset: 0,
            import_count: 0,
            resource_offset: 0,
            resource_length: 0,
            entry_init: 0,
            entry_event: 0,
            entry_step: 0,
            entry_render: 0,
            entry_shutdown: 0,
            required_stack: 0,
            display_name: [0; D991_NATIVE_PACKAGE_NAME_CAPACITY],
            source_path: [0; D991_NATIVE_PACKAGE_SOURCE_PATH_CAPACITY],
        }
    }

    /// 合法头 + 完好载荷:metadata 与 open 都通过,字段解析一致。
    #[test]
    fn open_metadata_matches_open_on_valid_package() {
        let image = sample_package();
        let reader = make_reader(&image);
        let mut meta = blank_package();
        let mut full = blank_package();
        let status_meta = unsafe {
            d991_native_package_open_metadata(
                &mut meta,
                &reader,
                D991_NATIVE_TARGET_GD32F470,
            )
        };
        let status_full = unsafe {
            d991_native_package_open(&mut full, &reader, D991_NATIVE_TARGET_GD32F470)
        };
        assert_eq!(status_meta, D991NativePackageStatus::Ok);
        assert_eq!(status_full, D991NativePackageStatus::Ok);
        assert_eq!(meta.program_id, 0x4354_524c);
        assert_eq!(meta.abi, D991_NATIVE_ABI_VERSION);
        assert_eq!(meta.text_length, 4);
        assert_eq!(meta.reloc_count, 1);
        assert_eq!(meta.import_count, 1);
        assert_eq!(meta.required_stack, 1024);
    }

    /// 损坏载荷(字节码翻转 → CRC 不匹配):metadata 仍 OK,open 拒绝。
    /// CRC 的强制点在启动装载路径,不在扫描路径。
    #[test]
    fn open_metadata_accepts_broken_payload_open_rejects_crc() {
        let mut image = sample_package();
        image[129] ^= 0xff; // text 段内一个字节翻转
        let reader = make_reader(&image);
        let mut meta = blank_package();
        let mut full = blank_package();
        let status_meta = unsafe {
            d991_native_package_open_metadata(
                &mut meta,
                &reader,
                D991_NATIVE_TARGET_STM32F407,
            )
        };
        let status_full =
            unsafe { d991_native_package_open(&mut full, &reader, D991_NATIVE_TARGET_STM32F407) };
        assert_eq!(status_meta, D991NativePackageStatus::Ok);
        assert_eq!(status_full, D991NativePackageStatus::ErrorCrc);
    }

    /// 头部字段校验仍然生效:非法 magic 被 metadata 拒绝。
    #[test]
    fn open_metadata_rejects_bad_magic() {
        let mut image = sample_package();
        image[0] = b'X';
        let reader = make_reader(&image);
        let mut meta = blank_package();
        let status = unsafe {
            d991_native_package_open_metadata(
                &mut meta,
                &reader,
                D991_NATIVE_TARGET_GD32F470,
            )
        };
        assert_eq!(status, D991NativePackageStatus::ErrorMagic);
    }

    #[test]
    fn thumb_bl_encoding_golden() {
        // BL .+0x1000 → F001 F800(imm10 = 位移位 11..20 = 1)
        assert_eq!(encode(0x2000_0000, 0x1000, false), Some([0x01, 0xF0, 0x00, 0xF8]));
        // BL .-0x1000 → F7FF F800
        assert_eq!(encode(0x2000_0000, -0x1000, false), Some([0xFF, 0xF7, 0x00, 0xF8]));
        // BL .-4(经典向后调用)→ F7FF FFFE
        assert_eq!(encode(0x2000_0000, -4, false), Some([0xFF, 0xF7, 0xFE, 0xFF]));
        // B.W .+0x1000 → F001 B800
        assert_eq!(encode(0x2000_0000, 0x1000, true), Some([0x01, 0xF0, 0x00, 0xB8]));
        // B.W .-0x1000 → F7FF B800
        assert_eq!(encode(0x2000_0000, -0x1000, true), Some([0xFF, 0xF7, 0x00, 0xB8]));
        // 零位移:imm 全 0,call/jump 仅差 J1J2 基色。
        assert_eq!(encode(0x2000_0000, 0, false), Some([0x00, 0xF0, 0x00, 0xF8]));
        assert_eq!(encode(0x2000_0000, 0, true), Some([0x00, 0xF0, 0x00, 0xB8]));
    }

    #[test]
    fn thumb_branch_range_boundaries() {
        // ±16 MiB 边界:|disp| ≤ 16777216 且偶数才接受。
        assert!(encode(0x2000_0000, 16_777_214, false).is_some());
        assert!(encode(0x2000_0000, -16_777_216, false).is_some());
        assert!(encode(0x2000_0000, 16_777_216, false).is_none());
        assert!(encode(0x2000_0000, -16_777_218, false).is_none());
        // 奇数位移(未清 Thumb 位)拒绝。
        assert!(encode(0x2000_0000, 0x1001, false).is_none());
        assert!(encode(0x2000_0000, -3, true).is_none());
        // 零位移合法。
        assert!(encode(0x2000_0000, 0, true).is_some());
    }

    #[test]
    fn abs32_addend_wraps_like_c() {
        // C: (uint32_t)((uintptr_t)target + addend),addend 负值按
        // 目标指针宽度符号扩展后回绕。
        let target = 0x4000_1000usize;
        assert_eq!(target.wrapping_add(0x100usize) as u32, 0x4000_1100);
        assert_eq!(target.wrapping_add((-8i32) as usize) as u32, 0x4000_0ff8);
        assert_eq!(0usize.wrapping_add((-1i32) as usize) as u32, 0xffff_ffff);
    }

    #[test]
    fn crc32_update_known_vector() {
        // 标准向量:crc32("123456789") = 0xCBF43926(含终值取反)。
        let crc = crc32_update(0xffff_ffff, b"123456789");
        assert_eq!(!crc, 0xcbf4_3926);
    }

    #[test]
    fn valid_utf8_requires_nul_terminated() {
        let make = |bytes: &[u8]| {
            let mut name = [0 as c_char; D991_NATIVE_PACKAGE_NAME_CAPACITY];
            for (i, &b) in bytes.iter().enumerate() {
                name[i] = b as c_char;
            }
            name
        };
        assert!(valid_utf8(&make(b"Test")));
        // 31 字节 + NUL:恰好塞满。
        assert!(valid_utf8(&make(&[b'a'; 31])));
        // 32 字节无 NUL:拒绝。
        assert!(!valid_utf8(&make(&[b'a'; 32])));
        // 截断的多字节序列:拒绝。
        assert!(!valid_utf8(&make(&[0xe4, 0xb8])));
        // 越界续字节:拒绝。
        assert!(!valid_utf8(&make(&[0xe4, 0x00])));
        // 合法三字节中文"中"。
        assert!(valid_utf8(&make(&[0xe4, 0xb8, 0xad])));
        // 0xC0/0xF5 起始:拒绝。
        assert!(!valid_utf8(&make(&[0xc0, 0x80])));
        assert!(!valid_utf8(&make(&[0xf5, 0x80, 0x80, 0x80])));
    }
}

//! d991_program_package.c 直译:包头校验、CRC、UTF-8 名字解析。
#![allow(dead_code)]

use crate::types::*;
use core::ffi::c_char;
use core::ptr;

const PACKAGE_MAGIC: [u8; 8] = *b"D991PRG1";

fn get_u16(data: &[u8]) -> u16 {
    data[0] as u16 | ((data[1] as u16) << 8)
}

fn get_u32(data: &[u8]) -> u32 {
    data[0] as u32 | ((data[1] as u32) << 8) | ((data[2] as u32) << 16) | ((data[3] as u32) << 24)
}

fn range_valid(capacity: u32, offset: u32, length: u32) -> bool {
    offset <= capacity && length <= capacity - offset
}

unsafe fn read_at(
    reader: *const D991ProgramPackageReader,
    offset: u32,
    data: *mut u8,
    length: usize,
) -> bool {
    if reader.is_null() {
        return false;
    }
    let reader = &*reader;
    match reader.read {
        Some(read) => {
            !data.is_null()
                && length <= u32::MAX as usize
                && range_valid(reader.size, offset, length as u32)
                && read(reader.context, offset, data, length)
        }
        None => false,
    }
}

fn crc32_update(mut crc: u32, data: &[u8]) -> u32 {
    for &byte in data {
        crc ^= byte as u32;
        for _ in 0..8 {
            crc = (crc >> 1) ^ (0xedb8_8320 & (crc & 1).wrapping_neg());
        }
    }
    crc
}

unsafe fn validate_crc(
    reader: *const D991ProgramPackageReader,
    mut offset: u32,
    mut length: u32,
    expected: u32,
) -> D991ProgramPackageStatus {
    let mut buffer = [0u8; 256];
    let mut crc: u32 = 0xffff_ffff;
    while length != 0 {
        let chunk = length.min(buffer.len() as u32);
        if !read_at(reader, offset, buffer.as_mut_ptr(), chunk as usize) {
            return D991ProgramPackageStatus::ErrorIo;
        }
        crc = crc32_update(crc, &buffer[..chunk as usize]);
        offset += chunk;
        length -= chunk;
    }
    if !crc == expected {
        D991ProgramPackageStatus::Ok
    } else {
        D991ProgramPackageStatus::ErrorCrc
    }
}

fn utf8_valid(text: &[u8]) -> bool {
    let mut index = 0usize;
    while index < text.len() {
        let first = text[index];
        index += 1;
        if first < 0x80 {
            if first == 0 {
                return false;
            }
            continue;
        }
        if (0xc2..=0xdf).contains(&first) {
            if index >= text.len() {
                return false;
            }
            let second = text[index];
            index += 1;
            if second & 0xc0 != 0x80 {
                return false;
            }
            continue;
        }
        if (0xe0..=0xef).contains(&first) {
            if index + 1 >= text.len() {
                return false;
            }
            let second = text[index];
            let third = text[index + 1];
            index += 2;
            if second & 0xc0 != 0x80
                || third & 0xc0 != 0x80
                || (first == 0xe0 && second < 0xa0)
                || (first == 0xed && second >= 0xa0)
            {
                return false;
            }
            continue;
        }
        if (0xf0..=0xf4).contains(&first) {
            if index + 2 >= text.len() {
                return false;
            }
            let second = text[index];
            let third = text[index + 1];
            let fourth = text[index + 2];
            index += 3;
            if second & 0xc0 != 0x80
                || third & 0xc0 != 0x80
                || fourth & 0xc0 != 0x80
                || (first == 0xf0 && second < 0x90)
                || (first == 0xf4 && second >= 0x90)
            {
                return false;
            }
            continue;
        }
        return false;
    }
    true
}

unsafe fn package_open_internal(
    package: *mut D991ProgramPackage,
    reader: *const D991ProgramPackageReader,
    validate_checksum: bool,
) -> D991ProgramPackageStatus {
    let mut header = [0u8; D991_PROGRAM_PACKAGE_HEADER_SIZE];
    if package.is_null() || reader.is_null() {
        return D991ProgramPackageStatus::ErrorArgument;
    }
    let reader_ref = &*reader;
    if reader_ref.read.is_none()
        || reader_ref.size < D991_PROGRAM_PACKAGE_HEADER_SIZE as u32
        || reader_ref.size > D991_PROGRAM_PACKAGE_MAX_SIZE
    {
        return D991ProgramPackageStatus::ErrorArgument;
    }
    if !read_at(reader, 0, header.as_mut_ptr(), header.len()) {
        return D991ProgramPackageStatus::ErrorIo;
    }
    if header[..8] != PACKAGE_MAGIC {
        return D991ProgramPackageStatus::ErrorMagic;
    }
    if get_u16(&header[8..10]) != 1
        || get_u16(&header[10..12]) != D991_PROGRAM_PACKAGE_HEADER_SIZE as u16
    {
        return D991ProgramPackageStatus::ErrorFormat;
    }
    let declared_size = get_u32(&header[12..16]);
    if declared_size != reader_ref.size {
        return D991ProgramPackageStatus::ErrorBounds;
    }
    if get_u16(&header[20..22]) == 0 || get_u16(&header[20..22]) > D991_PROGRAM_VM_ABI {
        return D991ProgramPackageStatus::ErrorAbi;
    }
    if get_u16(&header[22..24]) & !D991_PROGRAM_PERMISSION_MASK != 0 {
        return D991ProgramPackageStatus::ErrorPermission;
    }
    if get_u32(&header[60..64]) != 0 {
        return D991ProgramPackageStatus::ErrorFormat;
    }
    if validate_checksum {
        let status = validate_crc(
            reader,
            D991_PROGRAM_PACKAGE_HEADER_SIZE as u32,
            declared_size - D991_PROGRAM_PACKAGE_HEADER_SIZE as u32,
            get_u32(&header[48..52]),
        );
        if status != D991ProgramPackageStatus::Ok {
            return status;
        }
    }
    let mut opened: D991ProgramPackage = core::mem::zeroed();
    opened.program_id = get_u32(&header[16..20]);
    opened.abi = get_u16(&header[20..22]);
    opened.permissions = get_u16(&header[22..24]);
    opened.code_offset = get_u32(&header[24..28]);
    opened.code_length = get_u32(&header[28..32]);
    let name_offset = get_u32(&header[32..36]);
    let name_length = get_u16(&header[36..38]) as usize;
    opened.resource_offset = get_u32(&header[40..44]);
    opened.resource_length = get_u32(&header[44..48]);
    opened.ram_size = get_u32(&header[52..56]);
    opened.stack_words = get_u16(&header[56..58]);
    opened.call_depth = get_u16(&header[58..60]);
    if opened.ram_size == 0 {
        opened.ram_size = D991_PROGRAM_DEFAULT_RAM_SIZE;
    }
    if opened.stack_words == 0 {
        opened.stack_words = D991_PROGRAM_DEFAULT_STACK_WORDS;
    }
    if opened.call_depth == 0 {
        opened.call_depth = D991_PROGRAM_DEFAULT_CALL_DEPTH;
    }
    if opened.ram_size < D991_PROGRAM_MIN_RAM_SIZE {
        return D991ProgramPackageStatus::ErrorFormat;
    }
    if opened.program_id == 0
        || opened.code_length == 0
        || !range_valid(declared_size, opened.code_offset, opened.code_length)
        || name_length == 0
        || name_length >= D991_PROGRAM_PACKAGE_NAME_CAPACITY
        || !range_valid(declared_size, name_offset, name_length as u32)
        || (opened.resource_offset == 0) != (opened.resource_length == 0)
        || (opened.resource_offset != 0
            && !range_valid(declared_size, opened.resource_offset, opened.resource_length))
    {
        return D991ProgramPackageStatus::ErrorBounds;
    }
    if !read_at(
        reader,
        name_offset,
        opened.display_name.as_mut_ptr() as *mut u8,
        name_length,
    ) {
        return D991ProgramPackageStatus::ErrorIo;
    }
    let name_bytes =
        core::slice::from_raw_parts(opened.display_name.as_ptr() as *const u8, name_length);
    if !utf8_valid(name_bytes) {
        return D991ProgramPackageStatus::ErrorUtf8;
    }
    opened.display_name[name_length] = 0;
    *package = opened;
    D991ProgramPackageStatus::Ok
}

/// `d991_program_package_open`
#[no_mangle]
pub unsafe extern "C" fn d991_program_package_open(
    package: *mut D991ProgramPackage,
    reader: *const D991ProgramPackageReader,
) -> D991ProgramPackageStatus {
    package_open_internal(package, reader, true)
}

/// `d991_program_package_open_metadata`
#[no_mangle]
pub unsafe extern "C" fn d991_program_package_open_metadata(
    package: *mut D991ProgramPackage,
    reader: *const D991ProgramPackageReader,
) -> D991ProgramPackageStatus {
    package_open_internal(package, reader, false)
}

/// `d991_program_package_status_text`
#[no_mangle]
pub extern "C" fn d991_program_package_status_text(
    status: D991ProgramPackageStatus,
) -> *const c_char {
    const TEXT: [&[u8]; 10] = [
        "OK\0".as_bytes(),
        "\u{53c2}\u{6570}\u{9519}\u{8bef}\u{0}".as_bytes(),
        "\u{7a0b}\u{5e8f}\u{8bfb}\u{53d6}\u{9519}\u{8bef}\u{0}".as_bytes(),
        "\u{7a0b}\u{5e8f}\u{6807}\u{8bc6}\u{9519}\u{8bef}\u{0}".as_bytes(),
        "\u{7a0b}\u{5e8f}\u{683c}\u{5f0f}\u{9519}\u{8bef}\u{0}".as_bytes(),
        "\u{7a0b}\u{5e8f}\u{6821}\u{9a8c}\u{5931}\u{8d25}\u{0}".as_bytes(),
        "\u{7a0b}\u{5e8f}\u{8303}\u{56f4}\u{9519}\u{8bef}\u{0}".as_bytes(),
        "\u{865a}\u{62df}\u{673a}\u{7248}\u{672c}\u{4e0d}\u{517c}\u{5bb9}\u{0}".as_bytes(),
        "\u{7a0b}\u{5e8f}\u{6743}\u{9650}\u{975e}\u{6cd5}\u{0}".as_bytes(),
        "\u{7a0b}\u{5e8f}\u{540d}\u{79f0}\u{7f16}\u{7801}\u{9519}\u{8bef}\u{0}".as_bytes(),
    ];
    let index = status as u32 as usize;
    if index < TEXT.len() {
        TEXT[index].as_ptr() as *const c_char
    } else {
        "\u{672a}\u{77e5}\u{7a0b}\u{5e8f}\u{9519}\u{8bef}\u{0}".as_ptr() as *const c_char
    }
}

// 避免 unused 警告(ptr 仅在 debugfmt 路径使用)。
#[allow(unused_imports)]
use ptr as _ptr_keepalive;

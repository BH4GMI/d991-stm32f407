//! d991_program_registry.c 直译:扩展程序注册表(去重、满时驱逐视频条目、
//! 按显示名插入排序)。注册表存储区由调用方(d991_program_loader.c)持有,
//! 本模块只操作调用方传入的 `d991_program_registry_t`/存储切片。
#![allow(dead_code)]

use crate::types::{D991ProgramPackage, D991ProgramRegistry, D991_PROGRAM_PACKAGE_NAME_CAPACITY};
use core::cmp::Ordering;
use core::ptr;

/// VID0 视频资源共享同一 program ID,绝不能挤占固定槽位中的可执行扩展。
pub const D991_PROGRAM_REGISTRY_VIDEO_ID: u32 = 0x5649_4430;

/// C `strcmp` 语义:按无符号字节比较,在首个差异或 NUL 处停止。
/// 包名由 package open 保证 NUL 结尾(name_length < 容量),与 C 相同假设。
fn strcmp_c(
    left: &[u8; D991_PROGRAM_PACKAGE_NAME_CAPACITY],
    right: &[u8; D991_PROGRAM_PACKAGE_NAME_CAPACITY],
) -> Ordering {
    let mut index = 0usize;
    loop {
        let a = left[index];
        let b = right[index];
        if a != b {
            return a.cmp(&b);
        }
        if a == 0 {
            return Ordering::Equal;
        }
        index += 1;
    }
}

/// `d991_program_registry_init`
#[no_mangle]
pub unsafe extern "C" fn d991_program_registry_init(
    registry: *mut D991ProgramRegistry,
    storage: *mut D991ProgramPackage,
    capacity: usize,
) -> bool {
    if registry.is_null() || storage.is_null() || capacity == 0 {
        return false;
    }
    let registry = &mut *registry;
    registry.program = storage;
    registry.capacity = capacity;
    registry.count = 0;
    registry.rejected = 0;
    ptr::write_bytes(storage, 0, capacity);
    true
}

/// `d991_program_registry_clear`
#[no_mangle]
pub unsafe extern "C" fn d991_program_registry_clear(registry: *mut D991ProgramRegistry) {
    if registry.is_null() {
        return;
    }
    let registry = &mut *registry;
    if !registry.program.is_null() {
        ptr::write_bytes(registry.program, 0, registry.capacity);
    }
    registry.count = 0;
    registry.rejected = 0;
}

/// `d991_program_registry_add`
#[no_mangle]
pub unsafe extern "C" fn d991_program_registry_add(
    registry: *mut D991ProgramRegistry,
    package: *const D991ProgramPackage,
) -> bool {
    if registry.is_null() || package.is_null() {
        return false;
    }
    let registry = &mut *registry;
    if registry.program.is_null() {
        return false;
    }
    let package = &*package;
    if package.program_id == 0 {
        return false;
    }
    // 同 program_id 拒绝,但 VID0 视频包共享同一 ID、允许多份。
    for index in 0..registry.count {
        if (*registry.program.add(index)).program_id == package.program_id
            && package.program_id != D991_PROGRAM_REGISTRY_VIDEO_ID
        {
            registry.rejected += 1;
            return false;
        }
    }
    if registry.count >= registry.capacity {
        if package.program_id == D991_PROGRAM_REGISTRY_VIDEO_ID {
            registry.rejected += 1;
            return false;
        }
        // 满时只从尾部驱逐视频条目,CONTROL 等扩展在存放大量视频的卡上
        // 仍然可达。
        for index in (0..registry.capacity).rev() {
            if (*registry.program.add(index)).program_id == D991_PROGRAM_REGISTRY_VIDEO_ID {
                *registry.program.add(index) = *package;
                return true;
            }
        }
        registry.rejected += 1;
        return false;
    }
    *registry.program.add(registry.count) = *package;
    registry.count += 1;
    true
}

/// `d991_program_registry_sort`(插入排序:显示名字典序,同名字按
/// program_id 升序)
#[no_mangle]
pub unsafe extern "C" fn d991_program_registry_sort(registry: *mut D991ProgramRegistry) {
    if registry.is_null() {
        return;
    }
    let registry = &mut *registry;
    for index in 1..registry.count {
        let value = *registry.program.add(index);
        let mut position = index;
        while position != 0 {
            let previous = &*registry.program.add(position - 1);
            let order = strcmp_c(
                &value.display_name.map(|c| c as u8),
                &previous.display_name.map(|c| c as u8),
            );
            if order == Ordering::Greater
                || (order == Ordering::Equal && value.program_id >= previous.program_id)
            {
                break;
            }
            *registry.program.add(position) = *previous;
            position -= 1;
        }
        *registry.program.add(position) = value;
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn package(id: u32, name: &str) -> D991ProgramPackage {
        let mut package: D991ProgramPackage = unsafe { core::mem::zeroed() };
        package.program_id = id;
        for (index, byte) in name.bytes().enumerate() {
            package.display_name[index] = byte as _;
        }
        package
    }

    #[test]
    fn dedup_video_eviction_sort() {
        let mut storage: [D991ProgramPackage; 3] = unsafe { core::mem::zeroed() };
        let mut registry: D991ProgramRegistry = unsafe { core::mem::zeroed() };
        unsafe {
            assert!(d991_program_registry_init(&mut registry, storage.as_mut_ptr(), 3));
            assert!(!d991_program_registry_init(
                &mut registry,
                storage.as_mut_ptr(),
                0
            ));
            assert!(d991_program_registry_add(&mut registry, &package(0x1001, "工具")));
            assert!(!d991_program_registry_add(&mut registry, &package(0x1001, "工具")));
            assert_eq!(registry.count, 1);
            assert_eq!(registry.rejected, 1);
            assert!(!d991_program_registry_add(&mut registry, &package(0, "x")));

            // VID0 可多份。
            assert!(d991_program_registry_add(&mut registry, &package(
                D991_PROGRAM_REGISTRY_VIDEO_ID, "视频A"
            )));
            assert!(d991_program_registry_add(&mut registry, &package(
                D991_PROGRAM_REGISTRY_VIDEO_ID, "视频B"
            )));
            assert_eq!(registry.count, 3);

            // 满时视频被拒。
            assert!(!d991_program_registry_add(&mut registry, &package(
                D991_PROGRAM_REGISTRY_VIDEO_ID, "视频C"
            )));
            assert_eq!(registry.rejected, 2);

            // 满时非视频驱逐尾部视频(先 视频B、再 视频A),随后无视频
            // 可驱逐时拒绝。
            assert!(d991_program_registry_add(&mut registry, &package(0x1002, "Alpha")));
            assert_eq!(registry.count, 3);
            assert!(d991_program_registry_add(&mut registry, &package(0x1003, "Beta")));
            assert_eq!(registry.count, 3);
            assert!(!d991_program_registry_add(&mut registry, &package(0x1004, "Zeta")));
            assert_eq!(registry.rejected, 3);
            assert!(!d991_program_registry_add(&mut registry, &package(
                D991_PROGRAM_REGISTRY_VIDEO_ID, "视频C"
            )));
            assert_eq!(registry.rejected, 4);

            d991_program_registry_sort(&mut registry);
            let ids: Vec<u32> = (0..registry.count)
                .map(|i| (*registry.program.add(i)).program_id)
                .collect();
            assert_eq!(ids, [0x1002, 0x1003, 0x1001]);
        }
    }
}

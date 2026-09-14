//! d991_input_queue.c 直译:单生产者(键盘任务)/单消费者(Legacy 任务)
//! 无锁环形队列。单调递增的 head/tail 索引免去共享计数字段,生产者与消费
//! 者在 UI/VM 持有应用互斥量期间互不竞争。
//!
//! 内存序说明:C 侧 `volatile` 只提供编译器访问顺序约束(单核 M4 上足够)。
//! Rust 侧用同宽度的 `AtomicU16`/`AtomicU32` 直译:索引的装载用 Relaxed、
//! 发布(写 head/tail)用 Release、消费侧读对方索引用 Acquire——比 C 的
//! volatile 严格相等或更强(把 C 注释里"payload 复制完成后再发布"的意图
//! 形式化),在单核 M4 上生成的仍是普通 ldrh/strh,不引入任何栅栏指令,
//! 字段宽度与偏移和 C 头文件完全一致。
#![allow(dead_code)]

use core::ptr;
use core::sync::atomic::{AtomicU16, AtomicU32, Ordering};

pub const D991_INPUT_QUEUE_CAPACITY: u32 = 64;

/// `d991_native_input_event_t`(d991_native_api.h)
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct D991NativeInputEvent {
    pub code: u32,
    pub timestamp_ms: u32,
}

/// `d991_input_queue_t`
#[repr(C)]
pub struct D991InputQueue {
    pub items: [D991NativeInputEvent; D991_INPUT_QUEUE_CAPACITY as usize],
    pub head: AtomicU16,
    pub tail: AtomicU16,
    pub dropped: AtomicU32,
}

/// `d991_input_queue_init`
#[no_mangle]
pub unsafe extern "C" fn d991_input_queue_init(queue: *mut D991InputQueue) {
    if !queue.is_null() {
        ptr::write_bytes(queue, 0, 1);
    }
}

/// `d991_input_queue_push`
#[no_mangle]
pub unsafe extern "C" fn d991_input_queue_push(
    queue: *mut D991InputQueue,
    event: *const D991NativeInputEvent,
) -> bool {
    if queue.is_null() || event.is_null() {
        return false;
    }
    let queue = &mut *queue;
    let head = queue.head.load(Ordering::Relaxed);
    let tail = queue.tail.load(Ordering::Relaxed);
    if (head.wrapping_sub(tail) as u32) >= D991_INPUT_QUEUE_CAPACITY {
        queue.dropped.fetch_add(1, Ordering::Relaxed);
        return false;
    }
    queue.items[(head as u32 % D991_INPUT_QUEUE_CAPACITY) as usize] = *event;
    // Publish the item only after its full payload has been copied.
    queue.head.store(head.wrapping_add(1), Ordering::Release);
    true
}

/// `d991_input_queue_pop`
#[no_mangle]
pub unsafe extern "C" fn d991_input_queue_pop(
    queue: *mut D991InputQueue,
    event: *mut D991NativeInputEvent,
) -> bool {
    if queue.is_null() || event.is_null() {
        return false;
    }
    let queue = &*queue;
    let tail = queue.tail.load(Ordering::Relaxed);
    let head = queue.head.load(Ordering::Acquire);
    if tail == head {
        return false;
    }
    *event = queue.items[(tail as u32 % D991_INPUT_QUEUE_CAPACITY) as usize];
    queue.tail.store(tail.wrapping_add(1), Ordering::Release);
    true
}

/// `d991_input_queue_count`
#[no_mangle]
pub unsafe extern "C" fn d991_input_queue_count(queue: *const D991InputQueue) -> usize {
    if queue.is_null() {
        return 0;
    }
    let queue = &*queue;
    queue
        .head
        .load(Ordering::Relaxed)
        .wrapping_sub(queue.tail.load(Ordering::Relaxed)) as usize
}

/// `d991_input_queue_dropped`
#[no_mangle]
pub unsafe extern "C" fn d991_input_queue_dropped(queue: *const D991InputQueue) -> u32 {
    if queue.is_null() {
        return 0;
    }
    (*queue).dropped.load(Ordering::Relaxed)
}

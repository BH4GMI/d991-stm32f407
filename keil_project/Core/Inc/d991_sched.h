#ifndef D991_SCHED_H
#define D991_SCHED_H

#include <stdbool.h>
#include <stdint.h>

/*
 * 单上下文主循环(2026-11,替代 FreeRTOS)。
 *
 * 实现全部在 Rust crate `d991-sched`:节拍策略、主循环、主栈水位、诊断快照与
 * 临界区都在那边,C 侧只剩这个契约头文件与三类调用点:
 *   - `main()` 注册四个步骤回调后调用 `d991_sched_run()`(永不返回);
 *   - `SysTick_Handler` 执行 `HAL_IncTick(); d991_sched_tick();`
 *   - 需要防 SysTick 抢占的短序列用 `d991_sched_enter/exit_critical()`。
 */

/* 主循环体:每次循环都跑(按键消费、界面状态机、开机阶段推进)。 */
void d991_sched_set_legacy(void (*step)(void *context), void *context);
/* 1 kHz 中断里跑:键盘与连发。返回 true 请求前台立即处理。 */
void d991_sched_set_input(bool (*step)(void *context), void *context);
void d991_sched_set_display(void (*step)(void *context), void *context);
void d991_sched_set_storage(void (*step)(void *context), void *context);
/* 前台给出距下一项工作还有多少毫秒。输入可以提前结束等待。 */
void d991_sched_set_idle_delay(uint32_t (*delay)(uint32_t now_ms));

/* SysTick 中断体:1 kHz 节拍。调用前 HAL_IncTick() 必须已经执行。 */
void d991_sched_tick(void);

/* 提交或送键后请求 Native 在下一轮立即步进。无扩展时不轮询。 */
void d991_sched_wake_native(void);

/* 主循环入口,永不返回。 */
void d991_sched_run(void);

/* 记录主栈水位:在 main() 最早期调用一次。 */
void d991_sched_stack_guard_init(void);

typedef struct {
    uint32_t tick_count;
    uint32_t stack_free_words;
    uint32_t stack_reserved_words;
    uint32_t stack_used_words;
    uint32_t loop_iterations;
    uint32_t reserved;
    bool scheduler_started;
} d991_sched_diagnostics_t;

extern d991_sched_diagnostics_t d991_sched_diagnostics_snapshot;
bool d991_sched_get_diagnostics(d991_sched_diagnostics_t *diagnostics);

/* 主栈用尽时置 1(等价于旧 RTOS 栈溢出标志),`_task` 恒为 "main"。 */
extern volatile uint32_t d991_debug_stack_overflow;
extern volatile char d991_debug_stack_overflow_task[12];

/* 关中断的短临界区:保护被 SysTick 共享的连发状态。 */
uint32_t d991_sched_enter_critical(void);
void d991_sched_exit_critical(uint32_t state);

#endif

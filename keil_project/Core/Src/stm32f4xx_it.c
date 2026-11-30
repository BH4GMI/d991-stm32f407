#include "stm32f4xx_it.h"
#include "stm32f4xx_hal.h"
#include "d991_sched.h"

void NMI_Handler(void) { }

void HardFault_Handler(void)
{
    for (;;) {
    }
}

void MemManage_Handler(void)
{
    for (;;) {
    }
}

void BusFault_Handler(void)
{
    for (;;) {
    }
}

void UsageFault_Handler(void)
{
    for (;;) {
    }
}

void DebugMon_Handler(void) { }

/* 1 kHz 节拍。`HAL_IncTick()` 供 HAL 超时与 `stm32_board_millis()` 使用;
 * 之后是 Rust 侧 `d991_sched_tick()`,它只做键盘矩阵扫描与方向键连发,
 * 事件写进无锁输入环,界面状态一律留给主循环消费。 */
void SysTick_Handler(void)
{
    HAL_IncTick();
    d991_sched_tick();
}

/* FreeRTOS 退出后内核不再提供这两个异常入口。SVC 永不被调用(PendSV 同理),
 * 保留显式处理函数以免取到启动文件里的弱默认死循环。 */
void SVC_Handler(void) { }
void PendSV_Handler(void) { }

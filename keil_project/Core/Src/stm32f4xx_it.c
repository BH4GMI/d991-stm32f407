#include "stm32f4xx_it.h"
#include "stm32f4xx_hal.h"
#if D991_ENABLE_RTOS
#include "FreeRTOS.h"
#include "task.h"
#endif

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

void SysTick_Handler(void)
{
    HAL_IncTick();
#if D991_ENABLE_RTOS
    /* HAL delays are used before the scheduler starts. Forward the tick to
     * FreeRTOS only after its task state has been initialized. */
    if (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED) {
        xPortSysTickHandler();
    }
#endif
}

#ifndef STM32F4XX_IT_H
#define STM32F4XX_IT_H

#include "main.h"

void NMI_Handler(void);
void HardFault_Handler(void);
void MemManage_Handler(void);
void BusFault_Handler(void);
void UsageFault_Handler(void);
void SVC_Handler(void);
void DebugMon_Handler(void);
void PendSV_Handler(void);
void SysTick_Handler(void);
#if D991_ENABLE_RTOS
void xPortSysTickHandler(void);
#endif

#endif

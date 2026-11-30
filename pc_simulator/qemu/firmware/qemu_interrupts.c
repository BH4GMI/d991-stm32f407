#include "qemu_console.h"

#include "stm32f4xx.h"
#ifdef D991_QEMU_BOARD
#include "qemu_trace.h"
#include "stm32f4xx_hal.h"
#endif

#include "d991_sched.h"
#include <stdio.h>


static void fault_report(const char *kind, const uint32_t *frame, uint32_t exc_return)
{
    char details[256];
    if (frame != NULL) {
        (void)snprintf(details, sizeof(details),
            "exc_return=%08lx,r0=%08lx,r1=%08lx,r2=%08lx,r3=%08lx,r12=%08lx,lr=%08lx,pc=%08lx,xpsr=%08lx,cfsr=%08lx,hfsr=%08lx,mmfar=%08lx,bfar=%08lx",
            (unsigned long)exc_return, (unsigned long)frame[0], (unsigned long)frame[1],
            (unsigned long)frame[2], (unsigned long)frame[3], (unsigned long)frame[4],
            (unsigned long)frame[5], (unsigned long)frame[6], (unsigned long)frame[7],
            (unsigned long)SCB->CFSR, (unsigned long)SCB->HFSR,
            (unsigned long)SCB->MMFAR, (unsigned long)SCB->BFAR);
    } else {
        (void)snprintf(details, sizeof(details),
            "exc_return=%08lx,cfsr=%08lx,hfsr=%08lx,mmfar=%08lx,bfar=%08lx",
            (unsigned long)exc_return, (unsigned long)SCB->CFSR,
            (unsigned long)SCB->HFSR, (unsigned long)SCB->MMFAR,
            (unsigned long)SCB->BFAR);
    }
    __disable_irq();
    qemu_console_write("\n");
#ifdef D991_QEMU_BOARD
    d991_qemu_log_last_input();
#endif
    qemu_console_log("FATAL", "exception", kind, details);
    for (;;) __WFI();
}

void qemu_fault_dispatch(uint32_t *frame, uint32_t exc_return, uint32_t kind)
{
    static const char *const names[] = {"hardfault", "memmanage", "busfault", "usagefault"};
    fault_report(kind < 4u ? names[kind] : "fault", frame, exc_return);
}

#define FAULT_WRAPPER(name, number) \
    __attribute__((naked)) void name(void) { \
        __asm volatile( \
            "tst lr, #4\n" \
            "ite eq\n" \
            "mrseq r0, msp\n" \
            "mrsne r0, psp\n" \
            "mov r1, lr\n" \
            "movs r2, %0\n" \
            "b qemu_fault_dispatch\n" :: "I"(number)); \
    }

FAULT_WRAPPER(HardFault_Handler, 0)
FAULT_WRAPPER(MemManage_Handler, 1)
FAULT_WRAPPER(BusFault_Handler, 2)
FAULT_WRAPPER(UsageFault_Handler, 3)

void NMI_Handler(void) { fault_report("nmi", NULL, 0u); }
void DebugMon_Handler(void) { }

/* 1 kHz 节拍:与实机一致,HAL tick 之后交给 Rust 的调度器做键盘扫描。 */
void SysTick_Handler(void)
{
#ifdef D991_QEMU_BOARD
    HAL_IncTick();
#endif
    d991_sched_tick();
}
#include "qemu_console.h"

#include "stm32f4xx.h"

#include <stdio.h>
#include <string.h>

/* QEMU's STM32F405 SoC wires the first chardev to USART1. */
#define QEMU_USART USART1
#define QEMU_USART_CLOCK_HZ 16000000u
#define QEMU_USART_BAUD 115200u

static uint32_t dropped_rx;
static uint32_t log_sequence;
static uint8_t configured_log_level = 2u;

#ifdef D991_QEMU_BOARD
/* UART0 of the MPS2 AN386, exposed as the first QEMU serial device. */
#define MPS2_UART ((volatile uint32_t *)0x40004000u)
enum { UART_DATA, UART_STATE, UART_CTRL, UART_IRQ, UART_BAUDDIV };

void qemu_console_init(void)
{
    MPS2_UART[UART_BAUDDIV] = SystemCoreClock / QEMU_USART_BAUD;
    MPS2_UART[UART_CTRL] = 3u;
}

bool qemu_console_read_byte(uint8_t *value)
{
    if (value == NULL || (MPS2_UART[UART_STATE] & 2u) == 0u) return false;
    *value = (uint8_t)MPS2_UART[UART_DATA];
    return true;
}

void qemu_console_write_bytes(const uint8_t *data, size_t size)
{
    if (data == NULL) return;
    for (size_t index = 0u; index < size; ++index) {
        while ((MPS2_UART[UART_STATE] & 1u) != 0u) { }
        MPS2_UART[UART_DATA] = data[index];
    }
}
#else
void qemu_console_init(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_USART1EN;
    (void)RCC->APB2ENR;
    QEMU_USART->BRR = (QEMU_USART_CLOCK_HZ + QEMU_USART_BAUD / 2u) / QEMU_USART_BAUD;
    QEMU_USART->CR1 = USART_CR1_UE | USART_CR1_TE | USART_CR1_RE;
}

bool qemu_console_read_byte(uint8_t *value)
{
    uint32_t status;
    if (value == NULL) return false;
    status = QEMU_USART->SR;
    if ((status & (USART_SR_ORE | USART_SR_NE | USART_SR_FE | USART_SR_PE)) != 0u) {
        (void)QEMU_USART->DR;
        ++dropped_rx;
        return false;
    }
    if ((status & USART_SR_RXNE) == 0u) return false;
    *value = (uint8_t)QEMU_USART->DR;
    return true;
}

void qemu_console_write_bytes(const uint8_t *data, size_t size)
{
    size_t index;
    if (data == NULL) return;
    for (index = 0u; index < size; ++index) {
        while ((QEMU_USART->SR & USART_SR_TXE) == 0u) { }
        QEMU_USART->DR = data[index];
    }
    while ((QEMU_USART->SR & USART_SR_TC) == 0u) { }
}
#endif

void qemu_console_write(const char *text)
{
    if (text != NULL) qemu_console_write_bytes((const uint8_t *)text, strlen(text));
}

void qemu_console_log(const char *level, const char *task,
                      const char *event, const char *details)
{
    char line[256];
    uint8_t severity = 4u;
    if (level != NULL && (strcmp(level, "FATAL") == 0 || strcmp(level, "ERROR") == 0)) severity = 0u;
    else if (level != NULL && strcmp(level, "WARN") == 0) severity = 1u;
    else if (level == NULL || strcmp(level, "INFO") == 0) severity = 2u;
    else if (level != NULL && strcmp(level, "DEBUG") == 0) severity = 3u;
    if (severity > configured_log_level) return;
    int length = snprintf(line, sizeof(line), "D991|1|LOG|%lu|%s|%s|%s|%s\n",
                          (unsigned long)++log_sequence,
                          level == NULL ? "INFO" : level,
                          task == NULL ? "boot" : task,
                          event == NULL ? "event" : event,
                          details == NULL ? "" : details);
    if (length > 0) {
        size_t size = (size_t)length < sizeof(line) ? (size_t)length : sizeof(line) - 1u;
        qemu_console_write_bytes((const uint8_t *)line, size);
    }
}

void qemu_console_set_log_level(uint8_t level)
{
    configured_log_level = level > 4u ? 4u : level;
}

uint32_t qemu_console_dropped_rx(void)
{
    return dropped_rx;
}

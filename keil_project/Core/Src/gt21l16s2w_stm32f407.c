#include "gt21l16s2w_stm32f407.h"

static bool exchange(void *context, const uint8_t *transmit,
                     uint8_t *receive, size_t length)
{
    gt21l16s2w_stm32f407_t *hardware = context;
    if (hardware == NULL || hardware->spi == NULL || transmit == NULL ||
        receive == NULL || length > UINT16_MAX) {
        return false;
    }
    return HAL_SPI_TransmitReceive(hardware->spi, (uint8_t *)transmit, receive,
                                   (uint16_t)length, hardware->timeout_ms) == HAL_OK;
}

static void select_chip(void *context, bool selected)
{
    gt21l16s2w_stm32f407_t *hardware = context;
    HAL_GPIO_WritePin(hardware->cs_port, hardware->cs_pin,
                      selected ? GPIO_PIN_RESET : GPIO_PIN_SET);
}

static void delay_us(void *context, uint32_t microseconds)
{
    (void)context;
    if (microseconds != 0u) {
        HAL_Delay((microseconds + 999u) / 1000u);
    }
}

void gt21l16s2w_stm32f407_make_bus(gt21l16s2w_bus_t *bus,
                                    gt21l16s2w_stm32f407_t *hardware)
{
    if (bus == NULL || hardware == NULL) {
        return;
    }
    bus->context = hardware;
    bus->exchange = exchange;
    bus->select = select_chip;
    bus->delay_us = delay_us;
}

#include "calculator_storage_stm32f407.h"

static bool stm32_read(void *context, uint16_t address, uint8_t *data, uint16_t length)
{
    calculator_storage_stm32f407_t *hardware = context;
    return hardware != NULL && hardware->i2c != NULL &&
           HAL_I2C_Mem_Read(hardware->i2c, hardware->device_address, address,
                            I2C_MEMADD_SIZE_16BIT, data, length,
                            hardware->timeout_ms) == HAL_OK;
}

static bool stm32_write(void *context, uint16_t address, const uint8_t *data, uint16_t length)
{
    calculator_storage_stm32f407_t *hardware = context;
    return hardware != NULL && hardware->i2c != NULL &&
           HAL_I2C_Mem_Write(hardware->i2c, hardware->device_address, address,
                             I2C_MEMADD_SIZE_16BIT, (uint8_t *)data, length,
                             hardware->timeout_ms) == HAL_OK;
}

static void stm32_delay(void *context, uint32_t milliseconds)
{
    (void)context;
    HAL_Delay(milliseconds);
}

void calculator_storage_stm32f407_make_24cxx(calculator_24cxx_t *eeprom,
                                              calculator_storage_stm32f407_t *hardware,
                                              uint16_t capacity_bytes,
                                              uint8_t page_size)
{
    if (eeprom == NULL) return;
    eeprom->context = hardware;
    eeprom->capacity_bytes = capacity_bytes;
    eeprom->page_size = page_size;
    eeprom->write_cycle_ms = 5u;
    eeprom->read = stm32_read;
    eeprom->write = stm32_write;
    eeprom->delay = stm32_delay;
}

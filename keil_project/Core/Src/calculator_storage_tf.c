#include "calculator_storage_tf.h"

#include "ff.h"

#include <stddef.h>
#include <string.h>

static bool tf_read(void *context, uint16_t address, uint8_t *data,
                    uint16_t length)
{
    calculator_storage_tf_t *hardware = context;
    FIL file;
    UINT read_count = 0u;
    FRESULT result;

    if (hardware == NULL || hardware->path == NULL || data == NULL ||
        (uint32_t)address + length > hardware->capacity_bytes) return false;

    result = f_open(&file, hardware->path, FA_READ);
    if (result == FR_NO_FILE) {
        /* Blank EEPROM: a missing file reads as zeros. */
        memset(data, 0, length);
        return true;
    }
    if (result != FR_OK) return false;
    result = f_lseek(&file, address);
    if (result == FR_OK) result = f_read(&file, data, length, &read_count);
    (void)f_close(&file);
    return result == FR_OK && read_count == length;
}

static bool tf_write(void *context, uint16_t address, const uint8_t *data,
                     uint16_t length)
{
    calculator_storage_tf_t *hardware = context;
    FIL file;
    UINT written = 0u;
    FRESULT result;

    if (hardware == NULL || hardware->path == NULL || data == NULL ||
        (uint32_t)address + length > hardware->capacity_bytes) return false;

    /* Directory creation belongs only to the write path. Startup extension
     * scanning remains strictly read-only and therefore cannot alter FAT. */
    result = f_open(&file, hardware->path, FA_OPEN_ALWAYS | FA_WRITE);
    if (result == FR_NO_PATH) {
        FRESULT directory_result = f_mkdir(CALCULATOR_STORAGE_TF_DIRECTORY);
        if (directory_result != FR_OK && directory_result != FR_EXIST) {
            return false;
        }
        result = f_open(&file, hardware->path, FA_OPEN_ALWAYS | FA_WRITE);
    }
    if (result != FR_OK) return false;
    result = f_lseek(&file, address);
    if (result == FR_OK) result = f_write(&file, data, length, &written);
    if (result == FR_OK) result = f_sync(&file);
    (void)f_close(&file);
    return result == FR_OK && written == length;
}

static void tf_delay(void *context, uint32_t milliseconds)
{
    (void)context;
    (void)milliseconds;
}

void calculator_storage_tf_make_24cxx(calculator_24cxx_t *eeprom,
                                      calculator_storage_tf_t *hardware)
{
    if (eeprom == NULL) return;
    eeprom->context = hardware;
    eeprom->capacity_bytes = hardware != NULL ? hardware->capacity_bytes : 0u;
    eeprom->page_size = hardware != NULL ? hardware->page_size : 0u;
    eeprom->write_cycle_ms = 0u;
    eeprom->read = tf_read;
    eeprom->write = tf_write;
    eeprom->delay = tf_delay;
}

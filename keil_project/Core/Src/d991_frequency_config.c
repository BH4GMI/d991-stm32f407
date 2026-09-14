#include "d991_frequency_config.h"

#include "ff.h"

#include <stdio.h>
#include <string.h>

static bool valid_frequency(uint32_t mhz)
{
    return mhz == D991_FREQUENCY_MIN_MHZ ||
           (mhz >= 48u && mhz <= D991_FREQUENCY_MAX_MHZ);
}

static bool parse_value(const char *text, size_t length, uint32_t *mhz)
{
    uint32_t value = 0u;
    size_t index;

    if (text == NULL || mhz == NULL || length == 0u) return false;
    for (index = 0u; index < length; ++index) {
        if (text[index] < '0' || text[index] > '9') return false;
        value = value * 10u + (uint32_t)(text[index] - '0');
        if (value > D991_FREQUENCY_MAX_MHZ) return false;
    }
    if (!valid_frequency(value)) return false;
    *mhz = value;
    return true;
}

static bool parse_named_line(const char *line, size_t length,
                             const char *name, uint32_t *mhz)
{
    size_t name_length;
    if (line == NULL || name == NULL || mhz == NULL) return false;
    name_length = strlen(name);
    if (length <= name_length + 1u ||
        memcmp(line, name, name_length) != 0 ||
        line[name_length] != '=') return false;
    return parse_value(line + name_length + 1u,
                       length - name_length - 1u, mhz);
}

static bool parse_config(const char *buffer, size_t length,
                         uint32_t *idle_mhz, uint32_t *compute_mhz)
{
    size_t position = 0u;
    bool idle_seen = false;
    bool compute_seen = false;

    if (buffer == NULL || idle_mhz == NULL || compute_mhz == NULL) {
        return false;
    }

    /* Files written by older firmware contain one decimal value. */
    if (memchr(buffer, '=', length) == NULL) {
        size_t line_length = 0u;
        uint32_t legacy_idle;
        while (line_length < length && buffer[line_length] != '\r' &&
               buffer[line_length] != '\n') {
            ++line_length;
        }
        if (!parse_value(buffer, line_length, &legacy_idle)) return false;
        for (position = line_length; position < length; ++position) {
            if (buffer[position] != '\r' && buffer[position] != '\n' &&
                buffer[position] != ' ' && buffer[position] != '\t') {
                return false;
            }
        }
        *idle_mhz = legacy_idle;
        *compute_mhz = 160u;
        return true;
    }

    while (position < length) {
        size_t start;
        size_t line_length;
        uint32_t value;
        while (position < length && (buffer[position] == '\r' ||
                                     buffer[position] == '\n' ||
                                     buffer[position] == ' ' ||
                                     buffer[position] == '\t')) {
            ++position;
        }
        start = position;
        while (position < length && buffer[position] != '\r' &&
               buffer[position] != '\n') {
            ++position;
        }
        line_length = position - start;
        if (line_length == 0u) continue;
        if (parse_named_line(buffer + start, line_length, "idle", &value)) {
            *idle_mhz = value;
            idle_seen = true;
        } else if (parse_named_line(buffer + start, line_length, "compute",
                                     &value)) {
            *compute_mhz = value;
            compute_seen = true;
        } else {
            return false;
        }
    }
    return idle_seen && compute_seen && valid_frequency(*idle_mhz) &&
           valid_frequency(*compute_mhz);
}

bool d991_frequency_config_load(uint32_t *idle_mhz, uint32_t *compute_mhz)
{
    FIL file;
    UINT read_count = 0u;
    FRESULT result;
    char buffer[64];

    if (idle_mhz == NULL || compute_mhz == NULL) return false;
    result = f_open(&file, D991_FREQUENCY_CONFIG_PATH, FA_READ);
    if (result != FR_OK) return false;
    result = f_read(&file, buffer, sizeof(buffer) - 1u, &read_count);
    (void)f_close(&file);
    if (result != FR_OK || read_count >= sizeof(buffer) - 1u) return false;
    buffer[read_count] = '\0';
    return parse_config(buffer, read_count, idle_mhz, compute_mhz);
}

bool d991_frequency_config_save(uint32_t idle_mhz, uint32_t compute_mhz)
{
    FIL file;
    UINT written = 0u;
    FRESULT result;
    char buffer[40];
    int length;

    if (!valid_frequency(idle_mhz) || !valid_frequency(compute_mhz)) {
        return false;
    }
    length = snprintf(buffer, sizeof(buffer), "idle=%lu\ncompute=%lu\n",
                      (unsigned long)idle_mhz, (unsigned long)compute_mhz);
    if (length <= 0 || (size_t)length >= sizeof(buffer)) return false;

    result = f_open(&file, D991_FREQUENCY_CONFIG_PATH,
                    FA_CREATE_ALWAYS | FA_WRITE);
    if (result == FR_NO_PATH) {
        (void)f_mkdir("0:/Data");
        result = f_open(&file, D991_FREQUENCY_CONFIG_PATH,
                        FA_CREATE_ALWAYS | FA_WRITE);
    }
    if (result != FR_OK) return false;
    result = f_write(&file, buffer, (UINT)length, &written);
    if (result == FR_OK) result = f_sync(&file);
    (void)f_close(&file);
    return result == FR_OK && written == (UINT)length;
}

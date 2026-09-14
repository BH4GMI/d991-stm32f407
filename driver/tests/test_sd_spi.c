#include "d991_sd_spi.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum {
    MOCK_IDLE,
    MOCK_COMMAND,
    MOCK_RESPONSE,
    MOCK_TOKEN,
    MOCK_DATA,
    MOCK_CRC,
    MOCK_WRITE_READY,
    MOCK_WRITE_DATA,
    MOCK_WRITE_CRC,
    MOCK_WRITE_RESPONSE,
    MOCK_WRITE_BUSY,
    MOCK_STOP_STUFF,
    MOCK_STOP_RESPONSE
};

typedef struct {
    bool selected;
    uint8_t phase;
    uint8_t command_bytes;
    uint32_t cmd17_attempts;
    uint32_t cmd18_count;
    uint32_t cmd12_count;
    uint32_t bulk_calls;
    uint32_t data_index;
    uint32_t now_ms;
    bool write_mode;
    bool multi_mode;
    bool stop_mode;
    uint32_t write_index;
    uint8_t write_data[512];
    uint8_t write_crc_bytes;
} sd_mock_t;

static bool mock_transfer(void *context, uint8_t transmit, uint8_t *receive)
{
    sd_mock_t *mock = context;
    uint8_t value = 0xffu;
    if (mock == NULL || !mock->selected) return false;

    if ((mock->phase == MOCK_IDLE || mock->multi_mode) &&
        (transmit == 0x51u || transmit == 0x52u ||
         transmit == 0x58u || transmit == 0x4cu)) {
        mock->phase = MOCK_COMMAND;
        mock->command_bytes = 1u;
        mock->write_mode = transmit == 0x58u;
        mock->multi_mode = transmit == 0x52u;
        mock->stop_mode = transmit == 0x4cu;
        if (mock->multi_mode) ++mock->cmd18_count;
        if (mock->stop_mode) ++mock->cmd12_count;
    } else if (mock->phase == MOCK_COMMAND && mock->command_bytes < 6u) {
        ++mock->command_bytes;
        if (mock->command_bytes == 6u) {
            mock->phase = mock->stop_mode ? MOCK_STOP_STUFF : MOCK_RESPONSE;
        }
    } else if (mock->phase == MOCK_STOP_STUFF) {
        value = 0xffu;
        mock->phase = MOCK_STOP_RESPONSE;
    } else if (mock->phase == MOCK_STOP_RESPONSE) {
        value = 0u;
        mock->phase = MOCK_IDLE;
        mock->multi_mode = false;
        mock->stop_mode = false;
    } else if (mock->phase == MOCK_RESPONSE) {
        if (mock->write_mode) {
            value = 0u;
            mock->phase = MOCK_WRITE_READY;
        } else if (mock->multi_mode) {
            value = 0u;
            mock->phase = MOCK_TOKEN;
        } else {
            ++mock->cmd17_attempts;
            value = mock->cmd17_attempts < 3u ? 0x04u : 0x00u;
            if (value == 0u) mock->phase = MOCK_TOKEN;
        }
    } else if (mock->phase == MOCK_TOKEN) {
        value = 0xfeu;
        mock->phase = MOCK_DATA;
        mock->data_index = 0u;
    } else if (mock->phase == MOCK_DATA && mock->data_index < 512u) {
        value = (uint8_t)mock->data_index;
        ++mock->data_index;
    } else if (mock->phase == MOCK_DATA) {
        mock->phase = MOCK_CRC;
    } else if (mock->phase == MOCK_CRC) {
        mock->phase = mock->multi_mode ? MOCK_TOKEN : MOCK_IDLE;
    } else if (mock->phase == MOCK_WRITE_READY) {
        if (transmit == 0xfeu) {
            mock->phase = MOCK_WRITE_DATA;
            mock->write_index = 0u;
        }
    } else if (mock->phase == MOCK_WRITE_DATA) {
        if (mock->write_index < sizeof(mock->write_data)) {
            mock->write_data[mock->write_index++] = transmit;
        } else {
            mock->phase = MOCK_WRITE_CRC;
            /* This transfer is CRC[15:8], the first byte after the payload. */
            mock->write_crc_bytes = 1u;
        }
    } else if (mock->phase == MOCK_WRITE_CRC) {
        if (++mock->write_crc_bytes >= 2u) {
            mock->phase = MOCK_WRITE_RESPONSE;
        }
    } else if (mock->phase == MOCK_WRITE_RESPONSE) {
        value = 0x05u;
        mock->phase = MOCK_WRITE_BUSY;
    } else if (mock->phase == MOCK_WRITE_BUSY) {
        value = 0xffu;
        mock->phase = MOCK_IDLE;
    }

    if (receive != NULL) *receive = value;
    return true;
}

static bool mock_transfer_bulk(void *context, const uint8_t *transmit,
                               uint8_t *receive, uint16_t length)
{
    sd_mock_t *mock = context;
    uint16_t index;
    if (mock == NULL) return false;
    ++mock->bulk_calls;
    for (index = 0u; index < length; ++index) {
        if (!mock_transfer(mock, transmit == NULL ? 0xffu : transmit[index],
                           receive == NULL ? NULL : &receive[index])) {
            return false;
        }
    }
    return true;
}

static void mock_select(void *context, bool selected)
{
    sd_mock_t *mock = context;
    if (mock == NULL) return;
    mock->selected = selected;
    if (!selected) {
        mock->phase = MOCK_IDLE;
        mock->data_index = 0u;
    }
}

static void mock_speed(void *context, bool low_speed)
{
    (void)context;
    (void)low_speed;
}

static uint32_t mock_millis(void *context)
{
    sd_mock_t *mock = context;
    return mock == NULL ? 0u : mock->now_ms++;
}

static bool mock_present(void *context)
{
    (void)context;
    return true;
}

int main(void)
{
    sd_mock_t mock = {0};
    d991_sd_spi_t sd = {0};
    uint8_t data[512];
    const d991_sd_spi_bus_t bus = {
        .context = &mock,
        .transfer = mock_transfer,
        .transfer_bulk = mock_transfer_bulk,
        .select = mock_select,
        .set_low_speed = mock_speed,
        .millis = mock_millis,
        .present = mock_present
    };

    assert(d991_sd_spi_init(&sd, &bus));
    sd.initialized = true;
    sd.block_addressing = true;
    sd.sector_count = 16u;
    assert(d991_sd_spi_read(&sd, 3u, data, 1u) == D991_SD_OK);
    assert(mock.cmd17_attempts == 3u);
    assert(data[0] == 0u && data[1] == 1u && data[511] == 0xffu);
    assert(d991_sd_spi_read(&sd, 16u, data, 1u) == D991_SD_ERROR_ARGUMENT);

    {
        uint8_t multi[1024];
        uint32_t bulk_before = mock.bulk_calls;
        assert(d991_sd_spi_read(&sd, 5u, multi, 2u) == D991_SD_OK);
        assert(mock.cmd18_count == 1u);
        assert(mock.cmd12_count == 1u);
        assert(mock.bulk_calls > bulk_before);
        assert(multi[0] == 0u && multi[511] == 0xffu);
        assert(multi[512] == 0u && multi[1023] == 0xffu);
    }

    for (uint32_t index = 0u; index < sizeof(data); ++index) {
        data[index] = (uint8_t)(255u - index);
    }
    assert(d991_sd_spi_write(&sd, 4u, data, 1u) == D991_SD_OK);
    assert(mock.write_index == sizeof(data));
    assert(memcmp(mock.write_data, data, sizeof(data)) == 0);
    puts("sd_spi tests passed");
    return 0;
}

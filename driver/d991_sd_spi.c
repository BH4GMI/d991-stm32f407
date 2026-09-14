#include "d991_sd_spi.h"

#include <stddef.h>
#include <string.h>

#define SD_CMD0   0u
#define SD_CMD8   8u
#define SD_CMD9   9u
#define SD_CMD16 16u
#define SD_CMD17 17u
#define SD_CMD18 18u
#define SD_CMD12 12u
#define SD_CMD24 24u
#define SD_CMD55 55u
#define SD_CMD58 58u
#define SD_ACMD41 41u
#define SD_READ_RETRY_COUNT 3u
#define SD_WRITE_RETRY_COUNT 3u
#define SD_RESPONSE_WINDOW 10u
#define SD_TOKEN_WINDOW 16u

static d991_sd_status_t transfer(d991_sd_spi_t *sd, uint8_t tx, uint8_t *rx)
{
    uint8_t received = 0xffu;
    if (sd == NULL || sd->bus.transfer == NULL ||
        !sd->bus.transfer(sd->bus.context, tx, &received)) {
        return D991_SD_ERROR_IO;
    }
    if (rx != NULL) *rx = received;
    return D991_SD_OK;
}

static d991_sd_status_t transfer_bulk(d991_sd_spi_t *sd, const uint8_t *tx,
                                      uint8_t *rx, uint16_t length)
{
    uint16_t index;
    if (sd == NULL || length == 0u) return D991_SD_ERROR_ARGUMENT;
    if (sd->bus.transfer_bulk != NULL) {
        return sd->bus.transfer_bulk(sd->bus.context, tx, rx, length) ?
               D991_SD_OK : D991_SD_ERROR_IO;
    }
    for (index = 0u; index < length; ++index) {
        uint8_t value = tx == NULL ? 0xffu : tx[index];
        if (transfer(sd, value, rx == NULL ? NULL : &rx[index]) != D991_SD_OK) {
            return D991_SD_ERROR_IO;
        }
    }
    return D991_SD_OK;
}

static d991_sd_status_t wait_ready(d991_sd_spi_t *sd, uint32_t timeout_ms)
{
    uint32_t started = sd->bus.millis(sd->bus.context);
    uint8_t value;
    do {
        if (transfer(sd, 0xffu, &value) != D991_SD_OK) return D991_SD_ERROR_IO;
        if (value == 0xffu) return D991_SD_OK;
    } while ((uint32_t)(sd->bus.millis(sd->bus.context) - started) < timeout_ms);
    return D991_SD_ERROR_TIMEOUT;
}

static void deselect(d991_sd_spi_t *sd)
{
    uint8_t ignored;
    sd->bus.select(sd->bus.context, false);
    (void)transfer(sd, 0xffu, &ignored);
}

static d991_sd_status_t select_card(d991_sd_spi_t *sd)
{
    sd->bus.select(sd->bus.context, true);
    return wait_ready(sd, 250u);
}

static uint8_t command_crc(uint8_t command)
{
    return command == SD_CMD0 ? 0x95u : command == SD_CMD8 ? 0x87u : 0x01u;
}

/* Commands after which the card only emits idle bytes until the host acts
 * again. Only these may clock their R1 wait as one bulk window: for every
 * other command (R3/R7 payload of CMD58/CMD8, the CSD block of CMD9, the
 * sector data of CMD17/CMD18) the card may start its payload one byte after
 * R1, so the wait must stop exactly at R1. New commands default to the
 * byte-wise path. */
static bool response_only_command(uint8_t command)
{
    return command == SD_CMD0 || command == SD_CMD55 ||
           command == SD_ACMD41 || command == SD_CMD16 ||
           command == SD_CMD24;
}

static d991_sd_status_t send_command(d991_sd_spi_t *sd, uint8_t command,
                                     uint32_t argument, uint8_t *response)
{
    uint8_t frame[6];
    uint8_t index;
    uint8_t value = 0xffu;
    if (select_card(sd) != D991_SD_OK) {
        deselect(sd);
        return D991_SD_ERROR_TIMEOUT;
    }
    /* Host-to-card frame: identical bytes on the wire, one peripheral call. */
    frame[0] = (uint8_t)(0x40u | command);
    frame[1] = (uint8_t)(argument >> 24u);
    frame[2] = (uint8_t)(argument >> 16u);
    frame[3] = (uint8_t)(argument >> 8u);
    frame[4] = (uint8_t)argument;
    frame[5] = command_crc(command);
    if (transfer_bulk(sd, frame, NULL, sizeof(frame)) != D991_SD_OK) {
        deselect(sd);
        return D991_SD_ERROR_IO;
    }
    if (response_only_command(command)) {
        uint8_t window[SD_RESPONSE_WINDOW];
        if (transfer_bulk(sd, NULL, window, sizeof(window)) != D991_SD_OK) {
            deselect(sd);
            return D991_SD_ERROR_IO;
        }
        for (index = 0u; index < SD_RESPONSE_WINDOW; ++index) {
            if ((window[index] & 0x80u) == 0u) {
                value = window[index];
                break;
            }
        }
    } else {
        for (index = 0u; index < SD_RESPONSE_WINDOW; ++index) {
            if (transfer(sd, 0xffu, &value) != D991_SD_OK) {
                deselect(sd);
                return D991_SD_ERROR_IO;
            }
            if ((value & 0x80u) == 0u) break;
        }
    }
    if (index == SD_RESPONSE_WINDOW) {
        deselect(sd);
        return D991_SD_ERROR_TIMEOUT;
    }
    if (response != NULL) *response = value;
    return D991_SD_OK;
}

static d991_sd_status_t read_data_block(d991_sd_spi_t *sd, uint8_t *data,
                                        uint16_t length)
{
    uint32_t started = sd->bus.millis(sd->bus.context);
    uint8_t window[SD_TOKEN_WINDOW];
    uint8_t index;
    /* Sample the first wait window in one transfer: back-to-back blocks of
     * a multi-read usually deliver the token inside it. Bytes after the
     * token already belong to the payload and must be kept, not discarded. */
    if (transfer_bulk(sd, NULL, window, sizeof(window)) != D991_SD_OK) {
        return D991_SD_ERROR_IO;
    }
    for (index = 0u; index < SD_TOKEN_WINDOW; ++index) {
        if (window[index] == 0xfeu) break;
    }
    if (index < SD_TOKEN_WINDOW) {
        uint16_t prefix = (uint16_t)(SD_TOKEN_WINDOW - 1u - index);
        if (prefix > length) return D991_SD_ERROR_PROTOCOL;
        if (prefix != 0u) memcpy(data, window + index + 1u, prefix);
        if (prefix < length &&
            transfer_bulk(sd, NULL, data + prefix,
                          (uint16_t)(length - prefix)) != D991_SD_OK) {
            return D991_SD_ERROR_IO;
        }
    } else {
        /* Token not in the first window: byte-wise polling under the same
         * 250 ms deadline as before. */
        for (;;) {
            uint8_t token = 0xffu;
            if (transfer(sd, 0xffu, &token) != D991_SD_OK) {
                return D991_SD_ERROR_IO;
            }
            if (token == 0xfeu) break;
            if ((uint32_t)(sd->bus.millis(sd->bus.context) - started) >= 250u) {
                return D991_SD_ERROR_TIMEOUT;
            }
        }
        if (transfer_bulk(sd, NULL, data, length) != D991_SD_OK) {
            return D991_SD_ERROR_IO;
        }
    }
    if (transfer_bulk(sd, NULL, NULL, 2u) != D991_SD_OK) {
        return D991_SD_ERROR_IO;
    }
    return D991_SD_OK;
}

static d991_sd_status_t read_sector_once(d991_sd_spi_t *sd, uint32_t sector,
                                          uint8_t *data)
{
    uint8_t response;
    uint32_t address = sd->block_addressing ? sector : sector * 512u;
    d991_sd_status_t status = send_command(sd, SD_CMD17, address, &response);
    if (status == D991_SD_OK && response == 0u) {
        status = read_data_block(sd, data, 512u);
    } else if (status == D991_SD_OK) {
        status = D991_SD_ERROR_IO;
    }
    /* Always release the card between attempts. This also terminates a
     * partially received data block before the next CMD17. */
    deselect(sd);
    return status;
}

static d991_sd_status_t stop_multi_read(d991_sd_spi_t *sd)
{
    uint8_t command[6] = {
        (uint8_t)(0x40u | SD_CMD12), 0u, 0u, 0u, 0u, 0x01u
    };
    uint8_t response = 0xffu;
    uint8_t index;
    d991_sd_status_t status = transfer_bulk(sd, command, NULL,
                                             sizeof(command));
    if (status != D991_SD_OK) return status;
    /* CMD12 has one mandatory stuff byte before its R1 response. */
    if (transfer(sd, 0xffu, NULL) != D991_SD_OK) return D991_SD_ERROR_IO;
    for (index = 0u; index < 10u; ++index) {
        if (transfer(sd, 0xffu, &response) != D991_SD_OK) {
            return D991_SD_ERROR_IO;
        }
        if ((response & 0x80u) == 0u) break;
    }
    if (index == 10u || response != 0u) return D991_SD_ERROR_PROTOCOL;
    return wait_ready(sd, 250u);
}

static d991_sd_status_t read_sectors_once(d991_sd_spi_t *sd, uint32_t sector,
                                           uint8_t *data, uint32_t count)
{
    uint8_t response;
    uint32_t index;
    uint32_t address = sd->block_addressing ? sector : sector * 512u;
    d991_sd_status_t status = send_command(sd, SD_CMD18, address, &response);
    if (status != D991_SD_OK || response != 0u) {
        /* A nonzero R1 with a clean transfer is how SPI cards answer an
         * unsupported CMD18 (illegal command). Remember it so later
         * multi-sector reads skip straight to the CMD17 fallback. */
        if (status == D991_SD_OK) sd->cmd18_unusable = true;
        deselect(sd);
        return status == D991_SD_OK ? D991_SD_ERROR_IO : status;
    }
    for (index = 0u; index < count; ++index) {
        status = read_data_block(sd, data + index * 512u, 512u);
        if (status != D991_SD_OK) break;
    }
    if (status == D991_SD_OK) status = stop_multi_read(sd);
    deselect(sd);
    return status;
}

static d991_sd_status_t write_data_block(d991_sd_spi_t *sd,
                                         const uint8_t *data)
{
    uint8_t token = 0xffu;
    uint32_t started;

    /* CMD24 leaves the card selected and ready for a host data block.  The
     * data token is sent by the host; waiting for 0xFE here (as if this were a
     * read) makes every write time out before the first payload byte. */
    if (wait_ready(sd, 500u) != D991_SD_OK) return D991_SD_ERROR_TIMEOUT;
    if (transfer(sd, 0xfeu, NULL) != D991_SD_OK) return D991_SD_ERROR_IO;
    if (transfer_bulk(sd, data, NULL, 512u) != D991_SD_OK) {
        return D991_SD_ERROR_IO;
    }
    (void)transfer(sd, 0xffu, NULL); /* CRC[15:8] (ignored by card) */
    (void)transfer(sd, 0xffu, NULL); /* CRC[7:0] */
    if (transfer(sd, 0xffu, &token) != D991_SD_OK) return D991_SD_ERROR_IO;
    if ((token & 0x1fu) != 0x05u) return D991_SD_ERROR_IO;
    started = sd->bus.millis(sd->bus.context);
    do {
        if (transfer(sd, 0xffu, &token) != D991_SD_OK) return D991_SD_ERROR_IO;
        if (token == 0xffu) return D991_SD_OK;
    } while ((uint32_t)(sd->bus.millis(sd->bus.context) - started) < 500u);
    return D991_SD_ERROR_TIMEOUT;
}

static d991_sd_status_t write_sector_once(d991_sd_spi_t *sd, uint32_t sector,
                                           const uint8_t *data)
{
    uint8_t response;
    uint32_t address = sd->block_addressing ? sector : sector * 512u;
    d991_sd_status_t status;

    if (send_command(sd, SD_CMD24, address, &response) != D991_SD_OK ||
        response != 0u) {
        deselect(sd);
        return D991_SD_ERROR_IO;
    }
    status = write_data_block(sd, data);
    deselect(sd);
    return status;
}

static d991_sd_status_t read_csd(d991_sd_spi_t *sd)
{
    uint8_t response;
    uint8_t csd[16];
    d991_sd_status_t status;
    if (send_command(sd, SD_CMD9, 0u, &response) != D991_SD_OK || response != 0u) {
        deselect(sd);
        return D991_SD_ERROR_PROTOCOL;
    }
    status = read_data_block(sd, csd, sizeof(csd));
    deselect(sd);
    if (status != D991_SD_OK) return status;
    if ((csd[0] >> 6u) == 1u) {
        uint32_t c_size = ((uint32_t)(csd[7] & 0x3fu) << 16u) |
                          ((uint32_t)csd[8] << 8u) | csd[9];
        sd->sector_count = (c_size + 1u) * 1024u;
    } else {
        uint32_t read_bl_len = csd[5] & 0x0fu;
        uint32_t c_size = ((uint32_t)(csd[6] & 0x03u) << 10u) |
                          ((uint32_t)csd[7] << 2u) |
                          ((csd[8] >> 6u) & 0x03u);
        uint32_t c_size_mult = ((uint32_t)(csd[9] & 0x03u) << 1u) |
                               ((csd[10] >> 7u) & 0x01u);
        if (read_bl_len < 9u || read_bl_len > 11u) return D991_SD_ERROR_PROTOCOL;
        sd->sector_count = (c_size + 1u) <<
                           (c_size_mult + 2u + read_bl_len - 9u);
    }
    return sd->sector_count == 0u ? D991_SD_ERROR_PROTOCOL : D991_SD_OK;
}

bool d991_sd_spi_init(d991_sd_spi_t *sd, const d991_sd_spi_bus_t *bus)
{
    if (sd == NULL || bus == NULL || bus->transfer == NULL ||
        bus->select == NULL || bus->set_low_speed == NULL ||
        bus->millis == NULL || bus->present == NULL) {
        return false;
    }
    memset(sd, 0, sizeof(*sd));
    sd->bus = *bus;
    sd->bus.select(sd->bus.context, false);
    return true;
}

bool d991_sd_spi_present(const d991_sd_spi_t *sd)
{
    return sd != NULL && sd->bus.present != NULL &&
           sd->bus.present(sd->bus.context);
}

d991_sd_status_t d991_sd_spi_mount(d991_sd_spi_t *sd)
{
    uint8_t response = 0xffu;
    uint8_t r7[4];
    uint8_t index;
    uint32_t started;
    bool card_v2 = false;
    if (sd == NULL) return D991_SD_ERROR_ARGUMENT;
    d991_sd_spi_unmount(sd);
    if (!d991_sd_spi_present(sd)) return D991_SD_ERROR_NO_CARD;
    sd->bus.set_low_speed(sd->bus.context, true);
    for (index = 0u; index < 10u; ++index) {
        if (transfer(sd, 0xffu, NULL) != D991_SD_OK) return D991_SD_ERROR_IO;
    }
    /* Cheap existence probe first: an empty slot cannot raise a card
     * response within 250 ms, so the mount fails fast instead of walking
     * the full 1000 ms CMD0/ACMD41 retry budgets below. A card that answers
     * is already in idle and sails through the unchanged init sequence. */
    started = sd->bus.millis(sd->bus.context);
    do {
        if (send_command(sd, SD_CMD0, 0u, &response) == D991_SD_OK &&
            response == 0x01u) break;
        deselect(sd);
    } while ((uint32_t)(sd->bus.millis(sd->bus.context) - started) < 250u);
    if (response != 0x01u) return D991_SD_ERROR_NO_CARD;
    started = sd->bus.millis(sd->bus.context);
    do {
        if (send_command(sd, SD_CMD0, 0u, &response) == D991_SD_OK &&
            response == 0x01u) break;
        deselect(sd);
    } while ((uint32_t)(sd->bus.millis(sd->bus.context) - started) < 1000u);
    if (response != 0x01u) return D991_SD_ERROR_PROTOCOL;
    deselect(sd);
    if (send_command(sd, SD_CMD8, 0x1aau, &response) != D991_SD_OK) {
        return D991_SD_ERROR_IO;
    }
    if (response == 0x01u) {
        for (index = 0u; index < 4u; ++index) {
            if (transfer(sd, 0xffu, &r7[index]) != D991_SD_OK) {
                deselect(sd);
                return D991_SD_ERROR_IO;
            }
        }
        deselect(sd);
        if (r7[2] != 0x01u || r7[3] != 0xaau) return D991_SD_ERROR_PROTOCOL;
        card_v2 = true;
    } else if (response == 0x05u) {
        deselect(sd);
    } else {
        deselect(sd);
        return D991_SD_ERROR_PROTOCOL;
    }
    started = sd->bus.millis(sd->bus.context);
    do {
        if (send_command(sd, SD_CMD55, 0u, &response) != D991_SD_OK) {
            return D991_SD_ERROR_IO;
        }
        deselect(sd);
        if (send_command(sd, SD_ACMD41,
                         card_v2 ? 0x40000000u : 0u,
                         &response) != D991_SD_OK) {
            return D991_SD_ERROR_IO;
        }
        deselect(sd);
        if (response == 0u) break;
    } while ((uint32_t)(sd->bus.millis(sd->bus.context) - started) < 1000u);
    if (response != 0u) return D991_SD_ERROR_TIMEOUT;
    if (send_command(sd, SD_CMD58, 0u, &response) != D991_SD_OK || response != 0u) {
        deselect(sd);
        return D991_SD_ERROR_PROTOCOL;
    }
    for (index = 0u; index < 4u; ++index) {
        if (transfer(sd, 0xffu, &r7[index]) != D991_SD_OK) {
            deselect(sd);
            return D991_SD_ERROR_IO;
        }
    }
    deselect(sd);
    sd->block_addressing = (r7[0] & 0x40u) != 0u;
    if (!sd->block_addressing) {
        if (send_command(sd, SD_CMD16, 512u, &response) != D991_SD_OK ||
            response != 0u) {
            deselect(sd);
            return D991_SD_ERROR_PROTOCOL;
        }
        deselect(sd);
    }
    if (read_csd(sd) != D991_SD_OK) return D991_SD_ERROR_PROTOCOL;
    sd->initialized = true;
    sd->bus.set_low_speed(sd->bus.context, false);
    return D991_SD_OK;
}

void d991_sd_spi_unmount(d991_sd_spi_t *sd)
{
    if (sd == NULL) return;
    sd->bus.select(sd->bus.context, false);
    sd->bus.set_low_speed(sd->bus.context, true);
    sd->initialized = false;
    sd->block_addressing = false;
    sd->cmd18_unusable = false;
    sd->sector_count = 0u;
}

d991_sd_status_t d991_sd_spi_read(d991_sd_spi_t *sd, uint32_t sector,
                                  uint8_t *data, uint32_t count)
{
    uint32_t sector_index;
    if (sd == NULL || data == NULL || count == 0u) return D991_SD_ERROR_ARGUMENT;
    if (!sd->initialized || !d991_sd_spi_present(sd)) return D991_SD_ERROR_NO_CARD;
    if (sd->sector_count == 0u || sector >= sd->sector_count ||
        count > sd->sector_count - sector) {
        return D991_SD_ERROR_ARGUMENT;
    }
    if (count > 1u && !sd->cmd18_unusable) {
        uint32_t attempt;
        d991_sd_status_t status = D991_SD_ERROR_IO;
        for (attempt = 0u; attempt < SD_READ_RETRY_COUNT; ++attempt) {
            status = read_sectors_once(sd, sector, data, count);
            if (status == D991_SD_OK) return D991_SD_OK;
            if (sd->cmd18_unusable) break;
        }
        /* Some older cards reject CMD18 in SPI mode. Preserve compatibility
         * by falling back to the proven CMD17 path after a clean deselect. */
    }
    for (sector_index = 0u; sector_index < count; ++sector_index) {
        uint32_t attempt;
        d991_sd_status_t status = D991_SD_ERROR_IO;
        for (attempt = 0u; attempt < SD_READ_RETRY_COUNT; ++attempt) {
            status = read_sector_once(sd, sector + sector_index,
                                      data + sector_index * 512u);
            if (status == D991_SD_OK) break;
        }
        if (status != D991_SD_OK) {
            return D991_SD_ERROR_IO;
        }
    }
    return D991_SD_OK;
}

d991_sd_status_t d991_sd_spi_write(d991_sd_spi_t *sd, uint32_t sector,
                                   const uint8_t *data, uint32_t count)
{
    uint32_t sector_index;
    if (sd == NULL || data == NULL || count == 0u) return D991_SD_ERROR_ARGUMENT;
    if (!sd->initialized || !d991_sd_spi_present(sd)) return D991_SD_ERROR_NO_CARD;
    if (sd->sector_count == 0u || sector >= sd->sector_count ||
        count > sd->sector_count - sector) {
        return D991_SD_ERROR_ARGUMENT;
    }
    for (sector_index = 0u; sector_index < count; ++sector_index) {
        uint32_t attempt;
        d991_sd_status_t status = D991_SD_ERROR_IO;
        for (attempt = 0u; attempt < SD_WRITE_RETRY_COUNT; ++attempt) {
            status = write_sector_once(sd, sector + sector_index,
                                       data + sector_index * 512u);
            if (status == D991_SD_OK) break;
        }
        if (status != D991_SD_OK) return status;
    }
    return D991_SD_OK;
}

uint32_t d991_sd_spi_sector_count(const d991_sd_spi_t *sd)
{
    return sd == NULL ? 0u : sd->sector_count;
}

const char *d991_sd_spi_status_text(d991_sd_status_t status)
{
    static const char *const text[] = {
        "OK", "Invalid argument", "No TF card", "TF SPI error",
        "TF timeout", "TF protocol error"
    };
    return (unsigned)status < sizeof(text) / sizeof(text[0]) ?
           text[status] : "Unknown TF error";
}

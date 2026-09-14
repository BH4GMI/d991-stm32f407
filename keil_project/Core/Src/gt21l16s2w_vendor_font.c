#include "gt21l16s2w_vendor_font.h"

#include "GT21L16S2W_vendor.h"

#include <stddef.h>

static gt21l16s2w_t *active_device;
static bool transfer_failed;

unsigned char r_dat_bat(unsigned long address, unsigned long length,
                        unsigned char *data)
{
    if (active_device == NULL || data == NULL ||
        !gt21l16s2w_read(active_device, (uint32_t)address, data,
                          (size_t)length)) {
        transfer_failed = true;
        return 0u;
    }
    return length == 0u ? 0u : data[0];
}

static bool unicode_to_gb2312(void *context, uint16_t unicode,
                              uint8_t gb2312[2])
{
    uint8_t source[2];
    (void)context;
    source[0] = (uint8_t)(unicode >> 8u);
    source[1] = (uint8_t)unicode;
    transfer_failed = false;
    (void)UnicodeToGB2312(source, gb2312);
    if (transfer_failed) {
        return false;
    }
    /* The vendor API maps unsupported Unicode code points to A1A1. */
    if (gb2312[0] == 0xa1u && gb2312[1] == 0xa1u && unicode != 0x3000u) {
        return false;
    }
    return gb2312[0] >= 0xa1u && gb2312[0] <= 0xf7u &&
           gb2312[1] >= 0xa1u && gb2312[1] <= 0xfeu;
}

static bool read_12x12(void *context, const uint8_t gb2312[2],
                       uint8_t packed[24])
{
    uint8_t high = gb2312[0];
    (void)context;
    if (!((high >= 0xa1u && high <= 0xa3u) || high == 0xa9u ||
          (high >= 0xb0u && high <= 0xf7u)) ||
        gb2312[1] < 0xa1u || gb2312[1] > 0xfeu) {
        return false;
    }
    transfer_failed = false;
    gt_12_GetData(high, gb2312[1], packed);
    return !transfer_failed;
}

bool gt21l16s2w_vendor_font_create(
    gt21l16s2w_font_t *font, gt21l16s2w_t *device,
    const calculator_ui_font_provider_t *fallback)
{
    gt21l16s2w_font_api_t api;
    if (font == NULL || device == NULL) {
        return false;
    }
    active_device = device;
    transfer_failed = false;
    api.context = NULL;
    api.unicode_to_gb2312 = unicode_to_gb2312;
    api.read_12x12 = read_12x12;
    return gt21l16s2w_font_create(font, device, &api, fallback);
}

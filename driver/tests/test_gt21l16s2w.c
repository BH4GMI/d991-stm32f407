#include "gt21l16s2w.h"
#include "gt21l16s2w_font.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    uint8_t transmitted[128];
    uint8_t response[128];
    size_t count;
    size_t response_count;
    unsigned selected_count;
    unsigned released_count;
    uint32_t delayed_us;
    bool fail_exchange;
} mock_bus_t;

typedef struct {
    bool convert_ok;
    bool read_ok;
    unsigned convert_count;
    unsigned read_count;
} mock_font_api_t;

static bool mock_exchange(void *context, const uint8_t *transmit,
                          uint8_t *receive, size_t length)
{
    mock_bus_t *mock = context;
    size_t index;
    if (mock->fail_exchange || mock->count + length > sizeof(mock->transmitted)) {
        return false;
    }
    for (index = 0u; index < length; ++index) {
        mock->transmitted[mock->count] = transmit[index];
        receive[index] = mock->count < mock->response_count ?
                         mock->response[mock->count] : 0u;
        ++mock->count;
    }
    return true;
}

static void mock_select(void *context, bool selected)
{
    mock_bus_t *mock = context;
    if (selected) {
        ++mock->selected_count;
    } else {
        ++mock->released_count;
    }
}

static void mock_delay(void *context, uint32_t microseconds)
{
    mock_bus_t *mock = context;
    mock->delayed_us += microseconds;
}

static void make_device(gt21l16s2w_t *device, mock_bus_t *mock)
{
    gt21l16s2w_bus_t bus = {
        .context = mock,
        .exchange = mock_exchange,
        .select = mock_select,
        .delay_us = mock_delay
    };
    assert(gt21l16s2w_create(device, &bus));
    mock->count = 0u;
    mock->selected_count = 0u;
    mock->released_count = 0u;
}

static bool mock_unicode_to_gb2312(void *context, uint16_t unicode,
                                   uint8_t gb2312[2])
{
    mock_font_api_t *mock = context;
    ++mock->convert_count;
    if (!mock->convert_ok || unicode != 0x4e2du) {
        return false;
    }
    gb2312[0] = 0xd6u;
    gb2312[1] = 0xd0u;
    return true;
}

static bool mock_read_12x12(void *context, const uint8_t gb2312[2],
                            uint8_t packed[24])
{
    mock_font_api_t *mock = context;
    ++mock->read_count;
    if (!mock->read_ok || gb2312[0] != 0xd6u || gb2312[1] != 0xd0u) {
        return false;
    }
    memset(packed, 0, 24u);
    packed[0] = 0xa5u;
    packed[1] = 0x50u;
    return true;
}

static bool mock_fallback_read(void *context, uint32_t codepoint,
                               calculator_ui_glyph_t *glyph)
{
    unsigned *count = context;
    ++*count;
    memset(glyph, 0, sizeof(*glyph));
    glyph->width = 5u;
    glyph->height = 8u;
    glyph->advance = 6u;
    glyph->rows[0] = codepoint < 0x80u ? 0xf800u : 0x8800u;
    return true;
}

static void test_read_commands(void)
{
    gt21l16s2w_t device;
    mock_bus_t mock = {0};
    uint8_t data[3];
    const uint8_t normal[] = {0x03u, 0x01u, 0x23u, 0x45u, 0x00u, 0x00u, 0x00u};
    const uint8_t fast[] = {0x0bu, 0x01u, 0x23u, 0x45u, 0x00u, 0x00u, 0x00u, 0x00u};
    make_device(&device, &mock);
    mock.response[4] = 0x12u;
    mock.response[5] = 0x34u;
    mock.response[6] = 0x56u;
    mock.response_count = 7u;
    assert(gt21l16s2w_read(&device, 0x12345u, data, sizeof(data)));
    assert(memcmp(mock.transmitted, normal, sizeof(normal)) == 0);
    assert(data[0] == 0x12u && data[1] == 0x34u && data[2] == 0x56u);
    assert(mock.selected_count == 1u && mock.released_count == 1u);

    memset(&mock, 0, sizeof(mock));
    make_device(&device, &mock);
    mock.response[5] = 0xaau;
    mock.response[6] = 0xbbu;
    mock.response[7] = 0xccu;
    mock.response_count = 8u;
    assert(gt21l16s2w_fast_read(&device, 0x12345u, data, sizeof(data)));
    assert(memcmp(mock.transmitted, fast, sizeof(fast)) == 0);
    assert(data[0] == 0xaau && data[1] == 0xbbu && data[2] == 0xccu);
}

static void test_probe_and_power(void)
{
    static const uint8_t expected_signature[GT21L16S2W_SIGNATURE_SIZE] = {
        0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x0cu, 0x60u,
        0x0cu, 0x60u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u
    };
    gt21l16s2w_t device;
    mock_bus_t mock = {0};
    make_device(&device, &mock);
    memcpy(mock.response + 4u, expected_signature, sizeof(expected_signature));
    mock.response_count = 4u + sizeof(expected_signature);
    assert(gt21l16s2w_probe(&device));
    assert(gt21l16s2w_is_present(&device));

    mock.count = 0u;
    assert(gt21l16s2w_sleep(&device));
    assert(mock.transmitted[0] == 0xb9u && device.sleeping);
    assert(mock.delayed_us == 25u);
    assert(gt21l16s2w_sleep(&device));
    assert(mock.count == 1u);

    mock.count = 0u;
    assert(gt21l16s2w_wake(&device));
    assert(mock.transmitted[0] == 0xabu && !device.sleeping);
    assert(mock.delayed_us == 50u);
}

static void test_validation_and_failure(void)
{
    gt21l16s2w_t device;
    mock_bus_t mock = {0};
    uint8_t byte;
    make_device(&device, &mock);
    assert(!gt21l16s2w_read(&device, GT21L16S2W_LAST_ADDRESS + 1u, &byte, 1u));
    assert(!gt21l16s2w_read(&device, GT21L16S2W_LAST_ADDRESS, &byte, 2u));
    assert(!gt21l16s2w_read(&device, 0u, NULL, 1u));
    assert(!gt21l16s2w_probe(&device));
    assert(!gt21l16s2w_is_present(&device));
    assert(!gt21l16s2w_sleep(&device));
}

static void test_font_provider_and_fallback(void)
{
    gt21l16s2w_t device;
    mock_bus_t bus = {0};
    mock_font_api_t font_api = {.convert_ok = true, .read_ok = true};
    gt21l16s2w_font_api_t api = {
        .context = &font_api,
        .unicode_to_gb2312 = mock_unicode_to_gb2312,
        .read_12x12 = mock_read_12x12
    };
    unsigned fallback_count = 0u;
    const calculator_ui_font_provider_t fallback = {
        .context = &fallback_count,
        .read_glyph = mock_fallback_read
    };
    gt21l16s2w_font_t font;
    const calculator_ui_font_provider_t *provider;
    calculator_ui_glyph_t glyph;

    make_device(&device, &bus);
    device.present = true;
    assert(gt21l16s2w_font_create(&font, &device, &api, &fallback));
    provider = gt21l16s2w_font_provider(&font);
    assert(provider != NULL && provider->read_glyph(provider->context, 0x4e2du, &glyph));
    assert(glyph.width == 12u && glyph.height == 12u && glyph.advance == 13u);
    assert(glyph.rows[0] == 0xa550u);
    assert(font_api.convert_count == 1u && font_api.read_count == 1u);

    assert(provider->read_glyph(provider->context, 'A', &glyph));
    assert(glyph.width == 5u && glyph.rows[0] == 0xf800u);
    assert(fallback_count == 1u);

    device.present = false;
    assert(provider->read_glyph(provider->context, 0x4e2du, &glyph));
    assert(glyph.rows[0] == 0x8800u && fallback_count == 2u);

    device.present = true;
    font_api.convert_ok = false;
    assert(provider->read_glyph(provider->context, 0x4e2du, &glyph));
    assert(fallback_count == 3u);
}

int main(void)
{
    test_read_commands();
    test_probe_and_power();
    test_validation_and_failure();
    test_font_provider_and_fallback();
    puts("GT21L16S2W driver tests passed");
    return 0;
}

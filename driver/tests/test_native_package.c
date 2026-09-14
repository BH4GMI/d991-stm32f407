#include "d991_native_package.h"
#include "d991_native_api.h"

#include <assert.h>
#include <string.h>
#include <stdio.h>

static const uint8_t *image;
static size_t image_size;

static bool read_image(void *context, uint32_t offset, uint8_t *data,
                       size_t length)
{
    (void)context;
    if (offset > image_size || length > image_size - offset) return false;
    memcpy(data, image + offset, length);
    return true;
}

static void put16(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8u);
}

static void put32(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8u);
    p[2] = (uint8_t)(value >> 16u);
    p[3] = (uint8_t)(value >> 24u);
}

static uint32_t crc32(const uint8_t *data, size_t length)
{
    uint32_t crc = 0xffffffffu;
    while (length-- != 0u) {
        uint8_t bit;
        crc ^= *data++;
        for (bit = 0u; bit < 8u; ++bit) {
            crc = (crc >> 1u) ^ (0xedb88320u &
                (uint32_t)-(int32_t)(crc & 1u));
        }
    }
    return ~crc;
}

static uintptr_t resolve_import(void *context, uint32_t import_id)
{
    (void)context;
    return import_id == 7u ? (uintptr_t)0x12345678u : (uintptr_t)0u;
}

int main(void)
{
    uint8_t bytes[160] = {0};
    d991_native_package_t package;
    d991_native_package_reader_t reader;
    d991_native_input_event_t event = {1u, 2u};
    assert(event.code == 1u && event.timestamp_ms == 2u);

    memcpy(bytes, D991_NATIVE_PACKAGE_MAGIC, 8u);
    put16(bytes + 8u, D991_NATIVE_ABI_VERSION);
    put16(bytes + 10u, D991_NATIVE_TARGET_GD32F470 |
                         D991_NATIVE_TARGET_STM32F407);
    put32(bytes + 12u, 0x4354524cu);
    put32(bytes + 16u, 128u);
    put32(bytes + 20u, 4u);
    put32(bytes + 44u, 132u);
    put32(bytes + 48u, 1u);
    put32(bytes + 52u, 144u);
    put32(bytes + 56u, 1u);
    put32(bytes + 68u, 0u);
    put32(bytes + 76u, 0u);
    put32(bytes + 80u, 0u);
    put32(bytes + 84u, 0u);
    put32(bytes + 88u, 1024u);
    memcpy(bytes + 92u, "Test", 5u);
    bytes[128] = 0x00u;
    bytes[129] = 0xbf;
    bytes[130] = 0x00u;
    bytes[131] = 0xbf;
    put32(bytes + 144u, 7u);
    put32(bytes + 132u, 0u);
    put16(bytes + 136u, D991_NATIVE_RELOC_ABS32);
    put16(bytes + 138u, 0u);
    put32(bytes + 140u, 0u);
    put32(bytes + 124u, crc32(bytes + 128u, 20u));

    image = bytes;
    image_size = sizeof(bytes);
    reader.size = (uint32_t)image_size;
    reader.read = read_image;
    reader.context = NULL;
    {
        d991_native_package_status_t status = d991_native_package_open(
            &package, &reader, D991_NATIVE_TARGET_GD32F470);
        if (status != D991_NATIVE_PACKAGE_OK) {
            fprintf(stderr, "native package status: %s\n",
                    d991_native_package_status_text(status));
        }
        assert(status == D991_NATIVE_PACKAGE_OK);
    }
    assert(package.program_id == 0x4354524cu);
    assert(strcmp(package.display_name, "Test") == 0);
    {
        uint8_t image[32];
        d991_native_image_t loaded;
        assert(d991_native_package_load_image(&package, &reader, image,
                                              sizeof(image), &loaded) ==
               D991_NATIVE_PACKAGE_OK);
        assert(loaded.total_size == 4u);
        assert(image[0] == 0x00u && image[1] == 0xbfu);
        assert(d991_native_package_apply_relocations(
                   &package, &reader, &loaded, resolve_import, NULL) ==
               D991_NATIVE_PACKAGE_OK);
        assert(image[0] == 0x78u && image[1] == 0x56u &&
               image[2] == 0x34u && image[3] == 0x12u);
    }
    put16(bytes + 10u, D991_NATIVE_TARGET_STM32F407);
    /* Metadata-only parse accepts a package whose payload CRC is broken;
     * the full open still refuses it (CRC enforcement lives on the load
     * path, not in the scan). */
    bytes[129] ^= 0xffu;
    assert(d991_native_package_open_metadata(&package, &reader,
                                             D991_NATIVE_TARGET_STM32F407) ==
           D991_NATIVE_PACKAGE_OK);
    assert(d991_native_package_open(&package, &reader,
                                    D991_NATIVE_TARGET_STM32F407) ==
           D991_NATIVE_PACKAGE_ERROR_CRC);
    assert(d991_native_package_open(&package, &reader,
                                    D991_NATIVE_TARGET_GD32F470) ==
           D991_NATIVE_PACKAGE_ERROR_TARGET);
    return 0;
}

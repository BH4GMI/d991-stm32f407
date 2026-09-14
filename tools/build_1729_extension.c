#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    HEADER_SIZE = 64u,
    PROGRAM_ID = 0x17290001u,
    PERMISSION_CALC = 0x0001u
};

static void put_u16(uint8_t *data, uint16_t value)
{
    data[0] = (uint8_t)value;
    data[1] = (uint8_t)(value >> 8u);
}

static void put_u32(uint8_t *data, uint32_t value)
{
    data[0] = (uint8_t)value;
    data[1] = (uint8_t)(value >> 8u);
    data[2] = (uint8_t)(value >> 16u);
    data[3] = (uint8_t)(value >> 24u);
}

static uint32_t crc32(const uint8_t *data, size_t length)
{
    uint32_t crc = 0xffffffffu;
    size_t index;
    for (index = 0u; index < length; ++index) {
        uint8_t bit;
        crc ^= data[index];
        for (bit = 0u; bit < 8u; ++bit) {
            crc = (crc >> 1u) ^ (0xedb88320u & (uint32_t)-(int32_t)(crc & 1u));
        }
    }
    return ~crc;
}

int main(int argc, char **argv)
{
    static const uint8_t code[] = {
        0x01u, 12u, 0u, 0u, 0u, /* PUSH_I32 12 */
        0x01u, 12u, 0u, 0u, 0u, /* PUSH_I32 12 */
        0x04u,                  /* MUL */
        0x01u, 12u, 0u, 0u, 0u, /* PUSH_I32 12 */
        0x04u,                  /* MUL */
        0x01u, 1u, 0u, 0u, 0u,  /* PUSH_I32 1 */
        0x02u,                  /* ADD */
        0x20u, 0u,              /* SYSTEM CALC_EVAL */
        0x00u                   /* HALT */
    };
    static const uint8_t name[] = "1729\xE5\xAE\x9E\xE9\xAA\x8C";
    uint8_t package[HEADER_SIZE + sizeof(code) + sizeof(name) - 1u];
    FILE *file;
    if (argc != 2) return EXIT_FAILURE;
    memset(package, 0, sizeof(package));
    memcpy(package, "D991PRG1", 8u);
    put_u16(package + 8u, 1u);
    put_u16(package + 10u, HEADER_SIZE);
    put_u32(package + 12u, (uint32_t)sizeof(package));
    put_u32(package + 16u, PROGRAM_ID);
    put_u16(package + 20u, 1u);
    put_u16(package + 22u, PERMISSION_CALC);
    put_u32(package + 24u, HEADER_SIZE);
    put_u32(package + 28u, (uint32_t)sizeof(code));
    put_u32(package + 32u, HEADER_SIZE + (uint32_t)sizeof(code));
    put_u16(package + 36u, (uint16_t)(sizeof(name) - 1u));
    put_u16(package + 38u, 0xffffu);
    memcpy(package + HEADER_SIZE, code, sizeof(code));
    memcpy(package + HEADER_SIZE + sizeof(code), name, sizeof(name) - 1u);
    put_u32(package + 48u, crc32(package + HEADER_SIZE, sizeof(package) - HEADER_SIZE));
    file = fopen(argv[1], "wb");
    if (file == NULL) return EXIT_FAILURE;
    if (fwrite(package, 1u, sizeof(package), file) != sizeof(package) || fclose(file) != 0) {
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}

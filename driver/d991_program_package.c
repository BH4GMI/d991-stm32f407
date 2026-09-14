/* !!! 仅供参考,不参与任何构建 !!!
 * 本文件的现行实现是 Rust(rust/crates/),此 C 副本仅作行为参考。
 * 契约以同名 .h 头文件为准;布局由 driver/tests/test_abi_layout.c 锁定。
 * 详见 AGENTS.md「Rust 可移植核心」。
 */
#include "d991_program_package.h"

#include <string.h>

static const uint8_t package_magic[8] = {'D', '9', '9', '1', 'P', 'R', 'G', '1'};

static uint16_t get_u16(const uint8_t *data)
{ return (uint16_t)data[0] | ((uint16_t)data[1] << 8u); }

static uint32_t get_u32(const uint8_t *data)
{
    return (uint32_t)data[0] | ((uint32_t)data[1] << 8u) |
           ((uint32_t)data[2] << 16u) | ((uint32_t)data[3] << 24u);
}

static bool range_valid(uint32_t capacity, uint32_t offset, uint32_t length)
{ return offset <= capacity && length <= capacity - offset; }

static bool read_at(const d991_program_package_reader_t *reader, uint32_t offset,
                    uint8_t *data, size_t length)
{
    return reader != NULL && reader->read != NULL && data != NULL && length <= UINT32_MAX &&
           range_valid(reader->size, offset, (uint32_t)length) &&
           reader->read(reader->context, offset, data, length);
}

static uint32_t crc32_update(uint32_t crc, const uint8_t *data, size_t length)
{
    size_t index;
    uint8_t bit;
    for (index = 0u; index < length; ++index) {
        crc ^= data[index];
        for (bit = 0u; bit < 8u; ++bit) {
            crc = (crc >> 1u) ^ (0xedb88320u & (uint32_t)-(int32_t)(crc & 1u));
        }
    }
    return crc;
}

static d991_program_package_status_t validate_crc(const d991_program_package_reader_t *reader,
                                                   uint32_t offset, uint32_t length,
                                                   uint32_t expected)
{
    uint8_t buffer[256];
    uint32_t crc = 0xffffffffu;
    while (length != 0u) {
        uint32_t chunk = length > sizeof(buffer) ? sizeof(buffer) : length;
        if (!read_at(reader, offset, buffer, chunk)) return D991_PROGRAM_PACKAGE_ERROR_IO;
        crc = crc32_update(crc, buffer, chunk);
        offset += chunk;
        length -= chunk;
    }
    return ~crc == expected ? D991_PROGRAM_PACKAGE_OK : D991_PROGRAM_PACKAGE_ERROR_CRC;
}

static bool utf8_valid(const uint8_t *text, size_t length)
{
    size_t index = 0u;
    while (index < length) {
        uint8_t first = text[index++];
        uint8_t second;
        uint8_t third;
        uint8_t fourth;
        if (first < 0x80u) {
            if (first == 0u) return false;
            continue;
        }
        if (first >= 0xc2u && first <= 0xdfu) {
            if (index >= length) return false;
            second = text[index++];
            if ((second & 0xc0u) != 0x80u) return false;
            continue;
        }
        if (first >= 0xe0u && first <= 0xefu) {
            if (index + 1u >= length) return false;
            second = text[index++];
            third = text[index++];
            if ((second & 0xc0u) != 0x80u ||
                (third & 0xc0u) != 0x80u ||
                (first == 0xe0u && second < 0xa0u) ||
                (first == 0xedu && second >= 0xa0u)) return false;
            continue;
        }
        if (first >= 0xf0u && first <= 0xf4u) {
            if (index + 2u >= length) return false;
            second = text[index++];
            third = text[index++];
            fourth = text[index++];
            if ((second & 0xc0u) != 0x80u ||
                (third & 0xc0u) != 0x80u ||
                (fourth & 0xc0u) != 0x80u ||
                (first == 0xf0u && second < 0x90u) ||
                (first == 0xf4u && second >= 0x90u)) return false;
            continue;
        }
        return false;
    }
    return true;
}

static d991_program_package_status_t package_open_internal(
    d991_program_package_t *package, const d991_program_package_reader_t *reader,
    bool validate_checksum)
{
    uint8_t header[D991_PROGRAM_PACKAGE_HEADER_SIZE];
    d991_program_package_t opened;
    uint32_t declared_size;
    uint32_t name_offset;
    uint16_t name_length;
    d991_program_package_status_t status;
    if (package == NULL || reader == NULL || reader->read == NULL ||
        reader->size < D991_PROGRAM_PACKAGE_HEADER_SIZE ||
        reader->size > D991_PROGRAM_PACKAGE_MAX_SIZE) return D991_PROGRAM_PACKAGE_ERROR_ARGUMENT;
    if (!read_at(reader, 0u, header, sizeof(header))) return D991_PROGRAM_PACKAGE_ERROR_IO;
    if (memcmp(header, package_magic, sizeof(package_magic)) != 0) return D991_PROGRAM_PACKAGE_ERROR_MAGIC;
    if (get_u16(header + 8u) != 1u ||
        get_u16(header + 10u) != D991_PROGRAM_PACKAGE_HEADER_SIZE) {
        return D991_PROGRAM_PACKAGE_ERROR_FORMAT;
    }
    declared_size = get_u32(header + 12u);
    if (declared_size != reader->size) return D991_PROGRAM_PACKAGE_ERROR_BOUNDS;
    if (get_u16(header + 20u) == 0u ||
        get_u16(header + 20u) > D991_PROGRAM_VM_ABI) {
        return D991_PROGRAM_PACKAGE_ERROR_ABI;
    }
    if ((get_u16(header + 22u) & ~D991_PROGRAM_PERMISSION_MASK) != 0u) {
        return D991_PROGRAM_PACKAGE_ERROR_PERMISSION;
    }
    if (get_u32(header + 60u) != 0u) return D991_PROGRAM_PACKAGE_ERROR_FORMAT;
    if (validate_checksum) {
        status = validate_crc(reader, D991_PROGRAM_PACKAGE_HEADER_SIZE,
                              declared_size - D991_PROGRAM_PACKAGE_HEADER_SIZE,
                              get_u32(header + 48u));
        if (status != D991_PROGRAM_PACKAGE_OK) return status;
    }
    memset(&opened, 0, sizeof(opened));
    opened.program_id = get_u32(header + 16u);
    opened.abi = get_u16(header + 20u);
    opened.permissions = get_u16(header + 22u);
    opened.code_offset = get_u32(header + 24u);
    opened.code_length = get_u32(header + 28u);
    name_offset = get_u32(header + 32u);
    name_length = get_u16(header + 36u);
    opened.resource_offset = get_u32(header + 40u);
    opened.resource_length = get_u32(header + 44u);
    opened.ram_size = get_u32(header + 52u);
    opened.stack_words = get_u16(header + 56u);
    opened.call_depth = get_u16(header + 58u);
    if (opened.ram_size == 0u) opened.ram_size = D991_PROGRAM_DEFAULT_RAM_SIZE;
    if (opened.stack_words == 0u) opened.stack_words = D991_PROGRAM_DEFAULT_STACK_WORDS;
    if (opened.call_depth == 0u) opened.call_depth = D991_PROGRAM_DEFAULT_CALL_DEPTH;
    if (opened.ram_size < D991_PROGRAM_MIN_RAM_SIZE) {
        return D991_PROGRAM_PACKAGE_ERROR_FORMAT;
    }
    if (opened.program_id == 0u || opened.code_length == 0u ||
        !range_valid(declared_size, opened.code_offset, opened.code_length) ||
        name_length == 0u || name_length >= D991_PROGRAM_PACKAGE_NAME_CAPACITY ||
        !range_valid(declared_size, name_offset, name_length) ||
        (opened.resource_offset == 0u) != (opened.resource_length == 0u) ||
        (opened.resource_offset != 0u &&
         !range_valid(declared_size, opened.resource_offset, opened.resource_length))) {
        return D991_PROGRAM_PACKAGE_ERROR_BOUNDS;
    }
    if (!read_at(reader, name_offset, (uint8_t *)opened.display_name, name_length)) {
        return D991_PROGRAM_PACKAGE_ERROR_IO;
    }
    if (!utf8_valid((const uint8_t *)opened.display_name, name_length)) return D991_PROGRAM_PACKAGE_ERROR_UTF8;
    opened.display_name[name_length] = '\0';
    *package = opened;
    return D991_PROGRAM_PACKAGE_OK;
}

d991_program_package_status_t d991_program_package_open(
    d991_program_package_t *package, const d991_program_package_reader_t *reader)
{
    return package_open_internal(package, reader, true);
}

d991_program_package_status_t d991_program_package_open_metadata(
    d991_program_package_t *package, const d991_program_package_reader_t *reader)
{
    return package_open_internal(package, reader, false);
}

const char *d991_program_package_status_text(d991_program_package_status_t status)
{
    static const char *const text[] = {
        "OK", "参数错误", "程序读取错误", "程序标识错误", "程序格式错误", "程序校验失败",
        "程序范围错误", "虚拟机版本不兼容", "程序权限非法", "程序名称编码错误"
    };
    return (unsigned)status < sizeof(text) / sizeof(text[0]) ? text[status] : "未知程序错误";
}

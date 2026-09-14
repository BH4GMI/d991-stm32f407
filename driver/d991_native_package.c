#include "d991_native_package.h"

#include <string.h>

static uint32_t read_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8u) |
           ((uint32_t)p[2] << 16u) | ((uint32_t)p[3] << 24u);
}

static uint16_t read_u16(const uint8_t *p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8u);
}

static bool range_valid(uint32_t size, uint32_t offset, uint32_t length)
{
    return offset <= size && length <= size - offset;
}

static uint32_t crc32_update(uint32_t crc, const uint8_t *data, size_t length)
{
    while (length-- != 0u) {
        uint8_t bit;
        crc ^= *data++;
        for (bit = 0u; bit < 8u; ++bit) {
            crc = (crc >> 1u) ^ (0xedb88320u & (uint32_t)-(int32_t)(crc & 1u));
        }
    }
    return crc;
}

static bool valid_utf8(const char *text, size_t capacity)
{
    size_t i = 0u;
    while (i < capacity && text[i] != '\0') {
        uint8_t c = (uint8_t)text[i++];
        uint8_t extra;
        if (c < 0x80u) continue;
        if (c >= 0xc2u && c <= 0xdfu) extra = 1u;
        else if (c >= 0xe0u && c <= 0xefu) extra = 2u;
        else if (c >= 0xf0u && c <= 0xf4u) extra = 3u;
        else return false;
        while (extra-- != 0u) {
            if (i >= capacity || text[i] == '\0' ||
                ((uint8_t)text[i++] & 0xc0u) != 0x80u) return false;
        }
    }
    return i < capacity && text[i] == '\0';
}

d991_native_package_status_t d991_native_package_open(
    d991_native_package_t *package,
    const d991_native_package_reader_t *reader,
    uint16_t target_mask)
{
    uint8_t header[D991_NATIVE_PACKAGE_HEADER_SIZE];
    uint32_t declared_crc;
    uint32_t crc = 0xffffffffu;
    uint32_t offset;
    uint32_t length;
    uint32_t i;

    if (package == NULL || reader == NULL || reader->read == NULL ||
        reader->size < D991_NATIVE_PACKAGE_HEADER_SIZE ||
        reader->size > D991_NATIVE_PACKAGE_MAX_SIZE) {
        return D991_NATIVE_PACKAGE_ERROR_ARGUMENT;
    }
    if (!reader->read(reader->context, 0u, header, sizeof(header))) {
        return D991_NATIVE_PACKAGE_ERROR_IO;
    }
    if (memcmp(header, D991_NATIVE_PACKAGE_MAGIC, 8u) != 0) {
        return D991_NATIVE_PACKAGE_ERROR_MAGIC;
    }
    if (read_u16(header + 8u) != D991_NATIVE_ABI_VERSION) {
        return D991_NATIVE_PACKAGE_ERROR_ABI;
    }
    if ((read_u16(header + 10u) & target_mask) == 0u) {
        return D991_NATIVE_PACKAGE_ERROR_TARGET;
    }

    memset(package, 0, sizeof(*package));
    package->abi = read_u16(header + 8u);
    package->target_mask = read_u16(header + 10u);
    package->program_id = read_u32(header + 12u);
    package->text_offset = read_u32(header + 16u);
    package->text_length = read_u32(header + 20u);
    package->rodata_offset = read_u32(header + 24u);
    package->rodata_length = read_u32(header + 28u);
    package->data_offset = read_u32(header + 32u);
    package->data_length = read_u32(header + 36u);
    package->bss_size = read_u32(header + 40u);
    package->reloc_offset = read_u32(header + 44u);
    package->reloc_count = read_u32(header + 48u);
    package->import_offset = read_u32(header + 52u);
    package->import_count = read_u32(header + 56u);
    package->resource_offset = read_u32(header + 60u);
    package->resource_length = read_u32(header + 64u);
    package->entry_init = read_u32(header + 68u);
    package->entry_event = read_u32(header + 72u);
    package->entry_step = read_u32(header + 76u);
    package->entry_render = read_u32(header + 80u);
    package->entry_shutdown = read_u32(header + 84u);
    package->required_stack = read_u32(header + 88u);
    memcpy(package->display_name, header + 92u,
           D991_NATIVE_PACKAGE_NAME_CAPACITY);
    declared_crc = read_u32(header + 124u);

    if (package->program_id == 0u || package->text_length == 0u ||
        package->required_stack == 0u ||
        !valid_utf8(package->display_name,
                    D991_NATIVE_PACKAGE_NAME_CAPACITY)) {
        return D991_NATIVE_PACKAGE_ERROR_FORMAT;
    }
    if (!range_valid(reader->size, package->text_offset, package->text_length) ||
        !range_valid(reader->size, package->rodata_offset, package->rodata_length) ||
        !range_valid(reader->size, package->data_offset, package->data_length) ||
        !range_valid(reader->size, package->resource_offset,
                     package->resource_length)) {
        return D991_NATIVE_PACKAGE_ERROR_BOUNDS;
    }
    if (package->reloc_count > UINT32_MAX / D991_NATIVE_RELOCATION_RECORD_SIZE ||
        package->import_count > UINT32_MAX / 4u ||
        !range_valid(reader->size, package->reloc_offset,
                     package->reloc_count * D991_NATIVE_RELOCATION_RECORD_SIZE) ||
        !range_valid(reader->size, package->import_offset,
                     package->import_count * 4u)) {
        return D991_NATIVE_PACKAGE_ERROR_BOUNDS;
    }
    if (package->entry_init >= package->text_length ||
        package->entry_step >= package->text_length ||
        package->entry_render >= package->text_length ||
        package->entry_shutdown >= package->text_length ||
        (package->entry_event != UINT32_MAX &&
         package->entry_event >= package->text_length)) {
        return D991_NATIVE_PACKAGE_ERROR_FORMAT;
    }

    for (i = 0u; i < 6u; ++i) {
        if (i == 0u) { offset = package->text_offset; length = package->text_length; }
        else if (i == 1u) { offset = package->rodata_offset; length = package->rodata_length; }
        else if (i == 2u) { offset = package->data_offset; length = package->data_length; }
        else if (i == 3u) { offset = package->reloc_offset; length = package->reloc_count * D991_NATIVE_RELOCATION_RECORD_SIZE; }
        else if (i == 4u) { offset = package->import_offset; length = package->import_count * 4u; }
        else { offset = package->resource_offset; length = package->resource_length; }
        while (length != 0u) {
            uint8_t block[64];
            size_t chunk = length > sizeof(block) ? sizeof(block) : length;
            if (!reader->read(reader->context, offset, block, chunk)) {
                return D991_NATIVE_PACKAGE_ERROR_IO;
            }
            crc = crc32_update(crc, block, chunk);
            offset += (uint32_t)chunk;
            length -= (uint32_t)chunk;
        }
    }
    crc = ~crc;
    if (crc != declared_crc) return D991_NATIVE_PACKAGE_ERROR_CRC;
    return D991_NATIVE_PACKAGE_OK;
}

static uint16_t load_u16(const uint8_t *data)
{
    return (uint16_t)data[0] | ((uint16_t)data[1] << 8u);
}

static uint32_t load_u32(const uint8_t *data)
{
    return (uint32_t)data[0] | ((uint32_t)data[1] << 8u) |
           ((uint32_t)data[2] << 16u) | ((uint32_t)data[3] << 24u);
}

static void store_u16(uint8_t *data, uint16_t value)
{
    data[0] = (uint8_t)value;
    data[1] = (uint8_t)(value >> 8u);
}

static void store_u32(uint8_t *data, uint32_t value)
{
    data[0] = (uint8_t)value;
    data[1] = (uint8_t)(value >> 8u);
    data[2] = (uint8_t)(value >> 16u);
    data[3] = (uint8_t)(value >> 24u);
}

static bool patch_thumb_branch(uint8_t *patch, uintptr_t place,
                               uintptr_t target, int32_t addend,
                               bool jump)
{
    int64_t displacement = (int64_t)target + addend - (int64_t)place;
    int32_t encoded;
    uint32_t imm25;
    uint32_t sign;
    uint32_t i1;
    uint32_t i2;
    uint32_t j1;
    uint32_t j2;
    uint16_t first;
    uint16_t second;
    if ((displacement & 1) != 0 || displacement < -16777216ll ||
        displacement > 16777214ll) return false;
    encoded = (int32_t)(displacement >> 1);
    imm25 = (uint32_t)encoded & 0x00ffffffu;
    sign = (imm25 >> 23u) & 1u;
    i1 = (imm25 >> 22u) & 1u;
    i2 = (imm25 >> 21u) & 1u;
    j1 = ((~(i1 ^ sign)) & 1u);
    j2 = ((~(i2 ^ sign)) & 1u);
    first = (uint16_t)(0xf000u | (sign << 10u) |
                       ((imm25 >> 11u) & 0x03ffu));
    second = (uint16_t)((jump ? 0x9000u : 0xd000u) |
                        (j1 << 13u) | (j2 << 11u) |
                        (imm25 & 0x07ffu));
    store_u16(patch, first);
    store_u16(patch + 2u, second);
    return true;
}

d991_native_package_status_t d991_native_package_apply_relocations(
    const d991_native_package_t *package,
    const d991_native_package_reader_t *reader,
    const d991_native_image_t *loaded,
    d991_native_import_resolver_fn resolver,
    void *resolver_context)
{
    uint32_t index;
    uint8_t record[D991_NATIVE_RELOCATION_RECORD_SIZE];
    if (package == NULL || reader == NULL || reader->read == NULL ||
        loaded == NULL || loaded->image == NULL || resolver == NULL) {
        return D991_NATIVE_PACKAGE_ERROR_ARGUMENT;
    }
    for (index = 0u; index < package->reloc_count; ++index) {
        uint32_t patch_offset;
        uint16_t type;
        uint16_t import_index;
        int32_t addend;
        uint8_t *patch;
        uint32_t import_id;
        uintptr_t target;
        uint32_t import_offset;
        if (!reader->read(reader->context,
                          package->reloc_offset + index *
                          D991_NATIVE_RELOCATION_RECORD_SIZE,
                          record, sizeof(record))) {
            return D991_NATIVE_PACKAGE_ERROR_IO;
        }
        patch_offset = load_u32(record);
        type = load_u16(record + 4u);
        import_index = load_u16(record + 6u);
        addend = (int32_t)load_u32(record + 8u);
        if (patch_offset > loaded->total_size ||
            (type == D991_NATIVE_RELOC_ABS32 &&
             loaded->total_size - patch_offset < 4u) ||
            ((type == D991_NATIVE_RELOC_THM_CALL ||
              type == D991_NATIVE_RELOC_THM_JUMP24) &&
             loaded->total_size - patch_offset < 4u)) {
            return D991_NATIVE_PACKAGE_ERROR_RELOCATIONS;
        }
        import_offset = package->import_offset + (uint32_t)import_index * 4u;
        if (import_index >= package->import_count ||
            !reader->read(reader->context, import_offset, record, 4u)) {
            return D991_NATIVE_PACKAGE_ERROR_IMPORTS;
        }
        import_id = load_u32(record);
        target = resolver(resolver_context, import_id);
        if (target == (uintptr_t)0u) return D991_NATIVE_PACKAGE_ERROR_IMPORTS;
        patch = loaded->image + patch_offset;
        if (type == D991_NATIVE_RELOC_ABS32) {
            store_u32(patch, (uint32_t)((uintptr_t)target + addend));
        } else if (type == D991_NATIVE_RELOC_THM_CALL) {
            if (!patch_thumb_branch(patch, (uintptr_t)patch,
                                    target, addend, false)) {
                return D991_NATIVE_PACKAGE_ERROR_RELOCATIONS;
            }
        } else if (type == D991_NATIVE_RELOC_THM_JUMP24) {
            if (!patch_thumb_branch(patch, (uintptr_t)patch,
                                    target, addend, true)) {
                return D991_NATIVE_PACKAGE_ERROR_RELOCATIONS;
            }
        } else {
            return D991_NATIVE_PACKAGE_ERROR_RELOCATIONS;
        }
    }
    return D991_NATIVE_PACKAGE_OK;
}

const char *d991_native_package_status_text(
    d991_native_package_status_t status)
{
    static const char *const text[] = {
        "OK", "Argument error", "I/O error", "Magic mismatch",
        "Format error", "CRC mismatch", "Bounds error", "ABI mismatch",
        "Target mismatch", "Import table error", "Relocation error",
        "UTF-8 error"
    };
    return (unsigned)status < sizeof(text) / sizeof(text[0]) ? text[status] :
           "Unknown native package error";
}

static bool copy_range(const d991_native_package_reader_t *reader,
                       uint32_t offset, uint8_t *destination, uint32_t length)
{
    uint8_t block[128];
    while (length != 0u) {
        size_t chunk = length > sizeof(block) ? sizeof(block) : length;
        if (!reader->read(reader->context, offset, block, chunk)) return false;
        memcpy(destination, block, chunk);
        offset += (uint32_t)chunk;
        destination += chunk;
        length -= (uint32_t)chunk;
    }
    return true;
}

d991_native_package_status_t d991_native_package_load_image(
    const d991_native_package_t *package,
    const d991_native_package_reader_t *reader,
    uint8_t *image, size_t image_size,
    d991_native_image_t *loaded)
{
    uint32_t text_base;
    uint32_t rodata_base;
    uint32_t data_base;
    uint32_t bss_base;
    uint32_t total;

    if (package == NULL || reader == NULL || reader->read == NULL ||
        image == NULL || loaded == NULL) return D991_NATIVE_PACKAGE_ERROR_ARGUMENT;
    if (package->text_length > UINT32_MAX - 3u) {
        return D991_NATIVE_PACKAGE_ERROR_BOUNDS;
    }
    text_base = 0u;
    rodata_base = (package->text_length + 3u) & ~3u;
    if (package->rodata_length > UINT32_MAX - rodata_base) {
        return D991_NATIVE_PACKAGE_ERROR_BOUNDS;
    }
    data_base = (rodata_base + package->rodata_length + 3u) & ~3u;
    if (package->data_length > UINT32_MAX - data_base) {
        return D991_NATIVE_PACKAGE_ERROR_BOUNDS;
    }
    bss_base = (data_base + package->data_length + 3u) & ~3u;
    if (package->bss_size > UINT32_MAX - bss_base) {
        return D991_NATIVE_PACKAGE_ERROR_BOUNDS;
    }
    total = bss_base + package->bss_size;
    if ((size_t)total > image_size) return D991_NATIVE_PACKAGE_ERROR_BOUNDS;
    memset(image, 0, total);
    if (!copy_range(reader, package->text_offset, image + text_base,
                    package->text_length) ||
        !copy_range(reader, package->rodata_offset, image + rodata_base,
                    package->rodata_length) ||
        !copy_range(reader, package->data_offset, image + data_base,
                    package->data_length)) {
        memset(image, 0, total);
        return D991_NATIVE_PACKAGE_ERROR_IO;
    }
    loaded->image = image;
    loaded->image_size = image_size;
    loaded->text_base = text_base;
    loaded->rodata_base = rodata_base;
    loaded->data_base = data_base;
    loaded->bss_base = bss_base;
    loaded->total_size = total;
    return D991_NATIVE_PACKAGE_OK;
}

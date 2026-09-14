#include "d991_tf_font.h"

#include <string.h>

#define D991_TF_FONT_HEADER_SIZE 16u
#define D991_TF_FONT_RECORD_SIZE 28u

uint32_t d991_debug_tf_font_open_status;
uint32_t d991_debug_tf_font_glyph_count;
uint32_t d991_debug_tf_font_read_failures;

static d991_tf_font_sector_cache_t *sector_cache_line(
    d991_tf_font_t *font, uint32_t base)
{
    d991_tf_font_sector_cache_t *oldest = &font->sector_cache[0];
    uint32_t index;
    for (index = 0u; index < D991_TF_FONT_SECTOR_CACHE_LINES; ++index) {
        d991_tf_font_sector_cache_t *line = &font->sector_cache[index];
        if (line->valid && line->base == base) {
            line->stamp = ++font->sector_cache_stamp;
            return line;
        }
        if (!line->valid) oldest = line;
        else if (oldest->valid && line->stamp < oldest->stamp) oldest = line;
    }
    return oldest;
}

static bool read_cached(d991_tf_font_t *font, uint32_t offset,
                        uint8_t *data, uint32_t length)
{
    while (length != 0u) {
        uint32_t base = offset & ~(D991_TF_FONT_SECTOR_SIZE - 1u);
        uint32_t within = offset - base;
        uint32_t chunk;
        d991_tf_font_sector_cache_t *line = sector_cache_line(font, base);
        if (!line->valid || line->base != base) {
            UINT read_count = 0u;
            uint32_t available;
            if (base >= f_size(&font->file)) return false;
            available = f_size(&font->file) - base;
            if (available > D991_TF_FONT_SECTOR_SIZE) {
                available = D991_TF_FONT_SECTOR_SIZE;
            }
            line->valid = false;
            if (f_lseek(&font->file, base) != FR_OK ||
                f_read(&font->file, line->data, (UINT)available,
                       &read_count) != FR_OK || read_count != available) {
                return false;
            }
            line->base = base;
            line->length = available;
            line->stamp = ++font->sector_cache_stamp;
            line->valid = true;
        }
        if (within >= line->length) return false;
        chunk = line->length - within;
        if (chunk > length) chunk = length;
        memcpy(data, line->data + within, chunk);
        data += chunk;
        offset += chunk;
        length -= chunk;
    }
    return true;
}

static bool read_record(d991_tf_font_t *font, uint32_t offset,
                        uint8_t record[D991_TF_FONT_RECORD_SIZE])
{
    if (font == NULL || record == NULL) return false;
    return read_cached(font, offset, record, D991_TF_FONT_RECORD_SIZE);
}

static uint16_t read_u16_le(const uint8_t *data)
{
    return (uint16_t)data[0] | ((uint16_t)data[1] << 8u);
}

static uint32_t read_u32_le(const uint8_t *data)
{
    return (uint32_t)data[0] | ((uint32_t)data[1] << 8u) |
           ((uint32_t)data[2] << 16u) | ((uint32_t)data[3] << 24u);
}

static bool fallback_read(const d991_tf_font_t *font, uint32_t codepoint,
                          calculator_ui_glyph_t *glyph)
{
    return font->fallback != NULL && font->fallback->read_glyph != NULL &&
           font->fallback->read_glyph(font->fallback->context, codepoint, glyph);
}

static d991_tf_font_cache_entry_t *cache_slot(d991_tf_font_t *font)
{
    d991_tf_font_cache_entry_t *oldest = &font->cache[0];
    uint32_t index;
    for (index = 0u; index < D991_TF_FONT_CACHE_SIZE; ++index) {
        if (!font->cache[index].valid) return &font->cache[index];
        if (font->cache[index].age < oldest->age) oldest = &font->cache[index];
    }
    return oldest;
}

static bool tf_read_glyph(void *context, uint32_t codepoint,
                          calculator_ui_glyph_t *glyph)
{
    d991_tf_font_t *font = context;
    uint32_t low = 0u;
    uint32_t high;
    uint32_t index;
    uint8_t record[D991_TF_FONT_RECORD_SIZE];
    if (font == NULL || glyph == NULL || !font->open) return false;
    for (index = 0u; index < D991_TF_FONT_CACHE_SIZE; ++index) {
        if (font->cache[index].valid &&
            font->cache[index].codepoint == codepoint) {
            font->cache[index].age = ++font->age;
            *glyph = font->cache[index].glyph;
            return true;
        }
    }

    high = font->glyph_count;
    while (low < high) {
        uint32_t middle = low + (high - low) / 2u;
        uint32_t found;
        if (!read_record(font,
                         D991_TF_FONT_HEADER_SIZE + middle * D991_TF_FONT_RECORD_SIZE,
                         record)) {
            ++d991_debug_tf_font_read_failures;
            break;
        }
        found = read_u32_le(record);
        if (found < codepoint) low = middle + 1u;
        else if (found > codepoint) high = middle;
        else {
            d991_tf_font_cache_entry_t *slot;
            if (!calculator_ui_unpack_msb_glyph(record + 4u, 12u, 12u, 12u,
                                                glyph)) break;
            slot = cache_slot(font);
            slot->codepoint = codepoint;
            slot->age = ++font->age;
            slot->glyph = *glyph;
            slot->valid = true;
            return true;
        }
    }
    return fallback_read(font, codepoint, glyph);
}

bool d991_tf_font_open(d991_tf_font_t *font, const char *path,
                       const calculator_ui_font_provider_t *fallback)
{
    uint8_t header[D991_TF_FONT_HEADER_SIZE];
    FRESULT file_status;
    UINT read_count = 0u;
    d991_debug_tf_font_open_status = 0u;
    d991_debug_tf_font_glyph_count = 0u;
    d991_debug_tf_font_read_failures = 0u;
    if (font == NULL || path == NULL) {
        d991_debug_tf_font_open_status = 1u;
        return false;
    }
    memset(font, 0, sizeof(*font));
    font->fallback = fallback;
    file_status = f_open(&font->file, path, FA_READ);
    if (file_status != FR_OK) {
        d991_debug_tf_font_open_status = 0x100u + (uint32_t)file_status;
        return false;
    }
    font->clmt[0] = D991_TF_FONT_CLMT_WORDS;
    font->file.cltbl = font->clmt;
    if (f_lseek(&font->file, CREATE_LINKMAP) != FR_OK) {
        /* Highly fragmented files can exceed the bounded table. Normal
         * FatFs seeking remains a correct fallback. */
        font->file.cltbl = NULL;
    }
    if (f_lseek(&font->file, 0u) != FR_OK ||
        f_read(&font->file, header, sizeof(header), &read_count) != FR_OK ||
        read_count != sizeof(header)) {
        d991_debug_tf_font_open_status = 0x200u + read_count;
        (void)f_close(&font->file);
        return false;
    }
    if (memcmp(header, "VWF1", 4u) != 0 || read_u16_le(header + 4u) != 1u ||
        header[6] != 12u || header[7] != 12u ||
        read_u16_le(header + 8u) != D991_TF_FONT_RECORD_SIZE) {
        d991_debug_tf_font_open_status = 0x300u;
        (void)f_close(&font->file);
        return false;
    }
    font->glyph_count = read_u32_le(header + 12u);
    if (font->glyph_count == 0u ||
        f_size(&font->file) != D991_TF_FONT_HEADER_SIZE +
                               font->glyph_count * D991_TF_FONT_RECORD_SIZE) {
        d991_debug_tf_font_open_status = 0x400u;
        (void)f_close(&font->file);
        return false;
    }
    font->provider.context = font;
    font->provider.read_glyph = tf_read_glyph;
    font->open = true;
    d991_debug_tf_font_open_status = 4u;
    d991_debug_tf_font_glyph_count = font->glyph_count;
    return true;
}

void d991_tf_font_close(d991_tf_font_t *font)
{
    if (font == NULL) return;
    if (font->open) (void)f_close(&font->file);
    font->open = false;
}

const calculator_ui_font_provider_t *d991_tf_font_provider(d991_tf_font_t *font)
{
    return font != NULL && font->open ? &font->provider : NULL;
}

#ifndef D991_TF_FONT_H
#define D991_TF_FONT_H

#include "calculator_ui_font.h"
#include "ff.h"

#include <stdbool.h>
#include <stdint.h>

#define D991_TF_FONT_CACHE_SIZE 128u
#define D991_TF_FONT_SECTOR_SIZE 512u
#define D991_TF_FONT_SECTOR_CACHE_LINES 3u
#define D991_TF_FONT_CLMT_WORDS 32u

extern uint32_t d991_debug_tf_font_open_status;
extern uint32_t d991_debug_tf_font_glyph_count;
extern uint32_t d991_debug_tf_font_read_failures;

typedef struct {
    uint32_t codepoint;
    uint32_t age;
    calculator_ui_glyph_t glyph;
    bool valid;
} d991_tf_font_cache_entry_t;

typedef struct {
    uint8_t data[D991_TF_FONT_SECTOR_SIZE];
    uint32_t base;
    uint32_t length;
    uint32_t stamp;
    bool valid;
} d991_tf_font_sector_cache_t;

typedef struct {
    FIL file;
    const calculator_ui_font_provider_t *fallback;
    calculator_ui_font_provider_t provider;
    d991_tf_font_cache_entry_t cache[D991_TF_FONT_CACHE_SIZE];
    d991_tf_font_sector_cache_t
        sector_cache[D991_TF_FONT_SECTOR_CACHE_LINES];
    DWORD clmt[D991_TF_FONT_CLMT_WORDS];
    uint32_t sector_cache_stamp;
    uint32_t glyph_count;
    uint32_t age;
    bool open;
} d991_tf_font_t;

bool d991_tf_font_open(d991_tf_font_t *font, const char *path,
                       const calculator_ui_font_provider_t *fallback);
void d991_tf_font_close(d991_tf_font_t *font);
const calculator_ui_font_provider_t *d991_tf_font_provider(d991_tf_font_t *font);

#endif

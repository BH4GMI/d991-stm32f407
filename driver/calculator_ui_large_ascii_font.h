#ifndef CALCULATOR_UI_LARGE_ASCII_FONT_H
#define CALCULATOR_UI_LARGE_ASCII_FONT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Calculate-screen ASCII glyphs.  Digits and letters come from the 6x13
   alphanumeric pixel font (13-row cell, top-left aligned, baseline on
   row 9, rows 10..12 reserved for descenders); per-glyph height + y_offset
   crop that reserved space away (y_offset = rows below the baseline, so
   ink bottom sits on baseline + y_offset).  Punctuation keeps the earlier
   VonwaonBitmap-12px forms (11-row cell, baseline = last row).  The
   midline signs + - = and the x/division signs are hand-drawn on the
   10-row digit band; the font's own symbol forms are not used. */
typedef struct {
    uint8_t width;
    uint8_t advance;
    uint8_t height;
    int8_t y_offset;
    uint16_t rows[13];
} calculator_ui_large_glyph_t;

const calculator_ui_large_glyph_t *calculator_ui_large_ascii_glyph(
    uint32_t codepoint);

#ifdef __cplusplus
}
#endif

#endif

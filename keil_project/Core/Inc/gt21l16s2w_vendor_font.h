#ifndef GT21L16S2W_VENDOR_FONT_H
#define GT21L16S2W_VENDOR_FONT_H

#include "gt21l16s2w_font.h"

bool gt21l16s2w_vendor_font_create(
    gt21l16s2w_font_t *font, gt21l16s2w_t *device,
    const calculator_ui_font_provider_t *fallback);

#endif

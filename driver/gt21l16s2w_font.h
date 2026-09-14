#ifndef GT21L16S2W_FONT_H
#define GT21L16S2W_FONT_H

#include "calculator_ui_font.h"
#include "gt21l16s2w.h"

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef bool (*gt21l16s2w_unicode_to_gb2312_fn)(void *context,
                                                 uint16_t unicode,
                                                 uint8_t gb2312[2]);
typedef bool (*gt21l16s2w_read_12x12_fn)(void *context,
                                         const uint8_t gb2312[2],
                                         uint8_t packed[24]);

typedef struct {
    void *context;
    gt21l16s2w_unicode_to_gb2312_fn unicode_to_gb2312;
    gt21l16s2w_read_12x12_fn read_12x12;
} gt21l16s2w_font_api_t;

typedef struct {
    gt21l16s2w_t *device;
    gt21l16s2w_font_api_t api;
    const calculator_ui_font_provider_t *fallback;
    calculator_ui_font_provider_t provider;
} gt21l16s2w_font_t;

bool gt21l16s2w_font_create(gt21l16s2w_font_t *font,
                             gt21l16s2w_t *device,
                             const gt21l16s2w_font_api_t *api,
                             const calculator_ui_font_provider_t *fallback);
const calculator_ui_font_provider_t *gt21l16s2w_font_provider(
    gt21l16s2w_font_t *font);

#ifdef __cplusplus
}
#endif

#endif

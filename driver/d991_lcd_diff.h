#ifndef D991_LCD_DIFF_H
#define D991_LCD_DIFF_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* One half-open dirty interval for each of the eight 192-byte LCD pages.
   Empty pages have first=end=0. Frames contain all 64 raw rows, icons included. */
typedef struct { uint16_t first,end; } d991_lcd_diff_span_t;
typedef struct { d991_lcd_diff_span_t pages[8]; } d991_lcd_diff_plan_t;
void d991_ui_lcd_diff(const uint8_t *current,const uint8_t *sent,d991_lcd_diff_plan_t *out);
/* OR a 192x64 page-major source into a canvas; stride >=192 bytes/page.
 * Source and destination storage must be separate. Padding is untouched. */
void d991_ui_lcd_or(uint8_t *destination,uint16_t stride,const uint8_t *source);
#ifdef __cplusplus
}
#endif
#endif

#ifndef D991_INK_LAYOUT_H
#define D991_INK_LAYOUT_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Inclusive visible-ink extrema, relative to the run's pen and baseline.
   Alignment 0=start, 1=center, 2=end. Output is relative to the box origin. */
typedef struct {
    uint16_t width,height;
    int16_t left,top,right,bottom;
    uint8_t horizontal,vertical;
} d991_ink_layout_input_t;
typedef struct {int16_t x,baseline;uint8_t fits;} d991_ink_layout_t;
void d991_ui_align_ink(const d991_ink_layout_input_t *input,d991_ink_layout_t *out);
#ifdef __cplusplus
}
#endif
#endif

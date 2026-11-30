#ifndef D991_PLOT_NAV_H
#define D991_PLOT_NAV_H
#include <stdint.h>
enum {D991_PLOT_NONE=0,D991_PLOT_ZOOM_IN,D991_PLOT_ZOOM_OUT,
 D991_PLOT_PREV,D991_PLOT_NEXT,D991_PLOT_LEFT,D991_PLOT_RIGHT,
 D991_PLOT_UP,D991_PLOT_DOWN,D991_PLOT_TOGGLE,D991_PLOT_RESET,
 D991_PLOT_VIEW,D991_PLOT_BACK,D991_PLOT_HELP};
/* Logical control-native key numbers; never raw keyboard timing/events. */
uint8_t d991_ui_plot_action(uint8_t key,uint8_t character,uint8_t pan);
/* Root-locus points are independent: cover the whole gain range first, then
 * fill dyadic gaps. Returns a permutation of the unchanged 2^n+1 point grid. */
uint32_t d991_ui_plot_sample_index(uint32_t completed,uint32_t samples);
#endif

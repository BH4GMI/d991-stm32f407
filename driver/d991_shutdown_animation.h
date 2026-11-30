#ifndef D991_SHUTDOWN_ANIMATION_H
#define D991_SHUTDOWN_ANIMATION_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Fixed power-off card: frames are baked from the emulator capture by
 * tools/generate_shutdown_frames.py; the firmware only decodes them. */
uint8_t d991_shutdown_animation_steps(void);
uint16_t d991_shutdown_animation_delay_ms(uint8_t step);
bool d991_shutdown_animation_decode(uint8_t step, uint8_t *framebuffer,
                                    uint16_t size);

#ifdef __cplusplus
}
#endif

#endif

/* Playback of the fixed power-off card; see tools/generate_shutdown_frames.py.
 * The frames are run-length encoded at build time, so this file only decodes
 * into the caller's 192x64 framebuffer and exposes the dwell time. */
#include "d991_shutdown_animation.h"

#include <stddef.h>

#include "d991_shutdown_frames.h"

_Static_assert(D991_SHUTDOWN_STEP_COUNT ==
                   sizeof(d991_shutdown_delays_ms) / sizeof(d991_shutdown_delays_ms[0]),
               "shutdown sequence and dwell table must have the same length");
_Static_assert(D991_SHUTDOWN_STEP_COUNT == sizeof(d991_shutdown_sequence),
               "shutdown sequence and dwell table must have the same length");

uint8_t d991_shutdown_animation_steps(void)
{
    return (uint8_t)D991_SHUTDOWN_STEP_COUNT;
}

uint16_t d991_shutdown_animation_delay_ms(uint8_t step)
{
    if (step >= D991_SHUTDOWN_STEP_COUNT) return 0u;
    return d991_shutdown_delays_ms[step];
}

bool d991_shutdown_animation_decode(uint8_t step, uint8_t *framebuffer,
                                    uint16_t size)
{
    const uint8_t *source;
    uint16_t written = 0u;
    uint8_t index;

    if (framebuffer == NULL || size < D991_SHUTDOWN_FRAME_BYTES ||
        step >= D991_SHUTDOWN_STEP_COUNT) return false;
    index = d991_shutdown_sequence[step];
    if (index >= D991_SHUTDOWN_FRAME_COUNT) return false;
    source = d991_shutdown_frames[index];
    for (;;) {
        uint16_t count = (uint16_t)(source[0] | ((uint16_t)source[1] << 8u));
        uint8_t value;
        if (count == 0u) break;
        source += 2;
        value = *source++;
        if (written + count > D991_SHUTDOWN_FRAME_BYTES) return false;
        for (uint16_t offset = 0u; offset < count; ++offset)
            framebuffer[written++] = value;
    }
    return written == D991_SHUTDOWN_FRAME_BYTES;
}

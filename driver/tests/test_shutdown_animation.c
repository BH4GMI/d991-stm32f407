/* Locks the baked power-off card: sequence length, dwell table, decoded
 * contents and argument handling. Regenerating the frames intentionally
 * requires updating the hashes in this file. */
#include "d991_shutdown_animation.h"

#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#define FRAME_BYTES 1536u

static uint32_t fnv1a(const uint8_t *data, size_t size)
{
    uint32_t hash = 2166136261u;
    for (size_t index = 0u; index < size; ++index) {
        hash ^= data[index];
        hash *= 16777619u;
    }
    return hash;
}

static unsigned black_pixels(const uint8_t *frame)
{
    unsigned count = 0u;
    for (size_t index = 0u; index < FRAME_BYTES; ++index) {
        uint8_t byte = frame[index];
        while (byte != 0u) {
            count += byte & 1u;
            byte >>= 1u;
        }
    }
    return count;
}

int main(void)
{
    uint8_t frame[FRAME_BYTES];
    uint8_t scratch[FRAME_BYTES];

    assert(d991_shutdown_animation_steps() == 1u);
    assert(d991_shutdown_animation_delay_ms(0u) == 660u);
    assert(d991_shutdown_animation_decode(0u, frame, sizeof(frame)));
    assert(fnv1a(frame, sizeof(frame)) == 0xee950eebu);
    assert(black_pixels(frame) == 3345u);
    /* Read pixels in LCD page order and check the margins of the logo. */
    for (unsigned page = 0u; page < 8u; ++page) {
        for (unsigned x = 0u; x < 192u; ++x) {
            if (page < 2u || page >= 6u || x < 4u || x >= 188u)
                assert(frame[page * 192u + x] == 0u);
        }
    }
    assert(d991_shutdown_animation_decode(0u, scratch, sizeof(scratch)));
    for (size_t index = 0u; index < FRAME_BYTES; ++index)
        assert(scratch[index] == frame[index]);
    assert(d991_shutdown_animation_delay_ms(1u) == 0u);
    assert(!d991_shutdown_animation_decode(1u, frame, sizeof(frame)));
    assert(!d991_shutdown_animation_decode(0u, frame, FRAME_BYTES - 1u));
    assert(!d991_shutdown_animation_decode(0u, NULL, sizeof(frame)));
    puts("shutdown animation: ok");
    return 0;
}

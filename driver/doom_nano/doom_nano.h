#ifndef DOOM_NANO_H
#define DOOM_NANO_H

/* doom-nano raycaster ported to the D991 192x64 1bpp LCD.
 * Based on https://github.com/daveruiz/doom-nano (Arduino ATmega328P).
 * Deviations from upstream: float instead of double math, 192px wide
 * framebuffer, static entities dropped (never spawned upstream), sound
 * dropped (no buzzer), plus GAME OVER / LEVEL CLEAR screens. All mutable
 * state lives in one caller-allocated block so the firmware can keep zero
 * permanent .bss cost and host the state in its reusable memory pool. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* LCD graphics geometry. The framebuffer is page-major: index =
 * (y >> 3) * DOOM_SCREEN_WIDTH + x, bit 1 << (y & 7), 1 = black ink.
 * Row 0 holds the status icons and is never touched; the raycaster view is
 * y = 1..55 and the HUD strip is y = 56..62. */
#define DOOM_SCREEN_WIDTH        192u
#define DOOM_FRAMEBUFFER_STRIDE  192u
#define DOOM_VIEW_Y0             1u
#define DOOM_RENDER_HEIGHT       55u
#define DOOM_HUD_Y               56u
#define DOOM_RES_DIVIDER         2u
#define DOOM_ZBUFFER_SIZE        (DOOM_SCREEN_WIDTH / DOOM_RES_DIVIDER)

typedef struct {
    float x;
    float y;
} DoomCoords;

typedef struct {
    DoomCoords pos;
    DoomCoords dir;
    DoomCoords plane;
    float velocity;
    uint8_t health;
    uint8_t keys;
} DoomPlayer;

typedef struct {
    uint16_t uid;
    DoomCoords pos;
    uint8_t state;
    uint8_t health;   /* fireballs: movement angle index */
    uint8_t distance; /* * 20, upstream DISTANCE_MULTIPLIER */
    uint8_t timer;
} DoomEntity;

/* Scenes. */
#define DOOM_SCENE_TITLE 0u
#define DOOM_SCENE_PLAY  1u
#define DOOM_SCENE_DEAD  2u
#define DOOM_SCENE_WIN   3u

/* Input bits (doom_nano_key maps matrix keys onto these). */
#define DOOM_KEY_LEFT  0x01u
#define DOOM_KEY_RIGHT 0x02u
#define DOOM_KEY_UP    0x04u
#define DOOM_KEY_DOWN  0x08u
#define DOOM_KEY_FIRE  0x10u

struct DoomState {
    uint8_t scene;
    uint8_t input;
    uint8_t flash_screen;
    uint8_t fade;
    bool gun_fired;
    int8_t gun_pos;
    float view_height;
    float jogging;
    float delta;      /* elapsed / frame-time, clamped by doom_nano_frame */
    uint16_t kills;
    uint32_t start_ms;
    uint32_t last_frame_ms;
    uint32_t last_timer_ms;
    uint32_t next_frame_ms; /* host 60 FPS cadence anchor */
    uint32_t end_ms;
    DoomPlayer player;
    DoomEntity entity[10u];             /* DOOM_MAX_ENTITIES */
    uint8_t num_entities;
    uint8_t zbuffer[DOOM_ZBUFFER_SIZE];
};

typedef struct DoomState DoomState;

/* Byte size to allocate for one game instance (pool blocks are zeroed). */
size_t doom_nano_state_size(void);

/* Full reset to the title screen. */
void doom_nano_init(DoomState *state, uint32_t now_ms);

/* Matrix key event in D991 row/column coding. Movement keys follow a
 * WASD-like inverted T on the number block: 4 (row 6 col 0) = turn left,
 * 6 (row 6 col 2) = turn right, 8 (row 5 col 1) = forward,
 * 5 (row 6 col 1) = backward. Fire on 11 (=/CALC) and 84 (=). */
void doom_nano_key(DoomState *state, uint8_t row, uint8_t column,
                   bool pressed);

/* Advance and render one frame into the page-major framebuffer. Intended to
 * be called on a fixed ~60 FPS cadence; movement is scaled by the elapsed
 * time so slower frames stay consistent. */
void doom_nano_frame(DoomState *state, uint32_t now_ms,
                     uint8_t *framebuffer);

#endif /* DOOM_NANO_H */

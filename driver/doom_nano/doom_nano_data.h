/*
 * Data assets ported from daveruiz/doom-nano (Arduino) for the D991 192x64 1bpp LCD.
 * Extern declarations for every const array defined in doom_nano_data.c.
 * Sprite geometry macros are carried over from upstream sprites.h so the
 * arrays stay usable without the original AVR header.
 */
#ifndef DOOM_NANO_DATA_H
#define DOOM_NANO_DATA_H

#include <stdint.h>

/* Level geometry (upstream constants.h):
 * LEVEL_WIDTH = 64, LEVEL_HEIGHT = 57, LEVEL_SIZE = LEVEL_WIDTH / 2 * LEVEL_HEIGHT */
#define DOOM_LEVEL_SIZE 1824

/* Font geometry (upstream sprites.h) */
#define bmp_font_width  24  /* in bytes */
#define bmp_font_height 6
#define CHAR_WIDTH       4
#define CHAR_HEIGHT      6

/* Sprite geometry (upstream sprites.h) */
#define BMP_LOGO_WIDTH  72
#define BMP_LOGO_HEIGHT 47
#define BMP_GUN_WIDTH   32
#define BMP_GUN_HEIGHT  32
#define BMP_FIRE_WIDTH  24
#define BMP_FIRE_HEIGHT 20
#define BMP_IMP_WIDTH   32
#define BMP_IMP_HEIGHT  32
#define BMP_IMP_COUNT   5
#define BMP_FIREBALL_WIDTH 16
#define BMP_FIREBALL_HEIGHT 16
#define BMP_DOOR_WIDTH    32
#define BMP_DOOR_HEIGHT   32
#define BMP_ITEMS_WIDTH   16
#define BMP_ITEMS_HEIGHT  16
#define BMP_ITEMS_COUNT   2

/* Gradient (dither) geometry (upstream sprites.h) */
#define GRADIENT_WIDTH  2
#define GRADIENT_HEIGHT 8
#define GRADIENT_COUNT  8
#define GRADIENT_WHITE  7
#define GRADIENT_BLACK  0

/* 4x6 text font strip */
extern const uint8_t bmp_font[];
/* Character map for the 4x6 font (upstream #define CHAR_MAP "...") */
extern const char CHAR_MAP[];

extern const uint8_t bmp_logo_bits[];

extern const uint8_t bmp_gun_bits[];
extern const uint8_t bmp_gun_mask[];

extern const uint8_t bmp_fire_bits[];

extern const uint8_t bmp_imp_bits[];
extern const uint8_t bmp_imp_mask[];

extern const uint8_t bmp_fireball_bits[];
extern const uint8_t bmp_fireball_mask[];

extern const uint8_t bmp_door_bits[];

extern const uint8_t bmp_items_bits[];
extern const uint8_t bmp_items_mask[];

/* 8x8 dither gradient table */
extern const uint8_t gradient[];

/* E1M1-style level, 4-bit cells packed two per byte */
extern const uint8_t sto_level_1[DOOM_LEVEL_SIZE];

#endif /* DOOM_NANO_DATA_H */

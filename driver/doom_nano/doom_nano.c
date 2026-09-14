/* doom-nano raycaster ported to the D991 192x64 1bpp LCD.
 * Game logic ported from https://github.com/daveruiz/doom-nano
 * (Arduino ATmega328P, MIT-style attribution in DOOM_NANO.md).
 *
 * Porting notes vs upstream:
 *  - double -> float (Cortex-M4F has single-precision FPU only).
 *  - 192px wide view; the LCD row 0 (status icons) is never touched; the
 *    raycaster view occupies framebuffer rows 1..55 and the HUD strip 56..62.
 *  - Upstream per-frame constants were calibrated at ~15 FPS. Movement and
 *    rotation use elapsed-time scaling; enemy AI frame timers tick on a
 *    66 ms cadence so gameplay timing matches the original.
 *  - Static entities are dropped (upstream declares but never spawns them),
 *    sound is dropped (no buzzer), and the screen-invert flash becomes a
 *    one-frame dither overlay.
 *  - New versus upstream: GAME OVER and LEVEL CLEAR screens. */

#include "doom_nano.h"

#include <math.h>
#include <string.h>

#include "doom_nano_data.h"

typedef DoomCoords dcoords;
typedef DoomPlayer dplayer;
typedef DoomEntity dentity;

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* Upstream per-frame constants (~15 FPS baseline). */
#define DOOM_FRAME_TIME_MS   66.6667f   /* upstream frame: speeds are
                                         calibrated per this frame; the
                                         host renders at 60 FPS and the
                                         delta keeps motion identical */
#define DOOM_ROT_SPEED       0.12f
#define DOOM_MOV_SPEED       0.2f
#define DOOM_JOGGING_SPEED   0.005f
#define DOOM_ENEMY_SPEED     0.02f
#define DOOM_FIREBALL_SPEED  0.2f
#define DOOM_FIREBALL_ANGLES 45
#define DOOM_MAX_RENDER_DEPTH 12
#define DOOM_MAX_SPRITE_DEPTH 8
#define DOOM_DISTANCE_MULTIPLIER 20
#define DOOM_MAX_ENTITIES    10
#define DOOM_MAX_ENTITY_DISTANCE 200  /* * DISTANCE_MULTIPLIER */
#define DOOM_MAX_ENEMY_VIEW  80        /* * DISTANCE_MULTIPLIER */
#define DOOM_ITEM_COLLIDER_DIST 6
#define DOOM_ENEMY_COLLIDER_DIST 4
#define DOOM_FIREBALL_COLLIDER_DIST 2
#define DOOM_ENEMY_MELEE_DIST 6
#define DOOM_WALL_COLLIDER_DIST 0.2f
#define DOOM_ENEMY_MELEE_DAMAGE 8
#define DOOM_ENEMY_FIREBALL_DAMAGE 20
#define DOOM_GUN_MAX_DAMAGE  15
#define DOOM_GUN_TARGET_POS  18
#define DOOM_GUN_SHOT_POS    (DOOM_GUN_TARGET_POS + 4)

/* Level cell types (level.h legend). */
#define DE_FLOOR   0x0
#define DE_WALL    0xF
#define DE_ENEMY   0x2
#define DE_EXIT    0x7
#define DE_MEDIKIT 0x8
#define DE_KEY     0x9
#define DE_FIREBALL 0xA

/* Scene states. */
#define SCENE_TITLE 0u
#define SCENE_PLAY  1u
#define SCENE_DEAD  2u
#define SCENE_WIN   3u

/* Input bits. */
#define DB_LEFT  0x01u
#define DB_RIGHT 0x02u
#define DB_UP    0x04u
#define DB_DOWN  0x08u
#define DB_FIRE  0x10u

/* Entity statuses. */
#define S_STAND  0
#define S_ALERT  1
#define S_FIRING 2
#define S_MELEE  3
#define S_HIT    4
#define S_DEAD   5
#define S_HIDDEN 6

static uint16_t doom_create_uid(uint8_t type, uint8_t x, uint8_t y)
{
    return (uint16_t)(((y << 6) | x) << 4 | type);
}

static uint8_t doom_uid_type(uint16_t uid)
{
    return (uint8_t)(uid & 0x0F);
}

static uint8_t doom_get_block_at(const uint8_t *level, uint8_t x, uint8_t y)
{
    (void)level;
    /* y is stored bottom-up upstream; invert on read. */
    return (uint8_t)(sto_level_1[(((57u - 1u - y) * 64u + x) / 2u)] >>
                     ((x % 2u) == 0u ? 4u : 0u) & 0x0Fu);
}

static uint8_t doom_coords_distance(dcoords a, dcoords b)
{
    float dx = a.x - b.x;
    float dy = a.y - b.y;
    float value = sqrtf(dx * dx + dy * dy) * DOOM_DISTANCE_MULTIPLIER;
    if (value > 255.0f) return 255u;
    return (uint8_t)value;
}

/* --- framebuffer primitives ------------------------------------------------ */

static void doom_pixel(uint8_t *fb, int16_t x, int16_t abs_y, bool ink)
{
    uint16_t index;
    if (x < 0 || x >= (int16_t)DOOM_SCREEN_WIDTH || abs_y < 1 || abs_y > 62) {
        return;
    }
    index = (uint16_t)((abs_y >> 3) * DOOM_FRAMEBUFFER_STRIDE + x);
    if (ink) {
        fb[index] |= (uint8_t)(1u << (abs_y & 7u));
    } else {
        fb[index] &= (uint8_t)~(1u << (abs_y & 7u));
    }
}

/* View-space pixel (y in [0, RENDER_HEIGHT)). */
static void doom_view_pixel(uint8_t *fb, int16_t x, int16_t y, bool ink)
{
    if (y < 0 || y >= (int16_t)DOOM_RENDER_HEIGHT) return;
    doom_pixel(fb, x, y + (int16_t)DOOM_VIEW_Y0, ink);
}

static bool doom_gradient_pixel(uint8_t x, uint8_t y, uint8_t i)
{
    uint16_t index;
    if (i == 0u) return false;
    if (i >= GRADIENT_COUNT - 1u) return true;
    index = (uint16_t)(i * GRADIENT_WIDTH * GRADIENT_HEIGHT +
                       (uint16_t)y * GRADIENT_WIDTH %
                           (GRADIENT_WIDTH * GRADIENT_HEIGHT) +
                       x / GRADIENT_HEIGHT % GRADIENT_WIDTH);
    return (gradient[index] & (0x80u >> (x & 7u))) != 0u;
}

static void doom_clear_view(uint8_t *fb)
{
    uint16_t x;
    uint8_t page;
    /* Rows 1..7 share page 0 with the status icons; keep bit 0. */
    for (x = 0u; x < DOOM_SCREEN_WIDTH; ++x) {
        fb[x] &= 0x01u;
    }
    for (page = 1u; page <= 7u; ++page) {
        memset(fb + (uint16_t)page * DOOM_FRAMEBUFFER_STRIDE, 0,
               DOOM_FRAMEBUFFER_STRIDE);
    }
}

static void doom_hud_clear_rect(uint8_t *fb, int16_t x, int16_t y,
                                int16_t w, int16_t h)
{
    int16_t px;
    int16_t py;
    for (py = 0; py < h; ++py) {
        for (px = 0; px < w; ++px) {
            doom_pixel(fb, (int16_t)(x + px), (int16_t)(DOOM_HUD_Y + y + py),
                       false);
        }
    }
}

/* Raycaster wall column with distance dithering, RES_DIVIDER columns wide. */
static void doom_v_line(uint8_t *fb, uint8_t x, int16_t start_y, int16_t end_y,
                        uint8_t intensity)
{
    int16_t y;
    int16_t lower = start_y < end_y ? start_y : end_y;
    int16_t higher = start_y < end_y ? end_y : start_y;
    uint8_t c;
    if (lower < 0) lower = 0;
    if (higher >= (int16_t)DOOM_RENDER_HEIGHT) {
        higher = (int16_t)DOOM_RENDER_HEIGHT - 1;
    }
    for (c = 0u; c < DOOM_RES_DIVIDER; ++c) {
        for (y = lower; y <= higher; ++y) {
            if (doom_gradient_pixel((uint8_t)(x + c), (uint8_t)y, intensity)) {
                doom_view_pixel(fb, (int16_t)(x + c), y, true);
            }
        }
    }
}

/* Row-major MSB-first masked sprite blit with zbuffer clipping. */
static void doom_draw_sprite(const DoomState *state, uint8_t *fb, int16_t x,
                             int16_t y, const uint8_t *bitmap,
                             const uint8_t *mask, int16_t w, int16_t h,
                             uint8_t sprite, float distance)
{
    int16_t tw = (int16_t)((float)w / distance);
    int16_t th = (int16_t)((float)h / distance);
    int16_t byte_width = w / 8;
    int16_t pixel_size = (int16_t)(1.0f / distance);
    uint16_t sprite_offset = (uint16_t)(byte_width * h * sprite);
    int16_t ty;
    int16_t tx;
    if (pixel_size < 1) pixel_size = 1;
    {
        /* Upstream skips the whole sprite when its anchor column is behind
         * a wall (zbuffer check at the anchor only). */
        int16_t zx = x < 0 ? 0 : x;
        uint8_t sprite_depth;
        if (zx > (int16_t)DOOM_SCREEN_WIDTH - 1) {
            zx = (int16_t)DOOM_SCREEN_WIDTH - 1;
        }
        sprite_depth =
            (uint8_t)(distance * DOOM_DISTANCE_MULTIPLIER > 255.0f
                      ? 255u
                      : distance * DOOM_DISTANCE_MULTIPLIER);
        if (state->zbuffer[zx / DOOM_RES_DIVIDER] < sprite_depth) return;
    }
    for (ty = 0; ty < th; ty += pixel_size) {
        int16_t sy;
        if (y + ty < 0 || y + ty >= (int16_t)DOOM_RENDER_HEIGHT) continue;
        sy = (int16_t)((float)ty * distance);
        for (tx = 0; tx < tw; tx += pixel_size) {
            int16_t sx;
            uint16_t byte_offset;
            bool mask_pixel;
            bool pixel;
            int16_t ox;
            int16_t oy;
            if (x + tx < 0 || x + tx >= (int16_t)DOOM_SCREEN_WIDTH) continue;
            sx = (int16_t)((float)tx * distance);
            byte_offset = (uint16_t)(sprite_offset + sy * byte_width + sx / 8);
            mask_pixel = (mask[byte_offset] & (0x80u >> (sx & 7u))) != 0u;
            if (!mask_pixel) continue;
            pixel = (bitmap[byte_offset] & (0x80u >> (sx & 7u))) != 0u;
            for (oy = 0; oy < pixel_size; ++oy) {
                for (ox = 0; ox < pixel_size; ++ox) {
                    doom_view_pixel(fb, x + tx + ox, y + ty + oy, pixel);
                }
            }
        }
    }
}

static void doom_fade_screen(uint8_t *fb, uint8_t intensity)
{
    int16_t x;
    int16_t y;
    for (x = 0; x < (int16_t)DOOM_SCREEN_WIDTH; ++x) {
        for (y = 0; y < (int16_t)DOOM_RENDER_HEIGHT; ++y) {
            if (doom_gradient_pixel((uint8_t)x, (uint8_t)y, intensity)) {
                doom_view_pixel(fb, x, y, false);
            }
        }
    }
}

/* 4x6 font text (game space when hud=false). */
static void doom_draw_char(uint8_t *fb, int16_t x, int16_t y, char ch,
                           uint8_t scale, bool hud)
{
    uint8_t c = 0;
    uint8_t n;
    uint8_t line;
    uint8_t bit_offset;
    uint8_t b;
    while (CHAR_MAP[c] != '\0' && CHAR_MAP[c] != ch) ++c;
    if (CHAR_MAP[c] == '\0') return;
    bit_offset = (c % 2u == 0u) ? 0u : 4u;
    for (line = 0u; line < CHAR_HEIGHT; ++line) {
        b = bmp_font[line * bmp_font_width + c / 2u];
        for (n = 0u; n < CHAR_WIDTH; ++n) {
            bool ink = (b & (0x80u >> (bit_offset + n))) != 0u;
            int16_t px;
            int16_t py;
            for (py = 0; py < (int16_t)scale; ++py) {
                for (px = 0; px < (int16_t)scale; ++px) {
                    int16_t dx = x + (int16_t)(n * scale + px);
                    int16_t dy = y + (int16_t)(line * scale + py);
                    if (hud) {
                        doom_pixel(fb, dx, (int16_t)DOOM_HUD_Y + dy, ink);
                    } else {
                        doom_pixel(fb, dx, dy + (int16_t)DOOM_VIEW_Y0, ink);
                    }
                }
            }
        }
    }
}

static void doom_draw_text(uint8_t *fb, int16_t x, int16_t y, const char *text,
                           uint8_t scale, bool hud)
{
    int16_t pos = x;
    uint8_t i = 0u;
    while (text[i] != '\0') {
        doom_draw_char(fb, pos, y, text[i], scale, hud);
        ++i;
        pos += (int16_t)(CHAR_WIDTH * scale + scale);
        if (pos > (int16_t)DOOM_SCREEN_WIDTH) return;
    }
}

static void doom_draw_number(uint8_t *fb, int16_t x, int16_t y,
                             uint16_t value, bool hud)
{
    char buffer[6];
    uint8_t index = 0u;
    if (value == 0u) {
        buffer[index++] = '0';
    } else {
        char reverse[6];
        uint8_t count = 0u;
        while (value != 0u) {
            reverse[count++] = (char)('0' + value % 10u);
            value /= 10u;
        }
        while (count != 0u) buffer[index++] = reverse[--count];
    }
    buffer[index] = '\0';
    doom_draw_text(fb, x, y, buffer, 1u, hud);
}

/* --- game logic ------------------------------------------------------------ */

static void doom_initialize_level(DoomState *state, uint32_t now_ms)
{
    int16_t scan_y;
    state->num_entities = 0u;
    for (scan_y = 56; scan_y >= 0; --scan_y) {
        uint8_t x;
        for (x = 0u; x < 64u; ++x) {
            if (doom_get_block_at(sto_level_1, x, (uint8_t)scan_y) == 0x1u) {
                state->player.pos.x = (float)x + 0.5f;
                state->player.pos.y = (float)scan_y + 0.5f;
                scan_y = -1;  /* break both loops */
                break;
            }
        }
    }
    state->player.dir.x = 1.0f;
    state->player.dir.y = 0.0f;
    state->player.plane.x = 0.0f;
    state->player.plane.y = -0.66f;
    state->player.velocity = 0.0f;
    state->player.health = 100u;
    state->player.keys = 0u;
    state->kills = 0u;
    state->start_ms = now_ms;
    state->fade = GRADIENT_COUNT - 1u;
    state->gun_pos = 0;
    state->gun_fired = false;
    state->view_height = 0.0f;
    state->jogging = 0.0f;
    state->flash_screen = 0u;
    state->last_timer_ms = now_ms;
    state->scene = SCENE_PLAY;
}

static bool doom_is_spawned(const DoomState *state, uint16_t uid)
{
    uint8_t i;
    for (i = 0u; i < state->num_entities; ++i) {
        if (state->entity[i].uid == uid) return true;
    }
    return false;
}

static void doom_spawn_entity(DoomState *state, uint8_t type, uint8_t x,
                              uint8_t y)
{
    dentity *entity;
    if (state->num_entities >= DOOM_MAX_ENTITIES) return;
    entity = &state->entity[state->num_entities];
    entity->uid = doom_create_uid(type, x, y);
    entity->pos.x = (float)x + 0.5f;
    entity->pos.y = (float)y + 0.5f;
    entity->state = S_STAND;
    entity->health = (type == DE_ENEMY) ? 100u : 0u;
    entity->distance = 0u;
    entity->timer = 0u;
    ++state->num_entities;
}

static void doom_spawn_fireball(DoomState *state, float x, float y)
{
    dentity *entity;
    int16_t dir;
    uint16_t uid = doom_create_uid(DE_FIREBALL, (uint8_t)x, (uint8_t)y);
    if (state->num_entities >= DOOM_MAX_ENTITIES) return;
    if (doom_is_spawned(state, uid)) return;
    dir = (int16_t)(DOOM_FIREBALL_ANGLES +
                    atan2f(y - state->player.pos.y, x - state->player.pos.x) /
                        (float)M_PI * DOOM_FIREBALL_ANGLES);
    if (dir < 0) dir = (int16_t)(dir + DOOM_FIREBALL_ANGLES * 2);
    entity = &state->entity[state->num_entities];
    entity->uid = uid;
    entity->pos.x = x;
    entity->pos.y = y;
    entity->state = S_STAND;
    entity->health = (uint8_t)dir;
    entity->distance = 0u;
    entity->timer = 0u;
    ++state->num_entities;
}

static void doom_remove_entity(DoomState *state, uint16_t uid)
{
    uint8_t i;
    for (i = 0u; i < state->num_entities; ++i) {
        if (state->entity[i].uid == uid) {
            uint8_t j = i;
            --state->num_entities;
            for (; j < state->num_entities; ++j) {
                state->entity[j] = state->entity[j + 1u];
            }
            return;
        }
    }
}

static uint16_t doom_detect_collision(DoomState *state,
                                      const dcoords *position,
                                      float relative_x, float relative_y,
                                      bool only_walls)
{
    uint8_t round_x = (uint8_t)(position->x + relative_x);
    uint8_t round_y = (uint8_t)(position->y + relative_y);
    uint8_t i;
    if (doom_get_block_at(sto_level_1, round_x, round_y) == DE_WALL) {
        return doom_create_uid(DE_WALL, round_x, round_y);
    }
    if (only_walls) return 0u;
    for (i = 0u; i < state->num_entities; ++i) {
        uint8_t type;
        dcoords shifted;
        uint8_t distance;
        if (&state->entity[i].pos == position) continue;
        type = doom_uid_type(state->entity[i].uid);
        if (type != DE_ENEMY || state->entity[i].state == S_DEAD ||
            state->entity[i].state == S_HIDDEN) {
            continue;
        }
        shifted.x = state->entity[i].pos.x - relative_x;
        shifted.y = state->entity[i].pos.y - relative_y;
        distance = doom_coords_distance(*position, shifted);
        if (distance < DOOM_ENEMY_COLLIDER_DIST &&
            distance < state->entity[i].distance) {
            return state->entity[i].uid;
        }
    }
    return 0u;
}

/* Returns true when any collision blocked the move (upstream returned the
 * uid, but every caller only tests truthiness). */
static bool doom_update_position(DoomState *state, dcoords *position,
                                 float relative_x, float relative_y,
                                 bool only_walls)
{
    uint16_t collide_x = doom_detect_collision(state, position, relative_x,
                                               0.0f, only_walls);
    uint16_t collide_y = doom_detect_collision(state, position, 0.0f,
                                               relative_y, only_walls);
    if (collide_x == 0u) position->x += relative_x;
    if (collide_y == 0u) position->y += relative_y;
    return collide_x != 0u || collide_y != 0u;
}

static dcoords doom_translate_into_view(const DoomState *state,
                                        const dcoords *position)
{
    dcoords result;
    float sprite_x = position->x - state->player.pos.x;
    float sprite_y = position->y - state->player.pos.y;
    float inv_det = 1.0f / (state->player.plane.x * state->player.dir.y -
                            state->player.dir.x * state->player.plane.y);
    result.x = inv_det * (state->player.dir.y * sprite_x -
                          state->player.dir.x * sprite_y);
    result.y = inv_det * (-state->player.plane.y * sprite_x +
                          state->player.plane.x * sprite_y);
    return result;
}

static void doom_fire_gun(DoomState *state)
{
    uint8_t i;
    for (i = 0u; i < state->num_entities; ++i) {
        dcoords transform;
        int16_t horizontal;
        uint8_t damage;
        if (doom_uid_type(state->entity[i].uid) != DE_ENEMY ||
            state->entity[i].state == S_DEAD ||
            state->entity[i].state == S_HIDDEN) {
            continue;
        }
        transform = doom_translate_into_view(state, &state->entity[i].pos);
        horizontal = (int16_t)fabsf(transform.x);
        if (horizontal < 20 && transform.y > 0.0f) {
            /* Upstream divides by (|x| * distance): guard the direct hit. */
            int denominator = horizontal * state->entity[i].distance;
            if (denominator == 0) {
                damage = DOOM_GUN_MAX_DAMAGE;
            } else {
                damage = (uint8_t)(DOOM_GUN_MAX_DAMAGE / denominator / 5);
                if (damage > DOOM_GUN_MAX_DAMAGE) {
                    damage = DOOM_GUN_MAX_DAMAGE;
                }
            }
            if (damage > 0u) {
                state->entity[i].health =
                    (uint8_t)(state->entity[i].health > damage ?
                              (int)(state->entity[i].health - damage) : 0);
                state->entity[i].state = S_HIT;
                state->entity[i].timer = 4u;
            }
        }
    }
}

static void doom_update_entities(DoomState *state, bool timer_tick)
{
    uint8_t i = 0u;
    while (i < state->num_entities) {
        uint8_t type;
        state->entity[i].distance =
            doom_coords_distance(state->player.pos, state->entity[i].pos);
        if (timer_tick && state->entity[i].timer > 0u) {
            --state->entity[i].timer;
        }
        if (state->entity[i].distance > DOOM_MAX_ENTITY_DISTANCE) {
            doom_remove_entity(state, state->entity[i].uid);
            continue;
        }
        if (state->entity[i].state == S_HIDDEN) {
            ++i;
            continue;
        }
        type = doom_uid_type(state->entity[i].uid);
        if (type == DE_ENEMY) {
            if (state->entity[i].health == 0u) {
                if (state->entity[i].state != S_DEAD) {
                    state->entity[i].state = S_DEAD;
                    state->entity[i].timer = 6u;
                    ++state->kills;
                }
            } else if (state->entity[i].state == S_HIT) {
                if (state->entity[i].timer == 0u) {
                    state->entity[i].state = S_ALERT;
                    state->entity[i].timer = 40u;
                }
            } else if (state->entity[i].state == S_FIRING) {
                if (state->entity[i].timer == 0u) {
                    state->entity[i].state = S_ALERT;
                    state->entity[i].timer = 40u;
                }
            } else if (state->entity[i].distance > DOOM_ENEMY_MELEE_DIST &&
                       state->entity[i].distance < DOOM_MAX_ENEMY_VIEW) {
                if (state->entity[i].state != S_ALERT) {
                    state->entity[i].state = S_ALERT;
                    state->entity[i].timer = 20u;
                } else if (state->entity[i].timer == 0u) {
                    doom_spawn_fireball(state, state->entity[i].pos.x,
                                        state->entity[i].pos.y);
                    state->entity[i].state = S_FIRING;
                    state->entity[i].timer = 6u;
                } else {
                    float step_x =
                        (state->player.pos.x > state->entity[i].pos.x) - 
                        (state->player.pos.x < state->entity[i].pos.x);
                    float step_y =
                        (state->player.pos.y > state->entity[i].pos.y) -
                        (state->player.pos.y < state->entity[i].pos.y);
                    (void)doom_update_position(
                        state, &state->entity[i].pos,
                        step_x * DOOM_ENEMY_SPEED * state->delta,
                        step_y * DOOM_ENEMY_SPEED * state->delta, true);
                }
            } else if (state->entity[i].distance <= DOOM_ENEMY_MELEE_DIST) {
                if (state->entity[i].state != S_MELEE) {
                    state->entity[i].state = S_MELEE;
                    state->entity[i].timer = 10u;
                } else if (state->entity[i].timer == 0u) {
                    state->player.health =
                        (uint8_t)(state->player.health > DOOM_ENEMY_MELEE_DAMAGE
                                  ? (int)(state->player.health -
                                          DOOM_ENEMY_MELEE_DAMAGE)
                                  : 0);
                    state->entity[i].timer = 14u;
                    state->flash_screen = 1u;
                }
            } else {
                state->entity[i].state = S_STAND;
            }
        } else if (type == DE_FIREBALL) {
            if (state->entity[i].distance < DOOM_FIREBALL_COLLIDER_DIST) {
                state->player.health =
                    (uint8_t)(state->player.health > DOOM_ENEMY_FIREBALL_DAMAGE
                              ? (int)(state->player.health -
                                      DOOM_ENEMY_FIREBALL_DAMAGE)
                              : 0);
                state->flash_screen = 1u;
                doom_remove_entity(state, state->entity[i].uid);
                continue;
            }
            {
                float angle = (float)state->entity[i].health /
                              DOOM_FIREBALL_ANGLES * (float)M_PI;
                if (doom_update_position(
                        state, &state->entity[i].pos,
                        cosf(angle) * DOOM_FIREBALL_SPEED,
                        sinf(angle) * DOOM_FIREBALL_SPEED, true)) {
                    doom_remove_entity(state, state->entity[i].uid);
                    continue;
                }
            }
        } else if (type == DE_MEDIKIT) {
            if (state->entity[i].distance < DOOM_ITEM_COLLIDER_DIST) {
                state->entity[i].state = S_HIDDEN;
                state->player.health =
                    (uint8_t)(state->player.health <= 50u ?
                              state->player.health + 50u : 100u);
                state->flash_screen = 1u;
            }
        } else if (type == DE_KEY) {
            if (state->entity[i].distance < DOOM_ITEM_COLLIDER_DIST) {
                state->entity[i].state = S_HIDDEN;
                ++state->player.keys;
                state->flash_screen = 1u;
            }
        }
        ++i;
    }
}

static void doom_render_map(DoomState *state, uint8_t *fb)
{
    uint16_t last_uid = 0u;
    uint8_t x;
    for (x = 0u; x < DOOM_SCREEN_WIDTH; x += DOOM_RES_DIVIDER) {
        float camera_x = 2.0f * (float)x / DOOM_SCREEN_WIDTH - 1.0f;
        float ray_x = state->player.dir.x + state->player.plane.x * camera_x;
        float ray_y = state->player.dir.y + state->player.plane.y * camera_x;
        uint8_t map_x = (uint8_t)state->player.pos.x;
        uint8_t map_y = (uint8_t)state->player.pos.y;
        dcoords map_coords = { state->player.pos.x, state->player.pos.y };
        float delta_x = fabsf(1.0f / ray_x);
        float delta_y = fabsf(1.0f / ray_y);
        int8_t step_x;
        int8_t step_y;
        float side_x;
        float side_y;
        uint8_t depth = 0u;
        bool hit = false;
        bool side = false;
        if (ray_x < 0.0f) {
            step_x = -1;
            side_x = (state->player.pos.x - map_x) * delta_x;
        } else {
            step_x = 1;
            side_x = (map_x + 1.0f - state->player.pos.x) * delta_x;
        }
        if (ray_y < 0.0f) {
            step_y = -1;
            side_y = (state->player.pos.y - map_y) * delta_y;
        } else {
            step_y = 1;
            side_y = (map_y + 1.0f - state->player.pos.y) * delta_y;
        }
        while (!hit && depth < DOOM_MAX_RENDER_DEPTH) {
            uint8_t block;
            if (side_x < side_y) {
                side_x += delta_x;
                map_x = (uint8_t)(map_x + step_x);
                side = false;
            } else {
                side_y += delta_y;
                map_y = (uint8_t)(map_y + step_y);
                side = true;
            }
            block = doom_get_block_at(sto_level_1, map_x, map_y);
            if (block == DE_WALL) {
                hit = true;
            } else if (block == DE_ENEMY || (block & 0x08u) != 0u) {
                if (doom_coords_distance(state->player.pos, map_coords) <
                    DOOM_MAX_ENTITY_DISTANCE) {
                    uint16_t uid = doom_create_uid(block, map_x, map_y);
                    if (last_uid != uid && !doom_is_spawned(state, uid)) {
                        doom_spawn_entity(state, block, map_x, map_y);
                        last_uid = uid;
                    }
                }
            }
            ++depth;
        }
        if (hit) {
            float distance;
            uint8_t line_height;
            if (side == false) {
                distance = (map_x - state->player.pos.x +
                            (1 - step_x) / 2.0f) / ray_x;
            } else {
                distance = (map_y - state->player.pos.y +
                            (1 - step_y) / 2.0f) / ray_y;
            }
            if (distance < 1.0f) distance = 1.0f;
            state->zbuffer[x / DOOM_RES_DIVIDER] =
                (uint8_t)(distance * DOOM_DISTANCE_MULTIPLIER > 255.0f
                          ? 255u
                          : distance * DOOM_DISTANCE_MULTIPLIER);
            line_height = (uint8_t)((float)DOOM_RENDER_HEIGHT * 1.3f /
                                    distance);
            doom_v_line(fb, x,
                        (int16_t)(state->view_height / distance -
                                  line_height / 2 + DOOM_RENDER_HEIGHT / 2),
                        (int16_t)(state->view_height / distance +
                                  line_height / 2 + DOOM_RENDER_HEIGHT / 2),
                        (uint8_t)(GRADIENT_COUNT -
                                  (int)(distance / DOOM_MAX_RENDER_DEPTH *
                                        GRADIENT_COUNT) -
                                  (side ? 2 : 0)));
        }
    }
}

static void doom_sort_entities(DoomState *state)
{
    /* Comb sort far-to-near (upstream). */
    uint8_t gap = state->num_entities;
    bool swapped = true;
    while (gap > 1u || swapped) {
        uint8_t i;
        gap = (uint8_t)(gap * 10u / 13u);
        if (gap == 9u || gap == 10u) gap = 11u;
        if (gap < 1u) gap = 1u;
        swapped = false;
        if (state->num_entities <= gap) break;
        for (i = 0u; i < state->num_entities - gap; ++i) {
            uint8_t j = (uint8_t)(i + gap);
            if (state->entity[i].distance < state->entity[j].distance) {
                dentity temp = state->entity[i];
                state->entity[i] = state->entity[j];
                state->entity[j] = temp;
                swapped = true;
            }
        }
    }
}

static void doom_render_entities(DoomState *state, uint8_t *fb,
                                 uint32_t now_ms)
{
    uint8_t i;
    doom_sort_entities(state);
    for (i = 0u; i < state->num_entities; ++i) {
        dcoords transform;
        int16_t sprite_screen_x;
        int16_t sprite_screen_y;
        uint8_t type;
        if (state->entity[i].state == S_HIDDEN) continue;
        transform = doom_translate_into_view(state, &state->entity[i].pos);
        if (transform.y <= 0.1f || transform.y > DOOM_MAX_SPRITE_DEPTH) {
            continue;
        }
        sprite_screen_x =
            (int16_t)(DOOM_SCREEN_WIDTH / 2u *
                      (1.0f + transform.x / transform.y));
        sprite_screen_y =
            (int16_t)(DOOM_RENDER_HEIGHT / 2u + state->view_height / transform.y);
        type = doom_uid_type(state->entity[i].uid);
        if (sprite_screen_x < -(int16_t)DOOM_SCREEN_WIDTH / 2 ||
            sprite_screen_x > (int16_t)DOOM_SCREEN_WIDTH * 3 / 2) {
            continue;
        }
        if (type == DE_ENEMY) {
            uint8_t sprite;
            if (state->entity[i].state == S_ALERT) {
                sprite = (uint8_t)(now_ms / 500u % 2u);
            } else if (state->entity[i].state == S_FIRING) {
                sprite = 2u;
            } else if (state->entity[i].state == S_HIT) {
                sprite = 3u;
            } else if (state->entity[i].state == S_MELEE) {
                sprite = state->entity[i].timer > 10u ? 2u : 1u;
            } else if (state->entity[i].state == S_DEAD) {
                sprite = state->entity[i].timer > 0u ? 3u : 4u;
            } else {
                sprite = 0u;
            }
            doom_draw_sprite(state, fb,
                             sprite_screen_x -
                                 (int16_t)(BMP_IMP_WIDTH * 0.5f / transform.y),
                             sprite_screen_y - (int16_t)(8.0f / transform.y),
                             bmp_imp_bits, bmp_imp_mask, BMP_IMP_WIDTH,
                             BMP_IMP_HEIGHT, sprite, transform.y);
        } else if (type == DE_FIREBALL) {
            doom_draw_sprite(state, fb,
                             sprite_screen_x -
                                 (int16_t)(BMP_FIREBALL_WIDTH / 2u / transform.y),
                             sprite_screen_y -
                                 (int16_t)(BMP_FIREBALL_HEIGHT / 2u / transform.y),
                             bmp_fireball_bits, bmp_fireball_mask,
                             BMP_FIREBALL_WIDTH, BMP_FIREBALL_HEIGHT, 0u,
                             transform.y);
        } else if (type == DE_MEDIKIT || type == DE_KEY) {
            doom_draw_sprite(state, fb,
                             sprite_screen_x -
                                 (int16_t)(BMP_ITEMS_WIDTH / 2u / transform.y),
                             sprite_screen_y + (int16_t)(5.0f / transform.y),
                             bmp_items_bits, bmp_items_mask, BMP_ITEMS_WIDTH,
                             BMP_ITEMS_HEIGHT,
                             type == DE_KEY ? 1u : 0u, transform.y);
        }
    }
}

static void doom_draw_bitmap(uint8_t *fb, int16_t x, int16_t y,
                             const uint8_t *bitmap, int16_t w, int16_t h,
                             bool ink)
{
    int16_t row;
    int16_t column;
    int16_t byte_width = w / 8;
    for (row = 0; row < h; ++row) {
        for (column = 0; column < w; ++column) {
            uint8_t bits = bitmap[row * byte_width + column / 8];
            bool pixel = (bits & (0x80u >> (column & 7u))) != 0u;
            if (pixel) {
                if (y + row < 1) continue;
                doom_pixel(fb, x + column, y + row, ink);
            }
        }
    }
}

static void doom_render_gun(DoomState *state, uint8_t *fb)
{
    int16_t x = (int16_t)(80.0f + sinf((float)state->last_frame_ms *
                                       DOOM_JOGGING_SPEED) *
                                    10.0f * state->jogging);
    int16_t y = (int16_t)((float)DOOM_RENDER_HEIGHT - state->gun_pos +
                          fabsf(cosf((float)state->last_frame_ms *
                                     DOOM_JOGGING_SPEED)) *
                              8.0f * state->jogging);
    int16_t clip_height;
    if (state->gun_pos > DOOM_GUN_SHOT_POS - 2) {
        doom_draw_bitmap(fb, x + 6, y - 11, bmp_fire_bits, BMP_FIRE_WIDTH,
                         BMP_FIRE_HEIGHT, true);
    }
    clip_height = (int16_t)((float)DOOM_RENDER_HEIGHT) - y;
    if (clip_height > BMP_GUN_HEIGHT) clip_height = BMP_GUN_HEIGHT;
    if (clip_height < 0) clip_height = 0;
    /* black outline then ink body, like upstream */
    doom_draw_bitmap(fb, x, y, bmp_gun_mask, BMP_GUN_WIDTH, clip_height, false);
    doom_draw_bitmap(fb, x, y, bmp_gun_bits, BMP_GUN_WIDTH, clip_height, true);
}

static void doom_render_hud(DoomState *state, uint8_t *fb)
{
    doom_draw_text(fb, 2, 0, "{}", 1u, true);
    doom_hud_clear_rect(fb, 14, 0, 18, 6);
    doom_draw_number(fb, 14, 0, state->player.health, true);
    doom_draw_text(fb, 80, 0, "[]", 1u, true);
    doom_hud_clear_rect(fb, 92, 0, 18, 6);
    doom_draw_number(fb, 92, 0, state->player.keys, true);
    doom_draw_text(fb, 130, 0, "KILL", 1u, true);
    doom_hud_clear_rect(fb, 150, 0, 20, 6);
    doom_draw_number(fb, 150, 0, state->kills, true);
}

/* --- scenes ---------------------------------------------------------------- */

static void doom_render_title(uint8_t *fb, uint32_t now_ms)
{
    doom_draw_bitmap(fb, (DOOM_SCREEN_WIDTH - BMP_LOGO_WIDTH) / 2u, 3u,
                     bmp_logo_bits, BMP_LOGO_WIDTH, BMP_LOGO_HEIGHT, true);
    if ((now_ms / 500u) % 2u == 0u) {
        doom_draw_text(fb, (DOOM_SCREEN_WIDTH - 10 * 5 - 1) / 2u, 50u,
                       "PRESS FIRE", 1u, false);
    }
}

static void doom_render_end_overlay(DoomState *state, uint8_t *fb)
{
    if (state->scene == SCENE_DEAD) {
        doom_draw_text(fb, (DOOM_SCREEN_WIDTH - 9 * 10 - 1) / 2u, 10u,
                       "GAME OVER", 2u, false);
        doom_draw_text(fb, 8u, 46u, "FIRE RETRY  MENU EXIT", 1u, false);
    } else if (state->scene == SCENE_WIN) {
        uint32_t seconds = (state->end_ms - state->start_ms) / 1000u;
        doom_draw_text(fb, (DOOM_SCREEN_WIDTH - 11 * 10 - 1) / 2u, 10u,
                       "LEVEL CLEAR", 2u, false);
        doom_draw_text(fb, 8u, 40u, "TIME", 1u, false);
        doom_draw_number(fb, 40u, 40u, (uint16_t)seconds, false);
        doom_draw_text(fb, 80u, 40u, "KILLS", 1u, false);
        doom_draw_number(fb, 112u, 40u, state->kills, false);
        doom_draw_text(fb, 8u, 46u, "FIRE AGAIN  MENU EXIT", 1u, false);
    }
}

void doom_nano_frame(DoomState *state, uint32_t now_ms, uint8_t *framebuffer)
{
    uint32_t elapsed;
    if (state == NULL || framebuffer == NULL) return;
    if (now_ms < state->last_frame_ms) state->last_frame_ms = now_ms;
    elapsed = now_ms - state->last_frame_ms;
    state->delta = (float)elapsed / DOOM_FRAME_TIME_MS;
    if (state->delta > 3.0f) state->delta = 3.0f;
    state->last_frame_ms = now_ms;

    if (state->scene == SCENE_TITLE) {
        doom_clear_view(framebuffer);
        doom_render_title(framebuffer, now_ms);
        return;
    }
    if (state->scene == SCENE_DEAD || state->scene == SCENE_WIN) {
        doom_render_end_overlay(state, framebuffer);
        return;
    }

    /* --- game play --- */
    doom_clear_view(framebuffer);
    {
        float old_dir_x;
        float old_plane_x;
        float rot_speed;
        bool timer_tick = false;
        if (now_ms < state->last_timer_ms) state->last_timer_ms = now_ms;
        if (now_ms - state->last_timer_ms >= 66u) {
            state->last_timer_ms += 66u;
            timer_tick = true;
        }
        if (state->player.health > 0u) {
            if ((state->input & DB_UP) != 0u) {
                state->player.velocity +=
                    (DOOM_MOV_SPEED - state->player.velocity) *
                    (1.0f - powf(0.6f, state->delta));
                state->jogging = fabsf(state->player.velocity) * 5.0f;
            } else if ((state->input & DB_DOWN) != 0u) {
                state->player.velocity +=
                    (-DOOM_MOV_SPEED - state->player.velocity) *
                    (1.0f - powf(0.6f, state->delta));
                state->jogging = fabsf(state->player.velocity) * 5.0f;
            } else {
                state->player.velocity *= powf(0.5f, state->delta);
                state->jogging = fabsf(state->player.velocity) * 5.0f;
            }
            if ((state->input & DB_RIGHT) != 0u) {
                rot_speed = DOOM_ROT_SPEED * state->delta;
                old_dir_x = state->player.dir.x;
                state->player.dir.x = state->player.dir.x * cosf(-rot_speed) -
                                      state->player.dir.y * sinf(-rot_speed);
                state->player.dir.y = old_dir_x * sinf(-rot_speed) +
                                      state->player.dir.y * cosf(-rot_speed);
                old_plane_x = state->player.plane.x;
                state->player.plane.x = state->player.plane.x *
                                            cosf(-rot_speed) -
                                        state->player.plane.y *
                                            sinf(-rot_speed);
                state->player.plane.y = old_plane_x * sinf(-rot_speed) +
                                        state->player.plane.y *
                                            cosf(-rot_speed);
            } else if ((state->input & DB_LEFT) != 0u) {
                rot_speed = DOOM_ROT_SPEED * state->delta;
                old_dir_x = state->player.dir.x;
                state->player.dir.x = state->player.dir.x * cosf(rot_speed) -
                                      state->player.dir.y * sinf(rot_speed);
                state->player.dir.y = old_dir_x * sinf(rot_speed) +
                                      state->player.dir.y * cosf(rot_speed);
                old_plane_x = state->player.plane.x;
                state->player.plane.x = state->player.plane.x * cosf(rot_speed) -
                                        state->player.plane.y * sinf(rot_speed);
                state->player.plane.y = old_plane_x * sinf(rot_speed) +
                                        state->player.plane.y * cosf(rot_speed);
            }
            state->view_height =
                fabsf(sinf((float)now_ms * DOOM_JOGGING_SPEED)) * 6.0f *
                state->jogging;
            /* Recoil/muzzle-flash steps follow the upstream 66 ms frame so
             * the animation stays visible at a 60 FPS render rate. */
            if (timer_tick) {
                if (state->gun_pos > DOOM_GUN_TARGET_POS) {
                    --state->gun_pos;
                } else if (state->gun_pos < DOOM_GUN_TARGET_POS) {
                    state->gun_pos = (int8_t)(state->gun_pos + 2);
                }
            }
            if (state->gun_pos == DOOM_GUN_TARGET_POS &&
                !state->gun_fired && (state->input & DB_FIRE) != 0u) {
                state->gun_pos = DOOM_GUN_SHOT_POS;
                state->gun_fired = true;
                doom_fire_gun(state);
            } else if (state->gun_fired && (state->input & DB_FIRE) == 0u) {
                state->gun_fired = false;
            }
        } else {
            /* health hit zero this frame: freeze into the game-over screen */
            state->end_ms = now_ms;
            state->scene = SCENE_DEAD;
            doom_render_end_overlay(state, framebuffer);
            return;
        }
        if (fabsf(state->player.velocity) > 0.003f) {
            (void)doom_update_position(
                state, &state->player.pos,
                state->player.dir.x * state->player.velocity * state->delta,
                state->player.dir.y * state->player.velocity * state->delta,
                false);
            if (doom_get_block_at(sto_level_1, (uint8_t)state->player.pos.x,
                                  (uint8_t)state->player.pos.y) == DE_EXIT) {
                state->end_ms = now_ms;
                state->scene = SCENE_WIN;
                doom_render_end_overlay(state, framebuffer);
                return;
            }
        } else {
            state->player.velocity = 0.0f;
        }
        doom_update_entities(state, timer_tick);
        if (state->player.health == 0u) {
            state->end_ms = now_ms;
            state->scene = SCENE_DEAD;
            doom_render_end_overlay(state, framebuffer);
            return;
        }
        doom_render_map(state, framebuffer);
        doom_render_entities(state, framebuffer, now_ms);
        doom_render_gun(state, framebuffer);
        if (state->fade > 0u) {
            doom_fade_screen(framebuffer, state->fade);
            --state->fade;
        } else {
            doom_render_hud(state, framebuffer);
        }
        if (state->flash_screen > 0u) {
            doom_fade_screen(framebuffer, 3u);
            --state->flash_screen;
        }
    }
}

size_t doom_nano_state_size(void)
{
    return sizeof(DoomState);
}

void doom_nano_init(DoomState *state, uint32_t now_ms)
{
    memset(state, 0, sizeof(*state));
    state->scene = SCENE_TITLE;
    state->last_frame_ms = now_ms;
    state->last_timer_ms = now_ms;
}

void doom_nano_key(DoomState *state, uint8_t row, uint8_t column,
                   bool pressed)
{
    uint8_t bit = 0u;
    if (state == NULL) return;
    if (row == 6u && column == 0u) bit = DB_LEFT;    /* 4 */
    else if (row == 5u && column == 1u) bit = DB_UP; /* 8 forward */
    else if (row == 6u && column == 1u) bit = DB_DOWN; /* 5 back */
    else if (row == 6u && column == 2u) bit = DB_RIGHT; /* 6 */
    else if ((row == 1u && column == 1u) || (row == 8u && column == 4u)) {
        bit = DB_FIRE;
    }
    if (bit == 0u) return;
    if (pressed) {
        bool was_fire = (state->input & DB_FIRE) != 0u;
        state->input |= bit;
        if (bit == DB_FIRE && !was_fire) {
            if (state->scene == SCENE_TITLE) {
                doom_initialize_level(state, state->last_frame_ms);
            } else if (state->scene == SCENE_DEAD ||
                       state->scene == SCENE_WIN) {
                doom_initialize_level(state, state->last_frame_ms);
            }
        }
    } else {
        state->input &= (uint8_t)~bit;
    }
}

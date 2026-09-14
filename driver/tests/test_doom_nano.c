/* Host-side regression for the doom_nano port: pure logic, no LCD hardware.
 * Drives the public API against the real level/sprite data and asserts the
 * scene machine, rendering, movement/collision and the new end screens. */

#include "doom_nano/doom_nano.h"

#include <stdio.h>
#include <string.h>

#include "doom_nano/doom_nano_data.h"

static uint8_t framebuffer[1536];
static DoomState state;
static int failures;
static uint32_t tick;

#define CHECK(condition)                                                     \
    do {                                                                     \
        if (!(condition)) {                                                  \
            ++failures;                                                      \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);      \
        }                                                                    \
    } while (0)

/* Same nibble decode as the engine (level stored bottom-up). */
static uint8_t test_block_at(uint8_t x, uint8_t y)
{
    return (uint8_t)(sto_level_1[(((57u - 1u - y) * 64u + x) / 2u)] >>
                     ((x % 2u) == 0u ? 4u : 0u) & 0x0Fu);
}

static void run_frames(uint8_t count)
{
    uint8_t i;
    for (i = 0u; i < count; ++i) {
        tick += 16u;
        doom_nano_frame(&state, tick, framebuffer);
    }
}

static void press(uint8_t row, uint8_t column)
{
    doom_nano_key(&state, row, column, true);
}

static void release(uint8_t row, uint8_t column)
{
    doom_nano_key(&state, row, column, false);
}

static uint16_t count_view_ink(void)
{
    uint16_t total = 0u;
    uint16_t index;
    /* rows 1..55 = pages 0..6, ignoring the icon bit on page 0 */
    for (index = 0u; index < 7u * 192u; ++index) {
        uint8_t bits = framebuffer[index];
        if (index < 192u) bits &= 0xFEu;
        while (bits != 0u) {
            total = (uint16_t)(total + (bits & 1u));
            bits >>= 1u;
        }
    }
    return total;
}

static void start_game(void)
{
    doom_nano_init(&state, 0u);
    tick = 0u;
    press(1u, 1u);   /* = / CALC starts the game from the title */
    release(1u, 1u);
    run_frames(2u);
}

static void test_state_size(void)
{
    size_t size = doom_nano_state_size();
    CHECK(size > 0u);
    CHECK(size < 4096u);
}

static void test_title_and_start(void)
{
    doom_nano_init(&state, 0u);
    tick = 0u;
    CHECK(state.scene == DOOM_SCENE_TITLE);
    memset(framebuffer, 0, sizeof(framebuffer));
    run_frames(2u);
    CHECK(count_view_ink() > 0u); /* logo + prompt rendered */

    press(1u, 1u);
    release(1u, 1u);
    CHECK(state.scene == DOOM_SCENE_PLAY);
    CHECK(state.player.health == 100u);
    CHECK(state.player.pos.x > 0.0f && state.player.pos.y > 0.0f);
    memset(framebuffer, 0, sizeof(framebuffer));
    run_frames(10u);
    CHECK(count_view_ink() > 0u); /* walls + gun + HUD rendered */
}

static void test_movement_and_collision(void)
{
    float start_x;
    float start_y;
    start_game();
    start_x = state.player.pos.x;
    start_y = state.player.pos.y;

    /* Face +x and walk: either the position advances or a wall stops it,
     * but the player must never end up inside a wall cell. */
    state.player.dir.x = 1.0f;
    state.player.dir.y = 0.0f;
    state.player.plane.x = 0.0f;
    state.player.plane.y = -0.66f;
    press(5u, 1u); /* 8 = forward */
    run_frames(60u);
    release(5u, 1u);
    CHECK(state.player.pos.x != start_x || state.player.pos.y != start_y);
    CHECK(state.player.pos.x > 0.0f && state.player.pos.x < 64.0f);
    CHECK(state.player.pos.y > 0.0f && state.player.pos.y < 57.0f);
    CHECK(test_block_at((uint8_t)state.player.pos.x,
                        (uint8_t)state.player.pos.y) != 0xFu);
}

static void test_movement_speed(void)
{
    float start_x;
    float moved;
    uint8_t x;
    uint8_t y;
    uint8_t run_start = 0u;
    uint8_t run_y = 0u;
    uint8_t run_length = 0u;
    bool found = false;

    start_game();

    /* Find a horizontal run of at least 8 consecutive floor cells to
     * sprint down without obstruction. */
    for (y = 0u; y < 57u && !found; ++y) {
        run_length = 0u;
        for (x = 0u; x < 64u; ++x) {
            if (test_block_at(x, y) == 0x0u) {
                ++run_length;
                if (run_length >= 8u) {
                    run_start = (uint8_t)(x - 7u);
                    run_y = y;
                    found = true;
                    break;
                }
            } else {
                run_length = 0u;
            }
        }
    }
    CHECK(found);

    /* Stand at the left end of the run facing +x, velocity settled. */
    state.player.pos.x = (float)run_start + 0.5f;
    state.player.pos.y = (float)run_y + 0.5f;
    state.player.dir.x = 1.0f;
    state.player.dir.y = 0.0f;
    state.player.plane.x = 0.0f;
    state.player.plane.y = -0.66f;
    state.player.velocity = 0.0f;
    start_x = state.player.pos.x;

    press(5u, 1u); /* 8 = forward */
    run_frames(60u); /* ~1 simulated second at 60 FPS */
    release(5u, 1u);

    /* Full speed is ~0.2 cells per 66.7 ms frame => ~3 cells per second.
     * The previous 4x-too-fast bug covered ~11 cells and must fail this. */
    moved = state.player.pos.x - start_x;
    CHECK(moved > 0.5f);
    CHECK(moved < 6.0f);
    CHECK(state.player.pos.x > 0.0f && state.player.pos.x < 64.0f);
    CHECK(state.player.pos.y > 0.0f && state.player.pos.y < 57.0f);
    CHECK(test_block_at((uint8_t)state.player.pos.x,
                        (uint8_t)state.player.pos.y) != 0xFu);
}

static void test_game_over_and_retry(void)
{
    start_game();
    state.player.health = 0u;
    run_frames(1u);
    CHECK(state.scene == DOOM_SCENE_DEAD);
    memset(framebuffer, 0, sizeof(framebuffer));
    run_frames(2u);
    CHECK(count_view_ink() > 0u); /* game over text rendered */

    press(1u, 1u);
    release(1u, 1u);
    CHECK(state.scene == DOOM_SCENE_PLAY);
    CHECK(state.player.health == 100u);
    CHECK(state.player.keys == 0u);
}

static void test_level_clear(void)
{
    start_game();
    /* Teleport next to the exit cell 'X' (0x7) and walk onto it. */
    {
        uint8_t x;
        uint8_t y;
        bool found = false;
        for (y = 0u; y < 57u && !found; ++y) {
            for (x = 0u; x < 64u && !found; ++x) {
                if (test_block_at(x, y) == 0x7u) {
                    state.player.pos.x = (float)x - 1.0f + 0.5f;
                    state.player.pos.y = (float)y + 0.5f;
                    found = true;
                }
            }
        }
        CHECK(found);
        state.player.dir.x = 1.0f;
        state.player.dir.y = 0.0f;
        state.player.velocity = 0.2f;
    }
    press(5u, 1u); /* 8 = forward */
    /* At 16 ms per frame the engine delta is ~0.24 of the 66.7 ms upstream
     * frame, so 10 frames only cover ~0.5 cells; 20 frames are enough to
     * step onto the exit cell. */
    run_frames(20u);
    release(5u, 1u);
    CHECK(state.scene == DOOM_SCENE_WIN);
    memset(framebuffer, 0, sizeof(framebuffer));
    run_frames(2u);
    CHECK(count_view_ink() > 0u); /* level clear text rendered */
}

int main(void)
{
    test_state_size();
    test_title_and_start();
    test_movement_and_collision();
    test_movement_speed();
    test_game_over_and_retry();
    test_level_clear();
    if (failures == 0) {
        printf("doom_nano_tests: all checks passed\n");
    }
    return failures == 0 ? 0 : 1;
}

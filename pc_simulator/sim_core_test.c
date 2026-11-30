#include "d991_sim_core.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

static void check(bool condition, const char *message)
{
    if (!condition) {
        fprintf(stderr, "CHECK FAILED: %s\n", message);
        d991_sim_shutdown();
        exit(1);
    }
}

static d991_sim_snapshot_t press_and_wait(uint8_t row, uint8_t column)
{
    char command[24];
    static d991_sim_observation_t observation;
    (void)snprintf(command, sizeof(command), "STEP|%u|%u", row, column);
    check(d991_sim_observe(command, &observation, 5000u), "step timeout");
    return observation.screen;
}

int main(void)
{
    d991_sim_snapshot_t snapshot;
    check(d991_sim_init(NULL), "QEMU initialization");
    check(d991_sim_snapshot(&snapshot), "initial snapshot");
    check(snapshot.connected && snapshot.display_enabled && !snapshot.powered_off,
          "initial state");
    /* Let the foreground finish the deferred startup steps. */
    Sleep(800u);
    check(d991_sim_snapshot(&snapshot), "snapshot after startup");

    snapshot = press_and_wait(7u, 0u);
    snapshot = press_and_wait(7u, 3u);
    snapshot = press_and_wait(7u, 1u);
    check(strcmp(snapshot.expression, "1+2") == 0, "expression is 1+2");
    snapshot = press_and_wait(8u, 4u);
    check(strcmp(snapshot.result, "3") == 0, "result is 3");

    snapshot = press_and_wait(0u, 4u);
    check(snapshot.screen == CALCULATOR_UI_SCREEN_MENU, "HOME opens");
    snapshot = press_and_wait(5u, 4u);
    check(snapshot.screen == CALCULATOR_UI_SCREEN_CALCULATE &&
          strcmp(snapshot.expression, "1+2") == 0 && strcmp(snapshot.result, "3") == 0,
          "canceling HOME preserves the calculation");
    snapshot = press_and_wait(0u, 4u);
    snapshot = press_and_wait(6u, 0u);
    check(snapshot.app == CALCULATOR_UI_APP_MATRIX &&
          snapshot.screen == CALCULATOR_UI_SCREEN_MATRIX_TARGET, "HOME opens Matrix definitions");
    check(snapshot.expression[0] == '\0', "Matrix starts with an empty input line");
    snapshot = press_and_wait(5u, 4u); /* leave the definition prompt */

    snapshot = press_and_wait(0u, 1u);
    check(snapshot.alpha && !snapshot.shift, "ALPHA latched");
    snapshot = press_and_wait(0u, 0u);
    check(snapshot.alpha && snapshot.shift &&
          snapshot.app < CALCULATOR_UI_BUILTIN_APP_COUNT, "both modifiers latched");
    snapshot = press_and_wait(8u, 4u);
    check(snapshot.app >= CALCULATOR_UI_BUILTIN_APP_COUNT,
          "EXE with both modifiers starts the single ROM extension");
    Sleep(250u);
    check(d991_sim_snapshot(&snapshot), "control engineering LCD");
    d991_sim_snapshot_t course = press_and_wait(8u, 4u);
    check(memcmp(course.framebuffer, snapshot.framebuffer, sizeof(course.framebuffer)) != 0,
          "EXE opens the first chapter, Formula Reference, on the native LCD");

    /* A stable native page must still accept the first key after quiet idle. */
    Sleep(400u);
    snapshot = press_and_wait(1u, 2u); /* DOWN */
    check(snapshot.native_active && snapshot.input_queue_dropped == 0u &&
          memcmp(snapshot.framebuffer, course.framebuffer, sizeof(course.framebuffer)) != 0,
          "first key wakes a static native menu");

    d991_sim_hard_reset();
    check(d991_sim_wait_for_frame(0u, 5000u), "frame after reset");
    check(d991_sim_snapshot(&snapshot) && snapshot.app == CALCULATOR_UI_APP_CALCULATE,
          "reset returns to Calculator");
    d991_sim_shutdown();
    printf("D991 QEMU Cortex-M4 core passed; log: %s\n", d991_sim_protocol_log_path());
    return 0;
}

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

#ifndef D991_QEMU_CURRENT_FIRMWARE
static d991_sim_snapshot_t wait_after(uint32_t sequence)
{
    d991_sim_snapshot_t snapshot = {0};
    check(d991_sim_wait_for_frame(sequence, 3000u), "frame timeout");
    check(d991_sim_snapshot(&snapshot), "snapshot unavailable");
    check(snapshot.connected, "QEMU disconnected");
    check(snapshot.frame_sequence > sequence, "frame sequence did not advance");
    return snapshot;
}
#endif

static d991_sim_snapshot_t press_and_wait(d991_sim_snapshot_t snapshot,
                                          uint8_t row, uint8_t column)
{
#ifdef D991_QEMU_CURRENT_FIRMWARE
    char command[24];
    static d991_sim_observation_t observation;
    (void)snapshot;
    (void)snprintf(command, sizeof(command), "STEP|%u|%u", row, column);
    check(d991_sim_observe(command, &observation, 5000u), "step timeout");
    return observation.screen;
#else
    d991_sim_press(row, column);
    return wait_after(snapshot.frame_sequence);
#endif
}

int main(void)
{
    d991_sim_snapshot_t snapshot;
    check(d991_sim_init(NULL), "QEMU initialization");
    check(d991_sim_snapshot(&snapshot), "initial snapshot");
    check(snapshot.connected && snapshot.display_enabled && !snapshot.powered_off,
          "initial state");
#ifdef D991_QEMU_CURRENT_FIRMWARE
    /* The original firmware initializes storage and providers after idle. */
    Sleep(800u);
    check(d991_sim_snapshot(&snapshot), "snapshot after startup");
#endif

    snapshot = press_and_wait(snapshot, 7u, 0u);
    snapshot = press_and_wait(snapshot, 7u, 3u);
    snapshot = press_and_wait(snapshot, 7u, 1u);
    check(strcmp(snapshot.expression, "1+2") == 0, "expression is 1+2");
    snapshot = press_and_wait(snapshot, 8u, 4u);
    check(strcmp(snapshot.result, "3") == 0, "result is 3");

#ifdef D991_QEMU_CURRENT_FIRMWARE
    snapshot = press_and_wait(snapshot, 0u, 4u);
    check(snapshot.screen == CALCULATOR_UI_SCREEN_MENU, "HOME opens");
    snapshot = press_and_wait(snapshot, 5u, 4u);
    check(snapshot.screen == CALCULATOR_UI_SCREEN_CALCULATE &&
          strcmp(snapshot.expression, "1+2") == 0 && strcmp(snapshot.result, "3") == 0,
          "canceling HOME preserves the calculation");
    snapshot = press_and_wait(snapshot, 0u, 4u);
    snapshot = press_and_wait(snapshot, 6u, 0u);
    check(snapshot.app == CALCULATOR_UI_APP_MATRIX &&
          snapshot.screen == CALCULATOR_UI_SCREEN_MATRIX_TARGET, "HOME opens Matrix definitions");
    check(snapshot.expression[0] == '\0', "Matrix starts with an empty input line");
    snapshot = press_and_wait(snapshot, 5u, 4u); /* leave the definition prompt */

    snapshot = press_and_wait(snapshot, 0u, 1u);
    check(snapshot.alpha && !snapshot.shift, "ALPHA latched");
    snapshot = press_and_wait(snapshot, 0u, 0u);
    check(snapshot.alpha && snapshot.shift &&
          snapshot.app < CALCULATOR_UI_BUILTIN_APP_COUNT, "both modifiers latched");
    snapshot = press_and_wait(snapshot, 8u, 4u);
    check(snapshot.app >= CALCULATOR_UI_BUILTIN_APP_COUNT,
          "EXE with both modifiers starts the single ROM extension");
    Sleep(250u);
    check(d991_sim_snapshot(&snapshot), "control engineering LCD");
    d991_sim_snapshot_t course = press_and_wait(snapshot, 8u, 4u);
    check(memcmp(course.framebuffer, snapshot.framebuffer, sizeof(course.framebuffer)) != 0,
          "EXE opens the first chapter, Formula Reference, on the native LCD");

    /* A stable native page must still accept the first key after quiet idle. */
    Sleep(400u);
    snapshot = press_and_wait(course, 1u, 2u); /* DOWN */
    check(snapshot.native_active && snapshot.input_queue_dropped == 0u &&
          memcmp(snapshot.framebuffer, course.framebuffer, sizeof(course.framebuffer)) != 0,
          "first key wakes a static native menu");
#else
    check(d991_sim_send_command("STATUS"), "STATUS command");
    Sleep(100u);
    check(d991_sim_snapshot(&snapshot), "status snapshot");
    check(snapshot.pool_capacity == 40u * 1024u, "pool capacity");
    check(snapshot.pool_largest_free >= 37u * 1024u &&
          snapshot.pool_free_fragments == 1u, "pool fragmentation metrics");
    check(snapshot.stack_min_free[0] != 0u && snapshot.stack_min_free[1] != 0u,
          "stack watermarks");

    check(d991_sim_send_command("FAULT|OOM"), "OOM injection");
    Sleep(20u);
    check(d991_sim_send_command("STATUS"), "STATUS after OOM");
    Sleep(20u);
    check(d991_sim_snapshot(&snapshot) && snapshot.connected &&
          snapshot.pool_allocation_failures >= 1u, "alive after OOM");
#endif

    d991_sim_hard_reset();
    check(d991_sim_wait_for_frame(0u, 5000u), "frame after reset");
    check(d991_sim_snapshot(&snapshot) && snapshot.app == CALCULATOR_UI_APP_CALCULATE,
          "reset returns to Calculator");
    d991_sim_shutdown();
    printf("D991 QEMU Cortex-M4 core passed; log: %s\n", d991_sim_protocol_log_path());
    return 0;
}

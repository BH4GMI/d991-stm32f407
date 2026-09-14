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

static d991_sim_snapshot_t wait_after(uint32_t sequence)
{
    d991_sim_snapshot_t snapshot = {0};
    check(d991_sim_wait_for_frame(sequence, 3000u), "frame timeout");
    check(d991_sim_snapshot(&snapshot), "snapshot unavailable");
    check(snapshot.connected, "QEMU disconnected");
    check(snapshot.frame_sequence > sequence, "frame sequence did not advance");
    return snapshot;
}

static d991_sim_snapshot_t press_and_wait(d991_sim_snapshot_t snapshot,
                                          uint8_t row, uint8_t column)
{
    d991_sim_press(row, column);
    return wait_after(snapshot.frame_sequence);
}

int main(void)
{
    d991_sim_snapshot_t snapshot;
    check(d991_sim_init(NULL), "QEMU initialization");
    check(d991_sim_snapshot(&snapshot), "initial snapshot");
    check(snapshot.connected && snapshot.display_enabled && !snapshot.powered_off,
          "initial state");

    snapshot = press_and_wait(snapshot, 7u, 0u);
    snapshot = press_and_wait(snapshot, 7u, 3u);
    snapshot = press_and_wait(snapshot, 7u, 1u);
    check(strcmp(snapshot.expression, "1+2") == 0, "expression is 1+2");
    snapshot = press_and_wait(snapshot, 8u, 4u);
    check(strcmp(snapshot.result, "3") == 0, "result is 3");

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

    d991_sim_hard_reset();
    check(d991_sim_wait_for_frame(0u, 5000u), "frame after reset");
    d991_sim_shutdown();
    printf("D991 QEMU Cortex-M4 core passed; log: %s\n", d991_sim_protocol_log_path());
    return 0;
}

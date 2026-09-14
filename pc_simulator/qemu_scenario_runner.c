#include "d991_sim_core.h"

#include <windows.h>

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void fail(unsigned line, const char *message)
{
    fprintf(stderr, "Scenario failed at line %u: %s\n", line, message);
    d991_sim_shutdown();
    exit(1);
}

static char *trim(char *text)
{
    char *end;
    while (isspace((unsigned char)*text)) ++text;
    end = text + strlen(text);
    while (end > text && isspace((unsigned char)end[-1])) --end;
    *end = '\0';
    return text;
}

static bool wait_text(bool result_field, const char *expected, DWORD timeout)
{
    DWORD started = GetTickCount();
    do {
        d991_sim_snapshot_t snapshot;
        if (d991_sim_snapshot(&snapshot)) {
            const char *actual = result_field ? snapshot.result : snapshot.expression;
            if (strcmp(actual, expected) == 0) return true;
            if (!snapshot.connected) return false;
        }
        Sleep(2u);
    } while (GetTickCount() - started < timeout);
    return false;
}

static bool wait_pool_equal(uint32_t expected, DWORD timeout)
{
    DWORD started = GetTickCount();
    do {
        d991_sim_snapshot_t before, snapshot;
        if (!d991_sim_snapshot(&before)) return false;
        if (!d991_sim_send_command("STATUS")) return false;
        do {
            Sleep(2u);
            if (!d991_sim_snapshot(&snapshot)) return false;
            if (snapshot.memory_sequence > before.memory_sequence) {
                if (snapshot.pool_used == expected) return true;
                break;
            }
        } while (GetTickCount() - started < timeout);
    } while (GetTickCount() - started < timeout);
    return false;
}

int main(int argc, char **argv)
{
    FILE *scenario;
    char raw[512];
    unsigned line_number = 0u;
    if (argc != 2) {
        fprintf(stderr, "Usage: d991_qemu_scenario.exe <scenario.d991>\n");
        return 2;
    }
    scenario = fopen(argv[1], "rb");
    if (scenario == NULL) {
        fprintf(stderr, "Cannot open scenario: %s\n", argv[1]);
        return 2;
    }
    if (!d991_sim_init(NULL)) {
        fclose(scenario);
        fprintf(stderr, "Cannot start QEMU. See build/logs/qemu_process.log\n");
        return 1;
    }
    while (fgets(raw, sizeof(raw), scenario) != NULL) {
        char *line = trim(raw);
        unsigned first, second;
        ++line_number;
        if (line_number == 1u && (unsigned char)line[0] == 0xefu &&
            (unsigned char)line[1] == 0xbbu && (unsigned char)line[2] == 0xbfu) line += 3;
        if (*line == '\0' || *line == '#') continue;
        if (sscanf(line, "KEY %u %u", &first, &second) == 2) {
            d991_sim_snapshot_t before;
            if (first > 8u || second > 5u || !d991_sim_snapshot(&before)) fail(line_number, "invalid KEY");
            d991_sim_press((uint8_t)first, (uint8_t)second);
            if (!d991_sim_wait_for_frame(before.frame_sequence, 3000u)) fail(line_number, "KEY timeout");
        } else if (strncmp(line, "WAIT_EXPR ", 10u) == 0) {
            if (!wait_text(false, line + 10u, 3000u)) fail(line_number, "expression mismatch");
        } else if (strncmp(line, "WAIT_RESULT ", 12u) == 0) {
            if (!wait_text(true, line + 12u, 5000u)) fail(line_number, "result mismatch");
        } else if (strncmp(line, "COMMAND ", 8u) == 0) {
            if (!d991_sim_send_command(line + 8u)) fail(line_number, "command send failed");
        } else if (sscanf(line, "SLEEP %u", &first) == 1) {
            if (first > 30000u) fail(line_number, "SLEEP exceeds 30 seconds");
            Sleep(first);
        } else if (strcmp(line, "RESET") == 0) {
            d991_sim_hard_reset();
            if (!d991_sim_wait_for_frame(0u, 5000u)) fail(line_number, "RESET timeout");
        } else if (strncmp(line, "EXPECT_POOL_LE ", 15u) == 0) {
            d991_sim_snapshot_t snapshot;
            if (sscanf(line + 15u, "%u", &first) != 1 || !d991_sim_snapshot(&snapshot) ||
                snapshot.pool_used > first) fail(line_number, "pool limit exceeded");
        } else if (strncmp(line, "WAIT_POOL_EQ ", 13u) == 0) {
            if (sscanf(line + 13u, "%u", &first) != 1 ||
                !wait_pool_equal(first, 5000u)) fail(line_number, "pool did not recover");
        } else if (strncmp(line, "EXPECT_POOL_PEAK_GE ", 20u) == 0) {
            d991_sim_snapshot_t snapshot;
            if (sscanf(line + 20u, "%u", &first) != 1 || !d991_sim_snapshot(&snapshot) ||
                snapshot.pool_peak < first) fail(line_number, "pool peak too low");
        } else if (strncmp(line, "EXPECT_POOL_LARGEST_GE ", 23u) == 0) {
            d991_sim_snapshot_t snapshot;
            if (sscanf(line + 23u, "%u", &first) != 1 || !d991_sim_snapshot(&snapshot) ||
                snapshot.pool_largest_free < first) fail(line_number, "largest free block too small");
        } else if (strncmp(line, "EXPECT_POOL_FAILURES_EQ ", 24u) == 0) {
            d991_sim_snapshot_t snapshot;
            if (sscanf(line + 24u, "%u", &first) != 1 || !d991_sim_snapshot(&snapshot) ||
                snapshot.pool_allocation_failures != first) fail(line_number, "allocation failure count mismatch");
        } else if (sscanf(line, "EXPECT_STACK_GE %u %u", &first, &second) == 2) {
            d991_sim_snapshot_t snapshot;
            if (first >= 4u || !d991_sim_snapshot(&snapshot) ||
                snapshot.stack_min_free[first] < second) fail(line_number, "stack margin too small");
        } else if (strcmp(line, "EXPECT_CONNECTED") == 0) {
            d991_sim_snapshot_t snapshot;
            if (!d991_sim_snapshot(&snapshot) || !snapshot.connected) fail(line_number, "not connected");
        } else {
            fail(line_number, "unknown directive");
        }
    }
    fclose(scenario);
    printf("Scenario passed: %s\nProtocol log: %s\n", argv[1], d991_sim_protocol_log_path());
    d991_sim_shutdown();
    return 0;
}

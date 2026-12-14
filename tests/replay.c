/**
 * @file    replay.c
 * @brief   Replay a recorded cycle CSV through the real laundry.c on the PC.
 *
 * Reads any CSV with an "activity_mg" column (from tools/log_serial.ps1),
 * feeds one row per second into laundry_update(), and prints every state
 * change. This lets you try thresholds without running a real wash.
 *
 * Build and run with tests/run_replay.ps1 (it passes -DLAUNDRY_ON_THRESHOLD
 * etc. when you give -On / -Off).
 *
 * Output lines (stdout):
 *   TRANSITION <second> <FROM> <TO> <cycle_len_sec>
 *   SUMMARY rows=<n> transitions=<n> final=<STATE>
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "laundry.h"

static const char *name(machine_state_t s)
{
    return s == MACHINE_BUSY ? "BUSY" : s == MACHINE_DONE ? "DONE" : "FREE";
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: replay <cycle.csv> [--door-open-after <sec>] [--claim-at <row>]\n");
        return 2;
    }
    /* Optional: simulate someone opening the door N seconds after DONE, and
     * pressing the claim button at a given row. */
    long door_after = -1;
    long claim_at = -1;
    for (int a = 2; a + 1 < argc; a += 2) {
        if (strcmp(argv[a], "--door-open-after") == 0) {
            door_after = atol(argv[a + 1]);
        } else if (strcmp(argv[a], "--claim-at") == 0) {
            claim_at = atol(argv[a + 1]);
        } else {
            fprintf(stderr, "unknown option %s\n", argv[a]);
            return 2;
        }
    }

    FILE *f = fopen(argv[1], "r");
    if (!f) {
        fprintf(stderr, "cannot open %s\n", argv[1]);
        return 2;
    }

    char line[512];
    int col = -1;
    if (fgets(line, sizeof line, f)) {
        int i = 0;
        for (char *tok = strtok(line, ",\r\n"); tok; tok = strtok(NULL, ",\r\n"), i++) {
            if (strcmp(tok, "activity_mg") == 0) {
                col = i;
            }
        }
    }
    if (col < 0) {
        fprintf(stderr, "no activity_mg column in header\n");
        fclose(f);
        return 2;
    }

    printf("# thresholds on=%.1f off=%.1f busy_confirm=%us free_confirm=%us door_sensor=%d\n",
           (double)LAUNDRY_ON_THRESHOLD, (double)LAUNDRY_OFF_THRESHOLD,
           (unsigned)LAUNDRY_BUSY_CONFIRM_SEC, (unsigned)LAUNDRY_FREE_CONFIRM_SEC,
           LAUNDRY_HAVE_DOOR_SENSOR);

    laundry_init();
    machine_state_t prev = laundry_get_state();
    long rows = 0, transitions = 0, done_at = -1, finished_flags = 0, notify_flags = 0;
    int claim_result = -1;  /* -1 = no claim attempted */

    while (fgets(line, sizeof line, f)) {
        if (line[0] == '#' || line[0] == '\r' || line[0] == '\n') {
            continue;
        }
        char *tok = strtok(line, ",\r\n");
        for (int i = 0; tok && i < col; i++) {
            tok = strtok(NULL, ",\r\n");
        }
        if (!tok) {
            continue;
        }
        rows++;
        if (rows == claim_at) {
            claim_result = laundry_claim();
            printf("CLAIM %ld %s\n", rows, claim_result ? "accepted" : "ignored");
        }
        laundry_update((float)atof(tok));
        finished_flags += laundry_cycle_just_finished();
        notify_flags += laundry_notify_due();

        machine_state_t now = laundry_get_state();
        if (now == MACHINE_DONE && done_at < 0) {
            done_at = rows;
        }
        if (door_after >= 0 && done_at >= 0 && rows - done_at == door_after) {
            laundry_door_opened();
            now = laundry_get_state();
        }
        if (now != prev) {
            printf("TRANSITION %ld %s %s %lu\n", rows, name(prev), name(now),
                   (unsigned long)laundry_get_last_cycle_sec());
            transitions++;
            if (now != MACHINE_DONE) {
                done_at = -1;
            }
            prev = now;
        }
    }
    fclose(f);

    printf("SUMMARY rows=%ld transitions=%ld finished_flags=%ld notify_flags=%ld claimed_at_end=%u final=%s\n",
           rows, transitions, finished_flags, notify_flags,
           (unsigned)laundry_is_claimed(), name(prev));
    return 0;
}

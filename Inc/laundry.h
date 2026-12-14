/**
 * @file    laundry.h
 * @brief   LaundryLink busy/free detection: the shared interface between
 *          sensing (Person A, laundry.c) and the Wi-Fi/web side (Person B).
 *
 * Person B codes against this header only. Until laundry.c is ready, B can
 * build with a fake implementation that toggles state every 30 s.
 *
 * Feed laundry_update() one activity value per second (vibration.c). Two
 * thresholds give hysteresis so the state does not flicker:
 *
 *   FREE/DONE -> BUSY  at least LAUNDRY_BUSY_MIN_ACTIVE of the last
 *                      LAUNDRY_BUSY_CONFIRM_SEC seconds had activity >= ON.
 *                      A window, not "every second in a row", because washers
 *                      pause between agitation strokes.
 *   BUSY -> DONE       still for LAUNDRY_FREE_CONFIRM_SEC seconds in a row, so
 *                      quiet fill and soak phases, which are shorter, do not
 *                      end the cycle. Movement restarts the count only if it
 *                      lasts: at least LAUNDRY_MOVE_MIN_LOUD of the last
 *                      LAUNDRY_MOVE_WINDOW_SEC seconds >= OFF (the median of
 *                      those seconds is >= OFF). A 1-2 s bump is ignored;
 *                      every real washer phase is continuous, so it counts.
 *   DONE -> FREE       the door opens (laundry_door_opened(), door sensor).
 *
 * Without the door sensor (LAUNDRY_HAVE_DOOR_SENSOR 0) there is no DONE:
 * BUSY goes straight to FREE when the cycle ends.
 */
#ifndef LAUNDRY_H
#define LAUNDRY_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Machine state as shown on the web page, LED2 and the display. */
typedef enum {
    MACHINE_FREE = 0, /* idle, available */
    MACHINE_BUSY,     /* cycle running */
    MACHINE_DONE      /* cycle ended, clothes still inside (needs door sensor) */
} machine_state_t;

/* Timing from the proposal. */
#ifndef LAUNDRY_BUSY_CONFIRM_SEC
#define LAUNDRY_BUSY_CONFIRM_SEC   60u        /* window for sustained vibration */
#endif
#ifndef LAUNDRY_BUSY_MIN_ACTIVE
#define LAUNDRY_BUSY_MIN_ACTIVE    45u        /* seconds >= ON needed in that window */
#endif
#ifndef LAUNDRY_FREE_CONFIRM_SEC
#define LAUNDRY_FREE_CONFIRM_SEC   (5u * 60u) /* stillness before the cycle counts as ended */
#endif
/* Bump filter while BUSY: movement must fill 3 of the last 5 s to count. */
#ifndef LAUNDRY_MOVE_WINDOW_SEC
#define LAUNDRY_MOVE_WINDOW_SEC    5u
#endif
#ifndef LAUNDRY_MOVE_MIN_LOUD
#define LAUNDRY_MOVE_MIN_LOUD      3u
#endif

/* Activity thresholds in mg (std dev of |a| per second), picked from a real
 * cycle: data/washer1_normal_2026-12-13.csv (median per phase):
 *
 *   agitation 34-37   final spin 24   drain pump 14
 *   rinse fill 5.6 (min 3.7)          washer stopped 0.6 (max 1.0)
 *
 * OFF sits between "stopped" and "rinse fill" with >1 mg margin each side.
 * The old OFF of 10 mg treated the 5.7-minute rinse fill as "still" and
 * replays to a false FREE mid-cycle. Re-check with each new recording:
 *   tests/run_replay.ps1 -Csv data/<file>.csv -On <x> -Off <y> */
#ifndef LAUNDRY_ON_THRESHOLD
#define LAUNDRY_ON_THRESHOLD       20.0f      /* "clearly running" */
#endif
#ifndef LAUNDRY_OFF_THRESHOLD
#define LAUNDRY_OFF_THRESHOLD      2.5f       /* "clearly still" */
#endif

/* Set to 1 once door.c (reed switch) is wired in and calls laundry_door_opened(). */
#ifndef LAUNDRY_HAVE_DOOR_SENSOR
#define LAUNDRY_HAVE_DOOR_SENSOR   0
#endif

/** Reset the state machine to MACHINE_FREE. Call once at startup. */
void laundry_init(void);

/**
 * Feed one activity value. Call exactly once per second.
 * @param activity  std dev of the acceleration magnitude over the last
 *                  second, in mg (vibration_poll()).
 */
void laundry_update(float activity);

/** Current machine state. */
machine_state_t laundry_get_state(void);

/**
 * Seconds the cycle has been running. Counts from when the vibration started
 * (the 60 s confirmation is included). In DONE it holds the finished cycle's
 * length; in FREE it is 0.
 */
uint32_t laundry_get_elapsed_sec(void);

/** Length in seconds of the last finished cycle (0 if none yet). For the
 *  report's test numbers and the display. */
uint32_t laundry_get_last_cycle_sec(void);

/**
 * Returns 1 exactly once after any cycle ends (BUSY -> DONE, or BUSY -> FREE
 * without the door sensor), then 0 until the next cycle ends. Use it for a
 * "notify everyone" notification (the fallback if the claim button is cut).
 */
uint8_t laundry_cycle_just_finished(void);

/* ---- Claim button (days 6-8) ---------------------------------------------
 * Whoever starts a load presses the board's button to claim it. Only a
 * claimed cycle produces a notification, and the claim is cleared when the
 * cycle ends, so the next load starts unclaimed. Pressing again while
 * claimed keeps it claimed (the same button also marks events in the CSV
 * log, so it must not toggle).
 */

/** Claim the current load. Accepted only while BUSY.
 *  @return 1 if the load is now claimed, 0 if ignored (not BUSY). */
uint8_t laundry_claim(void);

/** 1 while the running cycle is claimed. */
uint8_t laundry_is_claimed(void);

/**
 * Returns 1 exactly once after a CLAIMED cycle ends, then 0. Send the
 * "Washer 1 is done" push notification when this returns 1 (Person B).
 * Independent of laundry_cycle_just_finished(): reading one does not clear
 * the other.
 */
uint8_t laundry_notify_due(void);

/** Door sensor event (door.c): call when the door goes from closed to open.
 *  Moves DONE -> FREE; ignored in other states. */
void laundry_door_opened(void);

#ifdef __cplusplus
}
#endif

#endif /* LAUNDRY_H */

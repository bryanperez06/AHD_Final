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
 *   BUSY -> DONE       activity <  OFF for LAUNDRY_FREE_CONFIRM_SEC seconds in
 *                      a row (any reading >= OFF restarts the count), so quiet
 *                      fill and soak phases, which are shorter, do not end
 *                      the cycle.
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

/* Activity thresholds in mg (std dev of |a| per second; ~1 mg when still on
 * the bench). PLACEHOLDERS until they are picked from a real recorded cycle:
 * replay the CSV with tests/run_replay.ps1 -On <x> -Off <y> to try values. */
#ifndef LAUNDRY_ON_THRESHOLD
#define LAUNDRY_ON_THRESHOLD       30.0f      /* TODO(A): "clearly running" */
#endif
#ifndef LAUNDRY_OFF_THRESHOLD
#define LAUNDRY_OFF_THRESHOLD      10.0f      /* TODO(A): "clearly still" */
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
 * Returns 1 exactly once after a cycle ends (BUSY -> DONE, or BUSY -> FREE
 * without the door sensor), then 0 until the next cycle ends. Use it to send
 * the "Washer 1 is done" notification.
 */
uint8_t laundry_cycle_just_finished(void);

/** Door sensor event (door.c): call when the door goes from closed to open.
 *  Moves DONE -> FREE; ignored in other states. */
void laundry_door_opened(void);

#ifdef __cplusplus
}
#endif

#endif /* LAUNDRY_H */

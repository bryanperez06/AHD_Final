/**
 * @file    laundry.h
 * @brief   LaundryLink busy/free detection: the shared interface between
 *          sensing (Person A, laundry.c) and the Wi-Fi/web side (Person B).
 *
 * Person B codes against this header only. Until laundry.c is ready, B can
 * build with a fake implementation that toggles state every 30 s.
 *
 * Detection (see proposal, days 3-5):
 *   FREE -> BUSY  when activity stays above LAUNDRY_ON_THRESHOLD for
 *                 LAUNDRY_BUSY_CONFIRM_SEC.
 *   BUSY -> DONE  when activity stays below LAUNDRY_OFF_THRESHOLD for
 *                 LAUNDRY_FREE_CONFIRM_SEC (quiet fill/soak phases are shorter).
 *   DONE -> FREE  when the door opens (door sensor add-on). Without the door
 *                 sensor, DONE is skipped and BUSY goes straight to FREE.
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

/* Timing from the proposal. Thresholds are placeholders until they are
 * picked from the recorded cycle plot in data/. */
#define LAUNDRY_BUSY_CONFIRM_SEC   60u      /* sustained vibration before BUSY */
#define LAUNDRY_FREE_CONFIRM_SEC   (5u * 60u) /* stillness before cycle counts as ended */
#define LAUNDRY_ON_THRESHOLD       0.0f     /* TODO(A): "clearly running" activity level */
#define LAUNDRY_OFF_THRESHOLD      0.0f     /* TODO(A): "clearly still" activity level */

/** Reset the state machine to MACHINE_FREE. Call once at startup. */
void laundry_init(void);

/**
 * Feed one activity value. Call exactly once per second.
 * @param activity  std-dev (or mean absolute change) of the acceleration
 *                  magnitude over the last second; ~0 when the machine is still.
 */
void laundry_update(float activity);

/** Current machine state. */
machine_state_t laundry_get_state(void);

/** Seconds the current cycle has been running (0 when FREE). */
uint32_t laundry_get_elapsed_sec(void);

/**
 * Returns 1 exactly once after a cycle ends (BUSY -> DONE, or BUSY -> FREE
 * without the door sensor), then 0 until the next cycle ends. Use it to send
 * the "Washer 1 is done" notification.
 */
uint8_t laundry_cycle_just_finished(void);

#ifdef __cplusplus
}
#endif

#endif /* LAUNDRY_H */

/**
 * @file    laundry.c
 * @brief   LaundryLink FREE/BUSY/DONE state machine and load claim
 *          (Person A, days 3-8).
 *
 * Pure logic with no HAL calls, so the same file builds for the board and
 * for the PC replay test (tests/replay.c). See laundry.h for the rules.
 */
#include "laundry.h"

static machine_state_t state;
/* Sliding window of the last LAUNDRY_BUSY_CONFIRM_SEC seconds: 1 = active. */
static uint8_t window[LAUNDRY_BUSY_CONFIRM_SEC];
static uint32_t window_pos;
static uint32_t active_count;  /* number of 1s in window */
static uint32_t quiet_run;     /* consecutive still seconds while BUSY */
/* Bump filter while BUSY: the last LAUNDRY_MOVE_WINDOW_SEC seconds, 1 = >= OFF. */
static uint8_t move_window[LAUNDRY_MOVE_WINDOW_SEC];
static uint32_t move_pos;
static uint32_t loud_count;    /* number of 1s in move_window */
static uint32_t elapsed_sec;   /* current cycle length (see header) */
static uint32_t last_cycle_sec;
static uint8_t finished_flag;
static uint8_t claimed;        /* current cycle claimed by the button */
static uint8_t notify_flag;    /* a claimed cycle ended; read by laundry_notify_due() */

static void clear_window(void)
{
    for (uint32_t i = 0; i < LAUNDRY_BUSY_CONFIRM_SEC; i++) {
        window[i] = 0;
    }
    window_pos = 0;
    active_count = 0;
}

/* Start of a cycle: treat the last few seconds as moving (they were). */
static void fill_move_window(void)
{
    for (uint32_t i = 0; i < LAUNDRY_MOVE_WINDOW_SEC; i++) {
        move_window[i] = 1;
    }
    move_pos = 0;
    loud_count = LAUNDRY_MOVE_WINDOW_SEC;
}

void laundry_init(void)
{
    state = MACHINE_FREE;
    clear_window();
    fill_move_window();
    quiet_run = 0;
    elapsed_sec = 0;
    last_cycle_sec = 0;
    finished_flag = 0;
    claimed = 0;
    notify_flag = 0;
}

static void end_cycle(void)
{
    /* The last quiet_run seconds were the machine sitting still after it
     * finished, so they are not part of the cycle. */
    last_cycle_sec = (elapsed_sec > quiet_run) ? (elapsed_sec - quiet_run) : 0u;
    finished_flag = 1;
    if (claimed) {
        notify_flag = 1;
        claimed = 0;  /* the next load starts unclaimed */
    }
    quiet_run = 0;
#if LAUNDRY_HAVE_DOOR_SENSOR
    state = MACHINE_DONE;
    elapsed_sec = last_cycle_sec;  /* hold the finished length while DONE */
#else
    state = MACHINE_FREE;
    elapsed_sec = 0;
#endif
}

void laundry_update(float activity)
{
    switch (state) {
    case MACHINE_FREE:
    case MACHINE_DONE:
    {
        /* Slide the window: drop the oldest second, add this one. */
        uint8_t active = (activity >= LAUNDRY_ON_THRESHOLD) ? 1u : 0u;
        active_count -= window[window_pos];
        window[window_pos] = active;
        active_count += active;
        window_pos = (window_pos + 1u) % LAUNDRY_BUSY_CONFIRM_SEC;

        if (active_count >= LAUNDRY_BUSY_MIN_ACTIVE) {
            state = MACHINE_BUSY;
            /* The vibration started about one window ago. */
            elapsed_sec = LAUNDRY_BUSY_CONFIRM_SEC;
            quiet_run = 0;
            clear_window();
            fill_move_window();
        }
        break;
    }

    case MACHINE_BUSY:
    {
        elapsed_sec++;
        uint8_t loud = (activity >= LAUNDRY_OFF_THRESHOLD) ? 1u : 0u;
        loud_count -= move_window[move_pos];
        move_window[move_pos] = loud;
        loud_count += loud;
        move_pos = (move_pos + 1u) % LAUNDRY_MOVE_WINDOW_SEC;

        if (loud_count >= LAUNDRY_MOVE_MIN_LOUD) {
            quiet_run = 0;  /* lasting movement: the cycle is still going */
        } else {
            quiet_run++;    /* still, or a short bump */
        }
        if (quiet_run >= LAUNDRY_FREE_CONFIRM_SEC) {
            end_cycle();
        }
        break;
    }
    }
}

machine_state_t laundry_get_state(void)
{
    return state;
}

uint32_t laundry_get_elapsed_sec(void)
{
    return elapsed_sec;
}

uint32_t laundry_get_last_cycle_sec(void)
{
    return last_cycle_sec;
}

uint8_t laundry_cycle_just_finished(void)
{
    uint8_t f = finished_flag;
    finished_flag = 0;
    return f;
}

uint8_t laundry_claim(void)
{
    if (state != MACHINE_BUSY) {
        return 0;
    }
    claimed = 1;
    return 1;
}

uint8_t laundry_is_claimed(void)
{
    return claimed;
}

uint8_t laundry_notify_due(void)
{
    uint8_t f = notify_flag;
    notify_flag = 0;
    return f;
}

void laundry_door_opened(void)
{
    if (state == MACHINE_DONE) {
        state = MACHINE_FREE;
        elapsed_sec = 0;
        clear_window();
    }
}

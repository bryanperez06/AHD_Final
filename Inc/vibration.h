/**
 * @file    vibration.h
 * @brief   Accelerometer sampling and the once-per-second "activity" value
 *          (Person A).
 *
 * TIM6 ticks at 50 Hz. Each tick, the TIM6 interrupt reads X/Y/Z from the
 * on-board LSM6DSL and stores the acceleration magnitude. Every 50 samples
 * (1 s) it computes the activity: the standard deviation of the magnitude,
 * in mg, and puts it in a queue. A still machine gives under 1 mg; a running
 * washer gives 10-50 mg. This value is what laundry_update() takes.
 *
 * Sampling runs in the interrupt so the Wi-Fi code can block the main loop
 * (waiting for a browser, reconnecting) without losing samples. The queue
 * holds VIBRATION_QUEUE_SEC seconds; the main loop drains it with
 * vibration_poll().
 */
#ifndef VIBRATION_H
#define VIBRATION_H

#include <stdint.h>
#include "stm32l4xx_hal.h"

#define VIBRATION_SAMPLE_HZ  50u
#define VIBRATION_QUEUE_SEC  64u   /* longest main-loop stall without data loss */

extern TIM_HandleTypeDef htim6;

/** Set up the accelerometer and start the 50 Hz sample timer.
 *  @return 0 on success, -1 if the LSM6DSL does not answer. */
int vibration_init(void);

/**
 * Take the oldest finished second from the queue. Call in a loop until it
 * returns 0, so a backlog after a long stall is processed in order.
 * @param activity_mg  set to that second's activity value
 * @return 1 if a value was returned, 0 if the queue is empty
 */
int vibration_poll(float *activity_mg);

/** Seconds dropped because the queue was full (the main loop was blocked
 *  for more than VIBRATION_QUEUE_SEC). Returns the count since the last
 *  call and resets it. */
uint32_t vibration_take_dropped(void);

#endif /* VIBRATION_H */

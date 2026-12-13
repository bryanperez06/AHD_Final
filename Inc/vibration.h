/**
 * @file    vibration.h
 * @brief   Accelerometer sampling and the once-per-second "activity" value
 *          (Person A, days 1-2).
 *
 * TIM6 ticks at 50 Hz. On each tick the main loop reads X/Y/Z from the
 * on-board LSM6DSL and stores the acceleration magnitude. Every 50 samples
 * (1 s) it computes the activity: the standard deviation of the magnitude,
 * in mg. A still machine gives a few mg (sensor noise); a running washer
 * gives much more. This value is what laundry_update() takes.
 */
#ifndef VIBRATION_H
#define VIBRATION_H

#include <stdint.h>
#include "stm32l4xx_hal.h"

#define VIBRATION_SAMPLE_HZ  50u

extern TIM_HandleTypeDef htim6;

/** Set up the accelerometer and start the 50 Hz sample timer.
 *  @return 0 on success, -1 if the LSM6DSL does not answer. */
int vibration_init(void);

/**
 * Call from the main loop as often as possible. Takes a sample when the timer
 * says one is due.
 * @param activity_mg  set to the new activity value when one is ready
 * @return 1 once per second when a new activity value is ready, else 0
 */
int vibration_poll(float *activity_mg);

#endif /* VIBRATION_H */

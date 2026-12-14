/**
 * @file    ui.h
 * @brief   Blue user button and LED2, driven from the 50 Hz TIM6 interrupt
 *          so they stay responsive while the Wi-Fi code blocks the main loop.
 *
 * LED2:
 *   FREE             off
 *   BUSY             solid
 *   BUSY, claimed    solid with a 100 ms dark flick every second
 *   DONE             blinking 1 Hz
 *   press while BUSY 3 fast blinks (claim confirmation), then the above
 */
#ifndef UI_H
#define UI_H

#include <stdint.h>

/** Called by vibration.c from the TIM6 interrupt, 50 times a second. */
void ui_tick_isr(void);

/** Debounced button presses since the last call (main loop). */
uint32_t ui_take_presses(void);

#endif /* UI_H */

/**
 * @file    ui.c
 * @brief   Button debounce and LED2 patterns at 50 Hz. See ui.h.
 */
#include "ui.h"
#include "main.h"
#include "laundry.h"

#define TICK_HZ            50u
#define TICKS_PER_100MS    5u
#define CONFIRM_TICKS      (6u * TICKS_PER_100MS)  /* off-on x3, 100 ms each */

static volatile uint32_t presses;   /* written in the interrupt */
static uint32_t presses_taken;      /* main loop's copy */

static uint8_t last_raw;            /* level at the previous tick */
static uint8_t stable;              /* debounced level: 1 = pressed */
static uint8_t confirm_left;        /* ticks of claim confirmation left */
static uint8_t phase;               /* 0..TICK_HZ-1, position in the second */

void ui_tick_isr(void)
{
    /* Button: low while pressed. A change counts once the pin reads the same
     * on two ticks in a row (20 ms apart), so contact bounce is ignored. */
    uint8_t raw = (BSP_PB_GetState(BUTTON_USER) == GPIO_PIN_RESET);
    if (raw == last_raw && raw != stable) {
        stable = raw;
        if (stable) {
            presses = presses + 1u;
            /* Confirm at once; the main loop does the actual claim, which can
             * be up to a few seconds later while Wi-Fi is busy. */
            if (laundry_get_state() == MACHINE_BUSY) {
                confirm_left = CONFIRM_TICKS;
            }
        }
    }
    last_raw = raw;

    phase = (uint8_t)((phase + 1u) % TICK_HZ);

    uint8_t on;
    if (confirm_left > 0u) {
        uint32_t done = CONFIRM_TICKS - confirm_left;
        on = (uint8_t)(((done / TICKS_PER_100MS) % 2u) == 1u);
        confirm_left--;
    } else {
        switch (laundry_get_state()) {
        case MACHINE_BUSY:
            on = laundry_is_claimed() ? (uint8_t)(phase >= TICKS_PER_100MS) : 1u;
            break;
        case MACHINE_DONE:
            on = (uint8_t)(phase < TICK_HZ / 2u);
            break;
        default:
            on = 0;
            break;
        }
    }
    if (on) {
        BSP_LED_On(LED2);
    } else {
        BSP_LED_Off(LED2);
    }
}

uint32_t ui_take_presses(void)
{
    uint32_t total = presses;
    uint32_t n = total - presses_taken;
    presses_taken = total;
    return n;
}

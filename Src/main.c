/**
 * @file    main.c
 * @brief   LaundryLink - vibration sensing, FREE/BUSY/DONE detection and
 *          the claim button (Person A, days 1-8).
 *
 * Streams one CSV line per second over the ST-LINK virtual COM port
 * (115200 8N1):
 *
 *     seconds,activity_mg,mark,state
 *
 *   activity_mg  std dev of the acceleration magnitude over that second
 *   mark         1 if the blue user button was pressed during that second.
 *                Press it while recording to tag cycle events (start, soak,
 *                spin, end) so they line up with the plot.
 *   state        FREE, BUSY or DONE from laundry.c
 *
 * Lines starting with '#' are comments (state changes and claims are
 * reported this way); tools/log_serial.ps1 shows them but does not save them.
 *
 * Blue user button (debounced): always sets the CSV mark; while BUSY it also
 * claims the load (laundry_claim()), so the owner gets the "done"
 * notification.
 *
 * LED2:
 *   FREE             off
 *   BUSY             solid
 *   BUSY, claimed    solid with a short dark flick every second
 *   DONE             blinking 1 Hz
 *   claim accepted   3 fast blinks, then back to the pattern above
 */
#include <stdio.h>
#include "main.h"
#include "vibration.h"
#include "laundry.h"

UART_HandleTypeDef huart_debug;

static void SystemClock_Config(void);
static void DebugUart_Init(void);

static const char *state_name(machine_state_t s)
{
    switch (s) {
    case MACHINE_BUSY: return "BUSY";
    case MACHINE_DONE: return "DONE";
    default:           return "FREE";
    }
}

/* ---- Button ---------------------------------------------------------------
 * The pin must read the same for BUTTON_DEBOUNCE_MS before a change counts,
 * so contact bounce cannot produce extra presses. */
#define BUTTON_DEBOUNCE_MS  30u

/** Call every loop. Returns 1 once per real press (debounced). */
static uint8_t button_pressed_event(uint32_t now_ms)
{
    static uint8_t stable = 0;       /* debounced level: 1 = pressed */
    static uint8_t last_raw = 0;
    static uint32_t raw_since = 0;

    uint8_t raw = (BSP_PB_GetState(BUTTON_USER) == GPIO_PIN_RESET); /* low = pressed */
    if (raw != last_raw) {
        last_raw = raw;
        raw_since = now_ms;
    }
    if (raw != stable && (now_ms - raw_since) >= BUTTON_DEBOUNCE_MS) {
        stable = raw;
        return stable;  /* report the press edge only, not the release */
    }
    return 0;
}

/* ---- LED2 -----------------------------------------------------------------*/
#define CONFIRM_BLINK_MS  100u   /* claim confirmation: 3 blinks = 6 x 100 ms */
#define CONFIRM_TOTAL_MS  (6u * CONFIRM_BLINK_MS)

static uint32_t confirm_start_ms;
static uint8_t confirm_active;

static void led_confirm_claim(uint32_t now_ms)
{
    confirm_start_ms = now_ms;
    confirm_active = 1;
}

/** Call every loop: sets LED2 from the state, the claim and the time. */
static void led_update(uint32_t now_ms, machine_state_t s, uint8_t claimed)
{
    uint8_t on;
    if (confirm_active && (now_ms - confirm_start_ms) < CONFIRM_TOTAL_MS) {
        /* off-on-off-on-off-on, 100 ms each */
        on = (uint8_t)((((now_ms - confirm_start_ms) / CONFIRM_BLINK_MS) % 2u) == 1u);
    } else {
        confirm_active = 0;
        uint32_t phase = now_ms % 1000u;
        if (s == MACHINE_BUSY) {
            on = claimed ? (uint8_t)(phase >= 100u) : 1u;  /* claimed: dark 100 ms/s */
        } else if (s == MACHINE_DONE) {
            on = (uint8_t)(phase < 500u);
        } else {
            on = 0;
        }
    }
    if (on) {
        BSP_LED_On(LED2);
    } else {
        BSP_LED_Off(LED2);
    }
}

int main(void)
{
    HAL_Init();
    SystemClock_Config();

    BSP_LED_Init(LED2);
    BSP_PB_Init(BUTTON_USER, BUTTON_MODE_GPIO);
    DebugUart_Init();

    printf("\r\n# LaundryLink vibration logger (B-L4S5I-IOT01A, %lu MHz)\r\n",
           (unsigned long)(HAL_RCC_GetSysClockFreq() / 1000000u));

    if (vibration_init() != 0) {
        printf("# ERROR: LSM6DSL accelerometer not responding\r\n");
        Error_Handler();
    }
    laundry_init();
    printf("# thresholds: on %.1f mg, off %.1f mg; busy when %u of %u s active, done after %u s still\r\n",
           (double)LAUNDRY_ON_THRESHOLD, (double)LAUNDRY_OFF_THRESHOLD,
           (unsigned)LAUNDRY_BUSY_MIN_ACTIVE, (unsigned)LAUNDRY_BUSY_CONFIRM_SEC,
           (unsigned)LAUNDRY_FREE_CONFIRM_SEC);
    printf("seconds,activity_mg,mark,state\r\n");

    uint32_t seconds = 0;
    uint8_t mark = 0;
    machine_state_t prev = laundry_get_state();

    for (;;) {
        uint32_t now_ms = HAL_GetTick();
        float activity;
        if (vibration_poll(&activity)) {
            seconds++;
            uint8_t was_claimed = laundry_is_claimed();
            laundry_update(activity);
            machine_state_t now = laundry_get_state();

            /* Report changes by comparing states, not with
             * laundry_cycle_just_finished() / laundry_notify_due(): those
             * flags are read once, and the notification code (Person B)
             * needs them. */
            if (now != prev) {
                printf("# %s -> %s at %lu s", state_name(prev), state_name(now),
                       (unsigned long)seconds);
                if (prev == MACHINE_BUSY) {
                    printf(" (cycle length %lu s, %s)",
                           (unsigned long)laundry_get_last_cycle_sec(),
                           was_claimed ? "claimed: notification due" : "not claimed: no notification");
                }
                printf("\r\n");
                prev = now;
            }

            printf("%lu,%.2f,%u,%s\r\n", (unsigned long)seconds, (double)activity,
                   mark, state_name(now));
            mark = 0;
        }

        if (button_pressed_event(now_ms)) {
            mark = 1;  /* CSV mark for the current second */
            if (laundry_is_claimed()) {
                led_confirm_claim(now_ms);  /* already claimed: just confirm again */
            } else if (laundry_claim()) {
                printf("# load claimed at %lu s\r\n", (unsigned long)seconds);
                led_confirm_claim(now_ms);
            } else {
                printf("# button: claim ignored (machine is %s)\r\n",
                       state_name(laundry_get_state()));
            }
        }

        led_update(now_ms, laundry_get_state(), laundry_is_claimed());
    }
}

/* printf() -> syscall.c _write() -> __io_putchar() -> USART1. */
int __io_putchar(int ch)
{
    uint8_t c = (uint8_t)ch;
    HAL_UART_Transmit(&huart_debug, &c, 1, HAL_MAX_DELAY);
    return ch;
}

static void DebugUart_Init(void)
{
    huart_debug.Instance = DISCOVERY_COM1;
    huart_debug.Init.BaudRate = 115200;
    huart_debug.Init.WordLength = UART_WORDLENGTH_8B;
    huart_debug.Init.StopBits = UART_STOPBITS_1;
    huart_debug.Init.Parity = UART_PARITY_NONE;
    huart_debug.Init.Mode = UART_MODE_TX_RX;
    huart_debug.Init.HwFlowCtl = UART_HWCONTROL_NONE;
    huart_debug.Init.OverSampling = UART_OVERSAMPLING_16;
    huart_debug.Init.OneBitSampling = UART_ONE_BIT_SAMPLE_DISABLE;
    huart_debug.AdvancedInit.AdvFeatureInit = UART_ADVFEATURE_NO_INIT;
    BSP_COM_Init(COM1, &huart_debug); /* sets up PB6/PB7 and calls HAL_UART_Init */
}

/**
 * 120 MHz from MSI (4 MHz) through the PLL, voltage range 1 boost.
 * Taken from ST's B-L4S5I-IOT01A template project.
 */
static void SystemClock_Config(void)
{
    RCC_ClkInitTypeDef clk = {0};
    RCC_OscInitTypeDef osc = {0};

    __HAL_RCC_PWR_CLK_ENABLE();
    HAL_PWREx_ControlVoltageScaling(PWR_REGULATOR_VOLTAGE_SCALE1_BOOST);
    __HAL_RCC_PWR_CLK_DISABLE();

    osc.OscillatorType = RCC_OSCILLATORTYPE_MSI;
    osc.MSIState = RCC_MSI_ON;
    osc.MSICalibrationValue = RCC_MSICALIBRATION_DEFAULT;
    osc.MSIClockRange = RCC_MSIRANGE_6;
    osc.PLL.PLLState = RCC_PLL_ON;
    osc.PLL.PLLSource = RCC_PLLSOURCE_MSI;
    osc.PLL.PLLM = 1;
    osc.PLL.PLLN = 60;
    osc.PLL.PLLR = 2;
    osc.PLL.PLLQ = 2;
    osc.PLL.PLLP = 7;
    if (HAL_RCC_OscConfig(&osc) != HAL_OK) {
        Error_Handler();
    }

    /* Step through AHB /2 first to avoid undershoot when jumping to 120 MHz. */
    clk.ClockType = RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_HCLK |
                    RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
    clk.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
    clk.AHBCLKDivider = RCC_SYSCLK_DIV2;
    clk.APB1CLKDivider = RCC_HCLK_DIV1;
    clk.APB2CLKDivider = RCC_HCLK_DIV1;
    if (HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_3) != HAL_OK) {
        Error_Handler();
    }

    clk.ClockType = RCC_CLOCKTYPE_HCLK;
    clk.AHBCLKDivider = RCC_SYSCLK_DIV1;
    if (HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_5) != HAL_OK) {
        Error_Handler();
    }
}

/* Fast-blink LED2 forever so a setup failure is visible without a debugger. */
void Error_Handler(void)
{
    __disable_irq();
    for (;;) {
        HAL_GPIO_TogglePin(LED2_GPIO_PORT, LED2_PIN);
        for (volatile uint32_t i = 0; i < 600000u; i++) {
        }
    }
}

#ifdef USE_FULL_ASSERT
void assert_failed(uint8_t *file, uint32_t line)
{
    printf("assert failed: %s:%lu\r\n", file, (unsigned long)line);
    Error_Handler();
}
#endif

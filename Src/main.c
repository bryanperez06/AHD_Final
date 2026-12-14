/**
 * @file    main.c
 * @brief   LaundryLink - start-up, and the once-per-second work: activity ->
 *          state machine -> CSV line, plus button claims.
 *
 * main() sets everything up and hands over to wifi_app_run() (wifi_app.c),
 * which serves the status page and calls app_poll() whenever it is waiting.
 * Sampling, the button and LED2 run in the TIM6 interrupt (vibration.c,
 * ui.c), so a long Wi-Fi wait only delays the CSV lines; it loses nothing.
 *
 * Streams one CSV line per second over the ST-LINK virtual COM port
 * (115200 8N1):
 *
 *     seconds,activity_mg,mark,state
 *
 *   activity_mg  std dev of the acceleration magnitude over that second
 *   mark         1 if the blue user button was pressed since the last line.
 *                Press it while recording to tag cycle events (start, soak,
 *                spin, end) so they line up with the plot.
 *   state        FREE, BUSY or DONE from laundry.c
 *
 * Lines starting with '#' are comments (state changes, claims, Wi-Fi
 * messages); tools/log_serial.ps1 shows them but does not save them.
 *
 * Blue user button: always sets the CSV mark; while BUSY it also claims the
 * load (laundry_claim()), so the owner gets the "done" notification.
 * LED2 patterns: see ui.h.
 */
#include <stdio.h>
#include "main.h"
#include "app.h"
#include "vibration.h"
#include "ui.h"
#include "laundry.h"
#include "wifi_app.h"

UART_HandleTypeDef huart_debug;

static void SystemClock_Config(void);
static void DebugUart_Init(void);

const char *app_state_name(machine_state_t s)
{
    switch (s) {
    case MACHINE_BUSY: return "BUSY";
    case MACHINE_DONE: return "DONE";
    default:           return "FREE";
    }
}

static uint32_t seconds;        /* seconds processed since reset */
static uint8_t mark;            /* button pressed since the last CSV line */
static machine_state_t prev_state;

void app_poll(void)
{
    float activity;
    while (vibration_poll(&activity)) {
        seconds++;
        uint8_t was_claimed = laundry_is_claimed();
        laundry_update(activity);
        machine_state_t now = laundry_get_state();

        /* Report changes by comparing states, not with
         * laundry_cycle_just_finished() / laundry_notify_due(): those flags
         * are read once, and the notification code (wifi_app.c) needs them. */
        if (now != prev_state) {
            printf("# %s -> %s at %lu s", app_state_name(prev_state),
                   app_state_name(now), (unsigned long)seconds);
            if (prev_state == MACHINE_BUSY) {
                printf(" (cycle length %lu s, %s)",
                       (unsigned long)laundry_get_last_cycle_sec(),
                       was_claimed ? "claimed: notification due" : "not claimed: no notification");
            }
            printf("\r\n");
            prev_state = now;
        }

        printf("%lu,%.2f,%u,%s\r\n", (unsigned long)seconds, (double)activity,
               mark, app_state_name(now));
        mark = 0;
    }

    uint32_t dropped = vibration_take_dropped();
    if (dropped) {
        printf("# WARNING: %lu s of data dropped (main loop blocked over %u s)\r\n",
               (unsigned long)dropped, (unsigned)VIBRATION_QUEUE_SEC);
    }

    if (ui_take_presses()) {
        mark = 1;  /* goes on the next CSV line */
        if (laundry_is_claimed()) {
            /* already claimed: ui.c blinked to confirm again */
        } else if (laundry_claim()) {
            printf("# load claimed at %lu s\r\n", (unsigned long)seconds);
        } else {
            printf("# button: claim ignored (machine is %s)\r\n",
                   app_state_name(laundry_get_state()));
        }
    }
}

int main(void)
{
    HAL_Init();
    SystemClock_Config();

    BSP_LED_Init(LED2);
    BSP_PB_Init(BUTTON_USER, BUTTON_MODE_GPIO);
    DebugUart_Init();

    printf("\r\n# LaundryLink (B-L4S5I-IOT01A, %lu MHz)\r\n",
           (unsigned long)(HAL_RCC_GetSysClockFreq() / 1000000u));

    laundry_init();
    prev_state = laundry_get_state();
    if (vibration_init() != 0) {  /* starts TIM6: sampling, button, LED2 */
        printf("# ERROR: LSM6DSL accelerometer not responding\r\n");
        Error_Handler();
    }
    printf("# thresholds: on %.1f mg, off %.1f mg; busy when %u of %u s active, done after %u s still"
           " (movement counts if %u of %u s)\r\n",
           (double)LAUNDRY_ON_THRESHOLD, (double)LAUNDRY_OFF_THRESHOLD,
           (unsigned)LAUNDRY_BUSY_MIN_ACTIVE, (unsigned)LAUNDRY_BUSY_CONFIRM_SEC,
           (unsigned)LAUNDRY_FREE_CONFIRM_SEC,
           (unsigned)LAUNDRY_MOVE_MIN_LOUD, (unsigned)LAUNDRY_MOVE_WINDOW_SEC);
    printf("seconds,activity_mg,mark,state\r\n");

    wifi_app_run();  /* never returns; calls app_poll() while it waits */
    for (;;) {
        app_poll();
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

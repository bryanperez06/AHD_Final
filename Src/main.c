/**
 * @file    main.c
 * @brief   LaundryLink - vibration sensing and FREE/BUSY/DONE detection
 *          (Person A, days 1-5).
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
 * Lines starting with '#' are comments (state changes are reported this way);
 * tools/log_serial.ps1 shows them but does not save them.
 *
 * LED2: off = FREE, solid = BUSY, blinking = DONE.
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

/* Called once per second. */
static void show_state_on_led(machine_state_t s)
{
    if (s == MACHINE_BUSY) {
        BSP_LED_On(LED2);
    } else if (s == MACHINE_DONE) {
        BSP_LED_Toggle(LED2);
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
    uint8_t was_pressed = 0;
    uint8_t mark = 0;
    machine_state_t prev = laundry_get_state();

    for (;;) {
        float activity;
        if (vibration_poll(&activity)) {
            seconds++;
            laundry_update(activity);
            machine_state_t now = laundry_get_state();

            /* Report changes by comparing states, not with
             * laundry_cycle_just_finished(): that flag is read once, and the
             * notification code (Person B) needs it. */
            if (now != prev) {
                printf("# %s -> %s at %lu s", state_name(prev), state_name(now),
                       (unsigned long)seconds);
                if (prev == MACHINE_BUSY) {
                    printf(" (cycle length %lu s)",
                           (unsigned long)laundry_get_last_cycle_sec());
                }
                printf("\r\n");
                prev = now;
            }

            printf("%lu,%.2f,%u,%s\r\n", (unsigned long)seconds, (double)activity,
                   mark, state_name(now));
            mark = 0;
            show_state_on_led(now);
        }

        /* User button reads low while pressed; latch a mark for this second. */
        uint8_t pressed = (BSP_PB_GetState(BUTTON_USER) == GPIO_PIN_RESET);
        if (pressed && !was_pressed) {
            mark = 1;
        }
        was_pressed = pressed;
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

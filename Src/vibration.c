/**
 * @file    vibration.c
 * @brief   50 Hz accelerometer sampling in the TIM6 interrupt and the
 *          per-second activity queue. See vibration.h.
 */
#include <math.h>
#include "vibration.h"
#include "ui.h"
#include "stm32l4s5i_iot01_accelero.h"

/* Defined in stm32l4s5i_iot01.c (shared I2C2 sensor bus). */
extern uint8_t SENSOR_IO_Read(uint8_t Addr, uint8_t Reg);
extern void SENSOR_IO_Write(uint8_t Addr, uint8_t Reg, uint8_t Value);

TIM_HandleTypeDef htim6;

/* Interrupt-only state: one second of magnitudes. */
static float magnitude[VIBRATION_SAMPLE_HZ];
static uint32_t n_samples;

/* Single-producer (TIM6 interrupt) / single-consumer (main loop) queue.
 * Each index is written by one side only, and 32-bit accesses are atomic on
 * the Cortex-M4, so no locking is needed. */
static float queue[VIBRATION_QUEUE_SEC];
static volatile uint32_t q_head;     /* next slot to write (interrupt) */
static volatile uint32_t q_tail;     /* next slot to read (main loop) */
static volatile uint32_t q_dropped;  /* written by the interrupt only */
static uint32_t dropped_reported;    /* main loop's copy */

int vibration_init(void)
{
    if (BSP_ACCELERO_Init() != ACCELERO_OK) {
        return -1;
    }

    /* The BSP sets 52 Hz / +-2 g. Use 104 Hz so a 50 Hz read always gets a
     * fresh sample, and +-4 g so a hard spin cycle cannot clip. */
    uint8_t ctrl1 = SENSOR_IO_Read(LSM6DSL_ACC_GYRO_I2C_ADDRESS_LOW,
                                   LSM6DSL_ACC_GYRO_CTRL1_XL);
    ctrl1 &= (uint8_t)~(LSM6DSL_ODR_BITPOSITION | 0x0Cu); /* ODR and FS_XL bits */
    ctrl1 |= LSM6DSL_ODR_104Hz | LSM6DSL_ACC_FULLSCALE_4G;
    SENSOR_IO_Write(LSM6DSL_ACC_GYRO_I2C_ADDRESS_LOW,
                    LSM6DSL_ACC_GYRO_CTRL1_XL, ctrl1);

    n_samples = 0;
    q_head = q_tail = 0;
    q_dropped = dropped_reported = 0;

    /* TIM6: 120 MHz / 12000 = 10 kHz counter, / 200 = 50 Hz update. */
    htim6.Instance = TIM6;
    htim6.Init.Prescaler = (HAL_RCC_GetPCLK1Freq() / 10000u) - 1u;
    htim6.Init.CounterMode = TIM_COUNTERMODE_UP;
    htim6.Init.Period = (10000u / VIBRATION_SAMPLE_HZ) - 1u;
    htim6.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
    if (HAL_TIM_Base_Init(&htim6) != HAL_OK) {
        return -1;
    }
    if (HAL_TIM_Base_Start_IT(&htim6) != HAL_OK) {
        return -1;
    }
    return 0;
}

int vibration_poll(float *activity_mg)
{
    uint32_t tail = q_tail;
    if (tail == q_head) {
        return 0;
    }
    *activity_mg = queue[tail];
    q_tail = (tail + 1u) % VIBRATION_QUEUE_SEC;
    return 1;
}

uint32_t vibration_take_dropped(void)
{
    uint32_t total = q_dropped;
    uint32_t n = total - dropped_reported;
    dropped_reported = total;
    return n;
}

/* Runs in the TIM6 interrupt, 50 times a second. */
static void sample_isr(void)
{
    /* I2C2 is used only by the accelerometer after vibration_init(), so this
     * read cannot collide with the main loop. Takes well under 1 ms. */
    int16_t xyz[3];
    BSP_ACCELERO_AccGetXYZ(xyz);
    float x = xyz[0], y = xyz[1], z = xyz[2];
    magnitude[n_samples++] = sqrtf(x * x + y * y + z * z);

    if (n_samples < VIBRATION_SAMPLE_HZ) {
        return;
    }
    n_samples = 0;

    /* Two-pass standard deviation: magnitudes sit near 1000 mg (gravity), so
     * subtract the mean first to keep float precision. */
    float mean = 0.0f;
    for (uint32_t i = 0; i < VIBRATION_SAMPLE_HZ; i++) {
        mean += magnitude[i];
    }
    mean /= (float)VIBRATION_SAMPLE_HZ;

    float var = 0.0f;
    for (uint32_t i = 0; i < VIBRATION_SAMPLE_HZ; i++) {
        float d = magnitude[i] - mean;
        var += d * d;
    }
    var /= (float)VIBRATION_SAMPLE_HZ;

    uint32_t head = q_head;
    uint32_t next = (head + 1u) % VIBRATION_QUEUE_SEC;
    if (next == q_tail) {
        q_dropped = q_dropped + 1u;  /* full: main loop blocked too long */
        return;
    }
    queue[head] = sqrtf(var);
    q_head = next;
}

/* ---- HAL callbacks for TIM6 ---------------------------------------------- */

void HAL_TIM_Base_MspInit(TIM_HandleTypeDef *htim)
{
    if (htim->Instance == TIM6) {
        __HAL_RCC_TIM6_CLK_ENABLE();
        /* Below SysTick (priority 0, stm32l4xx_hal_conf.h) so HAL_GetTick()
         * keeps counting during the I2C read and its timeout works. */
        HAL_NVIC_SetPriority(TIM6_DAC_IRQn, 5, 0);
        HAL_NVIC_EnableIRQ(TIM6_DAC_IRQn);
    }
}

void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
    if (htim->Instance == TIM6) {
        sample_isr();
        ui_tick_isr();  /* button debounce and LED2, same 50 Hz tick */
    }
}

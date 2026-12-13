/**
 * @file    vibration.c
 * @brief   50 Hz accelerometer sampling and per-second activity (std dev of
 *          the acceleration magnitude). See vibration.h.
 */
#include <math.h>
#include "vibration.h"
#include "stm32l4s5i_iot01_accelero.h"

/* Defined in stm32l4s5i_iot01.c (shared I2C2 sensor bus). */
extern uint8_t SENSOR_IO_Read(uint8_t Addr, uint8_t Reg);
extern void SENSOR_IO_Write(uint8_t Addr, uint8_t Reg, uint8_t Value);

TIM_HandleTypeDef htim6;

static volatile uint8_t sample_due;          /* set by TIM6 at 50 Hz */
static float magnitude[VIBRATION_SAMPLE_HZ]; /* one second of samples, mg */
static uint32_t n_samples;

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

    /* TIM6: 120 MHz / 12000 = 10 kHz counter, / 200 = 50 Hz update. */
    htim6.Instance = TIM6;
    htim6.Init.Prescaler = (HAL_RCC_GetPCLK1Freq() / 10000u) - 1u;
    htim6.Init.CounterMode = TIM_COUNTERMODE_UP;
    htim6.Init.Period = (10000u / VIBRATION_SAMPLE_HZ) - 1u;
    htim6.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
    if (HAL_TIM_Base_Init(&htim6) != HAL_OK) {
        return -1;
    }
    n_samples = 0;
    sample_due = 0;
    if (HAL_TIM_Base_Start_IT(&htim6) != HAL_OK) {
        return -1;
    }
    return 0;
}

int vibration_poll(float *activity_mg)
{
    if (!sample_due) {
        return 0;
    }
    sample_due = 0;

    /* I2C read happens here in the main loop, not in the interrupt. */
    int16_t xyz[3];
    BSP_ACCELERO_AccGetXYZ(xyz);
    float x = xyz[0], y = xyz[1], z = xyz[2];
    magnitude[n_samples++] = sqrtf(x * x + y * y + z * z);

    if (n_samples < VIBRATION_SAMPLE_HZ) {
        return 0;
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

    *activity_mg = sqrtf(var);
    return 1;
}

/* ---- HAL callbacks for TIM6 ---------------------------------------------- */

void HAL_TIM_Base_MspInit(TIM_HandleTypeDef *htim)
{
    if (htim->Instance == TIM6) {
        __HAL_RCC_TIM6_CLK_ENABLE();
        HAL_NVIC_SetPriority(TIM6_DAC_IRQn, 5, 0);
        HAL_NVIC_EnableIRQ(TIM6_DAC_IRQn);
    }
}

void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
    if (htim->Instance == TIM6) {
        sample_due = 1;
    }
}

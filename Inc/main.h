/**
 * @file    main.h
 * @brief   LaundryLink main header: HAL and B-L4S5I-IOT01A board support.
 */
#ifndef MAIN_H
#define MAIN_H

#include "stm32l4xx_hal.h"
#include "stm32l4s5i_iot01.h"

/* Debug UART on the ST-LINK virtual COM port (USART1, PB6/PB7, 115200 8N1).
 * printf() goes here. */
extern UART_HandleTypeDef huart_debug;

void Error_Handler(void);

#endif /* MAIN_H */

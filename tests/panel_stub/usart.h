#pragma once
#include <stdint.h>
typedef struct { int gState, RxState; } UART_HandleTypeDef;
extern UART_HandleTypeDef huart2;
enum { HAL_UART_STATE_READY = 0, HAL_OK = 0 };
#define HAL_NVIC_SetPriority(...) ((void)0)
#define HAL_NVIC_EnableIRQ(...) ((void)0)
#define __HAL_UART_CLEAR_OREFLAG(...) ((void)0)
uint32_t HAL_GetTick(void);
int HAL_UART_Transmit_IT(UART_HandleTypeDef *u, uint8_t *p, unsigned n);
int HAL_UART_Receive_IT(UART_HandleTypeDef *u, uint8_t *byte, unsigned n);

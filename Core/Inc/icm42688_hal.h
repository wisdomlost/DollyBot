#ifndef ICM42688_HAL_H
#define ICM42688_HAL_H

#include <stdbool.h>
#include <stdint.h>

#include "stm32f4xx_hal.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 1 kHz ODR, gyroscope +/-2000 dps, accelerometer +/-8 g. */
#define ICM42688_GYRO_CONFIG0_VALUE  0x06U
#define ICM42688_ACCEL_CONFIG0_VALUE 0x26U

/**
 * Initialize an ICM-42688-P through an STM32 HAL SPI handle.
 *
 * Prerequisites:
 *   - SPI is a master, full-duplex, 8-bit, MSB-first bus in mode 0 or 3,
 *     with software NSS. SCLK must not exceed 24 MHz.
 *   - cs_port/cs_pin is a push-pull GPIO output. Its port clock and GPIO
 *     mode must already be configured (for example by CubeMX).
 *   - HAL_Init() and the SysTick time base are running.
 *
 * The function performs a software reset, clears INT_CONFIG1.INT_ASYNC_RESET,
 * sets the gyro/accel configuration, enables low-noise mode, verifies the
 * relevant registers by reading them back, and waits for a fresh data-ready
 * flag. Data-ready is routed to INT1; configure the MCU EXTI/NVIC separately
 * and enable it only after this function returns. Polling INT_STATUS remains
 * valid and does not depend on the MCU interrupt being enabled.
 *
 * @return true when the device was found and fully configured, otherwise false.
 */
bool icm42688_init(SPI_HandleTypeDef *hspi, GPIO_TypeDef *cs_port, uint16_t cs_pin);

#ifdef __cplusplus
}
#endif

#endif /* ICM42688_HAL_H */

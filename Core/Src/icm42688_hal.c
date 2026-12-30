#include "icm42688_hal.h"

#include <stddef.h>

enum {
    REG_DEVICE_CONFIG = 0x11U,
    REG_INT_CONFIG = 0x14U,
    REG_INT_STATUS = 0x2DU,
    REG_PWR_MGMT0 = 0x4EU,
    REG_GYRO_CONFIG0 = 0x4FU,
    REG_ACCEL_CONFIG0 = 0x50U,
    REG_INT_CONFIG1 = 0x64U,
    REG_INT_SOURCE0 = 0x65U,
    REG_WHO_AM_I = 0x75U,
    REG_BANK_SEL = 0x76U
};

enum {
    WHO_AM_I_VALUE = 0x47U,
    SOFT_RESET = 0x01U,
    RESET_DONE_INT = 0x10U,
    DATA_RDY_INT = 0x08U,
    INT_ASYNC_RESET = 0x10U,
    UI_DRDY_INT1_EN = 0x08U,
    PWR_MGMT0_LN_6AXIS = 0x0FU
};

enum {
    SPI_TIMEOUT_MS = 20U,
    FIRST_DATA_WAIT_MS = 10U
};

/*
 * The sensor supports SPI mode 0 and 3, 8-bit MSB-first transfers, and SCLK
 * up to 24 MHz (DS-000347 Rev. 1.6, sections 9.6 and 14.1).
 */
static bool spi_configuration_ok(const SPI_HandleTypeDef *hspi)
{
    uint32_t pclk_hz;
    uint32_t divider;
    bool mode_0;
    bool mode_3;

    if (hspi == NULL || hspi->Instance == NULL || hspi->State != HAL_SPI_STATE_READY) {
        return false;
    }
    if (hspi->Init.Mode != SPI_MODE_MASTER ||
        hspi->Init.Direction != SPI_DIRECTION_2LINES ||
        hspi->Init.DataSize != SPI_DATASIZE_8BIT ||
        hspi->Init.FirstBit != SPI_FIRSTBIT_MSB ||
        hspi->Init.NSS != SPI_NSS_SOFT) {
        return false;
    }

    mode_0 = hspi->Init.CLKPolarity == SPI_POLARITY_LOW &&
             hspi->Init.CLKPhase == SPI_PHASE_1EDGE;
    mode_3 = hspi->Init.CLKPolarity == SPI_POLARITY_HIGH &&
             hspi->Init.CLKPhase == SPI_PHASE_2EDGE;
    if (!mode_0 && !mode_3) {
        return false;
    }

    if (hspi->Instance == SPI1) {
        pclk_hz = HAL_RCC_GetPCLK2Freq();
    } else if (hspi->Instance == SPI2 || hspi->Instance == SPI3) {
        pclk_hz = HAL_RCC_GetPCLK1Freq();
    } else {
        return false;
    }

    switch (hspi->Init.BaudRatePrescaler) {
    case SPI_BAUDRATEPRESCALER_2:
        divider = 2U;
        break;
    case SPI_BAUDRATEPRESCALER_4:
        divider = 4U;
        break;
    case SPI_BAUDRATEPRESCALER_8:
        divider = 8U;
        break;
    case SPI_BAUDRATEPRESCALER_16:
        divider = 16U;
        break;
    case SPI_BAUDRATEPRESCALER_32:
        divider = 32U;
        break;
    case SPI_BAUDRATEPRESCALER_64:
        divider = 64U;
        break;
    case SPI_BAUDRATEPRESCALER_128:
        divider = 128U;
        break;
    case SPI_BAUDRATEPRESCALER_256:
        divider = 256U;
        break;
    default:
        return false;
    }

    return (pclk_hz / divider) <= 24000000U;
}

/* Full-duplex transfers keep the SPI RX FIFO drained in both directions. */
static bool write_reg(SPI_HandleTypeDef *hspi, GPIO_TypeDef *cs_port,
                      uint16_t cs_pin, uint8_t reg, uint8_t value)
{
    uint8_t tx[2] = {(uint8_t)(reg & 0x7FU), value};
    uint8_t rx[2] = {0U, 0U};
    HAL_StatusTypeDef status;

    HAL_GPIO_WritePin(cs_port, cs_pin, GPIO_PIN_RESET);
    status = HAL_SPI_TransmitReceive(hspi, tx, rx, 2U, SPI_TIMEOUT_MS);
    HAL_GPIO_WritePin(cs_port, cs_pin, GPIO_PIN_SET);
    return status == HAL_OK;
}

static bool read_regs(SPI_HandleTypeDef *hspi, GPIO_TypeDef *cs_port,
                      uint16_t cs_pin, uint8_t reg, uint8_t *data, uint16_t length)
{
    uint8_t address = (uint8_t)(reg | 0x80U);
    uint8_t received;
    HAL_StatusTypeDef status;
    uint16_t i;

    if (data == NULL || length == 0U) {
        return false;
    }

    HAL_GPIO_WritePin(cs_port, cs_pin, GPIO_PIN_RESET);
    status = HAL_SPI_TransmitReceive(hspi, &address, &received, 1U, SPI_TIMEOUT_MS);

    for (i = 0U; status == HAL_OK && i < length; ++i) {
        uint8_t dummy = 0U;
        status = HAL_SPI_TransmitReceive(hspi, &dummy, &data[i], 1U, SPI_TIMEOUT_MS);
    }

    HAL_GPIO_WritePin(cs_port, cs_pin, GPIO_PIN_SET);
    return status == HAL_OK;
}

bool icm42688_init(SPI_HandleTypeDef *hspi, GPIO_TypeDef *cs_port, uint16_t cs_pin)
{
    uint8_t value;
    uint32_t wait_start;
    bool data_ready = false;

    if (cs_port == NULL || cs_pin == 0U || !spi_configuration_ok(hspi)) {
        return false;
    }

    /* Manual chip select. Keep the bus idle high before the first transfer. */
    HAL_GPIO_WritePin(cs_port, cs_pin, GPIO_PIN_SET);

    /*
     * Register access is valid 1 ms after power-up. Then reset and wait at
     * least 1 ms before touching another register (DS-000347 14.1). Use a
     * 2 ms delay to cover the 1 ms minimum with SysTick rounding margin.
     */
    HAL_Delay(1U);
    if (!write_reg(hspi, cs_port, cs_pin, REG_BANK_SEL, 0x00U) ||
        !write_reg(hspi, cs_port, cs_pin, REG_DEVICE_CONFIG, SOFT_RESET)) {
        return false;
    }
    HAL_Delay(2U);

    if (!read_regs(hspi, cs_port, cs_pin, REG_WHO_AM_I, &value, 1U) ||
        value != WHO_AM_I_VALUE) {
        return false;
    }
    if (!read_regs(hspi, cs_port, cs_pin, REG_INT_STATUS, &value, 1U) ||
        (value & RESET_DONE_INT) == 0U) {
        return false;
    }

    /*
     * The sensors are still off here, so all non-ODR/FSR settings may be
     * changed safely. INT_CONFIG1 resets to 0x10; bit 4 must be cleared for
     * correct INT1/INT2 operation.
     */
    if (!write_reg(hspi, cs_port, cs_pin, REG_INT_CONFIG, 0x00U) ||
        !read_regs(hspi, cs_port, cs_pin, REG_INT_CONFIG1, &value, 1U)) {
        return false;
    }
    value = (uint8_t)(value & (uint8_t)~INT_ASYNC_RESET);
    if (!write_reg(hspi, cs_port, cs_pin, REG_INT_CONFIG1, value)) {
        return false;
    }

    if (!write_reg(hspi, cs_port, cs_pin, REG_INT_SOURCE0, UI_DRDY_INT1_EN) ||
        !write_reg(hspi, cs_port, cs_pin, REG_GYRO_CONFIG0, ICM42688_GYRO_CONFIG0_VALUE) ||
        !write_reg(hspi, cs_port, cs_pin, REG_ACCEL_CONFIG0, ICM42688_ACCEL_CONFIG0_VALUE)) {
        return false;
    }

    /*
     * Start both sensors last. The gyroscope must remain enabled for at least
     * 45 ms, and the host must not write any register for 200 us after the
     * mode transition. A 50 ms wait satisfies both requirements.
     */
    if (!write_reg(hspi, cs_port, cs_pin, REG_PWR_MGMT0, PWR_MGMT0_LN_6AXIS)) {
        goto fail;
    }
    HAL_Delay(50U);

    if (!read_regs(hspi, cs_port, cs_pin, REG_PWR_MGMT0, &value, 1U) ||
        value != PWR_MGMT0_LN_6AXIS ||
        !read_regs(hspi, cs_port, cs_pin, REG_GYRO_CONFIG0, &value, 1U) ||
        value != ICM42688_GYRO_CONFIG0_VALUE ||
        !read_regs(hspi, cs_port, cs_pin, REG_ACCEL_CONFIG0, &value, 1U) ||
        value != ICM42688_ACCEL_CONFIG0_VALUE ||
        !read_regs(hspi, cs_port, cs_pin, REG_INT_CONFIG1, &value, 1U) ||
        (value & INT_ASYNC_RESET) != 0U ||
        !read_regs(hspi, cs_port, cs_pin, REG_INT_SOURCE0, &value, 1U) ||
        value != UI_DRDY_INT1_EN) {
        goto fail;
    }

    /* Require at least one new sample after the startup delay. */
    wait_start = HAL_GetTick();
    do {
        if (!read_regs(hspi, cs_port, cs_pin, REG_INT_STATUS, &value, 1U)) {
            goto fail;
        }
        if ((value & DATA_RDY_INT) != 0U) {
            data_ready = true;
            break;
        }
        HAL_Delay(1U);
    } while ((uint32_t)(HAL_GetTick() - wait_start) < FIRST_DATA_WAIT_MS);

    if (!data_ready) {
        goto fail;
    }
    return true;

fail:
    /* Best effort: leave both sensing axes off when initialization fails. */
    (void)write_reg(hspi, cs_port, cs_pin, REG_PWR_MGMT0, 0x00U);
    return false;
}

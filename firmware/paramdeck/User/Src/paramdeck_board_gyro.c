#include "paramdeck_gyro.h"

#include "i2c.h"
#include "paramdeck_port.h"
#include <stddef.h>

#define LSM6DSO_ADDR 0x6AU
#define LSM6DSO_WHO_AM_I_REG 0x0FU
#define LSM6DSO_WHO_AM_I_VALUE 0x6CU
#define LSM6DSO_CTRL1_XL 0x10U
#define LSM6DSO_CTRL2_G 0x11U
#define LSM6DSO_CTRL3_C 0x12U
#define LSM6DSO_OUTX_L_G 0x22U
#define LSM6DSO_OUTX_L_A 0x28U

#define LSM6DSO_CTRL3_BDU 0x40U
#define LSM6DSO_CTRL3_IF_INC 0x04U
#define LSM6DSO_CTRL3_SW_RESET 0x01U
#define LSM6DSO_ODR_6_66KHZ 0xA0U
#define LSM6DSO_ACCEL_FS_16G 0x04U
#define LSM6DSO_GYRO_FS_2000DPS 0x0CU

#define PD_GYRO_UPDATE_PERIOD_MS 1U
#define PD_GYRO_I2C_TIMEOUT_MS 20U

static PdGyroSnapshot g_snapshot;

static bool write_register(uint8_t address, uint8_t reg, uint8_t value)
{
    HAL_StatusTypeDef status = HAL_I2C_Mem_Write(&hi2c1, (uint16_t)(address << 1U), reg,
        I2C_MEMADD_SIZE_8BIT, &value, 1U, PD_GYRO_I2C_TIMEOUT_MS);

    return status == HAL_OK;
}

static bool read_register(uint8_t address, uint8_t reg, uint8_t *value)
{
    if (value == NULL) {
        return false;
    }

    HAL_StatusTypeDef status = HAL_I2C_Mem_Read(&hi2c1, (uint16_t)(address << 1U), reg,
        I2C_MEMADD_SIZE_8BIT, value, 1U, PD_GYRO_I2C_TIMEOUT_MS);

    return status == HAL_OK;
}

static bool read_registers(uint8_t address, uint8_t reg, uint8_t *data, uint8_t length)
{
    if (data == NULL || length == 0U) {
        return false;
    }

    HAL_StatusTypeDef status = HAL_I2C_Mem_Read(&hi2c1, (uint16_t)(address << 1U), reg,
        I2C_MEMADD_SIZE_8BIT, data, length, PD_GYRO_I2C_TIMEOUT_MS);

    return status == HAL_OK;
}

static bool probe_sensor(uint8_t *who_am_i)
{
    return read_register(LSM6DSO_ADDR, LSM6DSO_WHO_AM_I_REG, who_am_i) &&
        *who_am_i == LSM6DSO_WHO_AM_I_VALUE;
}

static int16_t read_i16_le(const uint8_t *data)
{
    return (int16_t)((uint16_t)data[0] | ((uint16_t)data[1] << 8U));
}

bool PdGyro_Init(void)
{
    uint8_t who_am_i = 0U;

    g_snapshot.status = PD_GYRO_STATUS_NOT_FOUND;
    g_snapshot.address = 0U;
    g_snapshot.who_am_i = 0U;

    if (!probe_sensor(&who_am_i)) {
        return false;
    }

    g_snapshot.address = LSM6DSO_ADDR;
    g_snapshot.who_am_i = who_am_i;

    if (!write_register(LSM6DSO_ADDR, LSM6DSO_CTRL3_C, LSM6DSO_CTRL3_SW_RESET)) {
        g_snapshot.status = PD_GYRO_STATUS_IO_ERROR;
        return false;
    }
    PdPort_Delay(10U);

    if (!write_register(LSM6DSO_ADDR, LSM6DSO_CTRL3_C, LSM6DSO_CTRL3_BDU | LSM6DSO_CTRL3_IF_INC) ||
        !write_register(LSM6DSO_ADDR, LSM6DSO_CTRL1_XL, LSM6DSO_ODR_6_66KHZ | LSM6DSO_ACCEL_FS_16G) ||
        !write_register(LSM6DSO_ADDR, LSM6DSO_CTRL2_G, LSM6DSO_ODR_6_66KHZ | LSM6DSO_GYRO_FS_2000DPS)) {
        g_snapshot.status = PD_GYRO_STATUS_IO_ERROR;
        return false;
    }

    g_snapshot.status = PD_GYRO_STATUS_OK;
    g_snapshot.sample_count = 0U;
    g_snapshot.last_update_ms = PdPort_GetMilliseconds();
    return true;
}

bool PdGyro_Update(uint32_t now_ms)
{
    uint8_t accel_data[6];
    uint8_t gyro_data[6];

    if (g_snapshot.status == PD_GYRO_STATUS_UNINITIALIZED) {
        return PdGyro_Init();
    }

    if (g_snapshot.status != PD_GYRO_STATUS_OK) {
        return false;
    }

    if ((now_ms - g_snapshot.last_update_ms) < PD_GYRO_UPDATE_PERIOD_MS) {
        return false;
    }

    if (!read_registers(g_snapshot.address, LSM6DSO_OUTX_L_G, gyro_data, (uint8_t)sizeof(gyro_data)) ||
        !read_registers(g_snapshot.address, LSM6DSO_OUTX_L_A, accel_data, (uint8_t)sizeof(accel_data))) {
        g_snapshot.status = PD_GYRO_STATUS_IO_ERROR;
        g_snapshot.last_update_ms = now_ms;
        return true;
    }

    g_snapshot.gyro_raw_x = read_i16_le(&gyro_data[0]);
    g_snapshot.gyro_raw_y = read_i16_le(&gyro_data[2]);
    g_snapshot.gyro_raw_z = read_i16_le(&gyro_data[4]);
    g_snapshot.accel_raw_x = read_i16_le(&accel_data[0]);
    g_snapshot.accel_raw_y = read_i16_le(&accel_data[2]);
    g_snapshot.accel_raw_z = read_i16_le(&accel_data[4]);
    ++g_snapshot.sample_count;
    g_snapshot.last_update_ms = now_ms;
    return true;
}

void PdGyro_GetSnapshot(PdGyroSnapshot *snapshot)
{
    if (snapshot != NULL) {
        *snapshot = g_snapshot;
    }
}

const char *PdGyro_StatusText(PdGyroStatus status)
{
    switch (status) {
    case PD_GYRO_STATUS_OK:
        return "OK";
    case PD_GYRO_STATUS_NOT_FOUND:
        return "NOT FOUND";
    case PD_GYRO_STATUS_IO_ERROR:
        return "I/O ERR";
    case PD_GYRO_STATUS_UNINITIALIZED:
    default:
        return "INIT";
    }
}

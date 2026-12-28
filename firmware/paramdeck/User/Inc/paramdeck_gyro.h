#ifndef PARAMDECK_GYRO_H
#define PARAMDECK_GYRO_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    PD_GYRO_STATUS_UNINITIALIZED = 0,
    PD_GYRO_STATUS_OK,
    PD_GYRO_STATUS_NOT_FOUND,
    PD_GYRO_STATUS_IO_ERROR
} PdGyroStatus;

typedef struct {
    PdGyroStatus status;
    uint8_t address;
    uint8_t who_am_i;
    int16_t gyro_raw_x;
    int16_t gyro_raw_y;
    int16_t gyro_raw_z;
    int16_t accel_raw_x;
    int16_t accel_raw_y;
    int16_t accel_raw_z;
    uint32_t sample_count;
    uint32_t last_update_ms;
} PdGyroSnapshot;

bool PdGyro_Init(void);
bool PdGyro_Update(uint32_t now_ms);
void PdGyro_GetSnapshot(PdGyroSnapshot *snapshot);
const char *PdGyro_StatusText(PdGyroStatus status);

#endif /* PARAMDECK_GYRO_H */

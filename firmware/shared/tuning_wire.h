#pragma once

#include <stdint.h>

/* Session zero. Selection and action are separate one-byte messages. A sample starts
 * with the mode byte followed by little-endian IEEE-754 binary32 values. */
enum {
    DOLLY_TUNING_SELECT = 0x70,
    DOLLY_TUNING_ACTION = 0x71,
    DOLLY_DECK_REQUEST = 0x72,
    DOLLY_DECK_SAMPLE = 0x94,
    DECK_SESSION = 0x50443131,
    DECK_MINUS = 32, DECK_PLUS = 33,
    DOLLY_TUNING_TYPE = 0x93,
    TUNE_OFF = 0,
    TUNE_SPEED,
    TUNE_RATE,
    TUNE_ANGLE,
    TUNE_ODOM,
    TUNE_X,
    TUNE_Y,
    TUNE_LAST = TUNE_Y
};

/* Only explicit GO/BACK packets can start or renew a finite test. */
enum {
    TEST_ZERO = 16, TEST_MAIN, TEST_STOP,
    TEST_LF, TEST_RF, TEST_LR, TEST_RR, TEST_ALL,
    TEST_TURN, TEST_YAW, TEST_X, TEST_Y, TEST_GO, TEST_BACK
};

static inline uint8_t test_group(uint8_t action) {
    if (action >= TEST_LF && action <= TEST_ALL) return TUNE_SPEED;
    switch (action) {
    case TEST_ZERO: return TUNE_ODOM;
    case TEST_TURN: return TUNE_RATE;
    case TEST_YAW: return TUNE_ANGLE;
    case TEST_X: return TUNE_X;
    case TEST_Y: return TUNE_Y;
    default: return TUNE_OFF;
    }
}

enum {
    TUNE_TIME = 0,
    TUNE_FLAGS = 1,
    TUNE_DATA = 2,
    TUNE_MAX_CHANNELS = TUNE_DATA + 12,
    TUNE_MAX_PAYLOAD = 1 + TUNE_MAX_CHANNELS * 4,
    TUNE_PERIOD_MS = 20,
    TUNE_REFRESH_MS = 250,
    TUNE_SELECTION_MS = 1000
};

static inline unsigned tuning_channel_count(uint8_t mode) {
    switch (mode) {
    case TUNE_SPEED: return TUNE_DATA + 12;
    case TUNE_RATE: return TUNE_DATA + 3;
    case TUNE_ANGLE: return TUNE_DATA + 4;
    case TUNE_ODOM: return TUNE_DATA + 12;
    case TUNE_X:
    case TUNE_Y: return TUNE_DATA + 10;
    default: return 0;
    }
}

static inline unsigned tuning_payload_size(uint8_t mode) {
    unsigned count = tuning_channel_count(mode);
    return count ? 1 + count * 4 : 0;
}

enum {
    TUNE_DRIVE_AUTHORIZED = 1u << 0,
    TUNE_IMU_VALID = 1u << 1,
    TUNE_CALIBRATED = 1u << 2,
    TUNE_GEOMETRY_VALID = 1u << 3,
    TUNE_REPLAY_YAW_ACTIVE = 1u << 4,
    TUNE_VOLTAGE_OK = 1u << 5,
    TUNE_POWER_FAULT = 1u << 6,
    TUNE_ACTIVE = 1u << 7,
    TUNE_READY = 1u << 8,
    TUNE_STILL = 1u << 9,
    TUNE_APP = 1u << 10,
    TUNE_TIMEOUT = 1u << 11,
    TUNE_DECK_OWNER = 1u << 12
};

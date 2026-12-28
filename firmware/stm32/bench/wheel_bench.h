#pragma once
#include "platform.h"

/* STM32F405 RCC_CSR[31:25]. PINRSTF may coexist with POR, BOR or software reset. */
#define RESET_CAUSES UINT32_C(0xfe000000)
#define PIN_RESET    UINT32_C(0x04000000)

enum {
    WHEEL_COUNT = 4,
    SLOT_MS = 500,
    SLOT_US = SLOT_MS * 1000,
    TIMER_HZ = 84000000,
    PWM_HZ = 20000,
    PWM_TICKS = TIMER_HZ / PWM_HZ,
    FRONT_PWM_PERCENT = 20,
    REAR_PWM_PERCENT = 25,
    /* PWM mode 2 is high from the compare value to the end of the period. */
    FRONT_PWM_CCR = PWM_TICKS * (100 - FRONT_PWM_PERCENT) / 100,
    REAR_PWM_CCR = PWM_TICKS * (100 - REAR_PWM_PERCENT) / 100,
    PERIODS_PER_UPDATE = 200,
    UPDATES = PWM_HZ * SLOT_MS / 1000 / PERIODS_PER_UPDATE,
    CUTOFF_HZ = 10000,
    CUTOFF_TICKS = CUTOFF_HZ * SLOT_MS / 1000
};

enum BenchPhase { BENCH_IDLE, RUNNING, DONE, BAD_POWER, TIMER_ERROR };
typedef struct {
    int32_t delta[WHEEL_COUNT];
    float peak_a;
    uint32_t elapsed_us, groups;
} BenchSlot;

typedef struct {
    uint32_t reset_flags;
    uint32_t phase;
    uint32_t slot;
    float battery_v, motor_a;
    BenchSlot result[WHEEL_COUNT]; /* Output rows and feedback columns: LF, RF, LR, RR. */
    uint32_t imu_passed; /* Boot result only, independent of motor power and motion. */
} Bench;

bool bench_imu_check(uint32_t csr);
unsigned bench_compare(unsigned slot, unsigned channel);
void bench_init(volatile Bench *b, uint32_t csr, const Sensors *s);
void bench_update(volatile Bench *b, uint32_t elapsed_us, const Sensors *s,
                  bool timer_done, uint32_t groups);

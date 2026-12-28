#include "wheel_bench.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

static const Sensors good = {.power_valid = true, .battery_v = 12.1f, .motor_a = .25f};
static Bench b;
static bool fresh, valid;
static unsigned ready_checks, samples;

bool board_imu_fresh(void) {
    ++ready_checks;
    return fresh;
}

Sensors board_sample(void) {
    ++samples;
    /* A stationary IMU can have zero gyro rate. Motor power is independent. */
    return (Sensors){.valid = valid, .accel_g = 1.f};
}

static void test_imu_check(void) {
    for (uint32_t mask = 0; mask < 128; ++mask) {
        uint32_t flags = mask << 25;
        bool button = flags == PIN_RESET;
        for (unsigned state = 0; state < 4; ++state) {
            fresh = (state & 1u) != 0;
            valid = (state & 2u) != 0;
            ready_checks = samples = 0;
            assert(bench_imu_check(flags | 3u) == (button && fresh && valid));
            assert(ready_checks == (unsigned)button);
            assert(samples == (unsigned)(button && fresh));
        }
    }
}

static void test_reset_flags(void) {
    /* Include mixed power + pin, debugger software reset + pin and watchdog causes. */
    for (uint32_t mask = 0; mask < 128; ++mask) {
        uint32_t flags = mask << 25;
        bench_init(&b, flags | 3u, &good);
        assert(b.reset_flags == flags);
        if (flags == (1u << 26))
            assert(b.phase == RUNNING);
        else {
            assert(b.phase == BENCH_IDLE);
            bench_update(&b, 1000, &good, false, 1);
            assert(b.phase == BENCH_IDLE);
        }
    }
}

static void test_sequence(void) {
    /* Rows are logical LF, RF, LR, RR. Columns are physical TIM8 CH1..4. */
    static const unsigned expected[4][4] = {
        {3360, 4200, 4200, 4200},
        {4200, 4200, 4200, 3360},
        {4200, 4200, 3150, 4200},
        {4200, 3150, 4200, 4200},
    };
    assert(PWM_HZ == 20000 && PWM_TICKS == 4200);
    assert(UPDATES == 50 && UPDATES * PERIODS_PER_UPDATE == 10000);
    assert(SLOT_US == 500000 && CUTOFF_TICKS == 5000);
    bench_init(&b, PIN_RESET, &good);
    Sensors s = good;
    for (unsigned slot = 0; slot < 4; ++slot) {
        assert(b.phase == RUNNING && b.slot == slot);
        for (unsigned ch = 0; ch < 4; ++ch) {
            assert(bench_compare(b.slot, ch) == expected[slot][ch]);
            s.counts[ch] = ch == slot ? 4 : -1;
        }
        for (uint32_t ms = 1; ms <= 500; ++ms) {
            assert(b.phase == RUNNING && b.slot == slot);
            s.motor_a = ms == 10 ? 5.f - slot : 1.f;
            bench_update(&b, ms * 1000, &s, ms == 500, (ms + 9) / 10);
        }
    }
    assert(bench_compare(0, 4) == 4200);
    assert(b.phase == DONE && b.slot == 4);
    bench_update(&b, 500000, &s, true, UPDATES);
    assert(b.phase == DONE && b.slot == 4);
    for (unsigned i = 0; i < 4; ++i) {
        assert(bench_compare(b.slot, i) == 4200);
        assert(b.result[i].peak_a == 5.f - i && b.result[i].elapsed_us == 500000);
        assert(b.result[i].groups == 50);
        for (unsigned ch = 0; ch < 4; ++ch)
            assert(b.result[i].delta[ch] == (ch == i ? 2000 : -500));
    }
    bench_init(&b, PIN_RESET, &good);
    assert(b.phase == RUNNING && b.slot == 0 && !b.result[3].delta[3]);
}

static void test_cutoff(void) {
    bench_init(&b, PIN_RESET, &good);
    bench_update(&b, SLOT_US, &good, false, UPDATES);
    assert(b.phase == RUNNING && b.slot == 0);
    bench_update(&b, SLOT_US + 1000, &good, true, UPDATES);
    assert(b.phase == RUNNING && b.slot == 1);
    bench_update(&b, SLOT_US, &good, true, UPDATES - 1);
    assert(b.phase == TIMER_ERROR && b.slot == 1);
    bench_update(&b, SLOT_US, &good, true, UPDATES);
    assert(b.phase == TIMER_ERROR && b.slot == 1);
    bench_init(&b, PIN_RESET, &good);
    bench_update(&b, SLOT_US - 1000, &good, true, UPDATES);
    assert(b.phase == TIMER_ERROR);
    bench_init(&b, PIN_RESET, &good);
    bench_update(&b, SLOT_US + 3000, &good, false, UPDATES);
    assert(b.phase == TIMER_ERROR);
    bench_init(&b, PIN_RESET, &good);
    bench_update(&b, SLOT_US + 3000, &good, true, UPDATES);
    assert(b.phase == TIMER_ERROR);
}

static void test_supply(void) {
    Sensors s = good;
    s.battery_v = 9.5f;
    bench_init(&b, PIN_RESET, &s);
    assert(b.phase == BAD_POWER);
    bench_update(&b, 100, &good, false, 1);
    assert(b.phase == BAD_POWER);
    s.battery_v = 12.7f;
    bench_init(&b, PIN_RESET, &good);
    bench_update(&b, 24000, &s, false, 1);
    assert(b.phase == BAD_POWER);
    s.battery_v = NAN;
    bench_init(&b, PIN_RESET, &s);
    assert(b.phase == BAD_POWER);
    s = good;
    s.power_valid = false;
    bench_init(&b, PIN_RESET, &s);
    assert(b.phase == BAD_POWER);
}

int main(void) {
    test_imu_check();
    test_reset_flags();
    test_sequence();
    test_cutoff();
    test_supply();
    puts("PASS: IMU ready and valid on pin reset, LF RF LR RR on CH1/4/3/2 x 500 ms, feedback and cutoff");
    return 0;
}

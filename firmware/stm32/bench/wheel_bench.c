#include "wheel_bench.h"
#include "motor_map.h"
#include "power_config.h"
#include <math.h>

_Static_assert(PWM_TICKS == 4200 && FRONT_PWM_CCR == 3360 && REAR_PWM_CCR == 3150,
               "20 kHz PWM, front 20%, rear 25%");
_Static_assert(PERIODS_PER_UPDATE <= 256 && UPDATES * PERIODS_PER_UPDATE == PWM_HZ / 2,
               "Half a second of TIM8 pulses per wheel");
_Static_assert(CUTOFF_TICKS == 5000 && TIMER_HZ % CUTOFF_HZ == 0, "TIM7 one-shot");

bool bench_imu_check(uint32_t csr) {
    return (csr & RESET_CAUSES) == PIN_RESET && board_imu_fresh() && board_sample().valid;
}

unsigned bench_compare(unsigned slot, unsigned channel) {
    if (channel >= WHEEL_COUNT || slot != motor_wheel_by_channel[channel])
        return PWM_TICKS; /* CCR > ARR keeps PWM2 low. */
    return slot < 2 ? FRONT_PWM_CCR : REAR_PWM_CCR;
}

static bool sample(volatile Bench *b, const Sensors *s) {
    b->battery_v = s->battery_v;
    b->motor_a = s->motor_a;
    return s->power_valid && isfinite(s->battery_v) &&
           s->battery_v >= BATTERY_MIN_V && s->battery_v <= BATTERY_FULL_V;
}

/* This is called exactly once per boot. No command, polling or retry can start a run. */
void bench_init(volatile Bench *b, uint32_t csr, const Sensors *s) {
    *b = (Bench){.reset_flags = csr & RESET_CAUSES, .phase = BENCH_IDLE};
    bool ok = sample(b, s);
    if (b->reset_flags == PIN_RESET)
        b->phase = ok ? RUNNING : BAD_POWER;
}

void bench_update(volatile Bench *b, uint32_t elapsed_us, const Sensors *s,
                  bool timer_done, uint32_t groups) {
    if (b->phase != RUNNING)
        return;
    volatile BenchSlot *r = &b->result[b->slot];
    for (unsigned i = 0; i < WHEEL_COUNT; ++i)
        r->delta[i] += s->counts[i];
    r->elapsed_us = elapsed_us;
    r->groups = groups;
    if (s->power_valid && isfinite(s->motor_a) && s->motor_a > r->peak_a)
        r->peak_a = s->motor_a;
    /* TIM7 cuts power at 500 ms. Allow two sample ticks to observe its interrupt.
       A missing cutoff, short pulse train or delayed loop cancels the remaining wheels. */
    if (!sample(b, s))
        b->phase = BAD_POWER;
    else if (elapsed_us > SLOT_US + 2000 ||
             (timer_done && (elapsed_us < SLOT_US || groups != UPDATES)))
        b->phase = TIMER_ERROR;
    else if (timer_done) {
        ++b->slot;
        if (b->slot == WHEEL_COUNT)
            b->phase = DONE;
    }
}

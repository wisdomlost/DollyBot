#pragma once

/* Logical wheels 0..3 = LF, RF, LR, RR. This harness swaps the two right outputs.
   Index by TIM8 channel minus one, for both PWM and the paired DIR pin. */
static const unsigned motor_wheel_by_channel[4] = {0, 3, 2, 1};

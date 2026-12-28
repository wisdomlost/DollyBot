#pragma once

/* One parameter set for tests, manual control and replay. U = odometry unit.
 * Initial guesses only. Edit the row of the physical wheel, not the PWM channel.
 *                        Kp        Ki        feedforward (duty per U/s) */
#define WHEEL_GAINS_LF {0.00040f, 0.00120f, 0.00050f}
#define WHEEL_GAINS_RF {0.00040f, 0.00120f, 0.00050f}
#define WHEEL_GAINS_LR {0.00040f, 0.00120f, 0.00050f}
#define WHEEL_GAINS_RR {0.00040f, 0.00120f, 0.00050f}
#define MAX_WHEEL_SPEED 500.0f
#define MAX_WHEEL_ACCEL 600.0f
#define PWM_LIMIT 0.30f
#define WHEEL_I_LIMIT 0.20f
#define WHEEL_FILTER_ALPHA 0.25f

/* Rate PI -> differential U/s, yaw P -> deg/s, world XY PD -> U/s. */
#define YAW_RATE_KP 1.8f
#define YAW_RATE_KI 5.0f
#define YAW_KP 2.5f
#define POSITION_X_KP 2.0f
#ifndef POSITION_X_KD
#define POSITION_X_KD 0.0f
#endif
#define POSITION_Y_KP 2.0f
#ifndef POSITION_Y_KD
#define POSITION_Y_KD 0.0f
#endif
#define GYRO_ZERO_MS 5000u

/* GO = positive, BACK = negative. Tests end even if GO packets continue. */
#define TEST_SPEED_U_S 100.0f
#define TEST_RATE_DPS 30.0f
#define TEST_ANGLE_DEG 20.0f
#define TEST_X_U 50.0f
#define TEST_Y_U 50.0f
#define TEST_WHEEL_MS 1500u
#define TEST_RATE_MS 1500u
#define TEST_POSE_MS 3500u
#define TEST_MOVE_LIMIT 100.0f
#define TEST_TURN_LIMIT 45.0f

#pragma once
/* 暂用相对单位 U/计数。换算毫米时填直推毫米数除以四轮计数增量之和。0 禁止行驶。 */
#define 惯导系数 0.0005f
/* LF, RF, LR, RR. Forward rolling must give positive counts on every wheel. */
#define ENCODER_POLARITIES                                                                         \
    { 1, -1, 1, -1 }
/* Forward DIR levels in LF, RF, LR, RR order. Left motors are mirrored. */
#define MOTOR_POLARITIES                                                                           \
    { -1, 1, -1, 1 }
#define GYRO_CLOCKWISE_SIGN (-1.0f)
#define PAN_LIMIT_DEG 60.0f
#define TILT_LIMIT_DEG 40.0f
#define PAN_US_PER_DEG 10.0f
#define TILT_US_PER_DEG 10.0f
#define PAN_CENTER_US 1500
#define TILT_CENTER_US 1500

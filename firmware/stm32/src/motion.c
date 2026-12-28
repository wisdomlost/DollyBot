#include "motion.h"
#include "control_config.h"
#include "tuning_wire.h"
#include <math.h>
#include <string.h>

#define RAD 0.01745329252f
/* Live edits are RAM-only. Each physical loop has one set of coefficients. */
static float gains[TEST_Y - TEST_LF + 1][3] = {
    WHEEL_GAINS_LF, WHEEL_GAINS_RF, WHEEL_GAINS_LR, WHEEL_GAINS_RR, {0},
    {YAW_RATE_KP, YAW_RATE_KI}, {YAW_KP},
    {POSITION_X_KP, POSITION_X_KD}, {POSITION_Y_KP, POSITION_Y_KD}
};
float loop_gain(unsigned profile, unsigned field) {
    if (profile < TEST_LF || profile > TEST_Y || field >= 3) return 0;
    return gains[profile - TEST_LF][field];
}
bool adjust_loop_gain(unsigned profile, unsigned field, int direction) {
    if (profile < TEST_LF || profile > TEST_Y || profile == TEST_ALL ||
        field >= (profile <= TEST_RR ? 3u : profile == TEST_YAW ? 1u : 2u) ||
        (direction != 1 && direction != -1)) return false;
    bool wheel = profile <= TEST_RR, damping = profile >= TEST_X && field == 1;
    float step = wheel ? .00005f : damping ? .05f : .1f;
    float maximum = wheel ? .005f : damping ? 3.0f : 20.0f;
    float *k = &gains[profile - TEST_LF][field];
    if (!isfinite(*k) || *k < 0 || *k > maximum) return false;
    *k = fmaxf(0, fminf(maximum, *k + direction * step));
    return true;
}
static float limit(float v, float m) { return fmaxf(-m, fminf(v, m)); }
float angle_delta(float target, float current) {
    float d = fmodf(target - current + 180.0f, 360.0f);
    return (d < 0 ? d + 360.0f : d) - 180.0f;
}
bool geometry_valid(const Geometry *g) {
    if (!(isfinite(g->odometry_scale) && g->odometry_scale > 0 && g->max_wheel_speed > 0 &&
          g->max_acceleration > 0 && isfinite(g->max_wheel_speed + g->max_acceleration) &&
          PWM_LIMIT > 0 && PWM_LIMIT <= 1 && WHEEL_I_LIMIT >= 0 && WHEEL_I_LIMIT <= 1 &&
          isfinite(YAW_RATE_KP + YAW_RATE_KI + YAW_KP + POSITION_X_KP + POSITION_X_KD +
                   POSITION_Y_KP + POSITION_Y_KD) &&
          YAW_RATE_KP >= 0 && YAW_RATE_KI >= 0 && YAW_KP >= 0 &&
          POSITION_X_KP >= 0 && POSITION_X_KD >= 0 && POSITION_Y_KP >= 0 && POSITION_Y_KD >= 0 &&
          WHEEL_FILTER_ALPHA > 0 && WHEEL_FILTER_ALPHA <= 1))
        return false;
    for (unsigned i = 0; i < 4; ++i) {
        const float *k = gains[i];
        if (!isfinite(k[0] + k[1] + k[2]) || k[0] < 0 || k[1] < 0 || k[2] < 0 ||
            (g->motor_sign[i] != 1 && g->motor_sign[i] != -1))
            return false;
    }
    return true;
}
void estimate_wheels(Chassis *c, const Geometry *g, const int16_t counts[4], float dt) {
    float scale = (4.0f * g->odometry_scale) / dt;
    for (unsigned i = 0; i < 4; ++i)
        c->wheel_speed[i] += WHEEL_FILTER_ALPHA * (counts[i] * scale - c->wheel_speed[i]);
}
void estimate(Chassis *c, const Geometry *g, const int16_t counts[4], float rate, float dt) {
    int32_t forward_counts = (int32_t)counts[0] + counts[1] + counts[2] + counts[3];
    int32_t right_counts = (int32_t)counts[0] - counts[1] - counts[2] + counts[3];
    float forward = forward_counts * g->odometry_scale;
    float right = right_counts * g->odometry_scale;

    estimate_wheels(c, g, counts, dt);
    float mid = (c->pose.yaw + 0.5f * rate * dt) * RAD;
    float cs = cosf(mid), sn = sinf(mid);
    float dx = right * cs + forward * sn, dy = forward * cs - right * sn;
    c->pose.x += dx;
    c->pose.y += dy;
    /* Filter in world coordinates. The D term never differentiates a target step. */
    c->vx += WHEEL_FILTER_ALPHA * (dx / dt - c->vx);
    c->vy += WHEEL_FILTER_ALPHA * (dy / dt - c->vy);
    c->pose.yaw = angle_delta(c->pose.yaw + rate * dt, 0);
    c->yaw_rate = rate;
}
void wheel_control(Chassis *c, const Geometry *g, Twist v, float dt, float duty[4]) {
    /* Control rotation from the gyro. The PI output is a differential wheel
     * speed, so wheelbase and track width are not calibration inputs. */
    float yaw_error = v.turn - c->yaw_rate;
    float turn_limit = g->max_wheel_speed * .65f;
    float turn_output = loop_gain(TEST_TURN, 0) * yaw_error + c->turn_integral;
    if (fabsf(turn_output) < turn_limit || turn_output * yaw_error < 0)
        c->turn_integral = limit(c->turn_integral + loop_gain(TEST_TURN, 1) * yaw_error * dt, turn_limit);
    c->turn_output = limit(turn_output, turn_limit);
    float r = v.right, f = v.forward, t = c->turn_output;
    float targets[4] = {f + r + t, f - r - t, f - r + t, f + r - t};
    wheel_speed_control(c, g, targets, 0xf, dt, duty);
}
void wheel_speed_control(Chassis *c, const Geometry *g, const float targets[4],
                         unsigned mask, float dt, float duty[4]) {
    float peak = g->max_wheel_speed;
    for (unsigned i = 0; i < 4; ++i)
        peak = fmaxf(peak, fabsf(targets[i]));
    for (unsigned i = 0; i < 4; ++i) {
        if (!(mask & (1u << i))) {
            c->integral[i] = c->setpoint[i] = duty[i] = 0;
            continue;
        }
        const float *k = gains[i];
        float target = targets[i] * g->max_wheel_speed / peak;
        c->setpoint[i] += limit(target - c->setpoint[i], g->max_acceleration * dt);
        float error = c->setpoint[i] - c->wheel_speed[i];
        float drive = k[2] * c->setpoint[i] + k[0] * error + c->integral[i];
        if (fabsf(drive) < PWM_LIMIT || drive * error < 0)
            c->integral[i] = limit(c->integral[i] + k[1] * error * dt, WHEEL_I_LIMIT);
        duty[i] = limit(drive, PWM_LIMIT) * g->motor_sign[i];
    }
}
Twist pose_feedback(const Chassis *actual, const Pose *target) {
    return (Twist){loop_gain(TEST_X, 0) * (target->x - actual->pose.x) - loop_gain(TEST_X, 1) * actual->vx,
                   loop_gain(TEST_Y, 0) * (target->y - actual->pose.y) - loop_gain(TEST_Y, 1) * actual->vy,
                   loop_gain(TEST_YAW, 0) * angle_delta(target->yaw, actual->pose.yaw)};
}
Twist body_command(Twist world, float yaw, float max_speed, float max_rate) {
    float scale = max_speed / fmaxf(max_speed, hypotf(world.right, world.forward));
    float a = yaw * RAD, cs = cosf(a), sn = sinf(a);
    return (Twist){scale * (world.right * cs - world.forward * sn),
                   scale * (world.right * sn + world.forward * cs),
                   limit(world.turn, max_rate)};
}
void player_start(Player *p, unsigned loops, float yaw) {
    *p = (Player){.phase = RETURNING, .loops = loops, .hold_yaw = yaw, .target_yaw = yaw};
}
Twist player_tick(Player *p, const Chassis *c, uint32_t dt, uint32_t count, ReadSample read_sample,
                  float *pan, float *tilt) {
    Twist stop = {0};
    if (!count || p->phase < RETURNING || p->phase > PLAYING)
        return stop;
    Sample a = read_sample(p->index), b = a;
    float u = 0, seconds = 0;
    if (p->phase == PLAYING && p->index + 1 < count) {
        b = read_sample(p->index + 1);
        uint32_t interval = b.time - a.time;
        if (!interval) {
            p->phase = TRACK_FAULT;
            return stop;
        }
        seconds = interval * .001f;
        u = fminf(1, (float)p->elapsed / interval);
    }
    p->target_x = a.pose.x + u * (b.pose.x - a.pose.x);
    p->target_y = a.pose.y + u * (b.pose.y - a.pose.y);
    float dx = p->target_x - c->pose.x, dy = p->target_y - c->pose.y;
    float yaw =
        p->phase == RETURNING ? p->hold_yaw : a.pose.yaw + u * angle_delta(b.pose.yaw, a.pose.yaw);
    p->target_yaw = yaw;
    float dyaw = angle_delta(yaw, c->pose.yaw);
    float dist = hypotf(dx, dy);
    bool close = dist < 12 && fabsf(dyaw) < 3;
    bool still = fabsf(c->yaw_rate) < 4;
    for (unsigned i = 0; i < 4; ++i)
        still = still && fabsf(c->wheel_speed[i]) < 18;
    p->settled = close && still ? p->settled + dt : 0;
    bool track = dist < 100 && fabsf(dyaw) < 18;
    /* A programmed dwell starts only after actual arrival and wheel settling. */
    if (seconds >= .15f && a.pose.x == b.pose.x && a.pose.y == b.pose.y && a.pose.yaw == b.pose.yaw)
        track = close && still;
    Pose target = {.x = p->target_x, .y = p->target_y, .yaw = yaw};
    Twist reference = pose_feedback(c, &target);
    float vx = reference.right, vy = reference.forward, omega = reference.turn;
    *pan = a.pose.pan + u * (b.pose.pan - a.pose.pan);
    *tilt = a.pose.tilt + u * (b.pose.tilt - a.pose.tilt);
    if (p->phase == RETURNING && dist < 12) {
        p->phase = ALIGNING;
        p->settled = 0;
    } else if (p->phase == ALIGNING && p->settled >= 200) {
        p->phase = PLAYING;
        p->settled = p->delayed = 0;
    } else if (p->phase == PLAYING && seconds > 0 && track) {
        vx += (b.pose.x - a.pose.x) / seconds;
        vy += (b.pose.y - a.pose.y) / seconds;
        omega += angle_delta(b.pose.yaw, a.pose.yaw) / seconds;
        p->elapsed += dt;
        while (p->index + 1 < count) {
            uint32_t span = read_sample(p->index + 1).time - read_sample(p->index).time;
            if (p->elapsed < span)
                break;
            p->elapsed -= span;
            ++p->index;
        }
        p->delayed = 0;
    } else if (p->phase == PLAYING && !seconds && p->settled >= 200) {
        if (p->loops > 1)
            player_start(p, p->loops - 1, c->pose.yaw);
        else
            p->phase = COMPLETE;
        return stop;
    }
    if (p->phase == PLAYING && (!track || !seconds))
        p->delayed += dt;
    else if (p->phase != PLAYING)
        p->delayed += dt;
    p->stalled = still && (hypotf(vx, vy) > 50 || fabsf(omega) > 15) ? p->stalled + dt : 0;
    if (p->delayed > (p->phase == PLAYING ? 10000u : 90000u) || p->stalled > 3000) {
        p->phase = TRACK_FAULT;
        return stop;
    }
    float max_speed = p->phase == PLAYING ? 400 : 100;
    return body_command((Twist){vx, vy, omega}, c->pose.yaw, max_speed,
                        p->phase == PLAYING ? 150 : 45);
}

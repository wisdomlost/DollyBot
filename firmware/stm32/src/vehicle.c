#include "vehicle.h"
#include "control_config.h"
#include "power_config.h"
#include "wire.h"
#include "tuning_wire.h"
#include "task_store.h"
#include <string.h>
#include <math.h>
#include <stdlib.h>

enum { OK, BAD_STATE, UNCALIBRATED, BAD_ARG, WRONG_FRAME, UNSUPPORTED };
enum { MAX_SAMPLE_GAP_MS = 25 };
static Chassis chassis;
static Player player;
static Twist manual;
static uint32_t session, started, last_contact, deadline, next_status, frame_id, teach_id,
    point_index;
static uint32_t run_id, last_sample, still_ms, next_power_status;
static uint16_t motion_seq, fence, status_seq, tuning_seq;
static uint32_t next_tuning, tuning_refreshed;
static uint8_t tuning_mode;
static uint8_t deck_mode, deck_profile;
static uint32_t deck_refreshed, next_deck, esp_packets;
static uint16_t deck_seq;
static bool deck_seen;
static uint8_t teaching;
static bool authorized, calibrated, healthy, timed_out, voltage_ok, servo_requested;
static float bias, stationary_mean, requested_pan, requested_tilt;
static unsigned stationary_count;
static uint32_t motor_overload_ms, gimbal_overload_ms;
static uint8_t power_faults;
static float filtered_battery_v;
static bool power_sample_valid;
typedef struct {
    uint16_t seq, crc;
    uint8_t type, len, frame[48];
} Reply;
static Reply cache[32];
static unsigned cache_index;
static bool resample_after_save;
/* Tests own the chassis only while no App session exists. Never persist a run. */
static struct {
    bool active, zeroing, ready, seen_go, has_seq, panel;
    uint8_t profile, direction;
    uint16_t seq;
    uint32_t ready_at, end, last_go;
    Pose origin, target;
} trial;

static bool playing(void) { return player.phase >= RETURNING && player.phase <= PLAYING; }
static void halt(void) {
    board_stop();
    trial.ready = false;
    authorized = false;
    manual = (Twist){0};
    memset(chassis.integral, 0, sizeof chassis.integral);
    memset(chassis.setpoint, 0, sizeof chassis.setpoint);
    chassis.turn_integral = chassis.turn_output = 0;
    if (playing())
        player.phase = IDLE;
    run_id = 0;
}
static void leave_tests(void) {
    if (!trial.active) return;
    halt();
    memset(&trial, 0, sizeof trial);
    calibrated = false;
    frame_id = 0;
}
void vehicle_link_lost(void) {
    leave_tests();
    halt();
    store_abort();
    session = 0;
    teaching = 0;
    servo_requested = false;
    board_servo(&chassis.pose.pan, &chassis.pose.tilt, false);
    memset(cache, 0, sizeof cache);
}
void vehicle_init(void) {
    store_init();
    vehicle_link_lost();
    power_faults = 0;
    motor_overload_ms = gimbal_overload_ms = 0;
    voltage_ok = power_sample_valid = false;
    tuning_mode = TUNE_OFF;
    deck_mode = deck_profile = 0;
    deck_seen = false;
    esp_packets = 0;
    calibrated = healthy = timed_out = resample_after_save = false;
    still_ms = stationary_count = frame_id = 0;
    stationary_mean = bias = 0;
    chassis = (Chassis){0};
    player = (Player){0};
}
static void emit(uint8_t type, uint16_t seq, const uint8_t *data, unsigned n, Reply *saved) {
    uint8_t packet[48];
    unsigned len = (unsigned)wire_encode(packet, type, seq, session, data, (uint16_t)n);
    if (saved) {
        saved->len = (uint8_t)len;
        memcpy(saved->frame, packet, len);
    }
    board_send(packet, len);
}
static void pack_pose(uint8_t *out) {
    put32(out, board_now() - started);
    put32(out + 4, frame_id);
    put32(out + 8, (uint32_t)(int32_t)lroundf(chassis.pose.x));
    put32(out + 12, (uint32_t)(int32_t)lroundf(chassis.pose.y));
    put16(out + 16, (uint16_t)(int16_t)lroundf(chassis.pose.yaw * 100));
    put16(out + 18, (uint16_t)(int16_t)lroundf(chassis.pose.pan * 100));
    put16(out + 20, (uint16_t)(int16_t)lroundf(chassis.pose.tilt * 100));
}
static void status(void) {
    uint8_t p[34];
    pack_pose(p);
    if (teaching == 1 || teaching == 3) {
        if (last_sample == u32(p) && point_index)
            return;
        ++point_index;
        last_sample = u32(p);
    }
    p[22] = teaching;
    bool gimbal_trip = (power_faults & POWER_GIMBAL_TRIP) != 0;
    p[23] = (uint8_t)(calibrated | timed_out << 1 | (!healthy) << 2 | (!voltage_ok) << 3 |
                      gimbal_trip << 4 | player.phase << 5);
    put32(p + 24, teach_id);
    put32(p + 28, point_index);
    put16(p + 32, motion_seq);
    emit(STATUS, ++status_seq, p, sizeof p, NULL);
}
static void power_status(const Sensors *s) {
    uint8_t p[POWER_STATUS_SIZE];
    put16(p, power_sample_valid ? (uint16_t)lroundf(filtered_battery_v * 1000) : UINT16_MAX);
    put32(p + 2, power_sample_valid ? (uint32_t)lroundf(s->motor_a * 1000) : UINT32_MAX);
    put16(p + 6, power_sample_valid ? (uint16_t)lroundf(s->gimbal_a * 1000) : UINT16_MAX);
    float percent = (filtered_battery_v - BATTERY_MIN_V) *
                    (100.0f / (BATTERY_FULL_V - BATTERY_MIN_V));
    p[8] = power_sample_valid ? (uint8_t)lroundf(fmaxf(0, fminf(100, percent))) : UINT8_MAX;
    p[9] = power_faults | (power_sample_valid && !voltage_ok ? POWER_BATTERY_RANGE : 0);
    emit(POWER_STATUS, ++status_seq, p, sizeof p, NULL);
}
static void tuning_sample(const Sensors *s, const float duty[4], Twist v, uint32_t now, bool panel) {
    uint8_t group = panel ? deck_mode : tuning_mode;
    bool configured = geometry_valid(&geometry);
    bool pose_valid = healthy && calibrated;
    bool test_pose = trial.active && trial.profile >= TEST_YAW && trial.profile <= TEST_Y;
    bool yaw_active = authorized && (playing() || test_pose);
    float target_yaw = test_pose ? trial.target.yaw : player.target_yaw;
    float values[TUNE_MAX_CHANNELS] = {(float)now};
    values[TUNE_FLAGS] = (float)((authorized ? TUNE_DRIVE_AUTHORIZED : 0) |
                                 (healthy ? TUNE_IMU_VALID : 0) |
                                 (calibrated ? TUNE_CALIBRATED : 0) |
                                 (configured ? TUNE_GEOMETRY_VALID : 0) |
                                 (yaw_active ? TUNE_REPLAY_YAW_ACTIVE : 0) |
                                 (voltage_ok ? TUNE_VOLTAGE_OK : 0) |
                                 (power_faults ? TUNE_POWER_FAULT : 0) |
                                 (trial.active ? TUNE_ACTIVE : 0) |
                                 (trial.ready ? TUNE_READY : 0) |
                                 (still_ms >= GYRO_ZERO_MS ? TUNE_STILL : 0) |
                                 (session ? TUNE_APP : 0) |
                                 (trial.active && trial.panel ? TUNE_DECK_OWNER : 0) |
                                 (timed_out ? TUNE_TIMEOUT : 0));
    float *data = values + TUNE_DATA;
    switch (group) {
    case TUNE_SPEED:
        for (unsigned i = 0; i < 4; ++i) {
            data[i] = chassis.setpoint[i];
            data[4 + i] = healthy && configured ? chassis.wheel_speed[i] : 0;
            data[8 + i] = duty[i] * 100;
        }
        break;
    case TUNE_RATE:
        data[0] = authorized ? v.turn : 0;
        data[1] = healthy ? s->clockwise_dps - (calibrated ? bias : 0) : 0;
        data[2] = chassis.turn_output;
        break;
    case TUNE_ANGLE:
        data[0] = yaw_active || test_pose ? angle_delta(target_yaw, 0) : 0;
        data[1] = pose_valid ? chassis.pose.yaw : 0;
        data[2] = yaw_active || test_pose ? angle_delta(target_yaw, chassis.pose.yaw) : 0;
        data[3] = test_pose ? v.turn : (float)player.phase;
        break;
    case TUNE_X:
    case TUNE_Y: {
        bool x = group == TUNE_X;
        Pose start = test_pose ? trial.origin : (Pose){0};
        float tx = test_pose ? trial.target.x : player.target_x;
        float ty = test_pose ? trial.target.y : player.target_y;
        float dx = chassis.pose.x - start.x, dy = chassis.pose.y - start.y;
        float theta = chassis.pose.yaw * 0.01745329252f;
        data[0] = (test_pose || playing()) ? (x ? tx - start.x : ty - start.y) : 0;
        data[1] = pose_valid ? (x ? dx : dy) : 0;
        data[2] = test_pose || playing() ? data[0] - data[1] : 0;
        data[3] = x ? v.right * cosf(theta) + v.forward * sinf(theta)
                    : v.forward * cosf(theta) - v.right * sinf(theta);
        data[4] = pose_valid ? (x ? dy : dx) : 0;
        data[5] = test_pose || playing() ? angle_delta(target_yaw, chassis.pose.yaw) : 0;
        data[6] = v.turn;
        data[7] = (float)player.phase;
        data[8] = pose_valid ? (x ? chassis.vx : chassis.vy) : 0;
        data[9] = -loop_gain(x ? TEST_X : TEST_Y, 1) * data[8];
        break;
    }
    case TUNE_ODOM: {
        int64_t total = 0;
        for (unsigned i = 0; i < 4; ++i) {
            data[i] = (float)s->encoder_total[i];
            total += s->encoder_total[i];
        }
        data[4] = (float)total;
        data[5] = pose_valid ? chassis.pose.x : 0;
        data[6] = pose_valid ? chassis.pose.y : 0;
        data[7] = isfinite(geometry.odometry_scale) ? geometry.odometry_scale : 0;
        data[8] = (float)still_ms;
        data[9] = calibrated ? bias : stationary_mean;
        data[10] = healthy ? s->clockwise_dps - (calibrated ? bias : 0) : 0;
        data[11] = pose_valid ? chassis.pose.yaw : 0;
        break;
    }
    default:
        return;
    }

    uint8_t payload[TUNE_MAX_PAYLOAD + 14] = {group}, frame[sizeof payload + 14];
    unsigned count = tuning_channel_count(group);
    for (unsigned i = 0; i < count; ++i) {
        uint32_t bits;
        memcpy(&bits, &values[i], sizeof bits);
        put32(payload + 1 + 4 * i, bits);
    }
    unsigned n = tuning_payload_size(group);
    if (panel) {
        uint8_t *extra = payload + n;
        extra[0] = deck_profile;
        extra[1] = tuning_mode;
        put32(extra + 2, esp_packets);
        put16(extra + 6, power_sample_valid ? (uint16_t)lroundf(filtered_battery_v * 1000) : 0);
        for (unsigned i = 0; i < 3; ++i) {
            float factor = deck_profile <= TEST_RR ? 100000.0f : 100.0f;
            put16(extra + 8 + 2 * i, (uint16_t)lroundf(loop_gain(deck_profile, i) * factor));
        }
        size_t len = wire_encode(frame, DOLLY_DECK_SAMPLE, ++tuning_seq, DECK_SESSION,
                                 payload, (uint16_t)(n + 14));
        board_deck_send(frame, (unsigned)len);
        return;
    }
    size_t length = wire_encode(frame, DOLLY_TUNING_TYPE, ++tuning_seq, 0, payload, (uint16_t)n);
    board_send_tuning(frame, (unsigned)length);
}
static bool later(uint16_t a, uint16_t b) { return (int16_t)(a - b) > 0; }
static void select_group(uint8_t group, uint32_t now, bool panel) {
    uint8_t *mode = panel ? &deck_mode : &tuning_mode;
    if (group != *mode) {
        if (trial.active && trial.panel == panel) {
            halt();
            trial.profile = 0;
        }
        if (panel) next_deck = now;
        else next_tuning = now;
    }
    if (!group && trial.panel == panel) leave_tests();
    *mode = group;
    if (panel) deck_refreshed = now;
    else tuning_refreshed = now;
}
static bool test_power_ok(void) {
    return healthy && voltage_ok && !power_faults && geometry_valid(&geometry);
}
static void restart_bias_window(void) {
    still_ms = stationary_count = 0;
    stationary_mean = 0;
}
static void test_action(uint8_t cmd, uint16_t seq, uint32_t now, bool panel) {
    /* A phone session has exclusive control, including during teaching/upload. */
    if (session || store_busy() || cmd < TEST_ZERO || cmd > TEST_BACK) return;
    if (trial.active && trial.panel != panel) return;
    if (cmd == TEST_MAIN) { leave_tests(); return; }
    if (cmd == TEST_STOP) {
        if (trial.active) {
            halt();
            trial.zeroing = false;
        }
        return;
    }
    if (trial.has_seq && !later(seq, trial.seq)) return;
    if (cmd == TEST_GO || cmd == TEST_BACK) {
        if (!trial.active) return;
        trial.seq = seq;
        trial.last_go = now;
        trial.seen_go = true;
        if (!test_power_ok() || trial.zeroing ||
            now - (panel ? deck_refreshed : tuning_refreshed) >= TUNE_SELECTION_MS ||
            !trial.profile || (panel ? deck_mode : tuning_mode) != test_group(trial.profile)) {
            halt();
            return;
        }
        if (authorized) {
            if (trial.direction != cmd || (int32_t)(deadline - now) <= 0 ||
                (int32_t)(trial.end - now) <= 0) {
                halt();
                return;
            }
        } else {
            if (!trial.ready || now - trial.ready_at >= 15000 || still_ms < 300 ||
                (trial.profile >= TEST_TURN && !calibrated)) {
                trial.ready = false;
                return;
            }
            trial.ready = false;
            trial.direction = cmd;
            trial.target = trial.origin = chassis.pose;
            float sign = cmd == TEST_GO ? 1.0f : -1.0f;
            if (trial.profile == TEST_YAW) trial.target.yaw += sign * TEST_ANGLE_DEG;
            if (trial.profile == TEST_X) trial.target.x += sign * TEST_X_U;
            if (trial.profile == TEST_Y) trial.target.y += sign * TEST_Y_U;
            trial.end = now + (trial.profile <= TEST_ALL ? TEST_WHEEL_MS :
                               trial.profile == TEST_TURN ? TEST_RATE_MS : TEST_POSE_MS);
            timed_out = false;
            authorized = true;
        }
        deadline = trial.end - now < 500u ? trial.end : now + 500u;
        return;
    }
    if (authorized) { halt(); return; }
    select_group(test_group(cmd), now, panel);
    if (trial.seen_go && now - trial.last_go < 500) return;
    if (trial.zeroing && cmd != TEST_ZERO) return;
    if (!test_power_ok() || (cmd >= TEST_TURN && !(trial.active && calibrated))) return;
    trial.has_seq = trial.active = true;
    trial.panel = panel;
    trial.seq = seq;
    trial.profile = 0;
    trial.ready = false;
    timed_out = false;
    player.phase = IDLE;
    if (cmd <= TEST_ALL) {
        calibrated = false;
        frame_id = 0;
    }
    if (cmd == TEST_ZERO) {
        halt();
        trial.zeroing = true;
        restart_bias_window();
    } else if (still_ms >= 300) {
        trial.ready = true;
        trial.ready_at = now;
        trial.profile = cmd;
        trial.target = trial.origin = chassis.pose;
    }
}
void vehicle_deck_lost(void) {
    select_group(TUNE_OFF, board_now(), true);
    deck_seen = false;
}
void vehicle_deck_frame(const uint8_t *f) {
    if (f[2] != 1 || f[3] != DOLLY_DECK_REQUEST || u32(f + 8) != DECK_SESSION ||
        u16(f + 6) != 3) return;
    uint16_t seq = u16(f + 4);
    uint8_t cmd = f[12], profile = f[13], field = f[14];
    uint32_t now = board_now();
    if (deck_seen && !later(seq, deck_seq) && cmd != TEST_STOP && cmd != TUNE_OFF) return;
    deck_seen = true;
    deck_seq = seq;
    if (cmd == TUNE_OFF) { vehicle_deck_lost(); return; }
    if (cmd <= TUNE_LAST && test_group(profile) == cmd) {
        if (profile != deck_profile && trial.active && trial.panel) halt();
        deck_profile = profile;
        select_group(cmd, now, true);
    } else if (cmd == DECK_MINUS || cmd == DECK_PLUS) {
        if (deck_mode && profile == deck_profile && !authorized && !trial.ready &&
            !trial.zeroing && !session && !store_busy() && still_ms >= 300 &&
            (!trial.active || trial.panel) && now - deck_refreshed < TUNE_SELECTION_MS)
            adjust_loop_gain(profile, field, cmd == DECK_PLUS ? 1 : -1);
    } else if (cmd == TEST_STOP || cmd == TEST_MAIN ||
               (deck_mode && profile == deck_profile && (cmd == profile || cmd == TEST_GO ||
                 cmd == TEST_BACK) && now - deck_refreshed < TUNE_SELECTION_MS))
        test_action(cmd, seq, now, true);
}
void vehicle_frame(const uint8_t *f) {
    uint32_t sid = u32(f + 8), now = board_now();
    unsigned n = u16(f + 6);
    uint16_t seq = u16(f + 4), crc = u16(f + 12 + n);
    uint8_t type = f[3], result = OK;
    const uint8_t *p = f + 12;
    if (f[2] != 1)
        return;
    ++esp_packets;
    if (type == DOLLY_TUNING_SELECT) {
        if (!sid && n == 1 && p[0] <= TUNE_LAST)
            select_group(p[0], now, false);
        return;
    }
    if (type == DOLLY_TUNING_ACTION) {
        if (!sid && n == 1) test_action(*p, seq, now, false);
        return;
    }
    if (!sid)
        return;
    if (type == HELLO && !n && session != sid) {
        vehicle_link_lost();
        if (!calibrated) restart_bias_window();
        session = sid;
        started = now;
        fence = seq;
        next_status = next_power_status = now;
    }
    if (session != sid)
        return;
    if (type == 0x7e && !n) {
        vehicle_link_lost();
        return;
    }
    last_contact = now;
    if (type == HELLO || type == PING)
        return; /* ESP32 acknowledges these locally. */
    bool stream = type == MOTION || type == GIMBAL || type == LEASE;
    for (unsigned i = 0; !stream && i < 32; ++i) {
        if (cache[i].len && cache[i].seq == seq && cache[i].type == type) {
            if (cache[i].crc == crc)
                board_send(cache[i].frame, cache[i].len);
            return;
        }
    }
    uint32_t value = 0;
    bool sample_after = false;
    Reply *reply = NULL;
    if (!stream) {
        reply = &cache[cache_index++ % 32];
        *reply = (Reply){.seq = seq, .crc = crc, .type = type};
    }
    bool can_move = calibrated && healthy && voltage_ok && !power_faults &&
                    geometry_valid(&geometry);
    if (power_faults && stream)
        return;
    if (type != STOP && type != CAPABILITIES && !later(seq, fence))
        result = BAD_STATE;
    else
        switch (type) {
        case STOP:
            if (n) {
                result = BAD_ARG;
                break;
            }
            if (later(seq, fence))
                fence = seq;
            halt();
            store_abort();
            timed_out = false;
            requested_pan = chassis.pose.pan;
            requested_tilt = chassis.pose.tilt;
            break;
        case CAPABILITIES:
            if (n)
                result = BAD_ARG;
            else
                value = 1u | (store_count() ? 2u : 0u) | (geometry_valid(&geometry) ? 0u : 4u) |
                        (store_repeats() << 8);
            break;
        case CALIBRATE:
            if (n)
                result = BAD_ARG;
            else if (authorized || teaching || playing() || store_busy() ||
                     still_ms < GYRO_ZERO_MS || !healthy)
                result = BAD_STATE;
            else {
                halt();
                bias = stationary_mean;
                frame_id = board_frame_id();
                calibrated = frame_id != 0;
                if (!calibrated) {
                    result = BAD_STATE;
                    break;
                }
                chassis.pose.x = chassis.pose.y = chassis.pose.yaw = 0;
                chassis.vx = chassis.vy = 0;
                value = frame_id;
                player.phase = IDLE;
                sample_after = true;
            }
            break;
        case MOTION: {
            if (n != 6) {
                result = BAD_ARG;
                break;
            }
            int right = (int16_t)u16(p), forward = (int16_t)u16(p + 2), turn = (int16_t)u16(p + 4);
            if (right < -1000 || right > 1000 || forward < -1000 || forward > 1000 ||
                turn < -1000 || turn > 1000) {
                result = BAD_ARG;
                break;
            }
            if (!right && !forward && !turn) {
                if (!playing())
                    halt();
                fence = seq;
                return;
            }
            if (!can_move || playing() || teaching == 3 || store_busy()) {
                result = BAD_STATE;
                break;
            }
            manual = (Twist){right * .2f, forward * .2f, turn * .09f};
            motion_seq = fence = seq;
            authorized = true;
            deadline = now + 500;
            timed_out = false;
            return;
        }
        case GIMBAL:
            if (n != 4 || abs((int16_t)u16(p)) > 18000 || abs((int16_t)u16(p + 2)) > 18000) {
                result = BAD_ARG;
                break;
            }
            if (playing() || !healthy || !voltage_ok || store_busy()) {
                result = BAD_STATE;
                break;
            }
            requested_pan = (int16_t)u16(p) * .01f;
            requested_tilt = (int16_t)u16(p + 2) * .01f;
            servo_requested = true;
            return;
        case TEACH_BEGIN:
            if (n != 5 || p[0] < 1 || p[0] > 3) {
                result = BAD_ARG;
                break;
            }
            if (!can_move) {
                result = UNCALIBRATED;
                break;
            }
            if (u32(p + 1) != frame_id) {
                result = WRONG_FRAME;
                break;
            }
            if (teaching || playing() || store_busy()) {
                result = BAD_STATE;
                break;
            }
            if (p[0] == 3)
                halt();
            teaching = p[0];
            point_index = 0;
            value = ++teach_id;
            sample_after = true;
            break;
        case TEACH_END:
        case TAKE_POINT:
            if (n != 4 || !teaching || u32(p) != teach_id) {
                result = BAD_STATE;
                break;
            }
            if (type == TEACH_END) {
                if (teaching != 2)
                    status();
                value = point_index;
                teaching = 0;
                halt();
            } else if (teaching != 2)
                result = BAD_STATE;
            else {
                uint8_t point[30];
                put32(point, teach_id);
                put32(point + 4, ++point_index);
                pack_pose(point + 8);
                emit(POINT, seq, point, sizeof point, reply);
                return;
            }
            break;
        case UPLOAD_BEGIN:
            if (playing() || teaching || authorized) {
                result = BAD_STATE;
                break;
            }
            if ((n != 10 && n != 11) || (n == 11 && (p[10] < 1 || p[10] > 20)) ||
                !store_begin(p[0], p[1], u32(p + 2), u32(p + 6)))
                result = BAD_ARG;
            else if (n == 11)
                store_set_repeats(p[10]);
            break;
        case UPLOAD_DATA:
            if (n < 5 || !store_chunk(u32(p), p + 4, n - 4))
                result = BAD_ARG;
            break;
        case COMMIT:
            if (n || playing() || authorized || teaching || still_ms < 300 || !voltage_ok) {
                result = BAD_STATE;
                break;
            }
            halt();
            servo_requested = false;
            board_servo(&chassis.pose.pan, &chassis.pose.tilt, false);
            resample_after_save = true;
            if (!store_commit())
                result = BAD_ARG;
            else {
                value = store_count();
                player.phase = IDLE;
            }
            break;
        case START:
            /* Current calibration id and explicit physical alignment confirmation. */
            if (n != 6 || !p[4] || p[4] > 20 || p[5] > 1) {
                result = BAD_ARG;
                break;
            }
            if (!can_move) {
                result = UNCALIBRATED;
                break;
            }
            if (teaching || playing() || authorized || store_busy() || !store_count() ||
                still_ms < 300) {
                result = BAD_STATE;
                break;
            }
            if (u32(p) != frame_id || (store_read(0).frame != frame_id && !p[5])) {
                result = WRONG_FRAME;
                break;
            }
            player_start(&player, p[4], chassis.pose.yaw);
            run_id = ((uint32_t)seq << 16) | 1;
            value = run_id;
            timed_out = false;
            deadline = now + 500;
            authorized = true;
            servo_requested = true;
            fence = seq;
            break;
        case LEASE:
            if (n == 4 && playing() && authorized && u32(p) == run_id &&
                (int32_t)(deadline - now) > 0) {
                deadline = now + 500;
                fence = seq;
            }
            return;
        default:
            result = UNSUPPORTED;
        }
    uint8_t ack[6] = {type, result};
    put32(ack + 2, value);
    emit(ACK, seq, ack, sizeof ack, reply);
    if (sample_after) {
        status();
        next_status = now + 50;
    }
}
static void sample_power(const Sensors *s, uint32_t ms) {
    /* A long gap is not evidence that the current stayed high throughout it. */
    if (ms > MAX_SAMPLE_GAP_MS || !s->power_valid)
        motor_overload_ms = gimbal_overload_ms = 0;
    if (ms > MAX_SAMPLE_GAP_MS)
        ms = 5;

    voltage_ok = s->power_valid && s->battery_v >= BATTERY_MIN_V && s->battery_v <= BATTERY_MAX_V;
    if (!s->power_valid) {
        power_faults |= POWER_ADC_FAULT;
        power_sample_valid = false;
        return;
    }

    if (power_sample_valid)
        filtered_battery_v += (s->battery_v - filtered_battery_v) * (ms / 250.0f);
    else
        filtered_battery_v = s->battery_v;
    power_sample_valid = true;
    if (!(power_faults & POWER_MOTOR_TRIP)) {
        motor_overload_ms = s->motor_a >= MOTOR_OVERCURRENT_A ? motor_overload_ms + ms : 0;
        if (motor_overload_ms >= MOTOR_OVERCURRENT_MS)
            power_faults |= POWER_MOTOR_TRIP;
    }
    if (!(power_faults & POWER_GIMBAL_TRIP)) {
        gimbal_overload_ms = s->gimbal_a >= GIMBAL_OVERCURRENT_A ? gimbal_overload_ms + ms : 0;
        if (gimbal_overload_ms >= GIMBAL_OVERCURRENT_MS)
            power_faults |= POWER_GIMBAL_TRIP;
    }
}
void vehicle_tick(Sensors s, uint32_t ms) {
    uint32_t now = board_now();
    uint8_t previous_faults = power_faults;
    sample_power(&s, ms);
    bool stationary_gap =
        resample_after_save && fabsf(s.clockwise_dps - bias) < .35f && fabsf(s.accel_g - 1) < .12f;
    for (unsigned i = 0; i < 4; ++i)
        stationary_gap = stationary_gap && s.counts[i] == 0;
    if (ms > MAX_SAMPLE_GAP_MS && stationary_gap)
        ms = 5;
    resample_after_save = false;
    healthy = s.valid && ms && ms <= MAX_SAMPLE_GAP_MS && isfinite(s.clockwise_dps) && isfinite(s.accel_g);
    bool quiet = healthy && fabsf(s.clockwise_dps) < 3 && fabsf(s.accel_g - 1) < .12f;
    for (unsigned i = 0; i < 4; ++i)
        quiet = quiet && s.counts[i] == 0;
    if (quiet) {
        if (still_ms < GYRO_ZERO_MS) {
            ++stationary_count;
            stationary_mean += (s.clockwise_dps - stationary_mean) / stationary_count;
        }
        if (still_ms < 60000)
            still_ms += ms;
    } else
        restart_bias_window();
    if (tuning_mode && now - tuning_refreshed >= TUNE_SELECTION_MS)
        select_group(TUNE_OFF, now, false);
    if (deck_mode && now - deck_refreshed >= TUNE_SELECTION_MS)
        vehicle_deck_lost();
    if (trial.ready && (now - trial.ready_at >= 15000 || !quiet))
        trial.ready = false;
    if (trial.zeroing && still_ms >= GYRO_ZERO_MS && test_power_ok()) {
        trial.zeroing = false;
        bias = stationary_mean;
        chassis = (Chassis){0};
        calibrated = true;
    }
    if (healthy && calibrated)
        estimate(&chassis, &geometry, s.counts, s.clockwise_dps - bias, ms * .001f);
    else if (healthy && geometry_valid(&geometry))
        estimate_wheels(&chassis, &geometry, s.counts, ms * .001f);
    if (!healthy)
        calibrated = false;
    if (!healthy || !voltage_ok || power_faults) {
        bool active = playing();
        leave_tests();
        halt();
        if (active)
            player.phase = TRACK_FAULT;
        teaching = 0;
        servo_requested = false;
        if (power_faults != previous_faults)
            store_abort();
    }
    if (session && now - last_contact >= 3000)
        vehicle_link_lost();
    if (authorized && trial.active && (int32_t)(now - trial.end) >= 0)
        halt();
    if (authorized && (int32_t)(now - deadline) >= 0) {
        halt();
        timed_out = true;
        requested_pan = chassis.pose.pan;
        requested_tilt = chassis.pose.tilt;
    }
    Twist v = manual;
    if (playing()) {
        v = player_tick(&player, &chassis, ms, store_count(), store_read, &requested_pan,
                        &requested_tilt);
        if (!playing())
            halt();
    }
    float duty[4] = {0};
    if (authorized) {
        float sign = trial.direction == TEST_GO ? 1.0f : -1.0f;
        if (trial.active && trial.profile <= TEST_ALL) {
            float speed = sign * TEST_SPEED_U_S;
            float targets[4] = {speed, speed, speed, speed};
            unsigned mask = trial.profile == TEST_ALL ? 0xfu : 1u << (trial.profile - TEST_LF);
            wheel_speed_control(&chassis, &geometry, targets, mask, ms * .001f, duty);
        } else {
            if (trial.active) {
                if (trial.profile == TEST_TURN)
                    v.turn = sign * TEST_RATE_DPS;
                else {
                    Twist world = pose_feedback(&chassis, &trial.target);
                    if (trial.profile == TEST_YAW)
                        world.right = world.forward = 0;
                    v = body_command(world, chassis.pose.yaw, TEST_MOVE_LIMIT, TEST_TURN_LIMIT);
                }
            }
            wheel_control(&chassis, &geometry, v, ms * .001f, duty);
        }
        board_drive(duty, deadline);
    }
    if (servo_requested) {
        float maxstep = 90 * ms * .001f;
        chassis.pose.pan += fmaxf(-maxstep, fminf(maxstep, requested_pan - chassis.pose.pan));
        chassis.pose.tilt += fmaxf(-maxstep, fminf(maxstep, requested_tilt - chassis.pose.tilt));
    }
    board_servo(&chassis.pose.pan, &chassis.pose.tilt, servo_requested);
    if (session && (int32_t)(now - next_status) >= 0) {
        status();
        next_status = now + 50;
    }
    if (session && ((int32_t)(now - next_power_status) >= 0 || power_faults != previous_faults)) {
        power_status(&s);
        next_power_status = now + 200;
    }
    if (tuning_mode && (int32_t)(now - next_tuning) >= 0) {
        tuning_sample(&s, duty, v, now, false);
        next_tuning = now + TUNE_PERIOD_MS;
    }
    if (deck_mode && (int32_t)(now - next_deck) >= 0) {
        tuning_sample(&s, duty, v, now, true);
        next_deck = now + 100;
    }
}

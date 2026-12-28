#include "vehicle.h"
#include "control_config.h"
#include "power_config.h"
#include "task_store.h"
#include "wire.h"
#include "dollybot_protocol.h"
#include "vofa.h"
#ifdef TEST_WITH_PARAMDECK
#include "paramdeck_car.h"
#include "usart.h"
#endif
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t flash[2][SLOT_BYTES];
static int writes_before_failure = -1;
const uint8_t *slot_address(unsigned slot) { return flash[slot]; }
bool slot_erase(unsigned slot) {
    memset(flash[slot], 0xff, SLOT_BYTES);
    return true;
}
bool slot_program(unsigned slot, unsigned offset, const void *data, unsigned n) {
    if (writes_before_failure == 0)
        return false;
    if (writes_before_failure > 0)
        --writes_before_failure;
    memcpy(flash[slot] + offset, data, n);
    return true;
}
const Geometry geometry = {0.25f, MAX_WHEEL_SPEED, MAX_WHEEL_ACCEL, {1, 1, 1, 1}};
static uint32_t now, frame, last_deadline;
static bool drive, servo;
static float last_duty[4];
static uint8_t last_status[34], last_ack[6], last_power[POWER_STATUS_SIZE];
static const Sensors nominal_power = {
    .valid = true, .power_valid = true, .accel_g = 1, .battery_v = 12
};
static uint16_t seq;
static Decoder uart;
static unsigned tuning_frames;
static uint8_t panel_data[TUNE_MAX_PAYLOAD + 14];
static unsigned panel_samples;
#ifdef TEST_WITH_PARAMDECK
UART_HandleTypeDef huart2;
static bool panel_loop, knob_held;
static uint8_t *panel_rx;
uint32_t HAL_GetTick(void) { return now; }
int PdBoardPort_KnobHeld(void) { return knob_held; }
void ParamDeck_RequestRedraw(void) {}
void PdCanvas_Clear(PdCanvas *c, PdColor color) { (void)c; (void)color; }
void PdCanvas_DrawTextFit(PdCanvas *c, int x, int y, int w, const char *s, PdColor color, uint8_t scale) {
    (void)c; (void)x; (void)y; (void)w; (void)s; (void)color; (void)scale;
}
int HAL_UART_Receive_IT(UART_HandleTypeDef *u, uint8_t *byte, unsigned n) {
    assert(u == &huart2 && n == 1);
    panel_rx = byte;
    return HAL_OK;
}
int HAL_UART_Transmit_IT(UART_HandleTypeDef *u, uint8_t *p, unsigned n) {
    static Decoder panel_decoder;
    assert(u == &huart2 && n == 17);
    for (unsigned i = 0; i < n; ++i) wire_feed(&panel_decoder, p[i], vehicle_deck_frame);
    return HAL_OK;
}
#endif
void board_deck_send(const uint8_t *p, unsigned n) {
    assert(p[3] == DOLLY_DECK_SAMPLE && u32(p + 8) == DECK_SESSION);
    assert(n == tuning_payload_size(p[12]) + 28 && wire_crc(p+2, n-4) == u16(p+n-2));
    memcpy(panel_data, p + 12, n - 14);
    ++panel_samples;
#ifdef TEST_WITH_PARAMDECK
    if (panel_loop) {
        for (unsigned i = 0; i < n; ++i) {
            *panel_rx = p[i];
            PdCar_Rx(false);
        }
    }
#endif
}
static float channels[TUNE_MAX_CHANNELS];
static uint8_t captured_mode;
static void capture_tuning(const uint8_t *payload, size_t payload_length) {
    char line[VOFA_LINE_CAPACITY];
    size_t length = vofa_format(line, sizeof line, payload, payload_length);
    unsigned count = tuning_channel_count(payload[0]);
    captured_mode = payload[0];
    assert(length > 5 && line[length - 1] == '\n' && strncmp(line, "tune:", 5) == 0);
    const char *next = line + 5;
    for (unsigned i = 0; i < count; ++i) {
        char *end;
        channels[i] = strtof(next, &end);
        assert(end != next && *end == (i + 1 == count ? '\n' : ','));
        next = end + 1;
    }
    assert(next == line + length);
    ++tuning_frames;
}
static dollybot_protocol_t bridge = {.tuning = capture_tuning};
static unsigned motor_calls;
static uint32_t session = 123;
void board_stop(void) { drive = false; }
void board_drive(const float duty[4], uint32_t until) {
    drive = true;
    ++motor_calls;
    memcpy(last_duty, duty, sizeof last_duty);
    last_deadline = until;
    for (unsigned i = 0; i < 4; ++i)
        assert(fabsf(duty[i]) <= PWM_LIMIT + .00001f);
}
void board_servo(float *pan, float *tilt, bool enable) {
    (void)pan;
    (void)tilt;
    servo = enable;
}
uint32_t board_now(void) { return now; }
uint32_t board_frame_id(void) { return ++frame; }
void board_send(const uint8_t *p, unsigned n) { assert(dollybot_feed_stm32(&bridge, p, n)); }
void board_send_tuning(const uint8_t *p, unsigned n) {
    assert(p[3] == DOLLY_TUNING_TYPE && u32(p + 8) == 0);
    assert(n == tuning_payload_size(p[12]) + 14);
    assert(dollybot_feed_stm32(&bridge, p, 7));
    assert(dollybot_feed_stm32(&bridge, p + 7, n - 7));
}
static void forward(const uint8_t *p, size_t n, uint8_t type, bool fresh) {
    (void)type;
    (void)fresh;
    for (size_t i = 0; i < n; ++i)
        wire_feed(&uart, p[i], vehicle_frame);
}
static void select_tuning(uint8_t mode) {
    uint8_t out[DOLLY_TUNING_SELECT_FRAME_SIZE];
    size_t n = dollybot_encode_tuning_selection(out, mode);
    assert(n == sizeof(out));
    forward(out, n, DOLLY_TUNING_SELECT, false);
}
static void drain(void) {
    uint8_t out[48];
    while (dollybot_next_frame(&bridge, out)) {
        if (out[3] == ACK)
            memcpy(last_ack, out + 12, 6);
        else if (out[3] == STATUS)
            memcpy(last_status, out + 12, 34);
        else if (out[3] == POWER_STATUS) {
            assert(u16(out + 6) == POWER_STATUS_SIZE);
            memcpy(last_power, out + 12, sizeof last_power);
        }
    }
}
static void request(uint8_t type, const uint8_t *data, unsigned n) {
    uint8_t out[270];
    size_t size = wire_encode(out, type, ++seq, session, data, n);
    memset(last_ack, 0xff, 6);
    assert(dollybot_feed(&bridge, out, 4, forward));
    assert(dollybot_feed(&bridge, out + 4, size - 4, forward));
    drain();
}
static void sample(Sensors s, unsigned elapsed) {
    now += elapsed;
    vehicle_tick(s, elapsed);
    drain();
}
static void tick_with(Sensors s, unsigned steps) {
    for (unsigned i = 0; i < steps; ++i)
        sample(s, 5);
}
static void tick(unsigned steps) { tick_with(nominal_power, steps); }
static void ack(uint8_t type, uint8_t result) {
    assert(last_ack[0] == type && last_ack[1] == result);
}
static void make_point(uint8_t *p, uint32_t time, uint32_t id, int x) {
    memset(p, 0, 22);
    put32(p, time);
    put32(p + 4, id);
    put32(p + 8, (uint32_t)x);
}
static void test_storage(void) {
    memset(flash, 0xff, sizeof flash);
    store_init();
    assert(store_begin(1, 0, 1, 3601));
    assert(store_chunk(0, (const uint8_t *)"A", 1));
    uint8_t point[22];
    for (unsigned i = 0; i <= 3600; ++i) {
        make_point(point, i * 50, 7, (int)i);
        assert(store_chunk(1 + 22 * i, point, 22));
    }
    assert(store_commit());
    store_init();
    assert(store_count() == 3601);
    assert(store_read(3600).time == 180000);
    for (int fail = 0; fail < 3; ++fail) {
        writes_before_failure = fail;
        assert(store_begin(1, 0, 1, 1));
        assert(store_chunk(0, (const uint8_t *)"B", 1));
        make_point(point, 20, 5, -42);
        assert(store_chunk(1, point, 22));
        assert(!store_commit());
        store_init();
        assert(store_count() == 3601 && store_read(3000).pose.x == 3000);
    }
    writes_before_failure = -1;
}
static void test_motor_polarity(void) {
    Geometry mirrored = geometry;
    mirrored.motor_sign[0] = mirrored.motor_sign[2] = -1;
    for (int direction = -1; direction <= 1; direction += 2) {
        Chassis c = {0};
        float duty[4];
        wheel_control(&c, &mirrored, (Twist){.forward = 100.0f * direction}, .005f, duty);
        assert(duty[0] * direction < 0 && duty[1] * direction > 0);
        assert(duty[2] * direction < 0 && duty[3] * direction > 0);
        for (unsigned i = 0; i < 4; ++i)
            assert(c.setpoint[i] * direction > 0);
    }
}
static void test_kinematics(void) {
    Chassis c = {0};
    estimate(&c, &geometry, (int16_t[]){1, 1, 1, 1}, 0, .005f);
    assert(c.pose.y == 1 && c.pose.x == 0);
    estimate(&c, &geometry, (int16_t[]){1, -1, -1, 1}, 0, .005f);
    assert(c.pose.x == 1);
    c.pose.yaw = 90;
    estimate(&c, &geometry, (int16_t[]){1, 1, 1, 1}, 0, .005f);
    assert(fabsf(c.pose.x - 2) < .0001f);
    estimate(&c, &geometry, (int16_t[]){2, -2, 2, -2}, 20, .005f);
    assert(fabsf(c.pose.yaw - 90.1f) < .001f);
    assert(angle_delta(-179, 179) == 2);

    Geometry calibrated = geometry;
    calibrated.odometry_scale = 0.035f;
    Chassis mixed = {0};
    const int16_t counts[4] = {2000, -400, 100, 1300};
    estimate(&mixed, &calibrated, counts, 0, .005f);
    /* Reference: per-wheel millimetres, followed by the mecanum average. */
    float wheel_mm[4];
    for (unsigned i = 0; i < 4; ++i) {
        wheel_mm[i] = counts[i] * (4.0f * calibrated.odometry_scale);
        assert(fabsf(mixed.wheel_speed[i] - .25f * wheel_mm[i] / .005f) < .01f);
    }
    assert(fabsf(mixed.pose.y - (wheel_mm[0] + wheel_mm[1] + wheel_mm[2] + wheel_mm[3]) / 4) <
           .001f);
    assert(fabsf(mixed.pose.x - (wheel_mm[0] - wheel_mm[1] - wheel_mm[2] + wheel_mm[3]) / 4) <
           .001f);
}
static Sample route(unsigned i) {
    return (Sample){.time = i * 100, .frame = 1, .pose = {.x = i * 5.0f, .pan = i * 10.0f}};
}
static void test_player(void) {
    Chassis c = {0};
    Player player;
    float pan = 0, tilt = 0;
    player_start(&player, 2, 0);
    unsigned returns = 0;
    Phase previous = IDLE;
    for (unsigned i = 0; i < 8000 && player.phase != COMPLETE; ++i) {
        if (previous != RETURNING && player.phase == RETURNING)
            ++returns;
        previous = player.phase;
        Twist v = player_tick(&player, &c, 5, 3, route, &pan, &tilt);
        assert(player.phase != TRACK_FAULT);
        c.pose.x += v.right * .005f;
        c.pose.y += v.forward * .005f;
        c.pose.yaw += v.turn * .005f;
    }
    assert(player.phase == COMPLETE && returns == 2 && pan == 20);
    c.pose.x = 200;
    player_start(&player, 1, 0);
    for (unsigned i = 0; i < 1000 && player.phase != TRACK_FAULT; ++i)
        player_tick(&player, &c, 5, 3, route, &pan, &tilt);
    assert(player.phase == TRACK_FAULT);
}
static void test_transport(void) {
    vehicle_init();
    last_status[23] = 0xff;
    request(HELLO, NULL, 0);
    assert(last_status[23] == 0xff);
    tick(500);
    request(PING, NULL, 0);
    tick(GYRO_ZERO_MS / 5 - 501);
    request(CALIBRATE, NULL, 0);
    ack(CALIBRATE, 1);
    tick(1);
    request(CALIBRATE, NULL, 0);
    ack(CALIBRATE, 0);
    uint32_t id = u32(last_ack + 2);
    request(CAPABILITIES, NULL, 0);
    ack(CAPABILITIES, 0);
    assert(u32(last_ack + 2) & 1);
    uint8_t begin[10] = {1, 0}, data[49] = {0}, play[6] = {0};
    put32(begin + 2, 1);
    put32(begin + 6, 2);
    request(UPLOAD_BEGIN, begin, 10);
    ack(UPLOAD_BEGIN, 0);
    data[4] = 'A';
    make_point(data + 5, 1000, id, 10);
    make_point(data + 27, 1100, id, 20);
    request(UPLOAD_DATA, data, sizeof data);
    ack(UPLOAD_DATA, 0);
    --seq;
    request(UPLOAD_DATA, data, sizeof data);
    ack(UPLOAD_DATA, 0);
    request(COMMIT, NULL, 0);
    ack(COMMIT, 0);
    assert(u32(last_ack + 2) == 2 && motor_calls == 0);
    --seq;
    request(COMMIT, NULL, 0);
    ack(COMMIT, 0);
    put32(play, id);
    play[4] = 1;
    request(START, play, 6);
    ack(START, 0);
    uint8_t token[4];
    put32(token, u32(last_ack + 2));
    select_tuning(TUNE_ANGLE);
    tick(50);
    assert(captured_mode == TUNE_ANGLE && channels[TUNE_DATA + 3] == PLAYING);
    assert(drive);
    unsigned flags = (unsigned)channels[TUNE_FLAGS];
    assert((flags & TUNE_REPLAY_YAW_ACTIVE) && (flags & TUNE_DRIVE_AUTHORIZED));
    request(LEASE, token, 4);
    uint32_t end = now + 500;
    tick(60);
    request(PING, NULL, 0);
    select_tuning(TUNE_ANGLE);
    assert(last_deadline == end);
    tick(40);
    assert(now == end && !drive);
    request(LEASE, token, 4);
    tick(1);
    assert(!drive);
    request(START, play, 6);
    ack(START, 0);
    tick(1);
    assert(drive);
    request(STOP, NULL, 0);
    ack(STOP, 0);
    tick(1);
    assert(!drive);
    request(START, play, 6);
    ack(START, 0);
    tick(1);
    ++session;
    request(HELLO, NULL, 0);
    assert(!drive);
    uint8_t teach[5] = {3};
    put32(teach + 1, id);
    request(TEACH_BEGIN, teach, 5);
    ack(TEACH_BEGIN, 0);
    uint8_t teachid[4];
    put32(teachid, u32(last_ack + 2));
    tick(20);
    assert(!drive && last_status[22] == 3);
    request(TEACH_END, teachid, 4);
    ack(TEACH_END, 0);
    assert(u32(last_ack + 2) >= 3);
}
static uint32_t connect_calibrated(void) {
    ++session;
    request(HELLO, NULL, 0);
    tick(500);
    request(PING, NULL, 0);
    tick(500);
    request(CALIBRATE, NULL, 0);
    ack(CALIBRATE, 0);
    return u32(last_ack + 2);
}

static void test_power_protection(void) {
    uint8_t motion[6] = {0};
    put16(motion + 2, 100);
    const uint8_t center[4] = {0};
    vehicle_init();
    connect_calibrated();
    assert(u16(last_power) == 12000 && last_power[8] == 80 && last_power[9] == 0);

    request(MOTION, motion, sizeof motion);
    request(GIMBAL, center, sizeof center);
    Sensors overloaded = nominal_power;
    overloaded.motor_a = MOTOR_OVERCURRENT_A;
    overloaded.gimbal_a = 1.25f;
    tick_with(overloaded, MOTOR_OVERCURRENT_MS / 5 - 1);
    assert(drive && servo && last_power[9] == 0);
    tick(1);
    /* Keep sampling through acceptable control-loop jitter. */
    for (unsigned i = 0; i < 6; ++i)
        sample(overloaded, 15);
    sample(overloaded, 5);
    assert(drive && servo);
    unsigned calls = motor_calls;
    tick_with(overloaded, 1);
    assert(!drive && !servo && motor_calls == calls);
    assert(last_power[9] == POWER_MOTOR_TRIP && u32(last_power + 2) == 8000 &&
           u16(last_power + 6) == 1250);

    request(STOP, NULL, 0);
    request(PING, NULL, 0);
    ++session;
    request(HELLO, NULL, 0);
    tick(1);
    request(MOTION, motion, sizeof motion);
    request(GIMBAL, center, sizeof center);
    tick(1);
    assert(last_power[9] == POWER_MOTOR_TRIP && !drive && !servo);

    vehicle_init();
    uint32_t id = connect_calibrated();
    uint8_t play[6] = {0};
    put32(play, id);
    play[4] = play[5] = 1;
    request(START, play, sizeof play);
    ack(START, 0);
    uint8_t lease[4];
    put32(lease, u32(last_ack + 2));
    overloaded = nominal_power;
    overloaded.gimbal_a = GIMBAL_OVERCURRENT_A;
    tick_with(overloaded, 50);
    request(LEASE, lease, sizeof lease);
    tick_with(overloaded, GIMBAL_OVERCURRENT_MS / 5 - 51);
    assert(drive && servo && last_power[9] == 0);
    calls = motor_calls;
    tick_with(overloaded, 1);
    assert(!drive && !servo && motor_calls == calls && last_power[9] == POWER_GIMBAL_TRIP);
    request(LEASE, lease, sizeof lease);
    tick(10);
    assert(last_status[23] >> 5 == TRACK_FAULT && (last_status[23] & 16));
    request(MOTION, motion, sizeof motion);
    request(GIMBAL, center, sizeof center);
    tick(1);
    assert(!drive && !servo);

    vehicle_init();
    connect_calibrated();
    request(MOTION, motion, sizeof motion);
    request(GIMBAL, center, sizeof center);
    tick(1);
    assert(drive && servo);
    Sensors invalid = nominal_power;
    invalid.power_valid = false;
    sample(invalid, 5);
    assert(!drive && !servo && last_power[9] == POWER_ADC_FAULT);
    assert(u16(last_power) == UINT16_MAX && u32(last_power + 2) == UINT32_MAX &&
           u16(last_power + 6) == UINT16_MAX && last_power[8] == UINT8_MAX);
    tick(40);
    request(MOTION, motion, sizeof motion);
    tick(1);
    assert(!drive && last_power[9] == POWER_ADC_FAULT && u16(last_power) == 12000);

    vehicle_init();
    ++session;
    request(HELLO, NULL, 0);
    Sensors low = nominal_power;
    low.battery_v = 9.4f;
    sample(low, 5);
    assert(u16(last_power) == 9400 && last_power[8] == 0 && last_power[9] == POWER_BATTERY_RANGE);
    tick(40);
    assert(last_power[9] == 0);
}

static void test_vofa_commands(void) {
    vofa_command_t command = {0};
    uint8_t mode = TUNE_OFF;
    const uint8_t input[] = "SPEEDtooLong\nANGLE\r\nRATE\nODOM\nSPEED\nOFF\n";
    const uint8_t expected[] = {TUNE_ANGLE, TUNE_RATE, TUNE_ODOM, TUNE_SPEED, TUNE_OFF};
    unsigned received = 0;
    for (unsigned i = 0; i < sizeof(input) - 1; ++i) {
        if (vofa_command_byte(&command, input[i], &mode)) {
            assert(received < sizeof(expected) && mode == expected[received++]);
        }
    }
    assert(received == sizeof(expected));
}

static void test_vofa_tuning(void) {
    vehicle_init();
    bridge.session = 0;
    Sensors s = nominal_power;
    s.encoder_total[0] = 100;
    s.encoder_total[1] = -200;
    s.encoder_total[2] = 300;
    s.encoder_total[3] = 400;
    s.clockwise_dps = -12.5f;
    unsigned before = tuning_frames;
    tick_with(s, 10);
    assert(tuning_frames == before && bridge.reply_count == 0);
    select_tuning(TUNE_ODOM);
    tick_with(s, 1);
    assert(captured_mode == TUNE_ODOM && tuning_frames == before + 1 && bridge.reply_count == 0);
    assert(channels[TUNE_DATA + 1] == -200 && channels[TUNE_DATA + 4] == 600);
    assert(channels[TUNE_DATA + 7] == geometry.odometry_scale);
    tick_with(s, 3);
    assert(tuning_frames == before + 1);
    tick_with(s, 1);
    assert(tuning_frames == before + 2 && channels[TUNE_TIME] == (float)now);

    uint8_t packet[TUNE_MAX_PAYLOAD + 14];
    uint8_t payload[TUNE_MAX_PAYLOAD] = {TUNE_RATE};
    unsigned len = tuning_payload_size(TUNE_RATE);
    unsigned length = (unsigned)wire_encode(packet, DOLLY_TUNING_TYPE, 1, 55, payload, len);
    assert(dollybot_feed_stm32(&bridge, packet, length));
    length = (unsigned)wire_encode(packet, DOLLY_TUNING_TYPE, 2, 0, payload, len - 4);
    assert(dollybot_feed_stm32(&bridge, packet, length));
    length = (unsigned)wire_encode(packet, DOLLY_TUNING_TYPE, 3, 0, payload, len);
    packet[length - 1] ^= 1;
    assert(dollybot_feed_stm32(&bridge, packet, length));
    assert(tuning_frames == before + 2 && bridge.reply_count == 0);
    char small[6];
    assert(vofa_format(small, sizeof small, payload, len) == 0);
    put32(payload + 1, 0x7f800000);
    char line[VOFA_LINE_CAPACITY];
    assert(vofa_format(line, sizeof line, payload, len) == 0);

    connect_calibrated();
    uint8_t motion[6] = {0};
    put16(motion + 2, 250);
    put16(motion + 4, 300);
    request(MOTION, motion, sizeof motion);
    select_tuning(TUNE_RATE);
    s.counts[0] = 1;
    tick_with(s, 4);
    assert(captured_mode == TUNE_RATE && drive && ((unsigned)channels[TUNE_FLAGS] & TUNE_DRIVE_AUTHORIZED));
    assert(!((unsigned)channels[TUNE_FLAGS] & TUNE_REPLAY_YAW_ACTIVE));
    assert(fabsf(channels[TUNE_DATA] - 27) < .0001f && channels[TUNE_DATA + 1] == -12.5f);
    assert(channels[TUNE_DATA + 2] > 0);

    uint8_t forged = TUNE_ANGLE;
    request(DOLLY_TUNING_SELECT, &forged, 1);
    tick_with(s, 4);
    assert(captured_mode == TUNE_RATE);

    before = tuning_frames;
    select_tuning(TUNE_SPEED);
    tick_with(s, 1);
    assert(captured_mode == TUNE_SPEED && tuning_frames == before + 1);
    assert(channels[TUNE_DATA] > 0 && channels[TUNE_DATA + 4] > 0 && channels[TUNE_DATA + 8] != 0);
    request(STOP, NULL, 0);
    tick(4);
    assert(!drive && channels[TUNE_DATA] == 0 && channels[TUNE_DATA + 8] == 0);
    select_tuning(TUNE_OFF);
    before = tuning_frames;
    tick(8);
    assert(tuning_frames == before);

    select_tuning(TUNE_ODOM);
    tick(1);
    assert(tuning_frames > before);
    tick(TUNE_SELECTION_MS / 5);
    before = tuning_frames;
    tick(8);
    assert(tuning_frames == before);
}

static uint16_t trial_seq;
static void act(uint8_t code) {
    uint8_t packet[DOLLY_TUNING_SELECT_FRAME_SIZE];
    size_t length = dollybot_encode_test_action(packet, code, ++trial_seq);
    assert(length == sizeof packet && packet[3] == DOLLY_TUNING_ACTION);
    forward(packet, length, DOLLY_TUNING_ACTION, false);
}
static void measured_rest(Sensors s, unsigned steps) {
    while (steps--) {
        if (!(steps % 50)) select_tuning(TUNE_ODOM);
        sample(s, 5);
        assert(!drive);
    }
}
static void test_tuning_sequences(void) {
    vofa_command_t parser = {0};
    const char *names = "GO!\nGO \nZERO\nMAIN\nSTOP\nLF\nRF\nLR\nRR\nALL\nTURN\nYAW\nSTEPX\r\nSTEPY\nGO\nBACK\n";
    uint8_t code, expected = TEST_ZERO;
    for (; *names; ++names)
        if (vofa_command_byte(&parser, (uint8_t)*names, &code)) assert(code == expected++);
    assert(expected == TEST_BACK + 1);
    vehicle_init();
    bridge.session = 0;
    tick(80);
    act(TEST_TURN);
    act(TEST_GO);
    tick(4);
    assert(!drive);
    for (unsigned i = 0; i <= 4; ++i) {
        act(TEST_LF + i);
        tick(4);
        assert(!drive && captured_mode == TUNE_SPEED && ((unsigned)channels[1] & TUNE_READY));
        act(TEST_GO);
        tick(4);
        assert(drive);
        for (unsigned j = 0; j < 4; ++j) {
            assert((last_duty[j] > 0) == (i == j || i == 4));
            assert((channels[2 + j] > 0) == (i == j || i == 4));
        }
        uint32_t end = last_deadline;
        if (i == 0) {
            --trial_seq;
            act(TEST_GO); /* replaying one frame cannot extend the deadline */
            select_tuning(TUNE_SPEED);
            tick(96);
            assert(!drive && now == end);
            act(TEST_GO);
            tick(4);
            assert(!drive);
        } else if (i == 4) {
            for (unsigned k = 1; k <= TEST_WHEEL_MS / 100; ++k) {
                tick(16);
                select_tuning(TUNE_SPEED);
                act(TEST_GO);
                if (k < TEST_WHEEL_MS / 100) assert(drive);
                tick(4);
            }
            assert(!drive); /* cyclic GO cannot restart */
        } else {
            act(TEST_STOP);
            assert(!drive);
        }
        tick(110);
    }
    Sensors rest = nominal_power;
    rest.clockwise_dps = .75f;
    act(TEST_ZERO);
    measured_rest(rest, 990);
    Sensors moved = rest;
    moved.counts[1] = 1;
    sample(moved, 5);
    measured_rest(rest, 999);
    assert(!((unsigned)channels[1] & TUNE_CALIBRATED));
    assert(!drive && channels[10] < 5000);
    measured_rest(rest, 5);
    assert(((unsigned)channels[1] & TUNE_CALIBRATED) && channels[10] >= 5000);
    assert(channels[11] == .75f && channels[12] == 0);
    act(TEST_TURN);
    act(TEST_BACK);
    tick_with(rest, 4);
    assert(drive && captured_mode == TUNE_RATE && channels[2] == -TEST_RATE_DPS);
    assert(last_duty[0] < 0 && last_duty[1] > 0);
    select_tuning(TUNE_ANGLE);
    assert(!drive);
    tick_with(rest, 110);
    act(TEST_YAW);
    act(TEST_GO);
    tick_with(rest, 4);
    assert(drive && captured_mode == TUNE_ANGLE && channels[2] == TEST_ANGLE_DEG);
    assert(channels[3] == 0 && channels[4] == TEST_ANGLE_DEG);
    assert(channels[5] == fminf(TEST_TURN_LIMIT, TEST_ANGLE_DEG * YAW_KP));
    act(TEST_STOP);
    for (unsigned i = 0; i < 2; ++i) {
        tick_with(rest, 110);
        act(i ? TEST_Y : TEST_X);
        act(TEST_GO);
        tick_with(rest, 4);
        assert(drive && captured_mode == (i ? TUNE_Y : TUNE_X));
        assert(channels[2] == (i ? TEST_Y_U : TEST_X_U) && channels[3] == 0);
        assert(last_duty[0] > 0 && (last_duty[1] > 0) == (i == 1));
        moved = rest;
        moved.counts[0] = moved.counts[3] = 1;
        moved.counts[1] = moved.counts[2] = i ? 1 : -1;
        tick_with(rest, 1); /* align with 20 ms telemetry before injecting four samples */
        tick_with(moved, 4);
        assert(channels[3] == 4 && channels[4] == channels[2] - 4 && channels[6] == 0);
        assert(channels[10] > 0 &&
               fabsf(channels[11] + (i ? POSITION_Y_KD : POSITION_X_KD) * channels[10]) < .0001f);
        if (!i) act(TEST_STOP);
    }
    ++session;
    request(HELLO, NULL, 0);
    assert(!drive);
    tick(80);
    act(TEST_ALL);
    act(TEST_GO);
    tick(4);
    assert(!drive && ((unsigned)channels[1] & TUNE_APP));
    assert(!((unsigned)channels[1] & (TUNE_ACTIVE | TUNE_CALIBRATED)));
    vehicle_link_lost();
    act(TEST_ALL);
    act(TEST_GO);
    tick(4);
    assert(drive);
    sample((Sensors){0}, 5);
    assert(!drive);
    tick(80);
    act(TEST_GO);
    assert(!drive);
    act(TEST_MAIN);
}
static void test_shared_feedback(void) {
    Chassis c = {.pose = {.x = 3, .y = -1, .yaw = 179}, .vx = 15, .vy = -20};
    Pose p = {.x = 10, .y = 30, .yaw = -179};
    Twist w = pose_feedback(&c, &p);
    printf("PD outputs X=%g Y=%g (Kd %g, %g)\n", w.right, w.forward, POSITION_X_KD, POSITION_Y_KD);
    assert(fabsf(w.right - (POSITION_X_KP * 7 - POSITION_X_KD * 15)) < .0001f);
    assert(fabsf(w.forward - (POSITION_Y_KP * 31 + POSITION_Y_KD * 20)) < .0001f);
    assert(fabsf(w.turn - 2 * YAW_KP) < .0001f);
    Twist b = body_command((Twist){25, 0, 0}, 90, 100, 45);
    assert(fabsf(b.right) < .001f && fabsf(b.forward - 25) < .001f);
}
static uint16_t panel_seq;
static void panel(uint8_t cmd, uint8_t profile, uint8_t field) {
    uint8_t frame[17], p[3] = {cmd, profile, field};
    size_t n = wire_encode(frame, DOLLY_DECK_REQUEST, ++panel_seq, DECK_SESSION, p, 3);
    static Decoder dec;
    for (size_t i = 0; i < n; ++i) wire_feed(&dec, frame[i], vehicle_deck_frame);
}
static void test_panel(void) {
    vehicle_init();
    tick(100);
    select_tuning(TUNE_ODOM);
    panel(TUNE_SPEED, TEST_RF, 0);
    tick(5);
    assert(panel_samples && captured_mode == TUNE_ODOM && panel_data[0] == TUNE_SPEED);
    unsigned n = tuning_payload_size(TUNE_SPEED);
    assert(panel_data[n] == TEST_RF && panel_data[n+1] == TUNE_ODOM);
    assert(u16(panel_data+n+6) == 12000);
    float kp = loop_gain(TEST_RF, 0);
    panel(DECK_PLUS, TEST_RF, 0);
    --panel_seq;
    panel(DECK_PLUS, TEST_RF, 0);
    assert(fabsf(loop_gain(TEST_RF, 0) - kp - .00005f) < .000001f);
    panel(TEST_RF, TEST_RF, 0);
    act(TEST_GO);
    assert(!drive);
    panel(TEST_GO, TEST_RF, 0);
    tick(4);
    assert(drive && last_duty[1] > 0 && last_duty[3] == 0);
    select_tuning(TUNE_X); /* the parallel VOFA+ view cannot cancel or renew a panel run */
    panel(DECK_PLUS, TEST_RF, 0);
    assert(drive && fabsf(loop_gain(TEST_RF, 0) - kp - .00005f) < .000001f);
    tick(96);
    assert(!drive);
    panel(TEST_GO, TEST_RF, 0);
    tick(1);
    assert(!drive);
    panel(DECK_MINUS, TEST_RF, 0);
    assert(fabsf(loop_gain(TEST_RF, 0) - kp) < .000001f);
    panel(TUNE_OFF, 0, 0);
    panel(TUNE_X, TEST_X, 0);
    panel(DECK_PLUS, TEST_X, 1);
    assert(fabsf(loop_gain(TEST_X, 1) - POSITION_X_KD - .05f) < .0001f);
    assert(loop_gain(TEST_Y, 1) == POSITION_Y_KD);
    panel(TUNE_OFF, 0, 0);
    Chassis c = {.vx=10};
    assert(fabsf(pose_feedback(&c, &(Pose){0}).right + 10 * (POSITION_X_KD + .05f)) < .001f);
    panel(TUNE_X, TEST_X, 0);
    panel(DECK_MINUS, TEST_X, 1);
    panel(TUNE_SPEED, TEST_LF, 0);
    panel(TEST_LF, TEST_LF, 0);
    panel(TEST_GO, TEST_LF, 0);
    tick(1);
    assert(drive);
    vehicle_deck_lost();
    assert(!drive);
    ++session;
    request(HELLO, NULL, 0);
    tick(80);
    panel(TUNE_SPEED, TEST_RF, 0);
    panel(DECK_PLUS, TEST_RF, 0);
    panel(TEST_RF, TEST_RF, 0);
    panel(TEST_GO, TEST_RF, 0);
    tick(5);
    assert(!drive && fabsf(loop_gain(TEST_RF, 0) - kp) < .000001f);
    puts("PASS: UART4 panel, independent data groups, live gains, locks and expiry");
}
#ifdef TEST_WITH_PARAMDECK
static void panel_pump(unsigned steps) {
    while (steps--) {
        tick(1);
        PdCar_Service();
        PdCarPage.update(now);
    }
}
static void test_panel_loopback(void) {
    vehicle_init();
    assert(PdCar_Init());
    panel_loop = true;
    PdCarPage.enter();
    panel_pump(100);
    PdCarPage.handle_input(PD_INPUT_CONFIRM); /* ZERO */
    panel_pump(1040);
    PdCarPage.handle_input(PD_INPUT_ENCODER_CW); /* LF */
    panel_pump(50);
    float kp = loop_gain(TEST_LF, 0);
    PdCarPage.handle_input(PD_INPUT_CONFIRM);
    PdCarPage.handle_input(PD_INPUT_ENCODER_CW);
    assert(!drive && loop_gain(TEST_LF, 0) > kp);
    PdCarPage.handle_input(PD_INPUT_ENCODER_CCW);
    PdCarPage.handle_input(PD_INPUT_BACK);
    knob_held = true;
    PdCarPage.handle_input(PD_INPUT_CONFIRM);
    panel_pump(45);
    assert(!drive);
    panel_pump(90);
    assert(drive && last_duty[0] > 0 && last_duty[1] == 0);
    knob_held = false;
    panel_pump(3);
    assert(!drive);
    panel_pump(130);
    PdCarPage.handle_input(PD_INPUT_LEFT);
    knob_held = true;
    PdCarPage.handle_input(PD_INPUT_CONFIRM);
    panel_pump(130);
    assert(drive && last_duty[0] < 0);
    panel_loop = false; /* simulate a broken return wire */
    panel_pump(85);
    assert(!drive);
    PdCarPage.leave();
    puts("PASS: ParamDeck USART2 mock round trip, edit, hold, reverse, release and RX loss");
}
#endif
int main(void) {
    test_storage();
    test_motor_polarity();
    test_kinematics();
    test_player();
    test_transport();
    test_power_protection();
    test_vofa_commands();
    test_vofa_tuning();
    test_tuning_sequences();
    test_shared_feedback();
    test_panel();
#ifdef TEST_WITH_PARAMDECK
    test_panel_loopback();
#endif
    puts("PASS: four wheel masks, 5 s stationary bias, rate/yaw/XY, GO expiry, App takeover");
    puts("PASS: odometry, replay, 180 s storage, power loss, SPP/UART, retries, stop, lease and "
         "teaching, power protection and VOFA+ telemetry");
    return 0;
}

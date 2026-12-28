/* USART2/CH1 controls the real vehicle. USART3/CH2 remains the separate simulator. */
#include "paramdeck_car.h"
#include "paramdeck.h"
#include "paramdeck_board_port.h"
#include "dollybot_parser.h"
#include "tuning_wire.h"
#include "usart.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static const uint8_t profiles[] = {
    TEST_ZERO, TEST_LF, TEST_RF, TEST_LR, TEST_RR, TEST_ALL, TEST_TURN, TEST_YAW, TEST_X, TEST_Y
};
static const char *const names[] = {"ZERO", "LF", "RF", "LR", "RR", "ALL", "TURN", "YAW", "STEPX", "STEPY"};
static const char *const groups[] = {"OFF", "SPEED", "RATE", "ANGLE", "ODOM", "X", "Y"};

static DollyBotParser parser;
static uint8_t byte, tx[17];
static volatile uint8_t rx[256], head, tail;
static volatile bool lost;
static uint16_t seq;
static uint32_t lastSelect, lastRx, lastDraw, lastGo, pressed;
static unsigned item, edit;
static bool active, fresh, reverse, holding, sentGo, stopPending, offPending;
static struct {
    float ch[TUNE_MAX_CHANNELS];
    unsigned flags, mv, gains[3];
    uint32_t espPackets;
    uint8_t group;
} car;

static uint16_t word(const uint8_t *p) { return p[0] | ((uint16_t)p[1] << 8); }
static bool live(uint32_t now) { return fresh && now - lastRx < 320; }
static unsigned fields(void) {
    uint8_t p = profiles[item];
    if (p == TEST_ZERO || p == TEST_ALL) return 0;
    return p <= TEST_RR ? 3 : p == TEST_YAW ? 1 : 2;
}
static bool locked(void) {
    return (car.flags & TUNE_APP) ||
           ((car.flags & TUNE_ACTIVE) && !(car.flags & TUNE_DECK_OWNER));
}
static bool sendCommand(uint8_t cmd) {
    if (huart2.gState != HAL_UART_STATE_READY) return false;
    uint8_t payload[3] = {cmd, profiles[item], edit ? (uint8_t)(edit - 1) : 0};
    size_t n = DollyBotFrame_Encode(DOLLY_DECK_REQUEST, ++seq, DECK_SESSION,
                                    payload, sizeof payload, tx, sizeof tx);
    return n == sizeof tx && HAL_UART_Transmit_IT(&huart2, tx, (uint16_t)n) == HAL_OK;
}
static void stop(void) {
    holding = sentGo = false;
    stopPending = true;
}
static void received(const DollyBotFrame *f, void *context) {
    (void)context;
    uint8_t group = test_group(profiles[item]);
    unsigned n = tuning_payload_size(group);
    if (f->session != DECK_SESSION || f->type != DOLLY_DECK_SAMPLE ||
        f->payload_length != n + 14 || f->payload[0] != group || f->payload[n] != profiles[item])
        return;
    const uint8_t *extra = f->payload + n;
    if (extra[1] > TUNE_LAST) return;
    for (unsigned i = 0; i < tuning_channel_count(group); ++i) {
        float v;
        memcpy(&v, f->payload + 1 + i * 4, 4);
        if (!isfinite(v)) return;
        car.ch[i] = v;
    }
    car.flags = (unsigned)car.ch[TUNE_FLAGS];
    car.group = extra[1];
    memcpy(&car.espPackets, extra + 2, 4);
    car.mv = word(extra + 6);
    for (unsigned i = 0; i < 3; ++i) car.gains[i] = word(extra + 8 + i * 2);
    lastRx = HAL_GetTick();
    fresh = true;
}
bool PdCar_Init(void) {
    HAL_NVIC_SetPriority(USART2_IRQn, 5, 0);
    __HAL_UART_CLEAR_OREFLAG(&huart2);
    if (HAL_UART_Receive_IT(&huart2, &byte, 1) != HAL_OK) return false;
    HAL_NVIC_EnableIRQ(USART2_IRQn);
    return true;
}
void PdCar_Rx(bool error) {
    uint8_t next = (uint8_t)(head + 1);
    if (error || next == tail) lost = true;
    else { rx[head] = byte; head = next; }
    if (huart2.RxState == HAL_UART_STATE_READY &&
        HAL_UART_Receive_IT(&huart2, &byte, 1) != HAL_OK) lost = true;
}
void PdCar_Service(void) {
    if (lost || !active) {
        tail = head;
        DollyBotParser_DiscardPartial(&parser);
        if (lost && active) { fresh = false; stop(); }
        lost = false;
        if (huart2.RxState == HAL_UART_STATE_READY)
            (void)HAL_UART_Receive_IT(&huart2, &byte, 1);
    }
    for (unsigned i = 0; i < 128 && active && tail != head; ++i) {
        uint8_t b = rx[tail++];
        DollyBotParser_FeedByte(&parser, b, received, NULL);
    }
    if (offPending && sendCommand(TUNE_OFF)) offPending = stopPending = false;
    else if (stopPending && sendCommand(TEST_STOP)) stopPending = false;
}
static void enter(void) {
    item = edit = 0;
    reverse = fresh = holding = sentGo = false;
    active = true;
    lastSelect = HAL_GetTick() - 300;
}
static void leave(void) {
    active = holding = fresh = false;
    offPending = true;
    PdCar_Service();
}
static bool input(PdInput key) {
    uint32_t now = HAL_GetTick();
    if (key == PD_INPUT_BACK) {
        stop();
        if (!edit) return false;
        edit = 0;
        return true;
    }
    if (holding) { stop(); return true; }
    bool ok = live(now) && !locked() && !(car.flags & TUNE_DRIVE_AUTHORIZED);
    if (key == PD_INPUT_CONFIRM) {
        if (!ok) return true;
        if (profiles[item] == TEST_ZERO) {
            (void)sendCommand(TEST_ZERO);
        } else if (!PdBoardPort_KnobHeld() || edit) {
            edit = (edit + 1) % (fields() + 1);
        } else {
            holding = true;
            pressed = now;
            sentGo = false;
        }
        return true;
    }
    if (key == PD_INPUT_LEFT || key == PD_INPUT_RIGHT) {
        reverse = key == PD_INPUT_LEFT;
        return true;
    }
    bool plus = key == PD_INPUT_DOWN || key == PD_INPUT_ENCODER_CW;
    if (!plus && key != PD_INPUT_UP && key != PD_INPUT_ENCODER_CCW) return true;
    if (edit) {
        if (ok) (void)sendCommand(plus ? DECK_PLUS : DECK_MINUS);
    } else {
        unsigned count = sizeof(profiles) / sizeof(profiles[0]);
        item = (item + (plus ? 1 : count - 1)) % count;
        fresh = false;
        lastSelect = now - 300;
    }
    return true;
}
static void update(uint32_t now) {
    /* App_Run may have sampled its tick just before a new UART frame. */
    now = HAL_GetTick();
    if (holding) {
        /* A fresh button press is required after every stop. The ordinary OK key
         * cannot generate GO. Never renew from an old screen or a stale sample. */
        if (!live(now) || locked() || !PdBoardPort_KnobHeld()) stop();
        else if (!sentGo && now - pressed >= 300 && now - pressed < 800) {
            if (sendCommand(profiles[item])) {
                sentGo = true;
                lastGo = now;
            }
        } else if (sentGo && now - lastGo >= 90) {
            if ((car.flags & TUNE_DECK_OWNER) &&
                (car.flags & (TUNE_READY | TUNE_DRIVE_AUTHORIZED))) {
                if (sendCommand(reverse ? TEST_BACK : TEST_GO)) lastGo = now;
            } else if (now - lastGo > 300) stop();
        } else if (!sentGo && now - pressed >= 800) stop();
    }
    if (!stopPending && !offPending && now - lastSelect >= 200 &&
        sendCommand(test_group(profiles[item]))) lastSelect = now;
    if (now - lastDraw >= 100) {
        lastDraw = now;
        ParamDeck_RequestRedraw();
    }
}
static void row(PdCanvas *c, int y, const char *s, PdColor color) {
    PdCanvas_DrawTextFit(c, 3, y, 122, s, color, 1);
}
static void draw(PdCanvas *c) {
    char b[48];
    uint8_t p = profiles[item];
    PdCanvas_Clear(c, PD_COLOR_DARK);
    snprintf(b, sizeof b, "CAR %s %s", names[item], reverse ? "REV" : "FWD");
    row(c, 5, b, PD_COLOR_WARN);
    if (!live(HAL_GetTick())) {
        row(c, 38, "WAIT CH1 / UART2", PD_COLOR_WARN);
        row(c, 54, "CHECK VTREF + GND", PD_COLOR_WHITE);
        row(c, 140, "BACK TO EXIT", PD_COLOR_TEXT_DIM);
        return;
    }
    const char *state = locked() ? "REMOTE" : car.flags & TUNE_POWER_FAULT ? "POWER!" :
        !(car.flags & TUNE_IMU_VALID) ? "IMU!" : !(car.flags & TUNE_VOLTAGE_OK) ? "BATT!" :
        car.flags & TUNE_DRIVE_AUTHORIZED ? "RUN" : car.flags & TUNE_READY ? "READY" :
        car.flags & TUNE_CALIBRATED ? "CAL OK" : "NO ZERO";
    snprintf(b, sizeof b, "%s  %u mV", state, car.mv);
    row(c, 18, b, PD_COLOR_WHITE);
    snprintf(b, sizeof b, "ESP %lu %s", (unsigned long)car.espPackets, groups[car.group]);
    row(c, 31, b, PD_COLOR_TEXT_DIM);
    if (p == TEST_ZERO) {
        snprintf(b, sizeof b, "Still %ld ms", (long)car.ch[10]);
        row(c, 48, b, PD_COLOR_WHITE);
        snprintf(b, sizeof b, "Bias x100 %ld", (long)(car.ch[11] * 100));
        row(c, 61, b, PD_COLOR_WHITE);
        snprintf(b, sizeof b, "Rate %ld Yaw %ld", (long)car.ch[12], (long)car.ch[13]);
        row(c, 74, b, PD_COLOR_WHITE);
        row(c, 104, "OK: ZERO, STILL 5S", PD_COLOR_WARN);
    } else if (p == TEST_ALL) {
        for (unsigned i = 0; i < 4; ++i) {
            snprintf(b, sizeof b, "%s %ld / %ld", names[i + 1], (long)car.ch[2+i], (long)car.ch[6+i]);
            row(c, 47 + 13 * i, b, PD_COLOR_WHITE);
        }
    } else {
        unsigned i = p <= TEST_RR ? p - TEST_LF : 0;
        snprintf(b, sizeof b, "Ref %ld Act %ld", (long)car.ch[2+i], (long)car.ch[p <= TEST_RR ? 6+i : 3]);
        row(c, 45, b, PD_COLOR_WHITE);
        snprintf(b, sizeof b, "%s %ld", p <= TEST_RR ? "PWM%" : p == TEST_TURN ? "Diff" : "Err",
                 (long)car.ch[p <= TEST_RR ? 10+i : 4]);
        row(c, 57, b, PD_COLOR_WHITE);
        for (unsigned j = 0; j < fields(); ++j) {
            unsigned scale = p <= TEST_RR ? 100000 : 100;
            snprintf(b, sizeof b, "%c%s %u.%0*u", edit == j+1 ? '>' : ' ',
                     !j ? "Kp" : j == 2 ? "Kff" : p >= TEST_X ? "Kd" : "Ki",
                     car.gains[j] / scale, p <= TEST_RR ? 5 : 2, car.gains[j] % scale);
            row(c, 73 + 12*j, b, edit == j+1 ? PD_COLOR_WARN : PD_COLOR_WHITE);
        }
    }
    snprintf(b, sizeof b, "Flags %u", car.flags);
    row(c, 113, b, PD_COLOR_TEXT_DIM);
    row(c, 128, edit ? "TURN:EDIT OK:NEXT" : "TURN:ITEM OK:EDIT", PD_COLOR_WHITE);
    row(c, 143, locked() ? "VIEW ONLY" : edit ? "BACK:END EDIT" :
        p == TEST_ZERO ? "BACK:EXIT" : "HOLD KNOB TO RUN", PD_COLOR_WARN);
}
const PdCustomPage PdCarPage = {
    .enter = enter, .leave = leave, .update = update, .draw = draw, .handle_input = input
};

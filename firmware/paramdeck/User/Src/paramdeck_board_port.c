#include "paramdeck_board_port.h"

#include "gpio.h"
#include "main.h"
#include "paramdeck_port.h"
#include "tim.h"

#define PARAMDECK_BOARD_INPUT_QUEUE_SIZE 32U
#define PARAMDECK_BOARD_KEY_DEBOUNCE_MS 30U
#define PARAMDECK_BOARD_ENCODER_STEP 2
#define ARRAY_COUNT(array) ((uint8_t)(sizeof(array) / sizeof((array)[0])))

static PdInput g_input_queue[PARAMDECK_BOARD_INPUT_QUEUE_SIZE];
static uint8_t g_input_head;
static uint8_t g_input_tail;
static uint8_t g_last_key_raw = 0x07U;
static uint8_t g_stable_key_raw = 0x07U;
static uint32_t g_key_changed_at_ms;
static GPIO_PinState g_last_encoder_sw = GPIO_PIN_SET;
static GPIO_PinState g_stable_encoder_sw = GPIO_PIN_SET;
static uint32_t g_encoder_sw_changed_at_ms;
static int16_t g_encoder_last;
static int32_t g_encoder_pending_steps;

static const PdInput g_key_map[8] = {
    PD_INPUT_CONFIRM,
    PD_INPUT_BACK,
    PD_INPUT_RIGHT,
    PD_INPUT_CONFIRM,
    PD_INPUT_DOWN,
    PD_INPUT_LEFT,
    PD_INPUT_UP,
    PD_INPUT_NONE
};

static uint8_t read_key_raw(void)
{
    uint8_t raw = 0U;

    if (HAL_GPIO_ReadPin(KEY_CODE0_GPIO_Port, KEY_CODE0_Pin) == GPIO_PIN_SET) {
        raw |= 0x04U;
    }
    if (HAL_GPIO_ReadPin(KEY_CODE1_GPIO_Port, KEY_CODE1_Pin) == GPIO_PIN_SET) {
        raw |= 0x02U;
    }
    if (HAL_GPIO_ReadPin(KEY_CODE2_GPIO_Port, KEY_CODE2_Pin) == GPIO_PIN_SET) {
        raw |= 0x01U;
    }

    return raw;
}

void PdBoardPort_SubmitInput(PdInput input)
{
    uint8_t next = (uint8_t)((g_input_head + 1U) % PARAMDECK_BOARD_INPUT_QUEUE_SIZE);

    if (input == PD_INPUT_NONE || next == g_input_tail) {
        return;
    }

    g_input_queue[g_input_head] = input;
    g_input_head = next;
}

void PdBoardPort_Init(void)
{
    g_input_head = 0U;
    g_input_tail = 0U;
    g_last_key_raw = read_key_raw();
    g_stable_key_raw = g_last_key_raw;
    g_key_changed_at_ms = HAL_GetTick();
    g_last_encoder_sw = HAL_GPIO_ReadPin(ENC_SW_GPIO_Port, ENC_SW_Pin);
    g_stable_encoder_sw = g_last_encoder_sw;
    g_encoder_sw_changed_at_ms = g_key_changed_at_ms;
    g_encoder_last = (int16_t)__HAL_TIM_GET_COUNTER(&htim4);
    g_encoder_pending_steps = 0;

    (void)HAL_TIM_Encoder_Start(&htim4, TIM_CHANNEL_ALL);
}

uint32_t PdPort_GetMilliseconds(void)
{
    return HAL_GetTick();
}

static void poll_keys(uint32_t now_ms)
{
    uint8_t raw = read_key_raw();

    if (raw != g_last_key_raw) {
        g_last_key_raw = raw;
        g_key_changed_at_ms = now_ms;
        return;
    }

    if (raw == g_stable_key_raw || (now_ms - g_key_changed_at_ms) < PARAMDECK_BOARD_KEY_DEBOUNCE_MS) {
        return;
    }

    g_stable_key_raw = raw;
    if (raw < ARRAY_COUNT(g_key_map)) {
        PdBoardPort_SubmitInput(g_key_map[raw]);
    }
}

int PdBoardPort_KnobHeld(void)
{
    return g_stable_encoder_sw == GPIO_PIN_RESET &&
           HAL_GPIO_ReadPin(ENC_SW_GPIO_Port, ENC_SW_Pin) == GPIO_PIN_RESET;
}

static void poll_encoder_switch(uint32_t now_ms)
{
    GPIO_PinState state = HAL_GPIO_ReadPin(ENC_SW_GPIO_Port, ENC_SW_Pin);

    if (state != g_last_encoder_sw) {
        g_last_encoder_sw = state;
        g_encoder_sw_changed_at_ms = now_ms;
        return;
    }

    if (state == g_stable_encoder_sw ||
        (now_ms - g_encoder_sw_changed_at_ms) < PARAMDECK_BOARD_KEY_DEBOUNCE_MS) {
        return;
    }

    g_stable_encoder_sw = state;
    if (state == GPIO_PIN_RESET) {
        PdBoardPort_SubmitInput(PD_INPUT_CONFIRM);
    }
}

static void poll_encoder(void)
{
    int16_t current = (int16_t)__HAL_TIM_GET_COUNTER(&htim4);
    int16_t delta = (int16_t)(current - g_encoder_last);
    int16_t steps = (int16_t)(delta / PARAMDECK_BOARD_ENCODER_STEP);

    if (steps != 0) {
        g_encoder_last = (int16_t)(g_encoder_last + (steps * PARAMDECK_BOARD_ENCODER_STEP));
        g_encoder_pending_steps += steps;
    }
}

static bool read_pending_encoder(PdInput *input)
{
    if (g_encoder_pending_steps > 0) {
        --g_encoder_pending_steps;
        *input = PD_INPUT_ENCODER_CW;
        return true;
    }

    if (g_encoder_pending_steps < 0) {
        ++g_encoder_pending_steps;
        *input = PD_INPUT_ENCODER_CCW;
        return true;
    }

    return false;
}

bool PdPort_ReadInput(PdInput *input)
{
    if (input == 0) {
        return false;
    }

    poll_keys(HAL_GetTick());
    poll_encoder_switch(HAL_GetTick());
    poll_encoder();

    if (g_input_head == g_input_tail) {
        return read_pending_encoder(input);
    }

    *input = g_input_queue[g_input_tail];
    g_input_tail = (uint8_t)((g_input_tail + 1U) % PARAMDECK_BOARD_INPUT_QUEUE_SIZE);
    return true;
}

bool PdPort_ShouldQuit(void)
{
    return false;
}

void PdPort_Delay(uint32_t milliseconds)
{
    HAL_Delay(milliseconds);
}

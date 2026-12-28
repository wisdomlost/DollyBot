#include "app.h"

#include "main.h"
#include "paramdeck.h"
#include "paramdeck_board_port.h"
#include "paramdeck_buzzer.h"
#include "paramdeck_dollybot.h"
#include "paramdeck_flash.h"
#include "paramdeck_gyro.h"

#define STATUS_LED_BLINK_MS 500U

static uint16_t g_framebuffer[PARAMDECK_SCREEN_WIDTH * PARAMDECK_SCREEN_HEIGHT];
static uint32_t g_last_status_led_toggle_ms;

static void BlinkStatusLed(uint32_t now_ms)
{
    if ((now_ms - g_last_status_led_toggle_ms) < STATUS_LED_BLINK_MS) {
        return;
    }

    g_last_status_led_toggle_ms = now_ms;
    HAL_GPIO_TogglePin(STATUS_LED_N_GPIO_Port, STATUS_LED_N_Pin);
}

void App_Init(void)
{
    if (!PdDollyBot_Init()) {
        Error_Handler();
    }
    PdBoardPort_Init();
    (void)PdGyro_Init();
    (void)PdFlash_Init();
    PdBuzzer_Init();
    g_last_status_led_toggle_ms = PdPort_GetMilliseconds();
    if (!ParamDeck_Init()) {
        Error_Handler();
    }
}

void App_Run(void)
{
    PdInput input;
    uint32_t now_ms = PdPort_GetMilliseconds();

    BlinkStatusLed(now_ms);
    PdDollyBot_Update();

    while (PdPort_ReadInput(&input)) {
        ParamDeck_HandleInput(input);
    }

    ParamDeck_Update(now_ms);

    if (ParamDeck_NeedsRedraw()) {
        ParamDeck_Render(g_framebuffer);
        if (!PdPort_DisplayPresent(g_framebuffer, PARAMDECK_SCREEN_WIDTH, PARAMDECK_SCREEN_HEIGHT)) {
            Error_Handler();
        }
        ParamDeck_ClearRedraw();
    }

    PdPort_Delay(1U);
}

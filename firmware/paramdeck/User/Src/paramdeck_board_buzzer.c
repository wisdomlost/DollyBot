#include "paramdeck_buzzer.h"

#include "paramdeck_flash.h"
#include "paramdeck_port.h"
#include "tim.h"

#define PARAMDECK_BUZZER_VOLUME_MAX 100U
#define PARAMDECK_BUZZER_MAX_DUTY_PERCENT 50U

/* Settings sector on the SPI NOR flash (second-to-last 4 KB sector; the Flash
   test page scratch sector lives at 0x7FF000). */
#define PARAMDECK_BUZZER_SETTINGS_ADDR 0x7FE000U
#define PARAMDECK_BUZZER_SETTINGS_VERSION 0x01U
#define PARAMDECK_BUZZER_SETTINGS_BYTES 5U

static uint8_t g_volume_percent;
static bool g_beeping;
static uint32_t g_beep_until_ms;

static uint32_t pulse_for_volume(uint8_t percent)
{
    uint32_t period = htim1.Init.Period;

    /* Volume 0..100 maps to PWM duty 0..50%: a passive buzzer is loudest at
       50% duty, and 100% duty is pure DC, which is silent. */
    return ((uint32_t)percent * period * PARAMDECK_BUZZER_MAX_DUTY_PERCENT)
        / (PARAMDECK_BUZZER_VOLUME_MAX * 100U);
}

static void apply_pulse(uint32_t pulse)
{
    __HAL_TIM_SET_COMPARE(&htim1, TIM_CHANNEL_1, pulse);
}

/* Record layout: 'P','D', version, volume, xor checksum over the first 4 bytes. */
static bool load_volume_from_flash(void)
{
    uint8_t blob[PARAMDECK_BUZZER_SETTINGS_BYTES];

    if (!PdFlash_Read(PARAMDECK_BUZZER_SETTINGS_ADDR, blob, (uint32_t)sizeof(blob))) {
        return false;
    }

    if (blob[0] != 'P' || blob[1] != 'D' ||
        blob[2] != PARAMDECK_BUZZER_SETTINGS_VERSION ||
        blob[4] != (uint8_t)(blob[0] ^ blob[1] ^ blob[2] ^ blob[3])) {
        return false;
    }

    PdBuzzer_SetVolume(blob[3]);
    return true;
}

void PdBuzzer_Init(void)
{
    g_volume_percent = 0U;
    g_beeping = false;
    g_beep_until_ms = 0U;
    apply_pulse(0U);
    (void)HAL_TIM_PWM_Start(&htim1, TIM_CHANNEL_1);

    /* Requires PdFlash_Init() to have run first; best-effort, silent on failure. */
    (void)load_volume_from_flash();
}

void PdBuzzer_SetVolume(uint8_t percent)
{
    if (percent > PARAMDECK_BUZZER_VOLUME_MAX) {
        percent = PARAMDECK_BUZZER_VOLUME_MAX;
    }

    g_volume_percent = percent;
    apply_pulse(g_beeping ? pulse_for_volume(percent) : 0U);
}

uint8_t PdBuzzer_GetVolume(void)
{
    return g_volume_percent;
}

bool PdBuzzer_SaveVolume(void)
{
    uint8_t blob[PARAMDECK_BUZZER_SETTINGS_BYTES];

    blob[0] = 'P';
    blob[1] = 'D';
    blob[2] = PARAMDECK_BUZZER_SETTINGS_VERSION;
    blob[3] = g_volume_percent;
    blob[4] = (uint8_t)(blob[0] ^ blob[1] ^ blob[2] ^ blob[3]);

    if (!PdFlash_EraseSector(PARAMDECK_BUZZER_SETTINGS_ADDR)) {
        return false;
    }

    return PdFlash_Write(PARAMDECK_BUZZER_SETTINGS_ADDR, blob, (uint32_t)sizeof(blob));
}

void PdBuzzer_Beep(uint32_t duration_ms)
{
    if (g_volume_percent == 0U) {
        return;
    }

    g_beeping = true;
    g_beep_until_ms = PdPort_GetMilliseconds() + duration_ms;
    apply_pulse(pulse_for_volume(g_volume_percent));
}

void PdBuzzer_Stop(void)
{
    g_beeping = false;
    apply_pulse(0U);
}

void PdBuzzer_Update(uint32_t now_ms)
{
    if (g_beeping && (int32_t)(now_ms - g_beep_until_ms) >= 0) {
        PdBuzzer_Stop();
    }
}

bool PdBuzzer_IsActive(void)
{
    return g_beeping;
}

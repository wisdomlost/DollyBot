#include "paramdeck_ui.h"
#include "paramdeck.h"
#include "paramdeck_buzzer.h"
#include "paramdeck_dollybot.h"
#include "paramdeck_car.h"
#include "paramdeck_flash.h"
#include "paramdeck_gyro.h"
#include "paramdeck_menu.h"
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#define PARAMDECK_BUZZER_VOLUME_STEP 2U

static int32_t g_target_speed = 1200;
static float g_kp = 1.5f;
static bool g_enabled = true;
static uint32_t g_sample_count = 42U;
static uint16_t g_mode = 0U;
static uint32_t g_key_counts[9];
static PdInput g_last_input = PD_INPUT_NONE;
static uint8_t g_buzzer_volume = 50U;
static bool g_buzzer_dirty;
static const char *const g_mode_labels[] = { "Manual", "Auto", "Test" };

static void SaveParameters(void)
{
    ++g_sample_count;
}

static void InputPageEnter(void)
{
    uint8_t i;

    for (i = 0U; i < PD_ARRAY_COUNT(g_key_counts); ++i) {
        g_key_counts[i] = 0U;
    }
    g_last_input = PD_INPUT_NONE;
}

static const char *InputName(PdInput input)
{
    switch (input) {
    case PD_INPUT_UP:
        return "UP";
    case PD_INPUT_DOWN:
        return "DOWN";
    case PD_INPUT_LEFT:
        return "LEFT";
    case PD_INPUT_RIGHT:
        return "RIGHT";
    case PD_INPUT_CONFIRM:
        return "OK";
    case PD_INPUT_BACK:
        return "BACK";
    case PD_INPUT_ENCODER_CW:
        return "ENC CW";
    case PD_INPUT_ENCODER_CCW:
        return "ENC CCW";
    case PD_INPUT_NONE:
    default:
        return "NONE";
    }
}

static uint32_t InputCount(PdInput input)
{
    if ((uint8_t)input >= PD_ARRAY_COUNT(g_key_counts)) {
        return 0U;
    }

    return g_key_counts[(uint8_t)input];
}

static void DrawCount(PdCanvas *canvas, int x, int y, const char *label, PdInput input)
{
    char text[24];

    (void)snprintf(text, sizeof(text), "%s:%lu", label, (unsigned long)InputCount(input));
    PdCanvas_DrawText(canvas, x, y, text, PD_COLOR_WHITE);
}

static void InputPageDraw(PdCanvas *canvas)
{
    char last[32];

    PdCanvas_Clear(canvas, PD_COLOR_DARK);
    PdCanvas_FillRect(canvas, 0, 0, (int)canvas->width, 18, PD_COLOR_SURFACE);
    PdCanvas_DrawText(canvas, 4, 5, "Key test", PD_COLOR_WHITE);

    (void)snprintf(last, sizeof(last), "Last:%s", InputName(g_last_input));
    PdCanvas_DrawText(canvas, 4, 25, last, PD_COLOR_TEXT_DIM);

    DrawCount(canvas, 4, 45, "UP", PD_INPUT_UP);
    DrawCount(canvas, 64, 45, "DN", PD_INPUT_DOWN);
    DrawCount(canvas, 4, 60, "LT", PD_INPUT_LEFT);
    DrawCount(canvas, 64, 60, "RT", PD_INPUT_RIGHT);
    DrawCount(canvas, 4, 75, "OK", PD_INPUT_CONFIRM);
    DrawCount(canvas, 64, 75, "BK", PD_INPUT_BACK);
    DrawCount(canvas, 4, 90, "CW", PD_INPUT_ENCODER_CW);
    DrawCount(canvas, 64, 90, "CCW", PD_INPUT_ENCODER_CCW);

    PdCanvas_DrawText(canvas, 4, 124, "All keys count", PD_COLOR_TEXT_DIM);
    PdCanvas_DrawText(canvas, 4, 140, "Back x3 exits", PD_COLOR_TEXT_DIM);
}

static bool InputPageHandle(PdInput input)
{
    if (input != PD_INPUT_NONE) {
        g_last_input = input;
        if ((uint8_t)input < PD_ARRAY_COUNT(g_key_counts)) {
            ++g_key_counts[(uint8_t)input];
        }
        ParamDeck_RequestRedraw();
        if (input == PD_INPUT_BACK && InputCount(PD_INPUT_BACK) >= 3U) {
            return false;
        }
        return true;
    }
    return false;
}

static const PdCustomPage g_input_test_page = {
    InputPageEnter,
    0,
    0,
    InputPageDraw,
    InputPageHandle
};

static void GyroPageEnter(void)
{
    (void)PdGyro_Init();
    ParamDeck_RequestRedraw();
}

static void GyroPageUpdate(uint32_t now_ms)
{
    if (PdGyro_Update(now_ms)) {
        ParamDeck_RequestRedraw();
    }
}

static void DrawGyroValues(PdCanvas *canvas, int x, int y, const char *label,
    int32_t value_x, int32_t value_y, int32_t value_z)
{
    char text[32];

    (void)snprintf(text, sizeof(text), "%s X:%ld", label, (long)value_x);
    PdCanvas_DrawTextFit(canvas, x, y, 120, text, PD_COLOR_WHITE, 1U);
    (void)snprintf(text, sizeof(text), "%s Y:%ld", label, (long)value_y);
    PdCanvas_DrawTextFit(canvas, x, y + 16, 120, text, PD_COLOR_WHITE, 1U);
    (void)snprintf(text, sizeof(text), "%s Z:%ld", label, (long)value_z);
    PdCanvas_DrawTextFit(canvas, x, y + 32, 120, text, PD_COLOR_WHITE, 1U);
}

static void GyroPageDraw(PdCanvas *canvas)
{
    PdGyroSnapshot gyro;
    char text[32];

    PdGyro_GetSnapshot(&gyro);

    PdCanvas_Clear(canvas, PD_COLOR_DARK);
    PdCanvas_FillRect(canvas, 0, 0, (int)canvas->width, 18, PD_COLOR_SURFACE);
    PdCanvas_DrawText(canvas, 4, 5, "Gyro", PD_COLOR_WHITE);

    (void)snprintf(text, sizeof(text), "Status:%s", PdGyro_StatusText(gyro.status));
    PdCanvas_DrawTextFit(canvas, 4, 25, 120, text, gyro.status == PD_GYRO_STATUS_OK ? PD_COLOR_WHITE : PD_COLOR_WARN, 1U);

    if (gyro.status == PD_GYRO_STATUS_OK) {
        DrawGyroValues(canvas, 4, 49, "G", gyro.gyro_raw_x, gyro.gyro_raw_y, gyro.gyro_raw_z);
        DrawGyroValues(canvas, 4, 105, "A", gyro.accel_raw_x, gyro.accel_raw_y, gyro.accel_raw_z);
    }

    PdCanvas_DrawTextFit(canvas, 4, 145, 120, "OK reprobe BACK", PD_COLOR_TEXT_DIM, 1U);
}

static bool GyroPageHandle(PdInput input)
{
    if (input == PD_INPUT_CONFIRM) {
        (void)PdGyro_Init();
        ParamDeck_RequestRedraw();
        return true;
    }

    return false;
}

static const PdCustomPage g_gyro_page = {
    GyroPageEnter,
    0,
    GyroPageUpdate,
    GyroPageDraw,
    GyroPageHandle
};

static void BuzzerPageEnter(void)
{
    g_buzzer_volume = PdBuzzer_GetVolume();
    g_buzzer_dirty = false;
    PdBuzzer_Beep(150U);
    ParamDeck_RequestRedraw();
}

static void BuzzerPageLeave(void)
{
    g_buzzer_dirty = false;
    PdBuzzer_Stop();
}

static void BuzzerPageUpdate(uint32_t now_ms)
{
    bool was_beeping = PdBuzzer_IsActive();

    PdBuzzer_Update(now_ms);
    if (was_beeping != PdBuzzer_IsActive()) {
        ParamDeck_RequestRedraw();
    }
}

static void BuzzerPageDraw(PdCanvas *canvas)
{
    char text[24];
    int fill_width = ((int)canvas->width - 8) * (int)g_buzzer_volume / 100;

    PdCanvas_Clear(canvas, PD_COLOR_DARK);
    PdCanvas_FillRect(canvas, 0, 0, (int)canvas->width, 18, PD_COLOR_SURFACE);
    PdCanvas_DrawText(canvas, 4, 5, "Buzzer", PD_COLOR_WHITE);

    (void)snprintf(text, sizeof(text), "Volume:%u%%%s", (unsigned)g_buzzer_volume,
        g_buzzer_dirty ? "*" : "");
    PdCanvas_DrawText(canvas, 4, 25, text, PD_COLOR_WHITE);

    PdCanvas_DrawRect(canvas, 4, 45, (int)canvas->width - 8, 14, PD_COLOR_SURFACE);
    if (fill_width > 0) {
        PdCanvas_FillRect(canvas, 4, 45, fill_width, 14, PD_COLOR_ACCENT);
    }

    (void)snprintf(text, sizeof(text), "State:%s",
        PdBuzzer_IsActive() ? "beep" : "idle");
    PdCanvas_DrawText(canvas, 4, 70, text, PD_COLOR_TEXT_DIM);

    PdCanvas_DrawText(canvas, 4, 140, "ENC: volume", PD_COLOR_TEXT_DIM);
    PdCanvas_DrawTextFit(canvas, 4, 152, 120, "OK save  BACK exit", PD_COLOR_TEXT_DIM, 1U);
}

static bool BuzzerPageHandle(PdInput input)
{
    int next = -1;

    if (input == PD_INPUT_ENCODER_CW) {
        next = (int)g_buzzer_volume + PARAMDECK_BUZZER_VOLUME_STEP;
    } else if (input == PD_INPUT_ENCODER_CCW) {
        next = (int)g_buzzer_volume - PARAMDECK_BUZZER_VOLUME_STEP;
    }

    if (next >= 0) {
        if (next > 100) {
            next = 100;
        }
        g_buzzer_volume = (uint8_t)next;
        PdBuzzer_SetVolume(g_buzzer_volume);
        PdBuzzer_Beep(80U);
        g_buzzer_dirty = true;
        ParamDeck_RequestRedraw();
        return true;
    }

    if (input == PD_INPUT_CONFIRM) {
        PdBuzzer_SetVolume(g_buzzer_volume);
        g_buzzer_dirty = false;
        if (PdBuzzer_SaveVolume()) {
            PdBuzzer_Beep(300U);
        }
        ParamDeck_RequestRedraw();
        return true;
    }

    return false;
}

static const PdCustomPage g_buzzer_page = {
    BuzzerPageEnter,
    BuzzerPageLeave,
    BuzzerPageUpdate,
    BuzzerPageDraw,
    BuzzerPageHandle
};

#define PARAMDECK_FLASH_SCRATCH_ADDR 0x7FF000U
#define PARAMDECK_FLASH_DUMP_BYTES 16U
#define PARAMDECK_FLASH_OP_COUNT 4U

static uint8_t g_flash_dump[PARAMDECK_FLASH_DUMP_BYTES];
static const uint8_t g_flash_pattern[PARAMDECK_FLASH_DUMP_BYTES] = {
    0x5AU, 0xA5U, 0x5AU, 0xA5U,
    0x5AU, 0xA5U, 0x5AU, 0xA5U,
    0x5AU, 0xA5U, 0x5AU, 0xA5U,
    0x5AU, 0xA5U, 0x5AU, 0xA5U
};
static int32_t g_flash_op;
static bool g_flash_armed;
static const char *const g_flash_op_labels[PARAMDECK_FLASH_OP_COUNT] = {
    "READ", "PGWR", "SE4K", "CE8M"
};

static void FlashPageEnter(void)
{
    (void)PdFlash_Init();
    g_flash_op = 0;
    g_flash_armed = false;
    (void)PdFlash_Read(PARAMDECK_FLASH_SCRATCH_ADDR, g_flash_dump, (uint32_t)sizeof(g_flash_dump));
    ParamDeck_RequestRedraw();
}

static void FlashPageLeave(void)
{
    g_flash_armed = false;
}

static void DrawFlashDumpRow(PdCanvas *canvas, int x, int y, const uint8_t *bytes)
{
    char text[16];

    (void)snprintf(text, sizeof(text), "%02X %02X %02X %02X",
        (unsigned)bytes[0], (unsigned)bytes[1], (unsigned)bytes[2], (unsigned)bytes[3]);
    PdCanvas_DrawTextFit(canvas, x, y, 120, text, PD_COLOR_WHITE, 1U);
}

static void FlashPageDraw(PdCanvas *canvas)
{
    PdFlashSnapshot snap;
    char text[32];

    PdFlash_GetSnapshot(&snap);

    PdCanvas_Clear(canvas, PD_COLOR_DARK);
    PdCanvas_FillRect(canvas, 0, 0, (int)canvas->width, 18, PD_COLOR_SURFACE);
    PdCanvas_DrawText(canvas, 4, 5, "Flash", PD_COLOR_WHITE);

    (void)snprintf(text, sizeof(text), "Status:%s", PdFlash_StatusText(snap.status));
    PdCanvas_DrawTextFit(canvas, 4, 25, 120, text,
        snap.status == PD_FLASH_STATUS_OK ? PD_COLOR_WHITE : PD_COLOR_WARN, 1U);

    if (snap.status == PD_FLASH_STATUS_OK) {
        (void)snprintf(text, sizeof(text), "JEDEC:%02X %02X %02X",
            (unsigned)snap.jedec_manufacturer,
            (unsigned)snap.jedec_memory_type,
            (unsigned)snap.jedec_capacity);
    } else {
        (void)snprintf(text, sizeof(text), "JEDEC:--");
    }
    PdCanvas_DrawTextFit(canvas, 4, 41, 120, text, PD_COLOR_TEXT_DIM, 1U);

    (void)snprintf(text, sizeof(text), "Cap:8MB SR1:%02X", (unsigned)snap.status_register1);
    PdCanvas_DrawTextFit(canvas, 4, 57, 120, text, PD_COLOR_TEXT_DIM, 1U);

    (void)snprintf(text, sizeof(text), "Op:%s%s", g_flash_op_labels[g_flash_op],
        g_flash_armed ? " ARMED" : "");
    PdCanvas_DrawTextFit(canvas, 4, 73, 120, text,
        g_flash_armed ? PD_COLOR_ACCENT : PD_COLOR_WHITE, 1U);

    PdCanvas_DrawTextFit(canvas, 4, 89, 120, "ADDR:7FF000", PD_COLOR_TEXT_DIM, 1U);

    DrawFlashDumpRow(canvas, 4, 103, &g_flash_dump[0]);
    DrawFlashDumpRow(canvas, 4, 116, &g_flash_dump[4]);
    DrawFlashDumpRow(canvas, 4, 129, &g_flash_dump[8]);
    DrawFlashDumpRow(canvas, 4, 142, &g_flash_dump[12]);

    PdCanvas_DrawTextFit(canvas, 4, 154, 120, "ENC op  OK run  BACK exit", PD_COLOR_TEXT_DIM, 1U);
}

static bool FlashPageHandle(PdInput input)
{
    if (input == PD_INPUT_ENCODER_CW) {
        g_flash_op = (int32_t)((g_flash_op + 1) % PARAMDECK_FLASH_OP_COUNT);
        g_flash_armed = false;
        ParamDeck_RequestRedraw();
        return true;
    }

    if (input == PD_INPUT_ENCODER_CCW) {
        g_flash_op = (int32_t)((g_flash_op - 1 + PARAMDECK_FLASH_OP_COUNT) % PARAMDECK_FLASH_OP_COUNT);
        g_flash_armed = false;
        ParamDeck_RequestRedraw();
        return true;
    }

    if (input == PD_INPUT_CONFIRM) {
        if (g_flash_op == 0) {
            (void)PdFlash_Read(PARAMDECK_FLASH_SCRATCH_ADDR, g_flash_dump,
                (uint32_t)sizeof(g_flash_dump));
            ParamDeck_RequestRedraw();
            return true;
        }

        if (!g_flash_armed) {
            g_flash_armed = true;
            ParamDeck_RequestRedraw();
            return true;
        }

        g_flash_armed = false;
        switch (g_flash_op) {
        case 1:
            (void)PdFlash_Write(PARAMDECK_FLASH_SCRATCH_ADDR, g_flash_pattern,
                (uint32_t)sizeof(g_flash_pattern));
            break;
        case 2:
            (void)PdFlash_EraseSector(PARAMDECK_FLASH_SCRATCH_ADDR);
            break;
        case 3:
            (void)PdFlash_EraseChip();
            break;
        default:
            break;
        }
        (void)PdFlash_Read(PARAMDECK_FLASH_SCRATCH_ADDR, g_flash_dump,
            (uint32_t)sizeof(g_flash_dump));
        ParamDeck_RequestRedraw();
        return true;
    }

    return false;
}

static const PdCustomPage g_flash_page = {
    FlashPageEnter,
    FlashPageLeave,
    0,
    FlashPageDraw,
    FlashPageHandle
};

static const PdItem motor_advanced_menu[] = {
    PD_INT32("Accel", &g_target_speed, 0, 5000, 10),
    PD_BOOL("Enable", &g_enabled),
};

static const PdItem motor_menu[] = {
    PD_INT32("Target speed", &g_target_speed, 0, 5000, 10),
    PD_FLOAT("Kp", &g_kp, 0.0f, 20.0f, 0.1f),
    PD_BOOL("Enable", &g_enabled),
    PD_ENUM("Mode", &g_mode, g_mode_labels),
    PD_SUBMENU("Advanced", motor_advanced_menu),
    PD_ACTION("Save", SaveParameters),
};

static const PdItem status_menu[] = {
    PD_READONLY("Firmware", "C99"),
    PD_UINT32("Samples", &g_sample_count, 0U, 100000U, 1U),
};

static uint32_t g_dollybot_drawn_revision;
static uint32_t g_dollybot_redraw_ms;

static void DollyBotPageUpdate(uint32_t now_ms)
{
    if ((now_ms - g_dollybot_redraw_ms) >= 50U &&
        PdDollyBot_GetSnapshot()->revision != g_dollybot_drawn_revision) {
        g_dollybot_redraw_ms = now_ms;
        ParamDeck_RequestRedraw();
    }
}

static void DrawDollyBotValue(PdCanvas *canvas, int y, const char *label, int16_t value)
{
    char text[24];
    (void)snprintf(text, sizeof(text), "%s: %d", label, (int)value);
    PdCanvas_DrawText(canvas, 4, y, text, PD_COLOR_WHITE);
}

static void DrawDollyBotAngle(PdCanvas *canvas, int y, const char *label, int16_t angle_cdeg)
{
    char text[24];
    const int magnitude = angle_cdeg < 0 ? -(int)angle_cdeg : (int)angle_cdeg;
    (void)snprintf(text, sizeof(text), "%s: %s%d.%02d deg", label,
        angle_cdeg < 0 ? "-" : "", magnitude / 100, magnitude % 100);
    PdCanvas_DrawText(canvas, 4, y, text, PD_COLOR_WHITE);
}

static void DollyBotPageDraw(PdCanvas *canvas)
{
    const PdDollyBotSnapshot *rx = PdDollyBot_GetSnapshot();
    char text[32];
    g_dollybot_drawn_revision = rx->revision;

    PdCanvas_Clear(canvas, PD_COLOR_DARK);
    PdCanvas_FillRect(canvas, 0, 0, (int)canvas->width, 18, PD_COLOR_SURFACE);
    PdCanvas_DrawText(canvas, 4, 5, "DollyBot RX", PD_COLOR_WHITE);

    if (rx->session != 0U) {
        (void)snprintf(text, sizeof(text), "Session: %08lX", (unsigned long)rx->session);
        PdCanvas_DrawText(canvas, 4, 22, text, PD_COLOR_TEXT_DIM);
    } else {
        PdCanvas_DrawText(canvas, 4, 22, "Session: --", PD_COLOR_TEXT_DIM);
    }

    (void)snprintf(text, sizeof(text), "RX:%lu OK:%lu",
        (unsigned long)rx->rx_bytes, (unsigned long)rx->valid_frames);
    PdCanvas_DrawTextFit(canvas, 4, 33, 120, text, PD_COLOR_WHITE, 1U);
    (void)snprintf(text, sizeof(text), "CRC:%lu ERR:%lu",
        (unsigned long)rx->crc_errors, (unsigned long)rx->rx_errors);
    PdCanvas_DrawTextFit(canvas, 4, 44, 120, text,
        (rx->crc_errors != 0U || rx->rx_errors != 0U) ? PD_COLOR_WARN : PD_COLOR_TEXT_DIM, 1U);

    if (rx->motion.valid) {
        (void)snprintf(text, sizeof(text), "MOTION Seq: %u", (unsigned)rx->motion.seq);
        PdCanvas_DrawText(canvas, 4, 58, text, PD_COLOR_TEXT_DIM);
        DrawDollyBotValue(canvas, 70, "Strafe", rx->motion.strafe);
        DrawDollyBotValue(canvas, 81, "Forward", rx->motion.forward);
        DrawDollyBotValue(canvas, 92, "Rotation", rx->motion.rotation);
    } else {
        PdCanvas_DrawText(canvas, 4, 58, "MOTION: waiting", PD_COLOR_TEXT_DIM);
    }

    if (rx->gimbal.valid) {
        (void)snprintf(text, sizeof(text), "GIMBAL Seq: %u", (unsigned)rx->gimbal.seq);
        PdCanvas_DrawText(canvas, 4, 105, text, PD_COLOR_TEXT_DIM);
        DrawDollyBotAngle(canvas, 117, "Yaw", rx->gimbal.yaw_cdeg);
        DrawDollyBotAngle(canvas, 128, "Pitch", rx->gimbal.pitch_cdeg);
    } else {
        PdCanvas_DrawText(canvas, 4, 105, "GIMBAL: waiting", PD_COLOR_TEXT_DIM);
    }

    PdCanvas_DrawText(canvas, 4, 146, "BACK", PD_COLOR_TEXT_DIM);
}

static const PdCustomPage g_dollybot_rx_page = {
    .update = DollyBotPageUpdate,
    .draw = DollyBotPageDraw,
};

static const PdItem virtual_pose_menu[] = {
    PD_BOOL("Virtual TX", &PdDollyBot_VirtualPoseEnabled),
};

static const PdItem dolly_bot_menu[] = {
    PD_CUSTOM_PAGE("Car tune", &PdCarPage),
    PD_CUSTOM_PAGE("RX data", &g_dollybot_rx_page),
    PD_SUBMENU("Virtual pose", virtual_pose_menu),
};

static const PdItem root_menu[] = {
    PD_SUBMENU("Motor", motor_menu),
    PD_SUBMENU("Status", status_menu),
    PD_CUSTOM_PAGE("Input test", &g_input_test_page),
    PD_CUSTOM_PAGE("Gyro", &g_gyro_page),
    PD_CUSTOM_PAGE("Buzzer", &g_buzzer_page),
    PD_CUSTOM_PAGE("Flash", &g_flash_page),
    PD_SUBMENU("DollyBot", dolly_bot_menu),
};

PD_DEFINE_ROOT_MENU(g_paramdeck_menu, "ParamDeck", root_menu);

const PdMenu *ParamDeckUi_GetRootMenu(void)
{
    return &g_paramdeck_menu;
}

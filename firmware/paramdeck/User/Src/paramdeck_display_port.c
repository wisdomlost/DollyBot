#include "paramdeck_display_port.h"
#include "paramdeck_port.h"

static uint8_t g_display_chunk[PARAMDECK_DISPLAY_CHUNK_PIXELS * 2U];

static void write_rgb565(uint8_t *target, uint16_t color)
{
#if PARAMDECK_DISPLAY_RGB565_BIG_ENDIAN
    target[0] = (uint8_t)(color >> 8);
    target[1] = (uint8_t)(color & 0xFFU);
#else
    target[0] = (uint8_t)(color & 0xFFU);
    target[1] = (uint8_t)(color >> 8);
#endif
}

static bool clear_window(uint16_t x, uint16_t y, uint16_t width, uint16_t height, uint16_t color)
{
    uint32_t i;
    uint32_t remaining;

    if (width == 0U || height == 0U) {
        return false;
    }

    if (!PdDisplayLow_SetAddressWindow(x, y, width, height)) {
        return false;
    }

    for (i = 0U; i < PARAMDECK_DISPLAY_CHUNK_PIXELS; ++i) {
        write_rgb565(&g_display_chunk[i * 2U], color);
    }

    remaining = (uint32_t)width * (uint32_t)height;
    while (remaining > 0U) {
        uint32_t chunk = remaining > PARAMDECK_DISPLAY_CHUNK_PIXELS ? PARAMDECK_DISPLAY_CHUNK_PIXELS : remaining;

        if (!PdDisplayLow_WritePixels(g_display_chunk, chunk * 2U)) {
            return false;
        }

        remaining -= chunk;
    }

    return true;
}

bool PdDisplayPort_Init(void)
{
    if (!PdDisplayLow_Init()) {
        return false;
    }

    return clear_window(
        0U,
        0U,
        (uint16_t)PARAMDECK_DISPLAY_CLEAR_WIDTH,
        (uint16_t)PARAMDECK_DISPLAY_CLEAR_HEIGHT,
        0x0000U);
}

bool PdDisplayPort_Clear(uint16_t color)
{
    return clear_window(
        (uint16_t)PARAMDECK_DISPLAY_X_OFFSET,
        (uint16_t)PARAMDECK_DISPLAY_Y_OFFSET,
        (uint16_t)PARAMDECK_SCREEN_WIDTH,
        (uint16_t)PARAMDECK_SCREEN_HEIGHT,
        color);
}

bool PdDisplayPort_Present(const uint16_t *pixels, uint16_t width, uint16_t height)
{
    uint32_t remaining;

    if (pixels == 0 || width != PARAMDECK_SCREEN_WIDTH || height != PARAMDECK_SCREEN_HEIGHT) {
        return false;
    }

    if (!PdDisplayLow_SetAddressWindow(
            (uint16_t)PARAMDECK_DISPLAY_X_OFFSET,
            (uint16_t)PARAMDECK_DISPLAY_Y_OFFSET,
            width,
            height)) {
        return false;
    }

    remaining = (uint32_t)width * (uint32_t)height;
    while (remaining > 0U) {
        uint32_t i;
        uint32_t chunk = remaining > PARAMDECK_DISPLAY_CHUNK_PIXELS ? PARAMDECK_DISPLAY_CHUNK_PIXELS : remaining;

        for (i = 0U; i < chunk; ++i) {
            write_rgb565(&g_display_chunk[i * 2U], pixels[i]);
        }

        if (!PdDisplayLow_WritePixels(g_display_chunk, chunk * 2U)) {
            return false;
        }

        pixels += chunk;
        remaining -= chunk;
    }

    return true;
}

void PdDisplayPort_Shutdown(void)
{
    PdDisplayLow_Shutdown();
}

bool PdPort_DisplayInit(void)
{
    return PdDisplayPort_Init();
}

bool PdPort_DisplayClear(uint16_t color)
{
    return PdDisplayPort_Clear(color);
}

bool PdPort_DisplayPresent(const uint16_t *pixels, uint16_t width, uint16_t height)
{
    return PdDisplayPort_Present(pixels, width, height);
}

void PdPort_DisplayShutdown(void)
{
    PdDisplayPort_Shutdown();
}

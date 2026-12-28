#ifndef PARAMDECK_DISPLAY_PORT_H
#define PARAMDECK_DISPLAY_PORT_H

#include "paramdeck_config.h"
#include <stdbool.h>
#include <stdint.h>

#ifndef PARAMDECK_DISPLAY_X_OFFSET
#define PARAMDECK_DISPLAY_X_OFFSET 0U
#endif

#ifndef PARAMDECK_DISPLAY_Y_OFFSET
#define PARAMDECK_DISPLAY_Y_OFFSET 0U
#endif

#ifndef PARAMDECK_DISPLAY_RGB565_BIG_ENDIAN
#define PARAMDECK_DISPLAY_RGB565_BIG_ENDIAN 1U
#endif

#ifndef PARAMDECK_DISPLAY_CHUNK_PIXELS
#define PARAMDECK_DISPLAY_CHUNK_PIXELS 64U
#endif

#ifndef PARAMDECK_DISPLAY_CLEAR_WIDTH
#define PARAMDECK_DISPLAY_CLEAR_WIDTH (PARAMDECK_SCREEN_WIDTH + (PARAMDECK_DISPLAY_X_OFFSET * 2U))
#endif

#ifndef PARAMDECK_DISPLAY_CLEAR_HEIGHT
#define PARAMDECK_DISPLAY_CLEAR_HEIGHT (PARAMDECK_SCREEN_HEIGHT + (PARAMDECK_DISPLAY_Y_OFFSET * 2U))
#endif

#if PARAMDECK_DISPLAY_CHUNK_PIXELS == 0U
#error "PARAMDECK_DISPLAY_CHUNK_PIXELS must be greater than zero"
#endif

bool PdDisplayLow_Init(void);
bool PdDisplayLow_SetAddressWindow(uint16_t x, uint16_t y, uint16_t width, uint16_t height);
bool PdDisplayLow_WritePixels(const uint8_t *data, uint32_t length);
void PdDisplayLow_Shutdown(void);

bool PdDisplayPort_Init(void);
bool PdDisplayPort_Clear(uint16_t color);
bool PdDisplayPort_Present(const uint16_t *pixels, uint16_t width, uint16_t height);
void PdDisplayPort_Shutdown(void);

#endif /* PARAMDECK_DISPLAY_PORT_H */

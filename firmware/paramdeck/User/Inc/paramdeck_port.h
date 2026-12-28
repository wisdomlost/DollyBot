#ifndef PARAMDECK_PORT_H
#define PARAMDECK_PORT_H

#include "paramdeck_input.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

uint32_t PdPort_GetMilliseconds(void);
bool PdPort_ReadInput(PdInput *input);
bool PdPort_DisplayInit(void);
bool PdPort_DisplayClear(uint16_t color);
bool PdPort_DisplayPresent(const uint16_t *pixels, uint16_t width, uint16_t height);
void PdPort_DisplayShutdown(void);
bool PdPort_ShouldQuit(void);
void PdPort_Delay(uint32_t milliseconds);

#ifdef __cplusplus
}
#endif

#endif /* PARAMDECK_PORT_H */

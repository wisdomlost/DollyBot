#ifndef PARAMDECK_H
#define PARAMDECK_H

#include "paramdeck_config.h"
#include "paramdeck_draw.h"
#include "paramdeck_input.h"
#include "paramdeck_menu.h"
#include "paramdeck_port.h"
#include <stdbool.h>
#include <stdint.h>

bool ParamDeck_Init(void);
void ParamDeck_HandleInput(PdInput input);
void ParamDeck_Update(uint32_t now_ms);
bool ParamDeck_NeedsRedraw(void);
void ParamDeck_Render(uint16_t *framebuffer);
void ParamDeck_ClearRedraw(void);
void ParamDeck_RequestRedraw(void);

#endif

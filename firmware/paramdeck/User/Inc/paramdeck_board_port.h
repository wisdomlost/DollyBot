#ifndef PARAMDECK_BOARD_PORT_H
#define PARAMDECK_BOARD_PORT_H

#include "paramdeck_input.h"

void PdBoardPort_Init(void);
int PdBoardPort_KnobHeld(void);
void PdBoardPort_SubmitInput(PdInput input);

#endif /* PARAMDECK_BOARD_PORT_H */

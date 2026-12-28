#include "paramdeck_input.h"

int PdInput_IsEditingStep(PdInput input)
{
    return input == PD_INPUT_LEFT || input == PD_INPUT_RIGHT ||
           input == PD_INPUT_ENCODER_CW || input == PD_INPUT_ENCODER_CCW;
}

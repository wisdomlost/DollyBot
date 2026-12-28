#ifndef PARAMDECK_INPUT_H
#define PARAMDECK_INPUT_H

typedef enum {
    PD_INPUT_NONE = 0,
    PD_INPUT_UP,
    PD_INPUT_DOWN,
    PD_INPUT_LEFT,
    PD_INPUT_RIGHT,
    PD_INPUT_CONFIRM,
    PD_INPUT_BACK,
    PD_INPUT_ENCODER_CW,
    PD_INPUT_ENCODER_CCW
} PdInput;

int PdInput_IsEditingStep(PdInput input);

#endif

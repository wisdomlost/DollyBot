#ifndef PARAMDECK_BUZZER_H
#define PARAMDECK_BUZZER_H

#include <stdbool.h>
#include <stdint.h>

void PdBuzzer_Init(void);
void PdBuzzer_SetVolume(uint8_t percent);
uint8_t PdBuzzer_GetVolume(void);
bool PdBuzzer_SaveVolume(void);
void PdBuzzer_Beep(uint32_t duration_ms);
void PdBuzzer_Stop(void);
void PdBuzzer_Update(uint32_t now_ms);
bool PdBuzzer_IsActive(void);

#endif /* PARAMDECK_BUZZER_H */

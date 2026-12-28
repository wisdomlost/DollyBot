#pragma once
#include "paramdeck_menu.h"

bool PdCar_Init(void);
void PdCar_Rx(bool error);
void PdCar_Service(void);
extern const PdCustomPage PdCarPage;

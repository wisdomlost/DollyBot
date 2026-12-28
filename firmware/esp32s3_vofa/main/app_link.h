#pragma once
#include "dollybot_protocol.h"

void app_link_init(void);
void app_link_poll(dollybot_protocol_t *bridge, dollybot_forward_fn forward);
void app_link_close(dollybot_protocol_t *bridge, dollybot_forward_fn forward);

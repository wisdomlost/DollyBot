#ifndef DOLLYBOT_SIM_H
#define DOLLYBOT_SIM_H

#include "dollybot_parser.h"

enum {
    DOLLYBOT_SIM_MAX_PAYLOAD = 34,
    DOLLYBOT_SIM_MAX_FRAME = 48,
};

typedef struct {
    uint8_t type;
    uint16_t seq;
    uint16_t length;
    uint8_t payload[DOLLYBOT_SIM_MAX_PAYLOAD];
} DollyBotSimReply;

typedef struct {
    bool enabled;
    bool motion_timeout;
    uint8_t mode;
    uint32_t session;
    uint32_t started_ms;
    uint32_t last_contact_ms;
    uint32_t updated_ms;
    uint32_t status_ms;
    uint32_t frame_id;
    bool calibrated;
    uint32_t teach_id;
    uint32_t point_index;
    uint16_t status_seq;
    uint16_t motion_seq;
    uint32_t motion_ms;
    DollyBotMotion motion;
    DollyBotGimbal gimbal;
    float x_mm;
    float y_mm;
    float yaw_deg;
    uint32_t reply_ms;
    uint16_t request_length;
    uint8_t request_type;
    uint8_t request[5];
    DollyBotSimReply last_reply;
} DollyBotSim;

void DollyBotSim_SetEnabled(DollyBotSim *sim, bool enabled, uint32_t now_ms);
void DollyBotSim_Update(DollyBotSim *sim, uint32_t now_ms);
// Pass NULL for reply when the transport has no space for a command response.
bool DollyBotSim_HandleFrame(DollyBotSim *sim, const DollyBotFrame *frame, uint32_t now_ms,
                             DollyBotSimReply *reply);
bool DollyBotSim_NextStatus(DollyBotSim *sim, uint32_t now_ms, DollyBotSimReply *reply);

#endif

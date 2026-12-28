#ifndef PARAMDECK_DOLLYBOT_H
#define PARAMDECK_DOLLYBOT_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    int16_t strafe;
    int16_t forward;
    int16_t rotation;
    uint16_t seq;
    bool valid;
} PdDollyBotMotion;

typedef struct {
    int16_t yaw_cdeg;
    int16_t pitch_cdeg;
    uint16_t seq;
    bool valid;
} PdDollyBotGimbal;

typedef struct {
    uint32_t session;
    uint32_t revision;
    uint32_t rx_bytes;
    uint32_t valid_frames;
    uint32_t crc_errors;
    uint32_t rx_errors;
    PdDollyBotMotion motion;
    PdDollyBotGimbal gimbal;
} PdDollyBotSnapshot;

// Menu switch. Applied from the main loop.
extern bool PdDollyBot_VirtualPoseEnabled;

bool PdDollyBot_Init(void);
void PdDollyBot_Update(void);
// Read the snapshot from the main loop, where it is updated.
const PdDollyBotSnapshot *PdDollyBot_GetSnapshot(void);

#endif

#ifndef DOLLYBOT_PARSER_H
#define DOLLYBOT_PARSER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    DOLLYBOT_MAX_PAYLOAD = 256,
    DOLLYBOT_MAX_FRAME = 270,
    DOLLYBOT_TYPE_HELLO = 0x01,
    DOLLYBOT_TYPE_PING = 0x02,
    DOLLYBOT_TYPE_MOTION = 0x10,
    DOLLYBOT_TYPE_GIMBAL = 0x11,
    DOLLYBOT_TYPE_STOP = 0x12,
};

typedef struct {
    uint8_t type;
    uint16_t seq;
    uint32_t session;
    uint16_t payload_length;
    const uint8_t *payload;
} DollyBotFrame;

typedef struct {
    int16_t strafe;
    int16_t forward;
    int16_t rotation;
} DollyBotMotion;

typedef struct {
    int16_t yaw_cdeg;
    int16_t pitch_cdeg;
} DollyBotGimbal;

typedef struct {
    uint8_t buffer[DOLLYBOT_MAX_FRAME];
    size_t buffered;
    uint32_t crc_errors;
} DollyBotParser;

typedef void (*DollyBotFrameHandler)(const DollyBotFrame *frame, void *context);

// Start with DollyBotParser parser = {0}. Feed from one task or loop.
// The parser calls on_frame synchronously for each CRC-valid v1 frame with a
// nonzero session. The frame and payload are borrowed only during the call.
// Do not feed or reset the same parser from within its callback.
void DollyBotParser_FeedByte(DollyBotParser *parser, uint8_t byte,
                            DollyBotFrameHandler on_frame, void *context);

// Call after a receive timeout or byte loss; retains the CRC error count.
void DollyBotParser_DiscardPartial(DollyBotParser *parser);

// Decode the expected type, length and value ranges; leave output unchanged on failure.
bool DollyBotFrame_DecodeMotion(const DollyBotFrame *frame, DollyBotMotion *motion);
bool DollyBotFrame_DecodeGimbal(const DollyBotFrame *frame, DollyBotGimbal *gimbal);

// Encode a v1 frame and return its wire length, or zero if it cannot fit.
size_t DollyBotFrame_Encode(uint8_t type, uint16_t seq, uint32_t session,
                           const uint8_t *payload, uint16_t length,
                           uint8_t *output, size_t capacity);

#endif

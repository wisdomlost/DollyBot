#include "dollybot_parser.h"

#include <string.h>

enum {
    MAGIC_FIRST = 0xA5,
    MAGIC_SECOND = 0x5A,
    WIRE_VERSION = 1,
    HEADER_SIZE = 12,
    CRC_SIZE = 2,
};

_Static_assert(HEADER_SIZE + DOLLYBOT_MAX_PAYLOAD + CRC_SIZE == DOLLYBOT_MAX_FRAME,
               "DollyBot frame buffer size must match the wire format");

static uint16_t ReadU16(const uint8_t *bytes)
{
    return (uint16_t)(bytes[0] | ((uint16_t)bytes[1] << 8));
}

static uint32_t ReadU32(const uint8_t *bytes)
{
    return ReadU16(bytes) | ((uint32_t)ReadU16(bytes + 2) << 16);
}

static int16_t ReadI16(const uint8_t *bytes)
{
    int32_t value = ReadU16(bytes);
    return (int16_t)(value <= INT16_MAX ? value : value - 65536);
}

static uint16_t FrameCrc(const uint8_t *bytes, size_t length)
{
    uint16_t crc = 0xFFFFU;
    for (size_t i = 0; i < length; ++i) {
        crc ^= (uint16_t)((uint16_t)bytes[i] << 8);
        for (uint8_t bit = 0; bit < 8; ++bit) {
            crc = (uint16_t)((crc << 1) ^ ((crc & 0x8000U) != 0U ? 0x1021U : 0U));
        }
    }
    return crc;
}

static void DiscardBytes(DollyBotParser *parser, size_t count)
{
    parser->buffered -= count;
    memmove(parser->buffer, parser->buffer + count, parser->buffered);
}

void DollyBotParser_FeedByte(DollyBotParser *parser, uint8_t byte,
                            DollyBotFrameHandler on_frame, void *context)
{
    uint8_t *const buffer = parser->buffer;
    buffer[parser->buffered++] = byte;

    while (parser->buffered != 0U) {
        if (buffer[0] != MAGIC_FIRST || (parser->buffered >= 2U && buffer[1] != MAGIC_SECOND)) {
            DiscardBytes(parser, 1U);
            continue;
        }
        if (parser->buffered < HEADER_SIZE) {
            return;
        }

        const uint16_t length = ReadU16(buffer + 6);
        if (length > DOLLYBOT_MAX_PAYLOAD) {
            DiscardBytes(parser, 1U);
            continue;
        }

        const size_t crc_offset = HEADER_SIZE + length;
        const size_t frame_size = crc_offset + CRC_SIZE;
        if (parser->buffered < frame_size) {
            return;
        }
        if (FrameCrc(buffer + 2, crc_offset - 2U) != ReadU16(buffer + crc_offset)) {
            ++parser->crc_errors;
            DiscardBytes(parser, 1U);
            continue;
        }

        const uint32_t session = ReadU32(buffer + 8);
        if (buffer[2] == WIRE_VERSION && session != 0U) {
            const DollyBotFrame frame = {
                .type = buffer[3],
                .seq = ReadU16(buffer + 4),
                .session = session,
                .payload_length = length,
                .payload = buffer + HEADER_SIZE,
            };
            on_frame(&frame, context);
        }
        DiscardBytes(parser, frame_size);
    }
}

void DollyBotParser_DiscardPartial(DollyBotParser *parser)
{
    parser->buffered = 0U;
}

bool DollyBotFrame_DecodeMotion(const DollyBotFrame *frame, DollyBotMotion *motion)
{
    if (frame->type != DOLLYBOT_TYPE_MOTION || frame->payload_length != 6U) {
        return false;
    }

    const uint8_t *payload = frame->payload;
    const DollyBotMotion value = {
        .strafe = ReadI16(payload),
        .forward = ReadI16(payload + 2),
        .rotation = ReadI16(payload + 4),
    };
    if (value.strafe < -1000 || value.strafe > 1000 ||
        value.forward < -1000 || value.forward > 1000 ||
        value.rotation < -1000 || value.rotation > 1000) {
        return false;
    }

    *motion = value;
    return true;
}

bool DollyBotFrame_DecodeGimbal(const DollyBotFrame *frame, DollyBotGimbal *gimbal)
{
    if (frame->type != DOLLYBOT_TYPE_GIMBAL || frame->payload_length != 4U) {
        return false;
    }

    const uint8_t *payload = frame->payload;
    const DollyBotGimbal value = {
        .yaw_cdeg = ReadI16(payload),
        .pitch_cdeg = ReadI16(payload + 2),
    };
    if (value.yaw_cdeg < -18000 || value.yaw_cdeg > 18000 ||
        value.pitch_cdeg < -18000 || value.pitch_cdeg > 18000) {
        return false;
    }

    *gimbal = value;
    return true;
}

size_t DollyBotFrame_Encode(uint8_t type, uint16_t seq, uint32_t session,
                           const uint8_t *payload, uint16_t length,
                           uint8_t *output, size_t capacity)
{
    const size_t size = HEADER_SIZE + length + CRC_SIZE;
    if (length > DOLLYBOT_MAX_PAYLOAD || capacity < size) {
        return 0U;
    }

    output[0] = MAGIC_FIRST;
    output[1] = MAGIC_SECOND;
    output[2] = WIRE_VERSION;
    output[3] = type;
    output[4] = (uint8_t)seq;
    output[5] = (uint8_t)(seq >> 8);
    output[6] = (uint8_t)length;
    output[7] = (uint8_t)(length >> 8);
    for (unsigned i = 0; i < 4U; ++i) {
        output[8U + i] = (uint8_t)(session >> (8U * i));
    }
    if (length != 0U) {
        memcpy(output + HEADER_SIZE, payload, length);
    }
    const uint16_t crc = FrameCrc(output + 2, size - 2U - CRC_SIZE);
    output[size - 2U] = (uint8_t)crc;
    output[size - 1U] = (uint8_t)(crc >> 8);
    return size;
}

#include "dollybot_sim.h"

#include <math.h>
#include <string.h>

enum {
    CALIBRATE = 0x20,
    TEACH_BEGIN = 0x30,
    TEACH_END = 0x31,
    TAKE_POINT = 0x32,
    ACK = 0x80,
    STATUS = 0x90,
    POINT = 0x91,

    OK = 0,
    BAD_STATE = 1,
    NOT_CALIBRATED = 2,
    BAD_ARGUMENT = 3,
    FRAME_MISMATCH = 4,
    UNSUPPORTED = 5,

    IDLE = 0,
    CONTINUOUS = 1,
    WAYPOINT = 2,
    PUSH = 3,
    MOTION_MS = 500,
    LINK_IDLE_MS = 4000,
    RETRY_MS = 3500,
    STATUS_MS = 100,
    IDLE_STATUS_MS = 200,
};

static void WriteU16(uint8_t *bytes, uint16_t value)
{
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8);
}

static void WriteU32(uint8_t *bytes, uint32_t value)
{
    WriteU16(bytes, (uint16_t)value);
    WriteU16(bytes + 2, (uint16_t)(value >> 16));
}

static uint32_t ReadU32(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8) |
        ((uint32_t)bytes[2] << 16) | ((uint32_t)bytes[3] << 24);
}

static uint32_t NextId(uint32_t value)
{
    ++value;
    return value == 0U ? 1U : value;
}

static bool IsMoving(const DollyBotSim *sim)
{
    return sim->motion.strafe != 0 || sim->motion.forward != 0 || sim->motion.rotation != 0;
}

static void StopMotion(DollyBotSim *sim)
{
    sim->motion = (DollyBotMotion){0};
    sim->motion_timeout = false;
}

static void IntegratePose(DollyBotSim *sim, uint32_t dt_ms, float strafe, float forward, float turn)
{
    const float seconds = (float)dt_ms / 1000.0f;
    const float theta = (sim->yaw_deg + turn * seconds * 0.5f) * 0.01745329252f;
    const float sine = sinf(theta);
    const float cosine = cosf(theta);
    sim->x_mm += (strafe * cosine + forward * sine) * seconds;
    sim->y_mm += (-strafe * sine + forward * cosine) * seconds;
    const float angle = sim->yaw_deg + turn * seconds;
    sim->yaw_deg = angle >= 180.0f ? angle - 360.0f :
                   angle < -180.0f ? angle + 360.0f : angle;
}

void DollyBotSim_SetEnabled(DollyBotSim *sim, bool enabled, uint32_t now_ms)
{
    if (sim->enabled == enabled) {
        return;
    }

    sim->enabled = enabled;
    sim->mode = IDLE;
    sim->calibrated = false;
    sim->point_index = 0U;
    sim->motion_seq = 0U;
    sim->x_mm = 0.0f;
    sim->y_mm = 0.0f;
    sim->yaw_deg = 0.0f;
    sim->gimbal = (DollyBotGimbal){0};
    sim->last_reply.length = 0U;
    StopMotion(sim);
    sim->status_ms = now_ms - IDLE_STATUS_MS;
}

void DollyBotSim_Update(DollyBotSim *sim, uint32_t now_ms)
{
    if (sim->session == 0U) {
        return;
    }
    if (now_ms - sim->last_contact_ms >= LINK_IDLE_MS) {
        *sim = (DollyBotSim){.enabled = sim->enabled};
        return;
    }

    const uint32_t dt = now_ms - sim->updated_ms;
    if (sim->mode == PUSH && dt != 0U) {
        // Scripted push trajectory simulates external movement with the drive stopped.
        IntegratePose(sim, dt, 0.0f, 180.0f, 20.0f);
    } else if (IsMoving(sim)) {
        const uint32_t age_at_update = sim->updated_ms - sim->motion_ms;
        const uint32_t remaining = age_at_update < MOTION_MS ? MOTION_MS - age_at_update : 0U;
        if (sim->calibrated && remaining != 0U && dt != 0U) {
            IntegratePose(sim, dt < remaining ? dt : remaining, sim->motion.strafe * 0.2f,
                          sim->motion.forward * 0.2f, sim->motion.rotation * 0.09f);
        }
        if (now_ms - sim->motion_ms >= MOTION_MS) {
            StopMotion(sim);
            sim->motion_timeout = true;
        }
    }
    sim->updated_ms = now_ms;
}

static void WritePose(const DollyBotSim *sim, uint32_t now_ms, uint8_t *payload)
{
    WriteU32(payload, now_ms - sim->started_ms);
    WriteU32(payload + 4, sim->calibrated ? sim->frame_id : 0U);
    WriteU32(payload + 8, (uint32_t)(int32_t)sim->x_mm);
    WriteU32(payload + 12, (uint32_t)(int32_t)sim->y_mm);
    WriteU16(payload + 16, (uint16_t)(int16_t)(sim->yaw_deg * 100.0f));
    WriteU16(payload + 18, (uint16_t)sim->gimbal.yaw_cdeg);
    WriteU16(payload + 20, (uint16_t)sim->gimbal.pitch_cdeg);
}

static void MakeAck(DollyBotSimReply *reply, const DollyBotFrame *frame, uint8_t result, uint32_t value)
{
    reply->type = ACK;
    reply->seq = frame->seq;
    reply->length = 6;
    reply->payload[0] = frame->type;
    reply->payload[1] = result;
    WriteU32(reply->payload + 2, value);
}

static void RunTeachingCommand(DollyBotSim *sim, const DollyBotFrame *frame, uint32_t now_ms,
                               DollyBotSimReply *reply)
{
    MakeAck(reply, frame, OK, 0U);
    switch (frame->type) {
    case CALIBRATE:
        if (sim->mode != IDLE || IsMoving(sim)) {
            reply->payload[1] = BAD_STATE;
        } else {
            sim->calibrated = true;
            sim->frame_id = NextId(sim->frame_id);
            sim->point_index = 0;
            sim->x_mm = 0.0f;
            sim->y_mm = 0.0f;
            sim->yaw_deg = 0.0f;
            sim->status_ms = now_ms - STATUS_MS;
            WriteU32(reply->payload + 2, sim->frame_id);
        }
        break;

    case TEACH_BEGIN:
        if (frame->payload[0] < CONTINUOUS || frame->payload[0] > PUSH) {
            reply->payload[1] = BAD_ARGUMENT;
        } else if (!sim->calibrated) {
            reply->payload[1] = NOT_CALIBRATED;
        } else if (ReadU32(frame->payload + 1) != sim->frame_id) {
            reply->payload[1] = FRAME_MISMATCH;
        } else if (sim->mode != IDLE) {
            reply->payload[1] = BAD_STATE;
        } else {
            sim->mode = frame->payload[0];
            sim->teach_id = NextId(sim->teach_id);
            sim->point_index = 0;
            sim->status_ms = now_ms - STATUS_MS;
            if (sim->mode == PUSH) {
                StopMotion(sim);
            }
            WriteU32(reply->payload + 2, sim->teach_id);
        }
        break;

    case TEACH_END:
        if (sim->mode == IDLE || ReadU32(frame->payload) != sim->teach_id) {
            reply->payload[1] = BAD_STATE;
        } else {
            sim->mode = IDLE;
            WriteU32(reply->payload + 2, sim->point_index);
        }
        break;

    case TAKE_POINT:
        if (sim->mode != WAYPOINT || ReadU32(frame->payload) != sim->teach_id) {
            reply->payload[1] = BAD_STATE;
        } else {
            reply->type = POINT;
            reply->length = 30;
            WriteU32(reply->payload, sim->teach_id);
            WriteU32(reply->payload + 4, ++sim->point_index);
            WritePose(sim, now_ms, reply->payload + 8);
        }
        break;
    }
}

bool DollyBotSim_HandleFrame(DollyBotSim *sim, const DollyBotFrame *frame, uint32_t now_ms,
                             DollyBotSimReply *reply)
{
    DollyBotSim_Update(sim, now_ms);
    if (frame->type == DOLLYBOT_TYPE_HELLO && frame->payload_length == 0U) {
        if (frame->session != sim->session) {
            *sim = (DollyBotSim){
                .enabled = sim->enabled,
                .session = frame->session,
                .started_ms = now_ms,
                .updated_ms = now_ms,
                .status_ms = now_ms - IDLE_STATUS_MS,
            };
        }
        sim->last_contact_ms = now_ms;
        return false;
    }
    if (frame->session != sim->session) {
        return false;
    }

    sim->last_contact_ms = now_ms;
    switch (frame->type) {
    case DOLLYBOT_TYPE_STOP:
        if (frame->payload_length == 0U) {
            StopMotion(sim);
        }
        return false;

    case DOLLYBOT_TYPE_MOTION:
        if (sim->enabled && sim->mode != PUSH && DollyBotFrame_DecodeMotion(frame, &sim->motion)) {
            sim->motion_ms = now_ms;
            sim->motion_seq = frame->seq;
            sim->motion_timeout = false;
        }
        return false;

    case DOLLYBOT_TYPE_GIMBAL:
        if (sim->enabled) {
            (void)DollyBotFrame_DecodeGimbal(frame, &sim->gimbal);
        }
        return false;

    default:
        break;
    }

    uint16_t expected;
    switch (frame->type) {
    case CALIBRATE: expected = 0; break;
    case TEACH_BEGIN: expected = 5; break;
    case TEACH_END:
    case TAKE_POINT: expected = 4; break;
    default: return false;
    }
    if (reply == NULL) {
        return false;
    }
    if (frame->payload_length != expected) {
        MakeAck(reply, frame, BAD_ARGUMENT, 0U);
        return true;
    }
    if (!sim->enabled) {
        MakeAck(reply, frame, UNSUPPORTED, 0U);
        return true;
    }

    // The app serializes these operations and retries a request with the same sequence.
    if (sim->last_reply.length != 0U && sim->last_reply.seq == frame->seq &&
        now_ms - sim->reply_ms < RETRY_MS) {
        if (sim->request_type == frame->type && sim->request_length == expected &&
            (expected == 0U || memcmp(sim->request, frame->payload, expected) == 0)) {
            *reply = sim->last_reply;
        } else {
            MakeAck(reply, frame, BAD_ARGUMENT, 0U);
        }
        return true;
    }

    *reply = (DollyBotSimReply){0};
    RunTeachingCommand(sim, frame, now_ms, reply);
    sim->last_reply = *reply;
    sim->reply_ms = now_ms;
    sim->request_length = expected;
    sim->request_type = frame->type;
    if (expected != 0U) {
        memcpy(sim->request, frame->payload, expected);
    }
    return true;
}

bool DollyBotSim_NextStatus(DollyBotSim *sim, uint32_t now_ms, DollyBotSimReply *reply)
{
    const uint32_t interval = sim->enabled ? STATUS_MS : IDLE_STATUS_MS;
    if (sim->session == 0U || now_ms - sim->status_ms < interval) {
        return false;
    }

    if (sim->mode == CONTINUOUS || sim->mode == PUSH) {
        ++sim->point_index;
    }
    sim->status_ms = now_ms;
    reply->type = STATUS;
    reply->seq = ++sim->status_seq;
    reply->length = DOLLYBOT_SIM_MAX_PAYLOAD;
    WritePose(sim, now_ms, reply->payload);
    reply->payload[22] = sim->mode;
    reply->payload[23] = (sim->calibrated ? 1U : 0U) | (sim->motion_timeout ? 2U : 0U);
    WriteU32(reply->payload + 24, sim->teach_id);
    WriteU32(reply->payload + 28, sim->point_index);
    WriteU16(reply->payload + 32, sim->motion_seq);
    return true;
}

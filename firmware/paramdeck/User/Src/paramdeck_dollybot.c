#include "paramdeck_dollybot.h"

#include "dollybot_sim.h"
#include "paramdeck_car.h"
#include "usart.h"

enum {
    RX_CAPACITY = 512,
    RX_MASK = RX_CAPACITY - 1,
    FRAME_IDLE_MS = 30,
    TX_DEPTH = 8,
};

typedef struct {
    uint8_t bytes[DOLLYBOT_SIM_MAX_FRAME];
    uint16_t length;
} TxFrame;

bool PdDollyBot_VirtualPoseEnabled;

static DollyBotSim g_sim;
static TxFrame g_tx[TX_DEPTH];
static TxFrame g_tx_active;
static unsigned g_tx_head;
static unsigned g_tx_count;

static uint8_t g_uart_byte;
static volatile uint8_t g_rx[RX_CAPACITY];
static volatile uint16_t g_rx_head;
static volatile uint16_t g_rx_tail;
static volatile uint32_t g_rx_last_ms;
static volatile uint32_t g_rx_bytes;
static volatile uint32_t g_rx_errors;
static volatile bool g_rx_lost;
static DollyBotParser g_parser;
static PdDollyBotSnapshot g_snapshot;

static void QueueReply(const DollyBotSimReply *reply)
{
    const unsigned tail = (g_tx_head + g_tx_count) % TX_DEPTH;
    TxFrame *frame = &g_tx[tail];
    frame->length = (uint16_t)DollyBotFrame_Encode(reply->type, reply->seq, g_sim.session,
        reply->payload, reply->length, frame->bytes, sizeof(frame->bytes));
    if (frame->length != 0U) {
        ++g_tx_count;
    }
}

static void SendPending(void)
{
    if (g_tx_count == 0U || huart3.gState != HAL_UART_STATE_READY) {
        return;
    }

    g_tx_active = g_tx[g_tx_head];
    if (HAL_UART_Transmit_IT(&huart3, g_tx_active.bytes, g_tx_active.length) == HAL_OK) {
        g_tx_head = (g_tx_head + 1U) % TX_DEPTH;
        --g_tx_count;
    }
}

static void SetSession(PdDollyBotSnapshot *snapshot, uint32_t session)
{
    if (snapshot->session != session) {
        snapshot->session = session;
        snapshot->motion = (PdDollyBotMotion){0};
        snapshot->gimbal = (PdDollyBotGimbal){0};
        ++snapshot->revision;
    }
}

static void HandleFrame(const DollyBotFrame *frame, void *context)
{
    const uint32_t old_session = g_sim.session;
    DollyBotSimReply reply;
    DollyBotSimReply *output = g_tx_count < TX_DEPTH ? &reply : NULL;
    const bool has_reply = DollyBotSim_HandleFrame(&g_sim, frame, HAL_GetTick(), output);
    if (g_sim.session != old_session) {
        g_tx_count = 0U;
    }
    if (has_reply) {
        QueueReply(&reply);
    }

    PdDollyBotSnapshot *snapshot = context;
    ++snapshot->valid_frames;
    ++snapshot->revision;

    switch (frame->type) {
    case DOLLYBOT_TYPE_HELLO:
        if (frame->payload_length == 0U) {
            SetSession(snapshot, frame->session);
        }
        break;

    case DOLLYBOT_TYPE_MOTION: {
        DollyBotMotion motion;
        if (DollyBotFrame_DecodeMotion(frame, &motion)) {
            SetSession(snapshot, frame->session);
            snapshot->motion = (PdDollyBotMotion){
                .strafe = motion.strafe,
                .forward = motion.forward,
                .rotation = motion.rotation,
                .seq = frame->seq,
                .valid = true,
            };
        }
        break;
    }

    case DOLLYBOT_TYPE_GIMBAL: {
        DollyBotGimbal gimbal;
        if (DollyBotFrame_DecodeGimbal(frame, &gimbal)) {
            SetSession(snapshot, frame->session);
            snapshot->gimbal = (PdDollyBotGimbal){
                .yaw_cdeg = gimbal.yaw_cdeg,
                .pitch_cdeg = gimbal.pitch_cdeg,
                .seq = frame->seq,
                .valid = true,
            };
        }
        break;
    }

    default:
        break;
    }
}

bool PdDollyBot_Init(void)
{
    if (!PdCar_Init()) return false;
    HAL_NVIC_SetPriority(USART3_IRQn, 5U, 0U);
    __HAL_UART_CLEAR_OREFLAG(&huart3);
    if (HAL_UART_Receive_IT(&huart3, &g_uart_byte, 1U) != HAL_OK) {
        return false;
    }
    HAL_NVIC_EnableIRQ(USART3_IRQn);
    return true;
}

static void MarkRxLoss(void)
{
    ++g_rx_errors;
    g_rx_lost = true;
}

static void ArmReceiver(void)
{
    if (HAL_UART_Receive_IT(&huart3, &g_uart_byte, 1U) != HAL_OK) {
        MarkRxLoss();
    }
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *uart)
{
    if (uart == &huart2) {
        PdCar_Rx(uart->ErrorCode != HAL_UART_ERROR_NONE);
        return;
    }
    if (uart != &huart3 || uart->ErrorCode != HAL_UART_ERROR_NONE) {
        return;
    }

    const uint16_t head = g_rx_head;
    const uint16_t next = (head + 1U) & RX_MASK;
    ++g_rx_bytes;
    if (next == g_rx_tail) {
        MarkRxLoss();
    } else {
        g_rx_last_ms = HAL_GetTick();
        g_rx[head] = g_uart_byte;
        g_rx_head = next;
    }
    ArmReceiver();
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *uart)
{
    if (uart == &huart2) {
        PdCar_Rx(true);
        return;
    }
    if (uart == &huart3) {
        MarkRxLoss();
        if (uart->RxState == HAL_UART_STATE_READY) {
            ArmReceiver();
        }
    }
}

void PdDollyBot_Update(void)
{
    PdCar_Service();
    const uint32_t now_ms = HAL_GetTick();
    const uint32_t old_session = g_sim.session;
    if (g_sim.enabled != PdDollyBot_VirtualPoseEnabled) {
        DollyBotSim_SetEnabled(&g_sim, PdDollyBot_VirtualPoseEnabled, now_ms);
        g_tx_count = 0U;
    }
    DollyBotSim_Update(&g_sim, now_ms);
    if (g_sim.session != old_session) {
        g_tx_count = 0U;
    }

    if (g_rx_lost) {
        const uint32_t primask = __get_PRIMASK();
        __disable_irq();
        g_rx_tail = g_rx_head;
        g_rx_lost = false;
        if (huart3.RxState == HAL_UART_STATE_READY) {
            __HAL_UART_CLEAR_OREFLAG(&huart3);
            ArmReceiver();
        }
        __set_PRIMASK(primask);
        DollyBotParser_DiscardPartial(&g_parser);
    }

    // Snapshot the producer index so UART traffic cannot starve the UI loop.
    const uint16_t end = g_rx_head;
    while (g_rx_tail != end && !g_rx_lost) {
        const uint16_t tail = g_rx_tail;
        const uint8_t byte = g_rx[tail];
        g_rx_tail = (tail + 1U) & RX_MASK;
        DollyBotParser_FeedByte(&g_parser, byte, HandleFrame, &g_snapshot);
    }

    const uint32_t last_ms = g_rx_last_ms;
    if (g_rx_tail == g_rx_head && HAL_GetTick() - last_ms >= FRAME_IDLE_MS) {
        DollyBotParser_DiscardPartial(&g_parser);
    }

    g_snapshot.revision += g_parser.crc_errors - g_snapshot.crc_errors;
    g_snapshot.crc_errors = g_parser.crc_errors;

    const uint32_t rx_bytes = g_rx_bytes;
    const uint32_t rx_errors = g_rx_errors;
    if (g_snapshot.rx_bytes != rx_bytes || g_snapshot.rx_errors != rx_errors) {
        g_snapshot.rx_bytes = rx_bytes;
        g_snapshot.rx_errors = rx_errors;
        ++g_snapshot.revision;
    }

    // Queue periodic data behind replies so the sample count follows UART order.
    DollyBotSimReply status;
    if (g_tx_count == 0U && DollyBotSim_NextStatus(&g_sim, HAL_GetTick(), &status)) {
        QueueReply(&status);
    }
    SendPending();
}

const PdDollyBotSnapshot *PdDollyBot_GetSnapshot(void)
{
    return &g_snapshot;
}

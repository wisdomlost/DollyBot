#include "dollybot_protocol.h"
#include "driver/uart.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "vofa_wifi.h"
#include "app_link.h"

enum { TX_PIN = 17, RX_PIN = 18 };
static const uart_port_t port = UART_NUM_1;
static const char *const tag = "s3_vofa";

static void forward(const uint8_t *frame, size_t n, uint8_t type, bool new_session)
{
    (void)type;
    (void)new_session;
    uart_write_bytes(port, frame, n);
}

void app_main(void)
{
    // Keep existing NVS intact on error. Never erase the board automatically.
    esp_err_t err = nvs_flash_init();
    if (err != ESP_OK) {
        ESP_LOGE(tag, "NVS init failed: %s", esp_err_to_name(err));
        return;
    }
    const uart_config_t uart = {
        .baud_rate = 115200,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    ESP_ERROR_CHECK(uart_param_config(port, &uart));
    ESP_ERROR_CHECK(uart_set_pin(port, TX_PIN, RX_PIN, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
    ESP_ERROR_CHECK(uart_driver_install(port, 2048, 256, 0, NULL, 0));
    ESP_LOGI(tag, "VOFA+ telemetry and finite tests. UART1 TX=%d RX=%d 115200 8N1", TX_PIN, RX_PIN);
    ESP_ERROR_CHECK(vofa_wifi_start());

    // A single producer serializes App frames and the independent VOFA+ channel.
    static dollybot_protocol_t bridge = {.tuning = vofa_wifi_publish};
    app_link_init();
    for (;;) {
        app_link_poll(&bridge, forward);
        uint8_t request[DOLLY_TUNING_SELECT_FRAME_SIZE];
        size_t len = vofa_wifi_next_request(request);
        if (len) uart_write_bytes(port, request, len);
        uint8_t data[256];
        int n = uart_read_bytes(port, data, sizeof(data), pdMS_TO_TICKS(10));
        if (n > 0) {
            if (!dollybot_feed_stm32(&bridge, data, (size_t)n))
                app_link_close(&bridge, forward);
        }
    }
}

set(bridge "../../esp32/main")
idf_component_register(
    SRCS "main.c" "app_link.c" "${bridge}/vofa_wifi.c" "${bridge}/vofa.c" "${bridge}/dollybot_protocol.c"
    INCLUDE_DIRS "${bridge}" "../../shared"
    PRIV_REQUIRES esp_driver_uart nvs_flash esp_event esp_netif esp_wifi lwip mbedtls esp_hw_support
    REQUIRED_IDF_TARGETS esp32s3)

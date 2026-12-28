/* Optional Android transport. Only a paired client may use the normal protocol.
 * Single owner: app_main. Never wait on a socket in the STM32 UART loop. */
#include "app_link.h"
#include "sdkconfig.h"
#include "esp_log.h"
#include "esp_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "mbedtls/md.h"
#include "mbedtls/constant_time.h"
#include <errno.h>
#include <fcntl.h>
#include <string.h>

enum { PORT = 9001, PROOF_BYTES = 32 };
static const char key[] = CONFIG_DOLLY_APP_KEY;
static int server = -1, peer = -1;
static TickType_t last_rx;
static bool paired;
static uint8_t expected[PROOF_BYTES], proof[PROOF_BYTES];
static size_t used;

void app_link_init(void)
{
    if (!key[0]) return;
    if (strlen(key) < 16 || strlen(key) > 63 || strspn(key,
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_") != strlen(key)) {
        ESP_LOGE("app", "Invalid key: use 16-63 letters, digits, - or _");
        return;
    }
    struct sockaddr_in addr = {.sin_family = AF_INET, .sin_port = htons(PORT),
                               .sin_addr.s_addr = htonl(INADDR_ANY)};
    server = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (server < 0 || fcntl(server, F_SETFL, O_NONBLOCK) < 0 ||
        bind(server, (struct sockaddr *)&addr, sizeof(addr)) != 0 || listen(server, 1) != 0) {
        if (server >= 0) close(server);
        server = -1;
        ESP_LOGE("app", "Cannot start Android link");
    }
}

void app_link_close(dollybot_protocol_t *bridge, dollybot_forward_fn forward)
{
    if (peer >= 0) close(peer);
    peer = -1;
    paired = false;
    used = 0;
    dollybot_close_session(bridge->session, forward);
    /* Keep the independent UART telemetry decoder and callback. */
    bridge->session = 0;
    bridge->app_rx.length = bridge->reply_count = bridge->reply_head = 0;
}

static bool challenge(void)
{
    int one = 1;
    if (fcntl(peer, F_SETFL, O_NONBLOCK) < 0) return false;
    setsockopt(peer, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
    uint8_t nonce[PROOF_BYTES];
    esp_fill_random(nonce, sizeof(nonce));
    const mbedtls_md_info_t *sha = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    if (!sha || mbedtls_md_hmac(sha, (const uint8_t *)key, strlen(key),
                                nonce, sizeof(nonce), expected) != 0)
        return false;
    return send(peer, nonce, sizeof(nonce), 0) == sizeof(nonce);
}

void app_link_poll(dollybot_protocol_t *bridge, dollybot_forward_fn forward)
{
    if (server < 0) return;
    TickType_t now = xTaskGetTickCount();
    if (peer < 0) {
        peer = accept(server, NULL, NULL);
        if (peer < 0) return;
        last_rx = now;
        if (!challenge()) app_link_close(bridge, forward);
        return;
    }
    if (now - last_rx >= pdMS_TO_TICKS(2500)) {
        app_link_close(bridge, forward);
        return;
    }
    uint8_t buf[256];
    int n = paired ? recv(peer, buf, sizeof(buf), 0)
                   : recv(peer, proof + used, sizeof(proof) - used, 0);
    if (n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) {
        app_link_close(bridge, forward);
        return;
    }
    if (!paired) {
        if (n <= 0) return;
        used += n;
        if (used < sizeof(proof)) return;
        if (mbedtls_ct_memcmp(expected, proof, sizeof(proof)) != 0 || send(peer, "K", 1, 0) != 1) {
            app_link_close(bridge, forward);
            return;
        }
        paired = true;
        last_rx = now;
        return;
    }
    if (n > 0) {
        last_rx = now;
        if (!dollybot_feed(bridge, buf, n, forward)) {
            app_link_close(bridge, forward);
            return;
        }
    }
    size_t len;
    while ((len = dollybot_next_frame(bridge, buf)) != 0) {
        /* A missing or partial frame must not leave a running session behind. */
        if (send(peer, buf, len, 0) != (int)len) {
            app_link_close(bridge, forward);
            return;
        }
    }
}

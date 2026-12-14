/**
 * @file    wifi_app.c
 * @brief   Wi-Fi connection, status web page and ntfy push notification
 *          (Person B: LaShae Clarke).
 *
 * Based on ST's WiFi_HTTP_Server example for the B-L4S5I-IOT01A
 * (Copyright (c) 2017 STMicroelectronics, provided AS-IS), with LaShae's
 * LaundryLink additions: hard-coded network login, the Washer 1 status page,
 * and the ntfy.sh notification. Merged into the CMake project with these
 * changes:
 *   - the login comes from Inc/wifi_secrets.h (git-ignored), not main.c
 *   - while waiting for a browser it calls app_poll() (main.c), which feeds
 *     the real state machine; the sensor itself runs in the TIM6 interrupt
 *   - it notifies on laundry_notify_due(), i.e. only CLAIMED cycles
 *     (set NOTIFY_ONLY_CLAIMED to 0 to notify on every cycle)
 *   - the page also shows how long the washer has been running and whether
 *     the load is claimed
 *   - if Wi-Fi is not set up or fails, the sensor keeps running and it
 *     retries every WIFI_RETRY_SEC
 *   - log lines start with '#' so the CSV logger shows but does not save them
 *   - removed the example's temperature sensor, flash-stored login, LED
 *     radio buttons and stop-server form
 */
#include <stdio.h>
#include <string.h>
#include "main.h"
#include "app.h"
#include "laundry.h"
#include "wifi_app.h"
#include "wifi.h"
#include "es_wifi_io.h"

#if __has_include("wifi_secrets.h")
#include "wifi_secrets.h"
#else
#error "Missing Inc/wifi_secrets.h: copy Inc/wifi_secrets_template.h to Inc/wifi_secrets.h and fill in your Wi-Fi network"
#endif

/* ---- Settings ------------------------------------------------------------ */
#define PORT                80
#define SERVER_SOCKET       0
#define NTFY_SOCKET         1     /* socket 0 is the web server */
#define NTFY_TOPIC          "laundrylink-team10-dorma-washer1"
#define NOTIFY_ONLY_CLAIMED 1     /* 1: claim button decides; 0: notify every cycle */

#define WIFI_WRITE_TIMEOUT  10000
#define WIFI_READ_TIMEOUT   2000
#define WIFI_WAIT_MS        1000  /* browser wait between app_poll() calls */
#define WIFI_IP_WAIT_SEC    15
#define WIFI_RETRY_SEC      60

#define LOG(...)  printf(__VA_ARGS__)

static uint8_t ip_addr[4];
static uint8_t http[1024];

/* ---- Connect ------------------------------------------------------------- */

static int wifi_start(void)
{
    uint8_t mac[6];

    if (WIFI_Init() != WIFI_STATUS_OK) {
        LOG("# wifi: ERROR module did not start\r\n");
        return -1;
    }
    if (WIFI_GetMAC_Address(mac, sizeof(mac)) != WIFI_STATUS_OK) {
        LOG("# wifi: ERROR cannot read MAC address\r\n");
        return -1;
    }
    LOG("# wifi: module started, MAC %02X:%02X:%02X:%02X:%02X:%02X\r\n",
        mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    return 0;
}

static int wifi_connect(void)
{
    if (wifi_start() != 0) {
        return -1;
    }

    LOG("# wifi: connecting to %s\r\n", WIFI_SSID);
    if (WIFI_Connect(WIFI_SSID, WIFI_PASSWORD, WIFI_SECURITY) != WIFI_STATUS_OK) {
        LOG("# wifi: ERROR not connected (check the name, password, and that it is 2.4 GHz WPA2)\r\n");
        return -1;
    }

    /* The IP address can take a few seconds to arrive. */
    memset(ip_addr, 0, sizeof(ip_addr));
    for (int i = 0; i < WIFI_IP_WAIT_SEC; i++) {
        WIFI_GetIP_Address(ip_addr, sizeof(ip_addr));
        if (ip_addr[0] != 0) {
            break;
        }
        app_poll();
        HAL_Delay(1000);
    }
    if (ip_addr[0] == 0) {
        LOG("# wifi: ERROR connected but got no IP address\r\n");
        return -1;
    }
    LOG("# wifi: connected, status page at http://%d.%d.%d.%d\r\n",
        ip_addr[0], ip_addr[1], ip_addr[2], ip_addr[3]);
    return 0;
}

static int server_start(void)
{
    if (WIFI_StartServer(SERVER_SOCKET, WIFI_TCP_PROTOCOL, 1, "", PORT) != WIFI_STATUS_OK) {
        LOG("# wifi: ERROR cannot start web server\r\n");
        return -1;
    }
    return 0;
}

/* ---- Status page --------------------------------------------------------- */

static WIFI_Status_t send_web_page(void)
{
    char line[96];
    uint16_t sent;
    machine_state_t s = laundry_get_state();

    strcpy((char *)http, "HTTP/1.0 200 OK\r\nContent-Type: text/html\r\nPragma: no-cache\r\n\r\n");
    strcat((char *)http, "<html>\r\n<head>\r\n<meta http-equiv=\"refresh\" content=\"10\">\r\n");
    strcat((char *)http, "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\r\n");
    strcat((char *)http, "<title>Laundry Link</title>\r\n</head>\r\n<body>\r\n");
    strcat((char *)http, "<h2>Laundry Link</h2>\r\n<hr>\r\n");
    strcat((char *)http, "<p><strong>Washer: </strong>1</p>\r\n");

    /* Report state of machine as BUSY, FREE or DONE */
    snprintf(line, sizeof(line), "<p><strong>Status: </strong>%s</p>\r\n", app_state_name(s));
    strcat((char *)http, line);

    if (s == MACHINE_BUSY) {
        snprintf(line, sizeof(line), "<p>Running %lu min, %s</p>\r\n",
                 (unsigned long)(laundry_get_elapsed_sec() / 60u),
                 laundry_is_claimed() ? "claimed" : "not claimed");
        strcat((char *)http, line);
    } else if (laundry_get_last_cycle_sec() > 0u) {
        snprintf(line, sizeof(line), "<p>Last cycle: %lu min</p>\r\n",
                 (unsigned long)(laundry_get_last_cycle_sec() / 60u));
        strcat((char *)http, line);
    }

    strcat((char *)http, "</body>\r\n</html>\r\n");

    uint16_t len = (uint16_t)strlen((char *)http);
    WIFI_Status_t ret = WIFI_SendData(SERVER_SOCKET, http, len, &sent, WIFI_WRITE_TIMEOUT);
    if (ret == WIFI_STATUS_OK && sent != len) {
        ret = WIFI_STATUS_ERROR;
    }
    return ret;
}

/* Answer one browser request with the status page. */
static void serve_client(void)
{
    static uint8_t req[1024];
    uint16_t len = 0;

    if (WIFI_ReceiveData(SERVER_SOCKET, req, sizeof(req) - 1u, &len, WIFI_READ_TIMEOUT) != WIFI_STATUS_OK
        || len == 0) {
        return;  /* client closed the connection */
    }
    req[len] = 0;
    if (strstr((char *)req, "GET") || strstr((char *)req, "POST")) {
        if (send_web_page() != WIFI_STATUS_OK) {
            LOG("# wifi: ERROR cannot send web page\r\n");
        }
    }
}

/* ---- Notification -------------------------------------------------------- */

/* Send a notification with ntfy.sh to everyone subscribed to the topic. */
static void send_notification(const char *topic, const char *msg)
{
    uint8_t ip[4];
    uint16_t sent;
    static char req[320];

    if (WIFI_GetHostAddress("ntfy.sh", ip, sizeof(ip)) != WIFI_STATUS_OK) {
        LOG("# ntfy: DNS lookup failed\r\n");
        return;
    }
    if (WIFI_OpenClientConnection(NTFY_SOCKET, WIFI_TCP_PROTOCOL, "ntfy", ip, 80, 0) != WIFI_STATUS_OK) {
        LOG("# ntfy: connection failed\r\n");
        return;
    }

    int len = snprintf(req, sizeof(req),
                       "POST /%s HTTP/1.1\r\n"
                       "Host: ntfy.sh\r\n"
                       "Content-Type: text/plain\r\n"
                       "Content-Length: %u\r\n"
                       "Connection: close\r\n\r\n"
                       "%s",
                       topic, (unsigned)strlen(msg), msg);

    WIFI_SendData(NTFY_SOCKET, (uint8_t *)req, (uint16_t)len, &sent, WIFI_WRITE_TIMEOUT);
    WIFI_CloseClientConnection(NTFY_SOCKET);
    LOG("# ntfy: sent to %s\r\n", topic);
}

static uint8_t notification_due(void)
{
#if NOTIFY_ONLY_CLAIMED
    return laundry_notify_due();
#else
    return laundry_cycle_just_finished();
#endif
}

/* Returns 1 if a notification was sent (the server was restarted). */
static int check_laundry_events(void)
{
    app_poll();  /* state machine, CSV, button */

    if (!notification_due()) {
        return 0;
    }

    char msg[96];
    snprintf(msg, sizeof(msg), "Washer 1 is done (%lu min) - please collect your clothes.",
             (unsigned long)(laundry_get_last_cycle_sec() / 60u));

    /* LaShae: the web server stopped updating after an ntfy request, so stop
     * it, send, then reset the module and start the server again. */
    WIFI_StopServer(SERVER_SOCKET);
    LOG("# ntfy: load finished, sending notification\r\n");
    send_notification(NTFY_TOPIC, msg);

    LOG("# wifi: restarting after notification\r\n");
    if (wifi_connect() == 0 && server_start() == 0) {
        LOG("# wifi: web server restarted\r\n");
    } else {
        LOG("# wifi: ERROR restart failed\r\n");
    }
    return 1;
}

/* ---- Main loop ----------------------------------------------------------- */

/* Keep the sensor running for `sec` seconds without Wi-Fi. */
static void run_offline(uint32_t sec)
{
    uint32_t start = HAL_GetTick();
    while ((HAL_GetTick() - start) < sec * 1000u) {
        app_poll();
        if (notification_due()) {
            LOG("# ntfy: not sent, Wi-Fi is not connected\r\n");
        }
    }
}

static uint8_t secrets_filled_in(void)
{
    return strcmp(WIFI_SSID, "your-network-name") != 0;
}

void wifi_app_run(void)
{
    if (!secrets_filled_in()) {
        LOG("# wifi: not set up, fill in Inc/wifi_secrets.h and reflash; running without Wi-Fi\r\n");
        for (;;) {
            run_offline(3600u);
        }
    }

    for (;;) {
        if (wifi_connect() != 0 || server_start() != 0) {
            LOG("# wifi: retrying in %u s\r\n", (unsigned)WIFI_RETRY_SEC);
            run_offline(WIFI_RETRY_SEC);
            continue;
        }

        for (;;) {
            uint8_t remote_ip[4];
            uint16_t remote_port;

            while (WIFI_WaitServerConnection(SERVER_SOCKET, WIFI_WAIT_MS, remote_ip,
                                             sizeof(remote_ip), &remote_port) != WIFI_STATUS_OK) {
                check_laundry_events();
            }

            serve_client();
            if (WIFI_CloseServerConnection(SERVER_SOCKET) != WIFI_STATUS_OK) {
                LOG("# wifi: ERROR cannot close browser connection, restarting\r\n");
                break;
            }
        }
    }
}

/* ---- Interrupt hooks for the Wi-Fi module -------------------------------- */

/* EXTI line 1 is the module's "data ready" pin (PE1). The user button is
 * read by polling (ui.c), so it needs no case here. */
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
    if (GPIO_Pin == GPIO_PIN_1) {
        SPI_WIFI_ISR();
    }
}

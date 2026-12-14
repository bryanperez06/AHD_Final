/**
 * @file    wifi_app.h
 * @brief   Wi-Fi, status web page and ntfy notification (Person B).
 */
#ifndef WIFI_APP_H
#define WIFI_APP_H

/**
 * Join the network from wifi_secrets.h, serve the status page on port 80,
 * and send the ntfy notification when a claimed cycle ends. Never returns.
 * If Wi-Fi is not set up or cannot connect, keeps the sensor running and
 * retries every WIFI_RETRY_SEC seconds.
 */
void wifi_app_run(void);

#endif /* WIFI_APP_H */

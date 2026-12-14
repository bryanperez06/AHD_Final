/**
 * @file    wifi_secrets_template.h
 * @brief   Template for the Wi-Fi login. Do NOT put real values in this file.
 *
 * Copy it to Inc/wifi_secrets.h (git-ignored, so it never goes to GitHub)
 * and fill in your own network there:
 *
 *     Copy-Item Inc\wifi_secrets_template.h Inc\wifi_secrets.h
 *
 * The board's Wi-Fi module (ISM43362) needs:
 *   - a 2.4 GHz network (it cannot see 5 GHz)
 *   - WPA2-Personal, i.e. a network name + password. School networks that ask
 *     for a username (WPA2-Enterprise, eduroam) do not work; use a phone
 *     hotspot there.
 *   - at most 32 characters each for the name and password
 */
#ifndef WIFI_SECRETS_H
#define WIFI_SECRETS_H

#define WIFI_SSID      "your-network-name"
#define WIFI_PASSWORD  "your-password"

/* WIFI_ECN_WPA2_PSK for almost every home router and phone hotspot.
 * Others: WIFI_ECN_OPEN, WIFI_ECN_WPA_PSK, WIFI_ECN_WPA_WPA2_PSK. */
#define WIFI_SECURITY  WIFI_ECN_WPA2_PSK

#endif /* WIFI_SECRETS_H */

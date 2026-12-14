/**
 * @file    app.h
 * @brief   Hooks main.c gives the Wi-Fi code (wifi_app.c).
 */
#ifndef APP_H
#define APP_H

#include "laundry.h"

/**
 * Do the pending once-per-second work: feed queued activity values to the
 * state machine, print the CSV lines, handle button claims. Call it whenever
 * the code is waiting (e.g. between WIFI_WaitServerConnection() timeouts).
 * Sampling runs in an interrupt, so calling it late only delays the output.
 */
void app_poll(void);

/** "FREE", "BUSY" or "DONE". */
const char *app_state_name(machine_state_t s);

#endif /* APP_H */

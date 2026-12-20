// Copyright 2026 XMOS LIMITED.
// This Software is subject to the terms of the XMOS Public Licence: Version 1.
#ifndef WIFI_APP_H_
#define WIFI_APP_H_

#include "wifi.h"
#include "spotify_app.h"

/** Connect to WiFi, and reconnect when the connection is lost. */
void wifi_app(client wifi_ctrl_if i_wifi, client interface wifi_signal_if i_signal);

#endif // WIFI_APP_H_

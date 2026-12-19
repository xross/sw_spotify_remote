// Copyright 2026 XMOS LIMITED.
// This Software is subject to the terms of the XMOS Public Licence: Version 1.

/* Connect to the network in wifi_credentials.h, reconnect when the
 * connection is lost, and report the signal strength to the display. */

#include <xs1.h>
#include "wifi.h"
#include "spotify_app.h"
#include "wifi_credentials.h"

#define DEBUG_UNIT APP
#include "debug_print.h"

#define RETRY_TICKS     (5 * XS1_TIMER_HZ)
#define SIGNAL_TICKS    (2 * XS1_TIMER_HZ)
#define SIGNAL_MARGIN   (3)     // dB past a level boundary before the bars change

/* Bars for an averaged signal, changing from the current bars only when the
 * signal is SIGNAL_MARGIN dB past the boundary, so the display does not
 * flicker when the signal sits on a boundary */
static int signal_bars(int rssi_dbm, int current)
{
  const int b = screen_wifi_bars(rssi_dbm);
  if (current < 0) {
    return b;
  }
  if (b > current && screen_wifi_bars(rssi_dbm - SIGNAL_MARGIN) > current) {
    return screen_wifi_bars(rssi_dbm - SIGNAL_MARGIN);
  }
  if (b < current && screen_wifi_bars(rssi_dbm + SIGNAL_MARGIN) < current) {
    return screen_wifi_bars(rssi_dbm + SIGNAL_MARGIN);
  }
  return current;
}

static int connect(client wifi_ctrl_if i_wifi)
{
  const char ssid[] = WIFI_SSID;
  const char key[] = WIFI_PASSWORD;
  debug_printf("WiFi: connecting to \"%s\"\n", ssid);
  return i_wifi.connect(ssid, sizeof(ssid) - 1, key, sizeof(key) - 1,
                        WIFI_SECURITY_AUTO) == WIFI_SUCCESS;
}

void wifi_app(client wifi_ctrl_if i_wifi, client interface wifi_signal_if i_signal)
{
  timer tmr, signal_tmr;
  unsigned retry_time, signal_time;
  int retry = 0;
  int connected = 0;
  int bars = -1;            // As last sent to the display
  int avg_x4 = 0;           // Average signal strength, in quarter dB; 0 when none yet

  i_signal.signal(bars);
  signal_tmr :> signal_time;

  while (1) {
    select {
      case i_wifi.event_ready():
        switch (i_wifi.get_event()) {
          case WIFI_EVENT_READY:
            if (!connect(i_wifi)) {
              retry = 1;
              tmr :> retry_time;
              retry_time += RETRY_TICKS;
            }
            break;
          case WIFI_EVENT_CONNECTED:
            debug_printf("WiFi: connected\n");
            connected = 1;
            break;
          case WIFI_EVENT_CONNECT_FAILED:
          case WIFI_EVENT_DISCONNECTED:
            debug_printf("WiFi: not connected, retrying in 5 s\n");
            connected = 0;
            avg_x4 = 0;
            if (bars != -1) {
              bars = -1;
              i_signal.signal(bars);
            }
            retry = 1;
            tmr :> retry_time;
            retry_time += RETRY_TICKS;
            break;
          default:
            break;
        }
        break;

      // Signal strength
      case signal_tmr when timerafter(signal_time + SIGNAL_TICKS) :> signal_time:
        if (connected) {
          wifi_status_t status;
          i_wifi.get_status(status);
          // 0 dBm: the WiFi device has not measured the signal yet
          if (status.state == WIFI_STATE_CONNECTED && status.rssi_dbm != 0) {
            // Average over about four readings
            avg_x4 = (avg_x4 == 0) ? status.rssi_dbm * 4 : avg_x4 + status.rssi_dbm - avg_x4 / 4;
            const int b = signal_bars(avg_x4 / 4, bars);
            if (b != bars) {
              debug_printf("WiFi: signal %d dBm, %d bars\n", avg_x4 / 4, b);
              bars = b;
              i_signal.signal(bars);
            }
          }
        }
        break;

      case retry => tmr when timerafter(retry_time) :> void:
        retry = 0;
        if (!connect(i_wifi)) {
          retry = 1;
          retry_time += RETRY_TICKS;
        }
        break;
    }
  }
}

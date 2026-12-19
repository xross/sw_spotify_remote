// Copyright 2026 XMOS LIMITED.
// This Software is subject to the terms of the XMOS Public Licence: Version 1.
#ifndef SPOTIFY_APP_H_
#define SPOTIFY_APP_H_

#include "tls.h"
#include "wifi.h"
#include <spi.h>
#include "screen.h"

/* Response states, the same values as in http_response.h */
#define HTTP_INCOMPLETE_RESPONSE  (0)
#define HTTP_COMPLETE_RESPONSE    (1)

/* Button commands sent from buttons() to spotify_app() */
#define BUTTON_PLAY_PAUSE   (1)
#define BUTTON_NEXT         (2)
#define BUTTON_PREVIOUS     (3)

/** Read the XK-EVK-XU316 buttons: button 0 is play/pause, button 1 is next,
 *  and holding button 1 for a second is previous. */
void buttons(in port p_buttons, chanend c_buttons);

/** Updates of the now-playing screen, from spotify_app() to display(). */
typedef interface display_if {
  void update(screen_state_t state);
  /** Album art has been downloaded: decode it (returns when decoded). */
  void art_ready(void);
} display_if;

/** WiFi signal updates, from wifi_app() to display(). */
typedef interface wifi_signal_if {
  /** bars: 0 to 4, or -1 when not connected. */
  void signal(int bars);
} wifi_signal_if;

/** Draw the now-playing screen on the SPI LCD. */
void display(server interface display_if i_display, server interface wifi_signal_if i_signal,
             client spi_master_if spi, out port p_ctrl);

/** The refresh token in flash, from spotify_app() to token_store(). */
typedef interface token_store_if {
  /** Copy the stored token for the credentials with this origin to token[]
   *  (NUL-terminated). Returns its length, or a TOKEN_STORE_ result
   *  (token_store.h). */
  int load(unsigned origin, char token[n], unsigned n);
  /** Store a token of len bytes. Returns 0 on success. */
  int save(unsigned origin, const char token[len], unsigned len);
} token_store_if;

/** Keep the refresh token in flash. Runs on the tile of wifi_wf200(), which
 *  shares the flash with it. */
void token_store(server interface token_store_if i_store);

/** The Spotify remote. */
void spotify_app(client tls_if i_tls, chanend c_buttons, client interface display_if i_display,
                 client interface token_store_if i_store);

/** Connect to WiFi, and reconnect when the connection is lost. */
void wifi_app(client wifi_ctrl_if i_wifi, client interface wifi_signal_if i_signal);

#endif // SPOTIFY_APP_H_

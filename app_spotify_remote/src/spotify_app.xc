// Copyright 2026 XMOS LIMITED.
// This Software is subject to the terms of the XMOS Public Licence: Version 1.

/*
 * Spotify remote task.
 *
 * Gets an access token from the refresh token, then polls the currently
 * playing item every 5 s (every 0.5 s while confirming a command, and just
 * after the current track should end) on a kept-alive connection to the Web
 * API, and sends playback commands from the screen or buttons. When
 * the album art changes, it downloads the image for the display.
 *
 * The refresh token is kept in flash by token_store(): it is loaded when the
 * network is ready, and saved after each change.
 */

#include <xs1.h>
#include <string.h>

#include "tls.h"
#include "spotify.h"
#include "spotify_app.h"
#include "token_store.h"

#define DEBUG_UNIT APP
#include "debug_print.h"

#define TICK_MS             (250)
#define RETRY_MS            (10000)
#define ART_IDLE_MS         (60000)  // Close the image connection after this long unused
#define REQUEST_MAX         (1024)
#define RECV_CHUNK          (512)
#define HTTPS_PORT          (443)
#define NO_REQUEST          (-1)

typedef enum {
  CONN_DOWN = 0,
  CONN_CONNECTING,
  CONN_IDLE,          // Connected, no request in progress
  CONN_BUSY           // Request sent, waiting for the response
} conn_state_t;

static uint8_t request[REQUEST_MAX];

/* Use the refresh token in flash, if there is one for the credentials in
 * spotify_credentials.h. Returns non-zero if the token in use is not in
 * flash, so must be saved. */
static int load_refresh_token(client interface token_store_if i_store)
{
  char token[TOKEN_STORE_MAX_LEN + 1];
  const int len = i_store.load(spotify_token_origin(), token, sizeof(token));
  if (len > 0) {
    spotify_set_refresh_token(token);
    debug_printf("Spotify: refresh token from flash\n");
    return 0;
  }
  if (len == TOKEN_STORE_ERROR) {
    debug_printf("Spotify: cannot read the token store in flash\n");
  } else if (len == TOKEN_STORE_OTHER) {
    debug_printf("Spotify: refresh token from spotify_credentials.h (new credentials)\n");
  } else {
    debug_printf("Spotify: refresh token from spotify_credentials.h\n");
  }
  return 1;
}

static void save_refresh_token(client interface token_store_if i_store)
{
  char token[TOKEN_STORE_MAX_LEN + 1];
  const unsigned len = spotify_get_refresh_token(token, sizeof(token));
  if (len == 0 || len > TOKEN_STORE_MAX_LEN ||
      i_store.save(spotify_token_origin(), token, len) != 0) {
    debug_printf("Spotify: cannot save the refresh token to flash\n");
  }
}

void spotify_app(client tls_if i_tls, client interface button_if i_buttons, client interface display_if i_display,
                 client interface token_store_if i_store)
{
  timer tmr;
  unsigned tick_time;
  unsigned now_ms = 0;           // Milliseconds since start

  int32_t token_conn = -1;
  conn_state_t token_state = CONN_DOWN;
  int token_failed = 0;          // Refresh token no longer valid: stop
  int token_to_save = 0;         // The refresh token in use is not in flash
  unsigned token_retry_ms = 0;

  int32_t api_conn = -1;
  conn_state_t api_state = CONN_DOWN;
  int api_request = NO_REQUEST;  // Request in progress
  unsigned api_argument = 0;
  int pending_cmd = NO_REQUEST;  // Playback command waiting to be sent
  unsigned pending_argument = 0;
  int retried_unauthorized = 0;
  unsigned next_poll_ms = 0;
  unsigned api_retry_ms = 0;

  int32_t art_conn = -1;
  conn_state_t art_state = CONN_DOWN;
  unsigned art_retry_ms = 0;
  char art_host[64];
  char art_conn_host[64];        // Host of the open image connection
  unsigned art_idle_ms = 0;      // When the image connection became idle
  unsigned art_start_ms = 0;     // When the download started, for timing
  unsigned tick_last;            // Timer value now_ms was last advanced to

  int ready = 0;                 // Network up and time known
  uint8_t data[RECV_CHUNK];

  unsigned shown_version = 0;    // Screen state version sent to the display

  spotify_init();
#if SPOTIFY_LINK_USB
  spotify_set_status(SCREEN_ICON_USB, "Connect USB\nTurn on Internet Sharing on the computer");
#else
  spotify_set_status(SCREEN_ICON_WIFI, "Connecting to WiFi");
#endif
  tmr :> tick_time;
  tick_last = tick_time;

  while (1) {
    // Milliseconds since start, from the timer
    {
      unsigned t;
      tmr :> t;
      const unsigned ms = (t - tick_last) / XS1_TIMER_KHZ;
      now_ms += ms;
      tick_last += ms * XS1_TIMER_KHZ;
    }

    // Show changes on the display
    const unsigned version = spotify_screen_version();
    if (version != shown_version) {
      screen_state_t state;
      spotify_get_screen(state, now_ms);
      i_display.update(state);
      shown_version = version;
    }

    control_t control = CONTROL_NONE;
    unsigned position = 0;
    select {
      // Tick
      case tmr when timerafter(tick_time + TICK_MS * XS1_TIMER_KHZ) :> tick_time:
        if (!ready) {
          tls_status_t status;
          i_tls.get_status(status);
          if (status.network_up && status.time_set) {
            ready = 1;
            token_to_save = load_refresh_token(i_store);
            spotify_set_status(SCREEN_ICON_SPOTIFY, "Connecting to Spotify");
            debug_printf("Spotify: network ready\n");
          }
        }
        break;

      case i_buttons.ready():
        control = i_buttons.get();
        break;

      case i_display.touch_ready():
        control = i_display.get_touch(position);
        break;

      // TLS events
      case i_tls.event_ready():
        int32_t conn;
        const tls_event_t event = i_tls.get_event(conn);
        const int is_token = (conn == token_conn && conn >= 0);
        const int is_api = (conn == api_conn && conn >= 0);
        const int is_art = (conn == art_conn && conn >= 0);

        if (event == TLS_EVENT_CONNECTED) {
          if (is_token) {
            const unsigned len = spotify_token_request(request, sizeof(request));
            spotify_response_start(SPOTIFY_RESP_TOKEN);
            (void)i_tls.send(conn, request, len);
            token_state = CONN_BUSY;
          } else if (is_api) {
            api_state = CONN_IDLE;
          } else if (is_art) {
            const unsigned len = spotify_art_request(request, sizeof(request));
            spotify_response_start(SPOTIFY_RESP_ART);
            (void)i_tls.send(conn, request, len);
            art_state = CONN_BUSY;
            debug_printf("Art: connected after %u ms\n", now_ms - art_start_ms);
          }

        } else if (event == TLS_EVENT_CONNECT_FAILED) {
          debug_printf("Spotify: connection failed (%d), retrying in %d s\n",
                       i_tls.get_error(conn), RETRY_MS / 1000);
          i_tls.close(conn);
          if (is_token) {
            token_conn = -1;
            token_state = CONN_DOWN;
            token_retry_ms = now_ms + RETRY_MS;
          } else if (is_api) {
            api_conn = -1;
            api_state = CONN_DOWN;
            api_retry_ms = now_ms + RETRY_MS;
          } else if (is_art) {
            art_conn = -1;
            art_state = CONN_DOWN;
            art_retry_ms = now_ms + RETRY_MS;
            spotify_art_retry();
          }

        } else if (event == TLS_EVENT_RECV_DATA || event == TLS_EVENT_CLOSED) {
          const unsigned which = is_token ? SPOTIFY_RESP_TOKEN : (is_art ? SPOTIFY_RESP_ART : SPOTIFY_RESP_API);
          int result = HTTP_INCOMPLETE_RESPONSE;
          const int busy = (is_token && token_state == CONN_BUSY) || (is_api && api_state == CONN_BUSY) ||
                           (is_art && art_state == CONN_BUSY);
          int32_t n;
          while ((n = i_tls.recv(conn, data, sizeof(data))) > 0) {
            if (busy) {
              result = spotify_response_feed(which, data, n);
            }
          }
          if (event == TLS_EVENT_CLOSED && busy && result == HTTP_INCOMPLETE_RESPONSE) {
            result = spotify_response_eof(which);
          }

          if (busy && result != HTTP_INCOMPLETE_RESPONSE) {
            if (is_art) {
              // Keep the connection for the next image if the server allows
              if (result == HTTP_COMPLETE_RESPONSE && spotify_response_keep_alive(SPOTIFY_RESP_ART)) {
                art_state = CONN_IDLE;
                art_idle_ms = now_ms;
              } else {
                i_tls.close(art_conn);
                art_conn = -1;
                art_state = CONN_DOWN;
              }
              if (result == HTTP_COMPLETE_RESPONSE) {
                debug_printf("Art: downloaded after %u ms\n", now_ms - art_start_ms);
              }
              if (result != HTTP_COMPLETE_RESPONSE) {
                debug_printf("Art: incomplete download (%d), retrying\n", i_tls.get_error(conn));
                art_retry_ms = now_ms + RETRY_MS;
                spotify_art_retry();
              } else if (spotify_art_result()) {
                i_display.art_ready();
              }
            } else if (is_token) {
              // The token connection is closed after each request
              i_tls.close(token_conn);
              token_conn = -1;
              token_state = CONN_DOWN;
              const int r = (result == HTTP_COMPLETE_RESPONSE) ? spotify_token_result(now_ms / 1000) : SPOTIFY_TOKEN_RETRY;
              if (r == SPOTIFY_TOKEN_OK) {
                const int changed = spotify_refresh_token_changed();
                if (changed || token_to_save) {
                  token_to_save = 0;
                  save_refresh_token(i_store);
                }
              } else if (r == SPOTIFY_TOKEN_RETRY) {
                token_retry_ms = now_ms + RETRY_MS;
              } else if (r == SPOTIFY_TOKEN_BAD_CLIENT) {
                token_failed = 1;
                spotify_set_status(SCREEN_ICON_ERROR, "Check the client ID\nin spotify_credentials.h");
              } else if (r != SPOTIFY_TOKEN_OK) {
                token_failed = 1;
                spotify_set_status(SCREEN_ICON_ERROR, "Authorise again\nRun tools/spotify_auth.py");
              }
            } else {
              const int req = api_request;
              api_request = NO_REQUEST;
              api_state = CONN_IDLE;
              if (result != HTTP_COMPLETE_RESPONSE || !spotify_response_keep_alive(SPOTIFY_RESP_API)) {
                i_tls.close(api_conn);
                api_conn = -1;
                api_state = CONN_DOWN;
              }
              if (result == HTTP_COMPLETE_RESPONSE) {
                const int r = spotify_api_result(req, api_argument, now_ms);
                if (r == SPOTIFY_API_UNAUTHORIZED && !retried_unauthorized) {
                  // Refresh the token and retry the request once
                  retried_unauthorized = 1;
                  if (req != SPOTIFY_REQ_NOW_PLAYING && pending_cmd == NO_REQUEST) {
                    pending_cmd = req;
                    pending_argument = api_argument;
                  }
                } else if (r == SPOTIFY_API_RETRY) {
                  api_retry_ms = now_ms + spotify_retry_after() * 1000;
                } else {
                  retried_unauthorized = 0;
                }
                if (req != SPOTIFY_REQ_NOW_PLAYING && r == SPOTIFY_API_OK) {
                  // Show the effect of the command soon
                  next_poll_ms = now_ms + (req >= SPOTIFY_REQ_SHUFFLE ? 500 : spotify_poll_delay(now_ms));
                }
              } else {
                debug_printf("Spotify: bad response, reconnecting\n");
                api_retry_ms = now_ms + 1000;
              }
            }
          } else if (event == TLS_EVENT_CLOSED) {
            // Closed while idle (for example a kept-alive connection timing out)
            i_tls.close(conn);
            if (is_token) {
              token_conn = -1;
              token_state = CONN_DOWN;
            } else if (is_api) {
              api_conn = -1;
              api_state = CONN_DOWN;
            } else if (is_art) {
              art_conn = -1;
              art_state = CONN_DOWN;
            }
          }
        }
        break;
    }

    if (control != CONTROL_NONE) {
      unsigned argument;
      const int req = spotify_prepare_control(control, position, now_ms, argument);
      if (req != NO_REQUEST) {
        pending_cmd = req;
        pending_argument = argument;
      } else {
        debug_printf("Spotify: control is not allowed now\n");
      }
    }

    /*
     * Move work forward
     */
    if (!ready || token_failed) {
      continue;
    }

    // Close the image connection when it is idle for long, or its slot is
    // needed to get an access token
    if (art_state == CONN_IDLE &&
        ((int)(now_ms - art_idle_ms) >= ART_IDLE_MS || !spotify_have_token(now_ms / 1000))) {
      i_tls.close(art_conn);
      art_conn = -1;
      art_state = CONN_DOWN;
    }

    // Download new album art (no access token needed), on the open
    // connection if there is one to the same host
    if (spotify_art_wanted() && (art_state == CONN_DOWN || art_state == CONN_IDLE) &&
        (int)(now_ms - art_retry_ms) >= 0) {
      const unsigned host_len = spotify_art_start(art_host, sizeof(art_host));
      art_start_ms = now_ms;
      if (host_len == 0) {
        // Unusable URL: spotify_art_start() reported it
      } else if (art_state == CONN_IDLE && strcmp(art_host, art_conn_host) == 0) {
        const unsigned len = spotify_art_request(request, sizeof(request));
        spotify_response_start(SPOTIFY_RESP_ART);
        if (i_tls.send(art_conn, request, len) == len) {
          art_state = CONN_BUSY;
        } else {
          i_tls.close(art_conn);
          art_conn = -1;
          art_state = CONN_DOWN;
          spotify_art_retry();
        }
      } else {
        if (art_state == CONN_IDLE) {
          i_tls.close(art_conn);
          art_conn = -1;
          art_state = CONN_DOWN;
        }
        art_conn = i_tls.connect(art_host, host_len, HTTPS_PORT);
        if (art_conn >= 0) {
          art_state = CONN_CONNECTING;
          strcpy(art_conn_host, art_host);
        } else {
          // No free connection, for example during a token refresh
          art_retry_ms = now_ms + 1000;
          spotify_art_retry();
        }
      }
    }

    // Get an access token when there is none or it is about to expire
    if (!spotify_have_token(now_ms / 1000)) {
      if (token_state == CONN_DOWN && (int)(now_ms - token_retry_ms) >= 0) {
        debug_printf("Spotify: getting an access token\n");
        token_conn = i_tls.connect(SPOTIFY_ACCOUNTS_HOST, strlen(SPOTIFY_ACCOUNTS_HOST), HTTPS_PORT);
        if (token_conn >= 0) {
          token_state = CONN_CONNECTING;
        } else {
          token_retry_ms = now_ms + RETRY_MS;
        }
      }
      continue;
    }

    // Commands, then polls, on the API connection
    const int poll_due = (int)(now_ms - next_poll_ms) >= 0;
    if ((pending_cmd != NO_REQUEST || poll_due) && (int)(now_ms - api_retry_ms) >= 0) {
      if (api_state == CONN_DOWN) {
        api_conn = i_tls.connect(SPOTIFY_API_HOST, strlen(SPOTIFY_API_HOST), HTTPS_PORT);
        if (api_conn >= 0) {
          api_state = CONN_CONNECTING;
        } else {
          api_retry_ms = now_ms + RETRY_MS;
        }
      } else if (api_state == CONN_IDLE) {
        int req;
        unsigned argument = 0;
        if (pending_cmd != NO_REQUEST) {
          req = pending_cmd;
          argument = pending_argument;
          pending_cmd = NO_REQUEST;
        } else {
          req = SPOTIFY_REQ_NOW_PLAYING;
          next_poll_ms = now_ms + spotify_poll_delay(now_ms);
        }
        const unsigned len = spotify_api_request(req, argument, request, sizeof(request));
        spotify_response_start(SPOTIFY_RESP_API);
        if (i_tls.send(api_conn, request, len) == len) {
          api_request = req;
          api_argument = argument;
          api_state = CONN_BUSY;
        } else {
          debug_printf("Spotify: send failed, reconnecting\n");
          i_tls.close(api_conn);
          api_conn = -1;
          api_state = CONN_DOWN;
        }
      }
    }
  }
}

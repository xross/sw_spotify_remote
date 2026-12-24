// Copyright 2026 XMOS LIMITED.
// This Software is subject to the terms of the XMOS Public Licence: Version 1.
#ifndef SPOTIFY_H_
#define SPOTIFY_H_

/*
 * Spotify Web API client logic (spotify.c): requests, responses, the access
 * token and the playback state. Called from the spotify_app() task, which
 * moves the bytes over TLS.
 */

#include <stdint.h>
#include <xccompat.h>
#include "screen.h"

#define SPOTIFY_ACCOUNTS_HOST   "accounts.spotify.com"
#define SPOTIFY_API_HOST        "api.spotify.com"

/* API requests */
#define SPOTIFY_REQ_NOW_PLAYING  0
#define SPOTIFY_REQ_PLAY         1
#define SPOTIFY_REQ_PAUSE        2
#define SPOTIFY_REQ_NEXT         3
#define SPOTIFY_REQ_PREVIOUS     4
#define SPOTIFY_REQ_SHUFFLE      5
#define SPOTIFY_REQ_REPEAT       6
#define SPOTIFY_REQ_SEEK         7

/* Results of spotify_token_result() */
#define SPOTIFY_TOKEN_OK         0
#define SPOTIFY_TOKEN_RETRY      1   // Try again later (network, 429, 5xx)
#define SPOTIFY_TOKEN_REAUTH     2   // The refresh token is no longer valid
#define SPOTIFY_TOKEN_BAD_CLIENT 3   // The client ID is wrong

/* Results of spotify_api_result() */
#define SPOTIFY_API_OK           0
#define SPOTIFY_API_UNAUTHORIZED 1   // Refresh the access token and retry
#define SPOTIFY_API_RETRY        2   // Try again after spotify_retry_after() seconds
#define SPOTIFY_API_FAILED       3   // Reported; do not retry

/* Response parsers: one for the token connection, one for the API */
#define SPOTIFY_RESP_TOKEN       0
#define SPOTIFY_RESP_API         1
#define SPOTIFY_RESP_ART         2

void spotify_init(void);

/* Token */
int spotify_have_token(unsigned now_s);
void spotify_clear_token(void);
unsigned spotify_token_request(uint8_t request[], unsigned max_len);
int spotify_token_result(unsigned now_s);

/* Refresh token. The origin is the CRC-32 of the token in
 * spotify_credentials.h: a stored token is used only if it has the same
 * origin. If Spotify refuses a stored token, spotify_token_result() changes
 * to the token in spotify_credentials.h and returns SPOTIFY_TOKEN_RETRY. */
unsigned spotify_token_origin(void);
void spotify_set_refresh_token(const char token[]);
/* Copies the token in use to token[] with its NUL; returns its length, or
 * 0 if max is too small. */
unsigned spotify_get_refresh_token(char token[], unsigned max);
/* Non-zero, once, after the token in use changed: Spotify replaced it, or
 * the token in spotify_credentials.h replaced a refused stored token. */
int spotify_refresh_token_changed(void);

/* API. Times are in milliseconds from any starting point. */
unsigned spotify_api_request(unsigned req, unsigned argument, uint8_t request[], unsigned max_len);
int spotify_api_result(unsigned req, unsigned argument, unsigned now_ms);
unsigned spotify_retry_after(void);

/* Resolve a control against the current player state. Returns -1 if disabled. */
int spotify_prepare_control(control_t control, unsigned position, unsigned now_ms,
                             REFERENCE_PARAM(unsigned, argument));

/* Play/pause button: flips the playing state shown and returns the request
 * to send (SPOTIFY_REQ_PLAY or SPOTIFY_REQ_PAUSE). */
unsigned spotify_toggle_play(unsigned now_ms);

/* Non-zero if Spotify allows the command req now (SPOTIFY_REQ_PLAY, _PAUSE,
 * _NEXT or _PREVIOUS); spotify_toggle_allowed() for the play/pause button.
 * For example, an advert can disallow skipping. */
int spotify_allowed(unsigned req);
int spotify_toggle_allowed(void);

/* The display: the version changes whenever the screen state does */
/* Text of a status screen: a headline, then optionally '\n' and a hint.
 * icon is a SCREEN_ICON_ value (screen.h). */
void spotify_set_status(int icon, const char status[]);
unsigned spotify_screen_version(void);
void spotify_get_screen(REFERENCE_PARAM(screen_state_t, state), unsigned now_ms);

/* Album art: when the image changes, spotify_app() downloads it
 * (spotify_art_start(), connect to the host, spotify_art_request(), then
 * spotify_art_result()) and the display decodes it (art.c). */
int spotify_art_wanted(void);
unsigned spotify_art_start(char host[], unsigned host_max);   // Host name length, or 0
unsigned spotify_art_request(uint8_t request[], unsigned max_len);
void spotify_art_retry(void);     // The download failed: try again later
int spotify_art_result(void);     // Non-zero if an image is ready for the display
#ifndef __XC__
const uint8_t *spotify_art_jpeg(unsigned *len, unsigned *seq);
#endif

/* A next/previous button press, for timing */
void spotify_skip_pressed(unsigned now_ms);

/* Milliseconds until the next poll of the item playing */
unsigned spotify_poll_delay(unsigned now_ms);

/* Non-zero while waiting for Spotify to report the state of the last
 * play/pause command: poll more often. */
int spotify_confirming(unsigned now_ms);

/* Responses */
void spotify_response_start(unsigned which);
int spotify_response_feed(unsigned which, const uint8_t data[], unsigned len);
int spotify_response_eof(unsigned which);
int spotify_response_keep_alive(unsigned which);

#endif // SPOTIFY_H_

// Copyright 2026 XMOS LIMITED.
// This Software is subject to the terms of the XMOS Public Licence: Version 1.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define JSMN_STATIC
#include "jsmn.h"

#include "crc32.h"
#include "http_response.h"
#include "screen.h"
#include "spotify.h"
#include "spotify_credentials.h"

#define DEBUG_UNIT APP
#include "debug_print.h"

#if !defined(SPOTIFY_CLIENT_ID) || !defined(SPOTIFY_REFRESH_TOKEN)
#error "spotify_credentials.h must define SPOTIFY_CLIENT_ID and SPOTIFY_REFRESH_TOKEN"
#endif

#define TOKEN_MAX            (512)
#define TOKEN_MARGIN_S       (120)     // Refresh this long before the token expires
#define BODY_MAX             (12 * 1024)
#define JSON_TOKENS          (600)
#define TEXT_MAX             (96)
#define ART_JPEG_MAX         (80 * 1024)   // 300 x 300 album art is up to about 50 KB
#define ART_SOURCE_MIN_PX    (150)     // Download the smallest image at least this wide
#define URL_MAX              (160)
#define CONFIRM_MS           (3000)    // Time for Spotify to report a play/pause command

static const char credentials_token[] = SPOTIFY_REFRESH_TOKEN;
static char refresh_token[TOKEN_MAX] = SPOTIFY_REFRESH_TOKEN;
static int refresh_token_changed;
static char access_token[TOKEN_MAX];
static unsigned access_expiry_s;
static int have_access_token;
static unsigned retry_after_s;

static char body[2][BODY_MAX];
static char art_body[ART_JPEG_MAX + 1];
static http_response_t response[3];

/* Album art. art_seq changes with the image URL; the other numbers record
 * which image is being downloaded and which one was downloaded. */
static char art_url[URL_MAX];
static unsigned art_seq;
static char fetch_url[URL_MAX];
static unsigned fetch_seq;
static unsigned jpeg_seq;
static unsigned jpeg_len;
static jsmntok_t json[JSON_TOKENS];

/* Playback state, to report changes */
static int is_playing;
static char track_id[TEXT_MAX];

/* What the display shows. progress_ms is at screen_at_ms. */
static screen_state_t screen;
static unsigned screen_at_ms;
static unsigned screen_version;

/*
 * The playing state reported by Spotify lags a play or pause command by up
 * to a few seconds. After a command, the requested state is kept until a
 * poll reports it or CONFIRM_MS passes, so a second press toggles from the
 * requested state rather than the stale one.
 */
static int requested_playing = -1;    // -1: no command waiting to be confirmed

/* After next/previous, poll often until the track changes (or SKIP_MS) */
#define SKIP_MS              (3000)
#define POLL_MS              (5000)
#define CONFIRM_POLL_MS      (500)
#define END_POLL_MS          (300)     // After the end of a track, for the next one
static int skip_pending;
static unsigned skip_at_ms;
static int press_pending;              // For timing: a skip button press
static unsigned press_ms;
static unsigned requested_at_ms;

/*
 * JSON helpers (jsmn)
 */

/* Index of the token after token i and all its children. */
static int json_skip(const jsmntok_t *t, int n, int i)
{
  int pending = 1;
  while (pending > 0 && i < n) {
    if (t[i].type == JSMN_OBJECT) {
      pending += 2 * t[i].size;   // Keys and values
    } else if (t[i].type == JSMN_ARRAY) {
      pending += t[i].size;
    }
    pending--;
    i++;
  }
  return i;
}

/* Index of the value of key in the object at token obj, or -1. */
static int json_get(const char *js, const jsmntok_t *t, int n, int obj, const char *key)
{
  if (obj < 0 || obj >= n || t[obj].type != JSMN_OBJECT) {
    return -1;
  }
  const size_t key_len = strlen(key);
  int i = obj + 1;
  for (int k = 0; k < t[obj].size && i < n; k++) {
    const jsmntok_t *kt = &t[i];
    if (kt->type == JSMN_STRING && (size_t)(kt->end - kt->start) == key_len &&
        strncmp(js + kt->start, key, key_len) == 0) {
      return i + 1;
    }
    i = json_skip(t, n, i + 1);   // Skip the value
  }
  return -1;
}

/* Index of element idx of the array at token arr, or -1. */
static int json_index(const jsmntok_t *t, int n, int arr, int idx)
{
  if (arr < 0 || arr >= n || t[arr].type != JSMN_ARRAY || idx >= t[arr].size) {
    return -1;
  }
  int i = arr + 1;
  while (idx-- > 0) {
    i = json_skip(t, n, i);
  }
  return i;
}

/* Copy a string value, decoding escapes (\uXXXX to UTF-8). */
static void json_string(const char *js, const jsmntok_t *t, int i, char *out, unsigned max)
{
  unsigned o = 0;
  out[0] = '\0';
  if (i < 0 || t[i].type != JSMN_STRING) {
    return;
  }
  for (int p = t[i].start; p < t[i].end && o + 4 < max; p++) {
    char c = js[p];
    if (c == '\\' && p + 1 < t[i].end) {
      c = js[++p];
      switch (c) {
        case 'n': c = '\n'; break;
        case 't': c = '\t'; break;
        case 'r': c = '\r'; break;
        case 'b': c = '\b'; break;
        case 'f': c = '\f'; break;
        case 'u':
          if (p + 4 < t[i].end) {
            char hex[5];
            memcpy(hex, js + p + 1, 4);
            hex[4] = '\0';
            const unsigned u = (unsigned)strtoul(hex, NULL, 16);
            p += 4;
            if (u < 0x80) {
              out[o++] = (char)u;
            } else if (u < 0x800) {
              out[o++] = (char)(0xC0 | (u >> 6));
              out[o++] = (char)(0x80 | (u & 0x3F));
            } else {
              out[o++] = (char)(0xE0 | (u >> 12));
              out[o++] = (char)(0x80 | ((u >> 6) & 0x3F));
              out[o++] = (char)(0x80 | (u & 0x3F));
            }
          }
          continue;
        default: break;   // \" \\ \/
      }
    }
    out[o++] = c;
  }
  out[o] = '\0';
}

static long json_long(const char *js, const jsmntok_t *t, int i)
{
  if (i < 0 || t[i].type != JSMN_PRIMITIVE) {
    return 0;
  }
  return strtol(js + t[i].start, NULL, 10);
}

static int json_bool(const char *js, const jsmntok_t *t, int i)
{
  return i >= 0 && t[i].type == JSMN_PRIMITIVE && js[t[i].start] == 't';
}

static int json_parse(const char *js, unsigned len)
{
  jsmn_parser parser;
  jsmn_init(&parser);
  const int n = jsmn_parse(&parser, js, len, json, JSON_TOKENS);
  if (n < 1 || json[0].type != JSMN_OBJECT) {
    debug_printf("Spotify: cannot parse JSON (%d)\n", n);
    return -1;
  }
  return n;
}

/*
 * Requests
 */
static unsigned url_encode(char *out, unsigned max, const char *in)
{
  static const char hex[] = "0123456789ABCDEF";
  unsigned o = 0;
  for (; *in && o + 4 < max; in++) {
    const unsigned char c = (unsigned char)*in;
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
        c == '-' || c == '_' || c == '.' || c == '~') {
      out[o++] = (char)c;
    } else {
      out[o++] = '%';
      out[o++] = hex[c >> 4];
      out[o++] = hex[c & 15];
    }
  }
  out[o] = '\0';
  return o;
}

void spotify_init(void)
{
  have_access_token = 0;
  is_playing = 0;
  track_id[0] = '\0';
  requested_playing = -1;
  memset(&screen, 0, sizeof(screen));
  screen_version++;
}

static void copy_text(char *to, const char *from)
{
  strncpy(to, from, SCREEN_TEXT_MAX - 1);
  to[SCREEN_TEXT_MAX - 1] = '\0';
}

/* Progress of the item playing at now_ms */
static unsigned progress_at(unsigned now_ms)
{
  unsigned p = screen.progress_ms;
  if (screen.playing) {
    p += now_ms - screen_at_ms;
    if (screen.duration_ms > 0 && p > screen.duration_ms) {
      p = screen.duration_ms;
    }
  }
  return p;
}

static void set_playing(int playing, unsigned now_ms)
{
  screen.progress_ms = progress_at(now_ms);
  screen_at_ms = now_ms;
  screen.playing = playing;
  screen_version++;
}

void spotify_set_status(int icon, const char status[])
{
  if (strcmp(screen.status, status) != 0 || screen.status_icon != icon) {
    copy_text(screen.status, status);
    screen.status_icon = icon;
    screen_version++;
  }
}

unsigned spotify_screen_version(void)
{
  return screen_version;
}

void spotify_get_screen(screen_state_t *state, unsigned now_ms)
{
  *state = screen;
  state->progress_ms = progress_at(now_ms);
}

int spotify_confirming(unsigned now_ms)
{
  if (requested_playing >= 0 && (int)(now_ms - requested_at_ms) >= CONFIRM_MS) {
    requested_playing = -1;   // Give up waiting; polls now set the state
  }
  if (skip_pending && (int)(now_ms - skip_at_ms) >= SKIP_MS) {
    skip_pending = 0;         // For example previous restarting the same track
  }
  return requested_playing >= 0 || skip_pending;
}

void spotify_skip_pressed(unsigned now_ms)
{
  press_pending = 1;
  press_ms = now_ms;
}

unsigned spotify_poll_delay(unsigned now_ms)
{
  if (spotify_confirming(now_ms)) {
    return CONFIRM_POLL_MS;
  }
  // Poll just after the track should end, to show the next one promptly
  if (screen.playing && screen.title[0] != '\0' && screen.duration_ms > 0) {
    const unsigned progress = progress_at(now_ms);
    const unsigned left = screen.duration_ms - progress;
    if (progress >= screen.duration_ms) {
      return 1000;            // Should have ended: Spotify has not moved on yet
    }
    if (left + END_POLL_MS < POLL_MS) {
      return left + END_POLL_MS;
    }
  }
  return POLL_MS;
}

unsigned spotify_toggle_play(unsigned now_ms)
{
  is_playing = !is_playing;
  set_playing(is_playing, now_ms);
  requested_playing = is_playing;
  requested_at_ms = now_ms;
  return is_playing ? SPOTIFY_REQ_PLAY : SPOTIFY_REQ_PAUSE;
}

int spotify_have_token(unsigned now_s)
{
  return have_access_token && (int)(access_expiry_s - now_s) > TOKEN_MARGIN_S;
}

void spotify_clear_token(void)
{
  have_access_token = 0;
}

unsigned spotify_token_request(uint8_t request[], unsigned max_len)
{
  char form[TOKEN_MAX + 128];
  char encoded[TOKEN_MAX * 3];
  url_encode(encoded, sizeof(encoded), refresh_token);
  const int form_len = snprintf(form, sizeof(form),
                                "grant_type=refresh_token&refresh_token=%s&client_id=%s",
                                encoded, SPOTIFY_CLIENT_ID);
  const int n = snprintf((char *)request, max_len,
                         "POST /api/token HTTP/1.1\r\n"
                         "Host: " SPOTIFY_ACCOUNTS_HOST "\r\n"
                         "Content-Type: application/x-www-form-urlencoded\r\n"
                         "Content-Length: %d\r\n"
                         "Connection: close\r\n"
                         "\r\n"
                         "%s",
                         form_len, form);
  return (n > 0 && (unsigned)n < max_len) ? (unsigned)n : 0;
}

unsigned spotify_api_request(unsigned req, unsigned argument, uint8_t request[], unsigned max_len)
{
  const char *method = "GET";
  char query[56];
  // The playback state: the item playing, and the device, shuffle, repeat and
  // the controls allowed
  const char *path = "/v1/me/player?market=from_token&additional_types=track,episode";
  switch (req) {
    case SPOTIFY_REQ_PLAY:     method = "PUT";  path = "/v1/me/player/play"; break;
    case SPOTIFY_REQ_PAUSE:    method = "PUT";  path = "/v1/me/player/pause"; break;
    case SPOTIFY_REQ_NEXT:     method = "POST"; path = "/v1/me/player/next"; break;
    case SPOTIFY_REQ_PREVIOUS: method = "POST"; path = "/v1/me/player/previous"; break;
    case SPOTIFY_REQ_SHUFFLE:
      method = "PUT"; path = query;
      snprintf(query, sizeof(query), "/v1/me/player/shuffle?state=%s", argument ? "true" : "false");
      break;
    case SPOTIFY_REQ_REPEAT:
      method = "PUT"; path = query;
      snprintf(query, sizeof(query), "/v1/me/player/repeat?state=%s",
               argument == SCREEN_REPEAT_TRACK ? "track" :
               argument == SCREEN_REPEAT_CONTEXT ? "context" : "off");
      break;
    case SPOTIFY_REQ_SEEK:
      method = "PUT"; path = query;
      snprintf(query, sizeof(query), "/v1/me/player/seek?position_ms=%u", argument);
      break;
    default: break;
  }
  const int has_body = (req != SPOTIFY_REQ_NOW_PLAYING);
  const int n = snprintf((char *)request, max_len,
                         "%s %s HTTP/1.1\r\n"
                         "Host: " SPOTIFY_API_HOST "\r\n"
                         "Authorization: Bearer %s\r\n"
                         "%s"
                         "\r\n",
                         method, path, access_token,
                         has_body ? "Content-Length: 0\r\n" : "");
  return (n > 0 && (unsigned)n < max_len) ? (unsigned)n : 0;
}

/*
 * Responses
 */
void spotify_response_start(unsigned which)
{
  if (which == SPOTIFY_RESP_ART) {
    http_response_init(&response[which], art_body, sizeof(art_body));
  } else {
    http_response_init(&response[which], body[which], BODY_MAX);
  }
}

int spotify_response_feed(unsigned which, const uint8_t data[], unsigned len)
{
  return http_response_feed(&response[which], data, len);
}

int spotify_response_eof(unsigned which)
{
  return http_response_eof(&response[which]);
}

int spotify_response_keep_alive(unsigned which)
{
  return response[which].keep_alive;
}

unsigned spotify_retry_after(void)
{
  return retry_after_s;
}

/* Get the message and reason of an API error response */
static void api_error(const char *js, unsigned len, char *message, char *reason)
{
  message[0] = '\0';
  reason[0] = '\0';
  const int n = len > 0 ? json_parse(js, len) : -1;
  if (n > 0) {
    const int err = json_get(js, json, n, 0, "error");
    json_string(js, json, json_get(js, json, n, err, "message"), message, TEXT_MAX);
    json_string(js, json, json_get(js, json, n, err, "reason"), reason, TEXT_MAX);
  }
}

unsigned spotify_token_origin(void)
{
  return crc32_update(0, (const uint8_t *)credentials_token, strlen(credentials_token));
}

void spotify_set_refresh_token(const char token[])
{
  strncpy(refresh_token, token, sizeof(refresh_token) - 1);
  refresh_token[sizeof(refresh_token) - 1] = '\0';
}

unsigned spotify_get_refresh_token(char token[], unsigned max)
{
  const unsigned len = strlen(refresh_token);
  if (len + 1 > max) {
    return 0;
  }
  memcpy(token, refresh_token, len + 1);
  return len;
}

int spotify_refresh_token_changed(void)
{
  const int changed = refresh_token_changed;
  refresh_token_changed = 0;
  return changed;
}

int spotify_token_result(unsigned now_s)
{
  const http_response_t *r = &response[SPOTIFY_RESP_TOKEN];
  const char *js = body[SPOTIFY_RESP_TOKEN];
  char error[TEXT_MAX] = "";

  if (r->status == 429 || r->status >= 500 || r->status == 0) {
    debug_printf("Spotify: token request failed (HTTP %d), will retry\n", r->status);
    return SPOTIFY_TOKEN_RETRY;
  }
  const int n = json_parse(js, r->body_len);
  if (n < 0) {
    return SPOTIFY_TOKEN_RETRY;
  }
  if (r->status != 200) {
    json_string(js, json, json_get(js, json, n, 0, "error"), error, sizeof(error));
    debug_printf("Spotify: token request refused (HTTP %d, %s)\n", r->status, error);
    if (strcmp(error, "invalid_client") == 0) {
      debug_printf("Spotify: check SPOTIFY_CLIENT_ID in spotify_credentials.h\n");
      return SPOTIFY_TOKEN_BAD_CLIENT;
    }
    if (strcmp(refresh_token, credentials_token) != 0) {
      // A stored token was refused: try the one in spotify_credentials.h
      strcpy(refresh_token, credentials_token);
      refresh_token_changed = 1;
      debug_printf("Spotify: trying the refresh token in spotify_credentials.h\n");
      return SPOTIFY_TOKEN_RETRY;
    }
    debug_printf("Spotify: authorise again with tools/spotify_auth.py\n");
    return SPOTIFY_TOKEN_REAUTH;
  }

  json_string(js, json, json_get(js, json, n, 0, "access_token"), access_token, sizeof(access_token));
  const long expires_in = json_long(js, json, json_get(js, json, n, 0, "expires_in"));
  if (access_token[0] == '\0' || expires_in <= 0) {
    debug_printf("Spotify: token response without an access token\n");
    return SPOTIFY_TOKEN_RETRY;
  }
  have_access_token = 1;
  access_expiry_s = now_s + (unsigned)expires_in;

  // Spotify may replace the refresh token: the old one then stops working
  char new_refresh[TOKEN_MAX];
  json_string(js, json, json_get(js, json, n, 0, "refresh_token"), new_refresh, sizeof(new_refresh));
  if (new_refresh[0] != '\0' && strcmp(new_refresh, refresh_token) != 0) {
    strcpy(refresh_token, new_refresh);
    refresh_token_changed = 1;
    debug_printf("Spotify: refresh token replaced\n");
  }
  debug_printf("Spotify: access token valid for %d s\n", (int)expires_in);
  return SPOTIFY_TOKEN_OK;
}

static void format_time(char *out, unsigned max, long ms)
{
  const long s = ms / 1000;
  snprintf(out, max, "%ld:%02ld", s / 60, s % 60);
}

static void show_nothing_playing(void)
{
  requested_playing = -1;
  if (track_id[0] != '\0' || is_playing) {
    debug_printf("Spotify: nothing playing\n");
  }
  track_id[0] = '\0';
  is_playing = 0;
  screen.disallow = 0;
  if (screen.title[0] != '\0') {
    screen.title[0] = '\0';
    screen.playing = 0;
    screen_version++;
  }
  spotify_set_status(SCREEN_ICON_IDLE, "Nothing playing\nStart playing on any device");
}

/* The device, shuffle, repeat and the controls not allowed, from the
 * playback state */
static int player_state_known;    // Shuffle and repeat have been read

static void read_player_state(const char *js, int n)
{
  char device[SCREEN_DEVICE_MAX], repeat[16];
  json_string(js, json, json_get(js, json, n, json_get(js, json, n, 0, "device"), "name"),
              device, sizeof(device));
  if (strcmp(device, screen.device) != 0) {
    debug_printf("Spotify: playing on %s\n", device);
    strcpy(screen.device, device);
  }
  const int shuffle = json_bool(js, json, json_get(js, json, n, 0, "shuffle_state"));
  json_string(js, json, json_get(js, json, n, 0, "repeat_state"), repeat, sizeof(repeat));
  const int repeat_mode = strcmp(repeat, "track") == 0 ? SCREEN_REPEAT_TRACK :
                          (strcmp(repeat, "context") == 0 ? SCREEN_REPEAT_CONTEXT : SCREEN_REPEAT_OFF);
  if (shuffle != screen.shuffle || repeat_mode != screen.repeat || !player_state_known) {
    debug_printf("Spotify: shuffle %s, repeat %s\n", shuffle ? "on" : "off", repeat[0] ? repeat : "off");
    player_state_known = 1;
  }
  screen.shuffle = shuffle;
  screen.repeat = repeat_mode;

  // actions.disallows lists the controls that are not allowed, as true
  static const struct { const char *key; unsigned bit; } controls[] = {
    {"skipping_prev", SCREEN_DISALLOW_PREVIOUS}, {"skipping_next", SCREEN_DISALLOW_NEXT},
    {"pausing", SCREEN_DISALLOW_PAUSE}, {"resuming", SCREEN_DISALLOW_RESUME},
    {"toggling_shuffle", SCREEN_DISALLOW_SHUFFLE}, {"toggling_repeat_context", SCREEN_DISALLOW_REPEAT},
    {"toggling_repeat_track", SCREEN_DISALLOW_REPEAT_TRACK}, {"seeking", SCREEN_DISALLOW_SEEK},
  };
  const int disallows = json_get(js, json, n, json_get(js, json, n, 0, "actions"), "disallows");
  screen.disallow = 0;
  for (unsigned i = 0; i < sizeof(controls) / sizeof(controls[0]); i++) {
    if (json_bool(js, json, json_get(js, json, n, disallows, controls[i].key))) {
      screen.disallow |= controls[i].bit;
    }
  }
}

int spotify_allowed(unsigned req)
{
  const unsigned no = screen.title[0] == '\0' ? 0 : screen.disallow;
  switch (req) {
    case SPOTIFY_REQ_PLAY: return !(no & SCREEN_DISALLOW_RESUME);
    case SPOTIFY_REQ_PAUSE: return !(no & SCREEN_DISALLOW_PAUSE);
    case SPOTIFY_REQ_NEXT: return !(no & SCREEN_DISALLOW_NEXT);
    case SPOTIFY_REQ_PREVIOUS: return !(no & SCREEN_DISALLOW_PREVIOUS);
    case SPOTIFY_REQ_SHUFFLE: return screen.title[0] != '\0' && !(no & SCREEN_DISALLOW_SHUFFLE);
    case SPOTIFY_REQ_REPEAT: return screen.title[0] != '\0' && !(no & SCREEN_DISALLOW_REPEAT);
    case SPOTIFY_REQ_SEEK: return screen.title[0] != '\0' && screen.duration_ms > 0 &&
                                 !(no & SCREEN_DISALLOW_SEEK);
    default: return 1;
  }
}

int spotify_toggle_allowed(void)
{
  return spotify_allowed(is_playing ? SPOTIFY_REQ_PAUSE : SPOTIFY_REQ_PLAY);
}

int spotify_prepare_control(control_t control, unsigned position, unsigned now_ms, unsigned *argument)
{
  *argument = 0;
  switch (control) {
    case CONTROL_PLAY_PAUSE:
      if (spotify_toggle_allowed()) return spotify_toggle_play(now_ms);
      break;
    case CONTROL_NEXT:
    case CONTROL_PREVIOUS: {
      const unsigned req = control == CONTROL_NEXT ? SPOTIFY_REQ_NEXT : SPOTIFY_REQ_PREVIOUS;
      if (spotify_allowed(req)) {
        spotify_skip_pressed(now_ms);
        return req;
      }
      break;
    }
    case CONTROL_SHUFFLE:
      if (spotify_allowed(SPOTIFY_REQ_SHUFFLE)) {
        *argument = !screen.shuffle;
        return SPOTIFY_REQ_SHUFFLE;
      }
      break;
    case CONTROL_REPEAT:
      if (spotify_allowed(SPOTIFY_REQ_REPEAT)) {
        *argument = (screen.repeat + 1) % (SCREEN_REPEAT_TRACK + 1);
        if (*argument == SCREEN_REPEAT_TRACK && (screen.disallow & SCREEN_DISALLOW_REPEAT_TRACK)) {
          *argument = SCREEN_REPEAT_OFF;
        }
        return SPOTIFY_REQ_REPEAT;
      }
      break;
    case CONTROL_SEEK:
      if (spotify_allowed(SPOTIFY_REQ_SEEK) && position <= SCREEN_SEEK_SCALE) {
        *argument = (uint64_t)(screen.duration_ms - 1) * position / SCREEN_SEEK_SCALE;
        return SPOTIFY_REQ_SEEK;
      }
      break;
    default: break;
  }
  return -1;
}

static void handle_now_playing(unsigned now_ms)
{
  const http_response_t *r = &response[SPOTIFY_RESP_API];
  const char *js = body[SPOTIFY_RESP_API];

  (void)spotify_confirming(now_ms);
  if (r->status == 204 || r->body_len == 0) {
    show_nothing_playing();
    return;
  }
  if (r->body_truncated) {
    debug_printf("Spotify: response of %d bytes truncated\n", (int)r->body_received);
  }
  const int n = json_parse(js, r->body_len);
  if (n < 0) {
    return;
  }

  const int item = json_get(js, json, n, 0, "item");
  if (item < 0 || json[item].type != JSMN_OBJECT) {
    show_nothing_playing();     // A device, but no item: for example after a stop
    return;
  }
  read_player_state(js, n);
  int playing = json_bool(js, json, json_get(js, json, n, 0, "is_playing"));
  if (requested_playing >= 0) {
    if (playing == requested_playing) {
      requested_playing = -1;           // Confirmed
    } else {
      playing = requested_playing;      // Not reported yet: keep the request
    }
  }
  const long progress = json_long(js, json, json_get(js, json, n, 0, "progress_ms"));
  char id[TEXT_MAX], name[TEXT_MAX], artist[TEXT_MAX], album[TEXT_MAX], image[URL_MAX];
  char pos[16], dur[16];

  json_string(js, json, json_get(js, json, n, item, "id"), id, sizeof(id));
  json_string(js, json, json_get(js, json, n, item, "name"), name, sizeof(name));
  const long duration = json_long(js, json, json_get(js, json, n, item, "duration_ms"));

  // Track: artists[0].name and album; episode: show.name
  const int artists = json_get(js, json, n, item, "artists");
  int album_obj = json_get(js, json, n, item, "album");
  if (artists >= 0) {
    json_string(js, json, json_get(js, json, n, json_index(json, n, artists, 0), "name"),
                artist, sizeof(artist));
  } else {
    album_obj = json_get(js, json, n, item, "show");
    artist[0] = '\0';
  }
  json_string(js, json, json_get(js, json, n, album_obj, "name"), album, sizeof(album));

  // The smallest image at least ART_SOURCE_MIN_PX wide (Spotify gives 640,
  // 300 and 64 pixels), or the largest if none is
  const int images = json_get(js, json, n, album_obj, "images");
  image[0] = '\0';
  if (images >= 0 && json[images].size > 0) {
    int best = -1;
    long best_width = 0;
    for (int i = 0; i < json[images].size; i++) {
      const int img = json_index(json, n, images, i);
      const long width = json_long(js, json, json_get(js, json, n, img, "width"));
      const int big_enough = width >= ART_SOURCE_MIN_PX;
      const int best_big_enough = best_width >= ART_SOURCE_MIN_PX;
      if (best < 0 || (big_enough && (!best_big_enough || width < best_width)) ||
          (!big_enough && !best_big_enough && width > best_width)) {
        best = img;
        best_width = width;
      }
    }
    json_string(js, json, json_get(js, json, n, best, "url"), image, sizeof(image));
  }
  if (strcmp(image, art_url) != 0) {
    strncpy(art_url, image, URL_MAX - 1);
    art_url[URL_MAX - 1] = '\0';
    art_seq++;
  }

  format_time(pos, sizeof(pos), progress);
  format_time(dur, sizeof(dur), duration);

  if (strcmp(id, track_id) != 0) {
    // Timing of track changes, for tuning
    if (press_pending) {
      debug_printf("Spotify: track changed %u ms after the button press\n", now_ms - press_ms);
    } else if (track_id[0] != '\0' && screen.playing && screen.duration_ms > 0) {
      const int late = (int)(now_ms - (screen_at_ms + screen.duration_ms - screen.progress_ms));
      debug_printf("Spotify: next track seen %d ms after the end of the last\n", late);
    }
    press_pending = 0;
    skip_pending = 0;
    strcpy(track_id, id);
    is_playing = playing;
    // One string per debug_printf(): lib_logging 3.4.0 overflows its 130-byte
    // buffer when the strings of one call add up to more than that
    debug_printf("\n>>> %s\n", name);
    debug_printf("    %s\n", artist);
    debug_printf("    %s\n", album);
    debug_printf("    %s / %s  %s\n", pos, dur, playing ? "playing" : "paused");
    if (image[0] != '\0') {
      debug_printf("    Album art: %s\n", image);
    }
  } else if (playing != is_playing) {
    is_playing = playing;
    debug_printf(">>> %s at %s\n", playing ? "playing" : "paused", pos);
  }

  // Each poll corrects the progress shown, for example after a seek
  copy_text(screen.title, name[0] != '\0' ? name : "Unknown");
  copy_text(screen.artist, artist);
  copy_text(screen.album, album);
  screen.playing = playing;
  screen.progress_ms = (unsigned)progress;
  screen.duration_ms = (unsigned)duration;
  screen.art_seq = art_url[0] != '\0' ? art_seq : 0;
  screen_at_ms = now_ms;
  screen_version++;
}

/*
 * Album art
 */
int spotify_art_wanted(void)
{
  return art_url[0] != '\0' && art_seq != fetch_seq;
}

/* Split https://host/path; returns a pointer to the path, or NULL */
static const char *url_path(const char *url, char *host, unsigned host_max)
{
  static const char scheme[] = "https://";
  if (strncmp(url, scheme, sizeof(scheme) - 1) != 0) {
    return NULL;
  }
  const char *h = url + sizeof(scheme) - 1;
  const char *path = strchr(h, '/');
  if (path == NULL || (unsigned)(path - h) + 1 > host_max) {
    return NULL;
  }
  memcpy(host, h, (size_t)(path - h));
  host[path - h] = '\0';
  return path;
}

unsigned spotify_art_start(char host[], unsigned host_max)
{
  strcpy(fetch_url, art_url);
  fetch_seq = art_seq;
  if (url_path(fetch_url, host, host_max) == NULL) {
    debug_printf("Art: cannot use URL %s\n", fetch_url);
    return 0;
  }
  return (unsigned)strlen(host);
}

unsigned spotify_art_request(uint8_t request[], unsigned max_len)
{
  char host[64];
  const char *path = url_path(fetch_url, host, sizeof(host));
  if (path == NULL) {
    return 0;
  }
  const int n = snprintf((char *)request, max_len,
                         "GET %s HTTP/1.1\r\n"
                         "Host: %s\r\n"
                         "\r\n",
                         path, host);
  return (n > 0 && (unsigned)n < max_len) ? (unsigned)n : 0;
}

void spotify_art_retry(void)
{
  if (fetch_seq == art_seq) {
    fetch_seq = art_seq - 1;
  }
}

int spotify_art_result(void)
{
  const http_response_t *r = &response[SPOTIFY_RESP_ART];
  if (r->status != 200 || r->body_truncated || r->body_len == 0) {
    debug_printf("Art: download failed (HTTP %d, %d bytes%s)\n", r->status,
                 (int)r->body_received, r->body_truncated ? ", too large" : "");
    return 0;
  }
  jpeg_len = r->body_len;
  jpeg_seq = fetch_seq;
  return 1;
}

const uint8_t *spotify_art_jpeg(unsigned *len, unsigned *seq)
{
  *len = jpeg_len;
  *seq = jpeg_seq;
  return jpeg_len > 0 ? (const uint8_t *)art_body : NULL;
}

int spotify_api_result(unsigned req, unsigned argument, unsigned now_ms)
{
  const http_response_t *r = &response[SPOTIFY_RESP_API];
  retry_after_s = 0;

  if (r->status == 401) {
    have_access_token = 0;
    return SPOTIFY_API_UNAUTHORIZED;
  }
  if (r->status == 429 || r->status >= 500) {
    retry_after_s = r->retry_after > 0 ? r->retry_after : 10;
    debug_printf("Spotify: HTTP %d, waiting %d s\n", r->status, retry_after_s);
    return SPOTIFY_API_RETRY;
  }
  if (r->status < 200 || r->status >= 300) {
    char message[TEXT_MAX], reason[TEXT_MAX];
    api_error(body[SPOTIFY_RESP_API], r->body_len, message, reason);
    // Spotify refuses to play when playing, or pause when paused, with
    // 403 "Restriction violated": the player is already in that state
    if (r->status == 403 && (req == SPOTIFY_REQ_PLAY || req == SPOTIFY_REQ_PAUSE) &&
        strstr(message, "Restriction violated") != NULL) {
      debug_printf(">>> already %s\n", req == SPOTIFY_REQ_PLAY ? "playing" : "paused");
      return SPOTIFY_API_OK;
    }
    debug_printf("Spotify: HTTP %d %s\n", r->status, message);
    debug_printf("Spotify: reason %s\n", reason);
    if (strcmp(reason, "NO_ACTIVE_DEVICE") == 0) {
      debug_printf("Spotify: no active device. Start playing on a phone, computer or speaker first.\n");
      spotify_set_status(SCREEN_ICON_IDLE, "No active device\nOpen Spotify on a phone or computer");
    }
    if (req == SPOTIFY_REQ_PLAY || req == SPOTIFY_REQ_PAUSE) {
      requested_playing = -1;           // Undo the toggle; the next poll sets the state
      is_playing = !is_playing;
      set_playing(is_playing, now_ms);
    }
    return SPOTIFY_API_FAILED;
  }

  switch (req) {
    case SPOTIFY_REQ_NOW_PLAYING: handle_now_playing(now_ms); break;
    case SPOTIFY_REQ_PLAY:
    case SPOTIFY_REQ_PAUSE:
      debug_printf(">>> %s\n", req == SPOTIFY_REQ_PLAY ? "play" : "pause");
      if (requested_playing >= 0) {
        requested_at_ms = now_ms;       // Allow time from when Spotify accepted it
      }
      break;
    case SPOTIFY_REQ_NEXT:
    case SPOTIFY_REQ_PREVIOUS:
      debug_printf(">>> %s\n", req == SPOTIFY_REQ_NEXT ? "next" : "previous");
      skip_pending = 1;
      skip_at_ms = now_ms;
      break;
    case SPOTIFY_REQ_SHUFFLE:
      screen.shuffle = argument != 0;
      screen_version++;
      debug_printf(">>> shuffle %s\n", screen.shuffle ? "on" : "off");
      break;
    case SPOTIFY_REQ_REPEAT:
      screen.repeat = (int)argument;
      screen_version++;
      debug_printf(">>> repeat mode %d\n", screen.repeat);
      break;
    case SPOTIFY_REQ_SEEK:
      screen.progress_ms = argument;
      screen_at_ms = now_ms;
      screen_version++;
      debug_printf(">>> seek to %u ms\n", argument);
      break;
    default: break;
  }
  return SPOTIFY_API_OK;
}

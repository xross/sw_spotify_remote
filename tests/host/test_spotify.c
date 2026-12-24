// Copyright 2026 XMOS LIMITED.
// This Software is subject to the terms of the XMOS Public Licence: Version 1.

/* Host tests for http_response.c, the play/pause logic and the refresh
 * token handling of spotify.c.
 * Build and run with tests/host/run.sh. */

#include <stdio.h>
#include <string.h>
#include "http_response.h"
#include "spotify.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static int feed(http_response_t *r, const char *s, unsigned step)
{
  int res = HTTP_INCOMPLETE;
  const unsigned n = (unsigned)strlen(s);
  for (unsigned i = 0; i < n; i += step) {
    const unsigned k = (n - i < step) ? n - i : step;
    res = http_response_feed(r, (const uint8_t *)s + i, k);
  }
  return res;
}

static void test_http_response(void)
{
  char body[64];
  http_response_t r;
  for (unsigned step = 1; step <= 7; step += 3) {
    http_response_init(&r, body, sizeof body);
    CHECK(feed(&r, "HTTP/1.1 200 OK\r\ncontent-length: 5\r\n\r\nhelloEXTRA", step) == HTTP_COMPLETE);
    CHECK(r.status == 200 && r.keep_alive && strcmp(body, "hello") == 0);
    http_response_init(&r, body, sizeof body);
    CHECK(feed(&r, "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n4\r\nWiki\r\n5;ext=1\r\npedia\r\n0\r\nX-T: 1\r\n\r\n", step) == HTTP_COMPLETE);
    CHECK(strcmp(body, "Wikipedia") == 0 && r.keep_alive);
    http_response_init(&r, body, sizeof body);
    CHECK(feed(&r, "HTTP/1.1 204 No Content\r\nRetry-After: 7\r\n\r\n", step) == HTTP_COMPLETE);
    CHECK(r.status == 204 && r.body_len == 0 && r.retry_after == 7);
    http_response_init(&r, body, sizeof body);
    CHECK(feed(&r, "HTTP/1.0 200 ok\r\nContent-type: text/html\r\n\r\nabc", step) == HTTP_INCOMPLETE);
    CHECK(http_response_eof(&r) == HTTP_COMPLETE && strcmp(body, "abc") == 0 && !r.keep_alive);
    http_response_init(&r, body, sizeof body);
    CHECK(feed(&r, "HTTP/1.1 401 Unauthorized\r\nConnection: close\r\nContent-Length: 3\r\n\r\nab", step) == HTTP_INCOMPLETE);
    CHECK(http_response_eof(&r) == HTTP_ERROR && r.status == 401 && !r.keep_alive);
  }
  char small[8];
  http_response_init(&r, small, sizeof small);
  CHECK(feed(&r, "HTTP/1.1 200 OK\r\nContent-Length: 20\r\n\r\n0123456789abcdefghij", 3) == HTTP_COMPLETE);
  CHECK(r.body_truncated && strcmp(small, "0123456") == 0 && r.body_received == 20);
  http_response_init(&r, body, sizeof body);
  CHECK(feed(&r, "garbage\r\n", 1) == HTTP_ERROR);
}

/* Give the API parser a complete response */
static int api_response(unsigned req, unsigned now_ms, int status, const char *json)
{
  char response[1024];
  snprintf(response, sizeof response, "HTTP/1.1 %d X\r\nContent-Length: %u\r\n\r\n%s",
           status, (unsigned)strlen(json), json);
  spotify_response_start(SPOTIFY_RESP_API);
  CHECK(spotify_response_feed(SPOTIFY_RESP_API, (const uint8_t *)response, strlen(response)) == HTTP_COMPLETE);
  return spotify_api_result(req, 0, now_ms);
}

/* Give the token parser a complete response */
static int token_response(int status, const char *json)
{
  char response[1024];
  snprintf(response, sizeof response, "HTTP/1.1 %d X\r\nContent-Length: %u\r\n\r\n%s",
           status, (unsigned)strlen(json), json);
  spotify_response_start(SPOTIFY_RESP_TOKEN);
  CHECK(spotify_response_feed(SPOTIFY_RESP_TOKEN, (const uint8_t *)response, strlen(response)) == HTTP_COMPLETE);
  return spotify_token_result(100);
}

/* The device, shuffle, repeat and disallowed controls of the playback state */
static void test_player_state(void)
{
  screen_state_t s;
  spotify_init();
  CHECK(api_response(SPOTIFY_REQ_NOW_PLAYING, 0, 200,
                     "{\"device\":{\"name\":\"Kitchen speaker\",\"type\":\"Speaker\",\"volume_percent\":40},"
                     "\"shuffle_state\":true,\"repeat_state\":\"track\",\"is_playing\":true,\"progress_ms\":1000,"
                     "\"actions\":{\"disallows\":{\"skipping_prev\":true,\"pausing\":true,\"resuming\":false}},"
                     "\"item\":{\"id\":\"ad\",\"name\":\"Advert\",\"duration_ms\":30000,\"artists\":[],"
                     "\"album\":{\"name\":\"\",\"images\":[]}}}") == SPOTIFY_API_OK);
  spotify_get_screen(&s, 0);
  CHECK(strcmp(s.device, "Kitchen speaker") == 0 && s.shuffle && s.repeat == SCREEN_REPEAT_TRACK);
  CHECK(s.disallow == (SCREEN_DISALLOW_PREVIOUS | SCREEN_DISALLOW_PAUSE));
  CHECK(!spotify_allowed(SPOTIFY_REQ_PREVIOUS) && spotify_allowed(SPOTIFY_REQ_NEXT));
  CHECK(!spotify_toggle_allowed());     // Playing, and pausing is not allowed

  // No disallows object, repeat of the playlist
  CHECK(api_response(SPOTIFY_REQ_NOW_PLAYING, 0, 200,
                     "{\"device\":{\"name\":\"Phone\"},\"shuffle_state\":false,\"repeat_state\":\"context\","
                     "\"is_playing\":false,\"progress_ms\":0,\"item\":{\"id\":\"t\",\"name\":\"T\",\"duration_ms\":1000,"
                     "\"artists\":[{\"name\":\"A\"}],\"album\":{\"name\":\"B\",\"images\":[]}}}") == SPOTIFY_API_OK);
  spotify_get_screen(&s, 0);
  CHECK(strcmp(s.device, "Phone") == 0 && !s.shuffle && s.repeat == SCREEN_REPEAT_CONTEXT && s.disallow == 0);
  CHECK(spotify_toggle_allowed() && spotify_allowed(SPOTIFY_REQ_PREVIOUS));

  // A device with no item: nothing playing
  CHECK(api_response(SPOTIFY_REQ_NOW_PLAYING, 0, 200,
                     "{\"device\":{\"name\":\"Phone\"},\"is_playing\":false,\"item\":null}") == SPOTIFY_API_OK);
  spotify_get_screen(&s, 0);
  CHECK(s.title[0] == '\0' && s.status_icon == SCREEN_ICON_IDLE && strncmp(s.status, "Nothing playing", 15) == 0);
}

/* A stored token, a token replaced by Spotify, and a refused stored token */
static void test_refresh_token(void)
{
  char t[32];
  spotify_init();
  // CRC-32 of "test-refresh-token", the token in the test spotify_credentials.h
  CHECK(spotify_token_origin() == 0xac514cfbu);
  CHECK(spotify_get_refresh_token(t, sizeof t) == 18 && strcmp(t, "test-refresh-token") == 0);
  CHECK(spotify_get_refresh_token(t, 18) == 0);

  spotify_set_refresh_token("stored-token");
  CHECK(token_response(200, "{\"access_token\":\"a\",\"expires_in\":3600}") == SPOTIFY_TOKEN_OK);
  CHECK(!spotify_refresh_token_changed());
  CHECK(spotify_get_refresh_token(t, sizeof t) == 12 && strcmp(t, "stored-token") == 0);

  CHECK(token_response(200, "{\"access_token\":\"a\",\"expires_in\":3600,\"refresh_token\":\"rotated\"}")
        == SPOTIFY_TOKEN_OK);
  CHECK(spotify_refresh_token_changed());
  CHECK(!spotify_refresh_token_changed());
  CHECK(spotify_get_refresh_token(t, sizeof t) == 7 && strcmp(t, "rotated") == 0);

  // Refused: the token in spotify_credentials.h is tried once
  CHECK(token_response(400, "{\"error\":\"invalid_grant\"}") == SPOTIFY_TOKEN_RETRY);
  CHECK(spotify_refresh_token_changed());
  CHECK(strcmp((spotify_get_refresh_token(t, sizeof t), t), "test-refresh-token") == 0);
  CHECK(token_response(400, "{\"error\":\"invalid_grant\"}") == SPOTIFY_TOKEN_REAUTH);
}

static const char *now_playing(int playing)
{
  static char json[256];
  snprintf(json, sizeof json,
           "{\"is_playing\":%s,\"progress_ms\":124000,\"item\":{\"id\":\"t1\",\"name\":\"Shooting Shark\","
           "\"duration_ms\":430000,\"artists\":[{\"name\":\"Blue Oyster Cult\"}],"
           "\"album\":{\"name\":\"The Revolution By Night\",\"images\":[]}}}",
           playing ? "true" : "false");
  return json;
}

#define RESTRICTED "{\"error\":{\"status\":403,\"message\":\"Player command failed: Restriction violated\",\"reason\":\"UNKNOWN\"}}"

/* The sequence that went wrong on hardware: pause, then a poll still
 * reporting playing, then play. */
static void test_play_pause(void)
{
  unsigned t = 0;
  spotify_init();

  CHECK(api_response(SPOTIFY_REQ_NOW_PLAYING, t, 200, now_playing(1)) == SPOTIFY_API_OK);
  CHECK(!spotify_confirming(t));

  // Press: pause
  t = 1000;
  CHECK(spotify_toggle_play(t) == SPOTIFY_REQ_PAUSE);
  CHECK(spotify_confirming(t));
  CHECK(api_response(SPOTIFY_REQ_PAUSE, t + 200, 204, "") == SPOTIFY_API_OK);

  // A poll that has not caught up yet does not undo the pause
  CHECK(api_response(SPOTIFY_REQ_NOW_PLAYING, t + 700, 200, now_playing(1)) == SPOTIFY_API_OK);
  CHECK(spotify_confirming(t + 700));

  // Press again: play, not a second pause
  t = 2000;
  CHECK(spotify_toggle_play(t) == SPOTIFY_REQ_PLAY);

  // Spotify had not paused yet, so it refuses: treated as done
  CHECK(api_response(SPOTIFY_REQ_PLAY, t + 200, 403, RESTRICTED) == SPOTIFY_API_OK);

  // A poll reporting playing confirms the request
  CHECK(api_response(SPOTIFY_REQ_NOW_PLAYING, t + 700, 200, now_playing(1)) == SPOTIFY_API_OK);
  CHECK(!spotify_confirming(t + 700));
  CHECK(spotify_toggle_play(t + 800) == SPOTIFY_REQ_PAUSE);

  // Spotify never reports the pause: after the confirmation window, polls
  // set the state again
  CHECK(api_response(SPOTIFY_REQ_PAUSE, t + 900, 204, "") == SPOTIFY_API_OK);
  CHECK(spotify_confirming(t + 3800));
  CHECK(!spotify_confirming(t + 3900 + 1));
  CHECK(api_response(SPOTIFY_REQ_NOW_PLAYING, t + 4000, 200, now_playing(1)) == SPOTIFY_API_OK);
  CHECK(spotify_toggle_play(t + 4100) == SPOTIFY_REQ_PAUSE);

  // Other errors are reported and end the confirmation
  CHECK(api_response(SPOTIFY_REQ_PAUSE, t + 4200, 404,
                     "{\"error\":{\"status\":404,\"message\":\"Player command failed: No active device found\",\"reason\":\"NO_ACTIVE_DEVICE\"}}")
        == SPOTIFY_API_FAILED);
  CHECK(!spotify_confirming(t + 4200));
}

/* Polls come quickly after next/previous and just after a track ends */
static void test_poll_delay(void)
{
  unsigned t = 0;
  spotify_init();
  // 124 s into a 430 s track
  CHECK(api_response(SPOTIFY_REQ_NOW_PLAYING, t, 200, now_playing(1)) == SPOTIFY_API_OK);
  CHECK(spotify_poll_delay(t) == 5000);
  // 2 s before the end: poll 300 ms after it
  CHECK(spotify_poll_delay(t + 304000) == 2300);
  // Past the end with no new track yet: every second
  CHECK(spotify_poll_delay(t + 307000) == 1000);

  // Next: poll every 500 ms until the track changes, or for 3 s
  t = 10000;
  spotify_skip_pressed(t);
  CHECK(api_response(SPOTIFY_REQ_NEXT, t + 200, 204, "") == SPOTIFY_API_OK);
  CHECK(spotify_poll_delay(t + 300) == 500);
  CHECK(spotify_poll_delay(t + 3300) == 5000);

  spotify_skip_pressed(t + 4000);
  CHECK(api_response(SPOTIFY_REQ_NEXT, t + 4200, 204, "") == SPOTIFY_API_OK);
  CHECK(spotify_poll_delay(t + 4700) == 500);
  // The new track ends the fast polling
  CHECK(api_response(SPOTIFY_REQ_NOW_PLAYING, t + 5000, 200,
                     "{\"is_playing\":true,\"progress_ms\":0,\"item\":{\"id\":\"t2\",\"name\":\"Next\","
                     "\"duration_ms\":200000,\"artists\":[{\"name\":\"A\"}],\"album\":{\"name\":\"B\",\"images\":[]}}}")
        == SPOTIFY_API_OK);
  CHECK(spotify_poll_delay(t + 5000) == 5000);
}

static void test_touch_commands(void)
{
  uint8_t request[256];
  unsigned argument;
  spotify_init();
  CHECK(spotify_prepare_control(CONTROL_SEEK, 500, 0, &argument) < 0);
  CHECK(api_response(SPOTIFY_REQ_NOW_PLAYING, 0, 200, now_playing(1)) == SPOTIFY_API_OK);

  CHECK(spotify_prepare_control(CONTROL_SHUFFLE, 0, 0, &argument) == SPOTIFY_REQ_SHUFFLE);
  CHECK(argument == 1);
  CHECK(spotify_api_request(SPOTIFY_REQ_SHUFFLE, argument, request, sizeof(request)) > 0);
  CHECK(strstr((char *)request, "PUT /v1/me/player/shuffle?state=true ") != NULL);

  CHECK(spotify_prepare_control(CONTROL_REPEAT, 0, 0, &argument) == SPOTIFY_REQ_REPEAT);
  CHECK(argument == SCREEN_REPEAT_CONTEXT);
  CHECK(spotify_api_request(SPOTIFY_REQ_REPEAT, argument, request, sizeof(request)) > 0);
  CHECK(strstr((char *)request, "PUT /v1/me/player/repeat?state=context ") != NULL);

  CHECK(spotify_prepare_control(CONTROL_SEEK, 1000, 0, &argument) == SPOTIFY_REQ_SEEK);
  CHECK(argument == 429999);
  CHECK(spotify_api_request(SPOTIFY_REQ_SEEK, argument, request, sizeof(request)) > 0);
  CHECK(strstr((char *)request, "PUT /v1/me/player/seek?position_ms=429999 ") != NULL);
}

int main(void)
{
  test_http_response();
  test_play_pause();
  test_poll_delay();
  test_refresh_token();
  test_player_state();
  test_touch_commands();
  printf("%s (%d failures)\n", fails ? "FAILED" : "all passed", fails);
  return fails != 0;
}

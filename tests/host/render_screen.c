// Copyright 2026 XMOS LIMITED.
// This Software is subject to the terms of the XMOS Public Licence: Version 1.

/* Render the now-playing screen on the host, band by band as the display
 * task does, and write each case as a PPM image for checking the layout.
 *
 *   render_screen <output directory>
 */

#include <stdio.h>
#include <string.h>
#include "screen.h"

#define BAND_ROWS 16

static int render(const char *dir, const char *name, const screen_state_t *state,
                  unsigned width, unsigned height)
{
  static uint8_t frame[320 * 320 * 2];
  static uint8_t band[320 * BAND_ROWS * 2];
  for (unsigned y = 0; y < height; y += BAND_ROWS) {
    const unsigned rows = (height - y < BAND_ROWS) ? height - y : BAND_ROWS;
    memset(band, 0xAA, sizeof band);   // Shows any pixel not drawn
    screen_render(state, width, height, y, rows, band);
    memcpy(frame + y * width * 2, band, rows * width * 2);
  }

  // The rows that the display task redraws alone must match the full render
  unsigned y0[3], rows[3];
  static const char *const what[3] = {"progress", "header", "animation"};
  screen_progress_rows(height, &y0[0], &rows[0]);
  screen_header_rows(&y0[1], &rows[1]);
  screen_anim_rows(state, height, &y0[2], &rows[2]);
  for (unsigned i = 0; i < 3; i++) {
    static uint8_t part[320 * 96 * 2];
    if (rows[i] == 0) {
      continue;
    }
    if (rows[i] > 96) {
      printf("FAIL: %s: %u %s rows\n", name, rows[i], what[i]);
      return 1;
    }
    screen_render(state, width, height, y0[i], rows[i], part);
    if (memcmp(part, frame + y0[i] * width * 2, rows[i] * width * 2) != 0) {
      printf("FAIL: %s: %s rows differ from the full render\n", name, what[i]);
      return 1;
    }
  }

  char path[256];
  snprintf(path, sizeof path, "%s/%s_%ux%u.ppm", dir, name, width, height);
  FILE *f = fopen(path, "wb");
  if (f == NULL) {
    perror(path);
    return 1;
  }
  fprintf(f, "P6\n%u %u\n255\n", width, height);
  for (unsigned i = 0; i < width * height; i++) {
    const unsigned c = (frame[2 * i] << 8) | frame[2 * i + 1];
    const unsigned char rgb[3] = {(unsigned char)((c >> 8) & 0xF8), (unsigned char)((c >> 3) & 0xFC),
                                  (unsigned char)((c << 3) & 0xF8)};
    fwrite(rgb, 1, 3, f);
  }
  fclose(f);
  printf("Wrote %s\n", path);
  return 0;
}

int main(int argc, char *argv[])
{
  const char *dir = argc > 1 ? argv[1] : ".";
  int fails = 0;

  screen_state_t playing = {
    .title = "Shooting Shark", .artist = "Blue \xC3\x96yster Cult",
    .album = "The Revolution By Night", .playing = 1, .progress_ms = 124000, .duration_ms = 430000,
    .art_seq = 1, .wifi_bars = 3, .device = "Kitchen speaker", .shuffle = 1,
    .repeat = SCREEN_REPEAT_CONTEXT,
  };
  screen_state_t paused_long = {
    .title = "Don\xE2\x80\x99t Fear the Reaper \xE2\x80\x93 Live at the Hammersmith Odeon, London, 1981 (Remastered)",
    .artist = "Blue \xC3\x96yster Cult with a very long featured artist list here",
    .album = "Some Enormous Deluxe Anniversary Edition Box Set", .playing = 0,
    .progress_ms = 61000, .duration_ms = 3725000, .wifi_bars = 1,
  };
  // For the README screenshot (tools/make_screenshot.py): a made-up track
  screen_state_t readme = {
    .title = "Signals From Tile One", .artist = "The Ring Oscillators",
    .album = "Entropy Pool", .playing = 1, .progress_ms = 84000, .duration_ms = 231000,
    .art_seq = 1, .wifi_bars = 3, .device = "Living room", .shuffle = 1,
  };
  // An advert: skipping, shuffle and repeat not allowed, on a long device name
  screen_state_t advert = {
    .title = "Advertisement", .artist = "", .album = "", .playing = 1, .progress_ms = 9000,
    .duration_ms = 30000, .wifi_bars = 4, .device = "Ross\xE2\x80\x99s MacBook Pro with a long name",
    .repeat = SCREEN_REPEAT_TRACK,
    .disallow = SCREEN_DISALLOW_PREVIOUS | SCREEN_DISALLOW_NEXT | SCREEN_DISALLOW_PAUSE |
                SCREEN_DISALLOW_SHUFFLE | SCREEN_DISALLOW_REPEAT,
  };
  screen_state_t no_art = playing;
  no_art.art_seq = 0;
  no_art.playing = 0;
  no_art.repeat = SCREEN_REPEAT_TRACK;
  no_art.shuffle = 0;
  screen_state_t wifi = { .status = "Connecting to WiFi", .status_icon = SCREEN_ICON_WIFI,
                          .wifi_bars = -1, .anim = 2 };
  screen_state_t connecting = { .status = "Connecting to Spotify", .status_icon = SCREEN_ICON_SPOTIFY,
                                .wifi_bars = 4, .anim = 3 };
  screen_state_t idle = { .status = "Nothing playing\nStart playing on any device",
                          .status_icon = SCREEN_ICON_IDLE, .wifi_bars = 3 };
  screen_state_t no_device = { .status = "No active device\nOpen Spotify on a phone or computer",
                               .status_icon = SCREEN_ICON_IDLE, .wifi_bars = 2 };
  screen_state_t usb = { .status = "Connect USB\nTurn on Internet Sharing on the computer",
                         .status_icon = SCREEN_ICON_USB, .wifi_bars = SCREEN_SIGNAL_NONE, .anim = 3 };
  screen_state_t error = { .status = "Authorise again\nRun tools/spotify_auth.py",
                           .status_icon = SCREEN_ICON_ERROR, .wifi_bars = 3 };

  for (unsigned i = 0; i < 2; i++) {
    const unsigned w = i == 0 ? 320 : 240, h = 240;
    fails += render(dir, "playing", &playing, w, h);
    fails += render(dir, "paused_long", &paused_long, w, h);
    fails += render(dir, "no_art", &no_art, w, h);
    fails += render(dir, "advert", &advert, w, h);
    fails += render(dir, "wifi", &wifi, w, h);
    fails += render(dir, "usb", &usb, w, h);
    fails += render(dir, "connecting", &connecting, w, h);
    fails += render(dir, "idle", &idle, w, h);
    fails += render(dir, "no_device", &no_device, w, h);
    fails += render(dir, "error", &error, w, h);
    fails += render(dir, "readme", &readme, w, h);
  }
  return fails != 0;
}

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

  // The progress rows alone must match the full render
  unsigned p0, prows;
  screen_progress_rows(height, &p0, &prows);
  static uint8_t progress[320 * 64 * 2];
  screen_render(state, width, height, p0, prows, progress);
  if (memcmp(progress, frame + p0 * width * 2, prows * width * 2) != 0) {
    printf("FAIL: %s: progress rows differ from the full render\n", name);
    return 1;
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
    .art_seq = 1, .wifi_bars = 3,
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
    .art_seq = 1, .wifi_bars = 3,
  };
  screen_state_t status = { .status = "No active device. Start playing on a phone or computer.",
                            .wifi_bars = -1 };

  for (unsigned i = 0; i < 2; i++) {
    const unsigned w = i == 0 ? 320 : 240, h = 240;
    fails += render(dir, "playing", &playing, w, h);
    fails += render(dir, "paused_long", &paused_long, w, h);
    fails += render(dir, "status", &status, w, h);
    fails += render(dir, "readme", &readme, w, h);
  }
  return fails != 0;
}

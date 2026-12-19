// Copyright 2026 XMOS LIMITED.
// This Software is subject to the terms of the XMOS Public Licence: Version 1.
#ifndef SCREEN_H_
#define SCREEN_H_

/*
 * The now-playing screen, drawn in horizontal bands so that no frame buffer
 * is needed: the display task renders a band into memory and writes it to
 * the panel, band by band. Plain C, so the layout can be tested on a host.
 */

#include <stdint.h>
#include <xccompat.h>

#define SCREEN_TEXT_MAX   (96)

typedef struct {
  char title[SCREEN_TEXT_MAX];    // UTF-8; empty when nothing is playing
  char artist[SCREEN_TEXT_MAX];
  char album[SCREEN_TEXT_MAX];
  char status[SCREEN_TEXT_MAX];   // Shown instead of the title when it is empty
  int playing;
  unsigned progress_ms;
  unsigned duration_ms;
  unsigned art_seq;               // Album art (art.c) to show, 0 for none
  int wifi_bars;                  // WiFi signal, 0 to 4 bars, or -1 when not connected
} screen_state_t;

/** WiFi signal bars (0 to 4) for a signal strength in dBm. */
int screen_wifi_bars(int rssi_dbm);

/** Render rows [y0, y0 + rows) of a width x height screen into band:
 *  width * rows RGB565 pixels, each most significant byte first. */
void screen_render(REFERENCE_PARAM(const screen_state_t, state), unsigned width, unsigned height,
                   unsigned y0, unsigned rows, uint8_t band[]);

/** The rows holding the header (title and WiFi signal). */
void screen_header_rows(REFERENCE_PARAM(unsigned, y0), REFERENCE_PARAM(unsigned, rows));

/** Size of the (square) album art for a screen width. */
unsigned screen_art_size(unsigned width);

/** The rows holding the progress bar, times and play state, which change
 *  every second while playing. */
void screen_progress_rows(unsigned height, REFERENCE_PARAM(unsigned, y0), REFERENCE_PARAM(unsigned, rows));

#endif // SCREEN_H_

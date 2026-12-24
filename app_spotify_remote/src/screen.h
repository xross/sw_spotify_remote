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
#define SCREEN_DEVICE_MAX (40)

/* Repeat mode (screen_state_t.repeat) */
#define SCREEN_REPEAT_OFF       (0)
#define SCREEN_REPEAT_CONTEXT   (1)   // Repeat the album or playlist
#define SCREEN_REPEAT_TRACK     (2)

/* Controls that Spotify does not allow now (screen_state_t.disallow) */
#define SCREEN_DISALLOW_PREVIOUS  (1u << 0)
#define SCREEN_DISALLOW_NEXT      (1u << 1)
#define SCREEN_DISALLOW_PAUSE     (1u << 2)
#define SCREEN_DISALLOW_RESUME    (1u << 3)
#define SCREEN_DISALLOW_SHUFFLE   (1u << 4)
#define SCREEN_DISALLOW_REPEAT    (1u << 5)
#define SCREEN_DISALLOW_SEEK      (1u << 6)
#define SCREEN_DISALLOW_REPEAT_TRACK (1u << 7)

/* Playback controls shared by the screen and button task. */
typedef enum {
  CONTROL_NONE,
  CONTROL_PLAY_PAUSE,
  CONTROL_NEXT,
  CONTROL_PREVIOUS,
  CONTROL_SHUFFLE,
  CONTROL_REPEAT,
  CONTROL_SEEK,
} control_t;

#define SCREEN_SEEK_SCALE (1000)

/* Icon of a status screen (screen_state_t.status_icon) */
#define SCREEN_ICON_WIFI      (0)   // Connecting to WiFi: arcs light up in turn
#define SCREEN_ICON_SPOTIFY   (1)   // Connecting to Spotify: a spinner
#define SCREEN_ICON_IDLE      (2)   // Nothing to show: a music note
#define SCREEN_ICON_ERROR     (3)   // Something to fix: a red mark
#define SCREEN_ICON_USB       (4)   // Waiting for the USB network: data moves up a USB symbol

/* screen_state_t.wifi_bars when there is no WiFi (the USB version): no bars */
#define SCREEN_SIGNAL_NONE    (-2)

typedef struct {
  char title[SCREEN_TEXT_MAX];    // UTF-8; empty when nothing is playing
  char artist[SCREEN_TEXT_MAX];
  char album[SCREEN_TEXT_MAX];
  char status[SCREEN_TEXT_MAX];   // Shown instead of the title when it is empty: a
                                  // headline, then optionally '\n' and a hint
  int status_icon;                // SCREEN_ICON_
  int playing;
  unsigned progress_ms;
  unsigned duration_ms;
  unsigned art_seq;               // Album art (art.c) to show, 0 for none
  char device[SCREEN_DEVICE_MAX]; // UTF-8 name of the device that plays, or empty
  int shuffle;
  int repeat;                     // SCREEN_REPEAT_
  unsigned disallow;              // SCREEN_DISALLOW_ bits
  int wifi_bars;                  // WiFi signal, 0 to 4 bars, -1 when not connected, or
                                  // SCREEN_SIGNAL_NONE
  unsigned anim;                  // Animation frame, advanced by the display task
  unsigned cal_target;            // 0 for playback, or the calibration target (1 to 3)
} screen_state_t;

/** Period of the animation frames, in milliseconds. */
#define SCREEN_ANIM_MS    (125)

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

/* Return the control at (x, y). For seek, position ranges from 0 to
 * SCREEN_SEEK_SCALE along the progress bar. */
control_t screen_control_at(unsigned width, unsigned height, unsigned x, unsigned y,
                            REFERENCE_PARAM(unsigned, position));

/** The rows that change from one animation frame to the next; rows is 0 if
 *  nothing is animated in this state. */
void screen_anim_rows(REFERENCE_PARAM(const screen_state_t, state), unsigned height,
                      REFERENCE_PARAM(unsigned, y0), REFERENCE_PARAM(unsigned, rows));

#ifndef __XC__
/** The colour of a picture for the background, as 0xRRGGBB: the mean of its
 *  pixels weighted towards vivid ones, at a fixed brightness. count RGB565
 *  pixels, most significant byte first. */
uint32_t screen_tint(const uint8_t rgb565[], unsigned count);
#endif

/** The rows holding the progress bar, times and play state, which change
 *  every second while playing. */
void screen_progress_rows(unsigned height, REFERENCE_PARAM(unsigned, y0), REFERENCE_PARAM(unsigned, rows));

#endif // SCREEN_H_

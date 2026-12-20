// Copyright 2026 XMOS LIMITED.
// This Software is subject to the terms of the XMOS Public Licence: Version 1.

/*
 * Display task: draws the now-playing screen (screen.c) on an SPI LCD
 * (lib_lcd), band by band. The progress advances every second while
 * playing, and the animations every SCREEN_ANIM_MS; only the rows that
 * change are redrawn.
 */

#include <string.h>
#include <xs1.h>
#include "lcd_spi.h"
#include "screen.h"
#include "art.h"
#include "spotify_app.h"

#define DEBUG_UNIT APP
#include "debug_print.h"

#define BAND_ROWS       16
#define MAX_WIDTH       320

#define LCD_DC          0x1     // Control port bit 0
#define LCD_RESET       0x2     // Control port bit 1

#if SPOTIFY_DISPLAY_ST7789
static const lcd_spi_config_t lcd_config = LCD_SPI_CONFIG_ST7789_240X240(0, DISPLAY_SPI_KHZ, LCD_DC, LCD_RESET);
#define LCD_ROTATION    LCD_ROTATION_0
#else
static const lcd_spi_config_t lcd_config = LCD_SPI_CONFIG_ILI9341_240X320(0, DISPLAY_SPI_KHZ, LCD_DC, LCD_RESET);
#define LCD_ROTATION    LCD_ROTATION_90
#endif

static uint8_t band[MAX_WIDTH * BAND_ROWS * 2];

static void draw_rows(client spi_master_if spi, out port p_ctrl, lcd_spi_t &lcd,
                      const screen_state_t &state, unsigned y0, unsigned rows)
{
  const unsigned w = lcd_spi_width(lcd), h = lcd_spi_height(lcd);
  for (unsigned y = y0; y < y0 + rows && y < h; y += BAND_ROWS) {
    unsigned n = y0 + rows - y;
    if (n > BAND_ROWS) n = BAND_ROWS;
    if (n > h - y) n = h - y;
    screen_render(state, w, h, y, n, band);
    lcd_spi_write_rect(spi, p_ctrl, lcd, 0, y, w, n, band);
  }
}

static int same_text(const screen_state_t &a, const screen_state_t &b)
{
  return strcmp(a.title, b.title) == 0 && strcmp(a.artist, b.artist) == 0 &&
         strcmp(a.album, b.album) == 0 && strcmp(a.status, b.status) == 0 &&
         a.status_icon == b.status_icon && a.duration_ms == b.duration_ms &&
         strcmp(a.device, b.device) == 0 && a.shuffle == b.shuffle && a.repeat == b.repeat &&
         a.disallow == b.disallow;
}

void display(server interface display_if i_display, server interface wifi_signal_if ?i_signal,
             client spi_master_if spi, out port p_ctrl)
{
  lcd_spi_t lcd;
  screen_state_t shown, state;
  timer tmr;
  unsigned t, last;         // last: timer value the progress was advanced to
  unsigned anim = 0;        // Animation frame
  unsigned progress_rows_y0, progress_rows;
  int force_redraw = 0;
  int art_drawing = 0;      // Report how long the redraw for new art takes
  int wifi_bars = isnull(i_signal) ? SCREEN_SIGNAL_NONE : -1;   // No signal client: no bars
  unsigned header_y0, header_rows;

  lcd_spi_init(spi, p_ctrl, lcd, lcd_config, LCD_ROTATION);
  debug_printf("Display: %u x %u\n", lcd_spi_width(lcd), lcd_spi_height(lcd));
  screen_progress_rows(lcd_spi_height(lcd), progress_rows_y0, progress_rows);
  screen_header_rows(header_y0, header_rows);

  memset(&state, 0, sizeof(state));
  strcpy(state.status, "Starting");
  state.status_icon = SCREEN_ICON_SPOTIFY;
  state.wifi_bars = wifi_bars;
  shown = state;
  draw_rows(spi, p_ctrl, lcd, shown, 0, lcd_spi_height(lcd));

  tmr :> t;
  last = t;
  while (1) {
    unsigned now_t;
    select {
      case i_display.update(screen_state_t new_state):
        state = new_state;
        state.wifi_bars = wifi_bars;
        tmr :> last;
        break;

      case !isnull(i_signal) => i_signal.signal(int bars):
        wifi_bars = bars;
        state.wifi_bars = bars;
        break;

      // Decoded before returning, so spotify_app() keeps the download
      // until it is done with
      case i_display.art_ready():
        timer dt;
        unsigned d0, d1;
        dt :> d0;
        if (art_decode(screen_art_size(lcd_spi_width(lcd))) == 0) {
          dt :> d1;
          debug_printf("Art: decoded in %u ms\n", (d1 - d0) / XS1_TIMER_KHZ);
          force_redraw = 1;
          art_drawing = 1;
        }
        break;

      case tmr when timerafter(t + SCREEN_ANIM_MS * XS1_TIMER_KHZ) :> t:
        anim++;
        break;
    }

    // Advance the progress in whole milliseconds since the last time
    tmr :> now_t;
    const unsigned ms = (now_t - last) / XS1_TIMER_KHZ;
    last += ms * XS1_TIMER_KHZ;
    if (state.playing) {
      state.progress_ms += ms;
      if (state.duration_ms > 0 && state.progress_ms > state.duration_ms) {
        state.progress_ms = state.duration_ms;
      }
    }
    state.anim = anim;
    const screen_state_t now = state;

    if (force_redraw || !same_text(now, shown) || now.art_seq != shown.art_seq) {
      force_redraw = 0;
      shown = now;
      unsigned r0, r1;
      tmr :> r0;
      draw_rows(spi, p_ctrl, lcd, shown, 0, lcd_spi_height(lcd));
      if (art_drawing) {
        tmr :> r1;
        debug_printf("Art: drawn in %u ms\n", (r1 - r0) / XS1_TIMER_KHZ);
        art_drawing = 0;
      }
    } else {
      if (now.wifi_bars != shown.wifi_bars) {
        shown.wifi_bars = now.wifi_bars;
        draw_rows(spi, p_ctrl, lcd, shown, header_y0, header_rows);
      }
      if (now.playing != shown.playing || now.progress_ms / 1000 != shown.progress_ms / 1000) {
        const int play_changed = now.playing != shown.playing;
        shown.playing = now.playing;
        shown.progress_ms = now.progress_ms;
        draw_rows(spi, p_ctrl, lcd, shown, progress_rows_y0, progress_rows);
        if (play_changed) {
          // The header shows the play state too
          draw_rows(spi, p_ctrl, lcd, shown, header_y0, header_rows);
        }
      }
      if (now.anim != shown.anim) {
        unsigned a0, arows;
        shown.anim = now.anim;
        screen_anim_rows(shown, lcd_spi_height(lcd), a0, arows);
        if (arows > 0) {
          draw_rows(spi, p_ctrl, lcd, shown, a0, arows);
        }
      }
    }
  }
}

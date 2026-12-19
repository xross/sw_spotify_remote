// Copyright 2026 XMOS LIMITED.
// This Software is subject to the terms of the XMOS Public Licence: Version 1.

#include <stdio.h>
#include <string.h>
#include "art.h"
#include "fonts.h"
#include "screen.h"

#define RGB565(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))

#define COLOUR_BG       RGB565(0, 0, 0)
#define COLOUR_TITLE    RGB565(255, 255, 255)
#define COLOUR_ARTIST   RGB565(200, 200, 200)
#define COLOUR_ALBUM    RGB565(130, 130, 130)
#define COLOUR_ACCENT   RGB565(30, 215, 96)     // Spotify green
#define COLOUR_BAR      RGB565(70, 70, 70)
#define COLOUR_NO_ART   RGB565(40, 40, 40)
#define COLOUR_SIGNAL   RGB565(230, 230, 230)
#define COLOUR_NO_SIGNAL RGB565(70, 70, 70)
#define COLOUR_OFFLINE  RGB565(220, 60, 60)

/* Layout */
#define MARGIN          8
#define HEADER_Y        6
#define TOP_Y           28          // Art, and the title beside it
#define GAP             8           // Between the art and the text
#define TITLE_LINE      26          // Height of a title line
#define TITLE_MAX_LINES 3           // Leaves room for the artist and album
#define WIDE_ART        150         // Art size when the screen is at least WIDE_MIN wide
#define NARROW_ART      96
#define WIDE_MIN        300
#define HEADER_ROWS     24          // Rows redrawn when the WiFi signal changes
#define SIGNAL_BARS     4
#define SIGNAL_BAR_W    3
#define SIGNAL_GAP      2
#define SIGNAL_BOTTOM   19          // Bottom row of the bars, level with the header text
#define BAR_FROM_BOTTOM 44          // Progress bar position from the bottom
#define BAR_HEIGHT      4
#define TIME_FROM_BOTTOM 32         // Times
#define ICON_SIZE       16

/* A band of the screen being rendered */
typedef struct {
  uint8_t *pixels;
  unsigned width;
  int y0;
  int rows;
} band_t;

static void fill(const band_t *b, int x, int y, int w, int h, uint16_t colour)
{
  int y1 = y + h;
  if (y < b->y0) y = b->y0;
  if (y1 > b->y0 + b->rows) y1 = b->y0 + b->rows;
  if (x < 0) { w += x; x = 0; }
  if (x + w > (int)b->width) w = (int)b->width - x;
  if (w <= 0) return;
  for (; y < y1; y++) {
    uint8_t *p = b->pixels + ((unsigned)(y - b->y0) * b->width + (unsigned)x) * 2;
    for (int i = 0; i < w; i++) {
      *p++ = colour >> 8;
      *p++ = colour & 0xFF;
    }
  }
}

static void pixel(const band_t *b, int x, int y, uint16_t colour)
{
  if (y >= b->y0 && y < b->y0 + b->rows && x >= 0 && x < (int)b->width) {
    uint8_t *p = b->pixels + ((unsigned)(y - b->y0) * b->width + (unsigned)x) * 2;
    p[0] = colour >> 8;
    p[1] = colour & 0xFF;
  }
}

/*
 * Text
 */

/* Decode the next UTF-8 character, or U+FFFD for a bad sequence */
static unsigned utf8_next(const char **s)
{
  const unsigned char *p = (const unsigned char *)*s;
  unsigned cp, extra;
  if (p[0] < 0x80) { cp = p[0]; extra = 0; }
  else if ((p[0] & 0xE0) == 0xC0) { cp = p[0] & 0x1F; extra = 1; }
  else if ((p[0] & 0xF0) == 0xE0) { cp = p[0] & 0x0F; extra = 2; }
  else if ((p[0] & 0xF8) == 0xF0) { cp = p[0] & 0x07; extra = 3; }
  else { *s += 1; return 0xFFFD; }
  for (unsigned i = 1; i <= extra; i++) {
    if ((p[i] & 0xC0) != 0x80) {
      *s += i;
      return 0xFFFD;
    }
    cp = (cp << 6) | (p[i] & 0x3F);
  }
  *s += 1 + extra;
  return cp;
}

/* end may be NULL: the text runs to its NUL */
static int more(const char *s, const char *end)
{
  return *s != '\0' && (end == NULL || s < end);
}

static unsigned utf8_length(const char *s, const char *end)
{
  unsigned n = 0;
  while (more(s, end)) {
    utf8_next(&s);
    n++;
  }
  return n;
}

static const uint8_t *glyph(const font_t *f, unsigned cp)
{
  int lo = 0, hi = f->count - 1;
  while (lo <= hi) {
    const int mid = (lo + hi) / 2;
    if (f->code_points[mid] == cp) {
      return f->bitmaps + (unsigned)mid * f->height * f->bytes_per_row;
    }
    if (f->code_points[mid] < cp) lo = mid + 1; else hi = mid - 1;
  }
  return cp == '?' ? NULL : glyph(f, '?');
}

static void draw_char(const band_t *b, int x, int y, const font_t *f, unsigned cp, uint16_t colour)
{
  const uint8_t *g = glyph(f, cp);
  if (g == NULL || y >= b->y0 + b->rows || y + f->height <= b->y0) {
    return;
  }
  for (int row = 0; row < f->height; row++) {
    const int py = y + row;
    if (py < b->y0 || py >= b->y0 + b->rows) {
      continue;
    }
    const uint8_t *bits = g + row * f->bytes_per_row;
    for (int col = 0; col < f->width; col++) {
      if (bits[col >> 3] & (0x80 >> (col & 7))) {
        pixel(b, x + col, py, colour);
      }
    }
  }
}

/* Draw the text from s to end (or its NUL), at most max_chars characters;
 * if it is longer, the last one shown is an ellipsis. */
static void draw_text(const band_t *b, int x, int y, const font_t *f, const char *s,
                      const char *end, unsigned max_chars, uint16_t colour)
{
  const unsigned length = utf8_length(s, end);
  for (unsigned i = 0; more(s, end) && i < max_chars; i++) {
    unsigned cp = utf8_next(&s);
    if (length > max_chars && i == max_chars - 1) {
      cp = 0x2026;
    }
    draw_char(b, x + (int)(i * f->width), y, f, cp, colour);
  }
}

/* Where to end the first line of s to fit max_chars, breaking after a space
 * if possible. Returns a pointer into s; *next is the start of the next line. */
static const char *wrap(const char *s, unsigned max_chars, const char **next)
{
  const char *p = s, *last_space = NULL;
  unsigned n = 0;
  while (*p && n < max_chars) {
    if (*p == ' ') {
      last_space = p;
    }
    utf8_next(&p);
    n++;
  }
  if (*p == '\0' || *p == ' ') {
    *next = (*p == ' ') ? p + 1 : p;
    return p;
  }
  if (last_space != NULL) {
    *next = last_space + 1;
    return last_space;
  }
  *next = p;
  return p;
}

/*
 * Screen
 */
static void format_time(char *out, unsigned max, unsigned ms)
{
  const unsigned s = ms / 1000;
  snprintf(out, max, "%u:%02u", s / 60, s % 60);
}

static void draw_play_state(const band_t *b, int x, int y, int playing)
{
  if (playing) {
    // Right-pointing triangle, ICON_SIZE - 2 rows high
    const int rows = ICON_SIZE - 2, length = ICON_SIZE - 4;
    for (int r = 0; r < rows; r++) {
      const int d = 2 * r - (rows - 1);               // Distance from the middle row, doubled
      const int len = length - ((d < 0 ? -d : d) * length) / rows;   // Tapers to a point
      fill(b, x + 3, y + 1 + r, len, 1, COLOUR_ACCENT);
    }
  } else {
    fill(b, x + 3, y + 1, 4, ICON_SIZE - 2, COLOUR_ACCENT);
    fill(b, x + 9, y + 1, 4, ICON_SIZE - 2, COLOUR_ACCENT);
  }
}

void screen_progress_rows(unsigned height, unsigned *y0, unsigned *rows)
{
  *y0 = height - BAR_FROM_BOTTOM;
  *rows = BAR_FROM_BOTTOM - TIME_FROM_BOTTOM + 16 + 2;
}

int screen_wifi_bars(int rssi_dbm)
{
  if (rssi_dbm >= -55) return 4;
  if (rssi_dbm >= -65) return 3;
  if (rssi_dbm >= -75) return 2;
  if (rssi_dbm >= -85) return 1;
  return 0;
}

void screen_header_rows(unsigned *y0, unsigned *rows)
{
  *y0 = 0;
  *rows = HEADER_ROWS;
}

/* Signal bars of increasing height at the top right; red and empty when
 * not connected */
static void draw_signal(const band_t *b, int right, int bars)
{
  const int x0 = right - SIGNAL_BARS * (SIGNAL_BAR_W + SIGNAL_GAP) + SIGNAL_GAP;
  for (int i = 0; i < SIGNAL_BARS; i++) {
    const int h = 4 + 3 * i;
    const uint16_t colour = bars < 0 ? COLOUR_OFFLINE : (i < bars ? COLOUR_SIGNAL : COLOUR_NO_SIGNAL);
    fill(b, x0 + i * (SIGNAL_BAR_W + SIGNAL_GAP), SIGNAL_BOTTOM - h + 1, SIGNAL_BAR_W, h, colour);
  }
}

unsigned screen_art_size(unsigned width)
{
  return width >= WIDE_MIN ? WIDE_ART : NARROW_ART;
}

static void draw_art(const band_t *b, int x, int y, unsigned size, unsigned seq)
{
  const uint8_t *art = seq != 0 ? art_pixels(seq, size) : NULL;
  if (art == NULL) {
    fill(b, x, y, (int)size, (int)size, COLOUR_NO_ART);
    return;
  }
  for (int row = 0; row < (int)size; row++) {
    const int py = y + row;
    if (py >= b->y0 && py < b->y0 + b->rows) {
      memcpy(b->pixels + ((unsigned)(py - b->y0) * b->width + (unsigned)x) * 2,
             art + (unsigned)row * size * 2, size * 2);
    }
  }
}

/* Draw up to max_lines of text, wrapped at max_chars; the last line ends
 * with an ellipsis if the text is longer. Returns the lines used. */
static int draw_wrapped(const band_t *b, int x, int y, const font_t *f, int line_height,
                        const char *text, unsigned max_chars, int max_lines, uint16_t colour)
{
  int lines = 0;
  for (const char *line = text; *line && lines < max_lines; lines++) {
    const char *next = NULL;
    const char *end = (lines == max_lines - 1) ? NULL : wrap(line, max_chars, &next);
    draw_text(b, x, y + lines * line_height, f, line, end, max_chars, colour);
    if (end == NULL) {
      return lines + 1;
    }
    line = next;
  }
  return lines;
}

void screen_render(const screen_state_t *state, unsigned width, unsigned height,
                   unsigned y0, unsigned rows, uint8_t band[])
{
  const band_t b = {band, width, (int)y0, (int)rows};
  const int w = (int)width, h = (int)height;
  const unsigned full_small = (width - 2 * MARGIN) / font_small.width;
  const unsigned full_large = (width - 2 * MARGIN) / font_large.width;

  fill(&b, 0, (int)y0, w, (int)rows, COLOUR_BG);

  draw_text(&b, MARGIN, HEADER_Y, &font_small, "Spotify", NULL, full_small, COLOUR_ACCENT);
  draw_signal(&b, w - MARGIN, state->wifi_bars);

  if (state->title[0] == '\0') {
    (void)draw_wrapped(&b, MARGIN, TOP_Y, &font_large, TITLE_LINE, state->status, full_large, 3,
                       COLOUR_TITLE);
    return;
  }

  // Art on the left, the title beside it. On a wide screen the artist and
  // album follow the title; on a narrow one they go below the art.
  const unsigned art = screen_art_size(width);
  const int wide = width >= WIDE_MIN;
  const int text_x = MARGIN + (int)art + GAP;
  const unsigned text_w = width - (unsigned)text_x - MARGIN;
  draw_art(&b, MARGIN, TOP_Y, art, state->art_seq);

  const int title_lines = draw_wrapped(&b, text_x, TOP_Y, &font_large, TITLE_LINE, state->title,
                                       text_w / font_large.width, TITLE_MAX_LINES, COLOUR_TITLE);
  int meta_x, meta_y;
  unsigned meta_chars;
  int meta_lines;
  if (wide) {
    meta_x = text_x;
    meta_y = TOP_Y + title_lines * TITLE_LINE + 6;
    meta_chars = text_w / font_small.width;
    meta_lines = 2;     // Each of artist and album may wrap once
  } else {
    meta_x = MARGIN;
    meta_y = TOP_Y + (int)art + GAP;
    meta_chars = full_small;
    meta_lines = 1;
  }
  const int artist_lines = draw_wrapped(&b, meta_x, meta_y, &font_small, 18, state->artist,
                                        meta_chars, meta_lines, COLOUR_ARTIST);
  (void)draw_wrapped(&b, meta_x, meta_y + artist_lines * 18 + 4, &font_small, 18, state->album,
                     meta_chars, meta_lines, COLOUR_ALBUM);

  // Progress bar
  const int bar_w = w - 2 * MARGIN;
  int done = 0;
  if (state->duration_ms > 0) {
    const unsigned p = state->progress_ms < state->duration_ms ? state->progress_ms : state->duration_ms;
    done = (int)((unsigned long long)p * (unsigned)bar_w / state->duration_ms);
  }
  fill(&b, MARGIN, h - BAR_FROM_BOTTOM, done, BAR_HEIGHT, COLOUR_ACCENT);
  fill(&b, MARGIN + done, h - BAR_FROM_BOTTOM, bar_w - done, BAR_HEIGHT, COLOUR_BAR);

  // Times and play state
  char pos[12], dur[12];
  format_time(pos, sizeof(pos), state->progress_ms);
  format_time(dur, sizeof(dur), state->duration_ms);
  draw_text(&b, MARGIN, h - TIME_FROM_BOTTOM, &font_small, pos, NULL, 8, COLOUR_ARTIST);
  draw_text(&b, w - MARGIN - (int)strlen(dur) * font_small.width, h - TIME_FROM_BOTTOM,
            &font_small, dur, NULL, 8, COLOUR_ARTIST);
  draw_play_state(&b, w / 2 - ICON_SIZE / 2, h - TIME_FROM_BOTTOM, state->playing);
}

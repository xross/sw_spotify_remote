// Copyright 2026 XMOS LIMITED.
// This Software is subject to the terms of the XMOS Public Licence: Version 1.

#include <stdio.h>
#include <string.h>
#include "fonts.h"
#include "screen.h"

#define RGB565(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))

#define COLOUR_BG       RGB565(0, 0, 0)
#define COLOUR_TITLE    RGB565(255, 255, 255)
#define COLOUR_ARTIST   RGB565(200, 200, 200)
#define COLOUR_ALBUM    RGB565(130, 130, 130)
#define COLOUR_ACCENT   RGB565(30, 215, 96)     // Spotify green
#define COLOUR_BAR      RGB565(70, 70, 70)

/* Layout */
#define MARGIN          8
#define HEADER_Y        6
#define TITLE_Y         32
#define TITLE_LINES     2
#define TITLE_GAP       2
#define ARTIST_Y        (TITLE_Y + TITLE_LINES * (24 + TITLE_GAP) + 8)
#define ALBUM_Y         (ARTIST_Y + 20)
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
      const int len = length - ((d < 0 ? -d : d) * length) / (2 * rows);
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

void screen_render(const screen_state_t *state, unsigned width, unsigned height,
                   unsigned y0, unsigned rows, uint8_t band[])
{
  const band_t b = {band, width, (int)y0, (int)rows};
  const int w = (int)width, h = (int)height;
  const unsigned small_chars = (width - 2 * MARGIN) / font_small.width;
  const unsigned large_chars = (width - 2 * MARGIN) / font_large.width;

  fill(&b, 0, (int)y0, w, (int)rows, COLOUR_BG);

  draw_text(&b, MARGIN, HEADER_Y, &font_small, "Spotify", NULL, small_chars, COLOUR_ACCENT);

  if (state->title[0] == '\0') {
    const char *next;
    const char *end = wrap(state->status, large_chars, &next);
    draw_text(&b, MARGIN, TITLE_Y, &font_large, state->status, end, large_chars, COLOUR_TITLE);
    draw_text(&b, MARGIN, TITLE_Y + 24 + TITLE_GAP, &font_large, next, NULL, large_chars, COLOUR_TITLE);
    return;
  }

  // Title on up to two lines, then artist and album
  const char *line = state->title;
  for (int i = 0; i < TITLE_LINES && *line; i++) {
    const char *next;
    const char *end = (i == TITLE_LINES - 1) ? NULL : wrap(line, large_chars, &next);
    draw_text(&b, MARGIN, TITLE_Y + i * (24 + TITLE_GAP), &font_large, line, end, large_chars,
              COLOUR_TITLE);
    if (end == NULL) {
      break;
    }
    line = next;
  }
  draw_text(&b, MARGIN, ARTIST_Y, &font_small, state->artist, NULL, small_chars, COLOUR_ARTIST);
  draw_text(&b, MARGIN, ALBUM_Y, &font_small, state->album, NULL, small_chars, COLOUR_ALBUM);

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

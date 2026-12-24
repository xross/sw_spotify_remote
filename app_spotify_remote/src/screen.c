// Copyright 2026 XMOS LIMITED.
// This Software is subject to the terms of the XMOS Public Licence: Version 1.

/*
 * Each pixel is a function of the state and its position only, so a band
 * drawn alone (the header, the progress rows or an animation) is the same
 * as in a full redraw. Shapes with curved edges are blended with the pixels
 * already in the band, which the band's background was drawn into first.
 *
 * Float arithmetic here is multiplication, addition and comparison only:
 * there is no float division or sqrtf(), whose runtime routines have no
 * resource figures (thread, timer and channel end counts) in XTC 15.3.1, so
 * the constraint check of the tile would pass only with caveats.
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "art.h"
#include "fonts.h"
#include "screen.h"
#include "touch.h"

#define RGB(r, g, b)    ((uint32_t)(((r) << 16) | ((g) << 8) | (b)))
#define RGB565(c)       ((uint16_t)((((c) >> 8) & 0xF800) | (((c) >> 5) & 0x07E0) | (((c) & 0xFF) >> 3)))

#define COLOUR_WHITE    RGB(255, 255, 255)
#define COLOUR_TEXT     RGB(240, 240, 240)
#define COLOUR_ARTIST   RGB(215, 215, 215)
#define COLOUR_DIM      RGB(160, 160, 160)
#define COLOUR_ACCENT   RGB(30, 215, 96)     // Spotify green
#define COLOUR_RED      RGB(230, 70, 70)
#define COLOUR_ICON     RGB(16, 16, 16)      // On the play button
#define COLOUR_BASE     RGB(8, 8, 10)        // Bottom of the background

/* Background colours of the screens without album art */
#define TINT_PLAYING    RGB(40, 90, 70)
#define TINT_CONNECTING RGB(20, 95, 75)
#define TINT_IDLE       RGB(55, 50, 120)
#define TINT_ERROR      RGB(125, 35, 35)

/* Layout */
#define MARGIN          8
#define HEADER_ROWS     26          // Rows redrawn for the WiFi signal and the equaliser
#define HEADER_TEXT_Y   6
#define HEADER_BASE     19          // Bottom row of the equaliser and the signal bars
#define TOP_Y           30          // Art, and the title beside it
#define GAP             10          // Between the art and the text
#define TITLE_LINE      26          // Height of a title line
#define TITLE_MAX_LINES 3           // Leaves room for the artist and album
#define META_LINE       18
#define WIDE_ART        150         // Art size when the screen is at least WIDE_MIN wide
#define NARROW_ART      96
#define WIDE_MIN        300
#define ART_RADIUS      8
#define BAR_FROM_BOTTOM 48          // Middle of the progress bar, from the bottom
#define BAR_HEIGHT      4
#define BAR_INSET       56          // Ends of the bar from the screen edges: room for the times
#define KNOB_RADIUS     5.5f
#define TIME_FROM_BOTTOM 56         // Top of the times, at the ends of the bar
#define BUTTON_FROM_BOTTOM 20       // Middle of the play button
#define BUTTON_RADIUS   16.0f
#define SKIP_OFFSET     50          // Previous and next icons, from the middle
#define MODE_OFFSET     100         // Shuffle and repeat icons, from the middle, at most
#define PROGRESS_FROM_BOTTOM 60     // First row of the progress rows
#define ICON_Y          84          // Middle of the icon of a status screen
#define ICON_HALF       42          // Rows above and below it that the icon can use
#define STATUS_Y        138         // Headline of a status screen

/* A band of the screen being rendered */
typedef struct {
  uint8_t *pixels;
  unsigned width;
  int y0;
  int rows;
} band_t;

/*
 * Pixels
 */
static int in_band(const band_t *b, int x, int y)
{
  return y >= b->y0 && y < b->y0 + b->rows && x >= 0 && x < (int)b->width;
}

static uint8_t *at(const band_t *b, int x, int y)
{
  return b->pixels + ((unsigned)(y - b->y0) * b->width + (unsigned)x) * 2;
}

static void put(const band_t *b, int x, int y, uint32_t colour)
{
  if (in_band(b, x, y)) {
    const uint16_t c = RGB565(colour);
    uint8_t *p = at(b, x, y);
    p[0] = (uint8_t)(c >> 8);
    p[1] = (uint8_t)c;
  }
}

/* Mix from and to, with weight a256 (0 to 256) for to */
static uint32_t mix(uint32_t from, uint32_t to, int a256)
{
  uint32_t out = 0;
  for (int shift = 0; shift <= 16; shift += 8) {
    const int f = (int)((from >> shift) & 0xFF), t = (int)((to >> shift) & 0xFF);
    out |= (uint32_t)(f + (((t - f) * a256 + 128) >> 8)) << shift;
  }
  return out;
}

/* Blend colour over the pixel at (x, y), with opacity a */
static void blend(const band_t *b, int x, int y, uint32_t colour, float a)
{
  const int a256 = (int)(a * 256.0f + 0.5f);
  if (a256 <= 0 || !in_band(b, x, y)) {
    return;
  }
  if (a256 < 256) {
    const uint8_t *p = at(b, x, y);
    const unsigned c = (p[0] << 8) | p[1];
    const uint32_t old = RGB(((c >> 8) & 0xF8) | (c >> 13), ((c >> 3) & 0xFC) | ((c >> 9) & 3),
                             ((c << 3) & 0xF8) | ((c >> 2) & 7));
    colour = mix(old, colour, a256);
  }
  put(b, x, y, colour);
}

static void fill(const band_t *b, int x, int y, int w, int h, uint32_t colour)
{
  for (int py = y; py < y + h; py++) {
    if (py >= b->y0 && py < b->y0 + b->rows) {
      for (int px = x; px < x + w; px++) {
        put(b, px, py, colour);
      }
    }
  }
}

/* Clip the rows [y0, y1) to the band */
static int clip_rows(const band_t *b, int *y0, int *y1)
{
  if (*y0 < b->y0) *y0 = b->y0;
  if (*y1 > b->y0 + b->rows) *y1 = b->y0 + b->rows;
  return *y0 < *y1;
}

/* Reciprocal square root by Newton steps, which need multiplication only.
 * Relative error below 1e-6. x must be positive. */
static float rsqrt_mul(float x)
{
  union { float f; uint32_t i; } u = {x};
  u.i = 0x5F3759DFu - (u.i >> 1);
  float y = u.f;
  for (int i = 0; i < 3; i++) {
    y = y * (1.5f - 0.5f * x * y * y);
  }
  return y;
}

static float sqrt_mul(float x)
{
  return x <= 0.0f ? 0.0f : x * rsqrt_mul(x);
}

/* Coverage of a pixel by a shape, from the signed distance of its middle
 * to the edge (negative inside) */
static float coverage(float d)
{
  return d <= -0.5f ? 1.0f : (d >= 0.5f ? 0.0f : 0.5f - d);
}

/*
 * Shapes, with smooth edges
 */
static void disc(const band_t *b, float cx, float cy, float r, uint32_t colour, float a)
{
  int y0 = (int)floorf(cy - r - 1), y1 = (int)ceilf(cy + r + 1);
  if (!clip_rows(b, &y0, &y1)) return;
  const float inner = r > 0.5f ? (r - 0.5f) * (r - 0.5f) : 0, outer = (r + 0.5f) * (r + 0.5f);
  for (int y = y0; y < y1; y++) {
    for (int x = (int)floorf(cx - r - 1); x <= (int)ceilf(cx + r + 1); x++) {
      const float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
      const float d2 = dx * dx + dy * dy;
      if (d2 <= inner) {
        blend(b, x, y, colour, a);
      } else if (d2 < outer) {
        blend(b, x, y, colour, a * coverage(sqrt_mul(d2) - r));
      }
    }
  }
}

/* Distance from the middle of pixel (x, y) to a rounded rectangle */
static float rounded_rect_distance(int x, int y, float x0, float y0, float w, float h, float r)
{
  const float qx = fabsf(x + 0.5f - (x0 + w * 0.5f)) - (w * 0.5f - r);
  const float qy = fabsf(y + 0.5f - (y0 + h * 0.5f)) - (h * 0.5f - r);
  if (qx <= 0 || qy <= 0) {
    return (qx > qy ? qx : qy) - r;     // Along a straight edge, or inside
  }
  return sqrt_mul(qx * qx + qy * qy) - r;  // In a corner
}

/* hole_*: a square that the caller draws over next, so need not be
 * drawn (hole_w 0 for none) */
static void rounded_rect_hole(const band_t *b, float x0, float y0, float w, float h, float r,
                              uint32_t colour, float a, int hole_x, int hole_y, int hole_w)
{
  int ya = (int)floorf(y0), yb = (int)ceilf(y0 + h);
  if (!clip_rows(b, &ya, &yb)) return;
  for (int y = ya; y < yb; y++) {
    const int in_hole_rows = y >= hole_y && y < hole_y + hole_w;
    for (int x = (int)floorf(x0); x < (int)ceilf(x0 + w); x++) {
      if (in_hole_rows && x >= hole_x && x < hole_x + hole_w) {
        x = hole_x + hole_w - 1;
        continue;
      }
      blend(b, x, y, colour, a * coverage(rounded_rect_distance(x, y, x0, y0, w, h, r)));
    }
  }
}

static void rounded_rect(const band_t *b, float x0, float y0, float w, float h, float r,
                         uint32_t colour, float a)
{
  rounded_rect_hole(b, x0, y0, w, h, r, colour, a, 0, 0, 0);
}

/* Outline of a rounded rectangle: a line of width t along its edge */
static void rounded_ring(const band_t *b, float x0, float y0, float w, float h, float r, float t,
                         uint32_t colour, float a)
{
  int ya = (int)floorf(y0 - t), yb = (int)ceilf(y0 + h + t);
  if (!clip_rows(b, &ya, &yb)) return;
  for (int y = ya; y < yb; y++) {
    for (int x = (int)floorf(x0 - t); x < (int)ceilf(x0 + w + t); x++) {
      const float d = fabsf(rounded_rect_distance(x, y, x0, y0, w, h, r)) - t * 0.5f;
      blend(b, x, y, colour, a * coverage(d));
    }
  }
}

/* Line from (x0, y0) to (x1, y1) with round ends, of radius r */
static void segment(const band_t *b, float x0, float y0, float x1, float y1, float r,
                    uint32_t colour, float a)
{
  const float dx = x1 - x0, dy = y1 - y0;
  const float len2 = dx * dx + dy * dy;
  const float rl = rsqrt_mul(len2);
  const float inv_len2 = rl * rl;
  int ya = (int)floorf((y0 < y1 ? y0 : y1) - r - 1), yb = (int)ceilf((y0 > y1 ? y0 : y1) + r + 1);
  if (!clip_rows(b, &ya, &yb)) return;
  const int xa = (int)floorf((x0 < x1 ? x0 : x1) - r - 1), xb = (int)ceilf((x0 > x1 ? x0 : x1) + r + 1);
  for (int y = ya; y < yb; y++) {
    for (int x = xa; x < xb; x++) {
      const float px = x + 0.5f - x0, py = y + 0.5f - y0;
      float t = (px * dx + py * dy) * inv_len2;
      t = t < 0 ? 0 : (t > 1 ? 1 : t);
      const float ex = px - t * dx, ey = py - t * dy;
      blend(b, x, y, colour, a * coverage(sqrt_mul(ex * ex + ey * ey) - r));
    }
  }
}

/* Triangle pointing right (dir 1) or left (-1), with its point at x_tip;
 * slope is length / half_h */
static void triangle(const band_t *b, float x_tip, float cy, float length, float half_h, float slope,
                     int dir, uint32_t colour, float a)
{
  int y0 = (int)floorf(cy - half_h), y1 = (int)ceilf(cy + half_h);
  if (!clip_rows(b, &y0, &y1)) return;
  const float x_base = x_tip - dir * length;
  for (int y = y0; y < y1; y++) {
    const float from_middle = fabsf(y + 0.5f - cy);
    const float edge = x_tip - dir * slope * from_middle;   // Sloping edge at this row
    for (int x = (int)floorf(dir > 0 ? x_base : x_tip) - 1; x <= (int)ceilf(dir > 0 ? x_tip : x_base) + 1; x++) {
      const float px = x + 0.5f;
      const float to_edge = dir > 0 ? px - edge : edge - px;          // Positive beyond the slope
      const float to_base = dir > 0 ? x_base - px : px - x_base;      // Positive behind the base
      const float dist = (to_edge > to_base ? to_edge : to_base) * 0.85f;
      blend(b, x, y, colour, a * coverage(dist) * (from_middle <= half_h ? 1.0f : 0.0f));
    }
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

/* end may be NULL: the text runs to its NUL (or a newline) */
static int more(const char *s, const char *end)
{
  return *s != '\0' && *s != '\n' && (end == NULL || s < end);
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

static void draw_char(const band_t *b, int x, int y, const font_t *f, unsigned cp, uint32_t colour)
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
        put(b, x + col, py, colour);
      }
    }
  }
}

/* Draw the text from s to end (or its NUL or newline), at most max_chars
 * characters, pitch pixels apart; if it is longer, the last one shown is an
 * ellipsis. */
static void draw_text(const band_t *b, int x, int y, const font_t *f, int pitch, const char *s,
                      const char *end, unsigned max_chars, uint32_t colour)
{
  const unsigned length = utf8_length(s, end);
  for (unsigned i = 0; more(s, end) && i < max_chars; i++) {
    unsigned cp = utf8_next(&s);
    if (length > max_chars && i == max_chars - 1) {
      cp = 0x2026;
    }
    draw_char(b, x + (int)i * pitch, y, f, cp, colour);
  }
}

/* Where to end the first line of s to fit max_chars, breaking after a space
 * if possible. Returns a pointer into s; *next is the start of the next line. */
static const char *wrap(const char *s, unsigned max_chars, const char **next)
{
  const char *p = s, *last_space = NULL;
  unsigned n = 0;
  while (*p && *p != '\n' && n < max_chars) {
    if (*p == ' ') {
      last_space = p;
    }
    utf8_next(&p);
    n++;
  }
  if (*p == '\0' || *p == ' ' || *p == '\n') {
    *next = (*p == ' ' || *p == '\n') ? p + 1 : p;
    return p;
  }
  if (last_space != NULL) {
    *next = last_space + 1;
    return last_space;
  }
  *next = p;
  return p;
}

/* Draw up to max_lines of text, wrapped at max_chars, from x or centred in
 * the screen width if centre is set; the last line ends with an ellipsis if
 * the text is longer. Stops at a newline. Returns the lines used. */
static int draw_wrapped(const band_t *b, int x, int y, const font_t *f, int line_height,
                        const char *text, unsigned max_chars, int max_lines, int centre,
                        uint32_t colour)
{
  int lines = 0;
  for (const char *line = text; *line && *line != '\n' && lines < max_lines; lines++) {
    const char *next = NULL;
    const char *end = (lines == max_lines - 1) ? NULL : wrap(line, max_chars, &next);
    if (centre) {
      unsigned n = utf8_length(line, end);
      if (n > max_chars) n = max_chars;
      x = ((int)b->width - (int)n * f->width) / 2;
    }
    draw_text(b, x, y + lines * line_height, f, f->width, line, end, max_chars, colour);
    if (end == NULL || *end == '\n') {
      return lines + 1;
    }
    line = next;
  }
  return lines;
}

/*
 * Background: a vertical gradient from the tint to near black, with an
 * ordered dither so that RGB565 does not show steps
 */
static const uint8_t bayer4[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};

static int clamp255(int v)
{
  return v < 0 ? 0 : (v > 255 ? 255 : v);
}

static void background(const band_t *b, unsigned height, uint32_t tint)
{
  const unsigned fade = height * 72 / 100;     // Rows from the tint to the base colour
  for (int y = b->y0; y < b->y0 + b->rows; y++) {
    const unsigned t = (unsigned)y < fade ? (unsigned)y * 256 / fade : 256;
    const int k = (int)((256 - t) * (256 - t));      // Weight of the tint, in 1/65536
    // Channels in 1/16 units, for the dither
    int ch[3];
    for (int i = 0; i < 3; i++) {
      const int shift = 16 - 8 * i;
      const int top = (int)((tint >> shift) & 0xFF), base = (int)((COLOUR_BASE >> shift) & 0xFF);
      ch[i] = base * 16 + (((top - base) * 16 * k) >> 16);
    }
    uint8_t pattern[4][2];
    for (int x = 0; x < 4; x++) {
      const int d = bayer4[y & 3][x];
      const int r = clamp255((ch[0] + d * 8 - 60) >> 4) >> 3;
      const int g = clamp255((ch[1] + d * 4 - 30) >> 4) >> 2;
      const int bl = clamp255((ch[2] + d * 8 - 60) >> 4) >> 3;
      const uint16_t c = (uint16_t)((r << 11) | (g << 5) | bl);
      pattern[x][0] = (uint8_t)(c >> 8);
      pattern[x][1] = (uint8_t)c;
    }
    uint8_t *p = at(b, 0, y);
    for (unsigned x = 0; x < b->width; x++) {
      *p++ = pattern[x & 3][0];
      *p++ = pattern[x & 3][1];
    }
  }
}

uint32_t screen_tint(const uint8_t rgb565[], unsigned count)
{
  // Mean weighted towards vivid, bright pixels, then set to a fixed brightness
  // Sums fit 32 bits for 22,500 pixels (150 x 150): 248 x 243 x 22,500
  uint32_t sr = 0, sg = 0, sb = 0, sw = 0;
  for (unsigned i = 0; i < count; i++) {
    const unsigned c = (rgb565[2 * i] << 8) | rgb565[2 * i + 1];
    const unsigned r = (c >> 8) & 0xF8, g = (c >> 3) & 0xFC, bl = (c << 3) & 0xF8;
    const unsigned mx = r > g ? (r > bl ? r : bl) : (g > bl ? g : bl);
    const unsigned mn = r < g ? (r < bl ? r : bl) : (g < bl ? g : bl);
    const unsigned w = (mx - mn) * mx / 255 + 2;
    sr += w * r;
    sg += w * g;
    sb += w * bl;
    sw += w;
  }
  if (sw == 0) {
    return TINT_PLAYING;
  }
  const uint32_t r = sr / sw, g = sg / sw, bl = sb / sw;
  const uint32_t mx = r > g ? (r > bl ? r : bl) : (g > bl ? g : bl);
  if (mx == 0) {
    return TINT_PLAYING;
  }
  return RGB(r * 140 / mx, g * 140 / mx, bl * 140 / mx);
}

/*
 * Header: equaliser and label at the left, WiFi signal at the right
 */
#define EQ_BARS     4
#define EQ_W        3
#define EQ_GAP      2
#define EQ_MAX      13

static void draw_equaliser(const band_t *b, int x, int playing, unsigned frame)
{
  static const uint8_t heights[8][EQ_BARS] = {
    {5, 11, 7, 13}, {9, 6, 12, 8}, {13, 9, 5, 11}, {7, 13, 10, 5},
    {11, 7, 13, 9}, {6, 12, 8, 12}, {12, 5, 11, 7}, {8, 10, 6, 13},
  };
  for (int i = 0; i < EQ_BARS; i++) {
    const int h = playing ? heights[frame & 7][i] : 3;
    fill(b, x + i * (EQ_W + EQ_GAP), HEADER_BASE - h + 1, EQ_W, h, COLOUR_ACCENT);
  }
}

static void draw_signal(const band_t *b, int right, int bars)
{
  if (bars == SCREEN_SIGNAL_NONE) {
    return;
  }
  const int x0 = right - 4 * (3 + 2) + 2;
  for (int i = 0; i < 4; i++) {
    const int h = 4 + 3 * i;
    if (bars < 0) {
      fill(b, x0 + i * 5, HEADER_BASE - h + 1, 3, h, COLOUR_RED);
    } else {
      rounded_rect(b, (float)(x0 + i * 5), (float)(HEADER_BASE - h + 1), 3.0f, (float)h, 1.0f,
                   COLOUR_WHITE, i < bars ? 0.95f : 0.25f);
    }
  }
}

static void draw_header(const band_t *b, const screen_state_t *state)
{
  int x = MARGIN;
  char label[SCREEN_DEVICE_MAX + 16] = "SPOTIFY REMOTE";
  if (state->title[0] != '\0') {
    draw_equaliser(b, x, state->playing, state->anim);
    x += EQ_BARS * (EQ_W + EQ_GAP) + 6;
    if (state->device[0] == '\0') {
      strcpy(label, state->playing ? "NOW PLAYING" : "PAUSED");
    } else {
      // The device, in capitals (ASCII letters only)
      snprintf(label, sizeof(label), "%s%s", state->playing ? "" : "PAUSED \xC2\xB7 ", state->device);
      for (char *p = label; *p; p++) {
        if (*p >= 'a' && *p <= 'z') *p = (char)(*p - 'a' + 'A');
      }
    }
  }
  const int pitch = font_small.width + 1;
  const int room = (int)b->width - MARGIN - 4 * 5 - 8 - x;   // Up to the signal bars
  draw_text(b, x, HEADER_TEXT_Y, &font_small, pitch, label, NULL, (unsigned)(room / pitch), COLOUR_ARTIST);
  draw_signal(b, (int)b->width - MARGIN, state->wifi_bars);
}

void screen_header_rows(unsigned *y0, unsigned *rows)
{
  *y0 = 0;
  *rows = HEADER_ROWS;
}

/*
 * Icons
 */

/* Two beamed quavers, scale s (1 is about 40 pixels high) */
static void draw_note(const band_t *b, float cx, float cy, float s, uint32_t colour)
{
  const float head_r = 6.5f * s, stem_w = 3.0f * s, beam_h = 6.0f * s;
  const float x1 = cx - 13 * s, y1 = cy + 13 * s;        // Left note head
  const float x2 = cx + 13 * s, y2 = cy + 8 * s;         // Right note head
  const float top1 = cy - 17 * s, top2 = cy - 22 * s;    // Tops of the stems
  disc(b, x1, y1, head_r, colour, 1.0f);
  disc(b, x2, y2, head_r, colour, 1.0f);
  rounded_rect(b, x1 + head_r - stem_w, top1, stem_w, y1 - top1, 0.5f, colour, 1.0f);
  rounded_rect(b, x2 + head_r - stem_w, top2, stem_w, y2 - top2, 0.5f, colour, 1.0f);
  // Beam: a sloping band between the stem tops
  const float bx0 = x1 + head_r - stem_w, bx1 = x2 + head_r;
  int ya = (int)floorf(top2 - 1), yb = (int)ceilf(top1 + beam_h + 1);
  if (!clip_rows(b, &ya, &yb)) return;
  for (int y = ya; y < yb; y++) {
    for (int x = (int)floorf(bx0); x < (int)ceilf(bx1); x++) {
      // The beam rises 5 for 29 across: (top2 - top1) / (bx1 - bx0)
      const float top = top1 + (x + 0.5f - bx0) * (-5.0f / 29.0f);
      const float py = y + 0.5f;
      const float d = py < top ? top - py : py - (top + beam_h);
      blend(b, x, y, colour, coverage(d));
    }
  }
}

/* WiFi: a dot and three arcs in a 90 degree fan; lit arcs are white */
static void draw_wifi_icon(const band_t *b, float cx, float cy, unsigned lit)
{
  static const float radius[3] = {15.0f, 27.0f, 39.0f};
  const float thickness = 7.0f;
  disc(b, cx, cy, 5.0f, COLOUR_WHITE, 1.0f);
  int y0 = (int)(cy - 45), y1 = (int)cy + 2;
  if (!clip_rows(b, &y0, &y1)) return;
  for (int y = y0; y < y1; y++) {
    for (int x = (int)cx - 46; x <= (int)cx + 46; x++) {
      const float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
      const float fan = (fabsf(dx) + dy) * 0.7071f;    // Distance outside the 45 degree lines
      const float d2 = dx * dx + dy * dy;
      const float lo = radius[0] - thickness * 0.5f - 0.5f, hi = radius[2] + thickness * 0.5f + 0.5f;
      if (fan >= 0.5f || d2 < lo * lo || d2 > hi * hi) {
        continue;
      }
      const float dist = sqrt_mul(d2);
      for (int i = 0; i < 3; i++) {
        const float ring = fabsf(dist - radius[i]) - thickness * 0.5f;
        const float d = ring > fan ? ring : fan;
        blend(b, x, y, COLOUR_WHITE, coverage(d) * ((unsigned)i < lit ? 1.0f : 0.22f));
      }
    }
  }
}

/* Ring of dots, the brightest one moving round */
#define SPINNER_DOTS 10

static void draw_spinner(const band_t *b, float cx, float cy, unsigned frame)
{
  // Positions on a circle of radius 30, clockwise from the top
  static const float pos[SPINNER_DOTS][2] = {
    {0.000f, -30.000f}, {17.634f, -24.271f}, {28.532f, -9.271f}, {28.532f, 9.271f},
    {17.634f, 24.271f}, {0.000f, 30.000f}, {-17.634f, 24.271f}, {-28.532f, 9.271f},
    {-28.532f, -9.271f}, {-17.634f, -24.271f},
  };
  for (int i = 0; i < SPINNER_DOTS; i++) {
    const int age = (int)((frame + SPINNER_DOTS - (unsigned)i) % SPINNER_DOTS);
    const float a = age < 7 ? 1.0f - age * (1.0f / 7.0f) : 0.0f;
    const float x = cx + pos[i][0], y = cy + pos[i][1];
    disc(b, x, y, 4.5f, COLOUR_WHITE, 0.18f);
    disc(b, x, y, 4.5f, COLOUR_ACCENT, a);
  }
}

/* Triangle pointing up, with its point at (cx, y_tip); slope is half_w /
 * height */
static void triangle_up(const band_t *b, float cx, float y_tip, float height, float slope,
                        uint32_t colour, float a)
{
  int y0 = (int)floorf(y_tip), y1 = (int)ceilf(y_tip + height);
  if (!clip_rows(b, &y0, &y1)) return;
  const float half_w = slope * height;
  for (int y = y0; y < y1; y++) {
    const float down = y + 0.5f - y_tip;                   // Rows below the point
    for (int x = (int)floorf(cx - half_w) - 1; x <= (int)ceilf(cx + half_w) + 1; x++) {
      const float side = fabsf(x + 0.5f - cx) - slope * down;  // Positive outside the slopes
      const float base = down - height;                         // Positive below the base
      const float d = (side * 0.85f > base ? side * 0.85f : base);
      blend(b, x, y, colour, a * coverage(d));
    }
  }
}

/* USB symbol: a stem with an arrow, a round and a square branch, and a dot
 * that moves up the stem */
static void draw_usb_icon(const band_t *b, float cx, float cy, unsigned frame)
{
  const uint32_t c = COLOUR_WHITE;
  segment(b, cx, cy + 30.0f, cx, cy - 22.0f, 2.5f, c, 1.0f);              // Stem
  triangle_up(b, cx, cy - 38.0f, 14.0f, 8.0f / 14.0f, c, 1.0f);           // Arrow
  disc(b, cx, cy + 32.0f, 7.0f, c, 1.0f);                                 // Base
  segment(b, cx, cy + 14.0f, cx - 17.0f, cy + 1.0f, 2.2f, c, 1.0f);       // Left branch
  segment(b, cx - 17.0f, cy + 1.0f, cx - 17.0f, cy - 8.0f, 2.2f, c, 1.0f);
  disc(b, cx - 17.0f, cy - 12.0f, 5.0f, c, 1.0f);
  segment(b, cx, cy + 6.0f, cx + 17.0f, cy - 7.0f, 2.2f, c, 1.0f);        // Right branch
  segment(b, cx + 17.0f, cy - 7.0f, cx + 17.0f, cy - 14.0f, 2.2f, c, 1.0f);
  rounded_rect(b, cx + 12.0f, cy - 25.0f, 10.0f, 10.0f, 1.5f, c, 1.0f);
  // Data moving up the stem
  const float y = cy + 22.0f - (float)(frame % 8) * 6.0f;
  disc(b, cx, y, 3.5f, COLOUR_ACCENT, 1.0f);
}

static void draw_error_icon(const band_t *b, float cx, float cy)
{
  disc(b, cx, cy, 30.0f, COLOUR_RED, 1.0f);
  rounded_rect(b, cx - 3.5f, cy - 18.0f, 7.0f, 24.0f, 3.0f, COLOUR_WHITE, 1.0f);
  disc(b, cx, cy + 13.5f, 4.0f, COLOUR_WHITE, 1.0f);
}

/*
 * Screens
 */
static void draw_status(const band_t *b, const screen_state_t *state, unsigned width)
{
  const float cx = width * 0.5f;
  switch (state->status_icon) {
    case SCREEN_ICON_WIFI:
      draw_wifi_icon(b, cx, ICON_Y + 26, state->anim % 4);
      break;
    case SCREEN_ICON_SPOTIFY:
      draw_spinner(b, cx, ICON_Y, state->anim);
      break;
    case SCREEN_ICON_USB:
      draw_usb_icon(b, cx, ICON_Y, state->anim);
      break;
    case SCREEN_ICON_ERROR:
      draw_error_icon(b, cx, ICON_Y);
      break;
    default:
      disc(b, cx, ICON_Y, 38.0f, COLOUR_WHITE, 0.10f);
      draw_note(b, cx, ICON_Y + 2, 1.0f, COLOUR_ACCENT);
      break;
  }
  const unsigned large_chars = (width - 2 * MARGIN) / font_large.width;
  const unsigned small_chars = (width - 2 * MARGIN) / font_small.width;
  const int lines = draw_wrapped(b, 0, STATUS_Y, &font_large, TITLE_LINE, state->status, large_chars,
                                 2, 1, COLOUR_TEXT);
  const char *hint = strchr(state->status, '\n');
  if (hint != NULL) {
    (void)draw_wrapped(b, 0, STATUS_Y + lines * TITLE_LINE + 8, &font_small, META_LINE, hint + 1,
                       small_chars, 2, 1, COLOUR_DIM);
  }
}

static void format_time(char *out, unsigned max, unsigned ms)
{
  const unsigned s = ms / 1000;
  snprintf(out, max, "%u:%02u", s / 60, s % 60);
}

unsigned screen_art_size(unsigned width)
{
  return width >= WIDE_MIN ? WIDE_ART : NARROW_ART;
}

static void draw_art(const band_t *b, int x, int y, unsigned size, unsigned seq)
{
  const float s = (float)size;
  const uint8_t *art = seq != 0 ? art_pixels(seq, size) : NULL;

  // Shadow, below and to the right. The art covers all of it but the edges
  // and the corners.
  const int hole = art != NULL ? ART_RADIUS : 0;
  rounded_rect_hole(b, x + 2.0f, y + 4.0f, s, s, ART_RADIUS + 2, RGB(0, 0, 0), 0.45f,
                    x + hole, y + hole, art != NULL ? (int)size - 2 * hole : 0);

  if (art == NULL) {
    rounded_rect(b, (float)x, (float)y, s, s, ART_RADIUS, COLOUR_WHITE, 0.12f);
    draw_note(b, x + s * 0.5f, y + s * 0.5f + 2, s * (1.0f / 110.0f), RGB(200, 200, 200));
    return;
  }
  int y0 = y, y1 = y + (int)size;
  if (!clip_rows(b, &y0, &y1)) return;
  for (int py = y0; py < y1; py++) {
    const uint8_t *src = art + (unsigned)(py - y) * size * 2;
    const int corner_row = py - y < ART_RADIUS || py - y >= (int)size - ART_RADIUS;
    if (!corner_row) {
      memcpy(at(b, x, py), src, size * 2);
      continue;
    }
    for (int px = x; px < x + (int)size; px++) {
      const unsigned c = (src[(px - x) * 2] << 8) | src[(px - x) * 2 + 1];
      const uint32_t colour = RGB((c >> 8) & 0xF8, (c >> 3) & 0xFC, (c << 3) & 0xF8);
      blend(b, px, py, colour, coverage(rounded_rect_distance(px, py, (float)x, (float)y, s, s, ART_RADIUS)));
    }
  }
}

static void draw_skip(const band_t *b, float cx, float cy, int dir, float a)
{
  // Triangle and a bar: dir 1 is next, -1 is previous
  triangle(b, cx + dir * 5.0f, cy, 11.0f, 7.5f, 11.0f / 7.5f, dir, COLOUR_ARTIST, a);
  rounded_rect(b, dir > 0 ? cx + 5.0f : cx - 7.5f, cy - 7.5f, 2.5f, 15.0f, 0.8f, COLOUR_ARTIST, a);
}

/* Colour and opacity of a mode icon: green when on, faint when not allowed */
static uint32_t mode_colour(int on, int allowed, float *a)
{
  *a = allowed ? 1.0f : 0.3f;
  return on ? COLOUR_ACCENT : COLOUR_ARTIST;
}

static void draw_shuffle(const band_t *b, float cx, float cy, int on, int allowed)
{
  float a;
  const uint32_t c = mode_colour(on, allowed, &a);
  segment(b, cx - 8.0f, cy + 5.0f, cx + 3.5f, cy - 5.0f, 1.1f, c, a);
  segment(b, cx - 8.0f, cy - 5.0f, cx + 3.5f, cy + 5.0f, 1.1f, c, a);
  triangle(b, cx + 9.0f, cy - 5.0f, 5.5f, 3.5f, 5.5f / 3.5f, 1, c, a);
  triangle(b, cx + 9.0f, cy + 5.0f, 5.5f, 3.5f, 5.5f / 3.5f, 1, c, a);
  if (on) {
    disc(b, cx, cy + 12.0f, 1.6f, c, a);
  }
}

static void draw_repeat(const band_t *b, float cx, float cy, int mode, int allowed)
{
  float a;
  const uint32_t c = mode_colour(mode != SCREEN_REPEAT_OFF, allowed, &a);
  rounded_ring(b, cx - 8.0f, cy - 6.0f, 16.0f, 12.0f, 4.0f, 2.2f, c, a);
  triangle(b, cx + 4.5f, cy - 6.0f, 5.0f, 3.5f, 5.0f / 3.5f, 1, c, a);
  if (mode == SCREEN_REPEAT_TRACK) {
    // A small 1 inside the loop
    segment(b, cx + 0.5f, cy - 2.5f, cx + 0.5f, cy + 2.5f, 0.8f, c, a);
    segment(b, cx - 1.0f, cy - 1.5f, cx + 0.5f, cy - 2.5f, 0.6f, c, a);
  }
  if (mode != SCREEN_REPEAT_OFF) {
    disc(b, cx, cy + 12.0f, 1.6f, c, a);
  }
}

static void draw_controls(const band_t *b, const screen_state_t *state, int w, int h)
{
  // Progress bar, with a knob at the position, between the times
  const float bar_x = (float)BAR_INSET, bar_w = (float)(w - 2 * BAR_INSET);
  const float bar_y = (float)(h - BAR_FROM_BOTTOM) - BAR_HEIGHT / 2.0f;
  float done = 0;
  if (state->duration_ms > 0) {
    const unsigned p = state->progress_ms < state->duration_ms ? state->progress_ms : state->duration_ms;
    // In 1/16 pixels, with integer division
    done = (float)(unsigned)((unsigned long long)p * (unsigned)(bar_w * 16) / state->duration_ms) * (1.0f / 16);
  }
  const float seek_alpha = (state->disallow & SCREEN_DISALLOW_SEEK) ? 0.3f : 1.0f;
  rounded_rect(b, bar_x, bar_y, bar_w, BAR_HEIGHT, BAR_HEIGHT / 2.0f, COLOUR_WHITE, 0.25f * seek_alpha);
  if (done >= 1.0f) {
    rounded_rect(b, bar_x, bar_y, done, BAR_HEIGHT, BAR_HEIGHT / 2.0f, COLOUR_ACCENT, seek_alpha);
  }
  disc(b, bar_x + done, (float)(h - BAR_FROM_BOTTOM), KNOB_RADIUS, COLOUR_WHITE, seek_alpha);

  // Times
  char pos[12], dur[12];
  format_time(pos, sizeof(pos), state->progress_ms);
  format_time(dur, sizeof(dur), state->duration_ms);
  draw_text(b, MARGIN, h - TIME_FROM_BOTTOM, &font_small, font_small.width, pos, NULL, 8, COLOUR_DIM);
  draw_text(b, w - MARGIN - (int)strlen(dur) * font_small.width, h - TIME_FROM_BOTTOM, &font_small,
            font_small.width, dur, NULL, 8, COLOUR_DIM);

  // Previous, play/pause, next
  const float cx = w * 0.5f, cy = (float)(h - BUTTON_FROM_BOTTOM);
  const unsigned no = state->disallow;
  draw_skip(b, cx - SKIP_OFFSET, cy, -1, (no & SCREEN_DISALLOW_PREVIOUS) ? 0.3f : 1.0f);
  draw_skip(b, cx + SKIP_OFFSET, cy, 1, (no & SCREEN_DISALLOW_NEXT) ? 0.3f : 1.0f);
  const int toggle_allowed = !(no & (state->playing ? SCREEN_DISALLOW_PAUSE : SCREEN_DISALLOW_RESUME));
  disc(b, cx, cy, BUTTON_RADIUS, toggle_allowed ? COLOUR_ACCENT : COLOUR_DIM, 1.0f);
  if (state->playing) {
    rounded_rect(b, cx - 6.0f, cy - 7.0f, 4.0f, 14.0f, 1.0f, COLOUR_ICON, 1.0f);
    rounded_rect(b, cx + 2.0f, cy - 7.0f, 4.0f, 14.0f, 1.0f, COLOUR_ICON, 1.0f);
  } else {
    triangle(b, cx + 7.5f, cy, 13.0f, 7.5f, 13.0f / 7.5f, 1, COLOUR_ICON, 1.0f);
  }

  // Shuffle and repeat, towards the edges
  const float mode = (float)(w / 2 - 24 < MODE_OFFSET ? w / 2 - 24 : MODE_OFFSET);
  draw_shuffle(b, cx - mode, cy, state->shuffle, !(no & SCREEN_DISALLOW_SHUFFLE));
  draw_repeat(b, cx + mode, cy, state->repeat, !(no & SCREEN_DISALLOW_REPEAT));
}

control_t screen_control_at(unsigned width, unsigned height, unsigned x, unsigned y, unsigned *position)
{
  if (width <= 2 * BAR_INSET || height <= PROGRESS_FROM_BOTTOM ||
      x >= width || y >= height) return CONTROL_NONE;

  const int w = (int)width, h = (int)height;
  const int px = (int)x, py = (int)y;
  if (abs(py - (h - BAR_FROM_BOTTOM)) <= 10 && px >= BAR_INSET && px <= w - BAR_INSET) {
    *position = (x - BAR_INSET) * SCREEN_SEEK_SCALE / (width - 2 * BAR_INSET);
    return CONTROL_SEEK;
  }
  if (abs(py - (h - BUTTON_FROM_BOTTOM)) > 18) return CONTROL_NONE;

  const int mode = w / 2 - 24 < MODE_OFFSET ? w / 2 - 24 : MODE_OFFSET;
  const int centers[] = {-mode, -SKIP_OFFSET, 0, SKIP_OFFSET, mode};
  const control_t controls[] = {CONTROL_SHUFFLE, CONTROL_PREVIOUS, CONTROL_PLAY_PAUSE,
                                CONTROL_NEXT, CONTROL_REPEAT};
  for (unsigned i = 0; i < sizeof(controls) / sizeof(controls[0]); i++) {
    if (abs(px - (w / 2 + centers[i])) <= 22) return controls[i];
  }
  return CONTROL_NONE;
}

static void draw_calibration(const band_t *b, unsigned target, int w, int h)
{
  const int x = target == 2 ? w - 1 - TOUCH_INSET : TOUCH_INSET;
  const int y = target == 3 ? h - 1 - TOUCH_INSET : TOUCH_INSET;
  const char label[] = "Touch the cross";
  background(b, h, TINT_CONNECTING);
  draw_text(b, (w - (int)(sizeof(label) - 1) * font_small.width) / 2,
            h / 2, &font_small, font_small.width, label, NULL, sizeof(label) - 1, COLOUR_WHITE);
  segment(b, x - 10, y, x + 10, y, 1.5f, COLOUR_WHITE, 1.0f);
  segment(b, x, y - 10, x, y + 10, 1.5f, COLOUR_WHITE, 1.0f);
}

void screen_progress_rows(unsigned height, unsigned *y0, unsigned *rows)
{
  *y0 = height - PROGRESS_FROM_BOTTOM;
  *rows = PROGRESS_FROM_BOTTOM;
}

void screen_anim_rows(const screen_state_t *state, unsigned height, unsigned *y0, unsigned *rows)
{
  (void)height;
  *y0 = 0;
  *rows = 0;
  if (state->title[0] != '\0') {
    if (state->playing) {
      screen_header_rows(y0, rows);
    }
  } else if (state->status_icon == SCREEN_ICON_WIFI || state->status_icon == SCREEN_ICON_SPOTIFY ||
             state->status_icon == SCREEN_ICON_USB) {
    *y0 = ICON_Y - ICON_HALF;
    *rows = 2 * ICON_HALF;
  }
}

int screen_wifi_bars(int rssi_dbm)
{
  if (rssi_dbm >= -55) return 4;
  if (rssi_dbm >= -65) return 3;
  if (rssi_dbm >= -75) return 2;
  if (rssi_dbm >= -85) return 1;
  return 0;
}

void screen_render(const screen_state_t *state, unsigned width, unsigned height,
                   unsigned y0, unsigned rows, uint8_t band[])
{
  const band_t b = {band, width, (int)y0, (int)rows};
  const int w = (int)width, h = (int)height;

  if (state->cal_target != 0) {
    draw_calibration(&b, state->cal_target, w, h);
    return;
  }

  uint32_t tint;
  if (state->title[0] != '\0') {
    tint = art_tint(state->art_seq);
    if (tint == 0) tint = TINT_PLAYING;
  } else if (state->status_icon == SCREEN_ICON_IDLE) {
    tint = TINT_IDLE;
  } else if (state->status_icon == SCREEN_ICON_ERROR) {
    tint = TINT_ERROR;
  } else {
    tint = TINT_CONNECTING;
  }
  background(&b, height, tint);
  draw_header(&b, state);

  if (state->title[0] == '\0') {
    draw_status(&b, state, width);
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
                                       text_w / font_large.width, TITLE_MAX_LINES, 0, COLOUR_WHITE);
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
    meta_y = TOP_Y + (int)art + GAP + 2;
    meta_chars = (width - 2 * MARGIN) / font_small.width;
    meta_lines = 1;
  }
  const int artist_lines = draw_wrapped(&b, meta_x, meta_y, &font_small, META_LINE, state->artist,
                                        meta_chars, meta_lines, 0, COLOUR_ARTIST);
  (void)draw_wrapped(&b, meta_x, meta_y + artist_lines * META_LINE + 4, &font_small, META_LINE,
                     state->album, meta_chars, meta_lines, 0, COLOUR_DIM);

  draw_controls(&b, state, w, h);
}

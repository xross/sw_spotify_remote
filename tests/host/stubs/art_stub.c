// Copyright 2026 XMOS LIMITED.
// This Software is subject to the terms of the XMOS Public Licence: Version 1.
// Host stand-in for art.c: for any art sequence number but 0, an original
// generated cover (a sunset over a grid), so renders look like real use
// without using real album art.
#include <stdint.h>
#include "art.h"
#include "screen.h"

static uint16_t rgb565(unsigned r, unsigned g, unsigned b)
{
  return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

static unsigned mix(unsigned a, unsigned b, unsigned t, unsigned n)
{
  return (a * (n - t) + b * t) / n;
}

const uint8_t *art_pixels(unsigned seq, unsigned size)
{
  static uint8_t pixels[ART_MAX_SIZE * ART_MAX_SIZE * 2];
  if (seq == 0 || size > ART_MAX_SIZE) {
    return 0;
  }
  const int horizon = (int)size * 5 / 8;
  const int cx = (int)size / 2, cy = horizon, radius = (int)size * 9 / 32;
  for (int y = 0; y < (int)size; y++) {
    for (int x = 0; x < (int)size; x++) {
      unsigned r, g, b;
      const int dx = x - cx, dy = y - cy;
      if (y < horizon) {
        // Sky: deep purple to pink
        r = mix(40, 230, (unsigned)y, (unsigned)horizon);
        g = mix(10, 60, (unsigned)y, (unsigned)horizon);
        b = mix(90, 140, (unsigned)y, (unsigned)horizon);
        // Sun, yellow to orange, with gaps in its lower half
        if (dx * dx + dy * dy < radius * radius) {
          const int band = (cy - y) * 8 / radius;
          if (y < cy - radius / 2 || (band & 1) == 0) {
            r = 255;
            g = mix(220, 90, (unsigned)(y - (cy - radius)), (unsigned)radius);
            b = 60;
          }
        }
      } else {
        // Ground: dark, with a perspective grid
        const int depth = y - horizon + 1;
        const int row = (int)size * 4 / depth;
        const int line_h = (row % 6) == 0;
        const int line_v = ((dx * 8 / depth) & 7) == 0 && (dx * 8 % depth) < 8;
        r = 20; g = 10; b = 45;
        if (line_h || line_v) {
          r = 230; g = 70; b = 200;
        }
      }
      const uint16_t c = rgb565(r, g, b);
      pixels[(y * (int)size + x) * 2] = (uint8_t)(c >> 8);
      pixels[(y * (int)size + x) * 2 + 1] = (uint8_t)c;
    }
  }
  return pixels;
}

uint32_t art_tint(unsigned seq)
{
  const uint8_t *pixels = art_pixels(seq, ART_MAX_SIZE);
  return pixels != 0 ? screen_tint(pixels, ART_MAX_SIZE * ART_MAX_SIZE) : 0;
}

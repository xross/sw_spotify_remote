// Copyright 2026 XMOS LIMITED.
// This Software is subject to the terms of the XMOS Public Licence: Version 1.
#ifndef FONTS_H_
#define FONTS_H_

#include <stdint.h>

/* A monospaced bitmap font (fonts.c, made by tools/bdf_to_c.py) */
typedef struct {
  uint8_t width;
  uint8_t height;
  uint8_t bytes_per_row;
  uint16_t count;
  const uint16_t *code_points;  // Sorted
  const uint8_t *bitmaps;       // count * height * bytes_per_row; left pixel in the MSB
} font_t;

extern const font_t font_small;   // Spleen 8 x 16
extern const font_t font_large;   // Spleen 12 x 24

#endif // FONTS_H_

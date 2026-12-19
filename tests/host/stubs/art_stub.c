// Copyright 2026 XMOS LIMITED.
// This Software is subject to the terms of the XMOS Public Licence: Version 1.
// Host stand-in for art.c: a gradient for any art sequence number but 0
#include <stdint.h>
#include "art.h"

const uint8_t *art_pixels(unsigned seq, unsigned size)
{
  static uint8_t pixels[ART_MAX_SIZE * ART_MAX_SIZE * 2];
  if (seq == 0 || size > ART_MAX_SIZE) {
    return 0;
  }
  for (unsigned y = 0; y < size; y++) {
    for (unsigned x = 0; x < size; x++) {
      const unsigned r = 255 * x / size, g = 120, b = 255 * y / size;
      const uint16_t c = (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
      pixels[(y * size + x) * 2] = (uint8_t)(c >> 8);
      pixels[(y * size + x) * 2 + 1] = (uint8_t)c;
    }
  }
  return pixels;
}

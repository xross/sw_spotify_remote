// Copyright 2026 XMOS LIMITED.
// This Software is subject to the terms of the XMOS Public Licence: Version 1.

#include <stdint.h>
#include <string.h>
#include "jpeg.h"
#include "art.h"
#include "spotify.h"
#include "screen.h"

#define DEBUG_UNIT APP
#include "debug_print.h"

/* The decoded image, before scaling to the art size, must fit here: a
 * 300 x 300 image at half scale (150 x 150) or a 640 x 640 image at a
 * quarter (160 x 160). The RGB565 art is then written over it. */
#define DECODE_MAX_PIXELS   (160 * 160)

static uint8_t pixels[DECODE_MAX_PIXELS * 3] __attribute__((aligned(4)));
static uint8_t work[JPEG_DECODE_WORK_SIZE] __attribute__((aligned(4)));
static unsigned art_seq;        // Sequence number of the art in pixels[]
static unsigned art_size;       // 0 if there is none
static uint32_t art_colour;     // Background colour, from screen_tint()

int art_decode(unsigned size)
{
  unsigned len, seq;
  const uint8_t *jpeg = spotify_art_jpeg(&len, &seq);
  jpeg_decode_info_t info;
  jpeg_decode_result_t result = JPEG_DECODE_PARAM_ERROR;

  art_size = 0;
  if (jpeg == NULL || size == 0 || size > ART_MAX_SIZE) {
    return -1;
  }

  // Least reduction that fits the buffer (checked from the header alone)
  for (uint8_t scale = 0; scale <= 3; scale++) {
    result = jpeg_decode(jpeg, len, pixels, sizeof(pixels), work, sizeof(work), scale, &info);
    if (result != JPEG_DECODE_OUTPUT_BUFFER_TOO_SMALL) {
      break;
    }
  }
  if (result != JPEG_DECODE_OK) {
    debug_printf("Art: cannot decode the image (%d)\n", (int)result);
    return -1;
  }
  const unsigned w = info.output_width, h = info.output_height;
  if (w < size || h < size) {
    debug_printf("Art: image of %u x %u is smaller than %u\n", w, h, size);
    return -1;
  }

  // Nearest-neighbour scaling to size x size, converting RGB888 to RGB565
  // in place: each output pixel is read from at or after its own position
  for (unsigned y = 0; y < size; y++) {
    const uint8_t *row = pixels + (y * h / size) * w * 3;
    uint8_t *out = pixels + y * size * 2;
    for (unsigned x = 0; x < size; x++) {
      const uint8_t *p = row + (x * w / size) * 3;
      const uint16_t c = (uint16_t)(((p[0] & 0xF8) << 8) | ((p[1] & 0xFC) << 3) | (p[2] >> 3));
      out[2 * x] = (uint8_t)(c >> 8);
      out[2 * x + 1] = (uint8_t)c;
    }
  }
  art_colour = screen_tint(pixels, size * size);
  art_seq = seq;
  art_size = size;
  return 0;
}

uint32_t art_tint(unsigned seq)
{
  return (art_size != 0 && art_seq == seq) ? art_colour : 0;
}

const uint8_t *art_pixels(unsigned seq, unsigned size)
{
  return (art_size == size && art_seq == seq) ? pixels : NULL;
}

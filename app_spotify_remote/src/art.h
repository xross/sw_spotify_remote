// Copyright 2026 XMOS LIMITED.
// This Software is subject to the terms of the XMOS Public Licence: Version 1.
#ifndef ART_H_
#define ART_H_

/*
 * Album art for the display: decodes the JPEG downloaded by spotify.c with
 * lib_jpeg and keeps it as a square of RGB565 pixels. Used only by the
 * display task.
 */

#include <stdint.h>

/* Largest art the display shows, in pixels */
#define ART_MAX_SIZE    (150)

/** Decode the latest downloaded album art to size x size pixels
 *  (size <= ART_MAX_SIZE). Returns 0 on success. */
int art_decode(unsigned size);

#ifndef __XC__
/** The decoded art for art sequence number seq (screen_state_t.art_seq) at
 *  size x size pixels, RGB565 most significant byte first, row by row; or
 *  NULL if that art has not been decoded. */
const uint8_t *art_pixels(unsigned seq, unsigned size);

/** The background colour for art sequence number seq (screen_tint()), or 0
 *  if that art has not been decoded. */
uint32_t art_tint(unsigned seq);
#endif

#endif // ART_H_

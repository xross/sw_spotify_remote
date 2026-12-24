#ifndef SPOTIFY_TOUCH_H_
#define SPOTIFY_TOUCH_H_

#include <stdint.h>
#include <xccompat.h>

#define TOUCH_TARGETS 3
#define TOUCH_INSET   22

typedef struct {
  uint16_t x, y;
} touch_point_t;

typedef struct {
  touch_point_t point[TOUCH_TARGETS]; // Top left, top right, bottom left
  uint16_t width, height;
} touch_calibration_t;

int touch_calibration_valid(REFERENCE_PARAM(const touch_calibration_t, cal));
void touch_position(REFERENCE_PARAM(const touch_calibration_t, cal), touch_point_t raw,
                    REFERENCE_PARAM(unsigned, x), REFERENCE_PARAM(unsigned, y));

/* A separate sector in the data partition, after the two token sectors. */
int touch_calibration_load(REFERENCE_PARAM(touch_calibration_t, cal));
int touch_calibration_save(REFERENCE_PARAM(const touch_calibration_t, cal));

#endif

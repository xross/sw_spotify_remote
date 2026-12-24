#include <stddef.h>
#include "touch.h"
#include "crc32.h"
#include "token_store.h"

#define CAL_OFFSET (TOKEN_STORE_OFFSET + 2 * TOKEN_STORE_SLOT_SIZE)
#define CAL_MAGIC  UINT32_C(0x314c4143) // CAL1

typedef struct {
  uint32_t magic;
  touch_calibration_t cal;
  uint32_t crc;
} calibration_record_t;

static int32_t area(int32_t ax, int32_t ay, int32_t bx, int32_t by)
{
  return ax * by - ay * bx;
}

int touch_calibration_valid(const touch_calibration_t *cal)
{
  if (cal->width <= 2 * TOUCH_INSET + 1 || cal->height <= 2 * TOUCH_INSET + 1) {
    return 0;
  }
  const touch_point_t *p = cal->point;
  for (unsigned i = 0; i < TOUCH_TARGETS; i++) {
    if (p[i].x > 4095 || p[i].y > 4095) {
      return 0;
    }
  }
  const int32_t span = area(p[1].x - p[0].x, p[1].y - p[0].y,
                            p[2].x - p[0].x, p[2].y - p[0].y);
  return span > 1000000 || span < -1000000;
}

static unsigned axis_position(int32_t numerator, int32_t denominator, unsigned length)
{
  const int32_t pos = TOUCH_INSET +
      (int32_t)((int64_t)numerator * (length - 1 - 2 * TOUCH_INSET) / denominator);
  if (pos < 0) return 0;
  if ((unsigned)pos >= length) return length - 1;
  return (unsigned)pos;
}

void touch_position(const touch_calibration_t *cal, touch_point_t raw, unsigned *x, unsigned *y)
{
  const touch_point_t *p = cal->point;
  const int32_t ux = p[1].x - p[0].x, uy = p[1].y - p[0].y;
  const int32_t vx = p[2].x - p[0].x, vy = p[2].y - p[0].y;
  const int32_t dx = raw.x - p[0].x, dy = raw.y - p[0].y;
  const int32_t span = area(ux, uy, vx, vy);

  // Resolve the raw point along the two calibrated screen axes.
  *x = axis_position(area(dx, dy, vx, vy), span, cal->width);
  *y = axis_position(area(ux, uy, dx, dy), span, cal->height);
}

int touch_calibration_load(touch_calibration_t *cal)
{
  calibration_record_t record;
  if (token_flash_read(CAL_OFFSET, sizeof(record), (uint8_t *)&record) != 0 ||
      record.magic != CAL_MAGIC ||
      record.crc != crc32_update(0, (const uint8_t *)&record, offsetof(calibration_record_t, crc)) ||
      !touch_calibration_valid(&record.cal)) {
    return -1;
  }
  *cal = record.cal;
  return 0;
}

int touch_calibration_save(const touch_calibration_t *cal)
{
  if (!touch_calibration_valid(cal)) return -1;
  calibration_record_t record = {CAL_MAGIC, *cal, 0};
  record.crc = crc32_update(0, (const uint8_t *)&record, offsetof(calibration_record_t, crc));
  return token_flash_write_sector(CAL_OFFSET, sizeof(record), (const uint8_t *)&record);
}

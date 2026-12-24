#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "touch.h"
#include "screen.h"
#include "token_store.h"

#define CAL_OFFSET (TOKEN_STORE_OFFSET + 2 * TOKEN_STORE_SLOT_SIZE)
static unsigned char sector[TOKEN_STORE_SLOT_SIZE];

int token_flash_read(unsigned offset, unsigned size, unsigned char dst[])
{
  assert(offset == CAL_OFFSET && size <= sizeof(sector));
  memcpy(dst, sector, size);
  return 0;
}

int token_flash_write_sector(unsigned offset, unsigned size, const unsigned char src[])
{
  assert(offset == CAL_OFFSET && size <= sizeof(sector));
  memset(sector, 0xff, sizeof(sector));
  memcpy(sector, src, size);
  return 0;
}

int main(void)
{
  const touch_calibration_t cal = {{{3600, 400}, {3600, 3600}, {400, 400}}, 320, 240};
  touch_calibration_t stored;
  unsigned x, y, position;

  assert(touch_calibration_load(&stored) != 0);
  assert(touch_calibration_save(&cal) == 0 && touch_calibration_load(&stored) == 0);
  touch_position(&stored, (touch_point_t){2000, 2000}, &x, &y);
  assert(x == 159 && y == 119);
  touch_position(&stored, (touch_point_t){4095, 0}, &x, &y);
  assert(x == 0 && y == 0);
  touch_position(&stored, (touch_point_t){0, 4095}, &x, &y);
  assert(x == 319 && y == 239);
  stored.point[2] = stored.point[1];
  assert(touch_calibration_save(&stored) != 0);
  sector[8] ^= 1;
  assert(touch_calibration_load(&stored) != 0);

  assert(screen_control_at(320, 240, 60, 220, &position) == CONTROL_SHUFFLE);
  assert(screen_control_at(320, 240, 110, 220, &position) == CONTROL_PREVIOUS);
  assert(screen_control_at(320, 240, 160, 220, &position) == CONTROL_PLAY_PAUSE);
  assert(screen_control_at(320, 240, 210, 220, &position) == CONTROL_NEXT);
  assert(screen_control_at(320, 240, 260, 220, &position) == CONTROL_REPEAT);
  assert(screen_control_at(320, 240, 160, 192, &position) == CONTROL_SEEK && position == 500);
  assert(screen_control_at(240, 240, 24, 220, &position) == CONTROL_SHUFFLE);
  assert(screen_control_at(240, 240, 216, 220, &position) == CONTROL_REPEAT);
  assert(screen_control_at(320, 240, 160, 100, &position) == CONTROL_NONE);
  puts("touch: all passed");
}

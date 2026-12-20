// Copyright 2026 XMOS LIMITED.
// This Software is subject to the terms of the XMOS Public Licence: Version 1.

/* Flash access for the token store in the WiFi version: through lib_wifi,
 * which shares the flash with wifi_wf200() (it loads the WF200 firmware from
 * it). */

#include "wifi_wf200.h"
#include "token_store.h"

int token_flash_read(unsigned offset, unsigned size, unsigned char dst[])
{
  return wifi_wf200_flash_read(offset, size, dst);
}

int token_flash_write_sector(unsigned offset, unsigned size, const unsigned char src[])
{
  return wifi_wf200_flash_write_sector(offset, size, src);
}

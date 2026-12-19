// Copyright 2026 XMOS LIMITED.
// This Software is subject to the terms of the XMOS Public Licence: Version 1.
// Host stand-in for lib_wifi's wifi_wf200.h: the flash functions only, which
// test_token_store.c implements with an array.
int wifi_wf200_flash_read(unsigned offset, unsigned size, unsigned char dst[]);
int wifi_wf200_flash_write_sector(unsigned offset, unsigned size, const unsigned char src[]);

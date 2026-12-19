// Copyright 2026 XMOS LIMITED.
// This Software is subject to the terms of the XMOS Public Licence: Version 1.
#ifndef CRC32_H_
#define CRC32_H_

#include <stdint.h>

/* CRC-32 (IEEE 802.3, as zlib) of len bytes, continuing from crc: pass 0 to
 * start. Plain C, for the host tests. */
uint32_t crc32_update(uint32_t crc, const uint8_t data[], unsigned len);

#endif // CRC32_H_

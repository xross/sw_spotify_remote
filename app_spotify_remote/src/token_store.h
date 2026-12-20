// Copyright 2026 XMOS LIMITED.
// This Software is subject to the terms of the XMOS Public Licence: Version 1.
#ifndef TOKEN_STORE_H_
#define TOKEN_STORE_H_

/*
 * The Spotify refresh token in the flash data partition.
 *
 * Two flash sectors hold a record each. A save writes the older sector, so
 * the newest valid record survives a power loss during the write. Each
 * record has a sequence number, the origin (CRC-32 of the refresh token in
 * spotify_credentials.h when the record was made), the token and a CRC-32.
 *
 * The flash is reached through token_flash_read() and
 * token_flash_write_sector(), which the application supplies: the WiFi
 * version shares the flash with wifi_wf200() (token_flash_wf200.c), the USB
 * version uses it alone (token_flash_qspi.c). Plain C, for the host tests.
 */

/* Offset in the data partition. The WF200 firmware image takes the first
 * 312 KB; the data partition is 3 MB with the 1 MB boot partition. */
#define TOKEN_STORE_OFFSET      (0x80000)
#define TOKEN_STORE_SLOT_SIZE   (0x1000)   // One flash sector for each record
#define TOKEN_STORE_MAX_LEN     (511)      // Longest token, in bytes

/* Result of token_store_load() */
#define TOKEN_STORE_NONE        (0)        // No valid record
#define TOKEN_STORE_OTHER       (-1)       // Newest record is for other credentials
#define TOKEN_STORE_ERROR       (-2)       // The flash cannot be read

/* Copy the newest stored token to token[] (NUL-terminated, max bytes with
 * the NUL) if its origin is origin. Returns its length, or one of the
 * TOKEN_STORE_ results. */
int token_store_load(unsigned origin, char token[], unsigned max);

/* Store a token of len bytes, unless the newest record already holds it.
 * Returns 0 on success, non-zero on failure. */
int token_store_save(unsigned origin, const char token[], unsigned len);

/* Supplied by the application. Read size bytes at offset in the flash data
 * partition; erase the sector at offset and write size bytes to it. Each
 * returns 0 on success. */
int token_flash_read(unsigned offset, unsigned size, unsigned char dst[]);
int token_flash_write_sector(unsigned offset, unsigned size, const unsigned char src[]);

#endif // TOKEN_STORE_H_

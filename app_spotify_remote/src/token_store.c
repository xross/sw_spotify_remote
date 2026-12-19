// Copyright 2026 XMOS LIMITED.
// This Software is subject to the terms of the XMOS Public Licence: Version 1.

#include <stdint.h>
#include <string.h>

#include "wifi_wf200.h"
#include "crc32.h"
#include "token_store.h"

#define DEBUG_UNIT APP
#include "debug_print.h"

#define SLOTS           (2)
#define HEADER_SIZE     (20)
#define RECORD_MAX      (HEADER_SIZE + TOKEN_STORE_MAX_LEN)
#define MAGIC           (0x31545053u)    // "SPT1"

typedef struct {
  int valid;
  uint32_t seq;
  uint32_t origin;
  uint32_t len;
} slot_t;

static uint8_t record[RECORD_MAX];

static uint32_t get32(const uint8_t *p)
{
  return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void put32(uint8_t *p, uint32_t v)
{
  p[0] = (uint8_t)v;
  p[1] = (uint8_t)(v >> 8);
  p[2] = (uint8_t)(v >> 16);
  p[3] = (uint8_t)(v >> 24);
}

/* CRC of the header fields before the CRC, then the token. */
static uint32_t record_crc(const uint8_t *rec, uint32_t len)
{
  return crc32_update(crc32_update(0, rec, 16), &rec[HEADER_SIZE], len);
}

/* Read slot i into record[]. Returns 0 if it holds a valid record. */
static int read_slot(unsigned i, slot_t *slot)
{
  slot->valid = 0;
  if (wifi_wf200_flash_read(TOKEN_STORE_OFFSET + i * TOKEN_STORE_SLOT_SIZE, RECORD_MAX, record) != 0) {
    return -1;
  }
  slot->seq = get32(&record[4]);
  slot->origin = get32(&record[8]);
  slot->len = get32(&record[12]);
  slot->valid = get32(&record[0]) == MAGIC && slot->len <= TOKEN_STORE_MAX_LEN &&
                get32(&record[16]) == record_crc(record, slot->len);
  return 0;
}

/* Index of the newest valid slot, or -1. Returns -2 if the flash cannot be
 * read. */
static int newest_slot(slot_t slots[SLOTS])
{
  int newest = -1;
  for (unsigned i = 0; i < SLOTS; i++) {
    if (read_slot(i, &slots[i]) != 0) {
      return -2;
    }
    if (slots[i].valid &&
        (newest < 0 || (int32_t)(slots[i].seq - slots[newest].seq) > 0)) {
      newest = (int)i;
    }
  }
  return newest;
}

int token_store_load(unsigned origin, char token[], unsigned max)
{
  slot_t slots[SLOTS];
  const int newest = newest_slot(slots);
  if (newest == -2) {
    return TOKEN_STORE_ERROR;
  }
  if (newest < 0) {
    return TOKEN_STORE_NONE;
  }
  if (slots[newest].origin != origin) {
    return TOKEN_STORE_OTHER;
  }
  if (slots[newest].len + 1 > max) {
    return TOKEN_STORE_NONE;
  }
  // record[] holds the last slot read: read the newest one again
  if (read_slot((unsigned)newest, &slots[newest]) != 0 || !slots[newest].valid) {
    return TOKEN_STORE_ERROR;
  }
  memcpy(token, &record[HEADER_SIZE], slots[newest].len);
  token[slots[newest].len] = '\0';
  return (int)slots[newest].len;
}

int token_store_save(unsigned origin, const char token[], unsigned len)
{
  if (len > TOKEN_STORE_MAX_LEN) {
    return -1;
  }
  slot_t slots[SLOTS];
  const int newest = newest_slot(slots);
  if (newest == -2) {
    return -1;
  }
  if (newest >= 0 && slots[newest].origin == origin && slots[newest].len == len) {
    if (read_slot((unsigned)newest, &slots[newest]) == 0 &&
        memcmp(&record[HEADER_SIZE], token, len) == 0) {
      return 0;   // Already stored
    }
  }

  const unsigned target = newest < 0 ? 0 : (unsigned)(1 - newest);
  const uint32_t seq = newest < 0 ? 1 : slots[newest].seq + 1;
  put32(&record[0], MAGIC);
  put32(&record[4], seq);
  put32(&record[8], origin);
  put32(&record[12], len);
  memcpy(&record[HEADER_SIZE], token, len);
  put32(&record[16], record_crc(record, len));

  const unsigned offset = TOKEN_STORE_OFFSET + target * TOKEN_STORE_SLOT_SIZE;
  if (wifi_wf200_flash_write_sector(offset, HEADER_SIZE + len, record) != 0) {
    return -1;
  }

  // Read it back
  slot_t check;
  if (read_slot(target, &check) != 0 || !check.valid || check.seq != seq || check.len != len ||
      memcmp(&record[HEADER_SIZE], token, len) != 0) {
    return -1;
  }
  debug_printf("Token store: saved record %d in slot %d\n", (int)seq, (int)target);
  return 0;
}

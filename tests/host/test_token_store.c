// Copyright 2026 XMOS LIMITED.
// This Software is subject to the terms of the XMOS Public Licence: Version 1.

/* Host tests for token_store.c and crc32.c, with the two flash sectors in an
 * array. Build and run with tests/host/run.sh. */

#include <stdio.h>
#include <string.h>
#include "crc32.h"
#include "token_store.h"
#include "wifi_wf200.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

#define SECTORS (2)
static unsigned char flash[SECTORS * TOKEN_STORE_SLOT_SIZE];
static int read_error;
static unsigned writes;
static unsigned power_cut_at = ~0u;   // Bytes written before a power cut

int wifi_wf200_flash_read(unsigned offset, unsigned size, unsigned char dst[])
{
  if (read_error || offset < TOKEN_STORE_OFFSET || offset + size > TOKEN_STORE_OFFSET + sizeof flash) {
    return -1;
  }
  memcpy(dst, &flash[offset - TOKEN_STORE_OFFSET], size);
  return 0;
}

int wifi_wf200_flash_write_sector(unsigned offset, unsigned size, const unsigned char src[])
{
  if (offset < TOKEN_STORE_OFFSET || (offset - TOKEN_STORE_OFFSET) % TOKEN_STORE_SLOT_SIZE != 0 ||
      offset - TOKEN_STORE_OFFSET >= sizeof flash || size > TOKEN_STORE_SLOT_SIZE) {
    return -1;
  }
  unsigned char *sector = &flash[offset - TOKEN_STORE_OFFSET];
  memset(sector, 0xFF, TOKEN_STORE_SLOT_SIZE);
  writes++;
  const unsigned n = size < power_cut_at ? size : power_cut_at;
  memcpy(sector, src, n);
  return n == size ? 0 : -1;
}

static int save(unsigned origin, const char *token)
{
  return token_store_save(origin, token, (unsigned)strlen(token));
}

static const char *load(unsigned origin, int *result)
{
  static char token[TOKEN_STORE_MAX_LEN + 1];
  token[0] = '\0';
  *result = token_store_load(origin, token, sizeof token);
  return token;
}

int main(void)
{
  int r;
  CHECK(crc32_update(0, (const uint8_t *)"123456789", 9) == 0xcbf43926u);

  // Erased flash
  memset(flash, 0xFF, sizeof flash);
  load(7, &r);
  CHECK(r == TOKEN_STORE_NONE);

  // First save goes to slot 0, the next to slot 1
  CHECK(save(7, "token-one") == 0 && writes == 1);
  CHECK(strcmp(load(7, &r), "token-one") == 0 && r == 9);
  CHECK(save(7, "token-one") == 0 && writes == 1);   // Already stored: no write
  CHECK(save(7, "token-two") == 0 && writes == 2);
  CHECK(flash[TOKEN_STORE_SLOT_SIZE] == 'S' && strcmp(load(7, &r), "token-two") == 0);

  // Other credentials
  load(8, &r);
  CHECK(r == TOKEN_STORE_OTHER);

  // Power cut during a save: the previous token is kept
  for (unsigned cut = 0; cut < 20 + 11; cut += 5) {
    power_cut_at = cut;
    CHECK(save(7, "token-three") != 0);
    power_cut_at = ~0u;
    CHECK(strcmp(load(7, &r), "token-two") == 0);
  }
  // The next save overwrites the damaged slot
  CHECK(save(7, "token-four") == 0);
  CHECK(strcmp(load(7, &r), "token-four") == 0);
  CHECK(save(9, "new-credentials") == 0);
  CHECK(strcmp(load(9, &r), "new-credentials") == 0);
  load(7, &r);
  CHECK(r == TOKEN_STORE_OTHER);

  // A token that is too long, a buffer that is too small, a read error
  char long_token[TOKEN_STORE_MAX_LEN + 2];
  memset(long_token, 'x', sizeof long_token - 1);
  long_token[sizeof long_token - 1] = '\0';
  CHECK(save(9, long_token) != 0);
  char small[8];
  CHECK(token_store_load(9, small, sizeof small) == TOKEN_STORE_NONE);
  read_error = 1;
  load(9, &r);
  CHECK(r == TOKEN_STORE_ERROR);
  CHECK(save(9, "x") != 0);
  read_error = 0;

  // Sequence numbers that wrap
  memset(flash, 0xFF, sizeof flash);
  CHECK(save(1, "a") == 0);
  flash[4] = flash[5] = flash[6] = flash[7] = 0xFF;   // Sequence 0xFFFFFFFF, CRC now wrong
  load(1, &r);
  CHECK(r == TOKEN_STORE_NONE);

  printf("%s (%d failures)\n", fails ? "FAILED" : "token store: all passed", fails);
  return fails != 0;
}

// Copyright 2026 XMOS LIMITED.
// This Software is subject to the terms of the XMOS Public Licence: Version 1.

/*
 * Refresh token store task. It runs on tile 0 with wifi_wf200(), which owns
 * the flash: see token_store.c.
 */

#include <string.h>

#include "spotify_app.h"
#include "token_store.h"

void token_store(server interface token_store_if i_store)
{
  char token[TOKEN_STORE_MAX_LEN + 1];

  while (1) {
    select {
      case i_store.load(unsigned origin, char dst[n], unsigned n) -> int result:
        result = token_store_load(origin, token, sizeof(token));
        if (result > 0) {
          if ((unsigned)result + 1 > n) {
            result = TOKEN_STORE_NONE;
          } else {
            memcpy(dst, token, result + 1);
          }
        }
        break;

      case i_store.save(unsigned origin, const char src[len], unsigned len) -> int result:
        if (len > TOKEN_STORE_MAX_LEN) {
          result = -1;
        } else {
          memcpy(token, src, len);
          result = token_store_save(origin, token, len);
        }
        break;
    }
  }
}

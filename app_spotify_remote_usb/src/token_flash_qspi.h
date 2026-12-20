// Copyright 2026 XMOS LIMITED.
// This Software is subject to the terms of the XMOS Public Licence: Version 1.
#ifndef TOKEN_FLASH_QSPI_H_
#define TOKEN_FLASH_QSPI_H_

#include <xccompat.h>
#include <quadflash.h>

/** Give the flash ports to token_flash_read() and token_flash_write_sector()
 *  (token_store.h). Call once on tile 0, before the token store is used. */
void token_flash_init(REFERENCE_PARAM(fl_QSPIPorts, ports));

#endif // TOKEN_FLASH_QSPI_H_

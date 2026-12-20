// Copyright 2026 XMOS LIMITED.
// This Software is subject to the terms of the XMOS Public Licence: Version 1.

/* Flash access for the token store in the USB version, which has no other
 * user of the flash: with libquadflash directly. */

#include <string.h>
#include <quadflash.h>
#include "token_flash_qspi.h"
#include "token_store.h"

#define PAGE_MAX    (256)

static fl_QSPIPorts flash_ports;
static int ports_set;

void token_flash_init(fl_QSPIPorts *ports)
{
  memcpy(&flash_ports, ports, sizeof(flash_ports));
  ports_set = 1;
}

int token_flash_read(unsigned offset, unsigned size, unsigned char dst[])
{
  if (!ports_set || fl_connect(&flash_ports) != 0) {
    return -1;
  }
  const unsigned partition_size = fl_getDataPartitionSize();
  int result = -1;
  if (offset <= partition_size && size <= partition_size - offset) {
    result = fl_readData(offset, size, dst);
  }
  fl_disconnect();
  return result == 0 ? 0 : -1;
}

/* Index of the data partition sector that starts at offset, or -1 */
static int sector_at(unsigned offset, unsigned *sector_size)
{
  unsigned start = 0;
  const unsigned n = fl_getNumDataSectors();
  for (unsigned i = 0; i < n && start <= offset; i++) {
    const unsigned size = fl_getDataSectorSize(i);
    if (start == offset) {
      *sector_size = size;
      return (int)i;
    }
    start += size;
  }
  return -1;
}

int token_flash_write_sector(unsigned offset, unsigned size, const unsigned char src[])
{
  if (!ports_set || fl_connect(&flash_ports) != 0) {
    return -1;
  }
  int result = -1;
  unsigned sector_size = 0;
  const unsigned page_size = fl_getPageSize();
  const int sector = sector_at(offset, &sector_size);
  if (sector >= 0 && size <= sector_size && page_size <= PAGE_MAX && offset % page_size == 0 &&
      fl_eraseDataSector((unsigned)sector) == 0) {
    unsigned char page[PAGE_MAX];
    result = 0;
    for (unsigned done = 0; done < size && result == 0; done += page_size) {
      const unsigned n = size - done < page_size ? size - done : page_size;
      memcpy(page, &src[done], n);
      memset(&page[n], 0xFF, page_size - n);
      result = fl_writeDataPage((offset + done) / page_size, page);
    }
  }
  fl_disconnect();
  return result == 0 ? 0 : -1;
}

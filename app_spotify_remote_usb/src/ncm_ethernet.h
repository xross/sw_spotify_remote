// Copyright 2026 XMOS LIMITED.
// This Software is subject to the terms of the XMOS Public Licence: Version 1.
#ifndef NCM_ETHERNET_H_
#define NCM_ETHERNET_H_

#include "ethernet.h"
#include "ncm.h"

#ifdef __XC__
/** Connect the USB CDC-NCM function to a lib_ethernet client such as
 *  lib_xtcp: Ethernet frames pass between usb_cdc_ncm_if and the
 *  ethernet_rx_if and ethernet_tx_if interfaces, as if from an Ethernet MAC.
 *
 *  The link is reported up (an ETH_IF_STATUS packet) when the host sends the
 *  first frame after USB is configured, or LINK_UP_WAIT_MS after a change of
 *  the USB link if no frame comes; and down at each change of the USB link.
 *  Must be on the tile of CdcNcmEndpointsHandler().
 */
void ncm_ethernet(client interface usb_cdc_ncm_if i_ncm,
                  server ethernet_cfg_if i_cfg[n_cfg], static const unsigned n_cfg,
                  server ethernet_rx_if i_rx,
                  server ethernet_tx_if i_tx[n_tx], static const unsigned n_tx);
#endif

#endif // NCM_ETHERNET_H_

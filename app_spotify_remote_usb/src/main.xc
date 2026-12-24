// Copyright 2026 XMOS LIMITED.
// This Software is subject to the terms of the XMOS Public Licence: Version 1.

/*
 * Spotify remote for the XK-EVK-XU316, with the network over USB CDC-NCM in
 * place of WiFi. The computer shares its internet connection to the USB
 * network interface (for example macOS Internet Sharing).
 *
 * Tile 0: USB (lib_xud and the CDC-NCM class code of AN02062), the adapter to
 *         lib_ethernet, the TLS client (lib_tls), and the buttons and the
 *         refresh token store on one thread. lib_xud needs at least 85 MIPS,
 *         so tile 0 must not have more than seven threads; it has six.
 * Tile 1: TCP/IP stack (lib_xtcp), the Spotify client and the display.
 */

#include <xs1.h>
#include <platform.h>
#include <string.h>
#include <quadflash.h>

#include "xud.h"
#include "ncm.h"
#include "ncm_ethernet.h"
#include "xtcp.h"
#include "tls.h"
#include "spotify_app.h"
#include "token_flash_qspi.h"
#include "ca_certs.h"

/* Endpoints, as AN02062: OUT is EP0 and bulk data; IN is EP0, the interrupt
 * notification and bulk data */
#define XUD_EP_COUNT_OUT  (2)
#define XUD_EP_COUNT_IN   (3)

XUD_EpType ep_type_out[XUD_EP_COUNT_OUT] = {XUD_EPTYPE_CTL | XUD_STATUS_ENABLE,
                                            XUD_EPTYPE_BUL | XUD_STATUS_ENABLE};
XUD_EpType ep_type_in[XUD_EP_COUNT_IN] = {XUD_EPTYPE_CTL | XUD_STATUS_ENABLE,
                                          XUD_EPTYPE_INT | XUD_STATUS_ENABLE,
                                          XUD_EPTYPE_BUL | XUD_STATUS_ENABLE};

fl_QSPIPorts flash_ports = {
  PORT_SQI_CS, PORT_SQI_SCLK, PORT_SQI_SIO, on tile[0]: XS1_CLKBLK_2
};

on tile[0]: in port p_buttons = PORT_BUTTONS;

// The WF200 WiFi module is not used: hold it in reset (port 4E, bit 1 reset
// and bit 0 wake-up, both low)
on tile[0]: out port p_wifi_reset = WIFI_WUP_RST_N;

// SPI LCD on J10 (tile 1): see the README for the wiring
on tile[1]: out buffered port:32 p_lcd_sclk = XS1_PORT_1M;   // X1D36, J10 pin 2
on tile[1]: out buffered port:32 p_lcd_mosi = XS1_PORT_1O;   // X1D38, J10 pin 15
on tile[1]: out port p_lcd_ss = XS1_PORT_4A;                 // Bit 0: LCD CS, bit 1: touch CS
on tile[1]: out port p_lcd_ctrl = XS1_PORT_4B;               // Bit 0: D/C, X1D04, J10 pin 6; bit 1: reset, X1D05, J10 pin 7
on tile[1]: clock lcd_spi_clk = XS1_CLKBLK_1;
#if SPOTIFY_TOUCH
on tile[1]: in buffered port:32 p_touch_miso = XS1_PORT_1P; // X1D39, J16 pin 2
on tile[1]: in port p_touch_irq = XS1_PORT_8D;               // Bit 4: X1D40, J16 pin 3
#endif

static xtcp_ipconfig_t ipconfig = {{0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}};  // DHCP

// Device MAC address. The host side of the link has 00:22:97:08:A0:03, from
// the USB descriptors of AN02062.
void xtcp_configure_mac(unsigned netif_id, uint8_t mac_address[MACADDR_NUM_BYTES]) {
  const uint8_t mac[MACADDR_NUM_BYTES] = {0x02, 0x00, 0x00, 0x31, 0x60, 0x01};
  (void)netif_id;
  memcpy(mac_address, mac, MACADDR_NUM_BYTES);
}

int main(void)
{
  chan c_ep_out[XUD_EP_COUNT_OUT], c_ep_in[XUD_EP_COUNT_IN];
  interface usb_cdc_ncm_if i_ncm;
  interface ncm_control_if i_ncm_control;
  ethernet_cfg_if i_cfg[1];
  ethernet_rx_if i_rx;
  ethernet_tx_if i_tx[1];
  xtcp_if i_xtcp[1];
  tls_if i_tls[1];
  interface button_if i_buttons;
  interface spi_master_if i_spi[1];
  interface display_if i_display;
  interface token_store_if i_store;
#if SPOTIFY_TOUCH
  interface touch_store_if i_touch_store;
#endif

  par {
    on tile[0]: {
      p_wifi_reset <: 0;
      token_flash_init(flash_ports);
      XUD_Main(c_ep_out, XUD_EP_COUNT_OUT, c_ep_in, XUD_EP_COUNT_IN, null,
               ep_type_out, ep_type_in, XUD_SPEED_HS, XUD_PWR_BUS);
    }
    on tile[0]: Endpoint0(c_ep_out[0], c_ep_in[0], i_ncm_control);
    on tile[0]: CdcNcmEndpointsHandler(c_ep_in[1], c_ep_out[1], c_ep_in[2], i_ncm, i_ncm_control);
    on tile[0]: ncm_ethernet(i_ncm, i_cfg, 1, i_rx, i_tx, 1);
    on tile[0]: tls_client(i_tls, 1, i_xtcp[0], ca_certs, sizeof(ca_certs));
    on tile[0]: [[combine]] par {
      buttons(p_buttons, i_buttons);
#if SPOTIFY_TOUCH
      token_store(i_store, i_touch_store);
#else
      token_store(i_store, null);
#endif
    }

    on tile[1]: xtcp_lwip(i_xtcp, 1, null, i_cfg[0], i_rx, i_tx[0], ipconfig);
    on tile[1]: spotify_app(i_tls[0], i_buttons, i_display, i_store);
#if SPOTIFY_TOUCH
    on tile[1]: display(i_display, null, i_spi[0], p_lcd_ctrl, p_touch_irq, i_touch_store);
    on tile[1]: spi_master(i_spi, 1, p_lcd_sclk, p_lcd_mosi, p_touch_miso, p_lcd_ss, 2, lcd_spi_clk);
#else
    on tile[1]: display(i_display, null, i_spi[0], p_lcd_ctrl, null, null);
    on tile[1]: spi_master(i_spi, 1, p_lcd_sclk, p_lcd_mosi, null, p_lcd_ss, 1, lcd_spi_clk);
#endif
  }
  return 0;
}

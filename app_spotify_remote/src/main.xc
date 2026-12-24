// Copyright 2026 XMOS LIMITED.
// This Software is subject to the terms of the XMOS Public Licence: Version 1.

/*
 * Spotify remote for the XK-EVK-XU316.
 *
 * Tile 0: WiFi driver (lib_wifi), TLS client (lib_tls), the buttons and the
 *         refresh token store in flash.
 * Tile 1: TCP/IP stack (lib_xtcp), WiFi connection, the Spotify client and
 *         the display (lib_lcd).
 */

#include <xs1.h>
#include <platform.h>
#include <string.h>
#include <quadflash.h>

#include "wifi.h"
#include "xtcp.h"
#include "tls.h"
#include "spotify_app.h"
#include "wifi_app.h"
#include "ca_certs.h"

wifi_wf200_ports_t wifi_ports = {
  WIFI_CLK, WIFI_MOSI, WIFI_MISO, WIFI_CS_N, WIFI_WUP_RST_N, WIFI_WIRQ,
  on tile[0]: XS1_CLKBLK_1,
  1,  // Chip select is bit 1 of port 4F
  0,  // Wake-up is bit 0 of port 4E
  1   // Reset is bit 1 of port 4E
};

fl_QSPIPorts flash_ports = {
  PORT_SQI_CS, PORT_SQI_SCLK, PORT_SQI_SIO, on tile[0]: XS1_CLKBLK_2
};

on tile[0]: in port p_buttons = PORT_BUTTONS;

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

void xtcp_configure_mac(unsigned netif_id, uint8_t mac_address[MACADDR_NUM_BYTES]) {
  const uint8_t mac[MACADDR_NUM_BYTES] = {0x02, 0x00, 0x00, 0x31, 0x60, 0x01};
  (void)netif_id;
  memcpy(mac_address, mac, MACADDR_NUM_BYTES);
}

int main(void)
{
  ethernet_cfg_if i_cfg[1];
  ethernet_rx_if i_rx;
  ethernet_tx_if i_tx[1];
  wifi_ctrl_if i_wifi[1];
  xtcp_if i_xtcp[1];
  tls_if i_tls[1];
  interface button_if i_buttons;
  interface spi_master_if i_spi[1];
  interface display_if i_display;
  interface wifi_signal_if i_signal;
  interface token_store_if i_store;
#if SPOTIFY_TOUCH
  interface touch_store_if i_touch_store;
#endif

  par {
    on tile[0]: wifi_wf200(i_cfg, 1, i_rx, i_tx, 1, i_wifi, 1, wifi_ports, flash_ports);
    on tile[0]: tls_client(i_tls, 1, i_xtcp[0], ca_certs, sizeof(ca_certs));
    on tile[0]: buttons(p_buttons, i_buttons);
#if SPOTIFY_TOUCH
    on tile[0]: token_store(i_store, i_touch_store);
#else
    on tile[0]: token_store(i_store, null);
#endif

    on tile[1]: xtcp_lwip(i_xtcp, 1, null, i_cfg[0], i_rx, i_tx[0], ipconfig);
    on tile[1]: wifi_app(i_wifi[0], i_signal);
    on tile[1]: spotify_app(i_tls[0], i_buttons, i_display, i_store);
#if SPOTIFY_TOUCH
    on tile[1]: display(i_display, i_signal, i_spi[0], p_lcd_ctrl, p_touch_irq, i_touch_store);
    on tile[1]: spi_master(i_spi, 1, p_lcd_sclk, p_lcd_mosi, p_touch_miso, p_lcd_ss, 2, lcd_spi_clk);
#else
    on tile[1]: display(i_display, i_signal, i_spi[0], p_lcd_ctrl, null, null);
    on tile[1]: spi_master(i_spi, 1, p_lcd_sclk, p_lcd_mosi, null, p_lcd_ss, 1, lcd_spi_clk);
#endif
  }
  return 0;
}

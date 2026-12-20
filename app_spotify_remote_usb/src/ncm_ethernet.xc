// Copyright 2026 XMOS LIMITED.
// This Software is subject to the terms of the XMOS Public Licence: Version 1.

/*
 * Adapter between the USB CDC-NCM class code of AN02062 (usb_cdc_ncm_if) and
 * the lib_ethernet MAC interfaces that lib_xtcp uses.
 *
 * usb_cdc_ncm_if has no link state: link_generation() changes at each USB
 * reset, configuration or interface change, up or down. Each change is
 * reported as link down. The link is reported up before the first frame
 * received after that, or LINK_UP_WAIT_MS after the change if no frame comes:
 * frames sent while USB is not ready are dropped by the class code, and DHCP
 * sends again.
 */

#include <string.h>
#include <xs1.h>
#include "ncm_ethernet.h"

#define DEBUG_UNIT APP
#include "debug_print.h"

#define POLL_TICKS        (XS1_TIMER_HZ / 10)     // Check the USB link every 100 ms
#define LINK_UP_WAIT_MS   (1000)
#define MIN_FRAME         (60)                    // Shorter frames are padded, as by a MAC
#define FRAME_MAX         (1514)
#define NO_STATUS         (-1)

static unsigned rx_words[(FRAME_MAX + 3) / 4];
static unsigned tx_words[(FRAME_MAX + 3) / 4];

void ncm_ethernet(client interface usb_cdc_ncm_if i_ncm,
                  server ethernet_cfg_if i_cfg[n_cfg], static const unsigned n_cfg,
                  server ethernet_rx_if i_rx,
                  server ethernet_tx_if i_tx[n_tx], static const unsigned n_tx)
{
  timer tmr;
  unsigned poll_time, changed_at;
  unsigned generation = i_ncm.link_generation();
  int link_up = 0;
  int up_pending = 1;           // Report link up when the wait ends
  int status = NO_STATUS;       // Link state to give to the client next
  int frame_waiting = 0;        // The class code has a frame for us
  unsigned rx_len = 0;          // Length of the frame in rx_words, 0 if none
  int notified = 0;             // packet_ready() given, get_packet() not called yet
  uint8_t mac[MACADDR_NUM_BYTES] = {0};

  tmr :> poll_time;
  changed_at = poll_time;
  poll_time += POLL_TICKS;

  while (1) {
    // Take the next frame from the class code once the last one is given to
    // the client, and after a link state change has been given. Until then
    // the class code holds back the host (USB flow control).
    if (frame_waiting && rx_len == 0 && status == NO_STATUS) {
      unsigned len;
      i_ncm.read_frame((rx_words, unsigned char[]), len);
      frame_waiting = 0;
      if (len >= 14) {
        if (!link_up) {
          link_up = 1;
          up_pending = 0;
          status = ETHERNET_LINK_UP;
          debug_printf("USB: link up\n");
        }
        rx_len = len;
      }
    }
    if (!notified && (status != NO_STATUS || rx_len > 0)) {
      i_rx.packet_ready();
      notified = 1;
    }

    select {
      case i_ncm.frame_ready():
        frame_waiting = 1;
        break;

      case tmr when timerafter(poll_time) :> unsigned now:
        poll_time += POLL_TICKS;
        const unsigned g = i_ncm.link_generation();
        if (g != generation) {
          generation = g;
          changed_at = now;
          up_pending = 1;
          if (link_up) {
            link_up = 0;
            status = ETHERNET_LINK_DOWN;
            rx_len = 0;
            debug_printf("USB: link down\n");
          }
        } else if (up_pending && !link_up && status == NO_STATUS &&
                   (now - changed_at) / XS1_TIMER_KHZ >= LINK_UP_WAIT_MS) {
          link_up = 1;
          up_pending = 0;
          status = ETHERNET_LINK_UP;
          debug_printf("USB: link up (no frame yet)\n");
        }
        break;

      // ethernet_rx_if
      case i_rx.get_index() -> size_t index:
        index = 0;
        break;

      case i_rx.get_packet(ethernet_packet_info_t &desc, char data[n], unsigned n):
        notified = 0;
        desc.timestamp = 0;
        desc.src_ifnum = 0;
        desc.filter_data = 0;
        if (status != NO_STATUS) {
          data[0] = (char)status;
          data[1] = (char)LINK_100_MBPS_FULL_DUPLEX;
          desc.type = ETH_IF_STATUS;
          desc.len = 2;
          status = NO_STATUS;
        } else if (rx_len > 0) {
          const unsigned len = rx_len < n ? rx_len : n;
          memcpy(data, (rx_words, unsigned char[]), len);
          desc.type = ETH_DATA;
          desc.len = len;
          rx_len = 0;
        } else {
          desc.type = ETH_NO_DATA;
          desc.len = 0;
        }
        break;

      // ethernet_tx_if. send_frame() can wait while the class code sends the
      // last block to the host; the class code never calls this task, so the
      // wait cannot deadlock.
      case i_tx[int i]._init_send_packet(size_t n, size_t ifnum):
        break;

      case i_tx[int i]._complete_send_packet(char packet[n], unsigned n,
                                             int request_timestamp, size_t ifnum):
        if (n >= 14 && n <= FRAME_MAX) {
          unsigned len = n < MIN_FRAME ? MIN_FRAME : n;
          memcpy((tx_words, unsigned char[]), packet, n);
          if (len > n) {
            memset((tx_words, unsigned char[]) + n, 0, len - n);
          }
          i_ncm.send_frame((tx_words, unsigned char[]), len);
        }
        break;

      case i_tx[int i]._get_outgoing_timestamp() -> unsigned timestamp:
        timestamp = 0;
        break;

      // ethernet_cfg_if. The host sends only frames for this device, so
      // filters are accepted and not applied.
      case i_cfg[int i].set_macaddr(size_t ifnum, const uint8_t mac_address[MACADDR_NUM_BYTES]):
        memcpy(mac, mac_address, MACADDR_NUM_BYTES);
        break;

      case i_cfg[int i].get_macaddr(size_t ifnum, uint8_t mac_address[MACADDR_NUM_BYTES]):
        memcpy(mac_address, mac, MACADDR_NUM_BYTES);
        break;

      case i_cfg[int i].set_link_state(int ifnum, ethernet_link_state_t new_state, ethernet_speed_t speed):
        break;

#if ENABLE_MAC_START_NOTIFICATION
      case i_cfg[int i].ack_mac_start():
        break;
#endif

      case i_cfg[int i].get_link_state(int ifnum, unsigned &link_state, unsigned &link_speed):
        link_state = link_up ? ETHERNET_LINK_UP : ETHERNET_LINK_DOWN;
        link_speed = LINK_100_MBPS_FULL_DUPLEX;
        break;

      case i_cfg[int i].add_macaddr_filter(size_t client_num, int is_hp,
                                           ethernet_macaddr_filter_t entry) ->
                                           ethernet_macaddr_filter_result_t result:
        result = ETHERNET_MACADDR_FILTER_SUCCESS;
        break;

      case i_cfg[int i].del_macaddr_filter(size_t client_num, int is_hp,
                                           ethernet_macaddr_filter_t entry):
        break;

      case i_cfg[int i].del_all_macaddr_filters(size_t client_num, int is_hp):
        break;

      case i_cfg[int i].add_ethertype_filter(size_t client_num, uint16_t ethertype):
        break;

      case i_cfg[int i].del_ethertype_filter(size_t client_num, uint16_t ethertype):
        break;

      case i_cfg[int i].get_tile_id_and_timer_value(unsigned &tile_id, unsigned &time_on_tile):
        tile_id = get_local_tile_id();
        tmr :> time_on_tile;
        break;

      case i_cfg[int i].set_egress_qav_idle_slope(size_t ifnum, unsigned slope):
        break;

      case i_cfg[int i].set_egress_qav_idle_slope_bps(size_t ifnum, unsigned bits_per_second):
        break;

      case i_cfg[int i].set_egress_qav_credit_limit(size_t ifnum, int payload_limit_bytes):
        break;

      case i_cfg[int i].set_ingress_timestamp_latency(size_t ifnum, ethernet_speed_t speed, unsigned value):
        break;

      case i_cfg[int i].set_egress_timestamp_latency(size_t ifnum, ethernet_speed_t speed, unsigned value):
        break;

      case i_cfg[int i].enable_strip_vlan_tag(size_t client_num):
        break;

      case i_cfg[int i].disable_strip_vlan_tag(size_t client_num):
        break;

      case i_cfg[int i].enable_link_status_notification(size_t client_num):
        break;

      case i_cfg[int i].disable_link_status_notification(size_t client_num):
        break;

      case i_cfg[int i].exit(void):
        break;
    }
  }
}

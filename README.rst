:orphan:

#################################
sw_spotify_remote: Spotify remote
#################################

:vendor: XMOS
:version: 0.1.0
:scope: Example
:description: Spotify remote with a now-playing display, over WiFi, for the XK-EVK-XU316
:category: Networking
:keywords: Spotify, WiFi, TLS, HTTPS, OAuth
:hardware: XK-EVK-XU316

*******
Summary
*******

A small Spotify remote running on an XCORE device. It connects to WiFi, talks to the
`Spotify Web API <https://developer.spotify.com/documentation/web-api>`_ over TLS, shows what is
playing, and controls playback from the buttons of the XK-EVK-XU316 or the touch screen.
Spotify keeps playing on whichever device is active (phone, computer, speaker).

.. figure:: doc/images/now_playing.png
   :alt: The now-playing screen on a 320 x 240 ILI9341 and a 240 x 240 ST7789 display

   The now-playing screen on a 320 x 240 and a 240 x 240 display (a render of the
   application's screen layout with a made-up track; ``tools/make_screenshot.py``)

.. figure:: doc/images/status_screens.png
   :alt: Status screens: connecting to WiFi, connecting to Spotify, nothing playing, and an error

   Status screens. The WiFi arcs and the spinner are animated.

********
Features
********

* Shows the album art, track or episode, artist, album, play state, progress and WiFi signal
  strength on an SPI LCD
  (ILI9341 240 x 320, or ST7789 240 x 240), polled every 5 s (``GET /me/player``) on a kept-alive HTTPS connection,
  and more often after a playback command or when a track is about to end
* The background takes its colour from the album art. Shapes have smooth edges, and the
  equaliser and the status icons are animated. The screen is drawn in bands of 16 rows, with no
  frame buffer; only the rows that change are drawn again
* Shows the device that plays, and the shuffle and repeat modes. Controls that Spotify does not
  allow at the moment (for example skipping during an advert) are shown faint and do not respond
  to buttons or touch
* Button 0: play/pause. Button 1: next track; hold for 1 s: previous track
* Touch the playback controls to play, pause, skip, shuffle or repeat. Touch
  the progress bar to seek.
* OAuth Authorization Code with PKCE: no client secret on the device, only a refresh token
* Handles token expiry and rotation, 401, 429 (``Retry-After``) and dropped connections
* Runs from flash with no host. The refresh token is kept in flash, so a token that Spotify
  replaces is still used after a reset
* A second version, ``app_spotify_remote_usb``, gets its network over USB CDC-NCM in place of
  WiFi: the computer shares its internet connection to the board (see "USB version")

************
Known issues
************

* If Spotify refuses the refresh token in flash, the device tries the one it was built with. If
  Spotify refuses that one too, run ``tools/spotify_auth.py`` again.
* Spotify Premium is needed for the playback control endpoints.
* Album art must be a baseline JPEG of at most 80 KB; Spotify's 300 x 300 images are.

****************
Required tools
****************

* XMOS XTC Tools: 15.3.1
* Python 3.8 or later (for ``tools/spotify_auth.py``; standard library only)

*********************************
Required libraries (dependencies)
*********************************

* `lib_lcd <https://www.github.com/xross/lib_lcd>`_ (``develop`` branch) and
  `lib_spi <https://www.github.com/xmos/lib_spi>`_
* `lib_jpeg <https://www.github.com/xmos/lib_jpeg>`_
* `lib_tls <https://www.github.com/xross/lib_tls>`_
* `lib_mbedtls <https://www.github.com/xross/lib_mbedtls>`_
* `lib_wifi <https://www.github.com/xross/lib_wifi>`_ (``develop`` branch, WiFi version)
* `lib_xud <https://www.github.com/xmos/lib_xud>`_ and the CDC-NCM class code of application
  note `AN02062 <https://github.com/xmosnotes/an02062>`_ (submodule in ``third_party/an02062``)
  (USB version)
* `lib_xtcp <https://www.github.com/xmos/lib_xtcp>`_ (with the fix of pull request #74)
* `lib_logging <https://www.github.com/xmos/lib_logging>`_
* `lib_xassert <https://www.github.com/xmos/lib_xassert>`_
* `jsmn <https://github.com/zserge/jsmn>`_ (submodule in ``third_party/jsmn``)
* `Spleen <https://github.com/fcambus/spleen>`_ fonts (submodule in ``third_party/spleen``,
  converted to ``src/fonts.c`` by ``tools/bdf_to_c.py``)

***********
Quick start
***********

#. Clone into an empty directory, which becomes the sandbox::

     mkdir sandbox
     cd sandbox
     git clone --recursive git@github.com:xross/sw_spotify_remote.git

   ``--recursive`` (or ``git submodule update --init``) fetches only this repository's own
   submodules, jsmn and Spleen. The libraries are fetched by the build: the first ``cmake`` run
   (see below) clones each library in ``deps.cmake``, and the libraries they depend on, into the
   sandbox next to ``sw_spotify_remote``. It clones them from GitHub over SSH
   (``git@github.com:``), so a GitHub account with an SSH key is needed.

#. In the `Spotify Developer Dashboard <https://developer.spotify.com/dashboard>`_, create an app
   with the *Web API*, and add the Redirect URI ``http://127.0.0.1:8888/callback``. Note its
   Client ID.

#. Authorise the remote. This opens Spotify's login page and writes
   ``app_spotify_remote/src/spotify_credentials.h``::

     python3 tools/spotify_auth.py --client-id <client ID>

#. Copy ``app_spotify_remote/src/wifi_credentials.h.example`` to ``wifi_credentials.h`` and
   fill in your network.

   **Never commit** ``wifi_credentials.h`` or ``spotify_credentials.h``: both are in
   ``.gitignore``.

#. Wire the LCD to header J10 (tile 1, 3.3 V), and solder pins to J10 if it has none:

   .. list-table::
      :header-rows: 1

      * - J10 pin
        - xcore pin
        - LCD
      * - 1
        - 3V3
        - VCC
      * - 2
        - X1D36 (port 1M)
        - SCK
      * - 3
        - X1D02 (port 4A bit 0)
        - CS
      * - 4
        - GND
        - GND
      * - 6
        - X1D04 (port 4B bit 0)
        - D/C
      * - 7
        - X1D05 (port 4B bit 1)
        - RESET
      * - 14
        - 3V3
        - LED (backlight)
      * - 15
        - X1D38 (port 1O)
        - SDI (MOSI)

   The chip select port also drives the codec reset (X1D09) high, so the onboard codec cannot be
   used with this wiring.

#. Build from ``sw_spotify_remote``. The first ``cmake`` run fetches the libraries.
   ``-DSPOTIFY_DISPLAY=ST7789`` selects a 240 x 240 ST7789 panel instead of an ILI9341::

     cmake -G "Unix Makefiles" -B build
     xmake -C build

#. Write the application and the WF200 firmware to the flash, with the tool of ``lib_wifi``. The
   board then runs the remote each time it starts, with no host::

     python3 ../lib_wifi/tools/wf200_flash_image.py --xe app_spotify_remote/bin/app_spotify_remote.xe

   To run a new build from RAM and see the log, use the WF200 firmware already in flash::

     xrun --xscope app_spotify_remote/bin/app_spotify_remote.xe

#. Start playing on any Spotify device, then use the buttons or touch screen.

************
Touch screen
************

Both versions support an XPT2046-compatible touch controller. Connect it to
the LCD SPI bus as follows:

.. list-table::
   :header-rows: 1

   * - Touch pin
     - XK-EVK-XU316 connection
   * - ``T_CLK``
     - J10 pin 2, shared with LCD SCK
   * - ``T_DIN``
     - J10 pin 15, shared with LCD SDI (MOSI)
   * - ``T_CS``
     - J10 pin 5 (X1D03)
   * - ``T_DO``
     - J16 pin 2 (X1D39)
   * - ``T_IRQ``
     - J16 pin 3 (X1D40)

Leave the LCD's ``SDO`` disconnected. With touch enabled, the LCD clock is
25 MHz. For a display without touch, configure with ``-DSPOTIFY_TOUCH=OFF``.

On first use, tap anywhere, then tap and release each of the three crosses
as it appears. The apps use the same calibration for the same panel size.
They store it at data-partition offset ``0x82000``, after the two token sectors.
To repeat calibration, hold the screen for at least two seconds, then release.
The physical buttons also work when the touch screen is not calibrated.

***********
USB version
***********

``app_spotify_remote_usb`` is the same remote with the network over USB in place of WiFi. The
board is a USB CDC-NCM network adapter, and the computer shares its internet connection to it.
The Spotify client, the display and the token store are the sources of
``app_spotify_remote/src``; it needs ``spotify_credentials.h`` there, but no WiFi credentials.
The CDC-NCM class code comes from application note AN02062, in ``third_party/an02062``.

#. Connect the computer to the USB device connector of the XK-EVK-XU316 (not to the xTAG).
#. Build and run::

     cmake -G "Unix Makefiles" -S app_spotify_remote_usb -B build_usb
     xmake -C build_usb
     xrun --xscope app_spotify_remote_usb/bin/app_spotify_remote_usb.xe

   The screen shows "Connect USB" until the network is up.
#. Share the internet connection of the computer to the new network interface. On macOS:
   System Settings, General, Sharing, Internet Sharing: share from Wi-Fi to devices using
   "XMOS USB CDC-NCM Ethernet Device". The interface is in the list only while the board is
   connected and running. macOS keeps the setting for the next connection. The computer then
   gives the board an address, a router and a DNS server with DHCP.

To run it from flash, write it with ``xflash``; the WiFi version need not be removed first. The
WF200 firmware and the refresh token in the data partition are kept::

     xflash --boot-partition-size 0x100000 app_spotify_remote_usb/bin/app_spotify_remote_usb.xe

Notes:

* The WF200 WiFi module of the board is held in reset.
* lib_xud needs at least 85 MIPS, so tile 0 must not have more than seven threads. It has six:
  ``buttons()`` and ``token_store()`` share one.
* The USB identity (vendor and product ID, strings) is that of AN02062, a development identity.
  Get an assigned product ID before the remote is given to others.
* Tested with macOS. Linux (NetworkManager "Shared to other computers") and Windows (Internet
  Connection Sharing) should work the same way, but have not been tested.

**********************
Refresh token in flash
**********************

Spotify can replace the refresh token when the device gets an access token. The old token then
stops working. The device keeps the token in use in the flash data partition, at offset
``0x80000``, after the WF200 firmware. ``token_store()`` runs on tile 0, which has the flash, and
shares it with ``wifi_wf200()`` through ``wifi_wf200_flash_read()`` and
``wifi_wf200_flash_write_sector()`` of ``lib_wifi``.

* Two flash sectors hold a record each, with a sequence number and a CRC-32. A save writes the
  older sector, so a power loss during a save keeps the previous token.
* Each record holds the CRC-32 of the refresh token in ``spotify_credentials.h`` when it was
  saved. After a build with new credentials, the device uses the new token, not the one in
  flash.
* The device saves the token when Spotify replaces it, and once after the first access token
  with new credentials. A save does not write the flash if the record already holds the token.

*******
Testing
*******

``tests/host/run.sh`` builds and runs host tests of the HTTP parser, the play/pause and refresh
token logic, and the token store (with the flash in an array), with the system C compiler. It
also renders the screen layouts as PPM images.

*******
Support
*******

This package is an example and is not supported by XMOS.

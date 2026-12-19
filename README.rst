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
playing, and controls playback from the buttons of the XK-EVK-XU316. Spotify keeps playing on
whichever device is active (phone, computer, speaker); this is a remote control.

.. figure:: doc/images/now_playing.png
   :alt: The now-playing screen on a 320 x 240 ILI9341 and a 240 x 240 ST7789 display

   The now-playing screen on a 320 x 240 and a 240 x 240 display (a render of the
   application's screen layout with a made-up track; ``tools/make_screenshot.py``)

********
Features
********

* Shows the album art, track or episode, artist, album, play state, progress and WiFi signal
  strength on an SPI LCD
  (ILI9341 240 x 320, or ST7789 240 x 240), polled every 5 s on a kept-alive HTTPS connection,
  and more often after a button press or when a track is about to end
* Button 0: play/pause. Button 1: next track; hold for 1 s: previous track
* OAuth Authorization Code with PKCE: no client secret on the device, only a refresh token
* Handles token expiry and rotation, 401, 429 (``Retry-After``) and dropped connections

************
Known issues
************

* The refresh token is kept in RAM only. If Spotify rotates it, the device uses the new one until
  it is reset, then falls back to the one it was built with; run ``tools/spotify_auth.py`` again
  if that one has been revoked.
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

* `lib_lcd <https://www.github.com/xross/lib_lcd>`_ (``feature/spi_lcd`` branch) and
  `lib_spi <https://www.github.com/xmos/lib_spi>`_
* `lib_jpeg <https://www.github.com/xmos/lib_jpeg>`_
* `lib_tls <https://www.github.com/xross/lib_tls>`_
* `lib_mbedtls <https://www.github.com/xross/lib_mbedtls>`_
* `lib_wifi <https://www.github.com/xross/lib_wifi>`_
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

#. The WF200 firmware must be in the board's flash, as described in ``lib_wifi``. Then run::

     xrun --xscope app_spotify_remote/bin/app_spotify_remote.xe

#. Start playing on any Spotify device, then use the buttons.

*******
Testing
*******

``tests/host/run.sh`` builds and runs host tests of the HTTP parser and the play/pause logic with
the system C compiler, and renders the screen layouts as PPM images.

*******
Support
*******

This package is an example and is not supported by XMOS.

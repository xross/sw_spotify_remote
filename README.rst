:orphan:

###################################################
sw_spotify_controller: Spotify playback controller
###################################################

:vendor: XMOS
:version: 0.1.0
:scope: Example
:description: Spotify playback controller over WiFi for the XK-EVK-XU316
:category: Networking
:keywords: Spotify, WiFi, TLS, HTTPS, OAuth
:hardware: XK-EVK-XU316

*******
Summary
*******

A small Spotify controller running on an XCORE device. It connects to WiFi, talks to the
`Spotify Web API <https://developer.spotify.com/documentation/web-api>`_ over TLS, shows what is
playing, and controls playback from the buttons of the XK-EVK-XU316. Spotify keeps playing on
whichever device is active (phone, computer, speaker); the controller is a remote control.

********
Features
********

* Shows the track or episode playing, artist, album, position and album art URL, polled every
  5 s on a kept-alive HTTPS connection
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
* No display yet: the output is printed over xSCOPE.

****************
Required tools
****************

* XMOS XTC Tools: 15.3.1
* Python 3.8 or later (for ``tools/spotify_auth.py``; standard library only)

*********************************
Required libraries (dependencies)
*********************************

* `lib_tls <https://www.github.com/xross/lib_tls>`_
* `lib_mbedtls <https://www.github.com/xross/lib_mbedtls>`_
* `lib_wifi <https://www.github.com/xross/lib_wifi>`_
* `lib_xtcp <https://www.github.com/xmos/lib_xtcp>`_ (with the fix of pull request #74)
* `lib_logging <https://www.github.com/xmos/lib_logging>`_
* `lib_xassert <https://www.github.com/xmos/lib_xassert>`_
* `jsmn <https://github.com/zserge/jsmn>`_ (submodule in ``third_party/jsmn``)

***********
Quick start
***********

#. Clone with ``git clone --recursive`` (or run ``git submodule update --init``).

#. In the `Spotify Developer Dashboard <https://developer.spotify.com/dashboard>`_, create an app
   with the *Web API*, and add the Redirect URI ``http://127.0.0.1:8888/callback``. Note its
   Client ID.

#. Authorise the controller. This opens Spotify's login page and writes
   ``app_spotify_controller/src/spotify_credentials.h``::

     python3 tools/spotify_auth.py --client-id <client ID>

#. Copy ``app_spotify_controller/src/wifi_credentials.h.example`` to ``wifi_credentials.h`` and
   fill in your network.

   **Never commit** ``wifi_credentials.h`` or ``spotify_credentials.h``: both are in
   ``.gitignore``.

#. Build::

     cmake -G "Unix Makefiles" -B build
     xmake -C build

#. The WF200 firmware must be in the board's flash, as described in ``lib_wifi``. Then run::

     xrun --xscope app_spotify_controller/bin/app_spotify_controller.xe

#. Start playing on any Spotify device, then use the buttons.

*******
Support
*******

This package is an example and is not supported by XMOS.

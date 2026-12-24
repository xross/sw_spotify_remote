sw_spotify_remote change log
============================

0.1.0
-----

  * ADDED: app_spotify_remote for XK-EVK-XU316: shows what is playing on
    Spotify and controls playback (play/pause, next, previous) from the
    buttons, over WiFi and TLS
  * ADDED: tools/spotify_auth.py: authorises the remote (OAuth PKCE) and
    writes spotify_credentials.h
  * ADDED: Now-playing screen on an SPI LCD (ILI9341 or ST7789) with lib_lcd,
    using Spleen fonts (tools/bdf_to_c.py)
  * ADDED: Album art on the display, downloaded from Spotify's image server and
    decoded with lib_jpeg
  * ADDED: WiFi signal strength indicator on the display
  * ADDED: README screenshot, made by tools/make_screenshot.py from the host
    renders of the screen
  * ADDED: The refresh token is kept in flash (token_store() on tile 0), so a
    token that Spotify replaces is still used after a reset. A refused stored
    token falls back to the one in spotify_credentials.h
  * ADDED: README: write the remote to flash to run it with no host
  * ADDED: New screen design: a background in the colour of the album art,
    rounded art with a shadow, an animated equaliser, a progress bar with a
    position knob, play/pause, previous and next controls, and status screens
    with animated icons and a hint
  * ADDED: The device that plays, the shuffle and repeat modes, and faint
    controls when Spotify does not allow them, from GET /me/player in place
    of GET /me/player/currently-playing. The buttons do nothing for a
    control that is not allowed
  * ADDED: app_spotify_remote_usb: the remote with the network over USB
    CDC-NCM, with the class code of application note AN02062 and an adapter
    to the lib_ethernet interfaces of lib_xtcp. The computer shares its
    internet connection to the board
  * CHANGED: Show a new track sooner: poll every 0.5 s after next/previous
    until the track changes, and just after a track should end; reuse the
    image server connection for album art
  * ADDED: Host tests of the HTTP parser and play/pause logic, and renders of
    the screen layouts (tests/host)
  * ADDED: Touch calibration and playback controls in both applications

  * Changes to dependencies:

    - AN02062: Added dependency (submodule, xmosnotes/an02062 54a7e55)

    - jsmn: Added dependency 1.1.0 (submodule)

    - Spleen: Added dependency 2.3.0 (submodule)

    - lib_logging: Added dependency 3.4.0

    - lib_jpeg: Added dependency (f9d7629)

    - lib_lcd: Added dependency (xross, develop)

    - lib_mbedtls: Added dependency (xross, main)

    - lib_tls: Added dependency (xross, main)

    - lib_wifi: Added dependency (xross, develop)

    - lib_xassert: Added dependency 4.3.2

    - lib_xtcp: Added dependency (xross, fix/tcp-client-socket-arg)

    - lib_xud: Added dependency 4.0.1

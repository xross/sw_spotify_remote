# XMOS Application Agent Guidance

Before making changes, read the repository-specific guidance below and the
[XMOS agent instructions](https://github.com/xmos/xskills/blob/main/AGENTS.md).
Follow the central instructions to identify and consult relevant xskills guidance.

If central guidance is inaccessible, use this repository's README and relevant
documentation, preserve existing APIs and compatibility requirements, and report
the access limitation and any material verification gaps.

## Repository-Specific Guidance

- Never commit credentials. `wifi_credentials.h` and `spotify_credentials.h`
  are ignored by git; the refresh token in `spotify_credentials.h` gives
  control of the user's Spotify playback. Stage files by name.
- `http_response.c` and `spotify.c` are plain C so they can be unit tested on
  the host (`tests/host/run.sh`); keep xC (`*.xc`) to the tasks that use
  interfaces and ports. Run the host tests after changing either file.
- Spotify reports a play/pause command's effect up to a few seconds late,
  and refuses play when playing (or pause when paused) with 403
  "Restriction violated". `spotify.c` keeps the requested state while
  confirming it and treats that 403 as success; keep both behaviours.
- lib_logging 3.4.0 `debug_printf()` overflows its 130-byte stack buffer
  when the `%s` strings of one call add up to more than that: print at most
  one long string per call.
- Two applications share `app_spotify_remote/src`: the WiFi version
  (`app_spotify_remote`, globs its `src`) and the USB version
  (`app_spotify_remote_usb`, lists its sources). Keep the shared sources free
  of `lib_wifi` (`token_store.c` uses `token_flash_read()` and
  `token_flash_write_sector()`; `wifi_app.h` is WiFi only), and build both
  after a change to them.
- In the USB version, do not add `third_party/an02062/app_an02062/src` to
  `APP_INCLUDES`: its `ethernet.h` hides that of lib_ethernet. Include the
  class code through `src/ncm.h`. Tile 0 may have at most seven threads
  (lib_xud); check `thread usage` with `xobjdump --resources`.
- The compiler calculates the stack of the code that calls Mbed TLS. A
  function given to Mbed TLS as a callback must be in the function pointer
  group of its pointer; see "Stack size" in the lib_mbedtls user guide.

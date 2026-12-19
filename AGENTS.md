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
- The compiler calculates the stack of the code that calls Mbed TLS. A
  function given to Mbed TLS as a callback must be in the function pointer
  group of its pointer; see "Stack size" in the lib_mbedtls user guide.

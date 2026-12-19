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
  the host; keep xC (`*.xc`) to the tasks that use interfaces and ports.
- Functions that call into lib_tls or Mbed TLS need generous stack; see the
  `#pragma stackfunction` notes in lib_tls.

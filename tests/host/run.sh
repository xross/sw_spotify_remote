#!/bin/sh
# Copyright 2026 XMOS LIMITED.
# This Software is subject to the terms of the XMOS Public Licence: Version 1.
# Build and run the host tests with the system C compiler.
set -e
here=$(cd "$(dirname "$0")" && pwd)
src=$here/../../app_spotify_remote/src
out=${TMPDIR:-/tmp}/sw_spotify_remote_host_tests
mkdir -p "$out"

# Placeholder credentials, so the tests never use real ones. spotify.c is
# compiled from a copy next to them: an #include "..." looks first in the
# directory of the source file, which can hold the real credentials.
printf '#define SPOTIFY_CLIENT_ID "test-client"\n#define SPOTIFY_REFRESH_TOKEN "test-refresh-token"\n' \
    > "$out/spotify_credentials.h"
cp "$src/spotify.c" "$out/spotify.c"

cc -std=c99 -Wall -Wextra -Werror -I"$out" -I"$here/stubs" -I"$src" -I"$here/../../third_party/jsmn" \
   -o "$out/test_spotify" "$here/test_spotify.c" "$src/http_response.c" "$out/spotify.c" "$src/crc32.c"
"$out/test_spotify"

# The refresh token store, with the flash in an array
cc -std=c99 -Wall -Wextra -Werror -I"$here/stubs" -I"$src" \
   -o "$out/test_token_store" "$here/test_token_store.c" "$src/token_store.c" "$src/crc32.c"
"$out/test_token_store"

# Check calibration, the separate flash sector and the touch targets
cc -std=c99 -Wall -Wextra -Werror -I"$here/stubs" -I"$src" \
   -o "$out/test_touch" "$here/test_touch.c" "$src/touch.c" "$src/crc32.c" \
   "$src/screen.c" "$src/fonts.c" "$here/stubs/art_stub.c" -lm
"$out/test_touch"

# Render the screen layouts as PPM images in $out, checking that redrawing
# only the progress rows matches a full redraw
cc -std=c99 -Wall -Wextra -Werror -I"$here/stubs" -I"$src" \
   -o "$out/render_screen" "$here/render_screen.c" "$src/screen.c" "$src/fonts.c" \
   "$here/stubs/art_stub.c" -lm
"$out/render_screen" "$out"

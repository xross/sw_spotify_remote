#!/usr/bin/env python3
# Copyright 2026 XMOS LIMITED.
# This Software is subject to the terms of the XMOS Public Licence: Version 1.
"""
Make the README screenshot, doc/images/now_playing.png, from the host
renders of the screen (tests/host/run.sh): the 320 x 240 and 240 x 240
layouts side by side, each in a bezel, at twice their size.

    python3 tools/make_screenshot.py

Needs a C compiler; uses only the Python standard library.
"""

import os
import pathlib
import struct
import subprocess
import tempfile
import zlib

ROOT = pathlib.Path(__file__).resolve().parent.parent
OUTPUT = ROOT / "doc" / "images" / "now_playing.png"
SCALE = 2
BEZEL = 14              # Pixels of bezel around each screen, after scaling
GAP = 48                # Between the two screens
MARGIN = 32
BACKGROUND = (246, 246, 248)
BEZEL_COLOUR = (28, 28, 32)


def read_ppm(path):
    data = path.read_bytes()
    parts = data.split(maxsplit=4)
    assert parts[0] == b"P6" and parts[3] == b"255", f"{path}: not an 8-bit PPM"
    width, height = int(parts[1]), int(parts[2])
    pixels = parts[4]
    return width, height, [[tuple(pixels[(y * width + x) * 3:(y * width + x) * 3 + 3])
                            for x in range(width)] for y in range(height)]


def write_png(path, width, height, rows):
    raw = b"".join(b"\x00" + bytes(c for pixel in row for c in pixel) for row in rows)

    def chunk(kind, body):
        return (struct.pack(">I", len(body)) + kind + body +
                struct.pack(">I", zlib.crc32(kind + body) & 0xFFFFFFFF))

    png = (b"\x89PNG\r\n\x1a\n" +
           chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)) +
           chunk(b"IDAT", zlib.compress(raw, 9)) +
           chunk(b"IEND", b""))
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(png)


def main():
    with tempfile.TemporaryDirectory() as tmp:
        env = dict(os.environ, TMPDIR=tmp)
        subprocess.run([str(ROOT / "tests" / "host" / "run.sh")], env=env, check=True,
                       stdout=subprocess.DEVNULL)
        out = pathlib.Path(tmp) / "sw_spotify_remote_host_tests"
        screens = [read_ppm(out / "readme_320x240.ppm"), read_ppm(out / "readme_240x240.ppm")]

    frame_w = [w * SCALE + 2 * BEZEL for w, _, _ in screens]
    frame_h = max(h * SCALE + 2 * BEZEL for _, h, _ in screens)
    width = 2 * MARGIN + sum(frame_w) + GAP * (len(screens) - 1)
    height = 2 * MARGIN + frame_h
    image = [[BACKGROUND] * width for _ in range(height)]

    x0 = MARGIN
    for (w, h, pixels), fw in zip(screens, frame_w):
        fh = h * SCALE + 2 * BEZEL
        y0 = MARGIN + (frame_h - fh) // 2
        for y in range(fh):
            for x in range(fw):
                # Rounded bezel corners
                corner = BEZEL
                cx = min(x, fw - 1 - x)
                cy = min(y, fh - 1 - y)
                if cx < corner and cy < corner and (corner - cx) ** 2 + (corner - cy) ** 2 > corner ** 2:
                    continue
                image[y0 + y][x0 + x] = BEZEL_COLOUR
        for y in range(h * SCALE):
            for x in range(w * SCALE):
                image[y0 + BEZEL + y][x0 + BEZEL + x] = pixels[y // SCALE][x // SCALE]
        x0 += fw + GAP

    write_png(OUTPUT, width, height, image)
    print(f"Wrote {OUTPUT.relative_to(ROOT)}: {width} x {height}")


if __name__ == "__main__":
    main()

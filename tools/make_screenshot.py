#!/usr/bin/env python3
# Copyright 2026 XMOS LIMITED.
# This Software is subject to the terms of the XMOS Public Licence: Version 1.
"""
Make the README screenshots from the host renders of the screen
(tests/host/run.sh), each screen in a bezel, at twice its size:

* doc/images/now_playing.png: the 320 x 240 and 240 x 240 layouts side by side
* doc/images/status_screens.png: the status screens at 320 x 240, two by two

    python3 tools/make_screenshot.py

Needs a C compiler; uses only the Python standard library.
"""

import os
import pathlib
import re
import struct
import subprocess
import tempfile
import zlib

ROOT = pathlib.Path(__file__).resolve().parent.parent
IMAGES = ROOT / "doc" / "images"
SCALE = 2
BEZEL = 14              # Pixels of bezel around each screen, after scaling
GAP = 48                # Between the two screens
MARGIN = 32
BACKGROUND = (246, 246, 248)
BEZEL_COLOUR = (28, 28, 32)


def read_ppm(path):
    data = path.read_bytes()
    # One whitespace byte ends the header: the pixels can start with a byte
    # that is a whitespace character
    header = re.match(rb"P6\s+(\d+)\s+(\d+)\s+255\s", data)
    assert header, f"{path}: not an 8-bit PPM"
    width, height = int(header.group(1)), int(header.group(2))
    pixels = data[header.end():]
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


def compose(screens, columns, output):
    """Lay out the screens in rows of columns, each in a bezel."""
    frame_w = max(w for w, _, _ in screens) * SCALE + 2 * BEZEL
    frame_h = max(h for _, h, _ in screens) * SCALE + 2 * BEZEL
    rows = (len(screens) + columns - 1) // columns
    width = 2 * MARGIN + columns * frame_w + GAP * (columns - 1)
    height = 2 * MARGIN + rows * frame_h + GAP * (rows - 1)
    image = [[BACKGROUND] * width for _ in range(height)]

    for i, (w, h, pixels) in enumerate(screens):
        fw, fh = w * SCALE + 2 * BEZEL, h * SCALE + 2 * BEZEL
        x0 = MARGIN + (i % columns) * (frame_w + GAP) + (frame_w - fw) // 2
        y0 = MARGIN + (i // columns) * (frame_h + GAP) + (frame_h - fh) // 2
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

    write_png(output, width, height, image)
    print(f"Wrote {output.relative_to(ROOT)}: {width} x {height}")


def main():
    with tempfile.TemporaryDirectory() as tmp:
        env = dict(os.environ, TMPDIR=tmp)
        subprocess.run([str(ROOT / "tests" / "host" / "run.sh")], env=env, check=True,
                       stdout=subprocess.DEVNULL)
        out = pathlib.Path(tmp) / "sw_spotify_remote_host_tests"
        playing = [read_ppm(out / "readme_320x240.ppm"), read_ppm(out / "readme_240x240.ppm")]
        status = [read_ppm(out / f"{name}_320x240.ppm")
                  for name in ("wifi", "connecting", "idle", "error")]

    compose(playing, 2, IMAGES / "now_playing.png")
    compose(status, 2, IMAGES / "status_screens.png")


if __name__ == "__main__":
    main()

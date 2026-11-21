#!/usr/bin/env python3
"""Create original geometric UWP launcher icons without any game artwork."""
from pathlib import Path
import argparse
import struct
import zlib

ASSETS = {
    "Square150x150Logo.png": (150, 150),
    "Square44x44Logo.png": (44, 44),
    "StoreLogo.png": (50, 50),
    "SplashScreen.png": (620, 300),
}

def chunk(name, content):
    data = name + content
    return struct.pack(">I", len(content)) + data + struct.pack(">I", zlib.crc32(data))

def image(width, height):
    if not (1 <= width <= 1024 and 1 <= height <= 1024):
        raise ValueError("invalid dimensions")
    pixels = bytearray()
    for y in range(height):
        pixels.append(0)
        for x in range(width):
            # Original abstract diamond, no Spider-Man symbols or artwork.
            dx, dy = abs(2 * x - width), abs(2 * y - height)
            pixels.extend((65, 161, 196) if dx + dy < min(width, height) // 2
                          else (20, 35, 59))
    return (b"\x89PNG\r\n\x1a\n" +
            chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(pixels, 9)) +
            chunk(b"IEND", b""))

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    args.destination.mkdir(parents=True, exist_ok=True)
    for filename, size in ASSETS.items():
        (args.destination / filename).write_bytes(image(*size))
    print("SPIDERUWP_LAUNCHER_ICONS_OK", len(ASSETS))

if __name__ == "__main__":
    main()

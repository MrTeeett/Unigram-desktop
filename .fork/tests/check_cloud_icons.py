#!/usr/bin/env python3
"""Check Desktop cloud icon mask coverage without compiling or Qt bindings."""
from pathlib import Path
import struct
import xml.etree.ElementTree as ET
import zlib

ROOT = Path(__file__).resolve().parents[2]
ICONS = ROOT / "Telegram/Resources/icons/unigram"


def png_blue(path):
    data = path.read_bytes()
    assert data[:8] == b"\x89PNG\r\n\x1a\n", path
    offset, compressed = 8, bytearray()
    while offset < len(data):
        size = struct.unpack_from(">I", data, offset)[0]
        tag, payload = data[offset + 4:offset + 8], data[offset + 8:offset + 8 + size]
        if tag == b"IHDR":
            width, height, depth, kind, compression, filtering, interlace = struct.unpack(">IIBBBBB", payload)
            assert depth == 8 and kind in (2, 6) and (compression, filtering, interlace) == (0, 0, 0), path
        elif tag == b"IDAT":
            compressed.extend(payload)
        offset += size + 12
    pixels = 3 if kind == 2 else 4
    stride = width * pixels
    raw = zlib.decompress(compressed)
    assert len(raw) == height * (stride + 1), path
    previous, blue = bytearray(stride), []
    for y in range(height):
        start = y * (stride + 1)
        mode, row = raw[start], bytearray(raw[start + 1:start + 1 + stride])
        for x in range(stride):
            left = row[x - pixels] if x >= pixels else 0
            up = previous[x]
            corner = previous[x - pixels] if x >= pixels else 0
            if mode == 1:
                predictor = left
            elif mode == 2:
                predictor = up
            elif mode == 3:
                predictor = (left + up) // 2
            elif mode == 4:
                guess = left + up - corner
                distances = (abs(guess - left), abs(guess - up), abs(guess - corner))
                predictor = (left, up, corner)[distances.index(min(distances))]
            else:
                assert mode == 0, path
                predictor = 0
            row[x] = (row[x] + predictor) & 255
        blue.extend(row[2::pixels])
        previous = row
    return width, height, blue


for stem, side in (("cloud", 24), ("cloud_hero", 72)):
    for suffix, scale in (("", 1), ("@2x", 2), ("@3x", 3)):
        path = ICONS / (stem + suffix + ".png")
        width, height, coverage = png_blue(path)
        assert (width, height) == (side * scale, side * scale), path
        assert max(coverage) == 255 and min(coverage) == 0, f"Invisible or solid icon mask: {path}"
        assert 0 < sum(value > 0 for value in coverage) < width * height // 2, path
svg = ET.parse(ICONS / "cloud.svg")
paths = list(svg.iter("{http://www.w3.org/2000/svg}path"))
assert paths and all(path.get("fill") == "white" and path.get("d") for path in paths)
print("Desktop cloud icon masks: visible coverage at 1x/2x/3x and white SVG mask")

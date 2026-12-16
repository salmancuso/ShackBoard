#!/usr/bin/env python3
"""Convert rendered 1024x600 RGB565 frames to PNG so you can see what the firmware draws.

Uses Pillow (pip install pillow), and numpy if present for speed. Without Pillow it just
says so: the screenshots are a convenience, not part of the tests.
"""
import struct
import sys

try:
    from PIL import Image
except ImportError:
    print("raw2png: Pillow not installed (pip install pillow); skipping screenshots")
    sys.exit(0)
try:
    import numpy as np
except ImportError:
    np = None

W, H = 1024, 600
for p in sys.argv[1:]:
    data = open(p, "rb").read()
    if np is not None:
        a = np.frombuffer(data, dtype="<u2").reshape(H, W)
        rgb = np.dstack([((a >> 11) & 31) * 255 // 31, ((a >> 5) & 63) * 255 // 63, (a & 31) * 255 // 31])
        im = Image.fromarray(rgb.astype("uint8"))
    else:
        px = struct.unpack("<%dH" % (W * H), data)
        out = bytearray()
        for v in px:
            out += bytes(((v >> 11 & 31) * 255 // 31, (v >> 5 & 63) * 255 // 63, (v & 31) * 255 // 31))
        im = Image.frombytes("RGB", (W, H), bytes(out))
    im.save(p[:-4] + ".png")
    print("wrote", p[:-4] + ".png")

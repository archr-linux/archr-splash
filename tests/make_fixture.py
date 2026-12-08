#!/usr/bin/env python3
# Writes tests/tiny.anim and tests/tiny-frames.bin (the frames it holds,
# RGB565, back to back) for tests/test_core.c.
import os
import sys

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(here, "..", "tools"))
from encode_anim import encode_frames  # noqa: E402

W, H = 8, 4
a = bytes((i * 7) & 0xFF for i in range(W * H * 2))
b = bytearray(a)
b[10] ^= 0xFF
b[40] ^= 0x0F
c = bytearray(b)
c[62] = 7
d = bytearray(c)
d[0] = 1
frames = [a, bytes(b), bytes(c), bytes(d)]
encode_frames(frames, W, H, intro=2, loop=2, fps=25, out=os.path.join(here, "tiny.anim"))
with open(os.path.join(here, "tiny-frames.bin"), "wb") as f:
    for fr in frames:
        f.write(fr)

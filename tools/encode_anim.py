#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0
# Copyright (C) 2026-present ArchR (https://github.com/archr-linux/Arch-R)
"""Encode rendered splash frames into an .anim file (v2).

Header, little-endian, 26 bytes:
  "ARAN", u8 version=2, u8 fps, u16 width, u16 height,
  u16 intro_frames, u16 loop_frames, u32 reserved=0,
  u32 intro_zsize, u32 loop_zsize
Then two zstd streams (level 19): the intro records, then the loop records.
The first record of each holds every pixel; each later record holds only
the pixels that differ from the frame before it, so the loop restarts
cleanly from its own first record:
  u32 span_count, then spans: u16 y, u16 x, u16 len, len x u16 RGB565

  encode_anim.py FRAMESDIR OUT.anim [--fps 25] [--dither]
FRAMESDIR holds intro-NNNN.png and loop-NNNN.png (render-frames.mjs).
"""
import argparse
import glob
import os
import struct

MAGIC = b"ARAN"
HEADER = struct.Struct("<4sBBHHHHIII")
LEVEL = 19
GAP = 4  # unchanged pixels a span may swallow to save a span header


def _spans(prev, cur, width, height):
    """Changed runs per row as (y, x, len); prev None means every pixel."""
    spans = []
    for y in range(height):
        row = y * width
        if prev is None:
            spans.append((y, 0, width))
            continue
        x = 0
        while x < width:
            i = (row + x) * 2
            if cur[i:i + 2] == prev[i:i + 2]:
                x += 1
                continue
            start = x
            last = x
            x += 1
            while x < width:
                j = (row + x) * 2
                if cur[j:j + 2] != prev[j:j + 2]:
                    last = x
                elif x - last > GAP:
                    break
                x += 1
            spans.append((y, start, last - start + 1))
            x = last + 1
    return spans


def _records(frames, width, height):
    """Delta records of a frame run; the first one is a key frame."""
    out = bytearray()
    prev = None
    for cur in frames:
        spans = _spans(prev, cur, width, height)
        out += struct.pack("<I", len(spans))
        for y, x, n in spans:
            out += struct.pack("<HHH", y, x, n)
            i = (y * width + x) * 2
            out += cur[i:i + n * 2]
        prev = cur
    return bytes(out)


def encode_frames(frames, width, height, intro, loop, fps, out):
    """frames: RGB565 little-endian byte strings, intro first then loop."""
    import zstandard

    assert len(frames) == intro + loop
    zc = zstandard.ZstdCompressor(level=LEVEL)
    zi = zc.compress(_records(frames[:intro], width, height))
    zl = zc.compress(_records(frames[intro:], width, height))
    with open(out, "wb") as f:
        f.write(HEADER.pack(MAGIC, 2, fps, width, height, intro, loop, 0, len(zi), len(zl)))
        f.write(zi)
        f.write(zl)


def _streams(path):
    import zstandard

    data = open(path, "rb").read()
    magic, ver, fps, w, h, intro, loop, _, zi, zl = HEADER.unpack_from(data, 0)
    assert magic == MAGIC and ver == 2
    zd = zstandard.ZstdDecompressor()
    a = HEADER.size
    return w, h, (intro, zd.decompress(data[a:a + zi])), (loop, zd.decompress(data[a + zi:a + zi + zl]))


def _parse(raw, count):
    """Records of a decompressed stream as (span_count, [(y, x, n, px)])."""
    pos = 0
    recs = []
    for _ in range(count):
        (n,) = struct.unpack_from("<I", raw, pos)
        pos += 4
        spans = []
        for _ in range(n):
            y, x, ln = struct.unpack_from("<HHH", raw, pos)
            pos += 6
            spans.append((y, x, ln, raw[pos:pos + ln * 2]))
            pos += ln * 2
        recs.append((n, spans))
    return recs


def loop_records(path):
    """The loop's records (tests)."""
    _, _, _, (loop, raw) = _streams(path)
    return _parse(raw, loop)


def decode_anim(path):
    """Every frame of an .anim file as RGB565 byte strings (tests)."""
    w, h, (intro, ri), (loop, rl) = _streams(path)
    frame = bytearray(w * h * 2)
    frames = []
    for _, spans in _parse(ri, intro) + _parse(rl, loop):
        for y, x, n, px in spans:
            i = (y * w + x) * 2
            frame[i:i + n * 2] = px
        frames.append(bytes(frame))
    return frames


# 4x4 ordered dither: the threshold depends only on the pixel position, so
# a pixel that did not change in the source does not change in RGB565 and
# the delta records stay as small as without dithering.
BAYER4 = (0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5)


def rgb_to_rgb565(rgb, width, height, dither=False):
    """RGB888 bytes to RGB565 little-endian. With dither, slow gradients get
    an ordered dither instead of bands; pixels of the corner colour (the
    ground the player paints around the art) are truncated as before, so
    the ground stays one flat colour."""
    out = bytearray(width * height * 2)
    ground = rgb[0:3]
    i = 0
    for y in range(height):
        row = (y & 3) * 4
        for x in range(width):
            r, g, b = rgb[i * 3], rgb[i * 3 + 1], rgb[i * 3 + 2]
            if dither and rgb[i * 3:i * 3 + 3] != ground:
                t = (BAYER4[row + (x & 3)] + 0.5) / 16
                r5 = min(31, int(r / 8 + t))
                g6 = min(63, int(g / 4 + t))
                b5 = min(31, int(b / 8 + t))
            else:
                r5, g6, b5 = r >> 3, g >> 2, b >> 3
            struct.pack_into("<H", out, i * 2, (r5 << 11) | (g6 << 5) | b5)
            i += 1
    return bytes(out)


def png_to_rgb565(path, dither=False):
    from PIL import Image

    img = Image.open(path).convert("RGB")
    return img.width, img.height, rgb_to_rgb565(img.tobytes(), img.width, img.height, dither)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("framesdir")
    ap.add_argument("out")
    ap.add_argument("--fps", type=int, default=25)
    ap.add_argument("--dither", action="store_true", help="ordered dither for gradients")
    a = ap.parse_args()
    intro = sorted(glob.glob(os.path.join(a.framesdir, "intro-*.png")))
    loop = sorted(glob.glob(os.path.join(a.framesdir, "loop-*.png")))
    frames = []
    w = h = 0
    for p in intro + loop:
        w, h, px = png_to_rgb565(p, a.dither)
        frames.append(px)
    encode_frames(frames, w, h, len(intro), len(loop), a.fps, a.out)
    print(f"{a.out}: {w}x{h}, {len(intro)}+{len(loop)} frames, {os.path.getsize(a.out)} bytes")


if __name__ == "__main__":
    main()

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

  encode_anim.py FRAMESDIR OUT.anim [--fps 25]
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


def png_to_rgb565(path):
    from PIL import Image

    img = Image.open(path).convert("RGB")
    out = bytearray(img.width * img.height * 2)
    for i, (r, g, b) in enumerate(img.get_flattened_data()):
        struct.pack_into("<H", out, i * 2, ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3))
    return img.width, img.height, bytes(out)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("framesdir")
    ap.add_argument("out")
    ap.add_argument("--fps", type=int, default=25)
    a = ap.parse_args()
    intro = sorted(glob.glob(os.path.join(a.framesdir, "intro-*.png")))
    loop = sorted(glob.glob(os.path.join(a.framesdir, "loop-*.png")))
    frames = []
    w = h = 0
    for p in intro + loop:
        w, h, px = png_to_rgb565(p)
        frames.append(px)
    encode_frames(frames, w, h, len(intro), len(loop), a.fps, a.out)
    print(f"{a.out}: {w}x{h}, {len(intro)}+{len(loop)} frames, {os.path.getsize(a.out)} bytes")


if __name__ == "__main__":
    main()

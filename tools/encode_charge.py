#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0
# Copyright (C) 2026-present ArchR (https://github.com/archr-linux/Arch-R)
"""Render the charging screen (archr-charge) for one art size into a .chg file.

  encode_charge.py SVG FONT SIZE OUT.chg

SVG is assets/charge.svg: ten groups charge-10 ... charge-100 on a 128x128
view box, one per battery stage, made to be shown one at a time. Each stage
is rendered SIZE x SIZE with rsvg-convert (crisp edges: the art is pixel
art; the bolt's glow is a blur) and laid on black, the charging screen's
ground. FONT is Inter SemiBold: the texts "0%" ... "100%" are rendered at
the size that goes with SIZE, as 8-bit coverage, so the player only blends
#9aa3ad over black and needs no font code.

The approved mock-up fixes two sizes: art 320 on 640x480 (text 30 px, base
line 367 px below the art's top) and art 512 on 1024x768 (46.08 px, 586 px).
Other sizes follow the straight line through those two points.

File, little-endian:
  "ARCHRCHG", u32 version=1, u32 size, i32 baseline (from the art's top),
  u32 stages=10, 10 x (u32 offset, u32 zsize), u32 text offset, u32 text zsize
Then zstd frames (level 19): stage n (charge-(n+1)*10) is size x size
XRGB8888; the text block is 101 x (i16 dx, i16 dy, u16 w, u16 h), then the
101 coverage bitmaps back to back. (dx, dy) is the bitmap's top-left corner
from the text's anchor: centred on x, on the base line in y.
"""
import os
import re
import struct
import subprocess
import sys
import tempfile

import numpy as np
import zstandard
from PIL import Image, ImageDraw, ImageFont

STAGES = list(range(10, 101, 10))


def font_px(size):
    return 30 + (size - 320) * 16.08 / 192


def baseline(size):
    return int(round(367 + (size - 320) * 219 / 192))


def stage_svg(svg, stage):
    """The art with only charge-<stage> shown (and no animation)."""
    s = re.sub(r'<animate[^>]*/>', '', svg)
    return re.sub(r'(<g id="charge-(\d+)"[^>]*visibility=")[a-z]+"',
                  lambda m: m.group(1) + ('visible' if int(m.group(2)) == stage else 'hidden') + '"',
                  s)


def render_stage(svg, stage, size, work):
    src = os.path.join(work, 's%d.svg' % stage)
    png = os.path.join(work, 's%d-%d.png' % (stage, size))
    with open(src, 'w') as f:
        f.write(stage_svg(svg, stage))
    subprocess.run(['rsvg-convert', '-w', str(size), '-h', str(size), src, '-o', png], check=True)
    a = np.asarray(Image.open(png).convert('RGBA')).astype(np.float64)
    rgb = np.round(a[..., :3] * a[..., 3:4] / 255).astype(np.uint32)
    px = 0xff000000 | (rgb[..., 0] << 16) | (rgb[..., 1] << 8) | rgb[..., 2]
    return px.astype('<u4').tobytes()


def render_texts(font_path, size):
    font = ImageFont.truetype(font_path, font_px(size))
    heads, maps = [], []
    for i in range(101):
        text = '%d%%' % i
        w, h = size * 2, size
        cx, by = w // 2, h * 3 // 4
        im = Image.new('L', (w, h), 0)
        ImageDraw.Draw(im).text((cx, by), text, font=font, fill=255, anchor='ms')
        box = im.getbbox()
        if box is None:
            raise SystemExit('nothing drawn for %r' % text)
        crop = im.crop(box)
        heads.append(struct.pack('<hhHH', box[0] - cx, box[1] - by, crop.width, crop.height))
        maps.append(crop.tobytes())
    return b''.join(heads) + b''.join(maps)


def main():
    if len(sys.argv) != 5:
        raise SystemExit(__doc__)
    svg_path, font_path, size, out = sys.argv[1], sys.argv[2], int(sys.argv[3]), sys.argv[4]
    svg = open(svg_path).read()
    for st in STAGES:
        if 'id="charge-%d"' % st not in svg:
            raise SystemExit('%s: no group charge-%d' % (svg_path, st))
    z = zstandard.ZstdCompressor(level=19)
    with tempfile.TemporaryDirectory() as work:
        blobs = [z.compress(render_stage(svg, st, size, work)) for st in STAGES]
    blobs.append(z.compress(render_texts(font_path, size)))
    head_len = 8 + 4 * 4 + 8 * len(STAGES) + 8
    table, off = b'', head_len
    for b in blobs:
        table += struct.pack('<II', off, len(b))
        off += len(b)
    head = b'ARCHRCHG' + struct.pack('<IIiI', 1, size, baseline(size), len(STAGES)) + table
    assert len(head) == head_len
    with open(out + '.tmp', 'wb') as f:
        f.write(head)
        for b in blobs:
            f.write(b)
    os.replace(out + '.tmp', out)


if __name__ == '__main__':
    main()

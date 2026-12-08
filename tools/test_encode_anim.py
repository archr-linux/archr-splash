import os
import struct
import sys

import pytest

sys.path.insert(0, os.path.dirname(__file__))
from encode_anim import decode_anim, encode_frames, loop_records  # noqa: E402

ASSETS = os.path.join(os.path.dirname(__file__), "..", "assets")


def frames_8x4():
    a = bytes(range(64))
    b = bytearray(a)
    b[10] ^= 0xFF
    b[40] ^= 0x0F
    c = bytearray(b)
    c[63] = 7
    return [a, bytes(b), bytes(c)]


def test_roundtrip(tmp_path):
    frames = frames_8x4()
    out = tmp_path / "t.anim"
    encode_frames(frames, 8, 4, intro=2, loop=1, fps=25, out=str(out))
    assert decode_anim(str(out)) == frames


def test_header(tmp_path):
    out = tmp_path / "t.anim"
    encode_frames(frames_8x4(), 8, 4, intro=2, loop=1, fps=25, out=str(out))
    head = open(out, "rb").read(26)
    magic, ver, fps, w, h, intro, loop, res, zi, zl = struct.unpack("<4sBBHHHHIII", head)
    assert (magic, ver, fps, w, h, intro, loop, res) == (b"ARAN", 2, 25, 8, 4, 2, 1, 0)
    assert zi > 0 and zl > 0
    assert os.path.getsize(out) == 26 + zi + zl


def test_loop_starts_with_key_frame(tmp_path):
    # The loop restarts from its first record, so that record must not
    # depend on the frame before it.
    frames = frames_8x4()
    out = tmp_path / "t.anim"
    encode_frames(frames, 8, 4, intro=1, loop=2, fps=25, out=str(out))
    recs = loop_records(str(out))
    assert recs[0][0] == 4  # span_count: one full row per line



def test_size_budget():
    path = os.path.join(ASSETS, "odyssey-640.anim")
    if not os.path.exists(path):
        pytest.skip("assets not generated yet")
    assert os.path.getsize(path) <= 4 * 1024 * 1024

import os
import struct
import sys

import pytest

sys.path.insert(0, os.path.dirname(__file__))
from encode_anim import decode_anim, encode_frames, loop_records, rgb_to_rgb565  # noqa: E402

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



def _unpack565(px):
    return [struct.unpack_from("<H", px, i)[0] for i in range(0, len(px), 2)]


def _expand(v):
    r, g, b = (v >> 11) & 31, (v >> 5) & 63, v & 31
    return (r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2)


def test_dither_keeps_ground_flat():
    # The corner colour is the ground the player paints around the art:
    # every pixel of that colour must quantize to the same value.
    w, h = 16, 4
    rgb = bytes((1, 5, 25) * (w * h))
    px = _unpack565(rgb_to_rgb565(rgb, w, h, dither=True))
    assert len(set(px)) == 1
    assert px[0] == (0 << 11) | (1 << 5) | 3  # plain truncation


def test_dither_smooths_a_dark_ramp():
    # A slow ramp (the radial background) bands in RGB565; dithered, the
    # average of each 4x4 block follows the source more closely.
    w, h = 64, 4
    ground = (0, 0, 0)
    rgb = bytearray()
    for y in range(h):
        for x in range(w):
            v = 4 + x // 4  # 8-bit 4..19, under 3 RGB565 green steps
            rgb += bytes((v, v, v)) if (x, y) != (0, 0) else bytes(ground)
    plain = _unpack565(rgb_to_rgb565(bytes(rgb), w, h, dither=False))
    dith = _unpack565(rgb_to_rgb565(bytes(rgb), w, h, dither=True))

    def err(px):
        e = 0.0
        for bx in range(1, w // 4):
            src = 4 + bx
            got = sum(_expand(px[y * w + bx * 4 + i])[1] for y in range(4) for i in range(4)) / 16
            e += abs(got - src)
        return e

    assert err(dith) < err(plain) / 2


def test_dither_depends_only_on_position():
    # Unchanged pixels must stay unchanged between frames, or "draw only
    # what changed" breaks: one changed source pixel, one changed span.
    w, h = 16, 8
    a = bytearray()
    for y in range(h):
        for x in range(w):
            a += bytes((10 + x, 32 - y, 65 - x))
    b = bytearray(a)
    b[(3 * w + 5) * 3] = 200
    fa = rgb_to_rgb565(bytes(a), w, h, dither=True)
    fb = rgb_to_rgb565(bytes(b), w, h, dither=True)
    diff = [i for i in range(w * h) if fa[i * 2:i * 2 + 2] != fb[i * 2:i * 2 + 2]]
    assert diff == [3 * w + 5]


ART_WIDTHS = (480, 640, 720, 1024)
INTRO, LOOP = 120, 75  # 4.8 s then a 3 s loop, 25 fps


def _asset(w):
    path = os.path.join(ASSETS, f"archeros-{w}.anim")
    if not os.path.exists(path):
        pytest.fail(f"{path} missing (tools/build-assets.sh)")
    return path


@pytest.mark.parametrize("w", ART_WIDTHS)
def test_asset_header(w):
    head = open(_asset(w), "rb").read(26)
    magic, ver, fps, aw, ah, intro, loop, _, _, _ = struct.unpack("<4sBBHHHHIII", head)
    assert (magic, ver, fps) == (b"ARAN", 2, 25)
    assert (aw, ah) == (w, (w * 9 // 16) & ~1)  # layout.c art box
    assert (intro, loop) == (INTRO, LOOP)


@pytest.mark.parametrize("w", ART_WIDTHS)
def test_asset_one_ground_colour(w):
    # The art's border is one colour in every frame: the player paints the
    # rest of the screen with frame[0], so the radial background must fade
    # into it before the edge of the box.
    path = _asset(w)
    h = (w * 9 // 16) & ~1
    for fr in decode_anim(path)[:: 5]:
        px = _unpack565(fr)
        border = set(px[:w]) | set(px[-w:]) | {px[y * w] for y in range(h)} | {px[y * w + w - 1] for y in range(h)}
        assert border == {px[0]}


@pytest.mark.parametrize("w", ART_WIDTHS)
def test_asset_clear_of_status_band(w):
    # The player writes the boot step and bar near the bottom of the screen;
    # on 16:9 panels (854x480, 1280x720) that band covers the last ~3 % of
    # the art box, so nothing may move there.
    path = _asset(w)
    h = (w * 9 // 16) & ~1
    first = h - (h * 5 + 99) // 100
    frames = decode_anim(path)
    ground = frames[0][:2]
    for fr in frames:
        tail = fr[first * w * 2:]
        assert tail == ground * (len(tail) // 2)


def test_asset_loop_only_pulses_the_dots():
    # After the intro only the loading dots move: the loop's changes stay in
    # a thin band, so the player redraws a few rows per frame.
    frames = decode_anim(_asset(640))
    loop = frames[INTRO:]
    rows = set()
    for a, b in zip(loop, loop[1:] + loop[:1]):
        for y in range(360):
            if a[y * 1280:(y + 1) * 1280] != b[y * 1280:(y + 1) * 1280]:
                rows.add(y)
    assert rows and max(rows) - min(rows) < 360 * 4 // 100


@pytest.mark.parametrize("w", ART_WIDTHS)
def test_size_budget(w):
    assert os.path.getsize(_asset(w)) <= 4 * 1024 * 1024

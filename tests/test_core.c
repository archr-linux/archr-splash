// SPDX-License-Identifier: GPL-2.0
// Copyright (C) 2026-present ArchR (https://github.com/archr-linux/Arch-R)
//
// Host tests for the splash core: .anim decoding, layout and text.
// Run from the repository root: make test
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "anim.h"
#include "layout.h"
#include "pick.h"
#include "text.h"

static int failures;
#define CHECK(cond)                                                            \
	do {                                                                   \
		if (!(cond)) {                                                 \
			fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, \
				__LINE__, #cond);                              \
			failures++;                                            \
		}                                                              \
	} while (0)

static uint8_t *read_all(const char *path, long *len)
{
	FILE *f = fopen(path, "rb");
	if (!f)
		return NULL;
	fseek(f, 0, SEEK_END);
	*len = ftell(f);
	fseek(f, 0, SEEK_SET);
	uint8_t *buf = malloc(*len);
	if (fread(buf, 1, *len, f) != (size_t)*len) {
		free(buf);
		buf = NULL;
	}
	fclose(f);
	return buf;
}

static void test_anim_roundtrip(void)
{
	struct anim a;
	long n;
	uint8_t *want = read_all("tests/tiny-frames.bin", &n);
	CHECK(want != NULL);
	CHECK(anim_open("tests/tiny.anim", &a) == 0);
	CHECK(a.width == 8 && a.height == 4 && a.fps == 25);
	CHECK(a.intro_frames == 2 && a.loop_frames == 2);
	uint16_t frame[32];
	size_t fsz = sizeof(frame);
	/* intro 0, intro 1, loop 0, loop 1, then the loop again */
	int order[] = {0, 1, 2, 3, 2, 3, 2};
	for (int i = 0; i < 7; i++) {
		CHECK(anim_next(&a, frame) == 0);
		CHECK(memcmp(frame, want + order[i] * fsz, fsz) == 0);
	}
	anim_close(&a);
	free(want);
}

static void test_anim_dirty_rows(void)
{
	/* frame 1 differs from frame 0 at pixels 5 (row 0) and 20 (row 2) */
	struct anim a;
	uint16_t frame[32];
	CHECK(anim_open("tests/tiny.anim", &a) == 0);
	CHECK(anim_next(&a, frame) == 0);
	CHECK(a.dirty_y0 == 0 && a.dirty_y1 == 4); /* key frame: all rows */
	CHECK(anim_next(&a, frame) == 0);
	CHECK(a.dirty_y0 == 0 && a.dirty_y1 == 3);
	anim_close(&a);
}

static void test_anim_frames_due(void)
{
	/* 25 fps: a frame every 40 ms; the first one is due at once */
	CHECK(anim_frames_due(0, 25) == 1);
	CHECK(anim_frames_due(39999999LL, 25) == 1);
	CHECK(anim_frames_due(40000000LL, 25) == 2);
	CHECK(anim_frames_due(4000000000LL, 25) == 101);
	CHECK(anim_frames_due(-5, 25) == 1);
}

static void test_anim_advance_skips(void)
{
	/* late by two frames: the third frame lands, dirty rows of all three */
	long n;
	uint8_t *want = read_all("tests/tiny-frames.bin", &n);
	CHECK(want != NULL);
	struct anim a;
	uint16_t frame[32];
	size_t fsz = sizeof(frame);
	CHECK(anim_open("tests/tiny.anim", &a) == 0);
	CHECK(anim_next(&a, frame) == 0);
	CHECK(anim_advance(&a, frame, 2) == 0); /* intro 1, then loop 0 */
	CHECK(memcmp(frame, want + 2 * fsz, fsz) == 0);
	CHECK(a.dirty_y0 == 0 && a.dirty_y1 >= 3);
	/* one frame behaves as anim_next; zero still moves one */
	CHECK(anim_advance(&a, frame, 1) == 0);
	CHECK(memcmp(frame, want + 3 * fsz, fsz) == 0);
	CHECK(anim_advance(&a, frame, 0) == 0);
	CHECK(memcmp(frame, want + 2 * fsz, fsz) == 0);
	anim_close(&a);
	free(want);
}

static void test_anim_truncated(void)
{
	long n;
	uint8_t *data = read_all("tests/tiny.anim", &n);
	CHECK(data != NULL);
	const char *cut = "tests/tiny-cut.anim";
	FILE *f = fopen(cut, "wb");
	fwrite(data, 1, n - 6, f);
	fclose(f);
	free(data);

	struct anim a;
	uint16_t frame[32];
	if (anim_open(cut, &a) == 0) {
		int bad = 0;
		for (int i = 0; i < 6; i++)
			if (anim_next(&a, frame) != 0)
				bad = 1;
		CHECK(bad);
		anim_close(&a);
	}
	remove(cut);
	CHECK(anim_open("tests/does-not-exist.anim", &a) == -1);
}

static void test_anim_path(void)
{
	char p[64];
	CHECK(anim_path(p, sizeof(p), "/usr/share/archr-splash", 640, 360) == 0);
	CHECK(strcmp(p, "/usr/share/archr-splash/archeros-640.anim") == 0);
	/* 4:3 art: the height is in the name */
	CHECK(anim_path(p, sizeof(p), "/usr/share/archr-splash", 640, 480) == 0);
	CHECK(strcmp(p, "/usr/share/archr-splash/archeros-640x480.anim") == 0);
	/* too small a buffer: no truncated path */
	CHECK(anim_path(p, 10, "/usr/share/archr-splash", 640, 360) == -1);
}

/* zoom = width * 1000 / view-box width (16:9: 1600, 4:3: 1440) */
static const struct art_size ART169[] = {
	{480, 270, 300}, {640, 360, 400}, {720, 404, 450}, {1024, 576, 640},
};
static const struct art_size ART[] = {
	{480, 270, 300}, {640, 360, 400}, {720, 404, 450}, {1024, 576, 640},
	{480, 360, 333}, {640, 480, 444}, {720, 540, 500}, {1024, 768, 711},
};

static void test_layout_pick(void)
{
	struct layout l = layout_pick(640, 480, 0, ART169, 4);
	CHECK(l.art_w == 640 && l.art_h == 360);
	CHECK(l.x0 == 0 && l.y0 == 60);
	CHECK(l.logical_w == 640 && l.logical_h == 480);

	l = layout_pick(854, 480, 0, ART169, 4);
	CHECK(l.art_w == 720 && l.art_h == 404 && l.x0 == 67 && l.y0 == 38);

	l = layout_pick(720, 720, 0, ART169, 4);
	CHECK(l.art_w == 720 && l.y0 == (720 - 404) / 2);

	l = layout_pick(480, 320, 0, ART169, 4);
	CHECK(l.art_w == 480 && l.art_h == 270 && l.y0 == 25);

	l = layout_pick(1024, 768, 0, ART169, 4);
	CHECK(l.art_w == 1024 && l.art_h == 576 && l.y0 == 96);

	l = layout_pick(320, 240, 0, ART169, 4);
	CHECK(l.art_w == 0); /* smaller than every art: ground only */
}

static void test_layout_pick_4x3(void)
{
	/* 4:3 panels get the 4:3 art: the logo is bigger */
	struct layout l = layout_pick(640, 480, 0, ART, 8);
	CHECK(l.art_w == 640 && l.art_h == 480 && l.x0 == 0 && l.y0 == 0);
	l = layout_pick(1024, 768, 0, ART, 8);
	CHECK(l.art_w == 1024 && l.art_h == 768 && l.y0 == 0);
	l = layout_pick(720, 720, 0, ART, 8);
	CHECK(l.art_w == 720 && l.art_h == 540 && l.y0 == 90);
	/* wide panels keep the 16:9 art when its logo is bigger */
	l = layout_pick(854, 480, 0, ART, 8);
	CHECK(l.art_w == 720 && l.art_h == 404);
	l = layout_pick(480, 320, 0, ART, 8);
	CHECK(l.art_w == 480 && l.art_h == 270);
	l = layout_pick(720, 1280, 90, ART, 8);
	CHECK(l.art_w == 1024 && l.art_h == 576);
}

static void test_layout_edge_row(void)
{
	/* The strip of the boot step takes the colour the art has at its left
	 * edge in the last row the strip leaves in sight. */
	struct layout l = layout_pick(640, 480, 0, ART, 8);
	CHECK(layout_edge_row(&l, 431) == 430);
	/* a square screen: the art ends above the strip */
	l = layout_pick(720, 720, 0, ART, 8);
	CHECK(layout_edge_row(&l, 638) == 539);
	/* a wide art on a 4:3 screen ends above it too */
	l = layout_pick(640, 480, 0, ART169, 4);
	CHECK(l.y0 == 60 && layout_edge_row(&l, 431) == 359);
	/* and never outside the art */
	CHECK(layout_edge_row(&l, 10) == 0);
}

static void test_layout_portrait(void)
{
	struct layout l = layout_pick(720, 1280, 90, ART169, 4);
	CHECK(l.logical_w == 1280 && l.logical_h == 720);
	CHECK(l.art_w == 1024 && l.art_h == 576);
	CHECK(l.x0 == 128 && l.y0 == 72);
	CHECK(l.rotation == 90);
}

static void test_text_fit(void)
{
	char in[201];
	memset(in, 'x', 200);
	in[200] = 0;
	char out[256];
	int w = text_fit(in, 640, 1, out, sizeof(out));
	size_t len = strlen(out);
	CHECK(w <= 640);
	CHECK(len >= 3 && strcmp(out + len - 3, "...") == 0);
	CHECK(w == (int)len * 8);

	w = text_fit("Starting services...", 640, 2, out, sizeof(out));
	CHECK(strcmp(out, "Starting services...") == 0);
	CHECK(w == 20 * 16);
}

static void test_text_draw(void)
{
	uint32_t fb[16 * 16];
	memset(fb, 0, sizeof(fb));
	text_draw(fb, 16, 0, 0, "I", 0xff6f8aa8, 1);
	int lit = 0;
	for (int i = 0; i < 16 * 16; i++)
		if (fb[i] == 0xff6f8aa8)
			lit++;
	CHECK(lit > 0);
	/* nothing drawn past the 8x16 cell */
	for (int y = 0; y < 16; y++)
		for (int x = 8; x < 16; x++)
			CHECK(fb[y * 16 + x] == 0);
}

/* DIR/NAME with the first n bytes of tests/tiny.anim (all when n is 0);
 * patch >= 0 overwrites that byte with v. */
static void put_anim(const char *dir, const char *name, long n, long patch, uint8_t v)
{
	long len;
	char path[256];
	uint8_t *data = read_all("tests/tiny.anim", &len);
	mkdir(dir, 0755);
	snprintf(path, sizeof(path), "%s/%s", dir, name);
	if (patch >= 0)
		data[patch] = v;
	FILE *f = fopen(path, "wb");
	fwrite(data, 1, n ? n : len, f);
	fclose(f);
	free(data);
}

static const struct art_size TINY[] = {{8, 4, 100}, {8, 6, 200}};

static void test_pick_anim(void)
{
	struct anim a;
	struct layout l;
	uint16_t frame[32];
	const char *dirs[] = {"tests/u", "tests/s"};
	long n;
	uint8_t *want = read_all("tests/tiny-frames.bin", &n);

	/* only the system's: it plays, from its first frame */
	remove("tests/u/archeros-8.anim");
	put_anim("tests/s", "archeros-8.anim", 0, -1, 0);
	CHECK(pick_anim(&a, &l, dirs, 2, 8, 8, 0, TINY, 2) == 0);
	CHECK(l.art_w == 8 && l.art_h == 4 && l.y0 == 2 && a.fps == 25);
	CHECK(anim_next(&a, frame) == 0 && memcmp(frame, want, sizeof(frame)) == 0);
	anim_close(&a);

	/* replaced on disk once picked: what was checked is what plays */
	CHECK(pick_anim(&a, &l, dirs, 2, 8, 8, 0, TINY, 2) == 0);
	remove("tests/s/archeros-8.anim");
	put_anim("tests/s", "archeros-8.anim", 0, 6, 200);
	CHECK(a.width == 8 && anim_next(&a, frame) == 0);
	CHECK(memcmp(frame, want, sizeof(frame)) == 0);
	anim_close(&a);
	put_anim("tests/s", "archeros-8.anim", 0, -1, 0);

	/* the person's wins (told apart by its fps, byte 5) */
	put_anim("tests/u", "archeros-8.anim", 0, 5, 30);
	CHECK(pick_anim(&a, &l, dirs, 2, 8, 8, 0, TINY, 2) == 0 && a.fps == 30);
	anim_close(&a);

	/* the end missing, intro whole: it would stop at the loop */
	long size;
	free(read_all("tests/tiny.anim", &size));
	put_anim("tests/u", "archeros-8.anim", size - 1, 5, 30);
	CHECK(pick_anim(&a, &l, dirs, 2, 8, 8, 0, TINY, 2) == 0 && a.fps == 25);
	anim_close(&a);
	/* cut in the header, cut in the first frame, empty, another format,
	 * a size that is not the name's: the system's plays */
	long cuts[] = {20, 30};
	for (int i = 0; i < 2; i++) {
		put_anim("tests/u", "archeros-8.anim", cuts[i], 5, 30);
		CHECK(pick_anim(&a, &l, dirs, 2, 8, 8, 0, TINY, 2) == 0 && a.fps == 25);
		anim_close(&a);
	}
	fclose(fopen("tests/u/archeros-8.anim", "wb"));
	CHECK(pick_anim(&a, &l, dirs, 2, 8, 8, 0, TINY, 2) == 0 && a.fps == 25);
	anim_close(&a);
	put_anim("tests/u", "archeros-8.anim", 0, 0, 'X');
	CHECK(pick_anim(&a, &l, dirs, 2, 8, 8, 0, TINY, 2) == 0 && a.fps == 25);
	anim_close(&a);
	put_anim("tests/u", "archeros-8.anim", 0, 6, 16);
	CHECK(pick_anim(&a, &l, dirs, 2, 8, 8, 0, TINY, 2) == 0 && a.fps == 25);
	anim_close(&a);

	/* nothing plays: -1, and the screen's size for the text */
	remove("tests/s/archeros-8.anim");
	CHECK(pick_anim(&a, &l, dirs, 2, 8, 8, 0, TINY, 2) == -1);
	CHECK(l.art_w == 0 && l.logical_w == 8 && l.logical_h == 8);
	remove("tests/u/archeros-8.anim");
	rmdir("tests/u");
	rmdir("tests/s");
	free(want);
}

static void test_anim_check(void)
{
	struct anim_info i;
	CHECK(anim_check("tests/tiny.anim", &i, TINY, 2) == 0);
	CHECK(i.width == 8 && i.height == 4 && i.fps == 25);
	CHECK(i.intro_frames == 2 && i.loop_frames == 2);
	/* the first frame of each stream holds every pixel (32) */
	CHECK(i.intro_pixels > 32 && i.loop_pixels > 32);
	long n;
	free(read_all("tests/tiny.anim", &n));
	CHECK(i.bytes == n);
	/* not a size the player uses */
	CHECK(anim_check("tests/tiny.anim", &i, TINY + 1, 1) == -1);
	/* the end missing: the boot would stop half way */
	put_anim("tests/u", "cut.anim", n - 6, -1, 0);
	CHECK(anim_check("tests/u/cut.anim", &i, TINY, 2) == -1);
	remove("tests/u/cut.anim");
	rmdir("tests/u");
	CHECK(anim_check("tests/none.anim", &i, TINY, 2) == -1);
}

static int luma(uint32_t c)
{
	return ((c >> 16 & 255) * 299 + (c >> 8 & 255) * 587 + (c & 255) * 114) / 1000;
}

static void test_text_ink(void)
{
	/* the system's own ground keeps the ink it was drawn with */
	CHECK(text_ink(0xff000418u) == 0xff6f8aa8u);
	/* whatever the art's colour, the boot step can be read on it */
	for (uint32_t c = 0; c < 0x1000000; c += 0x0b0d11) {
		int d = luma(c) - luma(text_ink(0xff000000u | c));
		CHECK(d > 90 || d < -90);
	}
}

int main(void)
{
	test_anim_roundtrip();
	test_pick_anim();
	test_anim_check();
	test_anim_dirty_rows();
	test_anim_frames_due();
	test_anim_advance_skips();
	test_anim_truncated();
	test_anim_path();
	test_layout_pick();
	test_layout_pick_4x3();
	test_layout_edge_row();
	test_layout_portrait();
	test_text_fit();
	test_text_draw();
	test_text_ink();
	if (failures) {
		fprintf(stderr, "%d check(s) failed\n", failures);
		return 1;
	}
	puts("test_core: all passed");
	return 0;
}

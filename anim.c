// SPDX-License-Identifier: GPL-2.0
// Copyright (C) 2026-present ArchR (https://github.com/archr-linux/Arch-R)
#include "anim.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zstd.h>

#define HEADER_SIZE 26

static uint16_t le16(const uint8_t *p) { return p[0] | p[1] << 8; }
static uint32_t le32(const uint8_t *p)
{
	return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
}

/* Load one compressed stream and restart decompression at its start. */
static int stream_load(struct anim *a, int loop)
{
	long off = loop ? a->loop_off : a->intro_off;
	size_t len = loop ? a->loop_zsize : a->intro_zsize;
	uint8_t *buf = realloc(a->zbuf, len ? len : 1);
	if (!buf)
		return -1;
	a->zbuf = buf;
	if (fseek(a->f, off, SEEK_SET) != 0 || fread(buf, 1, len, a->f) != len)
		return -1;
	a->zlen = len;
	a->zpos = 0;
	a->out_len = a->out_pos = 0;
	a->in_loop = loop;
	a->frame_in_stream = 0;
	ZSTD_DCtx_reset(a->dctx, ZSTD_reset_session_only);
	return 0;
}

/* Make n decompressed bytes available at a->out + a->out_pos. */
static int need(struct anim *a, size_t n)
{
	if (a->out_len - a->out_pos >= n)
		return 0;
	memmove(a->out, a->out + a->out_pos, a->out_len - a->out_pos);
	a->out_len -= a->out_pos;
	a->out_pos = 0;
	if (a->out_cap < n) {
		uint8_t *o = realloc(a->out, n);
		if (!o)
			return -1;
		a->out = o;
		a->out_cap = n;
	}
	while (a->out_len < n) {
		ZSTD_inBuffer in = {a->zbuf, a->zlen, a->zpos};
		ZSTD_outBuffer ob = {a->out, a->out_cap, a->out_len};
		size_t r = ZSTD_decompressStream(a->dctx, &ob, &in);
		if (ZSTD_isError(r))
			return -1;
		if (ob.pos == a->out_len && in.pos == a->zpos)
			return -1; /* no progress: stream ended or cut short */
		a->zpos = in.pos;
		a->out_len = ob.pos;
	}
	return 0;
}

int anim_path(char *buf, size_t n, const char *dir, int width, int height)
{
	/* 16:9 art keeps the plain name; other shapes carry the height */
	int r = height == ((width * 9 / 16) & ~1)
			? snprintf(buf, n, "%s/archeros-%d.anim", dir, width)
			: snprintf(buf, n, "%s/archeros-%dx%d.anim", dir, width, height);
	return r < 0 || (size_t)r >= n ? -1 : 0;
}

int anim_open(const char *path, struct anim *a)
{
	memset(a, 0, sizeof(*a));
	a->f = fopen(path, "rb");
	if (!a->f)
		return -1;
	uint8_t h[HEADER_SIZE];
	if (fread(h, 1, sizeof(h), a->f) != sizeof(h) || memcmp(h, "ARAN", 4) != 0 ||
	    h[4] != 2)
		goto bad;
	a->fps = h[5];
	a->width = le16(h + 6);
	a->height = le16(h + 8);
	a->intro_frames = le16(h + 10);
	a->loop_frames = le16(h + 12);
	a->intro_zsize = le32(h + 18);
	a->loop_zsize = le32(h + 22);
	a->intro_off = HEADER_SIZE;
	a->loop_off = HEADER_SIZE + (long)a->intro_zsize;
	if (!a->width || !a->height || !a->fps || !a->loop_frames)
		goto bad;
	/* All of it on disk: a file cut short would stop half way. */
	if (fseek(a->f, 0, SEEK_END) != 0 || ftell(a->f) < a->loop_off + (long)a->loop_zsize)
		goto bad;
	a->dctx = ZSTD_createDCtx();
	a->out_cap = 1 << 16;
	a->out = malloc(a->out_cap);
	if (!a->dctx || !a->out)
		goto bad;
	/* What encode_anim.py writes needs 8 MB at most; a file that asks for more
	 * is not one of ours and must not eat the memory of the boot. */
	ZSTD_DCtx_setParameter(a->dctx, ZSTD_d_windowLogMax, 23);
	if (anim_rewind(a) != 0)
		goto bad;
	return 0;
bad:
	anim_close(a);
	return -1;
}

int anim_rewind(struct anim *a)
{
	return stream_load(a, a->intro_frames == 0);
}

int anim_next(struct anim *a, uint16_t *frame)
{
	int count = a->in_loop ? a->loop_frames : a->intro_frames;
	if (a->frame_in_stream >= count && stream_load(a, 1) != 0)
		return -1;
	if (need(a, 4) != 0)
		return -1;
	uint32_t spans = le32(a->out + a->out_pos);
	a->out_pos += 4;
	a->dirty_y0 = a->height;
	a->dirty_y1 = 0;
	a->pixels = 0;
	for (uint32_t i = 0; i < spans; i++) {
		if (need(a, 6) != 0)
			return -1;
		const uint8_t *s = a->out + a->out_pos;
		int y = le16(s), x = le16(s + 2), n = le16(s + 4);
		a->out_pos += 6;
		if (y >= a->height || x + n > a->width)
			return -1;
		if (y < a->dirty_y0)
			a->dirty_y0 = y;
		if (y + 1 > a->dirty_y1)
			a->dirty_y1 = y + 1;
		if (need(a, (size_t)n * 2) != 0)
			return -1;
		memcpy(frame + (size_t)y * a->width + x, a->out + a->out_pos, (size_t)n * 2);
		a->out_pos += (size_t)n * 2;
		a->pixels += n;
	}
	a->frame_in_stream++;
	return 0;
}

void anim_close(struct anim *a)
{
	if (a->f)
		fclose(a->f);
	if (a->dctx)
		ZSTD_freeDCtx(a->dctx);
	free(a->zbuf);
	free(a->out);
	memset(a, 0, sizeof(*a));
}

int anim_advance(struct anim *a, uint16_t *frame, long n)
{
	int y0 = a->height, y1 = 0;
	do {
		if (anim_next(a, frame) != 0)
			return -1;
		if (a->dirty_y0 < y0)
			y0 = a->dirty_y0;
		if (a->dirty_y1 > y1)
			y1 = a->dirty_y1;
	} while (--n > 0);
	a->dirty_y0 = y0;
	a->dirty_y1 = y1;
	return 0;
}

long anim_frames_due(long long elapsed_ns, int fps)
{
	if (elapsed_ns < 0 || fps <= 0)
		return 1;
	return (long)(elapsed_ns * fps / 1000000000LL) + 1;
}

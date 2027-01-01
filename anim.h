// SPDX-License-Identifier: GPL-2.0
// Copyright (C) 2026-present ArchR (https://github.com/archr-linux/Arch-R)
#ifndef ANIM_H
#define ANIM_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/* An .anim v2 file (tools/encode_anim.py): the intro once, then the loop
 * forever, decoded record by record from its two zstd streams. */
struct anim {
	int width, height, fps;
	int intro_frames, loop_frames;
	/* rows [dirty_y0, dirty_y1) changed by the last anim_next */
	int dirty_y0, dirty_y1;
	long pixels; /* how many it wrote */
	/* private */
	FILE *f;
	long intro_off, loop_off;
	size_t intro_zsize, loop_zsize;
	void *dctx;
	uint8_t *zbuf;       /* compressed stream being played */
	size_t zlen;
	uint8_t *out;        /* decompressed bytes not consumed yet */
	size_t out_cap, out_len, out_pos;
	size_t zpos;
	int in_loop, frame_in_stream;
};

/* DIR/archeros-WIDTH.anim (16:9) or DIR/archeros-WIDTHxHEIGHT.anim into buf:
 * 0, or -1 when it does not fit. */
int anim_path(char *buf, size_t n, const char *dir, int width, int height);
/* 0 on success; -1 when the file is missing or its header is bad. */
int anim_open(const char *path, struct anim *a);
/* Back to the first frame, in the file already open. 0, or -1. */
int anim_rewind(struct anim *a);
/* Apply the next record to frame (width x height RGB565). 0 on success,
 * -1 when the data is cut short or corrupt: keep showing the last frame. */
int anim_next(struct anim *a, uint16_t *frame);
/* Apply n records (at least one) and leave the union of their changed rows
 * in dirty_y0/dirty_y1: a starved player catches up with the clock by
 * decoding the frames it is late for and drawing only the last. */
int anim_advance(struct anim *a, uint16_t *frame, long n);
/* How many frames are due elapsed_ns after the first one was. */
long anim_frames_due(long long elapsed_ns, int fps);
void anim_close(struct anim *a);

#endif

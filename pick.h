// SPDX-License-Identifier: GPL-2.0
// Copyright (C) 2026-present ArchR (https://github.com/archr-linux/Arch-R)
#ifndef PICK_H
#define PICK_H

#include "anim.h"
#include "layout.h"

#define PICK_ARTS_MAX 8

/* Open the animation to play. The folders are tried in order (the person's
 * boot screen first, the system's last); in each, the art that comes out
 * biggest on this screen, then the next one. An art counts only when its first
 * frame decodes, so a broken file gives way to the next. 0 with *a at its
 * first frame and *l set; -1 when nothing plays (*l still has the size of the
 * screen). */
int pick_anim(struct anim *a, struct layout *l, const char *const *dirs, int ndirs,
	      int fb_w, int fb_h, int rotation, const struct art_size *arts, int n);

/* What a whole file holds, decoded from the first frame to the last. */
struct anim_info {
	int width, height, fps, intro_frames, loop_frames;
	long bytes;             /* size of the file */
	long long intro_pixels; /* pixels written over the intro */
	long long loop_pixels;  /* pixels written over one round of the loop */
};
/* 0 when every frame decodes and the art has one of the known sizes. */
int anim_check(const char *path, struct anim_info *info, const struct art_size *arts, int n);

#endif

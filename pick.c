// SPDX-License-Identifier: GPL-2.0
// Copyright (C) 2026-present ArchR (https://github.com/archr-linux/Arch-R)
#include "pick.h"

#include <stdlib.h>
#include <string.h>

/* Open path when it holds w x h art whose first frame decodes; it is left at
 * that first frame. */
static int open_playable(const char *path, int w, int h, struct anim *a)
{
	if (anim_open(path, a) != 0)
		return -1;
	uint16_t *frame = NULL;
	int ok = a->width == w && a->height == h &&
		 (frame = calloc((size_t)w * h, sizeof(*frame))) != NULL &&
		 anim_next(a, frame) == 0 && anim_rewind(a) == 0;
	free(frame);
	if (!ok)
		anim_close(a);
	return ok ? 0 : -1;
}

int pick_anim(struct anim *a, struct layout *l, const char *const *dirs, int ndirs,
	      int fb_w, int fb_h, int rotation, const struct art_size *arts, int n)
{
	if (n > PICK_ARTS_MAX)
		n = PICK_ARTS_MAX;
	for (int d = 0; d < ndirs; d++) {
		struct art_size left[PICK_ARTS_MAX];
		int nleft = n;
		memcpy(left, arts, n * sizeof(*left));
		for (;;) {
			*l = layout_pick(fb_w, fb_h, rotation, left, nleft);
			if (!l->art_w)
				break;
			char path[512];
			if (anim_path(path, sizeof(path), dirs[d], l->art_w, l->art_h) == 0 &&
			    open_playable(path, l->art_w, l->art_h, a) == 0)
				return 0;
			/* not there or broken: the next size of this folder */
			for (int i = 0; i < nleft; i++)
				if (left[i].w == l->art_w && left[i].h == l->art_h) {
					left[i] = left[--nleft];
					break;
				}
		}
	}
	*l = layout_pick(fb_w, fb_h, rotation, NULL, 0);
	return -1;
}

int anim_check(const char *path, struct anim_info *info, const struct art_size *arts, int n)
{
	struct anim a;
	memset(info, 0, sizeof(*info));
	if (anim_open(path, &a) != 0)
		return -1;
	int known = 0;
	for (int i = 0; i < n; i++)
		known |= arts[i].w == a.width && arts[i].h == a.height;
	uint16_t *frame = known ? calloc((size_t)a.width * a.height, sizeof(*frame)) : NULL;
	int ok = frame != NULL;
	info->width = a.width;
	info->height = a.height;
	info->fps = a.fps;
	info->intro_frames = a.intro_frames;
	info->loop_frames = a.loop_frames;
	if (fseek(a.f, 0, SEEK_END) == 0)
		info->bytes = ftell(a.f);
	for (int i = 0; ok && i < a.intro_frames + a.loop_frames; i++) {
		ok = anim_next(&a, frame) == 0;
		*(i < a.intro_frames ? &info->intro_pixels : &info->loop_pixels) += a.pixels;
	}
	free(frame);
	anim_close(&a);
	return ok ? 0 : -1;
}

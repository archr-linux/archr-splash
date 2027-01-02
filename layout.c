// SPDX-License-Identifier: GPL-2.0
// Copyright (C) 2026-present ArchR (https://github.com/archr-linux/Arch-R)
#include "layout.h"

struct layout layout_pick(int fb_w, int fb_h, int rotation,
			  const struct art_size *arts, int n)
{
	struct layout l = {0};
	l.rotation = rotation;
	int swap = rotation == 90 || rotation == 270;
	l.logical_w = swap ? fb_h : fb_w;
	l.logical_h = swap ? fb_w : fb_h;
	int best = -1;
	for (int i = 0; i < n; i++) {
		const struct art_size *a = &arts[i];
		if (a->w > l.logical_w || a->h > l.logical_h)
			continue;
		if (best < 0 || a->zoom > arts[best].zoom ||
		    (a->zoom == arts[best].zoom && a->w * a->h > arts[best].w * arts[best].h))
			best = i;
	}
	if (best >= 0) {
		l.art_w = arts[best].w;
		l.art_h = arts[best].h;
		l.x0 = (l.logical_w - l.art_w) / 2;
		l.y0 = (l.logical_h - l.art_h) / 2;
	}
	return l;
}

int layout_edge_row(const struct layout *l, int band_y)
{
	int row = band_y - l->y0;
	if (row > l->art_h)
		row = l->art_h;
	return row > 1 ? row - 1 : 0;
}

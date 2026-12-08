// SPDX-License-Identifier: GPL-2.0
// Copyright (C) 2026-present ArchR (https://github.com/archr-linux/Arch-R)
#include "layout.h"

struct layout layout_pick(int fb_w, int fb_h, int rotation, const int *art_widths,
			  int n)
{
	struct layout l = {0};
	l.rotation = rotation;
	int swap = rotation == 90 || rotation == 270;
	l.logical_w = swap ? fb_h : fb_w;
	l.logical_h = swap ? fb_w : fb_h;
	for (int i = 0; i < n; i++) {
		int w = art_widths[i];
		int h = (w * 9 / 16) & ~1;
		if (w <= l.logical_w && h <= l.logical_h && w > l.art_w) {
			l.art_w = w;
			l.art_h = h;
		}
	}
	if (l.art_w) {
		l.x0 = (l.logical_w - l.art_w) / 2;
		l.y0 = (l.logical_h - l.art_h) / 2;
	}
	return l;
}

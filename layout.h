// SPDX-License-Identifier: GPL-2.0
// Copyright (C) 2026-present ArchR (https://github.com/archr-linux/Arch-R)
#ifndef LAYOUT_H
#define LAYOUT_H

/* Where the art goes on screen. Logical size is the screen as the viewer
 * holds it (a portrait panel shown rotated 90/270 swaps width and height);
 * art_w is 0 when no art width fits (ground only). */
struct layout {
	int logical_w, logical_h, rotation;
	int art_w, art_h, x0, y0;
};

struct layout layout_pick(int fb_w, int fb_h, int rotation, const int *art_widths,
			  int n);

#endif

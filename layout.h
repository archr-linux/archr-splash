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

/* One art size on disk. zoom is how big the logo comes out (art width per
 * view-box width, x1000): of the sizes that fit, the biggest zoom wins. */
struct art_size {
	int w, h, zoom;
};

struct layout layout_pick(int fb_w, int fb_h, int rotation,
			  const struct art_size *arts, int n);
/* The last row of the art still in sight above row band_y of the screen,
 * where the strip of the boot step starts: 0 to art_h - 1. */
int layout_edge_row(const struct layout *l, int band_y);

#endif

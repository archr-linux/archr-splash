// SPDX-License-Identifier: GPL-2.0
// Copyright (C) 2026-present ArchR (https://github.com/archr-linux/Arch-R)
#ifndef TEXT_H
#define TEXT_H

#include <stddef.h>
#include <stdint.h>

#define TEXT_CELL_W 8
#define TEXT_CELL_H 16

/* Copy in to out, cut with "..." so it fits max_px at scale; returns the
 * width in pixels of what was copied. */
int text_fit(const char *in, int max_px, int scale, char *out, size_t outlen);
/* Draw s (8x16 cells, scaled) on a 32-bit buffer of the given stride, in
 * pixels. Only the glyph's set pixels are written. */
void text_draw(uint32_t *fb, int stride, int x, int y, const char *s, uint32_t argb,
	       int scale);
/* The ink a boot step is read in on that ground: the soft blue of the
 * system's screen on a dark one, white or near black on the others. */
uint32_t text_ink(uint32_t ground);

#endif

// SPDX-License-Identifier: GPL-2.0
// Copyright (C) 2026-present ArchR (https://github.com/archr-linux/Arch-R)
#include "text.h"

#include <string.h>

extern const uint8_t font8x16[256 * 16];

int text_fit(const char *in, int max_px, int scale, char *out, size_t outlen)
{
	int cell = TEXT_CELL_W * scale;
	size_t max_chars = max_px > 0 ? (size_t)(max_px / cell) : 0;
	size_t len = strlen(in);
	if (outlen == 0)
		return 0;
	if (max_chars >= outlen)
		max_chars = outlen - 1;
	if (len <= max_chars) {
		memcpy(out, in, len + 1);
		return (int)len * cell;
	}
	if (max_chars < 3) {
		out[0] = 0;
		return 0;
	}
	memcpy(out, in, max_chars - 3);
	memcpy(out + max_chars - 3, "...", 4);
	return (int)max_chars * cell;
}

void text_draw(uint32_t *fb, int stride, int x, int y, const char *s, uint32_t argb,
	       int scale)
{
	for (; *s; s++, x += TEXT_CELL_W * scale) {
		const uint8_t *g = font8x16 + (uint8_t)*s * TEXT_CELL_H;
		for (int row = 0; row < TEXT_CELL_H; row++)
			for (int col = 0; col < TEXT_CELL_W; col++) {
				if (!(g[row] & (0x80 >> col)))
					continue;
				for (int dy = 0; dy < scale; dy++)
					for (int dx = 0; dx < scale; dx++)
						fb[(y + row * scale + dy) * stride + x +
						   col * scale + dx] = argb;
			}
	}
}

uint32_t text_ink(uint32_t ground)
{
	uint32_t luma = ((ground >> 16 & 255) * 299 + (ground >> 8 & 255) * 587 +
			 (ground & 255) * 114) / 1000;
	return luma < 40 ? 0xff6f8aa8u : luma < 140 ? 0xfff2f6fcu : 0xff0b1220u;
}

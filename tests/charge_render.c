// SPDX-License-Identifier: GPL-2.0
// Copyright (C) 2026-present ArchR (https://github.com/archr-linux/Arch-R)
//
// Draws one charging screen picture the way archr-charge does (the same
// size pick, layout, stage and compose) into a PPM file.
//
//   charge_render DATADIR WIDTH HEIGHT CAPACITY FULL PHASE OUT.ppm
//
// PHASE 0 is the stage shown, 1 the stage it blinks to.
#include <stdio.h>
#include <stdlib.h>

#include "charge_core.h"

static const int SIZES[] = {160, 213, 240, 320, 360, 400, 480, 512, 720};

int main(int argc, char **argv)
{
	if (argc != 8) {
		fprintf(stderr, "usage: charge_render DATADIR W H CAPACITY FULL PHASE OUT.ppm\n");
		return 2;
	}
	int w = atoi(argv[2]), h = atoi(argv[3]);
	int cap = atoi(argv[4]), full = atoi(argv[5]), phase = atoi(argv[6]);
	int size = chg_pick_size(w, h, SIZES, (int)(sizeof(SIZES) / sizeof(SIZES[0])));
	char path[512];
	snprintf(path, sizeof(path), "%s/charge-%d.chg", argv[1], size);
	struct chg_file f;
	if (!size || chg_open(path, &f) != 0) {
		fprintf(stderr, "no art: %s\n", path);
		return 1;
	}
	struct chg_layout l = chg_layout(w, h, size, f.baseline);
	struct chg_look k = chg_look_for(cap, full);
	uint32_t *art = malloc((size_t)size * size * 4);
	uint32_t *canvas = malloc((size_t)w * h * 4);
	if (!art || !canvas || chg_stage(&f, phase ? k.b : k.a, art) != 0)
		return 1;
	chg_compose(canvas, &l, art, &f, k.percent);
	FILE *o = fopen(argv[7], "wb");
	if (!o)
		return 1;
	fprintf(o, "P6\n%d %d\n255\n", w, h);
	for (size_t i = 0; i < (size_t)w * h; i++) {
		unsigned char px[3] = {canvas[i] >> 16 & 255, canvas[i] >> 8 & 255, canvas[i] & 255};
		fwrite(px, 1, 3, o);
	}
	fclose(o);
	printf("%s: %dx%d art %d at (%d,%d) stage %d%s text %d%% at y %d\n", argv[7], w, h, size,
	       l.x0, l.y0, phase ? k.b : k.a, k.a == k.b ? " steady" : "", k.percent, l.ty);
	chg_close(&f);
	free(art);
	free(canvas);
	return 0;
}

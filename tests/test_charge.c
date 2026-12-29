// SPDX-License-Identifier: GPL-2.0
// Copyright (C) 2026-present ArchR (https://github.com/archr-linux/Arch-R)
//
// Host tests for the charging screen core: the art files, the layout of
// the approved mock-up, the stages and the rules (10 s on, POWER, hold to
// boot, unplug). Run from the repository root: make test
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "charge_core.h"

static int failures;
#define CHECK(cond)                                                            \
	do {                                                                   \
		if (!(cond)) {                                                 \
			fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, \
				__LINE__, #cond);                              \
			failures++;                                            \
		}                                                              \
	} while (0)

static const int SIZES[] = {160, 213, 240, 320, 360, 400, 480, 512, 720};
#define N ((int)(sizeof(SIZES) / sizeof(SIZES[0])))

static void test_pick_and_layout(void)
{
	CHECK(chg_pick_size(640, 480, SIZES, N) == 320);
	CHECK(chg_pick_size(1024, 768, SIZES, N) == 512);
	CHECK(chg_pick_size(480, 320, SIZES, N) == 213);
	CHECK(chg_pick_size(720, 720, SIZES, N) == 480);
	CHECK(chg_pick_size(1280, 720, SIZES, N) == 480);
	CHECK(chg_pick_size(1024, 600, SIZES, N) == 400);
	CHECK(chg_pick_size(854, 480, SIZES, N) == 320);
	CHECK(chg_pick_size(960, 544, SIZES, N) == 360);
	CHECK(chg_pick_size(480, 640, SIZES, N) == 320); /* portrait */
	CHECK(chg_pick_size(100, 100, SIZES, N) == 0);

	/* the mock-up: art 320 at (160, 52) with the text's base line at 419;
	 * art 512 at (256, 84), base line 670 */
	struct chg_layout l = chg_layout(640, 480, 320, 367);
	CHECK(l.x0 == 160 && l.y0 == 52 && l.tx == 320 && l.ty == 419);
	l = chg_layout(1024, 768, 512, 586);
	CHECK(l.x0 == 256 && l.y0 == 84 && l.tx == 512 && l.ty == 670);
	/* other panels: on screen, above the middle */
	int panels[][2] = {{480, 320}, {720, 720}, {1280, 720}, {1024, 600}, {960, 544}, {1920, 1080}};
	for (size_t i = 0; i < sizeof(panels) / sizeof(panels[0]); i++) {
		int w = panels[i][0], h = panels[i][1];
		int s = chg_pick_size(w, h, SIZES, N);
		int base = (int)(367 + (s - 320) * 219.0 / 192 + 0.5);
		l = chg_layout(w, h, s, base);
		CHECK(l.y0 >= 0 && l.y0 + s / 2 < h / 2);
		CHECK(l.ty < h - 4);
	}
}

static void test_look(void)
{
	struct chg_look k = chg_look_for(47, 0);
	CHECK(k.a == 40 && k.b == 50 && k.percent == 47);
	k = chg_look_for(8, 0);
	CHECK(k.a == 10 && k.b == 20 && k.percent == 8);
	k = chg_look_for(0, 0);
	CHECK(k.a == 10 && k.b == 20 && k.percent == 0);
	k = chg_look_for(10, 0);
	CHECK(k.a == 10 && k.b == 20);
	k = chg_look_for(95, 0);
	CHECK(k.a == 90 && k.b == 100);
	k = chg_look_for(100, 0);
	CHECK(k.a == 100 && k.b == 100 && k.percent == 100);
	k = chg_look_for(97, 1); /* the charger says Full */
	CHECK(k.a == 100 && k.b == 100 && k.percent == 97);
	k = chg_look_for(130, 0);
	CHECK(k.a == 100 && k.percent == 100);
}

static void test_rules(void)
{
	struct chg_state s;
	/* on for 10 s, then off; blinking every 0.8 s while on */
	chg_init(&s, 1000, 0);
	chg_charger(&s, 1000, 1);
	CHECK(s.lit);
	CHECK(chg_phase(&s, 1000) == 0 && chg_phase(&s, 1799) == 0);
	CHECK(chg_phase(&s, 1800) == 1 && chg_phase(&s, 2600) == 0);
	CHECK(chg_next_wake(&s, 1000, 2000) == 1800);
	CHECK(chg_tick(&s, 10999) == CHG_STAY && s.lit);
	CHECK(chg_tick(&s, 11000) == CHG_STAY && !s.lit);
	/* off: it only wakes for the charger */
	CHECK(chg_next_wake(&s, 12000, 13000) == 13000);

	/* a short press: on again for 10 s from the release, blink from 0 */
	chg_key(&s, 20000, 1);
	CHECK(s.lit && chg_phase(&s, 20000) == 0);
	chg_key(&s, 20300, 0);
	CHECK(chg_tick(&s, 30299) == CHG_STAY && s.lit);
	CHECK(chg_tick(&s, 30300) == CHG_STAY && !s.lit);

	/* POWER held 2 s: boot; a press just short of it does not */
	chg_key(&s, 40000, 1);
	CHECK(chg_next_wake(&s, 40000, 41000) == 40800);
	CHECK(chg_tick(&s, 41999) == CHG_STAY);
	chg_key(&s, 41999, 0);
	CHECK(chg_tick(&s, 42500) == CHG_STAY);
	chg_key(&s, 50000, 1);
	CHECK(chg_tick(&s, 51000) == CHG_STAY);
	CHECK(chg_tick(&s, 52000) == CHG_BOOT);
	/* held while the screen's 10 s ran out: stays on until it boots */
	chg_init(&s, 0, 0);
	chg_charger(&s, 0, 1);
	chg_key(&s, 9000, 1);
	CHECK(chg_tick(&s, 10500) == CHG_STAY && s.lit);
	CHECK(chg_tick(&s, 11000) == CHG_BOOT);
	/* held when the screen started (the PMIC still sees it pressed) */
	chg_init(&s, 0, 1);
	chg_charger(&s, 0, 1);
	CHECK(chg_tick(&s, 2000) == CHG_BOOT);

	/* the charger goes away: power off, after it stayed gone 2 s */
	chg_init(&s, 0, 0);
	chg_charger(&s, 0, 1);
	chg_charger(&s, 60000, 0);
	CHECK(chg_tick(&s, 61000) == CHG_STAY);
	chg_charger(&s, 61000, 1); /* a blip: back */
	CHECK(chg_tick(&s, 62500) == CHG_STAY);
	chg_charger(&s, 70000, 0);
	chg_charger(&s, 71000, 0);
	CHECK(chg_tick(&s, 71999) == CHG_STAY);
	chg_charger(&s, 72000, 0);
	CHECK(chg_tick(&s, 72000) == CHG_UNPLUGGED);

	/* no charger at all: give up after the grace time */
	chg_init(&s, 0, 0);
	chg_charger(&s, 0, 0);
	CHECK(chg_tick(&s, 2000) == CHG_STAY);
	CHECK(chg_tick(&s, 3000) == CHG_NO_CHARGER);
	/* a charger that shows up late within the grace is fine */
	chg_init(&s, 0, 0);
	chg_charger(&s, 0, 0);
	chg_charger(&s, 1500, 1);
	CHECK(chg_tick(&s, 5000) == CHG_STAY);
	/* unknown readings change nothing */
	chg_charger(&s, 6000, -1);
	CHECK(chg_tick(&s, 9000) == CHG_STAY);
}

static void test_files(void)
{
	struct chg_file f;
	CHECK(chg_open("assets/does-not-exist.chg", &f) != 0);
	FILE *o = fopen("tests/bad.chg", "wb");
	if (o) {
		fputs("ARCHRCHG but not a real one", o);
		fclose(o);
	}
	CHECK(chg_open("tests/bad.chg", &f) != 0);
	remove("tests/bad.chg");

	for (int i = 0; i < N; i++) {
		char p[64];
		snprintf(p, sizeof(p), "assets/charge-%d.chg", SIZES[i]);
		if (chg_open(p, &f) != 0) {
			fprintf(stderr, "%s: does not open\n", p);
			failures++;
			continue;
		}
		CHECK(f.size == SIZES[i]);
		uint32_t *px = malloc((size_t)f.size * f.size * 4);
		for (int st = 10; px && st <= 100; st += 10) {
			memset(px, 0, (size_t)f.size * f.size * 4);
			CHECK(chg_stage(&f, st, px) == 0);
			/* opaque pixels, black corner (the ground), art in the middle */
			CHECK(px[0] == 0xff000000u);
			int lit = 0;
			for (size_t j = 0; j < (size_t)f.size * f.size; j++) {
				CHECK((px[j] >> 24) == 0xff);
				lit += px[j] != 0xff000000u;
			}
			CHECK(lit > f.size * f.size / 20);
		}
		CHECK(chg_stage(&f, 0, px) != 0 && chg_stage(&f, 110, px) != 0);
		free(px);
		/* every text is there, centred on its anchor, above the base line */
		for (int t = 0; t < CHG_TEXTS; t++) {
			const struct chg_text *x = &f.text[t];
			CHECK(x->w > 0 && x->h > 0);
			CHECK(x->dx < 0 && x->dx + x->w > 0);
			CHECK(x->dy < 0 && x->dy + x->h <= 2);
		}
		CHECK(f.text[100].w > f.text[47].w && f.text[47].w > f.text[8].w);
		chg_close(&f);
	}
}

int main(void)
{
	test_pick_and_layout();
	test_look();
	test_rules();
	test_files();
	if (failures) {
		fprintf(stderr, "test_charge: %d failure(s)\n", failures);
		return 1;
	}
	printf("test_charge: ok\n");
	return 0;
}

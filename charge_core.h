// SPDX-License-Identifier: GPL-2.0
// Copyright (C) 2026-present ArchR (https://github.com/archr-linux/Arch-R)
//
// The charging screen without its hardware: the art file, the layout, the
// picture and the rules for when the screen is lit and what the console
// does next. archr-charge (charge.c) feeds it the clock, the POWER key and
// the charger; the host tests feed it fakes.
#ifndef CHARGE_CORE_H
#define CHARGE_CORE_H

#include <stddef.h>
#include <stdint.h>

#define CHG_STAGES 10 /* charge-10 ... charge-100 */
#define CHG_TEXTS 101 /* "0%" ... "100%" */

/* the % text: #9aa3ad on black (the approved mock-up) */
#define CHG_TEXT_RGB 0x9aa3adu

#define CHG_LIT_MS 10000  /* the screen stays on this long */
#define CHG_HOLD_MS 2000  /* POWER held this long boots the system */
#define CHG_BLINK_MS 800  /* half the 1.6 s blink period */
#define CHG_GONE_MS 2000  /* the charger must stay gone this long */
#define CHG_GRACE_MS 3000 /* a charger that never showed up: give up after */
#define CHG_POLL_MS 1000  /* how often the charger and battery are read */

/* One art size (tools/encode_charge.py): the whole file in memory. */
struct chg_file {
	uint8_t *data;
	size_t len;
	int size;     /* art is size x size */
	int baseline; /* the text's base line, from the art's top */
	uint32_t off[CHG_STAGES + 1], zlen[CHG_STAGES + 1]; /* last: texts */
	/* the texts, decoded on open */
	uint8_t *texts;
	size_t texts_len;
	struct chg_text {
		int dx, dy, w, h;
		const uint8_t *alpha;
	} text[CHG_TEXTS];
};

/* 0, or -1 when the file is missing, cut short or not a .chg. */
int chg_open(const char *path, struct chg_file *f);
/* Stage pixels (size x size XRGB8888) into px; 0, or -1 when corrupt. */
int chg_stage(const struct chg_file *f, int stage, uint32_t *px);
void chg_close(struct chg_file *f);

/* Of the sizes on disk, the one for a logical_w x logical_h screen: the
 * biggest not above 2/3 of the shorter side; 0 when none fits. */
int chg_pick_size(int logical_w, int logical_h, const int *sizes, int n);

struct chg_layout {
	int w, h;      /* logical screen */
	int size;      /* art */
	int x0, y0;    /* art's top-left corner */
	int tx, ty;    /* text anchor: centre, base line */
};
/* The art centred, lifted 11/128 of its size above the middle (the
 * mock-up: y 52 on 640x480, 84 on 1024x768), the text under it. */
struct chg_layout chg_layout(int w, int h, int size, int baseline);

/* What the screen shows for a battery level. */
struct chg_look {
	int a, b;    /* stage shown, stage it blinks to (a == b: steady) */
	int percent; /* the text */
};
/* stage = floor(capacity / 10) * 10, at least 10; the next stage blinks;
 * full (100 % or the charger says so) is the 100 stage, steady. */
struct chg_look chg_look_for(int capacity, int full);
/* Index of a stage (10 ... 100) in the file. */
static inline int chg_stage_index(int stage) { return stage / 10 - 1; }

/* Draw the picture into a w x h XRGB8888 canvas: black, the art (stage
 * pixels, size x size), the text. */
void chg_compose(uint32_t *canvas, const struct chg_layout *l, const uint32_t *art,
		 const struct chg_file *f, int percent);

/* The rules. Times in ms on one monotonic clock. */
enum chg_action {
	CHG_STAY,       /* keep going */
	CHG_BOOT,       /* POWER held: boot the system */
	CHG_UNPLUGGED,  /* the charger was there and went away: power off */
	CHG_NO_CHARGER, /* the charger never showed up: power off */
};

struct chg_state {
	long long started;
	int lit;
	long long lit_since, lit_until;
	int key_down;
	long long key_since;
	int ever_online;
	long long gone_since; /* -1: the charger is there (or not read yet) */
};

void chg_init(struct chg_state *s, long long now, int key_down);
/* POWER pressed (down = 1) or released (0). */
void chg_key(struct chg_state *s, long long now, int down);
/* The charger as last read: 1 there, 0 not there, -1 unknown. */
void chg_charger(struct chg_state *s, long long now, int online);
/* What to do now; it also turns the screen off once its time is up. */
enum chg_action chg_tick(struct chg_state *s, long long now);
/* Blink phase while lit: 0 shows look.a, 1 shows look.b. */
int chg_phase(const struct chg_state *s, long long now);
/* The latest time to wake up for the next tick (ms, absolute). */
long long chg_next_wake(const struct chg_state *s, long long now, long long next_poll);

#endif

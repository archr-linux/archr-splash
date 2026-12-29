// SPDX-License-Identifier: GPL-2.0
// Copyright (C) 2026-present ArchR (https://github.com/archr-linux/Arch-R)
#include "charge_core.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zstd.h>

#define HEAD_LEN (8 + 4 * 4 + 8 * CHG_STAGES + 8)

static uint32_t rd32(const uint8_t *p)
{
	return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static int rd16s(const uint8_t *p)
{
	return (int16_t)(uint16_t)(p[0] | p[1] << 8);
}

static int rd16(const uint8_t *p)
{
	return p[0] | p[1] << 8;
}

/* One zstd frame of exactly want bytes into out. */
static int unpack(const struct chg_file *f, int i, void *out, size_t want)
{
	const uint8_t *src = f->data + f->off[i];
	unsigned long long n = ZSTD_getFrameContentSize(src, f->zlen[i]);
	if (n != want)
		return -1;
	size_t got = ZSTD_decompress(out, want, src, f->zlen[i]);
	return ZSTD_isError(got) || got != want ? -1 : 0;
}

void chg_close(struct chg_file *f)
{
	free(f->data);
	free(f->texts);
	memset(f, 0, sizeof(*f));
}

int chg_open(const char *path, struct chg_file *f)
{
	memset(f, 0, sizeof(*f));
	FILE *fp = fopen(path, "rb");
	if (!fp)
		return -1;
	long len = -1;
	if (fseek(fp, 0, SEEK_END) == 0)
		len = ftell(fp);
	if (len < HEAD_LEN || len > (32L << 20) || fseek(fp, 0, SEEK_SET) != 0) {
		fclose(fp);
		return -1;
	}
	f->data = malloc((size_t)len);
	if (!f->data || fread(f->data, 1, (size_t)len, fp) != (size_t)len) {
		fclose(fp);
		chg_close(f);
		return -1;
	}
	fclose(fp);
	f->len = (size_t)len;
	const uint8_t *h = f->data;
	if (memcmp(h, "ARCHRCHG", 8) || rd32(h + 8) != 1 || rd32(h + 20) != CHG_STAGES)
		goto bad;
	f->size = (int)rd32(h + 12);
	f->baseline = (int32_t)rd32(h + 16);
	if (f->size < 16 || f->size > 4096)
		goto bad;
	for (int i = 0; i <= CHG_STAGES; i++) {
		f->off[i] = rd32(h + 24 + 8 * i);
		f->zlen[i] = rd32(h + 28 + 8 * i);
		if (f->off[i] < HEAD_LEN || f->zlen[i] == 0 || f->off[i] > f->len ||
		    f->zlen[i] > f->len - f->off[i])
			goto bad;
	}

	/* The texts: their size is in the zstd frame. */
	const uint8_t *src = f->data + f->off[CHG_STAGES];
	unsigned long long n = ZSTD_getFrameContentSize(src, f->zlen[CHG_STAGES]);
	if (n == ZSTD_CONTENTSIZE_ERROR || n == ZSTD_CONTENTSIZE_UNKNOWN ||
	    n < 8 * CHG_TEXTS || n > (8u << 20))
		goto bad;
	f->texts_len = (size_t)n;
	f->texts = malloc(f->texts_len);
	if (!f->texts || unpack(f, CHG_STAGES, f->texts, f->texts_len) != 0)
		goto bad;
	size_t pos = 8 * CHG_TEXTS;
	for (int i = 0; i < CHG_TEXTS; i++) {
		const uint8_t *t = f->texts + 8 * i;
		struct chg_text *x = &f->text[i];
		x->dx = rd16s(t);
		x->dy = rd16s(t + 2);
		x->w = rd16(t + 4);
		x->h = rd16(t + 6);
		size_t sz = (size_t)x->w * x->h;
		if (sz > f->texts_len - pos)
			goto bad;
		x->alpha = f->texts + pos;
		pos += sz;
	}
	return 0;
bad:
	chg_close(f);
	return -1;
}

int chg_stage(const struct chg_file *f, int stage, uint32_t *px)
{
	int i = chg_stage_index(stage);
	if (i < 0 || i >= CHG_STAGES)
		return -1;
	return unpack(f, i, px, (size_t)f->size * f->size * 4);
}

int chg_pick_size(int w, int h, const int *sizes, int n)
{
	int shorter = w < h ? w : h;
	int want = shorter * 2 / 3, best = 0;
	for (int i = 0; i < n; i++)
		if (sizes[i] <= want && sizes[i] > best)
			best = sizes[i];
	return best;
}

struct chg_layout chg_layout(int w, int h, int size, int baseline)
{
	struct chg_layout l = {.w = w, .h = h, .size = size};
	l.x0 = (w - size) / 2;
	/* floor((h - size) / 2 - size * 11 / 128) */
	int lift = 64 * (h - size) - 11 * size;
	l.y0 = lift >= 0 ? lift / 128 : 0;
	l.tx = w / 2;
	l.ty = l.y0 + baseline;
	return l;
}

struct chg_look chg_look_for(int capacity, int full)
{
	struct chg_look k;
	if (capacity < 0)
		capacity = 0;
	if (capacity > 100)
		capacity = 100;
	k.percent = capacity;
	int st = capacity / 10 * 10;
	if (st < 10)
		st = 10;
	if (full || capacity >= 100) {
		k.a = k.b = 100;
	} else {
		k.a = st;
		k.b = st + 10;
	}
	return k;
}

void chg_compose(uint32_t *canvas, const struct chg_layout *l, const uint32_t *art,
		 const struct chg_file *f, int percent)
{
	for (size_t i = 0; i < (size_t)l->w * l->h; i++)
		canvas[i] = 0xff000000u;
	for (int y = 0; y < l->size; y++) {
		int cy = l->y0 + y;
		if (cy < 0 || cy >= l->h)
			continue;
		for (int x = 0; x < l->size; x++) {
			int cx = l->x0 + x;
			if (cx >= 0 && cx < l->w)
				canvas[(size_t)cy * l->w + cx] = art[(size_t)y * l->size + x];
		}
	}
	if (percent < 0 || percent >= CHG_TEXTS)
		return;
	const struct chg_text *t = &f->text[percent];
	const uint32_t fr = CHG_TEXT_RGB >> 16 & 255, fg = CHG_TEXT_RGB >> 8 & 255, fb = CHG_TEXT_RGB & 255;
	for (int y = 0; y < t->h; y++) {
		int cy = l->ty + t->dy + y;
		if (cy < 0 || cy >= l->h)
			continue;
		for (int x = 0; x < t->w; x++) {
			int cx = l->tx + t->dx + x;
			uint32_t a = t->alpha[(size_t)y * t->w + x];
			if (cx < 0 || cx >= l->w || !a)
				continue;
			uint32_t *d = &canvas[(size_t)cy * l->w + cx];
			uint32_t br = *d >> 16 & 255, bg = *d >> 8 & 255, bb = *d & 255;
			uint32_t r = (fr * a + br * (255 - a) + 127) / 255;
			uint32_t g = (fg * a + bg * (255 - a) + 127) / 255;
			uint32_t b = (fb * a + bb * (255 - a) + 127) / 255;
			*d = 0xff000000u | r << 16 | g << 8 | b;
		}
	}
}

static void light(struct chg_state *s, long long now, long long until)
{
	if (!s->lit) {
		s->lit = 1;
		s->lit_since = now;
	}
	if (until > s->lit_until)
		s->lit_until = until;
}

void chg_init(struct chg_state *s, long long now, int key_down)
{
	memset(s, 0, sizeof(*s));
	s->started = now;
	s->gone_since = -1;
	light(s, now, now + CHG_LIT_MS);
	if (key_down) {
		s->key_down = 1;
		s->key_since = now;
	}
}

void chg_key(struct chg_state *s, long long now, int down)
{
	if (down && !s->key_down) {
		s->key_down = 1;
		s->key_since = now;
		light(s, now, now + CHG_LIT_MS);
	} else if (!down && s->key_down) {
		/* a short press: on again for 10 s from the release */
		s->key_down = 0;
		light(s, now, now + CHG_LIT_MS);
	}
}

void chg_charger(struct chg_state *s, long long now, int online)
{
	if (online > 0) {
		s->ever_online = 1;
		s->gone_since = -1;
	} else if (online == 0) {
		if (s->gone_since < 0)
			s->gone_since = now;
	}
}

enum chg_action chg_tick(struct chg_state *s, long long now)
{
	if (s->key_down && now - s->key_since >= CHG_HOLD_MS)
		return CHG_BOOT;
	if (s->gone_since >= 0 && now - s->gone_since >= CHG_GONE_MS) {
		if (s->ever_online)
			return CHG_UNPLUGGED;
		if (now - s->started >= CHG_GRACE_MS)
			return CHG_NO_CHARGER;
	}
	if (s->lit && !s->key_down && now >= s->lit_until)
		s->lit = 0;
	return CHG_STAY;
}

int chg_phase(const struct chg_state *s, long long now)
{
	long long t = now - s->lit_since;
	if (t < 0)
		t = 0;
	return (int)((t / CHG_BLINK_MS) & 1);
}

long long chg_next_wake(const struct chg_state *s, long long now, long long next_poll)
{
	long long w = next_poll;
	if (s->key_down && s->key_since + CHG_HOLD_MS < w)
		w = s->key_since + CHG_HOLD_MS;
	if (s->lit) {
		long long t = now - s->lit_since;
		if (t < 0)
			t = 0;
		long long edge = s->lit_since + (t / CHG_BLINK_MS + 1) * CHG_BLINK_MS;
		if (edge < w)
			w = edge;
		if (!s->key_down && s->lit_until < w)
			w = s->lit_until;
	}
	return w < now ? now : w;
}

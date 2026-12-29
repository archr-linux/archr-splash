// SPDX-License-Identifier: GPL-2.0
// Copyright (C) 2026-present ArchR (https://github.com/archr-linux/Arch-R)
//
// archr-charge: the charging screen of a console the charger turned on.
//
//   archr-charge [--data DIR]
//
// archr-charge-boot runs it early in the boot when the PMIC says only the
// charger turned the console on. It shows the "A" at the battery's stage
// with the next stage blinking and the % under it for 10 s, then turns the
// screen off; a short POWER press shows it again for 10 s. It returns:
//
//   0  POWER held 2 s: boot the system
//   3  the charger went away: power off
//   4  the charger never showed up: power off
//   1  anything else (no screen, no art, no battery): the caller falls back
//
// The picture comes from DIR/charge-<size>.chg (default
// /usr/share/archr-splash), drawn on /dev/fb0 like archr-splash. While the
// screen is off it sleeps in poll() and wakes once a second to read the
// charger; the CPU runs at its lowest clock until it exits.
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <linux/kd.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#include "charge_core.h"
#include "dt_rotation.h"

#define EXIT_BOOT 0
#define EXIT_FAIL 1
#define EXIT_UNPLUGGED 3
#define EXIT_NO_CHARGER 4

static const int SIZES[] = {160, 213, 240, 320, 360, 400, 480, 512, 720};
#define NSIZES ((int)(sizeof(SIZES) / sizeof(SIZES[0])))
#define MAX_KEYS 8
#define MAX_POLICIES 8

static volatile sig_atomic_t stop;

static void on_signal(int sig)
{
	(void)sig;
	stop = 1;
}

static long long now_ms(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

/* ---- sysfs ---- */

static int read_line(const char *path, char *buf, size_t n)
{
	int fd = open(path, O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return -1;
	ssize_t r = read(fd, buf, n - 1);
	close(fd);
	if (r <= 0)
		return -1;
	buf[r] = 0;
	buf[strcspn(buf, "\n")] = 0;
	return 0;
}

static void write_str(const char *path, const char *s)
{
	int fd = open(path, O_WRONLY | O_CLOEXEC);
	if (fd < 0)
		return;
	if (write(fd, s, strlen(s)) < 0) {
		/* nothing to do: best effort */
	}
	close(fd);
}

#define PS "/sys/class/power_supply"

/* The battery: capacity (-1 unknown) and whether it says Full. */
static int battery(int *full)
{
	char b[64];
	*full = read_line(PS "/battery/status", b, sizeof(b)) == 0 && !strcmp(b, "Full");
	if (read_line(PS "/battery/capacity", b, sizeof(b)) != 0)
		return -1;
	char *end;
	long v = strtol(b, &end, 10);
	return end == b ? -1 : (int)v;
}

/* The charger: 1 when a USB/Mains supply (rk817-charger) is online. With
 * no such supply, the battery's status (Charging/Full). Nothing to read
 * counts as no charger: the caller then powers off, as before this screen. */
static int charger_online(void)
{
	DIR *d = opendir(PS);
	int found = 0, online = 0;
	if (d) {
		struct dirent *e;
		while ((e = readdir(d))) {
			if (e->d_name[0] == '.')
				continue;
			char p[300], b[64];
			snprintf(p, sizeof(p), PS "/%s/type", e->d_name);
			if (read_line(p, b, sizeof(b)) != 0)
				continue;
			if (strcmp(b, "Mains") && strncmp(b, "USB", 3))
				continue;
			snprintf(p, sizeof(p), PS "/%s/online", e->d_name);
			if (read_line(p, b, sizeof(b)) != 0)
				continue;
			found = 1;
			if (atoi(b) > 0)
				online = 1;
		}
		closedir(d);
	}
	if (found)
		return online;
	char b[64];
	if (read_line(PS "/battery/status", b, sizeof(b)) == 0)
		return !strcmp(b, "Charging") || !strcmp(b, "Full");
	return 0;
}

/* ---- CPU clock: lowest while the screen runs, back as it was after ---- */

static char gov_saved[MAX_POLICIES][32];

static void governor_low(void)
{
	for (int i = 0; i < MAX_POLICIES; i++) {
		char p[128], avail[256];
		snprintf(p, sizeof(p), "/sys/devices/system/cpu/cpufreq/policy%d/scaling_available_governors", i);
		if (read_line(p, avail, sizeof(avail)) != 0 || !strstr(avail, "powersave"))
			continue;
		snprintf(p, sizeof(p), "/sys/devices/system/cpu/cpufreq/policy%d/scaling_governor", i);
		if (read_line(p, gov_saved[i], sizeof(gov_saved[i])) != 0) {
			gov_saved[i][0] = 0;
			continue;
		}
		write_str(p, "powersave");
	}
}

static void governor_restore(void)
{
	for (int i = 0; i < MAX_POLICIES; i++) {
		if (!gov_saved[i][0])
			continue;
		char p[128];
		snprintf(p, sizeof(p), "/sys/devices/system/cpu/cpufreq/policy%d/scaling_governor", i);
		write_str(p, gov_saved[i]);
	}
}

/* ---- the POWER key ---- */

static int keys[MAX_KEYS], nkeys;

#define BIT(a, n) ((a)[(n) / 8] >> ((n) % 8) & 1)

static void open_keys(void)
{
	DIR *d = opendir("/dev/input");
	if (!d)
		return;
	struct dirent *e;
	while ((e = readdir(d)) && nkeys < MAX_KEYS) {
		if (strncmp(e->d_name, "event", 5))
			continue;
		char p[300];
		snprintf(p, sizeof(p), "/dev/input/%s", e->d_name);
		int fd = open(p, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
		if (fd < 0)
			continue;
		uint8_t bits[KEY_MAX / 8 + 1] = {0};
		if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(bits)), bits) < 0 || !BIT(bits, KEY_POWER)) {
			close(fd);
			continue;
		}
		keys[nkeys++] = fd;
	}
	closedir(d);
}

static int power_down_now(void)
{
	for (int i = 0; i < nkeys; i++) {
		uint8_t st[KEY_MAX / 8 + 1] = {0};
		if (ioctl(keys[i], EVIOCGKEY(sizeof(st)), st) >= 0 && BIT(st, KEY_POWER))
			return 1;
	}
	return 0;
}

/* ---- the screen (as archr-splash: /dev/fb0, 32 bpp, rotated) ---- */

struct screen {
	uint32_t *fb;
	int fb_w, fb_h, stride, rotation;
	size_t fb_len;
	int fd, tty, blanked;
	struct chg_layout l;
	uint32_t *canvas;
};

static void blit(struct screen *s)
{
	int lw = s->l.w, lh = s->l.h;
	for (int ly = 0; ly < lh; ly++) {
		const uint32_t *src = s->canvas + (size_t)ly * lw;
		uint32_t *fb = s->fb;
		switch (s->rotation) {
		case 90:
			for (int lx = 0; lx < lw; lx++)
				fb[(size_t)lx * s->stride + (s->fb_w - 1 - ly)] = src[lx];
			break;
		case 180:
			for (int lx = 0; lx < lw; lx++)
				fb[(size_t)(s->fb_h - 1 - ly) * s->stride + (s->fb_w - 1 - lx)] = src[lx];
			break;
		case 270:
			for (int lx = 0; lx < lw; lx++)
				fb[(size_t)(s->fb_h - 1 - lx) * s->stride + ly] = src[lx];
			break;
		default:
			memcpy(fb + (size_t)ly * s->stride, src, (size_t)lw * 4);
		}
	}
}

static int open_screen(struct screen *s)
{
	s->fd = open("/dev/fb0", O_RDWR | O_CLOEXEC);
	if (s->fd < 0)
		return -1;
	struct fb_var_screeninfo v;
	struct fb_fix_screeninfo f;
	if (ioctl(s->fd, FBIOGET_VSCREENINFO, &v) || ioctl(s->fd, FBIOGET_FSCREENINFO, &f) ||
	    v.bits_per_pixel != 32 || v.xres < 16 || v.yres < 16)
		return -1;
	s->fb_w = v.xres;
	s->fb_h = v.yres;
	s->stride = f.line_length / 4;
	s->fb_len = (size_t)f.line_length * v.yres;
	if (v.yoffset || v.xoffset) {
		v.xoffset = v.yoffset = 0;
		ioctl(s->fd, FBIOPAN_DISPLAY, &v);
	}
	s->fb = mmap(NULL, s->fb_len, PROT_READ | PROT_WRITE, MAP_SHARED, s->fd, 0);
	if (s->fb == MAP_FAILED) {
		s->fb = NULL;
		return -1;
	}
	/* Keep the text console off the screen (a late kernel or systemd line). */
	s->tty = open("/dev/tty0", O_RDWR | O_CLOEXEC);
	if (s->tty >= 0)
		ioctl(s->tty, KDSETMODE, KD_GRAPHICS);
	return 0;
}

static void backlight(int on)
{
	DIR *d = opendir("/sys/class/backlight");
	if (!d)
		return;
	struct dirent *e;
	while ((e = readdir(d))) {
		if (e->d_name[0] == '.')
			continue;
		char p[300];
		snprintf(p, sizeof(p), "/sys/class/backlight/%s/bl_power", e->d_name);
		write_str(p, on ? "0" : "4");
	}
	closedir(d);
}

static void screen_power(struct screen *s, int on)
{
	if (on == !s->blanked)
		return;
	if (on) {
		ioctl(s->fd, FBIOBLANK, FB_BLANK_UNBLANK);
		backlight(1);
	} else {
		backlight(0);
		ioctl(s->fd, FBIOBLANK, FB_BLANK_POWERDOWN);
	}
	s->blanked = !on;
}

/* Back as the boot expects it: lit, the text console's mode, black. */
static void close_screen(struct screen *s)
{
	if (s->fb) {
		screen_power(s, 1);
		memset(s->fb, 0, s->fb_len);
		munmap(s->fb, s->fb_len);
	}
	if (s->tty >= 0) {
		ioctl(s->tty, KDSETMODE, KD_TEXT);
		close(s->tty);
	}
	if (s->fd >= 0)
		close(s->fd);
	free(s->canvas);
}

/* ---- the loop ---- */

static int run(const char *dir)
{
	struct screen s = {.fd = -1, .tty = -1};
	struct chg_file f;
	uint32_t *art[2] = {NULL, NULL};
	int stage_in[2] = {0, 0};
	int rc = EXIT_FAIL;

	if (open_screen(&s) != 0) {
		fprintf(stderr, "archr-charge: no 32 bpp /dev/fb0\n");
		goto out_screen;
	}
	s.rotation = get_display_rotation();
	int swap = s.rotation == 90 || s.rotation == 270;
	int lw = swap ? s.fb_h : s.fb_w, lh = swap ? s.fb_w : s.fb_h;
	int size = chg_pick_size(lw, lh, SIZES, NSIZES);
	char path[512];
	snprintf(path, sizeof(path), "%s/charge-%d.chg", dir, size);
	if (!size || chg_open(path, &f) != 0 || f.size != size) {
		fprintf(stderr, "archr-charge: no art for %dx%d (%s)\n", lw, lh, path);
		goto out_screen;
	}
	s.l = chg_layout(lw, lh, size, f.baseline);
	s.canvas = malloc((size_t)lw * lh * 4);
	art[0] = malloc((size_t)size * size * 4);
	art[1] = malloc((size_t)size * size * 4);
	if (!s.canvas || !art[0] || !art[1])
		goto out;

	/* The battery, given a few seconds to show up. */
	int full = 0, cap = -1;
	for (int i = 0; i < 50 && !stop; i++) {
		if ((cap = battery(&full)) >= 0)
			break;
		usleep(100000);
	}
	if (cap < 0) {
		fprintf(stderr, "archr-charge: no battery capacity\n");
		goto out;
	}

	open_keys();
	governor_low();
	struct chg_state st;
	long long t = now_ms();
	chg_init(&st, t, power_down_now());
	chg_charger(&st, t, charger_online());
	long long next_poll = t + CHG_POLL_MS, next_keyscan = t + 2000;
	int shown_stage = -1, shown_percent = -1;

	while (!stop) {
		/* A loop that stops turning (it wakes at least once a second)
		 * ends the screen, and the caller falls back. */
		alarm(30);
		t = now_ms();
		if (t >= next_poll) {
			chg_charger(&st, t, charger_online());
			int c = battery(&full);
			if (c >= 0)
				cap = c;
			next_poll = t + CHG_POLL_MS;
		}
		/* POWER's driver may come up after us. */
		if (!nkeys && t >= next_keyscan) {
			open_keys();
			next_keyscan = t + 2000;
		}

		enum chg_action act = chg_tick(&st, t);
		if (act == CHG_BOOT) {
			rc = EXIT_BOOT;
			break;
		}
		if (act == CHG_UNPLUGGED || act == CHG_NO_CHARGER) {
			rc = act == CHG_UNPLUGGED ? EXIT_UNPLUGGED : EXIT_NO_CHARGER;
			break;
		}

		if (st.lit) {
			struct chg_look k = chg_look_for(cap, full);
			int stage = chg_phase(&st, t) ? k.b : k.a;
			if (s.blanked)
				shown_stage = -1; /* redraw after the screen was off */
			if (stage != shown_stage || k.percent != shown_percent) {
				int slot = stage_in[0] == stage ? 0 : stage_in[1] == stage ? 1 : -1;
				if (slot < 0) {
					/* keep the other stage of the blink decoded */
					slot = stage_in[0] == (stage == k.a ? k.b : k.a) ? 1 : 0;
					if (chg_stage(&f, stage, art[slot]) != 0) {
						fprintf(stderr, "archr-charge: bad art for stage %d\n", stage);
						goto out;
					}
					stage_in[slot] = stage;
				}
				chg_compose(s.canvas, &s.l, art[slot], &f, k.percent);
				blit(&s);
				shown_stage = stage;
				shown_percent = k.percent;
			}
			screen_power(&s, 1);
		} else {
			screen_power(&s, 0);
		}

		long long wake = chg_next_wake(&st, t, next_poll);
		if (!nkeys && next_keyscan < wake)
			wake = next_keyscan;
		struct pollfd pf[MAX_KEYS];
		for (int i = 0; i < nkeys; i++)
			pf[i] = (struct pollfd){.fd = keys[i], .events = POLLIN};
		long long wait = wake - now_ms();
		if (wait < 0)
			wait = 0;
		if (poll(pf, (nfds_t)nkeys, (int)wait) > 0) {
			for (int i = 0; i < nkeys; i++) {
				if (!(pf[i].revents & POLLIN))
					continue;
				struct input_event ev[16];
				ssize_t r;
				while ((r = read(keys[i], ev, sizeof(ev))) > 0) {
					for (size_t j = 0; j < (size_t)r / sizeof(ev[0]); j++)
						if (ev[j].type == EV_KEY && ev[j].code == KEY_POWER &&
						    ev[j].value != 2)
							chg_key(&st, now_ms(), ev[j].value != 0);
				}
			}
		}
	}
out:
	alarm(0);
	governor_restore();
	chg_close(&f);
out_screen:
	free(art[0]);
	free(art[1]);
	close_screen(&s);
	for (int i = 0; i < nkeys; i++)
		close(keys[i]);
	return rc;
}

int main(int argc, char **argv)
{
	const char *dir = "/usr/share/archr-splash";
	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--data") && i + 1 < argc) {
			dir = argv[++i];
		} else {
			fprintf(stderr, "usage: archr-charge [--data DIR]\n");
			return EXIT_FAIL;
		}
	}
	signal(SIGTERM, on_signal);
	signal(SIGINT, on_signal);
	signal(SIGHUP, SIG_IGN);
	return run(dir);
}

// SPDX-License-Identifier: GPL-2.0
// Copyright (C) 2026-present ArchR (https://github.com/archr-linux/Arch-R)
//
// archr-splash: the ArcherOS boot screen (Arrow Strike).
//
//   archr-splash start [--data DIR]... [--foreground]
//       play the animation on /dev/fb0 until "quit" (default DIR
//       /usr/share/archr-splash, files archeros-<width>.anim for the 16:9
//       art and archeros-<width>x<height>.anim for the 4:3 art). Of several
//       DIRs, the first with an art that plays: the person's boot screen,
//       then the system's
//   archr-splash check FILE  decode a whole .anim and print what it holds,
//                            one KEY=VALUE per line; 1 when it is no good
//   archr-splash msg TEXT    show TEXT as the current boot step
//   archr-splash quit        stop (sway does this before it takes the screen)
//
// msg and quit return 1 when no splash is running, at once.
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <sched.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#include "anim.h"
#include "dt_rotation.h"
#include <sys/resource.h>
#include "ipc.h"
#include "layout.h"
#include "pick.h"
#include "text.h"

/* the art's corner (#010519) as RGB565 shows it, before the first frame */
#define GROUND 0xff000418u

/* The art on disk: 16:9 first (view box 1600 wide), then 4:3 (1440 wide).
 * zoom = width * 1000 / view-box width: how big the logo comes out. */
static const struct art_size ARTS[] = {
	{480, 270, 300}, {640, 360, 400}, {720, 404, 450}, {1024, 576, 640},
	{480, 360, 333}, {640, 480, 444}, {720, 540, 500}, {1024, 768, 711},
};
#define ARTS_ALL 8
#define DIRS_MAX 4
static volatile sig_atomic_t stop;

static void on_signal(int sig)
{
	(void)sig;
	stop = 1;
}

struct screen {
	uint8_t *fb;
	int fb_w, fb_h, stride; /* stride in pixels */
	size_t fb_len;
	struct layout l;
	uint32_t *canvas; /* logical_w x logical_h */
};

static uint32_t lut565[65536];

static void lut_init(void)
{
	for (uint32_t c = 0; c < 65536; c++) {
		uint32_t r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
		lut565[c] = 0xff000000u | (r << 3 | r >> 2) << 16 | (g << 2 | g >> 4) << 8 |
			    (b << 3 | b >> 2);
	}
}

/* Copy canvas rows [y0, y1) to the framebuffer, rotated as the panel is. */
static void blit_rows(struct screen *s, int y0, int y1)
{
	uint32_t *fb = (uint32_t *)s->fb;
	int lw = s->l.logical_w;
	for (int ly = y0; ly < y1; ly++) {
		const uint32_t *src = s->canvas + (size_t)ly * lw;
		switch (s->l.rotation) {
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

static void fill(struct screen *s, int x, int y, int w, int h, uint32_t c)
{
	for (int j = y; j < y + h; j++)
		for (int i = x; i < x + w; i++)
			s->canvas[(size_t)j * s->l.logical_w + i] = c;
}

static int open_screen(struct screen *s)
{
	int fd = open("/dev/fb0", O_RDWR | O_CLOEXEC);
	if (fd < 0)
		return -1;
	struct fb_var_screeninfo v;
	struct fb_fix_screeninfo f;
	if (ioctl(fd, FBIOGET_VSCREENINFO, &v) || ioctl(fd, FBIOGET_FSCREENINFO, &f) ||
	    v.bits_per_pixel != 32) {
		close(fd);
		return -1;
	}
	s->fb_w = v.xres;
	s->fb_h = v.yres;
	s->stride = f.line_length / 4;
	s->fb_len = (size_t)f.line_length * v.yres;
	/* Show the first page: earlier boot output may have panned away. */
	if (v.yoffset || v.xoffset) {
		v.xoffset = v.yoffset = 0;
		ioctl(fd, FBIOPAN_DISPLAY, &v);
	}
	s->fb = mmap(NULL, s->fb_len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	close(fd);
	return s->fb == MAP_FAILED ? -1 : 0;
}

static int run(const char *const *dirs, int ndirs, int ipc_fd)
{
	struct screen s = {0};
	if (open_screen(&s) != 0)
		return 0; /* no framebuffer we can draw on: boot goes on as text */
	int rotation = get_display_rotation();
	struct anim a;
	int have_anim = pick_anim(&a, &s.l, dirs, ndirs, s.fb_w, s.fb_h, rotation, ARTS,
				  ARTS_ALL) == 0;
	int lw = s.l.logical_w, lh = s.l.logical_h;
	s.canvas = malloc((size_t)lw * lh * 4);
	if (!s.canvas)
		return 0;
	/* Over the art, its top left colour; under it, the strip of the boot
	 * step too, the one it has at the left edge down there. At its sides
	 * each row goes on with the colour it ends in. */
	uint32_t ground = GROUND, under = GROUND;
	int settled = 0;
	fill(&s, 0, 0, lw, lh, ground);

	uint16_t *frame = have_anim ? calloc((size_t)a.width * a.height, 2) : NULL;
	if (have_anim && !frame) {
		anim_close(&a);
		have_anim = 0;
	}
	int fps = have_anim ? a.fps : 25;
	if (have_anim)
		lut_init();

	/* Status line along the bottom (the art's own dots show progress;
	 * the line keeps the place the old bar gave it). */
	int scale = lh >= 600 ? 2 : 1;
	int bar_h = lh / 160 > 2 ? lh / 160 : 2;
	int bar_y = lh - lh * 5 / 100 - bar_h;
	int text_h = TEXT_CELL_H * scale;
	int text_y = bar_y - 6 * scale - text_h;
	int band_y = text_y, band_h = lh - text_y;
	int edge = layout_edge_row(&s.l, band_y);
	int art_end = s.l.y0 + s.l.art_h < band_y ? s.l.y0 + s.l.art_h : band_y;
	char status[IPC_MAX] = "";
	int status_dirty = 1;

	blit_rows(&s, 0, lh);
	/* The animation keeps the clock: frames are due at t0 + k / fps. A
	 * player starved by the boot (it yields to the boot) decodes the frames
	 * it is late for and draws only the last, instead of playing every one
	 * late, which on an R36S made the art crawl at half speed. */
	struct timespec t0, next;
	clock_gettime(CLOCK_MONOTONIC, &t0);
	long shown = 0;
	while (!stop) {
		char cmd[IPC_MAX];
		while (ipc_recv(ipc_fd, cmd, sizeof(cmd)) > 0) {
			if (cmd[0] == 'Q')
				stop = 1;
			else if (cmd[0] == 'M' && cmd[1] == ' ') {
				snprintf(status, sizeof(status), "%s", cmd + 2);
				status_dirty = 1;
			}
		}
		if (stop)
			break;

		if (have_anim) {
			struct timespec now;
			clock_gettime(CLOCK_MONOTONIC, &now);
			long due = anim_frames_due((now.tv_sec - t0.tv_sec) * 1000000000LL +
						       (now.tv_nsec - t0.tv_nsec), fps);
			long late = due - shown;
			shown += late > 1 ? late : 1;
			if (anim_advance(&a, frame, late) == 0) {
				/* The art went through RGB565: paint the rest of the screen
				 * with its own colours, so there is no seam. What is under
				 * the art follows the intro and then holds still: a loop
				 * that moves there must not make the strip flicker. */
				uint32_t top = lut565[frame[0]];
				uint32_t low = settled ? under : lut565[frame[(size_t)edge * a.width]];
				int whole = top != ground || low != under;
				settled = a.in_loop;
				if (whole) {
					ground = top;
					under = low;
					fill(&s, 0, 0, lw, art_end, ground);
					fill(&s, 0, art_end, lw, lh - art_end, under);
					status_dirty = 1;
					blit_rows(&s, 0, s.l.y0);
					blit_rows(&s, art_end, band_y);
				}
				/* only the rows this frame changed, never over the boot-step
				 * band: the text lives there */
				int y1 = whole ? a.height : a.dirty_y1;
				if (y1 > art_end - s.l.y0)
					y1 = art_end - s.l.y0;
				int y0 = whole ? 0 : a.dirty_y0 < y1 ? a.dirty_y0 : y1;
				for (int y = y0; y < y1; y++) {
					uint32_t *dst = s.canvas + (size_t)(s.l.y0 + y) * lw + s.l.x0;
					const uint16_t *src = frame + (size_t)y * a.width;
					for (int x = 0; x < a.width; x++)
						dst[x] = lut565[src[x]];
					fill(&s, 0, s.l.y0 + y, s.l.x0, 1, dst[0]);
					fill(&s, s.l.x0 + a.width, s.l.y0 + y, lw - s.l.x0 - a.width, 1,
					     dst[a.width - 1]);
				}
				if (y1 > y0)
					blit_rows(&s, s.l.y0 + y0, s.l.y0 + y1);
			} else {
				have_anim = 0; /* cut short: keep the last good frame */
			}
		}

		if (status_dirty) {
			fill(&s, 0, band_y, lw, band_h, under);
			char line[IPC_MAX];
			int tw = text_fit(status, lw - 16, scale, line, sizeof(line));
			if (tw)
				text_draw(s.canvas, lw, (lw - tw) / 2, text_y, line, text_ink(under),
					  scale);
		}
		if (status_dirty)
			blit_rows(&s, band_y, lh);
		status_dirty = 0;

		if (!have_anim)
			shown++;
		long long at = (long long)shown * 1000000000LL / fps;
		next.tv_sec = t0.tv_sec + (time_t)(at / 1000000000LL);
		next.tv_nsec = t0.tv_nsec + (long)(at % 1000000000LL);
		while (next.tv_nsec >= 1000000000L) {
			next.tv_nsec -= 1000000000L;
			next.tv_sec++;
		}
		while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL) == EINTR && !stop)
			;
	}
	if (have_anim || frame)
		anim_close(&a);
	free(frame);
	munmap(s.fb, s.fb_len);
	free(s.canvas);
	return 0;
}

static int start(int argc, char **argv)
{
	const char *dirs[DIRS_MAX] = {"/usr/share/archr-splash"};
	int ndirs = 0, foreground = 0;
	for (int i = 2; i < argc; i++) {
		if (!strcmp(argv[i], "--data") && i + 1 < argc && ndirs < DIRS_MAX)
			dirs[ndirs++] = argv[++i];
		else if (!strcmp(argv[i], "--foreground"))
			foreground = 1;
	}
	int fd = ipc_bind(IPC_NAME);
	if (fd < 0)
		return 0; /* one is running already */
	if (!foreground) {
		pid_t pid = fork();
		if (pid < 0)
			return 1;
		if (pid > 0)
			return 0;
		setsid();
		int null = open("/dev/null", O_RDWR);
		if (null >= 0) {
			dup2(null, 0);
			dup2(null, 1);
			dup2(null, 2);
			if (null > 2)
				close(null);
		}
		/* Not keep the initramfs or a mount busy. */
		if (chdir("/") != 0)
			return 1;
	}
	/* The boot comes first, but not to the point of a frozen screen. As
	 * SCHED_IDLE an R36S boot left the player whole seconds without CPU
	 * (8-12 of 25 fps with the four cores busy); at nice 10 it keeps
	 * 24.6 fps and still yields: it spends 2% of one core (0.2 s of CPU
	 * every 10 s) and the boot keeps the rest. */
	setpriority(PRIO_PROCESS, 0, 10);
	signal(SIGTERM, on_signal);
	signal(SIGINT, on_signal);
	signal(SIGHUP, SIG_IGN);
	return run(dirs, ndirs ? ndirs : 1, fd);
}

static int check(const char *path)
{
	struct anim_info i;
	if (anim_check(path, &i, ARTS, ARTS_ALL) != 0) {
		fprintf(stderr, "archr-splash: %s: not a boot screen this player can show\n", path);
		return 1;
	}
	printf("width=%d\nheight=%d\nfps=%d\nintro_frames=%d\nloop_frames=%d\nbytes=%ld\n"
	       "intro_pixels=%lld\nloop_pixels=%lld\n",
	       i.width, i.height, i.fps, i.intro_frames, i.loop_frames, i.bytes, i.intro_pixels,
	       i.loop_pixels);
	return 0;
}

int main(int argc, char **argv)
{
	if (argc >= 2 && !strcmp(argv[1], "start"))
		return start(argc, argv);
	if (argc >= 3 && !strcmp(argv[1], "msg")) {
		char m[IPC_MAX];
		snprintf(m, sizeof(m), "M %s", argv[2]);
		return ipc_send(IPC_NAME, m) == 0 ? 0 : 1;
	}
	if (argc == 3 && !strcmp(argv[1], "check"))
		return check(argv[2]);
	if (argc >= 2 && !strcmp(argv[1], "quit"))
		return ipc_send(IPC_NAME, "Q") == 0 ? 0 : 1;
	fprintf(stderr, "usage: archr-splash start [--data DIR]... [--foreground] | check FILE | msg TEXT | quit\n");
	return 2;
}

// SPDX-License-Identifier: GPL-2.0
// Copyright (C) 2026-present ArchR (https://github.com/archr-linux/Arch-R)
//
// Host tests for the splash's command socket.
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "ipc.h"

static int failures;
#define CHECK(cond)                                                            \
	do {                                                                   \
		if (!(cond)) {                                                 \
			fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, \
				__LINE__, #cond);                              \
			failures++;                                            \
		}                                                              \
	} while (0)

static double now_ms(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static void test_ipc_roundtrip(void)
{
	char name[64];
	snprintf(name, sizeof(name), "archr-splash-test-%d", (int)getpid());
	int fd = ipc_bind(name);
	CHECK(fd >= 0);
	char buf[256];
	CHECK(ipc_recv(fd, buf, sizeof(buf)) < 0); /* nothing yet, no block */
	CHECK(ipc_send(name, "M Hello") == 0);
	CHECK(ipc_send(name, "Q") == 0);
	CHECK(ipc_recv(fd, buf, sizeof(buf)) == 7 && strcmp(buf, "M Hello") == 0);
	CHECK(ipc_recv(fd, buf, sizeof(buf)) == 1 && strcmp(buf, "Q") == 0);
	close(fd);
}

static void test_ipc_no_server(void)
{
	double t0 = now_ms();
	CHECK(ipc_send("archr-splash-test-nobody", "Q") != 0);
	CHECK(now_ms() - t0 < 100);
}

int main(void)
{
	test_ipc_roundtrip();
	test_ipc_no_server();
	if (failures) {
		fprintf(stderr, "%d check(s) failed\n", failures);
		return 1;
	}
	puts("test_ipc: all passed");
	return 0;
}

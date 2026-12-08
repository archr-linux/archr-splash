// SPDX-License-Identifier: GPL-2.0
// Copyright (C) 2026-present ArchR (https://github.com/archr-linux/Arch-R)
#include "ipc.h"

#include <stddef.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

static socklen_t addr_of(const char *name, struct sockaddr_un *a)
{
	memset(a, 0, sizeof(*a));
	a->sun_family = AF_UNIX;
	size_t n = strlen(name);
	if (n > sizeof(a->sun_path) - 1)
		n = sizeof(a->sun_path) - 1;
	memcpy(a->sun_path + 1, name, n); /* sun_path[0] = 0: abstract */
	return (socklen_t)(offsetof(struct sockaddr_un, sun_path) + 1 + n);
}

int ipc_bind(const char *name)
{
	struct sockaddr_un a;
	socklen_t len = addr_of(name, &a);
	int fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
	if (fd < 0)
		return -1;
	if (bind(fd, (struct sockaddr *)&a, len) != 0) {
		close(fd);
		return -1;
	}
	return fd;
}

int ipc_send(const char *name, const char *msg)
{
	struct sockaddr_un a;
	socklen_t len = addr_of(name, &a);
	int fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
	if (fd < 0)
		return -1;
	size_t n = strlen(msg);
	if (n > IPC_MAX - 1)
		n = IPC_MAX - 1;
	ssize_t r = sendto(fd, msg, n, 0, (struct sockaddr *)&a, len);
	close(fd);
	return r == (ssize_t)n ? 0 : -1;
}

ssize_t ipc_recv(int fd, char *buf, size_t len)
{
	if (len == 0)
		return -1;
	ssize_t r = recv(fd, buf, len - 1, 0);
	if (r < 0)
		return -1;
	buf[r] = 0;
	return r;
}

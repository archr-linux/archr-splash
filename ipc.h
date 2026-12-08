// SPDX-License-Identifier: GPL-2.0
// Copyright (C) 2026-present ArchR (https://github.com/archr-linux/Arch-R)
#ifndef IPC_H
#define IPC_H

#include <stddef.h>
#include <sys/types.h>

/* The splash takes commands on an abstract Unix datagram socket: it has no
 * path, so it is reachable from the initramfs and after switch_root alike.
 * Commands: "M <text>" shows text as the boot step, "Q" quits. */
#define IPC_NAME "archr-splash"
#define IPC_MAX 256

/* Bind the receiving end; a non-blocking fd, or -1. */
int ipc_bind(const char *name);
/* Send one command; 0 when delivered, -1 when nobody listens (never waits). */
int ipc_send(const char *name, const char *msg);
/* Read one waiting command into buf (NUL-terminated); its length, or -1
 * when there is none. */
ssize_t ipc_recv(int fd, char *buf, size_t len);

#endif

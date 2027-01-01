# SPDX-License-Identifier: GPL-2.0
# Copyright (C) 2026-present ArchR (https://github.com/archr-linux/Arch-R)

CORE=anim.c pick.c layout.c text.c font8x16.c
SRCS=main.c ipc.c dt_rotation.c $(CORE)
OBJS=$(SRCS:.c=.o)
TARGET=archr-splash

# libzstd is linked statically: the binary also runs from the initramfs.
ZSTD_LIBS?=-l:libzstd.a

PREFIX=/usr
BINDIR=$(PREFIX)/bin
DATADIR=$(PREFIX)/share/archr-splash

CFLAGS+=-std=gnu11 -Wall -Wextra -O2

.PHONY: all clean install test

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(OBJS) -o $(TARGET) $(LDFLAGS) $(ZSTD_LIBS)

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

install: $(TARGET)
	install -d $(DESTDIR)$(BINDIR) $(DESTDIR)$(DATADIR)
	install -m 755 $(TARGET) $(DESTDIR)$(BINDIR)
	install -m 644 assets/*.anim $(DESTDIR)$(DATADIR)

# Host tests (cc, the system libzstd).
HOSTCC?=cc
TEST_CFLAGS=-std=gnu11 -Wall -Wextra -O1 -g -I.
test:
	$(HOSTCC) $(TEST_CFLAGS) tests/test_core.c $(CORE) -lzstd -o tests/test_core
	./tests/test_core
	@if [ -f tests/test_ipc.c ]; then \
		$(HOSTCC) $(TEST_CFLAGS) tests/test_ipc.c ipc.c -o tests/test_ipc && ./tests/test_ipc; \
	fi

clean:
	rm -f $(OBJS) $(TARGET) tests/test_core tests/test_ipc

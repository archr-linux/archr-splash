# SPDX-License-Identifier: GPL-2.0
# Copyright (C) 2026-present ArchR (https://github.com/archr-linux/Arch-R)

CORE=anim.c pick.c layout.c text.c font8x16.c
SRCS=main.c ipc.c dt_rotation.c $(CORE)
OBJS=$(SRCS:.c=.o)
TARGET=archr-splash
# The charging screen (archr-charge-boot runs it when only the charger
# turned the console on).
CHARGE_SRCS=charge.c charge_core.c dt_rotation.c
CHARGE_OBJS=$(CHARGE_SRCS:.c=.o)
CHARGE=archr-charge

# libzstd is linked statically: the binary also runs from the initramfs.
ZSTD_LIBS?=-l:libzstd.a

PREFIX=/usr
BINDIR=$(PREFIX)/bin
DATADIR=$(PREFIX)/share/archr-splash

CFLAGS+=-std=gnu11 -Wall -Wextra -O2

.PHONY: all clean install test charge-render

all: $(TARGET) $(CHARGE)

$(TARGET): $(OBJS)
	$(CC) $(OBJS) -o $(TARGET) $(LDFLAGS) $(ZSTD_LIBS)

$(CHARGE): $(CHARGE_OBJS)
	$(CC) $(CHARGE_OBJS) -o $(CHARGE) $(LDFLAGS) $(ZSTD_LIBS)

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

install: $(TARGET) $(CHARGE)
	install -d $(DESTDIR)$(BINDIR) $(DESTDIR)$(DATADIR)
	install -m 755 $(TARGET) $(DESTDIR)$(BINDIR)
	install -m 644 assets/*.anim $(DESTDIR)$(DATADIR)

# Host tests (cc, the system libzstd).
HOSTCC?=cc
TEST_CFLAGS=-std=gnu11 -Wall -Wextra -O1 -g -I.
test:
	$(HOSTCC) $(TEST_CFLAGS) tests/test_core.c $(CORE) -lzstd -o tests/test_core
	./tests/test_core
	$(HOSTCC) $(TEST_CFLAGS) tests/test_charge.c charge_core.c -lzstd -o tests/test_charge
	./tests/test_charge
	@if [ -f tests/test_ipc.c ]; then \
		$(HOSTCC) $(TEST_CFLAGS) tests/test_ipc.c ipc.c -o tests/test_ipc && ./tests/test_ipc; \
	fi

clean:
	rm -f $(OBJS) $(CHARGE_OBJS) $(TARGET) $(CHARGE) tests/test_core tests/test_ipc \
		tests/test_charge tests/charge_render

# The charging screen as archr-charge draws it, for comparing with the
# mock-up: tools/charge-captures.sh OUTDIR [MOCKDIR] builds this and writes
# PNG captures.
charge-render:
	$(HOSTCC) $(TEST_CFLAGS) tests/charge_render.c charge_core.c -lzstd -o tests/charge_render

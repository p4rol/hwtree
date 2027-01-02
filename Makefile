# Copyright (c) 2026 p4rol
#
# Permission to use, copy, modify, and distribute this software for any
# purpose with or without fee is hereby granted, provided that the above
# copyright notice and this permission notice appear in all copies.
#
# THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
# WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
# MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
# ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
# WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
# ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
# OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
#
# hwtree: OpenBSD only. Works with BSD make.

PROG=		hwtree
PREFIX?=	/usr/local
BINDIR?=	$(PREFIX)/bin
MANDIR?=	$(PREFIX)/man
FISHDIR?=	$(PREFIX)/share/fish/vendor_completions.d

CC?=		cc
CFLAGS?=	-O2 -g
WARNFLAGS=	-std=c99 -Wall -Wextra -Wpedantic -Wshadow -Wpointer-arith \
		-Wcast-qual -Wstrict-prototypes -Wmissing-prototypes \
		-Wformat=2 -Werror
ALL_CFLAGS=	$(WARNFLAGS) $(CFLAGS) -Isrc

LIBSRCS=	src/dmesg.c src/explain.c src/hide.c src/intr.c src/manual.c src/net.c src/model.c src/pci.c src/qr.c src/rows.c src/snapshot.c \
		src/source.c src/util.c src/views.c
SRCS=		src/main.c src/screen.c $(LIBSRCS)
HDRS=		src/hwtree.h

all: $(PROG)

$(PROG): $(SRCS) $(HDRS)
	$(CC) $(ALL_CFLAGS) $(LDFLAGS) -o $@ $(SRCS) -lcurses -lz

tests/test_unit: tests/test_unit.c $(LIBSRCS) $(HDRS)
	$(CC) $(ALL_CFLAGS) -o $@ tests/test_unit.c $(LIBSRCS) -lz

# Needs no root and no hardware: unit tests, the golden output of every
# view for each case in tests/cases, the private values, QR codes, the
# screen (in tmux), the pictures, the fish completions and the documents.
test: $(PROG) tests/test_unit
	./tests/test_unit
	sh tests/test_golden.sh
	sh tests/test_private.sh
	sh tests/test_qr.sh
	sh tests/test_screen.sh
	sh tests/test_screenshots.sh
	sh tests/test_fish.sh
	sh tests/test_docs.sh
	sh tests/test_licence.sh

# The machine this runs on: a snapshot read back gives the same output as
# a live run, and every disk and interface is in the tree.
test-live: $(PROG)
	sh tests/test_live.sh

# Writes the golden output again from the current build; check the diff.
golden: $(PROG) tests/test_unit
	sh tests/test_golden.sh -g
	sh tests/test_qr.sh -g
	sh tests/test_screen.sh -g

# Draws the pictures in docs/screenshots again; look at them before a
# commit.
screenshots: $(PROG)
	sh tools/screenshots.sh

install: $(PROG)
	install -d $(DESTDIR)$(BINDIR) $(DESTDIR)$(MANDIR)/man1 \
	    $(DESTDIR)$(MANDIR)/man7 $(DESTDIR)$(FISHDIR)
	install -m 555 $(PROG) $(DESTDIR)$(BINDIR)/$(PROG)
	install -m 444 hwtree.1 $(DESTDIR)$(MANDIR)/man1/hwtree.1
	install -m 444 hwtree-dmesg.7 $(DESTDIR)$(MANDIR)/man7/hwtree-dmesg.7
	install -m 444 hwtree.fish $(DESTDIR)$(FISHDIR)/hwtree.fish

clean:
	rm -f $(PROG) tests/test_unit

.PHONY: all test test-live golden screenshots install clean

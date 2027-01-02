/*
 * Copyright (c) 2026 p4rol
 *
 * Permission to use, copy, modify, and distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */

/*
 * hwtree: the hardware of an OpenBSD machine as a tree, as blocks, as a
 * list or on a screen.  It only reads.
 */

#include <sys/ioctl.h>

#include <err.h>
#include <errno.h>
#include <langinfo.h>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "hwtree.h"

static void __dead
usage(void)
{
	fprintf(stderr,
	    "usage: hwtree [-d | -I | -l] [-pv] [-f path] [device ...]\n"
	    "       hwtree -b | -i [-pv] [-f path]\n"
	    "       hwtree [-p] [-f path] -S dir\n"
	    "       hwtree -V\n");
	exit(2);
}

static int
term_width(void)
{
	struct winsize ws;
	const char *cols, *e;
	int w;

	if (isatty(STDOUT_FILENO) && ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 &&
	    ws.ws_col > 0)
		return ws.ws_col;
	if ((cols = getenv("COLUMNS")) != NULL && *cols != '\0') {
		w = strtonum(cols, 20, 1000, &e);
		if (e == NULL)
			return w;
	}
	return 80;
}

static void
xunveil(const char *path, const char *perm)
{
	if (unveil(path, perm) == -1)
		err(1, "unveil %s", path ? path : "");
}

/* A second read of a source, after the first one. */
static void
read_again(struct snap *snap, enum src i)
{
	char *t, *both;

	if (snap->text[i] == NULL || (t = live_source(i)) == NULL)
		return;
	both = xasprintf("%s%s", snap->text[i], t);
	free(snap->text[i]);
	snap->text[i] = both;
	free(t);
}

int
main(int argc, char *argv[])
{
	struct snap *snap;
	struct model *m;
	struct live how = { 0, 0, 1 };
	const char *fdir = NULL, *sdir = NULL;
	int ch, bflag = 0, dflag = 0, lflag = 0, iflag = 0, Iflag = 0, pflag = 0;
	int vflag = 0;
	int width, utf8, filter = 0;

	setlocale(LC_CTYPE, "");
	utf8 = strcmp(nl_langinfo(CODESET), "UTF-8") == 0;
	tzset();
	while ((ch = getopt(argc, argv, "bdf:IilpS:vV")) != -1) {
		switch (ch) {
		case 'b':
			bflag = 1;
			break;
		case 'd':
			dflag = 1;
			break;
		case 'f':
			fdir = optarg;
			break;
		case 'I':
			Iflag = 1;
			break;
		case 'i':
			iflag = 1;
			break;
		case 'l':
			lflag = 1;
			break;
		case 'p':
			pflag = 1;
			break;
		case 'S':
			sdir = optarg;
			break;
		case 'v':
			vflag = 1;
			break;
		case 'V':
			printf("hwtree %s\n", HWTREE_VERSION);
			return 0;
		default:
			usage();
		}
	}
	argc -= optind;
	argv += optind;
	if (bflag + dflag + Iflag + lflag + iflag > 1 || (sdir != NULL &&
	    (bflag || dflag || Iflag || lflag || iflag || argc > 0)) ||
	    ((iflag || bflag) && argc > 0))
		usage();
	glyphs_init(utf8);
	width = term_width();

	snap = xcalloc(1, sizeof(*snap));
	if (iflag)
		return screen_run(snap, fdir == NULL, pflag, vflag, fdir) ? 1 : 0;

	if (sdir != NULL && snap_mkdir(sdir) == -1)
		return 1;
	if (fdir != NULL) {
		if (strcmp(fdir, "-") != 0)
			xunveil(fdir, "r");
	} else {
		xunveil("/var/run/dmesg.boot", "r");
		xunveil("/dev", "r");
	}
	/* The section 4 manuals, for the drivers source. */
	if (unveil(MAN4DIR, "r") == -1 && errno != ENOENT)
		err(1, "unveil %s", MAN4DIR);
	if (sdir != NULL)
		xunveil(sdir, "rwc");
	xunveil(NULL, NULL);

	if (fdir != NULL) {
		if (pledge("stdio rpath wpath cpath", NULL) == -1)
			err(1, "pledge");
		if (snap_load(snap, fdir) == -1)
			return 1;
		if (snap->private)
			warnx("%s was saved with -p: it holds private values",
			    fdir);
		/* The text may hold private values: -p saves it as PRIVATE. */
		snap->private = 1;
		/* An older snapshot: the drivers from the manuals here. */
		if (snap->text[SRC_DRIVERS] == NULL)
			snap->text[SRC_DRIVERS] = drivers_text(snap);
	} else {
		how.pci = geteuid() == 0;
		how.usb = 1;
		live_read(snap, &how);
		snap->private = 1;
		/*
		 * A second read of the interrupts and the network counters,
		 * 1 second later, for the rates now: -I, and a snapshot.
		 */
		if ((Iflag || sdir != NULL) && (snap->text[SRC_INTR] != NULL ||
		    (sdir != NULL && snap->text[SRC_NET] != NULL))) {
			struct timespec one = { 1, 0 };

			nanosleep(&one, NULL);
			read_again(snap, SRC_INTR);
			if (sdir != NULL)
				read_again(snap, SRC_NET);
		}
		if (snap->text[SRC_DMESG_BOOT] == NULL &&
		    snap->text[SRC_DMESG] == NULL)
			errx(1, "no boot messages: /var/run/dmesg.boot and "
			    "the message buffer cannot be read");
	}
	if (pledge(sdir != NULL ? "stdio wpath cpath" : "stdio", NULL) == -1)
		err(1, "pledge");
	if (!pflag)
		hide_snap(snap);
	if (sdir != NULL) {
		if (snap_save(snap, sdir) == -1)
			return 1;
		snap_free(snap);
		return 0;
	}
	if (pledge("stdio", NULL) == -1)
		err(1, "pledge");

	m = model_build(snap);
	if (dflag) {
		for (ch = 0; ch < argc; ch++)
			if (model_find(m, argv[ch]) == NULL) {
				warnx("no device %s", argv[ch]);
				return 1;
			}
	} else if (argc > 0 && !Iflag) {
		if (model_select(m, argv, argc) == -1)
			return 1;
		filter = 1;
	}
	if (Iflag) {
		if (view_interrupts(stdout, m, fdir, argv, argc, vflag) == -1)
			return 1;
	} else if (dflag)
		view_drivers(stdout, m, width, argv, argc);
	else if (bflag)
		view_blocks(stdout, m, width, vflag);
	else if (lflag)
		view_list(stdout, m, filter);
	else
		view_tree(stdout, m, width, vflag, filter);
	model_free(m);
	snap_free(snap);
	if (fflush(stdout) == EOF || ferror(stdout))
		err(1, "stdout");
	return 0;
}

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

/* Snapshots: one file for each source in a directory. */

#include <sys/stat.h>

#include <err.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "hwtree.h"

#define SNAP_MAX	(16 * 1024 * 1024)	/* per file */

/* All of fd, at most SNAP_MAX bytes; path names it in the messages. */
static char *
read_fd(int fd, const char *path, int *error)
{
	struct buf b = { 0 };
	char chunk[8192];
	ssize_t n;

	while ((n = read(fd, chunk, sizeof(chunk))) > 0) {
		if (b.len + n > SNAP_MAX) {
			warnx("%s: larger than %d bytes", path, SNAP_MAX);
			*error = 1;
			break;
		}
		buf_addn(&b, chunk, n);
	}
	if (n == -1) {
		warn("%s", path);
		*error = 1;
	}
	if (*error) {
		free(b.s);
		return NULL;
	}
	return buf_take(&b);
}

static char *
load(const char *dir, const char *name, int *error)
{
	char path[1024], *t;
	int fd;

	snprintf(path, sizeof(path), "%s/%s", dir, name);
	if ((fd = open(path, O_RDONLY)) == -1) {
		if (errno != ENOENT) {
			warn("%s", path);
			*error = 1;
		}
		return NULL;
	}
	t = read_fd(fd, path, error);
	close(fd);
	return t;
}

/*
 * A dmesg file, or "-" for the standard input: the text goes in as the
 * message buffer, which can hold more than one boot.  What hwtree did to
 * the text goes to the standard error, and into s->note for the screen.
 */
static int
load_dmesg(struct snap *s, const char *path)
{
	const char *name = strcmp(path, "-") == 0 ? "the standard input" : path;
	struct buf note = { 0 };
	char *raw, *last;
	int fd = STDIN_FILENO, error = 0, boots, quoted;

	if (strcmp(path, "-") != 0 && (fd = open(path, O_RDONLY)) == -1) {
		warn("%s", path);
		return -1;
	}
	raw = read_fd(fd, name, &error);
	if (fd != STDIN_FILENO)
		close(fd);
	if (error)
		return -1;
	s->text[SRC_DMESG] = dmesg_clean(raw, &boots, &quoted, &last);
	free(raw);
	if (strspn(s->text[SRC_DMESG], " \t\n") == strlen(s->text[SRC_DMESG])) {
		warnx("%s: no boot messages in it", name);
		free(last);
		return -1;
	}
	if (boots > 1) {
		warnx("%s: %d boots: hwtree shows the last one, OpenBSD %s",
		    name, boots, last);
		buf_printf(&note, "%d boots: this is the last, OpenBSD %s", boots,
		    last);
	}
	if (quoted) {
		warnx("%s: the quote marks (\"> \") of a mail are removed", name);
		buf_printf(&note, "%sthe quote marks are removed",
		    note.len ? "; " : "");
	}
	if (boots == 0) {
		warnx("%s: no line \"OpenBSD ...\": the start of the boot is "
		    "missing", name);
		buf_printf(&note, "%sthe start of the boot is missing",
		    note.len ? "; " : "");
	}
	if (note.len)
		s->note = xasprintf("%s: %s", name, note.s);
	free(note.s);
	free(last);
	return 0;
}

/* Returns 0, or -1 after a message. */
int
snap_load(struct snap *s, const char *dir)
{
	struct stat st;
	char path[1024];
	int i, error = 0, any = 0;

	if (strcmp(dir, "-") == 0)
		return load_dmesg(s, dir);
	if (stat(dir, &st) == -1) {
		warn("%s", dir);
		return -1;
	}
	if (S_ISREG(st.st_mode))
		return load_dmesg(s, dir);
	if (!S_ISDIR(st.st_mode)) {
		warnx("%s: not a snapshot folder or a dmesg file", dir);
		return -1;
	}
	for (i = 0; i < NSRC; i++) {
		s->text[i] = load(dir, src_file[i], &error);
		if (s->text[i] != NULL)
			any = 1;
	}
	if (error)
		return -1;
	if (!any || (s->text[SRC_DMESG_BOOT] == NULL &&
	    s->text[SRC_DMESG] == NULL)) {
		warnx("%s: no dmesg.boot or dmesg file", dir);
		return -1;
	}
	snprintf(path, sizeof(path), "%s/PRIVATE", dir);
	s->private = access(path, F_OK) == 0;
	return 0;
}

static int
save(const char *dir, const char *name, const char *text)
{
	char path[1024];
	size_t len = strlen(text), off = 0;
	ssize_t n;
	int fd;

	snprintf(path, sizeof(path), "%s/%s", dir, name);
	if ((fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0644)) == -1) {
		warn("%s", path);
		return -1;
	}
	while (off < len) {
		if ((n = write(fd, text + off, len - off)) == -1) {
			warn("%s", path);
			close(fd);
			return -1;
		}
		off += n;
	}
	if (close(fd) == -1) {
		warn("%s", path);
		return -1;
	}
	return 0;
}

/*
 * The directory must not exist: a snapshot never replaces files.  It is
 * made before unveil(2), so that the files in it are covered.
 */
int
snap_mkdir(const char *dir)
{
	if (mkdir(dir, 0755) == -1) {
		warn("%s", dir);
		return -1;
	}
	return 0;
}

int
snap_save(const struct snap *s, const char *dir)
{
	int i;

	for (i = 0; i < NSRC; i++)
		if (s->text[i] != NULL && save(dir, src_file[i], s->text[i]) == -1)
			return -1;
	if (s->private && save(dir, "PRIVATE",
	    "This snapshot holds private values: it was saved with -p.\n") == -1)
		return -1;
	return 0;
}

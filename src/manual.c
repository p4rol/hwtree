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
 * The drivers source: for each driver in the boot messages, the section 4
 * manual that names it and the one line of its NAME section (.Nd).  A
 * page can name more than one driver (.Nm usb , uhub), as apropos(1)
 * finds them.  The pages are read once, before pledge(2).
 */

#include <sys/types.h>

#include <ctype.h>
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "hwtree.h"


struct entry {
	char	*name;		/* uhub */
	char	*page;		/* usb */
	char	*desc;		/* introduction to Universal Serial Bus support */
	int	 rank;		/* 2: the page of that name, 1: an arch page */
};

static struct entry *idx;
static size_t nidx;
static char *idx_machine;

/* The mdoc escapes that a .Nd line uses, as plain text. */
char *
man_text(const char *s)
{
	static const struct { const char *esc, *text; } map[] = {
		{ "\\(em", "\xe2\x80\x94" }, { "\\(en", "\xe2\x80\x93" },
		{ "\\(aq", "'" }, { "\\(dq", "\"" }, { "\\(mu", "\xc3\x97" },
		{ "\\(Lq", "\"" }, { "\\(Rq", "\"" }, { "\\(lq", "\"" },
		{ "\\(rq", "\"" }, { "\\-", "-" }, { "\\&", "" }, { "\\e", "\\" },
		{ "\\~", " " }, { "\\ ", " " }, { "\\|", "" }, { "\\^", "" },
	};
	struct buf b = { 0 };
	size_t i;

	buf_add(&b, "");
	while (*s) {
		if (*s == '\\') {
			for (i = 0; i < sizeof(map) / sizeof(map[0]); i++)
				if (starts(s, map[i].esc))
					break;
			if (i < sizeof(map) / sizeof(map[0])) {
				buf_add(&b, map[i].text);
				s += strlen(map[i].esc);
				continue;
			}
			if (s[1] == 'f' && s[2] != '\0') {	/* \fB, \fR: fonts */
				s += 3;
				continue;
			}
			if (s[1] == '(' && s[2] && s[3]) {	/* other names */
				s += 4;
				continue;
			}
		}
		buf_addn(&b, s, 1);
		s++;
	}
	return trim(buf_take(&b));
}

/* The names (.Nm) and the line (.Nd) of the NAME section of a page. */
int
man_header(const char *text, struct lines *names, char **desc)
{
	struct lines l = { 0 };
	size_t i;
	int inname = 0;

	*desc = NULL;
	lines_split(&l, text);
	for (i = 0; i < l.n && *desc == NULL; i++) {
		char *line = l.v[i], *w, *last;

		if (starts(line, ".Sh ")) {
			if (inname)
				break;
			inname = strstr(line, "NAME") != NULL;
			continue;
		}
		if (!inname)
			continue;
		if (starts(line, ".Nm ")) {
			for (w = strtok_r(line + 4, " \t", &last); w != NULL;
			    w = strtok_r(NULL, " \t", &last)) {
				size_t n = strlen(w);

				while (n > 0 && w[n - 1] == ',')
					n--;
				if (n > 0 && islower((unsigned char)w[0]))
					lines_add(names, xstrndup(w, n));
			}
		} else if (starts(line, ".Nd "))
			*desc = man_text(line + 4);
	}
	lines_free(&l);
	return *desc != NULL && names->n > 0 ? 0 : -1;
}

static char *
read_head(const char *path)
{
	char buf[8192];
	ssize_t n;
	int fd;

	if ((fd = open(path, O_RDONLY)) == -1)
		return NULL;
	n = read(fd, buf, sizeof(buf) - 1);
	close(fd);
	if (n <= 0)
		return NULL;
	buf[n] = '\0';
	return xstrdup(buf);
}

static void
add_entry(const char *name, const char *page, const char *desc, int rank)
{
	size_t i;

	for (i = 0; i < nidx; i++)
		if (strcmp(idx[i].name, name) == 0) {
			if (rank <= idx[i].rank)
				return;
			free(idx[i].page);
			free(idx[i].desc);
			idx[i].page = xstrdup(page);
			idx[i].desc = xstrdup(desc);
			idx[i].rank = rank;
			return;
		}
	idx = xreallocarray(idx, nidx + 1, sizeof(*idx));
	idx[nidx].name = xstrdup(name);
	idx[nidx].page = xstrdup(page);
	idx[nidx].desc = xstrdup(desc);
	idx[nidx].rank = rank;
	nidx++;
}

static void
index_dir(const char *dir, int arch)
{
	DIR *d;
	struct dirent *e;
	char path[1024];

	if ((d = opendir(dir)) == NULL)
		return;
	while ((e = readdir(d)) != NULL) {
		size_t n = strlen(e->d_name), i;
		struct lines names = { 0 };
		char *text, *desc, *page;

		if (n < 3 || strcmp(e->d_name + n - 2, ".4") != 0)
			continue;
		snprintf(path, sizeof(path), "%s/%s", dir, e->d_name);
		if ((text = read_head(path)) == NULL)
			continue;
		page = xstrndup(e->d_name, n - 2);
		if (man_header(text, &names, &desc) == 0)
			for (i = 0; i < names.n; i++)
				add_entry(names.v[i], page, desc,
				    (strcmp(names.v[i], page) == 0 ? 2 : 0) + arch);
		free(desc);
		free(page);
		free(text);
		lines_free(&names);
	}
	closedir(d);
}

/* Reads the pages of MANDIR and MANDIR/machine, once for each machine. */
static void
index_build(const char *machine)
{
	char dir[1024];
	size_t i;

	if (idx_machine != NULL && strcmp(idx_machine, machine) == 0)
		return;
	for (i = 0; i < nidx; i++) {
		free(idx[i].name);
		free(idx[i].page);
		free(idx[i].desc);
	}
	free(idx);
	idx = NULL;
	nidx = 0;
	free(idx_machine);
	idx_machine = xstrdup(machine);
	index_dir(MAN4DIR, 0);
	if (*machine != '\0' && strchr(machine, '/') == NULL &&
	    strstr(machine, "..") == NULL) {
		snprintf(dir, sizeof(dir), "%s/%s", MAN4DIR, machine);
		index_dir(dir, 1);
	}
}

/* The drivers of the devices that the attach lines name. */
static void
drivers_of(const char *text, struct lines *out)
{
	struct lines l = { 0 };
	size_t i, k;

	if (text == NULL)
		return;
	lines_split(&l, text);
	for (i = 0; i < l.n; i++) {
		const char *s = l.v[i];
		size_t n = 0, d;

		while (islower((unsigned char)s[n]) || isdigit((unsigned char)s[n]) ||
		    s[n] == '_')
			n++;
		if (n == 0 || !isdigit((unsigned char)s[n - 1]) ||
		    !starts(s + n, " at "))
			continue;
		for (d = n; d > 0 && isdigit((unsigned char)s[d - 1]); d--)
			;
		if (d == 0)
			continue;
		for (k = 0; k < out->n; k++)
			if (strlen(out->v[k]) == d && strncmp(out->v[k], s, d) == 0)
				break;
		if (k == out->n)
			lines_add(out, xstrndup(s, d));
	}
	lines_free(&l);
}

static int
cmp_str(const void *a, const void *b)
{
	return strcmp(*(char *const *)a, *(char *const *)b);
}

/* The machine of a snapshot, from its hw file: amd64. */
static char *
machine_of(const char *hw)
{
	const char *p, *q;

	for (p = hw; p != NULL && *p != '\0'; p = (q = strchr(p, '\n')) ? q + 1 : NULL)
		if (starts(p, "hw.machine="))
			return xstrndup(p + 11, strcspn(p + 11, "\n"));
	return NULL;
}

/*
 * The drivers source of a snapshot: "driver<TAB>page<TAB>line" for each
 * driver that a section 4 page names.  NULL if no page could be read.
 */
char *
drivers_text(const struct snap *s)
{
	struct lines drv = { 0 };
	struct buf b = { 0 };
	char *machine;
	size_t i, k;

	if ((machine = machine_of(s->text[SRC_HW])) == NULL)
		machine = xstrdup("");
	index_build(machine);
	free(machine);
	if (nidx == 0)
		return NULL;
	drivers_of(s->text[SRC_DMESG_BOOT], &drv);
	drivers_of(s->text[SRC_DMESG], &drv);
	if (drv.n > 0)
		qsort(drv.v, drv.n, sizeof(*drv.v), cmp_str);
	buf_add(&b, "");
	for (i = 0; i < drv.n; i++)
		for (k = 0; k < nidx; k++)
			if (strcmp(idx[k].name, drv.v[i]) == 0) {
				buf_printf(&b, "%s\t%s\t%s\n", idx[k].name,
				    idx[k].page, idx[k].desc);
				break;
			}
	lines_free(&drv);
	return buf_take(&b);
}

/* The text of a manual as man(1) prints it. */

static int
has_line(const struct lines *l, const char *s)
{
	size_t i;

	for (i = 0; i < l->n; i++)
		if (strcmp(l->v[i], s) == 0)
			return 1;
	return 0;
}

/* A heading of a manual as man(1) prints it: "SEE ALSO". */
int
man_heading(const char *s)
{
	if (!isupper((unsigned char)s[0]) || strlen(s) < 2)
		return 0;
	for (; *s; s++)
		if (!isupper((unsigned char)*s) && !isdigit((unsigned char)*s) &&
		    *s != ' ')
			return 0;
	return 1;
}

/* The lines of section name of a manual, without the heading. */
void
man_section(const struct lines *t, const char *name, struct lines *out)
{
	size_t i;
	int on = 0;

	for (i = 0; i < t->n; i++) {
		if (man_heading(t->v[i])) {
			if (on)
				break;
			on = strcmp(t->v[i], name) == 0;
			continue;
		}
		if (on)
			lines_add(out, xstrdup(t->v[i]));
	}
	while (out->n > 0 && *out->v[out->n - 1] == '\0')
		free(out->v[--out->n]);
}

static int
name_char(char c)
{
	return c != '\0' && (isalnum((unsigned char)c) || strchr("_.+-", c) != NULL);
}

/* The manuals that SEE ALSO names, as "audio(4)", each once. */
void
man_links(const struct lines *t, struct lines *out)
{
	struct lines see = { 0 };
	size_t i;

	man_section(t, "SEE ALSO", &see);
	for (i = 0; i < see.n; i++) {
		const char *s = see.v[i];

		while (*s) {
			size_t n = 0, k;

			while (name_char(s[n]))
				n++;
			if (n > 0 && s[n] == '(' && isdigit((unsigned char)s[n + 1])) {
				for (k = n + 1; isalnum((unsigned char)s[k]); k++)
					;
				if (s[k] == ')') {
					char *l = xstrndup(s, k + 1);

					if (!has_line(out, l))
						lines_add(out, l);
					else
						free(l);
					s += k + 1;
					continue;
				}
			}
			s += n > 0 ? n : 1;
		}
	}
	lines_free(&see);
}

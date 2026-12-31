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
#include <strings.h>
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

	if ((machine = machine_of(s->text[SRC_HW])) == NULL &&
	    (machine = dmesg_machine(s->text[SRC_DMESG_BOOT])) == NULL &&
	    (machine = dmesg_machine(s->text[SRC_DMESG])) == NULL)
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

/*
 * A subsection heading, as mandoc(1) prints .Ss: 3 blanks, then words that
 * are all bold.  The text of a section starts further in.
 */
int
man_subheading(const char *text, const char *attr)
{
	size_t i, n = strlen(text);

	if (attr == NULL || strlen(attr) != n || n < 5 ||
	    strncmp(text, "   ", 3) != 0 || text[3] == ' ')
		return 0;
	for (i = 3; i < n; i++)
		if (text[i] != ' ' && attr[i] != 'b' && attr[i] != 'B')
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

/* The bytes of the UTF-8 character at s: 1 to 4. */
static size_t
u8len(const char *s)
{
	unsigned char c = *s;
	size_t n = c >= 0xf0 ? 4 : c >= 0xe0 ? 3 : c >= 0xc0 ? 2 : 1, i;

	for (i = 1; i < n; i++)
		if (((unsigned char)s[i] & 0xc0) != 0x80)
			return i;
	return n;
}

/*
 * The text of a manual as man(1) prints it to a pipe, in lines, and the
 * looks of each line.  man prints a bold X as "X\bX" and an underlined X
 * as "_\bX".  A line of attr has one byte for each byte of its line of
 * text: ' ' plain, 'b' bold, 'u' underlined, 'B' bold and underlined.
 */
void
man_overstrike(const char *raw, struct lines *text, struct lines *attr)
{
	const char *p = raw;

	while (p != NULL && *p != '\0') {
		struct buf t = { 0 }, a = { 0 };
		const char *e = strchr(p, '\n');
		size_t end = e != NULL ? (size_t)(e - p) : strlen(p), i = 0;

		buf_add(&t, "");
		buf_add(&a, "");
		while (i < end) {
			const char *last = p + i, *next;
			size_t n = u8len(last), j, m;
			int bold = 0, under = 0;
			char code;

			if (*last == '\b') {
				i++;
				continue;
			}
			for (j = i + n; j + 1 < end && p[j] == '\b'; j += 1 + m) {
				next = p + j + 1;
				m = u8len(next);
				if (j + 1 + m > end)
					break;
				if (n == 1 && *last == '_' && !(m == 1 && *next == '_'))
					under = 1;
				else if (m == n && memcmp(last, next, n) == 0)
					bold = 1;
				last = next;
				n = m;
			}
			code = bold && under ? 'B' : bold ? 'b' : under ? 'u' : ' ';
			buf_addn(&t, last, n);
			for (m = 0; m < n; m++)
				buf_addn(&a, &code, 1);
			i = j;
		}
		/* No blanks at the end, as lines_split() makes the lines. */
		while (t.len > 0 && strchr(" \t\r", t.s[t.len - 1]) != NULL) {
			t.s[--t.len] = '\0';
			a.s[--a.len] = '\0';
		}
		lines_add(text, buf_take(&t));
		lines_add(attr, buf_take(&a));
		p = e != NULL ? e + 1 : NULL;
	}
}

static void
add_stop(struct mstop **v, size_t *n, size_t line, size_t off, size_t len,
    int heading)
{
	*v = xreallocarray(*v, *n + 1, sizeof(**v));
	(*v)[*n].line = line;
	(*v)[*n].off = off;
	(*v)[*n].len = len;
	(*v)[*n].heading = heading;
	(*n)++;
}

/* The length of the name of a manual at s, as "audio(4)", or 0. */
static size_t
ref_len(const char *s)
{
	size_t n = 0, k;

	if (!isalnum((unsigned char)s[0]))
		return 0;
	while (name_char(s[n]))
		n++;
	if (s[n] != '(' || !isdigit((unsigned char)s[n + 1]) || s[n + 1] == '0')
		return 0;
	for (k = n + 1; isalnum((unsigned char)s[k]); k++)
		;
	return s[k] == ')' && k - n <= 6 ? k + 1 : 0;
}

/*
 * The places that Tab goes to in a manual, in the order of the text: the
 * headings and subheadings, and the names of other manuals, as "audio(4)".
 * attr gives the looks of the lines, for the subheadings; it can be NULL.
 */
size_t
man_stops(const struct lines *t, const struct lines *attr, struct mstop **out)
{
	size_t i, n = 0;

	*out = NULL;
	for (i = 0; i < t->n; i++) {
		const char *s = t->v[i];
		size_t k = 0, len;

		if (man_heading(s)) {
			add_stop(out, &n, i, 0, strlen(s), 1);
			continue;
		}
		if (attr != NULL && i < attr->n && man_subheading(s, attr->v[i])) {
			add_stop(out, &n, i, 3, strlen(s) - 3, 1);
			continue;
		}
		while (s[k] != '\0') {
			if ((k == 0 || !name_char(s[k - 1])) &&
			    (len = ref_len(s + k)) > 0) {
				add_stop(out, &n, i, k, len, 0);
				k += len;
			} else
				k++;
		}
	}
	return n;
}

/* The places of what in the lines t, with no regard to case. */
size_t
man_matches(const struct lines *t, const char *what, struct mstop **out)
{
	size_t i, n = 0, wl = strlen(what);

	*out = NULL;
	if (wl == 0)
		return 0;
	for (i = 0; i < t->n; i++) {
		const char *s = t->v[i];
		size_t k = 0, len = strlen(s);

		while (k + wl <= len) {
			if (strncasecmp(s + k, what, wl) == 0) {
				add_stop(out, &n, i, k, wl, 0);
				k += wl;
			} else
				k++;
		}
	}
	return n;
}

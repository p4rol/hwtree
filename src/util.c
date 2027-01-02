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

#include <ctype.h>
#include <err.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hwtree.h"

const char *const src_file[NSRC] = {
	"dmesg.boot", "dmesg", "hw", "sensors", "net", "mounts", "pci", "usb",
	"drivers", "interrupts"
};

void *
xmalloc(size_t n)
{
	void *p;

	if ((p = malloc(n == 0 ? 1 : n)) == NULL)
		err(1, NULL);
	return p;
}

void *
xcalloc(size_t n, size_t size)
{
	void *p;

	if ((p = calloc(n == 0 ? 1 : n, size == 0 ? 1 : size)) == NULL)
		err(1, NULL);
	return p;
}

void *
xreallocarray(void *p, size_t n, size_t size)
{
	if ((p = reallocarray(p, n == 0 ? 1 : n, size)) == NULL)
		err(1, NULL);
	return p;
}

char *
xstrdup(const char *s)
{
	char *p;

	if ((p = strdup(s)) == NULL)
		err(1, NULL);
	return p;
}

char *
xstrndup(const char *s, size_t n)
{
	char *p;

	if ((p = strndup(s, n)) == NULL)
		err(1, NULL);
	return p;
}

char *
xasprintf(const char *fmt, ...)
{
	va_list ap;
	char *s;

	va_start(ap, fmt);
	if (vasprintf(&s, fmt, ap) == -1)
		err(1, NULL);
	va_end(ap);
	return s;
}

void
buf_addn(struct buf *b, const char *s, size_t n)
{
	if (b->len + n + 1 > b->cap) {
		while (b->len + n + 1 > b->cap)
			b->cap = b->cap ? b->cap * 2 : 256;
		b->s = xreallocarray(b->s, b->cap, 1);
	}
	memcpy(b->s + b->len, s, n);
	b->len += n;
	b->s[b->len] = '\0';
}

void
buf_add(struct buf *b, const char *s)
{
	buf_addn(b, s, strlen(s));
}

void
buf_printf(struct buf *b, const char *fmt, ...)
{
	va_list ap;
	char *s;

	va_start(ap, fmt);
	if (vasprintf(&s, fmt, ap) == -1)
		err(1, NULL);
	va_end(ap);
	buf_add(b, s);
	free(s);
}

char *
buf_take(struct buf *b)
{
	char *s = b->s ? b->s : xstrdup("");

	b->s = NULL;
	b->len = b->cap = 0;
	return s;
}

void
lines_add(struct lines *l, char *s)
{
	if (l->n == l->cap) {
		l->cap = l->cap ? l->cap * 2 : 8;
		l->v = xreallocarray(l->v, l->cap, sizeof(*l->v));
	}
	l->v[l->n++] = s;
}

/* Splits text into lines, without the newlines and trailing blanks. */
void
lines_split(struct lines *l, const char *text)
{
	const char *p = text, *e;
	char *s;

	if (text == NULL)
		return;
	while (*p != '\0') {
		if ((e = strchr(p, '\n')) == NULL)
			e = p + strlen(p);
		s = xstrndup(p, e - p);
		lines_add(l, trim(s));
		p = *e ? e + 1 : e;
	}
}

void
lines_free(struct lines *l)
{
	size_t i;

	for (i = 0; i < l->n; i++)
		free(l->v[i]);
	free(l->v);
	l->v = NULL;
	l->n = l->cap = 0;
}

int
starts(const char *s, const char *prefix)
{
	return strncmp(s, prefix, strlen(prefix)) == 0;
}

/* Removes trailing blanks and carriage returns, in place. */
char *
trim(char *s)
{
	size_t n = strlen(s);

	while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' ||
	    s[n - 1] == '\r'))
		s[--n] = '\0';
	return s;
}

/* The width on the screen: every character our views use is one column. */
size_t
u8width(const char *s)
{
	size_t n = 0;

	for (; *s; s++)
		if (((unsigned char)*s & 0xc0) != 0x80)
			n++;
	return n;
}

/* At most width columns of s; a cut string ends with more. */
char *
u8cut(const char *s, size_t width, const char *more)
{
	size_t n = 0, mw = u8width(more);
	const char *p;

	if (u8width(s) <= width)
		return xstrdup(s);
	if (width <= mw)
		return xstrndup(more, width);
	for (p = s; *p; p++) {
		if (((unsigned char)*p & 0xc0) != 0x80) {
			if (n == width - mw)
				break;
			n++;
		}
	}
	return xasprintf("%.*s%s", (int)(p - s), s, more);
}

void
put_padded(struct buf *b, const char *s, size_t width)
{
	size_t w = u8width(s);

	buf_add(b, s);
	while (w++ < width)
		buf_add(b, " ");
}

/* Binary units with one decimal, as disklabel prints them: 447.1G, 16G. */
char *
fmt_size(long long bytes)
{
	const char *units = "BKMGTPE";
	double v = bytes;
	int u = 0;
	char *s;

	if (bytes < 0)
		return xstrdup("?");
	while (v >= 1024 && u < 6) {
		v /= 1024;
		u++;
	}
	if (u == 0)
		return xasprintf("%lldB", bytes);
	s = xasprintf("%.1f%c", v, units[u]);
	if (strlen(s) > 3 && strncmp(s + strlen(s) - 3, ".0", 2) == 0)
		memmove(s + strlen(s) - 3, s + strlen(s) - 1, 2);
	return s;
}

void
snap_free(struct snap *s)
{
	int i;

	if (s == NULL)
		return;
	for (i = 0; i < NSRC; i++)
		free(s->text[i]);
	free(s->note);
	free(s);
}

struct snap *
snap_copy(const struct snap *s)
{
	struct snap *c = xcalloc(1, sizeof(*c));
	int i;

	for (i = 0; i < NSRC; i++)
		c->text[i] = s->text[i] ? xstrdup(s->text[i]) : NULL;
	c->private = s->private;
	return c;
}

/*
 * With UTF-8, only the lines of boxes and the middle dot: tmux gives them
 * to a terminal that it takes to have no UTF-8 as the line drawing set of
 * the terminal, and every other character as "_" (also the line of a
 * down tee, U+252C).  So the rest is ASCII in every locale.
 */
static const struct glyphs utf8_glyphs = {
	"├─ ", "└─ ", "│  ", "   ", " ─ ",
	"┌ ", "+ ", "  ",
	"┐ ",
	" degC", "-", "!", "x", "·", "...", "->",
	"─", "│", "┌", "┐", "└", "┘",
	">",
	"├─", "└─", "│ ", "─ ",
	{ "_", ".", "-", ":", "=", "+", "*", "#" },
	"━", "┃", "┏", "┓", "┗", "┛"
};

static const struct glyphs ascii_glyphs = {
	"|-- ", "`-- ", "|   ", "    ", " - ",
	"[-] ", "[+] ", "    ",
	"[-] ",
	" degC", "-", "!", "x", "-", "...", "->",
	"-", "|", "+", "+", "+", "+",
	">",
	"|-", "`-", "| ", "--- ",
	{ "_", ".", "-", ":", "=", "+", "*", "#" },
	"=", "#", "#", "#", "#", "#"
};

const struct glyphs *G = &ascii_glyphs;

void
glyphs_init(int utf8)
{
	G = utf8 ? &utf8_glyphs : &ascii_glyphs;
}

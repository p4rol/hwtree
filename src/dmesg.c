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
 * The boot messages.  Each attach line names the parent of a device, so
 * the lines give the kernel's own device tree:
 *
 *	ahci0 at pci0 dev 23 function 0 "Intel 100 Series AHCI" rev 0x31: msi
 *	"Intel 100 Series MEI" rev 0x31 at pci0 dev 22 function 0 not configured
 *	ahci0: port 4: 6.0Gb/s
 *	ucom0 detached
 */

#include <sys/types.h>

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "hwtree.h"

/* A device name: letters, then maybe more letters and digits, a digit last. */
int
dmesg_name(const char *s, size_t n)
{
	size_t i;

	if (n < 2 || !islower((unsigned char)s[0]) ||
	    !isdigit((unsigned char)s[n - 1]))
		return 0;
	for (i = 0; i < n; i++)
		if (!isalnum((unsigned char)s[i]) && s[i] != '_')
			return 0;
	return 1;
}

static int
is_header(const char *line)
{
	return starts(line, "OpenBSD ") && isdigit((unsigned char)line[8]);
}

/*
 * A dmesg as people save or send it, made ready for the parser: with no
 * carriage returns, and with no quote marks ("> ") or indent of a mail or
 * a web page.  The prefix is the one of the first line "OpenBSD 8.0 ...",
 * if it is only quote marks and blanks.  boots: the number of those lines;
 * quoted: the prefix had quote marks; last: the release of the last boot,
 * as "8.0", or NULL.
 */
char *
dmesg_clean(const char *raw, int *boots, int *quoted, char **last)
{
	struct lines l = { 0 };
	struct buf b = { 0 };
	const char *prefix = NULL;
	size_t i, plen = 0;

	*boots = *quoted = 0;
	*last = NULL;
	lines_split(&l, raw);
	for (i = 0; i < l.n && prefix == NULL; i++) {
		size_t n = strspn(l.v[i], "> \t");

		if (is_header(l.v[i] + n)) {
			prefix = l.v[i];
			plen = n;
		}
	}
	for (i = 0; i < plen; i++)
		if (prefix[i] == '>')
			*quoted = 1;
	buf_add(&b, "");
	for (i = 0; i < l.n; i++) {
		const char *s = l.v[i];

		if (plen > 0 && strncmp(s, prefix, plen) == 0)
			s += plen;
		else if (plen > 0 && strspn(s, "> \t") == strlen(s))
			s = "";		/* an empty line of the quote: ">" */
		if (is_header(s)) {
			const char *r = s + strlen("OpenBSD ");

			(*boots)++;
			free(*last);
			*last = xstrndup(r, strcspn(r, " "));
		}
		buf_printf(&b, "%s\n", s);
	}
	lines_free(&l);
	return buf_take(&b);
}

/*
 * The machine of the last boot in text, from the build line of its kernel
 * ("/usr/src/sys/arch/amd64/compile/GENERIC.MP"): amd64.  NULL if the
 * line is not there.
 */
char *
dmesg_machine(const char *text)
{
	struct lines l = { 0 };
	char *arch = NULL;
	size_t i, n;

	lines_split(&l, text);
	for (i = 0; i + 1 < l.n; i++) {
		const char *p;

		if (!is_header(l.v[i]))
			continue;
		free(arch);
		arch = NULL;
		if ((p = strstr(l.v[i + 1], "/sys/arch/")) == NULL)
			continue;
		p += strlen("/sys/arch/");
		for (n = 0; islower((unsigned char)p[n]) ||
		    isdigit((unsigned char)p[n]); n++)
			;
		if (n > 0 && n <= 16 && p[n] == '/')
			arch = xstrndup(p, n);
	}
	lines_free(&l);
	return arch;
}

/* The text from its last line "OpenBSD 8.0 ...": the last boot. */
const char *
dmesg_last_boot(const char *text)
{
	const char *p = text, *last = text;

	for (;;) {
		if (is_header(p))
			last = p;
		if ((p = strchr(p, '\n')) == NULL)
			break;
		p++;
	}
	return last;
}

static ssize_t
last_header(const struct lines *l)
{
	size_t i;

	for (i = l->n; i > 0; i--)
		if (is_header(l->v[i - 1]))
			return i - 1;
	return -1;
}

static void
unlink_node(struct model *m, struct node *n)
{
	struct node **pp, *prev = NULL;

	pp = n->parent ? &n->parent->child : &m->roots;
	for (; *pp != NULL; prev = *pp, pp = &(*pp)->next)
		if (*pp == n) {
			*pp = n->next;
			if (n->parent && n->parent->last == n)
				n->parent->last = prev;
			break;
		}
	n->next = NULL;
	n->parent = NULL;
}

static void
link_node(struct model *m, struct node *n, struct node *parent)
{
	struct node **pp;

	n->parent = parent;
	n->next = NULL;
	if (parent != NULL) {
		if (parent->last != NULL)
			parent->last->next = n;
		else
			parent->child = n;
		parent->last = n;
		return;
	}
	for (pp = &m->roots; *pp != NULL; pp = &(*pp)->next)
		;
	*pp = n;
}

static struct node *
new_node(struct model *m, const char *name)
{
	struct node *n = xcalloc(1, sizeof(*n));
	size_t len;

	if (name != NULL) {
		n->name = xstrdup(name);
		len = strlen(name);
		while (len > 0 && isdigit((unsigned char)name[len - 1]))
			len--;
		n->driver = xstrndup(name, len);
		n->unit = atoi(name + len);
	}
	n->bytes = -1;
	n->port = -1;
	n->pcibus = -1;
	n->order = m->nnodes;
	m->nodes = xreallocarray(m->nodes, m->nnodes + 1, sizeof(*m->nodes));
	m->nodes[m->nnodes++] = n;
	return n;
}

static struct node *
parent_of(struct model *m, const char *pname)
{
	struct node *p;

	if (strcmp(pname, "root") == 0)
		return NULL;
	if ((p = model_find(m, pname)) == NULL) {
		p = new_node(m, pname);
		p->state = ST_NOLINE;
		link_node(m, p, NULL);
	}
	return p;
}

static char *
dup_trim(const char *s, size_t n)
{
	while (n > 0 && *s == ' ') {
		s++;
		n--;
	}
	while (n > 0 && s[n - 1] == ' ')
		n--;
	return n > 0 ? xstrndup(s, n) : NULL;
}

/*
 * The part after "NAME at PARENT": locators, a quoted description, what
 * follows it, and after the first ": " outside quotes, the detail.
 */
static void
split_rest(struct node *n, const char *rest)
{
	const char *p, *colon = NULL, *q1, *q2;
	int inq = 0;
	char *post, *comma;

	for (p = rest; *p != '\0'; p++) {
		if (*p == '"')
			inq = !inq;
		else if (*p == ':' && !inq && (p[1] == ' ' || p[1] == '\0')) {
			colon = p;
			break;
		}
	}
	if (colon == NULL)
		colon = rest + strlen(rest);
	else
		n->detail = dup_trim(colon + 1, strlen(colon + 1));
	q1 = memchr(rest, '"', colon - rest);
	q2 = q1 ? memchr(q1 + 1, '"', colon - q1 - 1) : NULL;
	if (q1 != NULL && q2 != NULL) {
		n->loc = dup_trim(rest, q1 - rest);
		n->desc = dup_trim(q1 + 1, q2 - q1 - 1);
		post = dup_trim(q2 + 1, colon - q2 - 1);
		if (post != NULL && n->detail == NULL &&
		    (comma = strstr(post, ", ")) != NULL) {
			n->detail = xstrdup(comma + 2);
			*comma = '\0';
		}
		n->post = post;
	} else
		n->loc = dup_trim(rest, colon - rest);
}

static void
clear_fields(struct node *n)
{
	free(n->loc);
	free(n->desc);
	free(n->post);
	free(n->detail);
	n->loc = n->desc = n->post = n->detail = NULL;
	lines_free(&n->more);
}

static int
parse_attach(struct model *m, const char *line, int late)
{
	const char *at = strstr(line, " at "), *p, *e;
	struct node *n, *parent;
	char *name, *pname;

	if (at == NULL || !dmesg_name(line, at - line))
		return 0;
	p = at + 4;
	for (e = p; *e != '\0' && *e != ' ' && *e != ':' && *e != ','; e++)
		;
	if (!(e - p == 4 && strncmp(p, "root", 4) == 0) && !dmesg_name(p, e - p))
		return 0;
	name = xstrndup(line, at - line);
	pname = xstrndup(p, e - p);
	parent = parent_of(m, pname);
	if ((n = model_find(m, name)) != NULL) {
		/* Attached again after a detach, or a parent seen first. */
		clear_fields(n);
		if (n->parent != parent || n->state == ST_NOLINE) {
			unlink_node(m, n);
			link_node(m, n, parent);
		}
	} else {
		n = new_node(m, name);
		link_node(m, n, parent);
	}
	free(n->pname);
	n->pname = pname;
	n->state = late ? ST_LATE : ST_ATTACHED;
	if (*e == ',')		/* xhci0 at simplebus0, xHCI 1.10 */
		n->detail = dup_trim(e + 1, strlen(e + 1));
	else
		split_rest(n, e);
	lines_add(&n->raw, xstrdup(line));
	free(name);
	return 1;
}

/* "DESC" [post] at PARENT [locators] not configured */
static int
parse_noconf(struct model *m, const char *line)
{
	static const char tail[] = " not configured";
	const char *q2, *at, *p, *e, *end;
	struct node *n;
	char *pname;
	size_t len = strlen(line);

	if (len < sizeof(tail) ||
	    strcmp(line + len - (sizeof(tail) - 1), tail) != 0)
		return 0;
	end = line + len - (sizeof(tail) - 1);
	if (line[0] != '"') {
		/* A driver that is there but turned off: "acpi at bios0" */
		size_t k = strspn(line, "abcdefghijklmnopqrstuvwxyz");

		if (k == 0 || !starts(line + k, " at "))
			return 0;
		q2 = line + k;
		at = q2;
	} else if ((q2 = strchr(line + 1, '"')) == NULL ||
	    (at = strstr(q2, " at ")) == NULL || at >= end)
		return 0;
	p = at + 4;
	for (e = p; e < end && *e != ' '; e++)
		;
	if (!(e - p == 4 && strncmp(p, "root", 4) == 0) && !dmesg_name(p, e - p))
		return 0;
	pname = xstrndup(p, e - p);
	n = new_node(m, NULL);
	n->state = ST_NODRIVER;
	if (line[0] == '"') {
		n->desc = xstrndup(line + 1, q2 - line - 1);
		n->post = dup_trim(q2 + 1, at - q2 - 1);
	} else
		n->desc = xstrndup(line, q2 - line);
	n->loc = dup_trim(e, end - e);
	n->pname = pname;
	link_node(m, n, parent_of(m, pname));
	lines_add(&n->raw, xstrdup(line));
	return 1;
}

static int
parse_detach(struct model *m, const char *line)
{
	const char *sp = strchr(line, ' ');
	struct node *n;
	char *name;

	if (sp == NULL || strcmp(sp, " detached") != 0 ||
	    !dmesg_name(line, sp - line))
		return 0;
	name = xstrndup(line, sp - line);
	n = model_find(m, name);
	free(name);
	if (n == NULL)
		return 0;
	n->state = ST_DETACHED;
	lines_add(&n->raw, xstrdup(line));
	return 1;
}

static int
parse_more(struct model *m, const char *line)
{
	const char *colon = strchr(line, ':');
	struct node *n;
	char *name;

	if (colon == NULL || colon[1] != ' ' || !dmesg_name(line, colon - line))
		return 0;
	name = xstrndup(line, colon - line);
	n = model_find(m, name);
	free(name);
	if (n == NULL || n->state == ST_NOLINE)
		return 0;
	lines_add(&n->more, xstrdup(colon + 2));
	lines_add(&n->raw, xstrdup(line));
	return 1;
}

/* root on sd1a (0123456789abcdef.a) swap on sd1b dump on sd1b */
static void
parse_root(struct model *m, const char *line)
{
	const char *p = line + strlen("root on "), *s;

	free(m->rootdev);
	m->rootdev = xstrndup(p, strcspn(p, " "));
	if ((s = strstr(line, " swap on ")) != NULL) {
		s += strlen(" swap on ");
		free(m->swapdev);
		m->swapdev = xstrndup(s, strcspn(s, " "));
	}
}

static void
parse_line(struct model *m, const char *line, int late, int *after_header)
{
	int header = *after_header;

	*after_header = 0;
	if (line[0] == '\0')
		return;
	if (is_header(line)) {
		const char *p = line + strlen("OpenBSD ");

		free(m->os);
		m->os = xasprintf("OpenBSD %.*s", (int)strcspn(p, " "), p);
		*after_header = 1;
		return;
	}
	if (header && (line[0] == ' ' || line[0] == '\t'))
		return;		/* the kernel's build line */
	if (parse_noconf(m, line) || parse_attach(m, line, late) ||
	    parse_detach(m, line) || parse_more(m, line))
		return;
	if (starts(line, "root on ")) {
		parse_root(m, line);
		return;
	}
	/* arm64 prints "real mem  = ", with two blanks. */
	if (starts(line, "real mem ") && line[strspn(line + 8, " ") + 8] == '=')
		m->realmem = strtoll(line + strspn(line + 8, " ") + 9, NULL, 10);
	lines_add(&m->others, xstrdup(line));
}

static int
same_lines(const struct lines *a, size_t ai, const struct lines *b, size_t bi,
    size_t n)
{
	size_t i;

	for (i = 0; i < n; i++)
		if (strcmp(a->v[ai + i], b->v[bi + i]) != 0)
			return 0;
	return 1;
}

/*
 * The boot part comes from dmesg.boot; the live buffer adds what came
 * after.  When the live buffer has wrapped, its start is gone: find where
 * the boot part ends in it, or say that lines may be missing.
 */
void
dmesg_parse(struct model *m, const char *boot, const char *live)
{
	struct lines b = { 0 }, l = { 0 };
	ssize_t bh, lh;
	size_t bs = 0, bn, ls = 0, late_from = 0, i, k;
	int have_late = 0, hdr = 0;
	const struct lines *bootl = &b;

	lines_split(&b, boot);
	lines_split(&l, live);
	if ((bh = last_header(&b)) >= 0)
		bs = bh;
	lh = last_header(&l);
	if (b.n == 0) {
		/* Only the live buffer. */
		bootl = &l;
		if (lh >= 0)
			bs = lh;
		else {
			bs = l.n > 0 ? 1 : 0;	/* the first line may be cut */
			m->wrapped = l.n > 0;
		}
	} else if (l.n > 0) {
		bn = b.n - bs;
		if (lh >= 0) {
			ls = lh;
			for (k = 0; k < bn && ls + k < l.n &&
			    strcmp(b.v[bs + k], l.v[ls + k]) == 0; k++)
				;
			if (k == bn) {
				have_late = 1;
				late_from = ls + k;
			} else {
				/* A different boot or text: the live one wins. */
				bootl = &l;
				bs = ls;
			}
		} else {
			/* Wrapped: find the end of the boot part in it. */
			/* The first live line may be cut: match two lines. */
			size_t want = bn < 2 ? bn : 2;

			m->wrapped = 1;
			for (i = l.n; i >= want && i > 0; i--)
				if (same_lines(&b, b.n - want, &l, i - want, want)) {
					m->wrapped = 0;
					break;
				}
			have_late = 1;
			late_from = (i >= want && i > 0) ? i : 1;
			if (!m->wrapped && late_from > l.n)
				late_from = l.n;
		}
	}
	for (i = bs; i < bootl->n; i++)
		parse_line(m, bootl->v[i], 0, &hdr);
	if (have_late) {
		hdr = 0;
		for (i = late_from; i < l.n; i++) {
			parse_line(m, l.v[i], 1, &hdr);
			m->late = 1;
		}
	}
	lines_free(&b);
	lines_free(&l);
}

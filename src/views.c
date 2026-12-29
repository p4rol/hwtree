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

/* The printed views: the tree, the blocks and the list. */

#include <err.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include "hwtree.h"

#define FACTS_COLUMN	100	/* facts end here at most, on wide screens */

static void
put_line(FILE *fp, const char *s, size_t width)
{
	char *c = u8cut(s, width, G->more);

	fprintf(fp, "%s\n", trim(c));
	free(c);
}

/* One tree row: label, summary from a column, facts at the right. */
char *
row_text(const struct row *r, size_t labelw, size_t width)
{
	struct buf b = { 0 };
	size_t lw, sw, fw, right, col;
	char *s;

	buf_add(&b, r->prefix ? r->prefix : "");
	buf_add(&b, r->label);
	lw = u8width(b.s);
	if (r->summary == NULL && r->facts == NULL)
		return buf_take(&b);
	col = lw + 2 > labelw + 2 ? lw + 2 : labelw + 2;
	put_padded(&b, "", col - lw);
	right = width < FACTS_COLUMN ? width : FACTS_COLUMN;
	sw = r->summary ? u8width(r->summary) : 0;
	fw = r->facts ? u8width(r->facts) : 0;
	if (r->facts == NULL) {
		buf_add(&b, r->summary);
		return buf_take(&b);
	}
	if (col + sw + 2 + fw <= right) {
		if (r->summary)
			buf_add(&b, r->summary);
		put_padded(&b, "", right - fw - col - sw);
		buf_add(&b, r->facts);
	} else if (r->summary && right > col + fw + 2 + 8) {
		s = u8cut(r->summary, right - col - fw - 2, G->more);
		buf_add(&b, s);
		put_padded(&b, "", right - fw - col - u8width(s));
		free(s);
		buf_add(&b, r->facts);
	} else {
		if (r->summary)
			buf_printf(&b, "%s  ", r->summary);
		buf_add(&b, r->facts);
	}
	return buf_take(&b);
}

size_t
rows_labelw(const struct rows *rows, size_t width)
{
	size_t i, w, max = 0, cap = width * 35 / 100;

	if (cap < 20)
		cap = 20;
	for (i = 0; i < rows->n; i++) {
		const struct row *r = &rows->v[i];

		if (r->kind == R_TITLE || r->kind == R_OTHER)
			continue;
		w = u8width(r->prefix) + u8width(r->label);
		if (w > max && w <= cap)
			max = w;
	}
	return max;
}

void
view_tree(FILE *fp, struct model *m, int width, int verbose, int filter)
{
	struct rowopts o = { verbose, filter, NULL, NULL };
	struct rows rows;
	size_t i, labelw;
	char *h, *s;

	h = model_header(m);
	if (*h)
		put_line(fp, h, width);
	free(h);
	rows_build(&rows, m, &o);
	labelw = rows_labelw(&rows, width);
	for (i = 0; i < rows.n; i++) {
		s = row_text(&rows.v[i], labelw, width);
		put_line(fp, s, width);
		free(s);
	}
	rows_free(&rows);
	if (m->wrapped)
		put_line(fp, "The message buffer has wrapped: devices attached "
		    "after boot may be missing.", width);
}

static void
list_node(FILE *fp, struct model *m, struct node *n, int filter)
{
	struct node *c;
	char *sum, *facts;

	if (!filter || n->visible) {
		sum = node_summary(m, n);
		facts = node_facts(m, n);
		if (n->name != NULL)
			fprintf(fp, "%s\t", n->name);
		else
			fprintf(fp, "\"%s\"\t", n->desc ? n->desc : "");
		fprintf(fp, "%s\t%s\t%s\t",
		    n->parent && n->parent->name ? n->parent->name : "-",
		    cls_name[n->cls], state_name[n->state]);
		/* The vendor and product IDs, when root could read them. */
		if (n->pci != NULL)
			fprintf(fp, "pci %04x:%04x\t", n->pci->vendor,
			    n->pci->product);
		else if (n->usb != NULL)
			fprintf(fp, "usb %04x:%04x\t", n->usb->vendor,
			    n->usb->product);
		else
			fprintf(fp, "-\t");
		{
			const struct mdrv *d = model_manual(m, n->driver);

			if (d != NULL)
				fprintf(fp, "%s(4)\t", d->page);
			else
				fprintf(fp, "-\t");
		}
		fprintf(fp, "%s%s%s\n",
		    sum ? sum : "", sum && *sum && facts ? ", " : "",
		    facts ? facts : "");
		free(sum);
		free(facts);
	}
	for (c = n->child; c != NULL; c = c->next)
		list_node(fp, m, c, filter);
}

static int
root_first(const void *a, const void *b)
{
	const struct node *x = *(const struct node *const *)a;
	const struct node *y = *(const struct node *const *)b;
	int xm = x->name && strcmp(x->name, "mainbus0") == 0;
	int ym = y->name && strcmp(y->name, "mainbus0") == 0;

	if (xm != ym)
		return ym - xm;
	if ((x->state == ST_NOLINE) != (y->state == ST_NOLINE))
		return (x->state == ST_NOLINE) - (y->state == ST_NOLINE);
	return x->order - y->order;
}

void
view_list(FILE *fp, struct model *m, int filter)
{
	struct node **roots = NULL, *n;
	size_t nr = 0, i;

	fprintf(fp, "name\tparent\tclass\tstate\tid\tmanual\tdescription\n");
	for (n = m->roots; n != NULL; n = n->next) {
		roots = xreallocarray(roots, nr + 1, sizeof(*roots));
		roots[nr++] = n;
	}
	qsort(roots, nr, sizeof(*roots), root_first);
	for (i = 0; i < nr; i++)
		list_node(fp, m, roots[i], filter);
	free(roots);
}

static int
cmp_int(const void *a, const void *b)
{
	int x = *(const int *)a, y = *(const int *)b;

	return x < y ? -1 : x > y;
}

/* The units of a driver as ranges: sd0-2,sd5, with an en dash. */
char *
unit_ranges(const char *driver, const int *units, size_t n)
{
	struct buf b = { 0 };
	int *u = xreallocarray(NULL, n ? n : 1, sizeof(*u));
	size_t i, j;

	memcpy(u, units, n * sizeof(*u));
	qsort(u, n, sizeof(*u), cmp_int);
	buf_add(&b, "");
	for (i = 0; i < n; i = j + 1) {
		for (j = i; j + 1 < n && u[j + 1] <= u[j] + 1; j++)
			;
		buf_printf(&b, "%s%s%d", i > 0 ? "," : "", driver, u[i]);
		if (u[j] != u[i])
			buf_printf(&b, "%s%d", G->dash, u[j]);
	}
	free(u);
	return buf_take(&b);
}

/* A column: s, then blanks to width, and one blank at least. */
static void
column(struct buf *b, const char *s, size_t width)
{
	put_padded(b, s, width);
	if (u8width(s) >= width)
		buf_add(b, " ");
}

static int
cmp_drvrow(const void *a, const void *b)
{
	return strcmp(((const struct drvrow *)a)->driver,
	    ((const struct drvrow *)b)->driver);
}

static int
named(char **names, int nnames, const char *name)
{
	int i;

	for (i = 0; i < nnames; i++)
		if (strcmp(names[i], name) == 0)
			return 1;
	return 0;
}

/*
 * The drivers as rows, by name, each with its devices; the devices with no
 * driver go to nd.  With names, only those devices.
 */
size_t
drivers_rows(struct model *m, char **names, int nnames, struct drvrow **out,
    struct lines *nd, struct node ***ndnodes)
{
	struct drvrow *v = NULL;
	size_t nv = 0, i, k, nnd = 0;
	int *units;

	*ndnodes = NULL;
	for (i = 0; i < m->nnodes; i++) {
		struct node *n = m->nodes[i];

		if (nnames > 0 && (n->name == NULL || !named(names, nnames, n->name)))
			continue;
		if (n->state == ST_NODRIVER) {
			lines_add(nd, xstrdup(n->desc ? n->desc : "?"));
			*ndnodes = xreallocarray(*ndnodes, nnd + 1, sizeof(**ndnodes));
			(*ndnodes)[nnd++] = n;
			continue;
		}
		/* What is there now: a device that detached is not listed. */
		if (n->name == NULL || n->driver == NULL ||
		    n->state == ST_DETACHED)
			continue;
		for (k = 0; k < nv; k++)
			if (strcmp(v[k].driver, n->driver) == 0)
				break;
		if (k == nv) {
			v = xreallocarray(v, nv + 1, sizeof(*v));
			memset(&v[nv], 0, sizeof(*v));
			v[nv].driver = n->driver;
			nv++;
		}
		v[k].nodes = xreallocarray(v[k].nodes, v[k].n + 1, sizeof(*v[k].nodes));
		v[k].nodes[v[k].n++] = n;
	}
	if (nv > 0)
		qsort(v, nv, sizeof(*v), cmp_drvrow);
	for (i = 0; i < nv; i++) {
		units = xreallocarray(NULL, v[i].n, sizeof(*units));
		for (k = 0; k < v[i].n; k++)
			units[k] = v[i].nodes[k]->unit;
		v[i].devices = unit_ranges(v[i].driver, units, v[i].n);
		free(units);
	}
	*out = v;
	return nv;
}

void
drivers_rows_free(struct drvrow *v, size_t nv)
{
	size_t i;

	for (i = 0; i < nv; i++) {
		free(v[i].devices);
		free(v[i].nodes);
	}
	free(v);
}

/* "PNP0C14" x2, "PNP0C0B" x5: the devices with no driver, counted. */
char *
nodriver_text(const struct lines *nd)
{
	struct buf r = { 0 };
	int *done = xcalloc(nd->n ? nd->n : 1, sizeof(int)), first = 1;
	size_t i, k;

	buf_add(&r, "");
	for (i = 0; i < nd->n; i++) {
		size_t count = 0;

		if (done[i])
			continue;
		for (k = i; k < nd->n; k++)
			if (strcmp(nd->v[k], nd->v[i]) == 0) {
				done[k] = 1;
				count++;
			}
		buf_printf(&r, "%s\"%s\"", first ? "" : ", ", nd->v[i]);
		if (count > 1)
			buf_printf(&r, " %s%zu", G->times, count);
		first = 0;
	}
	free(done);
	return buf_take(&r);
}

/* What a driver is: the line of its manual, or of the manual that names it. */
char *
driver_line(const struct model *m, const char *driver)
{
	const struct mdrv *d = model_manual(m, driver);

	if (d == NULL)
		return xstrdup("(no manual page)");
	if (strcmp(d->page, driver) != 0)
		return xasprintf("%s  %s %s(4)", d->desc, G->arrow, d->page);
	return xstrdup(d->desc);
}

/*
 * The drivers, one on each row: their devices, and the line of the
 * section 4 manual that says what each is.  With names, only those
 * devices.
 */
void
view_drivers(FILE *fp, struct model *m, int width, char **names, int nnames)
{
	struct drvrow *v;
	struct lines nd = { 0 };
	struct node **ndn;
	struct buf b = { 0 };
	size_t nv, i, dw = 7, rw = 6;
	char *head;

	nv = drivers_rows(m, names, nnames, &v, &nd, &ndn);
	for (i = 0; i < nv; i++) {
		if (u8width(v[i].devices) > dw)
			dw = u8width(v[i].devices);
		if (strlen(v[i].driver) > rw)
			rw = strlen(v[i].driver);
	}
	if (dw > 20)
		dw = 20;
	if (rw > 12)
		rw = 12;
	head = model_header(m);
	if (*head) {
		char *c = u8cut(head, width, G->more);

		buf_printf(&b, "%s\n", c);
		free(c);
	}
	free(head);
	column(&b, "DEVICES", dw + 2);
	column(&b, "DRIVER", rw + 2);
	buf_add(&b, "WHAT IT IS (section 4 manual)\n");
	for (i = 0; i < nv; i++) {
		struct buf r = { 0 };
		char *c, *what = driver_line(m, v[i].driver);

		column(&r, v[i].devices, dw + 2);
		column(&r, v[i].driver, rw + 2);
		buf_add(&r, what);
		c = u8cut(r.s, width, G->more);
		buf_printf(&b, "%s\n", c);
		free(c);
		free(r.s);
		free(what);
	}
	if (nd.n > 0) {
		struct buf r = { 0 };
		char *t = xasprintf("%zu device%s", nd.n, nd.n == 1 ? "" : "s"), *c;
		char *list = nodriver_text(&nd);

		column(&r, t, dw + 2);
		buf_printf(&r, "%s no driver  %s", G->warn, list);
		c = u8cut(r.s, width, G->more);
		buf_printf(&b, "%s\n", c);
		free(c);
		free(r.s);
		free(t);
		free(list);
	}
	if (m->ndrv == 0)
		buf_add(&b, "No manual pages were read: /usr/share/man/man4 is "
		    "missing.\n");
	fputs(b.s, fp);
	free(b.s);
	drivers_rows_free(v, nv);
	free(ndn);
	lines_free(&nd);
}

static void
mark_down(struct node *n)
{
	struct node *c;

	n->visible = 1;
	for (c = n->child; c != NULL; c = c->next)
		mark_down(c);
}

/* Only the named devices, their parents and their children. */
int
model_select(struct model *m, char **names, int n)
{
	struct node *d, *p;
	int i, error = 0;

	for (i = 0; i < n; i++) {
		if ((d = model_find(m, names[i])) == NULL) {
			warnx("no device %s", names[i]);
			error = 1;
			continue;
		}
		mark_down(d);
		for (p = d->parent; p != NULL; p = p->parent)
			p->visible = 1;
	}
	return error ? -1 : 0;
}

/* Blocks */

/* A device for each line of a tile: NULL for the lines that have none. */
static void
tpad(struct btile *t)
{
	size_t i;

	t->nodes = xreallocarray(t->nodes, t->l.n ? t->l.n : 1,
	    sizeof(*t->nodes));
	for (i = t->nn; i < t->l.n; i++)
		t->nodes[i] = NULL;
	t->nn = t->l.n;
}

/* The device of the last line of a tile, for the screen. */
static void
tset(struct btile *t, struct node *n)
{
	tpad(t);
	if (t->l.n > 0)
		t->nodes[t->l.n - 1] = n;
}

static void
tline(struct btile *t, const char *fmt, ...)
	__attribute__((__format__ (printf, 2, 3)));

static void
tline(struct btile *t, const char *fmt, ...)
{
	va_list ap;
	char *s;

	va_start(ap, fmt);
	if (vasprintf(&s, fmt, ap) == -1)
		err(1, NULL);
	va_end(ap);
	lines_add(&t->l, s);
}

static int
is_driver(const struct node *n, const char *d)
{
	return n->driver != NULL && strcmp(n->driver, d) == 0;
}

/* cache L2 256KB, L3 6MB from cpu0's cache line */
static char *
cpu_cache(const struct node *n)
{
	struct buf b = { 0 };
	size_t i;

	for (i = 0; i < n->more.n; i++) {
		char *copy, *p, *seg;

		if (strstr(n->more.v[i], " L2 cache") == NULL)
			continue;
		copy = xstrdup(n->more.v[i]);
		p = copy;
		while ((seg = strsep(&p, ",")) != NULL) {
			const char *lvl;

			while (*seg == ' ')
				seg++;
			if ((lvl = strstr(seg, " L2 cache")) == NULL &&
			    (lvl = strstr(seg, " L3 cache")) == NULL)
				continue;
			buf_printf(&b, "%s%.2s %.*s", b.len ? ", " : "cache ",
			    lvl + 1, (int)strcspn(seg, " "), seg);
		}
		free(copy);
		break;
	}
	return b.len ? buf_take(&b) : NULL;
}

static void
tile_cpu(struct model *m, struct btile *t)
{
	struct node *first = NULL;
	struct buf b = { 0 };
	double v, tmax = 0, fmin = 0, fmax = 0;
	int nt = 0, nf = 0, ncpu;
	size_t i;
	char *s;

	for (i = 0; i < m->nnodes; i++) {
		struct node *n = m->nodes[i];

		if (!is_driver(n, "cpu"))
			continue;
		if (first == NULL)
			first = n;
		if (node_temp(n, &v) && (nt++ == 0 || v > tmax))
			tmax = v;
		if (node_freq(n, &v)) {
			if (nf == 0 || v < fmin)
				fmin = v;
			if (nf == 0 || v > fmax)
				fmax = v;
			nf++;
		}
	}
	t->title = xstrdup("CPU");
	if (m->hwmodel != NULL)
		lines_add(&t->l, cpu_model_clean(m->hwmodel));
	else if (first != NULL && (s = node_summary(m, first)) != NULL)
		lines_add(&t->l, s);
	tset(t, first);
	ncpu = m->ncpufound > 0 ? m->ncpufound : m->ncpu;
	if (ncpu > 0) {
		buf_printf(&b, "%d CPU%s", ncpu, ncpu == 1 ? "" : "s");
		if (m->ncpuonline > 0)
			buf_printf(&b, ", %d online", m->ncpuonline);
		if (m->smt >= 0)
			buf_printf(&b, ", SMT %s", m->smt ? "on" : "off");
		lines_add(&t->l, buf_take(&b));
		tset(t, first);
	}
	if (nt > 0) {
		s = fmt_temp(tmax);
		buf_add(&b, s);
		free(s);
	}
	if (nf > 0) {
		if (b.len)
			buf_add(&b, "   ");
		if (fmin == fmax) {
			s = fmt_ghz(fmax);
			buf_add(&b, s);
			free(s);
		} else
			buf_printf(&b, "%.2f%s%.2f GHz", fmin / 1e9, G->dash,
			    fmax / 1e9);
	}
	if (b.len)
		lines_add(&t->l, buf_take(&b));
	tset(t, first);
	if (first != NULL && (s = cpu_cache(first)) != NULL)
		lines_add(&t->l, s);
	tset(t, first);
}

static void
tile_memory(struct model *m, struct btile *t)
{
	long long mem;
	int modules;
	size_t i;
	char *s, *u, *sum;

	mem = model_memory(m, &modules);
	s = fmt_size(mem);
	t->title = mem > 0 ? xasprintf("Memory  %s", s) : xstrdup("Memory");
	free(s);
	for (i = 0; i < m->nnodes; i++) {
		struct node *n = m->nodes[i];

		if (!is_driver(n, "spdmem") || n->state == ST_DETACHED)
			continue;
		sum = node_summary(m, n);
		tline(t, "%-8s  %s", n->name, sum ? sum : "");
		tset(t, n);
		free(sum);
	}
	if (m->physmem > 0) {
		s = fmt_size(m->physmem);
		if (m->usermem > 0) {
			u = fmt_size(m->usermem);
			tline(t, "kernel sees %s, user %s", s, u);
			free(u);
		} else
			tline(t, "kernel sees %s", s);
		free(s);
	}
}

static int
is_disk_node(const struct node *n)
{
	return n->cls == CL_STORAGE && n->name != NULL &&
	    (is_driver(n, "sd") || is_driver(n, "cd") || is_driver(n, "wd"));
}

static char *
disk_where(const struct node *n)
{
	const struct node *bus = n->parent, *ctrl;

	if (bus == NULL)
		return xstrdup("?");
	if (!is_driver(bus, "scsibus"))
		return xstrdup(bus->name ? bus->name : "?");
	if ((ctrl = bus->parent) == NULL || ctrl->name == NULL)
		return xstrdup("?");
	if (is_driver(ctrl, "ahci") && n->port >= 0)
		return xasprintf("%s port %d%s%s", ctrl->name, n->port,
		    n->link ? "  " : "", n->link ? n->link : "");
	if (ctrl->parent != NULL && is_driver(ctrl->parent, "uhub") &&
	    ctrl->port >= 0)
		return xasprintf("usb port %d%s", ctrl->port,
		    ctrl->state == ST_LATE ? "  (after boot)" : "");
	return xstrdup(ctrl->name);
}

static void
tile_storage(struct model *m, struct btile *t)
{
	char *prev = NULL, *where, *size;
	size_t i;

	t->title = xstrdup("Storage");
	for (i = 0; i < m->nnodes; i++) {
		struct node *n = m->nodes[i];

		/* The blocks show what is there now: no detached disks. */
		if (!is_disk_node(n) || n->state == ST_DETACHED)
			continue;
		where = disk_where(n);
		if (prev == NULL || strcmp(prev, where) != 0) {
			lines_add(&t->l, xstrdup(where));
			tset(t, n->parent && n->parent->parent &&
			    is_driver(n->parent, "scsibus") ? n->parent->parent :
			    n->parent);
		}
		free(prev);
		prev = where;
		size = n->bytes >= 0 ? fmt_size(n->bytes) : NULL;
		tline(t, "  %s%s%s%s  %s", n->name, size ? "  " : "",
		    size ? size : "",
		    n->root ? "  root" : n->mounts.n ? "  in use" : "",
		    n->model ? n->model : "");
		tset(t, n);
		free(size);
	}
	free(prev);
}

static void
tile_network(struct model *m, struct btile *t, int verbose)
{
	size_t i;
	char *sum;

	t->title = xstrdup("Network");
	for (i = 0; i < m->nnodes; i++) {
		struct node *n = m->nodes[i];

		if (!n->isif || n->state == ST_DETACHED)
			continue;
		sum = node_summary(m, n);
		tline(t, "%-5s %s", n->name, sum ? sum : "");
		tset(t, n);
		free(sum);
		if (n->media || n->status) {
			tline(t, "      %s%s%s", n->media ? n->media : "",
			    n->media && n->status ? "  " : "",
			    n->status ? n->status : "");
			tset(t, n);
		}
	}
	if (m->virt.n > 0 && !verbose)
		tline(t, "%zu virtual interface%s (-v)", m->virt.n,
		    m->virt.n == 1 ? "" : "s");
	else if (m->virt.n > 0) {
		struct buf b = { 0 };

		buf_add(&b, "virtual:");
		for (i = 0; i < m->virt.n; i++)
			buf_printf(&b, " %.*s", (int)strcspn(m->virt.v[i], "\t"),
			    m->virt.v[i]);
		lines_add(&t->l, buf_take(&b));
	}
}

static void
usb_targets(struct model *m, const struct node *n, struct buf *b)
{
	const struct node *c;

	(void)m;
	for (c = n->child; c != NULL; c = c->next) {
		if (c->state == ST_DETACHED)
			continue;
		if (is_disk_node(c) || c->isif)
			buf_printf(b, "%s%s", b->len ? ", " : "", c->name);
		else if (is_driver(c, "ucom"))
			buf_printf(b, "%s%s (cuaU%d)", b->len ? ", " : "",
			    c->name, c->unit);
		else if (c->cls == CL_AUDIO && is_driver(c, "audio"))
			buf_printf(b, "%s%s", b->len ? ", " : "", c->name);
		usb_targets(m, c, b);
	}
}

static void
usb_hub(struct model *m, struct btile *t, struct node *hub,
    const char *path, size_t width)
{
	struct node *c;
	char *p, *line, *sum;

	for (c = hub->child; c != NULL; c = c->next) {
		struct buf b = { 0 };

		if (c->state == ST_DETACHED)
			continue;
		if (c->port >= 0)
			p = *path ? xasprintf("%s.%d", path, c->port) :
			    xasprintf("%d", c->port);
		else
			p = xstrdup(path);
		if (is_driver(c, "uhub")) {
			tline(t, "  port %s  hub", p);
			tset(t, c);
			usb_hub(m, t, c, p, width);
			free(p);
			continue;
		}
		sum = c->name == NULL ? xstrdup(c->desc ? c->desc : "?") :
		    c->usb ? xasprintf("%s %s", c->usb->vstr, c->usb->pstr) :
		    node_summary(m, c);
		line = xasprintf("  port %s  %s%s", p, sum ? sum : "",
		    c->state == ST_NODRIVER ? " (no driver)" : "");
		free(sum);
		usb_targets(m, c, &b);
		if (b.len && u8width(line) + 2 + u8width(G->arrow) + 1 + b.len <=
		    width) {
			lines_add(&t->l, xasprintf("%s  %s %s", line, G->arrow,
			    b.s));
			tset(t, c);
			free(line);
		} else {
			lines_add(&t->l, line);
			tset(t, c);
			if (b.len) {
				tline(t, "%*s%s %s", (int)(strlen(p) + 9), "",
				    G->arrow, b.s);
				tset(t, c);
			}
		}
		free(b.s);
		free(p);
	}
}

static void
tile_usb(struct model *m, struct btile *t, size_t width)
{
	size_t i;

	t->title = xstrdup("USB");
	for (i = 0; i < m->nnodes; i++) {
		struct node *n = m->nodes[i], *bus, *root;
		const char *rev = NULL;

		if (n->cls != CL_USB || is_driver(n, "usb") || is_driver(n, "uhub"))
			continue;
		for (bus = n->child; bus != NULL && !is_driver(bus, "usb");
		    bus = bus->next)
			;
		if (bus == NULL)
			continue;
		if (bus->detail != NULL && starts(bus->detail, "USB revision "))
			rev = bus->detail + strlen("USB revision ");
		if (rev != NULL)
			tline(t, "%s  USB %s", n->name, rev);
		else
			lines_add(&t->l, xstrdup(n->name));
		tset(t, n);
		for (root = bus->child; root != NULL; root = root->next)
			if (is_driver(root, "uhub"))
				usb_hub(m, t, root, "", width);
	}
}

static void
tile_other(struct model *m, struct btile *t)
{
	struct buf gfx = { 0 }, audio = { 0 }, tpm = { 0 }, sens = { 0 };
	struct lines devs = { 0 };
	struct node *ngfx = NULL, *naudio = NULL, *ntpm = NULL, *nsens = NULL,
	    *nnd = NULL;
	size_t i, j, nodrv = 0;
	char *s;
	double v;

	t->title = xstrdup("Other");
	for (i = 0; i < m->nnodes; i++) {
		struct node *n = m->nodes[i];

		if (n->state == ST_NODRIVER) {
			if (nodrv++ == 0)
				nnd = n;
			continue;
		}
		if (n->state == ST_DETACHED || n->name == NULL)
			continue;
		if (n->cls == CL_GRAPHICS && n->desc != NULL) {
			buf_printf(&gfx, "%s%s", gfx.len ? ", " : "", n->desc);
			if (ngfx == NULL)
				ngfx = n;
		}
		else if (is_driver(n, "azalia") || (n->cls == CL_AUDIO &&
		    n->desc != NULL && !is_driver(n, "audio"))) {
			s = node_summary(m, n);
			if (s != NULL) {
				const char *c = strstr(s, ", ");

				buf_printf(&audio, "%s%s", audio.len ? ", " : "",
				    c && is_driver(n, "azalia") ? c + 2 : s);
				if (naudio == NULL)
					naudio = n;
			}
			free(s);
		} else if (is_driver(n, "tpm")) {
			s = node_summary(m, n);
			if (s != NULL)
				buf_add(&tpm, starts(s, "TPM ") ? s + 4 : s);
			free(s);
			ntpm = n;
		} else if (n->cls == CL_SENSOR && n->nsens > 0) {
			if (nsens == NULL)
				nsens = n;
			if (node_temp(n, &v)) {
				s = fmt_temp(v);
				buf_printf(&sens, "%s%s %s", sens.len ? ", " : "",
				    n->name, s);
				free(s);
			} else
				buf_printf(&sens, "%s%s", sens.len ? ", " : "",
				    n->name);
		}
	}
	for (i = 0; i < m->nloose; i++) {
		for (j = 0; j < devs.n; j++)
			if (strcmp(devs.v[j], m->loose[i]->dev) == 0)
				break;
		if (j < devs.n)
			continue;
		lines_add(&devs, xstrdup(m->loose[i]->dev));
		buf_printf(&sens, "%s%s", sens.len ? ", " : "", m->loose[i]->dev);
	}
	lines_free(&devs);
	if (gfx.len) {
		tline(t, "Graphics  %s", gfx.s);
		tset(t, ngfx);
	}
	if (audio.len) {
		tline(t, "Audio     %s", audio.s);
		tset(t, naudio);
	}
	if (tpm.len) {
		tline(t, "TPM       %s", tpm.s);
		tset(t, ntpm);
	}
	if (sens.len) {
		tline(t, "Sensors   %s", sens.s);
		tset(t, nsens);
	}
	if (nodrv > 0) {
		tline(t, "%s %zu device%s with no driver", G->warn, nodrv,
		    nodrv == 1 ? "" : "s");
		tset(t, nnd);
	}
	free(gfx.s);
	free(audio.s);
	free(tpm.s);
	free(sens.s);
}

static void
tile_box(struct buf *out, const struct btile *t, size_t line, size_t tw,
    size_t h)
{
	size_t inner = tw - 4, i;
	char *s;

	if (line == 0) {
		s = u8cut(t->title, tw - 6, G->more);
		buf_printf(out, "%s %s ", G->tl, s);
		for (i = u8width(s); i + 4 < tw; i++)
			buf_add(out, G->h);
		buf_add(out, G->tr);
		free(s);
	} else if (line == h + 1) {
		buf_add(out, G->bl);
		for (i = 0; i + 2 < tw; i++)
			buf_add(out, G->h);
		buf_add(out, G->br);
	} else {
		buf_printf(out, "%s ", G->v);
		s = u8cut(line - 1 < t->l.n ? t->l.v[line - 1] : "", inner,
		    G->more);
		put_padded(out, s, inner);
		free(s);
		buf_printf(out, " %s", G->v);
	}
}

/* The columns of the blocks and the width of a tile, for a width. */
void
blocks_layout(int width, size_t *cols, size_t *tw)
{
	if (width < 30)
		width = 30;
	*cols = width >= 120 ? 3 : width >= 80 ? 2 : 1;
	*tw = (width - (*cols - 1)) / *cols;
}

/* The tiles that are not empty, in order; each line with its device. */
size_t
blocks_tiles(struct model *m, int width, int verbose, struct btile *tiles)
{
	size_t nt = 0, cols, tw, i, j;

	blocks_layout(width, &cols, &tw);
	memset(tiles, 0, NTILES * sizeof(*tiles));
	tile_cpu(m, &tiles[nt++]);
	tile_memory(m, &tiles[nt++]);
	tile_storage(m, &tiles[nt++]);
	tile_network(m, &tiles[nt++], verbose);
	tile_usb(m, &tiles[nt++], tw - 4);
	tile_other(m, &tiles[nt++]);
	for (i = j = 0; i < nt; i++) {
		tpad(&tiles[i]);
		if (tiles[i].l.n == 0) {
			free(tiles[i].title);
			lines_free(&tiles[i].l);
			free(tiles[i].nodes);
			continue;
		}
		tiles[j++] = tiles[i];
	}
	return j;
}

void
btiles_free(struct btile *tiles, size_t nt)
{
	size_t i;

	for (i = 0; i < nt; i++) {
		free(tiles[i].title);
		lines_free(&tiles[i].l);
		free(tiles[i].nodes);
	}
}

char *
blocks_text(struct model *m, int width, int verbose)
{
	struct btile tiles[NTILES];
	struct buf out = { 0 };
	size_t nt, cols, tw, i, k, h, line;
	char *head;

	blocks_layout(width, &cols, &tw);
	nt = blocks_tiles(m, width, verbose, tiles);
	if (width < 30)
		width = 30;
	head = model_header(m);
	if (*head) {
		char *c = u8cut(head, width, G->more);

		buf_printf(&out, "%s\n", c);
		free(c);
	}
	free(head);
	for (i = 0; i < nt; i += cols) {
		h = 0;
		for (k = i; k < i + cols && k < nt; k++)
			if (tiles[k].l.n > h)
				h = tiles[k].l.n;
		for (line = 0; line < h + 2; line++) {
			for (k = i; k < i + cols && k < nt; k++) {
				if (k > i)
					buf_add(&out, " ");
				tile_box(&out, &tiles[k], line, tw, h);
			}
			buf_add(&out, "\n");
		}
	}
	btiles_free(tiles, nt);
	if (m->wrapped)
		buf_add(&out, "The message buffer has wrapped: devices attached "
		    "after boot may be missing.\n");
	return buf_take(&out);
}

void
view_blocks(FILE *fp, struct model *m, int width, int verbose)
{
	char *s = blocks_text(m, width, verbose);

	fputs(s, fp);
	free(s);
}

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
 * The tree as rows.  Three things make it shorter than the boot messages:
 *  - a run: devices of one driver with the same parent, numbered one after
 *    the other and with no children, fold into one row (acpipwrres0–27);
 *  - a chain: a device with one child joins it on one row when at most
 *    one of them has a description (ppb0 ─ pci1);
 *  - the devices with no driver under a parent fold into one row.
 * -v (or an open row on the screen) unfolds runs and groups.
 */

#include <stdlib.h>
#include <string.h>

#include "hwtree.h"

enum itemkind { I_NODE, I_RUN, I_NODRIVER };

struct item {
	enum itemkind kind;
	struct node **nodes;
	size_t n;
};

static void
add_row(struct rows *r, struct row *row)
{
	if (r->n == r->cap) {
		r->cap = r->cap ? r->cap * 2 : 64;
		r->v = xreallocarray(r->v, r->cap, sizeof(*r->v));
	}
	r->v[r->n++] = *row;
}

static int
shown(const struct node *n, const struct rowopts *o)
{
	return !o->filter || n->visible;
}

static int
isopen(const struct rowopts *o, const char *key)
{
	return o->isopen == NULL || o->isopen(key, o->arg);
}

/* Runs and groups stay folded unless -v, or the screen has opened them. */
static int
unfolded(const struct rowopts *o, const char *key)
{
	return o->verbose || (o->isopen != NULL && o->isopen(key, o->arg));
}

static int
foldable(const struct node *n)
{
	return n->name != NULL && n->child == NULL && n->state != ST_NOLINE &&
	    n->cls != CL_STORAGE && n->cls != CL_NETWORK && n->cls != CL_MEMORY &&
	    n->isnew == 0 && n->state != ST_LATE && n->state != ST_DETACHED;
}

static int
str_eq(const char *a, const char *b)
{
	if (a == NULL || b == NULL)
		return a == b;
	return strcmp(a, b) == 0;
}

static char *
run_key(const struct node *first)
{
	return xasprintf("run:%s:%s:%d", first->pname ? first->pname : "",
	    first->driver, first->unit);
}

static char *
group_key(const struct node *parent)
{
	return xasprintf("nd:%s", parent && parent->name ? parent->name : "");
}

/* The children of parent (or the roots) as items, runs and groups found. */
static size_t
items_of(struct model *m, struct node *first, const struct rowopts *o,
    struct item **out)
{
	struct item *v = NULL;
	struct node *c, *d, **nd = NULL, **kids = NULL;
	size_t n = 0, nnd = 0, nk = 0, i, j;
	char *key;

	(void)m;
	for (c = first; c != NULL; c = c->next)
		if (shown(c, o)) {
			kids = xreallocarray(kids, nk + 1, sizeof(*kids));
			kids[nk++] = c;
		}
	for (i = 0; i < nk; i = j) {
		c = kids[i];
		j = i + 1;
		if (c->state == ST_NODRIVER) {
			key = group_key(c->parent);
			if (!unfolded(o, key)) {
				nd = xreallocarray(nd, nnd + 1, sizeof(*nd));
				nd[nnd++] = c;
				free(key);
				continue;
			}
			free(key);
		}
		if (c->state != ST_NODRIVER && foldable(c)) {
			while (j < nk && foldable(d = kids[j]) &&
			    strcmp(d->driver, c->driver) == 0 &&
			    d->unit == kids[j - 1]->unit + 1)
				j++;
			if (j - i >= 2) {
				key = run_key(c);
				if (unfolded(o, key)) {
					/* An open run: each device on its own row. */
					free(key);
					for (; i < j; i++) {
						v = xreallocarray(v, n + 1, sizeof(*v));
						v[n].kind = I_NODE;
						v[n].n = 1;
						v[n].nodes = xreallocarray(NULL, 1,
						    sizeof(*v[n].nodes));
						v[n].nodes[0] = kids[i];
						n++;
					}
					continue;
				}
				free(key);
			} else
				j = i + 1;
		}
		v = xreallocarray(v, n + 1, sizeof(*v));
		v[n].kind = j - i >= 2 ? I_RUN : I_NODE;
		if (c->state == ST_NODRIVER)
			v[n].kind = I_NODRIVER;
		v[n].n = j - i;
		v[n].nodes = xreallocarray(NULL, j - i, sizeof(*v[n].nodes));
		memcpy(v[n].nodes, kids + i, (j - i) * sizeof(*kids));
		n++;
	}
	if (nnd > 0) {
		v = xreallocarray(v, n + 1, sizeof(*v));
		v[n].kind = I_NODRIVER;
		v[n].nodes = nd;
		v[n].n = nnd;
		n++;
	} else
		free(nd);
	free(kids);
	*out = v;
	return n;
}

/* Temperatures and frequencies of a run: 28 °C / 30 °C, 2.65–2.80 GHz. */
static char *
run_facts(const struct item *it)
{
	struct buf b = { 0 };
	double t, f, tmin = 0, tmax = 0, fmin = 0, fmax = 0;
	int nt = 0, nf = 0;
	size_t i;
	char *a, *z;

	for (i = 0; i < it->n; i++) {
		if (node_temp(it->nodes[i], &t)) {
			if (nt == 0 || t < tmin)
				tmin = t;
			if (nt == 0 || t > tmax)
				tmax = t;
			nt++;
		}
		if (node_freq(it->nodes[i], &f)) {
			if (nf == 0 || f < fmin)
				fmin = f;
			if (nf == 0 || f > fmax)
				fmax = f;
			nf++;
		}
	}
	if (nt == 1 || (nt > 0 && tmin == tmax)) {
		a = fmt_temp(tmax);
		buf_add(&b, a);
		free(a);
	} else if (nt == 2) {
		a = fmt_temp(tmin);
		z = fmt_temp(tmax);
		/* In the order of the devices, as the tree shows them. */
		node_temp(it->nodes[0], &t);
		buf_printf(&b, "%s / %s", t == tmin ? a : z, t == tmin ? z : a);
		free(a);
		free(z);
	} else if (nt > 2) {
		buf_printf(&b, "%.0f%s%.0f%s", tmin, G->dash, tmax, G->deg);
	}
	if (nf > 0) {
		if (b.len)
			buf_add(&b, "  ");
		if (fmin == fmax) {
			a = fmt_ghz(fmax);
			buf_add(&b, a);
			free(a);
		} else if (fmax >= 1e9)
			buf_printf(&b, "%.2f%s%.2f GHz", fmin / 1e9, G->dash,
			    fmax / 1e9);
		else
			buf_printf(&b, "%.0f%s%.0f MHz", fmin / 1e6, G->dash,
			    fmax / 1e6);
	}
	return b.len ? buf_take(&b) : NULL;
}

/* PNP0C0B ×5, PNP0C14 ×2, LEN4001 */
static char *
group_summary(const struct item *it)
{
	struct buf b = { 0 };
	size_t i, j, count;

	for (i = 0; i < it->n; i++) {
		const char *d = it->nodes[i]->desc ? it->nodes[i]->desc : "?";

		for (j = 0; j < i; j++)
			if (str_eq(it->nodes[j]->desc, it->nodes[i]->desc))
				break;
		if (j < i)
			continue;
		for (count = 0, j = i; j < it->n; j++)
			if (str_eq(it->nodes[j]->desc, it->nodes[i]->desc))
				count++;
		if (b.len)
			buf_add(&b, ", ");
		buf_add(&b, d);
		if (count > 1)
			buf_printf(&b, " %s%zu", G->times, count);
	}
	return buf_take(&b);
}

static void emit_items(struct rows *, struct model *, struct node *,
    const char *, int, const struct rowopts *);

static int
has_shown_kids(const struct node *n, const struct rowopts *o)
{
	const struct node *c;

	for (c = n->child; c != NULL; c = c->next)
		if (shown(c, o))
			return 1;
	return 0;
}

static struct node *
only_child(const struct node *n, const struct rowopts *o)
{
	struct node *c, *one = NULL;

	for (c = n->child; c != NULL; c = c->next) {
		if (!shown(c, o))
			continue;
		if (one != NULL)
			return NULL;
		one = c;
	}
	return one;
}

static void
emit_node(struct rows *r, struct model *m, struct node *n, const char *base,
    int last, int depth, const struct rowopts *o)
{
	struct row row;
	struct buf label = { 0 };
	struct node *c, **chain = NULL;
	size_t nchain = 0;
	char *sum = NULL, *s, *f, *next;
	int has_sum;

	memset(&row, 0, sizeof(row));
	chain = xreallocarray(chain, 1, sizeof(*chain));
	chain[nchain++] = n;
	sum = node_summary(m, n);
	has_sum = sum != NULL && *sum;
	f = node_facts(m, n);
	/* Join single children while at most one row text is set. */
	while (f == NULL && (c = only_child(chain[nchain - 1], o)) != NULL &&
	    c->state != ST_NODRIVER && c->state != ST_NOLINE &&
	    !c->isif && c->cls != CL_STORAGE) {
		s = node_summary(m, c);
		if (has_sum && s != NULL && *s) {
			free(s);
			break;
		}
		if (s != NULL && *s) {
			free(sum);
			sum = s;
			has_sum = 1;
		} else
			free(s);
		chain = xreallocarray(chain, nchain + 1, sizeof(*chain));
		chain[nchain++] = c;
		f = node_facts(m, c);
	}
	for (size_t i = 0; i < nchain; i++) {
		if (i > 0)
			buf_add(&label, G->join);
		buf_add(&label, chain[i]->name);
	}
	row.kind = R_NODE;
	row.depth = depth;
	row.prefix = xasprintf("%s%s", base, depth == 0 ? "" :
	    last ? G->ell : G->tee);
	row.label = buf_take(&label);
	row.summary = has_sum ? sum : (free(sum), NULL);
	row.facts = f;
	row.nodes = chain;
	row.nnodes = nchain;
	row.last = chain[nchain - 1];
	row.haskids = has_shown_kids(row.last, o);
	row.key = xstrdup(n->name);
	add_row(r, &row);
	if (row.haskids && isopen(o, row.key)) {
		next = xasprintf("%s%s", base, depth == 0 ? "" :
		    last ? G->gap : G->bar);
		emit_items(r, m, row.last, next, depth + 1, o);
		free(next);
	}
}

static void
emit_items(struct rows *r, struct model *m, struct node *parent,
    const char *base, int depth, const struct rowopts *o)
{
	struct item *items;
	struct row row;
	size_t n, i, k;

	n = items_of(m, parent->child, o, &items);
	for (i = 0; i < n; i++) {
		struct item *it = &items[i];
		int last = i == n - 1;

		memset(&row, 0, sizeof(row));
		row.depth = depth;
		row.prefix = xasprintf("%s%s", base, last ? G->ell : G->tee);
		row.nodes = it->nodes;
		row.nnodes = it->n;
		if (it->kind == I_NODE) {
			free(row.prefix);
			emit_node(r, m, it->nodes[0], base, last, depth, o);
			free(it->nodes);
			continue;
		}
		if (it->kind == I_RUN) {
			struct node *a = it->nodes[0], *z = it->nodes[it->n - 1];
			char *s0 = node_summary(m, a);
			int same = 1;

			for (k = 1; k < it->n && same; k++) {
				char *sk = node_summary(m, it->nodes[k]);

				same = str_eq(s0, sk);
				free(sk);
			}
			row.kind = R_RUN;
			row.label = xasprintf("%s%s%d", a->name, G->dash, z->unit);
			row.summary = same && s0 && *s0 ? s0 : (free(s0), NULL);
			row.facts = run_facts(it);
			row.key = run_key(a);
			row.haskids = 1;
		} else {
			row.kind = R_NODRIVER;
			row.warn = 1;
			if (it->n == 1 &&
			    unfolded(o, (row.key = group_key(parent)))) {
				free(row.key);
				row.label = xasprintf("%s \"%s\"", G->warn,
				    it->nodes[0]->desc ? it->nodes[0]->desc : "?");
				row.summary = it->nodes[0]->loc ?
				    xstrdup(it->nodes[0]->loc) : NULL;
				row.key = xasprintf("ndd:%s:%d",
				    parent->name ? parent->name : "",
				    it->nodes[0]->order);
			} else {
				free(row.key);
				row.label = xasprintf("%s %zu not configured",
				    G->warn, it->n);
				row.summary = group_summary(it);
				row.key = group_key(parent);
				row.haskids = 1;
			}
		}
		add_row(r, &row);
	}
	free(items);
}

static int
root_order(const void *a, const void *b)
{
	const struct node *x = *(const struct node *const *)a;
	const struct node *y = *(const struct node *const *)b;
	int xs = x->name && strcmp(x->name, "mainbus0") == 0 ? 0 :
	    x->state == ST_NOLINE ? 2 : 1;
	int ys = y->name && strcmp(y->name, "mainbus0") == 0 ? 0 :
	    y->state == ST_NOLINE ? 2 : 1;

	if (xs != ys)
		return xs - ys;
	return x->order - y->order;
}

static void
title(struct rows *r, const char *text, const char *key, int haskids)
{
	struct row row;

	memset(&row, 0, sizeof(row));
	row.kind = R_TITLE;
	row.label = xstrdup(text);
	row.key = xstrdup(key);
	row.haskids = haskids;
	row.prefix = xstrdup("");
	add_row(r, &row);
}

static void
sub(struct rows *r, enum rowkind kind, int last, char *label, char *summary,
    char *facts, char *key)
{
	struct row row;

	memset(&row, 0, sizeof(row));
	row.kind = kind;
	row.depth = 1;
	row.prefix = xstrdup(last ? G->ell : G->tee);
	row.label = label;
	row.summary = summary;
	row.facts = facts;
	row.key = key;
	add_row(r, &row);
}

/* The devices in hw.sensors that no attach line names (nmea0). */
static void
emit_loose(struct rows *r, struct model *m, const struct rowopts *o)
{
	struct lines devs = { 0 };
	size_t i, j, k;

	if (m->nloose == 0 || o->filter)
		return;
	for (i = 0; i < m->nloose; i++) {
		for (j = 0; j < devs.n; j++)
			if (strcmp(devs.v[j], m->loose[i]->dev) == 0)
				break;
		if (j == devs.n)
			lines_add(&devs, xstrdup(m->loose[i]->dev));
	}
	title(r, "not in the tree", "t:loose", 1);
	if (!isopen(o, "t:loose")) {
		lines_free(&devs);
		return;
	}
	for (i = 0; i < devs.n; i++) {
		struct buf b = { 0 };
		char *facts = NULL;

		buf_add(&b, "sensors: ");
		for (j = 0; j < m->nloose; j++) {
			struct sval *s = m->loose[j];

			if (strcmp(s->dev, devs.v[i]) != 0)
				continue;
			for (k = 0; k < j; k++)
				if (strcmp(m->loose[k]->dev, s->dev) == 0 &&
				    strcmp(m->loose[k]->type, s->type) == 0)
					break;
			if (k < j)
				continue;
			if (b.len > strlen("sensors: "))
				buf_add(&b, ", ");
			buf_add(&b, s->type);
			if (facts == NULL && strcmp(s->type, "temp") == 0 &&
			    s->has_num)
				facts = fmt_temp(s->num);
		}
		sub(r, R_LOOSE, i == devs.n - 1, xstrdup(devs.v[i]),
		    buf_take(&b), facts, xasprintf("loose:%s", devs.v[i]));
	}
	lines_free(&devs);
}

void
rows_build(struct rows *r, struct model *m, const struct rowopts *o)
{
	struct node **roots = NULL, *n;
	size_t nr = 0, i;

	memset(r, 0, sizeof(*r));
	for (n = m->roots; n != NULL; n = n->next)
		if (shown(n, o)) {
			roots = xreallocarray(roots, nr + 1, sizeof(*roots));
			roots[nr++] = n;
		}
	qsort(roots, nr, sizeof(*roots), root_order);
	for (i = 0; i < nr; i++)
		emit_node(r, m, roots[i], "", 1, 0, o);
	free(roots);
	emit_loose(r, m, o);
	if (o->verbose && !o->filter && m->virt.n > 0) {
		title(r, "virtual interfaces", "t:virt", 1);
		for (i = 0; i < m->virt.n; i++) {
			char *name = xstrdup(m->virt.v[i]), *tab, *f = NULL;

			if ((tab = strchr(name, '\t')) != NULL) {
				*tab = '\0';
				f = xstrdup(tab + 1);
				for (tab = f; (tab = strchr(tab, '\t')) != NULL;)
					*tab = ' ';
			}
			sub(r, R_VIRT, i == m->virt.n - 1, name, NULL, f,
			    xasprintf("virt:%zu", i));
		}
	}
	if (o->verbose && !o->filter && m->others.n > 0) {
		title(r, "other lines", "t:other", 1);
		for (i = 0; i < m->others.n; i++)
			sub(r, R_OTHER, i == m->others.n - 1,
			    xstrdup(m->others.v[i]), NULL, NULL,
			    xasprintf("other:%zu", i));
	}
}

void
rows_free(struct rows *r)
{
	size_t i;

	for (i = 0; i < r->n; i++) {
		free(r->v[i].prefix);
		free(r->v[i].label);
		free(r->v[i].summary);
		free(r->v[i].facts);
		free(r->v[i].nodes);
		free(r->v[i].key);
	}
	free(r->v);
	memset(r, 0, sizeof(*r));
}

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
 * The interrupt counters of kern.intrcnt, the numbers of vmstat -i.  The
 * source holds one or two samples, each a line "uptime SECONDS" and a line
 * "irqVECTOR/NAME COUNT" for each counter.  Two samples give the rate now.
 */

#include <err.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hwtree.h"

static struct intr *
intr_get(struct model *m, const char *name, int vector)
{
	struct intr *e;
	size_t i;

	for (i = 0; i < m->nintr; i++)
		if (m->intr[i].vector == vector &&
		    strcmp(m->intr[i].name, name) == 0)
			return &m->intr[i];
	m->intr = xreallocarray(m->intr, m->nintr + 1, sizeof(*m->intr));
	e = &m->intr[m->nintr++];
	memset(e, 0, sizeof(*e));
	e->name = xstrdup(name);
	e->vector = vector;
	return e;
}

void
parse_intr(struct model *m, const char *text)
{
	struct lines l = { 0 };
	size_t i;
	int sample = -1;

	lines_split(&l, text);
	for (i = 0; i < l.n; i++) {
		char name[64], *colon;
		unsigned long long count;
		int vector = -1;
		struct intr *e;

		if (starts(l.v[i], "uptime ")) {
			if (++sample > 1)
				break;
			m->uptime[sample] = strtod(l.v[i] + strlen("uptime "), NULL);
			continue;
		}
		if (sscanf(l.v[i], "irq%d/%63s %llu", &vector, name, &count) != 3) {
			vector = -1;
			if (sscanf(l.v[i], "%63s %llu", name, &count) != 2)
				continue;
		}
		if (sample < 0)
			sample = 0;	/* no uptime: no rate since boot */
		e = intr_get(m, name, vector);
		e->count[sample] = count;
		e->in |= 1 << sample;
		/* "igc0:1" is a queue of igc0. */
		if ((colon = strchr(name, ':')) != NULL)
			*colon = '\0';
		e->node = model_find(m, name);
	}
	m->nsample = sample < 0 ? 0 : sample + 1;
	if (m->nsample > 2)
		m->nsample = 2;
	lines_free(&l);
}

/* The count of the last sample that holds the counter. */
static unsigned long long
intr_last(const struct model *m, const struct intr *e)
{
	return m->nsample == 2 && (e->in & 2) ? e->count[1] : e->count[0];
}

/* The rate between the two samples, a second; 0 if there are not two. */
static int
intr_now(const struct model *m, const struct intr *e, double *now)
{
	double dt = m->uptime[1] - m->uptime[0];

	if (m->nsample < 2 || e->in != 3 || dt <= 0 || e->count[1] < e->count[0])
		return 0;
	*now = (e->count[1] - e->count[0]) / dt;
	return 1;
}

static int
cmp_vector(const void *a, const void *b)
{
	int x = *(const int *)a, y = *(const int *)b;

	return x < y ? -1 : x > y;
}

/* "msi" or "msix" in a list of parts: "msi, AHCI 1.3.1". */
static const char *
msi_in(const char *p)
{
	size_t k;

	while (p != NULL && *p) {
		while (*p == ' ')
			p++;
		k = strcspn(p, ",");
		if (k == 4 && strncmp(p, "msix", 4) == 0)
			return "MSI-X";
		if (k == 3 && strncmp(p, "msi", 3) == 0)
			return "MSI";
		p += k;
		if (*p == ',')
			p++;
	}
	return NULL;
}

/* MSI or MSI-X, from the attach line or a line after it. */
static const char *
msi_kind(const struct node *n)
{
	const char *k = msi_in(n->detail);
	size_t i;

	for (i = 0; k == NULL && i < n->more.n; i++)
		k = msi_in(n->more.v[i]);
	return k;
}

/*
 * The counters of a device, added up: igc0 has one for each of its queues.
 * Returns the number of counters; ni->irqs is the caller's to free.
 */
int
node_intr(const struct model *m, const struct node *n, struct nintr *ni)
{
	struct buf b = { 0 };
	int *vec = NULL, now_all = 1;
	size_t i, j, nv = 0;
	const char *kind;
	double now;

	memset(ni, 0, sizeof(*ni));
	for (i = 0; i < m->nintr; i++) {
		const struct intr *e = &m->intr[i];

		if (e->node != n)
			continue;
		ni->n++;
		ni->total += intr_last(m, e);
		if (intr_now(m, e, &now))
			ni->now += now;
		else
			now_all = 0;
		if (e->vector >= 0) {
			vec = xreallocarray(vec, nv + 1, sizeof(*vec));
			vec[nv++] = e->vector;
		}
	}
	if (ni->n == 0)
		return 0;
	ni->hasnow = now_all;
	if (m->uptime[m->nsample - 1] > 0)
		ni->avg = ni->total / m->uptime[m->nsample - 1];
	/* "irq 64-68" or "irq 3, 9" */
	qsort(vec, nv, sizeof(*vec), cmp_vector);
	for (i = 0; i < nv; i = j + 1) {
		for (j = i; j + 1 < nv && vec[j + 1] <= vec[j] + 1; j++)
			;
		buf_printf(&b, "%s%d", i == 0 ? "irq " : ", ", vec[i]);
		if (vec[j] != vec[i])
			buf_printf(&b, "-%d", vec[j]);
	}
	free(vec);
	if ((kind = msi_kind(n)) != NULL)
		buf_printf(&b, "%s%s", b.len ? ", " : "", kind);
	ni->irqs = b.len ? buf_take(&b) : NULL;
	return (int)ni->n;
}

/* 1 204 311: blanks between the groups of three digits. */
char *
fmt_count(unsigned long long v)
{
	char digits[32], out[48];
	size_t n, i, o = 0;

	n = snprintf(digits, sizeof(digits), "%llu", v);
	for (i = 0; i < n; i++) {
		if (i > 0 && (n - i) % 3 == 0)
			out[o++] = ' ';
		out[o++] = digits[i];
	}
	out[o] = '\0';
	return xstrdup(out);
}

/* A rate a second: 0, 0.4, 9.5, 142, 2 651. */
char *
fmt_rate(double r)
{
	if (r <= 0)
		return xstrdup("0");
	if (r < 9.95)
		return xasprintf("%.1f", r);
	return fmt_count((unsigned long long)(r + 0.5));
}

/*
 * A bar for a rate, of at most width cells: 1 cell from 1 a second, and 2
 * more each time the rate grows 10 times.  Each cell is BAR_CELL.
 */
char *
rate_bar(double r, size_t width)
{
	struct buf b = { 0 };
	double base = 1;
	size_t n = 0;

	if (r > 0)
		n = 1;
	while (n > 0 && r >= base * 10) {
		n += 2;
		base *= 10;
	}
	if (n > 0 && r >= base * 3.1622776601683795)
		n++;
	if (n > width)
		n = width;
	buf_add(&b, "");
	while (n-- > 0)
		buf_add(&b, BAR_CELL);
	return buf_take(&b);
}

#define CHART_ROWS	5	/* the heights of a bar in the chart */

/* The reads that a chart shows: 16 s, 30 s, 1, 2, 3 or 5 minutes. */
static const int chart_reads[] = { 8, 15, 30, 60, 90, RATE_READS };

/* The length of n reads, one each 2 s: "16 s" or "2 min". */
static void
chart_span(int n, char *s, size_t len)
{
	if (n * 2 < 60)
		snprintf(s, len, "%d s", n * 2);
	else
		snprintf(s, len, "%d min", n * 2 / 60);
}

/*
 * A chart of the last rates, the newest last, one read each 2 s
 * (REFRESH_MS of the screen): a bar of 1 cell for each read, with a space
 * between the bars, CHART_ROWS lines high, with the highest rate and 0 on
 * the axis, in the form of fmt.  The chart shows the most reads of
 * chart_reads that fit in width.  A rate above 0 gets 1 cell at least, so
 * a low rate is not 0.  The first line is "title, the last 1 min:", or
 * "none in the last 1 min." if every rate is 0.
 */
void
rate_chart(const double *v, int n, size_t width, const char *title,
    const char *none, char *(*fmt)(double), struct lines *l)
{
	struct buf b;
	double max = 0;
	char *top, *ax, span[16];
	size_t lw, end;
	int i, k, row, slots, h[RATE_READS];

	/* The widest label of the history decides how many bars fit. */
	for (i = 0; i < n; i++)
		if (v[i] > max)
			max = v[i];
	top = fmt(max);
	lw = strlen(top);
	free(top);
	slots = chart_reads[0];
	for (k = 0; k < (int)(sizeof(chart_reads) / sizeof(chart_reads[0]));
	    k++)
		if (lw + 2 + (size_t)chart_reads[k] * 2 <= width)
			slots = chart_reads[k];
	if (n > slots) {
		v += n - slots;
		n = slots;
	}
	chart_span(slots, span, sizeof(span));
	for (max = 0, i = 0; i < n; i++)
		if (v[i] > max)
			max = v[i];
	if (max <= 0) {
		lines_add(l, xasprintf("%s in the last %s.", none, span));
		return;
	}
	lines_add(l, xasprintf("%s, the last %s:", title, span));
	top = fmt(max);
	lw = strlen(top);
	for (i = 0; i < slots; i++) {
		double x = i < slots - n ? 0 : v[i - (slots - n)];

		h[i] = x > 0 ? (int)(x / max * CHART_ROWS + 0.5) : 0;
		if (x > 0 && h[i] == 0)
			h[i] = 1;
	}
	for (row = CHART_ROWS; row >= 1; row--) {
		memset(&b, 0, sizeof(b));
		buf_printf(&b, "%*s %s", (int)lw, row == CHART_ROWS ? top : "",
		    G->v);
		for (i = 0; i < slots; i++) {
			buf_add(&b, " ");
			buf_add(&b, h[i] >= row ? BAR_CELL : " ");
		}
		lines_add(l, buf_take(&b));
	}
	memset(&b, 0, sizeof(b));
	buf_printf(&b, "%*s %s", (int)lw, "0", G->bl);
	for (i = 0; i < slots * 2 + 1; i++)
		buf_add(&b, G->h);
	lines_add(l, buf_take(&b));
	/* The times under the axis: the first bar, and the last one. */
	end = lw + 2 + (size_t)slots * 2;
	ax = xmalloc(end + 1);
	memset(ax, ' ', end);
	ax[end] = '\0';
	if (lw + 3 + 1 + strlen(span) + 1 <= end - 3) {
		ax[lw + 3] = '-';
		memcpy(ax + lw + 4, span, strlen(span));
	}
	memcpy(ax + end - 3, "now", 3);
	lines_add(l, ax);
	free(top);
}

/* The order of -I: the busiest first. */
static const struct model *sort_model;

static int
cmp_busy(const void *a, const void *b)
{
	const struct intr *x = *(const struct intr *const *)a;
	const struct intr *y = *(const struct intr *const *)b;
	double nx = 0, ny = 0;
	unsigned long long cx, cy;

	intr_now(sort_model, x, &nx);
	intr_now(sort_model, y, &ny);
	if (nx != ny)
		return nx > ny ? -1 : 1;
	cx = intr_last(sort_model, x);
	cy = intr_last(sort_model, y);
	if (cx != cy)
		return cx > cy ? -1 : 1;
	return strcmp(x->name, y->name);
}

/*
 * -I: each counter, the busiest first, or the counters of the devices
 * named; with all, also those at 0.  from is the path of -f, or NULL for
 * the machine.
 */
int
view_interrupts(FILE *fp, struct model *m, const char *from,
    char **names, int nnames, int all)
{
	const struct intr **rows;
	size_t nr = 0, i;
	int k, wname = 6, wirq = 3, wcount = 10, wnow = 5;
	char **irq, **count, **now;

	if (m->nintr == 0) {
		if (from != NULL)
			warnx("%s holds no interrupt counts", from);
		else
			warnx("kern.intrcnt cannot be read");
		return -1;
	}
	for (k = 0; k < nnames; k++) {
		for (i = 0; i < m->nintr; i++)
			if (strcmp(m->intr[i].name, names[k]) == 0 ||
			    (m->intr[i].node && m->intr[i].node->name &&
			    strcmp(m->intr[i].node->name, names[k]) == 0))
				break;
		if (i == m->nintr && model_find(m, names[k]) == NULL) {
			warnx("no device %s", names[k]);
			return -1;
		}
	}
	rows = xreallocarray(NULL, m->nintr, sizeof(*rows));
	for (i = 0; i < m->nintr; i++) {
		const struct intr *e = &m->intr[i];
		int keep = nnames == 0;

		/* As vmstat -i: a counter at 0 only with -v, as with -z. */
		if (!all && intr_last(m, e) == 0)
			continue;
		for (k = 0; k < nnames && !keep; k++)
			keep = strcmp(e->name, names[k]) == 0 || (e->node &&
			    e->node->name && strcmp(e->node->name, names[k]) == 0);
		if (keep)
			rows[nr++] = e;
	}
	sort_model = m;
	qsort(rows, nr, sizeof(*rows), cmp_busy);
	irq = xreallocarray(NULL, nr + 1, sizeof(*irq));
	count = xreallocarray(NULL, nr + 1, sizeof(*count));
	now = xreallocarray(NULL, nr + 1, sizeof(*now));
	for (i = 0; i < nr; i++) {
		double r;

		irq[i] = rows[i]->vector >= 0 ? xasprintf("%d", rows[i]->vector) :
		    xstrdup("-");
		count[i] = fmt_count(intr_last(m, rows[i]));
		now[i] = intr_now(m, rows[i], &r) ?
		    fmt_count((unsigned long long)(r + 0.5)) : xstrdup("-");
		if ((int)strlen(rows[i]->name) > wname)
			wname = strlen(rows[i]->name);
		if ((int)strlen(irq[i]) > wirq)
			wirq = strlen(irq[i]);
		if ((int)strlen(count[i]) > wcount)
			wcount = strlen(count[i]);
		if ((int)strlen(now[i]) > wnow)
			wnow = strlen(now[i]);
	}
	fprintf(fp, "%-*s  %-*s  %*s  %*s\n", wname, "DEVICE", wirq, "IRQ",
	    wcount, "SINCE BOOT", wnow, "NOW/s");
	for (i = 0; i < nr; i++) {
		fprintf(fp, "%-*s  %-*s  %*s  %*s\n", wname, rows[i]->name, wirq,
		    irq[i], wcount, count[i], wnow, now[i]);
		free(irq[i]);
		free(count[i]);
		free(now[i]);
	}
	free(irq);
	free(count);
	free(now);
	free(rows);
	return 0;
}

/* The count of a counter in the last sample; its rate now, if two. */
unsigned long long
intr_count(const struct model *m, const struct intr *e)
{
	return intr_last(m, e);
}

int
intr_rate(const struct model *m, const struct intr *e, double *now)
{
	return intr_now(m, e, now);
}

/* MSI or MSI-X, as the boot messages of the device say; NULL if neither. */
const char *
intr_msi(const struct node *n)
{
	return n != NULL ? msi_kind(n) : NULL;
}

/* clock and ipi count interrupts of the kernel, not of a device. */
int
intr_kernel(const char *name)
{
	return strcmp(name, "clock") == 0 || strcmp(name, "ipi") == 0;
}

/* Whether the counter e belongs to the row r. */
int
intr_of(const struct irow *r, const struct intr *e)
{
	if (r->node != NULL)
		return e->node == r->node;
	return e->node == NULL && strcmp(e->name, r->name) == 0;
}

/*
 * The rows of the interrupts tab: one for each device, with its counters
 * added up, and one for each counter that is no device.  *out is the
 * caller's to free; the names point into the model.
 */
size_t
intr_rows(const struct model *m, struct irow **out)
{
	struct irow *r = NULL;
	size_t n = 0, i, k;
	double now, up = m->nsample > 0 ? m->uptime[m->nsample - 1] : 0;

	for (i = 0; i < m->nintr; i++) {
		const struct intr *e = &m->intr[i];

		for (k = 0; k < n && !intr_of(&r[k], e); k++)
			;
		if (k == n) {
			r = xreallocarray(r, n + 1, sizeof(*r));
			memset(&r[n], 0, sizeof(*r));
			r[n].node = e->node;
			r[n].name = e->node != NULL ? e->node->name : e->name;
			r[n].kernel = e->node == NULL && intr_kernel(e->name);
			r[n].hasnow = 1;
			n++;
		}
		r[k].n++;
		r[k].total += intr_last(m, e);
		if (intr_now(m, e, &now))
			r[k].now += now;
		else
			r[k].hasnow = 0;
	}
	for (k = 0; k < n; k++)
		if (up > 0)
			r[k].avg = r[k].total / up;
	*out = r;
	return n;
}

static int sort_total;

static double
irow_rate(const struct irow *r)
{
	return r->hasnow ? r->now : r->avg;
}

/* The busiest first; the rows with no interrupts since boot last. */
static int
cmp_irow(const void *a, const void *b)
{
	const struct irow *x = a, *y = b;

	if ((x->total == 0) != (y->total == 0))
		return x->total == 0 ? 1 : -1;
	if (!sort_total && irow_rate(x) != irow_rate(y))
		return irow_rate(x) > irow_rate(y) ? -1 : 1;
	if (x->total != y->total)
		return x->total > y->total ? -1 : 1;
	return strcmp(x->name, y->name);
}

/* By the rate now, or with by_total by the count since boot. */
void
intr_sort(struct irow *r, size_t n, int by_total)
{
	sort_total = by_total;
	if (n > 1)
		qsort(r, n, sizeof(*r), cmp_irow);
}

/*
 * What a counter of a device is for: "queue 0", "link".  Only for drivers
 * whose code says so: igc(4) and ix(4) give each queue a vector, "igc0:0",
 * and the last vector, "igc0", to the link (ix(4): and other events).
 * queues says that the device has queue vectors.  NULL for the others.
 */
const char *
intr_role(const struct irow *r, const struct intr *e, int queues, char *buf,
    size_t size)
{
	const char *colon = strchr(e->name, ':'), *d;

	if (r->node == NULL || (d = r->node->driver) == NULL ||
	    (strcmp(d, "igc") != 0 && strcmp(d, "ix") != 0))
		return NULL;
	if (colon != NULL) {
		snprintf(buf, size, "queue %s", colon + 1);
		return buf;
	}
	if (!queues)
		return NULL;
	return strcmp(d, "igc") == 0 ? "link" : "link, events";
}

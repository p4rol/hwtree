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
 * The network interfaces of the net source (source.c): their media, state
 * and counters.  The source holds one or two reads, each a line "uptime
 * SECONDS" and a line for each interface.  Two reads give the rates now.
 * An older snapshot has one read with no uptime and no counters.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hwtree.h"

static struct netif *
netif_get(struct model *m, const char *name)
{
	struct netif *f;

	if ((f = model_netif(m, name)) != NULL)
		return f;
	m->netif = xreallocarray(m->netif, m->nnetif + 1, sizeof(*m->netif));
	f = &m->netif[m->nnetif++];
	memset(f, 0, sizeof(*f));
	f->name = xstrdup(name);
	f->up = -1;
	return f;
}

/* "in BYTES PACKETS ERRORS DROPS": 1 if all four are there. */
static int
parse_count(const char *s, struct ifcount *c)
{
	return sscanf(s, "%llu %llu %llu %llu", &c->bytes, &c->packets,
	    &c->errors, &c->drops) == 4;
}

void
parse_netif(struct model *m, const char *text)
{
	struct lines l = { 0 };
	size_t i;
	int read = -1;

	lines_split(&l, text);
	for (i = 0; i < l.n; i++) {
		char *p = l.v[i], *field[16];
		struct netif *f;
		struct node *n;
		size_t before;
		int nf = 0, k, got = 0;

		if (starts(p, "uptime ")) {
			if (++read > 1)
				break;
			m->netup[read] = strtod(p + strlen("uptime "), NULL);
			continue;
		}
		if (read < 0)
			read = 0;	/* no uptime: one read, no rates */
		while (nf < 16) {
			field[nf++] = p;
			if ((p = strchr(p, '\t')) == NULL)
				break;
			*p++ = '\0';
		}
		if (*field[0] == '\0')
			continue;
		before = m->nnetif;
		f = netif_get(m, field[0]);
		if (m->nnetif > before) {	/* new: its media and device */
			if ((n = model_find(m, f->name)) != NULL &&
			    n->state != ST_NOLINE)
				f->node = n;
			if (nf > 1 && *field[1] != '\0')
				f->media = xstrdup(field[1]);
			if (nf > 2 && *field[2] != '\0')
				f->status = xstrdup(field[2]);
		}
		for (k = 3; k < nf; k++) {
			if (strcmp(field[k], "up") == 0)
				f->up = 1;
			else if (strcmp(field[k], "down") == 0)
				f->up = 0;
			else if (starts(field[k], "in "))
				got |= parse_count(field[k] + 3,
				    &f->c[read][NET_IN]);
			else if (starts(field[k], "out "))
				got |= parse_count(field[k] + 4,
				    &f->c[read][NET_OUT]) << 1;
			else if (starts(field[k], "coll "))
				f->coll[read] = strtoull(field[k] + 5, NULL, 10);
			else if (starts(field[k], "can ") && f->can.n == 0) {
				char *c = field[k] + 4, *e;

				for (; *c != '\0'; c = *e ? e + 1 : e) {
					e = c + strcspn(c, ",");
					if (e > c)
						lines_add(&f->can,
						    xstrndup(c, e - c));
				}
			}
		}
		if (got == 3)
			f->in |= 1 << read;
	}
	m->nnetread = read + 1;
	lines_free(&l);
}

void
netif_free(struct model *m)
{
	size_t i;

	for (i = 0; i < m->nnetif; i++) {
		free(m->netif[i].name);
		free(m->netif[i].media);
		free(m->netif[i].status);
		lines_free(&m->netif[i].can);
	}
	free(m->netif);
	m->netif = NULL;
	m->nnetif = 0;
}

struct netif *
model_netif(const struct model *m, const char *name)
{
	size_t i;

	for (i = 0; i < m->nnetif; i++)
		if (strcmp(m->netif[i].name, name) == 0)
			return &m->netif[i];
	return NULL;
}

/* The counters since boot in one direction, of the last read; or NULL. */
const struct ifcount *
netif_total(const struct model *m, const struct netif *f, int dir)
{
	if (m->nnetread == 2 && (f->in & 2))
		return &f->c[1][dir];
	if (f->in & 1)
		return &f->c[0][dir];
	return NULL;
}

/*
 * The rates between the two reads in one direction, a second: bits, not
 * bytes, as link speeds.  0 if there are not two reads, or a counter went
 * back (the interface was made again).
 */
int
netif_rate(const struct model *m, const struct netif *f, int dir,
    struct ifrate *r)
{
	const struct ifcount *a = &f->c[0][dir], *b = &f->c[1][dir];
	double dt = m->netup[1] - m->netup[0];

	memset(r, 0, sizeof(*r));
	if (m->nnetread < 2 || f->in != 3 || dt <= 0 ||
	    b->bytes < a->bytes || b->packets < a->packets ||
	    b->errors < a->errors || b->drops < a->drops)
		return 0;
	r->bits = (b->bytes - a->bytes) * 8.0 / dt;
	r->packets = (b->packets - a->packets) / dt;
	r->errors = (b->errors - a->errors) / dt;
	r->drops = (b->drops - a->drops) / dt;
	return 1;
}

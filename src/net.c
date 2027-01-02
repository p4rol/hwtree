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

#include <ctype.h>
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

/* The rows of the Network tab */

/* The speed of a media word in Mb/s: 1000 for 1000baseT; 0 if none. */
int
media_speed(const char *media)
{
	char *end;
	double v;

	if (media == NULL || !isdigit((unsigned char)*media))
		return 0;
	v = strtod(media, &end);
	if (*end == 'G') {
		v *= 1000;
		end++;
	}
	if (strncmp(end, "base", 4) != 0)
		return 0;
	return (int)v;
}

/* 2500 as "2.5G", 100 as "100M". */
static void
speed_text(int mbps, char *s, size_t len)
{
	if (mbps >= 1000 && mbps % 1000 == 0)
		snprintf(s, len, "%dG", mbps / 1000);
	else if (mbps >= 1000)
		snprintf(s, len, "%.1fG", mbps / 1000.0);
	else
		snprintf(s, len, "%dM", mbps);
}

/* The link in a few words: "1G full", "no carrier", "down", "up". */
char *
net_link(const struct netif *f)
{
	char sp[16];
	int mbps;

	if (f == NULL)
		return xstrdup("");
	if (f->up == 0)
		return xstrdup("down");
	if (f->node != NULL && f->status != NULL &&
	    strcmp(f->status, "active") != 0)
		return xstrdup(f->status);
	if (f->node != NULL && (mbps = media_speed(f->media)) > 0) {
		speed_text(mbps, sp, sizeof(sp));
		return xasprintf("%s%s", sp, strstr(f->media, "full-duplex") ?
		    " full" : strstr(f->media, "half-duplex") ? " half" : "");
	}
	if (f->node != NULL && f->media != NULL)
		return xstrdup(f->media);
	return xstrdup(f->up == 1 ? "up" : "");
}

/* A bits rate: "11.9M", "512k", "640"; with unit, "11.9 Mb/s". */
char *
fmt_bits(double v, int unit)
{
	static const char *const pre[] = { "", "k", "M", "G", "T" };
	int k = 0;

	while (v >= 999.95 && k < 4) {
		v /= 1000;
		k++;
	}
	if (unit)
		return xasprintf(k > 0 && v < 9.95 ? "%.1f %sb/s" : "%.0f %sb/s",
		    v, pre[k]);
	return xasprintf(k > 0 && v < 9.95 ? "%.1f%s" : "%.0f%s", v, pre[k]);
}

/*
 * A bar for a bits rate, of at most width cells: 1 cell from 1 kb/s, and
 * 1 more each time the rate grows 10 times, so 1 Gb/s is 7 cells.
 */
char *
bits_bar(double bits, size_t width)
{
	struct buf b = { 0 };
	double base = 1000;
	size_t n = 0;

	if (bits > 0)
		n = 1;
	while (n > 0 && bits >= base * 10) {
		n++;
		base *= 10;
	}
	if (n > width)
		n = width;
	buf_add(&b, "");
	while (n-- > 0)
		buf_add(&b, BAR_CELL);
	return buf_take(&b);
}

/* The index of a device in the model: the order of the tree. */
static size_t
node_order(const struct model *m, const struct node *n)
{
	size_t i;

	for (i = 0; i < m->nnodes; i++)
		if (m->nodes[i] == n)
			return i;
	return m->nnodes;
}

/*
 * A boot message of the device gives its address: ", address ...".  A
 * wireless card can print it only when its firmware loads, after boot,
 * so these go by the driver.
 */
static const char *const wireless[] = {
	"iwx", "iwm", "iwn", "iwi", "ipw", "wpi", "athn", "ath", "bwfm", "bwi",
	"rtwn", "urtwn", "run", "otus", "ral", "rum", "zyd", "upgt", "uath",
	"mtw", "qwx", "qwz", "pgt", "malo", "acx", "rsu", NULL
};

static int
has_address(const struct node *d)
{
	size_t i;

	for (i = 0; d->driver != NULL && wireless[i] != NULL; i++)
		if (strcmp(d->driver, wireless[i]) == 0)
			return 1;

	for (i = 0; i < d->raw.n; i++)
		if (strstr(d->raw.v[i], ", address ") != NULL ||
		    strstr(d->raw.v[i], ": address ") != NULL)
			return 1;
	return 0;
}

/*
 * The rows of the Network tab: the cards, then the virtual interfaces,
 * then the virtual ones with no traffic since boot.  With no net source
 * (a dmesg file), the devices whose boot messages give an address (a MAC,
 * or "(hidden)"), with no counters: Ethernet and wireless cards print it,
 * a PHY does not.  The rates are those of the two reads of the source;
 * the live screen puts its own in place.
 */
size_t
net_rows(const struct model *m, struct nrow **rp)
{
	struct nrow *r = NULL;
	size_t n = 0, i;

	for (i = 0; i < m->nnetif; i++) {
		struct netif *f = &m->netif[i];
		const struct ifcount *ci = netif_total(m, f, NET_IN);
		const struct ifcount *co = netif_total(m, f, NET_OUT);

		r = xreallocarray(r, n + 1, sizeof(*r));
		memset(&r[n], 0, sizeof(r[n]));
		r[n].name = f->name;
		r[n].node = f->node;
		r[n].f = f;
		r[n].virt = f->node == NULL;
		r[n].idle = r[n].virt && ci != NULL && co != NULL &&
		    ci->bytes == 0 && co->bytes == 0;
		r[n].hasnow = netif_rate(m, f, NET_IN, &r[n].now[NET_IN]) &&
		    netif_rate(m, f, NET_OUT, &r[n].now[NET_OUT]);
		r[n].order = f->node != NULL ? node_order(m, f->node) : i;
		n++;
	}
	for (i = 0; m->nnetif == 0 && i < m->nnodes; i++) {
		struct node *d = m->nodes[i];

		if (d->name == NULL || d->state == ST_NOLINE || !has_address(d))
			continue;
		r = xreallocarray(r, n + 1, sizeof(*r));
		memset(&r[n], 0, sizeof(r[n]));
		r[n].name = d->name;
		r[n].node = d;
		r[n].order = i;
		n++;
	}
	*rp = r;
	return n;
}

/* The bytes in and out since boot of a row; 0 if none. */
static unsigned long long
row_total(const struct nrow *r)
{
	unsigned long long t = 0;
	int d;

	if (r->f == NULL)
		return 0;
	for (d = NET_IN; d <= NET_OUT; d++)
		t += r->f->in & 2 ? r->f->c[1][d].bytes :
		    r->f->in & 1 ? r->f->c[0][d].bytes : 0;
	return t;
}

static int
row_group(const struct nrow *r)
{
	return !r->virt ? 0 : r->idle ? 2 : 1;
}

static int net_bytotal;

static int
cmp_nrow(const void *a, const void *b)
{
	const struct nrow *x = a, *y = b;
	unsigned long long tx, ty;
	double nx, ny;

	if (row_group(x) != row_group(y))
		return row_group(x) - row_group(y);
	if (!net_bytotal && (x->hasnow || y->hasnow)) {
		nx = x->hasnow ? x->now[NET_IN].bits + x->now[NET_OUT].bits : -1;
		ny = y->hasnow ? y->now[NET_IN].bits + y->now[NET_OUT].bits : -1;
		if (nx != ny)
			return nx > ny ? -1 : 1;
	}
	tx = row_total(x);
	ty = row_total(y);
	if (tx != ty)
		return tx > ty ? -1 : 1;
	return x->order < y->order ? -1 : x->order > y->order;
}

/*
 * The order of the tab, in each group: the busiest now first; with
 * bytotal, or with no rates, the most bytes since boot first.
 */
void
net_sort(struct nrow *r, size_t n, int bytotal)
{
	net_bytotal = bytotal;
	qsort(r, n, sizeof(*r), cmp_nrow);
}

/* What a virtual interface is, by its name without the number. */
static const struct {
	const char *kind, *what;
} virtuals[] = {
	{ "lo", "The loopback interface: the traffic of the machine to "
	    "itself." },
	{ "veb", "A virtual Ethernet bridge: it joins its ports into one "
	    "network." },
	{ "vport", "A port of the machine on a veb bridge: the address of the "
	    "machine on that network." },
	{ "bridge", "A bridge: it joins its ports into one network." },
	{ "vlan", "A VLAN: tagged traffic on a card." },
	{ "svlan", "A service VLAN: tagged traffic on a card." },
	{ "trunk", "A trunk: cards joined into one link." },
	{ "aggr", "An aggregation: cards joined into one link with LACP." },
	{ "carp", "A CARP interface: an address that machines share." },
	{ "pflog", "pf writes the packets that it logs here, for pflogd and "
	    "tcpdump." },
	{ "pfsync", "pf sends the state of its connections to another "
	    "firewall here." },
	{ "enc", "The IPsec interface: traffic before encryption and after "
	    "decryption." },
	{ "tun", "A tunnel to a program, with IP packets." },
	{ "tap", "A tunnel to a program, with Ethernet frames." },
	{ "wg", "A WireGuard tunnel." },
	{ "gif", "A tunnel of IP in IP." },
	{ "gre", "A GRE tunnel." },
	{ "egre", "A GRE tunnel of Ethernet frames." },
	{ "mgre", "A GRE tunnel to many points." },
	{ "etherip", "A tunnel of Ethernet frames in IP." },
	{ "vxlan", "A VXLAN tunnel." },
	{ "pppoe", "A PPPoE link over an Ethernet card." },
	{ "pppx", "A PPP link of npppd." },
	{ "vether", "A virtual Ethernet interface." },
	{ "mpe", "An MPLS interface." },
	{ "mpw", "An MPLS pseudowire." },
	{ "mpip", "An MPLS IP pseudowire." },
};

/* The name without its number: veb for veb0. */
static void
if_kind(const char *name, char *kind, size_t len)
{
	size_t n = strlen(name);

	while (n > 0 && isdigit((unsigned char)name[n - 1]))
		n--;
	snprintf(kind, len, "%.*s", (int)n, name);
}

/* The manual of a virtual interface: veb for veb0. */
void
net_page(const char *name, char *page, size_t len)
{
	if_kind(name, page, len);
}

/* "3 input errors", "1 output drop". */
static void
add_count(struct buf *b, unsigned long long v, const char *what)
{
	char *c;

	if (v == 0)
		return;
	c = fmt_count(v);
	buf_printf(b, "%s%s %s%s", b->len ? ", " : "", c, what,
	    v == 1 ? "" : "s");
	free(c);
}

/*
 * What the numbers say, in sentences: what a virtual interface is, the
 * state of the link, a link slower than the card can do, half duplex,
 * errors and drops.  now holds the rates if hasnow.
 */
void
net_words(const struct model *m, const struct netif *f,
    const struct ifrate *now, int hasnow, struct lines *l)
{
	const struct ifcount *ci, *co;
	char kind[32];
	struct buf b = { 0 };
	size_t i;
	int card = f->node != NULL, best = 0, cur;
	const char *bestm = NULL;

	if (!card) {
		if_kind(f->name, kind, sizeof(kind));
		for (i = 0; i < sizeof(virtuals) / sizeof(virtuals[0]); i++)
			if (strcmp(virtuals[i].kind, kind) == 0)
				break;
		lines_add(l, xstrdup(i < sizeof(virtuals) / sizeof(virtuals[0]) ?
		    virtuals[i].what : "A virtual interface: no device of the "
		    "boot messages has this name."));
	}
	if (f->up == 0)
		lines_add(l, xstrdup("The interface is down."));
	else if (card && f->status != NULL &&
	    strcmp(f->status, "no carrier") == 0)
		lines_add(l, xstrdup("No carrier: no cable, or the other end is "
		    "off."));
	cur = card ? media_speed(f->media) : 0;
	for (i = 0; cur > 0 && i < f->can.n; i++)
		if (media_speed(f->can.v[i]) > best) {
			best = media_speed(f->can.v[i]);
			bestm = f->can.v[i];
		}
	if (cur > 0 && best > cur && f->status != NULL &&
	    strcmp(f->status, "active") == 0)
		lines_add(l, xasprintf("The link is at %.*s, and the card can do "
		    "%.*s. The cable, or the port at the other end, sets the "
		    "speed.", (int)strcspn(f->media, " "), f->media,
		    (int)strcspn(bestm, " "), bestm));
	ci = netif_total(m, f, NET_IN);
	co = netif_total(m, f, NET_OUT);
	if (card && f->media != NULL && strstr(f->media, "half-duplex")) {
		char *c = fmt_count(f->coll[m->nnetread == 2 && (f->in & 2)]);

		lines_add(l, xasprintf("Half duplex: the other end may not "
		    "negotiate. Collisions since boot: %s.", c));
		free(c);
	}
	if (ci == NULL || co == NULL)
		return;
	add_count(&b, ci->errors, "input error");
	add_count(&b, ci->drops, "input drop");
	add_count(&b, co->errors, "output error");
	add_count(&b, co->drops, "output drop");
	if (b.len == 0) {
		lines_add(l, xstrdup("No errors or drops since boot."));
		return;
	}
	lines_add(l, xasprintf("Since boot: %s.", b.s));
	free(b.s);
	if (hasnow && (now[NET_IN].errors + now[NET_IN].drops +
	    now[NET_OUT].errors + now[NET_OUT].drops) > 0) {
		char *c = fmt_rate(now[NET_IN].errors + now[NET_IN].drops +
		    now[NET_OUT].errors + now[NET_OUT].drops);

		lines_add(l, xasprintf("Errors and drops now: %s a second.", c));
		free(c);
	}
}

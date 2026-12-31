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
 * The pci source, which only root can read: one line for each PCI
 * function, as pcidump -v shows them.  The line starts
 *
 *	0 1:0:0 vendor 8086 product 15f3 class 02 subclass 00 rev 03
 *
 * and words follow, in any order: "link gen2 x1 max gen2 x1 aspm 2",
 * "pin A off", "power D0 can D3", "msi 1 1 off", "msix 5 on bar 3 pba 3",
 * "caps 01,05,11,10", "ecaps 01,03,18" and "bar 0x10 mem 0xa1200000
 * 0x100000".  Older snapshots have only the link, without aspm.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hwtree.h"

#define MAXWORDS	200
#define PCITERM		12	/* the width of the terms of the rows */

static int
hex_list(unsigned *v, int max, const char *s)
{
	int n = 0;
	char *e;

	while (*s && n < max) {
		v[n++] = (unsigned)strtoul(s, &e, 16);
		if (e == s || *e != ',')
			break;
		s = e + 1;
	}
	return n;
}

static int
word_is(char **w, int nw, int k, const char *s)
{
	return k < nw && strcmp(w[k], s) == 0;
}

/* The words after the fixed start of a line. */
static void
pci_words(struct pcirow *r, const char *line)
{
	char *copy = xstrdup(line), *p = copy, *t, *w[MAXWORDS];
	int nw = 0, k;

	while ((t = strsep(&p, " ")) != NULL && nw < MAXWORDS)
		if (*t)
			w[nw++] = t;
	for (k = 9; k < nw; k++) {
		if (word_is(w, nw, k, "link") && k + 5 < nw &&
		    word_is(w, nw, k + 3, "max")) {
			sscanf(w[k + 1], "gen%d", &r->gen);
			sscanf(w[k + 2], "x%d", &r->width);
			sscanf(w[k + 4], "gen%d", &r->maxgen);
			sscanf(w[k + 5], "x%d", &r->maxwidth);
			k += 5;
		} else if (word_is(w, nw, k, "aspm") && k + 1 < nw) {
			r->aspm = atoi(w[++k]);
		} else if (word_is(w, nw, k, "pin") && k + 1 < nw) {
			r->pin = w[++k][0];
			if (word_is(w, nw, k + 1, "off")) {
				r->pinoff = 1;
				k++;
			}
		} else if (word_is(w, nw, k, "power") && k + 1 < nw &&
		    w[k + 1][0] == 'D') {
			r->power = atoi(w[++k] + 1);
			if (word_is(w, nw, k + 1, "can") && k + 2 < nw) {
				strlcpy(r->sleep, w[k + 2], sizeof(r->sleep));
				k += 2;
			}
		} else if (word_is(w, nw, k, "msi") && k + 3 < nw) {
			r->msi = atoi(w[k + 1]);
			r->msien = atoi(w[k + 2]);
			r->msion = strcmp(w[k + 3], "on") == 0;
			k += 3;
		} else if (word_is(w, nw, k, "msix") && k + 2 < nw) {
			r->msix = atoi(w[k + 1]);
			r->msixon = strcmp(w[k + 2], "on") == 0;
			k += 2;
			if (word_is(w, nw, k + 1, "bar") && k + 2 < nw) {
				r->msixbar = atoi(w[k + 2]);
				k += 2;
			}
			if (word_is(w, nw, k + 1, "pba") && k + 2 < nw) {
				r->msixpba = atoi(w[k + 2]);
				k += 2;
			}
		} else if (word_is(w, nw, k, "caps") && k + 1 < nw) {
			r->ncaps = hex_list(r->caps, MAXCAPS, w[++k]);
		} else if (word_is(w, nw, k, "ecaps") && k + 1 < nw) {
			r->necaps = hex_list(r->ecaps, MAXCAPS, w[++k]);
		} else if (word_is(w, nw, k, "bar") && k + 4 < nw &&
		    r->nbar < MAXBARS) {
			struct pcibar *b = &r->bar[r->nbar++];

			b->reg = (int)strtol(w[k + 1], NULL, 0);
			b->io = strcmp(w[k + 2], "io") == 0;
			b->prefetch = strcmp(w[k + 2], "mem-pf") == 0;
			b->addr = strtoull(w[k + 3], NULL, 0);
			b->size = strtoull(w[k + 4], NULL, 0);
			k += 4;
		}
	}
	free(copy);
}

void
parse_pci(struct model *m, const char *text)
{
	struct lines l = { 0 };
	struct pcirow r;
	size_t i;

	lines_split(&l, text);
	m->pci = xcalloc(l.n, sizeof(*m->pci));
	for (i = 0; i < l.n; i++) {
		memset(&r, 0, sizeof(r));
		r.aspm = r.power = r.msixbar = r.msixpba = -1;
		if (sscanf(l.v[i], "%d %d:%d:%d vendor %x product %x class %x "
		    "subclass %x rev %x", &r.domain, &r.bus, &r.dev, &r.func,
		    &r.vendor, &r.product, &r.class, &r.subclass, &r.rev) != 9)
			continue;
		pci_words(&r, l.v[i]);
		m->pci[m->npci++] = r;
	}
	lines_free(&l);
}

/* The class and subclass in words, as the PCI specification names them. */
const char *
pci_class_name(unsigned cls, unsigned sub)
{
	static const struct {
		unsigned cls, sub;	/* sub 0xffff: any other */
		const char *name;
	} t[] = {
		{ 0x00, 0xffff, "old device, no class" },
		{ 0x01, 0x00, "SCSI storage" },
		{ 0x01, 0x01, "IDE storage" },
		{ 0x01, 0x04, "RAID storage" },
		{ 0x01, 0x05, "ATA storage" },
		{ 0x01, 0x06, "SATA storage" },
		{ 0x01, 0x07, "SAS storage" },
		{ 0x01, 0x08, "NVMe storage" },
		{ 0x01, 0xffff, "storage" },
		{ 0x02, 0x00, "Ethernet" },
		{ 0x02, 0xffff, "network" },
		{ 0x03, 0x00, "VGA display" },
		{ 0x03, 0x02, "3D display" },
		{ 0x03, 0xffff, "display" },
		{ 0x04, 0x01, "audio" },
		{ 0x04, 0x03, "HD audio" },
		{ 0x04, 0xffff, "multimedia" },
		{ 0x05, 0xffff, "memory" },
		{ 0x06, 0x00, "host bridge" },
		{ 0x06, 0x01, "ISA bridge" },
		{ 0x06, 0x04, "PCI bridge" },
		{ 0x06, 0xffff, "bridge" },
		{ 0x07, 0x00, "serial port" },
		{ 0x07, 0xffff, "communication" },
		{ 0x08, 0x05, "SD host" },
		{ 0x08, 0xffff, "system peripheral" },
		{ 0x09, 0xffff, "input" },
		{ 0x0c, 0x00, "FireWire" },
		{ 0x0c, 0x03, "USB" },
		{ 0x0c, 0x05, "SMBus" },
		{ 0x0c, 0x07, "IPMI" },
		{ 0x0c, 0xffff, "serial bus" },
		{ 0x0d, 0xffff, "wireless" },
		{ 0x10, 0xffff, "encryption" },
		{ 0x11, 0xffff, "signal processing" },
		{ 0x12, 0xffff, "accelerator" },
	};
	size_t i;

	for (i = 0; i < sizeof(t) / sizeof(t[0]); i++)
		if (t[i].cls == cls && (t[i].sub == sub || t[i].sub == 0xffff))
			return t[i].name;
	return NULL;
}

/*
 * A capability that the other rows do not show, in words.  ext is 1 for
 * the extended capabilities of PCI Express.
 */
const char *
pci_cap_name(int ext, unsigned id)
{
	static const struct {
		int ext;
		unsigned id;
		const char *name;
	} t[] = {
		{ 0, 0x02, "AGP" },
		{ 0, 0x03, "VPD (product data)" },
		{ 0, 0x04, "slot numbers" },
		{ 0, 0x06, "hot swap" },
		{ 0, 0x07, "PCI-X" },
		{ 0, 0x08, "HyperTransport" },
		{ 0, 0x09, "vendor data" },
		{ 0, 0x0a, "debug port" },
		{ 0, 0x0c, "hot plug" },
		{ 0, 0x0d, "bridge subsystem IDs" },
		{ 0, 0x0e, "AGP 8x" },
		{ 0, 0x12, "SATA" },
		{ 0, 0x13, "AF (function reset)" },
		{ 1, 0x01, "AER (error reports)" },
		{ 1, 0x02, "virtual channels" },
		{ 1, 0x03, "serial number" },
		{ 1, 0x04, "power budget" },
		{ 1, 0x0b, "vendor data" },
		{ 1, 0x0d, "ACS (access control)" },
		{ 1, 0x0e, "ARI (more functions)" },
		{ 1, 0x0f, "ATS (address translation)" },
		{ 1, 0x10, "SR-IOV (virtual functions)" },
		{ 1, 0x12, "multicast" },
		{ 1, 0x13, "PRI (page requests)" },
		{ 1, 0x15, "resizable BAR" },
		{ 1, 0x17, "TPH (cache hints)" },
		{ 1, 0x18, "LTR (latency reports)" },
		{ 1, 0x19, "gen3 lane settings" },
		{ 1, 0x1b, "PASID (address spaces)" },
		{ 1, 0x1d, "DPC (stops on errors)" },
		{ 1, 0x1e, "L1 substates" },
		{ 1, 0x1f, "PTM (precise time)" },
		{ 1, 0x25, "data link features" },
		{ 1, 0x26, "gen4 lane settings" },
		{ 1, 0x27, "lane margining" },
		{ 1, 0x2a, "gen5 lane settings" },
	};
	size_t i;

	for (i = 0; i < sizeof(t) / sizeof(t[0]); i++)
		if (t[i].ext == ext && t[i].id == id)
			return t[i].name;
	return NULL;
}

/*
 * A row "term        text": the text wraps at the blanks, and the next
 * lines start under it.  A tab is a blank that does not wrap.
 */
static void
add_row(struct lines *l, const char *term, const char *text, int width)
{
	struct buf b = { 0 };
	const char *s = text;
	int col = width - PCITERM;

	buf_printf(&b, "%-*s", PCITERM, term);
	while (*s) {
		size_t n = strcspn(s, " ");
		int used = (int)u8width(b.s) - PCITERM;

		if (used > 0 && used + 1 + (int)n > col) {
			lines_add(l, buf_take(&b));
			memset(&b, 0, sizeof(b));
			buf_printf(&b, "%-*s", PCITERM, "");
			used = 0;
		}
		if (used > 0)
			buf_add(&b, " ");
		for (; n > 0; n--, s++)
			buf_printf(&b, "%c", *s == '\t' ? ' ' : *s);
		while (*s == ' ')
			s++;
	}
	lines_add(l, buf_take(&b));
}

static const char *
dstate(int d)
{
	switch (d) {
	case 0:
		return "D0 (on)";
	case 1:
		return "D1 (light sleep)";
	case 2:
		return "D2 (deep sleep)";
	default:
		return "D3 (off)";
	}
}

/* The rows of the details for one PCI function, at most width wide. */
void
pci_lines(const struct pcirow *r, struct lines *l, int width)
{
	struct buf b = { 0 };
	const char *cn = pci_class_name(r->class, r->subclass);
	char *s, *sz;
	int i, j, k;

	s = xasprintf("%04x:%04x, class %02x.%02x%s%s", r->vendor, r->product,
	    r->class, r->subclass, cn ? ", " : "", cn ? cn : "");
	add_row(l, "PCI", s, width);
	free(s);
	if (r->maxwidth > 0) {
		static const char *aspm[] = { "no power saving",
		    "power saving in L0s", "power saving in L1",
		    "power saving in L0s and L1" };

		s = xasprintf("gen%d x%d, can do gen%d x%d", r->gen, r->width,
		    r->maxgen, r->maxwidth);
		add_row(l, "PCIe link", s, width);
		free(s);
		if (r->aspm >= 0)
			add_row(l, "", aspm[r->aspm & 3], width);
	}
	if (r->msix > 0) {
		s = xasprintf("%d vector%s%s", r->msix, r->msix == 1 ? "" : "s",
		    r->msixon ? ", in use" : "");
		add_row(l, "MSI-X", s, width);
		free(s);
	}
	if (r->msi > 0) {
		if (r->msion && r->msien != r->msi)
			s = xasprintf("%d of %d vectors in use", r->msien, r->msi);
		else
			s = xasprintf("%d vector%s%s", r->msi,
			    r->msi == 1 ? "" : "s", r->msion ? ", in use" : "");
		add_row(l, "MSI", s, width);
		free(s);
	}
	if (r->pin && !r->pinoff && !r->msion && !r->msixon) {
		s = xasprintf("INT%c, in use", r->pin);
		add_row(l, "line", s, width);
		free(s);
	}
	if (r->power >= 0) {
		char sleep[sizeof(r->sleep) + 8];

		strlcpy(sleep, r->sleep, sizeof(sleep));
		for (i = 0; sleep[i]; i++)
			if (sleep[i] == ',') {
				memmove(sleep + i + 2, sleep + i + 1,
				    strlen(sleep + i + 1) + 1);
				sleep[++i] = ' ';
			}
		s = xasprintf("%s%s%s", dstate(r->power),
		    *sleep ? ", can sleep in " : "", sleep);
		add_row(l, "power", s, width);
		free(s);
	}
	for (j = 0; j < 2; j++) {
		int first = 1;

		for (i = 0; i < r->nbar; i++) {
			const struct pcibar *p = &r->bar[i];
			int bir = (p->reg - 0x10) / 4;
			const char *use = "";

			if (p->io != j)
				continue;
			if (r->msix > 0 && bir == r->msixbar && bir == r->msixpba)
				use = "  MSI-X table and pending bits";
			else if (r->msix > 0 && bir == r->msixbar)
				use = "  MSI-X table";
			else if (r->msix > 0 && bir == r->msixpba)
				use = "  MSI-X pending bits";
			sz = fmt_size((long long)p->size);
			s = xasprintf("%#llx  %s%s%s", p->addr, sz,
			    p->prefetch ? "  prefetchable" : "", use);
			/* The row keeps its blanks, and does not wrap. */
			for (k = 0; s[k]; k++)
				if (s[k] == ' ')
					s[k] = '\t';
			add_row(l, first ? (j ? "I/O ports" : "memory") : "", s,
			    width);
			free(s);
			free(sz);
			first = 0;
		}
	}
	for (j = 0; j < 2; j++) {
		const unsigned *ids = j ? r->ecaps : r->caps;
		int n = j ? r->necaps : r->ncaps;

		for (i = 0; i < n; i++) {
			const char *name;
			char hex[16];

			if (!j && (ids[i] == 0x01 || ids[i] == 0x05 ||
			    ids[i] == 0x10 || ids[i] == 0x11))
				continue;
			if ((name = pci_cap_name(j, ids[i])) == NULL) {
				snprintf(hex, sizeof(hex), "%s0x%02x",
				    j ? "extended " : "", ids[i]);
				name = hex;
			}
			if (b.len)
				buf_add(&b, ", ");
			for (; *name; name++)
				buf_printf(&b, "%c", *name == ' ' ? '\t' : *name);
		}
	}
	if (b.len) {
		add_row(l, "other", b.s, width);
		free(b.s);
	}
}

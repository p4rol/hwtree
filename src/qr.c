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
 * QR codes (ISO/IEC 18004), in byte mode only, and the boot messages as a
 * stream of them for the QR tab.
 *
 * The stream: the boot messages, packed by zlib (RFC 1950), cut in equal
 * pieces.  Each piece is one QR code, with a head of QR_HEAD bytes:
 *
 *	0	the format of the stream: 1
 *	1	the number of the piece, from 0
 *	2	the number of pieces, 1 to 255
 *	3-6	the CRC-32 of the packed text, most significant byte first
 *
 * The CRC tells the codes of one stream from the codes of another, and
 * checks the text once the pieces are put together again.
 */

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "hwtree.h"

/* By level (L, M, Q, H) and version: error correction words of a block. */
static const signed char ecc_words[4][41] = {
	{ -1, 7, 10, 15, 20, 26, 18, 20, 24, 30, 18, 20, 24, 26, 30, 22, 24,
	  28, 30, 28, 28, 28, 28, 30, 30, 26, 28, 30, 30, 30, 30, 30, 30, 30,
	  30, 30, 30, 30, 30, 30, 30 },
	{ -1, 10, 16, 26, 18, 24, 16, 18, 22, 22, 26, 30, 22, 22, 24, 24, 28,
	  28, 26, 26, 26, 26, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28,
	  28, 28, 28, 28, 28, 28, 28 },
	{ -1, 13, 22, 18, 26, 18, 24, 18, 22, 20, 24, 28, 26, 24, 20, 30, 24,
	  28, 28, 26, 30, 28, 30, 30, 30, 30, 28, 30, 30, 30, 30, 30, 30, 30,
	  30, 30, 30, 30, 30, 30, 30 },
	{ -1, 17, 28, 22, 16, 22, 28, 26, 26, 24, 28, 24, 28, 22, 24, 24, 30,
	  28, 28, 26, 28, 30, 24, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30,
	  30, 30, 30, 30, 30, 30, 30 },
};

/* By level and version: the number of blocks. */
static const signed char ecc_blocks[4][41] = {
	{ -1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 4, 4, 4, 4, 4, 6, 6, 6, 6, 7, 8, 8,
	  9, 9, 10, 12, 12, 12, 13, 14, 15, 16, 17, 18, 19, 19, 20, 21, 22, 24,
	  25 },
	{ -1, 1, 1, 1, 2, 2, 4, 4, 4, 5, 5, 5, 8, 9, 9, 10, 10, 11, 13, 14,
	  16, 17, 17, 18, 20, 21, 23, 25, 26, 28, 29, 31, 33, 35, 37, 38, 40,
	  43, 45, 47, 49 },
	{ -1, 1, 1, 2, 2, 4, 4, 6, 6, 8, 8, 8, 10, 12, 16, 12, 17, 16, 18, 21,
	  20, 23, 23, 25, 27, 29, 34, 34, 35, 38, 40, 43, 45, 48, 51, 53, 56,
	  59, 62, 65, 68 },
	{ -1, 1, 1, 2, 4, 4, 4, 5, 6, 8, 8, 11, 11, 16, 16, 18, 16, 19, 21,
	  25, 25, 25, 34, 30, 32, 35, 37, 40, 42, 45, 48, 51, 54, 57, 60, 63,
	  66, 70, 74, 77, 81 },
};

/* The two bits of each level in the format information. */
static const int level_bits[4] = { 1, 0, 3, 2 };

/* The modules of a version that hold data and error correction. */
static int
raw_modules(int ver)
{
	int r = (16 * ver + 128) * ver + 64, n;

	if (ver >= 2) {
		n = ver / 7 + 2;
		r -= (25 * n - 10) * n - 55;
		if (ver >= 7)
			r -= 36;
	}
	return r;
}

static int
data_words(int ver, int level)
{
	return raw_modules(ver) / 8 - ecc_words[level][ver] *
	    ecc_blocks[level][ver];
}

size_t
qr_capacity(int ver, int level)
{
	int bits;

	if (ver < 1 || ver > 40 || level < QR_L || level > QR_H)
		return 0;
	bits = data_words(ver, level) * 8 - 4 - (ver < 10 ? 8 : 16);
	return bits / 8;
}

/* Multiplication in GF(2^8), modulo x^8 + x^4 + x^3 + x^2 + 1. */
static unsigned
gf_mul(unsigned x, unsigned y)
{
	unsigned z = 0;
	int i;

	for (i = 7; i >= 0; i--) {
		z = (z << 1) ^ ((z >> 7) * 0x11d);
		z ^= ((y >> i) & 1) * x;
	}
	return z & 0xff;
}

/* The Reed-Solomon error correction words of n data words. */
void
qr_ecc(const unsigned char *data, size_t n, int degree, unsigned char *out)
{
	unsigned char div[32];
	unsigned root = 1, f;
	size_t k;
	int i, j;

	memset(div, 0, sizeof(div));
	div[degree - 1] = 1;
	for (i = 0; i < degree; i++) {
		for (j = 0; j < degree; j++) {
			div[j] = gf_mul(div[j], root);
			if (j + 1 < degree)
				div[j] ^= div[j + 1];
		}
		root = gf_mul(root, 2);
	}
	memset(out, 0, degree);
	for (k = 0; k < n; k++) {
		f = data[k] ^ out[0];
		memmove(out, out + 1, degree - 1);
		out[degree - 1] = 0;
		for (i = 0; i < degree; i++)
			out[i] ^= gf_mul(div[i], f);
	}
}

/* The 15 bits of the format information, masked. */
unsigned
qr_format_bits(int level, int mask)
{
	unsigned data = level_bits[level] << 3 | mask, rem = data;
	int i;

	for (i = 0; i < 10; i++)
		rem = (rem << 1) ^ ((rem >> 9) * 0x537);
	return ((data << 10) | rem) ^ 0x5412;
}

/* The 18 bits of the version information, from version 7. */
unsigned long
qr_version_bits(int ver)
{
	unsigned long rem = ver;
	int i;

	for (i = 0; i < 12; i++)
		rem = (rem << 1) ^ ((rem >> 11) * 0x1f25);
	return (unsigned long)ver << 12 | rem;
}

struct grid {
	struct qrcode	*q;
	unsigned char	*fn;	/* the module is part of a pattern */
};

static void
set_fn(struct grid *g, int x, int y, int dark)
{
	g->q->m[y * g->q->size + x] = dark != 0;
	g->fn[y * g->q->size + x] = 1;
}

static void
finder(struct grid *g, int cx, int cy)
{
	int dx, dy, d, x, y;

	for (dy = -4; dy <= 4; dy++)
		for (dx = -4; dx <= 4; dx++) {
			d = abs(dx) > abs(dy) ? abs(dx) : abs(dy);
			x = cx + dx;
			y = cy + dy;
			if (x >= 0 && x < g->q->size && y >= 0 && y < g->q->size)
				set_fn(g, x, y, d != 2 && d != 4);
		}
}

static void
alignment(struct grid *g, int cx, int cy)
{
	int dx, dy, d;

	for (dy = -2; dy <= 2; dy++)
		for (dx = -2; dx <= 2; dx++) {
			d = abs(dx) > abs(dy) ? abs(dx) : abs(dy);
			set_fn(g, cx + dx, cy + dy, d != 1);
		}
}

static void
format_info(struct grid *g, int mask)
{
	unsigned bits = qr_format_bits(g->q->level, mask);
	int i, s = g->q->size;

#define BIT(i)	((bits >> (i)) & 1)
	for (i = 0; i <= 5; i++)
		set_fn(g, 8, i, BIT(i));
	set_fn(g, 8, 7, BIT(6));
	set_fn(g, 8, 8, BIT(7));
	set_fn(g, 7, 8, BIT(8));
	for (i = 9; i < 15; i++)
		set_fn(g, 14 - i, 8, BIT(i));
	for (i = 0; i < 8; i++)
		set_fn(g, s - 1 - i, 8, BIT(i));
	for (i = 8; i < 15; i++)
		set_fn(g, 8, s - 15 + i, BIT(i));
	set_fn(g, 8, s - 8, 1);		/* the dark module */
#undef BIT
}

static void
patterns(struct grid *g)
{
	int s = g->q->size, ver = g->q->ver, i, j, n, step, pos[7];
	unsigned long bits;

	for (i = 0; i < s; i++) {
		set_fn(g, 6, i, i % 2 == 0);
		set_fn(g, i, 6, i % 2 == 0);
	}
	finder(g, 3, 3);
	finder(g, s - 4, 3);
	finder(g, 3, s - 4);
	if (ver >= 2) {
		n = ver / 7 + 2;
		step = (ver * 8 + n * 3 + 5) / (n * 4 - 4) * 2;
		pos[0] = 6;
		for (i = n - 1, j = s - 7; i >= 1; i--, j -= step)
			pos[i] = j;
		for (i = 0; i < n; i++)
			for (j = 0; j < n; j++)
				if (!((i == 0 && j == 0) || (i == 0 && j == n - 1) ||
				    (i == n - 1 && j == 0)))
					alignment(g, pos[i], pos[j]);
	}
	format_info(g, 0);	/* marks the modules; the mask comes later */
	if (ver >= 7) {
		bits = qr_version_bits(ver);
		for (i = 0; i < 18; i++) {
			int a = s - 11 + i % 3, b = i / 3, d = (bits >> i) & 1;

			set_fn(g, a, b, d);
			set_fn(g, b, a, d);
		}
	}
}

static int
mask_at(int mask, int x, int y)
{
	switch (mask) {
	case 0:
		return (x + y) % 2 == 0;
	case 1:
		return y % 2 == 0;
	case 2:
		return x % 3 == 0;
	case 3:
		return (x + y) % 3 == 0;
	case 4:
		return (x / 3 + y / 2) % 2 == 0;
	case 5:
		return x * y % 2 + x * y % 3 == 0;
	case 6:
		return (x * y % 2 + x * y % 3) % 2 == 0;
	default:
		return ((x + y) % 2 + x * y % 3) % 2 == 0;
	}
}

static void
apply_mask(struct grid *g, int mask)
{
	int x, y, s = g->q->size;

	for (y = 0; y < s; y++)
		for (x = 0; x < s; x++)
			if (!g->fn[y * s + x] && mask_at(mask, x, y))
				g->q->m[y * s + x] ^= 1;
}

/* The penalty of the four rules of the standard: the lowest one wins. */
static long
penalty(const struct qrcode *q)
{
	static const unsigned char look[11] = { 1, 0, 1, 1, 1, 0, 1, 0, 0, 0,
	    0 };
	const unsigned char *m = q->m;
	int s = q->size, a, b, i, run, fwd, rev, dark = 0, total;
	long p = 0;

#define AT(x, y)	m[(y) * s + (x)]
	/* 1: runs of five or more of one colour, in rows and columns */
	for (a = 0; a < s; a++) {
		for (run = 1, b = 1; b <= s; b++) {
			if (b < s && AT(b, a) == AT(b - 1, a))
				run++;
			else {
				if (run >= 5)
					p += 3 + run - 5;
				run = 1;
			}
		}
		for (run = 1, b = 1; b <= s; b++) {
			if (b < s && AT(a, b) == AT(a, b - 1))
				run++;
			else {
				if (run >= 5)
					p += 3 + run - 5;
				run = 1;
			}
		}
	}
	/* 2: blocks of 2 x 2 of one colour */
	for (a = 0; a + 1 < s; a++)
		for (b = 0; b + 1 < s; b++)
			if (AT(b, a) == AT(b + 1, a) && AT(b, a) == AT(b, a + 1) &&
			    AT(b, a) == AT(b + 1, a + 1))
				p += 3;
	/* 3: what looks like a finder, in rows and columns */
	for (a = 0; a < s; a++)
		for (b = 0; b + 11 <= s; b++) {
			for (fwd = rev = 1, i = 0; i < 11; i++) {
				fwd &= AT(b + i, a) == look[i];
				rev &= AT(b + i, a) == look[10 - i];
			}
			p += 40 * (fwd + rev);
			for (fwd = rev = 1, i = 0; i < 11; i++) {
				fwd &= AT(a, b + i) == look[i];
				rev &= AT(a, b + i) == look[10 - i];
			}
			p += 40 * (fwd + rev);
		}
	/* 4: the share of dark modules, away from half */
	total = s * s;
	for (i = 0; i < total; i++)
		dark += m[i];
	p += 10L * ((abs(dark * 20 - total * 10) + total - 1) / total - 1);
#undef AT
	return p;
}

static void
put_bits(unsigned char *w, size_t *pos, unsigned long v, int n)
{
	int i;

	for (i = n - 1; i >= 0; i--, (*pos)++)
		if ((v >> i) & 1)
			w[*pos >> 3] |= 0x80 >> (*pos & 7);
}

/*
 * The data words, with their error correction words, in the order of the
 * standard: blocks cut from the data, then one word of each block in turn.
 */
static unsigned char *
codewords(const unsigned char *data, size_t len, int ver, int level)
{
	int nraw = raw_modules(ver) / 8, ndata = data_words(ver, level);
	int ecc = ecc_words[level][ver], nb = ecc_blocks[level][ver];
	int nshort = nb - nraw % nb, slen = nraw / nb, i, j, k, dl;
	unsigned char *w, *blk, *all, pad;
	size_t pos = 0, n;

	w = xcalloc(ndata, 1);
	put_bits(w, &pos, 4, 4);			/* byte mode */
	put_bits(w, &pos, len, ver < 10 ? 8 : 16);
	for (n = 0; n < len; n++)
		put_bits(w, &pos, data[n], 8);
	pos += (size_t)ndata * 8 - pos < 4 ? (size_t)ndata * 8 - pos : 4;
	pos = (pos + 7) / 8;
	for (pad = 0xec; pos < (size_t)ndata; pos++, pad ^= 0xec ^ 0x11)
		w[pos] = pad;

	/* Each block has slen + 1 places; a short one leaves one unused. */
	blk = xcalloc(nb, slen + 1);
	for (i = 0, k = 0; i < nb; i++) {
		dl = slen - ecc + (i < nshort ? 0 : 1);
		memcpy(blk + i * (slen + 1), w + k, dl);
		qr_ecc(w + k, dl, ecc, blk + i * (slen + 1) + slen + 1 - ecc);
		k += dl;
	}
	all = xmalloc(nraw);
	for (i = 0, n = 0; i <= slen; i++)
		for (j = 0; j < nb; j++)
			if (i != slen - ecc || j >= nshort)
				all[n++] = blk[j * (slen + 1) + i];
	free(blk);
	free(w);
	return all;
}

int
qr_encode(const unsigned char *data, size_t len, int ver, int level,
    struct qrcode *q)
{
	struct grid g;
	unsigned char *all;
	size_t i = 0, nbits;
	int s, right, vert, j, x, y, mask, best = 0;
	long p, low = -1;

	memset(q, 0, sizeof(*q));
	if (len > qr_capacity(ver, level))
		return -1;
	s = q->size = ver * 4 + 17;
	q->ver = ver;
	q->level = level;
	q->m = xcalloc(s, s);
	g.q = q;
	g.fn = xcalloc(s, s);
	patterns(&g);

	/* Up and down in columns of two, from the right, past the timing. */
	all = codewords(data, len, ver, level);
	nbits = (size_t)(raw_modules(ver) / 8) * 8;
	for (right = s - 1; right >= 1; right -= 2) {
		if (right == 6)
			right = 5;
		for (vert = 0; vert < s; vert++)
			for (j = 0; j < 2; j++) {
				x = right - j;
				y = ((right + 1) & 2) == 0 ? s - 1 - vert : vert;
				if (!g.fn[y * s + x] && i < nbits) {
					q->m[y * s + x] =
					    (all[i >> 3] >> (7 - (i & 7))) & 1;
					i++;
				}
			}
	}
	free(all);

	for (mask = 0; mask < 8; mask++) {
		apply_mask(&g, mask);
		format_info(&g, mask);
		p = penalty(q);
		if (low < 0 || p < low) {
			low = p;
			best = mask;
		}
		apply_mask(&g, mask);	/* undoes it */
	}
	apply_mask(&g, best);
	format_info(&g, best);
	q->mask = best;
	free(g.fn);
	return 0;
}

void
qr_free(struct qrcode *q)
{
	free(q->m);
	q->m = NULL;
}

/* The boot messages: the last boot, with private values hidden or not. */
char *
qr_text(const struct snap *s, int priv)
{
	enum src src = s->text[SRC_DMESG_BOOT] != NULL ? SRC_DMESG_BOOT :
	    SRC_DMESG;
	char *h, *t;

	if (s->text[src] == NULL)
		return NULL;
	h = priv ? xstrdup(s->text[src]) : hide_text(src, s->text[src]);
	t = xstrdup(dmesg_last_boot(h));
	free(h);
	return t;
}

int
qr_pack(const char *text, struct qrstream *st)
{
	uLongf n;
	size_t len = strlen(text);

	memset(st, 0, sizeof(*st));
	n = compressBound(len);
	st->data = xmalloc(n);
	if (compress2(st->data, &n, (const Bytef *)text, len, 9) != Z_OK) {
		free(st->data);
		st->data = NULL;
		return -1;
	}
	st->len = n;
	st->textlen = len;
	st->crc = crc32(0L, st->data, n);
	return 0;
}

/*
 * The pieces for codes of at most version maxver: as few as can be at
 * level M, of one size, in the smallest version that holds them, at the
 * highest level of error correction that the version allows (M at least:
 * a screen has glare, and a camera can see a code half drawn).  -1: more
 * than 255 pieces.
 */
int
qr_plan(struct qrstream *st, int maxver)
{
	size_t per;
	int ver, level;

	if (maxver > 40)
		maxver = 40;
	if (maxver < 1 || qr_capacity(maxver, QR_M) <= QR_HEAD)
		return -1;
	per = qr_capacity(maxver, QR_M) - QR_HEAD;
	st->nframes = st->len == 0 ? 1 : (st->len + per - 1) / per;
	if (st->nframes > 255)
		return -1;
	st->chunk = (st->len + st->nframes - 1) / st->nframes;
	for (ver = 1; qr_capacity(ver, QR_M) < st->chunk + QR_HEAD; ver++)
		;
	for (level = QR_H; qr_capacity(ver, level) < st->chunk + QR_HEAD;
	    level--)
		;
	st->ver = ver;
	st->level = level;
	return 0;
}

/* Piece i of the stream, with its head, in b: QR_HEAD + chunk bytes. */
size_t
qr_piece(const struct qrstream *st, int i, unsigned char *b)
{
	size_t off = (size_t)i * st->chunk, n;

	n = off < st->len ? st->len - off : 0;
	if (n > st->chunk)
		n = st->chunk;
	b[0] = 1;
	b[1] = i;
	b[2] = st->nframes;
	b[3] = st->crc >> 24;
	b[4] = st->crc >> 16;
	b[5] = st->crc >> 8;
	b[6] = st->crc;
	if (n > 0)
		memcpy(b + QR_HEAD, st->data + off, n);
	return QR_HEAD + n;
}

int
qr_frame(const struct qrstream *st, int i, struct qrcode *q)
{
	unsigned char *b;
	size_t n;
	int r;

	if (i < 0 || i >= st->nframes)
		return -1;
	b = xmalloc(QR_HEAD + st->chunk);
	n = qr_piece(st, i, b);
	r = qr_encode(b, n, st->ver, st->level, q);
	free(b);
	return r;
}

void
qr_stream_free(struct qrstream *st)
{
	free(st->data);
	st->data = NULL;
}

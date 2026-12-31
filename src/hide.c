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
 * Private values.  This is the one place that knows them: it rewrites the
 * text of each source before the parser, a view or a snapshot sees it.
 */

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "hwtree.h"

#define HIDDEN	"(hidden)"

#define H_MAC		0x01	/* a MAC address */
#define H_IP		0x02	/* IPv4 and IPv6 addresses */
#define H_DUID		0x04	/* 0123456789abcdef.a */
#define H_SERIAL	0x08	/* naa.…, serial.…, t10.…, eui.…, uuid.… */

static const char *const serial_prefix[] = {
	"naa.", "serial.", "t10.", "eui.", "uuid.", NULL
};

static int
hexc(int c)
{
	return isxdigit((unsigned char)c);
}

static int
wordc(int c)
{
	return isalnum((unsigned char)c) || c == '_';
}

static size_t
match_mac(const char *s)
{
	int i;

	for (i = 0; i < 6; i++) {
		if (!hexc(s[i * 3]) || !hexc(s[i * 3 + 1]))
			return 0;
		if (i < 5 && s[i * 3 + 2] != ':')
			return 0;
	}
	if (hexc(s[17]) || s[17] == ':')
		return 0;
	return 17;
}

static size_t
match_duid(const char *s)
{
	int i;

	for (i = 0; i < 16; i++)
		if (!hexc(s[i]))
			return 0;
	if (s[16] != '.' || s[17] < 'a' || s[17] > 'p' || wordc(s[18]))
		return 0;
	return 16;	/* only the DUID; the letter stays */
}

static size_t
match_ipv4(const char *s)
{
	size_t i = 0;
	int part, digits, n;

	for (part = 0; part < 4; part++) {
		n = 0;
		for (digits = 0; isdigit((unsigned char)s[i]); digits++, i++)
			n = n * 10 + (s[i] - '0');
		if (digits == 0 || digits > 3 || n > 255)
			return 0;
		if (part < 3) {
			if (s[i] != '.')
				return 0;
			i++;
		}
	}
	if (isdigit((unsigned char)s[i]) ||
	    (s[i] == '.' && isdigit((unsigned char)s[i + 1])) || wordc(s[i]))
		return 0;
	return i;
}

static size_t
match_ipv6(const char *s)
{
	size_t i;
	int colons = 0, hex = 0, dbl = 0;

	for (i = 0; hexc(s[i]) || s[i] == ':'; i++) {
		if (s[i] == ':') {
			colons++;
			if (s[i + 1] == ':')
				dbl = 1;
		} else
			hex = 1;
	}
	if (s[i] == '%')	/* a scope: fe80::1%em0 */
		while (wordc(s[i]) || s[i] == '%')
			i++;
	if (wordc(s[i]) || s[i] == '.')
		return 0;
	if (!hex || !(colons == 7 || (dbl && colons >= 2)))
		return 0;
	return i;
}

static char *
hide_line(const char *line, int what)
{
	struct buf b = { 0 };
	const char *p = line;
	size_t n;
	int i, boundary;

	while (*p != '\0') {
		boundary = p == line || !(wordc(p[-1]) || p[-1] == ':' ||
		    p[-1] == '.');
		if (boundary) {
			if ((what & H_MAC) && (n = match_mac(p)) > 0) {
				buf_add(&b, HIDDEN);
				p += n;
				continue;
			}
			if ((what & H_DUID) && (n = match_duid(p)) > 0) {
				buf_add(&b, HIDDEN);
				p += n;
				continue;
			}
			if ((what & H_IP) && ((n = match_ipv4(p)) > 0 ||
			    (n = match_ipv6(p)) > 0)) {
				buf_add(&b, HIDDEN);
				p += n;
				continue;
			}
		}
		/* "serial 1234" in acpibat(4) and nvme(4) lines */
		if ((what & H_SERIAL) && p > line && p[-1] == ' ' &&
		    starts(p, "serial ") && p[7] != '\0' && p[7] != ' ' &&
		    !starts(p + 7, HIDDEN)) {
			buf_add(&b, "serial " HIDDEN);
			p += 7;
			while (*p != '\0' && *p != ' ' && *p != ',')
				p++;
			continue;
		}
		if ((what & H_SERIAL) && (p == line || p[-1] == ' ')) {
			for (i = 0; serial_prefix[i] != NULL; i++)
				if (starts(p, serial_prefix[i]) &&
				    p[strlen(serial_prefix[i])] != ' ' &&
				    p[strlen(serial_prefix[i])] != '\0')
					break;
			if (serial_prefix[i] != NULL) {
				buf_add(&b, serial_prefix[i]);
				buf_add(&b, HIDDEN);
				p += strlen(serial_prefix[i]);
				while (*p != '\0' && *p != ' ')
					p++;
				continue;
			}
		}
		buf_addn(&b, p, 1);
		p++;
	}
	return buf_take(&b);
}

/* hw.disknames=sd0:0123456789abcdef,sd1: becomes sd0:(hidden),sd1: */
static char *
hide_disknames(const char *v)
{
	struct buf b = { 0 };
	const char *p = v, *colon, *end;

	while (*p != '\0') {
		if ((end = strchr(p, ',')) == NULL)
			end = p + strlen(p);
		colon = memchr(p, ':', end - p);
		if (colon != NULL && colon + 1 < end) {
			buf_addn(&b, p, colon + 1 - p);
			buf_add(&b, HIDDEN);
		} else
			buf_addn(&b, p, end - p);
		if (*end == ',')
			buf_add(&b, ",");
		p = *end ? end + 1 : end;
	}
	return buf_take(&b);
}

static char *
hide_hw(const char *line)
{
	const char *eq = strchr(line, '=');
	char *v, *s;

	if (eq == NULL)
		return hide_line(line, H_MAC | H_DUID);
	if (starts(line, "hw.serialno=") || starts(line, "hw.uuid="))
		return eq[1] ? xasprintf("%.*s=%s", (int)(eq - line), line,
		    HIDDEN) : xstrdup(line);
	if (starts(line, "hw.disknames=")) {
		v = hide_disknames(eq + 1);
		s = xasprintf("hw.disknames=%s", v);
		free(v);
		return s;
	}
	return hide_line(line, H_MAC | H_DUID);
}

/* A position: the sensors described as latitude, longitude or altitude. */
static char *
hide_sensor(const char *line)
{
	const char *eq = strchr(line, '='), *d;

	if (eq != NULL && ((d = strstr(eq, " (Latitude)")) != NULL ||
	    (d = strstr(eq, " (Longitude)")) != NULL ||
	    (d = strstr(eq, " (Altitude)")) != NULL))
		return xasprintf("%.*s=%s%s", (int)(eq - line), line, HIDDEN, d);
	return hide_line(line, H_MAC);
}

/* The serial number is the 7th field of a usb line. */
static char *
hide_usb(const char *line)
{
	struct buf b = { 0 };
	const char *p = line, *tab;
	int field = 0;

	while (*p != '\0') {
		if ((tab = strchr(p, '\t')) == NULL)
			tab = p + strlen(p);
		if (field == 6 && tab > p)
			buf_add(&b, HIDDEN);
		else
			buf_addn(&b, p, tab - p);
		if (*tab == '\t')
			buf_add(&b, "\t");
		p = *tab ? tab + 1 : tab;
		field++;
	}
	return buf_take(&b);
}

/* An NFS mount names a server: device fields with "host:" go. */
static char *
hide_mount(const char *line)
{
	const char *tab = strchr(line, '\t'), *colon;

	colon = strchr(line, ':');
	if (tab != NULL && colon != NULL && colon < tab)
		return xasprintf("%s%s", HIDDEN, tab);
	return hide_line(line, H_MAC | H_IP | H_DUID);
}

/*
 * The path of the build line of a GENERIC kernel, which is the same on
 * every machine and gives the machine: ":/usr/src/sys/arch/amd64/compile/
 * GENERIC.MP".  Another path or kernel can name a person or a machine.
 */
static int
generic_path(const char *p)
{
	const char *k;
	size_t n;

	if (p == NULL || !starts(p, ":/usr/src/sys/arch/"))
		return 0;
	p += strlen(":/usr/src/sys/arch/");
	for (n = 0; islower((unsigned char)p[n]) || isdigit((unsigned char)p[n]);
	    n++)
		;
	if (n == 0 || !starts(p + n, "/compile/"))
		return 0;
	k = p + n + strlen("/compile/");
	return strcmp(k, "GENERIC") == 0 || strcmp(k, "GENERIC.MP") == 0;
}

char *
hide_text(enum src src, const char *text)
{
	struct lines l = { 0 };
	struct buf b = { 0 };
	size_t i;
	char *s;
	int after_header = 0;

	lines_split(&l, text);
	for (i = 0; i < l.n; i++) {
		const char *line = l.v[i];

		switch (src) {
		case SRC_DMESG_BOOT:
		case SRC_DMESG:
			if (after_header && (line[0] == ' ' || line[0] == '\t') &&
			    strchr(line, '@') != NULL) {
				size_t n = strspn(line, " \t");
				const char *path = strchr(line + n, ':');

				s = xasprintf("%.*s%s%s", (int)n, line, HIDDEN,
				    generic_path(path) ? path : "");
			} else
				s = hide_line(line, H_MAC | H_IP | H_DUID |
				    H_SERIAL);
			after_header = starts(line, "OpenBSD ");
			break;
		case SRC_HW:
			s = hide_hw(line);
			break;
		case SRC_SENSORS:
			s = hide_sensor(line);
			break;
		case SRC_USB:
			s = hide_usb(line);
			break;
		case SRC_MOUNTS:
			s = hide_mount(line);
			break;
		case SRC_DRIVERS:
			/* The text of the manuals: the same on every machine. */
		case SRC_INTR:
			/* Names of devices and counts. */
			s = xstrdup(line);
			break;
		default:
			s = hide_line(line, H_MAC | H_DUID);
			break;
		}
		buf_add(&b, s);
		buf_add(&b, "\n");
		free(s);
	}
	lines_free(&l);
	return buf_take(&b);
}

void
hide_snap(struct snap *s)
{
	int i;
	char *t;

	for (i = 0; i < NSRC; i++) {
		if (s->text[i] == NULL)
			continue;
		t = hide_text(i, s->text[i]);
		free(s->text[i]);
		s->text[i] = t;
	}
	s->private = 0;
}

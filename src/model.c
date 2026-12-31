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
 * The model: the device tree from the boot messages, with the facts of
 * the other sources joined to its nodes by name.
 */

#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "hwtree.h"

const char *const cls_name[NCLS] = {
	"bus", "cpu", "memory", "storage", "network", "usb", "graphics",
	"audio", "input", "serial", "firmware", "sensor", "other"
};

const char *const state_name[] = {
	"attached", "attached after boot", "detached", "no driver",
	"no attach line"
};

struct drivers {
	enum cls cls;
	const char *const *names;
};

static const char *const d_bus[] = {
	"mainbus", "pci", "ppb", "pchb", "pcib", "isa", "iic", "ichiic",
	"scsibus", "simplebus", "mpath", "pvbus", "virtio", "agp", "cardbus",
	"pcmcia", "gpio", "onewire", "isadma", "dwpcie", "pciecam", "bcmpcie",
	"acpipci", "amas", "piixpm", "amdpcib", "kate", "amdiic", "dwiic",
	"cbb", "puc", "ebus", "sbus", "uhidev", NULL
};
static const char *const d_cpu[] = { "cpu", NULL };
static const char *const d_memory[] = { "spdmem", NULL };
static const char *const d_storage[] = {
	"sd", "cd", "wd", "st", "ahci", "nvme", "pciide", "sdhc", "sdmmc",
	"mpii", "mfii", "mfi", "ami", "mpi", "siop", "umass", "vioblk",
	"vioscsi", "ahd", "ahc", "arc", "ciss", "jmb", "softraid", "wdc",
	"qle", "qla", "isp", "vscsi", "vnd", "rd", "dwmshc", "imxesdhc",
	"ufshci", "aplns", "sili", "mpath", NULL
};
static const char *const d_usb[] = {
	"xhci", "ehci", "ohci", "uhci", "dwctwo", "usb", "uhub", NULL
};
static const char *const d_graphics[] = {
	"inteldrm", "amdgpu", "radeondrm", "vga", "efifb", "drm", "wsdisplay",
	"simplefb", "rkdrm", "apldrm", "viogpu", "udl", "vgafb", NULL
};
static const char *const d_audio[] = {
	"azalia", "audio", "auich", "auvia", "eap", "envy", "cmpci", "uaudio",
	"midi", "umidi", "auglx", "autri", "clcs", "emu", NULL
};
static const char *const d_input[] = {
	"pckbc", "pckbd", "pms", "wskbd", "wsmouse", "ukbd", "ums", "uhid",
	"ucc", "ujoy", "ihidev", "imt", "ietp", "hidkbd", "wsmux", "ucycom",
	NULL
};
static const char *const d_serial[] = {
	"com", "ucom", "uftdi", "uplcom", "uslcom", "umodem", "uchcom", "umcs",
	"umct", "uark", "umsm", "ubsa", NULL
};
static const char *const d_firmware[] = {
	"bios", "acpi", "tpm", "efi", "ipmi", "smbios", NULL
};
static const char *const d_sensor[] = {
	"lm", "it", "nct", "km", "ksmn", "acpitz", "bcmtmon", "ugold", "uthum",
	"itherm", "acpibat", "acpiac", "lmtemp", "adt", "maxds", NULL
};

static const struct drivers drivers[] = {
	{ CL_SENSOR, d_sensor },	/* acpitz before the acpi prefix */
	{ CL_BUS, d_bus },
	{ CL_CPU, d_cpu },
	{ CL_MEMORY, d_memory },
	{ CL_STORAGE, d_storage },
	{ CL_USB, d_usb },
	{ CL_GRAPHICS, d_graphics },
	{ CL_AUDIO, d_audio },
	{ CL_INPUT, d_input },
	{ CL_SERIAL, d_serial },
	{ CL_FIRMWARE, d_firmware },
};

static int
in_list(const char *const *list, const char *s)
{
	for (; *list != NULL; list++)
		if (strcmp(*list, s) == 0)
			return 1;
	return 0;
}

static int
is_disk(const struct node *n)
{
	return n->driver != NULL && (strcmp(n->driver, "sd") == 0 ||
	    strcmp(n->driver, "cd") == 0 || strcmp(n->driver, "wd") == 0 ||
	    strcmp(n->driver, "vnd") == 0 || strcmp(n->driver, "rd") == 0);
}

struct node *
model_find(struct model *m, const char *name)
{
	size_t i;

	for (i = m->nnodes; i > 0; i--)
		if (m->nodes[i - 1]->name != NULL &&
		    strcmp(m->nodes[i - 1]->name, name) == 0)
			return m->nodes[i - 1];
	return NULL;
}

/* The value after "key " in s, as a number; -1 if absent. */
static int
loc_num(const char *s, const char *key)
{
	const char *p;
	size_t n = strlen(key);

	if (s == NULL)
		return -1;
	for (p = s; (p = strstr(p, key)) != NULL; p += n) {
		if ((p == s || p[-1] == ' ') && p[n] == ' ' &&
		    isdigit((unsigned char)p[n + 1]))
			return atoi(p + n + 1);
	}
	return -1;
}

static void
parse_hw(struct model *m, const char *text)
{
	struct lines l = { 0 };
	size_t i;

	lines_split(&l, text);
	for (i = 0; i < l.n; i++) {
		char *eq = strchr(l.v[i], '='), *k, *v;

		if (eq == NULL)
			continue;
		*eq = '\0';
		k = l.v[i];
		v = eq + 1;
#define S(name, field) if (strcmp(k, name) == 0) { free(m->field); \
	m->field = xstrdup(v); continue; }
#define I(name, field) if (strcmp(k, name) == 0) { m->field = atoi(v); \
	continue; }
#define Q(name, field) if (strcmp(k, name) == 0) { m->field = \
	strtoll(v, NULL, 10); continue; }
		S("hw.machine", machine);
		S("hw.model", hwmodel);
		S("hw.vendor", vendor);
		S("hw.product", product);
		S("hw.version", version);
		S("hw.serialno", serial);
		S("hw.uuid", uuid);
		S("hw.disknames", disknames);
		S("hw.ucomnames", ucomnames);
		S("hw.perfpolicy", perfpolicy);
		S("kern.ostype", ostype);
		S("kern.osrelease", osrelease);
		I("hw.ncpu", ncpu);
		I("hw.ncpufound", ncpufound);
		I("hw.ncpuonline", ncpuonline);
		I("hw.smt", smt);
		I("hw.cpuspeed", cpuspeed);
		Q("hw.physmem", physmem);
		Q("hw.usermem", usermem);
#undef S
#undef I
#undef Q
	}
	lines_free(&l);
}

/* hw.sensors.cpu0.temp0=57.00 degC (desc), OK, Tue Dec 29 10:11:11.003 */
static int
parse_sensor(struct sval *s, const char *line)
{
	const char *p, *dot, *eq, *v, *paren;
	size_t tlen;

	if (!starts(line, "hw.sensors."))
		return 0;
	p = line + strlen("hw.sensors.");
	if ((dot = strchr(p, '.')) == NULL || (eq = strchr(dot, '=')) == NULL)
		return 0;
	memset(s, 0, sizeof(*s));
	s->dev = xstrndup(p, dot - p);
	for (tlen = 0; dot + 1 + tlen < eq && !isdigit((unsigned char)
	    dot[1 + tlen]); tlen++)
		;
	s->type = xstrndup(dot + 1, tlen);
	s->index = atoi(dot + 1 + tlen);
	v = eq + 1;
	paren = strstr(v, " (");
	if (paren != NULL && strchr(paren, ')') != NULL) {
		const char *close = strchr(paren, ')');

		s->value = xstrndup(v, paren - v);
		s->desc = xstrndup(paren + 2, close - paren - 2);
		p = close + 1;
	} else {
		size_t n = strcspn(v, ",");

		s->value = xstrndup(v, n);
		p = v + n;
	}
	if (starts(p, ", ")) {
		p += 2;
		s->status = xstrndup(p, strcspn(p, ","));
	}
	if (isdigit((unsigned char)s->value[0]) || s->value[0] == '-') {
		s->num = strtod(s->value, NULL);
		s->has_num = 1;
	}
	return 1;
}

static void
parse_sensors(struct model *m, const char *text)
{
	struct lines l = { 0 };
	struct sval s;
	size_t i;

	lines_split(&l, text);
	m->sens = xcalloc(l.n, sizeof(*m->sens));
	for (i = 0; i < l.n; i++)
		if (parse_sensor(&s, l.v[i]))
			m->sens[m->nsens++] = s;
	lines_free(&l);
	for (i = 0; i < m->nsens; i++) {
		struct node *n = model_find(m, m->sens[i].dev);

		if (n != NULL) {
			n->sens = xreallocarray(n->sens, n->nsens + 1,
			    sizeof(*n->sens));
			n->sens[n->nsens++] = &m->sens[i];
		} else {
			m->loose = xreallocarray(m->loose, m->nloose + 1,
			    sizeof(*m->loose));
			m->loose[m->nloose++] = &m->sens[i];
		}
	}
}

/* name TAB media TAB status */
static void
parse_net(struct model *m, const char *text)
{
	struct lines l = { 0 };
	size_t i;

	lines_split(&l, text);
	for (i = 0; i < l.n; i++) {
		char *name = l.v[i], *media, *status;
		struct node *n;

		if ((media = strchr(name, '\t')) != NULL)
			*media++ = '\0';
		else
			media = name + strlen(name);	/* no media */
		if ((status = strchr(media, '\t')) != NULL)
			*status++ = '\0';
		if ((n = model_find(m, name)) != NULL && n->state != ST_NOLINE) {
			n->isif = 1;
			n->media = *media ? xstrdup(media) : NULL;
			n->status = status && *status ? xstrdup(status) : NULL;
		} else
			lines_add(&m->virt, xasprintf("%s%s%s%s%s", name,
			    *media ? "\t" : "", media, status && *status ?
			    "\t" : "", status ? status : ""));
	}
	lines_free(&l);
}

/* The disk of a partition device: /dev/sd1a is sd1. */
static struct node *
disk_of(struct model *m, const char *dev)
{
	char name[64];
	size_t n;

	if (starts(dev, "/dev/"))
		dev += 5;
	if (dev[0] == 'r' && dev[1] != 'd')
		dev++;		/* a raw device */
	n = strlen(dev);
	if (n < 3 || n >= sizeof(name) || dev[n - 1] < 'a' || dev[n - 1] > 'p')
		return NULL;
	memcpy(name, dev, n - 1);
	name[n - 1] = '\0';
	if (!dmesg_name(name, n - 1))
		return NULL;
	return model_find(m, name);
}

static void
parse_mounts(struct model *m, const char *text)
{
	struct lines l = { 0 };
	size_t i;

	lines_split(&l, text);
	for (i = 0; i < l.n; i++) {
		char *dev = l.v[i], *on, *type;
		struct node *n;

		if ((on = strchr(dev, '\t')) == NULL)
			continue;
		*on++ = '\0';
		if ((type = strchr(on, '\t')) != NULL)
			*type++ = '\0';
		if ((n = disk_of(m, dev)) == NULL)
			continue;
		lines_add(&n->mounts, xasprintf("%s on %s%s%s", dev, on,
		    type ? " type " : "", type ? type : ""));
		if (strcmp(on, "/") == 0)
			n->root = 1;
	}
	lines_free(&l);
}

static void
parse_pci(struct model *m, const char *text)
{
	struct lines l = { 0 };
	struct pcirow r;
	size_t i;

	lines_split(&l, text);
	m->pci = xcalloc(l.n, sizeof(*m->pci));
	for (i = 0; i < l.n; i++) {
		const char *link;

		memset(&r, 0, sizeof(r));
		if (sscanf(l.v[i], "%d %d:%d:%d vendor %x product %x class %x "
		    "subclass %x rev %x", &r.domain, &r.bus, &r.dev, &r.func,
		    &r.vendor, &r.product, &r.class, &r.subclass, &r.rev) != 9)
			continue;
		if ((link = strstr(l.v[i], " link ")) != NULL)
			sscanf(link, " link gen%d x%d max gen%d x%d", &r.gen,
			    &r.width, &r.maxgen, &r.maxwidth);
		m->pci[m->npci++] = r;
	}
	lines_free(&l);
}

static char *
field(char **p)
{
	char *s = *p, *tab;

	if (s == NULL)
		return xstrdup("");
	if ((tab = strchr(s, '\t')) != NULL) {
		*tab = '\0';
		*p = tab + 1;
	} else
		*p = NULL;
	return xstrdup(s);
}

/* ctrl addr vendor:product speed power port serial drivers vendor product */
/* driver<TAB>page<TAB>line, from the section 4 manuals. */
static void
parse_drivers(struct model *m, const char *text)
{
	struct lines l = { 0 };
	size_t i;

	lines_split(&l, text);
	m->drv = xcalloc(l.n, sizeof(*m->drv));
	for (i = 0; i < l.n; i++) {
		char *a = l.v[i], *b, *c;

		if ((b = strchr(a, '\t')) == NULL || (c = strchr(b + 1, '\t')) == NULL)
			continue;
		*b++ = '\0';
		*c++ = '\0';
		m->drv[m->ndrv].driver = xstrdup(a);
		m->drv[m->ndrv].page = xstrdup(b);
		m->drv[m->ndrv].desc = xstrdup(c);
		m->ndrv++;
	}
	lines_free(&l);
}

const struct mdrv *
model_manual(const struct model *m, const char *driver)
{
	size_t i;

	if (driver == NULL)
		return NULL;
	for (i = 0; i < m->ndrv; i++)
		if (strcmp(m->drv[i].driver, driver) == 0)
			return &m->drv[i];
	return NULL;
}

static void
parse_usb(struct model *m, const char *text)
{
	struct lines l = { 0 };
	size_t i;

	lines_split(&l, text);
	m->usb = xcalloc(l.n, sizeof(*m->usb));
	for (i = 0; i < l.n; i++) {
		struct usbrow *u = &m->usb[m->nusb];
		char *p = l.v[i], *s;

		u->ctrl = field(&p);
		s = field(&p);
		u->addr = atoi(s);
		free(s);
		s = field(&p);
		if (sscanf(s, "%x:%x", &u->vendor, &u->product) != 2) {
			free(s);
			free(u->ctrl);
			memset(u, 0, sizeof(*u));
			continue;
		}
		free(s);
		u->speed = field(&p);
		s = field(&p);
		u->power = atoi(s);
		free(s);
		s = field(&p);
		u->port = atoi(s);
		free(s);
		u->serial = field(&p);
		u->drivers = field(&p);
		u->vstr = field(&p);
		u->pstr = field(&p);
		m->nusb++;
	}
	lines_free(&l);
}

static void
join_usb(struct model *m)
{
	size_t i;

	for (i = 0; i < m->nusb; i++) {
		char *list = xstrdup(m->usb[i].drivers), *p = list, *name;
		struct node *n;

		while ((name = strsep(&p, ",")) != NULL)
			if (*name && (n = model_find(m, name)) != NULL &&
			    n->usb == NULL)
				n->usb = &m->usb[i];
		free(list);
	}
}

/*
 * PCI functions are found by bus, device and function.  The bus of a
 * device is the bus of its pciN parent.  Each row is used once, in the
 * order of the domains, so a second domain with the same numbers still
 * finds its own rows.
 */
static void
join_pci(struct model *m)
{
	size_t i, j;

	for (i = 0; i < m->nnodes; i++) {
		struct node *n = m->nodes[i];

		if (n->driver != NULL && strcmp(n->driver, "pci") == 0)
			n->pcibus = loc_num(n->loc, "bus");
	}
	for (i = 0; i < m->nnodes; i++) {
		struct node *n = m->nodes[i];
		int dev, func;

		if (n->parent == NULL || n->parent->pcibus < 0)
			continue;
		dev = loc_num(n->loc, "dev");
		func = loc_num(n->loc, "function");
		if (dev < 0 || func < 0)
			continue;
		for (j = 0; j < m->npci; j++) {
			struct pcirow *r = &m->pci[j];

			if (!r->used && r->bus == n->parent->pcibus &&
			    r->dev == dev && r->func == func) {
				r->used = 1;
				n->pci = r;
				n->domain = r->domain;
				break;
			}
		}
	}
}

/* <ATA, EXAMPLE SSD 480G, EX01> is EXAMPLE SSD 480G; <EXAMPLE, Stick, 1.00> EXAMPLE Stick */
static char *
disk_model(const char *detail)
{
	const char *lt, *gt, *c1, *c2;
	char *vendor, *product, *s;

	if (detail == NULL || (lt = strchr(detail, '<')) == NULL ||
	    (gt = strchr(lt, '>')) == NULL)
		return NULL;
	lt++;
	if ((c1 = memchr(lt, ',', gt - lt)) == NULL)
		return trim(xstrndup(lt, gt - lt));
	vendor = xstrndup(lt, c1 - lt);
	c1++;
	while (*c1 == ' ')
		c1++;
	c2 = memchr(c1, ',', gt - c1);
	product = xstrndup(c1, (c2 ? c2 : gt) - c1);
	trim(vendor);
	trim(product);
	if (*vendor == '\0' || strcasecmp(vendor, "ATA") == 0 ||
	    strcasecmp(vendor, "NVMe") == 0)
		s = xstrdup(product);
	else if (*product == '\0')
		s = xstrdup(vendor);
	else
		s = xasprintf("%s %s", vendor, product);
	free(vendor);
	free(product);
	return s;
}

/* sd0: 457862MB, 512 bytes/sector, 937703088 sectors */
static long long
disk_bytes(const struct node *n)
{
	size_t i;

	for (i = 0; i < n->more.n; i++) {
		const char *l = n->more.v[i], *p;
		long long sectors = -1, bps = 512, mb = -1;

		if ((p = strstr(l, " bytes/sector")) != NULL) {
			while (p > l && isdigit((unsigned char)p[-1]))
				p--;
			bps = strtoll(p, NULL, 10);
		}
		if ((p = strstr(l, " sectors")) != NULL && strstr(l, "MB") != NULL) {
			while (p > l && isdigit((unsigned char)p[-1]))
				p--;
			sectors = strtoll(p, NULL, 10);
		}
		if ((p = strstr(l, "MB")) != NULL) {
			while (p > l && isdigit((unsigned char)p[-1]))
				p--;
			mb = strtoll(p, NULL, 10);
		}
		if (sectors > 0 && bps > 0)
			return sectors * bps;
		if (mb > 0)
			return mb * 1024 * 1024;
	}
	return -1;
}

static void
disk_facts(struct model *m, struct node *n)
{
	struct node *bus = n->parent, *ctrl;
	char want[32];
	size_t i;

	n->model = disk_model(n->detail);
	n->bytes = disk_bytes(n);
	if (m->rootdev != NULL && strlen(m->rootdev) == strlen(n->name) + 1 &&
	    strncmp(m->rootdev, n->name, strlen(n->name)) == 0)
		n->root = 1;
	if (bus == NULL || bus->driver == NULL || strcmp(bus->driver,
	    "scsibus") != 0 || (ctrl = bus->parent) == NULL ||
	    ctrl->driver == NULL)
		return;
	if (strcmp(ctrl->driver, "ahci") == 0) {
		n->port = loc_num(n->loc, "targ");
		snprintf(want, sizeof(want), "port %d: ", n->port);
		for (i = 0; i < ctrl->more.n; i++)
			if (starts(ctrl->more.v[i], want)) {
				const char *s = ctrl->more.v[i] + strlen(want);
				const char *g = strstr(s, "Gb/s");

				n->link = g ? xasprintf("%.*s Gb/s",
				    (int)(g - s), s) : xstrdup(s);
				break;
			}
	}
}

static enum cls
classify(struct model *m, struct node *n)
{
	size_t i;

	(void)m;
	if (n->isif)
		return CL_NETWORK;
	if (n->driver != NULL) {
		if (strcmp(n->driver, "acpitz") == 0)
			return CL_SENSOR;
		for (i = 0; i < sizeof(drivers) / sizeof(drivers[0]); i++)
			if (in_list(drivers[i].names, n->driver))
				return drivers[i].cls;
		if (starts(n->driver, "acpi"))
			return CL_FIRMWARE;
	}
	if (n->pci != NULL) {
		switch (n->pci->class) {
		case 0x01:
			return CL_STORAGE;
		case 0x02:
			return CL_NETWORK;
		case 0x03:
			return CL_GRAPHICS;
		case 0x04:
			return CL_AUDIO;
		case 0x06:
			return CL_BUS;
		case 0x0c:
			if (n->pci->subclass == 0x03)
				return CL_USB;
			break;
		default:
			break;
		}
	}
	if (n->nsens > 0)
		return CL_SENSOR;
	return CL_OTHER;
}

static char	*cpu_summary(const struct node *);

/*
 * Without the hw values (a dmesg file), the boot messages give the
 * machine, the CPU, the number of CPUs and the product.  The product line
 * of bios0 holds the maker too, as hw.vendor and hw.product do together.
 */
static void
hw_from_dmesg(struct model *m, const struct snap *s)
{
	struct node *n;
	size_t i;

	if (m->machine == NULL &&
	    (m->machine = dmesg_machine(s->text[SRC_DMESG_BOOT])) == NULL)
		m->machine = dmesg_machine(s->text[SRC_DMESG]);
	if (m->hwmodel == NULL && (n = model_find(m, "cpu0")) != NULL)
		m->hwmodel = cpu_summary(n);
	if (m->ncpu == 0 && m->ncpufound == 0)
		for (i = 0; i < m->nnodes; i++)
			if (m->nodes[i]->name != NULL && m->nodes[i]->driver &&
			    strcmp(m->nodes[i]->driver, "cpu") == 0)
				m->ncpufound++;
	if (m->vendor != NULL || m->product != NULL)
		return;
	if ((n = model_find(m, "bios0")) != NULL)
		for (i = 0; i < n->more.n && m->product == NULL; i++)
			if (!starts(n->more.v[i], "vendor ") &&
			    strchr(n->more.v[i], ':') == NULL)
				m->product = xstrdup(n->more.v[i]);
	if (m->product == NULL && (n = model_find(m, "mainbus0")) != NULL &&
	    n->detail != NULL)
		m->product = xstrdup(n->detail);
}

/* Only the boot messages: a dmesg file, or a snapshot of one. */
int
model_bootonly(const struct model *m)
{
	return !m->have[SRC_HW] && !m->have[SRC_SENSORS] &&
	    !m->have[SRC_NET] && !m->have[SRC_MOUNTS] && !m->have[SRC_PCI] &&
	    !m->have[SRC_USB];
}

struct model *
model_build(const struct snap *s)
{
	struct model *m = xcalloc(1, sizeof(*m));
	size_t i;

	m->smt = -1;
	for (i = 0; i < NSRC; i++)
		m->have[i] = s->text[i] != NULL;
	dmesg_parse(m, s->text[SRC_DMESG_BOOT], s->text[SRC_DMESG]);
	if (s->text[SRC_HW])
		parse_hw(m, s->text[SRC_HW]);
	hw_from_dmesg(m, s);
	if (s->text[SRC_SENSORS])
		parse_sensors(m, s->text[SRC_SENSORS]);
	if (s->text[SRC_NET])
		parse_net(m, s->text[SRC_NET]);
	if (s->text[SRC_PCI])
		parse_pci(m, s->text[SRC_PCI]);
	if (s->text[SRC_USB])
		parse_usb(m, s->text[SRC_USB]);
	if (s->text[SRC_DRIVERS])
		parse_drivers(m, s->text[SRC_DRIVERS]);
	for (i = 0; i < m->nnodes; i++)
		if (is_disk(m->nodes[i]))
			disk_facts(m, m->nodes[i]);
	if (s->text[SRC_MOUNTS])
		parse_mounts(m, s->text[SRC_MOUNTS]);
	if (s->text[SRC_INTR])
		parse_intr(m, s->text[SRC_INTR]);
	join_pci(m);
	join_usb(m);
	for (i = 0; i < m->nnodes; i++) {
		struct node *n = m->nodes[i];

		if (n->parent && n->parent->driver &&
		    strcmp(n->parent->driver, "uhub") == 0)
			n->port = loc_num(n->loc, "port");
		n->cls = classify(m, n);
	}
	return m;
}

static void
sval_free(struct sval *s)
{
	free(s->dev);
	free(s->type);
	free(s->value);
	free(s->desc);
	free(s->status);
}

void
model_free(struct model *m)
{
	size_t i;

	if (m == NULL)
		return;
	for (i = 0; i < m->nnodes; i++) {
		struct node *n = m->nodes[i];

		free(n->name);
		free(n->driver);
		free(n->pname);
		free(n->loc);
		free(n->desc);
		free(n->post);
		free(n->detail);
		lines_free(&n->more);
		lines_free(&n->raw);
		free(n->model);
		lines_free(&n->mounts);
		free(n->link);
		free(n->media);
		free(n->status);
		free(n->sens);
		free(n);
	}
	free(m->nodes);
	lines_free(&m->others);
	lines_free(&m->virt);
	free(m->loose);
	for (i = 0; i < m->nsens; i++)
		sval_free(&m->sens[i]);
	free(m->sens);
	free(m->pci);
	for (i = 0; i < m->ndrv; i++) {
		free(m->drv[i].driver);
		free(m->drv[i].page);
		free(m->drv[i].desc);
	}
	free(m->drv);
	for (i = 0; i < m->nusb; i++) {
		free(m->usb[i].ctrl);
		free(m->usb[i].speed);
		free(m->usb[i].serial);
		free(m->usb[i].drivers);
		free(m->usb[i].vstr);
		free(m->usb[i].pstr);
	}
	free(m->usb);
	free(m->rootdev);
	free(m->swapdev);
	free(m->os);
	free(m->machine);
	free(m->hwmodel);
	free(m->vendor);
	free(m->product);
	free(m->version);
	free(m->serial);
	free(m->uuid);
	free(m->ostype);
	free(m->osrelease);
	free(m->perfpolicy);
	free(m->disknames);
	free(m->ucomnames);
	for (i = 0; i < m->nintr; i++)
		free(m->intr[i].name);
	free(m->intr);
	free(m);
}

const char *
node_label(const struct node *n)
{
	return n->name != NULL ? n->name : n->desc;
}

int
node_children(const struct node *n)
{
	const struct node *c;
	int k = 0;

	for (c = n->child; c != NULL; c = c->next)
		k++;
	return k;
}

/* Intel(R) Core(TM) i5-7500T CPU @ 2.70GHz is Intel Core i5-7500T @ 2.70GHz */
char *
cpu_model_clean(const char *s)
{
	static const char *const drop[] = { "(R)", "(r)", "(TM)", "(tm)", NULL };
	struct buf b = { 0 };
	char *t, *p;
	int i;

	t = xstrdup(s);
	for (i = 0; drop[i] != NULL; i++)
		while ((p = strstr(t, drop[i])) != NULL)
			memmove(p, p + strlen(drop[i]), strlen(p + strlen(drop[i])) + 1);
	if ((p = strstr(t, " CPU @")) != NULL)
		memmove(p, p + 4, strlen(p + 4) + 1);
	for (p = t; *p; p++) {
		if (*p == ' ' && (b.len == 0 || p[1] == ' ' || p[1] == '\0'))
			continue;
		buf_addn(&b, p, 1);
	}
	free(t);
	return buf_take(&b);
}

/*
 * 8GB DDR4 SDRAM PC4-21300 SO-DIMM is 8G DDR4-2666 SO-DIMM.  The PC number
 * is eight times the data rate, rounded, so 21300 is 2666 and not 2662.
 */
char *
memory_module(const char *detail)
{
	/* The standard data rates of DDR memory, in MT/s. */
	static const int rates[] = {
		200, 266, 333, 400, 533, 667, 800, 1066, 1333, 1600, 1866,
		2133, 2400, 2666, 2933, 3200, 3600, 4266, 4800, 5200, 5600,
		6000, 6400, 7200, 7500, 8533, 0
	};
	struct buf rest = { 0 }, b = { 0 };
	char *copy, *p, *tok, *size = NULL, *type = NULL;
	int speed = 0;

	if (detail == NULL)
		return NULL;
	copy = xstrdup(detail);
	p = copy;
	while ((tok = strsep(&p, " ")) != NULL) {
		size_t n = strlen(tok);

		if (n == 0 || strcmp(tok, "SDRAM") == 0)
			continue;
		if (size == NULL && n > 2 && isdigit((unsigned char)tok[0]) &&
		    (strcmp(tok + n - 2, "GB") == 0 ||
		    strcmp(tok + n - 2, "MB") == 0)) {
			tok[n - 1] = '\0';
			size = tok;
		} else if (type == NULL && (starts(tok, "DDR") ||
		    starts(tok, "LPDDR")))
			type = tok;
		else if (speed == 0 && starts(tok, "PC") &&
		    strchr(tok, '-') != NULL &&
		    isdigit((unsigned char)strchr(tok, '-')[1]))
			speed = atoi(strchr(tok, '-') + 1) / 8;
		else
			buf_printf(&rest, " %s", tok);
	}
	if (size != NULL)
		buf_add(&b, size);
	if (type != NULL)
		buf_printf(&b, "%s%s", b.len ? " " : "", type);
	if (type != NULL && speed > 0) {
		int i;

		for (i = 0; rates[i] != 0; i++)
			if (abs(rates[i] - speed) <= 8)
				speed = rates[i];
		buf_printf(&b, "-%d", speed);
	}
	if (rest.len)
		buf_add(&b, b.len ? rest.s : rest.s + 1);
	free(rest.s);
	free(copy);
	return buf_take(&b);
}

static const char *
more_line(const struct node *n, const char *prefix)
{
	size_t i;

	for (i = 0; i < n->more.n; i++)
		if (starts(n->more.v[i], prefix))
			return n->more.v[i];
	return NULL;
}

static int
locator_word(const char *s)
{
	static const char *const words[] = {
		"dev ", "bus ", "port ", "configuration ", "targ ", "addr ",
		"channel ", "mux ", "portno ", "slot ", "irq ", "function ",
		"iomem ", "apid ", "mpidr ", "console", "(", NULL
	};
	int i;

	for (i = 0; words[i] != NULL; i++)
		if (starts(s, words[i]))
			return 1;
	return 0;
}

/* The words of a locator in full: "dev" is "device". */
static const char *
locator_name(const char *w)
{
	static const char *const names[][2] = {
		{ "dev", "device" }, { "targ", "target" }, { "lun", "LUN" },
		{ "addr", "address" }, { "irq", "IRQ" }, { "drq", "DRQ" },
		{ "portno", "port" }, { "iomem", "memory" }, { "apid", "APIC ID" },
		{ "mpidr", "MPIDR" }, { NULL, NULL }
	};
	int i;

	for (i = 0; names[i][0] != NULL; i++)
		if (strcmp(w, names[i][0]) == 0)
			return names[i][1];
	return w;
}

/*
 * Where a device is, in words: "Attached to pci1: device 0, function 0"
 * for "igc0 at pci1 dev 0 function 0".  A locator is pairs of a word and
 * a value; one that is not stays as the kernel gave it.  NULL if the
 * attach line names no parent.
 */
char *
node_place(const struct node *n)
{
	struct buf b = { 0 };
	char *copy, *w[16], *p, *save = NULL;
	int nw = 0, i, pairs = 1;

	if (n->pname == NULL)
		return NULL;
	if (strcmp(n->pname, "root") == 0)
		return xstrdup("The root of the tree");
	buf_printf(&b, "%s %s", n->state == ST_NODRIVER ? "Found on" :
	    "Attached to", n->pname);
	/* "PCI0" or the text of a TPM is a name, not a place. */
	if (n->loc == NULL || !locator_word(n->loc))
		return buf_take(&b);
	if (strcmp(n->loc, "(kbd slot)") == 0 || strcmp(n->loc, "(aux slot)") == 0) {
		buf_printf(&b, ": the %s slot", n->loc[1] == 'k' ? "keyboard" :
		    "auxiliary");
		return buf_take(&b);
	}
	copy = xstrdup(n->loc);
	for (p = strtok_r(copy, " ", &save); p != NULL && nw < 16;
	    p = strtok_r(NULL, " ", &save))
		w[nw++] = p;
	if (p != NULL || nw % 2 != 0)
		pairs = 0;
	for (i = 0; pairs && i < nw; i += 2)
		for (p = w[i]; *p; p++)
			if (!islower((unsigned char)*p))
				pairs = 0;
	if (!pairs)
		buf_printf(&b, ": %s", n->loc);
	else
		for (i = 0; i < nw; i += 2)
			buf_printf(&b, "%s%s %s", i == 0 ? ": " : ", ",
			    locator_name(w[i]), w[i + 1]);
	free(copy);
	return buf_take(&b);
}

/* "1 queue, address (hidden), mtu 1500" without its address part. */
static char *
no_address(const char *s)
{
	const char *a = strstr(s, ", address ");
	const char *e;

	if (a == NULL)
		return xstrdup(s);
	e = strchr(a + 2, ',');
	return xasprintf("%.*s%s", (int)(a - s), s, e ? e : "");
}

/* The CPU model from "cpu0: Intel(R) Core(TM) ..., 2793.50 MHz, ...". */
static char *
cpu_summary(const struct node *n)
{
	size_t i;

	for (i = 0; i < n->more.n; i++) {
		const char *l = n->more.v[i];

		if (strstr(l, " MHz") != NULL && strchr(l, ',') != NULL &&
		    !starts(l, "Enhanced") && !starts(l, "apic")) {
			char *t = xstrndup(l, strcspn(l, ",")), *c;

			c = cpu_model_clean(t);
			free(t);
			return c;
		}
	}
	if (n->detail != NULL && !starts(n->detail, "apid"))
		return xstrdup(n->detail);
	return NULL;
}

/* bios0: vendor EXAMPLE version "EX01A" date 01/01/2016 */
static char *
bios_summary(const struct node *n)
{
	const char *v = more_line(n, "vendor "), *ver, *date;
	struct buf b = { 0 };

	if (n->detail != NULL && starts(n->detail, "SMBIOS rev. "))
		buf_printf(&b, "SMBIOS %.*s", (int)strcspn(n->detail + 12, " "),
		    n->detail + 12);
	if (v != NULL) {
		ver = strstr(v, " version ");
		date = strstr(v, " date ");
		buf_add(&b, b.len ? ", " : "");
		buf_addn(&b, v + 7, ver ? (size_t)(ver - v - 7) :
		    strcspn(v + 7, " "));
		if (ver != NULL) {
			const char *q = ver + 9;
			size_t len = date ? (size_t)(date - q) : strlen(q);

			buf_add(&b, " ");
			for (; len > 0; q++, len--)
				if (*q != '"')
					buf_addn(&b, q, 1);
		}
		if (date != NULL)
			buf_printf(&b, " %s", date + 6);
	}
	return b.len ? buf_take(&b) : NULL;
}

/* tpm0 at acpi0 TPM_ 1.2 (TIS) addr 0xfed40000/0x5000, EXM EXTPM12 rev 0x1 */
static char *
tpm_summary(const struct node *n)
{
	const char *l = n->loc, *p, *c;
	char ver[16] = "";

	if (l == NULL)
		return n->detail ? xstrdup(n->detail) : NULL;
	for (p = l; *p; p++)
		if (isdigit((unsigned char)p[0]) && p[1] == '.' &&
		    isdigit((unsigned char)p[2])) {
			snprintf(ver, sizeof(ver), "%.3s", p);
			break;
		}
	if ((c = strrchr(l, ',')) != NULL) {
		const char *r = strstr(c, " rev ");

		c += 2;
		return xasprintf("TPM %s%s%.*s", ver, *ver ? ", " : "",
		    (int)(r ? r - c : (ptrdiff_t)strlen(c)), c);
	}
	return xasprintf("TPM %s", ver);
}

char *
node_summary(const struct model *m, const struct node *n)
{
	const char *d = n->driver ? n->driver : "";
	const char *codec;

	(void)m;
	if (n->state == ST_NOLINE)
		return xstrdup("(no attach line)");
	if (n->state == ST_NODRIVER)
		return xstrdup(n->desc ? n->desc : "");
	if (strcmp(d, "cpu") == 0)
		return cpu_summary(n);
	if (strcmp(d, "bios") == 0)
		return bios_summary(n);
	if (strcmp(d, "tpm") == 0)
		return tpm_summary(n);
	if (strcmp(d, "spdmem") == 0)
		return memory_module(n->detail);
	if (strcmp(d, "ucom") == 0)
		return NULL;
	if (is_disk(n))
		return n->model ? xstrdup(n->model) : NULL;
	if (strcmp(d, "azalia") == 0 &&
	    (codec = more_line(n, "codecs: ")) != NULL &&
	    (codec = strstr(codec, "using ")) != NULL)
		return xasprintf("%s, %s", n->desc ? n->desc : "audio",
		    codec + 6);
	if (n->cls == CL_BUS)
		return n->desc ? xstrdup(n->desc) : NULL;
	if (n->desc != NULL)
		return xstrdup(n->desc);
	if (n->detail != NULL && !starts(n->detail, "address "))
		return no_address(n->detail);
	if (n->loc != NULL && !locator_word(n->loc) &&
	    (n->cls == CL_FIRMWARE || n->cls == CL_OTHER))
		return xstrdup(n->loc);
	return NULL;
}

char *
fmt_temp(double c)
{
	return xasprintf("%.0f%s", c, G->deg);
}

char *
fmt_ghz(double hz)
{
	if (hz >= 1e9)
		return xasprintf("%.2f GHz", hz / 1e9);
	return xasprintf("%.0f MHz", hz / 1e6);
}

int
node_temp(const struct node *n, double *c)
{
	size_t i;

	for (i = 0; i < n->nsens; i++)
		if (strcmp(n->sens[i]->type, "temp") == 0 && n->sens[i]->has_num) {
			*c = n->sens[i]->num;
			return 1;
		}
	return 0;
}

int
node_freq(const struct node *n, double *hz)
{
	size_t i;

	for (i = 0; i < n->nsens; i++)
		if (strcmp(n->sens[i]->type, "frequency") == 0 &&
		    n->sens[i]->has_num) {
			*hz = n->sens[i]->num;
			return 1;
		}
	return 0;
}

static void
fact(struct buf *b, const char *s)
{
	if (s == NULL || *s == '\0')
		return;
	if (b->len)
		buf_add(b, "  ");
	buf_add(b, s);
}

char *
node_facts(const struct model *m, const struct node *n)
{
	struct buf b = { 0 };
	char *s;
	double v;

	(void)m;
	if (n->port >= 0) {
		s = xasprintf("port %d", n->port);
		fact(&b, s);
		free(s);
	}
	if (n->bytes >= 0) {
		s = fmt_size(n->bytes);
		fact(&b, s);
		free(s);
	}
	fact(&b, n->link);
	if (n->root)
		fact(&b, "root");
	else if (n->mounts.n > 0)
		fact(&b, "in use");
	if (n->isif) {
		if (n->media != NULL && strcmp(n->media, "none") != 0)
			fact(&b, n->media);
		fact(&b, n->status);
	}
	if (node_temp(n, &v)) {
		s = fmt_temp(v);
		fact(&b, s);
		free(s);
	}
	if (node_freq(n, &v)) {
		s = fmt_ghz(v);
		fact(&b, s);
		free(s);
	}
	if (n->driver != NULL && strcmp(n->driver, "ucom") == 0) {
		s = xasprintf("/dev/cuaU%d", n->unit);
		fact(&b, s);
		free(s);
	}
	/* Only the top device of a part that came or went says so. */
	if ((n->state == ST_LATE || n->state == ST_DETACHED) &&
	    (n->parent == NULL || n->parent->state != n->state))
		fact(&b, state_name[n->state]);
	if (n->isnew)
		fact(&b, "new");
	return b.len ? buf_take(&b) : NULL;
}

/* The memory in modules when spdmem saw them, else what the kernel has. */
long long
model_memory(const struct model *m, int *modules)
{
	long long sum = 0;
	size_t i;

	for (i = 0; i < m->nnodes; i++) {
		const struct node *n = m->nodes[i];
		long long v;
		char *end;

		if (n->driver == NULL || strcmp(n->driver, "spdmem") != 0 ||
		    n->detail == NULL || n->state == ST_DETACHED)
			continue;
		v = strtoll(n->detail, &end, 10);
		if (starts(end, "GB"))
			sum += v << 30;
		else if (starts(end, "MB"))
			sum += v << 20;
	}
	*modules = sum > 0;
	if (sum > 0)
		return sum;
	if (m->physmem > 0)
		return m->physmem;
	return m->realmem > 0 ? m->realmem : -1;
}

static char *
cpu_short(const char *model)
{
	static const char *const prefix[] = { "Intel ", "Core ", "AMD ", NULL };
	char *c = cpu_model_clean(model), *p;
	int i, again = 1;

	if ((p = strstr(c, " @ ")) != NULL)
		*p = '\0';
	while (again) {
		again = 0;
		for (i = 0; prefix[i] != NULL; i++)
			if (starts(c, prefix[i]) && strlen(c) > strlen(prefix[i])) {
				memmove(c, c + strlen(prefix[i]),
				    strlen(c + strlen(prefix[i])) + 1);
				again = 1;
			}
	}
	if ((p = strstr(c, " Processor")) != NULL)
		*p = '\0';
	/* 12th Gen Intel Core i7-1260P */
	if (isdigit((unsigned char)c[0]) && (p = strstr(c, " Gen ")) != NULL &&
	    p - c <= 4) {
		char *rest = cpu_short(p + 5);

		free(c);
		return rest;
	}
	return c;
}

/* EXAMPLE SFF-1 · i5-7500T · 4 CPUs · 16G · OpenBSD 8.0 amd64 */
char *
model_header(const struct model *m)
{
	struct buf b = { 0 };
	char *s;
	long long mem;
	int modules, ncpu;

#define PART(x) do { if (b.len) buf_printf(&b, " %s ", G->dot); \
	buf_add(&b, (x)); } while (0)
	if (m->vendor != NULL || m->product != NULL) {
		s = xasprintf("%s%s%s", m->vendor ? m->vendor : "",
		    m->vendor && m->product ? " " : "",
		    m->product ? m->product : "");
		PART(s);
		free(s);
	}
	if (m->hwmodel != NULL) {
		s = cpu_short(m->hwmodel);
		PART(s);
		free(s);
	}
	ncpu = m->ncpufound > 0 ? m->ncpufound : m->ncpu;
	if (ncpu > 0) {
		s = xasprintf("%d CPU%s", ncpu, ncpu == 1 ? "" : "s");
		PART(s);
		free(s);
	}
	if ((mem = model_memory(m, &modules)) > 0) {
		s = fmt_size(mem);
		PART(s);
		free(s);
	}
	if (m->ostype != NULL && m->osrelease != NULL)
		s = xasprintf("%s %s%s%s", m->ostype, m->osrelease,
		    m->machine ? " " : "", m->machine ? m->machine : "");
	else if (m->os != NULL)
		s = xasprintf("%s%s%s", m->os, m->machine ? " " : "",
		    m->machine ? m->machine : "");
	else
		s = NULL;
	if (s != NULL) {
		PART(s);
		free(s);
	}
	if (model_bootonly(m))
		PART("dmesg only");
#undef PART
	return buf_take(&b);
}

const char *
speed_name(const char *s)
{
	if (strcmp(s, "low") == 0)
		return "1.5 Mb/s";
	if (strcmp(s, "full") == 0)
		return "12 Mb/s";
	if (strcmp(s, "high") == 0)
		return "480 Mb/s";
	if (strcmp(s, "super") == 0)
		return "5 Gb/s";
	return s;
}

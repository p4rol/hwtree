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
 * The live system.  Each source becomes text in the snapshot format; the
 * parser reads only that text, so a snapshot and a live run share it.
 * Nothing here writes to a device or changes a value.
 */

#include <sys/types.h>
#include <sys/ioctl.h>
#include <sys/time.h>
#include <sys/mount.h>
#include <sys/msgbuf.h>
#include <sys/pciio.h>
#include <sys/sensors.h>
#include <sys/socket.h>
#include <sys/sysctl.h>

#include <net/if.h>
#include <net/if_media.h>
#include <dev/usb/usb.h>

#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "hwtree.h"

#define DMESG_BOOT	"/var/run/dmesg.boot"

static char *
read_file(const char *path)
{
	struct buf b = { 0 };
	char chunk[8192];
	ssize_t n;
	int fd;

	if ((fd = open(path, O_RDONLY)) == -1)
		return NULL;
	while ((n = read(fd, chunk, sizeof(chunk))) > 0)
		buf_addn(&b, chunk, n);
	close(fd);
	if (n == -1) {
		free(b.s);
		return NULL;
	}
	return buf_take(&b);
}

/* The live message buffer, unwrapped as dmesg(8) prints it. */
static char *
src_dmesg(void)
{
	int mib[2] = { CTL_KERN, KERN_MSGBUFSIZE }, size;
	size_t len = sizeof(size);
	struct msgbuf *m;
	struct buf b = { 0 };
	long i, n;
	int newl = 1, skip = 0;

	if (sysctl(mib, 2, &size, &len, NULL, 0) == -1 || size <= 0)
		return NULL;
	len = size + sizeof(struct msgbuf);
	m = xmalloc(len);
	mib[1] = KERN_MSGBUF;
	if (sysctl(mib, 2, m, &len, NULL, 0) == -1 || m->msg_magic != MSG_MAGIC ||
	    m->msg_bufs <= 0 || m->msg_bufs > size) {
		free(m);
		return NULL;
	}
	/* As dmesg(8): skip NULs and the "<6>" syslog priority of a line. */
	for (i = 0, n = m->msg_bufx; i < m->msg_bufs; i++, n++) {
		char ch;

		if (n >= m->msg_bufs)
			n = 0;
		if ((ch = m->msg_bufc[n]) == '\0')
			continue;
		if (skip) {
			if (ch == '>')
				newl = skip = 0;
			continue;
		}
		if (newl && ch == '<') {
			skip = 1;
			continue;
		}
		newl = ch == '\n';
		buf_addn(&b, &ch, 1);
	}
	free(m);
	return buf_take(&b);
}

static void
sysctl_str(struct buf *b, const char *name, int top, int id)
{
	int mib[2] = { top, id };
	char *v;
	size_t len = 0;

	if (sysctl(mib, 2, NULL, &len, NULL, 0) == -1 || len == 0)
		return;
	v = xmalloc(len + 1);
	if (sysctl(mib, 2, v, &len, NULL, 0) == -1) {
		free(v);
		return;
	}
	v[len] = '\0';
	buf_printf(b, "%s=%s\n", name, v);
	free(v);
}

static void
sysctl_int(struct buf *b, const char *name, int id)
{
	int mib[2] = { CTL_HW, id }, v;
	size_t len = sizeof(v);

	if (sysctl(mib, 2, &v, &len, NULL, 0) == 0)
		buf_printf(b, "%s=%d\n", name, v);
}

static void
sysctl_quad(struct buf *b, const char *name, int id)
{
	int mib[2] = { CTL_HW, id };
	int64_t v;
	size_t len = sizeof(v);

	if (sysctl(mib, 2, &v, &len, NULL, 0) == 0)
		buf_printf(b, "%s=%lld\n", name, (long long)v);
}

static char *
src_hw(void)
{
	struct buf b = { 0 };

	sysctl_str(&b, "hw.machine", CTL_HW, HW_MACHINE);
	sysctl_str(&b, "hw.model", CTL_HW, HW_MODEL);
	sysctl_int(&b, "hw.ncpu", HW_NCPU);
	sysctl_int(&b, "hw.ncpufound", HW_NCPUFOUND);
	sysctl_int(&b, "hw.ncpuonline", HW_NCPUONLINE);
	sysctl_int(&b, "hw.smt", HW_SMT);
	sysctl_int(&b, "hw.cpuspeed", HW_CPUSPEED);
	sysctl_str(&b, "hw.perfpolicy", CTL_HW, HW_PERFPOLICY);
	sysctl_quad(&b, "hw.physmem", HW_PHYSMEM64);
	sysctl_quad(&b, "hw.usermem", HW_USERMEM64);
	sysctl_str(&b, "hw.vendor", CTL_HW, HW_VENDOR);
	sysctl_str(&b, "hw.product", CTL_HW, HW_PRODUCT);
	sysctl_str(&b, "hw.version", CTL_HW, HW_VERSION);
	sysctl_str(&b, "hw.serialno", CTL_HW, HW_SERIALNO);
	sysctl_str(&b, "hw.uuid", CTL_HW, HW_UUID);
	sysctl_str(&b, "hw.disknames", CTL_HW, HW_DISKNAMES);
	sysctl_str(&b, "hw.ucomnames", CTL_HW, HW_UCOMNAMES);
	sysctl_str(&b, "kern.ostype", CTL_KERN, KERN_OSTYPE);
	sysctl_str(&b, "kern.osrelease", CTL_KERN, KERN_OSRELEASE);
	return buf_take(&b);
}

static const char *const drive_s[] = {
	"unknown", "empty", "ready", "powering up", "online", "idle",
	"active", "rebuilding", "powering down", "failed", "degraded"
};

/* One sensor, as sysctl(8) prints it. */
static void
put_sensor(struct buf *b, const char *dev, const struct sensor *s)
{
	double v = s->value;

	buf_printf(b, "hw.sensors.%s.%s%d=", dev, sensor_type_s[s->type],
	    s->numt);
	if (s->flags & SENSOR_FUNKNOWN)
		buf_add(b, "unknown");
	else switch (s->type) {
	case SENSOR_TEMP:
		buf_printf(b, "%.2f degC", (v - 273150000) / 1000000.0);
		break;
	case SENSOR_FANRPM:
		buf_printf(b, "%lld RPM", (long long)s->value);
		break;
	case SENSOR_VOLTS_DC:
		buf_printf(b, "%.2f VDC", v / 1000000.0);
		break;
	case SENSOR_VOLTS_AC:
		buf_printf(b, "%.2f VAC", v / 1000000.0);
		break;
	case SENSOR_OHMS:
		buf_printf(b, "%lld ohm", (long long)s->value);
		break;
	case SENSOR_WATTS:
		buf_printf(b, "%.2f W", v / 1000000.0);
		break;
	case SENSOR_AMPS:
		buf_printf(b, "%.2f A", v / 1000000.0);
		break;
	case SENSOR_WATTHOUR:
		buf_printf(b, "%.2f Wh", v / 1000000.0);
		break;
	case SENSOR_AMPHOUR:
		buf_printf(b, "%.2f Ah", v / 1000000.0);
		break;
	case SENSOR_INDICATOR:
		buf_add(b, s->value ? "On" : "Off");
		break;
	case SENSOR_INTEGER:
		buf_printf(b, "%lld", (long long)s->value);
		break;
	case SENSOR_PERCENT:
		buf_printf(b, "%.2f%%", v / 1000.0);
		break;
	case SENSOR_LUX:
		buf_printf(b, "%.2f lx", v / 1000000.0);
		break;
	case SENSOR_DRIVE:
		if (s->value >= 0 && (size_t)s->value <
		    sizeof(drive_s) / sizeof(drive_s[0]))
			buf_add(b, drive_s[s->value]);
		else
			buf_printf(b, "%lld", (long long)s->value);
		break;
	case SENSOR_TIMEDELTA:
		buf_printf(b, "%.6f secs", v / 1000000000.0);
		break;
	case SENSOR_HUMIDITY:
		buf_printf(b, "%.2f%%", v / 1000.0);
		break;
	case SENSOR_FREQ:
		buf_printf(b, "%.2f Hz", v / 1000000.0);
		break;
	case SENSOR_ANGLE:
		buf_printf(b, "%3.4f degrees", v / 1000000.0);
		break;
	case SENSOR_DISTANCE:
		buf_printf(b, "%.3f m", v / 1000000.0);
		break;
	case SENSOR_PRESSURE:
		buf_printf(b, "%.2f Pa", v / 1000.0);
		break;
	case SENSOR_ACCEL:
		buf_printf(b, "%2.4f m/s^2", v / 1000000.0);
		break;
	case SENSOR_VELOCITY:
		buf_printf(b, "%4.3f m/s", v / 1000000.0);
		break;
	case SENSOR_ENERGY:
		buf_printf(b, "%.2f J", v / 1000000.0);
		break;
	default:
		buf_printf(b, "%lld", (long long)s->value);
		break;
	}
	if (s->desc[0] != '\0')
		buf_printf(b, " (%.*s)", (int)sizeof(s->desc), s->desc);
	switch (s->status) {
	case SENSOR_S_OK:
		buf_add(b, ", OK");
		break;
	case SENSOR_S_WARN:
		buf_add(b, ", WARNING");
		break;
	case SENSOR_S_CRIT:
		buf_add(b, ", CRITICAL");
		break;
	case SENSOR_S_UNKNOWN:
		buf_add(b, ", UNKNOWN");
		break;
	default:
		break;
	}
	if (s->tv.tv_sec != 0) {
		char ct[64];
		time_t t = s->tv.tv_sec;
		struct tm *tm = localtime(&t);

		if (tm != NULL &&
		    strftime(ct, sizeof(ct), "%a %b %e %H:%M:%S", tm) > 0)
			buf_printf(b, ", %s.%03ld", ct,
			    (long)s->tv.tv_usec / 1000);
	}
	buf_add(b, "\n");
}

static char *
src_sensors(void)
{
	int mib[5] = { CTL_HW, HW_SENSORS, 0, 0, 0 }, dev, type, n;
	struct sensordev sd;
	struct sensor w;
	struct buf b = { 0 };
	size_t len;

	for (dev = 0; dev < 1024; dev++) {
		mib[2] = dev;
		len = sizeof(sd);
		if (sysctl(mib, 3, &sd, &len, NULL, 0) == -1) {
			if (errno == ENXIO)
				continue;
			break;
		}
		for (type = 0; type < SENSOR_MAX_TYPES; type++) {
			mib[3] = type;
			for (n = 0; n < sd.maxnumt[type]; n++) {
				mib[4] = n;
				len = sizeof(w);
				if (sysctl(mib, 5, &w, &len, NULL, 0) == -1)
					continue;
				if (w.flags & SENSOR_FINVALID)
					continue;
				put_sensor(&b, sd.xname, &w);
			}
		}
	}
	return buf_take(&b);
}

static const struct ifmedia_description subtypes[] =
    IFM_SUBTYPE_DESCRIPTIONS;
static const struct ifmedia_description options[] =
    IFM_OPTION_DESCRIPTIONS;
static const struct ifmedia_status_description statuses[] =
    IFM_STATUS_DESCRIPTIONS;

/* The active media in words, as ifconfig(8) prints it in brackets. */
static void
put_media(struct buf *b, uint64_t m)
{
	const struct ifmedia_description *d;
	uint64_t seen = 0;

	for (d = subtypes; d->ifmt_string != NULL; d++)
		if (IFM_TYPE_MATCH(d->ifmt_word, m) &&
		    IFM_SUBTYPE(d->ifmt_word) == IFM_SUBTYPE(m)) {
			buf_add(b, d->ifmt_string);
			break;
		}
	for (d = options; d->ifmt_string != NULL; d++) {
		uint64_t o = IFM_OPTIONS(d->ifmt_word);

		if (o == 0 || (o != IFM_FDX && o != IFM_HDX) ||
		    !IFM_TYPE_MATCH(d->ifmt_word, m) ||
		    (IFM_OPTIONS(m) & o) != o || (seen & o))
			continue;
		seen |= o;
		buf_printf(b, " %s", d->ifmt_string);
	}
}

/* The media that the card can do, "," between them; none for none. */
static void
put_can(struct buf *b, int s, const char *name)
{
	struct ifmediareq ifmr;
	uint64_t *list;
	int i, n = 0;

	memset(&ifmr, 0, sizeof(ifmr));
	strlcpy(ifmr.ifm_name, name, sizeof(ifmr.ifm_name));
	if (ioctl(s, SIOCGIFMEDIA, &ifmr) == -1 || ifmr.ifm_count <= 0 ||
	    ifmr.ifm_count > 256)
		return;
	list = xreallocarray(NULL, ifmr.ifm_count, sizeof(*list));
	ifmr.ifm_ulist = list;
	if (ioctl(s, SIOCGIFMEDIA, &ifmr) == 0) {
		for (i = 0; i < ifmr.ifm_count; i++) {
			if (IFM_SUBTYPE(list[i]) == IFM_AUTO ||
			    IFM_SUBTYPE(list[i]) == IFM_NONE)
				continue;
			buf_add(b, n++ == 0 ? "\tcan " : ",");
			put_media(b, list[i]);
		}
	}
	free(list);
}

/*
 * The network interfaces: a line "uptime SECONDS", then a line for each
 * interface, with TAB between the fields:
 *
 *	name  media  status  up|down  in BYTES PACKETS ERRORS DROPS
 *	out BYTES PACKETS ERRORS DROPS  coll COLLISIONS  [can MEDIA,MEDIA]
 *
 * Media and status are empty if the interface has no media.  The counters
 * are those of netstat -i; "can" lists the media that the card can do.
 * Older snapshots have only the first three fields, and no uptime.
 */
static char *
src_net(void)
{
	struct ifaddrs *ifa, *i;
	struct buf b = { 0 };
	struct timespec ts;
	int s;

	if (getifaddrs(&ifa) == -1)
		return NULL;
	if (clock_gettime(CLOCK_BOOTTIME, &ts) == 0)
		buf_printf(&b, "uptime %lld.%03ld\n", (long long)ts.tv_sec,
		    ts.tv_nsec / 1000000);
	s = socket(AF_INET, SOCK_DGRAM, 0);
	for (i = ifa; i != NULL; i = i->ifa_next) {
		struct ifmediareq ifmr;
		const struct ifmedia_status_description *st;
		const struct if_data *d = i->ifa_data;
		int media;

		if (i->ifa_addr == NULL || i->ifa_addr->sa_family != AF_LINK)
			continue;
		buf_printf(&b, "%s\t", i->ifa_name);
		memset(&ifmr, 0, sizeof(ifmr));
		strlcpy(ifmr.ifm_name, i->ifa_name, sizeof(ifmr.ifm_name));
		media = s != -1 && ioctl(s, SIOCGIFMEDIA, &ifmr) == 0;
		if (media)
			put_media(&b, ifmr.ifm_active);
		buf_add(&b, "\t");
		for (st = statuses; media && st->ifms_valid != 0; st++)
			if (IFM_TYPE_MATCH(st->ifms_type, ifmr.ifm_active) &&
			    (ifmr.ifm_status & st->ifms_valid)) {
				buf_add(&b, IFM_STATUS_DESC(st, ifmr.ifm_status));
				break;
			}
		buf_add(&b, i->ifa_flags & IFF_UP ? "\tup" : "\tdown");
		if (d != NULL)
			buf_printf(&b, "\tin %llu %llu %llu %llu"
			    "\tout %llu %llu %llu %llu\tcoll %llu",
			    (unsigned long long)d->ifi_ibytes,
			    (unsigned long long)d->ifi_ipackets,
			    (unsigned long long)d->ifi_ierrors,
			    (unsigned long long)d->ifi_iqdrops,
			    (unsigned long long)d->ifi_obytes,
			    (unsigned long long)d->ifi_opackets,
			    (unsigned long long)d->ifi_oerrors,
			    (unsigned long long)d->ifi_oqdrops,
			    (unsigned long long)d->ifi_collisions);
		if (media)
			put_can(&b, s, i->ifa_name);
		buf_add(&b, "\n");
	}
	if (s != -1)
		close(s);
	freeifaddrs(ifa);
	return buf_take(&b);
}

static char *
src_mounts(void)
{
	struct statfs *f;
	struct buf b = { 0 };
	int n, i;

	if ((n = getfsstat(NULL, 0, MNT_NOWAIT)) <= 0)
		return NULL;
	f = xreallocarray(NULL, n, sizeof(*f));
	if ((n = getfsstat(f, n * sizeof(*f), MNT_NOWAIT)) == -1) {
		free(f);
		return NULL;
	}
	for (i = 0; i < n; i++)
		buf_printf(&b, "%s\t%s\t%s\n", f[i].f_mntfromname,
		    f[i].f_mntonname, f[i].f_fstypename);
	free(f);
	return buf_take(&b);
}

static uint32_t
pci_ioctl(int fd, unsigned long req, int bus, int dev, int func, int reg)
{
	struct pci_io io;

	memset(&io, 0, sizeof(io));
	io.pi_sel.pc_bus = bus;
	io.pi_sel.pc_dev = dev;
	io.pi_sel.pc_func = func;
	io.pi_reg = reg;
	io.pi_width = 4;
	if (ioctl(fd, req, &io) == -1)
		return 0xffffffff;
	return io.pi_data;
}

#define pci_read(fd, b, d, f, r)	pci_ioctl(fd, PCIOCREAD, b, d, f, r)
#define pci_mask(fd, b, d, f, r)	pci_ioctl(fd, PCIOCREADMASK, b, d, f, r)

/*
 * The base address registers: "bar 0x10 mem 0xa1200000 0x100000".  The
 * kernel keeps the size masks, so nothing is written to the device.
 */
static void
pci_bars(struct buf *b, int fd, int bus, int dev, int func, int last)
{
	int reg, at;

	for (reg = 0x10; reg <= last; reg += 4) {
		uint32_t v = pci_read(fd, bus, dev, func, reg);
		uint32_t mk = pci_mask(fd, bus, dev, func, reg);
		unsigned long long addr, size;
		const char *type;

		at = reg;
		if (v == 0xffffffff || mk == 0xffffffff || mk == 0)
			continue;
		if (v & 1) {
			addr = v & 0xfffffffc;
			size = mk & 0xfffffffc;
			type = "io";
		} else {
			addr = v & 0xfffffff0;
			size = mk & 0xfffffff0;
			type = (v & 0x8) ? "mem-pf" : "mem";
			if (((v >> 1) & 3) == 2 && reg + 4 <= last) {
				reg += 4;
				addr |= (unsigned long long)
				    pci_read(fd, bus, dev, func, reg) << 32;
				size |= (unsigned long long)
				    pci_mask(fd, bus, dev, func, reg) << 32;
			}
		}
		size &= -size;
		if (size == 0)
			continue;
		buf_printf(b, " bar 0x%02x %s 0x%llx 0x%llx", at, type, addr,
		    size);
	}
}

/*
 * The capabilities: the PCI Express link and its power saving (ASPM),
 * MSI, MSI-X, the power states, and the list of the IDs.  Only IDs leave
 * the extended capabilities: the serial number there is private.
 */
static void
pci_caps(struct buf *b, int fd, int bus, int dev, int func)
{
	struct buf ids = { 0 }, eids = { 0 };
	uint32_t status, c, lc, ls;
	int cap, n = 0, pcie = 0;

	status = pci_read(fd, bus, dev, func, 0x04) >> 16;
	cap = (status & 0x10) ?
	    (int)(pci_read(fd, bus, dev, func, 0x34) & 0xfc) : 0;
	while (cap != 0 && n++ < 48) {
		unsigned ctl;

		c = pci_read(fd, bus, dev, func, cap);
		if (c == 0xffffffff)
			break;
		ctl = c >> 16;
		buf_printf(&ids, "%s%02x", ids.len ? "," : "", c & 0xff);
		switch (c & 0xff) {
		case 0x01: {
			unsigned st = pci_read(fd, bus, dev, func, cap + 4) & 3;

			buf_printf(b, " power D%u can %s%sD3", st,
			    (ctl & 0x200) ? "D1," : "", (ctl & 0x400) ? "D2," : "");
			break;
		}
		case 0x05:
			buf_printf(b, " msi %u %u %s", 1u << ((ctl >> 1) & 7),
			    1u << ((ctl >> 4) & 7), (ctl & 1) ? "on" : "off");
			break;
		case 0x10:
			pcie = 1;
			lc = pci_read(fd, bus, dev, func, cap + 0x0c);
			ls = pci_read(fd, bus, dev, func, cap + 0x10);
			if (((lc >> 4) & 0x3f) != 0)
				buf_printf(b, " link gen%u x%u max gen%u x%u "
				    "aspm %u", (ls >> 16) & 0xf,
				    (ls >> 20) & 0x3f, lc & 0xf, (lc >> 4) & 0x3f,
				    ls & 3);
			break;
		case 0x11:
			buf_printf(b, " msix %u %s bar %u pba %u",
			    (ctl & 0x7ff) + 1, (ctl & 0x8000) ? "on" : "off",
			    pci_read(fd, bus, dev, func, cap + 4) & 7,
			    pci_read(fd, bus, dev, func, cap + 8) & 7);
			break;
		default:
			break;
		}
		cap = (c >> 8) & 0xfc;
	}
	if (pcie) {
		cap = 0x100;
		n = 0;
		while (cap >= 0x100 && n++ < 48) {
			c = pci_read(fd, bus, dev, func, cap);
			if (c == 0 || c == 0xffffffff)
				break;
			buf_printf(&eids, "%s%02x", eids.len ? "," : "",
			    c & 0xffff);
			cap = (c >> 20) & 0xffc;
		}
	}
	if (ids.len)
		buf_printf(b, " caps %s", ids.s);
	if (eids.len)
		buf_printf(b, " ecaps %s", eids.s);
	free(ids.s);
	free(eids.s);
}

/*
 * PCI configuration space, read-only, for each domain we may open: one
 * line for each function.
 */
static char *
src_pci(void)
{
	struct buf b = { 0 };
	char path[32];
	int dom, bus, dev, func, nfunc, fd, found = 0;

	for (dom = 0; dom < 16; dom++) {
		snprintf(path, sizeof(path), "/dev/pci%d", dom);
		if ((fd = open(path, O_RDONLY)) == -1)
			continue;
		found = 1;
		for (bus = 0; bus < 256; bus++)
		for (dev = 0; dev < 32; dev++) {
			nfunc = 1;
			for (func = 0; func < nfunc; func++) {
				uint32_t id, cl, hdr, cmd, intr;

				id = pci_read(fd, bus, dev, func, 0x00);
				if ((id & 0xffff) == 0xffff || id == 0)
					continue;
				hdr = pci_read(fd, bus, dev, func, 0x0c);
				if (func == 0 && ((hdr >> 16) & 0x80))
					nfunc = 8;
				cl = pci_read(fd, bus, dev, func, 0x08);
				buf_printf(&b, "%d %d:%d:%d vendor %04x product "
				    "%04x class %02x subclass %02x rev %02x",
				    dom, bus, dev, func, id & 0xffff, id >> 16,
				    cl >> 24, (cl >> 16) & 0xff, cl & 0xff);
				cmd = pci_read(fd, bus, dev, func, 0x04);
				intr = pci_read(fd, bus, dev, func, 0x3c);
				if (((intr >> 8) & 0xff) >= 1 &&
				    ((intr >> 8) & 0xff) <= 4)
					buf_printf(&b, " pin %c%s",
					    'A' + (int)((intr >> 8) & 0xff) - 1,
					    (cmd & 0x400) ? " off" : "");
				pci_caps(&b, fd, bus, dev, func);
				switch ((hdr >> 16) & 0x7f) {
				case 0:
					pci_bars(&b, fd, bus, dev, func, 0x24);
					break;
				case 1:
					pci_bars(&b, fd, bus, dev, func, 0x14);
					break;
				default:
					break;
				}
				buf_add(&b, "\n");
			}
		}
		close(fd);
	}
	if (!found) {
		free(b.s);
		return NULL;
	}
	return buf_take(&b);
}

static const char *
usb_speed(int s)
{
	switch (s) {
	case USB_SPEED_LOW:
		return "low";
	case USB_SPEED_FULL:
		return "full";
	case USB_SPEED_HIGH:
		return "high";
	case USB_SPEED_SUPER:
		return "super";
	default:
		return "unknown";
	}
}

static void
put_clean(struct buf *b, const char *s, size_t max)
{
	size_t i;

	for (i = 0; i < max && s[i] != '\0'; i++)
		buf_addn(b, (s[i] == '\t' || s[i] == '\n' ||
		    (unsigned char)s[i] < 0x20) ? " " : &s[i], 1);
}

static char *
src_usb(void)
{
	struct usb_device_info di;
	struct buf b = { 0 };
	char path[32];
	int c, a, fd, i, found = 0, first;

	for (c = 0; c < 32; c++) {
		snprintf(path, sizeof(path), "/dev/usb%d", c);
		if ((fd = open(path, O_RDONLY)) == -1)
			continue;
		found = 1;
		for (a = 1; a < USB_MAX_DEVICES; a++) {
			memset(&di, 0, sizeof(di));
			di.udi_addr = a;
			if (ioctl(fd, USB_DEVICEINFO, &di) == -1)
				continue;
			buf_printf(&b, "usb%d\t%d\t%04x:%04x\t%s\t%d\t%d\t", c, a,
			    di.udi_vendorNo, di.udi_productNo,
			    usb_speed(di.udi_speed), di.udi_power, di.udi_port);
			put_clean(&b, di.udi_serial, sizeof(di.udi_serial));
			buf_add(&b, "\t");
			for (i = 0, first = 1; i < USB_MAX_DEVNAMES; i++) {
				if (di.udi_devnames[i][0] == '\0')
					continue;
				if (!first)
					buf_add(&b, ",");
				put_clean(&b, di.udi_devnames[i],
				    USB_MAX_DEVNAMELEN);
				first = 0;
			}
			buf_add(&b, "\t");
			put_clean(&b, di.udi_vendor, sizeof(di.udi_vendor));
			buf_add(&b, "\t");
			put_clean(&b, di.udi_product, sizeof(di.udi_product));
			buf_add(&b, "\n");
		}
		close(fd);
	}
	if (!found) {
		free(b.s);
		return NULL;
	}
	return buf_take(&b);
}

/*
 * The interrupt counters of kern.intrcnt, as vmstat -i reads them: a line
 * "uptime SECONDS", then a line "irqVECTOR/NAME COUNT" for each counter.
 */
static char *
src_intr(void)
{
	struct buf b = { 0 };
	struct timespec ts;
	int mib[4] = { CTL_KERN, KERN_INTRCNT, KERN_INTRCNT_NUM, 0 };
	int n, i, vec;
	uint64_t cnt;
	char name[64];
	size_t len = sizeof(n);

	if (sysctl(mib, 3, &n, &len, NULL, 0) == -1 || n <= 0 ||
	    clock_gettime(CLOCK_BOOTTIME, &ts) == -1)
		return NULL;
	buf_printf(&b, "uptime %lld.%03ld\n", (long long)ts.tv_sec,
	    ts.tv_nsec / 1000000);
	for (i = 0; i < n; i++) {
		mib[3] = i;
		mib[2] = KERN_INTRCNT_NAME;
		len = sizeof(name) - 1;
		if (sysctl(mib, 4, name, &len, NULL, 0) == -1)
			continue;
		name[len] = '\0';
		if (name[0] == '\0' || strchr(name, ' ') != NULL)
			continue;
		mib[2] = KERN_INTRCNT_CNT;
		len = sizeof(cnt);
		if (sysctl(mib, 4, &cnt, &len, NULL, 0) == -1)
			continue;
		mib[2] = KERN_INTRCNT_VECTOR;
		len = sizeof(vec);
		if (sysctl(mib, 4, &vec, &len, NULL, 0) == -1)
			vec = -1;
		if (vec >= 0)
			buf_printf(&b, "irq%d/%s %llu\n", vec, name,
			    (unsigned long long)cnt);
		else
			buf_printf(&b, "%s %llu\n", name, (unsigned long long)cnt);
	}
	return buf_take(&b);
}

char *
live_source(enum src s)
{
	switch (s) {
	case SRC_DMESG_BOOT:
		return read_file(DMESG_BOOT);
	case SRC_DMESG:
		return src_dmesg();
	case SRC_HW:
		return src_hw();
	case SRC_SENSORS:
		return src_sensors();
	case SRC_NET:
		return src_net();
	case SRC_MOUNTS:
		return src_mounts();
	case SRC_PCI:
		return src_pci();
	case SRC_USB:
		return src_usb();
	case SRC_INTR:
		return src_intr();
	default:
		return NULL;
	}
}

void
live_read(struct snap *snap, const struct live *how)
{
	int i;

	for (i = 0; i < NSRC; i++) {
		if (i == SRC_PCI && !how->pci)
			continue;
		if (i == SRC_USB && !how->usb)
			continue;
		if (i == SRC_DMESG_BOOT && !how->boot)
			continue;
		free(snap->text[i]);
		snap->text[i] = live_source(i);
	}
	free(snap->text[SRC_DRIVERS]);
	snap->text[SRC_DRIVERS] = drivers_text(snap);
}

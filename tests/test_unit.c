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
 * Unit tests: the line shapes of the boot messages, the join of boot and
 * live messages, the private values and the small formatters.  Test MAC
 * addresses are made at run time, so that no file holds one.
 */

#include <err.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "hwtree.h"

static int checks, failures;

#define CHECK(c) check((c), #c, __FILE__, __LINE__)
#define EQ(a, b) eq((a), (b), #a, __FILE__, __LINE__)

static void
check(int ok, const char *what, const char *file, int line)
{
	checks++;
	if (!ok) {
		failures++;
		fprintf(stderr, "%s:%d: failed: %s\n", file, line, what);
	}
}

static void
eq(const char *got, const char *want, const char *what, const char *file,
    int line)
{
	checks++;
	if ((got == NULL) != (want == NULL) || (got && strcmp(got, want) != 0)) {
		failures++;
		fprintf(stderr, "%s:%d: %s\n  got:  %s\n  want: %s\n", file, line,
		    what, got ? got : "(null)", want ? want : "(null)");
	}
}

static struct model *
build(const char *boot, const char *live)
{
	struct snap s;

	memset(&s, 0, sizeof(s));
	s.text[SRC_DMESG_BOOT] = boot ? xstrdup(boot) : NULL;
	s.text[SRC_DMESG] = live ? xstrdup(live) : NULL;
	{
		struct model *m = model_build(&s);
		int i;

		for (i = 0; i < NSRC; i++)
			free(s.text[i]);
		return m;
	}
}

static char *
mac(int last)
{
	return xasprintf("%02x:%02x:%02x:%02x:%02x:%02x", 0, 0, 0x5e, 0, 0x53,
	    last);
}

static void
test_names(void)
{
	CHECK(dmesg_name("ahci0", 5));
	CHECK(dmesg_name("acpipwrres27", 12));
	CHECK(dmesg_name("mpi3mr0", 7));
	CHECK(!dmesg_name("acpi", 4));
	CHECK(!dmesg_name("0abc1", 5));
	CHECK(!dmesg_name("cpu0:", 5));
	CHECK(!dmesg_name("Intel0", 6));
}

static void
test_shapes(void)
{
	struct model *m;
	struct node *n;
	char *s;

	m = build(
	    "OpenBSD 8.0 (GENERIC.MP) #1: Mon Dec  7 14:23:53 MST 2026\n"
	    "    (hidden)\n"
	    "mainbus0 at root\n"
	    "pci0 at mainbus0 bus 0\n"
	    "ahci0 at pci0 dev 23 function 0 \"Intel 100 Series AHCI\" rev 0x31: msi, AHCI 1.3.1\n"
	    "ahci0: port 4: 6.0Gb/s\n"
	    "igc0 at pci0 dev 0 function 0 \"Intel I225-V\" rev 0x03, msix, 4 queues, address (hidden)\n"
	    "\"Intel 100 Series MEI\" rev 0x31 at pci0 dev 22 function 0 not configured\n"
	    "\"PNP0C0B\" at acpi0 not configured\n"
	    "acpi0 at mainbus0: ACPI 5.0\n"
	    "acpi at bios0 not configured\n"
	    "tpm0 at acpi0 TPM_ 1.2 (TIS) addr 0xfed40000/0x5000, EXM EXTPM12 rev 0x1\n"
	    "scsibus1 at ahci0: 32 targets\n"
	    "sd1 at scsibus1 targ 4 lun 0: <ATA, EXAMPLE SSD 240G, EX02> naa.(hidden)\n"
	    "sd1: 228936MB, 512 bytes/sector, 468862128 sectors, thin\n"
	    "xhci0 at mainbus0, xHCI 1.10\n"
	    "pppoe0: received unexpected PADO\n"
	    "root on sd1a ((hidden).a) swap on sd1b dump on sd1b\n"
	    "real mem = 17045651456 (16255MB)\n", NULL);
	EQ(m->os, "OpenBSD 8.0");
	CHECK(m->realmem == 17045651456LL);
	EQ(m->rootdev, "sd1a");
	EQ(m->swapdev, "sd1b");

	n = model_find(m, "ahci0");
	CHECK(n != NULL && n->parent == model_find(m, "pci0"));
	EQ(n->loc, "dev 23 function 0");
	EQ(n->desc, "Intel 100 Series AHCI");
	EQ(n->post, "rev 0x31");
	EQ(n->detail, "msi, AHCI 1.3.1");
	CHECK(n->more.n == 1 && strcmp(n->more.v[0], "port 4: 6.0Gb/s") == 0);

	/* No ": ": the detail comes after the first ", " of the post. */
	n = model_find(m, "igc0");
	EQ(n->post, "rev 0x03");
	EQ(n->detail, "msix, 4 queues, address (hidden)");
	s = node_summary(m, n);
	EQ(s, "Intel I225-V");
	free(s);

	/* acpi0 was named as a parent first, then attached: one node. */
	n = model_find(m, "acpi0");
	CHECK(n->state == ST_ATTACHED && n->parent == model_find(m, "mainbus0"));
	CHECK(n->child != NULL && n->child->state == ST_NODRIVER);
	EQ(n->child->desc, "PNP0C0B");

	/* Unquoted: a driver that is turned off. */
	n = model_find(m, "bios0");
	CHECK(n != NULL && n->state == ST_NOLINE);
	CHECK(n->child != NULL && n->child->state == ST_NODRIVER);
	EQ(n->child->desc, "acpi");

	n = model_find(m, "tpm0");
	s = node_summary(m, n);
	EQ(s, "TPM 1.2, EXM EXTPM12");
	free(s);

	n = model_find(m, "sd1");
	CHECK(n->bytes == 468862128LL * 512);
	EQ(n->model, "EXAMPLE SSD 240G");
	CHECK(n->root == 1);
	CHECK(n->port == 4);
	EQ(n->link, "6.0 Gb/s");

	n = model_find(m, "xhci0");
	CHECK(n != NULL && n->parent == model_find(m, "mainbus0"));
	EQ(n->detail, "xHCI 1.10");
	CHECK(m->others.n == 2 && strcmp(m->others.v[0],
	    "pppoe0: received unexpected PADO") == 0);
	model_free(m);
}

static const char boot_text[] =
    "OpenBSD 8.0 (GENERIC) #1: Mon Dec  7 14:23:53 MST 2026\n"
    "    (hidden)\n"
    "mainbus0 at root\n"
    "usb0 at mainbus0: USB revision 3.0\n"
    "uhub0 at usb0 configuration 1 interface 0 \"root hub\" rev 3.00/1.00 addr 1\n"
    "uftdi0 at uhub0 port 4 configuration 1 interface 0 \"FTDI UART\" rev 2.00/6.00 addr 2\n"
    "ucom0 at uftdi0 portno 1: usb0.0.00004.0\n";

static void
test_join(void)
{
	struct model *m;
	char *live;

	/* The live buffer: the boot part, then more. */
	live = xasprintf("%sucom0 detached\nuftdi0 detached\n"
	    "uftdi0 at uhub0 port 4 configuration 1 interface 0 \"FTDI UART\" rev 2.00/6.00 addr 2\n"
	    "umass0 at uhub0 port 2 configuration 1 interface 0 \"Stick\" rev 2.00/1.00 addr 3\n",
	    boot_text);
	m = build(boot_text, live);
	CHECK(m->late == 1 && m->wrapped == 0);
	CHECK(model_find(m, "uftdi0")->state == ST_LATE);
	CHECK(model_find(m, "ucom0")->state == ST_DETACHED);
	CHECK(model_find(m, "umass0")->state == ST_LATE);
	CHECK(model_find(m, "umass0")->parent == model_find(m, "uhub0"));
	model_free(m);
	free(live);

	/* Wrapped, but the end of the boot part is still there. */
	m = build(boot_text, "ion 0 \"root hub\" rev 3.00/1.00 addr 1\n"
	    "uftdi0 at uhub0 port 4 configuration 1 interface 0 \"FTDI UART\" rev 2.00/6.00 addr 2\n"
	    "ucom0 at uftdi0 portno 1: usb0.0.00004.0\n"
	    "umass0 at uhub0 port 2 configuration 1 interface 0 \"Stick\" rev 2.00/1.00 addr 3\n");
	CHECK(m->wrapped == 0 && m->late == 1);
	CHECK(model_find(m, "umass0")->state == ST_LATE);
	CHECK(model_find(m, "uftdi0")->state == ST_ATTACHED);
	model_free(m);

	/* Wrapped past the boot part: lines may be missing. */
	m = build(boot_text, "ached\n"
	    "umass0 at uhub0 port 2 configuration 1 interface 0 \"Stick\" rev 2.00/1.00 addr 3\n");
	CHECK(m->wrapped == 1);
	CHECK(model_find(m, "umass0")->state == ST_LATE);
	CHECK(model_find(m, "ached") == NULL);
	model_free(m);

	/* Two boots in dmesg.boot: only the last one counts. */
	live = xasprintf("OpenBSD 7.9 (GENERIC) #9: old\n    (hidden)\n"
	    "mainbus0 at root\noldbus0 at mainbus0\n%s", boot_text);
	m = build(live, NULL);
	CHECK(model_find(m, "oldbus0") == NULL);
	CHECK(model_find(m, "ucom0") != NULL);
	EQ(m->os, "OpenBSD 8.0");
	model_free(m);
	free(live);

	/* Only the live buffer, with no header: the cut first line goes. */
	m = build(NULL, "us0 at mainbus0\nmainbus0 at root\npci0 at mainbus0 bus 0\n");
	CHECK(m->wrapped == 1);
	CHECK(model_find(m, "pci0") != NULL);
	CHECK(model_find(m, "us0") == NULL);
	model_free(m);

	/* A device named before its parent's attach line. */
	m = build("foo0 at bar0\nbar0 at mainbus0\nmainbus0 at root\n", NULL);
	CHECK(model_find(m, "foo0")->parent == model_find(m, "bar0"));
	CHECK(model_find(m, "bar0")->parent == model_find(m, "mainbus0"));
	CHECK(model_find(m, "bar0")->state == ST_ATTACHED);
	model_free(m);
}

static void
hide_eq(enum src src, const char *in, const char *want, int line)
{
	char *got = hide_text(src, in);

	eq(got, want, in, __FILE__, line);
	free(got);
}

#define HIDE(src, in, want) hide_eq((src), (in), (want), __LINE__)

static void
test_hide(void)
{
	char *a = mac(1), *in, *want;

	in = xasprintf("em0 at pci0 dev 31 function 6 \"Intel I219-V\" rev 0x31: "
	    "msi, address %s\n", a);
	HIDE(SRC_DMESG, in, "em0 at pci0 dev 31 function 6 \"Intel I219-V\" rev "
	    "0x31: msi, address (hidden)\n");
	free(in);
	in = xasprintf("arp info overwritten for 10.1.2.3 by %s on vport0\n", a);
	HIDE(SRC_DMESG, in, "arp info overwritten for (hidden) by (hidden) on "
	    "vport0\n");
	free(in);
	HIDE(SRC_DMESG, "nd6: 2001:db8::1 and fe80::1%em0 duplicated\n",
	    "nd6: (hidden) and (hidden) duplicated\n");
	HIDE(SRC_DMESG, "root on sd1a (0123456789abcdef.a) swap on sd1b\n",
	    "root on sd1a ((hidden).a) swap on sd1b\n");
	HIDE(SRC_DMESG, "sd0 at scsibus1 targ 0 lun 0: <ATA, X, 1> naa.5000c500a1b2c3d4\n",
	    "sd0 at scsibus1 targ 0 lun 0: <ATA, X, 1> naa.(hidden)\n");
	HIDE(SRC_DMESG, "sd2 at scsibus4 targ 1 lun 0: <hp, v1, 0.00> removable "
	    "serial.03f0330700001234\n",
	    "sd2 at scsibus4 targ 1 lun 0: <hp, v1, 0.00> removable serial.(hidden)\n");
	HIDE(SRC_DMESG, "acpibat0 at acpi0: BAT0 model \"X1\" serial 1234 type LiP\n",
	    "acpibat0 at acpi0: BAT0 model \"X1\" serial (hidden) type LiP\n");
	HIDE(SRC_DMESG, "nvme0: SAMSUNG X, firmware 5M2Q, serial S4ABC123\n",
	    "nvme0: SAMSUNG X, firmware 5M2Q, serial (hidden)\n");
	/* The build line after the header names a user and a host. */
	HIDE(SRC_DMESG, "OpenBSD 8.0 (GENERIC.MP) #1: Mon Dec 7 2026\n"
	    "    someone@example.org:/usr/src/sys/arch/amd64/compile/GENERIC.MP\n",
	    "OpenBSD 8.0 (GENERIC.MP) #1: Mon Dec 7 2026\n"
	    "    (hidden):/usr/src/sys/arch/amd64/compile/GENERIC.MP\n");
	/* The path of another kernel can name a person or a machine. */
	HIDE(SRC_DMESG, "OpenBSD 8.0 (BOX) #1: Mon Dec 7 2026\n"
	    "    me@box:/home/me/src/sys/arch/amd64/compile/BOX\n",
	    "OpenBSD 8.0 (BOX) #1: Mon Dec 7 2026\n    (hidden)\n");
	HIDE(SRC_DMESG, "OpenBSD 8.0 (GENERIC) #1: Mon Dec 7 2026\n"
	    "    me@box:/usr/src/sys/arch/amd64/compile/GENERIC.MP/obj\n",
	    "OpenBSD 8.0 (GENERIC) #1: Mon Dec 7 2026\n    (hidden)\n");
	/* Not private: these stay. */
	HIDE(SRC_DMESG, "cpu0: mwait min=64, max=64, C-substates=0.2.1.2.4.1, IBE\n",
	    "cpu0: mwait min=64, max=64, C-substates=0.2.1.2.4.1, IBE\n");
	HIDE(SRC_DMESG, "ucom0 at uftdi0 portno 1: usb0.0.00004.0\n",
	    "ucom0 at uftdi0 portno 1: usb0.0.00004.0\n");
	HIDE(SRC_DMESG, "iwx0: hw rev 0x350, fw 77.f92b5fed.0, AHCI 1.3.1\n",
	    "iwx0: hw rev 0x350, fw 77.f92b5fed.0, AHCI 1.3.1\n");
	HIDE(SRC_DMESG, "state 0: 0x7f:1:2:0x00:0x0000000000000060\n",
	    "state 0: 0x7f:1:2:0x00:0x0000000000000060\n");
	HIDE(SRC_DMESG, "uhub0 at usb0 \"hub\" rev 3.00/1.00 addr 1\n",
	    "uhub0 at usb0 \"hub\" rev 3.00/1.00 addr 1\n");

	HIDE(SRC_HW, "hw.serialno=ABC123\nhw.uuid=7f000000-0000-0000-0000-000000000001\n"
	    "hw.model=Intel(R) Core(TM) i5\n",
	    "hw.serialno=(hidden)\nhw.uuid=(hidden)\nhw.model=Intel(R) Core(TM) i5\n");
	HIDE(SRC_HW, "hw.disknames=sd0:0123456789abcdef,cd0:,sd1:fedcba9876543210\n",
	    "hw.disknames=sd0:(hidden),cd0:,sd1:(hidden)\n");
	HIDE(SRC_SENSORS, "hw.sensors.nmea0.angle0=12.3456 degrees (Latitude), OK\n"
	    "hw.sensors.nmea0.distance0=100.000 m (Altitude), OK\n"
	    "hw.sensors.cpu0.temp0=57.00 degC\n",
	    "hw.sensors.nmea0.angle0=(hidden) (Latitude), OK\n"
	    "hw.sensors.nmea0.distance0=(hidden) (Altitude), OK\n"
	    "hw.sensors.cpu0.temp0=57.00 degC\n");
	HIDE(SRC_USB, "usb0\t2\t0403:6001\tfull\t90\t4\tA5ABCDEF\tuftdi0\tFTDI\tUART\n"
	    "usb0\t1\t8086:0000\tsuper\t0\t0\t\tuhub0\tIntel\thub\n",
	    "usb0\t2\t0403:6001\tfull\t90\t4\t(hidden)\tuftdi0\tFTDI\tUART\n"
	    "usb0\t1\t8086:0000\tsuper\t0\t0\t\tuhub0\tIntel\thub\n");
	HIDE(SRC_MOUNTS, "server.example:/export\t/mnt\tnfs\n/dev/sd0a\t/\tffs\n"
	    "0123456789abcdef.e\t/home\tffs\n",
	    "(hidden)\t/mnt\tnfs\n/dev/sd0a\t/\tffs\n(hidden).e\t/home\tffs\n");
	want = xstrdup("igc0\t1000baseT full-duplex\tactive\n");
	HIDE(SRC_NET, want, want);
	free(want);
	free(a);
}

static void
test_formats(void)
{
	char *s;

	glyphs_init(1);
	s = fmt_size(468862128LL * 512);
	EQ(s, "223.6G");
	free(s);
	s = fmt_size(32LL << 30);
	EQ(s, "32G");
	free(s);
	s = fmt_size(1056952320LL);
	EQ(s, "1008M");
	free(s);
	s = fmt_size(-1);
	EQ(s, "?");
	free(s);
	s = memory_module("16GB DDR4 SDRAM PC4-25600 SO-DIMM");
	EQ(s, "16G DDR4-3200 SO-DIMM");
	free(s);
	/* The PC number is rounded: 21300 / 8 is 2662, the rate is 2666. */
	s = memory_module("8GB DDR4 SDRAM PC4-21300 SO-DIMM");
	EQ(s, "8G DDR4-2666 SO-DIMM");
	free(s);
	s = memory_module("4GB DDR3 SDRAM PC3-10600");
	EQ(s, "4G DDR3-1333");
	free(s);
	s = memory_module("2GB DDR2 SDRAM PC2-6400");
	EQ(s, "2G DDR2-800");
	free(s);
	s = memory_module("8GB DDR3 SDRAM ECC PC3-12800 registered");
	EQ(s, "8G DDR3-1600 ECC registered");
	free(s);
	s = cpu_model_clean("Intel(R) Core(TM) i5-7500T CPU @ 2.70GHz");
	EQ(s, "Intel Core i5-7500T @ 2.70GHz");
	free(s);
	s = cpu_model_clean("AMD Ryzen 7 5800X 8-Core Processor   ");
	EQ(s, "AMD Ryzen 7 5800X 8-Core Processor");
	free(s);
	CHECK(u8width("├─ sd0 °C") == 9);
	s = u8cut("Intel 100 Series AHCI", 10, "…");
	EQ(s, "Intel 100…");
	free(s);
	s = u8cut("short", 10, "…");
	EQ(s, "short");
	free(s);
	/* The UTF-8 glyphs are ASCII but for lines and the dot (1.14.0). */
	s = fmt_temp(27.8);
	EQ(s, "28 degC");
	free(s);
	s = fmt_ghz(2.8e9);
	EQ(s, "2.80 GHz");
	free(s);
	s = fmt_ghz(8e8);
	EQ(s, "800 MHz");
	free(s);
	glyphs_init(0);
	s = fmt_temp(57);
	EQ(s, "57 degC");
	free(s);
}

static void
test_sources(void)
{
	struct snap s;
	struct model *m;
	struct node *n;

	memset(&s, 0, sizeof(s));
	s.text[SRC_DMESG_BOOT] = xstrdup(
	    "mainbus0 at root\npci0 at mainbus0 bus 0\n"
	    "ppb0 at pci0 dev 28 function 0 \"PCIE\" rev 0xf1: msi\n"
	    "pci1 at ppb0 bus 1\n"
	    "igc0 at pci1 dev 0 function 0 \"Intel I225-V\" rev 0x03, msix\n"
	    "cpu0 at mainbus0: apid 0 (boot processor)\n"
	    "cpu0: Intel(R) Core(TM) i5-7500T CPU @ 2.70GHz, 2793.50 MHz, 06-9e-09\n"
	    "spdmem0 at mainbus0 addr 0x50: 8GB DDR4 SDRAM PC4-21300 SO-DIMM\n");
	s.text[SRC_SENSORS] = xstrdup(
	    "hw.sensors.cpu0.temp0=57.00 degC\n"
	    "hw.sensors.cpu0.frequency0=2800000000.00 Hz\n"
	    "hw.sensors.nmea0.timedelta0=0.003471 secs (GPS autonomous), OK, Tue Dec 29 10:11:11.003\n"
	    "hw.sensors.nmea0.angle0=(hidden) (Latitude), OK\n");
	s.text[SRC_NET] = xstrdup("lo0\nigc0\t1000baseT full-duplex\tactive\n");
	s.text[SRC_PCI] = xstrdup("0 1:0:0 vendor 8086 product 15f3 class 02 "
	    "subclass 00 rev 03 link gen2 x1 max gen2 x1\n"
	    "0 0:28:0 vendor 8086 product a116 class 06 subclass 04 rev f1\n");
	s.text[SRC_HW] = xstrdup("hw.physmem=17045651456\nhw.ncpufound=4\n");
	m = model_build(&s);
	n = model_find(m, "cpu0");
	CHECK(n->nsens == 2);
	CHECK(m->nloose == 2);
	EQ(m->loose[0]->desc, "GPS autonomous");
	EQ(m->loose[0]->status, "OK");
	CHECK(m->loose[1]->has_num == 0);
	n = model_find(m, "igc0");
	CHECK(n->isif && n->cls == CL_NETWORK);
	EQ(n->media, "1000baseT full-duplex");
	EQ(n->status, "active");
	CHECK(n->pci != NULL && n->pci->product == 0x15f3 && n->pci->gen == 2);
	CHECK(model_find(m, "ppb0")->pci->product == 0xa116);
	CHECK(m->virt.n == 1 && strcmp(m->virt.v[0], "lo0") == 0);
	{
		int modules;

		CHECK(model_memory(m, &modules) == 8LL << 30 && modules);
	}
	model_free(m);
	snap_free(snap_copy(&s));
	for (int i = 0; i < NSRC; i++)
		free(s.text[i]);
}

/* The section 4 manuals: .Nm and .Nd, escapes, ranges, the source. */
static void
test_manual(void)
{
	struct lines names = { 0 };
	struct snap s;
	struct model *m;
	const struct mdrv *d;
	char *desc, *t;
	int units[] = { 3, 0, 1, 2, 5 };

	/* ASCII in every locale (1.14.0): tmux shows a dash as "_". */
	t = man_text("PC\\-ISA bridge \\(em \\fBbold\\fR\\&. 2\\(en4 \\(mu2");
	CHECK(strcmp(t, "PC-ISA bridge -- bold. 2-4 x2") == 0);
	free(t);
	CHECK(man_header(".Dd x\n.Dt USB 4\n.Os\n.Sh NAME\n.Nm usb ,\n"
	    ".Nm uhub\n.Nd introduction to Universal Serial Bus support\n"
	    ".Sh SYNOPSIS\n.Nm not\n", &names, &desc) == 0);
	CHECK(names.n == 2 && strcmp(names.v[0], "usb") == 0 &&
	    strcmp(names.v[1], "uhub") == 0);
	CHECK(strcmp(desc, "introduction to Universal Serial Bus support") == 0);
	free(desc);
	lines_free(&names);
	CHECK(man_header(".Sh NAME\n.Nm a\n.Sh SYNOPSIS\n.Nd late\n",
	    &names, &desc) == -1 && desc == NULL);
	lines_free(&names);

	/* Where a device is, in words. */
	{
		static const struct {
			const char *pname, *loc;
			enum state st;
			const char *want;
		} pl[] = {
			{ "bios0", NULL, ST_ATTACHED, "Attached to bios0" },
			{ "root", NULL, ST_ATTACHED, "The root of the tree" },
			{ "pci1", "dev 0 function 0", ST_ATTACHED,
			    "Attached to pci1: device 0, function 0" },
			{ "scsibus1", "targ 0 lun 0", ST_ATTACHED,
			    "Attached to scsibus1: target 0, LUN 0" },
			{ "iic0", "addr 0x50", ST_ATTACHED,
			    "Attached to iic0: address 0x50" },
			{ "isa0", "port 0x60/5 irq 1 irq 12", ST_ATTACHED,
			    "Attached to isa0: port 0x60/5, IRQ 1, IRQ 12" },
			{ "uftdi0", "portno 1", ST_ATTACHED,
			    "Attached to uftdi0: port 1" },
			{ "pckbc0", "(kbd slot)", ST_ATTACHED,
			    "Attached to pckbc0: the keyboard slot" },
			{ "acpi0", "PCI0", ST_ATTACHED, "Attached to acpi0" },
			{ "inteldrm0", "mux 1 extra", ST_ATTACHED,
			    "Attached to inteldrm0: mux 1 extra" },
			{ "acpi0", NULL, ST_NODRIVER, "Found on acpi0" },
		};
		struct node nd;
		size_t i;

		for (i = 0; i < sizeof(pl) / sizeof(pl[0]); i++) {
			memset(&nd, 0, sizeof(nd));
			nd.pname = (char *)(uintptr_t)pl[i].pname;
			nd.loc = (char *)(uintptr_t)pl[i].loc;
			nd.state = pl[i].st;
			t = node_place(&nd);
			CHECK(t != NULL && strcmp(t, pl[i].want) == 0);
			free(t);
		}
		memset(&nd, 0, sizeof(nd));
		CHECK(node_place(&nd) == NULL);
	}

	/* The text of a manual as man(1) prints it, for the screen. */
	{
		struct lines page = { 0 }, out = { 0 };

		lines_split(&page, "NAME\n     bse - Ethernet\n\nSEE ALSO\n"
		    "     arp(4), brgphy(4), hostname.if(5), arp(4),\n"
		    "     ifconfig(8) and (not) x( 4), 3com(4)\n\nHISTORY\n"
		    "     First in OpenBSD 7.1.\n\n");
		CHECK(man_heading("SEE ALSO") && man_heading("NAME") &&
		    !man_heading("     bse - Ethernet") && !man_heading("A") &&
		    !man_heading("") && !man_heading("Name"));
		man_section(&page, "HISTORY", &out);
		CHECK(out.n == 1 && strcmp(out.v[0], "     First in OpenBSD 7.1.")
		    == 0);
		lines_free(&out);
		man_section(&page, "FILES", &out);
		CHECK(out.n == 0);
		/* Each name once; "x( 4)" and "(not)" are not names. */
		man_links(&page, &out);
		CHECK(out.n == 5 && strcmp(out.v[0], "arp(4)") == 0 &&
		    strcmp(out.v[1], "brgphy(4)") == 0 &&
		    strcmp(out.v[2], "hostname.if(5)") == 0 &&
		    strcmp(out.v[3], "ifconfig(8)") == 0 &&
		    strcmp(out.v[4], "3com(4)") == 0);
		lines_free(&out);
		lines_free(&page);
		/* A line that ends in a name: no read past its end. */
		lines_split(&page, "SEE ALSO\n     sd(4)\n     wd\n");
		man_links(&page, &out);
		CHECK(out.n == 1 && strcmp(out.v[0], "sd(4)") == 0);
		lines_free(&out);
		lines_free(&page);
	}

	/* The overstrike of man(1): bold, underlined, both, and UTF-8. */
	{
		struct lines text = { 0 }, attr = { 0 };

		man_overstrike("N\bNA\bAM\bME\bE\n"
		    "     _\bf_\bi_\bl_\be or a\bal\bl_\bl\bl\n"
		    "     \xe2\x80\x9c\b\xe2\x80\x9cq\xe2\x80\x9d and _\b\xc3\xa9 \n"
		    "\n_\b_ x\b", &text, &attr);
		CHECK(text.n == 5 && attr.n == 5);
		EQ(text.v[0], "NAME");
		EQ(attr.v[0], "bbbb");
		EQ(text.v[1], "     file or all");
		EQ(attr.v[1], "     uuuu    bbB");
		/* A bold quote has 3 bytes; the blank at the end goes. */
		EQ(text.v[2], "     \xe2\x80\x9cq\xe2\x80\x9d and \xc3\xa9");
		EQ(attr.v[2], "     bbb         uu");
		EQ(text.v[3], "");
		/* "_\b_" is a bold "_"; a backspace at the end is dropped. */
		EQ(text.v[4], "_ x");
		EQ(attr.v[4], "b  ");
		lines_free(&text);
		lines_free(&attr);
	}

	/* Tab goes to the headings and to the names of manuals in the text. */
	{
		struct lines page = { 0 };
		struct mstop *st;
		size_t n;

		lines_split(&page, "NAME\n     the audio(4) layer, see "
		    "usb(4)/pci(4).\n     not x(0), f (1), -y(1), z(4a), "
		    "w(12345678)\nSEE ALSO\n     sd(4)");
		n = man_stops(&page, NULL, &st);
		CHECK(n == 7);
		CHECK(n == 7 && st[0].heading && st[0].line == 0 &&
		    st[0].len == 4);
		CHECK(n == 7 && !st[1].heading && st[1].line == 1 &&
		    st[1].off == 9 && st[1].len == 8);
		CHECK(n == 7 && st[2].off == 29 && st[2].len == 6 &&
		    st[3].off == 36 && st[3].len == 6);
		CHECK(n == 7 && st[4].line == 2 && strncmp(page.v[2] + st[4].off,
		    "z(4a)", st[4].len) == 0 && st[4].len == 5);
		CHECK(n == 7 && st[5].heading && st[5].line == 3 &&
		    st[6].line == 4 && st[6].off == 5 && st[6].len == 5);
		free(st);

		/* A subheading: 3 blanks and bold words, from the looks. */
		{
			struct lines sub = { 0 }, looks = { 0 };

			lines_split(&sub, "DESCRIPTION\n   The buses\n     A bus "
			    "is a device.\n   not bold");
			lines_split(&looks, "bbbbbbbbbbb\n   bbbbbbbbb\n     "
			    "                \n   bbb  bbb");
			CHECK(man_subheading(sub.v[1], looks.v[1]));
			CHECK(!man_subheading(sub.v[2], looks.v[2]));
			CHECK(!man_subheading(sub.v[3], looks.v[3]));
			CHECK(!man_subheading(sub.v[1], NULL));
			n = man_stops(&sub, &looks, &st);
			CHECK(n == 2 && st[1].heading && st[1].line == 1 &&
			    st[1].off == 3 && st[1].len == 9);
			free(st);
			n = man_stops(&sub, NULL, &st);
			CHECK(n == 1);
			free(st);
			lines_free(&sub);
			lines_free(&looks);
		}

		/* The search: no regard to case, matches do not overlap. */
		n = man_matches(&page, "USB", &st);
		CHECK(n == 1 && st[0].line == 1 && st[0].off == 29 &&
		    st[0].len == 3);
		free(st);
		n = man_matches(&page, "aa", &st);
		CHECK(n == 0 && st == NULL);
		n = man_matches(&page, "", &st);
		CHECK(n == 0 && st == NULL);
		lines_free(&page);
		lines_split(&page, "aaaa a");
		n = man_matches(&page, "aa", &st);
		CHECK(n == 2 && st[0].off == 0 && st[1].off == 2);
		free(st);
		lines_free(&page);
	}

	glyphs_init(1);
	t = unit_ranges("sd", units, 5);
	CHECK(strcmp(t, "sd0-3,sd5") == 0);
	free(t);
	t = unit_ranges("em", units + 1, 1);
	CHECK(strcmp(t, "em0") == 0);
	free(t);

	/* A manual's line is not a private value: "serial adapter" stays. */
	t = hide_text(SRC_DRIVERS, "uftdi\tuftdi\tFTDI USB serial adapter\n");
	CHECK(strcmp(t, "uftdi\tuftdi\tFTDI USB serial adapter\n") == 0);
	free(t);

	memset(&s, 0, sizeof(s));
	s.text[SRC_DMESG_BOOT] = xstrdup("OpenBSD 8.0 (GENERIC) #1\n"
	    "    (hidden)\nmainbus0 at root\nuhub0 at usb0\n");
	s.text[SRC_DRIVERS] = xstrdup("uhub\tusb\tintroduction to USB\n"
	    "bad line\n");
	m = model_build(&s);
	CHECK(m->ndrv == 1);
	CHECK((d = model_manual(m, "uhub")) != NULL && strcmp(d->page, "usb") == 0 &&
	    strcmp(d->desc, "introduction to USB") == 0);
	CHECK(model_manual(m, "mainbus") == NULL && model_manual(m, NULL) == NULL);
	model_free(m);
	for (int i = 0; i < NSRC; i++)
		free(s.text[i]);
}

/* A dmesg file: quotes, carriage returns, boots, and the hw values. */
static void
test_dmesg_file(void)
{
	struct snap s;
	struct model *m;
	char *t, *last, *h;
	int boots, quoted;

	t = dmesg_clean("On Monday, someone wrote:\r\n"
	    "> OpenBSD 7.9 (GENERIC) #1: x\r\n"
	    ">     someone@example.org:/usr/src/sys/arch/i386/compile/GENERIC\r\n"
	    ">\r\n> mainbus0 at root\r\n> OpenBSD 8.0 (GENERIC.MP) #2: y\r\n"
	    ">     (hidden)\r\n> cpu0 at mainbus0\r\nThanks\r\n", &boots,
	    &quoted, &last);
	EQ(t, "On Monday, someone wrote:\nOpenBSD 7.9 (GENERIC) #1: x\n"
	    "    someone@example.org:/usr/src/sys/arch/i386/compile/GENERIC\n\n"
	    "mainbus0 at root\nOpenBSD 8.0 (GENERIC.MP) #2: y\n    (hidden)\n"
	    "cpu0 at mainbus0\nThanks\n");
	CHECK(boots == 2 && quoted == 1 && last != NULL &&
	    strcmp(last, "8.0") == 0);
	/* The machine is the one of the last boot: its line is hidden. */
	CHECK(dmesg_machine(t) == NULL);
	free(t);
	free(last);
	t = dmesg_machine("OpenBSD 7.9 (GENERIC) #1: x\n"
	    "    someone@example.org:/usr/src/sys/arch/i386/compile/GENERIC\n");
	EQ(t, "i386");
	free(t);
	t = dmesg_machine("OpenBSD 8.0 (GENERIC.MP) #2: y\n"
	    "    (hidden):/usr/src/sys/arch/arm64/compile/GENERIC.MP\n");
	EQ(t, "arm64");
	free(t);
	CHECK(dmesg_machine("OpenBSD 8.0 x\n    a@b:/x/sys/arch/../compile/X\n")
	    == NULL);
	CHECK(dmesg_machine(NULL) == NULL);

	/* A paste with an indent: the indent goes, and it is no quote. */
	t = dmesg_clean("    OpenBSD 8.0 (GENERIC) #1: x\n        a@b:/c\n"
	    "    mainbus0 at root\n", &boots, &quoted, &last);
	EQ(t, "OpenBSD 8.0 (GENERIC) #1: x\n    a@b:/c\nmainbus0 at root\n");
	CHECK(boots == 1 && quoted == 0);
	free(t);
	free(last);
	/* The start of a boot that the message buffer lost. */
	t = dmesg_clean("sd0 at scsibus1 targ 0 lun 0\n", &boots, &quoted, &last);
	EQ(t, "sd0 at scsibus1 targ 0 lun 0\n");
	CHECK(boots == 0 && quoted == 0 && last == NULL);
	free(t);

	/* The header from the boot messages only. */
	memset(&s, 0, sizeof(s));
	s.text[SRC_DMESG] = xstrdup("OpenBSD 8.0 (GENERIC.MP) #2: y\n"
	    "    (hidden):/usr/src/sys/arch/amd64/compile/GENERIC.MP\n"
	    "real mem = 17179869184 (16384MB)\nmainbus0 at root\n"
	    "bios0 at mainbus0: SMBIOS rev. 3.0 @ 0x8f000000 (80 entries)\n"
	    "bios0: vendor EXAMPLE version \"EX01A\" date 01/01/2016\n"
	    "bios0: EXAMPLE SFF-1\n"
	    "cpu0 at mainbus0: apid 0 (boot processor)\n"
	    "cpu0: Intel(R) Core(TM) i5-7500T CPU @ 2.70GHz, 2793.50 MHz, "
	    "06-9e-09\ncpu1 at mainbus0: apid 2 (application processor)\n");
	m = model_build(&s);
	h = model_header(m);
	EQ(h, "EXAMPLE SFF-1 \xc2\xb7 i5-7500T \xc2\xb7 2 CPUs \xc2\xb7 16G "
	    "\xc2\xb7 OpenBSD 8.0 amd64 \xc2\xb7 dmesg only");
	CHECK(model_bootonly(m));
	free(h);
	model_free(m);
	free(s.text[SRC_DMESG]);
	/* arm64: mainbus0 names the board, and cpu0 the CPU. */
	s.text[SRC_DMESG] = xstrdup("OpenBSD 8.0 (GENERIC.MP) #2: y\n"
	    "    (hidden):/usr/src/sys/arch/arm64/compile/GENERIC.MP\n"
	    "mainbus0 at root: Raspberry Pi 4 Model B Rev 1.4\n"
	    "cpu0 at mainbus0 mpidr 0: ARM Cortex-A72 r0p3\n");
	m = model_build(&s);
	CHECK(m->machine != NULL && strcmp(m->machine, "arm64") == 0);
	CHECK(m->product != NULL &&
	    strcmp(m->product, "Raspberry Pi 4 Model B Rev 1.4") == 0);
	CHECK(m->hwmodel != NULL && strcmp(m->hwmodel, "ARM Cortex-A72 r0p3") == 0);
	CHECK(m->ncpufound == 1);
	model_free(m);
	free(s.text[SRC_DMESG]);
	/* arm64 prints the memory with two blanks: "real mem  = ". */
	s.text[SRC_DMESG] = xstrdup("OpenBSD 8.0 (GENERIC.MP) #2: y\n"
	    "real mem  = 4124856320 (3933MB)\nmainbus0 at root\n");
	m = model_build(&s);
	CHECK(m->realmem == 4124856320LL);
	model_free(m);
	free(s.text[SRC_DMESG]);
	/* With the hw values, the boot messages change nothing. */
	s.text[SRC_DMESG] = xstrdup("OpenBSD 8.0 (GENERIC.MP) #2: y\n"
	    "mainbus0 at root: Raspberry Pi 4 Model B Rev 1.4\n");
	s.text[SRC_HW] = xstrdup("hw.machine=arm64\nhw.vendor=Raspberry Pi "
	    "Foundation\nhw.product=Raspberry Pi 4\n");
	m = model_build(&s);
	CHECK(strcmp(m->product, "Raspberry Pi 4") == 0 && !model_bootonly(m));
	model_free(m);
	free(s.text[SRC_DMESG]);
	free(s.text[SRC_HW]);
}

/* The item of l that starts with want, or NULL. */
static const char *
item(const struct lines *l, const char *want)
{
	size_t i;

	for (i = 0; i < l->n; i++)
		if (strncmp(l->v[i], want, strlen(want)) == 0)
			return l->v[i];
	return NULL;
}

/* The explanation of n, as items. */
static void
explain_of(const struct model *m, const struct node *n, struct lines *l)
{
	lines_free(l);
	CHECK(n != NULL);
	if (n != NULL)
		explain_node(m, n, l);
}

static void
test_explain(void)
{
	struct lines l = { 0 }, out = { 0 };
	struct model *m;
	struct node *n;
	size_t i;
	int wide;

	m = build(
	    "OpenBSD 8.0 (GENERIC.MP) #1: Mon Dec  7 14:23:53 MST 2026\n"
	    "mainbus0 at root\n"
	    "bios0 at mainbus0: SMBIOS rev. 3.0 @ 0x8f000000 (80 entries)\n"
	    "acpi0 at bios0: ACPI 5.0\n"
	    "acpi0: sleep states S0 S3 S4 S5\n"
	    "acpi0: tables DSDT FACP SSDT SSDT XYZW\n"
	    "\"PNP0C0B\" at acpi0 not configured\n"
	    "acpipci0 at acpi0 PCI0: 0x00000000 0x00000011 0x00000001\n"
	    "acpipwrres0 at acpi0: resource for PEG0\n"
	    "cpu0 at mainbus0: apid 0 (boot processor)\n"
	    "cpu0: cpuid 1 edx=bfebfbff<FPU,TSC,HTT> ecx=77fafbff<AES,VMX,QQQ>\n"
	    "cpu0: cpuid 7.0 ebx=29c6fbf<SMEP,AES>\n"
	    "cpu0: MELTDOWN\n"
	    "cpu0: 32KB 64b/line 8-way D-cache, 6MB 64b/line 12-way L3 cache\n"
	    "pci0 at mainbus0 bus 0\n"
	    "ahci0 at pci0 dev 23 function 0 \"Intel 100 Series AHCI\" rev 0x31: msi, AHCI 1.3.1\n"
	    "ahci0: port 0: 6.0Gb/s\n"
	    "ahci0: PHY offline on port 1\n"
	    "scsibus1 at ahci0: 1 targets\n"
	    "sd0 at scsibus1 targ 0 lun 0: <ATA, EXAMPLE SSD 480G, EX01> naa.(hidden)\n"
	    "sd0: 457862MB, 512 bytes/sector, 937703088 sectors, thin\n"
	    "isa0 at mainbus0\n"
	    "com0 at isa0 port 0x3f8/8 irq 4: ns8250, no fifo, zork\n", NULL);

	/* An attach line, in its parts, and the lines after it. */
	explain_of(m, model_find(m, "ahci0"), &l);
	EQ(l.v[0], "Kahci0 at pci0 dev 23 function 0 \"Intel 100 Series AHCI\" "
	    "rev 0x31: msi, AHCI 1.3.1");
	EQ(item(&l, "Tahci0\t"), "Tahci0\tthe device: driver ahci, number 0");
	EQ(item(&l, "Tat pci0\t"), "Tat pci0\tits parent: PCI bus 0");
	CHECK(item(&l, "Tdev 23 function 0\t") != NULL);
	CHECK(item(&l, "Trev 0x31\t") != NULL);
	CHECK(item(&l, "Tmsi\t") != NULL);
	CHECK(item(&l, "TAHCI 1.3.1\t") != NULL);
	EQ(item(&l, "Tport 0\t"), "Tport 0\ta disk on port 0, at the speed of "
	    "SATA 3 (6.0 Gb/s)");
	EQ(item(&l, "Tport 1\t"), "Tport 1\tnothing is connected to port 1");
	CHECK(item(&l, "P") == NULL);	/* every part has words */

	/* A bus with room for one device says "device". */
	explain_of(m, model_find(m, "scsibus1"), &l);
	EQ(item(&l, "T1 targets\t"), "T1 targets\tthe bus has room for 1 device");

	explain_of(m, model_find(m, "sd0"), &l);
	EQ(item(&l, "T457862MB\t"), "T457862MB\tthe size of the disk: 447.1G");
	CHECK(item(&l, "T<ATA, EXAMPLE SSD 480G, EX01>\t") != NULL);
	CHECK(item(&l, "Tnaa.(hidden)\t") != NULL);
	CHECK(item(&l, "Tthin\t") != NULL);

	/* The parts without words are said once, after the line. */
	explain_of(m, model_find(m, "com0"), &l);
	EQ(item(&l, "Tport 0x3f8/8\t"), "Tport 0x3f8/8\tits I/O ports: 8 from 0x3f8");
	CHECK(item(&l, "Tns8250\t") != NULL && item(&l, "Tno fifo\t") != NULL);
	EQ(item(&l, "P"), "Phwtree has no words for: zork");

	/* A device without a driver: the ACPI ID. */
	n = model_find(m, "acpi0")->child;
	while (n != NULL && n->name != NULL)
		n = n->next;
	explain_of(m, n, &l);
	EQ(item(&l, "T\"PNP0C0B\"\t"), "T\"PNP0C0B\"\tan ACPI ID: a fan");
	CHECK(item(&l, "Tnot configured\t") != NULL);

	/* The sleep states and the tables of ACPI, with counts. */
	explain_of(m, model_find(m, "acpi0"), &l);
	EQ(item(&l, "TS3\t"), "TS3\tsuspend to memory: zzz(8)");
	EQ(item(&l, "TS4\t"), "TS4\thibernate to disk: ZZZ(8)");
	CHECK(item(&l, "TSSDT (2)\t") != NULL && item(&l, "TSSDT\t") == NULL);
	CHECK(item(&l, "TDSDT\t") != NULL && item(&l, "TFACP\t") != NULL);
	EQ(item(&l, "Phwtree"), "Phwtree has no words for: XYZW");

	/* The CPU: the whole kernel line, and its features in groups. */
	explain_of(m, model_find(m, "cpu0"), &l);
	CHECK(item(&l, "Kcpu0: MELTDOWN") != NULL);
	CHECK(item(&l, "KMELTDOWN") == NULL);
	CHECK(item(&l, "T(boot processor)\t") != NULL);
	CHECK(item(&l, "T64b/line\t") != NULL);
	CHECK(item(&l, "T8-way\t") != NULL);
	EQ(item(&l, "PThe cpuid"), "PThe cpuid and msr lines give 7 features "
	    "of the CPU:");
	CHECK(item(&l, "HSecurity") != NULL);
	CHECK(item(&l, "TAES\t") != NULL && item(&l, "TSMEP\t") != NULL);
	CHECK(item(&l, "HVirtual machines") != NULL && item(&l, "TVMX\t") != NULL);
	CHECK(item(&l, "TTSC\t") != NULL && item(&l, "THTT\t") != NULL);
	/* Each flag once: AES is in two lists. */
	EQ(item(&l, "P1 more"), "P1 more, which hwtree has no words for: QQQ");

	/* ACPI names in the place, and power resources: from a real machine. */
	explain_of(m, model_find(m, "acpipci0"), &l);
	EQ(item(&l, "TPCI0\t"), "TPCI0\tits name in the ACPI tables");
	explain_of(m, model_find(m, "acpipwrres0"), &l);
	EQ(item(&l, "Tresource for PEG0\t"), "Tresource for PEG0\ta power "
	    "resource of ACPI: it turns the power of PEG0 on and off");

	/* bios0 */
	explain_of(m, model_find(m, "bios0"), &l);
	CHECK(item(&l, "TSMBIOS rev. 3.0 @ 0x8f000000 (80 entries)\t") != NULL);

	/* The layout: terms in a column, the text wrapped beside them. */
	explain_of(m, model_find(m, "ahci0"), &l);
	explain_layout(&l, 40, &out);
	wide = 0;
	for (i = 0; i < out.n; i++)
		if (u8width(out.v[i]) > 40)
			wide = 1;
	CHECK(!wide);
	EQ(out.v[0], "ahci0 at pci0 dev 23 function 0 \"Intel");
	EQ(out.v[1], "  100 Series AHCI\" rev 0x31: msi, AHCI");
	EQ(out.v[2], "  1.3.1");
	EQ(out.v[3], "  ahci0     the device: driver ahci,");
	EQ(out.v[4], "            number 0");
	/* A long term has a line of its own. */
	EQ(out.v[6], "  dev 23 function 0");
	EQ(out.v[7], "            its address on the PCI bus:");
	lines_free(&out);
	lines_free(&l);
	model_free(m);
}

/* What view_interrupts() prints, or NULL when it fails. */
static char *
interrupts_of(struct model *m, char **names, int n, int all)
{
	FILE *fp = tmpfile();
	struct buf b = { 0 };
	char line[256];
	int r;

	CHECK(fp != NULL);
	if (fp == NULL)
		return NULL;
	r = view_interrupts(fp, m, "x", names, n, all);
	rewind(fp);
	buf_add(&b, "");
	while (fgets(line, sizeof(line), fp) != NULL)
		buf_add(&b, line);
	fclose(fp);
	if (r == -1) {
		free(b.s);
		return NULL;
	}
	return buf_take(&b);
}

/* The lines of a chart, a bar cell as '#': what the screen shows. */
static char *
chart_text(const double *v, int n, size_t width)
{
	struct lines l = { 0 };
	struct buf b = { 0 };
	size_t i;
	char *p;

	rate_chart(v, n, width, "Interrupts a second", "No interrupts",
	    fmt_rate, &l);
	buf_add(&b, "");
	for (i = 0; i < l.n; i++) {
		buf_add(&b, l.v[i]);
		buf_add(&b, "\n");
	}
	lines_free(&l);
	for (p = b.s; *p != '\0'; p++)
		if (*p == BAR_CELL[0])
			*p = '#';
	return buf_take(&b);
}

static void
test_interrupts(void)
{
	struct snap s;
	struct model *m;
	struct nintr ni;
	char *t, *names[2];
	double up[] = { 312, 40, 0, 1 }, flat[] = { 0, 0 }, steady[] = { 528, 528 };

	glyphs_init(1);
	t = fmt_count(1204311);
	EQ(t, "1 204 311");
	free(t);
	t = fmt_count(0);
	EQ(t, "0");
	free(t);
	t = fmt_count(100);
	EQ(t, "100");
	free(t);
	t = fmt_count(1000);
	EQ(t, "1 000");
	free(t);
	t = fmt_rate(0.44);
	EQ(t, "0.4");
	free(t);
	t = fmt_rate(1234.4);
	EQ(t, "1 234");
	free(t);
	t = fmt_rate(0);
	EQ(t, "0");
	free(t);
	/* The bar of the list: 1 cell from 1 a second, 2 more for 10 times. */
	t = rate_bar(0, 20);
	EQ(t, "");
	free(t);
	t = rate_bar(0.4, 20);
	EQ(t, BAR_CELL);
	free(t);
	t = rate_bar(1, 20);
	EQ(t, BAR_CELL);
	free(t);
	t = rate_bar(3.2, 20);
	EQ(t, BAR_CELL BAR_CELL);
	free(t);
	t = rate_bar(10, 20);
	CHECK(strlen(t) == 3);
	free(t);
	t = rate_bar(40, 20);
	CHECK(strlen(t) == 4);
	free(t);
	t = rate_bar(528, 20);
	CHECK(strlen(t) == 6);
	free(t);
	t = rate_bar(4013, 20);
	CHECK(strlen(t) == 8);
	free(t);
	t = rate_bar(1e6, 9);
	CHECK(strlen(t) == 9);
	free(t);
	/*
	 * The chart: the newest bar last, the highest rate and 0 on the axis,
	 * and 1 a second is one cell, not the same as 0 (1.14.0 drew both as
	 * "_", and a steady rate as "########").
	 */
	/* 40 columns: 15 bars, 30 s, the 4 reads so far on the right. */
	t = chart_text(up, 4, 40);
	EQ(t, "Interrupts a second, the last 30 s:\n"
	    "312 \xe2\x94\x82                       #      \n"
	    "    \xe2\x94\x82                       #      \n"
	    "    \xe2\x94\x82                       #      \n"
	    "    \xe2\x94\x82                       #      \n"
	    "    \xe2\x94\x82                       # #   #\n"
	    "  0 \xe2\x94\x94"
	    "\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80"
	    "\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80"
	    "\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80"
	    "\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\n"
	    "      -30 s                     now\n");
	free(t);
	/* 20 columns: 8 bars, 16 s, the least, even if they do not fit. */
	t = chart_text(up, 4, 20);
	EQ(t, "Interrupts a second, the last 16 s:\n"
	    "312 \xe2\x94\x82         #      \n"
	    "    \xe2\x94\x82         #      \n"
	    "    \xe2\x94\x82         #      \n"
	    "    \xe2\x94\x82         #      \n"
	    "    \xe2\x94\x82         # #   #\n"
	    "  0 \xe2\x94\x94"
	    "\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80"
	    "\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80"
	    "\xe2\x94\x80\n"
	    "      -16 s       now\n");
	free(t);
	/* A wider pane shows a longer time, up to 5 minutes. */
	t = chart_text(up, 4, 100);
	CHECK(strncmp(t, "Interrupts a second, the last 1 min:\n", 37) == 0);
	CHECK(strstr(t, "-1 min") != NULL);
	free(t);
	t = chart_text(up, 4, 400);
	CHECK(strncmp(t, "Interrupts a second, the last 5 min:\n", 37) == 0);
	free(t);
	t = chart_text(steady, 2, 40);
	CHECK(strstr(t, "528 \xe2\x94\x82                           # #\n") != NULL);
	free(t);
	t = chart_text(flat, 2, 40);
	EQ(t, "No interrupts in the last 30 s.\n");
	free(t);

	memset(&s, 0, sizeof(s));
	s.text[SRC_DMESG_BOOT] = xstrdup(
	    "OpenBSD 8.0 (GENERIC.MP) #1: Mon Dec  7 14:23:53 MST 2026\n"
	    "mainbus0 at root\n"
	    "pci0 at mainbus0 bus 0\n"
	    "ahci0 at pci0 dev 23 function 0 \"Intel AHCI\" rev 0x31: msi, AHCI 1.3.1\n"
	    "igc0 at pci0 dev 0 function 0 \"Intel I225-V\" rev 0x03, msix, 4 queues, address (hidden)\n"
	    "inteldrm0 at pci0 dev 2 function 0 \"Intel HD Graphics\" rev 0x06\n"
	    "inteldrm0: msi, SKYLAKE, gen 9\n"
	    "pckbc0 at isa0 port 0x60/5 irq 1 irq 12\n");
	/* Two samples, 2 seconds apart; a queue of igc0 is in the second only. */
	s.text[SRC_INTR] = xstrdup(
	    "uptime 100.000\n"
	    "irq50/ahci0 1000\n"
	    "irq64/igc0:0 500\n"
	    "irq66/igc0 7\n"
	    "irq144/inteldrm0 0\n"
	    "irq1/pckbc0 30\n"
	    "irq12/pckbc0 20\n"
	    "irq0/clock 10000\n"
	    "uptime 102.000\n"
	    "irq50/ahci0 1300\n"
	    "irq64/igc0:0 900\n"
	    "irq65/igc0:1 4\n"
	    "irq66/igc0 7\n"
	    "irq144/inteldrm0 0\n"
	    "irq1/pckbc0 34\n"
	    "irq12/pckbc0 20\n"
	    "irq0/clock 10200\n");
	m = model_build(&s);
	CHECK(m->nsample == 2 && m->nintr == 8);
	/* Two counters of one name: pckbc0 has two vectors. */
	CHECK(node_intr(m, model_find(m, "pckbc0"), &ni) == 2);
	CHECK(ni.total == 54 && ni.hasnow && ni.now == 2);
	EQ(ni.irqs, "irq 1, 12");
	free(ni.irqs);
	CHECK(node_intr(m, model_find(m, "ahci0"), &ni) == 1);
	CHECK(ni.total == 1300 && ni.hasnow && ni.now == 150);
	CHECK(ni.avg > 12.7 && ni.avg < 12.8);
	EQ(ni.irqs, "irq 50, MSI");
	free(ni.irqs);
	/* The queues of igc0 add up; one of them has no rate yet. */
	CHECK(node_intr(m, model_find(m, "igc0"), &ni) == 3);
	CHECK(ni.total == 911 && !ni.hasnow);
	EQ(ni.irqs, "irq 64-66, MSI-X");
	free(ni.irqs);
	/* MSI from a line after the attach line. */
	CHECK(node_intr(m, model_find(m, "inteldrm0"), &ni) == 1);
	EQ(ni.irqs, "irq 144, MSI");
	free(ni.irqs);
	CHECK(node_intr(m, model_find(m, "pci0"), &ni) == 0);

	/* The rows of the tab: a device with its counters added up. */
	{
		struct irow *r;
		size_t nr = intr_rows(m, &r), k;
		char buf[32];
		const struct intr *q0 = NULL, *link = NULL, *ah = NULL;

		CHECK(nr == 5);
		intr_sort(r, nr, 0);
		/* The rate now; igc0 has none, so its average; 0 since boot last. */
		CHECK(strcmp(r[0].name, "ahci0") == 0 && r[0].now == 150);
		CHECK(strcmp(r[1].name, "clock") == 0 && r[1].kernel &&
		    r[1].node == NULL);
		CHECK(strcmp(r[2].name, "igc0") == 0 && r[2].n == 3 &&
		    !r[2].hasnow && r[2].total == 911);
		CHECK(strcmp(r[3].name, "pckbc0") == 0 && r[3].n == 2);
		CHECK(strcmp(r[4].name, "inteldrm0") == 0 && r[4].total == 0);
		intr_sort(r, nr, 1);
		CHECK(strcmp(r[0].name, "clock") == 0 &&
		    strcmp(r[1].name, "ahci0") == 0 &&
		    strcmp(r[4].name, "inteldrm0") == 0);
		for (k = 0; k < m->nintr; k++) {
			if (strcmp(m->intr[k].name, "igc0:0") == 0)
				q0 = &m->intr[k];
			if (strcmp(m->intr[k].name, "igc0") == 0)
				link = &m->intr[k];
			if (strcmp(m->intr[k].name, "ahci0") == 0)
				ah = &m->intr[k];
		}
		/* igc0 is r[2] by the count since boot too. */
		CHECK(strcmp(r[2].name, "igc0") == 0);
		CHECK(q0 != NULL && link != NULL && ah != NULL);
		CHECK(intr_of(&r[2], q0) && !intr_of(&r[2], ah));
		/* The roles come from the code of igc(4): queues, and the link. */
		CHECK(strcmp(intr_role(&r[2], q0, 1, buf, sizeof(buf)),
		    "queue 0") == 0);
		CHECK(strcmp(intr_role(&r[2], link, 1, buf, sizeof(buf)),
		    "link") == 0);
		/* One vector and no queues: no role. */
		CHECK(intr_role(&r[2], link, 0, buf, sizeof(buf)) == NULL);
		/* No role for a driver whose code says nothing of it. */
		CHECK(intr_role(&r[1], ah, 0, buf, sizeof(buf)) == NULL);
		CHECK(intr_kernel("ipi") && !intr_kernel("em0"));
		CHECK(strcmp(intr_msi(model_find(m, "igc0")), "MSI-X") == 0);
		free(r);
	}

	/* -I: the busiest first; 0 only with -v, as vmstat -i -z. */
	t = interrupts_of(m, NULL, 0, 0);
	EQ(t,
	    "DEVICE  IRQ  SINCE BOOT  NOW/s\n"
	    "igc0:0  64          900    200\n"
	    "ahci0   50        1 300    150\n"
	    "clock   0        10 200    100\n"
	    "pckbc0  1            34      2\n"
	    "pckbc0  12           20      0\n"
	    "igc0    66            7      0\n"
	    "igc0:1  65            4      -\n");
	free(t);
	t = interrupts_of(m, NULL, 0, 1);
	CHECK(t != NULL && strstr(t, "inteldrm0") != NULL);
	free(t);
	names[0] = "igc0";
	names[1] = "clock";
	t = interrupts_of(m, names, 2, 0);
	EQ(t,
	    "DEVICE  IRQ  SINCE BOOT  NOW/s\n"
	    "igc0:0  64          900    200\n"
	    "clock   0        10 200    100\n"
	    "igc0    66            7      0\n"
	    "igc0:1  65            4      -\n");
	free(t);
	names[0] = "nosuch";
	CHECK(interrupts_of(m, names, 1, 0) == NULL);
	/* A device with no counter: no rows, and no error. */
	names[0] = "pci0";
	t = interrupts_of(m, names, 1, 0);
	EQ(t, "DEVICE  IRQ  SINCE BOOT  NOW/s\n");
	free(t);
	model_free(m);

	/* One sample: no rate now, but the average since boot. */
	free(s.text[SRC_INTR]);
	s.text[SRC_INTR] = xstrdup("uptime 100.000\nirq50/ahci0 1000\n");
	m = model_build(&s);
	CHECK(node_intr(m, model_find(m, "ahci0"), &ni) == 1);
	CHECK(!ni.hasnow && ni.avg == 10);
	free(ni.irqs);
	model_free(m);

	/* No interrupts source: -I fails. */
	free(s.text[SRC_INTR]);
	s.text[SRC_INTR] = NULL;
	m = model_build(&s);
	CHECK(m->nintr == 0 && interrupts_of(m, NULL, 0, 0) == NULL);
	model_free(m);
	free(s.text[SRC_DMESG_BOOT]);
}

/* The text of the rows, one line each. */
static char *
pci_text(const char *line, int width)
{
	struct model m;
	struct lines l = { 0 };
	struct buf b = { 0 };
	size_t i;

	memset(&m, 0, sizeof(m));
	parse_pci(&m, line);
	if (m.npci != 1) {
		free(m.pci);
		return xstrdup("(no row)");
	}
	pci_lines(&m.pci[0], &l, width);
	for (i = 0; i < l.n; i++)
		buf_printf(&b, "%s\n", l.v[i]);
	lines_free(&l);
	free(m.pci);
	return buf_take(&b);
}

static void
test_pci(void)
{
	struct model m;
	char *t;

	/* A network function with MSI-X: the words in any order. */
	memset(&m, 0, sizeof(m));
	parse_pci(&m, "0 1:0:0 vendor 8086 product 15f3 class 02 subclass 00 "
	    "rev 03 pin A off power D0 can D3 msi 1 1 off msix 5 on bar 3 pba 3 "
	    "link gen2 x1 max gen2 x1 aspm 2 caps 01,05,11,10 "
	    "ecaps 01,03,18,1f,1e,7f bar 0x10 mem 0xa1200000 0x100000 "
	    "bar 0x1c mem 0xa1300000 0x4000\n");
	CHECK(m.npci == 1);
	CHECK(m.pci[0].bus == 1 && m.pci[0].vendor == 0x8086);
	CHECK(m.pci[0].gen == 2 && m.pci[0].maxwidth == 1 && m.pci[0].aspm == 2);
	CHECK(m.pci[0].pin == 'A' && m.pci[0].pinoff);
	CHECK(m.pci[0].msi == 1 && !m.pci[0].msion);
	CHECK(m.pci[0].msix == 5 && m.pci[0].msixon && m.pci[0].msixbar == 3);
	CHECK(m.pci[0].power == 0 && strcmp(m.pci[0].sleep, "D3") == 0);
	CHECK(m.pci[0].ncaps == 4 && m.pci[0].caps[2] == 0x11);
	CHECK(m.pci[0].necaps == 6 && m.pci[0].ecaps[5] == 0x7f);
	CHECK(m.pci[0].nbar == 2 && m.pci[0].bar[1].reg == 0x1c &&
	    m.pci[0].bar[1].size == 0x4000 && !m.pci[0].bar[1].io);
	free(m.pci);

	t = pci_text("0 1:0:0 vendor 8086 product 15f3 class 02 subclass 00 "
	    "rev 03 pin A off power D0 can D3 msi 1 1 off msix 5 on bar 3 pba 3 "
	    "link gen2 x1 max gen2 x1 aspm 2 caps 01,05,11,10 "
	    "ecaps 01,03,18,1f,1e,7f bar 0x10 mem 0xa1200000 0x100000 "
	    "bar 0x1c mem 0xa1300000 0x4000\n", 54);
	/* The names of the capabilities wrap as a whole. */
	EQ(t,
	    "PCI         8086:15f3, class 02.00, Ethernet\n"
	    "PCIe link   gen2 x1, can do gen2 x1\n"
	    "            power saving in L1\n"
	    "MSI-X       5 vectors, in use\n"
	    "MSI         1 vector\n"
	    "power       D0 (on), can sleep in D3\n"
	    "memory      0xa1200000  1M\n"
	    "            0xa1300000  16K  MSI-X table and pending bits\n"
	    "other       AER (error reports), serial number,\n"
	    "            LTR (latency reports), PTM (precise time),\n"
	    "            L1 substates, extended 0x7f\n");
	free(t);

	/* An older snapshot: the IDs and the link only. */
	t = pci_text("0 2:0:0 vendor 144d product a808 class 01 subclass 08 "
	    "rev 00 link gen3 x4 max gen3 x4\n", 54);
	EQ(t,
	    "PCI         144d:a808, class 01.08, NVMe storage\n"
	    "PCIe link   gen3 x4, can do gen3 x4\n");
	free(t);

	/* The line in use, I/O ports, prefetchable memory, an unknown class. */
	t = pci_text("0 0:31:4 vendor 1234 product 5678 class ff subclass 00 "
	    "rev 01 pin B power D3 can D1,D2,D3 bar 0x10 mem-pf 0x4000000000 "
	    "0x10000000 bar 0x20 io 0xefa0 0x20 caps 01,09\n", 54);
	EQ(t,
	    "PCI         1234:5678, class ff.00\n"
	    "line        INTB, in use\n"
	    "power       D3 (off), can sleep in D1, D2, D3\n"
	    "memory      0x4000000000  256M  prefetchable\n"
	    "I/O ports   0xefa0  32B\n"
	    "other       vendor data\n");
	free(t);

	/* MSI with some of its vectors: the line is not in use. */
	t = pci_text("0 0:20:0 vendor 8086 product 51ed class 0c subclass 03 "
	    "rev 01 pin A msi 8 1 on\n", 54);
	EQ(t,
	    "PCI         8086:51ed, class 0c.03, USB\n"
	    "MSI         1 of 8 vectors in use\n");
	free(t);

	/* Not a line of the source. */
	t = pci_text("0 0:0:0 vendor\n", 54);
	EQ(t, "(no row)");
	free(t);

	CHECK(strcmp(pci_class_name(0x02, 0x80), "network") == 0);
	CHECK(strcmp(pci_class_name(0x06, 0x04), "PCI bridge") == 0);
	CHECK(pci_class_name(0x0b, 0x00) == NULL);
	CHECK(strcmp(pci_cap_name(1, 0x01), "AER (error reports)") == 0);
	CHECK(pci_cap_name(0, 0x01) == NULL);
}


static int
dark(const struct qrcode *q, int x, int y)
{
	return q->m[y * q->size + x];
}

static void
test_qr(void)
{
	static const unsigned char hello[16] = { 32, 91, 11, 120, 209, 114,
	    220, 77, 67, 64, 236, 17, 236, 17, 236, 17 };
	static const unsigned char hecc[10] = { 196, 35, 39, 119, 235, 215,
	    231, 226, 93, 23 };
	unsigned char ecc[10], *b;
	struct qrcode q;
	struct qrstream st;
	struct snap s;
	struct buf all = { 0 };
	char *t, *text, *m1, *m2;
	uLongf n;
	int i;

	/* Bytes in byte mode, as the tables of the standard give them. */
	CHECK(qr_capacity(1, QR_L) == 17 && qr_capacity(1, QR_M) == 14);
	CHECK(qr_capacity(1, QR_Q) == 11 && qr_capacity(1, QR_H) == 7);
	CHECK(qr_capacity(5, QR_L) == 106 && qr_capacity(9, QR_L) == 230);
	CHECK(qr_capacity(10, QR_L) == 271 && qr_capacity(40, QR_L) == 2953);
	CHECK(qr_capacity(40, QR_M) == 2331 && qr_capacity(40, QR_Q) == 1663);
	CHECK(qr_capacity(40, QR_H) == 1273);
	CHECK(qr_capacity(0, QR_L) == 0 && qr_capacity(41, QR_L) == 0);

	/* Format and version information. */
	CHECK(qr_format_bits(QR_M, 0) == 0x5412);
	CHECK(qr_format_bits(QR_L, 0) == 0x77c4);
	CHECK(qr_version_bits(7) == 0x07c94);
	CHECK(qr_version_bits(40) == 0x28c69);

	/* Reed-Solomon: the words of "HELLO WORLD", version 1-M. */
	qr_ecc(hello, sizeof(hello), 10, ecc);
	CHECK(memcmp(ecc, hecc, sizeof(ecc)) == 0);

	/* The patterns: finders, the dark module, the size. */
	CHECK(qr_encode((const unsigned char *)"hwtree", 6, 1, QR_M, &q) == 0);
	CHECK(q.size == 21 && dark(&q, 0, 0) && dark(&q, 6, 6) &&
	    !dark(&q, 7, 7) && dark(&q, 8, 13) && dark(&q, 20, 0) &&
	    dark(&q, 0, 20) && !dark(&q, 7, 0));
	qr_free(&q);
	CHECK(qr_encode((const unsigned char *)"hwtree", 6, 40, QR_H, &q) == 0);
	CHECK(q.size == 177 && dark(&q, 170, 170) && !dark(&q, 169, 169) &&
	    dark(&q, 169, 168));
	qr_free(&q);
	/* Too much for the version. */
	CHECK(qr_encode((const unsigned char *)"0123456789abcdefgh", 18, 1,
	    QR_L, &q) == -1);

	/* The stream: the last boot, private values hidden, packed. */
	memset(&s, 0, sizeof(s));
	m1 = mac(0x55);
	m2 = mac(0x66);
	s.text[SRC_DMESG] = xasprintf("OpenBSD 7.9 (GENERIC) #1: Mon Jan  1\n"
	    "em0 at pci0 dev 25 function 0 \"Intel\" rev 0x00: address %s\n"
	    "OpenBSD 8.0 (GENERIC.MP) #2: Tue Jan  2\n"
	    "em0 at pci0 dev 25 function 0 \"Intel\" rev 0x00: address %s\n",
	    m1, m2);
	text = qr_text(&s, 0);
	CHECK(text != NULL && starts(text, "OpenBSD 8.0 ") &&
	    strstr(text, m2) == NULL && strstr(text, "(hidden)") != NULL);
	t = qr_text(&s, 1);
	CHECK(t != NULL && strstr(t, m2) != NULL && strstr(t, m1) == NULL &&
	    strstr(t, "7.9") == NULL);
	free(t);
	free(m1);
	free(m2);
	free(s.text[SRC_DMESG]);
	s.text[SRC_DMESG] = NULL;
	CHECK(qr_text(&s, 0) == NULL);

	/* Long enough for many pieces: the pieces join to the text again. */
	for (i = 0; i < 40; i++)
		buf_printf(&all, "%sdevice%d at pci%d dev %d function 0 rev "
		    "0x%02x\n", text, i, i % 3, i * 7 % 31, i * 13 % 256);
	free(text);
	text = buf_take(&all);
	CHECK(qr_pack(text, &st) == 0 && st.textlen == strlen(text));
	CHECK(qr_plan(&st, 5) == 0 && st.nframes > 1 && st.ver <= 5);
	CHECK((size_t)st.nframes * st.chunk >= st.len &&
	    (size_t)(st.nframes - 1) * st.chunk < st.len);
	CHECK(qr_capacity(st.ver, st.level) >= st.chunk + QR_HEAD);
	/* Level M at least: a screen has glare (1.13.0). */
	CHECK(st.level >= QR_M);
	CHECK(st.ver == 1 || qr_capacity(st.ver - 1, QR_M) <
	    st.chunk + QR_HEAD);
	b = xmalloc(QR_HEAD + st.chunk);
	for (i = 0; i < st.nframes; i++) {
		size_t k = qr_piece(&st, i, b);

		CHECK(b[0] == 1 && b[1] == i && b[2] == st.nframes &&
		    b[3] == (st.crc >> 24 & 0xff) && b[6] == (st.crc & 0xff));
		buf_addn(&all, (const char *)b + QR_HEAD, k - QR_HEAD);
	}
	free(b);
	CHECK(all.len == st.len && memcmp(all.s, st.data, st.len) == 0);
	t = xmalloc(st.textlen + 1);
	n = st.textlen;
	CHECK(uncompress((Bytef *)t, &n, (const Bytef *)all.s, all.len) ==
	    Z_OK && n == st.textlen && memcmp(t, text, n) == 0);
	free(t);
	free(all.s);
	CHECK(qr_frame(&st, 0, &q) == 0 && q.ver == st.ver);
	qr_free(&q);
	CHECK(qr_frame(&st, st.nframes, &q) == -1);
	/* A window too small for 255 pieces, or for any code. */
	CHECK(qr_plan(&st, 1) == -1 || st.nframes <= 255);
	CHECK(qr_plan(&st, 0) == -1);
	/* One piece: the highest level that the version holds. */
	CHECK(qr_plan(&st, 40) == 0 && st.nframes == 1 && st.level >= QR_M &&
	    qr_capacity(st.ver, st.level) >= st.len + QR_HEAD &&
	    (st.level == QR_H || qr_capacity(st.ver, st.level + 1) <
	    st.len + QR_HEAD));
	qr_stream_free(&st);
	free(text);
}

/* A code as a PBM picture: 4 modules of quiet zone, 3 pixels a module. */
static void
write_pbm(const char *path, const struct qrcode *q)
{
	FILE *f;
	int px = 3, quiet = 4, w = (q->size + 2 * quiet) * px, x, y, mx, my;
	unsigned char byte;

	if ((f = fopen(path, "wb")) == NULL)
		err(1, "%s", path);
	fprintf(f, "P4\n%d %d\n", w, w);
	for (y = 0; y < w; y++) {
		for (x = 0, byte = 0; x < w; x++) {
			mx = x / px - quiet;
			my = y / px - quiet;
			if (mx >= 0 && mx < q->size && my >= 0 && my < q->size &&
			    q->m[my * q->size + mx])
				byte |= 0x80 >> (x % 8);
			if (x % 8 == 7 || x == w - 1) {
				fputc(byte, f);
				byte = 0;
			}
		}
	}
	fclose(f);
}

/* A code as text, a row of the code on each line: # is dark. */
static void
write_txt(const char *path, const struct qrcode *q)
{
	FILE *f;
	int x, y;

	if ((f = fopen(path, "w")) == NULL)
		err(1, "%s", path);
	for (y = 0; y < q->size; y++) {
		for (x = 0; x < q->size; x++)
			fputc(q->m[y * q->size + x] ? '#' : '.', f);
		fputc('\n', f);
	}
	fclose(f);
}

static void
write_bin(const char *path, const unsigned char *b, size_t n)
{
	FILE *f;

	if ((f = fopen(path, "wb")) == NULL || fwrite(b, 1, n, f) != n)
		err(1, "%s", path);
	fclose(f);
}

/*
 * test_unit -q DIR [DMESG]: writes QR codes for tests/test_qr.sh, and for
 * a QR reader to check: NAME.pbm, the picture; NAME.bin, the bytes that it
 * holds; NAME.txt, its modules.  Each version and level, full; and the
 * stream of DMESG for codes of versions 5, 15 and 40.
 */
static int
qr_samples(const char *dir, const char *dmesg)
{
	unsigned char b[3000];
	struct qrcode q;
	struct qrstream st;
	struct snap s;
	char *path, *text;
	size_t n, i;
	int ver, level, max, maxv[3] = { 5, 15, 40 };

	for (ver = 1; ver <= 40; ver++)
		for (level = QR_L; level <= QR_H; level++) {
			n = qr_capacity(ver, level);
			for (i = 0; i < n; i++)
				b[i] = (i * 31 + ver * 7 + level) & 0xff;
			if (qr_encode(b, n, ver, level, &q) == -1)
				errx(1, "version %d, level %d", ver, level);
			path = xasprintf("%s/v%02d-%c.pbm", dir, ver, "LMQH"[level]);
			write_pbm(path, &q);
			free(path);
			path = xasprintf("%s/v%02d-%c.bin", dir, ver, "LMQH"[level]);
			write_bin(path, b, n);
			free(path);
			path = xasprintf("%s/v%02d-%c.txt", dir, ver, "LMQH"[level]);
			write_txt(path, &q);
			free(path);
			qr_free(&q);
		}
	if (dmesg == NULL)
		return 0;
	memset(&s, 0, sizeof(s));
	if (snap_load(&s, dmesg) == -1 || (text = qr_text(&s, 0)) == NULL)
		errx(1, "%s: no boot messages", dmesg);
	path = xasprintf("%s/stream.txt", dir);
	write_bin(path, (const unsigned char *)text, strlen(text));
	free(path);
	for (max = 0; max < 3; max++) {
		if (qr_pack(text, &st) == -1 || qr_plan(&st, maxv[max]) == -1)
			errx(1, "the stream for version %d", maxv[max]);
		for (ver = 0; ver < st.nframes; ver++) {
			n = qr_piece(&st, ver, b);
			if (qr_frame(&st, ver, &q) == -1)
				errx(1, "piece %d", ver);
			path = xasprintf("%s/s%02d-%03d.pbm", dir, maxv[max], ver);
			write_pbm(path, &q);
			free(path);
			path = xasprintf("%s/s%02d-%03d.bin", dir, maxv[max], ver);
			write_bin(path, b, n);
			free(path);
			qr_free(&q);
		}
		qr_stream_free(&st);
	}
	free(text);
	for (i = 0; i < NSRC; i++)
		free(s.text[i]);
	free(s.note);
	return 0;
}

/* The net source: two reads of the counters, the media, older snapshots. */
static void
test_net(void)
{
	struct snap s;
	struct model *m;
	struct netif *f;
	struct node *n;
	const struct ifcount *c;
	struct ifrate r;
	size_t i;

	memset(&s, 0, sizeof(s));
	s.text[SRC_DMESG_BOOT] = xstrdup(
	    "OpenBSD 8.0 (GENERIC.MP) #1: Mon Dec  7 14:23:53 MST 2026\n"
	    "mainbus0 at root\n"
	    "pci0 at mainbus0 bus 0\n"
	    "em0 at pci0 dev 31 function 6 \"Intel I219-V\" rev 0x31: msi, address (hidden)\n"
	    "igc0 at pci0 dev 0 function 0 \"Intel I225-V\" rev 0x03, msix, 4 queues, address (hidden)\n");
	/* 2 seconds apart; tun0 is in the second read only. */
	s.text[SRC_NET] = xstrdup(
	    "uptime 100.000\n"
	    "lo0\t\t\tup\tin 100 10 0 0\tout 100 10 0 0\tcoll 0\n"
	    "em0\t1000baseT full-duplex\tactive\tup\tin 1000000 900 5 1\t"
	    "out 20000 100 0 0\tcoll 0\tcan 100baseTX,1000baseT full-duplex,"
	    "2500baseT full-duplex\n"
	    "igc0\tnone\tno carrier\tup\tin 9000 90 0 0\tout 9000 90 0 0\tcoll 0\n"
	    "veb0\t\t\tup\tin 50 5 0 0\tout 50 5 0 0\tcoll 0\n"
	    "enc0\t\t\tdown\tin 0 0 0 0\tout 0 0 0 0\tcoll 0\n"
	    "uptime 102.000\n"
	    "lo0\t\t\tup\tin 100 10 0 0\tout 100 10 0 0\tcoll 0\n"
	    "em0\t1000baseT full-duplex\tactive\tup\tin 1500000 1300 7 1\t"
	    "out 30000 140 0 0\tcoll 0\tcan 100baseTX,1000baseT full-duplex,"
	    "2500baseT full-duplex\n"
	    "igc0\tnone\tno carrier\tup\tin 10 1 0 0\tout 10 1 0 0\tcoll 0\n"
	    "veb0\t\t\tup\tin 50 5 0 0\tout 50 5 0 0\tcoll 0\n"
	    "enc0\t\t\tdown\tin 0 0 0 0\tout 0 0 0 0\tcoll 0\n"
	    "tun0\t\t\tup\tin 64 1 0 0\tout 0 0 0 0\tcoll 0\n");
	m = model_build(&s);
	CHECK(m->nnetread == 2 && m->nnetif == 6);
	f = model_netif(m, "em0");
	CHECK(f != NULL && f->node == model_find(m, "em0") && f->up == 1);
	if (f != NULL) {
		EQ(f->media, "1000baseT full-duplex");
		EQ(f->status, "active");
		CHECK(f->can.n == 3 && f->in == 3);
		if (f->can.n == 3)
			EQ(f->can.v[2], "2500baseT full-duplex");
		/* Bits, not bytes: 500 000 bytes in 2 s are 2 Mb/s. */
		CHECK(netif_rate(m, f, NET_IN, &r) == 1);
		CHECK(r.bits == 2000000 && r.packets == 200 && r.errors == 1 &&
		    r.drops == 0);
		CHECK(netif_rate(m, f, NET_OUT, &r) == 1 && r.bits == 40000);
		c = netif_total(m, f, NET_IN);
		CHECK(c != NULL && c->bytes == 1500000 && c->errors == 7);
	}
	/* A counter that went back: no rate. */
	f = model_netif(m, "igc0");
	CHECK(f != NULL && netif_rate(m, f, NET_IN, &r) == 0 && r.bits == 0);
	/* Virtual: no device; up or down. */
	f = model_netif(m, "veb0");
	CHECK(f != NULL && f->node == NULL && f->up == 1 && f->media == NULL);
	f = model_netif(m, "enc0");
	CHECK(f != NULL && f->up == 0);
	/* In the second read only: counters, no rate. */
	f = model_netif(m, "tun0");
	CHECK(f != NULL && f->in == 2 && netif_rate(m, f, NET_IN, &r) == 0);
	CHECK(f != NULL && netif_total(m, f, NET_IN)->bytes == 64);
	/*
	 * The tree views: the first read only, no counters in the status,
	 * and the uptime line is not an interface.
	 */
	n = model_find(m, "em0");
	CHECK(n != NULL && n->isif);
	if (n != NULL)
		EQ(n->status, "active");
	CHECK(m->virt.n == 3);
	for (i = 0; i < m->virt.n; i++) {
		CHECK(strstr(m->virt.v[i], "uptime") == NULL);
		CHECK(strstr(m->virt.v[i], "\tup") == NULL);
	}
	if (m->virt.n == 3) {
		EQ(m->virt.v[0], "lo0");
		EQ(m->virt.v[1], "veb0");
	}
	model_free(m);
	free(s.text[SRC_NET]);

	/* An older snapshot: name, media, status; no uptime, no counters. */
	s.text[SRC_NET] = xstrdup(
	    "lo0\n"
	    "em0\t1000baseT full-duplex\tactive\n");
	m = model_build(&s);
	CHECK(m->nnetread == 1 && m->nnetif == 2);
	f = model_netif(m, "em0");
	CHECK(f != NULL && f->up == -1 && f->in == 0 && f->can.n == 0);
	CHECK(f != NULL && netif_total(m, f, NET_IN) == NULL);
	CHECK(f != NULL && netif_rate(m, f, NET_IN, &r) == 0);
	if (f != NULL)
		EQ(f->media, "1000baseT full-duplex");
	n = model_find(m, "em0");
	if (n != NULL)
		EQ(n->status, "active");
	model_free(m);
	for (i = 0; i < NSRC; i++)
		free(s.text[i]);
}

/* The Network tab: rows, groups, the link, bits, bars and the words. */
static void
test_net_tab(void)
{
	struct snap s;
	struct model *m;
	struct nrow *r;
	struct lines w = { 0 };
	struct netif *f;
	char *t, pg[32];
	size_t n, i;

	CHECK(media_speed("1000baseT full-duplex") == 1000);
	CHECK(media_speed("2500baseT") == 2500);
	CHECK(media_speed("10GbaseT") == 10000);
	CHECK(media_speed("100baseTX") == 100);
	CHECK(media_speed("HE-MCS9") == 0 && media_speed("autoselect") == 0);
	CHECK(media_speed(NULL) == 0);
	t = fmt_bits(11900000, 0);
	EQ(t, "12M");
	free(t);
	t = fmt_bits(1020000, 1);
	EQ(t, "1.0 Mb/s");
	free(t);
	t = fmt_bits(512000, 0);
	EQ(t, "512k");
	free(t);
	t = fmt_bits(640, 1);
	EQ(t, "640 b/s");
	free(t);
	t = fmt_bits(2.5e9, 0);
	EQ(t, "2.5G");
	free(t);
	/* 1 cell from 1 kb/s, 1 more for 10 times: 1 Gb/s is 7 cells. */
	t = bits_bar(500, 8);
	EQ(t, BAR_CELL);
	free(t);
	t = bits_bar(1e9, 8);
	CHECK(strlen(t) == 7);
	free(t);
	t = bits_bar(1e12, 8);
	CHECK(strlen(t) == 8);
	free(t);
	t = bits_bar(0, 8);
	EQ(t, "");
	free(t);
	net_page("veb0", pg, sizeof(pg));
	EQ(pg, "veb");

	memset(&s, 0, sizeof(s));
	s.text[SRC_DMESG_BOOT] = xstrdup(
	    "OpenBSD 8.0 (GENERIC.MP) #1: Mon Dec  7 14:23:53 MST 2026\n"
	    "mainbus0 at root\n"
	    "pci0 at mainbus0 bus 0\n"
	    "em0 at pci0 dev 31 function 6 \"Intel I219-V\" rev 0x31: msi, address (hidden)\n"
	    "igc0 at pci0 dev 0 function 0 \"Intel I225-V\" rev 0x03, msix, 4 queues, address (hidden)\n"
	    "re0 at pci0 dev 1 function 0 \"Realtek 8168\" rev 0x15: msi, address (hidden)\n"
	    "rgephy0 at re0 phy 7: RTL8169S/8110S/8211 PHY, rev. 5\n"
	    "iwx0 at pci0 dev 20 function 3 \"Intel Wi-Fi 6 AX201\" rev 0x01, msix\n");
	/*
	 * igc0 links at 1000baseT and can do 2500baseT; re0 is half duplex;
	 * em0 has errors; veb0 moves traffic, pflog0 none; lo0 is down.
	 */
	s.text[SRC_NET] = xstrdup(
	    "uptime 10.000\n"
	    "em0\t1000baseT full-duplex\tactive\tup\tin 1000 10 2 0\t"
	    "out 1000 10 0 0\tcoll 0\n"
	    "igc0\t1000baseT full-duplex\tactive\tup\tin 0 0 0 0\t"
	    "out 0 0 0 0\tcoll 0\tcan 1000baseT full-duplex,2500baseT full-duplex\n"
	    "re0\t100baseTX half-duplex\tactive\tup\tin 50 1 0 0\t"
	    "out 50 1 0 0\tcoll 9\n"
	    "iwx0\tnone\tno carrier\tup\tin 0 0 0 0\tout 0 0 0 0\tcoll 0\n"
	    "lo0\t\t\tdown\tin 0 0 0 0\tout 0 0 0 0\tcoll 0\n"
	    "pflog0\t\t\tup\tin 0 0 0 0\tout 0 0 0 0\tcoll 0\n"
	    "veb0\t\t\tup\tin 100 1 0 0\tout 100 1 0 0\tcoll 0\n"
	    "uptime 11.000\n"
	    "em0\t1000baseT full-duplex\tactive\tup\tin 2000 20 2 0\t"
	    "out 1100 11 0 0\tcoll 0\n"
	    "igc0\t1000baseT full-duplex\tactive\tup\tin 125000 100 0 0\t"
	    "out 0 0 0 0\tcoll 0\tcan 1000baseT full-duplex,2500baseT full-duplex\n"
	    "re0\t100baseTX half-duplex\tactive\tup\tin 50 1 0 0\t"
	    "out 50 1 0 0\tcoll 9\n"
	    "iwx0\tnone\tno carrier\tup\tin 0 0 0 0\tout 0 0 0 0\tcoll 0\n"
	    "lo0\t\t\tdown\tin 0 0 0 0\tout 0 0 0 0\tcoll 0\n"
	    "pflog0\t\t\tup\tin 0 0 0 0\tout 0 0 0 0\tcoll 0\n"
	    "veb0\t\t\tup\tin 300 3 0 0\tout 100 1 0 0\tcoll 0\n");
	m = model_build(&s);
	n = net_rows(m, &r);
	CHECK(n == 7);
	/* The cards, the busiest now first; then veb0; then the idle ones. */
	net_sort(r, n, 0);
	if (n == 7) {
		EQ(r[0].name, "igc0");
		EQ(r[1].name, "em0");
		CHECK(!r[0].virt && !r[3].virt && r[4].virt && !r[4].idle);
		EQ(r[4].name, "veb0");
		CHECK(r[5].idle && r[6].idle);
		CHECK(r[0].hasnow && r[0].now[NET_IN].bits == 1000000);
	}
	/* By the bytes since boot: igc0 has the most, then em0. */
	net_sort(r, n, 1);
	if (n == 7) {
		EQ(r[0].name, "igc0");
		EQ(r[1].name, "em0");
	}
	free(r);
	f = model_netif(m, "igc0");
	t = net_link(f);
	EQ(t, "1G full");
	free(t);
	net_words(m, f, NULL, 0, &w);
	CHECK(w.n == 2);
	if (w.n == 2) {
		EQ(w.v[0], "The link is at 1000baseT, and the card can do "
		    "2500baseT. The cable, or the port at the other end, sets the "
		    "speed.");
		EQ(w.v[1], "No errors or drops since boot.");
	}
	lines_free(&w);
	f = model_netif(m, "re0");
	t = net_link(f);
	EQ(t, "100M half");
	free(t);
	net_words(m, f, NULL, 0, &w);
	CHECK(w.n >= 1 && strcmp(w.v[0], "Half duplex: the other end may not "
	    "negotiate. Collisions since boot: 9.") == 0);
	lines_free(&w);
	f = model_netif(m, "iwx0");
	t = net_link(f);
	EQ(t, "no carrier");
	free(t);
	net_words(m, f, NULL, 0, &w);
	CHECK(w.n >= 1 && strcmp(w.v[0], "No carrier: no cable, or the other "
	    "end is off.") == 0);
	lines_free(&w);
	f = model_netif(m, "em0");
	{
		struct ifrate now[2];

		memset(now, 0, sizeof(now));
		net_words(m, f, now, 1, &w);
		CHECK(w.n == 1);
		if (w.n == 1)
			EQ(w.v[0], "Since boot: 2 input errors.");
		lines_free(&w);
	}
	f = model_netif(m, "lo0");
	t = net_link(f);
	EQ(t, "down");
	free(t);
	net_words(m, f, NULL, 0, &w);
	CHECK(w.n >= 2);
	if (w.n >= 2) {
		EQ(w.v[0], "The loopback interface: the traffic of the machine to "
		    "itself.");
		EQ(w.v[1], "The interface is down.");
	}
	lines_free(&w);
	model_free(m);
	free(s.text[SRC_NET]);

	/* A dmesg file: the cards by their address, and iwx0; not the PHY. */
	s.text[SRC_NET] = NULL;
	m = model_build(&s);
	n = net_rows(m, &r);
	CHECK(n == 4);
	for (i = 0; i < n; i++) {
		CHECK(r[i].f == NULL && strcmp(r[i].name, "rgephy0") != 0);
	}
	free(r);
	model_free(m);
	for (i = 0; i < NSRC; i++)
		free(s.text[i]);
}

int
main(int argc, char *argv[])
{
	if (argc >= 3 && strcmp(argv[1], "-q") == 0)
		return qr_samples(argv[2], argc > 3 ? argv[3] : NULL);
	glyphs_init(1);
	test_names();
	test_shapes();
	test_join();
	test_hide();
	test_formats();
	test_sources();
	test_manual();
	test_dmesg_file();
	test_explain();
	test_interrupts();
	test_net();
	test_net_tab();
	test_pci();
	test_qr();
	if (failures) {
		fprintf(stderr, "unit tests: %d of %d checks failed\n", failures,
		    checks);
		return 1;
	}
	printf("unit tests passed: %d checks\n", checks);
	return 0;
}

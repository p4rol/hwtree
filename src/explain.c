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
 * What the boot messages of a device mean, for the e key of the screen:
 * each part of its attach line and of the lines after it, the features of
 * a CPU, and the tables of ACPI.
 *
 * explain_node() gives items, one a line, each with a tag first:
 *   K  a line of the kernel
 *   H  a heading
 *   T  a term, a tab, and what it means
 *   P  a sentence
 * and "" for a gap.  explain_layout() makes them lines of a width.  The
 * words are hwtree's own, and plain ASCII.
 */

#include <sys/types.h>

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hwtree.h"

/* Items */

static void
gap(struct lines *o)
{
	if (o->n > 0 && *o->v[o->n - 1] != '\0')
		lines_add(o, xstrdup(""));
}

static void
kline(struct lines *o, const char *s)
{
	lines_add(o, xasprintf("K%s", s));
}

static void
heading(struct lines *o, const char *s)
{
	gap(o);
	lines_add(o, xasprintf("H%s", s));
}

/* A term and what it means; the text is the caller's, and is freed. */
static void
term(struct lines *o, const char *t, char *text)
{
	lines_add(o, xasprintf("T%s\t%s", t, text));
	free(text);
}

static void
para(struct lines *o, char *text)
{
	lines_add(o, xasprintf("P%s", text));
	free(text);
}

/* The words that no rule explains, said once after a line. */
static void
unknown(struct lines *o, struct lines *words)
{
	struct buf b = { 0 };
	size_t i;

	if (words->n == 0)
		return;
	for (i = 0; i < words->n; i++)
		buf_printf(&b, "%s%s", i ? ", " : "", words->v[i]);
	para(o, xasprintf("hwtree has no words for: %s", b.s));
	free(b.s);
	lines_free(words);
}

/* t is all of the format f, which takes one or two ints; pk is local. */
#define PAT1(t, f, a)	(pk = -1, sscanf((t), f "%n", (a), &pk) == 1 && \
			    pk == (int)strlen(t))
#define PAT2(t, f, a, b) (pk = -1, sscanf((t), f "%n", (a), (b), &pk) == 2 && \
			    pk == (int)strlen(t))

/* An ACPI name: "LID0", "PWRB", "GFX0". */
static int
pat_acpiname(const char *t)
{
	size_t i;

	if (strlen(t) != 4 || !isupper((unsigned char)t[0]))
		return 0;
	for (i = 1; i < 4; i++)
		if (!isupper((unsigned char)t[i]) && !isdigit((unsigned char)t[i]) &&
		    t[i] != '_')
			return 0;
	return 1;
}

/* The parent of a device */

static const struct {
	const char *driver, *text;
} buses[] = {
	{ "isa", "the ISA bus, the old bus of the PC, for the keyboard "
	    "controller and the speaker" },
	{ "uhub", "a USB hub" },
	{ "scsibus", "a SCSI bus: the disks of SATA, NVMe, USB and softraid "
	    "attach to one" },
	{ "acpi", "ACPI: the tables of the firmware name this device" },
	{ "bios", "the firmware, BIOS or UEFI" },
	{ "iic", "an I2C bus, a slow bus for small chips" },
	{ "simplebus", "a bus that the device tree of the firmware describes" },
	{ "mainbus", "mainbus0, the root of the tree" },
};

static char *
parent_text(const struct model *m, const struct node *n)
{
	const struct node *p = n->parent;
	const struct mdrv *d;
	size_t i;

	if (p == NULL || p->driver == NULL)
		return xasprintf("its parent: %s", n->pname);
	if (strcmp(p->driver, "pci") == 0)
		return xasprintf("its parent: PCI bus %d", p->unit);
	if (strcmp(p->driver, "usb") == 0)
		return xasprintf("its parent: USB bus %d", p->unit);
	for (i = 0; i < sizeof(buses) / sizeof(buses[0]); i++)
		if (strcmp(p->driver, buses[i].driver) == 0)
			return xasprintf("its parent: %s", buses[i].text);
	if ((d = model_manual(m, p->driver)) != NULL)
		return xasprintf("its parent: %s, %s", n->pname, d->desc);
	return xasprintf("its parent: %s", n->pname);
}

/* The place of a device on its parent: "dev 23 function 0" */

static void
explain_loc(struct lines *o, const struct node *n, const char *loc,
    struct lines *unk)
{
	struct lines w = { 0 };
	char *s = xstrdup(loc), *tok, *last, *t;
	const char *pd = n->parent && n->parent->driver ? n->parent->driver : "";
	size_t i;

	for (tok = strtok_r(s, " ", &last); tok != NULL;
	    tok = strtok_r(NULL, " ", &last))
		lines_add(&w, xstrdup(tok));
	free(s);
	for (i = 0; i < w.n; i++) {
		const char *k = w.v[i], *v = i + 1 < w.n ? w.v[i + 1] : NULL;

		if (strcmp(k, "dev") == 0 && v != NULL && i + 3 < w.n &&
		    strcmp(w.v[i + 2], "function") == 0) {
			t = xasprintf("dev %s function %s", v, w.v[i + 3]);
			term(o, t, xasprintf("its address on the PCI bus: device %s, "
			    "function %s of that device", v, w.v[i + 3]));
			free(t);
			i += 3;
		} else if (strcmp(k, "targ") == 0 && v != NULL && i + 3 < w.n &&
		    strcmp(w.v[i + 2], "lun") == 0) {
			t = xasprintf("targ %s lun %s", v, w.v[i + 3]);
			term(o, t, xasprintf("its place on the bus: target %s, "
			    "logical unit %s", v, w.v[i + 3]));
			free(t);
			i += 3;
		} else if (strcmp(k, "configuration") == 0 && v != NULL &&
		    i + 3 < w.n && strcmp(w.v[i + 2], "interface") == 0) {
			t = xasprintf("configuration %s interface %s", v, w.v[i + 3]);
			term(o, t, xstrdup("the configuration and the interface "
			    "of the USB device that the driver uses"));
			free(t);
			i += 3;
		} else if (strcmp(k, "channel") == 0 && v != NULL && i + 3 < w.n &&
		    strcmp(w.v[i + 2], "drive") == 0) {
			t = xasprintf("channel %s drive %s", v, w.v[i + 3]);
			term(o, t, xstrdup("its place on the IDE controller"));
			free(t);
			i += 3;
		} else if (strcmp(k, "drq") == 0 && v != NULL) {
			t = xasprintf("drq %s", v);
			term(o, t, xstrdup("its DMA channel on the ISA bus"));
			free(t);
			i++;
		} else if (strcmp(k, "reportid") == 0 && v != NULL) {
			t = xasprintf("reportid %s", v);
			term(o, t, xstrdup("the report of the HID device that the "
			    "driver reads"));
			free(t);
			i++;
		} else if (strcmp(k, "drive") == 0 && v != NULL) {
			t = xasprintf("drive %s", v);
			term(o, t, xasprintf("drive %s of the controller", v));
			free(t);
			i++;
		} else if (strcmp(k, "port") == 0 && v != NULL) {
			t = xasprintf("port %s", v);
			if (starts(v, "0x") && strchr(v, '/') != NULL)
				term(o, t, xasprintf("its I/O ports: %s from %.*s",
				    strchr(v, '/') + 1, (int)(strchr(v, '/') - v), v));
			else if (starts(v, "0x"))
				term(o, t, xstrdup("its I/O port"));
			else if (strcmp(pd, "uhub") == 0)
				term(o, t, xasprintf("port %s of the hub", v));
			else
				term(o, t, xasprintf("port %s of its parent", v));
			free(t);
			i++;
		} else if ((strcmp(k, "bus") == 0 || strcmp(k, "irq") == 0 ||
		    strcmp(k, "addr") == 0 || strcmp(k, "phy") == 0 ||
		    strcmp(k, "mux") == 0 || strcmp(k, "portno") == 0 ||
		    strcmp(k, "slot") == 0) && v != NULL) {
			t = xasprintf("%s %s", k, v);
			if (strcmp(k, "bus") == 0)
				term(o, t, xstrdup("the number of this PCI bus"));
			else if (strcmp(k, "irq") == 0)
				term(o, t, xasprintf("its interrupt line %s", v));
			else if (strcmp(k, "addr") == 0 && strcmp(pd, "iic") == 0)
				term(o, t, xstrdup("its address on the I2C bus"));
			else if (strcmp(k, "addr") == 0 && starts(v, "0x"))
				term(o, t, xstrdup("its address in memory"));
			else if (strcmp(k, "addr") == 0)
				term(o, t, xstrdup("its address on its parent"));
			else if (strcmp(k, "phy") == 0)
				term(o, t, xstrdup("the address of the chip of the "
				    "link (PHY) on the interface"));
			else if (strcmp(k, "mux") == 0)
				term(o, t, xstrdup("its group of input devices "
				    "(wsmux): the console reads all of a group"));
			else if (strcmp(k, "portno") == 0)
				term(o, t, xasprintf("serial port %s of the device", v));
			else
				term(o, t, xasprintf("slot %s of its parent", v));
			free(t);
			i++;
		} else if (strcmp(pd, "acpi") == 0 && pat_acpiname(k)) {
			term(o, k, xstrdup("its name in the ACPI tables"));
		} else if (strcmp(k, "(kbd") == 0 && v != NULL &&
		    strcmp(v, "slot)") == 0) {
			term(o, "(kbd slot)", xstrdup("the keyboard port of the "
			    "controller"));
			i++;
		} else if (strcmp(k, "(aux") == 0 && v != NULL &&
		    strcmp(v, "slot)") == 0) {
			term(o, "(aux slot)", xstrdup("the mouse port of the "
			    "controller"));
			i++;
		} else
			lines_add(unk, xstrdup(k));
	}
	lines_free(&w);
}

/* The parts after the name: "rev 0x31", "rev 3.00/1.00 addr 1" */
static void
explain_post(struct lines *o, const char *post, struct lines *unk)
{
	struct lines w = { 0 };
	char *s = xstrdup(post), *tok, *last, *t;
	size_t i;

	for (tok = strtok_r(s, " ", &last); tok != NULL;
	    tok = strtok_r(NULL, " ", &last))
		lines_add(&w, xstrdup(tok));
	free(s);
	for (i = 0; i < w.n; i++) {
		const char *v = i + 1 < w.n ? w.v[i + 1] : NULL;

		if (strcmp(w.v[i], "rev") == 0 && v != NULL) {
			t = xasprintf("rev %s", v);
			term(o, t, xstrdup(strchr(v, '/') != NULL ?
			    "the version of USB that the device speaks, then the "
			    "version of the device" : "the revision of the chip"));
			free(t);
			i++;
		} else if (strcmp(w.v[i], "addr") == 0 && v != NULL) {
			t = xasprintf("addr %s", v);
			term(o, t, xstrdup("its address on the USB bus"));
			free(t);
			i++;
		} else
			lines_add(unk, xstrdup(w.v[i]));
	}
	lines_free(&w);
}

/* The standards whose version a device gives: "AHCI 1.3.1" */
static const struct {
	const char *name, *text;
} standards[] = {
	{ "AHCI", "the version of AHCI, the standard for SATA controllers" },
	{ "xHCI", "the version of xHCI, the standard for USB 3 controllers" },
	{ "EHCI", "the version of EHCI, the standard for USB 2 controllers" },
	{ "OHCI", "the version of OHCI, a standard for USB 1 controllers" },
	{ "UHCI", "the version of UHCI, a standard for USB 1 controllers" },
	{ "NVMe", "the version of NVMe, the standard for disks on PCI Express" },
	{ "ACPI", "the version of ACPI, the tables in which the firmware "
	    "describes the machine" },
	{ "UEFI", "the version of UEFI, the standard for the firmware" },
	{ "PSCI", "the version of PSCI, with which the firmware starts and "
	    "stops the CPUs of an arm64 machine" },
	{ "SMCCC", "the version of the calling convention of the arm64 "
	    "firmware" },
	{ "SDHC", "the version of SDHC, the standard for SD card controllers" },
};

/* Splits a detail at ", " but not in <...> or (...): one item a part. */
static void
split_detail(const char *s, struct lines *out)
{
	struct buf b = { 0 };
	int depth = 0;

	buf_add(&b, "");
	for (; *s != '\0'; s++) {
		if (*s == '<' || *s == '(')
			depth++;
		else if ((*s == '>' || *s == ')') && depth > 0)
			depth--;
		if (depth == 0 && *s == ',' && s[1] == ' ') {
			lines_add(out, buf_take(&b));
			memset(&b, 0, sizeof(b));
			buf_add(&b, "");
			s++;
			continue;
		}
		/* "<ATA, X, 1.0> naa.5002": the name of the disk is apart. */
		if (depth == 0 && *s == ' ' && b.len > 0 && b.s[b.len - 1] == '>') {
			lines_add(out, buf_take(&b));
			memset(&b, 0, sizeof(b));
			buf_add(&b, "");
			continue;
		}
		buf_addn(&b, s, 1);
	}
	if (b.len > 0)
		lines_add(out, buf_take(&b));
	else
		free(b.s);
}

/* What a part of the detail of an attach line means, or NULL. */
static char *
detail_text(const struct node *n, const char *t)
{
	int pk;
	const char *drv = n->driver ? n->driver : "";
	char *mod;
	int a, b;
	size_t i;

	if (strcmp(t, "msi") == 0)
		return xstrdup("it signals interrupts with messages (MSI), not on "
		    "a wire that other devices share");
	if (strcmp(t, "msix") == 0)
		return xstrdup("MSI-X: interrupts as messages, one for each queue "
		    "of work");
	if (PAT2(t, "apic %d int %d", &a, &b))
		return xasprintf("its interrupt comes on pin %d of the I/O APIC "
		    "with ID %d", b, a);
	if (PAT1(t, "irq %d", &a))
		return xasprintf("its interrupt line %d", a);
	if (PAT1(t, "%d queues", &a))
		return xasprintf("%d queues for packets, so that more than one "
		    "CPU can serve the interface", a);
	if (starts(t, "address "))
		return xstrdup("the MAC address of the interface");
	if (PAT1(t, "%d targets", &a))
		return xasprintf("the bus has room for %d device%s", a,
		    a == 1 ? "" : "s");
	if (PAT1(t, "%d Hz", &a) || PAT1(t, "%d kHz", &a))
		return xstrdup("the rate of its counter");
	if (PAT1(t, "%d bits", &a))
		return xstrdup("the width of its counter");
	if (PAT1(t, "%d pins", &a))
		return xasprintf("%d interrupt lines (pins)", a);
	if (PAT1(t, "version %d", &a))
		return xstrdup("the version of the chip");
	if (starts(t, "apid ") && strstr(t, " pa ") != NULL)
		return xstrdup("its ID, and its address in memory");
	if (PAT1(t, "apid %d", &a))
		return xstrdup("the ID of the local APIC of the CPU: each CPU has "
		    "an interrupt controller of its own");
	if (strcmp(t, "(boot processor)") == 0)
		return xstrdup("the CPU that starts the machine");
	if (strcmp(t, "(application processor)") == 0)
		return xstrdup("a CPU that the boot processor starts");
	if (strcmp(t, "(uniprocessor)") == 0)
		return xstrdup("the only CPU that this kernel uses");
	if (starts(t, "USB revision "))
		return xstrdup("the version of USB that the bus speaks");
	if (strcmp(t, "console keyboard") == 0)
		return xstrdup("the keyboard of the console");
	if (strcmp(t, "VMX/EPT") == 0 || strcmp(t, "SVM/RVI") == 0)
		return xstrdup("the CPU has the hardware for virtual machines that "
		    "vmm(4) needs");
	if (pat_acpiname(t)) {
		if (strcmp(drv, "acpibtn") == 0)
			return xasprintf("its name in the ACPI tables%s", starts(t,
			    "LID") ? ": the lid" : starts(t, "SLPB") ?
			    ": the sleep button" : starts(t, "PWRB") ?
			    ": the power button" : "");
		return xstrdup("its name in the ACPI tables");
	}
	if (starts(t, "resource for "))
		return xasprintf("a power resource of ACPI: it turns the power of "
		    "%s on and off", t + strlen("resource for "));
	if (strcmp(t, "AC unit online") == 0)
		return xstrdup("the AC adapter is connected");
	if (strcmp(t, "AC unit offline") == 0)
		return xstrdup("the AC adapter is not connected");
	if (strstr(t, " model \"") != NULL && strstr(t, " type ") != NULL)
		return xstrdup("the battery: its name in ACPI, its model, serial "
		    "number and kind (LiP: lithium polymer, LION: lithium ion), "
		    "and its maker");
	if (t[0] == 'C' && isdigit((unsigned char)t[1]) && t[2] == '(')
		return xasprintf("idle state C%c of the CPU: in brackets, its "
		    "power, the time in microseconds to wake from it, and how the "
		    "CPU goes in it", t[1]);
	if (strcmp(t, "PSS") == 0)
		return xstrdup("the firmware gives the speeds of the CPU, which "
		    "apmd(8) uses");
	if (strcmp(t, "PC-AT compat") == 0)
		return xstrdup("the machine also has the old interrupt "
		    "controllers of the PC/AT");
	if (sscanf(t, "bus %d (%*[^)])", &a) == 1 && t[strlen(t) - 1] == ')')
		return xasprintf("the interrupt routes of PCI bus %d, with the "
		    "name of the bus in ACPI", a);
	if (strcmp(t, "removable") == 0)
		return xstrdup("the disk can be taken out");
	if (PAT1(t, "%d buttons", &a))
		return xasprintf("the mouse has %d buttons", a);
	if (strcmp(t, "Z dir") == 0)
		return xstrdup("the mouse has a wheel");
	if (strcmp(t, "Z and W dir") == 0)
		return xstrdup("the mouse has a wheel that also turns to the "
		    "sides");
	if (PAT1(t, "initiator %d", &a))
		return xstrdup("the number of the controller itself on the bus");
	if (strcmp(t, "console") == 0)
		return xstrdup("this is the console");
	if (PAT1(t, "rev %d", &a) || PAT1(t, "rev. %d", &a))
		return xstrdup("the revision of the chip");
	if (PAT1(t, "%d byte fifo", &a))
		return xasprintf("a buffer of %d bytes for the characters", a);
	if (strstr(t, " PHY") != NULL && strstr(t, "base") != NULL)
		return xstrdup("the chip of the link (PHY), and the speeds that it "
		    "can do in Mb/s");
	if (strcmp(t + strlen(t) - (strlen(t) > 4 ? 4 : 0), " PHY") == 0)
		return xstrdup("the chip of the link (PHY)");
	if (PAT1(t, "%d MHz base clock", &a))
		return xstrdup("the clock of the controller");
	if (PAT1(t, "%d-bit", &a) && strcmp(drv, "sdmmc") == 0)
		return xasprintf("the bus to the card has %d lines for data", a);
	if (strcmp(t, "sd high-speed") == 0 || strcmp(t, "mmc high-speed") == 0)
		return xstrdup("it can run SD or MMC cards at their high speed");
	if (sscanf(t, "channel %d wired to compatibility", &a) == 1)
		return xasprintf("channel %d uses the fixed ports and interrupt of "
		    "the old PC", a);
	if (sscanf(t, "channel %d wired to native", &a) == 1)
		return xasprintf("channel %d uses ports and an interrupt from the "
		    "PCI bus", a);
	if (strcmp(drv, "pvbus") == 0 && strchr(t, ' ') == NULL)
		return xstrdup("the hypervisor that runs this machine: OpenBSD is "
		    "vmd(8)");
	if (starts(t, "ns8250") || starts(t, "ns16") || starts(t, "st16") ||
	    starts(t, "xr16"))
		return xstrdup("the kind of serial chip (UART)");
	if (strcmp(t, "no fifo") == 0)
		return xstrdup("the chip has no buffer for the characters");
	if (strcmp(t, "density unknown") == 0)
		return xstrdup("the kernel cannot tell the size of the floppy "
		    "disk");
	if (strcmp(t, "dma") == 0 || strcmp(t, "DMA") == 0)
		return xstrdup("it moves data to and from memory by itself (DMA)");
	if (sscanf(t, "%dx%d", &a, &b) == 2 && strchr(t, ' ') == NULL)
		return xstrdup("the size of the screen in pixels");
	if (PAT1(t, "%dbpp", &a))
		return xasprintf("%d bits for each pixel", a);
	if (t[0] == '"' && strcmp(drv, "simplebus") == 0)
		return xstrdup("its name in the device tree of the firmware");
	if (t[0] == '(' && strstr(t, " emulation)") != NULL)
		return xstrdup("the kind of screen, and the terminal that it works "
		    "like");
	if (starts(t, "using ") && strchr(t, ' ') == strrchr(t, ' '))
		return xasprintf("it uses %s", t + strlen("using "));
	if (PAT1(t, "%d queue", &a))
		return xstrdup("1 queue for packets");
	if (PAT1(t, "mtu %d", &a))
		return xasprintf("the largest packet is %d bytes", a);
	if (strcmp(t, "not present") == 0)
		return xstrdup("the firmware names it, but it is not there");
	if (t[0] == '<' && t[strlen(t) - 1] == '>' && starts(t, "<ATA, "))
		return xstrdup("what the disk says it is: its kind (ATA is SATA), "
		    "its model and the version of its firmware");
	if (t[0] == '<' && t[strlen(t) - 1] == '>' && strchr(t, ',') != NULL)
		return xstrdup("what the disk says it is: its maker, its model "
		    "and the version of its firmware");
	if (t[0] == '<' && t[strlen(t) - 1] == '>')
		return xstrdup("what the disk says it is");
	if (starts(t, "naa.") || starts(t, "eui."))
		return xstrdup("the world-wide name of the disk");
	if (starts(t, "SMBIOS rev. "))
		return xstrdup("the version of SMBIOS, the table of the hardware "
		    "that the firmware gives; where it is in memory; how many "
		    "entries it has");
	if (strcmp(drv, "spdmem") == 0 && (mod = memory_module(t)) != NULL) {
		const char *pc = strstr(t, "PC");
		char *r;

		if (pc != NULL && isdigit((unsigned char)pc[2]))
			r = xasprintf("a memory module, %s. %.*s gives its peak "
			    "rate in MB/s", mod, (int)strcspn(pc, " "), pc);
		else
			r = xasprintf("a memory module, %s", mod);
		free(mod);
		return r;
	}
	for (i = 0; i < sizeof(standards) / sizeof(standards[0]); i++) {
		size_t k = strlen(standards[i].name);

		if (strncmp(t, standards[i].name, k) == 0 && t[k] == ' ' &&
		    isdigit((unsigned char)t[k + 1]))
			return xstrdup(standards[i].text);
	}
	return NULL;
}

static void
explain_detail(struct lines *o, const struct node *n, const char *detail,
    struct lines *unk)
{
	struct lines parts = { 0 };
	size_t i;
	char *text;

	split_detail(detail, &parts);
	for (i = 0; i < parts.n; i++) {
		const char *t = parts.v[i];
		const char *open = strstr(t, " (");

		if ((text = detail_text(n, t)) != NULL) {
			term(o, t, text);
			continue;
		}
		/* "apid 0 (boot processor)": two parts. */
		if (open != NULL && t[strlen(t) - 1] == ')' && t[0] != '<') {
			char *base = xstrndup(t, open - t);

			if ((text = detail_text(n, base)) != NULL)
				term(o, base, text);
			else
				lines_add(unk, xstrdup(base));
			if ((text = detail_text(n, open + 1)) != NULL)
				term(o, open + 1, text);
			else
				lines_add(unk, xstrdup(open + 1));
			free(base);
			continue;
		}
		lines_add(unk, xstrdup(t));
	}
	lines_free(&parts);
}

/* The ACPI IDs of devices that have no driver: "PNP0C14" */
static const struct {
	const char *id, *text;
} acpi_ids[] = {
	{ "PNP0A03", "a PCI bus" },
	{ "PNP0A08", "a PCI Express bus" },
	{ "PNP0B00", "the clock of the machine (RTC)" },
	{ "PNP0C01", "the memory of the machine" },
	{ "PNP0C02", "resources of the board" },
	{ "PNP0C09", "the embedded controller" },
	{ "PNP0C0A", "a battery" },
	{ "PNP0C0B", "a fan" },
	{ "PNP0C0C", "the power button" },
	{ "PNP0C0D", "the lid" },
	{ "PNP0C0E", "the sleep button" },
	{ "PNP0C0F", "a link for PCI interrupts" },
	{ "PNP0C14", "Windows Management Instrumentation (WMI) of the firmware" },
	{ "PNP0103", "the event timer (HPET)" },
	{ "ACPI0003", "the AC adapter" },
};

static void
explain_attach(struct lines *o, const struct model *m, const struct node *n,
    const char *line)
{
	struct lines unk = { 0 };
	char *t;
	size_t i;

	kline(o, line);
	if (n->name != NULL)
		term(o, n->name, xasprintf("the device: driver %s, number %d",
		    n->driver, n->unit));
	else if (n->desc != NULL) {
		const char *text = NULL;

		for (i = 0; i < sizeof(acpi_ids) / sizeof(acpi_ids[0]); i++)
			if (strcmp(n->desc, acpi_ids[i].id) == 0)
				text = acpi_ids[i].text;
		t = xasprintf("\"%s\"", n->desc);
		if (text != NULL)
			term(o, t, xasprintf("an ACPI ID: %s", text));
		else if (n->parent && n->parent->driver &&
		    strcmp(n->parent->driver, "simplebus") == 0)
			term(o, t, xstrdup("its name in the device tree of the "
			    "firmware"));
		else if (n->parent && n->parent->driver &&
		    strcmp(n->parent->driver, "acpi") == 0)
			term(o, t, xstrdup("an ACPI ID: the kind of device, as "
			    "the firmware names it"));
		else
			term(o, t, xstrdup("the name of the device, from the "
			    "list of the kernel"));
		free(t);
	}
	if (n->name == NULL && n->post != NULL)
		explain_post(o, n->post, &unk);
	if (n->pname != NULL) {
		t = xasprintf("at %s", n->pname);
		term(o, t, parent_text(m, n));
		free(t);
	}
	if (n->loc != NULL && starts(n->loc, "TPM_ "))
		term(o, n->loc + strlen("TPM_ "), xstrdup("the version of the "
		    "TPM, how the kernel talks to it (CRB or TIS), where it is in "
		    "memory, its maker and its revision"));
	else if (n->loc != NULL && *n->loc != '\0')
		explain_loc(o, n, n->loc, &unk);
	if (n->name == NULL) {
		term(o, "not configured", xstrdup("no driver of this kernel "
		    "supports the device, so it does nothing"));
		unknown(o, &unk);
		return;
	}
	if (n->desc != NULL) {
		t = xasprintf("\"%s\"", n->desc);
		term(o, t, xstrdup(n->parent && n->parent->driver &&
		    strcmp(n->parent->driver, "pci") == 0 ?
		    "the name of the chip, from the list of PCI devices in the "
		    "kernel" : "the name of the device"));
		free(t);
	}
	if (n->post != NULL)
		explain_post(o, n->post, &unk);
	if (n->detail != NULL)
		explain_detail(o, n, n->detail, &unk);
	unknown(o, &unk);
}

/* The lines after the attach line: "ahci0: port 0: 6.0Gb/s" */
static void
explain_more(struct lines *o, const struct node *n, const char *t)
{
	int pk;
	char a1[16], *s;
	int a, b, c;
	long long mb, sectors;

	if (sscanf(t, "port %d: %d.%dGb/s", &a, &b, &c) == 3) {
		s = xasprintf("port %d", a);
		term(o, s, xasprintf("a disk on port %d, at the speed of SATA %d "
		    "(%d.%d Gb/s)", a, b >= 6 ? 3 : b >= 3 ? 2 : 1, b, c));
		free(s);
	} else if (PAT1(t, "PHY offline on port %d", &a)) {
		s = xasprintf("port %d", a);
		term(o, s, xasprintf("nothing is connected to port %d", a));
		free(s);
	} else if (sscanf(t, "%lldMB, %d bytes/sector, %lld sectors", &mb, &a,
	    &sectors) == 3) {
		char *size = fmt_size(sectors * a);

		s = xasprintf("%lldMB", mb);
		term(o, s, xasprintf("the size of the disk: %s", size));
		free(s);
		free(size);
		s = xasprintf("%d bytes/sector", a);
		term(o, s, xstrdup("the size of a sector, the smallest part that "
		    "the disk reads or writes"));
		free(s);
		if (strstr(t, ", thin") != NULL)
			term(o, "thin", xstrdup("the disk can be told which blocks "
			    "are free (TRIM)"));
	} else if (starts(t, "codecs: ")) {
		const char *u = strstr(t, ", using ");

		term(o, "codecs", u != NULL ?
		    xasprintf("the chips that change sound to signals and back; "
		    "the driver uses %s", u + strlen(", using ")) :
		    xstrdup("the chips that change sound to signals and back"));
	} else if (sscanf(t, "%dx%d, %dbpp", &a, &b, &c) == 3) {
		s = xasprintf("%dx%d, %dbpp", a, b, c);
		term(o, s, xasprintf("the size of the console in pixels, with %d "
		    "bits for each pixel", c));
		free(s);
	} else if (sscanf(t, "%d port%*[s] with %d removable", &a, &b) == 2) {
		s = xasprintf("%d ports", a);
		term(o, s, xasprintf("the hub has %d ports; %d of them are for "
		    "devices that can be unplugged", a, b));
		free(s);
		if (strstr(t, "self powered") != NULL)
			term(o, "self powered", xstrdup("the hub has its own power"));
		else if (strstr(t, "bus powered") != NULL)
			term(o, "bus powered", xstrdup("the hub takes its power from "
			    "the bus"));
	} else if (PAT1(t, "critical temperature is %d degC", &a)) {
		s = xasprintf("critical %d degC", a);
		term(o, s, xasprintf("at %d degC, the kernel turns the machine "
		    "off", a));
		free(s);
	} else if (sscanf(t, "addr 0x%15[0-9a-fA-F], bus %d-%d", a1, &a, &b) == 3) {
		term(o, "addr, bus", xasprintf("where the configuration space of "
		    "PCI Express is in memory, for buses %d to %d", a, b));
	} else if (strcmp(t, "msix shared") == 0) {
		term(o, t, xstrdup("one MSI-X interrupt for all its queues"));
	} else if (strcmp(t, "msix per-VQ") == 0) {
		term(o, t, xstrdup("an MSI-X interrupt for each of its queues"));
	} else if (PAT1(t, "irq %d", &a)) {
		term(o, t, xasprintf("its interrupt line %d", a));
	} else if (strcmp(t, "console") == 0) {
		term(o, t, xstrdup("the console is on this serial port"));
	} else if (strstr(t, ", firmware ") != NULL) {
		term(o, "firmware", xstrdup("the model of the disk, the version "
		    "of its firmware, and its serial number"));
	} else if (strstr(t, " volume attached as ") != NULL) {
		const char *as = strstr(t, " volume attached as ");

		s = xstrndup(t, as - t);
		term(o, s, xasprintf("a softraid volume of this kind: the kernel "
		    "shows it as the disk %s", as + strlen(" volume attached as ")));
		free(s);
	} else if (strstr(t, "-sector PIO") != NULL) {
		s = xstrndup(t, strcspn(t, ","));
		term(o, s, xstrdup("the disk moves this number of sectors in one "
		    "command"));
		free(s);
		if (strstr(t, "LBA48") != NULL)
			term(o, "LBA48", xstrdup("block addresses of 48 bits, for "
			    "disks over 128 GB"));
		else if (strstr(t, "LBA") != NULL)
			term(o, "LBA", xstrdup("block addresses, not the old "
			    "cylinders, heads and sectors"));
	} else if (starts(t, "screen ") && strstr(t, " added") != NULL) {
		s = xstrndup(t, strstr(t, " added") - t);
		term(o, s, xstrdup("more screens of the console: they work like "
		    "a vt100 terminal"));
		free(s);
	} else if (starts(t, "iclass ")) {
		term(o, "iclass", xstrdup("the USB class of the interface: 3 is "
		    "a human interface device (HID), such as a mouse or a "
		    "keyboard"));
	} else if (strcmp(n->driver ? n->driver : "", "efi") == 0 &&
	    strstr(t, " rev ") != NULL) {
		term(o, t, xstrdup("the maker and the revision of the UEFI "
		    "firmware"));
	} else if (strcmp(t, "detached") == 0 && n->name != NULL) {
		term(o, "detached", xstrdup("the device went away: it was "
		    "unplugged, or its driver stopped"));
	} else {
		/* The parts that an attach line can have: "msi, SKYLAKE". */
		struct lines parts = { 0 };
		size_t i;
		char *text;

		split_detail(t, &parts);
		for (i = 0; i < parts.n; i++)
			if ((text = detail_text(n, parts.v[i])) != NULL)
				term(o, parts.v[i], text);
		lines_free(&parts);
	}
}

/* The CPU */

static const struct {
	const char *group, *flags, *text;
} features[] = {
	{ "Security", "AES", "fast AES encryption" },
	{ "Security", "PCLMUL", "fast multiplication for AES-GCM and checksums" },
	{ "Security", "SHA", "fast SHA-1 and SHA-256" },
	{ "Security", "RDRAND RDSEED", "random numbers from the CPU" },
	{ "Security", "NXE", "memory that cannot run code (NX)" },
	{ "Security", "SMEP", "the kernel cannot run code in user memory" },
	{ "Security", "SMAP", "the kernel cannot read user memory by mistake" },
	{ "Security", "UMIP", "programs cannot read some tables of the system" },
	{ "Security", "IBT", "a defence against attacks that reuse code" },
	{ "Security", "MPX", "checks of the bounds of pointers" },
	{ "Security", "SMX", "Intel TXT: a measured start of the system" },
	{ "Security", "PKU", "protection keys for pages of memory" },
	{ "Security", "SGX", "enclaves: memory that the rest of the system "
	    "cannot read" },
	{ "Security", "IBRS IBPB STIBP SSBD MD_CLEAR L1DF SRBDS_CTRL RSBA "
	    "ARCH_CAP", "controls against Spectre, MDS and other attacks on what "
	    "the CPU guesses" },
	{ "Virtual machines", "VMX", "Intel VT-x: the hardware for virtual "
	    "machines that vmm(4) uses" },
	{ "Virtual machines", "SVM", "AMD-V: the hardware for virtual machines "
	    "that vmm(4) uses" },
	{ "Virtual machines", "HV", "a hypervisor runs this machine: the CPU is "
	    "virtual" },
	{ "Wide arithmetic", "MMX SSE SSE2 SSE3 SSSE3 SSE4.1 SSE4.2 AVX AVX2 "
	    "FMA3 F16C AVX512F AVX512DQ AVX512CD AVX512BW AVX512VL",
	    "one instruction works on many numbers at once: for media, "
	    "encryption and maths" },
	{ "Wide arithmetic", "FPU", "the unit for numbers with a decimal "
	    "point" },
	{ "Instructions", "POPCNT ABM BMI1 BMI2 ADX MOVBE",
	    "fast work on the bits of a number" },
	{ "Instructions", "CMOV LAHF FSGSBASE RDTSCP SEP",
	    "more instructions for programs and for system calls" },
	{ "Basics", "VME DE MSR SS FXSR", "features that every amd64 CPU "
	    "has" },
	{ "Power and time", "EST", "Enhanced SpeedStep: the speed follows the "
	    "load, as apmd(8) sets it" },
	{ "Power and time", "TSC TSC_ADJUST", "a counter of the clock cycles" },
	{ "Power and time", "ITSC", "the cycle counter keeps one rate in every "
	    "power state, so the kernel can use it as a clock" },
	{ "Power and time", "ARAT", "the APIC timer keeps running when the CPU "
	    "is idle" },
	{ "Power and time", "MWAIT", "an idle CPU can wait until memory "
	    "changes" },
	{ "Power and time", "DEADLINE", "the timer can fire at a set count of "
	    "the cycle counter" },
	{ "Power and time", "TM TM2 ACPI PBE", "thermal monitor: the CPU slows down when "
	    "it is too hot" },
	{ "Power and time", "SENSOR PTS", "a temperature sensor, which the "
	    "sensors show" },
	{ "Power and time", "EFFFREQ", "the CPU counts the speed that it "
	    "really runs at" },
	{ "Memory", "LONG", "64-bit mode: the amd64 machine" },
	{ "Memory", "PAGE1GB", "pages of memory of 1 GB" },
	{ "Memory", "PCID INVPCID", "the CPU keeps the maps of memory of each "
	    "program apart, which makes the defence against Meltdown cheaper" },
	{ "Memory", "PAE PSE PSE36 PGE PAT MTRR", "ways to map and to cache "
	    "pages of memory" },
	{ "Memory", "CX8 CX16", "an atomic compare and swap of 8 and 16 bytes" },
	{ "Memory", "CFLUSH CLFLUSHOPT CLWB", "writes cache lines back to "
	    "memory" },
	{ "Memory", "ERMS FSRM", "fast copies of memory" },
	{ "Memory", "HLE RTM TSXFA", "transactional memory (TSX)" },
	{ "Memory", "XSAVE XSAVEOPT XSAVEC XSAVES XGETBV1", "fast saves of "
	    "the registers of a program" },
	{ "Threads", "HTT", "the chip reports more than one logical CPU" },
	{ "Interrupts and errors", "APIC x2APIC xTPR", "a local interrupt "
	    "controller (APIC); x2APIC is its faster mode" },
	{ "Interrupts and errors", "MCE MCA", "machine check: the CPU reports "
	    "errors of the hardware" },
	{ "Debug", "DS DTES64 DS-CPL PT SDBG PDCM", "the CPU can record what it "
	    "does, for debuggers and profilers" },
};

/* The flags in the <...> of a line: "cpuid 1 edx=bfebfbff<FPU,VME>". */
static void
add_flags(struct lines *flags, const char *line)
{
	const char *p = line, *e;

	while ((p = strchr(p, '<')) != NULL && (e = strchr(p, '>')) != NULL) {
		char *s = xstrndup(p + 1, e - p - 1), *tok, *last;

		for (tok = strtok_r(s, ",", &last); tok != NULL;
		    tok = strtok_r(NULL, ",", &last))
			lines_add(flags, xstrdup(tok));
		free(s);
		p = e + 1;
	}
}

static int
in_words(const char *words, const char *w)
{
	size_t n = strlen(w);
	const char *p = words;

	while ((p = strstr(p, w)) != NULL) {
		if ((p == words || p[-1] == ' ') && (p[n] == ' ' || p[n] == '\0'))
			return 1;
		p += n;
	}
	return 0;
}

static int
has_line(const struct lines *l, const char *s)
{
	size_t i;

	for (i = 0; i < l->n; i++)
		if (strcmp(l->v[i], s) == 0)
			return 1;
	return 0;
}

static void
explain_features(struct lines *o, const struct lines *flags)
{
	struct buf b = { 0 };
	const char *group = NULL;
	size_t i, k, nk = 0;

	for (i = 0; i < sizeof(features) / sizeof(features[0]); i++) {
		struct buf t = { 0 };
		char *list = xstrdup(features[i].flags), *w, *last;

		buf_add(&t, "");
		for (w = strtok_r(list, " ", &last); w != NULL;
		    w = strtok_r(NULL, " ", &last))
			if (has_line(flags, w))
				buf_printf(&t, "%s%s", t.len ? " " : "", w);
		free(list);
		if (t.len > 0) {
			if (group == NULL || strcmp(group, features[i].group) != 0) {
				heading(o, features[i].group);
				group = features[i].group;
			}
			term(o, t.s, xstrdup(features[i].text));
		}
		free(t.s);
	}
	/* The flags that no entry names, once each. */
	buf_add(&b, "");
	for (i = 0; i < flags->n; i++) {
		const char *f = flags->v[i];
		int found = 0;

		for (k = 0; k < sizeof(features) / sizeof(features[0]); k++)
			if (in_words(features[k].flags, f))
				found = 1;
		for (k = 0; k < i; k++)
			if (strcmp(flags->v[k], f) == 0)
				found = 1;
		if (!found) {
			buf_printf(&b, "%s%s", nk ? " " : "", f);
			nk++;
		}
	}
	if (nk > 0) {
		heading(o, "Other features");
		para(o, xasprintf("%zu more, which hwtree has no words for: %s", nk,
		    b.s));
	}
	free(b.s);
}

/* The word of t that holds what, or NULL. */
static char *
token_at(const char *t, const char *what)
{
	const char *p = strstr(t, what), *a;

	if (p == NULL)
		return NULL;
	for (a = p; a > t && a[-1] != ' '; a--)
		;
	return xstrndup(a, strcspn(a, " ,"));
}

/* One line of a CPU: true if it explained it. */
static int
explain_cpu_line(struct lines *o, const char *line, const char *t,
    struct lines *flags)
{
	int pk;
	int a, b, c;
	char *s;
	const char *p;

	if (strchr(t, '<') != NULL && (starts(t, "cpuid ") || starts(t, "msr "))) {
		add_flags(flags, t);
		return 1;
	}
	if (strstr(t, " MHz, ") != NULL && !starts(t, "Enhanced")) {
		const char *mhz = strstr(t, " MHz, ");
		const char *c1 = strchr(t, ',');

		kline(o, line);
		s = xstrndup(t, c1 - t);
		term(o, s, xstrdup("the name of the CPU"));
		free(s);
		for (p = mhz; p > c1 && p[-1] != ' '; p--)
			;
		s = xstrndup(p, mhz + 4 - p);
		term(o, s, xstrdup("the speed that the kernel measured at boot"));
		free(s);
		p = mhz + strlen(" MHz, ");
		if (isxdigit((unsigned char)p[0]) && p[2] == '-') {
			s = xstrndup(p, strcspn(p, ","));
			term(o, s, xstrdup("the family, model and stepping of the "
			    "CPU, in hex"));
			free(s);
		}
		if ((p = strstr(t, "patch ")) != NULL)
			term(o, p, xstrdup("the version of the microcode, the "
			    "firmware in the CPU"));
		return 1;
	}
	if (strstr(t, "-cache") != NULL || strstr(t, " cache") != NULL) {
		kline(o, line);
		if (strstr(t, "D-cache") != NULL)
			term(o, "D-cache", xstrdup("the first cache (L1) for data"));
		if (strstr(t, "I-cache") != NULL)
			term(o, "I-cache", xstrdup("the first cache (L1) for code"));
		if (strstr(t, "L2 cache") != NULL)
			term(o, "L2 cache", xstrdup("the second cache, bigger and "
			    "slower"));
		if (strstr(t, "L3 cache") != NULL)
			term(o, "L3 cache", xstrdup("the third cache, which the cores "
			    "share"));
		if ((s = token_at(t, "b/line")) != NULL)
			term(o, s, xstrdup("memory moves to the cache in "
			    "blocks of this size"));
		free(s);
		if ((s = token_at(t, "-way")) != NULL)
			term(o, s, xstrdup("a block can go in this number of "
			    "places in the cache"));
		free(s);
		return 1;
	}
	if (starts(t, "cpuid a vers=")) {
		kline(o, line);
		term(o, "cpuid a", xstrdup("the counters of events in the CPU, "
		    "for profilers: their version, number and width"));
		return 1;
	}
	if (starts(t, "mwait ")) {
		kline(o, line);
		term(o, "mwait", xstrdup("how an idle CPU waits: the sizes that "
		    "it watches, and its idle states (C-states)"));
		return 1;
	}
	if (strcmp(t, "MELTDOWN") == 0) {
		kline(o, line);
		term(o, "MELTDOWN", xstrdup("this CPU is open to the Meltdown "
		    "attack, so the kernel keeps its memory in page tables of "
		    "its own"));
		return 1;
	}
	if (strstr(t, "VERW MDS") != NULL) {
		kline(o, line);
		term(o, "VERW MDS", xstrdup("the kernel clears the buffers of the "
		    "CPU, a defence against the MDS attacks"));
		return 1;
	}
	if (sscanf(t, "smt %d, core %d, package %d", &a, &b, &c) == 3) {
		kline(o, line);
		s = xasprintf("smt %d, core %d, package %d", a, b, c);
		term(o, s, xasprintf("its place: thread %d of core %d of chip %d",
		    a, b, c));
		free(s);
		if (strstr(t, "type P") != NULL)
			term(o, "type P", xstrdup("a core for performance"));
		else if (strstr(t, "type E") != NULL)
			term(o, "type E", xstrdup("a core for low power"));
		return 1;
	}
	if (PAT1(t, "apic clock running at %dMHz", &a)) {
		kline(o, line);
		term(o, "apic clock", xasprintf("the timer of its APIC runs at %d "
		    "MHz", a));
		return 1;
	}
	if (starts(t, "Enhanced SpeedStep ")) {
		kline(o, line);
		term(o, "speeds", xstrdup("the speeds that the CPU can run at, "
		    "which apmd(8) picks from"));
		return 1;
	}
	return 0;
}

/* ACPI */

static const struct {
	const char *name, *text;
} acpi_tables[] = {
	{ "DSDT", "the main table: the devices of the machine, and the code "
	    "(AML) that runs them" },
	{ "SSDT", "more AML code, which adds to the DSDT" },
	{ "FACP", "the fixed hardware: power button, sleep, reset" },
	{ "APIC", "the CPUs and the interrupt controllers" },
	{ "MCFG", "where the configuration space of PCI Express is in memory" },
	{ "HPET", "the event timer, acpihpet0" },
	{ "DMAR", "Intel VT-d: the IOMMU, which keeps devices to their own "
	    "memory" },
	{ "IVRS", "AMD-Vi: the IOMMU, which keeps devices to their own "
	    "memory" },
	{ "TCPA", "the log of the TPM 1.2 at boot" },
	{ "TPM2", "the TPM 2.0" },
	{ "BGRT", "the logo that the firmware shows at boot" },
	{ "FPDT", "the times of the steps of the firmware at boot" },
	{ "FIDT", "the identity of the build of the firmware" },
	{ "LPIT", "the low-power idle states of the machine" },
	{ "DBGP", "a debug port" },
	{ "DBG2", "the debug ports" },
	{ "UEFI", "data for UEFI" },
	{ "SLIC", "licence data for Windows" },
	{ "MSDM", "licence data for Windows" },
	{ "ASF!", "remote management through the network card (ASF)" },
	{ "WSMT", "the security of the system management code of the "
	    "firmware" },
	{ "ECDT", "the embedded controller, early in the boot" },
	{ "SRAT", "which memory and CPUs are near each other (NUMA)" },
	{ "SLIT", "the distances between the parts of a NUMA machine" },
	{ "SPCR", "the serial console of the firmware" },
	{ "BERT", "a record of hardware errors" },
	{ "ERST", "a store of hardware errors" },
	{ "EINJ", "a way to make hardware errors, for tests" },
	{ "HEST", "the sources of hardware errors" },
	{ "WDAT", "the watchdog timer" },
	{ "WDRT", "the watchdog timer" },
	{ "GTDT", "the timers of an arm64 machine" },
	{ "IORT", "the IOMMU of an arm64 machine" },
	{ "PPTT", "the layout of the CPUs: packages, cores and caches" },
	{ "SPMI", "the management controller (IPMI)" },
	{ "BOOT", "the boot flags of the firmware" },
	{ "SBST", "the battery" },
	{ "CSRT", "the resources of the chipset" },
	{ "NHLT", "the microphones and speakers of Intel audio" },
};

static void
explain_acpi_line(struct lines *o, const char *line, const char *t)
{
	struct lines unk = { 0 }, seen = { 0 };
	char *s, *w, *last;
	size_t i, k, count;

	if (starts(t, "sleep states ")) {
		kline(o, line);
		s = xstrdup(t + strlen("sleep states "));
		for (w = strtok_r(s, " ", &last); w != NULL;
		    w = strtok_r(NULL, " ", &last)) {
			const char *text = strcmp(w, "S0") == 0 ? "working" :
			    strcmp(w, "S1") == 0 ? "standby: the CPU stops" :
			    strcmp(w, "S2") == 0 ? "standby: the CPU is off" :
			    strcmp(w, "S3") == 0 ? "suspend to memory: zzz(8)" :
			    strcmp(w, "S4") == 0 ? "hibernate to disk: ZZZ(8)" :
			    strcmp(w, "S5") == 0 ? "off, by software" : NULL;

			if (text != NULL)
				term(o, w, xstrdup(text));
			else
				lines_add(&unk, xstrdup(w));
		}
		free(s);
		unknown(o, &unk);
	} else if (starts(t, "tables ")) {
		struct lines all = { 0 };

		kline(o, line);
		para(o, xstrdup("The tables in which the firmware describes the "
		    "machine:"));
		s = xstrdup(t + strlen("tables "));
		for (w = strtok_r(s, " ", &last); w != NULL;
		    w = strtok_r(NULL, " ", &last))
			lines_add(&all, xstrdup(w));
		free(s);
		for (i = 0; i < all.n; i++) {
			const char *name = all.v[i], *text = NULL;

			if (has_line(&seen, name))
				continue;
			lines_add(&seen, xstrdup(name));
			for (count = 0, k = 0; k < all.n; k++)
				if (strcmp(all.v[k], name) == 0)
					count++;
			for (k = 0; k < sizeof(acpi_tables) / sizeof(acpi_tables[0]);
			    k++)
				if (strcmp(acpi_tables[k].name, name) == 0)
					text = acpi_tables[k].text;
			if (text == NULL) {
				lines_add(&unk, xstrdup(name));
				continue;
			}
			if (count > 1) {
				s = xasprintf("%s (%zu)", name, count);
				term(o, s, xstrdup(text));
				free(s);
			} else
				term(o, name, xstrdup(text));
		}
		lines_free(&all);
		lines_free(&seen);
		unknown(o, &unk);
	} else if (starts(t, "wakeup devices ")) {
		kline(o, line);
		para(o, xstrdup("The devices that can wake the machine, by their "
		    "names in ACPI. In brackets: the deepest sleep state that "
		    "each one wakes the machine from."));
	} else
		kline(o, line);
}

/* bios0 */
static int
explain_bios_line(struct lines *o, const char *line, const char *t)
{
	if (starts(t, "vendor ") && strstr(t, " version ") != NULL) {
		kline(o, line);
		term(o, "vendor, version, date", xstrdup("the maker, the version "
		    "and the date of the firmware"));
		return 1;
	}
	if (strchr(t, ':') == NULL && strchr(t, '=') == NULL) {
		kline(o, line);
		term(o, t, xstrdup("the maker and the product of the machine"));
		return 1;
	}
	return 0;
}

/*
 * The items for one device: each of its boot messages, once, with what
 * its parts mean.
 */
void
explain_node(const struct model *m, const struct node *n, struct lines *out)
{
	struct lines flags = { 0 }, done = { 0 };
	const char *drv = n->driver ? n->driver : "";
	size_t i, plen = n->name ? strlen(n->name) : 0;
	int cpu = strcmp(drv, "cpu") == 0, acpi = n->name &&
	    strcmp(n->name, "acpi0") == 0, bios = strcmp(drv, "bios") == 0;

	if (n->name != NULL && strcmp(n->name, "mainbus0") == 0) {
		kline(out, n->raw.n > 0 ? n->raw.v[0] : "mainbus0 at root");
		term(out, "mainbus0", xstrdup("the root of the tree: the CPUs, "
		    "the firmware and the main buses attach to it"));
		if (n->detail != NULL)
			term(out, n->detail, xstrdup("the name of the machine, from "
			    "the device tree of the firmware"));
	}
	for (i = 0; i < n->raw.n; i++) {
		const char *line = n->raw.v[i], *rest;

		if (has_line(&done, line))
			continue;
		lines_add(&done, xstrdup(line));
		if (n->name != NULL && strcmp(n->name, "mainbus0") == 0 && i == 0)
			continue;
		gap(out);
		if (n->name == NULL || (strncmp(line, n->name, plen) == 0 &&
		    starts(line + plen, " at "))) {
			explain_attach(out, m, n, line);
			continue;
		}
		if (strncmp(line, n->name, plen) != 0) {
			kline(out, line);
			continue;
		}
		rest = line + plen;
		if (strcmp(rest, " detached") == 0) {
			kline(out, line);
			explain_more(out, n, "detached");
			continue;
		}
		if (!starts(rest, ": ")) {
			kline(out, line);
			continue;
		}
		rest += 2;
		if (cpu && explain_cpu_line(out, line, rest, &flags))
			continue;
		if (acpi) {
			explain_acpi_line(out, line, rest);
			continue;
		}
		if (bios && explain_bios_line(out, line, rest))
			continue;
		kline(out, line);
		explain_more(out, n, rest);
	}
	if (flags.n > 0) {
		size_t k, nf = 0;

		for (i = 0; i < flags.n; i++) {
			for (k = 0; k < i; k++)
				if (strcmp(flags.v[k], flags.v[i]) == 0)
					break;
			nf += k == i;
		}
		gap(out);
		para(out, xasprintf("The cpuid and msr lines give %zu features of "
		    "the CPU:", nf));
		explain_features(out, &flags);
	}
	lines_free(&flags);
	lines_free(&done);
}

/* Layout */

/*
 * Adds text in lines of at most width columns: the first line starts with
 * first, the others with indent blanks.  A word longer than a line stays
 * whole.
 */
static void
wrap(struct lines *out, const char *first, const char *text, int width,
    int indent)
{
	struct buf b = { 0 };
	const char *s = text;
	int fresh = 1;

	buf_add(&b, first);
	for (;;) {
		size_t n;

		while (*s == ' ')
			s++;
		if (*s == '\0')
			break;
		n = strcspn(s, " ");
		if (!fresh && (int)(u8width(b.s) + 1 + n) > width) {
			lines_add(out, buf_take(&b));
			buf_printf(&b, "%*s", indent, "");
			fresh = 1;
		}
		if (!fresh)
			buf_add(&b, " ");
		buf_addn(&b, s, n);
		s += n;
		fresh = 0;
	}
	lines_add(out, buf_take(&b));
}

#define TERMW	12	/* the column of the terms */

/* The items of explain_node() as lines of at most width columns. */
void
explain_layout(const struct lines *items, int width, struct lines *out)
{
	size_t i;
	char *pad;
	int tlen;

	if (width < TERMW + 12)
		width = TERMW + 12;
	for (i = 0; i < items->n; i++) {
		const char *it = items->v[i], *tab;

		switch (it[0]) {
		case 'K':
			wrap(out, "", it + 1, width, 2);
			break;
		case 'H':
			lines_add(out, xstrdup(it + 1));
			break;
		case 'P':
			wrap(out, "", it + 1, width, 0);
			break;
		case 'T':
			if ((tab = strchr(it, '\t')) == NULL)
				break;
			tlen = tab - it - 1;
			if (tlen <= TERMW - 3) {
				pad = xasprintf("  %.*s%*s", tlen, it + 1,
				    TERMW - 2 - tlen, "");
				wrap(out, pad, tab + 1, width, TERMW);
			} else {
				pad = xstrndup(it + 1, tlen);
				wrap(out, "  ", pad, width, 4);
				free(pad);
				pad = xasprintf("%*s", TERMW, "");
				wrap(out, pad, tab + 1, width, TERMW);
			}
			free(pad);
			break;
		default:
			lines_add(out, xstrdup(""));
			break;
		}
	}
}

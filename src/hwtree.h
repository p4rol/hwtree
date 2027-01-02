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

#ifndef HWTREE_H
#define HWTREE_H

#include <stddef.h>
#include <stdio.h>

#define HWTREE_VERSION	"1.15.0"

/* The sources of a snapshot, in the order of the files in it. */
enum src {
	SRC_DMESG_BOOT,		/* dmesg.boot: the boot messages */
	SRC_DMESG,		/* dmesg: the live message buffer */
	SRC_HW,			/* hw: sysctl hw and kern values */
	SRC_SENSORS,		/* sensors: as sysctl hw.sensors prints them */
	SRC_NET,		/* net: name, media, status */
	SRC_MOUNTS,		/* mounts: device, mount point, type */
	SRC_PCI,		/* pci: root only */
	SRC_USB,		/* usb: root or wheel only */
	SRC_DRIVERS,		/* drivers: driver, manual page, its NAME line */
	SRC_INTR,		/* interrupts: kern.intrcnt, as vmstat -i */
	NSRC
};

extern const char *const src_file[NSRC];

/* A snapshot: the text of each source, NULL when the source is missing. */
struct snap {
	char	*text[NSRC];
	int	 private;	/* read from a snapshot saved with -p */
	char	*note;		/* what hwtree did to a dmesg file, or NULL */
};

/* util.c */
void	*xmalloc(size_t);
void	*xcalloc(size_t, size_t);
void	*xreallocarray(void *, size_t, size_t);
char	*xstrdup(const char *);
char	*xstrndup(const char *, size_t);
char	*xasprintf(const char *, ...)
	    __attribute__((__format__ (printf, 1, 2)));

struct buf {
	char	*s;
	size_t	 len, cap;
};
void	 buf_add(struct buf *, const char *);
void	 buf_addn(struct buf *, const char *, size_t);
void	 buf_printf(struct buf *, const char *, ...)
	    __attribute__((__format__ (printf, 2, 3)));
char	*buf_take(struct buf *);

struct lines {
	char	**v;
	size_t	  n, cap;
};
void	 lines_add(struct lines *, char *);
void	 lines_split(struct lines *, const char *);
void	 lines_free(struct lines *);

int	 starts(const char *, const char *);
char	*trim(char *);
size_t	 u8width(const char *);
char	*u8cut(const char *, size_t, const char *);
void	 put_padded(struct buf *, const char *, size_t);
char	*fmt_size(long long);
void	 snap_free(struct snap *);
struct snap *snap_copy(const struct snap *);

/* Characters for the views: UTF-8 or ASCII. */
struct glyphs {
	const char *tee, *ell, *bar, *gap;	/* tree branches */
	const char *join;			/* between nodes of a chain */
	const char *open, *closed, *leaf;	/* screen tree marks */
	const char *sopen;			/* open, under a parent */
	const char *deg, *dash, *warn, *times, *dot, *more, *arrow;
	const char *h, *v, *tl, *tr, *bl, *br;	/* boxes */
	const char *sel;
	const char *sbranch, *slast, *sbar, *sleaf;	/* screen tree */
	const char *hh, *hv, *htl, *htr, *hbl, *hbr;	/* the box in focus */
};
extern const struct glyphs *G;
void	 glyphs_init(int);

/* source.c: the live system. */
struct live {
	int	 pci;		/* read PCI configuration space (root) */
	int	 usb;		/* read USB device information */
	int	 boot;		/* read /var/run/dmesg.boot */
};
void	 live_read(struct snap *, const struct live *);
char	*live_source(enum src);

/* snapshot.c */
int	 snap_load(struct snap *, const char *);
int	 snap_mkdir(const char *);
int	 snap_save(const struct snap *, const char *);

/* manual.c: the section 4 manuals of the drivers. */
#define MAN4DIR	"/usr/share/man/man4"
char	*man_text(const char *);
int	 man_header(const char *, struct lines *, char **);
char	*drivers_text(const struct snap *);
int	 man_heading(const char *);
int	 man_subheading(const char *, const char *);
void	 man_section(const struct lines *, const char *, struct lines *);
void	 man_links(const struct lines *, struct lines *);
/* A heading or a link in a manual, or a match of a search: bytes of a line. */
struct mstop {
	size_t	 line, off, len;
	int	 heading;
};
void	 man_overstrike(const char *, struct lines *, struct lines *);
size_t	 man_stops(const struct lines *, const struct lines *,
	    struct mstop **);
size_t	 man_matches(const struct lines *, const char *, struct mstop **);

/* hide.c */
void	 hide_snap(struct snap *);
char	*hide_text(enum src, const char *);

/* qr.c: QR codes, and the boot messages as a stream of them. */
#define QR_L		0	/* the levels of error correction */
#define QR_M		1
#define QR_Q		2
#define QR_H		3
#define QR_HEAD		7	/* the bytes of a code before its piece */
struct qrcode {
	int	 ver, size, level, mask;
	unsigned char *m;	/* size * size modules, by row: 1 is dark */
};
struct qrstream {
	unsigned char *data;	/* the packed text */
	size_t	 len, textlen, chunk;
	unsigned long crc;
	int	 nframes, ver, level;
};
size_t	 qr_capacity(int, int);
void	 qr_ecc(const unsigned char *, size_t, int, unsigned char *);
unsigned qr_format_bits(int, int);
unsigned long qr_version_bits(int);
int	 qr_encode(const unsigned char *, size_t, int, int, struct qrcode *);
void	 qr_free(struct qrcode *);
char	*qr_text(const struct snap *, int);
int	 qr_pack(const char *, struct qrstream *);
int	 qr_plan(struct qrstream *, int);
size_t	 qr_piece(const struct qrstream *, int, unsigned char *);
int	 qr_frame(const struct qrstream *, int, struct qrcode *);
void	 qr_stream_free(struct qrstream *);

/* Classes of devices, for the blocks. */
enum cls {
	CL_BUS, CL_CPU, CL_MEMORY, CL_STORAGE, CL_NETWORK, CL_USB,
	CL_GRAPHICS, CL_AUDIO, CL_INPUT, CL_SERIAL, CL_FIRMWARE, CL_SENSOR,
	CL_OTHER, NCLS
};
extern const char *const cls_name[NCLS];

enum state {
	ST_ATTACHED,		/* attached at boot */
	ST_LATE,		/* attached after boot */
	ST_DETACHED,		/* detached after boot */
	ST_NODRIVER,		/* "not configured" */
	ST_NOLINE		/* named as a parent, but no attach line */
};
extern const char *const state_name[];

struct sval {
	char	*dev;		/* cpu0 */
	char	*type;		/* temp */
	int	 index;		/* 0 */
	char	*value;		/* 57.00 degC, or (hidden) */
	char	*desc;		/* zone temperature, or NULL */
	char	*status;	/* OK, or NULL */
	double	 num;		/* the number in value */
	int	 has_num;
};

#define MAXBARS	6
#define MAXCAPS	48

/* A base address register: a range of memory or of I/O ports. */
struct pcibar {
	int	 reg;		/* 0x10 to 0x24 */
	int	 io, prefetch;
	unsigned long long addr, size;
};

struct pcirow {
	int	 domain, bus, dev, func;
	unsigned vendor, product, class, subclass, rev;
	int	 gen, width, maxgen, maxwidth;	/* PCI Express link, 0 if none */
	int	 aspm;		/* the link's power saving: 1 L0s, 2 L1; -1 */
	char	 pin;		/* the interrupt line, 'A' to 'D'; 0 if none */
	int	 pinoff;	/* the line is turned off */
	int	 msi, msien, msion;	/* MSI vectors: can do, enabled; on */
	int	 msix, msixon;	/* MSI-X vectors, on */
	int	 msixbar, msixpba;	/* the BARs of its table and bits; -1 */
	int	 power;		/* the D state now, -1 if not read */
	char	 sleep[16];	/* the states it can sleep in: "D1,D3" */
	struct pcibar bar[MAXBARS];
	int	 nbar;
	unsigned caps[MAXCAPS], ecaps[MAXCAPS];	/* capability IDs */
	int	 ncaps, necaps;
	int	 used;
};

struct usbrow {
	char	*ctrl;		/* usb0 */
	int	 addr, port, power;
	unsigned vendor, product;
	char	*speed, *serial, *drivers, *vstr, *pstr;
};

struct node {
	char	*name;		/* ahci0; NULL for a device with no driver */
	char	*driver;	/* ahci */
	int	 unit;
	char	*pname;		/* the parent's name as the line gives it */
	struct node *parent, *child, *last, *next;
	char	*loc;		/* dev 23 function 0 */
	char	*desc;		/* Intel 100 Series AHCI */
	char	*post;		/* rev 0x31 */
	char	*detail;	/* msi, AHCI 1.3.1 */
	struct lines more;	/* the "ahci0: ..." lines, text after ": " */
	struct lines raw;	/* every boot message line of this device */
	enum state state;
	enum cls cls;
	int	 order;
	int	 isnew;		/* not there when the screen started */

	/* Facts from the other sources. */
	long long bytes;	/* disk size, -1 if not known */
	char	*model;		/* disk model or CPU model */
	int	 root;		/* the disk of / */
	struct lines mounts;	/* "/dev/sd1a on /home" */
	int	 port;		/* SATA or USB port, -1 */
	char	*link;		/* SATA link: 6.0 Gb/s */
	int	 isif;		/* a network interface */
	char	*media, *status;
	struct sval **sens;
	size_t	 nsens;
	struct pcirow *pci;
	struct usbrow *usb;
	int	 pcibus;	/* for pciN nodes: the bus number, -1 */
	int	 domain;	/* for PCI nodes */

	int	 visible;	/* shown when devices are named */
	int	 mark;		/* scratch */
};

/* An interrupt counter of kern.intrcnt, as vmstat -i shows it. */
struct intr {
	char	*name;		/* em0, igc0:1, clock */
	int	 vector;	/* 69 for irq69; -1: none */
	unsigned long long count[2];	/* in each sample */
	int	 in;		/* the samples that hold it: bit 0 and bit 1 */
	struct node *node;	/* the device, or NULL */
};

/* The counters of a network interface in one direction, as netstat -i. */
struct ifcount {
	unsigned long long bytes, packets, errors, drops;
};
enum { NET_IN, NET_OUT };

/* A network interface of the net source. */
struct netif {
	char	*name;		/* em0, veb0, lo0 */
	struct node *node;	/* the card in the tree; NULL: virtual */
	char	*media;		/* 1000baseT full-duplex; NULL: none */
	char	*status;	/* active, no carrier; NULL: none */
	int	 up;		/* 1 up, 0 down, -1 not known (older snapshot) */
	struct lines can;	/* the media that the card can do */
	struct ifcount c[2][2];	/* [read][NET_IN or NET_OUT] */
	unsigned long long coll[2];	/* collisions, in each read */
	int	 in;		/* the reads that hold counters: bit 0 and bit 1 */
};

/* The rates of an interface in one direction, a second. */
struct ifrate {
	double	 bits, packets, errors, drops;
};

struct mdrv {
	char	*driver;	/* uhub */
	char	*page;		/* usb */
	char	*desc;		/* introduction to Universal Serial Bus support */
};

struct model {
	struct node **nodes;	/* every node, in the order of the lines */
	size_t	 nnodes;
	struct node *roots;	/* the nodes at root, linked by next */
	struct lines others;	/* lines that are not about a device */
	struct lines virt;	/* virtual interfaces */
	struct sval **loose;	/* sensors of devices not in the tree */
	size_t	 nloose;
	struct sval *sens;	/* every sensor */
	size_t	 nsens;
	struct pcirow *pci;
	size_t	 npci;
	struct usbrow *usb;
	size_t	 nusb;
	struct mdrv *drv;	/* the drivers source */
	size_t	 ndrv;
	struct intr *intr;	/* the interrupts source */
	size_t	 nintr;
	int	 nsample;	/* 0, 1 or 2 */
	double	 uptime[2];	/* of each sample, in seconds */
	struct netif *netif;	/* the net source, in its order */
	size_t	 nnetif;
	int	 nnetread;	/* reads with counters: 0, 1 or 2 */
	double	 netup[2];	/* the uptime of each read */
	int	 have[NSRC];
	int	 wrapped;	/* the live buffer lost lines */
	int	 late;		/* lines after boot were read */
	char	*rootdev;	/* sd1a */
	char	*swapdev;
	char	*os;		/* OpenBSD 8.0 */
	long long realmem;

	/* sysctl hw */
	char	*machine, *hwmodel, *vendor, *product, *version, *serial, *uuid;
	char	*ostype, *osrelease, *perfpolicy, *disknames, *ucomnames;
	int	 ncpu, ncpufound, ncpuonline, smt, cpuspeed;
	long long physmem, usermem;
};

/* model.c */
struct model *model_build(const struct snap *);
void	 model_free(struct model *);
struct node *model_find(struct model *, const char *);
const char *node_label(const struct node *);
char	*node_summary(const struct model *, const struct node *);
char	*node_place(const struct node *);
char	*node_facts(const struct model *, const struct node *);
char	*model_header(const struct model *);
int	 model_bootonly(const struct model *);
char	*cpu_model_clean(const char *);
char	*memory_module(const char *);
char	*fmt_temp(double);
char	*fmt_ghz(double);
long long model_memory(const struct model *, int *);
int	 node_temp(const struct node *, double *);
int	 node_freq(const struct node *, double *);
int	 node_children(const struct node *);
const char *speed_name(const char *);
const struct mdrv *model_manual(const struct model *, const char *);

/* pci.c: the PCI functions, for root */
void	 parse_pci(struct model *, const char *);
const char *pci_class_name(unsigned, unsigned);
const char *pci_cap_name(int, unsigned);
void	 pci_lines(const struct pcirow *, struct lines *, int);

/* intr.c: the interrupt counters */
struct nintr {
	unsigned long long total;	/* since boot */
	double	 now, avg;	/* a second: between the samples, since boot */
	int	 hasnow;
	char	*irqs;		/* "irq 64-68, MSI-X" */
	size_t	 n;		/* the counters of the device */
};
void	 parse_intr(struct model *, const char *);
int	 node_intr(const struct model *, const struct node *, struct nintr *);
char	*fmt_count(unsigned long long);
char	*fmt_rate(double);
/* One cell of a bar in a line of the screen: a space in reverse video. */
#define BAR_CELL	"\002"
char	*rate_bar(double, size_t);
#define RATE_READS	150	/* the reads of a chart: 5 minutes */
void	 rate_chart(const double *, int, size_t, const char *, const char *,
	    char *(*)(double), struct lines *);
int	 view_interrupts(FILE *, struct model *, const char *, char **, int,
	    int);

/* A row of the interrupts tab: a device, or a counter that is no device. */
struct irow {
	const char *name;	/* igc0, clock */
	struct node *node;	/* NULL for a counter that is no device */
	int	 kernel;	/* clock, ipi: counters of the kernel */
	size_t	 n;		/* its counters */
	unsigned long long total;	/* since boot */
	double	 now, avg;	/* a second: now, since boot */
	int	 hasnow;
};
size_t	 intr_rows(const struct model *, struct irow **);
void	 intr_sort(struct irow *, size_t, int);
int	 intr_kernel(const char *);
int	 intr_of(const struct irow *, const struct intr *);
const char *intr_role(const struct irow *, const struct intr *, int, char *,
	    size_t);
const char *intr_msi(const struct node *);
unsigned long long intr_count(const struct model *, const struct intr *);
int	 intr_rate(const struct model *, const struct intr *, double *);

/* net.c: the network interfaces and their counters */
void	 parse_netif(struct model *, const char *);
void	 netif_free(struct model *);
struct netif *model_netif(const struct model *, const char *);
const struct ifcount *netif_total(const struct model *, const struct netif *,
	    int);
int	 netif_rate(const struct model *, const struct netif *, int,
	    struct ifrate *);
/* A row of the Network tab. */
struct nrow {
	const char *name;
	struct node *node;	/* the card; NULL: virtual */
	struct netif *f;	/* NULL: a card of a dmesg file, no counters */
	int	 virt;		/* no device in the tree */
	int	 idle;		/* virtual, no traffic since boot */
	struct ifrate now[2];	/* NET_IN, NET_OUT */
	int	 hasnow;
	size_t	 order;		/* of the tree, or of the source */
};
size_t	 net_rows(const struct model *, struct nrow **);
void	 net_sort(struct nrow *, size_t, int);
int	 media_speed(const char *);
char	*net_link(const struct netif *);
char	*fmt_bits(double, int);
char	*bits_bar(double, size_t);
void	 net_page(const char *, char *, size_t);
void	 net_words(const struct model *, const struct netif *,
	    const struct ifrate *, int, struct lines *);

/* explain.c */
void	 explain_node(const struct model *, const struct node *,
	    struct lines *);
void	 explain_layout(const struct lines *, int, struct lines *);

/* dmesg.c */
void	 dmesg_parse(struct model *, const char *, const char *);
int	 dmesg_name(const char *, size_t);
char	*dmesg_clean(const char *, int *, int *, char **);
char	*dmesg_machine(const char *);
const char *dmesg_last_boot(const char *);

/* rows.c: the tree as rows, shared by the tree view and the screen. */
enum rowkind { R_NODE, R_RUN, R_NODRIVER, R_TITLE, R_LOOSE, R_VIRT, R_OTHER };
struct row {
	enum rowkind kind;
	int	 depth;
	char	*prefix;	/* tree branches (printed tree only) */
	char	*label;
	char	*summary;
	char	*facts;
	struct node **nodes;	/* the nodes of the row: one, a chain or a run */
	size_t	 nnodes;
	struct node *last;	/* the node whose children follow */
	int	 haskids;
	int	 warn;
	char	*key;		/* stays the same between models */
};
struct rows {
	struct row *v;
	size_t	 n, cap;
};
struct rowopts {
	int	 verbose;	/* -v: unfold, virtual interfaces, other lines */
	int	 filter;	/* only visible nodes */
	int	 (*isopen)(const char *, void *);	/* screen: open rows */
	void	*arg;
};
void	 rows_build(struct rows *, struct model *, const struct rowopts *);
void	 rows_free(struct rows *);

/* views: the blocks as tiles, for the screen. */
#define NTILES	6
struct btile {
	char	*title;
	struct lines l;
	struct node **nodes;	/* the device of each line, or NULL */
	size_t	 nn;
};
void	 blocks_layout(int, size_t *, size_t *);
size_t	 blocks_tiles(struct model *, int, int, struct btile *);
void	 btiles_free(struct btile *, size_t);

/* views */
char	*row_text(const struct row *, size_t, size_t);
size_t	 rows_labelw(const struct rows *, size_t);
void	 view_tree(FILE *, struct model *, int, int, int);
void	 view_blocks(FILE *, struct model *, int, int);
char	*blocks_text(struct model *, int, int);
void	 view_list(FILE *, struct model *, int);
void	 view_drivers(FILE *, struct model *, int, char **, int);
struct drvrow {
	const char *driver;
	char	*devices;	/* sd0-2, with an en dash */
	struct node **nodes;
	size_t	 n;
};
size_t	 drivers_rows(struct model *, char **, int, struct drvrow **,
	    struct lines *, struct node ***);
void	 drivers_rows_free(struct drvrow *, size_t);
char	*nodriver_text(const struct lines *);
char	*driver_line(const struct model *, const char *);
char	*unit_ranges(const char *, const int *, size_t);
int	 model_select(struct model *, char **, int);

/* screen.c */
int	 screen_run(struct snap *, int, int, int, const char *);

#endif

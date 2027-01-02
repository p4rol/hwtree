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
 * The screen: six tabs (the tree, the blocks, the drivers, the
 * interrupts, the network interfaces, the QR codes of the boot messages)
 * and the manuals of the drivers.
 *
 * pledge(2) kills the sysctl(2) calls that read the message buffer and
 * the hw values, so a live screen reads them in a child process that
 * unveil(2) limits to /var/run/dmesg.boot and /dev, read-only.  The
 * screen itself runs with "stdio tty" only.  The child also runs man(1)
 * for the manuals, which its unveil(2) allows: to a pipe for the screen,
 * and in the terminal for the M key, while the screen waits.
 */

#include <sys/types.h>
#include <sys/wait.h>

#include <ctype.h>
#include <curses.h>
#include <err.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

#include "hwtree.h"

#define REFRESH_MS	2000
#define MAN		"/usr/bin/man"
#define MSTACK		8	/* manuals open one over the other */
#define MCACHE		16	/* manuals kept */
#define QR_MS		200	/* a QR code stays this long */
#define QR_INFO		30	/* the width of the facts beside a QR code */
#define QR_MAXVER	10	/* the largest QR code: a phone reads it close */

/* The keys of the screen, as "?" shows them; the manual lists each one. */
static const char *const help_text[] = {
	"1-6: the tree, blocks, drivers, interrupts, network, QR codes",
	"Up, Down, k, j: move",
	"PgUp, PgDn, Home, End: move a page, to the top, to the end",
	"Right, l: open the row; on an open row, go to its first child",
	"Left, h: close the row; on a closed row, go to its parent",
	"Enter, Space, +, -: open or close the row; open all, close all",
	"b: show the blocks, or the tree again",
	"d: show what the kernel said about the device, or its details again",
	"e: explain the boot messages of the device; PgUp, PgDn scroll them",
	"m: read the manual of the driver",
	"t: show the device in the tree (drivers, blocks, interrupts, network)",
	"Tab: in the drivers, go to the manual, and back to the list",
	"Tab, Enter: select the next heading or link of a manual, go to it",
	"Esc: go back to the manual or the tab before",
	"M: read the manual with man(1) and its pager; quit it to come back",
	"/, n, N: find a device, a driver or a word, the next one, the one before",
	"s: sort the interrupts or the network by the rate now, or since boot",
	"Space, Left, Right: stop or start the QR codes; go back or on",
	"p, r: show or hide private values; read all sources again",
	"?, q: show this help, quit",
	NULL
};

enum openmode { OPEN_DEFAULT, OPEN_ALL, CLOSE_ALL };
enum tab { TAB_TREE, TAB_BLOCKS, TAB_DRIVERS, TAB_INTR, TAB_NET, TAB_QR };

/* A manual on the screen: its text, and the place in it. */
struct mpage {
	char	*page, *sec;
	size_t	 top;
	size_t	 sel;		/* the selected heading or link */
	size_t	 hit;		/* the match of the search, from 1; 0: none */
};

struct mcache {
	char	*key;		/* sec/page/width */
	struct lines text;
	struct lines attr;	/* the looks of the text: see man_overstrike() */
	struct mstop *stops;	/* the headings and links, for Tab */
	size_t	 nstops;
	int	 ok;
};

/* The interrupts of a device on the live screen: its last rates. */
#define NRATE	RATE_READS
struct ihist {
	char	*name;
	unsigned long long last;	/* the count at the last read */
	double	 t;			/* the uptime of the last read */
	double	 rate[NRATE];		/* a second, the newest last */
	int	 nrate;
};

struct ui {
	struct snap	*raw;		/* the sources as read: not hidden */
	struct model	*m;
	struct rows	 rows;
	struct lines	 opened, closed, first;
	enum openmode	 mode;
	size_t		 sel, top;
	enum tab	 tab;
	int		 msgs, explain, priv, verbose, live, colour, reader;
	int		 btop, dtop;
	size_t		 dfor;		/* the row that dtop is for */
	int		 dwidth;	/* of the details in the tree */
	/* The drivers tab */
	struct drvrow	*drv;
	size_t		 ndrv, dsel, dlist;
	struct lines	 nd;
	struct node	**ndn;
	int		 dfocus;	/* the keys go to the manual on the right */
	struct mpage	 dstack[MSTACK];	/* the driver's page, then links */
	int		 ddepth;
	char		*dname;		/* the driver of dstack[0] */
	size_t		 drows;		/* the rows of its text, at the last draw */
	int		 dmw;		/* the width of its text */
	/* The interrupts tab: the selected row, which follows its name */
	char		*iname;
	size_t		 itop;
	int		 isort;		/* by the count since boot */
	/* The network tab: the selected row, which follows its name */
	char		*nname;
	size_t		 ntop;
	int		 nsort;		/* by the bytes since boot */
	/* The QR tab: the stream of the text, and the code on the screen */
	char		*qtext;
	struct qrstream	 qst;
	int		 qok;		/* qst is planned for qmax */
	int		 qmax;
	int		 qframe, qpause;
	long		 qnext;		/* the time of the next code */
	/* The blocks tab: the selected tile and the device of its line */
	size_t		 bt, bl;
	char		*bname;
	/* Manuals */
	struct mpage	 mstack[MSTACK];
	int		 mdepth;
	struct mcache	 cache[MCACHE];
	size_t		 cnext;
	char		*find;
	char		*mfind;		/* the word to find in the manuals */
	char		 msg[256];
	struct ihist	*ih;		/* the rates of the interrupts */
	size_t		 nih;
	int		 req, resp;	/* pipes to the reader child */
	pid_t		 child;
};

static void	rebuild_drivers(struct ui *);

/* The reader child */

static int
write_all(int fd, const void *p, size_t n)
{
	const char *c = p;
	ssize_t w;

	while (n > 0) {
		if ((w = write(fd, c, n)) == -1) {
			if (errno == EINTR)
				continue;
			return -1;
		}
		c += w;
		n -= w;
	}
	return 0;
}

static int
read_all(int fd, void *p, size_t n)
{
	char *c = p;
	ssize_t r;

	while (n > 0) {
		if ((r = read(fd, c, n)) == -1) {
			if (errno == EINTR)
				continue;
			return -1;
		}
		if (r == 0)
			return -1;
		c += r;
		n -= r;
	}
	return 0;
}

static int
is_light(int i)
{
	return i == SRC_DMESG || i == SRC_SENSORS || i == SRC_NET ||
	    i == SRC_MOUNTS || i == SRC_INTR;
}

/* A name of a manual or an architecture: letters, digits, _ . + -. */
static int
safe_word(const char *s, size_t max)
{
	size_t n = strlen(s), i;

	if (n == 0 || n > max || s[0] == '-' || s[0] == '.')
		return 0;
	for (i = 0; i < n; i++)
		if (!isalnum((unsigned char)s[i]) && strchr("_.+-", s[i]) == NULL)
			return 0;
	return 1;
}

static int
read_word(int fd, char *s, size_t size)
{
	int32_t n;

	if (read_all(fd, &n, sizeof(n)) == -1 || n < 0 || (size_t)n >= size ||
	    read_all(fd, s, n) == -1)
		return -1;
	s[n] = '\0';
	return 0;
}

/*
 * The text of a manual, as "man -c -T ascii" prints it to a pipe: with the
 * overstrike of bold and underline, which the screen draws.  ASCII in
 * every locale, as the glyphs (util.c).  man(1) runs in a new process:
 * exec clears unveil(2), and man finds the page as apropos(1) would.
 * NULL if there is no such manual.
 */
static char *
run_man(int width, const char *arch, const char *sec, const char *page)
{
	struct buf b = { 0 };
	char chunk[8192], w[32];
	const char *argv[12];
	ssize_t n;
	pid_t pid;
	int p[2], status, k = 0;

	if (!safe_word(page, 64) || !safe_word(sec, 8) ||
	    (*arch && !safe_word(arch, 16)) || pipe(p) == -1)
		return NULL;
	snprintf(w, sizeof(w), "width=%d", width < 20 ? 20 : width);
	argv[k++] = "man";
	argv[k++] = "-c";
	argv[k++] = "-T";
	argv[k++] = "ascii";
	argv[k++] = "-O";
	argv[k++] = w;
	if (*arch) {
		argv[k++] = "-S";
		argv[k++] = arch;
	}
	argv[k++] = sec;
	argv[k++] = page;
	argv[k] = NULL;
	switch (pid = fork()) {
	case -1:
		close(p[0]);
		close(p[1]);
		return NULL;
	case 0:
		dup2(p[1], STDOUT_FILENO);
		dup2(p[1], STDERR_FILENO);
		close(p[0]);
		close(p[1]);
		{
			char *av[12];	/* execv(2) wants them writable */
			int j;

			for (j = 0; j <= k; j++)
				av[j] = argv[j] ? xstrdup(argv[j]) : NULL;
			execv(MAN, av);
		}
		_exit(127);
	default:
		break;
	}
	close(p[1]);
	while ((n = read(p[0], chunk, sizeof(chunk))) > 0 ||
	    (n == -1 && errno == EINTR))
		if (n > 0)
			buf_addn(&b, chunk, n);
	close(p[0]);
	while (waitpid(pid, &status, 0) == -1 && errno == EINTR)
		;
	if (b.s == NULL || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
		free(b.s);
		return NULL;
	}
	return buf_take(&b);
}

/*
 * man(1) in the terminal, with its pager, for the M key.  As system(3)
 * does, the child ignores ^C and ^\ while it waits: they are for the
 * pager.  The exit status of man, or -1.
 */
static int
run_man_tty(const char *arch, const char *sec, const char *page)
{
	struct sigaction ign, oint, oquit;
	char *av[8];
	pid_t pid, r;
	int st, status = -1, k = 0, j;

	if (!safe_word(page, 64) || !safe_word(sec, 8) ||
	    (*arch && !safe_word(arch, 16)))
		return -1;
	av[k++] = xstrdup("man");
	av[k++] = xstrdup("-T");
	av[k++] = xstrdup("ascii");
	if (*arch) {
		av[k++] = xstrdup("-S");
		av[k++] = xstrdup(arch);
	}
	av[k++] = xstrdup(sec);
	av[k++] = xstrdup(page);
	av[k] = NULL;
	memset(&ign, 0, sizeof(ign));
	ign.sa_handler = SIG_IGN;
	sigemptyset(&ign.sa_mask);
	sigaction(SIGINT, &ign, &oint);
	sigaction(SIGQUIT, &ign, &oquit);
	if ((pid = fork()) == 0) {
		sigaction(SIGINT, &oint, NULL);
		sigaction(SIGQUIT, &oquit, NULL);
		execv(MAN, av);
		_exit(127);
	}
	if (pid > 0) {
		while ((r = waitpid(pid, &st, 0)) == -1 && errno == EINTR)
			;
		if (r == pid)
			status = WIFEXITED(st) ? WEXITSTATUS(st) : 128 +
			    (WIFSIGNALED(st) ? WTERMSIG(st) : 0);
	}
	sigaction(SIGINT, &oint, NULL);
	sigaction(SIGQUIT, &oquit, NULL);
	for (j = 0; j < k; j++)
		free(av[j]);
	return status;
}

/*
 * 'f' reads every source, 'l' only those that change while we look.  The
 * drivers source comes from the sources read so far and the manuals, whose
 * index manual.c keeps, so it is cheap to make again.
 */
static void __dead
reader(int req, int resp)
{
	struct live how = { 0, 1, 1 };
	struct snap own;
	char cmd;
	int i;
	int32_t len;

	memset(&own, 0, sizeof(own));
	how.pci = geteuid() == 0;
	if (unveil("/var/run/dmesg.boot", "r") == -1 ||
	    unveil("/dev", "r") == -1 ||
	    (unveil(MAN4DIR, "r") == -1 && errno != ENOENT) ||
	    (unveil(MAN, "x") == -1 && errno != ENOENT) ||
	    unveil(NULL, NULL) == -1)
		_exit(1);
	while (read_all(req, &cmd, 1) == 0) {
		if (cmd == 'M') {	/* man in the terminal: arch, sec, page */
			char arch[32], sec[16], page[128];
			int32_t st;

			if (read_word(req, arch, sizeof(arch)) == -1 ||
			    read_word(req, sec, sizeof(sec)) == -1 ||
			    read_word(req, page, sizeof(page)) == -1)
				_exit(1);
			st = run_man_tty(arch, sec, page);
			if (write_all(resp, &st, sizeof(st)) == -1)
				_exit(1);
			continue;
		}
		if (cmd == 'm') {	/* a manual: width, arch, sec, page */
			char arch[32], sec[16], page[128], *t;
			int32_t width;

			if (read_all(req, &width, sizeof(width)) == -1 ||
			    read_word(req, arch, sizeof(arch)) == -1 ||
			    read_word(req, sec, sizeof(sec)) == -1 ||
			    read_word(req, page, sizeof(page)) == -1)
				_exit(1);
			t = run_man(width, arch, sec, page);
			len = t ? (int32_t)strlen(t) : -1;
			if (write_all(resp, &len, sizeof(len)) == -1 ||
			    (t && write_all(resp, t, len) == -1))
				_exit(1);
			free(t);
			continue;
		}
		for (i = 0; i < NSRC; i++) {
			char *t;

			if (i == SRC_DRIVERS)
				t = drivers_text(&own);
			else if (cmd == 'l' && !is_light(i)) {
				len = -2;	/* unchanged */
				if (write_all(resp, &len, sizeof(len)) == -1)
					_exit(1);
				continue;
			} else if ((i == SRC_PCI && !how.pci) ||
			    (i == SRC_USB && !how.usb))
				t = NULL;
			else
				t = live_source(i);
			free(own.text[i]);
			own.text[i] = t ? xstrdup(t) : NULL;
			len = t ? (int32_t)strlen(t) : -1;
			if (write_all(resp, &len, sizeof(len)) == -1 ||
			    (t && write_all(resp, t, len) == -1))
				_exit(1);
			free(t);
		}
	}
	_exit(0);
}

static int
ask_reader(struct ui *u, char cmd)
{
	int32_t len;
	int i;

	if (write_all(u->req, &cmd, 1) == -1)
		return -1;
	for (i = 0; i < NSRC; i++) {
		if (read_all(u->resp, &len, sizeof(len)) == -1)
			return -1;
		if (len == -2)
			continue;
		free(u->raw->text[i]);
		u->raw->text[i] = NULL;
		if (len < 0)
			continue;
		if (len > 64 * 1024 * 1024)
			return -1;
		u->raw->text[i] = xmalloc(len + 1);
		if (read_all(u->resp, u->raw->text[i], len) == -1)
			return -1;
		u->raw->text[i][len] = '\0';
	}
	return 0;
}

static int
send_word(int fd, const char *s)
{
	int32_t n = strlen(s);

	return write_all(fd, &n, sizeof(n)) == -1 || write_all(fd, s, n) == -1 ?
	    -1 : 0;
}

/* The text of a manual from the reader child, or NULL. */
static char *
ask_man(struct ui *u, int width, const char *sec, const char *page)
{
	const char *arch = u->m->machine ? u->m->machine : "";
	int32_t w = width, len;
	char *t;

	if (!u->reader)
		return NULL;
	if (write_all(u->req, "m", 1) == -1 ||
	    write_all(u->req, &w, sizeof(w)) == -1 ||
	    send_word(u->req, arch) ||
	    send_word(u->req, sec) || send_word(u->req, page) ||
	    read_all(u->resp, &len, sizeof(len)) == -1) {
		u->reader = 0;
		return NULL;
	}
	if (len < 0)
		return NULL;
	if (len > 16 * 1024 * 1024) {
		u->reader = 0;
		return NULL;
	}
	t = xmalloc(len + 1);
	if (read_all(u->resp, t, len) == -1) {
		free(t);
		u->reader = 0;
		return NULL;
	}
	t[len] = '\0';
	return t;
}

/*
 * A manual at a width, from the cache or the reader child: its lines from
 * NAME to the end, without the line of the title and the last line, their
 * looks, and the headings and links in them.
 */
static struct mcache *
manual(struct ui *u, int width, const char *sec, const char *page)
{
	struct mcache *c;
	struct lines all = { 0 }, attr = { 0 };
	char *key, *t;
	size_t i, first = 0, last;

	key = xasprintf("%s/%s/%d", sec, page, width);
	for (i = 0; i < MCACHE; i++)
		if (u->cache[i].key != NULL && strcmp(u->cache[i].key, key) == 0) {
			free(key);
			return &u->cache[i];
		}
	c = &u->cache[u->cnext];
	u->cnext = (u->cnext + 1) % MCACHE;
	free(c->key);
	lines_free(&c->text);
	lines_free(&c->attr);
	free(c->stops);
	c->stops = NULL;
	c->nstops = 0;
	c->key = key;
	c->ok = 0;
	if ((t = ask_man(u, width, sec, page)) == NULL)
		return c;
	man_overstrike(t, &all, &attr);
	free(t);
	for (i = 0; i < all.n; i++)
		if (man_heading(all.v[i])) {
			first = i;
			break;
		}
	last = all.n;
	while (last > first && *all.v[last - 1] == '\0')
		last--;
	if (last > first && all.v[last - 1][0] != ' ' && !man_heading(all.v[last - 1]))
		last--;
	for (i = first; i < last; i++) {
		lines_add(&c->text, xstrdup(all.v[i]));
		lines_add(&c->attr, xstrdup(attr.v[i]));
	}
	lines_free(&all);
	lines_free(&attr);
	c->nstops = man_stops(&c->text, &c->attr, &c->stops);
	c->ok = c->text.n > 0;
	return c;
}

static int
start_reader(struct ui *u)
{
	int a[2], b[2];

	if (pipe(a) == -1 || pipe(b) == -1)
		return -1;
	switch (u->child = fork()) {
	case -1:
		return -1;
	case 0:
		close(a[1]);
		close(b[0]);
		reader(a[0], b[1]);
	default:
		break;
	}
	close(a[0]);
	close(b[1]);
	u->req = a[1];
	u->resp = b[0];
	return 0;
}

/* Open rows */

static int
in_lines(const struct lines *l, const char *s)
{
	size_t i;

	for (i = 0; i < l->n; i++)
		if (strcmp(l->v[i], s) == 0)
			return 1;
	return 0;
}

static void
drop_line(struct lines *l, const char *s)
{
	size_t i;

	for (i = 0; i < l->n; i++)
		if (strcmp(l->v[i], s) == 0) {
			free(l->v[i]);
			l->v[i] = l->v[--l->n];
			return;
		}
}

static int
node_depth(const struct node *n)
{
	int d = 0;

	for (; n->parent != NULL; n = n->parent)
		d++;
	return d;
}

static int
default_open(struct ui *u, const char *key)
{
	struct node *n;

	if (starts(key, "t:"))
		return 1;
	if (strchr(key, ':') != NULL)
		return 0;		/* runs and groups start folded */
	if ((n = model_find(u->m, key)) == NULL)
		return 0;
	return node_depth(n) < 2 || n->cls == CL_BUS;
}

static int
ui_isopen(const char *key, void *arg)
{
	struct ui *u = arg;

	if (in_lines(&u->closed, key))
		return 0;
	if (in_lines(&u->opened, key))
		return 1;
	if (u->mode == OPEN_ALL)
		return 1;
	if (u->mode == CLOSE_ALL)
		return 0;
	return default_open(u, key);
}

static void
set_open(struct ui *u, const char *key, int open)
{
	drop_line(&u->opened, key);
	drop_line(&u->closed, key);
	lines_add(open ? &u->opened : &u->closed, xstrdup(key));
}

static void
rebuild_rows(struct ui *u)
{
	struct rowopts o = { u->verbose, 0, ui_isopen, u };
	char *key = NULL;
	size_t i;

	if (u->rows.n > 0 && u->sel < u->rows.n)
		key = xstrdup(u->rows.v[u->sel].key);
	rows_free(&u->rows);
	rows_build(&u->rows, u->m, &o);
	/* Keep the selected row; when it went, keep its place. */
	if (key != NULL) {
		for (i = 0; i < u->rows.n; i++)
			if (strcmp(u->rows.v[i].key, key) == 0) {
				u->sel = i;
				break;
			}
		free(key);
	}
	if (u->sel >= u->rows.n)
		u->sel = u->rows.n > 0 ? u->rows.n - 1 : 0;
}

static struct ihist *
ihist_find(struct ui *u, const char *name)
{
	size_t i;

	for (i = 0; i < u->nih; i++)
		if (strcmp(u->ih[i].name, name) == 0)
			return &u->ih[i];
	return NULL;
}

/* A new count for the rates of key: a row, or "#igc0:1/65" for a counter. */
static void
ihist_add(struct ui *u, const char *key, unsigned long long total, double t)
{
	struct ihist *h;

	if ((h = ihist_find(u, key)) == NULL) {
		u->ih = xreallocarray(u->ih, u->nih + 1, sizeof(*u->ih));
		h = &u->ih[u->nih++];
		memset(h, 0, sizeof(*h));
		h->name = xstrdup(key);
	} else if (t > h->t && total >= h->last) {
		if (h->nrate == NRATE)
			memmove(h->rate, h->rate + 1,
			    (NRATE - 1) * sizeof(*h->rate));
		else
			h->nrate++;
		h->rate[h->nrate - 1] = (total - h->last) / (t - h->t);
	} else if (t <= h->t)
		return;		/* the same read again */
	h->last = total;
	h->t = t;
}

/*
 * The rates since the last read of the interrupts: of each row of the
 * interrupts tab, and of each counter.
 */
static void
intr_sample(struct ui *u)
{
	struct model *m = u->m;
	struct irow *r;
	char key[96];
	size_t n, i;
	double t;

	if (m->nsample == 0)
		return;
	t = m->uptime[m->nsample - 1];
	n = intr_rows(m, &r);
	for (i = 0; i < n; i++)
		ihist_add(u, r[i].name, r[i].total, t);
	free(r);
	for (i = 0; i < m->nintr; i++) {
		snprintf(key, sizeof(key), "#%s/%d", m->intr[i].name,
		    m->intr[i].vector);
		ihist_add(u, key, intr_count(m, &m->intr[i]), t);
	}
}

/* The counters of the interfaces, of the last read: in the rates as bits. */
static void
net_sample(struct ui *u)
{
	static const char fld[] = "bped";
	struct model *m = u->m;
	char key[64];
	size_t i;
	int d, k, r = m->nnetread - 1;

	for (i = 0; r >= 0 && i < m->nnetif; i++) {
		const struct netif *f = &m->netif[i];

		if (!(f->in & (1 << r)))
			continue;
		for (d = NET_IN; d <= NET_OUT; d++) {
			const struct ifcount *c = &f->c[r][d];
			unsigned long long v[4] = { c->bytes * 8, c->packets,
			    c->errors, c->drops };

			for (k = 0; k < 4; k++) {
				snprintf(key, sizeof(key), "%c%c/%s",
				    d == NET_IN ? 'i' : 'o', fld[k], f->name);
				ihist_add(u, key, v[k], m->netup[r]);
			}
		}
	}
}

static void
rebuild_model(struct ui *u)
{
	struct snap *s = snap_copy(u->raw);
	struct model *old = u->m;
	size_t i;

	if (!u->priv)
		hide_snap(s);
	u->m = model_build(s);
	snap_free(s);
	if (u->first.n == 0)
		for (i = 0; i < u->m->nnodes; i++) {
			if (u->m->nodes[i]->name != NULL)
				lines_add(&u->first, xstrdup(u->m->nodes[i]->name));
		}
	else
		for (i = 0; i < u->m->nnodes; i++) {
			struct node *n = u->m->nodes[i];

			if (n->name != NULL && !in_lines(&u->first, n->name))
				n->isnew = 1;
		}
	if (u->live) {
		intr_sample(u);
		net_sample(u);
	}
	rebuild_rows(u);
	rebuild_drivers(u);
	model_free(old);
}

/* Drawing */

static void
put_at(int y, int x, const char *s, size_t width, int attr)
{
	char *c;
	size_t w;

	if (width == 0)
		return;
	c = u8cut(s, width, G->more);
	w = u8width(c);
	attron(attr);
	if (strchr(c, BAR_CELL[0]) == NULL)
		mvaddstr(y, x, c);
	else {
		const char *p = c;
		size_t k;

		/* A bar: spaces in reverse video, which every terminal has. */
		move(y, x);
		while (*p != '\0') {
			k = strcspn(p, BAR_CELL);
			addnstr(p, (int)k);
			for (p += k; *p == BAR_CELL[0]; p++) {
				attrset(attr ^ A_REVERSE);
				addch(' ');
				attrset(attr);
			}
		}
	}
	while (w++ < width)
		addch(' ');
	attroff(attr);
	free(c);
}

/*
 * A box with a title; the box in focus has heavy lines and its title in
 * reverse video, since tmux can show heavy lines as light ones.
 */
static void
box_draw(int y, int x, int h, int w, const char *title, int focus)
{
	const char *hz = focus ? G->hh : G->h, *vt = focus ? G->hv : G->v;
	struct buf b = { 0 };
	int i;
	char *t;

	t = u8cut(title, w > 6 ? w - 6 : 0, G->more);
	buf_printf(&b, "%s %s ", focus ? G->htl : G->tl, t);
	for (i = u8width(t) + 4; i < w; i++)
		buf_add(&b, hz);
	buf_add(&b, focus ? G->htr : G->tr);
	mvaddstr(y, x, b.s);
	free(b.s);
	if (focus) {
		attron(A_REVERSE);
		mvaddstr(y, x + 1, " ");
		addstr(t);
		addstr(" ");
		attroff(A_REVERSE);
	}
	free(t);
	for (i = 1; i < h - 1; i++) {
		mvaddstr(y + i, x, vt);
		mvaddstr(y + i, x + w - 1, vt);
	}
	memset(&b, 0, sizeof(b));
	buf_add(&b, focus ? G->hbl : G->bl);
	for (i = 2; i < w; i++)
		buf_add(&b, hz);
	buf_add(&b, focus ? G->hbr : G->br);
	mvaddstr(y + h - 1, x, b.s);
	free(b.s);
}

static void
box_at(int y, int x, int h, int w, const char *title)
{
	box_draw(y, x, h, w, title, 0);
}

/*
 * The interrupts of a device: since boot, and now.  On the live screen,
 * the rate between the reads, with a chart of the last ones.
 */
static void
detail_intr(struct ui *u, struct lines *l, const struct node *n)
{
	struct nintr ni;
	struct ihist *h = n->name && u->live ? ihist_find(u, n->name) : NULL;
	char *c, *r;

	if (node_intr(u->m, n, &ni) == 0)
		return;
	lines_add(l, xstrdup(""));
	if (ni.n > 1)
		lines_add(l, xasprintf("interrupts  %s%s%zu counters",
		    ni.irqs ? ni.irqs : "", ni.irqs ? ", " : "", ni.n));
	else
		lines_add(l, xasprintf("interrupts  %s", ni.irqs ? ni.irqs : ""));
	c = fmt_count(ni.total);
	lines_add(l, xasprintf("since boot  %s", c));
	free(c);
	if (h != NULL && h->nrate > 0) {
		r = fmt_rate(h->rate[h->nrate - 1]);
		lines_add(l, xasprintf("now         %s a second", r));
		free(r);
		lines_add(l, xstrdup(""));
		rate_chart(h->rate, h->nrate,
		    u->dwidth > 0 ? (size_t)u->dwidth : 0,
		    "Interrupts a second", "No interrupts", fmt_rate, l);
	} else if (ni.hasnow) {
		r = fmt_rate(ni.now);
		lines_add(l, xasprintf("now         %s a second", r));
		free(r);
	} else if (ni.avg > 0) {
		r = fmt_rate(ni.avg);
		lines_add(l, xasprintf("average     %s a second since boot", r));
		free(r);
	}
	free(ni.irqs);
}

static void
detail_node(struct ui *u, struct lines *l, struct node *n)
{
	struct model *m = u->m;
	const struct mdrv *man;
	char *s;
	size_t i;

	if ((man = model_manual(m, n->driver)) != NULL)
		lines_add(l, xasprintf("%s(4): %s", man->page, man->desc));
	s = node_summary(m, n);
	if (s != NULL && *s)
		lines_add(l, s);
	else
		free(s);
	if ((s = node_place(n)) != NULL)
		lines_add(l, s);
	if (n->post != NULL)
		lines_add(l, xstrdup(n->post));
	if (n->detail != NULL && n->desc != NULL)
		lines_add(l, xstrdup(n->detail));
	if (n->state != ST_ATTACHED)
		lines_add(l, xasprintf("state: %s", state_name[n->state]));
	if (n->isnew)
		lines_add(l, xstrdup("new since the screen started"));
	if (n->bytes >= 0) {
		s = fmt_size(n->bytes);
		lines_add(l, xasprintf("size %s%s", s, n->root ? ", root" : ""));
		free(s);
	}
	if (n->link != NULL)
		lines_add(l, xasprintf("link %s", n->link));
	for (i = 0; i < n->mounts.n; i++)
		lines_add(l, xstrdup(n->mounts.v[i]));
	if (n->isif) {
		lines_add(l, xasprintf("media %s", n->media ? n->media : "none"));
		if (n->status)
			lines_add(l, xasprintf("status %s", n->status));
	}
	/* SATA ports of a controller and their disks. */
	if (n->driver != NULL && strcmp(n->driver, "ahci") == 0) {
		lines_add(l, xstrdup(""));
		lines_add(l, xstrdup("port  link       device"));
		for (i = 0; i < n->more.n; i++) {
			const char *t = n->more.v[i];
			int port = -1;
			char link[32] = "";
			size_t k;

			if (sscanf(t, "port %d: %31[^,]", &port, link) == 2) {
				char *g = strstr(link, "Gb/s");

				if (g != NULL)
					snprintf(g, sizeof(link) - (g - link), " Gb/s");
			} else if (sscanf(t, "PHY offline on port %d", &port) == 1)
				strlcpy(link, "offline", sizeof(link));
			else
				continue;
			s = NULL;
			for (k = 0; k < m->nnodes; k++) {
				struct node *d = m->nodes[k];

				if (d->port == port && d->parent && d->parent->parent ==
				    n && d->name) {
					char *sz = fmt_size(d->bytes);

					s = xasprintf("%s  %s%s", d->name, sz,
					    d->root ? "  root" : "");
					free(sz);
					break;
				}
			}
			lines_add(l, xasprintf("%-4d  %-9s  %s", port, link,
			    s ? s : ""));
			free(s);
		}
	}
	if (n->nsens > 0) {
		lines_add(l, xstrdup(""));
		for (i = 0; i < n->nsens; i++) {
			struct sval *v = n->sens[i];
			char *val = NULL;
			int bad = v->status && strcmp(v->status, "OK") != 0;

			if (v->has_num && strcmp(v->type, "temp") == 0)
				val = fmt_temp(v->num);
			else if (v->has_num && strcmp(v->type, "frequency") == 0)
				val = fmt_ghz(v->num);
			lines_add(l, xasprintf("%s%d  %s%s%s%s%s%s", v->type,
			    v->index, val ? val : v->value, v->desc ? "  " : "",
			    v->desc ? v->desc : "", bad ? "  " : "",
			    bad ? v->status : "", bad ? G->warn : ""));
			free(val);
		}
	}
	detail_intr(u, l, n);
	if (n->usb != NULL) {
		lines_add(l, xstrdup(""));
		lines_add(l, xasprintf("USB %04x:%04x, %s, %d mA", n->usb->vendor,
		    n->usb->product, speed_name(n->usb->speed), n->usb->power));
		if (*n->usb->serial)
			lines_add(l, xasprintf("serial %s", n->usb->serial));
	} else if (n->parent && n->parent->driver &&
	    strcmp(n->parent->driver, "uhub") == 0 && !m->have[SRC_USB]) {
		lines_add(l, xstrdup(""));
		lines_add(l, xstrdup(model_bootonly(m) ?
		    "USB IDs and speed: not in the boot messages" :
		    "USB IDs and speed: run as root"));
	}
	if (n->pci != NULL) {
		lines_add(l, xstrdup(""));
		pci_lines(n->pci, l, u->dwidth);
	} else if (n->parent && n->parent->pcibus >= 0 && !m->have[SRC_PCI]) {
		lines_add(l, xstrdup(""));
		lines_add(l, xstrdup(model_bootonly(m) ?
		    "PCI IDs, memory and power: not in the boot messages" :
		    "PCI IDs, memory and power: run as root"));
	}
}

static char *
row_title(const struct row *r)
{
	if (r->kind == R_OTHER)
		return xstrdup("Line");
	if (r->kind == R_NODRIVER && r->nnodes == 1)
		return xasprintf("\"%s\"", r->nodes[0]->desc ? r->nodes[0]->desc : "");
	return xstrdup(r->label);
}

/*
 * Adds text in lines of at most width columns, split at the blanks.  A tab
 * is a blank that does not split: "(8\tlines)".
 */
static void
add_wrapped(struct lines *l, const char *text, int width)
{
	struct buf b = { 0 };
	const char *s = text;

	while (*s) {
		size_t n = strcspn(s, " "), i;
		char *w = xstrndup(s, n);

		for (i = 0; i < n; i++)
			if (w[i] == '\t')
				w[i] = ' ';

		if (b.len > 0 && (int)(u8width(b.s) + 1 + u8width(w)) > width) {
			lines_add(l, buf_take(&b));
			memset(&b, 0, sizeof(b));
		}
		buf_printf(&b, "%s%s", b.len > 0 ? " " : "", w);
		free(w);
		s += n;
		while (*s == ' ')
			s++;
	}
	if (b.len > 0)
		lines_add(l, buf_take(&b));
}

/* What the hints call a row: "ahci0", "cpu0–3", "these devices". */
static char *
row_name(const struct row *r)
{
	if (r->nnodes == 1)
		return r->nodes[0]->name ? xstrdup(r->nodes[0]->name) :
		    xasprintf("\"%s\"", r->nodes[0]->desc ? r->nodes[0]->desc : "?");
	if (r->kind == R_NODRIVER)
		return xstrdup("these devices");
	if (r->nnodes == 0)
		return xstrdup("this row");
	return xstrdup(r->label);
}

/*
 * What the boot messages of a row mean: of each device of a device row,
 * or of the first device with messages of a run or a group.
 */
static void
row_explain(struct ui *u, const struct row *r, struct lines *l,
    const char *name)
{
	struct lines items = { 0 };
	const struct node *first = NULL;
	size_t i, n = 0;
	char *t;

	for (i = 0; i < r->nnodes; i++) {
		const struct node *d = r->nodes[i];

		if (d->raw.n == 0)
			continue;
		if (r->kind != R_NODE) {
			if (first == NULL)
				first = d;
			n++;
			continue;
		}
		if (items.n > 0)
			lines_add(&items, xstrdup(""));
		explain_node(u->m, d, &items);
	}
	if (first != NULL)
		explain_node(u->m, first, &items);
	if (items.n == 0) {
		t = xasprintf("The kernel said nothing about %s.", name);
		add_wrapped(l, t, u->dwidth);
		free(t);
	} else
		explain_layout(&items, u->dwidth, l);
	lines_free(&items);
	if (n > 1) {
		lines_add(l, xstrdup(""));
		t = xasprintf("These are the lines of %s. The lines of the other "
		    "%zu are of the same kind.", node_label(first), n - 1);
		add_wrapped(l, t, u->dwidth);
		free(t);
	}
	lines_add(l, xstrdup(""));
	t = xasprintf("Press e to go back to the details of %s", name);
	add_wrapped(l, t, u->dwidth);
	free(t);
}

static void
row_details(struct ui *u, const struct row *r, struct lines *l)
{
	size_t i, nraw = 0;
	char *name = row_name(r), *t, *c;

	for (c = name; *c; c++)	/* the name stays on one line */
		if (*c == ' ')
			*c = '\t';

	for (i = 0; i < r->nnodes; i++)
		nraw += r->nodes[i]->raw.n;
	if (u->explain) {
		row_explain(u, r, l, name);
		free(name);
		return;
	}
	if (u->msgs) {
		for (i = 0; i < r->nnodes; i++) {
			size_t k;

			for (k = 0; k < r->nodes[i]->raw.n; k++)
				lines_add(l, xstrdup(r->nodes[i]->raw.v[k]));
		}
		if (l->n == 0) {
			t = xasprintf("The kernel said nothing about %s.", name);
			add_wrapped(l, t, u->dwidth);
			free(t);
		}
		lines_add(l, xstrdup(""));
		t = xasprintf("Press d to go back to the details of %s", name);
		add_wrapped(l, t, u->dwidth);
		free(t);
		if (nraw > 0)
			add_wrapped(l, "Press e to see what the lines mean",
			    u->dwidth);
		free(name);
		return;
	}
	switch (r->kind) {
	case R_NODE:
		for (i = 0; i < r->nnodes; i++) {
			if (r->nnodes > 1) {
				if (i > 0)
					lines_add(l, xstrdup(""));
				lines_add(l, xstrdup(r->nodes[i]->name));
			}
			detail_node(u, l, r->nodes[i]);
		}
		break;
	case R_RUN:
	case R_NODRIVER:
		if (r->kind == R_NODRIVER && r->nnodes == 1) {
			detail_node(u, l, r->nodes[0]);
			break;
		}
		lines_add(l, xasprintf("%zu devices; Right or Enter opens the row",
		    r->nnodes));
		lines_add(l, xstrdup(""));
		for (i = 0; i < r->nnodes; i++) {
			char *s = node_summary(u->m, r->nodes[i]);

			lines_add(l, xasprintf("%s  %s", node_label(r->nodes[i]),
			    s ? s : ""));
			free(s);
		}
		break;
	default:
		if (r->kind == R_OTHER) {
			lines_add(l, xstrdup(r->label));
			lines_add(l, xstrdup(""));
			lines_add(l, xstrdup("A boot message that names no device."));
		}
		if (r->summary)
			lines_add(l, xstrdup(r->summary));
		if (r->facts)
			lines_add(l, xstrdup(r->facts));
		if (r->kind == R_TITLE && strcmp(r->key, "t:loose") == 0)
			lines_add(l, xstrdup("Devices in hw.sensors that no attach "
			    "line names."));
		break;
	}
	/* The lines of the message buffer that name the devices of the row. */
	if (nraw > 0) {
		lines_add(l, xstrdup(""));
		t = xasprintf("Press d to see what the kernel said about %s "
		    "(%zu\tline%s)", name, nraw, nraw == 1 ? "" : "s");
		add_wrapped(l, t, u->dwidth);
		free(t);
		add_wrapped(l, "Press e to see what the lines mean", u->dwidth);
	}
	free(name);
}

/* An open row shows its children; a run or a group never stays open. */
static int
row_isopen(struct ui *u, const struct row *r)
{
	return r->haskids && ui_isopen(r->key, u) && r->kind != R_RUN &&
	    !(r->kind == R_NODRIVER && r->nnodes > 1);
}

/* The devices under a device, at every depth. */
static size_t
descendants(const struct node *n)
{
	const struct node *c;
	size_t k = 0;

	for (c = n->child; c != NULL; c = c->next)
		k += 1 + descendants(c);
	return k;
}

/*
 * The lines of the tree on the left of each row, and its mark: open,
 * closed or nothing to open.  The lines to the children start under the
 * mark.  From the last row up, more[d] says that a row of the same parent
 * follows at depth d.
 */
static char **
tree_prefixes(struct ui *u)
{
	size_t n = u->rows.n, i;
	int maxd = 0, d, k, *more;
	char **pre = xcalloc(n > 0 ? n : 1, sizeof(*pre));

	for (i = 0; i < n; i++)
		if (u->rows.v[i].depth > maxd)
			maxd = u->rows.v[i].depth;
	more = xcalloc(maxd + 1, sizeof(*more));
	for (i = n; i-- > 0; ) {
		struct row *r = &u->rows.v[i];
		struct buf b = { 0 };

		d = r->depth;
		buf_add(&b, " ");	/* apart from the line of the box */
		if (d > 0) {
			for (k = 1; k < d; k++)
				buf_add(&b, more[k] ? G->sbar : "  ");
			buf_add(&b, more[d] ? G->sbranch : G->slast);
		}
		buf_add(&b, !r->haskids ? (d > 0 ? G->sleaf : G->leaf) :
		    !row_isopen(u, r) ? G->closed : d > 0 ? G->sopen : G->open);
		pre[i] = buf_take(&b);
		more[d] = 1;
		for (k = d + 1; k <= maxd; k++)
			more[k] = 0;
	}
	free(more);
	return pre;
}

static void
draw_tree(struct ui *u, int y0, int h)
{
	int lw = COLS * 42 / 100, rw, i, pw;
	struct lines det = { 0 };
	char *title, **pre;
	size_t j;

	if (lw < 30)
		lw = 30;
	rw = COLS - lw;
	box_at(y0, 0, h, lw, "Devices");
	pre = tree_prefixes(u);
	if (u->sel < u->top)
		u->top = u->sel;
	if (u->sel >= u->top + (size_t)(h - 2))
		u->top = u->sel - (h - 3);
	for (i = 0; i < h - 2; i++) {
		struct row *r;
		struct buf b = { 0 };
		int attr = 0;

		j = u->top + i;
		if (j >= u->rows.n) {
			put_at(y0 + 1 + i, 1, "", lw - 2, 0);
			continue;
		}
		r = &u->rows.v[j];
		buf_add(&b, r->label);
		/* A closed device says how many devices it hides. */
		if (r->kind == R_NODE && r->haskids && !row_isopen(u, r) &&
		    r->last != NULL)
			buf_printf(&b, " (%zu)", descendants(r->last));
		if (r->facts != NULL) {
			buf_add(&b, "  ");
			buf_add(&b, r->facts);
		}
		if (j == u->sel)
			attr = A_REVERSE;
		else if (r->warn && u->colour)
			attr = COLOR_PAIR(1);
		else if (r->nnodes > 0 && r->nodes[0]->state == ST_DETACHED)
			attr = A_DIM;
		else if (r->nnodes > 0 && r->nodes[0]->isnew && u->colour)
			attr = COLOR_PAIR(2);
		/* The lines stay plain; the highlight is on the row's text. */
		pw = u8width(pre[j]);
		if (pw > lw - 2)
			pw = lw - 2;
		put_at(y0 + 1 + i, 1, pre[j], pw, 0);
		put_at(y0 + 1 + i, 1 + pw, b.s, lw - 2 - pw, attr);
		free(b.s);
	}
	for (j = 0; j < u->rows.n; j++)
		free(pre[j]);
	free(pre);
	if (u->rows.n == 0)
		return;
	u->dwidth = rw - 4;
	row_details(u, &u->rows.v[u->sel], &det);
	title = row_title(&u->rows.v[u->sel]);
	box_at(y0, lw, h, rw, title);
	free(title);
	/* PgUp and PgDn scroll the lines of d and e; the last page is full. */
	if (u->dfor != u->sel) {
		u->dtop = 0;
		u->dfor = u->sel;
	}
	if (det.n <= (size_t)(h - 2))
		u->dtop = 0;
	else if ((size_t)u->dtop > det.n - (h - 2))
		u->dtop = det.n - (h - 2);
	for (i = 0; i < h - 2; i++) {
		size_t k = u->dtop + i;

		if (i == h - 3 && det.n > k + 1 && (u->msgs || u->explain)) {
			char *more = xasprintf("PgDn: %zu more lines", det.n - k);

			put_at(y0 + 1 + i, lw + 2, more, rw - 4, A_REVERSE);
			free(more);
			break;
		}
		put_at(y0 + 1 + i, lw + 2, k < det.n ? det.v[k] : "", rw - 4, 0);
	}
	lines_free(&det);
}

/* Keys */

static void
open_path(struct ui *u, struct node *n)
{
	struct node *p;

	for (p = n->parent; p != NULL; p = p->parent)
		if (p->name != NULL)
			set_open(u, p->name, 1);
}

/* Selects the row that holds n, opening its parents, run or group. */
static int
select_node(struct ui *u, struct node *n)
{
	size_t i, k;
	int pass;

	open_path(u, n);
	for (pass = 0; pass < 2; pass++) {
		rebuild_rows(u);
		for (i = 0; i < u->rows.n; i++)
			for (k = 0; k < u->rows.v[i].nnodes; k++)
				if (u->rows.v[i].nodes[k] == n) {
					if (pass == 0 && (u->rows.v[i].kind == R_RUN ||
					    (u->rows.v[i].kind == R_NODRIVER &&
					    u->rows.v[i].nnodes > 1))) {
						set_open(u, u->rows.v[i].key, 1);
						goto again;
					}
					u->sel = i;
					return 1;
				}
again:		;
	}
	return 0;
}

static int
matches(struct model *m, struct node *n, const char *what)
{
	char *s;
	int hit;

	if (n->name && strcasestr(n->name, what))
		return 1;
	if (n->desc && strcasestr(n->desc, what))
		return 1;
	s = node_summary(m, n);
	hit = s != NULL && strcasestr(s, what) != NULL;
	free(s);
	return hit;
}

static void
find_next(struct ui *u, int dir)
{
	struct row *r;
	struct node *c;
	size_t i, start = 0, n = u->m->nnodes;

	if (u->find == NULL || *u->find == '\0') {
		snprintf(u->msg, sizeof(u->msg), " Nothing to find: press / first");
		return;
	}
	if (u->sel < u->rows.n && (r = &u->rows.v[u->sel])->nnodes > 0)
		start = r->nodes[0]->order;
	/* A new search goes to the device of that name first. */
	if (dir == 0) {
		if ((c = model_find(u->m, u->find)) != NULL &&
		    select_node(u, c)) {
			u->msg[0] = '\0';
			return;
		}
		dir = 1;
	}
	for (i = 1; i <= n; i++) {
		size_t k = dir > 0 ? (start + i) % n : (start + n - i) % n;

		c = u->m->nodes[k];
		if (matches(u->m, c, u->find) && select_node(u, c)) {
			u->msg[0] = '\0';
			return;
		}
	}
	snprintf(u->msg, sizeof(u->msg), " No device matches \"%s\"", u->find);
}

static char *
prompt(const char *question)
{
	struct buf b = { 0 };
	int ch;

	buf_add(&b, "");
	for (;;) {
		char *t = xasprintf(" %s%s", question, b.s);

		put_at(LINES - 1, 0, t, COLS, A_BOLD);
		free(t);
		refresh();
		ch = getch();
		if (ch == ERR)
			continue;
		if (ch == '\n' || ch == '\r' || ch == KEY_ENTER)
			return buf_take(&b);
		if (ch == 27) {
			free(b.s);
			return NULL;
		}
		if ((ch == KEY_BACKSPACE || ch == 127 || ch == 8) && b.len > 0) {
			b.s[--b.len] = '\0';
			continue;
		}
		if (ch >= 32 && ch < 127 && b.len < 64) {
			char c = ch;

			buf_addn(&b, &c, 1);
		}
	}
}

static int
ask_yes(const char *question)
{
	char *t = xasprintf(" %s", question);
	int ch;

	put_at(LINES - 1, 0, t, COLS, A_BOLD);
	free(t);
	refresh();
	timeout(-1);
	ch = getch();
	return ch == 'y' || ch == 'Y';
}

static void
go_parent(struct ui *u)
{
	size_t i;
	int depth = u->rows.v[u->sel].depth;

	for (i = u->sel; i > 0; i--)
		if (u->rows.v[i - 1].depth < depth) {
			u->sel = i - 1;
			return;
		}
}

static void
open_or_close(struct ui *u, int want)
{
	struct row *r = &u->rows.v[u->sel];
	int open;

	if (!r->haskids)
		return;
	open = row_isopen(u, r);
	if (want < 0)
		want = !open;
	if (want == open)
		return;
	set_open(u, r->key, want);
	rebuild_rows(u);
}

/* The drivers tab and the manuals */

/* The rows of the drivers tab: the drivers, then one for no driver. */
static size_t
drv_count(const struct ui *u)
{
	return u->ndrv + (u->nd.n > 0);
}

static void
rebuild_drivers(struct ui *u)
{
	char *keep = u->dsel < u->ndrv ? xstrdup(u->drv[u->dsel].driver) : NULL;
	size_t i;

	drivers_rows_free(u->drv, u->ndrv);
	free(u->ndn);
	lines_free(&u->nd);
	u->ndrv = drivers_rows(u->m, NULL, 0, &u->drv, &u->nd, &u->ndn);
	if (keep != NULL) {
		for (i = 0; i < u->ndrv; i++)
			if (strcmp(u->drv[i].driver, keep) == 0)
				u->dsel = i;
		free(keep);
	}
	if (u->dsel >= drv_count(u))
		u->dsel = drv_count(u) > 0 ? drv_count(u) - 1 : 0;
}

/* The page of a driver's manual: its own, or the page that names it. */
static const char *
driver_page(struct ui *u, const char *driver)
{
	const struct mdrv *d = model_manual(u->m, driver);

	return d != NULL ? d->page : driver;
}

/*
 * The sections of a manual and the line where each starts.  With attr, the
 * subsections too, after 2 blanks: "  The buses".
 */
static void
man_sections(const struct lines *t, const struct lines *attr,
    struct lines *sections, size_t **at)
{
	size_t i;
	int sub;

	*at = NULL;
	for (i = 0; i < t->n; i++) {
		sub = attr != NULL && i < attr->n &&
		    man_subheading(t->v[i], attr->v[i]);
		if (!sub && !man_heading(t->v[i]))
			continue;
		*at = xreallocarray(*at, sections->n + 1, sizeof(**at));
		(*at)[sections->n] = i;
		lines_add(sections, sub ? xasprintf("  %s", t->v[i] + 3) :
		    xstrdup(t->v[i]));
	}
}

#define MAN_LW	22	/* the left side of a manual */

static int
man_width(void)
{
	return COLS - MAN_LW - 3;
}

/* The manual on top, at the width of the screen; NULL if it went. */
static struct mcache *
man_top(struct ui *u)
{
	struct mpage *p = &u->mstack[u->mdepth - 1];
	struct mcache *c = manual(u, man_width(), p->sec, p->page);

	return c->ok ? c : NULL;
}

/* Opens the manual page(sec) over the screen. */
static void
man_open(struct ui *u, const char *page, const char *sec)
{
	struct mpage *p;

	if (!manual(u, man_width(), sec, page)->ok) {
		snprintf(u->msg, sizeof(u->msg), u->reader ?
		    " The manual %s(%s) cannot be read" :
		    " Manuals cannot be read: the reader process stopped", page, sec);
		return;
	}
	if (u->mdepth == MSTACK) {
		free(u->mstack[0].page);
		free(u->mstack[0].sec);
		memmove(&u->mstack[0], &u->mstack[1],
		    (MSTACK - 1) * sizeof(u->mstack[0]));
		u->mdepth--;
	}
	p = &u->mstack[u->mdepth++];
	p->page = xstrdup(page);
	p->sec = xstrdup(sec);
	p->top = 0;
	p->sel = 0;
	p->hit = 0;
}

static void
man_back(struct ui *u)
{
	if (u->mdepth == 0)
		return;
	u->mdepth--;
	free(u->mstack[u->mdepth].page);
	free(u->mstack[u->mdepth].sec);
}

/* The manual of the driver of a device. */
static void
man_of_node(struct ui *u, const struct node *n)
{
	if (n == NULL || n->driver == NULL) {
		snprintf(u->msg, sizeof(u->msg), " This row has no driver");
		return;
	}
	man_open(u, driver_page(u, n->driver), "4");
}

/* The network tab shows if there is an interface or a network card. */
static int
has_net(struct ui *u)
{
	struct nrow *r;
	size_t n = net_rows(u->m, &r);

	free(r);
	return n > 0;
}

static void
draw_tabs(struct ui *u, int y)
{
	static const char *const names[] = { "1 Tree", "2 Blocks", "3 Drivers",
	    "4 Interrupts", "5 Network", "6 QR" };
	int x = 1, i, on, net = has_net(u);

	put_at(y, 0, "", COLS, 0);
	for (i = 0; i < 6; i++) {
		char *t;

		if (i == TAB_INTR && u->m->nintr == 0)
			continue;
		if (i == TAB_NET && !net)
			continue;
		on = (int)u->tab == i && u->mdepth == 0;
		t = xasprintf(on ? "[%s]" : " %s ", names[i]);
		put_at(y, x, t, u8width(t), on ? A_REVERSE : 0);
		x += u8width(t) + 1;
		free(t);
	}
	if (u->mdepth > 0) {
		struct mpage *p = &u->mstack[u->mdepth - 1];
		char *t = xasprintf("[%s(%s)]", p->page, p->sec);

		put_at(y, x + 1, t, u8width(t), A_REVERSE);
		free(t);
	}
}

/* The width of the two sides of the drivers tab. */
static void
drivers_widths(int *lw, int *rw)
{
	*lw = COLS * 36 / 100;
	if (*lw < 28)
		*lw = 28;
	*rw = COLS - *lw;
}

/*
 * The manual on the right of the drivers tab: the page of the selected
 * driver, then the pages that its links opened.
 */
static void
dpage_clear(struct ui *u)
{
	while (u->ddepth > 0) {
		u->ddepth--;
		free(u->dstack[u->ddepth].page);
		free(u->dstack[u->ddepth].sec);
	}
}

static void
dpage_push(struct ui *u, const char *page, const char *sec)
{
	struct mpage *p;

	if (u->ddepth == MSTACK) {
		/* The driver's page stays; the oldest link goes. */
		free(u->dstack[1].page);
		free(u->dstack[1].sec);
		memmove(&u->dstack[1], &u->dstack[2],
		    (MSTACK - 2) * sizeof(u->dstack[0]));
		u->ddepth--;
	}
	p = &u->dstack[u->ddepth++];
	memset(p, 0, sizeof(*p));
	p->page = xstrdup(page);
	p->sec = xstrdup(sec);
}

/* The pages follow the selected driver: another driver starts again. */
static void
dpage_sync(struct ui *u)
{
	const char *d = u->dsel < u->ndrv ? u->drv[u->dsel].driver : NULL;
	int lw, rw;

	drivers_widths(&lw, &rw);
	u->dmw = rw - 4;
	if (d != NULL && u->dname != NULL && strcmp(d, u->dname) == 0 &&
	    u->ddepth > 0)
		return;
	if (d == NULL && u->dname == NULL)
		return;
	dpage_clear(u);
	free(u->dname);
	u->dname = d != NULL ? xstrdup(d) : NULL;
	if (d != NULL)
		dpage_push(u, driver_page(u, d), "4");
	else
		u->dfocus = 0;
}

static struct mcache *
dpage_text(struct ui *u)
{
	struct mpage *p = &u->dstack[u->ddepth - 1];

	return manual(u, u->dmw, p->sec, p->page);
}

/* The interrupts of the devices of a driver, added up: one line. */
static void
driver_intr(struct ui *u, struct drvrow *r, struct lines *head)
{
	unsigned long long total = 0;
	double now = 0;
	int any = 0, hasnow = 1;
	struct ihist *h;
	struct nintr ni;
	char *c, *t;
	size_t k;

	for (k = 0; k < r->n; k++) {
		if (node_intr(u->m, r->nodes[k], &ni) == 0)
			continue;
		any = 1;
		total += ni.total;
		if (u->live && (h = ihist_find(u, r->nodes[k]->name)) != NULL &&
		    h->nrate > 0)
			now += h->rate[h->nrate - 1];
		else if (ni.hasnow)
			now += ni.now;
		else
			hasnow = 0;
		free(ni.irqs);
	}
	if (!any)
		return;
	c = fmt_count(total);
	if (hasnow) {
		t = fmt_rate(now);
		lines_add(head, xasprintf("Interrupts: %s a second, %s since boot",
		    t, c));
		free(t);
	} else
		lines_add(head, xasprintf("Interrupts: %s since boot", c));
	free(c);
}

/*
 * The head of the right side, over the manual: the devices of the driver.
 * Returns the title.
 */
static char *
driver_head(struct ui *u, struct drvrow *r, struct lines *head)
{
	const struct mdrv *d = model_manual(u->m, r->driver);
	size_t k, nw = 8;

	if (d == NULL)
		lines_add(head, xstrdup("(no manual page)"));
	else if (strcmp(d->page, r->driver) != 0)
		lines_add(head, xasprintf("%s is described in %s(4)", r->driver,
		    d->page));
	for (k = 0; k < r->n && k < 3; k++)
		if (u8width(r->nodes[k]->name) + 1 > nw)
			nw = u8width(r->nodes[k]->name) + 1;
	for (k = 0; k < r->n && k < 3; k++) {
		struct node *n = r->nodes[k];
		char *s = node_summary(u->m, n), *pl = node_place(n);

		if (s == NULL || *s == '\0') {
			lines_add(head, xasprintf("%-*s %s", (int)nw, n->name,
			    pl ? pl : ""));
		} else {
			lines_add(head, xasprintf("%-*s %s", (int)nw, n->name, s));
			if (r->n <= 2 && pl != NULL)
				lines_add(head, xasprintf("%-*s %s", (int)nw, "", pl));
		}
		free(s);
		free(pl);
	}
	if (r->n > 3)
		lines_add(head, xasprintf("and %zu more", r->n - 3));
	driver_intr(u, r, head);
	return xasprintf("%s%s %s %zu device%s", d != NULL ? d->page : r->driver,
	    d != NULL ? "(4)" : "", G->dot, r->n, r->n == 1 ? "" : "s");
}

/* A part of a line of a manual to show in another way: a link, a match. */
struct mspan {
	size_t	 off, len;
	int	 attr;
};

static void	put_man(int, int, const char *, const char *, size_t,
		    const struct mspan *, size_t);

/* The right side for a driver: its devices, then the whole manual. */
static void
draw_dpane(struct ui *u, int y0, int x, int h, int w)
{
	struct mpage *p = &u->dstack[u->ddepth - 1];
	struct mcache *c = dpage_text(u);
	struct lines head = { 0 }, none = { 0 }, *text;
	struct mstop *hits = NULL, *stop = NULL;
	struct buf rule = { 0 };
	size_t i, k, rows, nhits = 0;
	char *title;
	int y;

	if (u->ddepth == 1)
		title = driver_head(u, &u->drv[u->dsel], &head);
	else
		title = xasprintf("%s(%s)", p->page, p->sec);
	if (!c->ok)
		lines_add(&head, xasprintf("The manual %s(%s) cannot be read",
		    p->page, p->sec));
	if (head.n > 0 && c->ok) {
		for (y = 0; y < w - 4; y++)
			buf_add(&rule, G->h);
		lines_add(&head, buf_take(&rule));
	}
	text = c->ok ? &c->text : &none;
	box_draw(y0, x, h, w, title, u->dfocus);
	free(title);
	for (y = 0; y < h - 2 && (size_t)y < head.n; y++)
		put_at(y0 + 1 + y, x + 2, head.v[y], w - 4, 0);
	rows = h - 2 > (int)head.n ? (size_t)(h - 2) - head.n : 0;
	u->drows = rows > 0 ? rows : 1;
	if (p->top + rows > text->n)
		p->top = text->n > rows ? text->n - rows : 0;
	if (u->dfocus && c->ok && p->sel < c->nstops)
		stop = &c->stops[p->sel];
	if (p->hit > 0 && u->mfind != NULL)
		nhits = man_matches(text, u->mfind, &hits);
	for (y = 0; (size_t)y < rows; y++) {
		struct mspan sp[32];
		size_t nsp = 0;
		int ty = y0 + 1 + (int)head.n + y;

		i = p->top + y;
		if ((size_t)y + 1 == rows && text->n > i + 1) {
			char *more = xasprintf("PgDn: %zu more lines",
			    text->n - i);

			put_at(ty, x + 2, more, w - 4, A_REVERSE);
			free(more);
			break;
		}
		if (i < text->n && stop != NULL && stop->line == i)
			sp[nsp++] = (struct mspan){ stop->off, stop->len,
			    A_REVERSE };
		for (k = 0; i < text->n && k < nhits && nsp < 32; k++)
			if (hits[k].line == i)
				sp[nsp++] = (struct mspan){ hits[k].off,
				    hits[k].len, A_REVERSE |
				    (u->colour ? COLOR_PAIR(1) : 0) };
		put_man(ty, x + 2, i < text->n ? text->v[i] : "",
		    i < text->n ? c->attr.v[i] : NULL, w - 4, sp, nsp);
	}
	free(hits);
	lines_free(&head);
}

static void
draw_drivers(struct ui *u, int y0, int h)
{
	int lw, rw, i, hint;
	struct lines det = { 0 };
	size_t n = drv_count(u), k, dw = 4;
	char *title;

	dpage_sync(u);
	drivers_widths(&lw, &rw);
	for (k = 0; k < u->ndrv; k++)
		if (u8width(u->drv[k].devices) > dw)
			dw = u8width(u->drv[k].devices);
	if (dw > (size_t)lw / 2)
		dw = lw / 2;
	title = xasprintf("Drivers %zu", u->ndrv);
	box_at(y0, 0, h, lw, title);
	free(title);
	if (u->dsel < u->dlist)
		u->dlist = u->dsel;
	if (u->dsel >= u->dlist + (size_t)(h - 2))
		u->dlist = u->dsel - (h - 3);
	for (i = 0; i < h - 2; i++) {
		struct buf b = { 0 };
		int attr = 0;

		k = u->dlist + i;
		if (k < u->ndrv) {
			char *c = u8cut(u->drv[k].devices, dw, G->more);

			put_padded(&b, c, dw);
			buf_printf(&b, "  %s", u->drv[k].driver);
			free(c);
		} else if (k < n) {
			char *c = xasprintf("%zu device%s", u->nd.n,
			    u->nd.n == 1 ? "" : "s"), *cut = u8cut(c, dw, G->more);

			put_padded(&b, cut, dw);
			free(cut);
			buf_printf(&b, "  %s no driver", G->warn);
			free(c);
			if (u->colour)
				attr = COLOR_PAIR(1);
		}
		put_at(y0 + 1 + i, 1, b.s ? b.s : "", lw - 2, k == u->dsel ?
		    A_REVERSE : attr);
		free(b.s);
	}
	if (n == 0) {
		box_at(y0, lw, h, rw, "");
		return;
	}
	if (u->dsel < u->ndrv) {
		draw_dpane(u, y0, lw, h, rw);
		return;
	}
	lines_add(&det, xstrdup("No driver attached to these devices."));
	lines_add(&det, xstrdup(""));
	for (k = 0; k < u->nd.n; k++)
		lines_add(&det, xasprintf("\"%s\", found on %s", u->nd.v[k],
		    u->ndn[k]->pname ? u->ndn[k]->pname : "?"));
	box_at(y0, lw, h, rw, "no driver");
	/* The last line says what t does. */
	hint = h >= 10 ? h - 3 : h;
	for (i = 0; i < h - 2; i++)
		if (i < hint)
			put_at(y0 + 1 + i, lw + 2, (size_t)i < det.n ? det.v[i] : "",
			    rw - 4, 0);
	if (hint < h)
		put_at(y0 + 1 + hint, lw + 2, "t shows them in the tree", rw - 4,
		    A_DIM);
	lines_free(&det);
}

/* A line of a manual with its looks (see man_overstrike()) and spans. */
static void
put_man(int y, int x, const char *s, const char *a, size_t width,
    const struct mspan *sp, size_t nsp)
{
	size_t i = 0, col = 0, k, n, room = width, alen = a ? strlen(a) : 0;
	size_t mw = u8width(G->more);
	int at;

	if (u8width(s) > width)
		room = width > mw ? width - mw : 0;
	move(y, x);
	while (s[i] != '\0' && col < room) {
		for (n = 1; s[i + n] != '\0' &&
		    ((unsigned char)s[i + n] & 0xc0) == 0x80; n++)
			;
		at = 0;
		if (i < alen)
			at = a[i] == 'b' ? A_BOLD : a[i] == 'u' ? A_UNDERLINE :
			    a[i] == 'B' ? A_BOLD | A_UNDERLINE : 0;
		for (k = 0; k < nsp; k++)
			if (i >= sp[k].off && i < sp[k].off + sp[k].len)
				at |= sp[k].attr;
		attrset(at);
		addnstr(s + i, n);
		i += n;
		col++;
	}
	attrset(0);
	if (room < width) {
		addstr(G->more);
		col += mw;
	}
	while (col++ < width)
		addch(' ');
}

static void
draw_manual(struct ui *u, int y0, int h)
{
	struct mpage *p = &u->mstack[u->mdepth - 1];
	struct mcache *c = man_top(u);
	struct lines none = { 0 }, *text = c != NULL ? &c->text : &none;
	struct lines sec = { 0 }, links = { 0 }, left = { 0 };
	struct mstop *stop = NULL, *hits = NULL;
	size_t *at = NULL, i, k, nhits = 0, cur = (size_t)-1, rev = (size_t)-1;
	size_t ltop = 0, rows = h > 2 ? h - 2 : 0, hs = (size_t)-1;
	int rw = COLS - MAN_LW, y, seelink = 0;
	char *t, *sel = NULL;

	man_sections(text, c != NULL ? &c->attr : NULL, &sec, &at);
	man_links(text, &links);
	if (c != NULL && p->sel >= c->nstops)
		p->sel = c->nstops > 0 ? c->nstops - 1 : 0;
	if (c != NULL && p->sel < c->nstops) {
		stop = &c->stops[p->sel];
		sel = xstrndup(text->v[stop->line] + stop->off, stop->len);
	}
	/*
	 * The left side: sections, the devices of the driver, the links.  The
	 * mark is on the selected link of SEE ALSO, or else on the section of
	 * the selected heading or link.
	 */
	for (i = 0; stop != NULL && i < sec.n; i++)
		if (at[i] <= stop->line && (i + 1 == sec.n || at[i + 1] > stop->line))
			hs = i;
	seelink = hs != (size_t)-1 && !stop->heading &&
	    strcmp(sec.v[hs], "SEE ALSO") == 0 && in_lines(&links, sel);
	for (i = 0; i < sec.n; i++) {
		int here = i == hs && !seelink;

		if (here) {
			cur = left.n;
			if (stop->heading)
				rev = left.n;
		}
		lines_add(&left, xasprintf("%s %s", here ? G->sel : " ",
		    sec.v[i]));
	}
	if (strcmp(p->sec, "4") == 0) {
		struct buf b = { 0 };

		for (k = 0; k < u->m->nnodes; k++) {
			struct node *n = u->m->nodes[k];

			if (n->name != NULL && n->driver != NULL &&
			    strcmp(driver_page(u, n->driver), p->page) == 0)
				buf_printf(&b, "%s%s", b.len ? " " : "", n->name);
		}
		if (b.len) {
			lines_add(&left, xstrdup(""));
			lines_add(&left, xstrdup("Devices"));
			lines_add(&left, xasprintf("  %s", b.s));
		}
		free(b.s);
	}
	if (links.n > 0) {
		lines_add(&left, xstrdup(""));
		lines_add(&left, xstrdup("See also"));
		for (i = 0; i < links.n; i++) {
			int on = seelink && strcmp(sel, links.v[i]) == 0;

			if (on)
				cur = rev = left.n;
			lines_add(&left, xasprintf("%s %s", on ? G->sel : " ",
			    links.v[i]));
		}
	}
	if (cur != (size_t)-1 && rows > 0 && cur >= rows)
		ltop = cur - (rows - 1);
	t = xasprintf("%s(%s)", p->page, p->sec);
	box_at(y0, 0, h, MAN_LW, t);
	free(t);
	for (y = 0; y < (int)rows; y++) {
		i = ltop + y;
		put_at(y0 + 1 + y, 1, i < left.n ? left.v[i] : "", MAN_LW - 2,
		    i == rev ? A_REVERSE : 0);
	}
	/* The right side: the text, the selected place and the matches. */
	box_at(y0, MAN_LW, h, rw, "manual");
	if (p->top + rows > text->n)
		p->top = text->n > rows ? text->n - rows : 0;
	if (p->hit > 0 && u->mfind != NULL)
		nhits = man_matches(text, u->mfind, &hits);
	for (y = 0; y < (int)rows; y++) {
		struct mspan sp[32];
		size_t nsp = 0;

		i = p->top + y;
		if (i < text->n && stop != NULL && stop->line == i)
			sp[nsp++] = (struct mspan){ stop->off, stop->len,
			    A_REVERSE };
		for (k = 0; i < text->n && k < nhits && nsp < 32; k++)
			if (hits[k].line == i)
				sp[nsp++] = (struct mspan){ hits[k].off,
				    hits[k].len, A_REVERSE |
				    (u->colour ? COLOR_PAIR(1) : 0) };
		put_man(y0 + 1 + y, MAN_LW + 1, i < text->n ? text->v[i] : "",
		    i < text->n && c != NULL ? c->attr.v[i] : NULL, rw - 2,
		    sp, nsp);
	}
	free(hits);
	free(sel);
	free(at);
	lines_free(&sec);
	lines_free(&links);
	lines_free(&left);
}

static int
man_visible(const struct mpage *p, size_t line, size_t rows)
{
	return line >= p->top && line < p->top + rows;
}

/* Shows the place s of a manual: a heading at the top of the text. */
static void
man_show(struct mpage *p, const struct mstop *s, size_t rows)
{
	if (s->heading || s->line < p->top)
		p->top = s->line;
	else if (s->line >= p->top + rows)
		p->top = s->line - rows + 1;
}

/*
 * The next match of the word to find in a manual (dir 1), the match before
 * (-1), or the first one from the text on the screen (0).
 */
static void
man_find(struct ui *u, struct mcache *c, struct mpage *p, int dir,
    size_t rows)
{
	struct mstop *m;
	size_t n, k;

	if (u->mfind == NULL) {
		snprintf(u->msg, sizeof(u->msg), " Nothing to find: press / first");
		return;
	}
	if ((n = man_matches(&c->text, u->mfind, &m)) == 0) {
		p->hit = 0;
		snprintf(u->msg, sizeof(u->msg), " Nothing in %s(%s) matches "
		    "\"%s\"", p->page, p->sec, u->mfind);
		return;
	}
	if (dir == 0 || p->hit == 0 || p->hit > n) {
		for (k = 0; k < n && m[k].line < p->top; k++)
			;
		if (k == n)
			k = 0;
	} else if (dir > 0)
		k = p->hit % n;
	else
		k = (p->hit + n - 2) % n;
	p->hit = k + 1;
	if (!man_visible(p, m[k].line, rows))
		p->top = m[k].line;
	snprintf(u->msg, sizeof(u->msg), " Match %zu of %zu for \"%s\"", k + 1,
	    n, u->mfind);
	free(m);
}

/*
 * M: the manual on top in man(1) and its pager, which the reader child
 * runs in the terminal.  The screen waits, and ignores ^C and ^\ as the
 * child does; ^Z stops it with the pager, and curses must not draw the
 * screen over the pager when they go on.
 */
static void
man_external(struct ui *u, const struct mpage *p)
{
	const char *arch = u->m->machine ? u->m->machine : "";
	struct sigaction ign, dfl, oint, oquit, otstp;
	int32_t st = 0;
	int bad;

	if (!u->reader) {
		snprintf(u->msg, sizeof(u->msg), " Manuals cannot be read: the "
		    "reader process stopped");
		return;
	}
	memset(&ign, 0, sizeof(ign));
	sigemptyset(&ign.sa_mask);
	dfl = ign;
	ign.sa_handler = SIG_IGN;
	dfl.sa_handler = SIG_DFL;
	def_prog_mode();
	endwin();
	sigaction(SIGINT, &ign, &oint);
	sigaction(SIGQUIT, &ign, &oquit);
	sigaction(SIGTSTP, &dfl, &otstp);
	bad = write_all(u->req, "M", 1) == -1 || send_word(u->req, arch) ||
	    send_word(u->req, p->sec) || send_word(u->req, p->page) ||
	    read_all(u->resp, &st, sizeof(st)) == -1;
	sigaction(SIGTSTP, &otstp, NULL);
	sigaction(SIGQUIT, &oquit, NULL);
	sigaction(SIGINT, &oint, NULL);
	reset_prog_mode();
	clear();
	if (bad) {
		u->reader = 0;
		snprintf(u->msg, sizeof(u->msg), " Manuals cannot be read: the "
		    "reader process stopped");
	} else if (st != 0)
		snprintf(u->msg, sizeof(u->msg), " man(1) stopped with status %d",
		    (int)st);
}

/* What a key in a manual asks of the screen. */
enum mact { MA_NONE, MA_LINK, MA_BACK, MA_CLOSE };

/*
 * The keys of the manual p, with rows lines of its text on the screen.  For
 * MA_LINK, *link is the page of the link and *sec its section, to free.
 */
static enum mact
man_page_key(struct ui *u, struct mpage *p, struct mcache *c, int ch,
    size_t rows, char **link, char **sec)
{
	struct mstop *st;
	size_t page = rows, ns = c->nstops, s;
	switch (ch) {
	case KEY_UP: case 'k':
		if (p->top > 0)
			p->top--;
		break;
	case KEY_DOWN: case 'j':
		p->top++;
		break;
	case KEY_PPAGE:
		p->top = p->top > page ? p->top - page : 0;
		break;
	case KEY_NPAGE: case ' ':
		p->top += page;
		break;
	case KEY_HOME: case 'g':
		p->top = 0;
		break;
	case KEY_END: case 'G':
		p->top = c->text.n;
		break;
	case '\t': case KEY_BTAB:
		if (ns == 0)
			break;
		if (p->sel < ns && man_visible(p, c->stops[p->sel].line, rows))
			s = ch == '\t' ? (p->sel + 1) % ns : (p->sel + ns - 1) % ns;
		else if (ch == '\t') {
			/* After a scroll, Tab starts from the text on the screen. */
			for (s = 0; s < ns && c->stops[s].line < p->top; s++)
				;
			if (s == ns)
				s = 0;
		} else {
			for (s = ns; s > 0 && c->stops[s - 1].line >= p->top + rows;
			    s--)
				;
			s = s > 0 ? s - 1 : ns - 1;
		}
		p->sel = s;
		man_show(p, &c->stops[s], rows);
		break;
	case '\n': case '\r': case KEY_ENTER:
		if (p->sel >= ns)
			break;
		st = &c->stops[p->sel];
		if (st->heading || !man_visible(p, st->line, rows))
			man_show(p, st, rows);
		else {
			char *l = xstrndup(c->text.v[st->line] + st->off, st->len);
			char *o = strchr(l, '(');

			*o++ = '\0';
			o[strlen(o) - 1] = '\0';
			*sec = xstrdup(o);
			*link = l;
			return MA_LINK;
		}
		break;
	case '/': {
		char *f = prompt("Find in the manual: ");

		if (f != NULL && *f != '\0') {
			free(u->mfind);
			u->mfind = f;
			man_find(u, c, p, 0, rows);
		} else
			free(f);
		break;
	}
	case 'n':
		man_find(u, c, p, 1, rows);
		break;
	case 'N':
		man_find(u, c, p, -1, rows);
		break;
	case 'M':
		man_external(u, p);
		break;
	case 27: case KEY_LEFT: case 'h': case KEY_BACKSPACE: case 127: case 8:
		return MA_BACK;
	case 'm':
		return MA_CLOSE;
	default:
		break;
	}
	return MA_NONE;
}

/* The keys of the manual reader. */
static void
man_key(struct ui *u, int ch, int page)
{
	struct mcache *c = man_top(u);
	char *link = NULL, *sec = NULL;

	if (c == NULL) {
		man_back(u);
		return;
	}
	switch (man_page_key(u, &u->mstack[u->mdepth - 1], c, ch, page, &link,
	    &sec)) {
	case MA_LINK:
		man_open(u, link, sec);
		break;
	case MA_BACK:
		man_back(u);
		break;
	case MA_CLOSE:
		while (u->mdepth > 0)
			man_back(u);
		break;
	default:
		break;
	}
	free(link);
	free(sec);
}

static int
driver_matches(struct ui *u, size_t k, const char *what)
{
	const struct mdrv *d = model_manual(u->m, u->drv[k].driver);
	size_t i;

	if (strcasestr(u->drv[k].driver, what) != NULL ||
	    (d != NULL && (strcasestr(d->desc, what) != NULL ||
	    strcasestr(d->page, what) != NULL)))
		return 1;
	for (i = 0; i < u->drv[k].n; i++)
		if (strcasestr(u->drv[k].nodes[i]->name, what) != NULL)
			return 1;
	return 0;
}

static void
find_driver(struct ui *u, int dir)
{
	size_t i, n = u->ndrv;

	if (u->find == NULL || *u->find == '\0') {
		snprintf(u->msg, sizeof(u->msg), " Nothing to find: press / first");
		return;
	}
	for (i = dir == 0 ? 0 : 1; i <= n && n > 0; i++) {
		size_t k = dir >= 0 ? (u->dsel + i) % n : (u->dsel + n - i) % n;

		if (driver_matches(u, k, u->find)) {
			u->dsel = k;
			return;
		}
	}
	snprintf(u->msg, sizeof(u->msg), " No driver matches \"%s\"", u->find);
}

/* Into the manual on the right: its first heading or link on the screen. */
static void
dpane_enter(struct ui *u)
{
	struct mpage *p = &u->dstack[u->ddepth - 1];
	struct mcache *c = dpage_text(u);
	size_t s;

	if (!c->ok) {
		snprintf(u->msg, sizeof(u->msg), u->reader ?
		    " The manual %s(%s) cannot be read" :
		    " Manuals cannot be read: the reader process stopped",
		    p->page, p->sec);
		return;
	}
	u->dfocus = 1;
	if (c->nstops == 0)
		return;
	for (s = 0; s < c->nstops && c->stops[s].line < p->top; s++)
		;
	if (s == c->nstops)
		s = 0;
	p->sel = s;
	man_show(p, &c->stops[s], u->drows);
}

/*
 * A link in the manual on the right: a page of a driver of this machine
 * selects the driver; another page opens over it.
 */
static void
dpane_link(struct ui *u, const char *page, const char *sec)
{
	size_t k;
	int pass;

	for (pass = 0; pass < 2 && strcmp(sec, "4") == 0; pass++)
		for (k = 0; k < u->ndrv; k++)
			if (strcmp(pass == 0 ? u->drv[k].driver :
			    driver_page(u, u->drv[k].driver), page) == 0) {
				u->dsel = k;
				dpage_sync(u);
				dpane_enter(u);
				return;
			}
	if (!manual(u, u->dmw, sec, page)->ok) {
		snprintf(u->msg, sizeof(u->msg), u->reader ?
		    " The manual %s(%s) cannot be read" :
		    " Manuals cannot be read: the reader process stopped", page, sec);
		return;
	}
	dpage_push(u, page, sec);
	dpane_enter(u);
}

/* The keys of the manual on the right of the drivers tab. */
static void
dpane_key(struct ui *u, int ch)
{
	struct mpage *p = &u->dstack[u->ddepth - 1];
	struct mcache *c = dpage_text(u);
	char *link = NULL, *sec = NULL;
	size_t ns = c->nstops;
	int seen;

	if (!c->ok) {
		u->dfocus = 0;
		return;
	}
	/* Tab after the last heading or link goes back to the list. */
	seen = p->sel < ns && man_visible(p, c->stops[p->sel].line, u->drows);
	if ((ch == '\t' && (ns == 0 || (seen && p->sel + 1 == ns))) ||
	    (ch == KEY_BTAB && (ns == 0 || (seen && p->sel == 0)))) {
		u->dfocus = 0;
		return;
	}
	switch (man_page_key(u, p, c, ch, u->drows, &link, &sec)) {
	case MA_LINK:
		dpane_link(u, link, sec);
		break;
	case MA_BACK:
		if (u->ddepth > 1) {
			u->ddepth--;
			free(u->dstack[u->ddepth].page);
			free(u->dstack[u->ddepth].sec);
		} else
			u->dfocus = 0;
		break;
	case MA_CLOSE:
		/* m: the page in the reader, with its sections on the left. */
		man_open(u, p->page, p->sec);
		break;
	default:
		break;
	}
	free(link);
	free(sec);
}

static void
drivers_key(struct ui *u, int ch, int page)
{
	size_t n = drv_count(u);
	struct mpage *p;

	if (n == 0)
		return;
	dpage_sync(u);
	if (u->dfocus && u->ddepth > 0 && ch != 't') {
		dpane_key(u, ch);
		return;
	}
	p = u->ddepth > 0 ? &u->dstack[u->ddepth - 1] : NULL;
	switch (ch) {
	case KEY_UP: case 'k':
		if (u->dsel > 0)
			u->dsel--;
		break;
	case KEY_DOWN: case 'j':
		if (u->dsel + 1 < n)
			u->dsel++;
		break;
	case KEY_PPAGE:
		/* PgUp and PgDn scroll the manual on the right. */
		if (p != NULL)
			p->top = p->top > u->drows ? p->top - u->drows : 0;
		break;
	case KEY_NPAGE: case ' ':
		if (p != NULL)
			p->top += u->drows;	/* the draw keeps it in the text */
		break;
	case KEY_HOME: case 'g':
		u->dsel = 0;
		break;
	case KEY_END: case 'G':
		u->dsel = n - 1;
		break;
	case '\t': case '\n': case '\r': case KEY_ENTER: case KEY_RIGHT: case 'l':
		if (p != NULL)
			dpane_enter(u);
		else
			snprintf(u->msg, sizeof(u->msg), " These devices have no "
			    "driver, so no manual");
		break;
	case 'm':
		if (p != NULL)
			man_open(u, p->page, p->sec);
		else
			snprintf(u->msg, sizeof(u->msg), " These devices have no "
			    "driver, so no manual");
		break;
	case 'M':
		if (p != NULL)
			man_external(u, p);
		break;
	case 't':
		u->dfocus = 0;
		if (select_node(u, u->dsel < u->ndrv ? u->drv[u->dsel].nodes[0] :
		    u->ndn[0])) {
			u->tab = TAB_TREE;
			u->dtop = 0;
		}
		break;
	case '/': {
		char *f = prompt("Find a driver: ");

		if (f != NULL) {
			free(u->find);
			u->find = f;
			find_driver(u, 0);
		}
		break;
	}
	case 'n':
		find_driver(u, 1);
		break;
	case 'N':
		find_driver(u, -1);
		break;
	default:
		break;
	}
	(void)page;
}

/* The interrupts tab */

/* The rows of the tab, in order, with the rates of the live screen. */
static size_t
irows(struct ui *u, struct irow **r)
{
	size_t n = intr_rows(u->m, r), i;
	struct ihist *h;

	for (i = 0; u->live && i < n; i++)
		if ((h = ihist_find(u, (*r)[i].name)) != NULL && h->nrate > 0) {
			(*r)[i].now = h->rate[h->nrate - 1];
			(*r)[i].hasnow = 1;
		}
	intr_sort(*r, n, u->isort);
	return n;
}

/* The selected row: the one of u->iname, which the selection follows. */
static size_t
irow_sel(struct ui *u, const struct irow *r, size_t n)
{
	size_t i;

	for (i = 0; u->iname != NULL && i < n; i++)
		if (strcmp(r[i].name, u->iname) == 0)
			return i;
	free(u->iname);
	u->iname = n > 0 ? xstrdup(r[0].name) : NULL;
	return 0;
}

/* The rate of one counter now: of the live screen, or of two samples. */
static int
counter_rate(struct ui *u, const struct intr *e, double *rate)
{
	char key[96];
	struct ihist *h;

	if (u->live) {
		snprintf(key, sizeof(key), "#%s/%d", e->name, e->vector);
		if ((h = ihist_find(u, key)) != NULL && h->nrate > 0) {
			*rate = h->rate[h->nrate - 1];
			return 1;
		}
	}
	return intr_rate(u->m, e, rate);
}

static int
cmp_ivec(const void *a, const void *b)
{
	const struct intr *x = *(const struct intr *const *)a;
	const struct intr *y = *(const struct intr *const *)b;

	if (x->vector != y->vector)
		return x->vector < y->vector ? -1 : 1;
	return strcmp(x->name, y->name);
}

/* The facts of a row, for the right side. */
static void
irow_details(struct ui *u, const struct irow *r, struct lines *l, int width)
{
	struct model *m = u->m;
	struct node *n = r->node;
	const struct mdrv *man = n != NULL ? model_manual(m, n->driver) : NULL;
	struct ihist *h = u->live ? ihist_find(u, r->name) : NULL;
	const struct intr **v = NULL;
	const char *kind, *drv = n != NULL ? n->driver : NULL;
	struct lines shared = { 0 };
	size_t nv = 0, i, k, best = 0;
	int queues = 0, nic;
	double rate, sum = 0, top = 0;
	char *c, *t, buf[32], irq[16];

	if (r->kernel && strcmp(r->name, "clock") == 0)
		add_wrapped(l, "Not a device: the clock interrupt of the kernel. "
		    "The kernel keeps the time with it, and runs the scheduler "
		    "and the timeouts of the drivers. Its rate stays the same "
		    "when the machine is idle.", width);
	else if (r->kernel)
		add_wrapped(l, "Not a device: interrupts that one CPU sends to "
		    "another, for example to give it work.", width);
	else if (n == NULL) {
		c = xasprintf("Not in the tree: no device of the boot messages "
		    "has the name %s.", r->name);
		add_wrapped(l, c, width);
		free(c);
	} else {
		if (man != NULL)
			lines_add(l, xasprintf("%s(4): %s", man->page, man->desc));
		if ((c = node_place(n)) != NULL)
			lines_add(l, c);
	}
	lines_add(l, xstrdup(""));
	for (i = 0; i < m->nintr; i++)
		if (intr_of(r, &m->intr[i])) {
			v = xreallocarray(v, nv + 1, sizeof(*v));
			v[nv++] = &m->intr[i];
			if (strchr(m->intr[i].name, ':') != NULL)
				queues = 1;
		}
	if (nv > 1)
		qsort(v, nv, sizeof(*v), cmp_ivec);
	lines_add(l, xasprintf("%-5s%-14s%11s  %6s", "IRQ", "VECTOR",
	    "SINCE BOOT", "NOW/s"));
	for (i = 0; i < nv; i++) {
		const char *role = intr_role(r, v[i], queues, buf, sizeof(buf));

		if (v[i]->vector >= 0)
			snprintf(irq, sizeof(irq), "%d", v[i]->vector);
		else
			strlcpy(irq, "-", sizeof(irq));
		c = fmt_count(intr_count(m, v[i]));
		if (counter_rate(u, v[i], &rate)) {
			t = fmt_rate(rate);
			sum += rate;
			if (rate > top) {
				top = rate;
				best = i;
			}
		} else
			t = xstrdup("-");
		lines_add(l, xasprintf("%-5s%-14s%11s  %6s", irq,
		    role != NULL ? role : v[i]->name, c, t));
		free(c);
		free(t);
		/* Another device on the same line: not MSI, not the kernel. */
		for (k = 0; v[i]->vector > 0 && k < m->nintr; k++) {
			const struct intr *o = &m->intr[k];
			const char *on = o->node != NULL ? o->node->name : o->name;

			if (o->vector == v[i]->vector && !intr_of(r, o) &&
			    !(o->node == NULL && intr_kernel(o->name)) &&
			    !in_lines(&shared, on))
				lines_add(&shared, xasprintf("%d %s", o->vector, on));
		}
	}
	if (nv > 1) {
		c = fmt_count(r->total);
		t = r->hasnow ? fmt_rate(r->now) : xstrdup("-");
		lines_add(l, xasprintf("%-5s%-14s%11s  %6s", "", "all", c, t));
		free(c);
		free(t);
	}
	if (h != NULL && h->nrate > 0) {
		lines_add(l, xstrdup(""));
		rate_chart(h->rate, h->nrate, width > 0 ? (size_t)width : 0,
		    "Interrupts a second", "No interrupts", fmt_rate, l);
	} else if (!r->hasnow && r->avg > 0) {
		t = fmt_rate(r->avg);
		lines_add(l, xasprintf("average    %s a second since boot", t));
		free(t);
	}
	/* What the numbers say, in words. */
	lines_add(l, xstrdup(""));
	nic = drv != NULL && (strcmp(drv, "igc") == 0 || strcmp(drv, "ix") == 0);
	if (r->total == 0)
		add_wrapped(l, "No interrupts since boot.", width);
	kind = intr_msi(n);
	if (nic && queues)
		add_wrapped(l, strcmp(drv, "igc") == 0 ?
		    "MSI-X: one vector for each queue, and one for the link." :
		    "MSI-X: one vector for each queue, and one for the link and "
		    "other events.", width);
	else if (kind != NULL && nv > 1) {
		c = xasprintf("%s: %zu vectors, which no other device shares.",
		    kind, nv);
		add_wrapped(l, c, width);
		free(c);
	} else if (kind != NULL) {
		c = xasprintf("%s: a vector that no other device shares.", kind);
		add_wrapped(l, c, width);
		free(c);
	} else if (n != NULL && n->parent != NULL && n->parent->pcibus >= 0)
		add_wrapped(l, "A PCI interrupt line, which other devices can "
		    "share.", width);
	if (nv > 1 && sum > 0 && top / sum >= 0.5) {
		const char *role = intr_role(r, v[best], queues, buf, sizeof(buf));

		c = xasprintf("%s has %d%% of the interrupts now.",
		    role != NULL ? role : v[best]->name,
		    (int)(top / sum * 100 + 0.5));
		if (role != NULL)
			c[0] = toupper((unsigned char)c[0]);
		add_wrapped(l, c, width);
		free(c);
	}
	if (nic && queues)
		add_wrapped(l, "The card spreads the connections over its queues, "
		    "and one connection stays on one queue.", width);
	for (i = 0; i < shared.n; i++) {
		char *sp = strchr(shared.v[i], ' ');

		*sp++ = '\0';
		c = xasprintf("Shares IRQ %s with %s.", shared.v[i], sp);
		add_wrapped(l, c, width);
		free(c);
	}
	lines_free(&shared);
	free(v);
	if (n != NULL && n->pci != NULL) {
		lines_add(l, xstrdup(""));
		pci_lines(n->pci, l, width);
	}
}

static void
draw_intr(struct ui *u, int y0, int h)
{
	struct irow *r;
	struct lines det = { 0 };
	size_t n = irows(u, &r), sel = irow_sel(u, r, n), i, nbusy = 0;
	size_t rows = h > 3 ? h - 3 : 0, ds, total;
	int lw = COLS * 40 / 100, rw, y, graph, anynow = 0, hint;
	double sum = 0;
	char *t, *c;

	if (lw < 34)
		lw = 34;
	if (lw > 44)
		lw = 44;
	rw = COLS - lw;
	for (i = 0; i < n; i++) {
		if (r[i].hasnow) {
			sum += r[i].now;
			anynow = 1;
		}
		if (r[i].total > 0)
			nbusy++;
	}
	if (anynow) {
		c = fmt_rate(sum);
		t = xasprintf("Interrupts %s %s a second", G->dot, c);
		free(c);
	} else
		t = xasprintf("Interrupts %s since boot", G->dot);
	box_at(y0, 0, h, lw, t);
	free(t);
	graph = u->live && !u->isort;
	if (graph)
		t = xasprintf("  %-10s %6s", "DEVICE", anynow ? "NOW/s" :
		    "AVG/s");
	else
		t = xasprintf("  %-10s %6s  %11s", "DEVICE", anynow ? "NOW/s" :
		    "AVG/s", "SINCE BOOT");
	put_at(y0 + 1, 1, t, lw - 2, 0);
	free(t);
	/* A line "None since boot" stands before the rows at 0. */
	total = n + (nbusy < n);
	ds = sel + (sel >= nbusy && nbusy < n);
	if (ds < u->itop)
		u->itop = ds;
	if (rows > 0 && ds >= u->itop + rows)
		u->itop = ds - rows + 1;
	for (y = 0; (size_t)y < rows; y++) {
		size_t d = u->itop + y, k;
		char *third;

		if (d >= total) {
			put_at(y0 + 2 + y, 1, "", lw - 2, 0);
			continue;
		}
		if (nbusy < n && d == nbusy) {
			put_at(y0 + 2 + y, 1, "  None since boot", lw - 2, A_DIM);
			continue;
		}
		k = d > nbusy && nbusy < n ? d - 1 : d;
		if (graph && r[k].hasnow)
			third = rate_bar(r[k].now, lw - 2 > 23 ? lw - 2 - 23 : 0);
		else if (graph)
			third = xstrdup("");
		else
			third = fmt_count(r[k].total);
		c = r[k].hasnow ? fmt_rate(r[k].now) : anynow ? xstrdup("-") :
		    fmt_rate(r[k].avg);
		{
			char *name = u8cut(r[k].name, 10, G->more);
			struct buf b = { 0 };

			buf_printf(&b, "%s ", k == sel ? G->sel : " ");
			put_padded(&b, name, 10);
			if (graph)
				buf_printf(&b, " %6s  %s", c, third);
			else
				buf_printf(&b, " %6s  %11s", c, third);
			put_at(y0 + 2 + y, 1, b.s, lw - 2, k == sel ? A_REVERSE :
			    r[k].kernel ? A_DIM : 0);
			free(b.s);
			free(name);
		}
		free(c);
		free(third);
	}
	if (n == 0) {
		box_at(y0, lw, h, rw, "");
		free(r);
		return;
	}
	box_at(y0, lw, h, rw, r[sel].name);
	irow_details(u, &r[sel], &det, rw - 4);
	hint = r[sel].node != NULL && h >= 10 ? h - 3 : h;
	for (y = 0; y < h - 2 && y < hint; y++)
		put_at(y0 + 1 + y, lw + 2, (size_t)y < det.n ? det.v[y] : "",
		    rw - 4, 0);
	if (hint < h) {
		const struct mdrv *man = model_manual(u->m, r[sel].node->driver);

		t = man != NULL ? xasprintf("Enter: the tree   m: %s(4)",
		    man->page) : xstrdup("Enter: the tree");
		put_at(y0 + 1 + hint, lw + 2, t, rw - 4, A_DIM);
		free(t);
	}
	lines_free(&det);
	free(r);
}

static void
intr_key(struct ui *u, int ch, int page)
{
	struct irow *r;
	size_t n = irows(u, &r), sel = irow_sel(u, r, n), to = sel, i;

	if (n == 0) {
		free(r);
		return;
	}
	switch (ch) {
	case KEY_UP: case 'k':
		if (to > 0)
			to--;
		break;
	case KEY_DOWN: case 'j':
		if (to + 1 < n)
			to++;
		break;
	case KEY_PPAGE:
		to = to > (size_t)page ? to - page : 0;
		break;
	case KEY_NPAGE: case ' ':
		to = to + page < n ? to + page : n - 1;
		break;
	case KEY_HOME: case 'g':
		to = 0;
		break;
	case KEY_END: case 'G':
		to = n - 1;
		break;
	case '\n': case '\r': case KEY_ENTER: case 't':
		if (r[sel].node == NULL)
			snprintf(u->msg, sizeof(u->msg), " %s is not a device, so "
			    "it is not in the tree", r[sel].name);
		else if (select_node(u, r[sel].node)) {
			u->tab = TAB_TREE;
			u->dtop = 0;
		}
		break;
	case 'm':
		if (r[sel].node == NULL)
			snprintf(u->msg, sizeof(u->msg), " %s is not a device, so "
			    "it has no manual", r[sel].name);
		else
			man_of_node(u, r[sel].node);
		break;
	case 's':
		u->isort = !u->isort;
		snprintf(u->msg, sizeof(u->msg), u->isort ?
		    " Sorted by the count since boot" : " Sorted by the rate now");
		break;
	case '/': {
		char *f = prompt("Find a device: ");

		if (f != NULL) {
			free(u->find);
			u->find = f;
		}
	}
		/* FALLTHROUGH */
	case 'n': case 'N':
		if (u->find == NULL || *u->find == '\0') {
			snprintf(u->msg, sizeof(u->msg), " Nothing to find: press "
			    "/ first");
			break;
		}
		for (i = ch == '/' ? 0 : 1; i <= n; i++) {
			size_t k = ch == 'N' ? (sel + n - i) % n : (sel + i) % n;

			if (strcasestr(r[k].name, u->find) != NULL) {
				to = k;
				break;
			}
		}
		if (i > n)
			snprintf(u->msg, sizeof(u->msg), " Nothing matches \"%s\"",
			    u->find);
		break;
	default:
		break;
	}
	if (to != sel) {
		free(u->iname);
		u->iname = xstrdup(r[to].name);
	}
	free(r);
}

/* The network tab */

/* The rows of the tab, in order, with the rates of the live screen. */
static size_t
nrows(struct ui *u, struct nrow **r)
{
	static const char fld[] = "bped";
	size_t n = net_rows(u->m, r), i;
	char key[64];
	int d, k, ok;

	for (i = 0; u->live && i < n; i++) {
		struct ifrate now[2];

		for (ok = 1, d = NET_IN; ok && d <= NET_OUT; d++) {
			double *v[4] = { &now[d].bits, &now[d].packets,
			    &now[d].errors, &now[d].drops };

			for (k = 0; ok && k < 4; k++) {
				struct ihist *h;

				snprintf(key, sizeof(key), "%c%c/%s",
				    d == NET_IN ? 'i' : 'o', fld[k], (*r)[i].name);
				if ((h = ihist_find(u, key)) == NULL ||
				    h->nrate == 0)
					ok = 0;
				else
					*v[k] = h->rate[h->nrate - 1];
			}
		}
		if (ok) {
			memcpy((*r)[i].now, now, sizeof(now));
			(*r)[i].hasnow = 1;
		}
	}
	net_sort(*r, n, u->nsort);
	return n;
}

/* The selected row: the one of u->nname, which the selection follows. */
static size_t
nrow_sel(struct ui *u, const struct nrow *r, size_t n)
{
	size_t i;

	for (i = 0; u->nname != NULL && i < n; i++)
		if (strcmp(r[i].name, u->nname) == 0)
			return i;
	free(u->nname);
	u->nname = n > 0 ? xstrdup(r[0].name) : NULL;
	return 0;
}

static char *
fmt_bits0(double v)
{
	return fmt_bits(v, 0);
}

/*
 * A line of two counts in columns of cw, with a space before each: 700
 * 001 020, or 700M in both columns if either is too wide.
 */
static void
net_counts(struct lines *l, int cw, const char *what, unsigned long long a,
    unsigned long long b)
{
	char *x = fmt_count(a), *y = fmt_count(b);

	if ((int)strlen(x) >= cw || (int)strlen(y) >= cw) {
		free(x);
		free(y);
		x = fmt_bits(a, 0);
		y = fmt_bits(b, 0);
	}
	lines_add(l, xasprintf("%-11s%*s%*s", what, cw, x, cw, y));
	free(x);
	free(y);
}

/* A line of the table of the counters, columns of cw; frees a and b. */
static void
net_line(struct lines *l, int cw, const char *what, char *a, char *b)
{
	lines_add(l, xasprintf("%-11s%*s%*s", what, cw, a, cw, b));
	free(a);
	free(b);
}

/* The facts of a row, for the right side. */
static void
net_details(struct ui *u, const struct nrow *r, struct lines *l, int width)
{
	struct model *m = u->m;
	struct node *n = r->node;
	const struct netif *f = r->f;
	const struct mdrv *man = n != NULL ? model_manual(m, n->driver) : NULL;
	const struct ifcount *ci = f ? netif_total(m, f, NET_IN) : NULL;
	const struct ifcount *co = f ? netif_total(m, f, NET_OUT) : NULL;
	struct lines w = { 0 };
	struct nintr ni;
	struct ihist *h;
	char *c, key[64];
	size_t i;
	int d, cw;

	if (n != NULL) {
		if (man != NULL)
			lines_add(l, xasprintf("%s(4): %s", man->page, man->desc));
		if ((c = node_place(n)) != NULL)
			lines_add(l, c);
		if (f != NULL && f->media != NULL) {
			c = xasprintf("media %s%s%s", f->media, f->status ?
			    ", status " : "", f->status ? f->status : "");
			add_wrapped(l, c, width);
			free(c);
		}
		if (node_intr(m, n, &ni) > 0) {
			lines_add(l, xasprintf("interrupts %s", ni.irqs ?
			    ni.irqs : ""));
			free(ni.irqs);
		}
		lines_add(l, xstrdup(""));
	}
	if (ci == NULL || co == NULL)
		add_wrapped(l, model_bootonly(m) ? "The counters are not in a "
		    "dmesg file." : "The counters are not in this snapshot.",
		    width);
	else {
		/* The columns fit the side: 11 for "700 001 020" at least. */
		cw = (width - 11) / 2;
		cw = cw > 14 ? 14 : cw < 8 ? 8 : cw;
		net_line(l, cw, "", xstrdup("IN"), xstrdup("OUT"));
		if (r->hasnow) {
			net_line(l, cw, "now", fmt_bits(r->now[NET_IN].bits, 1),
			    fmt_bits(r->now[NET_OUT].bits, 1));
			net_line(l, cw, "packets/s",
			    fmt_rate(r->now[NET_IN].packets),
			    fmt_rate(r->now[NET_OUT].packets));
		}
		net_line(l, cw, "since boot", fmt_size(ci->bytes),
		    fmt_size(co->bytes));
		net_counts(l, cw, "packets", ci->packets, co->packets);
		net_counts(l, cw, "errors", ci->errors, co->errors);
		net_counts(l, cw, "drops", ci->drops, co->drops);
	}
	if (f != NULL) {
		net_words(m, f, r->now, r->hasnow, &w);
		if (w.n > 0)
			lines_add(l, xstrdup(""));
		for (i = 0; i < w.n; i++)
			add_wrapped(l, w.v[i], width);
		lines_free(&w);
	}
	/* The charts of the live screen: the words come first. */
	for (d = NET_IN; u->live && d <= NET_OUT; d++) {
		snprintf(key, sizeof(key), "%cb/%s", d == NET_IN ? 'i' : 'o',
		    r->name);
		if ((h = ihist_find(u, key)) == NULL || h->nrate == 0)
			continue;
		lines_add(l, xstrdup(""));
		rate_chart(h->rate, h->nrate, width > 0 ? (size_t)width : 0,
		    d == NET_IN ? "In, bits a second" : "Out, bits a second",
		    "No traffic", fmt_bits0, l);
	}
}

/* A line of the list: a row, or a heading of a group. */
struct nline {
	int	 head;		/* 0: row k; 1: "Virtual"; 2: "None since boot" */
	size_t	 k;
};

static void
draw_net(struct ui *u, int y0, int h)
{
	struct nrow *r;
	struct nline *dl;
	struct lines det = { 0 };
	size_t n = nrows(u, &r), sel = nrow_sel(u, r, n), i, nd = 0, ds = 0;
	size_t rows = h > 3 ? h - 3 : 0;
	int lw = COLS * 45 / 100, rw, y, anynow = 0, bytotal, bw, hint;
	double in = 0, out = 0;
	char *t, *a, *b;

	if (lw < 44)
		lw = 44;
	if (lw > 56)
		lw = 56;
	rw = COLS - lw;
	for (i = 0; i < n; i++)
		if (r[i].hasnow) {
			anynow = 1;
			if (!r[i].virt) {
				in += r[i].now[NET_IN].bits;
				out += r[i].now[NET_OUT].bits;
			}
		}
	if (anynow) {
		a = fmt_bits(in, 1);
		b = fmt_bits(out, 1);
		t = xasprintf("Network %s in %s %s out %s", G->dot, a, G->dot, b);
		free(a);
		free(b);
	} else
		t = xasprintf("Network %s %zu interface%s", G->dot, n,
		    n == 1 ? "" : "s");
	box_at(y0, 0, h, lw, t);
	free(t);
	/* Bars after the rates; the bytes since boot with s, or no rates. */
	bytotal = u->nsort || !anynow;
	bw = (lw - 2 - 37) / 2;
	if (bw > 8)
		bw = 8;
	if (bw < 0)
		bw = 0;
	if (bytotal)
		t = xasprintf("  %-8s %-10s %9s %9s", "IFACE", "LINK", "IN, BOOT",
		    "OUT, BOOT");
	else
		t = xasprintf("  %-8s %-10s %6s %*s%6s", "IFACE", "LINK", "IN/s",
		    bw + 1, "", "OUT/s");
	put_at(y0 + 1, 1, t, lw - 2, 0);
	free(t);
	/* The lines: the rows, with a heading before each group. */
	dl = xreallocarray(NULL, n + 2, sizeof(*dl));
	for (i = 0; i < n; i++) {
		if (r[i].virt && (i == 0 || !r[i - 1].virt)) {
			dl[nd].head = 1;
			dl[nd++].k = i;
		}
		if (r[i].idle && (i == 0 || !r[i - 1].idle)) {
			dl[nd].head = 2;
			dl[nd++].k = i;
		}
		if (i == sel)
			ds = nd;
		dl[nd].head = 0;
		dl[nd++].k = i;
	}
	if (ds < u->ntop)
		u->ntop = ds;
	if (rows > 0 && ds >= u->ntop + rows)
		u->ntop = ds - rows + 1;
	for (y = 0; (size_t)y < rows; y++) {
		size_t d = u->ntop + y, k;
		struct buf bl = { 0 };
		char *name, *link;

		if (d >= nd) {
			put_at(y0 + 2 + y, 1, "", lw - 2, 0);
			continue;
		}
		if (dl[d].head) {
			put_at(y0 + 2 + y, 1, dl[d].head == 1 ? "  Virtual" :
			    "  None since boot", lw - 2, A_DIM);
			continue;
		}
		k = dl[d].k;
		name = u8cut(r[k].name, 8, G->more);
		t = net_link(r[k].f);
		link = u8cut(t, 10, G->more);
		free(t);
		buf_printf(&bl, "%s ", k == sel ? G->sel : " ");
		put_padded(&bl, name, 8);
		buf_add(&bl, " ");
		put_padded(&bl, link, 10);
		if (r[k].f == NULL || netif_total(u->m, r[k].f, NET_IN) == NULL)
			buf_printf(&bl, " %9s %9s", "-", "-");
		else if (bytotal) {
			a = fmt_size(netif_total(u->m, r[k].f, NET_IN)->bytes);
			b = fmt_size(netif_total(u->m, r[k].f, NET_OUT)->bytes);
			buf_printf(&bl, " %9s %9s", a, b);
			free(a);
			free(b);
		} else if (!r[k].hasnow)
			buf_printf(&bl, " %6s %*s%6s", "-", bw + 1, "", "-");
		else {
			a = fmt_bits(r[k].now[NET_IN].bits, 0);
			b = bits_bar(r[k].now[NET_IN].bits, bw);
			buf_printf(&bl, " %6s ", a);
			put_padded(&bl, b, bw);
			free(a);
			free(b);
			a = fmt_bits(r[k].now[NET_OUT].bits, 0);
			b = bits_bar(r[k].now[NET_OUT].bits, bw);
			buf_printf(&bl, " %6s ", a);
			put_padded(&bl, b, bw);
			free(a);
			free(b);
		}
		put_at(y0 + 2 + y, 1, bl.s, lw - 2, k == sel ? A_REVERSE :
		    r[k].virt ? A_DIM : 0);
		free(bl.s);
		free(name);
		free(link);
	}
	free(dl);
	if (n == 0) {
		box_at(y0, lw, h, rw, "");
		free(r);
		return;
	}
	box_at(y0, lw, h, rw, r[sel].name);
	net_details(u, &r[sel], &det, rw - 4);
	hint = h >= 10 ? h - 3 : h;
	for (y = 0; y < h - 2 && y < hint; y++)
		put_at(y0 + 1 + y, lw + 2, (size_t)y < det.n ? det.v[y] : "",
		    rw - 4, 0);
	if (hint < h) {
		char page[32];

		if (r[sel].node != NULL) {
			const struct mdrv *man = model_manual(u->m,
			    r[sel].node->driver);

			t = man != NULL ? xasprintf("Enter: the tree   m: %s(4)",
			    man->page) : xstrdup("Enter: the tree");
		} else {
			net_page(r[sel].name, page, sizeof(page));
			t = xasprintf("m: %s(4)", page);
		}
		put_at(y0 + 1 + hint, lw + 2, t, rw - 4, A_DIM);
		free(t);
	}
	lines_free(&det);
	free(r);
}

static void
net_key(struct ui *u, int ch, int page)
{
	struct nrow *r;
	size_t n = nrows(u, &r), sel = nrow_sel(u, r, n), to = sel, i;
	char pg[32];

	if (n == 0) {
		free(r);
		return;
	}
	switch (ch) {
	case KEY_UP: case 'k':
		if (to > 0)
			to--;
		break;
	case KEY_DOWN: case 'j':
		if (to + 1 < n)
			to++;
		break;
	case KEY_PPAGE:
		to = to > (size_t)page ? to - page : 0;
		break;
	case KEY_NPAGE: case ' ':
		to = to + page < n ? to + page : n - 1;
		break;
	case KEY_HOME: case 'g':
		to = 0;
		break;
	case KEY_END: case 'G':
		to = n - 1;
		break;
	case '\n': case '\r': case KEY_ENTER: case 't':
		if (r[sel].node == NULL)
			snprintf(u->msg, sizeof(u->msg), " %s is not a device, so "
			    "it is not in the tree", r[sel].name);
		else if (select_node(u, r[sel].node)) {
			u->tab = TAB_TREE;
			u->dtop = 0;
		}
		break;
	case 'm':
		if (r[sel].node != NULL)
			man_of_node(u, r[sel].node);
		else {
			net_page(r[sel].name, pg, sizeof(pg));
			man_open(u, pg, "4");
		}
		break;
	case 's':
		u->nsort = !u->nsort;
		snprintf(u->msg, sizeof(u->msg), u->nsort ?
		    " Sorted by the bytes since boot" : " Sorted by the rate now");
		break;
	case '/': {
		char *f = prompt("Find an interface: ");

		if (f != NULL) {
			free(u->find);
			u->find = f;
		}
	}
		/* FALLTHROUGH */
	case 'n': case 'N':
		if (u->find == NULL || *u->find == '\0') {
			snprintf(u->msg, sizeof(u->msg), " Nothing to find: press "
			    "/ first");
			break;
		}
		for (i = ch == '/' ? 0 : 1; i <= n; i++) {
			size_t k = ch == 'N' ? (sel + n - i) % n : (sel + i) % n;

			if (strcasestr(r[k].name, u->find) != NULL) {
				to = k;
				break;
			}
		}
		if (i > n)
			snprintf(u->msg, sizeof(u->msg), " Nothing matches \"%s\"",
			    u->find);
		break;
	default:
		break;
	}
	if (to != sel) {
		free(u->nname);
		u->nname = xstrdup(r[to].name);
	}
	free(r);
}

/* The blocks tab */

/* The selected line of the blocks: tile *t, line *l; -1 if none. */
static int
blocks_sel(struct ui *u, struct btile *tiles, size_t nt, size_t *t, size_t *l)
{
	size_t i, j;

	if (u->bt >= nt)
		u->bt = 0;
	/* The line it was on, if it still shows that device. */
	if (u->bname != NULL && u->bt < nt && u->bl < tiles[u->bt].l.n &&
	    tiles[u->bt].nodes[u->bl] != NULL &&
	    tiles[u->bt].nodes[u->bl]->name != NULL &&
	    strcmp(tiles[u->bt].nodes[u->bl]->name, u->bname) == 0) {
		*t = u->bt;
		*l = u->bl;
		return 0;
	}
	/* Else the device of that name, in the tile it was in. */
	for (j = 0; u->bname != NULL && u->bt < nt && j < tiles[u->bt].l.n; j++)
		if (tiles[u->bt].nodes[j] != NULL &&
		    tiles[u->bt].nodes[j]->name != NULL &&
		    strcmp(tiles[u->bt].nodes[j]->name, u->bname) == 0) {
			*t = u->bt;
			*l = j;
			return 0;
		}
	/* Else the first device of that tile, or of a tile after it. */
	for (i = 0; i < nt; i++) {
		size_t k = (u->bt + i) % nt;

		for (j = 0; j < tiles[k].l.n; j++)
			if (tiles[k].nodes[j] != NULL) {
				*t = k;
				*l = j;
				return 0;
			}
	}
	return -1;
}

static void
blocks_pick(struct ui *u, struct btile *tiles, size_t t, size_t l)
{
	u->bt = t;
	u->bl = l;
	free(u->bname);
	u->bname = tiles[t].nodes[l]->name ? xstrdup(tiles[t].nodes[l]->name) :
	    NULL;
}

static void
draw_blocks(struct ui *u, int y0, int h)
{
	struct btile tiles[NTILES];
	struct lines l = { 0 }, det = { 0 };
	size_t nt, cols, tw, st = 0, sl = 0, i, k, rowy = 0, ys = 0, skip;
	char *text = blocks_text(u->m, COLS, u->verbose);
	char *head = model_header(u->m);
	int dh, hb, y, have;

	skip = *head != '\0';	/* the title bar shows the header */
	free(head);
	lines_split(&l, text);
	free(text);
	blocks_layout(COLS, &cols, &tw);
	nt = blocks_tiles(u->m, COLS, u->verbose, tiles);
	have = blocks_sel(u, tiles, nt, &st, &sl) == 0;
	/* Where the selected line is in the text. */
	for (i = 0; i < nt; i += cols) {
		size_t rh = 0;

		for (k = i; k < i + cols && k < nt; k++)
			if (tiles[k].l.n > rh)
				rh = tiles[k].l.n;
		if (st >= i && st < i + cols)
			ys = rowy + 1 + sl;
		rowy += rh + 2;
	}
	/*
	 * The box of the selected device goes under the blocks when it fits,
	 * or at the bottom of a tall screen.  Else the line of the tabs shows
	 * the device.
	 */
	dh = 7;
	if (rowy + dh <= (size_t)h)
		hb = rowy;
	else if (h >= 40)
		hb = h - dh;
	else {
		dh = 0;
		hb = h;
	}
	if (have) {
		if (ys < (size_t)u->btop)
			u->btop = ys > 0 ? ys - 1 : 0;
		if (ys + 2 > (size_t)u->btop + hb)
			u->btop = ys + 2 - hb;
	}
	if (u->btop > 0 && (size_t)u->btop + skip >= l.n)
		u->btop = l.n > skip ? l.n - skip - 1 : 0;
	for (y = 0; y < hb; y++) {
		k = skip + u->btop + y;
		put_at(y0 + y, 0, k < l.n ? l.v[k] : "", COLS, 0);
	}
	if (have && ys >= (size_t)u->btop && ys < (size_t)u->btop + hb) {
		int x = (st % cols) * (tw + 1);

		put_at(y0 + ys - u->btop, x + 1, G->sel, 1, 0);
		put_at(y0 + ys - u->btop, x + 2, tiles[st].l.v[sl], tw - 4,
		    A_REVERSE);
	}
	if (dh > 0) {
		struct node *n = have ? tiles[st].nodes[sl] : NULL;

		if (n != NULL)
			detail_node(u, &det, n);
		box_at(y0 + hb, 0, dh, COLS, n == NULL ? "" : n->name ? n->name :
		    "no driver");
		for (y = 0; y < dh - 2; y++)
			put_at(y0 + hb + 1 + y, 2, (size_t)y < det.n ? det.v[y] : "",
			    COLS - 4, 0);
	} else if (have && tiles[st].nodes[sl] != NULL) {
		struct node *n = tiles[st].nodes[sl];
		char *sum = node_summary(u->m, n), *t;

		t = xasprintf("%s %s  %s", G->sel, n->name ? n->name : "no driver",
		    sum ? sum : "");
		put_at(y0 - 1, 34, t, COLS - 34, 0);
		free(t);
		free(sum);
	}
	lines_free(&det);
	lines_free(&l);
	btiles_free(tiles, nt);
}

/* Moves the selection of the blocks: dy lines, or dx tiles. */
static void
blocks_move(struct ui *u, int dy, int dx)
{
	struct btile tiles[NTILES];
	size_t nt, cols, tw, t, l, k;
	long j;

	blocks_layout(COLS, &cols, &tw);
	nt = blocks_tiles(u->m, COLS, u->verbose, tiles);
	if (blocks_sel(u, tiles, nt, &t, &l) == -1) {
		btiles_free(tiles, nt);
		return;
	}
	if (dy != 0) {
		/* The next line with another device, in this tile or the next. */
		struct node *cur = tiles[t].nodes[l];

		for (j = (long)l + dy; ; j += dy) {
			if (j < 0 || (size_t)j >= tiles[t].l.n) {
				if ((dy < 0 && t < cols) || (dy > 0 && t + cols >= nt))
					break;
				t = dy > 0 ? t + cols : t - cols;
				j = dy > 0 ? -1 : (long)tiles[t].l.n;
				continue;
			}
			if (tiles[t].nodes[j] != NULL && tiles[t].nodes[j] != cur) {
				blocks_pick(u, tiles, t, j);
				break;
			}
		}
	} else {
		/* The first device of the tile beside it in the same row. */
		for (k = t; ; ) {
			if ((dx < 0 && k % cols == 0) ||
			    (dx > 0 && (k % cols == cols - 1 || k + 1 >= nt)))
				break;
			k += dx;
			for (l = 0; l < tiles[k].l.n; l++)
				if (tiles[k].nodes[l] != NULL)
					break;
			if (l < tiles[k].l.n) {
				blocks_pick(u, tiles, k, l);
				break;
			}
		}
	}
	btiles_free(tiles, nt);
}

/* The device of the selected line of the blocks. */
static struct node *
blocks_node(struct ui *u)
{
	struct btile tiles[NTILES];
	struct node *n = NULL;
	size_t nt, t, l;

	nt = blocks_tiles(u->m, COLS, u->verbose, tiles);
	if (blocks_sel(u, tiles, nt, &t, &l) == 0)
		n = tiles[t].nodes[l];
	btiles_free(tiles, nt);
	return n;
}

static void
blocks_key(struct ui *u, int ch, int page)
{
	struct node *n;
	int i;

	switch (ch) {
	case KEY_UP: case 'k':
		blocks_move(u, -1, 0);
		break;
	case KEY_DOWN: case 'j':
		blocks_move(u, 1, 0);
		break;
	case KEY_LEFT: case 'h':
		blocks_move(u, 0, -1);
		break;
	case KEY_RIGHT: case 'l':
		blocks_move(u, 0, 1);
		break;
	case KEY_PPAGE: case KEY_NPAGE: case ' ':
		for (i = 0; i < page; i++)
			blocks_move(u, ch == KEY_PPAGE ? -1 : 1, 0);
		break;
	case KEY_HOME: case 'g':
		u->bt = u->bl = 0;
		free(u->bname);
		u->bname = NULL;
		u->btop = 0;
		break;
	case '\n': case '\r': case KEY_ENTER: case 't':
		if ((n = blocks_node(u)) != NULL && select_node(u, n)) {
			u->tab = TAB_TREE;
			u->dtop = 0;
		}
		break;
	case 'm':
		man_of_node(u, blocks_node(u));
		break;
	default:
		break;
	}
}

/*
 * The QR tab: the boot messages, packed, as QR codes one after the other.
 * Each module is two spaces side by side, light or dark by their colours
 * or by reverse video: no glyph of the font or of UTF-8, so that every
 * terminal, tmux and a serial line show the codes the same.  The codes
 * are dark on light, and have a quiet zone of two modules.
 */
static long	now_ms(void);

/* The lines and the columns of a code of version ver, with its quiet zone. */
#define QR_SIDE(ver)	(17 + 4 * (ver) + 4)

/* The highest version up to QR_MAXVER that fits in rows x cols, or 0. */
static int
qr_fit(int rows, int cols)
{
	int side;

	cols /= 2;
	side = (rows < cols ? rows : cols) - 4;
	if (side < 21)
		return 0;
	return (side - 17) / 4 > QR_MAXVER ? QR_MAXVER : (side - 17) / 4;
}

/* The smallest version that holds the stream in 255 codes, or 0. */
static int
qr_need(const struct ui *u)
{
	struct qrstream st;
	int ver;

	if (u->qst.data == NULL)
		return 0;
	for (ver = 1; ver <= QR_MAXVER; ver++) {
		st = u->qst;
		if (qr_plan(&st, ver) == 0)
			return ver;
	}
	return 0;
}

/* Makes the stream of the text, as hidden or not, for codes of maxver. */
static int
qr_sync(struct ui *u, int maxver)
{
	char *t = qr_text(u->raw, u->priv);

	if (t == NULL)
		return -1;
	if (u->qtext == NULL || strcmp(t, u->qtext) != 0) {
		free(u->qtext);
		qr_stream_free(&u->qst);
		u->qtext = t;
		u->qok = 0;
		u->qmax = 0;
		u->qframe = 0;
		if (qr_pack(t, &u->qst) == -1)
			return -1;
	} else
		free(t);
	if (u->qst.data == NULL)
		return -1;
	if (u->qmax != maxver) {
		u->qmax = maxver;
		u->qok = qr_plan(&u->qst, maxver) == 0;
		if (u->qok && u->qframe >= u->qst.nframes)
			u->qframe = 0;
	}
	return u->qok ? 0 : -1;
}

static int
qr_moving(const struct ui *u)
{
	return u->tab == TAB_QR && u->mdepth == 0 && !u->qpause && u->qok &&
	    u->qst.nframes > 1;
}

static int
module(const struct qrcode *q, int x, int y)
{
	return x >= 0 && y >= 0 && x < q->size && y < q->size &&
	    q->m[y * q->size + x];
}

static void
draw_code(const struct qrcode *q, int y0, int x0, int base)
{
	int side = q->size + 4, r, c;

	for (r = 0; r < side; r++) {
		move(y0 + r, x0);
		for (c = 0; c < side; c++) {
			int a = module(q, c - 2, r - 2) ? base ^ A_REVERSE : base;

			attron(a);
			addstr("  ");
			attroff(a);
		}
	}
}

static void
draw_qr(struct ui *u, int y0, int h)
{
	struct qrcode q;
	int va = qr_fit(h, COLS - QR_INFO - 3), vb = qr_fit(h - 3, COLS);
	int right = va >= vb, side, w, rows, y, x, i, n;
	char *full, *packed, *l[7];

	if (qr_sync(u, right ? va : vb) == -1) {
		put_at(y0 + 1, 2, "The window is too small for a QR code of the "
		    "boot messages.", COLS - 4, 0);
		if ((n = qr_need(u)) > 0) {
			side = QR_SIDE(n);
			l[0] = xasprintf("The codes need a window of at least %d "
			    "columns and %d lines.", 2 * side + QR_INFO + 3,
			    side + (LINES - h));
			put_at(y0 + 2, 2, l[0], COLS - 4, 0);
			free(l[0]);
		}
		return;
	}
	if (qr_frame(&u->qst, u->qframe, &q) == -1)
		return;
	side = q.size + 4;
	w = side * 2;
	rows = side;
	full = fmt_size(u->qst.textlen);
	packed = fmt_size(u->qst.len);
	n = u->qst.nframes;
	if (right) {
		y = y0 + (h - rows) / 2;
		x = 2;
		l[0] = xstrdup("The boot messages");
		l[1] = xasprintf("%s, packed in %s", full, packed);
		l[2] = xstrdup("");
		l[3] = xasprintf("Code %d of %d", u->qframe + 1, n);
		l[4] = xasprintf("Version %d, level %c", q.ver, "LMQH"[q.level]);
		l[5] = xstrdup(u->priv ? "Private values are shown" :
		    "Private values are hidden");
		l[6] = xstrdup(n == 1 ? "" : u->qpause ?
		    "Stopped: Space starts the codes" : "5 codes a second");
		for (i = 0; i < 7; i++) {
			put_at(y + 1 + i, x + w + 3, l[i], COLS - x - w - 4, 0);
			free(l[i]);
		}
	} else {
		y = y0 + 3 + (h - 3 - rows) / 2;
		x = (COLS - w) / 2;
		l[0] = xasprintf("The boot messages, %s packed in %s. Code %d of "
		    "%d, version %d, level %c.", full, packed, u->qframe + 1, n,
		    q.ver, "LMQH"[q.level]);
		l[1] = xasprintf("Private values are %s.%s", u->priv ? "shown" :
		    "hidden", n == 1 ? "" : u->qpause ?
		    " Stopped: Space starts the codes." : " 5 codes a second.");
		put_at(y0, 2, l[0], COLS - 4, 0);
		put_at(y0 + 1, 2, l[1], COLS - 4, 0);
		free(l[0]);
		free(l[1]);
	}
	draw_code(&q, y, x, u->colour ? COLOR_PAIR(3) : A_REVERSE);
	free(full);
	free(packed);
	qr_free(&q);
}

static void
qr_key(struct ui *u, int ch)
{
	int n = u->qok ? u->qst.nframes : 1;

	switch (ch) {
	case ' ':
		u->qpause = !u->qpause;
		u->qnext = now_ms() + QR_MS;
		break;
	case KEY_LEFT: case 'h':
		u->qpause = 1;
		u->qframe = (u->qframe + n - 1) % n;
		break;
	case KEY_RIGHT: case 'l':
		u->qpause = 1;
		u->qframe = (u->qframe + 1) % n;
		break;
	default:
		break;
	}
}

static void
draw_help(void)
{
	int n, i, w = 0, h, y, x;

	for (n = 0; help_text[n] != NULL; n++)
		if ((int)u8width(help_text[n]) > w)
			w = u8width(help_text[n]);
	w += 4;
	h = n + 4;
	if (w > COLS)
		w = COLS;
	if (h > LINES)
		h = LINES;
	y = (LINES - h) / 2;
	x = (COLS - w) / 2;
	for (i = 0; i < h; i++)
		put_at(y + i, x, "", w, 0);
	box_at(y, x, h, w, "Keys");
	for (i = 0; i < n && i < h - 4; i++)
		put_at(y + 1 + i, x + 2, help_text[i], w - 4, 0);
	put_at(y + h - 2, x + 2, "? opens the guide to the boot messages; any other "
	    "key closes this help.", w - 4, 0);
}

static void
draw(struct ui *u, int help)
{
	char *h, *t, *keys;
	const char *tabs = "1-6 tabs";

	erase();
	if (COLS < 60 || LINES < 12) {
		mvaddstr(0, 0, "hwtree needs a screen of 60x12 or more");
		refresh();
		return;
	}
	h = model_header(u->m);
	t = xasprintf(" hwtree  %s", h);
	put_at(0, 0, t, COLS, A_REVERSE);
	free(t);
	free(h);
	draw_tabs(u, 1);
	if (u->mdepth > 0) {
		draw_manual(u, 2, LINES - 3);
		keys = xstrdup(" j k scroll  Tab next  Enter go  / find  M man  "
		    "Esc back  ? help  q quit");
	} else if (u->tab == TAB_QR) {
		draw_qr(u, 2, LINES - 3);
		if (u->qok && u->qst.nframes > 1)
			keys = xasprintf(" Space %s  Left Right step  p private  "
			    "%s  ? help  q quit", u->qpause ? "start" : "stop", tabs);
		else
			keys = xasprintf(" p private  %s  ? help  q quit", tabs);
	} else if (u->tab == TAB_NET) {
		draw_net(u, 2, LINES - 3);
		keys = xasprintf(" j k move  Enter tree  m manual  s sort  / find  "
		    "%s  ? help  q quit", tabs);
	} else if (u->tab == TAB_INTR) {
		draw_intr(u, 2, LINES - 3);
		keys = xasprintf(" j k move  Enter tree  m manual  s sort  / find  "
		    "%s  ? help  q quit", tabs);
	} else if (u->tab == TAB_DRIVERS) {
		draw_drivers(u, 2, LINES - 3);
		keys = u->dfocus ? xstrdup(" j k scroll  Tab next  Enter go  "
		    "/ find  m reader  Esc list  ? help  q quit") :
		    xasprintf(" j k move  Tab manual  PgDn scroll  t tree  / find  "
		    "%s  ? help  q quit", tabs);
	} else if (u->tab == TAB_BLOCKS) {
		draw_blocks(u, 2, LINES - 3);
		keys = xasprintf(" arrows move  Enter tree  m manual  %s  "
		    "? help  q quit", tabs);
	} else {
		draw_tree(u, 2, LINES - 3);
		keys = xasprintf(" j k move  h l close, open  m manual  / find  "
		    "%s  ? help  q quit", tabs);
	}
	put_at(LINES - 1, 0, u->msg[0] ? u->msg : keys, COLS,
	    u->msg[0] ? A_BOLD : 0);
	free(keys);
	if (help)
		draw_help();
	refresh();
}

static void
reload(struct ui *u, char how)
{
	if (!u->live) {
		snprintf(u->msg, sizeof(u->msg), " A snapshot does not change");
		return;
	}
	if (ask_reader(u, how) == -1) {
		snprintf(u->msg, sizeof(u->msg), " The sources cannot be read "
		    "again; the screen shows the last values");
		u->live = 0;
		return;
	}
	rebuild_model(u);
}

static long
now_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static void
tree_key(struct ui *u, int ch, int page)
{
	struct row *r;

	if (u->rows.n == 0)
		return;
	r = &u->rows.v[u->sel];
	switch (ch) {
	case KEY_UP: case 'k':
		if (u->sel > 0)
			u->sel--;
		u->dtop = 0;
		break;
	case KEY_DOWN: case 'j':
		if (u->sel + 1 < u->rows.n)
			u->sel++;
		u->dtop = 0;
		break;
	case KEY_PPAGE:
		if (u->msgs || u->explain) {
			u->dtop = u->dtop > page - 1 ? u->dtop - (page - 1) : 0;
			break;
		}
		u->sel = u->sel > (size_t)page ? u->sel - page : 0;
		u->dtop = 0;
		break;
	case KEY_NPAGE:
		if (u->msgs || u->explain) {
			u->dtop += page - 1;	/* the draw keeps it in the lines */
			break;
		}
		u->sel = u->sel + page < u->rows.n ? u->sel + page :
		    u->rows.n - 1;
		u->dtop = 0;
		break;
	case KEY_HOME: case 'g':
		u->sel = 0;
		break;
	case KEY_END: case 'G':
		u->sel = u->rows.n - 1;
		break;
	case KEY_RIGHT: case 'l':
		if (r->haskids && !row_isopen(u, r))
			open_or_close(u, 1);
		else if (u->sel + 1 < u->rows.n &&
		    u->rows.v[u->sel + 1].depth > r->depth)
			u->sel++;
		break;
	case KEY_LEFT: case 'h':
		if (row_isopen(u, r))
			open_or_close(u, 0);
		else
			go_parent(u);
		break;
	case '\n': case '\r': case KEY_ENTER: case ' ':
		open_or_close(u, -1);
		break;
	case '+':
		lines_free(&u->opened);
		lines_free(&u->closed);
		u->mode = OPEN_ALL;
		rebuild_rows(u);
		break;
	case '-':
		lines_free(&u->opened);
		lines_free(&u->closed);
		u->mode = CLOSE_ALL;
		rebuild_rows(u);
		break;
	case 'd':
		u->msgs = !u->msgs;
		u->explain = 0;
		u->dtop = 0;
		break;
	case 'e':
		u->explain = !u->explain;
		u->msgs = 0;
		u->dtop = 0;
		break;
	case 'm':
		man_of_node(u, r->nnodes > 0 ? r->nodes[0] : NULL);
		break;
	case '/': {
		char *f = prompt("Find: ");

		if (f != NULL) {
			free(u->find);
			u->find = f;
			find_next(u, 0);
		}
		break;
	}
	case 'n':
		find_next(u, 1);
		break;
	case 'N':
		find_next(u, -1);
		break;
	default:
		break;
	}
}

static void
toggle_private(struct ui *u)
{
	if (u->priv) {
		u->priv = 0;
		rebuild_model(u);
		snprintf(u->msg, sizeof(u->msg), " Private values are hidden");
	} else if (ask_yes("Show private values (serial numbers, addresses, "
	    "position)? y/n ")) {
		u->priv = 1;
		rebuild_model(u);
		snprintf(u->msg, sizeof(u->msg), " Private values are shown: "
		    "p hides them again");
	}
}

static void
run(struct ui *u)
{
	long last = now_ms();
	int ch, help = 0, page;

	for (;;) {
		draw(u, help);
		timeout(qr_moving(u) ? QR_MS : 250);
		ch = getch();
		if (ch == ERR) {
			if (qr_moving(u) && now_ms() >= u->qnext) {
				u->qframe = (u->qframe + 1) % u->qst.nframes;
				u->qnext = now_ms() + QR_MS;
			}
			if (u->live && now_ms() - last >= REFRESH_MS) {
				reload(u, 'l');
				last = now_ms();
			}
			continue;
		}
		if (help) {
			help = 0;
			/* ? in the help: the guide, hwtree-dmesg(7). */
			if (ch == '?')
				man_open(u, "hwtree-dmesg", "7");
			continue;
		}
		u->msg[0] = '\0';
		page = LINES - 5 > 1 ? LINES - 5 : 1;
		/* The keys of every tab and of the manuals. */
		switch (ch) {
		case '1': case '2': case '3':
			while (u->mdepth > 0)
				man_back(u);
			u->tab = ch == '1' ? TAB_TREE : ch == '2' ? TAB_BLOCKS :
			    TAB_DRIVERS;
			continue;
		case '4':
			if (u->m->nintr == 0) {
				snprintf(u->msg, sizeof(u->msg), model_bootonly(u->m) ?
				    " A dmesg file has no interrupt counts" :
				    " This snapshot has no interrupt counts");
				continue;
			}
			while (u->mdepth > 0)
				man_back(u);
			u->tab = TAB_INTR;
			continue;
		case '5':
			if (!has_net(u)) {
				snprintf(u->msg, sizeof(u->msg),
				    " No network interfaces");
				continue;
			}
			while (u->mdepth > 0)
				man_back(u);
			u->tab = TAB_NET;
			continue;
		case '6':
			while (u->mdepth > 0)
				man_back(u);
			u->tab = TAB_QR;
			u->qframe = 0;
			u->qpause = 0;
			u->qnext = now_ms() + QR_MS;
			continue;
		case 'p':
			toggle_private(u);
			continue;
		case 'r':
			reload(u, 'f');
			continue;
		case '?':
			help = 1;
			continue;
		case 12:	/* ^L */
			clear();
			continue;
		case 'q':
			return;
		default:
			break;
		}
		if (u->mdepth > 0)
			man_key(u, ch, page);
		else if (ch == 'b')
			u->tab = u->tab == TAB_BLOCKS ? TAB_TREE : TAB_BLOCKS;
		else if (u->tab == TAB_DRIVERS)
			drivers_key(u, ch, page);
		else if (u->tab == TAB_INTR)
			intr_key(u, ch, page);
		else if (u->tab == TAB_NET)
			net_key(u, ch, page);
		else if (u->tab == TAB_QR)
			qr_key(u, ch);
		else if (u->tab == TAB_BLOCKS)
			blocks_key(u, ch, page);
		else
			tree_key(u, ch, page);
	}
}

int
screen_run(struct snap *snap, int live, int private, int verbose,
    const char *dir)
{
	struct ui u;
	size_t i;
	int stdin_text;

	memset(&u, 0, sizeof(u));
	u.raw = snap;
	u.priv = private;
	u.verbose = verbose;
	u.live = live;
	/* With -f -, the keys come from the terminal after the text. */
	stdin_text = !live && dir != NULL && strcmp(dir, "-") == 0;
	if ((!stdin_text && !isatty(STDIN_FILENO)) || !isatty(STDOUT_FILENO)) {
		warnx("-i needs a terminal");
		return 1;
	}
	if (live) {
		if (start_reader(&u) == -1 || ask_reader(&u, 'f') == -1) {
			warnx("cannot read the sources");
			return 1;
		}
		if (snap->text[SRC_DMESG_BOOT] == NULL &&
		    snap->text[SRC_DMESG] == NULL) {
			warnx("no boot messages: /var/run/dmesg.boot and the "
			    "message buffer cannot be read");
			return 1;
		}
	} else {
		/* curses reads the terminal database, so no unveil(2) here. */
		if (snap_load(snap, dir) == -1)
			return 1;
		if (snap->private)
			warnx("%s was saved with -p: it holds private values",
			    dir);
		if (snap->text[SRC_DRIVERS] == NULL)
			snap->text[SRC_DRIVERS] = drivers_text(snap);
		if (stdin_text) {
			int fd = open("/dev/tty", O_RDWR);

			if (fd == -1 || dup2(fd, STDIN_FILENO) == -1) {
				warn("/dev/tty");
				return 1;
			}
			if (fd != STDIN_FILENO)
				close(fd);
		}
		if (snap->note != NULL)
			snprintf(u.msg, sizeof(u.msg), " %s", snap->note);
		/* Only for the manuals. */
		if (start_reader(&u) == -1)
			u.child = 0;
	}
	u.reader = u.child > 0;
	if (initscr() == NULL)
		errx(1, "the terminal cannot be used");
	if (pledge("stdio tty", NULL) == -1)
		err(1, "pledge");
	cbreak();
	noecho();
	keypad(stdscr, TRUE);
	curs_set(0);
	ESCDELAY = 25;
	if (has_colors() && getenv("NO_COLOR") == NULL) {
		start_color();
		use_default_colors();
		init_pair(1, COLOR_YELLOW, -1);
		init_pair(2, COLOR_GREEN, -1);
		init_pair(3, COLOR_BLACK, COLOR_WHITE);	/* QR codes */
		u.colour = 1;
	}
	rebuild_model(&u);
	run(&u);
	endwin();
	if (u.child > 0) {
		close(u.req);
		close(u.resp);
		waitpid(u.child, NULL, 0);
	}
	rows_free(&u.rows);
	for (i = 0; i < u.nih; i++)
		free(u.ih[i].name);
	free(u.ih);
	drivers_rows_free(u.drv, u.ndrv);
	free(u.ndn);
	lines_free(&u.nd);
	while (u.mdepth > 0)
		man_back(&u);
	dpage_clear(&u);
	free(u.dname);
	free(u.iname);
	free(u.nname);
	for (i = 0; i < MCACHE; i++) {
		free(u.cache[i].key);
		lines_free(&u.cache[i].text);
		lines_free(&u.cache[i].attr);
		free(u.cache[i].stops);
	}
	free(u.bname);
	free(u.qtext);
	qr_stream_free(&u.qst);
	model_free(u.m);
	lines_free(&u.opened);
	lines_free(&u.closed);
	lines_free(&u.first);
	free(u.find);
	free(u.mfind);
	snap_free(u.raw);
	return 0;
}

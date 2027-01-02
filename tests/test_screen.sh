#!/bin/sh
#
# Copyright (c) 2026 p4rol
#
# Permission to use, copy, modify, and distribute this software for any
# purpose with or without fee is hereby granted, provided that the above
# copyright notice and this permission notice appear in all copies.
#
# THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
# WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
# MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
# ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
# WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
# ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
# OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
#
# test_screen.sh [-g]: runs the screen (-i) in tmux(1) on the snapshots in
# tests/cases, sends keys, and compares each screen with
# tests/golden/screen-NAME.txt. The captures are text only. The runs use
# TERM=screen-256color, the terminal that tmux is, so that keys such as
# End arrive as curses knows them. With -g it writes the golden files
# instead; check them with git diff. The manuals come from tests/man, so
# that the screens do not change with the manuals of the system.
set -u
cd "$(dirname "$0")/.." || exit 1
top=$(pwd)
gold=0
[ "${1:-}" = -g ] && gold=1
if ! command -v tmux >/dev/null 2>&1; then
	echo "test_screen: no tmux(1): skipped"
	exit 0
fi

tmp=$(mktemp -d /tmp/hwtree-screen.XXXXXXXXXX) || exit 1
sock=hwtree-screen-$$
trap 'tmux -L "$sock" kill-server 2>/dev/null; rm -rf "$tmp"' 0
trap 'exit 1' 1 2 15
unset TMUX
# The guide, as man(1) finds it once it is installed.
mkdir -p "$tmp/man/man7" && cp hwtree-dmesg.7 "$tmp/man/man7/" || exit 1
# The manual, for a link in the drivers tab to a page that is not a driver's.
mkdir -p "$tmp/man/man1" && cp hwtree.1 "$tmp/man/man1/" || exit 1
fail=0
n=0

# settle: waits until the screen stays the same for 0.2 seconds.
settle() {
	prev=
	i=0
	sleep 0.2
	while [ "$i" -lt 50 ]; do
		cur=$(tmux -L "$sock" capture-pane -p -t hw)
		if [ -n "$cur" ] && [ "$cur" = "$prev" ]; then
			return
		fi
		prev=$cur
		sleep 0.2
		i=$((i + 1))
	done
}

# start COLS LINES LOCALE ARGS...: runs hwtree ARGS in a new window, in the
# folder of the snapshots, so that the screens show no temporary path.
start() {
	w=$1 h=$2 l=$3
	shift 3
	tmux -L "$sock" kill-server 2>/dev/null
	tmux -L "$sock" -f /dev/null new-session -d -s hw -x "$w" -y "$h" \
	    "cd $top/tests/cases && env -i HOME=$tmp PATH=/bin:/usr/bin \
	    MANPATH=$top/tests/man:$tmp/man TERM=screen-256color LC_CTYPE=$l TZ=UTC $top/hwtree $*;
	    echo exit \$?; sleep 600"
	tmux -L "$sock" set-option -t hw status off >/dev/null
	settle
}

keys() {
	tmux -L "$sock" send-keys -t hw "$@"
	settle
}

resize() {
	tmux -L "$sock" resize-window -t hw -x "$1" -y "$2"
	settle
}

# check NAME [-e]: compares the screen with tests/golden/screen-NAME.txt.
# With -e the capture has the escapes of bold, underline and reverse. The
# pager that man(1) starts shows the name of a temporary file: X stays.
check() {
	n=$((n + 1))
	tmux -L "$sock" capture-pane -p ${2:-} -t hw | sed -e 's/ *$//' \
	    -e 's|/tmp/man\.[A-Za-z0-9]*|/tmp/man.X|' >"$tmp/screen-$1.txt"
	# An empty capture: tmux did not start; never a golden file.
	if ! [ -s "$tmp/screen-$1.txt" ]; then
		echo "FAIL screen-$1: no screen" >&2
		fail=$((fail + 1))
	elif [ "$gold" -eq 1 ]; then
		cp "$tmp/screen-$1.txt" "tests/golden/screen-$1.txt"
	elif ! cmp -s "$tmp/screen-$1.txt" "tests/golden/screen-$1.txt"; then
		echo "FAIL screen-$1:" >&2
		diff -u "tests/golden/screen-$1.txt" "$tmp/screen-$1.txt" >&2
		fail=$((fail + 1))
	fi
}

# 1. The desktop at 80x24: the tree, a found device and its ports, the
#    boot messages, the help, the blocks and a clean exit.
start 80 24 en_US.UTF-8 -i -f desktop
check desktop
keys / a h c i 0 Enter
check desktop-ahci0
keys d
check desktop-ahci0-messages
keys d l j
check desktop-sd0
keys '?'
check help
keys x b
check desktop-blocks
keys b q
check quit

# 2. Runs open and close, and the cursor keys.
start 80 24 en_US.UTF-8 -i -f desktop
keys Down Down Down Right
check run-open
keys Left Left
check run-parent
keys End
check end
keys Home - Right
check close-all
# A name finds that device first: em0, not spdmem0, which holds "em0".
keys / e m 0 Enter
check find-name

# 3. The laptop at 120x40: a disk that went away, devices attached after
#    boot, USB details, every row open, and PCI details.
start 120 40 en_US.UTF-8 -i -f laptop
check laptop
keys / s d 2 Enter
check laptop-sd2
keys / u r e 0 Enter
check laptop-ure0
keys +
check laptop-open
keys n
check laptop-next
# The PCI detail of root: MSI-X and its memory; a line and I/O ports.
keys / n v m e 0 Enter
check laptop-nvme0
keys / i c h i i c 0 Enter
check laptop-ichiic0

# 4. ASCII, in the C locale; a resize to a small window and back.
start 80 24 C -i -f vm
check ascii
resize 50 10
check small
resize 100 30
check resized

# 5. Private values: the question, and no is the answer.
start 80 24 en_US.UTF-8 -i -f pi4
keys p
check private-question
keys n
check private-no

# 6. The verbose screen shows the virtual interfaces and other lines.
start 80 24 en_US.UTF-8 -i -v -f vmd
keys End
check verbose-end

# 7. The drivers tab: a driver, its manual in the reader, a link and back,
#    a manual that is not there, a device in the tree, a found driver, no
#    driver.
start 100 30 en_US.UTF-8 -i -f desktop
keys 3
check drivers
keys j
check drivers-acpibtn
keys m
check manual
keys Tab Tab
check manual-section
# Tab goes to the link in the text, to SEE ALSO, then to its first link.
keys Tab Tab Tab Enter
check manual-link
keys Escape
check manual-back
keys Tab Enter
check manual-missing
keys m t
check drivers-tree
keys 3 / a z a Enter
check drivers-find
keys End
check drivers-none
keys q

# 7b. The manual on the right of the drivers tab: Tab goes into it (its
#     title in reverse video, since tmux can show heavy lines as light
#     ones: the capture has the escapes), and to
#     a link; a page that is not a driver's opens over it, and Esc goes
#     back. A link to a driver selects the driver. Esc goes back to the
#     list, and Shift-Tab too.
start 100 30 en_US.UTF-8 -i -f desktop
keys 3 j Tab
check dpane-focus -e
keys Tab Tab Tab Enter
check dpane-other
keys Escape
check dpane-back
keys Tab Tab Enter
check dpane-driver
keys Escape
check dpane-list
keys j Tab BTab
check dpane-btab
keys q

# 8. The blocks tab: the selection moves down to the tile below, right,
#    and into the tree; Home, and the manual of the selected device; a tab
#    key closes the manual.
start 120 36 en_US.UTF-8 -i -f desktop
keys 2
check blocks
# The details in the blocks have no hint for d, which works in the tree.
keys Right
check blocks-memory
keys Left j j
check blocks-down
keys l
check blocks-right
keys j Enter
check blocks-tree
keys 2 Home Right Right m
check blocks-manual
keys 1
check blocks-tab
keys q

# 9. A manual: a link in a paragraph, the looks that man(1) gives, a
#    search, and man(1) with its pager for M, then the screen again.
start 100 30 en_US.UTF-8 -i -f desktop
keys 3 / a z a Enter m Tab Tab Tab
check manual-text-link -e
keys Enter
check manual-text-open
keys Escape / a u d i o Enter
check manual-find -e
keys n n
check manual-find-next
keys M
check manual-man
keys q
check manual-man-back
keys q

# 10. A manual in the C locale is ASCII.
start 80 24 C -i -f desktop
keys 3 / a z a Enter m
check manual-ascii
keys q

# 10b. At 80x24 the manual of the drivers tab is longer than its side:
#      PgDn scrolls it from the list. The side in focus is ASCII too.
start 80 24 C -i -f desktop
keys 3 j
check dpane-ascii
keys NPage
check dpane-ascii-pgdn
keys Tab
check dpane-ascii-focus
keys q

# 11. A dmesg file: the screen says what hwtree did to it, and the details
#     say what a dmesg cannot give. Then a dmesg on the standard input.
start 100 30 en_US.UTF-8 -i -f ../dmesg/mail.txt
check dmesg-file
keys / n v m e 0 Enter
check dmesg-file-nvme0
keys q
start 100 30 en_US.UTF-8 -i -f - \< ../dmesg/pi4.txt
check dmesg-stdin
keys q

# 12. e explains the boot messages: each part of an attach line, the
#     lines after it, PgDn and PgUp, and e or d to go back. Then the
#     features of a CPU, the tables of ACPI, and a device with no driver.
start 80 24 en_US.UTF-8 -i -f desktop
keys / a h c i 0 Enter e
check explain-ahci0
keys NPage
check explain-ahci0-pgdn
keys NPage NPage NPage
check explain-ahci0-end
keys PPage d
check explain-ahci0-messages
keys e e
check explain-ahci0-back
keys q
start 100 40 en_US.UTF-8 -i -f desktop
keys / c p u 0 Enter e NPage NPage
check explain-cpu0-features
# e stays on when the selection moves, as d does.
keys / a c p i 0 Enter
check explain-acpi0
keys / P N P 0 C 1 4 Enter
check explain-nodriver
keys q
# 13. The explanation in the C locale is ASCII.
start 80 24 C -i -f vm
keys / w d 0 Enter e
check explain-ascii
keys q
# 14. The interrupts in the details of a device: the rate between the two
#     samples of a snapshot, or the average since boot from one sample.
start 100 30 en_US.UTF-8 -i -f desktop
keys / i g c 0 Enter
check interrupts-igc0
keys q
start 100 30 C -i -f vm
keys / u h c i 0 Enter
check interrupts-average
keys q
# 15. ? in the help opens the guide, hwtree-dmesg(7); Esc goes back.
start 80 24 en_US.UTF-8 -i -f desktop
keys '?' '?'
check guide
keys Escape
check guide-back
keys q
# 16. The interrupts tab: the busiest first, the vectors of a device and
#     what they are for, a counter of the kernel, the devices with none
#     since boot, and the sort by the count since boot, which keeps the
#     selection on its device. Enter shows the device in the tree.
start 100 30 en_US.UTF-8 -i -f desktop
keys 4
check intr
keys j
check intr-clock
keys End
check intr-none
keys k k k s
check intr-sort
# A counter of the kernel is not in the tree.
keys Home Enter
check intr-clock-enter
keys / i g c 0 Enter Enter
check intr-tree
keys q
# At 80x24 in the C locale, and the PCI rows of root under the counters.
start 80 24 C -i -f laptop
keys 4 / n v m e 0 Enter
check intr-ascii-nvme0
keys q
# 17. A dmesg file has no interrupt counts: no tab 4, and 4 says why.
start 100 30 en_US.UTF-8 -i -f ../dmesg/mail.txt
keys 4
check intr-dmesg
keys q
# 18. The QR tab: the boot messages as QR codes. 6 and Space stop the
#     codes at the first; Right and Left step, round to the last; p shows
#     the private values after a question (the snapshot has none, so the
#     codes stay; test_unit.c checks the change). The captures have the
#     colours: a module is two spaces, light or dark by its colours only.
#     Under the title, a UTF-8 screen has no byte above ASCII (1.13.0:
#     tmux showed the half blocks as "_" to a client with no UTF-8), and
#     the C locale shows the same codes. In a tall window, the facts go
#     over the code. At 80x24, no code fits: the screen gives the size of
#     window that the codes need, and the keys line has no keys for codes.
#     A dmesg file has no tab 4, but it has tab 6.
start 120 40 en_US.UTF-8 -i -f desktop
keys 6 Space
check qr -e
n=$((n + 1))
high=$(printf '[\200-\377]')
if sed 1d "$tmp/screen-qr.txt" | LC_ALL=C grep -q "$high"; then
	echo "FAIL screen-qr: a byte above ASCII under the title" >&2
	fail=$((fail + 1))
fi
keys Right
check qr-next -e
keys Left Left
check qr-last -e
keys p y
check qr-private -e
keys q
start 120 40 C -i -f desktop
keys 6 Space
check qr-ascii -e
n=$((n + 1))
sed 1d "$tmp/screen-qr.txt" >"$tmp/qr-u.txt"
sed 1d "$tmp/screen-qr-ascii.txt" >"$tmp/qr-c.txt"
if ! cmp -s "$tmp/qr-u.txt" "$tmp/qr-c.txt"; then
	echo "FAIL screen-qr-ascii: the C locale shows other codes" >&2
	fail=$((fail + 1))
fi
keys q
start 80 60 en_US.UTF-8 -i -f laptop
keys 6 Space
check qr-tall -e
keys q
start 80 24 en_US.UTF-8 -i -f laptop
keys 6
check qr-small
keys q
start 100 40 en_US.UTF-8 -i -f ../dmesg/mail.txt
keys 6 Space
check qr-dmesg -e
keys q
# 20. The network tab (1.16.0): the cards, the busiest first, with bars
#     in reverse video (captured with -e); the virtual interfaces dimmed
#     under "Virtual", the idle ones under "None since boot". igc0 links
#     at 1000baseT and can do 2500baseT; s sorts by the bytes since boot;
#     Enter shows the card in the tree. At 80x24 in the C locale the
#     counts get short. The laptop has a wireless link; an older snapshot
#     has no counters; a dmesg file lists its cards by their address.
start 120 40 en_US.UTF-8 -i -f desktop
keys 5
check net -e
keys j
check net-igc0
keys End
check net-idle
keys k k
check net-virtual
keys s
check net-sort
keys Home Enter
check net-tree
keys q
start 80 24 C -i -f desktop
keys 5 j
check net-ascii
keys q
start 120 40 en_US.UTF-8 -i -f laptop
keys 5
check net-laptop
keys q
start 100 24 en_US.UTF-8 -i -f vm
keys 5
check net-old
keys q
start 100 24 en_US.UTF-8 -i -f ../dmesg/pi4.txt
keys 5
check net-dmesg
keys q
# 19. Every screen has only ASCII, the lines of boxes and the middle dot
#     (1.14.0): tmux shows every other character as "_" to a terminal that
#     it takes to have no UTF-8, also the down tee U+252C.
keep=
for c in ─ │ ┌ ┐ └ ┘ ├ ┤ ┴ ┼ ━ ┃ ┏ ┓ ┗ ┛ ·; do
	keep="$keep -e s/$c//g"
done
n=$((n + 1))
for f in "$tmp"/screen-*.txt; do
	if LC_ALL=C sed $keep "$f" | LC_ALL=C grep -q "$high"; then
		echo "FAIL $(basename "$f" .txt): a character that tmux cannot show" >&2
		fail=$((fail + 1))
	fi
done
[ "$fail" -eq 0 ] || { echo "test_screen: $fail of $n screens differ" >&2; exit 1; }
if [ "$gold" -eq 1 ]; then
	echo "test_screen: wrote $n golden screens"
else
	echo "test_screen: $n screens as expected"
fi

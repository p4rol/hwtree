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
# screenshots.sh [DIR]: draws the pictures of the screen for the README in
# DIR (docs/screenshots if not given). It runs hwtree -i on the test
# snapshots in tmux(1), sends keys, and draws each screen as an SVG
# picture with tools/screen_svg.awk. No real machine shows in them. Run
# make first.

top=$(cd "$(dirname "$0")/.." && pwd) || exit 1
out=${1:-$top/docs/screenshots}
if [ ! -x "$top/hwtree" ]; then
	echo "screenshots: no hwtree: run make" >&2
	exit 1
fi
if ! command -v tmux >/dev/null 2>&1; then
	echo "screenshots: no tmux(1) here" >&2
	exit 1
fi
mkdir -p "$out" || exit 1
out=$(cd "$out" && pwd) || exit 1

tmp=$(mktemp -d "${TMPDIR:-/tmp}/hwtree-shots.XXXXXXXXXX") || exit 1
sock=hwtree-shots-$$
trap 'tmux -L "$sock" kill-server 2>/dev/null; rm -rf "$tmp"' 0
trap 'exit 1' 1 2 15
unset TMUX
w=100
h=30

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

# start CASE: runs hwtree -i -f CASE in a new window, in tests/cases, so
# that the screen shows no temporary path.
start() {
	case=$1
	tmux -L "$sock" kill-server 2>/dev/null
	tmux -L "$sock" -f /dev/null new-session -d -s hw -x $w -y $h \
	    "cd $top/tests/cases && env -i PATH=/bin:/usr/bin \
	    MANPATH=$top/tests/man TERM=screen-256color LC_CTYPE=en_US.UTF-8 $top/hwtree -i -f $case;
	    sleep 600"
	tmux -L "$sock" set-option -t hw status off >/dev/null
	settle
}

keys() {
	tmux -L "$sock" send-keys -t hw "$@"
	settle
}

# shot NAME: draws the screen as DIR/NAME.svg.
shot() {
	tmux -L "$sock" capture-pane -e -p -t hw >"$tmp/$1.txt" || exit 1
	if [ ! -s "$tmp/$1.txt" ]; then
		echo "screenshots: $1: an empty screen" >&2
		exit 1
	fi
	LC_ALL=en_US.UTF-8 awk -v title="hwtree -i -f $case" -v cols=$w \
	    -v rows=$h -f "$top/tools/screen_svg.awk" "$tmp/$1.txt" \
	    >"$out/$1.svg" || exit 1
	echo "screenshots: $out/$1.svg"
}

start desktop
keys / a h c i 0 Enter Right
shot screen
keys b
shot blocks
keys 3 / a z a Enter
shot drivers
keys m
shot manual
keys q

# The bars of the network tab need a wider window.
w=120
start desktop
keys 5 j
shot network
keys q
w=100

start laptop
keys / u r e 0 Enter
shot usb
keys q
start desktop
keys / a h c i 0 Enter e
shot explain
keys q

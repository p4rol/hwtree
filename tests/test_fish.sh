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
# hwtree.fish against the program. Each option of the getopt(3) string in
# src/main.c is completed, and the file's copy of the string is the
# program's. Where fish is installed, fish reads the file and gives the
# expected completions for command lines, with the devices of a test
# snapshot.
set -u
cd "$(dirname "$0")/.." || exit 1
top=$(pwd)
file=hwtree.fish
fail=0
lines=0
problem() { printf 'test_fish: %s\n' "$*" >&2; fail=1; }
export LC_ALL=C

c=$(sed -n 's/.*getopt(argc, argv, "\([^"]*\)").*/\1/p' src/main.c)
[ -n "$c" ] || problem "no getopt string in src/main.c"
f=$(awk '/^function __hwtree_optstring/ { on = 1; next }
    on && $1 == "echo" { print $2; exit }' "$file")
[ "$c" = "$f" ] || problem "the getopt string is \"$c\", but $file has \"$f\""
want=$(printf '%s' "$c" | tr -d ':' | fold -w 1 | sort | tr -d '\n')
have=$(sed -n 's/^complete -c hwtree .* -s \(.\) .*/\1/p' "$file" | sort | tr -d '\n')
[ "$want" = "$have" ] || problem "the options are \"$want\", but $file completes \"$have\""

if ! command -v fish >/dev/null 2>&1; then
	[ "$fail" = 0 ] || exit 1
	echo "test_fish: no fish, so only the options were checked: ${#want}"
	exit 0
fi

fish --no-execute "$file" || problem "fish cannot read $file"
if command -v fish_indent >/dev/null 2>&1; then
	fish_indent --check "$file" ||
	    problem "$file is not laid out as fish_indent lays it out"
fi

tmp=$(mktemp -d /tmp/hwtree-fish.XXXXXXXXXX) || exit 1
trap 'rm -rf "$tmp"' EXIT
mkdir "$tmp/bin" "$tmp/completions" "$tmp/none" "$tmp/work"
ln -s "$top/hwtree" "$tmp/bin/hwtree"
cp -R tests/cases/desktop "$tmp/work/snap"
cp tests/dmesg/mail.txt "$tmp/work/mail.txt"
cp "$file" "$tmp/completions/"

# What fish completes for the command line $1, in $tmp/work, with only
# this file's completions: one a line, with its description after a tab.
# fish sources the file: fish 4.2 does not autoload completions for
# complete -C in fish -c. fish_complete_path is an empty directory, so no
# installed copy is loaded beside it.
completions() {
	(cd "$tmp/work" && env PATH="$tmp/bin:$PATH" \
	    XDG_CONFIG_HOME="$tmp/config" XDG_DATA_HOME="$tmp/data" \
	    fish --no-config -c \
	    'set fish_complete_path $argv[1]; source $argv[3]; complete -C $argv[2]' \
	    "$tmp/none" "$1" "$tmp/completions/$file") 2>"$tmp/err"
	[ ! -s "$tmp/err" ] ||
	    problem "\"$1\": fish wrote errors: $(cat "$tmp/err")"
}

# The completions for the command line $1 must be $2: the words only,
# sorted, separated by spaces.
expect() {
	lines=$((lines + 1))
	got=$(completions "$1" | cut -f 1 | sort | tr '\n' ' ')
	got=${got% }
	[ "$got" = "$2" ] || problem "\"$1\" gives \"$got\", not \"$2\""
}

# The completions for the command line $1 must hold the word $2.
expect_has() {
	lines=$((lines + 1))
	completions "$1" | cut -f 1 | grep -qxF -- "$2" ||
	    problem "\"$1\" does not give \"$2\""
}

expect "hwtree -" "-I -S -V -b -d -f -i -l -p -v"
expect "hwtree -f " "mail.txt snap/"
expect "hwtree -f mail.txt nv" "nvme0"
expect "hwtree -S " "snap/"
expect "hwtree -f snap ah" "ahci0"
expect "hwtree -fsnap -l az" "azalia0"
expect "hwtree -vf snap em" "em0"
expect "hwtree -d -f snap az" "azalia0"
expect "hwtree -I -f snap ig" "igc0"
expect "hwtree -f snap em0 ah" "ahci0"
expect "hwtree -b -f snap " ""
expect "hwtree -i -f snap " ""
expect "hwtree -f snap -S " "snap/"
expect_has "hwtree -f snap " "mainbus0"
lines=$((lines + 1))
completions "hwtree -f snap em" | grep -q "^em0	Intel I219-V" ||
    problem "em0 does not have its description"
# getopt(3) stops at the first device: no options after it.
lines=$((lines + 1))
completions "hwtree -f snap em0 -" | grep -q '^-' &&
    problem "options are offered after a device"
lines=$((lines + 1))
completions "hwtree -f snap " | grep -q '^"' &&
    problem "a device with no driver is offered"

[ "$fail" = 0 ] || exit 1
echo "test_fish: ${#want} options, $lines command lines completed as expected"

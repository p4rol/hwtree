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
# Every case in tests/cases through every view, against tests/golden.
# -g writes the golden files again from this build; check the diff.
set -eu
cd "$(dirname "$0")/.."
prog=./hwtree
write=0
[ "${1-}" = "-g" ] && write=1
utf8=${HWTREE_UTF8_LOCALE:-en_US.UTF-8}
tmp=$(mktemp -d /tmp/hwtree-golden.XXXXXX)
trap 'rm -rf "$tmp"' 0
fail=0 n=0

# run NAME COLUMNS LOCALE ARGS...: one view into $tmp/NAME
run() {
	name=$1 cols=$2 loc=$3
	shift 3
	env -i PATH=/usr/bin:/bin COLUMNS="$cols" LC_CTYPE="$loc" TZ=UTC \
	    "$prog" "$@" >"$tmp/$name" 2>&1 || echo "exit $?" >>"$tmp/$name"
}

# finish CASE: writes the outputs in $tmp as tests/golden/CASE, or
# compares them with it.
finish() {
	gold=tests/golden/$1
	if [ "$write" = 1 ]; then
		mkdir -p "$gold"
		for f in "$tmp"/*; do
			cp "$f" "$gold/$(basename "$f")"
		done
		return
	fi
	for f in "$tmp"/*; do
		name=$(basename "$f")
		n=$((n + 1))
		if [ ! -f "$gold/$name" ]; then
			echo "golden: $1/$name: no golden file (run make golden)" >&2
			fail=1
		elif ! cmp -s "$f" "$gold/$name"; then
			echo "golden: $1/$name differs:" >&2
			diff -u "$gold/$name" "$f" | head -40 >&2 || true
			fail=1
		fi
	done
}

for dir in tests/cases/*/; do
	case=$(basename "$dir")
	gold=tests/golden/$case
	rm -f "$tmp"/*
	run tree 80 "$utf8" -f "$dir"
	run tree-ascii 80 C -f "$dir"
	run tree-v 100 "$utf8" -v -f "$dir"
	run tree-60 60 "$utf8" -f "$dir"
	run blocks-80 80 "$utf8" -b -f "$dir"
	run blocks-120 120 "$utf8" -b -f "$dir"
	run blocks-60 60 C -b -f "$dir"
	run blocks-v 120 "$utf8" -bv -f "$dir"
	run list 80 "$utf8" -l -f "$dir"
	run drivers 100 "$utf8" -d -f "$dir"
	run drivers-ascii 60 C -d -f "$dir"
	run interrupts 80 "$utf8" -I -f "$dir"
	run interrupts-v 80 "$utf8" -Iv -f "$dir"
	if [ -f "$gold/args" ]; then
		# shellcheck disable=SC2046
		run select 80 "$utf8" -f "$dir" $(cat "$gold/args")
		run select-list 80 "$utf8" -l -f "$dir" $(cat "$gold/args")
		run select-drivers 100 "$utf8" -d -f "$dir" $(cat "$gold/args")
		run select-interrupts 80 "$utf8" -I -f "$dir" $(cat "$gold/args")
	fi
	finish "$case"
done

# The dmesg files in tests/dmesg: each view, the standard input, and a
# snapshot saved from the file and read back.
for file in tests/dmesg/*.txt; do
	case=dmesg-$(basename "$file" .txt)
	rm -rf "$tmp"/*
	run tree 80 "$utf8" -f "$file"
	run tree-ascii 80 C -f "$file"
	run tree-v 100 "$utf8" -v -f "$file"
	run blocks-80 80 "$utf8" -b -f "$file"
	run list 80 "$utf8" -l -f "$file"
	run drivers 100 "$utf8" -d -f "$file"
	run interrupts 80 "$utf8" -I -f "$file"
	env -i PATH=/usr/bin:/bin COLUMNS=80 LC_CTYPE="$utf8" TZ=UTC \
	    "$prog" -f - <"$file" >"$tmp/stdin" 2>&1 || echo "exit $?" >>"$tmp/stdin"
	"$prog" -f "$file" -S "$tmp/snap" 2>/dev/null
	run snapshot 80 "$utf8" -f "$tmp/snap"
	ls "$tmp/snap" >"$tmp/snapshot-files"
	rm -rf "$tmp/snap"
	finish "$case"
done

[ "$write" = 1 ] && { echo "golden files written"; exit 0; }
[ "$fail" = 0 ] || exit 1
echo "golden checks passed: $n outputs of $(ls -d tests/cases/*/ | wc -l |
    tr -d ' ') cases and $(ls tests/dmesg/*.txt | wc -l | tr -d ' ') dmesg files"

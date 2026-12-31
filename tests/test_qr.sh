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
# test_qr.sh [-g]: the modules of QR codes against tests/golden/qr-*.txt.
# Each code is full, with bytes that do not change: tests/test_unit -q
# writes them.  A QR reader read each golden code back to its bytes when
# it was written; with -g, check the new ones the same way (docs/qr.md).
set -eu
cd "$(dirname "$0")/.."
gold=0
[ "${1:-}" = -g ] && gold=1
# Each version with a change of layout, and each level.
codes="v01-L v01-M v01-Q v01-H v02-M v05-L v06-Q v07-H v09-M v10-L v14-Q
v20-H v21-M v27-L v32-Q v36-M v40-L v40-H"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' 0
trap 'exit 1' 1 2 15
./tests/test_unit -q "$tmp"
fail=0
n=0
for c in $codes; do
	n=$((n + 1))
	if [ "$gold" -eq 1 ]; then
		cp "$tmp/$c.txt" "tests/golden/qr-$c.txt"
	elif ! cmp -s "$tmp/$c.txt" "tests/golden/qr-$c.txt"; then
		echo "FAIL qr-$c: the modules are not those of the golden code" >&2
		fail=$((fail + 1))
	fi
done
if [ "$fail" -gt 0 ]; then
	echo "test_qr: $fail of $n codes failed" >&2
	exit 1
fi
echo "test_qr passed: $n codes"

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
# test_screenshots.sh: the pictures in docs/screenshots show the screen as
# it is now. tools/screenshots.sh draws them again in a temporary folder,
# and each must be the same, byte for byte. After a change to the screen,
# run make screenshots and look at the new pictures before the commit.
# Skipped with no tmux(1).

top=$(cd "$(dirname "$0")/.." && pwd) || exit 1
for c in tmux; do
	if ! command -v $c >/dev/null 2>&1; then
		echo "test_screenshots: no $c(1): skipped"
		exit 0
	fi
done
tmp=$(mktemp -d "${TMPDIR:-/tmp}/hwtree-shots-test.XXXXXXXXXX") || exit 1
trap 'rm -rf "$tmp"' 0
trap 'exit 1' 1 2 15

sh "$top/tools/screenshots.sh" "$tmp" >/dev/null || exit 1
fail=0
n=0
for new in "$tmp"/*.svg; do
	name=${new##*/}
	n=$((n + 1))
	if ! cmp -s "$new" "$top/docs/screenshots/$name"; then
		echo "test_screenshots: docs/screenshots/$name is out of date:" \
		    "run make screenshots" >&2
		fail=$((fail + 1))
	fi
done
for old in "$top"/docs/screenshots/*.svg; do
	if [ ! -e "$tmp/${old##*/}" ]; then
		echo "test_screenshots: tools/screenshots.sh does not make" \
		    "docs/screenshots/${old##*/}" >&2
		fail=$((fail + 1))
	fi
done
if [ "$fail" -ne 0 ]; then
	echo "test_screenshots: $fail of $n pictures differ" >&2
	exit 1
fi
echo "test_screenshots: $n pictures match the screen"

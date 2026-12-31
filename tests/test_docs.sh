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
# The README, the manual and the documents in docs/ against the code and
# the rules of docs/writing.md: sentence lengths, the options and keys,
# retired words, named files, links and spelling.
set -eu
cd "$(dirname "$0")/.."
prog=hwtree
man=hwtree.1
docs="README.md SECURITY.md CHANGELOG.md docs/*.md"
man_words=1500
guide=hwtree-dmesg.7
guide_words=2000
fail=0
problem() { printf 'documentation check failed: %s\n' "$*" >&2; fail=1; }

# Sentences of at most 25 words; steps of one sentence of at most 20.
long=$(awk -f tests/md_prose.awk README.md |
    awk -v limit=25 -v name=README.md -f tests/sentence_check.awk)
[ -z "$long" ] || problem "$long"
long=$(awk -v steps=1 -f tests/md_prose.awk README.md |
    awk -v limit=20 -v most=1 -v name="README.md step" -f tests/sentence_check.awk)
[ -z "$long" ] || problem "$long"
[ "$(awk -f tests/md_prose.awk README.md | grep -c .)" -ge 10 ] ||
    problem "too little prose read from README.md"

# The manual as people read it: man_text is the whole rendered page on one
# line, man_prose its prose (tests/man_prose.awk), one paragraph per line.
if command -v mandoc >/dev/null 2>&1; then
	mandoc -T lint -W warning "$man" >&2 ||
	    problem "mandoc -T lint finds faults in $man"
	man_text=$(mandoc -T ascii "$man" | col -bx | tr -s ' \t\n' '   ')
	man_prose=$(sed '/^\.Bd -literal/,/^\.Ed/d; /^\.Dl /d' "$man" |
	    mandoc -T ascii | col -bx | awk -f tests/man_prose.awk)
	[ "$(printf '%s\n' "$man_prose" | grep -c .)" -ge 20 ] ||
	    problem "too little prose read from $man"
	long=$(printf '%s\n' "$man_prose" |
	    awk -v limit=25 -v name="$man" -f tests/sentence_check.awk)
	[ -z "$long" ] || problem "$long"
	words=$(printf '%s\n' "$man_prose" | wc -w | tr -d ' ')
	[ "$words" -le "$man_words" ] ||
	    problem "$man has $words words of prose, more than $man_words"
else
	echo "test_docs: no mandoc, so the manual is checked as written"
	man_text=$(cat "$man")
	words=unchecked
fi

# The guide follows the rules of the manual, with its own limit of words.
if command -v mandoc >/dev/null 2>&1; then
	mandoc -T lint -W warning "$guide" >&2 ||
	    problem "mandoc -T lint finds faults in $guide"
	guide_text=$(mandoc -T ascii "$guide" | col -bx | tr -s ' \t\n' '   ')
	guide_prose=$(sed '/^\.Bd -literal/,/^\.Ed/d; /^\.Dl /d' "$guide" |
	    mandoc -T ascii | col -bx | awk -f tests/man_prose.awk)
	[ "$(printf '%s\n' "$guide_prose" | grep -c .)" -ge 20 ] ||
	    problem "too little prose read from $guide"
	long=$(printf '%s\n' "$guide_prose" |
	    awk -v limit=25 -v name="$guide" -f tests/sentence_check.awk)
	[ -z "$long" ] || problem "$long"
	gwords=$(printf '%s\n' "$guide_prose" | wc -w | tr -d ' ')
	[ "$gwords" -le "$guide_words" ] ||
	    problem "$guide has $gwords words of prose, more than $guide_words"
	# A heading can start with a word that mdoc takes as a macro, such as
	# No: mandoc then drops the word without a warning.
	heads=$(for page in "$man" "$guide"; do
		shown=$(mandoc -T ascii "$page" | col -bx)
		sed -n 's/^\.Ss //p' "$page" | sed 's/\\&//g' |
		while IFS= read -r head; do
			printf '%s\n' "$shown" | grep -qxF "   $head" ||
			    echo "$page does not show its heading \"$head\""
		done
	done)
	[ -z "$heads" ] || problem "$heads"
else
	guide_text=$(cat "$guide")
	gwords=unchecked
fi
man_text="$man_text $guide_text"

# The examples of the guide are lines of the boot messages of the desktop
# case, and its hwtree commands run on that case.
desktop=tests/cases/desktop
examples=$(sed -n '/^\.Bd -literal/,/^\.Ed/p; s/^\.Dl //p' "$guide" |
    grep -v '^\.')
[ "$(printf '%s\n' "$examples" | grep -c .)" -ge 20 ] ||
    problem "too few examples read from $guide"
while IFS= read -r line; do
	case $line in
	'$ hwtree'*)
		[ -x ./hwtree ] || continue
		# shellcheck disable=SC2086
		./hwtree -f "$desktop" ${line#\$ hwtree} >/dev/null 2>&1 ||
		    problem "$guide: \"$line\" fails on $desktop"
		;;
	'$ '*) ;;
	*)
		grep -qxF -- "$line" "$desktop/dmesg.boot" ||
		    problem "$guide quotes a line that is not in $desktop: $line"
		;;
	esac
done <<EOF
$examples
EOF

# Every option is in the README's table of options and in the manual.
options=$(sed -n 's/.*getopt(argc, argv, "\([^"]*\)").*/\1/p' src/main.c |
    tr -d ':' | fold -w 1)
[ "$(printf '%s\n' "$options" | grep -c .)" -ge 6 ] ||
    problem "options not read from src/main.c: $options"
for letter in $options; do
	grep -qE "^\| \`-$letter( [a-z]+)?\` " README.md ||
	    problem "-$letter is not in the README's table of options"
	grep -qE "^\.It Fl $letter( |\$)" "$man" ||
	    problem "-$letter is not in the options of $man"
done

# Every key of the screen's help (src/screen.c) is in "The screen" of the
# manual and in the README's table of keys. Each line of the help has at
# most 25 words.
help=$(awk '/help_text\[\] = \{/ { on = 1; next } on && /^\tNULL/ { exit }
    on && /^\t"/ { s = $0; sub(/^\t"/, "", s); sub(/",$/, "", s); print s }' src/screen.c)
keys=$(printf '%s\n' "$help" | sed 's/: .*//' | tr -s ',' '\n' | sed 's/^ *//')
[ "$(printf '%s\n' "$keys" | grep -c .)" -ge 20 ] ||
    problem "keys not read from src/screen.c: $keys"
long=$(printf '%s\n' "$help" | awk -v limit=25 -v name=help -f tests/sentence_check.awk)
[ -z "$long" ] || problem "$long"
screen=" $(sed -n '/^\.Ss The screen/,/^\.Sh ENVIRONMENT/p' "$man" |
    tr ',\n' '  ' | tr -s ' ') "
while IFS= read -r key; do
	case $screen in
	*" $key "*) ;;
	*) problem "the key \"$key\" is not in \"The screen\" of $man" ;;
	esac
	grep -qF "\`$key\`" README.md ||
	    problem "the key \"$key\" is not in the README's table of keys"
done <<EOF
$keys
EOF

# Named files exist.
for name in $(grep -ohE '`[A-Za-z0-9_./*-]+\.(c|h|sh|awk|md|fish|1|7|txt)`' $docs | tr -d '`' | sort -u); do
	case $name in
	*'*'*) continue ;;
	esac
	[ -e "$name" ] || [ -e "src/$name" ] || [ -e "tests/$name" ] ||
	    [ -e "docs/$name" ] ||
	    problem "$name is named but does not exist"
done

# Links resolve, from the document that holds them.
for file in $docs; do
	for link in $(grep -oE '\]\([^)#]+' "$file" | sed 's/^](//' | grep -v '^https\{0,1\}:' || true); do
		[ -e "$(dirname "$file")/$link" ] || problem "$file links to $link"
	done
done

# UK spelling, but for names that cannot change, in what people read: the
# README, the manual, the fish descriptions and the code's string literals.
american='rganiz|ecogniz|ynchroniz|ehavior|olor[^_]|olor$|nalyz|nitializ|ormaliz|anceled|center'
if grep -nE "$american" README.md "$prog.fish" >&2 ||
    grep -noE '"([^"\\]|\\.)*"' src/*.c | grep -E "$american" >&2 ||
    printf '%s\n' "$man_text" | grep -oE "[^ ]*($american)[^ ]*" |
    grep -v NO_COLOR >&2; then
	problem "the README, the manual, $prog.fish or a message uses an American spelling"
fi

# Retired words (docs/writing.md) stay out of what people read: the code's
# string literals, the descriptions of the fish completions, the manual and
# the README.
retired=$(awk '/^## Retired words/ { on = 1; next } /^## / { on = 0 }
    on && /^\| `/ { sub(/^\| `/, ""); sub(/`.*/, ""); print }' docs/writing.md)
[ "$(printf '%s\n' "$retired" | grep -c .)" -ge 2 ] ||
    problem "retired words not read from writing.md: $retired"
set --
while IFS= read -r retired_word; do
	[ -n "$retired_word" ] && set -- "$@" -e "$retired_word"
done <<EOF
$retired
EOF
found=$( { grep -noE '"([^"\\]|\\.)*"' src/*.c;
    grep -HnoE -e "-d '[^']*'" "$prog.fish"; grep -n '' README.md; } |
    grep -iwF "$@" || true)
found=$found$(printf '%s\n' "$man_text" | grep -oiwF "$@" | sed "s|^|$man: |" ||
    true)
[ -z "$found" ] || problem "retired words (docs/writing.md): $found"

# The limits writing.md gives are the limits this test uses.
for limit in 20 25; do
	grep -qF "limit=$limit " tests/test_docs.sh ||
	    problem "test_docs.sh does not check the limit of $limit words"
	grep -qF "at most $limit words" docs/writing.md ||
	    problem "writing.md does not give the limit of $limit words"
done
grep -qF "at most $man_words words" docs/writing.md ||
    problem "writing.md does not give the manual's limit of $man_words words"
grep -qF "at most $guide_words words" docs/writing.md ||
    problem "writing.md does not give the guide's limit of $guide_words words"

[ "$fail" = 0 ] || exit 1
echo "documentation checks passed: sentences, the manual's $words words," \
    "the guide's $gwords words and its examples," \
    "$(printf '%s\n' "$options" | grep -c .) options," \
    "$(printf '%s\n' "$keys" | grep -c .) keys, files, links, spelling," \
    "retired words, limits"

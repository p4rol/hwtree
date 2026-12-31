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
# fish completions for hwtree(1). make install puts this file in
# /usr/local/share/fish/vendor_completions.d, where fish finds the
# completions of the programs it does not come with. It needs fish 3.7 or
# later, for commandline -x.
#
# tests/test_fish.sh checks that each option of the program is here, and
# tries the completions with fish if it is installed.

# The options: the getopt(3) string in src/main.c.
function __hwtree_optstring
    echo bdf:IilpS:vV
end

# Reads the words before the cursor as getopt(3) does. Prints, one a line:
# the snapshot folder of -f or "", the option letters given, and "yes"
# while options can still come.
function __hwtree_parse
    set -l words (commandline -xpc)
    set -l dir ''
    set -l given ''
    set -l options yes
    set -l optstring (string split '' -- (__hwtree_optstring))
    set -l i 2
    while test $i -le (count $words)
        set -l word $words[$i]
        set i (math $i + 1)
        if test $options = no
            continue
        else if test "$word" = --
            set options no
        else if test "$word" = -; or not string match -q -- '-*' $word
            # getopt(3) stops at the first word that is not an option
            set options no
        else
            # A word of options, such as -vf: a letter that takes a value
            # takes the rest of the word, or else the next word
            set -l letters (string split '' -- (string sub -s 2 -- $word))
            for j in (seq (count $letters))
                set given "$given$letters[$j]"
                set -l k (contains -i -- $letters[$j] $optstring)
                test -n "$k" -a "$letters[$j]" != ":"; or continue
                set -l next $optstring[(math $k + 1)]
                test "$next" = ":"; or continue
                set -l value (string sub -s (math $j + 2) -- $word)
                if test -z "$value"
                    set value $words[$i]
                    set i (math $i + 1)
                end
                test $letters[$j] = f; and set dir $value
                break
            end
        end
    end
    echo $dir
    echo $given
    echo $options
end

# True while device names can come: not with -b, -i, -S or -V.
function __hwtree_devices_ok
    set -l p (__hwtree_parse)
    not string match -qr '[biSV]' -- "$p[2]"
end

# True while options can come.
function __hwtree_options_ok
    set -l p (__hwtree_parse)
    test "$p[3]" = yes
end

# The devices of the machine, or of the snapshot of -f, with their
# descriptions, from hwtree -l.
function __hwtree_devices
    set -l p (__hwtree_parse)
    set -l args -l
    test -n "$p[1]"; and set args -l -f $p[1]
    hwtree $args 2>/dev/null | awk -F '\t' 'NR > 1 && $1 !~ /^"/ { print $1 "\t" $NF }'
end

complete -c hwtree -f
complete -c hwtree -n __hwtree_options_ok -s b -d 'print the blocks'
complete -c hwtree -n __hwtree_options_ok -s d -d 'print the drivers and what each is'
complete -c hwtree -n __hwtree_options_ok -s f -r -F -d 'read a snapshot or a dmesg file'
complete -c hwtree -n __hwtree_options_ok -s I -d 'print the interrupt counts of the devices'
complete -c hwtree -n __hwtree_options_ok -s i -d 'open the screen'
complete -c hwtree -n __hwtree_options_ok -s l -d 'print a list of the devices'
complete -c hwtree -n __hwtree_options_ok -s p -d 'show the private values'
complete -c hwtree -n __hwtree_options_ok -s S -x -a '(__fish_complete_directories)' -d 'save a snapshot'
complete -c hwtree -n __hwtree_options_ok -s v -d 'show more'
complete -c hwtree -n __hwtree_options_ok -s V -d 'print the version'
complete -c hwtree -n __hwtree_devices_ok -a '(__hwtree_devices)'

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
# The live system, on OpenBSD: hwtree reads what the base tools read. The
# sources of a -p snapshot are compared with dmesg(8), sysctl(8),
# ifconfig(8), mount(8) and vmstat(8); as root, also with pcidump(8) and
# usbdevs(8).
# A snapshot without -p holds none of the private values of this machine.
# Nothing is written outside a temporary folder.
set -u
cd "$(dirname "$0")/.." || exit 1
hw=$(pwd)/hwtree
fail=0
n=0
problem() { printf 'test_live: %s\n' "$*" >&2; fail=1; }
export LC_ALL=C TZ=UTC

if [ "$(uname -s)" != OpenBSD ]; then
	echo "test_live: not OpenBSD: skipped"
	exit 0
fi
tmp=$(mktemp -d /tmp/hwtree-live.XXXXXXXXXX) || exit 1
trap 'rm -rf "$tmp"' 0
trap 'exit 1' 1 2 15

# The views run, and name the root of the tree.
for view in "" -v -l -b "-b -v"; do
	n=$((n + 1))
	# shellcheck disable=SC2086
	"$hw" $view >"$tmp/view" 2>"$tmp/err" || problem "hwtree $view: $(cat "$tmp/err")"
	[ ! -s "$tmp/err" ] || problem "hwtree $view writes: $(cat "$tmp/err")"
	grep -q mainbus0 "$tmp/view" || [ "$view" = -b ] || [ "$view" = "-b -v" ] ||
	    problem "hwtree $view does not show mainbus0"
done

n=$((n + 1))
"$hw" -p -S "$tmp/p" 2>"$tmp/err" || problem "-p -S: $(cat "$tmp/err")"
[ -e "$tmp/p/PRIVATE" ] || problem "a -p snapshot of the system is not marked PRIVATE"
cmp -s "$tmp/p/dmesg.boot" /var/run/dmesg.boot ||
    problem "dmesg.boot is not /var/run/dmesg.boot"

# The message buffer can grow between the two reads: the snapshot is the
# start of what dmesg(8) prints after it.
n=$((n + 1))
dmesg >"$tmp/dmesg"
size=$(wc -c <"$tmp/p/dmesg" | tr -d ' ')
dd if="$tmp/dmesg" bs="$size" count=1 2>/dev/null | cmp -s - "$tmp/p/dmesg" ||
    problem "the message buffer is not what dmesg(8) prints"

# Sensor names and the hw values that do not change.
n=$((n + 1))
sysctl hw.sensors | cut -d = -f 1 >"$tmp/want"
cut -d = -f 1 "$tmp/p/sensors" | diff "$tmp/want" - >"$tmp/diff" ||
    problem "the sensors are not those of sysctl hw.sensors: $(cat "$tmp/diff")"
for v in hw.machine hw.model hw.ncpu hw.ncpufound hw.physmem hw.vendor \
    hw.product kern.osrelease; do
	want=$(sysctl -n "$v" 2>/dev/null) || continue
	got=$(sed -n "s/^$v=//p" "$tmp/p/hw")
	[ "$got" = "$want" ] || problem "$v is \"$got\", sysctl gives \"$want\""
done

# Interfaces and mounts.
n=$((n + 1))
ifconfig | sed -n 's/^\([a-z0-9]*\): flags=.*/\1/p' >"$tmp/want"
cut -f 1 "$tmp/p/net" | diff "$tmp/want" - >"$tmp/diff" ||
    problem "the interfaces are not those of ifconfig: $(cat "$tmp/diff")"
mount | awk '{ print $1 "\t" $3 }' >"$tmp/want"
cut -f 1,2 "$tmp/p/mounts" | diff "$tmp/want" - >"$tmp/diff" ||
    problem "the mounts are not those of mount(8): $(cat "$tmp/diff")"

# The interrupt counters are those of vmstat(8) -i, which leaves out the
# counters at 0. The snapshot has two samples, and -I prints a table.
n=$((n + 1))
vmstat -i | awk 'NR > 1 && $1 != "Total" { print $1 }' | sort >"$tmp/want"
awk '$1 == "uptime" { s++; next } s == 2 { print $1 }' "$tmp/p/interrupts" |
    sort >"$tmp/all"
awk '$1 == "uptime" { s++; next } s == 2 && $2 > 0 { print $1 }' \
    "$tmp/p/interrupts" | sort >"$tmp/busy"
[ "$(grep -c '^uptime ' "$tmp/p/interrupts")" = 2 ] ||
    problem "the interrupts of a snapshot are not two samples"
comm -23 "$tmp/want" "$tmp/all" >"$tmp/diff"
[ ! -s "$tmp/diff" ] || problem "vmstat -i has counters that hwtree has not: $(cat "$tmp/diff")"
comm -13 "$tmp/want" "$tmp/busy" >"$tmp/diff"
[ ! -s "$tmp/diff" ] || problem "hwtree has counters that vmstat -i has not: $(cat "$tmp/diff")"
"$hw" -I >"$tmp/view" 2>"$tmp/err" || problem "hwtree -I: $(cat "$tmp/err")"
head -1 "$tmp/view" | grep -q '^DEVICE  *IRQ  *SINCE BOOT  *NOW/s$' ||
    problem "hwtree -I does not start with its header"

# Each driver line is what apropos(1) finds for that name in section 4:
# the same page and the same line.
n=$((n + 1))
while IFS='	' read -r drv page desc; do
	# apropos prints "usb, uhub(4) - text" or "cpu(4/amd64) - text"
	apropos -s 4 "Nm=$drv" | awk -v d="$drv" -v p="$page" -v t="$desc" '
	    { i = index($0, "("); n = split(substr($0, 1, i - 1), w, ", ")
	      rest = substr($0, i); sub(/^\([^)]*\) - /, "", rest)
	      hd = hp = 0; for (k = 1; k <= n; k++) { hd += w[k] == d; hp += w[k] == p }
	      if (hd && hp && rest == t) found = 1 }
	    END { exit !found }' ||
	    problem "driver $drv: \"$page(4) - $desc\" is not what apropos gives:" \
	    "$(apropos -s 4 "Nm=$drv" | head -1)"
done <"$tmp/p/drivers"
[ "$(grep -c . "$tmp/p/drivers")" -ge 5 ] || problem "fewer than 5 drivers"
dmesg_drivers=$(sed -n 's/^\([a-z][a-z0-9_]*[a-z_]\)[0-9][0-9]* at .*/\1/p' \
    /var/run/dmesg.boot | sort -u | wc -l | tr -d ' ')
"$hw" -d | tail -n +3 | grep -vc 'no driver' >"$tmp/count"
[ "$(cat "$tmp/count")" -ge "$dmesg_drivers" ] ||
    problem "-d shows $(cat "$tmp/count") drivers, dmesg.boot has $dmesg_drivers"

# As root: PCI functions as pcidump(8) lists them, USB devices as usbdevs(8).
if [ "$(id -u)" = 0 ]; then
	n=$((n + 1))
	pcidump | sed -n 's/^ *\([0-9]*:[0-9]*:[0-9]*\): .*/\1/p' |
	    sort >"$tmp/want"
	awk '{ print $2 }' "$tmp/p/pci" | sort |
	    diff "$tmp/want" - >"$tmp/diff" ||
	    problem "the PCI functions are not those of pcidump: $(cat "$tmp/diff")"
	# The BARs, the capabilities, MSI, MSI-X and the power state, as
	# pcidump -v gives them, in one form: "0 1:0:0 bar 0x10 0xdf1/0x100".
	pcidump -v | awk '
	function h(x) { sub(/^0x0*/, "", x); return "0x" (x == "" ? "0" : x) }
	/^Domain \/dev\/pci/ { d = $2; sub(/.*pci/, "", d); sub(/:$/, "", d) }
	/^ [0-9]+:[0-9]+:[0-9]+: / { f = d " " $1; sub(/:$/, "", f); c = "" }
	/: BAR (mem|io) / { r = $1; sub(/:$/, "", r)
		a = $NF; split(a, p, "/")
		print f, "bar", h(r), h(p[1]) "/" h(p[2]) }
	/: Capability 0x/ { c = $3; sub(/:$/, "", c); print f, "cap", c }
	/: Enhanced Capability 0x/ { e = $4; sub(/:$/, "", e)
		print f, "ecap", e; c = "" }
	/^\t\tState: D/ && c == "0x01" { print f, "power", $2 }
	/^\t\tEnabled: / && c == "0x05" { v = $5; gsub(/[^0-9]/, "", v)
		print f, "msi", $3 + 0, v + 0, ($2 == "yes;") ? "on" : "off" }
	/^\t\tEnabled: / && c == "0x11" { b = $NF
		sub(/:.*/, "", b); print f, "msix", $5 + 0,
		($2 == "yes;") ? "on" : "off", "bar", b }
	' | sort >"$tmp/want"
	awk '
	function h(x) { sub(/^0x0*/, "", x); return "0x" (x == "" ? "0" : x) }
	{ f = $1 " " $2
	for (i = 3; i <= NF; i++) {
		if ($i == "bar" && i + 4 <= NF && $(i + 2) ~ /^(io|mem)/) {
			print f, "bar", h($(i + 1)), h($(i + 3)) "/" h($(i + 4))
			i += 4
		} else if ($i == "caps" || $i == "ecaps") {
			n = split($(i + 1), c, ",")
			for (j = 1; j <= n; j++)
				print f, ($i == "caps" ? "cap" : "ecap"), "0x" c[j]
			i++
		} else if ($i == "power") {
			print f, "power", $(i + 1); i += 3
		} else if ($i == "msi") {
			print f, "msi", $(i + 1), $(i + 2), $(i + 3); i += 3
		} else if ($i == "msix") {
			print f, "msix", $(i + 1), $(i + 2), "bar", $(i + 4)
			i += 6
		}
	} }' "$tmp/p/pci" | sort |
	    diff "$tmp/want" - >"$tmp/diff" ||
	    problem "the PCI detail is not that of pcidump -v: $(cat "$tmp/diff")"
	grep -q ' bar 0x' "$tmp/p/pci" || problem "no BARs in the pci source"
	usbdevs | grep -c 'addr ' >"$tmp/want"
	grep -c . "$tmp/p/usb" | diff "$tmp/want" - >/dev/null ||
	    problem "the USB devices are not those of usbdevs"
fi

# Without -p, none of the private values of this machine.
n=$((n + 1))
"$hw" -S "$tmp/h" 2>"$tmp/err" || problem "-S: $(cat "$tmp/err")"
[ ! -e "$tmp/h/PRIVATE" ] || problem "a snapshot without -p is marked PRIVATE"
secrets=$( { ifconfig | awk '$1 == "lladdr" || $1 == "inet" { print $2 }
	$1 == "inet6" { sub(/%.*/, "", $2); print $2 }';
    sysctl -n hw.serialno hw.uuid 2>/dev/null;
    sysctl -n hw.disknames | tr ',' '\n' | sed -n 's/^[^:]*:\(.\{16\}\)$/\1/p'; } |
    grep -v -e '^127\.' -e '^::1$' -e '^fe80::1$' -e '^$' | sort -u)
for s in $secrets; do
	grep -rqF -- "$s" "$tmp/h" && problem "without -p, the snapshot holds $s"
done
for view in -v -l "-b -v"; do
	# shellcheck disable=SC2086
	"$hw" $view >"$tmp/view" 2>/dev/null
	for s in $secrets; do
		grep -qF -- "$s" "$tmp/view" && problem "hwtree $view shows $s"
	done
done

[ "$fail" -eq 0 ] || exit 1
echo "test_live: $n checks passed against the base tools, as $(id -un)," \
    "$(printf '%s\n' $secrets | grep -c .) private values hidden"

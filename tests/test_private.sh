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
# Private values. 1: the snapshots in tests/cases hold none: hwtree saves
# each one again as it is. 2: a snapshot made here, full of private
# values, saved without -p, holds none of them, and the views of it show
# none; saved with -p, it holds them all and says so. The private values
# are put together at run time, so that no file of the repository holds
# one.
set -u
cd "$(dirname "$0")/.." || exit 1
top=$(pwd)
hw=$top/hwtree
fail=0
n=0
problem() { printf 'test_private: %s\n' "$*" >&2; fail=1; }
export LC_ALL=C TZ=UTC

tmp=$(mktemp -d /tmp/hwtree-private.XXXXXXXXXX) || exit 1
trap 'rm -rf "$tmp"' 0
trap 'exit 1' 1 2 15

# 1. The test snapshots have nothing to hide.
for dir in tests/cases/*/; do
	name=$(basename "$dir")
	n=$((n + 1))
	if ! "$hw" -f "$dir" -S "$tmp/again-$name" 2>"$tmp/err"; then
		problem "$name: -S failed: $(cat "$tmp/err")"
		continue
	fi
	diff -r "$dir" "$tmp/again-$name" >"$tmp/diff" ||
	    problem "$name holds private values: $(cat "$tmp/diff")"
done

# 2. A snapshot with private values of every kind.
h=12
mac=$(printf '%s:%s:%s:%s:%s:%s' $h 34 56 78 9a bc)
ipv4=$(printf '%s.%s.%s.%s' 192 0 2 17)
ipv6=$(printf '%s:%s::%s' 2001 db8 17)
duid=0123456789abcdef
naa=5000c500$h$h$h$h
in=$tmp/in
mkdir "$in"
cat >"$in/dmesg.boot" <<EOF
OpenBSD 8.0 (GENERIC.MP) #1: Mon Dec  7 14:23:53 UTC 2026
    builder@build.example.org:/usr/src/sys/arch/amd64/compile/GENERIC.MP
real mem = 8589934592 (8192MB)
mainbus0 at root
cpu0 at mainbus0: apid 0 (boot processor)
acpi0 at bios0: ACPI 6.0
acpibat0 at acpi0: BAT0 model "B1" serial BATSER42 type LiP oem "X"
pci0 at mainbus0 bus 0
em0 at pci0 dev 31 function 6 "Intel I219-V" rev 0x31: msi, address $mac
ahci0 at pci0 dev 23 function 0 "Intel AHCI" rev 0x31: msi, AHCI 1.3.1
scsibus1 at ahci0: 32 targets
sd0 at scsibus1 targ 0 lun 0: <ATA, SSD, 1> naa.$naa
sd0: 238475MB, 512 bytes/sector, 488397168 sectors, thin
nvme0 at pci0 dev 0 function 0 "Samsung" rev 0x00: msix, NVMe 1.3
nvme0: SAMSUNG MZ, firmware 1, serial NVMESER77
umass0 at uhub0 port 2 configuration 1 interface 0 "X" rev 2.00/1.00 addr 3
sd1 at scsibus4 targ 1 lun 0: <X, Y, 1.00> removable serial.0781558190USBSER
em0: got address $ipv4, gateway $ipv6
root on sd0a ($duid.a) swap on sd0b dump on sd0b
EOF
cp "$in/dmesg.boot" "$in/dmesg"
cat >"$in/hw" <<EOF
hw.machine=amd64
hw.model=Intel(R) Core(TM) i5-7500T CPU @ 2.70GHz
hw.ncpu=1
hw.vendor=X
hw.product=Y
hw.serialno=HWSER123
hw.uuid=4c4c4544-0042-5810-8031-b3c04f$h$h$h$h$h
hw.disknames=sd0:$duid,sd1:
kern.ostype=OpenBSD
kern.osrelease=8.0
EOF
cat >"$in/sensors" <<EOF
hw.sensors.cpu0.temp0=50.00 degC
hw.sensors.nmea0.angle0=51.5007 degrees (Latitude), OK
hw.sensors.nmea0.angle1=-0.1246 degrees (Longitude), OK
hw.sensors.nmea0.distance0=35.00 m (Altitude), OK
EOF
printf 'em0\t1000baseT full-duplex\tactive\n' >"$in/net"
printf '/dev/sd0a\t/\tffs\nnfshost.example:/export\t/mnt\tnfs\n' >"$in/mounts"
printf 'usb0\t3\t0781:5581\thigh\t200\t2\tUSBSERIAL99\tumass0\tX\tY\n' >"$in/usb"
secrets="$mac $ipv4 $ipv6 $duid $naa BATSER42 NVMESER77 0781558190USBSER
HWSER123 4c4c4544 51.5007 -0.1246 35.00 build.example.org USBSERIAL99
nfshost.example"

# leaks FILE...: the private values that FILE holds.
leaks() {
	for s in $secrets; do
		grep -lF -- "$s" "$@" >/dev/null 2>&1 && printf '%s ' "$s"
	done
}

n=$((n + 1))
"$hw" -f "$in" -S "$tmp/hidden" 2>"$tmp/err" || problem "-S: $(cat "$tmp/err")"
got=$(leaks "$tmp"/hidden/*)
[ -z "$got" ] || problem "saved without -p, the snapshot holds: $got"
[ ! -e "$tmp/hidden/PRIVATE" ] || problem "saved without -p, it is marked PRIVATE"
[ "$(grep -c '(hidden)' "$tmp"/hidden/* | awk -F: '{ s += $2 } END { print s }')" \
    -ge 14 ] || problem "fewer than 14 values hidden"

n=$((n + 1))
for view in "" -v -l -b "-b -v" "-v em0"; do
	# shellcheck disable=SC2086
	"$hw" -f "$in" $view >"$tmp/view" 2>&1 || problem "hwtree $view failed"
	got=$(leaks "$tmp/view")
	[ -z "$got" ] || problem "hwtree $view shows: $got"
done

n=$((n + 1))
"$hw" -p -f "$in" -S "$tmp/private" 2>"$tmp/err" ||
    problem "-p -S: $(cat "$tmp/err")"
[ -e "$tmp/private/PRIVATE" ] || problem "saved with -p, it is not marked PRIVATE"
for s in $secrets; do
	grep -qF -- "$s" "$tmp"/private/* || problem "saved with -p, $s is gone"
done
"$hw" -f "$tmp/private" >"$tmp/view" 2>"$tmp/err" || problem "-f of a -p snapshot"
grep -q 'saved with -p' "$tmp/err" ||
    problem "a snapshot saved with -p gives no warning"
got=$(leaks "$tmp/view")
[ -z "$got" ] || problem "without -p, the -p snapshot shows: $got"

n=$((n + 1))
"$hw" -f "$tmp/private" -S "$tmp/again" 2>/dev/null || problem "-S of a -p snapshot"
got=$(leaks "$tmp"/again/*)
[ -z "$got" ] || problem "a -p snapshot saved again without -p holds: $got"
[ ! -e "$tmp/again/PRIVATE" ] || problem "a -p snapshot saved again is PRIVATE"

[ "$fail" -eq 0 ] || exit 1
echo "test_private: $n checks passed: the test snapshots hold no private values," \
    "and $(printf '%s\n' $secrets | grep -c .) private values stay hidden"

# Development

How hwtree works, and how to test it.

## The path of the data

```
live system ──► source text ──► hide ──► parse ──► model ──► rows ──► views
 (source.c)      (snapshot)    (hide.c)  (dmesg.c,  (model.c) (rows.c) (views.c,
                                          model.c)                     screen.c)
```

1. **Sources** (`src/source.c`). Each source becomes text in the form of
   its snapshot file, so that a snapshot and the live system go the same
   way from here.

   | File         | What it holds | Read with |
   |--------------|---------------|-----------|
   | `dmesg.boot` | `/var/run/dmesg.boot` | read(2) |
   | `dmesg`      | the message buffer, as dmesg(8) prints it | `KERN_MSGBUF` |
   | `hw`         | `name=value` lines of `hw.*` and `kern.*` | sysctl(2) |
   | `sensors`    | as `sysctl hw.sensors` prints them | `HW_SENSORS` |
   | `net`        | `uptime`, then for each interface: name, media, status, up or down, the counters in and out, collisions, the media the card can do; a snapshot holds two reads | getifaddrs(3), `SIOCGIFMEDIA` |
   | `mounts`     | device, mount point, type | getfsstat(2) |
   | `pci`        | one line for each function: IDs, class, PCI Express link | `PCIOCREAD` on `/dev/pci*` (root) |
   | `usb`        | one line for each device: IDs, speed, power, port, serial, drivers | `USB_DEVICEINFO` on `/dev/usb*` (root, wheel) |
   | `drivers`    | driver, manual page, the line of its NAME section | the `.Nm` and `.Nd` lines of `/usr/share/man/man4` and its folder for the machine |

   A snapshot saved with `-p` also holds an empty `PRIVATE` file.

2. **Hide** (`src/hide.c`). Without `-p`, private values become
   `(hidden)` in the text, before anything else sees it. The rules go by
   the form of a value: MAC, IPv4 and IPv6 addresses, DUIDs, `naa.`,
   `eui.`, `t10.`, `serial.` and `uuid.` words, the word after `serial`,
   the line after the `OpenBSD` header, and fixed `hw.*`, sensor, USB and
   mount fields. Hiding is idempotent: hidden text hides to itself, and
   `tests/test_private.sh` holds every test snapshot to that.

3. **Parse** (`src/dmesg.c`). The boot messages give the tree. Each
   `NAME at PARENT` line makes a device; `"DESC" at PARENT not configured`
   makes a device with no driver; `NAME: text` adds a line to a device that
   is there; `NAME detached` marks it. The message buffer gives the lines
   after boot: hwtree finds the end of `dmesg.boot` in it, or, when the
   buffer has wrapped, the last two lines of `dmesg.boot`.

4. **Model** (`src/model.c`). The other sources are joined to the devices:
   sensors by device name, interfaces by name, mounts by disk, PCI rows by
   bus, device and function, USB rows by driver names. Each device gets a
   class (for the blocks), a summary and its facts.

5. **Rows** (`src/rows.c`). The tree becomes rows: runs, chains (a device
   and its one child), and one row for the devices with no driver under a
   parent. Each row has a key that stays the same from one model to the
   next, so that the screen keeps what is open and what is selected.

6. **Views** (`src/views.c`, `src/screen.c`). The tree, the list and the
   blocks print the rows or the model. The screen draws them with curses.

7. **QR codes** (`src/qr.c`). The QR tab packs the boot messages with
   zlib and shows them as a stream of QR codes, made by the encoder in
   the same file. [qr.md](qr.md) gives the format of the stream.

## pledge and unveil

pledge(2) kills a process that reads `kern.msgbuf`, the `hw.*` strings or
`USB_DEVICEINFO`, whatever the promises. So hwtree reads every source
first, with unveil(2) limiting it to `/var/run/dmesg.boot`, `/dev` and
`/usr/share/man/man4`, read-only. Then it calls pledge with `stdio` only (`stdio wpath cpath` for
`-S`, with the folder of `-S` unveiled `rwc`).

The screen on the live system reads the sources again every 2 seconds. A
child process does this: it has the same unveil(2), and no pledge. It sends
the text of each source on a pipe. The screen itself runs with
`stdio tty` after curses has read the terminal database.

The same child gets the manuals for the screen. It runs
`man -c -T ascii -O width=N [-S arch] sec page`: its unveil(2) allows
`/usr/bin/man` to run, and exec(2) ends the unveil for man. The child
checks the words first, and drops the bold and underline of the output.
The screen keeps the last 16 manuals. With `-f`, the child is there only
for the manuals.

## Files

| File | What it holds |
|------|---------------|
| `src/hwtree.h` | The types and functions that the files share. |
| `src/main.c` | Options, unveil and pledge, and the choice of view. |
| `src/source.c` | The live sources. |
| `src/manual.c` | The index of the section 4 manuals, and the drivers source. |
| `src/snapshot.c` | Read and save a snapshot. |
| `src/hide.c` | The rules for private values. |
| `src/dmesg.c` | The parser of the boot messages and the message buffer. |
| `src/model.c` | The model, the other sources, classes, summaries and facts. |
| `src/net.c` | The network interfaces, their counters and rates. |
| `src/rows.c` | Rows, runs, chains and keys. |
| `src/views.c` | The tree, the list and the blocks. |
| `src/screen.c` | The screen and its reader child. |
| `src/util.c` | Buffers, lines, UTF-8 widths, sizes, the glyphs. |

## Tests

`make test` needs no root and no hardware:

| Test | What it checks |
|------|----------------|
| `tests/test_unit.c` | Names, the line shapes of the parser, the join of the message buffer, hiding, formats, the QR encoder and stream. |
| `tests/test_qr.sh` | The modules of 18 QR codes, filled to the end, against `tests/golden/qr-*.txt`: each version with a change of layout, and each level. A QR reader read each golden code back to its bytes when it was written. |
| `tests/test_golden.sh` | Every view of each snapshot in `tests/cases`, at three widths, in UTF-8 and ASCII, against `tests/golden`. |
| `tests/test_private.sh` | The test snapshots hold no private values; a made-up snapshot full of them shows none without `-p`. |
| `tests/man` | Short test manuals for the screen tests: `MANPATH` points there, so the screens do not change with the manuals of the system. |
| `tests/test_screen.sh` | The screen in tmux(1), with keys, against `tests/golden/screen-*.txt`. |
| `tests/test_screenshots.sh` | The pictures in `docs/screenshots` are those that `tools/screenshots.sh` makes. |
| `tests/test_fish.sh` | `hwtree.fish` against the options, and with fish, the completions. |
| `tests/test_docs.sh` | The rules of [writing.md](writing.md). |
| `tests/test_licence.sh` | Each source file starts with the notice in `LICENSE`. |

`make test-live` runs `tests/test_live.sh` on OpenBSD: the sources of a
`-p` snapshot of the machine against dmesg(8), sysctl(8), ifconfig(8) and
mount(8), and as root against pcidump(8) and usbdevs(8). Each driver line
must be what apropos(1) finds for that name. It also checks that
a snapshot without `-p` holds none of the private values of the machine.

`make golden` writes the golden files again. Check the change with
`git diff` before you commit it.

## Test snapshots

Each folder in `tests/cases` is a snapshot, in the hidden form:

| Case | What it is |
|------|------------|
| `desktop` | A real amd64 desktop, with its names changed: SATA, two network interfaces, a GPS. |
| `laptop` | Made up: NVMe, Wi-Fi, a wrapped message buffer, a USB disk that went away, devices after boot. |
| `vm` | A real virtual machine on QEMU, with two boots in its `dmesg.boot`. |
| `vmd` | Made up: an OpenBSD guest of vmd(8), with `dmesg.boot` only. |
| `pi4` | Made up: a Raspberry Pi 4 on arm64, with the message buffer only. |

To add a case from a machine:

1. Run `hwtree -S /tmp/case` on it, without `-p`.
2. Change the names that identify it, such as the vendor and product.
3. Copy the folder to `tests/cases`.
4. Add `tests/golden/NAME/args` if the case needs device names.
5. Run `make golden`, and read every new file.

A case must hold no private value: `tests/test_private.sh` fails if
hiding changes a file of it.

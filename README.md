# hwtree

hwtree shows the hardware of an OpenBSD machine in a terminal. It shows
each device under its parent, as the kernel attached them. Beside each
device are the facts of the other sources: disk sizes, mount points,
network media, temperatures and frequencies.

hwtree has four views: a tree, blocks, a list and a full screen. It only
reads, and it opens no network connection.

```
$ hwtree ahci0 em0
EXAMPLE SFF-1 · i5-7500T · 4 CPUs · 16G · OpenBSD 8.0 amd64
mainbus0 ─ pci0
├─ ahci0 ─ scsibus1  Intel 100 Series AHCI
│  ├─ sd0            EXAMPLE SSD 480G           port 0  447.1G  6.0 Gb/s  in use
│  └─ sd1            EXAMPLE SSD 240G             port 4  223.6G  6.0 Gb/s  root
└─ em0               Intel I219-V                  1000baseT full-duplex  active
```

![The screen of hwtree, with the SATA ports of ahci0](docs/screenshots/screen.svg)

## Install

On OpenBSD 8.0:

1. Run `make`.
2. Run `doas make install`.

This installs `/usr/local/bin/hwtree`, the manual `hwtree(1)` and the
completions for the fish shell.

hwtree is tested on OpenBSD 8.0 (amd64). Its output for arm64 is checked
with test snapshots only.

## Use

| Option | What it does |
|--------|--------------|
| `-b` | Prints the blocks: CPU, memory, storage, network, USB and the other devices. |
| `-d` | Prints the drivers, with the line of each driver's manual that says what it is. |
| `-I` | Prints the interrupt counts of the devices, the busiest first, as `vmstat -i` counts them. |
| `-f path` | Reads a snapshot folder, a dmesg file, or `-` for the standard input, not the machine. |
| `-i` | Opens the screen. |
| `-l` | Prints a list of the devices, with a tab between the fields. |
| `-p` | Shows the private values. |
| `-S dir` | Saves a snapshot in `dir`. |
| `-V` | Prints the version. |
| `-v` | Shows more: each device on its own row, the virtual interfaces, the other boot messages and the interrupt counters at 0. |

Give the names of devices, such as `em0`, to see only those devices, their
parents and their children.

`-d` gives each driver with the line of its section 4 manual:

```
$ hwtree -d
EXAMPLE SFF-1 · i5-7500T · 4 CPUs · 16G · OpenBSD 8.0 amd64
DEVICES         DRIVER      WHAT IT IS (section 4 manual)
acpi0           acpi        Advanced Configuration and Power Interface
acpibtn0-1      acpibtn     ACPI button
ahci0           ahci        Advanced Host Controller Interface for Serial ATA
azalia0         azalia      generic High Definition Audio device
inteldrm0       inteldrm    Direct Rendering Manager device  -> drm(4)
sd0-2           sd          SCSI disk driver
...
```

`-I` shows which devices interrupt the CPU, and how often. hwtree reads
the counts twice, 1 second apart, for NOW/s. igc0 has a counter for each
of its queues:

```
$ hwtree -I
DEVICE     IRQ  SINCE BOOT  NOW/s
igc0:0     64    1 204 453    142
clock      0    86 400 311    100
em0        69    2 287 552     12
ipi        0     3 122 050      5
xhci0      49      431 223      3
...
```

Run hwtree as root to see the PCI details of each function: its IDs, link,
interrupts, power states and memory. To see the USB IDs, run it as root or
as a member of the group wheel.

## The screen

`hwtree -i` opens the screen. It has six tabs:

- **Tree** shows the tree on the left and the selected device on the right.
  A closed device gives the number of devices under it, as `acpi0 (79)`.
- **Blocks** shows the blocks. The arrow keys move between the devices.
- **Drivers** lists the drivers. The right side shows the devices of the
  selected driver and its whole manual. `Tab` goes into the manual, and
  `Esc` goes back to the list. A link to another driver selects it.
- **Interrupts** lists the devices by their interrupts now, the busiest
  first. On the machine, a bar shows the rate of each device: it gets 2
  cells longer each time the rate grows 10 times. The right side shows
  each counter of the selected device, such as the queues of a network
  card, and what the numbers say. Under them, a chart shows the last
  rates: 16 seconds in a narrow window, up to 5 minutes in a wide one. `clock` and `ipi` are counters of the kernel, not devices. The
  bars are spaces in reverse video, so every terminal shows them.
- **Network** lists the network interfaces: the cards first, the busiest
  at the top, then the virtual interfaces, dimmed. Each row gives the
  link and the bits a second in and out, with a bar. The bar gets 1 cell
  longer each time the rate grows 10 times. The right side shows the
  card, its media, the rates and the counts since boot. Under them, it
  says what the counts show, such as a link that is slower than the card
  can do, no carrier, errors or drops. On the machine, charts show the
  last rates in and out. `s` sorts by the bytes since boot.
- **QR** shows the boot messages of the last boot as QR codes, for a phone
  camera. Each code holds a piece of the text, packed with zlib, and the
  codes follow each other, five each second. Each module of a code is two
  coloured spaces, so every terminal shows the codes the same, also in
  tmux and on a serial line. No program reads them yet:
  [qr.md](docs/qr.md) gives the format.

`m` opens the manual of the driver, with the bold and underlined words of
`man`. The left side of a manual lists its sections and the manuals that
it names. `Tab` selects the next heading or link, such as `audio(4)` in
the text, and `Enter` opens the link. `/` finds a word, and `M` shows the
manual in `man` and its pager. On the machine, the screen reads the
changing sources again every 2 seconds: new devices are green. The details
of a device give its interrupts, with a chart of the last rates.

![The drivers tab](docs/screenshots/drivers.svg)

![The network tab, with igc0 at 1000baseT](docs/screenshots/network.svg)

`e` explains the boot messages of the selected device, part by part. It
says what "dev 23 function 0", "msi" and "rev 0x31" mean, and what each
line after the attach line says. For a CPU, it puts the features of the
cpuid lines in groups, such as AES under Security. For `acpi0`, it says
what each table and each sleep state is. A part that hwtree has no words
for is named at the end. Use it to learn what `dmesg` says.

![The boot messages of ahci0, explained](docs/screenshots/explain.svg)

| Key | What it does |
|-----|--------------|
| `1-6` | Shows the Tree, Blocks, Drivers, Interrupts, Network or QR tab. |
| `Up`, `Down`, `k`, `j` | Moves one row. In a manual, scrolls one line. |
| `PgUp`, `PgDn`, `Home`, `End` | Moves one page, or to the first or last row. In the Drivers tab, `PgUp` and `PgDn` scroll the manual. |
| `Right`, `l` | Opens the row, or moves to its first child. |
| `Left`, `h` | Closes the row, or moves to its parent. |
| `Enter`, `Space` | Opens or closes the row. On a driver, goes into its manual. |
| `+`, `-` | Opens all rows, or closes all rows. |
| `Space`, `Left`, `Right` | In the QR tab, stops or starts the codes, or shows the one before or after. |
| `b` | Shows the blocks, or the tree again. |
| `d` | Shows what the kernel said about the device, or its details again. |
| `e` | Explains the boot messages of the device. `PgUp` and `PgDn` scroll the text of `d` and `e`. |
| `m` | Opens the manual of the driver. In a manual, closes every manual. |
| `t` | Shows the device in the tree. |
| `Tab`, `Enter` | In a manual, selects the next heading or link, or goes to it. In the Drivers tab, `Tab` goes into the manual, and after its last link back to the list. |
| `Esc` | Goes back to the manual before, to the list of drivers, or to the tab. |
| `M` | Shows the manual in `man` and its pager. Quit the pager to come back. |
| `/`, `n`, `N` | Finds a device, a driver or a word in a manual, then the next match, or the match before. |
| `s` | In the Interrupts and Network tabs, sorts by the rate now, or by the count since boot. |
| `p` | Shows the private values, after a question, or hides them again. |
| `r` | Reads all sources again. |
| `?`, `q` | Shows the keys, or quits. In the keys, `?` opens the guide to the boot messages. |

## Private values

Some values can identify the machine or tell where it is: network
addresses, serial numbers, DUIDs, the position of a GPS sensor. hwtree
shows `(hidden)` in their place, unless you give `-p`. The manual lists
each kind.

## Snapshots

A snapshot is a folder that holds the sources of hwtree as text files.
Use a snapshot to show the hardware of a machine to other people:

1. Run `doas hwtree -S /tmp/pc` on the machine.
2. Look at the files in `/tmp/pc`.
3. Send the folder.
4. On the other machine, run `hwtree -f pc`.

Without `-p`, the snapshot holds no private values. With `-p`, it holds
them, and a file named `PRIVATE` marks it.

## Dmesg files

A dmesg file holds the boot messages of a machine, as `dmesg` prints them.
With `-f`, hwtree shows that machine from the file. Dmesg files from mails,
web pages and other machines show how other hardware is put together:

```
$ hwtree -f mail.txt
hwtree: mail.txt: 2 boots: hwtree shows the last one, OpenBSD 8.0
hwtree: mail.txt: the quote marks ("> ") of a mail are removed
EXAMPLE Laptop 14 · i7-1260P · 4 CPUs · 15.8G · OpenBSD 8.0 amd64 · dmesg only
mainbus0
├─ bios0                     SMBIOS 3.2, EXAMPLE EXL1.20 06/14/2024
...
$ ssh server dmesg | hwtree -b -f -
```

hwtree shows the last boot of the file. It removes the quote marks of a
mail, the indent of a web page and the carriage returns. A dmesg file has
no sensors, interfaces, mounts, or PCI and USB IDs: the details say so.

## Documents

- The manual, `hwtree(1)`, gives each option, key and source.
- The guide, `hwtree-dmesg(7)`, reads the boot messages of one machine,
  from the first line to the last, and shows each part in hwtree. Read it
  with `man hwtree-dmesg`, or press `?` twice on the screen.
- [development.md](docs/development.md) tells how the code works and how
  to test it.
- [writing.md](docs/writing.md) gives the rules for the text people read.
- [qr.md](docs/qr.md) gives the format of the QR codes of the QR tab.
- [SECURITY.md](SECURITY.md) tells how to report a vulnerability.

## Bugs

Report bugs in [GitHub Issues](https://github.com/p4rol/hwtree/issues).
Report a vulnerability privately, as [SECURITY.md](SECURITY.md) describes.

## Trademarks

QR Code is a registered trademark of DENSO WAVE INCORPORATED.

## Licence

ISC. See [LICENSE](LICENSE).

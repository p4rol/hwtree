# Changes

## 1.16.0 (2027-01-02)

- A new Network tab, key `5`, lists the network interfaces. The QR tab
  is now key `6`.
- The cards come first, the busiest at the top. Then, dimmed, come the
  virtual interfaces, and last the interfaces with no traffic since
  boot. Each row gives the link, such as `1G full` or `no carrier`, and
  the bits a second in and out, with a bar. The bar gets 1 cell longer
  each time the rate grows 10 times, from 1 kb/s.
- The right side shows the card, its media and interrupts, and a table
  of the rates now and the counts since boot: bytes, packets, errors
  and drops. On the machine, a chart shows the last rates in and out.
- Sentences tell what the counters say: a link that is slower than the
  card can do, half duplex, no carrier, errors and drops. For a virtual
  interface, a sentence tells what its kind is, and `m` opens its
  manual, such as `pflog(4)`.
- `s` sorts the Network tab by the bytes since boot, and `Enter` shows
  the card in the tree.
- `-S` writes the counters of each interface twice, 1 second apart, and
  the media that each card can do. A snapshot of an older hwtree lists
  its interfaces with no counters. A dmesg file lists its cards by the
  address in their boot messages.

## 1.15.0 (2027-01-02)

- The interrupts graph is now bars of spaces in reverse video, which
  every terminal shows, also through tmux with no UTF-8. The `_.-:=+*#`
  of 1.14.0 had no clear order.
- In the Interrupts tab, a bar after NOW/s shows the rate of each
  device. The bar gets 2 cells longer each time the rate grows 10 times,
  so a slow device still has a bar next to a fast one.
- The details of a device, in the Interrupts and the Tree tabs, show a
  chart of the last rates: a bar for each read, 5 lines high, with the
  highest rate and 0 on the axis. A low rate has 1 cell, so it is not
  the same as 0. Before, each graph had its own scale and no numbers,
  so a steady rate looked the same as a busy one.
- The chart shows as much time as fits in the window: 16 s, 30 s, 1, 2,
  3 or 5 minutes. Before, the graph always showed 16 s.

## 1.14.0 (2027-01-02)

- In a UTF-8 locale, hwtree now uses only the UTF-8 characters that tmux
  can show to a terminal that it takes to have no UTF-8: the lines of
  boxes and the middle dot. tmux showed the others as `_`. The rest is
  ASCII in every locale:
  - `degC`, `!`, `->`, `...`, `x`, `-` and `>`;
  - the interrupts graph in `_.-:=+*#`;
  - the manuals, from `man -T ascii`, also for `M`.
- The tree marks an open device with `┐` (`┌` at the root) and a closed
  device with `+`, at the end of its branch. The lines to its children
  start under the mark.
- The box in focus has its title in reverse video, as well as heavy
  lines, since tmux can show heavy lines as light ones.
- The line of a manual in `-d` and in the Drivers tab is ASCII in every
  locale. Before, its dashes were UTF-8 also in the C locale.

## 1.13.0 (2027-01-02)

- Each module of a QR code is now two coloured spaces, in every locale.
  Before, a UTF-8 locale drew the codes with half blocks, and tmux showed
  them as `_` to a terminal that it took to have no UTF-8. Now the codes
  need no UTF-8 and no special character of the font.
- A code has error correction level M at least, and is version 10 at
  most, so that a phone can come closer. This needs more codes: the
  boot messages of the desktop test snapshot need 55 codes at 120x40.
- When no code fits, the screen gives the size of window that the codes
  need.

## 1.12.0 (2027-01-01)

- A fifth tab, QR, shows the boot messages of the last boot as QR codes,
  for a phone camera. The text is packed with zlib and cut into pieces,
  one piece in each code. The codes follow each other, five each second.
  `Space` stops them, and `Left` and `Right` step through them.
- The window sets the largest code, and so the number of codes. Each code
  has the highest level of error correction that its size allows. The
  boot messages of the desktop test snapshot need 31 codes at 80x24, and
  8 codes at 120x40.
- Private values stay hidden unless `p` shows them.
- [qr.md](docs/qr.md) gives the format, for a program that reads the
  codes. No such program comes with hwtree yet.
- The QR encoder is part of hwtree, under the same licence. hwtree now
  links zlib, which is part of OpenBSD.
- The tabs show `5 QR` with or without the Interrupts tab, and the keys
  line says `1-5 tabs`.

## 1.11.0 (2026-12-31)

- A fourth tab, Interrupts, lists the devices by their interrupts now, the
  busiest first, with a graph of the last 16 seconds on the machine. The
  devices with no interrupts since boot come last. The selection stays on
  its device when the order changes.
- The right side shows each counter of the device: its IRQ, what it is
  for, its count since boot and its rate now. For igc(4) and ix(4), it
  names the queues and the link, as the code of the drivers does. It says
  whether the device uses MSI or MSI-X, which share of the interrupts the
  busiest counter has, and which devices share an IRQ. As root, the PCI
  rows follow.
- `clock` and `ipi` are counters of the kernel: the right side says what
  they count, and that they are not devices.
- `s` sorts by the rate now, or by the count since boot. `Enter` shows the
  device in the tree, and `m` opens its manual.
- The Drivers tab gives the interrupts of the devices of the driver.
- A dmesg file has no interrupt counts, so it has no Interrupts tab: `4`
  says so.

## 1.10.0 (2026-12-31)

- The Drivers tab shows the whole manual of the selected driver on the
  right, under its devices, in place of the DESCRIPTION section. `Tab`
  goes into the manual and through its headings and links, and back to
  the list after the last one. `Esc` and Shift-Tab go back too.
- In the Drivers tab, `PgUp` and `PgDn` scroll the manual, and `Enter`
  goes into it. `m` opens the manual in the reader, with its sections on
  the left.
- A link in the manual to another driver of the machine selects that
  driver. A link to another page opens it over the driver's page, and
  `Esc` goes back.
- The side that the keys go to has heavy lines.
- In the keys, one line holds `Enter`, `Space`, `+` and `-`.

## 1.9.0 (2026-12-31)

- As root, the details of a PCI function show more, as `pcidump -v`
  gives it, in words: the class by name, the power saving of the PCI
  Express link, MSI and MSI-X with their vectors, the interrupt line, the
  power state, the memory and the I/O ports, and the other capabilities.
  Only the IDs of the capabilities are read: the serial number stays out.
- Without root, the details say "PCI IDs, memory and power: run as root".
- As root, `tests/test_live.sh` compares the new values with
  `pcidump -v`.

## 1.8.0 (2026-12-31)

- A guide, hwtree-dmesg(7), reads the boot messages of one machine: the
  first lines, the root, a device line part by part, the firmware, the
  CPUs, the buses, the disks, the devices with no driver and the lines
  after the boot. Each part ends with a command or a key of hwtree.
- `?` in the keys of the screen opens the guide in the manual reader.
- The manual reader lists the subsections of a page under their
  sections, and Tab goes to them too.
- The documentation check makes sure that each subsection heading of
  the manual and the guide shows as written.
- `make install` installs the guide in man7.

## 1.7.0 (2026-12-31)

- `-I` prints the interrupt counts of the devices, the counters that
  `vmstat -i` shows, the busiest first. hwtree reads them twice, 1 second
  apart, and gives the count since boot and the count a second now.
  `-v` also prints the counters at 0, as `vmstat -i -z` does.
- Snapshots have a file "interrupts" with the two reads.
- The details of a device give its interrupts: the interrupt lines, MSI
  or MSI-X, the count since boot and the count a second now. On the
  machine, a graph shows the counts of the last 16 seconds. A device with
  a counter for each queue, such as igc0, gives their sum.

## 1.6.0 (2026-12-31)

- `e` explains the boot messages of the selected device in the tree. Each
  line comes with what its parts mean: the name, the parent, the place on
  the bus, the chip, its revision, its interrupts and the rest. hwtree
  names the parts that it has no words for.
- For a CPU, `e` puts the features of the cpuid and msr lines in groups,
  such as Security, Virtual machines and Power and time. It also explains
  the caches, MELTDOWN and the speeds of SpeedStep.
- For `acpi0`, `e` says what each table and each sleep state is. For a
  device with no driver, it says what its ACPI ID is, such as "a fan".
- `PgUp` and `PgDn` scroll the text of `d` and `e`, and the last line says
  how many lines are below. The help joins `?` and `q` on one line.

## 1.5.0 (2026-12-31)

- `-f` reads a dmesg file, or the standard input with `-f -`, as well as a
  snapshot folder: `ssh server dmesg | hwtree -b -f -`. hwtree shows the
  last boot of the file. It removes the quote marks of a mail, the indent
  of a web page and the carriage returns, and says what it did.
- Without the hw values, the boot messages give the machine, the CPU, the
  number of CPUs and the product. The header ends with "dmesg only", and
  the details say "PCI IDs, class and link: not in the boot messages".
- The build line of a GENERIC kernel keeps its path when it is hidden, so
  a snapshot keeps the machine: "(hidden):/usr/src/sys/arch/amd64/...".
- The memory of arm64 machines comes from "real mem  = ", with two blanks,
  when there are no hw values.

## 1.4.0 (2026-12-31)

- Manuals on the screen have the bold and underlined words of man(1), and
  UTF-8 quotes and dashes in a UTF-8 locale.
- Each name of a manual in the text, such as audio(4), is a link. `Tab`
  goes to the next heading or link and shows it in reverse; `Enter` opens
  the link. After a scroll, `Tab` starts from the text on the screen.
- `/` finds a word in a manual, and `n` and `N` go to the next match and
  the match before. The screen says "Match 3 of 5".
- `M` shows the manual in man(1) and its pager. The screen comes back when
  the pager stops. In the pager, ^C stays in the pager and ^Z stops
  hwtree with it.

## 1.3.4 (2026-12-29)

- Memory modules show the standard data rate: PC4-21300 is DDR4-2666, not
  DDR4-2662, and PC3-10600 is DDR3-1333.
- The desktop test snapshot describes made-up parts, and the README has a
  Bugs section.

## 1.3.3 (2026-12-29)

- The details say where a device is in words: "Attached to pci1: device
  0, function 0", not "at pci1 dev 0 function 0". The short words of the
  kernel are in full (device, target, address), and a device with no
  driver is "Found on" its parent.

## 1.3.2 (2026-12-29)

- The hint for `d` says what it does: "Press d to see what the kernel said
  about ahci0 (8 lines)". It comes once for each row, after the details,
  and it goes on the next line when the screen is narrow. The lines end
  with "Press d to go back to the details of ahci0".

## 1.3.1 (2026-12-29)

- The tabs are in a new order: 1 Tree, 2 Blocks, 3 Drivers. The two
  layouts of the devices are next to each other.
- The details say what the keys do: "d shows its boot messages (3 lines)",
  "Enter reads the manual". The hint for d shows only in the tree, where d
  works. The boot messages end with "d shows the details again".

## 1.3.0 (2026-12-29)

- The tree on the screen has lines that join each device to its parent. A
  mark at the end of each branch shows if the row is open or closed, and a
  closed device gives the number of devices under it.
- The highlight of the selected row covers its text, not the lines.
- The blocks and the drivers (`-b`, `-d` and the Drivers tab) show only the
  devices that are there now. A device that detached stays in the tree,
  dim.

## 1.2.0 (2026-12-29)

- The screen has three tabs: Tree, Drivers and Blocks. The keys `1`, `2`
  and `3` change the tab.
- The Drivers tab lists the drivers, as `-d` prints them, with the
  DESCRIPTION section of the manual of the selected driver.
- `m` opens the manual of a driver on the screen. `Tab` and `Enter` go to
  its sections and to the manuals that it names; `Esc` goes back.
- In the Blocks tab, the arrow keys move between the devices, and `Enter`
  shows the selected device in the tree.

## 1.1.0 (2026-12-29)

- `-d` prints the drivers: their devices, and the line of each driver's
  section 4 manual that says what it is. A driver that has no manual of its
  own points to the manual that describes it, as `apropos` finds it.
- Snapshots hold a new file, `drivers`, with those lines. For an older
  snapshot, hwtree reads the manuals of the machine it runs on.
- The list (`-l`) has a column for the manual, and the screen shows the
  line of the manual first.

## 1.0.0 (2026-12-29)

The first release.

- The tree of the devices, from the boot messages and the message buffer,
  with the devices that attached or detached after boot.
- Facts from the other sources: sensors, network media, mounts, disk sizes,
  and as root, PCI and USB IDs and link speeds.
- Four views: the tree, the blocks (`-b`), the list (`-l`) and the screen
  (`-i`).
- Snapshots (`-S`, `-f`), and private values hidden unless `-p` is given.
- The manual `hwtree(1)` and completions for the fish shell.

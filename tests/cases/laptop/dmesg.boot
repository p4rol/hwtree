OpenBSD 8.0 (GENERIC.MP) #25: Mon Dec  7 14:23:53 MST 2026
    (hidden)
real mem = 16935636992 (16151MB)
avail mem = 16402563072 (15642MB)
random: good seed from bootblocks
mpath0 at root
scsibus0 at mpath0: 256 targets
mainbus0 at root
bios0 at mainbus0: SMBIOS rev. 3.2 @ 0x99d3b000 (68 entries)
bios0: vendor EXAMPLE version "EXL1.20" date 06/14/2024
bios0: EXAMPLE Laptop 14
efi0 at bios0: UEFI 2.7
efi0: EXAMPLE rev 0x1200
acpi0 at bios0: ACPI 6.3
acpi0: sleep states S0ix S3 S4 S5
acpitimer0 at acpi0: 3579545 Hz, 24 bits
acpimadt0 at acpi0 addr 0xfee00000: PC-AT compat
cpu0 at mainbus0: apid 0 (boot processor)
cpu0: 12th Gen Intel(R) Core(TM) i7-1260P, 2492.06 MHz, 06-9a-03, patch 00000432
cpu0: 48KB 64b/line 12-way D-cache, 32KB 64b/line 8-way I-cache, 1MB 64b/line 10-way L2 cache, 18MB 64b/line 12-way L3 cache
cpu0: smt 0, core 0, package 0, type P
cpu1 at mainbus0: apid 8 (application processor)
cpu1: 12th Gen Intel(R) Core(TM) i7-1260P, 2492.06 MHz, 06-9a-03, patch 00000432
cpu1: smt 0, core 4, package 0, type P
cpu2 at mainbus0: apid 16 (application processor)
cpu2: 12th Gen Intel(R) Core(TM) i7-1260P, 2492.06 MHz, 06-9a-03, patch 00000432
cpu2: smt 0, core 8, package 0, type P
cpu3 at mainbus0: apid 24 (application processor)
cpu3: 12th Gen Intel(R) Core(TM) i7-1260P, 2492.06 MHz, 06-9a-03, patch 00000432
cpu3: smt 0, core 12, package 0, type P
ioapic0 at mainbus0: apid 2 pa 0xfec00000, version 20, 120 pins
acpihpet0 at acpi0: 19200000 Hz
acpiprt0 at acpi0: bus 0 (PCI0)
acpiprt1 at acpi0: bus 2 (RP09)
acpiprt2 at acpi0: bus -1 (RP10)
acpiec0 at acpi0
acpipci0 at acpi0 PCI0: 0x00000010 0x00000011 0x00000000
acpicmos0 at acpi0
acpibat0 at acpi0: BAT0 model "EXB14" serial (hidden) type LiP oem "EXAMPLE"
acpiac0 at acpi0: AC unit online
acpibtn0 at acpi0: LID0
acpibtn1 at acpi0: PWRB
"INTC1055" at acpi0 not configured
"ACPI0010" at acpi0 not configured
tpm0 at acpi0 TPM_ 2.0 (CRB) addr 0xfed40000/0x5000, INTC rev 0x0
acpicpu0 at acpi0: C3(200@1034 mwait.1@0x60), C2(200@253 mwait.1@0x40), C1(1000@1 mwait.1), PSS
acpicpu1 at acpi0: C3(200@1034 mwait.1@0x60), C2(200@253 mwait.1@0x40), C1(1000@1 mwait.1), PSS
acpicpu2 at acpi0: C3(200@1034 mwait.1@0x60), C2(200@253 mwait.1@0x40), C1(1000@1 mwait.1), PSS
acpicpu3 at acpi0: C3(200@1034 mwait.1@0x60), C2(200@253 mwait.1@0x40), C1(1000@1 mwait.1), PSS
acpitz0 at acpi0
acpitz0: critical temperature is 110 degC
acpivideo0 at acpi0: GFX0
acpivout0 at acpivideo0: DD1F
cpu0: Enhanced SpeedStep 2492 MHz: speeds: 2101, 2100, 1900, 1800, 1700, 1500, 1400, 1300, 1100, 1000, 900, 800, 700, 600, 500, 400 MHz
pci0 at mainbus0 bus 0
pchb0 at pci0 dev 0 function 0 "Intel Core 12G Host" rev 0x02
inteldrm0 at pci0 dev 2 function 0 "Intel Iris Xe Graphics" rev 0x0c
drm0 at inteldrm0
inteldrm0: msi, ALDERLAKE_P, gen 12
xhci0 at pci0 dev 20 function 0 "Intel 600 Series xHCI" rev 0x01: msi, xHCI 1.20
usb0 at xhci0: USB revision 3.0
uhub0 at usb0 configuration 1 interface 0 "Intel xHCI root hub" rev 3.00/1.00 addr 1
iwx0 at pci0 dev 20 function 3 "Intel Wi-Fi 6 AX201" rev 0x01, msix
ppb0 at pci0 dev 29 function 0 "Intel 600 Series PCIE" rev 0x01: msi
pci1 at ppb0 bus 2
nvme0 at pci1 dev 0 function 0 "Samsung SM981/PM981 NVMe" rev 0x00: msix, NVMe 1.3
nvme0: SAMSUNG MZVLB512HBJQ-000L7, firmware 5M2QEXF7, serial (hidden)
scsibus1 at nvme0: 2 targets, initiator 0
sd0 at scsibus1 targ 1 lun 0: <NVMe, SAMSUNG MZVLB512, 5M2Q>
sd0: 488386MB, 512 bytes/sector, 1000215216 sectors
pcib0 at pci0 dev 31 function 0 "Intel 600 Series LPC" rev 0x01
azalia0 at pci0 dev 31 function 3 "Intel 600 Series HD Audio" rev 0x01: msi
azalia0: codecs: Realtek ALC257, Intel/0x2818, using Realtek ALC257
audio0 at azalia0
ichiic0 at pci0 dev 31 function 4 "Intel 600 Series SMBus" rev 0x01: apic 2 int 16
iic0 at ichiic0
"Intel 600 Series SPI" rev 0x01 at pci0 dev 31 function 5 not configured
isa0 at pcib0
isadma0 at isa0
pckbc0 at isa0 port 0x60/5 irq 1 irq 12
pckbd0 at pckbc0 (kbd slot)
wskbd0 at pckbd0: console keyboard
pms0 at pckbc0 (aux slot)
wsmouse0 at pms0 mux 0
pcppi0 at isa0 port 0x61
spkr0 at pcppi0
uvideo0 at uhub0 port 6 configuration 1 interface 0 "Chicony Integrated Camera" rev 2.01/0.12 addr 2
video0 at uvideo0
ugen0 at uhub0 port 10 "Intel AX201 Bluetooth" rev 2.00/0.02 addr 3
vmm0 at mainbus0: VMX/EPT
vscsi0 at root
scsibus2 at vscsi0: 256 targets
softraid0 at root
scsibus3 at softraid0: 256 targets
sd1 at scsibus3 targ 1 lun 0: <OPENBSD, SR CRYPTO, 006>
sd1: 488385MB, 512 bytes/sector, 1000213601 sectors
softraid0: CRYPTO volume attached as sd1
root on sd1a ((hidden).a) swap on sd1b dump on sd1b
inteldrm0: 1920x1200, 32bpp
wsdisplay0 at inteldrm0 mux 1: console (std, vt100 emulation), using wskbd0
wsdisplay0: screen 1-5 added (std, vt100 emulation)

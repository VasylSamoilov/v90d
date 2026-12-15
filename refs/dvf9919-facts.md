# The HT802 on the DSPG DVF9919 (board 9610003730A, issue #115)

What we know about HT802s built on the DVF9919, what of it our install path
relies on, and what is still unknown. Read out of Grandstream's public
firmware files and GPL release for facts only; nothing of them is in our
image (DESIGN.md, the one key exception aside). Nobody on the project owns
such a unit: everything below is from files, not from a box.

Marks: **[V]** read directly (an offset, a disassembly, a listing),
**[I]** inferred from how the code uses it, **[U]** unknown.

## The unit

From the owner's report in issue #115: HT802 V3.0A, part 9610003730A, SoC
marked DVF99195AE3BBC, one Si32260 (dual-channel SLIC), Winbond 25Q128JVSQ
flash, stock Program 1.0.33.4, Boot 1.0.33.1, Core 1.0.33.1, Base 1.0.33.3;
its status page reports 120938496 octets of memory (128 MiB under Linux).

## Sources

| file | sha256 | what was read |
|---|---|---|
| `Release_HT802_1.0.33.4.zip` (Grandstream's public download) | `9b1b1a36...c99f2b88` | `ht802fw.bin` (`4df5cd87...7e4`): the owner's firmware; its dvf9919 boot and core |
| `Release_HT802_1.0.65.4.zip` | `e6167171...b99fcd4` | `ht802fw.bin` (`b80f8f49...918e0f`): the current stock file, the same layout |
| `ht8xx_gpl.tar.gz` (Grandstream GPL, 2017) | `b14ae733...cc8e7` | U-Boot 2012.04 `include/configs/dvf99.h`, `drivers/mtd/dspg-qspi.c`; Linux 3.4.20 `arch/arm/boot/dts/dvf99.dtsi` and the HT812 (DVF9919) tree |
| v90d v0.18.21 release, `v90d-ht802fw.bin` | | what the owner tried |

All read with `fw/tools/mkgsfw.py list|extract|verify`, `objdump` and the
loader's own tests.

## Why v0.18.21 does not install [V]

    $ mkgsfw.py verify v90d-ht802fw.bin --cpu dvf9919
    REFUSED: ht802base.bin: for cpu dvf9918, the unit is dvf9919
    REFUSED: ht802prog.bin: for cpu dvf9918, the unit is dvf9919

On a DVF9919 unit the upgrader looks for `ht802boot.dvf9919.bin` and
`ht802core.dvf9919.bin` and the plain `ht802base.bin` and `ht802prog.bin`,
and refuses a file whose cpu text is neither empty, the unit's own nor
`any` (the 1.0.33.4 upgrader holds `%score.%s.bin`, `%sboot.%s.bin`,
`dvf9919` and `invalid cpu %s for partition %s`). Our files said `dvf9918`
everywhere; our core was never looked at. Hardware bits are not the cause:
1.0.33.4's file carries 0x03FF, inside our 0x7FFF.

Every stock HT802 file since at least 1.0.33 carries both processors' boot
and core [V]:

    ht802core.bin           cpu dvf9918   (uImage load 0xC8008000)
    ht802core.dvf9919.bin   cpu dvf9919   (uImage load 0x40008000)
    ht802base.bin           cpu any
    ht802prog.bin           cpu any

The dvf9919 core carries the same version and the same "goes with" pair
as the other, so the boot loader's set choice sees one set either way.
1.0.33.4 is generation 0 and has no partition generation check; 1.0.65.4
adds it (`firmware header part generation invalid`).

## Memory map

| | DVF9918 (HT802 V1.x, V2.x) | DVF9919 (this board) |
|---|---|---|
| RAM | SDRAM at 0xC8000000, 32 MiB | DDR at 0x40000000, 128 MiB [V: owner's status page; HT812 tree `<0x40000000 0x08000000>`] |
| U-Boot linked at | | 0x41000000 [V: `CONFIG_SYS_TEXT_BASE`, the image's vector literals] |
| `loadaddr` (core goes here) | 0xC8800000 | 0x42000000 [V: env strings] |
| `devtree_addr` (factory tree) | 0xC8C00000 | 0x43000000 [V] |
| stock kernel runs at | 0xC8008000 | 0x40008000 [V: uImage header of each core] |
| our loader (LD_LINK) | 0xC9000000 | 0x41800000 (ours) |
| our system image (LD_RUN) | 0xC8008000 | 0x40008000 (ours) |

U-Boot 2012.04 starts at its link address, keeps its first stack below it
(`CONFIG_SYS_INIT_SP_ADDR = TEXT_BASE - 4 KiB - global data`) and then
moves itself, its 2 MiB heap and stack to the top of RAM [V: dvf99.h; I:
the 2012.04 relocation]. 0x41800000 is clear of all of it whether or not it
has moved: 8 MiB above the link address, 8 MiB below `loadaddr`, and with
our loader under 11 KiB plus 8 KiB of stack it ends at 0x41804A90 [V:
`nm`]. bootm copies our core there from `loadaddr` (the two do not overlap)
and reserves that range before it places the device tree [I: 2012.04
`bootm_load_os`, `boot_relocate_fdt`]. Any RAM of 64 MiB or more holds
this layout; `loadaddr` itself needs more than 32 MiB.

## Boot chain [V]

- `gsboot`, the code that picks set A or B, is the same 0x528 octets in the
  DVF9918 U-Boot 1.0.65.1, the DVF9919 U-Boot 1.0.65.1 and the owner's
  DVF9919 U-Boot 1.0.33.1 ("U-Boot dvf99 v1.2.6.1-rc2 2012.04.01 (Sep 23
  2021) evb99-ht81x-qspi"), after normalising addresses. Same flash layout
  (`mtdparts` text identical), same `flash_boot`: the core's 512-octet
  header, the factory tree to `devtree_addr`, `bootm ${loadaddr} -
  ${devtree_addr}`. So everything HARDWARE.md says about how gsboot
  chooses, and that it has no fallback once a set's core passes its
  checksum, holds here too.
- The flash controller setup in U-Boot (registers at 0x05500000, windows at
  0x80000000 and 0xA0000000) and `reset_cpu` (CMU 0x05300000: RSTSR 0x48
  |= 0x30, then 0x7496398B and 0xB5C9C674 to SWSYSRST 0x40) are the same
  code on both processors. Our loader uses exactly these blocks and no
  other.
- The owner's U-Boot knows these chips: gd25q128, en25qh128a, en25qx128a,
  mx25l12833f, w25q128fv (`ef 40 18` and `ef 60 18`), n25q128a, at25dq321a
  and smaller ones. For `ef 40 18` it runs 0x35, sets QE, 0x50, 0x31, 0x06,
  0x98, 0x38 and then 0xC0 with 0x20 in QPI: the sequence fw/drv/qspi.c
  uses, but for the 0x06 and 0x98 (unlock), which only writes need and
  which U-Boot has already done when our loader runs. The same driver of
  ours runs the W25Q128JV of the HT801 V3.0A (BOARDS.md, issue #75).

## The loader's early path

`gsboot` starts our core again after every reset, so whatever stops the
box before the loader has counted the start (fw/loader/boot.h) stops it on
every start, and only a clip on the flash gets it back. The DVF9919's
loader counts the start first (`LD_COUNT_FIRST`); the DVF9918's keeps the
order its units have run (it counts after the image has checked), so its
octets stay those of the releases. Before the count, the DVF9919's loader
does this and nothing else:

1. `start.S`: supervisor mode with interrupts masked; the data cache
   cleaned with the ARM926 test, clean and invalidate loop, write buffer
   drained, instruction cache emptied, MMU and data cache off, TLB
   flushed; then the stack and BSS, inside the loader's own 19 KiB at
   0x41800000. The DVF9919 is an ARM926EJ-S like the DVF9918 [V: "ARM926EJ-S",
   "armv5tej" in the 1.0.65 `ht802core.dvf9919.bin` kernel], and the
   owner's U-Boot cleans its cache with the same loop [V: 1.0.33.1 at
   0x4100259C].
2. The set, from `bootpartition=` in the tree U-Boot hands over in r2: RAM
   reads, only when r2 lies inside 0x40000000 to 0x47FF0000.
3. The flash controller (0x05500000): the setup fw/drv/qspi.c always
   does, then the chip's id on one line, QPI on the way the chip needs it
   (W25Q128JV: 0x35, 0x50, 0x31, 0x38, 0xC0) and the id on four lines.
   U-Boot writes the same two values to the controller (CFG 0x00010009,
   CS timing 0x300) [V: 1.0.33.1 at 0x41017284] and sets the flash clock
   itself, to 33 MHz through its clock table [V: `clk "qspi"`, 33000000,
   same place]; the loader touches no clock.
4. Reads through the window at 0x80000000 [V: "CS 0: %s, base
   0x80000000"]: both cores' headers, the board text at 0x4020, the state
   word.
5. The count: write enable, one word programmed through the window,
   status polled, read back. When the chip did not take it, the
   controller is reset and it is tried again (four times at most): reset
   line 11 of the CMU's register 0x50 [V: the `qspi` entry of the clock
   table, reset 11, lines below 32 in 0x50, in the owner's U-Boot and the
   1.0.65 one alike, as in the DVF9918's].

No UART, timer, watchdog, interrupt, pin or clock is touched, and every
loop is bounded: a controller or chip that does not answer ends in a
timeout and the way back to stock, not in a hang. The waits are counted in
CPU turns for 400 MHz; a faster DVF9919 shortens them, and the shortest
margin left (a page program of 3 ms at most against 4 s of polling at 400
MHz) stays wide. The host tests (`make -C fw/loader test`) show the count
is on the flash before the loader reads any octet of either `base`, and
that a box that dies there on every start is back on stock at the fourth.

What is left, and is not ours to test without a unit: a fault in those
steps that no bound catches, i.e. an access that never completes or an
abort (the loader installs no vectors). Every address in them is one the
DVF9919's own U-Boot uses moments before, in the same way; the page
program is the one step U-Boot's boot path does not take (its `qspi
write` command does). Everything after the count (the image's copy and
check, the tree swap, the kernel, our system) costs at most three starts:
a reset loop ends in stock by itself, a hang after three power cycles.

## What differs, and where we stand

- **The SLIC's SPI block** [V: the stock DVF9919 kernel; the HT812 GPL
  tree]. The DVF9918 boards reach their SLICs through SPI2 (0x05E00000,
  `dspg,spi-dcx`), which is what fw/drv and the line driver know. The stock
  DVF9919 kernel for the HT802 instead binds `dspg,spi-dmw` (SPI1,
  0x05D00000, IRQ 45, chip selects on GPIOs). On the HT812 (also a
  DVF9919) the SLIC hangs on SPI1 with chip select BGPIO10, reset DGPIO25,
  interrupt DGPIO24, PCM on TDM0 (0x05F00000). For this HT802 those lines
  are in the board's own tree in its factory partition [U]. No driver of
  ours speaks SPI1 yet [U: register layout].
- **The lights** [U]: the HT812 has them on GPIO bank 4, 23 to 26; the
  HT802 tree has EGPIO24 to 27.
- **Clocks** [U]: our trees give the AHB as a fixed 133.33 MHz (DVF9918).
  Nothing read so far says the DVF9919's. A different value makes the
  kernel's timer run fast or slow; it does not stop the boot.
- **CPU clock** [U]: the loader's busy waits are counted for 400 MHz. At
  twice that they halve; the longest wait the flash needs (a 4 KiB erase,
  400 ms at most) still has 4 s of polling against it.
- **Ethernet** [I, likely]: the same MAC block, address and interrupt in
  `dvf99.dtsi`, the tree Grandstream's GPL shares between both processors.
  All 20 board trees it publishes (six HT802 boards, none of them this
  one; the HT812 and HT814 boards, all with RAM at 0x40000000) say RMII
  with a fixed link at 100 Mbit/s full duplex [V], and so do the factory
  trees read off DVF9918 units (HARDWARE.md). The
  stock kernel runs the MAC on that fixed link and treats only a QCA8334
  switch apart [V: GPL `stmmac_main.c`, `CONFIG_HT81X_QSPI`]; its DVF9919
  build knows these Ethernet parts by name: KSZ8873, KSZ8863, KSZ8051,
  KSZ8031, RTL8363SB, KSZ8081, QCA8334, RTL8304MB, YT8512H, RTL8363NB,
  RTL8201F [V: strings of the 1.0.65 `ht802core.dvf9919.bin` kernel].
  The interface mode, the MAC's clocks and its pins are set by U-Boot's
  `board_eth_init` on every start (the `CONFIG_HT81X_QSPI` branch reads
  the interface and clock source from the factory data) [V: GPL U-Boot;
  the owner's DVF9919 U-Boot 1.0.33.1 and the 1.0.65 one carry its
  strings, "Net:", "rmii_if", "clksrc: %d, eth: %d", "Invalid ethernet
  interface mode"], and Linux leaves them alone, as on the
  DVF9918 boards. So our tree for this board takes the fixed link too
  (as the HT813's does, run on a unit) and nothing in it depends on which
  PHY is fitted or at which MDIO address. What is not known: the PHY
  itself; whether it needs a register setting that only the stock kernel
  makes (none is in the GPL source); the AHB clock, which only sets the
  MDIO clock and the timer. A link partner that is not at 100 Mbit/s
  full duplex does not work with the stock firmware either.

## What our DVF9919 build does (make release DVF9919=1)

- `ht802core.dvf9919.bin`: our loader built for this memory map
  (`make -C fw/loader SOC=dvf9919 DTB=...`), with this board's device
  tree inside it. It makes the same decisions as the DVF9918's (same
  source), loads the one system image to 0x40008000 and, before starting
  it, puts its tree in place of the HT802's that the image carries (the
  zImage says where it ends; the kernel takes the tree it finds there). An
  image that is not a zImage with exactly one tree behind it is not
  started: the box goes back to stock (fw/loader/test/test_boot.c).
- The kernel is the same zImage: it finds its RAM wherever it is started
  (`CONFIG_ARM_PATCH_PHYS_VIRT`, `CONFIG_AUTO_ZRELADDR`) and takes the
  appended tree (`CONFIG_ARM_APPENDED_DTB`). No `mach-dvf99` change.
- `dvf99-ht802-dvf9919.dts`: the HT802 tree with RAM at 0x40000000 (128
  MiB), without the lights and ramoops, with the line device off and the
  Ethernet on a fixed link (above). With no line device the daemon never
  starts.
- The probe (`fw/probe/`, in the image of every model when DVF9919=1):
  started by init after `rcS`, it ends at once unless the device tree in
  force is this one (compatible `dspg,dvf9919`, which no DVF9918 box is
  ever given), `v90nv where` says board 9610003730A and there is no
  `/dev/v90line`. Then `rcS` has brought the network up as on every box
  (DHCP, the rescue address 169.254.90.1), and the probe serves busybox
  httpd where the daemon would: nowhere with `[status] listen = off` or a
  value the daemon would refuse, otherwise on the daemon's port on the
  rescue address and on the LAN port's own IPv4 address (one server each,
  the second following DHCP), never on every address. The login is
  always asked: `admin` with the settings' `admin_password`, or `admin`
  when none is set (the factory login, where the daemon would ask none).
  Every page answers 403 unless the Host header is a literal IPv4 or
  bracketed IPv6 address with an optional port (against DNS rebinding,
  whatever the password), and "Back to the stock firmware" is refused
  unless its Origin, or else its Referer, names that Host apart from case
  (the daemon's rule: neither header, refused). Its page, at `/` and
  `/firmware`, offers
  the factory device tree (flash 0x8000, as long as its header says, 16
  KiB at most), the kernel log, a few system facts (`/proc` and the
  Ethernet port's state, the MDIO bus) and "Back to the stock firmware",
  which hands the same form to `v90nv serve-stock` as the daemon's page
  does. A start is confirmed only once that page has been sent to an
  address on the network (not the box's own loopback) and the start is a
  minute old: then the box is known to be reachable both ways. Each start
  needs its own: three starts in a row in which nobody opened the page,
  and the loader gives the box back to stock, as before. If the Ethernet
  does not come up, nobody can open the page and that is what happens.
  Tests: `fw/tools/test_probe.sh`.
- `base` and `prog` say `any`; the system image is the one the DVF9918
  boxes get from the same file (with DVF9919=1 it carries the probe, which
  does nothing on them).
- Room [V: `make release` with and without DVF9919=1, v0.18.21 sources,
  2026-12-14]: `base` holds a system image of 3145216 octets at most
  (0x300000 less the stock header). The HT802's is 3134860 octets without
  DVF9919=1 (10356 left) and 3142764 with it (2452 left: the probe costs
  7904 octets compressed); the HT801's and HT813's grow the same, the
  HT801's to 3142791 (2425 left, the least room of the three). The HT802
  file grows from 3144776 to 3164168 octets with the second core.

## What would settle the unknowns

1. A UART log of one stock boot of the unit (U-Boot banner, `bdinfo`,
   Linux's first lines: memory, clocks, the SPI and TDM probes).
2. The device tree in the unit's `factory` partition (at factory offset
   0x4000 on the DVF9918 boards, HARDWARE.md; U-Boot hands 16 KiB of it to
   the kernel), for the SLIC's chip select, reset and interrupt lines. A
   clip reader on the flash gets it without changing anything; so does the
   probe's page, if our system comes up on the unit with its network.

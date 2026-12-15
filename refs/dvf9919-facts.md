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

- **The SLIC's SPI block** [V: the board's factory tree, below; the stock
  DVF9919 kernel; the GPL sources]. The DVF9918 boards reach their SLICs
  through SPI2 (0x05E00000, `dspg,spi-dcx`). This board has its Si32260
  on SPI1 (0x05D00000, `dspg,spi-dmw`), chip select BGPIO10, reset
  DGPIO25, interrupt DGPIO24, PCM on TDM0 (0x05F00000): the same lines as
  the HT812 (also a DVF9919). The line driver speaks SPI1 for this board
  (below, "SPI1, the DMW block").
- **The lights** [V: the factory tree]: WAN EGPIO24, RJ45 EGPIO23, PHONE1
  EGPIO25, PHONE2 EGPIO26, where the HT802 tree has WAN 24, RJ45 25,
  PHONE1 26, PHONE2 27 (so WAN is the same line, RJ45 two lower, the
  phones one lower). Active low [I: the same flags as the DVF9918 trees,
  whose lights are active low on the unit].
- **Clocks** [V+I]: the AHB is 200 MHz, not the DVF9918's 133.33 MHz
  (below, "Clocks"). Our DVF9919 tree says so since rc2.
- **CPU clock** [U]: the loader's busy waits are counted for 400 MHz. A
  faster CPU shortens them in proportion; at twice that the longest wait
  the flash needs (a 4 KiB erase, 400 ms at most) still has 2 s of
  polling against it.
- **Ethernet** [V]: the same MAC block, address and interrupt in
  `dvf99.dtsi`, the tree Grandstream's GPL shares between both
  processors. How the stock firmware brings it up is below; rc1 did not
  do what the stock kernel does (it ran a fixed link and never spoke to
  the PHY) and the owner saw no carrier on the cable.

## Ethernet and clocks, as the stock firmware does them

Read off the owner's U-Boot (`ht802boot.dvf9919.bin` of 1.0.33.4, U-Boot
1.0.33.1, its image at file offset 0x46C, run at 0x41000000) and the
stock kernel of the same file (`ht802core.dvf9919.bin`, Linux 3.4.20 at
0xC0008000), with `objdump`; addresses are run addresses. Facts only,
nothing of either is in our image. The GPL sources (U-Boot 2012.04
`board/dspg/evb99/ethernet.c`, Linux 3.4.20 `mach-dvf/clock.c`,
`stmmac_*.c`) agree where they cover the same code.

### U-Boot sets the Ethernet up on every start [V]

The boot log shows no "Net:" line because U-Boot mutes its console, not
because it skips the network: `board_init_r` prints In/Out/Err
(`console_init_r`, 0x41002784), then calls 0x41001E2C, which stores 1 to
the flag at 0x410365C0; `serial_puts` (0x41001DC4), `getc` (0x41001B64)
and `tstc` (0x41001C88) return at once while it is set. Only the
environment's `console=yes` clears it (0x41002734 to 0x41002764), and that
is read before. Then `puts("Net:   ")` (0x410027E8), `eth_initialize`
(called at 0x410027F4) and from it `board_eth_init` (0x41028938, the
board's own, not the weak one at 0x41025EB8), then `main_loop` and the
boot. The DVF9918's U-Boot of the same file (evb9918-ht, 1.0.33.4)
mutes the same way before "Net:"
(0xC84026EC). So all of the following happens before our loader runs,
on every start:

1. **Factory data** [V: 0x41029520 to 0x41029548]: from the hardware
   info U-Boot reads out of the factory partition, the Ethernet part
   (offset 0x344), the interface (0x348) and the RMII clock source
   (0x674). Printed (muted) as "clksrc: %d, eth: %d". The part numbers
   [V: the stock kernel's hardware-info printer reads offset 0x344 at
   0xC0014E78 and jumps through the table at 0xC0014E8C]: 0 KSZ8873, 1
   IC+, 2 KSZ8051, 3 KSZ8863, 4 KSZ8031, 5 RTL8363SB, 6 KSZ8081, 7
   QCA8334, 8 RTL8304MB, 9 YT8512H, 10 RTL8363NB; interface 0 prints
   "RGMII" (0xC0014F10). U-Boot's own branches agree: part 6 gets the
   KSZ8081's registers, part 9 the YT8512H's (item 6). Clock source 0
   external, 1 internal [I: the order of the strings "External",
   "Internal" and U-Boot's code].
2. **Mode** [V: 0x41028938]: interface 0 is RGMII (clock mode 4, GCR1
   mode 1), 1 is RMII (clock mode 2, GCR1 mode 4), anything else
   "Invalid ethernet interface mode". BGPIO31 is taken off GPIO, then
   SYSCFG GCR1 (0x05200004) = (old & ~0xE0) | 2 | mode << 5.
3. **Clocks** (`clk_eth_config`, 0x41001234; field writes through
   0x41000A60): clock source external: CMU 0x20 bit 23 = 1, the internal
   reference clock off, the TX clock pad driven by the PHY. Internal: CMU
   0x1C bit 25 = 1 (PLL2), the reference clock set to 50 MHz (on failure
   bit 25 = 0, sysclk, and again), CMU 0x20 bit 23 = 0, the clock on.
   Always: CMU 0x1C bits 23, 24, 31:30, 29, 28 from the table at
   0x41034F90 (RMII row 1, 1, 0, 0, 1, 1), the "ethrin" clock on and CMU
   0x24 bits 5:0 = 1 (50 MHz / 25 MHz - 1: 100 Mbit/s).
4. **Gates and pins**: for RMII the "rmii_if" reset released and clock
   on, then "ethmac"; EGPIO 0 to 5, 7, 8, 9 taken off GPIO; EGPIO6 a GPIO
   input, EGPIO11 and 12 GPIO outputs, low; the "emaca" pad group on
   (0x4100185C).
5. **PHY reset** [V: 0x410288F8]: only for parts 6 and 9, DGPIO26 (U-Boot
   code 0x1201A; written into the code, not read from the factory data)
   driven low, 15 ms, high, 150 ms. For any other part nothing is pulsed.
6. **MAC and PHY** (`gmac_eth_register`, 0x41017480, PHY address 0
   written into the code): part 6: BMCR = 0x8000 (soft reset), 100 us,
   register 0x16 &= 0x7FFF, and with the internal clock register 0x1F |=
   0x80 (the KSZ8081's 50 MHz clock mode). Part 9 (extended registers
   through 0x1E and 0x1F, 0x41017D30 and 0x41017CE4): 0x40C0 = 0x0F31,
   0x40C3 = 0x0030, 0x50 |= 0x40, 0x200A &= ~0x0400, 0x2027 &= ~0x8000,
   then BMCR = 0x8000. The MAC itself is only registered; nothing starts
   it unless a network command runs.

### The KSZ8081 case, against the DVF9918 and the HT801 V3.0A

- The HT801 V3.0A (9610003630A, issue #75) is the same generation as this
  board: Si32260, W25Q128JV, a KSZ8081 its owner read off the part, but a
  DVF99185 (DVF9918). v90d runs there with the HT802 tree's PHY at MDIO
  address 0 and the generic driver (BOARDS.md). So this board very likely
  has a KSZ8081 in RMII too [I: not read off this board; its factory data
  says, offset 0x344 = 6].
- The DVF9918's GPL U-Boot does for the KSZ8081 (refs/dvf99-core-facts.md
  6.5): reset EGPIO10 low 15 ms, high, 150 ms; BMCR soft reset; register
  0x16 bit 15 cleared; with the internal clock, register 0x1F bit 7 set
  (50 MHz reference input). The owner's DVF9919 U-Boot [V]: the same
  register steps, chosen the same way, from the factory data: part (0x344,
  read at 0x41017498 into r9) == 6 at 0x4101759C, BMCR = 0x8000 at
  0x410175B8, 100 us, register 0x16 read, bit 15 cleared (0x410175E8),
  written (0x410175FC); then only if the clock source (0x674, read at
  0x410174A0 into sl) == 1 (0x41017600), register 0x1F read, `|= 0x80`
  (0x4101762C), written (0x4101763C). The one difference is the reset
  line: DGPIO26 on the DVF9919 (0x410288F8, also for part 9), EGPIO10 in
  the DVF9918's source.
- So the KSZ8081's set-up, the 0x1F bit 7 included, is done by U-Boot on
  every start, exactly when and as the stock code does it, and nothing of
  ours writes a PHY register: the generic driver does no soft reset
  (which would clear 0x1F bit 7, the suspected way the Micrel driver
  stopped the V1.x boards in 0.7.2) and only touches BMCR and the
  advertisement. Neither the stock kernel nor our build branches on the
  part: the stock kernel only prints its name [V: 0xC0014E78].
- The SLIC: the HT801 V3.0A runs its Si32260 as port 1 on channel 0
  through SPI2, chip select DGPIO16, reset EGPIO21 (our HT802 tree, which
  works there). That does not carry over as it is: this board's factory
  tree puts it on SPI1 with other lines (below). The part and the way it
  is driven are the same (one dual-channel part, both channels on one
  select, as on the HT802 V1.x).

### What the stock kernel adds [V]

- No clock, pad, mode or PHY reset: `dvf_eth_config` (0xC00134E4) has no
  caller in the kernel (only its export entry, 0xC026C3DC) nor in a stock
  module; no YT8512 register is written anywhere; the only PHY driver is
  the generic one.
- It attaches the PHY: `stmmac_init_phy` (0xC016807C) builds the PHY's
  name from `plat->phy_addr` (0xC01680C0) and calls `phy_connect`
  (0xC01680EC); only when that fails does it fall back to
  `of_phy_connect_fixed_link` (0xC0168104). `plat->phy_addr` starts at
  -1 and the MDIO scan sets it to the first address that answers [GPL
  `stmmac_platform.c` 81, `stmmac_mdio.c` 318]. Attaching wakes the PHY
  (the generic driver clears power down and isolate, restarts
  autonegotiation) and the link state then comes from the PHY. The
  fixed link at 100 Mbit/s full duplex that all 20 board trees of the
  GPL release carry (and the factory trees of DVF9918 units) is that
  fallback, not what runs when a PHY answers.
- On a speed change its link handler (0xC016838C) resets the RMII
  divider for 10 or 100 Mbit/s (`clk_update_etherdiv`, 0xC0013470). Ours
  does not: 100 Mbit/s works, 10 does not (as on the DVF9918 boards).

So the hardware set-up is complete when U-Boot hands over, also to our
loader, and what rc1 lacked is the kernel's half: talking to the PHY.
Duplicating U-Boot's steps in our loader would redo, on every start and
before the kernel, what has just been done, with factory-data reads and
PHY writes of our own; it would not attach the PHY. Our DVF9919 tree
therefore does what the stock kernel does: no phy-handle and no MDIO
child, so Linux 6.6 scans the bus, takes the first PHY that answers and
drives it with the generic driver (no PHY-specific driver is built,
which keeps every register U-Boot wrote: the generic driver does no soft
reset). Unlike 3.4.20 it has no fixed-link fallback: if no PHY answers,
there is no eth0, and the probe's serial dump (below) says so. Which part
this board has, and whether it is at address 0, is in its factory data
[U]; nothing in our tree depends on it.

### Clocks [V+I]

- U-Boot's bus clock is `sysclk / (CPUCLKCNTRL[5:4] + 1)`, 0 counting as
  /3 (0x41000FE0); it derives its UART divisor (0x41001C00) and its timer
  (hclk / 16, 0x41001AD4) from it. The PLL code that sets 400 MHz and /3
  on the DVF9918 (`clk_reconfigure`, here 0x410014DC) has no caller in
  this U-Boot: the rate is what the preloader ("Bootastic", in the log)
  left, and no file says it.
- The owner's log under rc1 (133.33 MHz in the tree): U-Boot's 115200
  worked, and from Linux's own UART set-up on the port ran at about
  172800. Our driver divides by `div16 = uartclk / baud` = 133333333 /
  115200 = 1157 (`dvf99_uart.c`), so the real clock is about 172800 x
  1157 = 199.9 MHz: **200 MHz** [I, from one measurement]. The timer
  (hclk / 16) then ran 1.5 times fast under rc1, and the MDIO clock
  (stmmac's range for 100 to 150 MHz, /62) was 3.2 MHz, above the 2.5 MHz
  MDIO limit; at 200 MHz stmmac picks /102, 1.96 MHz.
- `sched_clock: 32 bits at 8MHz` in that log is the tree's 133.33 MHz /
  16, not a reading of the chip, and the 199.06 BogoMIPS were counted
  against that fast timer; neither gives the CPU's rate [U].

## The board's factory tree [V]

The owner read it off the unit with rc2's probe and attached it to issue
#115 (`ht802-9610003730A-factory.dtb`, the 16384 octets rc2's probe cut
it to; its header says 18371, but its struct and strings blocks end at
octet 6083, so nothing of it is missing). Read as data, with `dtc`. GPIO
cells are <controller bank pin flags>, bank 0 to 4 = A to E; Linux
numbers are bank * 32 + pin.

| what | factory tree | Linux GPIO |
|---|---|---|
| SLIC | `spi@05d00000`, `dspg,spi-dmw`, IRQ 0x2D (45), okay; child `dspg,dvf_si32178_spi` at reg 0, `spi-max-frequency` 1000000, `id` 0 | |
| SLIC chip select | `cs-gpios` BGPIO10 | 42 |
| SLIC reset | the child's `rst-gpio` DGPIO25 | 121 |
| SLIC interrupt | `silabs_int`, `int-gpio` DGPIO24 (as on the HT812) | 120 |
| SPI2 | `spi@05e00000`, `dspg,spi-dcx`, disabled | |
| PCM | `tdm@05f00000` id 0 ("TDM0"), IRQ 0x3C (60), reset 9, okay; `tdm@06000000` id 1 disabled; `css` `tdm-ownership` 3 | |
| lights | `LED_PHONE1` EGPIO25, `LED_PHONE2` EGPIO26, `LED_WAN` EGPIO24, `LED_RJ45` EGPIO23, flags 0 | 153, 154, 152, 151 |
| reset button | `reset_button` CGPIO23 | 87 |
| Ethernet | `st,spear600-gmac`, `rmii`, `fixed-link` 100 full, an empty `mdio` | |
| RAM | `<0x40000000 0x8000000>`, 128 MiB | |

- The owner reported the SLIC as an Si32260, dual channel: one part for
  both ports, its two channels on the one chip select, as on the HT802
  V1.x and the HT801 V3.0A. The stock kernel's SPI glue for it asks SPI
  mode 3, 8 bits (GPL `drivers/gs/gs-slic.c`, `si3217x_spi_probe`) and
  only claims the reset line; the closed module pulses it.
- "TDM0" at 0x05F00000 is the block the DVF9918 boards use for PCM, and
  that the line driver and `refs/dvf99-io-facts.md` 0.3 call TDM1 (GPL
  `DVF_TDM1_BASE`, `RESET_TDM1` = 9, IRQ 60): only the name differs.
- The Ethernet is the fixed link of every GPL and DVF9918 factory tree;
  the stock kernel attaches the PHY on the bus all the same (above,
  "What the stock kernel adds").
- The factory partition: U-Boot's `flash_boot` copies `qspi read.partial
  factory ${devtree_addr} 0x4000`, which is the partition from offset
  0x4000 to its end (GPL U-Boot `drivers/mtd/dspg-qspi.c`, `read.partial`:
  `part->size - offset` octets), 32 KiB of the 48 KiB partition, not 16.
  Our probe reads as much since this tree (`probe_tree`).

### SPI1, the DMW block [V: GPL Linux 3.4.20 `drivers/spi/spi-dspg-dmw.c`; I where marked]

32-bit registers at 0x05D00000: CFG 0x00, RATE 0x04, INT_EN 0x08,
INT_STAT 0x0C, INT_CLR 0x10, INT_CAUSE 0x14, TX 0x18, RX 0x1C, DELAY
0x20, RX_BUFF 0x3C, DBG 0x40; FIFOs of 16.

- CFG: bit 31 on, 18 and 17 flush the FIFOs, 16 and 15 DMA, 8 ignore
  what comes in, 7 select driven directly, 6 software select, 5 MSB
  first, 4 and 3 hold / off for select 1, 2 and 1 for select 0, bit 0 the
  clock's polarity (the GPL driver sets it for SPI_CPOL clear: 0 for mode
  3).
- INT_EN, INT_STAT, INT_CLR: bit 0 the receive FIFO at its watermark,
  1 receive timeout, 2 receive underrun, 8 transmit FIFO at its
  watermark, 9 transmit overrun; INT_EN bits 7:4 are the receive
  watermark less 1, bits 15:12 the transmit's. INT_STAT bit 10 "done"
  (an "idle" bit 15 is defined, never used). The GPL driver empties the receive FIFO by reading RX while
  INT_STAT bit 0 is set with INT_EN at 0 (a watermark of one octet).
- RATE: a code, the smallest that brings the clock divided at or below
  the wanted rate: the GPL driver starts from clock / rate (2 at least)
  and halves, rounding up, while that is above 2, at most 10 times. So
  the divider is 2 << code [I]. The block's clock is the bus clock (GPL
  `clock.c`: `spi1` is an AHB child, gate 38; `RESET_SPI1` = 38): at 200
  MHz and 1 MHz wanted, code 7, 781 kHz [I: computed].
- Per transfer (GPL, without DMA): RATE, DELAY = 0x100, CFG with the
  flush, then without; INT_EN 0 and INT_CLR all; wait for "done", CFG |=
  on; octets into TX; on the receive watermark, octets out of RX. With
  chip selects on GPIOs (as here) the block's own select is never used.
- U-Boot sets the block up on every start [V: the owner's U-Boot,
  `board_init` 0x410282A8 calls 0x41028E4C, which is GPL U-Boot
  `board/dspg/evb99/spi.c` `board_spi_init` for `CONFIG_HT81X_QSPI`]:
  `spi1` out of reset and its clock on; BGPIO8 (data out), BGPIO9 (data
  in) and BGPIO12 (clock) taken off GPIO with pulls; BGPIO10 and EGPIO10
  left GPIOs; the `spi1` pads on; then the same for SPI2. Neither the stock
  kernel nor ours sets these pins (as for SPI2 on the DVF9918 boards).

What the line driver does with it (`v90d,dvf9919-line`): the same polled
access as on SPI2, one octet per chip-select frame with interrupts off:
CFG = mode 3, MSB first, select 0, direct (0xA8) with the flush and
without, INT_EN 0, INT_CLR all, select low, wait for "done", CFG |= on,
the octet into TX, wait for the receive watermark, RX read, select high.
RATE from the node's clock (the tree's 200 MHz bus clock, code 7) and
DELAY 0x100 once at probe, after the gate and reset U-Boot has already
set. The interrupt line DGPIO24 is not used: the driver polls the hook,
as on every board. Port 2 is the part's second channel, found by reading
the part's family on the one select (as on the HT802 V1.x).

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
  MiB), without ramoops, the bus clock at 200 MHz, the Ethernet PHY found
  on the MDIO bus and driven by the generic driver (above; rc1 had a
  fixed link and 133.33 MHz), and since the factory tree the line on SPI1
  with its lines and the lights at theirs (`v90d,dvf9919-line`, above;
  rc1 and rc2 had the line off and no lights). With the line device
  there, `/dev/v90line` exists, the probe ends at once and the daemon
  runs as on the other boards: its page, its confirmation of the start
  (`rcS`: up a minute, the daemon alive and, on a board new to this
  firmware, the network heard), no serial dump and no shell on ttyS0. A
  SLIC that does not answer leaves `/dev/v90line` there (the driver
  registers port 1 before its thread brings the part up), so the daemon
  and its page with "Back to the stock firmware" run all the same [I: as
  on the DVF9918 boards; not seen on this one]. Checked as
  built by `fw/tools/test_dvf9919_tree.sh` (make release DVF9919=1).
- The probe (`fw/probe/`, in the image of every model when DVF9919=1):
  started by init after `rcS`, it ends at once unless the device tree in
  force is this one (compatible `dspg,dvf9919`, which no DVF9918 box is
  ever given), `v90nv where` says board 9610003730A and there is no
  `/dev/v90line`. It then first sends the factory device tree, the
  kernel log and the system facts out on the serial port, as base64
  between `v90d-dump BEGIN NAME LENGTH SHA256` and `v90d-dump END NAME`
  lines, 76 characters a line with 20 ms after each (`fw/tools/probedump.py
  CAPTURE` turns a capture back into the files and checks them), whether
  or not the network works; then it sets the console's log level back to
  7, which `rcS` had lowered to 4 for the sake of calls (there are none
  here). init also runs `/etc/init.d/probe console` on ttyS0: on this
  board, once the dump is out, "press Enter for a root shell" and a shell
  without a password (the serial port needs the case open); on any other
  box it sleeps and says nothing. `/etc/init.d/probe dump` sends the dump
  again. Under rc1 the probe very likely ran [I]: everything it said went
  to `/dev/kmsg` at the default level 4, which the console no longer
  showed once `rcS` had run `quiet_console` (the last line on the
  owner's log says so), and its page could not be reached with no
  carrier on the cable. rc1 had no shell on the serial port at all.
  Meanwhile `rcS` has brought the network up as on every box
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
  the factory device tree (flash 0x8000, as long as its header says, 32
  KiB at most: to the partition's end, what U-Boot copies; 16 KiB at most
  in rc2), the kernel log, a few system facts (`/proc` and the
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
- Room [V: `make release` with and without DVF9919=1 from a clean
  build, 2026-12-15, with the SPI1 line driver, the lights and the 32 KiB
  tree read]: `base` holds a system image of 3145216 octets at most
  (0x300000 less the stock header). Octets left:

  | model | without DVF9919=1 | with it |
  |---|---|---|
  | HT802 | 3134036 (11180 left) | 3143340 (1876 left) |
  | HT801 | 3134063 (11153 left) | 3143367 (1849 left) |
  | HT813 | 3134059 (11157 left) | 3143363 (1853 left) |

  Two clean builds of these sources gave the same images (same CRC). The
  sources before the SPI1 work, built clean the same day, gave 3144492
  for the HT802 with DVF9919=1, and on the day before 3144020: the
  compressed size moves by some hundreds of octets with no change to the
  image's contents we can name, so a margin under about 1 KiB is not
  safe to count on. The DVF9918 loader is the same 7488 octets as
  v0.18.21's (`cmp` against the payload of its released `ht802core.bin`).

## What would settle the unknowns

1. A UART log of one stock boot of the unit (U-Boot banner, `bdinfo`,
   Linux's first lines: memory, clocks, the SPI and TDM probes).
2. Settled: the device tree in the unit's `factory` partition, read with
   rc2's probe (above, "The board's factory tree").
3. Whether the SLIC answers on SPI1 as driven here (the line driver's
   `stats` and kernel log on the unit: the part's family read on select
   0, "dual-channel SLIC on chip select 0", both ports up).

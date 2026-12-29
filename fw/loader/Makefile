# fw/loader: the small program of ours that the stock boot loader starts from
# the "core" partition, and that finds our system image in "base", checks it
# and starts it (boot.h; DESIGN.md "Release image").
#
#   make test        the decisions, on the host, against the flash model of fw/drv/test,
#                    built for each processor (the DVF9919's with its device tree swap)
#   make test-arm    the same, built for the box and run under qemu
#   make             build/loader.uimage for the box (linked at LD_LINK): the payload of "core"
#   make SOC=dvf9919 DTB=board.dtb
#                    build/dvf9919/loader.uimage: the same for a DVF9919 board
#                    (ht802core.dvf9919.bin), its RAM at 0x40000000, the
#                    board's device tree built in (boot.h, LD_DTB_SWAP;
#                    refs/dvf9919-facts.md)
#   make SOC=dvf9919 HT812=1 DTB=rmii.dtb DTB_RGMII=rgmii.dtb
#                    build/ht812/loader.uimage: the loader of the HT812, with
#                    a tree for each mode of its Ethernet (boot.h, ld_pick_tree)
CC      ?= cc
CFLAGS  ?= -std=c99 -O2 -Wall -Wextra -Werror
CROSS   := $(patsubst %gcc,%,$(wildcard $(CURDIR)/../../toolchain/*/bin/arm-linux-gcc))
QEMU    ?= qemu-arm-static
SOC     ?= dvf9918
DRV     := ../drv
SRC     := boot.c $(DRV)/qspi.c
HDR     := boot.h $(DRV)/qspi.h
# no library, no startup files, nothing the compiler might want to call
BARE    := -std=c99 -Os -Wall -Wextra -Werror -ffreestanding -fno-builtin -nostdlib -nostartfiles \
           -marm -mcpu=arm926ej-s -msoft-float -fno-pic -fno-stack-protector -ffunction-sections -fdata-sections
ifeq ($(SOC),dvf9918)
BUILD   := build
LD_LINK := 0xC9000000
SOC_SRC :=
SOC_DEF :=
else ifeq ($(SOC),dvf9919)
# The DVF9919's stock boot loader (evb99-ht81x-qspi) runs from 0x41000000
# before it moves itself to the top of RAM, reads core to 0x42000000 and
# the factory device tree to 0x43000000. 0x41800000 is clear of all three
# whether or not it has moved; the system image goes to 0x40008000 and
# may grow to 24 MiB below us.
BUILD   := build/dvf9919
LD_LINK := 0x41800000
SOC_SRC := dtb.S
SOC_DEF := -DLD_SOC_DVF9919 -DLD_DTB_FILE='"$(abspath $(DTB))"'
ifneq ($(HT812),)
BUILD   := build/ht812
SOC_DEF += -DV90D_HT812 -DLD_DTB_RGMII_FILE='"$(abspath $(DTB_RGMII))"'
endif
else
$(error SOC=$(SOC): dvf9918 or dvf9919)
endif

.PHONY: all test test-arm release-test clean
all: $(BUILD)/loader.uimage
$(BUILD):
	@mkdir -p $(BUILD)
# the tests, always in build/: the decisions as the DVF9918's loader makes
# them, and the DVF9919's (the same decisions, then the device tree swap)
build/test_boot: test/test_boot.c $(SRC) $(HDR) $(DRV)/test/qspisim.c
	@mkdir -p build
	$(CC) $(CFLAGS) -I../../test -I$(DRV) -I$(DRV)/test -o $@ test/test_boot.c $(SRC) $(DRV)/test/qspisim.c
build/test_boot_dvf9919: test/test_boot.c $(SRC) $(HDR) $(DRV)/test/qspisim.c
	@mkdir -p build
	$(CC) $(CFLAGS) -DLD_SOC_DVF9919 -I../../test -I$(DRV) -I$(DRV)/test -o $@ test/test_boot.c $(SRC) $(DRV)/test/qspisim.c
build/test_boot_ht812: test/test_boot.c $(SRC) $(HDR) $(DRV)/test/qspisim.c
	@mkdir -p build
	$(CC) $(CFLAGS) -DLD_SOC_DVF9919 -DV90D_HT812 -I../../test -I$(DRV) -I$(DRV)/test -o $@ test/test_boot.c $(SRC) $(DRV)/test/qspisim.c
build/arm_test_boot: test/test_boot.c $(SRC) $(HDR) $(DRV)/test/qspisim.c
	@mkdir -p build
	$(CROSS)gcc $(CFLAGS) -static -I../../test -I$(DRV) -I$(DRV)/test -o $@ test/test_boot.c $(SRC) $(DRV)/test/qspisim.c
build/arm_test_boot_dvf9919: test/test_boot.c $(SRC) $(HDR) $(DRV)/test/qspisim.c
	@mkdir -p build
	$(CROSS)gcc $(CFLAGS) -DLD_SOC_DVF9919 -static -I../../test -I$(DRV) -I$(DRV)/test -o $@ test/test_boot.c $(SRC) $(DRV)/test/qspisim.c
test: build/test_boot build/test_boot_dvf9919 build/test_boot_ht812
	@./build/test_boot
	@./build/test_boot_dvf9919
	@./build/test_boot_ht812
test-arm: build/arm_test_boot build/arm_test_boot_dvf9919
	@$(QEMU) ./build/arm_test_boot
	@$(QEMU) ./build/arm_test_boot_dvf9919

$(BUILD)/loader.elf: start.S hw.c $(SOC_SRC) $(SRC) $(HDR) loader.lds $(if $(SOC_SRC),$(DTB)) $(if $(HT812),$(DTB_RGMII)) | $(BUILD)
	@$(if $(SOC_SRC),test -f "$(DTB)" || { echo "loader: SOC=$(SOC) needs DTB=the board's device tree"; exit 1; })
	$(CROSS)gcc $(BARE) $(LD_EXTRA) $(SOC_DEF) -I$(DRV) -Wl,-T,loader.lds -Wl,--defsym=LD_LINK=$(LD_LINK) -Wl,--gc-sections -Wl,--build-id=none -Wl,--no-warn-rwx-segments -static \
	    -o $@ start.S hw.c $(SOC_SRC) $(SRC) -lgcc
$(BUILD)/loader.bin: $(BUILD)/loader.elf
	$(CROSS)objcopy -O binary $< $@
	@# whole cache lines: the stock boot loader copies the image to its load
	@# address and then cleans the data cache over four times its length, but
	@# gives that up without a word unless the range ends on a 32-octet
	@# boundary (HARDWARE.md, "How gsboot starts what is in core")
	@truncate -s %32 $@
	@$(CROSS)nm $< | grep -q ' [Uu] ' && { echo "loader: undefined symbols"; exit 1; } || true
	@ls -l $@
# as `bootm` wants it: a U-Boot image header that names LD_LINK as the place
# to put it and to start it. This is the payload of "core"; the stock
# partition header goes in front when the firmware file is made
# (tools/mkgsfw.py, `make -C .. release`).
$(BUILD)/loader.uimage: $(BUILD)/loader.bin ../tools/mkgsfw.py
	python3 ../tools/mkgsfw.py uimage -o $@ --name v90d-loader --load $(LD_LINK) $<

# the files of a release, as they would stand in flash, through the loader's
# deciding part: make release-test CORE=... BASE=... ZIMAGE=...
# (SOC=dvf9919: DTB=... as well, the tree the board must end up with)
$(BUILD)/test_release: test/test_release.c $(SRC) $(HDR) $(DRV)/test/qspisim.c | $(BUILD)
	$(CC) $(CFLAGS) $(if $(SOC_SRC),-DLD_SOC_DVF9919) $(if $(HT812),-DV90D_HT812) -I../../test -I$(DRV) -I$(DRV)/test -o $@ test/test_release.c $(SRC) $(DRV)/test/qspisim.c
release-test: $(BUILD)/test_release
	@./$(BUILD)/test_release $(CORE) $(BASE) $(ZIMAGE) $(if $(SOC_SRC),$(DTB))
# the loader's decision on a whole flash image in a file (for fw/tools/test_v90nv_boot.py)
build/flash_decide: test/flash_decide.c $(SRC) $(HDR) $(DRV)/test/qspisim.c
	@mkdir -p build
	$(CC) $(CFLAGS) -I$(DRV) -I$(DRV)/test -o $@ test/flash_decide.c $(SRC) $(DRV)/test/qspisim.c
build/flash_decide_dvf9919: test/flash_decide.c $(SRC) $(HDR) $(DRV)/test/qspisim.c
	@mkdir -p build
	$(CC) $(CFLAGS) -DLD_SOC_DVF9919 -I$(DRV) -I$(DRV)/test -o $@ test/flash_decide.c $(SRC) $(DRV)/test/qspisim.c
build/flash_decide_ht812: test/flash_decide.c $(SRC) $(HDR) $(DRV)/test/qspisim.c
	@mkdir -p build
	$(CC) $(CFLAGS) -DLD_SOC_DVF9919 -DV90D_HT812 -I$(DRV) -I$(DRV)/test -o $@ test/flash_decide.c $(SRC) $(DRV)/test/qspisim.c
clean:
	rm -rf build

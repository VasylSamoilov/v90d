# v90d/term - the terminal menu (tscr, tart, guide, tdir, tmenu) and the
# v90d-bbsinfo tool: host tests and ARM cross tests under qemu.

CC      ?= cc
CFLAGS  ?= -std=c99 -O2 -Wall -Wextra -Werror -D_POSIX_C_SOURCE=200809L
BUILD   := build
ARM_CC  ?= $(wildcard $(CURDIR)/../toolchain/*/bin/arm-linux-gcc)
QEMU    ?= qemu-arm-static

INC     := -I. -I../test -I../srv
LIB_SRC := tscr.c tart.c guide.c tdir.c tmenu.c
LIB_HDR := tscr.h tart.h tart_tab.h guide.h tdir.h tmenu.h
TESTS   := test_tscr test_tart test_guide test_tdir test_tmenu

.PHONY: all test test-arm clean tart-table
all: test $(BUILD)/v90d-bbsinfo

$(BUILD):
	@mkdir -p $(BUILD)

# the library is compiled once, into objects that every test links (the ARM
# twins have their own directory)
LIB_OBJ     := $(LIB_SRC:%.c=$(BUILD)/obj/%.o)
LIB_OBJ_ARM := $(LIB_SRC:%.c=$(BUILD)/obj-arm/%.o)
$(BUILD)/obj/%.o: %.c $(LIB_HDR) ../test/test.h
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(INC) -c -o $@ $<
$(BUILD)/obj-arm/%.o: %.c $(LIB_HDR) ../test/test.h
	@mkdir -p $(@D)
	$(ARM_CC) $(CFLAGS) $(INC) -c -o $@ $<
.SECONDARY: $(LIB_OBJ) $(LIB_OBJ_ARM)

$(BUILD)/test_%: test/test_%.c $(LIB_OBJ) $(LIB_HDR) ../test/test.h | $(BUILD)
	$(CC) $(CFLAGS) $(INC) -o $@ $< $(LIB_OBJ) -lm

$(BUILD)/v90d-bbsinfo: bbsinfo.c guide.c guide.h ../srv/bbs.c ../srv/bbs.h | $(BUILD)
	$(CC) $(CFLAGS) $(INC) -o $@ bbsinfo.c guide.c ../srv/bbs.c

test: $(addprefix $(BUILD)/,$(TESTS))
	@fail=0; for t in $(TESTS); do ./$(BUILD)/$$t || fail=1; done; \
	if [ $$fail = 0 ]; then echo "ALL TESTS PASS"; else echo "TESTS FAILED"; exit 1; fi

# the same tests under AddressSanitizer and UndefinedBehaviorSanitizer, in a
# build directory of their own; any report fails the run. Warnings are shown
# but not fatal here: gcc's -fsanitize=undefined hides value ranges from its
# warnings and they report what cannot happen (gcc's manual advises against
# -Werror with sanitizers); the plain build keeps -Werror.
ASAN_FLAGS ?= -fsanitize=address,undefined -fno-omit-frame-pointer -O1 -g -Wno-error
.PHONY: test-asan
test-asan:
	@UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 $(MAKE) BUILD=build-asan CFLAGS="$(CFLAGS) $(ASAN_FLAGS)" test

$(BUILD)/arm_test_%: test/test_%.c $(LIB_OBJ_ARM) $(LIB_HDR) ../test/test.h | $(BUILD)
	$(ARM_CC) $(CFLAGS) $(INC) -static -o $@ $< $(LIB_OBJ_ARM) -lm

test-arm: $(addprefix $(BUILD)/arm_,$(TESTS))
	@fail=0; for t in $(TESTS); do $(QEMU) ./$(BUILD)/arm_$$t || fail=1; done; \
	if [ $$fail = 0 ]; then echo "ALL ARM TESTS PASS"; else echo "ARM TESTS FAILED"; exit 1; fi

# after changing the planet's drawing: make tart-table (test_tart checks it)
tart-table: tools/gen_tart.c tscr.h | $(BUILD)
	$(CC) $(CFLAGS) -o $(BUILD)/gen_tart tools/gen_tart.c -lm
	./$(BUILD)/gen_tart > tart_tab.h

clean:
	rm -rf $(BUILD) build-asan

# The fuzz targets of a sub-project (ppp, cfg, srv), included at the end of
# its Makefile, which sets first:
#   FUZZ_TARGETS     the targets: each NAME is fuzz/NAME.c (one
#                    LLVMFuzzerTestOneInput) with its seeds in fuzz/seeds/NAME/
#   FUZZ_SRC_NAME    the sources it links with
#   FUZZ_INC         -I options (default: $(INC))
#   FUZZ_DEPS        anything to be made first (generated headers)
#   FUZZ_DEP_NAME    files NAME depends on but does not link (an included .c)
#   FUZZ_MAX_NAME    longest input, octets (optional; default 4096)
#
#   make fuzz [FUZZ_SECONDS=60] [FUZZ_TARGETS="..."]
#       each target for FUZZ_SECONDS, with libFuzzer (clang -fsanitize=
#       fuzzer,address,undefined) where its runtime is installed, else with
#       the driver in test/fuzz_main.c (gcc, -fsanitize-coverage=trace-pc,
#       trace-cmp and -fsanitize=address,undefined). The corpus grows in
#       build/fuzz/NAME/corpus; a crash is written beside it.
#   make fuzz-smoke
#       the seeds once each, built plainly with $(CC), then again with
#       -fsanitize=address,undefined: no clang needed, a few seconds.
# Test side only: nothing here goes into the firmware.

FUZZ_SECONDS ?= 60
FUZZ_CLANG   ?= clang
FUZZ_GCC     ?= gcc
FUZZ_ENGINE  ?= auto
FUZZ_INC     ?= $(INC)
FUZZ_B       := $(BUILD)/fuzz
FUZZ_MAIN    := ../test/fuzz_main.c
FUZZ_SAN     := -O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=undefined
FUZZ_COV     := -fsanitize-coverage=trace-pc,trace-cmp -fno-builtin

define FUZZ_RULES
$(FUZZ_B)/plain/$(1): fuzz/$(1).c $(FUZZ_MAIN) $(FUZZ_SRC_$(1)) $(FUZZ_DEP_$(1)) $(FUZZ_DEPS)
	@mkdir -p $$(@D)
	$(CC) $(CFLAGS) $(FUZZ_INC) -o $$@ fuzz/$(1).c $(FUZZ_MAIN) $(FUZZ_SRC_$(1)) $(FUZZ_LIBS)
$(FUZZ_B)/san/$(1): fuzz/$(1).c $(FUZZ_MAIN) $(FUZZ_SRC_$(1)) $(FUZZ_DEP_$(1)) $(FUZZ_DEPS)
	@mkdir -p $$(@D)
	$(FUZZ_GCC) $(CFLAGS) $(FUZZ_SAN) $(FUZZ_INC) -o $$@ fuzz/$(1).c $(FUZZ_MAIN) $(FUZZ_SRC_$(1)) $(FUZZ_LIBS)
$(FUZZ_B)/guided/$(1): fuzz/$(1).c $(FUZZ_B)/guided/fuzz_main.o $(FUZZ_SRC_$(1)) $(FUZZ_DEP_$(1)) $(FUZZ_DEPS)
	$(FUZZ_GCC) $(CFLAGS) $(FUZZ_SAN) $(FUZZ_COV) $(FUZZ_INC) -rdynamic -o $$@ fuzz/$(1).c $(FUZZ_SRC_$(1)) $(FUZZ_B)/guided/fuzz_main.o $(FUZZ_LIBS)
$(FUZZ_B)/lf/$(1): fuzz/$(1).c $(FUZZ_SRC_$(1)) $(FUZZ_DEP_$(1)) $(FUZZ_DEPS)
	@mkdir -p $$(@D)
	$(FUZZ_CLANG) $(CFLAGS) $(FUZZ_SAN) -fsanitize=fuzzer $(FUZZ_INC) -o $$@ fuzz/$(1).c $(FUZZ_SRC_$(1)) $(FUZZ_LIBS)
endef
$(foreach t,$(FUZZ_TARGETS),$(eval $(call FUZZ_RULES,$(t))))

$(FUZZ_B)/guided/fuzz_main.o: $(FUZZ_MAIN)
	@mkdir -p $(@D)
	$(FUZZ_GCC) $(CFLAGS) $(FUZZ_SAN) -DFUZZ_GUIDED -c -o $@ $(FUZZ_MAIN)

.PHONY: fuzz fuzz-smoke fuzz-run-lf fuzz-run-guided
fuzz-smoke: $(addprefix $(FUZZ_B)/plain/,$(FUZZ_TARGETS)) $(addprefix $(FUZZ_B)/san/,$(FUZZ_TARGETS))
	@fail=0; for t in $(FUZZ_TARGETS); do \
	   ./$(FUZZ_B)/plain/$$t fuzz/seeds/$$t || fail=1; \
	   ./$(FUZZ_B)/san/$$t fuzz/seeds/$$t || fail=1; \
	 done; if [ $$fail -eq 0 ]; then echo "FUZZ SEEDS PASS"; else echo "FUZZ SEEDS FAILED"; exit 1; fi

fuzz:
	@if [ "$(FUZZ_ENGINE)" = libfuzzer ] || { [ "$(FUZZ_ENGINE)" = auto ] && \
	    printf 'int LLVMFuzzerTestOneInput(const unsigned char *d, unsigned long n) { (void)d; (void)n; return 0; }\n' | \
	    $(FUZZ_CLANG) -fsanitize=fuzzer,address,undefined -x c - -o /dev/null 2>/dev/null; }; then \
	   $(MAKE) --no-print-directory fuzz-run-lf; \
	 else echo "(no libFuzzer runtime for $(FUZZ_CLANG): the driver of test/fuzz_main.c, built with $(FUZZ_GCC))"; \
	   $(MAKE) --no-print-directory fuzz-run-guided; fi

fuzz-run-lf: $(addprefix $(FUZZ_B)/lf/,$(FUZZ_TARGETS))
	@fail=0; $(foreach t,$(FUZZ_TARGETS),mkdir -p $(FUZZ_B)/$(t)/corpus && \
	   ./$(FUZZ_B)/lf/$(t) -max_total_time=$(FUZZ_SECONDS) -print_final_stats=1 -artifact_prefix=$(FUZZ_B)/$(t)/ \
	     -max_len=$(or $(FUZZ_MAX_$(t)),4096) $(FUZZ_B)/$(t)/corpus fuzz/seeds/$(t) || fail=1;) \
	 if [ $$fail -eq 0 ]; then echo "FUZZ: NO CRASH"; else echo "FUZZ: CRASH (see $(FUZZ_B))"; exit 1; fi

fuzz-run-guided: $(addprefix $(FUZZ_B)/guided/,$(FUZZ_TARGETS))
	@fail=0; $(foreach t,$(FUZZ_TARGETS),mkdir -p $(FUZZ_B)/$(t) && \
	   ./$(FUZZ_B)/guided/$(t) -fuzz $(FUZZ_SECONDS) $(FUZZ_B)/$(t)/corpus fuzz/seeds/$(t) \
	     -max $(or $(FUZZ_MAX_$(t)),4096) || fail=1;) \
	 if [ $$fail -eq 0 ]; then echo "FUZZ: NO CRASH"; else echo "FUZZ: CRASH (see $(FUZZ_B))"; exit 1; fi

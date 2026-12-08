# Native tests of core/controller/link and core/controller/model, plus target cross-compile checks.
#
#   make -C controller/tests/native            # = all: generator check, protocol check, tests, sanitizers, cross, sizes
#   make -C controller/tests/native test       # build and run the tests (clang++ -std=c++20)
#   make -C controller/tests/native asan       # the same with -fsanitize=address,undefined
#   make -C controller/tests/native cross      # every library .cpp with the firmware compiler and flags
#   make -C controller/tests/native sizes      # sizeof of the main objects on the target
#   make -C controller/tests/native test ARGS=pattern   # run only tests whose name contains "pattern"
#   make -C controller/tests/native tpdump     # build/stc-native/tpdump <project folder>: the project reader on a
#                                              # real project (controller/tools/tpdump.cpp)
#
# Variables: GOLDEN (golden frames, default controller/protocol/golden-frames.json), TOOLCHAIN (prefix of the ARM
# compiler, default <repo>/agt/10.3/bin/arm-none-eabi- when present, else arm-none-eabi- on the PATH) or ARMCXX
# (the ARM g++ itself). Without a usable ARM compiler (with newlib-nano) `cross` and `sizes` are skipped.
#
# Outputs go to <repo>/build/stc-native (git-ignored).

ROOT     := $(abspath ../../..)
CTRL     := $(ROOT)/core/controller
HERE     := $(ROOT)/controller/tests/native
BUILD    := $(ROOT)/build/stc-native
PROTOCOL := $(ROOT)/controller/protocol/protocol.json
GOLDEN   ?= $(ROOT)/controller/protocol/golden-frames.json

CXX      ?= clang++
ifneq ($(wildcard $(ROOT)/agt/10.3/bin/arm-none-eabi-g++),)
  TOOLCHAIN ?= $(ROOT)/agt/10.3/bin/arm-none-eabi-
else
  TOOLCHAIN ?= arm-none-eabi-
endif
ARMCXX   ?= $(TOOLCHAIN)g++
# usable = present and with newlib-nano (a bare arm-none-eabi-gcc without the C library is not enough)
HAVE_ARM := $(shell $(ARMCXX) -specs=nano.specs -x c++ -E /dev/null >/dev/null 2>&1 && echo yes)
ARMNM    ?= $(dir $(ARMCXX))arm-none-eabi-nm
PYTHON   ?= python3

LIB_SRC  := $(wildcard $(CTRL)/link/*.cpp) $(wildcard $(CTRL)/model/*.cpp)
TEST_SRC := $(wildcard $(HERE)/*.cpp)
TEST_SRC := $(filter-out $(HERE)/sizes.cpp,$(TEST_SRC))
HDRS     := $(wildcard $(CTRL)/link/*.h) $(wildcard $(CTRL)/model/*.h) $(wildcard $(HERE)/*.h)

WARN     := -Wall -Wextra -Wpedantic -Wshadow -Werror
# the project import reads the stock volume tables (core/AudioEngine/ConstantValues/ampLogarythmicValues.h)
STOCKINC := -I$(ROOT)/core/AudioEngine/ConstantValues
# STC_ASSERTS: StcOut aborts when a message is sent while the send scratch holds a slice for another one
CXXFLAGS := -std=c++20 -g $(WARN) -DSTC_ASSERTS -I$(CTRL) -I$(HERE) -I$(BUILD) $(STOCKINC)
ASANFLAGS := -O1 -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer

ARMFLAGS := -std=gnu++20 -mcpu=cortex-m4 -mfpu=fpv4-sp-d16 -mfloat-abi=hard -mthumb -O2 -fno-rtti \
            -fno-exceptions -ffunction-sections -fdata-sections -Wall -Wextra -specs=nano.specs -I$(CTRL) $(STOCKINC)

.PHONY: all test asan cross sizes gen-check protocol-check golden clean tpdump FORCE

all: gen-check protocol-check test asan cross sizes

gen-check:
	$(PYTHON) $(ROOT)/controller/tools/gen_protocol.py --check

protocol-check:
	$(PYTHON) $(ROOT)/controller/protocol/check_sync.py

$(BUILD):
	mkdir -p $(BUILD) $(BUILD)/arm

$(BUILD)/golden_gen.h: FORCE | $(BUILD)
	$(PYTHON) $(HERE)/golden_to_cpp.py $(GOLDEN) $(PROTOCOL) $@

golden: $(BUILD)/golden_gen.h

$(BUILD)/stc_tests: $(LIB_SRC) $(TEST_SRC) $(HDRS) $(BUILD)/golden_gen.h | $(BUILD)
	$(CXX) $(CXXFLAGS) -O1 $(LIB_SRC) $(TEST_SRC) -o $@

$(BUILD)/stc_tests_asan: $(LIB_SRC) $(TEST_SRC) $(HDRS) $(BUILD)/golden_gen.h | $(BUILD)
	$(CXX) $(CXXFLAGS) $(ASANFLAGS) $(LIB_SRC) $(TEST_SRC) -o $@

# controller/tools/tpdump.cpp: the project reader run on a project folder of this computer
$(BUILD)/tpdump: $(ROOT)/controller/tools/tpdump.cpp $(LIB_SRC) $(HDRS) | $(BUILD)
	$(CXX) $(CXXFLAGS) -O1 $(ROOT)/controller/tools/tpdump.cpp $(LIB_SRC) -o $@

tpdump: $(BUILD)/tpdump

test: $(BUILD)/stc_tests
	$(BUILD)/stc_tests $(ARGS)

asan: $(BUILD)/stc_tests_asan
	ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=print_stacktrace=1 $(BUILD)/stc_tests_asan $(ARGS)

cross: | $(BUILD)
ifneq ($(HAVE_ARM),yes)
	@echo "cross: skipped (no usable $(ARMCXX); set TOOLCHAIN=<path>/arm-none-eabi- to run it)"
else
	@mkdir -p $(BUILD)/arm; set -e; for f in $(LIB_SRC); do \
	  echo "arm-none-eabi-g++ $${f#$(ROOT)/}"; \
	  $(ARMCXX) $(ARMFLAGS) -Werror -c $$f -o $(BUILD)/arm/$$(basename $$f .cpp).o; \
	done; echo "cross: all $(words $(LIB_SRC)) library files compile for the MK66"
endif

sizes: cross
ifneq ($(HAVE_ARM),yes)
	@echo "sizes: skipped (no usable $(ARMCXX))"
else
	@$(ARMCXX) $(ARMFLAGS) -c $(HERE)/sizes.cpp -o $(BUILD)/arm/sizes.o
	@echo "sizeof on the target (bytes):"
	@$(ARMNM) -S -C --radix=d $(BUILD)/arm/sizes.o | awk '/g_sizeof_/ { n = $$4; sub("g_sizeof_", "", n); printf "  %-22s %6d\n", n, $$2 + 0 }'
	@echo "static RAM (.bss/.data) defined by the library objects:"
	@for o in $(BUILD)/arm/*.o; do case $$o in */sizes.o) continue;; esac; \
	  $(ARMNM) -S -C --radix=d $$o | awk '$$3 ~ /^[bBdD]$$/ { print "  " $$0 }'; done; echo "  (end)"
endif

clean:
	rm -rf $(BUILD)

# SPDX-License-Identifier: GPL-3.0-or-later
# HIKARI BIOS - build.
#
# Needs Clang with the MIPS backend, ld.lld, llvm-objcopy and Python 3.
# TOOLCHAIN points at a folder holding them (see README.md); leave it empty
# to use whatever is on PATH.

NAME := hikari-bios
VERSION := 0.10
# ROMVER: version digits (major, minor: 0.10 -> 0010), region (A = USA), console type (C = retail), date.
ROMVER_VERSION := 0010
REGION := A
ROMVER := $(ROMVER_VERSION)$(REGION)C$(shell date +%Y%m%d)

TOOLCHAIN ?= $(HOME)/Sources/toolchains/ps2env/bin
# Full paths, because macOS's make 3.81 ignores a PATH changed in here.
TC := $(if $(TOOLCHAIN),$(TOOLCHAIN)/,)

CC := $(TC)clang
LD := $(TC)ld.lld
OBJCOPY := $(TC)llvm-objcopy
PYTHON := $(TC)python3
BUILD := build

CFLAGS := --target=mipsel-none-elf -mabi=32 -mno-abicalls -fno-pic \
          -ffreestanding -fno-builtin -fno-stack-protector -fno-common -msoft-float \
          -Os -ffunction-sections -fdata-sections -std=gnu11 \
          -Wall -Wextra -Werror -Iinclude -DHB_VERSION='"$(VERSION)"' \
          -mno-check-zero-division
LDFLAGS := -m elf32ltsmip --gc-sections --no-warn-mismatch

# make TRACE=1 logs every EE syscall and IOP RPC call. BOOTELF=path packs another ELF as
# rom0:BOOTELF (default: our own user test program).
ifeq ($(TRACE),1)
CFLAGS += -DHB_TRACE_SYSCALLS -DHB_TRACE_RPC
BUILD := build/trace
endif
# PROBE_SEMA=n (with TRACE=1): print registers and stack of threads entering
# WaitSema(n), to see what a waiting loop polls.
# TRACE_SKIP=n (with TRACE=1): do not log the first n syscalls (to see late ones).
ifeq ($(TRACE_NEW),1)
CFLAGS += -DHB_TRACE_NEW
endif
ifneq ($(TRACE_SKIP),)
CFLAGS += -DHB_TRACE_SKIP=$(TRACE_SKIP)
endif
ifneq ($(PROBE_SEMA),)
CFLAGS += -DHB_PROBE_SEMA=$(PROBE_SEMA)
endif
# BOOTARGV0=text: argv[0] for rom0:BOOTELF (experiments with disc programs).
ifneq ($(BOOTARGV0),)
CFLAGS += -DHB_BOOT_ARGV0='"$(BOOTARGV0)"'
endif
BOOTELF ?= $(BUILD)/usertest.elf
# PROBE_IRX="a.irx b.irx" (local experiments, with BUILD=local/probe): pack
# IOP modules as rom0:PROBE1, PROBE2 ... and load them in that order at the
# end of the IOP self-test, to see what they need.
ifneq ($(PROBE_IRX),)
PROBE_N := $(words $(PROBE_IRX))
CFLAGS += -DHB_PROBE_IRX=$(PROBE_N)
ROM_EXTRA += $(foreach i,$(shell seq 1 $(PROBE_N)),--file PROBE$(i)=$(word $(i),$(PROBE_IRX)))
endif

# Our own user-mode test program, started by the kernel as rom0:BOOTELF.
USERTEST_SRC := tests/ee/usertest/crt0.S tests/ee/usertest/main.c src/common/libc.c
USERTEST_OBJ := $(patsubst %,$(BUILD)/usertest/%.o,$(USERTEST_SRC))
USER_CFLAGS := --target=mipsel-none-elf -mabi=32 -mno-abicalls -fno-pic -march=mips2 \
               -mhard-float -msingle-float -ffreestanding -fno-builtin -Os -std=gnu11 \
               -Wall -Wextra -Werror -Iinclude

RESET_SRC := src/reset/reset.S src/reset/reset_ee.c src/reset/reset_iop.c src/common/romdir.c src/common/libc.c
EE_SRC := src/ee/start.S src/ee/vectors.S src/ee/exception.c src/ee/syscall.c src/ee/thread.c src/ee/intc.c \
          src/ee/tlb.c src/ee/elf.c src/ee/exec.c src/ee/sif.c src/ee/main.c src/ee/sio.c src/ee/gs.c src/ee/font.c \
          src/common/romdir.c src/common/libc.c

IOP_SRC := src/iop/start.S src/iop/vectors.S src/iop/intr.c src/iop/sysmem.c src/iop/thread.c src/iop/printf.c src/iop/sysclib.c src/iop/loadcore.c src/iop/dmacman.c src/iop/exports.c src/iop/selftest.c src/iop/main.c src/iop/sifman.c src/iop/sifcmd.c src/iop/sifrpc.c src/iop/vblank.c src/iop/cdrom.c src/iop/cdvdman.c src/iop/cdvd.c src/iop/ioman.c src/iop/fileio.c src/iop/loadfile.c src/iop/tty.c src/common/romdir.c src/common/libc.c

RESET_OBJ := $(patsubst %,$(BUILD)/reset/%.o,$(RESET_SRC))
IOP_OBJ := $(patsubst %,$(BUILD)/iop/%.o,$(IOP_SRC))
EE_OBJ := $(patsubst %,$(BUILD)/ee/%.o,$(EE_SRC))

.PHONY: all clean check run FORCE
all: $(BUILD)/$(NAME).bin

# RESET runs on both CPUs, so it is built for MIPS-I (the IOP's ISA).
$(BUILD)/reset/%.o: %
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(if $(filter %.c,$<),-G0) -march=mips1 -MMD -MP -c $< -o $@

$(BUILD)/ee/%.o: %
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(if $(filter %.c,$<),-G0) -march=mips2 -MMD -MP -c $< -o $@

# The IOP is an R3000A: MIPS-I.
$(BUILD)/iop/%.o: %
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(if $(filter %.c,$<),-G0) -march=mips1 -MMD -MP -c $< -o $@

$(BUILD)/iopkernel.elf: $(IOP_OBJ) src/iop/iop.ld
	$(LD) $(LDFLAGS) -T src/iop/iop.ld $(IOP_OBJ) -o $@

# Our own test module (rom0:TESTIRX), built like any IOP code, then made an
# IRX by tools/mkirx.py.
TESTIRX_SRC := tests/iop/testirx/imports.S tests/iop/testirx/main.c
TESTIRX_OBJ := $(patsubst %,$(BUILD)/testirx/%.o,$(TESTIRX_SRC))

$(BUILD)/testirx/%.o: %
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(if $(filter %.c,$<),-G0) -march=mips1 -MMD -MP -c $< -o $@

$(BUILD)/testirx.irx: $(TESTIRX_OBJ) tools/mkirx.py
	$(LD) -m elf32ltsmip -r $(TESTIRX_OBJ) -o $(BUILD)/testirx.o
	$(PYTHON) tools/mkirx.py $(BUILD)/testirx.o $@ --name hikari_test --version 0x0101

$(BUILD)/usertest/%.o: %
	@mkdir -p $(@D)
	$(CC) $(USER_CFLAGS) $(if $(filter %.c,$<),-G0) -c $< -o $@

$(BUILD)/usertest.elf: $(USERTEST_OBJ) tests/ee/usertest/user.ld
	$(LD) -m elf32ltsmip --no-warn-mismatch -T tests/ee/usertest/user.ld $(USERTEST_OBJ) -o $@

$(BUILD)/reset.elf: $(RESET_OBJ) src/reset/reset.ld
	$(LD) $(LDFLAGS) -T src/reset/reset.ld $(RESET_OBJ) -o $@

$(BUILD)/eekernel.elf: $(EE_OBJ) src/ee/ee.ld
	$(LD) $(LDFLAGS) -T src/ee/ee.ld $(EE_OBJ) -o $@

$(BUILD)/%.bin: $(BUILD)/%.elf
	$(OBJCOPY) -O binary $< $@

$(BUILD)/$(NAME).bin: $(BUILD)/reset.bin $(BUILD)/eekernel.bin $(BUILD)/iopkernel.bin $(BUILD)/testirx.irx $(BOOTELF) tools/mkrom.py
	$(PYTHON) tools/mkrom.py --out $@ --romver $(ROMVER) \
	  --reset $(BUILD)/reset.bin --file EEKERNEL=$(BUILD)/eekernel.bin \
	  --file IOPKERNEL=$(BUILD)/iopkernel.bin \
	  --file TESTIRX=$(BUILD)/testirx.irx $(ROM_EXTRA) \
	  --file BOOTELF=$(BOOTELF)
	@echo "Built $@ ($(ROMVER))"

check: $(BUILD)/$(NAME).bin
	$(PYTHON) tests/check_rom.py $<

run: $(BUILD)/$(NAME).bin
	tests/run_pcsx2.sh $<

clean:
	rm -rf $(BUILD)

-include $(shell find $(BUILD) -name '*.d' 2>/dev/null)

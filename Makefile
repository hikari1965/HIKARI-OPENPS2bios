# SPDX-License-Identifier: GPL-3.0-or-later
# HIKARI BIOS - build.
#
# Needs Clang with the MIPS backend, ld.lld, llvm-objcopy and Python 3.
# TOOLCHAIN points at a folder holding them (see README.md); leave it empty
# to use whatever is on PATH.

NAME := hikari-bios
VERSION := 0.3
# ROMVER: version digits, region (A = USA), console type (C = retail), date.
ROMVER_VERSION := 0030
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
          -Wall -Wextra -Werror -Iinclude -DHB_VERSION='"$(VERSION)"'
LDFLAGS := -m elf32ltsmip --gc-sections --no-warn-mismatch

RESET_SRC := src/reset/reset.S src/reset/reset_ee.c src/common/romdir.c src/common/libc.c
EE_SRC := src/ee/start.S src/ee/vectors.S src/ee/exception.c src/ee/syscall.c src/ee/thread.c src/ee/intc.c src/ee/main.c src/ee/sio.c src/ee/gs.c src/ee/font.c \
          src/common/romdir.c src/common/libc.c

RESET_OBJ := $(patsubst %,$(BUILD)/reset/%.o,$(RESET_SRC))
EE_OBJ := $(patsubst %,$(BUILD)/ee/%.o,$(EE_SRC))

.PHONY: all clean check run
all: $(BUILD)/$(NAME).bin

# RESET runs on both CPUs, so it is built for MIPS-I (the IOP's ISA).
$(BUILD)/reset/%.o: %
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(if $(filter %.c,$<),-G0) -march=mips1 -MMD -MP -c $< -o $@

$(BUILD)/ee/%.o: %
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(if $(filter %.c,$<),-G0) -march=mips2 -MMD -MP -c $< -o $@

$(BUILD)/reset.elf: $(RESET_OBJ) src/reset/reset.ld
	$(LD) $(LDFLAGS) -T src/reset/reset.ld $(RESET_OBJ) -o $@

$(BUILD)/eekernel.elf: $(EE_OBJ) src/ee/ee.ld
	$(LD) $(LDFLAGS) -T src/ee/ee.ld $(EE_OBJ) -o $@

$(BUILD)/%.bin: $(BUILD)/%.elf
	$(OBJCOPY) -O binary $< $@

$(BUILD)/$(NAME).bin: $(BUILD)/reset.bin $(BUILD)/eekernel.bin tools/mkrom.py
	$(PYTHON) tools/mkrom.py --out $@ --romver $(ROMVER) \
	  --reset $(BUILD)/reset.bin --file EEKERNEL=$(BUILD)/eekernel.bin
	@echo "Built $@ ($(ROMVER))"

check: $(BUILD)/$(NAME).bin
	$(PYTHON) tests/check_rom.py $<

run: $(BUILD)/$(NAME).bin
	tests/run_pcsx2.sh $<

clean:
	rm -rf $(BUILD)

-include $(shell find $(BUILD) -name '*.d' 2>/dev/null)

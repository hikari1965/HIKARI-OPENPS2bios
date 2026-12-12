# SPDX-License-Identifier: MIT
# Homebrew test for the rom0: drivers. Needs the ps2dev toolchain (PS2SDK set).
#   make            -> rom0test.elf (SIO2MAN, PADMAN, MCMAN, MCSERV, LIBSD)
#                      xtest.elf    (XSIO2MAN, XPADMAN, XMCMAN, XMCSERV, LIBSD)
# Boot either ELF in PCSX2 with the OpenPS2BIOS ROM and an empty memory card,
# then read the "ROM0TEST"/"XTEST" lines in the EE console. Expected:
#   every load ret=0, padState=6, mcFormat=0, mcWrite=1024,
#   mcRead=1024 with the text written back.
CC := mips64r5900el-ps2-elf-gcc
CFLAGS := -D_EE -G0 -O2 -Wall -I$(PS2SDK)/ee/include -I$(PS2SDK)/common/include
LDFLAGS := -T$(PS2SDK)/ee/startup/linkfile -L$(PS2SDK)/ee/lib -Wl,-zmax-page-size=128

all: rom0test.elf xtest.elf
rom0test.elf: main.c
	$(CC) $(CFLAGS) $< $(LDFLAGS) -lpad -lmc -lkernel -o $@
xtest.elf: main.c
	$(CC) $(CFLAGS) -DXMODULES $< $(LDFLAGS) -lpadx -lmc -lkernel -o $@
clean:
	rm -f rom0test.elf xtest.elf
.PHONY: all clean

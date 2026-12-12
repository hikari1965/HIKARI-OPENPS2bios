# ROM layout (0.1)

`tools/mkrom.py` builds a 4 MiB image. ROMDIR entries are 16 bytes:
name (10 bytes), EXTINFO size (2), file size (4). Files follow in entry
order, each 16-byte aligned; RESET is first, so ROMDIR starts right after it.

| File | Contents |
|---|---|
| RESET | `src/reset`: reset vector, CPU split by PRId, EE kernel loader. Runs from ROM. |
| ROMDIR | The directory itself |
| EXTINFO | Empty for now |
| ROMVER | `0010AC<date>`: version 00.10, region A (USA), type C (retail), build date |
| EEKERNEL | `src/ee`, flat binary loaded to 0x80001000 |

Memory use on the EE: kernel at 0x80001000, its stack below 0x80080000.
The packer refuses a RESET that contains a 16-byte-aligned "RESET" string,
because PCSX2 finds ROMDIR by scanning for the first one.

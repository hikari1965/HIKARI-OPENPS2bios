# HIKARI BIOS 0.7

The IOP now offers services: RPC servers, CD/DVD start-up and module loading
requests. Silent Hill 2 gets through its IOP reboot and asks for every one of
its IOP modules.

- **SIF RPC** on the IOP: a table of built-in servers; RPC_BIND and RPC_CALL
  answered with RPC_END (send data in, result data back to the EE). An
  unknown server id answers "server 0", so the game retries as on a real
  IOP before the module that owns the server has started.
- **CD/DVD servers**: start-up (0x80000592), disk ready (0x8000059A/C),
  S-commands (0x80000593: sceCdMmode). File search (0x80000597) and
  N-commands (0x80000595, sector reads) are registered and log what is asked.
- **LOADFILE server** (0x80000006): module load requests are recorded and
  reported as loaded. **Modules are not actually loaded yet** (IRX loader:
  next phase). Its version call answers "2420": Silent Hill 2 refuses to
  load modules with the open SDK's "3100" or with no answer.
- **IOP reboot request** (RESET_CMD): soft reboot. The requested image
  (e.g. the game's IOPRP242.IMG) is logged but not loaded yet.
- EE: SifStopDma.

It still cannot play a game: the game's IOP modules (controller, memory
card, sound) must really run on the IOP first.

Verified 2026-12-12 in PCSX2 2.8.2 (headless, Null renderer): kernel
self-test passed, USERTEST: PASS (new: RPC bind, bind to an unknown server,
RPC call round trip). Silent Hill 2 (local trace, own disc): IOP reboot,
CD/DVD start-up, 9 module loads in retail order, search for
\IOP\SOUND\SOUND.DAT, then waits for the sound driver's server 0x80000701.

SHA-256 hikari-bios-0.7.bin:
5b0950919ee8d434f42f3d0958ce200339480f860909932ff9b80b2a338bc867

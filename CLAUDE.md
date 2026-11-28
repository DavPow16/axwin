# axwin: notes for working on this repository

Intel Wi-Fi driver for Windows XP/Vista/7 (32- and 64-bit): the unmodified
Linux iwlwifi + mac80211/cfg80211 stack on a Linux kernel API shim (lkpi),
under an NDIS 5.1 miniport. README.md has the overview and design.

## Build and test

```sh
make ndis            # out/ndis/axwin.sys (x86)
make ndis-x64        # out-x64/ndis/axwin.sys (x64)
make check FW_DIR=<dir with iwlwifi-ty-a0-gf-a0-89.ucode, -7260-17, -6000g2a-6>
make package FWSRC=<linux-firmware>/intel/iwlwifi FWVER=<yyyymmdd>
```

Toolchain (Ubuntu): gcc-mingw-w64-i686, gcc-mingw-w64-x86-64-win32,
gcc-multilib, python3-pefile, zstd, osslsigncode. Firmware tree: the
`linux-firmware-intel-wireless` .deb from archive.ubuntu.com
(pool/main/l/linux-firmware-intel-wireless/), extracted with dpkg-deb -x.

`make check` takes several minutes; run it before committing changes to
lkpi/, kernel/ndis/wlan.c or the build. It must end with every test
PASS. "32 allocation(s) not freed" on the 6205 probe is known upstream
iwldvm behaviour. Every link runs tools/pecheck.py: a .sys that imports
something the target Windows lacks fails the build.

## Rules

- `upstream/` is copied verbatim from Linux (scripts/import-upstream.sh);
  never edit it. Fix things in lkpi/ (shim headers take priority) or glue.
- Two compilation worlds: Linux-side code (lkpi/src/linux, upstream,
  kernel/ndis/wlan.c, lkpi/glue) never includes Windows headers;
  Windows-side code (lkpi/src/os, kernel/ndis/miniport.c) never includes
  Linux headers. They meet only in lkpi/include/lkpi/os.h and
  kernel/ndis/axw.h, which must use fixed-size types and no `long`
  (on x64 the Linux side has a 64-bit long via tools/lp64.py, Windows a
  32-bit one).
- Linux-side compile recipes use `$(call lkpi_cc,...)` (build/lkpi.mk) so
  the x64 rewrite applies.
- New NDIS behaviour gets a host test in lkpi/test/ndistest_main.c
  (mac80211_hwsim + the mini-AP in lkpi/test/hwsim_ap.c) where possible.
- Adapter settings: INF Ndi\params entry + axn_read_config (miniport.c)
  + struct axw_config (axw.h) + wlan.c; README.txt.in lists them.

## Hardware testing

The maintainer tests on real machines (XP 32-bit with AX210 and 7260;
Vista/7 64-bit available) and sends DebugView logs, screenshots or
minidumps. Map addresses in a crash to code with the linker map
(out/ndis/axwin.map; keep the map of every build handed out). Most
problems so far were found that way: NDIS calling conventions
(deserialized miniports must use the miniport-block macros), NDIS
resource handling, regulatory/band quirks, a card that resets itself
under load (7260 on a passive adapter: fixed by lower transmit power).

## Status and next steps

- XP 32-bit: working and tested (scan, WPA2, 80 MHz, settings,
  standby/hibernate, card recovery). Roaming: host-tested only.
- XP x64 SP2: working and tested (AX210, i7-6700): installs, boots with
  the driver loaded, wireless networks detected. Same behaviour as x86 so
  far; association/long runs have had no problems reported. Vista/7 x64
  (test-signed, tools/sign-test.sh, SHA-1 for Vista): **not yet tested**.
  At start the driver logs "miniport block: context ok, ...";
  NDIS_MINIPORT_BLOCK offsets on x64 come from mingw's header and are only
  checked at run time.
- First x64 bugs, both x86-only assumptions in lkpi/include: NT object
  storage (KTIMER/KDPC/KEVENT) sized for 32-bit, and `mb()` using %esp.
  Guards: build/abi-check.mk rejects literal-sized NT object arrays (use
  LKPI_OS_*_SIZE), and tools/pecheck.py fails an x64 link that has memory
  operands through 32-bit registers. Other `__asm__` and fixed-size
  buffers are worth a look when touching lkpi/.
- Next: NDIS 6 Native Wi-Fi miniport (OID_DOT11_*, 802.11 frames) for
  Vista and later; required for Windows 8/10/11. It can reuse wlan.c
  through axw.h.
- Not planned: iwldvm (1000-6000 series), iwlmld (Wi-Fi 7).

# axwin — Intel Wi-Fi (iwlwifi) for 32-bit Windows XP and later

An open-source (GPL-2.0) Windows driver for Intel wireless cards, built by
running the **unmodified Linux `iwlwifi` driver** and the Linux 802.11 stack
(mac80211, cfg80211, nl80211) on top of a Linux kernel API shim, the same approach FreeBSD takes with LinuxKPI. The first target
is the AX210 on 32-bit Windows XP. Every card the `iwlwifi` MVM op mode
supports (7260 → AX211) comes along with it.

## Layout

```
upstream/              Pinned Linux sources, copied verbatim (never edited)
  iwlwifi/             drivers/net/wireless/intel/iwlwifi
  net/                 net/wireless (cfg80211, nl80211), net/mac80211
  lib/                 nlattr, rhashtable, rbtree, crypto library (AES/CCM/GCM…)
  include/             802.11 headers + pure-macro kernel headers
  VERSION              kernel version and commit
lkpi/include/linux/…   Linux API shim headers (take priority over upstream/include)
lkpi/include/lkpi/os.h The boundary: NT primitives the Linux side may call
lkpi/src/os/           NT implementation of os.h (ntddk.h, no Linux headers)
lkpi/src/linux/        Shim runtime written as Linux-side C
lkpi/test/             Host (32-bit Linux) unit tests + fake-device probe test
kernel/hello/          Toolchain smoke-test driver
kernel/bringup/        axbringup.sys: WDM bring-up driver + "alive" test op mode
kernel/axwin/          axwin.sys: full stack + scantest (nl80211 scan test front end)
build/                 Build rules (kdriver.mk = Windows side, lkpi.mk = Linux side)
tools/pecheck.py       Verifies a .sys only imports what the target Windows exports
tools/winapi/          Export lists (ReactOS .spec files, NT 5.x ABI)
scripts/import-upstream.sh   Refresh upstream/ from a kernel tree
```

## Building and testing

Needs `gcc-mingw-w64-i686`, `binutils-mingw-w64-i686`, `python3` + `pefile`,
and for the tests a 32-bit host compiler (`gcc-multilib`).

```sh
make                       # out/hello/axhello.sys, out/bringup/axbringup.sys
make -C kernel/axwin       # out/axwin/axwin.sys (full stack)
make check FW_DIR=<dir>    # + ABI check, unit tests, fake-device probe test
```

`FW_DIR` must contain `iwlwifi-ty-a0-gf-a0-89.ucode` from linux-firmware.

### What the tests cover

* **`selftest`** (168 checks, under UBSan): GNU `printf` formats and the
  `%p` extensions, string/`kstrto*` helpers, sort/bsearch/bitmaps,
  kmalloc/pages/per-CPU/kmem_cache, devres, sk_buff (clone + copy-on-write,
  paged data, pull/trim/linearize), checksums, DMA pool boundaries,
  scatterlists, and concurrency (mutex contention across worker threads,
  wait timeouts, ordered workqueues, completions, delayed work
  cancel/run, timers, hrtimers, tasklets, RCU callbacks).
* **`probe`**, run as an AX210, a 7260 and a 6205: a fake card (config space in an array, registers in memory
  plus a tiny register model). The real iwlwifi probe binds it, loads and
  parses the real firmware file, starts the alive test op mode, powers up
  the device, builds the context info and DMA images, waits for ALIVE
  (which a fake cannot send), powers down and is removed. It checks the
  interrupt is released and that **every allocation is freed**. On the
  7260 and 6205 the firmware upload itself needs real DMA, so those runs
  stop at "Failed to load firmware chunk". The 6205 run also shows 32
  command buffers left over on unbind. That is upstream iwlwifi
  behaviour: `iwl_trans_op_mode_leave()` clears `conf.cmd_queue` (4 on
  DVM) before the TX queues are freed.

The host model runs each thread as its own "CPU", and any sleep at
`DISPATCH_LEVEL` aborts. That is how the test caught an atomic-section
imbalance (`local_bh_disable()` + `spin_lock()` released with
`spin_unlock_bh()`) that would have hung the real driver.

## Trying it on hardware (XP, 32-bit)

The INF covers the AX210, AX200, 7260 and 6205. The 6205 is a DVM-era
card: its device table is built, and the alive test registers as the DVM
op mode too, but the real `dvm/` op mode is not ported.

1. Build, then copy `out/bringup/axbringup.sys`,
   `kernel/bringup/axbringup.inf` and your card's firmware into one
   folder. The INF header lists the file names.
2. In Device Manager, update the card's driver. Choose "Don't search, I
   will choose the driver to install" → *Have Disk*, so Windows doesn't
   keep Intel's own driver. XP warns
   that the driver is unsigned. Vista/7 x86 accept it. Windows 8/10 x86
   need test signing.
3. Run DebugView with *Capture Kernel* enabled and watch for
   `axwin: firmware ALIVE: status 0xcafe (OK)` or the error that replaces
   it.

The bring-up driver does nothing else: there is no network interface yet.

## Design decisions

* **Compiler: mingw-w64 GCC, not the WDK.** Current kernel code needs GNU C
  (`__cleanup__`, statement expressions, `typeof`, case ranges, `_Generic`,
  C99 designated initializers). WDK 7.1, the last kit that targets XP,
  ships a C89 compiler. ReactOS builds its XP-compatible drivers the same
  way.
* **Two compilation worlds.** Linux-side code is built with
  `-mno-ms-bitfields -nostdinc -fno-strict-overflow` and never sees a
  Windows header. Windows-side code includes `ntddk.h` and never sees a
  Linux header. They meet only through `lkpi/os.h` (plain C types).
  `lkpi/src/abi-check.c` verifies the opaque storage sizes.
* **Thin OS layer.** About 40 NT primitives (pool, contiguous memory,
  IRQL, events, threads, DPCs, timers, files, debug output). Everything
  Linux-shaped (workqueues, wait queues, mutexes, RCU, skbuffs, DMA
  mapping, PCI core) is ordinary Linux-side C, which is why it can be
  unit tested on a Linux host.
* **Import checking.** `tools/pecheck.py` runs on every link. It rejects
  user-mode imports and any kernel export that XP lacks, and sets the PE
  checksum. `axbringup.sys` imports 54 functions, all present on XP. The
  export lists come from ReactOS (NT 5.2 ABI), so the final word is still
  a test on real XP.
* **Execution model.** No Linux code runs above `DISPATCH_LEVEL`, except
  the Linux "hard" IRQ handler, which the ISR calls directly. For iwlwifi
  that handler is a single MMIO write.
  * Threaded IRQ handlers run on a dedicated PASSIVE_LEVEL thread, woken
    by a DPC.
  * Timers, tasklets and NAPI polling run in DPCs, like softirqs.
  * Work items run on per-workqueue system threads.
* **One atomic-section counter.** Spinlocks (`_bh`/`_irq` variants
  included), `preempt_disable`, `local_bh_disable` and RCU read sections
  all go through a per-CPU nesting count. The first entry raises to
  `DISPATCH_LEVEL` and the last exit restores the IRQL, so unlock order
  does not matter. RCU grace periods = a DPC has run on every CPU.
* **Sleeping primitives** (mutex, wait queues, completions) share one
  mechanism: a waiter list plus an on-stack `KEVENT`. Static initializers
  such as `DEFINE_MUTEX` work without constructor code. Mutexes hand off
  in FIFO order.
* **Initcalls.** `module_init` pointers go into `.rdata$lkpi_ini_m`, which
  the PE linker sorts between markers in `_a` and `_z`.

## Status

| Step | State |
|---|---|
| Toolchain, XP import checker, smoke-test `.sys` | done |
| Shim headers; iwlwifi core + PCIe + MVM configs + `fw/` (38 files) build with 0 warnings | done |
| Shim runtime: all 133 symbols iwlwifi needs; links with no undefined symbols | done |
| Host unit tests + fake-device probe test (no leaks) | done |
| `axbringup.sys` (WDM) + alive test op mode | firmware ALIVE on 7260 and AX210 (XP) |
| cfg80211 / nl80211 / mac80211 / `mvm/` build unmodified; full driver links (54 XP imports) | done |
| genetlink without sockets (`lkpi/genl.h`): the front end's control path | done, host-tested |
| `axwin.sys` + scantest: bring up wlan0, scan via nl80211 | **testing on hardware** |
| Host test of the whole stack (stackprobe; INIT firmware times out on the fake device) | done |
| iwldvm op mode (6000-series and older) | later |
| NDIS 5.1 layer (XP) | later |
| NDIS 6 Native Wi-Fi layer (Vista–10) | later |

## Known limitations

* **Shared INTx lines.** iwlwifi's hard handler claims every interrupt, so
  on a shared line the other device's ISR never runs. This needs an "is it
  ours" check (read `CSR_INT`) in the front end.
* **No MSI/MSI-X.** XP has none. On Vista+ MSI could be enabled later.
* **DMA bypasses the NT DMA adapter.** Physical addresses come from
  `MmGetPhysicalAddress`, and buffers that are not physically contiguous
  or are above the device mask are bounced. This is fine on x86 without
  an IOMMU, but Driver Verifier's DMA checks would object.
* **No extended config space on XP**, so `pci_find_ext_capability()`
  finds nothing there.
* `pci_reset_function()` and device removal requests are not supported.
  Firmware-crash recovery that needs them logs a message instead.
* `DEFINE_PER_CPU` is a plain global for now.
* DMI, ACPI, UEFI and debugfs are stubs. Platform SAR and regulatory
  tables are ignored, which may keep 6 GHz disabled.
* `get_random_bytes()` is xoshiro mixed with the TSC: fine for the stack's
  own needs (scan MAC randomization, sequence numbers), **not** for key
  exchange. The supplicant must use a real CSPRNG.
* Software crypto (`ccm(aes)`, `gcm(aes)`, `ctr(aes)`) maps onto the
  kernel's generic C crypto library; hardware does CCMP/GCMP normally.
* Wireless extensions, debugfs, LEDs, thermal zones, PTP and WoWLAN are not
  built.
* **Firmware version.** Linux 7.4 accepts exactly API 89 for the AX210
  (`iwlwifi-ty-a0-gf-a0-89.ucode`). Updating `upstream/` will move this
  requirement.

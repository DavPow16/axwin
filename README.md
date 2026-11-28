# axwin — Intel Wi-Fi (iwlwifi) for Windows XP, Vista and 7

An open-source (GPL-2.0) Windows driver for Intel wireless cards, built by
running the **unmodified Linux `iwlwifi` driver** and the Linux 802.11 stack
(mac80211, cfg80211, nl80211) on top of a Linux kernel API shim, the same
approach FreeBSD takes with LinuxKPI. Windows sees an NDIS 5.1 wireless
adapter; its own wireless client lists and joins networks.

Tested on hardware: **AX210 and Wireless-AC 7260 on Windows XP 32-bit**:
WPA2-PSK, 2.4/5 GHz up to 80 MHz (354 Mb/s down), standby and hibernate,
recovery from a card that resets itself. **Windows XP x64** (AX210)
works the same way. The Vista/7 64-bit build is not yet tested on hardware.

## Supported cards

Everything iwlwifi drives with its MVM op mode: Wireless-AC 3160, 3165,
3168, 7260, 7265, 8260, 8265/8275, 9260/9162, 9560/9461/9462, Wi-Fi 6
AX200, AX201, Wi-Fi 6E AX210, AX211 (38 PCI IDs, all in the INF). Not:
the 1000–6000 series (iwldvm, not ported) and Wi-Fi 7 BE200 and newer
(iwlmld).

## Features

* WPA/WPA2 personal and enterprise, WEP, open (the Windows client does the
  key exchange; mac80211/firmware do the crypto)
* Roaming between APs of the same network, band preference
* Advanced-tab settings: channel width per band, bands, 802.11 mode,
  transmit power, power save, aggregation, Bluetooth coexistence, roaming
  aggressiveness, PCIe link power saving, network address
* Standby/hibernate (NDIS power OIDs), recovery from a card that drops
  off the bus (PCI config restored, driver re-probed)

## Layout

```
upstream/              Pinned Linux sources, copied verbatim (never edited)
  iwlwifi/             drivers/net/wireless/intel/iwlwifi
  net/                 net/wireless (cfg80211, nl80211), net/mac80211
  hwsim/               mac80211_hwsim (host tests only)
  lib/                 nlattr, rhashtable, rbtree, crypto library (AES/CCM/GCM…)
  include/             802.11 headers + pure-macro kernel headers
  VERSION              kernel version and commit
lkpi/include/linux/…   Linux API shim headers (take priority over upstream/include)
lkpi/include/lkpi/os.h The boundary: NT primitives the Linux side may call
lkpi/src/os/           NT implementation of os.h (ntddk.h, no Linux headers)
lkpi/src/linux/        Shim runtime written as Linux-side C (incl. genetlink without sockets)
lkpi/glue/             iwlwifi-specific glue (shared-INTx check, module parameters)
lkpi/test/             Host (32-bit Linux) tests: unit, fake-device probe, hwsim
kernel/ndis/           axwin.sys: NDIS 5.1 miniport (miniport.c) + station logic (wlan.c)
kernel/scantest/       axscan.sys: nl80211 scan test front end
kernel/hello/          Toolchain smoke-test driver
kernel/bringup/        axbringup.sys: WDM bring-up driver + "alive" test op mode
build/                 Build rules (kdriver.mk = Windows side, lkpi.mk = Linux side)
tools/                 pecheck.py (imports vs. target Windows; x64 code sanity), lp64.py (x64),
                       select-firmware.py, package-ndis.sh, sign-test.sh
scripts/import-upstream.sh   Refresh upstream/ from a kernel tree
```

## Building

Needs `gcc-mingw-w64-i686` (and `gcc-mingw-w64-x86-64` for 64-bit),
`python3` + `pefile`, `zstd`, `osslsigncode`, and for the tests a 32-bit
host compiler (`gcc-multilib`).

```sh
make ndis                  # out/ndis/axwin.sys      (x86, XP and later)
make ndis-x64              # out-x64/ndis/axwin.sys  (x64, XP x64 and later)
make check                 # ABI check + host tests (FW_DIR: see below)
make package FWSRC=<linux-firmware>/intel/iwlwifi FWVER=<date>
                           # axwin-ndis.zip: both drivers (x64 test-signed),
                           # INF, firmware of every supported card, README
```

`tools/sign-test.sh` creates a test-signing certificate once, in
`~/.axwin-testcert` (outside the tree). 64-bit Vista/7 load the driver in
test mode (`bcdedit /set testsigning on`); a Microsoft signature is needed
otherwise.

## Tests

`make check` runs, on a 32-bit Linux host under UBSan:

* **`selftest`**: shim primitives (printf formats, strings, bitmaps,
  allocators, sk_buff, DMA pools, scatterlists, mutexes, workqueues,
  timers, RCU...).
* **`probe` / `stackprobe`**: a fake AX210/7260/6205 in memory; the real
  iwlwifi probe binds it, loads the real firmware file and tears down
  with every allocation freed. `stackprobe` also simulates a card reset
  (recovery) and a standby cycle.
* **`hwsimtest` / `ndistest`**: `mac80211_hwsim` with an AP built on
  nl80211 (`lkpi/test/hwsim_ap.c`); `ndistest` drives `wlan.c` through
  the same interface the NDIS miniport uses: scan, connect, data both
  ways, CCMP/TKIP, channel width limits, settings, retry on a silent AP,
  interface loss and reconnect, roaming between two APs.

`FW_DIR` must hold the linux-firmware files the probe tests load
(`iwlwifi-ty-a0-gf-a0-89.ucode`, `iwlwifi-7260-17.ucode`,
`iwlwifi-6000g2a-6.ucode`).

## Installing

From the package: Device Manager → the card → Update Driver → "Don't
search, I will choose" → *Have Disk* → `axwin.inf`. Debug output:
Sysinternals DebugView, *Capture Kernel*. `README.txt` in the package has
the details, settings and log lines. `tools/axwin-cleanup.cmd` removes
earlier test drivers.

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
  checksum. `axwin.sys` imports 72 functions (x86) / 66 (x64), all present on XP / XP x64. The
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
* **Initcalls.** `module_init` pointers go into `.rdata$lkpi_ini_<level>`
  (crypto library, cfg80211, mac80211, iwlwifi, op modes, front end), which
  the PE linker sorts between markers.
* **64-bit.** Linux code assumes `long` is pointer-sized; mingw's x64
  `long` is 32 bits. For `ARCH=x64` each Linux-side unit is preprocessed,
  rewritten by `tools/lp64.py` (`long` → `long long`, `UL` → `ULL`,
  `__builtin_*l` → `*ll`) and then compiled, so the whole Linux side sees
  a 64-bit `long`. `lkpi/os.h` uses no `long`.

## Status

| Step | State |
|---|---|
| Toolchain, import checker, shim, host tests | done |
| iwlwifi + MVM, mac80211, cfg80211, nl80211 build unmodified | done |
| NDIS 5.1 miniport, XP 32-bit: scan, connect, WPA2, data | done, tested (AX210, 7260) |
| Settings, roaming, standby/hibernate, card recovery | done (roaming host-tested only) |
| Firmware packaging for all supported cards | done |
| 64-bit build, test-signed | XP x64: done, tested (AX210). Vista/7 x64: built, **not yet tested** |
| NDIS 6 Native Wi-Fi miniport (Vista and later, needed for 8/10/11) | next |
| iwldvm op mode (6000 series and older) | not planned (Intel XP drivers exist) |

## Known limitations

* **No MSI/MSI-X**: XP has none; line interrupts only (shared lines are
  handled: `lkpi/glue/iwlwifi-intx.c`).
* **DMA bypasses the NT DMA adapter.** Physical addresses come from
  `MmGetPhysicalAddress`; buffers that are not physically contiguous or
  are above the device mask are bounced. Fine on x86/x64 without an IOMMU.
* **No extended config space on XP**, so `pci_find_ext_capability()`
  finds nothing there.
* DMI, ACPI, UEFI and debugfs are stubs. Platform SAR and regulatory
  tables are ignored, which keeps 6 GHz off.
* `get_random_bytes()` is xoshiro mixed with the TSC: fine for the stack's
  own needs, **not** for key exchange (the Windows client does that).
* No ad hoc networks, no Wake on LAN, no 6 GHz (XP's client cannot do WPA3).
* **Firmware API.** Each upstream update can move the firmware API range;
  `tools/select-firmware.py` holds this tree's ranges.

## Licence

GPL-2.0 (`COPYING`), like the Linux code it contains (iwlwifi itself is
dual GPL-2.0/BSD). `lkpi/test/fw/regulatory.db` is from wireless-regdb
(ISC, see `lkpi/test/fw/LICENSE.wireless-regdb`). Firmware is not in the
repository; the package carries Intel's firmware licence.

# axwin — Intel Wi-Fi (iwlwifi) for 32-bit Windows XP and later

An open-source (GPL-2.0) Windows driver for Intel wireless cards, built by
running the **unmodified Linux `iwlwifi` driver** on top of a Linux kernel
API shim, the same approach FreeBSD takes with LinuxKPI. The first target
is the AX210 on 32-bit Windows XP. Every card the `iwlwifi` MVM op mode
supports (7260 → AX211) comes along with it.

## Layout

```
upstream/          Pinned Linux sources, copied verbatim (never edited)
  iwlwifi/         drivers/net/wireless/intel/iwlwifi
  include/         802.11 headers + pure-macro kernel headers
  VERSION          kernel version and commit
lkpi/include/      Linux API shim headers (take priority over upstream/include)
lkpi/src/          Shim runtime (in progress)
kernel/hello/      Toolchain smoke-test driver
build/             Build rules (kdriver.mk = Windows side, lkpi.mk = Linux side)
tools/pecheck.py   Verifies a .sys only imports what the target Windows exports
tools/winapi/      Export lists (ReactOS .spec files, NT 5.x ABI)
scripts/import-upstream.sh   Refresh upstream/ from a kernel tree
```

## Building

Needs `gcc-mingw-w64-i686`, `binutils-mingw-w64-i686`, `python3` and `pefile`.

```sh
make            # hello driver + libiwlwifi.a
make check      # + NT object size check for the shim's opaque storage
```

## Design decisions

* **Compiler: mingw-w64 GCC, not the WDK.** Current kernel code needs GNU C
  (`__cleanup__`, statement expressions, `typeof`, case ranges, `_Generic`,
  C99 designated initializers). WDK 7.1, the last kit that targets XP,
  ships a C89 compiler. ReactOS builds its XP-compatible drivers the
  same way.
* **Two compilation worlds.** Linux-side code (`upstream/`, shim headers)
  is built with `-mno-ms-bitfields -nostdinc` and never sees a Windows
  header. Windows-side shim code includes `ntddk.h`/`ndis.h` and never
  sees a Linux header. They meet through `lkpi_*` functions and opaque
  storage whose sizes `lkpi/src/abi-check.c` verifies.
* **Import checking.** `tools/pecheck.py` runs on every link. It rejects
  user-mode imports and any kernel export that XP lacks, and sets the PE
  checksum. The export lists come from ReactOS (NT 5.2 ABI), so the final
  word is still a test on real XP.
* **Execution model.** No Linux code runs above `DISPATCH_LEVEL`.
  * The real ISR only acknowledges and masks the interrupt.
  * Linux "hard" IRQ handlers run in a DPC.
  * Threaded handlers and work items run on system worker threads.
  * Spinlocks, `preempt_disable`, `local_bh_disable` and RCU read
    sections all raise to `DISPATCH_LEVEL`. RCU grace periods are
    detected with a DPC on every CPU.
* **Sleeping primitives** (mutex, wait queues, completions) share one
  mechanism: a waiter list plus an on-stack `KEVENT`. Static initializers
  such as `DEFINE_MUTEX` therefore work without any constructor code.
* **Interrupts on XP:** XP has no MSI or MSI-X, so `iwlwifi` gets a single
  INTx vector there.

## Status

| Step | State |
|---|---|
| Toolchain, XP import checker, smoke-test `.sys` | done |
| Shim headers; `iwlwifi` core + PCIe + MVM configs + `fw/` compile cleanly (38 files, 0 warnings) | done |
| Shim runtime (133 symbols, listed below) | next |
| cfg80211 / mac80211 port (station mode only) | later |
| `mvm/` op mode | later |
| NDIS 5.1 layer (XP) | later |
| NDIS 6 Native Wi-Fi layer (Vista–10) | later |

### Runtime work list (undefined symbols in `libiwlwifi.a`)

* **Locks / waits / atomic sections:** `lkpi_spin_*`, `mutex_*`, `lkpi_wait*`, `lkpi_atomic_enter/exit`, `complete`, `wait_for_completion`
* **Time:** `jiffies`, `lkpi_ktime_get_ns`, `lkpi_udelay`, `msleep`, timers
* **Memory:** `lkpi_kmalloc`, `kfree`, `krealloc`, `ksize`, `kmem_cache_*`, `alloc_pages`, per-CPU
* **Workqueues:** `alloc_workqueue`, `queue_(delayed_)work`, `cancel_*_sync`, `system_*wq`
* **PCI + IRQ:** config space, BAR mapping, `pcim_*`, MSI (fails on XP), `devm_request_threaded_irq`, reset/rescan
* **DMA:** coherent allocation, single/sg mapping, `dma_pool_*`
* **NAPI:** `netif_napi_add_weight`, schedule/complete, dummy netdev
* **Firmware:** `request_firmware(_nowait)`, `release_firmware`, `dev_coredumpsg`
* **Library:** `vsnprintf` family (GNU formats plus `%p` extensions), `printk`, `bsearch`, bit search, scatterlist helpers
* **From cfg80211:** `ieee80211_hdrlen`, `ieee80211_channel_to_freq_khz`, `reg_query_regdb_wmm`

## Known shortcuts to revisit

* Spinlocks keep their saved IRQL inside the lock, so unlocking out of
  LIFO order lowers IRQL too early.
* `DEFINE_PER_CPU` is a plain global for now.
* DMI, ACPI, UEFI and debugfs are stubs. Platform-specific SAR and
  regulatory tables are therefore ignored, which may keep 6 GHz disabled.

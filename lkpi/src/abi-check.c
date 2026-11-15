/*
 * Compile-time check that the opaque storage reserved in Linux-side
 * shim headers (via lkpi/os.h sizes) fits the NT objects kept in it.
 * Built with Windows headers (kdriver.mk); produces no code.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <ntddk.h>
#include <lkpi/os.h>

struct lkpi_os_dpc { KDPC dpc; lkpi_os_cb fn; void *ctx; };

_Static_assert(sizeof(KEVENT) <= LKPI_OS_KEVENT_SIZE, "KEVENT storage");
_Static_assert(sizeof(KTIMER) <= LKPI_OS_KTIMER_SIZE, "KTIMER storage");
_Static_assert(sizeof(struct lkpi_os_dpc) <= LKPI_OS_KDPC_SIZE, "KDPC storage");
_Static_assert(__alignof__(KTIMER) <= 8 && __alignof__(KDPC) <= 8, "alignment");
_Static_assert(sizeof(KSPIN_LOCK) == sizeof(void *), "spinlock word (a Linux-side long)");

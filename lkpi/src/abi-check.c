/*
 * Compile-time check that the opaque storage reserved in Linux-side
 * shim headers matches the NT objects the Windows side keeps in it.
 * Built with Windows headers (kdriver.mk), produces no code.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <ntddk.h>

/* sizes reserved in lkpi/include: wait.h, timer.h, hrtimer.h, interrupt.h, spinlock.h */
#define LKPI_KEVENT_BYTES	16
#define LKPI_KTIMER_BYTES	40
#define LKPI_KDPC_BYTES		32
#define LKPI_KSPIN_LOCK_BYTES	4

_Static_assert(sizeof(KEVENT) <= LKPI_KEVENT_BYTES, "lkpi_waiter.kevent too small");
_Static_assert(sizeof(KTIMER) <= LKPI_KTIMER_BYTES, "timer_list.ktimer too small");
_Static_assert(sizeof(KDPC) <= LKPI_KDPC_BYTES, "timer_list.kdpc too small");
_Static_assert(sizeof(KSPIN_LOCK) == LKPI_KSPIN_LOCK_BYTES, "spinlock_t.slock size");
_Static_assert(__alignof__(KTIMER) <= 8, "KTIMER alignment");

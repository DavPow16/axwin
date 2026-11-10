/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_BIT_SPINLOCK_H
#define LKPI_LINUX_BIT_SPINLOCK_H

#include <linux/bitops.h>
#include <linux/spinlock.h>
#include <asm/barrier.h>
/*
 * A spinlock in one bit of a word (rhashtable bucket locks). Like the
 * kernel's, it disables preemption: here that means entering an atomic
 * section (DISPATCH_LEVEL) for as long as the bit is held.
 */
static inline void bit_spin_lock(int bitnum, unsigned long *addr)
{
	lkpi_atomic_enter();
	while (test_and_set_bit_lock(bitnum, addr))
		while (test_bit(bitnum, addr))
			cpu_relax();
}
static inline int bit_spin_trylock(int bitnum, unsigned long *addr)
{
	lkpi_atomic_enter();
	if (test_and_set_bit_lock(bitnum, addr)) {
		lkpi_atomic_exit();
		return 0;
	}
	return 1;
}
static inline void bit_spin_unlock(int bitnum, unsigned long *addr)
{
	clear_bit_unlock(bitnum, addr);
	lkpi_atomic_exit();
}
#define __bit_spin_unlock bit_spin_unlock
static inline int bit_spin_is_locked(int bitnum, unsigned long *addr) { return test_bit(bitnum, addr); }

#endif

/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_SPINLOCK_H
#define LKPI_LINUX_SPINLOCK_H

#include <linux/types.h>
#include <linux/compiler.h>
#include <linux/stddef.h>
#include <linux/bits.h>
#include <linux/bitops.h>
#include <linux/printk.h>
#include <linux/preempt.h>
#include <linux/lockdep.h>
#include <linux/cleanup.h>
#include <linux/bottom_half.h>
/*
 * Spinlocks are NT spin locks (KSPIN_LOCK + saved IRQL). Every flavour
 * raises to DISPATCH_LEVEL; Linux hard-IRQ handlers are run from a DPC by
 * the shim, so no Linux code ever runs above DISPATCH_LEVEL.
 */
typedef struct spinlock {
	unsigned long	slock;		/* KSPIN_LOCK */
	unsigned char	irql;		/* IRQL to restore on unlock */
} spinlock_t;
typedef spinlock_t raw_spinlock_t;
typedef struct { spinlock_t l; } rwlock_t;
#define __SPIN_LOCK_UNLOCKED(name) { 0, 0 }
#define __RAW_SPIN_LOCK_UNLOCKED(name) __SPIN_LOCK_UNLOCKED(name)
#define DEFINE_SPINLOCK(x) spinlock_t x = __SPIN_LOCK_UNLOCKED(x)
#define DEFINE_RAW_SPINLOCK(x) DEFINE_SPINLOCK(x)
#define __RW_LOCK_UNLOCKED(x) { __SPIN_LOCK_UNLOCKED(x) }
#define DEFINE_RWLOCK(x) rwlock_t x = __RW_LOCK_UNLOCKED(x)
void lkpi_spin_lock(spinlock_t *l);
void lkpi_spin_unlock(spinlock_t *l);
int lkpi_spin_trylock(spinlock_t *l);
bool lkpi_spin_is_locked(spinlock_t *l);
static inline void spin_lock_init(spinlock_t *l) { l->slock = 0; l->irql = 0; }
#define raw_spin_lock_init spin_lock_init
#define spin_lock(l)		lkpi_spin_lock(l)
#define spin_unlock(l)		lkpi_spin_unlock(l)
/*
 * The _bh/_irq variants are "disable + lock" exactly as in Linux, so code
 * that mixes them (local_bh_disable(); spin_lock(); ... spin_unlock_bh();)
 * stays balanced in the per-CPU atomic nesting count.
 */
#define spin_lock_bh(l)		do { lkpi_atomic_enter(); lkpi_spin_lock(l); } while (0)
#define spin_unlock_bh(l)	do { lkpi_spin_unlock(l); lkpi_atomic_exit(); } while (0)
#define spin_lock_irq(l)	spin_lock_bh(l)
#define spin_unlock_irq(l)	spin_unlock_bh(l)
#define spin_lock_irqsave(l, f)	do { (f) = 0; spin_lock_bh(l); } while (0)
#define spin_unlock_irqrestore(l, f) do { (void)(f); spin_unlock_bh(l); } while (0)
#define spin_lock_nested(l, s)	lkpi_spin_lock(l)
#define spin_lock_irqsave_nested(l, f, s) spin_lock_irqsave(l, f)
#define spin_trylock(l)		lkpi_spin_trylock(l)
#define spin_trylock_bh(l)	({ int __r; lkpi_atomic_enter(); __r = lkpi_spin_trylock(l); \
				   if (!__r) lkpi_atomic_exit(); __r; })
#define spin_is_locked(l)	lkpi_spin_is_locked(l)
#define assert_spin_locked(l)	do { (void)(l); } while (0)
#define raw_spin_lock		spin_lock
#define raw_spin_unlock		spin_unlock
#define raw_spin_lock_irqsave	spin_lock_irqsave
#define raw_spin_unlock_irqrestore spin_unlock_irqrestore
#define rwlock_init(x)		spin_lock_init(&(x)->l)
#define read_lock(x)		lkpi_spin_lock(&(x)->l)
#define read_unlock(x)		lkpi_spin_unlock(&(x)->l)
#define write_lock(x)		lkpi_spin_lock(&(x)->l)
#define write_unlock(x)		lkpi_spin_unlock(&(x)->l)
#define read_lock_bh(x)		spin_lock_bh(&(x)->l)
#define read_unlock_bh(x)	spin_unlock_bh(&(x)->l)
#define write_lock_bh(x)	spin_lock_bh(&(x)->l)
#define write_unlock_bh(x)	spin_unlock_bh(&(x)->l)
#define write_lock_irqsave(x, f) spin_lock_irqsave(&(x)->l, f)
#define write_unlock_irqrestore(x, f) spin_unlock_irqrestore(&(x)->l, f)
#define read_lock_irqsave(x, f) spin_lock_irqsave(&(x)->l, f)
#define read_unlock_irqrestore(x, f) spin_unlock_irqrestore(&(x)->l, f)

DEFINE_LOCK_GUARD_1(spinlock, spinlock_t, spin_lock(_T->lock), spin_unlock(_T->lock))
DEFINE_LOCK_GUARD_1(spinlock_bh, spinlock_t, spin_lock_bh(_T->lock), spin_unlock_bh(_T->lock))
DEFINE_LOCK_GUARD_1(spinlock_irq, spinlock_t, spin_lock_irq(_T->lock), spin_unlock_irq(_T->lock))
DEFINE_LOCK_GUARD_1(spinlock_irqsave, spinlock_t,
		    spin_lock_irqsave(_T->lock, _T->flags),
		    spin_unlock_irqrestore(_T->lock, _T->flags),
		    unsigned long flags)
DEFINE_LOCK_GUARD_1(raw_spinlock, raw_spinlock_t, raw_spin_lock(_T->lock), raw_spin_unlock(_T->lock))
DEFINE_LOCK_GUARD_1(raw_spinlock_irqsave, raw_spinlock_t,
		    raw_spin_lock_irqsave(_T->lock, _T->flags),
		    raw_spin_unlock_irqrestore(_T->lock, _T->flags),
		    unsigned long flags)
DEFINE_LOCK_GUARD_0(irqsave, local_irq_save(_T->flags), local_irq_restore(_T->flags), unsigned long flags)
DEFINE_LOCK_GUARD_0(preempt, preempt_disable(), preempt_enable())
DEFINE_LOCK_GUARD_0(bh, local_bh_disable(), local_bh_enable())

#endif

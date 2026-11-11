/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_RCUPDATE_H
#define LKPI_LINUX_RCUPDATE_H

#include <linux/types.h>
#include <linux/compiler.h>
#include <linux/preempt.h>
#include <linux/cleanup.h>
#include <asm/barrier.h>
/*
 * RCU: read-side sections run at DISPATCH_LEVEL (non-preemptible), so a
 * grace period has passed once every CPU has run a DPC (lkpi/src/rcu.c).
 */
#define rcu_read_lock()		lkpi_atomic_enter()
#define rcu_read_unlock()	lkpi_atomic_exit()
#define rcu_read_lock_bh()	lkpi_atomic_enter()
#define rcu_read_unlock_bh()	lkpi_atomic_exit()
#define rcu_read_lock_sched()	lkpi_atomic_enter()
#define rcu_read_unlock_sched()	lkpi_atomic_exit()
#define rcu_read_lock_held()	1
#define rcu_read_lock_bh_held()	1
#define rcu_read_lock_any_held() 1
#define rcu_lockdep_assert(c, s) do { } while (0)
#define RCU_LOCKDEP_WARN(c, s)	do { } while (0)
void synchronize_rcu(void);
void synchronize_rcu_expedited(void);
#define synchronize_net() synchronize_rcu()
void call_rcu(struct rcu_head *head, rcu_callback_t func);
void rcu_barrier(void);
void lkpi_kfree_rcu(void *ptr, unsigned long rcu_head_offset);
/* offsetof, not &ptr->rhf: kfree_rcu(NULL, ...) is allowed */
#define kfree_rcu(ptr, rhf) lkpi_kfree_rcu((ptr), offsetof(typeof(*(ptr)), rhf))
#define kvfree_rcu(ptr, rhf) kfree_rcu(ptr, rhf)
void lkpi_kfree_rcu_mightsleep(void *ptr);
#define kfree_rcu_mightsleep(ptr) lkpi_kfree_rcu_mightsleep(ptr)
#define kvfree_rcu_mightsleep(ptr) lkpi_kfree_rcu_mightsleep(ptr)
#define RCU_INITIALIZER(v) (typeof(*(v)) __force __rcu *)(v)
#define rcu_dereference(p)		READ_ONCE(p)
#define rcu_dereference_bh(p)		READ_ONCE(p)
#define rcu_dereference_sched(p)	READ_ONCE(p)
#define rcu_dereference_raw(p)		READ_ONCE(p)
#define rcu_dereference_all(p)		READ_ONCE(p)
#define rcu_dereference_all_check(p, c)	READ_ONCE(p)
#define rcu_dereference_check(p, c)	READ_ONCE(p)
#define rcu_dereference_bh_check(p, c)	READ_ONCE(p)
#define rcu_dereference_protected(p, c)	(p)
#define rcu_access_pointer(p)		READ_ONCE(p)
#define rcu_assign_pointer(p, v)	smp_store_release(&(p), RCU_INITIALIZER(v))
#define RCU_INIT_POINTER(p, v)		do { (p) = RCU_INITIALIZER(v); } while (0)
#define rcu_replace_pointer(rcu_ptr, ptr, c) ({ typeof(ptr) __tmp = (rcu_ptr); rcu_assign_pointer((rcu_ptr), (ptr)); __tmp; })
#define unrcu_pointer(p) (p)
#define rcu_pointer_handoff(p) (p)
#define init_rcu_head(h) do { } while (0)
#define destroy_rcu_head(h) do { } while (0)
DEFINE_LOCK_GUARD_0(rcu, rcu_read_lock(), rcu_read_unlock())

/* callback_head states used by rhashtable (as in the kernel) */
static inline void rcu_head_init(struct rcu_head *rhp) { rhp->func = (rcu_callback_t)~0L; }
static inline bool rcu_head_after_call_rcu(struct rcu_head *rhp, rcu_callback_t f)
{ rcu_callback_t func = READ_ONCE(rhp->func); return func == f; }
#endif

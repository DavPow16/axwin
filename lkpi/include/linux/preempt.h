/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_PREEMPT_H
#define LKPI_LINUX_PREEMPT_H

#include <linux/types.h>
/*
 * "Atomic context" maps onto IRQL >= DISPATCH_LEVEL. preempt_disable(),
 * local_bh_disable() and rcu_read_lock() all raise to DISPATCH_LEVEL with
 * per-CPU nesting (lkpi/src/sched.c).
 */
bool lkpi_in_atomic(void);
void lkpi_atomic_enter(void);
void lkpi_atomic_exit(void);
#define in_interrupt()		lkpi_in_atomic()
#define in_softirq()		lkpi_in_atomic()
#define SOFTIRQ_OFFSET		0x100
#define softirq_count()		(lkpi_in_atomic() ? SOFTIRQ_OFFSET : 0)
#define in_serving_softirq()	lkpi_in_atomic()
#define in_irq()		0
#define in_hardirq()		0
#define in_nmi()		0
#define in_atomic()		lkpi_in_atomic()
#define irqs_disabled()		lkpi_in_atomic()
#define preemptible()		(!lkpi_in_atomic())
#define preempt_disable()	lkpi_atomic_enter()
#define preempt_enable()	lkpi_atomic_exit()
#define preempt_disable_notrace() lkpi_atomic_enter()
#define preempt_enable_notrace() lkpi_atomic_exit()
#define preempt_enable_no_resched() lkpi_atomic_exit()
#define migrate_disable()	lkpi_atomic_enter()
#define migrate_enable()	lkpi_atomic_exit()
#define local_bh_disable()	lkpi_atomic_enter()
#define local_bh_enable()	lkpi_atomic_exit()
#define local_irq_save(f)	do { (f) = 0; lkpi_atomic_enter(); } while (0)
#define local_irq_restore(f)	do { (void)(f); lkpi_atomic_exit(); } while (0)
#define local_irq_disable()	lkpi_atomic_enter()
#define local_irq_enable()	lkpi_atomic_exit()
#define lockdep_assert_in_softirq() do { } while (0)
#define lockdep_assert_irqs_disabled() do { } while (0)
#define lockdep_assert_preemption_disabled() do { } while (0)

#endif

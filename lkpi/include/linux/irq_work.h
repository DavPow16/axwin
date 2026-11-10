/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_IRQ_WORK_H
#define LKPI_LINUX_IRQ_WORK_H

#include <linux/types.h>
/*
 * irq_work exists to bounce work out of contexts that cannot even
 * schedule_work(). Here schedule_work() and the like are safe at any IRQL
 * up to DISPATCH_LEVEL, so the work function runs immediately. The only
 * user (rhashtable's deferred resize) just calls schedule_work().
 */
struct irq_work { void (*func)(struct irq_work *); };
#define IRQ_WORK_INIT(_func) { .func = (_func) }
#define IRQ_WORK_INIT_HARD(_func) IRQ_WORK_INIT(_func)
#define DEFINE_IRQ_WORK(name, _f) struct irq_work name = IRQ_WORK_INIT(_f)
static inline void init_irq_work(struct irq_work *work, void (*func)(struct irq_work *)) { work->func = func; }
static inline bool irq_work_queue(struct irq_work *work) { work->func(work); return true; }
static inline void irq_work_sync(struct irq_work *work) { (void)work; }

#endif

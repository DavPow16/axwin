/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_INTERRUPT_H
#define LKPI_LINUX_INTERRUPT_H

#include <linux/types.h>
#include <linux/kernel.h>
#include <linux/preempt.h>
#include <linux/cpumask.h>
#include <linux/irqreturn.h>
#include <linux/hardirq.h>
#include <lkpi/os.h>	/* sizes of the NT objects */
struct device;
typedef irqreturn_t (*irq_handler_t)(int, void *);
#define IRQF_SHARED		0x00000080
#define IRQF_ONESHOT		0x00002000
#define IRQF_NO_SUSPEND		0x00004000
#define IRQF_NO_THREAD		0x00010000
#define IRQF_TRIGGER_NONE	0x00000000
/*
 * Interrupts: the Windows ISR only acknowledges/masks; "hard" Linux
 * handlers run from a DPC and threaded handlers on a worker thread.
 */
int request_threaded_irq(unsigned int irq, irq_handler_t handler, irq_handler_t thread_fn,
			 unsigned long flags, const char *name, void *dev);
static inline int request_irq(unsigned int irq, irq_handler_t handler, unsigned long flags, const char *name, void *dev)
{ return request_threaded_irq(irq, handler, NULL, flags, name, dev); }
int devm_request_threaded_irq(struct device *dev, unsigned int irq, irq_handler_t handler,
			      irq_handler_t thread_fn, unsigned long irqflags, const char *devname, void *dev_id);
static inline int devm_request_irq(struct device *dev, unsigned int irq, irq_handler_t handler,
				   unsigned long irqflags, const char *devname, void *dev_id)
{ return devm_request_threaded_irq(dev, irq, handler, NULL, irqflags, devname, dev_id); }
const void *free_irq(unsigned int irq, void *dev_id);
void devm_free_irq(struct device *dev, unsigned int irq, void *dev_id);
void disable_irq(unsigned int irq);
void disable_irq_nosync(unsigned int irq);
void enable_irq(unsigned int irq);
void synchronize_irq(unsigned int irq);
void lkpi_irq_debug_dump(unsigned int irq);	/* bring-up diagnostics */
/*
 * Shared INTx: for drivers whose hard handler claims every interrupt,
 * register a check (called at DIRQL, MMIO only) that says whether the
 * device is really asserting the line. Matched by hard handler.
 */
void lkpi_irq_register_ownership_check(irq_handler_t hard_handler, bool (*is_ours)(void *dev_id));
/* tasklets: run from a DPC */
struct tasklet_struct {
	struct tasklet_struct *next;
	unsigned long state;
	atomic_t count;
	bool use_callback;
	union {
		void (*func)(unsigned long data);
		void (*callback)(struct tasklet_struct *t);
	};
	unsigned long data;
	u64 lkpi_kdpc[LKPI_OS_KDPC_SIZE / 8];
};
void tasklet_init(struct tasklet_struct *t, void (*func)(unsigned long), unsigned long data);
void tasklet_setup(struct tasklet_struct *t, void (*callback)(struct tasklet_struct *));
void tasklet_schedule(struct tasklet_struct *t);
#define tasklet_hi_schedule tasklet_schedule
void tasklet_kill(struct tasklet_struct *t);
void tasklet_disable(struct tasklet_struct *t);
void tasklet_enable(struct tasklet_struct *t);
#define from_tasklet(var, callback_tasklet, tasklet_fieldname) \
	container_of(callback_tasklet, typeof(*var), tasklet_fieldname)

#endif

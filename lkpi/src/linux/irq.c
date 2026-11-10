/*
 * Interrupts and tasklets.
 *
 * The front end's ISR (DIRQL) calls straight into the Linux "hard"
 * handler, which for iwlwifi only touches MMIO. If it asks for the
 * thread, a DPC wakes a dedicated PASSIVE_LEVEL thread that runs the
 * Linux threaded handler.
 *
 * Caveat for shared INTx lines: iwlwifi's hard handler claims every
 * interrupt (it returns IRQ_WAKE_THREAD unconditionally), so on a shared
 * line the other device's interrupts are also claimed. The threaded
 * handler then finds nothing to do; the other device's ISR is not run.
 * A device-specific "is it ours" check belongs in the front end.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <linux/kernel.h>
#include <linux/interrupt.h>
#include <linux/slab.h>
#include <linux/wait.h>
#include <linux/device.h>
#include <linux/errno.h>
#include "internal.h"

struct lkpi_irq {
	struct list_head	list;
	unsigned int		irq;
	irq_handler_t		handler, thread_fn;
	bool			(*is_ours)(void *dev_id);
	void			*dev_id;
	struct lkpi_pci_dev	*lp;
	u64			kdpc[LKPI_OS_KDPC_SIZE / 8];
	u64			kevent[LKPI_OS_KEVENT_SIZE / 8];
	void			*thread;
	atomic_t		thread_pending;
	int			thread_busy;
	int			stop;
	atomic_t		disabled;
	wait_queue_head_t	idle;
	/* statistics for bring-up debugging */
	atomic_t		n_isr, n_foreign, n_claimed, n_wake, n_dpc, n_thread;
	int			last_hard_ret;
};

static DEFINE_SPINLOCK(lkpi_irq_lock);
static LIST_HEAD(lkpi_irqs);

#define LKPI_MAX_OWN_CHECKS 4
static struct {
	irq_handler_t handler;
	bool (*is_ours)(void *dev_id);
} lkpi_own_checks[LKPI_MAX_OWN_CHECKS];

void lkpi_irq_register_ownership_check(irq_handler_t hard_handler, bool (*is_ours)(void *dev_id))
{
	int i;

	for (i = 0; i < LKPI_MAX_OWN_CHECKS; i++)
		if (!lkpi_own_checks[i].handler) {
			lkpi_own_checks[i].handler = hard_handler;
			lkpi_own_checks[i].is_ours = is_ours;
			return;
		}
	WARN_ON(1);
}

static struct lkpi_irq *lkpi_irq_find(unsigned int irq, void *dev_id)
{
	struct lkpi_irq *d, *found = NULL;

	spin_lock(&lkpi_irq_lock);
	list_for_each_entry(d, &lkpi_irqs, list)
		if (d->irq == irq && (!dev_id || d->dev_id == dev_id)) {
			found = d;
			break;
		}
	spin_unlock(&lkpi_irq_lock);
	return found;
}

/* DIRQL */
static int lkpi_isr(void *ctx)
{
	struct lkpi_irq *d = ctx;
	irqreturn_t r;

	atomic_inc(&d->n_isr);
	if (atomic_read(&d->disabled))
		return 0;
	if (d->is_ours && !d->is_ours(d->dev_id)) {
		atomic_inc(&d->n_foreign);	/* another device on a shared line */
		return 0;
	}
	r = d->handler(d->irq, d->dev_id);
	d->last_hard_ret = r;
	if (r == IRQ_NONE)
		return 0;
	atomic_inc(&d->n_claimed);
	if ((r & IRQ_WAKE_THREAD) && d->thread_fn) {
		atomic_inc(&d->n_wake);
		lkpi_os_dpc_queue(d->kdpc);
	}
	return 1;
}

/* DISPATCH */
static void lkpi_irq_dpc(void *ctx)
{
	struct lkpi_irq *d = ctx;

	atomic_inc(&d->n_dpc);
	atomic_set(&d->thread_pending, 1);
	lkpi_os_event_set(d->kevent);
}

static bool lkpi_irq_idle(struct lkpi_irq *d)
{
	return !atomic_read(&d->thread_pending) && !READ_ONCE(d->thread_busy);
}

/* PASSIVE */
static void lkpi_irq_thread(void *ctx)
{
	struct lkpi_irq *d = ctx;

	for (;;) {
		lkpi_os_event_wait(d->kevent, -1);
		if (READ_ONCE(d->stop))
			break;
		while (atomic_xchg(&d->thread_pending, 0)) {
			WRITE_ONCE(d->thread_busy, 1);
			atomic_inc(&d->n_thread);
			d->thread_fn(d->irq, d->dev_id);
			WRITE_ONCE(d->thread_busy, 0);
		}
		wake_up_all(&d->idle);
	}
	WRITE_ONCE(d->thread_busy, 0);
	wake_up_all(&d->idle);
}

int request_threaded_irq(unsigned int irq, irq_handler_t handler, irq_handler_t thread_fn,
			 unsigned long flags, const char *name, void *dev_id)
{
	struct lkpi_pci_dev *lp = lkpi_pci_find_irq(irq);
	struct lkpi_irq *d;
	int ret;

	(void)flags; (void)name;
	if (!lp || !lp->glue.irq_connect)
		return -EINVAL;
	if (!handler) {
		/* Linux: NULL primary handler means "just wake the thread" */
		return -EINVAL;
	}
	d = kzalloc(sizeof(*d), GFP_KERNEL);
	if (!d)
		return -ENOMEM;
	d->irq = irq;
	d->handler = handler;
	d->thread_fn = thread_fn;
	d->dev_id = dev_id;
	d->lp = lp;
	{
		int i;

		for (i = 0; i < LKPI_MAX_OWN_CHECKS; i++)
			if (lkpi_own_checks[i].handler == handler)
				d->is_ours = lkpi_own_checks[i].is_ours;
	}
	init_waitqueue_head(&d->idle);
	lkpi_os_dpc_init(d->kdpc, lkpi_irq_dpc, d);
	lkpi_os_event_init(d->kevent, 0);
	if (thread_fn) {
		d->thread = lkpi_os_thread_create(lkpi_irq_thread, d);
		if (!d->thread) {
			kfree(d);
			return -ENOMEM;
		}
	}
	spin_lock(&lkpi_irq_lock);
	list_add(&d->list, &lkpi_irqs);
	spin_unlock(&lkpi_irq_lock);

	ret = lp->glue.irq_connect(lp->glue.ctx, lkpi_isr, d);
	if (ret) {
		free_irq(irq, dev_id);
		return ret < 0 ? ret : -EIO;
	}
	return 0;
}

const void *free_irq(unsigned int irq, void *dev_id)
{
	struct lkpi_irq *d = lkpi_irq_find(irq, dev_id);

	if (!d)
		return NULL;
	if (d->lp->glue.irq_disconnect)
		d->lp->glue.irq_disconnect(d->lp->glue.ctx);
	lkpi_os_dpc_remove(d->kdpc);
	lkpi_os_flush_dpcs();
	if (d->thread) {
		WRITE_ONCE(d->stop, 1);
		lkpi_os_event_set(d->kevent);
		lkpi_os_thread_join(d->thread);
	}
	spin_lock(&lkpi_irq_lock);
	list_del(&d->list);
	spin_unlock(&lkpi_irq_lock);
	kfree(d);
	return NULL;
}

struct lkpi_devm_irq {
	unsigned int irq;
	void *dev_id;
};

static void lkpi_devm_irq_release(void *p)
{
	struct lkpi_devm_irq *r = p;

	free_irq(r->irq, r->dev_id);
	kfree(r);
}

int devm_request_threaded_irq(struct device *dev, unsigned int irq, irq_handler_t handler,
			      irq_handler_t thread_fn, unsigned long irqflags,
			      const char *devname, void *dev_id)
{
	struct lkpi_devm_irq *r = kmalloc(sizeof(*r), GFP_KERNEL);
	int ret;

	if (!r)
		return -ENOMEM;
	ret = request_threaded_irq(irq, handler, thread_fn, irqflags, devname, dev_id);
	if (ret) {
		kfree(r);
		return ret;
	}
	r->irq = irq;
	r->dev_id = dev_id;
	return devm_add_action_or_reset(dev, lkpi_devm_irq_release, r);
}

void devm_free_irq(struct device *dev, unsigned int irq, void *dev_id)
{
	(void)dev;
	free_irq(irq, dev_id);	/* devres entry later finds nothing to free */
}

void lkpi_irq_debug_dump(unsigned int irq)
{
	struct lkpi_irq *d = lkpi_irq_find(irq, NULL);

	if (!d) {
		pr_info("irq %u: not requested\n", irq);
		return;
	}
	pr_info("irq %u: isr %d, foreign %d, claimed %d, wake %d, dpc %d, thread %d, last hard ret %d, disabled %d, pending %d, busy %d\n",
		irq, atomic_read(&d->n_isr), atomic_read(&d->n_foreign),
		atomic_read(&d->n_claimed), atomic_read(&d->n_wake),
		atomic_read(&d->n_dpc), atomic_read(&d->n_thread), d->last_hard_ret,
		atomic_read(&d->disabled), atomic_read(&d->thread_pending), READ_ONCE(d->thread_busy));
}

static void lkpi_noop(void *arg)
{
	(void)arg;
}

void synchronize_irq(unsigned int irq)
{
	struct lkpi_irq *d = lkpi_irq_find(irq, NULL);

	if (!d)
		return;
	if (d->lp->glue.irq_sync)
		d->lp->glue.irq_sync(d->lp->glue.ctx, lkpi_noop, NULL);	/* ISR done */
	if (lkpi_in_atomic())
		return;
	lkpi_os_flush_dpcs();						/* DPC done */
	if (d->thread)
		wait_event(d->idle, lkpi_irq_idle(d));			/* thread done */
}

void disable_irq_nosync(unsigned int irq)
{
	struct lkpi_irq *d = lkpi_irq_find(irq, NULL);

	if (d)
		atomic_inc(&d->disabled);
}

void disable_irq(unsigned int irq)
{
	disable_irq_nosync(irq);
	synchronize_irq(irq);
}

void enable_irq(unsigned int irq)
{
	struct lkpi_irq *d = lkpi_irq_find(irq, NULL);

	if (d && atomic_read(&d->disabled) > 0)
		atomic_dec(&d->disabled);
}

/* ---- tasklets (DPCs) ---- */

#define TASKLET_STATE_SCHED	0
#define TASKLET_STATE_RUN	1

static void lkpi_tasklet_dpc(void *ctx)
{
	struct tasklet_struct *t = ctx;

	if (atomic_read(&t->count)) {
		/* disabled: try again later */
		lkpi_os_dpc_queue(t->lkpi_kdpc);
		return;
	}
	set_bit(TASKLET_STATE_RUN, &t->state);
	clear_bit(TASKLET_STATE_SCHED, &t->state);
	if (t->use_callback)
		t->callback(t);
	else
		t->func(t->data);
	clear_bit(TASKLET_STATE_RUN, &t->state);
}

void tasklet_init(struct tasklet_struct *t, void (*func)(unsigned long), unsigned long data)
{
	t->next = NULL;
	t->state = 0;
	atomic_set(&t->count, 0);
	t->use_callback = false;
	t->func = func;
	t->data = data;
	lkpi_os_dpc_init(t->lkpi_kdpc, lkpi_tasklet_dpc, t);
}

void tasklet_setup(struct tasklet_struct *t, void (*callback)(struct tasklet_struct *))
{
	tasklet_init(t, NULL, 0);
	t->use_callback = true;
	t->callback = callback;
}

void tasklet_schedule(struct tasklet_struct *t)
{
	if (!test_and_set_bit(TASKLET_STATE_SCHED, &t->state))
		lkpi_os_dpc_queue(t->lkpi_kdpc);
}

static void lkpi_tasklet_wait_idle(struct tasklet_struct *t)
{
	while (test_bit(TASKLET_STATE_RUN, &t->state)) {
		if (lkpi_in_atomic())
			__asm__ __volatile__("pause");
		else
			lkpi_os_yield();
	}
}

void tasklet_kill(struct tasklet_struct *t)
{
	if (lkpi_os_dpc_remove(t->lkpi_kdpc))
		clear_bit(TASKLET_STATE_SCHED, &t->state);
	while (test_bit(TASKLET_STATE_SCHED, &t->state) && !lkpi_in_atomic())
		lkpi_os_yield();
	lkpi_tasklet_wait_idle(t);
	clear_bit(TASKLET_STATE_SCHED, &t->state);
}

void tasklet_disable(struct tasklet_struct *t)
{
	atomic_inc(&t->count);
	lkpi_tasklet_wait_idle(t);
}

void tasklet_enable(struct tasklet_struct *t)
{
	atomic_dec(&t->count);
}

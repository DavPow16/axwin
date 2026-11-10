/*
 * RCU. Read sections run at DISPATCH_LEVEL, so a grace period is over
 * once a DPC has run on every CPU (lkpi_os_run_on_each_cpu). Callbacks
 * queued with call_rcu()/kfree_rcu() are batched onto a work item.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <linux/kernel.h>
#include <linux/rcupdate.h>
#include <linux/workqueue.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <lkpi/os.h>
#include "internal.h"

static DEFINE_SPINLOCK(lkpi_rcu_lock);
static struct rcu_head *lkpi_rcu_list;
static struct rcu_head **lkpi_rcu_tail = &lkpi_rcu_list;
static void lkpi_rcu_work_fn(struct work_struct *w);
static DECLARE_WORK(lkpi_rcu_work, lkpi_rcu_work_fn);

void synchronize_rcu(void)
{
	if (WARN_ON_ONCE(lkpi_in_atomic()))
		return;
	lkpi_os_run_on_each_cpu(NULL, NULL);
}

void synchronize_rcu_expedited(void)
{
	synchronize_rcu();
}

static void lkpi_rcu_work_fn(struct work_struct *w)
{
	struct rcu_head *list, *next;

	(void)w;
	spin_lock(&lkpi_rcu_lock);
	list = lkpi_rcu_list;
	lkpi_rcu_list = NULL;
	lkpi_rcu_tail = &lkpi_rcu_list;
	spin_unlock(&lkpi_rcu_lock);
	if (!list)
		return;
	synchronize_rcu();
	for (; list; list = next) {
		next = list->next;
		if ((unsigned long)list->func & 1)
			kfree((void *)((unsigned long)list->func & ~1UL));
		else
			list->func(list);
	}
}

static void lkpi_rcu_enqueue(struct rcu_head *head)
{
	head->next = NULL;
	spin_lock(&lkpi_rcu_lock);
	*lkpi_rcu_tail = head;
	lkpi_rcu_tail = &head->next;
	spin_unlock(&lkpi_rcu_lock);
	queue_work(system_unbound_wq, &lkpi_rcu_work);
}

void call_rcu(struct rcu_head *head, rcu_callback_t func)
{
	head->func = func;
	lkpi_rcu_enqueue(head);
}

/* kfree_rcu: tag the object pointer (>= 8-byte aligned) in ->func */
void lkpi_kfree_rcu(struct rcu_head *head, void *ptr)
{
	if (!ptr)
		return;
	head->func = (rcu_callback_t)((unsigned long)ptr | 1);
	lkpi_rcu_enqueue(head);
}

void lkpi_kfree_rcu_mightsleep(void *ptr)
{
	if (!ptr)
		return;
	synchronize_rcu();
	kfree(ptr);
}

void rcu_barrier(void)
{
	flush_work(&lkpi_rcu_work);
	/* items queued while the work ran */
	if (READ_ONCE(lkpi_rcu_list)) {
		queue_work(system_unbound_wq, &lkpi_rcu_work);
		flush_work(&lkpi_rcu_work);
	}
}

void lkpi_rcu_exit(void)
{
	rcu_barrier();
}

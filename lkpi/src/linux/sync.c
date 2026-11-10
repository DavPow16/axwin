/*
 * Synchronization: atomic sections (IRQL), spinlocks, wait queues,
 * mutexes, completions.
 *
 * All IRQL changes made on behalf of Linux code go through a per-CPU
 * nesting counter: the first lkpi_atomic_enter() on a CPU raises to
 * DISPATCH_LEVEL and remembers the old IRQL, the matching last exit
 * restores it. Spinlocks take part in the same counter, so lock/unlock
 * order does not have to be LIFO and RCU read sections can interleave
 * with spinlocks the way Linux allows.
 *
 * Sleeping primitives all use struct lkpi_waiter: an on-stack NT event
 * queued on a wait list.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <linux/kernel.h>
#include <linux/spinlock.h>
#include <linux/mutex.h>
#include <linux/wait.h>
#include <linux/completion.h>
#include <linux/sched.h>
#include <linux/cache.h>
#include <linux/cpumask.h>
#include <lkpi/os.h>

int lkpi_num_cpus = 1;

struct lkpi_cpu_state {
	int		nest;
	unsigned char	irql;
	unsigned long	entered_from;	/* caller of the outermost enter (debug aid) */
} ____cacheline_aligned;

static struct lkpi_cpu_state lkpi_cpu[NR_CPUS];

bool lkpi_in_atomic(void)
{
	return lkpi_os_irql() >= LKPI_OS_DISPATCH_LEVEL;
}

static __always_inline void __lkpi_atomic_enter(unsigned long ip)
{
	unsigned char old = lkpi_os_raise_dispatch();
	struct lkpi_cpu_state *st = &lkpi_cpu[lkpi_os_cpu()];

	if (st->nest++ == 0) {
		st->irql = old;
		st->entered_from = ip;
	}
}

void lkpi_atomic_enter(void)
{
	__lkpi_atomic_enter(_RET_IP_);
}

void lkpi_atomic_exit(void)
{
	struct lkpi_cpu_state *st = &lkpi_cpu[lkpi_os_cpu()];

	if (WARN_ON_ONCE(st->nest <= 0))
		return;
	if (--st->nest == 0)
		lkpi_os_lower(st->irql);
}

int lkpi_smp_processor_id(void)
{
	return lkpi_os_cpu();
}

/* ---- spinlocks ---- */

void lkpi_spin_lock(spinlock_t *l)
{
	__lkpi_atomic_enter(_RET_IP_);
	while (__atomic_exchange_n(&l->slock, 1, __ATOMIC_ACQUIRE)) {
		while (__atomic_load_n(&l->slock, __ATOMIC_RELAXED))
			__asm__ __volatile__("pause");
	}
}

void lkpi_spin_unlock(spinlock_t *l)
{
	__atomic_store_n(&l->slock, 0, __ATOMIC_RELEASE);
	lkpi_atomic_exit();
}

int lkpi_spin_trylock(spinlock_t *l)
{
	__lkpi_atomic_enter(_RET_IP_);
	if (!__atomic_exchange_n(&l->slock, 1, __ATOMIC_ACQUIRE))
		return 1;
	lkpi_atomic_exit();
	return 0;
}

bool lkpi_spin_is_locked(spinlock_t *l)
{
	return READ_ONCE(l->slock) != 0;
}

/* ---- waiters / wait queues ---- */

void lkpi_waiter_init(struct lkpi_waiter *w)
{
	INIT_LIST_HEAD(&w->entry);
	w->task = lkpi_os_thread_self();
	w->queued = 0;
	lkpi_os_event_init(w->kevent, 0);
}

void lkpi_wait_prepare(struct wait_queue_head *wq, struct lkpi_waiter *w)
{
	spin_lock(&wq->lock);
	if (!w->queued) {
		list_add_tail(&w->entry, &wq->head);
		w->queued = 1;
	}
	spin_unlock(&wq->lock);
}

void lkpi_wait_finish(struct wait_queue_head *wq, struct lkpi_waiter *w)
{
	spin_lock(&wq->lock);
	if (w->queued) {
		list_del_init(&w->entry);
		w->queued = 0;
	}
	spin_unlock(&wq->lock);
}

static unsigned long lkpi_now_jiffies(void)
{
	return (unsigned long)(lkpi_os_interrupt_time() / (10000000 / HZ));
}

long lkpi_waiter_sleep(struct lkpi_waiter *w, long timeout)
{
	unsigned long start;
	long elapsed;
	int signaled;

	if (unlikely(lkpi_in_atomic())) {
		struct lkpi_cpu_state *st = &lkpi_cpu[lkpi_os_cpu()];

		pr_err("BUG: sleeping in atomic context (nest %d, entered from %p)\n",
		       st->nest, (void *)st->entered_from);
		WARN_ON_ONCE(1);
		return timeout;		/* cannot sleep here; caller re-checks */
	}
	if (timeout == MAX_SCHEDULE_TIMEOUT) {
		lkpi_os_event_wait(w->kevent, -1);
		return MAX_SCHEDULE_TIMEOUT;
	}
	if (timeout <= 0)
		return 0;
	start = lkpi_now_jiffies();
	signaled = lkpi_os_event_wait(w->kevent, (lkpi_os_s64)timeout * (10000000 / HZ));
	elapsed = (long)(lkpi_now_jiffies() - start);
	if (!signaled || elapsed >= timeout)
		return signaled ? 1 : 0;
	return timeout - elapsed;
}

void lkpi_wake_up(struct wait_queue_head *wq, int nr)
{
	struct lkpi_waiter *w, *tmp;
	int n = 0;

	spin_lock(&wq->lock);
	list_for_each_entry_safe(w, tmp, &wq->head, entry) {
		list_del_init(&w->entry);
		w->queued = 0;
		/* after this the waiter's stack frame may go away: last touch */
		lkpi_os_event_set(w->kevent);
		if (nr && ++n >= nr)
			break;
	}
	spin_unlock(&wq->lock);
}

/* ---- mutex: FIFO hand-off to the first waiter ---- */

void lkpi_mutex_init(struct mutex *m)
{
	spin_lock_init(&m->wait_lock);
	m->owner = NULL;
	INIT_LIST_HEAD(&m->wait_list);
}

void mutex_lock(struct mutex *m)
{
	struct lkpi_waiter w;
	void *me = lkpi_os_thread_self();

	spin_lock(&m->wait_lock);
	if (!m->owner) {
		m->owner = me;
		spin_unlock(&m->wait_lock);
		return;
	}
	WARN_ON_ONCE(m->owner == me);	/* recursive locking: deadlock */
	lkpi_waiter_init(&w);
	list_add_tail(&w.entry, &m->wait_list);
	w.queued = 1;
	spin_unlock(&m->wait_lock);

	/* mutex_unlock() hands ownership over before signalling us */
	lkpi_os_event_wait(w.kevent, -1);
}

int mutex_trylock(struct mutex *m)
{
	int ok = 0;

	spin_lock(&m->wait_lock);
	if (!m->owner) {
		m->owner = lkpi_os_thread_self();
		ok = 1;
	}
	spin_unlock(&m->wait_lock);
	return ok;
}

void mutex_unlock(struct mutex *m)
{
	struct lkpi_waiter *w;

	spin_lock(&m->wait_lock);
	if (list_empty(&m->wait_list)) {
		m->owner = NULL;
	} else {
		w = list_first_entry(&m->wait_list, struct lkpi_waiter, entry);
		list_del_init(&w->entry);
		w->queued = 0;
		m->owner = w->task;
		lkpi_os_event_set(w->kevent);
	}
	spin_unlock(&m->wait_lock);
}

bool mutex_is_locked(struct mutex *m)
{
	return READ_ONCE(m->owner) != NULL;
}

/* ---- completions ---- */

void complete(struct completion *x)
{
	unsigned long flags;

	spin_lock_irqsave(&x->wait.lock, flags);
	if (x->done != UINT_MAX)
		x->done++;
	spin_unlock_irqrestore(&x->wait.lock, flags);
	wake_up(&x->wait);
}

void complete_all(struct completion *x)
{
	unsigned long flags;

	spin_lock_irqsave(&x->wait.lock, flags);
	x->done = UINT_MAX;
	spin_unlock_irqrestore(&x->wait.lock, flags);
	wake_up_all(&x->wait);
}

bool try_wait_for_completion(struct completion *x)
{
	unsigned long flags;
	bool ret = false;

	spin_lock_irqsave(&x->wait.lock, flags);
	if (x->done) {
		if (x->done != UINT_MAX)
			x->done--;
		ret = true;
	}
	spin_unlock_irqrestore(&x->wait.lock, flags);
	return ret;
}

bool completion_done(struct completion *x)
{
	return READ_ONCE(x->done) != 0;
}

void wait_for_completion(struct completion *x)
{
	wait_event(x->wait, try_wait_for_completion(x));
}

unsigned long wait_for_completion_timeout(struct completion *x, unsigned long timeout)
{
	return wait_event_timeout(x->wait, try_wait_for_completion(x), timeout);
}

long wait_for_completion_interruptible_timeout(struct completion *x, unsigned long timeout)
{
	return wait_event_timeout(x->wait, try_wait_for_completion(x), timeout);
}

/* ---- current task ---- */

static struct task_struct lkpi_task = { .pid = 1, .comm = "axwin" };

struct task_struct *lkpi_current(void)
{
	return &lkpi_task;
}

void lkpi_yield(void)
{
	lkpi_os_yield();
}

void schedule(void)
{
	lkpi_os_yield();
}

long schedule_timeout(long timeout)
{
	if (timeout == MAX_SCHEDULE_TIMEOUT || timeout <= 0) {
		lkpi_os_yield();
		return timeout == MAX_SCHEDULE_TIMEOUT ? timeout : 0;
	}
	lkpi_os_sleep((lkpi_os_s64)timeout * (10000000 / HZ));
	return 0;
}

long schedule_timeout_uninterruptible(long timeout)
{
	return schedule_timeout(timeout);
}

long schedule_timeout_interruptible(long timeout)
{
	return schedule_timeout(timeout);
}

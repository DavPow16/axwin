/*
 * Workqueues on NT system threads.
 *
 * Each workqueue owns its worker threads (1 for ordered queues, 2
 * otherwise). A work item never runs on two workers at once. Work
 * functions run at PASSIVE_LEVEL and may sleep.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <linux/kernel.h>
#include <linux/workqueue.h>
#include <linux/slab.h>
#include <linux/wait.h>
#include <linux/sched.h>
#include <lkpi/os.h>

#define LKPI_WQ_MAX_THREADS 2

struct workqueue_struct;

struct lkpi_worker {
	struct workqueue_struct	*wq;
	void			*thread;	/* NT thread object */
	void			*self;		/* KTHREAD, for current_work_is() */
	struct work_struct	*current_work;
};

struct workqueue_struct {
	char			name[32];
	unsigned int		flags;
	int			nthreads;
	spinlock_t		lock;
	struct list_head	list;
	wait_queue_head_t	more_work;
	wait_queue_head_t	idle;
	int			stop;
	struct lkpi_worker	worker[LKPI_WQ_MAX_THREADS];
};

struct workqueue_struct *system_wq, *system_highpri_wq, *system_long_wq,
	*system_unbound_wq, *system_freezable_wq, *system_power_efficient_wq,
	*system_percpu_wq, *system_dfl_wq;

#define PENDING WORK_STRUCT_PENDING_BIT

static bool lkpi_work_running(struct workqueue_struct *wq, struct work_struct *w)
{
	int i;

	for (i = 0; i < wq->nthreads; i++)
		if (wq->worker[i].current_work == w)
			return true;
	return false;
}

/* next runnable item (not already running elsewhere); called under wq->lock */
static struct work_struct *lkpi_wq_pick(struct workqueue_struct *wq)
{
	struct work_struct *w;

	list_for_each_entry(w, &wq->list, entry)
		if (!lkpi_work_running(wq, w))
			return w;
	return NULL;
}

static bool lkpi_wq_has_runnable(struct workqueue_struct *wq)
{
	bool r;

	spin_lock(&wq->lock);
	r = wq->stop || lkpi_wq_pick(wq) != NULL;
	spin_unlock(&wq->lock);
	return r;
}

static void lkpi_worker_main(void *ctx)
{
	struct lkpi_worker *me = ctx;
	struct workqueue_struct *wq = me->wq;
	struct work_struct *w;

	me->self = lkpi_os_thread_self();
	for (;;) {
		/* bounded wait: an item skipped because it was busy on the
		 * other worker becomes runnable without an explicit wakeup */
		wait_event_timeout(wq->more_work, lkpi_wq_has_runnable(wq), HZ / 10);

		spin_lock(&wq->lock);
		w = lkpi_wq_pick(wq);
		if (!w) {
			bool stop = wq->stop;

			spin_unlock(&wq->lock);
			if (stop)
				break;
			continue;
		}
		list_del_init(&w->entry);
		/* like Linux: clear PENDING first so the item may requeue itself */
		clear_bit(PENDING, work_data_bits(w));
		me->current_work = w;
		spin_unlock(&wq->lock);

		w->func(w);

		spin_lock(&wq->lock);
		me->current_work = NULL;
		spin_unlock(&wq->lock);
		wake_up_all(&wq->idle);
	}
}

struct workqueue_struct *alloc_workqueue(const char *fmt, unsigned int flags, int max_active, ...)
{
	struct workqueue_struct *wq;
	va_list ap;
	int i;

	wq = kzalloc(sizeof(*wq), GFP_KERNEL);
	if (!wq)
		return NULL;
	va_start(ap, max_active);
	vsnprintf(wq->name, sizeof(wq->name), fmt, ap);
	va_end(ap);
	wq->flags = flags;
	wq->nthreads = ((flags & __WQ_ORDERED) || max_active == 1) ? 1 : LKPI_WQ_MAX_THREADS;
	spin_lock_init(&wq->lock);
	INIT_LIST_HEAD(&wq->list);
	init_waitqueue_head(&wq->more_work);
	init_waitqueue_head(&wq->idle);
	for (i = 0; i < wq->nthreads; i++) {
		wq->worker[i].wq = wq;
		wq->worker[i].thread = lkpi_os_thread_create(lkpi_worker_main, &wq->worker[i]);
		if (!wq->worker[i].thread) {
			wq->nthreads = i;
			destroy_workqueue(wq);
			return NULL;
		}
	}
	return wq;
}

void destroy_workqueue(struct workqueue_struct *wq)
{
	int i;

	if (!wq)
		return;
	flush_workqueue(wq);
	spin_lock(&wq->lock);
	wq->stop = 1;
	spin_unlock(&wq->lock);
	wake_up_all(&wq->more_work);
	for (i = 0; i < wq->nthreads; i++)
		lkpi_os_thread_join(wq->worker[i].thread);
	kfree(wq);
}

static void __lkpi_queue_work(struct workqueue_struct *wq, struct work_struct *w)
{
	spin_lock(&wq->lock);
	w->wq = wq;
	list_add_tail(&w->entry, &wq->list);
	spin_unlock(&wq->lock);
	wake_up(&wq->more_work);
}

bool queue_work(struct workqueue_struct *wq, struct work_struct *w)
{
	if (test_and_set_bit(PENDING, work_data_bits(w)))
		return false;
	__lkpi_queue_work(wq, w);
	return true;
}

void lkpi_init_work(struct work_struct *w, work_func_t fn)
{
	atomic_long_set(&w->data, 0);
	INIT_LIST_HEAD(&w->entry);
	w->func = fn;
	w->wq = NULL;
}

void lkpi_delayed_work_timer_fn(struct timer_list *t)
{
	struct delayed_work *dw = timer_container_of(dw, t, timer);

	__lkpi_queue_work(dw->wq ? dw->wq : system_wq, &dw->work);
}

void lkpi_init_delayed_work(struct delayed_work *dw, work_func_t fn)
{
	lkpi_init_work(&dw->work, fn);
	timer_setup(&dw->timer, lkpi_delayed_work_timer_fn, 0);
	dw->wq = NULL;
	dw->cpu = 0;
}

bool queue_delayed_work(struct workqueue_struct *wq, struct delayed_work *dw, unsigned long delay)
{
	if (test_and_set_bit(PENDING, work_data_bits(&dw->work)))
		return false;
	dw->wq = wq;
	dw->work.wq = wq;
	if (!delay) {
		__lkpi_queue_work(wq, &dw->work);
		return true;
	}
	if (!dw->timer.function)	/* statically declared, timer not yet set up */
		timer_setup(&dw->timer, lkpi_delayed_work_timer_fn, 0);
	mod_timer(&dw->timer, jiffies + delay);
	return true;
}

/* remove a pending item; returns true if it was pending */
static bool lkpi_grab_pending(struct work_struct *w)
{
	struct workqueue_struct *wq = READ_ONCE(w->wq);
	bool was = false;

	if (!wq)
		return test_and_clear_bit(PENDING, work_data_bits(w));
	spin_lock(&wq->lock);
	if (test_and_clear_bit(PENDING, work_data_bits(w))) {
		was = true;
		if (!list_empty(&w->entry))
			list_del_init(&w->entry);
	}
	spin_unlock(&wq->lock);
	return was;
}

static bool lkpi_is_running(struct work_struct *w)
{
	struct workqueue_struct *wq = READ_ONCE(w->wq);
	bool r;

	if (!wq)
		return false;
	spin_lock(&wq->lock);
	r = lkpi_work_running(wq, w);
	spin_unlock(&wq->lock);
	return r;
}

bool mod_delayed_work(struct workqueue_struct *wq, struct delayed_work *dw, unsigned long delay)
{
	bool was;

	timer_delete(&dw->timer);
	was = lkpi_grab_pending(&dw->work);
	queue_delayed_work(wq, dw, delay);
	return was;
}

bool cancel_work(struct work_struct *w)
{
	return lkpi_grab_pending(w);
}

bool cancel_work_sync(struct work_struct *w)
{
	bool was = lkpi_grab_pending(w);
	struct workqueue_struct *wq = READ_ONCE(w->wq);

	if (wq)
		wait_event(wq->idle, !lkpi_is_running(w));
	return was;
}

bool cancel_delayed_work(struct delayed_work *dw)
{
	timer_delete(&dw->timer);
	return lkpi_grab_pending(&dw->work);
}

bool cancel_delayed_work_sync(struct delayed_work *dw)
{
	timer_delete_sync(&dw->timer);
	return cancel_work_sync(&dw->work);
}

bool flush_work(struct work_struct *w)
{
	struct workqueue_struct *wq = READ_ONCE(w->wq);
	bool busy;

	if (!wq)
		return false;
	busy = test_bit(PENDING, work_data_bits(w)) || lkpi_is_running(w);
	if (busy)
		wait_event(wq->idle, !test_bit(PENDING, work_data_bits(w)) && !lkpi_is_running(w));
	return busy;
}

bool flush_delayed_work(struct delayed_work *dw)
{
	if (timer_delete_sync(&dw->timer))
		__lkpi_queue_work(dw->wq ? dw->wq : system_wq, &dw->work);
	return flush_work(&dw->work);
}

static bool lkpi_wq_idle(struct workqueue_struct *wq)
{
	bool idle;
	int i;

	spin_lock(&wq->lock);
	idle = list_empty(&wq->list);
	for (i = 0; i < wq->nthreads; i++)
		if (wq->worker[i].current_work)
			idle = false;
	spin_unlock(&wq->lock);
	return idle;
}

void flush_workqueue(struct workqueue_struct *wq)
{
	wait_event(wq->idle, lkpi_wq_idle(wq));
}

bool current_work_is(struct work_struct *w)
{
	struct workqueue_struct *wq = READ_ONCE(w->wq);
	void *self = lkpi_os_thread_self();
	int i;

	if (!wq)
		return false;
	for (i = 0; i < wq->nthreads; i++)
		if (wq->worker[i].self == self && wq->worker[i].current_work == w)
			return true;
	return false;
}

int lkpi_workqueue_init(void)
{
	system_wq = alloc_workqueue("events", 0, 0);
	system_unbound_wq = alloc_workqueue("events_unbound", WQ_UNBOUND, 0);
	if (!system_wq || !system_unbound_wq)
		return -12;
	system_highpri_wq = system_long_wq = system_freezable_wq =
		system_power_efficient_wq = system_percpu_wq = system_wq;
	system_dfl_wq = system_unbound_wq;
	return 0;
}

void lkpi_workqueue_exit(void)
{
	destroy_workqueue(system_unbound_wq);
	destroy_workqueue(system_wq);
	system_wq = system_unbound_wq = NULL;
}

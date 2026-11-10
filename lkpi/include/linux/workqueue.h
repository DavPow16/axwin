/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_WORKQUEUE_H
#define LKPI_LINUX_WORKQUEUE_H

#include <linux/types.h>
#include <linux/list.h>
#include <linux/timer.h>
#include <linux/atomic.h>
struct work_struct;
typedef void (*work_func_t)(struct work_struct *work);
struct workqueue_struct;
struct work_struct {
	atomic_long_t		data;		/* bit 0: pending */
	struct list_head	entry;
	work_func_t		func;
	struct workqueue_struct	*wq;
};
struct delayed_work {
	struct work_struct	work;
	struct timer_list	timer;
	struct workqueue_struct	*wq;
	int			cpu;
};
struct rcu_work { struct work_struct work; struct workqueue_struct *wq; };
#define WORK_STRUCT_PENDING_BIT 0
#define work_data_bits(work) ((unsigned long *)(&(work)->data))
#define __WORK_INITIALIZER(n, f) { .data = ATOMIC_INIT(0), .entry = { &(n).entry, &(n).entry }, .func = (f) }
#define DECLARE_WORK(n, f) struct work_struct n = __WORK_INITIALIZER(n, f)
void lkpi_init_work(struct work_struct *w, work_func_t fn);
void lkpi_init_delayed_work(struct delayed_work *w, work_func_t fn);
#define INIT_WORK(w, fn) lkpi_init_work((w), (fn))
#define INIT_WORK_ONSTACK INIT_WORK
#define INIT_DELAYED_WORK(w, fn) lkpi_init_delayed_work((w), (fn))
#define INIT_DEFERRABLE_WORK INIT_DELAYED_WORK
void lkpi_delayed_work_timer_fn(struct timer_list *t);
/* Static initializer: the NT timer objects are set up lazily on first use. */
#define __DELAYED_WORK_INITIALIZER(n, f, tflags) {			\
	.work = __WORK_INITIALIZER((n).work, (f)),			\
	.timer = { .function = lkpi_delayed_work_timer_fn },		\
}
#define DECLARE_DELAYED_WORK(n, f) \
	struct delayed_work n = __DELAYED_WORK_INITIALIZER(n, f, 0)
#define destroy_work_on_stack(w) do { } while (0)
#define destroy_delayed_work_on_stack(w) do { } while (0)
static inline struct delayed_work *to_delayed_work(struct work_struct *work)
{ return container_of(work, struct delayed_work, work); }
#define work_pending(w) (atomic_long_read(&(w)->data) & 1)
#define delayed_work_pending(w) work_pending(&(w)->work)
enum {
	WQ_UNBOUND = 1 << 1, WQ_FREEZABLE = 1 << 2, WQ_MEM_RECLAIM = 1 << 3,
	WQ_HIGHPRI = 1 << 4, WQ_CPU_INTENSIVE = 1 << 5, WQ_SYSFS = 1 << 6,
	WQ_POWER_EFFICIENT = 1 << 7, WQ_BH = 1 << 8, WQ_PERCPU = 1 << 9,
	__WQ_ORDERED = 1 << 17, WQ_MAX_ACTIVE = 512,
};
struct workqueue_struct *alloc_workqueue(const char *fmt, unsigned int flags, int max_active, ...);
#define alloc_ordered_workqueue(fmt, flags, args...) \
	alloc_workqueue(fmt, __WQ_ORDERED | (flags), 1, ##args)
#define create_singlethread_workqueue(name) alloc_ordered_workqueue("%s", 0, name)
#define create_workqueue(name) alloc_workqueue("%s", 0, 1, name)
void destroy_workqueue(struct workqueue_struct *wq);
bool queue_work(struct workqueue_struct *wq, struct work_struct *work);
#define queue_work_on(cpu, wq, w) queue_work(wq, w)
bool queue_delayed_work(struct workqueue_struct *wq, struct delayed_work *dwork, unsigned long delay);
#define queue_delayed_work_on(cpu, wq, w, d) queue_delayed_work(wq, w, d)
bool mod_delayed_work(struct workqueue_struct *wq, struct delayed_work *dwork, unsigned long delay);
bool cancel_work_sync(struct work_struct *work);
bool cancel_work(struct work_struct *work);
bool cancel_delayed_work(struct delayed_work *dwork);
bool cancel_delayed_work_sync(struct delayed_work *dwork);
#define disable_work_sync cancel_work_sync
#define disable_delayed_work_sync cancel_delayed_work_sync
bool flush_work(struct work_struct *work);
bool flush_delayed_work(struct delayed_work *dwork);
void flush_workqueue(struct workqueue_struct *wq);
#define drain_workqueue flush_workqueue
extern struct workqueue_struct *system_wq, *system_highpri_wq, *system_long_wq,
	*system_unbound_wq, *system_freezable_wq, *system_power_efficient_wq,
	*system_percpu_wq, *system_dfl_wq;
static inline bool schedule_work(struct work_struct *w) { return queue_work(system_wq, w); }
static inline bool schedule_delayed_work(struct delayed_work *w, unsigned long d) { return queue_delayed_work(system_wq, w, d); }
static inline void flush_scheduled_work(void) { flush_workqueue(system_wq); }
bool current_work_is(struct work_struct *w);

#endif

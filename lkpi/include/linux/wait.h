/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_WAIT_H
#define LKPI_LINUX_WAIT_H

#include <linux/types.h>
#include <linux/list.h>
#include <linux/spinlock.h>
#include <linux/sched.h>
#include <lkpi/os.h>	/* sizes of the NT objects */
/*
 * Wait queues: each sleeper puts an lkpi_waiter (with an on-stack NT
 * event) on the queue; wake_up() signals and dequeues them.
 */
struct lkpi_waiter {
	struct list_head	entry;
	void			*task;
	int			queued;
	u64			kevent[LKPI_OS_KEVENT_SIZE / 8];	/* KEVENT */
};
struct wait_queue_head {
	spinlock_t		lock;
	struct list_head	head;
};
typedef struct wait_queue_head wait_queue_head_t;
#define __WAIT_QUEUE_HEAD_INITIALIZER(name) \
	{ .lock = __SPIN_LOCK_UNLOCKED(name.lock), .head = LIST_HEAD_INIT(name.head) }
#define DECLARE_WAIT_QUEUE_HEAD(name) \
	struct wait_queue_head name = __WAIT_QUEUE_HEAD_INITIALIZER(name)
static inline void init_waitqueue_head(struct wait_queue_head *wq)
{ spin_lock_init(&wq->lock); INIT_LIST_HEAD(&wq->head); }
void lkpi_waiter_init(struct lkpi_waiter *w);
void lkpi_wait_prepare(struct wait_queue_head *wq, struct lkpi_waiter *w);
void lkpi_wait_finish(struct wait_queue_head *wq, struct lkpi_waiter *w);
/* Sleep until woken or timeout; returns remaining jiffies (0 = timed out). */
long lkpi_waiter_sleep(struct lkpi_waiter *w, long timeout);
void lkpi_wake_up(struct wait_queue_head *wq, int nr);
#define wake_up(wq)			lkpi_wake_up(wq, 1)
#define wake_up_all(wq)			lkpi_wake_up(wq, 0)
#define wake_up_interruptible(wq)	lkpi_wake_up(wq, 1)
#define wake_up_interruptible_all(wq)	lkpi_wake_up(wq, 0)
#define wake_up_locked(wq)		lkpi_wake_up(wq, 1)
static inline bool waitqueue_active(struct wait_queue_head *wq) { return !list_empty(&wq->head); }
static inline bool wq_has_sleeper(struct wait_queue_head *wq) { return waitqueue_active(wq); }

#define __lkpi_wait_event(wq, condition, timeout) ({			\
	long __ret = (timeout);						\
	if (!(condition)) {						\
		struct lkpi_waiter __w;					\
		lkpi_waiter_init(&__w);					\
		for (;;) {						\
			lkpi_wait_prepare(&(wq), &__w);			\
			if (condition) {				\
				if (__ret == 0) __ret = 1;		\
				break;					\
			}						\
			__ret = lkpi_waiter_sleep(&__w, __ret);		\
			if (condition) {				\
				if (__ret == 0) __ret = 1;		\
				break;					\
			}						\
			if (__ret == 0)					\
				break;					\
		}							\
		lkpi_wait_finish(&(wq), &__w);				\
	}								\
	__ret;								\
})
#define wait_event(wq, cond) \
	do { (void)__lkpi_wait_event(wq, cond, MAX_SCHEDULE_TIMEOUT); } while (0)
#define wait_event_timeout(wq, cond, timeout) __lkpi_wait_event(wq, cond, timeout)
#define wait_event_interruptible(wq, cond) \
	({ (void)__lkpi_wait_event(wq, cond, MAX_SCHEDULE_TIMEOUT); 0; })
#define wait_event_interruptible_timeout(wq, cond, timeout) __lkpi_wait_event(wq, cond, timeout)
#define wait_event_killable(wq, cond) wait_event_interruptible(wq, cond)
#define wait_event_freezable(wq, cond) wait_event_interruptible(wq, cond)
#define wait_event_lock_irq(wq, cond, lock) do { \
	spin_unlock_irq(&(lock)); wait_event(wq, cond); spin_lock_irq(&(lock)); } while (0)

#endif

/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_MUTEX_H
#define LKPI_LINUX_MUTEX_H

#include <linux/types.h>
#include <linux/spinlock.h>
#include <linux/list.h>
#include <linux/cleanup.h>
/* Sleeping lock built on the shim's waiter mechanism (lkpi/src/sync.c). */
struct mutex {
	spinlock_t		wait_lock;
	void			*owner;
	struct list_head	wait_list;
};
#define __MUTEX_INITIALIZER(name) \
	{ .wait_lock = __SPIN_LOCK_UNLOCKED(name), .owner = NULL, .wait_list = LIST_HEAD_INIT(name.wait_list) }
#define DEFINE_MUTEX(name) struct mutex name = __MUTEX_INITIALIZER(name)
void lkpi_mutex_init(struct mutex *m);
void mutex_lock(struct mutex *m);
void mutex_unlock(struct mutex *m);
int mutex_trylock(struct mutex *m);
bool mutex_is_locked(struct mutex *m);
#define mutex_init(m)		lkpi_mutex_init(m)
#define mutex_destroy(m)	do { (void)(m); } while (0)
#define mutex_lock_nested(m, s)	mutex_lock(m)
#define mutex_lock_interruptible(m) ({ mutex_lock(m); 0; })
#define mutex_lock_killable(m)	({ mutex_lock(m); 0; })
#define devm_mutex_init(dev, m)	({ mutex_init(m); 0; })
DEFINE_GUARD(mutex, struct mutex *, mutex_lock(_T), mutex_unlock(_T))
DEFINE_GUARD_COND(mutex, _try, mutex_trylock(_T))

#define mutex_init_with_key(m, key) do { (void)(key); mutex_init(m); } while (0)
#endif

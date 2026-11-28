/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_TIMER_H
#define LKPI_LINUX_TIMER_H

#include <linux/types.h>
#include <linux/list.h>
#include <linux/jiffies.h>
#include <linux/container_of.h>
#include <lkpi/os.h>	/* sizes of the NT objects */
/* Backed by an NT KTIMER + KDPC; callbacks run at DISPATCH_LEVEL. */
struct timer_list {
	u64		ktimer[LKPI_OS_KTIMER_SIZE / 8];	/* KTIMER */
	u64		kdpc[LKPI_OS_KDPC_SIZE / 8];		/* KDPC + callback */
	void		(*function)(struct timer_list *);
	unsigned long	expires;
	u32		flags;		/* TIMER_* | LKPI_TIMER_READY */
	int		pending;
	int		running;	/* callback executing (for _sync) */
};
#define TIMER_DEFERRABLE 0x1
#define TIMER_IRQSAFE 0x2
#define TIMER_PINNED 0x4
#define LKPI_TIMER_READY 0x80000000	/* NT objects initialized */
void lkpi_timer_setup(struct timer_list *t, void (*fn)(struct timer_list *), unsigned int flags);
#define timer_setup(t, fn, fl) lkpi_timer_setup(t, fn, fl)
#define timer_setup_on_stack(t, fn, fl) lkpi_timer_setup(t, fn, fl)
int mod_timer(struct timer_list *t, unsigned long expires);
void add_timer(struct timer_list *t);
int timer_delete(struct timer_list *t);
int timer_delete_sync(struct timer_list *t);
#define timer_shutdown_sync timer_delete_sync
#define timer_shutdown timer_delete
#define del_timer timer_delete
#define del_timer_sync timer_delete_sync
#define destroy_timer_on_stack(t) do { } while (0)
static inline int timer_pending(const struct timer_list *t) { return READ_ONCE(t->pending); }
#define timer_container_of(var, callback_timer, timer_fieldname) \
	container_of(callback_timer, typeof(*var), timer_fieldname)
#define from_timer timer_container_of
#define mod_timer_pending(t, e) (timer_pending(t) ? mod_timer(t, e) : 0)

#endif

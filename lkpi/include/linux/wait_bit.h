/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_WAIT_BIT_H
#define LKPI_LINUX_WAIT_BIT_H

#include <linux/wait.h>
#include <linux/sched.h>
/*
 * Variable/bit waits share one global wait queue: wakers wake everyone and
 * each waiter rechecks its own condition. Waits are rare (teardown paths).
 */
extern struct wait_queue_head lkpi_var_waitq;
#define wait_var_event(var, condition) \
	do { (void)(var); wait_event(lkpi_var_waitq, condition); } while (0)
#define wait_var_event_timeout(var, condition, timeout) \
	({ (void)(var); wait_event_timeout(lkpi_var_waitq, condition, timeout); })
#define wait_var_event_interruptible(var, condition) \
	({ (void)(var); wait_event_interruptible(lkpi_var_waitq, condition); })
static inline void wake_up_var(void *var) { (void)var; wake_up_all(&lkpi_var_waitq); }
static inline int wait_on_bit(unsigned long *word, int bit, unsigned int mode)
{ (void)mode; wait_event(lkpi_var_waitq, !test_bit(bit, word)); return 0; }
static inline void wake_up_bit(void *word, int bit) { (void)word; (void)bit; wake_up_all(&lkpi_var_waitq); }
static inline void clear_and_wake_up_bit(int bit, unsigned long *word)
{ clear_bit(bit, word); smp_mb__after_atomic(); wake_up_bit(word, bit); }

#endif

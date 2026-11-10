/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_SCHED_H
#define LKPI_LINUX_SCHED_H

#include <linux/types.h>
#define TASK_RUNNING		0x0000
#define TASK_INTERRUPTIBLE	0x0001
#define TASK_UNINTERRUPTIBLE	0x0002
#define TASK_COMM_LEN		16
#define MAX_SCHEDULE_TIMEOUT	((long)(~0UL >> 1))
struct task_struct { int pid; char comm[TASK_COMM_LEN]; };
struct task_struct *lkpi_current(void);
#define current lkpi_current()
long schedule_timeout(long timeout);
long schedule_timeout_uninterruptible(long timeout);
long schedule_timeout_interruptible(long timeout);
void schedule(void);
void lkpi_yield(void);
#define cond_resched() ({ 0; })
#define yield() lkpi_yield()
#define set_current_state(s) do { } while (0)
#define __set_current_state(s) do { } while (0)
static inline int signal_pending(struct task_struct *p) { (void)p; return 0; }
static inline int fatal_signal_pending(struct task_struct *p) { (void)p; return 0; }
#define task_pid_nr(t) ((t)->pid)
#define in_task() (!lkpi_in_atomic())
#include <linux/preempt.h>
#include <linux/jiffies.h>

#endif

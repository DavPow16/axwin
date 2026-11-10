/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_COMPLETION_H
#define LKPI_LINUX_COMPLETION_H

#include <linux/wait.h>
struct completion {
	unsigned int done;
	struct wait_queue_head wait;
};
#define COMPLETION_INITIALIZER(work) \
	{ 0, __WAIT_QUEUE_HEAD_INITIALIZER((work).wait) }
#define DECLARE_COMPLETION(work) struct completion work = COMPLETION_INITIALIZER(work)
#define DECLARE_COMPLETION_ONSTACK(work) struct completion work; init_completion(&work)
static inline void init_completion(struct completion *x) { x->done = 0; init_waitqueue_head(&x->wait); }
static inline void reinit_completion(struct completion *x) { x->done = 0; }
void complete(struct completion *x);
void complete_all(struct completion *x);
void wait_for_completion(struct completion *x);
unsigned long wait_for_completion_timeout(struct completion *x, unsigned long timeout);
long wait_for_completion_interruptible_timeout(struct completion *x, unsigned long timeout);
#define wait_for_completion_killable_timeout wait_for_completion_interruptible_timeout
static inline int wait_for_completion_interruptible(struct completion *x) { wait_for_completion(x); return 0; }
static inline int wait_for_completion_killable(struct completion *x) { wait_for_completion(x); return 0; }
bool try_wait_for_completion(struct completion *x);
bool completion_done(struct completion *x);

#endif

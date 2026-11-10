/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_RATELIMIT_H
#define LKPI_LINUX_RATELIMIT_H

#include <linux/types.h>
struct ratelimit_state { int interval, burst, printed, missed; unsigned long begin; };
#define DEFINE_RATELIMIT_STATE(name, interval_init, burst_init) \
	struct ratelimit_state name = { .interval = (interval_init), .burst = (burst_init) }
#define RATELIMIT_STATE_INIT(name, i, b) { .interval = (i), .burst = (b) }
#define DEFAULT_RATELIMIT_INTERVAL (5 * 1000)
#define DEFAULT_RATELIMIT_BURST 10
int ___ratelimit(struct ratelimit_state *rs, const char *func);
#define __ratelimit(state) ___ratelimit(state, __func__)
static inline void ratelimit_state_init(struct ratelimit_state *rs, int interval, int burst)
{ rs->interval = interval; rs->burst = burst; rs->printed = rs->missed = 0; rs->begin = 0; }

#endif

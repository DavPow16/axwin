/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_HRTIMER_H
#define LKPI_LINUX_HRTIMER_H

#include <linux/types.h>
#include <linux/ktime.h>
#include <linux/timer.h>
#include <lkpi/os.h>	/* sizes of the NT objects */
/* High-resolution timers on the same NT timer machinery (~1 ms resolution). */
enum hrtimer_mode {
	HRTIMER_MODE_ABS = 0x00, HRTIMER_MODE_REL = 0x01, HRTIMER_MODE_PINNED = 0x02,
	HRTIMER_MODE_SOFT = 0x04, HRTIMER_MODE_HARD = 0x08,
	HRTIMER_MODE_ABS_SOFT = HRTIMER_MODE_ABS | HRTIMER_MODE_SOFT,
	HRTIMER_MODE_REL_SOFT = HRTIMER_MODE_REL | HRTIMER_MODE_SOFT,
	HRTIMER_MODE_REL_PINNED = HRTIMER_MODE_REL | HRTIMER_MODE_PINNED,
};
enum hrtimer_restart { HRTIMER_NORESTART, HRTIMER_RESTART };
typedef int clockid_t;
#define CLOCK_REALTIME 0
#define CLOCK_MONOTONIC 1
#define CLOCK_BOOTTIME 7
struct hrtimer {
	u64		ktimer[LKPI_OS_KTIMER_SIZE / 8];
	u64		kdpc[LKPI_OS_KDPC_SIZE / 8];
	enum hrtimer_restart (*function)(struct hrtimer *);
	ktime_t		expires;
	int		mode;
	int		state;
	u32		lkpi_flags;
	int		running;
};
void hrtimer_setup(struct hrtimer *timer, enum hrtimer_restart (*function)(struct hrtimer *),
		   clockid_t clock_id, enum hrtimer_mode mode);
void hrtimer_start(struct hrtimer *timer, ktime_t tim, const enum hrtimer_mode mode);
int hrtimer_cancel(struct hrtimer *timer);
int hrtimer_try_to_cancel(struct hrtimer *timer);
bool hrtimer_active(const struct hrtimer *timer);
static inline bool hrtimer_is_queued(struct hrtimer *timer) { return hrtimer_active(timer); }
static inline ktime_t hrtimer_get_expires(const struct hrtimer *timer) { return timer->expires; }
static inline void hrtimer_set_expires(struct hrtimer *timer, ktime_t time) { timer->expires = time; }
static inline void hrtimer_add_expires_ns(struct hrtimer *timer, u64 ns) { timer->expires += ns; }
u64 hrtimer_forward_now(struct hrtimer *timer, ktime_t interval);
ktime_t hrtimer_get_remaining(const struct hrtimer *timer);
static inline ktime_t hrtimer_expires_remaining(const struct hrtimer *timer) { return hrtimer_get_remaining(timer); }

static inline void hrtimer_start_range_ns(struct hrtimer *timer, ktime_t tim, u64 delta_ns,
					  const enum hrtimer_mode mode)
{ (void)delta_ns; hrtimer_start(timer, tim, mode); }
#endif

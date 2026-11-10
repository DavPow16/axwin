/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_TIME64_H
#define LKPI_LINUX_TIME64_H

#include <linux/types.h>
struct timespec64 { time64_t tv_sec; long tv_nsec; };
#define TIME64_MAX ((s64)~((u64)1 << 63))
static inline s64 timespec64_to_ns(const struct timespec64 *ts) { return ts->tv_sec * 1000000000LL + ts->tv_nsec; }

#define NSEC_PER_SEC_64 1000000000LL
static inline struct timespec64 ns_to_timespec64(s64 nsec)
{
	struct timespec64 ts = { 0, 0 };
	s64 sec;
	s32 rem;

	if (!nsec)
		return ts;
	sec = nsec / NSEC_PER_SEC_64;
	rem = (s32)(nsec - sec * NSEC_PER_SEC_64);
	if (rem < 0) { sec--; rem += NSEC_PER_SEC_64; }
	ts.tv_sec = sec;
	ts.tv_nsec = rem;
	return ts;
}
#define CLOCK_REALTIME		0
#define CLOCK_MONOTONIC		1
#define CLOCK_MONOTONIC_RAW	4
#define CLOCK_BOOTTIME		7
typedef int clockid_t;
#endif

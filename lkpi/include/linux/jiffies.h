/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_JIFFIES_H
#define LKPI_LINUX_JIFFIES_H

#include <linux/types.h>
#include <linux/math64.h>
#define HZ CONFIG_HZ
#define USER_HZ 100
#define MSEC_PER_SEC	1000L
#define USEC_PER_MSEC	1000L
#define NSEC_PER_USEC	1000L
#define NSEC_PER_MSEC	1000000L
#define USEC_PER_SEC	1000000L
#define NSEC_PER_SEC	1000000000L
#define PSEC_PER_NSEC	1000L
/* Updated by a 1 ms periodic timer DPC in lkpi/src/time.c. */
extern volatile unsigned long jiffies;
u64 get_jiffies_64(void);
#define INITIAL_JIFFIES 0
#define MAX_JIFFY_OFFSET ((LONG_MAX >> 1) - 1)
#define time_after(a, b)	((long)((b) - (a)) < 0)
#define time_before(a, b)	time_after(b, a)
#define time_after_eq(a, b)	((long)((a) - (b)) >= 0)
#define time_before_eq(a, b)	time_after_eq(b, a)
#define time_in_range(a, b, c)	(time_after_eq(a, b) && time_before_eq(a, c))
#define time_in_range_open(a, b, c) (time_after_eq(a, b) && time_before(a, c))
#define time_after64(a, b)	((s64)((b) - (a)) < 0)
#define time_before64(a, b)	time_after64(b, a)
#define time_after_eq64(a, b)	((s64)((a) - (b)) >= 0)
#define time_before_eq64(a, b)	time_after_eq64(b, a)
#define time_is_before_jiffies(a)	time_after(jiffies, a)
#define time_is_after_jiffies(a)	time_before(jiffies, a)
#define time_is_before_eq_jiffies(a)	time_after_eq(jiffies, a)
#define time_is_after_eq_jiffies(a)	time_before_eq(jiffies, a)
static inline unsigned long msecs_to_jiffies(const unsigned int m) { return m; }
static inline unsigned long usecs_to_jiffies(const unsigned int u) { return (u + 999) / 1000; }
static inline unsigned long nsecs_to_jiffies(u64 n) { return (unsigned long)div_u64(n + 999999, 1000000); }
static inline unsigned int jiffies_to_msecs(const unsigned long j) { return j; }
static inline unsigned int jiffies_to_usecs(const unsigned long j) { return j * 1000; }
static inline u64 jiffies_to_nsecs(const unsigned long j) { return (u64)j * 1000000; }
#define secs_to_jiffies(s) ((unsigned long)(s) * HZ)
static inline unsigned long round_jiffies(unsigned long j) { return j; }
static inline unsigned long round_jiffies_relative(unsigned long j) { return j; }
static inline unsigned long round_jiffies_up(unsigned long j) { return j; }
static inline unsigned long round_jiffies_up_relative(unsigned long j) { return j; }
static inline unsigned long jiffies_delta_to_msecs(long delta) { return delta > 0 ? delta : 0; }

#endif

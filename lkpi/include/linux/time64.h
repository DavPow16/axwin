/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_TIME64_H
#define LKPI_LINUX_TIME64_H

#include <linux/types.h>
struct timespec64 { time64_t tv_sec; long tv_nsec; };
#define TIME64_MAX ((s64)~((u64)1 << 63))
static inline s64 timespec64_to_ns(const struct timespec64 *ts) { return ts->tv_sec * 1000000000LL + ts->tv_nsec; }

#endif

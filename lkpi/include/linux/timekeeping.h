/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_TIMEKEEPING_H
#define LKPI_LINUX_TIMEKEEPING_H

#include <linux/ktime.h>
/* monotonic clock in ns (KeQueryInterruptTime based), and wall clock */
u64 lkpi_ktime_get_ns(void);
u64 lkpi_ktime_get_real_ns(void);
static inline ktime_t ktime_get(void) { return lkpi_ktime_get_ns(); }
static inline u64 ktime_get_ns(void) { return lkpi_ktime_get_ns(); }
static inline ktime_t ktime_get_boottime(void) { return lkpi_ktime_get_ns(); }
static inline u64 ktime_get_boottime_ns(void) { return lkpi_ktime_get_ns(); }
static inline time64_t ktime_get_boottime_seconds(void) { return div_u64(lkpi_ktime_get_ns(), NSEC_PER_SEC); }
static inline time64_t ktime_get_seconds(void) { return div_u64(lkpi_ktime_get_ns(), NSEC_PER_SEC); }
static inline ktime_t ktime_get_real(void) { return lkpi_ktime_get_real_ns(); }
static inline u64 ktime_get_real_ns(void) { return lkpi_ktime_get_real_ns(); }
static inline time64_t ktime_get_real_seconds(void) { return div_u64(lkpi_ktime_get_real_ns(), NSEC_PER_SEC); }
static inline u64 ktime_get_mono_fast_ns(void) { return lkpi_ktime_get_ns(); }
static inline u64 ktime_get_boot_fast_ns(void) { return lkpi_ktime_get_ns(); }
static inline u64 local_clock(void) { return lkpi_ktime_get_ns(); }
static inline void ktime_get_real_ts64(struct timespec64 *ts) { *ts = ktime_to_timespec64(ktime_get_real()); }
static inline void ktime_get_ts64(struct timespec64 *ts) { *ts = ktime_to_timespec64(ktime_get()); }

#endif

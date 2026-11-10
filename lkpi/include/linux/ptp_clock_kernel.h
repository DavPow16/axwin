/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_PTP_CLOCK_KERNEL_H
#define LKPI_LINUX_PTP_CLOCK_KERNEL_H

#include <linux/types.h>
#include <linux/time64.h>
#include <linux/ktime.h>
/* No PTP class on Windows: registration reports "not available" (NULL). */
struct device;
struct ptp_clock;
struct ptp_system_timestamp { struct timespec64 pre_ts, post_ts; int clockid; };
struct system_device_crosststamp { ktime_t device, sys_realtime, sys_monoraw, sys_systime; clockid_t clock_id; };
struct ptp_clock_info {
	struct module *owner;
	char name[32];
	s32 max_adj;
	int n_alarm, n_ext_ts, n_per_out, n_pins, pps;
	int (*adjfine)(struct ptp_clock_info *ptp, long scaled_ppm);
	int (*adjphase)(struct ptp_clock_info *ptp, s32 phase);
	s32 (*getmaxphase)(struct ptp_clock_info *ptp);
	int (*adjtime)(struct ptp_clock_info *ptp, s64 delta);
	int (*gettime64)(struct ptp_clock_info *ptp, struct timespec64 *ts);
	int (*gettimex64)(struct ptp_clock_info *ptp, struct timespec64 *ts, struct ptp_system_timestamp *sts);
	int (*getcrosststamp)(struct ptp_clock_info *ptp, struct system_device_crosststamp *cts);
	int (*settime64)(struct ptp_clock_info *p, const struct timespec64 *ts);
	long (*do_aux_work)(struct ptp_clock_info *ptp);
};
static inline struct ptp_clock *ptp_clock_register(struct ptp_clock_info *info, struct device *parent)
{ (void)info; (void)parent; return NULL; }
static inline int ptp_clock_unregister(struct ptp_clock *ptp) { (void)ptp; return 0; }
static inline int ptp_clock_index(struct ptp_clock *ptp) { (void)ptp; return -1; }
static inline long scaled_ppm_to_ppb(long ppm) { return (long)(((s64)ppm * 125) >> 13); }

#endif

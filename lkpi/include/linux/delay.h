/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_DELAY_H
#define LKPI_LINUX_DELAY_H

#include <linux/types.h>
void lkpi_udelay(unsigned long usecs);
void msleep(unsigned int msecs);
#define udelay(n)	lkpi_udelay(n)
#define ndelay(n)	lkpi_udelay(((n) + 999) / 1000)
#define mdelay(n)	lkpi_udelay((unsigned long)(n) * 1000)
static inline void usleep_range(unsigned long min, unsigned long max)
{ (void)max; if (min >= 1000) msleep((min + 999) / 1000); else lkpi_udelay(min); }
#define usleep_range_state(min, max, state) usleep_range(min, max)
static inline void fsleep(unsigned long usecs) { usleep_range(usecs, usecs * 2); }
static inline unsigned long msleep_interruptible(unsigned int msecs) { msleep(msecs); return 0; }
static inline void ssleep(unsigned int seconds) { msleep(seconds * 1000); }

#endif

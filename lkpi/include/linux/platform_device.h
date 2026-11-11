/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_PLATFORM_DEVICE_H
#define LKPI_LINUX_PLATFORM_DEVICE_H

#include <linux/device.h>
/* No platform bus: drivers register for bookkeeping only (mac80211_hwsim). */
struct platform_device { const char *name; int id; struct device dev; };
struct platform_driver {
	int (*probe)(struct platform_device *);
	void (*remove)(struct platform_device *);
	struct device_driver driver;
};
static inline int platform_driver_register(struct platform_driver *drv) { (void)drv; return 0; }
static inline void platform_driver_unregister(struct platform_driver *drv) { (void)drv; }

#endif

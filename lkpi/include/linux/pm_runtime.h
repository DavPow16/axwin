/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_PM_RUNTIME_H
#define LKPI_LINUX_PM_RUNTIME_H

#include <linux/pm.h>
static inline int pm_runtime_get_sync(struct device *d) { (void)d; return 0; }
static inline int pm_runtime_put_autosuspend(struct device *d) { (void)d; return 0; }
static inline int pm_runtime_put_sync(struct device *d) { (void)d; return 0; }
static inline int pm_runtime_put(struct device *d) { (void)d; return 0; }
static inline int pm_runtime_resume(struct device *d) { (void)d; return 0; }
static inline int pm_runtime_resume_and_get(struct device *d) { (void)d; return 0; }
static inline void pm_runtime_mark_last_busy(struct device *d) { (void)d; }
static inline void pm_runtime_set_active(struct device *d) { (void)d; }
static inline void pm_runtime_allow(struct device *d) { (void)d; }
static inline void pm_runtime_forbid(struct device *d) { (void)d; }
static inline void pm_runtime_enable(struct device *d) { (void)d; }
static inline void pm_runtime_disable(struct device *d) { (void)d; }
static inline void pm_runtime_use_autosuspend(struct device *d) { (void)d; }
static inline void pm_runtime_set_autosuspend_delay(struct device *d, int delay) { (void)d; (void)delay; }
static inline bool pm_runtime_active(struct device *d) { (void)d; return true; }

#endif

/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_DEVICE_H
#define LKPI_LINUX_DEVICE_H

#include <linux/types.h>
#include <linux/kobject.h>
#include <linux/list.h>
#include <linux/spinlock.h>
#include <linux/mutex.h>
#include <linux/pm.h>
#include <linux/gfp_types.h>
#include <linux/dev_printk.h>
#include <linux/cleanup.h>
struct device_driver {
	const char		*name;
	const struct dev_pm_ops	*pm;
	void			*owner;
	void			(*coredump)(struct device *dev);
};
struct bus_type { const char *name; };
struct fwnode_handle;
struct device_dma_parameters { unsigned int max_segment_size; unsigned long segment_boundary_mask; };
struct device {
	struct device		*parent;
	const char		*init_name;
	char			lkpi_name[32];
	struct kobject		kobj;
	struct device_driver	*driver;
	const struct bus_type	*bus;
	void			*driver_data;
	u64			*dma_mask;
	u64			coherent_dma_mask;
	struct device_dma_parameters *dma_parms;
	struct fwnode_handle	*fwnode;
	struct list_head	devres_head;
	spinlock_t		devres_lock;
	bool			can_wakeup, wakeup_enabled;
	void			(*release)(struct device *dev);
	void			*lkpi_os;	/* Windows-side context (lkpi/src) */
};
static inline const char *dev_name(const struct device *dev)
{ return dev->init_name ? dev->init_name : dev->lkpi_name; }
static inline void *dev_get_drvdata(const struct device *dev) { return dev->driver_data; }
static inline void dev_set_drvdata(struct device *dev, void *data) { dev->driver_data = data; }
static inline struct device *get_device(struct device *dev) { return dev; }
static inline void put_device(struct device *dev) { (void)dev; }
static inline int dev_to_node(struct device *dev) { (void)dev; return -1; }
static inline bool device_can_wakeup(struct device *dev) { return dev->can_wakeup; }
static inline int device_set_wakeup_enable(struct device *dev, bool enable) { dev->wakeup_enabled = enable; return 0; }
static inline int device_wakeup_enable(struct device *dev) { dev->wakeup_enabled = true; return 0; }
static inline int device_wakeup_disable(struct device *dev) { dev->wakeup_enabled = false; return 0; }
static inline bool device_may_wakeup(struct device *dev) { return dev->wakeup_enabled; }
static inline void device_set_wakeup_capable(struct device *dev, bool c) { dev->can_wakeup = c; }
/* device-managed resources: released when the driver detaches */
void *devm_kmalloc(struct device *dev, size_t size, gfp_t gfp) __malloc;
static inline void *devm_kzalloc(struct device *dev, size_t size, gfp_t gfp) { return devm_kmalloc(dev, size, gfp | __GFP_ZERO); }
static inline void *devm_kcalloc(struct device *dev, size_t n, size_t size, gfp_t gfp) { return devm_kmalloc(dev, n * size, gfp | __GFP_ZERO); }
void devm_kfree(struct device *dev, const void *p);
char *devm_kasprintf(struct device *dev, gfp_t gfp, const char *fmt, ...) __printf(3, 4);
char *devm_kstrdup(struct device *dev, const char *s, gfp_t gfp);
int devm_add_action(struct device *dev, void (*action)(void *), void *data);
static inline int devm_add_action_or_reset(struct device *dev, void (*action)(void *), void *data)
{ int ret = devm_add_action(dev, action, data); if (ret) action(data); return ret; }
void lkpi_devres_release_all(struct device *dev);
/* rebind / unbind requests from the driver itself (recovery paths) */
int device_reprobe(struct device *dev);
void device_release_driver(struct device *dev);
static inline void device_lock(struct device *dev) { (void)dev; }
static inline void device_unlock(struct device *dev) { (void)dev; }
static inline bool device_is_registered(struct device *dev) { (void)dev; return true; }

#endif

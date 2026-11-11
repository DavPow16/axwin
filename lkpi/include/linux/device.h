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
#include <linux/atomic.h>
#include <linux/stringify.h>
#include <linux/idr.h>
struct device_driver {
	const char		*name;
	const struct dev_pm_ops	*pm;
	void			*owner;
	void			(*coredump)(struct device *dev);
};
struct bus_type { const char *name; };
struct attribute { const char *name; umode_t mode; };
struct attribute_group { const char *name; struct attribute **attrs; };
struct device_attribute {
	struct attribute attr;
	ssize_t (*show)(struct device *dev, struct device_attribute *attr, char *buf);
	ssize_t (*store)(struct device *dev, struct device_attribute *attr, const char *buf, size_t count);
};
#define __ATTR(_name, _mode, _show, _store) { .attr = { .name = __stringify(_name), .mode = _mode }, .show = _show, .store = _store }
#define __ATTR_RO(_name) __ATTR(_name, 0444, _name##_show, NULL)
#define DEVICE_ATTR_RO(_name) struct device_attribute dev_attr_##_name = __ATTR_RO(_name)
#define DEVICE_ATTR_RW(_name) struct device_attribute dev_attr_##_name = __ATTR(_name, 0644, _name##_show, _name##_store)
#define ATTRIBUTE_GROUPS(_name) \
	static const struct attribute_group _name##_group = { .attrs = _name##_attrs }; \
	static const struct attribute_group *_name##_groups[] = { &_name##_group, NULL }
struct kobj_ns_type_operations;
struct ns_common;
/*
 * Classes and types only matter here for their release hooks: there is no
 * sysfs. Attributes are kept so a front end could still call show().
 */
struct class {
	const char *name;
	const struct attribute_group **dev_groups;
	void (*dev_release)(struct device *dev);
	const struct dev_pm_ops *pm;
	const struct kobj_ns_type_operations *ns_type;
	const struct ns_common *(*namespace)(const struct device *dev);
};
struct device_type {
	const char *name;
	const struct attribute_group **groups;
	void (*release)(struct device *dev);
};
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
	void			*platform_data;
	u64			*dma_mask;
	u64			coherent_dma_mask;
	struct device_dma_parameters *dma_parms;
	struct fwnode_handle	*fwnode;
	struct list_head	devres_head;
	spinlock_t		devres_lock;
	bool			can_wakeup, wakeup_enabled;
	void			(*release)(struct device *dev);
	const struct class	*class;
	const struct device_type *type;
	const struct attribute_group **groups;
	atomic_t		lkpi_ref;	/* 0: not refcounted (bus devices) */
	bool			lkpi_added;
	void			*lkpi_os;	/* Windows-side context (lkpi/src) */
};
static inline const char *dev_name(const struct device *dev)
{ return dev->init_name ? dev->init_name : dev->lkpi_name; }
static inline void *dev_get_drvdata(const struct device *dev) { return dev->driver_data; }
static inline void dev_set_drvdata(struct device *dev, void *data) { dev->driver_data = data; }
/*
 * Devices set up with device_initialize() are refcounted and released
 * through dev->release, type->release or class->dev_release, as in the
 * kernel. Bus devices built by lkpi itself (PCI) are not, and get/put are
 * no-ops for them.
 */
struct device *get_device(struct device *dev);
void put_device(struct device *dev);
void device_initialize(struct device *dev);
int device_add(struct device *dev);
void device_del(struct device *dev);
int device_register(struct device *dev);
void device_unregister(struct device *dev);
int dev_set_name(struct device *dev, const char *fmt, ...) __printf(2, 3);
int device_rename(struct device *dev, const char *new_name);
struct device *device_create(const struct class *cls, struct device *parent, u32 devt,
			     void *drvdata, const char *fmt, ...) __printf(5, 6);
static inline int device_bind_driver(struct device *dev) { (void)dev; return 0; }
static inline void device_enable_async_suspend(struct device *dev) { (void)dev; }
static inline int class_register(const struct class *c) { (void)c; return 0; }
static inline void class_unregister(const struct class *c) { (void)c; }
static inline int sysfs_create_link(struct kobject *kobj, struct kobject *target, const char *name)
{ (void)kobj; (void)target; (void)name; return 0; }
static inline void sysfs_remove_link(struct kobject *kobj, const char *name) { (void)kobj; (void)name; }
int sysfs_emit(char *buf, const char *fmt, ...) __printf(2, 3);
int sysfs_emit_at(char *buf, int at, const char *fmt, ...) __printf(3, 4);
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

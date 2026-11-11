// SPDX-License-Identifier: GPL-2.0-only
/* struct device lifetime and naming (no sysfs, no driver core). */
#include <linux/kernel.h>
#include <linux/device.h>
#include <linux/string.h>
#include <linux/bug.h>
#include <linux/mm.h>

struct device *get_device(struct device *dev)
{
	if (dev && atomic_read(&dev->lkpi_ref))
		atomic_inc(&dev->lkpi_ref);
	return dev;
}

static void device_release(struct device *dev)
{
	lkpi_devres_release_all(dev);
	if (dev->release)
		dev->release(dev);
	else if (dev->type && dev->type->release)
		dev->type->release(dev);
	else if (dev->class && dev->class->dev_release)
		dev->class->dev_release(dev);
	else
		WARN(1, "device %s has no release function\n", dev_name(dev));
}

void put_device(struct device *dev)
{
	if (!dev || !atomic_read(&dev->lkpi_ref))
		return;
	if (atomic_dec_and_test(&dev->lkpi_ref))
		device_release(dev);
}

void device_initialize(struct device *dev)
{
	INIT_LIST_HEAD(&dev->devres_head);
	spin_lock_init(&dev->devres_lock);
	atomic_set(&dev->lkpi_ref, 1);
}

int device_add(struct device *dev)
{
	if (dev->init_name) {
		strscpy(dev->lkpi_name, dev->init_name, sizeof(dev->lkpi_name));
		dev->init_name = NULL;
	}
	if (!dev->lkpi_name[0])
		return -EINVAL;
	get_device(dev->parent);
	dev->lkpi_added = true;
	return 0;
}

void device_del(struct device *dev)
{
	if (!dev->lkpi_added)
		return;
	dev->lkpi_added = false;
	put_device(dev->parent);
}

int device_register(struct device *dev)
{
	device_initialize(dev);
	return device_add(dev);
}

void device_unregister(struct device *dev)
{
	device_del(dev);
	put_device(dev);
}

int dev_set_name(struct device *dev, const char *fmt, ...)
{
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vsnprintf(dev->lkpi_name, sizeof(dev->lkpi_name), fmt, ap);
	va_end(ap);
	dev->init_name = NULL;
	return n >= (int)sizeof(dev->lkpi_name) ? -ENAMETOOLONG : 0;
}

int device_rename(struct device *dev, const char *new_name)
{
	if (strlen(new_name) >= sizeof(dev->lkpi_name))
		return -ENAMETOOLONG;
	strscpy(dev->lkpi_name, new_name, sizeof(dev->lkpi_name));
	return 0;
}

int sysfs_emit(char *buf, const char *fmt, ...)
{
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vscnprintf(buf, PAGE_SIZE, fmt, ap);
	va_end(ap);
	return n;
}

int sysfs_emit_at(char *buf, int at, const char *fmt, ...)
{
	va_list ap;
	int n;

	if (at < 0 || at >= (int)PAGE_SIZE)
		return 0;
	va_start(ap, fmt);
	n = vscnprintf(buf + at, PAGE_SIZE - at, fmt, ap);
	va_end(ap);
	return n;
}

/* faux devices: a named struct device with no bus (cfg80211 regulatory) */
#include <linux/slab.h>
#include <linux/device/faux.h>

static void faux_release(struct device *dev)
{
	kfree(container_of(dev, struct faux_device, dev));
}

struct faux_device *faux_device_create(const char *name, struct device *parent, const void *faux_ops)
{
	struct faux_device *f = kzalloc(sizeof(*f), GFP_KERNEL);

	(void)faux_ops;
	if (!f)
		return NULL;
	device_initialize(&f->dev);
	f->dev.parent = parent;
	f->dev.release = faux_release;
	dev_set_name(&f->dev, "%s", name);
	if (device_add(&f->dev)) {
		put_device(&f->dev);
		return NULL;
	}
	return f;
}

void faux_device_destroy(struct faux_device *f)
{
	if (!f)
		return;
	device_del(&f->dev);
	put_device(&f->dev);
}

static void device_create_release(struct device *dev)
{
	kfree(dev);
}

struct device *device_create(const struct class *cls, struct device *parent, u32 devt,
			     void *drvdata, const char *fmt, ...)
{
	struct device *dev;
	va_list ap;
	int err;

	(void)devt;
	dev = kzalloc(sizeof(*dev), GFP_KERNEL);
	if (!dev)
		return ERR_PTR(-ENOMEM);
	device_initialize(dev);
	dev->class = cls;
	dev->parent = parent;
	dev->release = device_create_release;
	dev_set_drvdata(dev, drvdata);
	va_start(ap, fmt);
	vsnprintf(dev->lkpi_name, sizeof(dev->lkpi_name), fmt, ap);
	va_end(ap);
	err = device_add(dev);
	if (err) {
		put_device(dev);
		return ERR_PTR(err);
	}
	return dev;
}

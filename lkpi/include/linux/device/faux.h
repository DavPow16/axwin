/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_DEVICE_FAUX_H
#define LKPI_LINUX_DEVICE_FAUX_H

#include <linux/device.h>
struct faux_device { struct device dev; };
struct faux_device *faux_device_create(const char *name, struct device *parent, const void *faux_ops);
void faux_device_destroy(struct faux_device *faux_dev);

#endif

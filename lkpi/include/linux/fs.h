/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_FS_H
#define LKPI_LINUX_FS_H

#include <linux/types.h>
struct file; struct inode;
struct file_operations { void *owner; };

#endif

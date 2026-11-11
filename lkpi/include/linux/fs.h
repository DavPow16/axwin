/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_FS_H
#define LKPI_LINUX_FS_H

#include <linux/types.h>
struct inode { void *i_private; };
struct file { void *private_data; };
/* No VFS: kept so code defining debugfs files compiles; never called. */
struct file_operations {
	void *owner;
	ssize_t (*read)(struct file *, char __user *, size_t, loff_t *);
	ssize_t (*write)(struct file *, const char __user *, size_t, loff_t *);
	int (*open)(struct inode *, struct file *);
	int (*release)(struct inode *, struct file *);
	loff_t (*llseek)(struct file *, loff_t, int);
};
static inline int simple_open(struct inode *inode, struct file *file)
{ file->private_data = inode->i_private; return 0; }
static inline loff_t default_llseek(struct file *file, loff_t offset, int whence)
{ (void)file; (void)whence; return offset; }

#endif

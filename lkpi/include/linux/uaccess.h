/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_UACCESS_H
#define LKPI_LINUX_UACCESS_H

#include <linux/types.h>
static inline unsigned long copy_to_user(void *to, const void *from, unsigned long n) { (void)to; (void)from; return n; }
static inline unsigned long copy_from_user(void *to, const void *from, unsigned long n) { (void)to; (void)from; return n; }

#endif

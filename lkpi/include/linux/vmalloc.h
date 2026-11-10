/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_VMALLOC_H
#define LKPI_LINUX_VMALLOC_H

#include <linux/slab.h>
#define vmalloc(s)	kmalloc(s, GFP_KERNEL)
#define vzalloc(s)	kzalloc(s, GFP_KERNEL)
#define vcalloc(n, s)	kcalloc(n, s, GFP_KERNEL)
#define vmalloc_array(n, s) kmalloc_array(n, s, GFP_KERNEL)
#define vfree(p)	kfree(p)
#define vmalloc_noprof vmalloc
static inline bool is_vmalloc_addr(const void *x) { (void)x; return false; }
DEFINE_FREE(vfree, void *, if (_T) vfree(_T))

#endif

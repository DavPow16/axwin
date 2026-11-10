/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_DEVCOREDUMP_H
#define LKPI_LINUX_DEVCOREDUMP_H

#include <linux/device.h>
#include <linux/scatterlist.h>
#include <linux/slab.h>
/* Firmware crash dumps: handed to the shim, which may save them to disk. */
static inline void _devcd_free_sgtable(struct scatterlist *table)
{
	int i; struct page *page; struct scatterlist *iter, *delete_iter;
	iter = table;
	for_each_sg(table, iter, sg_nents(table), i) {
		page = sg_page(iter);
		if (page)
			__free_page(page);
	}
	iter = table; delete_iter = table;
	while (!sg_is_last(iter)) {
		iter++;
		if (sg_is_chain(iter)) {
			iter = sg_chain_ptr(iter);
			kfree(delete_iter);
			delete_iter = iter;
		}
	}
	kfree(delete_iter);
}
void dev_coredumpv(struct device *dev, void *data, size_t datalen, gfp_t gfp);
void dev_coredumpsg(struct device *dev, struct scatterlist *table, size_t datalen, gfp_t gfp);

#endif

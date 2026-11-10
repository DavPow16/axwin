/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_DMA_MAPPING_H
#define LKPI_LINUX_DMA_MAPPING_H

#include <linux/types.h>
#include <linux/device.h>
#include <linux/mm.h>
#include <linux/scatterlist.h>
#include <linux/dma-direction.h>
#include <linux/err.h>
/*
 * DMA API on top of the Windows DMA adapter (lkpi/src/dma.c). Coherent
 * memory = AllocateCommonBuffer; streaming maps translate the buffer's
 * physical address (bouncing buffers that are not physically contiguous
 * or not reachable under the device's mask).
 */
#define DMA_BIT_MASK(n) (((n) == 64) ? ~0ULL : ((1ULL << (n)) - 1))
#define DMA_MAPPING_ERROR (~(dma_addr_t)0)
#define DMA_ATTR_WEAK_ORDERING		(1UL << 1)
#define DMA_ATTR_WRITE_COMBINE		(1UL << 2)
#define DMA_ATTR_NO_KERNEL_MAPPING	(1UL << 4)
#define DMA_ATTR_SKIP_CPU_SYNC		(1UL << 5)
#define DMA_ATTR_FORCE_CONTIGUOUS	(1UL << 6)
#define DMA_ATTR_ALLOC_SINGLE_PAGES	(1UL << 7)
#define DMA_ATTR_NO_WARN		(1UL << 8)
int dma_set_mask(struct device *dev, u64 mask);
int dma_set_coherent_mask(struct device *dev, u64 mask);
static inline int dma_set_mask_and_coherent(struct device *dev, u64 mask)
{ int rc = dma_set_mask(dev, mask); if (rc == 0) dma_set_coherent_mask(dev, mask); return rc; }
static inline u64 dma_get_mask(struct device *dev) { return dev->dma_mask ? *dev->dma_mask : DMA_BIT_MASK(32); }
void *dma_alloc_coherent(struct device *dev, size_t size, dma_addr_t *dma_handle, gfp_t gfp);
void dma_free_coherent(struct device *dev, size_t size, void *cpu_addr, dma_addr_t dma_handle);
#define dma_alloc_attrs(d, s, h, g, a) dma_alloc_coherent(d, s, h, g)
#define dma_free_attrs(d, s, c, h, a) dma_free_coherent(d, s, c, h)
#define dmam_alloc_coherent dma_alloc_coherent
dma_addr_t dma_map_single_attrs(struct device *dev, void *ptr, size_t size, enum dma_data_direction dir, unsigned long attrs);
void dma_unmap_single_attrs(struct device *dev, dma_addr_t addr, size_t size, enum dma_data_direction dir, unsigned long attrs);
#define dma_map_single(d, a, s, r) dma_map_single_attrs(d, a, s, r, 0)
#define dma_unmap_single(d, a, s, r) dma_unmap_single_attrs(d, a, s, r, 0)
static inline dma_addr_t dma_map_page_attrs(struct device *dev, struct page *page, size_t offset, size_t size,
					    enum dma_data_direction dir, unsigned long attrs)
{ return dma_map_single_attrs(dev, (u8 *)page_address(page) + offset, size, dir, attrs); }
#define dma_map_page(d, p, o, s, r) dma_map_page_attrs(d, p, o, s, r, 0)
#define dma_unmap_page_attrs dma_unmap_single_attrs
#define dma_unmap_page(d, a, s, r) dma_unmap_single_attrs(d, a, s, r, 0)
static inline int dma_mapping_error(struct device *dev, dma_addr_t dma_addr) { (void)dev; return dma_addr == DMA_MAPPING_ERROR; }
void dma_sync_single_for_cpu(struct device *dev, dma_addr_t addr, size_t size, enum dma_data_direction dir);
void dma_sync_single_for_device(struct device *dev, dma_addr_t addr, size_t size, enum dma_data_direction dir);
int dma_map_sg_attrs(struct device *dev, struct scatterlist *sg, int nents, enum dma_data_direction dir, unsigned long attrs);
void dma_unmap_sg_attrs(struct device *dev, struct scatterlist *sg, int nents, enum dma_data_direction dir, unsigned long attrs);
#define dma_map_sg(d, s, n, r) dma_map_sg_attrs(d, s, n, r, 0)
#define dma_unmap_sg(d, s, n, r) dma_unmap_sg_attrs(d, s, n, r, 0)
static inline int dma_map_sgtable(struct device *dev, struct sg_table *sgt, enum dma_data_direction dir, unsigned long attrs)
{ int n = dma_map_sg_attrs(dev, sgt->sgl, sgt->orig_nents, dir, attrs); if (n <= 0) return -22; sgt->nents = n; return 0; }
static inline void dma_unmap_sgtable(struct device *dev, struct sg_table *sgt, enum dma_data_direction dir, unsigned long attrs)
{ dma_unmap_sg_attrs(dev, sgt->sgl, sgt->orig_nents, dir, attrs); }
static inline unsigned int dma_get_max_seg_size(struct device *dev) { (void)dev; return 65536; }
static inline size_t dma_max_mapping_size(struct device *dev) { (void)dev; return 1U << 20; }
static inline bool dma_addressing_limited(struct device *dev) { (void)dev; return false; }

#endif

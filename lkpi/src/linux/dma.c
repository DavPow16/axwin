/*
 * DMA mapping.
 *
 * x86 is cache-coherent for PCI, so no cache maintenance is needed.
 * Coherent memory is physically contiguous NT memory below the device's
 * coherent mask. Streaming maps use the buffer's physical address when
 * it is contiguous and under the mask, and bounce through contiguous
 * memory otherwise (pool allocations that cross a page boundary are not
 * guaranteed to be physically contiguous).
 *
 * Note: this bypasses the NT DMA adapter, which is fine on 32-bit x86
 * without an IOMMU but would need revisiting with Driver Verifier's
 * DMA checks.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <linux/kernel.h>
#include <linux/dma-mapping.h>
#include <linux/dmapool.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/list.h>
#include <linux/errno.h>
#include <lkpi/os.h>
#include "internal.h"

static u64 lkpi_dev_mask(struct device *dev)
{
	return dev && dev->dma_mask ? *dev->dma_mask : DMA_BIT_MASK(32);
}

int dma_set_mask(struct device *dev, u64 mask)
{
	if (!dev->dma_mask)
		return -EIO;
	*dev->dma_mask = mask;
	return 0;
}

int dma_set_coherent_mask(struct device *dev, u64 mask)
{
	dev->coherent_dma_mask = mask;
	return 0;
}

void *dma_alloc_coherent(struct device *dev, size_t size, dma_addr_t *dma_handle, gfp_t gfp)
{
	u64 mask = dev && dev->coherent_dma_mask ? dev->coherent_dma_mask : DMA_BIT_MASK(32);
	void *va;

	(void)gfp;
	va = lkpi_os_contig_alloc(PAGE_ALIGN(size), mask);
	if (!va)
		return NULL;
	memset(va, 0, PAGE_ALIGN(size));
	*dma_handle = lkpi_os_virt_to_phys(va);
	return va;
}

void dma_free_coherent(struct device *dev, size_t size, void *cpu_addr, dma_addr_t dma_handle)
{
	(void)dev; (void)dma_handle;
	lkpi_os_contig_free(cpu_addr, PAGE_ALIGN(size));
}

/* ---- streaming maps ---- */

struct lkpi_bounce {
	struct list_head list;
	dma_addr_t	dma;
	void		*orig;
	void		*buf;
	size_t		size;
	enum dma_data_direction dir;
};

static DEFINE_SPINLOCK(lkpi_bounce_lock);
static LIST_HEAD(lkpi_bounces);
static atomic_t lkpi_bounce_count = ATOMIC_INIT(0);

static bool lkpi_phys_ok(void *ptr, size_t size, u64 mask, dma_addr_t *out)
{
	u8 *p = ptr;
	u64 pa = lkpi_os_virt_to_phys(p);
	size_t off;

	if (!pa)
		return false;
	/* check every page boundary inside the buffer for contiguity */
	for (off = PAGE_SIZE - offset_in_page(p); off < size; off += PAGE_SIZE)
		if (lkpi_os_virt_to_phys(p + off) != pa + off)
			return false;
	if (pa + size - 1 > mask)
		return false;
	*out = pa;
	return true;
}

dma_addr_t dma_map_single_attrs(struct device *dev, void *ptr, size_t size,
				enum dma_data_direction dir, unsigned long attrs)
{
	struct lkpi_bounce *b;
	dma_addr_t pa;
	u64 mask = lkpi_dev_mask(dev);

	(void)attrs;
	if (!size)
		return DMA_MAPPING_ERROR;
	if (lkpi_phys_ok(ptr, size, mask, &pa))
		return pa;

	b = kmalloc(sizeof(*b), GFP_ATOMIC);
	if (!b)
		return DMA_MAPPING_ERROR;
	b->buf = lkpi_os_contig_alloc(PAGE_ALIGN(size), mask);
	if (!b->buf) {
		kfree(b);
		return DMA_MAPPING_ERROR;
	}
	b->orig = ptr;
	b->size = size;
	b->dir = dir;
	b->dma = lkpi_os_virt_to_phys(b->buf);
	if (dir == DMA_TO_DEVICE || dir == DMA_BIDIRECTIONAL)
		memcpy(b->buf, ptr, size);
	spin_lock(&lkpi_bounce_lock);
	list_add(&b->list, &lkpi_bounces);
	spin_unlock(&lkpi_bounce_lock);
	atomic_inc(&lkpi_bounce_count);
	return b->dma;
}

static struct lkpi_bounce *lkpi_bounce_find(dma_addr_t addr, bool remove)
{
	struct lkpi_bounce *b, *found = NULL;

	if (!atomic_read(&lkpi_bounce_count))
		return NULL;
	spin_lock(&lkpi_bounce_lock);
	list_for_each_entry(b, &lkpi_bounces, list) {
		if (addr >= b->dma && addr < b->dma + b->size) {
			found = b;
			if (remove)
				list_del(&b->list);
			break;
		}
	}
	spin_unlock(&lkpi_bounce_lock);
	if (found && remove)
		atomic_dec(&lkpi_bounce_count);
	return found;
}

void dma_unmap_single_attrs(struct device *dev, dma_addr_t addr, size_t size,
			    enum dma_data_direction dir, unsigned long attrs)
{
	struct lkpi_bounce *b = lkpi_bounce_find(addr, true);

	(void)dev; (void)size; (void)attrs;
	if (!b)
		return;
	if ((dir == DMA_FROM_DEVICE || dir == DMA_BIDIRECTIONAL) && !(attrs & DMA_ATTR_SKIP_CPU_SYNC))
		memcpy(b->orig, b->buf, b->size);
	lkpi_os_contig_free(b->buf, PAGE_ALIGN(b->size));
	kfree(b);
}

void dma_sync_single_for_cpu(struct device *dev, dma_addr_t addr, size_t size,
			     enum dma_data_direction dir)
{
	struct lkpi_bounce *b = lkpi_bounce_find(addr, false);
	size_t off;

	(void)dev;
	if (!b || dir == DMA_TO_DEVICE)
		return;
	off = addr - b->dma;
	memcpy((u8 *)b->orig + off, (u8 *)b->buf + off, min(size, b->size - off));
}

void dma_sync_single_for_device(struct device *dev, dma_addr_t addr, size_t size,
				enum dma_data_direction dir)
{
	struct lkpi_bounce *b = lkpi_bounce_find(addr, false);
	size_t off;

	(void)dev;
	if (!b || dir == DMA_FROM_DEVICE)
		return;
	off = addr - b->dma;
	memcpy((u8 *)b->buf + off, (u8 *)b->orig + off, min(size, b->size - off));
}

int dma_map_sg_attrs(struct device *dev, struct scatterlist *sgl, int nents,
		     enum dma_data_direction dir, unsigned long attrs)
{
	struct scatterlist *sg;
	int i;

	for_each_sg(sgl, sg, nents, i) {
		sg->dma_address = dma_map_single_attrs(dev, sg_virt(sg), sg->length, dir, attrs);
		if (sg->dma_address == DMA_MAPPING_ERROR) {
			dma_unmap_sg_attrs(dev, sgl, i, dir, attrs);
			return 0;
		}
		sg->dma_length = sg->length;
	}
	return nents;
}

void dma_unmap_sg_attrs(struct device *dev, struct scatterlist *sgl, int nents,
			enum dma_data_direction dir, unsigned long attrs)
{
	struct scatterlist *sg;
	int i;

	for_each_sg(sgl, sg, nents, i)
		dma_unmap_single_attrs(dev, sg->dma_address, sg->dma_length, dir, attrs);
}

/* ---- dma_pool: fixed-size blocks carved from coherent pages ---- */

struct dma_pool {
	struct device	*dev;
	size_t		size;		/* block size, aligned */
	size_t		boundary;
	size_t		alloc;		/* bytes per chunk */
	unsigned int	nblocks;
	spinlock_t	lock;
	struct list_head chunks;
};

struct lkpi_pool_chunk {
	struct list_head list;
	void		*va;
	dma_addr_t	dma;
	unsigned int	nfree;
	u32		*offsets;	/* block offsets */
	unsigned long	used[];		/* bitmap */
};

struct dma_pool *dma_pool_create(const char *name, struct device *dev, size_t size,
				 size_t align, size_t boundary)
{
	struct dma_pool *p;
	size_t off;

	(void)name;
	if (!align)
		align = 1;
	size = ALIGN(size, align);
	if (!size)
		return NULL;
	p = kzalloc(sizeof(*p), GFP_KERNEL);
	if (!p)
		return NULL;
	p->dev = dev;
	p->size = size;
	p->alloc = max_t(size_t, PAGE_SIZE, PAGE_ALIGN(size));
	p->boundary = boundary ? boundary : p->alloc;
	/* count blocks that fit without crossing a boundary */
	for (off = 0; off + size <= p->alloc;) {
		if (off / p->boundary != (off + size - 1) / p->boundary) {
			off = ALIGN(off + 1, p->boundary);
			continue;
		}
		p->nblocks++;
		off += size;
	}
	spin_lock_init(&p->lock);
	INIT_LIST_HEAD(&p->chunks);
	return p;
}

static struct lkpi_pool_chunk *lkpi_pool_grow(struct dma_pool *p, gfp_t gfp)
{
	size_t bm = BITS_TO_LONGS(p->nblocks) * sizeof(long);
	struct lkpi_pool_chunk *c;
	size_t off;
	unsigned int i = 0;

	c = kzalloc(sizeof(*c) + bm + p->nblocks * sizeof(u32), gfp);
	if (!c)
		return NULL;
	c->offsets = (u32 *)((u8 *)c->used + bm);
	for (off = 0; off + p->size <= p->alloc && i < p->nblocks;) {
		if (off / p->boundary != (off + p->size - 1) / p->boundary) {
			off = ALIGN(off + 1, p->boundary);
			continue;
		}
		c->offsets[i++] = off;
		off += p->size;
	}
	c->va = dma_alloc_coherent(p->dev, p->alloc, &c->dma, gfp);
	if (!c->va) {
		kfree(c);
		return NULL;
	}
	c->nfree = p->nblocks;
	return c;
}

void *dma_pool_alloc(struct dma_pool *p, gfp_t gfp, dma_addr_t *handle)
{
	struct lkpi_pool_chunk *c, *found = NULL;
	unsigned long i;
	void *va;

	spin_lock(&p->lock);
	list_for_each_entry(c, &p->chunks, list)
		if (c->nfree) {
			found = c;
			break;
		}
	spin_unlock(&p->lock);
	if (!found) {
		found = lkpi_pool_grow(p, gfp);
		if (!found)
			return NULL;
		spin_lock(&p->lock);
		list_add(&found->list, &p->chunks);
		spin_unlock(&p->lock);
	}
	spin_lock(&p->lock);
	if (!found->nfree) {			/* raced: retry */
		spin_unlock(&p->lock);
		return dma_pool_alloc(p, gfp, handle);
	}
	i = find_first_zero_bit(found->used, p->nblocks);
	__set_bit(i, found->used);
	found->nfree--;
	spin_unlock(&p->lock);
	va = (u8 *)found->va + found->offsets[i];
	*handle = found->dma + found->offsets[i];
	if (gfp & __GFP_ZERO)
		memset(va, 0, p->size);
	return va;
}

void dma_pool_free(struct dma_pool *p, void *vaddr, dma_addr_t addr)
{
	struct lkpi_pool_chunk *c;
	unsigned int i;

	(void)vaddr;
	spin_lock(&p->lock);
	list_for_each_entry(c, &p->chunks, list) {
		if (addr < c->dma || addr >= c->dma + p->alloc)
			continue;
		for (i = 0; i < p->nblocks; i++)
			if (c->dma + c->offsets[i] == addr) {
				__clear_bit(i, c->used);
				c->nfree++;
				break;
			}
		break;
	}
	spin_unlock(&p->lock);
}

void dma_pool_destroy(struct dma_pool *p)
{
	struct lkpi_pool_chunk *c, *tmp;

	if (!p)
		return;
	list_for_each_entry_safe(c, tmp, &p->chunks, list) {
		WARN_ON(c->nfree != p->nblocks);
		dma_free_coherent(p->dev, p->alloc, c->va, c->dma);
		kfree(c);
	}
	kfree(p);
}

static void lkpi_dmam_pool_release(void *p)
{
	dma_pool_destroy(p);
}

struct dma_pool *lkpi_dmam_pool_create(const char *name, struct device *dev, size_t size,
				       size_t align, size_t boundary)
{
	struct dma_pool *p = dma_pool_create(name, dev, size, align, boundary);

	if (p && devm_add_action_or_reset(dev, lkpi_dmam_pool_release, p))
		return NULL;
	return p;
}

void lkpi_dma_exit(void)
{
	WARN_ON(atomic_read(&lkpi_bounce_count));
}

/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_SCATTERLIST_H
#define LKPI_LINUX_SCATTERLIST_H

#include <linux/types.h>
#include <linux/mm.h>
#include <linux/bug.h>
struct scatterlist {
	unsigned long	page_link;	/* struct page *, low bits: chain/end */
	unsigned int	offset;
	unsigned int	length;
	dma_addr_t	dma_address;
	unsigned int	dma_length;
	void		*lkpi_virt;	/* set by sg_set_buf() for non-page memory */
};
struct sg_table { struct scatterlist *sgl; unsigned int nents; unsigned int orig_nents; };
#define SG_CHAIN	0x01UL
#define SG_END		0x02UL
#define SG_PAGE_LINK_MASK (SG_CHAIN | SG_END)
#define sg_is_chain(sg)	((sg)->page_link & SG_CHAIN)
#define sg_is_last(sg)	((sg)->page_link & SG_END)
#define sg_chain_ptr(sg) ((struct scatterlist *)((sg)->page_link & ~SG_PAGE_LINK_MASK))
#define sg_dma_address(sg) ((sg)->dma_address)
#define sg_dma_len(sg) ((sg)->dma_length)
static inline struct page *sg_page(struct scatterlist *sg) { return (struct page *)((sg)->page_link & ~SG_PAGE_LINK_MASK); }
static inline void sg_assign_page(struct scatterlist *sg, struct page *page)
{ sg->page_link = (sg->page_link & SG_PAGE_LINK_MASK) | (unsigned long)page; }
static inline void sg_set_page(struct scatterlist *sg, struct page *page, unsigned int len, unsigned int offset)
{ sg_assign_page(sg, page); sg->lkpi_virt = NULL; sg->offset = offset; sg->length = len; }
static inline void *sg_virt(struct scatterlist *sg)
{ return (u8 *)(sg->lkpi_virt ? sg->lkpi_virt : page_address(sg_page(sg))) + sg->offset; }
void sg_set_buf(struct scatterlist *sg, const void *buf, unsigned int buflen);
static inline void sg_mark_end(struct scatterlist *sg) { sg->page_link |= SG_END; sg->page_link &= ~SG_CHAIN; }
static inline void sg_unmark_end(struct scatterlist *sg) { sg->page_link &= ~SG_END; }
static inline void sg_chain(struct scatterlist *prv, unsigned int prv_nents, struct scatterlist *sgl)
{ prv[prv_nents - 1].offset = 0; prv[prv_nents - 1].length = 0;
  prv[prv_nents - 1].page_link = ((unsigned long)sgl | SG_CHAIN) & ~SG_END; }
static inline struct scatterlist *sg_next(struct scatterlist *sg)
{ if (sg_is_last(sg)) return NULL; sg++; if (unlikely(sg_is_chain(sg))) sg = sg_chain_ptr(sg); return sg; }
#define for_each_sg(sglist, sg, nr, __i) \
	for (__i = 0, sg = (sglist); __i < (nr); __i++, sg = sg_next(sg))
#define for_each_sgtable_sg(sgt, sg, i) for_each_sg((sgt)->sgl, sg, (sgt)->orig_nents, i)
#define for_each_sgtable_dma_sg(sgt, sg, i) for_each_sg((sgt)->sgl, sg, (sgt)->nents, i)
void sg_init_table(struct scatterlist *sgl, unsigned int nents);
void sg_init_one(struct scatterlist *sg, const void *buf, unsigned int buflen);
int sg_nents(struct scatterlist *sg);
int sg_alloc_table(struct sg_table *table, unsigned int nents, gfp_t gfp_mask);
void sg_free_table(struct sg_table *table);
size_t sg_copy_from_buffer(struct scatterlist *sgl, unsigned int nents, const void *buf, size_t buflen);
size_t sg_copy_to_buffer(struct scatterlist *sgl, unsigned int nents, void *buf, size_t buflen);
size_t sg_pcopy_from_buffer(struct scatterlist *sgl, unsigned int nents, const void *buf, size_t buflen, off_t skip);
size_t sg_pcopy_to_buffer(struct scatterlist *sgl, unsigned int nents, void *buf, size_t buflen, off_t skip);
struct scatterlist *sgl_alloc(unsigned long long length, gfp_t gfp, unsigned int *nent_p);
void sgl_free(struct scatterlist *sgl);

#endif

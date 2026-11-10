/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_MM_H
#define LKPI_LINUX_MM_H

#include <linux/types.h>
#include <linux/bitops.h>
#include <linux/gfp_types.h>
#include <linux/err.h>
#include <linux/overflow.h>
#include <linux/atomic.h>
#include <linux/slab.h>
#define PAGE_SHIFT	12
#define PAGE_SIZE	(1UL << PAGE_SHIFT)
#define PAGE_MASK	(~(PAGE_SIZE - 1))
#define PAGE_ALIGN(addr) ALIGN(addr, PAGE_SIZE)
#define PAGE_ALIGNED(addr) IS_ALIGNED((unsigned long)(addr), PAGE_SIZE)
#define offset_in_page(p) ((unsigned long)(p) & ~PAGE_MASK)
#define MAX_PAGE_ORDER 10
/*
 * struct page describes one physically contiguous, page-aligned block
 * from alloc_pages(); "virtual" is its kernel address. Pages handed out
 * by the shim are always mapped (no highmem).
 */
struct page {
	void		*virtual;
	unsigned int	order;
	atomic_t	_refcount;
	unsigned long	private;
	void		*lkpi_head;	/* first page of a compound allocation */
};
struct page *alloc_pages(gfp_t gfp, unsigned int order);
#define alloc_pages_node(nid, gfp, order) alloc_pages(gfp, order)
#define dev_alloc_pages(order) alloc_pages(GFP_ATOMIC | __GFP_COMP | __GFP_NOWARN, order)
#define dev_alloc_page() dev_alloc_pages(0)
static inline struct page *alloc_page(gfp_t gfp) { return alloc_pages(gfp, 0); }
void __free_pages(struct page *page, unsigned int order);
static inline void __free_page(struct page *page) { __free_pages(page, 0); }
unsigned long __get_free_pages(gfp_t gfp, unsigned int order);
static inline unsigned long get_zeroed_page(gfp_t gfp) { return __get_free_pages(gfp | __GFP_ZERO, 0); }
#define __get_free_page(gfp) __get_free_pages(gfp, 0)
void free_pages(unsigned long addr, unsigned int order);
#define free_page(addr) free_pages((addr), 0)
static inline void *page_address(const struct page *page) { return page->virtual; }
#define lowmem_page_address page_address
struct page *virt_to_page(const void *addr);
#define virt_to_head_page virt_to_page
static inline struct page *compound_head(struct page *p) { return p; }
static inline void get_page(struct page *page) { atomic_inc(&page->_refcount); }
void put_page(struct page *page);
static inline int page_ref_count(const struct page *page) { return atomic_read(&page->_refcount); }
static inline int page_count(const struct page *page) { return atomic_read(&page->_refcount); }
static inline void page_ref_inc(struct page *page) { atomic_inc(&page->_refcount); }
static inline bool page_is_pfmemalloc(const struct page *page) { (void)page; return false; }
static inline int page_to_nid(const struct page *page) { (void)page; return 0; }
static inline unsigned int compound_order(struct page *page) { return page->order; }
static inline unsigned int get_order(unsigned long size)
{ return size <= PAGE_SIZE ? 0 : fls((unsigned int)((size - 1) >> PAGE_SHIFT)); }
#define page_size(p) (PAGE_SIZE << (p)->order)
#define nth_page(page, n) ((page) + (n))
unsigned long lkpi_totalram_pages(void);
#define totalram_pages() lkpi_totalram_pages()
static inline void *kmap(struct page *p) { return page_address(p); }
static inline void kunmap(struct page *p) { (void)p; }
static inline void *kmap_local_page(struct page *p) { return page_address(p); }
static inline void kunmap_local(const void *a) { (void)a; }
static inline void *kmap_atomic(struct page *p) { return page_address(p); }
static inline void kunmap_atomic(void *a) { (void)a; }

#endif

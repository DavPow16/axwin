/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_IDR_H
#define LKPI_LINUX_IDR_H

#include <linux/types.h>
#include <linux/gfp.h>
/*
 * Small ID allocator: a growable pointer array. mac80211 keeps a handful of
 * entries (pending TX-status frames, NAN functions); callers hold their own
 * lock, as with the kernel's idr.
 */
struct idr {
	void **slots;
	unsigned int nslots;
	unsigned int base;
	unsigned int next;	/* cyclic hint */
	unsigned int used;	/* entries; storage freed at 0, as the kernel does */
};
#define IDR_INIT(name) { NULL, 0, 0, 0, 0 }
#define DEFINE_IDR(name) struct idr name = IDR_INIT(name)
static inline void idr_init(struct idr *idr) { *idr = (struct idr)IDR_INIT(*idr); }
static inline void idr_init_base(struct idr *idr, int base) { idr_init(idr); idr->base = base; }
int idr_alloc(struct idr *idr, void *ptr, int start, int end, gfp_t gfp);
int idr_alloc_cyclic(struct idr *idr, void *ptr, int start, int end, gfp_t gfp);
void *idr_find(const struct idr *idr, unsigned long id);
void *idr_remove(struct idr *idr, unsigned long id);
void *idr_replace(struct idr *idr, void *ptr, unsigned long id);
void *idr_get_next(const struct idr *idr, int *nextid);
int idr_for_each(const struct idr *idr, int (*fn)(int id, void *p, void *data), void *data);
void idr_destroy(struct idr *idr);
static inline bool idr_is_empty(const struct idr *idr)
{ int id = 0; return idr_get_next(idr, &id) == NULL; }
#define idr_for_each_entry(idr, entry, id) \
	for ((id) = 0; ((entry) = idr_get_next(idr, &(id))) != NULL; (id) += 1U)

struct ida { struct idr idr; };
#define DEFINE_IDA(name) struct ida name = { IDR_INIT(name) }
static inline void ida_init(struct ida *ida) { idr_init(&ida->idr); }
int ida_alloc_range(struct ida *ida, unsigned int min, unsigned int max, gfp_t gfp);
void ida_free(struct ida *ida, unsigned int id);
static inline int ida_alloc(struct ida *ida, gfp_t gfp) { return ida_alloc_range(ida, 0, ~0U >> 1, gfp); }
static inline void ida_destroy(struct ida *ida) { idr_destroy(&ida->idr); }

#endif

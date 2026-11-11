// SPDX-License-Identifier: GPL-2.0-only
/* idr/ida: growable pointer array (see linux/idr.h). */
#include <linux/kernel.h>
#include <linux/slab.h>
#include <linux/idr.h>
#include <linux/wait.h>
#include <linux/errno.h>

/* shared by wait_var_event()/wake_up_var() (linux/wait_bit.h) */
DECLARE_WAIT_QUEUE_HEAD(lkpi_var_waitq);

static int idr_grow(struct idr *idr, unsigned int need, gfp_t gfp)
{
	unsigned int n = idr->nslots ? idr->nslots : 16;
	void **s;

	while (n < need)
		n *= 2;
	if (n == idr->nslots)
		return 0;
	s = krealloc(idr->slots, n * sizeof(*s), gfp);
	if (!s)
		return -ENOMEM;
	memset(s + idr->nslots, 0, (n - idr->nslots) * sizeof(*s));
	idr->slots = s;
	idr->nslots = n;
	return 0;
}

static int idr_alloc_from(struct idr *idr, void *ptr, unsigned int from,
			  unsigned int start, unsigned int end, gfp_t gfp)
{
	unsigned int id;

	for (id = from; id < end; id++) {
		unsigned int i = id - idr->base;

		if (i >= idr->nslots) {
			if (idr_grow(idr, i + 1, gfp))
				return -ENOMEM;
		}
		if (!idr->slots[i]) {
			idr->slots[i] = ptr;
			idr->used++;
			return id;
		}
	}
	(void)start;
	return -ENOSPC;
}

int idr_alloc(struct idr *idr, void *ptr, int start, int end, gfp_t gfp)
{
	unsigned int s = max_t(int, start, idr->base);
	unsigned int e = end <= 0 ? (unsigned int)INT_MAX : (unsigned int)end;

	if (WARN_ON(start < 0 || !ptr))
		return -EINVAL;
	return idr_alloc_from(idr, ptr, s, s, e, gfp);
}

int idr_alloc_cyclic(struct idr *idr, void *ptr, int start, int end, gfp_t gfp)
{
	unsigned int s = max_t(int, start, idr->base);
	unsigned int e = end <= 0 ? (unsigned int)INT_MAX : (unsigned int)end;
	unsigned int from = clamp_t(unsigned int, idr->next, s, e);
	int id;

	id = idr_alloc_from(idr, ptr, from, s, e, gfp);
	if (id == -ENOSPC && from > s)
		id = idr_alloc_from(idr, ptr, s, s, from, gfp);
	if (id >= 0)
		idr->next = id + 1;
	return id;
}

void *idr_find(const struct idr *idr, unsigned long id)
{
	if (id < idr->base || id - idr->base >= idr->nslots)
		return NULL;
	return idr->slots[id - idr->base];
}

void *idr_remove(struct idr *idr, unsigned long id)
{
	void *p = idr_find(idr, id);

	if (p) {
		idr->slots[id - idr->base] = NULL;
		if (!--idr->used)
			idr_destroy(idr);	/* nothing left: drop the storage */
	}
	return p;
}

void *idr_replace(struct idr *idr, void *ptr, unsigned long id)
{
	void *p = idr_find(idr, id);

	if (!p)
		return ERR_PTR(-ENOENT);
	idr->slots[id - idr->base] = ptr;
	return p;
}

void *idr_get_next(const struct idr *idr, int *nextid)
{
	unsigned int id = max_t(int, *nextid, idr->base);

	for (; id - idr->base < idr->nslots; id++) {
		void *p = idr->slots[id - idr->base];

		if (p) {
			*nextid = id;
			return p;
		}
	}
	return NULL;
}

int idr_for_each(const struct idr *idr, int (*fn)(int id, void *p, void *data), void *data)
{
	unsigned int i;

	for (i = 0; i < idr->nslots; i++) {
		if (idr->slots[i]) {
			int ret = fn(i + idr->base, idr->slots[i], data);

			if (ret)
				return ret;
		}
	}
	return 0;
}

void idr_destroy(struct idr *idr)
{
	kfree(idr->slots);
	idr->slots = NULL;
	idr->nslots = 0;
	idr->used = 0;
}

#define IDA_PRESENT ((void *)1)

int ida_alloc_range(struct ida *ida, unsigned int min, unsigned int max, gfp_t gfp)
{
	unsigned int e = max >= (unsigned int)INT_MAX ? (unsigned int)INT_MAX : max + 1;

	return idr_alloc_from(&ida->idr, IDA_PRESENT, min, min, e, gfp);
}

void ida_free(struct ida *ida, unsigned int id)
{
	WARN_ON(!idr_remove(&ida->idr, id));
}

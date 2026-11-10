/*
 * Memory: kmalloc family, pages, per-CPU areas, kmem_cache, devres.
 * Backed by NT non-paged pool and contiguous memory (lkpi_os_*).
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <linux/kernel.h>
#include <linux/slab.h>
#include <linux/mm.h>
#include <linux/percpu.h>
#include <linux/cache.h>
#include <linux/cpumask.h>
#include <linux/device.h>
#include <linux/spinlock.h>
#include <linux/list.h>
#include <linux/errno.h>
#include <lkpi/os.h>

/* ---- kmalloc: pool block with an 8-byte size header ---- */

#define LKPI_KM_MAGIC 0x6b6d616cU	/* "lamk" */

struct lkpi_km_hdr {
	u32 size;
	u32 magic;
};

void *lkpi_kmalloc(size_t size, gfp_t flags)
{
	struct lkpi_km_hdr *h;

	if (size > KMALLOC_MAX_SIZE * 16)
		return NULL;
	h = lkpi_os_pool_alloc(size + sizeof(*h));
	if (!h) {
		if (!(flags & __GFP_NOWARN))
			pr_warn("kmalloc(%zu) failed\n", size);
		return NULL;
	}
	h->size = size;
	h->magic = LKPI_KM_MAGIC;
	if (flags & __GFP_ZERO)
		memset(h + 1, 0, size);
	return h + 1;
}

void kfree(const void *p)
{
	struct lkpi_km_hdr *h;

	if (ZERO_OR_NULL_PTR(p))
		return;
	h = (struct lkpi_km_hdr *)((uintptr_t)p - sizeof(*h));
	if (WARN_ON(h->magic != LKPI_KM_MAGIC))
		return;		/* not ours or corrupted: leak rather than crash */
	h->magic = 0;
	lkpi_os_pool_free(h);
}

size_t ksize(const void *p)
{
	if (ZERO_OR_NULL_PTR(p))
		return 0;
	return ((const struct lkpi_km_hdr *)((uintptr_t)p - sizeof(struct lkpi_km_hdr)))->size;
}

void *krealloc(const void *p, size_t new_size, gfp_t flags)
{
	size_t old;
	void *n;

	if (!new_size) {
		kfree(p);
		return ZERO_SIZE_PTR;
	}
	old = ksize(p);
	if (p && old >= new_size) {
		if ((flags & __GFP_ZERO) && old > new_size)
			memset((u8 *)p + new_size, 0, old - new_size);
		return (void *)p;
	}
	n = kmalloc(new_size, flags & ~__GFP_ZERO);
	if (!n)
		return NULL;
	if (p)
		memcpy(n, p, old);
	if (flags & __GFP_ZERO)
		memset((u8 *)n + old, 0, new_size - old);
	kfree(p);
	return n;
}

/* ---- pages ---- */

static DEFINE_SPINLOCK(lkpi_pages_lock);
static LIST_HEAD(lkpi_pages);

struct lkpi_page_rec {
	struct list_head list;
	struct page page;
	size_t bytes;
	bool contig;
};

struct page *alloc_pages(gfp_t gfp, unsigned int order)
{
	struct lkpi_page_rec *r;
	size_t bytes = PAGE_SIZE << order;
	void *va;

	r = kzalloc(sizeof(*r), gfp);
	if (!r)
		return NULL;
	if (order == 0) {
		/* pool blocks >= PAGE_SIZE are page aligned: one physical page */
		va = lkpi_os_pool_alloc(PAGE_SIZE);
	} else {
		va = lkpi_os_contig_alloc(bytes, ~0ULL);
		r->contig = true;
	}
	if (!va) {
		kfree(r);
		return NULL;
	}
	if (gfp & __GFP_ZERO)
		memset(va, 0, bytes);
	r->bytes = bytes;
	r->page.virtual = va;
	r->page.order = order;
	atomic_set(&r->page._refcount, 1);
	spin_lock(&lkpi_pages_lock);
	list_add(&r->list, &lkpi_pages);
	spin_unlock(&lkpi_pages_lock);
	return &r->page;
}

void put_page(struct page *page)
{
	struct lkpi_page_rec *r = container_of(page, struct lkpi_page_rec, page);

	if (!atomic_dec_and_test(&page->_refcount))
		return;
	spin_lock(&lkpi_pages_lock);
	list_del(&r->list);
	spin_unlock(&lkpi_pages_lock);
	if (r->contig)
		lkpi_os_contig_free(page->virtual, r->bytes);
	else
		lkpi_os_pool_free(page->virtual);
	kfree(r);
}

void __free_pages(struct page *page, unsigned int order)
{
	(void)order;
	if (page)
		put_page(page);
}

struct page *virt_to_page(const void *addr)
{
	struct lkpi_page_rec *r;
	struct page *found = NULL;

	spin_lock(&lkpi_pages_lock);
	list_for_each_entry(r, &lkpi_pages, list) {
		if ((const u8 *)addr >= (u8 *)r->page.virtual &&
		    (const u8 *)addr < (u8 *)r->page.virtual + r->bytes) {
			found = &r->page;
			break;
		}
	}
	spin_unlock(&lkpi_pages_lock);
	WARN_ON(!found);
	return found;
}

unsigned long __get_free_pages(gfp_t gfp, unsigned int order)
{
	struct page *p = alloc_pages(gfp, order);

	return p ? (unsigned long)page_address(p) : 0;
}

void free_pages(unsigned long addr, unsigned int order)
{
	if (addr)
		__free_pages(virt_to_page((void *)addr), order);
}

unsigned long lkpi_totalram_pages(void)
{
	return lkpi_os_total_pages();
}

/* ---- per-CPU ---- */

struct lkpi_percpu_hdr {
	size_t stride;
	void *raw;
};

void *lkpi_alloc_percpu(size_t size, size_t align, gfp_t gfp)
{
	size_t stride = ALIGN(size, max_t(size_t, align, SMP_CACHE_BYTES));
	size_t total = sizeof(struct lkpi_percpu_hdr) + SMP_CACHE_BYTES + stride * lkpi_num_cpus;
	struct lkpi_percpu_hdr *h;
	u8 *raw, *base;

	raw = kzalloc(total, gfp);
	if (!raw)
		return NULL;
	base = PTR_ALIGN(raw + sizeof(*h), SMP_CACHE_BYTES);
	h = (struct lkpi_percpu_hdr *)base - 1;
	h->stride = stride;
	h->raw = raw;
	return base;
}

void free_percpu(void *p)
{
	if (p)
		kfree(((struct lkpi_percpu_hdr *)p - 1)->raw);
}

void *lkpi_per_cpu_ptr(void *p, int cpu)
{
	return (u8 *)p + ((struct lkpi_percpu_hdr *)p - 1)->stride * cpu;
}

/* ---- kmem_cache ---- */

struct kmem_cache {
	const char *name;
	unsigned int size, align;
	void (*ctor)(void *);
};

struct kmem_cache *kmem_cache_create(const char *name, unsigned int size, unsigned int align,
				     slab_flags_t flags, void (*ctor)(void *))
{
	struct kmem_cache *s = kzalloc(sizeof(*s), GFP_KERNEL);

	if (!s)
		return NULL;
	if (flags & SLAB_HWCACHE_ALIGN)
		align = max_t(unsigned int, align, SMP_CACHE_BYTES);
	s->name = name;
	s->size = size;
	s->align = max_t(unsigned int, align, 8);
	s->ctor = ctor;
	return s;
}

void kmem_cache_destroy(struct kmem_cache *s)
{
	kfree(s);
}

void *kmem_cache_alloc(struct kmem_cache *s, gfp_t flags)
{
	u8 *raw, *obj;

	raw = kmalloc(s->size + s->align + sizeof(void *), flags);
	if (!raw)
		return NULL;
	obj = PTR_ALIGN(raw + sizeof(void *), s->align);
	((void **)obj)[-1] = raw;
	if (s->ctor)
		s->ctor(obj);
	return obj;
}

void kmem_cache_free(struct kmem_cache *s, void *obj)
{
	(void)s;
	if (obj)
		kfree(((void **)obj)[-1]);
}

/* ---- devres ---- */

struct lkpi_devres {
	struct list_head list;
	void (*action)(void *);		/* NULL: plain devm_kmalloc block */
	void *data;
	u8 mem[] __aligned(8);
};

static void lkpi_devres_add(struct device *dev, struct lkpi_devres *dr)
{
	unsigned long flags;

	spin_lock_irqsave(&dev->devres_lock, flags);
	if (!dev->devres_head.next)
		INIT_LIST_HEAD(&dev->devres_head);
	list_add_tail(&dr->list, &dev->devres_head);
	spin_unlock_irqrestore(&dev->devres_lock, flags);
}

void *devm_kmalloc(struct device *dev, size_t size, gfp_t gfp)
{
	struct lkpi_devres *dr = kmalloc(sizeof(*dr) + size, gfp);

	if (!dr)
		return NULL;
	dr->action = NULL;
	dr->data = dr->mem;
	lkpi_devres_add(dev, dr);
	return dr->mem;
}

void devm_kfree(struct device *dev, const void *p)
{
	struct lkpi_devres *dr, *found = NULL;
	unsigned long flags;

	if (!p)
		return;
	spin_lock_irqsave(&dev->devres_lock, flags);
	if (dev->devres_head.next) {
		list_for_each_entry(dr, &dev->devres_head, list) {
			if (!dr->action && dr->data == p) {
				list_del(&dr->list);
				found = dr;
				break;
			}
		}
	}
	spin_unlock_irqrestore(&dev->devres_lock, flags);
	kfree(found);
}

int devm_add_action(struct device *dev, void (*action)(void *), void *data)
{
	struct lkpi_devres *dr = kmalloc(sizeof(*dr), GFP_KERNEL);

	if (!dr)
		return -ENOMEM;
	dr->action = action;
	dr->data = data;
	lkpi_devres_add(dev, dr);
	return 0;
}

void lkpi_devres_release_all(struct device *dev)
{
	struct lkpi_devres *dr;
	unsigned long flags;

	for (;;) {
		spin_lock_irqsave(&dev->devres_lock, flags);
		if (!dev->devres_head.next || list_empty(&dev->devres_head)) {
			spin_unlock_irqrestore(&dev->devres_lock, flags);
			return;
		}
		dr = list_last_entry(&dev->devres_head, struct lkpi_devres, list);
		list_del(&dr->list);
		spin_unlock_irqrestore(&dev->devres_lock, flags);
		if (dr->action)
			dr->action(dr->data);
		kfree(dr);
	}
}

char *devm_kasprintf(struct device *dev, gfp_t gfp, const char *fmt, ...)
{
	va_list ap, aq;
	int len;
	char *p;

	va_start(ap, fmt);
	va_copy(aq, ap);
	len = vsnprintf(NULL, 0, fmt, aq);
	va_end(aq);
	p = devm_kmalloc(dev, len + 1, gfp);
	if (p)
		vsnprintf(p, len + 1, fmt, ap);
	va_end(ap);
	return p;
}

char *devm_kstrdup(struct device *dev, const char *s, gfp_t gfp)
{
	size_t len;
	char *p;

	if (!s)
		return NULL;
	len = strlen(s) + 1;
	p = devm_kmalloc(dev, len, gfp);
	if (p)
		memcpy(p, s, len);
	return p;
}

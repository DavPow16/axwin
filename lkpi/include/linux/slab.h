/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_SLAB_H
#define LKPI_LINUX_SLAB_H

#include <linux/types.h>
#include <linux/stddef.h>
#include <linux/string.h>
#include <linux/gfp_types.h>
#include <linux/gfp.h>
#include <linux/overflow.h>
#include <linux/cleanup.h>
#include <linux/err.h>
#include <linux/alloc_tag.h>
#ifndef NUMA_NO_NODE
#define NUMA_NO_NODE (-1)
#endif
/* Non-paged pool allocator (lkpi/src/mem.c). */
void *lkpi_kmalloc(size_t size, gfp_t flags) __malloc __alloc_size(1);
void kfree(const void *objp);
size_t ksize(const void *objp);
void *krealloc(const void *p, size_t new_size, gfp_t flags) __realloc_size(2);
static inline void *kmalloc(size_t size, gfp_t flags) { return lkpi_kmalloc(size, flags); }
static inline void *kzalloc(size_t size, gfp_t flags) { return lkpi_kmalloc(size, flags | __GFP_ZERO); }
#define kmalloc_noprof kmalloc
#define kzalloc_noprof kzalloc
#define kmalloc_node(s, f, n) kmalloc(s, f)
#define kzalloc_node(s, f, n) kzalloc(s, f)
#define kmalloc_track_caller kmalloc
static inline void *kmalloc_array(size_t n, size_t size, gfp_t flags)
{ size_t bytes; if (unlikely(check_mul_overflow(n, size, &bytes))) return NULL; return kmalloc(bytes, flags); }
static inline void *kcalloc(size_t n, size_t size, gfp_t flags) { return kmalloc_array(n, size, flags | __GFP_ZERO); }
static inline void *krealloc_array(void *p, size_t new_n, size_t new_size, gfp_t flags)
{ size_t bytes; if (unlikely(check_mul_overflow(new_n, new_size, &bytes))) return NULL; return krealloc(p, bytes, flags); }
#define kvmalloc kmalloc
#define kvmalloc_node_align_noprof(size, align, gfp, node) kmalloc(size, gfp)
#define kvzalloc kzalloc
#define kvcalloc kcalloc
#define kvmalloc_array kmalloc_array
#define kvrealloc krealloc
#define kvfree kfree
#define kvfree_atomic kfree	/* ExFreePool is fine at DISPATCH_LEVEL */
#define kvmemdup kmemdup
static inline void kfree_sensitive(const void *p) { if (p) { memzero_explicit((void *)p, ksize(p)); kfree(p); } }
#define kvfree_sensitive(p, len) kfree_sensitive(p)
#define __alloc_objs(KMALLOC, GFP, TYPE, COUNT)				\
({									\
	const size_t __obj_size = size_mul(sizeof(TYPE), COUNT);	\
	(TYPE *)KMALLOC(__obj_size, GFP);				\
})
#define __alloc_flex(KMALLOC, GFP, TYPE, FAM, COUNT)			\
({									\
	const size_t __count = (COUNT);					\
	const size_t __obj_size = struct_size_t(TYPE, FAM, __count);	\
	TYPE *__obj_ptr = KMALLOC(__obj_size, GFP);			\
	if (__obj_ptr)							\
		__set_flex_counter(__obj_ptr->FAM, __count);		\
	__obj_ptr;							\
})
#define kmalloc_obj(V, ...)  __alloc_objs(kmalloc, default_gfp(__VA_ARGS__), typeof(V), 1)
#define kmalloc_objs(V, C, ...) __alloc_objs(kmalloc, default_gfp(__VA_ARGS__), typeof(V), C)
#define kmalloc_flex(V, F, C, ...) __alloc_flex(kmalloc, default_gfp(__VA_ARGS__), typeof(V), F, C)
#define kzalloc_obj(P, ...) __alloc_objs(kzalloc, default_gfp(__VA_ARGS__), typeof(P), 1)
#define kzalloc_objs(P, C, ...) __alloc_objs(kzalloc, default_gfp(__VA_ARGS__), typeof(P), C)
#define kzalloc_flex(P, F, C, ...) __alloc_flex(kzalloc, default_gfp(__VA_ARGS__), typeof(P), F, C)
#define kvmalloc_obj kmalloc_obj
#define kvmalloc_objs kmalloc_objs
#define kvmalloc_flex kmalloc_flex
#define kvzalloc_obj kzalloc_obj
#define kvzalloc_objs kzalloc_objs
#define kvzalloc_flex kzalloc_flex
/* kmem_cache: thin wrapper over kmalloc of a fixed size */
struct kmem_cache;
#define SLAB_HWCACHE_ALIGN 0x2000u
#define SLAB_PANIC 0x40000u
#define SLAB_ACCOUNT 0x4000000u
struct kmem_cache *kmem_cache_create(const char *name, unsigned int size, unsigned int align,
				     slab_flags_t flags, void (*ctor)(void *));
#define KMEM_CACHE(__struct, __flags) \
	kmem_cache_create(#__struct, sizeof(struct __struct), __alignof__(struct __struct), (__flags), NULL)
void kmem_cache_destroy(struct kmem_cache *s);
void *kmem_cache_alloc(struct kmem_cache *s, gfp_t flags);
static inline void *kmem_cache_zalloc(struct kmem_cache *s, gfp_t f) { return kmem_cache_alloc(s, f | __GFP_ZERO); }
void kmem_cache_free(struct kmem_cache *s, void *objp);
DEFINE_FREE(kfree, void *, if (!IS_ERR_OR_NULL(_T)) kfree(_T))
DEFINE_FREE(kvfree, void *, if (!IS_ERR_OR_NULL(_T)) kvfree(_T))
#define ZERO_SIZE_PTR ((void *)16)
#define ZERO_OR_NULL_PTR(x) ((unsigned long)(x) <= (unsigned long)ZERO_SIZE_PTR)
#define KMALLOC_MAX_SIZE (4UL << 20)
#include <linux/string.h>

#endif

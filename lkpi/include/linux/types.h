/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _LINUX_TYPES_H
#define _LINUX_TYPES_H

#include <linux/compiler.h>

typedef signed char		__s8;
typedef unsigned char		__u8;
typedef signed short		__s16;
typedef unsigned short		__u16;
typedef signed int		__s32;
typedef unsigned int		__u32;
typedef signed long long	__s64;
typedef unsigned long long	__u64;
typedef __s8 s8;   typedef __u8 u8;
typedef __s16 s16; typedef __u16 u16;
typedef __s32 s32; typedef __u32 u32;
typedef __s64 s64; typedef __u64 u64;

typedef __u16 __le16; typedef __u16 __be16;
typedef __u32 __le32; typedef __u32 __be32;
typedef __u64 __le64; typedef __u64 __be64;
typedef __u16 __sum16;
typedef __u32 __wsum;
typedef unsigned __poll_t;

#ifndef __cplusplus
typedef _Bool bool;
enum { false = 0, true = 1 };
#endif

typedef long			__kernel_long_t;
typedef unsigned long		__kernel_ulong_t;
typedef __kernel_long_t		__kernel_off_t;
typedef __kernel_off_t		off_t;
typedef __SIZE_TYPE__		size_t;
typedef __PTRDIFF_TYPE__	ptrdiff_t;
typedef int			ssize_t;
typedef unsigned long		uintptr_t;
typedef long			intptr_t;
typedef long long		loff_t;
typedef int			pid_t;
typedef unsigned int		gfp_t;
typedef unsigned int		slab_flags_t;
typedef unsigned int		fmode_t;
typedef unsigned short		umode_t;
typedef long			time_t;
typedef s64			time64_t;
typedef s64			ktime_t;
typedef unsigned long		irq_hw_number_t;

typedef unsigned char		u_char;
typedef unsigned short		u_short;
typedef unsigned int		u_int;
typedef unsigned long		u_long;
typedef unsigned char		unchar;
typedef unsigned short		ushort;
typedef unsigned int		uint;
typedef unsigned long		ulong;
typedef u8  uint8_t;  typedef s8  int8_t;
typedef u16 uint16_t; typedef s16 int16_t;
typedef u32 uint32_t; typedef s32 int32_t;
typedef u64 uint64_t; typedef s64 int64_t;

/* 64-bit bus addresses even on 32-bit Windows (PAE, 64-bit capable NICs). */
typedef u64 phys_addr_t;
typedef u64 dma_addr_t;
typedef u64 resource_size_t;

#define DECLARE_BITMAP(name, bits) \
	unsigned long name[((bits) + 8 * sizeof(long) - 1) / (8 * sizeof(long))]

typedef struct { int counter; } atomic_t;
/* 8-aligned so GCC can inline cmpxchg8b instead of calling libatomic */
typedef struct { s64 __attribute__((aligned(8))) counter; } atomic64_t;
typedef atomic_t atomic_long_t;

struct list_head { struct list_head *next, *prev; };
struct hlist_head { struct hlist_node *first; };
struct hlist_node { struct hlist_node *next, **pprev; };

typedef int (*cmp_r_func_t)(const void *a, const void *b, const void *priv);
typedef int (*cmp_func_t)(const void *a, const void *b);
typedef void (*swap_r_func_t)(void *a, void *b, int size, const void *priv);
typedef void (*swap_func_t)(void *a, void *b, int size);

struct callback_head {
	struct callback_head *next;
	void (*func)(struct callback_head *head);
} __attribute__((aligned(sizeof(void *))));
#define rcu_head callback_head
typedef void (*rcu_callback_t)(struct rcu_head *head);

#include <linux/export.h>

#endif

/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_ATOMIC_H
#define LKPI_LINUX_ATOMIC_H

#include <linux/types.h>
#include <linux/compiler.h>
#include <asm/barrier.h>
#define ATOMIC_INIT(i) { (i) }
#define ATOMIC64_INIT(i) { (i) }
#define ATOMIC_LONG_INIT(i) ATOMIC_INIT(i)
#define __LKPI_ATOMIC_OPS(pfx, atype, ctype)							\
static inline ctype pfx##_read(const atype *v) { return __atomic_load_n(&v->counter, __ATOMIC_RELAXED); } \
static inline void pfx##_set(atype *v, ctype i) { __atomic_store_n(&v->counter, i, __ATOMIC_RELAXED); } \
static inline ctype pfx##_read_acquire(const atype *v) { return __atomic_load_n(&v->counter, __ATOMIC_ACQUIRE); } \
static inline void pfx##_set_release(atype *v, ctype i) { __atomic_store_n(&v->counter, i, __ATOMIC_RELEASE); } \
static inline void pfx##_add(ctype i, atype *v) { __atomic_fetch_add(&v->counter, i, __ATOMIC_SEQ_CST); } \
static inline void pfx##_sub(ctype i, atype *v) { __atomic_fetch_sub(&v->counter, i, __ATOMIC_SEQ_CST); } \
static inline void pfx##_inc(atype *v) { pfx##_add(1, v); }					\
static inline void pfx##_dec(atype *v) { pfx##_sub(1, v); }					\
static inline ctype pfx##_add_return(ctype i, atype *v) { return __atomic_add_fetch(&v->counter, i, __ATOMIC_SEQ_CST); } \
static inline ctype pfx##_sub_return(ctype i, atype *v) { return __atomic_sub_fetch(&v->counter, i, __ATOMIC_SEQ_CST); } \
static inline ctype pfx##_fetch_add(ctype i, atype *v) { return __atomic_fetch_add(&v->counter, i, __ATOMIC_SEQ_CST); } \
static inline ctype pfx##_fetch_sub(ctype i, atype *v) { return __atomic_fetch_sub(&v->counter, i, __ATOMIC_SEQ_CST); } \
static inline ctype pfx##_fetch_or(ctype i, atype *v) { return __atomic_fetch_or(&v->counter, i, __ATOMIC_SEQ_CST); } \
static inline ctype pfx##_fetch_and(ctype i, atype *v) { return __atomic_fetch_and(&v->counter, i, __ATOMIC_SEQ_CST); } \
static inline void pfx##_or(ctype i, atype *v) { __atomic_fetch_or(&v->counter, i, __ATOMIC_SEQ_CST); } \
static inline void pfx##_and(ctype i, atype *v) { __atomic_fetch_and(&v->counter, i, __ATOMIC_SEQ_CST); } \
static inline void pfx##_andnot(ctype i, atype *v) { __atomic_fetch_and(&v->counter, ~i, __ATOMIC_SEQ_CST); } \
static inline ctype pfx##_inc_return(atype *v) { return pfx##_add_return(1, v); }		\
static inline ctype pfx##_dec_return(atype *v) { return pfx##_sub_return(1, v); }		\
static inline bool pfx##_dec_and_test(atype *v) { return pfx##_dec_return(v) == 0; }		\
static inline bool pfx##_inc_and_test(atype *v) { return pfx##_inc_return(v) == 0; }		\
static inline bool pfx##_sub_and_test(ctype i, atype *v) { return pfx##_sub_return(i, v) == 0; } \
static inline ctype pfx##_xchg(atype *v, ctype n) { return __atomic_exchange_n(&v->counter, n, __ATOMIC_SEQ_CST); } \
static inline ctype pfx##_cmpxchg(atype *v, ctype o, ctype n)					\
{ __atomic_compare_exchange_n(&v->counter, &o, n, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); return o; } \
static inline bool pfx##_try_cmpxchg(atype *v, ctype *o, ctype n)				\
{ return __atomic_compare_exchange_n(&v->counter, o, n, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); } \
static inline ctype pfx##_fetch_add_unless(atype *v, ctype a, ctype u)				\
{ ctype c = pfx##_read(v); do { if (c == u) break; } while (!pfx##_try_cmpxchg(v, &c, c + a)); return c; } \
static inline bool pfx##_add_unless(atype *v, ctype a, ctype u) { return pfx##_fetch_add_unless(v, a, u) != u; } \
static inline bool pfx##_inc_not_zero(atype *v) { return pfx##_add_unless(v, 1, 0); }
__LKPI_ATOMIC_OPS(atomic, atomic_t, int)
__LKPI_ATOMIC_OPS(atomic64, atomic64_t, s64)
static inline int atomic_dec_if_positive(atomic_t *v)
{ int c = atomic_read(v), d; do { d = c - 1; if (unlikely(d < 0)) break; } while (!atomic_try_cmpxchg(v, &c, d)); return d; }
#define atomic_long_read atomic_read
#define atomic_long_set atomic_set
#define atomic_long_inc atomic_inc
#define atomic_long_dec atomic_dec
#define atomic_long_add atomic_add
#define atomic_long_sub atomic_sub
#define atomic_long_inc_return atomic_inc_return
#define atomic_long_dec_return atomic_dec_return
#define atomic_long_xchg atomic_xchg
#define atomic_long_cmpxchg atomic_cmpxchg
#define atomic_long_or atomic_or
#define atomic_long_andnot atomic_andnot
#define atomic_long_fetch_or atomic_fetch_or
#define xchg(ptr, v) __atomic_exchange_n((ptr), (v), __ATOMIC_SEQ_CST)
#define cmpxchg(ptr, o, n) ({ typeof(*(ptr)) __o = (o); \
	__atomic_compare_exchange_n((ptr), &__o, (n), false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); __o; })
#define try_cmpxchg(ptr, op, n) \
	__atomic_compare_exchange_n((ptr), (op), (n), false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)
#define cmpxchg_relaxed cmpxchg
#define xchg_relaxed xchg

#endif

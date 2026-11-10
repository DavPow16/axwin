/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef __LINUX_COMPILER_H
#define __LINUX_COMPILER_H

#include <linux/compiler_types.h>

#define likely(x)	__builtin_expect(!!(x), 1)
#define unlikely(x)	__builtin_expect(!!(x), 0)
#define likely_notrace(x)	likely(x)
#define unlikely_notrace(x)	unlikely(x)

#define barrier()		__asm__ __volatile__("" : : : "memory")
#define barrier_data(ptr)	__asm__ __volatile__("" : : "r"(ptr) : "memory")
#define barrier_before_unreachable() barrier()
#define unreachable()		__builtin_unreachable()
#define prevent_tail_call_optimization() barrier()

#define RELOC_HIDE(ptr, off) ((typeof(ptr))((unsigned long)(ptr) + (off)))
#define absolute_pointer(val)	RELOC_HIDE((void *)(val), 0)
#define OPTIMIZER_HIDE_VAR(var)	__asm__ ("" : "=r" (var) : "0" (var))

#define __UNIQUE_ID(name) \
	__PASTE(__UNIQUE_ID_, __PASTE(name, __PASTE(_, __COUNTER__)))

#define data_race(expr) ({ __auto_type __v = (expr); __v; })

#define __BUILD_BUG_ON_ZERO_MSG(e, msg, ...) \
	((int)sizeof(struct {_Static_assert(!(e), msg);}))
#define __is_array(a)		(!__same_type((a), &(a)[0]))
#define __must_be_array(a)	__BUILD_BUG_ON_ZERO_MSG(!__is_array(a), \
							"must be array")
#define __is_byte_array(a)	(__is_array(a) && sizeof((a)[0]) == 1)
#define __must_be_byte_array(a)	__BUILD_BUG_ON_ZERO_MSG(!__is_byte_array(a), \
							"must be byte array")
#define __is_cstr(a)		(1)
#define __is_noncstr(a)		(1)
#define __must_be_cstr(p)	0
#define __must_be_noncstr(p)	0

#define ___ADDRESSABLE(sym, __attrs) \
	static void * __used __attrs __UNIQUE_ID(__PASTE(__addressable_,sym)) = (void *)(unsigned long)&sym;
#define __ADDRESSABLE(sym)	___ADDRESSABLE(sym, )
#define ASSERT_STATIC_STORAGE(name)

#define __is_constexpr(x) \
	(sizeof(int) == sizeof(*(8 ? ((void *)((long)(x) * 0l)) : (int *)8)))
#define is_signed_type(type) (((type)(-1)) < (__force type)1)
#define is_unsigned_type(type) (!is_signed_type(type))
#define statically_true(x) (__builtin_constant_p(x) && (x))
#define const_true(x) __builtin_choose_expr(__is_constexpr(x), x, 0)

/* READ_ONCE / WRITE_ONCE: volatile accesses (x86 needs no barriers) */
#define __READ_ONCE(x)	(*(const volatile __unqual_scalar_typeof(x) *)&(x))
#define READ_ONCE(x)	({ __unqual_scalar_typeof(x) __x = __READ_ONCE(x); (typeof(x))__x; })
#define __WRITE_ONCE(x, val) \
	do { *(volatile typeof(x) *)&(x) = (val); } while (0)
#define WRITE_ONCE(x, val)	__WRITE_ONCE(x, val)

#endif

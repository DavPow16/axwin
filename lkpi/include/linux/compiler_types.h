/*
 * Compiler annotations used throughout kernel code, reduced to what GCC
 * on mingw-w64 needs. Static-analysis annotations (sparse, context
 * analysis, sanitizers) all compile away.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef __LINUX_COMPILER_TYPES_H
#define __LINUX_COMPILER_TYPES_H

#include <linux/compiler_attributes.h>

/* mingw's "printf" format means MS printf; kernel code uses GNU formats. */
#undef __printf
#undef __scanf
#define __printf(a, b)	__attribute__((__format__(gnu_printf, a, b)))
#define __scanf(a, b)	__attribute__((__format__(gnu_scanf, a, b)))

#define ___PASTE(a, b) a##b
#define __PASTE(a, b) ___PASTE(a, b)

#define auto __auto_type

/* sparse address spaces / checks */
#define __kernel
#define __user
#define __iomem
#define __percpu
#define __rcu
#define __private
#define __force
#define __nocast
#define __safe
#define __bitwise
#define __chk_user_ptr(x)	((void)0)
#define __chk_io_ptr(x)		((void)0)
#define ACCESS_PRIVATE(p, member) ((p)->member)
#define __data_racy
#define BTF_TYPE_TAG(value)

/* lock context annotations (sparse + clang context analysis) */
#define __must_hold(...)
#define __must_hold_shared(...)
#define __must_not_hold(...)
#define __acquires(...)
#define __releases(...)
#define __acquires_shared(...)
#define __releases_shared(...)
#define __cond_acquires(...)
#define __cond_acquires_shared(...)
#define __cond_releases(...)
#define __acquire(x)		((void)0)
#define __release(x)		((void)0)
#define __acquire_shared(x)	((void)0)
#define __release_shared(x)	((void)0)
#define __acquire_ret(call, ...)	(call)
#define __acquire_shared_ret(call, ...)	(call)
#define __acquires_ret
#define __acquires_shared_ret
#define __cond_lock(x, c)	(c)
#define __cond_lock_shared(x, c) (c)
#define __guarded_by(...)
#define __pt_guarded_by(...)
#define __no_context_analysis
#define __context_unsafe(...)
#define context_unsafe(...)	({ __VA_ARGS__; })
#define context_unsafe_alias(p)
#define disable_context_analysis()
#define enable_context_analysis()
#define __assume_ctx_lock(x)	((void)0)
#define __assume_shared_ctx_lock(x) ((void)0)
#define __returns_ctx_lock(x)
#define context_lock_struct(name, ...) struct __VA_ARGS__ name
#define token_context_lock(name, ...)
#define token_context_lock_instance(ctx, name)
#define __reentrant_ctx_lock

/* sanitizer / instrumentation attributes */
#define notrace
#define noinstr
#define __no_kcsan
#define __no_sanitize_address
#define __no_sanitize_thread
#define __no_sanitize_undefined
#define __no_sanitize_memory
#define __no_sanitize_coverage
#define __no_sanitize_or_inline	__always_inline
#define __no_kasan_or_inline	__always_inline
#define __no_kmsan_checks
#define __no_kstack_erase
#define __nocfi
#define __noscs
#define __cpuidle
#define __randomize_layout
#define __no_randomize_layout
#define randomized_struct_fields_start	struct {
#define randomized_struct_fields_end	};
#define __latent_entropy
#define __annotate_jump_table
#define __noinstr_section(s)
#define __function_aligned
#define __preserve_most
#define __retain
#define __naked			__attribute__((__naked__)) notrace
#define noinline_for_stack	noinline
#define noinline_for_tracing	noinline
#define __ctx_lock_type(...)

#define __inline_maybe_unused	__maybe_unused
#define __alloc_size(x, ...)	__alloc_size__(x, ## __VA_ARGS__) __malloc
#define __realloc_size(x, ...)	__alloc_size__(x, ## __VA_ARGS__)

/* flexible-array bounds annotations: no compiler support needed */
#ifndef __counted_by
#define __counted_by(member)
#endif
#define __counted_by_le(member)
#define __counted_by_be(member)
#define __counted_by_ptr(member)
#define __flex_counter(FAM)	((void *)NULL)
#define at_least static
#define __nonstring_array	__nonstring

#define __struct_size(p)	__builtin_object_size(p, 0)
#define __member_size(p)	__builtin_object_size(p, 1)

#define __same_type(a, b) __builtin_types_compatible_p(typeof(a), typeof(b))

#define __scalar_type_to_expr_cases(type)				\
		unsigned type:	(unsigned type)0,			\
		signed type:	(signed type)0
#define __unqual_scalar_typeof(x) typeof(				\
		_Generic((x),						\
			 char:	(char)0,				\
			 __scalar_type_to_expr_cases(char),		\
			 __scalar_type_to_expr_cases(short),		\
			 __scalar_type_to_expr_cases(int),		\
			 __scalar_type_to_expr_cases(long),		\
			 __scalar_type_to_expr_cases(long long),	\
			 default: (x)))
#define __scalar_type_to_signed_cases(type)				\
		unsigned type:	(signed type)0,				\
		signed type:	(signed type)0
#define __signed_scalar_typeof(x) typeof(				\
		_Generic((x),						\
			 char:	(signed char)0,				\
			 __scalar_type_to_signed_cases(char),		\
			 __scalar_type_to_signed_cases(short),		\
			 __scalar_type_to_signed_cases(int),		\
			 __scalar_type_to_signed_cases(long),		\
			 __scalar_type_to_signed_cases(long long),	\
			 default: (x)))
#define TYPEOF_UNQUAL(exp)	__unqual_scalar_typeof(exp)

#define __native_word(t) \
	(sizeof(t) == sizeof(char) || sizeof(t) == sizeof(short) || \
	 sizeof(t) == sizeof(int) || sizeof(t) == sizeof(long))

#define __compiletime_error(msg) __attribute__((__error__(msg)))
#ifdef __OPTIMIZE__
# define __compiletime_assert(condition, msg, prefix, suffix)		\
	do {								\
		__noreturn extern void prefix ## suffix(void)		\
			__compiletime_error(msg);			\
		if (!(condition))					\
			prefix ## suffix();				\
	} while (0)
#else
# define __compiletime_assert(condition, msg, prefix, suffix) ((void)(condition))
#endif
#define _compiletime_assert(condition, msg, prefix, suffix) \
	__compiletime_assert(condition, msg, prefix, suffix)
#define compiletime_assert(condition, msg) \
	_compiletime_assert(condition, msg, __compiletime_assert_, __COUNTER__)
#define compiletime_assert_atomic_type(t)				\
	compiletime_assert(__native_word(t),				\
		"Need native word sized stores/loads for atomicity.")

#define __diag(string)
#define __diag_GCC(version, severity, string)
#define __diag_clang(version, severity, string)
#define __diag_push()
#define __diag_pop()
#define __diag_ignore(compiler, version, option, comment)
#define __diag_warn(compiler, version, option, comment)
#define __diag_error(compiler, version, option, comment)
#define __diag_ignore_all(option, comment)

#define asm_inline	asm __inline

#endif

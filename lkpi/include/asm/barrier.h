/* x86 is strongly ordered: only compiler barriers, plus mfence for mb(). */
#ifndef _ASM_BARRIER_H
#define _ASM_BARRIER_H
#include <linux/compiler.h>
/* the stack pointer's full width: (%esp) in 64-bit code truncates the address */
#ifdef __x86_64__
#define mb()		__asm__ __volatile__("lock; addl $0,0(%%rsp)" ::: "memory", "cc")
#else
#define mb()		__asm__ __volatile__("lock; addl $0,0(%%esp)" ::: "memory", "cc")
#endif
#define rmb()		mb()
#define wmb()		mb()
#define dma_rmb()	barrier()
#define dma_wmb()	barrier()
#define smp_mb()	mb()
#define smp_rmb()	barrier()
#define smp_wmb()	barrier()
#define __smp_mb()	mb()
#define smp_mb__before_atomic()	barrier()
#define smp_mb__after_atomic()	barrier()
#define cpu_relax()		__asm__ __volatile__("pause" ::: "memory")
#define smp_store_mb(var, value) do { WRITE_ONCE(var, value); mb(); } while (0)
#define smp_store_release(p, v)	do { barrier(); WRITE_ONCE(*(p), v); } while (0)
#define smp_load_acquire(p)	({ typeof(*(p)) ___p1 = READ_ONCE(*(p)); barrier(); ___p1; })
#define smp_cond_load_relaxed(ptr, cond_expr) ({		\
	typeof(ptr) __PTR = (ptr);				\
	__unqual_scalar_typeof(*ptr) VAL;			\
	for (;;) {						\
		VAL = READ_ONCE(*__PTR);			\
		if (cond_expr)					\
			break;					\
		__asm__ __volatile__("pause");			\
	}							\
	(typeof(*ptr))VAL;					\
})
#define smp_cond_load_acquire(ptr, cond_expr) smp_cond_load_relaxed(ptr, cond_expr)
#endif

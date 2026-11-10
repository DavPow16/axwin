// SPDX-License-Identifier: GPL-2.0-only
/*
 * 64-bit atomics for i686 kernel code.
 *
 * With -mgeneral-regs-only GCC cannot use x87/SSE for 8-byte atomic
 * loads, so it calls the libatomic entry points instead of inlining. These
 * implement them with LOCK CMPXCHG8B (every CPU that runs XP has it).
 * Host builds use their own libatomic/inline code, so this is Windows-only.
 */
#include <linux/types.h>

#if defined(_WIN32) && defined(__i386__)

static inline u64 cx8(volatile u64 *p, u64 old, u64 new)
{
	u64 prev;

	__asm__ __volatile__("lock cmpxchg8b %1"
			     : "=A"(prev), "+m"(*p)
			     : "b"((u32)new), "c"((u32)(new >> 32)), "0"(old)
			     : "memory", "cc");
	return prev;
}

/* atomic read: a compare-exchange that writes back what it found */
u64 ld8(const volatile void *mptr, int model) __asm__("___atomic_load_8") __attribute__((used));
u64 ld8(const volatile void *mptr, int model)
{
	(void)model;
	return cx8((volatile u64 *)mptr, 0, 0);
}

void st8(volatile void *mptr, u64 val, int model) __asm__("___atomic_store_8") __attribute__((used));
void st8(volatile void *mptr, u64 val, int model)
{
	volatile u64 *p = mptr;
	u64 old = *p, cur;

	(void)model;
	while ((cur = cx8(p, old, val)) != old)
		old = cur;
}

u64 xchg8(volatile void *mptr, u64 val, int model) __asm__("___atomic_exchange_8") __attribute__((used));
u64 xchg8(volatile void *mptr, u64 val, int model)
{
	volatile u64 *p = mptr;
	u64 old = *p, cur;

	(void)model;
	while ((cur = cx8(p, old, val)) != old)
		old = cur;
	return old;
}

bool cmpxchg8(volatile void *mptr, void *eptr, u64 newval, int sm, int fm)
	__asm__("___atomic_compare_exchange_8") __attribute__((used));
bool cmpxchg8(volatile void *mptr, void *eptr, u64 newval, int sm, int fm)
{
	u64 *e = eptr;
	u64 cur = cx8(mptr, *e, newval);

	(void)sm; (void)fm;
	if (cur == *e)
		return true;
	*e = cur;
	return false;
}

#define LKPI_ATOMIC8_RMW(name, sym, op, ret_new)				\
u64 name(volatile void *mptr, u64 val, int model) __asm__(sym) __attribute__((used)); \
u64 name(volatile void *mptr, u64 val, int model)			\
{										\
	volatile u64 *p = mptr;							\
	u64 old = *p, new, cur;							\
										\
	(void)model;								\
	for (;;) {								\
		new = op;							\
		cur = cx8(p, old, new);						\
		if (cur == old)							\
			return ret_new ? new : old;				\
		old = cur;							\
	}									\
}

LKPI_ATOMIC8_RMW(fadd8, "___atomic_fetch_add_8", old + val, 0)
LKPI_ATOMIC8_RMW(fsub8, "___atomic_fetch_sub_8", old - val, 0)
LKPI_ATOMIC8_RMW(fand8, "___atomic_fetch_and_8", old & val, 0)
LKPI_ATOMIC8_RMW(for8,  "___atomic_fetch_or_8",  old | val, 0)
LKPI_ATOMIC8_RMW(fxor8, "___atomic_fetch_xor_8", old ^ val, 0)
LKPI_ATOMIC8_RMW(addf8, "___atomic_add_fetch_8", old + val, 1)
LKPI_ATOMIC8_RMW(subf8, "___atomic_sub_fetch_8", old - val, 1)
LKPI_ATOMIC8_RMW(andf8, "___atomic_and_fetch_8", old & val, 1)
LKPI_ATOMIC8_RMW(orf8,  "___atomic_or_fetch_8",  old | val, 1)

#endif

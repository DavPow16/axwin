/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_ASM_DIV64_H
#define LKPI_ASM_DIV64_H

#include <linux/types.h>
/* do_div(n, base): n = n / base, returns remainder (n is u64 lvalue) */
#define do_div(n, base) ({					\
	u32 __base = (base);					\
	u32 __rem = (u32)((n) % __base);			\
	(n) = (n) / __base;					\
	__rem;							\
})

#endif

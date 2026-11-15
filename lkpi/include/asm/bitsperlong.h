/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_ASM_BITSPERLONG_H
#define LKPI_ASM_BITSPERLONG_H

#ifdef __x86_64__
#define BITS_PER_LONG 64
#else
#define BITS_PER_LONG 32
#endif
#define BITS_PER_LONG_LONG 64
#define __BITS_PER_LONG 32
#define small_const_nbits(nbits) \
	(__builtin_constant_p(nbits) && (nbits) <= BITS_PER_LONG && (nbits) > 0)

#endif

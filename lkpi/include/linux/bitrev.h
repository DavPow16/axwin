/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_BITREV_H
#define LKPI_LINUX_BITREV_H

#include <linux/types.h>
static inline u8 bitrev8(u8 b)
{
	b = (b & 0xF0) >> 4 | (b & 0x0F) << 4;
	b = (b & 0xCC) >> 2 | (b & 0x33) << 2;
	b = (b & 0xAA) >> 1 | (b & 0x55) << 1;
	return b;
}
static inline u16 bitrev16(u16 x) { return (bitrev8(x & 0xff) << 8) | bitrev8(x >> 8); }
static inline u32 bitrev32(u32 x) { return (bitrev16(x & 0xffff) << 16) | bitrev16(x >> 16); }

#endif

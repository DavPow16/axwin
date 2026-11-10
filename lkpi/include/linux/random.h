/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_RANDOM_H
#define LKPI_LINUX_RANDOM_H

#include <linux/types.h>
void get_random_bytes(void *buf, size_t len);
u32 get_random_u32(void);
u64 get_random_u64(void);
static inline u8 get_random_u8(void) { return (u8)get_random_u32(); }
static inline u16 get_random_u16(void) { return (u16)get_random_u32(); }
static inline unsigned long get_random_long(void) { return get_random_u32(); }
static inline u32 get_random_u32_below(u32 ceil) { return ceil ? (u32)(((u64)get_random_u32() * ceil) >> 32) : 0; }
static inline u32 get_random_u32_inclusive(u32 floor, u32 ceil) { return floor + get_random_u32_below(ceil - floor + 1); }
static inline u32 prandom_u32_max(u32 ceil) { return get_random_u32_below(ceil); }

#endif

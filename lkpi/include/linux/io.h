/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_IO_H
#define LKPI_LINUX_IO_H

#include <linux/types.h>
#include <linux/compiler.h>
#include <asm/barrier.h>
/* MMIO accessors on an MmMapIoSpace()d BAR. */
static inline u8  __raw_readb(const volatile void __iomem *a) { return *(const volatile u8 *)a; }
static inline u16 __raw_readw(const volatile void __iomem *a) { return *(const volatile u16 *)a; }
static inline u32 __raw_readl(const volatile void __iomem *a) { return *(const volatile u32 *)a; }
static inline void __raw_writeb(u8 v, volatile void __iomem *a) { *(volatile u8 *)a = v; }
static inline void __raw_writew(u16 v, volatile void __iomem *a) { *(volatile u16 *)a = v; }
static inline void __raw_writel(u32 v, volatile void __iomem *a) { *(volatile u32 *)a = v; }
#define readb(a) __raw_readb(a)
#define readw(a) __raw_readw(a)
#define readl(a) __raw_readl(a)
#define writeb(v, a) __raw_writeb(v, a)
#define writew(v, a) __raw_writew(v, a)
#define writel(v, a) __raw_writel(v, a)
#define readb_relaxed readb
#define readw_relaxed readw
#define readl_relaxed readl
#define writeb_relaxed writeb
#define writew_relaxed writew
#define writel_relaxed writel
#define ioread8(a) readb(a)
#define ioread16(a) readw(a)
#define ioread32(a) readl(a)
#define iowrite8(v, a) writeb(v, a)
#define iowrite16(v, a) writew(v, a)
#define iowrite32(v, a) writel(v, a)
static inline u64 readq(const volatile void __iomem *a)
{ u32 lo = readl(a); u32 hi = readl((const volatile u8 *)a + 4); return lo | ((u64)hi << 32); }
static inline void writeq(u64 v, volatile void __iomem *a)
{ writel((u32)v, a); writel((u32)(v >> 32), (volatile u8 *)a + 4); }
#define lo_hi_readq readq
#define lo_hi_writeq writeq
static inline void memcpy_fromio(void *d, const volatile void __iomem *s, size_t n)
{ u8 *dp = d; const volatile u8 *sp = s; while (n--) *dp++ = *sp++; }
static inline void memcpy_toio(volatile void __iomem *d, const void *s, size_t n)
{ volatile u8 *dp = d; const u8 *sp = s; while (n--) *dp++ = *sp++; }
static inline void memset_io(volatile void __iomem *d, int c, size_t n)
{ volatile u8 *dp = d; while (n--) *dp++ = c; }
void __iomem *ioremap(phys_addr_t offset, size_t size);
void iounmap(volatile void __iomem *addr);
#define mmiowb() do { } while (0)

#endif

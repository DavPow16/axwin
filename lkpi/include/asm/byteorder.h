/* Little-endian byte order helpers (x86). SPDX-License-Identifier: GPL-2.0-only */
#ifndef _ASM_BYTEORDER_H
#define _ASM_BYTEORDER_H

#include <linux/types.h>

#define __LITTLE_ENDIAN_BITFIELD

#define __swab16(x) ((__u16)__builtin_bswap16((__u16)(x)))
#define __swab32(x) ((__u32)__builtin_bswap32((__u32)(x)))
#define __swab64(x) ((__u64)__builtin_bswap64((__u64)(x)))
#define swab16 __swab16
#define swab32 __swab32
#define swab64 __swab64
#define ___constant_swab16 __swab16
#define ___constant_swab32 __swab32
#define ___constant_swab64 __swab64
static inline void __swab16s(__u16 *p) { *p = __swab16(*p); }
static inline void __swab32s(__u32 *p) { *p = __swab32(*p); }
static inline void __swab64s(__u64 *p) { *p = __swab64(*p); }
#define swab16s __swab16s
#define swab32s __swab32s
#define swab64s __swab64s
static inline __u32 swahw32(__u32 x) { return (x << 16) | (x >> 16); }

#define __cpu_to_le64(x) ((__le64)(__u64)(x))
#define __le64_to_cpu(x) ((__u64)(__le64)(x))
#define __cpu_to_le32(x) ((__le32)(__u32)(x))
#define __le32_to_cpu(x) ((__u32)(__le32)(x))
#define __cpu_to_le16(x) ((__le16)(__u16)(x))
#define __le16_to_cpu(x) ((__u16)(__le16)(x))
#define __cpu_to_be64(x) ((__be64)__swab64((x)))
#define __be64_to_cpu(x) __swab64((__u64)(__be64)(x))
#define __cpu_to_be32(x) ((__be32)__swab32((x)))
#define __be32_to_cpu(x) __swab32((__u32)(__be32)(x))
#define __cpu_to_be16(x) ((__be16)__swab16((x)))
#define __be16_to_cpu(x) __swab16((__u16)(__be16)(x))
#define __constant_cpu_to_le64 __cpu_to_le64
#define __constant_le64_to_cpu __le64_to_cpu
#define __constant_cpu_to_le32 __cpu_to_le32
#define __constant_le32_to_cpu __le32_to_cpu
#define __constant_cpu_to_le16 __cpu_to_le16
#define __constant_le16_to_cpu __le16_to_cpu
#define __constant_cpu_to_be64 __cpu_to_be64
#define __constant_be64_to_cpu __be64_to_cpu
#define __constant_cpu_to_be32 __cpu_to_be32
#define __constant_be32_to_cpu __be32_to_cpu
#define __constant_cpu_to_be16 __cpu_to_be16
#define __constant_be16_to_cpu __be16_to_cpu
#define __constant_htonl(x) __cpu_to_be32(x)
#define __constant_ntohl(x) __be32_to_cpu(x)
#define __constant_htons(x) __cpu_to_be16(x)
#define __constant_ntohs(x) __be16_to_cpu(x)

#define cpu_to_le64 __cpu_to_le64
#define le64_to_cpu __le64_to_cpu
#define cpu_to_le32 __cpu_to_le32
#define le32_to_cpu __le32_to_cpu
#define cpu_to_le16 __cpu_to_le16
#define le16_to_cpu __le16_to_cpu
#define cpu_to_be64 __cpu_to_be64
#define be64_to_cpu __be64_to_cpu
#define cpu_to_be32 __cpu_to_be32
#define be32_to_cpu __be32_to_cpu
#define cpu_to_be16 __cpu_to_be16
#define be16_to_cpu __be16_to_cpu
#define htonl(x) cpu_to_be32(x)
#define ntohl(x) be32_to_cpu(x)
#define htons(x) cpu_to_be16(x)
#define ntohs(x) be16_to_cpu(x)

#define __BYTEORDER_PTR(name, ptype, rtype, conv) \
	static inline rtype name(const ptype *p) { return conv(*p); }
__BYTEORDER_PTR(le16_to_cpup, __le16, __u16, le16_to_cpu)
__BYTEORDER_PTR(le32_to_cpup, __le32, __u32, le32_to_cpu)
__BYTEORDER_PTR(le64_to_cpup, __le64, __u64, le64_to_cpu)
__BYTEORDER_PTR(be16_to_cpup, __be16, __u16, be16_to_cpu)
__BYTEORDER_PTR(be32_to_cpup, __be32, __u32, be32_to_cpu)
__BYTEORDER_PTR(be64_to_cpup, __be64, __u64, be64_to_cpu)
#define __le16_to_cpup le16_to_cpup
#define __le32_to_cpup le32_to_cpup
#define __le64_to_cpup le64_to_cpup
#define __be16_to_cpup be16_to_cpup
#define __be32_to_cpup be32_to_cpup
#define __be64_to_cpup be64_to_cpup
static inline __le16 cpu_to_le16p(const __u16 *p) { return cpu_to_le16(*p); }
static inline __le32 cpu_to_le32p(const __u32 *p) { return cpu_to_le32(*p); }
static inline __le64 cpu_to_le64p(const __u64 *p) { return cpu_to_le64(*p); }
static inline __be16 cpu_to_be16p(const __u16 *p) { return cpu_to_be16(*p); }
static inline __be32 cpu_to_be32p(const __u32 *p) { return cpu_to_be32(*p); }
static inline __be64 cpu_to_be64p(const __u64 *p) { return cpu_to_be64(*p); }
#define le16_to_cpus(x) do { (void)(x); } while (0)
#define le32_to_cpus(x) do { (void)(x); } while (0)
#define le64_to_cpus(x) do { (void)(x); } while (0)
#define cpu_to_le16s(x) do { (void)(x); } while (0)
#define cpu_to_le32s(x) do { (void)(x); } while (0)
#define cpu_to_le64s(x) do { (void)(x); } while (0)
#define be16_to_cpus(x) __swab16s((__u16 *)(x))
#define be32_to_cpus(x) __swab32s((__u32 *)(x))
#define cpu_to_be16s(x) __swab16s((__u16 *)(x))
#define cpu_to_be32s(x) __swab32s((__u32 *)(x))

static inline void le16_add_cpu(__le16 *var, u16 val) { *var = cpu_to_le16(le16_to_cpu(*var) + val); }
static inline void le32_add_cpu(__le32 *var, u32 val) { *var = cpu_to_le32(le32_to_cpu(*var) + val); }
static inline void le64_add_cpu(__le64 *var, u64 val) { *var = cpu_to_le64(le64_to_cpu(*var) + val); }
static inline void be16_add_cpu(__be16 *var, u16 val) { *var = cpu_to_be16(be16_to_cpu(*var) + val); }
static inline void be32_add_cpu(__be32 *var, u32 val) { *var = cpu_to_be32(be32_to_cpu(*var) + val); }

static inline void cpu_to_le32_array(u32 *buf, unsigned int words) { (void)buf; (void)words; }
static inline void le32_to_cpu_array(u32 *buf, unsigned int words) { (void)buf; (void)words; }
static inline void memcpy_from_le32(u32 *dst, const __le32 *src, size_t words)
{ size_t i; for (i = 0; i < words; i++) dst[i] = le32_to_cpu(src[i]); }
static inline void memcpy_to_le32(__le32 *dst, const u32 *src, size_t words)
{ size_t i; for (i = 0; i < words; i++) dst[i] = cpu_to_le32(src[i]); }

#endif

/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_CACHE_H
#define LKPI_LINUX_CACHE_H

#define L1_CACHE_SHIFT		6
#define L1_CACHE_BYTES		(1 << L1_CACHE_SHIFT)
#define SMP_CACHE_BYTES		L1_CACHE_BYTES
#define ____cacheline_aligned	__attribute__((__aligned__(SMP_CACHE_BYTES)))
#define ____cacheline_aligned_in_smp ____cacheline_aligned
#define __cacheline_aligned	____cacheline_aligned
#define __cacheline_aligned_in_smp ____cacheline_aligned
#define ____cacheline_internodealigned_in_smp ____cacheline_aligned
#define __read_mostly
#define cache_line_size()	L1_CACHE_BYTES
#define __cacheline_group_begin(GROUP)
#define __cacheline_group_end(GROUP)
#define CACHELINE_ASSERT_GROUP_MEMBER(TYPE, GROUP, MEMBER)
#define CACHELINE_ASSERT_GROUP_SIZE(TYPE, GROUP, SIZE)

#endif

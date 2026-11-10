/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_PERCPU_H
#define LKPI_LINUX_PERCPU_H
#include <linux/types.h>
#include <linux/gfp_types.h>
#include <linux/preempt.h>
/*
 * Per-CPU data: one cache-line-padded slot per processor, allocated
 * up front for every CPU Windows reports.
 */
void *lkpi_alloc_percpu(size_t size, size_t align, gfp_t gfp);
void free_percpu(void *p);
void *lkpi_per_cpu_ptr(void *p, int cpu);
#define alloc_percpu_gfp(type, gfp) ((typeof(type) __percpu *)lkpi_alloc_percpu(sizeof(type), __alignof__(type), gfp))
#define alloc_percpu(type) alloc_percpu_gfp(type, GFP_KERNEL)
#define __alloc_percpu(size, align) lkpi_alloc_percpu(size, align, GFP_KERNEL)
#define per_cpu_ptr(ptr, cpu) ((typeof(ptr))lkpi_per_cpu_ptr((void *)(ptr), cpu))
int lkpi_smp_processor_id(void);
#define this_cpu_ptr(ptr) per_cpu_ptr(ptr, lkpi_smp_processor_id())
#define raw_cpu_ptr(ptr) this_cpu_ptr(ptr)
#define get_cpu_ptr(ptr) ({ preempt_disable(); this_cpu_ptr(ptr); })
#define put_cpu_ptr(ptr) do { (void)(ptr); preempt_enable(); } while (0)
#define per_cpu(var, cpu) (*per_cpu_ptr(&(var), cpu))
#define DEFINE_PER_CPU(type, name) type name
#define DECLARE_PER_CPU(type, name) extern type name
#define this_cpu_inc(pcp) do { preempt_disable(); (*this_cpu_ptr(&(pcp)))++; preempt_enable(); } while (0)
#define this_cpu_add(pcp, v) do { preempt_disable(); (*this_cpu_ptr(&(pcp))) += (v); preempt_enable(); } while (0)
#define this_cpu_read(pcp) (*this_cpu_ptr(&(pcp)))
#endif

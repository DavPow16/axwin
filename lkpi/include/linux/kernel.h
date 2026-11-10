/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _LINUX_KERNEL_H
#define _LINUX_KERNEL_H

#include <linux/stdarg.h>
#include <linux/types.h>
#include <linux/stddef.h>
#include <linux/compiler.h>
#include <linux/stringify.h>
#include <linux/container_of.h>
#include <linux/build_bug.h>
#include <linux/limits.h>
#include <linux/const.h>
#include <linux/align.h>
#include <linux/cache.h>
#include <linux/instruction_pointer.h>
#include <linux/jump_label.h>
#include <linux/array_size.h>
#include <linux/minmax.h>
#include <linux/math.h>
#include <linux/math64.h>
#include <linux/bitops.h>
#include <linux/log2.h>
#include <linux/err.h>
#include <linux/bug.h>
#include <linux/printk.h>
#include <linux/string.h>
#include <linux/sprintf.h>
#include <linux/kstrtox.h>
#include <linux/overflow.h>
#include <linux/typecheck.h>
#include <linux/hex.h>
#include <linux/instruction_pointer.h>
#include <linux/wordpart.h>
#include <linux/sched.h>
#include <linux/delay.h>
#include <linux/vmalloc.h>

#define STACK_MAGIC	0xdeadbeef
#define REPEAT_BYTE(x)	((~0ul / 0xff) * (x))
#define PTR_IF(cond, ptr)	((cond) ? (ptr) : NULL)
#define u64_to_user_ptr(x)	((void __user *)(uintptr_t)(x))

#define might_sleep()		do { } while (0)
#define might_sleep_if(c)	do { } while (0)
#define might_fault()		do { } while (0)
#define cant_sleep()		do { } while (0)
#define might_resched()		do { } while (0)
#define sched_annotate_sleep()	do { } while (0)
#define non_block_start()	do { } while (0)
#define non_block_end()		do { } while (0)

#define SYSTEM_RUNNING 1
#define system_state SYSTEM_RUNNING

void lkpi_panic(const char *fmt, ...) __printf(1, 2) __noreturn;
#define panic lkpi_panic

#define trace_printk(fmt, ...)	do { } while (0)
#define tracing_off()		do { } while (0)

static inline int num_possible_cpus(void) { extern int lkpi_num_cpus; return lkpi_num_cpus; }
#define num_online_cpus() num_possible_cpus()

/* upstream iwlmvm scan.c uses TRUE (reaching it through x86 uapi headers) */
#ifndef TRUE
#define TRUE 1
#define FALSE 0
#endif
#endif

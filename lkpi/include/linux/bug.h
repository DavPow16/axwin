/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_BUG_H
#define LKPI_LINUX_BUG_H

#include <linux/compiler.h>
#include <linux/build_bug.h>
#include <linux/printk.h>
void lkpi_bug(const char *file, int line) __noreturn;
void lkpi_warn(const char *file, int line);
#define BUG()		lkpi_bug(__FILE__, __LINE__)
#define BUG_ON(c)	do { if (unlikely(c)) BUG(); } while (0)
#define __WARN()	lkpi_warn(__FILE__, __LINE__)
#define WARN_ON(c) ({						\
	int __ret_warn_on = !!(c);					\
	if (unlikely(__ret_warn_on)) {					\
		__WARN();						\
	}								\
	unlikely(__ret_warn_on);					\
})
#define WARN(c, fmt...) ({						\
	int __ret_warn_on = !!(c);					\
	if (unlikely(__ret_warn_on)) {					\
		printk(KERN_WARNING fmt);				\
		__WARN();						\
	}								\
	unlikely(__ret_warn_on);					\
})
#define WARN_ON_ONCE(c) ({						\
	static bool __warned;						\
	int __ret_warn_once = !!(c);					\
	if (unlikely(__ret_warn_once && !__warned)) {			\
		__warned = true;					\
		__WARN();						\
	}								\
	unlikely(__ret_warn_once);					\
})
#define WARN_ONCE(c, fmt...) ({					\
	static bool __warned;						\
	int __ret_warn_once = !!(c);					\
	if (unlikely(__ret_warn_once && !__warned)) {			\
		__warned = true;					\
		printk(KERN_WARNING fmt);				\
		__WARN();						\
	}								\
	unlikely(__ret_warn_once);					\
})
#define WARN_TAINT(c, taint, fmt...) WARN(c, fmt)
#define WARN_TAINT_ONCE(c, taint, fmt...) WARN_ONCE(c, fmt)
#define WARN_ON_SMP(c) WARN_ON(c)
#define BUG_ON_INVALID(e) ((void)(sizeof((long)(e))))
#define VM_BUG_ON(c) do { } while (0)
#define VM_WARN_ON(c) ((void)0)
#define VM_WARN_ON_ONCE(c) ((void)0)
#define DEBUG_NET_WARN_ON_ONCE(c) ((void)0)
#define DEBUG_NET_WARN_ONCE(c, fmt...) ((void)0)
#define add_taint(flag, lockdep) do { } while (0)
#define TAINT_WARN 9
#define LOCKDEP_STILL_OK 0

#endif

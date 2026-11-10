/*
 * Shim start-up/shutdown and initcall dispatch (see linux/module.h for
 * the levels). Init calls run level "m" then "n"; exit calls run in the
 * reverse order.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <linux/kernel.h>
#include <linux/module.h>
#include <lkpi/os.h>
#include "internal.h"

struct lkpi_call_range {
	const struct lkpi_initcall_entry *start, *end;
};

#ifdef _WIN32
/* markers bracketing ".rdata$lkpi_ini_*" (sorted by the linker) */
static const struct lkpi_initcall_entry __lkpi_init_start __used
	__attribute__((section(".rdata$lkpi_ini_0"))) = { NULL, 0 };
static const struct lkpi_initcall_entry __lkpi_init_end __used
	__attribute__((section(".rdata$lkpi_ini_zz"))) = { NULL, 0 };
static const struct lkpi_initcall_entry __lkpi_exit_start __used
	__attribute__((section(".rdata$lkpi_exi_0"))) = { NULL, 0 };
static const struct lkpi_initcall_entry __lkpi_exit_end __used
	__attribute__((section(".rdata$lkpi_exi_zz"))) = { NULL, 0 };

static void lkpi_init_ranges(struct lkpi_call_range *init, struct lkpi_call_range *exit)
{
	const struct lkpi_initcall_entry *s, *e;

	s = &__lkpi_init_start;
	e = &__lkpi_init_end;
	/* the markers are separate objects: hide them from alias analysis */
	OPTIMIZER_HIDE_VAR(s);
	OPTIMIZER_HIDE_VAR(e);
	*init = (struct lkpi_call_range){ s + 1, e };
	s = &__lkpi_exit_start;
	e = &__lkpi_exit_end;
	OPTIMIZER_HIDE_VAR(s);
	OPTIMIZER_HIDE_VAR(e);
	*exit = (struct lkpi_call_range){ s + 1, e };
}

static void lkpi_sort_ranges(void) { }
#else
/* ELF (host tests): one section each; entries sorted by level at start-up */
extern struct lkpi_initcall_entry __start_lkpi_ini[] __attribute__((weak));
extern struct lkpi_initcall_entry __stop_lkpi_ini[] __attribute__((weak));
extern struct lkpi_initcall_entry __start_lkpi_exi[] __attribute__((weak));
extern struct lkpi_initcall_entry __stop_lkpi_exi[] __attribute__((weak));

static void lkpi_init_ranges(struct lkpi_call_range *init, struct lkpi_call_range *exit)
{
	*init = (struct lkpi_call_range){ __start_lkpi_ini, __stop_lkpi_ini };
	*exit = (struct lkpi_call_range){ __start_lkpi_exi, __stop_lkpi_exi };
}

/* stable insertion sort: keeps link order within a level, like PE */
static void lkpi_sort_one(struct lkpi_initcall_entry *s, struct lkpi_initcall_entry *e)
{
	struct lkpi_initcall_entry *p, *q, t;

	for (p = s + 1; p < e; p++) {
		t = *p;
		for (q = p; q > s && q[-1].level > t.level; q--)
			*q = q[-1];
		*q = t;
	}
}

static void lkpi_sort_ranges(void)
{
	/* the sections are writable on ELF: the entries are not const there */
	lkpi_sort_one(__start_lkpi_ini, __stop_lkpi_ini);
	lkpi_sort_one(__start_lkpi_exi, __stop_lkpi_exi);
}
#endif

static char lkpi_level_reached;	/* exit calls below this level may run */

int lkpi_init(void)
{
	struct lkpi_call_range init, exit;
	const struct lkpi_initcall_entry *p;
	int ret;

	lkpi_num_cpus = lkpi_os_cpu_count();
	if (lkpi_num_cpus > NR_CPUS)
		lkpi_num_cpus = NR_CPUS;
	lkpi_time_init();
	ret = lkpi_workqueue_init();
	if (ret) {
		lkpi_time_exit();
		return ret;
	}
	pr_info("lkpi: %d CPU(s), HZ=%d\n", lkpi_num_cpus, HZ);

	lkpi_sort_ranges();
	lkpi_init_ranges(&init, &exit);
	lkpi_level_reached = 0x7f;
	for (p = init.start; p < init.end; p++) {
		if (!p->fn)
			continue;
		ret = ((lkpi_initcall_t)p->fn)();
		if (ret) {
			pr_err("lkpi: initcall %pS (level %c) failed: %d\n", p->fn, p->level, ret);
			lkpi_level_reached = p->level;
			lkpi_exit();
			return ret;
		}
	}
	return 0;
}

void lkpi_exit(void)
{
	struct lkpi_call_range init, exit;
	const struct lkpi_initcall_entry *p;

	/* reverse order: latest level first, last-registered first */
	lkpi_init_ranges(&init, &exit);
	for (p = exit.end; p-- > exit.start; )
		if (p->fn && p->level < lkpi_level_reached)
			((lkpi_exitcall_t)p->fn)();
	lkpi_level_reached = 0;
	lkpi_rcu_exit();
	lkpi_workqueue_exit();
	lkpi_dma_exit();
	lkpi_time_exit();
}

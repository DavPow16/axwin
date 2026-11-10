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
	const void *const *start, *const *end;
};

#ifdef _WIN32
/* markers bracketing ".rdata$lkpi_ini_m" .. "_n" (sorted by the linker) */
static const lkpi_initcall_t __lkpi_init_start __used
	__attribute__((section(".rdata$lkpi_ini_a"))) = NULL;
static const lkpi_initcall_t __lkpi_init_end __used
	__attribute__((section(".rdata$lkpi_ini_z"))) = NULL;
static const lkpi_exitcall_t __lkpi_exit_start __used
	__attribute__((section(".rdata$lkpi_exi_a"))) = NULL;
static const lkpi_exitcall_t __lkpi_exit_end __used
	__attribute__((section(".rdata$lkpi_exi_z"))) = NULL;

static void lkpi_init_ranges(struct lkpi_call_range *init, struct lkpi_call_range *exit, int *n)
{
	const void *const *s, *const *e;

	s = (const void *const *)&__lkpi_init_start;
	e = (const void *const *)&__lkpi_init_end;
	/* the markers are separate objects: hide them from alias analysis */
	OPTIMIZER_HIDE_VAR(s);
	OPTIMIZER_HIDE_VAR(e);
	init[0].start = s + 1;
	init[0].end = e;
	s = (const void *const *)&__lkpi_exit_start;
	e = (const void *const *)&__lkpi_exit_end;
	OPTIMIZER_HIDE_VAR(s);
	OPTIMIZER_HIDE_VAR(e);
	exit[0].start = s + 1;
	exit[0].end = e;
	*n = 1;
}
#else
/* ELF (host tests): the linker defines these for C-identifier sections */
#define LKPI_ELF_LEVEL(kind, lvl)					\
	extern const void *const __start_lkpi_##kind##_##lvl[] __attribute__((weak)); \
	extern const void *const __stop_lkpi_##kind##_##lvl[] __attribute__((weak))
LKPI_ELF_LEVEL(ini, m);
LKPI_ELF_LEVEL(ini, n);
LKPI_ELF_LEVEL(exi, m);
LKPI_ELF_LEVEL(exi, n);

static void lkpi_init_ranges(struct lkpi_call_range *init, struct lkpi_call_range *exit, int *n)
{
	init[0] = (struct lkpi_call_range){ __start_lkpi_ini_m, __stop_lkpi_ini_m };
	init[1] = (struct lkpi_call_range){ __start_lkpi_ini_n, __stop_lkpi_ini_n };
	exit[0] = (struct lkpi_call_range){ __start_lkpi_exi_m, __stop_lkpi_exi_m };
	exit[1] = (struct lkpi_call_range){ __start_lkpi_exi_n, __stop_lkpi_exi_n };
	*n = 2;
}
#endif

static int lkpi_initcalls_done;

int lkpi_init(void)
{
	struct lkpi_call_range init[2], exit[2];
	const void *const *p;
	int ret, i, n;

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

	lkpi_init_ranges(init, exit, &n);
	for (i = 0; i < n; i++) {
		for (p = init[i].start; p < init[i].end; p++) {
			lkpi_initcall_t fn = (lkpi_initcall_t)*p;

			if (!fn)
				continue;
			ret = fn();
			if (ret) {
				pr_err("lkpi: initcall %p failed: %d\n", fn, ret);
				lkpi_exit();
				return ret;
			}
			lkpi_initcalls_done++;
		}
	}
	return 0;
}

void lkpi_exit(void)
{
	struct lkpi_call_range init[2], exit[2];
	const void *const *p;
	int i, n;

	/* exit calls run in reverse: latest level first, last-registered first */
	lkpi_init_ranges(init, exit, &n);
	for (i = n - 1; i >= 0; i--)
		for (p = exit[i].end; p-- > exit[i].start; )
			if (*p)
				((lkpi_exitcall_t)*p)();
	lkpi_initcalls_done = 0;
	lkpi_rcu_exit();
	lkpi_workqueue_exit();
	lkpi_dma_exit();
	lkpi_time_exit();
}

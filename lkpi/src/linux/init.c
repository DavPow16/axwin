/*
 * Shim start-up/shutdown and module_init()/module_exit() dispatch.
 *
 * module_init() places a pointer in PE section ".rdata$lkpi_ini_m";
 * the linker sorts ".rdata$*" by name, so the markers below in "_a" and
 * "_z" bracket every registered initcall.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <linux/kernel.h>
#include <linux/module.h>
#include <lkpi/os.h>
#include "internal.h"

#ifdef _WIN32
static const lkpi_initcall_t __lkpi_init_start __used
	__attribute__((section(".rdata$lkpi_ini_a"))) = NULL;
static const lkpi_initcall_t __lkpi_init_end __used
	__attribute__((section(".rdata$lkpi_ini_z"))) = NULL;
static const lkpi_exitcall_t __lkpi_exit_start __used
	__attribute__((section(".rdata$lkpi_exi_a"))) = NULL;
static const lkpi_exitcall_t __lkpi_exit_end __used
	__attribute__((section(".rdata$lkpi_exi_z"))) = NULL;
#define LKPI_INIT_FIRST	(&__lkpi_init_start + 1)
#define LKPI_INIT_END	(&__lkpi_init_end)
#define LKPI_EXIT_FIRST	(&__lkpi_exit_start + 1)
#define LKPI_EXIT_END	(&__lkpi_exit_end)
#else
/* ELF (host tests): the linker defines these for C-identifier sections */
extern const lkpi_initcall_t __start_lkpi_ini[] __attribute__((weak));
extern const lkpi_initcall_t __stop_lkpi_ini[] __attribute__((weak));
extern const lkpi_exitcall_t __start_lkpi_exi[] __attribute__((weak));
extern const lkpi_exitcall_t __stop_lkpi_exi[] __attribute__((weak));
#define LKPI_INIT_FIRST	(__start_lkpi_ini)
#define LKPI_INIT_END	(__stop_lkpi_ini)
#define LKPI_EXIT_FIRST	(__start_lkpi_exi)
#define LKPI_EXIT_END	(__stop_lkpi_exi)
#endif

static int lkpi_initcalls_done;

int lkpi_init(void)
{
	const lkpi_initcall_t *fn, *start = LKPI_INIT_FIRST, *end = LKPI_INIT_END;
	int ret;

	/* the markers are separate objects: hide them from alias analysis */
	OPTIMIZER_HIDE_VAR(start);
	OPTIMIZER_HIDE_VAR(end);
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

	for (fn = start; fn < end; fn++) {
		if (!*fn)
			continue;
		ret = (*fn)();
		if (ret) {
			pr_err("lkpi: initcall %p failed: %d\n", *fn, ret);
			lkpi_exit();
			return ret;
		}
		lkpi_initcalls_done++;
	}
	return 0;
}

void lkpi_exit(void)
{
	const lkpi_exitcall_t *fn, *start = LKPI_EXIT_FIRST, *end = LKPI_EXIT_END;

	OPTIMIZER_HIDE_VAR(start);
	OPTIMIZER_HIDE_VAR(end);
	/* exit calls run in reverse registration order */
	for (fn = end; fn-- > start; )
		if (*fn)
			(*fn)();
	lkpi_initcalls_done = 0;
	lkpi_rcu_exit();
	lkpi_workqueue_exit();
	lkpi_dma_exit();
	lkpi_time_exit();
}

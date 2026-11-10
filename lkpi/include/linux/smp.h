/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_SMP_H
#define LKPI_LINUX_SMP_H

#include <linux/types.h>
#include <linux/preempt.h>
int lkpi_smp_processor_id(void);
#define smp_processor_id()	lkpi_smp_processor_id()
#define raw_smp_processor_id()	lkpi_smp_processor_id()
#define get_cpu()		({ lkpi_atomic_enter(); lkpi_smp_processor_id(); })
#define put_cpu()		lkpi_atomic_exit()
#include <linux/cpumask.h>
#include <linux/percpu.h>

#endif

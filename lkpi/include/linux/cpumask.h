/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_CPUMASK_H
#define LKPI_LINUX_CPUMASK_H

#include <linux/types.h>
#include <linux/bitmap.h>
#define NR_CPUS CONFIG_NR_CPUS
#define nr_cpu_ids NR_CPUS
struct cpumask { DECLARE_BITMAP(bits, NR_CPUS); };
typedef struct cpumask cpumask_t;
typedef struct cpumask cpumask_var_t[1];
extern int lkpi_num_cpus;
#define cpumask_bits(maskp) ((maskp)->bits)
static inline void cpumask_set_cpu(unsigned int cpu, struct cpumask *m) { set_bit(cpu, m->bits); }
static inline void cpumask_clear_cpu(unsigned int cpu, struct cpumask *m) { clear_bit(cpu, m->bits); }
static inline bool cpumask_test_cpu(int cpu, const struct cpumask *m) { return test_bit(cpu, m->bits); }
static inline void cpumask_clear(struct cpumask *m) { bitmap_zero(m->bits, NR_CPUS); }
static inline unsigned int cpumask_weight(const struct cpumask *m) { return bitmap_weight(m->bits, NR_CPUS); }
static inline bool cpumask_empty(const struct cpumask *m) { return bitmap_empty(m->bits, NR_CPUS); }
static inline bool zalloc_cpumask_var(cpumask_var_t *m, gfp_t f) { (void)f; cpumask_clear(*m); return true; }
static inline bool alloc_cpumask_var(cpumask_var_t *m, gfp_t f) { (void)f; return true; }
static inline void free_cpumask_var(cpumask_var_t m) { (void)m; }
#define for_each_possible_cpu(cpu) for ((cpu) = 0; (cpu) < lkpi_num_cpus; (cpu)++)
#define for_each_online_cpu(cpu) for_each_possible_cpu(cpu)
#define for_each_cpu(cpu, mask) for_each_set_bit(cpu, (mask)->bits, NR_CPUS)
#define cpu_online(cpu) ((cpu) < lkpi_num_cpus)
static inline unsigned int cpumask_local_spread(unsigned int i, int node) { (void)node; return i % lkpi_num_cpus; }
const struct cpumask *lkpi_cpumask_of(int cpu);
#define cpumask_of(cpu) lkpi_cpumask_of(cpu)
#define cpu_online_mask lkpi_cpumask_of(-1)
#define cpu_possible_mask lkpi_cpumask_of(-1)
static inline int irq_set_affinity_hint(unsigned int irq, const struct cpumask *m) { (void)irq; (void)m; return 0; }
static inline int irq_update_affinity_hint(unsigned int irq, const struct cpumask *m) { (void)irq; (void)m; return 0; }
static inline int irq_set_affinity_and_hint(unsigned int irq, const struct cpumask *m) { (void)irq; (void)m; return 0; }

#endif

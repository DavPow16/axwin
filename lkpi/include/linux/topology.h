/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_TOPOLOGY_H
#define LKPI_LINUX_TOPOLOGY_H

#include <linux/cpumask.h>
#ifndef NUMA_NO_NODE
#define NUMA_NO_NODE (-1)
#endif
#define numa_node_id() 0
#define dev_to_node(dev) NUMA_NO_NODE
#define cpu_to_node(cpu) 0

#endif

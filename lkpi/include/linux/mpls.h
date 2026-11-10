/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_MPLS_H
#define LKPI_LINUX_MPLS_H

#include <linux/types.h>
#define MPLS_LS_TC_MASK		0x00000E00
#define MPLS_LS_TC_SHIFT	9
#define MPLS_LS_S_MASK		0x00000100
#define MPLS_LS_S_SHIFT		8
#define MPLS_LS_LABEL_MASK	0xFFFFF000
#define MPLS_LS_LABEL_SHIFT	12
struct mpls_label { __be32 entry; };

#endif

/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_NETDEV_FEATURES_H
#define LKPI_LINUX_NETDEV_FEATURES_H

#include <linux/types.h>
typedef u64 netdev_features_t;
#define __NETIF_F_BIT(bit) ((netdev_features_t)1 << (bit))
#define NETIF_F_SG		__NETIF_F_BIT(0)
#define NETIF_F_IP_CSUM		__NETIF_F_BIT(1)
#define NETIF_F_HW_CSUM		__NETIF_F_BIT(3)
#define NETIF_F_IPV6_CSUM	__NETIF_F_BIT(4)
#define NETIF_F_HIGHDMA		__NETIF_F_BIT(5)
#define NETIF_F_FRAGLIST	__NETIF_F_BIT(6)
#define NETIF_F_HW_VLAN_CTAG_TX	__NETIF_F_BIT(7)
#define NETIF_F_LLTX		__NETIF_F_BIT(12)
#define NETIF_F_TSO		__NETIF_F_BIT(16)
#define NETIF_F_TSO6		__NETIF_F_BIT(20)
#define NETIF_F_RXCSUM		__NETIF_F_BIT(32)
#define NETIF_F_HW_TC		__NETIF_F_BIT(56)
#define NETIF_F_CSUM_MASK	(NETIF_F_IP_CSUM | NETIF_F_IPV6_CSUM | NETIF_F_HW_CSUM)
#define NETIF_F_ALL_TSO		(NETIF_F_TSO | NETIF_F_TSO6)
#define NETIF_F_GSO_SOFTWARE	NETIF_F_ALL_TSO

#endif

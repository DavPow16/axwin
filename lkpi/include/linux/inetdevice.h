/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_INETDEVICE_H
#define LKPI_LINUX_INETDEVICE_H

#include <linux/netdevice.h>
/* No IPv4 stack: ARP filtering offload gets an empty address list. */
struct in_ifaddr { struct in_ifaddr *ifa_next; __be32 ifa_local; __be32 ifa_address; };
struct in_device { struct in_ifaddr *ifa_list; };
#define in_dev_for_each_ifa_rtnl(ifa, in_dev) for ((ifa) = NULL; (ifa); )
#define in_dev_for_each_ifa_rcu(ifa, in_dev) for ((ifa) = NULL; (ifa); )
static inline struct in_device *__in_dev_get_rtnl(const struct net_device *dev) { (void)dev; return NULL; }
static inline struct in_device *__in_dev_get_rcu(const struct net_device *dev) { (void)dev; return NULL; }
static inline int register_inetaddr_notifier(struct notifier_block *nb) { (void)nb; return 0; }
static inline int unregister_inetaddr_notifier(struct notifier_block *nb) { (void)nb; return 0; }

#endif

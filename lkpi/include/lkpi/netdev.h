/*
 * Hooks between Linux net_devices and the NDIS front end.
 * Linux-side header (uses Linux types).
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef LKPI_NETDEV_H
#define LKPI_NETDEV_H

struct net_device;
struct sk_buff;

enum lkpi_netdev_event {
	LKPI_NETDEV_REGISTER,
	LKPI_NETDEV_UNREGISTER,
	LKPI_NETDEV_CARRIER_ON,
	LKPI_NETDEV_CARRIER_OFF,
	LKPI_NETDEV_TX_WAKE,
};

struct lkpi_netdev_ops {
	void (*event)(struct net_device *dev, enum lkpi_netdev_event ev);
	int  (*rx)(struct net_device *dev, struct sk_buff *skb);	/* consumes skb */
};

void lkpi_netdev_set_ops(const struct lkpi_netdev_ops *ops);
void lkpi_netdev_notify(struct net_device *dev, enum lkpi_netdev_event ev);

#endif

/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_IF_VLAN_H
#define LKPI_LINUX_IF_VLAN_H

#include <linux/netdevice.h>
#define VLAN_HLEN 4
#define VLAN_ETH_HLEN 18

#define VLAN_N_VID	4096
#define VLAN_VID_MASK	0x0fff
#define VLAN_PRIO_MASK	0xe000
#define VLAN_PRIO_SHIFT	13
#define VLAN_CFI_MASK	0x1000
/* No VLAN acceleration: frames never carry an out-of-band tag. */
static inline bool skb_vlan_tag_present(const struct sk_buff *skb) { (void)skb; return false; }
static inline u16 skb_vlan_tag_get(const struct sk_buff *skb) { return skb->vlan_tci; }
static inline bool is_vlan_dev(const struct net_device *dev) { (void)dev; return false; }
struct vlan_hdr { __be16 h_vlan_TCI; __be16 h_vlan_encapsulated_proto; };
struct vlan_ethhdr {
	unsigned char h_dest[ETH_ALEN];
	unsigned char h_source[ETH_ALEN];
	__be16 h_vlan_proto;
	__be16 h_vlan_TCI;
	__be16 h_vlan_encapsulated_proto;
};
#endif

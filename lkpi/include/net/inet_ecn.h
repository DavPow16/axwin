/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_NET_INET_ECN_H
#define LKPI_NET_INET_ECN_H

#include <linux/skbuff.h>
#define INET_ECN_MASK 3
#define INET_ECN_CE 3
static inline int INET_ECN_set_ce(struct sk_buff *skb) { (void)skb; return 0; }

#include <net/dsfield.h>
#include <linux/if_ether.h>
static inline int skb_get_dsfield(struct sk_buff *skb)
{
	if (skb->protocol == htons(ETH_P_IP) && skb_network_header(skb) + sizeof(struct iphdr) <= skb_tail_pointer(skb))
		return ipv4_get_dsfield(ip_hdr(skb));
	if (skb->protocol == htons(ETH_P_IPV6) && skb_network_header(skb) + sizeof(struct ipv6hdr) <= skb_tail_pointer(skb))
		return ipv6_get_dsfield(ipv6_hdr(skb));
	return -1;
}
#endif

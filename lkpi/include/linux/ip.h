/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_IP_H
#define LKPI_LINUX_IP_H

#include <linux/skbuff.h>
#include <linux/in.h>
struct iphdr {
	__u8	ihl:4, version:4;
	__u8	tos;
	__be16	tot_len;
	__be16	id;
	__be16	frag_off;
	__u8	ttl;
	__u8	protocol;
	__sum16	check;
	__be32	saddr;
	__be32	daddr;
};
static inline struct iphdr *ip_hdr(const struct sk_buff *skb) { return (struct iphdr *)skb_network_header(skb); }
#define IP_DF 0x4000
#define IP_MF 0x2000
#define IP_OFFSET 0x1FFF

#endif

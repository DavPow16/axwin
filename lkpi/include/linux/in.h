/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_IN_H
#define LKPI_LINUX_IN_H

#include <linux/types.h>
struct in_addr { __be32 s_addr; };
enum { IPPROTO_IP = 0, IPPROTO_ICMP = 1, IPPROTO_TCP = 6, IPPROTO_UDP = 17, IPPROTO_IPV6 = 41, IPPROTO_ICMPV6 = 58 };
#define NEXTHDR_HOP 0
#define NEXTHDR_TCP 6
#define NEXTHDR_UDP 17
#define NEXTHDR_ICMP 58

#endif

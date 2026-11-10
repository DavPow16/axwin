/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_NET_IP_H
#define LKPI_NET_IP_H

#include <linux/ip.h>
#include <net/checksum.h>
static inline void ip_send_check(struct iphdr *iph) { iph->check = 0; iph->check = ip_fast_csum((unsigned char *)iph, iph->ihl); }

#endif

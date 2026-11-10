/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_NET_DSFIELD_H
#define LKPI_NET_DSFIELD_H

#include <linux/ip.h>
#include <linux/ipv6.h>
static inline u8 ipv4_get_dsfield(const struct iphdr *iph) { return iph->tos; }
static inline u8 ipv6_get_dsfield(const struct ipv6hdr *ipv6h) { return (be16_to_cpu(*(const __be16 *)ipv6h) >> 4) & 0xff; }

#endif

/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_NET_NETNS_GENERIC_H
#define LKPI_NET_NETNS_GENERIC_H

#include <net/net_namespace.h>
/* per-namespace data registered with pernet_operations .id/.size */
void *net_generic(const struct net *net, unsigned int id);

#endif

/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_NET_NET_NAMESPACE_H
#define LKPI_NET_NET_NAMESPACE_H

#include <linux/types.h>
struct net { int dummy; };
extern struct net init_net;
#define read_pnet(p) (&init_net)
#define write_pnet(p, n) do { } while (0)
typedef struct { int dummy; } possible_net_t;
#define net_eq(a, b) ((a) == (b))
static inline struct net *dev_net(const void *dev) { (void)dev; return &init_net; }
#define dev_net_set(dev, net) do { } while (0)

#endif

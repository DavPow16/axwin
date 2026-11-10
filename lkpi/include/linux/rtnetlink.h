/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_RTNETLINK_H
#define LKPI_LINUX_RTNETLINK_H

#include <linux/netdevice.h>
#include <linux/netlink.h>
#include <uapi/linux/rtnetlink.h>
static inline void rtnl_notify(struct sk_buff *skb, struct net *net, u32 pid, u32 group, void *nlh, gfp_t flags)
{ (void)net; (void)pid; (void)group; (void)nlh; (void)flags; kfree_skb(skb); }
static inline bool rtnl_get_net_ns_capable(void *sk, void *net) { (void)sk; (void)net; return true; }

#endif

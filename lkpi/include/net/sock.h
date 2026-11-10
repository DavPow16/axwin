/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_NET_SOCK_H
#define LKPI_NET_SOCK_H

#include <linux/types.h>
#include <linux/skbuff.h>
#include <linux/netdevice.h>
#include <net/net_namespace.h>
/*
 * There are no sockets. A struct sock exists only as the netlink endpoint
 * the genetlink shim hands to nl80211 (see lkpi/src/linux/genetlink.c), and
 * skb->sk is always NULL for data frames.
 */
struct sock {
	struct net *sk_net;
	u16 sk_protocol;
	u32 sk_portid;
	void *sk_user_data;
};
static inline struct net *sock_net(const struct sock *sk) { return sk ? sk->sk_net : &init_net; }
static inline bool sk_requests_wifi_status(const struct sock *sk) { (void)sk; return false; }
static inline void sk_pacing_shift_update(struct sock *sk, int val) { (void)sk; (void)val; }
static inline bool sk_fullsock(const struct sock *sk) { (void)sk; return false; }

#endif

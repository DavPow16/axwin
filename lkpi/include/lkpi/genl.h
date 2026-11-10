/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * In-kernel netlink endpoints: the control path between the Linux stack
 * (nl80211) and the Windows front end. Linux-side header.
 *
 * There are no sockets. An endpoint has a port id, a receive callback and
 * a set of joined multicast groups. Requests are ordinary netlink messages
 * (nlmsghdr + genlmsghdr + attributes) built with the usual nlmsg_/nla_
 * helpers; they are processed synchronously in the caller's thread, and
 * every reply, dump part, ACK/error and multicast event arrives through
 * the endpoint's callback.
 */
#ifndef LKPI_GENL_H
#define LKPI_GENL_H

#include <linux/types.h>

struct sk_buff;
struct lkpi_nl_endpoint;

/* Receives one netlink message (or a dump part); must consume @skb.
 * Called in the sender's thread for replies, and from whatever context
 * the stack emits events in (possibly DISPATCH_LEVEL) for multicasts. */
typedef void (*lkpi_nl_rx_fn)(void *ctx, struct sk_buff *skb);

struct lkpi_nl_endpoint *lkpi_nl_open(lkpi_nl_rx_fn rx, void *ctx);
void lkpi_nl_close(struct lkpi_nl_endpoint *ep);
u32 lkpi_nl_portid(const struct lkpi_nl_endpoint *ep);

/* family id / multicast group id lookup (what CTRL_CMD_GETFAMILY gives) */
int lkpi_genl_family_id(const char *family);
int lkpi_genl_mcast_group(const char *family, const char *group);
int lkpi_nl_join(struct lkpi_nl_endpoint *ep, unsigned int group);
void lkpi_nl_leave(struct lkpi_nl_endpoint *ep, unsigned int group);

/* Process one request (consumes @skb). PASSIVE_LEVEL only. Returns the
 * request's result; an NLMSG_ERROR ACK is also delivered when the request
 * set NLM_F_ACK or failed. */
int lkpi_nl_send(struct lkpi_nl_endpoint *ep, struct sk_buff *skb);

#endif

/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_NETLINK_H
#define LKPI_LINUX_NETLINK_H

#include <linux/types.h>
#include <linux/skbuff.h>
/* No netlink sockets on Windows: just the types cfg80211's API mentions. */
struct nlattr { __u16 nla_len; __u16 nla_type; };
struct nla_policy;
struct netlink_callback;
struct genl_info;
struct netlink_ext_ack { const char *_msg; const struct nlattr *bad_attr; };
#define NL_SET_ERR_MSG(extack, msg) do { if (extack) (extack)->_msg = (msg); } while (0)
#define NL_SET_ERR_MSG_MOD NL_SET_ERR_MSG
#define NL_SET_ERR_MSG_ATTR(extack, attr, msg) NL_SET_ERR_MSG(extack, msg)
#define NL_SET_BAD_ATTR(extack, attr) do { } while (0)
#define NL_SET_ERR_MSG_FMT(extack, fmt, args...) NL_SET_ERR_MSG(extack, fmt)
#define NL_SET_ERR_MSG_FMT_MOD NL_SET_ERR_MSG_FMT
#define NLA_HDRLEN 4
static inline void *nla_data(const struct nlattr *nla) { return (char *)nla + NLA_HDRLEN; }
static inline int nla_len(const struct nlattr *nla) { return nla->nla_len - NLA_HDRLEN; }

#endif

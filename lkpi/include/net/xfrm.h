/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_NET_XFRM_H
#define LKPI_NET_XFRM_H
#include <linux/skbuff.h>
/* no IPsec */
static inline void secpath_reset(struct sk_buff *skb) { (void)skb; }
#endif

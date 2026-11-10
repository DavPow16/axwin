/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_KCOV_H
#define LKPI_LINUX_KCOV_H
#include <linux/types.h>

static inline void kcov_remote_start_common(unsigned long id) { (void)id; }
static inline void kcov_remote_stop(void) {}
static inline unsigned long kcov_common_handle(void) { return 0; }

struct sk_buff;
static inline u64 skb_get_kcov_handle(struct sk_buff *skb) { (void)skb; return 0; }
static inline void skb_set_kcov_handle(struct sk_buff *skb, u64 h) { (void)skb; (void)h; }
#endif

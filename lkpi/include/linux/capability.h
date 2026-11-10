/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_CAPABILITY_H
#define LKPI_LINUX_CAPABILITY_H

#include <linux/types.h>
/* types linux/netlink.h names before declaring them */
struct user_namespace;
struct notifier_block;

/* One administrator: the driver's own front end. Every check passes. */
#define CAP_NET_ADMIN	12
#define CAP_NET_RAW	13
#define CAP_SYS_ADMIN	21
static inline bool capable(int cap) { (void)cap; return true; }
#define ns_capable(ns, cap) ({ (void)(ns); capable(cap); })

#endif

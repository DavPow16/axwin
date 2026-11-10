/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_SOCKET_H
#define LKPI_LINUX_SOCKET_H

#include <linux/types.h>
#include <uapi/linux/socket.h>
typedef __kernel_sa_family_t sa_family_t;
struct sockaddr { sa_family_t sa_family; char sa_data[14]; };
#define sockaddr_storage __kernel_sockaddr_storage
#define AF_UNSPEC	0
#define AF_INET		2
#define AF_NETLINK	16
#define AF_PACKET	17
#define AF_INET6	10
#define PF_NETLINK	AF_NETLINK
#define SOL_NETLINK	270
#define MSG_DONTWAIT	0x40

#endif

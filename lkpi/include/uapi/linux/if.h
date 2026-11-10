/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_UAPI_LINUX_IF_H
#define LKPI_UAPI_LINUX_IF_H

#define IFNAMSIZ	16
#define IFF_UP		0x1
#define IFF_BROADCAST	0x2
#define IFF_PROMISC	0x100
#define IFF_ALLMULTI	0x200
#define IFF_MULTICAST	0x1000
#define IFF_RUNNING	0x40
#define IFF_NOARP	0x80
#define IFF_ECHO	0x40000
#define IFF_DONT_BRIDGE (1 << 3)
#define IFF_NO_QUEUE	(1 << 21)
#define IFF_LIVE_ADDR_CHANGE (1 << 15)
#define IFF_TX_SKB_SHARING (1 << 16)

#endif

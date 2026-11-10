/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_ETHTOOL_H
#define LKPI_LINUX_ETHTOOL_H

#include <linux/types.h>
struct ethtool_ops;
struct ethtool_drvinfo { u32 cmd; char driver[32]; char version[32]; char fw_version[32]; char bus_info[32]; };
struct ethtool_stats { u32 cmd; u32 n_stats; u64 data[]; };
struct ethtool_ringparam { u32 cmd, rx_max_pending, rx_mini_max_pending, rx_jumbo_max_pending, tx_max_pending, rx_pending, rx_mini_pending, rx_jumbo_pending, tx_pending; };
struct kernel_ethtool_ringparam { u32 rx_buf_len; };
struct rtnl_link_stats64 { u64 rx_packets, tx_packets, rx_bytes, tx_bytes, rx_errors, tx_errors, rx_dropped, tx_dropped, multicast; };
#define ETH_GSTRING_LEN 32
#define ETHTOOL_FWVERS_LEN 32
#define ETHTOOL_BUSINFO_LEN 32
#define ETH_SS_STATS 1

struct net_device;
struct netlink_ext_ack;
struct ethtool_regs { u32 cmd; u32 version; u32 len; u8 data[]; };
struct ethtool_ops {
	void (*get_drvinfo)(struct net_device *dev, struct ethtool_drvinfo *info);
	int (*get_regs_len)(struct net_device *dev);
	void (*get_regs)(struct net_device *dev, struct ethtool_regs *regs, void *p);
	u32 (*get_link)(struct net_device *dev);
	void (*get_ringparam)(struct net_device *dev, struct ethtool_ringparam *rp,
			      struct kernel_ethtool_ringparam *krp, struct netlink_ext_ack *extack);
	int (*set_ringparam)(struct net_device *dev, struct ethtool_ringparam *rp,
			     struct kernel_ethtool_ringparam *krp, struct netlink_ext_ack *extack);
	void (*get_strings)(struct net_device *dev, u32 stringset, u8 *data);
	void (*get_ethtool_stats)(struct net_device *dev, struct ethtool_stats *stats, u64 *data);
	int (*get_sset_count)(struct net_device *dev, int sset);
};
u32 ethtool_op_get_link(struct net_device *dev);
#endif

/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_NETDEVICE_H
#define LKPI_LINUX_NETDEVICE_H

#include <linux/kernel.h>
#include <linux/types.h>
#include <linux/list.h>
#include <linux/skbuff.h>
#include <linux/netdev_features.h>
#include <linux/if_ether.h>
#include <linux/device.h>
#include <linux/timer.h>
#include <linux/workqueue.h>
#include <linux/rcupdate.h>
#include <linux/rculist.h>
#include <linux/hrtimer.h>
#include <linux/smp.h>
#include <net/net_namespace.h>
#include <linux/ethtool.h>
#include <uapi/linux/if.h>
#define MAX_ADDR_LEN	32
#define NETDEV_ALIGN	32
#define LL_MAX_HEADER	128
#define NAPI_POLL_WEIGHT 64
typedef enum netdev_tx { NETDEV_TX_OK = 0x00, NETDEV_TX_BUSY = 0x10 } netdev_tx_t;
struct net_device;
struct neighbour;
struct hh_cache;
struct header_ops;
struct net_device_path;
struct net_device_path_ctx;
enum tc_setup_type { TC_QUERY_CAPS, TC_SETUP_QDISC_MQPRIO };
struct napi_struct {
	struct list_head	poll_list;
	unsigned long		state;
	int			weight;
	int			(*poll)(struct napi_struct *, int);
	struct net_device	*dev;
	struct list_head	dev_list;
	bool			lkpi_enabled;
	void			*lkpi_os;
};
enum { NAPI_STATE_SCHED, NAPI_STATE_MISSED, NAPI_STATE_DISABLE };
struct net_device_stats {
	unsigned long rx_packets, tx_packets, rx_bytes, tx_bytes, rx_errors, tx_errors,
		      rx_dropped, tx_dropped, multicast, collisions;
};
struct net_device_ops {
	int		(*ndo_init)(struct net_device *dev);
	void		(*ndo_uninit)(struct net_device *dev);
	int		(*ndo_open)(struct net_device *dev);
	int		(*ndo_stop)(struct net_device *dev);
	netdev_tx_t	(*ndo_start_xmit)(struct sk_buff *skb, struct net_device *dev);
	u16		(*ndo_select_queue)(struct net_device *dev, struct sk_buff *skb, struct net_device *sb_dev);
	void		(*ndo_set_rx_mode)(struct net_device *dev);
	int		(*ndo_set_mac_address)(struct net_device *dev, void *addr);
	int		(*ndo_change_mtu)(struct net_device *dev, int new_mtu);
	void		(*ndo_get_stats64)(struct net_device *dev, struct rtnl_link_stats64 *storage);
	netdev_features_t (*ndo_features_check)(struct sk_buff *skb, struct net_device *dev, netdev_features_t features);
};
struct netdev_hw_addr { struct list_head list; unsigned char addr[MAX_ADDR_LEN]; };
struct netdev_hw_addr_list { struct list_head list; int count; };
struct wireless_dev;
struct net_device {
	char			name[16];
	unsigned long		state;
	struct list_head	dev_list;
	netdev_features_t	features, hw_features, wanted_features, vlan_features;
	int			ifindex;
	unsigned int		flags;
	unsigned int		priv_flags;
	unsigned short		type;
	unsigned short		hard_header_len;
	unsigned short		needed_headroom;
	unsigned short		needed_tailroom;
	unsigned int		mtu, min_mtu, max_mtu;
	unsigned char		addr_len;
	unsigned char		addr_assign_type;
	struct netdev_hw_addr_list dev_addrs;
	unsigned char		perm_addr[MAX_ADDR_LEN];
	const unsigned char	*dev_addr;
	unsigned char		lkpi_dev_addr[MAX_ADDR_LEN];
	unsigned char		broadcast[MAX_ADDR_LEN];
	unsigned int		num_tx_queues, real_num_tx_queues;
	const struct net_device_ops *netdev_ops;
	const struct ethtool_ops *ethtool_ops;
	const struct header_ops *header_ops;
	struct wireless_dev	*ieee80211_ptr;
	struct net_device_stats	stats;
	struct netdev_hw_addr_list mc;
	unsigned int		watchdog_timeo;
	struct device		dev;
	bool			needs_free_netdev;
	void			(*priv_destructor)(struct net_device *dev);
	u8			reg_state;
	struct list_head	napi_list;
	unsigned long		lkpi_queue_stopped;	/* bitmap of stopped tx queues */
	void			*lkpi_os;
	char			priv[] __aligned(NETDEV_ALIGN);
};
#define NETREG_REGISTERED 1
#define NET_ADDR_PERM		0
#define NET_ADDR_RANDOM		1
#define NET_ADDR_STOLEN		2
#define NET_ADDR_SET		3
#define for_each_dev_addr(dev, ha) \
	list_for_each_entry_rcu(ha, &(dev)->dev_addrs.list, list)
static inline void *netdev_priv(const struct net_device *dev) { return (void *)dev->priv; }
#define SET_NETDEV_DEV(net, pdev) ((net)->dev.parent = (pdev))
#define SET_NETDEV_DEVTYPE(net, devtype) do { } while (0)
#define NET_NAME_UNKNOWN 0
#define NET_NAME_ENUM 1
#define NET_NAME_USER 3
struct net_device *alloc_netdev_mqs(int sizeof_priv, const char *name, unsigned char name_assign_type,
				    void (*setup)(struct net_device *), unsigned int txqs, unsigned int rxqs);
#define alloc_netdev(sizeof_priv, name, name_assign_type, setup) \
	alloc_netdev_mqs(sizeof_priv, name, name_assign_type, setup, 1, 1)
struct net_device *alloc_netdev_dummy(int sizeof_priv);
void free_netdev(struct net_device *dev);
int register_netdevice(struct net_device *dev);
void unregister_netdevice_queue(struct net_device *dev, struct list_head *head);
static inline void unregister_netdevice(struct net_device *dev) { unregister_netdevice_queue(dev, NULL); }
void unregister_netdevice_many(struct list_head *head);
int register_netdev(struct net_device *dev);
void unregister_netdev(struct net_device *dev);
int dev_alloc_name(struct net_device *dev, const char *name);
void ether_setup(struct net_device *dev);
static inline void __dev_addr_set(struct net_device *dev, const void *addr, size_t len)
{ memcpy(dev->lkpi_dev_addr, addr, len); dev->dev_addr = dev->lkpi_dev_addr; }
static inline void dev_addr_set(struct net_device *dev, const u8 *addr) { __dev_addr_set(dev, addr, dev->addr_len); }
static inline void dev_addr_mod(struct net_device *dev, unsigned int offset, const void *addr, size_t len)
{ memcpy(dev->lkpi_dev_addr + offset, addr, len); }
/* tx queue flow control */
void netif_tx_start_queue_idx(struct net_device *dev, unsigned int q);
void netif_tx_stop_queue_idx(struct net_device *dev, unsigned int q);
static inline void netif_tx_start_all_queues(struct net_device *dev) { unsigned int i; for (i = 0; i < dev->num_tx_queues; i++) netif_tx_start_queue_idx(dev, i); }
static inline void netif_tx_stop_all_queues(struct net_device *dev) { unsigned int i; for (i = 0; i < dev->num_tx_queues; i++) netif_tx_stop_queue_idx(dev, i); }
#define netif_tx_wake_all_queues netif_tx_start_all_queues
static inline void netif_start_queue(struct net_device *dev) { netif_tx_start_queue_idx(dev, 0); }
static inline void netif_stop_queue(struct net_device *dev) { netif_tx_stop_queue_idx(dev, 0); }
static inline void netif_wake_queue(struct net_device *dev) { netif_tx_start_queue_idx(dev, 0); }
static inline bool netif_queue_stopped(const struct net_device *dev) { return dev->lkpi_queue_stopped & 1; }
void netif_carrier_on(struct net_device *dev);
void netif_carrier_off(struct net_device *dev);
bool netif_carrier_ok(const struct net_device *dev);
static inline bool netif_running(const struct net_device *dev) { return dev->flags & IFF_UP; }
static inline bool netif_device_present(const struct net_device *dev) { (void)dev; return true; }
static inline void netif_device_attach(struct net_device *dev) { (void)dev; }
static inline void netif_device_detach(struct net_device *dev) { (void)dev; }
static inline void netif_set_real_num_tx_queues(struct net_device *dev, unsigned int n) { dev->real_num_tx_queues = n; }
int netif_rx(struct sk_buff *skb);
int netif_receive_skb(struct sk_buff *skb);
void netif_receive_skb_list(struct list_head *head);
static inline int netif_rx_ni(struct sk_buff *skb) { return netif_rx(skb); }
#define NET_XMIT_SUCCESS 0
#define NET_XMIT_DROP 1
#define NET_RX_SUCCESS 0
#define NET_RX_DROP 1
int dev_queue_xmit(struct sk_buff *skb);
static inline bool dev_validate_header(const struct net_device *dev, char *ll_header, int len) { (void)dev; (void)ll_header; (void)len; return true; }
/* NAPI: polling runs from a DPC (lkpi/src/napi.c) */
void netif_napi_add_weight(struct net_device *dev, struct napi_struct *napi,
			   int (*poll)(struct napi_struct *, int), int weight);
static inline void netif_napi_add(struct net_device *dev, struct napi_struct *napi, int (*poll)(struct napi_struct *, int))
{ netif_napi_add_weight(dev, napi, poll, NAPI_POLL_WEIGHT); }
#define netif_napi_add_tx netif_napi_add
void netif_napi_del(struct napi_struct *napi);
void napi_enable(struct napi_struct *n);
void napi_disable(struct napi_struct *n);
bool napi_schedule_prep(struct napi_struct *n);
void __napi_schedule(struct napi_struct *n);
#define __napi_schedule_irqoff __napi_schedule
static inline bool napi_schedule(struct napi_struct *n) { if (napi_schedule_prep(n)) { __napi_schedule(n); return true; } return false; }
bool napi_complete_done(struct napi_struct *n, int work_done);
static inline bool napi_complete(struct napi_struct *n) { return napi_complete_done(n, 0); }
void napi_synchronize(const struct napi_struct *n);
void napi_gro_receive(struct napi_struct *napi, struct sk_buff *skb);
static inline void napi_gro_flush(struct napi_struct *napi, bool flush_old) { (void)napi; (void)flush_old; }
static inline struct sk_buff *napi_alloc_skb(struct napi_struct *napi, unsigned int length)
{ (void)napi; return dev_alloc_skb(length); }
/* rtnl: one global mutex */
void rtnl_lock(void);
void rtnl_unlock(void);
int rtnl_trylock(void);
int rtnl_is_locked(void);
#define ASSERT_RTNL() do { } while (0)
#define rtnl_dereference(p) (p)
static inline bool net_ratelimit(void) { return true; }
#define netdev_err(dev, fmt, ...)    printk(KERN_ERR "%s: " fmt, (dev)->name, ##__VA_ARGS__)
#define netdev_warn(dev, fmt, ...)   printk(KERN_WARNING "%s: " fmt, (dev)->name, ##__VA_ARGS__)
#define netdev_info(dev, fmt, ...)   printk(KERN_INFO "%s: " fmt, (dev)->name, ##__VA_ARGS__)
#define netdev_dbg(dev, fmt, ...)    no_printk(fmt, ##__VA_ARGS__)
#define netdev_notice netdev_info
#define net_info_ratelimited(fmt, ...) pr_info_ratelimited(fmt, ##__VA_ARGS__)
#define net_err_ratelimited(fmt, ...) pr_err_ratelimited(fmt, ##__VA_ARGS__)
#define net_warn_ratelimited(fmt, ...) pr_warn_ratelimited(fmt, ##__VA_ARGS__)
#define net_dbg_ratelimited(fmt, ...) no_printk(fmt, ##__VA_ARGS__)
static inline void dev_hold(struct net_device *dev) { (void)dev; }
static inline void dev_put(struct net_device *dev) { (void)dev; }
#define netdev_hold(dev, tracker, gfp) dev_hold(dev)
#define netdev_put(dev, tracker) dev_put(dev)
typedef struct {} netdevice_tracker;
#define for_each_netdev(net, d) for ((d) = NULL; (d); )

#endif

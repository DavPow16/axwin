/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_NETDEVICE_H
#define LKPI_LINUX_NETDEVICE_H

#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/socket.h>
#include <linux/notifier.h>
#include <linux/rhashtable-types.h>
#include <linux/in6.h>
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
enum net_device_path_type { DEV_PATH_ETHERNET = 0, DEV_PATH_VLAN, DEV_PATH_BRIDGE, DEV_PATH_PPPOE,
	DEV_PATH_DSA, DEV_PATH_MTK_WDMA, DEV_PATH_IEEE80211 };
struct net_device_path {
	enum net_device_path_type type;
	const struct net_device *dev;
	union {
		struct { u16 id; __be16 proto; u8 h_dest[6]; } encap;
		struct { u32 wdma_idx; u8 queue; u16 wcid; u8 bss; u8 amsdu; } mtk_wdma;
	};
};
struct net_device_path_ctx {
	const struct net_device *dev;
	u8 daddr[6];
	int num_vlans;
	struct { u16 id; __be16 proto; } vlan[2];
	bool ieee80211;
};
enum netdev_stat_type { NETDEV_PCPU_STAT_NONE, NETDEV_PCPU_STAT_LSTATS, NETDEV_PCPU_STAT_TSTATS, NETDEV_PCPU_STAT_DSTATS };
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
	int		(*ndo_validate_addr)(struct net_device *dev);
	int		(*ndo_setup_tc)(struct net_device *dev, enum tc_setup_type type, void *type_data);
	int		(*ndo_fill_forward_path)(struct net_device_path_ctx *ctx, struct net_device_path *path);
};
struct netdev_hw_addr {
	struct list_head list;
	unsigned char addr[MAX_ADDR_LEN];
	unsigned char type;
	bool global_use;
	int sync_cnt;
	int refcount;
	int synced;
	struct rcu_head rcu_head;
};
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
	bool			netns_immutable;
	enum netdev_stat_type	pcpu_stat_type;
	spinlock_t		lkpi_addr_lock;
	bool			lkpi_listed;
	struct list_head	lkpi_unreg;	/* unregister_netdevice_many() */
	struct list_head	lkpi_todo;	/* freed at rtnl_unlock() */
	void			(*priv_destructor)(struct net_device *dev);
	u8			reg_state;
	struct list_head	napi_list;
	unsigned long		lkpi_queue_stopped;	/* bitmap of stopped tx queues */
	void			*lkpi_os;
	char			priv[] __aligned(NETDEV_ALIGN);
};
#define NETREG_REGISTERED 1
#define NETREG_UNREGISTERED 3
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
enum { __LINK_STATE_START, __LINK_STATE_PRESENT, __LINK_STATE_NOCARRIER };
static inline bool netif_running(const struct net_device *dev) { return test_bit(__LINK_STATE_START, &dev->state); }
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
/* all registered net_devices (one namespace); protected by rtnl / RCU */
extern struct list_head lkpi_netdev_list;
#define for_each_net_rcu(net) for ((net) = &init_net; (net); (net) = NULL)
#define for_each_netdev(net, d) list_for_each_entry(d, &lkpi_netdev_list, dev_list)
#define for_each_netdev_rcu(net, d) list_for_each_entry_rcu(d, &lkpi_netdev_list, dev_list)
struct net_device *dev_get_by_index(struct net *net, int ifindex);
struct net_device *dev_get_by_index_rcu(struct net *net, int ifindex);
struct net_device *__dev_get_by_index(struct net *net, int ifindex);
struct net_device *dev_get_by_name(struct net *net, const char *name);
struct net_device *__dev_get_by_name(struct net *net, const char *name);

/* notifier chain, as in net/core/dev.c */
enum netdev_cmd {
	NETDEV_UP = 1, NETDEV_DOWN, NETDEV_REBOOT, NETDEV_CHANGE, NETDEV_REGISTER,
	NETDEV_UNREGISTER, NETDEV_CHANGEMTU, NETDEV_CHANGEADDR, NETDEV_PRE_CHANGEADDR,
	NETDEV_GOING_DOWN, NETDEV_CHANGENAME, NETDEV_FEAT_CHANGE, NETDEV_BONDING_FAILOVER,
	NETDEV_PRE_UP, NETDEV_PRE_TYPE_CHANGE, NETDEV_POST_TYPE_CHANGE, NETDEV_POST_INIT,
	NETDEV_PRE_UNINIT, NETDEV_RELEASE, NETDEV_NOTIFY_PEERS, NETDEV_JOIN,
	NETDEV_CHANGEUPPER, NETDEV_RESEND_IGMP, NETDEV_PRECHANGEMTU, NETDEV_CHANGEINFODATA,
	NETDEV_BONDING_INFO, NETDEV_PRECHANGEUPPER, NETDEV_CHANGELOWERSTATE,
	NETDEV_UDP_TUNNEL_PUSH_INFO, NETDEV_UDP_TUNNEL_DROP_INFO, NETDEV_CHANGE_TX_QUEUE_LEN,
};
struct netlink_ext_ack;
struct netdev_notifier_info { struct net_device *dev; struct netlink_ext_ack *extack; };
static inline struct net_device *netdev_notifier_info_to_dev(const void *info)
{ return ((const struct netdev_notifier_info *)info)->dev; }
struct notifier_block;
int register_netdevice_notifier(struct notifier_block *nb);
int unregister_netdevice_notifier(struct notifier_block *nb);
int call_netdevice_notifiers(unsigned long val, struct net_device *dev);
int dev_open(struct net_device *dev, struct netlink_ext_ack *extack);
void dev_close(struct net_device *dev);
static inline int dev_change_net_namespace(struct net_device *dev, struct net *net, const char *pat)
{ (void)dev; (void)net; (void)pat; return -EOPNOTSUPP; }
static inline bool netif_is_bridge_port(const struct net_device *dev) { (void)dev; return false; }
void netdev_rss_key_fill(void *buffer, size_t len);
static inline void dev_set_uevent_suppress(struct device *dev, int val) { (void)dev; (void)val; }

/* address lists (after net/core/dev_addr_lists.c) */
void __hw_addr_init(struct netdev_hw_addr_list *list);
int __hw_addr_sync(struct netdev_hw_addr_list *to, struct netdev_hw_addr_list *from, int addr_len);
void __hw_addr_unsync(struct netdev_hw_addr_list *to, struct netdev_hw_addr_list *from, int addr_len);
void __hw_addr_flush(struct netdev_hw_addr_list *list);
int dev_mc_add(struct net_device *dev, const unsigned char *addr);
int dev_mc_del(struct net_device *dev, const unsigned char *addr);
static inline void netif_addr_lock_bh(struct net_device *dev) { spin_lock_bh(&dev->lkpi_addr_lock); }
static inline void netif_addr_unlock_bh(struct net_device *dev) { spin_unlock_bh(&dev->lkpi_addr_lock); }
static inline void netif_addr_lock(struct net_device *dev) { spin_lock(&dev->lkpi_addr_lock); }
static inline void netif_addr_unlock(struct net_device *dev) { spin_unlock(&dev->lkpi_addr_lock); }

/* software stats: one set per device, updated under the caller's context */
static inline void dev_sw_netstats_rx_add(struct net_device *dev, unsigned int len)
{ dev->stats.rx_packets++; dev->stats.rx_bytes += len; }
static inline void dev_sw_netstats_tx_add(struct net_device *dev, unsigned int packets, unsigned int len)
{ dev->stats.tx_packets += packets; dev->stats.tx_bytes += len; }
static inline void netdev_set_default_ethtool_ops(struct net_device *dev, const struct ethtool_ops *ops)
{ if (!dev->ethtool_ops) dev->ethtool_ops = ops; }
/* no qdiscs: frames go straight to the driver */
static inline bool qdisc_all_tx_empty(const struct net_device *dev) { (void)dev; return true; }
#define netdev_hw_addr_list_count(l) ((l)->count)
#define netdev_hw_addr_list_empty(l) ((l)->count == 0)
#define netdev_hw_addr_list_for_each(ha, l) list_for_each_entry(ha, &(l)->list, list)
#define netdev_mc_count(dev) netdev_hw_addr_list_count(&(dev)->mc)
#define netdev_mc_empty(dev) netdev_hw_addr_list_empty(&(dev)->mc)
#define netdev_for_each_mc_addr(ha, dev) netdev_hw_addr_list_for_each(ha, &(dev)->mc)

#endif

/*
 * net_device and NAPI.
 *
 * NAPI polling runs from a DPC. Received packets handed to the "stack"
 * (netif_receive_skb & co.) go to a per-netdev hook installed by the
 * NDIS front end; without one they are dropped.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <linux/kernel.h>
#include <linux/netdevice.h>
#include <linux/etherdevice.h>
#include <linux/slab.h>
#include <linux/mutex.h>
#include <linux/errno.h>
#include <linux/notifier.h>
#include <linux/random.h>
#include <linux/rcupdate.h>
#include <lkpi/os.h>
#include <lkpi/netdev.h>

#include <net/sock.h>
/* the kernel's own netlink socket (portid 0), used by genetlink.c */
struct sock lkpi_genl_kernel_sock = { .sk_net = &init_net, .sk_protocol = 16 /* NETLINK_GENERIC */ };
struct net init_net = { .genl_sock = &lkpi_genl_kernel_sock };
struct kobj_ns_type_operations { int unused; };
const struct kobj_ns_type_operations net_ns_type_operations;

/* ---- rtnl ---- */

static DEFINE_MUTEX(lkpi_rtnl);

void rtnl_lock(void)
{
	mutex_lock(&lkpi_rtnl);
}

/*
 * Unregistered devices are freed after the rtnl is dropped, as in
 * netdev_run_todo(): callers keep using a device's private area after
 * unregister_netdevice() until they unlock (cfg80211 does exactly that).
 */
static LIST_HEAD(lkpi_net_todo);	/* rtnl */

static void netdev_run_todo(struct list_head *list)
{
	struct net_device *dev, *tmp;

	synchronize_rcu();
	list_for_each_entry_safe(dev, tmp, list, lkpi_todo) {
		list_del(&dev->lkpi_todo);
		if (dev->priv_destructor)
			dev->priv_destructor(dev);
		if (dev->needs_free_netdev)
			free_netdev(dev);
	}
}

void rtnl_unlock(void)
{
	LIST_HEAD(todo);

	list_splice_init(&lkpi_net_todo, &todo);
	mutex_unlock(&lkpi_rtnl);
	if (!list_empty(&todo))
		netdev_run_todo(&todo);
}

int rtnl_trylock(void)
{
	return mutex_trylock(&lkpi_rtnl);
}

int rtnl_is_locked(void)
{
	return mutex_is_locked(&lkpi_rtnl);
}

/* ---- net_device ---- */

static atomic_t lkpi_ifindex = ATOMIC_INIT(0);

struct net_device *alloc_netdev_mqs(int sizeof_priv, const char *name, unsigned char name_assign_type,
				    void (*setup)(struct net_device *), unsigned int txqs, unsigned int rxqs)
{
	struct net_device *dev;

	(void)name_assign_type; (void)rxqs;
	dev = kzalloc(sizeof(*dev) + ALIGN(sizeof_priv, NETDEV_ALIGN) + NETDEV_ALIGN, GFP_KERNEL);
	if (!dev)
		return NULL;
	strscpy(dev->name, name ? name : "wlan%d", sizeof(dev->name));
	dev->num_tx_queues = dev->real_num_tx_queues = txqs ? txqs : 1;
	dev->dev_addr = dev->lkpi_dev_addr;
	dev->mtu = 1500;
	set_bit(__LINK_STATE_NOCARRIER, &dev->state);	/* until a driver says otherwise */
	INIT_LIST_HEAD(&dev->napi_list);
	__hw_addr_init(&dev->dev_addrs);
	__hw_addr_init(&dev->mc);
	spin_lock_init(&dev->lkpi_addr_lock);
	if (setup)
		setup(dev);
	return dev;
}

struct net_device *alloc_netdev_dummy(int sizeof_priv)
{
	return alloc_netdev_mqs(sizeof_priv, "dummy#", NET_NAME_ENUM, NULL, 1, 1);
}

void free_netdev(struct net_device *dev)
{
	struct napi_struct *n, *tmp;

	if (!dev)
		return;
	list_for_each_entry_safe(n, tmp, &dev->napi_list, dev_list)
		netif_napi_del(n);
	__hw_addr_flush(&dev->mc);
	__hw_addr_flush(&dev->dev_addrs);
	kfree(dev);
}

void ether_setup(struct net_device *dev)
{
	dev->type = 1;	/* ARPHRD_ETHER */
	dev->hard_header_len = ETH_HLEN;
	dev->mtu = ETH_DATA_LEN;
	dev->min_mtu = ETH_MIN_MTU;
	dev->max_mtu = ETH_DATA_LEN;
	dev->addr_len = ETH_ALEN;
	dev->flags = IFF_BROADCAST | IFF_MULTICAST;
	eth_broadcast_addr(dev->broadcast);
}

int dev_alloc_name(struct net_device *dev, const char *name)
{
	char buf[IFNAMSIZ];
	int i;

	/* lowest free number, like the kernel (wlan0, wlan1, ...) */
	for (i = 0; i < 1000; i++) {
		snprintf(buf, sizeof(buf), name, i);
		if (!__dev_get_by_name(&init_net, buf)) {
			strscpy(dev->name, buf, sizeof(dev->name));
			return i;
		}
	}
	return -ENFILE;
}

/* ---- the one network namespace ---- */

#include <net/netns/generic.h>
#define LKPI_NET_GEN_MAX 8
static void *lkpi_net_gen[LKPI_NET_GEN_MAX];
static unsigned int lkpi_net_gen_ids = 1;	/* 0: no storage */

int register_pernet_device(struct pernet_operations *ops)
{
	int ret;

	if (ops->id && ops->size) {
		if (lkpi_net_gen_ids >= LKPI_NET_GEN_MAX)
			return -ENOSPC;
		*ops->id = lkpi_net_gen_ids++;
		lkpi_net_gen[*ops->id] = kzalloc(ops->size, GFP_KERNEL);
		if (!lkpi_net_gen[*ops->id])
			return -ENOMEM;
	}
	ret = ops->init ? ops->init(&init_net) : 0;
	if (ret && ops->id && ops->size) {
		kfree(lkpi_net_gen[*ops->id]);
		lkpi_net_gen[*ops->id] = NULL;
	}
	return ret;
}

void unregister_pernet_device(struct pernet_operations *ops)
{
	if (ops->pre_exit)
		ops->pre_exit(&init_net);
	if (ops->exit)
		ops->exit(&init_net);
	if (ops->id && ops->size) {
		kfree(lkpi_net_gen[*ops->id]);
		lkpi_net_gen[*ops->id] = NULL;
	}
}

void *net_generic(const struct net *net, unsigned int id)
{
	(void)net;
	return id < LKPI_NET_GEN_MAX ? lkpi_net_gen[id] : NULL;
}

/* ---- registration, notifiers, open/close (after net/core/dev.c) ---- */

LIST_HEAD(lkpi_netdev_list);
static struct notifier_block *lkpi_netdev_chain;	/* rtnl */

int call_netdevice_notifiers(unsigned long val, struct net_device *dev)
{
	struct netdev_notifier_info info = { .dev = dev };
	struct notifier_block *nb;
	int ret = NOTIFY_DONE;

	for (nb = lkpi_netdev_chain; nb; nb = nb->next) {
		ret = nb->notifier_call(nb, val, &info);
		if (ret & NOTIFY_STOP_MASK)
			break;
	}
	return ret;
}

int register_netdevice_notifier(struct notifier_block *nb)
{
	struct notifier_block **p;
	struct net_device *dev;

	rtnl_lock();
	for (p = &lkpi_netdev_chain; *p && (*p)->priority >= nb->priority; p = &(*p)->next)
		;
	nb->next = *p;
	*p = nb;
	/* replay, as the kernel does, for devices that already exist */
	list_for_each_entry(dev, &lkpi_netdev_list, dev_list) {
		nb->notifier_call(nb, NETDEV_REGISTER, &(struct netdev_notifier_info){ .dev = dev });
		if (dev->flags & IFF_UP)
			nb->notifier_call(nb, NETDEV_UP, &(struct netdev_notifier_info){ .dev = dev });
	}
	rtnl_unlock();
	return 0;
}

int unregister_netdevice_notifier(struct notifier_block *nb)
{
	struct notifier_block **p;

	rtnl_lock();
	for (p = &lkpi_netdev_chain; *p; p = &(*p)->next) {
		if (*p == nb) {
			*p = nb->next;
			break;
		}
	}
	rtnl_unlock();
	return 0;
}

int register_netdevice(struct net_device *dev)
{
	int ret;

	ASSERT_RTNL();
	if (strchr(dev->name, '%'))
		dev_alloc_name(dev, dev->name);
	if (dev->netdev_ops && dev->netdev_ops->ndo_init) {
		ret = dev->netdev_ops->ndo_init(dev);
		if (ret)
			return ret > 0 ? -EIO : ret;
	}
	ret = notifier_to_errno(call_netdevice_notifiers(NETDEV_POST_INIT, dev));
	if (ret)
		goto uninit;
	dev->ifindex = atomic_inc_return(&lkpi_ifindex);
	set_bit(__LINK_STATE_PRESENT, &dev->state);
	dev->reg_state = NETREG_REGISTERED;
	list_add_tail_rcu(&dev->dev_list, &lkpi_netdev_list);
	dev->lkpi_listed = true;
	ret = notifier_to_errno(call_netdevice_notifiers(NETDEV_REGISTER, dev));
	if (ret) {
		unregister_netdevice(dev);
		return ret;
	}
	lkpi_netdev_notify(dev, LKPI_NETDEV_REGISTER);
	return 0;
uninit:
	if (dev->netdev_ops && dev->netdev_ops->ndo_uninit)
		dev->netdev_ops->ndo_uninit(dev);
	return ret;
}

int register_netdev(struct net_device *dev)
{
	int r;

	rtnl_lock();
	r = register_netdevice(dev);
	rtnl_unlock();
	return r;
}

static void unregister_netdevice_now(struct net_device *dev)
{
	if (dev->flags & IFF_UP)
		dev_close(dev);
	if (dev->lkpi_listed) {
		list_del_rcu(&dev->dev_list);
		dev->lkpi_listed = false;
		lkpi_netdev_notify(dev, LKPI_NETDEV_UNREGISTER);
		call_netdevice_notifiers(NETDEV_UNREGISTER, dev);
	}
	if (dev->netdev_ops && dev->netdev_ops->ndo_uninit)
		dev->netdev_ops->ndo_uninit(dev);
	dev->reg_state = NETREG_UNREGISTERED;
	list_add_tail(&dev->lkpi_todo, &lkpi_net_todo);	/* freed at rtnl_unlock() */
}

void unregister_netdevice_queue(struct net_device *dev, struct list_head *head)
{
	ASSERT_RTNL();
	if (head)
		list_add_tail(&dev->lkpi_unreg, head);	/* unregister_netdevice_many() */
	else
		unregister_netdevice_now(dev);
}

void unregister_netdevice_many(struct list_head *head)
{
	struct net_device *dev, *tmp;

	list_for_each_entry_safe(dev, tmp, head, lkpi_unreg) {
		list_del(&dev->lkpi_unreg);
		unregister_netdevice_now(dev);
	}
}

void unregister_netdev(struct net_device *dev)
{
	rtnl_lock();
	unregister_netdevice(dev);
	rtnl_unlock();
}

int dev_open(struct net_device *dev, struct netlink_ext_ack *extack)
{
	int ret;

	(void)extack;
	ASSERT_RTNL();
	if (dev->flags & IFF_UP)
		return 0;
	ret = notifier_to_errno(call_netdevice_notifiers(NETDEV_PRE_UP, dev));
	if (ret)
		return ret;
	set_bit(__LINK_STATE_START, &dev->state);
	if (dev->netdev_ops && dev->netdev_ops->ndo_open) {
		ret = dev->netdev_ops->ndo_open(dev);
		if (ret) {
			clear_bit(__LINK_STATE_START, &dev->state);
			return ret;
		}
	}
	dev->flags |= IFF_UP;
	call_netdevice_notifiers(NETDEV_UP, dev);
	return 0;
}

void dev_close(struct net_device *dev)
{
	ASSERT_RTNL();
	if (!(dev->flags & IFF_UP))
		return;
	call_netdevice_notifiers(NETDEV_GOING_DOWN, dev);
	clear_bit(__LINK_STATE_START, &dev->state);
	synchronize_rcu();	/* in-flight transmits see !netif_running */
	if (dev->netdev_ops && dev->netdev_ops->ndo_stop)
		dev->netdev_ops->ndo_stop(dev);
	dev->flags &= ~IFF_UP;
	call_netdevice_notifiers(NETDEV_DOWN, dev);
}

struct net_device *dev_get_by_index_rcu(struct net *net, int ifindex)
{
	struct net_device *dev;

	(void)net;
	list_for_each_entry_rcu(dev, &lkpi_netdev_list, dev_list)
		if (dev->ifindex == ifindex)
			return dev;
	return NULL;
}

struct net_device *__dev_get_by_index(struct net *net, int ifindex)
{
	return dev_get_by_index_rcu(net, ifindex);
}

struct net_device *dev_get_by_index(struct net *net, int ifindex)
{
	struct net_device *dev;

	rcu_read_lock();
	dev = dev_get_by_index_rcu(net, ifindex);
	if (dev)
		dev_hold(dev);
	rcu_read_unlock();
	return dev;
}

struct net_device *__dev_get_by_name(struct net *net, const char *name)
{
	struct net_device *dev;

	(void)net;
	list_for_each_entry_rcu(dev, &lkpi_netdev_list, dev_list)
		if (!strcmp(dev->name, name))
			return dev;
	return NULL;
}

struct net_device *dev_get_by_name(struct net *net, const char *name)
{
	struct net_device *dev;

	rcu_read_lock();
	dev = __dev_get_by_name(net, name);
	if (dev)
		dev_hold(dev);
	rcu_read_unlock();
	return dev;
}

void netdev_rss_key_fill(void *buffer, size_t len)
{
	static u8 key[52];
	static bool init;

	if (!init) {
		get_random_bytes(key, sizeof(key));
		init = true;
	}
	memcpy(buffer, key, min(len, sizeof(key)));
	if (len > sizeof(key))
		memset((u8 *)buffer + sizeof(key), 0, len - sizeof(key));
}

void netif_tx_start_queue_idx(struct net_device *dev, unsigned int q)
{
	bool was = test_and_clear_bit(q, &dev->lkpi_queue_stopped);

	if (was)
		lkpi_netdev_notify(dev, LKPI_NETDEV_TX_WAKE);
}

void netif_tx_stop_queue_idx(struct net_device *dev, unsigned int q)
{
	set_bit(q, &dev->lkpi_queue_stopped);
}

/* carrier is the __LINK_STATE_NOCARRIER bit, as in the kernel; it must
 * not share a bit with __LINK_STATE_START (netif_running) */
void netif_carrier_on(struct net_device *dev)
{
	if (test_and_clear_bit(__LINK_STATE_NOCARRIER, &dev->state))
		lkpi_netdev_notify(dev, LKPI_NETDEV_CARRIER_ON);
}

void netif_carrier_off(struct net_device *dev)
{
	if (!test_and_set_bit(__LINK_STATE_NOCARRIER, &dev->state))
		lkpi_netdev_notify(dev, LKPI_NETDEV_CARRIER_OFF);
}

bool netif_carrier_ok(const struct net_device *dev)
{
	return !test_bit(__LINK_STATE_NOCARRIER, &dev->state);
}

/* ---- front-end hooks ---- */

static const struct lkpi_netdev_ops *lkpi_nd_ops;

void lkpi_netdev_set_ops(const struct lkpi_netdev_ops *ops)
{
	lkpi_nd_ops = ops;
}

void lkpi_netdev_notify(struct net_device *dev, enum lkpi_netdev_event ev)
{
	if (lkpi_nd_ops && lkpi_nd_ops->event)
		lkpi_nd_ops->event(dev, ev);
}

int netif_receive_skb(struct sk_buff *skb)
{
	if (lkpi_nd_ops && lkpi_nd_ops->rx && skb->dev)
		return lkpi_nd_ops->rx(skb->dev, skb);
	kfree_skb(skb);
	return NET_RX_DROP;
}

int netif_rx(struct sk_buff *skb)
{
	return netif_receive_skb(skb);
}

void netif_receive_skb_list(struct list_head *head)
{
	struct sk_buff *skb, *next;

	list_for_each_entry_safe(skb, next, head, list) {
		skb_list_del_init(skb);
		netif_receive_skb(skb);
	}
}

void napi_gro_receive(struct napi_struct *napi, struct sk_buff *skb)
{
	(void)napi;
	netif_receive_skb(skb);
}

int dev_queue_xmit(struct sk_buff *skb)
{
	struct net_device *dev = skb->dev;

	if (dev && dev->netdev_ops && dev->netdev_ops->ndo_start_xmit)
		return dev->netdev_ops->ndo_start_xmit(skb, dev);
	kfree_skb(skb);
	return NET_XMIT_DROP;
}

/* ---- NAPI ---- */

#define NAPI_MAX_ROUNDS 8

static void lkpi_napi_dpc(void *ctx)
{
	struct napi_struct *n = ctx;
	int rounds;

	for (rounds = 0; rounds < NAPI_MAX_ROUNDS; rounds++) {
		int work = n->poll(n, n->weight);

		if (work < n->weight || !test_bit(NAPI_STATE_SCHED, &n->state))
			return;
	}
	/* still busy: give other DPCs a turn */
	if (test_bit(NAPI_STATE_SCHED, &n->state))
		lkpi_os_dpc_queue(n->lkpi_os);
}

void netif_napi_add_weight(struct net_device *dev, struct napi_struct *napi,
			   int (*poll)(struct napi_struct *, int), int weight)
{
	napi->dev = dev;
	napi->poll = poll;
	napi->weight = weight;
	napi->state = BIT(NAPI_STATE_SCHED);	/* disabled until napi_enable() */
	napi->lkpi_os = kzalloc(LKPI_OS_KDPC_SIZE, GFP_KERNEL);
	if (napi->lkpi_os)
		lkpi_os_dpc_init(napi->lkpi_os, lkpi_napi_dpc, napi);
	INIT_LIST_HEAD(&napi->poll_list);
	if (dev)
		list_add_tail(&napi->dev_list, &dev->napi_list);
	else
		INIT_LIST_HEAD(&napi->dev_list);
}

void netif_napi_del(struct napi_struct *napi)
{
	if (napi->lkpi_os) {
		lkpi_os_dpc_remove(napi->lkpi_os);
		kfree(napi->lkpi_os);
		napi->lkpi_os = NULL;
	}
	list_del_init(&napi->dev_list);
}

void napi_enable(struct napi_struct *n)
{
	n->state = 0;
	n->lkpi_enabled = true;
}

void napi_disable(struct napi_struct *n)
{
	set_bit(NAPI_STATE_DISABLE, &n->state);
	while (test_and_set_bit(NAPI_STATE_SCHED, &n->state))
		msleep(1);
	n->lkpi_enabled = false;
	clear_bit(NAPI_STATE_DISABLE, &n->state);
}

bool napi_schedule_prep(struct napi_struct *n)
{
	if (test_bit(NAPI_STATE_DISABLE, &n->state))
		return false;
	if (test_and_set_bit(NAPI_STATE_SCHED, &n->state)) {
		set_bit(NAPI_STATE_MISSED, &n->state);
		return false;
	}
	return true;
}

void __napi_schedule(struct napi_struct *n)
{
	if (n->lkpi_os)
		lkpi_os_dpc_queue(n->lkpi_os);
}

bool napi_complete_done(struct napi_struct *n, int work_done)
{
	(void)work_done;
	if (test_and_clear_bit(NAPI_STATE_MISSED, &n->state)) {
		/* new work arrived while polling: stay scheduled */
		__napi_schedule(n);
		return false;
	}
	clear_bit(NAPI_STATE_SCHED, &n->state);
	return true;
}

void napi_synchronize(const struct napi_struct *n)
{
	while (test_bit(NAPI_STATE_SCHED, &n->state) && !test_bit(NAPI_STATE_DISABLE, &n->state))
		msleep(1);
}

u32 ethtool_op_get_link(struct net_device *dev)
{
	return netif_carrier_ok(dev);
}

/* ---- hardware address lists (after net/core/dev_addr_lists.c) ---- */

void __hw_addr_init(struct netdev_hw_addr_list *list)
{
	INIT_LIST_HEAD(&list->list);
	list->count = 0;
}

static struct netdev_hw_addr *hw_addr_find(struct netdev_hw_addr_list *list,
					   const unsigned char *addr, int addr_len)
{
	struct netdev_hw_addr *ha;

	list_for_each_entry(ha, &list->list, list)
		if (!memcmp(ha->addr, addr, addr_len))
			return ha;
	return NULL;
}

static int hw_addr_add(struct netdev_hw_addr_list *list, const unsigned char *addr,
		       int addr_len, bool sync, int sync_count)
{
	struct netdev_hw_addr *ha = hw_addr_find(list, addr, addr_len);

	if (ha) {
		if (sync) {
			if (ha->synced && sync_count)
				return -EEXIST;
			ha->synced++;
		}
		ha->refcount++;
		return 0;
	}
	ha = kzalloc(sizeof(*ha), GFP_ATOMIC);
	if (!ha)
		return -ENOMEM;
	memcpy(ha->addr, addr, addr_len);
	ha->refcount = 1;
	ha->synced = sync ? 1 : 0;
	list_add_tail_rcu(&ha->list, &list->list);
	list->count++;
	return 0;
}

static void hw_addr_del_entry(struct netdev_hw_addr_list *list, struct netdev_hw_addr *ha, bool sync)
{
	if (sync && ha->synced)
		ha->synced--;
	if (--ha->refcount)
		return;
	list_del_rcu(&ha->list);
	kfree_rcu(ha, rcu_head);
	list->count--;
}

static int hw_addr_del(struct netdev_hw_addr_list *list, const unsigned char *addr,
		       int addr_len, bool sync)
{
	struct netdev_hw_addr *ha = hw_addr_find(list, addr, addr_len);

	if (!ha)
		return -ENOENT;
	hw_addr_del_entry(list, ha, sync);
	return 0;
}

int __hw_addr_sync(struct netdev_hw_addr_list *to, struct netdev_hw_addr_list *from, int addr_len)
{
	struct netdev_hw_addr *ha, *tmp;
	int err = 0;

	list_for_each_entry_safe(ha, tmp, &from->list, list) {
		if (!ha->sync_cnt) {
			err = hw_addr_add(to, ha->addr, addr_len, true, ha->sync_cnt);
			if (err)
				break;
			ha->sync_cnt++;
			ha->refcount++;
		} else if (ha->refcount == 1) {
			/* removed from 'from' since the last sync */
			hw_addr_del(to, ha->addr, addr_len, true);
			ha->sync_cnt--;
			hw_addr_del_entry(from, ha, false);
		}
	}
	return err;
}

void __hw_addr_unsync(struct netdev_hw_addr_list *to, struct netdev_hw_addr_list *from, int addr_len)
{
	struct netdev_hw_addr *ha, *tmp;

	list_for_each_entry_safe(ha, tmp, &from->list, list) {
		if (ha->sync_cnt) {
			hw_addr_del(to, ha->addr, addr_len, true);
			ha->sync_cnt--;
			hw_addr_del_entry(from, ha, false);
		}
	}
}

void __hw_addr_flush(struct netdev_hw_addr_list *list)
{
	struct netdev_hw_addr *ha, *tmp;

	list_for_each_entry_safe(ha, tmp, &list->list, list) {
		list_del_rcu(&ha->list);
		kfree_rcu(ha, rcu_head);
	}
	list->count = 0;
}

/* multicast list changes from the front end, then ndo_set_rx_mode */
int dev_mc_add(struct net_device *dev, const unsigned char *addr)
{
	int err;

	netif_addr_lock_bh(dev);
	err = hw_addr_add(&dev->mc, addr, dev->addr_len, false, 0);
	netif_addr_unlock_bh(dev);
	if (!err && dev->netdev_ops && dev->netdev_ops->ndo_set_rx_mode)
		dev->netdev_ops->ndo_set_rx_mode(dev);
	return err;
}

int dev_mc_del(struct net_device *dev, const unsigned char *addr)
{
	int err;

	netif_addr_lock_bh(dev);
	err = hw_addr_del(&dev->mc, addr, dev->addr_len, false);
	netif_addr_unlock_bh(dev);
	if (!err && dev->netdev_ops && dev->netdev_ops->ndo_set_rx_mode)
		dev->netdev_ops->ndo_set_rx_mode(dev);
	return err;
}

/* ---- Ethernet helpers (net/ethernet/eth.c) ---- */

__be16 eth_type_trans(struct sk_buff *skb, struct net_device *dev)
{
	const struct ethhdr *eth;

	skb->dev = dev;
	skb_reset_mac_header(skb);
	eth = (const struct ethhdr *)skb->data;
	skb_pull_inline(skb, ETH_HLEN);

	if (unlikely(!ether_addr_equal_64bits(eth->h_dest, dev->dev_addr))) {
		if (is_multicast_ether_addr(eth->h_dest))
			skb->pkt_type = is_broadcast_ether_addr(eth->h_dest) ?
					PACKET_BROADCAST : PACKET_MULTICAST;
		else
			skb->pkt_type = PACKET_OTHERHOST;
	}
	if (likely(eth_proto_is_802_3(eth->h_proto)))
		return eth->h_proto;
	/* 802.3 length field: raw 802.2 LLC */
	return htons(ETH_P_802_2);
}

int eth_mac_addr(struct net_device *dev, void *p)
{
	struct sockaddr *addr = p;

	if (netif_running(dev))
		return -EBUSY;
	if (!is_valid_ether_addr((const u8 *)addr->sa_data))
		return -EADDRNOTAVAIL;
	eth_hw_addr_set(dev, (const u8 *)addr->sa_data);
	return 0;
}

int eth_validate_addr(struct net_device *dev)
{
	return is_valid_ether_addr(dev->dev_addr) ? 0 : -EADDRNOTAVAIL;
}

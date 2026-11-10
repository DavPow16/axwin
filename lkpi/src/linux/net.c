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
#include <lkpi/os.h>
#include <lkpi/netdev.h>

struct net init_net;

/* ---- rtnl ---- */

static DEFINE_MUTEX(lkpi_rtnl);

void rtnl_lock(void)
{
	mutex_lock(&lkpi_rtnl);
}

void rtnl_unlock(void)
{
	mutex_unlock(&lkpi_rtnl);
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
	INIT_LIST_HEAD(&dev->napi_list);
	INIT_LIST_HEAD(&dev->dev_addrs.list);
	INIT_LIST_HEAD(&dev->mc.list);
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

	snprintf(buf, sizeof(buf), name, atomic_read(&lkpi_ifindex));
	strscpy(dev->name, buf, sizeof(dev->name));
	return 0;
}

int register_netdevice(struct net_device *dev)
{
	if (strchr(dev->name, '%'))
		dev_alloc_name(dev, dev->name);
	dev->ifindex = atomic_inc_return(&lkpi_ifindex);
	dev->reg_state = NETREG_REGISTERED;
	if (dev->netdev_ops && dev->netdev_ops->ndo_init)
		return dev->netdev_ops->ndo_init(dev);
	lkpi_netdev_notify(dev, LKPI_NETDEV_REGISTER);
	return 0;
}

int register_netdev(struct net_device *dev)
{
	int r;

	rtnl_lock();
	r = register_netdevice(dev);
	rtnl_unlock();
	return r;
}

void unregister_netdevice_queue(struct net_device *dev, struct list_head *head)
{
	(void)head;
	lkpi_netdev_notify(dev, LKPI_NETDEV_UNREGISTER);
	if (dev->netdev_ops && dev->netdev_ops->ndo_uninit)
		dev->netdev_ops->ndo_uninit(dev);
	dev->reg_state = 0;
	if (dev->priv_destructor)
		dev->priv_destructor(dev);
	if (dev->needs_free_netdev)
		free_netdev(dev);
}

void unregister_netdevice_many(struct list_head *head)
{
	(void)head;
}

void unregister_netdev(struct net_device *dev)
{
	rtnl_lock();
	unregister_netdevice(dev);
	rtnl_unlock();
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

void netif_carrier_on(struct net_device *dev)
{
	if (!test_and_set_bit(0, &dev->state))
		lkpi_netdev_notify(dev, LKPI_NETDEV_CARRIER_ON);
}

void netif_carrier_off(struct net_device *dev)
{
	if (test_and_clear_bit(0, &dev->state))
		lkpi_netdev_notify(dev, LKPI_NETDEV_CARRIER_OFF);
}

bool netif_carrier_ok(const struct net_device *dev)
{
	return test_bit(0, &dev->state);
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

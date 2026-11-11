// SPDX-License-Identifier: GPL-2.0-only
/*
 * Host test helper: turn mac80211_hwsim's second radio (wlan1) into a
 * beaconing AP "axtest" on channel 1, through nl80211 like hostapd would
 * (SET_INTERFACE, START_AP). scantest on wlan0 should then find it.
 *
 * Linked before scantest.o so it runs first within initcall level "o".
 */
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/netdevice.h>
#include <linux/etherdevice.h>
#include <linux/ieee80211.h>
#include <linux/skbuff.h>
#include <net/netlink.h>
#include <net/genetlink.h>
#include <uapi/linux/nl80211.h>
#include <lkpi/genl.h>

#define AP_SSID "axtest"

int hwsim_ap_ready;	/* read by the host harness */

static struct lkpi_nl_endpoint *ep;
static int errors;

static void ap_rx(void *ctx, struct sk_buff *skb)
{
	struct nlmsghdr *nlh = nlmsg_hdr(skb);

	(void)ctx;
	if (nlh->nlmsg_type == NLMSG_ERROR) {
		struct nlmsgerr *e = nlmsg_data(nlh);

		if (e->error) {
			pr_info("hwsim_ap: request %u failed: %d\n", nlh->nlmsg_seq, e->error);
			errors++;
		}
	}
	kfree_skb(skb);
}

static struct sk_buff *ap_msg(int family, u8 cmd, struct nlmsghdr **nlhp)
{
	static u32 seq;
	struct sk_buff *skb = nlmsg_new(NLMSG_DEFAULT_SIZE, GFP_KERNEL);
	struct genlmsghdr *g;

	if (!skb)
		return NULL;
	*nlhp = nlmsg_put(skb, lkpi_nl_portid(ep), ++seq, family, GENL_HDRLEN, NLM_F_REQUEST | NLM_F_ACK);
	g = nlmsg_data(*nlhp);
	g->cmd = cmd;
	g->version = 0;
	g->reserved = 0;
	return skb;
}

static int __init hwsim_ap_init(void)
{
	static const u8 rates[] = { WLAN_EID_SUPP_RATES, 4, 0x82, 0x84, 0x8b, 0x96 };
	u8 head[64], *p;
	struct ieee80211_mgmt *mgmt = (void *)head;
	struct net_device *dev;
	struct nlmsghdr *nlh;
	struct sk_buff *msg;
	int family, ifindex;

	family = lkpi_genl_family_id(NL80211_GENL_NAME);
	ep = lkpi_nl_open(ap_rx, NULL);
	if (family < 0 || !ep)
		return 0;
	rtnl_lock();
	dev = __dev_get_by_name(&init_net, "wlan1");
	ifindex = dev ? dev->ifindex : 0;
	if (dev)
		memset(mgmt, 0, sizeof(head));
	if (dev) {
		mgmt->frame_control = cpu_to_le16(IEEE80211_FTYPE_MGMT | IEEE80211_STYPE_BEACON);
		eth_broadcast_addr(mgmt->da);
		ether_addr_copy(mgmt->sa, dev->dev_addr);
		ether_addr_copy(mgmt->bssid, dev->dev_addr);
	}
	rtnl_unlock();
	if (!ifindex) {
		pr_info("hwsim_ap: no wlan1\n");
		return 0;
	}

	mgmt->u.beacon.beacon_int = cpu_to_le16(100);
	mgmt->u.beacon.capab_info = cpu_to_le16(WLAN_CAPABILITY_ESS);
	p = mgmt->u.beacon.variable;
	*p++ = WLAN_EID_SSID;
	*p++ = sizeof(AP_SSID) - 1;
	memcpy(p, AP_SSID, sizeof(AP_SSID) - 1);
	p += sizeof(AP_SSID) - 1;
	memcpy(p, rates, sizeof(rates));
	p += sizeof(rates);
	*p++ = WLAN_EID_DS_PARAMS;
	*p++ = 1;
	*p++ = 1;

	msg = ap_msg(family, NL80211_CMD_SET_INTERFACE, &nlh);
	nla_put_u32(msg, NL80211_ATTR_IFINDEX, ifindex);
	nla_put_u32(msg, NL80211_ATTR_IFTYPE, NL80211_IFTYPE_AP);
	nlmsg_end(msg, nlh);
	lkpi_nl_send(ep, msg);

	rtnl_lock();
	dev = __dev_get_by_index(&init_net, ifindex);
	if (dev)
		dev_open(dev, NULL);
	rtnl_unlock();

	msg = ap_msg(family, NL80211_CMD_START_AP, &nlh);
	nla_put_u32(msg, NL80211_ATTR_IFINDEX, ifindex);
	nla_put(msg, NL80211_ATTR_BEACON_HEAD, p - head, head);
	nla_put(msg, NL80211_ATTR_BEACON_TAIL, 0, "");
	nla_put_u32(msg, NL80211_ATTR_BEACON_INTERVAL, 100);
	nla_put_u32(msg, NL80211_ATTR_DTIM_PERIOD, 2);
	nla_put(msg, NL80211_ATTR_SSID, sizeof(AP_SSID) - 1, AP_SSID);
	nla_put_u32(msg, NL80211_ATTR_HIDDEN_SSID, NL80211_HIDDEN_SSID_NOT_IN_USE);
	nla_put_u32(msg, NL80211_ATTR_AUTH_TYPE, NL80211_AUTHTYPE_OPEN_SYSTEM);
	nla_put_u32(msg, NL80211_ATTR_WIPHY_FREQ, 2412);
	nla_put_u32(msg, NL80211_ATTR_CHANNEL_WIDTH, NL80211_CHAN_WIDTH_20_NOHT);
	nla_put_u32(msg, NL80211_ATTR_CENTER_FREQ1, 2412);
	nlmsg_end(msg, nlh);
	lkpi_nl_send(ep, msg);

	pr_info("hwsim_ap: AP \"%s\" on wlan1: %s\n", AP_SSID, errors ? "FAILED" : "up");
	WRITE_ONCE(hwsim_ap_ready, errors ? -1 : 1);
	return 0;
}

static void __exit hwsim_ap_exit(void)
{
	if (ep)
		lkpi_nl_close(ep);
}

module_init(hwsim_ap_init);
module_exit(hwsim_ap_exit);

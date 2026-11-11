// SPDX-License-Identifier: GPL-2.0-only
/*
 * Host test helper: a minimal hostapd on mac80211_hwsim's second radio.
 *
 * wlan1 becomes a beaconing open AP "axtest" on channel 1, set up through
 * nl80211 like hostapd does (SET_INTERFACE, START_AP). Authentication and
 * association requests are received with REGISTER_FRAME and answered with
 * FRAME; associated stations are added with NEW_STATION. Enough for a
 * station to scan, connect and pass data.
 *
 * Linked before the modules under test so it runs first in level "o".
 */
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/netdevice.h>
#include <linux/etherdevice.h>
#include <linux/ieee80211.h>
#include <linux/skbuff.h>
#include <linux/workqueue.h>
#include <net/netlink.h>
#include <net/genetlink.h>
#include <uapi/linux/nl80211.h>
#include <lkpi/genl.h>

#define AP_SSID "axtest"

int hwsim_ap_ready;		/* read by the host harness */
int hwsim_ap_assocs;		/* associations answered */
u8 hwsim_ap_addr[ETH_ALEN];

static struct lkpi_nl_endpoint *ep;
static u8 beacon[64];
static size_t beacon_len;
static struct sk_buff_head rxq;
static struct work_struct rx_work;
static int family, ifindex, errors;
static u32 seq, ignore_seq;	/* a request whose failure is expected */
static DEFINE_MUTEX(req_lock);
static const u8 ap_rates[] = { WLAN_EID_SUPP_RATES, 4, 0x82, 0x84, 0x8b, 0x96 };

static void ap_rx(void *ctx, struct sk_buff *skb)
{
	(void)ctx;
	skb_queue_tail(&rxq, skb);
	schedule_work(&rx_work);
}

static struct sk_buff *ap_msg(u8 cmd, struct nlmsghdr **nlhp)
{
	struct sk_buff *skb = nlmsg_new(NLMSG_DEFAULT_SIZE, GFP_KERNEL);
	struct genlmsghdr *g;

	if (!skb)
		return NULL;
	*nlhp = nlmsg_put(skb, lkpi_nl_portid(ep), ++seq, family, GENL_HDRLEN, NLM_F_REQUEST | NLM_F_ACK);
	g = nlmsg_data(*nlhp);
	g->cmd = cmd;
	g->version = 0;
	g->reserved = 0;
	nla_put_u32(skb, NL80211_ATTR_IFINDEX, ifindex);
	return skb;
}

/* errors come back as NLMSG_ERROR through ap_rx and are counted there */
static void ap_send(struct sk_buff *msg, struct nlmsghdr *nlh)
{
	nlmsg_end(msg, nlh);
	lkpi_nl_send(ep, msg);
}

static void ap_send_frame(const void *frame, size_t len)
{
	struct nlmsghdr *nlh;
	struct sk_buff *msg = ap_msg(NL80211_CMD_FRAME, &nlh);

	nla_put(msg, NL80211_ATTR_FRAME, len, frame);
	nla_put_flag(msg, NL80211_ATTR_DONT_WAIT_FOR_ACK);
	ap_send(msg, nlh);
}

static void ap_auth(const struct ieee80211_mgmt *req)
{
	u8 buf[64] = {};
	struct ieee80211_mgmt *resp = (void *)buf;
	size_t len = offsetof(struct ieee80211_mgmt, u.auth.variable);

	resp->frame_control = cpu_to_le16(IEEE80211_FTYPE_MGMT | IEEE80211_STYPE_AUTH);
	ether_addr_copy(resp->da, req->sa);
	ether_addr_copy(resp->sa, hwsim_ap_addr);
	ether_addr_copy(resp->bssid, hwsim_ap_addr);
	resp->u.auth.auth_alg = cpu_to_le16(WLAN_AUTH_OPEN);
	resp->u.auth.auth_transaction = cpu_to_le16(2);
	resp->u.auth.status_code = cpu_to_le16(le16_to_cpu(req->u.auth.auth_alg) == WLAN_AUTH_OPEN ?
					       WLAN_STATUS_SUCCESS : WLAN_STATUS_NOT_SUPPORTED_AUTH_ALG);
	ap_send_frame(resp, len);
}

static void ap_assoc(const struct ieee80211_mgmt *req, bool reassoc)
{
	struct nl80211_sta_flag_update flags = {
		.mask = BIT(NL80211_STA_FLAG_AUTHENTICATED) | BIT(NL80211_STA_FLAG_ASSOCIATED) |
			BIT(NL80211_STA_FLAG_AUTHORIZED),
		.set = BIT(NL80211_STA_FLAG_AUTHENTICATED) | BIT(NL80211_STA_FLAG_ASSOCIATED) |
		       BIT(NL80211_STA_FLAG_AUTHORIZED),
	};
	u8 buf[64] = {};
	struct ieee80211_mgmt *resp = (void *)buf;
	size_t len = offsetof(struct ieee80211_mgmt, u.assoc_resp.variable);
	struct nlmsghdr *nlh;
	struct sk_buff *msg;

	/* a station that reassociates starts over (hostapd drops it on deauth) */
	msg = ap_msg(NL80211_CMD_DEL_STATION, &nlh);
	nla_put(msg, NL80211_ATTR_MAC, ETH_ALEN, req->sa);
	ignore_seq = seq;
	ap_send(msg, nlh);

	msg = ap_msg(NL80211_CMD_NEW_STATION, &nlh);
	nla_put(msg, NL80211_ATTR_MAC, ETH_ALEN, req->sa);
	nla_put_u16(msg, NL80211_ATTR_STA_AID, 1);
	nla_put_u16(msg, NL80211_ATTR_STA_LISTEN_INTERVAL,
		    le16_to_cpu(reassoc ? req->u.reassoc_req.listen_interval : req->u.assoc_req.listen_interval));
	nla_put(msg, NL80211_ATTR_STA_SUPPORTED_RATES, ap_rates[1], ap_rates + 2);
	nla_put(msg, NL80211_ATTR_STA_FLAGS2, sizeof(flags), &flags);
	ap_send(msg, nlh);

	resp->frame_control = cpu_to_le16(IEEE80211_FTYPE_MGMT |
					  (reassoc ? IEEE80211_STYPE_REASSOC_RESP : IEEE80211_STYPE_ASSOC_RESP));
	ether_addr_copy(resp->da, req->sa);
	ether_addr_copy(resp->sa, hwsim_ap_addr);
	ether_addr_copy(resp->bssid, hwsim_ap_addr);
	resp->u.assoc_resp.capab_info = cpu_to_le16(WLAN_CAPABILITY_ESS);
	resp->u.assoc_resp.status_code = cpu_to_le16(WLAN_STATUS_SUCCESS);
	resp->u.assoc_resp.aid = cpu_to_le16(1 | 0xc000);
	memcpy(buf + len, ap_rates, sizeof(ap_rates));
	ap_send_frame(resp, len + sizeof(ap_rates));
	WRITE_ONCE(hwsim_ap_assocs, hwsim_ap_assocs + 1);
	pr_info("hwsim_ap: associated %pM\n", req->sa);
}

/* answer probe requests with the beacon contents (hostapd's job) */
static void ap_probe(const struct ieee80211_mgmt *req)
{
	u8 buf[sizeof(beacon)];
	struct ieee80211_mgmt *resp = (void *)buf;

	memcpy(buf, beacon, beacon_len);
	resp->frame_control = cpu_to_le16(IEEE80211_FTYPE_MGMT | IEEE80211_STYPE_PROBE_RESP);
	ether_addr_copy(resp->da, req->sa);
	ap_send_frame(resp, beacon_len);
}

static void ap_rx_work(struct work_struct *w)
{
	struct sk_buff *skb;

	(void)w;
	while ((skb = skb_dequeue(&rxq))) {
		struct nlmsghdr *nlh = nlmsg_hdr(skb);
		struct nlattr *tb[NL80211_ATTR_MAX + 1];

		if (nlh->nlmsg_type == NLMSG_ERROR) {
			struct nlmsgerr *e = nlmsg_data(nlh);

			if (e->error && nlh->nlmsg_seq != ignore_seq) {
				pr_info("hwsim_ap: request %u failed: %d\n", nlh->nlmsg_seq, e->error);
				errors++;
			}
		} else if (nlh->nlmsg_type == family &&
			   ((struct genlmsghdr *)nlmsg_data(nlh))->cmd == NL80211_CMD_FRAME &&
			   !__nlmsg_parse(nlh, GENL_HDRLEN, tb, NL80211_ATTR_MAX, NULL,
					  NL_VALIDATE_LIBERAL, NULL) &&
			   tb[NL80211_ATTR_FRAME] && nla_len(tb[NL80211_ATTR_FRAME]) >= 24) {
			const struct ieee80211_mgmt *m = nla_data(tb[NL80211_ATTR_FRAME]);

			mutex_lock(&req_lock);
			if (ieee80211_is_probe_req(m->frame_control))
				ap_probe(m);
			else if (ieee80211_is_auth(m->frame_control))
				ap_auth(m);
			else if (ieee80211_is_assoc_req(m->frame_control))
				ap_assoc(m, false);
			else if (ieee80211_is_reassoc_req(m->frame_control))
				ap_assoc(m, true);
			mutex_unlock(&req_lock);
		}
		kfree_skb(skb);
	}
}

static void ap_register(u16 stype)
{
	struct nlmsghdr *nlh;
	struct sk_buff *msg = ap_msg(NL80211_CMD_REGISTER_FRAME, &nlh);

	nla_put_u16(msg, NL80211_ATTR_FRAME_TYPE, IEEE80211_FTYPE_MGMT | stype);
	nla_put(msg, NL80211_ATTR_FRAME_MATCH, 0, "");
	ap_send(msg, nlh);
}

/* install a pairwise key for a station (encrypted data test) */
int hwsim_ap_add_key(const u8 *sta, u32 cipher, const u8 *key, int key_len)
{
	struct nlmsghdr *nlh;
	struct sk_buff *msg;
	struct nlattr *k;
	int before = errors;

	mutex_lock(&req_lock);
	msg = ap_msg(NL80211_CMD_NEW_KEY, &nlh);
	k = nla_nest_start(msg, NL80211_ATTR_KEY);
	nla_put(msg, NL80211_KEY_DATA, key_len, key);
	nla_put_u8(msg, NL80211_KEY_IDX, 0);
	nla_put_u32(msg, NL80211_KEY_CIPHER, cipher);
	nla_put_u32(msg, NL80211_KEY_TYPE, NL80211_KEYTYPE_PAIRWISE);
	nla_nest_end(msg, k);
	nla_put(msg, NL80211_ATTR_MAC, ETH_ALEN, sta);
	ap_send(msg, nlh);
	mutex_unlock(&req_lock);
	flush_work(&rx_work);
	return errors == before ? 0 : -EIO;
}

static int __init hwsim_ap_init(void)
{
	u8 head[64], *p;
	struct ieee80211_mgmt *mgmt = (void *)head;
	struct net_device *dev;
	struct nlmsghdr *nlh;
	struct sk_buff *msg;

	skb_queue_head_init(&rxq);
	INIT_WORK(&rx_work, ap_rx_work);
	family = lkpi_genl_family_id(NL80211_GENL_NAME);
	ep = lkpi_nl_open(ap_rx, NULL);
	if (family < 0 || !ep)
		return 0;
	rtnl_lock();
	dev = __dev_get_by_name(&init_net, "wlan1");
	if (dev) {
		ifindex = dev->ifindex;
		ether_addr_copy(hwsim_ap_addr, dev->dev_addr);
	}
	rtnl_unlock();
	if (!ifindex) {
		pr_info("hwsim_ap: no wlan1\n");
		return 0;
	}

	memset(head, 0, sizeof(head));
	mgmt->frame_control = cpu_to_le16(IEEE80211_FTYPE_MGMT | IEEE80211_STYPE_BEACON);
	eth_broadcast_addr(mgmt->da);
	ether_addr_copy(mgmt->sa, hwsim_ap_addr);
	ether_addr_copy(mgmt->bssid, hwsim_ap_addr);
	mgmt->u.beacon.beacon_int = cpu_to_le16(100);
	mgmt->u.beacon.capab_info = cpu_to_le16(WLAN_CAPABILITY_ESS);
	p = mgmt->u.beacon.variable;
	*p++ = WLAN_EID_SSID;
	*p++ = sizeof(AP_SSID) - 1;
	memcpy(p, AP_SSID, sizeof(AP_SSID) - 1);
	p += sizeof(AP_SSID) - 1;
	memcpy(p, ap_rates, sizeof(ap_rates));
	p += sizeof(ap_rates);
	*p++ = WLAN_EID_DS_PARAMS;
	*p++ = 1;
	*p++ = 1;

	mutex_lock(&req_lock);
	msg = ap_msg(NL80211_CMD_SET_INTERFACE, &nlh);
	nla_put_u32(msg, NL80211_ATTR_IFTYPE, NL80211_IFTYPE_AP);
	ap_send(msg, nlh);

	rtnl_lock();
	dev = __dev_get_by_index(&init_net, ifindex);
	if (dev)
		dev_open(dev, NULL);
	rtnl_unlock();

	ap_register(IEEE80211_STYPE_AUTH);
	ap_register(IEEE80211_STYPE_ASSOC_REQ);
	ap_register(IEEE80211_STYPE_REASSOC_REQ);
	memcpy(beacon, head, p - head);
	beacon_len = p - head;
	ap_register(IEEE80211_STYPE_PROBE_REQ);

	msg = ap_msg(NL80211_CMD_START_AP, &nlh);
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
	ap_send(msg, nlh);
	mutex_unlock(&req_lock);
	flush_work(&rx_work);

	pr_info("hwsim_ap: AP \"%s\" on wlan1 (%pM): %s\n", AP_SSID, hwsim_ap_addr,
		errors ? "FAILED" : "up");
	WRITE_ONCE(hwsim_ap_ready, errors ? -1 : 1);
	return 0;
}

static void __exit hwsim_ap_exit(void)
{
	if (!ep)
		return;
	lkpi_nl_close(ep);
	cancel_work_sync(&rx_work);
	skb_queue_purge(&rxq);
}

module_init(hwsim_ap_init);
module_exit(hwsim_ap_exit);

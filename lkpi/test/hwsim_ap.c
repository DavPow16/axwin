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
 * hwsim_ap_start_5ghz() moves it to "axtest5" on channel 36, 80 MHz wide
 * (802.11n/ac elements), after setting the US regulatory domain so 5 GHz
 * may transmit; needs regulatory.db in LKPI_FW_DIR.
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
#include <linux/delay.h>
#include <net/cfg80211.h>
#include "../../upstream/net/wireless/core.h"	/* wiphy_to_rdev: the wiphy index */
#include <net/netlink.h>
#include <net/genetlink.h>
#include <uapi/linux/nl80211.h>
#include "../../upstream/hwsim/mac80211_hwsim.h"
#include <lkpi/genl.h>

#define AP_SSID "axtest"

int hwsim_ap_ready;		/* read by the host harness */
int hwsim_ap_assocs;		/* associations answered */
int hwsim_ap_mute;		/* set: ignore authentication (an AP out of range) */
int hwsim_ap_auths;		/* authentication frames received */
u8 hwsim_ap_addr[ETH_ALEN];

u8 hwsim_ap2_addr[ETH_ALEN];	/* second AP (hwsim_ap_add_second) */

/* per AP; the request helpers work on cur (set under req_lock) */
struct ap_bss {
	int ifindex;
	u8 addr[ETH_ALEN];
	u8 beacon[256];
	size_t beacon_len;
};
static struct ap_bss bss[2], *cur = &bss[0];
#define AP_IFINDEX	(cur->ifindex)
#define AP_BEACON	(cur->beacon)
#define AP_BEACON_LEN	(cur->beacon_len)
#define AP_ADDR		(cur->addr)

static struct lkpi_nl_endpoint *ep;
static struct sk_buff_head rxq;
static struct work_struct rx_work;
static int family, errors;
static u32 seq, ignore_seq;	/* a request whose failure is expected */
static DEFINE_MUTEX(req_lock);
static const u8 ap_rates[] = { WLAN_EID_SUPP_RATES, 4, 0x82, 0x84, 0x8b, 0x96 };
static const u8 ap_rates_ofdm[] = { WLAN_EID_SUPP_RATES, 8, 0x8c, 0x12, 0x98, 0x24, 0xb0, 0x48, 0x60, 0x6c };
static const u8 wmm_param[] = {
	WLAN_EID_VENDOR_SPECIFIC, 24, 0x00, 0x50, 0xf2, 2, 1, 1, 0, 0,
	0x03, 0xa4, 0x00, 0x00,		/* BE */
	0x27, 0xa4, 0x00, 0x00,		/* BK */
	0x42, 0x43, 0x5e, 0x00,		/* VI */
	0x62, 0x32, 0x2f, 0x00,		/* VO */
};
static const char *ap_ssid = AP_SSID;
/* rates, then HT/VHT elements if any: sent in beacons and association responses */
static u8 ap_ies[128];
static size_t ap_ies_len;

static void ap_lock(struct ap_bss *b)
{
	mutex_lock(&req_lock);
	cur = b;
}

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
	nla_put_u32(skb, NL80211_ATTR_IFINDEX, AP_IFINDEX);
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
	ether_addr_copy(resp->sa, AP_ADDR);
	ether_addr_copy(resp->bssid, AP_ADDR);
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
	u8 buf[192] = {};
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
	nla_put(msg, NL80211_ATTR_STA_SUPPORTED_RATES, ap_ies[1], ap_ies + 2);
	nla_put(msg, NL80211_ATTR_STA_FLAGS2, sizeof(flags), &flags);
	ap_send(msg, nlh);

	resp->frame_control = cpu_to_le16(IEEE80211_FTYPE_MGMT |
					  (reassoc ? IEEE80211_STYPE_REASSOC_RESP : IEEE80211_STYPE_ASSOC_RESP));
	ether_addr_copy(resp->da, req->sa);
	ether_addr_copy(resp->sa, AP_ADDR);
	ether_addr_copy(resp->bssid, AP_ADDR);
	resp->u.assoc_resp.capab_info = cpu_to_le16(WLAN_CAPABILITY_ESS);
	resp->u.assoc_resp.status_code = cpu_to_le16(WLAN_STATUS_SUCCESS);
	resp->u.assoc_resp.aid = cpu_to_le16(1 | 0xc000);
	memcpy(buf + len, ap_ies, ap_ies_len);
	ap_send_frame(resp, len + ap_ies_len);
	WRITE_ONCE(hwsim_ap_assocs, hwsim_ap_assocs + 1);
	pr_info("hwsim_ap: associated %pM\n", req->sa);
}

/* answer probe requests with the beacon contents (hostapd's job) */
static void ap_probe(const struct ieee80211_mgmt *req)
{
	u8 buf[sizeof(AP_BEACON)];
	struct ieee80211_mgmt *resp = (void *)buf;

	memcpy(buf, AP_BEACON, AP_BEACON_LEN);
	resp->frame_control = cpu_to_le16(IEEE80211_FTYPE_MGMT | IEEE80211_STYPE_PROBE_RESP);
	ether_addr_copy(resp->da, req->sa);
	ap_send_frame(resp, AP_BEACON_LEN);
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

			/* > 0: a result (HWSIM_CMD_NEW_RADIO answers the radio number) */
			if (e->error < 0 && nlh->nlmsg_seq != ignore_seq) {
				pr_info("hwsim_ap: request %u failed: %d\n", nlh->nlmsg_seq, e->error);
				errors++;
			}
		} else if (nlh->nlmsg_type == family &&
			   ((struct genlmsghdr *)nlmsg_data(nlh))->cmd == NL80211_CMD_FRAME &&
			   !__nlmsg_parse(nlh, GENL_HDRLEN, tb, NL80211_ATTR_MAX, NULL,
					  NL_VALIDATE_LIBERAL, NULL) &&
			   tb[NL80211_ATTR_FRAME] && nla_len(tb[NL80211_ATTR_FRAME]) >= 24) {
			const struct ieee80211_mgmt *m = nla_data(tb[NL80211_ATTR_FRAME]);
			int idx = tb[NL80211_ATTR_IFINDEX] ? nla_get_u32(tb[NL80211_ATTR_IFINDEX]) : 0;

			ap_lock(idx && idx == bss[1].ifindex ? &bss[1] : &bss[0]);
			if (ieee80211_is_probe_req(m->frame_control))
				ap_probe(m);
			else if (ieee80211_is_auth(m->frame_control)) {
				WRITE_ONCE(hwsim_ap_auths, hwsim_ap_auths + 1);
				if (!READ_ONCE(hwsim_ap_mute))
					ap_auth(m);
			}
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

	ap_lock(&bss[0]);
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

/* beacon and START_AP: 2.4 GHz channel 1 20 MHz, or 5 GHz channel 36 80 MHz */
static void ap_start(bool five)
{
	u8 head[96], tail[96], *p, *t = tail;
	struct ieee80211_mgmt *mgmt = (void *)head;
	struct nlmsghdr *nlh;
	struct sk_buff *msg;

	p = ap_ies;
	if (!five) {
		memcpy(p, ap_rates, sizeof(ap_rates));
		p += sizeof(ap_rates);
	} else {
		struct ieee80211_ht_cap htc = {
			.cap_info = cpu_to_le16(IEEE80211_HT_CAP_SUP_WIDTH_20_40 |
						IEEE80211_HT_CAP_SGI_20 | IEEE80211_HT_CAP_SGI_40),
			.mcs.rx_mask = { 0xff },
		};
		struct ieee80211_ht_operation hto = {
			.primary_chan = 36,
			.ht_param = IEEE80211_HT_PARAM_CHA_SEC_ABOVE | IEEE80211_HT_PARAM_CHAN_WIDTH_ANY,
		};
		struct ieee80211_vht_cap vhtc = {
			.vht_cap_info = cpu_to_le32(IEEE80211_VHT_CAP_SHORT_GI_80),
			.supp_mcs.rx_mcs_map = cpu_to_le16(0xfffe),	/* 1 stream, MCS 0-9 */
			.supp_mcs.tx_mcs_map = cpu_to_le16(0xfffe),
		};
		struct ieee80211_vht_operation vhto = {
			.chan_width = IEEE80211_VHT_CHANWIDTH_80MHZ,
			.center_freq_seg0_idx = 42,
			.basic_mcs_set = cpu_to_le16(0xfffc),
		};

		memcpy(p, ap_rates_ofdm, sizeof(ap_rates_ofdm));
		p += sizeof(ap_rates_ofdm);
		*p++ = WLAN_EID_HT_CAPABILITY; *p++ = sizeof(htc);
		memcpy(p, &htc, sizeof(htc)); p += sizeof(htc);
		*p++ = WLAN_EID_HT_OPERATION; *p++ = sizeof(hto);
		memcpy(p, &hto, sizeof(hto)); p += sizeof(hto);
		*p++ = WLAN_EID_VHT_CAPABILITY; *p++ = sizeof(vhtc);
		memcpy(p, &vhtc, sizeof(vhtc)); p += sizeof(vhtc);
		*p++ = WLAN_EID_VHT_OPERATION; *p++ = sizeof(vhto);
		memcpy(p, &vhto, sizeof(vhto)); p += sizeof(vhto);
		/* WMM parameters: without QoS mac80211 stays at legacy 20 MHz */
		memcpy(p, wmm_param, sizeof(wmm_param));
		p += sizeof(wmm_param);
	}
	ap_ies_len = p - ap_ies;

	memset(head, 0, sizeof(head));
	mgmt->frame_control = cpu_to_le16(IEEE80211_FTYPE_MGMT | IEEE80211_STYPE_BEACON);
	eth_broadcast_addr(mgmt->da);
	ether_addr_copy(mgmt->sa, AP_ADDR);
	ether_addr_copy(mgmt->bssid, AP_ADDR);
	mgmt->u.beacon.beacon_int = cpu_to_le16(100);
	mgmt->u.beacon.capab_info = cpu_to_le16(WLAN_CAPABILITY_ESS);
	p = mgmt->u.beacon.variable;
	*p++ = WLAN_EID_SSID;
	*p++ = strlen(ap_ssid);
	memcpy(p, ap_ssid, strlen(ap_ssid));
	p += strlen(ap_ssid);
	memcpy(p, ap_ies, ap_ies[1] + 2);	/* rates */
	p += ap_ies[1] + 2;
	*p++ = WLAN_EID_DS_PARAMS;
	*p++ = 1;
	*p++ = five ? 36 : 1;
	memcpy(t, ap_ies + ap_ies[1] + 2, ap_ies_len - ap_ies[1] - 2);	/* HT/VHT */
	t += ap_ies_len - ap_ies[1] - 2;

	/* probe responses: the whole beacon */
	memcpy(AP_BEACON, head, p - head);
	memcpy(AP_BEACON + (p - head), tail, t - tail);
	AP_BEACON_LEN = (p - head) + (t - tail);

	msg = ap_msg(NL80211_CMD_START_AP, &nlh);
	nla_put(msg, NL80211_ATTR_BEACON_HEAD, p - head, head);
	nla_put(msg, NL80211_ATTR_BEACON_TAIL, t - tail, tail);
	nla_put_u32(msg, NL80211_ATTR_BEACON_INTERVAL, 100);
	nla_put_u32(msg, NL80211_ATTR_DTIM_PERIOD, 2);
	nla_put(msg, NL80211_ATTR_SSID, strlen(ap_ssid), ap_ssid);
	nla_put_u32(msg, NL80211_ATTR_HIDDEN_SSID, NL80211_HIDDEN_SSID_NOT_IN_USE);
	nla_put_u32(msg, NL80211_ATTR_AUTH_TYPE, NL80211_AUTHTYPE_OPEN_SYSTEM);
	nla_put_u32(msg, NL80211_ATTR_WIPHY_FREQ, five ? 5180 : 2412);
	nla_put_u32(msg, NL80211_ATTR_CHANNEL_WIDTH, five ? NL80211_CHAN_WIDTH_80 : NL80211_CHAN_WIDTH_20_NOHT);
	nla_put_u32(msg, NL80211_ATTR_CENTER_FREQ1, five ? 5210 : 2412);
	ap_send(msg, nlh);
}

/* may wlan1 beacon on channel 36 at 80 MHz yet (all four sub-channels)? */
static bool ap_can_tx(u32 freq)
{
	struct net_device *dev;
	bool ok = false;

	rtnl_lock();
	dev = __dev_get_by_index(&init_net, bss[0].ifindex);
	if (dev && dev->ieee80211_ptr) {
		struct wiphy *wiphy = dev->ieee80211_ptr->wiphy;
		struct ieee80211_channel *c = ieee80211_get_channel(wiphy, freq);
		struct cfg80211_chan_def cd;

		if (c) {
			cfg80211_chandef_create(&cd, c, NL80211_CHAN_NO_HT);
			cd.width = NL80211_CHAN_WIDTH_80;
			cd.center_freq1 = freq + 30;
			wiphy_lock(wiphy);
			ok = cfg80211_reg_can_beacon(wiphy, &cd, NL80211_IFTYPE_AP);
			wiphy_unlock(wiphy);
		}
	}
	rtnl_unlock();
	return ok;
}

/*
 * Remove the station interface @name and create it again, as a card
 * re-probe does (the netdev goes away and a new one appears).
 */
int hwsim_sta_recreate(const char *name)
{
	struct net_device *dev;
	struct nlmsghdr *nlh;
	struct sk_buff *msg;
	struct genlmsghdr *g;
	int idx = 0, wiphy = -1, before = errors;

	rtnl_lock();
	dev = __dev_get_by_name(&init_net, name);
	if (dev && dev->ieee80211_ptr) {
		idx = dev->ifindex;
		wiphy = wiphy_to_rdev(dev->ieee80211_ptr->wiphy)->wiphy_idx;
	}
	rtnl_unlock();
	if (!idx)
		return -ENODEV;

	ap_lock(&bss[0]);
	msg = nlmsg_new(NLMSG_DEFAULT_SIZE, GFP_KERNEL);
	nlh = nlmsg_put(msg, lkpi_nl_portid(ep), ++seq, family, GENL_HDRLEN, NLM_F_REQUEST | NLM_F_ACK);
	g = nlmsg_data(nlh);
	memset(g, 0, sizeof(*g));
	g->cmd = NL80211_CMD_DEL_INTERFACE;
	nla_put_u32(msg, NL80211_ATTR_IFINDEX, idx);
	ap_send(msg, nlh);

	msg = nlmsg_new(NLMSG_DEFAULT_SIZE, GFP_KERNEL);
	nlh = nlmsg_put(msg, lkpi_nl_portid(ep), ++seq, family, GENL_HDRLEN, NLM_F_REQUEST | NLM_F_ACK);
	g = nlmsg_data(nlh);
	memset(g, 0, sizeof(*g));
	g->cmd = NL80211_CMD_NEW_INTERFACE;
	nla_put_u32(msg, NL80211_ATTR_WIPHY, wiphy);
	nla_put_string(msg, NL80211_ATTR_IFNAME, name);
	nla_put_u32(msg, NL80211_ATTR_IFTYPE, NL80211_IFTYPE_STATION);
	ap_send(msg, nlh);
	mutex_unlock(&req_lock);
	flush_work(&rx_work);
	return errors == before ? 0 : -EIO;
}

int hwsim_ap_start_5ghz(void)
{
	struct nlmsghdr *nlh;
	struct sk_buff *msg;
	int before = errors, i;

	ap_lock(&bss[0]);
	msg = ap_msg(NL80211_CMD_REQ_SET_REG, &nlh);
	nla_put_string(msg, NL80211_ATTR_REG_ALPHA2, "US");
	ap_send(msg, nlh);
	mutex_unlock(&req_lock);
	for (i = 0; i < 250 && !ap_can_tx(5180); i++)
		msleep(20);
	if (!ap_can_tx(5180)) {
		pr_info("hwsim_ap: 5180 MHz still not usable (regulatory.db in LKPI_FW_DIR?)\n");
		return -EIO;
	}

	ap_lock(&bss[0]);
	msg = ap_msg(NL80211_CMD_STOP_AP, &nlh);
	ap_send(msg, nlh);
	ap_ssid = AP_SSID "5";
	/* the US rules reach this radio in more than one regulatory pass;
	 * a channel usable a moment ago can still be refused once */
	for (i = 0; i < 10; i++) {
		int e = errors;

		ap_start(true);
		if (errors == e)
			break;
		errors = e;
		mutex_unlock(&req_lock);
		msleep(200);
		ap_lock(&bss[0]);
	}
	mutex_unlock(&req_lock);
	flush_work(&rx_work);
	pr_info("hwsim_ap: AP \"%s\" on 5180 MHz, 80 MHz wide: %s\n", ap_ssid,
		errors == before ? "up" : "FAILED");
	return errors == before ? 0 : -EIO;
}

/* transmit power of AP @which (0, 1): hwsim derives the received signal from it */
int hwsim_ap_set_txpower(int which, int dbm)
{
	struct nlmsghdr *nlh;
	struct sk_buff *msg;
	int before = errors;

	ap_lock(&bss[which]);
	msg = ap_msg(NL80211_CMD_SET_WIPHY, &nlh);
	nla_put_u32(msg, NL80211_ATTR_WIPHY_TX_POWER_SETTING, NL80211_TX_POWER_LIMITED);
	nla_put_u32(msg, NL80211_ATTR_WIPHY_TX_POWER_LEVEL, dbm * 100);
	ap_send(msg, nlh);
	mutex_unlock(&req_lock);
	flush_work(&rx_work);
	return errors == before ? 0 : -EIO;
}

/* take the second AP off the air again */
int hwsim_ap_stop_second(void)
{
	struct nlmsghdr *nlh;
	struct sk_buff *msg;
	int before = errors;

	ap_lock(&bss[1]);
	msg = ap_msg(NL80211_CMD_STOP_AP, &nlh);
	ap_send(msg, nlh);
	mutex_unlock(&req_lock);
	flush_work(&rx_work);
	return errors == before ? 0 : -EIO;
}

/*
 * A second AP of the same network ("axtest5", channel 36, 80 MHz) on a new
 * hwsim radio, for roaming. Call after hwsim_ap_start_5ghz().
 */
int hwsim_ap_add_second(void)
{
	struct net_device *dev = NULL;
	struct nlmsghdr *nlh;
	struct sk_buff *msg;
	struct genlmsghdr *g;
	int hfam = lkpi_genl_family_id("MAC80211_HWSIM"), before = errors, i;

	if (hfam < 0)
		return -ENOENT;
	ap_lock(&bss[0]);
	msg = nlmsg_new(NLMSG_DEFAULT_SIZE, GFP_KERNEL);
	nlh = nlmsg_put(msg, lkpi_nl_portid(ep), ++seq, hfam, GENL_HDRLEN, NLM_F_REQUEST | NLM_F_ACK);
	g = nlmsg_data(nlh);
	memset(g, 0, sizeof(*g));
	g->cmd = HWSIM_CMD_NEW_RADIO;
	g->version = 2;
	nla_put_string(msg, HWSIM_ATTR_RADIO_NAME, "phyap2");
	ap_send(msg, nlh);
	mutex_unlock(&req_lock);
	flush_work(&rx_work);
	for (i = 0; i < 100 && !dev; i++) {
		struct net_device *d;

		rtnl_lock();
		for_each_netdev(&init_net, d)
			if (d->ieee80211_ptr && strcmp(d->name, "wlan0") && strcmp(d->name, "wlan1")) {
				dev = d;
				bss[1].ifindex = d->ifindex;
				ether_addr_copy(bss[1].addr, d->dev_addr);
				ether_addr_copy(hwsim_ap2_addr, d->dev_addr);
			}
		rtnl_unlock();
		if (!dev)
			msleep(20);
	}
	if (!dev) {
		pr_info("hwsim_ap: no interface on the new radio\n");
		return -ENODEV;
	}

	ap_lock(&bss[1]);
	msg = ap_msg(NL80211_CMD_SET_INTERFACE, &nlh);
	nla_put_u32(msg, NL80211_ATTR_IFTYPE, NL80211_IFTYPE_AP);
	ap_send(msg, nlh);
	rtnl_lock();
	dev = __dev_get_by_index(&init_net, bss[1].ifindex);
	if (dev)
		dev_open(dev, NULL);
	rtnl_unlock();
	ap_register(IEEE80211_STYPE_AUTH);
	ap_register(IEEE80211_STYPE_ASSOC_REQ);
	ap_register(IEEE80211_STYPE_REASSOC_REQ);
	ap_register(IEEE80211_STYPE_PROBE_REQ);
	ap_start(true);
	mutex_unlock(&req_lock);
	flush_work(&rx_work);
	pr_info("hwsim_ap: second AP \"%s\" (%pM): %s\n", ap_ssid, hwsim_ap2_addr,
		errors == before ? "up" : "FAILED");
	return errors == before ? 0 : -EIO;
}

static int __init hwsim_ap_init(void)
{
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
		bss[0].ifindex = dev->ifindex;
		ether_addr_copy(bss[0].addr, dev->dev_addr);
		ether_addr_copy(hwsim_ap_addr, dev->dev_addr);
	}
	rtnl_unlock();
	if (!bss[0].ifindex) {
		pr_info("hwsim_ap: no wlan1\n");
		return 0;
	}

	ap_lock(&bss[0]);
	msg = ap_msg(NL80211_CMD_SET_INTERFACE, &nlh);
	nla_put_u32(msg, NL80211_ATTR_IFTYPE, NL80211_IFTYPE_AP);
	ap_send(msg, nlh);

	rtnl_lock();
	dev = __dev_get_by_index(&init_net, bss[0].ifindex);
	if (dev)
		dev_open(dev, NULL);
	rtnl_unlock();

	ap_register(IEEE80211_STYPE_AUTH);
	ap_register(IEEE80211_STYPE_ASSOC_REQ);
	ap_register(IEEE80211_STYPE_REASSOC_REQ);
	ap_register(IEEE80211_STYPE_PROBE_REQ);
	ap_start(false);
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


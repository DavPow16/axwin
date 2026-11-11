// SPDX-License-Identifier: GPL-2.0-only
/*
 * Station logic behind the NDIS miniport (see axw.h).
 *
 * Everything goes through nl80211, the way a user-space tool would drive
 * the Linux stack: scans, connect/disconnect, keys and station info are
 * nl80211 requests on an in-kernel netlink endpoint (lkpi/genl.h), and
 * scan/connect/disconnect events arrive on a second endpoint joined to
 * the "scan" and "mlme" groups. Data frames go straight to and from the
 * net_device.
 *
 * The NDIS 5.1 model is close to Linux wireless extensions, so the
 * choices follow cfg80211's wext-compat: no control port (the station is
 * authorized at association and EAPOL travels as ordinary data), the
 * supplicant (Wireless Zero Configuration) installs keys afterwards.
 */
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/slab.h>
#include <linux/mutex.h>
#include <linux/spinlock.h>
#include <linux/netdevice.h>
#include <linux/etherdevice.h>
#include <linux/rtnetlink.h>
#include <linux/workqueue.h>
#include <linux/completion.h>
#include <linux/interrupt.h>
#include <linux/skbuff.h>
#include <linux/pci.h>
#include <linux/ieee80211.h>
#include <net/netlink.h>
#include <net/genetlink.h>
#include <net/cfg80211.h>
#include <uapi/linux/nl80211.h>
#include <lkpi/genl.h>
#include <lkpi/netdev.h>
#include "axw.h"

#define AXW_BACKLOG_MAX		256
#define AXW_LINK_POLL_MS	2000
#define AXW_BAD_BSS_MS		60000	/* avoid an AP that timed out for this long */
#define AXW_CONNECT_TRIES	3	/* APs tried per request from Windows */
#define AXW_ROAM_SCAN_MS	30000	/* at most one roaming scan per this */

struct axw_wep {
	u8 key[16];
	u8 len;
};

struct axw_adapter {
	void *host;
	const struct axw_host_ops *ops;
	struct list_head list;		/* axw_adapters */
	void *pdev;
	char match_name[IFNAMSIZ];	/* host tests: bind by interface name */
	struct completion bound;
	bool was_bound;			/* later interfaces of the card: rebind_work */
	struct work_struct rebind_work;
	struct net_device *dev;		/* set once bound; rtnl for teardown */
	int ifindex;
	bool up;
	bool dying;

	/* nl80211 */
	int family;
	struct mutex req_lock;		/* one request at a time */
	struct lkpi_nl_endpoint *req_ep, *ev_ep;
	struct sk_buff_head replies;
	struct sk_buff_head events;
	struct work_struct ev_work;
	struct delayed_work link_work;
	struct work_struct connect_work;	/* runs axw_connect_now() */
	struct axw_connect conn;		/* its parameters (req_lock not needed: */
	u8 conn_ssid[32], conn_bssid[ETH_ALEN];	/*  one connect at a time, NDIS serializes) */
	struct completion scan_done;
	u32 seq;

	/* state shown to NDIS (state_lock) */
	spinlock_t state_lock;
	struct axw_link link;
	struct axw_bss_list *bss;
	size_t bss_size;
	u8 *req_ies, *resp_ies;
	u32 req_ies_len, resp_ies_len;
	u16 resp_status;
	struct axw_stats stats;

	/* WEP keys set before association (control lock) */
	struct axw_wep wep[4];
	int wep_tx;

	struct axw_config cfg;

	/* APs that did not answer authentication/association (connect_work) */
	struct {
		u8 bssid[ETH_ALEN];
		unsigned long until;
	} bad[4];
	u8 conn_cur[ETH_ALEN];		/* AP of the attempt in progress */

	/* roaming (connect_work); Windows is not told of the link going down
	 * in between, and sees the new association as a media connect */
	unsigned long roam_scan_at;	/* last roaming scan (jiffies) */
	bool roam_scan;			/* a roaming scan is running */
	bool roaming;			/* reassociating to roam_to */
	bool roam_hid_down;		/* link went down during it, not reported */
	u8 roam_to[ETH_ALEN];
	int conn_tries;

	/* transmit backlog while the stack's queues are stopped */
	struct sk_buff_head backlog;
	struct tasklet_struct tx_tasklet;
};

static LIST_HEAD(axw_adapters);
static DEFINE_SPINLOCK(axw_adapters_lock);

static struct axw_adapter *axw_find_dev(struct net_device *dev)
{
	struct axw_adapter *a, *ret = NULL;
	unsigned long flags;

	spin_lock_irqsave(&axw_adapters_lock, flags);
	list_for_each_entry(a, &axw_adapters, list) {
		if (a->dev == dev) {
			ret = a;
			break;
		}
	}
	spin_unlock_irqrestore(&axw_adapters_lock, flags);
	return ret;
}

/* ------------------------------------------------------------------ */
/* nl80211 requests                                                    */

static void axw_req_rx(void *ctx, struct sk_buff *skb)
{
	struct axw_adapter *a = ctx;

	skb_queue_tail(&a->replies, skb);
}

static void axw_ev_rx(void *ctx, struct sk_buff *skb)
{
	struct axw_adapter *a = ctx;

	skb_queue_tail(&a->events, skb);
	if (!READ_ONCE(a->dying))
		schedule_work(&a->ev_work);
}

#define AXW_MSG_NO_IF	0x40000000	/* axw_msg: no interface index (radio-wide) */

static struct sk_buff *axw_msg(struct axw_adapter *a, u8 cmd, int flags, struct nlmsghdr **nlhp)
{
	struct sk_buff *skb = nlmsg_new(NLMSG_DEFAULT_SIZE, GFP_KERNEL);
	struct genlmsghdr *g;

	if (!skb)
		return NULL;
	*nlhp = nlmsg_put(skb, lkpi_nl_portid(a->req_ep), ++a->seq, a->family, GENL_HDRLEN,
			  NLM_F_REQUEST | NLM_F_ACK | (flags & ~AXW_MSG_NO_IF));
	g = nlmsg_data(*nlhp);
	g->cmd = cmd;
	g->version = 0;
	g->reserved = 0;
	if (a->ifindex && !(flags & AXW_MSG_NO_IF))
		nla_put_u32(skb, NL80211_ATTR_IFINDEX, a->ifindex);
	return skb;
}

static int axw_parse(const struct nlmsghdr *nlh, struct nlattr **tb)
{
	return __nlmsg_parse(nlh, GENL_HDRLEN, tb, NL80211_ATTR_MAX, NULL, NL_VALIDATE_LIBERAL, NULL);
}

typedef void (*axw_reply_fn)(struct axw_adapter *a, struct nlattr **tb, void *ctx);

/* send under req_lock (held by caller); replies are delivered synchronously */
static int axw_send(struct axw_adapter *a, struct sk_buff *msg, struct nlmsghdr *nlh,
		    axw_reply_fn fn, void *ctx)
{
	u32 seq = nlh->nlmsg_seq;
	struct sk_buff *skb;
	int ret;

	nlmsg_end(msg, nlh);
	ret = lkpi_nl_send(a->req_ep, msg);
	while ((skb = skb_dequeue(&a->replies))) {
		struct nlmsghdr *h;
		int rem = skb->len;

		for (h = nlmsg_hdr(skb); nlmsg_ok(h, rem); h = nlmsg_next(h, &rem)) {
			struct nlattr *tb[NL80211_ATTR_MAX + 1];

			if (h->nlmsg_seq != seq)
				continue;
			if (h->nlmsg_type == NLMSG_ERROR) {
				struct nlmsgerr *e = nlmsg_data(h);

				if (e->error)
					ret = e->error;
			} else if (h->nlmsg_type == a->family && fn && !axw_parse(h, tb)) {
				fn(a, tb, ctx);
			}
		}
		kfree_skb(skb);
	}
	return ret;
}

/* SSID for the log: WZC "parks" the adapter on a random 32-byte SSID */
static const char *axw_ssid_str(const u8 *ssid, u32 len, char *buf)
{
	u32 i;

	for (i = 0; i < len && i < 32; i++)
		buf[i] = (ssid[i] >= 0x20 && ssid[i] < 0x7f) ? ssid[i] : '?';
	buf[i] = 0;
	return buf;
}

/* ------------------------------------------------------------------ */
/* scan results                                                        */

struct axw_scan_ctx {
	struct list_head entries;
	int count;
	size_t ie_total;
};

struct axw_scan_entry {
	struct list_head list;
	struct axw_bss bss;
	u8 ies[];
};

static void axw_scan_one(struct axw_adapter *a, struct nlattr **tb, void *ctx)
{
	struct axw_scan_ctx *sc = ctx;
	struct nlattr *b[NL80211_BSS_MAX + 1];
	struct axw_scan_entry *e;
	const struct element *ssid;
	const u8 *ies = NULL;
	int ie_len = 0;

	(void)a;
	if (!tb[NL80211_ATTR_BSS] ||
	    nla_parse_nested_deprecated(b, NL80211_BSS_MAX, tb[NL80211_ATTR_BSS], NULL, NULL) ||
	    !b[NL80211_BSS_BSSID] || !b[NL80211_BSS_FREQUENCY])
		return;
	if (b[NL80211_BSS_INFORMATION_ELEMENTS]) {
		ies = nla_data(b[NL80211_BSS_INFORMATION_ELEMENTS]);
		ie_len = nla_len(b[NL80211_BSS_INFORMATION_ELEMENTS]);
	}
	e = kzalloc(sizeof(*e) + ie_len, GFP_KERNEL);
	if (!e)
		return;
	memcpy(e->bss.bssid, nla_data(b[NL80211_BSS_BSSID]), ETH_ALEN);
	e->bss.freq_mhz = nla_get_u32(b[NL80211_BSS_FREQUENCY]);
	if (b[NL80211_BSS_SIGNAL_MBM])
		e->bss.signal_dbm = (s32)nla_get_u32(b[NL80211_BSS_SIGNAL_MBM]) / 100;
	if (b[NL80211_BSS_CAPABILITY])
		e->bss.capability = nla_get_u16(b[NL80211_BSS_CAPABILITY]);
	if (b[NL80211_BSS_BEACON_INTERVAL])
		e->bss.beacon_interval = nla_get_u16(b[NL80211_BSS_BEACON_INTERVAL]);
	if (b[NL80211_BSS_TSF])
		e->bss.tsf = nla_get_u64(b[NL80211_BSS_TSF]);
	memcpy(e->ies, ies, ie_len);
	e->bss.ie_len = ie_len;
	ssid = cfg80211_find_elem(WLAN_EID_SSID, ies, ie_len);
	if (ssid && ssid->datalen <= 32) {
		e->bss.ssid_len = ssid->datalen;
		memcpy(e->bss.ssid, ssid->data, ssid->datalen);
	}
	list_add_tail(&e->list, &sc->entries);
	sc->count++;
	sc->ie_total += ie_len;
}

/* replace the cached list with a fresh GET_SCAN dump (req_lock held) */
static void axw_refresh_scan(struct axw_adapter *a)
{
	struct axw_scan_ctx sc = { .entries = LIST_HEAD_INIT(sc.entries) };
	struct axw_scan_entry *e, *tmp;
	struct axw_bss_list *l, *old;
	struct nlmsghdr *nlh;
	struct sk_buff *msg;
	unsigned long flags;
	size_t size;
	u8 *blob;
	int i = 0;

	msg = axw_msg(a, NL80211_CMD_GET_SCAN, NLM_F_DUMP, &nlh);
	if (!msg)
		return;
	axw_send(a, msg, nlh, axw_scan_one, &sc);

	size = sizeof(*l) + sc.count * sizeof(struct axw_bss) + sc.ie_total;
	l = kzalloc(size, GFP_KERNEL);
	if (l) {
		blob = (u8 *)&l->bss[sc.count];
		list_for_each_entry(e, &sc.entries, list) {
			l->bss[i] = e->bss;
			memcpy(blob, e->ies, e->bss.ie_len);
			l->bss[i].ies = blob;
			blob += e->bss.ie_len;
			i++;
		}
		l->count = sc.count;
	}
	list_for_each_entry_safe(e, tmp, &sc.entries, list)
		kfree(e);

	spin_lock_irqsave(&a->state_lock, flags);
	old = a->bss;
	a->bss = l;
	a->bss_size = l ? size : 0;
	spin_unlock_irqrestore(&a->state_lock, flags);
	kfree(old);
	pr_info("axw: %d network(s) in range\n", sc.count);
}

struct axw_bss_list *axw_bss_get(struct axw_adapter *a)
{
	struct axw_bss_list *l = NULL;
	unsigned long flags;
	u32 i;

	spin_lock_irqsave(&a->state_lock, flags);
	if (a->bss) {
		l = kmemdup(a->bss, a->bss_size, GFP_ATOMIC);
		if (l)
			for (i = 0; i < l->count; i++)
				l->bss[i].ies = (u8 *)l + (a->bss->bss[i].ies - (u8 *)a->bss);
	}
	spin_unlock_irqrestore(&a->state_lock, flags);
	return l;
}

void axw_bss_put(struct axw_bss_list *l)
{
	kfree(l);
}

/*
 * Prefer 5/6 GHz when it is usable, as wpa_supplicant does: dual-band
 * routers often steer clients off 2.4 GHz by deauthenticating them, and
 * 5 GHz is faster at the same signal.
 */
static int axw_bss_score(const struct axw_adapter *a, const struct axw_bss *b)
{
	bool hi = b->freq_mhz > 4900;

	switch (a->cfg.pref_band) {
	case AXW_PREF_2G:
		return b->signal_dbm + (!hi && b->signal_dbm >= -75 ? 15 : 0);
	case AXW_PREF_5G:
		return b->signal_dbm + (hi && b->signal_dbm >= -82 ? 30 : 0);
	case AXW_PREF_NONE:
		return b->signal_dbm;
	default:
		return b->signal_dbm + (hi && b->signal_dbm >= -75 ? 15 : 0);
	}
}

/* copy of the cached entry for @bssid (or best for @ssid); caller frees */
static bool axw_bss_usable(const struct axw_bss *b, const struct axw_connect *c);

static bool axw_bss_bad(struct axw_adapter *a, const u8 *bssid)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(a->bad); i++)
		if (ether_addr_equal(a->bad[i].bssid, bssid) && time_before(jiffies, a->bad[i].until))
			return true;
	return false;
}

static void axw_mark_bad(struct axw_adapter *a, const u8 *bssid)
{
	int i, slot = 0;

	for (i = 0; i < ARRAY_SIZE(a->bad); i++) {
		if (ether_addr_equal(a->bad[i].bssid, bssid)) {
			slot = i;
			break;
		}
		if (time_before(a->bad[i].until, a->bad[slot].until))
			slot = i;	/* oldest */
	}
	ether_addr_copy(a->bad[slot].bssid, bssid);
	a->bad[slot].until = jiffies + msecs_to_jiffies(AXW_BAD_BSS_MS);
}

/*
 * With @c: only APs whose security fits the request, preferring ones that
 * have not timed out recently (but taking one of those over nothing).
 */
static struct axw_bss_list *axw_pick_bss_for(struct axw_adapter *a, const u8 *ssid, u32 ssid_len,
					     const u8 *bssid, const struct axw_connect *c, int *idx)
{
	struct axw_bss_list *l = axw_bss_get(a);
	int best = -1, best_bad = -1;
	u32 i;

	if (!l)
		return NULL;
	for (i = 0; i < l->count; i++) {
		struct axw_bss *b = &l->bss[i];
		int *slot = &best;

		if (bssid && !ether_addr_equal(b->bssid, bssid))
			continue;
		if (ssid_len && (b->ssid_len != ssid_len || memcmp(b->ssid, ssid, ssid_len)))
			continue;
		if (c && !axw_bss_usable(b, c))
			continue;
		if (c && axw_bss_bad(a, b->bssid))
			slot = &best_bad;
		if (*slot < 0 || axw_bss_score(a, b) > axw_bss_score(a, &l->bss[*slot]))
			*slot = i;
	}
	if (best < 0)
		best = best_bad;
	if (best < 0) {
		kfree(l);
		return NULL;
	}
	*idx = best;
	return l;
}

static struct axw_bss_list *axw_pick_bss(struct axw_adapter *a, const u8 *ssid, u32 ssid_len,
					 const u8 *bssid, int *idx)
{
	return axw_pick_bss_for(a, ssid, ssid_len, bssid, NULL, idx);
}

/* ------------------------------------------------------------------ */
/* events                                                              */

static void axw_set_link_down(struct axw_adapter *a)
{
	unsigned long flags;
	bool was;

	spin_lock_irqsave(&a->state_lock, flags);
	was = a->link.connected;
	a->link.connected = 0;
	spin_unlock_irqrestore(&a->state_lock, flags);
	if (was && READ_ONCE(a->roaming)) {
		a->roam_hid_down = true;
		return;
	}
	if (was) {
		pr_info("axw: disconnected\n");
		a->ops->link(a->host, 0);
	}
}

/* roaming over without a new association: report what Windows missed */
static void axw_roam_end(struct axw_adapter *a)
{
	if (!a->roaming)
		return;
	WRITE_ONCE(a->roaming, false);
	if (a->roam_hid_down) {
		a->roam_hid_down = false;
		pr_info("axw: disconnected\n");
		a->ops->link(a->host, 0);
	}
}

static void axw_rates_from_ies(const u8 *ies, int len, u8 *rates)
{
	const struct element *e;
	int n = 0;

	for_each_element(e, ies, len) {
		int i;

		if (e->id != WLAN_EID_SUPP_RATES && e->id != WLAN_EID_EXT_SUPP_RATES)
			continue;
		for (i = 0; i < e->datalen && n < 16; i++)
			rates[n++] = e->data[i];
	}
}

/*
 * Channel width limit (adapter property). The channels get the same
 * "no 40/80/160 MHz" flags a regulatory rule would set; mac80211 then
 * narrows the connection itself and advertises the matching
 * capabilities, keeping 802.11ax. Set in orig_flags too, so regulatory
 * updates (the firmware's country code) keep them. 6 GHz channels have
 * no 40 MHz flag, so there the narrowest limit honoured is 80 MHz.
 */
static u32 axw_width_flags(u32 mhz)
{
	u32 f = 0;

	if (!mhz)
		return 0;
	if (mhz < 320)
		f |= IEEE80211_CHAN_NO_320MHZ;
	if (mhz < 160)
		f |= IEEE80211_CHAN_NO_160MHZ;
	if (mhz < 80)
		f |= IEEE80211_CHAN_NO_80MHZ;
	if (mhz < 40)
		f |= IEEE80211_CHAN_NO_HT40;
	return f;
}

static void axw_apply_width(struct axw_adapter *a)
{
	struct wiphy *wiphy;
	int band, i;

	if (!a->dev || !a->dev->ieee80211_ptr)
		return;
	wiphy = a->dev->ieee80211_ptr->wiphy;
	wiphy_lock(wiphy);
	for (band = 0; band < NUM_NL80211_BANDS; band++) {
		struct ieee80211_supported_band *sband = wiphy->bands[band];
		bool off;
		u32 f;

		if (!sband)
			continue;
		if (band == NL80211_BAND_2GHZ)
			f = axw_width_flags(a->cfg.max_width_2g);
		else if (band == NL80211_BAND_5GHZ || band == NL80211_BAND_6GHZ)
			f = axw_width_flags(a->cfg.max_width_5g);
		else
			continue;
		/* "Wireless bands": the band's channels are disabled, as if not allowed here */
		switch (a->cfg.bands) {
		case AXW_BANDS_2G:	off = band != NL80211_BAND_2GHZ; break;
		case AXW_BANDS_5G:	off = band != NL80211_BAND_5GHZ; break;
		case AXW_BANDS_NO_6G:	off = band == NL80211_BAND_6GHZ; break;
		default:		off = false;
		}
		if (off)
			f |= IEEE80211_CHAN_DISABLED;
		for (i = 0; i < sband->n_channels; i++) {
			sband->channels[i].flags |= f;
			sband->channels[i].orig_flags |= f;
		}
	}
	wiphy_unlock(wiphy);
}

void axw_set_config(struct axw_adapter *a, const struct axw_config *c)
{
	static const char *const bands[] = { "all", "2.4 GHz only", "5 GHz only", "2.4 and 5 GHz" };
	static const char *const pref[] = { "5 GHz if usable", "2.4 GHz", "5 GHz", "none" };
	static const char *const phy[] = { "802.11ax", "802.11ac", "802.11n", "802.11a/b/g" };

	a->cfg = *c;
	c = &a->cfg;
	if (a->cfg.max_width_2g != 20)
		a->cfg.max_width_2g = 0;
	switch (a->cfg.max_width_5g) {
	case 20: case 40: case 80: case 160:
		break;
	default:
		a->cfg.max_width_5g = 0;
	}
	if (a->cfg.bands > AXW_BANDS_NO_6G)
		a->cfg.bands = AXW_BANDS_ALL;
	if (a->cfg.pref_band > AXW_PREF_NONE)
		a->cfg.pref_band = AXW_PREF_AUTO;
	if (a->cfg.phy_mode > AXW_PHY_LEGACY)
		a->cfg.phy_mode = AXW_PHY_AUTO;
	if (a->cfg.txpower_dbm > 30)
		a->cfg.txpower_dbm = 0;
	a->cfg.power_save = !!a->cfg.power_save;
	if (a->cfg.have_mac && !is_valid_ether_addr(a->cfg.mac)) {
		pr_info("axw: network address %pM is not a unicast address; using the card's\n", a->cfg.mac);
		a->cfg.have_mac = 0;
	}
	{
		char w5[8], tp[12];

		snprintf(w5, sizeof(w5), c->max_width_5g ? "%u" : "auto", c->max_width_5g);
		snprintf(tp, sizeof(tp), c->txpower_dbm ? "%u dBm" : "highest", c->txpower_dbm);
		pr_info("axw: settings: bands %s, prefer %s, up to %s, max width 2.4 GHz %s / 5 GHz %s, tx power %s, power save %s\n",
			bands[c->bands], pref[c->pref_band], phy[c->phy_mode],
			c->max_width_2g ? "20" : "auto", w5, tp, c->power_save ? "on" : "off");
	}
	if (c->roam_trigger_dbm)
		pr_info("axw: roaming: below %d dBm, to an AP %u dB better\n", c->roam_trigger_dbm, c->roam_delta_db);
	else
		pr_info("axw: roaming off\n");
	if (c->have_mac)
		pr_info("axw: network address %pM\n", c->mac);
}

static void axw_wiphy_idx(struct axw_adapter *a, struct nlattr **tb, void *ctx)
{
	if (tb[NL80211_ATTR_WIPHY])
		*(int *)ctx = nla_get_u32(tb[NL80211_ATTR_WIPHY]);
}

/*
 * Transmit power (for the radio: mac80211 keeps a per-interface limit
 * per link, and links can be set up again from the radio's value) and
 * power save (per interface). After the interface is up.
 */
static void axw_iface_settings(struct axw_adapter *a)
{
	struct nlmsghdr *nlh;
	struct sk_buff *msg;
	int r1 = -ENODEV, r2 = -ENOMEM, wiphy = -1;

	mutex_lock(&a->req_lock);
	msg = axw_msg(a, NL80211_CMD_GET_INTERFACE, 0, &nlh);
	if (msg) {
		nla_put_u32(msg, NL80211_ATTR_IFINDEX, a->ifindex);
		axw_send(a, msg, nlh, axw_wiphy_idx, &wiphy);
	}
	msg = wiphy >= 0 ? axw_msg(a, NL80211_CMD_SET_WIPHY, AXW_MSG_NO_IF, &nlh) : NULL;
	if (msg) {
		nla_put_u32(msg, NL80211_ATTR_WIPHY, wiphy);
		if (a->cfg.txpower_dbm) {
			nla_put_u32(msg, NL80211_ATTR_WIPHY_TX_POWER_SETTING, NL80211_TX_POWER_LIMITED);
			nla_put_u32(msg, NL80211_ATTR_WIPHY_TX_POWER_LEVEL, a->cfg.txpower_dbm * 100);
		} else {
			nla_put_u32(msg, NL80211_ATTR_WIPHY_TX_POWER_SETTING, NL80211_TX_POWER_AUTOMATIC);
		}
		r1 = axw_send(a, msg, nlh, NULL, NULL);
	}
	msg = axw_msg(a, NL80211_CMD_SET_POWER_SAVE, 0, &nlh);
	if (msg) {
		nla_put_u32(msg, NL80211_ATTR_IFINDEX, a->ifindex);
		nla_put_u32(msg, NL80211_ATTR_PS_STATE,
			    a->cfg.power_save ? NL80211_PS_ENABLED : NL80211_PS_DISABLED);
		r2 = axw_send(a, msg, nlh, NULL, NULL);
	}
	mutex_unlock(&a->req_lock);
	if (r1 || r2 || a->cfg.txpower_dbm)
		pr_info("axw: phy%d tx power %s: %d, power save %s: %d\n", wiphy,
			a->cfg.txpower_dbm ? "limit" : "auto", r1, a->cfg.power_save ? "on" : "off", r2);
}

static u32 axw_chan_width_mhz(u32 w)
{
	switch (w) {
	case NL80211_CHAN_WIDTH_20_NOHT:
	case NL80211_CHAN_WIDTH_20:	return 20;
	case NL80211_CHAN_WIDTH_40:	return 40;
	case NL80211_CHAN_WIDTH_80:	return 80;
	case NL80211_CHAN_WIDTH_80P80:
	case NL80211_CHAN_WIDTH_160:	return 160;
	case NL80211_CHAN_WIDTH_320:	return 320;
	default:			return 0;
	}
}

static void axw_iface_info(struct axw_adapter *a, struct nlattr **tb, void *ctx)
{
	struct axw_link *l = ctx;

	if (tb[NL80211_ATTR_CHANNEL_WIDTH])
		l->width_mhz = axw_chan_width_mhz(nla_get_u32(tb[NL80211_ATTR_CHANNEL_WIDTH]));
	if (tb[NL80211_ATTR_WIPHY_TX_POWER_LEVEL])
		l->txpower_dbm = (s32)nla_get_u32(tb[NL80211_ATTR_WIPHY_TX_POWER_LEVEL]) / 100;
}

/* channel width and transmit power in use */
static void axw_query_iface(struct axw_adapter *a, struct axw_link *l)
{
	struct nlmsghdr *nlh;
	struct sk_buff *msg;

	mutex_lock(&a->req_lock);
	msg = axw_msg(a, NL80211_CMD_GET_INTERFACE, 0, &nlh);
	if (msg) {
		nla_put_u32(msg, NL80211_ATTR_IFINDEX, a->ifindex);
		axw_send(a, msg, nlh, axw_iface_info, l);
	}
	mutex_unlock(&a->req_lock);
}

static void axw_connected(struct axw_adapter *a, struct nlattr **tb)
{
	const u8 *bssid = nla_data(tb[NL80211_ATTR_MAC]);
	struct axw_bss_list *l;
	struct axw_link link = {};
	u8 *req = NULL, *resp = NULL, *oreq, *oresp;
	u32 req_len = 0, resp_len = 0;
	unsigned long flags;
	char sbuf[33];
	int idx;

	if (tb[NL80211_ATTR_REQ_IE]) {
		req_len = nla_len(tb[NL80211_ATTR_REQ_IE]);
		req = kmemdup(nla_data(tb[NL80211_ATTR_REQ_IE]), req_len, GFP_KERNEL);
	}
	if (tb[NL80211_ATTR_RESP_IE]) {
		resp_len = nla_len(tb[NL80211_ATTR_RESP_IE]);
		resp = kmemdup(nla_data(tb[NL80211_ATTR_RESP_IE]), resp_len, GFP_KERNEL);
	}
	link.connected = 1;
	memcpy(link.bssid, bssid, ETH_ALEN);
	l = axw_pick_bss(a, NULL, 0, bssid, &idx);
	if (l) {
		struct axw_bss *b = &l->bss[idx];

		link.ssid_len = b->ssid_len;
		memcpy(link.ssid, b->ssid, b->ssid_len);
		link.freq_mhz = b->freq_mhz;
		link.signal_dbm = b->signal_dbm;
		link.beacon_interval = b->beacon_interval;
		link.capability = b->capability;
		axw_rates_from_ies(b->ies, b->ie_len, link.rates);
		kfree(l);
	}
	axw_query_iface(a, &link);
	spin_lock_irqsave(&a->state_lock, flags);
	a->link = link;
	oreq = a->req_ies;
	oresp = a->resp_ies;
	a->req_ies = req;
	a->req_ies_len = req ? req_len : 0;
	a->resp_ies = resp;
	a->resp_ies_len = resp ? resp_len : 0;
	a->resp_status = 0;
	spin_unlock_irqrestore(&a->state_lock, flags);
	kfree(oreq);
	kfree(oresp);
	if (a->roaming)
		pr_info("axw: roamed\n");
	WRITE_ONCE(a->roaming, false);
	a->roam_hid_down = false;
	/* first roaming scan no sooner than 10 s after connecting */
	a->roam_scan_at = jiffies - msecs_to_jiffies(AXW_ROAM_SCAN_MS - 10000);
	pr_info("axw: connected to %pM (%s) at %u MHz, %u MHz wide, tx power %d dBm\n", bssid,
		axw_ssid_str(link.ssid, link.ssid_len, sbuf), link.freq_mhz, link.width_mhz, link.txpower_dbm);
	a->ops->link(a->host, 1);
	mod_delayed_work(system_wq, &a->link_work, msecs_to_jiffies(100));
}

static bool axw_link_weak(struct axw_adapter *a)
{
	unsigned long flags;
	bool weak;

	spin_lock_irqsave(&a->state_lock, flags);
	weak = a->cfg.roam_trigger_dbm && a->link.connected && a->link.signal_dbm &&
	       a->link.signal_dbm < a->cfg.roam_trigger_dbm;
	spin_unlock_irqrestore(&a->state_lock, flags);
	return weak;
}

/*
 * After a roaming scan: is there an AP of the same network that is enough
 * better than the current one (signal plus band preference)? Then
 * reassociate to it (connect_work).
 */
static void axw_roam_eval(struct axw_adapter *a)
{
	struct axw_bss_list *l;
	struct axw_link link;
	struct axw_bss cur = {};
	unsigned long flags;
	int best = -1, best_score = 0, cur_score;
	u32 i;

	spin_lock_irqsave(&a->state_lock, flags);
	link = a->link;
	spin_unlock_irqrestore(&a->state_lock, flags);
	if (!link.connected || a->roaming || a->conn.bssid || !a->cfg.roam_trigger_dbm) {
		pr_info("axw: roaming scan done, not roaming (%s)\n", !link.connected ? "not connected" :
			a->roaming ? "already roaming" : a->conn.bssid ? "AP chosen by Windows" : "off");
		return;
	}
	cur.freq_mhz = link.freq_mhz;
	cur.signal_dbm = link.signal_dbm;
	cur_score = axw_bss_score(a, &cur);
	l = axw_bss_get(a);
	if (!l)
		return;
	for (i = 0; i < l->count; i++) {
		struct axw_bss *b = &l->bss[i];
		int sc;

		if (b->ssid_len != link.ssid_len || memcmp(b->ssid, link.ssid, link.ssid_len) ||
		    ether_addr_equal(b->bssid, link.bssid) || axw_bss_bad(a, b->bssid) ||
		    !axw_bss_usable(b, &a->conn))
			continue;
		sc = axw_bss_score(a, b);
		if (best < 0 || sc > best_score) {
			best = i;
			best_score = sc;
		}
	}
	if (best >= 0 && best_score >= cur_score + (int)a->cfg.roam_delta_db) {
		struct axw_bss *b = &l->bss[best];

		pr_info("axw: roaming from %pM (%u MHz, %d dBm) to %pM (%u MHz, %d dBm)\n",
			link.bssid, link.freq_mhz, link.signal_dbm, b->bssid, b->freq_mhz, b->signal_dbm);
		ether_addr_copy(a->roam_to, b->bssid);
		a->roam_hid_down = false;
		a->conn_tries = 1;
		WRITE_ONCE(a->roaming, true);
		schedule_work(&a->connect_work);
	} else if (best >= 0) {
		pr_info("axw: staying on %pM (%d dBm): best other AP %pM at %d dBm\n", link.bssid,
			link.signal_dbm, l->bss[best].bssid, l->bss[best].signal_dbm);
	} else {
		pr_info("axw: staying on %pM (%d dBm): no other AP of the network (%u in range)\n",
			link.bssid, link.signal_dbm, l->count);
	}
	kfree(l);
}

static void axw_event(struct axw_adapter *a, u8 cmd, struct nlattr **tb)
{
	if (tb[NL80211_ATTR_IFINDEX] && nla_get_u32(tb[NL80211_ATTR_IFINDEX]) != a->ifindex)
		return;
	switch (cmd) {
	case NL80211_CMD_NEW_SCAN_RESULTS:
	case NL80211_CMD_SCAN_ABORTED:
		mutex_lock(&a->req_lock);
		axw_refresh_scan(a);
		mutex_unlock(&a->req_lock);
		complete_all(&a->scan_done);
		/* a roaming scan, or any scan (Windows scans about every
		 * minute) while the signal is weak */
		if (a->roam_scan || axw_link_weak(a)) {
			a->roam_scan = false;
			axw_roam_eval(a);
		}
		break;
	case NL80211_CMD_CONNECT:
	case NL80211_CMD_ROAM: {
		u16 status = tb[NL80211_ATTR_STATUS_CODE] ?
			     nla_get_u16(tb[NL80211_ATTR_STATUS_CODE]) : 0;

		if (cmd == NL80211_CMD_CONNECT &&
		    (status || tb[NL80211_ATTR_TIMED_OUT] || !tb[NL80211_ATTR_MAC])) {
			pr_info("axw: association failed: status %u%s\n", status,
				tb[NL80211_ATTR_TIMED_OUT] ? " (timed out)" : "");
			a->resp_status = status;
			axw_set_link_down(a);
			/* no answer: try the next AP with this name, if Windows did not pick one */
			if (tb[NL80211_ATTR_TIMED_OUT] && !is_zero_ether_addr(a->conn_cur) && !a->conn.bssid &&
			    a->conn_tries && a->conn_tries < AXW_CONNECT_TRIES && !READ_ONCE(a->dying)) {
				axw_mark_bad(a, a->conn_cur);
				a->conn_tries++;
				pr_info("axw: %pM did not answer; trying another AP\n", a->conn_cur);
				schedule_work(&a->connect_work);
			} else {
				axw_roam_end(a);
			}
			break;
		}
		if (tb[NL80211_ATTR_MAC])
			axw_connected(a, tb);
		break;
	}
	case NL80211_CMD_DISCONNECT:
		pr_info("axw: disconnect event (reason %u%s)\n",
			tb[NL80211_ATTR_REASON_CODE] ? nla_get_u16(tb[NL80211_ATTR_REASON_CODE]) : 0,
			tb[NL80211_ATTR_DISCONNECTED_BY_AP] ? ", by AP" : "");
		axw_set_link_down(a);
		/* the AP dropped us while roaming was not under way: done */
		if (a->roaming && tb[NL80211_ATTR_DISCONNECTED_BY_AP])
			axw_roam_end(a);
		break;
	default:
		break;
	}
}

static void axw_ev_work(struct work_struct *work)
{
	struct axw_adapter *a = container_of(work, struct axw_adapter, ev_work);
	struct sk_buff *skb;

	while ((skb = skb_dequeue(&a->events))) {
		struct nlmsghdr *h;
		int rem = skb->len;

		for (h = nlmsg_hdr(skb); nlmsg_ok(h, rem); h = nlmsg_next(h, &rem)) {
			struct nlattr *tb[NL80211_ATTR_MAX + 1];

			if (h->nlmsg_type == a->family && !axw_parse(h, tb))
				axw_event(a, ((struct genlmsghdr *)nlmsg_data(h))->cmd, tb);
		}
		kfree_skb(skb);
	}
}

/* signal and rate of the current AP, for OID_802_11_RSSI and link speed */
static void axw_station_info(struct axw_adapter *a, struct nlattr **tb, void *ctx)
{
	struct nlattr *si[NL80211_STA_INFO_MAX + 1], *ri[NL80211_RATE_INFO_MAX + 1];
	unsigned long flags;
	s32 sig = 0;
	u32 rate = 0;

	(void)ctx;
	if (!tb[NL80211_ATTR_STA_INFO] ||
	    nla_parse_nested_deprecated(si, NL80211_STA_INFO_MAX, tb[NL80211_ATTR_STA_INFO], NULL, NULL))
		return;
	if (si[NL80211_STA_INFO_SIGNAL_AVG])
		sig = (s8)nla_get_u8(si[NL80211_STA_INFO_SIGNAL_AVG]);
	else if (si[NL80211_STA_INFO_SIGNAL])
		sig = (s8)nla_get_u8(si[NL80211_STA_INFO_SIGNAL]);
	if (si[NL80211_STA_INFO_TX_BITRATE] &&
	    !nla_parse_nested_deprecated(ri, NL80211_RATE_INFO_MAX, si[NL80211_STA_INFO_TX_BITRATE], NULL, NULL)) {
		if (ri[NL80211_RATE_INFO_BITRATE32])
			rate = nla_get_u32(ri[NL80211_RATE_INFO_BITRATE32]);
		else if (ri[NL80211_RATE_INFO_BITRATE])
			rate = nla_get_u16(ri[NL80211_RATE_INFO_BITRATE]);
	}
	spin_lock_irqsave(&a->state_lock, flags);
	if (sig)
		a->link.signal_dbm = sig;
	if (rate)
		a->link.tx_rate_100kbps = rate;
	spin_unlock_irqrestore(&a->state_lock, flags);
}

static int axw_scan_freqs(struct axw_adapter *a, const u8 *ssid, u32 ssid_len,
			  const u32 *freqs, int nfreqs);

static void axw_link_work(struct work_struct *work)
{
	struct axw_adapter *a = container_of(to_delayed_work(work), struct axw_adapter, link_work);
	struct nlmsghdr *nlh;
	struct sk_buff *msg;
	u8 bssid[ETH_ALEN];
	unsigned long flags;
	int connected;

	spin_lock_irqsave(&a->state_lock, flags);
	connected = a->link.connected;
	memcpy(bssid, a->link.bssid, ETH_ALEN);
	spin_unlock_irqrestore(&a->state_lock, flags);
	if (!connected || READ_ONCE(a->dying))
		return;
	mutex_lock(&a->req_lock);
	msg = axw_msg(a, NL80211_CMD_GET_STATION, 0, &nlh);
	if (msg) {
		nla_put(msg, NL80211_ATTR_MAC, ETH_ALEN, bssid);
		axw_send(a, msg, nlh, axw_station_info, NULL);
	}
	mutex_unlock(&a->req_lock);

	/* weak signal: look for a better AP of the network (not when Windows
	 * chose the AP itself) */
	if (a->cfg.roam_trigger_dbm && !a->conn.bssid && !a->roaming && !a->roam_scan) {
		struct axw_link l;

		spin_lock_irqsave(&a->state_lock, flags);
		l = a->link;
		spin_unlock_irqrestore(&a->state_lock, flags);
		if (l.connected && l.signal_dbm && l.signal_dbm < a->cfg.roam_trigger_dbm &&
		    time_after(jiffies, a->roam_scan_at + msecs_to_jiffies(AXW_ROAM_SCAN_MS))) {
			struct axw_bss_list *bl = axw_bss_get(a);
			u32 freqs[16];
			int n = 0, k;
			u32 i;

			/* the channels where other APs of the network were seen:
			 * quick; all channels only when none is known */
			for (i = 0; bl && i < bl->count && n < ARRAY_SIZE(freqs); i++) {
				struct axw_bss *b = &bl->bss[i];

				if (b->ssid_len != l.ssid_len || memcmp(b->ssid, l.ssid, l.ssid_len) ||
				    ether_addr_equal(b->bssid, l.bssid))
					continue;
				for (k = 0; k < n && freqs[k] != b->freq_mhz; k++)
					;
				if (k == n)
					freqs[n++] = b->freq_mhz;
			}
			kfree(bl);
			a->roam_scan_at = jiffies;
			a->roam_scan = true;
			pr_info("axw: signal %d dBm: looking for a better AP (%d channel(s)%s)\n",
				l.signal_dbm, n, n ? "" : ", all");
			if (axw_scan_freqs(a, l.ssid, l.ssid_len, freqs, n))
				a->roam_scan = false;
		}
	}
	schedule_delayed_work(&a->link_work, msecs_to_jiffies(AXW_LINK_POLL_MS));
}

/* ------------------------------------------------------------------ */
/* control                                                             */

int axw_scan(struct axw_adapter *a, const u8 *ssid, u32 ssid_len)
{
	return axw_scan_freqs(a, ssid, ssid_len, NULL, 0);
}

/* @freqs: only these channels (MHz), else all */
static int axw_scan_freqs(struct axw_adapter *a, const u8 *ssid, u32 ssid_len,
			  const u32 *freqs, int nfreqs)
{
	struct nlattr *ssids;
	struct nlmsghdr *nlh;
	struct sk_buff *msg;
	int ret;

	if (!a->up)
		return -ENETDOWN;
	mutex_lock(&a->req_lock);
	msg = axw_msg(a, NL80211_CMD_TRIGGER_SCAN, 0, &nlh);
	if (!msg) {
		mutex_unlock(&a->req_lock);
		return -ENOMEM;
	}
	/* active scan: the wildcard SSID, plus a hidden network if named */
	ssids = nla_nest_start(msg, NL80211_ATTR_SCAN_SSIDS);
	nla_put(msg, 1, 0, "");
	if (ssid_len && ssid_len <= 32)
		nla_put(msg, 2, ssid_len, ssid);
	nla_nest_end(msg, ssids);
	if (nfreqs) {
		struct nlattr *fl = nla_nest_start(msg, NL80211_ATTR_SCAN_FREQUENCIES);
		int i;

		for (i = 0; i < nfreqs; i++)
			nla_put_u32(msg, i + 1, freqs[i]);
		nla_nest_end(msg, fl);
	}
	reinit_completion(&a->scan_done);
	ret = axw_send(a, msg, nlh, NULL, NULL);
	mutex_unlock(&a->req_lock);
	if (ret == -EBUSY)
		ret = 0;	/* one is already running; its results will do */
	if (ret)
		pr_info("axw: scan request failed: %d\n", ret);
	return ret;
}

/* WPA (vendor) or RSN element offered by the AP */
struct axw_sec {
	bool present;
	u32 group;
	bool pw_ccmp, pw_tkip;
	bool akm_8021x, akm_psk;
};

static u32 axw_suite(const u8 *p) { return (p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3]; }

static void axw_parse_sec(const u8 *data, int len, struct axw_sec *s)
{
	int n, i;

	memset(s, 0, sizeof(*s));
	if (len < 2 + 4)
		return;
	data += 2;	/* version */
	len -= 2;
	s->group = axw_suite(data);
	data += 4;
	len -= 4;
	s->present = true;
	if (len < 2) {
		s->pw_ccmp = true;	/* default pairwise */
		return;
	}
	n = data[0] | (data[1] << 8);
	data += 2;
	len -= 2;
	for (i = 0; i < n && len >= 4; i++, data += 4, len -= 4) {
		u8 t = data[3];

		if (t == 4)
			s->pw_ccmp = true;
		else if (t == 2)
			s->pw_tkip = true;
	}
	if (i < n)
		return;
	if (len < 2) {
		s->akm_8021x = true;	/* default AKM */
		return;
	}
	n = data[0] | (data[1] << 8);
	data += 2;
	len -= 2;
	for (i = 0; i < n && len >= 4; i++, data += 4, len -= 4) {
		/* 00-0F-AC (RSN) or 00-50-F2 (WPA): 1 802.1X, 2 PSK */
		if (data[3] == 1)
			s->akm_8021x = true;
		else if (data[3] == 2)
			s->akm_psk = true;
	}
}

static void axw_find_sec(const u8 *ies, int len, struct axw_sec *rsn, struct axw_sec *wpa)
{
	const struct element *e;

	memset(rsn, 0, sizeof(*rsn));
	memset(wpa, 0, sizeof(*wpa));
	e = cfg80211_find_elem(WLAN_EID_RSN, ies, len);
	if (e)
		axw_parse_sec(e->data, e->datalen, rsn);
	e = (const struct element *)cfg80211_find_vendor_ie(WLAN_OUI_MICROSOFT, WLAN_OUI_TYPE_MICROSOFT_WPA, ies, len);
	if (e && e->datalen > 4)
		axw_parse_sec(e->data + 4, e->datalen - 4, wpa);
}

/*
 * Can this AP do what Windows asked for? A dual-band router may list the
 * same SSID on a band with other security (6 GHz requires WPA3, which
 * Wireless Zero Configuration cannot do).
 */
static bool axw_bss_usable(const struct axw_bss *b, const struct axw_connect *c)
{
	bool wpa2 = c->auth == AXW_AUTH_WPA2 || c->auth == AXW_AUTH_WPA2_PSK;
	bool wpa1 = c->auth == AXW_AUTH_WPA || c->auth == AXW_AUTH_WPA_PSK;
	bool psk = c->auth == AXW_AUTH_WPA_PSK || c->auth == AXW_AUTH_WPA2_PSK;
	bool privacy = b->capability & WLAN_CAPABILITY_PRIVACY;
	struct axw_sec rsn, wpa, *s;

	if (!wpa1 && !wpa2)
		return privacy == (c->enc != AXW_ENC_NONE);
	axw_find_sec(b->ies, b->ie_len, &rsn, &wpa);
	s = wpa2 ? &rsn : &wpa;
	if (!s->present || !(psk ? s->akm_psk : s->akm_8021x))
		return false;
	return c->enc == AXW_ENC_AES ? s->pw_ccmp || s->pw_tkip : s->pw_tkip;
}

static int axw_put_suites(struct sk_buff *msg, int attr, const u32 *s, int n)
{
	return nla_put(msg, attr, n * sizeof(u32), s);
}

static int axw_disconnect_now(struct axw_adapter *a);

static int axw_connect_now(struct axw_adapter *a, const struct axw_connect *c)
{
	bool wpa2 = c->auth == AXW_AUTH_WPA2 || c->auth == AXW_AUTH_WPA2_PSK;
	bool wpa1 = c->auth == AXW_AUTH_WPA || c->auth == AXW_AUTH_WPA_PSK;
	bool psk = c->auth == AXW_AUTH_WPA_PSK || c->auth == AXW_AUTH_WPA2_PSK;
	struct axw_bss_list *l = NULL;
	struct axw_bss *b = NULL;
	struct nlmsghdr *nlh;
	struct sk_buff *msg;
	u8 ie[32], *p = ie;
	char sbuf[33];
	u32 pairwise = 0, group = 0, akm;
	int idx, ret, i;

	if (!a->up)
		return -ENETDOWN;
	if (!c->ssid_len || c->ssid_len > 32)
		return -EINVAL;
	if (c->auth == AXW_AUTH_WPA_NONE)
		return -EOPNOTSUPP;	/* ad hoc WPA */

	axw_disconnect_now(a);
	axw_apply_width(a);	/* again: cheap, and survives anything that reset the flags */

	l = axw_pick_bss_for(a, c->ssid, c->ssid_len, c->bssid, c, &idx);
	if (!l) {
		/* not seen yet (or hidden): look for it specifically */
		axw_scan(a, c->ssid, c->ssid_len);
		wait_for_completion_timeout(&a->scan_done, msecs_to_jiffies(8000));
		l = axw_pick_bss_for(a, c->ssid, c->ssid_len, c->bssid, c, &idx);
	}
	if (!l)	/* nothing fits: try any AP with the name; it will say why not */
		l = axw_pick_bss(a, c->ssid, c->ssid_len, c->bssid, &idx);
	if (l)
		b = &l->bss[idx];
	if (b)
		ether_addr_copy(a->conn_cur, b->bssid);
	else
		eth_zero_addr(a->conn_cur);

	if (wpa1 || wpa2) {
		struct axw_sec rsn, wpa, *s;

		if (!b) {
			pr_info("axw: \"%s\" not found; WPA needs the AP's security element\n",
				axw_ssid_str(c->ssid, c->ssid_len, sbuf));
			return -ENOENT;
		}
		axw_find_sec(b->ies, b->ie_len, &rsn, &wpa);
		s = wpa2 ? &rsn : &wpa;
		if (!s->present) {
			pr_info("axw: \"%s\" offers no %s\n", axw_ssid_str(c->ssid, c->ssid_len, sbuf),
				wpa2 ? "RSN" : "WPA");
			kfree(l);
			return -EOPNOTSUPP;
		}
		if (c->enc == AXW_ENC_AES && s->pw_ccmp)
			pairwise = WLAN_CIPHER_SUITE_CCMP;
		else if (c->enc >= AXW_ENC_TKIP && s->pw_tkip)
			pairwise = WLAN_CIPHER_SUITE_TKIP;
		else {
			pr_info("axw: no usable pairwise cipher (setting %d)\n", c->enc);
			kfree(l);
			return -EOPNOTSUPP;
		}
		/* WPA (v1) suites use the Microsoft OUI; cfg80211 wants 00-0F-AC */
		group = (s->group & 0xff) | (WLAN_CIPHER_SUITE_CCMP & 0xffffff00);
		akm = psk ? WLAN_AKM_SUITE_PSK : WLAN_AKM_SUITE_8021X;

		/* the element we send; the supplicant checks it against EAPOL */
		if (wpa2) {
			*p++ = WLAN_EID_RSN;
			*p++ = 20;
			*p++ = 1; *p++ = 0;				/* version */
			*p++ = 0x00; *p++ = 0x0f; *p++ = 0xac; *p++ = s->group & 0xff;
			*p++ = 1; *p++ = 0;
			*p++ = 0x00; *p++ = 0x0f; *p++ = 0xac; *p++ = pairwise & 0xff;
			*p++ = 1; *p++ = 0;
			*p++ = 0x00; *p++ = 0x0f; *p++ = 0xac; *p++ = akm & 0xff;
			*p++ = 0; *p++ = 0;				/* capabilities */
		} else {
			*p++ = WLAN_EID_VENDOR_SPECIFIC;
			*p++ = 22;
			*p++ = 0x00; *p++ = 0x50; *p++ = 0xf2; *p++ = 1;
			*p++ = 1; *p++ = 0;				/* version */
			*p++ = 0x00; *p++ = 0x50; *p++ = 0xf2; *p++ = s->group & 0xff;
			*p++ = 1; *p++ = 0;
			*p++ = 0x00; *p++ = 0x50; *p++ = 0xf2; *p++ = pairwise & 0xff;
			*p++ = 1; *p++ = 0;
			*p++ = 0x00; *p++ = 0x50; *p++ = 0xf2; *p++ = akm & 0xff;
		}
	}

	mutex_lock(&a->req_lock);
	msg = axw_msg(a, NL80211_CMD_CONNECT, 0, &nlh);
	if (!msg) {
		mutex_unlock(&a->req_lock);
		kfree(l);
		return -ENOMEM;
	}
	nla_put(msg, NL80211_ATTR_SSID, c->ssid_len, c->ssid);
	if (b) {
		nla_put(msg, NL80211_ATTR_MAC, ETH_ALEN, b->bssid);
		nla_put_u32(msg, NL80211_ATTR_WIPHY_FREQ, b->freq_mhz);
	} else if (c->bssid) {
		nla_put(msg, NL80211_ATTR_MAC, ETH_ALEN, c->bssid);
	}
	nla_put_u32(msg, NL80211_ATTR_AUTH_TYPE,
		    c->auth == AXW_AUTH_SHARED ? NL80211_AUTHTYPE_SHARED_KEY :
		    c->auth == AXW_AUTH_AUTO ? NL80211_AUTHTYPE_AUTOMATIC :
		    NL80211_AUTHTYPE_OPEN_SYSTEM);
	if (c->enc != AXW_ENC_NONE)
		nla_put_flag(msg, NL80211_ATTR_PRIVACY);
	/* "Wireless mode": highest 802.11 generation used */
	if (a->cfg.phy_mode >= AXW_PHY_AC) {
		nla_put_flag(msg, NL80211_ATTR_DISABLE_EHT);
		nla_put_flag(msg, NL80211_ATTR_DISABLE_HE);
	}
	if (a->cfg.phy_mode >= AXW_PHY_N)
		nla_put_flag(msg, NL80211_ATTR_DISABLE_VHT);
	if (a->cfg.phy_mode >= AXW_PHY_LEGACY)
		nla_put_flag(msg, NL80211_ATTR_DISABLE_HT);
	if (wpa1 || wpa2) {
		nla_put_u32(msg, NL80211_ATTR_WPA_VERSIONS, wpa2 ? NL80211_WPA_VERSION_2 : NL80211_WPA_VERSION_1);
		axw_put_suites(msg, NL80211_ATTR_CIPHER_SUITES_PAIRWISE, &pairwise, 1);
		nla_put_u32(msg, NL80211_ATTR_CIPHER_SUITE_GROUP, group);
		axw_put_suites(msg, NL80211_ATTR_AKM_SUITES, &akm, 1);
		nla_put(msg, NL80211_ATTR_IE, p - ie, ie);
	} else if (c->enc == AXW_ENC_WEP) {
		/* static WEP keys go in with the request (needed for shared key) */
		struct nlattr *keys = nla_nest_start(msg, NL80211_ATTR_KEYS);
		int n = 0;

		for (i = 0; i < 4; i++) {
			struct nlattr *k;

			if (!a->wep[i].len)
				continue;
			k = nla_nest_start(msg, ++n);
			nla_put(msg, NL80211_KEY_DATA, a->wep[i].len, a->wep[i].key);
			nla_put_u8(msg, NL80211_KEY_IDX, i);
			if (i == a->wep_tx)
				nla_put_flag(msg, NL80211_KEY_DEFAULT);
			nla_nest_end(msg, k);
		}
		nla_nest_end(msg, keys);
		if (!n)
			nla_nest_cancel(msg, keys);
	}
	ret = axw_send(a, msg, nlh, NULL, NULL);
	mutex_unlock(&a->req_lock);
	if (b)
		pr_info("axw: connecting to \"%s\" %pM (%u MHz, %d dBm): %d\n",
			axw_ssid_str(c->ssid, c->ssid_len, sbuf), b->bssid, b->freq_mhz, b->signal_dbm, ret);
	else
		pr_info("axw: connecting to \"%s\" (not seen): %d\n",
			axw_ssid_str(c->ssid, c->ssid_len, sbuf), ret);
	kfree(l);
	return ret;
}

static void axw_connect_work(struct work_struct *work)
{
	struct axw_adapter *a = container_of(work, struct axw_adapter, connect_work);

	if (READ_ONCE(a->dying))
		return;
	if (READ_ONCE(a->roaming) && a->conn_tries <= 1) {
		struct axw_connect c = a->conn;

		c.bssid = a->roam_to;
		axw_connect_now(a, &c);
	} else {
		axw_connect_now(a, &a->conn);
	}
}

/*
 * Asynchronous: the result arrives as a link change. NDIS expects
 * OID_802_11_SSID to complete promptly, and connecting can include a
 * directed scan of several seconds.
 */
int axw_connect(struct axw_adapter *a, const struct axw_connect *c)
{
	if (!a->up)
		return -ENETDOWN;
	if (!c->ssid_len || c->ssid_len > 32)
		return -EINVAL;
	if (c->auth == AXW_AUTH_WPA_NONE)
		return -EOPNOTSUPP;
	flush_work(&a->connect_work);
	axw_roam_end(a);
	a->roam_scan_at = jiffies;
	a->conn_tries = 1;
	a->conn = *c;
	memcpy(a->conn_ssid, c->ssid, c->ssid_len);
	a->conn.ssid = a->conn_ssid;
	if (c->bssid) {
		memcpy(a->conn_bssid, c->bssid, ETH_ALEN);
		a->conn.bssid = a->conn_bssid;
	}
	schedule_work(&a->connect_work);
	return 0;
}

/* from Windows: also ends trying other APs */
int axw_disconnect(struct axw_adapter *a)
{
	a->conn_tries = 0;
	cancel_work_sync(&a->connect_work);
	axw_roam_end(a);
	return axw_disconnect_now(a);
}

static int axw_disconnect_now(struct axw_adapter *a)
{
	struct nlmsghdr *nlh;
	struct sk_buff *msg;
	int ret;

	if (!a->up)
		return 0;
	mutex_lock(&a->req_lock);
	msg = axw_msg(a, NL80211_CMD_DISCONNECT, 0, &nlh);
	if (!msg) {
		mutex_unlock(&a->req_lock);
		return -ENOMEM;
	}
	nla_put_u16(msg, NL80211_ATTR_REASON_CODE, WLAN_REASON_DEAUTH_LEAVING);
	ret = axw_send(a, msg, nlh, NULL, NULL);
	mutex_unlock(&a->req_lock);
	if (ret == -ENOTCONN)
		ret = 0;
	axw_set_link_down(a);
	return ret;
}

static u32 axw_cipher(const struct axw_key *k)
{
	switch (k->key_len) {
	case 5:
		return WLAN_CIPHER_SUITE_WEP40;
	case 13:
		return WLAN_CIPHER_SUITE_WEP104;
	case 32:
		return WLAN_CIPHER_SUITE_TKIP;
	case 16:
		return WLAN_CIPHER_SUITE_CCMP;
	default:
		return 0;
	}
}

int axw_add_key(struct axw_adapter *a, const struct axw_key *k)
{
	u32 cipher = axw_cipher(k);
	struct nlmsghdr *nlh;
	struct sk_buff *msg;
	struct nlattr *key;
	u8 data[32];
	int ret;
	bool connected;

	if (!cipher || k->index > 3)
		return -EINVAL;
	connected = READ_ONCE(a->link.connected);
	if (cipher == WLAN_CIPHER_SUITE_WEP40 || cipher == WLAN_CIPHER_SUITE_WEP104) {
		memcpy(a->wep[k->index].key, k->key, k->key_len);
		a->wep[k->index].len = k->key_len;
		if (k->tx)
			a->wep_tx = k->index;
		if (!connected)
			return 0;	/* goes in with the next connect */
	} else if (!a->up) {
		return -ENETDOWN;
	} else if (!connected) {
		/* WZC "parks" the adapter on a random SSID with a random key;
		 * there is no association to put it on. Accept and drop it. */
		pr_info("axw: %s key %u ignored: not associated\n", k->pairwise ? "pairwise" : "group",
			k->index);
		return 0;
	}

	memcpy(data, k->key, k->key_len);
	if (cipher == WLAN_CIPHER_SUITE_TKIP) {
		/* NDIS gives the PTK layout (authenticator->supplicant MIC key
		 * first); nl80211 wants the station's TX MIC key first */
		memcpy(data + 16, k->key + 24, 8);
		memcpy(data + 24, k->key + 16, 8);
	}

	mutex_lock(&a->req_lock);
	msg = axw_msg(a, NL80211_CMD_NEW_KEY, 0, &nlh);
	if (!msg) {
		mutex_unlock(&a->req_lock);
		return -ENOMEM;
	}
	key = nla_nest_start(msg, NL80211_ATTR_KEY);
	nla_put(msg, NL80211_KEY_DATA, k->key_len, data);
	nla_put_u8(msg, NL80211_KEY_IDX, k->index);
	nla_put_u32(msg, NL80211_KEY_CIPHER, cipher);
	nla_put_u32(msg, NL80211_KEY_TYPE, k->pairwise ? NL80211_KEYTYPE_PAIRWISE : NL80211_KEYTYPE_GROUP);
	if (k->rsc_valid && cipher != WLAN_CIPHER_SUITE_WEP40 && cipher != WLAN_CIPHER_SUITE_WEP104) {
		u8 seq[6];
		int i;

		for (i = 0; i < 6; i++)
			seq[i] = (u8)(k->rsc >> (8 * i));
		nla_put(msg, NL80211_KEY_SEQ, 6, seq);
	}
	nla_nest_end(msg, key);
	if (k->pairwise && k->bssid)
		nla_put(msg, NL80211_ATTR_MAC, ETH_ALEN, k->bssid);
	ret = axw_send(a, msg, nlh, NULL, NULL);

	/* WEP: the transmit key is the default for unicast and multicast */
	if (!ret && k->tx && !k->pairwise &&
	    (cipher == WLAN_CIPHER_SUITE_WEP40 || cipher == WLAN_CIPHER_SUITE_WEP104)) {
		msg = axw_msg(a, NL80211_CMD_SET_KEY, 0, &nlh);
		if (msg) {
			key = nla_nest_start(msg, NL80211_ATTR_KEY);
			nla_put_u8(msg, NL80211_KEY_IDX, k->index);
			nla_put_flag(msg, NL80211_KEY_DEFAULT);
			nla_nest_end(msg, key);
			ret = axw_send(a, msg, nlh, NULL, NULL);
		}
	}
	mutex_unlock(&a->req_lock);
	pr_info("axw: %s key %u (cipher %06x:%u, %u bytes): %d\n", k->pairwise ? "pairwise" : "group",
		k->index, cipher >> 8, cipher & 0xff, k->key_len, ret);
	return ret;
}

int axw_remove_key(struct axw_adapter *a, u32 index, int pairwise, const u8 *bssid)
{
	struct nlmsghdr *nlh;
	struct sk_buff *msg;
	struct nlattr *key;
	int ret;

	if (index > 3)
		return -EINVAL;
	if (!pairwise)
		a->wep[index].len = 0;
	if (!a->up || !READ_ONCE(a->link.connected))
		return 0;
	mutex_lock(&a->req_lock);
	msg = axw_msg(a, NL80211_CMD_DEL_KEY, 0, &nlh);
	if (!msg) {
		mutex_unlock(&a->req_lock);
		return -ENOMEM;
	}
	key = nla_nest_start(msg, NL80211_ATTR_KEY);
	nla_put_u8(msg, NL80211_KEY_IDX, index);
	nla_put_u32(msg, NL80211_KEY_TYPE, pairwise ? NL80211_KEYTYPE_PAIRWISE : NL80211_KEYTYPE_GROUP);
	nla_nest_end(msg, key);
	if (pairwise && bssid)
		nla_put(msg, NL80211_ATTR_MAC, ETH_ALEN, bssid);
	ret = axw_send(a, msg, nlh, NULL, NULL);
	mutex_unlock(&a->req_lock);
	return ret == -ENOENT ? 0 : ret;
}

void axw_clear_keys(struct axw_adapter *a)
{
	memset(a->wep, 0, sizeof(a->wep));
	a->wep_tx = 0;
}

/* ------------------------------------------------------------------ */
/* cached state                                                        */

void axw_get_stats(struct axw_adapter *a, struct axw_stats *s)
{
	unsigned long flags;

	spin_lock_irqsave(&a->state_lock, flags);
	*s = a->stats;
	spin_unlock_irqrestore(&a->state_lock, flags);
}

void axw_get_mac(struct axw_adapter *a, u8 cur[6], u8 perm[6])
{
	struct net_device *dev = a->dev;

	if (!dev) {
		memset(cur, 0, ETH_ALEN);
		memset(perm, 0, ETH_ALEN);
		return;
	}
	memcpy(cur, dev->dev_addr, ETH_ALEN);
	memcpy(perm, is_zero_ether_addr(dev->perm_addr) ? dev->dev_addr : dev->perm_addr, ETH_ALEN);
}

void axw_get_link(struct axw_adapter *a, struct axw_link *l)
{
	unsigned long flags;

	spin_lock_irqsave(&a->state_lock, flags);
	*l = a->link;
	spin_unlock_irqrestore(&a->state_lock, flags);
}

void axw_get_assoc_ies(struct axw_adapter *a, u8 *req, u32 *req_len, u8 *resp, u32 *resp_len,
		       u16 *resp_capab, u16 *resp_status, u16 *resp_aid)
{
	unsigned long flags;

	spin_lock_irqsave(&a->state_lock, flags);
	if (req && a->req_ies)
		memcpy(req, a->req_ies, min(*req_len, a->req_ies_len));
	if (resp && a->resp_ies)
		memcpy(resp, a->resp_ies, min(*resp_len, a->resp_ies_len));
	*req_len = a->req_ies_len;
	*resp_len = a->resp_ies_len;
	*resp_capab = a->link.capability;
	*resp_status = a->resp_status;
	*resp_aid = 0;
	spin_unlock_irqrestore(&a->state_lock, flags);
}

/* ------------------------------------------------------------------ */
/* data path                                                           */

static void axw_stat_add(struct axw_adapter *a, u64 *pkts, u64 *bytes, unsigned int len)
{
	unsigned long flags;

	spin_lock_irqsave(&a->state_lock, flags);
	(*pkts)++;
	if (bytes)
		*bytes += len;
	spin_unlock_irqrestore(&a->state_lock, flags);
}

static int axw_netdev_rx(struct net_device *dev, struct sk_buff *skb)
{
	struct axw_adapter *a = axw_find_dev(dev);
	unsigned int len;
	u8 *frame;

	if (!a || !skb_mac_header_was_set(skb) || skb_linearize(skb)) {
		kfree_skb(skb);
		return NET_RX_DROP;
	}
	frame = skb_mac_header(skb);
	len = skb->len + (unsigned int)(skb->data - frame);
	axw_stat_add(a, &a->stats.rx_packets, &a->stats.rx_bytes, len);
	a->ops->rx(a->host, frame, len);
	consume_skb(skb);
	return NET_RX_SUCCESS;
}

void *axw_tx_alloc(struct axw_adapter *a, unsigned int len, void **data)
{
	struct net_device *dev = a->dev;
	unsigned int head;
	struct sk_buff *skb;

	if (!dev || !a->up || len < ETH_HLEN)
		return NULL;
	head = ALIGN(dev->needed_headroom + 64, 4);
	skb = alloc_skb(head + len + dev->needed_tailroom + 32, GFP_ATOMIC);
	if (!skb)
		return NULL;
	skb_reserve(skb, head);
	*data = skb_put(skb, len);
	return skb;
}

void axw_tx_free(void *pkt)
{
	kfree_skb(pkt);
}

/*
 * hand one frame to mac80211; false if its queue is stopped. Under
 * rcu_read_lock: the interface can go away (card reset, standby), and
 * unregistering waits for RCU readers before freeing it.
 */
static bool axw_xmit_one(struct axw_adapter *a, struct sk_buff *skb)
{
	struct net_device *dev = READ_ONCE(a->dev);
	u16 q = 0;

	if (!dev || !READ_ONCE(a->up)) {
		kfree_skb(skb);
		return true;	/* consumed */
	}
	skb->dev = dev;
	netdev_tx_t ret;

	if (dev->netdev_ops->ndo_select_queue)
		q = dev->netdev_ops->ndo_select_queue(dev, skb, NULL);
	if (q >= dev->real_num_tx_queues)
		q = 0;
	if (test_bit(q, &dev->lkpi_queue_stopped))
		return false;
	skb_set_queue_mapping(skb, q);
	ret = dev->netdev_ops->ndo_start_xmit(skb, dev);
	return ret == NETDEV_TX_OK;
}

static void axw_tx_drain(struct axw_adapter *a)
{
	struct sk_buff *skb;

	local_bh_disable();
	rcu_read_lock();
	while ((skb = skb_dequeue(&a->backlog))) {
		if (!axw_xmit_one(a, skb)) {
			skb_queue_head(&a->backlog, skb);
			break;
		}
	}
	rcu_read_unlock();
	local_bh_enable();
}

static void axw_tx_tasklet(struct tasklet_struct *t)
{
	axw_tx_drain(container_of(t, struct axw_adapter, tx_tasklet));
}

void axw_tx_send(struct axw_adapter *a, void *pkt)
{
	struct sk_buff *skb = pkt;
	const struct ethhdr *eth = (const struct ethhdr *)skb->data;
	unsigned int len = skb->len;

	if (!READ_ONCE(a->up)) {
		kfree_skb(skb);
		return;
	}
	skb_reset_mac_header(skb);
	skb_set_network_header(skb, ETH_HLEN);
	skb->protocol = eth_proto_is_802_3(eth->h_proto) ? eth->h_proto : htons(ETH_P_802_2);
	axw_stat_add(a, &a->stats.tx_packets, &a->stats.tx_bytes, len);

	local_bh_disable();
	rcu_read_lock();
	if (!skb_queue_empty(&a->backlog) || !axw_xmit_one(a, skb)) {
		if (skb_queue_len(&a->backlog) >= AXW_BACKLOG_MAX) {
			axw_stat_add(a, &a->stats.tx_dropped, NULL, 0);
			kfree_skb(skb);
		} else {
			skb_queue_tail(&a->backlog, skb);
		}
	}
	rcu_read_unlock();
	local_bh_enable();
}

static void axw_netdev_event(struct net_device *dev, enum lkpi_netdev_event ev)
{
	struct axw_adapter *a;

	if (ev != LKPI_NETDEV_TX_WAKE)
		return;
	a = axw_find_dev(dev);
	if (a && !skb_queue_empty(&a->backlog))
		tasklet_schedule(&a->tx_tasklet);
}

static const struct lkpi_netdev_ops axw_nd_ops = {
	.event = axw_netdev_event,
	.rx = axw_netdev_rx,
};

/* ------------------------------------------------------------------ */
/* lifetime                                                            */

static int axw_netdev_notify(struct notifier_block *nb, unsigned long event, void *ptr)
{
	struct net_device *dev = netdev_notifier_info_to_dev(ptr);
	struct axw_adapter *a;
	unsigned long flags;

	(void)nb;
	if (!dev->ieee80211_ptr || !dev->ieee80211_ptr->wiphy)
		return NOTIFY_DONE;
	spin_lock_irqsave(&axw_adapters_lock, flags);
	list_for_each_entry(a, &axw_adapters, list) {
		if (event == NETDEV_REGISTER && !a->dev &&
		    (a->match_name[0] ? !strcmp(dev->name, a->match_name) :
		     a->pdev && wiphy_dev(dev->ieee80211_ptr->wiphy) == &((struct pci_dev *)a->pdev)->dev)) {
			a->dev = dev;
			a->ifindex = dev->ifindex;
			if (a->was_bound)
				schedule_work(&a->rebind_work);	/* card reset or resumed */
			else
				complete(&a->bound);
			break;
		}
		if (event == NETDEV_UNREGISTER && a->dev == dev) {
			a->up = false;
			a->dev = NULL;
			if (a->was_bound)
				schedule_work(&a->rebind_work);
			break;
		}
	}
	spin_unlock_irqrestore(&axw_adapters_lock, flags);
	return NOTIFY_DONE;
}

static struct notifier_block axw_nb = { .notifier_call = axw_netdev_notify };

static void axw_rebind_work(struct work_struct *work);

struct axw_adapter *axw_create(void *host, const struct axw_host_ops *ops)
{
	struct axw_adapter *a = kzalloc(sizeof(*a), GFP_KERNEL);
	unsigned long flags;

	if (!a)
		return NULL;
	a->host = host;
	a->ops = ops;
	init_completion(&a->bound);
	init_completion(&a->scan_done);
	mutex_init(&a->req_lock);
	spin_lock_init(&a->state_lock);
	skb_queue_head_init(&a->replies);
	skb_queue_head_init(&a->events);
	skb_queue_head_init(&a->backlog);
	INIT_WORK(&a->ev_work, axw_ev_work);
	INIT_DELAYED_WORK(&a->link_work, axw_link_work);
	INIT_WORK(&a->connect_work, axw_connect_work);
	INIT_WORK(&a->rebind_work, axw_rebind_work);
	tasklet_setup(&a->tx_tasklet, axw_tx_tasklet);
	a->family = lkpi_genl_family_id(NL80211_GENL_NAME);
	a->req_ep = lkpi_nl_open(axw_req_rx, a);
	a->ev_ep = lkpi_nl_open(axw_ev_rx, a);
	if (a->family < 0 || !a->req_ep || !a->ev_ep) {
		if (a->req_ep)
			lkpi_nl_close(a->req_ep);
		if (a->ev_ep)
			lkpi_nl_close(a->ev_ep);
		kfree(a);
		return NULL;
	}
	lkpi_nl_join(a->ev_ep, lkpi_genl_mcast_group(NL80211_GENL_NAME, NL80211_MULTICAST_GROUP_SCAN));
	lkpi_nl_join(a->ev_ep, lkpi_genl_mcast_group(NL80211_GENL_NAME, NL80211_MULTICAST_GROUP_MLME));
	spin_lock_irqsave(&axw_adapters_lock, flags);
	list_add_tail(&a->list, &axw_adapters);
	spin_unlock_irqrestore(&axw_adapters_lock, flags);
	return a;
}

static int axw_open(struct axw_adapter *a)
{
	int ret;

	rtnl_lock();
	if (a->dev && a->cfg.have_mac && !ether_addr_equal(a->dev->dev_addr, a->cfg.mac)) {
		struct sockaddr sa;

		sa.sa_family = a->dev->type;
		memcpy(sa.sa_data, a->cfg.mac, ETH_ALEN);
		ret = a->dev->netdev_ops->ndo_set_mac_address(a->dev, &sa);
		pr_info("axw: network address %pM: %d\n", a->cfg.mac, ret);
	}
	ret = a->dev ? dev_open(a->dev, NULL) : -ENODEV;
	if (!ret) {
		/* no multicast list from Windows yet: take all multicast */
		a->dev->flags |= IFF_ALLMULTI;
		if (a->dev->netdev_ops->ndo_set_rx_mode)
			a->dev->netdev_ops->ndo_set_rx_mode(a->dev);
		a->up = true;
	}
	rtnl_unlock();
	if (!ret) {
		axw_apply_width(a);
		axw_iface_settings(a);
	}
	return ret;
}

/*
 * The card's interface went away (card reset, standby) or came back: the
 * Windows adapter stays; report the link down, and when the interface is
 * back open it and scan; Wireless Zero Configuration reconnects.
 */
static void axw_rebind_work(struct work_struct *work)
{
	struct axw_adapter *a = container_of(work, struct axw_adapter, rebind_work);
	int ret;

	if (READ_ONCE(a->dying))
		return;
	if (!a->up) {
		cancel_delayed_work_sync(&a->link_work);
		axw_set_link_down(a);
		skb_queue_purge(&a->backlog);
	}
	if (!a->dev) {
		pr_info("axw: wireless interface gone\n");
		return;
	}
	if (a->up)
		return;
	ret = axw_open(a);
	pr_info("axw: wireless interface back (%s): %d\n", a->dev ? a->dev->name : "?", ret);
	if (ret)
		return;
	/*
	 * Windows reconnects by itself after the media-disconnect (and after
	 * resume); connecting here too raced it: its request tore down the
	 * association in the middle of its own 4-way handshake. A fresh
	 * list is what it needs.
	 */
	axw_scan(a, NULL, 0);
}

int axw_bind(struct axw_adapter *a, void *pdev, unsigned int timeout_ms)
{
	struct net_device *dev;
	int ret;

	a->pdev = pdev;
	/* replays NETDEV_REGISTER for interfaces that already exist */
	rtnl_lock();
	list_for_each_entry(dev, &lkpi_netdev_list, dev_list)
		axw_netdev_notify(NULL, NETDEV_REGISTER, &(struct netdev_notifier_info){ .dev = dev });
	rtnl_unlock();
	if (!wait_for_completion_timeout(&a->bound, msecs_to_jiffies(timeout_ms))) {
		pr_info("axw: no wireless interface after %u ms\n", timeout_ms);
		return -ETIMEDOUT;
	}
	ret = axw_open(a);
	a->was_bound = true;
	pr_info("axw: bound to %s (%pM): %d\n", a->dev ? a->dev->name : "?",
		a->dev ? a->dev->dev_addr : (const u8 *)"\0\0\0\0\0\0", ret);
	if (!ret)
		axw_scan(a, NULL, 0);	/* have a list ready for the first query */
	return ret;
}

/* host tests (no PCI device): bind to the interface called @ifname */
int axw_bind_ifname(struct axw_adapter *a, const char *ifname, unsigned int timeout_ms)
{
	strscpy(a->match_name, ifname, sizeof(a->match_name));
	return axw_bind(a, NULL, timeout_ms);
}

void axw_suspend(struct axw_adapter *a)
{
	cancel_work_sync(&a->connect_work);
	axw_roam_end(a);
	axw_disconnect_now(a);
	cancel_delayed_work_sync(&a->link_work);
	axw_set_link_down(a);
}

void axw_unbind(struct axw_adapter *a)
{
	WRITE_ONCE(a->dying, true);
	cancel_work_sync(&a->rebind_work);
	cancel_work_sync(&a->connect_work);
	axw_disconnect(a);
	a->up = false;
	cancel_delayed_work_sync(&a->link_work);
	cancel_work_sync(&a->ev_work);
	tasklet_kill(&a->tx_tasklet);
	skb_queue_purge(&a->backlog);
	rtnl_lock();
	if (a->dev)
		dev_close(a->dev);
	rtnl_unlock();
}

void axw_destroy(struct axw_adapter *a)
{
	unsigned long flags;

	spin_lock_irqsave(&axw_adapters_lock, flags);
	list_del(&a->list);
	spin_unlock_irqrestore(&axw_adapters_lock, flags);
	lkpi_nl_close(a->ev_ep);
	lkpi_nl_close(a->req_ep);
	cancel_work_sync(&a->ev_work);
	skb_queue_purge(&a->events);
	skb_queue_purge(&a->replies);
	kfree(a->bss);
	kfree(a->req_ies);
	kfree(a->resp_ies);
	kfree(a);
}

static int __init axw_init(void)
{
	lkpi_netdev_set_ops(&axw_nd_ops);
	return register_netdevice_notifier(&axw_nb);
}

static void __exit axw_exit(void)
{
	unregister_netdevice_notifier(&axw_nb);
	lkpi_netdev_set_ops(NULL);
}

module_init(axw_init);
module_exit(axw_exit);

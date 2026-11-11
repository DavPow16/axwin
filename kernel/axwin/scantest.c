// SPDX-License-Identifier: GPL-2.0-only
/*
 * Test front end for the wireless stack, until the NDIS miniport exists.
 *
 * When a wireless net_device registers it is brought up, and a few scans
 * are run through nl80211, exactly as a user-space tool (iw) would do it:
 * NL80211_CMD_TRIGGER_SCAN, wait for NL80211_CMD_NEW_SCAN_RESULTS on the
 * "scan" multicast group, then dump NL80211_CMD_GET_SCAN. Results go to
 * the debug log (DebugView).
 */
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/netdevice.h>
#include <linux/rtnetlink.h>
#include <linux/workqueue.h>
#include <linux/completion.h>
#include <linux/skbuff.h>
#include <linux/ieee80211.h>
#include <net/netlink.h>
#include <net/genetlink.h>
#include <net/cfg80211.h>
#include <uapi/linux/nl80211.h>
#include <lkpi/genl.h>

/* tunables for the host test (lkpi/test/hwsim_main.c) */
int scantest_rounds = 3;
int scantest_pause_ms = 5000;
int scantest_finished;		/* set when the last round is done */
int scantest_last_nbss = -1;	/* BSS count of the last round */
#define SCANTEST_TIMEOUT_MS	15000

static struct {
	struct work_struct work;
	struct net_device *dev;		/* rtnl; set by the notifier */
	struct lkpi_nl_endpoint *ep;
	struct sk_buff_head rxq;
	struct completion rx_event;
	int family;
	u32 seq;
	bool stop;
} st;

/* endpoint callback: may run at DISPATCH_LEVEL, so just queue */
static void scantest_rx(void *ctx, struct sk_buff *skb)
{
	(void)ctx;
	skb_queue_tail(&st.rxq, skb);
	complete(&st.rx_event);
}

static struct sk_buff *scantest_msg(u8 cmd, int flags, struct nlmsghdr **nlhp)
{
	struct sk_buff *skb = nlmsg_new(NLMSG_DEFAULT_SIZE, GFP_KERNEL);
	struct genlmsghdr *g;
	struct nlmsghdr *nlh;

	if (!skb)
		return NULL;
	nlh = nlmsg_put(skb, lkpi_nl_portid(st.ep), ++st.seq, st.family,
			GENL_HDRLEN, NLM_F_REQUEST | flags);
	g = nlmsg_data(nlh);
	g->cmd = cmd;
	g->version = 0;
	g->reserved = 0;
	*nlhp = nlh;
	return skb;
}

/* nl80211 has no family header: attributes follow the genlmsghdr */
static int scantest_parse(const struct nlmsghdr *nlh, struct nlattr **a)
{
	return __nlmsg_parse(nlh, GENL_HDRLEN, a, NL80211_ATTR_MAX, NULL, NL_VALIDATE_LIBERAL, NULL);
}

static const char *scantest_ssid(const u8 *ies, int len, char *buf, size_t size)
{
	const struct element *ssid = cfg80211_find_elem(WLAN_EID_SSID, ies, len);
	size_t i, n;

	if (!ssid)
		return "?";
	n = min_t(size_t, ssid->datalen, size - 1);
	for (i = 0; i < n; i++)
		buf[i] = (ssid->data[i] >= 0x20 && ssid->data[i] < 0x7f) ? ssid->data[i] : '.';
	buf[n] = 0;
	return n ? buf : "(hidden)";
}

static void scantest_print_bss(struct nlattr *bss_attr)
{
	struct nlattr *b[NL80211_BSS_MAX + 1];
	char ssid[33];
	const u8 *ies = NULL;
	int ies_len = 0;
	u32 freq = 0;
	s32 mbm = 0;

	if (nla_parse_nested_deprecated(b, NL80211_BSS_MAX, bss_attr, NULL, NULL) ||
	    !b[NL80211_BSS_BSSID])
		return;
	if (b[NL80211_BSS_FREQUENCY])
		freq = nla_get_u32(b[NL80211_BSS_FREQUENCY]);
	if (b[NL80211_BSS_SIGNAL_MBM])
		mbm = (s32)nla_get_u32(b[NL80211_BSS_SIGNAL_MBM]);
	if (b[NL80211_BSS_INFORMATION_ELEMENTS]) {
		ies = nla_data(b[NL80211_BSS_INFORMATION_ELEMENTS]);
		ies_len = nla_len(b[NL80211_BSS_INFORMATION_ELEMENTS]);
	}
	pr_info("scantest:   %pM  %4u MHz  %3d dBm  %s\n", nla_data(b[NL80211_BSS_BSSID]),
		freq, mbm / 100, ies ? scantest_ssid(ies, ies_len, ssid, sizeof(ssid)) : "?");
}

/*
 * Handle everything queued. Returns 1 when @want_cmd arrived as a
 * multicast (or the dump with sequence @dump_seq finished), -errno on an
 * error ACK for @dump_seq/@req_seq, 0 otherwise.
 */
static int scantest_drain(u8 want_cmd, u32 req_seq, u32 dump_seq, int *nbss)
{
	struct sk_buff *skb;
	int ret = 0;

	while ((skb = skb_dequeue(&st.rxq))) {
		struct nlmsghdr *nlh;
		int rem = skb->len;

		for (nlh = nlmsg_hdr(skb); nlmsg_ok(nlh, rem); nlh = nlmsg_next(nlh, &rem)) {
			if (nlh->nlmsg_type == NLMSG_ERROR) {
				struct nlmsgerr *e = nlmsg_data(nlh);

				if (e->error && (nlh->nlmsg_seq == req_seq || nlh->nlmsg_seq == dump_seq)) {
					pr_info("scantest: request %u failed: %d\n", nlh->nlmsg_seq, e->error);
					ret = e->error;
				}
			} else if (nlh->nlmsg_type == NLMSG_DONE) {
				if (dump_seq && nlh->nlmsg_seq == dump_seq)
					ret = 1;
			} else if (nlh->nlmsg_type == st.family) {
				struct genlmsghdr *g = nlmsg_data(nlh);
				struct nlattr *a[NL80211_ATTR_MAX + 1];

				if (NETLINK_CB(skb).dst_group) {
					pr_info("scantest: event cmd %u\n", g->cmd);
					if (g->cmd == want_cmd)
						ret = 1;
					if (want_cmd == NL80211_CMD_NEW_SCAN_RESULTS &&
					    g->cmd == NL80211_CMD_SCAN_ABORTED)
						ret = -ECANCELED;
				} else if (g->cmd == NL80211_CMD_NEW_SCAN_RESULTS && nbss &&
					   !scantest_parse(nlh, a) &&
					   a[NL80211_ATTR_BSS]) {
					scantest_print_bss(a[NL80211_ATTR_BSS]);
					(*nbss)++;
				}
			}
		}
		kfree_skb(skb);
	}
	return ret;
}

static int scantest_wait(u8 want_cmd, u32 req_seq, u32 dump_seq, int *nbss)
{
	unsigned long deadline = jiffies + msecs_to_jiffies(SCANTEST_TIMEOUT_MS);
	int ret;

	for (;;) {
		ret = scantest_drain(want_cmd, req_seq, dump_seq, nbss);
		if (ret)
			return ret;
		if (time_after(jiffies, deadline) || READ_ONCE(st.stop))
			return -ETIMEDOUT;
		wait_for_completion_timeout(&st.rx_event, msecs_to_jiffies(500));
	}
}

static int scantest_scan(int ifindex)
{
	struct nlmsghdr *nlh;
	struct sk_buff *msg;
	u32 seq;
	int ret, nbss = 0;
	unsigned long t0 = jiffies;

	msg = scantest_msg(NL80211_CMD_TRIGGER_SCAN, NLM_F_ACK, &nlh);
	if (!msg)
		return -ENOMEM;
	nla_put_u32(msg, NL80211_ATTR_IFINDEX, ifindex);
	nlmsg_end(msg, nlh);
	seq = st.seq;
	ret = lkpi_nl_send(st.ep, msg);
	if (ret) {
		pr_info("scantest: TRIGGER_SCAN failed: %d\n", ret);
		scantest_drain(0, 0, 0, NULL);
		return ret;
	}
	ret = scantest_wait(NL80211_CMD_NEW_SCAN_RESULTS, seq, 0, NULL);
	if (ret < 0) {
		pr_info("scantest: scan did not complete: %d\n", ret);
		return ret;
	}
	pr_info("scantest: scan done in %u ms\n", jiffies_to_msecs(jiffies - t0));

	msg = scantest_msg(NL80211_CMD_GET_SCAN, NLM_F_DUMP, &nlh);
	if (!msg)
		return -ENOMEM;
	nla_put_u32(msg, NL80211_ATTR_IFINDEX, ifindex);
	nlmsg_end(msg, nlh);
	seq = st.seq;
	ret = lkpi_nl_send(st.ep, msg);
	if (ret)
		pr_info("scantest: GET_SCAN failed: %d\n", ret);
	ret = scantest_wait(0, 0, seq, &nbss);
	pr_info("scantest: %d BSS(s)\n", nbss);
	WRITE_ONCE(scantest_last_nbss, nbss);
	return ret < 0 ? ret : 0;
}

static void scantest_work(struct work_struct *work)
{
	struct net_device *dev;
	char name[IFNAMSIZ];
	int ifindex, grp, i, ret;

	(void)work;
	rtnl_lock();
	dev = st.dev;
	if (!dev) {
		rtnl_unlock();
		return;
	}
	ifindex = dev->ifindex;
	strscpy(name, dev->name, sizeof(name));
	pr_info("scantest: bringing up %s (ifindex %d, %pM)\n", dev->name, ifindex, dev->dev_addr);
	ret = dev_open(dev, NULL);
	rtnl_unlock();
	if (ret) {
		pr_info("scantest: dev_open failed: %d\n", ret);
		return;
	}

	st.family = lkpi_genl_family_id(NL80211_GENL_NAME);
	grp = lkpi_genl_mcast_group(NL80211_GENL_NAME, NL80211_MULTICAST_GROUP_SCAN);
	if (st.family < 0 || grp < 0) {
		pr_info("scantest: nl80211 not registered (%d, %d)\n", st.family, grp);
		return;
	}
	lkpi_nl_join(st.ep, grp);

	for (i = 0; i < scantest_rounds && !READ_ONCE(st.stop); i++) {
		pr_info("scantest: scan %d/%d\n", i + 1, scantest_rounds);
		scantest_scan(ifindex);
		if (i + 1 < scantest_rounds)
			msleep_interruptible(scantest_pause_ms);
	}
	pr_info("scantest: done; %s stays up\n", name);
	WRITE_ONCE(scantest_finished, 1);
}

/*
 * Exercise the netlink path once at load, before any radio exists: a
 * do request with a reply, a dump, and an unknown command.
 */
static int scantest_selfcheck(void)
{
	struct nlmsghdr *nlh;
	struct sk_buff *msg, *skb;
	bool got_features = false, got_done = false, got_err = false;
	u32 seq_feat, seq_dump, seq_bad;

	st.family = lkpi_genl_family_id(NL80211_GENL_NAME);
	if (st.family < 0)
		return st.family;

	msg = scantest_msg(NL80211_CMD_GET_PROTOCOL_FEATURES, 0, &nlh);
	if (!msg)
		return -ENOMEM;
	nlmsg_end(msg, nlh);
	seq_feat = st.seq;
	lkpi_nl_send(st.ep, msg);

	msg = scantest_msg(NL80211_CMD_GET_WIPHY, NLM_F_DUMP, &nlh);
	if (!msg)
		return -ENOMEM;
	nlmsg_end(msg, nlh);
	seq_dump = st.seq;
	lkpi_nl_send(st.ep, msg);

	msg = scantest_msg(250, 0, &nlh);
	if (!msg)
		return -ENOMEM;
	nlmsg_end(msg, nlh);
	seq_bad = st.seq;
	lkpi_nl_send(st.ep, msg);

	/* all replies were delivered synchronously */
	while ((skb = skb_dequeue(&st.rxq))) {
		struct nlmsghdr *h = nlmsg_hdr(skb);
		struct nlattr *a[NL80211_ATTR_MAX + 1];

		if (h->nlmsg_type == st.family && h->nlmsg_seq == seq_feat &&
		    !scantest_parse(h, a) &&
		    a[NL80211_ATTR_PROTOCOL_FEATURES])
			got_features = true;
		else if (h->nlmsg_type == NLMSG_DONE && h->nlmsg_seq == seq_dump)
			got_done = true;
		else if (h->nlmsg_type == NLMSG_ERROR && h->nlmsg_seq == seq_bad &&
			 ((struct nlmsgerr *)nlmsg_data(h))->error == -EOPNOTSUPP)
			got_err = true;
		kfree_skb(skb);
	}
	reinit_completion(&st.rx_event);
	pr_info("scantest: genetlink self-check %s (reply %d, dump %d, error %d)\n",
		got_features && got_done && got_err ? "OK" : "FAILED",
		got_features, got_done, got_err);
	return got_features && got_done && got_err ? 0 : -EIO;
}

static int scantest_netdev_event(struct notifier_block *nb, unsigned long event, void *ptr)
{
	struct net_device *dev = netdev_notifier_info_to_dev(ptr);

	(void)nb;
	if (!dev->ieee80211_ptr)
		return NOTIFY_DONE;
	switch (event) {
	case NETDEV_REGISTER:
		if (!st.dev) {
			st.dev = dev;
			schedule_work(&st.work);
		}
		break;
	case NETDEV_UNREGISTER:
		if (st.dev == dev)
			st.dev = NULL;
		break;
	}
	return NOTIFY_DONE;
}

static struct notifier_block scantest_nb = {
	.notifier_call = scantest_netdev_event,
};

static int __init scantest_init(void)
{
	INIT_WORK(&st.work, scantest_work);
	skb_queue_head_init(&st.rxq);
	init_completion(&st.rx_event);
	st.ep = lkpi_nl_open(scantest_rx, NULL);
	if (!st.ep)
		return -ENOMEM;
	scantest_selfcheck();	/* informational; never fails the load */
	return register_netdevice_notifier(&scantest_nb);
}

static void __exit scantest_exit(void)
{
	WRITE_ONCE(st.stop, true);
	complete(&st.rx_event);
	unregister_netdevice_notifier(&scantest_nb);
	cancel_work_sync(&st.work);
	lkpi_nl_close(st.ep);
	skb_queue_purge(&st.rxq);
}

module_init(scantest_init);
module_exit(scantest_exit);

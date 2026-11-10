// SPDX-License-Identifier: GPL-2.0-only
/*
 * Netlink and generic netlink without sockets (see lkpi/genl.h).
 *
 * Covers what net/netlink/{af_netlink,genetlink}.c provide to nl80211:
 * family registration, request dispatch with attribute validation
 * (lib/nlattr.c), do/dump/ACK handling, unicast replies and multicast
 * events. Requests come from in-kernel endpoints; replies and events go
 * to the endpoint callbacks.
 */
#include <linux/kernel.h>
#include <linux/slab.h>
#include <linux/mutex.h>
#include <linux/spinlock.h>
#include <linux/skbuff.h>
#include <linux/notifier.h>
#include <net/sock.h>
#include <net/netlink.h>
#include <net/genetlink.h>
#include <lkpi/genl.h>

/* ---- endpoints ---- */

struct lkpi_nl_endpoint {
	struct sock sk;			/* skb->sk for requests; sock_net() works */
	struct list_head list;
	lkpi_nl_rx_fn rx;
	void *ctx;
	u64 groups;			/* bit n: multicast group n (1..63) */
};

/* the kernel's own socket (portid 0): net->genl_sock */
struct sock lkpi_genl_kernel_sock = { .sk_net = &init_net, .sk_protocol = 16 /* NETLINK_GENERIC */ };

static DEFINE_SPINLOCK(ep_lock);	/* endpoints list and delivery */
static LIST_HEAD(endpoints);
static u32 next_portid = 1;
static struct notifier_block *netlink_chain;	/* NETLINK_URELEASE (ep_lock) */

static struct lkpi_nl_endpoint *ep_find(u32 portid)
{
	struct lkpi_nl_endpoint *ep;

	list_for_each_entry(ep, &endpoints, list)
		if (ep->sk.sk_portid == portid)
			return ep;
	return NULL;
}

struct lkpi_nl_endpoint *lkpi_nl_open(lkpi_nl_rx_fn rx, void *ctx)
{
	struct lkpi_nl_endpoint *ep = kzalloc(sizeof(*ep), GFP_KERNEL);

	if (!ep)
		return NULL;
	ep->sk.sk_net = &init_net;
	ep->sk.sk_protocol = 16;
	ep->rx = rx;
	ep->ctx = ctx;
	spin_lock_bh(&ep_lock);
	ep->sk.sk_portid = next_portid++;
	list_add_tail(&ep->list, &endpoints);
	spin_unlock_bh(&ep_lock);
	return ep;
}

void lkpi_nl_close(struct lkpi_nl_endpoint *ep)
{
	struct netlink_notify n = { .net = &init_net, .portid = ep->sk.sk_portid, .protocol = 16 };
	struct notifier_block *nb;

	spin_lock_bh(&ep_lock);
	list_del(&ep->list);
	spin_unlock_bh(&ep_lock);
	/* nl80211 drops state owned by this port (scans, connections, ...) */
	for (nb = netlink_chain; nb; nb = nb->next)
		nb->notifier_call(nb, NETLINK_URELEASE, &n);
	kfree(ep);
}

u32 lkpi_nl_portid(const struct lkpi_nl_endpoint *ep)
{
	return ep->sk.sk_portid;
}

int netlink_register_notifier(struct notifier_block *nb)
{
	spin_lock_bh(&ep_lock);
	nb->next = netlink_chain;
	netlink_chain = nb;
	spin_unlock_bh(&ep_lock);
	return 0;
}

int netlink_unregister_notifier(struct notifier_block *nb)
{
	struct notifier_block **p;

	spin_lock_bh(&ep_lock);
	for (p = &netlink_chain; *p; p = &(*p)->next) {
		if (*p == nb) {
			*p = nb->next;
			break;
		}
	}
	spin_unlock_bh(&ep_lock);
	return 0;
}

int lkpi_nl_join(struct lkpi_nl_endpoint *ep, unsigned int group)
{
	if (group == 0 || group > 63)
		return -EINVAL;
	spin_lock_bh(&ep_lock);
	ep->groups |= 1ULL << group;
	spin_unlock_bh(&ep_lock);
	return 0;
}

void lkpi_nl_leave(struct lkpi_nl_endpoint *ep, unsigned int group)
{
	if (group == 0 || group > 63)
		return;
	spin_lock_bh(&ep_lock);
	ep->groups &= ~(1ULL << group);
	spin_unlock_bh(&ep_lock);
}

/* ---- af_netlink ---- */

struct nlmsghdr *__nlmsg_put(struct sk_buff *skb, u32 portid, u32 seq, int type, int len, int flags)
{
	struct nlmsghdr *nlh;
	int size = nlmsg_msg_size(len);

	nlh = skb_put(skb, NLMSG_ALIGN(size));
	nlh->nlmsg_type = type;
	nlh->nlmsg_len = size;
	nlh->nlmsg_flags = flags;
	nlh->nlmsg_pid = portid;
	nlh->nlmsg_seq = seq;
	if (NLMSG_ALIGN(size) - size)
		memset((char *)nlmsg_data(nlh) + len, 0, NLMSG_ALIGN(size) - size);
	return nlh;
}

int netlink_unicast(struct sock *ssk, struct sk_buff *skb, u32 portid, int nonblock)
{
	struct lkpi_nl_endpoint *ep;
	int len = skb->len;

	(void)ssk; (void)nonblock;
	spin_lock_bh(&ep_lock);
	ep = ep_find(portid);
	if (!ep) {
		spin_unlock_bh(&ep_lock);
		kfree_skb(skb);
		return -ECONNREFUSED;
	}
	NETLINK_CB(skb).dst_group = 0;
	ep->rx(ep->ctx, skb);
	spin_unlock_bh(&ep_lock);
	return len;
}

int netlink_broadcast_filtered(struct sock *ssk, struct sk_buff *skb, u32 portid, u32 group,
			       gfp_t allocation, netlink_filter_fn filter, void *filter_data)
{
	struct lkpi_nl_endpoint *ep;
	bool delivered = false;

	(void)allocation;
	if (group == 0 || group > 63) {
		consume_skb(skb);
		return -ESRCH;
	}
	spin_lock_bh(&ep_lock);
	list_for_each_entry(ep, &endpoints, list) {
		struct sk_buff *c;

		if (!(ep->groups & (1ULL << group)) || ep->sk.sk_portid == portid)
			continue;
		if (filter && filter(&ep->sk, skb, filter_data))
			continue;
		c = skb_clone(skb, GFP_ATOMIC);
		if (!c)
			continue;
		NETLINK_CB(c).dst_group = group;
		NETLINK_CB(c).portid = NETLINK_CB(skb).portid;
		ep->rx(ep->ctx, c);
		delivered = true;
	}
	spin_unlock_bh(&ep_lock);
	(void)ssk;
	consume_skb(skb);
	return delivered ? 0 : -ESRCH;
}

int netlink_broadcast(struct sock *ssk, struct sk_buff *skb, u32 portid, u32 group, gfp_t allocation)
{
	return netlink_broadcast_filtered(ssk, skb, portid, group, allocation, NULL, NULL);
}

int netlink_has_listeners(struct sock *sk, unsigned int group)
{
	struct lkpi_nl_endpoint *ep;
	int ret = 0;

	(void)sk;
	if (group == 0 || group > 63)
		return 0;
	spin_lock_bh(&ep_lock);
	list_for_each_entry(ep, &endpoints, list)
		if (ep->groups & (1ULL << group))
			ret = 1;
	spin_unlock_bh(&ep_lock);
	return ret;
}

int netlink_set_err(struct sock *ssk, u32 portid, u32 group, int code)
{
	(void)ssk; (void)portid; (void)group; (void)code;
	return 0;
}

bool netlink_strict_get_check(struct sk_buff *skb)
{
	(void)skb;
	return true;
}

void do_trace_netlink_extack(const char *msg)
{
	if (msg)
		pr_info("netlink: %s\n", msg);
}

/* ---- generic netlink families ---- */

static DEFINE_MUTEX(genl_mutex);	/* genl_lock(); serializes !parallel_ops families */
static DEFINE_MUTEX(families_lock);
static LIST_HEAD(families);
struct lkpi_genl_fam {
	struct list_head list;
	struct genl_family *family;
};
static int next_family_id = GENL_MIN_ID + 1;	/* GENL_ID_CTRL is not provided */
static unsigned int next_mcgrp = 1;

void genl_lock(void)
{
	mutex_lock(&genl_mutex);
}

void genl_unlock(void)
{
	mutex_unlock(&genl_mutex);
}

int genl_register_family(struct genl_family *family)
{
	struct lkpi_genl_fam *f;

	if (family->n_mcgrps && next_mcgrp + family->n_mcgrps > 64)
		return -ENOSPC;
	f = kzalloc(sizeof(*f), GFP_KERNEL);
	if (!f)
		return -ENOMEM;
	mutex_lock(&families_lock);
	family->id = next_family_id++;
	family->mcgrp_offset = family->n_mcgrps ? next_mcgrp : 0;
	next_mcgrp += family->n_mcgrps;
	f->family = family;
	list_add_tail(&f->list, &families);
	mutex_unlock(&families_lock);
	pr_info("genetlink: family %s id %d, %u multicast group(s) from %u\n",
		family->name, family->id, family->n_mcgrps, family->mcgrp_offset);
	return 0;
}

int genl_unregister_family(const struct genl_family *family)
{
	struct lkpi_genl_fam *f;

	mutex_lock(&families_lock);
	list_for_each_entry(f, &families, list) {
		if (f->family == family) {
			list_del(&f->list);
			kfree(f);
			mutex_unlock(&families_lock);
			return 0;
		}
	}
	mutex_unlock(&families_lock);
	return -ENOENT;
}

static struct genl_family *genl_family_find(int id, const char *name)
{
	struct lkpi_genl_fam *f;
	struct genl_family *ret = NULL;

	mutex_lock(&families_lock);
	list_for_each_entry(f, &families, list) {
		if ((name && !strcmp(f->family->name, name)) || (!name && f->family->id == id)) {
			ret = f->family;
			break;
		}
	}
	mutex_unlock(&families_lock);
	return ret;
}

int lkpi_genl_family_id(const char *name)
{
	struct genl_family *f = genl_family_find(0, name);

	return f ? f->id : -ENOENT;
}

int lkpi_genl_mcast_group(const char *name, const char *group)
{
	struct genl_family *f = genl_family_find(0, name);
	int i;

	if (!f)
		return -ENOENT;
	for (i = 0; i < f->n_mcgrps; i++)
		if (!strcmp(f->mcgrps[i].name, group))
			return f->mcgrp_offset + i;
	return -ENOENT;
}

void *genlmsg_put(struct sk_buff *skb, u32 portid, u32 seq,
		  const struct genl_family *family, int flags, u8 cmd)
{
	struct nlmsghdr *nlh;
	struct genlmsghdr *hdr;

	nlh = nlmsg_put(skb, portid, seq, family->id, GENL_HDRLEN + family->hdrsize, flags);
	if (!nlh)
		return NULL;
	hdr = nlmsg_data(nlh);
	hdr->cmd = cmd;
	hdr->version = family->version;
	hdr->reserved = 0;
	return (char *)hdr + GENL_HDRLEN;
}

int genlmsg_multicast_allns(const struct genl_family *family, struct sk_buff *skb,
			    u32 portid, unsigned int group)
{
	if (WARN_ON_ONCE(group >= family->n_mcgrps)) {
		kfree_skb(skb);
		return -EINVAL;
	}
	return netlink_broadcast(&lkpi_genl_kernel_sock, skb, portid,
				 family->mcgrp_offset + group, GFP_ATOMIC);
}

void genl_notify(const struct genl_family *family, struct sk_buff *skb,
		 struct genl_info *info, u32 group, gfp_t flags)
{
	(void)info;
	if (WARN_ON_ONCE(group >= family->n_mcgrps)) {
		kfree_skb(skb);
		return;
	}
	netlink_broadcast(&lkpi_genl_kernel_sock, skb, 0, family->mcgrp_offset + group, flags);
}

/* find @cmd and flatten it into split-op form, as genl_get_cmd() does */
static int genl_get_op(const struct genl_family *family, u8 cmd, bool dump,
		       struct genl_split_ops *op)
{
	int i;

	memset(op, 0, sizeof(*op));
	for (i = 0; i < family->n_split_ops; i++) {
		const struct genl_split_ops *s = &family->split_ops[i];

		if (s->cmd == cmd && !!(s->flags & GENL_CMD_CAP_DUMP) == dump) {
			*op = *s;
			return 0;
		}
	}
	for (i = 0; i < family->n_ops; i++) {
		const struct genl_ops *o = &family->ops[i];

		if (o->cmd != cmd)
			continue;
		if (dump) {
			op->start = o->start;
			op->dumpit = o->dumpit;
			op->done = o->done;
		} else {
			op->doit = o->doit;
		}
		op->policy = o->policy;
		op->maxattr = o->maxattr;
		op->cmd = cmd;
		op->internal_flags = o->internal_flags;
		op->flags = o->flags;
		op->validate = o->validate;
		goto found;
	}
	for (i = 0; i < family->n_small_ops; i++) {
		const struct genl_small_ops *o = &family->small_ops[i];

		if (o->cmd != cmd)
			continue;
		if (dump)
			op->dumpit = o->dumpit;
		else
			op->doit = o->doit;
		op->cmd = cmd;
		op->internal_flags = o->internal_flags;
		op->flags = o->flags;
		op->validate = o->validate;
		goto found;
	}
	return -EOPNOTSUPP;
found:
	if (!op->policy) {
		op->policy = family->policy;
		op->maxattr = family->maxattr;
	}
	if (!dump) {
		op->pre_doit = family->pre_doit;
		op->post_doit = family->post_doit;
	}
	/* commands defined before strict validation existed stay liberal */
	if (cmd < family->resv_start_op)
		op->validate |= GENL_DONT_VALIDATE_STRICT | GENL_DONT_VALIDATE_DUMP_STRICT;
	if (dump ? !op->dumpit : !op->doit)
		return -EOPNOTSUPP;
	return 0;
}

static void nl_send_simple(struct lkpi_nl_endpoint *ep, const struct nlmsghdr *req, int type,
			   const void *payload, size_t plen, int flags)
{
	struct sk_buff *skb = nlmsg_new(plen, GFP_KERNEL);
	struct nlmsghdr *nlh;

	if (!skb)
		return;
	nlh = nlmsg_put(skb, ep->sk.sk_portid, req->nlmsg_seq, type, plen, flags);
	if (!nlh) {
		kfree_skb(skb);
		return;
	}
	memcpy(nlmsg_data(nlh), payload, plen);
	netlink_unicast(&lkpi_genl_kernel_sock, skb, ep->sk.sk_portid, MSG_DONTWAIT);
}

static void nl_ack(struct lkpi_nl_endpoint *ep, const struct nlmsghdr *req, int err)
{
	struct nlmsgerr e = { .error = err, .msg = *req };

	/* like NETLINK_CAP_ACK: the request header only, no payload echo */
	nl_send_simple(ep, req, NLMSG_ERROR, &e, sizeof(e), err ? 0 : NLM_F_CAPPED);
}

static int genl_dump(struct lkpi_nl_endpoint *ep, const struct genl_family *family,
		     struct sk_buff *req, const struct nlmsghdr *nlh,
		     struct genl_dumpit_info *di, struct netlink_ext_ack *extack)
{
	struct netlink_callback cb = {
		.skb = req, .nlh = nlh, .dump = di->op.dumpit, .done = di->op.done,
		.data = di, .extack = extack, .family = 16, .strict_check = true,
	};
	int ret = 0, parts = 0;

	if (di->op.start) {
		if (!family->parallel_ops)
			genl_lock();
		ret = di->op.start(&cb);
		if (!family->parallel_ops)
			genl_unlock();
	}
	while (!ret) {
		struct sk_buff *out = alloc_skb(max_t(u32, NLMSG_GOODSIZE, cb.min_dump_alloc), GFP_KERNEL);
		int len;

		if (!out) {
			ret = -ENOMEM;
			break;
		}
		NETLINK_CB(out).portid = ep->sk.sk_portid;
		if (!family->parallel_ops)
			genl_lock();
		len = di->op.dumpit(out, &cb);
		if (!family->parallel_ops)
			genl_unlock();
		if (len < 0) {
			kfree_skb(out);
			ret = len;
			break;
		}
		if (out->len)
			netlink_unicast(&lkpi_genl_kernel_sock, out, ep->sk.sk_portid, MSG_DONTWAIT);
		else
			kfree_skb(out);
		if (len == 0)
			break;
		if (WARN_ON_ONCE(++parts > 100000)) {
			ret = -ELOOP;
			break;
		}
	}
	nl_send_simple(ep, nlh, NLMSG_DONE, &ret, sizeof(ret), NLM_F_MULTI);
	if (cb.done)
		cb.done(&cb);
	return ret;
}

int lkpi_nl_send(struct lkpi_nl_endpoint *ep, struct sk_buff *skb)
{
	struct netlink_ext_ack extack = {};
	const struct genl_family *family;
	struct genl_dumpit_info *di = NULL;
	struct nlattr **attrs = NULL;
	struct genl_split_ops op;
	struct genlmsghdr *ghdr;
	struct genl_info info;
	struct nlmsghdr *nlh;
	int err, hdrlen;
	bool dump;

	might_sleep();
	if (skb->len < NLMSG_HDRLEN) {
		kfree_skb(skb);
		return -EINVAL;
	}
	nlh = nlmsg_hdr(skb);
	if (nlh->nlmsg_len < NLMSG_HDRLEN || nlh->nlmsg_len > skb->len) {
		kfree_skb(skb);
		return -EINVAL;
	}
	skb->sk = &ep->sk;
	NETLINK_CB(skb).portid = ep->sk.sk_portid;
	NETLINK_CB(skb).sk = &ep->sk;

	family = genl_family_find(nlh->nlmsg_type, NULL);
	if (!family) {
		err = -ENOENT;
		goto ack;
	}
	hdrlen = GENL_HDRLEN + family->hdrsize;
	if (nlh->nlmsg_len < nlmsg_msg_size(hdrlen)) {
		err = -EINVAL;
		goto ack;
	}
	ghdr = nlmsg_data(nlh);
	dump = (nlh->nlmsg_flags & NLM_F_DUMP) == NLM_F_DUMP;
	err = genl_get_op(family, ghdr->cmd, dump, &op);
	if (err)
		goto ack;

	if (op.maxattr && !(dump && (op.validate & GENL_DONT_VALIDATE_DUMP))) {
		unsigned int validate = NL_VALIDATE_STRICT;

		if (op.validate & (dump ? GENL_DONT_VALIDATE_DUMP_STRICT : GENL_DONT_VALIDATE_STRICT))
			validate = NL_VALIDATE_LIBERAL;
		attrs = kcalloc(op.maxattr + 1, sizeof(*attrs), GFP_KERNEL);
		if (!attrs) {
			err = -ENOMEM;
			goto ack;
		}
		err = __nlmsg_parse(nlh, hdrlen, attrs, op.maxattr, op.policy, validate, &extack);
		if (err)
			goto ack;
	}

	if (dump) {
		di = kzalloc(sizeof(*di), GFP_KERNEL);
		if (!di) {
			err = -ENOMEM;
			goto ack;
		}
		di->op = op;
		di->info.family = family;
		di->info.snd_seq = nlh->nlmsg_seq;
		di->info.snd_portid = ep->sk.sk_portid;
		di->info.nlhdr = nlh;
		di->info.genlhdr = ghdr;
		di->info.attrs = attrs;
		di->info.extack = &extack;
		genl_info_net_set(&di->info, &init_net);
		err = genl_dump(ep, family, skb, nlh, di, &extack);
		kfree(di);
		goto out;
	}

	memset(&info, 0, sizeof(info));
	info.snd_seq = nlh->nlmsg_seq;
	info.snd_portid = ep->sk.sk_portid;
	info.family = family;
	info.nlhdr = nlh;
	info.genlhdr = ghdr;
	info.attrs = attrs;
	info.extack = &extack;
	genl_info_net_set(&info, &init_net);

	if (!family->parallel_ops)
		genl_lock();
	if (op.pre_doit)
		err = op.pre_doit(&op, skb, &info);
	if (!err) {
		err = op.doit(skb, &info);
		if (op.post_doit)
			op.post_doit(&op, skb, &info);
	}
	if (!family->parallel_ops)
		genl_unlock();
ack:
	if (err && extack._msg)
		pr_info("netlink: cmd %u: %s (%d)\n",
			nlh->nlmsg_len >= NLMSG_HDRLEN + GENL_HDRLEN ? ((struct genlmsghdr *)nlmsg_data(nlh))->cmd : 0,
			extack._msg, err);
	if (err || (nlh->nlmsg_flags & NLM_F_ACK))
		nl_ack(ep, nlh, err);
out:
	kfree(attrs);
	skb->sk = NULL;
	consume_skb(skb);
	return err;
}

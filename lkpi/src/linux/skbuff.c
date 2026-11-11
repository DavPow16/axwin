/*
 * sk_buff implementation (subset of net/core/skbuff.c semantics).
 *
 * Data buffers come from kmalloc (lkpi_head_alloc != NULL) or from a
 * page fragment handed to build_skb(). skb_shared_info sits at ->end.
 * Clones share the data buffer via shinfo->dataref.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <linux/kernel.h>
#include <linux/skbuff.h>
#include <linux/scatterlist.h>
#include <linux/slab.h>
#include <linux/errno.h>
#include <net/checksum.h>
#include <net/ip6_checksum.h>
#include <net/tso.h>

#define SHINFO_SIZE SKB_DATA_ALIGN(sizeof(struct skb_shared_info))

static void lkpi_skb_init_data(struct sk_buff *skb, u8 *data, unsigned int size)
{
	struct skb_shared_info *sh;

	skb->head = data;
	skb->data = data;
	skb_reset_tail_pointer(skb);
	skb->end = data + size;
	skb->mac_header = (u16)~0U;
	skb->transport_header = (u16)~0U;
	skb->network_header = 0;
	sh = skb_shinfo(skb);
	memset(sh, 0, offsetof(struct skb_shared_info, dataref));
	atomic_set(&sh->dataref, 1);
}

struct sk_buff *__alloc_skb(unsigned int size, gfp_t gfp, int flags, int node)
{
	struct sk_buff *skb;
	u8 *data;

	(void)flags; (void)node;
	skb = kzalloc(sizeof(*skb), gfp & ~__GFP_ZERO);
	if (!skb)
		return NULL;
	size = SKB_DATA_ALIGN(size);
	data = kmalloc(size + SHINFO_SIZE, gfp & ~__GFP_ZERO);
	if (!data) {
		kfree(skb);
		return NULL;
	}
	skb->lkpi_head_alloc = data;
	refcount_set(&skb->users, 1);
	skb->truesize = size + sizeof(*skb) + SHINFO_SIZE;
	lkpi_skb_init_data(skb, data, size);
	return skb;
}

struct sk_buff *__dev_alloc_skb(unsigned int length, gfp_t gfp)
{
	struct sk_buff *skb = __alloc_skb(length + NET_SKB_PAD, gfp, 0, -1);

	if (skb)
		skb_reserve(skb, NET_SKB_PAD);
	return skb;
}

struct sk_buff *__netdev_alloc_skb(struct net_device *dev, unsigned int length, gfp_t gfp)
{
	struct sk_buff *skb = __dev_alloc_skb(length, gfp);

	if (skb)
		skb->dev = dev;
	return skb;
}

struct sk_buff *build_skb(void *data, unsigned int frag_size)
{
	struct sk_buff *skb = kzalloc(sizeof(*skb), GFP_ATOMIC);
	unsigned int size = frag_size - SHINFO_SIZE;

	if (!skb)
		return NULL;
	refcount_set(&skb->users, 1);
	skb->head_frag = 1;
	skb->truesize = frag_size + sizeof(*skb);
	lkpi_skb_init_data(skb, data, size);
	return skb;
}

static void lkpi_skb_free_head(struct sk_buff *skb)
{
	if (skb->lkpi_head_alloc)
		kfree(skb->lkpi_head_alloc);
	else if (skb->head_frag)
		put_page(virt_to_page(skb->head));
}

/* drop this skb's reference on its data buffer */
static void lkpi_skb_release_data(struct sk_buff *skb)
{
	struct skb_shared_info *sh = skb_shinfo(skb);
	int i;

	/* dataref counts the skbs sharing this buffer (1 + clones) */
	if (!atomic_dec_and_test(&sh->dataref))
		return;
	for (i = 0; i < sh->nr_frags; i++)
		put_page(sh->frags[i].page);
	if (sh->frag_list)
		kfree_skb_list(sh->frag_list);
	lkpi_skb_free_head(skb);
}

static void lkpi_skb_release(struct sk_buff *skb)
{
	if (skb->destructor)
		skb->destructor(skb);
	if (skb->head)
		lkpi_skb_release_data(skb);
	kfree(skb);
}

void kfree_skb(struct sk_buff *skb)
{
	if (!skb || !skb_unref(skb))
		return;
	lkpi_skb_release(skb);
}

void consume_skb(struct sk_buff *skb)
{
	kfree_skb(skb);
}

void kfree_skb_list(struct sk_buff *segs)
{
	while (segs) {
		struct sk_buff *next = segs->next;

		kfree_skb(segs);
		segs = next;
	}
}

void skb_tx_error(struct sk_buff *skb)
{
	(void)skb;
}

static void lkpi_copy_header(struct sk_buff *n, const struct sk_buff *old)
{
	long off = n->data - old->data;

	n->tstamp = old->tstamp;
	n->dev = old->dev;
	memcpy(n->cb, old->cb, sizeof(old->cb));
	n->mac_len = old->mac_len;
	n->hdr_len = old->hdr_len;
	n->queue_mapping = old->queue_mapping;
	n->pkt_type = old->pkt_type;
	n->ip_summed = old->ip_summed;
	n->csum = old->csum;
	n->priority = old->priority;
	n->skb_iif = old->skb_iif;
	n->hash = old->hash;
	n->vlan_proto = old->vlan_proto;
	n->vlan_tci = old->vlan_tci;
	n->mark = old->mark;
	n->protocol = old->protocol;
	n->wifi_acked_valid = old->wifi_acked_valid;
	n->wifi_acked = old->wifi_acked;
	n->no_fcs = old->no_fcs;
	n->encapsulation = old->encapsulation;
	n->transport_header = old->transport_header;
	n->network_header = old->network_header;
	n->mac_header = old->mac_header;
	n->inner_transport_header = old->inner_transport_header;
	n->inner_network_header = old->inner_network_header;
	n->inner_mac_header = old->inner_mac_header;
	if (off) {
		/* header offsets are relative to head; keep them pointing at
		 * the same bytes in the new layout */
		long hdiff = (n->data - n->head) - (old->data - old->head);

		if (n->transport_header != (u16)~0U)
			n->transport_header += hdiff;
		n->network_header += hdiff;
		if (n->mac_header != (u16)~0U)
			n->mac_header += hdiff;
		if (n->ip_summed == CHECKSUM_PARTIAL)
			n->csum_start += hdiff;
	}
	skb_shinfo(n)->gso_size = skb_shinfo(old)->gso_size;
	skb_shinfo(n)->gso_segs = skb_shinfo(old)->gso_segs;
	skb_shinfo(n)->gso_type = skb_shinfo(old)->gso_type;
	skb_shinfo(n)->tx_flags = skb_shinfo(old)->tx_flags;
}

struct sk_buff *skb_clone(struct sk_buff *skb, gfp_t gfp)
{
	struct sk_buff *n = kmalloc(sizeof(*n), gfp & ~__GFP_ZERO);

	if (!n)
		return NULL;
	memcpy(n, skb, sizeof(*n));
	n->next = n->prev = NULL;
	n->sk = NULL;
	n->destructor = NULL;
	refcount_set(&n->users, 1);
	skb->cloned = 1;
	atomic_inc(&skb_shinfo(skb)->dataref);
	n->cloned = 1;
	return n;
}

int pskb_expand_head(struct sk_buff *skb, int nhead, int ntail, gfp_t gfp)
{
	struct skb_shared_info *osh = skb_shinfo(skb), *nsh;
	unsigned int size = SKB_DATA_ALIGN((skb->end - skb->head) + nhead + ntail);
	/* offsets, not pointer differences between two allocations (UB) */
	size_t doff = skb->data - skb->head, toff = skb->tail - skb->head;
	u8 *data;
	int i;

	if (WARN_ON(nhead < 0) || WARN_ON(skb_shared(skb)))
		return -EINVAL;
	data = kmalloc(size + SHINFO_SIZE, gfp & ~__GFP_ZERO);
	if (!data)
		return -ENOMEM;
	/* copy headroom + linear data */
	memcpy(data + nhead, skb->head, skb_tail_pointer(skb) - skb->head);
	nsh = (struct skb_shared_info *)(data + size);
	memcpy(nsh, osh, offsetof(struct skb_shared_info, frags[osh->nr_frags]));
	atomic_set(&nsh->dataref, 1);

	if (skb_cloned(skb)) {
		/* the old buffer stays alive for the other sharers */
		for (i = 0; i < osh->nr_frags; i++)
			get_page(osh->frags[i].page);
		if (osh->frag_list) {
			struct sk_buff *f;

			skb_walk_frags(skb, f)
				skb_get(f);
		}
		lkpi_skb_release_data(skb);
	} else {
		lkpi_skb_free_head(skb);
	}
	skb->head = data;
	skb->head_frag = 0;
	skb->lkpi_head_alloc = data;
	skb->data = data + nhead + doff;
	skb->tail = data + nhead + toff;
	skb->end = data + size;
	if (skb->transport_header != (u16)~0U)
		skb->transport_header += nhead;
	skb->network_header += nhead;
	if (skb->mac_header != (u16)~0U)
		skb->mac_header += nhead;
	if (skb->ip_summed == CHECKSUM_PARTIAL)
		skb->csum_start += nhead;
	skb->inner_transport_header += nhead;
	skb->inner_network_header += nhead;
	skb->inner_mac_header += nhead;
	skb->cloned = 0;
	skb->nohdr = 0;
	return 0;
}

void *skb_put(struct sk_buff *skb, unsigned int len)
{
	void *tmp = skb_tail_pointer(skb);

	if (WARN_ON(skb_is_nonlinear(skb)))
		return tmp;
	skb->tail += len;
	skb->len += len;
	if (unlikely(skb->tail > skb->end))
		lkpi_bug(__FILE__, __LINE__);	/* skb_over_panic */
	return tmp;
}

void *skb_push(struct sk_buff *skb, unsigned int len)
{
	skb->data -= len;
	skb->len += len;
	if (unlikely(skb->data < skb->head))
		lkpi_bug(__FILE__, __LINE__);	/* skb_under_panic */
	return skb->data;
}

void *skb_pull(struct sk_buff *skb, unsigned int len)
{
	if (unlikely(len > skb->len))
		return NULL;
	skb->len -= len;
	if (unlikely(skb->len < skb->data_len)) {
		skb->len += len;
		return NULL;
	}
	return skb->data += len;
}

int skb_copy_bits(const struct sk_buff *skb, int offset, void *to, int len)
{
	int start = skb_headlen(skb), i, copy;
	struct sk_buff *frag_iter;

	if (offset > (int)skb->len - len)
		return -EFAULT;
	copy = start - offset;
	if (copy > 0) {
		if (copy > len)
			copy = len;
		memcpy(to, skb->data + offset, copy);
		if ((len -= copy) == 0)
			return 0;
		offset += copy;
		to = (u8 *)to + copy;
	}
	for (i = 0; i < skb_shinfo(skb)->nr_frags; i++) {
		const skb_frag_t *f = &skb_shinfo(skb)->frags[i];
		int end = start + skb_frag_size(f);

		if ((copy = end - offset) > 0) {
			if (copy > len)
				copy = len;
			memcpy(to, (u8 *)skb_frag_address(f) + offset - start, copy);
			if ((len -= copy) == 0)
				return 0;
			offset += copy;
			to = (u8 *)to + copy;
		}
		start = end;
	}
	skb_walk_frags(skb, frag_iter) {
		int end = start + frag_iter->len;

		if ((copy = end - offset) > 0) {
			if (copy > len)
				copy = len;
			if (skb_copy_bits(frag_iter, offset - start, to, copy))
				return -EFAULT;
			if ((len -= copy) == 0)
				return 0;
			offset += copy;
			to = (u8 *)to + copy;
		}
		start = end;
	}
	return len ? -EFAULT : 0;
}

int skb_store_bits(struct sk_buff *skb, int offset, const void *from, int len)
{
	int start = skb_headlen(skb), i, copy;
	struct sk_buff *frag_iter;

	if (offset > (int)skb->len - len)
		return -EFAULT;
	if ((copy = start - offset) > 0) {
		if (copy > len)
			copy = len;
		memcpy(skb->data + offset, from, copy);
		if ((len -= copy) == 0)
			return 0;
		offset += copy;
		from = (const u8 *)from + copy;
	}
	for (i = 0; i < skb_shinfo(skb)->nr_frags; i++) {
		skb_frag_t *f = &skb_shinfo(skb)->frags[i];
		int end = start + skb_frag_size(f);

		if ((copy = end - offset) > 0) {
			if (copy > len)
				copy = len;
			memcpy((u8 *)skb_frag_address(f) + offset - start, from, copy);
			if ((len -= copy) == 0)
				return 0;
			offset += copy;
			from = (const u8 *)from + copy;
		}
		start = end;
	}
	skb_walk_frags(skb, frag_iter) {
		int end = start + frag_iter->len;

		if ((copy = end - offset) > 0) {
			if (copy > len)
				copy = len;
			if (skb_store_bits(frag_iter, offset - start, from, copy))
				return -EFAULT;
			if ((len -= copy) == 0)
				return 0;
			offset += copy;
			from = (const u8 *)from + copy;
		}
		start = end;
	}
	return len ? -EFAULT : 0;
}

void *skb_header_pointer(const struct sk_buff *skb, int offset, int len, void *buffer)
{
	if (likely(offset >= 0 && len <= (int)skb_headlen(skb) - offset))
		return skb->data + offset;
	if (skb_copy_bits(skb, offset, buffer, len) < 0)
		return NULL;
	return buffer;
}

/* move delta bytes from the paged part into the linear area */
void *__pskb_pull_tail(struct sk_buff *skb, int delta)
{
	struct skb_shared_info *sh;
	int i, k, eat = (skb->tail + delta) - skb->end;

	if (eat > 0 || skb_cloned(skb)) {
		if (pskb_expand_head(skb, 0, eat > 0 ? eat + 128 : 0, GFP_ATOMIC))
			return NULL;
	}
	if (skb_copy_bits(skb, skb_headlen(skb), skb_tail_pointer(skb), delta))
		return NULL;

	sh = skb_shinfo(skb);
	eat = delta;
	for (i = 0; i < sh->nr_frags; i++) {
		int size = skb_frag_size(&sh->frags[i]);

		if (size > eat)
			break;
		eat -= size;
	}
	if (eat && i == sh->nr_frags && sh->frag_list) {
		/* pulling from the frag list is not supported (not used by wifi) */
		WARN_ON_ONCE(1);
		return NULL;
	}
	eat = delta;
	k = 0;
	for (i = 0; i < sh->nr_frags; i++) {
		int size = skb_frag_size(&sh->frags[i]);

		if (size <= eat) {
			put_page(sh->frags[i].page);
			eat -= size;
		} else {
			sh->frags[k] = sh->frags[i];
			if (eat) {
				skb_frag_off_add(&sh->frags[k], eat);
				skb_frag_size_sub(&sh->frags[k], eat);
				eat = 0;
			}
			k++;
		}
	}
	sh->nr_frags = k;
	skb->tail += delta;
	skb->data_len -= delta;
	return skb_tail_pointer(skb);
}

int skb_linearize(struct sk_buff *skb)
{
	if (!skb_is_nonlinear(skb))
		return 0;
	return __pskb_pull_tail(skb, skb->data_len) ? 0 : -ENOMEM;
}

int ___pskb_trim(struct sk_buff *skb, unsigned int len)
{
	struct skb_shared_info *sh = skb_shinfo(skb);
	unsigned int offset = skb_headlen(skb);
	int i, nfrags = sh->nr_frags;

	if (skb_cloned(skb) && pskb_expand_head(skb, 0, 0, GFP_ATOMIC))
		return -ENOMEM;
	sh = skb_shinfo(skb);
	i = 0;
	if (offset >= len)
		goto drop_pages;
	for (; i < nfrags; i++) {
		unsigned int end = offset + skb_frag_size(&sh->frags[i]);

		if (end < len) {
			offset = end;
			continue;
		}
		skb_frag_size_set(&sh->frags[i++], len - offset);
drop_pages:
		sh->nr_frags = i;
		for (; i < nfrags; i++)
			put_page(sh->frags[i].page);
		if (sh->frag_list) {
			kfree_skb_list(sh->frag_list);
			sh->frag_list = NULL;
		}
		break;
	}
	if (len > skb_headlen(skb)) {
		skb->data_len -= skb->len - len;
		skb->len = len;
	} else {
		skb->len = len;
		skb->data_len = 0;
		skb_set_tail_pointer(skb, len);
	}
	return 0;
}

void skb_trim(struct sk_buff *skb, unsigned int len)
{
	if (skb->len > len) {
		if (skb->data_len)
			___pskb_trim(skb, len);
		else
			__skb_trim(skb, len);
	}
}

int skb_cow(struct sk_buff *skb, unsigned int headroom)
{
	int delta = 0;

	if (headroom > skb_headroom(skb))
		delta = headroom - skb_headroom(skb);
	if (delta || skb_cloned(skb))
		return pskb_expand_head(skb, ALIGN(delta, NET_SKB_PAD), 0, GFP_ATOMIC);
	return 0;
}

int skb_cow_head(struct sk_buff *skb, unsigned int headroom)
{
	return skb_cow(skb, headroom);
}

int skb_ensure_writable(struct sk_buff *skb, unsigned int write_len)
{
	if (!pskb_may_pull(skb, write_len))
		return -ENOMEM;
	if (!skb_cloned(skb))
		return 0;
	return pskb_expand_head(skb, 0, 0, GFP_ATOMIC);
}

int skb_pad(struct sk_buff *skb, int pad)
{
	int ntail;

	if (!skb_cloned(skb) && likely(skb_tailroom(skb) >= pad)) {
		memset(skb->data + skb->len, 0, pad);
		return 0;
	}
	ntail = skb->data_len + pad - (skb->end - skb->tail);
	if (likely(skb_cloned(skb) || ntail > 0)) {
		if (pskb_expand_head(skb, 0, ntail > 0 ? ntail : 0, GFP_ATOMIC))
			goto free_skb;
	}
	if (skb_linearize(skb))
		goto free_skb;
	memset(skb->data + skb->len, 0, pad);
	return 0;
free_skb:
	kfree_skb(skb);
	return -ENOMEM;
}

static struct sk_buff *lkpi_skb_copy_linear(const struct sk_buff *skb, int headroom,
					    int tailroom, gfp_t gfp)
{
	struct sk_buff *n = __alloc_skb(headroom + skb->len + tailroom, gfp, 0, -1);

	if (!n)
		return NULL;
	skb_reserve(n, headroom);
	skb_put(n, skb->len);
	if (skb_copy_bits(skb, 0, n->data, skb->len)) {
		kfree_skb(n);
		return NULL;
	}
	lkpi_copy_header(n, skb);
	return n;
}

struct sk_buff *skb_copy(const struct sk_buff *skb, gfp_t gfp)
{
	return lkpi_skb_copy_linear(skb, skb_headroom(skb), 0, gfp);
}

struct sk_buff *skb_copy_expand(const struct sk_buff *skb, int newheadroom, int newtailroom, gfp_t gfp)
{
	return lkpi_skb_copy_linear(skb, newheadroom, newtailroom, gfp);
}

struct sk_buff *__pskb_copy_fclone(struct sk_buff *skb, int headroom, gfp_t gfp, bool fclone)
{
	struct sk_buff *n = __alloc_skb(headroom + skb_headlen(skb), gfp, 0, -1);
	struct skb_shared_info *sh = skb_shinfo(skb), *nsh;
	int i;

	(void)fclone;
	if (!n)
		return NULL;
	skb_reserve(n, headroom);
	skb_put(n, skb_headlen(skb));
	memcpy(n->data, skb->data, skb_headlen(skb));
	nsh = skb_shinfo(n);
	for (i = 0; i < sh->nr_frags; i++) {
		nsh->frags[i] = sh->frags[i];
		get_page(sh->frags[i].page);
	}
	nsh->nr_frags = sh->nr_frags;
	if (sh->frag_list) {
		struct sk_buff *f;

		nsh->frag_list = sh->frag_list;
		skb_walk_frags(skb, f)
			skb_get(f);
	}
	n->len = skb->len;
	n->data_len = skb->data_len;
	lkpi_copy_header(n, skb);
	return n;
}

struct sk_buff *skb_realloc_headroom(struct sk_buff *skb, unsigned int headroom)
{
	int delta = headroom - skb_headroom(skb);
	struct sk_buff *n;

	if (delta <= 0)
		return pskb_copy(skb, GFP_ATOMIC);
	n = skb_clone(skb, GFP_ATOMIC);
	if (n && pskb_expand_head(n, SKB_DATA_ALIGN(delta), 0, GFP_ATOMIC)) {
		kfree_skb(n);
		return NULL;
	}
	return n;
}

void skb_add_rx_frag(struct sk_buff *skb, int i, struct page *page, int off, int size,
		     unsigned int truesize)
{
	skb_fill_page_desc(skb, i, page, off, size);
	skb->len += size;
	skb->data_len += size;
	skb->truesize += truesize;
}

void skb_coalesce_rx_frag(struct sk_buff *skb, int i, int size, unsigned int truesize)
{
	skb_frag_size_add(&skb_shinfo(skb)->frags[i], size);
	skb->len += size;
	skb->data_len += size;
	skb->truesize += truesize;
}

static int lkpi_skb_to_sg(struct sk_buff *skb, struct scatterlist *sg, int offset, int len)
{
	int start = skb_headlen(skb), i, copy, elt = 0;

	if ((copy = start - offset) > 0) {
		if (copy > len)
			copy = len;
		sg_set_buf(sg, skb->data + offset, copy);
		elt++;
		if ((len -= copy) == 0)
			return elt;
		offset += copy;
	}
	for (i = 0; i < skb_shinfo(skb)->nr_frags; i++) {
		skb_frag_t *f = &skb_shinfo(skb)->frags[i];
		int end = start + skb_frag_size(f);

		if ((copy = end - offset) > 0) {
			if (copy > len)
				copy = len;
			sg_set_page(&sg[elt], skb_frag_page(f), copy, skb_frag_off(f) + offset - start);
			elt++;
			if (!(len -= copy))
				return elt;
			offset += copy;
		}
		start = end;
	}
	return len ? -EMSGSIZE : elt;
}

int skb_to_sgvec_nomark(struct sk_buff *skb, struct scatterlist *sg, int offset, int len)
{
	return lkpi_skb_to_sg(skb, sg, offset, len);
}

int skb_to_sgvec(struct sk_buff *skb, struct scatterlist *sg, int offset, int len)
{
	int n = lkpi_skb_to_sg(skb, sg, offset, len);

	if (n > 0)
		sg_mark_end(&sg[n - 1]);
	return n;
}

/* ---- locked queue ops ---- */

void skb_queue_head(struct sk_buff_head *list, struct sk_buff *newsk)
{
	unsigned long flags;

	spin_lock_irqsave(&list->lock, flags);
	__skb_queue_head(list, newsk);
	spin_unlock_irqrestore(&list->lock, flags);
}

void skb_queue_tail(struct sk_buff_head *list, struct sk_buff *newsk)
{
	unsigned long flags;

	spin_lock_irqsave(&list->lock, flags);
	__skb_queue_tail(list, newsk);
	spin_unlock_irqrestore(&list->lock, flags);
}

struct sk_buff *skb_dequeue(struct sk_buff_head *list)
{
	unsigned long flags;
	struct sk_buff *skb;

	spin_lock_irqsave(&list->lock, flags);
	skb = __skb_dequeue(list);
	spin_unlock_irqrestore(&list->lock, flags);
	return skb;
}

struct sk_buff *skb_dequeue_tail(struct sk_buff_head *list)
{
	unsigned long flags;
	struct sk_buff *skb;

	spin_lock_irqsave(&list->lock, flags);
	skb = __skb_dequeue_tail(list);
	spin_unlock_irqrestore(&list->lock, flags);
	return skb;
}

void skb_unlink(struct sk_buff *skb, struct sk_buff_head *list)
{
	unsigned long flags;

	spin_lock_irqsave(&list->lock, flags);
	__skb_unlink(skb, list);
	spin_unlock_irqrestore(&list->lock, flags);
}

void skb_queue_purge(struct sk_buff_head *list)
{
	struct sk_buff *skb;

	while ((skb = skb_dequeue(list)) != NULL)
		kfree_skb(skb);
}

/* ---- checksums ---- */

static u32 lkpi_csum_add32(u32 a, u32 b)
{
	a += b;
	return a + (a < b);
}

__wsum csum_partial(const void *buff, int len, __wsum wsum)
{
	const u8 *p = buff;
	u32 sum = 0;
	bool odd = (unsigned long)p & 1;

	if (odd && len > 0) {
		sum = *p++ << 8;
		len--;
	}
	while (len > 1) {
		sum = lkpi_csum_add32(sum, p[0] | (p[1] << 8));
		p += 2;
		len -= 2;
	}
	if (len > 0)
		sum = lkpi_csum_add32(sum, *p);
	sum = (sum & 0xffff) + (sum >> 16);
	sum = (sum & 0xffff) + (sum >> 16);
	if (odd)
		sum = ((sum & 0xff) << 8) | ((sum >> 8) & 0xff);
	return lkpi_csum_add32(wsum, sum);
}

__sum16 ip_fast_csum(const void *iph, unsigned int ihl)
{
	return csum_fold(csum_partial(iph, ihl * 4, 0));
}

__wsum csum_tcpudp_nofold(__be32 saddr, __be32 daddr, __u32 len, __u8 proto, __wsum sum)
{
	u32 s = sum;

	s = lkpi_csum_add32(s, saddr);
	s = lkpi_csum_add32(s, daddr);
	s = lkpi_csum_add32(s, htons(len) + (proto << 8));
	return s;
}

__sum16 csum_ipv6_magic(const struct in6_addr *saddr, const struct in6_addr *daddr,
			__u32 len, __u8 proto, __wsum csum)
{
	u32 s = csum;
	int i;

	for (i = 0; i < 4; i++) {
		s = lkpi_csum_add32(s, saddr->s6_addr32[i]);
		s = lkpi_csum_add32(s, daddr->s6_addr32[i]);
	}
	s = lkpi_csum_add32(s, htonl(len));
	s = lkpi_csum_add32(s, htonl(proto));
	return csum_fold(s);
}

__wsum skb_checksum(const struct sk_buff *skb, int offset, int len, __wsum csum)
{
	u8 buf[256];

	while (len > 0) {
		int n = min_t(int, len, sizeof(buf));

		if (skb_copy_bits(skb, offset, buf, n))
			break;
		/* odd-length chunks only ever occur at the very end */
		csum = csum_partial(buf, n, csum);
		offset += n;
		len -= n;
	}
	return csum;
}

int skb_checksum_help(struct sk_buff *skb)
{
	int offset, ret = 0;
	__wsum csum;

	if (skb->ip_summed != CHECKSUM_PARTIAL)
		return 0;
	offset = skb_checksum_start_offset(skb);
	csum = skb_checksum(skb, offset, skb->len - offset, 0);
	offset += skb->csum_offset;
	if (skb_ensure_writable(skb, offset + sizeof(__sum16)))
		return -ENOMEM;
	*(__sum16 *)(skb->data + offset) = csum_fold(csum) ?: (__sum16)0xffff;
	skb->ip_summed = CHECKSUM_NONE;
	return ret;
}

/* ---- GSO / TSO: not offered to the stack, so never needed ---- */

struct sk_buff *__skb_gso_segment(struct sk_buff *skb, netdev_features_t features, bool tx_path)
{
	(void)skb; (void)features; (void)tx_path;
	return ERR_PTR(-EPROTONOSUPPORT);
}

int tso_count_descs(const struct sk_buff *skb)
{
	(void)skb;
	return 0;
}

void tso_build_hdr(const struct sk_buff *skb, char *hdr, struct tso_t *tso, int size, bool is_last)
{
	(void)skb; (void)hdr; (void)tso; (void)size; (void)is_last;
	WARN_ON_ONCE(1);
}

void tso_build_data(const struct sk_buff *skb, struct tso_t *tso, int size)
{
	(void)skb; (void)tso; (void)size;
	WARN_ON_ONCE(1);
}

int tso_start(struct sk_buff *skb, struct tso_t *tso)
{
	(void)skb; (void)tso;
	WARN_ON_ONCE(1);
	return 0;
}

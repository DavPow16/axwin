/*
 * Socket buffers. Layout follows the 32-bit kernel (pointer-based tail/end,
 * skb_shared_info at the end of the data buffer). Out-of-line helpers live
 * in lkpi/src/skbuff.c, which is ordinary Linux-side C.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef _LINUX_SKBUFF_H
#define _LINUX_SKBUFF_H

#include <linux/kernel.h>
#include <linux/types.h>
#include <linux/compiler.h>
#include <linux/atomic.h>
#include <linux/refcount.h>
#include <linux/spinlock.h>
#include <linux/list.h>
#include <linux/mm.h>
#include <linux/ktime.h>
#include <linux/slab.h>
#include <linux/dma-mapping.h>
#include <linux/netdev_features.h>
#include <linux/cache.h>
#include <asm/byteorder.h>

struct net_device;
struct sock;
struct sk_buff;

#define CHECKSUM_NONE		0
#define CHECKSUM_UNNECESSARY	1
#define CHECKSUM_COMPLETE	2
#define CHECKSUM_PARTIAL	3

#define PACKET_HOST		0
#define PACKET_BROADCAST	1
#define PACKET_MULTICAST	2
#define PACKET_OTHERHOST	3
#define PACKET_OUTGOING		4

#define MAX_SKB_FRAGS		17
#define NET_SKB_PAD		64
#define NET_IP_ALIGN		0
#define SKB_DATA_ALIGN(X)	ALIGN(X, SMP_CACHE_BYTES)

enum skb_drop_reason { SKB_NOT_DROPPED_YET = 0, SKB_CONSUMED, SKB_DROP_REASON_NOT_SPECIFIED, SKB_DROP_REASON_MAX };
#define SKB_DROP_REASON_SUBSYS_MAC80211_UNUSABLE 0x10000
#define SKB_DROP_REASON_SUBSYS_MAC80211_MONITOR 0x20000
#define SKB_DROP_REASON_SUBSYS_SHIFT 16
#define SKB_DROP_REASON_SUBSYS_MASK 0xffff0000
#define SKB_DROP_REASON_SUBSYS_NUM 4
struct drop_reason_list { const char * const *reasons; size_t n_reasons; };
static inline void drop_reasons_register_subsys(int subsys, const struct drop_reason_list *list) { (void)subsys; (void)list; }
static inline void drop_reasons_unregister_subsys(int subsys) { (void)subsys; }

typedef unsigned char *sk_buff_data_t;

typedef struct skb_frag {
	struct page	*page;
	unsigned int	len;
	unsigned int	offset;
} skb_frag_t;

struct skb_shared_hwtstamps { ktime_t hwtstamp; };

enum {
	SKBTX_HW_TSTAMP = 1 << 0,
	SKBTX_SW_TSTAMP = 1 << 1,
	SKBTX_IN_PROGRESS = 1 << 2,
	SKBTX_WIFI_STATUS = 1 << 4,
};
enum {
	SKB_GSO_TCPV4 = 1 << 0,
	SKB_GSO_DODGY = 1 << 1,
	SKB_GSO_TCP_ECN = 1 << 2,
	SKB_GSO_TCP_FIXEDID = 1 << 3,
	SKB_GSO_TCPV6 = 1 << 4,
	SKB_GSO_UDP_L4 = 1 << 16,
};

struct skb_shared_info {
	__u8		flags;
	__u8		meta_len;
	__u8		nr_frags;
	__u8		tx_flags;
	unsigned short	gso_size;
	unsigned short	gso_segs;
	struct sk_buff	*frag_list;
	struct skb_shared_hwtstamps hwtstamps;
	unsigned int	gso_type;
	u32		tskey;
	atomic_t	dataref;
	skb_frag_t	frags[MAX_SKB_FRAGS];
};

struct sk_buff {
	union {
		struct {
			struct sk_buff	*next;
			struct sk_buff	*prev;
		};
		struct list_head	list;
	};
	struct sock		*sk;
	ktime_t			tstamp;
	struct net_device	*dev;
	char			cb[48] __aligned(8);
	void			(*destructor)(struct sk_buff *skb);
	unsigned int		len, data_len;
	__u16			mac_len, hdr_len;
	__u16			queue_mapping;
	__u8			cloned:1, nohdr:1, fclone:2, peeked:1, head_frag:1,
				pfmemalloc:1, pp_recycle:1;
	__u8			pkt_type:3, ignore_df:1, ip_summed:2, ooo_okay:1,
				l4_hash:1;
	__u8			sw_hash:1, wifi_acked_valid:1, wifi_acked:1,
				no_fcs:1, encapsulation:1, encap_hdr_csum:1,
				csum_valid:1, ndisc_nodetype:1;
	__u8			csum_level:2, inner_protocol_type:1, remcsum_offload:1,
				offload_fwd_mark:1, redirected:1, decrypted:1, slow_gro:1;
	__u16			tc_index;
	union {
		__wsum		csum;
		struct {
			__u16	csum_start;
			__u16	csum_offset;
		};
	};
	__u32			priority;
	int			skb_iif;
	__u32			hash;
	__be16			vlan_proto;
	__u16			vlan_tci;
	__u32			mark;
	__be16			inner_protocol;
	__be16			protocol;
	__u16			inner_transport_header;
	__u16			inner_network_header;
	__u16			inner_mac_header;
	__u16			transport_header;
	__u16			network_header;
	__u16			mac_header;
	sk_buff_data_t		tail;
	sk_buff_data_t		end;
	unsigned char		*head, *data;
	unsigned int		truesize;
	refcount_t		users;
	void			*lkpi_head_alloc;	/* kmalloc block owning head */
};

struct sk_buff_head {
	struct sk_buff	*next;
	struct sk_buff	*prev;
	__u32		qlen;
	spinlock_t	lock;
};

#define skb_shinfo(SKB)	((struct skb_shared_info *)((SKB)->end))

/* allocation / freeing */
struct sk_buff *__alloc_skb(unsigned int size, gfp_t priority, int flags, int node);
static inline struct sk_buff *alloc_skb(unsigned int size, gfp_t priority) { return __alloc_skb(size, priority, 0, -1); }
struct sk_buff *__dev_alloc_skb(unsigned int length, gfp_t gfp_mask);
static inline struct sk_buff *dev_alloc_skb(unsigned int length) { return __dev_alloc_skb(length, GFP_ATOMIC); }
struct sk_buff *__netdev_alloc_skb(struct net_device *dev, unsigned int length, gfp_t gfp_mask);
static inline struct sk_buff *netdev_alloc_skb(struct net_device *dev, unsigned int length)
{ return __netdev_alloc_skb(dev, length, GFP_ATOMIC); }
struct sk_buff *build_skb(void *data, unsigned int frag_size);
void kfree_skb(struct sk_buff *skb);
#define kfree_skb_reason(skb, reason) kfree_skb(skb)
#define sk_skb_reason_drop(sk, skb, reason) kfree_skb(skb)
void consume_skb(struct sk_buff *skb);
void kfree_skb_list(struct sk_buff *segs);
#define dev_kfree_skb(a)	consume_skb(a)
#define dev_kfree_skb_any(a)	consume_skb(a)
#define dev_kfree_skb_irq(a)	consume_skb(a)
#define dev_consume_skb_any(a)	consume_skb(a)
#define dev_consume_skb_irq(a)	consume_skb(a)
#define napi_consume_skb(a, b)	consume_skb(a)
struct sk_buff *skb_clone(struct sk_buff *skb, gfp_t priority);
struct sk_buff *skb_copy(const struct sk_buff *skb, gfp_t priority);
struct sk_buff *__pskb_copy_fclone(struct sk_buff *skb, int headroom, gfp_t gfp_mask, bool fclone);
static inline struct sk_buff *__pskb_copy(struct sk_buff *skb, int headroom, gfp_t gfp_mask)
{ return __pskb_copy_fclone(skb, headroom, gfp_mask, false); }
static inline struct sk_buff *pskb_copy(struct sk_buff *skb, gfp_t gfp_mask)
{ return __pskb_copy(skb, 0, gfp_mask); }
struct sk_buff *skb_copy_expand(const struct sk_buff *skb, int newheadroom, int newtailroom, gfp_t priority);
int pskb_expand_head(struct sk_buff *skb, int nhead, int ntail, gfp_t gfp_mask);
struct sk_buff *skb_realloc_headroom(struct sk_buff *skb, unsigned int headroom);
static inline struct sk_buff *skb_get(struct sk_buff *skb) { refcount_inc(&skb->users); return skb; }
static inline bool skb_unref(struct sk_buff *skb)
{ if (likely(refcount_read(&skb->users) == 1)) return true; return refcount_dec_and_test(&skb->users); }
static inline int skb_cloned(const struct sk_buff *skb)
{ return skb->cloned && (atomic_read(&skb_shinfo(skb)->dataref) & 0xffff) != 1; }
static inline int skb_header_cloned(const struct sk_buff *skb) { return skb_cloned(skb); }
static inline int skb_shared(const struct sk_buff *skb) { return refcount_read(&skb->users) != 1; }
static inline void skb_orphan(struct sk_buff *skb)
{ if (skb->destructor) { skb->destructor(skb); skb->destructor = NULL; skb->sk = NULL; } }
void skb_tx_error(struct sk_buff *skb);

/* geometry */
static inline unsigned char *skb_tail_pointer(const struct sk_buff *skb) { return skb->tail; }
static inline void skb_reset_tail_pointer(struct sk_buff *skb) { skb->tail = skb->data; }
static inline void skb_set_tail_pointer(struct sk_buff *skb, const int offset) { skb->tail = skb->data + offset; }
static inline unsigned char *skb_end_pointer(const struct sk_buff *skb) { return skb->end; }
static inline unsigned int skb_end_offset(const struct sk_buff *skb) { return skb->end - skb->head; }
static inline bool skb_is_nonlinear(const struct sk_buff *skb) { return skb->data_len; }
static inline unsigned int skb_headlen(const struct sk_buff *skb) { return skb->len - skb->data_len; }
static inline unsigned int skb_headroom(const struct sk_buff *skb) { return skb->data - skb->head; }
static inline int skb_tailroom(const struct sk_buff *skb) { return skb_is_nonlinear(skb) ? 0 : skb->end - skb->tail; }
static inline int skb_availroom(const struct sk_buff *skb) { return skb_tailroom(skb); }
static inline void skb_reserve(struct sk_buff *skb, int len) { skb->data += len; skb->tail += len; }
static inline void *__skb_put(struct sk_buff *skb, unsigned int len)
{ void *tmp = skb_tail_pointer(skb); skb->tail += len; skb->len += len; return tmp; }
void *skb_put(struct sk_buff *skb, unsigned int len);
static inline void *skb_put_zero(struct sk_buff *skb, unsigned int len) { void *tmp = skb_put(skb, len); memset(tmp, 0, len); return tmp; }
static inline void *skb_put_data(struct sk_buff *skb, const void *data, unsigned int len) { void *tmp = skb_put(skb, len); memcpy(tmp, data, len); return tmp; }
static inline void skb_put_u8(struct sk_buff *skb, u8 val) { *(u8 *)skb_put(skb, 1) = val; }
static inline void *__skb_put_zero(struct sk_buff *skb, unsigned int len) { void *tmp = __skb_put(skb, len); memset(tmp, 0, len); return tmp; }
static inline void *__skb_put_data(struct sk_buff *skb, const void *data, unsigned int len) { void *tmp = __skb_put(skb, len); memcpy(tmp, data, len); return tmp; }
static inline void *__skb_push(struct sk_buff *skb, unsigned int len) { skb->data -= len; skb->len += len; return skb->data; }
void *skb_push(struct sk_buff *skb, unsigned int len);
static inline void *__skb_pull(struct sk_buff *skb, unsigned int len) { skb->len -= len; return skb->data += len; }
void *skb_pull(struct sk_buff *skb, unsigned int len);
static inline void *skb_pull_inline(struct sk_buff *skb, unsigned int len) { return skb_pull(skb, len); }
void *__pskb_pull_tail(struct sk_buff *skb, int delta);
static inline bool pskb_may_pull(struct sk_buff *skb, unsigned int len)
{ if (likely(len <= skb_headlen(skb))) return true; if (unlikely(len > skb->len)) return false; return __pskb_pull_tail(skb, len - skb_headlen(skb)) != NULL; }
static inline enum skb_drop_reason pskb_may_pull_reason(struct sk_buff *skb, unsigned int len)
{ return pskb_may_pull(skb, len) ? SKB_NOT_DROPPED_YET : SKB_DROP_REASON_NOT_SPECIFIED; }
static inline void *pskb_pull(struct sk_buff *skb, unsigned int len)
{ if (!pskb_may_pull(skb, len)) return NULL; skb->len -= len; return skb->data += len; }
static inline void *skb_pull_data(struct sk_buff *skb, size_t len)
{ void *data = skb->data; if (skb->len < len) return NULL; skb_pull(skb, len); return data; }
void skb_trim(struct sk_buff *skb, unsigned int len);
static inline void __skb_trim(struct sk_buff *skb, unsigned int len) { skb->len = len; skb_set_tail_pointer(skb, len); }
int ___pskb_trim(struct sk_buff *skb, unsigned int len);
static inline int pskb_trim(struct sk_buff *skb, unsigned int len)
{ if (len >= skb->len) return 0; if (!skb->data_len) { __skb_trim(skb, len); return 0; } return ___pskb_trim(skb, len); }
int skb_linearize(struct sk_buff *skb);
static inline int __skb_linearize(struct sk_buff *skb) { return __pskb_pull_tail(skb, skb->data_len) ? 0 : -12; }
static inline int skb_linearize_cow(struct sk_buff *skb) { return skb_linearize(skb); }
int skb_cow(struct sk_buff *skb, unsigned int headroom);
int skb_cow_head(struct sk_buff *skb, unsigned int headroom);
int skb_ensure_writable(struct sk_buff *skb, unsigned int write_len);
static inline int skb_unclone(struct sk_buff *skb, gfp_t pri)
{ if (skb_cloned(skb)) return pskb_expand_head(skb, 0, 0, pri); return 0; }
int skb_pad(struct sk_buff *skb, int pad);
static inline int skb_padto(struct sk_buff *skb, unsigned int len)
{ unsigned int size = skb->len; if (likely(size >= len)) return 0; return skb_pad(skb, len - size); }
static inline int __skb_put_padto(struct sk_buff *skb, unsigned int len, bool free_on_error)
{ unsigned int size = skb->len; if (unlikely(size < len)) { len -= size; if (skb_pad(skb, len)) return -12; __skb_put(skb, len); } return 0; }
static inline int skb_put_padto(struct sk_buff *skb, unsigned int len) { return __skb_put_padto(skb, len, true); }
int skb_copy_bits(const struct sk_buff *skb, int offset, void *to, int len);
int skb_store_bits(struct sk_buff *skb, int offset, const void *from, int len);
void *skb_header_pointer(const struct sk_buff *skb, int offset, int len, void *buffer);
static inline void skb_copy_from_linear_data(const struct sk_buff *skb, void *to, const unsigned int len) { memcpy(to, skb->data, len); }
static inline void skb_copy_from_linear_data_offset(const struct sk_buff *skb, const int offset, void *to, const unsigned int len) { memcpy(to, skb->data + offset, len); }
static inline void skb_copy_to_linear_data(struct sk_buff *skb, const void *from, const unsigned int len) { memcpy(skb->data, from, len); }
static inline void skb_copy_to_linear_data_offset(struct sk_buff *skb, const int offset, const void *from, const unsigned int len) { memcpy(skb->data + offset, from, len); }
static inline unsigned int skb_pagelen(const struct sk_buff *skb)
{ struct skb_shared_info *shinfo = skb_shinfo(skb); unsigned int i, len = 0; for (i = 0; i < shinfo->nr_frags; i++) len += shinfo->frags[i].len; return len + skb_headlen(skb); }

/* headers */
static inline unsigned char *skb_mac_header(const struct sk_buff *skb) { return skb->head + skb->mac_header; }
static inline void skb_reset_mac_header(struct sk_buff *skb) { skb->mac_header = skb->data - skb->head; }
static inline void skb_set_mac_header(struct sk_buff *skb, const int offset) { skb_reset_mac_header(skb); skb->mac_header += offset; }
static inline unsigned char *skb_inner_mac_header(const struct sk_buff *skb) { return skb->head + skb->inner_mac_header; }
static inline unsigned char *skb_inner_network_header(const struct sk_buff *skb) { return skb->head + skb->inner_network_header; }
static inline unsigned char *skb_inner_transport_header(const struct sk_buff *skb) { return skb->head + skb->inner_transport_header; }
static inline int skb_mac_header_was_set(const struct sk_buff *skb) { return skb->mac_header != (u16)~0U; }
static inline unsigned char *skb_network_header(const struct sk_buff *skb) { return skb->head + skb->network_header; }
static inline void skb_reset_network_header(struct sk_buff *skb) { skb->network_header = skb->data - skb->head; }
static inline void skb_set_network_header(struct sk_buff *skb, const int offset) { skb_reset_network_header(skb); skb->network_header += offset; }
static inline unsigned char *skb_transport_header(const struct sk_buff *skb) { return skb->head + skb->transport_header; }
static inline void skb_reset_transport_header(struct sk_buff *skb) { skb->transport_header = skb->data - skb->head; }
static inline void skb_set_transport_header(struct sk_buff *skb, const int offset) { skb_reset_transport_header(skb); skb->transport_header += offset; }
static inline bool skb_transport_header_was_set(const struct sk_buff *skb) { return skb->transport_header != (u16)~0U; }
static inline int skb_transport_offset(const struct sk_buff *skb) { return skb_transport_header(skb) - skb->data; }
static inline int skb_network_offset(const struct sk_buff *skb) { return skb_network_header(skb) - skb->data; }
static inline u32 skb_network_header_len(const struct sk_buff *skb) { return skb->transport_header - skb->network_header; }
static inline int skb_mac_offset(const struct sk_buff *skb) { return skb_mac_header(skb) - skb->data; }
static inline void skb_reset_mac_len(struct sk_buff *skb) { skb->mac_len = skb->network_header - skb->mac_header; }
static inline int skb_checksum_start_offset(const struct sk_buff *skb) { return skb->csum_start - skb_headroom(skb); }
static inline unsigned char *skb_checksum_start(const struct sk_buff *skb) { return skb->head + skb->csum_start; }
int skb_checksum_help(struct sk_buff *skb);
__wsum skb_checksum(const struct sk_buff *skb, int offset, int len, __wsum csum);
static inline void skb_checksum_none_assert(const struct sk_buff *skb) { (void)skb; }
static inline bool skb_csum_is_sctp(struct sk_buff *skb) { (void)skb; return false; }
static inline void skb_set_queue_mapping(struct sk_buff *skb, u16 queue_mapping) { skb->queue_mapping = queue_mapping; }
static inline u16 skb_get_queue_mapping(const struct sk_buff *skb) { return skb->queue_mapping; }
static inline void skb_record_rx_queue(struct sk_buff *skb, u16 rx_queue) { skb->queue_mapping = rx_queue + 1; }
static inline u32 skb_get_hash(struct sk_buff *skb) { return skb->hash; }
static inline void skb_set_hash(struct sk_buff *skb, __u32 hash, int type) { (void)type; skb->hash = hash; }
static inline void skb_mark_not_on_list(struct sk_buff *skb) { skb->next = NULL; }
static inline void skb_dst_drop(struct sk_buff *skb) { (void)skb; }
static inline void skb_dst_set(struct sk_buff *skb, void *dst) { (void)skb; (void)dst; }
static inline void nf_reset_ct(struct sk_buff *skb) { (void)skb; }
static inline void skb_ext_reset(struct sk_buff *skb) { (void)skb; }
static inline void skb_scrub_packet(struct sk_buff *skb, bool xnet) { (void)skb; (void)xnet; }
static inline void skb_clear_hash(struct sk_buff *skb) { skb->hash = 0; }
static inline void __net_timestamp(struct sk_buff *skb) { skb->tstamp = ktime_get_real(); }
static inline ktime_t skb_get_ktime(const struct sk_buff *skb) { return skb->tstamp; }
static inline struct skb_shared_hwtstamps *skb_hwtstamps(struct sk_buff *skb) { return &skb_shinfo(skb)->hwtstamps; }
static inline void skb_tx_timestamp(struct sk_buff *skb) { (void)skb; }
static inline void skb_complete_wifi_ack(struct sk_buff *skb, bool acked) { (void)acked; kfree_skb(skb); }
static inline void skb_complete_tx_timestamp(struct sk_buff *skb, struct skb_shared_hwtstamps *h) { (void)h; kfree_skb(skb); }
static inline bool skb_has_frag_list(const struct sk_buff *skb) { return skb_shinfo(skb)->frag_list != NULL; }
static inline bool skb_is_gso(const struct sk_buff *skb) { return skb_shinfo(skb)->gso_size; }
static inline bool skb_is_gso_v6(const struct sk_buff *skb) { return skb_shinfo(skb)->gso_type & SKB_GSO_TCPV6; }
static inline bool skb_is_gso_tcp(const struct sk_buff *skb) { return skb_shinfo(skb)->gso_type & (SKB_GSO_TCPV4 | SKB_GSO_TCPV6); }
static inline void skb_gso_reset(struct sk_buff *skb) { skb_shinfo(skb)->gso_size = 0; skb_shinfo(skb)->gso_segs = 0; skb_shinfo(skb)->gso_type = 0; }
static inline void skb_frag_list_init(struct sk_buff *skb) { skb_shinfo(skb)->frag_list = NULL; }
#define skb_walk_frags(skb, iter) \
	for (iter = skb_shinfo(skb)->frag_list; iter; iter = iter->next)
#define skb_list_walk_safe(first, skb, next_skb) \
	for ((skb) = (first), (next_skb) = (skb) ? (skb)->next : NULL; (skb); \
	     (skb) = (next_skb), (next_skb) = (skb) ? (skb)->next : NULL)
#define skb_rb_first(root) NULL
static inline void skb_list_del_init(struct sk_buff *skb) { list_del_init(&skb->list); }
static inline bool skb_queue_is_last(const struct sk_buff_head *list, const struct sk_buff *skb)
{ return skb->next == (const struct sk_buff *)list; }
static inline bool skb_queue_is_first(const struct sk_buff_head *list, const struct sk_buff *skb)
{ return skb->prev == (const struct sk_buff *)list; }

/* page fragments */
static inline unsigned int skb_frag_size(const skb_frag_t *frag) { return frag->len; }
static inline void skb_frag_size_set(skb_frag_t *frag, unsigned int size) { frag->len = size; }
static inline void skb_frag_size_add(skb_frag_t *frag, int delta) { frag->len += delta; }
static inline void skb_frag_size_sub(skb_frag_t *frag, int delta) { frag->len -= delta; }
static inline unsigned int skb_frag_off(const skb_frag_t *frag) { return frag->offset; }
static inline void skb_frag_off_add(skb_frag_t *frag, int delta) { frag->offset += delta; }
static inline void skb_frag_off_set(skb_frag_t *frag, unsigned int offset) { frag->offset = offset; }
static inline struct page *skb_frag_page(const skb_frag_t *frag) { return frag->page; }
static inline void *skb_frag_address(const skb_frag_t *frag) { return (u8 *)page_address(frag->page) + frag->offset; }
static inline void *skb_frag_address_safe(const skb_frag_t *frag) { return skb_frag_address(frag); }
static inline void skb_frag_fill_page_desc(skb_frag_t *frag, struct page *page, int off, int size)
{ frag->page = page; frag->offset = off; frag->len = size; }
static inline void __skb_fill_page_desc(struct sk_buff *skb, int i, struct page *page, int off, int size)
{ skb_frag_fill_page_desc(&skb_shinfo(skb)->frags[i], page, off, size); }
static inline void skb_fill_page_desc(struct sk_buff *skb, int i, struct page *page, int off, int size)
{ __skb_fill_page_desc(skb, i, page, off, size); skb_shinfo(skb)->nr_frags = i + 1; }
void skb_add_rx_frag(struct sk_buff *skb, int i, struct page *page, int off, int size, unsigned int truesize);
void skb_coalesce_rx_frag(struct sk_buff *skb, int i, int size, unsigned int truesize);
static inline void __skb_frag_ref(skb_frag_t *frag) { get_page(frag->page); }
static inline void skb_frag_ref(struct sk_buff *skb, int f) { __skb_frag_ref(&skb_shinfo(skb)->frags[f]); }
static inline void __skb_frag_unref(skb_frag_t *frag, bool recycle) { (void)recycle; put_page(frag->page); }
static inline void skb_frag_unref(struct sk_buff *skb, int f) { __skb_frag_unref(&skb_shinfo(skb)->frags[f], false); }
static inline dma_addr_t skb_frag_dma_map(struct device *dev, const skb_frag_t *frag, size_t offset, size_t size,
					  enum dma_data_direction dir)
{ return dma_map_page(dev, skb_frag_page(frag), skb_frag_off(frag) + offset, size, dir); }
int skb_to_sgvec(struct sk_buff *skb, struct scatterlist *sg, int offset, int len);
int skb_to_sgvec_nomark(struct sk_buff *skb, struct scatterlist *sg, int offset, int len);
static inline int skb_frag_must_loop(struct page *p) { (void)p; return 0; }

/* queues */
static inline void __skb_queue_head_init(struct sk_buff_head *list)
{ list->prev = list->next = (struct sk_buff *)list; list->qlen = 0; }
static inline void skb_queue_head_init(struct sk_buff_head *list)
{ spin_lock_init(&list->lock); __skb_queue_head_init(list); }
#define skb_queue_head_init_class(list, key) skb_queue_head_init(list)
static inline int skb_queue_empty(const struct sk_buff_head *list) { return list->next == (const struct sk_buff *)list; }
static inline bool skb_queue_empty_lockless(const struct sk_buff_head *list) { return READ_ONCE(list->next) == (const struct sk_buff *)list; }
static inline __u32 skb_queue_len(const struct sk_buff_head *list_) { return list_->qlen; }
static inline __u32 skb_queue_len_lockless(const struct sk_buff_head *list_) { return READ_ONCE(list_->qlen); }
static inline struct sk_buff *skb_peek(const struct sk_buff_head *list_)
{ struct sk_buff *skb = list_->next; if (skb == (struct sk_buff *)list_) skb = NULL; return skb; }
static inline struct sk_buff *skb_peek_tail(const struct sk_buff_head *list_)
{ struct sk_buff *skb = list_->prev; if (skb == (struct sk_buff *)list_) skb = NULL; return skb; }
static inline struct sk_buff *skb_peek_next(struct sk_buff *skb, const struct sk_buff_head *list_)
{ struct sk_buff *next = skb->next; if (next == (struct sk_buff *)list_) next = NULL; return next; }
static inline void __skb_insert(struct sk_buff *newsk, struct sk_buff *prev, struct sk_buff *next, struct sk_buff_head *list)
{ newsk->next = next; newsk->prev = prev; next->prev = newsk; prev->next = newsk; list->qlen++; }
static inline void __skb_queue_after(struct sk_buff_head *list, struct sk_buff *prev, struct sk_buff *newsk)
{ __skb_insert(newsk, prev, prev->next, list); }
static inline void __skb_queue_before(struct sk_buff_head *list, struct sk_buff *next, struct sk_buff *newsk)
{ __skb_insert(newsk, next->prev, next, list); }
static inline void __skb_queue_head(struct sk_buff_head *list, struct sk_buff *newsk)
{ __skb_queue_after(list, (struct sk_buff *)list, newsk); }
static inline void __skb_queue_tail(struct sk_buff_head *list, struct sk_buff *newsk)
{ __skb_queue_before(list, (struct sk_buff *)list, newsk); }
static inline void __skb_unlink(struct sk_buff *skb, struct sk_buff_head *list)
{ struct sk_buff *next, *prev; list->qlen--; next = skb->next; prev = skb->prev; skb->next = skb->prev = NULL; next->prev = prev; prev->next = next; }
static inline struct sk_buff *__skb_dequeue(struct sk_buff_head *list)
{ struct sk_buff *skb = skb_peek(list); if (skb) __skb_unlink(skb, list); return skb; }
static inline struct sk_buff *__skb_dequeue_tail(struct sk_buff_head *list)
{ struct sk_buff *skb = skb_peek_tail(list); if (skb) __skb_unlink(skb, list); return skb; }
static inline void __skb_queue_splice(const struct sk_buff_head *list, struct sk_buff *prev, struct sk_buff *next)
{ struct sk_buff *first = list->next; struct sk_buff *last = list->prev; first->prev = prev; prev->next = first; last->next = next; next->prev = last; }
static inline void skb_queue_splice(const struct sk_buff_head *list, struct sk_buff_head *head)
{ if (!skb_queue_empty(list)) { __skb_queue_splice(list, (struct sk_buff *)head, head->next); head->qlen += list->qlen; } }
static inline void skb_queue_splice_init(struct sk_buff_head *list, struct sk_buff_head *head)
{ if (!skb_queue_empty(list)) { __skb_queue_splice(list, (struct sk_buff *)head, head->next); head->qlen += list->qlen; __skb_queue_head_init(list); } }
static inline void skb_queue_splice_tail(const struct sk_buff_head *list, struct sk_buff_head *head)
{ if (!skb_queue_empty(list)) { __skb_queue_splice(list, head->prev, (struct sk_buff *)head); head->qlen += list->qlen; } }
static inline void skb_queue_splice_tail_init(struct sk_buff_head *list, struct sk_buff_head *head)
{ if (!skb_queue_empty(list)) { __skb_queue_splice(list, head->prev, (struct sk_buff *)head); head->qlen += list->qlen; __skb_queue_head_init(list); } }
void skb_queue_head(struct sk_buff_head *list, struct sk_buff *newsk);
void skb_queue_tail(struct sk_buff_head *list, struct sk_buff *newsk);
struct sk_buff *skb_dequeue(struct sk_buff_head *list);
struct sk_buff *skb_dequeue_tail(struct sk_buff_head *list);
void skb_unlink(struct sk_buff *skb, struct sk_buff_head *list);
void skb_queue_purge(struct sk_buff_head *list);
#define skb_queue_purge_reason(l, r) skb_queue_purge(l)
static inline void __skb_queue_purge(struct sk_buff_head *list)
{ struct sk_buff *skb; while ((skb = __skb_dequeue(list)) != NULL) kfree_skb(skb); }
#define __skb_queue_purge_reason(l, r) __skb_queue_purge(l)
#define skb_queue_walk(queue, skb) \
	for (skb = (queue)->next; skb != (struct sk_buff *)(queue); skb = skb->next)
#define skb_queue_walk_safe(queue, skb, tmp) \
	for (skb = (queue)->next, tmp = skb->next; skb != (struct sk_buff *)(queue); skb = tmp, tmp = skb->next)
#define skb_queue_walk_from(queue, skb) \
	for (; skb != (struct sk_buff *)(queue); skb = skb->next)
#define skb_queue_walk_from_safe(queue, skb, tmp) \
	for (tmp = skb->next; skb != (struct sk_buff *)(queue); skb = tmp, tmp = skb->next)
#define skb_queue_reverse_walk(queue, skb) \
	for (skb = (queue)->prev; skb != (struct sk_buff *)(queue); skb = skb->prev)
#define skb_queue_reverse_walk_safe(queue, skb, tmp) \
	for (skb = (queue)->prev, tmp = skb->prev; skb != (struct sk_buff *)(queue); skb = tmp, tmp = skb->prev)

/* GSO segmentation helpers (lkpi/src/skbuff.c) */
struct sk_buff *__skb_gso_segment(struct sk_buff *skb, netdev_features_t features, bool tx_path);
static inline struct sk_buff *skb_gso_segment(struct sk_buff *skb, netdev_features_t features)
{ return __skb_gso_segment(skb, features, true); }



#include <net/checksum.h>
#define SKB_WITH_OVERHEAD(X) ((X) - SKB_DATA_ALIGN(sizeof(struct skb_shared_info)))
static inline void skb_postpull_rcsum(struct sk_buff *skb, const void *start, unsigned int len)
{
	if (skb->ip_summed == CHECKSUM_COMPLETE)
		skb->csum = csum_sub(skb->csum, csum_partial(start, len, 0));
}
static inline void skb_postpush_rcsum(struct sk_buff *skb, const void *start, unsigned int len)
{
	if (skb->ip_summed == CHECKSUM_COMPLETE)
		skb->csum = csum_add(skb->csum, csum_partial(start, len, 0));
}
static inline int __pskb_trim(struct sk_buff *skb, unsigned int len)
{ if (!skb->data_len) { __skb_trim(skb, len); return 0; } return ___pskb_trim(skb, len); }
static inline struct sk_buff *__skb_peek(const struct sk_buff_head *list) { return list->next; }
static inline struct sk_buff *skb_queue_next(const struct sk_buff_head *list, const struct sk_buff *skb)
{ (void)list; return skb->next; }
static inline void skb_copy_queue_mapping(struct sk_buff *to, const struct sk_buff *from)
{ to->queue_mapping = from->queue_mapping; }
/* conservative: a cloned header is never treated as writable */
static inline int skb_clone_writable(const struct sk_buff *skb, unsigned int len)
{ (void)skb; (void)len; return 0; }
/* no sockets, so nothing to clone for */
static inline struct sk_buff *skb_clone_sk(struct sk_buff *skb) { (void)skb; return NULL; }
static inline bool skb_needs_linearize(struct sk_buff *skb, netdev_features_t features)
{
	return skb_is_nonlinear(skb) &&
	       ((skb_has_frag_list(skb) && !(features & NETIF_F_FRAGLIST)) ||
		(skb_shinfo(skb)->nr_frags && !(features & NETIF_F_SG)));
}
static inline void skb_set_inner_transport_header(struct sk_buff *skb, int offset)
{ skb->inner_transport_header = skb->data - skb->head + offset; }
static inline int skb_csum_hwoffload_help(struct sk_buff *skb, netdev_features_t features)
{
	if (skb->ip_summed == CHECKSUM_PARTIAL && !(features & NETIF_F_CSUM_MASK))
		return skb_checksum_help(skb);
	return 0;
}
static inline struct sk_buff *skb_share_check(struct sk_buff *skb, gfp_t pri)
{
	if (skb_shared(skb)) {
		struct sk_buff *nskb = skb_clone(skb, pri);

		consume_skb(skb);
		skb = nskb;
	}
	return skb;
}
#endif

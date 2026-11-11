/*
 * Boundary between the NDIS miniport (Windows side, miniport.c/oids.c)
 * and the station logic on top of nl80211 (Linux side, wlan.c).
 *
 * Plain C types only; both sides include this. The Windows side knows
 * NDIS structures and OIDs; the Linux side knows 802.11 and nl80211.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef AXWIN_AXW_H
#define AXWIN_AXW_H

typedef unsigned char		axw_u8;
typedef unsigned short		axw_u16;
typedef unsigned int		axw_u32;
typedef int			axw_s32;
typedef unsigned long long	axw_u64;

struct axw_adapter;

/* calls from the Linux side into the miniport */
struct axw_host_ops {
	/* one received 802.3 frame (dst, src, type, payload); <= DISPATCH.
	 * The memory is valid only during the call. */
	void (*rx)(void *host, const void *frame, unsigned int len);
	/* association state changed: 1 = connected, 0 = disconnected */
	void (*link)(void *host, int up);
};

/* ---- lifetime (PASSIVE_LEVEL) ---- */
struct axw_adapter *axw_create(void *host, const struct axw_host_ops *ops);
/* wait for the wireless interface of @pdev (from lkpi_pci_attach) to
 * appear, then bring it up. 0 or -errno. */
int axw_bind(struct axw_adapter *a, void *pdev, unsigned int timeout_ms);

/* Advanced settings (adapter properties). Set before axw_bind. */
enum axw_bands { AXW_BANDS_ALL, AXW_BANDS_2G, AXW_BANDS_5G, AXW_BANDS_NO_6G };
enum axw_pref_band { AXW_PREF_AUTO, AXW_PREF_2G, AXW_PREF_5G, AXW_PREF_NONE };
enum axw_phy_mode { AXW_PHY_AUTO, AXW_PHY_AC, AXW_PHY_N, AXW_PHY_LEGACY };
struct axw_config {
	axw_u32		max_width_2g;	/* MHz: 20, or 0 for no limit */
	axw_u32		max_width_5g;	/* 5/6 GHz: 20, 40, 80, 160, or 0 */
	axw_u32		bands;		/* enum axw_bands */
	axw_u32		pref_band;	/* enum axw_pref_band */
	axw_u32		phy_mode;	/* enum axw_phy_mode: highest 802.11 generation */
	axw_u32		txpower_dbm;	/* transmit power limit, 0: none */
	axw_u32		power_save;	/* 802.11 power save while connected */
	axw_s32		roam_trigger_dbm; /* look for a better AP below this signal; 0: never */
	axw_u32		roam_delta_db;	/* ... and move when one is this much better */
	axw_u32		have_mac;	/* "Network Address": use mac instead of the card's */
	axw_u8		mac[6];
};
/* (the PCIe link setting, "PciePowerSaving", goes to lkpi_pci_attach) */
void axw_set_config(struct axw_adapter *a, const struct axw_config *c);
void axw_unbind(struct axw_adapter *a);
/* standby: leave the network (Windows connects again after resume) */
void axw_suspend(struct axw_adapter *a);
void axw_destroy(struct axw_adapter *a);

/* ---- data path (<= DISPATCH_LEVEL) ---- */
/* buffer for one 802.3 frame of @len bytes; NULL if none (drop) */
void *axw_tx_alloc(struct axw_adapter *a, unsigned int len, void **data);
void axw_tx_send(struct axw_adapter *a, void *pkt);	/* consumes pkt */
void axw_tx_free(void *pkt);				/* not sent */

/* ---- cached state (<= DISPATCH_LEVEL) ---- */
struct axw_stats {
	axw_u64 tx_packets, rx_packets, tx_bytes, rx_bytes;
	axw_u64 tx_errors, rx_errors, tx_dropped, rx_dropped;
};
void axw_get_stats(struct axw_adapter *a, struct axw_stats *s);
void axw_get_mac(struct axw_adapter *a, axw_u8 cur[6], axw_u8 perm[6]);

struct axw_link {
	int		connected;
	axw_u8		bssid[6];
	axw_u8		ssid_len;
	axw_u8		ssid[32];
	axw_u32		freq_mhz;
	axw_s32		signal_dbm;
	axw_u32		tx_rate_100kbps;	/* 0 if unknown */
	axw_u16		beacon_interval;
	axw_u16		capability;
	axw_u8		rates[16];		/* 802.11 rate bytes (500 kb/s units) */
	axw_u32		width_mhz;		/* channel width in use, 0 if unknown */
	axw_s32		txpower_dbm;		/* transmit power in use, 0 if unknown */
};
void axw_get_link(struct axw_adapter *a, struct axw_link *l);

/* scan results: one allocation, entries followed by their IEs */
struct axw_bss {
	axw_u8		bssid[6];
	axw_u8		ssid_len;
	axw_u8		ssid[32];
	axw_s32		signal_dbm;
	axw_u32		freq_mhz;
	axw_u16		capability;
	axw_u16		beacon_interval;
	axw_u64		tsf;
	axw_u32		ie_len;
	const axw_u8	*ies;		/* information elements (no fixed fields) */
};
struct axw_bss_list {
	axw_u32		count;
	struct axw_bss	bss[];
};
struct axw_bss_list *axw_bss_get(struct axw_adapter *a);	/* NULL if none */
void axw_bss_put(struct axw_bss_list *l);

/* IEs of the last association (OID_802_11_ASSOCIATION_INFORMATION).
 * Copies up to @len bytes of each; returns full lengths. */
void axw_get_assoc_ies(struct axw_adapter *a, axw_u8 *req, axw_u32 *req_len,
		       axw_u8 *resp, axw_u32 *resp_len, axw_u16 *resp_capab,
		       axw_u16 *resp_status, axw_u16 *resp_aid);

/* ---- control (PASSIVE_LEVEL; may block) ---- */
enum axw_auth {
	AXW_AUTH_OPEN, AXW_AUTH_SHARED, AXW_AUTH_AUTO,
	AXW_AUTH_WPA, AXW_AUTH_WPA_PSK, AXW_AUTH_WPA_NONE,
	AXW_AUTH_WPA2, AXW_AUTH_WPA2_PSK,
};
enum axw_enc {		/* the NDIS meaning: what may be used */
	AXW_ENC_NONE,	/* open */
	AXW_ENC_WEP,
	AXW_ENC_TKIP,	/* TKIP (and WEP) */
	AXW_ENC_AES,	/* CCMP, TKIP (and WEP) */
};

int axw_scan(struct axw_adapter *a, const axw_u8 *ssid, axw_u32 ssid_len);
struct axw_connect {
	const axw_u8	*ssid;
	axw_u32		ssid_len;
	const axw_u8	*bssid;		/* NULL: any with this SSID */
	enum axw_auth	auth;
	enum axw_enc	enc;
};
int axw_connect(struct axw_adapter *a, const struct axw_connect *c);
int axw_disconnect(struct axw_adapter *a);

struct axw_key {
	axw_u32		index;		/* 0..3 */
	int		pairwise;
	int		tx;		/* transmit (default) key */
	const axw_u8	*bssid;		/* pairwise: the AP */
	const axw_u8	*key;
	axw_u32		key_len;	/* 5/13 WEP, 32 TKIP (NDIS layout), 16 CCMP */
	int		rsc_valid;
	axw_u64		rsc;
	enum axw_enc	enc;		/* current encryption setting */
};
int axw_add_key(struct axw_adapter *a, const struct axw_key *k);
int axw_remove_key(struct axw_adapter *a, axw_u32 index, int pairwise, const axw_u8 *bssid);
/* forget every key (OID_802_11_RELOAD_DEFAULTS, disassociation) */
void axw_clear_keys(struct axw_adapter *a);

#endif
